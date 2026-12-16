// SPDX-License-Identifier: MPL-2.0
// Node.js tests for site/flasher.js: 20/36-block UFW .fwsc decoding & family cross-flash guards.
import assert from 'node:assert/strict';
import fs from 'node:fs';
import { createRequire } from 'node:module';
import path from 'node:path';

const require = createRequire(import.meta.url);
const F = require('../site/flasher.js');

function encCrypt(buf, off, size, key = 0xFFFF) {
  let k = key & 0xFFFF;
  for (let i = 0; i < size; i++) {
    buf[off + i] ^= k & 0xFF;
    k = (k & 0x8000) ? (((k << 1) ^ 0x1021) & 0xFFFF) : ((k << 1) & 0xFFFF);
  }
}

function buildSyntheticFwsc(product, blocks) {
  const flash = new Uint8Array(64).fill(0xA5);
  const loaderMark = Buffer.from('FELUCCA-LOADER-1', 'ascii');
  const ota = new Uint8Array(64).fill(0x5A);
  ota.set(loaderMark, 8);

  const files = [
    { type: 0, name: 'flash.bin', data: flash },
    { type: 100, name: 'ota.bin', data: ota },
  ];
  let off = 0x400;
  const entries = [];
  for (let i = 0; i < files.length; i++) {
    off = (off + 0xFF) & ~0xFF;
    const d = files[i].data;
    const e = new Uint8Array(0x50);
    const dv = new DataView(e.buffer);
    dv.setUint16(0, files[i].type, true);
    dv.setUint16(2, i, true);
    dv.setUint16(4, F.crc16(d), true);
    dv.setUint16(6, 0, true);
    dv.setUint32(8, off, true);
    dv.setUint32(12, d.length, true);
    dv.setUint32(16, (d.length + 31) & ~31, true);
    Buffer.from(files[i].name, 'ascii').copy(Buffer.from(e.buffer), 0x40);
    entries.push({ e, off, d });
    off += d.length;
  }
  const total = Math.max(off, blocks * F.KEEP + 32);
  const hdr = new Uint8Array(0x40);
  const hdv = new DataView(hdr.buffer);
  hdv.setUint32(4, total, true);
  hdv.setUint16(8, files.length, true);
  hdv.setUint16(10, 0x0004, true);
  hdv.setUint16(12, 0x0200, true);
  Buffer.from('AC791N', 'ascii').copy(Buffer.from(hdr.buffer), 16);

  const lst = new Uint8Array(files.length * 0x50);
  entries.forEach((it, idx) => {
    const encEnt = it.e.slice();
    encCrypt(encEnt, 0, 0x50);
    lst.set(encEnt, idx * 0x50);
  });
  hdv.setUint16(2, F.crc16(lst), true);
  hdv.setUint16(0, F.crc16(hdr.subarray(2, 0x40)), true);
  encCrypt(hdr, 0, 0x40);

  const logical = new Uint8Array(total).fill(0xFF);
  logical.set(hdr, 0);
  logical.set(lst, 0x40);
  entries.forEach((it) => logical.set(it.d, it.off));

  const out = [];
  for (let i = 0; i < blocks; i++) {
    out.push(...logical.subarray(i * F.KEEP, (i + 1) * F.KEEP));
    const m = i < product.length ? ((product.charCodeAt(i) + i + 1) & 0xFF) : 0x7D;
    out.push(m);
  }
  out.push(...logical.subarray(blocks * F.KEEP));
  return new Uint8Array(out);
}

function makeIdentitySysex(text) {
  const payload = new Uint8Array(34);
  payload[0] = 0x00;
  payload[1] = 0x59;
  payload[2] = 0x11;
  Buffer.from(text, 'ascii').copy(Buffer.from(payload.buffer), 6);
  const packed = F.pack7(payload);
  const pkt = new Uint8Array(packed.length + 2);
  pkt[0] = 0xF0;
  pkt.set(packed, 1);
  pkt[pkt.length - 1] = 0xF7;
  return pkt;
}

function makeMockMidiAccess(portName, deviceIdentity) {
  const inPort = {
    name: portName,
    state: 'connected',
    onmidimessage: null,
    async open() {},
    async close() {},
  };
  const outPort = {
    name: portName,
    state: 'connected',
    async open() {},
    async close() {},
    send(pkt) {
      if (pkt[0] === 0xF0 && pkt[1] === 0x00 && pkt[2] === 0x32 && pkt[3] === 0x45) {
        queueMicrotask(() => {
          if (inPort.onmidimessage) {
            inPort.onmidimessage({ data: makeIdentitySysex(deviceIdentity) });
          }
        });
      }
    },
  };
  return {
    inputs: new Map([['in0', inPort]]),
    outputs: new Map([['out0', outPort]]),
  };
}

