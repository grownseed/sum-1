// SUM-1 Lossless Wireless Audio Stream Demuxer & WAV/ZIP Writer (zero dependencies)

export const REC_HEADER_BYTES = 16;
export const REC_TRACK_NAMES = ['mst', 'ch1', 'ch2', 'ch3', 'ch4'];

const CRC_TABLE = (() => {
  const t = new Uint32Array(256);
  for (let i = 0; i < 256; i++) {
    let c = i;
    for (let k = 0; k < 8; k++) {
      c = (c & 1) ? ((c >>> 1) ^ 0xedb88320) : (c >>> 1);
    }
    t[i] = c >>> 0;
  }
  return t;
})();

export function crc32Update(crc, bytes) {
  let c = (crc ^ 0xffffffff) >>> 0;
  for (let i = 0; i < bytes.length; i++) {
    c = CRC_TABLE[(c ^ bytes[i]) & 0xff] ^ (c >>> 8);
  }
  return (c ^ 0xffffffff) >>> 0;
}

export function parseRecHeader(bytes) {
  if (!bytes || bytes.length < REC_HEADER_BYTES) return null;
  if (bytes[0] !== 0x53 || bytes[1] !== 0x31 || bytes[2] !== 0x52 || bytes[3] !== 0x31) {
    return null; // "S1R1"
  }
  const dv = new DataView(bytes.buffer, bytes.byteOffset, REC_HEADER_BYTES);
  const sampleRate = dv.getUint32(4, true);
  const mask = bytes[8] & 0x1f;
  const numTracks = bytes[9];
  const tap = bytes[10] ? 'pre' : 'post';
  const monoMask = bytes[11] & mask;
  const frameBytes = dv.getUint32(12, true);
  const trackNames = [];
  const trackChannels = [];
  const trackBits = [];
  let expectedFrameBytes = 0;
  for (let b = 0; b < 5; b++) {
    const bit = 1 << b;
    if (mask & bit) {
      const ch = (monoMask & bit) ? 1 : 2;
      trackNames.push(REC_TRACK_NAMES[b]);
      trackChannels.push(ch);
      trackBits.push(b);
      expectedFrameBytes += ch * 2;
    }
  }
  if (numTracks === 0 || trackNames.length !== numTracks || frameBytes !== expectedFrameBytes) {
    return null;
  }
  return { sampleRate, mask, monoMask, numTracks, tap, frameBytes, trackNames, trackChannels, trackBits };
}

export function sanitizeTakePrefix(raw, fallback = 'sum1-stems') {
  const s = String(raw || '').trim().replace(/[^a-zA-Z0-9_-]+/g, '-').replace(/^-+|-+$/g, '').slice(0, 32);
  return s || fallback;
}

export class RecDemuxer {
  constructor(header) {
    this.header = header;
    this.numTracks = header.numTracks;
    this.frameBytes = header.frameBytes;
    this.trackNames = header.trackNames;
    this.trackChannels = header.trackChannels || Array.from({ length: this.numTracks }, () => 2);
    this.trackBytes = this.trackChannels.map((c) => c * 2);
    this.chunks = Array.from({ length: this.numTracks }, () => []);
    this.trackPeaks = Array.from({ length: this.numTracks }, () => []);
    this.trackMaxPeak = new Array(this.numTracks).fill(0);
    this.carry = new Uint8Array(0);
    this.totalFrames = 0;
    this.totalBytes = 0;
  }

  push(chunk) {
    if (!chunk || chunk.length === 0) return 0;
    let buf = chunk;
    if (this.carry.length > 0) {
      buf = new Uint8Array(this.carry.length + chunk.length);
      buf.set(this.carry, 0);
      buf.set(chunk, this.carry.length);
    }
    const frames = Math.floor(buf.length / this.frameBytes);
    const used = frames * this.frameBytes;
    if (frames > 0) {
      if (this.numTracks === 1) {
        this.chunks[0].push(buf.slice(0, used));
      } else {
        const tb = this.trackBytes;
        const out = tb.map((n) => new Uint8Array(frames * n));
        const fb = this.frameBytes;
        const offsets = new Array(this.numTracks);
        let cur = 0;
        for (let t = 0; t < this.numTracks; t++) {
          offsets[t] = cur;
          cur += tb[t];
        }
        for (let f = 0; f < frames; f++) {
          const base = f * fb;
          for (let t = 0; t < this.numTracks; t++) {
            const n = tb[t];
            const s = base + offsets[t];
            const d = out[t];
            const dstOff = f * n;
            d[dstOff] = buf[s];
            d[dstOff + 1] = buf[s + 1];
            if (n === 4) {
              d[dstOff + 2] = buf[s + 2];
              d[dstOff + 3] = buf[s + 3];
            }
          }
        }
        for (let t = 0; t < this.numTracks; t++) {
          this.chunks[t].push(out[t]);
        }
      }
      for (let t = 0; t < this.numTracks; t++) {
        const last = this.chunks[t][this.chunks[t].length - 1];
        const pk = measurePcmPeak(last, this.trackChannels[t]);
        const v = Math.max(pk.l, pk.r);
        if (v > this.trackMaxPeak[t]) this.trackMaxPeak[t] = v;
        const arr = this.trackPeaks[t];
        arr.push(v);
        if (arr.length > 90) arr.shift();
      }
      this.totalFrames += frames;
      this.totalBytes += used;
    }
    this.carry = used < buf.length ? buf.slice(used) : new Uint8Array(0);
    return frames;
  }

