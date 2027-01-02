// A synthetic image and in-memory UART applet. No hardware or retail ROM required.
import assert from 'node:assert/strict';
globalThis.window=globalThis;
await import('../web/flash-web.js');
const flash=window.ParadiseEcoFlash;
const live=new Uint8Array(0x1000000);
live.set(new TextEncoder().encode('SONIXDEV'));
live.fill(255,0xb7fc0,0x110000);
const view=new DataView(live.buffer);
live.set(new TextEncoder().encode('ARC2'),0x111000);
view.setUint32(0x111008,48,true);
view.setUint32(0x11100c,3,true);
view.setUint32(0x111004,51,true);
const key=0x99431749-7;
view.setUint32(0xd85000,7,true);
view.setUint32(0xd85ff8,key,true);
view.setUint32(0xd85ffc,~key,true);
const target=live.slice();
for(const addr of [0x14100,0x24100,0xb7fc0,0xb8000,0xb9000,0xba000]) target[addr]^=1;
const CMD_HELLO = 1, CMD_READ = 5, CMD_CRC = 6, CMD_WRITE_TEST = 8, CMD_WRITE_BEGIN = 9,
      CMD_WRITE_DATA = 10, CMD_WRITE_COMMIT = 11, CMD_WRITE_FINISH = 12, CMD_WRITE_STATE = 13,
      CMD_WRITE_SECTOR = 18, CMD_COMPARE_SECTORS = 19, CMD_BATCH_READ = 26;
const CAP_FAST_WRITE = 64, CAP_BATCH_READ = 2048;

