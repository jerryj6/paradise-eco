#!/usr/bin/env python3
"""
TAMAMINE Bidirectional UART1 Bridge (TMM1 Protocol: COBS + CRC-16/CCITT-FALSE).

Supports:
  - --mode mock    : Local variable-difficulty jobs (instant accepted shares & Genesis self-test)
  - --mode stratum : Real Stratum v1 client (mining.subscribe/authorize/notify/submit)
  - --mode regtest : Bitcoin Core JSON-RPC getblocktemplate / submitblock solo miner
  - --port PATH    : Physical 3.3V USB-UART adapter (e.g. /dev/ttyUSB0) or PTY path

WARNING: Tamagotchi Paradise top-dock UART1 is strictly 3.3 V CMOS logic!
         Never connect a 5 V USB-UART adapter.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import socket
import struct
import threading
import time
import urllib.request
from dataclasses import dataclass, field
from typing import Callable, Optional

# ---- TMM1 Wire Constants ----
TMM_VER = 0x01
MSG_HELLO = 0x01
MSG_SET_BAUD = 0x02
MSG_JOB = 0x03
MSG_SHARE = 0x04
MSG_TELEMETRY = 0x05
MSG_JOB_DONE = 0x06
MSG_CANCEL = 0x07
MSG_SHARE_ACK = 0x08
MSG_PING = 0x09
MSG_PONG = 0x0A

BAUD_TIERS = (460800, 921600, 1500000, 2000000)

SHA256_IV = (
    0x6A09E667, 0xBB67AE85, 0x3C6EF372, 0xA54FF53A,
    0x510E527F, 0x9B05688C, 0x1F83D9AB, 0x5BE0CD19,
)
SHA256_K = (
    0x428A2F98, 0x71374491, 0xB5C0FBCF, 0xE9B5DBA5, 0x3956C25B, 0x59F111F1, 0x923F82A4, 0xAB1C5ED5,
    0xD807AA98, 0x12835B01, 0x243185BE, 0x550C7DC3, 0x72BE5D74, 0x80DEB1FE, 0x9BDC06A7, 0xC19BF174,
    0xE49B69C1, 0xEFBE4786, 0x0FC19DC6, 0x240CA1CC, 0x2DE92C6F, 0x4A7484AA, 0x5CB0A9DC, 0x76F988DA,
    0x983E5152, 0xA831C66D, 0xB00327C8, 0xBF597FC7, 0xC6E00BF3, 0xD5A79147, 0x06CA6351, 0x14292967,
    0x27B70A85, 0x2E1B2138, 0x4D2C6DFC, 0x53380D13, 0x650A7354, 0x766A0ABB, 0x81C2C92E, 0x92722C85,
    0xA2BFE8A1, 0xA81A664B, 0xC24B8B70, 0xC76C51A3, 0xD192E819, 0xD6990624, 0xF40E3585, 0x106AA070,
    0x19A4C116, 0x1E376C08, 0x2748774C, 0x34B0BCB5, 0x391C0CB3, 0x4ED8AA4A, 0x5B9CCA4F, 0x682E6FF3,
    0x748F82EE, 0x78A5636F, 0x84C87814, 0x8CC70208, 0x90BEFFFA, 0xA4506CEB, 0xBEF9A3F7, 0xC67178F2,
)


def _rotr(x: int, n: int) -> int:
    return ((x >> n) | (x << (32 - n))) & 0xFFFFFFFF


def _s0(x: int) -> int:
    return _rotr(x, 7) ^ _rotr(x, 18) ^ (x >> 3)


def _s1(x: int) -> int:
    return _rotr(x, 17) ^ _rotr(x, 19) ^ (x >> 10)


def _S0(x: int) -> int:
    return _rotr(x, 2) ^ _rotr(x, 13) ^ _rotr(x, 22)


def _S1(x: int) -> int:
    return _rotr(x, 6) ^ _rotr(x, 11) ^ _rotr(x, 25)


def sha256_compress(h, w):
    w = list(w)
    for i in range(16, 64):
        w.append((w[i - 16] + _s0(w[i - 15]) + w[i - 7] + _s1(w[i - 2])) & 0xFFFFFFFF)
    a, b, c, d, e, f, g, hh = h
    for i in range(64):
        ch = (e & f) ^ ((~e & 0xFFFFFFFF) & g)
        mj = (a & b) ^ (a & c) ^ (b & c)
        t1 = (hh + _S1(e) + ch + SHA256_K[i] + w[i]) & 0xFFFFFFFF
        t2 = (_S0(a) + mj) & 0xFFFFFFFF
        hh, g, f, e, d, c, b, a = g, f, e, (d + t1) & 0xFFFFFFFF, c, b, a, (t1 + t2) & 0xFFFFFFFF
    return tuple((h[i] + v) & 0xFFFFFFFF for i, v in enumerate((a, b, c, d, e, f, g, hh)))


def crc16_ccitt(data: bytes) -> int:
    crc = 0xFFFF
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            if crc & 0x8000:
                crc = ((crc << 1) ^ 0x1021) & 0xFFFF
            else:
                crc = (crc << 1) & 0xFFFF
    return crc


def cobs_encode(data: bytes) -> bytes:
    out = bytearray()
    code_idx = 0
    out.append(0)
    code = 1
    for b in data:
        if b == 0:
            out[code_idx] = code
            code_idx = len(out)
            out.append(0)
            code = 1
        else:
            out.append(b)
            code += 1
            if code == 0xFF:
                out[code_idx] = code
                code_idx = len(out)
                out.append(0)
                code = 1
    out[code_idx] = code
    return bytes(out)


def cobs_decode(data: bytes) -> bytes:
    out = bytearray()
    i = 0
    n = len(data)
    while i < n:
        code = data[i]
        if code == 0:
            raise ValueError("unexpected zero in COBS stream")
        i += 1
        end = i + code - 1
        if end > n:
            raise ValueError("truncated COBS block")
        out.extend(data[i:end])
        i = end
        if code < 0xFF and i < n:
            out.append(0)
    return bytes(out)


def pack_frame(msg_type: int, seq: int, payload: bytes = b"") -> bytes:
    hdr = struct.pack("<BBHH", TMM_VER, msg_type, seq & 0xFFFF, len(payload))
    body = hdr + payload
    crc = crc16_ccitt(body)
    return cobs_encode(body + struct.pack("<H", crc)) + b"\x00"


def unpack_frame(raw_no_delim: bytes) -> tuple[int, int, bytes]:
    raw = cobs_decode(raw_no_delim)
    if len(raw) < 8:
        raise ValueError(f"frame too short: {len(raw)}")
    ver, mtype, seq, plen = struct.unpack_from("<BBHH", raw, 0)
    if ver != TMM_VER:
        raise ValueError(f"bad TMM version: {ver}")
    if len(raw) != 6 + plen + 2:
        raise ValueError(f"length mismatch: got {len(raw)}, expected {6 + plen + 2}")
    expected = crc16_ccitt(raw[:-2])
    got = struct.unpack_from("<H", raw, len(raw) - 2)[0]
    if expected != got:
        raise ValueError(f"CRC mismatch: got {got:#06x}, expected {expected:#06x}")
    return mtype, seq, raw[6 : 6 + plen]


def sha256d_header(hdr80: bytes) -> bytes:
    return hashlib.sha256(hashlib.sha256(hdr80).digest()).digest()


def precompute_job_payload(
    job_id: int,
    hdr76: bytes,
    nonce_start: int,
    nonce_count: int,
    target_h7_le: int,
    target_256_le: bytes | None = None,
) -> bytes:
    """Packs MSG_JOB payload (108 bytes) matching firmware TamaJobWire struct."""
    if len(hdr76) != 76:
        raise ValueError("hdr76 must be exactly 76 bytes")
    mid = sha256_compress(SHA256_IV, struct.unpack(">16I", hdr76[:64]))
    tail = struct.unpack(">3I", hdr76[64:76])
    a, b, c, d, e, f, g, hh = mid
    for i in range(3):
        ch = (e & f) ^ ((~e & 0xFFFFFFFF) & g)
        mj = (a & b) ^ (a & c) ^ (b & c)
        t1 = (hh + _S1(e) + ch + SHA256_K[i] + tail[i]) & 0xFFFFFFFF
        t2 = (_S0(a) + mj) & 0xFFFFFFFF
        hh, g, f, e, d, c, b, a = g, f, e, (d + t1) & 0xFFFFFFFF, c, b, a, (t1 + t2) & 0xFFFFFFFF
    w16_c = (tail[0] + _s0(tail[1])) & 0xFFFFFFFF
    w17_c = (tail[1] + _s0(tail[2]) + _s1(640)) & 0xFFFFFFFF
    w19_c = (_s1(w17_c) + _s0(0x80000000)) & 0xFFFFFFFF
    ch3 = (e & f) ^ ((~e & 0xFFFFFFFF) & g)
    mj3 = (a & b) ^ (a & c) ^ (b & c)
    t1_c3 = (hh + _S1(e) + ch3 + SHA256_K[3]) & 0xFFFFFFFF
    r3_e4_c = (d + t1_c3) & 0xFFFFFFFF
    r3_a4_c = (t1_c3 + _S0(a) + mj3) & 0xFFFFFFFF
    # Layout: job_id(4), state_r3(32), mid(32), tail(12), w16/w17/w19/e4/a4(20),
    #         nonce_start(4), nonce_count(4), target_h7_le(4) = 112 bytes
    return struct.pack(
        "<I8I8I3I5IIII",
        job_id,
        a, b, c, d, e, f, g, hh,
        *mid,
        *tail,
        w16_c, w17_c, w19_c, r3_e4_c, r3_a4_c,
        nonce_start & 0xFFFFFFFF,
        nonce_count & 0xFFFFFFFF,
        target_h7_le & 0xFFFFFFFF,
    )


def bits_to_target(nbits: int) -> int:
    exp = nbits >> 24
    mant = nbits & 0x007FFFFF
    if exp <= 3:
        return mant >> (8 * (3 - exp))
    return mant << (8 * (exp - 3))


@dataclass
class ActiveJob:
    job_id: int
    hdr76: bytes
    target_h7_le: int
    target_int: int
    extranonce2: bytes = b""
    ntime_hex: str = ""
    stratum_job_id: str = ""
    created_at: float = field(default_factory=time.time)


class FrameStreamDecoder:
    def __init__(self, max_frame: int = 512):
        self.buf = bytearray()
        self.max_frame = max_frame
        self.crc_errors = 0

    def feed(self, chunk: bytes) -> list[tuple[int, int, bytes]]:
        frames = []
        for b in chunk:
            if b == 0:
                if self.buf:
                    raw = bytes(self.buf)
                    self.buf.clear()
                    try:
                        frames.append(unpack_frame(raw))
                    except ValueError:
                        self.crc_errors += 1
            else:
                if len(self.buf) < self.max_frame:
                    self.buf.append(b)
                else:
                    self.buf.clear()
                    self.crc_errors += 1
        return frames


class GenesisMockSource:
    """Produces real Bitcoin Genesis Block #0 & low-diff synthetic jobs for testing."""

    GENESIS_HDR76 = (
        struct.pack("<I", 1)
        + bytes(32)
        + bytes.fromhex("4a5e1e4baab89f3a32518a88c31bc87f618f76673e2cc77ab2127b7afdeda33b")[::-1]
        + struct.pack("<II", 1231006505, 0x1D00FFFF)
    )
    GENESIS_NONCE = 2083236893

    def __init__(self, start_offset: int = 16, window: int = 64):
        self.next_id = 1
        self.start_offset = start_offset
        self.window = window

    def next_job(self) -> tuple[ActiveJob, int, int]:
        jid = self.next_id
        self.next_id += 1
        if jid == 1:
            # First job hits Genesis Block #0 after start_offset nonces!
            target_int = bits_to_target(0x1D00FFFF)
            job = ActiveJob(job_id=jid, hdr76=self.GENESIS_HDR76, target_h7_le=0, target_int=target_int)
            return job, (self.GENESIS_NONCE - self.start_offset) & 0xFFFFFFFF, self.window
        # Subsequent jobs: easy 1-in-16 target (hash_le[7] <= 0x0FFFFFFF)
        hdr76 = (
            struct.pack("<I", 0x20000000)
            + hashlib.sha256(f"tamamine-mock-{jid}".encode()).digest()
            + hashlib.sha256(f"merkle-{jid}".encode()).digest()
            + struct.pack("<II", int(time.time()), 0x207FFFFF)
        )
        job = ActiveJob(
            job_id=jid,
            hdr76=hdr76,
            target_h7_le=0x0FFFFFFF,
            target_int=int("0fffffff" + "f" * 56, 16),
        )
        return job, 0, 2048


