# SUM-1 Hardware Cheatsheet — M-VAVE FM-1

Quick reference for every button, key, knob, and screen on the **M-VAVE FM-1**.
Also see the [User Guide](USER_GUIDE.md) and [SMK-37 Cheatsheet](CHEATSHEET_SMK37.md).

---

## 1. Screen Flow & Always-On Controls

```
MIXER (Home) ◄─────── SEQ / HOME ────────► SEQ (USB-MIDI)
  │   ▲                                      │         ▲
  │   └───────────┐            ┌──── GLO ────┘         │ SEQ
  ▼ GLO           │ GLO / HOME │                       │
 GLO (Settings) ◄─┘            └──────────► USB TECH ──┘
       │                                       ▲
       └───────────────── GLO ─────────────────┘
```

| Control | Always / Global Behavior |
| --- | --- |
| **GLO** | Cycles `MIXER / SEQ` → `GLO` → `USB TECH` → `MIXER`. |
| **SEQ** | Toggles `MIXER` ↔ `SEQ` (or jumps straight to `SEQ` from `GLO` / `USB TECH`). |
| **HOME** | From `SEQ` / `GLO` / `USB TECH`: returns to `MIXER`. On `MIXER`: resets scope to `MST` and `K1–K4` to `MIX LEVELS` (exits Vocoder/EDIT). |
| **SAVE** | Saves BPM, Master, Quick Mix Scenes, BLE toggle, 16 audio profiles & 16 MIDI profiles to flash from any screen. |
| **MASTER** (pot) | Physical potentiometer — always controls the 3.5 mm headphone/line output level. |
| **ARP** | Tap = **Tap Tempo**; hold (~0.35 s) = **Start / Stop** 24 PPQN clock (`CLK PLAY` / `CLK STOP`). Active everywhere except inside `GLO`. |

---

## 2. How Controls Differ by Screen & Mode

| Control | `MIXER` (`LEVELS` / `FX`) | `MIXER` (`EDIT`) | `MIXER` (`LFO` Vocoder) | `SEQ` (USB-MIDI) | `GLO` (Settings) |
| --- | --- | --- | --- | --- | --- |
| **K1–K4** | `ENV`: `CH1–CH4` levels; `FX`: 4 params of focused FX | Edit the 4 params on the active `EDIT` page (`KEY`/`IN`/`EQ`/`DUCK`) | `CAR` wave, `FMT` (`-3..+3`), `REL`, `CH` chord mode | Edit 4 CCs in bank; hold **ENV** for `CH1–4` audio; edit page params in `MIDI EDIT` | **K1:** scroll row; **K2:** change value |
| **SELECT** (enc) | Scope volume (`MST` trim or `CHn` level) | Same (keeps adjusting scope volume/trim) | **Vocoder mix** (`0–100%`) | Active port `CHn` audio volume (or `MST` trim if MIDI-only) | Change selected item (or trigger `RESCAN`) |
| **ALGORITHM** (enc) | Scope pan / balance (`L ↔ R`) | Same | Scope pan (`L ↔ R`) | Dial debounced **Program Change** (`0–127`) | — |
| **PRESETS** (enc) | Master tempo (`40–240 BPM`) | Tempo (`40–240 BPM`) | Tempo (`40–240 BPM`) | Tempo (`40–240 BPM`) | Scroll settings row (`USB ROLE..MIDI CLK`) |
| **PLAY** | Mute / unmute active scope (`MST` or `CHn`) | Same | Same | Toggle **MIDI Hold** latch on active port | — |
| **SEL** | On `MST`: clear all solos. On `CHn`: tap = solo, hold (~½ s) = clear solos | Same | Same | Tap = cycle `P1–P4`; hold (~0.45 s) = **LAYER ALL** | Adjust/trigger selected setting (`+1`) |
| **REC** | Hold (~½ s): reset active scope (`MST` or `CHn`) | Same | Same | Hold (~½ s): send **MIDI Panic** (All Notes/Sound Off) | — |
| **ENV** | Tap = toggle `MIX LEVELS` ↔ `FX`; hold while turning `K1–K4` = peek levels | Exits/flips back on release if short-tapped | Hold briefly to peek `CH1–CH4` audio levels | Hold = peek `CH1–CH4` audio volumes on `K1–K4` | — |
| **FX** | Jump `K1–K4` straight to last focused FX | Same | Exit Vocoder directly to last focused FX | Cycle `1/4 SYNTH` → `2/4 MOD/FX` → `3/4 MIX/USR` → `4/4 MULTI` (exits `MIDI EDIT`) | — |
| **EDIT** | Enter `EDIT`; tap advances `1/3→2/3→3/3→exit`; hold resets page | Advance page (`KEY`/`EQ`/`DUCK` or `KEY`/`IN`/`EQ`) / hold resets | Exit Vocoder into `EDIT` | Toggle/step `MIDI EDIT 1/2 ROUT` → `2/2 MAP` → exit; hold resets active port | — |
| **LFO** | Toggle **12-Band Vocoder** on active `CHn` (or first active CH) | Same | Exit Vocoder | — | — |
| **OCT− / OCT+** | **OCT−:** FX Bypass (tap latch / hold ≥0.35 s A/B peek); **OCT+:** smooth Master Fade | Same | Vocoder octave (`-1`, `0`, `+1`) | MIDI keyboard octave (`-3..+3`) | Change selected value (`−1` / `+1`) |
| **Black keys 1–4** | `CH1–CH4` scope select (hold = peek, tap = lock/unlock) | Same (changes which scope `EDIT` edits) | Switch channel feeding the Vocoder | `SCL` mode: tap = target `P1–P4`, multi-hold = toggle layer | — |
| **Black keys 5–8** | Direct `CH1–CH4` mute toggle from any scope | Same | Playable chromatic notes (not active if `SCALE`) | `CHR`: MIDI notes; `SCL`: ignored except rightmost **HOLD** | — |
| **Black keys 9–10** | Quick Mix Scenes 1–2 (hold = save, tap = recall, **REC**+tap = clear) | Same | Rightmost black key = **Vocoder HOLD** latch | Rightmost black key = **MIDI HOLD** (`SCL` mode) | — |
| **White keys 1–16** | Focus FX (`F3–G5`); **re-tap focused key** = return to Mix Levels; hold = reset | Focus FX and switch into `FX` mode | Play 16 scale-quantized Vocoder keys | Play 27-key MIDI (`CHR` chromatic or `SCL` scale-locked) | — |

