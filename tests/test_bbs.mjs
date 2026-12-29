import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import vm from 'node:vm';
import zlib from 'node:zlib';
import { fileURLToPath } from 'node:url';

import {
  BOARD_NAMES,
  FADER_BANKS,
  FX_META,
  MIDI_BANK_NAMES,
  MIDI_TEMPLATES,
  PARAM_GROUP,
  PKT_MAGIC_0,
  PKT_MAGIC_1,
  PKT_TYPE,
  PKT_VERSION,
  P_MIDI,
  P_SEND,
  P_STRIP,
  SCOPE,
  crc16,
  createDefaultState,
  decodePacket,
  formatDuckSrc,
  formatFxParam,
  packMidiLabel,
  packParamSet,
  packSimple,
  packWifiCreds,
  parseBusSnapshot,
  parseMetersPacket,
  parseMidiLabel,
  parseMidiSnapshot,
  parseParamSet,
  parseSendSnapshot,
  parseSysDiag,
  sysexDecode,
  sysexEncode,
  verifyPacketCrc,
} from '../bbs/src/protocol.js';
import { Fm1Transport, bleMidiDecodePacket, bleMidiEncodeSysex, getTransportAvailability } from '../bbs/src/io.js';
import { hitTestLcd, renderLcdCanvas } from '../bbs/src/lcd.js';
import {
  LiveAudioMonitor, REC_HEADER_BYTES, RecDemuxer, buildStoreZipParts, buildWavBlobParts,
  crc32Update, formatRecStamp, levelToGainQ15, measureMixPeak, measurePcmPeak, parseRecHeader, sanitizeTakePrefix,
} from '../bbs/src/rec.js';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(__dirname, '..');

// 1. Standard CCITT CRC-16 check ("123456789" -> 0x29B1)
const chk = new TextEncoder().encode('123456789');
assert.equal(crc16(chk), 0x29b1);

// 2. SysEx 7-bit round-trip (F0 7D 53 31 ... F7) and VizardFM prefix rejection
for (let n = 0; n <= 96; n++) {
  const raw = new Uint8Array(n);
  for (let i = 0; i < n; i++) raw[i] = (i * 37 + 0x80) & 0xff;
  const sx = sysexEncode(raw);
  assert.equal(sx[0], 0xf0);
  assert.equal(sx[1], 0x7d);
  assert.equal(sx[2], 0x53);
  assert.equal(sx[3], 0x31);
  assert.equal(sx[sx.length - 1], 0xf7);
  for (let j = 1; j < sx.length - 1; j++) assert.equal(sx[j] & 0x80, 0);
  const dec = sysexDecode(sx);
  assert.deepEqual(dec, raw);
}
assert.equal(sysexDecode(new Uint8Array([0xf0, 0x7d, 0x46, 0x31, 0x00, 0x01, 0xf7])), null);

// 3. BLE-MIDI packet framing round-trip (both single-packet and fragmented MTU=20)
{
  const big = new Uint8Array(64);
  for (let i = 0; i < big.length; i++) big[i] = i * 4;
  const sx = sysexEncode(big);
  for (const mtu of [180, 20]) {
    const chunks = bleMidiEncodeSysex(sx, mtu, 123);
    assert.ok(chunks.length >= 1);
    const rx = { inSysex: false, sysex: [], rs: 0, msg: [], need: 0 };
    const msgs = [];
    for (const c of chunks) msgs.push(...bleMidiDecodePacket(c, rx));
    assert.equal(msgs.length, 1);
    assert.deepEqual(sysexDecode(msgs[0]), big);
  }
}

// 4. PARAM_SET + simple packets + Wi-Fi provisioning
{
  const p = packParamSet(SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.PAN, -32);
  assert.equal(p.length, 12);
  assert.ok(verifyPacketCrc(p));
  const parsed = parseParamSet(p);
  assert.deepEqual(parsed, { scope: -1, group: 0, slot: 0, param: 1, val: -32 });

  const sync = packSimple(PKT_TYPE.SYNC_REQ);
  assert.equal(sync.length, 6);
  assert.ok(verifyPacketCrc(sync));
  assert.equal(decodePacket(sync).type, PKT_TYPE.SYNC_REQ);

  const w = packWifiCreds('StudioNet', 'secret123');
  assert.ok(verifyPacketCrc(w));
  assert.equal(w[3], PKT_TYPE.WIFI_PROVISION);
  assert.equal(w[4], 9);
  assert.equal(w[5], 9);
}