// 1. PORT_RE and familyOf coverage
for (const name of ['FM-1', 'SUM-1 FM-1', 'SMK-37 Elite', 'SMK-37 Pro', 'MKE-P37', 'SINCO SMK37']) {
  assert.ok(F.PORT_RE.test(name), `PORT_RE should match ${name}`);
}
assert.equal(F.familyOf('FM-1_8915'), 'fm1');
assert.equal(F.familyOf('ota-FM-1_015'), 'fm1');
assert.equal(F.familyOf('SMK-37 Elite_8915'), 'smk37');
assert.equal(F.familyOf('SMK-37 Pro_8915'), 'smk37');
assert.equal(F.familyOf('MKE-P37_8915'), 'smk37');
assert.equal(F.familyOf('ota-SMK-37 Elite_016'), 'smk37');
assert.equal(F.familyOf('ota-SMK-37 Pro_016'), 'smk37');

// 2. Synthetic 20-block and 36-block UFW .fwsc decoding & CRC validation
const synFm1 = buildSyntheticFwsc('FM-1_8915', 20);
const pkgFm1 = await F.validatePackage(synFm1);
assert.equal(pkgFm1.product, 'FM-1_8915');
assert.equal(pkgFm1.family, 'fm1');
assert.equal(pkgFm1.blocks, 20);

const synSmk = buildSyntheticFwsc('SMK-37 Elite_8915', 36);
const pkgSmk = await F.validatePackage(synSmk);
assert.equal(pkgSmk.product, 'SMK-37 Elite_8915');
assert.equal(pkgSmk.family, 'smk37');
assert.equal(pkgSmk.blocks, 36);

// Corrupt flash.bin byte (logical 0x408 = raw 0x408 + 36 blocks) inside 36-block .fwsc must fail validatePackage(!force)
const badSmk = synSmk.slice();
badSmk[0x408 + 36] ^= 0xFF;
await assert.rejects(() => F.validatePackage(badSmk, false), /CRC|Invalid/);

// 3. Cross-flash guards on BOTH normal install AND loader resume (even with force: true)
await assert.rejects(
  () => F.installFirmware(makeMockMidiAccess('SUM-1 FM-1', 'FM-1_8915'), synSmk, { force: true }),
  /family mismatch/i
);
await assert.rejects(
  () => F.installFirmware(makeMockMidiAccess('SUM-1 SMK-37 Elite', 'SMK-37 Elite_8915'), synFm1, { force: true }),
  /family mismatch/i
);
await assert.rejects(
  () => F.installFirmware(makeMockMidiAccess('OTA Loader', 'ota-FM-1_015'), synSmk, { force: true }),
  /family mismatch/i
);
await assert.rejects(
  () => F.installFirmware(makeMockMidiAccess('OTA Loader', 'ota-SMK-37 Elite_016'), synFm1, { force: true }),
  /family mismatch/i
);

// 4. Validate real built .fwsc packages when present
const root = path.resolve(path.dirname(new URL(import.meta.url).pathname), '..');
const builtTargets = [
  ['build/fm1/sum1.fwsc', 'FM-1_8915', 'fm1', 20],
  ['build/smk37-elite/sum1-smk37-elite.fwsc', 'SMK-37 Elite_8915', 'smk37', 36],
  ['build/smk37-pro/sum1-smk37-pro.fwsc', 'SMK-37 Pro_8915', 'smk37', 36],
  ['build/smk37-mke/sum1-smk37-mke.fwsc', 'MKE-P37_8915', 'smk37', 36],
];
let checkedBuilt = 0;
for (const [rel, prod, fam, blk] of builtTargets) {
  const full = path.join(root, rel);
  if (!fs.existsSync(full)) continue;
  const info = await F.validatePackage(fs.readFileSync(full));
  assert.equal(info.product, prod);
  assert.equal(info.family, fam);
  assert.equal(info.blocks, blk);
  assert.equal(info.hasLoaderMark, true);
  checkedBuilt++;
}

console.log(`PASS: SUM-1 WebMIDI flasher tests (20/36-block UFW, cross-flash guards, built_fwsc=${checkedBuilt})`);