function makeMockIo(initialFlash, faults = {}) {
  const flashMem = initialFlash.slice();
  const stageBuf = new Uint8Array(0x1000).fill(0xFF);
  let asm = [];
  let faultFired = false;
  let disconnected = false;
  let readFaults = 0;
  let lateRead;
  const stats = {
    divisors: [],
    writeSectorCalls: 0,
    writeCommitCalls: 0,
    writeDataCalls: 0,
    readCalls: 0,
    writtenAddrs: [],
    recoverChecks: [],
  };

  const u32 = (b, o) => (b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (b[o + 3] << 24)) >>> 0;
  const w32 = (b, o, v) => { b[o] = v & 255; b[o + 1] = (v >>> 8) & 255; b[o + 2] = (v >>> 16) & 255; b[o + 3] = (v >>> 24) & 255; };

  const io = {
    onData: null,
    baud: 460800,
    deviceBaud: 460800,
    async setBaud(rate) { this.baud = rate; },
    closed: false,
    stats,
    flashMem,
    sendReply(_session, type, seq, off, status, payload = new Uint8Array(0)) {
      const raw = new Uint8Array(28 + payload.length);
      raw.set([0x50, 0x41, 0x55, 0x31, 1, 1, type, 0]);
      // Match real firmware/flashapp.bin (0x1A28): replies always write session=0.
      w32(raw, 8, 0);
      w32(raw, 12, seq);
      w32(raw, 16, off >>> 0);
      raw[20] = payload.length & 255;
      raw[21] = payload.length >> 8;
      raw[22] = status & 255;
      raw[23] = status >> 8;
      raw.set(payload, 24);
      w32(raw, 24 + payload.length, flash.crc32(raw, 0, 24 + payload.length));
      const wire = flash.cobsEncode(raw);
      queueMicrotask(() => io.onData?.(wire));
    },
    handleFrame(dec) {
      if (disconnected || dec.length < 28) return;
      const type = dec[6];
      const session = u32(dec, 8);
      const seq = u32(dec, 12);
      const off = u32(dec, 16);
      const plen = dec[20] | (dec[21] << 8);
      const pl = dec.subarray(24, 24 + plen);
      if (this.baud !== this.deviceBaud) return;
      if (type === 20) {
        const div = u32(pl, 0);
        stats.divisors.push(div);
        this.deviceBaud = ({6:2000000, 8:1500000, 13:921600, 26:460800})[div];
        if (faults.lostBaudAck) return;
        return io.sendReply(session, type, seq, off, 0);
      }
      if (type === CMD_HELLO) {
        const p = new Uint8Array(44);
        p[8] = faults.editionId ?? 8;
        p[9] = 3;
        p[10] = 0; p[11] = 16; // 4096
        w32(p, 24, 0x0018405E);
        w32(p, 32, 0x1000000);
        w32(p, 40, CAP_FAST_WRITE | CAP_BATCH_READ | 128);
        return io.sendReply(session, type, seq, 0, 0, p);
      }
      if (type === CMD_READ) {
        stats.readCalls++;
        const len = u32(pl, 0);
        if (faults.preflightReadStall && off === 0) return;
        if (faults.stallAtHighSpeed && this.baud > 460800 && stats.writtenAddrs.includes(off)) return;
        if (faults.stalled && off === 0xcb000 && stats.writtenAddrs.includes(off)) return;
        if (faults.interruptReadback && stats.writtenAddrs.includes(off)) return;
        if (faults.retryReadback && stats.writtenAddrs.includes(off)) {
          if (readFaults++ === 0) {
            lateRead = () => io.sendReply(session, type, seq, off, 0, new Uint8Array(len));
            queueMicrotask(() => io.onData?.(Uint8Array.of(15, 9, 11)));
            return;
          }
          if (readFaults === 2) {
            lateRead();
            return io.sendReply(session, type, seq, off, 0, new Uint8Array(8));
          }
        }
        return io.sendReply(session, type, seq, off, 0, flashMem.subarray(off, off + len));
      }
      if (type === CMD_BATCH_READ) {
        for (let i = 0; i < 16; i++) {
          const s = off + i * 0x1000;
          io.sendReply(session, type, seq, s, 0, flashMem.subarray(s, s + 0x1000));
        }
        return io.sendReply(session, type, seq, off, 0, new Uint8Array(0));
      }
      if (type === CMD_CRC) {
        const len = u32(pl, 0);
        const p = new Uint8Array(4);
        w32(p, 0, flash.crc32(flashMem, off, len));
        return io.sendReply(session, type, seq, off, 0, p);
      }
      if (type === CMD_COMPARE_SECTORS) {
        let mask = 0;
        for (let i = 0; i < 16; i++) {
          const want = u32(pl, i * 4);
          if (flash.crc32(flashMem, off + i * 0x1000, 0x1000) !== want) mask |= (1 << i);
        }
        return io.sendReply(session, type, seq, off, 0, new Uint8Array([mask & 255, mask >> 8]));
      }
      if (type === CMD_WRITE_STATE) {
        const p = new Uint8Array(16);
        w32(p, 12, 1);
        return io.sendReply(session, type, seq, 0, 0, p);
      }
      if (type === CMD_WRITE_TEST) {
        return io.sendReply(session, type, seq, 0, 0, new Uint8Array(4));
      }
      if (type === CMD_WRITE_FINISH) {
        if (faults.lostFinish) return;
        return io.sendReply(session, type, seq, off, faults.finishStatus ?? 0);
      }
      if (type === CMD_WRITE_BEGIN) return io.sendReply(session, type, seq, off, 0);
      if (type === CMD_WRITE_DATA) {
        stats.writeDataCalls++;
        const rel = off & 0xFFF;
        stageBuf.set(pl, rel);
        return io.sendReply(session, type, seq, off, 0, new Uint8Array(0));
      }
      if (type === CMD_WRITE_COMMIT) {
        stats.writeCommitCalls++;
        stats.writtenAddrs.push(off);
        flashMem.set(stageBuf, off);
        const p = new Uint8Array(8);
        w32(p, 0, flash.crc32(flashMem, off, 0x1000));
        w32(p, 4, 0);
        return io.sendReply(session, type, seq, off, 0, p);
      }
      if (type === CMD_WRITE_SECTOR) {
        stats.writeSectorCalls++;
        if (faults.disconnectOnWrite && !faultFired) {
          faultFired = true;
          disconnected = true;
          return;
        }
        if (faults.badAckStatus !== undefined) {
          return io.sendReply(session, type, seq, off, faults.badAckStatus, new Uint8Array(0));
        }
        if (faults.badAckLen) {
          return io.sendReply(session, type, seq, off, 0, new Uint8Array(4));
        }
        if (faults.timeoutWithoutCommit && !faultFired) {
          faultFired = true;
          return; // drop ACK and do NOT write flash!
        }
        stats.writtenAddrs.push(off);
        flashMem.set(pl.subarray(0, 0x1000), off);
        if (faults.corruptSavesAfterWrite && !faultFired) {
          faultFired = true;
          flashMem[0xD29010] ^= 0xFF;
        }
        if (faults.timeoutAfterCommit && !faultFired) {
          faultFired = true;
          return; // flash ALREADY committed, drop ACK!
        }
        const p = new Uint8Array(8);
        w32(p, 0, flash.crc32(flashMem, off, 0x1000));
        w32(p, 4, 0);
        return io.sendReply(session, type, seq, off, 0, p);
      }
    },
    async write(bytes) {
      for (let i = 0; i < bytes.length; i++) {
        const b = bytes[i];
        if (b === 0) {
          if (asm.length) {
            const dec = flash.cobsDecode(Uint8Array.from(asm), asm.length);
            asm = [];
            io.handleFrame(dec);
          }
        } else {
          asm.push(b);
        }
      }
    },
    async close() { io.closed = true; },
  };
  return io;
}

