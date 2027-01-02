#!/usr/bin/env python3
"""Verifies eco_hw_aes.h (0x40029000), eco_uart1.h CRC-16/COBS, and eco_sha256.h KATs in Unicorn ARMv7-M."""
import hashlib
import hmac
import struct
import subprocess
import tempfile
from pathlib import Path

from unicorn import UC_ARCH_ARM, UC_HOOK_MEM_WRITE, UC_MODE_THUMB, Uc
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_SP

ROOT = Path(__file__).resolve().parents[1]
import shutil, os
CLANG = os.getenv("CLANG_BIN") or shutil.which("clang")
LLD = os.getenv("LLD_BIN") or shutil.which("ld.lld") or next((Path.home()/".rustup").rglob("rust-lld"))
FW = ROOT / "firmware"

TEST_C = r"""
#include <stdint.h>
#include "eco_uart1.h"
#include "eco_hw_aes.h"
#include "eco_sha256.h"

__attribute__((used))
uint32_t test_hw_aes_ecb(const uint8_t key[32], const uint8_t inb[16], uint8_t outb[16]) {
    uint8_t si[16], so[16];
    return eco_hw_aes256_ecb_block(key, inb, outb, si, so);
}

__attribute__((used))
uint32_t test_hw_crc16_arc(const uint8_t *buf, uint32_t len) {
    return eco_hw_crc16_arc(buf, len);
}

__attribute__((used))
void test_sha256(const uint8_t *msg, uint32_t len, uint8_t out[32]) {
    eco_sha256(msg, len, out);
}

__attribute__((used))
void test_hmac_sha256(const uint8_t *k, uint32_t kl, const uint8_t *m, uint32_t ml, uint8_t out[32]) {
    eco_hmac_sha256(k, kl, m, ml, out);
}

__attribute__((used))
uint32_t test_crc16_ccitt(const uint8_t *buf, uint32_t len) {
    return eco_crc16_ccitt(buf, len);
}
"""


def crc16_arc(data: bytes) -> int:
    crc = 0
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0xA001 if (crc & 1) else (crc >> 1)
    return crc & 0xFFFF


def crc16_ccitt(data: bytes) -> int:
    crc = 0xFFFF
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if (crc & 0x8000) else (crc << 1) & 0xFFFF
    return crc


