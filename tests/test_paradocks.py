"""Unit tests for PARADOCKS PDK1 protocol framing & payloads."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "host"))

import paradocks_host as pd
from parascreen_host import cobs_decode


def test_paradocks_packets_and_art_chunks():
    s = pd.encode_sys_stats(42, 65, 88, True, 15, 5, 18, "Sync")
    typ, _seq, pl = pd.unpack_pdk(cobs_decode(s[:-1]))
    assert typ == pd.PDK_SYS_STATS and len(pl) == 28

    np = pd.encode_now_playing(True, 60, "Resonance", "HOME")
    typ, _seq, pl = pd.unpack_pdk(cobs_decode(np[:-1]))
    assert typ == pd.PDK_NOW_PLAYING and len(pl) == 48

    ci = pd.encode_ci_status(2, "main", "PASS")
    typ, _seq, pl = pd.unpack_pdk(cobs_decode(ci[:-1]))
    assert typ == pd.PDK_CI_STATUS and len(pl) == 38

    ag = pd.encode_agent_prompt(True, 1, "git push", "Deploy release v2?")
    typ, _seq, pl = pd.unpack_pdk(cobs_decode(ag[:-1]))
    assert typ == pd.PDK_AGENT_PROMPT and len(pl) == 58

    chunks = pd.encode_art_chunks(pd.make_demo_cover())
    assert len(chunks) == 12  # 4608 / 384 = 12
    total = 0
    for c in chunks:
        typ, _seq, pl = pd.unpack_pdk(cobs_decode(c[:-1]))
        assert typ == pd.PDK_ART_CHUNK
        total += len(pl) - 4
    assert total == 48 * 48 * 2