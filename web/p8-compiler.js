/* Compile supported .p8 and .p8.png files into P8CT records and a P8BK cartridge bank. */
(function (root) {
  'use strict';

  const P8_MAX_CARTS = 16;

  // Bytecode opcodes (exact match with pico8.rs & firmware/eco_pico8.h)
  const OP_NOP = 0x00, OP_NIL = 0x01, OP_TRUE = 0x02, OP_FALSE = 0x03;
  const OP_NUM = 0x04, OP_STR = 0x05, OP_FUNC = 0x06, OP_CLOSURE = 0x07;
  const OP_BUILTIN = 0x08, OP_POP = 0x09, OP_DUP = 0x0A, OP_SWAP = 0x0B;
  const OP_GETL = 0x10, OP_SETL = 0x11, OP_GETG = 0x12, OP_SETG = 0x13, OP_GETU = 0x14, OP_SETU = 0x15;
  const OP_NEWTBL = 0x18, OP_GETT = 0x19, OP_SETT = 0x1A, OP_TAPPEND = 0x1B, OP_TSETKEEP = 0x1C;
  const OP_ADD = 0x20, OP_SUB = 0x21, OP_MUL = 0x22, OP_DIV = 0x23, OP_IDIV = 0x24;
  const OP_MOD = 0x25, OP_POW = 0x26, OP_NEG = 0x27, OP_NOT = 0x28, OP_LEN = 0x29;
  const OP_CONCAT = 0x2A, OP_EQ = 0x2B, OP_NEQ = 0x2C, OP_LT = 0x2D, OP_LE = 0x2E, OP_GT = 0x2F, OP_GE = 0x30;
  const OP_BAND = 0x31, OP_BOR = 0x32, OP_BXOR = 0x33, OP_BNOT = 0x34, OP_SHL = 0x35, OP_SHR = 0x36;
  const OP_JMP = 0x40, OP_JMPF = 0x41, OP_JMPT = 0x42, OP_AND = 0x43, OP_OR = 0x44;
  const OP_CALL = 0x48, OP_RET = 0x49, OP_FORPREP = 0x4A, OP_FORLOOP = 0x4B;
  const OP_ALLPREP = 0x4C, OP_ALLLOOP = 0x4D, OP_PAIRS_PREP = 0x4E, OP_PAIRS_LOOP = 0x4F;

  const BUILTINS = {
    cls: 0, pset: 1, pget: 2, line: 3, rect: 4, rectfill: 5, circ: 6, circfill: 7,
    oval: 8, ovalfill: 9, spr: 10, sspr: 11, map: 12, mget: 13, mset: 14,
    fget: 15, fset: 16, sget: 17, sset: 18, print: 19, cursor: 20, color: 21,
    camera: 22, clip: 23, pal: 24, palt: 25, fillp: 26, flip: 27, btn: 28, btnp: 29,
    sfx: 30, music: 31, flr: 32, ceil: 33, abs: 34, sgn: 35, min: 36, max: 37,
    mid: 38, rnd: 39, srand: 40, sin: 41, cos: 42, atan2: 43, sqrt: 44,
    band: 45, bor: 46, bxor: 47, bnot: 48, shl: 49, shr: 50, lshr: 51,
    add: 52, del: 53, deli: 54, count: 55, foreach: 56, sub: 57, tostr: 58,
    tonum: 59, chr: 60, ord: 61, time: 62, t: 62, stat: 63, peek: 64, poke: 65,
    memcpy: 66, memset: 67, dget: 68, dset: 69, cartdata: 70, printh: 71,
    type: 72, assert: 73, menuitem: 74, extcmd: 75, reload: 76, cstore: 77,
  };

  // Authentic PICO-8 16-color RGB palette (for Web Studio spritesheet preview)
  const P8_PALETTE_RGB = [
    [0,0,0], [29,43,83], [126,37,83], [0,135,81],
    [171,82,54], [95,87,79], [194,195,199], [255,241,232],
    [255,0,77], [255,163,0], [255,236,39], [0,228,54],
    [41,173,255], [131,118,156], [255,119,168], [255,204,170],
  ];

  // ---- Zero-Dependency RFC 1951 Raw Inflater (for `.p8.png` IDAT chunks) ----
  const LEN_BASE = [3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258];
  const LEN_EXT  = [0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0];
  const DIST_BASE = [1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577];
  const DIST_EXT  = [0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13];
  const CL_ORD = [16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15];

  function buildHuff(lens) {
    const count = new Int32Array(16);
    for (let i = 0; i < lens.length; i++) if (lens[i]) count[lens[i]]++;
    const offs = new Int32Array(16);
    let total = 0;
    for (let i = 1; i <= 15; i++) { offs[i] = total; total += count[i]; }
    const syms = new Uint16Array(total);
    const cur = new Int32Array(offs);
    for (let i = 0; i < lens.length; i++) if (lens[i]) syms[cur[lens[i]]++] = i;
    return { count, syms };
  }

  function inflateRaw(src) {
    let bp = 0;
    const getBit = () => {
      const idx = bp >> 3;
      const b = idx < src.length ? (src[idx] >> (bp & 7)) & 1 : 0;
      bp++;
      return b;
    };
    const getBits = (n) => {
      let v = 0;
      for (let i = 0; i < n; i++) v |= getBit() << i;
      return v;
    };
    const decSym = (h) => {
      let code = 0, first = 0, idx = 0;
      for (let len = 1; len <= 15; len++) {
        code |= getBit();
        const cnt = h.count[len];
        if (code - cnt < first) return h.syms[idx + (code - first)];
        idx += cnt;
        first = (first + cnt) << 1;
        code <<= 1;
      }
      throw new Error('Invalid Huffman symbol in .p8.png');
    };
    const out = [];
    for (;;) {
      const bfinal = getBit();
      const btype = getBits(2);
      if (btype === 0) {
        bp = (bp + 7) & ~7;
        const p = bp >> 3;
        const len = src[p] | (src[p + 1] << 8);
        bp += 32;
        for (let i = 0; i < len; i++) out.push(src[(bp >> 3) + i]);
        bp += len * 8;
      } else if (btype === 1 || btype === 2) {
        let litH, distH;
        if (btype === 1) {
          const ll = new Uint8Array(288);
          ll.fill(8, 0, 144); ll.fill(9, 144, 256); ll.fill(7, 256, 280); ll.fill(8, 280, 288);
          const dl = new Uint8Array(32).fill(5);
          litH = buildHuff(ll); distH = buildHuff(dl);
        } else {
          const hlit = getBits(5) + 257;
          const hdist = getBits(5) + 1;
          const hclen = getBits(4) + 4;
          const clens = new Uint8Array(19);
          for (let i = 0; i < hclen; i++) clens[CL_ORD[i]] = getBits(3);
          const clH = buildHuff(clens);
          const all = new Uint8Array(hlit + hdist);
          let k = 0;
          while (k < hlit + hdist) {
            const sym = decSym(clH);
            if (sym < 16) all[k++] = sym;
            else if (sym === 16) { const r = getBits(2) + 3, prev = all[k - 1]; for (let j = 0; j < r; j++) all[k++] = prev; }
            else if (sym === 17) { const r = getBits(3) + 3; for (let j = 0; j < r; j++) all[k++] = 0; }
            else { const r = getBits(7) + 11; for (let j = 0; j < r; j++) all[k++] = 0; }
          }
          litH = buildHuff(all.subarray(0, hlit));
          distH = buildHuff(all.subarray(hlit));
        }
        for (;;) {
          const sym = decSym(litH);
          if (sym < 256) out.push(sym);
          else if (sym === 256) break;
          else {
            const li = sym - 257;
            const len = LEN_BASE[li] + getBits(LEN_EXT[li]);
            const di = decSym(distH);
            const dist = DIST_BASE[di] + getBits(DIST_EXT[di]);
            for (let i = 0; i < len; i++) out.push(out[out.length - dist]);
          }
        }
      } else {
        throw new Error('Invalid DEFLATE block in .p8.png');
      }
      if (bfinal) break;
    }
    return new Uint8Array(out);
  }

  function paeth(a, b, c) {
    const p = a + b - c;
    const pa = Math.abs(p - a), pb = Math.abs(p - b), pc = Math.abs(p - c);
    return (pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c);
  }

  function decodePngRgba(png) {
    if (png.length < 33 || png[0] !== 0x89 || png[1] !== 0x50 || png[2] !== 0x4E || png[3] !== 0x47) {
      throw new Error('Not a valid PNG file');
    }
    const dv = new DataView(png.buffer, png.byteOffset, png.byteLength);
    let pos = 8, width = 0, height = 0, bppBit = 0, ct = 0;
    const idatParts = [];
    while (pos + 12 <= png.length) {
      const len = dv.getUint32(pos, false);
      const t = String.fromCharCode(png[pos+4], png[pos+5], png[pos+6], png[pos+7]);
      const ds = pos + 8, de = ds + len;
      if (de + 4 > png.length) break;
      if (t === 'IHDR') {
        width = dv.getUint32(ds, false);
        height = dv.getUint32(ds + 4, false);
        bppBit = png[ds + 8];
        ct = png[ds + 9];
      } else if (t === 'IDAT') {
        idatParts.push(png.subarray(ds, de));
      } else if (t === 'IEND') break;
      pos = de + 4;
    }
    if (!width || !height || bppBit !== 8 || (ct !== 6 && ct !== 2)) {
      throw new Error(`Unsupported .p8.png format (${width}x${height} bpp=${bppBit} ct=${ct})`);
    }
    let totalIdat = 0;
    for (const p of idatParts) totalIdat += p.length;
    const idat = new Uint8Array(totalIdat);
    let off = 0;
    for (const p of idatParts) { idat.set(p, off); off += p.length; }
    const zstart = (idat[1] & 0x20) ? 6 : 2;
    const raw = inflateRaw(idat.subarray(zstart, idat.length - 4));
    const bpp = ct === 6 ? 4 : 3;
    const stride = width * bpp;
    const rgba = new Uint8Array(width * height * 4);
    const prev = new Uint8Array(stride);
    const cur = new Uint8Array(stride);
    for (let y = 0; y < height; y++) {
      const ro = y * (stride + 1);
      const filt = raw[ro];
      for (let i = 0; i < stride; i++) {
        const s = raw[ro + 1 + i];
        const a = i >= bpp ? cur[i - bpp] : 0;
        const b = prev[i];
        const c = i >= bpp ? prev[i - bpp] : 0;
        if (filt === 0) cur[i] = s;
        else if (filt === 1) cur[i] = (s + a) & 0xFF;
        else if (filt === 2) cur[i] = (s + b) & 0xFF;
        else if (filt === 3) cur[i] = (s + ((a + b) >> 1)) & 0xFF;
        else if (filt === 4) cur[i] = (s + paeth(a, b, c)) & 0xFF;
        else throw new Error(`Invalid PNG filter ${filt}`);
      }
      for (let x = 0; x < width; x++) {
        const di = (y * width + x) * 4;
        if (bpp === 4) {
          rgba[di] = cur[x*4]; rgba[di+1] = cur[x*4+1]; rgba[di+2] = cur[x*4+2]; rgba[di+3] = cur[x*4+3];
        } else {
          rgba[di] = cur[x*3]; rgba[di+1] = cur[x*3+1]; rgba[di+2] = cur[x*3+2]; rgba[di+3] = 255;
        }
      }
      prev.set(cur);
    }
    return { width, height, rgba };
  }

  function decompressLegacy(buf) {
    const outLen = (buf[4] << 8) | buf[5];
    const LUT = '\n 0123456789abcdefghijklmnopqrstuvwxyz!#%(){}[]<>+=/*:;.,~_';
    const out = [];
    let i = 8;
    while (out.length < outLen && i < buf.length) {
      const b = buf[i++];
      if (b === 0) { if (i >= buf.length) break; out.push(buf[i++]); }
      else if (b <= 0x3B) out.push(LUT.charCodeAt(b - 1));
      else {
        if (i >= buf.length) break;
        const b2 = buf[i++];
        const off = (b - 0x3C) * 16 + (b2 & 0x0F);
        const len = (b2 >> 4) + 2;
        for (let k = 0; k < len && out.length < outLen; k++) out.push(out[out.length - off]);
      }
    }
    return out.map(c => String.fromCharCode(c)).join('');
  }

  function decompressPxa(buf) {
    const outLen = (buf[4] << 8) | buf[5];
    const mtf = new Uint8Array(256);
    for (let i = 0; i < 256; i++) mtf[i] = i;
    let bp = 8 * 8;
    const getBit = () => { const idx = bp >> 3; const b = idx < buf.length ? (buf[idx] >> (bp & 7)) & 1 : 0; bp++; return b; };
    const getBits = (n) => { let v = 0; for (let k = 0; k < n; k++) v |= getBit() << k; return v; };
    const out = [];
    while (out.length < outLen && (bp >> 3) < buf.length) {
      if (getBit() === 1) {
        let u = 0; while (getBit() === 1 && u < 8) u++;
        const bits = 4 + u;
        const idx = getBits(bits) + ((1 << bits) - 16);
        if (idx >= 256) break;
        const ch = mtf[idx];
        for (let j = idx; j >= 1; j--) mtf[j] = mtf[j - 1];
        mtf[0] = ch;
        out.push(ch);
      } else {
        const ob = getBit() === 1 ? (getBit() === 1 ? 5 : 10) : 15;
        const off = getBits(ob) + 1;
        if (ob === 10 && off === 1) {
          for (;;) { const b = getBits(8); if (b === 0) break; out.push(b); if (out.length >= outLen) break; }
        } else {
          let len = 3;
          for (;;) { const p = getBits(3); len += p; if (p !== 7) break; }
          for (let k = 0; k < len && out.length < outLen; k++) out.push(out[out.length - off]);
        }
      }
    }
    return out.map(c => String.fromCharCode(c)).join('');
  }

  function hexNib(c) {
    if (c >= 48 && c <= 57) return c - 48;
    if (c >= 97 && c <= 102) return c - 87;
    if (c >= 65 && c <= 70) return c - 55;
    return 0;
  }

  function inferTitle(hint, luaSrc) {
    let t = (hint || 'CART').split(/[\\/]/).pop().replace(/\.png$/i, '').replace(/\.p8$/i, '').toUpperCase();
    if (!t || t === 'CART') {
      const first = (luaSrc.split('\n')[0] || '').replace(/^-+/, '').replace(/[^A-Za-z0-9 _-]/g, '').trim().toUpperCase();
      if (first) t = first;
    }
    return t.slice(0, 15);
  }

  function parseP8Cart(rawBytes, filenameHint) {
    const raw = rawBytes instanceof Uint8Array ? rawBytes : new Uint8Array(rawBytes);
    if (raw.length >= 8 && raw[0] === 0x89 && raw[1] === 0x50 && raw[2] === 0x4E && raw[3] === 0x47) {
      const { width, height, rgba } = decodePngRgba(raw);
      if (width * height < 32800) throw new Error(`.p8.png too small (${width}x${height}; expected 160x205)`);
      const rom = new Uint8Array(32800);
      for (let i = 0; i < 32800; i++) {
        rom[i] = ((rgba[i*4+3] & 3) << 6) | ((rgba[i*4] & 3) << 4) | ((rgba[i*4+1] & 3) << 2) | (rgba[i*4+2] & 3);
      }
      const gfx = rom.slice(0x0000, 0x2000);
      const map = new Uint8Array(8192);
      map.set(rom.subarray(0x2000, 0x3000), 0);
      map.set(rom.subarray(0x1000, 0x2000), 4096);
      const gff = rom.slice(0x3000, 0x3100);
      const cs = rom.subarray(0x4300, 0x8000);
      let luaSrc;
      if (cs[0] === 0x3A && cs[1] === 0x63 && cs[2] === 0x3A && cs[3] === 0x00) {
        luaSrc = decompressLegacy(cs);
      } else if (cs[0] === 0x00 && cs[1] === 0x70 && cs[2] === 0x78 && cs[3] === 0x61) {
        luaSrc = decompressPxa(cs);
      } else {
        let end = cs.indexOf(0);
        if (end < 0) end = cs.length;
        luaSrc = Array.from(cs.subarray(0, end), b => String.fromCharCode(b)).join('');
      }
      return { title: inferTitle(filenameHint, luaSrc), gfx, map, gff, luaSrc, cover: { width, height, rgba } };
    }
    // Plain-text .p8
    const text = new TextDecoder('latin1').decode(raw);
    const gfx = new Uint8Array(8192), map = new Uint8Array(8192), gff = new Uint8Array(256);
    let sec = '', luaLines = [], gfxRow = 0, mapRow = 0, gffPos = 0;
    for (const line of text.split(/\r?\n/)) {
      const tr = line.trim();
      if (tr.startsWith('__') && tr.endsWith('__')) { sec = tr; continue; }
      if (sec === '__lua__') luaLines.push(line);
      else if (sec === '__gfx__' && gfxRow < 128 && tr.length >= 128) {
        for (let x = 0; x < 64; x++) gfx[gfxRow*64+x] = (hexNib(tr.charCodeAt(x*2+1)) << 4) | hexNib(tr.charCodeAt(x*2));
        gfxRow++;
      } else if (sec === '__map__' && mapRow < 32 && tr.length >= 256) {
        for (let x = 0; x < 128; x++) map[mapRow*128+x] = (hexNib(tr.charCodeAt(x*2)) << 4) | hexNib(tr.charCodeAt(x*2+1));
        mapRow++;
      } else if (sec === '__gff__') {
        for (let i = 0; i + 1 < tr.length && gffPos < 256; i += 2) {
          gff[gffPos++] = (hexNib(tr.charCodeAt(i)) << 4) | hexNib(tr.charCodeAt(i+1));
        }
      }
    }
    map.set(gfx.subarray(0x1000, 0x2000), 4096);
    const luaSrc = luaLines.join('\n') + '\n';
    return { title: inferTitle(filenameHint, luaSrc), gfx, map, gff, luaSrc };
  }

  // ---- Exact 1-to-1 PICO-8 Lua Lexer & Compiler (identical to pico8.rs) ----
  const KW = new Set(['and','break','do','else','elseif','end','false','for','function','if','in','local','nil','not','or','repeat','return','then','true','until','while']);

  function floatToFix16(f) {
    // Match Rust `(f * 65536.0).round() as i64 as i32` (ties away from zero)
    const x = f * 65536.0;
    const r = x >= 0 ? Math.floor(x + 0.5) : -Math.floor(-x + 0.5);
    return (r | 0);
  }

  function lexP8Lua(src) {
    const out = [];
    const n = src.length;
    let i = 0, line = 1;
    const isDig = c => c >= 48 && c <= 57;
    const isHex = c => isDig(c) || (c >= 65 && c <= 70) || (c >= 97 && c <= 102);
    const isAlpha = c => (c >= 65 && c <= 90) || (c >= 97 && c <= 122) || c === 95;
    while (i < n) {
      const c = src.charCodeAt(i);
      if (c === 32 || c === 9 || c === 13) { i++; continue; }
      if (c === 10) { line++; i++; continue; }
      if ((c === 45 && src.charCodeAt(i+1) === 45) || (c === 47 && src.charCodeAt(i+1) === 47)) {
        if (c === 45 && src.charCodeAt(i+2) === 91 && src.charCodeAt(i+3) === 91) {
          i += 4;
          while (i + 1 < n && !(src.charCodeAt(i) === 93 && src.charCodeAt(i+1) === 93)) {
            if (src.charCodeAt(i) === 10) line++;
            i++;
          }
          i = Math.min(i + 2, n);
        } else {
          while (i < n && src.charCodeAt(i) !== 10) i++;
        }
        continue;
      }
      if (c === 34 || c === 39) {
        const q = c; i++; let s = '';
        while (i < n && src.charCodeAt(i) !== q) {
          if (src.charCodeAt(i) === 92 && i + 1 < n) {
            i++;
            const e = src.charCodeAt(i++);
            if (e === 110) s += '\n'; else if (e === 116) s += '\t'; else if (e === 114) s += '\r';
            else s += String.fromCharCode(e);
          } else {
            if (src.charCodeAt(i) === 10) line++;
            s += src[i++];
          }
        }
        if (i < n) i++;
        out.push({ k: 'str', v: s, line });
        continue;
      }
      if (isDig(c) || (c === 46 && i + 1 < n && isDig(src.charCodeAt(i+1)))) {
        const st = i;
        if (c === 48 && (src.charCodeAt(i+1) === 120 || src.charCodeAt(i+1) === 88)) {
          i += 2; let ip = 0;
          while (i < n && isHex(src.charCodeAt(i))) { ip = ((ip << 4) | hexNib(src.charCodeAt(i))) >>> 0; i++; }
          let fp = 0;
          if (i < n && src.charCodeAt(i) === 46) {
            i++; let sh = 12;
            while (i < n && isHex(src.charCodeAt(i))) { if (sh >= 0) fp |= (hexNib(src.charCodeAt(i)) << sh) >>> 0; sh -= 4; i++; }
          }
          out.push({ k: 'num', v: (((ip << 16) | fp) | 0), line });
        } else if (c === 48 && (src.charCodeAt(i+1) === 98 || src.charCodeAt(i+1) === 66)) {
          i += 2; let ip = 0;
          while (i < n && (src.charCodeAt(i) === 48 || src.charCodeAt(i) === 49)) { ip = ((ip << 1) | (src.charCodeAt(i) - 48)) >>> 0; i++; }
          out.push({ k: 'num', v: (ip << 16) | 0, line });
        } else {
          let sawDot = false;
          while (i < n && (isDig(src.charCodeAt(i)) || (src.charCodeAt(i) === 46 && !sawDot && src.charCodeAt(i+1) !== 46))) {
            if (src.charCodeAt(i) === 46) sawDot = true;
            i++;
          }
          const f = parseFloat(src.slice(st, i)) || 0;
          out.push({ k: 'num', v: floatToFix16(f), line });
        }
        continue;
      }
      if (isAlpha(c)) {
        const st = i;
        while (i < n && (isAlpha(src.charCodeAt(i)) || isDig(src.charCodeAt(i)))) i++;
        const s = src.slice(st, i);
        out.push(KW.has(s) ? { k: s, line } : { k: 'id', v: s, line });
        continue;
      }
      const s3 = src.slice(i, i + 3);
      if (s3 === '..=') { out.push({ k: '..=', line }); i += 3; continue; }
      const s2 = src.slice(i, i + 2);
      if (s2 === '==' || s2 === '<=' || s2 === '>=' || s2 === '<<' || s2 === '>>' || s2 === '+=' || s2 === '-=' || s2 === '*=' || s2 === '/=' || s2 === '%=' || s2 === '..') {
        out.push({ k: s2, line }); i += 2; continue;
      }
      if (s2 === '~=' || s2 === '!=') { out.push({ k: '!=', line }); i += 2; continue; }
      const ch = src[i++];
      if ('+-*\\%^#~&|<>={}()[];:,.?'.includes(ch) || ch === '/') out.push({ k: ch, line });
    }
    out.push({ k: 'eof', line });
    return out;
  }

  function newFuncCtx(nParams) {
    return { code: [], nParams, maxLocals: nParams, locals: [], upvals: [], scopeDepth: 0, loopBreaks: [] };
  }

  function compileP8Cart(cart, controls = null) {
    if (controls != null && (!Array.isArray(controls) || controls.length !== 7 ||
        controls.some((v, i) => !Number.isInteger(v) || v < (i === 6 ? 1 : 0) || v > (i === 6 ? 12 : 6)))) {
      throw new Error('Invalid cartridge controls. Choose six bindings and a 1–12 frame dial hold.');
    }
    const toks = lexP8Lua(cart.luaSrc);
    const usesAudio = toks.some(t => t.k === 'id' && (t.v === 'sfx' || t.v === 'music'));
    let pos = 0;
    const constNums = [], numMap = new Map();
    const constStrs = [], strMap = new Map();
    const globals = new Map();
    let nextGlobal = 0;
    const funcs = [newFuncCtx(0)];
    const fstack = [0];
    let initFn = 0xFFFF, updateFn = 0xFFFF, drawFn = 0xFFFF, is60 = false;

    const internNum = (v) => {
      v = v | 0;
      if (numMap.has(v)) return numMap.get(v);
      const id = constNums.length; constNums.push(v); numMap.set(v, id); return id;
    };
    const internStr = (s) => {
      if (strMap.has(s)) return strMap.get(s);
      const id = constStrs.length; constStrs.push(s); strMap.set(s, id); return id;
    };
    const internGlobal = (nm) => {
      if (globals.has(nm)) return globals.get(nm);
      if (nextGlobal >= 192) throw new Error('Cart exceeds 192 globals limit');
      const id = nextGlobal++; globals.set(nm, id); return id;
    };
    internNum(65536);

    const cur = () => toks[pos];
    const peek = (k) => toks[Math.min(pos + k, toks.length - 1)];
    const adv = () => { const t = toks[pos]; if (pos + 1 < toks.length) pos++; return t; };
    const expect = (k) => { if (cur().k === k) adv(); else throw new Error(`P8 syntax line ${cur().line}: expected '${k}', got '${cur().k}'`); };
    const f = () => funcs[fstack[fstack.length - 1]];
    const emit = (b) => f().code.push(b & 0xFF);
    const emitU16 = (v) => { f().code.push(v & 0xFF, (v >> 8) & 0xFF); };
    const emitJmp = (op) => { emit(op); const at = f().code.length; emitU16(0); return at; };
    const patchJmp = (at) => {
      const rel = (f().code.length - (at + 2)) & 0xFFFF;
      f().code[at] = rel & 0xFF; f().code[at + 1] = (rel >> 8) & 0xFF;
    };
    const emitJmpTo = (op, target) => {
      emit(op);
      const rel = (target - (f().code.length + 2)) & 0xFFFF;
      emitU16(rel);
    };
    const addLocal = (nm) => {
      const fc = f();
      const slot = fc.locals.length;
      fc.locals.push([nm, fc.scopeDepth]);
      if (fc.locals.length > fc.maxLocals) fc.maxLocals = fc.locals.length;
      return slot;
    };
    const resolveLocalIn = (fidx, nm) => {
      const locs = funcs[fidx].locals;
      for (let i = locs.length - 1; i >= 0; i--) if (locs[i][0] === nm) return i;
      return -1;
    };
    const addUpval = (fidx, isLoc, idx) => {
      const ups = funcs[fidx].upvals;
      for (let i = 0; i < ups.length; i++) if (ups[i].isLoc === isLoc && ups[i].idx === idx) return i;
      const id = ups.length; ups.push({ isLoc, idx }); return id;
    };
    const resolveUpval = (sp, nm) => {
      if (sp === 0) return -1;
      const pf = fstack[sp - 1];
      const loc = resolveLocalIn(pf, nm);
      if (loc >= 0) return addUpval(fstack[sp], true, loc);
      const up = resolveUpval(sp - 1, nm);
      if (up >= 0) return addUpval(fstack[sp], false, up);
      return -1;
    };

    const isBlockEnd = () => { const k = cur().k; return k === 'eof' || k === 'end' || k === 'else' || k === 'elseif' || k === 'until'; };

    function compileBlock() {
      const base = f().locals.length;
      f().scopeDepth++;
      while (!isBlockEnd()) {
        if (cur().k === ';') { adv(); continue; }
        compileStmt();
        if (cur().k === ';') adv();
      }
      f().scopeDepth--;
      f().locals.length = base;
    }

    function compileStmt() {
      const k = cur().k;
      if (k === 'local') return compileLocal();
      if (k === 'function') return compileFuncStmt(false);
      if (k === 'if') return compileIf();
      if (k === 'while') return compileWhile();
      if (k === 'repeat') return compileRepeat();
      if (k === 'for') return compileFor();
      if (k === 'do') { adv(); compileBlock(); expect('end'); return; }
      if (k === 'return') return compileReturn();
      if (k === 'break') {
        adv();
        const at = emitJmp(OP_JMP);
        if (f().loopBreaks.length) f().loopBreaks[f().loopBreaks.length - 1].push(at);
        return;
      }
      if (k === '?') {
        adv(); emit(OP_BUILTIN); emit(BUILTINS.print);
        let argc = 0; const ln = cur().line;
        compileExpr(); argc++;
        while (cur().k === ',' && cur().line === ln) { adv(); compileExpr(); argc++; }
        emit(OP_CALL); emit(argc); emit(0);
        return;
      }
      compileExprOrAssign();
    }

    function compileLocal() {
      adv();
      if (cur().k === 'function') return compileFuncStmt(true);
      const names = [];
      for (;;) {
        const t = adv();
        if (t.k !== 'id') throw new Error(`Expected local name at line ${t.line}`);
        names.push(t.v);
        if (cur().k === ',') adv(); else break;
      }
      let nv = 0;
      if (cur().k === '=') {
        adv();
        for (;;) { compileExpr(); nv++; if (cur().k === ',') adv(); else break; }
      }
      while (nv < names.length) { emit(OP_NIL); nv++; }
      while (nv > names.length) { emit(OP_POP); nv--; }
      const slots = names.map(nm => addLocal(nm));
      for (let i = slots.length - 1; i >= 0; i--) { emit(OP_SETL); emit(slots[i]); }
    }

    function compileFuncBody(withSelf) {
      expect('(');
      const params = withSelf ? ['self'] : [];
      if (cur().k !== ')') {
        for (;;) {
          const t = adv(); if (t.k === 'id') params.push(t.v); else break;
          if (cur().k === ',') adv(); else break;
        }
      }
      expect(')');
      const fid = funcs.length;
      const fc = newFuncCtx(params.length);
      for (const p of params) { fc.locals.push([p, 0]); if (fc.locals.length > fc.maxLocals) fc.maxLocals = fc.locals.length; }
      funcs.push(fc); fstack.push(fid);
      compileBlock();
      expect('end');
      emit(OP_RET); emit(0);
      fstack.pop();
      const ups = funcs[fid].upvals;
      if (!ups.length) { emit(OP_FUNC); emitU16(fid); }
      else {
        emit(OP_CLOSURE); emitU16(fid); emit(ups.length);
        for (const u of ups) { emit(u.isLoc ? 1 : 0); emit(u.idx); }
      }
      return fid;
    }

    function emitLoadVar(nm) {
      const sp = fstack.length - 1;
      const loc = resolveLocalIn(fstack[sp], nm);
      if (loc >= 0) { emit(OP_GETL); emit(loc); return; }
      const up = resolveUpval(sp, nm);
      if (up >= 0) { emit(OP_GETU); emit(up); return; }
      if (Object.prototype.hasOwnProperty.call(BUILTINS, nm)) { emit(OP_BUILTIN); emit(BUILTINS[nm]); return; }
      emit(OP_GETG); emit(internGlobal(nm));
    }

    function compileFuncStmt(isLocal) {
      adv();
      const ft = adv();
      if (ft.k !== 'id') throw new Error(`Expected function name at line ${ft.line}`);
      const first = ft.v;
      if (isLocal) {
        const slot = addLocal(first);
        compileFuncBody(false);
        emit(OP_SETL); emit(slot);
        return;
      }
      let isMethod = false;
      const fields = [];
      while (cur().k === '.' || cur().k === ':') {
        if (cur().k === ':') isMethod = true;
        adv();
        const t = adv();
        if (t.k !== 'id') throw new Error(`Expected field name at line ${t.line}`);
        fields.push(t.v);
        if (isMethod) break;
      }
      if (!fields.length) {
        const fid = compileFuncBody(false);
        if (fstack.length === 1) {
          if (first === '_init') initFn = fid;
          else if (first === '_update') { updateFn = fid; is60 = false; }
          else if (first === '_update60') { updateFn = fid; is60 = true; }
          else if (first === '_draw') drawFn = fid;
        }
        const sp = fstack.length - 1;
        const loc = resolveLocalIn(fstack[sp], first);
        if (loc >= 0) { emit(OP_SETL); emit(loc); }
        else {
          const up = resolveUpval(sp, first);
          if (up >= 0) { emit(OP_SETU); emit(up); }
          else { emit(OP_SETG); emit(internGlobal(first)); }
        }
      } else {
        emitLoadVar(first);
        for (let i = 0; i < fields.length - 1; i++) {
          emit(OP_STR); emitU16(internStr(fields[i])); emit(OP_GETT);
        }
        emit(OP_STR); emitU16(internStr(fields[fields.length - 1]));
        compileFuncBody(isMethod);
        emit(OP_SETT);
      }
    }

    function compileIf() {
      const ifLine = cur().line;
      adv();
      const startsParen = cur().k === '(';
      compileExpr();
      if (startsParen && cur().k !== 'then' && cur().line === ifLine) {
        const jSkip = emitJmp(OP_JMPF);
        compileStmt();
        if (cur().k === 'else' && cur().line === ifLine) {
          const jEnd = emitJmp(OP_JMP);
          patchJmp(jSkip); adv(); compileStmt(); patchJmp(jEnd);
        } else patchJmp(jSkip);
        return;
      }
      expect('then');
      const endJmps = [];
      let jFalse = emitJmp(OP_JMPF);
      compileBlock();
      while (cur().k === 'elseif') {
        endJmps.push(emitJmp(OP_JMP)); patchJmp(jFalse);
        adv(); compileExpr(); expect('then');
        jFalse = emitJmp(OP_JMPF);
        compileBlock();
      }
      if (cur().k === 'else') {
        endJmps.push(emitJmp(OP_JMP)); patchJmp(jFalse);
        adv(); compileBlock();
      } else patchJmp(jFalse);
      expect('end');
      for (const j of endJmps) patchJmp(j);
    }

    function compileWhile() {
      adv();
      const start = f().code.length;
      compileExpr(); expect('do');
      const jEnd = emitJmp(OP_JMPF);
      f().loopBreaks.push([]);
      compileBlock(); expect('end');
      emitJmpTo(OP_JMP, start);
      patchJmp(jEnd);
      for (const b of f().loopBreaks.pop()) patchJmp(b);
    }

    function compileRepeat() {
      adv();
      const start = f().code.length;
      f().loopBreaks.push([]);
      const base = f().locals.length; f().scopeDepth++;
      while (cur().k !== 'until' && cur().k !== 'eof') {
        if (cur().k === ';') { adv(); continue; }
        compileStmt();
      }
      expect('until'); compileExpr();
      emitJmpTo(OP_JMPF, start);
      f().scopeDepth--; f().locals.length = base;
      for (const b of f().loopBreaks.pop()) patchJmp(b);
    }

    function compileFor() {
      adv();
      const vt = adv();
      if (vt.k !== 'id') throw new Error(`Expected loop var at line ${vt.line}`);
      const base = f().locals.length; f().scopeDepth++;
      if (cur().k === '=') {
        adv(); compileExpr(); expect(','); compileExpr();
        if (cur().k === ',') { adv(); compileExpr(); }
        else { emit(OP_NUM); emitU16(internNum(65536)); }
        expect('do');
        const slot = addLocal(vt.v); addLocal('(for_lim)'); addLocal('(for_stp)');
        emit(OP_FORPREP); emit(slot); const jEnd = f().code.length; emitU16(0);
        const body = f().code.length;
        f().loopBreaks.push([]);
        compileBlock(); expect('end');
        emit(OP_FORLOOP); emit(slot);
        emitU16((body - (f().code.length + 2)) & 0xFFFF);
        patchJmp(jEnd);
        for (const b of f().loopBreaks.pop()) patchJmp(b);
      } else {
        let var2 = null;
        if (cur().k === ',') { adv(); const t2 = adv(); if (t2.k === 'id') var2 = t2.v; }
        expect('in');
        const itNm = cur().k === 'id' ? cur().v : '';
        if (itNm === 'all' && peek(1).k === '(') {
          adv(); expect('('); compileExpr(); expect(')'); expect('do');
          const ts = addLocal('(all_t)'); addLocal('(all_i)'); addLocal(vt.v);
          emit(OP_ALLPREP); emit(ts); const jEnd = f().code.length; emitU16(0);
          const body = f().code.length;
          f().loopBreaks.push([]);
          compileBlock(); expect('end');
          emit(OP_ALLLOOP); emit(ts);
          emitU16((body - (f().code.length + 2)) & 0xFFFF);
          patchJmp(jEnd);
          for (const b of f().loopBreaks.pop()) patchJmp(b);
        } else if ((itNm === 'pairs' || itNm === 'ipairs') && peek(1).k === '(') {
          adv(); expect('('); compileExpr(); expect(')'); expect('do');
          const ts = addLocal('(p_t)'); addLocal('(p_cur)'); addLocal(vt.v); addLocal(var2 || '(p_v)');
          emit(OP_PAIRS_PREP); emit(ts); const jEnd = f().code.length; emitU16(0);
          const body = f().code.length;
          f().loopBreaks.push([]);
          compileBlock(); expect('end');
          emit(OP_PAIRS_LOOP); emit(ts);
          emitU16((body - (f().code.length + 2)) & 0xFFFF);
          patchJmp(jEnd);
          for (const b of f().loopBreaks.pop()) patchJmp(b);
        } else {
          throw new Error(`Unsupported iterator '${itNm}' at line ${cur().line}`);
        }
      }
      f().scopeDepth--; f().locals.length = base;
    }

    function compileReturn() {
      const ln = cur().line; adv();
      if (isBlockEnd() || cur().k === ';' || cur().line !== ln) { emit(OP_RET); emit(0); }
      else {
        compileExpr();
        while (cur().k === ',') { adv(); compileExpr(); emit(OP_POP); }
        emit(OP_RET); emit(1);
      }
    }

    function materialize(lv) {
      if (!lv) return;
      if (lv.t === 'l') { emit(OP_GETL); emit(lv.i); }
      else if (lv.t === 'u') { emit(OP_GETU); emit(lv.i); }
      else if (lv.t === 'g') { emit(OP_GETG); emit(lv.i); }
      else if (lv.t === 'idx') emit(OP_GETT);
    }
    function storeLv(lv) {
      if (lv.t === 'l') { emit(OP_SETL); emit(lv.i); }
      else if (lv.t === 'u') { emit(OP_SETU); emit(lv.i); }
      else if (lv.t === 'g') { emit(OP_SETG); emit(lv.i); }
      else if (lv.t === 'idx') emit(OP_SETT);
    }

    function compileLvalue() {
      const bt = adv();
      let lv = null;
      if (bt.k === 'id') {
        const sp = fstack.length - 1;
        const loc = resolveLocalIn(fstack[sp], bt.v);
        if (loc >= 0) lv = { t: 'l', i: loc };
        else {
          const up = resolveUpval(sp, bt.v);
          if (up >= 0) lv = { t: 'u', i: up };
          else if (Object.prototype.hasOwnProperty.call(BUILTINS, bt.v)) { emit(OP_BUILTIN); emit(BUILTINS[bt.v]); }
          else lv = { t: 'g', i: internGlobal(bt.v) };
        }
      } else if (bt.k === '(') {
        compileExpr(); expect(')');
      } else {
        throw new Error(`Unexpected token '${bt.k}' at line ${bt.line}`);
      }
      for (;;) {
        const k = cur().k;
        if (k === '.') {
          materialize(lv); lv = null; adv();
          const ft = adv(); if (ft.k !== 'id') throw new Error(`Expected field at line ${ft.line}`);
          emit(OP_STR); emitU16(internStr(ft.v));
          lv = { t: 'idx' };
        } else if (k === '[') {
          materialize(lv); lv = null; adv();
          compileExpr(); expect(']');
          lv = { t: 'idx' };
        } else if (k === '(' || k === '{' || k === 'str') {
          materialize(lv); lv = null;
          const argc = compileCallArgs();
          const nk = cur().k;
          const isTail = !(nk === '.' || nk === '[' || nk === '(' || nk === ':');
          emit(OP_CALL); emit(argc); emit(isTail ? 0 : 1);
          if (isTail) return { lv: { t: 'g', i: 0 }, wasCall: true };
        } else if (k === ':') {
          materialize(lv); lv = null; adv();
          const mt = adv(); if (mt.k !== 'id') throw new Error(`Expected method at line ${mt.line}`);
          emit(OP_DUP); emit(OP_STR); emitU16(internStr(mt.v)); emit(OP_GETT); emit(OP_SWAP);
          const argc = compileCallArgs() + 1;
          const nk = cur().k;
          const isTail = !(nk === '.' || nk === '[' || nk === '(' || nk === ':');
          emit(OP_CALL); emit(argc); emit(isTail ? 0 : 1);
          if (isTail) return { lv: { t: 'g', i: 0 }, wasCall: true };
        } else break;
      }
      return { lv: lv || { t: 'g', i: 0 }, wasCall: false };
    }

    function compileExprOrAssign() {
      const first = compileLvalue();
      if (first.wasCall) return;
      const copMap = { '+=': OP_ADD, '-=': OP_SUB, '*=': OP_MUL, '/=': OP_DIV, '%=': OP_MOD, '..=': OP_CONCAT };
      if (Object.prototype.hasOwnProperty.call(copMap, cur().k)) {
        const op = copMap[cur().k]; adv();
        const lv = first.lv;
        if (lv.t === 'l') { emit(OP_GETL); emit(lv.i); compileExpr(); emit(op); emit(OP_SETL); emit(lv.i); }
        else if (lv.t === 'u') { emit(OP_GETU); emit(lv.i); compileExpr(); emit(op); emit(OP_SETU); emit(lv.i); }
        else if (lv.t === 'g') { emit(OP_GETG); emit(lv.i); compileExpr(); emit(op); emit(OP_SETG); emit(lv.i); }
        else {
          const ts = addLocal('(ca_t)'), ks = addLocal('(ca_k)');
          emit(OP_SETL); emit(ks); emit(OP_SETL); emit(ts);
          emit(OP_GETL); emit(ts); emit(OP_GETL); emit(ks);
          emit(OP_GETL); emit(ts); emit(OP_GETL); emit(ks); emit(OP_GETT);
          compileExpr(); emit(op); emit(OP_SETT);
          f().locals.length -= 2;
        }
        return;
      }
      const lvs = [first.lv];
      while (cur().k === ',') { adv(); lvs.push(compileLvalue().lv); }
      expect('=');
      if (lvs.length === 1) {
        compileExpr();
        while (cur().k === ',') { adv(); compileExpr(); emit(OP_POP); }
        storeLv(lvs[0]);
      } else {
        let nr = 0;
        for (;;) { compileExpr(); nr++; if (cur().k === ',') adv(); else break; }
        while (nr < lvs.length) { emit(OP_NIL); nr++; }
        while (nr > lvs.length) { emit(OP_POP); nr--; }
        const hasIdx = lvs.some(l => l.t === 'idx');
        if (!hasIdx) {
          for (let i = lvs.length - 1; i >= 0; i--) storeLv(lvs[i]);
        } else {
          const base = f().locals.length;
          const temps = lvs.map(() => addLocal('(ma)'));
          for (let i = temps.length - 1; i >= 0; i--) { emit(OP_SETL); emit(temps[i]); }
          for (let i = lvs.length - 1; i >= 0; i--) { emit(OP_GETL); emit(temps[i]); storeLv(lvs[i]); }
          f().locals.length = base;
        }
      }
    }

    function compileExpr() { compileOr(); }
    function compileOr() {
      compileAnd(); const ps = [];
      while (cur().k === 'or') { adv(); ps.push(emitJmp(OP_OR)); compileAnd(); }
      for (const p of ps) patchJmp(p);
    }
    function compileAnd() {
      compileCmp(); const ps = [];
      while (cur().k === 'and') { adv(); ps.push(emitJmp(OP_AND)); compileCmp(); }
      for (const p of ps) patchJmp(p);
    }
    function compileCmp() {
      compileBitOr();
      const map = { '==': OP_EQ, '!=': OP_NEQ, '<': OP_LT, '<=': OP_LE, '>': OP_GT, '>=': OP_GE };
      while (Object.prototype.hasOwnProperty.call(map, cur().k)) {
        const op = map[cur().k]; adv(); compileBitOr(); emit(op);
      }
    }
    function compileBitOr() { compileBitXor(); while (cur().k === '|') { adv(); compileBitXor(); emit(OP_BOR); } }
    function compileBitXor() { compileBitAnd(); while (cur().k === '~') { adv(); compileBitAnd(); emit(OP_BXOR); } }
    function compileBitAnd() { compileShift(); while (cur().k === '&') { adv(); compileShift(); emit(OP_BAND); } }
    function compileShift() {
      compileConcat();
      while (cur().k === '<<' || cur().k === '>>') { const op = cur().k === '<<' ? OP_SHL : OP_SHR; adv(); compileConcat(); emit(op); }
    }
    function compileConcat() { compileAdd(); if (cur().k === '..') { adv(); compileConcat(); emit(OP_CONCAT); } }
    function compileAdd() {
      compileMul();
      while (cur().k === '+' || cur().k === '-') { const op = cur().k === '+' ? OP_ADD : OP_SUB; adv(); compileMul(); emit(op); }
    }
    function compileMul() {
      compileUnary();
      const map = { '*': OP_MUL, '/': OP_DIV, '\\': OP_IDIV, '%': OP_MOD };
      while (Object.prototype.hasOwnProperty.call(map, cur().k)) { const op = map[cur().k]; adv(); compileUnary(); emit(op); }
    }
    function compileUnary() {
      if (cur().k === '-') { adv(); compileUnary(); emit(OP_NEG); }
      else if (cur().k === 'not') { adv(); compileUnary(); emit(OP_NOT); }
      else if (cur().k === '#') { adv(); compileUnary(); emit(OP_LEN); }
      else if (cur().k === '~') { adv(); compileUnary(); emit(OP_BNOT); }
      else compilePow();
    }
    function compilePow() { compilePostfix(); if (cur().k === '^') { adv(); compileUnary(); emit(OP_POW); } }
    function compilePostfix() {
      compilePrimary();
      for (;;) {
        const k = cur().k;
        if (k === '.') {
          adv(); const ft = adv(); if (ft.k !== 'id') throw new Error(`Expected field at line ${ft.line}`);
          emit(OP_STR); emitU16(internStr(ft.v)); emit(OP_GETT);
        } else if (k === '[') {
          adv(); compileExpr(); expect(']'); emit(OP_GETT);
        } else if (k === '(' || k === '{' || k === 'str') {
          const argc = compileCallArgs(); emit(OP_CALL); emit(argc); emit(1);
        } else if (k === ':') {
          adv(); const mt = adv(); if (mt.k !== 'id') throw new Error(`Expected method at line ${mt.line}`);
          emit(OP_DUP); emit(OP_STR); emitU16(internStr(mt.v)); emit(OP_GETT); emit(OP_SWAP);
          const argc = compileCallArgs() + 1; emit(OP_CALL); emit(argc); emit(1);
        } else break;
      }
    }
    function compileCallArgs() {
      if (cur().k === '(') {
        adv(); let argc = 0;
        if (cur().k !== ')') {
          for (;;) { compileExpr(); argc++; if (cur().k === ',') adv(); else break; }
        }
        expect(')'); return argc;
      }
      if (cur().k === '{') { compileTableCtor(); return 1; }
      if (cur().k === 'str') { const t = adv(); emit(OP_STR); emitU16(internStr(t.v)); return 1; }
      throw new Error(`Expected call args at line ${cur().line}`);
    }
    function compilePrimary() {
      const t = cur();
      if (t.k === 'nil') { adv(); emit(OP_NIL); }
      else if (t.k === 'true') { adv(); emit(OP_TRUE); }
      else if (t.k === 'false') { adv(); emit(OP_FALSE); }
      else if (t.k === 'num') { adv(); emit(OP_NUM); emitU16(internNum(t.v)); }
      else if (t.k === 'str') { adv(); emit(OP_STR); emitU16(internStr(t.v)); }
      else if (t.k === 'id') { adv(); emitLoadVar(t.v); }
      else if (t.k === '(') { adv(); compileExpr(); expect(')'); }
      else if (t.k === '{') compileTableCtor();
      else if (t.k === 'function') { adv(); compileFuncBody(false); }
      else throw new Error(`Unexpected token '${t.k}' at line ${t.line}`);
    }
    function compileTableCtor() {
      expect('{'); emit(OP_NEWTBL);
      while (cur().k !== '}' && cur().k !== 'eof') {
        if (cur().k === '[') {
          adv(); compileExpr(); expect(']'); expect('='); compileExpr(); emit(OP_TSETKEEP);
        } else if (cur().k === 'id' && peek(1).k === '=') {
          const nm = adv().v; adv(); emit(OP_STR); emitU16(internStr(nm)); compileExpr(); emit(OP_TSETKEEP);
        } else {
          compileExpr(); emit(OP_TAPPEND);
        }
        if (cur().k === ',' || cur().k === ';') adv(); else break;
      }
      expect('}');
    }

    compileBlock();
    emit(OP_RET); emit(0);

    // Serialize exact P8CT binary (byte-identical to pico8.rs)
    const parts = [];
    const pushArr = (a) => parts.push(a);
    const hdr = new Uint8Array(0x48);
    pushArr(hdr);
    let len = 0x48;
    const offGfx = len; pushArr(cart.gfx); len += cart.gfx.length;
    const offMap = len; pushArr(cart.map); len += cart.map.length;
    const offGff = len; pushArr(cart.gff); len += cart.gff.length;
    if (len & 3) { const pad = new Uint8Array(4 - (len & 3)); pushArr(pad); len += pad.length; }

    const offNums = len;
    const numBuf = new Uint8Array(constNums.length * 4);
    const ndv = new DataView(numBuf.buffer);
    for (let i = 0; i < constNums.length; i++) ndv.setInt32(i * 4, constNums[i], true);
    pushArr(numBuf); len += numBuf.length;

    const offStrOffs = len;
    const strOffBuf = new Uint8Array(constStrs.length * 4);
    const sdv = new DataView(strOffBuf.buffer);
    const strBytes = [];
    for (let i = 0; i < constStrs.length; i++) {
      sdv.setUint32(i * 4, strBytes.length, true);
      const s = constStrs[i];
      for (let j = 0; j < s.length; j++) strBytes.push(s.charCodeAt(j) & 0xFF);
      strBytes.push(0);
    }
    pushArr(strOffBuf); len += strOffBuf.length;
    const offStrs = len;
    const strBlob = new Uint8Array(strBytes);
    pushArr(strBlob); len += strBlob.length;
    if (len & 3) { const pad = new Uint8Array(4 - (len & 3)); pushArr(pad); len += pad.length; }

    const offFuncs = len;
    const funcBuf = new Uint8Array(funcs.length * 8);
    const fdv = new DataView(funcBuf.buffer);
    const codeBytes = [];
    for (let i = 0; i < funcs.length; i++) {
      const fc = funcs[i];
      fdv.setUint32(i * 8, codeBytes.length, true);
      funcBuf[i * 8 + 4] = fc.nParams;
      funcBuf[i * 8 + 5] = fc.maxLocals;
      funcBuf[i * 8 + 6] = fc.upvals.length;
      funcBuf[i * 8 + 7] = 0;
      for (let j = 0; j < fc.code.length; j++) codeBytes.push(fc.code[j]);
    }
    pushArr(funcBuf); len += funcBuf.length;
    const offCode = len;
    const codeBlob = new Uint8Array(codeBytes);
    pushArr(codeBlob); len += codeBlob.length;
    if (len & 3) { const pad = new Uint8Array(4 - (len & 3)); pushArr(pad); len += pad.length; }

    const hdv = new DataView(hdr.buffer);
    hdr[0] = 0x50; hdr[1] = 0x38; hdr[2] = 0x43; hdr[3] = 0x54; // "P8CT"
    for (let i = 0; i < Math.min(cart.title.length, 15); i++) hdr[4 + i] = cart.title.charCodeAt(i) & 0xFF;
    hdv.setUint16(0x14, constNums.length, true);
    hdv.setUint16(0x16, constStrs.length, true);
    hdv.setUint16(0x18, funcs.length, true);
    hdv.setUint16(0x1A, nextGlobal, true);
    hdv.setUint16(0x1C, initFn, true);
    hdv.setUint16(0x1E, updateFn, true);
    hdv.setUint16(0x20, drawFn, true);
    // Flag 2 adds an eight-byte trailer after the aligned bytecode.
    if (controls) { pushArr(Uint8Array.from([...controls, 0])); len += 8; }
    hdv.setUint16(0x22, (is60 ? 1 : 0) | (controls ? 2 : 0), true);
    hdv.setUint32(0x24, offGfx, true);
    hdv.setUint32(0x28, offMap, true);
    hdv.setUint32(0x2C, offGff, true);
    hdv.setUint32(0x30, offNums, true);
    hdv.setUint32(0x34, offStrOffs, true);
    hdv.setUint32(0x38, offStrs, true);
    hdv.setUint32(0x3C, offFuncs, true);
    hdv.setUint32(0x40, offCode, true);
    hdv.setUint32(0x44, codeBlob.length, true);

    const out = new Uint8Array(len);
    let o = 0;
    for (const p of parts) { out.set(p, o); o += p.length; }
    return {
      title: cart.title,
      usesAudio,
      bytes: out,
      gfx: cart.gfx,
      funcCount: funcs.length,
      codeLen: codeBlob.length,
      constNums: constNums.length,
      constStrs: constStrs.length,
    };
  }

  function planP8Bank(lengths) {
    if (lengths.length > P8_MAX_CARTS) throw new Error(`Max ${P8_MAX_CARTS} PICO-8 carts`);
    let total = 0x48;
    const offsets = lengths.map((length) => {
      total = (total + 3) & ~3;
      const offset = total;
      total += length;
      return offset;
    });
    return { bytes: lengths.length ? total : 0, offsets };
  }

  function buildP8Bank(compiledCarts) {
    const { bytes, offsets } = planP8Bank(compiledCarts.map(cart => cart.bytes.length));
    if (!bytes) return new Uint8Array(0);
    const out = new Uint8Array(bytes);
    const dv = new DataView(out.buffer);
    out[0] = 0x50; out[1] = 0x38; out[2] = 0x42; out[3] = 0x4B; // "P8BK"
    dv.setUint16(4, 1, true);
    dv.setUint16(6, compiledCarts.length, true);
    for (let i = 0; i < compiledCarts.length; i++) {
      dv.setUint32(8 + i * 4, offsets[i], true);
      out.set(compiledCarts[i].bytes, offsets[i]);
    }
    return out;
  }

  const api = { parseP8Cart, compileP8Cart, planP8Bank, buildP8Bank, P8_PALETTE_RGB, P8_MAX_CARTS };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  if (root) root.ParadiseP8 = api;
})(typeof window !== 'undefined' ? window : globalThis);
