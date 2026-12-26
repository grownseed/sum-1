# SUM-1 Quick Start

**Turn an M-VAVE FM-1 or SMK-37 (Pro / Elite / MKE-P37) into a standalone mixer that blends up to 4 USB mics and audio devices — in about 15 minutes of setup.**

*Reading time: ~3 minutes.*

```
  Mic ─┐
  Webcam ─┤                                    ┌─> Speakers /
  Headset ─┼─> [USB hub] ─> [FM-1/SMK-37 + SUM-1]   headphones
  Other FM-1 ─┘      ▲                          └─  (3.5 mm jack)
                     │
              [Power bank]
```

## What you'll end up with

- Up to **4 USB audio sources mixed together**, live.
- **Volume, left/right position and effects** (echo, overdrive, filters…) for each source.
- **Keep other gear in time or play synths:** SUM-1 sends BPM clock to USB-MIDI gear (plus TRS MIDI Out on SMK-37) and includes a 4-port **USB-MIDI Controller** mode (**SEQ**) with Scale Snap (`SNP`), **1-finger Chords**, a 15-pattern 24-PPQN/free-run **Arpeggiator**, CC banks, Program Change, Hold, and Layer.
- **Pair wireless MIDI controllers directly (`GLO → BLE DEV`):** Connect external Bluetooth MIDI pad controllers, keyboards, pedals, or another SUM-1 with no phone or extra cables needed (press **`SAVE`** to remember and auto-reconnect on boot).
- **Record lossless multitrack WAV stems & monitor live in your browser:** Open BBS over Wi-Fi or USB-C NCM to stream uncompressed 44.1 kHz / 16-bit stems (`REC` deck, single `.wav` or `.zip` bundle) and audition any bus live (`🎧 Mon`).

## Before you start

| You need | Notes |
| --- | --- |
| **M-VAVE FM-1 or SMK-37** | **FM-1**, **SMK-37 Elite**, **SMK-37 Pro**, or **MKE-P37** |
| **USB hub** | 4 ports is ideal |
| **Power bank or phone charger** | Powers the hub |
| **USB-C power/data splitter** (or OTG "Y" cable) | Lets the power bank feed the hub. Neither unit can power a hub alone. |
| **USB audio devices** | Microphones, headsets, many webcams, other FM-1s |
| **Speakers or headphones** | Plug into the 3.5 mm audio output jack |
| **A computer** | Only for the one-time install |

> [!NOTE]
> Most phones and high-end UAC2 audio interfaces **won't work** as inputs. Simple "plug and play" USB mics and headsets usually do.

## Step 1: Install SUM-1 (one time)

