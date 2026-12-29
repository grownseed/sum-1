/* SPDX-License-Identifier: MPL-2.0
 * SUM-1 bare-metal M-VAVE FM-1 target: 4-channel standalone USB Audio Mixer
 * with CS4344 3.5 mm DAC output, per-channel/master FX, top-bar
 * connectivity icons & GLO settings screen, and bare-metal Wi-Fi debug/OTA.
 *
 * USB Dual-Role (AUTO default):
 *   - Boots with a brief 1.5 s PC Device check (M-UPGRADE over USB-MIDI works immediately).
 *   - Automatically enters USB Host mode and enumerates up to 4 UAC1 audio devices
 *     behind a self-powered USB hub using SOF-paced BULK-EMU polling.
 *   - While idle in Host mode, periodically probes for a PC host (USB DRP) so
 *     plugging into a PC automatically falls back to USB Device mode for reflashing.
 */
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdarg.h>
#include <stdio.h>
#include "s1_board_cfg.h"

/* ---- felucca-bsp compile-time configuration ---- */
#define HALF_FRAMES              256u
#define S1_AUDIO_HALF_WORDS      (HALF_FRAMES * 2u)
#define FELUCCA_USB_MANUFACTURER "SUM-1"
#define FELUCCA_OTA              1
#define FELUCCA_SX_IN            2048u
#define SXQ                      128u
#define FELUCCA_CDC              0
#define FELUCCA_NCM              1
#define FELUCCA_NCM_TX_MAX       1518u
#define FELUCCA_UAC              0
#define FELUCCA_UAC_OUT          0
#define FELUCCA_USB_HOST         0
#ifndef FM1_CPU1
#define FM1_CPU1                 1
#endif
#ifndef FM1_CPU1_FALLBACK
#define FM1_CPU1_FALLBACK        1
#endif
#ifndef FM1_CPU1_USTACK_BYTES
#define FM1_CPU1_USTACK_BYTES    3072
#endif
#define FM1_T5_PERIOD            300u   /* 6 MHz / 300 = 20 kHz (50 us USB poll; input scan stays /2 = 10 kHz) */
#define RING_PUBLISH()           __asm__ volatile("" ::: "memory")

/* Raw USB-MIDI RX ring fed from TIMER5 usb_poll() ISR -> drained in main loop */
#define S1_MIDI_RX_RING_N 256u
static volatile uint32_t g_midi_rx_ring[S1_MIDI_RX_RING_N];
static volatile uint32_t g_midi_rx_w, g_midi_rx_r;

static void s1_midi_rx_pkt(uint32_t pkt) {
    if ((uint32_t)(g_midi_rx_w - g_midi_rx_r) < S1_MIDI_RX_RING_N) {
        g_midi_rx_ring[g_midi_rx_w & (S1_MIDI_RX_RING_N - 1u)] = pkt;
        RING_PUBLISH();
        g_midi_rx_w++;
    }
}
#define FELUCCA_MIDI_IN_RAW s1_midi_rx_pkt

static volatile uint32_t fm1_ms;
static uint32_t g_flash_jedec;

#include "fm1_time.h"
#include "fm1_sys.h"
#include "fm1_gpio.h"
#include "fm1_irq.h"
#include "fm1_guard.h"
#include "fm1_timer.h"
#include "fm1_lcd.h"
#include "fm1_audio.h"
#include "fm1_flash.h"
#include "fm1_clock.h"
#include "fm1_cpu1.h"
#include "fm1_ble.h"
#include "fm1_wifi.h"
#include "libc.c"
#include "usb.c"
#include "ota.c"

#define FM1B_WIFI_AP 1
#include "wifi/fm1_wifi_wlc.h"
#include "wifi/wifi_crypto.c"
#include "wifi/wifi_sta.c"
#include "wifi/wifi_ap.c"
#include "wifi/wifi_ap_dhcp.c"
#include "wifi/wifi_ip.c"

#include "../../core/s1_proto.h"
#include "../../mix/s1_mixer.h"
#include "../../midi/s1_midi_ctrl.h"
#include "../../midi/s1_midi_in.h"
#include "../../store/s1_store.h"
#include "../../ui/s1_text.h"
#include "../../ui/s1_splash.h"
#include "../../ui/s1_ui.h"
#include "../../debug/s1_diag.h"
#include "../../debug/s1_rpc.h"
#include "../../net/s1_mini_tcp.h"
#include "../../net/s1_usb_ncm.h"
#include "s1_board_io.h"

s1_mixer_t       g_s1_mixer;
static s1_ui_t   g_s1_ui;
static s1_diag_t g_s1_diag;
static s1_rpc_t  g_s1_rpc;
static s1_store_t g_s1_store;
#ifndef S1_NO_WIFI_OTA
static uint8_t   g_ota_sec_buf[S1_OTA_SECTOR_SIZE] __attribute__((aligned(4)));
#endif
static int32_t   g_alnk_buf[2u * S1_AUDIO_HALF_WORDS] __attribute__((aligned(16)));

static void s1_on_usb_ch_added(uint8_t ch, uint64_t dev_id);
static void s1_on_usb_ch_removing(uint8_t ch, uint64_t dev_id);
static void s1_on_usb_ch_removed(void);
static void s1_on_usb_midi_added(uint8_t port_idx, uint64_t dev_id, const char *name);
static void s1_on_usb_midi_removing(uint8_t port_idx, uint64_t dev_id);

#include "s1_usb_host.h"

#ifndef S1_VERSION
#define S1_VERSION "0.4.0"
#endif

extern uint32_t _data_start[], _data_end[], _data_load[], _bss_start[], _bss_end[];
extern uint32_t _rt_start[], _rt_end[], _rt_load[];

static volatile struct {
    uint32_t magic;
    uint32_t pending;
    uint32_t failed;
} g_boot_guard __attribute__((section(".noinit")));

static uint8_t  g_flash_ok;
static uint8_t  g_boots_ok;
static bool     g_display_ready;
static bool     g_top_locked;
#define S1_TFT_BAND_H 20u
#define S1_TFT_BANDS  (S1_FB_H / S1_TFT_BAND_H)
static uint16_t g_fb_band[S1_FB_W * S1_TFT_BAND_H] __attribute__((aligned(4)));

static s1_deferred_act_t g_defer_act;
static uint32_t          g_defer_at_ms;
static uint32_t          g_quiet_arm_ms;
static uint16_t          g_hw_dirty_mask;
static uint8_t           g_diag_dirty;

#include "s1_ble_fm1.h"
#include "s1_wifi_fm1.h"

/* ---------------- USB CDC-NCM + WebMIDI + Unified BBS Protocol Bridge ---------------- */
static s1_usb_ncm_t g_s1_ncm;

typedef enum {
    S1_BBS_SRC_WIFI = 0,
    S1_BBS_SRC_NCM  = 1,
    S1_BBS_SRC_MIDI = 2,
    S1_BBS_SRC_BLE  = 3
} s1_bbs_src_t;

typedef struct {
    uint8_t  buf[256];
    uint16_t len;
    uint8_t  in;
} s1_sx_rx_t;

static uint16_t g_wifi_sync_mask[S1_MINI_TCP_MAX_CONNS];
static uint16_t g_ncm_sync_mask[S1_USB_NCM_MAX_CONNS];
static uint16_t g_midi_sync_mask;
static uint16_t g_ble_sync_mask;
static uint16_t g_bbs_meter_seq;
static uint32_t g_last_ble_meters_ms;
static uint8_t  g_ble_boot_started;
static uint8_t  g_midi_bbs_active;
static uint8_t  g_ble_bbs_active;
static s1_midi_in_t g_midi_in;
static s1_sx_rx_t g_usb_sx_rx;
static s1_sx_rx_t g_ble_sx_rx;

typedef struct {
    uint8_t      active[S1_MAX_CH];
    uint8_t      level[S1_MAX_CH];
    int8_t       pan[S1_MAX_CH];
    uint8_t      mute[S1_MAX_CH];
    uint8_t      solo[S1_MAX_CH];
    uint8_t      fx_bypass[S1_MAX_CH];
    int8_t       pre_db[S1_MAX_CH];
    uint8_t      in_mode[S1_MAX_CH];
    uint8_t      phase_inv[S1_MAX_CH];
    uint8_t      low_cut[S1_MAX_CH];
    s1_voc_cfg_t voc[S1_MAX_CH];
    s1_eq_cfg_t  ch_eq[S1_MAX_CH];
    uint8_t      ch_fx[S1_MAX_CH][S1_FX_COUNT][S1_FX_PARAMS];
    uint8_t      master_vol;
    uint8_t      master_trim;
    int8_t       master_pan;
    uint8_t      master_mute;
    uint8_t      dac_enabled;
    uint8_t      master_mono;
    uint8_t      master_lim;
    uint8_t      master_fx_bypass;
    uint8_t      master_fade_out;
    uint8_t      song_root;
    uint8_t      song_scale;
    s1_eq_cfg_t  master_eq;
    s1_duck_cfg_t duck;
    uint16_t     bpm;
    uint8_t      bpm_running;
    uint8_t      master_fx[S1_FX_MASTER_COUNT][S1_FX_PARAMS];
    uint8_t      usb_role;
    uint8_t      poll_mode;
    uint8_t      wifi_mode;
    uint8_t             midi_clk_on;
    uint8_t             ble_enabled;
    uint8_t             save_dirty;
    s1_midi_ctrl_t      midi;
    s1_midi_port_info_t midi_ports[S1_MIDI_PORTS];
    s1_send_cfg_t       send;
    uint8_t             send_loop_blocked;
    uint8_t             send_mix_minus;
    uint8_t             send_active;
    uint8_t             send_quarantined;
    s1_audio_out_info_t audio_out[S1_MAX_CH];
} s1_bbs_shadow_t;

static s1_bbs_shadow_t g_bbs_shadow;

static void s1_fill_sys_status(s1_sys_status_t *sys);
static int  s1_commit_store(uint32_t now_ms);

static bool s1_ncm_eth_tx(void *ctx, const uint8_t *eth, uint32_t len) {
    (void)ctx;
    if (s1h_active() || !usb_ncm_ready() || len > FELUCCA_NCM_TX_MAX) return false;
    uint32_t t0 = fm1_ms;
    uint8_t *dst = usb_ncm_tx_frame();
    while (!dst && (uint32_t)(fm1_ms - t0) < 5u) {
        fm1_wdt_feed();
        dst = usb_ncm_tx_frame();
    }
    if (!dst) return false;
    memcpy(dst, eth, len);
    return usb_ncm_tx_send(len) != 0;
}

static void s1_ncm_on_datagram(void *ctx, const uint8_t *eth, uint32_t len) {
    (void)ctx;
    s1_usb_ncm_rx_eth(&g_s1_ncm, eth, len, fm1_ms);
}

static void s1_usb_ncm_service(void) {
    if (s1h_active() || !g_s1_ncm.running || !usb_ncm_ready()) return;
    for (uint32_t i = 0; i < 4u; i++) {
        const uint8_t *ntb = NULL;
        uint32_t n = usb_ncm_rx(&ntb);
        if (!n) break;
        (void)ncm_ntb_each(ntb, n, s1_ncm_on_datagram, NULL);
        usb_ncm_rx_done();
    }
    s1_usb_ncm_poll(&g_s1_ncm, fm1_ms);
}

static uint16_t s1_usb_midi_tx_free_pkts(void) {
    return (uint16_t)(SXQ - (uint32_t)(so_w - so_r));
}

static bool s1_usb_midi_send_raw(const uint8_t *raw, size_t raw_len) {
    if (s1h_active() || !usb.config || usb.suspended || usb.ota_req || !usb_midi_out_ready() || sx_busy) {
        return false;
    }
    uint8_t sx[160];
    size_t sx_len = s1_sysex_encode(raw, raw_len, sx, sizeof(sx));
    if (sx_len == 0u) return false;
    uint32_t need = (uint32_t)((sx_len + 2u) / 3u);
    if ((uint32_t)(SXQ - (so_w - so_r)) < need) return false;

    sx_busy = 1u;
    size_t i = 0u;
    while (i < sx_len) {
        size_t rem = sx_len - i;
        uint8_t b0 = sx[i];
        uint8_t b1 = (rem > 1u) ? sx[i + 1u] : 0u;
        uint8_t b2 = (rem > 2u) ? sx[i + 2u] : 0u;
        uint8_t cin;
        if (rem > 3u)      { cin = 0x04u; i += 3u; }
        else if (rem == 3u){ cin = 0x07u; i += 3u; }
        else if (rem == 2u){ cin = 0x06u; i += 2u; }
        else               { cin = 0x05u; i += 1u; }
        sx_out_q[so_w % SXQ] = (uint32_t)cin | ((uint32_t)b0 << 8) |
                               ((uint32_t)b1 << 16) | ((uint32_t)b2 << 24);
        RING_PUBLISH();
        so_w++;
    }
    sx_busy = 0u;
    return true;
}

static bool s1_usb_midi_send_ump(uint32_t ump) {
    if (s1h_active() || !usb.config || usb.suspended || usb.ota_req || !usb_midi_out_ready() || sx_busy) {
        return false;
    }
    uint8_t cin = (uint8_t)(ump & 0x0Fu);
    if (cin < 0x08u && cin != 0x02u && cin != 0x03u && cin != 0x05u) return false;
    if ((uint32_t)(SXQ - (so_w - so_r)) == 0u) return false;
    sx_busy = 1u;
    sx_out_q[so_w % SXQ] = ump & ~0xF0u;
    RING_PUBLISH();
    so_w++;
    sx_busy = 0u;
    return true;
}

static bool s1_usb_midi_send_rt(uint8_t rt_byte) {
    if (rt_byte < 0xF8u) return false;
    return s1_usb_midi_send_ump(0x0Fu | ((uint32_t)rt_byte << 8));
}

static bool s1_ble_send_raw(const uint8_t *raw, size_t raw_len) {
    if (!s1_ble_is_connected()) return false;
    uint8_t sx[160];
    size_t sx_len = s1_sysex_encode(raw, raw_len, sx, sizeof(sx));
    if (sx_len == 0u) return false;
    return s1_ble_midi_send(sx, sx_len);
}

static bool s1_bbs_has_clients(void) {
    if (s1_mini_tcp_ws_client_count(&g_s1w.tcp) > 0u) return true;
    if (!s1h_active() && usb_ncm_ready() && s1_usb_ncm_ws_client_count(&g_s1_ncm) > 0u) return true;
    if (!s1h_active() && g_midi_bbs_active && usb.config && !usb.suspended) return true;
    if (s1_ble_is_connected() && g_ble_bbs_active) return true;
    return false;
}

static void s1_bbs_broadcast_all(const uint8_t *pkt, uint16_t len, uint32_t now_ms) {
    if (g_s1w.tcp.running) {
        (void)s1_mini_tcp_broadcast_bin(&g_s1w.tcp, pkt, len, now_ms);
    }
    if (!s1h_active() && g_s1_ncm.running && usb_ncm_ready()) {
        (void)s1_usb_ncm_broadcast_bin(&g_s1_ncm, pkt, len, now_ms);
    }
    if (!s1h_active() && g_midi_bbs_active) {
        (void)s1_usb_midi_send_raw(pkt, len);
    }
    if (s1_ble_is_connected() && g_ble_bbs_active) {
        (void)s1_ble_send_raw(pkt, len);
    }
}