// Speed up Link timeouts for fast unit testing (override ms > 200 -> 120ms)
const origReq = flash.Link.prototype.request;
flash.Link.prototype.request = function (type, off, pl, ms = 6000) {
  return origReq.call(this, type, off, pl, Math.min(ms, 120));
};
async function device(b,f={}){
 const io=makeMockIo(b,f);
 const dev=new flash.WebParadiseDevice(io,new flash.Link(io));
 await dev.hello();
 return {dev,io};
}
for(const base of [live,target]){
 const {dev,io}=await device(base);
 const plan=await dev.preflight(target,{source:base});
 const options={plan,snapshot:base};
 await assert.rejects(dev.flash(target,{plan}),/recovery snapshot/);
 await assert.rejects(dev.flash(target,{plan,snapshot:new Uint8Array(32)}),/Backup snapshot/);
 for(const i of [0x12000,0xd29010,0x111035,0,0x110010]){
  io.flashMem[i]^=1;
  await assert.rejects(dev.flash(target,options),/contents changed/);
  io.flashMem[i]^=1;
 }
 assert.equal(io.stats.writeSectorCalls,0);
 if (!plan.order.length) {
  const report = await dev.flash(target, options);
  assert.equal(report.finalization, 'acknowledged');
  assert.equal(report.sectors_written, 0);
  assert.equal(report.verified_blocks, 256);
  assert.equal(io.stats.writeSectorCalls, 0);
 }
 console.log('PASS stale plan, stale saves, archive, protected region, backup',plan.order.length);
}
for(const fault of ['timeoutAfterCommit','timeoutWithoutCommit','badAckStatus','badAckLen','disconnectOnWrite','corruptSavesAfterWrite','torn']){
 const {dev,io}=await device(live,{[fault]:fault==='badAckStatus'?5:true});
 const plan=await dev.preflight(target,{source:live});
 if(fault==='torn'){
  const put=dev.putSector.bind(dev);
  dev.putSector=async(...a)=>{await put(...a);io.flashMem[a[0]+150]^=1;};
 }
 const result=dev.flash(target,{plan,snapshot:live});
 if(fault.startsWith('timeout')){
  assert((await result).write_verified);assert.equal(Buffer.compare(io.flashMem,target),0);
  assert.equal(io.stats.writeCommitCalls,Number(fault==='timeoutWithoutCommit'));
 } else {
  await assert.rejects(result,({message})=>{console.log(message);return true;});
  if(fault!=='corruptSavesAfterWrite')assert.equal(io.stats.writeSectorCalls,1);
 }
 console.log('PASS',fault);
}
// Simulate a device returning a valid ACK followed by erased data at each
// write index. The next sector must never be requested.
const reference=(await device(live)).dev;
const fixedPlan=await reference.preflight(target,{source:live});
for(let k=0;k<fixedPlan.order.length;k++){
 const {dev,io}=await device(live);
 const put=dev.putSector.bind(dev);
 dev.putSector=async(...args)=>{
   await put(...args);
   if(args[0]===fixedPlan.order[k])io.flashMem.fill(255,args[0],args[0]+4096);
 };
 await assert.rejects(dev.flash(target,{plan:fixedPlan,snapshot:live}),/Immediate readback mismatch/);
 assert.equal(io.stats.writtenAddrs.length,k+1);
 assert(io.stats.writtenAddrs.every((x,i)=>fixedPlan.order[i]===x));
}
console.log('PASS erased readback at every write position, no further writes');
const {dev:wrong,io:wrongIo}=await device(live);
await assert.rejects(wrong.flash(target,{plan:{...fixedPlan,order:[...fixedPlan.order].reverse()},snapshot:live}),/order changed/);
assert.equal(wrongIo.stats.writeSectorCalls,0);

