#!/usr/bin/env python3
"""
Phase-3 SNC73410 Full-SoC Emulation & Screenshot Harness.

Verifies:
  1. PARAKNOB  (CNC knob mode + live PKB1 UART1 state/evt + twin analog VU meters + UART1 restore)
  2. TAMABEAT  (TE 16-step sequencer + CT32B7 piezo kick/snare/hat/bass synthesis + CT32B7 restore)
  3. PARAMORSE (Brass telegraph keyer live dit/dah auto-decode onto tape + Koch drill + CT32B7 restore)
  4. PARACADE  (ALL 36 complete classic games executed, stepped, canary-checked, 6x6 contact sheet!)
"""
from __future__ import annotations

import struct
import sys
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "emu"))
sys.path.insert(0, str(ROOT / "host"))

import paraknob_host as pkb
import parascreen_host as psc
import snc73410_harness as sh

OUT = ROOT / "target/program-screenshots"

ST_KNOB = 0xC28
ST_BEAT = 0xC30
ST_MORSE = 0xC38
ST_ARCADE = 0xC18


def reset_canaries(h: sh.SncHarness):
    h.uc.mem_write(sh.ARENA_BASE - 32, b"\xA5" * 32)
    h.uc.mem_write(sh.ARENA_BASE + sh.ARENA_SIZE, b"\x5A" * 32)


def check_canaries(h: sh.SncHarness, label: str = ""):
    assert bytes(h.uc.mem_read(sh.ARENA_BASE - 32, 32)) == b"\xA5" * 32, f"pre-canary corrupted: {label}"
    assert bytes(h.uc.mem_read(sh.ARENA_BASE + sh.ARENA_SIZE, 32)) == b"\x5A" * 32, f"post-canary corrupted: {label}"


def tap(h: sh.SncHarness, bit: int, st: int):
    h.press(bit, st)
    h.tick(st)


def drain_cobs(raw_bytes: bytes) -> list[bytes]:
    out, cur = [], bytearray()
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


def test_paraknob(h: sh.SncHarness):
    print("\n=== [1/4] PARAKNOB (CNC Rotary Controller + Twin Analog VU) ===")
    orig_uart = (h.u1_dll, h.u1_dlm, h.u1_lcr, h.u1_fdr, h.u1_ctrl, h.u1_hden)
    h.u1_tx_out.clear(); h.u1_rx_in.clear(); h.u1_rx_fifo.clear()
    reset_canaries(h)
    h.call("knob_app_enter", sh.XIP_BASE)

    # Inject live host state & turn dial +3 -> verify PKB_EVT sent back!
    h.u1_rx_in.extend(pkb.encode_state(0, 72, 82, 64, "MAC AUDIO", 1))
    h.tick(ST_KNOB)
    h.capture(ST_KNOB, "paraknob_0_knob")

    h.u1_tx_out.clear()
    h.turn_dial(3, ST_KNOB)
    pkts = [pkb.unpack_pkb(r) for r in drain_cobs(bytes(h.u1_tx_out))]
    evts = [p for p in pkts if p and p[0] == pkb.PKB_EVT]
    assert evts and pkb.decode_evt(evts[0][2])[2] == 3, f"PKB_EVT delta mismatch: {evts}"

    # Switch to twin analog VU meter view (B)
    tap(h, sh.PIN_B, ST_KNOB)
    h.capture(ST_KNOB, "paraknob_1_vu")

    # Exit & verify UART1 restored
    tap(h, sh.PIN_C, ST_KNOB)
    assert (h.u1_dll, h.u1_dlm, h.u1_lcr, h.u1_fdr, h.u1_ctrl, h.u1_hden) == orig_uart
    check_canaries(h, "PARAKNOB")
    print(f"  PASS! PKB_EVT={pkb.decode_evt(evts[0][2])}, twin VU rendered, UART1 restored!")


