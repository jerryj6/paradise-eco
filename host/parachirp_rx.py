#!/usr/bin/env python3
"""
PARACHIRP Zero-Cable Acoustic 4-FSK Encoder / Goertzel Decoder (pure Python stdlib).

Decodes .wav recordings of a Tamagotchi Paradise piezo buzzer transmitting
4-FSK packets (1800 / 2200 / 2600 / 3000 Hz, MSB-first dibits, CRC-8 poly 0x07).
"""
from __future__ import annotations

import argparse
import math
import struct
import wave

FSK_HZ = (1800.0, 2200.0, 2600.0, 3000.0)


def crc8(data: bytes) -> int:
    crc = 0
    for byte in data:
        crc ^= byte
        for _ in range(8):
            crc = ((crc << 1) ^ 0x07) & 0xFF if (crc & 0x80) else (crc << 1) & 0xFF
    return crc


def encode_symbols(text: str) -> list[int]:
    pl = text.encode("ascii")[:16]
    body = bytes([ord("C"), len(pl)]) + pl
    frame = bytes([0xA5, 0x5A]) + body + bytes([crc8(body)])
    syms = []
    for b in frame:
        syms.extend([(b >> 6) & 3, (b >> 4) & 3, (b >> 2) & 3, b & 3])
    return syms


def synthesize_wav(syms: list[int], sample_rate: int = 16000, sym_ms: float = 74.0,
                   lead_silence_ms: float = 60.0, noise_amp: float = 0.0) -> list[float]:
    import random
    rng = random.Random(1337)
    out = [0.0] * int(sample_rate * lead_silence_ms / 1000.0)
    n_sym = int(sample_rate * sym_ms / 1000.0)
    phase = 0.0
    for sym in syms:
        f = FSK_HZ[sym & 3]
        inc = 2.0 * math.pi * f / sample_rate
        for i in range(n_sym):
            # Mild piezo-like square-ish wave (fundamental + odd 3rd harmonic)
            s = math.sin(phase) + 0.25 * math.sin(3.0 * phase)
            if noise_amp > 0:
                s += rng.gauss(0.0, noise_amp)
            out.append(max(-1.0, min(1.0, s * 0.6)))
            phase += inc
    out.extend([0.0] * int(sample_rate * 0.06))
    return out


def goertzel_power(samples: list[float], freq: float, sr: float) -> float:
    n = len(samples)
    if n == 0:
        return 0.0
    w = 2.0 * math.pi * freq / sr
    coeff = 2.0 * math.cos(w)
    s0 = s1 = s2 = 0.0
    for i, x in enumerate(samples):
        # Hann window reduces spectral leakage
        win = 0.5 * (1.0 - math.cos(2.0 * math.pi * i / max(1, n - 1)))
        s0 = x * win + coeff * s1 - s2
        s2 = s1
        s1 = s0
    return s1 * s1 + s2 * s2 - coeff * s1 * s2


def classify_sym(chunk: list[float], sr: float) -> tuple[int, float]:
    powers = [goertzel_power(chunk, f, sr) for f in FSK_HZ]
    best = max(range(4), key=lambda i: powers[i])
    total = sum(powers) + 1e-12
    return best, powers[best] / total


def decode_audio(samples: list[float], sample_rate: int = 16000, sym_ms: float = 74.0) -> str | None:
    """Finds preamble [0xA5, 0x5A] = [2,2,1,1,1,1,2,2] and decodes CRC-8-verified ASCII payload."""
    n_sym = max(8, int(sample_rate * sym_ms / 1000.0))
    step = max(1, n_sym // 12)
    preamble = [2, 2, 1, 1, 1, 1, 2, 2]
    # Find fine offset matching preamble dibits with high confidence
    for start in range(0, max(1, len(samples) - n_sym * 20), step):
        ok = True
        for k, exp in enumerate(preamble):
            seg = samples[start + k * n_sym : start + (k + 1) * n_sym]
            if len(seg) < n_sym:
                ok = False
                break
            sym, conf = classify_sym(seg, sample_rate)
            if sym != exp or conf < 0.55:
                ok = False
                break
        if not ok:
            continue
        # Decode bytes right after 8-symbol preamble!
        pos = start + 8 * n_sym
        raw = bytearray()
        while pos + 4 * n_sym <= len(samples) and len(raw) < 22:
            val = 0
            for _ in range(4):
                sym, _ = classify_sym(samples[pos : pos + n_sym], sample_rate)
                val = (val << 2) | sym
                pos += n_sym
            raw.append(val)
            if len(raw) >= 2 and raw[0] == ord("C"):
                plen = raw[1]
                if plen <= 16 and len(raw) == 2 + plen + 1:
                    body = bytes(raw[:-1])
                    if crc8(body) == raw[-1]:
                        return raw[2 : 2 + plen].decode("ascii", "replace")
                    break
            elif len(raw) >= 2 and (raw[0] != ord("C") or raw[1] > 16):
                break
    return None


def main():
    ap = argparse.ArgumentParser(description="PARACHIRP 4-FSK WAV decoder")
    ap.add_argument("wav", help="Input mono 16-bit PCM WAV file")
    ap.add_argument("--sym-ms", type=float, default=74.0)
    args = ap.parse_args()
    with wave.open(args.wav, "rb") as w:
        sr = w.getframerate()
        nch = w.getnchannels()
        frames = w.readframes(w.getnframes())
    vals = struct.unpack(f"<{len(frames) // 2}h", frames)
    mono = [vals[i] / 32768.0 for i in range(0, len(vals), nch)]
    msg = decode_audio(mono, sr, args.sym_ms)
    if msg is None:
        raise SystemExit("No valid PARACHIRP frame found.")
    print(f"DECODED: {msg}")


if __name__ == "__main__":
    main()
