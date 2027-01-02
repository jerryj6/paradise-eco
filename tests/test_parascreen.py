"""Unit tests for PARASCREEN tile delta/RLE codec, framing & bandwidth math."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "host"))

import parascreen_host as ps


def test_tile_fill_rle_raw_roundtrip():
    # Solid fill
    solid = [0x1234] * 64
    enc, blob = ps.encode_tile(solid)
    assert enc == ps.PSC_TILE_FILL and len(blob) == 2
    dec, used = ps.decode_tile(enc, blob)
    assert dec == solid and used == 2

    # RLE16 (two halves)
    halves = [0xF800] * 32 + [0x07E0] * 32
    enc, blob = ps.encode_tile(halves)
    assert enc == ps.PSC_TILE_RLE16 and len(blob) == 7
    dec, used = ps.decode_tile(enc, blob)
    assert dec == halves and used == 7

    # High-entropy RAW
    noisy = [(i * 2654435761) & 0xFFFF for i in range(64)]
    enc, blob = ps.encode_tile(noisy)
    assert enc == ps.PSC_TILE_RAW and len(blob) == 128
    dec, used = ps.decode_tile(enc, blob)
    assert dec == noisy and used == 128


def test_delta_stream_exact_reconstruction_and_compression():
    enc = ps.ParaScreenEncoder()
    fb = [0] * (128 * 128)
    for fi in range(12):
        src = ps.img_to_rgb565_grid(ps.render_mock_mac_frame(fi))
        pkts = enc.encode_frame(src, force_keyframe=(fi == 0))
        for pkt in pkts:
            assert pkt[-1] == 0
            raw = ps.cobs_decode(pkt[:-1])
            msg = ps.unpack_frame(raw)
            assert msg is not None
            typ, _seq, pl = msg
            assert typ == ps.PSC_TILE_DELTA
            n_tiles = pl[0]
            off = 2
            for _ in range(n_tiles):
                tidx, tenc = pl[off], pl[off + 1]
                off += 2
                pixels, used = ps.decode_tile(tenc, pl[off:])
                off += used
                tx, ty = (tidx & 0x0F) * 8, (tidx >> 4) * 8
                for ry in range(8):
                    base = (ty + ry) * 128 + tx
                    fb[base : base + 8] = pixels[ry * 8 : ry * 8 + 8]
        assert fb == src, f"frame {fi} mismatch!"

    avg_bytes = enc.stats.wire_bytes / enc.stats.frames
    fps = ps.estimate_fps_table(avg_bytes)
    assert avg_bytes < 12000, f"expected strong delta+RLE compression, got {avg_bytes:.1f} B"
    assert fps[921600] > 8.0 and fps[2000000] > 18.0


def test_crc_corruption_rejected():
    pkt = bytearray(ps.pack_frame(ps.PSC_PING, 7, b"\x01\x02\x03\x04"))
    pkt[3] ^= 0x55
    raw = ps.cobs_decode(bytes(pkt[:-1]))
    assert ps.unpack_frame(raw) is None


def test_solid_keyframe_does_not_overflow_tile_count():
    enc = ps.ParaScreenEncoder()
    pixels = [0x1234] * (128 * 128)
    packets = enc.encode_frame(pixels, force_keyframe=True)
    msgs = [ps.unpack_frame(ps.cobs_decode(pkt[:-1])) for pkt in packets]
    assert [(seq, payload[0], payload[1]) for _, seq, payload in msgs] == [(0, 255, 2), (1, 1, 1)]
    assert enc.encode_frame(pixels) == []
    assert len(enc.encode_frame(pixels, force_keyframe=True)) == 2


def test_bayer_dither_smooth_gradient():
    from PIL import Image
    im = Image.new("RGB", (128, 128))
    px = im.load()
    for y in range(128):
        for x in range(128):
            px[x, y] = (x * 2, y * 2, (x + y))
    plain = ps.img_to_rgb565_grid(im, dither=False)
    dith = ps.img_to_rgb565_grid(im, dither=True)
    assert len(plain) == 16384 and len(dith) == 16384
    assert len(set(dith)) >= len(set(plain))
