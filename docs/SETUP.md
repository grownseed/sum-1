# SUM-1 Setup Guide

How to wire up, flash and start using SUM-1. For *what the controls do*, see
the [User Guide](USER_GUIDE.md). For *why* the wiring is the way it is, see
[DESIGN.md §3](DESIGN.md#3-usb-power-and-hub-requirements).

**Contents:** [1. Hardware setup](#1-hardware-setup) ·
[2. Flashing the firmware](#2-flashing-the-firmware) ·
[3. First start](#3-first-start) ·
[4. Wi-Fi, BBS and wireless recording](#4-wi-fi-bbs-and-wireless-recording) ·
[5. Going back to a computer / stock firmware](#5-going-back-to-a-computer--stock-firmware)

---

## 1. Hardware setup

### What you need

| Item | Notes |
| --- | --- |
| **M-VAVE FM-1 or SMK-37** | **FM-1**, **SMK-37 Elite**, **SMK-37 Pro**, or **MKE-P37** (battery-powered in host mode). |
| **USB hub** (4 ports) | Tested: UGREEN 4-port USB-C 3.2 hub. Any self-powered or bus-powered hub should do; leave any "PD charging in" port on the hub **unplugged**. |
| **5 V power source** | Any USB power bank or phone charger (5 V, ideally ≥ 1 A so the hub and devices are happy). |
| **Splitter** | One of the two options below. |
| **USB audio inputs** | See [which devices work](USER_GUIDE.md#which-devices-work). |
| **Speakers / headphones** | 3.5 mm audio output jack (SMK-37 also has a 3.5 mm TRS MIDI Out and 1/4" sustain pedal jack). |

### The idea in one picture

```
 power bank ──(5 V only)───────┐
                               ├─[ splitter ]──> hub ──> port 1 → CH1
 FM-1 / SMK-37 ──(data only)───┘                    ├──> port 2 → CH2
                                                    ├──> port 3 → CH3
                                                    └──> port 4 → CH4
```

The splitter feeds the hub **power from the power bank** and **data from the
FM-1 / SMK-37**, and the two must not be mixed — see [why](DESIGN.md#3-usb-power-and-hub-requirements).
In short: neither board can power a hub on its USB-C port, and a power bank's
"fast-charge" signal on the data wires (**D+ / D−**) must never reach the hub.

### Option A — USB-C power/data splitter (recommended, cleanest)

A small 3-port USB-C board made for Raspberry Pi / PiKVM setups
(search for *"USB-C power and data splitter"*, *Geekworm* or *8086*;
pick the one with **three USB-C female ports** labelled roughly
`PWR`, `DATA`, and `OUT`).

```
FM-1 / SMK-37 ──USB-C cable──> [DATA]  splitter  [OUT] ──> hub's USB-C upstream port
                                     [PWR]
                                       ▲
                             power bank / charger
```

- Needs **no tape and no extra adapters**: power and data are physically kept
  apart on the board.
- Use a plain USB-C cable from the FM-1 / SMK-37 to `DATA`, and from your power bank to `PWR`.
- `OUT` goes straight into the hub's normal USB-C (upstream) port.

> [!NOTE]
> This is the cleanest option; the verified setup using off-the-shelf adapters
> is Option B below.

### Option B — OTG "Y" cable + tape (verified)

Works with parts you can find almost anywhere, but needs one bit of tape:

```
FM-1 / SMK-37 ──[USB-C male | OTG Y-cable | USB-A female]──[USB-A male → USB-C female adapter]──> hub
                                  │
                          [USB-A male] ──> power bank
```

1. Use a **USB-C OTG power-injection Y-cable** (USB-C male to the FM-1 / SMK-37,
   USB-A female towards the hub, USB-A male towards the power bank).
2. Add a plain **USB-A (male) → USB-C (female) adapter** between the Y-cable and
   the hub's upstream USB-C port. Passive adapters have a 56 kΩ resistor that
   tells the hub "I'm a regular host", which is exactly what we want.
3. **Cover the two middle pins** of the Y-cable's power-bank plug (the USB-A
   plug that goes into the power bank) with a small piece of tape or kapton.
   Those are the data pins (D− / D+). Power bank chargers often put a
   "fast-charge" voltage on them that would otherwise reach the hub and stop it
   from starting. (A USB "data blocker" adapter snapped onto that plug does the same
   job without tape.)
4. Leave the hub's own PD / charging port **unplugged**.

### Plugging it all in

1. Make sure the unit is **not** connected to a computer.
2. Connect the splitter / Y-cable to the hub and to the power bank.
3. Connect the FM-1 / SMK-37 to the data side of the splitter / Y-cable.
4. Plug your audio/MIDI devices into the hub. **Port 1 → CH1 … port 4 → CH4** —
   each device keeps its channel (and settings) if you unplug and replug it
   into the same port.
5. Plug speakers/headphones into the 3.5 mm jack.

### Quick checks if nothing shows up

| Symptom | Likely cause |
| --- | --- |
| Home screen shows `0/4` and the USB icon stays amber | Hub isn't getting 5 V (power bank off / not connected to `PWR`). |
| Hub lights flicker or it never "wakes up" | Power-bank data pins reach the hub (tape missing / wrong pins), or you used a hub's PD port instead of a plain upstream port. |
| A device is found but the channel stays greyed out | It isn't a USB Audio Class 1 full-speed device — see the [User Guide](USER_GUIDE.md#which-devices-work). |

More in [User Guide → Troubleshooting](USER_GUIDE.md#troubleshooting).

---

## 2. Flashing the firmware

SUM-1 builds model-matched M-UPGRADE `.fwsc` packages for all supported hardware:

| Hardware | Release `.fwsc` file | Product ID | Container |
| --- | --- | --- | --- |
| **M-VAVE FM-1** | `sum1-<version>.fwsc` | `FM-1_8915` | 20-block UFW |
| **M-VAVE SMK-37 Elite** | `sum1-smk37-elite-<version>.fwsc` | `SMK-37 Elite_8915` | 36-block UFW |
| **M-VAVE SMK-37 Pro** | `sum1-smk37-pro-<version>.fwsc` | `SMK-37 Pro_8915` | 36-block UFW |
| **M-VAVE MKE-P37** | `sum1-smk37-mke-<version>.fwsc` | `MKE-P37_8915` | 36-block UFW |

Both the browser flasher and `scripts/fm1_flash.py` enforce a **board-family &
model guard** so an FM-1 package cannot accidentally be flashed onto an SMK-37
(or between Elite / Pro / MKE-P37) without explicit `--force`.

> [!IMPORTANT]
> **First-time SMK-37 flash backup:** Before installing SUM-1 on a stock
> SMK-37 for the first time, back up the full **1 MiB SPI flash** via mask-ROM
> UBOOT (`jl-uboot-tool`) to preserve your unit's factory `BTIF` (Bluetooth
> pairing) and `USRTRIM` (`trimdat` keybed/pad/pedal calibration) sectors.
> Once flashed, SUM-1 never writes to `0x000000..0x003FFF` or
> `0x0C0000..0x0C1FFF`.

1. **Download the matching `.fwsc`** from Releases (or build it yourself via
   [DEVELOPMENT.md](DEVELOPMENT.md)).
2. **Connect directly to your computer** (not through the hub) with a
   USB-C data cable. Both stock firmware and SUM-1 expose USB-MIDI.
3. **Flash it** with one of:
   - The browser flasher on [sum-1.io/#flash](https://sum-1.io/#flash) (Chrome / Edge / Opera WebMIDI, auto-detects FM-1 & SMK-37 models).
   - `scripts/fm1_flash.py <file>.fwsc --yes` — Linux, zero dependencies (uses ALSA raw-MIDI, supports both 20-block FM-1 and 36-block SMK-37 packages).
   - `fm1_install.py` — shipped with FM-1 releases.
4. Wait for the unit to reboot. While it is still connected to the computer
   it shows **USB DEVICE** on its screen; that's expected.

> [!TIP]
> You can flash over a USB hub-less direct connection any time. SUM-1 never
> blocks the flasher: on power-up it waits ~1.5 s for a computer before
> switching to USB-host mode.

## 3. First start

1. Disconnect from the computer and connect the hub setup from §1.
2. After about 1.5 s SUM-1 switches to **USB host** mode on its own.
3. On the **Home** screen you should see:
   - the **top bar**: `SUM-1`, scope (`MST`), optional fader-bank badge on SMK-37 (`F:LVL`), BPM, USB / Wi-Fi / Bluetooth / battery icons and the **active channel count** (`2/4`, etc.);
   - **Master** at the top followed by four **channel strips** (greyed out until a device appears);
   - on **FM-1**, the first four **black keys** glow faintly for connected inputs; on **SMK-37**, the **bottom-left Blue pads (9–12)** show channel selection and **bottom-right Orange pads (13–16)** show mutes.
4. Play audio on an input — its meter should move and you should hear it on the
   3.5 mm output.

Next stop: the [User Guide](USER_GUIDE.md).

## 4. Wi-Fi, BBS and wireless recording

SUM-1's Wi-Fi powers the **Browser-Based "Sister" (BBS)** studio web mixer (with **View: BBS | Both | LCD** layouts, or `http://sum1.local/?view=lcd` for a standalone live hardware LCD mirror), **lossless 44.1 kHz / 16-bit multitrack WAV/ZIP stem recording (`REC`)**, **live per-bus browser audio monitoring (`🎧 Mon`)**, and live telemetry:

- **First-time Wi-Fi setup:** connect to BBS over any initial transport — the built-in **`SUM-1`** hotspot (password `SUM1DEBUG`, `http://192.168.4.1`), **USB-C Network** (`http://192.168.8.1` when plugged directly into a computer), or **`https://sum-1.io/bbs/`** over **BLE-MIDI** / **USB WebMIDI** — click **Setup** in the BBS top bar, enter your Wi-Fi **SSID** and **password**, and click **Save to SUM-1**. SUM-1 saves the credentials to flash and joins your network automatically (`http://sum1.local` or the IP shown on **GLO** / **`GLOBE`**).
- **STA vs SoftAP for multitrack recording:** use **STA mode** (`http://sum1.local`) for 3–4 stereo tracks (`ofdm54` auto-rate sustains up to 4 stereo tracks / `705.6 KB/s` with `0` drops at good signal). **SoftAP** (`http://192.168.4.1`) works well for 1–3 tracks or mixed `ST`/`MO` (switch mono sources to `MO` to save `88.2 KB/s` each); **USB-C Network** (`http://192.168.8.1`) works with Wi-Fi off.
- **Switching modes:** on **GLO** (**`GLOBE`** on SMK-37), **WIFI** cycles `OFF` / `SOFTAP` / `STA` (turning Wi-Fi off saves power and lowers RF noise).
- **Bluetooth MIDI controllers (`GLO → BLE DEV`):** pair external BLE-MIDI pad controllers, keyboards, pedals, or another SUM-1 directly in **Central** mode (Just Works + 6-digit Passkey overlay). Press **`SAVE`** to store bond keys and auto-reconnect (`LAST`) on boot, or pick **`PERIPHERAL (ADV)`** to switch back to phone/BBS-over-BLE mode. Foreground scanning pauses automatically during Wi-Fi `REC` while already-connected controllers stay linked.
- **Firmware updates:** update over **USB-C** using the WebMIDI browser flasher at [sum-1.io/#flash](https://sum-1.io/#flash) or CLI (`scripts/fm1_flash.py` / `fm1_install.py`). Wi-Fi OTA is dropped on standard WL82 builds (`-DS1_NO_WIFI_OTA=1`) to dedicate **136 KiB** of RAM to the lossless multitrack audio ring buffer.

Wireless diagnostics and audio-streaming benchmark commands (`wrate`, `wbench`, `rec`, `status`, `logs`) are in [TESTING.md](TESTING.md#4-wireless-debugger-and-wi-fi-benchmarks).

## 5. Going back to a computer / stock firmware

- **Plug the FM-1 or SMK-37 directly into a computer** — SUM-1 detects it and drops back to normal
  USB-device mode automatically so you can reflash it.
- To force it, open **GLO** (**`GLOBE`** on SMK-37) and set **USB ROLE** to **DEVICE (PC)** (or power-cycle
  *while it is connected to the computer*). Set it back to **AUTO (HOST)** afterwards.
- Flash the matching stock M-VAVE firmware (`FM-1.fwsc` or your SMK-37 stock backup) the usual way.
- Safety nets: SUM-1 never touches `[0, 0x4000)` (SPL/UBOOT) or SMK-37 `BTIF`/`USRTRIM`, and two failed boots
  in a row make it fall back to the USB updater ([DESIGN.md §8](DESIGN.md#8-networking-wireless-audio-and-debug)).