const {dev,io}=await device(live);
// Different-device source (Boot/PRAM or DPD mismatch) must be rejected
const diffBootSource = target.slice();
diffBootSource[0x100] ^= 1;
await assert.rejects(dev.preflight(target,{source:diffBootSource}),/Boot\/PRAM or DPD mismatch/);
const diffDpdSource = target.slice();
diffDpdSource[0x110010] ^= 1;
await assert.rejects(dev.preflight(target,{source:diffDpdSource}),/Boot\/PRAM or DPD mismatch/);

// Same-device upgrade with newer live saves must preserve live saves & splice cleanly
{
  const liveWithNewerSave = live.slice();
  liveWithNewerSave[0xD29010] ^= 0x5A;
  // Also simulate an existing on-device 2FA Vault ("T2FA") at 0xD20000 while target leaves 0xD20000 blank 0xFF!
  liveWithNewerSave.fill(0xFF, 0xD20000, 0xD21000);
  liveWithNewerSave.set(new TextEncoder().encode('T2FA'), 0xD20000);
  liveWithNewerSave[0xD20007] = 1;
  const targetWithBlankVault = target.slice();
  targetWithBlankVault.fill(0xFF, 0xD20000, 0xD21000);
  const { dev: upDev, io: upIo } = await device(liveWithNewerSave);
  const matching = await upDev.preflight(targetWithBlankVault, { source: live, knownBackup: liveWithNewerSave });
  assert.equal(matching.reused_backup, true, 'unchanged snapshot should skip the full dump');
  const upPlan = await upDev.preflight(targetWithBlankVault, {source: live, knownBackup: live});
  const oldVault = targetWithBlankVault.slice();
  oldVault.set(new TextEncoder().encode('T2FA'), 0xD20000);
  const oldPlan = await upDev.preflight(oldVault, {source: live, knownBackup: liveWithNewerSave});
  assert.equal(oldPlan.order.includes(0xd20000), false);
  oldVault[0xd20000] = 1;
  await assert.rejects(upDev.preflight(oldVault,{source: live, knownBackup: liveWithNewerSave}), /overlaps the device’s 2FA vault/);
  assert.equal(upPlan.reused_backup, false);
  assert.deepEqual(upPlan.backup_bytes, liveWithNewerSave, 'refresh changed blocks including the device save');
  assert.equal(upPlan.order.includes(0xD20000), false, 'existing live 2FA vault must NOT be erased when candidate leaves 0xD20000 blank');
  const upRes = await upDev.flash(targetWithBlankVault, { plan: upPlan, snapshot: liveWithNewerSave });
  assert(upRes.write_verified);
  assert.equal(upRes.verified_blocks, 256);
  assert.equal(upIo.flashMem[0xD29010], liveWithNewerSave[0xD29010], 'newer live save byte must remain untouched');
  assert.equal(upIo.flashMem[0xD20000], 0x54, 'existing live 2FA vault must survive firmware upgrade untouched');
}

for (const addr of [0,0x110000,0xd29000]) {
  const bad=target.slice();
  bad[addr]^=1;
  assert.throws(()=>flash.planSectors(live,bad),/must match/);
}
assert.equal(io.stats.writeSectorCalls,0);
assert((await dev.flash(target,{plan:fixedPlan,snapshot:live})).write_verified);
assert.deepEqual(io.flashMem,target);
assert.deepEqual(io.stats.writtenAddrs.slice(0,4),[0xb7000,0xb8000,0xb9000,0xba000]);
// Regression: Link.parse accepts real hardware session=0 replies and rejects mismatched non-zero sessions.
{
  const dummyIo = { onData: null, write: async () => {} };
  const lnk = new flash.Link(dummyIo);
  const mkFrame = (sess) => {
    const raw = new Uint8Array(28);
    raw.set([0x50, 0x41, 0x55, 0x31, 1, 1, CMD_HELLO, 0]);
    const dv = new DataView(raw.buffer);
    dv.setUint32(8, sess, true);
    dv.setUint32(12, 1, true);
    dv.setUint32(24, flash.crc32(raw, 0, 24), true);
    return raw;
  };
  assert(lnk.parse(mkFrame(0)) !== null, 'Link.parse must accept real flashapp.bin session=0 replies');
  assert(lnk.parse(mkFrame(lnk.session)) !== null, 'Link.parse accepts matching session');
  assert.equal(lnk.parse(mkFrame(lnk.session ^ 0x12345678)), null, 'Link.parse must reject mismatched non-zero session');
}
console.log('PASS backup, protected ranges, dependency order, session=0 hardware replies and full readback');

