"""Check the firmware decoder against zlib using private Neon builds or synthetic input."""
import ctypes
import random
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path


def blocks(path):
    rom = Path(path).read_bytes()
    arc = 0x111000
    assert rom[arc:arc+4] == b'ARC2'
    sec = arc + struct.unpack_from('<I', rom, arc + 36)[0]
    length = struct.unpack_from('<I', rom, sec)[0]
    seen = set()
    for (offset,) in struct.iter_unpack('<I', rom[sec:sec+length]):
        b = sec + offset
        if b in seen or not rom[b+4] & 8:
            continue
        seen.add(b)
        count = struct.unpack_from('<H', rom, b + 6)[0]
        data = b + struct.unpack_from('<I', rom, b + 20)[0]
        for i in range(count):
            pos, size = struct.unpack_from('<II', rom, data + 8*i)
            start = data + pos
            if rom[start:start+2] == bytes([0x53, 0xdf ^ 0x53]):
                yield count, bytes(x ^ 0x53 for x in rom[start+2:start+size])


def verify(decode, encoded):
    expected = zlib.decompress(encoded, -15)
    buf = ctypes.create_string_buffer(len(expected) + 8)
    buf[len(expected):] = b'\xa5' * 8
    assert decode(encoded, len(encoded), buf, len(expected)) == len(expected)
    assert buf.raw[:len(expected)] == expected
    if expected:
        assert decode(encoded, len(encoded), buf, len(expected)-1) == -1
    assert decode(encoded, len(encoded)-1, buf, len(expected)) == -1
    assert buf.raw[len(expected):] == b'\xa5' * 8


source = Path('firmware/eco_deflate.h').read_text().split('__attribute__((used))')[0]
source += '\n#endif\nint test(const uint8_t *p, unsigned n, uint8_t *q, unsigned cap) { return eco_inflate_raw(p,n,q,cap); }'
with tempfile.TemporaryDirectory() as tmp:
    library = Path(tmp) / 'inflate.so'
    subprocess.run(['cc', '-shared', '-fPIC', '-O2', '-x', 'c', '-', '-o', str(library)],
                   input=source, text=True, check=True)
    decode = ctypes.CDLL(str(library)).test
    decode.argtypes = [ctypes.c_char_p, ctypes.c_uint, ctypes.c_void_p, ctypes.c_uint]
    rand = random.Random(42)
    for raw in (b'', b'abc' * 1000, rand.randbytes(16384), bytes(range(19)) * 512):
        for level in (0, 1, 9):
            compressor = zlib.compressobj(level, wbits=-15)
            verify(decode, compressor.compress(raw) + compressor.flush())
    print('Stored, fixed and dynamic streams, truncated input and output bounds passed')
    for idx, path in enumerate(sys.argv[1:]):
        total = multi = 0
        for frames, data in blocks(path):
            verify(decode, data)
            total += 1
            multi += frames > 1
        print(total, 'Deflate frames,', multi, 'from multi-frame images')
        assert total > 0
        if idx == 0:
            assert multi == 0, 'First file must use --deflate-static-only'
