#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"

python3 flashapp_src/gen_eco_assets.py

PROFILE_FLAGS=()
FLASHAPP_OUTPUT=flashapp.bin
if [[ "${1:-}" == "--profile" ]]; then
    if [[ "$#" != 2 || "$2" != /* ]]; then
        echo "Usage: $0 --profile /absolute/path/to/capture.bin" >&2
        exit 2
    fi
    PROFILE_FLAGS=(-DFW_FLASH_PROFILE)
    FLASHAPP_OUTPUT="$2"
fi
TMPDIR_BUILD="$(mktemp -d)"
trap 'rm -rf "$TMPDIR_BUILD"' EXIT

# Exact Cortex-M3 flags from upstream mameise/Paramix-Studio flash/src/build.sh (GPL-3.0)
/usr/bin/clang --target=thumbv7m-none-eabi -mcpu=cortex-m3 -mthumb -ffreestanding -nostdlib \
    -Os -fno-common -DFW_PRECHECK -DFAST_UART -DFW_IDLE -DFW_BAUD -DFW_BATCH_READ \
    "${PROFILE_FLAGS[@]}" -c flashapp_src/fw.c -o "$TMPDIR_BUILD/fw.o"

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

if [[ "$LLD" == *rust-lld ]]; then
    "$LLD" -flavor gnu -T flashapp_src/link.ld --no-rosegment "$TMPDIR_BUILD/fw.o" -o "$TMPDIR_BUILD/fw.elf"
else
    "$LLD" -T flashapp_src/link.ld --no-rosegment "$TMPDIR_BUILD/fw.o" -o "$TMPDIR_BUILD/fw.elf"
fi

python3 - "$TMPDIR_BUILD/fw.elf" "$FLASHAPP_OUTPUT" <<'PY'
import sys, struct, hashlib
from pathlib import Path
from capstone import Cs, CS_ARCH_ARM, CS_MODE_THUMB

elf = Path(sys.argv[1]).read_bytes()
e_shoff = struct.unpack_from("<I", elf, 0x20)[0]
e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHH", elf, 0x2E)
shstr_off = struct.unpack_from("<I", elf, e_shoff + e_shstrndx * e_shentsize + 0x10)[0]

def shname(i):
    end = elf.index(b"\x00", shstr_off + i)
    return elf[shstr_off + i : end].decode("ascii", "replace")

secs = []
text_secs = []
for i in range(e_shnum):
    base = e_shoff + i * e_shentsize
    n_idx, stype, flags, addr, off, size = struct.unpack_from("<6I", elf, base)
    name = shname(n_idx)
    if (flags & 2) and stype != 8 and size > 0:
        secs.append((addr, off, size, name))
        if flags & 4:  # SHF_EXECINSTR
            text_secs.append((addr, off, size, name))

secs.sort()
base_va = secs[0][0]
assert base_va == 0, f"Expected flashapp base VA 0, got 0x{base_va:x}"
end_va = max(a + s for a, _, s, _ in secs)
assert end_va <= 0x10000, f"flashapp.bin exceeds 64 KiB PDLO RAM image ({end_va} B)"
out = bytearray(end_va)
for a, o, s, _ in secs:
    out[a : a + s] = elf[o : o + s]

# Cortex-M3 forbidden instruction check (DSP / saturating / packing / FPU)
md = Cs(CS_ARCH_ARM, CS_MODE_THUMB)
BAD_PREFIXES = (
    "smul", "smla", "smlal", "smus", "smuad", "smusd", "smlsd", "smmul", "smmla",
    "qadd", "qsub", "qdadd", "qdsub", "ssat16", "usat16", "pkhbt", "pkhtb",
    "uadd", "usub", "sadd", "ssub", "uqadd", "uqsub", "shadd", "uhadd", "sel", "usad",
    "uxtab16", "sxtab16", "uxtb16", "sxtb16", "vldr", "vstr", "vmov", "vadd", "vmul",
)
# Exclude the 4-word Cortex-M vector table at 0x00..0x0F if present
for a, o, s, nm in text_secs:
    code = elf[o : o + s]
    start = 0x10 if a == 0 and s > 0x10 else 0
    for insn in md.disasm(code[start:], a + start):
        m = insn.mnemonic
        if any(m.startswith(p) for p in BAD_PREFIXES):
            raise AssertionError(f"Cortex-M4-only instruction in {nm} at 0x{insn.address:04x}: {m} {insn.op_str}")

out_bytes = bytes(out)
Path(sys.argv[2]).write_bytes(out_bytes)
sha = hashlib.sha256(out_bytes).hexdigest()
print(f"OK! Built English Paradise Eco flashapp.bin ({len(out_bytes)} B, sha256={sha})")
print(f"    Cortex-M3 instruction audit PASSED across {len(text_secs)} executable section(s)")
PY

if [[ "$FLASHAPP_OUTPUT" == flashapp.bin ]]; then
    cp flashapp.bin ../web/assets/flashapp.bin
fi
