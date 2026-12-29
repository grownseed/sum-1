import {
  BOARD_NAMES, DUCK_SRC_MAX, FADER_BANKS, FX_META, IN_MODES, LOW_CUTS,
  MIDI_ARP_DIVS, MIDI_ARP_LABELS, MIDI_BANK_NAMES, MIDI_CHORDS, MIDI_KEY_MODES,
  MIDI_DEF_CC_LBL, MIDI_DEF_CC_NUM, MIDI_DEF_CC_VAL, MIDI_TEMPLATES,
  PARAM_GROUP, PKT_TYPE, P_ACT, P_DUCK, P_EQ, P_GLO, P_IN, P_MIDI, P_SEND, P_STRIP, P_VOC, SCOPE,
  SEND_SRCS, SEND_TAPS,
  VOC_CARRIERS, VOC_CHORDS, VOC_ROOTS, VOC_SCALES, WHITE_KEY_LABELS,
  createDefaultState, formatDuckRel, formatEqFrq, formatFxParam, formatPan,
} from './protocol.js';
import { Fm1Transport, getTransportAvailability } from './io.js';
import { hitTestLcd, renderLcdCanvas } from './lcd.js';
import {
  LiveAudioMonitor, REC_HEADER_BYTES, RecDemuxer, buildStoreZipParts, buildWavBlobParts,
  formatRecStamp, measureMixPeak, measurePcmPeak, parseRecHeader, sanitizeTakePrefix,
} from './rec.js';

const $ = (id) => document.getElementById(id);
const state = createDefaultState();

// Per-bus FX visibility & collapse state (indices 0..3 = CH1..CH4, 4 = MASTER)
const busShowAllFx = [false, false, false, false, false];
const busOpenFx = [new Set(), new Set(), new Set(), new Set(), new Set()];
const busManualCollapse = [null, null, null, null, null];
const prevChActive = [false, false, false, false];
const prevChDevKey = ['', '', '', ''];
let compactEmpty = true;

let draggingKey = null;
const dragThrottleTimers = {};
let toastTimer = null;
let lastDiagReqMs = 0;

// Smooth UI display peaks (0..255) + peak hold
const dispPeaks = {
  chL: [0, 0, 0, 0],
  chR: [0, 0, 0, 0],
  chHoldL: [0, 0, 0, 0],
  chHoldR: [0, 0, 0, 0],
  mstL: 0,
  mstR: 0,
  mstHoldL: 0,
  mstHoldR: 0,
};
const recEnv = { chL: [0, 0, 0, 0], chR: [0, 0, 0, 0], mstL: 0, mstR: 0, lastDecayMs: 0 };
const holdTimers = { chL: [0, 0, 0, 0], chR: [0, 0, 0, 0], mstL: 0, mstR: 0 };
const clipUntil = { ch: [0, 0, 0, 0] };
const lastNonZeroAmt = Array.from({ length: 5 }, () => new Uint8Array(16).fill(128));
let heldWhiteKeyMask = 0;
let vocKeysDom = [];
let meterDom = null;
let midiDeckOpen = false;
let recDeckOpen = false;
let recMask = 1; // bit 0 = MST, bits 1..4 = CH1..CH4
let recMaskTouched = false;
let recMonoMask = 0;
let recMonoTouched = 0;
let recTap = 'post';
let recActive = false;
let recAbort = null;
let recStartMs = 0;
let recBytes = 0;
let recDrops = 0;
let recTimer = null;
let recStatusTimer = null;
let recError = '';
let recHeader = null;
let recPrefix = 'sum1-stems';
let recSyncClk = false;
let recWaitingClk = false;
let recLastDemux = null;
let lastTake = null; // { filename, blob, secs, tracks, drops, chunks, channels, sr }
let auditionCtx = null;
let auditionSrc = null;
let prevBeatPhase = 0;
let prevBpmRunning = false;
let lastWsMetersMs = 0;
const audioMon = new LiveAudioMonitor();
let monBit = -1; // 0 = MST, 1..4 = CH1..CH4
let monAbort = null;
let monPromise = null;
let monInline = false;
let viewMode = 'bbs';
let lcdMode = 'auto';
let lcdClean = false;

const CH_ACCENTS = ['#ffb400', '#38e8b8', '#38bdf8', '#c084fc', '#ff6b6b', '#a3e635'];
let layoutMode = (() => {
  try {
    const saved = localStorage.getItem('sum1_bbs_layout');
    if (saved === 'console' || saved === 'strips') return saved;
  } catch { }
  return (typeof window !== 'undefined' && window.innerWidth >= 900) ? 'console' : 'strips';
})();
let chMetaMap = (() => {
  try { return JSON.parse(localStorage.getItem('sum1_ch_meta') || '{}') || {}; } catch { return {}; }
})();
const busFxGridOpen = [false, false, false, false, false];
const openAddFxMenu = { scope: null };

function saveChMeta() {
  try { localStorage.setItem('sum1_ch_meta', JSON.stringify(chMetaMap)); } catch { }
}

function chMetaKey(ch) {
  const c = state.ch[ch];
  return (c && c.active && c.name) ? `dev:${c.name}` : `slot:${ch}`;
}

function getChAlias(ch) {
  const k = chMetaKey(ch);
  const entry = chMetaMap[k] || chMetaMap[`slot:${ch}`];
  return (entry && entry.alias) ? entry.alias : (state.ch[ch]?.name || '');
}

function getChAccent(ch) {
  const k = chMetaKey(ch);
  const entry = chMetaMap[k] || chMetaMap[`slot:${ch}`];
  return (entry && entry.color) ? entry.color : '#ffb400';
}

function promptChAlias(ch) {
  const cur = getChAlias(ch);
  const next = window.prompt(`Custom name for CH${ch + 1} (blank to reset):`, cur);
  if (next === null) return;
  const k = chMetaKey(ch);
  const entry = chMetaMap[k] || {};
  entry.alias = next.trim().slice(0, 20);
  if (!entry.color) {
    entry.color = CH_ACCENTS[ch % CH_ACCENTS.length];
  } else {
    const ci = CH_ACCENTS.indexOf(entry.color);
    entry.color = CH_ACCENTS[(ci + 1) % CH_ACCENTS.length];
  }
  chMetaMap[k] = entry;
  saveChMeta();
  syncChannelBadgesOnly(ch);
  syncConsoleStrip(ch);
}

function updateBipolarRange(el) {
  if (!el) return;
  const min = Number(el.min);
  const max = Number(el.max);
  const val = Number(el.value);
  if (!(max > min)) return;
  const zeroPct = ((0 - min) / (max - min)) * 100;
  const valPct = ((val - min) / (max - min)) * 100;
  const lo = Math.min(zeroPct, valPct);
  const hi = Math.max(zeroPct, valPct);
  const col = val > 0 ? '#38e8b8' : (val < 0 ? '#38bdf8' : '#35505a');
  el.classList.add('bipolar');
  el.style.background = `linear-gradient(90deg, #0b141a 0%, #0b141a ${lo.toFixed(1)}%, ${col} ${lo.toFixed(1)}%, ${col} ${hi.toFixed(1)}%, #0b141a ${hi.toFixed(1)}%, #0b141a 100%)`;
}

const CH_RECIPES = [
  { id: 'podcast', label: 'Podcast Vocal', in: { lc: 1, pre: 3 }, eq: { low: -2, mid: 2, frq: 192, hi: 2 }, fx: { 10: [115, 130, 0, 72], 15: [76, 96, 96, 110] } },
  { id: 'vocal-tune', label: 'Live Vocal + Tune', in: { lc: 2, pre: 3 }, eq: { low: -3, mid: 1, frq: 180, hi: 3 }, fx: { 15: [115, 100, 128, 120], 13: [178, 64, 50, 80], 9: [90, 150, 128, 48] } },
  { id: 'dub-synth', label: 'Dub Synth', in: { lc: 0, pre: 0 }, eq: { low: 1, mid: -1, frq: 112, hi: 2 }, fx: { 1: [64, 64, 0, 255], 8: [140, 128, 165, 140], 9: [90, 160, 120, 48] } },
  { id: 'lofi', label: 'Lo-Fi Tape', in: { lc: 1, pre: 0 }, eq: { low: 2, mid: 1, frq: 96, hi: -4 }, fx: { 0: [115, 48, 32, 220], 2: [90, 150, 96, 180], 3: [76, 140, 64, 220], 5: [64, 96, 160, 32] } },
  { id: 'flat', label: 'Clean Flat', in: { lc: 0, pre: 0 }, eq: { low: 0, mid: 0, frq: 128, hi: 0 }, fx: {}, clearFx: true },
];

function applyChannelRecipe(ch, recipeId) {
  const r = CH_RECIPES.find((x) => x.id === recipeId);
  if (!r) return;
  const c = state.ch[ch];
  if (typeof pushUndoSnapshot === 'function') pushUndoSnapshot();
  c.inMode = 0; c.lowCut = r.in.lc; c.preDb = r.in.pre;
  transport.sendParam(ch, PARAM_GROUP.IN, 0, P_IN.LOWCUT, c.lowCut);
  transport.sendParam(ch, PARAM_GROUP.IN, 0, P_IN.PRE_DB, c.preDb);
  c.eq = { ...r.eq };
  transport.sendParam(ch, PARAM_GROUP.EQ, 0, P_EQ.LOW, c.eq.low);
  transport.sendParam(ch, PARAM_GROUP.EQ, 0, P_EQ.MID, c.eq.mid);
  transport.sendParam(ch, PARAM_GROUP.EQ, 0, P_EQ.FRQ, c.eq.frq);
  transport.sendParam(ch, PARAM_GROUP.EQ, 0, P_EQ.HI, c.eq.hi);
  for (let f = 0; f < 16; f++) {
    if (r.fx[f]) {
      c.fx[f] = [...r.fx[f]];
      for (let p = 0; p < 4; p++) transport.sendParam(ch, PARAM_GROUP.FX, f, p, c.fx[f][p]);
      busOpenFx[ch].add(f);
    } else if (r.clearFx && f < 15) {
      c.fx[f] = [...FX_META[f].defaults];
      transport.sendParam(ch, PARAM_GROUP.ACTION, f, P_ACT.RESET_FX, 0);
      busOpenFx[ch].delete(f);
    }
  }
  markDirtyLocal();
  syncChannelStripDom(ch);
  syncFxPillsDom(ch);
  renderBusFxCards(ch);
  syncConsoleStrip(ch);
  showToast(`CH${ch + 1}: ${r.label}`);
}

function setLayoutMode(mode) {
  layoutMode = mode === 'strips' ? 'strips' : 'console';
  try { localStorage.setItem('sum1_bbs_layout', layoutMode); } catch { }
  syncViewUi();
}

function syncViewUi() {
  const app = $('app');
  if (app) {
    app.classList.remove('view-bbs', 'view-both', 'view-lcd', 'lcd-clean', 'layout-console', 'layout-strips');
    app.classList.add(`view-${viewMode}`, `layout-${layoutMode}`);
    if (lcdClean && viewMode === 'lcd') app.classList.add('lcd-clean');
  }
  document.querySelectorAll('[data-layout]').forEach((b) => {
    b.classList.toggle('active', b.dataset.layout === layoutMode);
  });
  document.querySelectorAll('[data-view]').forEach((b) => {
    b.classList.toggle('active', b.dataset.view === viewMode);
  });
  document.querySelectorAll('#lcd-pane [data-lcd]').forEach((b) => {
    b.classList.toggle('active', b.dataset.lcd === String(lcdMode));
  });
  $('btn-lcd-clean')?.classList.toggle('active', lcdClean && viewMode === 'lcd');
}

function setViewMode(mode) {
  viewMode = (mode === 'both' || mode === 'lcd') ? mode : 'bbs';
  if (viewMode !== 'lcd') lcdClean = false;
  syncViewUi();
}
const heldMidiNotes = new Map(); // domKeyIdx -> midiNote
let transportAvail = getTransportAvailability();
let tipAnchorBtn = null;
let tipPinned = false;
let tipHideTimer = null;

const VOC_SCALE_IVS = [
  [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11], // CHR
  [0, 2, 4, 5, 7, 9, 11],                 // MAJ
  [0, 2, 3, 5, 7, 8, 10],                 // MIN
  [0, 2, 3, 5, 7, 9, 10],                 // DOR
  [0, 2, 4, 5, 7, 9, 10],                 // MIX
  [0, 2, 4, 7, 9],                        // PMJ
  [0, 3, 5, 7, 10],                       // PMN
  [0, 3, 5, 6, 7, 10],                    // BLU
];
const VOC_QWERTY = { a: 0, s: 1, d: 2, f: 3, g: 4, h: 5, j: 6, k: 7, l: 8, ';': 9, q: 10, w: 11, e: 12, r: 13, t: 14, y: 15 };

function vocDegToMidi(root, scale, octave, deg) {
  const iv = VOC_SCALE_IVS[scale] || VOC_SCALE_IVS[1];
  const octs = Math.floor(deg / iv.length);
  const step = deg % iv.length;
  const oct = Math.max(-1, Math.min(1, octave | 0));
  let midi = 48 + (root % 12) + oct * 12 + octs * 12 + iv[step];
  while (midi < 24) midi += 12;
  while (midi > 96) midi -= 12;
  return midi;
}

function showToast(msg) {
  const el = $('toast');
  if (!el) return;
  el.textContent = msg;
  el.classList.add('show');
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => el.classList.remove('show'), 1800);
}

const transport = new Fm1Transport(handleIncomingPacket, handleTransportStatus, handleConnect);

function busIdx(scope) {
  return scope < 0 ? 4 : scope;
}

function busPrefix(scope) {
  return scope < 0 ? 'm' : String(scope);
}

function getBusFxArray(scope) {
  return scope < 0 ? state.master.fx : state.ch[scope].fx;
}

function isBusCollapsed(scope) {
  const bi = busIdx(scope);
  if (busManualCollapse[bi] !== null) return busManualCollapse[bi];
  if (compactEmpty && scope >= 0 && transport.mode !== 'DISCONNECTED' && !state.ch[scope].active) return true;
  return false;
}

function syncBusCollapseDom(scope) {
  const row = $(scope < 0 ? 'strip-master' : `strip-ch-${scope}`);
  if (!row) return;
  const collapsed = isBusCollapsed(scope);
  row.classList.toggle('collapsed', collapsed);
  const sum = $(`bus-sum-${busPrefix(scope)}`);
  if (sum) {
    if (scope < 0) {
      const cnt = state.master.fx.filter((p) => p[0] > 0).length;
      sum.textContent = `${state.master.mute ? 'MUTED · ' : ''}${cnt} FX active`;
    } else {
      const c = state.ch[scope];
      const cnt = c.fx.filter((p) => p[0] > 0).length;
      const flags = [];
      if (c.mute) flags.push('MUTE');
      if (c.solo) flags.push('SOLO');
      if (state.vocCh === scope) flags.push('VOC');
      if (cnt > 0) flags.push(`${cnt} FX`);
      sum.textContent = flags.length ? flags.join(' · ') : (c.active ? 'Ready' : 'No USB audio device');
    }
  }
  syncToggleAllButton();
}

function syncToggleAllButton() {
  const btn = $('btn-toggle-all');
  if (!btn) return;
  const anyOpen = !isBusCollapsed(SCOPE.MASTER) || [0, 1, 2, 3].some((i) => !isBusCollapsed(i));
  btn.textContent = anyOpen ? 'Collapse All' : 'Expand All';
}

function syncAllBusCollapse() {
  for (let i = 0; i < 4; i++) syncBusCollapseDom(i);
  syncBusCollapseDom(SCOPE.MASTER);
  syncToggleAllButton();
}

function handleTransportStatus(text, mode) {
  const pill = $('conn-status');
  if (pill) {
    pill.textContent = text;
    if (mode !== 'DISCONNECTED') pill.className = 'pill ok';
    else pill.className = /reconnect|waiting|connecting/i.test(text) ? 'pill warn' : 'pill';
  }
  const bleBtn = $('btn-connect-ble');
  if (bleBtn) bleBtn.classList.toggle('active', mode === 'BLE');
  const wsBtn = $('btn-connect-ws');
  if (wsBtn) wsBtn.classList.toggle('active', mode === 'WS');
  const midiBtn = $('btn-connect-midi');
  if (midiBtn) midiBtn.classList.toggle('active', mode === 'WEBMIDI');
  syncAllBusCollapse();
}

function handleConnect(mode, reconnected) {
  showToast(`${mode} ${reconnected ? 'reconnected' : 'connected'} — syncing`);
  if (mode === 'WEBMIDI') populateMidiPortSelectors();
  syncAllBusCollapse();
}

function sendParamThrottled(key, scope, group, slot, param, val, immediate = false) {
  if (immediate) {
    if (dragThrottleTimers[key]) {
      clearTimeout(dragThrottleTimers[key]);
      delete dragThrottleTimers[key];
    }
    transport.sendParam(scope, group, slot, param, val);
    return;
  }
  if (!dragThrottleTimers[key]) {
    transport.sendParam(scope, group, slot, param, val);
    dragThrottleTimers[key] = setTimeout(() => {
      delete dragThrottleTimers[key];
    }, 33);
  }
}

function markDirtyLocal() {
  state.saveDirty = true;
  renderHeaderState();
}

function applyRemoteParam(d) {
  const sc = d.scope;
  const g = d.group;
  const p = d.param;
  const v = d.val;

  if (g === PARAM_GROUP.STRIP) {
    if (sc >= 0 && sc < 4) {
      const ch = state.ch[sc];
      if (p === P_STRIP.LEVEL && draggingKey !== `lvl-${sc}`) ch.level = Math.max(0, Math.min(255, v));
      else if (p === P_STRIP.PAN && draggingKey !== `pan-${sc}`) ch.pan = Math.max(-64, Math.min(64, v));
      else if (p === P_STRIP.MUTE) ch.mute = Boolean(v);
      else if (p === P_STRIP.SOLO) ch.solo = Boolean(v);
      else if (p === P_STRIP.FX_BYP) ch.fxBypass = Boolean(v);
      syncChannelStripDom(sc);
      syncBusCollapseDom(sc);
    } else if (sc === SCOPE.MASTER) {
      const m = state.master;
      if (p === P_STRIP.LEVEL && draggingKey !== 'mst-vol') m.vol = Math.max(0, Math.min(255, v));
      else if (p === P_STRIP.PAN && draggingKey !== 'mst-pan') m.pan = Math.max(-64, Math.min(64, v));
      else if (p === P_STRIP.MUTE) m.mute = Boolean(v);
      else if (p === P_STRIP.MST_TRIM && draggingKey !== 'mst-trim') m.trim = Math.max(0, Math.min(255, v));
      else if (p === P_STRIP.MST_LIM && draggingKey !== 'mst-lim') m.lim = Math.max(0, Math.min(255, v));
      else if (p === P_STRIP.MST_MONO) m.mono = Boolean(v);
      else if (p === P_STRIP.MST_DAC) m.dacEnabled = Boolean(v);
      else if (p === P_STRIP.MST_ROOT) m.songRoot = Math.max(0, Math.min(11, v));
      else if (p === P_STRIP.MST_SCALE) m.songScale = Math.max(0, Math.min(7, v));
      else if (p === P_STRIP.MST_BPM) m.bpm = Math.max(40, Math.min(240, v));
      else if (p === P_STRIP.FX_BYP) m.fxBypass = Boolean(v);
      else if (p === P_STRIP.MST_FADE) m.fadeOut = Boolean(v);
      syncMasterStripDom();
      renderHeaderState();
      syncBusCollapseDom(SCOPE.MASTER);
      if (p === P_STRIP.MST_ROOT || p === P_STRIP.MST_SCALE) {
        for (let k = 0; k < 4; k++) syncEffectiveKeyPills(k);
      }
    }
  } else if (g === PARAM_GROUP.IN && sc >= 0 && sc < 4) {
    const ch = state.ch[sc];
    if (p === P_IN.PRE_DB && draggingKey !== `pre-${sc}`) ch.preDb = Math.max(-12, Math.min(18, v));
    else if (p === P_IN.MODE) ch.inMode = Math.max(0, Math.min(3, v));
    else if (p === P_IN.PHASE) ch.phaseInv = Boolean(v);
    else if (p === P_IN.LOWCUT) ch.lowCut = Math.max(0, Math.min(3, v));
    syncChannelStripDom(sc);
  } else if (g === PARAM_GROUP.FX) {
    const maxFx = sc < 0 ? 13 : 16;
    if (d.slot < maxFx && p < 4) {
      const key = `fx-${sc}-${d.slot}-${p}`;
      if (draggingKey !== key) {
        const arr = getBusFxArray(sc);
        arr[d.slot][p] = Math.max(0, Math.min(255, v));
        if (p === 0 && v > 0) lastNonZeroAmt[busIdx(sc)][d.slot] = v;
        syncFxPillsDom(sc);
        renderBusFxCards(sc);
        syncBusCollapseDom(sc);
      }
    }
  } else if (g === PARAM_GROUP.VOC && sc >= 0 && sc < 4) {
    const voc = state.ch[sc].voc;
    if (p === P_VOC.ENABLE) state.vocCh = v ? sc : (state.vocCh === sc ? -1 : state.vocCh);
    else if (p === P_VOC.MIX && draggingKey !== `voc-mix-${sc}`) voc.mix = v;
    else if (p === P_VOC.CARRIER) voc.carrier = v;
    else if (p === P_VOC.ROOT) voc.root = v;
    else if (p === P_VOC.SCALE) voc.scale = v;
    else if (p === P_VOC.CHORD) voc.chord = v;
    else if (p === P_VOC.OCTAVE) voc.octave = v;
    else if (p === P_VOC.FORMANT) voc.formant = v;
    else if (p === P_VOC.RELEASE && draggingKey !== `voc-rel-${sc}`) voc.release = v;
    else if (p === P_VOC.KEY_OVR) voc.keyOvr = Boolean(v);
    else if (p === P_VOC.HOLD) state.vocHold = Boolean(v);
    for (let k = 0; k < 4; k++) {
      syncChannelStripDom(k);
      renderChannelVocoder(k);
    }
    syncEffectiveKeyPills(sc);
    syncBusCollapseDom(sc);
  } else if (g === PARAM_GROUP.EQ) {
    const eq = sc === SCOPE.MASTER ? state.master.eq : (sc >= 0 && sc < 4 ? state.ch[sc].eq : null);
    if (eq) {
      if (p === P_EQ.LOW && draggingKey !== `eq-lo-${sc}`) eq.low = Math.max(-12, Math.min(12, v));
      else if (p === P_EQ.MID && draggingKey !== `eq-md-${sc}`) eq.mid = Math.max(-12, Math.min(12, v));
      else if (p === P_EQ.FRQ && draggingKey !== `eq-fq-${sc}`) eq.frq = Math.max(0, Math.min(255, v));
      else if (p === P_EQ.HI && draggingKey !== `eq-hi-${sc}`) eq.hi = Math.max(-12, Math.min(12, v));
      if (sc === SCOPE.MASTER) syncMasterStripDom();
      else syncChannelStripDom(sc);
    }
  } else if (g === PARAM_GROUP.DUCK && sc === SCOPE.MASTER) {
    const dk = state.master.duck;
    if (p === P_DUCK.SRC) dk.src = Math.max(0, Math.min(DUCK_SRC_MAX, v));
    else if (p === P_DUCK.DEP && draggingKey !== 'dk-dep') dk.dep = Math.max(0, Math.min(255, v));
    else if (p === P_DUCK.THR && draggingKey !== 'dk-thr') dk.thr = Math.max(0, Math.min(255, v));
    else if (p === P_DUCK.REL && draggingKey !== 'dk-rel') dk.rel = Math.max(0, Math.min(255, v));
    syncMasterStripDom();
  } else if (g === PARAM_GROUP.SEND && sc === SCOPE.MASTER) {
    const sd = state.master.send;
    if (p === P_SEND.DST) sd.dst = Math.max(0, Math.min(4, v));
    else if (p === P_SEND.SRC) sd.src = Math.max(0, Math.min(4, v));
    else if (p === P_SEND.TAP) sd.tap = v ? 1 : 0;
    else if (p === P_SEND.LEVEL && draggingKey !== 'snd-lvl') sd.level = Math.max(0, Math.min(255, v));
    syncMasterStripDom();
  } else if (g === PARAM_GROUP.MIDI) {
    const mm = state.midi;
    if (p === P_MIDI.LAYER_ALL) {
      mm.layerAll = Boolean(v);
      mm.ports.forEach((pt, idx) => { pt.armed = mm.layerAll ? pt.connected : (idx === mm.activePort); });
    } else if (p === P_MIDI.ACTIVE_PORT) {
      mm.activePort = Math.max(0, Math.min(3, v));
      mm.layerAll = false;
      mm.ports.forEach((pt, idx) => { pt.armed = (idx === mm.activePort); });
    } else if (p === P_MIDI.BANK) {
      mm.bank = Math.max(0, Math.min(3, v));
    } else if (sc >= 0 && sc < 4) {
      const mp = mm.ports[sc];
      if (p === P_MIDI.CH) mp.ch = Math.max(0, Math.min(15, v));
      else if (p === P_MIDI.CABLE) mp.cable = Math.max(0, Math.min(15, v));
      else if (p === P_MIDI.VEL) mp.vel = Math.max(1, Math.min(127, v));
      else if (p === P_MIDI.OCT) mp.oct = Math.max(-3, Math.min(3, v));
      else if (p === P_MIDI.KEY_MODE) mp.keyMode = Math.max(0, Math.min(2, v | 0));
      else if (p === P_MIDI.CHORD) mp.chordMode = Math.max(0, Math.min(6, v | 0));
      else if (p === P_MIDI.ARP_MODE) mp.arpMode = Math.max(0, Math.min(15, v | 0));
      else if (p === P_MIDI.ARP_DIV) mp.arpDiv = Math.max(0, Math.min(5, v | 0));
      else if (p === P_MIDI.ARP_OCT) mp.arpOct = Math.max(0, Math.min(3, v | 0));
      else if (p === P_MIDI.ARP_GATE) mp.arpGate = Math.max(10, Math.min(95, v | 0));
      else if (p === P_MIDI.CLK_EN) mp.clkEn = Boolean(v);
      else if (p === P_MIDI.PGM) mp.pgm = Math.max(0, Math.min(127, v));
      else if (p === P_MIDI.HOLD) mp.holdOn = Boolean(v);
      else if (p === P_MIDI.LAYER_BIT) mp.armed = Boolean(v);
      else if (p === P_MIDI.MULTI_IDX) mp.multiCcIdx = Math.max(0, Math.min(11, v));
      else if (p === P_MIDI.CC_NUM && d.slot < 12) mp.ccNum[d.slot] = Math.max(0, Math.min(127, v));
      else if (p === P_MIDI.CC_VAL && d.slot < 12) {
        if (draggingKey === `midi-cc-${sc}-${d.slot}`) return;
        mp.ccVal[d.slot] = Math.max(0, Math.min(127, v));
      } else if (p === P_MIDI.RESET) {
        Object.assign(mp, {
          holdOn: false, ch: 0, cable: 0, vel: 100, oct: 0, keyMode: 0, clkEn: true, pgm: 255, multiCcIdx: 0,
          chordMode: 0, arpMode: 0, arpDiv: 3, arpOct: 0, arpGate: 60,
          ccNum: [...MIDI_DEF_CC_NUM], ccVal: [...MIDI_DEF_CC_VAL], ccLbl: [...MIDI_DEF_CC_LBL],
        });
      }
    }
    syncMidiTopDot();
    if (midiDeckOpen) renderMidiDeck();
  }
}

function handleIncomingPacket(pkt) {
  if (pkt.type === PKT_TYPE.METERS) {
    lastWsMetersMs = Date.now();
    recEnv.lastDecayMs = 0;
    const m = pkt.data;
    const oldVoc = state.vocCh;
    for (let i = 0; i < 4; i++) {
      const wasActive = prevChActive[i];
      state.ch[i].active = m.chActive[i];
      prevChActive[i] = m.chActive[i];
      if (!wasActive && m.chActive[i]) busManualCollapse[i] = null;
      state.ch[i].mute = m.chMute[i];
      state.ch[i].solo = m.chSolo[i];
      if (m.chPeakL[i] > dispPeaks.chL[i]) dispPeaks.chL[i] = m.chPeakL[i];
      if (m.chPeakR[i] > dispPeaks.chR[i]) dispPeaks.chR[i] = m.chPeakR[i];
      state.ch[i].peakL = m.chPeakL[i];
      state.ch[i].peakR = m.chPeakR[i];
      syncChannelBadgesOnly(i);
      syncBusCollapseDom(i);
    }
    if (m.masterPeakL > dispPeaks.mstL) dispPeaks.mstL = m.masterPeakL;
    if (m.masterPeakR > dispPeaks.mstR) dispPeaks.mstR = m.masterPeakR;
    state.master.peakL = m.masterPeakL;
    state.master.peakR = m.masterPeakR;
    state.master.clip = m.masterClip;
    state.master.bpmRunning = m.bpmRunning;
    state.master.dacEnabled = m.dacEnabled;
    state.master.mute = m.masterMute;
    state.master.mono = m.masterMono;
    state.master.duckActive = Boolean(m.duckActive);
    state.master.bpm = m.bpm;
    if (recWaitingClk && !recActive) {
      const clkStarted = !prevBpmRunning && m.bpmRunning;
      const beatWrapped = m.bpmRunning && prevBeatPhase > 200 && m.beatPhase < 50;
      if (clkStarted || beatWrapped) {
        recWaitingClk = false;
        startAudioRecording();
      }
    }
    prevBpmRunning = m.bpmRunning;
    prevBeatPhase = m.beatPhase;
    state.master.beatPhase = m.beatPhase;
    state.vocCh = m.vocCh;
    state.vocHold = m.vocHold;
    state.vocNotes = m.vocNotes;
    state.tuner = m.tuner || null;
    state.saveDirty = m.saveDirty;
    state.sys.batteryPct = m.batteryPct;
    state.sys.usbRole = m.usbRole;
    state.sys.wifiMode = m.wifiMode;
    state.sys.wifiLink = m.wifiLink;
    state.sys.midiClkOn = m.midiClkOn;
    if (!m.midiClkOn) state.sys.midiClkMode = 0;
    else if (state.sys.midiClkMode === 0) state.sys.midiClkMode = 1;
    state.sys.wifiRssi = m.wifiRssi;
    state.sys.usbInHost = m.usbInHost;
    state.focusedFx = m.focusedFx;
    state.kMode = m.kMode;
    if (m.selectedCh !== state.selectedScope) selectScope(m.selectedCh);
    syncMasterBadgesOnly();
    renderHeaderState();
    if (oldVoc !== state.vocCh) {
      for (let k = 0; k < 4; k++) {
        syncChannelBadgesOnly(k);
        renderChannelVocoder(k);
      }
    } else if (state.vocCh >= 0) {
      updateVocNotesDisplay(state.vocCh);
    }
    updateTunerDisplay();
    return;
  }

  if (pkt.type === PKT_TYPE.BUS_SNAPSHOT) {
    const s = pkt.data;
    if (s.busId === -1) {
      const m = state.master;
      m.mute = s.masterMute;
      m.dacEnabled = s.dacEnabled;
      m.mono = s.masterMono;
      m.fxBypass = Boolean(s.fxBypass);
      m.fadeOut = Boolean(s.fadeOut);
      m.bpmRunning = s.bpmRunning;
      m.vol = s.vol;
      m.trim = s.trim;
      m.pan = s.pan;
      m.lim = s.lim;
      m.songRoot = s.songRoot;
      m.songScale = s.songScale;
      m.bpm = s.bpm;
      if (s.eq) m.eq = s.eq;
      if (s.duck) m.duck = s.duck;
      m.fx = s.fx;
      for (let i = 0; i < 13; i++) {
        if (s.fx[i][0] > 0) lastNonZeroAmt[4][i] = s.fx[i][0];
      }
      state.saveDirty = s.saveDirty;
      state.sys.usbRole = s.usbRole;
      state.sys.pollMode = s.pollMode;
      state.sys.wifiMode = s.wifiMode;
      state.sys.midiClkOn = s.midiClkOn;
      state.sys.midiClkMode = s.midiClkMode ?? (s.midiClkOn ? 1 : 0);
      state.sys.bleEnabled = s.bleEnabled;
      state.sys.bleConnected = Boolean(s.bleConnected);
      state.sys.uiScreen = s.uiScreen ?? 0;
      state.sys.editPage = s.editPage ?? 0;
      if (Array.isArray(s.scenes)) state.scenes = s.scenes;
      if (typeof s.activeScene === 'number') state.activeScene = s.activeScene;
      if (typeof s.sceneGlide === 'number') state.sys.sceneGlide = s.sceneGlide;
      if (typeof s.padLedLevel === 'number') state.sys.padLedLevel = s.padLedLevel;
      if (typeof s.bleIsCentral === 'boolean') state.sys.bleIsCentral = s.bleIsCentral;
      if (typeof s.bleHasLast === 'boolean') state.sys.bleHasLast = s.bleHasLast;
      if (typeof s.bleSelLast === 'boolean') state.sys.bleSelLast = s.bleSelLast;
      if (typeof s.bleCenPhase === 'number') state.sys.bleCenPhase = s.bleCenPhase;
      if (typeof s.blePeerName === 'string') state.sys.blePeerName = s.blePeerName;
      syncMasterStripDom();
      syncFxPillsDom(SCOPE.MASTER);
      renderBusFxCards(SCOPE.MASTER);
      renderHeaderState();
      syncGloModalControls();
      renderSceneBar();
      syncBusCollapseDom(SCOPE.MASTER);
      if (state.vocCh >= 0) renderChannelVocoder(state.vocCh);
      if (recDeckOpen) renderRecDeck();
    } else if (s.busId >= 0 && s.busId < 4) {
      const ch = state.ch[s.busId];
      const wasActive = prevChActive[s.busId];
      ch.active = s.active;
      prevChActive[s.busId] = s.active;
      if (!wasActive && s.active) busManualCollapse[s.busId] = null;
      ch.mute = s.mute;
      ch.solo = s.solo;
      ch.fxBypass = Boolean(s.fxBypass);
      ch.phaseInv = s.phaseInv;
      ch.lowCut = s.lowCut;
      ch.inMode = s.inMode;
      ch.level = s.level;
      ch.pan = s.pan;
      ch.preDb = s.preDb;
      ch.srcChannels = s.srcChannels;
      ch.srcSubframe = s.srcSubframe;
      ch.hubPort = s.hubPort;
      ch.srcRate = s.srcRate;
      ch.name = s.name || '';
      const devKey = s.active ? `${ch.name}|${s.srcChannels}|${s.srcRate}` : '';
      if (devKey !== prevChDevKey[s.busId]) {
        prevChDevKey[s.busId] = devKey;
        recMonoTouched &= ~(1 << (s.busId + 1));
      }
      if (!recMaskTouched && !recActive) syncSmartRecMask();
      ch.voc = s.voc;
      if (s.eq) ch.eq = s.eq;
      ch.fx = s.fx;
      for (let i = 0; i < 16; i++) {
        if (s.fx[i][0] > 0) lastNonZeroAmt[s.busId][i] = s.fx[i][0];
      }
      syncChannelStripDom(s.busId);
      syncFxPillsDom(s.busId);
      renderBusFxCards(s.busId);
      renderChannelVocoder(s.busId);
      syncBusCollapseDom(s.busId);
      if (recDeckOpen) renderRecDeck();
    }
    return;
  }

  if (pkt.type === PKT_TYPE.PARAM_SET) {
    applyRemoteParam(pkt.data);
    return;
  }

  if (pkt.type === PKT_TYPE.SYS_DIAG) {
    state.diag = pkt.data;
    if (typeof pkt.data.boardId === 'number') state.sys.boardId = pkt.data.boardId;
    if (typeof pkt.data.faderBank === 'number') state.sys.faderBank = pkt.data.faderBank;
    renderHeaderState();
    renderSysDiagTable();
    return;
  }

  if (pkt.type === PKT_TYPE.SEND_SNAPSHOT) {
    Object.assign(state.master.send, pkt.data);
    syncMasterStripDom();
    renderSysDiagTable();
    return;
  }

  if (pkt.type === PKT_TYPE.MIDI_SNAPSHOT) {
    const s = pkt.data;
    const mm = state.midi;
    mm.activePort = s.activePort;
    mm.bank = s.bank;
    mm.layerAll = s.layerAll;
    mm.ports[s.port] = {
      connected: s.connected,
      name: s.name,
      armed: s.armed,
      holdOn: s.holdOn,
      ch: s.ch,
      cable: s.cable,
      vel: s.vel,
      oct: s.oct,
      keyMode: s.keyMode,
      clkEn: s.clkEn,
      pgm: s.pgm,
      multiCcIdx: s.multiCcIdx,
      chordMode: s.chordMode || 0,
      arpMode: s.arpMode || 0,
      arpDiv: s.arpDiv ?? 3,
      arpOct: s.arpOct || 0,
      arpGate: s.arpGate ?? 60,
      ccNum: s.ccNum,
      ccVal: s.ccVal,
      ccLbl: s.ccLbl,
    };
    syncMidiTopDot();
    if (midiDeckOpen) renderMidiDeck();
    return;
  }

  if (pkt.type === PKT_TYPE.MIDI_LABEL) {
    const d = pkt.data;
    state.midi.ports[d.port].ccLbl[d.ccIdx] = d.lbl || MIDI_DEF_CC_LBL[d.ccIdx];
    if (midiDeckOpen) renderMidiDeck();
  }
}

