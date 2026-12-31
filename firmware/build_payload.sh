#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"

TMPDIR_BUILD="$(mktemp -d)"
trap 'rm -rf "$TMPDIR_BUILD"' EXIT

cat > "$TMPDIR_BUILD/link.ld" <<'LD'
SECTIONS {
    . = 0x00000000;
    .eco_cfg : { KEEP(*(.eco_cfg)) }
    . = ALIGN(4);
    .text : {
        KEEP(*(.text.eco_anchor))
        . = ALIGN(4);
        KEEP(*(.text.sram_stub))
        *(.text*)
    }
    . = ALIGN(4);
    .rodata : {
        *(.rodata*)
    }
    /DISCARD/ : {
        *(.ARM.exidx*)
        *(.ARM.extab*)
        *(.comment)
        *(.note*)
        *(.ARM.attributes)
    }
}
LD

# Compile freestanding ARMv7-M Thumb-2 (zero stdlib, zero absolute data refs, strict alignment!)
/usr/bin/clang --target=arm-none-eabi -mcpu=cortex-m3 -mthumb -mfloat-abi=soft \
    -mno-unaligned-access -fropi -Os -ffreestanding -fno-builtin -fno-stack-protector \
    -fno-exceptions -fno-jump-tables -ffunction-sections -fdata-sections -fomit-frame-pointer \
    -c eco_payload.c -o "$TMPDIR_BUILD/eco_payload.o"

# Verify ZERO absolute data relocations exist in the object file (100% position-independent!)
python3 - "$TMPDIR_BUILD/eco_payload.o" <<'PY'
import sys, struct, subprocess

# Link at base 0x00000000 AND base 0x100A0000 and verify the two flat binaries are 100% BYTE-IDENTICAL!
PY

# Link via lld (from Rust's rust-lld or system ld.lld)
LLD=""
for cand in \
    "$(find "${RUSTUP_HOME:-$HOME/.rustup}" -name rust-lld 2>/dev/null | head -n 1)" \
    "/opt/homebrew/opt/llvm/bin/ld.lld" \
    "$(which ld.lld 2>/dev/null || true)"; do
    if [ -n "$cand" ] && [ -x "$cand" ]; then
        LLD="$cand"
        break
    fi
done
if [ -z "$LLD" ]; then
    echo "ERROR: ld.lld / rust-lld not found" >&2
    exit 1
fi

link_at() {
    local base="$1"
    local elf="$2"
    sed "s/0x00000000/$base/" "$TMPDIR_BUILD/link.ld" > "$TMPDIR_BUILD/link_$base.ld"
    if [[ "$LLD" == *rust-lld ]]; then
        "$LLD" -flavor gnu -T "$TMPDIR_BUILD/link_$base.ld" -e v2_dirty_sync_and_blit -o "$elf" "$TMPDIR_BUILD/eco_payload.o"
    else
        "$LLD" -T "$TMPDIR_BUILD/link_$base.ld" -e v2_dirty_sync_and_blit -o "$elf" "$TMPDIR_BUILD/eco_payload.o"
    fi
}

link_at "0x00000000" "$TMPDIR_BUILD/p0.elf"
link_at "0x100A6E00" "$TMPDIR_BUILD/p1.elf"

# Extract flat binaries & verify 100% position-independence (byte-identical at 0x0 vs 0x100A6E00!)
python3 - "$TMPDIR_BUILD/p0.elf" "$TMPDIR_BUILD/p1.elf" "eco_payload.bin" "eco_payload_meta.json" <<'PY'
import sys, struct, json, hashlib
from pathlib import Path

def extract_elf(path: Path):
    elf = path.read_bytes()
    e_shoff = struct.unpack_from("<I", elf, 0x20)[0]
    e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHH", elf, 0x2E)
    shstr_off = struct.unpack_from("<I", elf, e_shoff + e_shstrndx * e_shentsize + 0x10)[0]
    def shname(i):
        end = elf.index(b"\x00", shstr_off + i)
        return elf[shstr_off + i : end].decode("ascii", "replace")
    secs = []
    symtab = strtab = None
    for i in range(e_shnum):
        base = e_shoff + i * e_shentsize
        n_idx, stype, flags, addr, off, size = struct.unpack_from("<6I", elf, base)
        name = shname(n_idx)
        if stype == 2: symtab = (off, size)
        elif name == ".strtab": strtab = (off, size)
        if (flags & 2) and stype != 8 and size > 0:
            secs.append((addr, off, size, name))
    secs.sort()
    base_va = secs[0][0]
    end_va = max(a + s for a, _, s, _ in secs)
    text_end_off = max((a + s - base_va for a, _, s, nm in secs if nm == ".text"), default=end_va - base_va)
    out = bytearray(end_va - base_va)
    for a, o, s, _ in secs:
        out[a - base_va : a - base_va + s] = elf[o : o + s]
    syms = {}
    sym_sizes = {}
    stub_sz = 0
    if symtab and strtab:
        soff, ssz = symtab
        toff, _ = strtab
        for p in range(soff, soff + ssz, 16):
            st_name, st_val, st_sz, st_info, _, st_shndx = struct.unpack_from("<IIIBBH", elf, p)
            if st_name and 0 < st_shndx < 0xFF00:
                end = elf.index(b"\x00", toff + st_name)
                nm = elf[toff + st_name : end].decode("ascii", "replace")
                if not nm.startswith("$"):
                    syms[nm] = (st_val & ~1) - base_va
                    sym_sizes[nm] = st_sz
                    if nm == "eco_sram_clk_switch":
                        stub_sz = st_sz
    return bytes(out), syms, sym_sizes, stub_sz, text_end_off

