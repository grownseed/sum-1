# USB Audio Send Compatibility Specification (`UAC1 ISO OUT`)

This guide defines how to make **any** USB audio firmware (such as **HUM-1**, a second M-VAVE FM-1 / SMK-37, an STM32/ESP32/RP2040 pedal, or a custom synth) receive digital audio directly from **SUM-1's USB Audio Send** bus over a USB hub.

> [!NOTE]
> **Implementation status:** Verified **live on hardware** with **SMK-37 Elite (SUM-1 v0.14.1) + FM-1 (HUM-1)** running full-duplex `4× UAC1 IN` + `1× UAC1 OUT` (`22.05 kHz` mono 16-bit, `1000 pkt/s`, `E:0 U:0`) + `2× USB-MIDI OUT` (`ISR 44–55 µs, ovr=0`) — see [TESTING.md](TESTING.md). Host descriptor parsing, mixer TX ring, Bresenham packetizer, persistence, UI/BBS controls, and WL82 builds are also covered by `make test`. The generic device-side handler skeleton in Section 5.3 remains an un-flashed reference template.

---

## 1. Overview & Design Philosophy

**It is just standard USB Audio Class 1.0 (UAC1).** There is no proprietary framing, vendor request, or magic handshake. If your firmware exposes a standard Full-Speed **UAC1 AudioStreaming OUT** interface (Type I, 16-bit signed little-endian PCM), it works with:

- **SUM-1** (`MST EDIT 3/3 SEND` → `DST = P1–P4`)
- **macOS, Windows, Linux, iOS, and Android** (class-compliant, driverless)

### Supported Device Topologies

| Topology | Example | How SUM-1 Treats It |
| --- | --- | --- |
| **Composite IN + OUT + MIDI** | Companion FM-1 / SMK-37 firmware (e.g., HUM-1) | Captures UAC1 IN as `CH1–CH4`, sends MIDI TX, and offers UAC1 OUT as a `SEND DST` target (`USB TECH`: `P<n>+O`) |
| **Composite OUT + MIDI** | Synth or FX box with digital audio return | Sends MIDI TX and offers UAC1 OUT as a `SEND DST` target |
| **Standalone UAC1 OUT-only** | USB DAC, headphone amp, stereo FX box | Enumerated strictly as a `SEND DST` target (`USB TECH`: `OUT: <name>`) without consuming a mixer input channel |

### Automatic Composite Routing Safety

When a device exposes **both** UAC1 IN and UAC1 OUT on the same hub port, SUM-1 automatically protects you from digital feedback loops:

- **Self-Loop Guard (`SRC == DST`):** Sending a channel back to the same port that feeds it forces TX audio to silence and displays `LOOP BLOCKED`.
- **Master Mix-Minus (`SRC == MST`):** Sending Master (`PRE` or `POST`) to a composite device automatically subtracts that port's own input channel from the transmitted mix.

---

## 2. Recommended "Golden Profiles"

Choose one of these three profiles when designing a SUM-1-compatible firmware:

| Profile | Format | `wMaxPacketSize` | Full-Speed Bus Load | Host Endpoint | Best For |
| --- | --- | --- | --- | --- | --- |
| **A — Compact Mono** *(recommended)* | `22,050 Hz` *(preferred)*, `16,000 Hz`, or `32,000 Hz`, 1 ch, 16-bit LE | `46 B` (`22.05 kHz`)<br>`32 B` (`16 kHz`)<br>`64 B` (`32 kHz`) | **< 3.5%–5.5%** | `EP1–EP3` or `EP4` (`<= 64 B` FIFO) | Companion FM-1 / SMK-37 firmwares (e.g., HUM-1), voice/mono FX, tight USB hub budgets |
| **B — Full Stereo** | `44,100 Hz` *(preferred)* or `48,000 Hz`, 2 ch, 16-bit LE | `180 B` (`44.1 kHz`)<br>`192 B` (`48 kHz`) | **~15%** | Host `EP4 TX` (`> 64 B`) | USB DACs, stereo reverbs/loopers, desktop audio interfaces |
| **C — Dual-Alt** *(best of both worlds)* | `Alt 1`: `22,050 Hz` mono 16-bit<br>`Alt 2`: `44,100 Hz` stereo 16-bit | `Alt 1`: `46 B`<br>`Alt 2`: `180 B` | **~3.5%** on SUM-1 | `EP1–EP3` on SUM-1 | Devices plugged into both **SUM-1** and a **DAW / computer** |

