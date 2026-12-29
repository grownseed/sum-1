import {
  FADER_BANKS, FX_META, IN_MODES, LOW_CUTS,
  MIDI_ARP_LABELS, MIDI_ARP_MODES, MIDI_BANK_NAMES, MIDI_CHORDS, MIDI_KEY_MODES,
  VOC_CARRIERS, VOC_CHORDS, VOC_ROOTS, VOC_SCALES,
  formatDuckRel, formatDuckSrc, formatEqFrq, formatFxParam, formatPan,
} from './protocol.js';

const LCD_NT = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
const LCD_RG = ['BAS', 'ALT', 'SOP'];

export function renderLcdCanvas(canvas, st, pk, opts = {}, nowMs = Date.now()) {
  const ctx = canvas && canvas.getContext('2d');
  if (!ctx) return;

  const bg = '#000000', cOn = '#0a0e12', cOff = '#040608', cMute = '#240a0c', bOn = '#489498', bOff = '#303a42',
    fg = '#ffffff', dim = '#b0c6d2', gry = '#768692', acc = '#38ffc4', amb = '#ffd040',
    cyn = '#60e8ff', red = '#ff5454', mag = '#e894ff', vio = '#d298ff', grn = '#50ff98',
    mBg = '#161c22', drk = '#000000', crd = '#080c10', brd = '#48828c';

  const F = (x, y, w, h, c) => { ctx.fillStyle = c; ctx.fillRect(x, y, w, h); };
  const R = (x, y, w, h, c) => { ctx.strokeStyle = c; ctx.lineWidth = 1; ctx.strokeRect(x + .5, y + .5, w - 1, h - 1); };
  const B = (x, y, w, h, c, bd) => { F(x, y, w, h, c); R(x, y, w, h, bd); };
  const T = (x, y, s, c = fg, sz = 7.5, al = 'left') => {
    ctx.fillStyle = c; ctx.font = `700 ${sz}px monospace`;
    ctx.textBaseline = 'top'; ctx.textAlign = al; ctx.fillText(s, x, y); ctx.textAlign = 'left';
  };
  const P = (x, y, w, h, b, f, t) => { F(x, y, w, h, b); T(x + w / 2, y + 1, t, f, 7, 'center'); };
  const pct = (v, d = 255) => Math.round(((v || 0) * 100) / d);
  const pad = (v, n = 3, ch = ' ') => String(v).padStart(n, ch);
  const cl = (v, lo, hi) => Math.max(lo, Math.min(hi, v | 0));
  const sgn = (v) => `${v >= 0 ? '+' : ''}${v}`;
  const M = (x, y, w, h, v, hv) => {
    F(x, y, w, h, mBg);
    const fw = Math.round((cl(v, 0, 255) * w) / 255), g = Math.min(fw, Math.round(w * .65)), yw = Math.min(fw, Math.round(w * .88));
    if (fw > 0) { F(x, y, g, h, acc); if (fw > g) F(x + g, y, yw - g, h, amb); if (fw > yw) F(x + yw, y, fw - yw, h, red); }
    if ((hv || 0) > 6) F(x + Math.min(w - 2, Math.round((cl(hv, 0, 255) * w) / 255)), y, 2, h, hv >= 230 ? red : fg);
  };
  const nn = (n) => `${LCD_NT[((n % 12) + 12) % 12]}${Math.floor(n / 12) - 1}`;
  const fxCol = (v) => {
    let g, b;
    if (v <= 102) { g = 242 - ((34 * v) / 102 | 0); b = 152 - ((88 * v) / 102 | 0); }
    else if (v <= 191) { const t = v - 102; g = 208 - ((72 * t) / 89 | 0); b = 64 - ((24 * t) / 89 | 0); }
    else { const t = v - 191; g = 136 - ((60 * t) / 64 | 0); b = 40 + ((36 * t) / 64 | 0); }
    return `rgb(255,${g},${b})`;
  };
  const fxR = (y, fx, act, isSc, fFx, hF, isM, byp) => {
    for (let i = 0; i < (isM ? 13 : 16); i++) {
      const x = (isM ? 12 : 10) + i * (isM ? 16 : 14), amt = (fx[i] && fx[i][0]) || 0, on = amt > 0;
      const onC = byp ? '#9c7e44' : fxCol(amt), foc = !hF && isSc && i === fFx;
      if (foc) F(x, y + 8, 11, 1, on ? onC : fg);
      T(x, y, FX_META[i].tag, !act ? '#303a42' : on ? onC : foc ? fg : '#6c7e8a', 6.5);
    }
  };
  const chI = (x, y, nch, rate, d) => {
    const col = d ? dim : rate >= 48000 ? cyn : rate >= 40000 ? grn : amb;
    const rg = (ox) => [0x3c, 0x66, 0xc3, 0x81, 0x81, 0x81, 0xc3, 0x66, 0x3c].forEach((b, r) => {
      for (let c = 0; c < 8; c++) if (b & (0x80 >> c)) F(ox + c, y + r, 1, 1, col);
    });
    if (nch <= 1) rg(x + 2); else { rg(x); rg(x + 5); }
  };
  const kC = (p, lbl, val, bv, lo, hi, lc, vc, bc, bd = bOff, bn = 0, bf = drk, bgC = '#0e141a') => {
    const cx = 5 + (p & 1) * 116, cy = 171 + (p >> 1) * 34;
    B(cx, cy, 114, 31, bgC, bd);
    T(cx + 4, cy + 3, `K${kB + p}`, dim, 6.5);
    if (bn) P(cx + 4, cy + 12, 12, 9, lc, bf, String(bn)); else T(cx + 4, cy + 12, lbl, lc, 6.5);
    T(cx + 110, cy + 4, String(val), vc, 13, 'right');
    F(cx + 4, cy + 23, 106, 5, mBg);
    if (hi > lo) {
      const v = cl(bv, lo, hi), sp = hi - lo;
      if (lo < 0 && hi > 0) {
        const zx = cx + 4 + Math.round((-lo * 106) / sp), vx = cx + 4 + Math.round(((v - lo) * 106) / sp);
        if (vx !== zx) F(Math.min(vx, zx), cy + 23, Math.abs(vx - zx), 5, bc);
        F(zx, cy + 22, 1, 7, dim);
      } else F(cx + 4, cy + 23, Math.round(((v - lo) * 106) / sp), 5, bc);
    }
  };

  const sys = st.sys, m = st.master, dg = st.diag, sc = st.selectedScope, km = st.kMode || 0;
  const isSmk = (sys.boardId || 0) > 0, kB = isSmk ? 5 : 1;
  const scr = (opts.mode === 'auto' || opts.mode === undefined) ? (sys.uiScreen || 0) : (opts.mode | 0);
  const conn = Boolean(opts.connected), actN = st.ch.filter((c) => c.active).length, mN = st.midi.ports.filter((p) => p.connected).length;

  const top = () => {
    F(0, 0, 240, 21, crd); F(0, 20, 240, 1, brd);
    T(6, 7, 'SUM', fg); T(22, 7, '-1', amb);
    if (st.saveDirty) F(34, 5, 3, 3, amb);
    if (scr === 3) P(38, 4, 24, 13, cyn, drk, 'MID');
    else if (sc >= 0) P(38, 4, 24, 13, amb, drk, `CH${sc + 1}`);
    else P(38, 4, 24, 13, acc, drk, 'MST');
    T(66, 7, `${pad(m.bpm)}B`, m.bpmRunning ? grn : dim);
    if (m.bpmRunning && (m.beatPhase >> 6) === 0) F(92, 8, 4, 4, amb);
    T(112, 7, sys.usbInHost ? 'USB' : 'PC', sys.usbInHost ? (actN ? acc : amb) : cyn, 6.5);
    T(133, 7, 'WF', !sys.wifiMode ? gry : sys.wifiMode === 1 ? amb : sys.wifiLink === 2 ? acc : sys.wifiLink === 1 ? amb : red, 6.5);
    T(151, 7, 'BT', !sys.bleEnabled ? gry : sys.bleConnected ? cyn : dim, 6.5);
    const bp = cl(sys.batteryPct, 0, 100), bc = sys.usbVbus ? '#87e1fa' : (conn ? fg : gry);
    R(170, 5, 18, 11, bc); F(188, 8, 2, 5, bc);
    if (bp > 0) F(172, 7, Math.max(2, Math.round((bp * 14) / 100)), 7, bp >= 50 ? acc : bp >= 20 ? amb : red);
    if (sys.usbVbus) [0x06, 0x0c, 0x1e, 0x0c, 0x18, 0x10].forEach((b, r) => {
      for (let c = 0; c < 5; c++) if (b & (0x10 >> c)) { F(177 + c, 7 + r, 1, 1, crd); F(176 + c, 7 + r, 1, 1, fg); }
    });
    F(196, 4, 2, 13, brd); P(203, 4, 32, 13, actN ? '#12342e' : mBg, actN ? acc : gry, `${actN}/4`);
    if (!conn && ((nowMs / 600) | 0) % 2 === 0) T(195, 7, '!', amb, 7);
  };

  ctx.save();
  ctx.scale(canvas.width / 240, canvas.height / 240);
  F(0, 0, 240, 240, bg);

  if (scr === 1) {
    top();
    T(4, 26, `USB ${sys.usbInHost ? 'HOST' : 'DEV'}  POLL:${sys.pollMode ? 'BULK-EMU' : 'ISO'}  MIDI:${mN}`, acc, 7);
    T(4, 38, `HUB:${dg ? dg.hubPorts : 4}P PRB:${dg ? dg.probed : 0} TXN:${dg ? dg.txnsPerS : 0}/S LOAD:${dg ? dg.busLoadPct : 0}%`, fg, 7);
    st.ch.forEach((c, i) => {
      const y = 50 + i * 35, dc = dg && dg.channels ? dg.channels[i] : null, mp = st.midi.ports[i];
      B(2, y, 236, 33, crd, c.active ? bOn : bOff);
      if (c.active) {
        const del = dc ? dc.deliveryPct : 100, er = dc ? dc.errsPerS : 0;
        const nm = (c.name && c.name.trim()) ? c.name : ((mp && mp.connected && mp.name) ? mp.name : 'USB AUDIO');
        T(6, y + 4, `C${i + 1} P${c.hubPort || i + 1}`, fg, 7);
        T(42, y + 4, nm, cyn, 7);
        T(234, y + 4, `${((c.srcRate || 44100) / 1e3).toFixed(1)}K ${c.srcChannels || 2}x${(c.srcSubframe || 2) * 8}`, fg, 7, 'right');
        T(6, y + 18, `${del}% E:${er} U:${dc ? dc.underruns : 0}`, (del >= 95 && !er) ? acc : amb, 7);
        M(152, y + 17, 80, 4, pk.chL[i], pk.chHoldL[i]); M(152, y + 22, 80, 4, pk.chR[i], pk.chHoldR[i]);
      } else if (mp && mp.connected) T(6, y + 12, `C${i + 1}  MIDI: ${(mp.name || 'DEV').slice(0, 15)}`, cyn, 7);
      else T(6, y + 12, `C${i + 1}  -- EMPTY --`, dim, 7);
    });
    T(4, 193, `ISR:${dg ? dg.isrMaxUs : 0}US AUD:${dg ? dg.alnkMaxUs : 0}US OVR:${dg ? dg.isrOverruns : 0}`, (dg && dg.isrOverruns > 0) ? red : dim, 7);
    T(4, 205, `WIFI:${dg && dg.wifiIp ? dg.wifiIp : '--'}  FW:${dg && dg.version ? dg.version : '--'}`, dim, 7);
    F(2, 220, 236, 18, '#102e2c'); T(120, 225, 'USB TECH MONITOR', acc, 7, 'center');
  } else if (scr === 2) {
    R(2, 2, 236, 236, acc); F(2, 2, 236, 20, '#14443e');
    T(10, 8, 'SUM', fg); T(26, 8, '-1', amb); T(44, 8, `v${dg && dg.version ? dg.version : '0.10'} SETTINGS`, cyn);
    T(230, 8, `BAT ${sys.batteryPct}%`, acc, 7.5, 'right');
    B(4, 25, 232, 46, crd, brd);
    T(8, 29, sys.usbInHost ? `USB:  HOST (${actN}CH ${mN}MIDI)` : 'USB:  DEVICE (PC/MIDI)', actN ? acc : fg, 7);
    T(234, 29, sys.usbInHost ? (actN ? '[ON]' : '[--]') : (sys.usbDevConn ? '[PC]' : '[--]'), actN ? acc : dim, 7, 'right');
    T(8, 42, sys.wifiMode ? `WIFI: ${dg && dg.wifiIp ? dg.wifiIp : '192.168.4.1'} sum1.local` : 'WIFI: OFF', sys.wifiMode ? acc : dim, 7);
    T(8, 55, sys.bleEnabled ? `BLE:  ${sys.bleConnected ? 'CONNECTED' : 'ADV'}` : 'BLE:  OFF', sys.bleConnected ? cyn : sys.bleEnabled ? fg : dim, 7);
    T(234, 55, !sys.bleEnabled ? '[--]' : sys.bleConnected ? '[ON]' : '[ADV]', !sys.bleEnabled ? dim : sys.bleConnected ? cyn : acc, 7, 'right');
    const wfs = ['OFF', 'SOFTAP', sys.wifiLink === 2 ? 'STA (OK)' : sys.wifiLink === 1 ? 'STA (JOIN)' : 'STA'];
    [
      ['USB ROLE', ['AUTO (HOST)', 'HOST ONLY', 'DEVICE (PC)'][sys.usbRole] || 'AUTO', fg],
      ['USB POLL', sys.pollMode ? 'BULK-EMU' : 'ISO', fg], ['USB RESCAN', 'PRESS SEL >', fg],
      ['WIFI', wfs[sys.wifiMode] || 'SOFTAP', sys.wifiMode ? acc : dim],
      ['BLE MIDI', !sys.bleEnabled ? 'OFF' : sys.bleConnected ? 'CONNECTED' : 'ADV', !sys.bleEnabled ? dim : sys.bleConnected ? cyn : acc],
      ['BLE DEV', !sys.bleEnabled ? 'OFF' : 'SCAN / PAIR >', !sys.bleEnabled ? dim : acc],
      ['DAC OUT', m.dacEnabled ? 'ON (3.5MM)' : 'MUTED', m.dacEnabled ? fg : dim],
      ['MIDI CLK', ['OFF', 'MASTER (TX)', 'EXT SYNC'][sys.midiClkMode] || 'OFF', sys.midiClkMode === 2 ? cyn : sys.midiClkMode ? fg : dim],
      ['SCN GLIDE', ['INST', '0.5S', '2.0S'][sys.sceneGlide || 0] || 'INST', sys.sceneGlide ? acc : fg],
      ['BBS QR', 'SHOW >', cyn],
    ].slice(0, 8).forEach((r, i) => { T(19, 75 + i * 13, r[0], dim, 7); T(104, 75 + i * 13, r[1], r[2], 7); });
    T(6, 183, `HUB:${dg ? dg.hubPorts : 4}P CH:${actN} BPM:${m.bpm} ISR:${dg ? dg.isrMaxUs : 0}US`, fg, 7);
    T(6, 195, `RSSI:${sys.wifiRssi}dBm`, dim, 7);
    if (sys.wifiMode === 2 && sys.wifiLink === 2) {
      const rs = sys.wifiRssi || -90, bars = rs >= -55 ? 4 : rs >= -68 ? 3 : rs >= -78 ? 2 : 1;
      const bCol = bars >= 3 ? acc : bars === 2 ? amb : red;
      for (let b = 0; b < 4; b++) F(214 + b * 5, 203 - (3 + b * 2), 3, 3 + b * 2, b < bars ? bCol : bOff);
    }
    F(3, 214, 234, 23, '#102e2c');
    T(120, 222, isSmk ? 'K4/K5:NAV K2/OCT:SET GLB:USB' : 'PRE/K1:NAV SEL/OCT:SET GLO:USB', acc, 7, 'center');
  } else if (scr === 3) {
    top();
    const mc = st.midi, ap = mc.activePort & 3, mp = mc.ports[ap];
    mc.ports.forEach((pt, p) => {
      const tx = 2 + p * 59, isAp = p === ap, isL = !isAp && (mc.layerAll || pt.armed);
      B(tx, 24, 58, 14, isAp ? cyn : isL ? '#2e1a48' : pt.connected ? cOn : cOff, isAp ? cyn : isL ? vio : pt.connected ? bOn : bOff);
      T(tx + 2, 27, pt.connected ? `${p + 1}${isL ? '*' : ':'}${(pt.name || 'MIDI').slice(0, 7)}` : `${p + 1}:---`, isAp ? drk : isL ? fg : pt.connected ? cyn : gry, 7);
    });
    B(2, 40, 236, 13, crd, brd);
    T(6, 43, `CH${pad(mp.ch + 1, 2, '0')} P:${mp.pgm >= 128 ? '---' : pad(mp.pgm, 3, '0')} O:${sgn(mp.oct)} V:${mp.vel}`, fg, 7);
    let bx = 236; const mB = (t, b, f, w) => { if (bx - (w + 2) >= 134) { bx -= w + 2; P(bx + 2, 42, w, 9, b, f, t); } };
    if (!mp.clkEn) mB('NC', red, drk, 15);
    mB(MIDI_KEY_MODES[mp.keyMode] || 'CHR', mp.keyMode ? bOff : mBg, mp.keyMode ? amb : dim, 21);
    if (mp.chordMode > 0) mB(MIDI_CHORDS[mp.chordMode] || 'CHD', '#1c3856', cyn, 21);
    if (mp.arpMode > 0) {
      const anm = (MIDI_ARP_LABELS[mp.arpMode] || 'ARP').toUpperCase();
      const aw = anm.length * 6 + 4;
      if (bx - (aw + 2) >= 134) mB(anm, '#481c56', vio, aw);
      else mB(MIDI_ARP_MODES[mp.arpMode] || 'ARP', '#481c56', vio, 21);
    }
    if (mc.layerAll || mc.ports.some((pt, i) => i !== ap && pt.armed)) mB('LYR', vio, drk, 21);
    if (mp.holdOn) mB('HLD', grn, drk, 21);
    for (let k = 0; k < 4; k++) {
      const cx = 2 + (k & 1) * 119, cy = 55 + (k >> 1) * 53, isM = mc.bank === 3;
      const tp = isM ? mc.ports[k] : mp, idx = isM ? Math.min(11, tp.multiCcIdx || 0) : mc.bank * 4 + k, val = tp.ccVal[idx] || 0;
      const mDisc = isM && !tp.connected, ccOn = !isM && val > 0;
      B(cx, cy, 117, 51, mDisc ? cOff : crd, mDisc ? bOff : (ccOn ? (k ? acc : cyn) : bOff));
      T(cx + 5, cy + 4, `${isM ? `P${k + 1}` : `K${k + kB}`} ${tp.ccLbl[idx] || 'CC'}`, mDisc ? gry : cyn, 7);
      T(cx + 113, cy + 4, `C${pad(tp.ccNum[idx], 3, '0')}`, mDisc ? gry : dim, 7, 'right');
      T(cx + 6, cy + 16, pad(val), mDisc ? gry : fg, 14);
      F(cx + 6, cy + 39, 105, 7, mBg);
      F(cx + 6, cy + 39, Math.round((val * 105) / 127), 7, isM ? (tp.connected ? vio : gry) : k ? acc : cyn);
    }
    B(2, 161, 236, 45, crd, brd);
    for (let w = 0; w < 16; w++) F(8 + w * 14, 165, 13, 22, (w === 4 || w === 11) ? '#4898a4' : '#e0eaee');
    for (const bp of [0, 1, 2, 4, 5, 7, 8, 9, 11, 12, 14]) B(18 + bp * 14, 165, 8, 13, mp.keyMode === 1 ? '#283038' : mp.keyMode === 2 ? '#121c24' : '#080c10', '#485c68');
    T(6, 192, mp.holdOn ? 'HOLD LATCHED' : (mp.connected ? (mp.name || 'USB MIDI') : 'READY'), mp.holdOn ? grn : dim, 7);
    T(114, 192, 'MST', dim, 7);
    M(136, 191, 98, 3, pk.mstL, pk.mstHoldL); M(136, 196, 98, 3, pk.mstR, pk.mstHoldR);
    B(2, 207, 236, 32, cOn, cyn);
    T(6, 211, `${mc.bank + 1}/4 ${MIDI_BANK_NAMES[mc.bank] || 'SYNTH'}`, cyn, 7);
    T(234, 211, isSmk ? 'CHD/ARP:ON PARA:EDIT' : 'ENV/ARP:ON EDT:EDIT', dim, 6.5, 'right');
    const apC = st.ch[ap];
    T(6, 226, `${isSmk ? 'K2' : 'SEL'}:${apC.active ? `CH${ap + 1} ${pct(apC.level, 200)}%` : 'MST TRIM'}  ${isSmk ? 'K3' : 'ALG'}:PGM  PLAY:HLD`, dim, 6.5);
  } else {
    top();
    const eKm = st.vocCh >= 0 ? 3 : km;
    const mstMuted = m.mute || !m.dacEnabled;
    const mBrd = mstMuted ? red : sc < 0 ? acc : bOn;
    B(2, 24, 236, 24, mstMuted ? cMute : cOn, mBrd);
    if (sc < 0) R(3, 25, 234, 22, mBrd);
    P(6, 26, 24, 9, mstMuted ? red : sc < 0 ? acc : '#245458', (mstMuted || sc < 0) ? bg : fg, 'MST');
    const mrtxt = `${formatPan(m.pan || 0)} ${pad(pct(m.vol))}%`, mrx = Math.max(176, 234 - mrtxt.length * 6);
    T(234, 27, mrtxt, sc < 0 ? acc : fg, 7, 'right');
    let mbx = 36; const mbmax = mrx - 36;
    const mB = (t, b, f, w) => { if (mbx + w <= mbmax) { P(mbx, 26, w, 9, b, f, t); mbx += w + 2; } };
    if (mstMuted) mB('MUTED', red, bg, 32);
    if (m.fxBypass) mB('BYP', amb, bg, 20);
    if (m.duck && m.duck.src > 0 && m.duck.src <= 12) {
      const dc = st.ch[(m.duck.src - 1) & 3];
      const thrPk = Math.max(6, Math.round((16000 - (m.duck.thr * 15000) / 256) / 128));
      if (dc.active && !dc.mute && Math.max(dc.peakL || 0, dc.peakR || 0) > thrPk) mB('DK', amb, bg, 15);
    }
    if (m.send && m.send.dst > 0) {
      if (m.send.loopBlocked) mB('LP', red, bg, 15);
      else if (m.send.active) mB('TX', cyn, bg, 15);
    }
    if (m.fadeOut) mB('FADE', cyn, bg, 25);
    if (m.clip) mB('CLIP', red, bg, 25);
    if (m.mono) mB('MNO', cyn, bg, 20);
    if (m.lim > 0) mB('LIM', acc, bg, 20);
    if ((m.eq && (m.eq.low || m.eq.mid || m.eq.hi)) || (eKm === 4 && sc < 0)) mB('EQ', (eKm === 4 && sc < 0) ? amb : acc, bg, 16);
    if (Array.isArray(st.scenes)) {
      st.scenes.forEach((scObj, si) => {
        if (!scObj || !scObj.valid) return;
        const isAct = st.activeScene === si;
        mB(`S${si + 1}`, isAct ? amb : '#302610', isAct ? bg : amb, 15);
      });
    }
    if (isSmk) mB(`F:${FADER_BANKS[sys.faderBank || 0]}`, sys.faderBank ? amb : '#1c4852', sys.faderBank ? bg : fg, 30);
    const mmx = mbx + 2, mmw = (mrx - 4) - mmx;
    if (mmw >= 16) { M(mmx, 26, mmw, 4, pk.mstL, pk.mstHoldL); M(mmx, 31, mmw, 4, pk.mstR, pk.mstHoldR); }
    fxR(37, m.fx, true, sc < 0, st.focusedFx, km !== 1, true, m.fxBypass);

    const anySolo = st.ch.some((c) => c.active && c.solo);
    st.ch.forEach((c, i) => {
      const cy = 49 + i * 25, sel = sc === i, sDim = c.active && anySolo && !c.solo;
      B(2, cy, 236, 24, !c.active ? cOff : c.mute ? cMute : cOn, sel ? amb : (c.active && !sDim) ? bOn : bOff);
      if (sel) R(3, cy + 1, 234, 22, amb);
      P(6, cy + 2, 12, 9, !c.active ? '#242c34' : sel ? amb : c.mute ? red : c.solo ? cyn : sDim ? '#40525c' : acc, !c.active ? '#9cacb8' : (sDim && !sel && !c.mute ? fg : drk), String(i + 1));
      if (!c.active) {
        const mp = st.midi.ports[i];
        if (mp && mp.connected) { T(22, cy + 3, `MIDI: ${(mp.name || 'DEV').slice(0, 10)}`, cyn, 7); T(172, cy + 3, 'SEQ:CTRL', dim, 7); }
        else { T(22, cy + 3, 'UNPLUGGED', gry, 7); F(88, cy + 2, 104, 4, '#12161a'); F(88, cy + 7, 104, 4, '#12161a'); }
        return;
      }
      chI(20, cy + 2, c.srcChannels || 2, c.srcRate || 44100, sDim);
      const rtxt = `${formatPan(c.pan)} ${pad(pct(c.level, 200))}%`, rx = Math.max(176, 234 - rtxt.length * 6);
      T(234, cy + 3, rtxt, sel ? amb : sDim ? dim : fg, 7, 'right');
      let bx = 36; const bmax = rx - 36;
      const cB = (t, b, f, w) => { if (bx + w <= bmax) { P(bx, cy + 2, w, 9, b, f, t); bx += w + 2; } };
      if (c.mute) cB('M', red, bg, 11);
      if (c.solo) cB('S', cyn, bg, 11);
      if (st.vocCh === i) cB('VOC', vio, drk, 22);
      if (c.fxBypass) cB('BYP', amb, bg, 21);
      if ((c.eq && (c.eq.low || c.eq.mid || c.eq.hi)) || (eKm === 4 && sel)) cB('EQ', (eKm === 4 && sel) ? amb : acc, bg, 15);
      if (c.preDb || c.inMode || c.phaseInv || c.lowCut) cB('IN', cyn, bg, 15);
      const cmx = bx + 2, cmw = (rx - 4) - cmx;
      if (cmw >= 16) { M(cmx, cy + 2, cmw, 4, pk.chL[i], pk.chHoldL[i]); M(cmx, cy + 7, cmw, 4, pk.chR[i], pk.chHoldR[i]); }
      fxR(cy + 13, c.fx, true, sel, st.focusedFx, km !== 1, false, c.fxBypass);
    });

    const py = 149, vch = st.vocCh >= 0 ? st.vocCh : 0;
    const dFx = (sc < 0 && st.focusedFx >= 13) ? 0 : (st.focusedFx || 0), ep = sc < 0 ? ((sys.editPage || 0) % 3) : ((sys.editPage || 0) & 1);
    B(2, py, 236, 90, cOn, eKm === 3 ? mag : eKm === 2 ? cyn : eKm === 4 ? amb : eKm === 0 ? acc : bOn);
    F(3, py + 19, 234, 1, bOff);
    const hdr = eKm === 3 ? [`CH${vch + 1} VOC`, mag] : eKm === 4 ? [`${sc < 0 ? 'MST' : `CH${sc + 1}`} EQ`, amb] : eKm === 2 ? [`${sc < 0 ? 'MST' : `CH${sc + 1}`} EDIT ${ep + 1}/${sc < 0 ? 3 : 2}`, cyn] : eKm === 1 ? [`${sc < 0 ? 'MST' : `CH${sc + 1}`} ${FX_META[dFx].name}`, amb] : ['MIX LEVELS', acc];
    T(6, py + 3, hdr[0], hdr[1], 13);
    if (eKm === 3) {
      const vc = st.ch[vch].voc, rt = vc.keyOvr ? vc.root : m.songRoot, scl = vc.keyOvr ? vc.scale : m.songScale;
      const nts = (st.vocNotes || []).filter((n) => n > 0).map(nn).join(' ');
      T(234, py + 6, nts || `${VOC_ROOTS[rt]} ${VOC_SCALES[scl]} ${st.vocHold ? 'HLD' : 'MIX'}:${pct(vc.mix)}%`, st.vocHold ? amb : dim, 7, 'right');
    } else if (eKm === 4) {
      const q = sc < 0 ? m.eq : st.ch[sc].eq;
      B(140, py + 2, 94, 15, '#0c1216', '#2c3e46');
      F(141, py + 9, 92, 1, '#40565e');
      const mpos = Math.round(((q.mid_frq ?? q.frq ?? 128) * 19) / 255) + 4;
      for (let col = 0; col < 92; col++) {
        const u = Math.round((col * 27) / 91);
        const wl = u <= 3 ? 256 : (u < 11 ? ((11 - u) * 256) / 8 : 0);
        const wh = u >= 24 ? 256 : (u > 16 ? ((u - 16) * 256) / 8 : 0);
        const dm = Math.abs(u - mpos);
        const wm = dm >= 7 ? 0 : Math.round(((7 - dm) * (7 - dm) * 256) / 49);
        const db = cl(Math.round((q.low * wl + q.mid * wm + q.hi * wh) / 256), -12, 12);
        const dy = Math.round((db * 6) / 12);
        if (dy > 0) { F(141 + col, py + 9 - dy, 1, dy, '#146c56'); F(141 + col, py + 9 - dy, 1, 1, acc); }
        else if (dy < 0) { F(141 + col, py + 10, 1, -dy, '#165268'); F(141 + col, py + 9 - dy, 1, 1, cyn); }
        else F(141 + col, py + 9, 1, 1, amb);
      }
    } else if (eKm === 1 && sc >= 0 && dFx === 13) {
      const tn = st.tuner;
      if (tn && tn.voiced && tn.midi > 0) {
        const cv = cl(tn.cents, -50, 50), tc = Math.abs(cv) <= 5 ? acc : amb;
        F(154, py + 2, 80, 5, mBg); F(194, py + 1, 1, 7, dim);
        F(154 + Math.round(((cv + 50) * 77) / 100), py + 2, 3, 5, tc);
        T(234, py + 10, `${nn(tn.midi)} ${sgn(cv)}c`, tc, 7, 'right');
      } else T(234, py + 6, `TUNER (${LCD_RG[(st.ch[sc].voc.octave + 1) % 3] || 'ALT'})`, dim, 7, 'right');
    } else if (eKm === 2) {
      if (sc < 0 && ep === 1) {
        const thrPk = cl(Math.round((16000 - (m.duck.thr * 15000) / 256)), 0, 16000);
        F(162, py + 3, 72, 5, mBg);
        F(162 + Math.round((thrPk * 70) / 16000), py + 2, 2, 7, fg);
        F(162, py + 10, 72, 6, mBg);
        if (m.duckActive && m.duck.src > 0) F(198, py + 10, 36, 6, amb);
      } else if (sc < 0 && ep === 2 && m.send && m.send.dst > 0) {
        const sd = m.send;
        const ap = sd.ports?.[sd.dst - 1];
        if (sd.loopBlocked) T(234, py + 6, 'LOOP BLOCK!', red, 7, 'right');
        else if (ap && ap.connected) T(234, py + 6, `${(ap.rate / 1000).toFixed(1)}K ${ap.channels === 1 ? 'M' : 'S'}${sd.mixMinus && sd.dstCh >= 0 ? ` -C${sd.dstCh + 1}` : ''}`, acc, 7, 'right');
        else T(234, py + 6, 'NO UAC OUT', amb, 7, 'right');
      } else {
        T(234, py + 2, isSmk ? 'PARA:PG' : 'EDIT:PG', dim, 6.5, 'right');
        T(234, py + 10, 'HOLD:RST', dim, 6.5, 'right');
      }
    } else if (eKm === 0) {
      T(234, py + 2, isSmk ? 'PAD:FX' : 'KEY:FX', dim, 6.5, 'right');
      T(234, py + 10, isSmk ? 'PATCH+P:SC' : 'EDIT:CFG', dim, 6.5, 'right');
    } else {
      T(234, py + 6, isSmk ? 'HOLD PAD:RST' : 'HOLD KEY:RST', dim, 6.5, 'right');
    }

    if (eKm === 3) {
      const vc = st.ch[vch].voc;
      kC(0, 'CAR', VOC_CARRIERS[vc.carrier] || 'SAW', vc.carrier, 0, VOC_CARRIERS.length - 1, mag, fg, mag);
      kC(1, 'FMT', sgn(vc.formant), vc.formant, -3, 3, mag, vc.formant ? amb : fg, mag);
      kC(2, 'REL', `${pct(vc.release)}%`, vc.release, 0, 255, mag, fg, mag);
      kC(3, 'CH', VOC_CHORDS[vc.chord] || 'OFF', vc.chord, 0, VOC_CHORDS.length - 1, mag, fg, mag);
    } else if (eKm === 4) {
      const q = sc < 0 ? m.eq : st.ch[sc].eq;
      const dbS = (v) => v ? `${sgn(v)}dB` : '0dB';
      const eqC = (v) => v > 0 ? acc : v < 0 ? cyn : fg;
      const eqB = (v) => v > 0 ? acc : v < 0 ? cyn : amb;
      kC(0, 'LO', dbS(q.low), q.low, -12, 12, amb, eqC(q.low), eqB(q.low));
      kC(1, 'MD', dbS(q.mid), q.mid, -12, 12, amb, eqC(q.mid), eqB(q.mid));
      kC(2, 'FQ', formatEqFrq(q.frq), q.frq, 0, 255, amb, fg, cyn);
      kC(3, 'HI', dbS(q.hi), q.hi, -12, 12, amb, eqC(q.hi), eqB(q.hi));
    } else if (eKm === 2) {
      if (sc < 0) {
        if (ep === 0) {
          kC(0, 'RT', VOC_ROOTS[m.songRoot], m.songRoot, 0, 11, cyn, fg, cyn);
          kC(1, 'SC', VOC_SCALES[m.songScale], m.songScale, 0, VOC_SCALES.length - 1, cyn, fg, cyn);
          kC(2, 'LIM', `${pct(m.lim)}%`, m.lim, 0, 255, cyn, m.lim ? acc : fg, acc);
          kC(3, 'OUT', m.mono ? 'MNO' : 'ST', m.mono ? 1 : 0, 0, 1, cyn, fg, cyn);
        } else if (ep === 1) {
          const db = Math.round((m.duck.dep * 24) / 255);
          kC(0, 'SRC', formatDuckSrc(m.duck.src), m.duck.src, 0, 12, cyn, m.duck.src ? acc : fg, acc);
          kC(1, 'DEP', db ? `-${db}dB` : '0dB', m.duck.dep, 0, 255, cyn, fg, amb);
          kC(2, 'THR', `${pct(m.duck.thr)}%`, m.duck.thr, 0, 255, cyn, fg, cyn);
          kC(3, 'REL', formatDuckRel(m.duck.rel), m.duck.rel, 0, 255, cyn, fg, cyn);
        } else {
          const sd = m.send || { dst: 0, src: 0, tap: 0, level: 200, ports: [] };
          const conn = sd.dst > 0 && Boolean(sd.ports?.[sd.dst - 1]?.connected);
          const sNames = ['CH1', 'CH2', 'CH3', 'CH4', 'MST'];
          kC(0, 'DST', sd.dst ? `P${sd.dst}` : 'OFF', sd.dst, 0, 4, cyn, sd.dst ? (conn ? acc : amb) : fg, conn ? acc : amb);
          kC(1, 'SRC', sNames[sd.src] || 'CH1', sd.src, 0, 4, cyn, sd.loopBlocked ? red : (sd.mixMinus ? acc : fg), sd.loopBlocked ? red : (sd.mixMinus ? acc : cyn));
          kC(2, 'TAP', sd.tap ? 'POST' : 'PRE', sd.tap ? 1 : 0, 0, 1, cyn, cyn, cyn);
          kC(3, 'LVL', `${pct(sd.level, 200)}%`, sd.level, 0, 255, cyn, fg, cyn);
        }
      } else if (ep === 0) {
        const ch = st.ch[sc], rt = ch.voc.keyOvr ? ch.voc.root : m.songRoot, scl = ch.voc.keyOvr ? ch.voc.scale : m.songScale;
        kC(0, 'LNK', ch.voc.keyOvr ? 'CH' : 'GLB', ch.voc.keyOvr ? 1 : 0, 0, 1, cyn, fg, cyn);
        kC(1, 'RT', VOC_ROOTS[rt], rt, 0, 11, cyn, fg, cyn);
        kC(2, 'SC', VOC_SCALES[scl], scl, 0, VOC_SCALES.length - 1, cyn, fg, cyn);
        kC(3, 'RNG', LCD_RG[cl((ch.voc.octave | 0) + 1, 0, 2)], (ch.voc.octave | 0) + 1, 0, 2, cyn, fg, cyn);
      } else {
        const ch = st.ch[sc];
        kC(0, 'PRE', ch.preDb ? `${sgn(ch.preDb)}dB` : '0dB', ch.preDb, -12, 18, cyn, ch.preDb ? acc : fg, acc);
        kC(1, 'IN', IN_MODES[ch.inMode] || 'ST', ch.inMode, 0, IN_MODES.length - 1, cyn, fg, cyn);
        kC(2, 'PHS', ch.phaseInv ? 'INV' : 'NRM', ch.phaseInv ? 1 : 0, 0, 1, cyn, fg, amb);
        kC(3, 'LC', LOW_CUTS[ch.lowCut] || 'OFF', ch.lowCut, 0, 3, cyn, fg, cyn);
      }
    } else if (eKm === 0) {
      st.ch.forEach((ch, p) => {
        const bc = ch.mute ? red : ch.active ? (sc === p ? amb : acc) : '#242c34';
        const lc = ch.mute ? red : ch.active ? (sc === p ? amb : acc) : gry;
        kC(p, '', `${pct(ch.level, 200)}%`, ch.level, 0, 255, bc, lc, lc, ch.mute ? red : bOff, p + 1, ch.active ? drk : '#9cacb8', ch.mute ? cMute : '#0e141a');
      });
    } else {
      const arr = sc >= 0 ? st.ch[sc].fx : m.fx;
      const fxOn = (arr[dFx][0] || 0) > 0;
      [0, 1, 2, 3].forEach((p) => {
        const v = arr[dFx][p], p0 = fxOn ? acc : amb;
        kC(p, FX_META[dFx].params[p], formatFxParam(dFx, p, v), v, 0, 255, p ? dim : amb, p ? (fxOn ? fg : dim) : p0, p ? (fxOn ? cyn : gry) : acc, p ? bOff : p0);
      });
    }
  }
  ctx.restore();
}