static void s1_bbs_broadcast_except(s1_bbs_src_t src, uint8_t conn_id,
                                      const uint8_t *pkt, uint16_t len, uint32_t now_ms) {
    if (g_s1w.tcp.running) {
        if (src == S1_BBS_SRC_WIFI) {
            (void)s1_mini_tcp_broadcast_bin_except(&g_s1w.tcp, conn_id, pkt, len, now_ms);
        } else {
            (void)s1_mini_tcp_broadcast_bin(&g_s1w.tcp, pkt, len, now_ms);
        }
    }
    if (!s1h_active() && g_s1_ncm.running && usb_ncm_ready()) {
        if (src == S1_BBS_SRC_NCM) {
            (void)s1_usb_ncm_broadcast_bin_except(&g_s1_ncm, conn_id, pkt, len, now_ms);
        } else {
            (void)s1_usb_ncm_broadcast_bin(&g_s1_ncm, pkt, len, now_ms);
        }
    }
    if (!s1h_active() && g_midi_bbs_active && src != S1_BBS_SRC_MIDI) {
        (void)s1_usb_midi_send_raw(pkt, len);
    }
    if (s1_ble_is_connected() && g_ble_bbs_active && src != S1_BBS_SRC_BLE) {
        (void)s1_ble_send_raw(pkt, len);
    }
}

static void s1_bbs_send_to(s1_bbs_src_t src, uint8_t conn_id,
                           const uint8_t *pkt, uint16_t len, uint32_t now_ms) {
    if (src == S1_BBS_SRC_WIFI) {
        (void)s1_mini_tcp_send_ws(&g_s1w.tcp, conn_id, pkt, len, now_ms);
    } else if (src == S1_BBS_SRC_NCM) {
        (void)s1_usb_ncm_send_ws(&g_s1_ncm, conn_id, pkt, len, now_ms);
    } else if (src == S1_BBS_SRC_MIDI) {
        (void)s1_usb_midi_send_raw(pkt, len);
    } else if (src == S1_BBS_SRC_BLE) {
        (void)s1_ble_send_raw(pkt, len);
    }
}

static size_t s1_bbs_pack_sync_bit(uint8_t bit, uint8_t out[S1_PKT_CH_SNAP_LEN]) {
    if (bit < S1_MAX_CH) {
        return s1_proto_pack_ch_snapshot(out, bit, &g_s1_mixer, &s1h_sched);
    }
    s1_sys_status_t sys;
    s1_fill_sys_status(&sys);
    if (bit == 4u) {
        return s1_proto_pack_master_snapshot(out, &g_s1_mixer, &s1h_sched,
                                             &sys, g_s1_ui.save_dirty, sys.ble_enabled);
    }
    if (bit == 5u) {
        return s1_proto_pack_sys_diag(out, &g_s1_mixer, &s1h_sched, &sys);
    }
    if (bit >= 6u && bit < 10u) {
        uint8_t mp = (uint8_t)(bit - 6u);
        return s1_proto_pack_midi_snapshot(out, mp, &g_s1_ui.midi, &sys.midi_ports[mp]);
    }
    if (bit == 10u) {
        return s1_proto_pack_send_snapshot(out, &g_s1_mixer, &sys);
    }
    return 0u;
}

static void s1_bbs_pump_sync(uint32_t now_ms) {
    uint8_t pkt[S1_PKT_CH_SNAP_LEN];
    for (uint8_t ci = 0u; ci < S1_MINI_TCP_MAX_CONNS; ci++) {
        uint16_t m = g_wifi_sync_mask[ci];
        if (m) {
            if (!g_s1w.tcp.running || !g_s1w.tcp.conns || ci >= g_s1w.tcp.max_conns ||
                s1_mini_tcp_ws_tx_free(&g_s1w.tcp, ci) == 0u) {
                if (!g_s1w.tcp.conns || ci >= g_s1w.tcp.max_conns ||
                    g_s1w.tcp.conns[ci].state != S1_TCP_ESTABLISHED || !g_s1w.tcp.conns[ci].is_ws) {
                    g_wifi_sync_mask[ci] = 0u;
                }
            } else {
                for (uint8_t b = 0u; b < 11u; b++) {
                    if (!(m & (1u << b))) continue;
                    size_t plen = s1_bbs_pack_sync_bit(b, pkt);
                    if (plen > 0u && s1_mini_tcp_ws_tx_free(&g_s1w.tcp, ci) >= (uint16_t)(2u + plen)) {
                        if (s1_mini_tcp_send_ws(&g_s1w.tcp, ci, pkt, (uint16_t)plen, now_ms)) {
                            g_wifi_sync_mask[ci] &= (uint16_t)~(1u << b);
                        }
                    }
                    break;
                }
            }
        }
        if (ci >= S1_USB_NCM_MAX_CONNS) continue;
        m = g_ncm_sync_mask[ci];
        if (m) {
            if (s1h_active() || !g_s1_ncm.running || !usb_ncm_ready() ||
                !g_s1_ncm.tcp.conns || ci >= g_s1_ncm.tcp.max_conns ||
                g_s1_ncm.tcp.conns[ci].state != S1_TCP_ESTABLISHED || !g_s1_ncm.tcp.conns[ci].is_ws) {
                g_ncm_sync_mask[ci] = 0u;
            } else {
                for (uint8_t b = 0u; b < 11u; b++) {
                    if (!(m & (1u << b))) continue;
                    size_t plen = s1_bbs_pack_sync_bit(b, pkt);
                    if (plen > 0u && s1_usb_ncm_ws_tx_free(&g_s1_ncm, ci) >= (uint16_t)(2u + plen)) {
                        if (s1_usb_ncm_send_ws(&g_s1_ncm, ci, pkt, (uint16_t)plen, now_ms)) {
                            g_ncm_sync_mask[ci] &= (uint16_t)~(1u << b);
                        }
                    }
                    break;
                }
            }
        }
    }
    if (g_midi_sync_mask) {
        if (s1h_active() || !usb.config || usb.suspended || usb.ota_req) {
            g_midi_sync_mask = 0u;
        } else {
            for (uint8_t b = 0u; b < 11u; b++) {
                if (!(g_midi_sync_mask & (1u << b))) continue;
                size_t plen = s1_bbs_pack_sync_bit(b, pkt);
                size_t sx_need = (5u + plen + ((plen + 6u) / 7u) + 2u) / 3u;
                if (plen > 0u && s1_usb_midi_tx_free_pkts() >= sx_need) {
                    if (s1_usb_midi_send_raw(pkt, plen)) {
                        g_midi_sync_mask &= (uint16_t)~(1u << b);
                    }
                }
                break;
            }
        }
    }
    if (g_ble_sync_mask) {
        if (!s1_ble_is_connected() || !g_ble_bbs_active) {
            g_ble_sync_mask = 0u;
        } else if (s1_ble_tx_queued() <= 16u) {
            for (uint8_t b = 0u; b < 11u; b++) {
                if (!(g_ble_sync_mask & (1u << b))) continue;
                size_t plen = s1_bbs_pack_sync_bit(b, pkt);
                size_t sx_need = (5u + plen + ((plen + 6u) / 7u) + 2u) / 3u;
                if (plen > 0u && s1_ble_tx_free_slots() >= sx_need) {
                    if (s1_ble_send_raw(pkt, plen)) {
                        g_ble_sync_mask &= (uint16_t)~(1u << b);
                    }
                }
                break;
            }
        }
    }
}

static void s1_bbs_shadow_capture(s1_bbs_shadow_t *sh) {
    for (uint8_t ch = 0u; ch < S1_MAX_CH; ch++) {
        const s1_mix_ch_t *c = &g_s1_mixer.ch[ch];
        sh->active[ch]    = c->active;
        sh->level[ch]     = c->level;
        sh->pan[ch]       = c->pan;
        sh->mute[ch]      = c->mute;
        sh->solo[ch]      = c->solo;
        sh->fx_bypass[ch] = c->fx_bypass;
        sh->pre_db[ch]    = c->in_cfg.pre_db;
        sh->in_mode[ch]   = c->in_cfg.in_mode;
        sh->phase_inv[ch] = c->in_cfg.phase_inv;
        sh->low_cut[ch]   = c->in_cfg.low_cut;
        sh->voc[ch]       = c->voc;
        sh->ch_eq[ch].low_db  = c->eq.low_db;
        sh->ch_eq[ch].mid_db  = c->eq.mid_db;
        sh->ch_eq[ch].hi_db   = c->eq.hi_db;
        sh->ch_eq[ch].mid_frq = c->eq.mid_frq;
        for (uint8_t fx = 0u; fx < S1_FX_COUNT; fx++) {
            for (uint8_t p = 0u; p < S1_FX_PARAMS; p++) {
                sh->ch_fx[ch][fx][p] = c->fx[fx].p[p];
            }
        }
    }
    sh->master_vol  = g_s1_mixer.master_vol;
    sh->master_trim = g_s1_mixer.master_trim;
    sh->master_pan  = g_s1_mixer.master_pan;
    sh->master_mute = g_s1_mixer.master_mute;
    sh->dac_enabled = g_s1_mixer.dac_enabled;
    sh->master_mono = g_s1_mixer.master_mono;
    sh->master_lim  = g_s1_mixer.master_lim;
    sh->master_fx_bypass = g_s1_mixer.master_fx_bypass;
    sh->master_fade_out  = g_s1_mixer.master_fade_out;
    sh->song_root   = g_s1_mixer.song_root;
    sh->song_scale  = g_s1_mixer.song_scale;
    sh->master_eq.low_db  = g_s1_mixer.master_eq.low_db;
    sh->master_eq.mid_db  = g_s1_mixer.master_eq.mid_db;
    sh->master_eq.hi_db   = g_s1_mixer.master_eq.hi_db;
    sh->master_eq.mid_frq = g_s1_mixer.master_eq.mid_frq;
    sh->duck.src    = g_s1_mixer.duck.src;
    sh->duck.depth  = g_s1_mixer.duck.depth;
    sh->duck.thresh = g_s1_mixer.duck.thresh;
    sh->duck.rel    = g_s1_mixer.duck.rel;
    sh->bpm         = g_s1_mixer.bpm;
    sh->bpm_running = g_s1_mixer.bpm_running;
    for (uint8_t fx = 0u; fx < S1_FX_MASTER_COUNT; fx++) {
        for (uint8_t p = 0u; p < S1_FX_PARAMS; p++) {
            sh->master_fx[fx][p] = g_s1_mixer.master_fx[fx].p[p];
        }
    }
    sh->usb_role    = (uint8_t)s1h.role;
    sh->poll_mode   = (uint8_t)s1h_sched.mode;
    sh->wifi_mode   = (uint8_t)s1_wifi_get_mode();
    sh->midi_clk_on = s1h.midi_clk_on;
    sh->ble_enabled = g_s1_store.ble_enabled;
    sh->save_dirty  = g_s1_ui.save_dirty;
    sh->midi        = g_s1_ui.midi;
    s1h_fill_midi_ports(sh->midi_ports);
    sh->send.dst          = g_s1_mixer.send.dst;
    sh->send.src          = g_s1_mixer.send.src;
    sh->send.tap          = g_s1_mixer.send.tap;
    sh->send.level        = g_s1_mixer.send.level;
    sh->send_loop_blocked = g_s1_mixer.send_loop_blocked;
    sh->send_mix_minus    = g_s1_mixer.send_mix_minus;
    s1h_fill_audio_out_ports(sh->audio_out);
    sh->send_active       = (s1h.audio_tx_idx_p1 >= 1u && s1h.audio_tx_idx_p1 <= S1_MAX_CH &&
                             s1h.audio_out[s1h.audio_tx_idx_p1 - 1u].used &&
                             !s1h.audio_out[s1h.audio_tx_idx_p1 - 1u].disabled) ? 1u : 0u;
    sh->send_quarantined  = (g_s1_mixer.send.dst >= 1u && g_s1_mixer.send.dst <= S1_MAX_CH &&
                             sh->audio_out[g_s1_mixer.send.dst - 1u].quarantined) ? 1u : 0u;
}

