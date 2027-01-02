// Optional arguments are a recovered Neon image and its corresponding CLI build.
// See docs/chipset-audit.md for the matching patch options.
import fs from 'node:fs';
import assert from 'node:assert/strict';
import './build_orbit.mjs';
import P8 from '../web/p8-compiler.js';
import engine from '../web/engine-web.js';
// RFC 6238 test secret, truncated to the six digits shown in Studio.
const secret = 'GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ';
assert.equal(engine.computeTotpNow(secret, 59).code, '287082');
assert.equal(engine.computeTotpNow(secret, 59).rem, 1);
assert.equal(engine.computeTotpNow(secret, 60).rem, 30);
const png = fs.readFileSync('dist/Orbit.p8.png');
const parsed = P8.parseP8Cart(png, 'Orbit.p8.png');
assert.equal(parsed.cover.width, 160);
assert.equal(parsed.cover.height, 205);
assert.ok(new Set(parsed.cover.rgba.filter((_, i) => i % 4 === 0).map(b => b & 252)).size >= 8);
const text = P8.parseP8Cart(fs.readFileSync('dist/Orbit.p8'), 'Orbit.p8');
assert.deepEqual(P8.compileP8Cart(parsed).bytes, P8.compileP8Cart(text).bytes);
console.log('Orbit cover and bytecode parity passed');
const maps = [[2,1,6,5,3,0,2],[1,2,3,5,6,4,4]];
const buttons = fs.readFileSync('dist/Buttons.p8');
const carts = [parsed, P8.parseP8Cart(buttons,'Buttons.p8')].map((cart,i) => P8.compileP8Cart(cart,maps[i]));
const bank = Buffer.from(P8.buildP8Bank(carts));
const uneven = P8.planP8Bank([7, 5, 4]);
assert.deepEqual(uneven, {bytes: 92, offsets: [72, 80, 88]});
assert.equal(P8.planP8Bank(carts.map(cart => cart.bytes.length)).bytes, bank.length);
for (const [i, cart] of carts.entries()) {
  const start = bank.readUInt32LE(8+4*i);
  assert.ok(bank[start+0x22] & 2);
  const end = start + cart.bytes.length;
  assert.deepEqual([...bank.subarray(end-8,end)], [...maps[i],0]);
}
for (const invalid of [[1], [1,2,3,4,5,7,1], [1,2,3,4,5,0,0], [1,2,3,4,5,0,13]])
  assert.throws(() => P8.compileP8Cart(parsed,invalid), /Invalid cartridge/);
