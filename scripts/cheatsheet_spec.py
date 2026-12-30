#!/usr/bin/env python3
"""Single-source-of-truth control specification for FM-1 and SMK-37 cheatsheets.

Inline markup tokens supported by both HTML and PDF renderers:
  [K:TEXT]  -> keyboard/control cap (<kbd> in HTML, bold in PDF)
  `TEXT`    -> monospace code (<code> in HTML, Courier in PDF)
  **TEXT**  -> bold emphasis (<strong> in HTML, Helvetica-Bold in PDF)
"""

FM1_SPEC = {
    "id": "fm1",
    "html_file": "cheatsheet-fm1.html",
    "pdf_file": "sum1-fm1-cheatsheet.pdf",
    "md_file": "CHEATSHEET_FM1.md",
    "page_title": "M-VAVE FM-1 Cheatsheet — SUM-1",
    "meta_description": (
        "Printable control cheatsheet for SUM-1 on M-VAVE FM-1: screen navigation flow, "
        "per-screen button/knob differences, 27-key layout, LED meanings, and all 16 white-key effects."
    ),
    "eyebrow_hw": "M-VAVE FM-1",
    "title": "M-VAVE FM-1 Control Cheatsheet",
    "subtitle": "Every screen, navigation shortcut, context-dependent knob/button difference, 27-key zone, and all 16 effects at a glance.",
    "other_html": "cheatsheet-smk37.html",
    "other_label": "SMK-37 Cheatsheet",
    "flow": {
        "aria": "FM-1 2D screen navigation diagram",
        "svg_aria": "2D screen navigation flow between MIXER, SEQ, GLO, and USB TECH on M-VAVE FM-1",
        "marker_prefix": "fm1",
        "nodes": {
            "mixer": {"title": "MIXER (Home)", "sub": "Levels · FX · EDIT · Vocoder"},
            "seq": {"title": "SEQ (USB-MIDI)", "sub": "4 Ports · CC Banks · MIDI EDIT"},
            "glo": {"title": "GLO (Settings)", "sub": "USB Role · Poll · Wi-Fi · BLE"},
            "tech": {"title": "USB TECH", "sub": "PKT/S · Deliv% · Bus Load · ISR"},
        },
        "edges": [
            {"id": "mixer_seq", "label": "SEQ", "primary": True},
            {"id": "seq_mixer", "label": "SEQ / HOME", "primary": True},
            {"id": "mixer_glo", "label": "GLO", "primary": True},
            {"id": "glo_mixer", "label": "HOME", "primary": True},
            {"id": "glo_tech", "label": "GLO (2nd)", "primary": True},
            {"id": "tech_seq", "label": "SEQ", "primary": False},
            {"id": "tech_mixer", "label": "GLO / HOME", "primary": True},
            {"id": "seq_glo", "label": "GLO", "primary": False},
        ],
    },
    "always_on": {
        "col_label": "Control",
        "rows": [
            ("[K:GLO]", "Tap cycles `MIXER / SEQ` → `GLO` → `USB TECH` → `MIXER`; **hold** (`≥ 400 ms`) peeks the context **Quick Map** overlay."),
            ("[K:SEQ]", "Toggles `MIXER` ↔ `SEQ` (also jumps straight to `SEQ` from `GLO` or `USB TECH`)."),
            (
                "[K:HOME]",
                "From `SEQ` / `GLO` / `USB TECH`: returns to `MIXER`. On `MIXER`: **tap** resets scope to `MST` + `MIX LEVELS` (exits Vocoder / EDIT); **hold** (`≥ 350 ms`) peeks USB device names across `CH1–CH4` without resetting scope.",
            ),
            ("[K:SAVE]", "Saves BPM, Master, Quick Mix Scenes, BLE toggle/bond, 16 audio profiles & 16 MIDI profiles to flash from any screen."),
            ("[K:MASTER] (pot)", "Physical potentiometer — always sets the 3.5 mm headphone/line output level."),
            (
                "[K:ARP]",
                "Outside `SEQ`: tap = **Tap Tempo**, hold (~0.35 s) = **Start / Stop** 24 PPQN clock (`CLK PLAY` / `CLK STOP`). Inside `SEQ`: tap = **Arp ON/OFF**, hold = `MIDI EDIT 3/4 ARP`.",
            ),
        ],
    },
    "screen_matrix": {
        "headers": [
            "Control",
            "`MIXER` (`LEVELS` / `FX`)",
            "`MIXER` (`EDIT`)",
            "`MIXER` (`LFO` Vocoder)",
            "`SEQ` (USB-MIDI)",
            "`GLO` (Settings)",
        ],
        "rows": [
            [
                "[K:K1]–[K:K4]",
                "`ENV`: `CH1–4` vol; `FX`: focused FX; `EQ`: `LO/MD/FQ/HI`",
                "4 params of active page (`KEY`/`IN`/`DUCK`/`SEND`)",
                "`CAR`, `FMT` (`−3..+3`), `REL`, `CH`",
                "4 CCs in bank; edits params in `MIDI EDIT`",
                "[K:K1]: scroll row; [K:K2]: change value",
            ],
            [
                "[K:SELECT]",
                "Scope volume (`MST` trim / `CHn` level)",
                "Same (scope volume/trim)",
                "**Vocoder mix** (`0–100%`)",
                "Active port `CHn` level (or `MST` trim)",
                "Change / activate highlighted item",
            ],
            [
                "[K:ALGORITHM]",
                "Scope pan / balance (`L ↔ R`; `0` detent)",
                "Same",
                "Scope pan (`L ↔ R`; `0` detent)",
                "Debounced **Program Change** (`0–127`)",
                "—",
            ],
            [
                "[K:PRESETS]",
                "Master tempo (`40–240 BPM`)",
                "Tempo",
                "Tempo",
                "Tempo",
                "Scroll row (`USB ROLE..MIDI CLK`)",
            ],
            [
                "[K:PLAY]",
                "Mute / unmute active scope",
                "Same",
                "Same",
                "Toggle **MIDI Hold** latch on active port",
                "—",
            ],
            [
                "[K:SEL]",
                "On `MST`: clear solos; on `CHn`: tap solo, hold clear",
                "Same",
                "Same",
                "Tap = cycle `P1–P4`; hold = **LAYER ALL**",
                "Adjust / trigger selected item (`+1`)",
            ],
            [
                "[K:REC]",
                "Hold (~½ s): reset active scope",
                "Same",
                "Same",
                "Hold (~½ s): **MIDI Panic**",
                "—",
            ],
            [
                "[K:ENV]",
                "Tap: toggle `MIX ↔ FX`; hold+knobs: peek levels",
                "Flips mode if short-tapped",
                "Hold briefly to peek `CH1–4` levels",
                "Tap: **Chord ON/OFF**; hold: `MIDI EDIT 2/4 PLAY`",
                "—",
            ],
            [
                "[K:FX]",
                "Jump [K:K1–K4] straight to last focused FX",
                "Same",
                "Exit Vocoder directly to last focused FX",
                "Cycle CC Banks `1/4..4/4` (exits `MIDI EDIT`)",
                "—",
            ],
            [
                "[K:EDIT]",
                "Enter `EDIT`; tap steps (`MST` 1–3, `CH` 1–2); hold resets page",
                "Step page / hold resets active page",
                "Exit Vocoder into `EDIT`",
                "Step `MIDI EDIT 1/4→4/4→exit`; hold resets port",
                "—",
            ],
            [
                "[K:LFO]",
                "Toggle **12-Band Vocoder** on active/first CH",
                "Same",
                "Exit Vocoder",
                "Tap: **Tap Tempo**; hold: **CLK PLAY/STOP**",
                "—",
            ],
            [
                "[K:OCT−] / [K:OCT+]",
                "[K:OCT−]: FX Bypass (tap latch / hold peek); [K:OCT+]: Master Fade",
                "Same",
                "Vocoder octave (`−1..+1`)",
                "MIDI keyboard octave (`−3..+3`)",
                "Change selected value (`−1` / `+1`)",
            ],
            [
                "**Black keys 1–4**",
                "`CH1–4` scope (hold peek / tap lock)",
                "Same (switches `EDIT` bus)",
                "Switch Vocoder input channel",
                "`SCL` mode: tap target `P1–4`, multi-hold layers",
                "—",
            ],
            [
                "**Black keys 5–8**",
                "Direct `CH1–4` mute toggle",
                "Same",
                "Playable notes (if Chromatic)",
                "`CHR`/`SNP` notes (ignored in `SCL`)",
                "—",
            ],
            [
                "**Black keys 9–10**",
                "Quick Mix Scenes 1–2 (hold save, tap recall, [K:REC]+tap clear)",
                "Same",
                "—",
                "—",
                "—",
            ],
            [
                "**Black key 11** (`F♯5`)",
                "Direct **3-Band EQ** toggle (re-tap exits; hold resets flat)",
                "Same (switches to `EQ`)",
                "**Vocoder HOLD**",
                "**MIDI HOLD** (`SCL`)",
                "—",
            ],
            [
                "**White keys 1–16**",
                "Focus FX (`F3–G5`); **re-tap** = unselect; hold = reset",
                "Focus FX and enter `FX` mode",
                "Play 16 scale-quantized Vocoder keys",
                "Play 27-key MIDI (`CHR`/`SCL`/`SNP` + Chord/Arp)",
                "—",
            ],
        ],
    },
    "key_map": [
        ("**Black 1–4**", "`F♯3–C♯4`", "`CH1–CH4` scope (hold = peek, tap = lock)", "Off = empty, Faint = connected, Bright = selected/held"),
        ("**Black 5–8**", "`D♯4–A♯4`", "`CH1–CH4` direct mute", "Off = empty, Faint = unmuted, Bright = muted"),
        ("**Black 9–10**", "`C♯5–D♯5`", "Quick Mix Scenes 1–2 ([K:REC]+tap clear)", "Off = empty, Faint = saved, Bright = matching current mix"),
        ("**Black 11**", "`F♯5`", "Direct **3-Band EQ** (hold resets); `HOLD` in `LFO`/`SEQ SCL`", "Off = flat, Dim blink = focused flat, Bright = active, Pulse = foc+act"),
        ("**White 1–16**", "`F3–G5`", "16 FX (re-tap focused key unselects; hold resets)", "Off = 0%, Dim blink = focused 0%, Bright = active, Pulse = focused+active"),
    ],
    "effects": [
        ("F3", "LP", "All", "AMT RES DRV MIX"),
        ("G3", "HP", "All", "AMT SLP AIR MIX"),
        ("A3", "CR", "All", "AMT BIT DEC TON"),
        ("B3", "DR", "All", "AMT TON ASY MIX"),
        ("C4", "GT", "All", "AMT DIV DTY SMH"),
        ("D4", "TR", "All", "AMT DIV PAN SHP"),
        ("E4", "MN", "All", "AMT BAS BAL SID"),
        ("F4", "KL", "All", "AMT MOD FRQ MIX"),
        ("G4", "EC", "All", "SND DIV FBK TON"),
        ("A4", "RV", "All", "SND DEC DMP PRE"),
        ("B4", "CP", "All", "AMT THR PMP MUP"),
        ("C5", "PH", "All", "AMT RAT FBK CLR"),
        ("D5", "ST", "All", "AMT DIV PIT DEC"),
        ("E5", "TN", "CH", "MIX SPD HUM FLX"),
        ("F5", "CH", "CH", "MIX VOI SPR MOD"),
        ("G5", "FB", "CH", "AMT GAT SHF HPF"),
    ],
    "footnote": (
        "Tapping `E5`/`F5`/`G5` from `MST` jumps to the 1st active ch. `GLO`: [K:PRESETS]/[K:K1] scrolls, [K:SELECT]/[K:K2]/[K:SEL]/[K:OCT−/+] edits (`MIDI CLK`: `MASTER`/`EXT SYNC`/`OFF`). "
        "BLE-MIDI (Peripheral + Central direct controller pairing via `GLO → BLE DEV`) & USB-Device MIDI mirror `SEQ` out and accept Ch 1–15 hub bridge / Vocoder fallback + Ch 16 mixer/scene remote & Vocoder."
    ),
    "md_intro": "Quick reference for every button, key, knob, and screen on the **M-VAVE FM-1**.\nAlso see the [User Guide](USER_GUIDE.md), [SMK-37 Cheatsheet](CHEATSHEET_SMK37.md), and [1-Page Printable PDF](https://sum-1.io/assets/sum1-fm1-cheatsheet.pdf).",
    "md_ascii_flow": (
        "MIXER (Home) ◄─────── SEQ / HOME ────────► SEQ (USB-MIDI)\n"
        "  │   ▲                                      │         ▲\n"
        "  │   └───────────┐            ┌──── GLO ────┘         │ SEQ\n"
        "  ▼ GLO           │ GLO / HOME │                       │\n"
        " GLO (Settings) ◄─┘            └──────────► USB TECH ──┘\n"
        "       │                                       ▲\n"
        "       └───────────────── GLO ─────────────────┘"
    ),
    "md_extra": (
        "## 4. Direct `EQ`, Multi-Page `EDIT`, `SEQ` & `GLO` Navigation\n\n"
        "- **Direct 3-Band EQ (`F♯5`):** Tap to focus `LO` (`±12 dB`) · `MD` (`±12 dB`) · `FQ` (`250–4k`) · `HI` (`±12 dB`) on `K1–K4` for the active scope (`MST`/`CH1–CH4`). Hopping channels stays in EQ mode; re-tap exits to Mix Levels; hold (~½ s) resets flat.\n"
        "- **`MST EDIT` (`EDIT` while scope is `MST`):**\n"
        "  - `1/3 KEY`: `K1` Global Root (`C–B`) · `K2` Scale (`CHR..BLU`) · `K3` Limiter (`0–100%`) · `K4` `ST`/`MNO`\n"
        "  - `2/3 DUCK`: `K1` Sidechain (`OFF`/`CH1–4`/`1–4 LP` kick/`1–4 PR` pre) · `K2` Depth (`0..-24 dB`) · `K3` Thr · `K4` Rel (`50 ms–1.5 s`)\n"
        "  - `3/3 SEND`: `K1` USB OUT Dst (`OFF`/`P1–P4`) · `K2` Src (`CH1–4`/`MST` mix-minus) · `K3` Tap (`PRE`/`POST`) · `K4` Level (`0–100%`)\n"
        "- **`CH EDIT` (`EDIT` while scope is `CH1–CH4`):**\n"
        "  - `1/2 KEY`: `K1` `GLB`/`CH` · `K2` Root · `K3` Scale · `K4` Range (`BAS`/`ALT`/`SOP`)\n"
        "  - `2/2 IN`: `K1` Pre-gain (`-12..+18 dB`) · `K2` Route (`ST`/`L`/`R`/`L+R`) · `K3` Polarity · `K4` Low-cut\n"
        "- **`SEQ` (`MIDI EDIT`):** `1/4 ROUT` (`K1` CH, `K2` Vel, `K3` `CHR`/`SCL`/`SNP`, `K4` Clock `ON`/`OFF`) → `2/4 PLAY` (`KEY`, `CHD` `OFF..SS4`, Song `ROOT`/`SCALE`) → `3/4 ARP` (`MODE` 15 patterns `UP..RND`, `DIV` `1/4..1/32`, `OCT` `1–4`, `GATE` `10–95%`) → `4/4 MAP` (`K1–K4` CC# `0..127` or `MULTI`). Shows `NOUSB` badge when 0 USB-MIDI devices are plugged in.\n"
        "- **BLE & USB-Device MIDI / `MIDI CLK`:** `SEQ` MIDI & 24 PPQN clock mirror over BLE-MIDI (`SUM-1 XXXX`) and USB-Device MIDI. Incoming Ch 1–15 routes to matching hub synths (or Vocoder fallback); Ch 16 controls mixer (`CC 20–31`/`102–109`/`7`/`9–15`), Scenes 1–2 (`PC 0/1`), & Vocoder (`CC#64`). Use `https://sum-1.io/bbs/` for BLE/WebMIDI BBS (**`BBS`/`Both`/`LCD`** views, `?view=lcd`). Over HTTP (`sum1.local`, `192.168.4.1`, `192.168.8.1`), BBS **`REC`** records lossless 44.1 kHz WAV/ZIP multitrack stems and **`Mon`** monitors live (~80 ms buffer; zero extra Wi-Fi traffic during a take). First-time Wi-Fi: connect via Hotspot (`192.168.4.1`), USB-C (`192.168.8.1`), BLE, or WebMIDI → BBS **Setup** → **Save to SUM-1**.\n"
        "- **`GLO` Screen (1st `GLO` press):** Use `PRESETS` or `K1` to highlight **`USB ROLE`** / **`USB POLL`** / **`USB RESCAN`** / **`WIFI`** / **`BLE MIDI`** / **`BLE DEV`** (scan & pair external BT MIDI controllers directly; `OCT−` backs out, `REC` forgets `LAST`) / **`DAC OUT`** / **`MIDI CLK`** (`MASTER (TX)` / `EXT SYNC` / `OFF`) / **`SCN GLIDE`** (`INST` / `0.5S` / `2.0S`) / **`BBS QR`** (scannable URL / SoftAP QR), then turn `SELECT` / `K2` or press `SEL` / `OCT±` to change. Shows a 4-bar Wi-Fi signal meter when connected in STA. Press `GLO` a 2nd time for **`USB TECH`** (device names + live mini L/R meters), and 3rd time (or `HOME`) to exit."
    ),
}


