<p>
  <img src="docs/assets/sum1-logo.svg" alt="SUM-1" height="64">
</p>

# SUM-1 — a standalone USB audio mixer for the M-VAVE FM-1 & SMK-37

> 🚀 **New here? Start with the [Quick Start guide](docs/QUICK_START.md)** — a 3-minute read to get mixing.

**SUM-1** is replacement firmware that turns an **M-VAVE FM-1** or **M-VAVE SMK-37
(Pro / Elite / MKE-P37)** into a standalone **4-input USB audio mixer &
4-port USB-MIDI controller**. Plug up to four USB audio/MIDI devices (other FM-1s,
USB microphones, webcams, headsets, synths…) into a USB hub, and SUM-1 mixes them
together and plays the result out of the unit's **3.5 mm headphone/line jack**.

> [!NOTE]
> **Status:** 4-channel simultaneous UAC1 capture (`BULK-EMU`, 0 errors) is
> verified live on both **FM-1** and **SMK-37 Elite**, and full-duplex
> **USB Audio Send (`UAC1 ISO OUT`)** (4-in + 1-out `22.05 kHz` mono `1000 pkt/s`
> `E:0 U:0` + 2-MIDI) is verified live on **SMK-37 Elite + HUM-1**, with flash
> persistence, 3-band EQ, Talkover Ducker, Quick Mix scenes, Browser-Based
> "Sister" (BBS), and the 4-port USB-MIDI Controller all live — see
> [Testing](docs/TESTING.md).

## What you can do with it

- **Mix up to 4 USB audio sources** and hear them on speakers or headphones.
- **Route audio back over USB (`USB Audio Send`, `MST EDIT 3/3 SEND`):** Send
  `CH1–CH4` or `Master` (`PRE` / `POST`, compact mono `22.05 / 16 / 32 kHz` or
  stereo `44.1 / 48 kHz` UAC1 ISO OUT) digitally over the USB hub to a
  companion receiver (e.g. HUM-1 on another FM-1/SMK-37) or a USB DAC/FX box —
  with automatic **Self-Loop Guard** and **Master Mix-Minus**. Firmware authors
  can follow [docs/USB_AUDIO_SEND_SPEC.md](docs/USB_AUDIO_SEND_SPEC.md).
- **Shape every input separately** — volume, left/right position, input strip
  (pre-gain, stereo/L/R routing, phase, low-cut), 3-band EQ, Sidechain / Ducker
  (`CH1–CH4`, `LP` kick low-pass, `PR` pre-fader ghost key),
  Quick Mix Scenes 1–2, and **16 audio effects** (13 stackable on both inputs
  and Master: filters, bit-crusher, overdrive, rhythmic gate, tremolo,
  mono/width, DJ kill, dub echo, reverb, compressor/pump, phaser, beat stutter;
  plus 3 per-input vocal/mic effects: Auto-Tune + dry chromatic tuner,
  4-voice Choir, and Anti-Feedback; plus a 12-band Polyphonic Vocoder).
- **Tame microphone feedback** with the per-channel *Anti-Feedback* effect
  (`G5` on FM-1 / `>` + pad 8 on SMK-37 — noise gate + low-cut + pitch shift).
- **Plug and unplug devices while playing** — the other inputs keep going and
  each input keeps its settings.
- **Hands-on hardware on both boards:**
  - **FM-1:** 27-key layout (black keys 1–4 select `CH1–CH4`, black keys 5–8
    direct mute, black keys 9–10 Quick Mix Scenes 1–2, 16 white keys for FX /
    Vocoder, `K1–K4` + `SELECT`/`ALGORITHM`/`PRESETS`/`MASTER`).
  - **SMK-37 (Pro / Elite / MKE-P37):** 37 velocity-sensitive keys (live MIDI
    play in `MIXER` & `SEQ`, 22-white-key Vocoder), **16 RGB pads** (Green/Teal
    FX 1–8/9–16 via `<`/`>` + Blue `CH1–CH4` select + Orange direct mute on
    `MIXER` — hold **`SEQ`** + top pads 1–8 to switch/layer MIDI targets without leaving `MIXER`; `P1–P4` / Hold / Layer / Clock / Panic / CC banks / Mute on `SEQ`),
    **4 bankable physical faders** (`LVL`/`PAN`/`ECHO`/`REVERB` with soft
    takeover), **8 encoders** (`K1–K8`), FX-aware **Pitch & Mod wheels**, 1/4"
    sustain pedal jack, and 3.5 mm TRS MIDI Out.
