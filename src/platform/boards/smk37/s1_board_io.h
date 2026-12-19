/* SPDX-License-Identifier: MPL-2.0
 * SUM-1 M-VAVE SMK-37 (Pro / Elite / MKE-P37) board I/O bridge.
 * Translates SMK-37 37-key velocity bed, 16 RGB pads, 4 faders, pitch/mod wheels,
 * 8 encoders (K1 virtual MASTER + K2..K8 controls), 18 buttons, 19 LEDs, and UART1 TRS MIDI Out
 * into the portable s1_input_t / s1_leds_t / UI model. */
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "smk37_input.h"
#include "smk37_padled.h"
#include "smk37_trs_midi.h"

/* SMK-37 button index for each S1_BTN_* (matches docs/04-controls-mapping.md layout) */
static const uint8_t k_s1_btn_to_smk[S1_BTN_COUNT] = {
    [S1_BTN_OCT_M] = SMK_BTN_OCT_M,
    [S1_BTN_OCT_P] = SMK_BTN_OCT_P,
    [S1_BTN_FX]    = SMK_BTN_FX,
    [S1_BTN_SEL]   = SMK_BTN_SCALE,
    [S1_BTN_ENV]   = SMK_BTN_CHORD,
    [S1_BTN_LFO]   = SMK_BTN_NOTE_REP,
    [S1_BTN_EDIT]  = SMK_BTN_PARA,
    [S1_BTN_GLO]   = SMK_BTN_GLOBE,
    [S1_BTN_HOME]  = SMK_BTN_PATCH,
    [S1_BTN_SAVE]  = SMK_BTN_BT,
    [S1_BTN_ARP]   = SMK_BTN_ARP,
    [S1_BTN_SEQ]   = SMK_BTN_SEQ,
    [S1_BTN_PLAY]  = SMK_BTN_PLAY,
    [S1_BTN_REC]   = SMK_BTN_REC,
};

static const uint8_t k_s1_ext_to_smk[S1_EXT_BTN_COUNT] = {
    [S1_EXT_BTN_KNOB_BANK]  = SMK_BTN_KNOB_BANK,
    [S1_EXT_BTN_FADER_BANK] = SMK_BTN_FADER_BANK,
    [S1_EXT_BTN_PREV]       = SMK_BTN_PREV,
    [S1_EXT_BTN_NEXT]       = SMK_BTN_NEXT,
};

static int32_t  g_smk_batt_ema_x16;
static uint8_t  g_smk_batt_pct = 85u;
static uint32_t g_smk_last_batt_ms;
static int32_t  g_smk_virt_master_pot = 200;
static uint8_t  g_smk_virt_pot_init;

static void s1_smk37_update_batt(uint32_t now_ms, uint16_t batt_raw) {
    if ((now_ms - g_smk_last_batt_ms) < 100u && g_smk_batt_ema_x16 != 0) return;
    g_smk_last_batt_ms = now_ms;
    if (batt_raw == 0u) return;
    int32_t b16 = (int32_t)batt_raw * 16;
    if (g_smk_batt_ema_x16 == 0) {
        g_smk_batt_ema_x16 = b16;
    } else {
        g_smk_batt_ema_x16 += (b16 - g_smk_batt_ema_x16) / 16;
    }
    int32_t raw = (g_smk_batt_ema_x16 + 8) / 16;
    int32_t pct;
    if (raw <= 500)      pct = 0;
    else if (raw >= 620) pct = 100;
    else                 pct = ((raw - 500) * 100) / 120;

    int32_t diff = pct - (int32_t)g_smk_batt_pct;
    if (g_smk_batt_ema_x16 == b16 || pct == 0 || pct == 100 || diff >= 2 || diff <= -2) {
        g_smk_batt_pct = (uint8_t)pct;
    }
}

static uint16_t s1_smk37_map_btns(uint32_t raw_btns) {
    uint16_t out = 0u;
    for (uint8_t b = 0u; b < S1_BTN_COUNT; b++) {
        if (raw_btns & (1u << k_s1_btn_to_smk[b])) out |= (uint16_t)(1u << b);
    }
    return out;
}

static uint8_t s1_smk37_map_ext_btns(uint32_t raw_btns) {
    uint8_t out = 0u;
    for (uint8_t b = 0u; b < S1_EXT_BTN_COUNT; b++) {
        if (raw_btns & (1u << k_s1_ext_to_smk[b])) out |= (uint8_t)(1u << b);
    }
    return out;
}

