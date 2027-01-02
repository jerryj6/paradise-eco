#!/usr/bin/env python3
"""Read and optionally control output volume on macOS over ParaKnob's PKB1 link."""
from __future__ import annotations

import argparse
import struct
import subprocess
import sys
import time

from parascreen_host import cobs_decode, cobs_encode, crc16_ccitt

PKB_VER = 0x01
PKB_STATE = 0x20
PKB_EVT = 0xA0

NO_LEVEL = 255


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


def encode_state(value: int, vu_l: int, vu_r: int, label: str, seq: int = 0,
                 *, muted: bool = False, control: bool = False) -> bytes:
    lbl = label.encode("ascii", "replace")[:15].ljust(16, b"\x00")
    left = NO_LEVEL if vu_l == NO_LEVEL else max(0, min(100, vu_l))
    right = NO_LEVEL if vu_r == NO_LEVEL else max(0, min(100, vu_r))
    flags = int(muted) | (int(control) << 1)
    pl = struct.pack("<BBBB", 0, max(0, min(100, value)), left, right) + lbl + bytes([flags])
    return pack_pkb(PKB_STATE, seq, pl)


def decode_evt(payload: bytes) -> tuple[int, int, int, int]:
    profile, value, delta, edges = struct.unpack_from("<BBbB", payload, 0)
    return profile, value, delta, edges


def volume_state() -> tuple[int, bool]:
    script = '''set currentSettings to get volume settings
    return ((output volume of currentSettings) as text) & "," & ((output muted of currentSettings) as text)'''
    result = subprocess.run(["osascript", "-e", script], capture_output=True, text=True, timeout=2, check=True)
    volume, muted = result.stdout.strip().split(",")
    return int(volume), muted == "true"


def update_volume(value: int, muted: bool) -> None:
    level = max(0, min(100, value))
    subprocess.run(["osascript", "-e", f"set volume output volume {level}",
                    "-e", "set volume with output muted" if muted else "set volume without output muted"],
                   capture_output=True, timeout=2, check=True)


def main():
    ap = argparse.ArgumentParser(description="Connect ParaKnob to macOS output volume")
    ap.add_argument("--port", required=True)
    ap.add_argument("--baud", type=int, choices=(460800,), default=460800)
    ap.add_argument("--control-volume", action="store_true", help="Allow the Tama to change volume and mute")
    ap.add_argument("--step", type=int, choices=range(1, 21), default=4, metavar="1..20")
    args = ap.parse_args()
    if sys.platform != "darwin":
        ap.error("The volume bridge requires macOS")
    import serial

    with serial.Serial(args.port, args.baud, timeout=0.15, write_timeout=1) as ser:
        seq = 0
        rx = bytearray()
        discard = False
        last_packet = None
        last_poll = 0.0
        print("Volume control is " + ("enabled." if args.control_volume else "read-only."))
        while True:
            for byte in ser.read(ser.in_waiting or 1):
                if byte:
                    if len(rx) < 128 and not discard:
                        rx.append(byte)
                    else:
                        discard = True
                    continue
                frame = unpack_pkb(cobs_decode(bytes(rx))) if rx and not discard else None
                rx.clear()
                discard = False
                if not frame:
                    continue
                kind, event_seq, payload = frame
                if kind != PKB_EVT or len(payload) != 4 or last_packet == (event_seq, payload):
                    continue
                last_packet = (event_seq, payload)
                profile, _, delta, edges = decode_evt(payload)
                if args.control_volume and profile == 0 and (delta or edges & 8):
                    value, muted = volume_state()
                    update_volume(value + delta * args.step, not muted if edges & 8 else muted)
                    last_poll = 0.0
            now = time.monotonic()
            if now - last_poll >= 0.4:
                value, muted = volume_state()
                ser.write(encode_state(value, NO_LEVEL, NO_LEVEL, "MAC VOLUME", seq,
                                       muted=muted, control=args.control_volume))
                seq += 1
                last_poll = now


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