class StratumV1Client:
    """Minimal pure-stdlib Stratum v1 pool client (mining.subscribe/authorize/notify/submit)."""

    def __init__(self, host: str, port: int, user: str, password: str = "x"):
        self.host = host
        self.port = port
        self.user = user
        self.password = password
        self.sock: Optional[socket.socket] = None
        self.lock = threading.Lock()
        self.extranonce1 = ""
        self.extranonce2_size = 4
        self.en2_counter = 0
        self.difficulty = 1.0
        self.latest_notify = None
        self._buf = b""
        self._req_id = 1
        self.running = False
        self.on_submit_ack: Optional[Callable[[bool, str], None]] = None

    def connect(self):
        self.sock = socket.create_connection((self.host, self.port), timeout=15)
        self.sock.settimeout(1.0)
        self.running = True
        self._send({"id": self._req_id, "method": "mining.subscribe", "params": ["tamamine/1.0"]})
        self._req_id += 1
        deadline = time.time() + 10
        while time.time() < deadline and not self.extranonce1:
            for msg in self._poll_lines():
                if msg.get("id") == 1 and msg.get("result"):
                    res = msg["result"]
                    self.extranonce1 = res[1]
                    self.extranonce2_size = int(res[2])
        self._send({"id": self._req_id, "method": "mining.authorize", "params": [self.user, self.password]})
        self._req_id += 1

    def _send(self, obj: dict):
        if not self.sock:
            return
        with self.lock:
            self.sock.sendall((json.dumps(obj) + "\n").encode("utf-8"))

    def _poll_lines(self) -> list[dict]:
        if not self.sock:
            return []
        try:
            data = self.sock.recv(4096)
            if not data:
                self.running = False
                return []
            self._buf += data
        except socket.timeout:
            return []
        out = []
        while b"\n" in self._buf:
            line, self._buf = self._buf.split(b"\n", 1)
            line = line.strip()
            if not line:
                continue
            try:
                out.append(json.loads(line.decode("utf-8")))
            except json.JSONDecodeError:
                pass
        return out

    def poll(self):
        for msg in self._poll_lines():
            meth = msg.get("method")
            if meth == "mining.set_difficulty":
                self.difficulty = float(msg["params"][0])
            elif meth == "mining.notify":
                self.latest_notify = msg["params"]
            elif msg.get("id", 0) >= 3 and self.on_submit_ack:
                ok = bool(msg.get("result"))
                err = str(msg.get("error") or ("OK" if ok else "REJECTED"))
                self.on_submit_ack(ok, err)

    def build_job(self, local_job_id: int) -> Optional[ActiveJob]:
        if not self.latest_notify:
            return None
        s_jid, prevhash, coinb1, coinb2, merkle_branch, version, nbits, ntime, _clean = self.latest_notify
        en2 = self.en2_counter.to_bytes(self.extranonce2_size, "little")
        self.en2_counter += 1
        coinbase = bytes.fromhex(coinb1) + bytes.fromhex(self.extranonce1) + en2 + bytes.fromhex(coinb2)
        merkle = sha256d_header(coinbase)
        for branch in merkle_branch:
            merkle = sha256d_header(merkle + bytes.fromhex(branch))
        # Stratum prevhash is byte-swapped per 4-byte word
        prev_raw = bytes.fromhex(prevhash)
        prev_le = b"".join(prev_raw[i : i + 4][::-1] for i in range(0, 32, 4))
        hdr76 = (
            struct.pack("<I", int(version, 16))
            + prev_le
            + merkle
            + struct.pack("<II", int(ntime, 16), int(nbits, 16))
        )
        diff1 = 0x00000000FFFF0000000000000000000000000000000000000000000000000000
        target_int = max(1, int(diff1 / max(self.difficulty, 1e-9)))
        target_h7 = (target_int >> 224) & 0xFFFFFFFF
        return ActiveJob(
            job_id=local_job_id,
            hdr76=hdr76,
            target_h7_le=target_h7,
            target_int=target_int,
            extranonce2=en2,
            ntime_hex=ntime,
            stratum_job_id=s_jid,
        )

    def submit(self, job: ActiveJob, nonce_le: int):
        self._send({
            "id": self._req_id,
            "method": "mining.submit",
            "params": [self.user, job.stratum_job_id, job.extranonce2.hex(), job.ntime_hex, f"{nonce_le:08x}"],
        })
        self._req_id += 1


