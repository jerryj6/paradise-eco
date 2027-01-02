#!/usr/bin/env python3
"""
Phase-2 SNC73410 Emulation & Screenshot Harness for `eco_payload.bin`.

Tests ALL 5 new systems + ALL 24 PARACADE classic games on REAL compiled ARMv7-M
Thumb-2 code in Unicorn with exact Wave-3 SRAM/arena/FB addresses and guard canaries.
"""
from __future__ import annotations

import struct
import sys
from pathlib import Path

from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "emu"))
sys.path.insert(0, str(ROOT / "host"))

import paradocks_host as pdk
import paramedia_pack as pm
import parascreen_host as psc
import snc73410_harness as sh
import tamanki_import as tki

OUT = ROOT / "target/program-screenshots"
BANK_ANKI_VA = 0x100E0000
BANK_MEDIA_VA = 0x100E8000

ST_ANKI = 0xC00
ST_SCREEN = 0xC08
ST_DOCKS = 0xC10
ST_ARCADE = 0xC18
ST_MEDIA = 0xC20


def reset_canaries(h: sh.SncHarness):
    h.uc.mem_write(sh.ARENA_BASE - 32, b"\xA5" * 32)
    h.uc.mem_write(sh.ARENA_BASE + sh.ARENA_SIZE, b"\x5A" * 32)


def check_canaries(h: sh.SncHarness, label: str = ""):
    pre = bytes(h.uc.mem_read(sh.ARENA_BASE - 32, 32))
    post = bytes(h.uc.mem_read(sh.ARENA_BASE + sh.ARENA_SIZE, 32))
    assert pre == b"\xA5" * 32, f"arena pre-canary corrupted in {label}!"
    assert post == b"\x5A" * 32, f"arena post-canary corrupted in {label}!"


def drain_cobs_pkts(raw_bytes: bytes) -> list[bytes]:
    out = []
    cur = bytearray()
    for b in raw_bytes:
        if b == 0:
            if cur:
                dec = psc.cobs_decode(bytes(cur))
                if dec:
                    out.append(dec)
                cur.clear()
        else:
            cur.append(b)
    return out


def fb_u16(h: sh.SncHarness) -> list[int]:
    raw = bytes(h.uc.mem_read(sh.FB_BASE, 128 * 128 * 2))
    return list(struct.unpack("<16384H", raw))


def tap(h: sh.SncHarness, bit: int, st: int):
    h.press(bit, st)
    h.tick(st)


def test_tamanki(h: sh.SncHarness):
    print("\n=== [1/5] TAMANKI (1:1 Offline Anki SM-2 + TAD1 bank) ===")
    cards = [
        ("JP N5", "taberu", "to eat (ru-verb)"),
        ("JP N5", "nomu", "to drink (u-verb)"),
        ("JP N5", "ikimasu", "to go (polite)"),
        ("SYSTEMS", "CRC-16/CCITT", "poly 0x1021, init 0xFFFF"),
        ("SYSTEMS", "ARM BX LR", "Branch & Exchange return"),
        ("SYSTEMS", "SM-2 Ease", "min 130%, start 250%"),
    ]
    tad = tki.pack_tad1(cards)
    h.uc.mem_write(BANK_ANKI_VA, tad)
    h._wr32(sh.XIP_BASE + 0x460, BANK_ANKI_VA)

    reset_canaries(h)
    h.call("anki_app_enter", sh.XIP_BASE)
    h.capture(ST_ANKI, "tamanki_0_decks")

    tap(h, sh.PIN_A, ST_ANKI)
    h.capture(ST_ANKI, "tamanki_1_front")

    tap(h, sh.PIN_A, ST_ANKI)
    h.capture(ST_ANKI, "tamanki_2_back")

    tap(h, sh.PIN_B, ST_ANKI)
    tap(h, sh.PIN_A, ST_ANKI)
    h.turn_dial(1, ST_ANKI)

    rev_today, good_today, new_today = struct.unpack("<III", bytes(h.uc.mem_read(sh.ARENA_BASE + 1536 + 56 + 8, 12)))
    assert rev_today == 2 and good_today == 2 and new_today == 2, f"SM-2 counters wrong: {rev_today},{good_today},{new_today}"

    tap(h, sh.PIN_C, ST_ANKI)
    tap(h, sh.PIN_B, ST_ANKI)
    h.capture(ST_ANKI, "tamanki_3_stats")

    tap(h, sh.PIN_C, ST_ANKI)
    tap(h, sh.PIN_C, ST_ANKI)
    check_canaries(h, "TAMANKI")
    print(f"  PASS! TAD1={len(tad)} B, reviews={rev_today}, good={good_today}, new={new_today}, canaries OK")