function selectScope(scope) {
  state.selectedScope = scope;
  for (let i = 0; i < 4; i++) {
    const row = $(`strip-ch-${i}`);
    if (row) row.classList.toggle('selected', scope === i);
    const cs = $(`cstrip-${i}`);
    if (cs) cs.classList.toggle('selected', scope === i);
  }
  const mstRow = $('strip-master');
  if (mstRow) mstRow.classList.toggle('selected', scope === SCOPE.MASTER);
  const cmst = $('cstrip-m');
  if (cmst) cmst.classList.toggle('selected', scope === SCOPE.MASTER);
  if (typeof drawEqCanvas === 'function') drawEqCanvas(scope);
  if (xyDeckOpen && xyPinnedScope === null && typeof renderXyDeck === 'function') renderXyDeck();
}

function toggleBusCollapse(scope) {
  const bi = busIdx(scope);
  busManualCollapse[bi] = !isBusCollapsed(scope);
  syncBusCollapseDom(scope);
}

function toggleFxCardOpen(scope, fxId) {
  if (scope < 0 && fxId >= 13) return;
  const bi = busIdx(scope);
  const arr = getBusFxArray(scope);
  state.selectedScope = scope;
  state.focusedFx = fxId;
  selectScope(scope);

  if (arr[fxId][0] === 0 && !busShowAllFx[bi]) {
    if (busOpenFx[bi].has(fxId)) busOpenFx[bi].delete(fxId);
    else busOpenFx[bi].add(fxId);
  } else {
    busOpenFx[bi].add(fxId);
  }
  if (scope >= 0 && fxId === 13) {
    const tnOpen = busShowAllFx[bi] || arr[fxId][0] > 0 || busOpenFx[bi].has(fxId);
    state.kMode = tnOpen ? 1 : 0;
  }
  syncFxPillsDom(scope);
  renderBusFxCards(scope);
  transport.sendParam(scope, PARAM_GROUP.ACTION, fxId, P_ACT.FOCUS, state.kMode);
}

function toggleFxBypass(scope, fxId) {
  if (scope < 0 && fxId >= 13) return;
  const arr = getBusFxArray(scope);
  const bi = busIdx(scope);
  const cur = arr[fxId][0];
  if (cur > 0) {
    lastNonZeroAmt[bi][fxId] = cur;
    arr[fxId][0] = 0;
  } else {
    arr[fxId][0] = lastNonZeroAmt[bi][fxId] || 128;
    busOpenFx[bi].add(fxId);
  }
  markDirtyLocal();
  syncFxPillsDom(scope);
  renderBusFxCards(scope);
  syncBusCollapseDom(scope);
  transport.sendParam(scope, PARAM_GROUP.FX, fxId, 0, arr[fxId][0]);
}

function resetFxSlot(scope, fxId) {
  if (scope < 0 && fxId >= 13) return;
  const arr = getBusFxArray(scope);
  arr[fxId] = [...FX_META[fxId].defaults];
  markDirtyLocal();
  syncFxPillsDom(scope);
  renderBusFxCards(scope);
  syncBusCollapseDom(scope);
  transport.sendParam(scope, PARAM_GROUP.ACTION, fxId, P_ACT.RESET_FX, 0);
}

function buildChannelStrips() {
  const host = $('mixer-strips');
  host.innerHTML = '';

  // Master Strip (top, matching FM-1 screen layout)
  const mst = document.createElement('section');
  mst.className = 'bus-strip master-strip' + (state.selectedScope === SCOPE.MASTER ? ' selected' : '');
  mst.id = 'strip-master';
  mst.innerHTML = `
    <div class="bus-collapsed-bar" id="bus-cbar-m">
      <div class="row">
        <span class="collapse-btn">&#9656;</span>
        <span class="bus-name mst-name">MASTER</span>
        <span id="bus-sum-m" class="muted"></span>
      </div>
      <div class="collapsed-right">
        <div class="collapsed-meter">
          <div class="meter-track"><div id="cm-mst-l" class="meter-fill"></div></div>
          <div class="meter-track"><div id="cm-mst-r" class="meter-fill"></div></div>
        </div>
        <button id="cm-mute-m" class="mini-btn mute-btn" title="Mute Master Output">M</button>
        <button class="mini-btn">Expand</button>
      </div>
    </div>
    <div class="bus-body">
      <div class="bus-main-row">
        <div class="bus-id">
          <div class="bus-title-row">
            <div class="bus-name-wrap">
              <button id="bus-col-btn-m" class="collapse-btn" title="Collapse MASTER">&#9662;</button>
              <span class="bus-name mst-name">MASTER</span>
              <span id="mst-duck-pill" class="pill duck-pill hidden" title="Sidechain Ducker actively ducking channels">DUCK</span>
              <span id="mst-send-pill" class="pill hidden" title="USB Audio Send status">TX</span>
              <span id="mst-clip-pill" class="pill clip-pill hidden">CLIP</span>
            </div>
            <div class="bus-hdr-right">
              <button id="mst-rst" class="mini-btn rst-icon-btn" title="Reset Master bus">&#8634;</button>
            </div>
          </div>
          <div class="bus-btn-row">
            <button id="mst-mute" class="mini-btn mute-btn" title="Mute Master Output">Mute</button>
            <button id="mst-mon" class="mini-btn mon-btn" title="Live monitor Master audio in browser">&#127911; Mon</button>
            <button id="mst-dac" class="mini-btn active" title="Toggle 3.5 mm CS4344 DAC output">3.5mm Out [DAC]</button>
            <button id="mst-mono" class="mini-btn" title="Sum Master output to Mono">Mono [MONO]</button>
            <button id="mst-fxbyp" class="mini-btn" title="Bypass all Master FX">FX Byp</button>
            <button id="mst-fade" class="mini-btn" title="Smooth Master Fade Out / In">Fade</button>
          </div>
        </div>

        <div class="bus-fader-col">
          <div class="fader-top">
            <label for="mst-vol">Output [OUT] <b id="mst-vol-val">78%</b></label>
            <div class="fader-wrap">
              <input id="mst-vol" type="range" min="0" max="255" value="200">
              <span class="unity-tick" title="200"></span>
            </div>
            <label for="mst-pan" class="pan-lbl">Balance [BAL] <b id="mst-pan-val">C</b></label>
            <input id="mst-pan" class="pan-slider" type="range" min="-64" max="64" value="0" title="Master Balance (double-click to center)">
          </div>
          <div class="meters-dual">
            <div class="meter-row"><span>L</span><div class="meter-track"><div id="m-mst-l" class="meter-fill"></div><div id="mh-mst-l" class="meter-hold"></div></div></div>
            <div class="meter-row"><span>R</span><div class="meter-track"><div id="m-mst-r" class="meter-fill"></div><div id="mh-mst-r" class="meter-hold"></div></div></div>
          </div>
        </div>

        <div class="bus-in-strip mst-extra">
          <div class="in-cell">
            <label for="mst-trim">Trim [TRM] <b id="mst-trim-val">100%</b></label>
            <input id="mst-trim" type="range" min="0" max="255" value="200">
          </div>
          <div class="in-cell">
            <label for="mst-lim">Limiter [LIM] <b id="mst-lim-val">0%</b></label>
            <input id="mst-lim" type="range" min="0" max="255" value="0">
          </div>
        </div>
      </div>

      <div class="eq-wrap">
        <canvas id="eq-canvas-m" class="eq-canvas" width="600" height="112" title="Drag LO / MD / HI nodes · Double-click node to reset"></canvas>
        <div class="bus-eq-row" id="eq-row-m">
          <div class="in-cell"><label for="eq-lo-m">EQ Low <b id="eq-lo-val-m">0dB</b></label><input id="eq-lo-m" type="range" min="-12" max="12" value="0"></div>
          <div class="in-cell"><label for="eq-md-m">EQ Mid <b id="eq-md-val-m">0dB</b></label><input id="eq-md-m" type="range" min="-12" max="12" value="0"></div>
          <div class="in-cell"><label for="eq-fq-m">Mid Frq <b id="eq-fq-val-m">1.1K</b></label><input id="eq-fq-m" type="range" min="0" max="255" value="128"></div>
          <div class="in-cell"><label for="eq-hi-m">EQ High <b id="eq-hi-val-m">0dB</b></label><input id="eq-hi-m" type="range" min="-12" max="12" value="0"></div>
        </div>
      </div>

      <div class="bus-eq-row duck-row" id="mst-duck-row">
        <div class="in-cell"><label for="dk-src">Sidechain / Ducker</label><select id="dk-src"><option value="0">OFF</option><option value="1">CH1</option><option value="2">CH2</option><option value="3">CH3</option><option value="4">CH4</option><option value="5">CH1 LP</option><option value="6">CH2 LP</option><option value="7">CH3 LP</option><option value="8">CH4 LP</option><option value="9">CH1 Pre</option><option value="10">CH2 Pre</option><option value="11">CH3 Pre</option><option value="12">CH4 Pre</option></select></div>
        <div class="in-cell duck-param"><label for="dk-dep">Depth <b id="dk-dep-val">-12dB</b></label><input id="dk-dep" type="range" min="0" max="255" value="128"></div>
        <div class="in-cell duck-param"><label for="dk-thr">Thresh <b id="dk-thr-val">38%</b></label><input id="dk-thr" type="range" min="0" max="255" value="96"></div>
        <div class="in-cell duck-param"><label for="dk-rel">Release <b id="dk-rel-val">596ms</b></label><input id="dk-rel" type="range" min="0" max="255" value="96"></div>
      </div>

      <div class="bus-eq-row duck-row" id="mst-send-row">
        <div class="in-cell"><label for="snd-dst">USB Audio Send</label><select id="snd-dst"><option value="0">OFF</option><option value="1">P1</option><option value="2">P2</option><option value="3">P3</option><option value="4">P4</option></select></div>
        <div class="in-cell duck-param"><label for="snd-src">Source</label><select id="snd-src"><option value="0">CH1</option><option value="1">CH2</option><option value="2">CH3</option><option value="3">CH4</option><option value="4">MST (Mix-Minus)</option></select></div>
        <div class="in-cell duck-param"><label for="snd-tap">Tap</label><select id="snd-tap"><option value="0">PRE</option><option value="1">POST</option></select></div>
        <div class="in-cell duck-param"><label for="snd-lvl">Level <b id="snd-lvl-val">100%</b></label><input id="snd-lvl" type="range" min="0" max="255" value="200"></div>
      </div>

      <div class="bus-fx-section" id="fx-sec-m">
        <div class="bus-fx-toolbar">
          <div class="row">
            <span class="bus-fx-lbl">Master Effects</span>
            <span id="fx-cnt-m" class="pill">0 active</span>
            <span id="fx-byp-pill-m" class="pill warn hidden">BYPASSED</span>
          </div>
          <div class="row">
            <button id="fx-all-m" class="mini-btn">All 13</button>
            <button id="fx-rst-m" class="mini-btn">Reset FX</button>
          </div>
        </div>
        <div class="fx-chain-row" id="fx-chain-m"></div>
        <div class="bus-fx-row hidden" id="fx-row-mst"></div>
        <div class="bus-fx-cards" id="fx-cards-m"></div>
      </div>
    </div>
  `;
  mst.addEventListener('pointerdown', (e) => {
    if (!e.target.closest('button,input,select,.fx-pill,.bus-collapsed-bar')) selectScope(SCOPE.MASTER);
  });
  host.appendChild(mst);
  $('bus-cbar-m').onclick = () => toggleBusCollapse(SCOPE.MASTER);
  $('bus-col-btn-m').onclick = () => toggleBusCollapse(SCOPE.MASTER);
  buildFxPills(SCOPE.MASTER, 13);
  wireMasterControls();
  syncMasterStripDom();
  renderBusFxCards(SCOPE.MASTER);

  for (let i = 0; i < 4; i++) {
    const el = document.createElement('section');
    el.className = 'bus-strip ch-strip' + (state.selectedScope === i ? ' selected' : '');
    el.id = `strip-ch-${i}`;
    el.innerHTML = `
      <div class="bus-collapsed-bar" id="bus-cbar-${i}">
        <div class="row">
          <span class="collapse-btn">&#9656;</span>
          <span class="bus-name">CH${i + 1}</span>
          <span id="ch-dev-col-${i}" class="ch-dev-name hidden"></span>
          <span id="ch-src-col-${i}" class="src-icon empty"></span>
          <span id="bus-sum-${i}" class="muted"></span>
        </div>
        <div class="collapsed-right">
          <div class="collapsed-meter">
            <div class="meter-track"><div id="cm-ch-${i}-l" class="meter-fill"></div></div>
            <div class="meter-track"><div id="cm-ch-${i}-r" class="meter-fill"></div></div>
          </div>
          <button id="cm-mute-${i}" class="mini-btn mute-btn" title="Mute CH${i + 1}">M</button>
          <button id="cm-solo-${i}" class="mini-btn solo-btn" title="Solo CH${i + 1}">S</button>
          <button class="mini-btn">Expand</button>
        </div>
      </div>
      <div class="bus-body">
        <div class="bus-main-row">
          <div class="bus-id">
            <div class="bus-title-row">
              <div class="bus-name-wrap">
                <button id="bus-col-btn-${i}" class="collapse-btn" title="Collapse CH${i + 1}">&#9662;</button>
                <span class="bus-name">CH${i + 1}</span>
                <span id="ch-dev-${i}" class="ch-dev-name hidden"></span>
                <span id="ch-clip-${i}" class="pill clip-pill hidden">CLIP</span>
              </div>
              <div class="bus-hdr-right">
                <span id="ch-src-${i}" class="src-icon empty"></span>
                <button id="ch-rst-${i}" class="mini-btn rst-icon-btn" title="Reset CH${i + 1}">&#8634;</button>
              </div>
            </div>
            <div class="bus-btn-row">
              <button id="ch-mute-${i}" class="mini-btn mute-btn" title="Mute CH${i + 1}">Mute</button>
              <button id="ch-solo-${i}" class="mini-btn solo-btn" title="Solo CH${i + 1}">Solo</button>
              <button id="ch-mon-${i}" class="mini-btn mon-btn" title="Live monitor CH${i + 1} audio in browser">&#127911; Mon</button>
              <button id="ch-voc-${i}" class="mini-btn voc-btn" title="Vocoder [VOC] on CH${i + 1}">Vocoder</button>
              <button id="ch-fxbyp-${i}" class="mini-btn" title="Bypass creative FX on CH${i + 1}">FX Byp</button>
            </div>
          </div>

          <div class="bus-fader-col">
            <div class="fader-top">
              <label for="ch-lvl-${i}">Volume [VOL] <b id="ch-lvl-val-${i}">100%</b></label>
              <div class="fader-wrap">
                <input id="ch-lvl-${i}" type="range" min="0" max="255" value="200" title="Channel Volume (200 = 0 dB)">
                <span class="unity-tick" title="0 dB Unity (200)"></span>
              </div>
              <label for="ch-pan-${i}" class="pan-lbl">Pan [PAN] <b id="ch-pan-val-${i}">C</b></label>
              <input id="ch-pan-${i}" class="pan-slider" type="range" min="-64" max="64" value="0" title="Pan (double-click to center)">
            </div>
            <div class="meters-dual">
              <div class="meter-row"><span>L</span><div class="meter-track"><div id="m-ch-${i}-l" class="meter-fill"></div><div id="mh-ch-${i}-l" class="meter-hold"></div></div></div>
              <div class="meter-row"><span>R</span><div class="meter-track"><div id="m-ch-${i}-r" class="meter-fill"></div><div id="mh-ch-${i}-r" class="meter-hold"></div></div></div>
            </div>
          </div>

          <div class="bus-in-strip">
            <div class="in-cell">
              <label for="ch-pre-${i}">Pre-Gain [PRE] <b id="ch-pre-val-${i}">0dB</b></label>
              <input id="ch-pre-${i}" type="range" min="-12" max="18" value="0">
            </div>
            <div class="in-btns">
              <button id="ch-inmode-${i}" class="chip-btn" title="Input Stereo/L/R/Mono routing">Input [IN]: ST</button>
              <button id="ch-phase-${i}" class="chip-btn" title="Invert input polarity">Phase [PHS]: NRM</button>
              <button id="ch-lc-${i}" class="chip-btn" title="Input High-Pass Low-Cut">Low-Cut [LC]: OFF</button>
              <button id="ch-keyovr-${i}" class="chip-btn" title="Key link: GLB follows Song Key, CH overrides">Key Link [KEY]: GLB</button>
              <select id="ch-root-${i}" class="in-sel hidden" title="Channel Root Key"></select>
              <select id="ch-scale-${i}" class="in-sel hidden" title="Channel Scale"></select>
              <select id="ch-rng-${i}" class="in-sel" title="Vocal Pitch / Vocoder Octave Range">
                <option value="-1">Rng: BAS</option>
                <option value="0" selected>Rng: ALT</option>
                <option value="1">Rng: SOP</option>
              </select>
            </div>
          </div>
        </div>

        <div id="voc-slot-${i}" class="bus-voc-slot hidden"></div>

        <div class="eq-wrap">
          <canvas id="eq-canvas-${i}" class="eq-canvas" width="600" height="112" title="Drag LO / MD / HI nodes · Double-click node to reset"></canvas>
          <div class="bus-eq-row" id="eq-row-${i}">
            <div class="in-cell"><label for="eq-lo-${i}">EQ Low <b id="eq-lo-val-${i}">0dB</b></label><input id="eq-lo-${i}" type="range" min="-12" max="12" value="0"></div>
            <div class="in-cell"><label for="eq-md-${i}">EQ Mid <b id="eq-md-val-${i}">0dB</b></label><input id="eq-md-${i}" type="range" min="-12" max="12" value="0"></div>
            <div class="in-cell"><label for="eq-fq-${i}">Mid Frq <b id="eq-fq-val-${i}">1.1K</b></label><input id="eq-fq-${i}" type="range" min="0" max="255" value="128"></div>
            <div class="in-cell"><label for="eq-hi-${i}">EQ High <b id="eq-hi-val-${i}">0dB</b></label><input id="eq-hi-${i}" type="range" min="-12" max="12" value="0"></div>
          </div>
        </div>

        <div class="bus-fx-section" id="fx-sec-${i}">
          <div class="bus-fx-toolbar">
            <div class="row">
              <span class="bus-fx-lbl">Channel Effects</span>
              <span id="fx-cnt-${i}" class="pill">0 active</span>
              <span id="fx-byp-pill-${i}" class="pill warn hidden">BYPASSED</span>
            </div>
            <div class="row">
              <select id="ch-recipe-${i}" class="recipe-sel" title="Apply 1-click channel recipe"><option value="">Recipes...</option>${CH_RECIPES.map((r) => `<option value="${r.id}">${r.label}</option>`).join('')}</select>
              <button id="fx-all-${i}" class="mini-btn">All 16</button>
              <button id="fx-rst-${i}" class="mini-btn">Reset FX</button>
            </div>
          </div>
          <div class="fx-chain-row" id="fx-chain-${i}"></div>
          <div class="bus-fx-row hidden" id="fx-row-${i}"></div>
          <div class="bus-fx-cards" id="fx-cards-${i}"></div>
        </div>
      </div>
    `;

    el.addEventListener('pointerdown', (e) => {
      if (!e.target.closest('button,input,select,.fx-pill,.bus-collapsed-bar')) selectScope(i);
    });
    host.appendChild(el);
    $(`bus-cbar-${i}`).onclick = () => toggleBusCollapse(i);
    $(`bus-col-btn-${i}`).onclick = () => toggleBusCollapse(i);
    $(`cm-mute-${i}`).onclick = (e) => { e.stopPropagation(); $(`ch-mute-${i}`)?.click(); };
    $(`cm-solo-${i}`).onclick = (e) => { e.stopPropagation(); $(`ch-solo-${i}`)?.click(); };
    buildFxPills(i, 16);
    wireChannelControls(i);
    syncChannelStripDom(i);
    renderBusFxCards(i);
  }
  $('cm-mute-m').onclick = (e) => { e.stopPropagation(); $('mst-mute')?.click(); };
  $('mst-mon')?.addEventListener('click', () => toggleMonitor(0));
  for (let i = 0; i < 4; i++) {
    $(`ch-mon-${i}`)?.addEventListener('click', () => toggleMonitor(i + 1));
  }
  syncMonitorButtons();

  meterDom = {
    ch: Array.from({ length: 4 }, (_, i) => ({
      fillL: $(`m-ch-${i}-l`),
      fillR: $(`m-ch-${i}-r`),
      holdL: $(`mh-ch-${i}-l`),
      holdR: $(`mh-ch-${i}-r`),
      cFillL: $(`cm-ch-${i}-l`),
      cFillR: $(`cm-ch-${i}-r`),
      clip: $(`ch-clip-${i}`),
    })),
    mst: {
      fillL: $('m-mst-l'),
      fillR: $('m-mst-r'),
      holdL: $('mh-mst-l'),
      holdR: $('mh-mst-r'),
      cFillL: $('cm-mst-l'),
      cFillR: $('cm-mst-r'),
    },
    modalGlo: $('modal-glo'),
  };

  buildConsoleDeck();
  wireEqCanvases();
  renderSceneBar();
  syncAllBusCollapse();
}

// ---- Draggable 3-Band EQ Canvas (with live AnalyserNode FFT backdrop) ----
const EQ_LOG_MIN = Math.log10(20);
const EQ_LOG_MAX = Math.log10(20000);
function freqToX(f, w) { return ((Math.log10(Math.max(20, Math.min(20000, f))) - EQ_LOG_MIN) / (EQ_LOG_MAX - EQ_LOG_MIN)) * w; }
function xToFreq(x, w) { return Math.pow(10, EQ_LOG_MIN + Math.max(0, Math.min(1, x / Math.max(1, w))) * (EQ_LOG_MAX - EQ_LOG_MIN)); }
function eqFrqByteToHz(b) { return 250 * Math.pow(16, Math.max(0, Math.min(255, b)) / 255); }
function hzToEqFrqByte(hz) { return Math.max(0, Math.min(255, Math.round((Math.log(Math.max(250, Math.min(4000, hz)) / 250) / Math.log(16)) * 255))); }
function eqMagDb(eq, f) {
  const wl = 1 / (1 + Math.pow(f / 160, 2));
  const wh = 1 / (1 + Math.pow(3500 / f, 2));
  const mc = eqFrqByteToHz(eq.frq);
  const oct = Math.log2(f / mc);
  const wm = Math.exp(-oct * oct * 1.8);
  return Math.max(-15, Math.min(15, eq.low * wl + eq.mid * wm + eq.hi * wh));
}

function drawEqCanvas(scope) {
  const cv = $(`eq-canvas-${busPrefix(scope)}`);
  if (!cv) return;
  const ctx = cv.getContext('2d');
  if (!ctx) return;
  const r = cv.getBoundingClientRect ? cv.getBoundingClientRect() : { width: 0, height: 0 };
  let w = 600, h = 112;
  if (r.width >= 16 && r.height >= 16) {
    const dpr = Math.min(2, (typeof window !== 'undefined' && window.devicePixelRatio) || 1);
    const bw = Math.round(r.width * dpr);
    const bh = Math.round(r.height * dpr);
    if (cv.width !== bw) cv.width = bw;
    if (cv.height !== bh) cv.height = bh;
    if (ctx.setTransform) ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    w = r.width;
    h = r.height;
  }
  const padY = 12, midY = h / 2, span = midY - padY;
  const eq = scope < 0 ? state.master.eq : state.ch[scope].eq;
  const dbY = (db) => midY - (db / 12) * span;

  ctx.clearRect(0, 0, w, h);
  ctx.fillStyle = '#070d12';
  ctx.fillRect(0, 0, w, h);

  // Subtle log frequency grid
  ctx.strokeStyle = '#132628';
  ctx.lineWidth = 1;
  ctx.fillStyle = '#4e7378';
  ctx.font = '10px monospace';
  for (const f of [50, 100, 250, 500, 1000, 2000, 4000, 8000, 16000]) {
    const x = Math.round(freqToX(f, w)) + 0.5;
    ctx.beginPath(); ctx.moveTo(x, 0); ctx.lineTo(x, h); ctx.stroke();
    const lbl = f >= 1000 ? `${f / 1000}k` : String(f);
    ctx.fillText(lbl, (x + 24 > w) ? (x - 22) : (x + 3), h - 4);
  }
  ctx.strokeStyle = '#1e3a3d';
  ctx.beginPath(); ctx.moveTo(0, midY + 0.5); ctx.lineTo(w, midY + 0.5); ctx.stroke();
  for (const db of [-12, -6, 6, 12]) {
    const y = Math.round(dbY(db)) + 0.5;
    ctx.strokeStyle = '#112224';
    ctx.beginPath(); ctx.moveTo(0, y); ctx.lineTo(w, y); ctx.stroke();
  }

  // Live Web Audio FFT backdrop when monitoring this bus
  const targetBit = scope < 0 ? 0 : scope + 1;
  const bins = (monBit === targetBit) ? audioMon.getSpectrum() : null;
  if (bins && bins.length > 0) {
    const sr = audioMon.sampleRate || 44100;
    ctx.beginPath();
    ctx.moveTo(0, h);
    for (let i = 1; i < bins.length; i++) {
      const f = (i * sr) / (bins.length * 2);
      if (f < 20 || f > 20000) continue;
      const x = freqToX(f, w);
      const y = h - (bins[i] / 255) * (h - 6);
      ctx.lineTo(x, y);
    }
    ctx.lineTo(w, h);
    ctx.closePath();
    ctx.fillStyle = 'rgba(56,232,184,0.13)';
    ctx.fill();
  }

  // Response curve
  ctx.beginPath();
  for (let x = 0; x <= w; x += 4) {
    const y = dbY(eqMagDb(eq, xToFreq(x, w)));
    if (x === 0) ctx.moveTo(x, y);
    else ctx.lineTo(x, y);
  }
  ctx.strokeStyle = (eq.low || eq.mid || eq.hi) ? '#38e8b8' : '#4a7a78';
  ctx.lineWidth = 2;
  ctx.stroke();

  // Fill to 0 dB
  ctx.lineTo(w, midY);
  ctx.lineTo(0, midY);
  ctx.closePath();
  ctx.fillStyle = 'rgba(56,232,184,0.12)';
  ctx.fill();

  // 3 draggable nodes: LO (120 Hz), MD (eq.frq), HI (4500 Hz)
  const nodes = [
    { lbl: 'L', x: freqToX(120, w), y: dbY(eq.low), col: eq.low > 0 ? '#38e8b8' : (eq.low < 0 ? '#38bdf8' : '#9bb6b1') },
    { lbl: 'M', x: freqToX(eqFrqByteToHz(eq.frq), w), y: dbY(eq.mid), col: eq.mid > 0 ? '#38e8b8' : (eq.mid < 0 ? '#38bdf8' : '#ffb400') },
    { lbl: 'H', x: freqToX(4500, w), y: dbY(eq.hi), col: eq.hi > 0 ? '#38e8b8' : (eq.hi < 0 ? '#38bdf8' : '#9bb6b1') },
  ];
  for (const n of nodes) {
    ctx.beginPath();
    ctx.arc(n.x, n.y, 7, 0, Math.PI * 2);
    ctx.fillStyle = '#0a141a';
    ctx.fill();
    ctx.lineWidth = 2;
    ctx.strokeStyle = n.col;
    ctx.stroke();
    ctx.fillStyle = '#fff';
    ctx.font = 'bold 9px monospace';
    ctx.textAlign = 'center';
    ctx.textBaseline = 'middle';
    ctx.fillText(n.lbl, n.x, n.y);
  }
  ctx.textAlign = 'left';
  ctx.textBaseline = 'alphabetic';
}

function wireEqCanvases() {
  for (const scope of [SCOPE.MASTER, 0, 1, 2, 3]) {
    const cv = $(`eq-canvas-${busPrefix(scope)}`);
    if (!cv) continue;
    let dragBand = null;
    const getPt = (e) => {
      const r = cv.getBoundingClientRect();
      return { x: e.clientX - r.left, y: e.clientY - r.top, w: Math.max(1, r.width), h: Math.max(1, r.height) };
    };
    const eqObj = () => (scope < 0 ? state.master.eq : state.ch[scope].eq);
    const applyBand = (band, pt, fin) => {
      const eq = eqObj();
      const midY = pt.h / 2, span = midY - 12;
      const db = Math.max(-12, Math.min(12, Math.round(((midY - pt.y) / span) * 12)));
      if (band === 'L') {
        eq.low = db;
        sendParamThrottled(`eq-lo-${scope}`, scope, PARAM_GROUP.EQ, 0, P_EQ.LOW, db, fin);
      } else if (band === 'H') {
        eq.hi = db;
        sendParamThrottled(`eq-hi-${scope}`, scope, PARAM_GROUP.EQ, 0, P_EQ.HI, db, fin);
      } else if (band === 'M') {
        const fq = hzToEqFrqByte(xToFreq(pt.x, pt.w));
        eq.mid = db; eq.frq = fq;
        sendParamThrottled(`eq-md-${scope}`, scope, PARAM_GROUP.EQ, 0, P_EQ.MID, db, fin);
        sendParamThrottled(`eq-fq-${scope}`, scope, PARAM_GROUP.EQ, 0, P_EQ.FRQ, fq, fin);
      }
      markDirtyLocal();
      if (scope < 0) syncMasterStripDom(); else syncChannelStripDom(scope);
    };
    cv.addEventListener('pointerdown', (e) => {
      const pt = getPt(e);
      const eq = eqObj();
      const midY = pt.h / 2, span = midY - 12;
      const pts = [
        ['L', freqToX(120, pt.w), midY - (eq.low / 12) * span],
        ['M', freqToX(eqFrqByteToHz(eq.frq), pt.w), midY - (eq.mid / 12) * span],
        ['H', freqToX(4500, pt.w), midY - (eq.hi / 12) * span],
      ];
      pts.sort((a, b) => Math.hypot(a[1] - pt.x, a[2] - pt.y) - Math.hypot(b[1] - pt.x, b[2] - pt.y));
      dragBand = pts[0][0];
      pushUndoSnapshot();
      cv.setPointerCapture(e.pointerId);
      applyBand(dragBand, pt, false);
    });
    cv.addEventListener('pointermove', (e) => {
      if (!dragBand) return;
      applyBand(dragBand, getPt(e), false);
    });
    const end = (e) => {
      if (!dragBand) return;
      applyBand(dragBand, getPt(e), true);
      dragBand = null;
    };
    cv.addEventListener('pointerup', end);
    cv.addEventListener('pointercancel', end);
    cv.addEventListener('dblclick', (e) => {
      const pt = getPt(e);
      const eq = eqObj();
      const dL = Math.abs(pt.x - freqToX(120, pt.w));
      const dM = Math.abs(pt.x - freqToX(eqFrqByteToHz(eq.frq), pt.w));
      const dH = Math.abs(pt.x - freqToX(4500, pt.w));
      pushUndoSnapshot();
      if (dL <= dM && dL <= dH) {
        eq.low = 0; transport.sendParam(scope, PARAM_GROUP.EQ, 0, P_EQ.LOW, 0);
      } else if (dH <= dM) {
        eq.hi = 0; transport.sendParam(scope, PARAM_GROUP.EQ, 0, P_EQ.HI, 0);
      } else {
        eq.mid = 0; eq.frq = 128;
        transport.sendParam(scope, PARAM_GROUP.EQ, 0, P_EQ.MID, 0);
        transport.sendParam(scope, PARAM_GROUP.EQ, 0, P_EQ.FRQ, 128);
      }
      markDirtyLocal();
      if (scope < 0) syncMasterStripDom(); else syncChannelStripDom(scope);
    });
    drawEqCanvas(scope);
  }
  window.addEventListener('resize', () => {
    for (const sc of [SCOPE.MASTER, 0, 1, 2, 3]) drawEqCanvas(sc);
    if (xyDeckOpen && drawXyCanvasFn) drawXyCanvasFn();
  });
}