def test_shared_headers_in_unicorn():
    with tempfile.TemporaryDirectory() as td:
        td = Path(td)
        (td / "t.c").write_text(TEST_C)
        (td / "t.ld").write_text("SECTIONS { . = 0x10000000; .text : { *(.text*) } .rodata : { *(.rodata*) } /DISCARD/ : { *(.ARM.*) *(.comment) *(.note*) } }")
        subprocess.check_call([
            str(CLANG), "--target=arm-none-eabi", "-mcpu=cortex-m3", "-mthumb", "-mfloat-abi=soft",
            "-mno-unaligned-access", "-fropi", "-Os", "-ffreestanding", "-fno-builtin",
            "-fno-stack-protector", "-fno-exceptions", "-fno-jump-tables",
            "-mllvm", "-arm-load-store-opt=false", f"-I{FW}", "-c", str(td / "t.c"), "-o", str(td / "t.o"),
        ])
        subprocess.check_call([str(LLD), *(["-flavor", "gnu"] if str(LLD).endswith("rust-lld") else []), "-T", str(td / "t.ld"), "-o", str(td / "t.elf"), str(td / "t.o")])
        elf = (td / "t.elf").read_bytes()
        e_shoff = struct.unpack_from("<I", elf, 0x20)[0]
        e_shent, e_shnum, e_shstr = struct.unpack_from("<HHH", elf, 0x2E)
        shoff = struct.unpack_from("<I", elf, e_shoff + e_shstr * e_shent + 0x10)[0]
        secs, symtab, strtab = [], None, None
        for i in range(e_shnum):
            ni, st, fl, ad, of, sz = struct.unpack_from("<6I", elf, e_shoff + i * e_shent)
            nm = elf[shoff + ni : elf.index(b"\x00", shoff + ni)].decode()
            if st == 2: symtab = (of, sz)
            elif nm == ".strtab": strtab = (of, sz)
            if (fl & 2) and st != 8 and sz > 0: secs.append((ad, of, sz))
        base = min(a for a, _, _ in secs)
        end = max(a + s for a, _, s in secs)
        blob = bytearray(end - base)
        for a, o, s in secs: blob[a - base : a - base + s] = elf[o : o + s]
        syms = {}
        for p in range(symtab[0], symtab[0] + symtab[1], 16):
            sn, sv, ss, si, _, sx = struct.unpack_from("<IIIBBH", elf, p)
            if sn and 0 < sx < 0xFF00:
                nm = elf[strtab[0] + sn : elf.index(b"\x00", strtab[0] + sn)].decode()
                if not nm.startswith("$"): syms[nm] = sv & ~1

        uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        uc.mem_map(0x10000000, 0x100000)
        uc.mem_map(0x18000000, 0x20000)
        uc.mem_map(0x40000000, 0x100000)
        uc.mem_write(base, bytes(blob))

        # Wire Capybara-exact CRYPTO (0x40029000) & CHECKSUM (0x40038000) models!
        cr_regs = {}
        crc_regs = {}
        key_offs = (0x1C, 0x20, 0x24, 0x28, 0x40, 0x44, 0x80, 0x84)
        # FIPS 197 Appendix C.3 AES-256 vector
        fips_key = bytes(range(32))
        fips_pt = bytes.fromhex("00112233445566778899aabbccddeeff")
        fips_ct = bytes.fromhex("8ea2b7ca516745bfeafc49904b496089")

        def on_mmio_w(uc_, acc, addr, sz, val, _ud):
            page, off = addr & 0xFFFFF000, addr & 0xFFF
            if page == 0x40029000:
                cr_regs[off] = val & 0xFFFFFFFF
                if off == 0x00 and (val & 1):
                    # Reconstruct key bytes matching capybara/crypto.rs cle_octets()!
                    kraw = b"".join(struct.pack("<I", cr_regs[ko]) for ko in key_offs)[::-1]
                    assert kraw == fips_key, f"HW AES key byte-order mismatch: {kraw.hex()}"
                    src_b = bytes(uc_.mem_read(cr_regs[0x10], 16))[::-1]
                    assert src_b == fips_pt, f"HW AES plaintext mismatch: {src_b.hex()}"
                    uc_.mem_write(cr_regs[0x14], fips_ct[::-1])
                    uc_.mem_write(0x40029004, struct.pack("<I", 0))  # STATUS idle
            elif page == 0x40038000:
                crc_regs[off] = val & 0xFFFFFFFF
                if off == 0x00 and (val & 0x10):
                    data = bytes(uc_.mem_read(crc_regs[0x04], crc_regs[0x08]))
                    res = crc16_arc(data)
                    uc_.mem_write(0x4003801C, struct.pack("<I", res))
                    uc_.mem_write(0x40038000, struct.pack("<I", (1 << 9) | 0x10))

        uc.hook_add(UC_HOOK_MEM_WRITE, on_mmio_w, begin=0x40029000, end=0x40038FFF)

        STOP = 0x100F0000
        def call(fn, r0=0, r1=0, r2=0, r3=0):
            uc.reg_write(UC_ARM_REG_R0, r0); uc.reg_write(UC_ARM_REG_R1, r1)
            uc.reg_write(UC_ARM_REG_R2, r2); uc.reg_write(UC_ARM_REG_R3, r3)
            uc.reg_write(UC_ARM_REG_SP, 0x1801F000); uc.reg_write(UC_ARM_REG_LR, STOP | 1)
            uc.emu_start(syms[fn] | 1, STOP, count=2_000_000)
            return uc.reg_read(UC_ARM_REG_R0)

        # 1. HW AES-256 FIPS 197 byte-order & register sequence
        uc.mem_write(0x18001000, fips_key)
        uc.mem_write(0x18001040, fips_pt)
        assert call("test_hw_aes_ecb", 0x18001000, 0x18001040, 0x18001060) == 1
        assert bytes(uc.mem_read(0x18001060, 16)) == fips_ct

        # 2. HW CRC-16/ARC (0x40038000) & SW CRC-16/CCITT-FALSE
        sample = b"123456789"
        uc.mem_write(0x18001100, sample)
        assert call("test_hw_crc16_arc", 0x18001100, len(sample)) == crc16_arc(sample) == 0xBB3D
        assert call("test_crc16_ccitt", 0x18001100, len(sample)) == crc16_ccitt(sample) == 0x29B1

        # 3. FIPS 180-4 SHA-256 & RFC 4231 HMAC-SHA256
        for msg in (b"", b"abc", b"The quick brown fox jumps over the lazy dog" * 2):
            uc.mem_write(0x18001200, msg)
            call("test_sha256", 0x18001200, len(msg), 0x18001400)
            assert bytes(uc.mem_read(0x18001400, 32)) == hashlib.sha256(msg).digest()
        key = b"\x0b" * 20
        msg = b"Hi There"
        uc.mem_write(0x18001500, key); uc.mem_write(0x18001540, msg)
        uc.mem_write(0x1801EFFC, struct.pack("<I", 0x18001600))
        uc.reg_write(UC_ARM_REG_R0, 0x18001500); uc.reg_write(UC_ARM_REG_R1, len(key))
        uc.reg_write(UC_ARM_REG_R2, 0x18001540); uc.reg_write(UC_ARM_REG_R3, len(msg))
        uc.reg_write(UC_ARM_REG_SP, 0x1801EFFC); uc.reg_write(UC_ARM_REG_LR, STOP | 1)
        uc.emu_start(syms["test_hmac_sha256"] | 1, STOP, count=2_000_000)
        assert bytes(uc.mem_read(0x18001600, 32)) == hmac.new(key, msg, hashlib.sha256).digest()
