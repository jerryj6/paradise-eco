#!/usr/bin/env python3
"""
PARAMEDIA Packer — converts animated `.gif` (via Pillow) or `.mp4`/`.webm` (via ffmpeg)
into compact `PMV1` delta-RLE flash banks for Tamagotchi Paradise (`c->media_bank_va`).
"""
from __future__ import annotations

import argparse
import shutil
import struct
import subprocess
from pathlib import Path

from PIL import Image, ImageSequence

PMV1_MAGIC = 0x31564D50


def rgb888_to_rgb565(r: int, g: int, b: int) -> int:
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)


def encode_delta_rle(prev: list[int] | None, cur: list[int], indexed: bool) -> bytes:
    """Encodes 16384 pixels using eco_media.h delta-RLE opcodes."""
    out = bytearray()
    n = len(cur)
    i = 0
    while i < n:
        if prev is not None and cur[i] == prev[i]:
            j = i + 1
            while j < n and (j - i) < 128 and cur[j] == prev[j]:
                j += 1
            out.append((j - i) - 1)  # 0x00..0x7F: SKIP
            i = j
            continue

        # Measure repeat run
        val = cur[i]
        rj = i + 1
        while rj < n and (rj - i) < 64 and cur[rj] == val:
            rj += 1
        rlen = rj - i
        if rlen >= 3 or (not indexed and rlen >= 2):
            out.append(0x80 | (rlen - 1))
            if indexed:
                out.append(val & 0xFF)
            else:
                out.extend(struct.pack("<H", val))
            i = rj
            continue

        # Literal run (stop when next becomes unchanged or a >=3 repeat starts)
        lit = [val]
        j = i + 1
        while j < n and len(lit) < 64:
            if prev is not None and cur[j] == prev[j]:
                break
            if j + 2 < n and cur[j] == cur[j + 1] == cur[j + 2]:
                break
            lit.append(cur[j])
            j += 1
        out.append(0xC0 | (len(lit) - 1))
        if indexed:
            out.extend(bytes(v & 0xFF for v in lit))
        else:
            out.extend(struct.pack(f"<{len(lit)}H", *lit))
        i = j
    return bytes(out)


def decode_delta_rle(prev: list[int], blob: bytes, indexed: bool, palette: list[int] | None = None) -> list[int]:
    """Reference decoder matching firmware/eco_media.h."""
    out = list(prev)
    px = 0
    pos = 0
    total = len(out)
    while px < total:
        op = blob[pos]
        pos += 1
        if op < 0x80:
            px += op + 1
        elif op < 0xC0:
            run = (op & 0x3F) + 1
            if indexed:
                assert palette is not None
                col = palette[blob[pos]]
                pos += 1
            else:
                col = struct.unpack_from("<H", blob, pos)[0]
                pos += 2
            for _ in range(run):
                if px < total:
                    out[px] = col
                    px += 1
        else:
            lit = (op & 0x3F) + 1
            for _ in range(lit):
                if indexed:
                    assert palette is not None
                    col = palette[blob[pos]]
                    pos += 1
                else:
                    col = struct.unpack_from("<H", blob, pos)[0]
                    pos += 2
                if px < total:
                    out[px] = col
                    px += 1
    return out