// ---- Undo/Redo, A/B Compare & Hardware/Browser Scene Bar ----
const undoStack = [];
const redoStack = [];
let lastUndoPushMs = 0;
let abSlot = null;
let abActive = false;
let sceneStoreMode = false;
let brScenes = (() => {
  try {
    const raw = JSON.parse(localStorage.getItem('sum1_br_scenes') || 'null');
    if (Array.isArray(raw) && raw.length === 6) {
      return raw.map((b, i) => ({
        name: (!b?.data && b?.name === `B${i + 1}`) ? String(i + 1) : (b?.name || String(i + 1)),
        data: b?.data || null,
      }));
    }
  } catch { }
  return Array.from({ length: 6 }, (_, i) => ({ name: String(i + 1), data: null }));
})();

function saveBrScenes() { try { localStorage.setItem('sum1_br_scenes', JSON.stringify(brScenes)); } catch { } }
function captureMixSnapshot() {
  return JSON.parse(JSON.stringify({
    master: {
      trim: state.master.trim, pan: state.master.pan, mute: state.master.mute,
      lim: state.master.lim, mono: state.master.mono, fxBypass: state.master.fxBypass,
      songRoot: state.master.songRoot, songScale: state.master.songScale,
      eq: state.master.eq, duck: state.master.duck,
      send: { dst: state.master.send.dst, src: state.master.send.src, tap: state.master.send.tap, level: state.master.send.level },
      fx: state.master.fx,
    },
    ch: state.ch.map((c) => ({
      level: c.level, pan: c.pan, mute: c.mute, solo: c.solo, fxBypass: c.fxBypass,
      preDb: c.preDb, inMode: c.inMode, phaseInv: c.phaseInv, lowCut: c.lowCut,
      eq: c.eq, fx: c.fx,
    })),
  }));
}

function applyMixSnapshot(snap, send = true) {
  if (!snap || !snap.master || !Array.isArray(snap.ch)) return;
  const sm = snap.master, m = state.master;
  Object.assign(m, {
    trim: sm.trim ?? m.trim, pan: sm.pan ?? m.pan, mute: Boolean(sm.mute),
    lim: sm.lim ?? m.lim, mono: Boolean(sm.mono), fxBypass: Boolean(sm.fxBypass),
    songRoot: sm.songRoot ?? m.songRoot, songScale: sm.songScale ?? m.songScale,
    eq: sm.eq ? { ...sm.eq } : m.eq, duck: sm.duck ? { ...sm.duck } : m.duck,
    fx: sm.fx ? sm.fx.map((r) => [...r]) : m.fx,
  });
  if (sm.send) {
    Object.assign(m.send, {
      dst: sm.send.dst ?? m.send.dst,
      src: sm.send.src ?? m.send.src,
      tap: sm.send.tap ?? m.send.tap,
      level: sm.send.level ?? m.send.level,
    });
  }
  if (send) {
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.SEND, 0, P_SEND.DST, m.send.dst);
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.SEND, 0, P_SEND.SRC, m.send.src);
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.SEND, 0, P_SEND.TAP, m.send.tap);
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.SEND, 0, P_SEND.LEVEL, m.send.level);
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.MST_TRIM, m.trim);
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.PAN, m.pan);
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.MUTE, m.mute ? 1 : 0);
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.MST_LIM, m.lim);
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.MST_MONO, m.mono ? 1 : 0);
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.FX_BYP, m.fxBypass ? 1 : 0);
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.MST_ROOT, m.songRoot);
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.MST_SCALE, m.songScale);
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.EQ, 0, P_EQ.LOW, m.eq.low);
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.EQ, 0, P_EQ.MID, m.eq.mid);
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.EQ, 0, P_EQ.FRQ, m.eq.frq);
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.EQ, 0, P_EQ.HI, m.eq.hi);
    m.fx.forEach((row, f) => row.forEach((v, p) => transport.sendParam(SCOPE.MASTER, PARAM_GROUP.FX, f, p, v)));
  }
  for (let i = 0; i < 4; i++) {
    const sc = snap.ch[i]; if (!sc) continue;
    const c = state.ch[i];
    Object.assign(c, {
      level: sc.level ?? c.level, pan: sc.pan ?? c.pan, mute: Boolean(sc.mute), solo: Boolean(sc.solo),
      fxBypass: Boolean(sc.fxBypass), preDb: sc.preDb ?? c.preDb, inMode: sc.inMode ?? c.inMode,
      phaseInv: Boolean(sc.phaseInv), lowCut: sc.lowCut ?? c.lowCut,
      eq: sc.eq ? { ...sc.eq } : c.eq, fx: sc.fx ? sc.fx.map((r) => [...r]) : c.fx,
    });
    if (send) {
      transport.sendParam(i, PARAM_GROUP.STRIP, 0, P_STRIP.LEVEL, c.level);
      transport.sendParam(i, PARAM_GROUP.STRIP, 0, P_STRIP.PAN, c.pan);
      transport.sendParam(i, PARAM_GROUP.STRIP, 0, P_STRIP.MUTE, c.mute ? 1 : 0);
      transport.sendParam(i, PARAM_GROUP.STRIP, 0, P_STRIP.SOLO, c.solo ? 1 : 0);
      transport.sendParam(i, PARAM_GROUP.STRIP, 0, P_STRIP.FX_BYP, c.fxBypass ? 1 : 0);
      transport.sendParam(i, PARAM_GROUP.EQ, 0, P_EQ.LOW, c.eq.low);
      transport.sendParam(i, PARAM_GROUP.EQ, 0, P_EQ.MID, c.eq.mid);
      transport.sendParam(i, PARAM_GROUP.EQ, 0, P_EQ.FRQ, c.eq.frq);
      transport.sendParam(i, PARAM_GROUP.EQ, 0, P_EQ.HI, c.eq.hi);
      c.fx.forEach((row, f) => row.forEach((v, p) => transport.sendParam(i, PARAM_GROUP.FX, f, p, v)));
    }
    syncChannelStripDom(i); syncFxPillsDom(i); renderBusFxCards(i);
  }
  syncMasterStripDom(); syncFxPillsDom(SCOPE.MASTER); renderBusFxCards(SCOPE.MASTER); renderHeaderState();
  markDirtyLocal();
}

function pushUndoSnapshot() {
  const now = Date.now();
  if (now - lastUndoPushMs < 350) return;
  lastUndoPushMs = now;
  undoStack.push(captureMixSnapshot());
  if (undoStack.length > 30) undoStack.shift();
  redoStack.length = 0;
  renderSceneBar();
}

function doUndo() {
  if (!undoStack.length) return;
  redoStack.push(captureMixSnapshot());
  applyMixSnapshot(undoStack.pop(), true);
  renderSceneBar();
  showToast('Undo');
}

function doRedo() {
  if (!redoStack.length) return;
  undoStack.push(captureMixSnapshot());
  applyMixSnapshot(redoStack.pop(), true);
  renderSceneBar();
  showToast('Redo');
}

function renderSceneBar() {
  const bar = $('scene-bar');
  if (!bar) return;
  const scs = state.scenes || [{ valid: false }, { valid: false }];
  bar.classList.toggle('sc-store-mode', sceneStoreMode);
  const hwHtml = [0, 1].map((s) => {
    const v = Boolean(scs[s]?.valid);
    const act = state.activeScene === s;
    const tip = sceneStoreMode
      ? `Click to overwrite Device Scene ${s + 1} with current mix`
      : (v ? `Recall Device Scene ${s + 1} (stored in SUM-1 flash) · Shift+Click or hold: overwrite` : `Device Scene ${s + 1} is empty — click Store to save`);
    const clr = (sceneStoreMode && v) ? `<button class="sc-clr-x" id="hw-sc-clr-${s}" title="Clear Device Scene ${s + 1}">&times;</button>` : '';
    return `<span class="sc-slot-wrap"><button class="sc-btn sc-slot${v ? ' saved' : ' empty'}${act ? ' active' : ''}" id="hw-sc-${s}" title="${tip}">Scene ${s + 1}</button>${clr}</span>`;
  }).join('');
  const brHtml = brScenes.map((b, i) => {
    const v = Boolean(b.data);
    const lbl = escHtml(b.name || String(i + 1));
    const tip = sceneStoreMode
      ? `Click to overwrite Browser Snapshot ${lbl} with current mix`
      : (v ? `Recall Browser Snapshot ${lbl} (saved in this browser) · Shift+Click: overwrite · Dbl-click: rename` : `Browser Snapshot ${lbl} is empty — click Store to save · Dbl-click: rename`);
    const clr = (sceneStoreMode && v) ? `<button class="sc-clr-x" id="br-sc-clr-${i}" title="Clear Browser Snapshot ${lbl}">&times;</button>` : '';
    return `<span class="sc-slot-wrap"><button class="sc-btn sc-slot${v ? ' br-saved' : ' empty'}" id="br-sc-${i}" title="${tip}">${lbl}</button>${clr}</span>`;
  }).join('');
  const abLbl = abSlot ? (abActive ? 'Compare: B' : 'Compare: A') : 'Compare A/B';
  const abClr = abSlot ? `<button class="sc-clr-x" id="btn-ab-clr" title="Clear A/B baseline">&times;</button>` : '';
  bar.innerHTML = `
    <div class="sc-grp sc-grp-hw" title="Saved inside SUM-1 flash — synced with black keys 9–10 / PATCH+P9–10">
      <span class="grp-lbl">Device Scenes</span>
      ${hwHtml}
    </div>
    <div class="sc-grp sc-grp-br" title="Saved locally in this browser (up to 6 quick recall snapshots)">
      <span class="grp-lbl">Browser Snapshots</span>
      ${brHtml}
    </div>
    <button class="sc-store-btn${sceneStoreMode ? ' active' : ''}" id="btn-sc-store" title="Arm Store mode, then click any Scene or Snapshot slot to save the current mix (Esc cancels)">${sceneStoreMode ? 'Store: Pick slot\u2026 (Cancel)' : 'Store'}</button>
    <div class="sc-grp sc-grp-util">
      <span class="sc-slot-wrap"><button class="sc-btn${abActive ? ' ab-on' : ''}" id="btn-ab" title="${abSlot ? 'Toggle between mix A and mix B' : 'Capture current mix as baseline A to compare tweaks'}">${abLbl}</button>${abClr}</span>
      <button class="sc-btn" id="btn-undo" ${undoStack.length ? '' : 'disabled'} title="Undo last change [Ctrl+Z]">&#8630; Undo</button>
      <button class="sc-btn" id="btn-redo" ${redoStack.length ? '' : 'disabled'} title="Redo change [Ctrl+Y]">&#8631; Redo</button>
    </div>
  `;
  $('btn-sc-store').onclick = () => {
    sceneStoreMode = !sceneStoreMode;
    renderSceneBar();
  };
  [0, 1].forEach((s) => {
    const btn = $(`hw-sc-${s}`);
    if (!btn) return;
    let holdT = null, held = false;
    btn.addEventListener('pointerdown', () => {
      held = false;
      holdT = setTimeout(() => {
        held = true;
        sceneStoreMode = false;
        pushUndoSnapshot();
        transport.sendParam(SCOPE.MASTER, PARAM_GROUP.ACTION, s, P_ACT.SCENE, 1);
        renderSceneBar();
        showToast(`Saved to Device Scene ${s + 1}`);
      }, 500);
    });
    const clrT = () => { clearTimeout(holdT); holdT = null; };
    btn.addEventListener('pointerup', clrT);
    btn.addEventListener('pointerleave', clrT);
    btn.onclick = (e) => {
      if (held) { held = false; return; }
      if (e.altKey) {
        sceneStoreMode = false;
        transport.sendParam(SCOPE.MASTER, PARAM_GROUP.ACTION, s, P_ACT.SCENE, 2);
        renderSceneBar();
        showToast(`Cleared Device Scene ${s + 1}`);
      } else if (sceneStoreMode || e.shiftKey) {
        sceneStoreMode = false;
        pushUndoSnapshot();
        transport.sendParam(SCOPE.MASTER, PARAM_GROUP.ACTION, s, P_ACT.SCENE, 1);
        renderSceneBar();
        showToast(`Saved to Device Scene ${s + 1}`);
      } else if (scs[s]?.valid) {
        pushUndoSnapshot();
        transport.sendParam(SCOPE.MASTER, PARAM_GROUP.ACTION, s, P_ACT.SCENE, 0);
        showToast(`Recalled Device Scene ${s + 1}`);
      } else {
        showToast(`Scene ${s + 1} is empty — click Store to save`);
      }
    };
    const clrBtn = $(`hw-sc-clr-${s}`);
    if (clrBtn) {
      clrBtn.onclick = (e) => {
        e.stopPropagation();
        sceneStoreMode = false;
        transport.sendParam(SCOPE.MASTER, PARAM_GROUP.ACTION, s, P_ACT.SCENE, 2);
        renderSceneBar();
        showToast(`Cleared Device Scene ${s + 1}`);
      };
    }
  });
  brScenes.forEach((b, i) => {
    const btn = $(`br-sc-${i}`);
    if (!btn) return;
    btn.onclick = (e) => {
      if (sceneStoreMode || e.shiftKey) {
        sceneStoreMode = false;
        b.data = captureMixSnapshot();
        saveBrScenes();
        renderSceneBar();
        showToast(`Saved Snapshot ${b.name}`);
      } else if (b.data) {
        pushUndoSnapshot();
        applyMixSnapshot(b.data, true);
        showToast(`Recalled Snapshot ${b.name}`);
      } else {
        showToast(`Snapshot ${b.name} is empty — click Store to save`);
      }
    };
    btn.ondblclick = (e) => {
      e.preventDefault();
      const nm = window.prompt('Rename browser snapshot:', b.name);
      if (nm === null) return;
      b.name = nm.trim().slice(0, 12) || String(i + 1);
      saveBrScenes();
      renderSceneBar();
    };
    const clrBtn = $(`br-sc-clr-${i}`);
    if (clrBtn) {
      clrBtn.onclick = (e) => {
        e.stopPropagation();
        b.data = null;
        if (b.name === `B${i + 1}`) b.name = String(i + 1);
        saveBrScenes();
        sceneStoreMode = false;
        renderSceneBar();
        showToast(`Cleared Snapshot ${b.name}`);
      };
    }
  });
  $('btn-ab').onclick = () => {
    const cur = captureMixSnapshot();
    if (!abSlot) {
      abSlot = cur; abActive = false;
      showToast('Baseline A captured — tweak mix, then click Compare A/B');
    } else {
      const target = abSlot; abSlot = cur; abActive = !abActive;
      applyMixSnapshot(target, true);
      showToast(abActive ? 'Compare: B' : 'Compare: A');
    }
    renderSceneBar();
  };
  const abClrBtn = $('btn-ab-clr');
  if (abClrBtn) {
    abClrBtn.onclick = (e) => {
      e.stopPropagation();
      abSlot = null;
      abActive = false;
      renderSceneBar();
      showToast('Cleared A/B baseline');
    };
  }
  $('btn-undo').onclick = doUndo;
  $('btn-redo').onclick = doRedo;
}

// ---- Performance X/Y Pad Deck ----
let xyDeckOpen = false;
let xyLatch = false;
let xyX = 0.5, xyY = 0;
let xyPreset = 'dj-flt';
let xyPinnedScope = null;
let drawXyCanvasFn = null;
let xyCustom = (() => {
  try {
    const r = JSON.parse(localStorage.getItem('sum1_xy_custom') || 'null');
    if (r && Number.isInteger(r.xFx) && Number.isInteger(r.xP) && Number.isInteger(r.yFx) && Number.isInteger(r.yP)) return r;
  } catch { }
  return { xFx: 0, xP: 0, yFx: 8, yP: 0 };
})();
const saveXyCustom = () => { try { localStorage.setItem('sum1_xy_custom', JSON.stringify(xyCustom)); } catch { } };
const getXyScope = () => (xyPinnedScope !== null ? xyPinnedScope : state.selectedScope);
const XY_PRESETS = {
  'dj-flt': { label: 'DJ Filter (LPF \u2194 HPF \u00D7 Res)', bipolarFilter: true },
  'echo': { label: 'Echo (Snd \u00D7 Fbk)', x: { fx: 8, p: 0 }, y: { fx: 8, p: 2 } },
  'rev': { label: 'Reverb (Snd \u00D7 Dec)', x: { fx: 9, p: 0 }, y: { fx: 9, p: 1 } },
  'stut': { label: 'Stutter (Div \u00D7 Pit)', x: { fx: 12, p: 1, amtOn: true }, y: { fx: 12, p: 2, amtOn: true } },
  'drv-lpf': { label: 'Drive \u00D7 LPF', x: { fx: 3, p: 0 }, y: { fx: 0, p: 0 } },
  'crush': { label: 'Crush (Bit \u00D7 Dec)', x: { fx: 2, p: 1, amtOn: true }, y: { fx: 2, p: 2, amtOn: true } },
  'choir': { label: 'Choir (Spr \u00D7 Mod)', x: { fx: 14, p: 2, amtOn: true }, y: { fx: 14, p: 3, amtOn: true }, chOnly: true },
  'custom': { label: 'Custom X / Y\u2026', custom: true },
};

function renderXyDeck() {
  const host = $('xy-deck');
  if (!host) return;
  host.classList.toggle('hidden', !xyDeckOpen);
  $('btn-xy-deck')?.classList.toggle('active', xyDeckOpen);
  if (!xyDeckOpen) { drawXyCanvasFn = null; return; }

  const sc = getXyScope();
  const isM = sc < 0;
  if (isM && XY_PRESETS[xyPreset]?.chOnly) xyPreset = 'dj-flt';
  const pr = XY_PRESETS[xyPreset] || XY_PRESETS['dj-flt'];
  const maxFx = isM ? 12 : 15;
  const clampFx = (fx) => (fx >= 0 && fx <= maxFx ? fx : 0);
  const clampP = (p) => Math.max(0, Math.min(3, p | 0));
  const ax = pr.custom
    ? { x: { fx: clampFx(xyCustom.xFx), p: clampP(xyCustom.xP) }, y: { fx: clampFx(xyCustom.yFx), p: clampP(xyCustom.yP) } }
    : pr;
  const arr = getBusFxArray(sc);

  const computeXyFromState = () => {
    const cur = getBusFxArray(sc);
    if (pr.bipolarFilter) {
      const lpf = cur[0]?.[0] || 0, hpf = cur[1]?.[0] || 0;
      const res = cur[0]?.[1] || 0, slp = cur[1]?.[1] || 0;
      if (hpf > lpf && hpf > 0) { xyX = 0.54 + (hpf / 255) * 0.46; xyY = slp / 255; }
      else if (lpf > 0) { xyX = 0.46 - (lpf / 255) * 0.46; xyY = res / 255; }
      else { xyX = 0.5; xyY = Math.max(res, slp) / 255; }
    } else {
      xyX = (cur[ax.x.fx]?.[ax.x.p] || 0) / 255;
      xyY = (cur[ax.y.fx]?.[ax.y.p] || 0) / 255;
    }
  };
  computeXyFromState();

  const fmtX = (nx) => {
    if (pr.bipolarFilter) {
      if (nx < 0.46) return `LPF ${Math.round(((0.46 - nx) / 0.46) * 100)}%`;
      if (nx > 0.54) return `HPF ${Math.round(((nx - 0.54) / 0.46) * 100)}%`;
      return 'DRY';
    }
    return formatFxParam(ax.x.fx, ax.x.p, Math.round(nx * 255));
  };
  const fmtY = (ny) => (pr.bipolarFilter ? `${Math.round(ny * 100)}%` : formatFxParam(ax.y.fx, ax.y.p, Math.round(ny * 255)));
  const axisLabel = (c) => `${FX_META[c.fx].name} ${FX_META[c.fx].params[c.p]}`;
  const xLbl = pr.bipolarFilter ? 'LPF \u2194 HPF' : axisLabel(ax.x);
  const yLbl = pr.bipolarFilter ? 'RES / SLP' : axisLabel(ax.y);
  const alias = !isM ? getChAlias(sc) : '';
  const busLbl = isM ? 'MST' : `CH${sc + 1}${alias ? ` \u00B7 ${escHtml(alias)}` : ''}`;
  const presetOpts = Object.entries(XY_PRESETS)
    .filter(([, v]) => !(isM && v.chOnly))
    .map(([k, v]) => `<option value="${k}"${k === xyPreset ? ' selected' : ''}>${v.label}</option>`)
    .join('');
  const mkFxOpts = (sel) => FX_META
    .filter((f) => !(isM && f.chOnly))
    .map((f) => `<option value="${f.id}"${f.id === sel ? ' selected' : ''}>${f.tag} ${f.name}</option>`)
    .join('');
  const mkPOpts = (fx, sel) => FX_META[fx].params
    .map((nm, i) => `<option value="${i}"${i === sel ? ' selected' : ''}>${nm}</option>`)
    .join('');
  host.innerHTML = `
    <div class="row" style="justify-content:space-between;flex-wrap:wrap;gap:6px">
      <div class="row" style="gap:6px">
        <strong style="color:var(--cyan)">Performance X/Y Pad</strong>
        <span class="xy-tgt${isM ? '' : ' ch'}">${busLbl}</span>
        <button id="xy-pin" class="mini-btn${xyPinnedScope !== null ? ' active' : ''}" title="${xyPinnedScope !== null ? 'Unpin to follow selected channel' : 'Lock pad to this bus'}">${xyPinnedScope !== null ? 'Pinned' : 'Pin'}</button>
      </div>
      <div class="row" style="gap:6px;flex-wrap:wrap">
        <select id="xy-preset">${presetOpts}</select>
        <button id="xy-mode" class="mini-btn${xyLatch ? ' active' : ''}">${xyLatch ? 'Latch' : 'Momentary'}</button>
        <button id="xy-zero" class="mini-btn" title="Reset controlled FX to dry defaults">Reset</button>
      </div>
    </div>
    <div class="xy-layout">
      <canvas id="xy-canvas" width="560" height="190"></canvas>
      <div class="xy-side">
        <div class="muted">X: <b style="color:var(--mint)">${xLbl}</b> <span id="xy-xval">${fmtX(xyX)}</span></div>
        <div class="muted">Y: <b style="color:var(--amber)">${yLbl}</b> <span id="xy-yval">${fmtY(xyY)}</span></div>
        ${pr.custom ? `
          <div class="xy-pick"><span class="muted">X:</span><select id="xy-xfx">${mkFxOpts(ax.x.fx)}</select><select id="xy-xp">${mkPOpts(ax.x.fx, ax.x.p)}</select></div>
          <div class="xy-pick"><span class="muted">Y:</span><select id="xy-yfx">${mkFxOpts(ax.y.fx)}</select><select id="xy-yp">${mkPOpts(ax.y.fx, ax.y.p)}</select></div>
        ` : ''}
        <div class="muted">${xyPinnedScope !== null ? 'Pinned to this bus.' : 'Click MST or CH1\u2013CH4 to retarget.'} ${xyLatch ? 'Latch holds on release.' : 'Momentary snaps back to dry/rest on release.'}</div>
      </div>
    </div>
  `;

  const applyXy = (nx, ny, fin) => {
    xyX = Math.max(0, Math.min(1, nx));
    xyY = Math.max(0, Math.min(1, ny));
    const curArr = getBusFxArray(sc);
    if (pr.bipolarFilter) {
      const lpf = xyX < 0.46 ? Math.round(((0.46 - xyX) / 0.46) * 255) : 0;
      const hpf = xyX > 0.54 ? Math.round(((xyX - 0.54) / 0.46) * 255) : 0;
      const res = Math.round(xyY * 255);
      if (curArr[0]) {
        curArr[0][0] = lpf; curArr[0][1] = res;
        sendParamThrottled('xy-lpf', sc, PARAM_GROUP.FX, 0, 0, lpf, fin);
        sendParamThrottled('xy-res', sc, PARAM_GROUP.FX, 0, 1, res, fin);
      }
      if (curArr[1]) {
        curArr[1][0] = hpf; curArr[1][1] = res;
        sendParamThrottled('xy-hpf', sc, PARAM_GROUP.FX, 1, 0, hpf, fin);
        sendParamThrottled('xy-slp', sc, PARAM_GROUP.FX, 1, 1, res, fin);
      }
      syncFxPillsDom(sc);
    } else {
      const vx = Math.round(xyX * 255), vy = Math.round(xyY * 255);
      const sendOne = (tag, cfg, v) => {
        if (!curArr[cfg.fx]) return;
        if (cfg.amtOn) {
          const nextAmt = (v > 0 || (xyX + xyY) > 0.04) ? Math.max(curArr[cfg.fx][0], 200) : 0;
          if (nextAmt !== curArr[cfg.fx][0] || fin) {
            curArr[cfg.fx][0] = nextAmt;
            sendParamThrottled(`xy-${tag}a`, sc, PARAM_GROUP.FX, cfg.fx, 0, nextAmt, fin);
          }
        }
        curArr[cfg.fx][cfg.p] = v;
        sendParamThrottled(`xy-${tag}`, sc, PARAM_GROUP.FX, cfg.fx, cfg.p, v, fin);
      };
      sendOne('x', ax.x, vx);
      sendOne('y', ax.y, vy);
      syncFxPillsDom(sc);
    }
    if ($('xy-xval')) $('xy-xval').textContent = fmtX(xyX);
    if ($('xy-yval')) $('xy-yval').textContent = fmtY(xyY);
    drawXyCanvas();
  };

  const PAD = 12;
  const drawXyCanvas = () => {
    const cv = $('xy-canvas'); if (!cv) return;
    const ctx = cv.getContext('2d'); if (!ctx) return;
    const r = cv.getBoundingClientRect ? cv.getBoundingClientRect() : { width: 0, height: 0 };
    let w = 560, h = 190;
    if (r.width >= 16 && r.height >= 16) {
      const dpr = Math.min(2, (typeof window !== 'undefined' && window.devicePixelRatio) || 1);
      const bw = Math.round(r.width * dpr), bh = Math.round(r.height * dpr);
      if (cv.width !== bw) cv.width = bw;
      if (cv.height !== bh) cv.height = bh;
      if (ctx.setTransform) ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
      w = r.width; h = r.height;
    }
    const px = (nx) => PAD + nx * Math.max(1, w - PAD * 2);
    const py = (ny) => PAD + (1 - ny) * Math.max(1, h - PAD * 2);
    ctx.fillStyle = '#060b10'; ctx.fillRect(0, 0, w, h);
    if (pr.bipolarFilter) {
      ctx.fillStyle = 'rgba(56,189,248,0.06)';
      ctx.fillRect(px(0.46), 0, px(0.54) - px(0.46), h);
      ctx.strokeStyle = 'rgba(200,230,240,0.28)'; ctx.lineWidth = 1;
      ctx.beginPath(); ctx.moveTo(Math.round(px(0.5)) + 0.5, 0); ctx.lineTo(Math.round(px(0.5)) + 0.5, h); ctx.stroke();
      ctx.fillStyle = '#557b88'; ctx.font = '10px monospace';
      ctx.textAlign = 'center';
      ctx.fillText('LPF \u2190 DRY \u2192 HPF', w / 2, 13);
      ctx.textAlign = 'left';
    }
    ctx.strokeStyle = '#142a34'; ctx.lineWidth = 1;
    for (let i = 1; i < 4; i++) {
      ctx.beginPath(); ctx.moveTo(px(i / 4), 0); ctx.lineTo(px(i / 4), h); ctx.stroke();
      ctx.beginPath(); ctx.moveTo(0, py(i / 4)); ctx.lineTo(w, py(i / 4)); ctx.stroke();
    }
    const cx = px(xyX), cy = py(xyY);
    ctx.strokeStyle = 'rgba(56,232,184,0.45)';
    ctx.beginPath(); ctx.moveTo(cx, 0); ctx.lineTo(cx, h); ctx.stroke();
    ctx.strokeStyle = 'rgba(255,180,0,0.45)';
    ctx.beginPath(); ctx.moveTo(0, cy); ctx.lineTo(w, cy); ctx.stroke();
    ctx.beginPath(); ctx.arc(cx, cy, 10, 0, Math.PI * 2);
    ctx.fillStyle = 'rgba(56,189,248,0.28)'; ctx.fill();
    ctx.strokeStyle = '#38bdf8'; ctx.lineWidth = 2; ctx.stroke();
  };
  drawXyCanvasFn = drawXyCanvas;

  const syncXyFromState = () => {
    computeXyFromState();
    if ($('xy-xval')) $('xy-xval').textContent = fmtX(xyX);
    if ($('xy-yval')) $('xy-yval').textContent = fmtY(xyY);
    drawXyCanvas();
  };
  const restoreXyParams = (targets, fin) => {
    const curArr = getBusFxArray(sc);
    for (const [tag, fx, p, val] of targets) {
      if (!curArr[fx]) continue;
      curArr[fx][p] = val;
      sendParamThrottled(`xy-${tag}`, sc, PARAM_GROUP.FX, fx, p, val, fin);
    }
    syncFxPillsDom(sc);
    syncXyFromState();
  };
  const captureRestSnap = () => {
    const curArr = getBusFxArray(sc);
    if (pr.bipolarFilter) {
      return [
        ['lpf', 0, 0, 0],
        ['res', 0, 1, curArr[0]?.[1] ?? FX_META[0].defaults[1]],
        ['hpf', 1, 0, 0],
        ['slp', 1, 1, curArr[1]?.[1] ?? FX_META[1].defaults[1]],
      ];
    }
    const out = [];
    for (const [tag, c] of [['x', ax.x], ['y', ax.y]]) {
      if (c.amtOn) out.push([`${tag}a`, c.fx, 0, 0]);
      out.push([tag, c.fx, c.p, c.p === 0 ? 0 : (curArr[c.fx]?.[c.p] ?? FX_META[c.fx].defaults[c.p])]);
    }
    return out;
  };
  const defaultResetTargets = () => {
    if (pr.bipolarFilter) {
      return [
        ['lpf', 0, 0, 0],
        ['res', 0, 1, FX_META[0].defaults[1]],
        ['hpf', 1, 0, 0],
        ['slp', 1, 1, FX_META[1].defaults[1]],
      ];
    }
    const out = [];
    for (const [tag, c] of [['x', ax.x], ['y', ax.y]]) {
      if (c.amtOn) out.push([`${tag}a`, c.fx, 0, 0]);
      out.push([tag, c.fx, c.p, FX_META[c.fx].defaults[c.p]]);
    }
    return out;
  };

  const cv = $('xy-canvas');
  let down = false;
  let restSnap = null;
  const pt = (e) => {
    const r = cv.getBoundingClientRect();
    return {
      x: (e.clientX - r.left - PAD) / Math.max(1, r.width - PAD * 2),
      y: 1 - (e.clientY - r.top - PAD) / Math.max(1, r.height - PAD * 2),
    };
  };
  cv.addEventListener('pointerdown', (e) => {
    down = true;
    restSnap = captureRestSnap();
    pushUndoSnapshot();
    cv.setPointerCapture(e.pointerId);
    const p = pt(e);
    applyXy(p.x, p.y, false);
  });
  cv.addEventListener('pointermove', (e) => { if (!down) return; const p = pt(e); applyXy(p.x, p.y, false); });
  const end = (e) => {
    if (!down) return;
    down = false;
    if (!xyLatch) {
      if (restSnap) restoreXyParams(restSnap, true);
      restSnap = null;
    } else {
      restSnap = null;
      const p = pt(e);
      applyXy(p.x, p.y, true);
    }
  };
  cv.addEventListener('pointerup', end);
  cv.addEventListener('pointercancel', end);
  $('xy-pin').onclick = () => { xyPinnedScope = xyPinnedScope === null ? sc : null; renderXyDeck(); };
  $('xy-preset').onchange = (e) => { xyPreset = e.target.value; renderXyDeck(); };
  $('xy-mode').onclick = () => { xyLatch = !xyLatch; renderXyDeck(); };
  $('xy-zero').onclick = () => { pushUndoSnapshot(); restoreXyParams(defaultResetTargets(), true); };
  if (pr.custom) {
    $('xy-xfx').onchange = (e) => { xyCustom.xFx = Number(e.target.value); saveXyCustom(); renderXyDeck(); };
    $('xy-xp').onchange = (e) => { xyCustom.xP = Number(e.target.value); saveXyCustom(); renderXyDeck(); };
    $('xy-yfx').onchange = (e) => { xyCustom.yFx = Number(e.target.value); saveXyCustom(); renderXyDeck(); };
    $('xy-yp').onchange = (e) => { xyCustom.yP = Number(e.target.value); saveXyCustom(); renderXyDeck(); };
  }
  drawXyCanvas();
}

