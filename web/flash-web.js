/**
 * Paradise Eco — Web Serial UART Dumper & Delta Flasher (460800/921600 baud, 8N1)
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
  const SAVE_AREA_START = 0xD29000;
  const BAUD = 460800;
  const FAST_BAUD = 921600;
  const FAST_BAUD_DIV = 13;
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
    for (const url of ['./assets/flashapp.bin', '../firmware/flashapp.bin', './flashapp.bin']) {
      try {
        const res = await fetch(url);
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

  class Link {
    constructor(io) {
      this.io = io;
      this.session = ((Math.random() * 0x7FFFFFFF) | 0) + 1;
      this.seq = 0;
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
          if (s) this.lines.push(s);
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
      if (d.length !== 28 + plen || u32(d, 24 + plen) !== crc32(d, 0, 24 + plen)) return null;
      return { type: d[6], seq: u32(d, 12), off: u32(d, 16), status: d[22] | (d[23] << 8), payload: d.slice(24, 24 + plen) };
    }
    async until(test, ms, label) {
      const end = Date.now() + ms;
      for (;;) {
        const r = test();
        if (r) return r;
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
    async request(type, off, payload = new Uint8Array(0), ms = 6000) {
      const seq = ++this.seq;
      await this.io.write(this.frame(type, seq, off >>> 0, payload));
      return this.until(() => {
        while (this.frames.length) {
          const f = this.frames.shift();
          if (f.type !== type || f.seq !== seq || f.off !== (off >>> 0)) continue;
          if (f.status !== 0) throw new Error(`Flasher rejected command ${type} at 0x${off.toString(16)} (status ${f.status}).`);
          return f;
        }
        return null;
      }, ms, `cmd=${type} off=0x${(off >>> 0).toString(16)}`);
    }
    async requestBatch(type, off, take, ms) {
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
    io.setBaud = async (baud) => {
      if (baud === io.baud) return;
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

  class WebParadiseDevice {
    constructor(io, link) {
      this.io = io;
      this.link = link;
      this.info = null;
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
        for (let t = 0; t < 5 && !got; t++) {
          try {
            const x = await this.link.request(CMD_READ, off + o, u32le(take));
            if (x.payload.length === take && !x.status) got = x;
          } catch (e) { if (!(e instanceof TimeoutError)) throw e; }
        }
        if (!got) throw new Error(`Flash read error at 0x${(off + o).toString(16)}`);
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
      throw new Error(`No CRC reply at 0x${off.toString(16)}`);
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
      throw new Error(`No sector comparison reply at 0x${at.toString(16)}`);
    }
    async putSector(addr, data, fast = false) {
      const blk = this.block;
      const want = crc32(data, 0, SECTOR);
      const ask = async (type, off, pl, ms) => {
        for (let t = 0; ; t++) {
          try { return await this.link.request(type, off, pl, ms); }
          catch (e) { if (!(e instanceof TimeoutError && t < 2)) throw e; }
        }
      };
      if (fast && this.info.fast_write && addr !== 0) {
        const c = await ask(CMD_WRITE_SECTOR, addr, data, 15000);
        if (c.payload.length !== 8) throw new Error(`Sector 0x${addr.toString(16)} rejected.`);
        if (u32(c.payload, 4) || u32(c.payload, 0) !== want) {
          throw new Error(`Sector 0x${addr.toString(16)} mismatch after write. Keep device on and retry.`);
        }
        return;
      }
      for (let attempt = 0; attempt < 3; attempt++) {
        for (let o = 0; o < SECTOR; o += blk) {
          await ask(CMD_WRITE_DATA, addr + o, data.subarray(o, o + blk), 5000);
        }
        const c = await ask(CMD_WRITE_COMMIT, addr, u32le(want), 15000);
        if (c.payload.length !== 8) throw new Error(`Sector 0x${addr.toString(16)} rejected.`);
        const st = u32(c.payload, 4);
        if (st === 2) continue;
        if (st || u32(c.payload, 0) !== want) {
          throw new Error(`Sector 0x${addr.toString(16)} mismatch after write. Keep device on and retry.`);
        }
        return;
      }
      throw new Error(`Sector 0x${addr.toString(16)} failed after 3 attempts.`);
    }
    async dump(onProgress, shouldCancel) {
      this.ensureReady();
      const img = new Uint8Array(FLASH_SIZE);
      const empty = this.info.fast_write ? new Uint8Array(BLOCK64).fill(0xFF) : null;
      for (let off = 0; off < FLASH_SIZE; off += BLOCK64) {
        if (shouldCancel?.()) throw new Error('Dump cancelled.');
        if (empty) {
          const mask = await this.compareSectors(empty, 0, off);
          img.fill(0xFF, off, off + BLOCK64);
          const batch = mask === 0xFFFF ? await this.readBlock(off) : null;
          if (batch) img.set(batch, off);
          else {
            for (let i = 0; i < BLOCK64 / SECTOR; i++) {
              if (mask & (1 << i)) img.set(await this.read(off + i * SECTOR, SECTOR), off + i * SECTOR);
            }
          }
        } else {
          img.set(await this.read(off, BLOCK64), off);
        }
        onProgress?.({
          phase: 'read',
          done: off + BLOCK64,
          total: FLASH_SIZE,
          message: `Dumping flash ${((off + BLOCK64) / 1048576).toFixed(1)} / 16.0 MiB...`,
        });
      }
      return img;
    }
    async flash(rom, opts, onProgress, shouldCancel) {
      if (rom.length !== FLASH_SIZE || String.fromCharCode(...rom.subarray(0, 8)) !== 'SONIXDEV') {
        throw new Error('Image must be a valid 16 MiB SONIXDEV Paradise ROM.');
      }
      this.ensureReady();
      const t0 = performance.now();
      const onlyChanged = opts?.only_changed !== false;
      const keepSaves = opts?.keep_saves !== false;
      const verifyAfter = opts?.verify_after !== false;

      const imageLayout = await detectLayout((off, len) => rom.subarray(off, off + len));
      if (!imageLayout) throw new Error('Unknown image layout.');
      const liveLayout = await detectLayout((off, len) => this.read(off, len));
      if (liveLayout !== imageLayout) throw new Error('Connected device has an unknown or different flash layout.');
      if (imageLayout === 'mylab') throw new Error('Direct MyLab flashing is disabled in Studio.');
      validateParadiseArchive(rom);

      if (keepSaves) {
        const imageFamily = editionFamily(detectRomEditionId(rom));
        if (!imageFamily || imageFamily !== editionFamily(this.info.edition_id)) {
          throw new Error('Keep Saves requires matching, recognized Paradise edition families.');
        }
      }
      for (const [start, end] of PARADISE_PROTECTED) {
        for (let off = start; off < end; off += BLOCK64) {
          if (shouldCancel?.()) throw new Error('Cancelled before writing.');
          const live = await this.read(off, Math.min(BLOCK64, end - off));
          if (live.some((value, i) => value !== rom[off + i])) {
            throw new Error(`Live boot or loader bytes differ near 0x${off.toString(16)}. Use a dump from this device.`);
          }
        }
      }

      const scanEnd = keepSaves ? SAVE_AREA_START : FLASH_SIZE;
      const changed = [];
      for (let off = 0; off < scanEnd; off += BLOCK64) {
        if (shouldCancel?.()) throw new Error('Cancelled before writing.');
        const blen = Math.min(BLOCK64, scanEnd - off);
        if (!onlyChanged) {
          for (let s = off; s < off + blen; s += SECTOR) {
            if (!PARADISE_PROTECTED.some(([start, end]) => s >= start && s < end)) changed.push(s);
          }
        } else if ((await this.crc(off, blen)) !== crc32(rom, off, blen)) {
          if (this.info.fast_write && blen === BLOCK64) {
            const mask = await this.compareSectors(rom, off);
            for (let i = 0; i < 16; i++) {
              const s = off + i * SECTOR;
              if ((mask & (1 << i)) && !PARADISE_PROTECTED.some(([start, end]) => s >= start && s < end)) changed.push(s);
            }
          } else {
            for (let s = off; s < off + blen; s += SECTOR) {
              if (PARADISE_PROTECTED.some(([start, end]) => s >= start && s < end)) continue;
              if ((await this.crc(s, SECTOR)) !== crc32(rom, s, SECTOR)) changed.push(s);
            }
          }
        }
        onProgress?.({
          phase: 'compare',
          done: off + blen,
          total: scanEnd,
          message: `Comparing flash CRCs (${Math.round((off + blen) / BLOCK64)}/${Math.round(scanEnd / BLOCK64)})...`,
        });
      }

      const order = [
        ...changed.filter((s) => s >= PARADISE_ARCHIVE),
        ...changed.filter((s) => s < PARADISE_ARCHIVE),
      ];
      const sectorsSkipped = Math.floor(scanEnd / SECTOR) - order.length;
      const sectorsKeptSaves = keepSaves ? Math.floor((FLASH_SIZE - SAVE_AREA_START) / SECTOR) : 0;

      if (!order.length) {
        await this.link.request(CMD_WRITE_FINISH, 0, undefined, 10000);
        return {
          device: this.info,
          sectors_written: 0,
          sectors_skipped: sectorsSkipped,
          sectors_kept_saves: sectorsKeptSaves,
          verified_blocks: 0,
          elapsed_ms: Math.round(performance.now() - t0),
        };
      }

      // Check writer state
      let st = null;
      for (let t = 0; t < 3 && !st; t++) {
        try { st = await this.link.request(CMD_WRITE_STATE, 0, undefined, 6000); }
        catch (e) { if (!(e instanceof TimeoutError)) throw e; }
      }
      if (!st) throw new Error('Device stopped answering before write began (nothing written).');
      if (!(st.payload.length >= 16 && u32(st.payload, 12))) {
        onProgress?.({ phase: 'prepare', done: 0, total: 1, message: 'Preparing flash controller...' });
        const test = await this.link.request(CMD_WRITE_TEST, 0, undefined, 15000);
        if (test.payload.length !== 4 || u32(test.payload, 0) !== 0) throw new Error('Applet flash self-test failed.');
      }

      const begin = new Uint8Array(36);
      begin.set(await sha256(rom), 0);
      w32(begin, 32, crc32(rom));
      await this.link.request(CMD_WRITE_BEGIN, 0, begin, 15000);

      for (let i = 0; i < order.length; i++) {
        if (shouldCancel?.()) throw new Error('Write cancelled! Keep device powered on and flash again.');
        const s = order[i];
        await this.putSector(s, rom.subarray(s, s + SECTOR), true);
        onProgress?.({
          phase: 'write',
          done: i + 1,
          total: order.length,
          message: `Flashing sector ${i + 1}/${order.length} (0x${s.toString(16).toUpperCase().padStart(6, '0')})...`,
        });
      }

      let verifiedBlocks = 0;
      if (verifyAfter) {
        for (let off = 0; off < scanEnd; off += BLOCK64) {
          const blen = Math.min(BLOCK64, scanEnd - off);
          if (this.info.fast_write && blen === BLOCK64) {
            const mask = await this.compareSectors(rom, off);
            if (mask) {
              let bad = off;
              for (let i = 0; i < 16; i++) if (mask & (1 << i)) { bad = off + i * SECTOR; break; }
              throw new Error(`Post-flash CRC verification failed at 0x${bad.toString(16)}! Keep device on and retry.`);
            }
          } else if ((await this.crc(off, blen)) !== crc32(rom, off, blen)) {
            throw new Error(`Post-flash CRC verification failed at 0x${off.toString(16)}! Keep device on and retry.`);
          }
          verifiedBlocks++;
          onProgress?.({
            phase: 'verify',
            done: off + blen,
            total: scanEnd,
            message: `Verifying CRCs (${verifiedBlocks}/${Math.round(scanEnd / BLOCK64)})...`,
          });
        }
      }

      await this.link.request(CMD_WRITE_FINISH, 0, undefined, 15000);
      return {
        device: this.info,
        sectors_written: order.length,
        sectors_skipped: sectorsSkipped,
        sectors_kept_saves: sectorsKeptSaves,
        verified_blocks: verifiedBlocks,
        elapsed_ms: Math.round(performance.now() - t0),
      };
    }
    async close() { await this.io.close(); }
  }

  function requestWebSerialPort() {
    if (typeof navigator === 'undefined' || !('serial' in navigator)) {
      throw new Error('Web Serial is unavailable in this browser. Use Chrome/Edge or the native Paradise Eco desktop app.');
    }
    return navigator.serial.requestPort();
  }

  async function speedUp(link, dev, io) {
    if (!io.setBaud || io.baud === FAST_BAUD || !dev.info || !(dev.info.capabilities & CAP_SET_BAUD)) return false;
    try {
      await link.request(CMD_SET_BAUD, 0, u32le(FAST_BAUD_DIV), 1500);
    } catch (e) {
      if (!(e instanceof TimeoutError)) throw e;
      return false;
    }

    await sleep(30);
    let switched = false;
    try {
      await io.setBaud(FAST_BAUD);
      switched = true;
    } catch (_) {
      try { await io.setBaud(BAUD); } catch (_) {}
    }
    link.clear();

    if (switched) {
      for (let t = 0; t < 2; t++) {
        try {
          await dev.hello(1200);
          dev.info.baud_rate = FAST_BAUD;
          return true;
        } catch (e) {
          if (!(e instanceof TimeoutError)) throw e;
        }
      }
      try { await io.setBaud(BAUD); } catch (_) {}
      link.clear();
    }

    const end = Date.now() + 12000;
    for (;;) {
      try {
        await dev.hello(1800);
        dev.info.baud_rate = BAUD;
        return false;
      } catch (e) {
        if (!(e instanceof TimeoutError)) throw e;
        if (Date.now() > end) throw new Error('Flasher did not answer after fast-baud fallback. Power-cycle and retry.');
      }
    }
  }

  async function connectWebSerial(onProgress, shouldCancel, selectedPort) {
    const port = selectedPort ?? await requestWebSerialPort();
    const io = await serialOpen(port);
    const link = new Link(io);
    const dev = new WebParadiseDevice(io, link);
    try {
      onProgress?.({ phase: 'connect', done: 0, total: 1, message: 'Probing connected Paradise at 460800 baud...' });
      try {
        await dev.hello(2000);
        await speedUp(link, dev, io);
        return dev;
      } catch (e) { if (!(e instanceof TimeoutError)) throw e; }

      // The applet may still be at 921600 baud from an earlier session.
      if (io.setBaud) {
        try {
          await io.setBaud(FAST_BAUD);
          link.clear();
          try {
            await dev.hello(1500);
            dev.info.baud_rate = FAST_BAUD;
            return dev;
          } catch (e) { if (!(e instanceof TimeoutError)) throw e; }
          await io.setBaud(BAUD);
          link.clear();
        } catch (e) {
          if (!(e instanceof TimeoutError)) throw e;
          try { await io.setBaud(BAUD); } catch (_) {}
          link.clear();
        }
      }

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
          throw new Error('No data received from USB-UART adapter. Put Paradise on the CONNECTION download screen and check TX/RX/GND wiring.');
        }
        throw new Error(`Received ${io.rx} unreadable bytes (${io.rxHead}). Check TX/RX swap and adapter driver.`);
      }

      const appBin = await loadFlashAppBinary();
      const pdlo = buildPdlo(appBin);
      link.clear();
      await link.writeLine('PKT ' + pdlo.length);
      const ack = await link.waitLine(4000).catch(() => '');
      if (!ack.startsWith('ACK')) throw new Error('Device did not ACK PKT header — check CONNECTION screen.');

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
            message: `Loading RAM flasher (${idx}/17)...`,
          });
        } else if (r.startsWith('ENQ')) {
          const e = parseInt(r.slice(3), 10);
          if (!Number.isNaN(e)) idx = e;
        } else if (r.startsWith('CAN')) {
          throw new Error('Device cancelled PDLO load.');
        }
      }

      await sleep(1200);
      link.clear();
      for (let t = 0; t < 4; t++) {
        try {
          await dev.hello(4000);
          await speedUp(link, dev, io);
          return dev;
        } catch (e) { if (!(e instanceof TimeoutError)) throw e; }
      }
      throw new Error('Flasher loaded into RAM but did not respond to HELLO. Power-cycle and retry.');
    } catch (e) {
      await io.close();
      throw e;
    }
  }

  root.ParadiseEcoFlash = {
    isSupported: () => typeof navigator !== 'undefined' && 'serial' in navigator,
    connectWebSerial,
    requestWebSerialPort,
    BAUD,
    FLASH_SIZE,
    SAVE_AREA_START,
  };
})(typeof window !== 'undefined' ? window : globalThis);