  trackPcmBytes(idx = 0) {
    return this.totalFrames * (this.trackBytes[idx] || 4);
  }
}

export function buildWavBlobParts(chunks, pcmBytes, sampleRate = 44100, channels = 2) {
  const hdr = new Uint8Array(44);
  const dv = new DataView(hdr.buffer);
  const blockAlign = channels * 2;
  const byteRate = sampleRate * blockAlign;
  hdr.set([0x52, 0x49, 0x46, 0x46], 0); // RIFF
  dv.setUint32(4, 36 + pcmBytes, true);
  hdr.set([0x57, 0x41, 0x56, 0x45], 8); // WAVE
  hdr.set([0x66, 0x6d, 0x74, 0x20], 12); // fmt 
  dv.setUint32(16, 16, true); // PCM chunk size
  dv.setUint16(20, 1, true); // PCM format
  dv.setUint16(22, channels, true);
  dv.setUint32(24, sampleRate, true);
  dv.setUint32(28, byteRate, true);
  dv.setUint16(32, blockAlign, true);
  dv.setUint16(34, 16, true); // bits per sample
  hdr.set([0x64, 0x61, 0x74, 0x61], 36); // data
  dv.setUint32(40, pcmBytes, true);
  return [hdr, ...chunks];
}

export function buildStoreZipParts(entries) {
  const enc = new TextEncoder();
  const bodyParts = [];
  const cdParts = [];
  let offset = 0;
  let cdSize = 0;

  for (const e of entries) {
    const nameBytes = enc.encode(e.name);
    let crc = 0;
    for (const p of e.parts) crc = crc32Update(crc, p);
    const size = e.size >>> 0;

    // Local file header (30 + nameLen)
    const lh = new Uint8Array(30 + nameBytes.length);
    const ldv = new DataView(lh.buffer);
    ldv.setUint32(0, 0x04034b50, true);
    ldv.setUint16(4, 20, true); // version needed
    ldv.setUint16(6, 0, true);  // flags
    ldv.setUint16(8, 0, true);  // method STORE
    ldv.setUint16(10, 0, true); // mod time
    ldv.setUint16(12, 0x5421, true); // mod date
    ldv.setUint32(14, crc, true);
    ldv.setUint32(18, size, true);
    ldv.setUint32(22, size, true);
    ldv.setUint16(26, nameBytes.length, true);
    ldv.setUint16(28, 0, true);
    lh.set(nameBytes, 30);

    bodyParts.push(lh, ...e.parts);

    // Central directory header (46 + nameLen)
    const ch = new Uint8Array(46 + nameBytes.length);
    const cdv = new DataView(ch.buffer);
    cdv.setUint32(0, 0x02014b50, true);
    cdv.setUint16(4, 20, true);
    cdv.setUint16(6, 20, true);
    cdv.setUint16(8, 0, true);
    cdv.setUint16(10, 0, true); // method STORE
    cdv.setUint16(12, 0, true);
    cdv.setUint16(14, 0x5421, true);
    cdv.setUint32(16, crc, true);
    cdv.setUint32(20, size, true);
    cdv.setUint32(24, size, true);
    cdv.setUint16(28, nameBytes.length, true);
    cdv.setUint16(30, 0, true);
    cdv.setUint16(32, 0, true);
    cdv.setUint16(34, 0, true);
    cdv.setUint16(36, 0, true);
    cdv.setUint32(38, 0, true);
    cdv.setUint32(42, offset, true);
    ch.set(nameBytes, 46);

    cdParts.push(ch);
    offset += lh.length + size;
    cdSize += ch.length;
  }

  const eocd = new Uint8Array(22);
  const edv = new DataView(eocd.buffer);
  edv.setUint32(0, 0x06054b50, true);
  edv.setUint16(4, 0, true);
  edv.setUint16(6, 0, true);
  edv.setUint16(8, entries.length, true);
  edv.setUint16(10, entries.length, true);
  edv.setUint32(12, cdSize, true);
  edv.setUint32(16, offset, true);
  edv.setUint16(20, 0, true);

  return [...bodyParts, ...cdParts, eocd];
}