const DSP_CHAIN_ORDER_CH = [15, 13, 14, 0, 1, 2, 3, 4, 5, 6, 7, 10, 11, 12, 8, 9];
const DSP_CHAIN_ORDER_MST = [0, 1, 2, 3, 4, 5, 6, 7, 10, 11, 12, 8, 9];

function buildConsoleDeck() {
  const host = $('console-deck');
  if (!host) return;
  const grid = document.createElement('div');
  grid.className = 'console-grid';
  host.innerHTML = '';
  host.appendChild(grid);

  const mkStrip = (scope) => {
    const isM = scope < 0;
    const pfx = busPrefix(scope);
    const el = document.createElement('div');
    el.className = `c-strip${isM ? ' mst-cstrip' : ''}${state.selectedScope === scope ? ' selected' : ''}`;
    el.id = `cstrip-${pfx}`;
    el.innerHTML = `
      <div class="c-hdr">
        <div class="c-title">
          <span class="c-dot" id="cdot-${pfx}" style="background:${isM ? '#38e8b8' : getChAccent(scope)}"></span>
          <span class="c-badge">${isM ? 'MST' : `CH${scope + 1}`}</span>
          ${isM ? '<span class="pill duck-pill hidden" id="cduck-m">DK</span>' : `<span class="c-alias" id="calias-${scope}" title="Click to rename / change color"></span>`}
        </div>
        ${isM ? '<span class="pill clip-pill hidden" id="cclip-m">C</span>' : `<span id="csrc-${scope}" class="src-icon empty"></span>`}
      </div>
      <div class="c-fader-area">
        <div class="c-db-scale"><span>+6</span><span>0</span><span>-6</span><span>-12</span><span>-24</span><span>&minus;&infin;</span></div>
        <div class="vfader" id="vfader-${pfx}" title="Drag (Shift=fine) · Double-click=unity">
          <div class="vfader-track"><div class="vfader-fill" id="vfill-${pfx}"></div><div class="vfader-unity"></div></div>
          <div class="vfader-thumb" id="vthumb-${pfx}"></div>
        </div>
        <div class="vmeters">
          <div class="vmeter-track"><div class="vmeter-fill" id="vm-${pfx}-l"></div><div class="vmeter-hold" id="vmh-${pfx}-l"></div></div>
          <div class="vmeter-track"><div class="vmeter-fill" id="vm-${pfx}-r"></div><div class="vmeter-hold" id="vmh-${pfx}-r"></div></div>
        </div>
      </div>
      <div class="c-val-row"><span id="cvlbl-${pfx}">0dB</span><b id="cvpct-${pfx}">100%</b></div>
      <input type="range" class="c-pan bipolar" id="cpan-${pfx}" min="-64" max="64" value="0" title="Pan / Balance (double-click to center)">
      <div class="c-btns">
        <button class="mini-btn mute-btn" id="cmute-${pfx}" title="Mute">M</button>
        ${isM ? '<button class="mini-btn active" id="cdac-m" title="3.5mm DAC">D</button>' : `<button class="mini-btn solo-btn" id="csolo-${scope}" title="Solo">S</button>`}
        <button class="mini-btn mon-btn" id="cmon-${pfx}" title="Live Monitor">&#127911;</button>
        <button class="mini-btn" id="cbyp-${pfx}" title="FX Bypass">B</button>
      </div>
      <div class="c-fx-chips" id="cfx-${pfx}"></div>
    `;
    el.addEventListener('pointerdown', (e) => {
      if (!e.target.closest('button,input,.vfader,.c-alias,.c-fx-chip')) selectScope(scope);
    });
    if (!isM) {
      el.querySelector(`#calias-${scope}`).onclick = (e) => { e.stopPropagation(); promptChAlias(scope); };
      el.querySelector(`#csolo-${scope}`).onclick = () => $(`ch-solo-${scope}`)?.click();
      el.querySelector(`#cmute-${scope}`).onclick = () => $(`ch-mute-${scope}`)?.click();
      el.querySelector(`#cmon-${scope}`).onclick = () => toggleMonitor(scope + 1);
      el.querySelector(`#cbyp-${scope}`).onclick = () => $(`ch-fxbyp-${scope}`)?.click();
    } else {
      el.querySelector('#cmute-m').onclick = () => $('mst-mute')?.click();
      el.querySelector('#cdac-m').onclick = () => $('mst-dac')?.click();
      el.querySelector('#cmon-m').onclick = () => toggleMonitor(0);
      el.querySelector('#cbyp-m').onclick = () => $('mst-fxbyp')?.click();
    }

    // Pan slider
    const panEl = el.querySelector(`#cpan-${pfx}`);
    wireRangeDrag(panEl, `cpan-${pfx}`, (val, fin) => {
      if (isM) {
        state.master.pan = val;
        $('mst-pan-val').textContent = formatPan(val);
        if ($('mst-pan')) { $('mst-pan').value = val; updateBipolarRange($('mst-pan')); }
        sendParamThrottled('mst-pan', SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.PAN, val, fin);
      } else {
        state.ch[scope].pan = val;
        $(`ch-pan-val-${scope}`).textContent = formatPan(val);
        if ($(`ch-pan-${scope}`)) { $(`ch-pan-${scope}`).value = val; updateBipolarRange($(`ch-pan-${scope}`)); }
        sendParamThrottled(`pan-${scope}`, scope, PARAM_GROUP.STRIP, 0, P_STRIP.PAN, val, fin);
      }
      updateBipolarRange(panEl);
      markDirtyLocal();
    }, 0);

    // Multi-touch vertical fader (Pointer Events w/ capture)
    const vf = el.querySelector(`#vfader-${pfx}`);
    let activePid = null;
    let startY = 0;
    let startVal = 0;
    const key = isM ? 'mst-vol' : `lvl-${scope}`;
    const applyVal = (v, fin) => {
      const nv = Math.max(0, Math.min(255, Math.round(v)));
      if (isM) {
        state.master.vol = nv;
        if ($('mst-vol')) $('mst-vol').value = nv;
        $('mst-vol-val').textContent = `${Math.floor((nv * 100 + 127) / 255)}%`;
        sendParamThrottled('mst-vol', SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.LEVEL, nv, fin);
      } else {
        state.ch[scope].level = nv;
        if ($(`ch-lvl-${scope}`)) $(`ch-lvl-${scope}`).value = nv;
        $(`ch-lvl-val-${scope}`).textContent = `${Math.floor((nv * 100 + 100) / 200)}%`;
        sendParamThrottled(`lvl-${scope}`, scope, PARAM_GROUP.STRIP, 0, P_STRIP.LEVEL, nv, fin);
      }
      syncConsoleFader(scope, nv);
      markDirtyLocal();
    };
    vf.addEventListener('pointerdown', (e) => {
      e.preventDefault();
      e.stopPropagation();
      selectScope(scope);
      vf.setPointerCapture(e.pointerId);
      activePid = e.pointerId;
      draggingKey = key;
      const rect = vf.getBoundingClientRect();
      startY = e.clientY;
      if (e.shiftKey) {
        startVal = isM ? state.master.vol : state.ch[scope].level;
      } else {
        const frac = 1 - Math.max(0, Math.min(1, (e.clientY - rect.top) / Math.max(1, rect.height)));
        startVal = Math.round(frac * 255);
        applyVal(startVal, false);
      }
    });
    vf.addEventListener('pointermove', (e) => {
      if (activePid !== e.pointerId) return;
      const rect = vf.getBoundingClientRect();
      const h = Math.max(1, rect.height);
      if (e.shiftKey) {
        applyVal(startVal + ((startY - e.clientY) / h) * 64, false);
      } else {
        const frac = 1 - Math.max(0, Math.min(1, (e.clientY - rect.top) / h));
        applyVal(frac * 255, false);
      }
    });
    const endVf = (e) => {
      if (activePid !== e.pointerId) return;
      activePid = null;
      draggingKey = null;
      applyVal(isM ? state.master.vol : state.ch[scope].level, true);
    };
    vf.addEventListener('pointerup', endVf);
    vf.addEventListener('pointercancel', endVf);
    vf.addEventListener('dblclick', (e) => {
      e.stopPropagation();
      applyVal(200, true);
    });

    grid.appendChild(el);
    syncConsoleStrip(scope);
  };

  for (let i = 0; i < 4; i++) mkStrip(i);
  mkStrip(SCOPE.MASTER);
}

function syncConsoleFader(scope, val) {
  const pfx = busPrefix(scope);
  const pct = (Math.max(0, Math.min(255, val)) * 100) / 255;
  const fill = $(`vfill-${pfx}`);
  const thumb = $(`vthumb-${pfx}`);
  if (fill) fill.style.height = `${pct.toFixed(1)}%`;
  if (thumb) thumb.style.bottom = `${pct.toFixed(1)}%`;
  const vp = $(`cvpct-${pfx}`);
  if (vp) vp.textContent = scope < 0 ? `${Math.floor((val * 100 + 127) / 255)}%` : `${Math.floor((val * 100 + 100) / 200)}%`;
  const vl = $(`cvlbl-${pfx}`);
  if (vl) vl.textContent = val <= 0 ? '-\u221E' : `${((val / 200) > 1 ? '+' : '')}${(20 * Math.log10(val / 200)).toFixed(1)}dB`;
}

function syncConsoleStrip(scope) {
  const isM = scope < 0;
  const pfx = busPrefix(scope);
  const el = $(`cstrip-${pfx}`);
  if (!el) return;
  el.classList.toggle('selected', state.selectedScope === scope);
  if (isM) {
    const m = state.master;
    syncConsoleFader(SCOPE.MASTER, m.vol);
    const cp = $('cpan-m');
    if (cp && draggingKey !== 'mst-pan') { cp.value = m.pan; updateBipolarRange(cp); }
    $('cmute-m')?.classList.toggle('active', m.mute);
    $('cdac-m')?.classList.toggle('active', m.dacEnabled);
    $('cbyp-m')?.classList.toggle('active', m.fxBypass);
    $('cmon-m')?.classList.toggle('active', monBit === 0);
    $('cduck-m')?.classList.toggle('hidden', !(m.duckActive && m.duck.src > 0));
  } else {
    const c = state.ch[scope];
    el.classList.toggle('ch-active', c.active);
    const duckSrcCh = state.master.duck.src > 0 ? ((state.master.duck.src - 1) & 3) : -1;
    el.classList.toggle('ducked', Boolean(c.active && state.master.duckActive && state.master.duck.src > 0 && scope !== duckSrcCh));
    const dot = $(`cdot-${scope}`);
    if (dot) dot.style.background = getChAccent(scope);
    const al = $(`calias-${scope}`);
    if (al) {
      const name = getChAlias(scope);
      al.textContent = name || (c.active ? 'USB' : 'empty');
      al.title = `${name || 'Unplugged'} (click to rename / color)`;
    }
    const src = $(`csrc-${scope}`);
    if (src) {
      src.innerHTML = renderSourceIconHtml(c);
      src.className = c.active ? 'src-icon live' : 'src-icon empty';
      src.title = formatSourceTooltip(c);
    }
    syncConsoleFader(scope, c.level);
    const cp = $(`cpan-${scope}`);
    if (cp && draggingKey !== `pan-${scope}`) { cp.value = c.pan; updateBipolarRange(cp); }
    $(`cmute-${scope}`)?.classList.toggle('active', c.mute);
    $(`csolo-${scope}`)?.classList.toggle('active', c.solo);
    $(`cbyp-${scope}`)?.classList.toggle('active', c.fxBypass);
    $(`cmon-${scope}`)?.classList.toggle('active', monBit === scope + 1);
  }
  const cfx = $(`cfx-${pfx}`);
  if (cfx) {
    const arr = getBusFxArray(scope);
    const order = isM ? DSP_CHAIN_ORDER_MST : DSP_CHAIN_ORDER_CH;
    const active = order.filter((f) => arr[f][0] > 0);
    cfx.innerHTML = active.length
      ? active.slice(0, 6).map((f) => `<span class="c-fx-chip" data-f="${f}">${FX_META[f].tag}</span>`).join('')
      : '<span class="c-fx-chip off">Dry</span>';
    cfx.querySelectorAll('[data-f]').forEach((chip) => {
      chip.onclick = (e) => {
        e.stopPropagation();
        selectScope(scope);
        const f = Number(chip.dataset.f);
        busOpenFx[busIdx(scope)].add(f);
        renderBusFxCards(scope);
      };
    });
  }
}

function buildFxPills(scope, count) {
  const row = $(scope < 0 ? 'fx-row-mst' : `fx-row-${scope}`);
  const pfx = busPrefix(scope);
  row.innerHTML = '';
  for (let f = 0; f < count; f++) {
    const meta = FX_META[f];
    const pill = document.createElement('div');
    pill.id = `fxp-${pfx}-${f}`;
    pill.className = 'fx-pill';
    pill.title = `${meta.fullName} [${meta.tag}] — ${meta.desc}\nClick: expand/collapse sliders | Dot or dbl-click: toggle on/off`;
    pill.innerHTML = `
      <button class="fx-dot" title="Toggle ${meta.fullName} [${meta.tag}]"></button>
      <span class="fx-tag">${meta.shortName} [${meta.tag}]</span>
      <span class="fx-bar"><i></i></span>
    `;
    pill.querySelector('.fx-dot').addEventListener('click', (e) => {
      e.stopPropagation();
      toggleFxBypass(scope, f);
    });
    pill.addEventListener('click', () => toggleFxCardOpen(scope, f));
    pill.addEventListener('dblclick', (e) => {
      e.preventDefault();
      toggleFxBypass(scope, f);
    });
    row.appendChild(pill);
  }
  syncFxPillsDom(scope);
}

function wireRangeDrag(el, key, onVal, defaultVal = undefined) {
  let dragStartVal = 0;
  let dragStartX = 0;
  el.addEventListener('pointerdown', (e) => {
    draggingKey = key;
    dragStartVal = Number(el.value);
    dragStartX = e.clientX;
    if (typeof pushUndoSnapshot === 'function') pushUndoSnapshot();
  });
  const endDrag = () => {
    if (draggingKey === key) {
      draggingKey = null;
      onVal(Number(el.value), true);
    }
  };
  el.addEventListener('pointerup', endDrag);
  el.addEventListener('change', endDrag);
  el.addEventListener('input', (e) => {
    if (e.shiftKey && e.clientX !== undefined) {
      const span = Number(el.max) - Number(el.min);
      const stepVal = dragStartVal + ((e.clientX - dragStartX) / 240) * (span * 0.25);
      el.value = String(Math.max(Number(el.min), Math.min(Number(el.max), Math.round(stepVal))));
    }
    onVal(Number(el.value), false);
  });
  if (defaultVal !== undefined) {
    el.addEventListener('dblclick', () => {
      el.value = String(defaultVal);
      onVal(defaultVal, true);
    });
  }
}

function wireConfirmAction(btn, onConfirm, confirmText = 'Confirm?') {
  if (!btn) return;
  const origText = btn.textContent;
  let armed = false;
  let timer = null;
  const disarm = () => {
    armed = false;
    clearTimeout(timer);
    timer = null;
    btn.textContent = origText;
    btn.classList.remove('confirm-danger');
  };
  btn.onclick = () => {
    if (!armed) {
      armed = true;
      btn.textContent = confirmText;
      btn.classList.add('confirm-danger');
      timer = setTimeout(disarm, 2500);
      return;
    }
    disarm();
    onConfirm();
  };
}

function formatEffectiveKeyPill(ch, fxId) {
  const voc = state.ch[ch].voc;
  const r = VOC_ROOTS[voc.keyOvr ? voc.root : state.master.songRoot] || 'C';
  const s = VOC_SCALES[voc.keyOvr ? voc.scale : state.master.songScale] || 'MAJ';
  if (fxId === 13) {
    const rng = voc.octave < 0 ? 'BAS' : (voc.octave > 0 ? 'SOP' : 'ALT');
    return `${r} ${s} · ${rng}`;
  }
  return `${r} ${s}`;
}

function syncEffectiveKeyPills(ch) {
  const tn = $(`fx-key-pill-${ch}-13`);
  if (tn) tn.textContent = formatEffectiveKeyPill(ch, 13);
  const cho = $(`fx-key-pill-${ch}-14`);
  if (cho) cho.textContent = formatEffectiveKeyPill(ch, 14);
}

function wireChannelControls(ch) {
  const c = state.ch[ch];
  const fillSelect = (sel, arr) => {
    if (!sel) return;
    sel.innerHTML = arr.map((lbl, idx) => `<option value="${idx}">${lbl}</option>`).join('');
  };
  fillSelect($(`ch-root-${ch}`), VOC_ROOTS);
  fillSelect($(`ch-scale-${ch}`), VOC_SCALES);

  wireRangeDrag($(`ch-lvl-${ch}`), `lvl-${ch}`, (val, fin) => {
    c.level = val;
    $(`ch-lvl-val-${ch}`).textContent = `${Math.floor((val * 100 + 100) / 200)}%`;
    syncConsoleFader(ch, val);
    markDirtyLocal();
    sendParamThrottled(`lvl-${ch}`, ch, PARAM_GROUP.STRIP, 0, P_STRIP.LEVEL, val, fin);
  }, 200);

  wireRangeDrag($(`ch-pan-${ch}`), `pan-${ch}`, (val, fin) => {
    c.pan = val;
    $(`ch-pan-val-${ch}`).textContent = formatPan(val);
    updateBipolarRange($(`ch-pan-${ch}`));
    if ($(`cpan-${ch}`)) { $(`cpan-${ch}`).value = val; updateBipolarRange($(`cpan-${ch}`)); }
    markDirtyLocal();
    sendParamThrottled(`pan-${ch}`, ch, PARAM_GROUP.STRIP, 0, P_STRIP.PAN, val, fin);
  }, 0);

  wireRangeDrag($(`ch-pre-${ch}`), `pre-${ch}`, (val, fin) => {
    c.preDb = val;
    $(`ch-pre-val-${ch}`).textContent = `${val > 0 ? '+' : ''}${val}dB`;
    markDirtyLocal();
    sendParamThrottled(`pre-${ch}`, ch, PARAM_GROUP.IN, 0, P_IN.PRE_DB, val, fin);
  }, 0);

  $(`ch-mute-${ch}`).onclick = () => {
    c.mute = !c.mute;
    markDirtyLocal();
    syncChannelBadgesOnly(ch);
    syncBusCollapseDom(ch);
    transport.sendParam(ch, PARAM_GROUP.STRIP, 0, P_STRIP.MUTE, c.mute ? 1 : 0);
  };
  $(`ch-solo-${ch}`).onclick = () => {
    c.solo = !c.solo;
    markDirtyLocal();
    syncChannelBadgesOnly(ch);
    syncBusCollapseDom(ch);
    transport.sendParam(ch, PARAM_GROUP.STRIP, 0, P_STRIP.SOLO, c.solo ? 1 : 0);
  };
  $(`ch-voc-${ch}`).onclick = () => {
    const next = state.vocCh === ch ? -1 : ch;
    state.vocCh = next;
    for (let k = 0; k < 4; k++) {
      syncChannelBadgesOnly(k);
      renderChannelVocoder(k);
      syncBusCollapseDom(k);
    }
    transport.sendParam(ch, PARAM_GROUP.VOC, 0, P_VOC.ENABLE, next === ch ? 1 : 0);
  };
  $(`ch-fxbyp-${ch}`).onclick = () => {
    c.fxBypass = !c.fxBypass;
    syncChannelBadgesOnly(ch);
    transport.sendParam(ch, PARAM_GROUP.STRIP, 0, P_STRIP.FX_BYP, c.fxBypass ? 1 : 0);
  };
  wireConfirmAction($(`ch-rst-${ch}`), () => {
    const def = createDefaultState().ch[0];
    def.active = c.active;
    def.srcRate = c.srcRate;
    def.srcChannels = c.srcChannels;
    def.srcSubframe = c.srcSubframe;
    def.hubPort = c.hubPort;
    state.ch[ch] = def;
    busOpenFx[ch].clear();
    if (state.vocCh === ch) state.vocCh = -1;
    markDirtyLocal();
    syncChannelStripDom(ch);
    syncFxPillsDom(ch);
    renderBusFxCards(ch);
    renderChannelVocoder(ch);
    syncBusCollapseDom(ch);
    transport.sendParam(ch, PARAM_GROUP.ACTION, 0, P_ACT.RESET_BUS, 0);
    showToast(`CH${ch + 1} reset`);
  });
  $(`ch-inmode-${ch}`).onclick = () => {
    c.inMode = (c.inMode + 1) % 4;
    markDirtyLocal();
    syncChannelStripDom(ch);
    if (recDeckOpen) renderRecDeck();
    transport.sendParam(ch, PARAM_GROUP.IN, 0, P_IN.MODE, c.inMode);
  };
  $(`ch-phase-${ch}`).onclick = () => {
    c.phaseInv = !c.phaseInv;
    markDirtyLocal();
    syncChannelStripDom(ch);
    transport.sendParam(ch, PARAM_GROUP.IN, 0, P_IN.PHASE, c.phaseInv ? 1 : 0);
  };
  $(`ch-lc-${ch}`).onclick = () => {
    c.lowCut = (c.lowCut + 1) % 4;
    markDirtyLocal();
    syncChannelStripDom(ch);
    transport.sendParam(ch, PARAM_GROUP.IN, 0, P_IN.LOWCUT, c.lowCut);
  };
  $(`ch-keyovr-${ch}`).onclick = () => {
    c.voc.keyOvr = !c.voc.keyOvr;
    markDirtyLocal();
    syncChannelStripDom(ch);
    renderChannelVocoder(ch);
    syncEffectiveKeyPills(ch);
    transport.sendParam(ch, PARAM_GROUP.VOC, 0, P_VOC.KEY_OVR, c.voc.keyOvr ? 1 : 0);
  };
  $(`ch-root-${ch}`).onchange = (e) => {
    c.voc.root = Number(e.target.value);
    markDirtyLocal();
    renderChannelVocoder(ch);
    syncEffectiveKeyPills(ch);
    transport.sendParam(ch, PARAM_GROUP.VOC, 0, P_VOC.ROOT, c.voc.root);
  };
  $(`ch-scale-${ch}`).onchange = (e) => {
    c.voc.scale = Number(e.target.value);
    markDirtyLocal();
    renderChannelVocoder(ch);
    syncEffectiveKeyPills(ch);
    transport.sendParam(ch, PARAM_GROUP.VOC, 0, P_VOC.SCALE, c.voc.scale);
  };
  $(`ch-rng-${ch}`).onchange = (e) => {
    c.voc.octave = Number(e.target.value);
    markDirtyLocal();
    renderChannelVocoder(ch);
    syncEffectiveKeyPills(ch);
    transport.sendParam(ch, PARAM_GROUP.VOC, 0, P_VOC.OCTAVE, c.voc.octave);
  };

  wireRangeDrag($(`eq-lo-${ch}`), `eq-lo-${ch}`, (val, fin) => {
    c.eq.low = val;
    $(`eq-lo-val-${ch}`).textContent = `${val > 0 ? '+' : ''}${val}dB`;
    markDirtyLocal();
    sendParamThrottled(`eq-lo-${ch}`, ch, PARAM_GROUP.EQ, 0, P_EQ.LOW, val, fin);
  }, 0);
  wireRangeDrag($(`eq-md-${ch}`), `eq-md-${ch}`, (val, fin) => {
    c.eq.mid = val;
    $(`eq-md-val-${ch}`).textContent = `${val > 0 ? '+' : ''}${val}dB`;
    markDirtyLocal();
    sendParamThrottled(`eq-md-${ch}`, ch, PARAM_GROUP.EQ, 0, P_EQ.MID, val, fin);
  }, 0);
  wireRangeDrag($(`eq-fq-${ch}`), `eq-fq-${ch}`, (val, fin) => {
    c.eq.frq = val;
    $(`eq-fq-val-${ch}`).textContent = formatEqFrq(val);
    markDirtyLocal();
    sendParamThrottled(`eq-fq-${ch}`, ch, PARAM_GROUP.EQ, 0, P_EQ.FRQ, val, fin);
  }, 128);
  wireRangeDrag($(`eq-hi-${ch}`), `eq-hi-${ch}`, (val, fin) => {
    c.eq.hi = val;
    $(`eq-hi-val-${ch}`).textContent = `${val > 0 ? '+' : ''}${val}dB`;
    markDirtyLocal();
    sendParamThrottled(`eq-hi-${ch}`, ch, PARAM_GROUP.EQ, 0, P_EQ.HI, val, fin);
  }, 0);

  $(`ch-recipe-${ch}`)?.addEventListener('change', (e) => {
    const rid = e.target.value;
    if (rid) applyChannelRecipe(ch, rid);
    e.target.value = '';
  });
  $(`fx-all-${ch}`).onclick = () => {
    busShowAllFx[ch] = !busShowAllFx[ch];
    busFxGridOpen[ch] = busShowAllFx[ch];
    $(`fx-all-${ch}`).classList.toggle('active', busShowAllFx[ch]);
    $(`fx-all-${ch}`).textContent = busShowAllFx[ch] ? 'Chain Only' : 'All 16';
    $(`fx-row-${ch}`)?.classList.toggle('hidden', !busShowAllFx[ch]);
    renderBusFxCards(ch);
  };
  wireConfirmAction($(`fx-rst-${ch}`), () => {
    for (let f = 0; f < 16; f++) {
      state.ch[ch].fx[f] = [...FX_META[f].defaults];
      transport.sendParam(ch, PARAM_GROUP.ACTION, f, P_ACT.RESET_FX, 0);
    }
    busOpenFx[ch].clear();
    markDirtyLocal();
    syncFxPillsDom(ch);
    renderBusFxCards(ch);
    syncBusCollapseDom(ch);
    showToast(`CH${ch + 1} effects reset`);
  });
}

function wireMasterControls() {
  const m = state.master;
  wireRangeDrag($('mst-vol'), 'mst-vol', (val, fin) => {
    m.vol = val;
    $('mst-vol-val').textContent = `${Math.floor((val * 100 + 127) / 255)}%`;
    syncConsoleFader(SCOPE.MASTER, val);
    markDirtyLocal();
    sendParamThrottled('mst-vol', SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.LEVEL, val, fin);
  }, 200);

  wireRangeDrag($('mst-pan'), 'mst-pan', (val, fin) => {
    m.pan = val;
    $('mst-pan-val').textContent = formatPan(val);
    updateBipolarRange($('mst-pan'));
    if ($('cpan-m')) { $('cpan-m').value = val; updateBipolarRange($('cpan-m')); }
    markDirtyLocal();
    sendParamThrottled('mst-pan', SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.PAN, val, fin);
  }, 0);

  wireRangeDrag($('mst-trim'), 'mst-trim', (val, fin) => {
    m.trim = val;
    $('mst-trim-val').textContent = `${Math.floor((val * 100 + 100) / 200)}%`;
    markDirtyLocal();
    sendParamThrottled('mst-trim', SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.MST_TRIM, val, fin);
  }, 200);

  wireRangeDrag($('mst-lim'), 'mst-lim', (val, fin) => {
    m.lim = val;
    $('mst-lim-val').textContent = `${Math.floor((val * 100 + 127) / 255)}%`;
    markDirtyLocal();
    sendParamThrottled('mst-lim', SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.MST_LIM, val, fin);
  }, 0);

  wireRangeDrag($('eq-lo-m'), 'eq-lo--1', (val, fin) => {
    m.eq.low = val;
    $('eq-lo-val-m').textContent = `${val > 0 ? '+' : ''}${val}dB`;
    markDirtyLocal();
    sendParamThrottled('eq-lo--1', SCOPE.MASTER, PARAM_GROUP.EQ, 0, P_EQ.LOW, val, fin);
  }, 0);
  wireRangeDrag($('eq-md-m'), 'eq-md--1', (val, fin) => {
    m.eq.mid = val;
    $('eq-md-val-m').textContent = `${val > 0 ? '+' : ''}${val}dB`;
    markDirtyLocal();
    sendParamThrottled('eq-md--1', SCOPE.MASTER, PARAM_GROUP.EQ, 0, P_EQ.MID, val, fin);
  }, 0);
  wireRangeDrag($('eq-fq-m'), 'eq-fq--1', (val, fin) => {
    m.eq.frq = val;
    $('eq-fq-val-m').textContent = formatEqFrq(val);
    markDirtyLocal();
    sendParamThrottled('eq-fq--1', SCOPE.MASTER, PARAM_GROUP.EQ, 0, P_EQ.FRQ, val, fin);
  }, 128);
  wireRangeDrag($('eq-hi-m'), 'eq-hi--1', (val, fin) => {
    m.eq.hi = val;
    $('eq-hi-val-m').textContent = `${val > 0 ? '+' : ''}${val}dB`;
    markDirtyLocal();
    sendParamThrottled('eq-hi--1', SCOPE.MASTER, PARAM_GROUP.EQ, 0, P_EQ.HI, val, fin);
  }, 0);

  $('dk-src').onchange = (e) => {
    m.duck.src = Number(e.target.value);
    markDirtyLocal();
    syncMasterStripDom();
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.DUCK, 0, P_DUCK.SRC, m.duck.src);
  };
  wireRangeDrag($('dk-dep'), 'dk-dep', (val, fin) => {
    m.duck.dep = val;
    const db = Math.floor((val * 24 + 127) / 255);
    $('dk-dep-val').textContent = db ? `-${db}dB` : '0dB';
    markDirtyLocal();
    sendParamThrottled('dk-dep', SCOPE.MASTER, PARAM_GROUP.DUCK, 0, P_DUCK.DEP, val, fin);
  }, 128);
  wireRangeDrag($('dk-thr'), 'dk-thr', (val, fin) => {
    m.duck.thr = val;
    $('dk-thr-val').textContent = `${Math.floor((val * 100 + 127) / 255)}%`;
    markDirtyLocal();
    sendParamThrottled('dk-thr', SCOPE.MASTER, PARAM_GROUP.DUCK, 0, P_DUCK.THR, val, fin);
  }, 96);
  wireRangeDrag($('dk-rel'), 'dk-rel', (val, fin) => {
    m.duck.rel = val;
    $('dk-rel-val').textContent = formatDuckRel(val);
    markDirtyLocal();
    sendParamThrottled('dk-rel', SCOPE.MASTER, PARAM_GROUP.DUCK, 0, P_DUCK.REL, val, fin);
  }, 96);

  $('snd-dst').onchange = (e) => {
    m.send.dst = Number(e.target.value);
    markDirtyLocal();
    syncMasterStripDom();
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.SEND, 0, P_SEND.DST, m.send.dst);
  };
  $('snd-src').onchange = (e) => {
    m.send.src = Number(e.target.value);
    markDirtyLocal();
    syncMasterStripDom();
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.SEND, 0, P_SEND.SRC, m.send.src);
  };
  $('snd-tap').onchange = (e) => {
    m.send.tap = Number(e.target.value);
    markDirtyLocal();
    syncMasterStripDom();
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.SEND, 0, P_SEND.TAP, m.send.tap);
  };
  wireRangeDrag($('snd-lvl'), 'snd-lvl', (val, fin) => {
    m.send.level = val;
    $('snd-lvl-val').textContent = `${Math.floor((val * 100 + 100) / 200)}%`;
    markDirtyLocal();
    sendParamThrottled('snd-lvl', SCOPE.MASTER, PARAM_GROUP.SEND, 0, P_SEND.LEVEL, val, fin);
  }, 200);

  $('mst-mute').onclick = () => {
    m.mute = !m.mute;
    markDirtyLocal();
    syncMasterBadgesOnly();
    syncBusCollapseDom(SCOPE.MASTER);
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.MUTE, m.mute ? 1 : 0);
  };
  $('mst-dac').onclick = () => {
    m.dacEnabled = !m.dacEnabled;
    markDirtyLocal();
    syncMasterBadgesOnly();
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.MST_DAC, m.dacEnabled ? 1 : 0);
  };
  $('mst-mono').onclick = () => {
    m.mono = !m.mono;
    markDirtyLocal();
    syncMasterBadgesOnly();
    if (recDeckOpen) renderRecDeck();
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.MST_MONO, m.mono ? 1 : 0);
  };
  $('mst-fxbyp').onclick = () => {
    m.fxBypass = !m.fxBypass;
    syncMasterBadgesOnly();
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.FX_BYP, m.fxBypass ? 1 : 0);
  };
  $('mst-fade').onclick = () => {
    m.fadeOut = !m.fadeOut;
    syncMasterBadgesOnly();
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.MST_FADE, m.fadeOut ? 1 : 0);
  };
  wireConfirmAction($('mst-rst'), () => {
    state.master = createDefaultState().master;
    busOpenFx[4].clear();
    markDirtyLocal();
    syncMasterStripDom();
    syncFxPillsDom(SCOPE.MASTER);
    renderBusFxCards(SCOPE.MASTER);
    renderHeaderState();
    for (let k = 0; k < 4; k++) syncEffectiveKeyPills(k);
    syncBusCollapseDom(SCOPE.MASTER);
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.ACTION, 0, P_ACT.RESET_BUS, 0);
    showToast('Master reset');
  });

  $('fx-all-m').onclick = () => {
    busShowAllFx[4] = !busShowAllFx[4];
    busFxGridOpen[4] = busShowAllFx[4];
    $('fx-all-m').classList.toggle('active', busShowAllFx[4]);
    $('fx-all-m').textContent = busShowAllFx[4] ? 'Chain Only' : 'All 13';
    $('fx-row-mst')?.classList.toggle('hidden', !busShowAllFx[4]);
    renderBusFxCards(SCOPE.MASTER);
  };
  wireConfirmAction($('fx-rst-m'), () => {
    for (let f = 0; f < 13; f++) {
      state.master.fx[f] = [...FX_META[f].defaults];
      transport.sendParam(SCOPE.MASTER, PARAM_GROUP.ACTION, f, P_ACT.RESET_FX, 0);
    }
    busOpenFx[4].clear();
    markDirtyLocal();
    syncFxPillsDom(SCOPE.MASTER);
    renderBusFxCards(SCOPE.MASTER);
    syncBusCollapseDom(SCOPE.MASTER);
    showToast('Master effects reset');
  });
}

