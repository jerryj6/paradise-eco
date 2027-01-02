// Local verification only. Supply your own stock Neon file and optional CLI builds.
import fs from 'node:fs';
import assert from 'node:assert/strict';
import '../web/assets/gameplay.js';
import engine from '../web/engine-web.js';
const base = new Uint8Array(fs.readFileSync(process.argv[2]));
const analyzer = engine.createSpaceAnalyzer(base);
await analyzer.warmUp();
assert.equal(await analyzer.compareScreens('balanced', () => false), null);
for (const [i, mode] of ['off','hifi','balanced','extreme'].entries()) {
  const file = process.argv[i+3];
  const target = file && new Uint8Array(fs.readFileSync(file));
  if (target) assert.deepEqual(target.subarray(engine.SAVE_AREA_START), base.subarray(engine.SAVE_AREA_START));
  const archived = target && engine.createSpaceAnalyzer(target);
  const {results,frames} = await analyzer.compareScreens(mode, () => true, (id, frame, before, after) => {
    if (archived) assert.deepEqual(archived.screenFrame(id, frame), after, 'preview mismatch for ' + id + '/' + frame);
    for (let p=3;p<before.length;p+=4) {
      if (before[p] !== after[p]) assert.fail('transparency changed for ' + id + '/' + frame);
    }
  });
  const captures = await analyzer.gameplayFrames(mode);
  assert.equal(new Set(captures.map(r => r.id)).size, 12);
  for (const [n, r] of captures.entries()) {
    assert.ok(!n || captures[n-1].error >= r.error);
    assert.equal(r.after.length, 65536);
    for (let p=3;p<65536;p+=4) assert.equal(r.after[p],255);
    if (mode === 'off') assert.deepEqual(r.after,r.before);
  }
  assert.equal(captures[0].changed === 0, mode === 'off');
  assert.ok(frames >= results.length && results.length >= 6);
  assert.equal(results[0].error === 0, mode === 'off');
  for (const [n, r] of results.entries()) {
    assert.ok(!n || results[n-1].error >= r.error);
    assert.equal(r.before.length, 128*128*4);
  }
  console.log(mode, frames, 'frames,', results.length, 'layers, transparency preserved');
}