export function formatRecStamp(date = new Date()) {
  const pad = (n) => String(n).padStart(2, '0');
  return `${date.getFullYear()}${pad(date.getMonth() + 1)}${pad(date.getDate())}-${pad(date.getHours())}${pad(date.getMinutes())}${pad(date.getSeconds())}`;
}

export function measurePcmPeak(chunk, channels = 2) {
  if (!chunk || chunk.length < 2) return { l: 0, r: 0 };
  const dv = new DataView(chunk.buffer, chunk.byteOffset, chunk.byteLength);
  if (channels === 1) {
    let maxA = 0;
    for (let i = 0; i + 1 < chunk.byteLength; i += 2) {
      const s = dv.getInt16(i, true);
      const a = s < 0 ? -s : s;
      if (a > maxA) maxA = a;
    }
    const p = Math.min(255, maxA >> 7);
    return { l: p, r: p };
  }
  let maxL = 0;
  let maxR = 0;
  for (let i = 0; i + 3 < chunk.byteLength; i += 4) {
    const sl = dv.getInt16(i, true);
    const sr = dv.getInt16(i + 2, true);
    const al = sl < 0 ? -sl : sl;
    const ar = sr < 0 ? -sr : sr;
    if (al > maxL) maxL = al;
    if (ar > maxR) maxR = ar;
  }
  return { l: Math.min(255, maxL >> 7), r: Math.min(255, maxR >> 7) };
}

export function levelToGainQ15(lvl) {
  const v = Math.max(0, Math.min(255, lvl | 0));
  return Math.floor((v * v * 819) / 1024);
}

export function measureMixPeak(trackChunks, trackChannels, masterCfg) {
  if (!masterCfg || masterCfg.mute || !masterCfg.dacEnabled || !trackChunks || trackChunks.length === 0) {
    return { l: 0, r: 0 };
  }
  const nTracks = trackChunks.length;
  const views = new Array(nTracks);
  let frames = Infinity;
  for (let t = 0; t < nTracks; t++) {
    const c = trackChunks[t];
    if (!c) return { l: 0, r: 0 };
    const ch = trackChannels[t] === 1 ? 1 : 2;
    const f = Math.floor(c.byteLength / (ch * 2));
    if (f < frames) frames = f;
    views[t] = new DataView(c.buffer, c.byteOffset, c.byteLength);
  }
  if (!Number.isFinite(frames) || frames <= 0) return { l: 0, r: 0 };

  const mPot = levelToGainQ15(masterCfg.vol ?? 0);
  const mTrim = levelToGainQ15(masterCfg.trim ?? 200);
  const mGain = Math.min(65535, (mPot * (mTrim >> 1)) >> 14);
  const pan = masterCfg.pan ?? 0;
  const mGl = pan > 0 ? ((mGain * (64 - pan)) >> 6) : mGain;
  const mGr = pan < 0 ? ((mGain * (64 + pan)) >> 6) : mGain;
  const drv = (256 + (masterCfg.lim ?? 0)) / 256;
  const sL = (mGl / 32768) * drv;
  const sR = (mGr / 32768) * drv;
  const isMono = Boolean(masterCfg.mono);

  let maxL = 0;
  let maxR = 0;
  for (let f = 0; f < frames; f++) {
    let sl = 0;
    let sr = 0;
    for (let t = 0; t < nTracks; t++) {
      if (trackChannels[t] === 1) {
        const s = views[t].getInt16(f * 2, true);
        sl += s;
        sr += s;
      } else {
        const o = f * 4;
        sl += views[t].getInt16(o, true);
        sr += views[t].getInt16(o + 2, true);
      }
    }
    if (sl > 65535) sl = 65535;
    else if (sl < -65535) sl = -65535;
    if (sr > 65535) sr = 65535;
    else if (sr < -65535) sr = -65535;
    if (isMono) {
      const mm = (sl + sr) * 0.5;
      sl = mm;
      sr = mm;
    }
    const al = Math.abs(sl * sL);
    const ar = Math.abs(sr * sR);
    if (al > maxL) maxL = al;
    if (ar > maxR) maxR = ar;
  }
  return {
    l: Math.min(255, Math.min(32767, Math.round(maxL)) >> 7),
    r: Math.min(255, Math.min(32767, Math.round(maxR)) >> 7),
  };
}