console.log('Two independent cart maps and invalid input checks passed');
// A single flashcard and a frame made entirely of skip runs.
const deck = Buffer.alloc(52);
deck.write('TAD1');
deck.writeUInt16LE(1,4);
deck.writeUInt16LE(1,6);
[20,36,48].forEach((offset,i) => deck.writeUInt32LE(offset,8+4*i));
deck.writeUInt16LE(1,34);
deck.writeUInt32LE(2,40);
deck.write('A\0B\0',48);
const clip = Buffer.alloc(168);
clip.write('PMV1');
clip.writeUInt16LE(1,4);
clip.writeUInt32LE(12,8);
clip[24]=10;
clip[25]=1;
clip.writeUInt16LE(1,26);
clip.writeUInt32LE(36,32);
clip.writeUInt32LE(40,36);
clip.fill(127,40);
for (const [key,file,offset] of [['anki',deck,36],['media',clip,36]]) {
  engine.validateProgramBank(key,file);
  for (let n=0;n<file.length;n++) assert.throws(() => engine.validateProgramBank(key,file.subarray(0,n)));
  const broken=Buffer.from(file);
  broken.writeUInt32LE(0xffffffff,offset);
  assert.throws(() => engine.validateProgramBank(key,broken));
}
console.log('Program file boundaries and truncation checks passed');
if (!process.argv[2]) process.exit(0);
const base = new Uint8Array(fs.readFileSync(process.argv[2]));
const payload = fs.readFileSync('firmware/eco_payload.bin');
const options = {
  profile:'safe_max_v3', power_core:true, fine_ui_eco:true, compact_arc2:false,
  wave3_lz4_all_sprites:false, lossy_preset:'off', keep_languages:engine.ALL_LANG_CODES,
  qol_wake_catchup_fix:true, qol_auto_sitter:true, qol_sitter_day_pass:true, qol_wake_shift:true,
  qol_alert_volume:true, qol_telemetry_hud:true, qol_travel_freeze:true, qol_no_sitter_penalty:true,
  app_totp_vault:true, app_pico8:true, totp_pin_enabled:false, totp_utc_off:-8,
  totp_accounts:[], p8_cart_blobs:[{name:'Orbit.p8.png',bytes:png}]
};
if (process.env.CHECK_MAPS) {
  options.p8_cart_blobs.push({name:'Buttons.p8',bytes:buttons});
  options.p8_controls = maps;
}
const patch = (rom, extra={}) => engine.patchRom(rom, {...options,...extra}, payload);
const changed = base.slice();
const symbols = engine.resolveSymbols(base);
changed[symbols.idle_epilogue_va - 0x10000000 + symbols.xip_file_start] ^= 1;
await assert.rejects(patch(changed), /Cannot verify the dim/);
const result = await patch(base);
assert.ok(Object.values(result.report.safety_audit).every(Boolean));
const analyzer = engine.createSpaceAnalyzer(base);
assert.equal(analyzer.compute(options).xip_layout.used, result.report.xip_slack_added_bytes);
const allBanks = {...options, app_anki: true, app_media: true, anki_bank_bytes: deck, media_bank_bytes: clip};
const planned = analyzer.compute(allBanks).xip_layout;
const built = await engine.patchRom(base, allBanks, payload);
assert.equal(planned.used, built.report.xip_slack_added_bytes);
assert.equal(planned.ankiOffset % 4, 0);
assert.equal(planned.mediaOffset % 4, 0);
assert.equal(planned.anki, deck.length);
assert.equal(planned.media, clip.length);
console.log('Studio planner and built program bank layout match');
console.log(result.report.output_sha256);
if (process.argv[3]) assert.ok(fs.readFileSync(process.argv[3]).equals(result.patched), 'CLI/web mismatch');
const addr=0xd20000;
const occupied=base.slice();
occupied[addr+4095]=0;
await assert.rejects(patch(occupied), /unknown or damaged/);
await assert.rejects(patch(base, {totp_pin_enabled:true,totp_pin:'123'}), /four-digit/);
await assert.rejects(patch(base, {totp_accounts:Array(9).fill({})}), /account count/);
const seed=base.slice();
seed.set(engine.buildTotpVault512({...options,totp_accounts:[{label:'TEST',base32_secret:'JBSWY3DPEHPK3PXP'}]}),addr);
const preserved=await patch(seed,{totp_pin_enabled:true,totp_pin:'1234',totp_utc_off:2});
assert.deepEqual(preserved.patched.slice(addr,addr+4096),seed.slice(addr,addr+4096));
seed[addr+12]^=1;
await assert.rejects(patch(seed), /unknown or damaged/);
console.log('Programs sector, preservation, PIN, count and CRC checks passed');

const extra = await patch(base, {
  app_pico8:false, app_totp_vault:false, p8_cart_blobs:[],
  app_anki:true, app_media:true, anki_bank_bytes:deck, media_bank_bytes:clip
});
const rom=Buffer.from(extra.patched);
const cfg=rom.indexOf('PECO');
assert.ok(cfg>=0);
assert.equal(rom.readUInt32LE(cfg+0x344),0x1100);
assert.equal(rom.readBigUInt64LE(cfg+0x468),0n);
for (const [offset,file] of [[0x460,deck],[0x464,clip]]) {
  const start=rom.readUInt32LE(cfg+offset)-0x10000000+symbols.xip_file_start;
  assert.ok(rom.subarray(start,start+file.length).equals(file));
}
assert.ok(rom.subarray(engine.SAVE_AREA_START).equals(base.subarray(engine.SAVE_AREA_START)));
console.log('Standalone programs, bank pointers and disabled progress sectors passed');