- **Play and control up to 4 USB-MIDI devices (`SEQ`):** Switch between
  synths/grooveboxes on hub ports `P1`–`P4` (with `iProduct` names on screen),
  play notes in **Chromatic (`CHR`)**, **Scale-locked (`SCL`)**, or **Scale Snap
  (`SNP`)** mode with per-port **1-finger Chords** (`OCT`, `5TH`, `TRI`, `7TH`,
  `SS2`, `SS4`), a 24-PPQN/free-run **Arpeggiator** (15 patterns: `UP`/`DN`/`UD`/`DU`/`UD+`/`DU+`/`CNV`/`DIV`/`C&D`/`THU`/`THD`/`PKU`/`PKD`/`ORD`/`RND`,
  `1/4`–`1/32` + triplets, `1–4` octaves, `10–95%` gate), cross-port **Hold/Latch**,
  and **Layer All**, tweak 3 × 4 CC banks plus a 4-port `MULTI` bank, send debounced
  Program Changes, adjust per-port channel volume directly, and customize CC
  maps/templates in the browser (plus bidirectional BLE-MIDI Peripheral & **Central** — pair directly with external Bluetooth MIDI pad controllers via **`GLO → BLE DEV`** with Just Works / Passkey pairing & `LAST` auto-reconnect — & USB-Device MIDI
  Out/In with Ch 16 mixer/scene remote, wireless Vocoder, Ch 1–15 bridge,
  optional `EXT SYNC` clock, and the polished 2-row color-themed **BBS** studio web companion via Wi-Fi / USB-C NCM or `https://sum-1.io/bbs/` — color-coded strip sections, mixed-case USB device names, hardware-matched SVG source icons, `Compact Empty`, and **BBS / Both / LCD** workspace views including a standalone live hardware LCD mirror via `?view=lcd`).
- **Record lossless multitrack WAV stems & monitor live in your browser (`REC` / `🎧 Mon`):**
  Stream uncompressed 44.1 kHz / 16-bit PCM stems (`Master` + `CH1–CH4`, auto `ST`/`MO` detection with manual override, Post- or Pre-fader, single `.wav` or `.zip` bundle) over Wi-Fi (`ofdm54` auto-rate, verified `Drops: 0` up to 4 tracks) or USB-C NCM, plus live per-bus browser audio monitoring (~80 ms buffer; zero extra Wi-Fi traffic when monitoring armed tracks during a take).
