// Local verification only. Supply your own stock Neon file and optional CLI builds.
import fs from 'node:fs';
import assert from 'node:assert/strict';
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
  const {results,frames,menu} = await analyzer.compareScreens(mode, () => true, (id, frame, before, after) => {
    if (archived) assert.deepEqual(archived.screenFrame(id, frame), after, 'preview mismatch for ' + id + '/' + frame);
    for (let p=3;p<before.length;p+=4) {
      if (before[p] !== after[p]) assert.fail('transparency changed for ' + id + '/' + frame);
    }
  });
  assert.ok(menu && menu.before.length === 128*128*4);
  assert.deepEqual(menu.before, analyzer.menuFrame());
  assert.deepEqual(menu.after, archived ? archived.menuFrame() : menu.before);
  assert.equal(menu.changed, 0);
  assert.ok(frames >= results.length && results.length >= 6);
  assert.equal(results[0].error === 0, mode === 'off');
  for (const [n, r] of results.entries()) {
    assert.ok(!n || results[n-1].error >= r.error);
    assert.equal(r.before.length, 128*128*4);
  }
  console.log(mode, frames, 'frames,', results.length, 'layers, transparency preserved');
}
