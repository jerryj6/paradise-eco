// Opaque black and transparent black have the same RGB. Their indices must differ.
import assert from 'node:assert/strict';
import fs from 'node:fs';
import vm from 'node:vm';
const source = fs.readFileSync('web/engine-web.js','utf8');
const ctx = { TextEncoder, TextDecoder };
vm.runInNewContext(source.replace('root.ParadiseEcoEngine = {',
  'root.ParadiseEcoEngine = { repackLz4Frames, tryRdLossySprite, decodeLz4Block, rd32,'), ctx);
const {repackLz4Frames, tryRdLossySprite, decodeLz4Block, rd32} = ctx.ParadiseEcoEngine;
const header = new Uint8Array(24);
header[6]=1;
header[8]=header[9]=128;
const original = repackLz4Frames(header,2,new Uint16Array(16),[new Uint8Array(8192).fill(0x10)],false);
for (const mode of ['hifi','balanced','extreme']) {
  const result = tryRdLossySprite(original,mode,false);
  assert.equal(result[5],1);
  const data = rd32(result,20);
  const start = data + rd32(result,data);
  const raw = decodeLz4Block(result.subarray(start,start+rd32(result,data+4)),0x53);
  assert.equal(raw.length,4096);
  assert.ok(raw.every(value => value === 0x44));
}
console.log('All three color settings preserve opaque black and transparent pixels.');