{
  const {dev,io} = await device(live, { retryReadback: true, lostFinish: true });
  const plan = await dev.preflight(target, {source: live});
  const report = await dev.flash(target, {plan, snapshot: live});
  assert.equal(dev.stats.readFailures, 2);
  assert.equal(dev.stats.recoveredReads, 1);
  assert.equal(dev.stats.completedWrites, plan.order.length);
  assert.equal(report.finalization, 'unconfirmed');
  assert.equal(report.write_verified, true);
  assert.equal(report.protected_hashes_verified, true);
  assert.equal(report.verified_written_sectors, plan.order.length);
  assert.deepEqual(io.stats.writtenAddrs, plan.order);
  console.log('PASS partial and late replies and malformed length recover without rewrites; lost finish keeps verified result');
}
{
  const {dev,io} = await device(live, { finishStatus: 7 });
  const plan = await dev.preflight(target, {source: live});
  const report = await dev.flash(target, {plan, snapshot: live});
  assert.equal(report.finalization, 'rejected');
  assert.match(report.finalization_detail, /status 7/);
  assert.equal(report.write_verified, true);
  assert.deepEqual(io.stats.writtenAddrs, plan.order);
  console.log('PASS explicit finish rejection is distinguishable from timeout');
}
{
  const {dev,io} = await device(live, { interruptReadback: true });
  const plan = await dev.preflight(target, {source: live});
  await assert.rejects(dev.flash(target, {plan, snapshot: live}), /Flash read error/);
  assert.deepEqual(io.stats.writtenAddrs, plan.order.slice(0, 1));
  const partial = io.flashMem.slice();
  partial[0xd29010] ^= 0x61;
  const resumed = await device(partial);
  const fresh = await resumed.dev.preflight(target, {source: live, knownBackup: live});
  assert.deepEqual(fresh.order, plan.order.slice(1));
  const report = await resumed.dev.flash(target, {plan: fresh, snapshot: partial});
  assert.equal(report.finalization, 'acknowledged');
  assert.deepEqual(resumed.io.stats.writtenAddrs, plan.order.slice(1));
  assert.deepEqual(resumed.io.flashMem.subarray(0xd29000), partial.subarray(0xd29000));
  console.log('PASS interrupted sector readback resumes from the live snapshot and preserves newer saves');
}

for (const [limit, div] of [[460800, null], [921600, 13], [2000000, 6]]) {
  flash.resetSessionBaud();
  const {dev, io} = await device(live);
  await flash.configureSpeed(dev, limit);
  assert.equal(dev.info.baud_rate, limit);
  assert.deepEqual(io.stats.divisors, div ? [div] : []);
  await flash.configureSpeed(dev, 460800);
  assert.equal(io.deviceBaud, 460800);
  assert.equal(io.baud, 460800);
  assert.deepEqual(io.stats.divisors, div ? [div, 26] : []);
  assert.equal(io.stats.writeSectorCalls, 0);
  io.onData(Uint8Array.of(5, 8, 0));
  assert.ok(dev.link.rejectedFrames);
}
for (const previous of [460800, 2000000]) {
  flash.resetSessionBaud();
  const {dev, io} = await device(live, {lostBaudAck:true});
  io.baud = io.deviceBaud = previous;
  await assert.rejects(flash.configureSpeed(dev, previous === 460800 ? 921600 : 460800), /confirm/);
  assert.equal(io.stats.writeSectorCalls, 0);
  assert.equal(io.baud, previous);
}
console.log('PASS speed limits, reconnect at high speed, dropped speed ACKs and malformed frame count');

for (const changed of [false,true]) {
  flash.resetSessionBaud();
  const faults = {stalled:true};
  const {dev,io} = await device(live, faults);
  await flash.configureSpeed(dev, 2000000);
  const image = target.slice();
  image[0xcb000] ^= 1;
  const plan = await dev.preflight(image,{source:live});
  io.reopen = async () => {
    faults.stalled = false;
    if (changed) io.flashMem[0xd29001] ^= 1;
  };
  const run = dev.flash(image,{plan,snapshot:live});
  if (changed) {
    await assert.rejects(run,/Interrupted image differs/);
    assert.deepEqual(io.stats.writtenAddrs,plan.order.slice(0,plan.order.indexOf(0xcb000)+1));
  } else {
    assert.equal((await run).protected_hashes_verified,true);
    assert.deepEqual(io.stats.writtenAddrs,plan.order);
  }
  assert.equal(dev.stats.timeouts,5);
  assert.equal(dev.stats.reopens,1);
  assert.equal(io.deviceBaud,2000000);
}
console.log('PASS 0xCB000 stall, same-port reopen at 2 Mbps, no repeated writes, stop on changed save');