static uint16_t s1_bbs_shadow_diff(void) {
    uint16_t dirty = 0u;
    for (uint8_t ch = 0u; ch < S1_MAX_CH; ch++) {
        const s1_mix_ch_t *c = &g_s1_mixer.ch[ch];
        bool d = (g_bbs_shadow.active[ch] != c->active) ||
                 (g_bbs_shadow.level[ch] != c->level) ||
                 (g_bbs_shadow.pan[ch] != c->pan) ||
                 (g_bbs_shadow.mute[ch] != c->mute) ||
                 (g_bbs_shadow.solo[ch] != c->solo) ||
                 (g_bbs_shadow.fx_bypass[ch] != c->fx_bypass) ||
                 (g_bbs_shadow.pre_db[ch] != c->in_cfg.pre_db) ||
                 (g_bbs_shadow.in_mode[ch] != c->in_cfg.in_mode) ||
                 (g_bbs_shadow.phase_inv[ch] != c->in_cfg.phase_inv) ||
                 (g_bbs_shadow.low_cut[ch] != c->in_cfg.low_cut) ||
                 (g_bbs_shadow.ch_eq[ch].low_db != c->eq.low_db) ||
                 (g_bbs_shadow.ch_eq[ch].mid_db != c->eq.mid_db) ||
                 (g_bbs_shadow.ch_eq[ch].hi_db != c->eq.hi_db) ||
                 (g_bbs_shadow.ch_eq[ch].mid_frq != c->eq.mid_frq) ||
                 (memcmp(&g_bbs_shadow.voc[ch], &c->voc, sizeof(c->voc)) != 0);
        if (!d) {
            for (uint8_t fx = 0u; fx < S1_FX_COUNT && !d; fx++) {
                for (uint8_t p = 0u; p < S1_FX_PARAMS; p++) {
                    if (g_bbs_shadow.ch_fx[ch][fx][p] != c->fx[fx].p[p]) {
                        d = true;
                        break;
                    }
                }
            }
        }
        if (d) dirty |= (uint8_t)(1u << ch);
    }
    bool md = (g_bbs_shadow.master_vol != g_s1_mixer.master_vol) ||
              (g_bbs_shadow.master_trim != g_s1_mixer.master_trim) ||
              (g_bbs_shadow.master_pan != g_s1_mixer.master_pan) ||
              (g_bbs_shadow.master_mute != g_s1_mixer.master_mute) ||
              (g_bbs_shadow.dac_enabled != g_s1_mixer.dac_enabled) ||
              (g_bbs_shadow.master_mono != g_s1_mixer.master_mono) ||
              (g_bbs_shadow.master_lim != g_s1_mixer.master_lim) ||
              (g_bbs_shadow.master_fx_bypass != g_s1_mixer.master_fx_bypass) ||
              (g_bbs_shadow.master_fade_out != g_s1_mixer.master_fade_out) ||
              (g_bbs_shadow.song_root != g_s1_mixer.song_root) ||
              (g_bbs_shadow.song_scale != g_s1_mixer.song_scale) ||
              (g_bbs_shadow.master_eq.low_db != g_s1_mixer.master_eq.low_db) ||
              (g_bbs_shadow.master_eq.mid_db != g_s1_mixer.master_eq.mid_db) ||
              (g_bbs_shadow.master_eq.hi_db != g_s1_mixer.master_eq.hi_db) ||
              (g_bbs_shadow.master_eq.mid_frq != g_s1_mixer.master_eq.mid_frq) ||
              (g_bbs_shadow.duck.src != g_s1_mixer.duck.src) ||
              (g_bbs_shadow.duck.depth != g_s1_mixer.duck.depth) ||
              (g_bbs_shadow.duck.thresh != g_s1_mixer.duck.thresh) ||
              (g_bbs_shadow.duck.rel != g_s1_mixer.duck.rel) ||
              (g_bbs_shadow.bpm != g_s1_mixer.bpm) ||
              (g_bbs_shadow.bpm_running != g_s1_mixer.bpm_running) ||
              (g_bbs_shadow.usb_role != (uint8_t)s1h.role) ||
              (g_bbs_shadow.poll_mode != (uint8_t)s1h_sched.mode) ||
              (g_bbs_shadow.wifi_mode != (uint8_t)s1_wifi_get_mode()) ||
              (g_bbs_shadow.midi_clk_on != s1h.midi_clk_on) ||
              (g_bbs_shadow.ble_enabled != g_s1_store.ble_enabled) ||
              (g_bbs_shadow.save_dirty != g_s1_ui.save_dirty);
    if (!md) {
        for (uint8_t fx = 0u; fx < S1_FX_MASTER_COUNT && !md; fx++) {
            for (uint8_t p = 0u; p < S1_FX_PARAMS; p++) {
                if (g_bbs_shadow.master_fx[fx][p] != g_s1_mixer.master_fx[fx].p[p]) {
                    md = true;
                    break;
                }
            }
        }
    }
    if (md) dirty |= (1u << 4);

    s1_midi_port_info_t cur_mp[S1_MIDI_PORTS];
    s1h_fill_midi_ports(cur_mp);
    bool midi_glob_chg = (g_bbs_shadow.midi.active_port != g_s1_ui.midi.active_port) ||
                         (g_bbs_shadow.midi.target_mask != g_s1_ui.midi.target_mask) ||
                         (g_bbs_shadow.midi.layer_all != g_s1_ui.midi.layer_all) ||
                         (g_bbs_shadow.midi.bank != g_s1_ui.midi.bank);
    for (uint8_t p = 0u; p < S1_MIDI_PORTS; p++) {
        if (midi_glob_chg ||
            memcmp(&g_bbs_shadow.midi.port[p].cfg, &g_s1_ui.midi.port[p].cfg, sizeof(s1_midi_dev_cfg_t)) != 0 ||
            memcmp(&g_bbs_shadow.midi.port[p].cc_val, &g_s1_ui.midi.port[p].cc_val, sizeof(g_s1_ui.midi.port[p].cc_val)) != 0 ||
            g_bbs_shadow.midi.port[p].hold_on != g_s1_ui.midi.port[p].hold_on ||
            memcmp(&g_bbs_shadow.midi_ports[p], &cur_mp[p], sizeof(s1_midi_port_info_t)) != 0) {
            dirty |= (uint16_t)(1u << (6u + p));
        }
    }
    s1_audio_out_info_t cur_ao[S1_MAX_CH];
    s1h_fill_audio_out_ports(cur_ao);
    uint8_t cur_sa = (s1h.audio_tx_idx_p1 >= 1u && s1h.audio_tx_idx_p1 <= S1_MAX_CH &&
                      s1h.audio_out[s1h.audio_tx_idx_p1 - 1u].used &&
                      !s1h.audio_out[s1h.audio_tx_idx_p1 - 1u].disabled) ? 1u : 0u;
    uint8_t cur_sq = (g_s1_mixer.send.dst >= 1u && g_s1_mixer.send.dst <= S1_MAX_CH &&
                      cur_ao[g_s1_mixer.send.dst - 1u].quarantined) ? 1u : 0u;
    if (g_bbs_shadow.send.dst != g_s1_mixer.send.dst ||
        g_bbs_shadow.send.src != g_s1_mixer.send.src ||
        g_bbs_shadow.send.tap != g_s1_mixer.send.tap ||
        g_bbs_shadow.send.level != g_s1_mixer.send.level ||
        g_bbs_shadow.send_loop_blocked != g_s1_mixer.send_loop_blocked ||
        g_bbs_shadow.send_mix_minus != g_s1_mixer.send_mix_minus ||
        g_bbs_shadow.send_active != cur_sa ||
        g_bbs_shadow.send_quarantined != cur_sq ||
        memcmp(g_bbs_shadow.audio_out, cur_ao, sizeof(cur_ao)) != 0) {
        dirty |= (uint16_t)(1u << 10);
    }
    return dirty;
}

static s1_ble_ctrl_t g_ble_ctrl;

static void s1_ble_op_scan_set(void *ctx, bool on) { (void)ctx; s1_ble_scan_set(on); }
static uint8_t s1_ble_op_scan_take(void *ctx, uint8_t *pdu, uint16_t *rssi) {
    (void)ctx;
    return s1_ble_scan_take(pdu, rssi);
}
static bool s1_ble_op_connect(void *ctx, const s1_ble_connect_req_t *req) {
    (void)ctx;
    struct ble_peer p;
    memset(&p, 0, sizeof(p));
    memcpy(p.addr, req->addr, 6u);
    p.addr_rand = req->addr_rand;
    p.bonded    = req->bonded;
    p.sec       = req->sec;
    memcpy(p.ltk, req->ltk, 16u);
    memcpy(p.rand, req->rand, 8u);
    p.ediv      = req->ediv;
    return s1_ble_central_connect(&p) != 0;
}
static void s1_ble_op_cancel(void *ctx) { (void)ctx; s1_ble_central_cancel(); }
static void s1_ble_op_get_state(void *ctx, s1_ble_hw_state_t *out) {
    (void)ctx;
    out->cen_state   = s1_ble_central_state();
    out->cen_fail    = s1_ble_central_fail();
    out->cen_code    = s1_ble_central_code();
    out->is_central  = s1_ble_is_central() ? 1u : 0u;
    out->is_periph   = s1_ble_is_periph_connected() ? 1u : 0u;
    out->is_scanning = s1_ble_is_scanning() ? 1u : 0u;
    out->pairing     = s1_ble_central_pairing() ? 1u : 0u;
    out->prompted    = s1_ble_central_prompted() ? 1u : 0u;
    out->mitm        = s1_ble_central_mitm() ? 1u : 0u;
    out->passkey     = s1_ble_central_passkey();
}
static bool s1_ble_op_take_keys(void *ctx, s1_ble_keys_t *out) {
    (void)ctx;
    struct ble_keys k;
    if (!s1_ble_take_central_keys(&k)) return false;
    out->has = k.has;
    memcpy(out->ltk, k.ltk, 16u);
    memcpy(out->rand, k.rand, 8u);
    out->ediv = k.ediv;
    memcpy(out->irk, k.irk, 16u);
    memcpy(out->id, k.id, 6u);
    out->id_rand = k.id_rand;
    return true;
}
static bool s1_ble_op_rpa_resolve(void *ctx, const uint8_t irk[16], const uint8_t addr[6]) {
    (void)ctx;
    return s1_ble_rpa_resolve_wrap(irk, addr) != 0;
}

static const s1_ble_ops_t k_s1_ble_ops = {
    .scan_set    = s1_ble_op_scan_set,
    .scan_take   = s1_ble_op_scan_take,
    .connect     = s1_ble_op_connect,
    .cancel      = s1_ble_op_cancel,
    .get_state   = s1_ble_op_get_state,
    .take_keys   = s1_ble_op_take_keys,
    .rpa_resolve = s1_ble_op_rpa_resolve,
};

static void s1_ble_apply_enable(bool on) {
    s1w_init_mac();
    g_s1_store.ble_enabled = on ? 1u : 0u;
    if (g_boots_ok) {
        s1_ble_set_enabled(on, g_s1w.mac);
        g_ble_boot_started = 1u;
    } else if (!on) {
        s1_ble_stop();
    }
    if (!on) s1_ble_ctrl_on_ble_off(&g_ble_ctrl);
}

static uint32_t g_last_trs_clk_seq;
static uint32_t g_last_clk_ms;
static uint32_t g_dev_clk_acc;
static uint8_t  g_ext_clk_ticks;
static uint32_t g_ext_clk_last_ms;

static void s1_flush_midi_out(const s1_midi_out_buf_t *mout) {
    if (!mout) return;
    for (uint8_t i = 0u; i < mout->cnt && i < S1_MIDI_OUT_CAP; i++) {
        const s1_midi_tx_evt_t *e = &mout->evts[i];
        s1h_midi_send(e->port_mask, e->ump, e->coalesce != 0u);
        s1_board_trs_midi_ump(e->ump);
        if (s1_ble_is_connected() && !g_ble_bbs_active) (void)s1_ble_midi_send_ump(e->ump);
        if (!s1h_active() && !g_midi_bbs_active) (void)s1_usb_midi_send_ump(e->ump);
    }
}

static void s1_service_midi_clock_and_arp(uint32_t now) {
    uint32_t dt_clk_ms = now - g_last_clk_ms;
    g_last_clk_ms = now;
    if (dt_clk_ms > 50u) dt_clk_ms = 50u;

    uint8_t arp_ticks = 0u;
    bool arp_ext_clk  = false;

    if (s1h.midi_clk_on == S1_MCLK_MASTER) {
        uint8_t clk_ticks = 0u;
        if (s1h_active() && s1h.run) {
            uint32_t cur_trs_seq = s1h.trs_clk_seq;
            if ((uint32_t)(cur_trs_seq - g_last_trs_clk_seq) > 8u) {
                g_last_trs_clk_seq = cur_trs_seq - 8u;
            }
            while (g_last_trs_clk_seq != cur_trs_seq) {
                g_last_trs_clk_seq++;
                clk_ticks++;
            }
            g_dev_clk_acc = 0u;
        } else {
            uint16_t bpm = g_s1_mixer.bpm;
            if (bpm < S1_BPM_MIN) bpm = S1_BPM_MIN;
            if (bpm > S1_BPM_MAX) bpm = S1_BPM_MAX;
            g_dev_clk_acc += dt_clk_ms * (uint32_t)bpm;
            while (g_dev_clk_acc >= 2500u && clk_ticks < 8u) {
                g_dev_clk_acc -= 2500u;
                clk_ticks++;
            }
            g_last_trs_clk_seq = s1h.trs_clk_seq;
        }
        for (uint8_t t = 0u; t < clk_ticks; t++) {
            s1_board_trs_midi_rt(0xF8u);
            if (s1_ble_is_connected() && !g_ble_bbs_active) (void)s1_ble_midi_send_rt(0xF8u);
            if (!s1h_active() && !g_midi_bbs_active) (void)s1_usb_midi_send_rt(0xF8u);
        }
        arp_ticks = clk_ticks;
        arp_ext_clk = true;
    } else if (s1h.midi_clk_on == S1_MCLK_EXT &&
               g_ext_clk_last_ms != 0u &&
               (uint32_t)(now - g_ext_clk_last_ms) <= 500u) {
        g_dev_clk_acc      = 0u;
        g_last_trs_clk_seq = s1h.trs_clk_seq;
        arp_ticks          = g_ext_clk_ticks;
        g_ext_clk_ticks    = 0u;
        arp_ext_clk        = true;
    } else {
        g_dev_clk_acc      = 0u;
        g_last_trs_clk_seq = s1h.trs_clk_seq;
        g_ext_clk_ticks    = 0u;
    }

    s1_midi_out_buf_t arp_out;
    arp_out.cnt = 0u;
    s1_midi_ctrl_arp_tick(&g_s1_ui.midi, now, g_s1_mixer.bpm, arp_ticks, arp_ext_clk, &arp_out);
    if (arp_out.cnt > 0u) {
        s1_flush_midi_out(&arp_out);
    }
}

static void s1_exec_ui_actions(const s1_ui_actions_t *act, uint32_t now) {
    if (!act) return;
    if (act->set_usb_role)     s1h_set_role(act->new_usb_role);
    if (act->set_poll_mode)    s1h_set_mode(act->new_poll_mode);
    if (act->trigger_rescan)   s1h_rescan();
    if (act->set_wifi_mode)    s1_wifi_set_mode(act->new_wifi_mode);
    if (act->toggle_midi_clk) {
        s1h.midi_clk_on = (uint8_t)((s1h.midi_clk_on + 1u) % 3u);
        s1_midi_in_reset_clk(&g_midi_in);
    }
    if (act->set_midi_clk) {
        uint8_t nm = (act->new_midi_clk <= 2u) ? act->new_midi_clk : (uint8_t)S1_MCLK_MASTER;
        if (s1h.midi_clk_on != nm) s1_midi_in_reset_clk(&g_midi_in);
        s1h.midi_clk_on = nm;
    }
    if (act->set_ble_enable)   s1_ble_apply_enable(act->new_ble_enable != 0u);
    if (act->ble_dev_action != S1_BLE_ACT_NONE) {
        bool ble_chg = false;
        if (act->ble_dev_action == S1_BLE_ACT_PERIPH) {
            s1_ble_ctrl_select_none(&g_ble_ctrl, g_s1_store.ble_dev_raw, &ble_chg);
        } else if (act->ble_dev_action == S1_BLE_ACT_LAST) {
            s1_ble_ctrl_select_last(&g_ble_ctrl, now, g_s1_store.ble_dev_raw, &ble_chg);
        } else if (act->ble_dev_action == S1_BLE_ACT_PICK) {
            (void)s1_ble_ctrl_pick_scan(&g_ble_ctrl, act->ble_pick_idx, now);
        } else if (act->ble_dev_action == S1_BLE_ACT_FORGET) {
            s1_ble_ctrl_forget_last(&g_ble_ctrl, g_s1_store.ble_dev_raw, &ble_chg);
        }
        if (ble_chg) {
            (void)s1_store_poll_dirty(&g_s1_store, &g_s1_mixer, &s1h_sched);
            g_s1_ui.save_dirty = g_s1_store.dirty;
        }
    }
    if (act->set_pad_led) {
        g_s1_store.pad_led_level = act->new_pad_led & 3u;
        s1_board_set_pad_brightness(g_s1_store.pad_led_level);
    }
    if (act->set_scene_glide) {
        uint8_t sg = (act->new_scene_glide <= 2u) ? act->new_scene_glide : 0u;
        g_s1_store.scene_glide = sg;
        g_s1_ui.scene_glide    = sg;
    }
    if (s1h.midi_clk_on == S1_MCLK_MASTER && (act->midi_transport == 1u || act->midi_transport == 2u)) {
        uint8_t rt = (act->midi_transport == 1u) ? 0xFAu : 0xFCu;
        s1h_midi_queue_rt(rt);
        s1_board_trs_midi_rt(rt);
        if (s1_ble_is_connected() && !g_ble_bbs_active) (void)s1_ble_midi_send_rt(rt);
        if (!s1h_active() && !g_midi_bbs_active) (void)s1_usb_midi_send_rt(rt);
    }
    if (act->set_midi_clk_mask) {
        s1h_midi_set_clk_mask(act->midi_clk_mask);
    }
    if (act->send_changed) {
        s1h_sync_audio_out_target();
    }
    s1_flush_midi_out(&act->midi_out);

    if (act->trigger_save) {
        if (!g_flash_ok) {
            s1_ui_hud(&g_s1_ui, "NO FLASH!", now);
        } else if (s1_commit_store(now) != 0) {
            s1_ui_hud(&g_s1_ui, "SAVE ERR!", now);
        }
    } else {
        g_s1_store.scene_dirty = g_s1_ui.scenes_dirty;
        g_s1_store.midi_dirty  = g_s1_ui.midi.dirty;
        (void)s1_store_poll_dirty(&g_s1_store, &g_s1_mixer, &s1h_sched);
    }
    g_s1_ui.save_dirty = g_s1_store.dirty;
}

