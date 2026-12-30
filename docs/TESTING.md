# SUM-1 Testing and Debugging

Test procedures for SUM-1: automated host tests, a hardware checklist, the on-device
USB Tech monitor, the wireless debugger, interpretation tables and the recorded
results. For build commands see [DEVELOPMENT.md](DEVELOPMENT.md); for architecture see
[DESIGN.md](DESIGN.md).

**Contents:**
[1. Host tests](#1-host-tests) ·
[2. Hardware smoke test](#2-hardware-smoke-test) ·
[3. USB capture soak test](#3-usb-capture-soak-test) ·
[4. Wireless debugger and Wi-Fi benchmarks](#4-wireless-debugger-and-wi-fi-benchmarks) ·
[5. Interpreting results](#5-interpreting-results) ·
[6. Troubleshooting](#6-troubleshooting) ·
[7. Recorded results](#7-recorded-results) ·
[8. Results log template](#8-results-log-template)

---

## 1. Host tests

```sh
make test
```

Runs `tests/test_spike.c` (`-std=c11 -Wall -Wextra -Werror`), `tests/test_bbs.mjs`, and `tests/test_flasher.mjs` (covering UAC1/MIDI host code, SMK-37 Tier-2 controls & split-OTA bounds, BBS protocol, and 20/36-block `.fwsc` WebMIDI flasher guards). Run before every commit.

## 2. Hardware smoke test

You need: an FM-1 or SMK-37 flashed with SUM-1, a hub + power splitter ([SETUP.md](SETUP.md#1-hardware-setup)),
and **at least two UAC1 audio inputs** that are producing sound (e.g. a second FM-1 running
Sloop, a USB webcam/mic/headset). Speakers or headphones on the 3.5 mm jack.

| # | Check | Expected |
| --- | --- | --- |
| 1 | Boot connected directly to a computer | Shows USB DEVICE; flasher can reach it (`FM-1` or `SMK-37`) |
| 2 | Unplug from the computer, power via the hub setup | ≤ ~2 s later: host mode; top bar USB icon turns green once a channel streams |
| 3 | Home screen | `n/4` matches connected inputs; FM-1 black keys 1–4 glow faintly, or SMK-37 bottom-left Blue pads light |
| 4 | Play audio on each input | Its meter moves (green→yellow→red) and it is audible on the 3.5 mm jack |
| 5 | Hold CH *n* key/pad + turn **SELECT** (`K2` on SMK-37) | Only CH *n* volume changes; releasing returns to `MST` |
| 6 | Lock CH *n*, focus an FX (white key or SMK-37 Green/Teal pad), raise **K1** (`K5` on SMK-37) | FX applies to CH *n* only; re-tapping unselects back to Mix Levels; hold (~½ s) resets FX |
| 7 | **SMK-37 Tier-2 controls** | Faders 1–4 (`FADER BANK`: `LVL`/`PAN`/`ECHO`/`REVERB`) use soft takeover; 37 velocity keys play MIDI on `MIXER`/`SEQ`; Pitch/Mod wheels sweep FX when focused (else Pitch Bend / Mod); 1/4" sustain pedal sends CC#64 (or Vocoder Hold); **`PATCH`** + pad 9/10 recalls/saves Scenes 1–2; **hold `SEQ` + top pads 1–8** on `MIXER` switches/layers MIDI ports & triggers `HOLD`/`LAYER`/`CLK`/`PANIC` without triggering FX or leaving `MIXER`; 3.5 mm TRS MIDI Out tracks notes/clock |
| 8 | **EDIT** (`PARA` on SMK-37) on a mic channel | `KEY` / `IN` / `EQ` pages cycle cleanly; `G5` (`>` + pad 8 on SMK-37) `ANTI-FB` `AMT/GAT/SHF/HPF` respond |
| 9 | Unplug one input | That channel greys out; the others keep playing **without a gap** |
| 10 | Replug into the same port | Channel returns with its previous level/pan/FX; other channels may pause once for ~0.1–0.2 s |
| 11 | Turn **PRESETS** (`K4` on SMK-37), press **SEQ** with a Sloop FM-1 set to `SYNC = USB`; test `SNP`, **Chords** (`ENV`/`CHORD` tap), and **Arp** (`ARP` tap / hold `3/4 ARP`) | BPM follows (with Sloop's small display delay); non-MIDI devices cause no errors; out-of-scale keys snap in `SNP`, chords release overlapping notes cleanly, and Arp stays tight across LCD redraws in `MASTER`/`EXT SYNC`/free-run |
| 12 | Plug into computer / BBS wireless recording & monitor | Falls back to USB device mode; BBS `REC` streams 44.1 kHz WAV/ZIP stems with `Drops: 0` and `🎧 Mon` plays cleanly over HTTP |

Record anything unexpected with the debugger ([§4](#4-wireless-debugger-and-wi-fi-benchmarks))
using `status`, `diag --raw` and `logs`.

## 3. USB capture soak test

This is the original Phase 0 feasibility measurement, still useful to validate a new
hub, power setup or device: *can one FM-1 pull uninterrupted audio from several USB
devices at once?*

1. Put 2–4 audio devices on the hub, each producing sound so meters move.
2. Open the **USB Tech** screen (press **GLO** twice), or run from the computer:

   ```sh
   scripts/s1_debug.py run --mode both --duration 120 --quiet --hub "UGREEN 4P"
   ```

   `--quiet` pauses the Wi-Fi MAC during the capture window so radio traffic cannot skew
   USB timing, then resumes and prints a paste-ready results block.
3. Let each run last **at least 2 minutes**.

| # | Setup | How |
| --- | --- | --- |
| A | 2 devices, `BULK-EMU` | default |
| B | 2 devices, `ISO` | GLO → **USB POLL** (or `s1_debug.py mode iso`) |
| C | 3–4 devices, `BULK-EMU` | plug in more devices; GLO → **USB RESCAN** if needed |
| D | 3–4 devices, `ISO` | switch poll mode |

What each channel row on the **USB Tech** screen shows:

```
CH1 P2 A3 44.1K 2X16  100%      <- hub port, USB address, format, delivered audio %
PKT/S 1000  ERR/S 0  TO 0       <- packets/s (1000 = one per ms), errors/s, timeouts
[==========        ]  L         <- live peak meters
[========          ]  R
```

The line is green at ≥ 98 %, amber at 50–97 %, red below 50 %. The header shows
`HUB: nP`, `CH: n`, `STATUS`, bus load, `TXN/S` and `ISR_MAX`.

## 4. Wireless debugger and Wi-Fi benchmarks

`scripts/s1_debug.py` talks to the FM-1/SMK-37 over UDP port `5891` (mDNS name `sum1.local`).
The unit must be on Wi-Fi — either joining your saved network or running its **`SUM-1`**
hotspot ([SETUP.md](SETUP.md#4-wi-fi-bbs-and-wireless-recording)). `--host <IP>` (a global option,
placed before the subcommand) overrides auto-discovery.

| Command | Purpose |
| --- | --- |
| `discover` / `ping` | Find the unit; print identity, firmware version, RSSI |
| `status [--watch]` | Live hub / channel / ISR telemetry |
| `diag [--raw]` | SIE registers, hub port status, descriptors (add `--raw` for config-descriptor hex) |
| `logs [--follow]` | Firmware event log ring |
| `mode bulk` / `mode iso` | Switch poll strategy |
| `rescan` / `host` / `device` | Re-enumerate; force USB host / PC-device mode |
| `reset-stats` | Zero counters and ISR jitter stats |
| `run --mode … --duration … --quiet --hub … [--append-log FILE]` | Timed capture test with results block |
| `wrate [RATE] [--lock 0\|1] [--mss N] [--wnd N] [--reset]` | Query or set Wi-Fi TX rate & TCP MSS/window |
| `wbench [--rates ...] [--mode udp\|tcp\|both] [--tcp-kb N] [--wnd N]` | Run Wi-Fi rate/throughput benchmark sweep |
| `rec [--mask N] [--mono N] [--tap post\|pre] [--dur S]` | Benchmark live `/api/rec` lossless audio stream & report `Drops` |
| `ota FILE.fwsc [--dry-run] [--force]` | Disabled on standard WL82 builds (`-DS1_NO_WIFI_OTA=1`); use USB-C flashing |
| `reboot` / `uboot` | Reboot; enter UBOOT USB rescue mode |

## 5. Interpreting results

| What you see | Meaning | Next step |
| --- | --- | --- |
| Every channel near **100 %**, `ERR/S` ≈ 0 in `BULK-EMU` | Multi-device capture works | Done |
| `ISO` ≈ 100/*N* % per channel, `BULK-EMU` ≈ 100 % | Chip allows one ISO IN per ms; the SOF-paced workaround fixes it | Use `BULK-EMU` (default) |
| Both modes well under 100 % | Too much overhead for the current polling | Fewer channels / lower rates |
| ≈ 100 % with 2 devices, drops with 3–4 | Bandwidth or timing limit | Plan for 2–3 channels or 16-bit/44.1 kHz inputs |
| Meters don't move but delivery is 100 % | Packets arrive but carry silence | Check the device is actually sending audio |
| `ISR_MAX` ≫ 100 µs or `ovr` > 0 | ISR overrun, audio glitches | Capture `diag`/`logs`; check Wi-Fi activity |

## 6. Troubleshooting

| `STATUS` / symptom | Likely cause | Try |
| --- | --- | --- |
| `WAITING HUB/DEV` | Hub not powered: upstream VBUS is 0 V, or a USB-C PD hub is waiting for `DR_Swap` | Check 5 V reaches the hub's upstream VBUS ([DESIGN §3](DESIGN.md#3-usb-power-and-hub-requirements)) |
| `NO ANSWER` | Hub/device not responding, or the power bank's `D+`/`D−` hold the data lines high (`SE1`, `ln=3` in `diag`) | Isolate the two centre pins of the power plug / use a splitter that separates data from power |
| `HUB: NO AUDIO DEVS` | Hub found, but no usable audio device | Check devices work as audio inputs on a computer; `SKIPPED` = not UAC1 / not full speed |
| `NO UAC1 AUDIO` | Device plugged directly isn't a UAC1 source | Use a different device |
| `LINK LOST` | Hub or device disconnected while streaming | Reconnect; it re-enumerates automatically |
| `LOW-SPEED DEV` | Keyboard/mouse on the root port | Use a hub; low-speed isn't supported |
| A channel disappears and `P3 GET_DEV8 ERR -11` loops in `logs` | Hot-plug raced the audio scheduler (fixed in v0.4+) | Update the firmware; report with `logs` if it recurs |
| Audio pause on *other* channels when a device is plugged in | Full-Speed hub `PORT_RESET` needs a quiet bus ([DESIGN §4.4](DESIGN.md#44-hot-plug-and-port-to-channel-mapping)) | Expected: ~70–200 ms, once |
| Sloop BPM doesn't follow | Sloop is on `INT` sync | Set `GLO → SYSTEM → SYNC = USB`; check **MIDI CLK** is `MASTER (TX)` |

To get back to the computer at any time: GLO → **USB ROLE** = `DEVICE (PC)`, or plug into
the computer (AUTO mode falls back by itself), then flash SUM-1 or stock firmware as usual.

## 7. Recorded results

### 2026-12-08 — Phase 0 pass (2 devices behind UGREEN 4-port USB-C 3.2 hub)

Hardware path: `FM-1 (A, SUM-1 0.2.0-dbg)` → USB-C OTG Y-cable (5 V battery pack on the
`USB-A(M)` leg with the `D−`/`D+` centre pins taped off) → `USB-A(M)→USB-C(F)` adapter →
`UGREEN 4-port USB-C 3.2 hub` (95 W PD port unplugged) → Port 3: USB webcam (`16.0 kHz 1x16`
UAC1 mic inside a 1,117 B composite descriptor) + Port 4: FM-1 (B, Sloop `44.1 kHz 2x16`).

**Test A — 2-minute soak (`BULK-EMU`, SOF-paced, live Wi-Fi):**

```
Date: 2026-12-08
Firmware: sum1 0.2.0-dbg
Hub: UGREEN 4P USB-C 3.2 + 5V Y-splitter (D+/D- isolated)
Test: A     Mode: BULK-EMU (quiet=0, 120s)

Header: HUB: 4P   CH: 2   STATUS: STREAMING   BUS LOAD: 17%   TXN/S: 2000   ISR_MAX: 100us (ovr=0)

CH | Device         | Port | Format     | Deliv % (min-max) | PKT/S | ERR/S | TO | Meters move?
1  | Webcam (A4)    | P3   | 16.0K 1x16 | 99% (99-100%)     | 1000  | 0     | 0  | yes (3052/3052)
2  | FM-1 B (A5)    | P4   | 44.1K 2x16 | 100% (100-100%)   | 1000  | 0     | 0  | yes (2248/2231)

Notes: total_txns=240000 elapsed_ms=120000 (0 errors, 0 timeouts, 0 ISR overruns with live Wi-Fi).
```

**Test B — side-by-side comparison (`ISO` spec mode, 15 s):**

```
Date: 2026-12-08
Firmware: sum1 0.2.0-dbg
Hub: UGREEN 4P USB-C 3.2 + 5V Y-splitter (D+/D- isolated)
Test: B     Mode: ISO (quiet=0, 15s)

Header: HUB: 4P   CH: 2   STATUS: STREAMING   BUS LOAD: 17%   TXN/S: 1000   ISR_MAX: 100us (ovr=0)

CH | Device         | Port | Format     | Deliv % (min-max) | PKT/S | ERR/S | TO | Meters move?
1  | Webcam (A4)    | P3   | 16.0K 1x16 | 49% (49-50%)      | 500   | 0     | 0  | yes (3625/3625)
2  | FM-1 B (A5)    | P4   | 44.1K 2x16 | 51% (51-51%)      | 500   | 0     | 0  | yes (3715/4018)

Notes: total_txns=15000 elapsed_ms=15000. Confirms the AC7911B SIE limits spec ISO to 1 IN/ms; SOF-paced BULK-EMU fixes it completely.
```

### 2026-12-08 — Phase 1/1.5 hardware verification (v0.4.0, `FM-1_8915`)

Same hub setup (Port 3 webcam, Port 4 FM-1 B with Sloop):

- Live 2-channel mix on the 3.5 mm DAC with gradient meters, per-channel/master FX and Anti-Feedback.
- USB-MIDI clock to Sloop (`MIDI TX OK A5 EP1`), following after setting Sloop `SYNC = USB`.
- Hot-unplug of the webcam preserves CH4 audio and all settings; hot-plug restores CH3's
  settings. A single ~70–200 ms pause on CH4 at plug-in was observed and accepted for now.

### 2026-12-16 — 4-channel simultaneous UAC1 pass on SMK-37 Elite (`v0.10.0`, `SMK-37 Elite_8915`)

4 simultaneous UAC1 inputs behind a 4-port USB hub (including composite audio+MIDI devices on Ports 2 and 4):

```
Date: 2026-12-16
Firmware: sum1 0.10.0 (SMK-37 Elite_8915, 65-sector split Wi-Fi OTA)
Hub: 4P USB hub (5V injected)
Mode: BULK-EMU

Header: HUB: 4P   CH: 4   STATUS: STREAMING   BUS LOAD: 47%   TXN/S: 4000   ISR: 46..53 us (ovr=0)

CH | Device          | Port | Format     | Deliv % | PKT/S | ERR/S | NR/DE/ST/TO
1  | Webcam (A2)     | P1   | 16.0K 1x16 | 100%    | 1000  | 0     | 0/0/0/0
2  | FELUCCA (A3)    | P2   | 44.1K 2x16 | 100%    | 1000  | 0     | 0/0/0/0
3  | USB Audio (A4)  | P3   | 44.1K 2x16 | 100%    | 1000  | 0     | 0/0/0/0
4  | M-VAVE F (A5)   | P4   | 44.1K 2x16 | 100%    | 1000  | 0     | 0/0/0/0

Notes: All 4 channels streaming cleanly at 47% bus load with 0 errors and concurrent USB-MIDI TX (A3 EP1, A5 EP1).
Also confirmed experimentally on WL82 USB0 that host IN polling (Bulk NAKLimit, ISO-peek, and 150 us in-frame abort) cannot run alongside UAC1 EP4 RX without dropping CH1 (NR=500); USB-MIDI hub traffic remains TX-only during audio capture.
```

### 2026-12-22 — Lossless wireless multitrack recording & Wi-Fi rate verification (`FM-1_8915`)

Verified on FM-1 hardware (`wireless-audio` branch, `-DS1_NO_WIFI_OTA=1`, 136 KiB PCM ring, `ofdm54` auto-rate, `wnd=10`, `95 ms` single-seg first-RTO):

```
STA wbench (mss=1360, wnd=6, tcp-kb=4096, RSSI -39 dBm):
  cck11  : TCP  480.9 KB/s | tx 57/267 us | fail=0 err=0
  ofdm12 : TCP  665.1 KB/s | tx 57/267 us | fail=0 err=0
  ofdm24 : TCP  983.3 KB/s | tx 58/276 us | fail=0 err=0
  ofdm54 : TCP 1361.0 KB/s | tx 57/277 us | fail=0 err=0

SoftAP wbench (192.168.4.1, mss=1360, wnd=6, tcp-kb=4096, after TBTT/ERP/PS/RX-drain fixes):
  ofdm12 : TCP  618.7 KB/s | tx 63/960 us | fail=0 err=0
  ofdm24 : TCP  885.3 KB/s | tx 62/974 us | fail=0 err=0
  ofdm54 : TCP  939.7 KB/s | tx 65/967 us | fail=2 err=0

Live s1_debug.py rec --mask 30 --dur 10 (4 stereo tracks, 16 B/fr, RSSI -58 dBm):
  rate=ofdm54 wnd=10 | 704.7/705.6 KB/s | 441344 fr (10.02s) | drops=0
  alnk_max=1639 us | isr_max=54 us | mac_fail=0 | tx_err=0

Live BBS REC deck (4 tracks: 3 ST + 1 MO, 617.4 KB/s):
  Drops: 0 — clean audio output with zero crackle across all stems.
```

### 2026-12-29 — Full-duplex USB Audio Send (`UAC1 ISO OUT`) pass on SMK-37 Elite + HUM-1 (`v0.14.1`)

Verified live on **SMK-37 Elite (`SMK-37 Elite_8915`)** with 4 simultaneous UAC1 inputs, 2 USB-MIDI TX devices, and active UAC1 ISO OUT streaming (`DST = P2`, `SRC = CH3`, `TAP = PRE`) to a second FM-1 running **HUM-1** while connected to Wi-Fi STA (`192.168.86.155`, `RSSI -27 dBm`):

```text
POLL: BULK-EMU   HUB: 4P   CH: 4   STATUS: STREAMING (4 PROBED, 0 SKIPPED)
BUS LOAD: 47%   TXN/S: 3999   ISR: 44..55 us (ovr=0)   WIFI RSSI: -27 dBm
  CH | P | A | Format      | Deliv% | PKT/S | ERR/S | NR/DE/ST/TO       | Peak L/R
  ---+---+---+-------------+--------+-------+-------+-------------------+----------
  1  | 1 | 2 | 44.1K 2x16  |    99% |   999 |     0 | 0/0/0/0           |     0/0
  2  | 2 | 3 | 44.1K 2x16  |   100% |  1000 |     0 | 0/0/0/0           |     0/0
  3  | 3 | 4 | 44.1K 2x16  |   100% |  1000 |     0 | 0/0/0/0           |  9022/9022
  4  | 4 | 5 | 16.0K 1x16  |   100% |  1000 |     0 | 0/0/0/0           |  2273/2273

USB Audio Send (USB TECH + Wi-Fi log):
  CH1 P1: M-VAVE FM-1 (44.1K 2x16, MIDI TX OK A2 EP1)
  CH2 P2+O: HUM-1 FM-1 (44.1K 2x16, MIDI TX OK A3 EP1, UAC OUT EP4 22050Hz 1x16 mps=48)
  CH3 P3+O: Yeti Stereo Mic (44.1K 2x16, UAC OUT EP1 44100Hz 2x16 mps=200)
  CH4 P4: USB Audio (16.0K 1x16)
  TX P2 22.0K 1x16 1000/S E:0 U:0   (HEP3, TX OK P2 A3 EP4 pkts=117 csr=03)
```

Notes: An initial run quarantined both `P2` and `P3` (`csr=03 errs=100`) because the WL82 MUSB host SIE holds ISO TX (`TxPktRdy | FIFONotEmpty`) until the **next 1 ms SOF boundary** — aborting mid-frame at `880 µs` flushed packets before SOF could clock them out. Pre-arming ISO OUT after the post-sweep idle gap and holding `S_FADDR` undisturbed across SOF resolved it completely (`1000 pkt/s`, `E:0 U:0`, `ISR 44..55 us`, `ovr=0`).

## 8. Results log template

Copy per test run and fill it in.

```
Date:
Firmware: sum1 <version> (commit: )
Hub: (model, power splitter / power bank)
Test: A / B / C / D     Mode: BULK-EMU / ISO

Header: HUB: _P   CH: _   STATUS: ______   BUS LOAD: __%   TXN/S: ____

CH | Device         | Port | Format     | Deliv % | PKT/S | ERR/S | TO | Meters move?
1  |                |      |            |         |       |       |    |
2  |                |      |            |         |       |       |    |
3  |                |      |            |         |       |       |    |
4  |                |      |            |         |       |       |    |

Notes:
```
