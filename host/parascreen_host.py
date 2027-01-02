#!/usr/bin/env python3
"""
PARASCREEN Host Streamer — Mac / Linux 128x128 RGB565 sub-display over UART1 (PSC1).

Features:
  - 8x8 dirty-tile hashing (256 tiles across 128x128)
  - Per-tile optimal codec selector: solid FILL (4 B), RLE16, or RAW (130 B)
  - COBS + CRC-16/CCITT-FALSE framing matching firmware/eco_screen.h
  - Baud negotiation: 460800 -> 921600 -> 1500000 -> 2000000 bps
  - Bidirectional input event decoder (dial scroll, A, B, C, dial click)
  - Modes: mock (animated synth desktop), region (macOS/Linux capture via mss/PIL)
"""
from __future__ import annotations

import argparse
import math
import struct
import time
from dataclasses import dataclass

from PIL import Image, ImageDraw

PSC_VER = 0x01
PSC_HELLO = 0x01
PSC_SET_BAUD = 0x02
PSC_TILE_DELTA = 0x03
PSC_PING = 0x04

PSC_HELLO_ACK = 0x81
PSC_BAUD_ACK = 0x82
PSC_INPUT_EVT = 0x83
PSC_PONG = 0x84
PSC_STATS = 0x85

PSC_TILE_RAW = 0
PSC_TILE_RLE16 = 1
PSC_TILE_FILL = 2

BAUD_CODES = {460800: 0, 921600: 1, 1500000: 2, 2000000: 3}
MAX_RAW_CHUNK = 1800  # fits cleanly inside device PSC_RAW_CAP = 2304


def crc16_ccitt(data: bytes) -> int:
    crc = 0xFFFF
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if (crc & 0x8000) else (crc << 1) & 0xFFFF
    return crc


def cobs_encode(data: bytes) -> bytes:
    out = bytearray()
    code_idx = 0
    out.append(1)
    code = 1
    for b in data:
        if b == 0:
            out[code_idx] = code
            code_idx = len(out)
            out.append(1)
            code = 1
        else:
            out.append(b)
            code += 1
            if code == 0xFF:
                out[code_idx] = code
                code_idx = len(out)
                out.append(1)
                code = 1
    out[code_idx] = code
    return bytes(out)


def cobs_decode(data: bytes) -> bytes:
    out = bytearray()
    i = 0
    n = len(data)
    while i < n:
        code = data[i]
        i += 1
        if code == 0 or i + code - 1 > n:
            return b""
        out.extend(data[i : i + code - 1])
        i += code - 1
        if code < 0xFF and i < n:
            out.append(0)
    return bytes(out)


def pack_frame(msg_type: int, seq: int, payload: bytes) -> bytes:
    hdr = struct.pack("<BBHH", PSC_VER, msg_type, seq & 0xFFFF, len(payload))
    body = hdr + payload
    crc = crc16_ccitt(body)
    return cobs_encode(body + struct.pack("<H", crc)) + b"\x00"


def unpack_frame(raw: bytes) -> tuple[int, int, bytes] | None:
    if len(raw) < 8:
        return None
    ver, typ, seq, plen = struct.unpack_from("<BBHH", raw, 0)
    if ver != PSC_VER or plen + 8 != len(raw):
        return None
    rx_crc = struct.unpack_from("<H", raw, 6 + plen)[0]
    if rx_crc != crc16_ccitt(raw[: 6 + plen]):
        return None
    return typ, seq, raw[6 : 6 + plen]


BAYER_4X4 = (
    (0, 8, 2, 10),
    (12, 4, 14, 6),
    (3, 11, 1, 9),
    (15, 7, 13, 5),
)


