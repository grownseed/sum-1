/* SPDX-License-Identifier: MPL-2.0
 * SUM-1 M-VAVE FM-1 board I/O implementation (matrix keys, 7 encoders, ADC, LEDs). */
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "fm1_input.h"
#include "fm1_adc.h"
#include "fm1_uart.h"

#define S1_FM1_TRS_RX_LEN 256u
static volatile uint8_t      g_fm1_trs_rx_ring[S1_FM1_TRS_RX_LEN] __attribute__((aligned(16)));
static uint32_t              g_fm1_trs_rx_rd;
static uint32_t              g_fm1_trs_rx_avail;
static s1_midi_byte_parser_t g_fm1_trs_parser;

/* Battery EMA + Master pot ADC cache */
static int32_t  g_batt_ema_x16;
static uint16_t g_batt_raw;
static uint8_t  g_batt_pct = 85u;
static uint32_t g_last_batt_ms;
static int32_t  g_cached_pot = 800; /* ~200/255 (~0 dB) until first ADC read */
static uint8_t  g_pot_valid;

static void s1_update_adc(uint32_t now_ms) {
    int32_t m = fm1_adc_read(FM1_ADC_MASTER);
    if (m >= 0) {
        g_cached_pot = m;
        g_pot_valid  = 1u;
    }

    if ((now_ms - g_last_batt_ms) < 100u && g_batt_ema_x16 != 0) return;
    g_last_batt_ms = now_ms;
    int32_t b = fm1_adc_read(FM1_ADC_BATT);
    if (b <= 0) return;
    g_batt_raw = (uint16_t)b;
    int32_t b16 = b * 16;
    if (g_batt_ema_x16 == 0) {
        g_batt_ema_x16 = b16;
    } else {
        g_batt_ema_x16 += (b16 - g_batt_ema_x16) / 16;
    }
    /* Verified M-VAVE FM-1 battery divider ADC scale:
     * 500 (~3.35 V empty) .. 620 (~4.20 V full), +-2% hysteresis */
    int32_t raw = (g_batt_ema_x16 + 8) / 16;
    int32_t pct;
    if (raw <= 500)      pct = 0;
    else if (raw >= 620) pct = 100;
    else                 pct = ((raw - 500) * 100) / 120;

    int32_t diff = pct - (int32_t)g_batt_pct;
    if (g_batt_ema_x16 == b16 || pct == 0 || pct == 100 || diff >= 2 || diff <= -2) {
        g_batt_pct = (uint8_t)pct;
    }
}

static void s1_set_led_id(uint32_t id, uint8_t level) {
    for (uint32_t p = 0; p < FM1_NCOL; p++) {
        for (uint32_t r = 1; r < 5u; r++) {
            if (FM1_KEYMAP[r][p] == (int8_t)id) {
                uint8_t bit = (uint8_t)(1u << r);
                if (level >= 2u) {
                    fm1_led[p]     |= bit;
                    fm1_led_dim[p] &= (uint8_t)~bit;
                } else if (level == 1u) {
                    fm1_led[p]     &= (uint8_t)~bit;
                    fm1_led_dim[p] |= bit;
                } else {
                    fm1_led[p]     &= (uint8_t)~bit;
                    fm1_led_dim[p] &= (uint8_t)~bit;
                }
            }
        }
    }
}

static void s1_board_init(int (*trim_read_fn)(uint32_t off, void *dst, uint32_t len)) {
    (void)trim_read_fn;
    fm1_input_init();
    fm1_adc_init();
    g_fm1_trs_rx_rd    = 0u;
    g_fm1_trs_rx_avail = 0u;
    memset(&g_fm1_trs_parser, 0, sizeof(g_fm1_trs_parser));
    fm1_uart1_midi_init(g_fm1_trs_rx_ring, S1_FM1_TRS_RX_LEN);
}

static inline void s1_board_tick_10khz(void) {
    fm1_input_tick();
}

static inline uint8_t s1_board_battery_pct(void) {
    return g_batt_pct;
}

