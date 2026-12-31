import assert from 'node:assert/strict';
import fs from 'node:fs';
globalThis.window = globalThis;
await import('../web/engine-web.js');
const { withBackupSave, inspectRom, SAVE_AREA_START } = ParadiseEcoEngine;
const stock = new Uint8Array(0x1000000);
const backup = stock.slice();
backup.fill(93, SAVE_AREA_START);
backup[0x14000] = 1;
const info = {wave:'Wave3', edition:'Neon Planets', arc2_checksum_ok:true, already_patched:false};
const eco = {...info, already_patched:true};
const merged = withBackupSave(stock, info, backup, eco);
assert.deepEqual(merged.subarray(SAVE_AREA_START), backup.subarray(SAVE_AREA_START));
assert.deepEqual(merged.subarray(0,SAVE_AREA_START), stock.subarray(0,SAVE_AREA_START));
assert.equal(stock[SAVE_AREA_START],0);
assert.equal(backup[0x14000],1);
for (const field of [{wave:'MyLab'}, {edition:'Land'}, {already_patched:true}, {arc2_checksum_ok:false}])
  assert.throws(()=>withBackupSave(stock,{...info,...field},backup,eco));
for (const pos of [0,0x10fff,0x110000,0x110fff]) {
  const bad = stock.slice();
  bad[pos]++;
  assert.throws(()=>withBackupSave(bad,info,backup,eco));
}
if (process.argv[2]) {
  const [a,b] = process.argv.slice(2).map(p=>new Uint8Array(fs.readFileSync(p)));
  b[SAVE_AREA_START+17] ^= 42;
  const paired = withBackupSave(a,await inspectRom(a),b,await inspectRom(b));
  assert.deepEqual(paired.subarray(SAVE_AREA_START),b.subarray(SAVE_AREA_START));
  assert.equal((await inspectRom(paired)).already_patched,false);
}
console.log('PASS stock firmware, separate save, source isolation and mismatches');