def img_to_rgb565_grid(img: Image.Image, dither: bool = False) -> list[int]:
    """Converts any PIL image to 128x128 RGB565 uint16 list (16384 pixels) with optional Bayer 4x4 dithering."""
    im = img.convert("RGB").resize((128, 128), Image.Resampling.BILINEAR)
    px = im.tobytes()
    out = [0] * (128 * 128)
    for y in range(128):
        brow = BAYER_4X4[y & 3]
        row = y * 128
        for x in range(128):
            i = row + x
            r, g, b = px[i * 3], px[i * 3 + 1], px[i * 3 + 2]
            if dither:
                t = brow[x & 3] - 8  # -8..+7
                r = max(0, min(255, r + (t >> 1)))
                g = max(0, min(255, g + (t >> 2)))
                b = max(0, min(255, b + (t >> 1)))
            out[i] = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
    return out


def capture_live_frame(mode: str, region: tuple[int, int, int, int] | None, image_path: str | None, frame_idx: int) -> Image.Image:
    """Captures a live frame from screen region/cursor (via mss or PIL.ImageGrab), static image, or mock animation."""
    if mode == "image" and image_path:
        return Image.open(image_path).convert("RGB")
    if mode in ("region", "cursor"):
        try:
            import mss  # type: ignore
            with mss.mss() as sct:
                if region is not None:
                    left, top, width, height = region
                    mon = {"left": left, "top": top, "width": width, "height": height}
                else:
                    mon = sct.monitors[1]
                shot = sct.grab(mon)
                return Image.frombytes("RGB", shot.size, shot.bgra, "raw", "BGRX")
        except Exception:
            try:
                from PIL import ImageGrab
                bbox = (region[0], region[1], region[0] + region[2], region[1] + region[3]) if region else None
                return ImageGrab.grab(bbox=bbox).convert("RGB")
            except Exception as error:
                raise RuntimeError("Screen capture failed. Check screen recording permission and bounds.") from error
    return render_mock_mac_frame(frame_idx)


def encode_tile(pixels: list[int]) -> tuple[int, bytes]:
    """Selects optimal encoding (FILL / RLE16 / RAW) for 64 RGB565 pixels."""
    first = pixels[0]
    if all(p == first for p in pixels):
        return PSC_TILE_FILL, struct.pack("<H", first)

    runs = bytearray()
    n_pairs = 0
    i = 0
    while i < 64:
        col = pixels[i]
        j = i + 1
        while j < 64 and pixels[j] == col:
            j += 1
        runs.extend(struct.pack("<BH", j - i, col))
        n_pairs += 1
        i = j
        if 1 + n_pairs * 3 >= 128:
            break
    if i == 64 and (1 + n_pairs * 3) < 128:
        return PSC_TILE_RLE16, bytes([n_pairs]) + bytes(runs)
    return PSC_TILE_RAW, struct.pack("<64H", *pixels)


def decode_tile(enc: int, payload: bytes) -> tuple[list[int], int]:
    """Reference decoder matching eco_screen.h."""
    if enc == PSC_TILE_RAW:
        return list(struct.unpack_from("<64H", payload, 0)), 128
    if enc == PSC_TILE_FILL:
        c = struct.unpack_from("<H", payload, 0)[0]
        return [c] * 64, 2
    if enc == PSC_TILE_RLE16:
        npairs = payload[0]
        pos = 1
        out: list[int] = []
        for _ in range(npairs):
            run, col = struct.unpack_from("<BH", payload, pos)
            pos += 3
            out.extend([col] * run)
        assert len(out) == 64
        return out, pos
    raise ValueError(f"unknown tile enc {enc}")


@dataclass
class TileEncoderStats:
    frames: int = 0
    tiles_sent: int = 0
    wire_bytes: int = 0
    raw_frame_bytes: int = 0


