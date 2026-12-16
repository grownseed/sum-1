# SUM-1 Hardware Cheatsheet — M-VAVE SMK-37 (Pro / Elite / MKE-P37)

Quick reference for every button, encoder, fader bank, RGB pad, wheel, pedal,
and screen on the **SMK-37**. Also see the [User Guide](USER_GUIDE.md) and
[FM-1 Cheatsheet](CHEATSHEET_FM1.md).

---

## 1. Screen Flow & Always-On Controls

```
MIXER (Home) ◄────── SEQ / PATCH ────────► SEQ (USB-MIDI)
  │   ▲                                      │         ▲
  │   └───────────┐            ┌─── GLOBE ───┘         │ SEQ
  ▼ GLOBE         │GLOBE/PATCH │                       │
 GLO (Settings) ◄─┘            └──────────► USB TECH ──┘
       │                                       ▲
       └──────────────── GLOBE ────────────────┘
```

| SMK-37 Control | Always / Global Behavior |
| --- | --- |
| **GLOBE** (`GLO`) | Cycles `MIXER / SEQ` → `GLO` → `USB TECH` → `MIXER`. |
| **SEQ** | Toggles `MIXER` ↔ `SEQ` (or jumps to `SEQ` from `GLO` / `USB TECH`). |
| **PATCH** (`HOME`) | From `SEQ` / `GLO` / `USB TECH`: returns to `MIXER`. On `MIXER`: tap returns scope to `MST` + `MIX LEVELS`; **hold `PATCH` + pad 9 or 10** accesses Quick Mix Scenes 1–2 without resetting scope. |
| **BT** (`SAVE`) | Saves BPM, Master, Quick Mix Scenes, BLE toggle, 16 audio profiles & 16 MIDI profiles to flash from any screen. |
| **K1** (encoder) | Virtual **MASTER** volume pot — always sets the 3.5 mm main output volume. |
| **F1–F4 + `FADER BANK`** | Always active on `MIXER` and `SEQ` for `LVL`, `PAN`, `ECHO`, and `REVERB` sends (shown in top-bar `F:*` badge). Uses **soft takeover** at boot and after bank switches. |
| **ARP** | Tap = **Tap Tempo**; hold (~0.35 s) = **Start / Stop** 24 PPQN clock (`CLK PLAY` / `CLK STOP`). Active everywhere except inside `GLO`. |

---

## 2. How Controls Differ by Screen & Mode

| SMK-37 Control | `MIXER` (`MIX LEVELS`) | `MIXER` (`FX` Focused) | `MIXER` (`EDIT`) | `MIXER` (`NOTE REP` Vocoder) | `SEQ` (USB-MIDI) | `GLO` (Settings) |
| --- | --- | --- | --- | --- | --- | --- |
| **K2** (`SELECT`) | Scope volume (`MST` trim or `CHn` level) | Same | Same | **Vocoder mix** (`0–100%`) | Port `CHn` volume (or `MST` trim) | Change highlighted setting |
| **K3** (`ALGO`) | Scope pan (`L ↔ R`) | Same | Same | Scope pan (`L ↔ R`) | Dial debounced **Program Change** (`0–127`) | — |
| **K4** (`PRESETS`) | Master tempo (`40–240 BPM`) | Tempo | Tempo | Tempo | Tempo | Scroll settings row (`USB ROLE..MIDI CLK`) |
| **K5–K8** | `CH1–CH4` volumes | Edit 4 FX params (`K1..K4` on screen) | Edit 4 setup params on active `EDIT` page | `CAR` wave, `FMT`, `REL`, `CH` chord | 4 CCs in bank; hold **CHORD** (`ENV`) for `CH1–4` audio; edit params in `PARA` | **K5:** scroll row; **K6:** change value |
| **`<` / `>`** | Switch Top Pads **Green** (`1–8`) ↔ **Teal** (`9–16`) | Same | Cycle `EDIT` pages `1/3 ↔ 2/3 ↔ 3/3` | Switch FX pad page tag | Step target port `P1–P4` (`−1` / `+1`) | Scroll settings row up / down |
| **`KNOB BANK`** | Flip **K5–K8** → `FX EDIT` | Flip **K5–K8** → `MIX LEVELS` | Toggle `EDIT` → `MIX LEVELS` | Exit Vocoder → `MIX LEVELS` | Cycle CC banks `1..4` (or exit `MIDI EDIT`) | — |
| **CHORD** (`ENV`) | Tap: `MIX ↔ FX`; hold + K5–8: peek levels | Same | Short tap flips mode | Hold to peek `CH1–CH4` levels | Hold = `K5–K8` control `CH1–CH4` audio volumes | — |
| **FX** | Jump **K5–K8** to last focused FX | Re-enters/keeps FX focus | Switches directly to FX mode | Exit Vocoder → last focused FX | Cycle CC banks `1..4` (or exit `MIDI EDIT`) | — |
| **PARA** (`EDIT`) | Enter `EDIT` (`1/3 KEY`); hold (~½ s) resets page | Enter `EDIT` | Advance `1/3 → 2/3 → 3/3 → exit`; hold resets | Exit Vocoder → `EDIT` | Toggle/step `MIDI EDIT 1/2 → 2/2 → exit`; hold resets port | — |
| **SCALE** (`SEL`) | On `MST`: clear solos. On `CHn`: tap = solo, hold = clear | Same | Same | Same | Tap = cycle active `P1–P4`; hold = **LAYER ALL** | Adjust/trigger selected item (`+1`) |
| **NOTE REP** (`LFO`) | Toggle **12-Band Vocoder** on active/first CH | Same | Same | Exit Vocoder | — | — |
| **PLAY** | Mute / unmute active scope (`MST` or `CHn`) | Same | Same | Same | Toggle **MIDI Hold** latch on active port | — |
| **REC** | Hold (~½ s): reset active scope | Same | Same | Same | Hold (~½ s): send **MIDI Panic** | — |
| **OCT− / OCT+** | **OCT−:** FX Bypass (tap latch / hold peek); **OCT+:** Master Fade | Same | Same | Vocoder octave (`-1..+1`) | MIDI keyboard octave (`-3..+3`) | Change selected value (`−1` / `+1`) |
| **Pitch Wheel** | MIDI Pitch Bend (to `P1–P4` / TRS Out) | **Momentary Master LPF (down) / HPF (up)** (dry at center) | MIDI Pitch Bend | MIDI Pitch Bend | MIDI Pitch Bend | Sent silently (no HUD) |
| **Mod Wheel** | MIDI CC#1 `MOD` | **Scrubs focused FX amount** (`0–100%`) | MIDI CC#1 `MOD` | MIDI CC#1 `MOD` | MIDI CC#1 `MOD` | Sent silently (no HUD) |
| **Sustain Pedal** | Global MIDI **CC#64** (`SUSTAIN ON/OFF`) | Global MIDI **CC#64** | Global MIDI **CC#64** | Toggles **Vocoder HOLD** latch on press | Global MIDI **CC#64** | — |
| **37 Keys** | Play live velocity MIDI on target USB & TRS Out | Same | Same | Play **22 white keys** (`C3–C6`) Vocoder | Play 37 velocity keys (`CHR` or `SCL`) | — |
| **16 RGB Pads** | Top **Green/Teal** FX · Bottom **Blue** CH / **Orange** Mute (+ `PATCH` = Scenes) | Same | Same (selecting CH changes `EDIT` scope) | Bottom-left **Blue** pads select Vocoder channel | Top: `P1–4`/Hold/Layer/Clk/Panic · Bottom: Banks `1–4`/Mute | — |