// 5. METERS, CH/MASTER BUS_SNAPSHOT, and SYS_DIAG parsing
{
  const m = new Uint8Array(32);
  const dv = new DataView(m.buffer);
  m[0] = PKT_MAGIC_0; m[1] = PKT_MAGIC_1; m[2] = PKT_VERSION; m[3] = PKT_TYPE.METERS;
  dv.setUint16(4, 77, true);
  m[6] = 128; m[10] = 64; m[14] = 200; m[15] = 190;
  m[16] = 0b10110001; // ch0 active, clip, bpmRunning, dacEnabled
  m[17] = 0b01000010; // ch1 mute, ch2 solo
  m[18] = (1 << 2) | (2 << 5); // vocCh=0, selectedCh=1
  m[19] = 0x48; // focusedFx=8, kMode=0, vocHold=true
  dv.setUint16(20, 128, true);
  m[22] = 32; m[23] = 88 | 0x80; // battery=88, duckActive=true
  dv.setInt8(25, -42);
  m[26] = 60; m[27] = 64;
  dv.setUint16(30, crc16(m, 30), true);

  const pm = parseMetersPacket(m);
  assert.equal(pm.seq, 77);
  assert.equal(pm.chActive[0], true);
  assert.equal(pm.chMute[1], true);
  assert.equal(pm.chSolo[2], true);
  assert.equal(pm.vocCh, 0);
  assert.equal(pm.selectedCh, 1);
  assert.equal(pm.focusedFx, 8);
  assert.equal(pm.vocHold, true);
  assert.equal(pm.bpm, 128);
  assert.equal(pm.batteryPct, 88);
  assert.equal(pm.duckActive, true);
  assert.equal(pm.wifiRssi, -42);
  assert.deepEqual(pm.vocNotes, [60, 64, 0, 0]);

  // S1_KMODE_EQ encodes as rawKm=3 with vcode=0 -> kMode=4; rawKm=3 with vcode=1 -> kMode=3 (VOC)
  m[18] = 0;
  m[19] = 0x30;
  dv.setUint16(30, crc16(m, 30), true);
  const pmEq = parseMetersPacket(m);
  assert.equal(pmEq.vocCh, -1);
  assert.equal(pmEq.kMode, 4);

  m[18] = (1 << 2);
  m[19] = 0x30;
  dv.setUint16(30, crc16(m, 30), true);
  const pmVoc = parseMetersPacket(m);
  assert.equal(pmVoc.vocCh, 0);
  assert.equal(pmVoc.kMode, 3);

  // Legacy 96-byte CH_SNAP (no device name)
  const chSnap = new Uint8Array(96);
  const cdv = new DataView(chSnap.buffer);
  chSnap[0] = PKT_MAGIC_0; chSnap[1] = PKT_MAGIC_1; chSnap[2] = PKT_VERSION; chSnap[3] = PKT_TYPE.BUS_SNAPSHOT;
  chSnap[4] = 2;
  chSnap[5] = 0b11011001; // active, phaseInv, lowCut=1, inMode=3
  chSnap[6] = 200;
  cdv.setInt8(7, -15);
  cdv.setInt8(8, 6);
  cdv.setUint32(12, 48000, true);
  chSnap[25] = 1; // fxBypass
  chSnap[26 + 8 * 4] = 140; // ECHO SND=140
  cdv.setInt8(90, -3); chSnap[92] = 64; cdv.setInt8(91, 5); cdv.setInt8(93, 2);
  cdv.setUint16(94, crc16(chSnap, 94), true);
  const pcs = parseBusSnapshot(chSnap);
  assert.equal(pcs.busId, 2);
  assert.equal(pcs.active, true);
  assert.equal(pcs.fxBypass, true);
  assert.equal(pcs.phaseInv, true);
  assert.equal(pcs.lowCut, 1);
  assert.equal(pcs.inMode, 3);
  assert.equal(pcs.pan, -15);
  assert.equal(pcs.preDb, 6);
  assert.equal(pcs.srcRate, 48000);
  assert.equal(pcs.name, '');
  assert.equal(pcs.fx[8][0], 140);
  assert.deepEqual(pcs.eq, { low: -3, mid: 5, frq: 64, hi: 2 });

  // New 112-byte CH_SNAP with mixed-case USB device name
  const chSnap112 = new Uint8Array(112);
  chSnap112.set(chSnap.subarray(0, 94), 0);
  chSnap112.set(new TextEncoder().encode('Blue Yeti Mic'), 94);
  new DataView(chSnap112.buffer).setUint16(110, crc16(chSnap112, 110), true);
  const pcs112 = parseBusSnapshot(chSnap112);
  assert.ok(pcs112);
  assert.equal(pcs112.busId, 2);
  assert.equal(pcs112.srcRate, 48000);
  assert.equal(pcs112.name, 'Blue Yeti Mic');

  const mstSnap = new Uint8Array(80);
  const mdv = new DataView(mstSnap.buffer);
  mstSnap[0] = PKT_MAGIC_0; mstSnap[1] = PKT_MAGIC_1; mstSnap[2] = PKT_VERSION; mstSnap[3] = PKT_TYPE.BUS_SNAPSHOT;
  mstSnap[4] = 0xff;
  mstSnap[5] = 0b00110010; // dacEnabled, midiClkOn, saveDirty
  mstSnap[6] = 210; mstSnap[7] = 200;
  mdv.setUint16(12, 132, true);
  mdv.setInt8(18, 4); mdv.setInt8(19, -2); mstSnap[20] = 192; mdv.setInt8(21, 6);
  mstSnap[22] = 1; mstSnap[23] = 200; mstSnap[24] = 90; mstSnap[25] = 80;
  mdv.setUint16(78, crc16(mstSnap, 78), true);
  const pms = parseBusSnapshot(mstSnap);
  assert.equal(pms.busId, -1);
  assert.equal(pms.dacEnabled, true);
  assert.equal(pms.midiClkOn, true);
  assert.equal(pms.midiClkMode, 1);
  assert.equal(pms.saveDirty, true);
  assert.equal(pms.bpm, 132);
  assert.equal(pms.fx.length, 13);
  assert.deepEqual(pms.eq, { low: 4, mid: -2, frq: 192, hi: 6 });
  assert.deepEqual(pms.duck, { src: 1, dep: 200, thr: 90, rel: 80 });
  assert.deepEqual([0, 1, 4, 5, 8, 9, 12].map(formatDuckSrc), ['OFF', 'CH1', 'CH4', '1 LP', '4 LP', '1 PR', '4 PR']);
  mstSnap[22] = 5;
  mdv.setUint16(78, crc16(mstSnap, 78), true);
  assert.equal(parseBusSnapshot(mstSnap).duck.src, 5);
  mstSnap[22] = 9;
  mdv.setUint16(78, crc16(mstSnap, 78), true);
  assert.equal(parseBusSnapshot(mstSnap).duck.src, 9);
  mstSnap[22] = 1;
  mdv.setUint16(78, crc16(mstSnap, 78), true);

  // 3-way MIDI CLK + uiScreen + editPage + bleConnected encoding in master snapshot out[17]
  mstSnap[17] = 1 | (2 << 1) | (3 << 3) | (2 << 5) | 128;
  mdv.setUint16(78, crc16(mstSnap, 78), true);
  const pmsExt = parseBusSnapshot(mstSnap);
  assert.equal(pmsExt.bleEnabled, true);
  assert.equal(pmsExt.bleConnected, true);
  assert.equal(pmsExt.midiClkOn, true);
  assert.equal(pmsExt.midiClkMode, 2);
  assert.equal(pmsExt.uiScreen, 3);
  assert.equal(pmsExt.editPage, 2);

  mstSnap[5] = 0b00100010; // midiClk bit 0
  mstSnap[17] = 0;
  mdv.setUint16(78, crc16(mstSnap, 78), true);
  const pmsOff = parseBusSnapshot(mstSnap);
  assert.equal(pmsOff.midiClkOn, false);
  assert.equal(pmsOff.midiClkMode, 0);

  const diag = new Uint8Array(64);
  const ddv = new DataView(diag.buffer);
  diag[0] = PKT_MAGIC_0; diag[1] = PKT_MAGIC_1; diag[2] = PKT_VERSION; diag[3] = PKT_TYPE.SYS_DIAG;
  ddv.setUint32(4, 42, true);
  ddv.setUint32(12, 690, true);
  ddv.setUint32(16, 2000, true);
  diag[20] = 58;
  diag[22] = 2 | (3 << 6); // wifiClients=2, faderBank=3 (RVB)
  diag[23] = 4 | (2 << 4); // probed=4, boardId=2 (SMK-37 Elite)
  diag[24] = 100; diag[25] = 0; ddv.setUint16(26, 2, true);
  diag.set(new TextEncoder().encode('192.168.4.1'), 40);
  diag.set(new TextEncoder().encode('0.4.0'), 56);
  ddv.setUint16(62, crc16(diag, 62), true);
  const pd = parseSysDiag(diag);
  assert.equal(pd.isrMaxUs, 42);
  assert.equal(pd.alnkMaxUs, 690);
  assert.equal(pd.busLoadPct, 58);
  assert.equal(pd.wifiClients, 2);
  assert.equal(pd.faderBank, 3);
  assert.equal(FADER_BANKS[pd.faderBank], 'RVB');
  assert.equal(pd.probed, 4);
  assert.equal(pd.boardId, 2);
  assert.equal(BOARD_NAMES[pd.boardId], 'SMK-37 Elite');
  assert.equal(pd.channels[0].deliveryPct, 100);
  assert.equal(pd.channels[0].underruns, 2);
  assert.equal(pd.wifiIp, '192.168.4.1');
  assert.equal(pd.version, '0.4.0');
}

// 6. FX metadata, default Master scope & formatter parity with src/mix/s1_mixer.c
assert.equal(createDefaultState().selectedScope, SCOPE.MASTER);
assert.equal(FX_META.length, 16);
for (const fx of FX_META) {
  assert.ok(fx.shortName && fx.fullName, `Missing expanded name for ${fx.name}`);
  assert.equal(fx.paramLabels.length, 4);
  for (let i = 0; i < 4; i++) {
    assert.ok(fx.paramLabels[i].includes(`[${fx.params[i]}]`), `Missing param acronym [${fx.params[i]}] in ${fx.paramLabels[i]}`);
  }
}
assert.equal(formatFxParam(4, 1, 128), '1/16');  // GATE DIV
assert.equal(formatFxParam(5, 1, 64), '1/4');    // TREM DIV
assert.equal(formatFxParam(7, 1, 200), 'HI');    // KILL MOD
assert.equal(formatFxParam(8, 1, 128), '1/8');   // ECHO DIV
assert.equal(formatFxParam(9, 3, 255), '45ms');  // REVERB PRE
assert.equal(formatFxParam(11, 1, 0), '0.1H');   // PHASER RAT
assert.equal(formatFxParam(12, 2, 128), '1.0x'); // STUT PIT
assert.equal(formatFxParam(13, 1, 255), '100ms');// TUNE SPD
assert.equal(formatFxParam(14, 1, 128), 'TRI');  // CHOIR VOI
assert.equal(formatFxParam(15, 2, 255), '+12.0');// AFB SHF
assert.equal(formatFxParam(0, 0, 255), '100%');