class ParaScreenEncoder:
    def __init__(self):
        self.prev_tiles: list[tuple[int, ...] | None] = [None] * 256
        self.seq = 0
        self.stats = TileEncoderStats()

    def reset(self):
        self.prev_tiles = [None] * 256

    def encode_frame(self, rgb565: list[int], force_keyframe: bool = False) -> list[bytes]:
        dirty: list[tuple[int, int, bytes]] = []
        for tidx in range(256):
            tx = (tidx & 0x0F) * 8
            ty = (tidx >> 4) * 8
            tile = []
            for ry in range(8):
                base = (ty + ry) * 128 + tx
                tile.extend(rgb565[base : base + 8])
            tup = tuple(tile)
            if force_keyframe or self.prev_tiles[tidx] != tup:
                enc, blob = encode_tile(tile)
                dirty.append((tidx, enc, blob))
                self.prev_tiles[tidx] = tup

        if not dirty:
            return []

        packets: list[bytes] = []
        chunk = bytearray([0, 0])
        n_in_chunk = 0
        for tidx, enc, blob in dirty:
            entry = bytes([tidx, enc]) + blob
            if n_in_chunk == 255 or (n_in_chunk and len(chunk) + len(entry) > MAX_RAW_CHUNK):
                chunk[0] = n_in_chunk
                chunk[1] = 2 if force_keyframe and not packets else 0
                pkt = pack_frame(PSC_TILE_DELTA, self.seq, bytes(chunk))
                self.seq += 1
                packets.append(pkt)
                self.stats.wire_bytes += len(pkt)
                chunk = bytearray([0, 0])
                n_in_chunk = 0
            chunk.extend(entry)
            n_in_chunk += 1
            self.stats.tiles_sent += 1

        chunk[0] = n_in_chunk
        chunk[1] = 3 if force_keyframe and not packets else 1
        pkt = pack_frame(PSC_TILE_DELTA, self.seq, bytes(chunk))
        self.seq += 1
        packets.append(pkt)
        self.stats.wire_bytes += len(pkt)
        self.stats.frames += 1
        self.stats.raw_frame_bytes += 128 * 128 * 2
        return packets


def render_mock_mac_frame(frame_idx: int) -> Image.Image:
    """Renders a crisp mock macOS window + animated chart + cursor for testing."""
    img = Image.new("RGB", (128, 128), (12, 18, 30))
    d = ImageDraw.Draw(img)
    # macOS menu bar
    d.rectangle([0, 0, 127, 10], fill=(28, 38, 56))
    d.ellipse([4, 3, 8, 7], fill=(255, 95, 87))
    d.ellipse([12, 3, 16, 7], fill=(255, 189, 46))
    d.ellipse([20, 3, 24, 7], fill=(40, 200, 64))
    # Static code window (mostly unchanging -> killer RLE/delta ratio!)
    d.rectangle([6, 16, 121, 78], fill=(20, 28, 44), outline=(58, 130, 180))
    for i in range(4):
        w = 40 + ((i * 19) % 55)
        d.rectangle([12, 24 + i * 11, 12 + w, 29 + i * 11], fill=(120, 210, 240) if i % 2 == 0 else (250, 190, 90))
    # Animated mini bar chart
    for i in range(10):
        h = 6 + int(22 * (0.5 + 0.5 * math.sin(frame_idx * 0.45 + i * 0.6)))
        d.rectangle([8 + i * 11, 118 - h, 16 + i * 11, 118], fill=(46, 224, 150))
    # Moving cursor dot
    cx = 20 + int((frame_idx * 7) % 88)
    cy = 28 + int(16 * math.sin(frame_idx * 0.3))
    d.polygon([(cx, cy), (cx, cy + 9), (cx + 7, cy + 6)], fill=(255, 255, 255))
    return img


def estimate_fps_table(avg_wire_bytes_per_frame: float) -> dict[int, float]:
    # 8N1 = 10 bits/byte
    return {baud: round((baud / 10.0) / max(1.0, avg_wire_bytes_per_frame), 2) for baud in BAUD_CODES}


class SerialFrames:
    def __init__(self, port):
        self.port = port
        self.buffer = bytearray()
        self.overflow = False

    def read(self):
        for byte in self.port.read(min(512, self.port.in_waiting or 1)):
            if byte:
                if len(self.buffer) >= 128:
                    self.overflow = True
                if not self.overflow:
                    self.buffer.append(byte)
                continue
            msg = unpack_frame(cobs_decode(self.buffer)) if self.buffer and not self.overflow else None
            self.buffer.clear()
            self.overflow = False
            if msg:
                yield msg

    def expect(self, kind, prefix):
        deadline = time.monotonic() + 1
        while time.monotonic() < deadline:
            for found, _, data in self.read():
                if found == kind and data.startswith(prefix):
                    return
        raise RuntimeError("ParaScreen did not acknowledge setup. Open ParaScreen on the Tama and check the port.")