- **Why Dual-Alt works:** SUM-1's alt scorer automatically picks `Alt 1` (`22.05 kHz` mono, score `600`) over `Alt 2` (`44.1 kHz` stereo, score `400`), keeping bus load and FIFO pressure tiny while desktop OSes can select `Alt 2` stereo.
- **Host MIDI TX interaction:** On SUM-1, MIDI TX endpoints prefer `EP1–EP3` so `EP4 TX` stays available for `> 64 B` stereo audio OUT. If all four host TX endpoints are already occupied by MIDI devices when a `SEND DST` target is enabled, the colliding MIDI TX endpoint yields to audio OUT (`MIDI HEP<n> YIELD -> TX`).

---

## 3. Exact UAC1 Descriptor Contract

Every constraint below matches SUM-1's portable parser [`src/usb/uac_host_desc.h`](../src/usb/uac_host_desc.h) (`vuh_parse_config()`) verbatim.

### 3.1 Configuration & AudioControl

- **Total length:** `wTotalLength <= 2048` bytes (`s1h_cfg[2048]` host buffer).
- **AudioControl interface:** `bInterfaceClass = 0x01`, `bInterfaceSubClass = 0x01`, `bInterfaceProtocol = 0x00`.
  - SUM-1's parser only records `bInterfaceNumber` from the standard AudioControl interface descriptor, **but macOS, Windows, and Linux require valid `HEADER` (`0x24, 0x01`), `INPUT_TERMINAL` (`0x24, 0x02`), and `OUTPUT_TERMINAL` (`0x24, 0x03`) descriptors.** Always include them (see Section 5).

### 3.2 AudioStreaming OUT Interface

- **Interface class:** `bInterfaceClass = 0x01`, `bInterfaceSubClass = 0x02`, `bInterfaceProtocol = 0x00`.
- **`Alt 0` (required):** Zero-bandwidth idle setting with `bNumEndpoints = 0`.
- **`Alt >= 1` (active streaming):** Must include:
  1. **`CS_INTERFACE` `AS_GENERAL`** (`bDescriptorType = 0x24`, `bDescriptorSubtype = 0x01`, length `>= 7`):
     - `wFormatTag = 0x0001` (PCM). Non-PCM alt settings are rejected.
  2. **`CS_INTERFACE` `FORMAT_TYPE`** (`0x24`, `0x02`, `bFormatType = 0x01` Type I, length `>= 11`):
     - `bNrChannels`: `1` (mono) or `2` (stereo).
     - `bSubframeSize`: **`2`** (**16-bit LE PCM only** — 24-bit OUT alt settings are rejected).
     - `bBitResolution`: `16`.
     - Sample rate table (`bSamFreqType = 0` continuous `[lo, hi]`, or `>= 1` discrete 3-byte LE entries): at least one rate in **`[8000..48000]` Hz**.
  3. **Standard Isochronous OUT Endpoint** (`bDescriptorType = 0x05`, length `>= 7`; use 9 bytes for UAC1):
     - `bEndpointAddress`: `0x01..0x0F` (direction bit `7` must be `0`, reserved bits `6:4` must be `0`).
     - `bmAttributes`: transfer type bits `1:0 == 01` (**Isochronous**); usage bits `5:4 == 00` (**Data**). Synchronization bits `3:2` may be Asynchronous (`01`), Adaptive (`10`), or Synchronous (`11`).
       - Explicit **feedback ISO IN endpoints** (usage bits `5:4 == 01`) are safely ignored by SUM-1 — **do not stall or block waiting for feedback polls.**
     - `wMaxPacketSize`: in `[4..256]` bytes and `>= floor(rate / 1000) * channels * 2`.
       - **Always add `+1` frame headroom for fractional rates** so the Bresenham packet fits:
         - `22,050 Hz` mono → `46 B` (23 frames × 2 B)
         - `44,100 Hz` stereo → `180 B` (45 frames × 4 B)
     - `bInterval`: `1` (1 ms Full-Speed SOF).
  4. **Optional `CS_ENDPOINT` `EP_GENERAL`** (`bDescriptorType = 0x25`, `bDescriptorSubtype = 0x01`, length `>= 4`):
     - `bmAttributes` bit `0` = `1` if your endpoint supports `SET_CUR` Sampling Frequency Control.