// Coordinate hit-tester on the 240x240 virtual LCD surface for clickable/draggable mirror control
export function hitTestLcd(x, y, st, scr = 0) {
  if (x < 0 || y < 0 || x >= 240 || y >= 240) return null;
  if (scr === 3) {
    if (y >= 24 && y <= 38) {
      const p = Math.floor((x - 2) / 59);
      if (p >= 0 && p < 4) return { kind: 'midi-port', port: p };
    }
    if (y >= 55 && y <= 159) {
      const col = x < 121 ? 0 : 1;
      const row = y < 108 ? 0 : 1;
      return { kind: 'midi-cc', card: row * 2 + col };
    }
    return null;
  }
  if (scr !== 0) return null;
  if (y >= 24 && y <= 47) {
    if (y >= 36) {
      const fx = Math.floor((x - 12) / 16);
      if (fx >= 0 && fx < 13) return { kind: 'fx', scope: -1, fx };
    }
    return { kind: 'bus', scope: -1 };
  }
  if (y >= 49 && y <= 148) {
    const ch = Math.floor((y - 49) / 25);
    if (ch >= 0 && ch < 4) {
      const ry = y - (49 + ch * 25);
      if (ry >= 12) {
        const fx = Math.floor((x - 10) / 14);
        if (fx >= 0 && fx < 16) return { kind: 'fx', scope: ch, fx };
      }
      return { kind: 'bus', scope: ch };
    }
  }
  if (y >= 171 && y <= 236) {
    const col = x < 121 ? 0 : 1;
    const row = y < 205 ? 0 : 1;
    return { kind: 'kcard', card: row * 2 + col, scope: st?.selectedScope ?? -1 };
  }
  return null;
}