---

## 3. 16 RGB Pad Layouts (2 × 8)

### On `MIXER` (Home)
| Row | Pad 1 | Pad 2 | Pad 3 | Pad 4 | Pad 5 | Pad 6 | Pad 7 | Pad 8 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| **Top (`<` = Green)** | `F3 LP` | `G3 HP` | `A3 CR` | `B3 DR` | `C4 GT` | `D4 TR` | `E4 MN` | `F4 KL` |
| **Top (`>` = Teal)** | `G4 EC` | `A4 RV` | `B4 CP` | `C5 PH` | `D5 ST` | `E5 TN` *(CH)* | `F5 CH` *(CH)* | `G5 FB` *(CH)* |
| **Bottom (Default)** | **Blue:** `CH1` | **Blue:** `CH2` | **Blue:** `CH3` | **Blue:** `CH4` | **Orange:** `M1` | **Orange:** `M2` | **Orange:** `M3` | **Orange:** `M4` |
| **Bottom (hold `PATCH`)** | **Scene 1** | **Scene 2** | — | — | **Orange:** `M1` | **Orange:** `M2` | **Orange:** `M3` | **Orange:** `M4` |

- **Top-row FX pads:** Tap = focus FX (dim = empty, bright = active, bright white/green/teal pulse = focused); **re-tap focused pad** = unselect back to `MIX LEVELS`; hold ≥550 ms = reset FX to `0%`. (`<` LED lights on Page 1; `>` LED lights on Page 2.)
- **Bottom-left Blue pads (9–12):** Hold = momentary peek, tap = lock/unlock `CH1–CH4` (off = unplugged, dim blue = connected, cyan/bright = selected).
- **Quick Mix Scenes (hold `PATCH` + pad 9 or 10):** Off = empty, dim = saved, bright white = current mix matches scene. Hold (~½ s) = save, tap = recall smoothly, **REC**+tap = clear.
- **Bottom-right Orange pads (13–16):** Instant `CH1–CH4` mute toggle from any scope (dim = unmuted, bright orange = muted).

### On `SEQ` (USB-MIDI Controller)
| Row | Pad 1 | Pad 2 | Pad 3 | Pad 4 | Pad 5 | Pad 6 | Pad 7 | Pad 8 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| **Top (`P1–4` / Ctrl)** | `P1` | `P2` | `P3` | `P4` | **MIDI Hold** | **Layer All** | **CLK Play/Stop** | **MIDI Panic** |
| **Bottom (`Bank` / Audio)** | `1 SYNTH` | `2 MOD/FX` | `3 MIX/USR` | `4 MULTI` | **Orange:** `M1` | **Orange:** `M2` | **Orange:** `M3` | **Orange:** `M4` |

*(Hold two `P1–P4` pads together to toggle multi-port layering; orange mute pads keep working while playing synths in `SEQ`.)*

---

## 4. Encoders (`K1–K8`), Fader Banks & `TRS MIDI OUT`

- **Encoders:** `K1` = Master output · `K2` = `SELECT` (scope vol / Vocoder mix) · `K3` = `ALGORITHM` (scope pan / `SEQ` PGM) · `K4` = `PRESETS` (BPM / `GLO` scroll) · `K5–K8` = context `K1–K4` knobs (`KNOB BANK` toggles `MIX LEVELS ↔ FX EDIT`). All encoders work clockwise.
- **Fader Banks (`FADER BANK` cycles `F:LVL` → `F:PAN` → `F:ECH` → `F:RVB`):** Each physical fader targets `CH1–CH4`. Banner hints (`MOVE DOWN` / `MOVE UP`) guide soft takeover after boot or bank switches so values never jump.
- **3.5 mm TRS MIDI Out:** Continuously mirrors all outgoing USB-MIDI notes, CCs, Pitch/Mod wheels, Sustain Pedal CC#64, Program Changes, and 24 PPQN Clock (`Start`/`Stop`/`0xF8`).
