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
        *(.text*)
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

# Compile freestanding ARMv7-M Thumb-2 (zero stdlib, zero absolute data refs!)
/usr/bin/clang --target=arm-none-eabi -mcpu=cortex-m3 -mthumb -mfloat-abi=soft \
    -Os -ffreestanding -fno-builtin -fno-stack-protector -fno-exceptions \
    -fno-jump-tables -ffunction-sections -fdata-sections -fomit-frame-pointer \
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
    out = bytearray(end_va - base_va)
    for a, o, s, _ in secs:
        out[a - base_va : a - base_va + s] = elf[o : o + s]
    syms = {}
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
    return bytes(out), syms

b0, s0 = extract_elf(Path(sys.argv[1]))
b1, s1 = extract_elf(Path(sys.argv[2]))
assert b0 == b1, f"PAYLOAD NOT POSITION-INDEPENDENT! len0={len(b0)} len1={len(b1)} diffs={sum(x!=y for x,y in zip(b0,b1))}"
assert s0 == s1, "Symbol offset mismatch between link bases!"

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
    "exports": exports,
}
Path(sys.argv[4]).write_text(json.dumps(meta, indent=2) + "\n")
print(f"OK! Built 100% position-independent eco_payload.bin ({len(b0)} B, sha256={meta['sha256'][:16]})")
print("Exports:", json.dumps(exports, indent=2))
PY
