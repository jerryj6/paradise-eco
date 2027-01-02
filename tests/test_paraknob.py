"""Unit tests for PARAKNOB PKB1 framing, state encoding & event decoding."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "host"))

import paraknob_host as pk
from parascreen_host import cobs_decode


def test_paraknob_roundtrip():
    pkt = pk.encode_state(78, pk.NO_LEVEL, pk.NO_LEVEL, "MAC VOLUME", seq=9, muted=True, control=True)
    res = pk.unpack_pkb(cobs_decode(pkt[:-1]))
    assert res is not None
    typ, seq, pl = res
    assert typ == pk.PKB_STATE and seq == 9 and len(pl) == 21
    assert pl[:4] == bytes((0, 78, 255, 255))
    assert pl[4:20].rstrip(b"\x00") == b"MAC VOLUME"
    assert pl[20] == 3

    evt_pkt = pk.pack_pkb(pk.PKB_EVT, 3, pk.struct.pack("<BBbB", 0, 72, -2, 8))
    typ, _s, epl = pk.unpack_pkb(cobs_decode(evt_pkt[:-1]))
    assert typ == pk.PKB_EVT
    assert pk.decode_evt(epl) == (0, 72, -2, 8)