static inline uint16_t s1_board_battery_raw(void) {
    return g_batt_raw;
}

static inline uint8_t s1_board_usb_charging(void) {
    /* FM-1 uses PB1 as the analog battery ADC divider (DIE=0). */
    return 0u;
}

static inline void s1_board_poll_splash_keys(uint16_t *btns, uint32_t *keys) {
    *btns = (uint16_t)(fm1_in.buttons & 0x3FFFu);
    *keys = fm1_in.notes & 0x07FFFFFFu;
}

static void s1_board_poll_input(s1_input_t *in, uint32_t now_ms,
                                uint8_t current_master_vol, bool pad_to_fx_keys) {
    (void)current_master_vol;
    (void)pad_to_fx_keys;
    s1_update_adc(now_ms);
    memset(in, 0, sizeof(*in));
    in->buttons          = (uint16_t)(fm1_in.buttons & 0x3FFFu);
    in->keys             = fm1_in.notes & 0x07FFFFFFu;
    in->master_pot       = (uint8_t)(g_cached_pot >> 2);
    in->master_pot_valid = g_pot_valid;
    for (uint32_t e = 0u; e < S1_ENC_COUNT; e++) {
        int32_t d = fm1_enc_take(e);
        if (d > 127) d = 127;
        if (d < -127) d = -127;
        in->enc[e] = (int8_t)d;
    }
}

static void s1_board_apply_leds(const s1_leds_t *leds) {
    for (uint32_t b = 0u; b < S1_BTN_COUNT; b++) {
        s1_set_led_id(b, leds->btn[b]);
    }
    /* PLAY green LED sits at col 8, row PA5 (bit 1) */
    if (leds->play_green >= 2u) {
        fm1_led[8]     |= (1u << 1);
        fm1_led_dim[8] &= (uint8_t)~(1u << 1);
    } else if (leds->play_green == 1u) {
        fm1_led[8]     &= (uint8_t)~(1u << 1);
        fm1_led_dim[8] |= (1u << 1);
    } else {
        fm1_led[8]     &= (uint8_t)~(1u << 1);
        fm1_led_dim[8] &= (uint8_t)~(1u << 1);
    }
    for (uint32_t k = 0u; k < S1_KEY_COUNT; k++) {
        s1_set_led_id(14u + k, leds->key[k]);
    }
}

static inline void s1_board_set_pad_brightness(uint8_t level) { (void)level; }
static inline void s1_board_flush_post_lcd(void) {}
static inline void s1_board_trs_midi_ump(uint32_t ump) { (void)ump; }
static inline void s1_board_trs_midi_rt(uint8_t byte) { (void)byte; }
static inline void s1_board_trs_midi_poll(void) {}

static bool s1_board_trs_midi_rx_poll(uint32_t *ump_out) {
    uint32_t got = fm1_uart1_rx_take();
    if (got > 0u) {
        g_fm1_trs_rx_avail += got;
        if (g_fm1_trs_rx_avail > S1_FM1_TRS_RX_LEN) {
            uint32_t drop = g_fm1_trs_rx_avail - S1_FM1_TRS_RX_LEN;
            g_fm1_trs_rx_rd    = (g_fm1_trs_rx_rd + drop) & (S1_FM1_TRS_RX_LEN - 1u);
            g_fm1_trs_rx_avail = S1_FM1_TRS_RX_LEN;
        }
        __asm__ volatile("ssync" ::: "memory");
    }
    while (g_fm1_trs_rx_avail > 0u) {
        uint8_t b = g_fm1_trs_rx_ring[g_fm1_trs_rx_rd];
        g_fm1_trs_rx_rd = (g_fm1_trs_rx_rd + 1u) & (S1_FM1_TRS_RX_LEN - 1u);
        g_fm1_trs_rx_avail--;
        if (s1_midi_in_parse_byte(&g_fm1_trs_parser, b, ump_out)) {
            return true;
        }
    }
    return false;
}