// 6b. METERS packet dry chromatic tuner decoding (vocCh < 0 vs vocCh >= 0)
{
  const mkMeters = (bfl, b26, b27, b28, b29) => {
    const p = new Uint8Array(32);
    p[0] = PKT_MAGIC_0;
    p[1] = PKT_MAGIC_1;
    p[2] = PKT_VERSION;
    p[3] = PKT_TYPE.METERS;
    p[18] = bfl;
    p[26] = b26;
    p[27] = b27;
    p[28] = b28;
    p[29] = b29 & 0xff;
    const c = crc16(p.subarray(0, 30), 30);
    p[30] = c & 0xff;
    p[31] = (c >> 8) & 0xff;
    return p;
  };
  const m1 = parseMetersPacket(mkMeters(0x00, 1, 1, 69, -2));
  assert.ok(m1 && m1.tuner);
  assert.deepEqual(m1.tuner, { ch: 0, voiced: true, midi: 69, cents: -2 });
  const m2 = parseMetersPacket(mkMeters(0x04, 1, 1, 69, -2)); // vocCh = 0 suppresses tuner
  assert.ok(m2 && m2.tuner === null);
}

// 6c. Fm1Transport auto-reconnect, silence watchdog & mode-switch cancellation
{
  const origWs = globalThis.WebSocket;
  const origNavDesc = Object.getOwnPropertyDescriptor(globalThis, 'navigator');
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const sockets = [];
  class MockWs {
    static OPEN = 1;
    static CLOSED = 3;
    constructor(url) {
      this.url = url;
      this.readyState = 0;
      this.sent = [];
      this.closed = false;
      sockets.push(this);
    }
    send(b) { this.sent.push(b); }
    close() { this.closed = true; this.readyState = 3; }
  }
  const createMockBle = () => {
    let connectCalls = 0;
    const devListeners = {};
    const charObj = {
      addEventListener() {},
      async startNotifications() {},
    };
    const dev = {
      name: 'SUM-1 BLE',
      listeners: devListeners,
      addEventListener(ev, fn) { (devListeners[ev] ||= []).push(fn); },
      removeEventListener(ev, fn) {
        if (devListeners[ev]) devListeners[ev] = devListeners[ev].filter((x) => x !== fn);
      },
      gatt: {
        connected: false,
        async connect() {
          connectCalls++;
          this.connected = true;
          return {
            async getPrimaryService() {
              return { async getCharacteristic() { return charObj; } };
            },
          };
        },
        disconnect() { this.connected = false; },
      },
    };
    return {
      dev,
      getConnectCalls: () => connectCalls,
      fireDisconnect() {
        dev.gatt.connected = false;
        for (const fn of [...(devListeners.gattserverdisconnected || [])]) fn();
      },
    };
  };

  const bleMock = createMockBle();
  let t;
  try {
    globalThis.WebSocket = MockWs;
    Object.defineProperty(globalThis, 'navigator', {
      configurable: true,
      value: {
        bluetooth: {
          async requestDevice() { return bleMock.dev; },
        },
      },
    });

    const statuses = [];
    const connects = [];
    t = new Fm1Transport(null, (txt, mode) => statuses.push({ txt, mode }), (m, rec) => connects.push({ m, rec }));

    // A. WS drop auto-reconnects when preferredMode === 'WS'
    t.connectWebSocket('ws://192.168.4.1/ws');
    assert.equal(sockets.length, 1);
    sockets[0].readyState = 1;
    sockets[0].onopen();
    assert.equal(t.mode, 'WS');
    assert.equal(t.preferredMode, 'WS');
    assert.deepEqual(connects[0], { m: 'WS', rec: false });

    t.wsRetryMs = 20;
    sockets[0].onclose();
    assert.equal(t.mode, 'DISCONNECTED');
    assert.ok(statuses.some((s) => /reconnecting/i.test(s.txt)));
    await sleep(45);
    assert.equal(sockets.length, 2);
    sockets[1].readyState = 1;
    sockets[1].onopen();
    assert.deepEqual(connects[1], { m: 'WS', rec: true });

    // B. WS silence watchdog sends PING at >=3s and force-reconnects at >=5s
    const sentBefore = sockets[1].sent.length;
    t.lastRxMs = Date.now() - 3200;
    t.checkWsWatchdog();
    assert.equal(sockets[1].sent.length, sentBefore + 1);
    assert.equal(t.wsPingSent, true);
    t.lastRxMs = Date.now() - 5200;
    t.checkWsWatchdog();
    assert.equal(sockets[1].closed, true);
    assert.equal(t.mode, 'DISCONNECTED');
    assert.ok(t.wsRetryTimer !== null);

    // C. Switching to BLE cancels pending WS reconnect and prevents WS takeover
    const bleOk = await t.connectBleMidi();
    assert.equal(bleOk, true);
    assert.equal(t.preferredMode, 'BLE');
    assert.equal(t.mode, 'BLE');
    assert.equal(t.wsRetryTimer, null);
    const sockCountAfterBle = sockets.length;
    await sleep(600);
    assert.equal(sockets.length, sockCountAfterBle);

    // D. BLE unexpected drop auto-reconnects; manual disconnect stops retries
    t.bleRetryMs = 20;
    bleMock.fireDisconnect();
    assert.equal(t.mode, 'DISCONNECTED');
    assert.equal(t.preferredMode, 'BLE');
    assert.ok(t.bleRetryTimer !== null);
    await sleep(45);
    assert.equal(bleMock.getConnectCalls(), 2);
    assert.equal(t.mode, 'BLE');
    assert.deepEqual(connects[connects.length - 1], { m: 'BLE', rec: true });

    const callsBeforeManualOff = bleMock.getConnectCalls();
    const offRes = await t.connectBleMidi();
    assert.equal(offRes, false);
    assert.equal(t.preferredMode, null);
    assert.equal(t.mode, 'DISCONNECTED');
    assert.equal(t.bleRetryTimer, null);
    await sleep(45);
    assert.equal(bleMock.getConnectCalls(), callsBeforeManualOff);
  } finally {
    if (t) {
      t.stopWs();
      t.disconnectBleMidi(false);
      t.stopWebMidi();
    }
    globalThis.WebSocket = origWs;
    if (origNavDesc) Object.defineProperty(globalThis, 'navigator', origNavDesc);
    else delete globalThis.navigator;
  }
}