static void s1_bbs_on_packet(s1_bbs_src_t src, uint8_t conn_id,
                             const uint8_t *data, size_t len, uint32_t now_ms) {
    if (!s1_proto_verify_crc(data, len)) return;
    uint8_t ptype = data[3];

    if (ptype == S1_PKT_PARAM_SET) {
        s1_param_evt_t evt;
        if (!s1_proto_parse_param(data, len, &evt)) return;
        s1_ui_actions_t act;
        if (!s1_proto_apply_param(&g_s1_mixer, &g_s1_ui, &evt, now_ms, &act)) return;
        s1_exec_ui_actions(&act, now_ms);
        s1_bbs_shadow_capture(&g_bbs_shadow);

        uint8_t pkt[S1_PKT_PARAM_LEN];
        if (s1_proto_pack_param(pkt, &evt) > 0u) {
            s1_bbs_broadcast_except(src, conn_id, pkt, S1_PKT_PARAM_LEN, now_ms);
        }
        /* Compound actions / GLO updates also refresh the affected BUS_SNAPSHOT */
        if (evt.group == S1_PG_GLO || evt.group == S1_PG_ACTION) {
            if (evt.group == S1_PG_ACTION && evt.param == S1_P_ACT_SCENE) {
                /* Scene recall/store/clear affects Master and all 4 channels */
                uint8_t snap[S1_PKT_CH_SNAP_LEN];
                s1_sys_status_t sys;
                s1_fill_sys_status(&sys);
                for (uint8_t ch = 0u; ch < S1_MAX_CH; ch++) {
                    size_t slen = s1_proto_pack_ch_snapshot(snap, ch, &g_s1_mixer, &s1h_sched);
                    if (slen > 0u) s1_bbs_broadcast_all(snap, (uint16_t)slen, now_ms);
                }
                size_t mlen = s1_proto_pack_master_snapshot(snap, &g_s1_mixer, &s1h_sched,
                                                            &sys, g_s1_ui.save_dirty, sys.ble_enabled);
                if (mlen > 0u) s1_bbs_broadcast_all(snap, (uint16_t)mlen, now_ms);
            } else if (evt.group == S1_PG_ACTION &&
                       (evt.param == S1_P_ACT_RESET_FX || evt.param == S1_P_ACT_RESET_BUS) &&
                       evt.scope >= 0 && evt.scope < (int8_t)S1_MAX_CH) {
                uint8_t snap[S1_PKT_CH_SNAP_LEN];
                size_t slen = s1_proto_pack_ch_snapshot(snap, (uint8_t)evt.scope, &g_s1_mixer, &s1h_sched);
                if (slen > 0u) s1_bbs_broadcast_all(snap, (uint16_t)slen, now_ms);
            } else if (evt.group == S1_PG_GLO ||
                       (evt.group == S1_PG_ACTION && evt.param != S1_P_ACT_FOCUS &&
                        evt.param != S1_P_ACT_USB_RESCAN)) {
                uint8_t snap[S1_PKT_MST_SNAP_LEN];
                s1_sys_status_t sys;
                s1_fill_sys_status(&sys);
                size_t slen = s1_proto_pack_master_snapshot(snap, &g_s1_mixer, &s1h_sched,
                                                            &sys, g_s1_ui.save_dirty, sys.ble_enabled);
                if (slen > 0u) s1_bbs_broadcast_all(snap, (uint16_t)slen, now_ms);
            }
        } else if (evt.group == S1_PG_MIDI &&
                   (evt.param == S1_P_MIDI_PANIC || evt.param == S1_P_MIDI_RESET ||
                    evt.param == S1_P_MIDI_LAYER_ALL || evt.param == S1_P_MIDI_ACTIVE_PORT)) {
            s1_sys_status_t sys;
            s1_fill_sys_status(&sys);
            uint8_t msnap[S1_PKT_MIDI_SNAP_LEN];
            for (uint8_t mp = 0u; mp < S1_MIDI_PORTS; mp++) {
                if (evt.param == S1_P_MIDI_RESET && evt.scope != (int8_t)mp) continue;
                size_t slen = s1_proto_pack_midi_snapshot(msnap, mp, &g_s1_ui.midi, &sys.midi_ports[mp]);
                if (slen > 0u) s1_bbs_broadcast_all(msnap, (uint16_t)slen, now_ms);
            }
        }
        if (evt.group == S1_PG_SEND ||
            (evt.group == S1_PG_ACTION && evt.param == S1_P_ACT_RESET_BUS &&
             evt.scope == S1_SCOPE_MASTER)) {
            s1_sys_status_t sys;
            s1_fill_sys_status(&sys);
            uint8_t ssnap[S1_PKT_SEND_SNAP_LEN];
            size_t slen = s1_proto_pack_send_snapshot(ssnap, &g_s1_mixer, &sys);
            if (slen > 0u) s1_bbs_broadcast_all(ssnap, (uint16_t)slen, now_ms);
        }
    } else if (ptype == S1_PKT_MIDI_LABEL) {
        uint8_t mp = 0u;
        if (s1_proto_apply_midi_label(data, len, &g_s1_ui.midi, &mp)) {
            g_s1_store.midi_dirty = g_s1_ui.midi.dirty;
            (void)s1_store_poll_dirty(&g_s1_store, &g_s1_mixer, &s1h_sched);
            g_s1_ui.save_dirty = g_s1_store.dirty;
            s1_bbs_shadow_capture(&g_bbs_shadow);
            s1_bbs_broadcast_except(src, conn_id, data, (uint16_t)S1_PKT_MIDI_LBL_LEN, now_ms);
        }
    } else if (ptype == S1_PKT_SYNC_REQ) {
        if (src == S1_BBS_SRC_WIFI && conn_id < S1_MINI_TCP_MAX_CONNS) {
            g_wifi_sync_mask[conn_id] |= 0x07FFu;
        } else if (src == S1_BBS_SRC_NCM && conn_id < S1_USB_NCM_MAX_CONNS) {
            g_ncm_sync_mask[conn_id] |= 0x07FFu;
        } else if (src == S1_BBS_SRC_MIDI) {
            g_midi_sync_mask |= 0x07FFu;
        } else if (src == S1_BBS_SRC_BLE) {
            g_ble_sync_mask |= 0x07FFu;
        }
        s1_bbs_pump_sync(now_ms);
    } else if (ptype == S1_PKT_PING) {
        uint8_t pong[S1_PKT_SIMPLE_LEN];
        size_t plen = s1_proto_pack_simple(pong, S1_PKT_PONG);
        if (plen > 0u) s1_bbs_send_to(src, conn_id, pong, (uint16_t)plen, now_ms);
    } else if (ptype == S1_PKT_WIFI_PROVISION) {
        char ssid[33], pass[65];
        if (s1_proto_parse_wifi_provision(data, len, ssid, pass)) {
            if (s1_wifi_provision(ssid, pass)) {
                char msg[40];
                snprintf(msg, sizeof(msg), "WIFI: %.30s", ssid);
                s1_ui_hud(&g_s1_ui, msg, now_ms);
                g_hw_dirty_mask |= (1u << 4);
                g_diag_dirty = 1u;
            }
        }
    }
}

static void s1_wifi_ws_cb(uint8_t conn_id, const uint8_t *data, size_t len, void *ctx) {
    (void)ctx;
    s1_bbs_on_packet(S1_BBS_SRC_WIFI, conn_id, data, len, fm1_ms);
}

static void s1_ncm_ws_cb(uint8_t conn_id, const uint8_t *data, size_t len, void *ctx) {
    (void)ctx;
    s1_bbs_on_packet(S1_BBS_SRC_NCM, conn_id, data, len, fm1_ms);
}

static bool s1_net_wifi_provision_cb(const char *ssid, const char *pass, void *ctx) {
    (void)ctx;
    bool ok = s1_wifi_provision(ssid, pass);
    if (ok) {
        char msg[40];
        snprintf(msg, sizeof(msg), "WIFI: %.30s", ssid);
        s1_ui_hud(&g_s1_ui, msg, fm1_ms);
        g_hw_dirty_mask |= (1u << 4);
        g_diag_dirty = 1u;
    }
    return ok;
}

static bool s1_net_rec_start_cb(uint8_t mask, uint8_t mono_mask, uint8_t tap, void *ctx) {
    if (!s1_mixer_rec_start(&g_s1_mixer, mask, mono_mask, tap)) return false;
    if (ctx == (void *)1) {
        s1_wifi_set_rec_mode(true, g_s1_mixer.rec_frame_bytes);
    }
    return true;
}

static void s1_net_rec_stop_cb(void *ctx) {
    s1_mixer_rec_stop(&g_s1_mixer);
    if (ctx == (void *)1) {
        s1_wifi_set_rec_mode(false, 0u);
    }
}

static uint32_t s1_net_rec_avail_cb(void *ctx) {
    (void)ctx;
    return s1_mixer_rec_avail(&g_s1_mixer);
}

static uint32_t s1_net_rec_peek_cb(uint32_t offset, uint8_t *dst, uint32_t len, void *ctx) {
    (void)ctx;
    return s1_mixer_rec_peek(&g_s1_mixer, offset, dst, len);
}

static void s1_net_rec_consume_cb(uint32_t bytes, void *ctx) {
    (void)ctx;
    s1_mixer_rec_consume(&g_s1_mixer, bytes);
}

static void s1_net_status_json_cb(char *buf, size_t cap, void *ctx) {
    (void)ctx;
    s1_sys_status_t sys;
    s1_fill_sys_status(&sys);
    uint8_t ws_cnt = (uint8_t)(s1_mini_tcp_ws_client_count(&g_s1w.tcp) +
                               ((!s1h_active() && usb_ncm_ready()) ? s1_usb_ncm_ws_client_count(&g_s1_ncm) : 0u));
    snprintf(buf, cap,
             "{\"product\":\"SUM-1\",\"version\":\"%s\",\"ip\":\"%s\","
             "\"wifi_mode\":%u,\"wifi_link\":%u,\"usb_host\":%u,"
             "\"ble_on\":%u,\"ble_conn\":%u,\"ble_name\":\"%s\","
             "\"bpm\":%u,\"ws_clients\":%u,\"isr_max_us\":%u,\"alnk_max_us\":%u,"
             "\"rec\":%u,\"rec_mask\":%u,\"rec_mono\":%u,\"rec_drops\":%u,\"wifi_rate\":%u}",
             S1_VERSION,
             sys.wifi_ip_str ? sys.wifi_ip_str : "0.0.0.0",
             (unsigned)sys.wifi_mode, (unsigned)sys.wifi_link, (unsigned)sys.usb_in_host,
             (unsigned)sys.ble_enabled, (unsigned)sys.ble_connected,
             sys.ble_name ? sys.ble_name : "SUM-1",
             (unsigned)g_s1_mixer.bpm, (unsigned)ws_cnt,
             (unsigned)sys.isr_max_us, (unsigned)sys.alnk_max_us,
             (unsigned)(g_s1_mixer.rec_mask ? 1u : 0u),
             (unsigned)g_s1_mixer.rec_mask,
             (unsigned)g_s1_mixer.rec_mono_mask,
             (unsigned)g_s1_mixer.rec_drops,
             (unsigned)g_s1w.tx_rate_idx);
}

static void s1_sx_rx_feed_pkt(s1_sx_rx_t *rx, uint32_t pkt, s1_bbs_src_t src, uint32_t now_ms) {
    uint8_t cin = (uint8_t)(pkt & 0x0Fu);
    uint8_t bytes[3] = {
        (uint8_t)((pkt >> 8) & 0xFFu),
        (uint8_t)((pkt >> 16) & 0xFFu),
        (uint8_t)((pkt >> 24) & 0xFFu)
    };
    size_t n = 0u;
    if (cin == 0x4u || cin == 0x7u) n = 3u;
    else if (cin == 0x6u)           n = 2u;
    else if (cin == 0x5u || cin == 0xFu) n = 1u;
    for (size_t i = 0u; i < n; i++) {
        uint8_t b = bytes[i];
        if (b == 0xF0u) {
            rx->in  = 1u;
            rx->len = 0u;
            rx->buf[rx->len++] = b;
        } else if (rx->in) {
            if (rx->len < sizeof(rx->buf)) {
                rx->buf[rx->len++] = b;
            } else {
                rx->in  = 0u;
                rx->len = 0u;
            }
            if (b == 0xF7u) {
                if (rx->in && rx->len >= 5u) {
                    uint8_t raw[128];
                    size_t rlen = s1_sysex_decode(rx->buf, rx->len, raw, sizeof(raw));
                    if (rlen > 0u) {
                        if (src == S1_BBS_SRC_MIDI) g_midi_bbs_active = 1u;
                        else if (src == S1_BBS_SRC_BLE) g_ble_bbs_active = 1u;
                        s1_bbs_on_packet(src, 0u, raw, rlen, now_ms);
                    }
                }
                rx->in  = 0u;
                rx->len = 0u;
            } else if (b & 0x80u) {
                /* Unexpected non-realtime status aborts SysEx */
                if (b < 0xF8u) {
                    rx->in  = 0u;
                    rx->len = 0u;
                }
            }
        }
    }
}

static void s1_handle_ext_midi_ump(uint32_t pkt, uint32_t now_ms) {
    uint8_t cin = (uint8_t)(pkt & 0x0Fu);
    if (cin < 0x08u) return;
    s1_midi_in_out_t out;
    s1_midi_in_process_ump(&g_midi_in, pkt, &g_s1_mixer, &g_s1_ui,
                           g_s1_ui.midi_conn_mask, s1h.midi_clk_on, now_ms, &out);
    if (out.bridge_port_mask && s1h_active()) {
        s1h_midi_send(out.bridge_port_mask, out.bridge_ump, out.bridge_coalesce != 0u);
    }
    if (out.bridge_trs) {
        s1_board_trs_midi_ump(out.bridge_ump);
    }
    if (out.fwd_rt) {
        if (out.fwd_rt == 0xF8u) {
            if (g_ext_clk_ticks < 24u) g_ext_clk_ticks++;
            g_ext_clk_last_ms = now_ms;
        }
        if (s1h_active()) s1h_midi_queue_rt(out.fwd_rt);
        s1_board_trs_midi_rt(out.fwd_rt);
    }
    if (out.bbs_dirty_mask) {
        g_hw_dirty_mask |= out.bbs_dirty_mask;
    }
}

