#!/usr/bin/env python3
"""
PARADOCKS Host Daemon — streams Mac/Linux system stats, Now Playing + 48x48 RGB565
album art, CI/build status, and AI-agent approval prompts over UART1 (PDK1).
"""
from __future__ import annotations

import argparse
import struct
import subprocess
import sys
import time
from datetime import datetime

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
                     mtg_mins: int, mtg_title: str, seq: int = 0, *, demo: bool = False) -> bytes:
    flags = int(charging) | (0x80 if demo else 0)
    pl = struct.pack("<BBBBBBH", cpu, ram, batt, flags, hour, minute, mtg_mins)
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


def read_music() -> tuple[bool, int, str, str] | None:
    # Ask Music only when the user enables the integration. An unavailable
    # app, inaccessible track or denied Apple Events permission yields no data.
    script = """
    if application "Music" is not running then return ""
    tell application "Music"
        if player state is stopped then return ""
        set activeTrack to current track
        set trackDuration to duration of activeTrack
        set trackProgress to 0
        if trackDuration > 0 then set trackProgress to ((player position / trackDuration) * 100) as integer
        set playingFlag to (player state is playing) as text
        return playingFlag & linefeed & (trackProgress as text) & linefeed & (name of activeTrack) & linefeed & (artist of activeTrack)
    end tell
    """
    result = subprocess.run(["osascript", "-e", script], capture_output=True, text=True, timeout=3, check=False)
    fields = result.stdout.splitlines()
    if result.returncode or len(fields) != 4:
        return None
    try:
        return fields[0] == "true", max(0, min(100, int(fields[1]))), fields[2], fields[3]
    except ValueError:
        return None


def live_stats(psutil, seq: int = 0) -> bytes:
    battery = psutil.sensors_battery() if hasattr(psutil, "sensors_battery") else None
    clock = datetime.now()
    return encode_sys_stats(round(psutil.cpu_percent()), round(psutil.virtual_memory().percent),
                            round(battery.percent) if battery else 255,
                            bool(battery and battery.power_plugged),
                            clock.hour, clock.minute, 0, "", seq)


def main():
    ap = argparse.ArgumentParser(description="Send live computer metrics to ParaDocks")
    ap.add_argument("--port", required=True)
    ap.add_argument("--baud", type=int, choices=(460800,), default=460800)
    ap.add_argument("--music", action="store_true", help="Include current track and playback progress from Music on macOS")
    ap.add_argument("--album-art", help="Optional local album-art image to display with the media status")
    ap.add_argument("--demo", action="store_true", help="Send explicitly labeled sample data")
    args = ap.parse_args()
    if args.music and sys.platform != "darwin":
        ap.error("--music requires macOS")
    import serial
    if not args.demo:
        import psutil
        psutil.cpu_percent()

    art = None
    if args.demo:
        art = make_demo_cover()
    elif args.album_art:
        with Image.open(args.album_art) as cover:
            art = cover.copy()

    with serial.Serial(args.port, args.baud, timeout=0.5, write_timeout=1) as ser:
        print(f"ParaDocks is sending {'demo data' if args.demo else 'live metrics'} on {args.port}.")
        seq = 0
        last_track = None
        last_art = -60.0
        next_music = 0.0
        while True:
            if args.demo:
                ser.write(encode_sys_stats(34, 58, 91, True, 16, 45, 25, "Example", seq, demo=True))
                track = (True, 55, "Demo track", "Demo artist")
            else:
                ser.write(live_stats(psutil, seq))
                track = last_track
                if args.music and time.monotonic() >= next_music:
                    try:
                        track = read_music()
                    except subprocess.TimeoutExpired:
                        track = None
                    next_music = time.monotonic() + 2
            if track:
                ser.write(encode_now_playing(*track, seq + 1))
            elif last_track:
                ser.write(encode_now_playing(False, 0, "No track", "", seq + 1))
            now = time.monotonic()
            if art and track and (now - last_art >= 5 or not last_track or track[2:] != last_track[2:]):
                for packet in encode_art_chunks(art, seq_start=seq + 2):
                    ser.write(packet)
                    time.sleep(0.025)
                last_art = now
            last_track = track
            seq += 32
            time.sleep(0.6)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
