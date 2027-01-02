#!/usr/bin/env python3
"""
PARADOCKS Host Daemon — streams Mac/Linux system stats, Now Playing + 48x48 RGB565
album art, CI/build status, and AI-agent approval prompts over UART1 (PDK1).
"""
from __future__ import annotations

import argparse
import struct
import time

from PIL import Image, ImageDraw
from parascreen_host import cobs_decode, crc16_ccitt, cobs_encode

PDK_VER = 0x01
PDK_SYS_STATS = 0x10
PDK_NOW_PLAYING = 0x11
PDK_ART_CHUNK = 0x12
PDK_CI_STATUS = 0x13
PDK_AGENT_PROMPT = 0x14
PDK_ACTION = 0x90


def pack_pdk(msg_type: int, seq: int, payload: bytes) -> bytes:
    hdr = struct.pack("<BBHH", PDK_VER, msg_type, seq & 0xFFFF, len(payload))
    body = hdr + payload
    return cobs_encode(body + struct.pack("<H", crc16_ccitt(body))) + b"\x00"


def unpack_pdk(raw: bytes) -> tuple[int, int, bytes] | None:
    if len(raw) < 8:
        return None
    ver, typ, seq, plen = struct.unpack_from("<BBHH", raw, 0)
    if ver != PDK_VER or plen + 8 != len(raw):
        return None
    if struct.unpack_from("<H", raw, 6 + plen)[0] != crc16_ccitt(raw[: 6 + plen]):
        return None
    return typ, seq, raw[6 : 6 + plen]


def fix_str(s: str, n: int) -> bytes:
    return s.encode("ascii", "replace")[: n - 1].ljust(n, b"\x00")


def encode_sys_stats(cpu: int, ram: int, batt: int, charging: bool, hour: int, minute: int,
                     mtg_mins: int, mtg_title: str, seq: int = 0) -> bytes:
    pl = struct.pack("<BBBBBBH", cpu, ram, batt, 1 if charging else 0, hour, minute, mtg_mins)
    pl += fix_str(mtg_title, 20)
    return pack_pdk(PDK_SYS_STATS, seq, pl)


def encode_now_playing(playing: bool, progress: int, title: str, artist: str, seq: int = 0) -> bytes:
    pl = struct.pack("<BBH", 1 if playing else 0, progress, 0) + fix_str(title, 24) + fix_str(artist, 20)
    return pack_pdk(PDK_NOW_PLAYING, seq, pl)


def encode_art_chunks(img: Image.Image, chunk_bytes: int = 384, seq_start: int = 10) -> list[bytes]:
    im = img.convert("RGB").resize((48, 48), Image.Resampling.BILINEAR)
    px = im.tobytes()
    buf = bytearray()
    for i in range(48 * 48):
        r, g, b = px[i * 3], px[i * 3 + 1], px[i * 3 + 2]
        c = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
        buf.extend(struct.pack("<H", c))
    pkts = []
    seq = seq_start
    for off in range(0, len(buf), chunk_bytes):
        sub = bytes(buf[off : off + chunk_bytes])
        pl = struct.pack("<HH", off, len(sub)) + sub
        pkts.append(pack_pdk(PDK_ART_CHUNK, seq, pl))
        seq += 1
    return pkts


def encode_ci_status(status: int, branch: str, label: str, seq: int = 0) -> bytes:
    return pack_pdk(PDK_CI_STATUS, seq, struct.pack("<BB", status, 0) + fix_str(branch, 16) + fix_str(label, 20))


def encode_agent_prompt(waiting: bool, severity: int, title: str, summary: str, seq: int = 0) -> bytes:
    pl = struct.pack("<BB", 1 if waiting else 0, severity) + fix_str(title, 20) + fix_str(summary, 36)
    return pack_pdk(PDK_AGENT_PROMPT, seq, pl)


def make_demo_cover() -> Image.Image:
    im = Image.new("RGB", (48, 48), (15, 10, 42))
    d = ImageDraw.Draw(im)
    d.ellipse([8, 6, 40, 38], fill=(255, 140, 50))
    d.rectangle([0, 26, 47, 47], fill=(20, 12, 56))
    for x in range(0, 48, 6):
        d.line([(24, 26), (x, 47)], fill=(255, 70, 180))
    return im


def main():
    ap = argparse.ArgumentParser(description="PARADOCKS UART1 desk companion daemon")
    ap.add_argument("--port", required=True)
    ap.add_argument("--baud", type=int, default=460800)
    args = ap.parse_args()
    import serial  # type: ignore

    with serial.Serial(args.port, args.baud, timeout=0.05) as ser:
        for pkt in encode_art_chunks(make_demo_cover()):
            ser.write(pkt)
        ser.write(encode_now_playing(True, 55, "Resonance", "HOME", 1))
        ser.write(encode_sys_stats(34, 58, 91, True, 16, 45, 25, "Standup", 2))
        ser.write(encode_ci_status(2, "feat/suite", "ALL TESTS PASS", 3))
        time.sleep(0.2)


if __name__ == "__main__":
    main()