export class LiveAudioMonitor {
  constructor(opts = {}) {
    this.targetLatencySec = opts.targetLatencySec ?? 0.08;
    this.maxLatencySec = opts.maxLatencySec ?? 0.24;
    this.minChunkFrames = opts.minChunkFrames ?? 1024;
    this.AudioContextCtor = opts.AudioContextCtor || null;
    this.ctx = null;
    this.analyser = null;
    this.fftBins = null;
    this.sampleRate = 44100;
    this.channels = 2;
    this.active = false;
    this.nextTime = 0;
    this.pending = new Uint8Array(0);
    this.sources = new Set();
  }

  _ensureCtx(sampleRate) {
    if (!this.ctx) {
      const Ctor = this.AudioContextCtor
        || (typeof window !== 'undefined' ? (window.AudioContext || window.webkitAudioContext) : null);
      if (!Ctor) return null;
      this.ctx = new Ctor({ sampleRate });
      if (typeof this.ctx.createAnalyser === 'function') {
        this.analyser = this.ctx.createAnalyser();
        this.analyser.fftSize = 512;
        this.analyser.smoothingTimeConstant = 0.72;
        this.analyser.connect(this.ctx.destination);
        this.fftBins = new Uint8Array(this.analyser.frequencyBinCount);
      }
    }
    return this.ctx;
  }

  getSpectrum() {
    if (!this.active || !this.analyser || !this.fftBins) return null;
    this.analyser.getByteFrequencyData(this.fftBins);
    return this.fftBins;
  }

  start(sampleRate = 44100, channels = 2) {
    const sr = sampleRate || 44100;
    const ch = channels === 1 ? 1 : 2;
    const ctx = this._ensureCtx(sr);
    if (!ctx) return false;
    if (this.active && this.sampleRate === sr && this.channels === ch) {
      if (ctx.state === 'suspended' && ctx.resume) ctx.resume().catch(() => {});
      return true;
    }
    this._clearSources();
    this.sampleRate = sr;
    this.channels = ch;
    this.pending = new Uint8Array(0);
    this.nextTime = 0;
    this.active = true;
    if (ctx.state === 'suspended' && ctx.resume) ctx.resume().catch(() => {});
    return true;
  }

  _clearSources() {
    for (const src of this.sources) {
      try { src.onended = null; src.stop(); } catch { /* noop */ }
      try { src.disconnect(); } catch { /* noop */ }
    }
    this.sources.clear();
  }

  stop() {
    this.active = false;
    this._clearSources();
    this.pending = new Uint8Array(0);
    this.nextTime = 0;
    if (this.ctx && this.ctx.state === 'running' && this.ctx.suspend) {
      this.ctx.suspend().catch(() => {});
    }
  }

  pushPcm(chunk) {
    if (!this.active || !this.ctx || !chunk || chunk.length === 0) return 0;
    const bytesPerFrame = this.channels * 2;
    let buf = chunk;
    if (this.pending.length > 0) {
      buf = new Uint8Array(this.pending.length + chunk.length);
      buf.set(this.pending, 0);
      buf.set(chunk, this.pending.length);
    }
    const availFrames = Math.floor(buf.length / bytesPerFrame);
    if (availFrames < this.minChunkFrames) {
      this.pending = buf.slice();
      return 0;
    }
    const usedBytes = availFrames * bytesPerFrame;
    const abuf = this.ctx.createBuffer(this.channels, availFrames, this.sampleRate);
    const dv = new DataView(buf.buffer, buf.byteOffset, usedBytes);
    if (this.channels === 1) {
      const out = abuf.getChannelData(0);
      for (let i = 0; i < availFrames; i++) {
        out[i] = dv.getInt16(i * 2, true) / 32768;
      }
    } else {
      const outL = abuf.getChannelData(0);
      const outR = abuf.getChannelData(1);
      for (let i = 0; i < availFrames; i++) {
        const o = i * 4;
        outL[i] = dv.getInt16(o, true) / 32768;
        outR[i] = dv.getInt16(o + 2, true) / 32768;
      }
    }
    this.pending = usedBytes < buf.length ? buf.slice(usedBytes) : new Uint8Array(0);

    const now = this.ctx.currentTime;
    if (this.nextTime < now + 0.015 || this.nextTime > now + this.maxLatencySec) {
      this.nextTime = now + this.targetLatencySec;
    }
    const src = this.ctx.createBufferSource();
    src.buffer = abuf;
    src.connect(this.analyser || this.ctx.destination);
    src.onended = () => {
      this.sources.delete(src);
      try { src.disconnect(); } catch { /* noop */ }
    };
    this.sources.add(src);
    src.start(this.nextTime);
    this.nextTime += abuf.duration;
    return availFrames;
  }
}
