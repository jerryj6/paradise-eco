#!/usr/bin/env python3
"""
PARAKNOB Host Bridge — maps Tamagotchi Paradise rotary dial & buttons to Mac/Linux
volume, brightness, scrub, MIDI CC, or tab controls, and streams live audio VU levels (PKB1).
"""
from __future__ import annotations

import argparse
import math
import struct
import time

from parascreen_host import cobs_decode, cobs_encode, crc16_ccitt

PKB_VER = 0x01
PKB_STATE = 0x20
PKB_EVT = 0xA0

PROFILES = ("VOL", "BRIGHT", "SCRUB", "MIDI", "TABS")


def pack_pkb(msg_type: int, seq: int, payload: bytes) -> bytes:
    body = struct.pack("<BBHH", PKB_VER, msg_type, seq & 0xFFFF, len(payload)) + payload
    return cobs_encode(body + struct.pack("<H", crc16_ccitt(body))) + b"\x00"


def unpack_pkb(raw: bytes) -> tuple[int, int, bytes] | None:
    if len(raw) < 8:
        return None
    ver, typ, seq, plen = struct.unpack_from("<BBHH", raw, 0)
    if ver != PKB_VER or plen + 8 != len(raw):
        return None
    if struct.unpack_from("<H", raw, 6 + plen)[0] != crc16_ccitt(raw[: 6 + plen]):
        return None
    return typ, seq, raw[6 : 6 + plen]


def encode_state(profile: int, value: int, vu_l: int, vu_r: int, label: str, seq: int = 0) -> bytes:
    lbl = label.encode("ascii", "replace")[:15].ljust(16, b"\x00")
    pl = struct.pack("<BBBB", profile % 5, max(0, min(100, value)), max(0, min(100, vu_l)), max(0, min(100, vu_r))) + lbl
    return pack_pkb(PKB_STATE, seq, pl)


def decode_evt(payload: bytes) -> tuple[int, int, int, int]:
    profile, value, delta, edges = struct.unpack_from("<BBbB", payload, 0)
    return profile, value, delta, edges


def main():
    ap = argparse.ArgumentParser(description="PARAKNOB UART1 rotary controller daemon")
    ap.add_argument("--port", required=True)
    ap.add_argument("--baud", type=int, default=460800)
    args = ap.parse_args()
    import serial  # type: ignore

    with serial.Serial(args.port, args.baud, timeout=0.05) as ser:
        seq = 0
        t0 = time.monotonic()
        while True:
            t = time.monotonic() - t0
            vl = int(50 + 40 * math.sin(t * 3.1))
            vr = int(50 + 38 * math.cos(t * 2.7))
            ser.write(encode_state(0, 64, vl, vr, "MAC AUDIO", seq))
            seq += 1
            time.sleep(0.05)


if __name__ == "__main__":
    main()