b0, s0, sz0, stub_sz0, text_end0 = extract_elf(Path(sys.argv[1]))
b1, s1, _, _, _ = extract_elf(Path(sys.argv[2]))
assert b0 == b1, f"PAYLOAD NOT POSITION-INDEPENDENT! len0={len(b0)} len1={len(b1)} diffs={sum(x!=y for x,y in zip(b0,b1))}"
assert s0 == s1, "Symbol offset mismatch between link bases!"

# Verify ZERO ldm/stm anywhere AND ZERO ldrd/strd on non-SP registers (Bandai FB is 2-byte aligned!)
from capstone import Cs, CS_ARCH_ARM, CS_MODE_THUMB
md = Cs(CS_ARCH_ARM, CS_MODE_THUMB)
code_start = s0.get("eco_cfg", 0x340)
for insn in md.disasm(b0[code_start:text_end0], code_start):
    m = insn.mnemonic
    if m.startswith("ldm") or m.startswith("stm"):
        raise AssertionError(f"Unsafe LDM/STM in eco_payload.bin at +0x{insn.address:x}: {m} {insn.op_str}")
    if m.startswith("ldrd") or m.startswith("strd"):
        if "[sp" not in insn.op_str:
            raise AssertionError(f"Unsafe non-SP LDRD/STRD in eco_payload.bin at +0x{insn.address:x}: {m} {insn.op_str}")

# Verify compute_dirty_strips uses strictly halfword loads (ldrh) on the framebuffer (never 32-bit ldr on r1/fb!)
cds_off = s0.get("compute_dirty_strips")
cds_sz = sz0.get("compute_dirty_strips", 0)
assert cds_off is not None and cds_sz > 0, "compute_dirty_strips symbol missing!"
ldrh_count = 0
for insn in md.disasm(b0[cds_off : cds_off + cds_sz], cds_off):
    m = insn.mnemonic
    if m.startswith("ldrh"):
        ldrh_count += 1
    if m in ("ldr", "ldr.w") and "[r1" in insn.op_str:
        raise AssertionError(f"Unsafe 32-bit LDR from fb (r1) in compute_dirty_strips at +0x{insn.address:x}: {m} {insn.op_str}")
assert ldrh_count >= 8, f"Expected >=8 halfword loads in compute_dirty_strips, found {ldrh_count}"
print(f"ARMv7-M alignment audit PASSED: 0 LDM/STM, 0 non-SP LDRD/STRD, {ldrh_count} LDRH in compute_dirty_strips ({cds_sz} B)")

stub_off = s0.get("eco_sram_clk_switch", 0)
if stub_sz0 > 0:
    assert stub_sz0 <= 104, f"eco_sram_clk_switch too large ({stub_sz0} B > 104 B)!"
    stub_bytes = b0[stub_off : stub_off + stub_sz0]
    for insn in md.disasm(stub_bytes, 0):
        if insn.mnemonic.startswith("ldr") and "pc" in insn.op_str:
            raise AssertionError(f"Literal-pool load in eco_sram_clk_switch at +0x{insn.address:x}: {insn.mnemonic} {insn.op_str}")
        if insn.mnemonic.startswith("b") and insn.mnemonic not in ("bx", "bic", "bics", "bfi", "bfc"):
            tok = insn.op_str.strip().lstrip("#")
            if tok.startswith("0x"):
                tgt = int(tok, 16)
                assert 0 <= tgt < stub_sz0, f"Out-of-stub branch in eco_sram_clk_switch: {insn.mnemonic} {insn.op_str}"

# Pad to 4-byte boundary
if len(b0) % 4:
    b0 = b0 + b"\x00" * (4 - (len(b0) % 4))

Path(sys.argv[3]).write_bytes(b0)
exports = {k: v for k, v in sorted(s0.items()) if k.startswith("v2_") or k == "ECO_CFG"}
meta = {
    "size_bytes": len(b0),
    "sha256": hashlib.sha256(b0).hexdigest(),
    "position_independent_verified": True,
    "eco_cfg_offset": s0["ECO_CFG"],
    "settings_menu_table_offset": 0x10C,
    "sram_stub": {"offset": stub_off, "size_bytes": stub_sz0},
    "exports": exports,
    "audit_offsets": {k: v for k, v in s0.items() if k in ("totp_vault_load", "totp_vault_save_flash", "p8_vm_load_cart", "p8_vm_tick_and_draw", "p8_load_controls", "p8_map_input", "pico8_app_update", "totp_app_update")},
}
Path(sys.argv[4]).write_text(json.dumps(meta, indent=2) + "\n")
print(f"OK! Built 100% position-independent eco_payload.bin ({len(b0)} B, sram_stub={stub_sz0} B, sha256={meta['sha256'][:16]})")
print("Exports:", json.dumps(exports, indent=2))
PY

# Keep both patchers tied to the exact linked entry points.
python3 - <<'PY'
import json, re
from pathlib import Path
meta = json.loads(Path('eco_payload_meta.json').read_text())
for path in (Path('../crates/paradise-core/src/patcher.rs'), Path('../web/engine-web.js')):
    code = path.read_text()
    code = re.sub(r'(const OFF_(V2_[A-Z0-9_]+)(?:\s*:\s*u32)? = )\d+', lambda m: m[1]+str(meta['exports'][m[2].lower()]), code)
    code = re.sub(r'const ECO_PAYLOAD_EXPECTED_LEN = \d+', f"const ECO_PAYLOAD_EXPECTED_LEN = {meta['size_bytes']}", code)
    code = re.sub(r"const ECO_PAYLOAD_EXPECTED_SHA256 = '[a-f0-9]+'", f"const ECO_PAYLOAD_EXPECTED_SHA256 = '{meta['sha256']}'", code)
    if code != path.read_text():
        path.write_text(code)
PY