- **Keep other gear in time:** SUM-1 sends a tempo clock (BPM, hold **ARP** on
  `MIXER`, hold **LFO**/**NOTE REP** on `SEQ`, or pad 7 on SMK-37 `SEQ`) to
  connected USB-MIDI devices (plus TRS MIDI Out on SMK-37).
- **Update firmware cleanly** — over USB-C from your browser (WebMIDI at `sum-1.io/#flash`)
  or CLI (`scripts/fm1_flash.py` / `fm1_install.py`; never touches boot sectors or factory `BTIF`/`USRTRIM`).

Control details are in the [User Guide](docs/USER_GUIDE.md).

## What you need

| Item | Why |
| --- | --- |
| An **M-VAVE FM-1** or **SMK-37** (Pro / Elite / MKE-P37) | Runs SUM-1 (and is the "brain" of the mixer). |
| A **USB hub** (4 ports recommended) | Each device on the hub becomes one mixer channel. |
| A **5 V power source** (power bank or phone charger) | Neither board can power a hub by itself — [see why below](#why-the-special-cable). |
| A **USB-C power/data splitter** (or an OTG "Y" cable) | Joins the host's data wires with the power bank's power wires. |
| **USB audio / MIDI devices** | Plug-and-play UAC1 mics, interfaces, headsets, other FM-1s, or USB-MIDI synths. |
| Speakers or headphones | Plug into the 3.5 mm audio output jack. |

Step-by-step wiring (with pictures-in-text) is in [docs/SETUP.md](docs/SETUP.md).

### Why the special cable?

This is the one part that surprises people, so here it is in plain language:

1. **A hub needs power from "upstream".** Normally a computer powers the hub
   through the same cable that carries the data. Here the FM-1 or SMK-37 acts
   as the USB *host*, but **its USB-C port can't send 5 V power out**. Without
   5 V from upstream, ordinary hubs simply stay switched off.
2. **USB-C hubs with a charging port are even pickier.** They wait for a
   digital "handshake" to decide who powers whom. Passive `Rd` boards can't take
   part in that handshake, so the hub waits forever.
3. **The fix is a splitter.** A small splitter (or Y-cable) takes *power only*
   from a power bank and *data only* from the FM-1 / SMK-37, and presents both
   to the hub on one plug — the hub thinks it's plugged into a normal computer.
4. **Why people mention "D pins" and tape.** A USB plug has 4 wires: 2 for
   power and 2 for data (**D+ / D−**). Many power banks put a small "I can fast
   charge" signal on the data wires. If that signal reaches the hub it
   confuses it. Splitters that keep power and data apart avoid this; with a
   cheap Y-cable you have to **cover the two middle data pins** of the
   power-bank plug with tape.

Technical details: [USB power and hub requirements](docs/DESIGN.md#3-usb-power-and-hub-requirements).

```
 power bank / charger ──(power only)──┐
                                      ├─[ splitter ]──> USB hub ──> input 1 (CH1)
 FM-1 / SMK-37 (SUM-1) ─(data only)───┘                         ├─> input 2 (CH2)
                                                                 ├─> input 3 (CH3)
 3.5 mm out ──> speakers / headphones                            └─> input 4 (CH4)
```

## Known limitations

SUM-1 runs on tight WL82 microcontroller resources. Honest list of what to expect:

| Limitation | In plain terms | Details |
| --- | --- | --- |
| **Needs a power splitter** | The hub must be powered from a power bank; the FM-1/SMK-37 can't do it. Your power bank's data pins must not reach the hub. | [Setup](docs/SETUP.md), [why](docs/DESIGN.md#3-usb-power-and-hub-requirements) |
| **Up to 4 inputs** | One channel per hub port (port 1 = CH1 … port 4 = CH4). Four simultaneous UAC1 devices verified live (`47%` bus load, 0 errors). | [Design](docs/DESIGN.md#44-hot-plug-and-port-to-channel-mapping), [Testing](docs/TESTING.md) |
| **Only "plain" USB audio devices** | Devices must be *USB Audio Class 1* and *full speed* (12 Mbps, no custom driver). Most phones and high-end UAC2 studio interfaces will **not** work. | [User Guide](docs/USER_GUIDE.md#which-devices-work) |
| **Live hardware output is the 3.5 mm jack** | While acting as a USB host, the unit can't also appear as a USB sound card on your computer. Lossless 44.1 kHz WAV stem recording and ~80 ms browser monitoring stream over Wi-Fi or USB-C NCM via BBS. | [Design](docs/DESIGN.md#2-hardware-constraints) |
| **USB-MIDI on the hub is TX-only while audio streams** | Due to a WL82 USB0 silicon erratum (dropping a NAK'd host IN request stalls `EP4` audio RX), SUM-1 sends notes, CCs, Program Changes, and clock out to synths without reading MIDI back over the USB hub. | [Design](docs/DESIGN.md#45-usb-midi-transmit-ep1ep4-tx) |
| **First-time SMK-37 backup** | Before flashing SUM-1 onto a factory SMK-37, dump the full 1 MiB flash over mask-ROM UBOOT so you always keep its factory `BTIF`/`USRTRIM` calibration. | [Setup](docs/SETUP.md#2-flashing-the-firmware) |
| **Short hiccup when plugging in a device** | Connecting a new device pauses the *other* inputs for roughly a tenth of a second, once. Unplugging is seamless. | [Design](docs/DESIGN.md#44-hot-plug-and-port-to-channel-mapping) |
| **Up to 16 remembered USB devices** | Master tempo/effects, Quick Mix scenes, and per-device channel & MIDI profiles save across reboots by 64-bit USB ID (`oldest rotates out after 16`). | [User Guide](docs/USER_GUIDE.md#saving-settings-and-device-memory) |

## Quick start

New to SUM-1? Follow the **[Quick Start guide](docs/QUICK_START.md)**: download,
flash, wire up and start mixing in a few minutes. You can also
[build the firmware yourself](docs/DEVELOPMENT.md).

> [!TIP]
> Plug the FM-1 or SMK-37 back into a computer at any time to update or replace the
> firmware — SUM-1 automatically falls back to normal USB-device mode.

## Documentation

| Document | For | Contents |
| --- | --- | --- |
| [docs/QUICK_START.md](docs/QUICK_START.md) | Everyone | 3-minute path from unboxing to your first mix |
| [docs/SETUP.md](docs/SETUP.md) | Everyone | Parts list, wiring options, flashing, Wi-Fi, updating, going back to stock |
| [docs/USER_GUIDE.md](docs/USER_GUIDE.md) | Everyone | Screens, keys & knobs, SMK-37 pads/faders, effects, Anti-Feedback, tempo sync, troubleshooting |
| [docs/CHEATSHEET_FM1.md](docs/CHEATSHEET_FM1.md) | Everyone | One-page FM-1 screen flow, per-screen button/knob differences, 27-key map & 16 FX ([1-page PDF](https://sum-1.io/assets/sum1-fm1-cheatsheet.pdf)) |
| [docs/CHEATSHEET_SMK37.md](docs/CHEATSHEET_SMK37.md) | Everyone | One-page SMK-37 screen flow, per-mode diffs, RGB pad maps, encoders & fader banks ([1-page PDF](https://sum-1.io/assets/sum1-smk37-cheatsheet.pdf)) |
| [docs/DESIGN.md](docs/DESIGN.md) | Developers | Architecture, USB host internals, audio pipeline, safety, code layout, roadmap |
| [docs/USB_AUDIO_SEND_SPEC.md](docs/USB_AUDIO_SEND_SPEC.md) | Developers | UAC1 ISO OUT compatibility spec, golden profiles, descriptors, and templates for companion firmwares |
| [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md) | Developers | Building, versioning, flashing during development, releases/CI |
| [docs/TESTING.md](docs/TESTING.md) | Developers / testers | Host tests, hardware checklist, Wi-Fi debugger, recorded results |

## License

MPL-2.0 (see [LICENSE](LICENSE)). Packaging uses felucca-bsp (MPL-2.0) and
three Apache-2.0 boot/config blobs from JieLi's AC79 SDK; their notices are
copied next to the built package.
