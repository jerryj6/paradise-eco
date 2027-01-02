#!/usr/bin/env python3
"""Unit tests for PARACHIRP 4-FSK modulation + Goertzel decoder under noise and offset."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "host"))
import parachirp_rx as pc


def test_parachirp_clean_and_noisy_roundtrip():
    for msg in ("PARACHIRP OK!", "BATT:2940mV", "HELLO TAMA", "TAMAMINE 96MHZ"):
        syms = pc.encode_symbols(msg)
        # Clean ROBUST (~74 ms/sym)
        wav = pc.synthesize_wav(syms, sample_rate=16000, sym_ms=74.0, lead_silence_ms=83.0, noise_amp=0.0)
        assert pc.decode_audio(wav, 16000, 74.0) == msg
        # Heavy room noise (sigma=0.35!)
        wav_noisy = pc.synthesize_wav(syms, sample_rate=16000, sym_ms=74.0, lead_silence_ms=47.0, noise_amp=0.35)
        assert pc.decode_audio(wav_noisy, 16000, 74.0) == msg
        # FAST (~37 ms/sym)
        wav_fast = pc.synthesize_wav(syms, sample_rate=16000, sym_ms=37.0, lead_silence_ms=52.0, noise_amp=0.20)
        assert pc.decode_audio(wav_fast, 16000, 37.0) == msg


def test_parachirp_crc8_rejects_corrupt():
    assert pc.crc8(b"C\x04TEST") != pc.crc8(b"C\x04TESU")