// 6b. USB-MIDI Controller protocol & templates
{
  const def = createDefaultState();
  assert.equal(def.midi.ports.length, 4);
  assert.equal(def.midi.ports[0].armed, true);
  assert.equal(MIDI_BANK_NAMES.length, 4);
  assert.ok(MIDI_TEMPLATES.length >= 4);
  for (const tpl of MIDI_TEMPLATES) {
    assert.equal(tpl.cc.length, 12);
    for (const item of tpl.cc) {
      assert.ok(item.cc >= 0 && item.cc <= 127);
      assert.ok(item.lbl.length >= 1 && item.lbl.length <= 4);
    }
  }

  const lp = packMidiLabel(2, 5, 'flt1x');
  assert.equal(lp.length, 12);
  assert.ok(verifyPacketCrc(lp));
  const decL = decodePacket(lp);
  assert.equal(decL.type, PKT_TYPE.MIDI_LABEL);
  assert.deepEqual(decL.data, { port: 2, ccIdx: 5, lbl: 'FLT1' });
  assert.deepEqual(parseMidiLabel(lp), { port: 2, ccIdx: 5, lbl: 'FLT1' });

  const ms = new Uint8Array(96);
  const dv = new DataView(ms.buffer);
  ms[0] = PKT_MAGIC_0; ms[1] = PKT_MAGIC_1; ms[2] = PKT_VERSION; ms[3] = PKT_TYPE.MIDI_SNAPSHOT;
  ms[4] = 1; // port 1
  ms[5] = 1 | 2 | 8 | 16 | 32; // conn + SCL + hold + lyr_all + armed; clk=0 (legacy, no playExt)
  ms[6] = 1 | (2 << 4); // activePort=1, bank=2
  ms[7] = 9; ms[8] = 2; ms[9] = 115;
  dv.setInt8(10, -2);
  ms[11] = 44; ms[12] = 7;
  const enc = new TextEncoder();
  ms.set(enc.encode('PRO-800 '), 13);
  for (let i = 0; i < 12; i++) {
    ms[21 + i] = 10 + i;
    ms[33 + i] = 50 + i;
    ms.set(enc.encode(`L${String(i).padStart(2, '0')}`), 45 + i * 4);
  }
  dv.setUint16(94, crc16(ms, 94), true);
  const decS = decodePacket(ms);
  assert.equal(decS.type, PKT_TYPE.MIDI_SNAPSHOT);
  assert.equal(decS.data.port, 1);
  assert.equal(decS.data.connected, true);
  assert.equal(decS.data.keyMode, 1);
  assert.equal(decS.data.clkEn, false);
  assert.equal(decS.data.holdOn, true);
  assert.equal(decS.data.layerAll, true);
  assert.equal(decS.data.armed, true);
  assert.equal(decS.data.activePort, 1);
  assert.equal(decS.data.bank, 2);
  assert.equal(decS.data.ch, 9);
  assert.equal(decS.data.oct, -2);
  assert.equal(decS.data.pgm, 44);
  assert.equal(decS.data.multiCcIdx, 7);
  assert.equal(decS.data.chordMode, 0);
  assert.equal(decS.data.arpMode, 0);
  assert.equal(decS.data.arpDiv, 3);
  assert.equal(decS.data.arpOct, 0);
  assert.equal(decS.data.arpGate, 60);
  assert.equal(decS.data.name, 'PRO-800');
  assert.equal(decS.data.ccNum[11], 21);
  assert.equal(decS.data.ccVal[11], 61);
  assert.equal(decS.data.ccLbl[11], 'L11');

  // New playExt fields + SNP key mode (bit 6 of byte 5)
  ms[5] = 1 | 64 | 4 | 32; // conn + SNP(b1=1) + clkEn + armed
  ms[6] = 1 | (2 << 2) | (2 << 4); // activePort=1, arpOct=2, bank=2
  ms[7] = 9 | (4 << 4) | 0x80; // ch=9, chordMode=4 (7TH), playExtValid=1
  ms[8] = 2 | (13 << 4); // cable=2, arpMode=13 (PKD, high bit set)
  ms[12] = 7 | (4 << 4); // multiCcIdx=7, arpDiv=4 (1/16T)
  ms[93] = 75; // arpGate=75
  dv.setUint16(94, crc16(ms, 94), true);
  const decExt = decodePacket(ms);
  assert.equal(decExt.data.keyMode, 2);
  assert.equal(decExt.data.chordMode, 4);
  assert.equal(decExt.data.arpMode, 13);
  assert.equal(decExt.data.arpDiv, 4);
  assert.equal(decExt.data.arpOct, 2);
  assert.equal(decExt.data.arpGate, 75);

  const pm = packParamSet(1, PARAM_GROUP.MIDI, 5, P_MIDI.CC_VAL, 99);
  assert.deepEqual(parseParamSet(pm), { scope: 1, group: PARAM_GROUP.MIDI, slot: 5, param: P_MIDI.CC_VAL, val: 99 });
  assert.equal(P_MIDI.CHORD, 18);
  assert.equal(P_MIDI.ARP_MODE, 19);
  assert.equal(P_MIDI.ARP_DIV, 20);
  assert.equal(P_MIDI.ARP_OCT, 21);
  assert.equal(P_MIDI.ARP_GATE, 22);
  const pc = packParamSet(1, PARAM_GROUP.MIDI, 0, P_MIDI.ARP_GATE, 80);
  assert.deepEqual(parseParamSet(pc), { scope: 1, group: PARAM_GROUP.MIDI, slot: 0, param: P_MIDI.ARP_GATE, val: 80 });
}