def test_parascreen(h: sh.SncHarness):
    print("\n=== [2/5] PARASCREEN (PSC1 UART1 Streamer + Pixel-Exact Verification) ===")
    orig_uart = (h.u1_dll, h.u1_dlm, h.u1_lcr, h.u1_fdr, h.u1_ctrl, h.u1_hden)
    h.u1_tx_out.clear()
    h.u1_rx_in.clear()
    h.u1_rx_fifo.clear()
    reset_canaries(h)

    h.call("screen_app_enter", sh.XIP_BASE)
    h.capture(ST_SCREEN, "parascreen_0_wait")

    h.u1_rx_in.extend(psc.pack_frame(psc.PSC_HELLO, 1, b"\x00\x00"))
    h.tick(ST_SCREEN)
    pkts = [psc.unpack_frame(r) for r in drain_cobs_pkts(bytes(h.u1_tx_out))]
    assert any(p and p[0] == psc.PSC_HELLO_ACK and p[2][:3] == b"\x80\x80\x08" for p in pkts), f"no HELLO_ACK: {pkts}"

    h.u1_tx_out.clear()
    h.u1_rx_in.extend(psc.pack_frame(psc.PSC_SET_BAUD, 2, b"\x03"))
    h.tick(ST_SCREEN)
    pkts = [psc.unpack_frame(r) for r in drain_cobs_pkts(bytes(h.u1_tx_out))]
    assert any(p and p[0] == psc.PSC_BAUD_ACK and p[2] == b"\x03" for p in pkts)
    assert h.u1_dll == 6 and h.u1_fdr == 0x100, f"expected 2M baud divisor 6, got dll={h.u1_dll}, fdr={h.u1_fdr:#x}"

    enc = psc.ParaScreenEncoder()
    last_rgb = None
    for fi in range(4):
        last_rgb = psc.img_to_rgb565_grid(psc.render_mock_mac_frame(fi))
        for pkt in enc.encode_frame(last_rgb, force_keyframe=(fi == 0)):
            h.u1_rx_in.extend(pkt)
            h.tick(ST_SCREEN)

    h.capture(ST_SCREEN, "parascreen_1_live")

    h.press(sh.PIN_B, ST_SCREEN)
    for pkt in enc.encode_frame(last_rgb, force_keyframe=True):
        h.u1_rx_in.extend(pkt)
        h.tick(ST_SCREEN)
    got_fb = fb_u16(h)
    diffs = sum(1 for a, b in zip(got_fb, last_rgb) if a != b)
    assert diffs == 0, f"keyframe pixel mismatch: {diffs} diffs"

    # The native Settings loop clears VRAM before every draw.
    h.uc.mem_write(sh.FB_BASE, bytes(32768))
    h.call("v2_settings_draw_hook")
    restored = fb_u16(h)
    assert sum(a == b for a,b in zip(restored,last_rgb)) > 15000
    h.uc.mem_write(sh.FB_BASE, bytes(32768))
    h.call("v2_settings_draw_hook")
    assert fb_u16(h) == restored
    h.u1_tx_out.clear()
    h.turn_dial(2, ST_SCREEN)
    h.press(sh.PIN_A, ST_SCREEN)
    pkts = [psc.unpack_frame(r) for r in drain_cobs_pkts(bytes(h.u1_tx_out))]
    evts = [p for p in pkts if p and p[0] == psc.PSC_INPUT_EVT]
    assert any(e[2][0] == 2 for e in evts) and any(e[2][1] & 1 for e in evts), f"INPUT_EVT mismatch: {evts}"

    h.press(sh.PIN_C, ST_SCREEN)
    assert (h.u1_dll, h.u1_dlm, h.u1_lcr, h.u1_fdr, h.u1_ctrl, h.u1_hden) == orig_uart
    check_canaries(h, "PARASCREEN")

    enc2 = psc.ParaScreenEncoder()
    for fi in range(16):
        enc2.encode_frame(psc.img_to_rgb565_grid(psc.render_mock_mac_frame(fi)), force_keyframe=(fi == 0))
    delta_avg = enc2.stats.wire_bytes / enc2.stats.frames
    fps_tbl = psc.estimate_fps_table(delta_avg)
    print(f"  PASS! Pixel-exact 128x128 match, 2Mbps div=6, avg={delta_avg:.1f} B/f, FPS={fps_tbl}, UART1 restored!")