1. **Download** the package matching your hardware from **Releases** (or the [sum-1.io](https://sum-1.io/#flash) web flasher): `sum1-<ver>.fwsc` for FM-1, or `sum1-smk37-{elite,pro,mke}-<ver>.fwsc` for SMK-37. *(First-time SMK-37 users: dump a 1 MiB flash backup via mask-ROM UBOOT first to preserve factory `BTIF`/`USRTRIM` calibration — see [Setup guide](SETUP.md#2-flashing-the-firmware).)*
2. **Connect** the unit directly to your computer with a USB-C data cable.
3. **Flash it** using the web flasher or CLI (`scripts/fm1_flash.py` / `fm1_install.py`).
4. **Unplug** from the computer.

## Step 2: Connect everything

1. **Join power and data** with the splitter: power bank on its power side, FM-1 or SMK-37 on its data side.
2. **Plug the splitter into the hub.**
3. **Plug your devices into the hub.** Port 1 becomes channel 1, port 2 channel 2, and so on.
4. **Plug speakers or headphones** into the 3.5 mm jack.

Wiring notes and tips: [Setup guide](SETUP.md#1-hardware-setup).

## Step 3: Check it's alive

After about 2 seconds the screen shows your inputs.

- The top bar shows something like **`2/4`**, meaning two inputs are live.
- On **FM-1**, each connected input's **black key glows faintly**. On **SMK-37**, the **bottom-left Blue pads (9–12)** select channels and **bottom-right Orange pads (13–16)** mute them.
- Speak into a mic. You should see the **level meter move** and hear it.

## Step 4: Try your first mix (the "aha" moment)

- **On FM-1:**
  1. Turn **K1–K4** to set volumes for channels 1–4.
  2. Hold a **black key 1–4** and turn **SELECT** (volume) or **ALGORITHM** (pan).
  3. Hold a black key, tap a **white key** (`G4` for echo), then turn **K1**. Re-tap to unselect.
  4. Turn **PRESETS** for BPM, hold **ARP** for clock, press **SEQ** for USB-MIDI control (`ENV` = Chords, `ARP` = Arp, `LFO` = Tap Tempo/Clock), and press **SAVE** to save.
- **On SMK-37:**
  1. Move **faders 1–4** (or turn **K5–K8** when `MIX LEVELS` is active) to set `CH1–CH4` volumes. Tap **`FADER BANK`** to switch faders between `LVL`, `PAN`, `ECHO`, and `REVERB`.
  2. Tap a **Blue pad (9–12)** to select `CH1–CH4` (or an **Orange pad (13–16)** to mute); turn **K2** (volume), **K3** (pan), and **K1** (main headphone volume).
  3. Tap a **Green top-row pad (1–8)** for FX 1–8 — or press **`>`** for **Teal pads** (FX 9–16) — then turn **K5–K8** (or the **Mod/Pitch wheels** for live FX depth and filter sweeps). Re-tap to unselect; press **`KNOB BANK`** anytime for direct **3-Band EQ** on **K5–K8** (hold to reset flat), or **`CHORD`** to flip between Mix Levels and FX.
  4. Turn **K4** for BPM, press **SEQ** for the 16-pad MIDI Controller (`CHORD`/`ARP` tap toggles & hold to edit; or **hold `SEQ` + top pads 1–8** right on `MIXER` to switch/layer targets), play live MIDI on the **37 velocity keys** in `MIXER`, and press **`BT` (`SAVE`)** to save.

> [!TIP]
> **Mic squealing?** Move it away from the speakers, select that input, turn up **Anti-Feedback** (`G5` on FM-1 / **`>`** + **pad 8** on SMK-37), and raise the first knob (**K1** on FM-1 / **K5** on SMK-37). Tap **`F♯5`** (**`KNOB BANK`** on SMK-37) for direct **3-Band EQ**, or press **EDIT** (**`PARA`** on SMK-37) for Key/Scale, Ducker, or Input Strip.
>
> Print or keep handy: **[FM-1 Cheatsheet](CHEATSHEET_FM1.md)** ([1-page PDF](https://sum-1.io/assets/sum1-fm1-cheatsheet.pdf)) · **[SMK-37 Cheatsheet](CHEATSHEET_SMK37.md)** ([1-page PDF](https://sum-1.io/assets/sum1-smk37-cheatsheet.pdf)).

## Quick fixes

| Problem | Try this |
| --- | --- |
| Screen shows `0/4` | The hub has no power. Check the power bank is on and plugged into the splitter. |
| A device isn't detected | It may not be a compatible UAC1 device. Try another one. |
| No sound | Turn up **MASTER** (**K1** on SMK-37). Check the channel isn't muted (**PLAY** or Orange pads 13–16 on SMK-37). |
| Need to re-flash | Plug directly into your computer. SUM-1 switches back to USB-device mode automatically. |

More: [Troubleshooting](USER_GUIDE.md#troubleshooting).

## What's next?

- **[FM-1 Cheatsheet](CHEATSHEET_FM1.md)** ([PDF](https://sum-1.io/assets/sum1-fm1-cheatsheet.pdf)) · **[SMK-37 Cheatsheet](CHEATSHEET_SMK37.md)** ([PDF](https://sum-1.io/assets/sum1-smk37-cheatsheet.pdf)): one-page screen flows, button/knob differences, and pad/key maps.
- **[User Guide](USER_GUIDE.md):** every screen, key, knob and effect.
- **[Setup guide](SETUP.md):** wiring options, Wi-Fi & BBS setup, going back to stock firmware.
- **[Main README](../README.md):** how it works, and known limitations.
