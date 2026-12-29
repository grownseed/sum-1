# SUM-1 User Guide

Everything you need to *use* SUM-1. For wiring and flashing see
[SETUP.md](SETUP.md); for one-page hardware maps see [CHEATSHEET_FM1.md](CHEATSHEET_FM1.md)
and [CHEATSHEET_SMK37.md](CHEATSHEET_SMK37.md); for internals see [DESIGN.md](DESIGN.md).

**Contents:** [The big idea: scopes](#the-big-idea-master-or-one-input) ·
[Screens](#screens) · [FM-1 keys and knobs](#keys-and-knobs) ·
[SMK-37 controls](#smk-37-pro--elite--mke-p37-controls) · [Effects](#effects) ·
[Multi-page EDIT](#multi-page-edit-keyscale--input-strip) ·
[Vocoder](#vocoder-lfo) · [USB-MIDI Controller](#usb-midi-controller-seq) ·
[Tempo / BPM and MIDI clock](#tempo-bpm-and-midi-clock) ·
[Plugging devices in and out](#plugging-devices-in-and-out) ·
[Settings (GLO)](#settings-glo-screen) · [BBS & Wireless Recording](#browser-based-sister-bbs--connectivity) ·
[Which devices work](#which-devices-work) ·
[Troubleshooting](#troubleshooting)

---

## The big idea: Master or one input

SUM-1 has **five things you can adjust**: the four inputs (**CH1–CH4**) and the
merged **Master** mix. Every control — volume, pan, effects — acts on the current
**scope**:

| Scope | How you get there | What you adjust |
| --- | --- | --- |
| **Master** (`MST`) — default | Nothing selected, or press **HOME** on the Home screen | The merged output |
| **One input** (`CH1`…`CH4`) | Use the first **four black keys** (see below) | Only that input |

The first four **black keys** on the FM-1 (`F♯3, G♯3, A♯3, C♯4`) — or the **bottom-left Blue pads (9–12)** on the SMK-37 — *are* the four inputs:

| Key light | Meaning |
| --- | --- |
| Off | Nothing plugged into that port |
| Faint glow | A device is connected |
| Full glow | That input is selected or the key is pressed |

Two ways to use them:

- **Hold** a black key while you turn a knob or tap an effect: only that input
  changes. Let go and you're back on Master. *(Quick, "peek" edits.)*
- **Tap** a black key to **lock** that input as the scope; tap it again (or
  press **HOME**) to go back to Master. *(Longer sessions.)*

Selected scope is always shown as a pill in the **top bar** (`MST` or `CH2`…).

## Screens

### Home (default)

```
 SUM-1  MST  120B   [USB] [Wi-Fi] [BT] [battery]  2/4
 [MST]   ▮▮▮▮▮▮▮▮▮▮▯▯▯▯  C 100%   ← aligned inline L/R meters + bal/vol
         LP HP CR DR GT TR MN KL EC RV CP PH ST          ← Master FX (faded = off)
 [1] oo  ▮▮▮▮▮▮▮▮▮▮▯▯▯▯  C 100%   ← interlocking rings = stereo (44.1/48/≤32 kHz)
         LP HP CR DR GT TR MN KL EC RV CP PH ST TN CH FB ← channel FX (faded = off)
 [2] ○   ▮▮▮▮▮▮▮▯▯▯▯▯▯▯  L20 85%  ← single open ring = mono
         LP HP CR DR GT TR MN KL EC RV CP PH ST TN CH FB
 [3] UNPLUGGED                    ← quiet unplugged slot (no faded FX row)
 [4] MIDI: KEYBED      SEQ:CTRL   ← USB-MIDI-only device on port 4
 ┌─ MIX LEVELS ───────────────────────────────────────┐
 │ [K1] [1] 100%   │ [K2] [2] 85%    │                │  ← expanded 2×2 cards
 │ [K3] [3] 100%   │ [K4] [4] 100%   │                │    with unipolar/bipolar bars
 └────────────────────────────────────────────────────┘
```

- **Top bar:** brand, current scope, tempo (`120B` = 120 BPM, with a beat blink
  while the clock runs), connection icons, and the **active channel count**
  (`2/4` = two inputs are live).
- **Icons:** USB (host/device, green when inputs are streaming, amber when waiting),
  Wi-Fi (station or hotspot), Bluetooth, and battery (with a **lightning bolt**
  overlay while charging on USB power).
- **Channel format icons:** active inputs show an **open ring (`○`)** for mono
  or **interlocking rings (`oo`)** for stereo, color-coded by sample rate:
  **cyan** = `48 kHz`, **green** = `44.1 kHz`, **amber** = `≤ 32 kHz` (dimmed
  while another channel is soloed).
- **Aligned inline meters:** `MST` and `CH1`–`CH4` all share the same left and
  right meter edges with right-aligned pan/balance and volume (`C 100%`). Bars
  run green → yellow → red per side (L/R), with decaying **peak-hold** tick
  markers and red **C** / **CLIP** badges when a bus hits full scale.
- **Effect row & quiet unplugged slots:** each active bus lists the 2-letter
  names of its white-key effects underneath the meter. Active effects shift
  smoothly across a warm thermal gradient reflecting their primary `AMT`/`SND`/`MIX`
  level (pale yellow → gold → vivid orange → coral-red), and drop to muted amber
  when bypassed (`BYP`). Off effects stay faded; focused effects are underlined.
  Unplugged slots stay quiet with no faded FX row; USB-MIDI-only devices show
  `MIDI: <name>` and `SEQ:CTRL`.
- **Bottom 2×2 parameter cards:** large-readout cards for **K1–K4** (**K5–K8**
  on SMK-37) with a **`2×` title header** and unipolar or bipolar bar gauges.
  Defaults to **Mix Levels** with matching `[1]`–`[4]` channel pills (dark-red
  fill & red border when muted); switches to **FX** (primary `K1`/`K5` border
  highlighted — accent when wet, amber when 0%; `K2–K4` dim while `K1 = 0%`),
  **EQ** (boost = mint, cut = cyan) and channel **IN** **PRE** (shown in `dB`),
  **EDIT**, or Vocoder (**LFO**). On SMK-37, the Master strip also shows the
  active **Fader Bank** (`F:LVL`, `F:PAN`, `F:ECH`, `F:RVB`), and turning a fader
  flashes a live soft-takeover hint when needed.
- **Hold `HOME` (`PATCH` on SMK-37)** to peek connected USB device names across
  `CH1–CH4` (Master shows a cyan `NAMES` pill) without resetting your scope.
- A short **`2×` banner** (about 1.5 s, auto-scales down for long messages)
  confirms actions across all screens (e.g. `CH2 MUTED` or `BPM: 128`).

### USB Tech screen

Press **GLO** twice (first press opens Settings, second press opens USB Tech) to
view the technical monitor (hub state, USB device name, port, format, packets per
second, error counts, delivery percentage, and **live mini L/R audio meters**
per channel). Audio-empty slots with a USB-MIDI device show `MIDI: <name>`. Press
**GLO** again (or **HOME**) to go back to Home.

### GLO (settings)

See [Settings (GLO screen)](#settings-glo-screen).

## Keys and knobs

| Control | In Master scope | In an input scope (`CH1`–`CH4`) |
| --- | --- | --- |
| **Black keys 1–4** (`F♯3`–`C♯4`) | Select an input (hold = peek, tap = lock) | — |
| **Black keys 5–8** (`D♯4, F♯4, G♯4, A♯4`) | Direct mute toggle for **CH1–CH4** without changing scope | Same |
| **Black keys 9–10** (`C♯5, D♯5`) | **Quick Mix Scenes 1–2**: hold (~½ s) to save, tap to recall, **REC + tap** to clear | Same |
| **Black key 11** (`F♯5`) | **Direct 3-Band EQ** toggle for Master (tap focus/exit, hold ~½ s resets flat; LED mirrors FX status) | **Direct 3-Band EQ** toggle for that input (same) |
| **White keys 1–16** (`F3`…`G5`) | Pick one of the 13 effects on **Master** (`F3`–`D5`; `E5` Auto-Tune / `F5` Choir / `G5` Anti-Feedback jump to first input) and switch K1–K4 to FX mode | Pick any of the 16 effects (`F3`–`G5`) on **that input only** |
| **K1–K4** | Default (`ENV`): adjust **CH1–CH4 levels simultaneously** (faster turns accelerate); in `FX`: edit the focused effect; in `EQ`: `LO`/`MD`/`FQ`/`HI`; in `EDIT`: Song Key, Limiter & Mono / Ducker | Same (`ENV` = CH1–CH4 levels, `FX` = that input's effect, `EQ` = 3-band EQ, `EDIT` = Key/Scale or Input Strip) |
| **ENV** | Tap to toggle/latch K1–K4 between 4-channel levels and FX; **hold** while turning K1–K4 to peek levels and snap back on release *(in `SEQ`: tap = **Chord ON/OFF**, hold = `MIDI EDIT 2/4 PLAY`)* | Same |
| **FX** | Return K1–K4 directly to the last focused effect | Same |
| **LFO** | Toggle Vocoder mode on the first active input *(in `SEQ`: tap = **Tap Tempo**, hold = **Start / Stop** clock)* | Toggle **Vocoder** mode on this input |
| **SELECT** knob | Master trim (or Vocoder mix in Vocoder mode) | **Input volume** (or **Vocoder mix** in Vocoder mode) |
| **ALGORITHM** knob | Master balance (left ↔ right) | **Input pan** |
| **MASTER** knob | Overall output volume (always the main output) | Same |
| **PLAY** | Mute / unmute Master | Mute / unmute the input |
| **SEL** | Clear all solos | Tap: solo the input; hold (~½ s): clear all solos |
| **REC** | Hold (~½ s): reset Master effects, trim, balance, limiter and mono | Hold (~½ s): reset that input completely |
| **EDIT** | Cycle Master Edit (`1/2 KEY` → `2/2 DUCK` → exit; long-press resets active page) *(in `SEQ`: steps `MIDI EDIT 1/4–4/4`)* | Cycle Channel Edit (`1/2 KEY` → `2/2 IN` → exit; long-press resets active page) |
| **PRESETS** knob | Tempo (BPM) | Tempo (BPM) |
| **SEQ** | Toggle the **USB-MIDI Controller** screen (`MIDI` mode) | Same |
| **ARP** | Tap: **Tap Tempo**; hold (~0.35 s): **Start / Stop** tempo clock *(in `SEQ`: tap = **Arp ON/OFF**, hold = `MIDI EDIT 3/4 ARP`; `LFO` handles Tap Tempo / Clock)* | Same |
| **SAVE** | Save BPM, Master, Quick Mix Scenes, and connected USB profiles to flash immediately | Same |
| **OCT− / OCT+** | **OCT−:** FX Bypass (tap latch / hold ≥ 350 ms A-B peek); **OCT+:** Smooth Master Fade-Out/In | Same (or **Vocoder octave** `−1..+1` in `LFO` mode) |
| **GLO** | Cycle Settings → USB Tech → Home (press twice for USB Tech) | Same |
| **HOME** | Leaves USB Tech / GLO; on Home, **tap** to return to Master scope and Mix Levels, or **hold** (`≥ 350 ms`) to peek USB device names across `CH1–CH4` without resetting scope | Same |

> [!TIP]
> The **SELECT** knob is an *endless* encoder, so volume changes never "jump"
> when you switch input. The **MASTER** knob is a normal potentiometer and always
> controls the final 3.5 mm output level.

### Direct Mutes and Quick Mix Scenes

Outside Vocoder (`LFO`) mode, the middle and upper black keys provide instant live controls without leaving your current scope:

- **Direct CH1–CH4 Mutes (`D♯4, F♯4, G♯4, A♯4`):** Tap any key to mute or unmute `CH1`–`CH4` directly. The key stays **off** when unplugged, glows **faintly** when active and unmuted, and glows **bright** when muted.
- **Quick Mix Scenes 1 & 2 (`C♯5, D♯5`):**
  - **Save:** Hold a scene key (~½ s) until the banner says `SCENE N SAVED`.
  - **Recall:** Tap a lit scene key to jump back to that snapshot cleanly with no audio gap.
  - **Clear:** Hold **REC** and tap the scene key (`SCENE N CLEARED`).
  - **Key lights:** **Off** = empty, **faint** = saved (or modified since recall), **bright** = currently matching that scene.
  - **What a scene captures:** Channel `level`, `pan`, `mute`, `solo`, 3-band `EQ`, the 15 creative channel FX (`LP`–`CH`), Master `trim`, `balance`, `mute`, `limiter`, `mono`, Master `EQ`, Master FX (`LP`–`ST`), and Song Key/Scale. It intentionally leaves **Anti-Feedback (`G5`)**, **Input Strip (`PRE`/`IN`/`PHS`/`LC`)**, **Sidechain / Ducker**, **Tempo (`BPM`)**, and the physical **MASTER** pot untouched so mic safety and clock sync stay intact. Scenes recall smoothly with click-free gain slew and persist to flash when you press **SAVE**.

## SMK-37 (Pro / Elite / MKE-P37) Controls

The SMK-37 maps every FM-1 action onto its dedicated buttons, encoders, faders, 16 RGB pads, 37 velocity keys, wheels, and jacks:

- **Encoders (`K1–K8`):** **K1** = virtual **MASTER** volume (main 3.5 mm output), **K2** = `SELECT`, **K3** = `ALGORITHM`, **K4** = `PRESETS` (BPM), **K5–K8** = context `K1–K4` knobs (`MIX LEVELS` / `FX` / `EQ` / `EDIT` / `VOC` / `MIDI CC`). Press **`KNOB BANK`** to toggle **K5–K8** between Mix Levels and **3-Band EQ** (hold ~½ s resets active bus EQ flat; cycles CC banks in `SEQ`), while **`CHORD` (`ENV`)** + **`FX`** toggle `MIX LEVELS ↔ FX EDIT`.
- **Buttons:** **`GLOBE`** = `GLO`, **`PATCH`** = `HOME` (tap resets to Master; **hold `≥ 350 ms`** peeks USB device names across `CH1–CH4`; **hold `PATCH` + pad 9 or 10** for Quick Mix Scenes 1–2 with magenta/violet LED overlay), **`BT`** = `SAVE`, **`PARA`** = `EDIT` (`1/4–4/4` in `SEQ`), **`CHORD`** = `ENV` (tap Chord ON/OFF / hold `2/4 PLAY` in `SEQ`), **`SCALE`** = `SEL`, **`NOTE REP`** = `LFO` (Tap Tempo / hold Clock in `SEQ`), plus **`FX`**, **`SEQ`** (tap toggles `MIXER` ↔ `SEQ`; **hold `SEQ` + top pads 1–8** on `MIXER` for quick MIDI target/Hold/Layer/Clock/Panic overlay), **`ARP`** (Tap Tempo / hold Clock on `MIXER`; tap Arp ON/OFF / hold `3/4 ARP` in `SEQ`), **`PLAY`**, **`REC`**, **`OCT−`/`OCT+`**, and **`<` / `>`** (FX page / `GLO` / `EDIT` / target port step).
- **Faders 1–4 & `FADER BANK`:** Cycle **`FADER BANK`** across `LVL` (CH1–CH4 level), `PAN`, `ECHO` send, and `REVERB` send. Faders stay inactive at boot and use smooth soft-takeover pickup so settings never jump on power-up or bank changes.
- **16 RGB Pads on `MIXER`:**
  - **Top row (pads 1–8):** 16 stackable FX — **`<`** lights **Green** for FX 1–8 (`LP`–`KL`), **`>`** lights **Teal** for FX 9–16 (`EC`–`FB`). Re-tap the focused pad to unselect back to Mix Levels; hold ~½ s to reset the FX to 0%. **Hold `SEQ` + top pads 1–8** for the quick MIDI overlay (`P1–P4`, `HOLD`, `LAYER`, `CLK`, `PANIC`) without leaving `MIXER`.
  - **Bottom-left (pads 9–12):** **Blue** `CH1–CH4` select (tap = lock/unlock, hold = momentary peek). Hold **`PATCH`** + pad **9** or **10** for Quick Mix Scenes 1–2.
  - **Bottom-right (pads 13–16):** **Orange** `CH1–CH4` direct mute toggle.
- **16 RGB Pads on `SEQ`:** Top row = **1–4** target `P1–P4` (hold multiple pads to toggle port layering), **5** MIDI Hold, **6** Layer All, **7** MIDI Clock Play/Stop, **8** MIDI Panic. Bottom row = **9–12** CC Banks 1–4, **13–16** `CH1–CH4` audio mute.
- **37 Velocity Keys, Wheels, Pedal & TRS Out:**
  - **37 velocity keys:** Play live velocity-sensitive USB-MIDI & TRS MIDI notes directly on **both `MIXER` and `SEQ`** (using the active port's `CHR`/`SCL`/`SNP`, 1-finger Chord, and Arpeggiator settings), and play 22 white keys (`C3–C6`) in Vocoder (`LFO`) mode.
  - **Pitch & Mod wheels:** When an effect is focused on `MIXER`, **Mod Wheel** scrubs that effect's main parameter (`0–100%`) and **Pitch Wheel** applies a momentary Master LPF (down) / HPF (up) sweep (snaps dry at center). Otherwise both wheels send MIDI Pitch Bend and CC#1 (`MOD`).
  - **1/4" Sustain Pedal & 3.5 mm TRS MIDI Out:** Pedal sends global MIDI CC#64 (or latches **Vocoder Hold** while in `LFO` mode). TRS MIDI Out mirrors MIDI notes, CCs, wheels, sustain, and 24 PPQN clock.

## Effects

All **16 white keys** hold an effect. The first 13 (`F3`–`D5`) are **contiguous and stackable** per input *and* on Master; the last three (`E5` `TN` Auto-Tune, `F5` `CH` Choir, and `G5` `FB` Anti-Feedback) are **per-input only** (`CH1–CH4`).

How effects work:

1. Every effect **starts off (0 %)**.
2. **Tap its white key (or top-row FX pad on SMK-37)** to focus it, then **turn K1** (**K5** on SMK-37, or move the **Mod Wheel**) — that first control is the *amount* (or *mix* / *send*); above 0 % the effect is on. **Re-tap** the currently focused key/pad to unselect it back to Mix Levels without resetting.
3. K2–K4 (K6–K8 on SMK-37) shape the sound.
4. The effect **stays on** until you turn K1 back to 0 or **long-press its white key / pad (~½ s)** to reset it.
5. White-key lights always reflect **the current scope** (Master, or the
   held/locked input): **off** = unused, **dim blink (`1 ↔ 0`)** = selected for
   K1–K4 in FX mode (currently 0 %), **full glow** = effect active (> 0 %),
   **bright pulse (`2 ↔ 1`)** = effect active *and* currently focused in FX mode.

| Key | Tag | Effect | K1 | K2 | K3 | K4 | What it does |
| --- | --- | --- | --- | --- | --- | --- | --- |
| F3 | **LP** | **LPF** | AMT | RES | DRV | MIX | Low-pass filter (muffle / sweep) |
| G3 | **HP** | **HPF** | AMT | SLP | AIR | MIX | High-pass filter (thin out) |
| A3 | **CR** | **CRUSH** | AMT | BIT | DEC | TON | Bit-crush and sample-rate reduction |
| B3 | **DR** | **DRIVE** | AMT | TON | ASY | MIX | Warm overdrive |
| C4 | **GT** | **GATE** | AMT | DIV | DTY | SMH | Rhythmic gate locked to the tempo |
| D4 | **TR** | **TREM** | AMT | DIV | PAN | SHP | Tempo-synced tremolo / auto-pan |
| E4 | **MN** | **MONO** | AMT | BAS | BAL | SID | Mono / stereo width |
| F4 | **KL** | **KILL** | AMT | MOD | FRQ | MIX | DJ-style band kill / cut |
| G4 | **EC** | **ECHO** | SND | DIV | FBK | TON | Tempo-synced dub echo send |
| A4 | **RV** | **REVERB** | SND | DEC | DMP | PRE | Stereo reverb send (decay, damping, pre-delay) |
| B4 | **CP** | **COMP** | AMT | THR | PMP | MUP | Compressor + BPM sidechain pump + makeup gain |
| C5 | **PH** | **PHASER** | AMT | RAT | FBK | CLR | 4-stage stereo all-pass phaser |
| D5 | **ST** | **STUT** | AMT | DIV | PIT | DEC | BPM-synced beat stutter / freeze (0.5×–2.0× pitch) |
| E5 | **TN** | **TUNE** | MIX | SPD | HUM | FLX | Per-input Auto-Tune (uses `EDIT` Key/Scale/Range) |
| F5 | **CH** | **CHOIR** | MIX | VOI | SPR | MOD | Per-input 4-voice Choir (uses `EDIT` Key/Scale) |
| G5 | **FB** | **ANTI-FB** | AMT | GAT | SHF | HPF | Per-input Anti-Feedback (gate + pitch shift + rumble cut) |

`GT`, `TR`, `EC`, `CP` (`PMP`), and `ST` follow the SUM-1 tempo (see below).

### Reverb (`A4` / `RV`), Compressor (`B4` / `CP`), Phaser (`C5` / `PH`), and Stutter (`D5` / `ST`)

- **Reverb (`RV`):** Shared stereo reverb send bus (like `EC`). Turn **K1 (`SND`)** up on any channel or Master; **K2 (`DEC`)** sets tail length, **K3 (`DMP`)** darkens high-frequency reflections, and **K4 (`PRE`)** sets pre-delay (`0–45 ms`).
- **Compressor / Pump (`CP`):** 4:1 compressor + tempo-locked sidechain pump. **K2 (`THR`)** lowers the threshold, **K3 (`PMP`)** ducks audio rhythmically on every beat, and **K4 (`MUP`)** adds makeup gain.
- **Phaser (`PH`):** 4-stage quadrature stereo phaser. **K2 (`RAT`)** sets LFO speed (`0.1–6.0 Hz`), **K3 (`FBK`)** adds resonance, and **K4 (`CLR`)** shifts the notch sweep center.
- **Beat Stutter (`ST`):** Captures a tempo-locked slice (`1/4`–`1/32` on **K2 `DIV`**) and loops it with click-free crossfading. **K3 (`PIT`)** bends playback speed (`0.5×`–`2.0×`) and **K4 (`DEC`)** fades repeats (`0%` = infinite freeze). Master `ST` takes priority if both Master and a channel enable it.

### Auto-Tune (`E5` / `TN`)

- **Per-input pitch correction & built-in chromatic tuner:** Tap `E5` while an input (`CH1–CH4`) is selected (tapping `E5` from Master jumps to the first active input). Leave **K1 (`MIX`) at `0%`** to use **Dry Chromatic Tuner** mode — live pitch detection (`TUNER A4 +0c`) displays on the bottom strip and in BBS without altering the dry audio, and even works when that channel is **muted** for silent tuning! Raise **K1 (`MIX`)** above `0%` to enable Auto-Tune pitch correction (runs after Anti-Feedback and before the channel's other effects).
- **Knobs:**
  - **K1 (`MIX`):** Dry/wet mix (`0%` = off, `100%` = full tuned vocal).
  - **K2 (`SPD`):** Retune speed (`0ms` = hard snap, higher `ms` = smoother glide).
  - **K3 (`HUM`):** Humanize (`0–100%` relaxes correction on long sustained notes).
  - **K4 (`FLX`):** Flex-Tune (`0–100%` preserves expressive vibrato and pitch slides).
- **Key, scale & vocal range:** Uses the effective Key, Scale, and Range (`-1` = `BAS` 70–420 Hz, `0` = `ALT` 90–700 Hz, `+1` = `SOP` 160–1100 Hz) set in **EDIT**. The bottom strip shows the active key/scale and live target note/cents while singing. When **Vocoder (`LFO`)** is actively running on the same channel, Auto-Tune yields until you exit Vocoder.

### Choir (`F5` / `CH`)

- **Per-input 4-voice vocal ensemble & harmonizer:** Tap `F5` while an input (`CH1–CH4`) is selected (tapping `F5` from Master jumps to the first active input). Raise **K1 (`MIX`)** above `0%` to blend up to four stereo-panned harmony voices. When stacked with **TN** (`E5`), Choir harmonies track the pitch-corrected note in a single granular pass without double latency.
- **Knobs:**
  - **K1 (`MIX`):** Dry/wet mix (`0%` = off, `100%` = full choir).
  - **K2 (`VOI`):** Chord/interval voicing (`UNI` unison, `OCT` ±octave, `3RD` diatonic ±3rd, `5TH` power/5th, `TRI` diatonic triad, `7TH` diatonic 7th, `OPN` open cathedral, `SUB` low bass choir).
  - **K3 (`SPR`):** Voice count & stereo spread (`0–100%`, scaling smoothly from 2 narrow voices up to 4 wide stereo voices).
  - **K4 (`MOD`):** Ensemble detune & timing drift (`0%` = tight locked harmony, `30–50%` = natural human choir, `100%` = wide lush chorus).
- **Key & scale:** Scale-aware voicings (`3RD`, `TRI`, `7TH`, `OPN`) follow the effective **EDIT** `RT` (Root) and `SC` (Scale), shown in the bottom strip (`C MAJ TRI (EDT)`). Like Auto-Tune, Choir yields while **Vocoder (`LFO`)** is actively running on the same channel.

### Anti-Feedback for microphones (`G5` / `FB`)

If a microphone (for example a webcam mic) picks up the speakers you get that howling feedback loop. SUM-1 has a dedicated pre-Vocoder/pre-FX stage **per input** on the rightmost white key (`G5`):

1. Select the noisy input (**hold or tap its black key**, or tap `G5` directly from Master to jump to the first active input).
2. Turn **K1 (`AMT`)** up above `0%` to switch it on.
3. Shape K2–K4:
   - **K2 (`GAT`):** Noise-gate threshold — silences the mic between sounds.
   - **K3 (`SHF`):** Shifts the mic's pitch by `0–12 Hz` so feedback can't build up.
   - **K4 (`HPF`):** Cuts low rumble (`60–300 Hz`).

Long-press `G5` (~½ s) resets Anti-Feedback for that input.

> [!TIP]
> Best results: move the mic away from the speakers or lower the volume first;
> then use `GAT` and a few Hz of `SHF` to stabilise the rest.

## Direct 3-Band EQ (`F♯5` / `KNOB BANK`)

Tap **Black key 11 (`F♯5`)** on FM-1 — or press **`KNOB BANK`** on SMK-37 — from the Home screen to focus the active bus's 3-band EQ directly on **K1–K4** (**K5–K8** on SMK-37), keeping all five level meters live. The active bus `EQ` badge highlights **amber**, and tapping/peeking `CH1–CH4` stays in EQ mode so you can sweep EQ across Master and channels seamlessly. Re-tap to return to `MIX LEVELS`, or **hold (~½ s)** to reset the active bus EQ flat. (On FM-1, the `F♯5` LED mirrors FX states: off = flat, solid = active, dim blink = focused & flat, bright pulse = focused & active; in `LFO` / `SEQ SCL` mode `F♯5` acts as `HOLD`.)

- **K1 (`LO`):** Low shelf (`±12 dB`).
- **K2 (`MD`):** Mid peaking band (`±12 dB`).
- **K3 (`FRQ`):** Mid sweep frequency (`250 Hz`–`4.0 kHz`).
- **K4 (`HI`):** High shelf (`±12 dB`).

## Multi-page EDIT (Key/Scale & Input Strip)

Press **EDIT** to open setup parameters for the current scope (press again to advance pages or exit; **long-press EDIT** ~½ s resets the active page):

### In Master scope (`MST EDIT`)

**Page 1/3 — Song Key & Master (`KEY`):**
- **K1 (`RT`):** Global Song Root (`C`–`B`) — inherited by all channels set to `GLB`.
- **K2 (`SC`):** Global Song Scale (`CHR`, `MAJ`, `MIN`, `DOR`, `MIX`, `PMJ`, `PMN`, `BLU`).
- **K3 (`LIM`):** Master Soft-Limiter drive/glue (`0–100%`).
- **K4 (`OUT`):** Master stereo/mono fold (`ST` / `MNO`).

**Page 2/3 — Sidechain / Ducker (`DUCK`):**
- **K1 (`SRC`):** Sidechain trigger source (`OFF`, `CH1`–`CH4` full-band post-fader, `1 LP`–`4 LP` ~150 Hz 2-pole low-pass kick detector for drum mixes, `1 PR`–`4 PR` pre-fader ghost key that still triggers when muted or level = `0`). Smoothly ducks all other active channels proportionally above threshold with fast attack.
- **K2 (`DEP`):** Duck depth (`0` to `-24 dB`).
- **K3 (`THR`):** Envelope trigger threshold (`0–100%`).
- **K4 (`REL`):** Exponential recovery release time (`50 ms`–`1.5 s`).

**Page 3/3 — USB Audio Send (`SEND`):**
Route audio digitally over the USB hub back down to any UAC1 Audio OUT device (such as **HUM-1**, another FM-1/SMK-37 receiver, or a USB DAC/audio interface):
- **K1 (`DST`):** Destination hub port (`OFF`, `P1`–`P4`). Compact mono formats (`≤ 64 B/ms`, e.g. `22.05 / 16 / 32 kHz`) are preferred automatically when offered; stereo `44.1 / 48 kHz` is supported via `EP4 TX`.
- **K2 (`SRC`):** Source bus (`CH1`–`CH4` or `MST`). When the destination port also feeds a mixer input channel, selecting that same channel engages the **self-loop guard** (TX muted), and selecting `MST` engages automatic **mix-minus** (omits that port's return audio).
- **K3 (`TAP`):** Tap point (`PRE` or `POST`). `PRE` sends a channel even when muted on Master (ideal for routing a dry mic into **HUM-1** while only hearing the synth return!).
- **K4 (`LVL`):** Send level (`0–100%`).
- Hold **EDIT** (~½ s) on page 3/3 to reset USB Send to `OFF`. Live TX rate, packets/s, errors, and underruns appear on **`USB TECH`** (and in BBS Diagnostics + Master panel).

### In a channel scope (`CH1`–`CH4`)

**Page 1/2 — Musical Key & Range (`KEY`):**
- **K1 (`LNK`):** Key source — `GLB` (follows Master Song Root/Scale) or `CH` (independent override for this channel). Turning `RT` or `SC` automatically switches `LNK` to `CH`.
- **K2 (`RT`):** Channel Root (`C`–`B`).
- **K3 (`SC`):** Channel Scale (`CHR`..`BLU`).
- **K4 (`RNG`):** Vocal pitch-detection range (`BAS`, `ALT`, `SOP`, shared with Vocoder octave).

**Page 2/2 — Input Strip (`IN`, runs pre-FX):**
- **K1 (`PRE`):** Pre-FX input gain (`-12` to `+18 dB`) — boosts quiet mics before `TN`/`LFO`/`DR`.
- **K2 (`IN`):** Input channel routing (`ST` stereo, `L` left-to-both, `R` right-to-both, `L+R` mono sum).
- **K3 (`PHS`):** Polarity invert (`NRM` / `INV`).
- **K4 (`LC`):** Input low-cut rumble filter (`OFF`, `80H`, `120H`, `180H`).

## Vocoder (`LFO`)

Press **LFO** to switch the currently selected input (or first active input) into a 12-band polyphonic channel vocoder. Your channel's normal effects stay active after the vocoder, and its musical key/scale comes from **EDIT** (`GLB` or `CH`). Press **LFO** again (or switch back via **HOME** / **FX** / **EDIT**) to exit cleanly.

- **White keys (16 on FM-1, 22 across 37 keys on SMK-37):** play scale-quantized melodies (up to 4-voice polyphony with `CHORD = OFF`, or single-finger chords). Root-note keys glow faintly on FM-1; releasing all keys silences the vocoded channel cleanly at `100%` mix.
- **Channel select:** FM-1 black keys 1–4, or SMK-37 Blue pads 9–12.
- **Hold:** FM-1 rightmost black key (`HOLD`), or the 1/4" **sustain pedal** on SMK-37.
- **Buttons & knobs in Vocoder mode:**
  - **OCT− / OCT+:** Octave shift (`-1`, `0`, `+1`).
  - **SELECT:** Vocoder dry/wet mix (`0–100%`, defaults to `100%`) — hold **ENV** briefly any time to tweak channel levels without stopping the vocoder.
  - **ALGORITHM:** Input pan (unchanged from normal channel mode).
  - **K1 (`CAR`):** Carrier waveform (`SAW`, `SUB`, `SUP` detuned dual-saw, `PLS` 25% pulse, `SQR` square+sub, `SYN` sync buzz, `WHS` whisper noise).
  - **K2 (`FMT`):** Formant shift (`-3` to `+3` filter bands — shifts vocal character up/down without changing pitch).
  - **K3 (`REL`):** Envelope release / smear (`0–100%` — from crisp articulate speech to lush pad tails).
  - **K4 (`CH`):** Chord mode (`OFF`, `OCT`, `5TH`, `TRI`, `7TH`, `SS2`, `SS4`).

## USB-MIDI Controller (`SEQ`)

Press **SEQ** from any screen to switch into **USB-MIDI Control** mode (`LED`: off when no USB-MIDI gear is attached, faint when ready, bright when open). You can play and tweak up to four USB-MIDI devices on hub ports `P1`–`P4` without interrupting USB audio capture or mixing:

- **Switch target port:** Tap **SEL** to cycle across connected MIDI ports (`P1`–`P4`), or hold **SEL** (~0.4 s) to arm **LAYER ALL** and drive every connected MIDI device together.
- **Keyboard, Scale Snap, 1-Finger Chords & Arpeggiator:** Play the 27-key (FM-1) or 37-key velocity (SMK-37) bed in **Chromatic (`CHR`)**, **Scale-locked (`SCL`)** (white keys follow Song Key/Scale, black keys ignored), or **Scale Snap (`SNP`)** (all keys active, out-of-scale keys snap to the nearest in-key note). Layer **1-finger Chords** (`OFF`, `OCT`, `5TH`, `TRI`, `7TH`, `SS2`, `SS4` — diatonic in `SCL`/`SNP`) and a 24-PPQN/free-run **Arpeggiator** (15 classic patterns: `UP`, `DN`, `UD`, `DU`, `UD+`, `DU+`, `CNV`, `DIV`, `C&D`, `THU`, `THD`, `PKU`, `PKD`, `ORD`, `RND`; `1/4`–`1/32` + triplets; `1–4` octaves; `10–95%` gate) per port. Tap **PLAY** to latch **HOLD** notes (or arpeggios) hands-free across target hops; tap again to release.
- **Quick performance buttons in `SEQ`:** Tap **ENV** (**CHORD** on SMK-37) to toggle 1-finger Chords on/off, or hold (~0.35 s) to jump straight to `MIDI EDIT 2/4 PLAY`. Tap **ARP** to toggle the Arpeggiator on/off, or hold **ARP** (~0.35 s) to jump straight to `MIDI EDIT 3/4 ARP`. Tap **LFO** (**NOTE REP** on SMK-37) for **Tap Tempo**, or hold (~0.35 s) for **Clock Start/Stop**. *(On `MIXER`, **ARP** stays global Tap Tempo / Clock Start-Stop, while SMK-37's 37 keys continue to play with each port's Scale/Chord/Arp settings; use **SELECT**/**K2** or SMK-37 faders for audio volume in `SEQ`.)*
- **3 × 4 CC banks + `MULTI` bank:** Tap **FX** to cycle `1/4 SYNTH` (`CUT`, `RES`, `ATK`, `REL`), `2/4 MOD/FX` (`MOD`, `EXP`, `REV`, `CHO`), `3/4 MIX/USR` (`VOL`, `PAN`, `SUS`, `BRT`), and `4/4 MULTI`, which lets **K1–K4** control one chosen CC on `P1`–`P4` simultaneously. Non-zero CC card borders highlight automatically, while disconnected ports dim in `MULTI`.
- **Encoders in MIDI mode:** **SELECT** adjusts the active port's audio channel volume (or Master Trim if that port is MIDI-only), **ALGORITHM** dials Program Change (`0–127`, sent after a 120 ms settle debounce), **PRESETS** adjusts BPM, and **OCT− / OCT+** shifts keyboard octave (`−3..+3`).
- **Panic:** Hold **REC** (~0.5 s) to send **MIDI Panic** (All Notes Off + All Sound Off + clear Hold/Arp) across all four ports.
- **Edit routing, chords, arp & CC maps (`EDIT` / `PARA`):** Press **EDIT** to step `1/4 ROUT` (Channel `1..16`, Velocity `1..127`, `CHR`/`SCL`/`SNP`, per-port Clock Enable) → `2/4 PLAY` (`KEY`, `CHORD`, Song `ROOT`, Song `SCALE`) → `3/4 ARP` (`MODE`, `DIV`, `OCT`, `GATE`) → `4/4 MAP` (assign MIDI CC# `0..127` per knob, or `MULTI` CC slot). On SMK-37, `<`/`>` step edit pages while open.
- **BBS MIDI Deck & templates:** Click **MIDI** in the top bar of BBS for a visual 4-port configurator with Scale/Chord/Arp controls, one-click synth templates, custom 4-character CC labels, cable/channel routing, and a clickable keyboard. Up to 16 USB-MIDI device configs auto-save in dedicated flash memory (`FL_AUTO`).

## Tempo (BPM) and MIDI clock

- The tempo shown in the top bar drives `GT`, `TR`, `EC`, `CP` (`PMP`), and `ST`.
- Turn **PRESETS** (40–240 BPM; faster turns move faster) or tap **ARP** to
  tap a tempo.
- Hold **ARP** (~0.35 s) to start/stop the clock (`ARP` LED blinks on the beat
  when running). **GLO → MIDI CLK** selects one of three modes:
  - **`MASTER (TX)`** *(default)*: SUM-1 generates 24 PPQN clock (`0xF8`) and
    Start/Stop (`0xFA`/`0xFC`) out to connected USB-MIDI devices whose per-port
    clock toggle (`MIDI EDIT 1/4 ROUT`) is enabled, SMK-37 TRS MIDI Out, BLE-MIDI, and
    USB-Device MIDI (unless BBS SysEx is active).
  - **`EXT SYNC`**: SUM-1 locks its BPM and beat phase (`GT`, `TR`, `EC`, `CP`,
    `ST`) to incoming BLE-MIDI or USB-Device MIDI clock (`0xF8`/`0xFA`/`0xFB`/`0xFC`)
    and forwards it downstream to wired USB hub synths and TRS Out.
  - **`OFF`**: disables MIDI clock TX and RX (internal BPM still runs FX).
- Audio-only USB devices (microphones, webcams…) are ignored automatically. For
  another FM-1 running Sloop, set **GLO → SYSTEM → SYNC = USB** (it locks within
  about a second).

## Plugging devices in and out

- **Inputs map to hub ports:** port 1 → CH1, port 2 → CH2, port 3 → CH3, port 4 → CH4.
- **Unplugging** a device mutes just that channel; everything else carries on.
- **Plugging in** a device: its channel appears automatically (the black key
  starts to glow). The other channels may pause for roughly a tenth of a second
  while the hub switches the new port on — this happens once, then audio is
  smooth again.
- **Remembered devices:** if that USB audio device was saved before, SUM-1
  recognizes it by its USB device ID and restores its volume, pan, mute, solo,
  effects, and Anti-Feedback — even on a different hub port. New devices start
  with clean defaults.
- You don't need to press anything to rescan; the **RESCAN** item in GLO is only a
  manual fallback.

## Saving settings and device memory

- **What gets saved:** tempo (**BPM**), Master controls (**trim**, **balance**,
  **mute**, **song key/scale**, **limiter**, **mono**, **Master EQ**,
  **Sidechain / Ducker**, **USB Audio Send**, **Master FX**), **Quick Mix Scenes 1 & 2** (`C♯5`/`D♯5`), **BLE MIDI**
  enable/disable preference, the remembered **`LAST` BLE-MIDI Central controller** (with `LTK`/`IRK` bond keys), **SMK-37 `PAD LED` brightness**, and up to **16 remembered USB devices** (each
  device's **volume**, **pan**, **mute**, **solo**, **input strip**
  `PRE`/`IN`/`PHS`/`LC`, **3-band EQ**, **per-channel key override**, **16 effects**, and
  **vocoder** `CAR`/`FMT`/`REL`/`CH`/`MIX`/`OCT` settings), plus up to
  **16 USB-MIDI controller profiles** (`CH`, `Cable`, velocity, octave, keymap,
  per-port clock toggle, Program Change, Scale/Chord/Arp settings, `MULTI` slot, and custom CC#/labels
  in dedicated flash `FL_AUTO`).
  Other global setup options (**USB ROLE**, **USB POLL**, **WIFI**, **DAC OUT**,
  **MIDI CLK**) intentionally reset to their boot defaults on power-up.
- **How saving works:** settings save only when you press **SAVE** (from any
  screen), so flash writes never interrupt audio playback. When unsaved changes
  exist, **SAVE** glows bright amber; once saved, the **SAVE** LED dims. Moving
  a USB device between hub ports during a session also carries its settings over
  in memory.
- **Unrecognized vs. identical devices:** plugging in a different USB device
  loads clean defaults rather than reusing another device's effects. If two
  identical devices without unique USB serial numbers are plugged in at the
  same time, SUM-1 keeps them separate using their hub port as a tie-breaker.

## Browser-Based Sister (BBS) & Connectivity

SUM-1 includes a full-screen studio web mixer (**BBS**) with live controls, stereo meters, **lossless 44.1 kHz / 16-bit multitrack WAV/ZIP recording (`REC`)**, and **live per-bus browser audio monitoring (`🎧 Mon`)** over HTTP Wi-Fi or USB-C NCM. BLE-MIDI and USB WebMIDI transports carry controls and meters only, and zero-latency hardware monitoring always exits the 3.5 mm jack.

The studio interface uses a locked **2-row color-themed top bar** (Row 1: mint **LINK** + slate **SYS**; Row 2: amber **CLOCK/KEY**, cyan **DECKS** with `MIDI`/`REC`, and purple **VIEW** with `BBS`/`Both`/`LCD`, `Collapse All`, and `Compact Empty` to auto-collapse empty channels). Inside each strip, sub-sections are color-coded for fast scanning — **Input** (cyan), **3-Band EQ** (teal, brightens when active), **Sidechain / Ducker** (amber, pulses alongside a live **`DUCK`** badge on Master when actively ducking), **Vocoder** (purple), and **FX** (warm amber on channels, mint on Master). Mixed-case USB device names appear next to `CH1–CH4` (expanded and collapsed), hardware-matched SVG source icons replace text badges (single ring = mono, interlocking rings = stereo; cyan ≥ 48 kHz, mint 40–47.9 kHz, amber < 40 kHz) with hover tooltips, and strip **Reset (`↺`)** sits as a two-click button in the top-right header.

There are two ways to open BBS depending on your connection:

**1. Direct from SUM-1 (HTTP WebSocket):**
- **Wi-Fi (WebSocket):** connect to the `SUM-1` SoftAP (`SUM1DEBUG`, `http://192.168.4.1`) or join your Wi-Fi network in STA mode (`http://<ip>` or `http://sum1.local`).
- **USB-C Network (CDC-NCM):** when in `DEVICE (PC)` mode (or `AUTO` plugged into a computer), open `http://192.168.8.1` directly over USB-C — works even with Wi-Fi turned off.

**2. Hosted online / offline PWA ([https://sum-1.io/bbs/](https://sum-1.io/bbs/)):**
- **BLE-MIDI (`SUM-1 XXXX`):** open `https://sum-1.io/bbs/` in Chrome/Edge (with Web Bluetooth enabled), click **BLE**, and select `SUM-1 XXXX` (shown in **GLO**). Works alongside live USB Host audio without joining SUM-1's Wi-Fi.
- **USB WebMIDI:** in `DEVICE (PC)` mode, open `https://sum-1.io/bbs/` in Chrome/Edge and click **USB MIDI** to connect over standard 7-bit SysEx (`SUM-1 FM-1` or `SUM-1 SMK-37 ...`).
- **Offline PWA install:** install `https://sum-1.io/bbs/` (Add to Home Screen / Install App) once so BLE-MIDI and USB WebMIDI keep working even with no Wi-Fi or internet connection.

Unavailable transport buttons are greyed out with a hover/tap info bubble explaining why (browsers require HTTPS for BLE-MIDI and WebMIDI SysEx, and block LAN WebSockets from HTTPS pages).

**First-time Wi-Fi setup (joining your router):** connect to BBS via any initial transport above (Hotspot `192.168.4.1`, USB-C Network `192.168.8.1`, BLE-MIDI, or USB WebMIDI), click **Setup** in the BBS top bar, enter your Wi-Fi **SSID** and **password**, and click **Save to SUM-1**. SUM-1 writes the credentials to flash and joins your network automatically in `STA` mode (`http://sum1.local` or the IP shown on **GLO** / **`GLOBE`**).

The top-bar Bluetooth icon shows **dim grey** when BLE is off, **blue** when
advertising (Peripheral), **amber** while scanning / connecting / pairing as
Central, and **cyan** when a BLE-MIDI peer is connected (either role).

### Lossless Wireless Recording (`REC`) & Live Monitoring (`🎧 Mon`)

Open **`DECKS → REC`** over same-origin HTTP (`http://sum1.local`, `http://192.168.4.1`, or USB-C `http://192.168.8.1`) to record uncompressed **44.1 kHz / 16-bit PCM** stems directly to your browser (direct streaming is disabled on HTTPS `https://sum-1.io/bbs/`):

- **Arm tracks & tap point:** Toggle any combination of `MST` and `CH1–CH4`, or click **`Master`** / **`All Active`**. Choose **`Post-Fader`** *(default — captures level, pan, EQ, and FX)* or **`Pre-Fader`** *(captures raw pre-FX USB input)*.
- **Auto `ST` / `MO` detection:** Each track displays an **`ST`** / **`MO`** pill that automatically selects **`MO`** for mono USB sources (`srcChannels === 1`), mono channel `IN` routing (`L` / `R` / `L+R`), or Master `MNO`. Click any **`ST`** / **`MO`** pill to override manually; switching a mono track to **`MO`** saves **`88.2 KB/s`** of Wi-Fi bandwidth.
- **File export:** Recording 1 armed track downloads a standard **`.wav`** file. Recording 2–5 armed tracks downloads an uncompressed, zero-dependency **`.zip`** bundle (`sum1-stems-*.zip`) containing sample-aligned `.wav` stems.
- **Drops badge & Wi-Fi tips:** The live **`Drops: N`** badge tracks any dropped PCM frames during a take. STA mode (`ofdm54` auto-rate) sustains up to 4 stereo tracks (**`705.6 KB/s`**) with `0` drops at good signal strength. An automatic bandwidth tip appears above **`550 KB/s`** on SoftAP (or **`750 KB/s`** on STA) suggesting **`MO`**, STA mode, or USB-C NCM.
- **Live Browser Monitoring (`🎧 Mon`):** Click **`🎧 Mon`** on `MASTER` or `CH1–CH4` to audition that bus in your browser via Web Audio (~80 ms jitter buffer over plain HTTP). When idle, monitoring opens a lightweight 1-track stream (`176.4 KB/s` stereo / `88.2 KB/s` mono). While recording, clicking **`🎧 Mon`** on an armed track tees audio straight from the active recording stream with **zero extra Wi-Fi traffic**; unarmed tracks and HTTPS pages grey out `🎧 Mon` with a tooltip.

### Workspace views & Hardware LCD Mirror (`BBS` / `Both` / `LCD`)

Use the **`View`** buttons in the top bar to switch between **`Desk`** (default vertical 5-bus console with multi-touch faders + selected-bus inspector) and **`Strips`** (full-width horizontal strips), and between three workspace views (**`L`** cycles):

- **`BBS`** (default): full browser mixer (with Active-Chain signal-flow FX view, `+ FX` picker, 1-click channel **Recipes**, clickable aliases/colors, draggable **3-Band EQ Canvas** with live FFT backdrop while monitoring, scope-following **`XY`** performance pad, **Scene Bar**, and 30-step **Undo/Redo**).
  - **Scene Bar:** Three grouped sections — **`Device Scenes`** (`Scene 1` / `Scene 2`, synced with hardware black keys 9–10 / `PATCH`+P9–10), **`Browser Snapshots`** (`1`–`6`, saved locally in this browser; double-click to rename), and **`Compare A/B`** + **`↶ Undo`** / **`↷ Redo`**. Click **`Store`** to arm save mode (slots outline dashed amber with inline **`×`** clear buttons; press **`Esc`** to cancel). `Shift+Click` saves directly, and `Alt+Click` clears; **`Compare A/B`** shows **`Compare: A`** / **`B`** with an inline **`×`** to clear the baseline.
  - **Performance `XY` Pad:** Automatically targets whichever bus (**`MST`** or **`CH1`–`CH4`**) is selected; click **`Pin`** to lock it to a bus while mixing elsewhere. Defaults to a bipolar **DJ Filter (`LPF ↔ HPF × Res`)** with a dry center deadzone, plus **Echo**, **Reverb**, **Stutter**, **Drive × LPF**, **Crush**, **Choir** (channel-only), and **`Custom X / Y…`** FX/parameter pickers (saved locally). **`Momentary`** snaps back to the dry/rest position on release; **`Latch`** holds. Dragging and **`Reset`** record Undo steps.
- **`Both`**: side-by-side interactive live hardware **LCD mirror** next to BBS (click strips/FX/ports, drag or scroll `K1–K4` / MIDI CC cards; stacks on mobile/narrow viewports).
- **`LCD`**: standalone large hardware screen mirror with BBS hidden (zero overlay) — ideal as a big phone/tablet stage display or OBS Browser Source.

#### Hardware Live Feedback, Quick Map & `BBS QR`

- **Hold-to-confirm bars & soft-takeover gauge:** Holding `REC`, white keys/pads (FX reset), `EDIT`, `SEL`, `F#5`/`KNOB BANK`, or Scene keys displays a live progress bar after 120 ms. On SMK-37, moving an uncaught fader renders a visual target/position gauge with `<<` / `>>` pickup arrows.
- **Live DSP visuals:** `EQ` mode draws a live mini 3-band frequency-response curve; `MST EDIT 2/3 DUCK` shows the live trigger envelope with `THR` tick and right-to-left gain reduction bar; `COMP` (`CP`) displays a live GR bar.
- **Scene pills & unsaved dot:** Saved Quick Mix Scenes appear as `S1`/`S2` micro-pills on the Master strip (bright when active/matching), and an amber dot next to `SUM-1` marks unsaved changes.
- **Auto-peek & idle names:** Newly plugged-in USB devices show their name inline for ~2.5 s, and silent channels with wide meter lanes display a faint device-name hint.
- **Hold `GLO` (`GLOBE` on SMK-37, `≥ 400 ms`):** Peeks a context-sensitive **Quick Map** overlay (27-key FM-1 or 16-pad SMK-37 legend for `MIXER` / `VOC` / `SEQ`); release to dismiss. Short tap still cycles `GLO` → `USB TECH` → `MIXER`.

Inside the LCD pane:
- **`AUTO`** (default) follows the hardware screen (`MIXER`, `SEQ` MIDI, `USB TECH`, `GLO`) and `EDIT` pages in real time; tap **`MIXER`**, **`MIDI`**, **`TECH`**, or **`GLO`** to pin a specific screen instead.
- **`Full`** toggles fullscreen, and **`Clean`** hides the top bar and LCD bar (double-click/tap the LCD screen or press **`Esc`** to restore).
- **Direct URL parameters:** append `?view=bbs|both|lcd`, `&clean=1`, `&bg=0` (transparent page background for OBS layering), or `&screen=mixer|midi|tech|glo` (for example `http://sum1.local/?view=lcd` or `http://sum1.local/?view=lcd&clean=1&bg=0`).

## BLE-MIDI, TRS MIDI In & USB-Device MIDI Remote Control

SUM-1 speaks standard MIDI over **BLE-MIDI (`SUM-1 XXXX`)** (while mixing USB Host audio), **USB-Device MIDI** (when plugged into a PC in `DEVICE (PC)` or `AUTO` mode), and **FM-1 3.5 mm TRS MIDI IN** (SMK-37 has TRS MIDI OUT only). If a standard DAW, synth app, or controller connects instead of BBS, SUM-1 keeps BBS telemetry muted automatically so only clean MIDI traffic flows:

- **Direct Controller Pairing (BLE-MIDI Central, `GLO → BLE DEV`):** SUM-1 can scan for and pair directly with external Bluetooth MIDI pad controllers, keyboards, pedals, and other FM-1s — no phone or adapter needed.
  - Open **GLO**, highlight **`BLE DEV`**, and press **SEL** (or turn **SELECT** / **K2**) to open **`BLE DEVICES`**.
  - Pick **`PERIPHERAL (ADV)`** to stay discoverable for BBS/DAWs, pick a nearby BLE-MIDI device to connect & pair (supports open controllers, Just Works, and encrypted **6-digit Passkey** pairing shown as a centered modal over any screen), pick **`LAST: <name>`** to reconnect to your remembered controller, or pick **`FORGET LAST`** (or press **`REC`**) to clear it. Press **`OCT−`** (or **`HOME`**) to go back.
  - Once connected, pressing **`SAVE`** persists your remembered `LAST` controller, bond keys (`LTK`), and identity key (`IRK`) to flash so SUM-1 automatically reconnects across reboots (including devices with rotating private BLE addresses).
  - **Single-link & Wi-Fi `REC` notes:** SUM-1 keeps one active BLE LE connection at a time — while connected out to a controller (Central), inbound BLE-MIDI / BBS-over-BLE waits (Wi-Fi BBS continues working normally). During active wireless recording (`REC`), foreground BLE scanning pauses automatically (`SCAN PAUSED (REC)`) to keep Wi-Fi bandwidth clear; already-connected controllers stay linked.
  - **Tip for vocalists/players:** set the pad controller to **MIDI Ch 12–15** (`Ch 12` = CH1 … `Ch 15` = CH4) so **`CC 42–57`** controls that channel's 16 FX amounts directly (e.g. `50` Echo, `51` Reverb, `55` Auto-Tune, `56` Choir, `57` Anti-FB) and **`CC 85–93`** handles volume/pan/mute/solo/EQ without affecting other channels.

- **MIDI Out (SUM-1 → DAW / iPad / Phone):** Notes, CCs, Pitch/Mod wheels, Sustain, Program Change, and 24 PPQN Clock (`MIDI CLK = MASTER`) mirror out over BLE-MIDI and USB-Device MIDI.
- **Direct Target Control (`CH 11–15`):** `CH 11` = **Master**, `CH 12–15` = **CH1–CH4**. Send FX amounts (**`CC 42–57`**) or Mixer/EQ (**`CC 85–93`**) straight to that bus without affecting the selected `CH 16` target (notes and all other CCs on `CH 11–15` still bridge normally).
- **MIDI In — Channels 1–15 (Bridge & Vocoder fallback):** Forwarded to any USB-MIDI hub port (`P1`–`P4`) configured on that channel (or the active/layered `SEQ` target if none match) and SMK-37 TRS Out. When Vocoder (`LFO`) is active and no hub synth matches the channel, Notes + Sustain (`CC#64`) play the Vocoder polyphonically.
- **MIDI In — Channel 16 (Selected Target, Fixed Remote & Vocoder):** Never bridged out to synths; controls SUM-1 directly:

| Message | Channel | Target |
| --- | --- | --- |
| **CC `80–84`** (`≥ 64`; `0–63` ignored) | Ch 16 | Select target for Ch 16 CCs: `80` Master, `81–84` CH1–CH4 |
| **CC `42–57`** (`0–127`, `0` = off) | Ch 11–16 | **FX `K1` amounts:** `42` LP · `43` HP · `44` CR · `45` DR · `46` GT · `47` TR · `48` MN · `49` KL · `50` EC · `51` RV · `52` CP · `53` PH · `54` ST · `55` TN* · `56` CH* · `57` FB* (*track only; `K2–K4` unchanged*) |
| **CC `85` / `86` / `87` / `88`* / `89`** | Ch 11–16 | **Volume (Master Trim)** / **Pan** (`64` center) / **Mute** / **Solo*** / **FX Bypass** (`≥ 64` = on) |
| **CC `90` / `91` / `92` / `93`** | Ch 11–16 | **EQ** Low / Mid / High (`-12..+12 dB`, `64 = 0 dB`) / Mid Freq (`0–127`) |
| **Note On/Off**, **CC#64**, **CC#120/123** | Ch 16 | Polyphonic Vocoder (`LFO`) play, sustain, and panic |
| **Program Change `0` / `1`** | Ch 16 | Recall **Quick Mix Scene 1 / 2** |
| **CC `20–23`** / **`24–27`** | Ch 16 | **CH1–CH4** Level / Pan (`64` = center) |
| **CC `28–31`** / **`102–105`** / **`106–109`** | Ch 16 | **CH1–CH4** Mute / Solo / FX Bypass (`≥ 64` = on) |
| **CC `7`** / **`10`** / **`11`** | Ch 16 | **Master** Volume / Balance / Trim |
| **CC `12`** / **`14`** / **`15`** | Ch 16 | **Master** FX Bypass / Mute / Smooth Fade (`≥ 64` = on) |
| **CC `9`** | Ch 16 | **Tap Tempo** (rising edge `≥ 64`) |

## Settings (GLO screen)

Press **GLO** to open Settings, press **GLO** a second time for the **USB Tech**
monitor, and press **GLO** again (or **HOME** from either screen) to return to
Home. Navigate Settings with the **PRESETS** or **K1**
knob; change values with **SELECT** (knob or button), **OCT−/OCT+** or **K2**.
The top box shows live **USB**, **WIFI** (`sum1.local`), and **BLE** (`SUM-1 XXXX`)
endpoints.

| Item | Values | Meaning |
| --- | --- | --- |
| **USB ROLE** | `AUTO (HOST)` / `HOST ONLY` / `DEVICE (PC)` | AUTO = host on its own, switches to PC mode when plugged into a computer. Use `DEVICE (PC)` to force flash mode. |
| **USB POLL** | `BULK-EMU` / `ISO` | Advanced capture method — leave on `BULK-EMU` (see [DESIGN](DESIGN.md#42-multi-device-capture-sof-paced-bulk-emu)). |
| **USB RESCAN** | action | Restart device detection. |
| **WIFI** | `OFF` / `SOFTAP` / `STA` | Hotspot, join saved network, or off. Shows the IP address and `sum1.local`. Configure your router SSID/password once via BBS **Setup**. |
| **BLE MIDI** | `OFF` / `ADV` / `CONNECTED` | Turn Bluetooth LE MIDI radio on/off (`SUM-1 XXXX`). Saved with **SAVE**. |
| **BLE DEV** | `SCAN / PAIR >` / `L:<name>` / `><peer>` | Open **`BLE DEVICES`** to scan, connect/pair directly to external BLE-MIDI controllers (Central mode, Just Works + 6-digit Passkey), switch back to `PERIPHERAL (ADV)`, or manage/forget `LAST` (saved with **SAVE**). |
| **DAC OUT** | `ON (3.5MM)` / `MUTED` | Master switch for the 3.5 mm output. |
| **MIDI CLK** | `MASTER (TX)` / `EXT SYNC` / `OFF` | Master 24 PPQN clock out (default), sync BPM/transport to external BLE/USB-Device MIDI clock, or off. |
| **SCN GLIDE** | `INST` / `0.5S` / `2.0S` | Smooth morph duration when recalling Quick Mix Scenes 1–2 (levels, pan, EQ, and FX). Saved with **SAVE**. |
| **BBS QR** | `SHOW >` | Displays a scannable QR code for instant phone/tablet pairing (`SEL` toggles between BBS URL and SoftAP Wi-Fi credentials; `HOME` closes). |
| **PAD LED** *(SMK-37)* | `HIGH` / `MED (50%)` / `LOW (25%)` / `OFF` | RGB pad brightness (reduces battery/charger draw). Saved with **SAVE**. |

The header shows `SUM-1 v<version>` so you can always see which firmware is running. When connected in STA mode, a **4-bar Wi-Fi signal meter** appears next to `RSSI`.

## Which devices work

SUM-1 accepts devices that are:

- **USB Audio Class 1** (UAC1) — the "plug in and it just works" class on
  Windows/macOS/Linux/Chromebooks with no driver.
- **Full speed** (USB 1.1 / 12 Mbit/s).
- 16- or 24-bit, mono or stereo (up to 8 channels are decoded), sample rates from
  8 kHz to 48 kHz. Every input runs at its own rate and is converted internally,
  so a 16 kHz webcam and a 44.1 kHz FM-1 mix fine together.

✅ Typically works: other FM-1s, USB microphones, many webcams, many USB
headsets and simple sound cards.

❌ Typically doesn't: most **phones/tablets** (they act as USB-audio-2 or don't
send audio to a host), **UAC2-only** high-end interfaces, anything that needs a
vendor driver. A device that is found but isn't compatible is skipped (the
channel stays greyed out).

## Troubleshooting

| Symptom | Try this |
| --- | --- |
| Channel count stays `0/4` and the USB icon is amber | The hub isn't powered — check the power bank is connected to the splitter's power input and switched on ([Setup](SETUP.md#1-hardware-setup)). |
| Hub powers up but a port shows nothing | Device may not be UAC1/full-speed; try another device or open the **USB Tech** screen. |
| No sound out | Check **MASTER** knob, **DAC OUT** (GLO), Master mute (**PLAY** in Master scope) and the channel's mute/solo. |
| Everything is quiet except one channel | A channel may be **soloed** — press **SEL** in Master scope, or hold **SEL** (~½ s) from any channel, to clear solos. |
| Howling / feedback | Use [Anti-Feedback](#anti-feedback-for-microphones-g5--fb) (`G5`) and move the mic away from the speakers. |
| A device briefly disrupts the others when plugged in | Expected: ~0.1 s pause, once, then smooth. |
| Another synth/FM-1 doesn't follow tempo or read back CCs | Set receiver sync to USB and check **MIDI CLK** is `MASTER (TX)` (or `EXT SYNC` when syncing from an external clock). Note: USB-MIDI over the hub is TX-only while UAC1 audio is streaming (WL82 USB0 SIE hardware limit). |
| Computer won't see the unit for flashing | Set **USB ROLE** to `DEVICE (PC)` or power-cycle while connected to the computer. |
| Recording shows `Drops > 0` or crackles | Switch mono sources/mics to `MO` (saves `88.2 KB/s` each), prefer **STA** Wi-Fi (`http://sum1.local`) or USB-C NCM (`http://192.168.8.1`) over SoftAP, reduce armed tracks, or move closer to your router. |

Still stuck? Capture diagnostics with the [Wi-Fi debugger](TESTING.md#4-wireless-debugger-and-wi-fi-benchmarks)
and open an issue.