function escHtml(s) {
  return String(s || '').replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;');
}

function formatSourceTooltip(c) {
  if (!c || !c.active) return 'No USB audio device connected';
  const parts = [];
  if (c.srcRate) {
    const khz = c.srcRate % 1000 ? (c.srcRate / 1000).toFixed(1) : String(c.srcRate / 1000);
    parts.push(`${khz} kHz`);
  } else {
    parts.push('USB Audio');
  }
  parts.push(c.srcChannels === 1 ? 'Mono' : 'Stereo');
  if (c.srcSubframe === 3) parts.push('24-bit');
  else if (c.srcSubframe === 2) parts.push('16-bit');
  if (c.hubPort) parts.push(`Port ${c.hubPort}`);
  const head = parts.join(' \u00b7 ');
  return c.name ? `${head} \u2014 ${c.name}` : head;
}

function renderSourceIconHtml(c) {
  if (!c || !c.active) {
    return '<svg width="18" height="12" viewBox="0 0 18 12" aria-hidden="true">' +
      '<circle cx="9" cy="6" r="3.9" fill="none" stroke="#4d6870" stroke-width="1.3" stroke-dasharray="2 2"/></svg>';
  }
  const rate = c.srcRate || 44100;
  const col = rate >= 48000 ? '#60e8ff' : (rate >= 40000 ? '#50ff98' : '#ffd040');
  if (c.srcChannels === 1) {
    return `<svg width="18" height="12" viewBox="0 0 18 12" aria-hidden="true">` +
      `<circle cx="9" cy="6" r="4.1" fill="none" stroke="${col}" stroke-width="1.5"/></svg>`;
  }
  return `<svg width="18" height="12" viewBox="0 0 18 12" aria-hidden="true">` +
    `<circle cx="6.2" cy="6" r="4.1" fill="none" stroke="${col}" stroke-width="1.5"/>` +
    `<circle cx="11.8" cy="6" r="4.1" fill="none" stroke="${col}" stroke-width="1.5"/></svg>`;
}

function syncChannelBadgesOnly(ch) {
  const c = state.ch[ch];
  const row = $(`strip-ch-${ch}`);
  const duckSrcCh = state.master.duck.src > 0 ? ((state.master.duck.src - 1) & 3) : -1;
  const isDucked = Boolean(c.active && state.master.duckActive && state.master.duck.src > 0 && ch !== duckSrcCh);
  if (row) {
    row.classList.toggle('ch-active', c.active);
    row.classList.toggle('ducked', isDucked);
  }
  const tip = formatSourceTooltip(c);
  const svg = renderSourceIconHtml(c);
  const cls = c.active ? 'src-icon live' : 'src-icon empty';
  const srcEl = $(`ch-src-${ch}`);
  if (srcEl) {
    srcEl.innerHTML = svg;
    srcEl.className = cls;
    srcEl.title = tip;
    srcEl.setAttribute('aria-label', tip);
  }
  const srcCol = $(`ch-src-col-${ch}`);
  if (srcCol) {
    srcCol.innerHTML = svg;
    srcCol.className = cls;
    srcCol.title = tip;
    srcCol.setAttribute('aria-label', tip);
  }
  const devName = c.active ? (c.name || '') : '';
  for (const id of [`ch-dev-${ch}`, `ch-dev-col-${ch}`]) {
    const el = $(id);
    if (!el) continue;
    const alias = c.active ? getChAlias(ch) : '';
    if (alias) {
      el.textContent = alias;
      el.title = `${c.name || alias} (click to rename / color)`;
      el.style.cursor = 'pointer';
      el.style.borderBottom = `1px solid ${getChAccent(ch)}`;
      el.onclick = (e) => { e.stopPropagation(); promptChAlias(ch); };
      el.classList.remove('hidden', 'ch-dev-empty');
    } else {
      el.textContent = '';
      el.title = '';
      el.style.borderBottom = '';
      el.classList.add('hidden');
    }
  }

  $(`ch-mute-${ch}`)?.classList.toggle('active', c.mute);
  $(`cm-mute-${ch}`)?.classList.toggle('active', c.mute);
  $(`ch-solo-${ch}`)?.classList.toggle('active', c.solo);
  $(`cm-solo-${ch}`)?.classList.toggle('active', c.solo);
  $(`ch-voc-${ch}`)?.classList.toggle('active', state.vocCh === ch);
  $(`ch-fxbyp-${ch}`)?.classList.toggle('active', c.fxBypass);
  $(`fx-sec-${ch}`)?.classList.toggle('fx-bypassed', c.fxBypass);
  $(`fx-byp-pill-${ch}`)?.classList.toggle('hidden', !c.fxBypass);
  syncHeaderSoloButton();
}

function syncChannelStripDom(ch) {
  const c = state.ch[ch];
  syncChannelBadgesOnly(ch);
  const lvlEl = $(`ch-lvl-${ch}`);
  if (lvlEl && draggingKey !== `lvl-${ch}`) lvlEl.value = c.level;
  $(`ch-lvl-val-${ch}`).textContent = `${Math.floor((c.level * 100 + 100) / 200)}%`;

  const panEl = $(`ch-pan-${ch}`);
  if (panEl && draggingKey !== `pan-${ch}`) panEl.value = c.pan;
  updateBipolarRange(panEl);
  $(`ch-pan-val-${ch}`).textContent = formatPan(c.pan);

  const preEl = $(`ch-pre-${ch}`);
  if (preEl && draggingKey !== `pre-${ch}`) preEl.value = c.preDb;
  updateBipolarRange(preEl);
  $(`ch-pre-val-${ch}`).textContent = `${c.preDb > 0 ? '+' : ''}${c.preDb}dB`;

  $(`ch-inmode-${ch}`).textContent = `Input [IN]: ${IN_MODES[c.inMode] || 'ST'}`;
  const phEl = $(`ch-phase-${ch}`);
  phEl.classList.toggle('active', c.phaseInv);
  phEl.textContent = c.phaseInv ? 'Phase [PHS]: INV' : 'Phase [PHS]: NRM';

  const lcEl = $(`ch-lc-${ch}`);
  lcEl.classList.toggle('active', c.lowCut > 0);
  lcEl.textContent = `Low-Cut [LC]: ${LOW_CUTS[c.lowCut] || 'OFF'}`;

  const koEl = $(`ch-keyovr-${ch}`);
  koEl.classList.toggle('active', c.voc.keyOvr);
  koEl.textContent = c.voc.keyOvr ? 'Key Link [KEY]: CH' : 'Key Link [KEY]: GLB';

  const rtEl = $(`ch-root-${ch}`);
  const scEl = $(`ch-scale-${ch}`);
  const rngEl = $(`ch-rng-${ch}`);
  if (rtEl) {
    rtEl.classList.toggle('hidden', !c.voc.keyOvr);
    rtEl.value = String(c.voc.root);
  }
  if (scEl) {
    scEl.classList.toggle('hidden', !c.voc.keyOvr);
    scEl.value = String(c.voc.scale);
  }
  if (rngEl) rngEl.value = String(c.voc.octave);
  syncEffectiveKeyPills(ch);

  const elo = $(`eq-lo-${ch}`);
  if (elo && draggingKey !== `eq-lo-${ch}`) elo.value = c.eq.low;
  updateBipolarRange(elo);
  $(`eq-lo-val-${ch}`).textContent = `${c.eq.low > 0 ? '+' : ''}${c.eq.low}dB`;
  const emd = $(`eq-md-${ch}`);
  if (emd && draggingKey !== `eq-md-${ch}`) emd.value = c.eq.mid;
  updateBipolarRange(emd);
  $(`eq-md-val-${ch}`).textContent = `${c.eq.mid > 0 ? '+' : ''}${c.eq.mid}dB`;
  const efq = $(`eq-fq-${ch}`);
  if (efq && draggingKey !== `eq-fq-${ch}`) efq.value = c.eq.frq;
  $(`eq-fq-val-${ch}`).textContent = formatEqFrq(c.eq.frq);
  const ehi = $(`eq-hi-${ch}`);
  if (ehi && draggingKey !== `eq-hi-${ch}`) ehi.value = c.eq.hi;
  updateBipolarRange(ehi);
  $(`eq-hi-val-${ch}`).textContent = `${c.eq.hi > 0 ? '+' : ''}${c.eq.hi}dB`;
  $(`eq-row-${ch}`)?.classList.toggle('eq-active', c.eq.low !== 0 || c.eq.mid !== 0 || c.eq.hi !== 0);
  syncConsoleStrip(ch);
  if (typeof drawEqCanvas === 'function') drawEqCanvas(ch);
}

function syncMasterBadgesOnly() {
  const m = state.master;
  const duckOn = Boolean(m.duckActive && m.duck.src > 0);
  $('mst-mute')?.classList.toggle('active', m.mute);
  $('cm-mute-m')?.classList.toggle('active', m.mute);
  $('mst-dac')?.classList.toggle('active', m.dacEnabled);
  $('mst-mono')?.classList.toggle('active', m.mono);
  $('mst-fxbyp')?.classList.toggle('active', m.fxBypass);
  $('mst-fade')?.classList.toggle('active', m.fadeOut);
  $('mst-clip-pill')?.classList.toggle('hidden', !m.clip);
  $('mst-duck-pill')?.classList.toggle('hidden', !duckOn);
  $('mst-duck-row')?.classList.toggle('duck-active', duckOn);
  const sp = $('mst-send-pill');
  if (sp && m.send) {
    if (m.send.dst === 0) {
      sp.classList.add('hidden');
    } else {
      sp.classList.remove('hidden');
      sp.classList.toggle('warn', Boolean(m.send.loopBlocked || m.send.quarantined || !m.send.active));
      sp.classList.toggle('clip-pill', Boolean(m.send.loopBlocked || m.send.quarantined));
      if (m.send.loopBlocked) sp.textContent = 'LOOP BLOCKED';
      else if (m.send.quarantined) sp.textContent = `TX P${m.send.dst} QUAR`;
      else if (m.send.active) sp.textContent = `TX P${m.send.dst} ${m.send.txPktsS}/s${m.send.mixMinus ? ' -C' + (m.send.dstCh + 1) : ''}`;
      else sp.textContent = `P${m.send.dst} NO UAC OUT`;
    }
  }
  $('fx-sec-m')?.classList.toggle('fx-bypassed', m.fxBypass);
  $('fx-byp-pill-m')?.classList.toggle('hidden', !m.fxBypass);
}

function syncMasterStripDom() {
  const m = state.master;
  syncMasterBadgesOnly();
  const volEl = $('mst-vol');
  if (volEl && draggingKey !== 'mst-vol') volEl.value = m.vol;
  $('mst-vol-val').textContent = `${Math.floor((m.vol * 100 + 127) / 255)}%`;

  const panEl = $('mst-pan');
  if (panEl && draggingKey !== 'mst-pan') panEl.value = m.pan;
  updateBipolarRange(panEl);
  $('mst-pan-val').textContent = formatPan(m.pan);

  const trimEl = $('mst-trim');
  if (trimEl && draggingKey !== 'mst-trim') trimEl.value = m.trim;
  $('mst-trim-val').textContent = `${Math.floor((m.trim * 100 + 100) / 200)}%`;

  const limEl = $('mst-lim');
  if (limEl && draggingKey !== 'mst-lim') limEl.value = m.lim;
  $('mst-lim-val').textContent = `${Math.floor((m.lim * 100 + 127) / 255)}%`;

  const elo = $('eq-lo-m');
  if (elo && draggingKey !== 'eq-lo--1') elo.value = m.eq.low;
  updateBipolarRange(elo);
  $('eq-lo-val-m').textContent = `${m.eq.low > 0 ? '+' : ''}${m.eq.low}dB`;
  const emd = $('eq-md-m');
  if (emd && draggingKey !== 'eq-md--1') emd.value = m.eq.mid;
  updateBipolarRange(emd);
  $('eq-md-val-m').textContent = `${m.eq.mid > 0 ? '+' : ''}${m.eq.mid}dB`;
  const efq = $('eq-fq-m');
  if (efq && draggingKey !== 'eq-fq--1') efq.value = m.eq.frq;
  $('eq-fq-val-m').textContent = formatEqFrq(m.eq.frq);
  const ehi = $('eq-hi-m');
  if (ehi && draggingKey !== 'eq-hi--1') ehi.value = m.eq.hi;
  updateBipolarRange(ehi);
  $('eq-hi-val-m').textContent = `${m.eq.hi > 0 ? '+' : ''}${m.eq.hi}dB`;
  $('eq-row-m')?.classList.toggle('eq-active', m.eq.low !== 0 || m.eq.mid !== 0 || m.eq.hi !== 0);
  syncConsoleStrip(SCOPE.MASTER);
  if (typeof drawEqCanvas === 'function') drawEqCanvas(SCOPE.MASTER);

  if ($('dk-src')) $('dk-src').value = String(m.duck.src);
  const duckOff = (m.duck.src === 0);
  $('mst-duck-row')?.classList.toggle('duck-off', duckOff);
  const ddep = $('dk-dep');
  if (ddep) {
    ddep.disabled = duckOff;
    if (draggingKey !== 'dk-dep') ddep.value = m.duck.dep;
  }
  const db = Math.floor((m.duck.dep * 24 + 127) / 255);
  $('dk-dep-val').textContent = db ? `-${db}dB` : '0dB';
  const dthr = $('dk-thr');
  if (dthr) {
    dthr.disabled = duckOff;
    if (draggingKey !== 'dk-thr') dthr.value = m.duck.thr;
  }
  $('dk-thr-val').textContent = `${Math.floor((m.duck.thr * 100 + 127) / 255)}%`;
  const drel = $('dk-rel');
  if (drel) {
    drel.disabled = duckOff;
    if (draggingKey !== 'dk-rel') drel.value = m.duck.rel;
  }
  $('dk-rel-val').textContent = formatDuckRel(m.duck.rel);
  const sdst = $('snd-dst');
  if (sdst && m.send) {
    for (let p = 1; p <= 4; p++) {
      const opt = sdst.options[p];
      if (!opt) continue;
      const ap = m.send.ports?.[p - 1];
      opt.textContent = ap && ap.connected
        ? `P${p}: ${ap.name || 'UAC OUT'} (${(ap.rate / 1000).toFixed(1)}K ${ap.channels === 1 ? 'M' : 'S'})`
        : `P${p}`;
    }
    sdst.value = String(m.send.dst);
  }
  const sendOff = !m.send || m.send.dst === 0;
  $('mst-send-row')?.classList.toggle('duck-off', sendOff);
  if ($('snd-src') && m.send) {
    $('snd-src').disabled = sendOff;
    $('snd-src').value = String(m.send.src);
  }
  if ($('snd-tap') && m.send) {
    $('snd-tap').disabled = sendOff;
    $('snd-tap').value = String(m.send.tap);
  }
  const slvl = $('snd-lvl');
  if (slvl && m.send) {
    slvl.disabled = sendOff;
    if (draggingKey !== 'snd-lvl') slvl.value = m.send.level;
    $('snd-lvl-val').textContent = `${Math.floor((m.send.level * 100 + 100) / 200)}%`;
  }
  syncMonitorButtons();
}

function renderFxChainRow(scope) {
  const row = $(`fx-chain-${busPrefix(scope)}`);
  if (!row) return;
  const bi = busIdx(scope);
  const arr = getBusFxArray(scope);
  const order = scope < 0 ? DSP_CHAIN_ORDER_MST : DSP_CHAIN_ORDER_CH;
  const active = order.filter((f) => arr[f][0] > 0 || busOpenFx[bi].has(f));
  const nodes = [];
  if (scope >= 0) {
    const c = state.ch[scope];
    nodes.push(`<span class="fx-node${(c.preDb || c.inMode || c.phaseInv || c.lowCut) ? ' active' : ''}">IN</span>`);
    nodes.push(`<span class="fx-node${(c.eq.low || c.eq.mid || c.eq.hi) ? ' active' : ''}">EQ</span>`);
  } else {
    const m = state.master;
    nodes.push(`<span class="fx-node${(m.eq.low || m.eq.mid || m.eq.hi) ? ' active' : ''}">EQ</span>`);
  }
  for (const f of active) {
    const isOn = arr[f][0] > 0;
    nodes.push(`<button class="fx-node${isOn ? ' fx-on' : ''}${busOpenFx[bi].has(f) ? ' fx-open' : ''}" data-cfx="${f}" title="${FX_META[f].fullName} — click to toggle card">${FX_META[f].shortName} [${FX_META[f].tag}]</button>`);
  }
  const addBtn = `<span class="fx-add-wrap"><button class="mini-btn" id="fx-add-btn-${busPrefix(scope)}">+ FX</button></span>`;
  row.innerHTML = nodes.join('<span class="fx-arrow">&rarr;</span>') + `<span class="fx-arrow">&rarr;</span>${addBtn}<span class="fx-arrow">&rarr;</span><span class="fx-node">OUT</span>`;
  row.querySelectorAll('[data-cfx]').forEach((btn) => {
    btn.onclick = () => toggleFxCardOpen(scope, Number(btn.dataset.cfx));
  });
  const ab = row.querySelector(`#fx-add-btn-${busPrefix(scope)}`);
  if (ab) {
    ab.onclick = (e) => {
      e.stopPropagation();
      const wrap = ab.parentElement;
      const existing = wrap.querySelector('.fx-add-menu');
      if (existing) { existing.remove(); openAddFxMenu.scope = null; return; }
      document.querySelectorAll('.fx-add-menu').forEach((m) => m.remove());
      const menu = document.createElement('div');
      menu.className = 'fx-add-menu';
      const maxFx = scope < 0 ? 13 : 16;
      for (let f = 0; f < maxFx; f++) {
        const b = document.createElement('button');
        b.textContent = `${FX_META[f].shortName} [${FX_META[f].tag}]`;
        if (arr[f][0] > 0) b.classList.add('active');
        b.onclick = (ev) => {
          ev.stopPropagation();
          if (arr[f][0] === 0) {
            arr[f][0] = lastNonZeroAmt[bi][f] || 128;
            transport.sendParam(scope, PARAM_GROUP.FX, f, 0, arr[f][0]);
            markDirtyLocal();
          }
          busOpenFx[bi].add(f);
          menu.remove();
          openAddFxMenu.scope = null;
          syncFxPillsDom(scope);
          renderBusFxCards(scope);
          syncConsoleStrip(scope);
        };
        menu.appendChild(b);
      }
      wrap.appendChild(menu);
      openAddFxMenu.scope = scope;
    };
  }
}

function syncFxPillsDom(scope) {
  const arr = getBusFxArray(scope);
  const maxFx = scope < 0 ? 13 : 16;
  const pfx = busPrefix(scope);
  const bi = busIdx(scope);
  let activeCnt = 0;
  for (let f = 0; f < maxFx; f++) {
    const pill = $(`fxp-${pfx}-${f}`);
    if (!pill) continue;
    const amt = arr[f][0];
    if (amt > 0) activeCnt++;
    pill.classList.toggle('on', amt > 0);
    pill.classList.toggle('open', busShowAllFx[bi] || amt > 0 || busOpenFx[bi].has(f));
    const bar = pill.querySelector('.fx-bar i');
    if (bar) bar.style.width = `${Math.round((amt * 100) / 255)}%`;
  }
  const cntEl = $(`fx-cnt-${pfx}`);
  if (cntEl) {
    cntEl.textContent = `${activeCnt} active`;
    cntEl.className = activeCnt > 0 ? 'pill ok' : 'pill';
  }
  renderFxChainRow(scope);
  syncConsoleStrip(scope);
}

function renderBusFxCards(scope) {
  const pfx = busPrefix(scope);
  const bi = busIdx(scope);
  const grid = $(`fx-cards-${pfx}`);
  if (!grid) return;
  grid.innerHTML = '';

  const arr = getBusFxArray(scope);
  const maxFx = scope < 0 ? 13 : 16;
  const visible = [];
  for (let f = 0; f < maxFx; f++) {
    if (busShowAllFx[bi] || arr[f][0] > 0 || busOpenFx[bi].has(f)) visible.push(f);
  }
  grid.classList.toggle('hidden', visible.length === 0);
  if (visible.length === 0) return;

  for (const f of visible) {
    const meta = FX_META[f];
    const vals = arr[f];
    const isOn = vals[0] > 0;
    const canClose = !isOn && !busShowAllFx[bi];
    const card = document.createElement('div');
    card.className = 'fx-card' + (isOn ? ' on' : '');
    const tunerBadge = (scope >= 0 && f === 13) ? `<span id="tuner-pill-${scope}" class="pill">TUNER</span>` : '';
    const keyBadge = (scope >= 0 && (f === 13 || f === 14))
      ? `<span id="fx-key-pill-${scope}-${f}" class="pill">${formatEffectiveKeyPill(scope, f)}</span>`
      : '';
    card.innerHTML = `
      <div class="fx-card-hdr">
        <div class="fx-card-title">
          <span class="fx-code">[${meta.tag}]</span>
          <strong>${meta.fullName}</strong>
          ${keyBadge}
          ${tunerBadge}
        </div>
        <div class="row">
          <button class="mini-btn fx-toggle ${isOn ? 'active' : ''}">${isOn ? 'ON' : 'OFF'}</button>
          <button class="mini-btn fx-rst" title="Reset ${meta.fullName} [${meta.tag}]">&#8634;</button>
          ${canClose ? '<button class="mini-btn fx-close" title="Hide card">&times;</button>' : ''}
        </div>
      </div>
      <div class="fx-params"></div>
    `;
    card.querySelector('.fx-toggle').onclick = () => toggleFxBypass(scope, f);
    card.querySelector('.fx-rst').onclick = () => resetFxSlot(scope, f);
    const closeBtn = card.querySelector('.fx-close');
    if (closeBtn) {
      closeBtn.onclick = () => {
        busOpenFx[bi].delete(f);
        if (scope >= 0 && f === 13) {
          state.kMode = 0;
          transport.sendParam(scope, PARAM_GROUP.ACTION, f, P_ACT.FOCUS, 0);
        }
        syncFxPillsDom(scope);
        renderBusFxCards(scope);
      };
    }

    const pWrap = card.querySelector('.fx-params');
    for (let pi = 0; pi < 4; pi++) {
      const pRow = document.createElement('div');
      pRow.className = 'fx-param-row';
      const valTxt = formatFxParam(f, pi, vals[pi]);
      pRow.innerHTML = `
        <span class="fx-p-lbl" title="${meta.paramLabels[pi]}">${meta.paramLabels[pi]}</span>
        <input type="range" min="0" max="255" value="${vals[pi]}">
        <span class="fx-p-val">${valTxt}</span>
      `;
      const sl = pRow.querySelector('input');
      const vSpan = pRow.querySelector('.fx-p-val');
      const key = `fx-${scope}-${f}-${pi}`;
      wireRangeDrag(sl, key, (nv, fin) => {
        arr[f][pi] = nv;
        if (pi === 0 && nv > 0) {
          lastNonZeroAmt[bi][f] = nv;
          busOpenFx[bi].add(f);
        }
        vSpan.textContent = formatFxParam(f, pi, nv);
        if (pi === 0) {
          card.classList.toggle('on', nv > 0);
          const tb = card.querySelector('.fx-toggle');
          tb.classList.toggle('active', nv > 0);
          tb.textContent = nv > 0 ? 'ON' : 'OFF';
          syncBusCollapseDom(scope);
        }
        markDirtyLocal();
        syncFxPillsDom(scope);
        sendParamThrottled(key, scope, PARAM_GROUP.FX, f, pi, nv, fin);
      }, meta.defaults[pi]);
      pWrap.appendChild(pRow);
    }
    grid.appendChild(card);
  }
  if (scope >= 0) updateTunerDisplay();
}

function setVocWhiteKeyHeld(ch, k, down) {
  if (down) {
    if (heldWhiteKeyMask & (1 << k)) return;
    heldWhiteKeyMask |= (1 << k);
    vocKeysDom[k]?.classList.add('down');
  } else {
    if (!(heldWhiteKeyMask & (1 << k))) return;
    heldWhiteKeyMask &= ~(1 << k);
    vocKeysDom[k]?.classList.remove('down');
  }
  transport.sendParam(ch, PARAM_GROUP.VOC, k, P_VOC.WKEYS, heldWhiteKeyMask);
}

function releaseAllVocKeys() {
  if (!heldWhiteKeyMask) return;
  const ch = state.vocCh;
  heldWhiteKeyMask = 0;
  for (const btn of vocKeysDom) btn?.classList.remove('down');
  if (ch >= 0) transport.sendParam(ch, PARAM_GROUP.VOC, 0, P_VOC.WKEYS, 0);
}

function renderChannelVocoder(ch) {
  const slot = $(`voc-slot-${ch}`);
  if (!slot) return;
  const visible = state.vocCh === ch;
  slot.classList.toggle('hidden', !visible);
  if (!visible) {
    slot.innerHTML = '';
    if (state.vocCh < 0) {
      vocKeysDom = [];
      heldWhiteKeyMask = 0;
    }
    return;
  }

  const voc = state.ch[ch].voc;
  const optList = (arr, selIdx, offset = 0) =>
    arr.map((lbl, idx) => {
      const v = idx + offset;
      return `<option value="${v}" ${v === selIdx ? 'selected' : ''}>${lbl}</option>`;
    }).join('');
  const effRoot = voc.keyOvr ? voc.root : state.master.songRoot;
  const effScale = voc.keyOvr ? voc.scale : state.master.songScale;

  slot.innerHTML = `
    <div class="voc-hdr">
      <div class="row">
        <span class="voc-title">CH${ch + 1} Polyphonic Vocoder [VOC]</span>
        <span class="pill">${voc.keyOvr ? 'CH KEY' : 'SONG KEY'}</span>
        <span id="voc-notes-${ch}" class="pill">NO NOTES</span>
      </div>
      <div class="voc-controls">
        <label>Carrier <select id="voc-car-${ch}">${optList(VOC_CARRIERS, voc.carrier)}</select></label>
        <label>Chord <select id="voc-chd-${ch}">${optList(VOC_CHORDS, voc.chord)}</select></label>
        <label>Octave <select id="voc-oct-${ch}">${optList(['-1 Oct', '0 Oct', '+1 Oct'], voc.octave, -1)}</select></label>
        <label>Formant <select id="voc-fmt-${ch}">${optList(['-3', '-2', '-1', '0', '+1', '+2', '+3'], voc.formant, -3)}</select></label>
        <label>Root <select id="voc-rt-${ch}" ${voc.keyOvr ? '' : 'disabled'}>${optList(VOC_ROOTS, effRoot)}</select></label>
        <label>Scale <select id="voc-sc-${ch}" ${voc.keyOvr ? '' : 'disabled'}>${optList(VOC_SCALES, effScale)}</select></label>
        <label>Mix <input id="voc-mx-${ch}" type="range" min="0" max="255" value="${voc.mix}" style="width:78px"><b id="voc-mxv-${ch}">${Math.floor((voc.mix * 100 + 127) / 255)}%</b></label>
        <label>Release <input id="voc-rl-${ch}" type="range" min="0" max="255" value="${voc.release}" style="width:72px"><b id="voc-rlv-${ch}">${Math.floor((voc.release * 100 + 127) / 255)}%</b></label>
        <button id="voc-hld-${ch}" class="mini-btn ${state.vocHold ? 'active' : ''}">Hold [HOLD]</button>
      </div>
    </div>
    <div id="voc-keys-${ch}" class="voc-keys"></div>
  `;

  const sendVoc = (p, val) => {
    markDirtyLocal();
    transport.sendParam(ch, PARAM_GROUP.VOC, 0, p, val);
  };
  $(`voc-car-${ch}`).onchange = (e) => { voc.carrier = Number(e.target.value); sendVoc(P_VOC.CARRIER, voc.carrier); };
  $(`voc-chd-${ch}`).onchange = (e) => { voc.chord = Number(e.target.value); sendVoc(P_VOC.CHORD, voc.chord); };
  $(`voc-oct-${ch}`).onchange = (e) => { voc.octave = Number(e.target.value); syncChannelStripDom(ch); updateVocNotesDisplay(ch); sendVoc(P_VOC.OCTAVE, voc.octave); };
  $(`voc-fmt-${ch}`).onchange = (e) => { voc.formant = Number(e.target.value); sendVoc(P_VOC.FORMANT, voc.formant); };
  $(`voc-rt-${ch}`).onchange = (e) => { voc.root = Number(e.target.value); syncChannelStripDom(ch); updateVocNotesDisplay(ch); sendVoc(P_VOC.ROOT, voc.root); };
  $(`voc-sc-${ch}`).onchange = (e) => { voc.scale = Number(e.target.value); syncChannelStripDom(ch); renderChannelVocoder(ch); sendVoc(P_VOC.SCALE, voc.scale); };
  $(`voc-hld-${ch}`).onclick = () => {
    state.vocHold = !state.vocHold;
    $(`voc-hld-${ch}`).classList.toggle('active', state.vocHold);
    sendVoc(P_VOC.HOLD, state.vocHold ? 1 : 0);
  };
  wireRangeDrag($(`voc-mx-${ch}`), `voc-mix-${ch}`, (val, fin) => {
    voc.mix = val;
    $(`voc-mxv-${ch}`).textContent = `${Math.floor((val * 100 + 127) / 255)}%`;
    sendParamThrottled(`voc-mix-${ch}`, ch, PARAM_GROUP.VOC, 0, P_VOC.MIX, val, fin);
  }, 255);
  wireRangeDrag($(`voc-rl-${ch}`), `voc-rel-${ch}`, (val, fin) => {
    voc.release = val;
    $(`voc-rlv-${ch}`).textContent = `${Math.floor((val * 100 + 127) / 255)}%`;
    sendParamThrottled(`voc-rel-${ch}`, ch, PARAM_GROUP.VOC, 0, P_VOC.RELEASE, val, fin);
  }, 64);

  const keysRow = $(`voc-keys-${ch}`);
  const scaleLen = (VOC_SCALE_IVS[effScale] || VOC_SCALE_IVS[1]).length;
  vocKeysDom = [];
  for (let k = 0; k < 16; k++) {
    const btn = document.createElement('button');
    const isRoot = (k % scaleLen) === 0;
    btn.className = 'voc-key' + (isRoot ? ' root' : '') + ((heldWhiteKeyMask & (1 << k)) ? ' down' : '');
    btn.textContent = WHITE_KEY_LABELS[k];
    const press = (e) => {
      e.preventDefault();
      setVocWhiteKeyHeld(ch, k, true);
    };
    const rel = () => setVocWhiteKeyHeld(ch, k, false);
    btn.addEventListener('pointerdown', press);
    btn.addEventListener('pointerup', rel);
    btn.addEventListener('pointerleave', rel);
    btn.addEventListener('pointercancel', rel);
    keysRow.appendChild(btn);
    vocKeysDom.push(btn);
  }
  updateVocNotesDisplay(ch);
}

function updateVocNotesDisplay(ch) {
  const el = $(`voc-notes-${ch}`);
  if (!el) return;
  const activeNotes = state.vocNotes.filter((n) => n > 0);
  el.textContent = activeNotes.length
    ? activeNotes.map((n) => `${VOC_ROOTS[n % 12]}${Math.floor(n / 12) - 1}`).join(' ')
    : 'NO NOTES';
  if (state.vocCh === ch && vocKeysDom.length === 16) {
    const voc = state.ch[ch].voc;
    const effRoot = voc.keyOvr ? voc.root : state.master.songRoot;
    const effScale = voc.keyOvr ? voc.scale : state.master.songScale;
    const noteSet = new Set(activeNotes);
    for (let k = 0; k < 16; k++) {
      const midi = vocDegToMidi(effRoot, effScale, voc.octave, k);
      vocKeysDom[k]?.classList.toggle('remote-down', noteSet.has(midi));
    }
  }
}

function updateTunerDisplay() {
  for (let ch = 0; ch < 4; ch++) {
    const el = $(`tuner-pill-${ch}`);
    if (!el) continue;
    const t = state.tuner;
    if (t && t.ch === ch) {
      if (t.voiced && t.midi > 0) {
        const note = `${VOC_ROOTS[t.midi % 12]}${Math.floor(t.midi / 12) - 1}`;
        const sign = t.cents >= 0 ? '+' : '';
        el.textContent = `${note} ${sign}${t.cents}c`;
        el.className = Math.abs(t.cents) <= 5 ? 'pill ok' : 'pill warn';
      } else {
        el.textContent = 'TUNER READY';
        el.className = 'pill';
      }
    } else {
      el.textContent = 'TUNER';
      el.className = 'pill';
    }
  }
}

function syncHeaderSoloButton() {
  const btn = $('btn-clear-solos');
  if (!btn) return;
  const cnt = state.ch.filter((c) => c.solo).length;
  btn.classList.toggle('hidden', cnt === 0);
  if (cnt > 0) btn.textContent = `SOLO (${cnt}) \u00d7`;
}