---

## 3. 27-Key Map & LED Indicators

### Black Keys (11 total: `F♯3`–`F♯5`)
| Black Keys | Notes | Mixer Role | LED Meaning |
| --- | --- | --- | --- |
| **1–4** | `F♯3, G♯3, A♯3, C♯4` | `CH1–CH4` scope (hold = peek, tap = lock) | **Off** = empty, **Faint** = connected, **Bright** = selected/held |
| **5–8** | `D♯4, F♯4, G♯4, A♯4` | `CH1–CH4` direct mute toggle | **Off** = empty, **Faint** = unmuted, **Bright** = muted |
| **9–10** | `C♯5, D♯5` | Quick Mix **Scenes 1–2** (`+REC` = clear) | **Off** = empty, **Faint** = saved, **Bright** = matching current mix |
| **11** | `F♯5` | Vocoder **`HOLD`** (`LFO`) / MIDI **`HOLD`** (`SEQ SCL`) | **Faint** = available, **Bright** = latched |

### White Keys — 16 Stackable FX (`F3`–`G5`)
On White Keys in `MIXER`: **Off** = off (`0%`), **Dim blink (`1↔0`)** = focused at `0%`, **Bright** = active (`>0%`), **Bright pulse (`2↔1`)** = focused + active.

| Key | Tag | Scope | K1 | K2 | K3 | K4 | Key | Tag | Scope | K1 | K2 | K3 | K4 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| `F3` | `LP` | All | AMT | RES | DRV | MIX | `G4` | `EC` | All | SND | DIV | FBK | TON |
| `G3` | `HP` | All | AMT | SLP | AIR | MIX | `A4` | `RV` | All | SND | DEC | DMP | PRE |
| `A3` | `CR` | All | AMT | BIT | DEC | TON | `B4` | `CP` | All | AMT | THR | PMP | MUP |
| `B3` | `DR` | All | AMT | TON | ASY | MIX | `C5` | `PH` | All | AMT | RAT | FBK | CLR |
| `C4` | `GT` | All | AMT | DIV | DTY | SMH | `D5` | `ST` | All | AMT | DIV | PIT | DEC |
| `D4` | `TR` | All | AMT | DIV | PAN | SHP | `E5` | `TN` | CH | MIX | SPD | HUM | FLX |
| `E4` | `MN` | All | AMT | BAS | BAL | SID | `F5` | `CH` | CH | MIX | VOI | SPR | MOD |
| `F4` | `KL` | All | AMT | MOD | FRQ | MIX | `G5` | `FB` | CH | AMT | GAT | SHF | HPF |

*(Tapping `E5`, `F5`, or `G5` from `MST` jumps to the first active channel. Re-tapping the currently focused white key unselects back to `MIX LEVELS`; hold ≥550 ms resets to 0%.)*

---

## 4. Multi-Page `EDIT`, `SEQ` & `GLO` Navigation

- **`MST EDIT` (`EDIT` while scope is `MST`):**
  - `1/3 KEY`: `K1` Global Root (`C–B`) · `K2` Scale (`CHR..BLU`) · `K3` Limiter (`0–100%`) · `K4` `ST`/`MNO`
  - `2/3 EQ`: `K1` Low (`±12 dB`) · `K2` Mid (`±12 dB`) · `K3` Mid Freq (`250–4k`) · `K4` High (`±12 dB`)
  - `3/3 DUCK`: `K1` Trigger (`OFF`/`CH1–4`) · `K2` Depth (`0..-24 dB`) · `K3` Thr · `K4` Rel (`50 ms–1.5 s`)
- **`CH EDIT` (`EDIT` while scope is `CH1–CH4`):**
  - `1/3 KEY`: `K1` `GLB`/`CH` · `K2` Root · `K3` Scale · `K4` Range (`BAS`/`ALT`/`SOP`)
  - `2/3 IN`: `K1` Pre-gain (`-12..+18 dB`) · `K2` Route (`ST`/`L`/`R`/`L+R`) · `K3` Polarity · `K4` Low-cut
  - `3/3 EQ`: `K1` Low · `K2` Mid · `K3` Mid Freq · `K4` High
- **`SEQ` (`MIDI EDIT`):** `1/2 ROUT` (`K1` CH, `K2` Vel, `K3` `CHR`/`SCL`, `K4` Clock `ON`/`OFF`) → `2/2 MAP` (`K1–K4` CC# `0..127` for current bank, or `MULTI` CC slot pick).
- **`GLO` Screen (1st `GLO` press):** Use `PRESETS` or `K1` to highlight **`USB ROLE`** / **`USB POLL`** / **`USB RESCAN`** / **`WIFI`** / **`BLE MIDI`** / **`DAC OUT`** / **`MIDI CLK`**, then turn `SELECT` / `K2` or press `SEL` / `OCT±` to change. Press `GLO` a 2nd time for **`USB TECH`**, and 3rd time (or `HOME`) to exit.