{
  flash.resetSessionBaud();
  const faults = {};
  const {dev, io} = await device(live, faults);
  await flash.configureSpeed(dev, 2000000);
  const image = target.slice();
  image[0xcb000] ^= 1;
  const plan = await dev.preflight(image, {knownBackup: live});
  io.reopen = async () => { faults.stalled = false; };
  const report = await dev.flash(image, {plan, snapshot: live}, progress => {
    if (progress.phase === 'write' && progress.done === progress.total) faults.stalled = true;
  });
  assert.equal(report.write_verified, true);
  assert.equal(report.verified_written_sectors, plan.order.length);
  assert.deepEqual(io.stats.writtenAddrs, plan.order);
  assert.equal(dev.stats.reopens, 1);
  assert.equal(io.deviceBaud, 2000000);
  console.log('PASS final verification resumes at the current speed without issuing another write');
}

{
  flash.resetSessionBaud();
  const faults = {preflightReadStall:true};
  const {dev, io} = await device(live, faults);
  await flash.configureSpeed(dev, 2000000);
  io.reopen = async () => { faults.preflightReadStall = false; };
  const plan = await dev.preflight(target, {knownBackup: live});
  assert.deepEqual(plan.backup_bytes, live);
  assert.equal(dev.stats.reopens, 1);
  assert.equal(io.deviceBaud, 2000000);
  assert.equal(io.stats.writeSectorCalls, 0);
  console.log('PASS device check recovers a stalled read before writing');
}

{
  flash.resetSessionBaud();
  const {dev, io} = await device(live, {stallAtHighSpeed:true});
  await flash.configureSpeed(dev, 2000000);
  io.reopen = async () => {};
  const plan = await dev.preflight(target, {knownBackup: live});
  const report = await dev.flash(target, {plan, snapshot:live});
  assert.ok(report.write_verified);
  assert.deepEqual(io.stats.writtenAddrs, plan.order);
  assert.equal(dev.stats.reopens, 2);
  assert.equal(io.deviceBaud, 460800);
  console.log('PASS compatibility fallback only after a second failure at the current speed');
}

// Simulate a restart after persistence recorded an in-flight sector. Test
// both possible outcomes and unknown bytes anywhere in the snapshot.
for (const state of ['sent','unsent','torn','changed-save','changed-boot','changed-program','changed-neighbor']) {
  const {dev: first, io: firstIo} = await device(live);
  const {target_rom, backup_bytes, ...plan} = await first.preflight(target, {knownBackup:live});
  let checkpoint;
  await assert.rejects(first.flash(target, {plan, snapshot:live, checkpoint: next => {
    checkpoint = JSON.parse(JSON.stringify(next));
    if (next.verified === 1 && next.pending === null) throw new Error('Simulated tab crash');
  }}), /Simulated tab crash/);
  assert.deepEqual(firstIo.stats.writtenAddrs, plan.order.slice(0,1));
  // The attempted post-write checkpoint never commits in this scenario.
  assert.deepEqual(checkpoint, {pending:null, verified:1});
  checkpoint = {pending:0, verified:0};
  const intermediate = firstIo.flashMem.slice();
  const addr = plan.order[0];
  if (state === 'unsent') intermediate.set(live.subarray(addr,addr+4096),addr);
  if (state === 'torn') intermediate[addr+99] ^= 1;
  if (state === 'changed-save') intermediate[0xd29010] ^= 1;
  if (state === 'changed-boot') intermediate[0x40] ^= 1;
  if (state === 'changed-program') intermediate[0x81000] ^= 1;
  if (state === 'changed-neighbor') intermediate[(addr & ~0xffff) + 0x77] ^= 1;
  const {dev, io} = await device(intermediate);
  const run = dev.flash(target, {plan, snapshot:live, resume:checkpoint});
  if (['sent','unsent'].includes(state)) {
    const report = await run;
    assert.ok(report.write_verified);
    assert.deepEqual(io.stats.writtenAddrs, plan.order.slice(state === 'sent' ? 1 : 0));
    assert.deepEqual(io.flashMem, target);
  } else {
    await assert.rejects(run, /differ|changed/);
    assert.equal(io.stats.writeSectorCalls, 0);
  }
}
console.log('PASS journal validates live bytes, skips committed sectors, stops on unknown bytes');
