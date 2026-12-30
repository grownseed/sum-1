# SUM-1 Design Notes

Technical reference for developers. If you just want to *use* SUM-1, start with
the [README](../README.md), [SETUP.md](SETUP.md) and [USER_GUIDE.md](USER_GUIDE.md).

**Contents**

1. [Overview and goals](#1-overview-and-goals)
2. [Hardware constraints](#2-hardware-constraints)
3. [USB power and hub requirements](#3-usb-power-and-hub-requirements)
4. [USB host subsystem](#4-usb-host-subsystem)
5. [Audio pipeline](#5-audio-pipeline)
6. [User interface model](#6-user-interface-model)
7. [Tempo and USB-MIDI clock](#7-tempo-and-usb-midi-clock)
8. [Networking, wireless audio and debug](#8-networking-wireless-audio-and-debug)
9. [Build, versioning and release](#9-build-versioning-and-release)
10. [Code layout](#10-code-layout)
11. [Roadmap and open questions](#11-roadmap-and-open-questions)
12. [Appendix: Phase 0 feasibility verdict](#12-appendix-phase-0-feasibility-verdict)

---

## 1. Overview and goals

SUM-1 is bare-metal firmware for both the **M-VAVE FM-1** (JieLi AC7911B / WL82)
and the **M-VAVE SMK-37 (Pro / Elite / MKE-P37)** (`AC791N` / WL82, `pi32v2` core,
[felucca-bsp](https://github.com/hugelton/felucca-bsp) chip support + board I/O
adapters). The unit runs as a **USB host**; each UAC1 audio device behind a
self-powered hub becomes one of four mixer channels, mixed into the CS4344
3.5 mm DAC.

```
 USB hub ports 1..4 ──► TIMER5 ISR (20 kHz, SOF-paced round-robin)
                           │ raw UAC1 PCM packets
                           ▼
                  4 × lock-free PCM ring (1024 frames, SPSC)
                           │
                           ▼  ALNK0 ISR (44.1 kHz, I²S → CS4344)
        per channel: drift-locked resampler → Input Strip → Anti-FB → Vocoder/Auto-Tune/Choir → 13 stackable FX → Stutter
                     → level / pan / mute / solo → meters
                           │ sum
                           ▼
        Master: 13 stackable FX → Stutter → shared Echo & Reverb buses → Mono/Lim → soft limiter → DAC
                           │ optional post/pre-fader tap → 136 KiB SPSC PCM ring → /api/rec (S1R1)

 main loop: UI (240×240 TFT, keys/pads/faders/wheels, encoders, LEDs), hub polling, Wi-Fi/BBS/rec TX, MIDI clock
```

Design goals: zero gaps on the audio inputs, minimal menu depth (the whole
instrument is reachable from the board's native controls), safe to flash and
recover at any time, and shared chip-level code cleanly separated from board I/O.

## 2. Hardware constraints

| Constraint | Impact |
| --- | --- |
| USB0 is **full-speed only** (12 Mbps) | About 1350 B/ms usable for audio. 4 × 16-bit 48 kHz stereo ≈ 62 % of a frame; 4 × 24-bit stereo goes over budget. |
| USB0 SIE has **one global function address** (`FADDR`) | Only one device is addressed at a time; several devices are served by switching `FADDR` between transactions inside each 1 ms frame. |
| Only **EP4** has a large FIFO and its own DMA slot | All audio goes through one shared host RX endpoint, round-robin across devices. |
| Host TX endpoints are `EP1..EP4` | Used for concurrent 4-port USB-MIDI clock and controller output (`s1_usb_host.h` / [§7](#7-tempo-and-usb-midi-clock)). |
| **No 5 V VBUS output**, passive `Rd` CC pull-downs | Hubs need external 5 V — see [§3](#3-usb-power-and-hub-requirements). |
| Each input device has **its own clock** | One drift-locked resampler per channel before mixing. |
| The port is **Host or Device**, never both | The mixer cannot also appear as a USB audio interface on a computer; live zero-latency hardware output is the 3.5 mm DAC, while lossless 44.1 kHz PCM stems & ~80 ms browser monitoring stream over Wi-Fi / USB-C NCM via `/api/rec`. |
| ~148 KiB+ RAM headroom (`.bss end < 0x01c7a000`) | Ring sizes, echo buffer (16384 × 16-bit), FX state, and the **136 KiB** (`139,264 B`) wireless recorder PCM ring sit inside the 456 KiB RAM map (reclaimed via the 20-row banded TFT renderer, right-sized stacks/buffers, and `-DS1_NO_WIFI_OTA=1`); `build_fwsc.py` fails the build if `.bss` reaches `_guard0` (`0x01c7a000`) or `.ram_text` exceeds `24,576 B`. |

## 3. USB power and hub requirements

This is the "why do I need a splitter?" section; the README has the plain-language version.

**No upstream power.** The FM-1's USB-C port outputs **0 V** on VBUS and presents
passive 5.1 kΩ `Rd` pull-downs on CC. Two classes of hub then refuse to work:

1. **Spec-compliant USB 2.0 hubs** gate their `D+` pull-up (full-speed attach
   signalling) on 5 V being present on upstream VBUS (USB 2.0 §7.1.5). With 0 V
   upstream they never announce themselves.
2. **USB-C PD hubs** wait for a USB PD `DR_Swap`/power negotiation that the passive-`Rd`
   FM-1 cannot send. (A hub's own PD-in port must be left unplugged.)

So 5 V must be *injected* on the hub's upstream VBUS from a separate source, and
the hub's CC must see a plain `Rp` host (`56 kΩ` on a passive `A→C` adapter, or the
`OUT` port of a PD-less USB-C splitter), while `D+`/`D−` still come from the FM-1.

**Charger-detect signalling on `D+`/`D−`.** Power banks and wall chargers often
short `D+`/`D−` or bias them with a resistor divider (BC 1.2 "dedicated charging
port", Apple/Samsung dividers) to advertise fast charge. If the power source's
data pins share the hub's data lines (a Y-cable that passes all four wires of the
power plug) the lines sit high (`SE1`, `ln=3` in `s1_debug.py diag`), and the
hub never enumerates. Hence either **tape over the two centre pins of the USB-A
power plug**, or use a splitter that physically separates data from power.

Verified topologies:

| Setup | Status |
| --- | --- |
| FM-1 → USB-C OTG Y-cable → USB-A(M)→USB-C(F) adapter (`56 kΩ Rp`) → UGREEN 4-port USB-C 3.2 hub; power-bank plug's `D+`/`D−` taped; hub's PD port unplugged | **Verified** (all Phase 0/1 measurements) |
| FM-1 → 3-port USB-C data/5 V power splitter (`DATA` in, `PWR` from bank, `OUT` → hub) | **Ordered, not yet tested.** Should work without tape: `PWR` has `Rd` (5 V from a bank), `OUT` provides 5 V + `Rp`, `DATA` passes `D+`/`D−` only. |

Avoid anything with a PD controller between the FM-1 and the hub (same `DR_Swap`
problem as the hub's own PD port).

## 4. USB host subsystem

Implementation: [`src/platform/wl82/s1_usb_host.h`](../src/platform/wl82/s1_usb_host.h)
(included by `sum1_wl82.c` after felucca-bsp's `chip/usb.c`), descriptor parsing in
[`src/usb/uac_host_desc.h`](../src/usb/uac_host_desc.h), channel table/stat maths in
[`src/mix/s1_stream.[ch]`](../src/mix/).

### 4.1 Enumeration

The main loop runs EP0 control transfers: hub detection and per-port power/reset,
`GET_DESCRIPTOR` (2048 B config buffer for composite devices such as webcams),
parsing UAC1 AudioStreaming IN + USB-MIDI 1.0 interfaces, `SET_CONFIGURATION`,
`SET_INTERFACE` and sample-rate `SET_CUR`. Non-UAC1 or low-speed devices are
counted as *skipped*. Devices with a USB-MIDI interface additionally get a
MIDI-clock transmit endpoint ([§7](#7-tempo-and-usb-midi-clock)).

### 4.2 Multi-device capture: SOF-paced `BULK-EMU`

The key unknown of the project was whether the AC79 SIE could issue more than one
isochronous IN per 1 ms frame on a shared endpoint with `FADDR` changing between
transactions. Phase 0 answered it ([§12](#12-appendix-phase-0-feasibility-verdict)).

Two request styles are implemented on the shared EP4 (GLO → **USB POLL**):

1. **`ISO`** — spec-correct isochronous. The SIE schedules at most one ISO IN per
   frame, so with *N* devices each gets about 1/*N* of its audio.
2. **`BULK-EMU`** (default) — `RXTYPE` = bulk with the data toggle cleared before
   every request. The device still answers its ISO endpoint with DATA0, but the
   SIE sends the IN token immediately, so several transactions fit in one frame.

The TIMER5 ISR (≈10 kHz) runs one sweep per **1 ms SOF tick** (`S_FRAME1`): for
channels `0..N-1` it points `FADDR`/`RXTYPE` at the device, writes `ClrDataTog | ReqPkt`,
and on `RxPktRdy` / error / 3 ms timeout records the result and immediately issues
the next channel. Pacing to exactly one sweep per SOF is critical: hammering the
same ISO endpoint several times inside one frame wedges EP4 `S_RXCSR1` at `0x03`.
ISR time stays ≈100 µs with zero overruns.

### 4.3 Dual role (host ⇄ PC device)

`USB ROLE = AUTO` boots in **device mode** for ~1.5 s so M-UPGRADE flashing works
immediately, then becomes host. While idle in host mode (no channels streaming) the
driver periodically probes for a PC (`S1H_DRP_IDLE_MS` 2.5 s idle, 400 ms probe
window extended up to 2 s if a PC begins enumeration) and drops back to device mode;
it returns to host 2.5 s after the PC disappears (`S1H_DEV_LOST_MS`). `HOST ONLY`
and `DEVICE (PC)` force a role from the GLO screen.

### 4.4 Hot-plug and port-to-channel mapping

- **Port ↔ channel is 1:1.** Hub ports 1..4 map to CH1..CH4; a root-attached
  device or port > 4 takes the first free slot. A channel therefore keeps its
  level, pan, Anti-FB and all FX across unplug/replug.
- **Detection without Hub interrupt-IN.** Polling the hub's Interrupt IN endpoint
  (`EP3 RX`) and dropping `ReqPkt` on NAK **wedges the MUSB SIE** and kills the first
  audio channel polled afterwards. Instead, in the idle gap the main loop checks
  **one port every 400 ms** (`S1H_HUB_SCAN_MS`, full 4-port scan = 1.6 s) with
  `GET_PORT_STATUS` on EP0, taking `s1h_bus_lock()` (waits for TIMER5 to pause
  cleanly at the end of a 1 ms sweep). Cost: 1000 pkt/s, 0 errors.
- **Plug-in sequence.** A new connection is debounced for 150 ms with audio still
  streaming, then **`s1h.run` is held quiet across `PORT_RESET` → Address-0
  enumeration → `SET_INTERFACE`** (~60–80 ms). Hammering the other ports while a
  Full-Speed hub repeater is resetting a port stalls the hub's reset state machine
  (`st=0x0111 CONN RST PWR`). That's the source of the single ~70–200 ms pause on
  the *other* channels at plug-in (accepted for now).
- **`s1h_bus_lock()` must never fail open.** An earlier version let EP0 transfers
  race TIMER5 when the lock timed out; the lock now guards channels during hot-plug.
- **Unplug** is just the port-status change: that channel's ring is cleared and
  `active=0`, nothing else is disturbed.

### 4.5 USB-MIDI transmit (`EP1..EP4` TX)

All four host TX endpoints (`EP1..EP4`) support `S_TXCSR2 = 0x20` (`MODE = TX`),
concurrent with audio RX on `EP4` (`fm1_usb_ep4_txbuf` / `fm1_usb_ep4_send`).
MIDI events queue into per-port 64-byte ring buffers with live CC coalescing
(newest value wins per `(ch, cc)` before drain) and up to 16 4-byte USB-MIDI
event packets packed per bulk transaction. `s1h_probe_one()` probes both
Audio+MIDI composite devices and standalone MIDI-only devices, storing a
64-bit `dev_id` fingerprint plus an 8-char uppercase `iProduct` label per hub port.
(`TxPktRdy | FIFONotEmpty`); `0x20` = `RxStall` and `0x84` = `NAKTimeout | Error`.
An endpoint is quarantined after 3 consecutive errors so a misbehaving device can't
disturb audio. On SMK-37, MIDI notes, CCs, wheels, sustain pedal, and 24 PPQN
clock are also mirrored to UART1 3.5 mm TRS MIDI Out (`PC7`, `smk37_trs_midi.h`).

**Why USB-MIDI on the hub is TX-only alongside UAC1 audio:** Bench testing on the
live WL82 SIE confirmed that Bulk `S_RXINTERVAL NAKLimit` (`1..3`), `ISO-peek`
(`194–197 µs`), and `150 µs` in-frame Bulk IN aborts all fail to assert
hardware `NAKTimeout` (`0x08`) on idle endpoints; clearing `ReqPkt` mid-NAK on
`EP1..EP3 RX` immediately starves/wedges `EP4` audio RX (`NR=500`). Incoming
controller/synth MIDI alongside live USB audio therefore uses BLE-MIDI or
(on FM-1) the 3.5 mm TRS MIDI IN jack.

### 4.6 USB Audio Send (`UAC1 ISO OUT`)

`src/usb/uac_host_desc.h` also parses UAC1 AudioStreaming **OUT** interfaces
(`bEndpointAddress < 0x80`, Type I 16-bit PCM, mono or stereo, 8–48 kHz),
preferring compact mono formats (`≤ 64 B/ms`, `22.05 > 16 > 32 kHz`) when
offered so they fit `EP1–EP4` at `< 3.5%` Full-Speed bus load, and falling back
to `44.1 / 48 kHz` stereo on `EP4 TX` (MIDI TX prefers `EP1–EP3` so `EP4 TX`
remains free for `> 64 B` stereo audio). Selecting a `DST` port (`P1–P4`)
switches that device's interface between alt 0 (idle) and the selected alt
setting (plus `SET_CUR` sample rate when supported).

In the audio ISR (`s1_mixer_render()`), a single Send bus taps `CH1–CH4` or
`Master` (`PRE`/`POST`, with XIP-placed `S1_FAR` helpers to protect the
`24 KiB` `.ram_text` budget), applies a `44.1 kHz → tx_rate` drift-servo
resampler into a `1024`-frame lock-free SPSC TX ring, and feeds `TIMER5` via
`s1_mixer_pop_send_pcm()` using exact 1 ms Bresenham packet sizing. Because
the WL82 MUSB host SIE holds Isochronous TX (`TxPktRdy | FIFONotEmpty`, `0x03`)
until the **next 1 ms SOF boundary**, `s1h_audio_tx_isr_service()` pre-arms
each packet after the `EP4 RX` sweep / MIDI TX / hub EP0 gap and holds
`S_FADDR` undisturbed across SOF (flushing only on hardware error `0xA4`,
`> 350 µs` past target SOF, or `2.0 ms`). When `DST` shares an input channel
on the same hub port: `SRC == DST` engages the **self-loop guard** (silent
TX), and `SRC == MST` engages automatic **Master mix-minus** (subtracting that
port's own input).

Settings persist inside `s1_store_blob_t.reserved1[88..95]` (backwards
compatible with v3 flash blobs). Wire control uses `S1_PG_SEND = 9` and
`S1_PKT_SEND_SNAPSHOT = 0x0B` (`80 B`), synced with BBS (`#mst-send-row`,
`#mst-send-pill`, and LCD `MST EDIT 3/3 SEND`). For firmware authors building
compatible receivers (such as HUM-1 or standalone USB DAC/FX boxes), see the
standalone spec in [USB_AUDIO_SEND_SPEC.md](USB_AUDIO_SEND_SPEC.md).

## 5. Audio pipeline

Implementation: [`src/mix/s1_mixer.[ch]`](../src/mix/s1_mixer.c). Portable, no
hardware access; shared WL82 ISR glue lives in `src/platform/wl82/sum1_wl82.c`.

**Concurrency.** Lock-free single-producer/single-consumer: the TIMER5 ISR calls
`s1_mixer_push_pcm()` (decodes 16/24-bit LE, 1..8 channels → stereo 16-bit ring);
the ALNK0 ISR (44.1 kHz, Q23 samples, `HALF_FRAMES` = 256) calls
`s1_mixer_render()`; the main loop writes only atomic parameter bytes.

**Per-channel chain** (in `s1_mixer_render`):

1. **Drift-locked resampler.** Source rates 8–48 kHz; each ring targets
   `src_rate/86` frames (clamped 192..512, ≈ 11.6 ms). The read step is
   `base_step + clamp(2·(fill − target), ±512)` (Q16), so the ring level servos the
   rate and absorbs clock drift; linear interpolation; underrun → re-prime.
2. **Stage-0 Input Strip & 3-Band EQ** (`s1_ch_in_t`, `s1_eq_cfg_t`): `ST`/`L`/`R`/`L+R` routing, phase
   invert, `-12..+18 dB` pre-gain, `80/120/180 Hz` 1-pole low-cut, and fixed-point biquad 3-band EQ (`LO`/`MD`/`FRQ`/`HI`, ±12 dB, fast-path bypass when flat).
3. **Anti-Feedback** (`W16` `FB`, if `AMT > 0`): HPF 60–300 Hz, noise gate,
   Bode/Hilbert frequency shifter (4-stage all-pass quadrature splitter, 0–12 Hz).
4. **Vocoder / Auto-Tune / Choir / Dry Chromatic Tuner**: either the 12-band half-rate (22.05 kHz) polyphonic
   vocoder (`s1_vocoder.[ch]`, when `LFO` is active on this channel, with carrier,
   formant band shift `FMT`, release smear `REL`, and chord mode), or the
   per-channel half-rate fixed-point Auto-Tune (`s1_autotune.[ch]`, `W14` `TN` FX:
   11.025 kHz YIN pitch detector + pitch-synchronous dual-head granular shifter — or chromatic read-only dry tuner via `s1_at_feed_block` when `TN` is focused with `MIX = 0`, even while muted)
   and/or 4-voice Choir (`s1_choir.[ch]`, `W15` `CH` FX, sharing the channel's
   22.05 kHz ring buffer and YIN tracker). Key/scale/range come from `EDIT`
   (Master song key or per-channel override).
5. **13 stackable FX** (only enabled ones run, contiguous `0..12`; `OCT−` bypasses creative FX on the active bus while keeping `FB`/EQ/Input Strip safe): `LP`, `HP`,
   `CR` (bit/rate), `DR`, `GT`/`TR` (tempo-locked, Q24 `beat_phase`), `MN`, `KL`,
   `EC` (send), `RV` (send), `CP` (4:1 compressor + BPM sidechain pump), `PH`
   (4-stage stereo all-pass phaser), and `ST` (shared half-rate BPM beat stutter).
6. **Click-free gain slew, Sidechain / Ducker, mute/solo, post-fader echo/reverb sends, peak/clip metering.** Channel and Master gains slew at 192 Q15 steps/sample; a 64-frame-rate proportional Sidechain / Ducker (`SRC`: `CH1–4` post-fader, `1 LP–4 LP` ~150 Hz 2-pole LPF kick detector, `1 PR–4 PR` pre-fader ghost key) attenuates non-trigger channels with fast attack and exponential release.
7. Summed into the **Master bus**, which runs Master **3-band EQ** + the 13 stackable FX (`0..12`),
   adds the shared **dub echo** (16384-sample mono delay, tempo-divided, damped
   feedback ≤ ≈ 0.875) and shared **stereo reverb** (half-rate 22.05 kHz pre-delay +
   4 prime combs + 2 all-pass diffusers), optional stereo-to-mono fold (`MNO`),
   soft-limiter drive (`LIM`), smooth **Master Fade** (`OCT+`, `master_fade_q20` ramp), and **Q23 soft limiter** (`soft_clip_q23`).

Notes / current limitations of the DSP:

- The echo bus is shared: its time/feedback/tone come from the Master `ECH` slot, or
  otherwise the first channel with `ECH` enabled.
- All gains use clamped `[-65535, 65535]` intermediates and `gain >> 1` pre-scaling
  to stay within 32-bit range (an earlier overflow bug).
- FX parameters are 8-bit (`p[0] == 0` = bypass); the UI maps knob steps of 8 (32 on
  `DIV`-style parameters).

## 6. User interface model

Implementation: [`src/ui/s1_ui.[ch]`](../src/ui/s1_ui.c) (state machine, LEDs, screens)
and [`src/ui/s1_text.[ch]`](../src/ui/s1_text.c) (5×7 bitmap font, 240×240 RGB565
framebuffer, gradient meters). Fully portable and covered by host tests.

- **Board capabilities (`S1_CAP_*`) & SMK-37 Tier-2 hardware surface:** Each
  board provides `s1_board_cfg.h` capability defines (`S1_CAP_KEYS`,
  `S1_CAP_PADS`, `S1_CAP_FADERS`, `S1_CAP_WHEELS`, `S1_CAP_RGB`,
  `S1_CAP_TRS_MIDI_OUT`, `S1_KNOB_LABEL_BASE`) and `s1_board_io.h`. On SMK-37,
  `s1_ui` renders 16 RGB pad palettes via `smk37_padled.h` (Green/Teal FX 1–8/9–16
  via `<`/`>`, Blue `CH1–4` select, Orange `CH1–4` mute, `PATCH` + pad 8/9
  Scenes 1–2 overlay, and Hold `SEQ` + top pads 0–7 quick MIDI overlay on `MIXER`
  (reusing the `SEQ` top-row port/Hold/Layer/Clock/Panic palette without triggering
  FX or leaving `MIXER`); and `SEQ` port/Hold/Layer/Clock/Panic/CC-bank/mute pads),
  4 bankable faders (`LVL`/`PAN`/`ECHO`/`REVERB`) with soft takeover & top-bar
  `F:*` badge, FX-aware Pitch/Mod wheels (Momentary Master LPF/HPF & focused FX
  depth on `MIXER`, Pitch Bend / CC#1 elsewhere), 37 velocity-sensitive keys (live
  MIDI on `MIXER`/`SEQ` and 22-white-key Vocoder), and 1/4" sustain pedal (`CC#64` / Vocoder `HOLD`).
- **Scope** = `held_ch >= 0 ? held_ch : selected_ch` (−1 = Master). Black keys 1–4
  (or Blue pads 8–11 on SMK-37) implement *hybrid* selection: a tap shorter than
  `S1_BK_HOLD_MS` (350 ms) with no other input **latches** the channel; a longer
  press or any activity while held makes it a momentary **peek** that snaps back
  on release. Black keys 5–8 (or Orange pads 12–15) toggle `CH1`–`CH4` mute
  directly without changing scope, and black keys 9–10 (`C♯5`, `D♯5`, or
  `PATCH` + pad 8/9 on SMK-37) store/recall two flash-persisted Quick Mix/FX
  scenes (`S1_SCENE_COUNT`, skipping Anti-Feedback, Input Strip, Ducker, and BPM).
- **White keys 1–16** (or top-row Green/Teal pads 0–7 switched by `<`/`>` on
  SMK-37) focus FX slots (`W1..W13` `LP..ST` contiguous on any scope; `W14` `TN`,
  `W15` `CH`, and `W16` `FB` auto-select an input channel from Master); K1–K4
  (`K5–K8` on SMK-37) edit that slot's 4 params on the active scope. Re-tapping
  the currently focused FX unselects back to Mix Levels; long-press
  (`S1_LONG_PRESS_MS` 550 ms) resets the slot.
- **Safety, bypass, fade & solo shortcuts:** `REC` requires a `550 ms` hold to reset the active
  bus (preventing accidental live wipes); `SEL` toggles channel solo on tap and clears
  all solos on a `550 ms` hold from any channel scope (or immediately in Master scope); outside Vocoder/GLO, `OCT−` toggles bus FX bypass (tap latch, `>= 350 ms` hold for momentary A-B peek) and `OCT+` triggers smooth Master Fade-Out/In.
- **Direct 3-Band EQ (`S1_KMODE_EQ`)** is toggled from Home via **Black key 11 (`F♯5`)** on FM-1 (LED mirrors FX states; `HOLD` in `LFO`/`SEQ SCL`) or **`KNOB BANK`** on SMK-37 (re-tap exits to `MIX LEVELS`, long-press `550 ms` resets the active bus EQ flat, bus-hopping via `CH1–CH4` stays in EQ mode). Encoded in `METERS` as `km = 3` with `vcode = 0`.
- **EDIT** opens multi-page setup: on Master (3 pages), `1/3 KEY` (Song
  Root/Scale + Limiter/Mono), `2/3 DUCK` (Sidechain / Ducker
  `SRC`/`DEP`/`THR`/`REL`), and `3/3 SEND` (USB Audio Send
  `DST`/`SRC`/`TAP`/`LVL`); on a channel (2 pages), `1/2 KEY` (`GLB`/`CH` link,
  Root, Scale, Range) and `2/2 IN` (`PRE` gain, `IN` routing, `PHS` polarity,
  `LC` low-cut). Long-press resets the active page.
- **Home screen** (`x = 2, w = 236` high-contrast stage layout): top bar (brand, scope pill, BPM + beat blink, USB/Wi-Fi/BLE/battery icons with USB charging bolt, active-channel count `n/4`), `MST` + 4 channel strips with rate-colored mono `○` / interlocking stereo `oo` ring icons (`48 kHz` cyan, `44.1 kHz` green, `≤ 32 kHz` amber), aligned inline gradient L/R meters (peak-hold tick + clip badge), a 16-slot warm-thermal FX tag row per active bus (pale yellow → gold → orange → coral-red by `p[0]`; muted amber on `BYP`; omitted on unplugged slots), and an expanded `2×2` `scale = 2` parameter card panel (`MIX LEVELS` muted red tint, EQ boost mint / cut cyan, dry FX `K2–K4` dimming, live dry chromatic tuner bar on `TN`). Holding `HOME` (`PATCH` on SMK-37) peeks USB `iProduct` names (`s1_ch_cfg_t.name[16]`) across `CH1–CH4` without resetting scope. All 4 screens display centered `scale = 2` HUD banners (`1.5 s`, auto-falling back to `scale = 1` over 18 chars).
- **GLO screen** (1st press of `GLO`: role, poll mode, rescan, Wi-Fi mode, BLE MIDI,
  DAC out, MIDI clock; 4-bar STA RSSI meter; header shows `SUM-1 v<version>`) and **USB Tech screen**
  (2nd press of `GLO`: USB device names, port/format/delivery stats, and live mini L/R meters per channel).
- **LEDs** are 3-level (off / faint / full): black keys show *connected / selected*,
  white keys show *enabled FX on the active scope*.
- **Master level** is the physical pot (`FM1_ADC_MASTER`) on FM-1, or virtualized on
  encoder `K1` on SMK-37 (`s1_board_io.h`); the endless `SELECT` (`K2`) encoder
  changes the active channel volume without pickup jumps.

## 7. Tempo and USB-MIDI clock

- One global BPM (`40..240`, default 120): PRESETS encoder, ARP tap tempo (250–1500 ms
  intervals), and it drives `GAT`/`TRM`/`ECH` via the Q24 `beat_phase` accumulator.
- **Clock & bidirectional BLE/USB-Device MIDI:** 3-way GLO → **MIDI CLK**
  (`MASTER (TX)` default, `EXT SYNC`, `OFF`). In `MASTER`, 24 PPQN `0xF8` and
  `0xFA`/`0xFC` run out to clock-enabled USB hub ports, TRS Out, BLE-MIDI, and
  USB-Device MIDI. In `EXT SYNC`, `src/midi/s1_midi_in.[ch]` locks `mix->bpm`
  and transport to incoming BLE/USB-Device MIDI clock and forwards downstream.
  Only hub devices with a USB-MIDI streaming OUT endpoint and `clk_en` are
  targeted; audio-only devices are ignored and faulty endpoints are quarantined
  after 3 errors.
- **USB-MIDI Controller (`SEQ`):** Toggles `S1_SCR_MIDI` via `src/midi/s1_midi_ctrl.[ch]`.
  Supports 4 independent hub ports (`P1..P4`), a 3-stage note pipeline (Scale
  `CHR`/`SCL`/`SNP` → 1-finger diatonic/chromatic Chords `OFF..SS4` → 24-PPQN or
  free-run Arpeggiator — 15 patterns `UP`/`DN`/`UD`/`DU`/`UD+`/`DU+`/`CNV`/`DIV`/`C&D`/`THU`/`THD`/`PKU`/`PKD`/`ORD`/`RND`, `1/4..1/32` + triplets,
  `1–4` octaves, `10–95%` gate; ticked between TFT bands on WL82 for ~1–2 ms
  jitter), 4-page `MIDI EDIT` (`ROUT`/`PLAY`/`ARP`/`MAP`), legible ≤ 8-char ARP
  mode names (`s1_midi_arp_mode_name()` with 3-char pill fallback when crowded),
  symmetrical `SEQ` quick performance buttons (`ENV`/`CHORD` tap = Chord ON/OFF,
  hold ≥ 350 ms = `MIDI EDIT 2/4 PLAY`; `ARP` tap = Arp ON/OFF, hold ≥ 350 ms =
  `MIDI EDIT 3/4 ARP`; `LFO`/`NOTE REP` = Tap Tempo / Clock Start-Stop), latched Hold across
  target switches, Layer All bitmask, 3×4 customizable CC banks + 4/4 `MULTI`,
  120 ms debounced Program Change on `ALGORITHM`, per-port audio level on `SELECT`,
  Panic, and backwards-compatible 2048 B ping-pong flash persistence in `FL_AUTO`
  (`0x0E5000..0x0E7000`, 16 LRU profiles). Synchronizes bidirectionally with BBS
  via `S1_PKT_MIDI_SNAPSHOT` (`0x09`), `S1_PKT_MIDI_LABEL` (`0x0A`), and
  `S1_PG_MIDI` (`8`).
- **Receiver note (Sloop on a second FM-1):** it defaults to its internal clock; set
  `GLO → SYSTEM → SYNC = USB` to lock to SUM-1. Sloop averages its displayed tempo
  over ~0.5–1.5 s.

## 8. Networking, wireless audio and debug

- **Wi-Fi** ([`s1_wifi_fm1.h`](../src/platform/wl82/s1_wifi_fm1.h) + portable core in
  `src/platform/wl82/wifi/`): cooperative, main-loop only, zero Wi-Fi IRQs so TIMER5's
  USB scheduler always preempts it. Credential priority: compile-time
  `S1_WIFI_SSID/PASS` → read-only parse of stored config (`0x097000` on FM-1,
  `0x09D000` on SMK-37; magic `'FM1C'`, versions 1..3) → SoftAP `SUM-1` /
  `SUM1DEBUG` at `192.168.4.1`. mDNS name `sum1.local`.
- **BBS Web App & Transports:** gzipped web UI (`src/net/bbs_assets.h`, packed via
  `scripts/pack_bbs.py` using `esbuild` + `pigz -11` Zopfli-grade gzip when available,
  falling back to builtin minifier + stdlib `gzip`, from
  `bbs/` + `docs/USER_GUIDE.md`, including the non-overlapping **BBS / Both / LCD**
  Canvas 2D hardware screen mirror in `bbs/src/lcd.js` and `?view=lcd&clean=1&bg=0`
  URL flags) served over Wi-Fi HTTP/WS (`src/net/s1_mini_tcp.[ch]`)
  and USB CDC-NCM (`src/net/s1_usb_ncm.[ch]` on `192.168.8.1/24`), plus 7-bit SysEx
  (`F0 7D 53 31 ... F7`, `src/core/s1_proto.[ch]`) over USB WebMIDI and clean-room
  BLE-MIDI (`SUM-1 XXXX`). Protocol additions: Master snapshot `out[17]` bits `3..7`
  carry live `ui_screen`, `edit_page`, and `ble_connected`; `S1_PKT_CH_SNAP_LEN = 112 B`
  carries mixed-case USB `iProduct` `name[16]` in bytes `94..109` (legacy `96 B` still
  parsed); `METERS[23]` bit 7 carries `duck_active` alongside 7-bit battery %. BBS
  SysEx on USB-Device MIDI and BLE-MIDI is gated (`g_midi_bbs_active` /
  `g_ble_bbs_active`) until a valid `F0 7D 53 31` packet arrives, so standard
  MIDI apps/DAWs receive clean MIDI Out/In (`s1_midi_in.[ch]`) without SysEx spam.
- **Lossless Wireless Audio Stream (`GET /api/rec`):**
  - Endpoint: `GET /api/rec?mask=<1..31>&mono=<0..31>&tap=post|pre`. Responds with a
    16-byte **`S1R1`** header (`magic "S1R1"`, `uint32 sample_rate`, `uint8 track_mask`,
    `uint8 track_count`, `uint8 tap_flag`, `uint8 mono_mask`, `uint32 frame_bytes`)
    followed by interleaved 44.1 kHz / 16-bit LE PCM frames (4 B/stereo track, 2 B/mono track).
  - Buffering: ALNK0 (`s1_mixer_render`) pushes frames into a **136 KiB** (`139,264 B`)
    lock-free SPSC ring drained in the main loop over `s1_mini_tcp`.
  - Wi-Fi / TCP tuning: automatically elevates TX rate to **`ofdm54`** with **`wnd=10`**
    (`1360 B` MSS, `max_burst=4`, `eff_wnd_segs <= 12`), SWS avoidance, `95 ms` single-segment
    first-RTO while `is_rec`, STA+SoftAP RX-drain TX deferral, SoftAP RX filter,
    TBTT-aligned beacons + ERP IE, and 802.11 PS wakeup / TIM PVB handling.
  - Browser client (`bbs/src/rec.js`): `RecDemuxer`, `buildWavBlobParts`, zero-dependency
    STORE `buildStoreZipParts`, and `LiveAudioMonitor` (Web Audio `AudioBufferSourceNode`
    with ~80 ms jitter buffer over plain HTTP, plus zero-overhead inline tee from active recordings).
- **BLE-MIDI Central & Peripheral & RF Coexistence** ([`s1_ble_fm1.h`](../src/platform/wl82/s1_ble_fm1.h),
  [`s1_ble_ctrl.[ch]`](../src/midi/s1_ble_ctrl.c), `src/platform/wl82/ble/`):
  clean-room MPL-2.0 stack running with **`BLE_CENTRAL=1`** (`BLE_LL_ENC=1`, `BLE_SMP_LEGACY=1`)
  in IRQ 45 (event) + IRQ 29 (RX) at priority 2 (strictly below ALNK0 prio 3 and TIMER5 prio 4),
  sharing the 2.4 GHz radio with Wi-Fi via `rf_share.h` (`rfs_rf_up()`).
  Supports both Peripheral (`SUM-1 XXXX`) and Central (scanning, GATT client, SMP initiator
  Just Works + 6-digit Passkey MITM escalation, `IRK` RPA resolution, duty-cycled `LAST` reconnect,
  and 70-byte `ble_dev_store` persistence in `s1_store_blob_t.reserved1[16..85]`).
  Foreground BLE scanning and new background `LAST` searches pause automatically while Wi-Fi
  `REC` is active; already-connected Central links remain active.
- **SRAM Layout (456 KiB `RAM` + 20-Row Banded TFT):**
  Unused `.noinit` was reclaimed to `0x01C7F800..0x01C7FD50` (`456 B` used), right-sizing CPU0
  stacks (`_ustack` 15.75 KiB, `_sstack` 5.75 KiB) to expand `RAM` from `432 KiB` to `456 KiB`.
  TFT rendering (`s1_text.[ch]`, `s1_ui.c`, `s1_splash.c`) clips and renders in **20-row RGB565
  bands** (`g_fb_band`, `9.6 KiB` vs `112.5 KiB`), keeping pixel-exact full 16-bit color while
  freeing `~148 KiB` of SRAM (`~149 KiB` free after `BLE_CENTRAL=1`).
- **Debug RPC:** JSON over UDP port `5891` ([`s1_rpc.[ch]`](../src/debug/s1_rpc.c)): ping
  (identity/version/RSSI), status, diag (SIE registers, hub ports, descriptors), logs,
  mode/rescan/role, reboot/uboot, timed capture runs, plus `wrate` / `wbench` Wi-Fi
  rate/TCP/UDP benchmarking. Client: `scripts/s1_debug.py` (`wrate`, `wbench`, `rec`).
- **Firmware Updates & `-DS1_NO_WIFI_OTA=1`:**
  Standard WL82 builds compile with `-DS1_NO_WIFI_OTA=1`, dropping Wi-Fi OTA commit code
  to free `.ram_text` and RAM for the 136 KiB wireless audio ring. `ota_boot_cleanup()`
  (the 2-failed-boot safety guard) and USB-C M-UPGRADE flashing (`FM-1` 20-block,
  `SMK-37` 36-block) remain intact, and portable `s1_rpc` split-window staging bounds
  remain unit-tested on host.
- **Safety:** nothing ever writes flash `[0, 0x4000)` (SPL/UBOOT) or protected SMK-37
  calibration sectors (`BTIF` `0x0C0000`, `USRTRIM` `0x0C1000`, `USR` `0x0F4000`);
  a 2-failed-boot guard returns to the USB updater;
  `s1_ble_stop()` + `s1w_radio_gate_off()` cleanly quiet RF before reboot/UBOOT;
  USB M-UPGRADE is reachable in the first 1.5 s and in Device mode.

## 9. Build, versioning and release

Details and commands are in [DEVELOPMENT.md](DEVELOPMENT.md). In short:

- `make test` builds and runs C host tests + `tests/test_bbs.mjs` + `tests/test_flasher.mjs`.
- `make firmware` (FM-1) / `make firmware-smk37` / `make firmware-all` (inside the
  WL82 Docker image) run `scripts/build_fwsc.py`: JieLi `pi32v2` Clang → `sum1.bin` →
  20-block (`FM-1_8915`) or 36-block (`SMK-37 Elite_8915`, `SMK-37 Pro_8915`,
  `MKE-P37_8915`) `.fwsc` packaging with M-UPGRADE + fast sector-diff loader (`ota.bin`).
- **Version string** is injected automatically (`SUM1_VERSION` → `GITHUB_REF_NAME` →
  `GITEA_REF_NAME` → `git describe --tags --abbrev=0`, fallback `0.4.0`) and shown in
  the GLO header, the USB Tech screen and the RPC `ping`.
- **CI/releases:** `.gitea/workflows/ci.yml`, `release.yml`, and `pages.yml` build
  all 4 board packages, publish checksummed assets to Gitea/GitHub, and stage multi-board
  packages to `site/firmware/`.

## 10. Code layout

| Path | Role |
| --- | --- |
| `src/platform/wl82/sum1_wl82.c` | Shared WL82 bring-up, TIMER5/ALNK0 ISRs, DAC/CPU1 DSP, Wi-Fi OTA commit, boot guard, TFT glue |
| `src/platform/wl82/s1_usb_host.h` | Multi-device host: hub enumeration, port polling/hot-plug, SOF-paced round-robin IN scheduler, USB-MIDI TX, DRP role switching |
| `src/platform/wl82/s1_ble_fm1.h`, `ble/*` | Clean-room MPL-2.0 BLE-MIDI stack (`BLE_CENTRAL=1`: Peripheral `SUM-1 XXXX` + Central scanner/GATT client/SMP initiator), IRQ 45/29 prio 2, `rf_share.h` coexistence |
| `src/midi/s1_ble_ctrl.[ch]` | Portable MPL-2.0 BLE Central manager (AD parser, discovery-order scan list with smoothed RSSI, `LAST` RPA reconnect, MITM/KEY recovery, Wi-Fi `REC` scan pause, 70 B flash store) |
| `src/midi/s1_midi_ctrl.[ch]`, `s1_midi_in.[ch]` | 4-port `SEQ` controller engine (`FL_AUTO`) and standard MIDI-In router (Ch 16 mixer/scene remote, Vocoder play, Ch 1–15 hub/TRS bridge, `EXT SYNC` clock) |
| `src/platform/wl82/s1_wifi_fm1.h` | Cooperative Wi-Fi STA/SoftAP, mDNS, UDP debug/OTA, HTTP/WS server |
| `src/platform/wl82/s1_libc.c`, `s1_softfp.c`, `freestanding/`, `sum1_wl82.ld`, `sum1_smk37.ld` | Minimal freestanding libc/soft-float runtime, headers and per-board linker scripts |
| `src/platform/boards/fm1/*` | FM-1 flash map, `S1_CAP_*` config, and board key/pot/LED adapter (`s1_board_cfg.h`, `s1_board_io.h`) |
| `src/platform/boards/smk37/*` | SMK-37 split flash map, LCD driver, WS2812 RGB pad LEDs, UART1 TRS MIDI Out, 37-key velocity/ADC/encoder input, RAM loader, board adapter |
| `src/net/s1_mini_tcp.[ch]`, `s1_usb_ncm.[ch]` | Minimal TCP/HTTP/WS server (including `/api/rec` `S1R1` streaming, `wnd=10`, SWS avoidance, `95 ms` RTO) and USB CDC-NCM (`192.168.8.1`) network bridge |
| `bbs/src/rec.js`, `bbs/src/lcd.js` | Lossless `S1R1` stem demuxer, WAV / zero-dep STORE ZIP writer, ~80 ms Web Audio live monitor, and Canvas 2D hardware LCD mirror |
| `src/core/s1_proto.[ch]` | Portable BBS binary protocol + 7-bit SysEx codec (`F0 7D 53 31 ... F7`, `112 B` CH snapshot w/ device name, `METERS[23]` duck bit) |
| `src/platform/wl82/wifi/*` | Portable MPL-2.0 Wi-Fi core (`wifi_sta`, `wifi_ap`, `wifi_ap_dhcp`, `wifi_ip`, `wifi_crypto`, `fm1_wifi_wlc.h`) |
| `src/mix/s1_stream.[ch]` | Channel table, round-robin order, hub-port→slot mapping, stats windows, bus-load/delivery maths, PCM peak metering |
| `src/mix/s1_vocoder.[ch]` | 12-band half-rate (22.05 kHz) fixed-point polyphonic channel vocoder & scale helpers |
| `src/mix/s1_autotune.[ch]` | Half-rate (22.05 kHz) fixed-point YIN pitch detector & pitch-synchronous granular Auto-Tune |
| `src/mix/s1_choir.[ch]` | Half-rate (22.05 kHz) 4-voice Choir / Harmonizer sharing Auto-Tune ring & YIN tracker |
| `src/mix/s1_mixer.[ch]` | 4-channel drift-locked mixer, Stage-0 Input Strip, 16 white-key FX (13 stackable + 3 ch-only), echo/reverb/stutter, limiter |
| `src/store/s1_store.[ch]` | Ping-pong flash persistence (v3 2048 B slots with v1/v2 → v3 migration, 16 USB device profiles, Quick Mix scenes, plus `FL_AUTO` 16-device USB-MIDI profile store) |
| `src/midi/s1_midi_ctrl.[ch]` | Portable 4-port USB-MIDI Controller engine (CC banks, MULTI, Hold, Layer, PGM debounce, Panic, 37-key/wheels/sustain) |
| `src/ui/s1_ui.[ch]` | Portable UI state machine, Home/MIDI/GLO/USB Tech screens, LED & RGB pad palettes |
| `src/ui/s1_text.[ch]` | Framebuffer text, icons, gradient meters |
| `src/usb/uac_host_desc.h` | UAC1 + USB-MIDI descriptor parser |
| `src/debug/s1_diag.[ch]` | Event log ring, hub/descriptor snapshots, ISR jitter stats, timed capture recorder |
| `src/debug/s1_rpc.[ch]` | UDP JSON RPC dispatcher, CRC32, `wrate`/`wbench` Wi-Fi bench, OTA staging verifier |
| `src/debug/s1_wifi_cfg.h` | Read-only flash Wi-Fi credential parser and mDNS A-record builder |
| `tests/test_spike.c`, `test_bbs.mjs`, `test_flasher.mjs` | Host C unit tests, BBS protocol/recorder tests, and 20/36-block WebMIDI flasher tests |
| `scripts/build_fwsc.py` | Multi-board `pi32v2` build + 20/36-block `.fwsc` packaging (`-DS1_NO_WIFI_OTA=1`) |
| `scripts/fm1_flash.py` | Zero-dependency Linux ALSA RawMIDI USB flasher (FM-1 & SMK-37) |
| `scripts/s1_debug.py` | Wireless UDP debugger, test runner, `wrate`/`wbench`/`rec` audio & Wi-Fi bench CLI |
| `scripts/publish_gitea_release.py`, `publish_github_release.py` | Gitea/GitHub release notes + asset upload |
| `.gitea/workflows/`, `docker/` | CI/release/Pages workflows; builder and WL82 cross-compile images |

## 11. Roadmap and open questions

| Phase | Scope | Status |
| --- | --- | --- |
| 0 | Feasibility: multi-device enumeration, concurrent capture, Wi-Fi debugger/OTA | ✅ passed 2026-12-08 |
| 1 | Per-channel rings + drift-locked resamplers, 4-ch mix to CS4344, levels/pan/mute/solo, GLO + connectivity icons | ✅ live |
| 1.5 | Stackable per-channel/master FX, Anti-Feedback, BPM + USB-MIDI clock, auto role switch, hub hot-plug, auto versioning | ✅ live |
| 2 | Presets saved in flash, optional 3-band EQ, CPU1 offload | ✅ live (flash store + CPU1 parallel DSP) |
| 3 | Browser-Based Sister (Wi-Fi WS, USB CDC-NCM, USB WebMIDI, BLE-MIDI `SUM-1 XXXX`) | ✅ live |
| 4 | 4-Port USB-MIDI Controller (`SEQ` screen, 3×4 CC banks + `MULTI`, Hold/Layer, BBS MIDI Deck, `FL_AUTO` profiles) | ✅ live |
| 5 | Multi-board WL82 architecture & M-VAVE SMK-37 (Pro / Elite / MKE-P37) support + 4-ch UAC1 hub soak | ✅ live |
| 6 | Lossless wireless multitrack WAV/ZIP recorder (`/api/rec`), live browser monitoring (`🎧 Mon`), SoftAP/STA `ofdm54` streaming stack, studio BBS overhaul | ✅ live |

Open items:

- Test 24-bit stereo 48 kHz streams across 4 channels (confirm EP4 FIFO margin at max payload).
- Test a dedicated 3-port USB-C power/data splitter board (no tape) alongside the verified OTG Y-cable topology.
- Remove or shorten the single ~70–200 ms pause on other channels when a new device is plugged into a Full-Speed hub (e.g. a click-free fade on underrun/re-prime).
- Make echo settings per bus instead of one shared bus configuration.

Answered questions: the SIE *does* accept `FADDR` changes between back-to-back transactions within a frame (via SOF-paced `BULK-EMU`); 4 simultaneous UAC1 inputs stream cleanly (`47%` bus load, `0` errors); USB-MIDI host IN polling (`NAKLimit`, ISO-peek, and 150 µs in-frame abort) cannot run concurrently with `EP4` audio RX on WL82; hubs do **not** enumerate without 5 V upstream VBUS (see [§3](#3-usb-power-and-hub-requirements)).

## 12. Appendix: Phase 0 feasibility verdict

Full measurements and logs: [TESTING.md](TESTING.md#7-recorded-results). Tested on
`0.2.0-dbg` behind a UGREEN 4-port USB-C 3.2 hub (5 V injected, battery-pack `D+/D−`
isolated) with two concurrent UAC1 inputs: a USB webcam mic (`16.0 kHz 1×16`, Port 3)
and a second FM-1 running Sloop (`44.1 kHz 2×16`, Port 4).

| Mode | `TXN/S` | Webcam (`16K 1x16`) | FM-1 B (`44.1K 2x16`) | Errors / TO | `ISR_MAX` (live Wi-Fi) | Verdict |
| --- | --- | --- | --- | --- | --- | --- |
| **`BULK-EMU`** (SOF-paced, 120 s) | **2000** (240,000 / 120 s) | **99–100 %** (1000 pkt/s) | **100 %** (1000 pkt/s) | **0 / 0** | **100 µs** (`ovr=0`) | **GO** |
| **`ISO`** (spec, 15 s) | 1000 (15,000 / 15 s) | 49–50 % (500 pkt/s) | 51 % (500 pkt/s) | 0 / 0 | 100 µs (`ovr=0`) | SIE caps at 1 ISO IN/ms |