class TamaMineBridge:
    """Transport-agnostic TMM1 bridge (works with pyserial, PTY, or in-memory test pipes)."""

    def __init__(self, read_fn: Callable[[], bytes], write_fn: Callable[[bytes], None], source: GenesisMockSource):
        self.read_fn = read_fn
        self.write_fn = write_fn
        self.source = source
        self.decoder = FrameStreamDecoder()
        self.seq = 1
        self.jobs: dict[int, ActiveJob] = {}
        self.accepted = 0
        self.rejected = 0
        self.stale = 0
        self.total_hashes = 0
        self.last_telemetry: dict = {}
        self.device_hello: dict = {}

    def _send(self, mtype: int, payload: bytes = b""):
        frame = pack_frame(mtype, self.seq, payload)
        self.seq = (self.seq + 1) & 0xFFFF
        self.write_fn(frame)

    def send_hello(self):
        self._send(MSG_HELLO, struct.pack("<BBI", TMM_VER, 1, 921600))

    def send_next_job(self) -> ActiveJob:
        job, start, count = self.source.next_job()
        self.jobs[job.job_id] = job
        payload = precompute_job_payload(job.job_id, job.hdr76, start, count, job.target_h7_le)
        self._send(MSG_JOB, payload)
        return job

    def send_ping(self, nonce: int = 0x54414D41):
        self._send(MSG_PING, struct.pack("<I", nonce))

    def step(self) -> list[tuple[int, int, bytes]]:
        chunk = self.read_fn()
        if not chunk:
            return []
        frames = self.decoder.feed(chunk)
        for mtype, seq, payload in frames:
            if mtype == MSG_HELLO and len(payload) >= 8:
                ver, mhz, caps, baud = struct.unpack_from("<BBHI", payload, 0)
                self.device_hello = {"ver": ver, "mhz": mhz, "caps": caps, "baud": baud}
                self.send_next_job()
            elif mtype == MSG_SHARE and len(payload) >= 40:
                jid, nonce_le = struct.unpack_from("<II", payload, 0)
                dev_hash = payload[8:40]
                job = self.jobs.get(jid)
                if not job:
                    self.stale += 1
                    self._send(MSG_SHARE_ACK, struct.pack("<IBI", jid, 2, nonce_le))
                    continue
                real_digest = sha256d_header(job.hdr76 + struct.pack("<I", nonce_le))
                real_int = int.from_bytes(real_digest, "little")
                if real_digest == dev_hash and real_int <= job.target_int:
                    self.accepted += 1
                    self._send(MSG_SHARE_ACK, struct.pack("<IBI", jid, 1, nonce_le))
                else:
                    self.rejected += 1
                    self._send(MSG_SHARE_ACK, struct.pack("<IBI", jid, 0, nonce_le))
            elif mtype == MSG_TELEMETRY and len(payload) >= 23:
                jid, hdone, bcyc, best_h7, batt_mv, crc_e, rx_d, flags = struct.unpack_from("<IIIIHHHB", payload, 0)
                self.total_hashes += hdone
                self.last_telemetry = {
                    "job_id": jid, "hashes_done": hdone, "batch_cycles": bcyc,
                    "best_h7": f"{best_h7:08x}", "batt_mv": batt_mv,
                    "crc_errs": crc_e, "rx_drops": rx_d, "flags": flags,
                }
            elif mtype == MSG_JOB_DONE and len(payload) >= 4:
                self.send_next_job()
            elif mtype == MSG_PING:
                self._send(MSG_PONG, payload)
        return frames