static void s1_drain_usb_midi_bbs(uint32_t now_ms) {
    while (g_midi_rx_r != g_midi_rx_w) {
        uint32_t pkt = g_midi_rx_ring[g_midi_rx_r & (S1_MIDI_RX_RING_N - 1u)];
        g_midi_rx_r++;
        s1_sx_rx_feed_pkt(&g_usb_sx_rx, pkt, S1_BBS_SRC_MIDI, now_ms);
        if ((pkt & 0x0Fu) >= 0x08u) {
            g_midi_bbs_active = 0u;
            g_midi_sync_mask  = 0u;
        }
        s1_handle_ext_midi_ump(pkt, now_ms);
    }
}

static void s1_drain_ble_midi_bbs(uint32_t now_ms) {
    static uint8_t prev_ble_conn;
    uint32_t pkt;
    while (s1_ble_poll_rx(&pkt)) {
        s1_sx_rx_feed_pkt(&g_ble_sx_rx, pkt, S1_BBS_SRC_BLE, now_ms);
        s1_handle_ext_midi_ump(pkt, now_ms);
    }
    bool conn = s1_ble_is_connected();
    if (!conn) {
        if (prev_ble_conn) {
            s1_midi_in_clear_voc(&g_midi_in, &g_s1_ui, &g_s1_mixer);
            s1_midi_in_reset_clk(&g_midi_in);
        }
        g_ble_sx_rx.in   = 0u;
        g_ble_sx_rx.len  = 0u;
        g_ble_sync_mask  = 0u;
        g_ble_bbs_active = 0u;
    }
    prev_ble_conn = conn ? 1u : 0u;
}

#ifndef S1_NO_WIFI_OTA
/* ---------------- RAM-resident Wi-Fi OTA commit (zero XIP fetches) ---------------- */
static RAMFN void s1_ota_commit_ram(uint8_t *sec_buf,
                                    uint32_t stage_lo, uint32_t stage_hi,
                                    uint32_t stage2_lo, uint32_t stage2_hi,
                                    const uint32_t *offs, uint32_t num_slots) {
    uint32_t took = 0u;
    uint32_t cap1 = (stage_hi > stage_lo) ? ((stage_hi - stage_lo) >> 12) : 0u;
    __asm__ volatile("cli");
    for (uint32_t i = 0; i < num_slots; i++) {
        uint32_t off = offs[i];
        uint32_t src_off;
        bool src_ok;
        if (i < cap1) {
            src_off = stage_lo + (i << 12);
            src_ok = (src_off >= stage_lo && (src_off + 4096u) <= stage_hi);
        } else {
            uint32_t idx2 = i - cap1;
            src_off = stage2_lo + (idx2 << 12);
            src_ok = (stage2_hi > stage2_lo && src_off >= stage2_lo && (src_off + 4096u) <= stage2_hi);
        }
        if (off < 0x00004000u || off >= FL_APP_END || (off & 0xFFFu)) continue;
        if (!src_ok) continue;
        fm1_wdt_feed_inl();
        if (fl_read_ram(src_off, sec_buf, 4096u) != 0) fm1_core_reset();
        fm1_wdt_feed_inl();
        (void)fl_erase4k_ram(off, &took);
        fm1_wdt_feed_inl();
        for (uint32_t pg = 0; pg < 4096u; pg += 256u) {
            (void)fl_prog_ram(off + pg, sec_buf + pg, 256u, &took);
            fm1_wdt_feed_inl();
        }
    }
    fm1_core_reset();
}
#endif /* S1_NO_WIFI_OTA */

/* ---------------- CPU1 parallel DSP hooks ---------------- */
static int s1_c1_run_hook(s1_c1_job_fn fn, uint32_t arg) {
    return fm1_cpu1_run((fm1_cpu1_fn)fn, arg);
}
static int s1_c1_wait_hook(void) {
    return fm1_cpu1_wait();
}

/* ---------------- ISRs ---------------- */
/* ALNK0 CS4344 I2S DAC ISR (prio 3, 44.1 kHz / 256 frames = ~5.8 ms) */
void fm1_alnk0_irq(void) {
    uint8_t p = fm1_audio_pending();
    fm1_audio_ack_aux(p);
    if (p & FM1_AUDIO_HALF) {
        uint32_t half = fm1_audio_free_half();
        int32_t *dst = g_alnk_buf + half * S1_AUDIO_HALF_WORDS;
        uint32_t t0 = fm1_ticks();
        S1_FAR(s1_mixer_render)(&g_s1_mixer, dst, HALF_FRAMES);
        s1_diag_alnk_sample(&g_s1_diag, (fm1_ticks() - t0) / FM1_TICKS_PER_US);
        fm1_audio_ack_half();
    }
}
extern void isr_alnk0(void);

/* TIMER5 20 kHz ISR (prio 4, preempts ALNK0; lock-free SPSC producer for USB audio) */
void fm1_timer5_irq(void) {
    static uint32_t sub, last, acc;
    static uint8_t  init, div;
    uint32_t t = fm1_ticks();
    fm1_timer5_ack();
    if ((++div & 1u) != 0u) s1_board_tick_10khz();
    if (!init) {
        init = 1u;
        last = t;
    } else {
        uint32_t dt = t - last;
        last = t;
        acc += dt;
        while (acc >= 1000u * FM1_TICKS_PER_US) {
            acc -= 1000u * FM1_TICKS_PER_US;
            fm1_ms++;
        }
        if (s1h.run) {
            s1_diag_isr_sample(&g_s1_diag, dt / FM1_TICKS_PER_US);
        }
    }
    if (s1h_active()) {
        s1h_isr_poll();                 /* every tick (~50 us): multi-device ISO scheduler */
    } else if (++sub >= 10u) {
        sub = 0u;
        usb_poll();                     /* Device mode (2 kHz): MIDI + M-UPGRADE OTA */
    }
}
extern void isr_timer5(void);

/* ---------------- M-UPGRADE OTA hooks (keeps the WL82 device reflashable over USB) ---------------- */
static uint32_t ota_now_ms(void) { return fm1_ms; }
static void ota_idle(void) { fm1_wdt_feed(); }
static int ota_in_area(uint32_t off, uint32_t n) { return FL_IN(off, n, OTA_AREA, OTA_AREA + OTA_AREA_LEN); }
static int ota_erase(uint32_t off) {
    uint32_t took;
    if (!ota_in_area(off, 0x1000u) || (off & 0xFFFu)) return -8;
    return fl_erase4k(off, &took);
}
static int ota_prog(uint32_t off, const void *p, uint32_t n) {
    if (!ota_in_area(off, n)) return -8;
    return fl_write(off, p, n);
}
static int ota_fread(uint32_t off, void *p, uint32_t n) { return fl_read(off, p, n); }
static void ota_show(uint32_t step, int32_t code) {
    fm1_lcd_fill_rect(0, 212, 240, 20, 0x0000);
    if (step < 9u) {
        uint32_t w = (step > 6u ? 6u : step) * 40u;
        fm1_lcd_fill_rect(0, 212, w, 20, 0x07FF);
    } else {
        fm1_lcd_fill_rect(0, 212, 240, 20, code == 1 ? 0x07E0 : 0xF800);
    }
}
static void ota_commit(const uint8_t *parm) {
    s1_ble_stop();
    g_boot_guard.pending = 0;
    g_boot_guard.failed = 0;
    usb_detach();
    fm1_delay_ms(30);
    fm1_enter_update(parm);
}

static uint32_t s1_ota_service(void) {
    uint32_t d = ota_take();
    if (ota_hs(d)) ota_reply_identity(1);
    return d;
}

/* ---------------- UDP RPC callbacks ---------------- */
static uint32_t rpc_now_ms(void *ctx) { (void)ctx; return fm1_ms; }
static void rpc_set_mode(void *ctx, s1_poll_mode_t m) {
    (void)ctx;
    s1h_set_mode(m);
    s1_diag_log(&g_s1_diag, fm1_ms, "RPC MODE %s", s1_poll_mode_name(m));
}
static void rpc_rescan(void *ctx) {
    (void)ctx;
    s1h_rescan();
    s1_diag_log(&g_s1_diag, fm1_ms, "RPC RESCAN");
}
static void rpc_set_host(void *ctx, uint8_t on) {
    (void)ctx;
    s1h_set_role(on ? S1_USB_ROLE_AUTO : S1_USB_ROLE_DEVICE);
    s1_diag_log(&g_s1_diag, fm1_ms, "RPC HOST=%u", (unsigned)on);
}
static void rpc_reset_stats(void *ctx) {
    (void)ctx;
    s1_sched_reset_stats(&s1h_sched, fm1_ms);
}
static void rpc_start_cap(void *ctx, s1_poll_mode_t mode, uint16_t dur_s, uint8_t quiet) {
    (void)ctx;
    if (s1h_sched.mode != mode) s1h_set_mode(mode);
    s1_cap_start(&g_s1_diag, &s1h_sched, mode, dur_s, quiet, fm1_ms);
    if (quiet) {
        g_quiet_arm_ms = fm1_ms + 60u;
        if (!g_quiet_arm_ms) g_quiet_arm_ms = 1u;
    } else {
        g_quiet_arm_ms = 0u;
        s1_wifi_set_quiet(false);
    }
}
static int rpc_flash_read(void *ctx, uint32_t off, void *dst, uint32_t n) {
    (void)ctx;
    return fl_read(off, dst, n);
}
static int s1_board_trim_read(uint32_t off, void *dst, uint32_t len) {
    return fl_read(off, (uint8_t *)dst, len);
}

#ifndef S1_NO_WIFI_OTA
static bool s1_ota_stage_range_ok(uint32_t off, uint32_t n) {
    if (off >= S1_OTA_STAGE_LO && off <= S1_OTA_STAGE_HI && n <= (S1_OTA_STAGE_HI - off)) return true;
    if (S1_OTA_STAGE2_HI > S1_OTA_STAGE2_LO &&
        off >= S1_OTA_STAGE2_LO && off <= S1_OTA_STAGE2_HI && n <= (S1_OTA_STAGE2_HI - off)) return true;
    return false;
}

static int rpc_flash_erase4k(void *ctx, uint32_t off) {
    (void)ctx;
    if (!g_flash_ok || !s1_ota_stage_range_ok(off, S1_OTA_SECTOR_SIZE) ||
        (off & (S1_OTA_SECTOR_SIZE - 1u)) != 0u) {
        return -1;
    }
    uint32_t took = 0u;
    bool was_run = s1h_bus_lock();
    memset(g_alnk_buf, 0, sizeof(g_alnk_buf));
    __asm__ volatile("csync" ::: "memory");
    fm1_wdt_feed();
    int rc = fl_erase4k(off, &took);
    fm1_wdt_feed();
    s1h_bus_unlock(was_run);
    return rc;
}
static int rpc_flash_write(void *ctx, uint32_t off, const void *src, uint32_t n) {
    (void)ctx;
    if (!g_flash_ok || !src || n == 0u || !s1_ota_stage_range_ok(off, n)) {
        return -1;
    }
    bool was_run = s1h_bus_lock();
    fm1_wdt_feed();
    int rc = fl_write(off, src, n);
    fm1_wdt_feed();
    s1h_bus_unlock(was_run);
    return rc;
}
#endif /* S1_NO_WIFI_OTA */

typedef struct {
    bool usb_was_run;
} s1_flash_ctx_t;
static s1_flash_ctx_t g_flash_ctx;

static int store_fl_read(uint32_t off, uint8_t *dst, uint32_t len, void *ctx) {
    (void)ctx;
    return g_flash_ok ? fl_read(off, dst, len) : -1;
}
static int store_fl_erase4k(uint32_t off, void *ctx) {
    (void)ctx;
    uint32_t took = 0u;
    return g_flash_ok ? fl_erase4k(off, &took) : -1;
}
static int store_fl_write(uint32_t off, const uint8_t *src, uint32_t len, void *ctx) {
    (void)ctx;
    return g_flash_ok ? fl_write(off, src, len) : -1;
}
static void store_before_write(void *ctx) {
    ((s1_flash_ctx_t *)ctx)->usb_was_run = s1h_bus_lock();
}
static void store_after_write(void *ctx) {
    s1h_bus_unlock(((s1_flash_ctx_t *)ctx)->usb_was_run);
}
static void store_before_erase(void *ctx) {
    (void)ctx;
    /* Silence DAC DMA ring before IRQ-off NOR sector erase (~8-17 ms) */
    memset(g_alnk_buf, 0, sizeof(g_alnk_buf));
    __asm__ volatile("csync" ::: "memory");
}

static void s1_on_usb_ch_added(uint8_t ch, uint64_t dev_id) {
    bool loaded = s1_store_apply_channel(&g_s1_store, &g_s1_mixer, ch, dev_id);
    s1_store_sync_clean(&g_s1_store, &g_s1_mixer, &s1h_sched);
    if (ch < S1_MAX_CH) g_hw_dirty_mask |= (uint8_t)(1u << ch);
    g_diag_dirty = 1u;
    if (loaded) {
        s1_diag_log(&g_s1_diag, fm1_ms, "CH%u RESTORED %08lx",
                    (unsigned)(ch + 1u), (unsigned long)(dev_id & 0xFFFFFFFFu));
    }
}

static void s1_on_usb_ch_removing(uint8_t ch, uint64_t dev_id) {
    if (dev_id != 0ULL && s1_store_capture_if_changed(&g_s1_store, &g_s1_mixer, ch, dev_id)) {
        g_s1_store.profile_dirty = 1u;
        g_s1_store.dirty         = 1u;
    }
    if (g_s1_mixer.voc_ch == (int8_t)ch) {
        for (uint8_t v = 0; v < S1_VOC_VOICES; v++) g_s1_mixer.voc_notes[v] = 0u;
        s1_voc_reset_state(&g_s1_mixer.voc_st);
    }
    s1_mixer_reset_channel(&g_s1_mixer, ch);
    if (ch < S1_MAX_CH) g_hw_dirty_mask |= (uint8_t)(1u << ch);
    g_diag_dirty = 1u;
}

static void s1_on_usb_ch_removed(void) {
    s1_store_sync_clean(&g_s1_store, &g_s1_mixer, &s1h_sched);
    g_diag_dirty = 1u;
}

static void s1_on_usb_midi_added(uint8_t port_idx, uint64_t dev_id, const char *name) {
    (void)name;
    if (port_idx >= S1_MIDI_PORTS) return;
    bool loaded = s1_store_apply_midi(&g_s1_store, &g_s1_ui.midi, port_idx, dev_id);
    s1h_midi_set_clk_mask(s1_midi_ctrl_clk_mask(&g_s1_ui.midi));
    g_hw_dirty_mask |= (uint16_t)(1u << (6u + port_idx));
    g_diag_dirty = 1u;
    if (loaded) {
        s1_diag_log(&g_s1_diag, fm1_ms, "MIDI P%u RESTORED %08lx",
                    (unsigned)(port_idx + 1u), (unsigned long)(dev_id & 0xFFFFFFFFu));
    }
}