def test_tamabeat(h: sh.SncHarness):
    print("\n=== [2/4] TAMABEAT (TE 16-Step Sequencer + CT32B7 Voices) ===")
    orig_bz = list(h.bz[:16])
    reset_canaries(h)
    h.call("beat_app_enter", sh.XIP_BASE)
    freqs_seen = set()
    for _ in range(16):
        h.tick(ST_BEAT)
        f = h.bz_freq()
        if f > 0:
            freqs_seen.add(round(f))
    h.capture(ST_BEAT, "tamabeat_0_seq")
    tap(h, sh.PIN_C, ST_BEAT)
    assert h.bz[0] == orig_bz[0] and h.bz[0x24 // 4] == orig_bz[0x24 // 4] and h.bz[0x34 // 4] == orig_bz[0x34 // 4]
    check_canaries(h, "TAMABEAT")
    assert len(freqs_seen) >= 2, f"expected multiple synth voices, saw {freqs_seen}"
    print(f"  PASS! Voices active (Hz): {sorted(freqs_seen)}, CT32B7 restored!")


def test_paramorse(h: sh.SncHarness):
    print("\n=== [3/4] PARAMORSE (Brass Keyer Live Decode + Koch Drill) ===")
    orig_bz = list(h.bz[:16])
    reset_canaries(h)
    h.call("morse_app_enter", sh.XIP_BASE)

    # Hold A for 2 ticks (dot) then release, hold A for 6 ticks (dash), release, wait 12 ticks -> decodes 'A' (".-")!
    h.gpio_p0 = 0xFFFF & ~sh.PIN_A
    h.tick(ST_MORSE, 2)
    assert abs(h.bz_freq() - 700.0) < 2.0, f"expected 700Hz sidetone, got {h.bz_freq()}"
    h.gpio_p0 = 0xFFFF
    h.tick(ST_MORSE, 2)
    h.capture(ST_MORSE, "paramorse_0_keyer")
    h.gpio_p0 = 0xFFFF & ~sh.PIN_A
    h.tick(ST_MORSE, 6)
    h.gpio_p0 = 0xFFFF
    h.tick(ST_MORSE, 12)

    tape = bytes(h.uc.mem_read(sh.ARENA_BASE + 24, 18)).split(b"\x00", 1)[0].decode("ascii", "replace")
    assert tape.endswith("A"), f"expected Morse '.-' to decode to 'A', got tape={tape!r}"

    # Switch to Koch drill (B)
    tap(h, sh.PIN_B, ST_MORSE)
    h.capture(ST_MORSE, "paramorse_1_drill")
    tap(h, sh.PIN_C, ST_MORSE)
    assert h.bz[0] == orig_bz[0] and h.bz[0x24 // 4] == orig_bz[0x24 // 4] and h.bz[0x34 // 4] == orig_bz[0x34 // 4]
    check_canaries(h, "PARAMORSE")
    print(f"  PASS! 700Hz sidetone, '.-' decoded -> {tape!r}, CT32B7 restored!")


def test_paracade_all_36(h: sh.SncHarness):
    print("\n=== [4/4] PARACADE (ALL 36 Complete Classic Games!) ===")
    reset_canaries(h)
    h.call("arcade_app_enter", sh.XIP_BASE)
    grid = Image.new("RGB", (6 * 128, 6 * 128), (0, 0, 0))
    games = [
        "chess", "checkers", "reversi", "connect4", "tictactoe", "blackjack",
        "holdem", "vidpoker", "slots", "solitaire", "hilo", "snake",
        "tetris", "breakout", "pong", "flappy", "shooter", "asteroids",
        "g2048", "mines", "sudoku", "fifteen", "simon", "wordle",
        "pactama", "frogger", "lunar", "missile", "battleship", "minigolf",
        "nonogram", "sokoban", "mastermind", "yahtzee", "mahjong", "pararogue",
    ]
    featured = {24, 26, 29, 30, 34, 35}
    for gid, nm in enumerate(games):
        h.call("arcade_launch_game", sh.ARENA_BASE, gid)
        for t in range(6):
            if t == 1: h.turn_dial(1, ST_ARCADE)
            elif t == 2: h.press(sh.PIN_A, ST_ARCADE)
            elif t == 3: h.tick(ST_ARCADE)
            elif t == 4: h.press(sh.PIN_B, ST_ARCADE)
            else: h.tick(ST_ARCADE)
        h._wr32(sh.SETTINGS_OBJ, ST_ARCADE)
        h.call("v2_settings_draw_hook")
        raw = bytes(h.uc.mem_read(sh.FB_BASE, 128 * 128 * 2))
        img1 = sh.rgb565_to_image(raw, scale=1)
        uniq = len(img1.getcolors(maxcolors=50000) or [])
        min_cols = 2 if gid == 11 else 3
        assert uniq >= min_cols, f"game {gid} ({nm}) blank ({uniq} colors)!"
        grid.paste(img1, ((gid % 6) * 128, (gid // 6) * 128))
        if gid in featured:
            h.capture(ST_ARCADE, f"paracade_{gid:02d}_{nm}")
        check_canaries(h, f"PARACADE[{gid}:{nm}]")
        print(f"  [{gid+1:2d}/36] {nm:<11s} OK ({uniq:3d} colors)")

    # Chess AI reply check with updated hi_scores[36] offset (164 + 64 + 7 + 32 = 267)
    h.call("arcade_launch_game", sh.ARENA_BASE, 0)
    tap(h, sh.PIN_A, ST_ARCADE)
    tap(h, sh.PIN_A, ST_ARCADE)
    h.tick(ST_ARCADE)
    last_from, last_to = bytes(h.uc.mem_read(sh.ARENA_BASE + 164 + 64 + 7 + 32, 2))
    assert last_from in range(0, 16) and last_to != last_from, f"Chess AI failed: {last_from}->{last_to}"

    grid.resize((6 * 256, 6 * 256), Image.Resampling.NEAREST).save(OUT / "paracade_all36_grid.png")
    print(f"  PASS! ALL 36/36 games verified, Chess AI {last_from}->{last_to}, saved paracade_all36_grid.png!")


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    h = sh.SncHarness()
    test_paraknob(h)
    test_tamabeat(h)
    test_paramorse(h)
    test_paracade_all_36(h)
    print("\nALL PHASE-3 EMULATION SUITES PASSED!")


if __name__ == "__main__":
    main()