### 3.3 Sample Rate & Alt-Setting Selection Rules

SUM-1 picks the sample rate inside each alt setting using `vuh_pick_out_sample_rate()`:

- **Mono (`bNrChannels == 1`):** `22,050 > 16,000 > 32,000 > 44,100 > 48,000` Hz, otherwise closest to `22,050 Hz` in `[8000..48000]`.
- **Stereo (`bNrChannels == 2`):** `44,100 > 48,000 > 22,050 > 16,000` Hz, otherwise closest to `44,100 Hz` in `[8000..48000]`.

SUM-1 ranks all valid OUT alt settings using `vuh_score_uac_out_alt()` (highest score wins):

| Category | Condition | Base Score | Rate Bonus |
| --- | --- | --- | --- |
| **Compact Mono** | `ch == 1` and `ceil(rate / 1000) * 2 <= 64 B/ms` | `500` | `+100` (`22,050`), `+90` (`16,000`), `+80` (`32,000`), `+50` (other) |
| **Stereo** | `ch == 2` | `300` | `+100` (`44,100`), `+80` (`48,000`), `+50` (other) |
| **Non-Compact Mono** | `ch == 1` and `ceil(rate / 1000) * 2 > 64 B/ms` (e.g., 44.1 / 48 kHz mono) | `250` | `+100` (`44,100`), `+80` (`48,000`), `+40` (other) |

> [!TIP]
> Notice that a single discrete rate of `22,050 Hz` mono scores **600**, beating `44,100 Hz` stereo (**400**) and `44,100 Hz` mono (**350**).

---

## 4. Runtime Control & Streaming Protocol

Values below match [`src/platform/wl82/s1_usb_host.h`](../src/platform/wl82/s1_usb_host.h) and [`src/mix/s1_mixer.c`](../src/mix/s1_mixer.c).

### 4.1 Enumeration & Control Transfers (`EP0`)

1. **Idle on connect:** SUM-1 enumerates and records your UAC1 OUT target, leaving the AudioStreaming OUT interface at **`Alt 0`** until `SEND DST` selects that port.
2. **Activation (`DST` set to your port):**
   - `SET_INTERFACE`: `bmRequestType = 0x01`, `bRequest = 11 (0x0B)`, `wValue = alt`, `wIndex = iface`, `wLength = 0`.
     - Timeout is **`25 ms`** while other USB channels are actively streaming (`200 ms` when idle). Respond promptly.
     - If `SET_INTERFACE` fails, SUM-1 immediately quarantines the OUT target (`TX SET_IF P<n> ERR <rc>`).
   - `SET_CUR` sample rate *(sent if `EP_GENERAL` sets bit 0, OR if the selected alt setting lists `> 1` discrete rate)*:
     - `bmRequestType = 0x22`, `bRequest = 0x01`, `wValue = 0x0100` (`SAMPLING_FREQ_CONTROL`), `wIndex = ep` (no `0x80` bit), `wLength = 3`.
     - Payload: 3-byte little-endian Hz (e.g., `22,050` = `{ 0x22, 0x56, 0x00 }`, `44,100` = `{ 0x44, 0xAC, 0x00 }`).
     - A failure on `SET_CUR` is non-fatal (ignored by SUM-1), though single-rate devices that do not support `SET_CUR` should leave `EP_GENERAL` bit 0 cleared (`0x00`) and advertise 1 discrete rate.
3. **Deactivation (`DST = OFF` or switched to another port):**
   - `SET_INTERFACE`: `bmRequestType = 0x01`, `bRequest = 11`, `wValue = 0`, `wIndex = iface`, `wLength = 0`.
   - Your firmware must ACK cleanly without stalling `EP0`, silence playback, and reset/flush its RX ring.

### 4.2 Isochronous Packet Pacing & Format