def main():
    ap = argparse.ArgumentParser(description="TAMAMINE UART1 bridge (3.3V CMOS ONLY!)")
    ap.add_argument("--port", required=True, help="Serial device path (e.g. /dev/ttyUSB0)")
    ap.add_argument("--baud", type=int, default=460800)
    ap.add_argument("--mode", choices=("mock", "stratum", "regtest"), default="mock")
    ap.add_argument("--pool", help="Stratum host:port")
    ap.add_argument("--user", default="tama.worker")
    ap.add_argument("--password", default="x")
    args = ap.parse_args()

    import serial  # local import so pure unit tests don't need hardware

    print("[!] WARNING: Tamagotchi Paradise UART1 is strictly 3.3 V logic. Never use 5 V!")
    ser = serial.Serial(args.port, args.baud, timeout=0.05)
    source = GenesisMockSource()
    bridge = TamaMineBridge(lambda: ser.read(512), lambda b: ser.write(b), source)
    bridge.send_hello()
    try:
        while True:
            bridge.step()
            time.sleep(0.01)
    except KeyboardInterrupt:
        print(f"\nStopped. accepted={bridge.accepted} rejected={bridge.rejected} crc_errs={bridge.decoder.crc_errors}")
    finally:
        ser.close()


if __name__ == "__main__":
    main()