static void s1_on_usb_midi_removing(uint8_t port_idx, uint64_t dev_id) {
    if (port_idx >= S1_MIDI_PORTS) return;
    if (dev_id != 0ULL && s1_store_capture_midi_if_changed(&g_s1_store, &g_s1_ui.midi, port_idx, dev_id)) {
        g_s1_store.midi_profile_dirty = 1u;
        g_s1_store.dirty              = 1u;
    }
    s1_midi_port_reset(&g_s1_ui.midi.port[port_idx]);
    s1h_midi_set_clk_mask(s1_midi_ctrl_clk_mask(&g_s1_ui.midi));
    g_hw_dirty_mask |= (uint16_t)(1u << (6u + port_idx));
    g_diag_dirty = 1u;
}

static int s1_commit_store(uint32_t now_ms) {
    if (!g_flash_ok) return -1;
    s1_store_capture_all(&g_s1_store, &g_s1_mixer, &s1h_sched);
    int rc = s1_store_save(&g_s1_store);
    if (rc == 0 && (g_s1_ui.scenes_dirty || !g_s1_store.scene_valid)) {
        rc = s1_store_save_scenes(&g_s1_store, g_s1_ui.scenes);
        if (rc == 0) g_s1_ui.scenes_dirty = 0u;
    }
    if (rc == 0) {
        s1_midi_port_info_t minfos[S1_MIDI_PORTS];
        s1h_fill_midi_ports(minfos);
        s1_store_capture_midi_all(&g_s1_store, &g_s1_ui.midi, minfos);
        if (g_s1_ui.midi.dirty || g_s1_store.midi_dirty ||
            g_s1_store.midi_profile_dirty || !g_s1_store.midi_valid) {
            rc = s1_store_save_midi(&g_s1_store);
            if (rc == 0) g_s1_ui.midi.dirty = 0u;
        }
    }
    if (rc == 0) {
        g_s1_store.last_save_ms = now_ms;
        s1_store_mark_clean(&g_s1_store, &g_s1_mixer, &s1h_sched);
        s1_diag_log(&g_s1_diag, now_ms, "FLASH SAVED #%lu S%u.%u",
                    (unsigned long)g_s1_store.seq,
                    (unsigned)g_s1_store.active_sec,
                    (unsigned)g_s1_store.active_slot);
    } else {
        s1_diag_log(&g_s1_diag, now_ms, "FLASH SAVE ERR %d", rc);
    }
    return rc;
}
#define S1_P3_CHG_READ   0x19u
#define S1_P3_LDO5V_CON  0xA1u
static uint8_t  g_p3_ldo5v_con;
static uint8_t  g_p3_chg_read;
static uint32_t g_p3_pwr_ms;
static uint8_t  g_p3_pwr_init;

static void s1_poll_pwr_regs(uint32_t now_ms) {
    if (g_p3_pwr_init && (uint32_t)(now_ms - g_p3_pwr_ms) < 250u) return;
    g_p3_pwr_ms    = now_ms;
    g_p3_pwr_init  = 1u;
    g_p3_ldo5v_con = fm1_p33_read(S1_P3_LDO5V_CON);
    g_p3_chg_read  = fm1_p33_read(S1_P3_CHG_READ);
}

static uint8_t s1_read_pb1_state(void) {
    /* Strictly read-only inspection of PB1 (never touch DIR/OUT/PD; 8 s low resets WL82!) */
    uint8_t s = 0u;
    if ((FM1_PR(FM1_PB, FM1_IN)  >> 1) & 1u) s |= 0x01u;
    if ((FM1_PR(FM1_PB, FM1_DIR) >> 1) & 1u) s |= 0x02u;
    if ((FM1_PR(FM1_PB, FM1_DIE) >> 1) & 1u) s |= 0x04u;
    if ((FM1_PR(FM1_PB, FM1_PU)  >> 1) & 1u) s |= 0x08u;
    if ((FM1_PR(FM1_PB, FM1_PD)  >> 1) & 1u) s |= 0x10u;
    return s;
}

static uint8_t s1_detect_usb_vbus(void) {
    return (uint8_t)((usb.config != 0u) ||
                     ((g_p3_ldo5v_con & 0x20u) != 0u) ||
                     (s1_board_usb_charging() != 0u));
}

static void rpc_get_hw(void *ctx, s1_hw_info_t *out) {
    (void)ctx;
    s1_poll_pwr_regs(fm1_ms);
    out->host_on     = s1h.on;
    out->run         = s1h.run;
    out->hub_found   = s1h.hub_found;
    out->hub_ports   = s1h.hub_ports;
    out->probed      = s1h.probed;
    out->rejected    = s1h.rejected;
    out->flash_ok    = g_flash_ok;
    out->flash_jedec = g_flash_jedec;
    out->wifi_ip     = g_s1w.ip;
    out->wifi_rssi   = g_s1w.rssi;
    out->wifi_state  = s1_wifi_status_str();
    out->last_err    = s1h.last_err;
    out->version     = S1_VERSION;
    out->batt_raw    = s1_board_battery_raw();
    out->batt_pct    = s1_board_battery_pct();
    out->ldo5v_con   = g_p3_ldo5v_con;
    out->chg_read    = g_p3_chg_read;
    out->pb1_state   = s1_read_pb1_state();
    out->usb_vbus    = s1_detect_usb_vbus();
    if (s1h.on && !s1h.run) {
        out->sie_devctl = (uint8_t)sie_rd(S1H_S_DEVCTL);
        out->sie_power  = (uint8_t)sie_rd(S_POWER);
        out->sie_rxcsr1 = (uint8_t)fm1_usb_line();
    }
}
static void rpc_defer_act(void *ctx, s1_deferred_act_t act) {
    (void)ctx;
    g_defer_act = act;
    g_defer_at_ms = fm1_ms + 80u;
    if (!g_defer_at_ms) g_defer_at_ms = 1u;
}
static void rpc_wifi_tune(void *ctx, int rate_idx, int lock, int mss, int wnd,
                          int reset_cnts, s1_wifi_bench_info_t *out) {
    (void)ctx;
    s1_wifi_tune(rate_idx, lock, mss, wnd, reset_cnts, out);
}
static void rpc_wifi_bench(void *ctx, uint32_t dst_ip, uint16_t dst_port,
                           uint16_t pkt_len, uint32_t kbps, uint16_t dur_s) {
    (void)ctx;
    s1_wifi_start_bench(dst_ip, dst_port, pkt_len, kbps, dur_s);
}

/* ---------------- Display ---------------- */
static uint32_t g_band_h1[S1_TFT_BANDS];
static uint32_t g_band_h2[S1_TFT_BANDS];
static uint8_t  g_bands_valid;

typedef void (*s1_band_draw_fn)(uint16_t *fb, void *ctx);

static void s1_render_and_flush_bands(s1_band_draw_fn draw_fn, void *ctx,
                                      bool poll_wifi, bool force_all) {
    for (uint16_t b = 0u; b < S1_TFT_BANDS; b++) {
        uint16_t row = (uint16_t)(b * S1_TFT_BAND_H);
        s1_fb_set_band((int)row, (int)S1_TFT_BAND_H);
        draw_fn(g_fb_band, ctx);
        const uint32_t *wp = (const uint32_t *)(const void *)g_fb_band;
        uint32_t words = ((uint32_t)S1_FB_W * S1_TFT_BAND_H) / 2u;
        uint32_t h1 = 2166136261u;
        uint32_t h2 = 0x9E3779B9u;
        for (uint32_t i = 0u; i < words; i++) {
            uint32_t v = wp[i];
            h1 = (h1 ^ v) * 16777619u;
            h2 = ((h2 << 5) | (h2 >> 27)) ^ (v + i);
        }
        if (force_all || !g_bands_valid || h1 != g_band_h1[b] || h2 != g_band_h2[b]) {
            g_band_h1[b] = h1;
            g_band_h2[b] = h2;
            if (fm1_lcd_blit(0, row, S1_FB_W, S1_TFT_BAND_H,
                             g_fb_band,
                             (uint32_t)S1_FB_W * S1_TFT_BAND_H) != 0) {
                g_bands_valid = 0u;
                s1_fb_reset_band();
                return;
            }
            if (poll_wifi) {
                s1_service_midi_clock_and_arp(fm1_ms);
                s1_wifi_poll();
                s1_usb_ncm_service();
            }
        }
    }
    s1_fb_reset_band();
    g_bands_valid = 1u;
}

static void draw_fault_band(uint16_t *fb, void *ctx) {
    const fm1_crash_t *c = (const fm1_crash_t *)ctx;
    char line[40];
    s1_fill(fb, 0, 0, S1_FB_W, S1_FB_H, s1_rgb(128, 0, 0));
    s1_text(fb, 12, 10, "SUM-1 FAULT", 0xFFFFu, 2);
    if (c) {
        snprintf(line, sizeof(line), "VEC %u", (unsigned)c->vec);         s1_text(fb, 12, 50, line, 0xFFFFu, 1);
        snprintf(line, sizeof(line), "PC  %08x", (unsigned)c->pc);        s1_text(fb, 12, 62, line, 0xFFFFu, 1);
        snprintf(line, sizeof(line), "UP  %u MS", (unsigned)c->uptime_ms); s1_text(fb, 12, 74, line, 0xFFFFu, 1);
    }
    s1_text(fb, 12, 210, "REBOOTING...", 0xFFFFu, 1);
}

#ifndef S1_NO_WIFI_OTA
static void draw_ota_band(uint16_t *fb, void *ctx) {
    (void)ctx;
    s1_fill(fb, 0, 0, S1_FB_W, S1_FB_H, s1_rgb(8, 24, 32));
    s1_text(fb, 12, 80, "WIFI OTA FLASHING", s1_rgb(40, 220, 175), 2);
    s1_text(fb, 12, 114, "DO NOT POWER OFF...", 0xFFFFu, 1);
}
#endif

static void draw_splash_band(uint16_t *fb, void *ctx) {
    uint32_t elapsed_ms = *(const uint32_t *)ctx;
    (void)s1_splash_render(fb, elapsed_ms);
}

typedef struct {
    const s1_sys_status_t *sys;
    uint32_t               now;
} s1_ui_band_ctx_t;

static void draw_ui_band(uint16_t *fb, void *ctx) {
    const s1_ui_band_ctx_t *uc = (const s1_ui_band_ctx_t *)ctx;
    s1_ui_render(&g_s1_ui, fb, &g_s1_mixer, &s1h_sched, uc->sys, uc->now);
}

static void s1_fault(const fm1_crash_t *c) {
    if (!g_display_ready) {
        fm1_lcd_init();
        fm1_lcd_backlight(1);
    }
    s1_render_and_flush_bands(draw_fault_band, (void *)c, false, true);
    for (uint32_t i = 0; i < 30u; i++) {
        fm1_wdt_feed();
        fm1_delay_ms(100);
    }
    fm1_reboot();
}
static void fm1_fault(const fm1_crash_t *c) { s1_fault(c); }

static void s1_fill_sys_status(s1_sys_status_t *sys) {
    memset(sys, 0, sizeof(*sys));
    s1_poll_pwr_regs(fm1_ms);
    sys->usb_role     = s1h.role;
    sys->usb_in_host  = s1h.on;
    sys->usb_dev_conn = (uint8_t)(!s1h.on && usb.config != 0u);
    sys->usb_vbus     = s1_detect_usb_vbus();
    sys->ncm_ready    = (uint8_t)(!s1h_active() && usb_ncm_ready() != 0);
    sys->hub_found    = s1h.hub_found;
    sys->hub_ports    = s1h.hub_ports;
    sys->probed       = s1h.probed;
    sys->usb_run      = s1h.run;
    sys->midi_clk_on  = s1h.midi_clk_on;
    sys->midi_out_cnt = s1h_midi_active_count();
    s1h_fill_midi_ports(sys->midi_ports);
    s1h_fill_audio_out_ports(sys->audio_out);
    if (s1h.audio_tx_idx_p1 >= 1u && s1h.audio_tx_idx_p1 <= S1_MAX_CH) {
        const s1h_audio_out_t *ao = &s1h.audio_out[s1h.audio_tx_idx_p1 - 1u];
        sys->send_active    = (ao->used && !ao->disabled) ? 1u : 0u;
        sys->send_host_ep   = ao->host_ep;
        sys->send_tx_pkts_s = ao->pkts_per_s;
        sys->send_tx_errs_s = ao->errs_per_s;
    }
    if (g_s1_mixer.send.dst >= 1u && g_s1_mixer.send.dst <= S1_MAX_CH) {
        sys->send_quarantined = sys->audio_out[g_s1_mixer.send.dst - 1u].quarantined;
    }
    sys->usb_err      = s1h.last_err;

    sys->wifi_mode    = s1_wifi_get_mode();
    sys->wifi_link    = s1_wifi_get_link();
    sys->wifi_clients = s1_wifi_client_count();
    sys->wifi_rssi    = g_s1w.rssi;
    sys->wifi_ip_str  = s1_wifi_status_str();
    sys->wifi_err_str = s1_wifi_status_str();

    sys->ble_enabled       = g_ble_boot_started ? (uint8_t)(s1_ble_is_enabled() ? 1u : 0u)
                                                : g_s1_store.ble_enabled;
    sys->ble_connected     = (uint8_t)(s1_ble_is_connected() ? 1u : 0u);
    sys->ble_is_central    = (uint8_t)(s1_ble_is_central() ? 1u : 0u);
    sys->ble_cen_phase     = (uint8_t)g_ble_ctrl.phase;
    sys->ble_scan_paused   = g_ble_ctrl.scan_paused;
    sys->ble_has_last      = s1_ble_ctrl_has_last(&g_ble_ctrl) ? 1u : 0u;
    sys->ble_sel_last      = (g_ble_ctrl.store.sel == S1_BLE_SEL_LAST) ? 1u : 0u;
    sys->ble_scan_cnt      = g_ble_ctrl.visible_cnt;
    sys->ble_passkey_valid = g_ble_ctrl.passkey_valid;
    sys->ble_passkey       = g_ble_ctrl.passkey;
    memcpy(sys->ble_peer_name, g_ble_ctrl.peer_name, sizeof(sys->ble_peer_name));
    s1_ble_ctrl_last_name(&g_ble_ctrl, sys->ble_last_name);
    memcpy(sys->ble_status_msg, g_ble_ctrl.status_msg, sizeof(sys->ble_status_msg));
    memcpy(sys->ble_scan_list, g_ble_ctrl.visible, sizeof(sys->ble_scan_list));
    sys->pad_led_level     = g_s1_store.pad_led_level;
    sys->scene_glide       = g_s1_store.scene_glide;
    sys->scene_flags       = s1_ui_scene_flags(&g_s1_ui, &g_s1_mixer, g_s1_store.pad_led_level);
    sys->ble_name          = s1_ble_name();

    sys->battery_pct  = s1_board_battery_pct();
    sys->isr_max_us   = g_s1_diag.isr_max_us;
    sys->isr_overruns = g_s1_diag.isr_overruns;
    sys->alnk_max_us  = g_s1_diag.alnk_max_us;
    sys->board_id     = (uint8_t)S1_BOARD_ID;
    sys->fader_bank   = g_s1_ui.fader_bank;
    sys->ui_screen    = (uint8_t)g_s1_ui.screen;
    sys->edit_page    = g_s1_ui.edit_page;
    sys->version      = S1_VERSION;
}