- **Payload format:** Signed 16-bit little-endian PCM (interleaved `L, R` for stereo).
- **Cadence:** 1 packet per 1 ms Full-Speed SOF (issued after SUM-1's `EP4 RX` sweep, before MIDI TX and hub polling).
- **Exact Bresenham frame counts** (`s1_mixer_pop_send_pcm()`):

| Sample Rate | Channels | Per-1 ms Packet Pattern | Exact Sum |
| --- | --- | --- | --- |
| `22,050 Hz` | Mono (1) | 19× `44 B` (22 frames) + 1× `46 B` (23 frames) | `882 B` / `20 ms` (441 frames) |
| `16,000 Hz` | Mono (1) | `32 B` (16 frames) every 1 ms | `32 B` / `1 ms` |
| `32,000 Hz` | Mono (1) | `64 B` (32 frames) every 1 ms | `64 B` / `1 ms` |
| `44,100 Hz` | Stereo (2) | 9× `176 B` (44 frames) + 1× `180 B` (45 frames) | `1,764 B` / `10 ms` (441 frames) |
| `48,000 Hz` | Stereo (2) | `192 B` (48 frames) every 1 ms | `192 B` / `1 ms` |

- **Priming:** SUM-1 pre-buffers `clamp(tx_rate / 100, 128, 512)` frames (~10 ms) in its internal `1024`-frame TX ring (`s_send_ring`), sending valid zero-PCM packets until primed.
- **Level curve:** `SEND LVL` (`0..255`, default `200`) applies a quadratic taper (`gain_q15 = (lvl * lvl * 819) >> 10`).

### 4.3 Clocking, Drift Recovery & Error Tolerance

- **Clock domain:** Host-paced to SUM-1's 1 ms SOF; SUM-1's internal `44.1 kHz → tx_rate` resampler already servos to keep its own TX ring at ~10 ms fill (`±0.78%` pull).
- **Recommended device-side RX buffer:** Keep a **10–20 ms** lock-free SPSC ring buffer (e.g., `512` frames @ `22.05 kHz`, primed to `~256` frames ≈ 11.6 ms) and use a gentle proportional read-step servo or occasional single-sample slip to absorb crystal drift between your device's DAC clock and SUM-1's SOF.
- **Error quarantine:** SUM-1 tolerates transient packet errors (timeout / EOF1 abort / error CSR) by flushing the host FIFO and retrying next SOF. It only quarantines an OUT target after **100 consecutive TX errors** (`ao->disabled = 1`).

---

## 5. Copy-Pasteable C Reference Templates

Both descriptor arrays below are **verified verbatim against `vuh_parse_config()`** (including exact `wTotalLength` and AC `HEADER` lengths) and include full AudioControl / MIDI class-specific descriptors for desktop OS compatibility.

### 5.1 Template 1 — Dual-Alt Composite (`UAC1 IN` + `UAC1 OUT` Dual-Alt + `MIDI OUT`)

Ideal for companion FM-1 / SMK-37 firmwares (such as **HUM-1**): exposes `44.1 kHz` stereo capture (`EP 0x81`), Dual-Alt audio return (`Alt 1`: `22.05 kHz` mono `46 B`, `Alt 2`: `44.1 kHz` stereo `180 B` on `EP 0x02`), and Bulk MIDI OUT (`EP 0x03`).

```c
/* Dual-Alt composite UAC1 IN + UAC1 OUT + USB-MIDI 1.0 OUT configuration descriptor.
 * wTotalLength = 263 (0x0107), bNumInterfaces = 4.
 * Tested with vuh_parse_config(): selects IN=44.1kHz ST (EP1), OUT=Alt1 22.05kHz mono (EP2, mps=46), MIDI OUT (EP3). */
static const uint8_t uac_composite_dual_alt_cfg[] = {
    /* Configuration Descriptor (9 B) */
    9, 0x02, 0x07, 0x01, 4, 1, 0, 0x80, 50,

    /* --- IF 0: AudioControl (9 + 53 = 62 B) --- */
    9, 0x04, 0, 0, 0, 0x01, 0x01, 0x00, 0,
    /* CS_INTERFACE: HEADER v1.00 (11 B), wTotalLength = 53 (0x0035), interfaces {1, 2, 3} */
    11, 0x24, 0x01, 0x00, 0x01, 0x35, 0x00, 3, 1, 2, 3,
    /* INPUT_TERMINAL ID=1: USB Streaming (0x0101), 2 ch L+R (12 B) -> feeds OUT */
    12, 0x24, 0x02, 1, 0x01, 0x01, 0, 2, 0x03, 0x00, 0, 0,
    /* OUTPUT_TERMINAL ID=2: Speaker (0x0301), source=1 (9 B) */
    9,  0x24, 0x03, 2, 0x01, 0x03, 0, 1, 0,
    /* INPUT_TERMINAL ID=3: Microphone (0x0201), 2 ch L+R (12 B) -> feeds IN */
    12, 0x24, 0x02, 3, 0x01, 0x02, 0, 2, 0x03, 0x00, 0, 0,
    /* OUTPUT_TERMINAL ID=4: USB Streaming (0x0101), source=3 (9 B) */
    9,  0x24, 0x03, 4, 0x01, 0x01, 0, 3, 0,

    /* --- IF 1: AudioStreaming IN (9 + 43 = 52 B) --- */
    /* Alt 0: zero-bandwidth idle */
    9, 0x04, 1, 0, 0, 0x01, 0x02, 0x00, 0,
    /* Alt 1: 44.1 kHz, 2 ch, 16-bit LE PCM, EP 0x81 (mps=180) */
    9,  0x04, 1, 1, 1, 0x01, 0x02, 0x00, 0,
    7,  0x24, 0x01, 4, 1, 0x01, 0x00,                      /* AS_GENERAL: link=4, PCM */
    11, 0x24, 0x02, 0x01, 2, 2, 16, 1, 0x44, 0xAC, 0x00,   /* FORMAT_TYPE I: 44100 Hz */
    9,  0x05, 0x81, 0x05, 0xB4, 0x00, 1, 0, 0,             /* ISO IN async data, mps=180 */
    7,  0x25, 0x01, 0x01, 0, 0, 0,                         /* EP_GENERAL: Sampling Freq Ctrl */

    /* --- IF 2: AudioStreaming OUT, Dual-Alt (9 + 43 + 43 = 95 B) --- */
    /* Alt 0: zero-bandwidth idle */
    9, 0x04, 2, 0, 0, 0x01, 0x02, 0x00, 0,
    /* Alt 1: 22.05 kHz, 1 ch, 16-bit LE PCM, EP 0x02 (mps=46) -- chosen by SUM-1 */
    9,  0x04, 2, 1, 1, 0x01, 0x02, 0x00, 0,
    7,  0x24, 0x01, 1, 1, 0x01, 0x00,                      /* AS_GENERAL: link=1, PCM */
    11, 0x24, 0x02, 0x01, 1, 2, 16, 1, 0x22, 0x56, 0x00,   /* FORMAT_TYPE I: 22050 Hz */
    9,  0x05, 0x02, 0x09, 46, 0x00, 1, 0, 0,               /* ISO OUT adaptive data, mps=46 */
    7,  0x25, 0x01, 0x01, 0, 0, 0,                         /* EP_GENERAL: Sampling Freq Ctrl */
    /* Alt 2: 44.1 kHz, 2 ch, 16-bit LE PCM, EP 0x02 (mps=180) -- for desktop DAWs */
    9,  0x04, 2, 2, 1, 0x01, 0x02, 0x00, 0,
    7,  0x24, 0x01, 1, 1, 0x01, 0x00,                      /* AS_GENERAL: link=1, PCM */
    11, 0x24, 0x02, 0x01, 2, 2, 16, 1, 0x44, 0xAC, 0x00,   /* FORMAT_TYPE I: 44100 Hz */
    9,  0x05, 0x02, 0x09, 0xB4, 0x00, 1, 0, 0,             /* ISO OUT adaptive data, mps=180 */
    7,  0x25, 0x01, 0x01, 0, 0, 0,                         /* EP_GENERAL: Sampling Freq Ctrl */

    /* --- IF 3: MIDI Streaming OUT (9 + 36 = 45 B) --- */
    9, 0x04, 3, 0, 1, 0x01, 0x03, 0x00, 0,
    7, 0x24, 0x01, 0x00, 0x01, 0x16, 0x00,                 /* MS_HEADER v1.00, wTotalLength=22 */
    6, 0x24, 0x02, 0x01, 1, 0,                             /* MIDI_IN_JACK Embedded ID=1 */
    9, 0x24, 0x03, 0x02, 2, 1, 1, 1, 0,                    /* MIDI_OUT_JACK External ID=2 <- 1 */
    9, 0x05, 0x03, 0x02, 64, 0, 0, 0, 0,                   /* Bulk OUT EP 0x03, mps=64 */
    5, 0x25, 0x01, 1, 1,                                   /* MS_GENERAL: 1 jack, ID=1 */
};
```

### 5.2 Template 2 — Standalone UAC1 OUT-Only (`44.1 kHz` Stereo)

For a simple USB DAC, headphone amp, or stereo FX return box. To convert this into compact `22.05 kHz` mono, change `FORMAT_TYPE` to `ch=1, rate={0x22, 0x56, 0x00}` and `wMaxPacketSize` to `46, 0x00`.

```c
/* Standalone UAC1 AudioStreaming OUT-only configuration descriptor.
 * wTotalLength = 100 (0x0064), bNumInterfaces = 2. */
static const uint8_t uac_out_only_cfg[] = {
    /* Configuration Descriptor (9 B) */
    9, 0x02, 0x64, 0x00, 2, 1, 0, 0x80, 50,

    /* --- IF 0: AudioControl (9 + 30 = 39 B) --- */
    9,  0x04, 0, 0, 0, 0x01, 0x01, 0x00, 0,
    9,  0x24, 0x01, 0x00, 0x01, 0x1E, 0x00, 1, 1,          /* HEADER v1.00, wTotalLength=30, IF 1 */
    12, 0x24, 0x02, 1, 0x01, 0x01, 0, 2, 0x03, 0x00, 0, 0, /* INPUT_TERMINAL ID=1: USB Streaming */
    9,  0x24, 0x03, 2, 0x01, 0x03, 0, 1, 0,                /* OUTPUT_TERMINAL ID=2: Speaker */

    /* --- IF 1: AudioStreaming OUT (9 + 43 = 52 B) --- */
    9,  0x04, 1, 0, 0, 0x01, 0x02, 0x00, 0,                /* Alt 0: zero-bandwidth idle */
    9,  0x04, 1, 1, 1, 0x01, 0x02, 0x00, 0,                /* Alt 1: active */
    7,  0x24, 0x01, 1, 1, 0x01, 0x00,                      /* AS_GENERAL: link=1, PCM */
    11, 0x24, 0x02, 0x01, 2, 2, 16, 1, 0x44, 0xAC, 0x00,   /* FORMAT_TYPE I: 44100 Hz, 2 ch, 16-bit */
    9,  0x05, 0x01, 0x09, 0xB4, 0x00, 1, 0, 0,             /* ISO OUT adaptive data, mps=180 */
    7,  0x25, 0x01, 0x01, 0, 0, 0,                         /* EP_GENERAL: Sampling Freq Ctrl */
};
```

### 5.3 Template 3 — Device-Side Handler Skeleton (`EP0` + ISO OUT RX Ring)

Reference skeleton (not yet live-flashed on WL82 hardware). Adapt endpoint setup and callbacks to your USB device stack (`felucca-bsp`, TinyUSB, CherryUSB, etc.):

```c
#define RX_RING_FRAMES 512u /* ~23 ms @ 22.05 kHz, ~11.6 ms @ 44.1 kHz */
#define RX_RING_MASK   (RX_RING_FRAMES - 1u)

typedef struct {
    volatile uint32_t w, r;
    volatile uint32_t rate_hz;
    volatile uint8_t  alt;      /* 0 = idle, 1 = mono 22.05k, 2 = stereo 44.1k */
    volatile uint8_t  channels; /* 1 or 2 */
    int16_t           l[RX_RING_FRAMES];
    int16_t           r_ch[RX_RING_FRAMES];
} uac_out_rx_t;

static uac_out_rx_t g_uac_rx;

/* EP0: handle standard SET_INTERFACE (bmReqType=0x01, bReq=0x0B) on AS OUT iface */
bool on_set_interface(uint8_t iface, uint8_t alt) {
    if (iface != UAC_OUT_IFACE) return false;
    g_uac_rx.alt = 0u;
    g_uac_rx.w = 0u;
    g_uac_rx.r = 0u;
    if (alt == 0u) {
        /* Disable/flush ISO OUT endpoint, silence output */
        return true;
    }
    if (alt == 1u) {
        g_uac_rx.channels = 1u;
        g_uac_rx.rate_hz  = 22050u;
        g_uac_rx.alt      = 1u;
        /* Arm ISO OUT RX endpoint (mps=46) */
        return true;
    }
    if (alt == 2u) {
        g_uac_rx.channels = 2u;
        g_uac_rx.rate_hz  = 44100u;
        g_uac_rx.alt      = 2u;
        /* Arm ISO OUT RX endpoint (mps=180) */
        return true;
    }
    return false;
}

/* EP0: handle UAC1 SET_CUR SAMPLING_FREQ_CONTROL (bmReqType=0x22, bReq=0x01, wValue=0x0100) */
bool on_uac_set_cur_rate(uint8_t ep, const uint8_t data[3]) {
    if ((ep & 0x7Fu) != UAC_OUT_EP) return false;
    uint32_t hz = (uint32_t)data[0] | ((uint32_t)data[1] << 8) | ((uint32_t)data[2] << 16);
    if (hz < 8000u || hz > 48000u) return false;
    g_uac_rx.rate_hz = hz;
    return true;
}

/* USB ISO OUT RX ISR callback: unpack signed 16-bit LE PCM into SPSC ring */
void on_uac_iso_out_rx(const uint8_t *pkt, uint32_t len) {
    if (g_uac_rx.alt == 0u) return;
    uint8_t  ch  = (g_uac_rx.channels == 1u) ? 1u : 2u;
    uint32_t fb  = (uint32_t)ch * 2u;
    uint32_t nf  = len / fb;
    uint32_t w   = g_uac_rx.w;
    uint32_t r   = g_uac_rx.r;
    for (uint32_t i = 0u; i < nf; i++) {
        if ((uint32_t)(w - r) >= (RX_RING_FRAMES - 1u)) break; /* drop on overrun */
        const uint8_t *p = pkt + i * fb;
        int16_t sl = (int16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
        int16_t sr = (ch == 2u)
                         ? (int16_t)((uint16_t)p[2] | ((uint16_t)p[3] << 8))
                         : sl;
        uint32_t idx = w & RX_RING_MASK;
        g_uac_rx.l[idx]    = sl;
        g_uac_rx.r_ch[idx] = sr;
        w++;
    }
    g_uac_rx.w = w;
}
```

> [!TIP]
> **WL82 / `felucca-bsp` endpoint-allocation tip:** On M-VAVE FM-1 / SMK-37 device firmware, place compact mono OUT (`<= 64 B/ms`, e.g. `22.05 kHz` mono `mps = 46`) on a `64 B` RX endpoint (**`EP1–EP3`**) so **`EP4`** stays free for `44.1 kHz` stereo TX (`180 B`) back up to SUM-1.

---

## 6. Verification Checklist

### 6.1 Host-Side Descriptor Validation (10 seconds)

Compile a quick test against SUM-1's exact parser ([`src/usb/uac_host_desc.h`](../src/usb/uac_host_desc.h)):

```c
#include <assert.h>
#include "usb/uac_host_desc.h"

vuh_dev_t d;
assert(vuh_parse_config(my_cfg_desc, sizeof(my_cfg_desc), &d) == 1);
assert(d.uac_out_found == 1u);
/* Check d.uac_out_alt, d.uac_out_ep, d.uac_out_rate, d.uac_out_channels, d.uac_out_mps */
```

Build with: `cc -std=c11 -Isrc check_desc.c -o check_desc && ./check_desc`.

### 6.2 On-Hardware Check with SUM-1 (30 seconds)

1. Plug your device into a powered USB hub connected to SUM-1 (via the power/data splitter).
2. Press **`GLO` twice** to open **`USB TECH`**:
   - Composite device: port shows `C<n> P<p>+O`.
   - OUT-only device: port shows `C<n> OUT: <name>`.
3. Open **`MST EDIT 3/3 SEND`** (press `EDIT` from Master scope until `3/3 SEND`):
   - Set `DST` to your hub port (`P1–P4`).
   - Set `SRC` to an active channel or `MST`, `TAP` to `PRE` or `POST`, `LVL` to ~`200`.
4. Return to **`USB TECH`** and confirm the TX row reads:
   - `TX P<n> 22.0K 1x16 1000/S E:0 U:0` *(or your selected rate/channels)* with `E:0` (zero USB TX errors) and `U:0` (zero ring underruns).
5. **Composite safety check:** Set `SRC` to the same channel as `DST` and confirm `LOOP BLOCKED` appears and output stays silent. Then set `SRC = MST` and verify your device's own input does not echo back.
6. **Clean idle check:** Set `DST = OFF` and confirm your device receives `SET_INTERFACE(iface, 0)`, mutes cleanly, and keeps `EP0` responsive if re-enabled.

### 6.3 Desktop OS Check

- **Linux:** `lsusb -v -d <vid>:<pid>` (verify zero descriptor warnings) and `aplay -l` (device appears as a PCM playback card).
- **macOS:** *Audio MIDI Setup* shows the output stream at your advertised rate(s) and channels.
- **Windows:** *Device Manager → Sound, video and game controllers* loads `usbaudio.sys` with no Code 10 error.