def main():
    ap = argparse.ArgumentParser(description="PARASCREEN UART1 sub-display streamer")
    ap.add_argument("--port", help="Serial device (e.g. /dev/cu.usbserial-0001)")
    ap.add_argument("--baud", type=int, default=921600, choices=sorted(BAUD_CODES))
    ap.add_argument("--mode", choices=("mock", "bench", "image", "region", "cursor"), default="bench")
    ap.add_argument("--image", help="Image path for --mode image")
    ap.add_argument("--region", help="Capture bbox LEFT,TOP,WIDTH,HEIGHT for --mode region")
    ap.add_argument("--dither", action="store_true", help="Enable Bayer 4x4 ordered dithering for RGB565")
    ap.add_argument("--frames", type=int, help="Stop after this many frames. Default is 30 offline, continuous with a port.")
    args = ap.parse_args()

    try:
        region = tuple(int(x) for x in args.region.split(",")) if args.region else None
    except ValueError:
        ap.error("--region needs four integers")
    if region is not None and (len(region) != 4 or min(region[2:]) <= 0):
        ap.error("--region needs left,top,width,height with positive dimensions")
    if args.frames is not None and args.frames <= 0:
        ap.error("--frames must be positive")
    if args.mode == "image" and not args.image:
        ap.error("--mode image requires --image")
    enc = ParaScreenEncoder()
    def capture(i):
        return img_to_rgb565_grid(capture_live_frame(args.mode, region, args.image, i), dither=args.dither)

    if args.port:
        import serial  # type: ignore

        with serial.Serial(args.port, 460800, timeout=0.02, write_timeout=1) as ser:
            link = SerialFrames(ser)
            ser.write(pack_frame(PSC_HELLO, 0, b"\x01\x00"))
            link.expect(PSC_HELLO_ACK, bytes((128, 128, 8, 0, PSC_VER)))
            if args.baud != 460800:
                baud_code = bytes([BAUD_CODES[args.baud]])
                ser.write(pack_frame(PSC_SET_BAUD, 1, baud_code))
                link.expect(PSC_BAUD_ACK, baud_code)
                ser.baudrate = args.baud
            i, next_sync, next_ping = 0, 0.0, 0.0
            print(f"ParaScreen connected at {args.baud} baud.")
            while args.frames is None or i < args.frames:
                now = time.monotonic()
                sync = now >= next_sync
                if sync:
                    next_sync = now + 10
                if now >= next_ping:
                    ser.write(pack_frame(PSC_PING, 0, struct.pack("<I", int(now * 1000) & 0xFFFFFFFF)))
                    next_ping = now + 1
                for pkt in enc.encode_frame(capture(i), force_keyframe=sync):
                    ser.write(pkt)
                for kind, _, data in link.read():
                    if kind == PSC_STATS and len(data) >= 16 and data[14] & 1 and not sync:
                        next_sync = 0.0
                    if kind == PSC_INPUT_EVT and len(data) == 4:
                        dial, edges, held, _ = struct.unpack("<bBBB", data)
                        print(f"INPUT_EVT dial={dial:+d} edges=0x{edges:02x} held=0x{held:02x}")
                i += 1
                time.sleep(max(0, 1 / 24 - (time.monotonic() - now)))
        return

    for i in range(args.frames or 30):
        enc.encode_frame(capture(i), force_keyframe=(i == 0))
    avg_b = enc.stats.wire_bytes / max(1, enc.stats.frames)
    print(f"Frames: {enc.stats.frames}, avg wire/frame: {avg_b:.1f} B")
    for baud, fps in estimate_fps_table(avg_b).items():
        print(f"  {baud:>7} baud -> {fps:6.2f} FPS theoretical")


if __name__ == "__main__":
    try:
        main()
    except RuntimeError as error:
        raise SystemExit(str(error)) from error
    except KeyboardInterrupt:
        pass
