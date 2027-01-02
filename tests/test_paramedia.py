"""Unit tests for PARAMEDIA PMV1 GIF/video packer & delta-RLE round-trip."""
import struct
import sys
from pathlib import Path

from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "host"))

import paramedia_pack as pm


def make_test_gif(path: Path) -> Path:
    frames = []
    for i in range(8):
        im = Image.new("RGB", (128, 128), (10, 14, 30))
        d = ImageDraw.Draw(im)
        d.rectangle([10, 10, 118, 118], outline=(46, 200, 240), width=2)
        cx = 24 + i * 11
        d.ellipse([cx - 12, 52, cx + 12, 76], fill=(255, 190, 50))
        frames.append(im)
    frames[0].save(path, save_all=True, append_images=frames[1:], duration=100, loop=0)
    return path


def test_pmv1_gif_roundtrip_and_compression(tmp_path: Path):
    gif_path = make_test_gif(tmp_path / "bounce.gif")
    frames, fps = pm.load_gif(gif_path, max_frames=16)
    assert len(frames) == 8 and fps == 10
    blob = pm.build_pmv1([("BOUNCE", frames, fps, 0)])
    magic, nclips, _res, off_clips = struct.unpack_from("<IHHI", blob, 0)
    assert magic == pm.PMV1_MAGIC and nclips == 1
    _nm, cfps, mode, fcnt, off_pal, off_ftbl = struct.unpack_from("<12sBBHII", blob, off_clips)
    assert cfps == 10 and mode == 0 and fcnt == 8
    pal = list(struct.unpack_from("<256H", blob, off_pal))
    prev = [0] * (128 * 128)
    for f in range(fcnt):
        foff = struct.unpack_from("<I", blob, off_ftbl + f * 4)[0]
        prev = pm.decode_delta_rle(prev, blob[foff:], True, pal)
        assert len(prev) == 128 * 128
    raw_sz = fcnt * 128 * 128 * 2
    assert len(blob) < raw_sz // 10, f"expected >10x compression on sprite GIF, got {len(blob)} vs {raw_sz}"


def test_delta_rle_rgb565_lossless():
    f0 = [0x0842] * (128 * 128)
    f1 = list(f0)
    for i in range(500, 540):
        f1[i] = 0xF800
    f1[900] = 0x07E0
    b0 = pm.encode_delta_rle(None, f0, False)
    d0 = pm.decode_delta_rle([0] * len(f0), b0, False)
    assert d0 == f0
    b1 = pm.encode_delta_rle(f0, f1, False)
    assert len(b1) < 350
    d1 = pm.decode_delta_rle(d0, b1, False)
    assert d1 == f1