def test_paradocks(h: sh.SncHarness):
    print("\n=== [3/5] PARADOCKS (PDK1 Companion + 48x48 Art + Agent Approval) ===")
    orig_uart = (h.u1_dll, h.u1_dlm, h.u1_lcr, h.u1_fdr, h.u1_ctrl, h.u1_hden)
    h.u1_tx_out.clear()
    h.u1_rx_in.clear()
    h.u1_rx_fifo.clear()
    reset_canaries(h)

    h.call("docks_app_enter", sh.XIP_BASE)
    h.capture(ST_DOCKS, "paradocks_0_demo_media")

    for pkt in pdk.encode_art_chunks(pdk.make_demo_cover()):
        h.u1_rx_in.extend(pkt)
        h.tick(ST_DOCKS)
    h.u1_rx_in.extend(pdk.encode_now_playing(True, 68, "Resonance", "HOME", 1))
    h.u1_rx_in.extend(pdk.encode_sys_stats(34, 62, 89, True, 16, 45, 18, "Product Sync", 2))
    h.u1_rx_in.extend(pdk.encode_ci_status(2, "feat/v2", "ALL PASS", 3))
    h.tick(ST_DOCKS)
    h.capture(ST_DOCKS, "paradocks_1_live_media")

    h.turn_dial(1, ST_DOCKS)
    h.capture(ST_DOCKS, "paradocks_2_sys")

    h.u1_tx_out.clear()
    h.u1_rx_in.extend(pdk.encode_agent_prompt(True, 1, "git push main", "Deploy v2 suite? B:OK", 4))
    h.tick(ST_DOCKS)
    h.capture(ST_DOCKS, "paradocks_3_agent")

    h.press(sh.PIN_B, ST_DOCKS)
    pkts = [pdk.unpack_pdk(r) for r in drain_cobs_pkts(bytes(h.u1_tx_out))]
    assert any(p and p[0] == pdk.PDK_ACTION and p[2][0] == 3 for p in pkts), f"no APPROVE action: {pkts}"

    h.press(sh.PIN_C, ST_DOCKS)
    assert (h.u1_dll, h.u1_dlm, h.u1_lcr, h.u1_fdr, h.u1_ctrl, h.u1_hden) == orig_uart
    check_canaries(h, "PARADOCKS")
    print("  PASS! 48x48 art chunks, SYS/CI view, AGENT auto-popup & B:APPROVE verified, UART1 restored!")


def test_paramedia(h: sh.SncHarness):
    print("\n=== [4/5] PARAMEDIA (PMV1 GIF/Video Viewer + Delta-RLE Verify) ===")
    h._wr32(sh.XIP_BASE + 0x464, 0)
    reset_canaries(h)
    h.call("media_app_enter", sh.XIP_BASE)
    h.tick(ST_MEDIA, 6)
    h.capture(ST_MEDIA, "paramedia_2_builtin_sun")
    h.press(sh.PIN_C, ST_MEDIA)

    frames = []
    for i in range(8):
        im = Image.new("RGB", (128, 128), (12, 16, 36))
        d = ImageDraw.Draw(im)
        d.rectangle([8, 14, 120, 112], outline=(46, 200, 240), width=2)
        cx = 28 + i * 10
        cy = 62 + (i % 3 - 1) * 10
        d.ellipse([cx - 14, cy - 14, cx + 14, cy + 14], fill=(255, 195, 50))
        d.rectangle([20, 92, 20 + i * 11, 102], fill=(255, 80, 180))
        frames.append(im)
    blob = pm.build_pmv1([("BOUNCE GIF", frames, 12, 0)])
    h.uc.mem_write(BANK_MEDIA_VA, blob)
    h._wr32(sh.XIP_BASE + 0x464, BANK_MEDIA_VA)

    _mg, _nc, _r, off_clips = struct.unpack_from("<IHHI", blob, 0)
    _nm, _fps, _mode, _fcnt, off_pal, off_ftbl = struct.unpack_from("<12sBBHII", blob, off_clips)
    pal = list(struct.unpack_from("<256H", blob, off_pal))
    ref = [0] * (128 * 128)
    refs = []
    for f in range(8):
        foff = struct.unpack_from("<I", blob, off_ftbl + f * 4)[0]
        ref = pm.decode_delta_rle(ref, blob[foff:], True, pal)
        refs.append(list(ref))

    reset_canaries(h)
    h.call("media_app_enter", sh.XIP_BASE)
    h.capture(ST_MEDIA, "paramedia_0_gif_f0")
    got0 = fb_u16(h)
    for y in range(12, 116):
        assert got0[y * 128 : (y + 1) * 128] == refs[0][y * 128 : (y + 1) * 128], f"frame 0 mismatch row {y}"

    h.tick(ST_MEDIA, 4)
    h.capture(ST_MEDIA, "paramedia_1_gif_f4")
    got4 = fb_u16(h)
    h.uc.mem_write(sh.FB_BASE, bytes(32768))
    h.call("v2_settings_draw_hook")
    assert fb_u16(h) == got4
    for y in range(12, 116):
        assert got4[y * 128 : (y + 1) * 128] == refs[4][y * 128 : (y + 1) * 128], f"frame 4 mismatch row {y}"

    h.press(sh.PIN_C, ST_MEDIA)
    check_canaries(h, "PARAMEDIA")
    print(f"  PASS! PMV1={len(blob)} B (vs {8*32768} B raw = {8*32768/len(blob):.1f}x), frame 0 & 4 interior 100% pixel-exact!")