static void s1_board_init(int (*trim_read_fn)(uint32_t off, void *dst, uint32_t len)) {
    smk37_input_init(trim_read_fn);
    smk37_padled_init();
    smk37_trs_midi_init();
}

static inline void s1_board_tick_10khz(void) {
    smk37_input_tick();
}

static inline uint8_t s1_board_battery_pct(void) {
    return g_smk_batt_pct;
}

static inline uint16_t s1_board_battery_raw(void) {
    return smk37_in.batt_raw;
}

static inline uint8_t s1_board_usb_charging(void) {
    /* PB1 is SMK-37's active-low open-drain charger-status pin (CHRG).
     * Strictly read-only (never write DIR/OUT/PD; 8 s low resets WL82!). */
    uint32_t die = (FM1_PR(FM1_PB, FM1_DIE) >> 1) & 1u;
    uint32_t dir = (FM1_PR(FM1_PB, FM1_DIR) >> 1) & 1u;
    uint32_t in  = (FM1_PR(FM1_PB, FM1_IN)  >> 1) & 1u;
    return (uint8_t)(die && dir && !in);
}

static void s1_board_poll_splash_keys(uint16_t *btns, uint32_t *keys) {
    uint32_t raw_btns;
    uint64_t keys64;
    uint16_t pads;
    __asm__ volatile("cli" ::: "memory");
    raw_btns = smk37_in.buttons;
    keys64   = smk37_in.keys;
    pads     = smk37_in.pads;
    __asm__ volatile("sti" ::: "memory");
    *btns = s1_smk37_map_btns(raw_btns);
    uint32_t k = (uint32_t)((keys64 >> 5) & 0x07FFFFFFu);
    if (pads != 0u || (keys64 & ~0x1FFFFFFE0ULL) != 0ULL) k |= 1u;
    *keys = k;
}

static void s1_board_poll_input(s1_input_t *in, uint32_t now_ms,
                                uint8_t current_master_vol, bool pad_to_fx_keys) {
    uint64_t keys64;
    uint32_t raw_btns;
    uint16_t pads, batt_raw;
    int16_t  pitch_bend;
    uint8_t  mod_wheel;
    uint8_t  pedal_down;
    uint8_t  faders[SMK37_NFADER];
    uint8_t  fader_ready[SMK37_NFADER];
    uint8_t  key_vel[SMK37_NKEY];
    int32_t  enc_steps[SMK37_NENC];

    __asm__ volatile("cli" ::: "memory");
    keys64     = smk37_in.keys;
    raw_btns   = smk37_in.buttons;
    pads       = smk37_in.pads;
    batt_raw   = smk37_in.batt_raw;
    pitch_bend = smk37_in.pitch_bend;
    mod_wheel  = smk37_in.mod_wheel;
    pedal_down = smk37_in.pedal_down;
    for (uint8_t c = 0u; c < SMK37_NFADER; c++) {
        faders[c]      = smk37_in.faders[c];
        fader_ready[c] = smk37_in.fader_ready[c];
    }
    for (uint8_t k = 0u; k < SMK37_NKEY; k++) {
        key_vel[k] = smk37_in.key_vel[k];
    }
    for (uint8_t e = 0u; e < SMK37_NENC; e++) {
        enc_steps[e] = smk37_in.enc_steps[e];
        smk37_in.enc_steps[e] = 0;
    }
    __asm__ volatile("sti" ::: "memory");

    s1_smk37_update_batt(now_ms, batt_raw);
    memset(in, 0, sizeof(*in));

    in->buttons  = s1_smk37_map_btns(raw_btns);
    in->ext_btns = s1_smk37_map_ext_btns(raw_btns);
    in->pads     = pads;

    (void)pad_to_fx_keys;
    in->ext_keys       = keys64 & ((1ULL << SMK37_NKEY) - 1ULL);
    in->ext_keys_valid = 1u;
    in->keys           = (uint32_t)((keys64 >> 5) & 0x07FFFFFFu);
    for (uint8_t k = 0u; k < S1_MIDI_EXT_KEY_COUNT; k++) {
        in->key_vel[k] = key_vel[k];
    }

    /* K1 (enc 0) = virtual MASTER volume pot (~42 detents full sweep) */
    int32_t k1 = enc_steps[0];
    if (!g_smk_virt_pot_init || k1 == 0) {
        g_smk_virt_master_pot = (int32_t)current_master_vol;
        g_smk_virt_pot_init   = 1u;
    } else {
        int32_t v = g_smk_virt_master_pot + k1 * 6;
        if (v < 0) v = 0;
        if (v > 255) v = 255;
        g_smk_virt_master_pot = v;
    }
    in->master_pot       = (uint8_t)g_smk_virt_master_pot;
    in->master_pot_valid = 1u;

    /* K2=SELECT, K3=ALGO, K4=PRESETS, K5..K8=K1..K4 */
    static const uint8_t k_hw_to_s1_enc[S1_ENC_COUNT] = {
        [S1_ENC_SELECT]  = 1u, /* K2 */
        [S1_ENC_ALGO]    = 2u, /* K3 */
        [S1_ENC_K1]      = 4u, /* K5 */
        [S1_ENC_K2]      = 5u, /* K6 */
        [S1_ENC_K3]      = 6u, /* K7 */
        [S1_ENC_K4]      = 7u, /* K8 */
        [S1_ENC_PRESETS] = 3u, /* K4 */
    };
    for (uint8_t e = 0u; e < S1_ENC_COUNT; e++) {
        int32_t d = enc_steps[k_hw_to_s1_enc[e]];
        if (d > 127) d = 127;
        if (d < -127) d = -127;
        in->enc[e] = (int8_t)d;
    }

    uint8_t fmask = 0u;
    for (uint8_t c = 0u; c < S1_MAX_CH; c++) {
        in->faders[c] = faders[c];
        if (fader_ready[c]) fmask |= (uint8_t)(1u << c);
    }
    in->fader_valid_mask = fmask;
    in->pitch_bend       = pitch_bend;
    in->pitch_valid      = 1u;
    in->mod_wheel        = mod_wheel;
    in->mod_valid        = 1u;
    in->pedal_down       = pedal_down;
    in->pedal_valid      = 1u;
}

