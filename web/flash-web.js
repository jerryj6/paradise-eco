/**
 * Paradise Eco — Web Serial UART Dumper & Delta Flasher (460800–2000000 baud, 8N1)
 *
 * Implements the two-stage Paradise download protocol (PDLO RAM loader) and
 * COBS-framed PAU1 flasher protocol spoken by `firmware/flashapp.bin` (GPL-3.0-or-later,
 * originally from Paramix Studio — see NOTICE.md).
 *
 * Built-in hardware & save safety defaults:
 *   - Delta-only sector writes (never touches unchanged Boot/PRAM/DPD sectors)
 *   - Keep Saves enabled by default (upper flash >= 0xD29000 untouched)
 *   - Post-write 64 KB CRC-32 verification across every written region
 */
(function (root) {
  'use strict';

  const FLASH_SIZE = 0x1000000;
  const SECTOR = 0x1000;
  const BLOCK64 = 0x10000;
  const PARADISE_ARCHIVE = 0x111000;
  const MYLAB_BOOT_ARCHIVE = 0x51000;
  const MYLAB_ARCHIVE = 0x211000;
  const PARADISE_PROTECTED = [[0, 0x11000], [0x110000, 0x111000]];
  const TOTP_VAULT_SECTOR = 0xD20000;
  const SAVE_AREA_START = 0xD29000;
  const BAUD = 460800;
  const FAST_BAUD = 921600;
  const FAST_BAUD_DIV = 13;
  const BAUD_TIERS = [
    { baud: 2000000, div: 6 },
    { baud: 1500000, div: 8 },
    { baud: 921600, div: 13 },
  ];
  const FLASHAPP_EXPECTED_LEN = 33092;
  const FLASHAPP_EXPECTED_SHA256 = 'f2bf76fd461aed81b2a50433c04e19bdc515ef5c0f459bc640c1a1659806bfb9';
  let sessionBestBaud = null;
  const IMAGE_SIZE = 0x10000;
  const CHUNK = 0x1000;

  const CMD_HELLO = 1;
  const CMD_READ = 5;
  const CMD_CRC = 6;
  const CMD_WRITE_TEST = 8;
  const CMD_WRITE_BEGIN = 9;
  const CMD_WRITE_DATA = 10;
  const CMD_WRITE_COMMIT = 11;
  const CMD_WRITE_FINISH = 12;
  const CMD_WRITE_STATE = 13;
  const CMD_WRITE_SECTOR = 18;
  const CMD_COMPARE_SECTORS = 19;
  const CMD_SET_BAUD = 20;
  const CMD_BATCH_READ = 26;
  const CMD_WRITE_PROFILE = 27;
  const CAP_WRITE_PROFILE = 4096;
  const PROFILE_FIELDS = ['count', 'address', 'rx', 'decode', 'prepare', 'erase_busy', 'erase_guard',
    'program_busy', 'program_guard', 'lcd', 'verify', 'ack'];
  const CAP_FAST_WRITE = 64;
  const CAP_SET_BAUD = 128;
  const CAP_BATCH_READ = 2048;

  const EDITIONS = {
    1: 'Pink Land',
    2: 'Blue Water',
    3: 'Purple Sky',
    4: 'Jade Forest',
    5: 'Tropical',
    6: 'White Glacier',
    7: 'Tropical / Glacier',
    8: 'Neon Planets',
  };

  const LV_A = [3, 175, 246, 44, 204, 25, 45, 199, 29, 242, 14, 63, 238, 148, 219, 113, 91, 21, 50, 246, 127, 248];
  const LV_B = [11, 238, 128, 40, 225, 137, 250, 116, 146, 111, 247, 251, 126, 100, 255, 4, 18, 238, 64, 95, 162, 62];
  const LV = (() => {
    const o = new Uint8Array(LV_A.length + LV_B.length);
    let s = 0x2C1B3C6D;
    for (let i = 0; i < o.length; i++) {
      s = (Math.imul(s, 1103515245) + 12345) & 0x7fffffff;
      o[i] = (i & 1 ? LV_B : LV_A)[i >> 1] ^ ((s >>> 16) & 255);
    }
    return o;
  })();
  const LINK_KEY = LV.subarray(0, 32);
  const PDLO_TOKEN = LV.subarray(32, 40);
  const PDLO_XOR = (LV[40] | (LV[41] << 8) | (LV[42] << 16) | (LV[43] << 24)) >>> 0;

  // Embedded base64 placeholder populated by scripts/build_single_html.mjs
  const EMBEDDED_FLASHAPP_B64 = '__PARADISE_ECO_FLASHAPP_B64__';

  function decodeB64(str) {
    const bin = atob(str);
    const out = new Uint8Array(bin.length);
    for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
    return out;
  }

  let cachedFlashApp = null;
  async function loadFlashAppBinary() {
    if (cachedFlashApp) return cachedFlashApp;
    if (!EMBEDDED_FLASHAPP_B64.startsWith('__')) {
      cachedFlashApp = decodeB64(EMBEDDED_FLASHAPP_B64);
      return cachedFlashApp;
    }
    for (const url of ['./assets/flashapp.bin?v=2.0.0', '../firmware/flashapp.bin', './flashapp.bin']) {
      try {
        const res = await fetch(url, { cache: 'no-store' });
        if (res.ok) {
          cachedFlashApp = new Uint8Array(await res.arrayBuffer());
          return cachedFlashApp;
        }
      } catch (_) {}
    }
    throw new Error('Could not load firmware/flashapp.bin for Web Serial flashing.');
  }

  const u32 = (b, o) => (b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (b[o + 3] << 24)) >>> 0;
  function w32(b, o, v) {
    b[o] = v & 255;
    b[o + 1] = (v >>> 8) & 255;
    b[o + 2] = (v >>> 16) & 255;
    b[o + 3] = (v >>> 24) & 255;
  }
  const u32le = (v) => {
    const b = new Uint8Array(4);
    w32(b, 0, v);
    return b;
  };
  const ascii = (s) => Uint8Array.from(s, (c) => c.charCodeAt(0));
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

  const CRC_TAB = (() => {
    const t = new Uint32Array(256);
    for (let n = 0; n < 256; n++) {
      let c = n;
      for (let k = 0; k < 8; k++) c = (c & 1) ? (0xEDB88320 ^ (c >>> 1)) : (c >>> 1);
      t[n] = c >>> 0;
    }
    return t;
  })();

  function crc32(d, a = 0, n = d.length - a) {
    let c = 0xFFFFFFFF;
    for (let i = a; i < a + n; i++) c = (c >>> 8) ^ CRC_TAB[(c ^ d[i]) & 255];
    return (c ^ 0xFFFFFFFF) >>> 0;
  }

  function crc16(d) {
    let c = 0;
    for (let i = 0; i < d.length; i++) {
      c ^= d[i];
      for (let k = 0; k < 8; k++) c = (c & 1) ? ((c >>> 1) ^ 0xA001) : (c >>> 1);
    }
    return c;
  }

  async function sha256(d) {
    return new Uint8Array(await crypto.subtle.digest('SHA-256', d));
  }

  async function sha256Hex(d) {
    const dig = await sha256(d);
    let out = '';
    for (let i = 0; i < dig.length; i++) out += dig[i].toString(16).padStart(2, '0');
    return out;
  }

  function bytesEqual(a, b) {
    if (a.length !== b.length) return false;
    for (let i = 0; i < a.length; i++) if (a[i] !== b[i]) return false;
    return true;
  }

  function hasLiveTotpVault(rom) {
    return rom && rom.length >= TOTP_VAULT_SECTOR + SECTOR &&
      rom[TOTP_VAULT_SECTOR] === 0x54 && rom[TOTP_VAULT_SECTOR + 1] === 0x32 &&
      rom[TOTP_VAULT_SECTOR + 2] === 0x46 && rom[TOTP_VAULT_SECTOR + 3] === 0x41; // "T2FA"
  }

  function isSectorBlankFf(rom, off) {
    if (!rom || rom.length < off + SECTOR) return false;
    for (let i = 0; i < SECTOR; i++) if (rom[off + i] !== 0xFF) return false;
    return true;
  }

  function keepLiveVault(snapshot, target) {
    if (!hasLiveTotpVault(snapshot)) return;
    const archiveEnd = PARADISE_ARCHIVE + 16 + u32(target, PARADISE_ARCHIVE + 8);
    if (archiveEnd > TOTP_VAULT_SECTOR ||
        (!hasLiveTotpVault(target) && !isSectorBlankFf(target, TOTP_VAULT_SECTOR))) {
      throw new Error('This build overlaps the device’s 2FA vault. Choose settings that free more space before updating.');
    }
    target.set(snapshot.subarray(TOTP_VAULT_SECTOR, TOTP_VAULT_SECTOR + SECTOR), TOTP_VAULT_SECTOR);
  }

  function hexAddr(a) {
    return '0x' + (a >>> 0).toString(16).toUpperCase().padStart(6, '0');
  }

  function isSectorWritableParadise(s, keepSaves) {
    if (!Number.isInteger(s) || s < 0 || s >= FLASH_SIZE || (s % SECTOR) !== 0) return false;
    if (PARADISE_PROTECTED.some(([start, end]) => s >= start && s < end)) return false;
    if (keepSaves && s >= SAVE_AREA_START) return false;
    return true;
  }

  function formatSectorRanges(sectors) {
    if (!sectors || !sectors.length) return [];
    const sorted = [...sectors].sort((a, b) => a - b);
    const ranges = [];
    let start = sorted[0], prev = sorted[0];
    for (let i = 1; i < sorted.length; i++) {
      if (sorted[i] === prev + SECTOR) {
        prev = sorted[i];
      } else {
        ranges.push({
          start,
          end: prev + SECTOR - 1,
          sectors: (prev - start) / SECTOR + 1,
          region: start < 0x110000 ? 'XIP' : (start < SAVE_AREA_START ? 'ARC2' : 'SAVES'),
          label: `${hexAddr(start)}–${hexAddr(prev + SECTOR - 1)} (${(prev - start) / SECTOR + 1})`,
        });
        start = prev = sorted[i];
      }
    }
    ranges.push({
      start,
      end: prev + SECTOR - 1,
      sectors: (prev - start) / SECTOR + 1,
      region: start < 0x110000 ? 'XIP' : (start < SAVE_AREA_START ? 'ARC2' : 'SAVES'),
      label: `${hexAddr(start)}–${hexAddr(prev + SECTOR - 1)} (${(prev - start) / SECTOR + 1})`,
    });
    return ranges;
  }

  function cobsEncode(d) {
    const o = new Uint8Array(d.length + Math.ceil(d.length / 254) + 3);
    let n = 1, ci = 1, code = 1;
    o[0] = 0;
    o[n++] = 0;
    for (let i = 0; i < d.length; i++) {
      const b = d[i];
      if (b !== 0) {
        o[n++] = b;
        code++;
        if (code === 255) {
          o[ci] = code;
          ci = n;
          o[n++] = 0;
          code = 1;
        }
      } else {
        o[ci] = code;
        ci = n;
        o[n++] = 0;
        code = 1;
      }
    }
    o[ci] = code;
    o[n++] = 0;
    return o.subarray(0, n);
  }

  function cobsDecode(f, len) {
    const o = new Uint8Array(len);
    let n = 0, i = 0;
    while (i < len) {
      const code = f[i++];
      if (code === 0) continue;
      for (let k = 1; k < code && i < len; k++) o[n++] = f[i++];
      if (code !== 255 && i < len) o[n++] = 0;
    }
    return o.subarray(0, n);
  }

  function buildPdlo(img) {
    const f = new Uint8Array(16 + IMAGE_SIZE);
    f.set(ascii('PDLO'), 0);
    w32(f, 4, IMAGE_SIZE / 4);
    f.set(PDLO_TOKEN, 8);
    f.set(img.subarray(0, IMAGE_SIZE), 16);
    for (let i = 0; i < f.length; i += 4) w32(f, i, (u32(f, i) ^ PDLO_XOR) >>> 0);
    return f;
  }

  let cachedKeystream = null;
  async function buildPdloChunk(idx, payload) {
    const nonce = new Uint8Array([1, 0, 0, 0]);
    if (!cachedKeystream) {
      const seed = new Uint8Array(36);
      seed.set(nonce, 0);
      seed.set(LINK_KEY, 4);
      cachedKeystream = await sha256(seed);
    }
    const body = new Uint8Array(12 + payload.length);
    body.set(ascii('TCP'), 4);
    body[7] = 3;
    body[8] = idx & 255;
    body[9] = 255 - (idx & 255);
    const c = crc16(payload);
    body[10] = c & 255;
    body[11] = c >> 8;
    body.set(payload, 12);
    const k = cachedKeystream.slice();
    for (let i = 0; i < body.length; i++) {
      const j = i & 31;
      body[i] ^= k[j];
      k[j] = (k[j] * 2 + 1) & 255;
    }
    const out = new Uint8Array(4 + body.length);
    out.set(nonce, 0);
    out.set(body, 4);
    return out;
  }

  class TimeoutError extends Error {
    constructor(msg) { super(msg); this.name = 'TimeoutError'; }
  }

  class CommandRejectedError extends Error {}

  function linkInterrupted(error) {
    return error instanceof TimeoutError || error instanceof ReadExhausted ||
      ['NetworkError', 'NotReadableError', 'InvalidStateError'].includes(error?.name);
  }

  class Link {
    constructor(io) {
      this.io = io;
      this.session = ((Math.random() * 0x7FFFFFFF) | 0) + 1;
      this.seq = 0;
      this.rejectedFrames = 0;
      this.badCrc = 0;
      this.commandTimings = {};
      this.asm = new Uint8Array(0x10000);
      this.an = 0;
      this.line = [];
      this.lines = [];
      this.frames = [];
      this.wake = null;
      io.onData = (d) => this.feed(d);
    }
    feed(d) {
      for (let i = 0; i < d.length; i++) {
        const b = d[i];
        if (b === 0) {
          if (this.an) {
            const f = this.parse(cobsDecode(this.asm, this.an));
            if (f) this.frames.push(f);
            else this.rejectedFrames++;
          }
          this.an = 0;
        } else if (this.an < this.asm.length) {
          this.asm[this.an++] = b;
        } else {
          this.an = 0;
        }
        if (b === 10) {
          const s = String.fromCharCode(...this.line).trim();
          this.line = [];
          if (s) {
            this.lines.push(s);
            if (this.lines.length > 32) this.lines.shift();
          }
        } else if (b !== 13) {
          if (this.line.length < 200 && b >= 32 && b < 127) this.line.push(b);
          else this.line = [];
        }
      }
      if (this.wake) { const w = this.wake; this.wake = null; w(); }
    }
    parse(d) {
      if (d.length < 28 || d[0] !== 0x50 || d[1] !== 0x41 || d[2] !== 0x55 || d[3] !== 0x31 || d[4] !== 1 || d[5] !== 1) return null;
      const plen = d[20] | (d[21] << 8);
      const sess = u32(d, 8);
      // Real firmware/RAM applet always sets reply session=0; reject only a mismatched non-zero session.
      if ((sess !== 0 && sess !== this.session) || d.length !== 28 + plen) return null;
      if (u32(d, 24 + plen) !== crc32(d, 0, 24 + plen)) { this.badCrc++; return null; }
      return { type: d[6], seq: u32(d, 12), off: u32(d, 16), status: d[22] | (d[23] << 8), payload: d.slice(24, 24 + plen) };
    }
    async until(test, ms, label) {
      const end = Date.now() + ms;
      for (;;) {
        const r = test();
        if (r) return r;
        if (this.io.closed) throw new Error('Serial connection closed.');
        const left = end - Date.now();
        if (left <= 0) throw new TimeoutError(`No answer from device (${label})`);
        await new Promise((res) => {
          const t = setTimeout(() => { this.wake = null; res(); }, Math.min(left, 500));
          this.wake = () => { clearTimeout(t); res(); };
        });
      }
    }
    clear() { this.lines = []; this.frames = []; this.line = []; this.an = 0; }
    async writeLine(s) { await this.io.write(ascii(s + '\r\n')); }
    waitLine(ms) { return this.until(() => this.lines.shift(), ms, 'line'); }
    frame(type, seq, off, payload) {
      const d = new Uint8Array(28 + payload.length);
      d.set([0x50, 0x41, 0x55, 0x31, 1, 1, type, 0]);
      w32(d, 8, this.session);
      w32(d, 12, seq);
      w32(d, 16, off >>> 0);
      d[20] = payload.length & 255;
      d[21] = payload.length >> 8;
      d.set(payload, 24);
      w32(d, 24 + payload.length, crc32(d, 0, 24 + payload.length));
      return cobsEncode(d);
    }
    async timedExchange(type, operation) {
      const start = performance.now();
      const stats = this.commandTimings[type] ??= {count:0, timeouts:0, errors:0, total_ms:0, max_ms:0};
      stats.count++;
      try {
        return await operation();
      } catch (error) {
        if (error instanceof TimeoutError) stats.timeouts++;
        else stats.errors++;
        throw error;
      } finally {
        const ms = performance.now() - start;
        stats.total_ms += ms;
        stats.max_ms = Math.max(stats.max_ms, ms);
      }
    }
    request(type, off, payload, ms) {
      return this.timedExchange(type, () => this.exchange(type, off, payload, ms));
    }
    async exchange(type, off, payload = new Uint8Array(0), ms = 6000) {
      const seq = ++this.seq;
      await this.io.write(this.frame(type, seq, off >>> 0, payload));
      return this.until(() => {
        while (this.frames.length) {
          const f = this.frames.shift();
          if (f.type !== type || f.seq !== seq || f.off !== (off >>> 0)) continue;
          if (f.status !== 0) throw new CommandRejectedError(`Flasher rejected command ${type} at 0x${off.toString(16)} (status ${f.status}).`);
          return f;
        }
        return null;
      }, ms, `cmd=${type} off=0x${(off >>> 0).toString(16)}`);
    }
    requestBatch(type, off, take, ms) {
      return this.timedExchange(type, () => this.exchangeBatch(type, off, take, ms));
    }
    async exchangeBatch(type, off, take, ms) {
      const seq = ++this.seq;
      await this.io.write(this.frame(type, seq, off >>> 0, new Uint8Array(0)));
      return this.until(() => {
        let end = null;
        while (this.frames.length) {
          const f = this.frames.shift();
          if (f.type !== type || f.seq !== seq) continue;
          if (f.off === (off >>> 0) && f.payload.length === 0) {
            end = f;
          } else {
            take(f);
          }
        }
        return end;
      }, ms, `batch cmd=${type} off=0x${(off >>> 0).toString(16)}`);
    }
  }

  async function serialOpen(port) {
    await port.open({ baudRate: BAUD, bufferSize: 1 << 16 });
    let writer = port.writable.getWriter();
    const io = { onData: null, closed: false, rx: 0, rxHead: '', baud: BAUD };
    let reader = null;
    let stop = false;
    let loop = null;
    const run = () => (async () => {
      while (!stop && port.readable) {
        reader = port.readable.getReader();
        try {
          for (;;) {
            const { value, done } = await reader.read();
            if (done) break;
            if (value) {
              for (let i = 0; i < value.length && io.rxHead.length < 48; i++) {
                io.rxHead += (io.rxHead ? ' ' : '') + value[i].toString(16).padStart(2, '0');
              }
              io.rx += value.length;
              if (io.onData) io.onData(value);
            }
          }
        } catch (_) {}
        try { reader.releaseLock(); } catch (_) {}
        if (stop) break;
      }
      io.closed = true;
    })();
    loop = run();
    io.write = (d) => writer.write(d);
    io.setBaud = async (baud, reopen = false) => {
      if (!reopen && baud === io.baud) return;
      stop = true;
      try { await reader?.cancel(); } catch (_) {}
      try { await loop; } catch (_) {}
      try { writer.releaseLock(); } catch (_) {}
      try { await port.close(); } catch (_) {}
      io.baud = 0;
      await port.open({ baudRate: baud, bufferSize: 1 << 16 });
      writer = port.writable.getWriter();
      stop = false;
      io.baud = baud;
      io.closed = false;
      loop = run();
    };
    io.reopen = () => io.setBaud(io.baud, true);
    io.close = async () => {
      stop = true;
      try { await reader?.cancel(); } catch (_) {}
      try { reader?.releaseLock(); } catch (_) {}
      try { writer.releaseLock(); } catch (_) {}
      try { await port.close(); } catch (_) {}
    };
    return io;
  }

  function editionFamily(id) {
    if (id === 1 || id === 2 || id === 3) return 1;
    if (id === 4) return 2;
    if (id === 5 || id === 6 || id === 7) return 3;
    if (id === 8) return 4;
    return 0;
  }

  function detectRomEditionId(rom) {
    const checkNeon = (p) => {
      if (u32(rom, p) !== 7) return false;
      const k = u32(rom, p + 0xFF8);
      return ((k + 7) >>> 0) === 0x99431749 && u32(rom, p + 0xFFC) === (~k >>> 0);
    };
    if (checkNeon(0xD85000) || checkNeon(0xEFD000)) return 8;
    const C = [0, 0x70169E2C, 0x70169E2C, 0x70169E2C, 0x849633DB, 0x96CB83B8, 0x96CB83B8];
    const checkAt = (p, ids) => {
      const v = u32(rom, p);
      if (!ids.includes(v)) return 0;
      const k = u32(rom, p + 0xFF8);
      const ft = (cc) => ((k + v) >>> 0) === cc && u32(rom, p + 0xFFC) === (~k >>> 0);
      if (v === 4 && p !== 0xD49000 && ft(C[5])) return 7;
      return ft(C[v]) ? v : 0;
    };
    return checkAt(0xD29000, [5, 6, 4]) || checkAt(0xD49000, [1, 2, 3, 4]) || checkAt(0xEFD000, [1, 2, 3, 4, 5, 6]) || 0;
  }

  async function detectLayout(read) {
    const magic = async (off, str) => String.fromCharCode(...await read(off, str.length)) === str;
    if (!await magic(0, 'SONIXDEV')) return null;
    const paradise = await magic(PARADISE_ARCHIVE, 'ARC2');
    const mylabBoot = await magic(MYLAB_BOOT_ARCHIVE, 'ARC2');
    const mylab = await magic(MYLAB_ARCHIVE, 'ARC2');
    if (paradise && !mylabBoot && !mylab) return 'paradise';
    if (!paradise && mylabBoot && mylab) return 'mylab';
    return null;
  }

  function validateParadiseArchive(rom) {
    const base = PARADISE_ARCHIVE;
    const end = base + 16 + u32(rom, base + 8);
    const sections = u32(rom, base + 12);
    if (end > SAVE_AREA_START || sections < 3 || base + 16 + sections * 16 > end) {
      throw new Error('The image resource archive is invalid.');
    }
    let sum = 0;
    for (let i = base + 8; i < end; i++) sum += rom[i];
    if ((sum >>> 0) !== u32(rom, base + 4)) throw new Error('The image resource archive checksum is invalid.');
    for (let i = 0; i < sections; i++) {
      const entry = base + 16 + i * 16;
      if (base + u32(rom, entry + 4) + u32(rom, entry + 12) > end) {
        throw new Error('The image resource archive contains an out-of-bounds section.');
      }
    }
  }

  function checkDevice(info) {
    if (!info || !editionFamily(info.edition_id) || info.capacity !== FLASH_SIZE || info.flash_error)
      throw new Error('Connect a ready 16 MiB Paradise device.');
  }

  function planSectors(live, target) {
    if (live.length !== FLASH_SIZE || target.length !== FLASH_SIZE ||
        !bytesEqual(live.subarray(0, 0x11000), target.subarray(0, 0x11000)) ||
        !bytesEqual(live.subarray(0x110000, 0x111000), target.subarray(0x110000, 0x111000)) ||
        !bytesEqual(live.subarray(SAVE_AREA_START), target.subarray(SAVE_AREA_START)))
      throw new Error('Boot, DPD and saves must match exactly.');
    // Install appended code before enabling its callers. This cannot make an erase atomic.
    let end = 0x110000;
    while (end > 0x11000 && live[end - 1] === 0xff) end--;
    const appended = target.subarray(end, 0x110000).some(b => b !== 0xff);
    const payload = [], assets = [], code = [];
    for (let off = 0x11000; off < SAVE_AREA_START; off += SECTOR) {
      if (off === 0x110000 || bytesEqual(live.subarray(off, off + SECTOR), target.subarray(off, off + SECTOR))) continue;
      if (off >= 0x111000) assets.push(off);
      else if (appended && off + SECTOR > end) payload.push(off);
      else code.push(off);
    }
    return payload.concat(assets, code);
  }

  class ReadExhausted extends Error {}

  class WebParadiseDevice {
    constructor(io, link) {
      this.io = io;
      this.link = link;
      this.info = null;
      this.stats = { timeouts: 0, shortReplies: 0, reopens: 0, readFailures: 0, recoveredReads: 0, completedWrites: 0 };
    }
    reportLink() {
      if (!this.onLink) return;
      this.onLink({ ...this.stats, baud: this.io.baud, badCrc: this.link.badCrc, rejectedFrames: this.link.rejectedFrames,
        commands: this.link.commandTimings, applet: this.writeProfile ?? null,
        write_bytes: this.stats.completedWrites * SECTOR });
    }
    async collectWriteProfile() {
      if (!(this.info.capabilities & CAP_WRITE_PROFILE)) return;
      try {
        const {payload} = await this.link.request(CMD_WRITE_PROFILE, 0, undefined, 600);
        if (payload.length === PROFILE_FIELDS.length * 4)
          this.writeProfile = Object.fromEntries(PROFILE_FIELDS.map((field, i) => [field, u32(payload, i * 4)]));
      } catch (_) {
        // An unsupported or unavailable performance counter cannot establish
        // write success or make a verified sector fail.
      }
    }
    get block() {
      const b = this.info?.maxBlock;
      return (b === 1024 || b === 2048 || b === 4096) ? b : 1024;
    }
    async hello(ms = 6000) {
      const r = await this.link.request(CMD_HELLO, 0, undefined, ms);
      const p = r.payload;
      if (p.length !== 44) throw new Error('Unexpected PAU1 HELLO answer');
      this.info = {
        edition_id: p[8],
        edition_name: EDITIONS[p[8]] || `Edition ${p[8]}`,
        wave: p[9],
        maxBlock: p[10] | (p[11] << 8),
        jedec_id: u32(p, 24),
        capacity: u32(p, 32),
        flash_error: u32(p, 36),
        capabilities: u32(p, 40),
        fast_write: !!(u32(p, 40) & CAP_FAST_WRITE),
        baud_rate: BAUD,
      };
      // Read real edition from ID page footer
      try {
        const checkNeon = async (off) => {
          const a = await this.read(off, 4);
          if (u32(a, 0) !== 7) return false;
          const f = await this.read(off + 0xFF8, 8);
          const k = u32(f, 0);
          return ((k + 7) >>> 0) === 0x99431749 && u32(f, 4) === (~k >>> 0);
        };
        if (await checkNeon(0xD85000) || await checkNeon(0xEFD000)) {
          this.info.edition_id = 8;
          this.info.edition_name = EDITIONS[8];
          return this.info;
        }
        const C = [0, 0x70169E2C, 0x70169E2C, 0x70169E2C, 0x849633DB, 0x96CB83B8, 0x96CB83B8];
        const checkAt = async (off, ids) => {
          const a = await this.read(off, 4);
          const v = u32(a, 0);
          if (!ids.includes(v)) return 0;
          const f = await this.read(off + 0xFF8, 8);
          const k = u32(f, 0);
          const ft = (cc) => ((k + v) >>> 0) === cc && u32(f, 4) === (~k >>> 0);
          if (v === 4 && off !== 0xD49000 && ft(C[5])) return 7;
          return ft(C[v]) ? v : 0;
        };
        const ed = (await checkAt(0xD29000, [5, 6, 4])) || (await checkAt(0xD49000, [1, 2, 3, 4])) || (await checkAt(0xEFD000, [1, 2, 3, 4, 5, 6]));
        if (ed) {
          this.info.edition_id = ed;
          this.info.edition_name = EDITIONS[ed] || `Edition ${ed}`;
        }
      } catch (_) {}
      return this.info;
    }
    ensureReady() {
      if (!this.info || this.info.capacity !== FLASH_SIZE || this.info.flash_error) {
        throw new Error('Flash chip not ready on connected Paradise.');
      }
    }
    async readBlock(off) {
      if (!(this.info?.capabilities & CAP_BATCH_READ) || (off & (BLOCK64 - 1))) return null;
      const out = new Uint8Array(BLOCK64);
      let got = 0;
      try {
        const end = await this.link.requestBatch(CMD_BATCH_READ, off, (f) => {
          const i = (f.off - off) / SECTOR;
          if (!f.status && f.payload.length === SECTOR && Number.isInteger(i) && i >= 0 && i < 16) {
            out.set(f.payload, i * SECTOR);
            got |= 1 << i;
          }
        }, 20000);
        if (end.status) return null;
      } catch (e) {
        if (!(e instanceof TimeoutError)) throw e;
        await sleep(300);
        this.link.frames = [];
        return null;
      }
      return got === 0xFFFF ? out : null;
    }
    async read(off, len) {
      const out = new Uint8Array(len);
      const blk = this.block;
      for (let o = 0; o < len;) {
        if (len - o >= BLOCK64 && !((off + o) & (BLOCK64 - 1))) {
          const batch = await this.readBlock(off + o);
          if (batch) {
            out.set(batch, o);
            o += BLOCK64;
            continue;
          }
        }
        const take = Math.min(blk, len - o);
        let got = null;
        const deadlines = [1500, 1500, 3000, 6000, 6000];
        for (const [attempt, deadline] of deadlines.entries()) {
          if (attempt) {
            this.link.clear();
            await sleep(250);
            this.link.clear();
            await this.io.write(Uint8Array.of(0));
          }
          try {
            const reply = await this.link.request(CMD_READ, off + o, u32le(take), deadline);
            if (reply.payload.length === take) {
              got = reply;
              if (attempt) {
                this.stats.recoveredReads++;
                this.reportLink();
              }
              break;
            }
            this.stats.shortReplies++;
          } catch (e) {
            if (!(e instanceof TimeoutError)) throw e;
            this.stats.timeouts++;
          }
          this.stats.readFailures++;
          this.reportLink();
        }
        if (!got) throw new ReadExhausted(`Flash read error at 0x${(off + o).toString(16)} after ${deadlines.length} attempts.`);
        out.set(got.payload.subarray(0, take), o);
        o += take;
      }
      return out;
    }
    async crc(off, len) {
      for (let t = 0; t < 4; t++) {
        try {
          const c = await this.link.request(CMD_CRC, off, u32le(len), 15000);
          if (c.payload.length === 4 && !c.status) return u32(c.payload, 0);
        } catch (e) { if (!(e instanceof TimeoutError)) throw e; }
      }
      throw new ReadExhausted(`No CRC reply at 0x${off.toString(16)}`);
    }
    async compareSectors(img, off, at = off) {
      const want = new Uint8Array(64);
      for (let i = 0; i < 16; i++) w32(want, 4 * i, crc32(img, off + i * SECTOR, SECTOR));
      for (let t = 0; t < 4; t++) {
        try {
          const c = await this.link.request(CMD_COMPARE_SECTORS, at, want, 15000);
          if (c.payload.length === 2 && !c.status) return c.payload[0] | (c.payload[1] << 8);
        } catch (e) { if (!(e instanceof TimeoutError)) throw e; }
      }
      throw new ReadExhausted(`No sector comparison reply at 0x${at.toString(16)}`);
    }
    async putSector(addr, data, fast = false, onProgress = null, previous = null, recover = null) {
      if (!data || data.length !== SECTOR) {
        throw new Error(`Invalid sector buffer length at ${hexAddr(addr)} (expected ${SECTOR}).`);
      }
      const blk = this.block;
      const want = crc32(data, 0, SECTOR);

      const inspectAfterTimeout = async (phaseLabel) => {
        onProgress?.({
          phase: 'recover_check',
          done: 0,
          total: 1,
          message: `Sector ${hexAddr(addr)} ${phaseLabel} timed out. Studio is reading the sector to check the write.`,
        });
        this.link.clear();
        let live;
        try {
          live = await this.read(addr, SECTOR);
        } catch (readErr) {
          if (recover && linkInterrupted(readErr)) return recover();
          throw new Error(
            `Write interrupted at ${hexAddr(addr)}: ${phaseLabel} timed out and sector readback failed (${readErr.message || readErr}). ` +
            'Flash state is UNKNOWN. Keep the device powered on. Do not retry before checking the failure. Your pre-flash backup is retained.'
          );
        }
        if (bytesEqual(live, data)) {
          onProgress?.({
            phase: 'recover_check',
            done: 1,
            total: 1,
            message: `Sector ${hexAddr(addr)} matches the intended bytes after the timeout.`,
          });
          return true;
        }
        if (!previous || !bytesEqual(live, previous)) {
          throw new Error(`Interrupted sector ${hexAddr(addr)} is neither the original nor the intended data. Keep the device powered on.`);
        }
        onProgress?.({
          phase: 'recover_check',
          done: 1,
          total: 1,
          message: `Sector ${hexAddr(addr)} still contains its original bytes after the missing acknowledgment. Studio will retry once in smaller chunks.`,
        });
        return false;
      };

      const writeChunkedOnce = async () => {
        for (let o = 0; o < SECTOR; o += blk) {
          let sent = false;
          for (let t = 0; t < 2 && !sent; t++) {
            try {
              const r = await this.link.request(CMD_WRITE_DATA, addr + o, data.subarray(o, o + blk), 5000);
              if (r.status !== 0) throw new Error(`CMD_WRITE_DATA rejected at ${hexAddr(addr + o)} (status ${r.status}).`);
              sent = true;
            } catch (e) {
              if (!(e instanceof TimeoutError) || t === 1) throw e;
            }
          }
        }
        const c = await this.link.request(CMD_WRITE_COMMIT, addr, u32le(want), 15000);
        if (c.status !== 0 || c.payload.length !== 8) {
          throw new Error(`Sector ${hexAddr(addr)} commit reply invalid (status=${c.status}, len=${c.payload.length}).`);
        }
        return { devCrc: u32(c.payload, 0), st: u32(c.payload, 4) };
      };

      if (fast && this.info.fast_write && addr !== 0) {
        try {
          const c = await this.link.request(CMD_WRITE_SECTOR, addr, data, 15000);
          if (c.status !== 0 || c.payload.length !== 8) {
            throw new Error(`Sector ${hexAddr(addr)} fast-write reply invalid (status=${c.status}, len=${c.payload.length}).`);
          }
          const devCrc = u32(c.payload, 0);
          const st = u32(c.payload, 4);
          if (st !== 0 || devCrc !== want) {
            throw new Error(`Sector ${hexAddr(addr)} mismatch after write (status=${st}, crc=0x${devCrc.toString(16)} != 0x${want.toString(16)}). Keep device on and inspect before retrying.`);
          }
          return;
        } catch (e) {
          if (!linkInterrupted(e)) throw e;
          const alreadyOk = await inspectAfterTimeout('fast write');
          if (alreadyOk) return;
          // At most 1 controlled chunked retry after readback confirmed bytes are not yet written
          let retryRes;
          try {
            retryRes = await writeChunkedOnce();
          } catch (retryErr) {
            throw new Error(
              `Controlled retry failed at ${hexAddr(addr)} (${retryErr.message || retryErr}). ` +
              'Stopping immediately (no further retries). Keep device powered on; pre-flash backup is retained.'
            );
          }
          if (retryRes.st !== 0 || retryRes.devCrc !== want) {
            throw new Error(`Controlled retry verification mismatch at ${hexAddr(addr)} (status=${retryRes.st}). Stopping immediately.`);
          }
          return;
        }
      }

      for (let attempt = 0; attempt < 2; attempt++) {
        try {
          const { devCrc, st } = await writeChunkedOnce();
          if (st === 2 && attempt === 0) {
            // Applet RAM buffer CRC mismatch BEFORE erase: safe to resend RAM buffer once
            continue;
          }
          if (st !== 0 || devCrc !== want) {
            throw new Error(`Sector ${hexAddr(addr)} mismatch after commit (status=${st}, crc=0x${devCrc.toString(16)} != 0x${want.toString(16)}). Keep device on.`);
          }
          return;
        } catch (e) {
          if (!linkInterrupted(e)) throw e;
          const alreadyOk = await inspectAfterTimeout('commit');
          if (alreadyOk) return;
          if (attempt === 1) {
            throw new Error(`Sector ${hexAddr(addr)} failed after timeout + 1 controlled retry. Stopping immediately.`);
          }
        }
      }
      throw new Error(`Sector ${hexAddr(addr)} failed to verify.`);
    }
    async hashProtectedRegions(onProgress, shouldCancel, label = 'Reading protected regions') {
      const readRange = async (start, end, name) => {
        if (shouldCancel?.()) throw new Error('Cancelled while hashing protected regions.');
        onProgress?.({ phase: 'protect_hash', done: 0, total: 3, message: `${label}: ${name} (${hexAddr(start)}–${hexAddr(end - 1)})...` });
        const bytes = await this.read(start, end - start);
        return { bytes, sha256: await sha256Hex(bytes) };
      };
      const bootPram = await readRange(0x000000, 0x011000, 'Boot/PRAM');
      const dpd = await readRange(0x110000, 0x111000, 'DPD');
      const saves = await readRange(SAVE_AREA_START, FLASH_SIZE, 'Saves');
      onProgress?.({ phase: 'protect_hash', done: 3, total: 3, message: `${label}: SHA-256 verified.` });
      return {
        boot_pram_sha256: bootPram.sha256,
        dpd_sha256: dpd.sha256,
        saves_sha256: saves.sha256,
        unit_fingerprint: `${bootPram.sha256}:${dpd.sha256}`,
        boot_pram_bytes: bootPram.bytes,
        dpd_bytes: dpd.bytes,
      };
    }
    async verifyAllBlocksCrc(img, onProgress, shouldCancel, label = 'Verifying flash CRCs') {
      const totalBlocks = FLASH_SIZE / BLOCK64;
      for (let off = 0, idx = 0; off < FLASH_SIZE; off += BLOCK64, idx++) {
        if (shouldCancel?.()) throw new Error('Cancelled during CRC verification.');
        if (this.info.fast_write) {
          const mask = await this.compareSectors(img, off);
          if (mask) {
            let bad = off;
            for (let i = 0; i < 16; i++) if (mask & (1 << i)) { bad = off + i * SECTOR; break; }
            return { ok: false, firstBadAddr: bad, checkedBlocks: idx };
          }
        } else if ((await this.crc(off, BLOCK64)) !== crc32(img, off, BLOCK64)) {
          return { ok: false, firstBadAddr: off, checkedBlocks: idx };
        }
        if ((idx & 7) === 7 || idx + 1 === totalBlocks) {
          onProgress?.({
            phase: 'verify',
            done: off + BLOCK64,
            total: FLASH_SIZE,
            message: `${label} (${idx + 1}/${totalBlocks} blocks)...`,
          });
        }
      }
      return { ok: true, firstBadAddr: null, checkedBlocks: totalBlocks };
    }
    async recoverReadLink(onProgress, message, compatibility = false) {
      onProgress?.({phase: 'recover_check', done: 0, total: 1, message});
      await sleep(500);
      await this.io.reopen();
      this.stats.reopens++;
      this.link.clear();
      await this.hello(2000);
      this.ensureReady();
      if (compatibility) {
        await configureSpeed(this, BAUD, onProgress);
        sessionBestBaud = BAUD;
      } else {
        this.info.baud_rate = this.io.baud;
        this.reportLink();
      }
    }
    async preflight(rom, opts = {}, onProgress, shouldCancel) {
      try {
        return await this.prepareUpdate(rom, opts, onProgress, shouldCancel);
      } catch (error) {
        if (!(error instanceof ReadExhausted) || !this.io.reopen || this.io.closed || shouldCancel?.()) throw error;
        await this.recoverReadLink(onProgress, 'Device reads stalled. Reconnecting to check the recovery copy.');
        try {
          return await this.prepareUpdate(rom, opts, onProgress, shouldCancel);
        } catch (retryError) {
          if (!(retryError instanceof ReadExhausted) || this.io.baud === BAUD || shouldCancel?.()) throw retryError;
          await this.recoverReadLink(onProgress, 'Reads still stalled. Switching to compatibility speed.', true);
          return this.prepareUpdate(rom, opts, onProgress, shouldCancel);
        }
      }
    }
    async prepareUpdate(rom, opts, onProgress, shouldCancel) {
      if (rom.length !== FLASH_SIZE || String.fromCharCode(...rom.subarray(0, 8)) !== 'SONIXDEV') {
        throw new Error('Image must be a valid 16 MiB SONIXDEV Paradise ROM.');
      }
      this.ensureReady();
      checkDevice(this.info);
      if (opts.only_changed === false || opts.studio === false) throw new Error("Studio requires changed sectors only.");
      const studio = true;
      const onlyChanged = opts.only_changed !== false;
      const keepSaves = studio ? true : (opts.keep_saves !== false);
      if (studio && opts.keep_saves === false) {
        throw new Error('Save preservation is mandatory in Studio and cannot be disabled.');
      }

      const imageLayout = await detectLayout((off, len) => rom.subarray(off, off + len));
      if (!imageLayout) throw new Error('Unknown image layout.');
      if (studio && imageLayout !== 'paradise') {
        throw new Error('Studio direct flashing supports Tamagotchi Paradise (Wave 1/2/3) only.');
      }
      const liveLayout = await detectLayout((off, len) => this.read(off, len));
      if (liveLayout !== imageLayout) {
        throw new Error('Connected device has an unknown or mismatched flash layout. Refusing to write.');
      }
      validateParadiseArchive(rom);

      const devFamily = editionFamily(this.info.edition_id);
      const imageEditionId = detectRomEditionId(rom);
      const imageFamily = editionFamily(imageEditionId);
      if (!imageFamily || !devFamily || devFamily !== imageFamily) {
        throw new Error(
          `Refusing to write: connected device (${this.info.edition_name}, family ${devFamily}) does not match candidate image (edition ${EDITIONS[imageEditionId] || 'unknown'}, family ${imageFamily}).`
        );
      }

      onProgress?.({ phase: 'preflight', done: 0, total: 4, message: 'Verifying live Boot/PRAM and DPD bytes...' });
      const liveBootPram = await this.read(0x000000, 0x011000);
      if (!bytesEqual(liveBootPram, rom.subarray(0x000000, 0x011000))) {
        throw new Error('Live Boot/PRAM bytes (0x000000–0x010FFF) differ from candidate image. Use a dump from THIS device.');
      }
      const liveDpd = await this.read(0x110000, 0x111000 - 0x110000);
      if (!bytesEqual(liveDpd, rom.subarray(0x110000, 0x111000))) {
        throw new Error('Live DPD bytes (0x110000–0x110FFF) differ from candidate image. Use a dump from THIS device.');
      }
      if (opts.source) {
        if (opts.source.length !== FLASH_SIZE ||
            !bytesEqual(liveBootPram, opts.source.subarray(0x000000, 0x011000)) ||
            !bytesEqual(liveDpd, opts.source.subarray(0x110000, 0x111000))) {
          throw new Error('Loaded source ROM does not belong to this physical device (Boot/PRAM or DPD mismatch).');
        }
      }
      const bootPramSha = await sha256Hex(liveBootPram);
      const dpdSha = await sha256Hex(liveDpd);
      const unitFingerprint = `${bootPramSha}:${dpdSha}`;

      // Reconstruct a fresh snapshot by reading the blocks that have changed.
      // The full snapshot is checked again immediately before any write.
      const known = opts.knownBackup?.length === FLASH_SIZE ? opts.knownBackup : null;
      let backupBytes;
      let reusedBackup = false;
      if (known) {
        backupBytes = new Uint8Array(known);
        reusedBackup = true;
        for (let off = 0; off < FLASH_SIZE; off += BLOCK64) {
          if (shouldCancel?.()) throw new Error('Cancelled while checking the recovery copy.');
          if (await this.crc(off, BLOCK64) !== crc32(known, off, BLOCK64)) {
            backupBytes.set(await this.read(off, BLOCK64), off);
            reusedBackup = false;
          }
          if ((off / BLOCK64 & 7) === 7) {
            onProgress?.({ phase: 'backup', done: off + BLOCK64, total: FLASH_SIZE,
              message: 'Checking the device and preparing its recovery copy…' });
          }
        }
      } else {
        backupBytes = await this.dump(onProgress, shouldCancel);
      }
      if (backupBytes.length !== FLASH_SIZE || String.fromCharCode(...backupBytes.subarray(0, 8)) !== 'SONIXDEV') {
        throw new Error('The recovery snapshot has an invalid header or size.');
      }
      const bkBootSha = await sha256Hex(backupBytes.subarray(0x000000, 0x011000));
      const bkDpdSha = await sha256Hex(backupBytes.subarray(0x110000, 0x111000));
      if (bkBootSha !== bootPramSha || bkDpdSha !== dpdSha) {
        throw new Error('Mandatory pre-flash backup Boot/PRAM or DPD hash did not match live preflight read. Refusing to continue.');
      }
      const backupSha = await sha256Hex(backupBytes);
      const savesSha = await sha256Hex(backupBytes.subarray(SAVE_AREA_START, FLASH_SIZE));

      // Always splice live Saves (0xD29000..0xFFFFFF) into the target image so upgrades from an earlier
      // same-device stock dump preserve the latest live save data without ever scheduling save sectors.
      const candidateSha = await sha256Hex(rom);
      const targetRom = new Uint8Array(rom);
      if (keepSaves) {
        targetRom.set(backupBytes.subarray(SAVE_AREA_START, FLASH_SIZE), SAVE_AREA_START);
        keepLiveVault(backupBytes, targetRom);
      }

      const scanEnd = keepSaves ? SAVE_AREA_START : FLASH_SIZE;
      const order = planSectors(backupBytes, targetRom);
      const imageSha = await sha256Hex(targetRom);
      return {
        device: { ...this.info },
        candidate_sha256: candidateSha,
        image_sha256: imageSha,
        target_rom: targetRom,
        unit_fingerprint: unitFingerprint,
        backup_sha256: backupSha,
        backup_bytes: backupBytes,
        reused_backup: reusedBackup,
        only_changed: onlyChanged,
        keep_saves: keepSaves,
        order,
        written_ranges: formatSectorRanges(order),
        sectors_to_write: order.length,
        sectors_skipped: Math.floor(scanEnd / SECTOR) - order.length,
        protected_scheduled: 0,
        protected_before: {
          boot_pram_sha256: bootPramSha,
          dpd_sha256: dpdSha,
          saves_sha256: savesSha,
        },
        created_at: Date.now(),
      };
    }
    async dump(onProgress, shouldCancel) {
      this.ensureReady();
      const img = new Uint8Array(FLASH_SIZE);
      for (let off = 0; off < FLASH_SIZE; off += BLOCK64) {
        if (shouldCancel?.()) throw new Error('Dump cancelled.');
        img.set(await this.read(off, BLOCK64), off);
        onProgress?.({
          phase: 'read',
          done: off + BLOCK64,
          total: FLASH_SIZE,
          message: `Dumping flash ${((off + BLOCK64) / 1048576).toFixed(1)} / 16.0 MiB...`,
        });
      }
      return img;
    }
    async finishWrite(onProgress) {
      onProgress?.({ phase: 'finish', done: 0, total: 1, message: 'Waiting for the device to finish.' });
      try {
        const reply = await this.link.request(CMD_WRITE_FINISH, 0, undefined, 15000);
        if (reply.payload.length === 0) return { finalization: 'acknowledged' };
        return { finalization: 'unconfirmed', finalization_detail: 'The finish reply was malformed.' };
      } catch (e) {
        return {
          finalization: e instanceof CommandRejectedError ? 'rejected' : 'unconfirmed',
          finalization_detail: e.message,
        };
      } finally {
        this.reportLink();
      }
    }
    async checkInterruptedUpdate(snapshot, target, order, checkpoint, onProgress, shouldCancel) {
      const {verified, pending} = checkpoint;
      if (!Number.isInteger(verified) || verified < 0 || verified > order.length ||
          (pending !== null && (pending !== verified || pending >= order.length))) {
        throw new Error('Invalid recovery journal.');
      }
      const expected = snapshot.slice();
      for (const addr of order.slice(0, verified))
        expected.set(target.subarray(addr, addr + SECTOR), addr);
      const addr = pending === null ? null : order[pending];
      const pendingBlock = addr === null ? null : addr & ~(BLOCK64 - 1);
      if (addr !== null) {
        const block = await this.read(pendingBlock, BLOCK64);
        const known = expected.subarray(pendingBlock, pendingBlock + BLOCK64);
        if (!bytesEqual(block, known)) {
          expected.set(target.subarray(addr, addr + SECTOR), addr);
          if (!bytesEqual(block, expected.subarray(pendingBlock, pendingBlock + BLOCK64)))
            throw new Error('Interrupted sector or its neighbors differ at ' + hexAddr(addr) + '. Keep your Tama powered on.');
        }
      }
      const check = await this.verifyAllBlocksCrc(expected, onProgress, shouldCancel, 'Checking interrupted update');
      if (!check.ok) throw new Error('Interrupted image differs at ' + hexAddr(check.firstBadAddr) + '. Keep your Tama powered on.');
      // CRC comparison classifies the complete intermediate image. Before
      // skipping a write, require full bytes for every previously written sector.
      const limit = addr !== null &&
        bytesEqual(expected.subarray(addr, addr + SECTOR), target.subarray(addr, addr + SECTOR))
        ? verified + 1 : verified;
      for (const [i, sector] of order.slice(0, limit).entries()) {
        if (shouldCancel?.()) throw new Error('Cancelled while checking the interrupted update.');
        if (!bytesEqual(await this.read(sector, SECTOR), target.subarray(sector, sector + SECTOR)))
          throw new Error('Previously written bytes differ at ' + hexAddr(sector) + '.');
        onProgress?.({phase:'recover_check', done:i + 1, total:limit, message:'Reading back previously written sectors…'});
      }
      return limit;
    }
    async flash(rom, opts = {}, onProgress, shouldCancel) {
      if (rom.length !== FLASH_SIZE || String.fromCharCode(...rom.subarray(0, 8)) !== 'SONIXDEV') {
        throw new Error('Image must be a valid 16 MiB SONIXDEV Paradise ROM.');
      }
      this.ensureReady();
      const t0 = performance.now();
      checkDevice(this.info);
      if (opts.only_changed === false || opts.studio === false) throw new Error("Studio requires changed sectors only.");
      const studio = true;
      const keepSaves = studio ? true : (opts.keep_saves !== false);
      const verifyAfter = opts.verify_after !== false;
      if (studio && opts.keep_saves === false) {
        throw new Error('Save preservation is mandatory in Studio and cannot be disabled.');
      }

      const candidateRom = new Uint8Array(rom);
      const candidateSha = await sha256Hex(candidateRom);
      const plan = opts.plan;
      const planMatchesCandidate = plan && (plan.candidate_sha256 === candidateSha || plan.image_sha256 === candidateSha);
      if (!planMatchesCandidate) throw new Error('Stale preflight plan or missing backup.');
      if (!verifyAfter || !keepSaves || !plan.only_changed || !opts.snapshot) throw new Error('A checked recovery snapshot is required.');
      const snapshot = new Uint8Array(opts.snapshot);
      if (snapshot.length !== FLASH_SIZE || await sha256Hex(snapshot) !== plan.backup_sha256)
        throw new Error('Backup snapshot does not match the device check.');
      checkDevice(this.info);
      if (plan.device.jedec_id !== this.info.jedec_id || plan.device.edition_id !== this.info.edition_id)
        throw new Error('Device identity changed. Run preflight again.');

      const targetRom = plan.target_rom ? new Uint8Array(plan.target_rom) : new Uint8Array(candidateRom);
      if (keepSaves) {
        targetRom.set(snapshot.subarray(SAVE_AREA_START, FLASH_SIZE), SAVE_AREA_START);
        keepLiveVault(snapshot, targetRom);
      }
      const imageSha = await sha256Hex(targetRom);
      if (plan.image_sha256 !== imageSha) throw new Error('Stale preflight target hash. Run preflight again.');

      const order = planSectors(snapshot, targetRom);
      if (order.length !== plan.order.length || order.some((s, i) => s !== plan.order[i]))
        throw new Error('Sector order changed. Preflight again.');
      const sectorsSkipped = plan.sectors_skipped;
      const sectorsKeptSaves = Math.floor((FLASH_SIZE - SAVE_AREA_START) / SECTOR);
      let startSector = 0;
      let preCheck;
      if (opts.resume) {
        const protectedNow = await this.hashProtectedRegions(onProgress, shouldCancel, 'Rechecking protected data');
        for (const key of ['boot_pram_sha256', 'dpd_sha256', 'saves_sha256']) {
          if (protectedNow[key] !== plan.protected_before[key]) throw new Error('Protected data changed. This journal cannot be resumed.');
        }
        startSector = await this.checkInterruptedUpdate(snapshot, targetRom, order, opts.resume, onProgress, shouldCancel);
      } else {
        preCheck = await this.verifyAllBlocksCrc(snapshot, onProgress, shouldCancel, 'Confirming live flash unchanged');
        if (!preCheck.ok)
          throw new Error(`Device contents changed after preflight (mismatch at ${hexAddr(preCheck.firstBadAddr)}). No writes allowed.`);
      }

      if (!order.length) {
        return {
          ...await this.finishWrite(onProgress),
          device: this.info,
          image_sha256: imageSha,
          backup_sha256: plan.backup_sha256,
          backup_bytes: plan.backup_bytes || null,
          sectors_written: 0,
          written_ranges: [],
          sectors_skipped: sectorsSkipped,
          sectors_kept_saves: sectorsKeptSaves,
          verified_blocks: preCheck?.checkedBlocks ?? FLASH_SIZE / BLOCK64,
          verified_written_sectors: 0,
          protected_before: plan.protected_before,
          protected_after: plan.protected_before,
          protected_hashes_verified: true,
          write_verified: true,
          boot_and_save_verified: false,
          elapsed_ms: Math.round(performance.now() - t0),
        };
      }

      if (startSector < order.length) {
        // Check writer state
        let st = null;
        for (let t = 0; t < 3 && !st; t++) {
          try { st = await this.link.request(CMD_WRITE_STATE, 0, undefined, 6000); }
          catch (e) { if (!(e instanceof TimeoutError)) throw e; }
        }
        if (!st || st.status !== 0 || st.payload.length < 16) {
          throw new Error('Device stopped answering or returned invalid WRITE_STATE before write began (nothing written).');
        }
        if (!u32(st.payload, 12)) {
          onProgress?.({ phase: 'prepare', done: 0, total: 1, message: 'Preparing flash controller...' });
          const test = await this.link.request(CMD_WRITE_TEST, 0, undefined, 15000);
          if (test.status !== 0 || test.payload.length !== 4 || u32(test.payload, 0) !== 0) {
            throw new Error('Applet flash self-test failed (nothing written).');
          }
        }

        const begin = new Uint8Array(36);
        begin.set(await sha256(targetRom), 0);
        w32(begin, 32, crc32(targetRom));
        const beginRep = await this.link.request(CMD_WRITE_BEGIN, 0, begin, 15000);
        if (beginRep.status !== 0) throw new Error(`CMD_WRITE_BEGIN rejected (status ${beginRep.status}).`);
      }

      for (let i = startSector; i < order.length; i++) {
        if (shouldCancel?.()) {
          throw new Error(`Write cancelled after ${i}/${order.length} sectors! Keep device powered on; inspect flash state before next write.`);
        }
        const s = order[i];
        const data = targetRom.slice(s, s + SECTOR);
        await opts.checkpoint?.({verified: i, pending: i});
        const recoverWrite = this.io.reopen ? async () => {
          await this.recoverReadLink(onProgress, `Checking the interrupted write at ${hexAddr(s)}.`);
          const protectedNow = await this.hashProtectedRegions(onProgress, shouldCancel, 'Rechecking protected data');
          for (const key of ['boot_pram_sha256', 'dpd_sha256', 'saves_sha256']) {
            if (protectedNow[key] !== plan.protected_before[key]) throw new Error('Protected data changed during recovery.');
          }
          return await this.checkInterruptedUpdate(snapshot, targetRom, order, {verified:i, pending:i},
            onProgress, shouldCancel) === i + 1;
        } : null;
        await this.putSector(s, data, true, onProgress, snapshot.subarray(s, s + SECTOR), recoverWrite);
        await this.collectWriteProfile();
        await sleep(25);
        let readback;
        try {
          readback = await this.read(s, SECTOR);
        } catch (e) {
          if (!(e instanceof ReadExhausted) || !this.io.reopen || this.io.closed) throw e;
          // The sector was acknowledged. Never replay it. Reopen only the
          // same port and verify the complete intermediate image before
          // letting the existing loop issue another write.
          await this.recoverReadLink(onProgress, `Paused at ${hexAddr(s)}. Reopening the port to check the write.`);
          try {
            readback = await this.read(s, SECTOR);
          } catch (error) {
            if (!(error instanceof ReadExhausted) || this.io.baud === BAUD) throw error;
            await this.recoverReadLink(onProgress, 'Reads still stalled. Switching to compatibility speed.', true);
            readback = await this.read(s, SECTOR);
          }
          if (!bytesEqual(readback, data)) throw Error('Recovered sector differs at ' + hexAddr(s));
          const expected = snapshot.slice();
          for (let j = 0; j <= i; j++) {
            const start = order[j];
            expected.set(targetRom.subarray(start, start + SECTOR), start);
          }
          const check = await this.verifyAllBlocksCrc(expected, onProgress, shouldCancel, 'Checking interrupted update');
          if (!check.ok) throw Error('Interrupted image differs at ' + hexAddr(check.firstBadAddr));
          const protectedNow = await this.hashProtectedRegions(onProgress, shouldCancel, 'Rechecking protected data');
          for (const key of ['boot_pram_sha256', 'dpd_sha256', 'saves_sha256']) {
            if (protectedNow[key] !== plan.protected_before[key]) throw Error('Protected data changed during recovery.');
          }
          this.stats.recoveredReads++;
        }
        if (!bytesEqual(readback, data))
          throw new Error('Immediate readback mismatch at ' + hexAddr(s) + '. Stop and keep power on.');

        await opts.checkpoint?.({verified: i + 1, pending: null});
        this.stats.completedWrites++;
        this.reportLink();
        onProgress?.({
          phase: 'write',
          done: i + 1,
          total: order.length,
          message: `Flashing sector ${i + 1}/${order.length} (${hexAddr(s)})...`,
        });
      }

      let verifiedBlocks = 0;
      let verifiedWrittenSectors = 0;
      const verifyInstalled = async () => {
        verifiedWrittenSectors = 0;
        // Full 16 MiB (256 x 64 KiB) on-device CRC-32 verification (~3s)
        const postCrc = await this.verifyAllBlocksCrc(targetRom, onProgress, shouldCancel, 'Verifying full 16 MiB CRCs');
        if (!postCrc.ok) {
          throw new Error(`Post-flash CRC verification failed at ${hexAddr(postCrc.firstBadAddr)}! Keep device powered on; do not boot.`);
        }
        verifiedBlocks = postCrc.checkedBlocks;

        // Independent full byte-for-byte readback of every written sector
        for (let i = 0; i < order.length; i++) {
          const s = order[i];
          const rb = await this.read(s, SECTOR);
          if (!bytesEqual(rb, targetRom.subarray(s, s + SECTOR))) {
            throw new Error(`Post-flash sector readback mismatch at ${hexAddr(s)}! Keep device powered on; do not boot.`);
          }
          verifiedWrittenSectors++;
          onProgress?.({
            phase: 'readback',
            done: i + 1,
            total: order.length,
            message: `Reading back written sectors (${verifiedWrittenSectors}/${order.length})...`,
          });
        }
        return this.hashProtectedRegions(onProgress, shouldCancel, 'Checking boot, device data and save');
      };

      let postProt;
      try {
        postProt = await verifyInstalled();
      } catch (error) {
        if (!(error instanceof ReadExhausted) || !this.io.reopen || this.io.closed) throw error;
        await this.recoverReadLink(onProgress, 'Reads stalled after writing. Reconnecting to verify the installed bytes.');
        try {
          postProt = await verifyInstalled();
        } catch (retryError) {
          if (!(retryError instanceof ReadExhausted) || this.io.baud === BAUD) throw retryError;
          await this.recoverReadLink(onProgress, 'Verification still stalled. Switching to compatibility speed.', true);
          postProt = await verifyInstalled();
        }
        this.stats.recoveredReads++;
        this.reportLink();
      }
      if (postProt.boot_pram_sha256 !== plan.protected_before.boot_pram_sha256) {
        throw new Error('CRITICAL: Post-write Boot/PRAM SHA-256 changed! Do NOT power-cycle; restore backup immediately.');
      }
      if (postProt.dpd_sha256 !== plan.protected_before.dpd_sha256) {
        throw new Error('CRITICAL: Post-write DPD SHA-256 changed! Do NOT power-cycle; restore backup immediately.');
      }
      if (keepSaves && postProt.saves_sha256 !== plan.protected_before.saves_sha256) {
        throw new Error('CRITICAL: Post-write Saves (0xD29000–0xFFFFFF) SHA-256 changed! Do NOT power-cycle; restore backup immediately.');
      }

      return {
        ...await this.finishWrite(onProgress),
        device: this.info,
        image_sha256: imageSha,
        backup_sha256: plan.backup_sha256,
        backup_bytes: plan.backup_bytes || null,
        sectors_written: order.length,
        written_ranges: plan.written_ranges,
        sectors_skipped: sectorsSkipped,
        sectors_kept_saves: sectorsKeptSaves,
        verified_blocks: verifiedBlocks,
        verified_written_sectors: verifiedWrittenSectors,
        protected_before: plan.protected_before,
        protected_after: {
          boot_pram_sha256: postProt.boot_pram_sha256,
          dpd_sha256: postProt.dpd_sha256,
          saves_sha256: postProt.saves_sha256,
        },
        protected_hashes_verified: true,
        write_verified: verifyAfter,
        boot_and_save_verified: false,
        elapsed_ms: Math.round(performance.now() - t0),
      };
    }
    async close() {
      this.reportLink();
      await this.io.close();
    }
  }

  function requestWebSerialPort() {
    if (typeof navigator === 'undefined' || !('serial' in navigator)) {
      throw new Error('Web Serial is unavailable in this browser. Use Chrome/Edge or the native Paradise Eco desktop app.');
    }
    return navigator.serial.requestPort();
  }

  async function configureSpeed(dev, maxBaud, onProgress) {
    const { io, link } = dev;
    // Reconnects can find a RAM flasher still running at a previous speed.
    // Both endpoints must agree before a backup or write can start.
    if (io.baud > maxBaud) {
      if (!(dev.info.capabilities & CAP_SET_BAUD)) throw Error('This flasher cannot lower its speed.');
      try {
        await link.request(CMD_SET_BAUD, 0, u32le(26), 1500);
        await sleep(30);
        await io.setBaud(BAUD);
        link.clear();
        await dev.hello(1500);
      } catch (error) {
        throw Error('Could not confirm 460,800 baud. Keep power connected. No write started. ' + error.message);
      }
    }
    if (io.baud === BAUD && maxBaud > BAUD) {
      await speedUp(link, dev, io, onProgress, maxBaud);
    }
    dev.info.baud_rate = io.baud;
    dev.reportLink();
  }

  async function speedUp(link, dev, io, onProgress, maxBaud) {
    if (!io.setBaud || !dev.info || !(dev.info.capabilities & CAP_SET_BAUD)) return false;
    const tiers = BAUD_TIERS.filter(t => t.baud <= Math.min(maxBaud, sessionBestBaud || maxBaud));
    for (const tier of tiers) {
      if (io.baud === tier.baud) {
        dev.info.baud_rate = tier.baud;
        sessionBestBaud = tier.baud;
        return true;
      }
      onProgress?.({ phase: 'connect', done: 0, total: 1, message: `Negotiating ${tier.baud.toLocaleString()} baud...` });
      try {
        await link.request(CMD_SET_BAUD, 0, u32le(tier.div), 1500);
      } catch (e) {
        if (e instanceof CommandRejectedError) continue;
        throw new Error('Speed change unconfirmed. Keep power connected and reconnect before writing.');
      }

      await sleep(30);
      let switched = false;
      try {
        await io.setBaud(tier.baud);
        switched = true;
      } catch (_) {
        try { await io.setBaud(BAUD); } catch (_) {}
      }
      link.clear();

      if (switched) {
        for (let t = 0; t < 2; t++) {
          try {
            await dev.hello(900);
            dev.info.baud_rate = tier.baud;
            sessionBestBaud = tier.baud;
            return true;
          } catch (e) {
            if (!(e instanceof TimeoutError)) throw e;
          }
        }
        try { await io.setBaud(BAUD); } catch (_) {}
        link.clear();
      }

      // Wait for flashapp.bin's ~3s trial timer to revert back to 460800 before trying next lower tier
      const end = Date.now() + 8000;
      let recovered = false;
      while (Date.now() < end) {
        try {
          await dev.hello(1200);
          dev.info.baud_rate = BAUD;
          recovered = true;
          break;
        } catch (e) {
          if (!(e instanceof TimeoutError)) throw e;
        }
      }
      if (!recovered) {
        throw new Error('Flasher did not answer after baud fallback. Keep power connected and check the adapter.');
      }
    }
    sessionBestBaud = BAUD;
    return false;
  }

  async function connectWebSerial(onProgress, shouldCancel, selectedPort, maxBaud = BAUD, onLink) {
    if (![BAUD, FAST_BAUD, 2000000].includes(maxBaud)) throw Error('Invalid serial speed.');
    const port = selectedPort ?? await requestWebSerialPort();
    const io = await serialOpen(port);
    const link = new Link(io);
    const dev = new WebParadiseDevice(io, link);
    dev.onLink = onLink;
    try {
      // Probe if RAM flasher is already running (check cached fast baud first, then 460800, then fast tiers)
      const probeOrder = [];
      if (sessionBestBaud && sessionBestBaud !== BAUD) probeOrder.push(sessionBestBaud);
      probeOrder.push(BAUD);
      for (const t of BAUD_TIERS) {
        if (!probeOrder.includes(t.baud)) probeOrder.push(t.baud);
      }

      for (const rate of probeOrder) {
        if (shouldCancel?.()) throw new Error('Cancelled.');
        onProgress?.({ phase: 'connect', done: 0, total: 1, message: `Probing connected Paradise at ${rate.toLocaleString()} baud...` });
        let opened = true;
        if (io.baud !== rate) {
          try {
            await io.setBaud(rate);
          } catch (_) {
            opened = false;
          }
        }
        if (!opened) continue;
        link.clear();
        try {
          await dev.hello(rate === BAUD ? 1500 : 900);
          dev.info.baud_rate = rate;
          if (rate !== BAUD) sessionBestBaud = rate;
          await configureSpeed(dev, maxBaud, onProgress);
          return dev;
        } catch (e) { if (!(e instanceof TimeoutError)) throw e; }
      }

      await io.setBaud(BAUD);
      link.clear();

      // Probe download screen
      let ok = false;
      for (let t = 0; t < 3 && !ok; t++) {
        if (shouldCancel?.()) throw new Error('Cancelled.');
        await io.write(ascii('\r\n'));
        await sleep(150);
        link.clear();
        await link.writeLine('ECHO REQ');
        const end = Date.now() + 2000;
        while (Date.now() < end) {
          try {
            const line = await link.waitLine(Math.max(50, end - Date.now()));
            if (line.includes('ECHO REP')) { ok = true; break; }
          } catch (_) { break; }
        }
      }
      if (!ok) {
        if (io.rx === 0) {
          throw new Error('No data received from USB-UART adapter. Open Planet -> CONNECTION -> DOWNLOAD on your Paradise and check TX/RX/GND wiring.');
        }
        throw new Error(`Received ${io.rx} unreadable bytes (${io.rxHead}). Check TX/RX swap and adapter driver.`);
      }

      const appBin = await loadFlashAppBinary();
      if (appBin.length !== FLASHAPP_EXPECTED_LEN || await sha256Hex(appBin) !== FLASHAPP_EXPECTED_SHA256)
        throw Error('Unexpected RAM flasher. Load cancelled.');
      const pdlo = buildPdlo(appBin);
      link.clear();
      await link.writeLine('PKT ' + pdlo.length);
      const ack = await link.waitLine(4000).catch(() => '');
      if (!ack.startsWith('ACK')) throw new Error('The device did not acknowledge the packet header. Check that Connection → Download is open.');

      let idx = 0, guard = 0;
      while (idx * CHUNK < pdlo.length) {
        if (shouldCancel?.()) throw new Error('Cancelled.');
        if (++guard > 200) throw new Error('Too many PDLO retries.');
        const off = idx * CHUNK;
        const n = Math.min(CHUNK, pdlo.length - off);
        await io.write(await buildPdloChunk(idx, pdlo.subarray(off, off + n)));
        const r = await link.waitLine(6000);
        if (r.startsWith('ACK')) {
          idx++;
          onProgress?.({
            phase: 'load',
            done: Math.min(idx * CHUNK, pdlo.length),
            total: pdlo.length,
            message: `Loading Paradise Eco RAM flasher (${idx}/17)...`,
          });
        } else if (r.startsWith('ENQ')) {
          const e = parseInt(r.slice(3), 10);
          if (!Number.isInteger(e) || e < 0 || e > idx) throw Error('Invalid loader retry index.');
          idx = e;
        } else if (r.startsWith('CAN')) {
          throw new Error('Device cancelled PDLO load.');
        }
      }

      await sleep(1200);
      link.clear();
      for (let t = 0; t < 4; t++) {
        try {
          await dev.hello(4000);
          await configureSpeed(dev, maxBaud, onProgress);
          return dev;
        } catch (e) { if (!(e instanceof TimeoutError)) throw e; }
      }
      throw new Error('Flasher loaded into RAM but did not respond. Keep power connected and check the adapter.');
    } catch (e) {
      await io.close();
      throw e;
    }
  }

  root.ParadiseEcoFlash = {
    isSupported: () => typeof navigator !== 'undefined' && 'serial' in navigator,
    resetSessionBaud: () => { sessionBestBaud = null; },
    connectWebSerial,
    configureSpeed,
    requestWebSerialPort,
    planSectors, WebParadiseDevice,
    Link,
    TimeoutError,
    crc32,
    sha256,
    sha256Hex,
    cobsEncode,
    cobsDecode,
    isSectorWritableParadise,
    formatSectorRanges,
    BAUD,
    FAST_BAUD,
    FLASH_SIZE,
    SECTOR,
    SAVE_AREA_START,
    PARADISE_PROTECTED,
  };
})(typeof window !== 'undefined' ? window : globalThis);