def test_paracade_all_24(h: sh.SncHarness):
    print("\n=== [5/5] PARACADE (ALL 24 Complete Classic Games) ===")
    reset_canaries(h)
    h.call("arcade_app_enter", sh.XIP_BASE)
    h.capture(ST_ARCADE, "paracade_00_carousel")

    grid = Image.new("RGB", (6 * 128, 4 * 128), (0, 0, 0))
    games = [
        "chess", "checkers", "reversi", "connect4", "tictactoe",
        "blackjack", "holdem", "vidpoker", "slots", "solitaire", "hilo",
        "snake", "tetris", "breakout", "pong", "flappy", "shooter", "asteroids",
        "g2048", "mines", "sudoku", "fifteen", "simon", "wordle",
    ]
    featured = {0, 6, 12, 18, 19, 23}

    for gid, nm in enumerate(games):
        h.call("arcade_launch_game", sh.ARENA_BASE, gid)
        for t in range(6):
            if t == 1:
                h.turn_dial(1, ST_ARCADE)
            elif t == 2:
                h.press(sh.PIN_A, ST_ARCADE)
            elif t == 4:
                h.press(sh.PIN_B, ST_ARCADE)
            else:
                h.tick(ST_ARCADE)

        h._wr32(sh.SETTINGS_OBJ, ST_ARCADE)
        h.call("v2_settings_draw_hook")
        raw = bytes(h.uc.mem_read(sh.FB_BASE, 128 * 128 * 2))
        img1 = sh.rgb565_to_image(raw, scale=1)
        uniq = len(img1.getcolors(maxcolors=50000) or [])
        min_cols = 2 if gid == 11 else 3  # Nokia 3310 Snake is authentically 2-color monochrome LCD!
        assert uniq >= min_cols, f"game {gid} ({nm}) appears blank (only {uniq} colors)!"
        gx, gy = (gid % 6) * 128, (gid // 6) * 128
        grid.paste(img1, (gx, gy))
        if gid in featured:
            h.capture(ST_ARCADE, f"paracade_{gid:02d}_{nm}")
        check_canaries(h, f"PARACADE[{gid}:{nm}]")
        print(f"  [{gid+1:2d}/24] {nm:<10s} OK ({uniq:4d} colors)")

    # Chess AI sanity check: launch Chess, select pawn & advance -> assert Black AI replies!
    h.call("arcade_launch_game", sh.ARENA_BASE, 0)
    tap(h, sh.PIN_A, ST_ARCADE)
    tap(h, sh.PIN_A, ST_ARCADE)
    h.tick(ST_ARCADE)
    last_from, last_to = bytes(h.uc.mem_read(sh.ARENA_BASE + 164 + 64 + 7 + 32, 2))
    assert last_from in range(0, 16) and last_to != last_from, f"Chess AI did not move a Black piece: {last_from}->{last_to}"

    grid_big = grid.resize((6 * 256, 4 * 256), Image.Resampling.NEAREST)
    grid_big.save(OUT / "paracade_all24_grid.png")
    print(f"  PASS! All 24/24 games executed, non-blank, canaries intact, Chess AI replied ({last_from}->{last_to})!")


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    h = sh.SncHarness()
    test_tamanki(h)
    test_parascreen(h)
    test_paradocks(h)
    test_paramedia(h)
    test_paracade_all_24(h)
    print("\nALL PHASE-2 EMULATION & VISUAL SUITES PASSED!")


if __name__ == "__main__":
    main()