static void s1_board_apply_leds(const s1_leds_t *leds) {
    for (uint8_t b = 0u; b < S1_BTN_COUNT; b++) {
        uint8_t on = (leds->btn[b] >= 2u) ? 1u : 0u;
        if (b == S1_BTN_PLAY && leds->play_green >= 2u) on = 1u;
        smk37_set_btn_led(k_s1_btn_to_smk[b], on);
    }
    for (uint8_t b = 0u; b < S1_EXT_BTN_COUNT; b++) {
        smk37_set_btn_led(k_s1_ext_to_smk[b], (leds->ext_btn[b] >= 2u) ? 1u : 0u);
    }
    smk37_set_btn_led(18u, 0u); /* spare LED off */

    static uint8_t s_pad_init;
    static uint8_t s_prev_pad_rgb[SMK37_NPAD][3];
    for (uint8_t p = 0u; p < SMK37_NPAD; p++) {
        uint8_t r = leds->pad_rgb[p][0];
        uint8_t g = leds->pad_rgb[p][1];
        uint8_t b = leds->pad_rgb[p][2];
        if (!s_pad_init || s_prev_pad_rgb[p][0] != r ||
            s_prev_pad_rgb[p][1] != g || s_prev_pad_rgb[p][2] != b) {
            s_prev_pad_rgb[p][0] = r;
            s_prev_pad_rgb[p][1] = g;
            s_prev_pad_rgb[p][2] = b;
            smk37_padled_set(p, r, g, b);
        }
    }
    s_pad_init = 1u;
}

static inline void s1_board_set_pad_brightness(uint8_t level) {
    smk37_padled_set_brightness(level);
}

static inline void s1_board_flush_post_lcd(void) {
    smk37_padled_flush();
}

static inline void s1_board_trs_midi_ump(uint32_t ump) {
    smk37_trs_midi_send_ump(ump);
}

static inline void s1_board_trs_midi_rt(uint8_t byte) {
    smk37_trs_midi_put(byte);
}

static inline void s1_board_trs_midi_poll(void) {
    smk37_trs_midi_poll();
}

static inline bool s1_board_trs_midi_rx_poll(uint32_t *ump_out) {
    (void)ump_out;
    return false; /* SMK-37 has TRS MIDI OUT only; PH8 is a matrix row */
}
