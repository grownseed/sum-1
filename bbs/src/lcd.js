import {
  FADER_BANKS, FX_META, IN_MODES, LOW_CUTS, MIDI_BANK_NAMES,
  VOC_CARRIERS, VOC_CHORDS, VOC_ROOTS, VOC_SCALES,
  formatDuckRel, formatEqFrq, formatFxParam, formatPan,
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
  const fxR = (y, fx, act, isSc, fFx, hF, isM, byp) => {
    for (let i = 0; i < (isM ? 13 : 16); i++) {
      const x = (isM ? 12 : 10) + i * (isM ? 16 : 14), on = fx[i] && fx[i][0] > 0, foc = !hF && isSc && i === fFx;
      if (foc) F(x, y + 8, 11, 1, on ? (byp ? '#9c7e44' : '#ffd440') : fg);
      T(x, y, FX_META[i].tag, !act ? '#303a42' : on ? (byp ? '#9c7e44' : '#ffd440') : foc ? fg : '#6c7e8a', 6.5);
    }
  };
  const eqC = (q) => [[`LO:${sgn(q.low)}`, q.low ? acc : fg], [`MD:${sgn(q.mid)}`, q.mid ? acc : fg], [`FQ:${formatEqFrq(q.frq)}`, dim], [`HI:${sgn(q.hi)}`, q.hi ? acc : fg]];

  const sys = st.sys, m = st.master, dg = st.diag, sc = st.selectedScope, km = st.kMode || 0;
  const isSmk = (sys.boardId || 0) > 0, kB = isSmk ? 5 : 1;
  const scr = (opts.mode === 'auto' || opts.mode === undefined) ? (sys.uiScreen || 0) : (opts.mode | 0);
  const conn = Boolean(opts.connected), actN = st.ch.filter((c) => c.active).length, mN = st.midi.ports.filter((p) => p.connected).length;

  const top = () => {
    F(0, 0, 240, 21, crd); F(0, 20, 240, 1, brd);
    T(6, 7, 'SUM', fg); T(22, 7, '-1', amb);
    if (scr === 3) P(38, 4, 24, 13, cyn, drk, 'MID');
    else if (sc >= 0) P(38, 4, 24, 13, amb, drk, `CH${sc + 1}`);
    else P(38, 4, 24, 13, acc, drk, 'MST');
    T(66, 7, `${pad(m.bpm)}B`, m.bpmRunning ? grn : dim);
    if (m.bpmRunning && (m.beatPhase >> 6) === 0) F(92, 8, 4, 4, amb);
    T(112, 7, sys.usbInHost ? 'USB' : 'PC', sys.usbInHost ? (actN ? acc : amb) : cyn, 6.5);
    T(133, 7, 'WF', !sys.wifiMode ? gry : sys.wifiMode === 1 ? amb : sys.wifiLink === 2 ? acc : sys.wifiLink === 1 ? amb : red, 6.5);
    T(151, 7, 'BT', !sys.bleEnabled ? gry : sys.bleConnected ? cyn : dim, 6.5);
    const bp = cl(sys.batteryPct, 0, 100), bc = conn ? fg : gry;
    R(170, 5, 18, 11, bc); F(188, 8, 2, 5, bc);
    if (bp > 0) F(172, 7, Math.max(2, Math.round((bp * 14) / 100)), 7, bp >= 50 ? acc : bp >= 20 ? amb : red);
    F(196, 4, 2, 13, brd); P(203, 4, 32, 13, actN ? '#12342e' : mBg, actN ? acc : gry, `${actN}/4`);
    if (!conn && ((nowMs / 600) | 0) % 2 === 0) T(195, 7, '!', amb, 7);
  };

  ctx.save();
  ctx.scale(canvas.width / 240, canvas.height / 240);
  F(0, 0, 240, 240, bg);

  if (scr === 1) {
    top();
    T(8, 27, `USB ${sys.usbInHost ? 'HOST' : 'DEV'}  POLL:${sys.pollMode ? 'BULK-EMU' : 'ISO'}  MIDI:${mN}`, acc, 7);
    T(8, 39, `HUB:${dg ? dg.hubPorts : 4}P PRB:${dg ? dg.probed : 0} TXN:${dg ? dg.txnsPerS : 0}/S LOAD:${dg ? dg.busLoadPct : 0}%`, fg, 7);
    st.ch.forEach((c, i) => {
      const y = 54 + i * 34, dc = dg && dg.channels ? dg.channels[i] : null;
      B(6, y, 228, 30, crd, c.active ? bOn : bOff);
      if (c.active) {
        const del = dc ? dc.deliveryPct : 100, er = dc ? dc.errsPerS : 0;
        T(10, y + 4, `C${i + 1} P${c.hubPort || i + 1} ${((c.srcRate || 44100) / 1e3).toFixed(1)}K ${c.srcChannels || 2}x${(c.srcSubframe || 2) * 8}`, fg, 7);
        T(10, y + 16, `${del}% E:${er} U:${dc ? dc.underruns : 0}`, (del >= 95 && !er) ? acc : amb, 7);
      } else T(10, y + 11, `C${i + 1}  -- EMPTY --`, dim, 7);
    });
    T(8, 194, `ISR:${dg ? dg.isrMaxUs : 0}US AUD:${dg ? dg.alnkMaxUs : 0}US OVR:${dg ? dg.isrOverruns : 0}`, (dg && dg.isrOverruns > 0) ? red : dim, 7);
    T(8, 206, `WIFI:${dg && dg.wifiIp ? dg.wifiIp : '--'}  FW:${dg && dg.version ? dg.version : '--'}`, dim, 7);
    F(6, 219, 228, 17, '#102e2c'); T(120, 224, 'USB TECH MONITOR', acc, 7, 'center');
  } else if (scr === 2) {
    R(2, 2, 236, 236, acc); F(2, 2, 236, 20, '#14443e');
    T(10, 8, 'SUM', fg); T(26, 8, '-1', amb); T(44, 8, `v${dg && dg.version ? dg.version : '0.10'} SETTINGS`, cyn);
    T(230, 8, `BAT ${sys.batteryPct}%`, acc, 7.5, 'right');
    B(7, 25, 226, 48, crd, brd);
    T(12, 30, sys.usbInHost ? `USB:  HOST (${actN}CH ${mN}MIDI)` : 'USB:  DEVICE (PC/MIDI)', actN ? acc : fg, 7);
    T(12, 44, sys.wifiMode ? `WIFI: ${dg && dg.wifiIp ? dg.wifiIp : '192.168.4.1'} sum1.local` : 'WIFI: OFF', sys.wifiMode ? acc : dim, 7);
    T(12, 58, sys.bleEnabled ? `BLE:  ${sys.bleConnected ? 'CONNECTED' : 'ADV'}` : 'BLE:  OFF', sys.bleConnected ? cyn : sys.bleEnabled ? fg : dim, 7);
    const wfs = ['OFF', 'SOFTAP', sys.wifiLink === 2 ? 'STA (OK)' : sys.wifiLink === 1 ? 'STA (JOIN)' : 'STA'];
    [
      ['USB ROLE', ['AUTO (HOST)', 'HOST ONLY', 'DEVICE (PC)'][sys.usbRole] || 'AUTO', fg],
      ['USB POLL', sys.pollMode ? 'BULK-EMU' : 'ISO', fg], ['USB RESCAN', 'PRESS SEL >', fg],
      ['WIFI', wfs[sys.wifiMode] || 'SOFTAP', sys.wifiMode ? acc : dim],
      ['BLE MIDI', !sys.bleEnabled ? 'OFF' : sys.bleConnected ? 'CONNECTED' : 'ADV', !sys.bleEnabled ? dim : sys.bleConnected ? cyn : acc],
      ['DAC OUT', m.dacEnabled ? 'ON (3.5MM)' : 'MUTED', m.dacEnabled ? fg : dim],
      ['MIDI CLK', ['OFF', 'MASTER (TX)', 'EXT SYNC'][sys.midiClkMode] || 'OFF', sys.midiClkMode === 2 ? cyn : sys.midiClkMode ? fg : dim],
    ].forEach((r, i) => { T(16, 79 + i * 15, r[0], dim, 7); T(108, 79 + i * 15, r[1], r[2], 7); });
    T(10, 184, `HUB:${dg ? dg.hubPorts : 4}P CH:${actN} BPM:${m.bpm} ISR:${dg ? dg.isrMaxUs : 0}US`, fg, 7);
    T(10, 196, `RSSI:${sys.wifiRssi}dBm`, dim, 7);
    F(3, 214, 234, 22, '#102e2c');
    T(120, 221, isSmk ? 'K4/K5:NAV K2/OCT:SET GLB:USB' : 'PRE/K1:NAV SEL/OCT:SET GLO:USB', acc, 7, 'center');
  } else if (scr === 3) {
    top();
    const mc = st.midi, ap = mc.activePort & 3, mp = mc.ports[ap];
    mc.ports.forEach((pt, p) => {
      const tx = 6 + p * 58, isAp = p === ap, isL = !isAp && (mc.layerAll || pt.armed);
      B(tx, 24, 54, 14, isAp ? cyn : isL ? '#2e1a48' : pt.connected ? cOn : cOff, isAp ? cyn : isL ? vio : pt.connected ? bOn : bOff);
      T(tx + 3, 27, pt.connected ? `${p + 1}${isL ? '*' : ':'}${(pt.name || 'MIDI').slice(0, 6)}` : `${p + 1}:---`, isAp ? drk : isL ? fg : pt.connected ? cyn : gry, 7);
    });
    B(6, 40, 228, 13, crd, brd);
    T(10, 43, `CH${pad(mp.ch + 1, 2, '0')} P:${mp.pgm >= 128 ? '---' : pad(mp.pgm, 3, '0')} O:${sgn(mp.oct)} V:${mp.vel}`, fg, 7);
    let bx = 231; const mB = (t, b, f, w) => { bx -= w + 2; P(bx + 2, 42, w, 9, b, f, t); };
    if (!mp.clkEn) mB('NC', red, drk, 15);
    mB(mp.keyMode ? 'SCL' : 'CHR', mp.keyMode ? bOff : mBg, mp.keyMode ? amb : dim, 21);
    if (mc.layerAll || mc.ports.some((pt, i) => i !== ap && pt.armed)) mB('LYR', vio, drk, 21);
    if (mp.holdOn) mB('HLD', grn, drk, 21);
    for (let k = 0; k < 4; k++) {
      const cx = 6 + (k & 1) * 116, cy = 56 + (k >> 1) * 53, isM = mc.bank === 3;
      const tp = isM ? mc.ports[k] : mp, idx = isM ? Math.min(11, tp.multiCcIdx || 0) : mc.bank * 4 + k, val = tp.ccVal[idx] || 0;
      B(cx, cy, 112, 50, crd, bOn);
      T(cx + 5, cy + 4, `${isM ? `P${k + 1}` : `K${k + kB}`} ${tp.ccLbl[idx] || 'CC'}`, cyn, 7);
      T(cx + 107, cy + 4, `C${pad(tp.ccNum[idx], 3, '0')}`, dim, 7, 'right');
      T(cx + 6, cy + 16, pad(val), fg, 14);
      F(cx + 6, cy + 38, 100, 7, mBg);
      F(cx + 6, cy + 38, Math.round((val * 100) / 127), 7, isM ? (tp.connected ? vio : gry) : k ? acc : cyn);
    }
    B(6, 163, 228, 43, crd, brd);
    for (let w = 0; w < 16; w++) F(8 + w * 14, 165, 13, 22, (w === 4 || w === 11) ? '#4898a4' : '#e0eaee');
    for (const bp of [0, 1, 2, 4, 5, 7, 8, 9, 11, 12, 14]) B(18 + bp * 14, 165, 8, 13, mp.keyMode ? '#283038' : '#080c10', '#485c68');
    T(10, 193, mp.holdOn ? 'HOLD LATCHED' : (mp.connected ? (mp.name || 'USB MIDI') : 'READY'), mp.holdOn ? grn : dim, 7);
    T(118, 193, 'MST', dim, 7);
    M(140, 192, 90, 3, pk.mstL, pk.mstHoldL); M(140, 197, 90, 3, pk.mstR, pk.mstHoldR);
    B(6, 209, 228, 29, cOn, cyn);
    T(10, 213, `${mc.bank + 1}/4 ${MIDI_BANK_NAMES[mc.bank] || 'SYNTH'}`, cyn, 7);
    T(230, 213, isSmk ? 'KBK:BNK PAD:TGT PARA:MAP' : 'FX:BNK SEL:TGT EDT:MAP', dim, 6.5, 'right');
    const apC = st.ch[ap];
    T(10, 226, `${isSmk ? 'K2' : 'SEL'}:${apC.active ? `CH${ap + 1} ${pct(apC.level, 200)}%` : 'MST TRIM'}  ${isSmk ? 'K3' : 'ALG'}:PGM  PLAY:HLD`, dim, 6.5);
  } else {
    top();
    const eKm = st.vocCh >= 0 ? 3 : km;
    const mstMuted = m.mute || !m.dacEnabled;
    const mBrd = mstMuted ? red : sc < 0 ? acc : bOn;
    B(6, 24, 228, 42, mstMuted ? cMute : cOn, mBrd);
    if (sc < 0) R(7, 25, 226, 40, mBrd);
    T(12, 27, 'MASTER', sc < 0 ? acc : fg);
    let mbx = 54; const mB = (t, b, f, w) => { if (mbx + w <= 198) { P(mbx, 26, w, 9, b, f, t); mbx += w + 2; } };
    if (mstMuted) mB('MUTED', red, bg, 32);
    if (m.fxBypass) mB('BYP', amb, bg, 20);
    if (m.duck && m.duck.src > 0) {
      const dc = st.ch[m.duck.src - 1];
      if (dc.active && !dc.mute && Math.max(dc.peakL || 0, dc.peakR || 0) > (m.duck.thr * 100) / 128 + 4) mB('DK', amb, bg, 15);
    }
    if (m.fadeOut) mB('FADE', cyn, bg, 25);
    if (m.clip) mB('CLIP', red, bg, 25);
    if (m.mono) mB('MNO', cyn, bg, 20);
    if (m.lim > 0) mB('LIM', acc, bg, 20);
    if ((m.eq && (m.eq.low || m.eq.mid || m.eq.hi)) || (eKm === 4 && sc < 0)) mB('EQ', (eKm === 4 && sc < 0) ? amb : acc, bg, 16);
    if (isSmk) mB(`F:${FADER_BANKS[sys.faderBank || 0]}`, sys.faderBank ? amb : '#1c4852', sys.faderBank ? bg : fg, 30);
    T(230, 27, `${pct(m.vol)}%`, fg, 7.5, 'right');
    T(12, 36, 'L', acc, 6.5); T(12, 44, 'R', acc, 6.5);
    M(22, 38, 206, 5, pk.mstL, pk.mstHoldL); M(22, 45, 206, 5, pk.mstR, pk.mstHoldR);
    fxR(54, m.fx, true, sc < 0, st.focusedFx, km !== 1, true, m.fxBypass);

    const anySolo = st.ch.some((c) => c.active && c.solo);
    st.ch.forEach((c, i) => {
      const cy = 68 + i * 35, sel = sc === i, sDim = c.active && anySolo && !c.solo;
      B(6, cy, 228, 33, !c.active ? cOff : c.mute ? cMute : cOn, sel ? amb : (c.active && !sDim) ? bOn : bOff);
      if (sel) R(7, cy + 1, 226, 31, amb);
      P(10, cy + 2, 12, 9, !c.active ? '#242c34' : sel ? amb : c.mute ? red : c.solo ? cyn : sDim ? '#40525c' : acc, !c.active ? '#9cacb8' : (sDim && !sel && !c.mute ? fg : drk), String(i + 1));
      if (!c.active) {
        const mp = st.midi.ports[i];
        if (mp && mp.connected) { T(26, cy + 3, `MIDI: ${(mp.name || 'DEV').slice(0, 10)}`, cyn, 7); T(168, cy + 3, 'SEQ:CTRL', dim, 7); }
        else T(26, cy + 3, 'UNPLUGGED', gry, 7);
        F(22, cy + 13, 206, 3, mBg); F(22, cy + 17, 206, 3, mBg);
        fxR(cy + 22, c.fx, false, sel, st.focusedFx, km !== 1, false, false);
        return;
      }
      T(26, cy + 3, `${((c.srcRate || 44100) / 1e3).toFixed(1)}K ${c.srcChannels || 2}C`, sDim ? dim : fg, 7);
      T(230, cy + 3, `${formatPan(c.pan)} ${pad(pct(c.level, 200))}%`, sel ? amb : sDim ? dim : fg, 7, 'right');
      let bx = 80; const cB = (t, b, f, w) => { if (bx + w <= 164) { P(bx, cy + 2, w, 9, b, f, t); bx += w + 2; } };
      if (c.mute) cB('M', red, bg, 11);
      if (c.solo) cB('S', cyn, bg, 11);
      if (st.vocCh === i) cB('VOC', vio, drk, 22);
      if (c.fxBypass) cB('BYP', amb, bg, 21);
      if ((c.eq && (c.eq.low || c.eq.mid || c.eq.hi)) || (eKm === 4 && sel)) cB('EQ', (eKm === 4 && sel) ? amb : acc, bg, 15);
      if (c.preDb || c.inMode || c.phaseInv || c.lowCut) cB('IN', cyn, bg, 15);
      F(16, cy + 14, 2, 1, dim); F(16, cy + 18, 2, 1, dim);
      M(22, cy + 13, 206, 3, pk.chL[i], pk.chHoldL[i]); M(22, cy + 17, 206, 3, pk.chR[i], pk.chHoldR[i]);
      fxR(cy + 22, c.fx, true, sel, st.focusedFx, km !== 1, false, c.fxBypass);
    });

    const py = 209, vch = st.vocCh >= 0 ? st.vocCh : 0;
    const dFx = (sc < 0 && st.focusedFx >= 13) ? 0 : (st.focusedFx || 0), ep = (sys.editPage || 0) & 1;
    B(6, py, 228, 29, cOn, eKm === 3 ? mag : eKm === 2 ? cyn : eKm === 4 ? amb : eKm === 0 ? acc : bOn);
    const hdr = eKm === 3 ? [`CH${vch + 1} VOC`, mag] : eKm === 4 ? [`${sc < 0 ? 'MST' : `CH${sc + 1}`} EQ`, amb] : eKm === 2 ? [`${sc < 0 ? 'MST' : `CH${sc + 1}`} EDIT ${ep + 1}/2`, cyn] : eKm === 1 ? [`${sc < 0 ? 'MST' : `CH${sc + 1}`} ${FX_META[dFx].name}`, amb] : ['MIX LEVELS', acc];
    T(10, py + 3, hdr[0], hdr[1], 7);
    if (eKm === 3) {
      const vc = st.ch[vch].voc, rt = vc.keyOvr ? vc.root : m.songRoot, scl = vc.keyOvr ? vc.scale : m.songScale;
      const nts = (st.vocNotes || []).filter((n) => n > 0).map(nn).join(' ');
      T(230, py + 3, nts || `${VOC_ROOTS[rt]} ${VOC_SCALES[scl]} ${st.vocHold ? 'HLD' : 'MIX'}:${pct(vc.mix)}%`, st.vocHold ? amb : dim, 7, 'right');
    } else if (eKm === 4) {
      T(230, py + 3, isSmk ? 'KBK:OUT HOLD:RST' : 'F#5:OUT HOLD:RST', dim, 6.5, 'right');
    } else if (eKm === 1 && sc >= 0 && dFx === 13) {
      const tn = st.tuner;
      if (tn && tn.voiced && tn.midi > 0) {
        const cv = cl(tn.cents, -50, 50), tc = Math.abs(cv) <= 5 ? acc : amb;
        F(78, py + 4, 44, 5, mBg); F(100, py + 3, 1, 7, dim);
        F(78 + Math.round(((cv + 50) * 41) / 100), py + 4, 3, 5, tc);
        T(230, py + 3, `${nn(tn.midi)} ${sgn(cv)}c`, tc, 7, 'right');
      } else T(230, py + 3, `TUNER (${LCD_RG[(st.ch[sc].voc.octave + 1) % 3] || 'ALT'})`, dim, 7, 'right');
    } else T(230, py + 3, `K${kB}-K${kB + 3} · ${isSmk ? 'PAR' : 'EDT'}:PG`, dim, 6.5, 'right');

    let cells;
    if (eKm === 3) {
      const vc = st.ch[vch].voc;
      cells = [[`CAR:${VOC_CARRIERS[vc.carrier] || 'SAW'}`, mag], [`FMT:${sgn(vc.formant)}`, fg], [`REL:${pct(vc.release)}%`, fg], [`CH:${VOC_CHORDS[vc.chord] || 'OFF'}`, fg]];
    } else if (eKm === 4) {
      cells = eqC(sc < 0 ? m.eq : st.ch[sc].eq);
    } else if (eKm === 2) {
      if (sc < 0) {
        cells = ep === 0
          ? [[`RT:${VOC_ROOTS[m.songRoot]}`, cyn], [`SC:${VOC_SCALES[m.songScale]}`, cyn], [`LIM:${pct(m.lim)}%`, fg], [`OUT:${m.mono ? 'MNO' : 'ST'}`, fg]]
          : [[m.duck.src ? `SRC:CH${m.duck.src}` : 'SRC:OFF', m.duck.src ? acc : fg], [`DEP:${m.duck.dep ? `-${Math.round((m.duck.dep * 24) / 255)}d` : '0dB'}`, fg], [`THR:${pct(m.duck.thr)}%`, fg], [`REL:${formatDuckRel(m.duck.rel)}`, fg]];
      } else {
        const ch = st.ch[sc], rt = ch.voc.keyOvr ? ch.voc.root : m.songRoot, scl = ch.voc.keyOvr ? ch.voc.scale : m.songScale;
        cells = ep === 0
          ? [[`LNK:${ch.voc.keyOvr ? 'CH' : 'GLB'}`, cyn], [`RT:${VOC_ROOTS[rt]}`, fg], [`SC:${VOC_SCALES[scl]}`, fg], [`RNG:${LCD_RG[cl((ch.voc.octave | 0) + 1, 0, 2)]}`, fg]]
          : [[`PRE:${sgn(ch.preDb)}`, ch.preDb ? acc : fg], [`IN:${IN_MODES[ch.inMode] || 'ST'}`, fg], [`PHS:${ch.phaseInv ? 'INV' : 'NRM'}`, fg], [`LC:${LOW_CUTS[ch.lowCut] || 'OFF'}`, fg]];
      }
    } else if (eKm === 0) {
      cells = st.ch.map((ch, p) => [`C${p + 1}:${pad(pct(ch.level, 200))}%`, ch.mute ? red : ch.active ? acc : gry]);
    } else {
      const arr = sc >= 0 ? st.ch[sc].fx : m.fx;
      cells = [0, 1, 2, 3].map((p) => [`${FX_META[dFx].params[p]}:${formatFxParam(dFx, p, arr[dFx][p])}`, p ? fg : (arr[dFx][0] > 0 ? acc : amb)]);
    }
    cells.forEach((v, p) => T(10 + p * 56, py + 16, v[0], v[1], 6.8));
  }
  ctx.restore();
}