// 6c. Context-aware transport availability (HTTPS hosted vs device HTTP vs localhost)
{
  const hostedChrome = getTransportAvailability({
    protocol: 'https:',
    isSecureContext: true,
    hasWebMidi: true,
    hasBluetooth: true,
    userAgent: 'Mozilla/5.0 (Windows NT 10.0; Win64; x64) Chrome/130.0.0.0',
  });
  assert.equal(hostedChrome.ws.available, false);
  assert.match(hostedChrome.ws.title, /HTTPS/i);
  assert.deepEqual(hostedChrome.ws.links.map((l) => l.url), [
    'http://sum1.local/',
    'http://192.168.4.1/',
    'http://192.168.8.1/',
  ]);
  assert.equal(hostedChrome.midi.available, true);
  assert.equal(hostedChrome.ble.available, true);

  const deviceHttp = getTransportAvailability({
    protocol: 'http:',
    isSecureContext: false,
    hasWebMidi: false,
    hasBluetooth: false,
    userAgent: 'Mozilla/5.0 (Macintosh; Intel Mac OS X) Chrome/130.0.0.0',
  });
  assert.equal(deviceHttp.ws.available, true);
  assert.equal(deviceHttp.midi.available, false);
  assert.equal(deviceHttp.midi.links[0].url, 'https://sum-1.io/bbs/');
  assert.equal(deviceHttp.ble.available, false);
  assert.equal(deviceHttp.ble.links[0].url, 'https://sum-1.io/bbs/');

  const localhostDev = getTransportAvailability({
    protocol: 'http:',
    isSecureContext: true,
    hasWebMidi: true,
    hasBluetooth: true,
    userAgent: 'Mozilla/5.0 Chrome/130.0.0.0',
  });
  assert.equal(localhostDev.ws.available, true);
  assert.equal(localhostDev.midi.available, true);
  assert.equal(localhostDev.ble.available, true);

  const linuxNoFlag = getTransportAvailability({
    protocol: 'https:',
    isSecureContext: true,
    hasWebMidi: true,
    hasBluetooth: false,
    userAgent: 'Mozilla/5.0 (X11; Linux x86_64) Chrome/130.0.0.0',
  });
  assert.equal(linuxNoFlag.ble.available, false);
  assert.match(linuxNoFlag.ble.reason, /chrome:\/\/flags\/#enable-web-bluetooth/);

  const safari = getTransportAvailability({
    protocol: 'https:',
    isSecureContext: true,
    hasWebMidi: false,
    hasBluetooth: false,
    userAgent: 'Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) Safari/605.1.15',
  });
  assert.equal(safari.midi.available, false);
  assert.equal(safari.midi.links.length, 0);
  assert.equal(safari.ble.available, false);
  assert.equal(safari.ble.links.length, 0);
}

// 7. Packed BBS bundle validation
const bbsHtmlPath = path.join(ROOT, 'build', 'bbs.html');
const bbsGzPath = path.join(ROOT, 'build', 'bbs.html.gz');
const bbsHeaderPath = path.join(ROOT, 'src', 'net', 'bbs_assets.h');

assert.ok(fs.existsSync(bbsHtmlPath), 'build/bbs.html must exist');
assert.ok(fs.existsSync(bbsGzPath), 'build/bbs.html.gz must exist');
assert.ok(fs.existsSync(bbsHeaderPath), 'src/net/bbs_assets.h must exist');

const gzBytes = fs.readFileSync(bbsGzPath);
assert.ok(gzBytes.length <= 80 * 1024, `Gzipped BBS too large: ${gzBytes.length}`);
const rawHtml = zlib.gunzipSync(gzBytes).toString('utf-8');
assert.equal(rawHtml, fs.readFileSync(bbsHtmlPath, 'utf-8'));

// Extract inline <script> and verify JS syntax parses cleanly
const mScript = rawHtml.match(/<script>([\s\S]*?)<\/script>/);
assert.ok(mScript, 'Packed BBS must contain inline <script>');
new vm.Script(mScript[1]);

// Verify embedded SUM-1 User Guide, favicon, per-bus expanded layout, and absence of old global inspector or VizardFM leftovers
const mIcon = rawHtml.match(/<link\s+rel="icon"[^>]*>/);
assert.ok(mIcon, 'BBS favicon <link rel="icon"> missing');
assert.ok(!mIcon[0].includes('>S1<') && !mIcon[0].includes('%3ES1%3C'), 'Favicon must not contain S1 text');
assert.ok(mIcon[0].includes('%23ffb400') && mIcon[0].includes('%237800ff') && mIcon[0].includes('%237a02fc') && mIcon[0].includes('url(%23g)'), 'Favicon must preserve logo colors and gradient');
assert.ok(rawHtml.includes('SUM-1 User Guide'), 'User Guide modal missing');
assert.ok(rawHtml.includes('Anti-Feedback'), 'SUM-1 User Guide content missing');
assert.ok(rawHtml.includes('https://sum-1.io/docs.html'), 'Compact flash guide must link to full docs');
assert.ok(rawHtml.includes('Low-Pass Filter'), 'Expanded FX names missing');
assert.ok(rawHtml.includes('Resonance [RES]'), 'Expanded FX param acronyms missing');
assert.ok(rawHtml.includes('btn-clear-solos'), 'Topbar Clear Solos button missing');
assert.ok(rawHtml.includes('btn-toggle-all'), 'Topbar Expand/Collapse All button missing');
assert.ok(rawHtml.includes('confirm-danger'), 'Inline reset confirmation guard missing');
assert.ok(rawHtml.includes('fx-bypassed'), 'FX bypass dimming missing');
assert.ok(rawHtml.includes('ch-rng-'), 'Channel vocal range select missing');
assert.ok(rawHtml.includes('ch-root-'), 'Channel root key select missing');
assert.ok(rawHtml.includes('collapsed-meter'), 'Collapsed mini-meter missing');
assert.ok(rawHtml.includes('btn-midi-deck') && rawHtml.includes('id="midi-deck"'), 'USB-MIDI Deck UI missing');
assert.ok(rawHtml.includes('btn-view-lcd') && rawHtml.includes('btn-view-both') && rawHtml.includes('id="lcd-pane"'), 'Hardware LCD workspace view missing');
assert.ok(rawHtml.includes('id="hw-pill"') && rawHtml.includes('id="fbank-pill"'), 'Topbar HW/fader pills missing');
assert.ok(rawHtml.includes('grp-link') && rawHtml.includes('grp-clock') && rawHtml.includes('grp-decks') && rawHtml.includes('grp-view') && rawHtml.includes('grp-sys'), 'Color-themed topbar groups missing');
assert.ok(rawHtml.includes('btn-compact-empty'), 'Compact Empty toggle missing');
assert.ok(rawHtml.includes('mst-duck-pill'), 'Master live DUCK badge missing');
assert.ok(rawHtml.includes('mst-mon') && rawHtml.includes('mon-btn'), 'Live audio monitor buttons missing');
assert.ok(rawHtml.includes('src-icon'), 'Hardware-style source icon missing');
assert.ok(rawHtml.includes('id="link-tip"') && rawHtml.includes('button.unavail'), 'Context-aware link tip UI missing');
assert.ok(rawHtml.includes('EXT SYNC'), '3-way MIDI CLK selector missing');
assert.ok(rawHtml.includes('Scene + MIDI snapshot loaded'), 'Version 2 MIDI snapshot import missing');
assert.ok(!rawHtml.includes('id="inspector"'), 'Global inspector panel should be removed');
for (const forbidden of ['mediabunny', 'viz-canvas', 'stage-pop', 'graphics-only', 'shader-open']) {
  assert.ok(!rawHtml.includes(forbidden), `Unexpected VizardFM artifact "${forbidden}" in packed BBS`);
}

// 8. Hosted BBS PWA validation (site/bbs/)
const siteBbsDir = path.join(ROOT, 'site', 'bbs');
for (const fname of ['index.html', 'manifest.webmanifest', 'sw.js', 'icon.svg', 'icon-192.png', 'icon-512.png']) {
  assert.ok(fs.existsSync(path.join(siteBbsDir, fname)), `site/bbs/${fname} must exist`);
}
const hostedHtml = fs.readFileSync(path.join(siteBbsDir, 'index.html'), 'utf-8');
assert.ok(hostedHtml.includes('Direct Mutes and Quick Mix Scenes'), 'Hosted BBS must embed full USER_GUIDE.md');
assert.ok(hostedHtml.includes('manifest.webmanifest'), 'Hosted BBS must link manifest.webmanifest');
assert.ok(hostedHtml.includes("serviceWorker.register('./sw.js')"), 'Hosted BBS must register ./sw.js');
assert.ok(hostedHtml.includes('id="link-tip"'), 'Hosted BBS must include link-tip tooltip');
assert.ok(hostedHtml.includes('btn-view-lcd') && hostedHtml.includes('btn-view-both') && hostedHtml.includes('id="lcd-pane"'), 'Hosted BBS must include LCD workspace view');

// 9. LCD Canvas Mirror smoke test across all 4 screens & both boards
{
  const ops = [];
  const mockCtx = {
    fillStyle: '',
    strokeStyle: '',
    lineWidth: 1,
    font: '',
    textBaseline: '',
    textAlign: '',
    save() {},
    restore() {},
    scale() {},
    fillRect(x, y, w, h) { ops.push(['fill', x, y, w, h]); },
    strokeRect(x, y, w, h) { ops.push(['rect', x, y, w, h]); },
    fillText(t, x, y) { ops.push(['txt', String(t), x, y, this.fillStyle]); },
  };
  const mockCanvas = { width: 480, height: 480, getContext: () => mockCtx };
  const st = createDefaultState();
  st.ch[0].active = true; st.ch[0].name = 'Blue Yeti Mic'; st.ch[0].srcRate = 44100; st.ch[0].srcChannels = 2; st.ch[0].fx[8][0] = 120;
  st.ch[1].active = true; st.ch[1].srcRate = 16000; st.ch[1].srcChannels = 1;
  st.midi.ports[0].connected = true; st.midi.ports[0].name = 'SHRUB';
  const pk = { chL: [120, 80, 0, 0], chR: [110, 80, 0, 0], chHoldL: [150, 90, 0, 0], chHoldR: [140, 90, 0, 0], mstL: 160, mstR: 150, mstHoldL: 190, mstHoldR: 180 };
  for (const boardId of [0, 2]) {
    st.sys.boardId = boardId;
    st.sys.usbVbus = boardId > 0;
    st.sys.wifiMode = 2;
    st.sys.wifiLink = 2;
    st.sys.wifiRssi = -52;
    st.midi.bank = boardId > 0 ? 3 : 0;
    for (const scr of [0, 1, 2, 3]) {
      st.kMode = scr === 0 ? 1 : 0;
      st.selectedScope = scr === 0 ? 0 : -1;
      st.focusedFx = 13;
      st.tuner = { ch: 0, voiced: true, midi: 67, cents: 3 };
      ops.length = 0;
      renderLcdCanvas(mockCanvas, st, pk, { mode: scr, connected: true }, 1200);
      assert.ok(ops.length > 20, `Expected draw ops on board=${boardId} screen=${scr}`);
      if (scr === 1) {
        assert.ok(ops.some((o) => o[0] === 'txt' && o[1] === 'Blue Yeti Mic'), 'TECH screen should prefer USB audio device name');
      }
    }
    // Verify MIX LEVELS (kMode=0), EQ mode (kMode=4), and 2-page EDIT (kMode=2, editPage=0/1) on both Master & CH1
    st.vocCh = -1;
    st.kMode = 0;
    st.selectedScope = -1;
    ops.length = 0;
    renderLcdCanvas(mockCanvas, st, pk, { mode: 0, connected: true }, 1200);
    assert.ok(ops.some((o) => o[0] === 'txt' && o[1] === 'MST'));
    // Verify warm-thermal FX intensity gradient and uniform muted amber when bypassed
    st.ch[0].fx[0][0] = 10;
    st.ch[0].fx[1][0] = 102;
    st.ch[0].fx[2][0] = 255;
    st.ch[0].fxBypass = false;
    ops.length = 0;
    renderLcdCanvas(mockCanvas, st, pk, { mode: 0, connected: true }, 1200);
    const fxLo = ops.find((o) => o[0] === 'txt' && o[1] === 'LP' && o[3] === 62);
    const fxMd = ops.find((o) => o[0] === 'txt' && o[1] === 'HP' && o[3] === 62);
    const fxHi = ops.find((o) => o[0] === 'txt' && o[1] === 'CR' && o[3] === 62);
    assert.ok(fxLo && fxMd && fxHi);
    assert.ok(fxLo[4].startsWith('rgb(255,') && fxMd[4].startsWith('rgb(255,') && fxHi[4].startsWith('rgb(255,'));
    assert.notEqual(fxLo[4], fxMd[4]);
    assert.notEqual(fxMd[4], fxHi[4]);
    assert.equal(fxMd[4], 'rgb(255,208,64)');
    assert.equal(fxHi[4], 'rgb(255,76,76)');
    st.ch[0].fxBypass = true;
    ops.length = 0;
    renderLcdCanvas(mockCanvas, st, pk, { mode: 0, connected: true }, 1200);
    for (const tag of ['LP', 'HP', 'CR']) {
      const hit = ops.find((o) => o[0] === 'txt' && o[1] === tag && o[3] === 62);
      assert.ok(hit && hit[4] === '#9c7e44', `Expected bypassed ${tag} tag to be #9c7e44`);
    }
    st.ch[0].fxBypass = false;
    st.ch[0].fx[0][0] = 0;
    st.ch[0].fx[1][0] = 0;
    st.ch[0].fx[2][0] = 0;
    for (const sc of [-1, 0]) {
      st.selectedScope = sc;
      st.kMode = 4;
      st.master.eq.low = 4;
      st.master.eq.mid = -3;
      ops.length = 0;
      renderLcdCanvas(mockCanvas, st, pk, { mode: 0, connected: true }, 1200);
      assert.ok(ops.some((o) => o[0] === 'txt' && o[1] === (sc < 0 ? 'MST EQ' : 'CH1 EQ')));
      assert.ok(ops.some((o) => o[0] === 'txt' && o[1] === (sc < 0 ? '+4dB' : '0dB')));
      if (sc < 0) {
        assert.ok(ops.some((o) => o[0] === 'txt' && o[1] === '+4dB' && o[4] === '#38ffc4'));
        assert.ok(ops.some((o) => o[0] === 'txt' && o[1] === '-3dB' && o[4] === '#60e8ff'));
      }
      assert.ok(ops.some((o) => o[0] === 'fill' && o[1] === 140 && o[2] === 151 && o[3] === 94 && o[4] === 15));
      const maxEp = sc < 0 ? 3 : 2;
      for (let ep = 0; ep < maxEp; ep++) {
        st.kMode = 2;
        st.sys.editPage = ep;
        ops.length = 0;
        renderLcdCanvas(mockCanvas, st, pk, { mode: 0, connected: true }, 1200);
        assert.ok(ops.some((o) => o[0] === 'txt' && o[1] === `${sc < 0 ? 'MST' : 'CH1'} EDIT ${ep + 1}/${maxEp}`));
        if (sc < 0 && ep === 2) {
          for (const lbl of ['DST', 'SRC', 'TAP', 'LVL']) {
            assert.ok(ops.some((o) => o[0] === 'txt' && o[1] === lbl), `Missing MST EDIT 3/3 card ${lbl}`);
          }
        }
      }
    }
  }
}
const hostedScripts = [...hostedHtml.matchAll(/<script>([\s\S]*?)<\/script>/g)];
assert.ok(hostedScripts.length >= 2, 'Hosted BBS must contain main bundle and SW registration scripts');
for (const m of hostedScripts) new vm.Script(m[1]);

const manifestJson = JSON.parse(fs.readFileSync(path.join(siteBbsDir, 'manifest.webmanifest'), 'utf-8'));
assert.ok(Array.isArray(manifestJson.icons) && manifestJson.icons.some((i) => i.sizes === '192x192') && manifestJson.icons.some((i) => i.sizes === '512x512'), 'PWA manifest must declare 192x192 and 512x512 icons');

const swSrc = fs.readFileSync(path.join(siteBbsDir, 'sw.js'), 'utf-8');
new vm.Script(swSrc);
assert.ok(swSrc.includes('./index.html'), 'Service worker must precache ./index.html');

// Wireless recorder demuxer, WAV header & STORE ZIP tests
{
  const hdr = new Uint8Array(REC_HEADER_BYTES);
  const hdv = new DataView(hdr.buffer);
  hdr.set([0x53, 0x31, 0x52, 0x31], 0); // "S1R1"
  hdv.setUint32(4, 44100, true);
  hdr[8] = 0b00111; // MST + CH1 + CH2
  hdr[9] = 3;
  hdr[10] = 0; // post
  hdv.setUint32(12, 12, true);
  const parsed = parseRecHeader(hdr);
  assert.ok(parsed);
  assert.equal(parsed.sampleRate, 44100);
  assert.deepEqual(parsed.trackNames, ['mst', 'ch1', 'ch2']);
  assert.deepEqual(parsed.trackBits, [0, 1, 2]);

  // Build 10 interleaved frames with distinct per-track byte patterns, push in unaligned splits
  const raw = new Uint8Array(10 * 12);
  for (let f = 0; f < 10; f++) {
    for (let t = 0; t < 3; t++) {
      const o = f * 12 + t * 4;
      raw[o] = f; raw[o + 1] = t + 1; raw[o + 2] = f + 10; raw[o + 3] = t + 20;
    }
  }
  const dmx = new RecDemuxer(parsed);
  dmx.push(raw.subarray(0, 7));
  dmx.push(raw.subarray(7, 31));
  dmx.push(raw.subarray(31));
  assert.equal(dmx.totalFrames, 10);
  assert.equal(dmx.trackPcmBytes(), 40);
  const concat = (arr) => {
    const out = new Uint8Array(arr.reduce((s, a) => s + a.length, 0));
    let p = 0;
    for (const a of arr) { out.set(a, p); p += a.length; }
    return out;
  };
  for (let t = 0; t < 3; t++) {
    const tr = concat(dmx.chunks[t]);
    assert.equal(tr.length, 40);
    for (let f = 0; f < 10; f++) {
      assert.deepEqual([...tr.subarray(f * 4, f * 4 + 4)], [f, t + 1, f + 10, t + 20]);
    }
  }
  const wav = concat(buildWavBlobParts(dmx.chunks[0], 40, 44100));
  assert.equal(wav.length, 84);
  assert.equal(new TextDecoder().decode(wav.subarray(0, 4)), 'RIFF');
  assert.equal(new TextDecoder().decode(wav.subarray(8, 12)), 'WAVE');
  assert.equal(new DataView(wav.buffer).getUint32(40, true), 40);

  const zBytes = concat(buildStoreZipParts([
    { name: 'a.wav', parts: [wav], size: wav.length },
    { name: 'b.wav', parts: [wav], size: wav.length },
  ]));
  const zdv = new DataView(zBytes.buffer);
  assert.equal(zdv.getUint32(0, true), 0x04034b50); // local header
  assert.equal(zdv.getUint32(14, true), crc32Update(0, wav));
  assert.equal(zdv.getUint32(zBytes.length - 22, true), 0x06054b50); // EOCD
  assert.equal(zdv.getUint16(zBytes.length - 12, true), 2);
  assert.match(formatRecStamp(new Date(2026, 11, 21, 9, 5, 3)), /^20261221-090503$/);

  // Mixed stereo + mono S1R1 stream (MST ST + CH1 ST + CH2 MO = 10 B/frame)
  const mHdr = new Uint8Array(REC_HEADER_BYTES);
  const mhdv = new DataView(mHdr.buffer);
  mHdr.set([0x53, 0x31, 0x52, 0x31], 0);
  mhdv.setUint32(4, 44100, true);
  mHdr[8] = 0b00111; // MST + CH1 + CH2
  mHdr[9] = 3;
  mHdr[10] = 0;
  mHdr[11] = 0b00100; // CH2 mono
  mhdv.setUint32(12, 10, true);
  const mParsed = parseRecHeader(mHdr);
  assert.ok(mParsed);
  assert.equal(mParsed.monoMask, 0b00100);
  assert.equal(mParsed.frameBytes, 10);
  assert.deepEqual(mParsed.trackChannels, [2, 2, 1]);

  const mRaw = new Uint8Array(10 * 10);
  for (let f = 0; f < 10; f++) {
    const base = f * 10;
    mRaw[base + 0] = f; mRaw[base + 1] = 1; mRaw[base + 2] = f + 10; mRaw[base + 3] = 2;
    mRaw[base + 4] = f; mRaw[base + 5] = 3; mRaw[base + 6] = f + 20; mRaw[base + 7] = 4;
    mRaw[base + 8] = f + 30; mRaw[base + 9] = 5;
  }
  const mDmx = new RecDemuxer(mParsed);
  mDmx.push(mRaw.subarray(0, 13));
  mDmx.push(mRaw.subarray(13, 47));
  mDmx.push(mRaw.subarray(47));
  assert.equal(mDmx.totalFrames, 10);
  assert.equal(mDmx.trackPcmBytes(0), 40);
  assert.equal(mDmx.trackPcmBytes(2), 20);
  const ch2Pcm = concat(mDmx.chunks[2]);
  assert.equal(ch2Pcm.length, 20);
  for (let f = 0; f < 10; f++) {
    assert.deepEqual([...ch2Pcm.subarray(f * 2, f * 2 + 2)], [f + 30, 5]);
  }
  const mWav = concat(buildWavBlobParts(mDmx.chunks[2], 20, 44100, 1));
  const mwdv = new DataView(mWav.buffer);
  assert.equal(mWav.length, 64);
  assert.equal(mwdv.getUint16(22, true), 1); // mono
  assert.equal(mwdv.getUint32(28, true), 88200); // byteRate = 44100 * 2
  assert.equal(mwdv.getUint16(32, true), 2); // blockAlign

  // LiveAudioMonitor unit test (mock AudioContext)
  const scheduled = [];
  class MockAudioContext {
    constructor(opts) {
      this.sampleRate = opts?.sampleRate || 44100;
      this.currentTime = 1.0;
      this.state = 'suspended';
      this.destination = {};
    }
    async resume() { this.state = 'running'; }
    async suspend() { this.state = 'suspended'; }
    createBuffer(channels, length, sampleRate) {
      const data = Array.from({ length: channels }, () => new Float32Array(length));
      return { channels, length, sampleRate, duration: length / sampleRate, getChannelData: (c) => data[c], _data: data };
    }
    createBufferSource() {
      const src = {
        buffer: null, onended: null, stopped: false, startedAt: null,
        connect() {}, disconnect() {},
        start(t) { this.startedAt = t; scheduled.push(this); },
        stop() { this.stopped = true; },
      };
      return src;
    }
  }
  const mon = new LiveAudioMonitor({ minChunkFrames: 4, targetLatencySec: 0.08, maxLatencySec: 0.24, AudioContextCtor: MockAudioContext });
  assert.equal(mon.start(44100, 2), true);
  // Push 4 stereo frames (16 bytes) split across odd boundary (7 + 9)
  const stPcm = new Uint8Array(16);
  const stDv = new DataView(stPcm.buffer);
  for (let i = 0; i < 4; i++) {
    stDv.setInt16(i * 4, 16384, true);
    stDv.setInt16(i * 4 + 2, -16384, true);
  }
  assert.equal(mon.pushPcm(stPcm.subarray(0, 7)), 0);
  assert.equal(mon.pushPcm(stPcm.subarray(7)), 4);
  assert.equal(scheduled.length, 1);
  assert.ok(Math.abs(scheduled[0].buffer._data[0][0] - 0.5) < 1e-4);
  assert.ok(Math.abs(scheduled[0].buffer._data[1][0] + 0.5) < 1e-4);
  assert.ok(Math.abs(scheduled[0].startedAt - 1.08) < 1e-6);
  // Drift resync if nextTime falls too far ahead
  mon.nextTime = 2.0;
  assert.equal(mon.pushPcm(stPcm), 4);
  assert.ok(Math.abs(scheduled[1].startedAt - 1.08) < 1e-6);
  mon.stop();
  assert.equal(scheduled[0].stopped, true);
  assert.equal(mon.active, false);
  // Mono decoding
  assert.equal(mon.start(44100, 1), true);
  const moPcm = new Uint8Array(8);
  const moDv = new DataView(moPcm.buffer);
  for (let i = 0; i < 4; i++) moDv.setInt16(i * 2, 16384, true);
  assert.equal(mon.pushPcm(moPcm), 4);
  assert.equal(scheduled[2].buffer.channels, 1);
  assert.ok(Math.abs(scheduled[2].buffer._data[0][0] - 0.5) < 1e-4);
  mon.stop();
}

// measurePcmPeak tests (mono, stereo, silence, full-scale clamp, unaligned subarray)
{
  assert.deepEqual(measurePcmPeak(new Uint8Array(0), 2), { l: 0, r: 0 });
  assert.deepEqual(measurePcmPeak(new Uint8Array(1), 1), { l: 0, r: 0 });
  assert.deepEqual(measurePcmPeak(new Uint8Array(8), 2), { l: 0, r: 0 });

  const mo = new Uint8Array(10); // 2-byte prefix + 4 mono samples
  const mdv = new DataView(mo.buffer);
  mdv.setInt16(2, 16384, true);   // 16384 >> 7 = 128
  mdv.setInt16(4, -32768, true);  // 32768 >> 7 = 256 -> clamped to 255
  assert.deepEqual(measurePcmPeak(mo.subarray(2, 4), 1), { l: 128, r: 128 });
  assert.deepEqual(measurePcmPeak(mo.subarray(2), 1), { l: 255, r: 255 });

  const st = new Uint8Array(11); // 3-byte unaligned prefix + 2 stereo frames
  const sdv = new DataView(st.buffer);
  sdv.setInt16(3, 8192, true);    // 64
  sdv.setInt16(5, -16384, true);  // 128
  sdv.setInt16(7, 32767, true);   // 255
  sdv.setInt16(9, -4096, true);   // 32
  assert.deepEqual(measurePcmPeak(st.subarray(3, 7), 2), { l: 64, r: 128 });
  assert.deepEqual(measurePcmPeak(st.subarray(3), 2), { l: 255, r: 128 });
}

// levelToGainQ15 & measureMixPeak tests (quadratic taper, phase cancellation, mute, mono)
{
  assert.equal(levelToGainQ15(0), 0);
  assert.equal(levelToGainQ15(200), 31992); // ~1.0 unity
  const mkSt = (l, r) => {
    const b = new Uint8Array(8);
    const dv = new DataView(b.buffer);
    dv.setInt16(0, l, true); dv.setInt16(2, r, true);
    dv.setInt16(4, l, true); dv.setInt16(6, r, true);
    return b;
  };
  const a = mkSt(16384, 16384);
  const b = mkSt(-16384, 16384);
  // Quadratic Master taper at vol=84, trim=200 (~0.176x linear)
  const pkSingle = measureMixPeak([a], [2], { vol: 84, trim: 200, pan: 0, lim: 0, mono: false, mute: false, dacEnabled: true });
  assert.ok(pkSingle.l >= 20 && pkSingle.l <= 25 && pkSingle.l === pkSingle.r, `unexpected taper peak ${JSON.stringify(pkSingle)}`);
  // Phase cancellation on L, coherent sum on R (200x200 unity taper = 0.953x -> 244)
  const pkSum = measureMixPeak([a, b], [2, 2], { vol: 200, trim: 200, pan: 0, lim: 0, mono: false, mute: false, dacEnabled: true });
  assert.equal(pkSum.l, 0);
  assert.equal(pkSum.r, 244);
  // Mono fold blends L=0, R=32768 -> 16384 (~128 scaled by ~0.976^2)
  const pkMono = measureMixPeak([a, b], [2, 2], { vol: 200, trim: 200, pan: 0, lim: 0, mono: true, mute: false, dacEnabled: true });
  assert.equal(pkMono.l, pkMono.r);
  assert.ok(pkMono.l >= 118 && pkMono.l <= 128, `unexpected mono peak ${JSON.stringify(pkMono)}`);
  // Mute / DAC off zeroes output
  assert.deepEqual(measureMixPeak([a], [2], { vol: 200, trim: 200, pan: 0, lim: 0, mono: false, mute: true, dacEnabled: true }), { l: 0, r: 0 });
  assert.deepEqual(measureMixPeak([a], [2], { vol: 200, trim: 200, pan: 0, lim: 0, mono: false, mute: false, dacEnabled: false }), { l: 0, r: 0 });
}

// Phase 3: 96 B extended Master snapshot & legacy 80 B fallback
{
  const m96 = new Uint8Array(96);
  const dv96 = new DataView(m96.buffer);
  m96[0] = PKT_MAGIC_0; m96[1] = PKT_MAGIC_1; m96[2] = PKT_VERSION; m96[3] = PKT_TYPE.BUS_SNAPSHOT;
  m96[4] = 0xff; m96[5] = 0x02; m96[6] = 200; m96[7] = 190;
  dv96.setUint16(12, 128, true);
  m96[78] = 0x03 | (2 << 2) | (1 << 4) | (3 << 6); // both valid, active=SC2(1), glide=1, padLed=3
  m96[79] = 0x07 | (2 << 3); // central, hasLast, selLast, phase=2
  const nm = new TextEncoder().encode('SMC-PAD');
  m96.set(nm, 80);
  dv96.setUint16(94, crc16(m96, 94), true);
  const p96 = parseBusSnapshot(m96);
  assert.ok(p96);
  assert.deepEqual(p96.scenes, [{ valid: true }, { valid: true }]);
  assert.equal(p96.activeScene, 1);
  assert.equal(p96.sceneGlide, 1);
  assert.equal(p96.padLedLevel, 3);
  assert.equal(p96.bleIsCentral, true);
  assert.equal(p96.bleHasLast, true);
  assert.equal(p96.bleSelLast, true);
  assert.equal(p96.bleCenPhase, 2);
  assert.equal(p96.blePeerName, 'SMC-PAD');

  const m80 = new Uint8Array(80);
  const dv80 = new DataView(m80.buffer);
  m80[0] = PKT_MAGIC_0; m80[1] = PKT_MAGIC_1; m80[2] = PKT_VERSION; m80[3] = PKT_TYPE.BUS_SNAPSHOT;
  m80[4] = 0xff; m80[5] = 0x02; m80[6] = 180;
  dv80.setUint16(78, crc16(m80, 78), true);
  const p80 = parseBusSnapshot(m80);
  assert.ok(p80);
  assert.equal(p80.vol, 180);
  assert.equal(p80.activeScene, -1);
  assert.equal(p80.blePeerName, '');
}

// Phase 6: hitTestLcd, sanitizeTakePrefix, RecDemuxer peak history, LiveAudioMonitor.getSpectrum
{
  const st = createDefaultState();
  assert.deepEqual(hitTestLcd(50, 30, st, 0), { kind: 'bus', scope: -1 });
  assert.deepEqual(hitTestLcd(20, 40, st, 0), { kind: 'fx', scope: -1, fx: 0 });
  assert.deepEqual(hitTestLcd(50, 60, st, 0), { kind: 'bus', scope: 0 });
  assert.deepEqual(hitTestLcd(25, 65, st, 0), { kind: 'fx', scope: 0, fx: 1 });
  assert.deepEqual(hitTestLcd(20, 185, st, 0), { kind: 'kcard', card: 0, scope: -1 });
  assert.deepEqual(hitTestLcd(150, 220, st, 0), { kind: 'kcard', card: 3, scope: -1 });
  assert.deepEqual(hitTestLcd(10, 30, st, 3), { kind: 'midi-port', port: 0 });
  assert.deepEqual(hitTestLcd(150, 70, st, 3), { kind: 'midi-cc', card: 1 });

  assert.equal(sanitizeTakePrefix('  Set 1 / Dub!!  '), 'Set-1-Dub');
  assert.equal(sanitizeTakePrefix('///'), 'sum1-stems');

  const hdr = { sampleRate: 44100, mask: 1, monoMask: 0, numTracks: 1, tap: 'post', frameBytes: 4, trackNames: ['mst'], trackChannels: [2], trackBits: [0] };
  const dm = new RecDemuxer(hdr);
  const pcm = new Uint8Array(8);
  new DataView(pcm.buffer).setInt16(0, 16384, true); // 128
  dm.push(pcm);
  assert.equal(dm.trackMaxPeak[0], 128);
  assert.deepEqual(dm.trackPeaks[0], [128]);

  const mon = new LiveAudioMonitor({ AudioContextCtor: null });
  assert.equal(mon.getSpectrum(), null);
}

// USB Audio Send (SEND_SNAPSHOT + PARAM_GROUP.SEND + BBS DOM)
{
  const sp = packParamSet(SCOPE.MASTER, PARAM_GROUP.SEND, 0, P_SEND.DST, 2);
  assert.equal(sp.length, 12);
  assert.deepEqual(parseParamSet(sp), { scope: -1, group: 9, slot: 0, param: 0, val: 2 });

  const ss = new Uint8Array(80);
  const dv = new DataView(ss.buffer);
  ss[0] = PKT_MAGIC_0; ss[1] = PKT_MAGIC_1; ss[2] = PKT_VERSION; ss[3] = PKT_TYPE.SEND_SNAPSHOT;
  ss[4] = 2; ss[5] = 4; ss[6] = 1; ss[7] = 180;
  ss[8] = 0x01 | 0x04 | (2 << 4); // active, mixMinus, dstCh=1
  ss[9] = 4;
  dv.setUint16(10, 1000, true);
  dv.setUint16(12, 2, true);
  dv.setUint16(14, 1, true);
  dv.setUint16(16, 0, true);
  dv.setUint32(18, 22050, true);
  ss[22] = 1 | (2 << 4);
  dv.setUint16(24, 46, true);
  const p2 = 30 + 12;
  ss[p2] = 0x01 | 0x02 | (1 << 4);
  dv.setUint16(p2 + 1, 2205, true);
  ss[p2 + 3] = 46;
  ss.set(new TextEncoder().encode('HUM-1'), p2 + 4);
  dv.setUint16(78, crc16(ss, 78), true);

  const dec = decodePacket(ss);
  assert.equal(dec.type, PKT_TYPE.SEND_SNAPSHOT);
  const ps = parseSendSnapshot(ss);
  assert.equal(ps.dst, 2);
  assert.equal(ps.src, 4);
  assert.equal(ps.tap, 1);
  assert.equal(ps.level, 180);
  assert.equal(ps.active, true);
  assert.equal(ps.mixMinus, true);
  assert.equal(ps.loopBlocked, false);
  assert.equal(ps.dstCh, 1);
  assert.equal(ps.hostEp, 4);
  assert.equal(ps.txPktsS, 1000);
  assert.equal(ps.txErrsS, 2);
  assert.equal(ps.underruns, 1);
  assert.equal(ps.rate, 22050);
  assert.equal(ps.channels, 1);
  assert.equal(ps.ports[1].connected, true);
  assert.equal(ps.ports[1].rate, 22050);
  assert.equal(ps.ports[1].name, 'HUM-1');

  assert.ok(hostedHtml.includes('id="mst-send-row"'), 'Missing #mst-send-row in BBS HTML');
  assert.ok(hostedHtml.includes('id="mst-send-pill"'), 'Missing #mst-send-pill in BBS HTML');
}

console.log(`PASS: SUM-1 BBS & protocol tests (gzip=${(gzBytes.length / 1024).toFixed(1)} kB)`);