SMK37_SPEC = {
    "id": "smk37",
    "html_file": "cheatsheet-smk37.html",
    "pdf_file": "sum1-smk37-cheatsheet.pdf",
    "md_file": "CHEATSHEET_SMK37.md",
    "page_title": "M-VAVE SMK-37 Cheatsheet — SUM-1",
    "meta_description": (
        "Printable control cheatsheet for SUM-1 on M-VAVE SMK-37 (Pro / Elite / MKE-P37): "
        "screen navigation flow, per-screen button/pad/wheel differences, RGB pad maps, encoders, and fader banks."
    ),
    "eyebrow_hw": "M-VAVE SMK-37 (Pro / Elite / MKE-P37)",
    "title": "M-VAVE SMK-37 Control Cheatsheet",
    "subtitle": "Every screen, navigation path, mode-dependent control change, color-coded 16 RGB pad layout, fader bank, wheel mode, and encoder mapping.",
    "other_html": "cheatsheet-fm1.html",
    "other_label": "FM-1 Cheatsheet",
    "flow": {
        "aria": "SMK-37 2D screen navigation diagram",
        "svg_aria": "2D screen navigation flow between MIXER, SEQ, GLO, and USB TECH on M-VAVE SMK-37",
        "marker_prefix": "smk",
        "nodes": {
            "mixer": {"title": "MIXER (Home)", "sub": "RGB Pads · Faders · NOTE REP"},
            "seq": {"title": "SEQ (USB-MIDI)", "sub": "4 Ports · CC Pads · MIDI EDIT"},
            "glo": {"title": "GLO (Settings)", "sub": "USB Role · Poll · Wi-Fi · BLE"},
            "tech": {"title": "USB TECH", "sub": "PKT/S · Deliv% · Bus Load · ISR"},
        },
        "edges": [
            {"id": "mixer_seq", "label": "SEQ", "primary": True},
            {"id": "seq_mixer", "label": "SEQ / PATCH", "primary": True},
            {"id": "mixer_glo", "label": "GLOBE", "primary": True},
            {"id": "glo_mixer", "label": "PATCH", "primary": True},
            {"id": "glo_tech", "label": "GLOBE (2nd)", "primary": True},
            {"id": "tech_seq", "label": "SEQ", "primary": False},
            {"id": "tech_mixer", "label": "GLOBE / PATCH", "primary": True},
            {"id": "seq_glo", "label": "GLOBE", "primary": False},
        ],
    },
    "always_on": {
        "col_label": "SMK-37 Control",
        "rows": [
            ("[K:GLOBE] (`GLO`)", "Tap cycles `MIXER / SEQ` → `GLO` → `USB TECH` → `MIXER`; **hold** (`≥ 400 ms`) peeks the context **Quick Map** overlay."),
            ("[K:SEQ]", "Toggles `MIXER` ↔ `SEQ` (jumps to `SEQ` from `GLO`/`USB TECH`). On `MIXER`, **hold** [K:SEQ] **+ top pads 1–8** to switch/layer `P1–P4`, `HOLD`, `LAYER`, `CLK`, or `PANIC` without leaving `MIXER`."),
            (
                "[K:PATCH] (`HOME`)",
                "From `SEQ` / `GLO` / `USB TECH`: returns to `MIXER`. On `MIXER`: tap resets scope to `MST` + `MIX LEVELS`; **hold** (`≥ 350 ms`) peeks USB device names; **hold** [K:PATCH] **+ pad 9 or 10** for Quick Mix Scenes 1–2 without resetting scope.",
            ),
            ("[K:BT] (`SAVE`)", "Saves BPM, Master, Quick Mix Scenes, BLE toggle/bond, 16 audio profiles & 16 MIDI profiles to flash from any screen."),
            ("[K:K1] (encoder)", "Virtual **MASTER** volume — always sets the 3.5 mm main output volume."),
            (
                "**F1–F4 +** [K:FADER BANK]",
                "Always active across `MIXER` & `SEQ`, cycling `F:LVL` → `F:PAN` → `F:ECH` → `F:RVB` with **soft takeover** hints at boot / bank changes.",
            ),
            (
                "[K:ARP]",
                "Outside `SEQ`: tap = **Tap Tempo**, hold (~0.35 s) = **Start / Stop** 24 PPQN clock. Inside `SEQ`: tap = **Arp ON/OFF**, hold = `MIDI EDIT 3/4 ARP`.",
            ),
        ],
    },
    "screen_matrix": {
        "headers": [
            "SMK-37 Control",
            "`MIXER` (`MIX LEVELS` / `FX` Focused)",
            "`MIXER` (`EDIT`)",
            "`MIXER` (`NOTE REP` Vocoder)",
            "`SEQ` (USB-MIDI)",
            "`GLO` (Settings)",
        ],
        "rows": [
            [
                "[K:K2] (`SELECT`)",
                "Scope volume (`MST` trim / `CHn` vol)",
                "Same",
                "**Vocoder mix** (`0–100%`)",
                "Port `CHn` vol (or `MST` trim)",
                "Change highlighted value",
            ],
            [
                "[K:K3] (`ALGO`)",
                "Scope pan (`L ↔ R`; `0` detent)",
                "Same",
                "Scope pan (`L ↔ R`; `0` detent)",
                "Debounced **Program Change** (`0–127`)",
                "—",
            ],
            [
                "[K:K4] (`PRESETS`)",
                "Tempo (`40–240 BPM`)",
                "Tempo",
                "Tempo",
                "Tempo",
                "Scroll row (`USB ROLE..PAD LED`)",
            ],
            [
                "[K:K5]–[K:K8]",
                "`LVL`: `CH1–4` vol; `FX`: focused FX; `EQ`: `LO/MD/FQ/HI`",
                "4 params on active `EDIT` page",
                "`CAR`, `FMT`, `REL`, `CH`",
                "4 CCs in bank; edit params in `PARA`",
                "[K:K5]: scroll row; [K:K6]: change value",
            ],
            [
                "[K:<] / [K:>]",
                "Switch Top Pads **Green** (1–8) ↔ **Teal** (9–16)",
                "Cycle `EDIT` pages (`MST` `1–3`, `CH` `1–2`)",
                "Switch FX pad page tag",
                "Step `P1–P4` (or `MIDI EDIT 1/4–4/4` while open)",
                "Scroll row up / down",
            ],
            [
                "[K:KNOB BANK]",
                "Direct **3-Band EQ** toggle (re-tap exits; hold resets flat)",
                "Switch to **3-Band EQ**",
                "Exit Vocoder → **3-Band EQ**",
                "Cycle CC Banks `1..4` (or exit `MIDI EDIT`)",
                "—",
            ],
            [
                "[K:CHORD] (`ENV`)",
                "Tap: `MIX ↔ FX`; hold+[K:K5–8]: peek",
                "Flips mode if short-tapped",
                "Hold to peek `CH1–4` levels",
                "Tap: **Chord ON/OFF**; hold: `MIDI EDIT 2/4 PLAY`",
                "—",
            ],
            [
                "[K:FX]",
                "`LVL`: jump [K:K5–8] to last FX; `FX`: keep/focus FX",
                "Switch directly to `FX`",
                "Exit Vocoder → last FX",
                "Cycle CC Banks `1..4` (or exit `MIDI EDIT`)",
                "—",
            ],
            [
                "[K:PARA] (`EDIT`)",
                "Enter `EDIT`; tap cycles; hold resets page",
                "Step `MST 1–3` / `CH 1–2` → exit; hold resets",
                "Exit Vocoder → `EDIT`",
                "Step `MIDI EDIT 1/4→4/4→exit`; hold resets port",
                "—",
            ],
            [
                "[K:SCALE] (`SEL`)",
                "On `MST`: clear solos; on `CHn`: solo / hold clear",
                "Same",
                "Same",
                "Tap = cycle `P1–P4`; hold = **LAYER ALL**",
                "Change / activate item (`+1`)",
            ],
            [
                "[K:NOTE REP] (`LFO`)",
                "Toggle **Vocoder** on active/first CH",
                "Same",
                "Exit Vocoder",
                "Tap: **Tap Tempo**; hold: **CLK PLAY/STOP**",
                "—",
            ],
            [
                "[K:PLAY] / [K:REC]",
                "[K:PLAY]: mute scope; hold [K:REC]: reset scope",
                "Same",
                "Same",
                "[K:PLAY]: MIDI Hold; hold [K:REC]: Panic",
                "—",
            ],
            [
                "[K:OCT−] / [K:OCT+]",
                "[K:OCT−]: FX Bypass; [K:OCT+]: Master Fade",
                "Same",
                "Vocoder octave (`−1..+1`)",
                "MIDI octave (`−3..+3`)",
                "Change selected value (`−1` / `+1`)",
            ],
            [
                "**Pitch Wheel**",
                "`LVL`: MIDI Pitch Bend; `FX`: **Momentary Master LPF (down) / HPF (up)**",
                "MIDI Pitch Bend",
                "MIDI Pitch Bend",
                "MIDI Pitch Bend",
                "Sent silently",
            ],
            [
                "**Mod Wheel**",
                "`LVL`: MIDI CC#1 (`MOD`); `FX`: **Scrubs focused FX amount** (`0–100%`)",
                "MIDI CC#1 (`MOD`)",
                "MIDI CC#1 (`MOD`)",
                "MIDI CC#1 (`MOD`)",
                "Sent silently",
            ],
            [
                "**Sustain Pedal**",
                "Global MIDI **CC#64**",
                "Global MIDI **CC#64**",
                "Latches **Vocoder HOLD**",
                "Global MIDI **CC#64**",
                "—",
            ],
            [
                "**37 Keys**",
                "Play live velocity MIDI on target synth (`CHR`/`SCL`/`SNP` + Chord/Arp)",
                "Same",
                "Play **22 white keys** (`C3–C6`)",
                "Play 37 velocity keys (`CHR`/`SCL`/`SNP` + Chord/Arp)",
                "—",
            ],
        ],
    },
    "mixer_pads_rows": [
        {
            "aria": "MIXER Top Row Page 1",
            "pads": [
                ("1 · F3 LP", "LPF (All)", "green"),
                ("2 · G3 HP", "HPF (All)", "green"),
                ("3 · A3 CR", "Crush (All)", "green"),
                ("4 · B3 DR", "Drive (All)", "green"),
                ("5 · C4 GT", "Gate (All)", "green"),
                ("6 · D4 TR", "Trem (All)", "green"),
                ("7 · E4 MN", "Mono (All)", "green"),
                ("8 · F4 KL", "Kill (All)", "green"),
            ],
        },
        {
            "aria": "MIXER Top Row Page 2",
            "pads": [
                ("1 · G4 EC", "Echo (All)", "teal"),
                ("2 · A4 RV", "Reverb (All)", "teal"),
                ("3 · B4 CP", "Comp (All)", "teal"),
                ("4 · C5 PH", "Phaser (All)", "teal"),
                ("5 · D5 ST", "Stutter (All)", "teal"),
                ("6 · E5 TN", "Tune (CH)", "teal"),
                ("7 · F5 CH", "Choir (CH)", "teal"),
                ("8 · G5 FB", "Anti-FB (CH)", "teal"),
            ],
        },
        {
            "aria": "MIXER Bottom Row",
            "pads": [
                ("9 · CH1", "Select / S1*", "blue"),
                ("10 · CH2", "Select / S2*", "blue"),
                ("11 · CH3", "Select CH3", "blue"),
                ("12 · CH4", "Select CH4", "blue"),
                ("13 · MUTE 1", "Mute CH1", "orange"),
                ("14 · MUTE 2", "Mute CH2", "orange"),
                ("15 · MUTE 3", "Mute CH3", "orange"),
                ("16 · MUTE 4", "Mute CH4", "orange"),
            ],
        },
    ],
    "mixer_pads_note": (
        "**Top row:** Tap to focus FX, **re-tap focused pad** to unselect back to Mix Levels, hold ≥550 ms to reset to 0%. "
        "**Hold** [K:SEQ] **+ top pads 1–8:** quick MIDI overlay (`P1–P4`, `HOLD`, `LAYER`, `CLK`, `PANIC`) without leaving `MIXER`. "
        "**Bottom Blue:** hold = peek, tap = lock; ***hold** [K:PATCH] **+ pad 9/10** = magenta/violet Scenes 1–2 (hold save, tap recall, [K:REC]+tap clear). "
        "**In Vocoder:** Pad **5** = `HOLD`, Blue **9–12** = `CH`, Orange **13–16** = Mute."
    ),
    "seq_pads": [
        ("1 · P1", "Target / Layer", "cyan"),
        ("2 · P2", "Target / Layer", "cyan"),
        ("3 · P3", "Target / Layer", "cyan"),
        ("4 · P4", "Target / Layer", "cyan"),
        ("5 · HOLD", "MIDI Latch", "teal"),
        ("6 · LAYER", "Layer All", "violet"),
        ("7 · CLK", "Play / Stop", "green"),
        ("8 · PANIC", "All Notes Off", "red"),
        ("9 · BANK 1", "SYNTH", "blue"),
        ("10 · BANK 2", "MOD/FX", "blue"),
        ("11 · BANK 3", "MIX/USR", "blue"),
        ("12 · BANK 4", "MULTI", "blue"),
        ("13 · MUTE 1", "Mute CH1", "orange"),
        ("14 · MUTE 2", "Mute CH2", "orange"),
        ("15 · MUTE 3", "Mute CH3", "orange"),
        ("16 · MUTE 4", "Mute CH4", "orange"),
    ],
    "seq_pads_note": (
        "3.5 mm **TRS Out**, **BLE-MIDI** (Peripheral + Central direct controller pairing via `GLOBE → BLE DEV`), & **USB-Device MIDI** mirror `SEQ` notes, CCs, wheels, CC#64, PC & clock (`MASTER`). "
        "Incoming BLE/USB-Device MIDI bridges Ch 1–15 to hub/TRS (or Vocoder) & maps Ch 16 to mixer/scenes/Vocoder; `GLO MIDI CLK` = `MASTER`/`EXT SYNC`/`OFF`."
    ),
    "md_intro": "Quick reference for every button, encoder, fader bank, RGB pad, wheel, pedal, and screen on the **SMK-37**.\nAlso see the [User Guide](USER_GUIDE.md), [FM-1 Cheatsheet](CHEATSHEET_FM1.md), and [1-Page Printable PDF](https://sum-1.io/assets/sum1-smk37-cheatsheet.pdf).",
    "md_ascii_flow": (
        "MIXER (Home) ◄────── SEQ / PATCH ────────► SEQ (USB-MIDI)\n"
        "  │   ▲                                      │         ▲\n"
        "  │   └───────────┐            ┌─── GLOBE ───┘         │ SEQ\n"
        "  ▼ GLOBE         │GLOBE/PATCH │                       │\n"
        " GLO (Settings) ◄─┘            └──────────► USB TECH ──┘\n"
        "       │                                       ▲\n"
        "       └──────────────── GLOBE ────────────────┘"
    ),
    "md_extra": (
        "## 4. Encoders (`K1–K8`), Fader Banks & `TRS MIDI OUT`\n\n"
        "- **Encoders:** `K1` = Master output · `K2` = `SELECT` (scope vol / Vocoder mix) · `K3` = `ALGORITHM` (scope pan with `0` detent / `SEQ` PGM) · `K4` = `PRESETS` (BPM / `GLO` scroll) · `K5–K8` = context `K1–K4` knobs (`KNOB BANK` toggles direct **3-Band EQ**, hold resets flat; `CHORD`/`FX` switch `MIX LEVELS ↔ FX EDIT`). All encoders work clockwise.\n"
        "- **Fader Banks (`FADER BANK` cycles `F:LVL` → `F:PAN` → `F:ECH` → `F:RVB`):** Each physical fader targets `CH1–CH4`. Banner hints (`MOVE DOWN` / `MOVE UP`) guide soft takeover after boot or bank switches so values never jump.\n"
        "- **`SEQ` (`MIDI EDIT 1/4–4/4`):** `1/4 ROUT` (`CH`, `VEL`, `CHR`/`SCL`/`SNP`, `CLK`) → `2/4 PLAY` (`KEY`, `CHD` `OFF..SS4`, Song `ROOT`/`SCALE`) → `3/4 ARP` (`MODE` 15 patterns `UP..RND`, `DIV` `1/4..1/32`, `OCT` `1–4`, `GATE` `10–95%`) → `4/4 MAP` (CC# / `MULTI`). In `SEQ`, tap/hold `CHORD` (Chord ON/OFF / `2/4 PLAY`) and `ARP` (Arp ON/OFF / `3/4 ARP`); `NOTE REP` runs Tap Tempo / Clock. On `MIXER`, **hold `SEQ` + top pads 1–8** for quick MIDI target/Hold/Layer/Clock/Panic overlay without leaving `MIXER`.\n"
        "- **3.5 mm TRS MIDI Out, BLE & USB-Device MIDI:** Continuously mirrors outgoing `SEQ` notes, CCs, Pitch/Mod wheels, Sustain CC#64, Program Changes, and 24 PPQN Clock (`MIDI CLK = MASTER (TX)`). When zero USB-MIDI devices are plugged in, `SEQ` shows `TRS` and `</>` cycles `P1–P4` as four presets. Incoming BLE/USB-Device MIDI bridges Ch 1–15 to matching hub synths + TRS Out (or Vocoder fallback), maps Ch 16 to Mixer/Scene remote (`PC 0/1`) & Vocoder, and locks BPM/transport in `GLO → MIDI CLK = EXT SYNC`. `GLO → SCN GLIDE` sets scene morph (`INST`/`0.5S`/`2.0S`), `BBS QR` shows a scannable pairing QR, and `PAD LED` sets RGB pad brightness (`HIGH`/`MED`/`LOW`/`OFF`, saved with `SAVE`). `MST EDIT 2/3 DUCK`: `OFF`/`CH1–4`/`1–4 LP` kick/`1–4 PR` pre-fader ghost key; `3/3 SEND`: USB Audio OUT (`DST` `OFF`/`P1–P4`, `SRC` `CH1–4`/`MST` mix-minus, `PRE`/`POST`, `LVL`). Hosted BBS PWA: `https://sum-1.io/bbs/` (`BBS`/`Both`/`LCD`, `?view=lcd`); over HTTP (`sum1.local`, `192.168.4.1`, `192.168.8.1`), BBS **`REC`** records lossless 44.1 kHz WAV/ZIP stems and **`Mon`** monitors live (~80 ms buffer). First-time Wi-Fi via BBS **Setup** → **Save to SUM-1**."
    ),
}

SPECS = {
    "fm1": FM1_SPEC,
    "smk37": SMK37_SPEC,
}