static void s1_run_deferred_action(void) {
    s1_deferred_act_t act = g_defer_act;
    g_defer_act = S1_ACT_NONE;
    g_defer_at_ms = 0u;
    if (act == S1_ACT_REBOOT) {
        s1_ble_stop();
        s1w_radio_gate_off();
        s1h_detach();
        fm1_usb_off();
        fm1_reboot();
    } else if (act == S1_ACT_UBOOT) {
        s1_ble_stop();
        s1w_radio_gate_off();
        s1h_detach();
        fm1_usb_off();
        g_boot_guard.pending = 0;
        g_boot_guard.failed = 0;
        fm1_enter_uboot();
#ifndef S1_NO_WIFI_OTA
    } else if (act == S1_ACT_OTA_COMMIT) {
        s1_render_and_flush_bands(draw_ota_band, NULL, false, true);
        s1_ble_stop();
        s1w_radio_gate_off();
        s1h_detach();
        fm1_usb_off();
        fm1_cpu1_stop();
        g_boot_guard.pending = 0;
        g_boot_guard.failed = 0;
        FL_FAR(s1_ota_commit_ram)(g_ota_sec_buf,
                                  g_s1_rpc.ota.stage_lo, g_s1_rpc.ota.stage_hi,
                                  g_s1_rpc.ota.stage2_lo, g_s1_rpc.ota.stage2_hi,
                                  g_s1_rpc.ota.slot_off, g_s1_rpc.ota.num_slots);
#endif
    }
}