def pack_frames_to_clip(name: str, frames: list[Image.Image], fps: int = 12, mode: int = 0) -> tuple[bytes, bytes, list[bytes]]:
    """Quantizes frames to shared 256-color RGB565 palette (mode=0) or RGB565 (mode=1)."""
    resized = [im.convert("RGB").resize((128, 128), Image.Resampling.BILINEAR) for im in frames]
    palette_bytes = b""
    encoded_frames: list[bytes] = []
    if mode == 0:
        # Build shared adaptive 256-color palette from stacked sample sheet
        sample_rows = min(len(resized), 8)
        sheet = Image.new("RGB", (128, 128 * sample_rows))
        for i in range(sample_rows):
            sheet.paste(resized[(i * len(resized)) // sample_rows], (0, i * 128))
        qsheet = sheet.quantize(colors=256, method=Image.Quantize.MEDIANCUT)
        raw_pal = qsheet.getpalette()[: 256 * 3]
        raw_pal += [0] * (256 * 3 - len(raw_pal))
        pal565 = [rgb888_to_rgb565(raw_pal[i * 3], raw_pal[i * 3 + 1], raw_pal[i * 3 + 2]) for i in range(256)]
        palette_bytes = struct.pack("<256H", *pal565)
        prev: list[int] | None = None
        for index, im in enumerate(resized):
            if index % 4 == 0:
                prev = None
            qi = im.quantize(palette=qsheet, dither=Image.Dither.NONE)
            cur = list(qi.tobytes())
            encoded_frames.append(encode_delta_rle(prev, cur, True))
            prev = cur
    else:
        prev = None
        for index, im in enumerate(resized):
            if index % 4 == 0:
                prev = None
            raw = im.tobytes()
            cur = [rgb888_to_rgb565(raw[i * 3], raw[i * 3 + 1], raw[i * 3 + 2]) for i in range(128 * 128)]
            encoded_frames.append(encode_delta_rle(prev, cur, False))
            prev = cur
    return name.encode("ascii", "replace")[:11].ljust(12, b"\x00"), palette_bytes, encoded_frames


def build_pmv1(clips: list[tuple[str, list[Image.Image], int, int]]) -> bytes:
    """Packs multiple (name, pil_frames, fps, mode) into PMV1 binary bank."""
    hdr_sz = 12
    clip_tbl_sz = len(clips) * 24
    body_off = hdr_sz + clip_tbl_sz
    clip_headers = bytearray()
    body = bytearray()

    for name, frames, fps, mode in clips:
        nm, pal_bytes, enc_frames = pack_frames_to_clip(name, frames, fps=fps, mode=mode)
        off_pal = 0
        if mode == 0:
            while (body_off + len(body)) % 4:
                body.append(0)
            off_pal = body_off + len(body)
            body.extend(pal_bytes)
        while (body_off + len(body)) % 4:
            body.append(0)
        off_ftbl = body_off + len(body)
        ftbl_pos = len(body)
        body.extend(b"\x00" * (len(enc_frames) * 4))
        for i, ef in enumerate(enc_frames):
            f_off = body_off + len(body)
            struct.pack_into("<I", body, ftbl_pos + i * 4, f_off)
            body.extend(ef)
        clip_headers.extend(struct.pack("<12sBBHII", nm, fps, mode, len(enc_frames), off_pal, off_ftbl))

    hdr = struct.pack("<IHHI", PMV1_MAGIC, len(clips), 4, hdr_sz)
    out = hdr + bytes(clip_headers) + bytes(body)
    while len(out) % 4:
        out += b"\x00"
    return out


def load_gif(path: Path, max_frames: int = 48) -> tuple[list[Image.Image], int]:
    im = Image.open(path)
    frames = [f.copy().convert("RGB") for _, f in zip(range(max_frames), ImageSequence.Iterator(im))]
    dur_ms = im.info.get("duration", 100) or 100
    fps = max(1, min(30, round(1000.0 / dur_ms)))
    return frames, fps


def load_video_ffmpeg(path: Path, fps: int = 10, max_frames: int = 60) -> list[Image.Image]:
    ff = shutil.which("ffmpeg") or str(Path.home() / ".local/bin/ffmpeg")
    cmd = [
        ff, "-v", "error", "-i", str(path),
        "-vf", f"fps={fps},scale=128:128:force_original_aspect_ratio=increase,crop=128:128",
        "-frames:v", str(max_frames), "-f", "rawvideo", "-pix_fmt", "rgb24", "-",
    ]
    raw = subprocess.check_output(cmd)
    sz = 128 * 128 * 3
    return [Image.frombytes("RGB", (128, 128), raw[i : i + sz]) for i in range(0, len(raw) - sz + 1, sz)]


def main():
    ap = argparse.ArgumentParser(description="Convert .gif / .mp4 / .webm into PMV1 bank for PARAMEDIA")
    ap.add_argument("input", type=Path)
    ap.add_argument("-o", "--output", type=Path, required=True)
    ap.add_argument("--mode", type=int, choices=(0, 1), default=0, help="0=indexed256+dRLE, 1=RGB565+dRLE")
    ap.add_argument("--fps", type=int, default=10)
    ap.add_argument("--max-frames", type=int, default=48)
    args = ap.parse_args()
    if args.input.suffix.lower() == ".gif":
        frames, fps = load_gif(args.input, args.max_frames)
    else:
        frames = load_video_ffmpeg(args.input, args.fps, args.max_frames)
        fps = args.fps
    blob = build_pmv1([(args.input.stem[:11].upper(), frames, fps, args.mode)])
    args.output.write_bytes(blob)
    raw_sz = len(frames) * 128 * 128 * 2
    print(f"Packed {len(frames)} frames into {args.output} ({len(blob)} B vs raw {raw_sz} B = {raw_sz / max(1, len(blob)):.2f}x)")


if __name__ == "__main__":
    main()