function renderHeaderState() {
  const m = state.master;
  $('bpm-val').value = String(m.bpm);
  const clkBtn = $('btn-clk-play');
  if (clkBtn) {
    clkBtn.classList.toggle('active', m.bpmRunning);
    clkBtn.textContent = m.bpmRunning ? 'CLK: PLAY' : 'CLK: STOP';
  }
  const beatDot = $('beat-dot');
  if (beatDot) beatDot.classList.toggle('lit', m.bpmRunning && m.beatPhase < 64);
  if ($('song-root')) $('song-root').value = String(m.songRoot);
  if ($('song-scale')) $('song-scale').value = String(m.songScale);
  const saveBtn = $('btn-save');
  if (saveBtn) saveBtn.classList.toggle('warn', state.saveDirty);
  const batEl = $('bat-pill');
  if (batEl) batEl.textContent = `BAT ${state.sys.batteryPct}%`;
  const hwEl = $('hw-pill');
  if (hwEl) {
    const valid = state.sys.boardId >= 0 && state.sys.boardId < BOARD_NAMES.length;
    hwEl.classList.toggle('hidden', !valid);
    if (valid) hwEl.textContent = BOARD_NAMES[state.sys.boardId];
  }
  const fbEl = $('fbank-pill');
  if (fbEl) {
    const showFb = state.sys.boardId > 0;
    fbEl.classList.toggle('hidden', !showFb);
    if (showFb) {
      const fb = state.sys.faderBank & 3;
      fbEl.textContent = `F:${FADER_BANKS[fb] || 'LVL'}`;
      fbEl.classList.toggle('warn', fb > 0);
    }
  }
  syncHeaderSoloButton();
}

function syncGloModalControls() {
  if ($('glo-usb-role')) $('glo-usb-role').value = String(state.sys.usbRole);
  if ($('glo-poll-mode')) $('glo-poll-mode').value = String(state.sys.pollMode);
  if ($('glo-wifi-mode')) $('glo-wifi-mode').value = String(state.sys.wifiMode);
  if ($('glo-ble-en')) $('glo-ble-en').classList.toggle('active', state.sys.bleEnabled);
  if ($('glo-midi-clk')) $('glo-midi-clk').value = String(state.sys.midiClkMode ?? (state.sys.midiClkOn ? 1 : 0));
  if ($('glo-dac-out')) $('glo-dac-out').classList.toggle('active', state.master.dacEnabled);
  if ($('glo-scn-glide')) $('glo-scn-glide').value = String(state.sys.sceneGlide || 0);
  if ($('glo-pad-led')) $('glo-pad-led').value = String(state.sys.padLedLevel || 0);
  const plw = $('glo-pad-led-wrap');
  if (plw) plw.classList.toggle('hidden', state.sys.boardId === 0);
  const bp = $('glo-ble-peer');
  if (bp) {
    if (state.sys.bleIsCentral && state.sys.bleConnected) bp.textContent = `${state.sys.blePeerName || 'Connected'} (CTR)`;
    else if (state.sys.bleHasLast && state.sys.blePeerName) bp.textContent = `Last: ${state.sys.blePeerName}`;
    else bp.textContent = state.sys.bleConnected ? 'Peripheral' : 'None';
  }
  const bf = $('glo-ble-forget');
  if (bf) bf.disabled = !state.sys.bleHasLast;
}

function renderSysDiagTable() {
  const d = state.diag;
  const out = $('diag-summary');
  if (!out || !d) return;
  const roleStr = d.usbInHost ? 'HOST' : (d.usbDevConn ? 'PC DEV' : 'IDLE');
  let html = `
    <div class="diag-kv">
      <span>FW <b>v${d.version || '?'}</b></span>
      <span>IP <b>${d.wifiIp || '--'}</b></span>
      <span>USB <b>${roleStr}</b></span>
      <span>Hub <b>${d.hubFound ? d.hubPorts + 'P' : 'None'}</b></span>
      <span>Bus <b>${d.busLoadPct}%</b> (${d.txnsPerS} txn/s)</span>
      <span>ISR <b>${d.isrMaxUs}us</b> (${d.isrOverruns} ovr)</span>
      <span>ALNK <b>${d.alnkMaxUs}us</b></span>
      <span>Wi-Fi Clients <b>${d.wifiClients}</b></span>
    </div>
    <table><thead><tr><th>CH</th><th>Rate</th><th>Port</th><th>Deliv</th><th>Err/s</th><th>Underrun</th></tr></thead><tbody>
  `;
  for (let i = 0; i < 4; i++) {
    const ch = state.ch[i];
    const dc = d.channels[i];
    html += `<tr><td>CH${i + 1}</td><td>${ch.active ? ch.srcRate + 'Hz' : '--'}</td><td>P${ch.hubPort || '-'}</td><td>${dc.deliveryPct}%</td><td>${dc.errsPerS}</td><td>${dc.underruns}</td></tr>`;
  }
  html += '</tbody></table>';
  const sd = state.master.send;
  if (sd) {
    const srcLbl = SEND_SRCS[sd.src] || 'CH1';
    const tapLbl = SEND_TAPS[sd.tap] || 'PRE';
    const stLbl = sd.dst === 0 ? 'OFF'
      : sd.loopBlocked ? `P${sd.dst} LOOP BLOCKED`
        : sd.quarantined ? `P${sd.dst} QUARANTINED`
          : sd.active ? `P${sd.dst} ${srcLbl} ${tapLbl} · ${(sd.rate / 1000).toFixed(1)}K ${sd.channels === 1 ? 'M' : 'S'} · ${sd.txPktsS}/s (E:${sd.txErrsS} U:${sd.underruns} O:${sd.overruns})${sd.mixMinus ? ' · MIX-MINUS' : ''}`
            : `P${sd.dst} WAITING UAC OUT`;
    html += `<div class="diag-kv"><span>USB Send <b>${stLbl}</b></span></div>`;
  }
  out.innerHTML = html;
}

function populateMidiPortSelectors() {
  const ports = transport.listMidiPorts();
  const outSel = $('midi-out-sel');
  const inSel = $('midi-in-sel');
  if (!outSel || !inSel) return;
  outSel.innerHTML = '<option value="__none__">(None)</option>' +
    ports.outputs.map((p) => `<option value="${p.id}">${p.name}</option>`).join('');
  inSel.innerHTML = '<option value="__all__">All Ports</option><option value="__none__">(None)</option>' +
    ports.inputs.map((p) => `<option value="${p.id}">${p.name}</option>`).join('');
  if (transport.midiOut) outSel.value = transport.midiOut.id;
  if (transport.midiIns.length === 1) inSel.value = transport.midiIns[0].id;
}

function updateMetersLoop() {
  const decay = (cur, target) => (target >= cur ? target : Math.max(0, cur * 0.84));
  const paint = (fillEl, holdEl, cFillEl, val, holdVal) => {
    const pct = Math.min(100, (val * 100) / 255);
    const clip = `inset(0 ${(100 - pct).toFixed(1)}% 0 0)`;
    if (fillEl) fillEl.style.clipPath = clip;
    if (cFillEl) cFillEl.style.clipPath = clip;
    if (holdEl) holdEl.style.left = `${Math.min(100, (holdVal * 100) / 255).toFixed(1)}%`;
  };
  const now = performance.now();
  if (recActive && (Date.now() - lastWsMetersMs) >= 180) {
    if (recEnv.lastDecayMs === 0) {
      for (let i = 0; i < 4; i++) {
        recEnv.chL[i] = state.ch[i].peakL;
        recEnv.chR[i] = state.ch[i].peakR;
      }
      recEnv.mstL = state.master.peakL;
      recEnv.mstR = state.master.peakR;
      recEnv.lastDecayMs = now;
    } else {
      const dt = now - recEnv.lastDecayMs;
      if (dt > 0) {
        const factor = Math.pow(0.875, Math.min(200, dt) / 33);
        for (let i = 0; i < 4; i++) {
          recEnv.chL[i] = recEnv.chL[i] * factor; if (recEnv.chL[i] < 0.5) recEnv.chL[i] = 0;
          recEnv.chR[i] = recEnv.chR[i] * factor; if (recEnv.chR[i] < 0.5) recEnv.chR[i] = 0;
        }
        recEnv.mstL = recEnv.mstL * factor; if (recEnv.mstL < 0.5) recEnv.mstL = 0;
        recEnv.mstR = recEnv.mstR * factor; if (recEnv.mstR < 0.5) recEnv.mstR = 0;
        recEnv.lastDecayMs = now;
      }
    }
    for (let i = 0; i < 4; i++) {
      state.ch[i].peakL = Math.round(recEnv.chL[i]);
      state.ch[i].peakR = Math.round(recEnv.chR[i]);
      if (state.ch[i].peakL > dispPeaks.chL[i]) dispPeaks.chL[i] = state.ch[i].peakL;
      if (state.ch[i].peakR > dispPeaks.chR[i]) dispPeaks.chR[i] = state.ch[i].peakR;
    }
    state.master.peakL = Math.round(recEnv.mstL);
    state.master.peakR = Math.round(recEnv.mstR);
    if (state.master.peakL > dispPeaks.mstL) dispPeaks.mstL = state.master.peakL;
    if (state.master.peakR > dispPeaks.mstR) dispPeaks.mstR = state.master.peakR;
  }
  const md = meterDom;
  if (md) {
    for (let i = 0; i < 4; i++) {
      dispPeaks.chL[i] = decay(dispPeaks.chL[i], state.ch[i].peakL);
      dispPeaks.chR[i] = decay(dispPeaks.chR[i], state.ch[i].peakR);
      if (dispPeaks.chL[i] >= dispPeaks.chHoldL[i]) {
        dispPeaks.chHoldL[i] = dispPeaks.chL[i];
        holdTimers.chL[i] = now + 900;
      } else if (now > holdTimers.chL[i]) {
        dispPeaks.chHoldL[i] *= 0.9;
      }
      if (dispPeaks.chR[i] >= dispPeaks.chHoldR[i]) {
        dispPeaks.chHoldR[i] = dispPeaks.chR[i];
        holdTimers.chR[i] = now + 900;
      } else if (now > holdTimers.chR[i]) {
        dispPeaks.chHoldR[i] *= 0.9;
      }
      const mc = md.ch[i];
      paint(mc.fillL, mc.holdL, mc.cFillL, dispPeaks.chL[i], dispPeaks.chHoldL[i]);
      paint(mc.fillR, mc.holdR, mc.cFillR, dispPeaks.chR[i], dispPeaks.chHoldR[i]);
      if (state.ch[i].peakL >= 250 || state.ch[i].peakR >= 250) {
        clipUntil.ch[i] = now + 500;
      }
      mc.clip?.classList.toggle('hidden', now > clipUntil.ch[i]);
    }
    dispPeaks.mstL = decay(dispPeaks.mstL, state.master.peakL);
    dispPeaks.mstR = decay(dispPeaks.mstR, state.master.peakR);
    if (dispPeaks.mstL >= dispPeaks.mstHoldL) { dispPeaks.mstHoldL = dispPeaks.mstL; holdTimers.mstL = now + 900; }
    else if (now > holdTimers.mstL) dispPeaks.mstHoldL *= 0.9;
    if (dispPeaks.mstR >= dispPeaks.mstHoldR) { dispPeaks.mstHoldR = dispPeaks.mstR; holdTimers.mstR = now + 900; }
    else if (now > holdTimers.mstR) dispPeaks.mstHoldR *= 0.9;
    paint(md.mst.fillL, md.mst.holdL, md.mst.cFillL, dispPeaks.mstL, dispPeaks.mstHoldL);
    paint(md.mst.fillR, md.mst.holdR, md.mst.cFillR, dispPeaks.mstR, dispPeaks.mstHoldR);

    if (layoutMode === 'console') {
      const paintV = (pfx, l, r, hl, hr) => {
        const setV = (id, hid, v, hv) => {
          const el = $(id);
          if (el) el.style.clipPath = `inset(${(100 - Math.min(100, (v * 100) / 255)).toFixed(1)}% 0 0 0)`;
          const h = $(hid);
          if (h) h.style.bottom = `${Math.min(100, (hv * 100) / 255).toFixed(1)}%`;
        };
        setV(`vm-${pfx}-l`, `vmh-${pfx}-l`, l, hl);
        setV(`vm-${pfx}-r`, `vmh-${pfx}-r`, r, hr);
      };
      for (let i = 0; i < 4; i++) {
        paintV(String(i), dispPeaks.chL[i], dispPeaks.chR[i], dispPeaks.chHoldL[i], dispPeaks.chHoldR[i]);
      }
      paintV('m', dispPeaks.mstL, dispPeaks.mstR, dispPeaks.mstHoldL, dispPeaks.mstHoldR);
      $('cclip-m')?.classList.toggle('hidden', !state.master.clip);
    }

    if (monBit >= 0) {
      drawEqCanvas(monBit === 0 ? SCOPE.MASTER : monBit - 1);
    }
    if (viewMode !== 'bbs') {
      renderLcdCanvas($('lcd-canvas'), state, dispPeaks, {
        mode: lcdMode,
        connected: transport.mode !== 'DISCONNECTED',
      }, now);
    }
    const lcdTechActive = viewMode !== 'bbs' && ((lcdMode === 'auto' ? (state.sys.uiScreen || 0) : Number(lcdMode)) === 1);
    if (now - lastDiagReqMs > 2000 && ((md.modalGlo && !md.modalGlo.classList.contains('hidden')) || lcdTechActive)) {
      lastDiagReqMs = now;
      transport.sendSyncReq();
    }
  }
  requestAnimationFrame(updateMetersLoop);
}

const MIDI_WHITE_KEYS = [0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26];
const MIDI_BLACK_KEYS = [
  [1, 0], [3, 1], [5, 2], [8, 4], [10, 5], [13, 7], [15, 8], [17, 9], [20, 11], [22, 12], [25, 14],
];

function midiKeyToNote(portIdx, keyIdx) {
  const mp = state.midi.ports[portIdx];
  let note;
  if (mp.keyMode === 1) {
    const deg = MIDI_WHITE_KEYS.indexOf(keyIdx);
    if (deg < 0) return -1;
    note = vocDegToMidi(state.master.songRoot, state.master.songScale, mp.oct, deg);
  } else {
    note = 53 + keyIdx + mp.oct * 12;
    if (mp.keyMode === 2 && state.master.songScale !== 0) {
      const iv = VOC_SCALE_IVS[state.master.songScale] || VOC_SCALE_IVS[1];
      const root = state.master.songRoot % 12;
      const rel = (((note - root) % 12) + 12) % 12;
      let delta = 0;
      outer: for (let dist = 0; dist <= 6; dist++) {
        const cands = dist === 0 ? [0] : [-dist, dist];
        for (const d of cands) {
          const pc = (((rel + d) % 12) + 12) % 12;
          if (iv.includes(pc)) { delta = d; break outer; }
        }
      }
      note += delta;
    }
  }
  return Math.max(0, Math.min(127, note));
}

function releaseAllMidiNotes() {
  if (!heldMidiNotes.size) return;
  const ap = state.midi.activePort;
  for (const [, note] of heldMidiNotes) {
    transport.sendParam(ap, PARAM_GROUP.MIDI, note, P_MIDI.NOTE, 0);
  }
  heldMidiNotes.clear();
  document.querySelectorAll('#midi-deck .midi-wkey.down, #midi-deck .midi-bkey.down')
    .forEach((el) => el.classList.remove('down'));
}

function syncRecTopButton() {
  $('rec-top-dot')?.classList.toggle('live', recActive);
  $('btn-rec-deck')?.classList.toggle('active', recDeckOpen || recActive);
  const lbl = $('rec-top-lbl');
  if (!lbl) return;
  if (recActive) {
    const s = Math.max(0, Math.floor((Date.now() - recStartMs) / 1000));
    lbl.textContent = `REC ${Math.floor(s / 60)}:${String(s % 60).padStart(2, '0')}`;
  } else {
    lbl.textContent = 'REC';
  }
}

function formatRecStats() {
  const ds = Math.max(0, (Date.now() - recStartMs) / 1000);
  const mm = Math.floor(ds / 60);
  const ss = Math.floor(ds % 60);
  const tenths = Math.floor((ds * 10) % 10);
  return {
    time: `${mm}:${String(ss).padStart(2, '0')}.${tenths}`,
    mb: (recBytes / (1024 * 1024)).toFixed(2),
  };
}

function updateRecLiveDom() {
  syncRecTopButton();
  if (!recDeckOpen) return;
  const st = formatRecStats();
  const tEl = $('rec-time');
  const bEl = $('rec-mb');
  const dEl = $('rec-drops');
  if (tEl) tEl.textContent = st.time;
  if (bEl) bEl.textContent = `${st.mb} MB`;
  if (dEl) {
    dEl.textContent = `Drops: ${recDrops}`;
    dEl.classList.toggle('warn', recDrops > 0);
  }
}

function syncSmartRecMask() {
  let activeBits = 0;
  let activeCnt = 0;
  for (let ch = 0; ch < 4; ch++) {
    if (state.ch[ch]?.active) {
      activeBits |= (1 << (ch + 1));
      activeCnt++;
    }
  }
  if (activeCnt === 0) {
    recMask = 1; // Master fallback when no USB audio devices are active
  } else if (activeCnt <= 3) {
    recMask = 1 | activeBits; // Master + all active channels
  } else {
    recMask = activeBits; // 4 active channels (skip Master by default for Wi-Fi headroom)
  }
}

function effectiveRecMonoMask() {
  let out = 0;
  for (let b = 0; b < 5; b++) {
    const bit = 1 << b;
    const isMono = (recMonoTouched & bit)
      ? Boolean(recMonoMask & bit)
      : (b === 0
        ? Boolean(state.master.mono)
        : (state.ch[b - 1]?.srcChannels === 1 || state.ch[b - 1]?.inMode !== 0));
    if (isMono) out |= bit;
  }
  return out;
}

function renderRecDeck() {
  const deck = $('rec-deck');
  if (!deck) return;
  syncRecTopButton();
  deck.classList.toggle('hidden', !recDeckOpen);
  if (!recDeckOpen) return;

  const isHttps = typeof location !== 'undefined' && location.protocol === 'https:';
  const isSoftAp = state.sys.wifiMode === 1
    || (typeof location !== 'undefined' && location.hostname === '192.168.4.1');
  const effMono = effectiveRecMonoMask();
  let tracks = 0;
  let frameBytes = 0;
  for (let b = 0; b < 5; b++) {
    const bit = 1 << b;
    if (recMask & bit) {
      tracks++;
      frameBytes += (effMono & bit) ? 2 : 4;
    }
  }
  const kbsNum = frameBytes * 44.1;
  const warnSoftAp = isSoftAp && kbsNum > 550;
  const warnStaHigh = !isSoftAp && kbsNum > 750;
  const kbs = kbsNum.toFixed(1);
  const st = formatRecStats();
  const names = ['MST', 'CH1', 'CH2', 'CH3', 'CH4'];
  const pills = names.map((nm, b) => {
    const bit = 1 << b;
    const on = Boolean(recMask & bit);
    const isMono = Boolean(effMono & bit);
    const c = b === 0 ? null : state.ch[b - 1];
    const live = b === 0 ? true : Boolean(c?.active);
    const devNm = (live && c?.name) ? c.name : '';
    const autoHint = b > 0 && !(recMonoTouched & bit) && (c?.srcChannels === 1 || c?.inMode !== 0) ? ' (auto)' : '';
    const tip = b === 0
      ? `Master Mix \u00b7 ${isMono ? 'Mono' : 'Stereo'}`
      : (live ? `${formatSourceTooltip(c)} \u00b7 Rec ${isMono ? 'Mono' : 'Stereo'}${autoHint}` : 'No USB audio device \u2014 click to arm anyway');
    return `<button class="rec-pill ${on ? 'active' : ''} ${live ? '' : 'empty'}" data-rec-bit="${b}" title="${escHtml(tip)}" ${recActive ? 'disabled' : ''}>` +
      `<span class="dot ${live ? 'on' : ''}"></span>${nm}` +
      (devNm ? `<span class="rec-dev">${escHtml(devNm)}</span>` : '') +
      `<span class="chm ${isMono ? 'mo' : ''}" data-rec-mono="${b}" title="Toggle Stereo / Mono${autoHint}">${isMono ? 'MO' : 'ST'}</span></button>`;
  }).join('');

  const recGoLbl = recActive ? '&#9632; Stop &amp; Save' : (recWaitingClk ? 'Waiting for CLK...' : '&#9679; Record');
  const peakDb = (v) => (v <= 0 ? '-\u221E' : `${(20 * Math.log10(v / 255)).toFixed(1)}dB`);
  const ribbonsHtml = (recActive && recLastDemux)
    ? `<div class="rec-row">${recLastDemux.trackNames.map((tn, ti) =>
      `<div class="row" style="gap:4px"><span class="muted">${tn.toUpperCase()}</span><canvas class="rec-ribbon" id="rec-rib-${ti}" width="120" height="20"></canvas><span class="muted" id="rec-pk-${ti}">${peakDb(recLastDemux.trackMaxPeak[ti] || 0)}</span></div>`
    ).join('')}</div>`
    : '';
  const lastTakeHtml = (lastTake && !recActive)
    ? `<div class="rec-take-bar"><span>Last take: <b>${escHtml(lastTake.filename)}</b> (${lastTake.secs}s · ${lastTake.tracks}t · ${lastTake.drops} drops)</span>` +
    `<button class="mini-btn" id="btn-take-play">${auditionSrc ? '&#9632; Stop' : '&#9654; Audition'}</button>` +
    `<button class="mini-btn" id="btn-take-dl">&#11015; Download</button>` +
    `<button class="mini-btn" id="btn-take-clr">&times;</button></div>`
    : '';

  deck.innerHTML =
    `<div class="rec-row" style="justify-content:space-between">` +
    `<div class="rec-row"><strong>Lossless Recorder</strong><span class="muted">44.1 kHz / 16-bit WAV</span>` +
    `<input id="rec-prefix" type="text" maxlength="32" value="${escHtml(recPrefix)}" placeholder="take-name" style="width:120px;padding:2px 5px;font-size:10px" ${recActive ? 'disabled' : ''}></div>` +
    `<div class="rec-row">` +
    `<span class="pill ${warnSoftAp || warnStaHigh ? 'warn' : ''}">${tracks} track${tracks === 1 ? '' : 's'} · ${kbs} KB/s</span>` +
    (recActive ? `<span id="rec-time" class="pill warn">${st.time}</span><span id="rec-mb" class="pill">${st.mb} MB</span>` : '') +
    `<span id="rec-drops" class="pill ${recDrops > 0 ? 'warn' : ''}">Drops: ${recDrops}</span>` +
    `</div>` +
    `</div>` +
    `<div class="rec-row">${pills}` +
    `<button class="mini-btn" id="btn-rec-mst" ${recActive ? 'disabled' : ''}>Master</button>` +
    `<button class="mini-btn" id="btn-rec-all" ${recActive ? 'disabled' : ''}>All Active</button>` +
    `<button class="mini-btn ${recTap === 'post' ? 'active' : ''}" data-rec-tap="post" ${recActive ? 'disabled' : ''}>Post-Fader</button>` +
    `<button class="mini-btn ${recTap === 'pre' ? 'active' : ''}" data-rec-tap="pre" ${recActive ? 'disabled' : ''}>Pre-Fader</button>` +
    `<button class="mini-btn ${recSyncClk ? 'active' : ''}" id="btn-rec-sync" title="Arm recording to start on next CLK Play or Beat 1" ${recActive ? 'disabled' : ''}>Sync CLK</button>` +
    `<button id="btn-rec-go" class="rec-btn ${recActive || recWaitingClk ? 'active' : ''}" style="margin-left:auto" ${isHttps || tracks === 0 ? 'disabled' : ''}>${recGoLbl}</button>` +
    `</div>` +
    ribbonsHtml + lastTakeHtml +
    (warnSoftAp ? `<div class="muted" style="color:#ffd080">Tip: ${kbs} KB/s is near SoftAP peak — switch mono sources to MO (saves 88 KB/s each) or use STA / USB-NCM.</div>` : '') +
    (warnStaHigh ? `<div class="muted" style="color:#ffd080">Tip: ${kbs} KB/s is high for 2.4 GHz Wi-Fi — switch mono sources to MO or drop unused tracks if drops occur.</div>` : '') +
    (isHttps ? `<div class="muted" style="color:#ffd080">Direct recording requires same-origin HTTP on SUM-1: open <a href="http://sum1.local/" style="color:var(--mint)">http://sum1.local</a>, <a href="http://192.168.4.1/" style="color:var(--mint)">http://192.168.4.1</a>, or USB-NCM <a href="http://192.168.8.1/" style="color:var(--mint)">http://192.168.8.1</a>.</div>` : '') +
    (recError ? `<div class="muted" style="color:#ff8a97">${recError}</div>` : '');

  deck.querySelectorAll('[data-rec-mono]').forEach((el) => {
    el.onclick = (e) => {
      e.stopPropagation();
      if (recActive) return;
      const b = Number(el.dataset.recMono);
      const bit = 1 << b;
      const curMono = Boolean(effectiveRecMonoMask() & bit);
      recMonoTouched |= bit;
      if (curMono) recMonoMask &= ~bit;
      else recMonoMask |= bit;
      recError = '';
      renderRecDeck();
    };
  });
  deck.querySelectorAll('[data-rec-bit]').forEach((btn) => {
    btn.onclick = () => {
      if (recActive) return;
      recMaskTouched = true;
      const b = Number(btn.dataset.recBit);
      const next = recMask ^ (1 << b);
      if (next !== 0) recMask = next;
      recError = '';
      renderRecDeck();
    };
  });
  deck.querySelector('#btn-rec-mst')?.addEventListener('click', () => {
    if (recActive) return;
    recMaskTouched = true;
    recMask = 1;
    renderRecDeck();
  });
  deck.querySelector('#btn-rec-all')?.addEventListener('click', () => {
    if (recActive) return;
    recMaskTouched = true;
    let m = 1;
    for (let ch = 0; ch < 4; ch++) {
      if (state.ch[ch]?.active) m |= (1 << (ch + 1));
    }
    recMask = m;
    renderRecDeck();
  });
  deck.querySelectorAll('[data-rec-tap]').forEach((btn) => {
    btn.onclick = () => {
      if (recActive) return;
      recTap = btn.dataset.recTap === 'pre' ? 'pre' : 'post';
      renderRecDeck();
    };
  });
  deck.querySelector('#rec-prefix')?.addEventListener('input', (e) => {
    recPrefix = e.target.value;
  });
  deck.querySelector('#btn-rec-sync')?.addEventListener('click', () => {
    if (recActive) return;
    recSyncClk = !recSyncClk;
    if (!recSyncClk) recWaitingClk = false;
    renderRecDeck();
  });
  deck.querySelector('#btn-take-dl')?.addEventListener('click', () => {
    if (lastTake) triggerDownload(lastTake.blob, lastTake.filename);
  });
  deck.querySelector('#btn-take-clr')?.addEventListener('click', () => {
    if (auditionSrc) { try { auditionSrc.stop(); } catch { } auditionSrc = null; }
    lastTake = null;
    renderRecDeck();
  });
  deck.querySelector('#btn-take-play')?.addEventListener('click', () => {
    if (auditionSrc) {
      try { auditionSrc.stop(); } catch { }
      auditionSrc = null;
      renderRecDeck();
      return;
    }
    if (!lastTake || !lastTake.chunks.length) return;
    const Ctor = window.AudioContext || window.webkitAudioContext;
    if (!Ctor) return;
    if (!auditionCtx) auditionCtx = new Ctor({ sampleRate: lastTake.sr });
    if (auditionCtx.state === 'suspended') auditionCtx.resume().catch(() => { });
    const totalFrames = lastTake.totalFrames;
    const ch = lastTake.channels[0] === 1 ? 1 : 2;
    const ab = auditionCtx.createBuffer(ch, totalFrames, lastTake.sr);
    const dL = ab.getChannelData(0);
    const dR = ch === 2 ? ab.getChannelData(1) : null;
    let pos = 0;
    for (const part of lastTake.chunks[0]) {
      const dv = new DataView(part.buffer, part.byteOffset, part.byteLength);
      const nf = Math.floor(part.byteLength / (ch * 2));
      for (let i = 0; i < nf && pos < totalFrames; i++, pos++) {
        if (ch === 1) dL[pos] = dv.getInt16(i * 2, true) / 32768;
        else { dL[pos] = dv.getInt16(i * 4, true) / 32768; dR[pos] = dv.getInt16(i * 4 + 2, true) / 32768; }
      }
    }
    const src = auditionCtx.createBufferSource();
    src.buffer = ab;
    src.connect(auditionCtx.destination);
    src.onended = () => { if (auditionSrc === src) { auditionSrc = null; renderRecDeck(); } };
    auditionSrc = src;
    src.start();
    renderRecDeck();
  });
  deck.querySelector('#btn-rec-go')?.addEventListener('click', () => {
    if (recActive) {
      stopAudioRecording();
    } else if (recWaitingClk) {
      recWaitingClk = false;
      renderRecDeck();
    } else if (recSyncClk) {
      recWaitingClk = true;
      showToast('Armed — waiting for CLK edge...');
      renderRecDeck();
    } else {
      startAudioRecording();
    }
  });
  syncMonitorButtons();
  drawRecRibbons();
}

function drawRecRibbons() {
  if (!recActive || !recLastDemux) return;
  for (let ti = 0; ti < recLastDemux.numTracks; ti++) {
    const cv = $(`rec-rib-${ti}`);
    if (!cv) continue;
    const ctx = cv.getContext('2d');
    if (!ctx) continue;
    const w = cv.width, h = cv.height;
    ctx.fillStyle = '#090e12';
    ctx.fillRect(0, 0, w, h);
    const peaks = recLastDemux.trackPeaks[ti] || [];
    const bw = w / 90;
    for (let i = 0; i < peaks.length; i++) {
      const p = peaks[i];
      const bh = Math.max(1, Math.round((p / 255) * (h - 2)));
      ctx.fillStyle = p >= 250 ? '#ff4558' : (p >= 200 ? '#ffb400' : '#38e8b8');
      ctx.fillRect(Math.floor(i * bw), Math.floor((h - bh) / 2), Math.max(1, Math.ceil(bw) - 1), bh);
    }
    const pkEl = $(`rec-pk-${ti}`);
    if (pkEl) {
      const mp = recLastDemux.trackMaxPeak[ti] || 0;
      pkEl.textContent = mp <= 0 ? '-\u221E' : `${(20 * Math.log10(mp / 255)).toFixed(1)}dB`;
      pkEl.style.color = mp >= 250 ? '#ff5454' : '';
    }
  }
}

function monBtnForBit(bit) {
  return bit === 0 ? $('mst-mon') : $(`ch-mon-${bit - 1}`);
}

function syncMonitorButtons() {
  const isHttps = typeof location !== 'undefined' && location.protocol === 'https:';
  for (let b = 0; b < 5; b++) {
    const btn = monBtnForBit(b);
    if (!btn) continue;
    const isOn = (monBit === b);
    btn.classList.toggle('active', isOn);
    if (isHttps) {
      btn.disabled = true;
      btn.classList.add('unavail');
      btn.title = 'Direct monitoring requires HTTP on SUM-1 (http://sum1.local or http://192.168.4.1)';
    } else if (recActive) {
      const armed = Boolean(recMask & (1 << b));
      btn.disabled = !armed;
      btn.classList.toggle('unavail', !armed);
      btn.title = armed
        ? 'Monitor this track live from the recording stream (zero extra Wi-Fi traffic)'
        : 'Arm this track before recording to monitor it during a take';
    } else {
      btn.disabled = false;
      btn.classList.remove('unavail');
      const label = b === 0 ? 'Master' : `CH${b}`;
      btn.title = `Live monitor ${label} audio in browser (~80 ms Wi-Fi buffer)`;
    }
    const cb = $(b === 0 ? 'cmon-m' : `cmon-${b - 1}`);
    if (cb) {
      cb.classList.toggle('active', isOn);
      cb.disabled = btn.disabled;
      cb.classList.toggle('unavail', btn.classList.contains('unavail'));
      cb.title = btn.title;
    }
  }
}

async function stopStandaloneMonitor() {
  const ac = monAbort;
  const pr = monPromise;
  monAbort = null;
  monPromise = null;
  if (ac) {
    try { ac.abort(); } catch { /* noop */ }
  }
  if (pr) {
    try { await pr; } catch { /* noop */ }
  }
}

async function stopMonitor() {
  monBit = -1;
  monInline = false;
  audioMon.stop();
  syncMonitorButtons();
  await stopStandaloneMonitor();
}

async function toggleMonitor(bit) {
  const isHttps = typeof location !== 'undefined' && location.protocol === 'https:';
  if (isHttps) {
    showToast('Monitoring requires HTTP on SUM-1 (http://sum1.local or http://192.168.4.1)');
    return;
  }
  if (monBit === bit) {
    await stopMonitor();
    return;
  }
  if (recActive) {
    if (!(recMask & (1 << bit))) return;
    const ti = recHeader?.trackBits ? recHeader.trackBits.indexOf(bit) : -1;
    const ch = (ti >= 0 && recHeader?.trackChannels?.[ti]) ? recHeader.trackChannels[ti] : 2;
    audioMon.start(recHeader?.sampleRate || 44100, ch);
    monBit = bit;
    monInline = true;
    syncMonitorButtons();
    return;
  }

  const effMono = effectiveRecMonoMask();
  const bitMask = 1 << bit;
  const isMono = Boolean(effMono & bitMask);
  audioMon.start(44100, isMono ? 1 : 2);
  await stopStandaloneMonitor();

  const ac = new AbortController();
  monAbort = ac;
  monBit = bit;
  monInline = false;
  syncMonitorButtons();

  const url = `/api/rec?mask=${bitMask}&mono=${isMono ? bitMask : 0}&tap=post`;
  const run = (async () => {
    let hdrBuf = new Uint8Array(0);
    let hdr = null;
    try {
      const resp = await fetch(url, { cache: 'no-store', signal: ac.signal });
      if (!resp.ok || !resp.body) {
        if (monAbort === ac) showToast(`Monitor failed (HTTP ${resp.status})`);
        return;
      }
      const reader = resp.body.getReader();
      while (true) {
        const { value, done } = await reader.read();
        if (done) break;
        if (!value || value.length === 0) continue;
        if (!hdr) {
          const merged = new Uint8Array(hdrBuf.length + value.length);
          merged.set(hdrBuf, 0);
          merged.set(value, hdrBuf.length);
          if (merged.length < REC_HEADER_BYTES) {
            hdrBuf = merged;
            continue;
          }
          hdr = parseRecHeader(merged.subarray(0, REC_HEADER_BYTES));
          if (!hdr) {
            if (monAbort === ac) showToast('Invalid S1R1 monitor header');
            break;
          }
          audioMon.start(hdr.sampleRate || 44100, hdr.trackChannels[0] || 2);
          if (merged.length > REC_HEADER_BYTES) {
            audioMon.pushPcm(merged.subarray(REC_HEADER_BYTES));
          }
        } else {
          audioMon.pushPcm(value);
        }
      }
    } catch (err) {
      if (err?.name !== 'AbortError' && monAbort === ac) {
        showToast(`Monitor error: ${err?.message || err}`);
      }
    } finally {
      if (monAbort === ac) {
        monAbort = null;
        monPromise = null;
        if (!monInline && monBit === bit) {
          audioMon.stop();
          monBit = -1;
          syncMonitorButtons();
        }
      }
    }
  })();
  monPromise = run;
}