/* ---------------- Main ---------------- */
static void s1_main(void) {
    fm1_vdc14_raise(7u);
    fm1_sysvdd_raise(15u);
    fm1_power_stock();
    fm1_clock_stock();

    g_flash_jedec = fl_jedec();
    g_flash_ok = S1_FLASH_JEDEC_OK(g_flash_jedec);
    if (g_flash_ok) {
        fl_plain_window_init();
        ota_boot_cleanup();
    }

    fm1_lcd_init();
    fm1_lcd_fill_rect(0, 0, 240, 240, 0x0000u);
    fm1_lcd_backlight(1);
    g_display_ready = true;
    s1_board_init(s1_board_trim_read);
    {
        static const uint8_t k_ncm_host_mac[6] = { 0x02u, 0x53u, 0x55u, 0x4Du, 0x31u, 0x02u };
        usb_ncm_set_mac(k_ncm_host_mac);
    }
    usb_start();

    s1_mixer_init(&g_s1_mixer);
    s1_ui_init(&g_s1_ui);
    s1_diag_init(&g_s1_diag);
    s1_sched_init(&s1h_sched, S1_POLL_BULK_EMU);

    static const s1_store_io_t k_store_io = {
        .read         = store_fl_read,
        .erase4k      = store_fl_erase4k,
        .write        = store_fl_write,
        .before_write = store_before_write,
        .after_write  = store_after_write,
        .before_erase = store_before_erase,
        .ctx          = &g_flash_ctx,
    };
    s1_store_init(&g_s1_store, &k_store_io);
    if (g_flash_ok && s1_store_load(&g_s1_store)) {
        s1_store_apply_master(&g_s1_store, &g_s1_mixer);
        g_s1_ui.scene_glide = g_s1_store.scene_glide;
        s1_board_set_pad_brightness(g_s1_store.pad_led_level);
    }
    if (g_flash_ok) {
        (void)s1_store_load_scenes(&g_s1_store, g_s1_ui.scenes);
        (void)s1_store_load_midi(&g_s1_store);
    }
    s1_ble_ctrl_init(&g_ble_ctrl, &k_s1_ble_ops, NULL, g_s1_store.ble_dev_raw);
    s1_store_mark_clean(&g_s1_store, &g_s1_mixer, &s1h_sched);
    snprintf(s1h.last_err, sizeof(s1h.last_err), "-");

    /* Start CPU1 second core before audio & timer ISRs (while interrupts are off). */
    extern char _etext[];
    uint32_t build_id = (uint32_t)(uintptr_t)_etext ^ 0x53310000u;
    for (const char *vp = S1_VERSION; *vp; vp++) {
        build_id = (build_id * 33u) ^ (uint32_t)(uint8_t)*vp;
    }
    fm1_cpu1_bar_build(build_id);
    int c1_rc = fm1_cpu1_start();
    if (c1_rc == 0) {
        s1_mixer_set_cpu1_hooks(s1_c1_run_hook, s1_c1_wait_hook);
    }

    /* Start ALNK0 CS4344 44.1 kHz DAC DMA (prio 3) + TIMER5 20 kHz USB / 10 kHz Input ISR (prio 4)
     * BEFORE locking the top-of-RAM vector table. */
    (void)fm1_audio_init_checked(g_alnk_buf,
                                 (uint32_t)(sizeof(g_alnk_buf) / sizeof(g_alnk_buf[0])),
                                 S1_AUDIO_HALF_WORDS, FM1_AUDIO_RATE, isr_alnk0, 3);
    fm1_timer5_start(isr_timer5, 4);
    fm1_guard_lock_top();
    g_top_locked = true;
    fm1_irq_enable_all();

    static const s1_rpc_ops_t k_rpc_ops = {
        .now_ms        = rpc_now_ms,
        .set_mode      = rpc_set_mode,
        .rescan        = rpc_rescan,
        .set_host      = rpc_set_host,
        .reset_stats   = rpc_reset_stats,
        .start_cap     = rpc_start_cap,
        .flash_read    = rpc_flash_read,
#ifndef S1_NO_WIFI_OTA
        .flash_erase4k = rpc_flash_erase4k,
        .flash_write   = rpc_flash_write,
#else
        .flash_erase4k = NULL,
        .flash_write   = NULL,
#endif
        .get_hw        = rpc_get_hw,
        .defer_act     = rpc_defer_act,
        .wifi_tune     = rpc_wifi_tune,
        .wifi_bench    = rpc_wifi_bench,
    };
    static const s1_net_cb_t k_wifi_net_cb = {
        .on_ws_packet       = s1_wifi_ws_cb,
        .on_wifi_provision  = s1_net_wifi_provision_cb,
        .on_get_status_json = s1_net_status_json_cb,
        .on_rec_start       = s1_net_rec_start_cb,
        .on_rec_stop        = s1_net_rec_stop_cb,
        .on_rec_avail       = s1_net_rec_avail_cb,
        .on_rec_peek        = s1_net_rec_peek_cb,
        .on_rec_consume     = s1_net_rec_consume_cb,
        .ctx                = (void *)1,
    };
    static const s1_net_cb_t k_ncm_net_cb = {
        .on_ws_packet       = s1_ncm_ws_cb,
        .on_wifi_provision  = s1_net_wifi_provision_cb,
        .on_get_status_json = s1_net_status_json_cb,
        .on_rec_start       = s1_net_rec_start_cb,
        .on_rec_stop        = s1_net_rec_stop_cb,
        .on_rec_avail       = s1_net_rec_avail_cb,
        .on_rec_peek        = s1_net_rec_peek_cb,
        .on_rec_consume     = s1_net_rec_consume_cb,
        .ctx                = NULL,
    };
    static const uint8_t k_ncm_dev_mac[6] = { 0x02u, 0x53u, 0x55u, 0x4Du, 0x31u, 0x01u };
    s1_usb_ncm_init(&g_s1_ncm, k_ncm_dev_mac, 80u, &k_ncm_net_cb, s1_ncm_eth_tx, NULL);

#ifndef S1_NO_WIFI_OTA
    s1_rpc_init(&g_s1_rpc, &s1h_sched, &g_s1_diag,
                g_ota_sec_buf, S1_OTA_STAGE_LO, S1_OTA_STAGE_HI, &k_rpc_ops, NULL);
    s1_rpc_set_ota_stage2(&g_s1_rpc, S1_OTA_STAGE2_LO, S1_OTA_STAGE2_HI);
#else
    s1_rpc_init(&g_s1_rpc, &s1h_sched, &g_s1_diag,
                NULL, 0u, 0u, &k_rpc_ops, NULL);
#endif
    s1_wifi_init(&g_s1_rpc, &k_wifi_net_cb);
    s1_diag_log(&g_s1_diag, fm1_ms, "BOOT %s FL=%06x C1=%s(%u)", S1_VERSION,
                (unsigned)g_flash_jedec, fm1_cpu1_on ? "ON" : "OFF", (unsigned)fm1_cpu1_gave_up);
    if (g_s1_store.has_valid) {
        s1_diag_log(&g_s1_diag, fm1_ms, "STORE #%lu S%u.%u BPM=%u",
                    (unsigned long)g_s1_store.seq,
                    (unsigned)g_s1_store.active_sec,
                    (unsigned)g_s1_store.active_slot,
                    (unsigned)g_s1_mixer.bpm);
    }

    /* Default to AUTO (USB Host with automatic PC Device fallback) and MIDI Clock MASTER */
    s1_midi_in_init(&g_midi_in);
    s1h.role          = S1_USB_ROLE_AUTO;
    s1h.midi_clk_on   = S1_MCLK_MASTER;
    s1h.midi_clk_mask = 0x0Fu;
    s1_bbs_shadow_capture(&g_bbs_shadow);
    bool     splash_active    = true;
    uint32_t splash_start_ms  = fm1_ms;
    uint32_t splash_draw_ms   = splash_start_ms;
    uint16_t splash_prev_btns = 0u;
    uint32_t splash_prev_keys = 0u;
    s1_board_poll_splash_keys(&splash_prev_btns, &splash_prev_keys);
    uint32_t splash_el0 = 0u;
    s1_render_and_flush_bands(draw_splash_band, &splash_el0, true, true);
    s1_board_flush_post_lcd();

    uint32_t t0 = fm1_ms;
    while ((uint32_t)(fm1_ms - t0) < 1500u) {
        uint32_t snow = fm1_ms;
        fm1_wdt_feed();
        usb_retry(snow);
        while (s1_ota_service()) {}
        if (splash_active) {
            uint16_t btns = 0u;
            uint32_t keys = 0u;
            s1_board_poll_splash_keys(&btns, &keys);
            uint16_t new_btns = (uint16_t)(btns & (uint16_t)(~splash_prev_btns));
            uint32_t new_keys = keys & (~splash_prev_keys);
            splash_prev_btns = btns;
            splash_prev_keys = keys;
            if (new_btns != 0u || new_keys != 0u) {
                splash_active = false;
                g_s1_ui.prev_buttons = btns;
                g_s1_ui.prev_keys    = keys;
            } else if ((uint32_t)(snow - splash_draw_ms) >= 33u) {
                splash_draw_ms = snow;
                uint32_t el = (uint32_t)(snow - splash_start_ms);
                if (el >= S1_SPLASH_DURATION_MS) {
                    splash_active = false;
                } else {
                    s1_render_and_flush_bands(draw_splash_band, &el, true, false);
                    s1_board_flush_post_lcd();
                }
            }
        }
        if (usb.config != 0u) break;
        fm1_delay_ms(5);
    }
    if (usb.config != 0u) {
        s1h.auto_dev = 1u;
        snprintf(s1h.last_err, sizeof(s1h.last_err), "PC DEVICE");
        s1_diag_log(&g_s1_diag, fm1_ms, "BOOT -> PC DEVICE");
    } else {
        s1h_switch(1u);
    }

    uint32_t last_ctrl_ms     = 0u;
    uint32_t last_draw_ms     = splash_active ? splash_draw_ms : (fm1_ms - 66u);
    uint32_t last_stats_ms    = 0u;
    uint32_t last_meters_ms   = 0u;
    uint32_t last_diag_ms     = 0u;
    uint32_t last_wdt_ms      = fm1_ms;
    uint32_t last_ui_act_ms   = fm1_ms;
    uint16_t prev_act_btns    = 0u;
    uint16_t prev_act_pads    = 0u;
    uint8_t  prev_act_ebtns   = 0u;
    uint32_t prev_act_keys    = 0u;
    uint64_t prev_act_ekeys   = 0ULL;
    uint8_t  prev_act_mp      = 0u;
    uint8_t  prev_act_fad[S1_MAX_CH] = { 0u };
    g_last_trs_clk_seq = s1h.trs_clk_seq;
    g_last_clk_ms      = fm1_ms;
    g_dev_clk_acc      = 0u;
    g_ext_clk_ticks    = 0u;
    g_ext_clk_last_ms  = 0u;
    uint8_t  prev_usb_dev_on  = 0u;

    for (;;) {
        uint32_t now = fm1_ms;
        if ((uint32_t)(now - last_wdt_ms) >= 50u) {
            last_wdt_ms = now;
            fm1_wdt_feed();
        }
        s1h_task(now);

        s1_service_midi_clock_and_arp(now);
        s1_board_trs_midi_poll();

        if (!s1h_active()) {
            usb_retry(now);
            mi_r = mi_w;
            midi_in_overflow = 0u;
            while (s1_ota_service()) fm1_wdt_feed();
            bool dev_on = (usb.config && !usb.suspended && !usb.ota_req);
            if (!dev_on) {
                if (prev_usb_dev_on) {
                    s1_midi_in_clear_voc(&g_midi_in, &g_s1_ui, &g_s1_mixer);
                    s1_midi_in_reset_clk(&g_midi_in);
                }
                g_midi_bbs_active = 0u;
                g_midi_sync_mask  = 0u;
            } else {
                s1_drain_usb_midi_bbs(now);
            }
            prev_usb_dev_on = dev_on ? 1u : 0u;
            if (usb.uboot_req) {
                s1_ble_stop();
                usb_detach();
                fm1_delay_ms(30);
                fm1_enter_uboot();
            }
            if (usb.ota_req) {
                usb.ota_req = 0;
                s1_ble_stop();
                if (g_flash_ok) ota_session();
            }
        } else {
            g_midi_rx_r = g_midi_rx_w;
            g_usb_sx_rx.in  = 0u;
            g_usb_sx_rx.len = 0u;
            g_midi_bbs_active = 0u;
            g_midi_sync_mask  = 0u;
        }

        if (!g_boots_ok && now > 2000u) {
            g_boots_ok = 1u;
            g_boot_guard.pending = 0;
            g_boot_guard.failed = 0;
            if (!g_ble_boot_started) {
                g_ble_boot_started = 1u;
                if (g_s1_store.ble_enabled) {
                    s1w_init_mac();
                    s1_ble_set_enabled(true, g_s1w.mac);
                }
            }
        }

        /* Timed Phase 0 capture tick & RF quiet-window management */
        if (g_quiet_arm_ms && (int32_t)(now - g_quiet_arm_ms) >= 0) {
            g_quiet_arm_ms = 0u;
            if (g_s1_diag.cap.state == S1_CAP_RUNNING && g_s1_diag.cap.quiet) {
                s1_wifi_set_quiet(true);
            }
        }
        if (s1_cap_tick(&g_s1_diag, &s1h_sched, now)) {
            g_quiet_arm_ms = 0u;
            s1_wifi_set_quiet(false);
        }

        /* Cooperative Wi-Fi + USB CDC-NCM + BLE-MIDI + paced BBS snapshot sync */
        s1_usb_ncm_service();
        s1_wifi_poll();
        s1_drain_ble_midi_bbs(now);
        {
            uint32_t trs_pkt;
            while (s1_board_trs_midi_rx_poll(&trs_pkt)) {
                s1_handle_ext_midi_ump(trs_pkt, now);
            }
        }
        s1_bbs_pump_sync(now);

        if (g_defer_act != S1_ACT_NONE && (int32_t)(now - g_defer_at_ms) >= 0) {
            s1_run_deferred_action();
        }

        /* 30 Hz control, ADC, meter decay, and matrix LED update */
        if ((uint32_t)(now - last_ctrl_ms) >= 33u) {
            last_ctrl_ms = now;
            s1_ble_set_fast_adv(now < 60000u || g_s1_ui.screen == S1_SCR_GLO);
            {
                bool rec_busy = s1_mini_tcp_is_recording(&g_s1w.tcp) ||
                                (!s1h_active() && s1_mini_tcp_is_recording(&g_s1_ncm.tcp));
                bool ble_chg = false, ble_paired = false;
                s1_ble_ctrl_poll(&g_ble_ctrl, now, g_ble_boot_started && s1_ble_is_enabled(),
                                 (g_s1_ui.screen == S1_SCR_GLO && g_s1_ui.ble_devs_open != 0u),
                                 rec_busy, g_s1_store.ble_dev_raw, &ble_chg, &ble_paired);
                if (ble_chg) {
                    (void)s1_store_poll_dirty(&g_s1_store, &g_s1_mixer, &s1h_sched);
                    g_s1_ui.save_dirty = g_s1_store.dirty;
                }
                if (ble_paired) {
                    s1_ui_hud(&g_s1_ui, "BLE PAIRED (SAVE)", now);
                }
            }

            s1_input_t in;
            s1_board_poll_input(&in, now, g_s1_mixer.master_vol, g_s1_ui.screen != S1_SCR_MIDI);
            {
                bool ui_act = (in.buttons != prev_act_btns) ||
                              (in.ext_btns != prev_act_ebtns) ||
                              (in.pads != prev_act_pads) ||
                              (in.keys != prev_act_keys) ||
                              (in.ext_keys != prev_act_ekeys);
                for (uint32_t e = 0u; e < S1_ENC_COUNT; e++) {
                    if (in.enc[e] != 0) ui_act = true;
                }
                if (in.master_pot_valid) {
                    int32_t dm = (int32_t)in.master_pot - (int32_t)prev_act_mp;
                    if (dm >= 2 || dm <= -2) {
                        prev_act_mp = in.master_pot;
                        ui_act = true;
                    }
                }
                for (uint32_t c = 0u; c < S1_MAX_CH; c++) {
                    if (in.fader_valid_mask & (1u << c)) {
                        int32_t df = (int32_t)in.faders[c] - (int32_t)prev_act_fad[c];
                        if (df >= 2 || df <= -2) {
                            prev_act_fad[c] = in.faders[c];
                            ui_act = true;
                        }
                    }
                }
                prev_act_btns  = in.buttons;
                prev_act_ebtns = in.ext_btns;
                prev_act_pads  = in.pads;
                prev_act_keys  = in.keys;
                prev_act_ekeys = in.ext_keys;
                if (ui_act) {
                    last_ui_act_ms = now;
                    if ((uint32_t)(now - last_draw_ms) >= 33u) {
                        last_draw_ms = now - 250u;
                    }
                }
            }

            s1_sys_status_t sys;
            s1_fill_sys_status(&sys);

            bool splash_consumed_press = false;
            if (splash_active) {
                uint16_t new_btns = (uint16_t)(in.buttons & (uint16_t)(~splash_prev_btns));
                uint32_t new_keys = in.keys & (~splash_prev_keys);
                splash_prev_btns = in.buttons;
                splash_prev_keys = in.keys;
                if (new_btns != 0u || new_keys != 0u) {
                    splash_active = false;
                    g_s1_ui.prev_buttons = in.buttons;
                    g_s1_ui.prev_keys    = in.keys;
                    splash_consumed_press = true;
                    last_draw_ms = now - 66u;
                } else if ((uint32_t)(now - splash_start_ms) >= S1_SPLASH_DURATION_MS) {
                    splash_active = false;
                    last_draw_ms = now - 66u;
                }
            }

            if (!splash_active && !splash_consumed_press) {
                s1_ui_actions_t act;
                uint8_t was_pot_init = g_s1_ui.master_pot_init;
                uint8_t was_fbank    = g_s1_ui.fader_bank;
                uint8_t was_screen   = (uint8_t)g_s1_ui.screen;
                uint8_t was_epage    = g_s1_ui.edit_page;
                s1_ui_process_input(&g_s1_ui, &in, &g_s1_mixer, &s1h_sched, &sys, now, &act);
                if (g_s1_ui.fader_bank != was_fbank) g_diag_dirty = 1u;
                if ((uint8_t)g_s1_ui.screen != was_screen || g_s1_ui.edit_page != was_epage) {
                    g_hw_dirty_mask |= (1u << 4u);
                }
                if (!was_pot_init && g_s1_ui.master_pot_init) {
                    /* Initial sync to physical MASTER pot hardware position is not an edit */
                    s1_store_sync_clean(&g_s1_store, &g_s1_mixer, &s1h_sched);
                }

                s1_exec_ui_actions(&act, now);
                if (s1_bbs_has_clients()) {
                    g_hw_dirty_mask |= s1_bbs_shadow_diff();
                } else {
                    s1_bbs_shadow_capture(&g_bbs_shadow);
                }
            }

            s1_leds_t leds;
            s1_ui_compute_leds(&g_s1_ui, &g_s1_mixer, now, &leds);
            s1_board_apply_leds(&leds);

            s1_mixer_meter_tick(&g_s1_mixer);
        }

        /* ~16 Hz BBS hardware-edit flush + live meters + 1 Hz SYS_DIAG */
        if ((uint32_t)(now - last_meters_ms) >= 60u) {
            last_meters_ms = now;
            if (s1_bbs_has_clients()) {
                bool wifi_stream    = s1_mini_tcp_is_streaming(&g_s1w.tcp);
                bool wifi_rec_heavy = s1_mini_tcp_is_recording(&g_s1w.tcp) && (g_s1_mixer.rec_frame_bytes >= 10u);
                bool ncm_stream     = !s1h_active() && s1_usb_ncm_is_streaming(&g_s1_ncm);

                if (g_hw_dirty_mask) {
                    uint8_t snap[S1_PKT_CH_SNAP_LEN];
                    for (uint8_t b = 0u; b < 11u; b++) {
                        if (!(g_hw_dirty_mask & (1u << b))) continue;
                        size_t slen = s1_bbs_pack_sync_bit(b, snap);
                        if (slen > 0u) {
                            if (g_s1w.tcp.running && !wifi_stream) {
                                (void)s1_mini_tcp_broadcast_bin(&g_s1w.tcp, snap, (uint16_t)slen, now);
                            }
                            if (!s1h_active() && g_s1_ncm.running && usb_ncm_ready() && !ncm_stream) {
                                (void)s1_usb_ncm_broadcast_bin(&g_s1_ncm, snap, (uint16_t)slen, now);
                            }
                            if (!s1h_active() && g_midi_bbs_active && g_midi_sync_mask == 0u) {
                                (void)s1_usb_midi_send_raw(snap, slen);
                            }
                            if (s1_ble_is_connected() && g_ble_bbs_active && g_ble_sync_mask == 0u) {
                                (void)s1_ble_send_raw(snap, slen);
                            }
                        }
                    }
                    g_hw_dirty_mask = 0u;
                    s1_bbs_shadow_capture(&g_bbs_shadow);
                }

                uint8_t mpkt[S1_PKT_METERS_LEN];
                s1_sys_status_t sys;
                s1_fill_sys_status(&sys);
                if (s1_proto_pack_meters(mpkt, ++g_bbs_meter_seq, &g_s1_mixer, &g_s1_ui, &sys) > 0u) {
                    if (g_s1w.tcp.running && !wifi_stream && !wifi_rec_heavy) {
                        (void)s1_mini_tcp_broadcast_bin(&g_s1w.tcp, mpkt, S1_PKT_METERS_LEN, now);
                    }
                    if (!s1h_active() && g_s1_ncm.running && usb_ncm_ready() && !ncm_stream) {
                        (void)s1_usb_ncm_broadcast_bin(&g_s1_ncm, mpkt, S1_PKT_METERS_LEN, now);
                    }
                    if (!s1h_active() && g_midi_bbs_active && g_midi_sync_mask == 0u &&
                        s1_usb_midi_tx_free_pkts() >= 32u) {
                        (void)s1_usb_midi_send_raw(mpkt, S1_PKT_METERS_LEN);
                    }
                    if (s1_ble_is_connected() && g_ble_bbs_active && g_ble_sync_mask == 0u &&
                        (uint32_t)(now - g_last_ble_meters_ms) >= 90u &&
                        s1_ble_tx_queued() <= 24u) {
                        if (s1_ble_send_raw(mpkt, S1_PKT_METERS_LEN)) {
                            g_last_ble_meters_ms = now;
                        }
                    }
                }

                if (g_diag_dirty || (uint32_t)(now - last_diag_ms) >= 1000u) {
                    last_diag_ms = now;
                    g_diag_dirty = 0u;
                    uint8_t dpkt[S1_PKT_DIAG_LEN];
                    if (s1_proto_pack_sys_diag(dpkt, &g_s1_mixer, &s1h_sched, &sys) > 0u) {
                        if (g_s1w.tcp.running && !wifi_stream && !wifi_rec_heavy) {
                            (void)s1_mini_tcp_broadcast_bin(&g_s1w.tcp, dpkt, S1_PKT_DIAG_LEN, now);
                        }
                        if (!s1h_active() && g_s1_ncm.running && usb_ncm_ready() && !ncm_stream) {
                            (void)s1_usb_ncm_broadcast_bin(&g_s1_ncm, dpkt, S1_PKT_DIAG_LEN, now);
                        }
                        if (!s1h_active() && g_midi_bbs_active && g_midi_sync_mask == 0u &&
                            s1_usb_midi_tx_free_pkts() >= 48u) {
                            (void)s1_usb_midi_send_raw(dpkt, S1_PKT_DIAG_LEN);
                        }
                        if (s1_ble_is_connected() && g_ble_bbs_active && g_ble_sync_mask == 0u &&
                            s1_ble_tx_free_slots() >= 64u) {
                            (void)s1_ble_send_raw(dpkt, S1_PKT_DIAG_LEN);
                        }
                    }
                    if (sys.send_active || sys.send_quarantined || g_s1_mixer.send.dst > 0u) {
                        uint8_t ssnap[S1_PKT_SEND_SNAP_LEN];
                        if (s1_proto_pack_send_snapshot(ssnap, &g_s1_mixer, &sys) > 0u) {
                            if (g_s1w.tcp.running && !wifi_stream && !wifi_rec_heavy) {
                                (void)s1_mini_tcp_broadcast_bin(&g_s1w.tcp, ssnap, S1_PKT_SEND_SNAP_LEN, now);
                            }
                            if (!s1h_active() && g_s1_ncm.running && usb_ncm_ready() && !ncm_stream) {
                                (void)s1_usb_ncm_broadcast_bin(&g_s1_ncm, ssnap, S1_PKT_SEND_SNAP_LEN, now);
                            }
                        }
                    }
                }
            } else {
                g_hw_dirty_mask = 0u;
                g_diag_dirty = 0u;
            }
        }

        /* 4 Hz USB scheduler stats window rollover */
        if ((uint32_t)(now - last_stats_ms) >= 250u) {
            last_stats_ms = now;
            if (s1h_active()) {
                s1_stats_tick(&s1h_sched, now);
                s1h_audio_out_stats_tick(now);
            }
        }

        /* ~30 Hz boot splash / ~15 Hz (10 Hz heavy DSP, 5 Hz static UI, 4 Hz HTML stream) TFT render */
        bool http_streaming = s1_mini_tcp_is_streaming(&g_s1w.tcp) ||
                              (!s1h_active() && s1_usb_ncm_is_streaming(&g_s1_ncm));
        bool rec_streaming  = s1_mini_tcp_is_recording(&g_s1w.tcp) ||
                              (!s1h_active() && s1_mini_tcp_is_recording(&g_s1_ncm.tcp));
        bool rec_heavy      = rec_streaming && (g_s1_mixer.rec_frame_bytes >= 10u);
        bool meters_quiet = (g_s1_mixer.master_peak_l < 64u && g_s1_mixer.master_peak_r < 64u);
        for (uint32_t c = 0u; c < S1_MAX_CH && meters_quiet; c++) {
            if (g_s1_mixer.ch[c].peak_l >= 64u || g_s1_mixer.ch[c].peak_r >= 64u) {
                meters_quiet = false;
            }
        }
        bool hud_on = (g_s1_ui.hud_msg[0] != '\0' && (int32_t)(g_s1_ui.hud_until_ms - now) > 0);
        bool ui_static = !splash_active && !http_streaming && !rec_streaming && meters_quiet && !hud_on &&
                         (g_s1_mixer.tuner_ch < 0) && !g_s1_mixer.bpm_running &&
                         ((uint32_t)(now - last_ui_act_ms) >= 500u);
        uint32_t draw_period = splash_active ? 33u :
                               (http_streaming ? 250u :
                                (rec_heavy ? 250u :
                                 (ui_static ? 200u :
                                  (g_s1_diag.alnk_last_us > 3500u ? 100u : 66u))));
        if ((uint32_t)(now - last_draw_ms) >= draw_period) {
            last_draw_ms = now;
            if (splash_active) {
                uint32_t el = (uint32_t)(now - splash_start_ms);
                if (el >= S1_SPLASH_DURATION_MS) {
                    splash_active = false;
                } else {
                    s1_render_and_flush_bands(draw_splash_band, &el, true, false);
                }
            }
            if (!splash_active) {
                s1_sys_status_t sys;
                s1_fill_sys_status(&sys);
                s1_ui_band_ctx_t uctx = { .sys = &sys, .now = now };
                s1_render_and_flush_bands(draw_ui_band, &uctx, true, false);
            }
        }
        s1_board_flush_post_lcd();
        if (!http_streaming && !rec_streaming && g_defer_act == S1_ACT_NONE) {
            __asm__ volatile("idle" ::: "memory");
        }
    }
}

void fm1_cstart(void) {
    uint32_t *s, *d;
    fm1_time_init();
    fm1_wdt_arm(0x0D);

    if (g_boot_guard.magic != 0x53554D31u || g_boot_guard.pending > 1u || g_boot_guard.failed > 1u) {
        g_boot_guard.magic = 0x53554D31u;   /* 'SUM1' */
        g_boot_guard.failed = 0;
        g_boot_guard.pending = 0;
    }
    if (g_boot_guard.pending) g_boot_guard.failed++;
    g_boot_guard.pending = 1;
    if (g_boot_guard.failed >= 2u) {
        g_boot_guard.failed = 0;
        g_boot_guard.pending = 0;
        fm1_enter_uboot();
    }

    fm1_irq_init();
    for (d = _bss_start; d < _bss_end; d++) *d = 0;
    for (s = _data_load, d = _data_start; d < _data_end; s++, d++) *d = *s;
    for (s = _rt_load, d = _rt_start; d < _rt_end; s++, d++) *d = *s;

    fm1_guard_enable(FM1_GUARD_STACK | FM1_GUARD_WRITE | FM1_GUARD_BUS | FM1_GUARD_PC);
    s1_main();
    for (;;) ;
}
