#!/usr/bin/env python3
"""Unit tests for TAMAMINE TMM1 wire protocol, COBS, CRC-16, Stratum parser, and fault injection."""
import random
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "host"))
import tamamine_bridge as tb


def test_cobs_roundtrip_and_zero_free():
    rng = random.Random(42)
    cases = [b"", b"\x00", b"\x00" * 16, bytes(range(256)), b"\x01" * 300]
    for _ in range(50):
        cases.append(bytes(rng.getrandbits(8) for _ in range(rng.randint(1, 220))))
    for data in cases:
        enc = tb.cobs_encode(data)
        assert b"\x00" not in enc
        assert tb.cobs_decode(enc) == data


def test_frame_crc_and_corruption_rejection():
    pl = b"GENESIS\x00\x01\x02\x03"
    frame = tb.pack_frame(tb.MSG_PING, 0x1234, pl)
    assert frame.endswith(b"\x00")
    dec = tb.FrameStreamDecoder()
    got = dec.feed(frame)
    assert got == [(tb.MSG_PING, 0x1234, pl)]
    assert dec.crc_errors == 0

    # Flip one bit inside payload -> must reject!
    bad = bytearray(frame)
    bad[4] ^= 0x01
    assert dec.feed(bytes(bad)) == []
    assert dec.crc_errors == 1


def test_mock_bridge_genesis_share_accept_and_reject():
    rx_dev = bytearray()
    tx_dev = bytearray()
    src = tb.GenesisMockSource(start_offset=5, window=16)
    bridge = tb.TamaMineBridge(lambda: bytes(tx_dev) if not tx_dev.clear() else b"", lambda b: rx_dev.extend(b), src)

    # Device sends HELLO -> host sends Genesis job
    dev_buf = bytearray()
    def dev_send(mtype, seq, pl):
        tx_dev.extend(tb.pack_frame(mtype, seq, pl))

    # Re-wire clean queues
    h2d, d2h = bytearray(), bytearray()
    def read_d2h():
        out = bytes(d2h); d2h.clear(); return out
    bridge = tb.TamaMineBridge(read_d2h, lambda b: h2d.extend(b), src)
    d2h.extend(tb.pack_frame(tb.MSG_HELLO, 1, struct.pack("<BBHI", 1, 96, 3, 460800)))
    bridge.step()
    assert bridge.device_hello["mhz"] == 96

    dev_dec = tb.FrameStreamDecoder()
    frames = dev_dec.feed(bytes(h2d)); h2d.clear()
    assert len(frames) == 1 and frames[0][0] == tb.MSG_JOB
    jid = struct.unpack_from("<I", frames[0][2], 0)[0]
    assert jid == 1

    # Valid Genesis #0 share
    gen_hdr = src.GENESIS_HDR76 + struct.pack("<I", src.GENESIS_NONCE)
    gen_hash = tb.sha256d_header(gen_hdr)
    assert gen_hash[::-1].hex() == "000000000019d6689c085ae165831e934ff763ae46a2a6c172b3f1b60a8ce26f"
    d2h.extend(tb.pack_frame(tb.MSG_SHARE, 2, struct.pack("<II", jid, src.GENESIS_NONCE) + gen_hash))
    bridge.step()
    ack_frames = dev_dec.feed(bytes(h2d)); h2d.clear()
    assert ack_frames[0][0] == tb.MSG_SHARE_ACK
    assert struct.unpack_from("<IBI", ack_frames[0][2], 0) == (jid, 1, src.GENESIS_NONCE)
    assert bridge.accepted == 1 and bridge.rejected == 0

    # Bad share (wrong nonce) -> rejected!
    d2h.extend(tb.pack_frame(tb.MSG_SHARE, 3, struct.pack("<II", jid, 12345) + gen_hash))
    bridge.step()
    ack_frames = dev_dec.feed(bytes(h2d)); h2d.clear()
    assert struct.unpack_from("<IBI", ack_frames[0][2], 0)[1] == 0
    assert bridge.rejected == 1

    # Telemetry + JOB_DONE -> issues job #2
    d2h.extend(tb.pack_frame(tb.MSG_TELEMETRY, 4, struct.pack("<IIIIHHHB", jid, 1024, 3800000, 0x00112233, 4120, 0, 0, 3)))
    d2h.extend(tb.pack_frame(tb.MSG_JOB_DONE, 5, struct.pack("<I", jid)))
    bridge.step()
    assert bridge.total_hashes == 1024
    assert bridge.last_telemetry["batt_mv"] == 4120
    frames2 = dev_dec.feed(bytes(h2d)); h2d.clear()
    assert frames2[0][0] == tb.MSG_JOB and struct.unpack_from("<I", frames2[0][2], 0)[0] == 2


def test_stratum_job_builder_math():
    cli = tb.StratumV1Client("127.0.0.1", 3333, "u.w")
    cli.extranonce1 = "deadbeef"
    cli.extranonce2_size = 4
    cli.difficulty = 0.001
    cli.latest_notify = [
        "job42",
        "00" * 32,
        "0100000001" + "00" * 32 + "ffffffff0401020304",
        "ffffffff01" + "00" * 8 + "00000000",
        ["11" * 32],
        "20000000",
        "1d00ffff",
        "65000000",
        True,
    ]
    job = cli.build_job(7)
    assert job is not None and len(job.hdr76) == 76
    pl = tb.precompute_job_payload(job.job_id, job.hdr76, 0, 1024, job.target_h7_le)
    assert len(pl) == 112
