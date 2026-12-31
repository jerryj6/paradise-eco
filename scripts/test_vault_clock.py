"""Compare the actual firmware calendar converter with UTC, including u32 rollover."""
import ctypes
import datetime as dt
from pathlib import Path
import subprocess
import tempfile

source = Path('firmware/eco_totp.h').read_text()
start = source.index('static uint32_t eco_civil_to_unix')
body = source[start:source.index('\n}', start)+2].removeprefix('static ')
with tempfile.TemporaryDirectory() as tmp:
    lib = Path(tmp)/'clock.so'
    subprocess.run(['cc', '-std=c11', '-shared', '-fPIC', '-O2', '-x', 'c', '-', '-o', str(lib)],
                   input='#include <stdint.h>\n'+body, text=True, check=True)
    convert = ctypes.CDLL(str(lib)).eco_civil_to_unix
    convert.argtypes = [ctypes.c_int32] + [ctypes.c_uint32]*5 + [ctypes.c_int32, ctypes.POINTER(ctypes.c_uint32)]
    convert.restype = ctypes.c_uint32
    out = ctypes.c_uint32()
    date = dt.date(1970, 1, 1)
    n = 0
    while date <= dt.date(2106, 2, 8):
        for offset in (-12, 0, 14):
            args = (date.year, date.month, date.day, 0, 0, 0)
            expected = int(dt.datetime(*args, tzinfo=dt.timezone.utc).timestamp()) - 3600*offset
            ok = convert(*args, offset, ctypes.byref(out))
            assert ok == (0 <= expected <= 0xffffffff) and (not ok or out.value == expected), (args, offset)
            n += 1
        date += dt.timedelta(days=1)
    for bad in [(2025,2,29,0,0,0), (2100,2,29,0,0,0), (2026,4,31,0,0,0),
                (2026,0,1,0,0,0), (2026,1,1,24,0,0), (2026,1,1,0,60,0),
                (2026,1,1,0,0,60), (2106,2,7,6,28,16)]:
        assert not convert(*bad, 0, ctypes.byref(out)), bad
    assert convert(2106,2,7,6,28,15,0,ctypes.byref(out)) and out.value == 0xffffffff
    print(f'{n} calendar and offset cases plus invalid dates and rollover passed')