function triggerDownload(blob, filename) {
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  a.href = url;
  a.download = filename;
  document.body.appendChild(a);
  a.click();
  setTimeout(() => {
    a.remove();
    URL.revokeObjectURL(url);
  }, 5000);
}

function stopAudioRecording() {
  if (recAbort) {
    try { recAbort.abort(); } catch { /* noop */ }
  }
}

function updateMetersFromRecDemux(demux, hdr) {
  if (!demux || !hdr || (Date.now() - lastWsMetersMs) < 180) return;
  if (recEnv.lastDecayMs === 0) {
    for (let i = 0; i < 4; i++) {
      recEnv.chL[i] = state.ch[i].peakL;
      recEnv.chR[i] = state.ch[i].peakR;
    }
    recEnv.mstL = state.master.peakL;
    recEnv.mstR = state.master.peakR;
    recEnv.lastDecayMs = performance.now();
  }
  let anySolo = false;
  for (let i = 0; i < 4; i++) {
    if (state.ch[i].active && state.ch[i].solo) {
      anySolo = true;
      break;
    }
  }
  const audChunks = [];
  const audChs = [];
  const mask = hdr.mask || 0;
  for (let ti = 0; ti < hdr.numTracks; ti++) {
    const arr = demux.chunks[ti];
    if (!arr || arr.length === 0) continue;
    const chunk = arr[arr.length - 1];
    const chCount = hdr.trackChannels[ti];
    const pk = measurePcmPeak(chunk, chCount);
    const bit = hdr.trackBits[ti];
    if (bit === 0) {
      if (pk.l > recEnv.mstL) recEnv.mstL = pk.l;
      if (pk.r > recEnv.mstR) recEnv.mstR = pk.r;
      if (pk.l > dispPeaks.mstL) dispPeaks.mstL = pk.l;
      if (pk.r > dispPeaks.mstR) dispPeaks.mstR = pk.r;
    } else if (bit >= 1 && bit <= 4) {
      const ch = bit - 1;
      if (pk.l > recEnv.chL[ch]) recEnv.chL[ch] = pk.l;
      if (pk.r > recEnv.chR[ch]) recEnv.chR[ch] = pk.r;
      if (pk.l > dispPeaks.chL[ch]) dispPeaks.chL[ch] = pk.l;
      if (pk.r > dispPeaks.chR[ch]) dispPeaks.chR[ch] = pk.r;
      const audible = !state.ch[ch].mute && (!anySolo || state.ch[ch].solo);
      if (audible) {
        audChunks.push(chunk);
        audChs.push(chCount);
      }
    }
  }
  if (!(mask & 1) && audChunks.length > 0) {
    const mpk = measureMixPeak(audChunks, audChs, state.master);
    if (mpk.l > recEnv.mstL) recEnv.mstL = mpk.l;
    if (mpk.r > recEnv.mstR) recEnv.mstR = mpk.r;
    if (mpk.l > dispPeaks.mstL) dispPeaks.mstL = mpk.l;
    if (mpk.r > dispPeaks.mstR) dispPeaks.mstR = mpk.r;
  }
}

async function startAudioRecording() {
  if (recActive || recMask === 0) return;
  const prevMonBit = monBit;
  if (monAbort) {
    await stopStandaloneMonitor();
  }
  if (prevMonBit >= 0 && (recMask & (1 << prevMonBit))) {
    monBit = prevMonBit;
    monInline = true;
  } else {
    monBit = -1;
    monInline = false;
    audioMon.stop();
  }
  recError = '';
  recBytes = 0;
  recDrops = 0;
  recHeader = null;
  recStartMs = Date.now();
  recAbort = new AbortController();
  recActive = true;
  transport.setWsWatchdogPaused(true);
  renderRecDeck();

  recTimer = setInterval(updateRecLiveDom, 150);
  recStatusTimer = setInterval(async () => {
    try {
      const r = await fetch('/api/status', { cache: 'no-store' });
      if (r.ok) {
        const j = await r.json();
        if (typeof j.rec_drops === 'number') recDrops = j.rec_drops;
      }
    } catch { /* ignore transient status poll error */ }
  }, 4000);

  let demux = null;
  let hdrBuf = new Uint8Array(0);
  const stamp = formatRecStamp();
  const tap = recTap;
  const mono = effectiveRecMonoMask() & recMask;

  try {
    const resp = await fetch(`/api/rec?mask=${recMask}&mono=${mono}&tap=${tap}`, {
      cache: 'no-store',
      signal: recAbort.signal,
    });
    if (!resp.ok || !resp.body) {
      recError = `Recorder failed (HTTP ${resp.status})`;
      showToast(recError);
      return;
    }
    const reader = resp.body.getReader();
    while (true) {
      const { value, done } = await reader.read();
      if (done) break;
      if (!value || value.length === 0) continue;
      if (!demux) {
        const merged = new Uint8Array(hdrBuf.length + value.length);
        merged.set(hdrBuf, 0);
        merged.set(value, hdrBuf.length);
        if (merged.length < REC_HEADER_BYTES) {
          hdrBuf = merged;
          continue;
        }
        const hdr = parseRecHeader(merged.subarray(0, REC_HEADER_BYTES));
        if (!hdr) {
          recError = 'Invalid S1R1 stream header';
          showToast(recError);
          break;
        }
        recHeader = hdr;
        demux = new RecDemuxer(hdr);
        recLastDemux = demux;
        renderRecDeck();
        if (merged.length > REC_HEADER_BYTES) {
          const got = demux.push(merged.subarray(REC_HEADER_BYTES));
          recBytes = demux.totalBytes;
          if (got > 0) {
            updateMetersFromRecDemux(demux, hdr);
            if (monInline && monBit >= 0) {
              const ti = hdr.trackBits ? hdr.trackBits.indexOf(monBit) : -1;
              if (ti >= 0) {
                audioMon.start(hdr.sampleRate || 44100, hdr.trackChannels[ti] || 2);
                audioMon.pushPcm(demux.chunks[ti][demux.chunks[ti].length - 1]);
              }
            }
          }
        }
      } else {
        const got = demux.push(value);
        recBytes = demux.totalBytes;
        if (got > 0) {
          if (recHeader) updateMetersFromRecDemux(demux, recHeader);
          drawRecRibbons();
          if (monInline && monBit >= 0 && recHeader) {
            const ti = recHeader.trackBits ? recHeader.trackBits.indexOf(monBit) : -1;
            if (ti >= 0) {
              audioMon.start(recHeader.sampleRate || 44100, recHeader.trackChannels[ti] || 2);
              audioMon.pushPcm(demux.chunks[ti][demux.chunks[ti].length - 1]);
            }
          }
        }
      }
    }
  } catch (err) {
    if (err?.name !== 'AbortError') {
      recError = `Stream error: ${err?.message || err}`;
      showToast(recError);
    }
  } finally {
    clearInterval(recTimer);
    clearInterval(recStatusTimer);
    recTimer = null;
    recStatusTimer = null;
    recAbort = null;
    recActive = false;
    recHeader = null;
    recLastDemux = null;
    recEnv.lastDecayMs = 0;
    if (monInline) {
      monInline = false;
      monBit = -1;
      audioMon.stop();
    }
    transport.setWsWatchdogPaused(false);

    if (demux && demux.totalFrames > 0) {
      try {
        const r = await fetch('/api/status', { cache: 'no-store' });
        if (r.ok) {
          const j = await r.json();
          if (typeof j.rec_drops === 'number') recDrops = j.rec_drops;
        }
      } catch { /* keep last observed recDrops */ }
      const sr = demux.header.sampleRate || 44100;
      const secs = (demux.totalFrames / sr).toFixed(1);
      const pfx = sanitizeTakePrefix(recPrefix);
      if (demux.numTracks === 1) {
        const pcmBytes = demux.trackPcmBytes(0);
        const ch = demux.trackChannels[0];
        const name = `${pfx}-${demux.trackNames[0]}-${stamp}.wav`;
        const parts = buildWavBlobParts(demux.chunks[0], pcmBytes, sr, ch);
        const blob = new Blob(parts, { type: 'audio/wav' });
        lastTake = { filename: name, blob, secs, tracks: 1, drops: recDrops, chunks: [demux.chunks[0]], channels: [ch], sr, totalFrames: demux.totalFrames };
        triggerDownload(blob, name);
        showToast(`Saved ${name} (${secs}s, ${recDrops} drops)`);
      } else {
        const entries = demux.trackNames.map((tn, idx) => {
          const pcmBytes = demux.trackPcmBytes(idx);
          const ch = demux.trackChannels[idx];
          return {
            name: `${pfx}-${tn}-${stamp}.wav`,
            parts: buildWavBlobParts(demux.chunks[idx], pcmBytes, sr, ch),
            size: 44 + pcmBytes,
          };
        });
        const zipName = `${pfx}-${stamp}.zip`;
        const blob = new Blob(buildStoreZipParts(entries), { type: 'application/zip' });
        lastTake = { filename: zipName, blob, secs, tracks: demux.numTracks, drops: recDrops, chunks: [demux.chunks[0]], channels: [demux.trackChannels[0]], sr, totalFrames: demux.totalFrames };
        triggerDownload(blob, zipName);
        showToast(`Saved ${zipName} (${demux.numTracks} stems, ${secs}s, ${recDrops} drops)`);
      }
    }
    renderRecDeck();
  }
}

function syncMidiTopDot() {
  const anyConn = state.midi.ports.some((p) => p.connected);
  $('midi-top-dot')?.classList.toggle('live', anyConn);
  $('btn-midi-deck')?.classList.toggle('active', midiDeckOpen);
}

