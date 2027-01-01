// Unit-test the editor and offline sample bundle without serial or browser access.
import assert from 'node:assert/strict';
import fs from 'node:fs';
import vm from 'node:vm';
import { outFile } from './build_single_html.mjs';
const html = fs.readFileSync(outFile, 'utf8');
const scripts = [...html.matchAll(/<script>([\s\S]*?)<\/script>/g)].map(m => m[1]);
assert.equal(scripts.length,5);
globalThis.window = globalThis;
scripts.forEach((script, i) => {
  const code = new vm.Script(script);
  if (i < 3) code.runInThisContext();
});
const samples = Object.entries(window.ParadiseSamples).map(([name, b64]) =>
  new File([Buffer.from(b64, 'base64')],name));
assert.equal(samples.length,2);
class Element {
  children = [];
  classList = {toggle() {}};
  append(...nodes) { this.children.push(...nodes); }
  appendChild(node) { this.append(node); }
  add(node) { this.append(node); }
  setAttribute(k,v) { this[k]=v; }
  addEventListener(k,fn) { this[k]=fn; }
  set innerHTML(_) { this.children=[]; }
  getContext() { return {putImageData(){},drawImage(){},fillRect(){},fillText(){}}; }
}
const state={p8Carts:[]};
const el={p8CartList:new Element(),p8BudgetLabel:new Element(),p8BudgetBar:new Element()};
let invalidations=0;
const app=scripts.at(-1);
const editor=app.slice(app.indexOf('  const controlPresets'),app.indexOf('  function syncLangChips'));
const picker = new Element();
const add = new Function('state','el','document','Option','ImageData','refreshUI','invalidateBuildAndPreflight','fmtSizeCompact','showP8Error',
  editor+'\nreturn addP8CartFiles;')(state,el,{createElement:()=>new Element(),getElementById:id=>id==='active-cart'?picker:new Element()},Element,Element,()=>{},()=>invalidations++,String,msg=>assert.ok(!msg,msg));
await add(samples);
assert.equal(state.p8Carts.length,2);
const [orbit,buttons]=el.p8CartList.children;
assert.ok(!orbit.hidden && buttons.hidden);
picker.value = '1'; picker.onchange();
assert.ok(orbit.hidden && !buttons.hidden);
picker.value = '0'; picker.onchange();
const [heading,toolbar,grid,,warning]=orbit.children[1].children;
assert.equal(heading.textContent,'Controls · Platform');
const change=(index,value)=>{const field=grid.children[index].children[1];field.value=value;field.onchange();};
change(0,2);
assert.equal(heading.textContent,'Controls · Custom');
assert.ok(!warning.hidden && warning.textContent.includes('Left'));
toolbar.children[2].onclick();
assert.equal(warning.hidden,true);
assert.equal(heading.textContent,'Controls · Six buttons');
const maps=[[2,1,6,5,3,0,2],[1,2,3,5,6,4,4]];
maps[0].forEach((v,i)=>change(i,v));
assert.deepEqual(state.p8Carts.map(c=>c.controls),maps);
assert.ok(invalidations>=10);
if (process.argv[2]) {
  const options = {
    profile:'safe_max_v3',power_core:true,fine_ui_eco:true,compact_arc2:false,
    wave3_lz4_all_sprites:false,lossy_preset:'off',keep_languages:ParadiseEcoEngine.ALL_LANG_CODES,
    qol_wake_catchup_fix:true,qol_auto_sitter:true,qol_sitter_day_pass:true,qol_wake_shift:true,
    qol_alert_volume:true,qol_telemetry_hud:true,qol_travel_freeze:true,qol_no_sitter_penalty:true,
    app_totp_vault:true,app_pico8:true,totp_pin_enabled:false,totp_utc_off:-8,totp_accounts:[],
    p8_cart_blobs:state.p8Carts.map(c=>({name:c.name,bytes:c.rawBytes})),
    p8_controls:state.p8Carts.map(c=>c.controls)
  };
  const result=await ParadiseEcoEngine.patchRom(new Uint8Array(fs.readFileSync(process.argv[2])),options);
  assert.ok(fs.readFileSync(process.argv[3]).equals(result.patched),'embedded patch mismatch');
}
orbit.children[0].children[2].click();
assert.deepEqual(state.p8Carts.map(c=>c.controls),[maps[1]]);
console.log('Offline samples, editor presets, custom bindings, warnings and removal passed');
