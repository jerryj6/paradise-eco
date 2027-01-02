/**
 * Paradise Eco — Clean-Room Client-Side JS Patcher Engine
 *
 * 100% deterministic browser/Node mirror of `crates/paradise-core`:
 *   - Wave 1 / 2 / 3 dynamic ARMv7-M Thumb-2 signature resolver
 *   - Safe-Max-Save v3 PIC payload configurator & hook injector
 *   - Wave-3-safe lossless ARC2 DP-RLE8 compactor + sprite dedup
 *   - Selective 1–9 language & zero-index-shift font pruner
 *   - Strict hardware/save safety invariant auditor
 *
 * Verified byte-for-byte identical (matching SHA-256) against the native Rust CLI.
 */
(function (root) {
  'use strict';

  const ROM_SIZE = 16 * 1024 * 1024;
  const BOOT_HEADER_END = 0x001000;
  const PRAM_START = 0x001000;
  const PRAM_END = 0x011000;
  const XIP_FILE_START = 0x011000;
  const XIP_FILE_END = 0x110000;
  const XIP_VA_BASE = 0x10000000;
  const DPD_START = 0x110000;
  const DPD_END = 0x111000;
  const ARC2_MAIN_OFFSET = 0x111000;
  const SAVE_AREA_START = 0xD29000;
  const MYLAB_BOOT_ARC2_OFFSET = 0x051000;
  const MYLAB_XIP_FILE_START = 0x111000;
  const MYLAB_XIP_FILE_END = 0x211000;
  const MYLAB_MAIN_ARC2_OFFSET = 0x211000;
  const MYLAB_SAVE_AREA_START = 0xCA0000;

  function isMyLabRom(rom) {
    return rom.length === ROM_SIZE &&
      String.fromCharCode(...rom.subarray(0, 8)) === 'SONIXDEV' &&
      String.fromCharCode(...rom.subarray(MYLAB_BOOT_ARC2_OFFSET, MYLAB_BOOT_ARC2_OFFSET + 4)) === 'ARC2' &&
      String.fromCharCode(...rom.subarray(MYLAB_MAIN_ARC2_OFFSET, MYLAB_MAIN_ARC2_OFFSET + 4)) === 'ARC2';
  }

  const ALL_LANG_CODES = ['JP', 'EN', 'FR', 'DE', 'PT', 'ES', 'IT', 'ZH', 'KO'];

  const OFF_SETTINGS_MENU_TABLE = 0x10C;
  const OFF_STR_FPS_VAL = 0x1AE;
  const OFF_FB_HEIGHT = 0x1FA;
  const OFF_REG_STOCK_CFG_BYTE = 0x1FC;
  const OFF_FN_STOCK_BL_SET = 0x228;
  const OFF_QOL_FLAGS = 0x22C;
  const OFF_QOL_RESERVED = 0x230;
  const OFF_REG_SITTER_STATE = 0x234;
  const OFF_REG_CARE_MISS = 0x238;
  const OFF_REG_BIO_FUEL = 0x23C;
  const OFF_REG_RTC_LAST = 0x240;
  const OFF_REG_RTC_NOW = 0x244;
  const OFF_FN_BATT_GET = 0x248;
  const OFF_FN_GET_GP = 0x24C;
  const OFF_FN_SPEND_GP = 0x250;
  const OFF_FN_RTC_READ = 0x254;
  const OFF_FN_RTC_TO_EPOCH = 0x258;
  const OFF_FN_EVENT_DONE = 0x25C;
  const OFF_FN_EVENT_CLEAR = 0x260;
  const OFF_FN_EVENT_REQ = 0x264;
  const OFF_FN_GET_CHARA_INFO = 0x268;
  const OFF_FN_CARE_TICK = 0x26C;
  const OFF_FN_DAILY_ROLLOVER = 0x270;
  const OFF_FN_CATCHUP_ORIG = 0x274;
  const OFF_FN_ADD_HAPPY = 0x278;
  const OFF_FN_MENU_CREATE = 0x31C;
  const OFF_FN_MENU_SET_CURSOR = 0x320;
  const OFF_FN_MENU_POLL = 0x324;
  const OFF_FN_MENU_IS_OK = 0x328;
  const OFF_FN_STR_LOOKUP = 0x32C;
  const OFF_FN_MALLOC = 0x330;
  const OFF_FN_FREE = 0x334;
  const OFF_FN_IS_EV_REQUESTED = 0x338;
  const OFF_FN_IS_EV_PENDING = 0x33C;
  const OFF_FN_LZ4_DECOMPRESS = 0x340;
  const OFF_APPS_FLAGS = 0x344;
  const OFF_TOTP_PIN_HASH = 0x348;
  const OFF_TOTP_UTC_OFF = 0x34C;
  const OFF_SETTINGS_MENU_TABLE_EXT = 0x3F8;
  const OFF_FN_STR_LOOKUP_LANG = 0x434;
  const OFF_FN_FLASH_READ = 0x438;
  const OFF_FN_FLASH_ERASE = 0x43C;
  const OFF_FN_FLASH_WRITE = 0x440;
  const OFF_P8_BANK_VA = 0x444;
  const OFF_REG_LZ4_STAGE_BUF = 0x448;
  const OFF_TOTP_VAULT_FLASH_ADDR = 0x44C;
  const OFF_TOTP_PIN_ENABLED = 0x450;
  const TOTP_VAULT_FLASH_ADDR = 0x00D20000;
  const OFF_SETTINGS_MENU_TABLE_MYLAB = 0x200;

  const OFF_V2_DMA_START_GUARD = 1260;
  const OFF_V2_DIRTY_SYNC_AND_BLIT = 1340;
  const OFF_V2_W1_DMA_BUSY_WFI = 2536;
  const OFF_V2_W1_DMA_START_DIRTY = 2554;
  const OFF_V2_IDLE_DIM_HOOK = 2674;
  const OFF_V2_ADC_POWER_GATE_HOOK = 3312;
  const OFF_V2_DIAL_SYSTICK_HOOK = 3578;
  const OFF_V2_AUDIO_SYSTICK_HOOK = 3666;
  const OFF_V2_BL_SET = 3812;
  const OFF_V2_BOOT_APPLY_CONTRAST = 3910;
  const OFF_V2_AUDIO_SET = 3928;
  const OFF_V2_BOOT_APPLY_SOUND = 3984;
  const OFF_V2_APPLY_IDLE_TIMEOUTS = 4144;
  const OFF_V2_BRIGHTNESS_INIT_HOOK = 4310;
  const OFF_V2_BRIGHTNESS_UPDATE_HOOK = 4352;
  const OFF_V2_BRIGHTNESS_DRAW_HOOK = 4584;
  const OFF_V2_SITTER_BUTTONS = 60746;
  const OFF_V2_SETTINGS_BACK = 60908;
  const OFF_V2_NIGHT_MENU = 60612;
  const OFF_V2_SOUND_INIT_HOOK = 5048;
  const OFF_V2_SOUND_UPDATE_HOOK = 5112;
  const OFF_V2_SOUND_DRAW_HOOK = 5388;
  const OFF_V2_QOL_TIME_BUCKET_HOOK = 5738;
  const OFF_V2_QOL_SITTER_NOW_EPOCH_HOOK = 5866;
  const OFF_V2_QOL_SITTER_GP_CHECK_HOOK = 5906;
  const OFF_V2_QOL_SITTER_SPEND_HOOK = 6024;
  const OFF_V2_QOL_ALERT_SFX_HOOK = 6120;
  const OFF_V2_QOL_DEFER_WAKE_DONE_HOOK = 6172;
  const OFF_V2_QOL_TICK_HOOK = 6276;
  const OFF_V2_QOL_ROLLOVER_HOOK = 6872;
  const OFF_V2_QOL_CATCHUP_ENTRY_HOOK = 6910;
  const OFF_V2_STR_LOOKUP_LANG_HOOK = 7880;
  const OFF_V2_OEM_MENU_STR_HOOK = 8304;
  const OFF_V2_SETTINGS_SELECT_HOOK = 9478;
  const OFF_V2_LZ4_OR_DEFLATE_DISPATCH = 9708;
  const OFF_V2_SETTINGS_SWITCH_TAIL = 18004;
  const OFF_V2_SETTINGS_DRAW_HOOK = 36040;

  const ECO_PAYLOAD_EXPECTED_LEN = 156328;
  const ECO_PAYLOAD_EXPECTED_MAGIC = 0x4F434550; // "PECO"
  const ECO_PAYLOAD_EXPECTED_VER = 12;
  const ECO_PAYLOAD_EXPECTED_SHA256 = '82754c61bf42ba0f4a334d5770c5c1ec6cda033ff86d24a6f96458a6471245cc';

  const APP_F_DEFLATE_CODEC = 1 << 0;
  const APP_F_TOTP_VAULT = 1 << 1;
  const APP_F_PICO8 = 1 << 2;
  // Check every address the firmware follows before copying user data into XIP.
  function validateProgramBank(key,b) {
    const check = ok => { if (!ok) throw new Error('Invalid or truncated '+(key==='anki'?'TAD1 deck':'PMV1 clip')+' file.'); };
    const range = (p,n) => check(p%4===0 && p+n<=b.length);
    const name = p => check(b.slice(p,p+12).includes(0));
    check(b.length<=0x1000000 && b.length>=12);
    const count=rd16(b,4);
    check(count>=1 && count<=8);
    if (key==='anki') {
      check(b.length>=20 && rd32(b,0)===0x31444154);
      const cards=rd16(b,6), decks=rd32(b,8), table=rd32(b,12), strings=rd32(b,16);
      check(cards>=1 && cards<=128 && strings<b.length);
      range(decks,count*16);
      range(table,cards*12);
      for (let i=0;i<count;i++) {
        const p=decks+i*16;
        name(p);
        check(rd16(b,p+14)>0 && rd16(b,p+12)+rd16(b,p+14)<=cards);
      }
      for (let i=0;i<cards;i++) {
        const p=table+i*12;
        check(rd16(b,p+8)<count);
        for (const at of [p,p+4]) {
          const start=strings+rd32(b,at);
          check(b.slice(start,start+101).includes(0));
        }
      }
      return;
    }
    check(key==='media' && rd32(b,0)===0x31564d50);
    const clips=rd32(b,8);
    range(clips,24*count);
    let end=clips+24*count;
    for (let i=0;i<count;i++) {
      const p=clips+24*i, mode=b[p+13], frames=rd16(b,p+14), table=rd32(b,p+20);
      name(p);
      check(b[p+12]>0 && mode<=1 && frames>0 && table>=end);
      if (!mode) range(rd32(b,p+16),512);
      range(table,frames*4);
      end=table+frames*4;
      for (let f=0;f<frames;f++) {
        let pos=rd32(b,table+4*f), pixels=0;
        check(pos>=end);
        while (pixels<16384) {
          check(pos<b.length);
          const op=b[pos++], run=op<128 ? op+1 : (op&63)+1;
          pixels+=run;
          if (op>=128) pos+=(mode+1)*(op<192 ? 1 : run);
        }
        check(pixels===16384 && pos<=b.length);
        end=pos;
      }
    }
  }

  const suiteApps = ['miner','battlab','chirp','focus','thermo','anki','screen','docks','arcade','media','knob','beat','morse'];
  const suiteFlags = opts => suiteApps.reduce((mask,key,i) => opts?.['app_'+key] ? mask | (1<<(i+3)) : mask,0);
  const hasProgramsEnabled = opts => !!(opts?.app_totp_vault || opts?.app_pico8 || suiteFlags(opts));

  const QOL_F_WAKE_FIX = 1 << 0;
  const QOL_F_AUTO_SITTER = 1 << 1;
  const QOL_F_DAY_PASS = 1 << 2;
  const QOL_F_WAKE_SHIFT = 1 << 3;
  const QOL_F_NO_PENALTY = 1 << 4;
  const QOL_F_ALERT_VOL = 1 << 5;
  const QOL_F_TELEMETRY_HUD = 1 << 6;
  const QOL_F_TRAVEL_FREEZE = 1 << 7;

  const FEAT_POWER_CORE = 1;
  const FEAT_STOCK_VISUALS = 2;
  const FEAT_FINE_UI_ECO = 4;
  const FEAT_WAVE1_PRAM = 8;
  const FEAT_MYLAB = 16;

  const MYLAB_FINE_BL_LUT = [4, 7, 10, 14, 18, 23, 29, 35, 42, 50, 58, 67, 76, 85, 93, 100];

  // Embedded base64 placeholder populated by scripts/build_single_html.mjs
  const EMBEDDED_PAYLOAD_B64 = '__PARADISE_ECO_PAYLOAD_B64__';

  function decodeB64(str) {
    if (typeof atob === 'function') {
      const bin = atob(str);
      const out = new Uint8Array(bin.length);
      for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
      return out;
    }
    return new Uint8Array(Buffer.from(str, 'base64'));
  }

  async function verifyEcoPayloadBytes(bytes, sourceLabel) {
    if (!(bytes instanceof Uint8Array) || bytes.length !== ECO_PAYLOAD_EXPECTED_LEN) {
      throw new Error(
        `eco_payload.bin integrity check failed (${sourceLabel}): expected ${ECO_PAYLOAD_EXPECTED_LEN} bytes, got ${bytes ? bytes.length : 0}. Clear cache or rebuild payload.`
      );
    }
    const magic = rd32(bytes, 0);
    const ver = rd32(bytes, 4);
    if (magic !== ECO_PAYLOAD_EXPECTED_MAGIC || ver !== ECO_PAYLOAD_EXPECTED_VER) {
      throw new Error(
        `eco_payload.bin header mismatch (${sourceLabel}): magic=0x${magic.toString(16)} ver=${ver} (expected 0x${ECO_PAYLOAD_EXPECTED_MAGIC.toString(16)} v${ECO_PAYLOAD_EXPECTED_VER}).`
      );
    }
    const digest = await sha256Hex(bytes);
    if (digest !== ECO_PAYLOAD_EXPECTED_SHA256) {
      throw new Error(
        `eco_payload.bin SHA-256 mismatch (${sourceLabel}): got ${digest}, expected ${ECO_PAYLOAD_EXPECTED_SHA256}. Refusing to patch with mismatched firmware payload.`
      );
    }
    return bytes;
  }

  let cachedPayload = null;
  async function loadEcoPayload(overrideBytes) {
    if (overrideBytes) return await verifyEcoPayloadBytes(overrideBytes, 'override');
    if (cachedPayload) return cachedPayload;
    if (!EMBEDDED_PAYLOAD_B64.startsWith('__')) {
      cachedPayload = await verifyEcoPayloadBytes(decodeB64(EMBEDDED_PAYLOAD_B64), 'embedded');
      return cachedPayload;
    }
    let lastIntegrityErr = null;
    for (const url of ['./assets/eco_payload.bin?v=2.0.0', '../firmware/eco_payload.bin', './eco_payload.bin']) {
      try {
        const res = await fetch(url, { cache: 'no-store' });
        if (res.ok) {
          const raw = new Uint8Array(await res.arrayBuffer());
          cachedPayload = await verifyEcoPayloadBytes(raw, url);
          return cachedPayload;
        }
      } catch (err) {
        if (err && /eco_payload\.bin/.test(String(err.message || ''))) lastIntegrityErr = err;
      }
    }
    if (lastIntegrityErr) throw lastIntegrityErr;
    throw new Error('Could not load firmware/eco_payload.bin.');
  }

  /* ---- Binary Helpers ---- */
  const rd16 = (b, o) => b[o] | (b[o + 1] << 8);
  const rd32 = (b, o) => (b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (b[o + 3] << 24)) >>> 0;
  function wr16(b, o, v) { b[o] = v & 0xFF; b[o + 1] = (v >>> 8) & 0xFF; }
  function wr32(b, o, v) { b[o] = v & 0xFF; b[o + 1] = (v >>> 8) & 0xFF; b[o + 2] = (v >>> 16) & 0xFF; b[o + 3] = (v >>> 24) & 0xFF; }
  const vaToFile = (va) => ((va - XIP_VA_BASE) >>> 0) + XIP_FILE_START;
  const vaToFileAt = (va, xipStart) => ((va - XIP_VA_BASE) >>> 0) + xipStart;

  function bytesEq(a, aOff, b, bOff, len) {
    for (let i = 0; i < len; i++) if (a[aOff + i] !== b[bOff + i]) return false;
    return true;
  }

  function bytesHash(arr) {
    let h1 = 0x811c9dc5;
    let h2 = 0x9e3779b1;
    for (let i = 0; i < arr.length; i++) {
      h1 = Math.imul(h1 ^ arr[i], 0x01000193) >>> 0;
      h2 = Math.imul(h2 + arr[i] + i, 0x85ebca6b) >>> 0;
    }
    return `${arr.length}:${h1.toString(16)}:${h2.toString(16)}`;
  }

  class BytesMap {
    constructor() { this.buckets = new Map(); }
    get(key) {
      const h = bytesHash(key);
      const list = this.buckets.get(h);
      if (!list) return undefined;
      for (let i = 0; i < list.length; i++) {
        const [k, v] = list[i];
        if (k.length === key.length && bytesEq(k, 0, key, 0, k.length)) return v;
      }
      return undefined;
    }
    set(key, val) {
      const h = bytesHash(key);
      let list = this.buckets.get(h);
      if (!list) { list = []; this.buckets.set(h, list); }
      list.push([key, val]);
    }
  }

  async function sha256Hex(u8) {
    if (typeof crypto !== 'undefined' && crypto.subtle) {
      const d = new Uint8Array(await crypto.subtle.digest('SHA-256', u8));
      let s = '';
      for (let i = 0; i < d.length; i++) s += d[i].toString(16).padStart(2, '0');
      return s;
    }
    const nodeCrypto = require('crypto');
    return nodeCrypto.createHash('sha256').update(u8).digest('hex');
  }

  function validateSonixRom(rom) {
    if (rom.length !== ROM_SIZE) {
      throw new Error(`ROM size must be exactly 16 MiB (16,777,216 bytes), got ${rom.length} bytes`);
    }
    if (String.fromCharCode(...rom.subarray(0, 8)) !== 'SONIXDEV') {
      throw new Error('Not a SONiX Tamagotchi Paradise ROM (missing SONIXDEV header)');
    }
  }

  function xipUsedEnd(rom) {
    let end = XIP_FILE_END - XIP_FILE_START;
    while (end > 0 && rom[XIP_FILE_START + end - 1] === 0xFF) end--;
    return end;
  }

  function detectEdition(rom, spriteCount, wave) {
    const checkNeon = (p) => {
      if (rd32(rom, p) !== 7) return false;
      const k = rd32(rom, p + 0xFF8);
      return ((k + 7) >>> 0) === 0x99431749 && rd32(rom, p + 0xFFC) === (~k >>> 0);
    };
    if (checkNeon(0xD85000) || checkNeon(0xEFD000)) return 'Neon Planets';
    const FOOTERS = [0, 0x70169E2C, 0x70169E2C, 0x70169E2C, 0x849633DB, 0x96CB83B8, 0x96CB83B8];
    const checkAt = (p, ids) => {
      const v = rd32(rom, p);
      if (!ids.includes(v)) return 0;
      const k = rd32(rom, p + 0xFF8);
      const ft = (cc) => ((k + v) >>> 0) === cc && rd32(rom, p + 0xFFC) === (~k >>> 0);
      if (v === 4 && p !== 0xD49000 && ft(FOOTERS[5])) return 7;
      return ft(FOOTERS[v]) ? v : 0;
    };
    const id = checkAt(0xD29000, [5, 6, 4]) || checkAt(0xD49000, [1, 2, 3, 4]) || checkAt(0xEFD000, [1, 2, 3, 4, 5, 6]);
    const names = { 1: 'Pink Land', 2: 'Blue Water', 3: 'Purple Sky', 4: 'Jade Forest', 5: 'Tropical', 6: 'White Glacier', 7: 'Tropical / Glacier' };
    if (names[id]) return names[id];
    if (wave === 'Wave3') return 'Neon Planets';
    if (wave === 'Wave2') return spriteCount >= 2200 ? 'Tropical / Glacier' : 'Jade Forest';
    if (wave === 'Wave1') return 'Land / Water / Sky';
    return 'Tamagotchi Paradise';
  }

  function waveLabel(wave) {
    if (wave === 'Wave1') return 'Wave 1';
    if (wave === 'Wave2') return 'Wave 2';
    if (wave === 'Wave3') return 'Wave 3';
    if (wave === 'MyLab') return 'MyLab';
    return 'Unknown Wave';
  }

  /* ---- ARC2 Container & DP-RLE8 ---- */
  function parseArc2(buf, base) {
    if (base + 16 > buf.length || String.fromCharCode(buf[base], buf[base + 1], buf[base + 2], buf[base + 3]) !== 'ARC2') {
      throw new Error(`Invalid ARC2 container at 0x${base.toString(16)}`);
    }
    const chk = rd32(buf, base + 4);
    const szMinus16 = rd32(buf, base + 8);
    const nsec = rd32(buf, base + 12);
    const end = base + 16 + szMinus16;
    if (end > buf.length || base + 16 + nsec * 16 > end) {
      throw new Error(`ARC2 out of bounds at 0x${base.toString(16)}`);
    }
    let computedChk = 0;
    for (let i = base + 8; i < end; i++) computedChk = (computedChk + buf[i]) >>> 0;
    const sections = [];
    for (let i = 0; i < nsec; i++) {
      const h = base + 16 + i * 16;
      const sec_id = rd32(buf, h);
      const rel_off = rd32(buf, h + 4);
      const aligned_sz = rd32(buf, h + 8);
      const raw_sz = rd32(buf, h + 12);
      const abs = base + rel_off;
      if (abs + raw_sz > end) throw new Error(`ARC2 section ${i} out of bounds`);
      sections.push({ sec_id, rel_off, aligned_sz, raw_sz, data: buf.subarray(abs, abs + raw_sz) });
    }
    return { chk, computedChk, szMinus16, totalSize: 16 + szMinus16, checksumOk: chk === computedChk, sections };
  }

  function buildArc2(sections) {
    const nsec = sections.length;
    const hdrSz = 16 + nsec * 16;
    let totalBody = 0;
    for (const [, raw] of sections) totalBody += (raw.length + 3) & ~3;
    const out = new Uint8Array(hdrSz + totalBody);
    let cur = hdrSz;
    for (let i = 0; i < nsec; i++) {
      const [secId, raw] = sections[i];
      const rawSz = raw.length;
      const alignedSz = (rawSz + 3) & ~3;
      const h = 16 + i * 16;
      wr32(out, h, secId);
      wr32(out, h + 4, cur);
      wr32(out, h + 8, alignedSz);
      wr32(out, h + 12, rawSz);
      out.set(raw, cur);
      cur += alignedSz;
    }
    out.set([0x41, 0x52, 0x43, 0x32], 0);
    wr32(out, 8, out.length - 16);
    wr32(out, 12, nsec);
    let chk = 0;
    for (let i = 8; i < out.length; i++) chk = (chk + out[i]) >>> 0;
    wr32(out, 4, chk);
    return out;
  }

  function buildArc2Aliased(sectionIds, blobs, secToBlob) {
    const nsec = sectionIds.length;
    const hdrSz = 16 + nsec * 16;
    const blobOffs = [];
    let cur = hdrSz;
    for (const b of blobs) {
      blobOffs.push(cur);
      cur += (b.length + 3) & ~3;
    }
    const out = new Uint8Array(cur);
    for (let i = 0; i < blobs.length; i++) out.set(blobs[i], blobOffs[i]);
    for (let i = 0; i < nsec; i++) {
      const bi = secToBlob[i];
      const rawSz = blobs[bi].length;
      const alignedSz = (rawSz + 3) & ~3;
      const h = 16 + i * 16;
      wr32(out, h, sectionIds[i]);
      wr32(out, h + 4, blobOffs[bi]);
      wr32(out, h + 8, alignedSz);
      wr32(out, h + 12, rawSz);
    }
    out.set([0x41, 0x52, 0x43, 0x32], 0);
    wr32(out, 8, out.length - 16);
    wr32(out, 12, nsec);
    let chk = 0;
    for (let i = 8; i < out.length; i++) chk = (chk + out[i]) >>> 0;
    wr32(out, 4, chk);
    return out;
  }

  function parseSec0Subtables(sec0) {
    const firstOff = rd32(sec0, 0) * 2;
    if (sec0.length < 4 || firstOff < 4 || firstOff > sec0.length || firstOff % 4)
      throw new Error('Invalid resource table size.');
    const n = firstOff / 4;
    const offs = [];
    for (let i = 0; i < n; i++) offs.push(rd32(sec0, i * 4) * 2);
    const tables = [];
    for (let i = 0; i < n; i++) {
      const s = offs[i];
      const e = i + 1 < n ? offs[i + 1] : sec0.length;
      if (s > e || e > sec0.length) throw new Error('Resource table outside archive.');
      tables.push(sec0.slice(s, e));
    }
    return tables;
  }

  function buildSec0Subtables(tables) {
    const hdrSz = tables.length * 4;
    let body = 0;
    for (const t of tables) body += t.length;
    const out = new Uint8Array(hdrSz + body);
    let cur = hdrSz;
    for (let i = 0; i < tables.length; i++) {
      wr32(out, i * 4, cur >>> 1);
      out.set(tables[i], cur);
      cur += tables[i].length;
    }
    return out;
  }

  function stripDeadSec0Tables(sec0) {
    const tbls = parseSec0Subtables(sec0);
    let saved = 0;
    for (const idx of [12, 17]) {
      if (idx < tbls.length && tbls[idx].length > 0 && tbls[idx].every((b) => b === 0)) {
        saved += tbls[idx].length;
        tbls[idx] = new Uint8Array(0);
      }
    }
    return { sec0: buildSec0Subtables(tbls), saved };
  }

  function parseFontTables(sec0) {
    const tbls = parseSec0Subtables(sec0);
    const fonts = [];
    for (let fi = 0; fi < 5; fi++) {
      const fo = rd16(tbls[0], fi * 2) * 2;
      fonts.push({
        font_id: fi,
        spr_id: rd16(tbls[1], fo),
        w: rd16(tbls[1], fo + 2),
        h: rd16(tbls[1], fo + 4),
        count: rd16(tbls[1], fo + 6),
      });
    }
    return fonts;
  }

  function extractLangGlyphIds(langBlob, maxGlyph) {
    const used = new Set();
    if (langBlob.length < 4) return used;
    const firstOff = rd32(langBlob, 0) * 2;
    if (firstOff < 4 || firstOff > langBlob.length || (firstOff & 3) !== 0) return used;
    const nStrs = firstOff / 4;
    for (let idx = 0; idx < nStrs; idx++) {
      const s = rd32(langBlob, idx * 4) * 2;
      const e = idx + 1 < nStrs ? rd32(langBlob, (idx + 1) * 4) * 2 : langBlob.length;
      if (s >= e || e > langBlob.length) continue;
      for (let p = s; p + 2 <= e; p += 2) {
        const x = rd16(langBlob, p);
        if (x === 0xFFFF) break;
        if (x >= 1 && x <= maxGlyph) used.add(x);
      }
    }
    return used;
  }

  function buildPrunedLocale(sec0, sec2, keepLangs, pruneDeadGlyphs) {
    if (!keepLangs || !keepLangs.length) throw new Error('At least one language must be kept');
    const keepIndices = [];
    for (const raw of keepLangs) {
      const idx = ALL_LANG_CODES.indexOf(raw.trim().toUpperCase());
      if (idx < 0) throw new Error(`Invalid language code: ${raw}`);
      if (!keepIndices.includes(idx)) keepIndices.push(idx);
    }
    const sec2Arc = parseArc2(sec2, 0);
    if (sec2Arc.sections.length !== 9) throw new Error(`Expected 9 language sections, got ${sec2Arc.sections.length}`);
    const fonts = parseFontTables(sec0);
    const primaryIdx = keepIndices.includes(1) ? 1 : keepIndices[0];

    const keptBlobs = [];
    const langToBlobPos = new Map();
    for (const li of keepIndices) {
      langToBlobPos.set(li, keptBlobs.length);
      keptBlobs.push(sec2Arc.sections[li].data);
    }
    const primaryBpos = langToBlobPos.get(primaryIdx);
    const secIds = sec2Arc.sections.map((s) => s.sec_id);
    const secToBlob = Array.from({ length: 9 }, (_, li) => (langToBlobPos.has(li) ? langToBlobPos.get(li) : primaryBpos));

    const newSec2 = keepIndices.length === 9 ? sec2.slice() : buildArc2Aliased(secIds, keptBlobs, secToBlob);
    const fontKeepSets = new Map();
    const f1 = fonts[1], f2 = fonts[2];
    const f2Keep = new Set();
    const f1Keep = new Set();

    const doFontPrune = pruneDeadGlyphs;
    if (doFontPrune) {
      for (let f = 0; f < Math.min(450, f2.count); f++) f2Keep.add(f);
      for (let f = 0; f < Math.min(450, f1.count); f++) f1Keep.add(f);
      for (const li of keepIndices) {
        const used1 = extractLangGlyphIds(sec2Arc.sections[li].data, f2.count);
        for (const g1 of used1) {
          f2Keep.add(g1 - 1);
          if (g1 <= f1.count) f1Keep.add(g1 - 1);
        }
      }
      if (keepIndices.includes(7) || keepIndices.includes(8)) {
        for (let f = 0; f < f1.count; f++) f1Keep.add(f);
      }
      for (const [font, keep] of [[f1, f1Keep], [f2, f2Keep]]) {
        if (fonts.some((other, i) => other.spr_id === font.spr_id && i !== 1 && i !== 2)) continue;
        const union = fontKeepSets.get(font.spr_id) ?? new Set();
        for (const frame of keep) union.add(frame);
        fontKeepSets.set(font.spr_id, union);
      }
    }

    const keptLanguages = ALL_LANG_CODES.filter((_, i) => keepIndices.includes(i));
    const droppedLanguages = ALL_LANG_CODES.filter((_, i) => !keepIndices.includes(i));
    return {
      newSec2,
      fontKeepSets,
      stats: {
        kept_languages: keptLanguages,
        dropped_languages: droppedLanguages,
        primary_fallback: ALL_LANG_CODES[primaryIdx],
        sec2_bytes_saved: Math.max(0, sec2.length - newSec2.length),
      },
    };
  }

  function decodeRle8(blob, outLen, xorKey) {
    const out = new Uint8Array(outLen);
    let o = 0, i = 0;
    while (i < blob.length && o < outLen) {
      const c = blob[i++] ^ xorKey;
      if (c === 0) break;
      if (c < 0x80) {
        const v = blob[i++] ^ xorKey;
        out.fill(v, o, Math.min(outLen, o + c));
        o += c;
      } else {
        const cnt = c & 0x7F;
        for (let k = 0; k < cnt; k++) out[o++] = blob[i++] ^ xorKey;
      }
    }
    if (o !== outLen) throw new Error(`RLE8 decode length ${o} != ${outLen}`);
    return out;
  }

  function encodeRle8Optimal(raw, xorKey) {
    const n = raw.length;
    if (n === 0) return new Uint8Array([xorKey]);
    const runLen = new Uint8Array(n);
    runLen.fill(1);
    for (let i = n - 2; i >= 0; i--) {
      if (raw[i] === raw[i + 1]) {
        const r = runLen[i + 1] + 1;
        runLen[i] = r > 127 ? 127 : r;
      }
    }
    const dp = new Int32Array(n + 1);
    const chLen = new Uint8Array(n);
    const chKind = new Uint8Array(n);
    dp[n] = 0;
    for (let i = n - 1; i >= 0; i--) {
      let best = 0x3FFFFFFF;
      let bl = 1, bk = 2;
      const rl = runLen[i];
      if (rl >= 2) {
        const cost = 2 + dp[i + rl];
        if (cost < best) { best = cost; bl = rl; bk = 1; }
      }
      const maxL = Math.min(127, n - i);
      for (let l = 1; l <= maxL; l++) {
        const cost = 1 + l + dp[i + l];
        if (cost < best) { best = cost; bl = l; bk = 2; }
        if (l < maxL && runLen[i + l] >= 3) break;
      }
      dp[i] = best;
      chLen[i] = bl;
      chKind[i] = bk;
    }
    const out = new Uint8Array(dp[0] + 1);
    let p = 0, o = 0;
    while (p < n) {
      const l = chLen[p];
      if (chKind[p] === 1) {
        out[o++] = l ^ xorKey;
        out[o++] = raw[p] ^ xorKey;
      } else {
        out[o++] = (0x80 | l) ^ xorKey;
        for (let k = 0; k < l; k++) out[o++] = raw[p + k] ^ xorKey;
      }
      p += l;
    }
    out[o++] = xorKey;
    return out;
  }

  function pruneFontSpriteFrames(blob, keepSet) {
    if (blob.length < 24) return blob;
    const b4 = blob[4];
    if ((b4 & 0x20) === 0 && (b4 & 0x08) === 0) return blob;
    const fr = rd16(blob, 6);
    const datOff = rd32(blob, 20);
    const ftblSz = fr * 8;
    if (datOff + ftblSz > blob.length || fr === 0) return blob;

    const newFtbl = new Uint8Array(ftblSz);
    const chunks = [];
    let payLen = 0;
    const seen = new BytesMap();

    const f0Off = rd32(blob, datOff);
    const f0Len = rd32(blob, datOff + 4);
    if (datOff + f0Off + f0Len > blob.length) return blob;
    const f0Slice = blob.subarray(datOff + f0Off, datOff + f0Off + f0Len);
    const f0Aligned = (f0Len + 3) & ~3;
    const f0Padded = new Uint8Array(f0Aligned);
    f0Padded.set(f0Slice);
    chunks.push(f0Padded);
    payLen += f0Aligned;
    seen.set(f0Slice, [ftblSz, f0Len]);
    wr32(newFtbl, 0, ftblSz);
    wr32(newFtbl, 4, f0Len);

    for (let f = 1; f < fr; f++) {
      if (!keepSet.has(f)) {
        wr32(newFtbl, f * 8, ftblSz);
        wr32(newFtbl, f * 8 + 4, f0Len);
        continue;
      }
      const foff = rd32(blob, datOff + f * 8);
      const flen = rd32(blob, datOff + f * 8 + 4);
      if (datOff + foff + flen > blob.length) return blob;
      const slice = blob.subarray(datOff + foff, datOff + foff + flen);
      const hit = seen.get(slice);
      if (hit) {
        wr32(newFtbl, f * 8, hit[0]);
        wr32(newFtbl, f * 8 + 4, hit[1]);
      } else {
        const rel = ftblSz + payLen;
        const aligned = (flen + 3) & ~3;
        const padded = new Uint8Array(aligned);
        padded.set(slice);
        chunks.push(padded);
        payLen += aligned;
        seen.set(slice, [rel, flen]);
        wr32(newFtbl, f * 8, rel);
        wr32(newFtbl, f * 8 + 4, flen);
      }
    }

    const rawTotal = datOff + ftblSz + payLen;
    const szHdr = (rawTotal + 3) & ~3;
    const out = new Uint8Array(szHdr);
    out.set(blob.subarray(0, datOff), 0);
    wr32(out, 0, szHdr);
    out.set(newFtbl, datOff);
    let pos = datOff + ftblSz;
    for (const c of chunks) { out.set(c, pos); pos += c.length; }
    return out;
  }

  function optimizeStandardSprite(blob) {
    if (blob.length < 24) return blob;
    const b4 = blob[4];
    if ((b4 & 0x08) !== 0 || (b4 & 0x20) === 0) return blob;
    const b5 = blob[5];
    const fr = rd16(blob, 6);
    const w = blob[8], h = blob[9];
    const datOff = rd32(blob, 20);
    const bpp = 1 << b5;
    const stride = Math.ceil((w * h * bpp) / 8);
    if (datOff + fr * 8 > blob.length || fr === 0) return blob;

    const ftblSz = fr * 8;
    const ftbl = new Uint8Array(ftblSz);
    const chunks = [];
    let payLen = 0;
    const seen = new BytesMap();

    for (let f = 0; f < fr; f++) {
      const foff = rd32(blob, datOff + f * 8);
      const flen = rd32(blob, datOff + f * 8 + 4);
      if (datOff + foff + flen > blob.length) return blob;
      const origComp = blob.subarray(datOff + foff, datOff + foff + flen);
      const raw = decodeRle8(origComp, stride, 0x53);
      const optRaw = encodeRle8Optimal(raw, 0x53);
      const optAligned = (optRaw.length + 3) & ~3;
      let chosen;
      if (optAligned <= flen) {
        chosen = new Uint8Array(optAligned);
        chosen.set(optRaw);
      } else {
        const origAligned = (origComp.length + 3) & ~3;
        chosen = new Uint8Array(origAligned);
        chosen.set(origComp);
      }
      const hit = seen.get(chosen);
      if (hit) {
        wr32(ftbl, f * 8, hit[0]);
        wr32(ftbl, f * 8 + 4, hit[1]);
      } else {
        const rel = ftblSz + payLen;
        chunks.push(chosen);
        payLen += chosen.length;
        seen.set(chosen, [rel, chosen.length]);
        wr32(ftbl, f * 8, rel);
        wr32(ftbl, f * 8 + 4, chosen.length);
      }
    }

    const rawTotal = datOff + ftblSz + payLen;
    const szHdr = (rawTotal + 3) & ~3;
    if (szHdr >= blob.length) return blob;
    const out = new Uint8Array(szHdr);
    out.set(blob.subarray(0, datOff), 0);
    wr32(out, 0, szHdr);
    out.set(ftbl, datOff);
    let pos = datOff + ftblSz;
    for (const c of chunks) { out.set(c, pos); pos += c.length; }
    return out;
  }

  const DEFLATE_MAGIC_0 = 0x00;
  const DEFLATE_MAGIC_1 = 0xDF;
  const DEF_LEN_BASE = [3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258];
  const DEF_LEN_EXTRA = [0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0];
  const DEF_DIST_BASE = [1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577];
  const DEF_DIST_EXTRA = [0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13];
  const DEF_CL_ORDER = [16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15];

  function defLenToSym(l) {
    for (let i = 28; i >= 0; i--) {
      if (l >= DEF_LEN_BASE[i]) return [257 + i, DEF_LEN_EXTRA[i], l - DEF_LEN_BASE[i]];
    }
    return [257, 0, 0];
  }
  function defDistToSym(d) {
    for (let i = 29; i >= 0; i--) {
      if (d >= DEF_DIST_BASE[i]) return [i, DEF_DIST_EXTRA[i], d - DEF_DIST_BASE[i]];
    }
    return [0, 0, 0];
  }
  function defBuildCodeLengths(freqs, maxBits) {
    const lens = new Uint8Array(freqs.length);
    const syms = [];
    for (let i = 0; i < freqs.length; i++) if (freqs[i] > 0) syms.push([freqs[i], i]);
    if (syms.length === 0) return lens;
    if (syms.length === 1) { lens[syms[0][1]] = 1; return lens; }
    syms.sort((a, b) => (a[0] - b[0]) || (a[1] - b[1]));
    const pw = [], psym = [], pl = [], pr = [], pcnt = [], pms = [];
    const leafIds = [];
    for (const [f, s] of syms) {
      const id = pw.length;
      pw.push(f); psym.push(s); pl.push(-1); pr.push(-1); pcnt.push(1); pms.push(s);
      leafIds.push(id);
    }
    let prev = [];
    for (let lvl = 0; lvl < maxBits; lvl++) {
      const cur = leafIds.slice();
      for (let k = 0; k + 1 < prev.length; k += 2) {
        const a = prev[k], b = prev[k + 1];
        const id = pw.length;
        pw.push(Math.min(0xFFFFFFFF, pw[a] + pw[b]));
        psym.push(-1); pl.push(a); pr.push(b);
        pcnt.push(Math.min(65535, pcnt[a] + pcnt[b]));
        pms.push(pms[a] < pms[b] ? pms[a] : pms[b]);
        cur.push(id);
      }
      cur.sort((a, b) => (pw[a] - pw[b]) || (pcnt[a] - pcnt[b]) || (pms[a] - pms[b]));
      prev = cur;
    }
    const need = 2 * syms.length - 2;
    const stack = [];
    for (let i = 0; i < need; i++) {
      stack.push(prev[i]);
      while (stack.length > 0) {
        const u = stack.pop();
        if (psym[u] >= 0) lens[psym[u]]++;
        else { stack.push(pl[u]); stack.push(pr[u]); }
      }
    }
    return lens;
  }
  function defCanonicalCodes(lens) {
    let maxB = 0;
    for (let i = 0; i < lens.length; i++) if (lens[i] > maxB) maxB = lens[i];
    const blCnt = new Uint16Array(maxB + 1);
    for (let i = 0; i < lens.length; i++) if (lens[i] > 0) blCnt[lens[i]]++;
    const nextCode = new Uint16Array(maxB + 1);
    let code = 0;
    for (let bits = 1; bits <= maxB; bits++) {
      code = (code + blCnt[bits - 1]) << 1;
      nextCode[bits] = code;
    }
    const codes = new Uint16Array(lens.length);
    for (let i = 0; i < lens.length; i++) {
      const l = lens[i];
      if (l > 0) {
        let c = nextCode[l]++;
        let rev = 0;
        for (let b = 0; b < l; b++) { rev = (rev << 1) | (c & 1); c >>= 1; }
        codes[i] = rev;
      }
    }
    return codes;
  }
  function defHash3(src, p) {
    const v = (Math.imul(src[p], 2654435761) ^ (src[p + 1] << 8) ^ (src[p + 2] << 16)) >>> 0;
    return (v >>> 20) & 0xFFF;
  }
  function defBuildHashChains(src) {
    const n = src.length;
    const head = new Int32Array(4096).fill(-1);
    const prev = new Int32Array(n).fill(-1);
    if (n < 3) return prev;
    for (let i = 0; i <= n - 3; i++) {
      const h = defHash3(src, i);
      prev[i] = head[h];
      head[h] = i;
    }
    return prev;
  }
  function defLz77Lazy(src, prev) {
    const n = src.length;
    const tokens = [];
    const findBest = (pos) => {
      if (pos + 3 > n) return [0, 0];
      const lim = pos > 16384 ? pos - 16384 : 0;
      const mlim = Math.min(258, n - pos);
      let bestL = 0, bestD = 0, cur = prev[pos], steps = 0;
      while (cur >= lim && steps < 48) {
        if (src[cur + bestL] === src[pos + bestL] && src[cur] === src[pos] && src[cur + 1] === src[pos + 1] && src[cur + 2] === src[pos + 2]) {
          let l = 3;
          while (l < mlim && src[cur + l] === src[pos + l]) l++;
          if (l > bestL) { bestL = l; bestD = pos - cur; if (bestL === mlim) break; }
        }
        cur = prev[cur];
        steps++;
      }
      return [bestL, bestD];
    };
    let i = 0;
    while (i < n) {
      const [bl, bd] = findBest(i);
      if (bl >= 3) {
        if (bl < 128 && i + 1 < n) {
          const [nl] = findBest(i + 1);
          if (nl > bl + 1) { tokens.push(src[i]); i++; continue; }
        }
        tokens.push((bl << 16) | bd);
        i += bl;
      } else {
        tokens.push(src[i]);
        i++;
      }
    }
    return tokens;
  }
  function defLz77DpWithCosts(src, prev, litCost, dstCost) {
    const n = src.length;
    if (n === 0) return [];
    const lenBits = new Uint16Array(259);
    for (let l = 3; l <= 258; l++) {
      const [sym, ex] = defLenToSym(l);
      lenBits[l] = litCost[sym] + ex;
    }
    const dp = new Uint32Array(n + 1).fill(0x3FFFFFFF);
    const chLen = new Uint16Array(n);
    const chDist = new Uint16Array(n);
    dp[n] = 0;
    for (let i = n - 1; i >= 0; i--) {
      let bestC = litCost[src[i]] + dp[i + 1];
      let bestL = 0, bestD = 0;
      if (i + 3 <= n) {
        const lim = i > 16384 ? i - 16384 : 0;
        const mlim = Math.min(258, n - i);
        let cur = prev[i], steps = 0, maxSeen = 0;
        while (cur >= lim && steps < 48) {
          if (src[cur] === src[i] && src[cur + 1] === src[i + 1] && src[cur + 2] === src[i + 2]) {
            let ml = 3;
            while (ml < mlim && src[cur + ml] === src[i + ml]) ml++;
            if (ml > maxSeen) {
              const dist = i - cur;
              const [dsym, dex] = defDistToSym(dist);
              const dc = dstCost[dsym] + dex;
              const startL = Math.max(maxSeen + 1, 3);
              for (let l = startL; l <= ml; l++) {
                const c = lenBits[l] + dc + dp[i + l];
                if (c < bestC) { bestC = c; bestL = l; bestD = dist; }
              }
              maxSeen = ml;
              if (maxSeen === mlim) break;
            }
          }
          cur = prev[cur];
          steps++;
        }
      }
      dp[i] = bestC;
      chLen[i] = bestL;
      chDist[i] = bestD;
    }
    const tokens = [];
    for (let p = 0; p < n; ) {
      if (chLen[p] >= 3) { tokens.push((chLen[p] << 16) | chDist[p]); p += chLen[p]; }
      else { tokens.push(src[p]); p++; }
    }
    return tokens;
  }
  function defEncodeTokens(tokens) {
    const litFreq = new Uint32Array(286);
    const dstFreq = new Uint32Array(30);
    litFreq[256] = 1;
    for (let i = 0; i < tokens.length; i++) {
      const t = tokens[i];
      if (t < 256) litFreq[t]++;
      else {
        const [ls] = defLenToSym(t >>> 16);
        const [ds] = defDistToSym(t & 0xFFFF);
        litFreq[ls]++;
        dstFreq[ds]++;
      }
    }
    let hasDst = false;
    for (let i = 0; i < 30; i++) if (dstFreq[i] > 0) { hasDst = true; break; }
    if (!hasDst) dstFreq[0] = 1;

    const makeBw = () => {
      const buf = [];
      let acc = 0, nb = 0;
      return {
        put(val, bits) {
          acc |= (val << nb);
          nb += bits;
          while (nb >= 8) { buf.push(acc & 0xFF); acc >>>= 8; nb -= 8; }
        },
        finish() {
          if (nb > 0) buf.push(acc & 0xFF);
          return Uint8Array.from(buf);
        },
      };
    };

    const fixLl = new Uint8Array(288);
    fixLl.fill(8, 0, 144); fixLl.fill(9, 144, 256); fixLl.fill(7, 256, 280); fixLl.fill(8, 280, 288);
    const fixDl = new Uint8Array(30).fill(5);
    const fixLc = defCanonicalCodes(fixLl);
    const fixDc = defCanonicalCodes(fixDl);
    const bwFix = makeBw();
    bwFix.put(1, 1); bwFix.put(1, 2);
    for (let i = 0; i < tokens.length; i++) {
      const t = tokens[i];
      if (t < 256) bwFix.put(fixLc[t], fixLl[t]);
      else {
        const [ls, le, lv] = defLenToSym(t >>> 16);
        const [ds, de, dv] = defDistToSym(t & 0xFFFF);
        bwFix.put(fixLc[ls], fixLl[ls]);
        if (le) bwFix.put(lv, le);
        bwFix.put(fixDc[ds], fixDl[ds]);
        if (de) bwFix.put(dv, de);
      }
    }
    bwFix.put(fixLc[256], fixLl[256]);
    const outFix = bwFix.finish();

    const llLens = defBuildCodeLengths(litFreq, 15);
    const dlLens = defBuildCodeLengths(dstFreq, 15);
    let hlit = 286; while (hlit > 257 && llLens[hlit - 1] === 0) hlit--;
    let hdist = 30; while (hdist > 1 && dlLens[hdist - 1] === 0) hdist--;
    const comb = new Uint8Array(hlit + hdist);
    comb.set(llLens.subarray(0, hlit), 0);
    comb.set(dlLens.subarray(0, hdist), hlit);
    const rle = [];
    for (let i = 0; i < comb.length; ) {
      const v = comb[i];
      let j = i + 1; while (j < comb.length && comb[j] === v) j++;
      let cnt = j - i;
      if (v === 0) {
        while (cnt >= 11) { const take = Math.min(cnt, 138); rle.push([18, 7, take - 11]); cnt -= take; }
        if (cnt >= 3) { rle.push([17, 3, cnt - 3]); cnt = 0; }
        while (cnt > 0) { rle.push([0, 0, 0]); cnt--; }
      } else {
        rle.push([v, 0, 0]); cnt--;
        while (cnt >= 3) { const take = Math.min(cnt, 6); rle.push([16, 2, take - 3]); cnt -= take; }
        while (cnt > 0) { rle.push([v, 0, 0]); cnt--; }
      }
      i = j;
    }
    const clFreq = new Uint32Array(19);
    for (const [s] of rle) clFreq[s]++;
    const clLens = defBuildCodeLengths(clFreq, 7);
    let hclen = 19; while (hclen > 4 && clLens[DEF_CL_ORDER[hclen - 1]] === 0) hclen--;
    const clCodes = defCanonicalCodes(clLens);
    const llCodes = defCanonicalCodes(llLens);
    const dlCodes = defCanonicalCodes(dlLens);
    const bwDyn = makeBw();
    bwDyn.put(1, 1); bwDyn.put(2, 2);
    bwDyn.put(hlit - 257, 5); bwDyn.put(hdist - 1, 5); bwDyn.put(hclen - 4, 4);
    for (let k = 0; k < hclen; k++) bwDyn.put(clLens[DEF_CL_ORDER[k]], 3);
    for (const [s, eb, ev] of rle) { bwDyn.put(clCodes[s], clLens[s]); if (eb) bwDyn.put(ev, eb); }
    for (let i = 0; i < tokens.length; i++) {
      const t = tokens[i];
      if (t < 256) bwDyn.put(llCodes[t], llLens[t]);
      else {
        const [ls, le, lv] = defLenToSym(t >>> 16);
        const [ds, de, dv] = defDistToSym(t & 0xFFFF);
        bwDyn.put(llCodes[ls], llLens[ls]);
        if (le) bwDyn.put(lv, le);
        bwDyn.put(dlCodes[ds], dlLens[ds]);
        if (de) bwDyn.put(dv, de);
      }
    }
    bwDyn.put(llCodes[256], llLens[256]);
    const outDyn = bwDyn.finish();

    const litC = new Uint8Array(286).fill(15);
    const dstC = new Uint8Array(30).fill(15);
    for (let i = 0; i < 286; i++) if (llLens[i] > 0) litC[i] = llLens[i];
    for (let i = 0; i < 30; i++) if (dlLens[i] > 0) dstC[i] = dlLens[i];
    return [outDyn.length < outFix.length ? outDyn : outFix, litC, dstC];
  }
  function encodeDeflateFrame(src, xorKey) {
    const prev = defBuildHashChains(src);
    const tok1 = defLz77Lazy(src, prev);
    const [enc1, litC, dstC] = defEncodeTokens(tok1);
    const tok2 = defLz77DpWithCosts(src, prev, litC, dstC);
    const [enc2] = defEncodeTokens(tok2);
    const rawDef = enc2.length < enc1.length ? enc2 : enc1;
    const out = new Uint8Array(2 + rawDef.length);
    out[0] = DEFLATE_MAGIC_0 ^ xorKey;
    out[1] = DEFLATE_MAGIC_1 ^ xorKey;
    for (let i = 0; i < rawDef.length; i++) out[2 + i] = rawDef[i] ^ xorKey;
    return out;
  }
  function decodeDeflateFrame(comp, xorKey) {
    const src = new Uint8Array(comp.length - 2);
    for (let i = 0; i < src.length; i++) src[i] = comp[2 + i] ^ xorKey;
    let pos = 0, buf = 0, nb = 0;
    const getBits = (n) => {
      while (nb < n) { if (pos >= src.length) throw new Error('Truncated Deflate'); buf |= src[pos++] << nb; nb += 8; }
      const v = buf & ((1 << n) - 1); buf >>>= n; nb -= n; return v;
    };
    const buildTree = (lens) => {
      const cnt = new Uint16Array(16);
      for (let i = 0; i < lens.length; i++) cnt[lens[i]]++;
      cnt[0] = 0;
      const offs = new Uint16Array(16);
      let sum = 0;
      for (let i = 0; i < 16; i++) { offs[i] = sum; sum += cnt[i]; }
      const sym = new Uint16Array(sum);
      for (let i = 0; i < lens.length; i++) if (lens[i] > 0) sym[offs[lens[i]]++] = i;
      return [cnt, sym];
    };
    const decSym = (cnt, sym) => {
      let code = 0, first = 0, idx = 0;
      for (let len = 1; len <= 15; len++) {
        if (nb === 0) { if (pos >= src.length) throw new Error('Truncated Deflate sym'); buf = src[pos++]; nb = 8; }
        code |= (buf & 1); buf >>>= 1; nb--;
        const c = cnt[len];
        if (code - c < first) return sym[idx + (code - first)];
        idx += c; first = (first + c) << 1; code <<= 1;
      }
      throw new Error('Bad Deflate Huffman');
    };
    const out = [];
    let bfinal = 0;
    while (!bfinal) {
      bfinal = getBits(1);
      const btype = getBits(2);
      if (btype === 0) {
        buf = 0; nb = 0;
        const len = src[pos] | (src[pos + 1] << 8); pos += 4;
        for (let k = 0; k < len; k++) out.push(src[pos++]);
        continue;
      }
      let lt, dt;
      if (btype === 1) {
        const ll = new Uint8Array(288); ll.fill(8, 0, 144); ll.fill(9, 144, 256); ll.fill(7, 256, 280); ll.fill(8, 280, 288);
        lt = buildTree(ll); dt = buildTree(new Uint8Array(32).fill(5));
      } else {
        const hlit = getBits(5) + 257, hdist = getBits(5) + 1, hclen = getBits(4) + 4;
        const cl = new Uint8Array(19);
        for (let k = 0; k < hclen; k++) cl[DEF_CL_ORDER[k]] = getBits(3);
        const ct = buildTree(cl);
        const lens = [];
        while (lens.length < hlit + hdist) {
          const s = decSym(ct[0], ct[1]);
          if (s < 16) lens.push(s);
          else if (s === 16) { const pv = lens[lens.length - 1], c = getBits(2) + 3; for (let k = 0; k < c; k++) lens.push(pv); }
          else if (s === 17) { const c = getBits(3) + 3; for (let k = 0; k < c; k++) lens.push(0); }
          else { const c = getBits(7) + 11; for (let k = 0; k < c; k++) lens.push(0); }
        }
        lt = buildTree(lens.slice(0, hlit)); dt = buildTree(lens.slice(hlit, hlit + hdist));
      }
      for (;;) {
        const s = decSym(lt[0], lt[1]);
        if (s < 256) out.push(s);
        else if (s === 256) break;
        else {
          const li = s - 257;
          let mlen = DEF_LEN_BASE[li] + (DEF_LEN_EXTRA[li] ? getBits(DEF_LEN_EXTRA[li]) : 0);
          const di = decSym(dt[0], dt[1]);
          let dist = DEF_DIST_BASE[di] + (DEF_DIST_EXTRA[di] ? getBits(DEF_DIST_EXTRA[di]) : 0);
          for (let k = 0; k < mlen; k++) out.push(out[out.length - dist]);
        }
      }
    }
    return Uint8Array.from(out);
  }
  function encodeW3Frame(raw, xorKey, enableDeflate) {
    const lz = encodeLz4HC(raw, xorKey);
    if (enableDeflate && raw.length >= 16) {
      const df = encodeDeflateFrame(raw, xorKey);
      if (df.length < lz.length) return df;
    }
    return lz;
  }

  function decodeLz4Block(comp, xorKey) {
    if (comp.length >= 3 && (comp[0] ^ xorKey) === DEFLATE_MAGIC_0 && (comp[1] ^ xorKey) === DEFLATE_MAGIC_1) {
      return decodeDeflateFrame(comp, xorKey);
    }
    const n = comp.length;
    const d = new Uint8Array(n);
    for (let i = 0; i < n; i++) d[i] = comp[i] ^ xorKey;
    const out = [];
    let i = 0;
    while (i < n) {
      const tok = d[i++];
      let lit = tok >> 4;
      if (lit === 15) {
        let b;
        do {
          if (i >= n) throw new Error('Truncated LZ4 literal length');
          b = d[i++];
          lit += b;
        } while (b === 255);
      }
      if (i + lit > n) throw new Error('Truncated LZ4 literals');
      for (let k = 0; k < lit; k++) out.push(d[i++]);
      if (i + 2 > n) {
        if (i === n) break;
        throw new Error('Trailing byte before LZ4 offset');
      }
      const off = d[i] | (d[i + 1] << 8);
      i += 2;
      let ml = tok & 15;
      if (ml === 15) {
        let b;
        do {
          if (i >= n) throw new Error('Truncated LZ4 match length');
          b = d[i++];
          ml += b;
        } while (b === 255);
      }
      ml += 4;
      if (!off || off > out.length) throw new Error(`Invalid LZ4 match offset ${off}`);
      for (let k = 0; k < ml; k++) out.push(out[out.length - off]);
    }
    return Uint8Array.from(out);
  }

  const LOSSY_MSE_LIMIT_X1000 = {
    off: 0,
    hifi: 41029,
    balanced: 103063,
    extreme: 163344,
  };

  function normalizeLossyPreset(v) {
    const s = String(v || 'off').toLowerCase();
    return s === 'hifi' || s === 'balanced' || s === 'extreme' ? s : 'off';
  }

  function lz4LenExtra(v) {
    return v < 15 ? 0 : 1 + Math.floor((v - 15) / 255);
  }

  // Exact O(n) backward-DP optimal-parse LZ4 block encoder (100% byte-identical to Rust arc2.rs)
  function encodeLz4HC(src, xorKey) {
    const n = src.length;
    const out = [];
    const emit = (litStart, litEnd, off, ml) => {
      const lit = litEnd - litStart;
      const ln = lit >= 15 ? 15 : lit;
      const mn = ml === 0 ? 0 : (ml - 4 >= 15 ? 15 : ml - 4);
      out.push((ln << 4) | mn);
      if (lit >= 15) {
        let r = lit - 15;
        while (r >= 255) { out.push(255); r -= 255; }
        out.push(r);
      }
      for (let k = litStart; k < litEnd; k++) out.push(src[k]);
      if (ml > 0) {
        out.push(off & 0xFF, (off >> 8) & 0xFF);
        if (ml - 4 >= 15) {
          let r = ml - 4 - 15;
          while (r >= 255) { out.push(255); r -= 255; }
          out.push(r);
        }
      }
    };
    if (n < 13) {
      emit(0, n, 0, 0);
      const res = Uint8Array.from(out);
      for (let k = 0; k < res.length; k++) res[k] ^= xorKey;
      return res;
    }

    const mend = n - 5;
    const lim = n - 12;
    const head = new Map();
    const bestMl = new Uint16Array(n);
    const bestOff = new Uint16Array(n);

    for (let i = 0; i < n - 3; i++) {
      const key = (src[i] | (src[i + 1] << 8) | (src[i + 2] << 16) | (src[i + 3] << 24)) >>> 0;
      let list = head.get(key);
      if (i < lim && list) {
        const start = Math.max(0, list.length - 256);
        let bml = 0, boff = 0;
        for (let q = list.length - 1; q >= start; q--) {
          const c = list[q];
          const off = i - c;
          if (off > 0xFFFF) break;
          if (bml >= 4 && src[c + bml] !== src[i + bml]) continue;
          let ml = 0;
          while (i + ml < mend && src[c + ml] === src[i + ml]) ml++;
          if (ml >= 4 && ml > bml) {
            bml = ml;
            boff = off;
            if (i + ml >= mend) break;
          }
        }
        bestMl[i] = bml > 0xFFFF ? 0xFFFF : bml;
        bestOff[i] = boff;
      }
      if (!list) { list = [i]; head.set(key, list); }
      else list.push(i);
    }

    const INF = 0x3FFFFFFF;
    const dp = new Int32Array(n + 1).fill(INF);
    const cont = new Int32Array(n + 1).fill(INF);
    const chDp = new Uint16Array(n + 1);
    const chCt = new Uint16Array(n + 1);
    dp[n] = 0;
    cont[n] = 0;

    for (let i = n - 1; i >= 0; i--) {
      let bmCost = INF, bmMl = 0;
      const mlMax = bestMl[i];
      if (mlMax >= 4 && i < lim) {
        const top = mlMax < 19 ? mlMax : 19;
        for (let ml = 4; ml <= top; ml++) {
          if (i + ml > mend) break;
          const mc = 2 + lz4LenExtra(ml - 4) + dp[i + ml];
          if (mc < bmCost) { bmCost = mc; bmMl = ml; }
        }
        if (mlMax > 20 && i + (mlMax - 1) <= mend) {
          const ml = mlMax - 1;
          const mc = 2 + lz4LenExtra(ml - 4) + dp[i + ml];
          if (mc < bmCost) { bmCost = mc; bmMl = ml; }
        }
        if (mlMax > 19 && i + mlMax <= mend) {
          const mc = 2 + lz4LenExtra(mlMax - 4) + dp[i + mlMax];
          if (mc < bmCost) { bmCost = mc; bmMl = mlMax; }
        }
      }
      const cLit = 1 + cont[i + 1];
      if (bmCost < cLit) { cont[i] = bmCost; chCt[i] = bmMl; }
      else { cont[i] = cLit; chCt[i] = 0; }
      const dM = 1 + bmCost;
      const dL = 2 + cont[i + 1];
      if (dM <= dL) { dp[i] = dM; chDp[i] = bmMl; }
      else { dp[i] = dL; chDp[i] = 0; }
    }

    let i = 0;
    while (i < n) {
      const v = chDp[i];
      if (v >= 4) {
        emit(i, i, bestOff[i], v);
        i += v;
      } else {
        const ls = i;
        i++;
        let emitted = false;
        while (i < n) {
          const cv = chCt[i];
          if (cv >= 4) {
            emit(ls, i, bestOff[i], cv);
            i += cv;
            emitted = true;
            break;
          }
          i++;
        }
        if (!emitted) emit(ls, n, 0, 0);
      }
    }

    const res = Uint8Array.from(out);
    for (let k = 0; k < res.length; k++) res[k] ^= xorKey;
    return res;
  }

  function rgb565ToRgb8Int(c) {
    const r5 = (c >> 11) & 31, g6 = (c >> 5) & 63, b5 = c & 31;
    return [(r5 << 3) | (r5 >> 2), (g6 << 2) | (g6 >> 4), (b5 << 3) | (b5 >> 2)];
  }

  function rgb8IntToRgb565(rgb) {
    const cr = rgb[0] < 0 ? 0 : (rgb[0] > 255 ? 255 : rgb[0]);
    const cg = rgb[1] < 0 ? 0 : (rgb[1] > 255 ? 255 : rgb[1]);
    const cb = rgb[2] < 0 ? 0 : (rgb[2] > 255 ? 255 : rgb[2]);
    const r5 = Math.floor((cr * 31 + 127) / 255);
    const g6 = Math.floor((cg * 63 + 127) / 255);
    const b5 = Math.floor((cb * 31 + 127) / 255);
    return (r5 << 11) | (g6 << 5) | b5;
  }

  function percDist2(a, b) {
    const dr = a[0] - b[0], dg = a[1] - b[1], db = a[2] - b[2];
    return 2 * dr * dr + 4 * dg * dg + 3 * db * db;
  }

  function rgbSse3(a, b) {
    const dr = a[0] - b[0], dg = a[1] - b[1], db = a[2] - b[2];
    return dr * dr + dg * dg + db * db;
  }

  function weightedKmeansInt(palRgb, weights, k, iters) {
    const pts = [], wts = [];
    const c0u16 = rgb8IntToRgb565(palRgb[0]);
    for (let idx = 1; idx < palRgb.length; idx++) {
      if (weights[idx] > 0) { pts.push(palRgb[idx]); wts.push(weights[idx]); }
    }
    const kRem = Math.max(0, k - 1);
    if (pts.length <= kRem) {
      const out = new Uint16Array(k);
      out[0] = c0u16;
      for (let i = 0; i < pts.length; i++) out[i + 1] = rgb8IntToRgb565(pts[i]);
      return out;
    }
    const centers = [];
    let bestIdx = 0, bestW = 0;
    for (let idx = 0; idx < wts.length; idx++) {
      if (wts[idx] > bestW) { bestW = wts[idx]; bestIdx = idx; }
    }
    centers.push([pts[bestIdx][0], pts[bestIdx][1], pts[bestIdx][2]]);

    for (let ci = 1; ci < kRem; ci++) {
      let farIdx = 0;
      let farScore = 0n;
      for (let idx = 0; idx < pts.length; idx++) {
        let minD2 = 0x7FFFFFFF;
        for (let j = 0; j < centers.length; j++) {
          const d2 = percDist2(pts[idx], centers[j]);
          if (d2 < minD2) minD2 = d2;
        }
        const score = BigInt(minD2) * BigInt(wts[idx]);
        if (score > farScore) { farScore = score; farIdx = idx; }
      }
      centers.push([pts[farIdx][0], pts[farIdx][1], pts[farIdx][2]]);
    }

    const assign = new Int32Array(pts.length);
    for (let it = 0; it < iters; it++) {
      for (let idx = 0; idx < pts.length; idx++) {
        let bestJ = 0, bestD2 = 0x7FFFFFFF;
        for (let j = 0; j < centers.length; j++) {
          const d2 = percDist2(pts[idx], centers[j]);
          if (d2 < bestD2) { bestD2 = d2; bestJ = j; }
        }
        assign[idx] = bestJ;
      }
      let moved = false;
      for (let j = 0; j < kRem; j++) {
        let sr = 0, sg = 0, sb = 0, sw = 0;
        for (let idx = 0; idx < pts.length; idx++) {
          if (assign[idx] === j) {
            const w = wts[idx];
            sr += pts[idx][0] * w;
            sg += pts[idx][1] * w;
            sb += pts[idx][2] * w;
            sw += w;
          }
        }
        if (sw > 0) {
          const half = Math.floor(sw / 2);
          const nr = Math.floor((sr + half) / sw);
          const ng = Math.floor((sg + half) / sw);
          const nb = Math.floor((sb + half) / sw);
          if (nr !== centers[j][0] || ng !== centers[j][1] || nb !== centers[j][2]) {
            centers[j][0] = nr; centers[j][1] = ng; centers[j][2] = nb;
            moved = true;
          }
        }
      }
      if (!moved) break;
    }

    const out = new Uint16Array(k);
    out[0] = c0u16;
    for (let j = 0; j < centers.length; j++) out[j + 1] = rgb8IntToRgb565(centers[j]);
    return out;
  }

  function repackLz4Frames(blob, newB5, newPalU16, rawFrames, enableDeflate) {
    const fr = rawFrames.length;
    const ftblSz = fr * 8;
    const origDoff = rd32(blob, 20);
    const newDoff = newPalU16 ? 24 + newPalU16.length * 2 : origDoff;

    const ftbl = new Uint8Array(ftblSz);
    const chunks = [];
    let payLen = 0;
    const seen = new BytesMap();

    for (let f = 0; f < fr; f++) {
      const enc = encodeW3Frame(rawFrames[f], 0x53, enableDeflate);
      const hit = seen.get(enc);
      if (hit) {
        wr32(ftbl, f * 8, hit[0]);
        wr32(ftbl, f * 8 + 4, hit[1]);
      } else {
        const rel = ftblSz + payLen;
        const pad = (4 - (enc.length & 3)) & 3;
        const aligned = enc.length + pad;
        const padded = new Uint8Array(aligned);
        padded.set(enc);
        chunks.push(padded);
        payLen += aligned;
        seen.set(enc, [rel, enc.length]);
        wr32(ftbl, f * 8, rel);
        wr32(ftbl, f * 8 + 4, enc.length);
      }
    }

    const rawTotal = newDoff + ftblSz + payLen;
    const szHdr = (rawTotal + 3) & ~3;
    const out = new Uint8Array(szHdr);
    if (newPalU16) {
      out.set(blob.subarray(0, 24), 0);
      wr32(out, 20, newDoff);
      for (let k = 0; k < newPalU16.length; k++) wr16(out, 24 + k * 2, newPalU16[k]);
    } else {
      out.set(blob.subarray(0, origDoff), 0);
    }
    wr32(out, 0, szHdr);
    out[4] = (blob[4] & ~0x20) | 0x08;
    out[5] = newB5;
    out.set(ftbl, newDoff);
    let pos = newDoff + ftblSz;
    for (const c of chunks) { out.set(c, pos); pos += c.length; }
    return out;
  }

  function reencodeLz4SpriteOpt(blob, enableDeflate) {
    if (blob.length < 24 || (blob[4] & 0x08) === 0) return blob;
    const fr = rd16(blob, 6);
    const datOff = rd32(blob, 20);
    if (datOff + fr * 8 > blob.length || fr === 0) return blob;
    const raws = new Array(fr);
    const cache = new Map();
    for (let f = 0; f < fr; f++) {
      const foffRaw = rd32(blob, datOff + f * 8);
      if ((foffRaw & 0x80000000) !== 0) return blob;
      const foff = foffRaw, flen = rd32(blob, datOff + f * 8 + 4);
      if (datOff + foff + flen > blob.length) return blob;
      const key = `${foff}:${flen}`;
      let raw = cache.get(key);
      if (!raw) {
        raw = decodeLz4Block(blob.subarray(datOff + foff, datOff + foff + flen), 0x53);
        cache.set(key, raw);
      }
      raws[f] = raw;
    }
    const cand = repackLz4Frames(blob, blob[5], null, raws, enableDeflate);
    return cand.length < blob.length ? cand : blob;
  }

  function tryLosslessBitdepthDrop(blob, enableDeflate) {
    if (blob.length < 24 || (blob[4] & 0x08) === 0) return blob;
    const b5 = blob[5];
    if (b5 !== 2 && b5 !== 3) return blob;
    const fr = rd16(blob, 6);
    const datOff = rd32(blob, 20);
    const expectedPal = b5 === 3 ? 256 : 16;
    if (datOff !== 24 + expectedPal * 2 || datOff + fr * 8 > blob.length || fr === 0) return blob;
    const palU16 = new Uint16Array(expectedPal);
    for (let k = 0; k < expectedPal; k++) palU16[k] = rd16(blob, 24 + k * 2);
    const raws = new Array(fr);
    for (let f = 0; f < fr; f++) {
      const foffRaw = rd32(blob, datOff + f * 8);
      if ((foffRaw & 0x80000000) !== 0) return blob;
      const foff = foffRaw, flen = rd32(blob, datOff + f * 8 + 4);
      if (datOff + foff + flen > blob.length) return blob;
      raws[f] = decodeLz4Block(blob.subarray(datOff + foff, datOff + foff + flen), 0x53);
    }

    if (b5 === 3) {
      const used = new Uint8Array(256);
      let ucnt = 0;
      for (let f = 0; f < fr; f++) {
        const r = raws[f];
        for (let i = 0; i < r.length; i++) {
          const v = r[i];
          if (!used[v]) { used[v] = 1; if (++ucnt > 16) return blob; }
        }
      }
      const usedS = [0];
      for (let c = 1; c < 256; c++) if (used[c]) usedS.push(c);
      if (usedS.length > 16) return blob;
      const cmap = new Uint8Array(256);
      const npal = new Uint16Array(16);
      for (let i = 0; i < usedS.length; i++) { cmap[usedS[i]] = i; npal[i] = palU16[usedS[i]]; }
      const nraws = new Array(fr);
      for (let f = 0; f < fr; f++) {
        const r = raws[f];
        const packed = new Uint8Array((r.length + 1) >> 1);
        for (let i = 0, p = 0; i < r.length; i += 2, p++) {
          const lo = cmap[r[i]];
          const hi = i + 1 < r.length ? cmap[r[i + 1]] : 0;
          packed[p] = lo | (hi << 4);
        }
        nraws[f] = packed;
      }
      const cand = repackLz4Frames(blob, 2, npal, nraws, enableDeflate);
      return cand.length < blob.length ? cand : blob;
    }

    // b5 === 2 (4bpp -> 2bpp)
    const used = new Uint8Array(16);
    let ucnt = 0;
    for (let f = 0; f < fr; f++) {
      const r = raws[f];
      for (let i = 0; i < r.length; i++) {
        const lo = r[i] & 0xF, hi = r[i] >> 4;
        if (!used[lo]) { used[lo] = 1; ucnt++; }
        if (!used[hi]) { used[hi] = 1; ucnt++; }
        if (ucnt > 4) return blob;
      }
    }
    const usedS = [0];
    for (let c = 1; c < 16; c++) if (used[c]) usedS.push(c);
    if (usedS.length > 4) return blob;
    const cmap = new Uint8Array(16);
    const npal = new Uint16Array(4);
    for (let i = 0; i < usedS.length; i++) { cmap[usedS[i]] = i; npal[i] = palU16[usedS[i]]; }
    const nraws = new Array(fr);
    for (let f = 0; f < fr; f++) {
      const r = raws[f];
      const packed = new Uint8Array(r.length >> 1);
      for (let i = 0, p = 0; i + 1 < r.length; i += 2, p++) {
        const p0 = cmap[r[i] & 0xF], p1 = cmap[r[i] >> 4];
        const p2 = cmap[r[i + 1] & 0xF], p3 = cmap[r[i + 1] >> 4];
        packed[p] = p0 | (p1 << 2) | (p2 << 4) | (p3 << 6);
      }
      nraws[f] = packed;
    }
    const cand = repackLz4Frames(blob, 1, npal, nraws, enableDeflate);
    return cand.length < blob.length ? cand : blob;
  }

  function tryRdLossySprite(blob, preset, enableDeflate) {
    const mseLimit = LOSSY_MSE_LIMIT_X1000[preset] || 0;
    if (!mseLimit || blob.length < 24 || (blob[4] & 0x08) === 0) return blob;
    const b5 = blob[5];
    if (b5 !== 2 && b5 !== 3) return blob;
    if (b5 === 3 && blob.length <= 4096) return blob;
    const fr = rd16(blob, 6);
    const datOff = rd32(blob, 20);
    const expectedPal = b5 === 3 ? 256 : 16;
    if (datOff !== 24 + expectedPal * 2 || datOff + fr * 8 > blob.length || fr === 0) return blob;

    const palRgb = new Array(expectedPal);
    for (let k = 0; k < expectedPal; k++) palRgb[k] = rgb565ToRgb8Int(rd16(blob, 24 + k * 2));

    const raws = new Array(fr);
    const hist = new Array(expectedPal).fill(0);
    let totalPx = 0;
    for (let f = 0; f < fr; f++) {
      const foffRaw = rd32(blob, datOff + f * 8);
      if ((foffRaw & 0x80000000) !== 0) return blob;
      const foff = foffRaw, flen = rd32(blob, datOff + f * 8 + 4);
      if (datOff + foff + flen > blob.length) return blob;
      const raw = decodeLz4Block(blob.subarray(datOff + foff, datOff + foff + flen), 0x53);
      if (b5 === 3) {
        for (let i = 0; i < raw.length; i++) hist[raw[i]]++;
        totalPx += raw.length;
      } else {
        for (let i = 0; i < raw.length; i++) {
          hist[raw[i] & 0xF]++;
          hist[raw[i] >> 4]++;
        }
        totalPx += raw.length * 2;
      }
      raws[f] = raw;
    }

    const pxChannels = BigInt(totalPx * 3);
    const limitBig = BigInt(mseLimit);
    const cands = b5 === 3
      ? [[16, 2], [24, 3], [32, 3], [48, 3], [64, 3], [96, 3]]
      : [[4, 1], [6, 2], [8, 2], [10, 2], [12, 2]];
    const iters = b5 === 3 ? 10 : 6;

    let best = blob;
    for (const [k, nb5] of cands) {
      const npalK = weightedKmeansInt(palRgb, hist, k, iters);
      const npalRgb = new Array(npalK.length);
      for (let j = 0; j < npalK.length; j++) npalRgb[j] = rgb565ToRgb8Int(npalK[j]);
      const lut = new Uint8Array(expectedPal);
      let sse = 0n;
      for (let idx = 1; idx < expectedPal; idx++) {
        if (!hist[idx]) continue;
        // Solid pixels cannot use the transparent palette slot.
        let bestJ = 1, bestD2 = 0x7FFFFFFF;
        for (let j = 1; j < npalRgb.length; j++) {
          const d2 = percDist2(palRgb[idx], npalRgb[j]);
          if (d2 < bestD2) { bestD2 = d2; bestJ = j; }
        }
        lut[idx] = bestJ;
        sse += BigInt(hist[idx]) * BigInt(rgbSse3(palRgb[idx], npalRgb[bestJ]));
      }
      if (sse * 1000n > pxChannels * limitBig) continue;

      const targetPalLen = nb5 === 1 ? 4 : (nb5 === 2 ? 16 : 256);
      const npalFull = new Uint16Array(targetPalLen);
      npalFull.set(npalK, 0);

      const nraws = new Array(fr);
      if (b5 === 3 && nb5 === 3) {
        for (let f = 0; f < fr; f++) {
          const r = raws[f], out = new Uint8Array(r.length);
          for (let i = 0; i < r.length; i++) out[i] = lut[r[i]];
          nraws[f] = out;
        }
      } else if (b5 === 3 && nb5 === 2) {
        for (let f = 0; f < fr; f++) {
          const r = raws[f], out = new Uint8Array((r.length + 1) >> 1);
          for (let i = 0, p = 0; i < r.length; i += 2, p++) {
            const lo = lut[r[i]], hi = i + 1 < r.length ? lut[r[i + 1]] : 0;
            out[p] = lo | (hi << 4);
          }
          nraws[f] = out;
        }
      } else if (b5 === 2 && nb5 === 2) {
        for (let f = 0; f < fr; f++) {
          const r = raws[f], out = new Uint8Array(r.length);
          for (let i = 0; i < r.length; i++) out[i] = lut[r[i] & 0xF] | (lut[r[i] >> 4] << 4);
          nraws[f] = out;
        }
      } else {
        for (let f = 0; f < fr; f++) {
          const r = raws[f], out = new Uint8Array(r.length >> 1);
          for (let i = 0, p = 0; i + 1 < r.length; i += 2, p++) {
            const p0 = lut[r[i] & 0xF], p1 = lut[r[i] >> 4];
            const p2 = lut[r[i + 1] & 0xF], p3 = lut[r[i + 1] >> 4];
            out[p] = p0 | (p1 << 2) | (p2 << 4) | (p3 << 6);
          }
          nraws[f] = out;
        }
      }
      const cand = repackLz4Frames(blob, nb5, npalFull, nraws, enableDeflate);
      if (cand.length < best.length) best = cand;
    }
    return best;
  }

  // Layer type 1 is eyes. Frame table 18 selects spans of composite layers in table 15.
  function detectCharacterGroups(sec0, sec1, offs, nextMap) {
    const tables = parseSec0Subtables(sec0);
    const layerTable = tables[15], frameTable = tables[18];
    const invalid = () => new Error('Invalid composite layer or frame table.');
    if (!layerTable || !frameTable || layerTable.length % 2 || frameTable.length % 4) throw invalid();

    const layers = [];
    for (let i = 0; i < layerTable.length;) {
      const mask = rd16(layerTable, i);
      i += 2;
      if (mask & 0xF800) throw invalid();
      let type = 0, sid = -1;
      for (let field = 0; field <= 10; field++) {
        if (!(mask & (1 << field))) continue;
        if (i + 2 > layerTable.length) throw invalid();
        if (field === 9) type = rd16(layerTable, i);
        else if (field === 10) sid = rd16(layerTable, i);
        i += 2;
      }
      layers.push({ type, sid: sid < offs.length ? sid : -1 });
    }

    const charSids = new Set(), eyeSids = new Set();
    for (let i = 0; i < frameTable.length; i += 4) {
      const start = rd16(frameTable, i), end = start + rd16(frameTable, i + 2);
      if (start === 0xFFFF || end > layers.length) continue;
      for (let j = start; j < end; j++) {
        const eye = layers[j];
        if (eye.type !== 1 || eye.sid < 0) continue;
        eyeSids.add(eye.sid);
        charSids.add(eye.sid);
        const body = j > start ? layers[j - 1] : null;
        const mouth = j + 1 < end ? layers[j + 1] : null;
        if (body?.type === 0 && body.sid >= 0) charSids.add(body.sid);
        if (mouth?.type === 15 && mouth.sid >= 0) charSids.add(mouth.sid);
      }
    }
    if (!eyeSids.size) throw invalid();

    const group = [
      [64, 64, 20], [64, 32, 20], [64, 32, 18],
      [32, 32, 24], [32, 16, 14], [32, 16, 14],
    ];
    for (let i = 0; i + 6 <= offs.length; i++) {
      const matches = (k, [w, h, frames]) => {
        const o = offs[i + k];
        return nextMap.get(o) - o >= 24 && sec1[o + 5] <= 3 &&
          sec1[o + 8] === w && sec1[o + 9] === h && rd16(sec1, o + 6) === frames;
      };
      const facesMatch = [1, 2, 4, 5].every((k) => matches(k, group[k]));
      const bodiesMatch = (matches(0, group[0]) && matches(3, group[3])) ||
        (matches(0, [32, 32, 5]) && matches(3, [64, 64, 5]));
      if (facesMatch && bodiesMatch) {
        for (let k = 0; k < 6; k++) charSids.add(i + k);
        eyeSids.add(i + 1);
        eyeSids.add(i + 4);
      }
    }
    return { charSids, eyeSids };
  }

  function collectFontFrames(sids, fontKeepSets) {
    if (!sids.every((sid) => fontKeepSets.has(sid))) return null;
    const union = new Set();
    for (const sid of sids) {
      for (const frame of fontKeepSets.get(sid)) union.add(frame);
    }
    return union;
  }

  function checkFidelityArchive(sec1, offs, nextMap, charSids) {
    for (const sid of charSids) {
      const off = offs[sid];
      if (nextMap.get(off) - off >= 5 && (sec1[off + 4] & 0x08) !== 0) {
        throw new Error('Connection Fidelity requires a stock dump. The input contains LZ4 character sprites.');
      }
    }
  }

  function dedupLz4Sprite(blob) {
    if (blob.length < 24 || (blob[4] & 0x08) === 0) return blob;
    const fr = rd16(blob, 6);
    const datOff = rd32(blob, 20);
    const ftblSz = fr * 8;
    if (datOff + ftblSz > blob.length || fr === 0) return blob;

    const ftbl = new Uint8Array(ftblSz);
    const chunks = [];
    let payLen = 0;
    const seen = new BytesMap();

    for (let f = 0; f < fr; f++) {
      const foffRaw = rd32(blob, datOff + f * 8);
      if ((foffRaw & 0x80000000) !== 0) return blob;
      const foff = foffRaw;
      const flen = rd32(blob, datOff + f * 8 + 4);
      if (datOff + foff + flen > blob.length) return blob;
      const slice = blob.subarray(datOff + foff, datOff + foff + flen);
      const hit = seen.get(slice);
      if (hit) {
        wr32(ftbl, f * 8, hit[0]);
        wr32(ftbl, f * 8 + 4, hit[1]);
      } else {
        const rel = ftblSz + payLen;
        const pad = (4 - (flen & 3)) & 3;
        const aligned = flen + pad;
        const padded = new Uint8Array(aligned);
        padded.set(slice);
        chunks.push(padded);
        payLen += aligned;
        seen.set(slice, [rel, flen]);
        wr32(ftbl, f * 8, rel);
        wr32(ftbl, f * 8 + 4, flen);
      }
    }

    const rawTotal = datOff + ftblSz + payLen;
    const szHdr = (rawTotal + 3) & ~3;
    if (szHdr >= blob.length) return blob;
    const out = new Uint8Array(szHdr);
    out.set(blob.subarray(0, datOff), 0);
    wr32(out, 0, szHdr);
    out.set(ftbl, datOff);
    let pos = datOff + ftblSz;
    for (const c of chunks) { out.set(c, pos); pos += c.length; }
    return out;
  }

  function optimizeSpriteToLz4(blob, enableDeflate) {
    if (blob.length < 24) return blob;
    const b4 = blob[4];
    if ((b4 & 0x08) !== 0 || (b4 & 0x20) === 0) return blob;
    const b5 = blob[5];
    if (b5 > 3) return blob;
    const fr = rd16(blob, 6);
    const w = blob[8], h = blob[9];
    const datOff = rd32(blob, 20);
    const bpp = 1 << b5;
    const stride = Math.ceil((w * h * bpp) / 8);
    const ftblSz = fr * 8;
    if (datOff + ftblSz > blob.length || fr === 0 || stride === 0 || stride > 0x4000) return blob;

    const ftbl = new Uint8Array(ftblSz);
    const chunks = [];
    let payLen = 0;
    const seen = new BytesMap();

    for (let f = 0; f < fr; f++) {
      const foffRaw = rd32(blob, datOff + f * 8);
      if ((foffRaw & 0x80000000) !== 0) return blob;
      const foff = foffRaw;
      const flen = rd32(blob, datOff + f * 8 + 4);
      if (datOff + foff + flen > blob.length) return blob;
      const origComp = blob.subarray(datOff + foff, datOff + foff + flen);
      const raw = decodeRle8(origComp, stride, 0x53);
      const enc = encodeW3Frame(raw, 0x53, enableDeflate);
      const hit = seen.get(enc);
      if (hit) {
        wr32(ftbl, f * 8, hit[0]);
        wr32(ftbl, f * 8 + 4, hit[1]);
      } else {
        const rel = ftblSz + payLen;
        const pad = (4 - (enc.length & 3)) & 3;
        const aligned = enc.length + pad;
        const padded = new Uint8Array(aligned);
        padded.set(enc);
        chunks.push(padded);
        payLen += aligned;
        seen.set(enc, [rel, enc.length]);
        wr32(ftbl, f * 8, rel);
        wr32(ftbl, f * 8 + 4, enc.length);
      }
    }

    const rawTotal = datOff + ftblSz + payLen;
    const szHdr = (rawTotal + 3) & ~3;
    if (szHdr >= blob.length) return blob;
    const out = new Uint8Array(szHdr);
    out.set(blob.subarray(0, datOff), 0);
    wr32(out, 0, szHdr);
    out[4] = (b4 & ~0x20) | 0x08;
    out.set(ftbl, datOff);
    let pos = datOff + ftblSz;
    for (const c of chunks) { out.set(c, pos); pos += c.length; }
    return out;
  }

  function readSpriteOffsets(sec1) {
    const firstOff = rd32(sec1, 0);
    if (!firstOff || firstOff % 4 || firstOff > sec1.length) throw new Error('Invalid sprite offset table.');
    const offs = new Uint32Array(firstOff / 4);
    for (let i = 0; i < offs.length; i++) {
      const off = rd32(sec1, i * 4);
      if (off < firstOff || off >= sec1.length) throw new Error('Sprite offset outside image data.');
      offs[i] = off;
    }
    return offs;
  }

  function groupSpriteIdsByOffset(offs) {
    const groups = new Map();
    for (let sid = 0; sid < offs.length; sid++) {
      const off = offs[sid];
      if (!groups.has(off)) groups.set(off, []);
      groups.get(off).push(sid);
    }
    return groups;
  }

  function compactSec1(sec0, sec1, enableRleDedup, enableWave3Lz4Chars, enableDeflateSprites, lossyPreset, fontKeepSets, staticOnly) {
    const offs = readSpriteOffsets(sec1);
    const nSpr = offs.length;
    const firstOff = nSpr * 4;
    const offToSids = groupSpriteIdsByOffset(offs);
    const sortedUniq = [...offToSids.keys()].sort((a, b) => a - b);
    const nextMap = new Map();
    for (let i = 0; i < sortedUniq.length; i++) {
      nextMap.set(sortedUniq[i], i + 1 < sortedUniq.length ? sortedUniq[i + 1] : sec1.length);
    }

    const sec1HasLz4 = sortedUniq.some((o) => (nextMap.get(o) - o) >= 5 && (sec1[o + 4] & 0x08) !== 0);
    const { charSids } = detectCharacterGroups(sec0, sec1, offs, nextMap);
    const effLossy = enableRleDedup ? normalizeLossyPreset(lossyPreset) : 'off';
    if ((enableRleDedup || fontKeepSets.size) && !enableWave3Lz4Chars) checkFidelityArchive(sec1, offs, nextMap, charSids);
    if (!enableRleDedup && !fontKeepSets.size) {
      return { sec1, stats: { sprite_count: nSpr, dedup_bytes_saved: 0, rle_bytes_saved: 0, lz4_bytes_saved: 0, font_pruned_bytes: 0, bitdrop_bytes_saved: 0, lossy_bytes_saved: 0 } };
    }

    const newBlobs = [];
    const origOffToNewOff = new Map();
    const blobDedup = new BytesMap();
    let curOff = firstOff;
    let dedupBytesSaved = 0, rleBytesSaved = 0, lz4BytesSaved = 0, fontPrunedBytes = 0, bitdropBytesSaved = 0, lossyBytesSaved = 0;

    for (const origOff of sortedUniq) {
      const origEnd = nextMap.get(origOff);
      let working = sec1.subarray(origOff, origEnd);
      const sids = offToSids.get(origOff);
      const isChar = sids.some((sid) => charSids.has(sid));
      const keep = isChar ? null : collectFontFrames(sids, fontKeepSets);
      const isFont = !isChar && (Boolean(keep) || (working.length >= 24 && rd16(working, 6) > 200));
      const preserve = isChar && !enableWave3Lz4Chars;
      if (keep) {
        const pruned = pruneFontSpriteFrames(working, keep);
        if (pruned.length < working.length) {
          fontPrunedBytes += working.length - pruned.length;
          working = pruned;
        }
      }

      if (enableRleDedup && !preserve) {
        const isW3 = working.length >= 5 && (working[4] & 0x08) !== 0;
        if (isW3) {
          const d = dedupLz4Sprite(working);
          const opt = !isFont ? reencodeLz4SpriteOpt(d, false) : d;
          const chosen = opt.length < d.length ? opt : d;
          if (chosen.length < working.length) {
            lz4BytesSaved += working.length - chosen.length;
            working = chosen;
          }
        } else if (working.length >= 5 && (working[4] & 0x20) !== 0) {
          const rleOpt = optimizeStandardSprite(working);
          const best = rleOpt.length < working.length ? rleOpt : working;
          const rleGain = working.length - best.length;
          if (sec1HasLz4 && (!isChar || enableWave3Lz4Chars)) {
            const lz4Opt = optimizeSpriteToLz4(working, false);
            if (lz4Opt.length < best.length) {
              lz4BytesSaved += best.length - lz4Opt.length;
              rleBytesSaved += rleGain;
              working = lz4Opt;
            } else {
              rleBytesSaved += rleGain;
              working = best;
            }
          } else {
            rleBytesSaved += rleGain;
            working = best;
          }
        }

        if (sec1HasLz4 && !isChar && !isFont && working.length >= 24 && (working[4] & 0x08) !== 0) {
          const bd = tryLosslessBitdepthDrop(working, false);
          if (bd.length < working.length) {
            bitdropBytesSaved += working.length - bd.length;
            working = bd;
          }
          if (effLossy !== 'off') {
            const lo = tryRdLossySprite(working, effLossy, false);
            if (lo.length < working.length) {
              lossyBytesSaved += working.length - lo.length;
              working = lo;
            }
          }
        }

        if (enableDeflateSprites && sec1HasLz4 && working.length >= 24 && (working[4] & 0x08) !== 0 &&
            (!staticOnly || (!isChar && !isFont && rd16(working, 6) === 1))) {
          const df = reencodeLz4SpriteOpt(working, true);
          if (df.length < working.length) {
            lz4BytesSaved += working.length - df.length;
            working = df;
          }
        }
      }
      const aligned = (working.length + 3) & ~3;
      if (!preserve && aligned !== working.length) {
        const p = new Uint8Array(aligned);
        p.set(working);
        working = p;
      }
      if (enableRleDedup) {
        const existing = blobDedup.get(working);
        if (existing !== undefined) {
          dedupBytesSaved += working.length;
          origOffToNewOff.set(origOff, existing);
          continue;
        }
        blobDedup.set(working, curOff);
      }
      origOffToNewOff.set(origOff, curOff);
      curOff += working.length;
      newBlobs.push(working);
    }

    const out = new Uint8Array(curOff);
    for (let i = 0; i < nSpr; i++) wr32(out, i * 4, origOffToNewOff.get(offs[i]));
    let pos = firstOff;
    for (const b of newBlobs) { out.set(b, pos); pos += b.length; }
    return {
      sec1: out,
      stats: {
        sprite_count: nSpr,
        dedup_bytes_saved: dedupBytesSaved,
        rle_bytes_saved: rleBytesSaved,
        lz4_bytes_saved: lz4BytesSaved,
        font_pruned_bytes: fontPrunedBytes,
        bitdrop_bytes_saved: bitdropBytesSaved,
        lossy_bytes_saved: lossyBytesSaved,
      },
    };
  }

  /* ---- ARMv7-M Thumb-2 Signature Resolver (Exact Mirror of signatures.rs) ---- */
  function decodeT32Branch(xip, va) {
    const off = (va - XIP_VA_BASE) >>> 0;
    if (off + 4 > xip.length) return null;
    const hw1 = rd16(xip, off), hw2 = rd16(xip, off + 2);
    if ((hw1 & 0xF800) !== 0xF000 || (hw2 & 0x9000) !== 0x9000) return null;
    const s = (hw1 >> 10) & 1, imm10 = hw1 & 0x3FF, j1 = (hw2 >> 13) & 1, j2 = (hw2 >> 11) & 1, imm11 = hw2 & 0x7FF;
    const i1 = 1 - (j1 ^ s), i2 = 1 - (j2 ^ s);
    let imm = (s << 24) | (i1 << 23) | (i2 << 22) | (imm10 << 12) | (imm11 << 1);
    if (s) imm -= (1 << 25);
    return (va + 4 + imm) >>> 0;
  }

  function decodeT32Bl(xip, va) {
    const off = (va - XIP_VA_BASE) >>> 0;
    if (off + 4 > xip.length) return null;
    const hw1 = rd16(xip, off), hw2 = rd16(xip, off + 2);
    if ((hw1 & 0xF800) !== 0xF000 || (hw2 & 0xD000) !== 0xD000) return null;
    return decodeT32Branch(xip, va);
  }

  function decodeMovwMovt(xip, va) {
    const off = (va - XIP_VA_BASE) >>> 0;
    if (off + 8 > xip.length) return null;
    const h1 = rd16(xip, off), h2 = rd16(xip, off + 2);
    if ((h1 & 0xFBF0) !== 0xF240 || (h2 & 0x8000) !== 0) return null;
    const rd = (h2 >> 8) & 0xF;
    const lo = ((h1 & 0xF) << 12) | (((h1 >> 10) & 1) << 11) | (((h2 >> 12) & 7) << 8) | (h2 & 0xFF);
    for (const d of [4, 6, 8]) {
      if (off + d + 4 > xip.length) break;
      const t1 = rd16(xip, off + d), t2 = rd16(xip, off + d + 2);
      if ((t1 & 0xFBF0) === 0xF2C0 && (t2 & 0x8000) === 0 && ((t2 >> 8) & 0xF) === rd) {
        const hi = ((t1 & 0xF) << 12) | (((t1 >> 10) & 1) << 11) | (((t2 >> 12) & 7) << 8) | (t2 & 0xFF);
        return ((hi << 16) | lo) >>> 0;
      }
    }
    return null;
  }

  function findMovwMovtSram(xip, startVa, len) {
    const out = [];
    const base = (startVa - XIP_VA_BASE) >>> 0;
    for (let rel = 0; rel + 8 <= len && base + rel + 8 <= xip.length; rel += 2) {
      const v = decodeMovwMovt(xip, (startVa + rel) >>> 0);
      if (v !== null && v >= 0x18000000 && v < 0x18030000) out.push(v);
    }
    return out;
  }

  function findBlsInRange(xip, startVa, len) {
    const out = [];
    const base = (startVa - XIP_VA_BASE) >>> 0;
    for (let rel = 0; rel + 4 <= len && base + rel + 4 <= xip.length; rel += 2) {
      const va = (startVa + rel) >>> 0;
      const tgt = decodeT32Bl(xip, va);
      if (tgt !== null && tgt >= XIP_VA_BASE && tgt < XIP_VA_BASE + 0xF0000) out.push([va, tgt]);
    }
    return out;
  }

  function idleTimeoutSite(xip) {
    const hits = findExact(xip, [0xC8, 0x20, 0x08, 0x82, 0x4F, 0xF4, 0x16, 0x70, 0xC8, 0x81]);
    const off = hits[0] - XIP_VA_BASE - 0x40;
    return hits.length === 1 && off >= 0 && rd32(xip, off) === 0xbd80b006 ? hits[0] : null;
  }

  function findExact(buf, pat, baseVa = XIP_VA_BASE) {
    const out = [];
    const n = pat.length;
    if (!n || n > buf.length) return out;
    const p0 = pat[0];
    let i = 0;
    while (i + n <= buf.length) {
      if (buf[i] === p0) {
        let ok = true;
        for (let j = 1; j < n; j++) { if (buf[i + j] !== pat[j]) { ok = false; break; } }
        if (ok) { out.push((baseVa + i) >>> 0); i += 2; continue; }
      }
      i += 1;
    }
    return out;
  }

  function findMasked(xip, pat, mask) {
    const out = [];
    const n = pat.length;
    for (let i = 0; i + n <= xip.length; i += 2) {
      let ok = true;
      for (let j = 0; j < n; j++) {
        if ((xip[i + j] & mask[j]) !== (pat[j] & mask[j])) { ok = false; break; }
      }
      if (ok) out.push((XIP_VA_BASE + i) >>> 0);
    }
    return out;
  }

  function findMovwMovtRefs(xip, target) {
    const lo = target & 0xFFFF, hi = (target >>> 16) & 0xFFFF;
    const out = [];
    for (let off = 0; off + 8 <= xip.length; off += 2) {
      const h1 = rd16(xip, off), h2 = rd16(xip, off + 2);
      if ((h1 & 0xFBF0) !== 0xF240 || (h2 & 0x8000) !== 0) continue;
      const immLo = ((h1 & 0xF) << 12) | (((h1 >> 10) & 1) << 11) | (((h2 >> 12) & 7) << 8) | (h2 & 0xFF);
      if (immLo !== lo) continue;
      const rd = (h2 >> 8) & 0xF;
      for (const d of [4, 6, 8]) {
        if (off + d + 4 > xip.length) break;
        const t1 = rd16(xip, off + d), t2 = rd16(xip, off + d + 2);
        if ((t1 & 0xFBF0) === 0xF2C0 && (t2 & 0x8000) === 0 && ((t2 >> 8) & 0xF) === rd) {
          const immHi = ((t1 & 0xF) << 12) | (((t1 >> 10) & 1) << 11) | (((t2 >> 12) & 7) << 8) | (t2 & 0xFF);
          if (immHi === hi) { out.push((XIP_VA_BASE + off) >>> 0); break; }
        }
      }
    }
    return out;
  }

  function findSramLdrbTarget(xip, startVa, len) {
    const base = (startVa - XIP_VA_BASE) >>> 0;
    for (let rel = 0; rel + 12 <= len && base + rel + 12 <= xip.length; rel += 2) {
      const va = (startVa + rel) >>> 0;
      const sram = decodeMovwMovt(xip, va);
      if (sram !== null && sram >= 0x18000000 && sram < 0x18030000) {
        const rd = (rd16(xip, base + rel + 2) >> 8) & 0xF;
        for (const d of [8, 10, 12, 14]) {
          if (base + rel + d + 4 > xip.length) break;
          const lw1 = rd16(xip, base + rel + d), lw2 = rd16(xip, base + rel + d + 2);
          if ((lw1 & 0xFFF0) === (0xF890 | rd)) {
            return (sram + (lw2 & 0xFFF)) >>> 0;
          }
        }
      }
    }
    return null;
  }

  function resolveQolSymbols(xip, saveBase, fnSfxPlay) {
    const strBytes = (s) => Array.from(s, (ch) => ch.charCodeAt(0)).concat([0]);
    const batStrVa = findExact(xip, strBytes('Battery %3d.%02dV\r\n'))[0];
    if (!batStrVa) throw new Error('Signature not found: fn_batt_get');
    const batRef = findMovwMovtRefs(xip, batStrVa)[0];
    const fn_batt_get = findBlsInRange(xip, batRef - 0x40, 0x40).slice(-1)[0][1];

    const fnRawSfx = (findBlsInRange(xip, fnSfxPlay, 0x34)[0] || [0, fnSfxPlay])[1];
    const alert_sfx_sites = [];
    for (const hitVa of findExact(xip, [0x03, 0x20, 0x64, 0x21])) {
      const tgt = decodeT32Bl(xip, hitVa + 4);
      if (tgt === fnSfxPlay || tgt === fnRawSfx) alert_sfx_sites.push((hitVa + 4) >>> 0);
    }
    if (alert_sfx_sites.length !== 2) throw new Error(`Expected 2 SFX(3,100) sites, got ${alert_sfx_sites.length}`);

    const wakeStrVa = findExact(xip, strBytes('EM_REQ_WAKE'))[0];
    const wakeRefs = findMovwMovtRefs(xip, wakeStrVa);
    if (wakeRefs.length < 7) throw new Error('Signature not found: EM_REQ_WAKE refs');
    const w3 = wakeRefs[3], w4 = wakeRefs[4], w5 = wakeRefs[5];

    let fn_catchup = 0;
    for (let d = 2; d <= 0x220; d += 2) {
      const cand = (w3 - d) >>> 0;
      const o = cand - XIP_VA_BASE;
      const prev = o >= 2 ? rd16(xip, o - 2) : 0;
      if (rd16(xip, o) === 0xB580 && rd16(xip, o + 2) === 0xB08E &&
          (prev === 0x4770 || prev === 0xBD80 || prev === 0 || (prev & 0xFF00) === 0xBD00)) {
        fn_catchup = cand; break;
      }
    }
    if (!fn_catchup) throw new Error('Signature not found: fn_catchup');

    const reg_rtc_now = (findMovwMovtSram(xip, fn_catchup + 0x5C, 0x10)[0] + 8) >>> 0;
    const reg_rtc_last = (saveBase + 0x18) >>> 0;
    const cuHeadBls = findBlsInRange(xip, fn_catchup + 0x60, 0x28);
    const fn_rtc_read = cuHeadBls[0][1];
    const fn_rtc_to_epoch = cuHeadBls[1][1];

    const evReqBls = findBlsInRange(xip, w3 - 0x18, 0x18);
    if (!evReqBls.length) throw new Error('Signature not found: fn_is_ev_requested');
    const fn_is_ev_requested = evReqBls[evReqBls.length - 1][1];
    const evPendBls = findBlsInRange(xip, w4 - 0x28, 0x28);
    if (!evPendBls.length) throw new Error('Signature not found: fn_is_ev_pending');
    const fn_is_ev_pending = evPendBls[evPendBls.length - 1][1];
    const fn_event_req = decodeT32Bl(xip, w3 + 0x0E);
    const defer_wake_done_bl = (w4 + 0x10) >>> 0;
    const fn_event_done = decodeT32Bl(xip, defer_wake_done_bl);

    const w5Bls = findBlsInRange(xip, w5, 0x78);
    const fn_get_bucket = w5Bls[5][1];
    const fn_get_sitter = w5Bls[6][1];
    const sitter_penalty_bl = w5Bls[7][0];
    const fn_add_happy = w5Bls[7][1];

    const fn_tod = findBlsInRange(xip, fn_get_bucket, 0x14)[0][1];
    const reg_sitter_state = findSramLdrbTarget(xip, fn_get_sitter, 0x10);
    const fn_get_gp = (fn_get_sitter + 0x10) >>> 0;

    const w5Off = w5 - XIP_VA_BASE;
    const loopCmpVa = findExact(xip.subarray(w5Off, w5Off + 0x260), [0xB0, 0xF5, 0xB4, 0x6F], w5)[0];
    const tailBls = findBlsInRange(xip, loopCmpVa, 0x90);
    const tick_bl_1 = tailBls[1][0], tick_bl_2 = tailBls[2][0], fn_care_tick = tailBls[1][1];
    const rollover_bl = tailBls[3][0], fn_daily_rollover = tailBls[3][1];
    const fn_event_clear = findBlsInRange(xip, wakeRefs[6], 0x20)[1][1];

    const sitter_gp_chk_bl = findCallersOf(xip, fn_get_gp).find((va) => {
      const o = va - XIP_VA_BASE;
      return o + 10 <= xip.length && xip[o + 4] === 0x80 && xip[o + 5] === 0x08 && xip[o + 6] === 0x4A && xip[o + 7] === 0x28;
    });
    if (!sitter_gp_chk_bl) throw new Error('Signature not found: sitter_gp_chk_bl');

    const sitter_now_epoch_bl_1 = (sitter_gp_chk_bl - 0x100) >>> 0;
    const sitter_now_epoch_bl_2 = (sitter_gp_chk_bl + 0x268) >>> 0;
    if (decodeT32Bl(xip, sitter_now_epoch_bl_1) !== fn_rtc_to_epoch || decodeT32Bl(xip, sitter_now_epoch_bl_2) !== fn_rtc_to_epoch) {
      throw new Error('Signature mismatch: sitter_now_epoch_bl');
    }
    const fn_get_chara_info = decodeT32Bl(xip, sitter_gp_chk_bl - 0xCE);

    const sgOff = sitter_gp_chk_bl - XIP_VA_BASE;
    const sitterWin = xip.subarray(sgOff + 0x380, sgOff + 0x3B0);
    const swBase = (sitter_gp_chk_bl + 0x380) >>> 0;
    const mov300Pos = findExact(sitterWin, [0x4F, 0xF4, 0x96, 0x70], swBase);
    const movNeg300 = findExact(sitterWin, [0x4F, 0xF6, 0xD4, 0x60, 0xCF, 0xF6, 0xFF, 0x70], swBase);
    const sitter_spend_bl = mov300Pos.length ? (mov300Pos[0] + 4) >>> 0 : (movNeg300[0] + 8) >>> 0;
    const fn_spend_gp = decodeT32Bl(xip, sitter_spend_bl);

    const omRef = findMovwMovtRefs(xip, findExact(xip, Array.from('OSEWAMISS CHECK', (ch) => ch.charCodeAt(0)))[0])[0];
    const reg_care_miss = findSramLdrbTarget(xip, omRef - 0x40, 0x60);

    let reg_bio_fuel = 0;
    for (const [bva, tgt] of findBlsInRange(xip, fn_care_tick, 0x700)) {
      const bo = bva - XIP_VA_BASE;
      if (bo >= 2 && rd16(xip, bo - 2) === 0x2001 && tgt > XIP_VA_BASE && (tgt - XIP_VA_BASE) + 0x50 <= xip.length) {
        const to = tgt - XIP_VA_BASE;
        if (findExact(xip.subarray(to, to + 0x50), [0x3C, 0x28]).length || findExact(xip.subarray(to, to + 0x50), [0x3C, 0x20]).length) {
          const bf = findSramLdrbTarget(xip, tgt, 0x20);
          if (bf) { reg_bio_fuel = bf; break; }
        }
      }
    }
    if (!reg_bio_fuel) throw new Error('Signature not found: reg_bio_fuel');

    return {
      reg_sitter_state, reg_care_miss, reg_bio_fuel, reg_rtc_last, reg_rtc_now,
      fn_batt_get, fn_get_gp, fn_spend_gp, fn_rtc_read, fn_rtc_to_epoch,
      fn_event_done, fn_event_clear, fn_event_req, fn_is_ev_requested, fn_is_ev_pending, fn_get_chara_info,
      fn_care_tick, fn_daily_rollover, fn_add_happy, fn_catchup, fn_tod,
      defer_wake_done_bl, sitter_penalty_bl, tick_bl_1, tick_bl_2, rollover_bl,
      sitter_gp_chk_bl, sitter_now_epoch_bl_1, sitter_now_epoch_bl_2,
      sitter_spend_bl, alert_sfx_sites,
    };
  }

  function findCallersOf(xip, targetVa) {
    const out = [];
    for (let off = 0; off + 4 <= xip.length; off += 2) {
      const va = (XIP_VA_BASE + off) >>> 0;
      if (decodeT32Bl(xip, va) === targetVa) out.push(va);
    }
    return out;
  }

  function resolveSymbols(rom) {
    if (isMyLabRom(rom)) return resolveMyLabSymbols(rom);
    const xip = rom.subarray(XIP_FILE_START, XIP_FILE_END);
    const xipEnd = xipUsedEnd(rom);
    const xip_slack_va = (XIP_VA_BASE + ((xipEnd + 63) & ~63)) >>> 0;

    const blLutPrefix = [15, 0, 30, 0, 45, 0, 55, 0, 65, 0, 80, 0, 95, 0];
    const stock_bl_lut_va = findExact(xip, blLutPrefix)[0];
    if (!stock_bl_lut_va) throw new Error('Signature not found: stock_bl_lut');
    const stock_bl_max_duty = rd16(xip, (stock_bl_lut_va - XIP_VA_BASE) + 14);

    const font8x8Sig = [
      0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
      0x40, 0x02, 0x40, 0x02, 0x40, 0x02, 0x40, 0x02, 0x80, 0x02, 0x40, 0x02, 0x40, 0x02, 0x80, 0x02,
      0x54, 0x09, 0xA0, 0x0A, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    ];
    const rom_font_bitmaps = findExact(xip, font8x8Sig)[0];
    if (!rom_font_bitmaps) throw new Error('Signature not found: rom_font_bitmaps');

    const dmaStartSig = [0x80, 0xB5, 0x82, 0xB0, 0x84, 0x46, 0x00, 0x20, 0x00, 0x21, 0x7F, 0x22, 0x7F, 0x23, 0xCD, 0xF8, 0x00, 0xC0];
    const fn_dma_start = findExact(xip, dmaStartSig)[0];
    if (!fn_dma_start) throw new Error('Signature not found: fn_dma_start');
    const fn_lcd_dma_rect = decodeT32Bl(xip, fn_dma_start + 18);
    const fn_dma_busy = (fn_dma_start - 0x14) >>> 0;
    const fn_dma_busy_inner = decodeT32Bl(xip, fn_dma_busy + 2);

    const teSig = [0x80, 0xB5, 0x00, 0xBF, 0x1A, 0x20];
    const dsOff = fn_dma_start - XIP_VA_BASE;
    const fn_te_wait = findExact(xip.subarray(dsOff, dsOff + 0x40), teSig, fn_dma_start)[0];
    if (!fn_te_wait) throw new Error('Signature not found: fn_te_wait');
    const te_wait_loop1_nop = (fn_te_wait + 0x0C) >>> 0;

    let dma_clear_entry = null;
    const dcTgt = decodeT32Branch(xip, fn_dma_busy - 4);
    if (dcTgt !== null && dcTgt >= XIP_VA_BASE && dcTgt < XIP_VA_BASE + 0xB0000) {
      dma_clear_entry = (fn_dma_busy - 4) >>> 0;
    }

    const lcdRectBls = findBlsInRange(xip, fn_lcd_dma_rect, 0x40);
    const fn_lcd_write_cmd = lcdRectBls.map((x) => x[1]).find((t) => t > fn_lcd_dma_rect && t < fn_lcd_dma_rect + 0x100);
    const setWinSig = [0x2D, 0xE9, 0xF0, 0x41, 0x82, 0xB0];
    const wcOff = fn_lcd_write_cmd - XIP_VA_BASE;
    const fn_lcd_set_window = findExact(xip.subarray(wcOff, wcOff + 0x120), setWinSig, fn_lcd_write_cmd)[0];
    if (!fn_lcd_set_window) throw new Error('Signature not found: fn_lcd_set_window');

    const reg_spi_lcd_handle = findMovwMovtSram(xip, fn_lcd_write_cmd, 0x80)[0];
    const winBls = findBlsInRange(xip, fn_lcd_write_cmd, 0x80);
    const fn_spi_ready = winBls[0][1], fn_spi_reconf = winBls[2][1], fn_gpio_set = winBls[4][1], fn_spi_tx = winBls[5][1];

    const fbClrSig = [0x04, 0x39, 0x4F, 0xF4, 0x00, 0x52, 0x00, 0xBF, 0x01, 0x3A, 0x41, 0xF8, 0x04, 0x0F, 0xFB, 0xD1];
    const fb_clear_rgb = findExact(xip, fbClrSig)[0];
    const fb_layer0 = (fb_clear_rgb + 0x3A) >>> 0;
    const fb_layer0_ret = (fb_clear_rgb + 0x4A) >>> 0;
    const fb_layer1 = (fb_clear_rgb + 0x62) >>> 0;
    const reg_fb_ptr = findMovwMovtSram(xip, fb_clear_rgb - 0x40, 0x40)[0];
    const fn_fb_zero_fill = (fb_clear_rgb - 0x3C) >>> 0;
    let fn_fb_get_ptr = 0;
    for (let o = 0; o + 12 <= xip.length; o += 2) {
      const va = (XIP_VA_BASE + o) >>> 0;
      if (decodeMovwMovt(xip, va) === reg_fb_ptr && rd16(xip, o + 8) === 0x6800 && rd16(xip, o + 10) === 0x4770) {
        fn_fb_get_ptr = va;
        break;
      }
    }

    const blSetPre = [0x80, 0xB5, 0x86, 0xB0, 0x8D, 0xF8, 0x17, 0x00];
    const blSetPost = [0x00, 0x78, 0xC0, 0x07, 0x50, 0xB1, 0xFF, 0xE7];
    const fn_bl_set = findExact(xip, blSetPre).find((va) => bytesEq(xip, va - XIP_VA_BASE + 16, blSetPost, 0, 8));
    if (!fn_bl_set) throw new Error('Signature not found: fn_bl_set');
    const blOff = fn_bl_set - XIP_VA_BASE;
    const fn_bl_on_ubfx = findExact(xip.subarray(blOff, blOff + 0x200), [0xC0, 0xF3, 0x42, 0x00], fn_bl_set)[0];
    const reg_bl_state = findMovwMovtSram(xip, fn_bl_set, 0x60)[0];
    const blSetBls = findBlsInRange(xip, fn_bl_set, 0x90);
    const fn_timer_cfg_ptr = blSetBls[0][1], fn_timer_apply = blSetBls[1][1], fn_timer_stop = (fn_timer_apply + 0x54) >>> 0;

    const audSetSig = [0x85, 0xB0, 0x04, 0x90, 0x64, 0x20, 0xAD, 0xF8, 0x0E, 0x00, 0x04, 0x98, 0x02, 0x90, 0x03, 0x28];
    const fn_audio_set = findExact(xip, audSetSig)[0];
    const reg_audio_gain = findMovwMovtSram(xip, fn_audio_set + 0x68, 0x30)[0];

    const saveCallerSig = [0x00, 0x79, 0x40, 0x08, 0xC0, 0x07, 0x58, 0xB1, 0xFF, 0xE7, 0x01, 0x20];
    const saveCaller = findExact(xip, saveCallerSig)[0];
    const fn_save_flash = decodeT32Bl(xip, saveCaller + 12);

    const dialPre = [0x80, 0xB5, 0x82, 0xB0, 0x20, 0x20];
    const dialPost = [0x00, 0x90, 0x21, 0x20];
    const dial_systick_va = findExact(xip, dialPre).find((va) => bytesEq(xip, va - XIP_VA_BASE + 10, dialPost, 0, 4));
    const dialSram = findMovwMovtSram(xip, dial_systick_va, 0x70);
    const reg_dial_prev = Math.min(dialSram[0], dialSram[1]);

    const audStHit = findMasked(xip, [0xC9, 0x88, 0x88, 0x42, 0x00, 0xDB], [0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0xFF])
      .find((va) => findBlsInRange(xip, va, 0x18).length > 0);
    let audio_systick_va = 0;
    for (let d = 2; d <= 0x50; d += 2) {
      const cand = (audStHit - d) >>> 0;
      const o = cand - XIP_VA_BASE;
      const prev = o >= 2 ? rd16(xip, o - 2) : 0;
      if (rd16(xip, o) === 0xB580 && (o < 2 || prev === 0 || prev === 0xBD80 || prev === 0x4770)) {
        audio_systick_va = cand;
        break;
      }
    }
    const audStSram = findMovwMovtSram(xip, audio_systick_va, 0x60);
    const reg_snd_tick = audStSram[0];
    const reg_snd_tempo_div = (audStSram[1] + 6) >>> 0;
    const fn_audio_step = findBlsInRange(xip, audStHit, 0x18)[0][1];

    const reg_adc_ready_flag = (reg_snd_tick - 0x20) >>> 0;
    let fn_adc_update = 0;
    for (let o = 0; o + 0x30 <= xip.length; o += 2) {
      if (rd16(xip, o) === 0xB580) {
        const va = (XIP_VA_BASE + o) >>> 0;
        const srams = findMovwMovtSram(xip, va, 0x34);
        if (srams.length >= 2 && srams[0] === reg_adc_ready_flag + 1 && srams[1] === reg_adc_ready_flag) {
          fn_adc_update = va;
          break;
        }
      }
    }

    const swTailSig = [0x0F, 0x98, 0x47, 0xF6, 0xF0, 0x71, 0x88, 0x42];
    const tblCntSig = [0x51, 0x60, 0x03, 0x21, 0x11, 0x60];
    const set_switch_tail_va = findExact(xip, swTailSig).find((va) => bytesEq(xip, va - XIP_VA_BASE + 0x124, tblCntSig, 0, 6));
    const set_menu_tbl_va = (set_switch_tail_va + 0x11C) >>> 0;
    const set_menu_cnt_va = (set_menu_tbl_va + 0x0A) >>> 0;
    const set_item_sel_va = (set_menu_tbl_va + 0xC6) >>> 0;

    const decodeT16B = (va) => {
      const hw = rd16(xip, va - XIP_VA_BASE);
      let imm = (hw & 0x7FF) << 1;
      if (imm & 0x800) imm -= 0x1000;
      return (va + 4 + imm) >>> 0;
    };
    const set_switch_exit = decodeT16B(set_switch_tail_va + 0x0A);

    const stockMenuTblVa = decodeMovwMovt(xip, set_menu_tbl_va);
    const stock_settings_rows = [];
    for (let r = 0; r < 3; r++) {
      const row = [];
      const base = (stockMenuTblVa - XIP_VA_BASE) + r * 12;
      for (let c = 0; c < 6; c++) row.push(rd16(xip, base + c * 2));
      stock_settings_rows.push(row);
    }
    const sndSceneId = stock_settings_rows[0][2];
    const blSceneId = stock_settings_rows[1][2];

    const ptr_settings_obj = findMovwMovtSram(xip, set_switch_tail_va + 0x10, 0x20)[0];
    const selBls = findBlsInRange(xip, set_item_sel_va, 0x40);
    const fn_menu_get_item = selBls[0][1];
    const fn_set_next_scene = selBls[1][1];
    const fn_state_set = selBls[2][1];
    const fn_substate_set = (fn_state_set + 0x30) >>> 0;
    const set_item_sel_end = (set_item_sel_va + 0x26) >>> 0;
    const set_item_sel_branch = (set_item_sel_va + 0x58) >>> 0;

    const setBls = findBlsInRange(xip, set_menu_tbl_va, 0xC6);
    if (setBls.length < 6) throw new Error('Expected >=6 BLs in SETTINGS state 1000');
    const fn_menu_create = setBls[0][1];
    const fn_menu_set_cursor = setBls[1][1];
    const fn_menu_poll = setBls[4][1];
    const fn_menu_is_ok = setBls[5][1];
    const fn_render_page = findBlsInRange(xip, fn_menu_set_cursor, 0x90)[2][1];
    const rpBls = findBlsInRange(xip, fn_render_page, 0x120);
    if (rpBls.length < 5) throw new Error('Expected >=5 BLs in fn_render_page');
    const render_page_str_bl = rpBls[3][0];
    const fn_str_lookup = rpBls[3][1];
    const fn_set_text_ptr = rpBls[4][1];
    const mcImpl = findBlsInRange(xip, fn_menu_create, 0x50)[0][1];
    const fn_malloc = findBlsInRange(xip, mcImpl, 0x80)[2][1];
    const txtFmtBls = findBlsInRange(xip, fn_set_text_ptr - 0x78, 0x78);
    const fn_free = txtFmtBls[0][1];
    if (txtFmtBls[2][1] !== fn_malloc) throw new Error('fn_malloc cross-check failed in txt_fmt');

    const psidBytes = Array.from('PSID_SETTING_SETSOUNDLEVEL\0', (c) => c.charCodeAt(0));
    const psidSndStr = findExact(xip, psidBytes)[0];
    const psidStrLe = [psidSndStr & 0xFF, (psidSndStr >>> 8) & 0xFF, (psidSndStr >>> 16) & 0xFF, (psidSndStr >>> 24) & 0xFF];
    const psidRefs = findExact(xip, psidStrLe);
    const psidSndRef = psidRefs.find((va) => rd32(xip, (va - XIP_VA_BASE) + 4) === sndSceneId) || psidRefs[0];
    const scanStart = Math.max(0, (psidSndRef - XIP_VA_BASE) - 28 * 35);
    const scanEnd = Math.min(xip.length - 28, (psidSndRef - XIP_VA_BASE) + 28 * 10);

    const findScene = (sid) => {
      for (let o = scanStart; o + 24 <= scanEnd; o += 4) {
        if (rd32(xip, o + 4) === sid) {
          const init = (rd32(xip, o + 8) & ~1) >>> 0;
          const upd = (rd32(xip, o + 12) & ~1) >>> 0;
          const draw = (rd32(xip, o + 16) & ~1) >>> 0;
          if (init >= XIP_VA_BASE && init < XIP_VA_BASE + 0xB0000 && draw >= XIP_VA_BASE && draw < XIP_VA_BASE + 0xB0000) {
            return [init, upd, draw];
          }
        }
      }
      throw new Error(`Scene 0x${sid.toString(16)} not found`);
    };
    const [snd_scene_init, snd_scene_upd, snd_ui_draw] = findScene(sndSceneId);
    const [bl_scene_init, bl_scene_upd, bl_ui_draw] = findScene(blSceneId);

    const fn_scene_draw = findBlsInRange(xip, bl_ui_draw, 0x18)[0][1];
    const fn_spr_clear_all = (fn_scene_draw - 0x1A4) >>> 0;
    let set_ui_draw = 0;
    for (let o = 0; o + 0x18 <= xip.length; o += 2) {
      const va = (XIP_VA_BASE + o) >>> 0;
      if (rd16(xip, o) === 0xB580 && decodeMovwMovt(xip, va + 2) === ptr_settings_obj && decodeT32Bl(xip, va + 0x0E) === fn_scene_draw) {
        set_ui_draw = va;
        break;
      }
    }

    const blInitSram = findMovwMovtSram(xip, bl_scene_init, 0xF0);
    const ptr_contrast_obj = blInitSram[0], reg_idle_base = blInitSram[1], saveBase = blInitSram[2], reg_save_cfg = (saveBase + 4) >>> 0;
    const ptr_sound_obj = findMovwMovtSram(xip, snd_scene_init, 0x80)[0];
    const blInitBls = findBlsInRange(xip, bl_scene_init, 0xE0);
    const fn_spr_spawn = blInitBls[5][1];

    const firstSpawnCall = blInitBls[5][0];
    let bg_obj_id = 0x2BA;
    for (let back = 4; back <= 20; back += 2) {
      const o = (firstSpawnCall - back - XIP_VA_BASE) >>> 0;
      const h1 = rd16(xip, o), h2 = rd16(xip, o + 2);
      if ((h1 & 0xFBF0) === 0xF240 && (h2 & 0x8000) === 0 && ((h2 >> 8) & 0xF) === 2) {
        bg_obj_id = ((h1 & 0xF) << 12) | (((h1 >> 10) & 1) << 11) | (((h2 >> 12) & 7) << 8) | (h2 & 0xFF);
        break;
      }
      if ((h1 & 0xFBEF) === 0xF04F && (h2 & 0x8000) === 0 && ((h2 >> 8) & 0xF) === 2) {
        const i = (h1 >> 10) & 1, imm3 = (h2 >> 12) & 7, imm8 = h2 & 0xFF;
        const imm12 = (i << 11) | (imm3 << 8) | imm8;
        if ((imm12 >> 10) === 0) {
          const mode = (imm12 >> 8) & 3;
          bg_obj_id = mode === 0 ? imm8 : mode === 1 ? ((imm8 << 16) | imm8) : mode === 2 ? ((imm8 << 24) | (imm8 << 8)) : ((imm8 << 24) | (imm8 << 16) | (imm8 << 8) | imm8);
        } else {
          const rot = (imm12 >> 7) & 0x1F;
          const v = 0x80 | (imm8 & 0x7F);
          bg_obj_id = ((v >>> rot) | (v << (32 - rot))) >>> 0;
        }
        break;
      }
    }

    const findInitSavePatch = (initVa) => {
      const base = initVa - XIP_VA_BASE;
      const tailSig = [0x00, 0x68, 0x41, 0x63, 0x08, 0x46];
      for (let rel = 0x60; rel < 0x140; rel += 2) {
        const va = (initVa + rel) >>> 0;
        if (decodeMovwMovt(xip, va) === saveBase) {
          const s = base + rel;
          for (let endRel = 0x20; endRel <= 0x44; endRel += 2) {
            if (s + endRel + 6 <= xip.length && bytesEq(xip, s + endRel, tailSig, 0, 6)) {
              return [va, (va + endRel + 6) >>> 0];
            }
          }
        }
      }
      throw new Error('Save-load site in init not found');
    };
    const bl_ui_init_patch = findInitSavePatch(bl_scene_init);
    const snd_ui_init_patch = findInitSavePatch(snd_scene_init);

    const blUpdInner = findBlsInRange(xip, bl_scene_upd, 0x48)[1][1];
    const sndUpdInner = findBlsInRange(xip, snd_scene_upd, 0x48)[1][1];
    const findUpdHook = (fnVa) => {
      const base = fnVa - XIP_VA_BASE;
      let hookStart = null, btnTrig = 0, sfxPlay = 0, epi = null;
      for (let rel = 0x60; rel < 0x240; rel += 2) {
        const va = (fnVa + rel) >>> 0;
        const o = base + rel;
        if (hookStart === null && rd16(xip, o) === 0x2001) {
          const t = decodeT32Bl(xip, va + 2);
          if (t !== null) { hookStart = va; btnTrig = t; }
        }
        if (hookStart !== null && sfxPlay === 0 && rd16(xip, o) === 0x2164) {
          const t = decodeT32Bl(xip, va + 2);
          if (t !== null) sfxPlay = t;
        }
        if (rd16(xip, o) === 0xB00A && rd16(xip, o + 2) === 0xBD80) {
          epi = va;
          break;
        }
      }
      return [hookStart, epi, btnTrig, sfxPlay];
    };
    const [blUpdStart, blUpdEpi, fn_btn_trig, fn_sfx_play] = findUpdHook(blUpdInner);
    const [sndUpdStart, sndUpdEpi] = findUpdHook(sndUpdInner);

    const scratch_base = (reg_fb_ptr + 0x0C) >>> 0;
    const boot_printf_va = findExact(xip, [0x83, 0xB0, 0x80, 0xB5, 0x85, 0xB0, 0x09, 0x93, 0x08, 0x92, 0x07, 0x91, 0x03, 0x90])[0];
    const uart0_hw_init = (findExact(xip, [0x4A, 0xF2, 0x00, 0x01, 0xC4, 0xF2, 0x00, 0x01, 0x11, 0x60])[0] - 16) >>> 0;

    const uart0_bx_lr_sites = [uart0_hw_init];
    const uart0_printf_sites = [];
    const u0Off = uart0_hw_init - XIP_VA_BASE;
    const pfs = [];
    for (let rel = 0x300; rel < 0x560; rel += 2) {
      if (u0Off + rel + 4 <= xip.length && bytesEq(xip, u0Off + rel, [0x83, 0xB0, 0x80, 0xB5], 0, 4)) {
        pfs.push((uart0_hw_init + rel) >>> 0);
      }
    }
    if (pfs.length >= 2) {
      uart0_printf_sites.push(pfs[0], pfs[1]);
      if (rd16(xip, pfs[0] - 0x38 - XIP_VA_BASE) === 0xB580) uart0_bx_lr_sites.push((pfs[0] - 0x38) >>> 0);
    }
    for (const [offW23, offW1] of [[0x7C, 0x6C], [0xE8, 0xD8], [0x100, 0xF0]]) {
      if (rd16(xip, (uart0_hw_init + offW23) - XIP_VA_BASE) === 0xB580) uart0_bx_lr_sites.push((uart0_hw_init + offW23) >>> 0);
      else if (rd16(xip, (uart0_hw_init + offW1) - XIP_VA_BASE) === 0xB580) uart0_bx_lr_sites.push((uart0_hw_init + offW1) >>> 0);
    }

    const teCallers = findCallersOf(xip, fn_te_wait);
    const pram_main_mode = teCallers.length === 0;
    let main_sync_start = null, main_sync_end = null, main_adc_call = null;
    let reg_tick_80hz = 0, reg_fps_stat = 0, idle_epilogue_va = null, idle_timeouts_va = null;
    if (!pram_main_mode) {
      main_sync_start = teCallers[0];
      reg_tick_80hz = findMovwMovtSram(xip, main_sync_start + 4, 0x20)[0];
      reg_fps_stat = (reg_tick_80hz - 0x14) >>> 0;
      main_sync_end = (main_sync_start + 0x6C) >>> 0;
      main_adc_call = findCallersOf(xip, fn_adc_update).find((c) => c < main_sync_start && main_sync_start - c < 0x140);
      const idleHit = idleTimeoutSite(xip);
      if (idleHit) {
        idle_timeouts_va = idleHit;
        idle_epilogue_va = (idleHit - 0x40) >>> 0;
      }
    }

    const setup_bl_mov3_sites = [];
    let boot_contrast_site = null;
    for (const c of findCallersOf(xip, fn_bl_set)) {
      const co = c - XIP_VA_BASE;
      if (rd16(xip, co - 2) === 0x2003) setup_bl_mov3_sites.push((c - 2) >>> 0);
      if (c >= XIP_VA_BASE + 0x14 && findMovwMovtSram(xip, c - 0x12, 0x12).includes(saveBase)) {
        for (let back = 8; back <= 0x14; back += 2) {
          if (decodeMovwMovt(xip, c - back) === saveBase) {
            boot_contrast_site = [(c - back) >>> 0, (c + 4) >>> 0];
            break;
          }
        }
      }
    }

    let boot_sound_site = null;
    for (const c of findCallersOf(xip, fn_audio_set)) {
      if (c >= XIP_VA_BASE + 0x14 && findMovwMovtSram(xip, c - 0x12, 0x12).includes(saveBase)) {
        for (let back = 8; back <= 0x14; back += 2) {
          if (decodeMovwMovt(xip, c - back) === saveBase) {
            boot_sound_site = [(c - back) >>> 0, (c + 4) >>> 0];
            break;
          }
        }
      }
    }

    const qol = resolveQolSymbols(xip, saveBase, fn_sfx_play);
    // Wave-3 LZ4_decompress_safe XIP veneer & callers (`mov.w r3, #0x4000; ... b.w <veneer>`)
    let lz4_call_plain_va = 0, lz4_call_xor_va = 0, fn_lz4_decompress = 0;
    {
      const calls = [];
      for (let o = 0; o + 16 <= xip.length; o += 2) {
        if (rd16(xip, o) === 0xF44F && rd16(xip, o + 2) === 0x4380) {
          for (let delta = 4; delta <= 14; delta += 2) {
            const bVa = (XIP_VA_BASE + o + delta) >>> 0;
            const veneer = decodeT32Branch(xip, bVa);
            if (veneer && veneer >= XIP_VA_BASE) {
              const voff = veneer - XIP_VA_BASE;
              if (voff + 10 <= xip.length && rd16(xip, voff + 8) === 0x4760) {
                const target = decodeMovwMovt(xip, veneer);
                if (target !== null && target < 0x10000 && (target & 1) === 1) {
                  calls.push([bVa, target >>> 0]);
                  break;
                }
              }
            }
          }
        }
      }
      if (calls.length >= 2 && calls[0][1] === calls[1][1] && (calls[0][1] & 1) === 1) {
        lz4_call_plain_va = calls[0][0];
        lz4_call_xor_va = calls[1][0];
        fn_lz4_decompress = calls[0][1];
      }
    }
    // v1.9.0: fn_str_lookup inner BL (Sitter 0 GP & PROGRAMS title), PRAM SPI flash veneers, & LZ4 staging RAM
    let str_lookup_inner_bl = 0, fn_str_lookup_lang = 0;
    if (fn_str_lookup) {
      for (let d = 0; d < 32; d += 2) {
        const va = (fn_str_lookup + d) >>> 0;
        const tgt = decodeT32Bl(xip, va);
        if (tgt && tgt > fn_str_lookup && tgt < fn_str_lookup + 0x100) {
          str_lookup_inner_bl = va; fn_str_lookup_lang = tgt; break;
        }
      }
    }
    let reg_lz4_stage_buf = 0;
    if (lz4_call_plain_va) {
      for (let va = (lz4_call_plain_va - 0x60) >>> 0; va + 8 <= lz4_call_plain_va; va = (va + 2) >>> 0) {
        const addr = decodeMovwMovt(xip, va);
        if (addr !== null && addr >= 0x18000800 && addr < 0x18010000) { reg_lz4_stage_buf = addr >>> 0; break; }
      }
    }
    let fn_flash_read = 0, fn_flash_erase = 0, fn_flash_write = 0;
    if (fn_save_flash >= XIP_VA_BASE) {
      const sfOff = fn_save_flash - XIP_VA_BASE;
      if (sfOff + 10 <= xip.length && rd16(xip, sfOff + 8) === 0x4760 && decodeMovwMovt(xip, fn_save_flash) === 0x8FCD) {
        const lo = Math.max(0, sfOff - 0x200), hi = Math.min(xip.length - 10, sfOff + 0x400);
        for (let o = lo; o <= hi; o += 2) {
          if (rd16(xip, o + 8) === 0x4760) {
            const vva = (XIP_VA_BASE + o) >>> 0;
            const tgt = decodeMovwMovt(xip, vva);
            if (tgt === 0x3B7D) fn_flash_read = vva;
            else if (tgt === 0x3919) fn_flash_erase = vva;
            else if (tgt === 0x3D91) fn_flash_write = vva;
          }
        }
      }
    }
    const wave = pram_main_mode ? 'Wave1' : (stock_bl_max_duty >= 310 ? 'Wave3' : 'Wave2');
    return {
      wave, is_mylab: false, xip_file_start: XIP_FILE_START,
      xip_slack_end_va: (XIP_VA_BASE + (XIP_FILE_END - XIP_FILE_START)) >>> 0,
      fb_height: 128, pram_main_mode, xip_slack_va, stock_bl_lut_va, stock_bl_max_duty, rom_font_bitmaps, bg_obj_id,
      stock_settings_rows, stock_mylab_settings_rows: [[0, 0], [0, 0], [0, 0], [0, 0]],
      reg_save_cfg, reg_stock_cfg_byte: 0, reg_audio_gain, reg_idle_base, reg_bl_state, reg_snd_tempo_div,
      reg_dial_prev, reg_adc_ready_flag, reg_snd_tick, reg_fps_stat, reg_tick_80hz, reg_fb_ptr, reg_spi_lcd_handle,
      ptr_settings_obj, ptr_sound_obj, ptr_contrast_obj, scratch_base, fn_adc_update, fn_lcd_dma_rect,
      fn_lcd_set_window, fn_timer_cfg_ptr, fn_timer_apply, fn_timer_stop, fn_btn_trig, fn_sfx_play, fn_state_set,
      fn_substate_set, fn_scene_draw, fn_spr_clear_all, fn_spr_spawn, fn_dma_busy, fn_dma_busy_inner, fn_dma_start,
      fn_te_wait, fn_audio_step, fn_save_flash, fn_spi_ready, fn_spi_reconf, fn_spi_tx, fn_gpio_set,
      fn_set_next_scene, fn_menu_get_item, fn_menu_create, fn_menu_set_cursor, fn_menu_poll,
      fn_menu_is_ok, fn_str_lookup, str_lookup_inner_bl, fn_str_lookup_lang,
      fn_flash_read, fn_flash_erase, fn_flash_write, reg_lz4_stage_buf,
      fn_malloc, fn_free, render_page_str_bl, fn_fb_zero_fill, fn_fb_get_ptr, main_sync_start, main_sync_end,
      main_adc_call, dma_clear_entry, te_wait_loop1_nop, fb_clear_rgb, fb_layer0, fb_layer0_ret, fb_layer1,
      uart0_bx_lr_sites, uart0_printf_sites, boot_printf_va, dial_systick_va, audio_systick_va, idle_epilogue_va,
      idle_timeouts_va, fn_bl_set, fn_bl_on_ubfx, boot_contrast_site, boot_contrast_sound_combined: false,
      extra_boot_contrast_sites: [], setup_bl_mov3_sites, fn_audio_set, boot_sound_site, extra_boot_sound_sites: [], bl_ui_init_patch, bl_ui_update_patch: [blUpdStart, blUpdEpi],
      bl_ui_draw, snd_ui_init_patch, snd_ui_update_patch: [sndUpdStart, sndUpdEpi], snd_ui_draw,
      set_menu_tbl_va, set_menu_cnt_va, set_menu_tbl_ref2_va: null, set_menu_cnt_ref2_va: null,
      set_item_sel_patch: [set_item_sel_va, set_item_sel_end, set_item_sel_branch],
      set_switch_tail_patch: [set_switch_tail_va, (set_switch_tail_va + 12) >>> 0, set_switch_exit],
      set_ui_draw,
      lz4_call_plain_va, lz4_call_xor_va, fn_lz4_decompress,
      qol,
    };
  }

  function resolveMyLabSymbols(rom) {
    const xip = rom.subarray(MYLAB_XIP_FILE_START, MYLAB_XIP_FILE_END);
    const slackLimit = 0x87000;
    let xipEnd = slackLimit;
    while (xipEnd > 0 && xip[xipEnd - 1] === 0xFF) xipEnd--;
    const xip_slack_va = (XIP_VA_BASE + ((xipEnd + 63) & ~63)) >>> 0;
    const xip_slack_end_va = (XIP_VA_BASE + slackLimit) >>> 0;

    const blLutPrefix = [15, 0, 30, 0, 45, 0, 55, 0, 65, 0, 80, 0, 95, 0];
    const stock_bl_lut_va = findExact(xip, blLutPrefix)[0];
    if (!stock_bl_lut_va) throw new Error('Signature not found: MyLab stock_bl_lut');
    const stock_bl_max_duty = rd16(xip, (stock_bl_lut_va - XIP_VA_BASE) + 14);

    const font8x8Sig = [
      0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
      0x40, 0x02, 0x40, 0x02, 0x40, 0x02, 0x40, 0x02, 0x80, 0x02, 0x40, 0x02, 0x40, 0x02, 0x80, 0x02,
      0x54, 0x09, 0xA0, 0x0A, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    ];
    const rom_font_bitmaps = findExact(xip, font8x8Sig)[0];
    if (!rom_font_bitmaps) throw new Error('Signature not found: MyLab rom_font_bitmaps');

    const dmaStartSig = [0x80, 0xB5, 0x82, 0xB0, 0x84, 0x46, 0x00, 0x20, 0x00, 0x21, 0x7F, 0x22, 0x9F, 0x23, 0xCD, 0xF8, 0x00, 0xC0];
    const fn_dma_start = findExact(xip, dmaStartSig)[0];
    if (!fn_dma_start) throw new Error('Signature not found: MyLab fn_dma_start');
    const fn_lcd_dma_rect = decodeT32Bl(xip, fn_dma_start + 18);
    const fn_dma_busy = (fn_dma_start - 0x14) >>> 0;
    const fn_dma_busy_inner = decodeT32Bl(xip, fn_dma_busy + 2);

    const teSig = [0x80, 0xB5, 0x00, 0xBF, 0x1C, 0x20];
    const dsOff = fn_dma_start - XIP_VA_BASE;
    const fn_te_wait = findExact(xip.subarray(dsOff, dsOff + 0x40), teSig, fn_dma_start)[0];
    if (!fn_te_wait) throw new Error('Signature not found: MyLab fn_te_wait');
    const te_wait_loop1_nop = (fn_te_wait + 0x0C) >>> 0;

    let dma_clear_entry = null;
    const dcTgt = decodeT32Branch(xip, fn_dma_busy - 4);
    if (dcTgt !== null && dcTgt >= XIP_VA_BASE && dcTgt < XIP_VA_BASE + 0x84000) {
      dma_clear_entry = (fn_dma_busy - 4) >>> 0;
    }

    const lcdRectBls = findBlsInRange(xip, fn_lcd_dma_rect, 0x40);
    const fn_lcd_write_cmd = lcdRectBls.map((x) => x[1]).find((t) => t > fn_lcd_dma_rect && t < fn_lcd_dma_rect + 0x100);
    const setWinSig = [0x2D, 0xE9, 0xF0, 0x41, 0x82, 0xB0];
    const wcOff = fn_lcd_write_cmd - XIP_VA_BASE;
    const fn_lcd_set_window = findExact(xip.subarray(wcOff, wcOff + 0x120), setWinSig, fn_lcd_write_cmd)[0];
    if (!fn_lcd_set_window) throw new Error('Signature not found: MyLab fn_lcd_set_window');

    const reg_spi_lcd_handle = findMovwMovtSram(xip, fn_lcd_write_cmd, 0x80)[0];
    const winBls = findBlsInRange(xip, fn_lcd_write_cmd, 0x80);
    const fn_spi_ready = winBls[0][1], fn_spi_reconf = winBls[2][1], fn_gpio_set = winBls[4][1], fn_spi_tx = winBls[5][1];

    const fbClrSig = [0x04, 0x39, 0x4F, 0xF4, 0x20, 0x52, 0x00, 0xBF, 0x01, 0x3A, 0x41, 0xF8, 0x04, 0x0F, 0xFB, 0xD1];
    const fb_clear_rgb = findExact(xip, fbClrSig)[0];
    const fb_layer0 = (fb_clear_rgb + 0x3A) >>> 0;
    const fb_layer0_ret = (fb_clear_rgb + 0x4A) >>> 0;
    const fb_layer1 = (fb_clear_rgb + 0x62) >>> 0;
    const reg_fb_ptr = findMovwMovtSram(xip, fb_clear_rgb - 0x40, 0x40)[0];
    const fn_fb_zero_fill = (fb_clear_rgb - 0x3C) >>> 0;
    let fn_fb_get_ptr = 0;
    for (let o = 0; o + 12 <= xip.length; o += 2) {
      const va = (XIP_VA_BASE + o) >>> 0;
      if (decodeMovwMovt(xip, va) === reg_fb_ptr && rd16(xip, o + 8) === 0x6800 && rd16(xip, o + 10) === 0x4770) {
        fn_fb_get_ptr = va;
        break;
      }
    }

    let blLutRef = 0;
    for (let o = 0; o + 8 <= slackLimit; o += 2) {
      const va = (XIP_VA_BASE + o) >>> 0;
      if (decodeMovwMovt(xip, va) === stock_bl_lut_va) { blLutRef = va; break; }
    }
    let fn_bl_set = 0;
    for (let d = 2; d <= 0x80; d += 2) {
      const cand = (blLutRef - d) >>> 0;
      const o = cand - XIP_VA_BASE;
      if (rd16(xip, o) === 0xB580 && (rd16(xip, o + 2) & 0xFF80) === 0xB080) { fn_bl_set = cand; break; }
    }
    if (!fn_bl_set) throw new Error('Signature not found: MyLab fn_bl_set');
    const blOff = fn_bl_set - XIP_VA_BASE;
    const fn_bl_on_ubfx = findExact(xip.subarray(blOff, blOff + 0x240), [0xC0, 0xF3, 0x42, 0x00], fn_bl_set)[0];
    const reg_bl_state = findMovwMovtSram(xip, fn_bl_set, 0x60)[0];
    const blSetBls = findBlsInRange(xip, fn_bl_set, (fn_bl_on_ubfx - fn_bl_set - 0x20));
    const fn_timer_cfg_ptr = blSetBls[blSetBls.length - 2][1], fn_timer_apply = blSetBls[blSetBls.length - 1][1], fn_timer_stop = (fn_timer_apply + 0x54) >>> 0;

    const audSetSig = [0x85, 0xB0, 0x04, 0x90, 0x64, 0x20, 0xAD, 0xF8, 0x0E, 0x00, 0x04, 0x98, 0x02, 0x90, 0x03, 0x28];
    const fn_audio_set = findExact(xip, audSetSig)[0];
    const reg_audio_gain = findMovwMovtSram(xip, fn_audio_set + 0x68, 0x30)[0];

    const saveCallerSig = [0x00, 0x79, 0x40, 0x08, 0xC0, 0x07, 0x58, 0xB1, 0xFF, 0xE7, 0x01, 0x20];
    const saveCaller = findExact(xip, saveCallerSig)[0];
    const fn_save_flash = decodeT32Bl(xip, saveCaller + 12);

    const audStHit = findMasked(xip, [0xC9, 0x88, 0x88, 0x42, 0x00, 0xDB], [0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0xFF])
      .find((va) => findBlsInRange(xip, va, 0x18).length > 0);
    let audio_systick_va = 0;
    for (let d = 2; d <= 0x50; d += 2) {
      const cand = (audStHit - d) >>> 0;
      const o = cand - XIP_VA_BASE;
      const prev = o >= 2 ? rd16(xip, o - 2) : 0;
      if (rd16(xip, o) === 0xB580 && (o < 2 || prev === 0 || prev === 0xBD80 || prev === 0x4770)) {
        audio_systick_va = cand;
        break;
      }
    }
    const audStSram = findMovwMovtSram(xip, audio_systick_va, 0x60);
    const reg_snd_tick = audStSram[0];
    const reg_snd_tempo_div = (audStSram[1] + 6) >>> 0;
    const fn_audio_step = findBlsInRange(xip, audStHit, 0x18)[0][1];

    const sndInitVa = findMovwMovtSram(xip, fn_audio_step, 0x20)[0];
    const reg_adc_ready_flag = (sndInitVa - 2) >>> 0;
    let fn_adc_update = 0;
    for (let o = 0; o + 0x30 <= slackLimit; o += 2) {
      if (rd16(xip, o) === 0xB580) {
        const va = (XIP_VA_BASE + o) >>> 0;
        const srams = findMovwMovtSram(xip, va, 0x34);
        if (srams.length >= 2 && srams[0] === reg_adc_ready_flag + 1 && srams[1] === reg_adc_ready_flag) {
          fn_adc_update = va;
          break;
        }
      }
    }

    const swTailSig = [0x06, 0x98, 0x47, 0xF6, 0xF0, 0x71, 0x88, 0x42];
    const tblCntSig = [0x51, 0x60, 0x04, 0x21, 0x11, 0x60];
    const set_switch_tail_va = findExact(xip, swTailSig).find((va) => bytesEq(xip, va - XIP_VA_BASE + 0x34, tblCntSig, 0, 6));
    const set_menu_tbl_va = (set_switch_tail_va + 0x2C) >>> 0;
    const set_menu_cnt_va = (set_menu_tbl_va + 0x0A) >>> 0;
    const set_menu_cnt_ref2_va = (set_switch_tail_va + 0xD6) >>> 0;
    const set_menu_tbl_ref2_va = (set_switch_tail_va + 0xE2) >>> 0;
    const set_item_sel_va = (set_switch_tail_va + 0x1A4) >>> 0;
    const set_item_sel_end = (set_item_sel_va + 0x22) >>> 0;
    const set_item_sel_skip = (set_item_sel_va + 0x64) >>> 0;

    const decodeT16B = (va) => {
      const hw = rd16(xip, va - XIP_VA_BASE);
      let imm = (hw & 0x7FF) << 1;
      if (imm & 0x800) imm -= 0x1000;
      return (va + 4 + imm) >>> 0;
    };
    const set_switch_exit = decodeT16B(set_switch_tail_va + 12);

    const stockMenuTblVa = decodeMovwMovt(xip, set_menu_tbl_va);
    const stock_mylab_settings_rows = [];
    for (let r = 0; r < 4; r++) {
      const base = (stockMenuTblVa - XIP_VA_BASE) + r * 8;
      stock_mylab_settings_rows.push([rd32(xip, base), rd32(xip, base + 4)]);
    }
    const sndSceneId = stock_mylab_settings_rows[0][1];
    const blSceneId = stock_mylab_settings_rows[1][1];

    const ptr_settings_obj = findMovwMovtSram(xip, set_switch_tail_va + 0x0E, 0x20)[0];
    const selBls = findBlsInRange(xip, set_item_sel_va, 0x44);
    const fn_set_next_scene = selBls[0][1];
    const fn_state_set = selBls[2][1];
    const fn_substate_set = (fn_state_set + 0x30) >>> 0;

    const psidBytes = Array.from('PSID_SETTING_SETSOUNDLEVEL\0', (c) => c.charCodeAt(0));
    const psidSndStr = findExact(xip, psidBytes)[0];
    const psidStrLe = [psidSndStr & 0xFF, (psidSndStr >>> 8) & 0xFF, (psidSndStr >>> 16) & 0xFF, (psidSndStr >>> 24) & 0xFF];
    const psidSndRef = findExact(xip, psidStrLe)[0];
    const scanStart = Math.max(0, (psidSndRef - XIP_VA_BASE) - 28 * 35);
    const scanEnd = Math.min(slackLimit - 28, (psidSndRef - XIP_VA_BASE) + 28 * 10);

    const findScene = (sid) => {
      for (let o = scanStart; o + 24 <= scanEnd; o += 4) {
        if (rd32(xip, o + 4) === sid) {
          const init = (rd32(xip, o + 8) & ~1) >>> 0;
          const upd = (rd32(xip, o + 12) & ~1) >>> 0;
          const draw = (rd32(xip, o + 16) & ~1) >>> 0;
          if (init >= XIP_VA_BASE && init < XIP_VA_BASE + 0x84000 && draw >= XIP_VA_BASE && draw < XIP_VA_BASE + 0x84000) {
            return [init, upd, draw];
          }
        }
      }
      throw new Error(`MyLab scene 0x${sid.toString(16)} not found`);
    };
    const [snd_scene_init, snd_scene_upd, snd_ui_draw] = findScene(sndSceneId);
    const [bl_scene_init, bl_scene_upd, bl_ui_draw] = findScene(blSceneId);

    const fn_scene_draw = findBlsInRange(xip, bl_ui_draw, 0x18)[0][1];
    const fn_spr_clear_all = (fn_scene_draw - 0x1A4) >>> 0;
    let set_ui_draw = 0;
    for (let o = 0; o + 0x18 <= slackLimit; o += 2) {
      const va = (XIP_VA_BASE + o) >>> 0;
      if (rd16(xip, o) === 0xB580 && decodeMovwMovt(xip, va + 2) === ptr_settings_obj && decodeT32Bl(xip, va + 0x0E) === fn_scene_draw) {
        set_ui_draw = va;
        break;
      }
    }

    const blInitSram = findMovwMovtSram(xip, bl_scene_init, 0xF0);
    const ptr_contrast_obj = blInitSram[0], reg_idle_base = blInitSram[1], saveBase = blInitSram[2];
    const reg_stock_cfg_byte = (saveBase + 0x0C) >>> 0;
    const reg_save_cfg = (saveBase + 0x34) >>> 0;
    const ptr_sound_obj = findMovwMovtSram(xip, snd_scene_init, 0x80)[0];
    const blInitBls = findBlsInRange(xip, bl_scene_init, 0xE0);
    const fn_spr_spawn = blInitBls[5][1];

    const firstSpawnCall = blInitBls[5][0];
    let bg_obj_id = 0x151;
    for (let back = 4; back <= 20; back += 2) {
      const o = (firstSpawnCall - back - XIP_VA_BASE) >>> 0;
      const h1 = rd16(xip, o), h2 = rd16(xip, o + 2);
      if ((h1 & 0xFBF0) === 0xF240 && (h2 & 0x8000) === 0 && ((h2 >> 8) & 0xF) === 2) {
        bg_obj_id = ((h1 & 0xF) << 12) | (((h1 >> 10) & 1) << 11) | (((h2 >> 12) & 7) << 8) | (h2 & 0xFF);
        break;
      }
    }

    const findInitSavePatch = (initVa) => {
      const base = initVa - XIP_VA_BASE;
      const tailSig = [0x00, 0x68, 0x41, 0x63, 0x08, 0x46];
      for (let rel = 0x60; rel < 0x140; rel += 2) {
        const va = (initVa + rel) >>> 0;
        if (decodeMovwMovt(xip, va) === saveBase) {
          const s = base + rel;
          for (let endRel = 0x20; endRel <= 0x44; endRel += 2) {
            if (s + endRel + 6 <= xip.length && bytesEq(xip, s + endRel, tailSig, 0, 6)) {
              return [va, (va + endRel + 6) >>> 0];
            }
          }
        }
      }
      throw new Error('MyLab save-load site in init not found');
    };
    const bl_ui_init_patch = findInitSavePatch(bl_scene_init);
    const snd_ui_init_patch = findInitSavePatch(snd_scene_init);

    const blUpdInner = findBlsInRange(xip, bl_scene_upd, 0x48)[1][1];
    const sndUpdInner = findBlsInRange(xip, snd_scene_upd, 0x48)[1][1];
    const findUpdHook = (fnVa) => {
      const base = fnVa - XIP_VA_BASE;
      let hookStart = null, btnTrig = 0, sfxPlay = 0, epi = null;
      for (let rel = 0x60; rel < 0x240; rel += 2) {
        const va = (fnVa + rel) >>> 0;
        const o = base + rel;
        if (hookStart === null && rd16(xip, o) === 0x2001) {
          const t = decodeT32Bl(xip, va + 2);
          if (t !== null) { hookStart = va; btnTrig = t; }
        }
        if (hookStart !== null && sfxPlay === 0 && rd16(xip, o) === 0x2164) {
          const t = decodeT32Bl(xip, va + 2);
          if (t !== null) sfxPlay = t;
        }
        if (rd16(xip, o) === 0xB00A && rd16(xip, o + 2) === 0xBD80) {
          epi = va;
          break;
        }
      }
      return [hookStart, epi, btnTrig, sfxPlay];
    };
    const [blUpdStart, blUpdEpi, fn_btn_trig, fn_sfx_play] = findUpdHook(blUpdInner);
    const [sndUpdStart, sndUpdEpi] = findUpdHook(sndUpdInner);

    const scratch_base = (reg_fb_ptr + 0x0C) >>> 0;
    const boot_printf_va = findExact(xip, [0x83, 0xB0, 0x80, 0xB5, 0x85, 0xB0, 0x09, 0x93, 0x08, 0x92, 0x07, 0x91, 0x03, 0x90])[0];
    const uart0_hw_init = (findExact(xip, [0x4A, 0xF2, 0x00, 0x01, 0xC4, 0xF2, 0x00, 0x01, 0x11, 0x60])[0] - 16) >>> 0;

    const uart0_bx_lr_sites = [uart0_hw_init];
    const uart0_printf_sites = [];
    const u0Off = uart0_hw_init - XIP_VA_BASE;
    const pfs = [];
    for (let rel = 0x300; rel < 0x560; rel += 2) {
      if (u0Off + rel + 4 <= xip.length && bytesEq(xip, u0Off + rel, [0x83, 0xB0, 0x80, 0xB5], 0, 4)) {
        pfs.push((uart0_hw_init + rel) >>> 0);
      }
    }
    if (pfs.length >= 2) {
      uart0_printf_sites.push(pfs[0], pfs[1]);
      if (rd16(xip, pfs[0] - 0x38 - XIP_VA_BASE) === 0xB580) uart0_bx_lr_sites.push((pfs[0] - 0x38) >>> 0);
    }
    for (const [offA, offB] of [[0x7C, 0x6C], [0xE8, 0xD8], [0x100, 0xF0]]) {
      if (rd16(xip, (uart0_hw_init + offA) - XIP_VA_BASE) === 0xB580) uart0_bx_lr_sites.push((uart0_hw_init + offA) >>> 0);
      else if (rd16(xip, (uart0_hw_init + offB) - XIP_VA_BASE) === 0xB580) uart0_bx_lr_sites.push((uart0_hw_init + offB) >>> 0);
    }

    const main_sync_start = findCallersOf(xip, fn_te_wait)[0];
    const reg_tick_80hz = findMovwMovtSram(xip, main_sync_start + 4, 0x20)[0];
    const reg_fps_stat = (reg_tick_80hz - 0x14) >>> 0;
    const main_sync_end = (main_sync_start + 0x6C) >>> 0;
    const main_adc_call = findCallersOf(xip, fn_adc_update).find((c) => c < main_sync_start && main_sync_start - c < 0x140);
    const idleHit = idleTimeoutSite(xip);
    const idle_timeouts_va = idleHit || null;
    const idle_epilogue_va = idleHit ? ((idleHit - 0x40) >>> 0) : null;

    const setup_bl_mov3_sites = [];
    const allBootContrast = [];
    for (const c of findCallersOf(xip, fn_bl_set)) {
      const co = c - XIP_VA_BASE;
      if (rd16(xip, co - 2) === 0x2003) setup_bl_mov3_sites.push((c - 2) >>> 0);
      if (c >= XIP_VA_BASE + 0x14 && findMovwMovtSram(xip, c - 0x12, 0x12).includes(saveBase)) {
        for (let back = 8; back <= 0x14; back += 2) {
          if (decodeMovwMovt(xip, c - back) === saveBase) {
            if (decodeT32Bl(xip, c + 14) === fn_audio_set) {
              allBootContrast.push([(c - back) >>> 0, (c + 18) >>> 0, true]);
            } else {
              allBootContrast.push([(c - back) >>> 0, (c + 4) >>> 0, false]);
            }
            break;
          }
        }
      }
    }
    const boot_contrast_site = allBootContrast.length ? [allBootContrast[0][0], allBootContrast[0][1]] : null;
    const boot_contrast_sound_combined = allBootContrast.length ? allBootContrast[0][2] : false;
    const extra_boot_contrast_sites = allBootContrast.slice(1);

    const allBootSound = [];
    for (const c of findCallersOf(xip, fn_audio_set)) {
      if (c >= XIP_VA_BASE + 0x14 && findMovwMovtSram(xip, c - 0x12, 0x12).includes(saveBase)) {
        for (let back = 8; back <= 0x14; back += 2) {
          if (decodeMovwMovt(xip, c - back) === saveBase) {
            allBootSound.push([(c - back) >>> 0, (c + 4) >>> 0]);
            break;
          }
        }
      }
    }
    const boot_sound_site = allBootSound.length ? allBootSound[0] : null;
    const extra_boot_sound_sites = allBootSound.slice(1);

    return {
      wave: 'MyLab', is_mylab: true, xip_file_start: MYLAB_XIP_FILE_START, xip_slack_end_va,
      fb_height: 160, pram_main_mode: false, xip_slack_va, stock_bl_lut_va, stock_bl_max_duty,
      rom_font_bitmaps, bg_obj_id, stock_settings_rows: [[0,0,0,0,0,0],[0,0,0,0,0,0],[0,0,0,0,0,0]],
      stock_mylab_settings_rows, reg_save_cfg, reg_stock_cfg_byte, reg_audio_gain, reg_idle_base,
      reg_bl_state, reg_snd_tempo_div, reg_dial_prev: 0, reg_adc_ready_flag, reg_snd_tick, reg_fps_stat,
      reg_tick_80hz, reg_fb_ptr, reg_spi_lcd_handle, ptr_settings_obj, ptr_sound_obj, ptr_contrast_obj,
      scratch_base, fn_adc_update, fn_lcd_dma_rect, fn_lcd_set_window, fn_timer_cfg_ptr, fn_timer_apply,
      fn_timer_stop, fn_btn_trig, fn_sfx_play, fn_state_set, fn_substate_set, fn_scene_draw, fn_spr_clear_all,
      fn_spr_spawn, fn_dma_busy, fn_dma_busy_inner, fn_dma_start, fn_te_wait, fn_audio_step, fn_save_flash,
      fn_spi_ready, fn_spi_reconf, fn_spi_tx, fn_gpio_set, fn_set_next_scene, fn_menu_get_item: 0,
      fn_menu_create: 0, fn_menu_set_cursor: 0, fn_menu_poll: 0, fn_menu_is_ok: 0, fn_str_lookup: 0,
      str_lookup_inner_bl: 0, fn_str_lookup_lang: 0, fn_flash_read: 0, fn_flash_erase: 0, fn_flash_write: 0, reg_lz4_stage_buf: 0,
      fn_malloc: 0, fn_free: 0, render_page_str_bl: 0,
      fn_fb_zero_fill, fn_fb_get_ptr, main_sync_start, main_sync_end, main_adc_call, dma_clear_entry,
      te_wait_loop1_nop, fb_clear_rgb, fb_layer0, fb_layer0_ret, fb_layer1, uart0_bx_lr_sites,
      uart0_printf_sites, boot_printf_va, dial_systick_va: 0, audio_systick_va, idle_epilogue_va,
      idle_timeouts_va, fn_bl_set, fn_bl_on_ubfx, boot_contrast_site, boot_contrast_sound_combined,
      extra_boot_contrast_sites, setup_bl_mov3_sites, fn_audio_set, boot_sound_site, extra_boot_sound_sites, bl_ui_init_patch,
      bl_ui_update_patch: [blUpdStart, blUpdEpi], bl_ui_draw, snd_ui_init_patch,
      snd_ui_update_patch: [sndUpdStart, sndUpdEpi], snd_ui_draw, set_menu_tbl_va, set_menu_cnt_va,
      set_menu_tbl_ref2_va, set_menu_cnt_ref2_va,
      set_item_sel_patch: [set_item_sel_va, set_item_sel_end, set_item_sel_skip],
      set_switch_tail_patch: [set_switch_tail_va, (set_switch_tail_va + 14) >>> 0, set_switch_exit],
      set_ui_draw,
      qol: null,
    };
  }

  /* ---- Thumb-2 Encoders ---- */
  const t16Nop = () => [0x00, 0xBF];
  const t16Wfi = () => [0x30, 0xBF];
  const t16BxLr = () => [0x70, 0x47];
  const t16MovsImm = (reg, imm8) => { const hw = 0x2000 | (reg << 8) | imm8; return [hw & 0xFF, hw >> 8]; };
  function t16B(fromVa, toVa) {
    const delta = toVa - (fromVa + 4);
    const hw = 0xE000 | ((delta >> 1) & 0x07FF);
    return [hw & 0xFF, hw >> 8];
  }
  function t32Branch(fromVa, toVa, isBl) {
    const d = (toVa - (fromVa + 4)) >>> 0;
    const s = (d >>> 24) & 1, i1 = (d >>> 23) & 1, i2 = (d >>> 22) & 1;
    const j1 = (1 - i1) ^ s, j2 = (1 - i2) ^ s;
    const imm10 = (d >>> 12) & 0x3FF, imm11 = (d >>> 1) & 0x7FF;
    const hw1 = 0xF000 | (s << 10) | imm10;
    const hw2 = (isBl ? 0xD000 : 0x9000) | (j1 << 13) | (j2 << 11) | imm11;
    return [hw1 & 0xFF, hw1 >> 8, hw2 & 0xFF, hw2 >> 8];
  }
  const t32Bl = (a, b) => t32Branch(a, b, true);
  const t32BW = (a, b) => t32Branch(a, b, false);
  function t32Movw(rd, imm16) {
    const hw1 = 0xF240 | (((imm16 >> 11) & 1) << 10) | ((imm16 >> 12) & 0xF);
    const hw2 = (((imm16 >> 8) & 7) << 12) | (rd << 8) | (imm16 & 0xFF);
    return [hw1 & 0xFF, hw1 >> 8, hw2 & 0xFF, hw2 >> 8];
  }
  function t32Movt(rd, imm16) {
    const hw1 = 0xF2C0 | (((imm16 >> 11) & 1) << 10) | ((imm16 >> 12) & 0xF);
    const hw2 = (((imm16 >> 8) & 7) << 12) | (rd << 8) | (imm16 & 0xFF);
    return [hw1 & 0xFF, hw1 >> 8, hw2 & 0xFF, hw2 >> 8];
  }

  function writePatchPadNops(opt, xipStart, va, endVa, code) {
    const span = endVa - va;
    if (code.length > span || ((span - code.length) & 1) !== 0) {
      throw new Error(`Patch mismatch at 0x${va.toString(16)}: len ${code.length} > span ${span}`);
    }
    const off = vaToFileAt(va, xipStart);
    opt.set(code, off);
    for (let p = off + code.length; p < off + span; p += 2) { opt[p] = 0x00; opt[p + 1] = 0xBF; }
  }

  function buildDmaLcdClear(va, fnZero, fnGetPtr, fnStart, fnBusy) {
    const c = [0x80, 0xB5];
    c.push(...t32Bl(va + c.length, fnZero));
    c.push(...t32Bl(va + c.length, fnGetPtr));
    c.push(...t32Bl(va + c.length, fnStart));
    const waitVa = va + c.length;
    c.push(...t32Bl(waitVa, fnBusy));
    c.push(0x08, 0xB1, ...t16Wfi());
    c.push(...t16B(va + c.length, waitVa));
    c.push(0x80, 0xBD);
    return c;
  }

  function anyQolEnabled(opts) {
    return Boolean(
      opts.qol_wake_catchup_fix ||
      opts.qol_auto_sitter ||
      opts.qol_sitter_day_pass ||
      opts.qol_wake_shift ||
      opts.qol_no_sitter_penalty ||
      opts.qol_alert_volume ||
      opts.qol_telemetry_hud ||
      opts.qol_travel_freeze
    );
  }

  function needsEcoMenuQol(opts) {
    return Boolean(
      opts.qol_auto_sitter ||
      opts.qol_wake_shift ||
      opts.qol_alert_volume ||
      opts.qol_telemetry_hud ||
      opts.qol_travel_freeze
    );
  }

  function needsCatchupHook(opts) {
    return Boolean(
      opts.qol_wake_catchup_fix ||
      opts.qol_auto_sitter ||
      opts.qol_sitter_day_pass ||
      opts.qol_wake_shift ||
      opts.qol_travel_freeze
    );
  }

  function qolFlagsMask(opts) {
    let f = 0;
    if (opts.qol_wake_catchup_fix) f |= QOL_F_WAKE_FIX;
    if (opts.qol_auto_sitter) f |= QOL_F_AUTO_SITTER;
    if (opts.qol_sitter_day_pass) f |= QOL_F_DAY_PASS;
    if (opts.qol_wake_shift) f |= QOL_F_WAKE_SHIFT;
    if (opts.qol_no_sitter_penalty) f |= QOL_F_NO_PENALTY;
    if (opts.qol_alert_volume) f |= QOL_F_ALERT_VOL;
    if (opts.qol_telemetry_hud) f |= QOL_F_TELEMETRY_HUD;
    if (opts.qol_travel_freeze) f |= QOL_F_TRAVEL_FREEZE;
    return f >>> 0;
  }

  function populateEcoConfig(payload, syms, opts, w1AdcTrampVa, catchupTrampVa) {
    let feat = 0;
    if (opts.power_core) feat |= FEAT_POWER_CORE;
    if (opts.profile === 'stock_visuals') feat |= FEAT_STOCK_VISUALS;
    if (opts.fine_ui_eco) feat |= FEAT_FINE_UI_ECO;
    if (syms.pram_main_mode) feat |= FEAT_WAVE1_PRAM;
    if (syms.is_mylab) feat |= FEAT_MYLAB;

    wr32(payload, 0x008, feat);
    wr32(payload, 0x00C, syms.bg_obj_id);
    wr32(payload, 0x010, syms.reg_save_cfg);
    wr32(payload, 0x014, syms.reg_audio_gain);
    wr32(payload, 0x018, syms.reg_idle_base);
    wr32(payload, 0x01C, syms.reg_bl_state);
    wr32(payload, 0x020, syms.reg_snd_tempo_div);
    wr32(payload, 0x024, syms.reg_dial_prev);
    wr32(payload, 0x028, syms.reg_adc_ready_flag);
    wr32(payload, 0x02C, syms.reg_snd_tick);
    wr32(payload, 0x030, syms.reg_fps_stat);
    wr32(payload, 0x034, syms.reg_tick_80hz);
    wr32(payload, 0x038, syms.reg_fb_ptr);
    wr32(payload, 0x03C, syms.reg_spi_lcd_handle);
    wr32(payload, 0x040, syms.ptr_settings_obj);
    wr32(payload, 0x044, syms.ptr_sound_obj);
    wr32(payload, 0x048, syms.ptr_contrast_obj);
    wr32(payload, 0x04C, syms.rom_font_bitmaps);
    wr32(payload, 0x050, syms.scratch_base);

    const thumb = (va) => (va === 0 ? 0 : (va | 1) >>> 0);
    wr32(payload, 0x054, thumb(w1AdcTrampVa ?? syms.fn_adc_update));
    wr32(payload, 0x058, thumb(syms.fn_lcd_dma_rect));
    wr32(payload, 0x05C, thumb(syms.fn_lcd_set_window));
    wr32(payload, 0x060, thumb(syms.fn_timer_cfg_ptr));
    wr32(payload, 0x064, thumb(syms.fn_timer_apply));
    wr32(payload, 0x068, thumb(syms.fn_timer_stop));
    wr32(payload, 0x06C, thumb(syms.fn_btn_trig));
    wr32(payload, 0x070, thumb(syms.fn_sfx_play));
    wr32(payload, 0x074, thumb(syms.fn_state_set));
    wr32(payload, 0x078, thumb(syms.fn_substate_set));
    wr32(payload, 0x07C, thumb(syms.fn_scene_draw));
    wr32(payload, 0x080, thumb(syms.fn_spr_clear_all));
    wr32(payload, 0x084, thumb(syms.fn_spr_spawn));
    wr32(payload, 0x088, thumb(syms.fn_dma_busy));
    wr32(payload, 0x08C, thumb(syms.fn_dma_busy_inner));
    wr32(payload, 0x090, thumb(syms.fn_te_wait));
    wr32(payload, 0x094, thumb(syms.fn_audio_step));
    wr32(payload, 0x098, thumb(syms.fn_save_flash));
    wr32(payload, 0x09C, thumb(syms.fn_spi_ready));
    wr32(payload, 0x0A0, thumb(syms.fn_spi_reconf));
    wr32(payload, 0x0A4, thumb(syms.fn_spi_tx));
    wr32(payload, 0x0A8, thumb(syms.fn_gpio_set));
    wr32(payload, 0x0AC, thumb(syms.fn_set_next_scene));
    wr32(payload, 0x0B0, thumb(syms.fn_menu_get_item));
    wr32(payload, 0x0B4, 0);

    wr16(payload, OFF_FB_HEIGHT, syms.fb_height);
    wr32(payload, OFF_REG_STOCK_CFG_BYTE, syms.reg_stock_cfg_byte);
    if (!opts.fine_ui_eco) wr32(payload, OFF_FN_STOCK_BL_SET, thumb(syms.fn_bl_set));

    if (syms.is_mylab) {
      for (let i = 0; i < 16; i++) wr16(payload, 0x0B8 + i * 2, MYLAB_FINE_BL_LUT[i]);
      const fpsStrs = [[0x32, 0x30, 0, 0], [0x31, 0x35, 0, 0], [0x31, 0x32, 0, 0]];
      for (let i = 0; i < 3; i++) payload.set(fpsStrs[i], OFF_STR_FPS_VAL + i * 4);
      for (let r = 0; r < 4; r++) {
        wr32(payload, OFF_SETTINGS_MENU_TABLE_MYLAB + r * 8, syms.stock_mylab_settings_rows[r][0]);
        wr32(payload, OFF_SETTINGS_MENU_TABLE_MYLAB + r * 8 + 4, syms.stock_mylab_settings_rows[r][1]);
      }
      wr32(payload, OFF_SETTINGS_MENU_TABLE_MYLAB + 4 * 8, 9);
      wr32(payload, OFF_SETTINGS_MENU_TABLE_MYLAB + 4 * 8 + 4, 0);
    } else {
      wr16(payload, 0x0B8 + 15 * 2, syms.stock_bl_max_duty);
      for (let r = 0; r < 3; r++) {
        for (let c = 0; c < 6; c++) {
          wr16(payload, OFF_SETTINGS_MENU_TABLE + (r * 6 + c) * 2, syms.stock_settings_rows[r][c]);
          wr16(payload, OFF_SETTINGS_MENU_TABLE_EXT + (r * 6 + c) * 2, syms.stock_settings_rows[r][c]);
        }
      }
      const ecoRow = [49, 0, 0, 0, 0, 0];
      const progRow = [0x80FF, 0, 0, 0, 0, 0];
      for (let c = 0; c < 6; c++) {
        wr16(payload, OFF_SETTINGS_MENU_TABLE + (3 * 6 + c) * 2, ecoRow[c]);
        wr16(payload, OFF_SETTINGS_MENU_TABLE_EXT + (3 * 6 + c) * 2, ecoRow[c]);
        wr16(payload, OFF_SETTINGS_MENU_TABLE_EXT + (4 * 6 + c) * 2, progRow[c]);
      }
    }

    if (!syms.is_mylab && (anyQolEnabled(opts) || hasProgramsEnabled(opts))) {
      const q = syms.qol;
      if (!q) throw new Error('Paradise QoL symbols unavailable.');
      wr32(payload, OFF_QOL_FLAGS, qolFlagsMask(opts));
      wr32(payload, OFF_QOL_RESERVED, 0);
      wr32(payload, OFF_REG_SITTER_STATE, q.reg_sitter_state);
      wr32(payload, OFF_REG_CARE_MISS, q.reg_care_miss);
      wr32(payload, OFF_REG_BIO_FUEL, q.reg_bio_fuel);
      wr32(payload, OFF_REG_RTC_LAST, q.reg_rtc_last);
      wr32(payload, OFF_REG_RTC_NOW, q.reg_rtc_now);
      wr32(payload, OFF_FN_BATT_GET, thumb(q.fn_batt_get));
      wr32(payload, OFF_FN_GET_GP, thumb(q.fn_get_gp));
      wr32(payload, OFF_FN_SPEND_GP, thumb(q.fn_spend_gp));
      wr32(payload, OFF_FN_RTC_READ, thumb(q.fn_rtc_read));
      wr32(payload, OFF_FN_RTC_TO_EPOCH, thumb(q.fn_rtc_to_epoch));
      wr32(payload, OFF_FN_EVENT_DONE, thumb(q.fn_event_done));
      wr32(payload, OFF_FN_EVENT_CLEAR, thumb(q.fn_event_clear));
      wr32(payload, OFF_FN_EVENT_REQ, thumb(q.fn_event_req));
      wr32(payload, OFF_FN_GET_CHARA_INFO, thumb(q.fn_get_chara_info));
      wr32(payload, OFF_FN_CARE_TICK, thumb(q.fn_care_tick));
      wr32(payload, OFF_FN_DAILY_ROLLOVER, thumb(q.fn_daily_rollover));
      wr32(payload, OFF_FN_CATCHUP_ORIG, thumb(catchupTrampVa || 0));
      wr32(payload, OFF_FN_ADD_HAPPY, thumb(q.fn_add_happy));
      wr32(payload, OFF_FN_IS_EV_REQUESTED, thumb(q.fn_is_ev_requested));
      wr32(payload, OFF_FN_IS_EV_PENDING, thumb(q.fn_is_ev_pending));
    }
    let appsFlags = 0;
    if (opts.deflate_sprites && syms.fn_lz4_decompress && syms.lz4_call_plain_va && syms.lz4_call_xor_va) {
      wr32(payload, OFF_FN_LZ4_DECOMPRESS, syms.fn_lz4_decompress >>> 0);
      appsFlags |= APP_F_DEFLATE_CODEC;
    }
    if (!syms.is_mylab && opts.fine_ui_eco) {
      if (opts.app_totp_vault) appsFlags |= APP_F_TOTP_VAULT;
      if (opts.app_pico8) appsFlags |= APP_F_PICO8;
      appsFlags |= suiteFlags(opts);
    }
    wr32(payload, OFF_APPS_FLAGS, appsFlags >>> 0);
    if (!syms.is_mylab && opts.fine_ui_eco) {
      wr32(payload, OFF_FN_MENU_CREATE, thumb(syms.fn_menu_create));
      wr32(payload, OFF_FN_MENU_SET_CURSOR, thumb(syms.fn_menu_set_cursor));
      wr32(payload, OFF_FN_MENU_POLL, thumb(syms.fn_menu_poll));
      wr32(payload, OFF_FN_MENU_IS_OK, thumb(syms.fn_menu_is_ok));
      wr32(payload, OFF_FN_STR_LOOKUP, thumb(syms.fn_str_lookup));
      wr32(payload, OFF_FN_MALLOC, thumb(syms.fn_malloc));
      wr32(payload, OFF_FN_FREE, thumb(syms.fn_free));
      if (syms.fn_str_lookup_lang) wr32(payload, OFF_FN_STR_LOOKUP_LANG, thumb(syms.fn_str_lookup_lang));
      if (syms.fn_flash_read) wr32(payload, OFF_FN_FLASH_READ, thumb(syms.fn_flash_read));
      if (syms.fn_flash_erase) wr32(payload, OFF_FN_FLASH_ERASE, thumb(syms.fn_flash_erase));
      if (syms.fn_flash_write) wr32(payload, OFF_FN_FLASH_WRITE, thumb(syms.fn_flash_write));
      wr32(payload, OFF_REG_LZ4_STAGE_BUF, syms.reg_lz4_stage_buf >>> 0);
      wr32(payload, OFF_TOTP_VAULT_FLASH_ADDR, TOTP_VAULT_FLASH_ADDR >>> 0);
      payload[OFF_TOTP_PIN_ENABLED] = opts.totp_pin_enabled ? 1 : 0;
      const utcOff = typeof opts.totp_utc_off === 'number' ? opts.totp_utc_off : -8;
      payload[OFF_TOTP_UTC_OFF] = utcOff & 0xFF;
      const pinArr = parsePin4(opts.totp_pin || '0000');
      const chk = sha1PinKdf(pinArr, 0x43); // 'C'
      for (let i = 0; i < 4; i++) payload[OFF_TOTP_PIN_HASH + i] = chk[i];
    }
  }

  // ---- Clean-Room SHA-1 + HMAC-SHA1 + RFC 6238 TOTP + Base32 + CRC32 (matches patcher.rs & eco_totp.h) ----
  function sha1Raw(msg) {
    let h0 = 0x67452301, h1 = 0xEFCDAB89, h2 = 0x98BADCFE, h3 = 0x10325476, h4 = 0xC3D2E1F0;
    const len = msg.length;
    const padLen = ((len + 9 + 63) & ~63);
    const buf = new Uint8Array(padLen);
    buf.set(msg);
    buf[len] = 0x80;
    const dv = new DataView(buf.buffer);
    dv.setUint32(padLen - 8, Math.floor((len * 8) / 0x100000000), false);
    dv.setUint32(padLen - 4, (len * 8) >>> 0, false);
    const w = new Uint32Array(80);
    const rol = (v, n) => ((v << n) | (v >>> (32 - n))) >>> 0;
    for (let o = 0; o < padLen; o += 64) {
      for (let i = 0; i < 16; i++) w[i] = dv.getUint32(o + i * 4, false);
      for (let i = 16; i < 80; i++) w[i] = rol(w[i-3] ^ w[i-8] ^ w[i-14] ^ w[i-16], 1);
      let a = h0, b = h1, c = h2, d = h3, e = h4;
      for (let i = 0; i < 80; i++) {
        let f, k;
        if (i < 20) { f = (b & c) | ((~b) & d); k = 0x5A827999; }
        else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1; }
        else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
        else { f = b ^ c ^ d; k = 0xCA62C1D6; }
        const t = (rol(a, 5) + f + e + k + w[i]) >>> 0;
        e = d; d = c; c = rol(b, 30); b = a; a = t;
      }
      h0 = (h0 + a) >>> 0; h1 = (h1 + b) >>> 0; h2 = (h2 + c) >>> 0; h3 = (h3 + d) >>> 0; h4 = (h4 + e) >>> 0;
    }
    const out = new Uint8Array(20);
    const odv = new DataView(out.buffer);
    odv.setUint32(0, h0, false); odv.setUint32(4, h1, false); odv.setUint32(8, h2, false);
    odv.setUint32(12, h3, false); odv.setUint32(16, h4, false);
    return out;
  }

  function hmacSha1(key, msg) {
    const kbuf = new Uint8Array(64);
    if (key.length > 64) kbuf.set(sha1Raw(key));
    else kbuf.set(key);
    const inner = new Uint8Array(64 + msg.length);
    for (let i = 0; i < 64; i++) inner[i] = kbuf[i] ^ 0x36;
    inner.set(msg, 64);
    const ih = sha1Raw(inner);
    const outer = new Uint8Array(84);
    for (let i = 0; i < 64; i++) outer[i] = kbuf[i] ^ 0x5C;
    outer.set(ih, 64);
    return sha1Raw(outer);
  }

  function parsePin4(s) {
    const p = [0, 0, 0, 0];
    let k = 0;
    for (let i = 0; i < (s || '').length && k < 4; i++) {
      const c = s.charCodeAt(i);
      if (c >= 48 && c <= 57) p[k++] = c - 48;
    }
    return p;
  }

  function sha1PinKdf(pin, modeByte) {
    const buf = new Uint8Array(13);
    const pfx = 'PECO-2FA';
    for (let i = 0; i < 8; i++) buf[i] = pfx.charCodeAt(i);
    buf[8] = modeByte;
    for (let i = 0; i < 4; i++) buf[9 + i] = 48 + (pin[i] % 10);
    return sha1Raw(buf);
  }

  function decodeBase32(str) {
    const normalized = (str || '').replace(/[\s-]/g, '').toUpperCase();
    if (!/^[A-Z2-7]+={0,6}$/.test(normalized)) return new Uint8Array(0);
    const key = normalized.replace(/=+$/, '');
    if (key.length > 32 || [1, 3, 6].includes(key.length % 8)
        || (normalized.length !== key.length && normalized.length % 8 !== 0)) {
      return new Uint8Array(0);
    }
    let acc = 0, bits = 0;
    const out = [];
    for (let i = 0; i < key.length; i++) {
      const c = key.charCodeAt(i);
      const v = c >= 65 ? c - 65 : c - 50 + 26;
      acc = (acc << 5) | v;
      bits += 5;
      if (bits >= 8) {
        bits -= 8;
        out.push((acc >> bits) & 0xFF);
      }
    }
    return new Uint8Array((acc & ((1 << bits) - 1)) ? [] : out);
  }

  function computeTotpNow(base32Secret, nowSec) {
    const sec = decodeBase32(base32Secret);
    if (!sec.length) return { code: '------', rem: 0, valid: false };
    const ts = typeof nowSec === 'number' ? nowSec : Math.floor(Date.now() / 1000);
    const step = Math.floor(ts / 30);
    const ctr = new Uint8Array(8);
    const dv = new DataView(ctr.buffer);
    dv.setUint32(0, Math.floor(step / 0x100000000), false);
    dv.setUint32(4, step >>> 0, false);
    const mac = hmacSha1(sec, ctr);
    const off = mac[19] & 0x0F;
    const bin = ((mac[off] & 0x7F) << 24) | (mac[off+1] << 16) | (mac[off+2] << 8) | mac[off+3];
    const code = String((bin >>> 0) % 1000000).padStart(6, '0');
    return { code, rem: 30 - (ts % 30), valid: true, bytes: sec.length };
  }

  function crc32Ieee(bytes) {
    let crc = 0xFFFFFFFF;
    for (let i = 0; i < bytes.length; i++) {
      crc ^= bytes[i];
      for (let b = 0; b < 8; b++) crc = (crc >>> 1) ^ (0xEDB88320 & (-(crc & 1)));
    }
    return (~crc) >>> 0;
  }

  function buildTotpVault512(opts) {
    const v = new Uint8Array(512);
    const dv = new DataView(v.buffer);
    v[0] = 0x54; v[1] = 0x32; v[2] = 0x46; v[3] = 0x41; // "T2FA"
    v[4] = 2;
    v[5] = opts.totp_pin_enabled ? 1 : 0;
    const utcOff = typeof opts.totp_utc_off === 'number' ? opts.totp_utc_off : -8;
    v[6] = utcOff & 0xFF;
    const pin = parsePin4(opts.totp_pin || '0000');
    if (opts.totp_pin_enabled) {
      const chk = sha1PinKdf(pin, 0x43);
      for (let i = 0; i < 4; i++) v[8 + i] = chk[i];
    }
    const ks = opts.totp_pin_enabled ? sha1PinKdf(pin, 0x4B) : new Uint8Array(20);
    let cnt = 0;
    for (const acct of (opts.totp_accounts || []).slice(0, 8)) {
      const dec = decodeBase32(acct.base32_secret || acct.secret || '');
      if (!dec.length) throw new Error('Each 2FA account needs a valid Base32 secret of up to 32 characters.');
      const base = 0x0C + cnt * 36;
      const lbl = (acct.label || '').trim().toUpperCase().slice(0, 10);
      for (let j = 0; j < lbl.length; j++) v[base + j] = lbl.charCodeAt(j) & 0xFF;
      for (let j = 0; j < Math.min(dec.length, 20); j++) v[base + 12 + j] = dec[j] ^ ks[j];
      v[base + 32] = Math.min(dec.length, 20);
      cnt++;
    }
    v[7] = cnt;
    dv.setUint32(0x12C, crc32Ieee(v.subarray(0, 0x12C)), true);
    return v;
  }

  // Only carry forward the Paradise save region. Never stack patches or copy XIP.
  function withBackupSave(stock, base, backup, source) {
    if (stock.length !== ROM_SIZE || backup.length !== ROM_SIZE ||
        base.wave === 'MyLab' || base.wave !== source.wave || base.edition !== source.edition ||
        !base.arc2_checksum_ok || !source.arc2_checksum_ok || base.already_patched ||
        !source.already_patched || !bytesEq(stock, 0, backup, 0, 0x11000) ||
        !bytesEq(stock, 0x110000, backup, 0x110000, 0x1000)) {
      throw new Error('Choose the original 16 MiB file from the same Tama. Its edition and protected regions must match the backup.');
    }
    const copy = stock.slice();
    copy.set(backup.subarray(SAVE_AREA_START), SAVE_AREA_START);
    return copy;
  }

  async function supportsNightDownload(rom) {
    return await sha256Hex(rom.subarray(0x11000, 0x110000)) === 'f863691a478729a73b3c7678dc7b1292a985a171c6b8bab560ed1ddd203f0a88';
  }

  async function inspectRom(rom) {
    validateSonixRom(rom);
    const mylab = isMyLabRom(rom);
    const arcOff = mylab ? MYLAB_MAIN_ARC2_OFFSET : ARC2_MAIN_OFFSET;
    const saveStart = mylab ? MYLAB_SAVE_AREA_START : SAVE_AREA_START;
    const arc = parseArc2(rom.subarray(0, saveStart), arcOff);
    if (!arc.checksumOk || arc.sections.length < 3) throw new Error('Invalid resource archive checksum or section count.');
    const sec0 = arc.sections[0].data, sec1 = arc.sections[1].data, sec2 = arc.sections[2].data;
    const tbls = parseSec0Subtables(sec0);
    const sec2Arc = parseArc2(sec2, 0);
    const fonts = parseFontTables(sec0);

    const spriteOffsets = readSpriteOffsets(sec1);
    const spriteCount = spriteOffsets.length;
    const offs = [...new Set(spriteOffsets)].sort((a, b) => a - b);
    let fontTotal = 0;
    for (const ft of fonts) {
      const o = spriteOffsets[ft.spr_id];
      const pos = offs.indexOf(o);
      if (pos >= 0) fontTotal += (pos + 1 < offs.length ? offs[pos + 1] : sec1.length) - o;
    }

    let xipUsed = xipUsedEnd(rom);
    let xipSlack = (XIP_FILE_END - XIP_FILE_START) - xipUsed;
    if (mylab) {
      let end = 0x87000;
      while (end > 0 && rom[MYLAB_XIP_FILE_START + end - 1] === 0xFF) end--;
      xipUsed = end;
      xipSlack = 0x87000 - end;
    }
    let alreadyPatched = false;
    const scanS = mylab ? MYLAB_XIP_FILE_START : XIP_FILE_START;
    const scanE = mylab ? MYLAB_XIP_FILE_START + 0x87000 : XIP_FILE_END;
    for (let i = scanS; i + 4 <= scanE; i++) {
      if (rom[i] === 0x50 && rom[i + 1] === 0x45 && rom[i + 2] === 0x43 && rom[i + 3] === 0x4F) { alreadyPatched = true; break; }
    }

    let wave = mylab ? 'MyLab' : (spriteCount >= 2500 ? 'Wave3' : spriteCount >= 1900 ? 'Wave2' : 'Wave1');
    let stockBlMax = mylab ? 160 : 316, pramMain = wave === 'Wave1';
    try {
      const syms = resolveSymbols(rom);
      wave = syms.wave;
      stockBlMax = syms.stock_bl_max_duty;
      pramMain = syms.pram_main_mode;
    } catch (_) {}

    const languageSizes = sec2Arc.sections.map((s, i) => [ALL_LANG_CODES[i] || '?', s.raw_sz]);
    const hasActiveTbl12 = tbls[12] ? tbls[12].some((b) => b !== 0) : false;
    let hasLz4Sprites = false;
    for (let i = 0; i < offs.length; i++) {
      const o = offs[i];
      const nxt = i + 1 < offs.length ? offs[i + 1] : sec1.length;
      if (nxt - o >= 5 && (sec1[o + 4] & 0x08) !== 0) {
        hasLz4Sprites = true;
        break;
      }
    }

    return {
      edition: mylab ? 'Tamagotchi MyLab (128x160 Companion)' : detectEdition(rom, spriteCount, wave),
      wave,
      wave_label: waveLabel(wave),
      sha256: await sha256Hex(rom),
      xip_used_bytes: xipUsed,
      xip_slack_bytes: xipSlack,
      arc2_offset: arcOff,
      save_area_start: saveStart,
      flash_budget_bytes: Math.max(0, saveStart - arcOff),
      arc2_total_bytes: arc.totalSize,
      arc2_checksum_ok: arc.checksumOk,
      sprite_count: spriteCount,
      has_lz4_sprites: hasLz4Sprites,
      language_count: sec2Arc.sections.length,
      language_sizes: languageSizes,
      font_total_bytes: fontTotal,
      free_flash_before_saves: Math.max(0, saveStart - (arcOff + arc.totalSize)),
      has_active_tbl12: hasActiveTbl12,
      stock_bl_max_duty: stockBlMax,
      pram_main_mode: pramMain,
      already_patched: alreadyPatched,
    };
  }

  // Match program_font in patcher.rs. The ROM supplies its own 12 px glyphs.
  function programFont(sec0, sec1) {
    const font = parseFontTables(sec0)[2];
    if (font.w !== 12 || font.h !== 12 || font.spr_id * 4 + 4 > sec1.length) return null;
    const b = sec1.subarray(rd32(sec1, font.spr_id * 4));
    if (b.length < 24 || !(b[4] & 8) || b[5] !== 1 || b[8] !== 16 || b[9] !== 16) return null;
    const data = b.subarray(rd32(b, 20));
    const rows = new Uint8Array(38 * 24);
    for (let frame = 0x131; frame < 0x157; frame++) {
      if (frame * 8 + 8 > data.length) return null;
      const start = rd32(data, frame * 8), size = rd32(data, frame * 8 + 4);
      if (size > 128 || start + size > data.length) return null;
      let raw;
      try { raw = decodeLz4Block(data.subarray(start, start + size), 0x53); }
      catch { return null; }
      if (raw.length !== 64) return null;
      for (let y = 3; y < 15; y++) {
        let row = 0;
        for (let x = 2; x < 14; x++)
          if (((raw[y * 4 + (x >> 2)] >> ((x % 4) * 2)) & 3) === 2) row |= 1 << (x - 2);
        wr16(rows, (frame - 0x131) * 24 + (y - 3) * 2, row);
      }
    }
    return rows;
  }

  function planXipLayout(capacity, prefix, payload, font, p8, anki, media) {
    const align = (n) => (n + 3) & ~3;
    const endFor = (fontBytes, cartBytes) => {
      const fontOffset = prefix + payload + (cartBytes ? align(payload) - payload : 0);
      const p8Offset = fontOffset + fontBytes;
      const afterCarts = p8Offset + cartBytes;
      const ankiOffset = anki ? align(afterCarts) : afterCarts;
      const afterDeck = ankiOffset + anki;
      const mediaOffset = media ? align(afterDeck) : afterDeck;
      return { fontOffset, p8Offset, ankiOffset, mediaOffset, used: mediaOffset + media };
    };
    const fontBytes = endFor(font, p8).used <= capacity ? font : 0;
    const result = endFor(fontBytes, p8);
    let low = 0, high = capacity;
    while (low < high) {
      const mid = Math.ceil((low + high) / 2);
      if (endFor(0, mid).used <= capacity) low = mid;
      else high = mid - 1;
    }
    return { ...result, capacity, payload, prefix, font: fontBytes, p8, anki, media,
      padding: result.used - prefix - payload - fontBytes - p8 - anki - media, cartCapacity: low };
  }

  function compileProgramCarts(opts) {
    const p8 = root.ParadiseP8 || (typeof require === 'function' ? require('./p8-compiler.js') : null);
    if (!p8) throw new Error('p8-compiler.js not loaded');
    const carts = opts.p8_cart_blobs;
    const maps = opts.p8_controls || [];
    if (maps.length && maps.length !== carts.length) throw new Error('Expected one control map per cartridge.');
    const compiled = carts.map((item, i) => {
      const [name, blob] = Array.isArray(item) ? item : [item.name, item.bytes];
      return p8.compileP8Cart(p8.parseP8Cart(blob, name), maps[i]);
    });
    return p8.buildP8Bank(compiled);
  }

  async function patchRom(origRom, opts, payloadOverride) {
    validateSonixRom(origRom);
    const mylab = isMyLabRom(origRom);
    const arcOff = mylab ? MYLAB_MAIN_ARC2_OFFSET : ARC2_MAIN_OFFSET;
    const saveStart = mylab ? MYLAB_SAVE_AREA_START : SAVE_AREA_START;
    const inputSha256 = await sha256Hex(origRom);
    const opt = new Uint8Array(origRom);
    const hooksApplied = [];

    if (opts.fine_ui_eco && (!opts.power_core || opts.profile !== 'safe_max_v3')) {
      throw new Error('Fine UI requires the Safe-Max Power Engine.');
    }
    if (needsEcoMenuQol(opts) && !opts.fine_ui_eco) {
      throw new Error('On-device QoL menus (Auto Sitter / Sleep-In Schedule / Alert Volume / Telemetry HUD / Travel Freeze) require Fine Controls & Native ECO Menu.');
    }
    if (mylab && anyQolEnabled(opts)) {
      throw new Error('Paradise QoL options apply only to Tamagotchi Paradise (Wave 1/2/3), not MyLab.');
    }
    if ((hasProgramsEnabled(opts)) && (!opts.fine_ui_eco || mylab)) {
      throw new Error('2FA Vault and PICO-8 apps require Paradise Fine Controls & Native ECO Menu.');
    }
    const origArc = parseArc2(origRom.subarray(0, saveStart), arcOff);
    if (!origArc.checksumOk || origArc.sections.length < 3) throw new Error('Invalid resource archive checksum or section count.');
    const wantXip = (opts.profile !== 'space_compactor' && opts.power_core)
      || (!mylab && anyQolEnabled(opts))
      || (!mylab && (opts.deflate_sprites || hasProgramsEnabled(opts)));
    let syms = null;
    if (wantXip) syms = resolveSymbols(origRom);
    else { try { syms = resolveSymbols(origRom); } catch (_) {} }

    let xipSlackAdded = 0;
    let deflateHookInstalled = false;
    if (wantXip) {
      if ((hasProgramsEnabled(opts)) && (syms.wave !== 'Wave3' || !syms.fn_malloc || !syms.fn_free ||
          ((opts.app_pico8 || suiteFlags(opts)) && syms.reg_lz4_stage_buf !== 0x180013d0) ||
          (opts.app_totp_vault && (!syms.fn_flash_read || !syms.fn_flash_erase || !syms.fn_flash_write ||
            !syms.qol?.fn_rtc_read || !syms.qol?.reg_rtc_now)))) {
        throw new Error('Programs requires the supported Wave 3 memory layout and hardware routines.');
      }
      if (opts.power_core && !syms.pram_main_mode && opts.profile !== 'stock_visuals' && !syms.idle_timeouts_va)
        throw new Error('Cannot verify the dim and sleep routines in this firmware.');
      const payloadBaseBin = await loadEcoPayload(payloadOverride);
      const xipBase = syms.xip_file_start;
      const va2f = (va) => vaToFileAt(va, xipBase);
      let curVa = syms.xip_slack_va;
      const slackFileStart = va2f(curVa);
      const slackFileEnd = va2f(syms.xip_slack_end_va);
      for (let i = slackFileStart; i < slackFileEnd; i++) {
        if (origRom[i] !== 0xFF) throw new Error('XIP slack region is not erased (0xFF); ROM may already be patched.');
      }

      const slack = [];
      let dmaClrVa = null;
      if (syms.dma_clear_entry !== null && syms.fn_fb_get_ptr !== 0) {
        dmaClrVa = curVa;
        const c = buildDmaLcdClear(dmaClrVa, syms.fn_fb_zero_fill, syms.fn_fb_get_ptr, syms.fn_dma_start, syms.fn_dma_busy);
        slack.push(...c); curVa += c.length;
      }

      let w1AdcTrampVa = null;
      if (syms.pram_main_mode) {
        w1AdcTrampVa = curVa;
        const off = va2f(syms.fn_adc_update);
        slack.push(origRom[off], origRom[off + 1], origRom[off + 2], origRom[off + 3]);
        slack.push(...t32BW(w1AdcTrampVa + 4, syms.fn_adc_update + 4));
        curVa += 8;
      }

      const idleDimTrampVa = curVa;
      const idleTrampIdx = slack.length;
      slack.push(0, 0, 0, 0, 0, 0, 0, 0); curVa += 8;

      let catchupTrampVa = null;
      if (!syms.is_mylab && needsCatchupHook(opts)) {
        const q = syms.qol;
        catchupTrampVa = curVa;
        const off = va2f(q.fn_catchup);
        slack.push(origRom[off], origRom[off + 1], origRom[off + 2], origRom[off + 3]);
        slack.push(...t32BW(catchupTrampVa + 4, q.fn_catchup + 4));
        curVa += 8;
      }

      while ((curVa & 3) !== 0) { slack.push(0xFF); curVa++; }
      const payloadVa = curVa;
      // Buffer.slice aliases the source in Node. Always own the patch buffer.
      let payload = new Uint8Array(payloadBaseBin);
      populateEcoConfig(payload, syms, opts, w1AdcTrampVa, catchupTrampVa);

      // Optional Real PICO-8 Multi-Cart Bank (`P8BK`) appended right after eco_payload.bin in XIP slack!
      let p8BankBytes = null;
      if (!syms.is_mylab && opts.fine_ui_eco && opts.app_pico8 && opts.p8_cart_blobs?.length) {
        p8BankBytes = compileProgramCarts(opts);
      }

      const font = hasProgramsEnabled(opts) ? programFont(origArc.sections[0].data, origArc.sections[1].data) : null;
      const layout = planXipLayout(slackFileEnd - slackFileStart, slack.length, payload.length,
        font?.length || 0, p8BankBytes?.length || 0, opts.anki_bank_bytes?.length || 0, opts.media_bank_bytes?.length || 0);
      if (layout.used > layout.capacity) {
        throw new Error(`Payload (${layout.used} B) exceeds safe XIP slack window (${layout.capacity} B)`);
      }
      const payloadStart = slack.length;
      if (layout.font) wr32(payload, 0x45c, payloadVa + layout.fontOffset - payloadStart);
      if (layout.p8) wr32(payload, OFF_P8_BANK_VA, payloadVa + layout.p8Offset - payloadStart);
      for (let i = 0; i < payload.length; i++) slack.push(payload[i]);
      while (slack.length < layout.fontOffset) slack.push(255);
      if (layout.font) for (const byte of font) slack.push(byte);
      if (p8BankBytes) {
        for (let i = 0; i < p8BankBytes.length; i++) slack.push(p8BankBytes[i]);
      }

      for (const [key,offset] of [['anki',0x460],['media',0x464]]) {
        const data = opts[key+'_bank_bytes'];
        if (!data?.length) continue;
        if (!opts['app_'+key]) throw new Error('Enable the program before adding its file.');
        validateProgramBank(key,data);
        const bankOffset = layout[key + 'Offset'];
        while (slack.length < bankOffset) slack.push(255);
        wr32(slack,payloadStart+offset,payloadVa+bankOffset-payloadStart);
        for (const byte of data) slack.push(byte);
      }

      const idleTramp = [...t32Bl(idleDimTrampVa, payloadVa + OFF_V2_IDLE_DIM_HOOK), 0x06, 0xB0, 0x80, 0xBD];
      for (let i = 0; i < 8; i++) slack[idleTrampIdx + i] = idleTramp[i];

      if (slack.length !== layout.used) throw new Error('XIP layout changed while building.');
      xipSlackAdded = slack.length;
      opt.set(slack, slackFileStart);

      if (opts.power_core) {
        if (!syms.pram_main_mode) {
          if (syms.main_sync_start !== null && syms.main_sync_end !== null) {
            writePatchPadNops(opt, xipBase, syms.main_sync_start, syms.main_sync_end, [
              ...t32Bl(syms.main_sync_start, payloadVa + OFF_V2_DIRTY_SYNC_AND_BLIT),
              ...t16B(syms.main_sync_start + 4, syms.main_sync_end),
            ]);
            hooksApplied.push('32-strip dirty-rect partial LCD blit + adaptive WFI');
          }
          writePatchPadNops(opt, xipBase, syms.fn_dma_start, syms.fn_dma_start + 0x1A, t32BW(syms.fn_dma_start, payloadVa + OFF_V2_DMA_START_GUARD));
          hooksApplied.push('ST7735S full-window DMA guard');
          if (syms.main_adc_call !== null) {
            opt.set(t32Bl(syms.main_adc_call, payloadVa + OFF_V2_ADC_POWER_GATE_HOOK), va2f(syms.main_adc_call));
            hooksApplied.push('True SAR ADC HW power-gating (93.3% OFF)');
          }
        } else {
          writePatchPadNops(opt, xipBase, syms.fn_dma_busy, syms.fn_dma_busy + 8, t32BW(syms.fn_dma_busy, payloadVa + OFF_V2_W1_DMA_BUSY_WFI));
          writePatchPadNops(opt, xipBase, syms.fn_dma_start, syms.fn_dma_start + 0x1A, t32BW(syms.fn_dma_start, payloadVa + OFF_V2_W1_DMA_START_DIRTY));
          opt.set(t32BW(syms.fn_adc_update, payloadVa + OFF_V2_ADC_POWER_GATE_HOOK), va2f(syms.fn_adc_update));
          hooksApplied.push('Wave 1 XIP-entry DMA WFI + 32-strip + SAR ADC HW gate');
        }

        const teOff = va2f(syms.te_wait_loop1_nop);
        if (opt[teOff] === 0x00 && opt[teOff + 1] === 0xBF) {
          opt.set(t16Wfi(), teOff);
          hooksApplied.push('TE sync Loop-1 WFI');
        }
        if (syms.dma_clear_entry !== null && dmaClrVa !== null) {
          opt.set(t32BW(syms.dma_clear_entry, dmaClrVa), va2f(syms.dma_clear_entry));
          hooksApplied.push('1-DMA boot/wake LCD clear');
        }

        if (syms.dial_systick_va !== 0) {
          opt.set(t32BW(syms.dial_systick_va, payloadVa + OFF_V2_DIAL_SYSTICK_HOOK), va2f(syms.dial_systick_va));
        }
        writePatchPadNops(opt, xipBase, syms.audio_systick_va, syms.audio_systick_va + 6, t32BW(syms.audio_systick_va, payloadVa + OFF_V2_AUDIO_SYSTICK_HOOK));
        hooksApplied.push(syms.dial_systick_va !== 0 ? 'Fast 1 kHz SysTick dial + MUTE CT32B7 stop' : 'Fast 1 kHz SysTick MUTE CT32B7 stop');

        if (opts.profile !== 'stock_visuals' && syms.idle_epilogue_va !== null) {
          opt.set(t32BW(syms.idle_epilogue_va, idleDimTrampVa), va2f(syms.idle_epilogue_va));
          hooksApplied.push('Dynamic auto-dim + ST7735S IDMON 0x39');
        }
        if (opts.profile !== 'stock_visuals' && syms.idle_timeouts_va !== null) {
          writePatchPadNops(opt, xipBase, syms.idle_timeouts_va, syms.idle_timeouts_va + 10, t32Bl(syms.idle_timeouts_va, payloadVa + OFF_V2_APPLY_IDLE_TIMEOUTS));
          hooksApplied.push('FPS-aware dynamic idle & DPD timeouts');
        }
      }

      // Debug UART0 Shutdown (reclaims 256 B EcoScratch RAM whenever Power Core OR QoL catch-up hooks use EcoScratch; UART1 top-prong 100% untouched!)
      if (opts.power_core || (!syms.is_mylab && needsCatchupHook(opts))) {
        for (const va of syms.uart0_bx_lr_sites) opt.set(t16BxLr(), va2f(va));
        for (const va of syms.uart0_printf_sites) opt.set([...t16BxLr(), ...t16Nop()], va2f(va));
        opt.set([...t16MovsImm(0, 0), ...t16BxLr()], va2f(syms.boot_printf_va));
        hooksApplied.push('Debug UART0 shutdown (UART1 intact)');
      }

      if (opts.fine_ui_eco) {
        opt.set(t32BW(syms.fn_bl_set, payloadVa + OFF_V2_BL_SET), va2f(syms.fn_bl_set));
        opt.set([0xC0, 0xF3, 0x43, 0x00], va2f(syms.fn_bl_on_ubfx));
        if (syms.boot_contrast_site) {
          const code = [...t32Bl(syms.boot_contrast_site[0], payloadVa + OFF_V2_BOOT_APPLY_CONTRAST)];
          if (syms.boot_contrast_sound_combined) {
            code.push(...t32Bl(syms.boot_contrast_site[0] + 4, payloadVa + OFF_V2_BOOT_APPLY_SOUND));
          }
          writePatchPadNops(opt, xipBase, syms.boot_contrast_site[0], syms.boot_contrast_site[1], code);
        }
        for (const [cs, ce, comb] of (syms.extra_boot_contrast_sites || [])) {
          const code = [...t32Bl(cs, payloadVa + OFF_V2_BOOT_APPLY_CONTRAST)];
          if (comb) code.push(...t32Bl(cs + 4, payloadVa + OFF_V2_BOOT_APPLY_SOUND));
          writePatchPadNops(opt, xipBase, cs, ce, code);
        }
        for (const m3 of syms.setup_bl_mov3_sites) opt.set(t16MovsImm(0, 9), va2f(m3));

        opt.set(t32BW(syms.fn_audio_set, payloadVa + OFF_V2_AUDIO_SET), va2f(syms.fn_audio_set));
        if (syms.boot_sound_site) {
          writePatchPadNops(opt, xipBase, syms.boot_sound_site[0], syms.boot_sound_site[1], t32Bl(syms.boot_sound_site[0], payloadVa + OFF_V2_BOOT_APPLY_SOUND));
        }
        for (const [ss2, se2] of (syms.extra_boot_sound_sites || [])) {
          writePatchPadNops(opt, xipBase, ss2, se2, t32Bl(ss2, payloadVa + OFF_V2_BOOT_APPLY_SOUND));
        }

        const [bs, be] = syms.bl_ui_init_patch;
        writePatchPadNops(opt, xipBase, bs, be, [...t32Bl(bs, payloadVa + OFF_V2_BRIGHTNESS_INIT_HOOK), ...t16MovsImm(0, 0), ...t16MovsImm(1, 0)]);
        const [bus, bue] = syms.bl_ui_update_patch;
        opt.set([...t32Bl(bus, payloadVa + OFF_V2_BRIGHTNESS_UPDATE_HOOK), ...t16B(bus + 4, bue)], va2f(bus));
        opt.set(t32BW(syms.bl_ui_draw, payloadVa + OFF_V2_BRIGHTNESS_DRAW_HOOK), va2f(syms.bl_ui_draw));

        if (syms.wave === 'Wave3' && await supportsNightDownload(origRom)) {
          opt.set([0x00, 0xbf], va2f(0x1003bd4a));
          for (const site of [0x1008f216, 0x1008efbc])
            opt.set(t32Bl(site, payloadVa + OFF_V2_NIGHT_MENU), va2f(site));
          opt.set(t32Bl(0x1004e0b2,payloadVa+OFF_V2_SITTER_BUTTONS),va2f(0x1004e0b2));
          opt.set(t32Bl(0x10047aa6,payloadVa+OFF_V2_SETTINGS_BACK),va2f(0x10047aa6));
          hooksApplied.push('Hold the dial during sitter care for Settings');
          hooksApplied.push('Nighttime Connection > Download');
        }

        const [ss, se] = syms.snd_ui_init_patch;
        writePatchPadNops(opt, xipBase, ss, se, [...t32Bl(ss, payloadVa + OFF_V2_SOUND_INIT_HOOK), ...t16MovsImm(0, 0), ...t16MovsImm(1, 0)]);
        const [sus, sue] = syms.snd_ui_update_patch;
        opt.set([...t32Bl(sus, payloadVa + OFF_V2_SOUND_UPDATE_HOOK), ...t16B(sus + 4, sue)], va2f(sus));
        opt.set(t32BW(syms.snd_ui_draw, payloadVa + OFF_V2_SOUND_DRAW_HOOK), va2f(syms.snd_ui_draw));

        const hasPrograms = !syms.is_mylab && !!(hasProgramsEnabled(opts));
        const menuTblVa = (payloadVa + (syms.is_mylab ? OFF_SETTINGS_MENU_TABLE_MYLAB : (hasPrograms ? OFF_SETTINGS_MENU_TABLE_EXT : OFF_SETTINGS_MENU_TABLE))) >>> 0;
        opt.set([...t32Movw(1, menuTblVa & 0xFFFF), ...t32Movt(1, menuTblVa >>> 16)], va2f(syms.set_menu_tbl_va));
        opt.set(t16MovsImm(1, (syms.is_mylab || hasPrograms) ? 5 : 4), va2f(syms.set_menu_cnt_va));
        if (syms.set_menu_tbl_ref2_va !== null) {
          opt.set([...t32Movw(1, menuTblVa & 0xFFFF), ...t32Movt(1, menuTblVa >>> 16)], va2f(syms.set_menu_tbl_ref2_va));
        }
        if (syms.set_menu_cnt_ref2_va !== null) {
          opt.set([0x04, 0x28], va2f(syms.set_menu_cnt_ref2_va));
        }

        const [iss, ise, isb] = syms.set_item_sel_patch;
        if (syms.is_mylab) {
          writePatchPadNops(opt, xipBase, iss, ise, [...t32Bl(iss, payloadVa + OFF_V2_SETTINGS_SELECT_HOOK), 0x00, 0xB1, ...t16B(iss + 6, isb)]);
        } else {
          writePatchPadNops(opt, xipBase, iss, ise, [...t32Bl(iss, payloadVa + OFF_V2_SETTINGS_SELECT_HOOK), ...t16B(iss + 4, isb)]);
        }
        const [sts, ste, stb] = syms.set_switch_tail_patch;
        writePatchPadNops(opt, xipBase, sts, ste, [...t32Bl(sts, payloadVa + OFF_V2_SETTINGS_SWITCH_TAIL), ...t16B(sts + 4, stb)]);
        opt.set(t32BW(syms.set_ui_draw, payloadVa + OFF_V2_SETTINGS_DRAW_HOOK), va2f(syms.set_ui_draw));
        if (!syms.is_mylab && syms.render_page_str_bl !== 0) {
          opt.set(t32Bl(syms.render_page_str_bl, payloadVa + OFF_V2_OEM_MENU_STR_HOOK), va2f(syms.render_page_str_bl));
        }
        if (!syms.is_mylab && syms.str_lookup_inner_bl !== 0 && syms.fn_str_lookup_lang !== 0) {
          opt.set(t32Bl(syms.str_lookup_inner_bl, payloadVa + OFF_V2_STR_LOOKUP_LANG_HOOK), va2f(syms.str_lookup_inner_bl));
        }

        hooksApplied.push('16-step Brightness, 11-step Sound & 5-row native ECO UI');
      }

      if (!syms.is_mylab && anyQolEnabled(opts)) {
        const q = syms.qol;
        if (opts.qol_wake_shift) {
          opt.set(t32BW(q.fn_tod, payloadVa + OFF_V2_QOL_TIME_BUCKET_HOOK), va2f(q.fn_tod));
          opt.set(t32Bl(q.sitter_now_epoch_bl_1, payloadVa + OFF_V2_QOL_SITTER_NOW_EPOCH_HOOK), va2f(q.sitter_now_epoch_bl_1));
          opt.set(t32Bl(q.sitter_now_epoch_bl_2, payloadVa + OFF_V2_QOL_SITTER_NOW_EPOCH_HOOK), va2f(q.sitter_now_epoch_bl_2));
          hooksApplied.push('Sleep-In Schedule menu in ECO settings (STOCK / +1H..+4H)');
        }
        if (opts.qol_sitter_day_pass) {
          opt.set(t32Bl(q.sitter_gp_chk_bl, payloadVa + OFF_V2_QOL_SITTER_GP_CHECK_HOOK), va2f(q.sitter_gp_chk_bl));
          opt.set(t32Bl(q.sitter_spend_bl, payloadVa + OFF_V2_QOL_SITTER_SPEND_HOOK), va2f(q.sitter_spend_bl));
          hooksApplied.push('Sitter Day Pass (300 GP/day cap across re-bookings)');
        }
        if (needsCatchupHook(opts)) {
          opt.set(t32BW(q.fn_catchup, payloadVa + OFF_V2_QOL_CATCHUP_ENTRY_HOOK), va2f(q.fn_catchup));
          opt.set(t32Bl(q.rollover_bl, payloadVa + OFF_V2_QOL_ROLLOVER_HOOK), va2f(q.rollover_bl));
        }
        if (opts.qol_wake_catchup_fix || opts.qol_auto_sitter || opts.qol_wake_shift) {
          if (opts.qol_wake_catchup_fix || opts.qol_auto_sitter) {
            opt.set(t32Bl(q.defer_wake_done_bl, payloadVa + OFF_V2_QOL_DEFER_WAKE_DONE_HOOK), va2f(q.defer_wake_done_bl));
          }
          opt.set(t32Bl(q.tick_bl_1, payloadVa + OFF_V2_QOL_TICK_HOOK), va2f(q.tick_bl_1));
          opt.set(t32Bl(q.tick_bl_2, payloadVa + OFF_V2_QOL_TICK_HOOK), va2f(q.tick_bl_2));
          if (opts.qol_wake_catchup_fix) hooksApplied.push('Fix Bandai EM_REQ_WAKE retroactive 06:00 catch-up bug');
          if (opts.qol_auto_sitter) hooksApplied.push('Auto-Sitter menu in ECO settings (OFF / 300G / FREE)');
        }
        if (opts.qol_no_sitter_penalty) {
          opt.set([...t16Nop(), ...t16Nop()], va2f(q.sitter_penalty_bl));
          hooksApplied.push('No 7 PM Sitter -5 happiness penalty');
        }
        if (opts.qol_alert_volume) {
          for (const sva of q.alert_sfx_sites) {
            opt.set(t32Bl(sva, payloadVa + OFF_V2_QOL_ALERT_SFX_HOOK), va2f(sva));
          }
          hooksApplied.push('Care-Call Alert Volume menu in ECO settings (11 steps: OFF, 10%..100%, matching regular Sound)');
        }
        if (opts.qol_telemetry_hud) hooksApplied.push('Stock-styled Battery %, Voltage, Care Miss & Fuel in ECO menu');
        if (opts.qol_travel_freeze) hooksApplied.push('Travel Freeze pause toggle in ECO menu');
      }
      if (!syms.is_mylab && opts.deflate_sprites && syms.lz4_call_plain_va && syms.lz4_call_xor_va && syms.fn_lz4_decompress) {
        const tgtVa = (payloadVa + OFF_V2_LZ4_OR_DEFLATE_DISPATCH) >>> 0;
        opt.set(t32BW(syms.lz4_call_plain_va, tgtVa), va2f(syms.lz4_call_plain_va));
        opt.set(t32BW(syms.lz4_call_xor_va, tgtVa), va2f(syms.lz4_call_xor_va));
        deflateHookInstalled = true;
        hooksApplied.push('Wave-3 XIP RFC 1951 Raw Deflate sprite codec hook (tinf, 100% lossless)');
      }
      if (!syms.is_mylab && opts.fine_ui_eco && opts.app_totp_vault) {
        hooksApplied.push('TOTP authenticator in SETTINGS -> PROGRAMS');
      }
      if (!syms.is_mylab && opts.fine_ui_eco && opts.app_pico8) {
        hooksApplied.push(`Experimental PICO-8 runtime in SETTINGS -> PROGRAMS (${(opts.p8_cart_blobs || []).length} cart(s))`);
      }

      // Hard invariant: Bandai's original framebuffer clear routines must remain 100% unmodified
      for (const [name, va] of [['fb_clear_rgb', syms.fb_clear_rgb], ['fb_layer0', syms.fb_layer0], ['fb_layer1', syms.fb_layer1]]) {
        if (va) {
          const off = va2f(va);
          for (let i = 0; i < 16; i++) {
            if (origRom[off + i] !== opt[off + i]) {
              throw new Error(`Safety invariant violated: Bandai original framebuffer clear routine ${name} at 0x${va.toString(16)} was modified!`);
            }
          }
        }
      }
    }

    // ARC2 compaction + multi-language & font pruning
    const { sec0: newSec0, saved: sec0Saved } = opts.compact_arc2
      ? stripDeadSec0Tables(origArc.sections[0].data)
      : { sec0: origArc.sections[0].data.slice(), saved: 0 };
    const enableW3Lz4Chars = opts.wave3_lz4_all_sprites === true;
    const enableDeflate = opts.compact_arc2 && opts.deflate_sprites === true && deflateHookInstalled;
    const lossyPreset = opts.compact_arc2 ? normalizeLossyPreset(opts.lossy_preset) : 'off';
    const { newSec2, fontKeepSets, stats: locStats } = buildPrunedLocale(newSec0, origArc.sections[2].data, opts.keep_languages, opts.prune_dead_glyphs);
    const { sec1: newSec1, stats: sec1Stats } = compactSec1(
      origArc.sections[0].data, origArc.sections[1].data, opts.compact_arc2, enableW3Lz4Chars, enableDeflate, lossyPreset, fontKeepSets, opts.deflate_static_only,
    );
    if (sec1Stats.lz4_bytes_saved > 0) {
      hooksApplied.push(`Optimal DP-LZ4 sprite compaction (+${Math.round(sec1Stats.lz4_bytes_saved / 1024)} KB)`);
    }
    if (sec1Stats.bitdrop_bytes_saved > 0) {
      hooksApplied.push(`Lossless palette bit-depth reduction 8->4 / 4->2 bpp (+${Math.round(sec1Stats.bitdrop_bytes_saved / 1024)} KB)`);
    }
    if (sec1Stats.lossy_bytes_saved > 0) {
      hooksApplied.push(`Per-sprite R-D perceptual quantization [${lossyPreset}] (+${Math.round(sec1Stats.lossy_bytes_saved / 1024)} KB; character palettes lossless)`);
    }

    const rebuiltSecs = [
      [origArc.sections[0].sec_id, newSec0],
      [origArc.sections[1].sec_id, newSec1],
      [origArc.sections[2].sec_id, newSec2],
    ];
    for (let i = 3; i < origArc.sections.length; i++) {
      rebuiltSecs.push([origArc.sections[i].sec_id, origArc.sections[i].data]);
    }
    const newArcBytes = !opts.compact_arc2 && !opts.prune_dead_glyphs && ALL_LANG_CODES.every(c => opts.keep_languages.includes(c)) ? origRom.slice(arcOff, arcOff + origArc.totalSize) : buildArc2(rebuiltSecs);

    const origArcEnd = arcOff + origArc.totalSize;
    const newArcEnd = arcOff + newArcBytes.length;
    if (newArcEnd > saveStart) throw new Error(`ARC2 overflow past save boundary 0x${saveStart.toString(16)}`);
    opt.set(newArcBytes, arcOff);
    if (newArcEnd < origArcEnd) opt.fill(0xFF, newArcEnd, origArcEnd);
    if (!mylab && opts.fine_ui_eco && opts.app_totp_vault) {
      if (newArcEnd > TOTP_VAULT_FLASH_ADDR) {
        throw new Error(`ARC2 end 0x${newArcEnd.toString(16)} overlaps isolated 2FA Vault sector 0x${TOTP_VAULT_FLASH_ADDR.toString(16)}`);
      }
      const sector = opt.subarray(TOTP_VAULT_FLASH_ADDR, TOTP_VAULT_FLASH_ADDR + 4096);
      if (sector.some(b => b !== 255) && !(rd32(sector, 0) === 0x41463254 && sector[4] === 2 &&
          sector[7] <= 8 && sector.subarray(512).every(b => b === 255) &&
          rd32(sector, 0x12c) === crc32Ieee(sector.subarray(0, 0x12c)))) {
        throw new Error('2FA sector contains unknown or damaged data.');
      }
      const utc = opts.totp_utc_off ?? -8;
      if (opts.totp_accounts?.length > 8 || !Number.isInteger(utc) || utc < -12 || utc > 14 ||
          (opts.totp_pin_enabled && !/^[0-9]{4}$/.test(opts.totp_pin))) {
        throw new Error('Invalid account count, UTC offset or four-digit PIN.');
      }
      if (opts.totp_accounts?.length) sector.set(buildTotpVault512(opts));
    }
    if (mylab) {
      hooksApplied.push(`MyLab 24-section lossless ARC2 compaction + ${locStats.kept_languages.length} language(s) kept (21 DLC packs preserved verbatim; Stage-1 Bootloader, SD Loader & Saves untouched)`);
    }

    // Safety Audit
    const verifiedArc = parseArc2(opt, arcOff);
    const safetyAudit = mylab ? {
      boot_header_untouched: bytesEq(origRom, 0, opt, 0, MYLAB_XIP_FILE_START),
      encrypted_pram_untouched: bytesEq(origRom, 0x198000, opt, 0x198000, 0x1000),
      dpd_header_untouched: bytesEq(origRom, 0x1AE000, opt, 0x1AE000, 0xF000),
      save_area_untouched: bytesEq(origRom, MYLAB_SAVE_AREA_START, opt, MYLAB_SAVE_AREA_START, ROM_SIZE - MYLAB_SAVE_AREA_START),
      stock_bl_lut_untouched: syms ? bytesEq(origRom, vaToFileAt(syms.stock_bl_lut_va, MYLAB_XIP_FILE_START), opt, vaToFileAt(syms.stock_bl_lut_va, MYLAB_XIP_FILE_START), 16) : true,
      arc2_checksum_valid: verifiedArc.checksumOk,
      arc2_fits_before_saves: arcOff + verifiedArc.totalSize <= MYLAB_SAVE_AREA_START,
    } : {
      boot_header_untouched: bytesEq(origRom, 0, opt, 0, BOOT_HEADER_END),
      encrypted_pram_untouched: bytesEq(origRom, PRAM_START, opt, PRAM_START, PRAM_END - PRAM_START),
      dpd_header_untouched: bytesEq(origRom, DPD_START, opt, DPD_START, DPD_END - DPD_START),
      save_area_untouched: bytesEq(origRom, SAVE_AREA_START, opt, SAVE_AREA_START, ROM_SIZE - SAVE_AREA_START),
      stock_bl_lut_untouched: syms ? bytesEq(origRom, vaToFile(syms.stock_bl_lut_va), opt, vaToFile(syms.stock_bl_lut_va), 16) : true,
      arc2_checksum_valid: verifiedArc.checksumOk,
      arc2_fits_before_saves: arcOff + verifiedArc.totalSize <= SAVE_AREA_START,
    };
    if (!Object.values(safetyAudit).every(Boolean)) {
      throw new Error(`Safety invariant failed: ${JSON.stringify(safetyAudit)}`);
    }

    const wave = mylab ? 'MyLab' : (syms ? syms.wave : 'Unknown');
    return {
      patched: opt,
      report: {
        edition: mylab ? 'Tamagotchi MyLab (128x160 Companion)' : detectEdition(origRom, sec1Stats.sprite_count, wave),
        wave,
        wave_label: waveLabel(wave),
        input_sha256: inputSha256,
        output_sha256: await sha256Hex(opt),
        profile: opts.profile,
        xip_slack_added_bytes: xipSlackAdded,
        orig_arc2_bytes: origArc.totalSize,
        new_arc2_bytes: verifiedArc.totalSize,
        sec0_bytes_saved: sec0Saved,
        sec1_rle_bytes_saved: sec1Stats.rle_bytes_saved,
        sec1_lz4_bytes_saved: sec1Stats.lz4_bytes_saved,
        sec1_dedup_bytes_saved: sec1Stats.dedup_bytes_saved,
        sec1_font_bytes_saved: sec1Stats.font_pruned_bytes,
        sec2_lang_bytes_saved: locStats.sec2_bytes_saved,
        total_space_saved_bytes: (origArc.totalSize - verifiedArc.totalSize) - xipSlackAdded,
        free_flash_before_saves: Math.max(0, saveStart - newArcEnd),
        kept_languages: locStats.kept_languages,
        dropped_languages: locStats.dropped_languages,
        primary_fallback_lang: locStats.primary_fallback,
        hooks_applied: hooksApplied,
        safety_audit: safetyAudit,
      },
    };
  }

  /* ---- Live Exact Per-ROM Space Analyzer (0-byte delta vs patchRom) ---- */
  function createSpaceAnalyzer(origRom) {
    validateSonixRom(origRom);
    const mylab = isMyLabRom(origRom);
    const arcOff = mylab ? MYLAB_MAIN_ARC2_OFFSET : ARC2_MAIN_OFFSET;
    const saveStart = mylab ? MYLAB_SAVE_AREA_START : SAVE_AREA_START;
    const flashBudget = Math.max(0, saveStart - arcOff);
    const origArc = parseArc2(origRom.subarray(0, saveStart), arcOff);
    if (!origArc.checksumOk || origArc.sections.length < 3) throw new Error('Invalid resource archive checksum or section count.');
    const origSec0 = origArc.sections[0].data;
    const origSec1 = origArc.sections[1].data;
    const origSec2 = origArc.sections[2].data;
    const nsec = origArc.sections.length;
    const extraAlignedSum = origArc.sections.slice(3).reduce((acc, s) => acc + ((s.raw_sz + 3) & ~3), 0);

    const { sec0: strippedSec0, saved: strippedSec0Saved } = stripDeadSec0Tables(origSec0);
    const fonts = parseFontTables(origSec0);

    const offs = readSpriteOffsets(origSec1);
    const nSpr = offs.length;
    const firstOff = nSpr * 4;
    const offToSids = groupSpriteIdsByOffset(offs);
    const sortedUniq = [...offToSids.keys()].sort((a, b) => a - b);
    const nextMap = new Map();
    for (let i = 0; i < sortedUniq.length; i++) {
      nextMap.set(sortedUniq[i], i + 1 < sortedUniq.length ? sortedUniq[i + 1] : origSec1.length);
    }
    const sec1HasLz4 = sortedUniq.some((o) => (nextMap.get(o) - o) >= 5 && (origSec1[o + 4] & 0x08) !== 0);
    const { charSids, eyeSids } = detectCharacterGroups(origSec0, origSec1, offs, nextMap);

    const fontSidSet = new Set(fonts.map((f) => f.spr_id));
    const fontOffList = [];
    const fontOffSet = new Set();
    let nonFontRawAlignedSum = 0;
    for (const origOff of sortedUniq) {
      const sids = offToSids.get(origOff);
      if (sids.some((sid) => fontSidSet.has(sid))) {
        fontOffSet.add(origOff);
        fontOffList.push({ origOff, sids });
      } else {
        const rawLen = nextMap.get(origOff) - origOff;
        nonFontRawAlignedSum += (rawLen + 3) & ~3;
      }
    }
    const nonFontOffs = sortedUniq.filter((o) => !fontOffSet.has(o));

    // Exact XIP slack size measurement (independent of ARC2 save boundary)
    let xipUsed = xipUsedEnd(origRom);
    let xipSlackTotal = (XIP_FILE_END - XIP_FILE_START) - xipUsed;
    if (mylab) {
      let end = 0x87000;
      while (end > 0 && origRom[MYLAB_XIP_FILE_START + end - 1] === 0xFF) end--;
      xipSlackTotal = 0x87000 - end;
    }
    let syms = null;
    try { syms = resolveSymbols(origRom); } catch (_) {}

    function getEcoPayloadLen() {
      if (cachedPayload) return cachedPayload.length;
      if (!EMBEDDED_PAYLOAD_B64.startsWith('__')) return decodeB64(EMBEDDED_PAYLOAD_B64).length;
      return ECO_PAYLOAD_EXPECTED_LEN;
    }
    function planXip(opts, p8Bytes) {
      const payLen = getEcoPayloadLen();
      if (!syms) throw new Error('Studio could not find a safe code space for this firmware.');
      let curVa = syms.xip_slack_va;
      if (syms.dma_clear_entry !== null && syms.fn_fb_get_ptr !== 0) {
        curVa += buildDmaLcdClear(curVa, syms.fn_fb_zero_fill, syms.fn_fb_get_ptr, syms.fn_dma_start, syms.fn_dma_busy).length;
      }
      if (syms.pram_main_mode) curVa += 8;
      curVa += 8;
      if (!syms.is_mylab && opts && needsCatchupHook(opts)) curVa += 8;
      while ((curVa & 3) !== 0) curVa++;
      const fontBytes = hasProgramsEnabled(opts) && menuFont ? menuFont.length : 0;
      return planXipLayout(syms.xip_slack_end_va - syms.xip_slack_va, curVa - syms.xip_slack_va, payLen,
        fontBytes, p8Bytes, opts.anki_bank_bytes?.length || 0, opts.media_bank_bytes?.length || 0);
    }

    let cancelled = false;
    let warming = false;
    let warmed = false;
    let warmProgress = 0;

    // Precomputed non-font modes once warmUp completes
    let modeSafe = null;
    let modeMax = null;

    function buildModeFromPacked(packedArr, rleArr, lz4Arr) {
      const blobDedup = new BytesMap();
      let bytesAfterDedup = 0, rleSaved = 0, lz4Saved = 0, dedupSaved = 0;
      for (let i = 0; i < packedArr.length; i++) {
        const w = packedArr[i];
        rleSaved += rleArr[i];
        lz4Saved += lz4Arr[i];
        if (blobDedup.get(w) !== undefined) {
          dedupSaved += w.length;
        } else {
          blobDedup.set(w, 1);
          bytesAfterDedup += w.length;
        }
      }
      return { blobDedup, bytesAfterDedup, rleSaved, lz4Saved, dedupSaved };
    }

    // Reuse the exact lossless inputs from analysis. Compare complete screen-sized
    // frames, retaining only the most changed frame of each distinct image.
    const menuFont = sec1HasLz4 && programFont(origSec0, origSec1);
    const screens = [];
    function pixels(blob, frame) {
      if (blob.length < 24 || blob[5] > 3 || frame < 0 || frame >= rd16(blob, 6)) return null;
      const count = blob[8] * blob[9];
      const bits = 1 << blob[5], data = rd32(blob, 20), entry = data + frame * 8;
      if (!count || entry + 8 > blob.length) return null;
      const bytes = Math.ceil(count * bits / 8);
      const offset = rd32(blob, entry), size = rd32(blob, entry + 4);
      if (offset >>> 31 || data + offset + size > blob.length || bits > 8) return null;
      const block = blob.subarray(data + offset, data + offset + size);
      const raw = blob[4] & 8 ? decodeLz4Block(block, 0x53) :
        blob[4] & 32 ? decodeRle8(block, bytes, 0x53) : null;
      if (raw?.length !== bytes || data < 24 + (2 << bits)) return null;
      const palette = Array.from({length:1 << bits}, (_, i) => rgb565ToRgb8Int(rd16(blob, 24 + 2*i)));
      const rgba = new Uint8ClampedArray(count * 4);
      for (let i = 0; i < count; i++) {
        const index = (raw[(i*bits) >> 3] >> ((i*bits) & 7)) & ((1 << bits)-1);
        if (!index && (blob[4] & 4)) continue;
        rgba.set(palette[index], i*4);
        rgba[i*4+3] = 255;
      }
      return rgba;
    }

    // These streams encode complete LCD captures in panel scan order.
    // A run copies pixels from the local archive dictionary or repeats a
    // solid color. No placement, drawing, alpha blending or scene synthesis.
    let recordings;
    async function gameplayFrames(preset) {
      if (!globalThis.ecoGameplay || !sec1HasLz4 || typeof DecompressionStream === 'undefined') return [];
      if (!recordings) {
        const stream = new Blob([decodeB64(globalThis.ecoGameplay)]).stream()
          .pipeThrough(new DecompressionStream('gzip'));
        recordings = await new Response(stream).json();
      }
      const mode = normalizeLossyPreset(preset);
      const variant = ['off','hifi','balanced','extreme'].indexOf(mode);
      const cache = new Map();
      const reduced = new Map();
      function source(id,frame,compressed) {
        const key = id*512 + frame*2 + Number(compressed);
        if (cache.has(key)) return cache.get(key);
        const offset = offs[id];
        const blob = dictionary.get(id) || (fontOffSet.has(offset) && {raw:origSec1.subarray(offset,nextMap.get(offset)),isChar:true});
        if (!blob) return null;
        if (compressed && !blob.isChar && !reduced.has(id)) {
          reduced.set(id,tryRdLossySprite(blob.packed,mode,false));
        }
        const raw = compressed && !blob.isChar ? reduced.get(id) : blob.raw;
        const rgba = pixels(raw,frame);
        if (!rgba) return null;
        const words = new Uint16Array(rgba.length/4);
        for (let i=0;i<words.length;i++) {
          const p=i*4;
          words[i]=((rgba[p]>>3)<<11)|((rgba[p+1]>>2)<<5)|(rgba[p+2]>>3);
        }
        cache.set(key,words);
        return words;
      }
      function decode(record,index) {
        const words = new Uint16Array(16384);
        let cursor=0;
        for (const [id,frame,start,length] of record.spans) {
          if (cursor+length>words.length) return null;
          if (id<0) {
            words.fill(id===-1 ? rd16(origSec1,start) : start,cursor,cursor+length);
          } else {
            const src = source(id,frame,index!==0);
            if (!src || start+length>src.length) return null;
            words.set(src.subarray(start,start+length),cursor);
          }
          cursor+=length;
        }
        if (cursor!==words.length || crc32Ieee(new Uint8Array(words.buffer))!==record.crc[index]) return null;
        const image = new Uint8ClampedArray(65536);
        for (let i=0;i<words.length;i++) {
          image.set(rgb565ToRgb8Int(words[i]),i*4);
          image[i*4+3]=255;
        }
        return image;
      }
      const results=[];
      for (const record of recordings) {
        const before=decode(record,0),after=variant ? decode(record,variant) : before;
        if (!before || !after) continue;
        let error=0,changed=0;
        for (let p=0;p<65536;p+=4) {
          if (rd32(before,p)===rd32(after,p)) continue;
          changed++;
          for (let k=p;k<p+3;k++) error+=(before[k]-after[k])**2;
        }
        results.push({id:record.id,before,after,error,changed});
      }
      return results.sort((a,b)=>b.error-a.error);
    }
    const dictionary = new Map();

    async function compareScreens(preset, progress, checkFrame) {
      if (!warmed) throw new Error('Wait for image analysis to finish.');
      const results = [];
      let frames = 0;
      for (const [i, {id, raw, packed}] of screens.entries()) {
        if (cancelled || progress(i, screens.length) === false) return null;
        const output = tryRdLossySprite(packed, normalizeLossyPreset(preset), false);
        let best;
        for (let frame = 0; frame < rd16(raw, 6); frame++) {
          const before = pixels(raw, frame), after = pixels(output, frame);
          if (!before || !after) continue;
          if (checkFrame) checkFrame(id, frame, before, after);
          frames++;
          let error = 0, changed = 0;
          for (let k = 0; k < before.length; k += 4) {
            const delta = (before[k]-after[k])**2 + (before[k+1]-after[k+1])**2 +
              (before[k+2]-after[k+2])**2 + (before[k+3]-after[k+3])**2;
            error += delta;
            if (delta) changed++;
          }
          if (!best || error > best.error) best = {id, frame, before, after, error, changed};
        }
        if (best) results.push(best);
        if (i % 4 === 0) await new Promise(resolve => setTimeout(resolve, 0));
      }
      return {frames, results: results.sort((a,b) => b.error - a.error)};
    }

    async function warmUp(onProgress) {
      if (warmed || warming) return;
      warming = true;
      try { await loadEcoPayload(); } catch (_) {}

      const n = nonFontOffs.length;
      const safeBlobs = new Array(n);
      const safeRle = new Int32Array(n);
      const safeLz4 = new Int32Array(n);
      const maxBlobs = new Array(n);
      const maxRle = new Int32Array(n);
      const maxLz4 = new Int32Array(n);

      const yieldFrame = () => new Promise((res) => setTimeout(res, 0));
      let lastYield = typeof performance !== 'undefined' ? performance.now() : Date.now();

      for (let idx = 0; idx < n; idx++) {
        if (cancelled) { warming = false; return; }
        const origOff = nonFontOffs[idx];
        const origEnd = nextMap.get(origOff);
        const sids = offToSids.get(origOff);
        const raw = origSec1.subarray(origOff, origEnd);
        const isChar = sids.some((sid) => charSids.has(sid));
        const isFont = !isChar && raw.length >= 24 && rd16(raw, 6) > 200;
        let packed = raw;
        if (raw.length >= 5) {
          if ((raw[4] & 0x08) !== 0) {
            const deduped = dedupLz4Sprite(raw);
            const opt = !isFont ? reencodeLz4SpriteOpt(deduped) : deduped;
            const chosen = opt.length < deduped.length ? opt : deduped;
            if (chosen.length < raw.length) {
              maxLz4[idx] = raw.length - chosen.length;
              packed = chosen;
            }
          } else if ((raw[4] & 0x20) !== 0) {
            const rle = optimizeStandardSprite(raw);
            if (rle.length < packed.length) packed = rle;
            maxRle[idx] = raw.length - packed.length;
            if (sec1HasLz4) {
              const lz4 = optimizeSpriteToLz4(raw);
              if (lz4.length < packed.length) {
                maxLz4[idx] = packed.length - lz4.length;
                packed = lz4;
              }
            }
          }
          if (sec1HasLz4 && !isChar && !isFont && packed.length >= 24 && (packed[4] & 0x08) !== 0) {
            const bd = tryLosslessBitdepthDrop(packed);
            if (bd.length < packed.length) {
              maxLz4[idx] += packed.length - bd.length;
              packed = bd;
            }
          }
        }
        if (sec1HasLz4) {
          for (const sid of sids) dictionary.set(sid,{raw,packed,isChar:isChar||isFont});
        }
        if (sec1HasLz4 && !isChar && !isFont && raw[8] === 128 && raw[9] === 128)
          screens.push({id: sids[0], raw, packed});
        if (packed.length % 4) {
          const padded = new Uint8Array((packed.length + 3) & ~3);
          padded.set(packed);
          packed = padded;
        }
        maxBlobs[idx] = packed;
        safeBlobs[idx] = isChar ? raw : packed;
        if (!isChar) {
          safeRle[idx] = maxRle[idx];
          safeLz4[idx] = maxLz4[idx];
        }

        if ((idx & 31) === 31 || idx + 1 === n) {
          const now = typeof performance !== 'undefined' ? performance.now() : Date.now();
          warmProgress = Math.round(((idx + 1) / n) * 100);
          if (onProgress) onProgress(warmProgress);
          if (now - lastYield >= 14 && idx + 1 < n) {
            await yieldFrame();
            lastYield = typeof performance !== 'undefined' ? performance.now() : Date.now();
          }
        }
      }

      if (cancelled) { warming = false; return; }
      modeSafe = buildModeFromPacked(safeBlobs, safeRle, safeLz4);
      modeMax = buildModeFromPacked(maxBlobs, maxRle, maxLz4);
      warmed = true;
      warming = false;
      warmProgress = 100;
      if (onProgress) onProgress(100);
    }

    function computeFontContribution(fontKeepSets, enableCompact, enableCharLz4, dedupMap) {
      let fontBytes = 0, fontPrunedSaved = 0, fontRleSaved = 0, fontLz4Saved = 0, fontDedupSaved = 0;
      const fontSeen = new BytesMap();
      for (const { origOff, sids } of fontOffList) {
        let working = origSec1.subarray(origOff, nextMap.get(origOff));
        const isEye = sids.some((sid) => eyeSids.has(sid));
        const isChar = sids.some((sid) => charSids.has(sid));
        const preserve = isEye || (isChar && !enableCharLz4);
        const keep = isChar ? null : collectFontFrames(sids, fontKeepSets);
        if (keep) {
          const pruned = pruneFontSpriteFrames(working, keep);
          if (pruned.length < working.length) {
            fontPrunedSaved += working.length - pruned.length;
            working = pruned;
          }
        }
        if (enableCompact) {
          if (!preserve && working.length >= 5) {
            if ((working[4] & 0x08) !== 0) {
              const opt = dedupLz4Sprite(working);
              if (opt.length < working.length) {
                fontLz4Saved += working.length - opt.length;
                working = opt;
              }
            } else if ((working[4] & 0x20) !== 0) {
              const rleOpt = optimizeStandardSprite(working);
              const best = rleOpt.length < working.length ? rleOpt : working;
              const rleGain = working.length - best.length;
              if (sec1HasLz4 && (!isChar || enableCharLz4)) {
                const lz4Opt = optimizeSpriteToLz4(working);
                if (lz4Opt.length < best.length) {
                  fontLz4Saved += best.length - lz4Opt.length;
                  fontRleSaved += rleGain;
                  working = lz4Opt;
                } else {
                  fontRleSaved += rleGain;
                  working = best;
                }
              } else {
                fontRleSaved += rleGain;
                working = best;
              }
            }
          }
        }
        const aligned = (working.length + 3) & ~3;
        let padded = working;
        if (!preserve && aligned !== working.length) { padded = new Uint8Array(aligned); padded.set(working); }
        if (enableCompact) {
          if ((dedupMap && dedupMap.get(padded) !== undefined) || fontSeen.get(padded) !== undefined) {
            fontDedupSaved += padded.length;
            continue;
          }
          fontSeen.set(padded, 1);
        }
        fontBytes += padded.length;
      }
      return { fontBytes, fontPrunedSaved, fontRleSaved, fontLz4Saved, fontDedupSaved };
    }

    function compute(opts, p8Bytes = null) {
      if (opts.fine_ui_eco && (!opts.power_core || opts.profile !== 'safe_max_v3')) {
        throw new Error('Fine UI requires the Safe-Max Power Engine.');
      }
      if (needsEcoMenuQol(opts) && !opts.fine_ui_eco) {
        throw new Error('ECO menu QoL options (Auto-Sitter / Wake Shift / Alert Volume / Telemetry HUD / Travel Freeze) require Fine Controls & Native ECO Menu.');
      }
      if (mylab && anyQolEnabled(opts)) {
        throw new Error('Paradise QoL options apply only to Tamagotchi Paradise (Wave 1/2/3), not MyLab.');
      }
      const wantXip = (opts.profile !== 'space_compactor' && opts.power_core) ||
        (!mylab && (anyQolEnabled(opts) || opts.deflate_sprites || hasProgramsEnabled(opts)));
      if (p8Bytes === null && opts.app_pico8 && opts.p8_cart_blobs?.length) {
        p8Bytes = compileProgramCarts(opts).length;
      }
      const xipLayout = wantXip ? planXip(opts, opts.app_pico8 ? p8Bytes || 0 : 0) : null;
      const xipAdded = xipLayout?.used || 0;

      const sec0 = opts.compact_arc2 ? strippedSec0 : origSec0;
      const sec0Saved = opts.compact_arc2 ? strippedSec0Saved : 0;
      const { newSec2, fontKeepSets, stats: locStats } = buildPrunedLocale(
        sec0,
        origSec2,
        opts.keep_languages,
        opts.prune_dead_glyphs
      );
      const enableW3CharLz4 = opts.wave3_lz4_all_sprites === true;
      const enableDeflate = !mylab && sec1HasLz4 && opts.compact_arc2 && opts.deflate_sprites === true;
      const lossyPreset = opts.compact_arc2 ? normalizeLossyPreset(opts.lossy_preset) : 'off';
      if (opts.compact_arc2 && !enableW3CharLz4) checkFidelityArchive(origSec1, offs, nextMap, charSids);

      let sec1Len = origSec1.length;
      let rleSaved = 0, lz4Saved = 0, dedupSaved = 0, fontSaved = 0, lossySaved = 0;
      let isExact = lossyPreset === 'off' && !enableDeflate;

      if (!opts.compact_arc2 && fontKeepSets.size === 0) {
        sec1Len = origSec1.length;
        lossySaved = 0;
      } else if (!opts.compact_arc2) {
        const fc = computeFontContribution(fontKeepSets, false, false, null);
        sec1Len = firstOff + nonFontRawAlignedSum + fc.fontBytes;
        fontSaved = fc.fontPrunedSaved;
        lossySaved = 0;
      } else if (warmed && modeSafe && modeMax) {
        const mode = enableW3CharLz4 ? modeMax : modeSafe;
        const fc = computeFontContribution(fontKeepSets, true, enableW3CharLz4, mode.blobDedup);
        sec1Len = Math.max(firstOff + fc.fontBytes, firstOff + mode.bytesAfterDedup + fc.fontBytes);
        rleSaved = mode.rleSaved + fc.fontRleSaved;
        lz4Saved = mode.lz4Saved + fc.fontLz4Saved;
        dedupSaved = mode.dedupSaved + fc.fontDedupSaved;
        fontSaved = fc.fontPrunedSaved;
      } else {
        // Show progress until all images have been measured.
        isExact = false;
      }

      const newArcBytes = 16 + nsec * 16 + ((sec0.length + 3) & ~3) + ((sec1Len + 3) & ~3) + ((newSec2.length + 3) & ~3) + extraAlignedSum;
      const origArcBytes = origArc.totalSize;
      const origFree = Math.max(0, saveStart - (arcOff + origArcBytes));
      const newArcEnd = arcOff + newArcBytes;
      const newFree = Math.max(0, saveStart - newArcEnd);
      const arc2Reclaimed = origArcBytes - newArcBytes;

      let charLz4ExtraSaved = 0;
      if (sec1HasLz4 && opts.compact_arc2 && warmed && modeSafe && modeMax) {
        const safeNonFont = modeSafe.bytesAfterDedup;
        const maxNonFont = modeMax.bytesAfterDedup;
        charLz4ExtraSaved = Math.max(0, safeNonFont - maxNonFont);

      }

      return {
        exact: isExact,
        warming,
        warmProgress,
        has_lz4_sprites: sec1HasLz4,
        mylab,
        arc2_offset: arcOff,
        save_area_start: saveStart,
        flash_budget_bytes: flashBudget,
        orig_arc2_bytes: origArcBytes,
        new_arc2_bytes: newArcBytes,
        orig_free_bytes: origFree,
        free_flash_before_saves: newFree,
        arc2_reclaimed_bytes: arc2Reclaimed,
        sec0_bytes_saved: sec0Saved,
        sec1_rle_bytes_saved: rleSaved,
        sec1_lz4_bytes_saved: lz4Saved,
        sec1_dedup_bytes_saved: dedupSaved,
        sec1_font_bytes_saved: fontSaved,
        sec1_lossy_bytes_saved: lossySaved,
        sec2_lang_bytes_saved: locStats.sec2_bytes_saved,
        char_lz4_extra_saved: charLz4ExtraSaved,
        xip_layout: xipLayout,
        xip_slack_added_bytes: xipAdded,
        xip_slack_total_bytes: xipLayout?.capacity ?? xipSlackTotal,
        total_space_saved_bytes: arc2Reclaimed - xipAdded,
      };
    }

    return {
      warmUp, compareScreens,
      gameplayFrames,
      screenFrame(id, frame) {
        const offset = offs[id];
        return pixels(origSec1.subarray(offset, nextMap.get(offset)), frame);
      },
      cancel() { cancelled = true; },
      isWarmed() { return warmed; },
      compute,
    };
  }

  root.ParadiseEcoEngine = {
    ALL_LANG_CODES,
    ROM_SIZE,
    SAVE_AREA_START,
    inspectRom, withBackupSave, supportsNightDownload,
    patchRom,
    resolveSymbols,
    validateProgramBank,
    createSpaceAnalyzer,
    computeTotpNow,
    decodeBase32,
    buildTotpVault512,
  };
  if (typeof module !== 'undefined' && module.exports) module.exports = root.ParadiseEcoEngine;
})(typeof window !== 'undefined' ? window : globalThis);