function renderMidiDeck() {
  const deck = $('midi-deck');
  if (!deck) return;
  syncMidiTopDot();
  deck.classList.toggle('hidden', !midiDeckOpen);
  if (!midiDeckOpen) return;

  const mm = state.midi;
  const ap = mm.activePort;
  const mp = mm.ports[ap];
  const esc = (s) => String(s || '').replace(/[&<>"]/g, '');
  const opt = (arr, sel, off = 0) =>
    arr.map((t, i) => `<option value="${i + off}" ${i + off === sel ? 'selected' : ''}>${t}</option>`).join('');

  const tabsHtml = mm.ports.map((p, i) => {
    const lbl = p.name ? esc(p.name) : (p.connected ? `USB P${i + 1}` : 'OPEN');
    return `<div class="midi-ptab ${i === ap ? 'active' : ''}" data-mport="${i}">
      <span class="dot ${p.connected ? 'on' : ''}"></span>
      <b>P${i + 1}</b><span>${lbl}</span>
      <span class="arm ${p.armed ? 'on' : ''}" data-marm="${i}" title="Toggle Layer target">LYR</span>
    </div>`;
  }).join('');

  const chOpts = Array.from({ length: 16 }, (_, i) => `CH ${i + 1}`);
  const cabOpts = Array.from({ length: 16 }, (_, i) => `C${i}`);
  const octOpts = ['-3 Oct', '-2 Oct', '-1 Oct', '0 Oct', '+1 Oct', '+2 Oct', '+3 Oct'];
  const tplOpts = '<option value="">Apply Template...</option>' +
    MIDI_TEMPLATES.map((t, i) => `<option value="${i}">${t.name}</option>`).join('');
  const banksHtml = MIDI_BANK_NAMES.map((bn, b) =>
    `<button class="${mm.bank === b ? 'active' : ''}" data-mbank="${b}">${b + 1}/4 ${bn}</button>`
  ).join('');

  let cardsHtml = '';
  if (mm.bank === 3) {
    cardsHtml = mm.ports.map((tp, pt) => {
      const idx = tp.multiCcIdx;
      const lbl = esc(tp.ccLbl[idx] || MIDI_DEF_CC_LBL[idx]);
      const cc = tp.ccNum[idx];
      const val = tp.ccVal[idx];
      const dname = tp.name ? esc(tp.name) : (tp.connected ? `PORT ${pt + 1}` : 'EMPTY');
      return `<div class="midi-cc-card">
        <div class="midi-cc-top">
          <span class="fx-code">P${pt + 1}</span>
          <strong style="flex:1">${dname}</strong>
          <span class="pill">${lbl} C${String(cc).padStart(3, '0')}</span>
          <span id="midi-val-m-${pt}" class="midi-cc-val">${val}</span>
        </div>
        <input type="range" min="0" max="127" value="${val}" data-mport-cc="${pt}" data-mslot="${idx}">
      </div>`;
    }).join('');
  } else {
    cardsHtml = [0, 1, 2, 3].map((k) => {
      const idx = mm.bank * 4 + k;
      const lbl = esc(mp.ccLbl[idx] || MIDI_DEF_CC_LBL[idx]);
      const cc = mp.ccNum[idx];
      const val = mp.ccVal[idx];
      const isMlt = mp.multiCcIdx === idx;
      return `<div class="midi-cc-card">
        <div class="midi-cc-top">
          <span class="fx-code">K${k + 1}</span>
          <input type="text" maxlength="4" class="midi-lbl-in" value="${lbl}" data-mlbl="${idx}" title="4-char label">
          <input type="number" min="0" max="127" class="midi-cc-num" value="${cc}" data-mccnum="${idx}" title="MIDI CC#">
          <button class="midi-mlt-btn ${isMlt ? 'on' : ''}" data-mmlt="${idx}" title="Assign to 4/4 MULTI bank">MLT</button>
          <span id="midi-val-${idx}" class="midi-cc-val">${val}</span>
        </div>
        <input type="range" min="0" max="127" value="${val}" data-mport-cc="${ap}" data-mslot="${idx}">
      </div>`;
    }).join('');
  }

  const wkeysHtml = MIDI_WHITE_KEYS.map((kIdx, wPos) => {
    const isMark = mp.keyMode === 1 ? (wPos % 7 === state.master.songRoot % 7) : (kIdx === 7 || kIdx === 19);
    const lbl = WHITE_KEY_LABELS[wPos] || '';
    return `<button type="button" class="midi-wkey ${isMark ? 'mark' : ''}" data-mkey="${kIdx}">${lbl}</button>`;
  }).join('');
  const bkeysHtml = MIDI_BLACK_KEYS.map(([kIdx, wPos]) => {
    const leftPct = (((wPos + 1) * 100) / 16 - 2.1).toFixed(2);
    return `<button type="button" class="midi-bkey" data-mkey="${kIdx}" style="left:${leftPct}%"></button>`;
  }).join('');

  const armedNames = mm.ports.map((p, i) => (p.armed ? `P${i + 1}` : '')).filter(Boolean).join('+') || `P${ap + 1}`;
  deck.innerHTML = `
    <div class="midi-hdr">
      <strong style="color:var(--cyan);margin-right:4px">USB-MIDI CTRL [SEQ]</strong>
      ${tabsHtml}
      <button id="midi-lyr-all" class="${mm.layerAll ? 'active' : ''}" title="Layer all connected MIDI ports">Layer All</button>
      <button id="midi-hold-btn" class="${mp.holdOn ? 'warn' : ''}" title="Latch active notes across target switches">Hold</button>
      <button id="midi-panic-btn" class="danger-btn" title="All Notes Off + All Sound Off on all 4 ports">Panic</button>
      <button id="midi-reset-btn" title="Reset current port CC map & routing">Reset P${ap + 1}</button>
      <span class="pill ok" style="margin-left:auto">TGT ${armedNames}</span>
    </div>
    <div class="midi-route">
      <label>CH <select id="midi-ch">${opt(chOpts, mp.ch)}</select></label>
      <label>Cable <select id="midi-cab">${opt(cabOpts, mp.cable)}</select></label>
      <label>Vel <input id="midi-vel" type="number" min="1" max="127" value="${mp.vel}"></label>
      <label>Oct <select id="midi-oct">${opt(octOpts, mp.oct, -3)}</select></label>
      <label>Keys <select id="midi-kmode">${opt(MIDI_KEY_MODES, mp.keyMode)}</select></label>
      <label>Chord <select id="midi-chord">${opt(MIDI_CHORDS, mp.chordMode || 0)}</select></label>
      <label>Arp <select id="midi-arp">${opt(MIDI_ARP_LABELS, mp.arpMode || 0)}</select></label>
      <label>Div <select id="midi-arp-div">${opt(MIDI_ARP_DIVS, mp.arpDiv ?? 3)}</select></label>
      <label>A.Oct <select id="midi-arp-oct">${opt(['1 Oct', '2 Oct', '3 Oct', '4 Oct'], mp.arpOct || 0)}</select></label>
      <label>Gate <input id="midi-arp-gate" type="number" min="10" max="95" step="5" value="${mp.arpGate ?? 60}"></label>
      <button id="midi-clk-en" class="${mp.clkEn ? 'active' : ''}">CLK ${mp.clkEn ? 'ON' : 'OFF'}</button>
      <label>PGM <input id="midi-pgm" type="number" min="0" max="127" placeholder="---" value="${mp.pgm === 255 ? '' : mp.pgm}"></label>
      <label>Preset <select id="midi-tpl">${tplOpts}</select></label>
    </div>
    <div class="midi-banks">${banksHtml}</div>
    <div class="midi-cc-grid">${cardsHtml}</div>
    <div class="midi-kbd">${wkeysHtml}${bkeysHtml}</div>`;

  deck.querySelectorAll('[data-mport]').forEach((el) => {
    el.onclick = (e) => {
      if (e.target.closest('[data-marm]')) return;
      const np = Number(el.dataset.mport);
      releaseAllMidiNotes();
      mm.activePort = np;
      mm.layerAll = false;
      mm.ports.forEach((pt, i) => { pt.armed = (i === np); });
      transport.sendParam(np, PARAM_GROUP.MIDI, 0, P_MIDI.ACTIVE_PORT, np);
      renderMidiDeck();
    };
  });
  deck.querySelectorAll('[data-marm]').forEach((el) => {
    el.onclick = (e) => {
      e.stopPropagation();
      const idx = Number(el.dataset.marm);
      const next = !mm.ports[idx].armed;
      mm.ports[idx].armed = next;
      if (!next && idx !== mm.activePort) mm.layerAll = false;
      transport.sendParam(idx, PARAM_GROUP.MIDI, 0, P_MIDI.LAYER_BIT, next ? 1 : 0);
      renderMidiDeck();
    };
  });
  $('midi-lyr-all').onclick = () => {
    mm.layerAll = !mm.layerAll;
    mm.ports.forEach((pt, idx) => { pt.armed = mm.layerAll ? pt.connected : (idx === ap); });
    transport.sendParam(ap, PARAM_GROUP.MIDI, 0, P_MIDI.LAYER_ALL, mm.layerAll ? 1 : 0);
    renderMidiDeck();
  };
  $('midi-hold-btn').onclick = () => {
    mp.holdOn = !mp.holdOn;
    transport.sendParam(ap, PARAM_GROUP.MIDI, 0, P_MIDI.HOLD, mp.holdOn ? 1 : 0);
    renderMidiDeck();
  };
  $('midi-panic-btn').onclick = () => {
    heldMidiNotes.clear();
    mm.ports.forEach((pt) => { pt.holdOn = false; });
    transport.sendParam(ap, PARAM_GROUP.MIDI, 0, P_MIDI.PANIC, 1);
    renderMidiDeck();
    showToast('MIDI Panic sent to all 4 ports');
  };
  $('midi-reset-btn').onclick = () => {
    Object.assign(mp, {
      holdOn: false, ch: 0, cable: 0, vel: 100, oct: 0, keyMode: 0, clkEn: true, pgm: 255, multiCcIdx: 0,
      chordMode: 0, arpMode: 0, arpDiv: 3, arpOct: 0, arpGate: 60,
      ccNum: [...MIDI_DEF_CC_NUM], ccVal: [...MIDI_DEF_CC_VAL], ccLbl: [...MIDI_DEF_CC_LBL],
    });
    transport.sendParam(ap, PARAM_GROUP.MIDI, 0, P_MIDI.RESET, 1);
    renderMidiDeck();
  };
  $('midi-ch').onchange = (e) => {
    mp.ch = Number(e.target.value);
    transport.sendParam(ap, PARAM_GROUP.MIDI, 0, P_MIDI.CH, mp.ch);
  };
  $('midi-cab').onchange = (e) => {
    mp.cable = Number(e.target.value);
    transport.sendParam(ap, PARAM_GROUP.MIDI, 0, P_MIDI.CABLE, mp.cable);
  };
  $('midi-vel').onchange = (e) => {
    mp.vel = Math.max(1, Math.min(127, Number(e.target.value) || 100));
    e.target.value = String(mp.vel);
    transport.sendParam(ap, PARAM_GROUP.MIDI, 0, P_MIDI.VEL, mp.vel);
  };
  $('midi-oct').onchange = (e) => {
    mp.oct = Number(e.target.value);
    transport.sendParam(ap, PARAM_GROUP.MIDI, 0, P_MIDI.OCT, mp.oct);
  };
  $('midi-kmode').onchange = (e) => {
    mp.keyMode = Number(e.target.value);
    transport.sendParam(ap, PARAM_GROUP.MIDI, 0, P_MIDI.KEY_MODE, mp.keyMode);
    renderMidiDeck();
  };
  $('midi-chord').onchange = (e) => {
    mp.chordMode = Number(e.target.value);
    transport.sendParam(ap, PARAM_GROUP.MIDI, 0, P_MIDI.CHORD, mp.chordMode);
  };
  $('midi-arp').onchange = (e) => {
    mp.arpMode = Number(e.target.value);
    transport.sendParam(ap, PARAM_GROUP.MIDI, 0, P_MIDI.ARP_MODE, mp.arpMode);
  };
  $('midi-arp-div').onchange = (e) => {
    mp.arpDiv = Number(e.target.value);
    transport.sendParam(ap, PARAM_GROUP.MIDI, 0, P_MIDI.ARP_DIV, mp.arpDiv);
  };
  $('midi-arp-oct').onchange = (e) => {
    mp.arpOct = Number(e.target.value);
    transport.sendParam(ap, PARAM_GROUP.MIDI, 0, P_MIDI.ARP_OCT, mp.arpOct);
  };
  $('midi-arp-gate').onchange = (e) => {
    mp.arpGate = Math.max(10, Math.min(95, Number(e.target.value) || 60));
    e.target.value = String(mp.arpGate);
    transport.sendParam(ap, PARAM_GROUP.MIDI, 0, P_MIDI.ARP_GATE, mp.arpGate);
  };
  $('midi-clk-en').onclick = () => {
    mp.clkEn = !mp.clkEn;
    transport.sendParam(ap, PARAM_GROUP.MIDI, 0, P_MIDI.CLK_EN, mp.clkEn ? 1 : 0);
    renderMidiDeck();
  };
  $('midi-pgm').onchange = (e) => {
    if (e.target.value === '') return;
    mp.pgm = Math.max(0, Math.min(127, Number(e.target.value) | 0));
    e.target.value = String(mp.pgm);
    transport.sendParam(ap, PARAM_GROUP.MIDI, 0, P_MIDI.PGM, mp.pgm);
  };
  $('midi-tpl').onchange = (e) => {
    if (e.target.value === '') return;
    const tpl = MIDI_TEMPLATES[Number(e.target.value)];
    if (!tpl) return;
    tpl.cc.forEach((item, idx) => {
      mp.ccNum[idx] = item.cc;
      mp.ccLbl[idx] = item.lbl;
      transport.sendParam(ap, PARAM_GROUP.MIDI, idx, P_MIDI.CC_NUM, item.cc);
      transport.sendMidiLabel(ap, idx, item.lbl);
    });
    showToast(`Applied ${tpl.name} to P${ap + 1}`);
    renderMidiDeck();
  };
  deck.querySelectorAll('[data-mbank]').forEach((btn) => {
    btn.onclick = () => {
      mm.bank = Number(btn.dataset.mbank);
      transport.sendParam(ap, PARAM_GROUP.MIDI, 0, P_MIDI.BANK, mm.bank);
      renderMidiDeck();
    };
  });
  deck.querySelectorAll('[data-mlbl]').forEach((inp) => {
    inp.onchange = () => {
      const idx = Number(inp.dataset.mlbl);
      const clean = inp.value.toUpperCase().replace(/[^\x20-\x7e]/g, '').slice(0, 4) || MIDI_DEF_CC_LBL[idx];
      inp.value = clean;
      mp.ccLbl[idx] = clean;
      transport.sendMidiLabel(ap, idx, clean);
    };
  });
  deck.querySelectorAll('[data-mccnum]').forEach((inp) => {
    inp.onchange = () => {
      const idx = Number(inp.dataset.mccnum);
      const cc = Math.max(0, Math.min(127, Number(inp.value) | 0));
      inp.value = String(cc);
      mp.ccNum[idx] = cc;
      transport.sendParam(ap, PARAM_GROUP.MIDI, idx, P_MIDI.CC_NUM, cc);
    };
  });
  deck.querySelectorAll('[data-mmlt]').forEach((btn) => {
    btn.onclick = () => {
      const idx = Number(btn.dataset.mmlt);
      mp.multiCcIdx = idx;
      transport.sendParam(ap, PARAM_GROUP.MIDI, 0, P_MIDI.MULTI_IDX, idx);
      renderMidiDeck();
    };
  });
  deck.querySelectorAll('[data-mport-cc]').forEach((rng) => {
    const port = Number(rng.dataset.mportCc);
    const slot = Number(rng.dataset.mslot);
    const dkey = `midi-cc-${port}-${slot}`;
    const upd = (fin) => {
      const val = Number(rng.value);
      mm.ports[port].ccVal[slot] = val;
      const vEl = $(`midi-val-${slot}`) || $(`midi-val-m-${port}`);
      if (vEl) vEl.textContent = String(val);
      sendParamThrottled(dkey, port, PARAM_GROUP.MIDI, slot, P_MIDI.CC_VAL, val, fin);
    };
    rng.oninput = () => upd(false);
    rng.onchange = () => upd(true);
  });
  deck.querySelectorAll('[data-mkey]').forEach((keyEl) => {
    const keyIdx = Number(keyEl.dataset.mkey);
    const upFn = () => {
      const note = heldMidiNotes.get(keyIdx);
      if (note === undefined) return;
      heldMidiNotes.delete(keyIdx);
      keyEl.classList.remove('down');
      transport.sendParam(ap, PARAM_GROUP.MIDI, note, P_MIDI.NOTE, 0);
    };
    keyEl.addEventListener('pointerdown', (e) => {
      e.preventDefault();
      const note = midiKeyToNote(ap, keyIdx);
      if (note < 0 || heldMidiNotes.has(keyIdx)) return;
      heldMidiNotes.set(keyIdx, note);
      keyEl.classList.add('down');
      transport.sendParam(ap, PARAM_GROUP.MIDI, note, P_MIDI.NOTE, mp.vel);
    });
    keyEl.addEventListener('pointerup', upFn);
    keyEl.addEventListener('pointerleave', upFn);
    keyEl.addEventListener('pointercancel', upFn);
  });
}

function hideLinkTip() {
  clearTimeout(tipHideTimer);
  tipHideTimer = null;
  tipAnchorBtn = null;
  tipPinned = false;
  $('link-tip')?.classList.add('hidden');
}

function scheduleHideLinkTip() {
  if (tipPinned) return;
  clearTimeout(tipHideTimer);
  tipHideTimer = setTimeout(() => hideLinkTip(), 180);
}

function showLinkTip(btn, info, pin = false) {
  const tip = $('link-tip');
  if (!tip || !btn || !info) return;
  clearTimeout(tipHideTimer);
  tipHideTimer = null;
  tipAnchorBtn = btn;
  tipPinned = pin;

  tip.textContent = '';
  const titleEl = document.createElement('strong');
  titleEl.textContent = info.title;
  const reasonEl = document.createElement('span');
  reasonEl.textContent = info.reason;
  tip.append(titleEl, reasonEl);

  if (info.links && info.links.length) {
    const linksWrap = document.createElement('div');
    linksWrap.className = 'tip-links';
    for (const lnk of info.links) {
      const a = document.createElement('a');
      a.href = lnk.url;
      a.target = '_blank';
      a.rel = 'noopener';
      a.textContent = lnk.label;
      linksWrap.appendChild(a);
    }
    tip.appendChild(linksWrap);
  }

  tip.classList.remove('hidden');
  const rect = btn.getBoundingClientRect();
  const tipRect = tip.getBoundingClientRect();
  const left = Math.max(10, Math.min(window.innerWidth - tipRect.width - 10, Math.round(rect.left)));
  const top = Math.min(window.innerHeight - tipRect.height - 10, Math.round(rect.bottom + 6));
  tip.style.left = `${left}px`;
  tip.style.top = `${Math.max(10, top)}px`;
}

function applyTransportAvailability() {
  const map = [
    ['ws', 'btn-connect-ws', () => transport.connectWebSocket()],
    ['midi', 'btn-connect-midi', () => transport.connectWebMidi()],
    ['ble', 'btn-connect-ble', () => transport.connectBleMidi()],
  ];
  for (const [key, id, action] of map) {
    const btn = $(id);
    const info = transportAvail[key];
    if (!btn || !info) continue;
    if (info.available) {
      btn.classList.remove('unavail');
      btn.removeAttribute('aria-disabled');
      btn.onclick = action;
      btn.onmouseenter = null;
      btn.onmouseleave = null;
      btn.onfocus = null;
      btn.onblur = null;
    } else {
      btn.classList.add('unavail');
      btn.setAttribute('aria-disabled', 'true');
      btn.removeAttribute('title');
      btn.onclick = () => {
        if (tipPinned && tipAnchorBtn === btn) hideLinkTip();
        else showLinkTip(btn, info, true);
      };
      btn.onmouseenter = () => { if (!tipPinned) showLinkTip(btn, info, false); };
      btn.onmouseleave = () => scheduleHideLinkTip();
      btn.onfocus = () => { if (!tipPinned) showLinkTip(btn, info, false); };
      btn.onblur = () => scheduleHideLinkTip();
    }
  }
}

function wireStaticControls() {
  const fillSelect = (sel, arr) => {
    sel.innerHTML = arr.map((lbl, idx) => `<option value="${idx}">${lbl}</option>`).join('');
  };
  fillSelect($('song-root'), VOC_ROOTS);
  fillSelect($('song-scale'), VOC_SCALES);

  // Connectivity
  transportAvail = getTransportAvailability();
  applyTransportAvailability();
  const linkTip = $('link-tip');
  if (linkTip) {
    linkTip.onmouseenter = () => { clearTimeout(tipHideTimer); tipHideTimer = null; };
    linkTip.onmouseleave = () => scheduleHideLinkTip();
  }
  window.addEventListener('online', () => transport.pokeReconnect());
  document.addEventListener('visibilitychange', () => {
    if (!document.hidden) transport.pokeReconnect();
  });
  const modalIds = ['modal-wifi', 'modal-glo', 'modal-docs'];
  const closeAllModals = (exceptId = null) => {
    hideLinkTip();
    for (const id of modalIds) {
      if (id !== exceptId) $(id)?.classList.add('hidden');
    }
  };
  const hasOpenModal = () => modalIds.some((id) => !$(id)?.classList.contains('hidden'));

  $('btn-wifi-open').onclick = () => {
    closeAllModals('modal-wifi');
    populateMidiPortSelectors();
    $('modal-wifi').classList.remove('hidden');
  };
  $('btn-wifi-close').onclick = () => $('modal-wifi').classList.add('hidden');
  $('btn-wifi-save').onclick = () => {
    const ssid = $('wifi-ssid').value.trim();
    const pass = $('wifi-pass').value;
    if (!ssid) return showToast('Enter Wi-Fi SSID');
    if (transport.sendWifiCreds(ssid, pass)) {
      showToast(`Sent Wi-Fi creds for "${ssid}"`);
      $('modal-wifi').classList.add('hidden');
    } else {
      showToast('Connect SUM-1 first to provision Wi-Fi');
    }
  };
  $('btn-midi-apply').onclick = () => {
    transport.selectMidiPorts($('midi-out-sel').value, $('midi-in-sel').value);
  };

  // Global Header Controls
  $('btn-midi-deck').onclick = () => {
    midiDeckOpen = !midiDeckOpen;
    if (!midiDeckOpen) releaseAllMidiNotes();
    renderMidiDeck();
  };
  $('btn-xy-deck')?.addEventListener('click', () => {
    xyDeckOpen = !xyDeckOpen;
    renderXyDeck();
  });
  $('btn-rec-deck').onclick = () => {
    recDeckOpen = !recDeckOpen;
    if (recDeckOpen && !recMaskTouched && !recActive) syncSmartRecMask();
    renderRecDeck();
  };
  document.querySelectorAll('[data-layout]').forEach((btn) => {
    btn.onclick = () => setLayoutMode(btn.dataset.layout);
  });
  $('btn-top-menu')?.addEventListener('click', () => {
    $('topbar')?.classList.toggle('mobile-collapsed');
  });
  if (typeof window !== 'undefined' && window.innerWidth <= 780) {
    $('topbar')?.classList.add('mobile-collapsed');
  }
  document.querySelectorAll('[data-view]').forEach((btn) => {
    btn.onclick = () => setViewMode(btn.dataset.view);
  });
  $('btn-lcd-clean').onclick = () => {
    if (viewMode !== 'lcd') {
      viewMode = 'lcd';
      lcdClean = true;
    } else {
      lcdClean = !lcdClean;
    }
    syncViewUi();
  };
  $('btn-lcd-fs').onclick = () => {
    const el = viewMode === 'lcd' ? document.documentElement : $('lcd-pane');
    if (!el) return;
    if (document.fullscreenElement) document.exitFullscreen?.().catch(() => { });
    else el.requestFullscreen?.().catch(() => { });
  };
  $('lcd-canvas').ondblclick = () => {
    if (lcdClean) {
      lcdClean = false;
      syncViewUi();
    }
  };
  {
    const lcv = $('lcd-canvas');
    let lcdDrag = null;
    const toLcd = (e) => {
      const r = lcv.getBoundingClientRect();
      return { x: ((e.clientX - r.left) / Math.max(1, r.width)) * 240, y: ((e.clientY - r.top) / Math.max(1, r.height)) * 240 };
    };
    const nudgeCard = (hit, delta) => {
      if (hit.kind === 'midi-cc') {
        const mc = state.midi;
        const tp = mc.bank === 3 ? mc.ports[hit.card] : mc.ports[mc.activePort];
        const idx = mc.bank === 3 ? Math.min(11, tp.multiCcIdx || 0) : mc.bank * 4 + hit.card;
        const nv = Math.max(0, Math.min(127, (tp.ccVal[idx] || 0) + delta));
        tp.ccVal[idx] = nv;
        const p = mc.bank === 3 ? hit.card : mc.activePort;
        transport.sendParam(p, PARAM_GROUP.MIDI, idx, P_MIDI.CC_VAL, nv);
        if (midiDeckOpen) renderMidiDeck();
        return;
      }
      if (hit.kind === 'kcard') {
        const sc = hit.scope;
        if (state.kMode === 1) {
          const arr = getBusFxArray(sc);
          const f = sc < 0 && state.focusedFx >= 13 ? 0 : state.focusedFx;
          const nv = Math.max(0, Math.min(255, (arr[f][hit.card] || 0) + delta * 2));
          arr[f][hit.card] = nv;
          transport.sendParam(sc, PARAM_GROUP.FX, f, hit.card, nv);
          syncFxPillsDom(sc); renderBusFxCards(sc);
        } else {
          const ch = hit.card;
          const nv = Math.max(0, Math.min(255, (state.ch[ch].level || 0) + delta * 2));
          state.ch[ch].level = nv;
          transport.sendParam(ch, PARAM_GROUP.STRIP, 0, P_STRIP.LEVEL, nv);
          syncChannelStripDom(ch);
        }
      }
    };
    lcv.addEventListener('pointerdown', (e) => {
      if (lcdClean) return;
      const scr = lcdMode === 'auto' ? (state.sys.uiScreen || 0) : Number(lcdMode);
      const pt = toLcd(e);
      const hit = hitTestLcd(pt.x, pt.y, state, scr);
      if (!hit) return;
      if (hit.kind === 'bus') selectScope(hit.scope);
      else if (hit.kind === 'fx') toggleFxCardOpen(hit.scope, hit.fx);
      else if (hit.kind === 'midi-port') {
        state.midi.activePort = hit.port;
        transport.sendParam(SCOPE.SYS, PARAM_GROUP.MIDI, 0, P_MIDI.ACTIVE_PORT, hit.port);
        if (midiDeckOpen) renderMidiDeck();
      } else if (hit.kind === 'kcard' || hit.kind === 'midi-cc') {
        lcdDrag = { hit, lastY: e.clientY };
        lcv.setPointerCapture(e.pointerId);
      }
    });
    lcv.addEventListener('pointermove', (e) => {
      if (!lcdDrag) return;
      const dy = lcdDrag.lastY - e.clientY;
      if (Math.abs(dy) >= 2) {
        nudgeCard(lcdDrag.hit, Math.round(dy));
        lcdDrag.lastY = e.clientY;
      }
    });
    lcv.addEventListener('pointerup', () => { lcdDrag = null; });
    lcv.addEventListener('pointercancel', () => { lcdDrag = null; });
    lcv.addEventListener('wheel', (e) => {
      if (lcdClean) return;
      const scr = lcdMode === 'auto' ? (state.sys.uiScreen || 0) : Number(lcdMode);
      const pt = toLcd(e);
      const hit = hitTestLcd(pt.x, pt.y, state, scr);
      if (hit && (hit.kind === 'kcard' || hit.kind === 'midi-cc')) {
        e.preventDefault();
        nudgeCard(hit, e.deltaY < 0 ? 4 : -4);
      }
    }, { passive: false });
  }
  document.querySelectorAll('#lcd-pane [data-lcd]').forEach((btn) => {
    btn.onclick = () => {
      lcdMode = btn.dataset.lcd === 'auto' ? 'auto' : Number(btn.dataset.lcd);
      syncViewUi();
    };
  });
  const setBpm = (nb) => {
    const bpm = Math.max(40, Math.min(240, nb | 0));
    state.master.bpm = bpm;
    $('bpm-val').value = String(bpm);
    markDirtyLocal();
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.MST_BPM, bpm);
  };
  $('btn-bpm-dec').onclick = () => setBpm(state.master.bpm - 1);
  $('btn-bpm-inc').onclick = () => setBpm(state.master.bpm + 1);
  $('bpm-val').onchange = (e) => setBpm(Number(e.target.value));
  $('btn-tap').onclick = () => transport.sendParam(SCOPE.MASTER, PARAM_GROUP.ACTION, 0, P_ACT.TAP_TEMPO, 0);
  $('btn-clk-play').onclick = () => {
    state.master.bpmRunning = !state.master.bpmRunning;
    renderHeaderState();
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.ACTION, 0, P_ACT.MIDI_TRANSPORT, state.master.bpmRunning ? 1 : 0);
  };
  $('song-root').onchange = (e) => {
    state.master.songRoot = Number(e.target.value);
    markDirtyLocal();
    if (state.vocCh >= 0) renderChannelVocoder(state.vocCh);
    for (let k = 0; k < 4; k++) syncEffectiveKeyPills(k);
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.MST_ROOT, state.master.songRoot);
  };
  $('song-scale').onchange = (e) => {
    state.master.songScale = Number(e.target.value);
    markDirtyLocal();
    if (state.vocCh >= 0) renderChannelVocoder(state.vocCh);
    for (let k = 0; k < 4; k++) syncEffectiveKeyPills(k);
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.MST_SCALE, state.master.songScale);
  };
  $('btn-save').onclick = () => {
    if (transport.sendParam(SCOPE.SYS, PARAM_GROUP.ACTION, 0, P_ACT.SAVE, 0)) {
      state.saveDirty = false;
      renderHeaderState();
      showToast('Saved to SUM-1 flash');
    } else {
      showToast('Not connected — connect SUM-1 first');
    }
  };
  $('btn-clear-solos').onclick = () => {
    for (let k = 0; k < 4; k++) {
      if (state.ch[k].solo) {
        state.ch[k].solo = false;
        syncChannelBadgesOnly(k);
        syncBusCollapseDom(k);
        transport.sendParam(k, PARAM_GROUP.STRIP, 0, P_STRIP.SOLO, 0);
      }
    }
    markDirtyLocal();
    syncHeaderSoloButton();
    showToast('Solos cleared');
  };
  $('btn-toggle-all').onclick = () => {
    const anyOpen = !isBusCollapsed(SCOPE.MASTER) || [0, 1, 2, 3].some((i) => !isBusCollapsed(i));
    busManualCollapse.fill(anyOpen);
    syncAllBusCollapse();
  };
  $('btn-compact-empty')?.addEventListener('click', () => {
    compactEmpty = !compactEmpty;
    $('btn-compact-empty')?.classList.toggle('active', compactEmpty);
    for (let i = 0; i < 4; i++) {
      if (!state.ch[i].active) busManualCollapse[i] = null;
    }
    syncAllBusCollapse();
  });

  // GLO & Diagnostics modal
  $('btn-glo-open').onclick = () => {
    closeAllModals('modal-glo');
    syncGloModalControls();
    transport.sendSyncReq();
    $('modal-glo').classList.remove('hidden');
  };
  $('btn-glo-close').onclick = () => $('modal-glo').classList.add('hidden');
  $('btn-diag-refresh').onclick = () => transport.sendSyncReq();
  $('glo-usb-role').onchange = (e) => {
    state.sys.usbRole = Number(e.target.value);
    transport.sendParam(SCOPE.SYS, PARAM_GROUP.GLO, 0, P_GLO.USB_ROLE, state.sys.usbRole);
  };
  $('glo-poll-mode').onchange = (e) => {
    state.sys.pollMode = Number(e.target.value);
    transport.sendParam(SCOPE.SYS, PARAM_GROUP.GLO, 0, P_GLO.POLL_MODE, state.sys.pollMode);
  };
  $('glo-wifi-mode').onchange = (e) => {
    state.sys.wifiMode = Number(e.target.value);
    transport.sendParam(SCOPE.SYS, PARAM_GROUP.GLO, 0, P_GLO.WIFI_MODE, state.sys.wifiMode);
  };
  $('glo-rescan').onclick = () => {
    transport.sendParam(SCOPE.SYS, PARAM_GROUP.ACTION, 0, P_ACT.USB_RESCAN, 0);
    showToast('USB Hub rescan triggered');
  };
  $('glo-ble-en').onclick = () => {
    state.sys.bleEnabled = !state.sys.bleEnabled;
    syncGloModalControls();
    transport.sendParam(SCOPE.SYS, PARAM_GROUP.GLO, 0, P_GLO.BLE_EN, state.sys.bleEnabled ? 1 : 0);
  };
  $('glo-midi-clk').onchange = (e) => {
    const mode = Math.max(0, Math.min(2, Number(e.target.value) | 0));
    state.sys.midiClkMode = mode;
    state.sys.midiClkOn = mode !== 0;
    syncGloModalControls();
    transport.sendParam(SCOPE.SYS, PARAM_GROUP.GLO, 0, P_GLO.MIDI_CLK, mode);
  };
  $('glo-dac-out').onclick = () => {
    state.master.dacEnabled = !state.master.dacEnabled;
    syncGloModalControls();
    syncMasterBadgesOnly();
    transport.sendParam(SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.MST_DAC, state.master.dacEnabled ? 1 : 0);
  };
  $('glo-scn-glide')?.addEventListener('change', (e) => {
    const v = Math.max(0, Math.min(2, Number(e.target.value) | 0));
    state.sys.sceneGlide = v;
    markDirtyLocal();
    transport.sendParam(SCOPE.SYS, PARAM_GROUP.GLO, 0, P_GLO.SCN_GLIDE, v);
  });
  $('glo-pad-led')?.addEventListener('change', (e) => {
    const v = Math.max(0, Math.min(3, Number(e.target.value) | 0));
    state.sys.padLedLevel = v;
    markDirtyLocal();
    transport.sendParam(SCOPE.SYS, PARAM_GROUP.GLO, 0, P_GLO.PAD_LED, v);
  });
  $('glo-ble-forget')?.addEventListener('click', () => {
    state.sys.bleHasLast = false;
    state.sys.bleSelLast = false;
    state.sys.blePeerName = '';
    syncGloModalControls();
    transport.sendParam(SCOPE.SYS, PARAM_GROUP.GLO, 0, P_GLO.BLE_FORGET, 1);
    showToast('Cleared remembered BLE controller');
  });

  // Snapshot Export / Import JSON (Mixer + Quick Scenes/Master + 4-port MIDI profiles)
  $('btn-snap-export').onclick = () => {
    const payload = {
      version: 2,
      ch: state.ch,
      master: state.master,
      midi: {
        activePort: state.midi.activePort,
        bank: state.midi.bank,
        layerAll: state.midi.layerAll,
        ports: state.midi.ports.map((mp) => ({
          ch: mp.ch, cable: mp.cable, vel: mp.vel, oct: mp.oct,
          keyMode: mp.keyMode, clkEn: mp.clkEn, pgm: mp.pgm, multiCcIdx: mp.multiCcIdx,
          ccNum: mp.ccNum, ccVal: mp.ccVal, ccLbl: mp.ccLbl,
        })),
      },
    };
    const blob = new Blob([JSON.stringify(payload, null, 2)], { type: 'application/json' });
    const a = document.createElement('a');
    a.href = URL.createObjectURL(blob);
    a.download = `sum1-scene-${new Date().toISOString().slice(0, 19).replace(/[:T]/g, '-')}.json`;
    a.click();
    URL.revokeObjectURL(a.href);
  };
  $('btn-snap-import').onclick = () => $('file-snap-import').click();
  $('file-snap-import').onchange = async (e) => {
    const file = e.target.files?.[0];
    if (!file) return;
    const isEqDefault = (slot, f) =>
      Array.isArray(slot) && slot.length >= 4 && FX_META[f].defaults.every((d, idx) => slot[idx] === d);
    try {
      const data = JSON.parse(await file.text());
      if (!Array.isArray(data.ch) || !data.master) throw new Error('Invalid SUM-1 snapshot');
      const cmds = [];
      const queueFx = (scope, prevFx, nextFx, count) => {
        for (let f = 0; f < count; f++) {
          const prevDef = isEqDefault(prevFx[f], f);
          const nextDef = isEqDefault(nextFx[f], f);
          if (prevDef && nextDef) continue;
          if (nextDef) {
            cmds.push([scope, PARAM_GROUP.ACTION, f, P_ACT.RESET_FX, 0]);
          } else {
            for (let p = 0; p < 4; p++) {
              cmds.push([scope, PARAM_GROUP.FX, f, p, nextFx[f][p]]);
            }
          }
        }
      };

      for (let i = 0; i < 4; i++) {
        const sc = data.ch[i];
        if (!sc) continue;
        const prevFx = state.ch[i].fx.map((a) => [...a]);
        const cur = state.ch[i];
        cur.level = sc.level ?? cur.level;
        cur.pan = sc.pan ?? cur.pan;
        cur.mute = Boolean(sc.mute);
        cur.solo = Boolean(sc.solo);
        cur.fxBypass = Boolean(sc.fxBypass);
        cur.preDb = sc.preDb ?? cur.preDb;
        cur.inMode = sc.inMode ?? cur.inMode;
        cur.phaseInv = Boolean(sc.phaseInv);
        cur.lowCut = sc.lowCut ?? cur.lowCut;
        if (sc.eq) cur.eq = { ...cur.eq, ...sc.eq };
        if (sc.voc) cur.voc = { ...cur.voc, ...sc.voc };
        if (Array.isArray(sc.fx)) {
          for (let f = 0; f < 16; f++) {
            if (Array.isArray(sc.fx[f]) && sc.fx[f].length >= 4) cur.fx[f] = sc.fx[f].slice(0, 4);
          }
        }
        cmds.push([i, PARAM_GROUP.STRIP, 0, P_STRIP.LEVEL, cur.level]);
        cmds.push([i, PARAM_GROUP.STRIP, 0, P_STRIP.PAN, cur.pan]);
        cmds.push([i, PARAM_GROUP.STRIP, 0, P_STRIP.MUTE, cur.mute ? 1 : 0]);
        cmds.push([i, PARAM_GROUP.STRIP, 0, P_STRIP.SOLO, cur.solo ? 1 : 0]);
        cmds.push([i, PARAM_GROUP.STRIP, 0, P_STRIP.FX_BYP, cur.fxBypass ? 1 : 0]);
        cmds.push([i, PARAM_GROUP.IN, 0, P_IN.PRE_DB, cur.preDb]);
        cmds.push([i, PARAM_GROUP.IN, 0, P_IN.MODE, cur.inMode]);
        cmds.push([i, PARAM_GROUP.IN, 0, P_IN.PHASE, cur.phaseInv ? 1 : 0]);
        cmds.push([i, PARAM_GROUP.IN, 0, P_IN.LOWCUT, cur.lowCut]);
        cmds.push([i, PARAM_GROUP.EQ, 0, P_EQ.LOW, cur.eq.low]);
        cmds.push([i, PARAM_GROUP.EQ, 0, P_EQ.MID, cur.eq.mid]);
        cmds.push([i, PARAM_GROUP.EQ, 0, P_EQ.FRQ, cur.eq.frq]);
        cmds.push([i, PARAM_GROUP.EQ, 0, P_EQ.HI, cur.eq.hi]);
        cmds.push([i, PARAM_GROUP.VOC, 0, P_VOC.MIX, cur.voc.mix]);
        cmds.push([i, PARAM_GROUP.VOC, 0, P_VOC.CARRIER, cur.voc.carrier]);
        cmds.push([i, PARAM_GROUP.VOC, 0, P_VOC.ROOT, cur.voc.root]);
        cmds.push([i, PARAM_GROUP.VOC, 0, P_VOC.SCALE, cur.voc.scale]);
        cmds.push([i, PARAM_GROUP.VOC, 0, P_VOC.CHORD, cur.voc.chord]);
        cmds.push([i, PARAM_GROUP.VOC, 0, P_VOC.OCTAVE, cur.voc.octave]);
        cmds.push([i, PARAM_GROUP.VOC, 0, P_VOC.FORMANT, cur.voc.formant]);
        cmds.push([i, PARAM_GROUP.VOC, 0, P_VOC.RELEASE, cur.voc.release]);
        cmds.push([i, PARAM_GROUP.VOC, 0, P_VOC.KEY_OVR, cur.voc.keyOvr ? 1 : 0]);
        queueFx(i, prevFx, cur.fx, 16);
        syncChannelStripDom(i);
        syncFxPillsDom(i);
        renderBusFxCards(i);
        renderChannelVocoder(i);
        syncBusCollapseDom(i);
      }

      const prevMstFx = state.master.fx.map((a) => [...a]);
      const dm = data.master;
      const m = state.master;
      m.vol = dm.vol ?? m.vol;
      m.trim = dm.trim ?? m.trim;
      m.pan = dm.pan ?? m.pan;
      m.mute = Boolean(dm.mute);
      m.fxBypass = Boolean(dm.fxBypass);
      m.fadeOut = Boolean(dm.fadeOut);
      m.lim = dm.lim ?? m.lim;
      m.mono = Boolean(dm.mono);
      m.songRoot = dm.songRoot ?? m.songRoot;
      m.songScale = dm.songScale ?? m.songScale;
      m.bpm = dm.bpm ?? m.bpm;
      if (dm.eq) m.eq = { ...m.eq, ...dm.eq };
      if (dm.duck) m.duck = { ...m.duck, ...dm.duck };
      if (dm.send) {
        m.send.dst = dm.send.dst ?? m.send.dst;
        m.send.src = dm.send.src ?? m.send.src;
        m.send.tap = dm.send.tap ?? m.send.tap;
        m.send.level = dm.send.level ?? m.send.level;
      }
      if (Array.isArray(dm.fx)) {
        for (let f = 0; f < 13; f++) {
          if (Array.isArray(dm.fx[f]) && dm.fx[f].length >= 4) m.fx[f] = dm.fx[f].slice(0, 4);
        }
      }
      cmds.push([SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.LEVEL, m.vol]);
      cmds.push([SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.PAN, m.pan]);
      cmds.push([SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.MUTE, m.mute ? 1 : 0]);
      cmds.push([SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.MST_TRIM, m.trim]);
      cmds.push([SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.MST_LIM, m.lim]);
      cmds.push([SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.MST_MONO, m.mono ? 1 : 0]);
      cmds.push([SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.MST_ROOT, m.songRoot]);
      cmds.push([SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.MST_SCALE, m.songScale]);
      cmds.push([SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.MST_BPM, m.bpm]);
      cmds.push([SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.FX_BYP, m.fxBypass ? 1 : 0]);
      cmds.push([SCOPE.MASTER, PARAM_GROUP.STRIP, 0, P_STRIP.MST_FADE, m.fadeOut ? 1 : 0]);
      cmds.push([SCOPE.MASTER, PARAM_GROUP.EQ, 0, P_EQ.LOW, m.eq.low]);
      cmds.push([SCOPE.MASTER, PARAM_GROUP.EQ, 0, P_EQ.MID, m.eq.mid]);
      cmds.push([SCOPE.MASTER, PARAM_GROUP.EQ, 0, P_EQ.FRQ, m.eq.frq]);
      cmds.push([SCOPE.MASTER, PARAM_GROUP.EQ, 0, P_EQ.HI, m.eq.hi]);
      cmds.push([SCOPE.MASTER, PARAM_GROUP.DUCK, 0, P_DUCK.SRC, m.duck.src]);
      cmds.push([SCOPE.MASTER, PARAM_GROUP.DUCK, 0, P_DUCK.DEP, m.duck.dep]);
      cmds.push([SCOPE.MASTER, PARAM_GROUP.DUCK, 0, P_DUCK.THR, m.duck.thr]);
      cmds.push([SCOPE.MASTER, PARAM_GROUP.DUCK, 0, P_DUCK.REL, m.duck.rel]);
      cmds.push([SCOPE.MASTER, PARAM_GROUP.SEND, 0, P_SEND.DST, m.send.dst]);
      cmds.push([SCOPE.MASTER, PARAM_GROUP.SEND, 0, P_SEND.SRC, m.send.src]);
      cmds.push([SCOPE.MASTER, PARAM_GROUP.SEND, 0, P_SEND.TAP, m.send.tap]);
      cmds.push([SCOPE.MASTER, PARAM_GROUP.SEND, 0, P_SEND.LEVEL, m.send.level]);
      queueFx(SCOPE.MASTER, prevMstFx, m.fx, 13);

      const lblCmds = [];
      let hasMidiSnap = false;
      if (data.midi && Array.isArray(data.midi.ports)) {
        hasMidiSnap = true;
        const mm = state.midi;
        mm.activePort = Math.max(0, Math.min(3, (data.midi.activePort ?? mm.activePort) | 0));
        mm.bank = Math.max(0, Math.min(3, (data.midi.bank ?? mm.bank) | 0));
        mm.layerAll = Boolean(data.midi.layerAll);
        for (let p = 0; p < 4; p++) {
          const sp = data.midi.ports[p];
          const mp = mm.ports[p];
          if (!sp || !mp) continue;
          if (sp.ch != null) mp.ch = Math.max(0, Math.min(15, sp.ch | 0));
          if (sp.cable != null) mp.cable = Math.max(0, Math.min(15, sp.cable | 0));
          if (sp.vel != null) mp.vel = Math.max(1, Math.min(127, sp.vel | 0));
          if (sp.oct != null) mp.oct = Math.max(-3, Math.min(3, sp.oct | 0));
          if (sp.keyMode != null) mp.keyMode = sp.keyMode ? 1 : 0;
          if (sp.clkEn != null) mp.clkEn = Boolean(sp.clkEn);
          if (sp.pgm != null) mp.pgm = sp.pgm === 255 ? 255 : Math.max(0, Math.min(127, sp.pgm | 0));
          if (sp.multiCcIdx != null) mp.multiCcIdx = Math.max(0, Math.min(11, sp.multiCcIdx | 0));
          cmds.push([p, PARAM_GROUP.MIDI, 0, P_MIDI.CH, mp.ch]);
          cmds.push([p, PARAM_GROUP.MIDI, 0, P_MIDI.CABLE, mp.cable]);
          cmds.push([p, PARAM_GROUP.MIDI, 0, P_MIDI.VEL, mp.vel]);
          cmds.push([p, PARAM_GROUP.MIDI, 0, P_MIDI.OCT, mp.oct]);
          cmds.push([p, PARAM_GROUP.MIDI, 0, P_MIDI.KEY_MODE, mp.keyMode]);
          cmds.push([p, PARAM_GROUP.MIDI, 0, P_MIDI.CLK_EN, mp.clkEn ? 1 : 0]);
          if (mp.pgm < 128) cmds.push([p, PARAM_GROUP.MIDI, 0, P_MIDI.PGM, mp.pgm]);
          cmds.push([p, PARAM_GROUP.MIDI, 0, P_MIDI.MULTI_IDX, mp.multiCcIdx]);
          for (let i = 0; i < 12; i++) {
            if (Array.isArray(sp.ccNum) && sp.ccNum[i] != null) {
              mp.ccNum[i] = Math.max(0, Math.min(127, sp.ccNum[i] | 0));
              cmds.push([p, PARAM_GROUP.MIDI, i, P_MIDI.CC_NUM, mp.ccNum[i]]);
            }
            if (Array.isArray(sp.ccVal) && sp.ccVal[i] != null) {
              mp.ccVal[i] = Math.max(0, Math.min(127, sp.ccVal[i] | 0));
              cmds.push([p, PARAM_GROUP.MIDI, i, P_MIDI.CC_VAL, mp.ccVal[i]]);
            }
            if (Array.isArray(sp.ccLbl) && typeof sp.ccLbl[i] === 'string') {
              mp.ccLbl[i] = sp.ccLbl[i].toUpperCase().slice(0, 4) || mp.ccLbl[i];
              lblCmds.push([p, i, mp.ccLbl[i]]);
            }
          }
        }
        cmds.push([mm.activePort, PARAM_GROUP.MIDI, 0, P_MIDI.ACTIVE_PORT, mm.activePort]);
        cmds.push([mm.activePort, PARAM_GROUP.MIDI, 0, P_MIDI.BANK, mm.bank]);
        cmds.push([mm.activePort, PARAM_GROUP.MIDI, 0, P_MIDI.LAYER_ALL, mm.layerAll ? 1 : 0]);
        renderMidiDeck();
        syncMidiTopDot();
      }

      markDirtyLocal();
      syncMasterStripDom();
      syncFxPillsDom(SCOPE.MASTER);
      renderBusFxCards(SCOPE.MASTER);
      renderHeaderState();
      for (let k = 0; k < 4; k++) syncEffectiveKeyPills(k);
      syncBusCollapseDom(SCOPE.MASTER);

      for (let idx = 0; idx < cmds.length; idx++) {
        const [sc, g, sl, p, v] = cmds[idx];
        transport.sendParam(sc, g, sl, p, v);
        if (transport.mode === 'BLE' && ((idx + 1) % 4 === 0)) {
          await new Promise((r) => setTimeout(r, 15));
        }
      }
      for (let idx = 0; idx < lblCmds.length; idx++) {
        const [p, ccIdx, lbl] = lblCmds[idx];
        transport.sendMidiLabel(p, ccIdx, lbl);
        if (transport.mode === 'BLE' && ((idx + 1) % 4 === 0)) {
          await new Promise((r) => setTimeout(r, 15));
        }
      }
      showToast(hasMidiSnap ? 'Scene + MIDI snapshot loaded' : 'Scene snapshot loaded');
    } catch (err) {
      showToast(`Import error: ${err?.message || err}`);
    }
    e.target.value = '';
  };

  // User Guide Modal
  $('btn-docs-open').onclick = () => {
    closeAllModals('modal-docs');
    $('modal-docs').classList.remove('hidden');
  };
  $('btn-docs-close').onclick = () => $('modal-docs').classList.add('hidden');
  $('docs-search').oninput = (e) => {
    const q = e.target.value.trim().toLowerCase();
    $('docs-body').querySelectorAll('section').forEach((sec) => {
      sec.classList.toggle('hidden', q !== '' && !sec.textContent.toLowerCase().includes(q));
    });
  };
  document.addEventListener('pointerdown', (e) => {
    if (openAddFxMenu.scope !== null && !e.target.closest('.fx-add-wrap')) {
      document.querySelectorAll('.fx-add-menu').forEach((m) => m.remove());
      openAddFxMenu.scope = null;
    }
    if (tipAnchorBtn && !e.target.closest('#link-tip,#btn-connect-ws.unavail,#btn-connect-midi.unavail,#btn-connect-ble.unavail')) {
      hideLinkTip();
    }
    if (!hasOpenModal()) return;
    if (e.target.closest('.modal,.modal-docs,#btn-wifi-open,#btn-glo-open,#btn-docs-open')) return;
    closeAllModals();
  });
  window.addEventListener('blur', () => {
    releaseAllVocKeys();
    releaseAllMidiNotes();
  });
  document.addEventListener('keydown', (e) => {
    if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 's') {
      e.preventDefault();
      $('btn-save')?.click();
      return;
    }
    if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 'z' && !e.target.matches('input,select,textarea')) {
      e.preventDefault();
      if (e.shiftKey) doRedo(); else doUndo();
      return;
    }
    if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 'y' && !e.target.matches('input,select,textarea')) {
      e.preventDefault();
      doRedo();
      return;
    }
    if (e.key === 'Escape') {
      if (sceneStoreMode) {
        sceneStoreMode = false;
        renderSceneBar();
      }
      if (lcdClean) {
        lcdClean = false;
        syncViewUi();
      }
      closeAllModals();
      return;
    }
    if (e.target.matches('input,select,textarea')) return;
    if (e.key === '?') {
      const opening = $('modal-docs').classList.contains('hidden');
      closeAllModals('modal-docs');
      $('modal-docs').classList.toggle('hidden', !opening);
      return;
    }
    if (e.ctrlKey || e.metaKey || e.altKey) return;
    if (e.shiftKey && ['!', '@', '#', '$'].includes(e.key)) {
      const ci = ['!', '@', '#', '$'].indexOf(e.key);
      $(`ch-mute-${ci}`)?.click();
      return;
    }
    if (e.code === 'Space') {
      e.preventDefault();
      $('btn-clk-play')?.click();
      return;
    }
    if (e.key === '[') { setBpm(state.master.bpm - 1); return; }
    if (e.key === ']') { setBpm(state.master.bpm + 1); return; }
    if (state.vocCh >= 0 && !hasOpenModal() && !e.repeat) {
      const vk = VOC_QWERTY[e.key.toLowerCase()];
      if (vk !== undefined) {
        e.preventDefault();
        setVocWhiteKeyHeld(state.vocCh, vk, true);
        return;
      }
    }
    const lk = e.key.toLowerCase();
    if (lk === 'm') {
      $(state.selectedScope < 0 ? 'mst-mute' : `ch-mute-${state.selectedScope}`)?.click();
      return;
    }
    if (lk === 's' && state.selectedScope >= 0) {
      $(`ch-solo-${state.selectedScope}`)?.click();
      return;
    }
    if (lk === 'b') {
      $(state.selectedScope < 0 ? 'mst-fxbyp' : `ch-fxbyp-${state.selectedScope}`)?.click();
      return;
    }
    if (state.vocCh < 0 && lk === 't') {
      $('btn-tap')?.click();
      return;
    }
    if (lk === 'l') {
      const order = ['bbs', 'both', 'lcd'];
      setViewMode(order[(order.indexOf(viewMode) + 1) % order.length]);
      return;
    }
    if (e.key >= '0' && e.key <= '4') {
      selectScope(e.key === '0' ? SCOPE.MASTER : Number(e.key) - 1);
    }
  });
  document.addEventListener('keyup', (e) => {
    if (state.vocCh < 0 || e.target.matches('input,select,textarea')) return;
    const vk = VOC_QWERTY[e.key.toLowerCase()];
    if (vk !== undefined) setVocWhiteKeyHeld(state.vocCh, vk, false);
  });
}

function boot() {
  buildChannelStrips();
  wireStaticControls();
  renderHeaderState();
  const docsBody = $('docs-body');
  if (docsBody && !docsBody.querySelector('#bbs-kbd-tbl')) {
    const s = document.createElement('section');
    s.id = 'bbs-kbd-tbl';
    s.innerHTML = '<h2>BBS Keyboard Shortcuts</h2><table><thead><tr><th>Key</th><th>Action</th></tr></thead><tbody>'
      + '<tr><td><code>0</code>–<code>4</code></td><td>Select Master / CH1–CH4</td></tr>'
      + '<tr><td><code>Shift+1</code>–<code>4</code></td><td>Direct mute CH1–CH4</td></tr>'
      + '<tr><td><code>M</code> / <code>S</code> / <code>B</code></td><td>Mute / Solo / FX Bypass selected bus</td></tr>'
      + '<tr><td><code>Space</code> / <code>T</code> / <code>[</code> <code>]</code></td><td>Clock Play/Stop / Tap Tempo / BPM &minus;1/+1</td></tr>'
      + '<tr><td><code>Ctrl+Z</code> / <code>Ctrl+Y</code> / <code>Ctrl+S</code></td><td>Undo / Redo / Save to flash</td></tr>'
      + '<tr><td><code>L</code> / <code>?</code> / <code>Esc</code></td><td>Cycle BBS/Both/LCD / Guide / Close</td></tr>'
      + '</tbody></table>';
    docsBody.prepend(s);
  }
  const qp = new URLSearchParams(location.search);
  const qScr = { mixer: 0, tech: 1, glo: 2, midi: 3 }[String(qp.get('screen') || '').toLowerCase()];
  if (qScr !== undefined) lcdMode = qScr;
  if (qp.get('clean') === '1') lcdClean = true;
  if (qp.get('bg') === '0') document.documentElement.classList.add('lcd-nobg');
  const qView = String(qp.get('view') || '').toLowerCase();
  if (qView === 'both' || qView === 'lcd' || qView === 'bbs') viewMode = qView;
  else if (lcdClean) viewMode = 'lcd';
  syncViewUi();
  updateMetersLoop();
  if (transportAvail.ws.available) {
    transport.connectWebSocket();
  } else {
    const pill = $('conn-status');
    if (pill && transport.mode === 'DISCONNECTED') {
      if (transportAvail.ble.available && transportAvail.midi.available) pill.textContent = 'Ready — BLE / USB MIDI';
      else if (transportAvail.ble.available) pill.textContent = 'Ready — BLE-MIDI';
      else if (transportAvail.midi.available) pill.textContent = 'Ready — USB MIDI';
      else pill.textContent = 'Offline';
    }
  }
}

if (document.readyState === 'loading') {
  document.addEventListener('DOMContentLoaded', boot);
} else {
  boot();
}
