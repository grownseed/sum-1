/* SPDX-License-Identifier: MPL-2.0
 * SUM-1 clean-room M-VAVE SMK-37 (Pro / Elite / MKE-P37) input & button-LED HAL.
 *
 * Hardware map:
 *   - 4 x 74HC595 via SPI2 group C DMA (PA3 CLK, PA4 MOSI, PA1 latch, PA0 OE low)
 *   - 16 x 8 matrix return lines: PA2, PA5, PA6, PA7, PA9, PH6, PH8, PH9 (active low)
 *   - 37 dual-contact velocity keys (rows 0..4), 18 buttons (rows 5..6), 8 encoders (row 7)
 *   - 19 single-color button LEDs multiplexed across two commons (0x16A0C bits 17 & 18)
 *   - 3 x 8:1 analog muxes (addr = 595 bits 5..3):
 *       ch1 (PA8)  : top-row pads 0..7
 *       ch8 (PC9)  : bottom-row pads 8..15
 *       ch2 (PA10) : 4 faders, pitch wheel, mod wheel, pedal, battery
 *   - USRTRIM (flash 0x0C1000, marker "trimdat\0" at +0x224) read-only calibration.
 *   - Never touches PB1 (charger status / 8 s reset pin) or drives PA2/PA9/PH6/PH8/PH9. */
#pragma once
#include <stdint.h>
#include <string.h>
#include "fm1_cc.h"
#include "fm1_time.h"
#include "fm1_gpio.h"

#define SMK37_REG32(a)        (*(volatile uint32_t *)(a))
#define SMK37_IOMAP_CON1      SMK37_REG32(0x51020u)
#define SMK37_SPI2_CON        SMK37_REG32(0x11E00u)
#define SMK37_SPI2_BAUD       SMK37_REG32(0x11E04u)
#define SMK37_SPI2_ADR        SMK37_REG32(0x11E0Cu)
#define SMK37_SPI2_CNT        SMK37_REG32(0x11E10u)
#define SMK37_USB2_IO         SMK37_REG32(0x16A0Cu)
#define SMK37_ADC_CON         SMK37_REG32(0x13100u)
#define SMK37_ADC_RES         SMK37_REG32(0x13104u)
#define SMK37_WLA_CON0        SMK37_REG32(0x11900u)

#define SMK37_NCOL            16u
#define SMK37_NKEY            37u
#define SMK37_NBTN            18u
#define SMK37_NENC            8u
#define SMK37_NPAD            16u
#define SMK37_NFADER          4u
#define SMK37_NLED            19u

#define SMK37_TRIM_OFF        0x000C1000u
#define SMK37_TRIM_SIZE       0x22Cu

enum {
    SMK_BTN_KNOB_BANK  = 0,
    SMK_BTN_FADER_BANK = 1,
    SMK_BTN_PREV       = 2,
    SMK_BTN_NEXT       = 3,
    SMK_BTN_OCT_M      = 4,
    SMK_BTN_OCT_P      = 5,
    SMK_BTN_ARP        = 6,
    SMK_BTN_NOTE_REP   = 7,
    SMK_BTN_SCALE      = 8,
    SMK_BTN_CHORD      = 9,
    SMK_BTN_GLOBE      = 10,
    SMK_BTN_BT         = 11,
    SMK_BTN_PATCH      = 12,
    SMK_BTN_PARA       = 13,
    SMK_BTN_FX         = 14,
    SMK_BTN_SEQ        = 15,
    SMK_BTN_PLAY       = 16,
    SMK_BTN_REC        = 17
};

typedef struct {
    uint8_t c1;
    uint8_t c2;
} smk37_key_pos_t;

/* Keybed contacts (col << 4 | row), k=0 (C3) .. k=36 (C6) */
static const smk37_key_pos_t k_smk37_keys[SMK37_NKEY] = {
    {0x10u, 0x52u}, {0x20u, 0x72u}, {0x30u, 0x92u}, {0x40u, 0xB2u}, {0x50u, 0xD2u},
    {0x60u, 0xF2u}, {0x70u, 0xE2u}, {0x80u, 0xC2u}, {0x90u, 0xA2u}, {0xA0u, 0x82u},
    {0xC0u, 0x62u}, {0xD0u, 0x42u}, {0xE0u, 0x22u}, {0xF0u, 0x12u}, {0xB0u, 0x32u},
    {0x11u, 0x33u}, {0x21u, 0x43u}, {0x31u, 0x53u}, {0x41u, 0x63u}, {0x51u, 0x73u},
    {0x61u, 0x83u}, {0x71u, 0x93u}, {0x81u, 0xA3u}, {0x91u, 0xB3u}, {0xA1u, 0xC3u},
    {0xB1u, 0xD3u}, {0xC1u, 0xE3u}, {0xD1u, 0x23u}, {0xE1u, 0x13u}, {0xF1u, 0x14u},
    {0x64u, 0x24u}, {0x74u, 0x34u}, {0x84u, 0x44u}, {0x94u, 0x54u}, {0xA4u, 0xD4u},
    {0xB4u, 0xF4u}, {0xC4u, 0xE4u}
};

/* 18 panel buttons (rows 5..6, col << 4 | row) */
static const uint8_t k_smk37_btns[SMK37_NBTN] = {
    0x26u, 0x76u, 0x96u, 0x56u, 0x66u, 0x36u, 0x75u, 0x65u, 0x25u,
    0x45u, 0x15u, 0x86u, 0x95u, 0x55u, 0x85u, 0x35u, 0x16u, 0x46u
};

/* 8 quadrature encoders K1..K8 on row 7 (A, B codes) */
static const uint8_t k_smk37_encs[SMK37_NENC][2] = {
    {0x97u, 0xA7u}, {0x37u, 0x47u}, {0x17u, 0x27u}, {0xB7u, 0xC7u},
    {0x57u, 0x67u}, {0x77u, 0x87u}, {0xD7u, 0xE7u}, {0xF7u, 0x07u}
};

/* 19 button LEDs: (group 0..1, 595 low-16 bit) */
static const uint8_t k_smk37_leds[SMK37_NLED][2] = {
    {0u, 12u}, {1u,  2u}, {0u,  0u}, {1u,  0u}, {0u, 13u},
    {1u, 13u}, {0u,  2u}, {0u,  1u}, {0u,  9u}, {0u,  8u},
    {0u, 11u}, {0u, 10u}, {1u,  1u}, {1u,  9u}, {1u,  8u},
    {1u, 10u}, {1u, 12u}, {1u, 14u}, {1u, 11u}
};

/* Mux A (ch1 PA8) & Mux B (ch8 PC9) pad mapping per mux address 0..7 */
static const uint8_t k_smk37_mux_pad_a[8] = { 1u, 2u, 3u, 0u, 4u, 7u, 5u, 6u };
static const uint8_t k_smk37_mux_pad_b[8] = { 9u, 10u, 11u, 8u, 12u, 15u, 13u, 14u };
static const uint8_t k_smk37_mux_fader[4] = { 1u, 2u, 3u, 0u };

static uint16_t smk37_pad_curve[SMK37_NPAD][5];
static uint16_t smk37_key_curve[SMK37_NKEY][5];
static uint8_t  smk37_sr_dma[4] __attribute__((aligned(4)));

static volatile struct {
    uint64_t keys;                 /* 37-bit debounced keybed state */
    uint8_t  key_vel[SMK37_NKEY];  /* last computed MIDI velocity 1..127 */
    uint32_t buttons;              /* 18-bit debounced button mask */
    uint16_t pads;                 /* 16-bit hit pad state */
    uint8_t  pad_vel[SMK37_NPAD];  /* pad velocity 1..127 */
    uint8_t  faders[SMK37_NFADER]; /* 0..255 smoothed faders 1..4 */
    uint8_t  fader_ready[SMK37_NFADER];
    int16_t  pitch_bend;           /* -8192..+8191 */
    uint8_t  mod_wheel;            /* 0..127 */
    uint16_t batt_raw;             /* 0..1023 */
    uint16_t pedal_raw;            /* 0..1023 */
    uint8_t  pedal_down;           /* 0/1 debounced sustain pedal */
    int16_t  enc_steps[SMK37_NENC];
    uint32_t adc_ok;
    uint32_t adc_miss;
    uint32_t frames;
} smk37_in;

static volatile uint16_t smk37_btn_led_mask[2];

static struct {
    uint8_t  col_raw[SMK37_NCOL];
    uint8_t  latched_col;
    uint8_t  latched_mux;
    uint8_t  adc_ch_idx;
    uint8_t  adc_pend;
    uint8_t  led_group;
    uint8_t  spi2_busy;

    uint8_t  btn_cnt[SMK37_NBTN];

    uint8_t  key_c1_seen[SMK37_NKEY];
    uint8_t  key_c2_cnt[SMK37_NKEY];
    uint8_t  key_rel_cnt[SMK37_NKEY];
    uint32_t key_t1[SMK37_NKEY];

    uint8_t  enc_cand[SMK37_NENC];
    uint8_t  enc_cnt[SMK37_NENC];
    uint8_t  enc_stable[SMK37_NENC];
    uint8_t  enc_hist[SMK37_NENC];
    int8_t   enc_sub[SMK37_NENC];
    uint8_t  enc_init;

    uint16_t pad_base[SMK37_NPAD];
    uint8_t  pad_peak_cnt[SMK37_NPAD];
    uint16_t pad_peak[SMK37_NPAD];
    uint8_t  pad_rel_cnt[SMK37_NPAD];

    int16_t  fader_med[SMK37_NFADER][3];
    uint8_t  fader_med_idx[SMK37_NFADER];
    int32_t  fader_iir_q8[SMK37_NFADER];
    uint8_t  fader_samples[SMK37_NFADER];

    int16_t  pitch_med[3];
    uint8_t  pitch_med_idx;
    int32_t  pitch_iir_q8;
    uint8_t  pitch_samples;
    uint8_t  pitch_drift_cnt;
    int32_t  pitch_center;
    int32_t  pitch_min;
    int32_t  pitch_max;

    int16_t  mod_med[3];
    uint8_t  mod_med_idx;
    int32_t  mod_iir_q8;
    uint8_t  mod_samples;
    int32_t  mod_min;
    int32_t  mod_max;

    int16_t  pedal_med[3];
    uint8_t  pedal_med_idx;
    int32_t  pedal_iir_q8;
    uint8_t  pedal_samples;
    int32_t  pedal_rest;
    uint8_t  pedal_deb;
} smk37_st;

static void smk37_load_default_curves(void)
{
    static const uint16_t def_pad[5] = { 50u, 550u, 720u, 850u, 950u };
    static const uint16_t def_key[5] = { 5u, 640u, 800u, 920u, 980u };
    for (uint32_t p = 0u; p < SMK37_NPAD; p++) {
        for (uint32_t i = 0u; i < 5u; i++) smk37_pad_curve[p][i] = def_pad[i];
    }
    for (uint32_t k = 0u; k < SMK37_NKEY; k++) {
        for (uint32_t i = 0u; i < 5u; i++) smk37_key_curve[k][i] = def_key[i];
    }
}

static bool smk37_curve_valid(const uint16_t c[5])
{
    return c[0] < c[1] && c[1] < c[2] && c[2] < c[3] && c[3] < c[4] && c[4] <= 1024u;
}

static void smk37_load_trim(int (*read_fn)(uint32_t off, void *dst, uint32_t len))
{
    smk37_load_default_curves();
    if (!read_fn) return;
    uint8_t buf[SMK37_TRIM_SIZE];
    if (read_fn(SMK37_TRIM_OFF, buf, sizeof(buf)) != 0) return;
    if (memcmp(buf + 0x224u, "trimdat\0", 8u) != 0) return;

    uint16_t pc[SMK37_NPAD][5];
    for (uint32_t p = 0u; p < SMK37_NPAD; p++) {
        for (uint32_t i = 0u; i < 5u; i++) {
            uint32_t off = 0x008u + (p * 5u + i) * 2u;
            pc[p][i] = (uint16_t)((uint16_t)buf[off] | ((uint16_t)buf[off + 1u] << 8));
        }
        if (!smk37_curve_valid(pc[p])) return;
    }
    uint16_t kc[SMK37_NKEY][5];
    for (uint32_t k = 0u; k < SMK37_NKEY; k++) {
        for (uint32_t i = 0u; i < 5u; i++) {
            uint32_t off = 0x0A8u + (k * 5u + i) * 2u;
            kc[k][i] = (uint16_t)((uint16_t)buf[off] | ((uint16_t)buf[off + 1u] << 8));
        }
        if (!smk37_curve_valid(kc[k])) return;
    }
    memcpy(smk37_pad_curve, pc, sizeof(pc));
    memcpy(smk37_key_curve, kc, sizeof(kc));
}

static uint8_t smk37_eval_curve(uint32_t x, const uint16_t t[5])
{
    uint32_t v;
    if (x <= t[0]) {
        v = 1u;
    } else if (x > t[4]) {
        v = 1023u;
    } else {
        uint32_t seg = 1u;
        while (seg < 4u && x > t[seg]) seg++;
        uint32_t lo = t[seg - 1u];
        uint32_t hi = t[seg];
        uint32_t span = (hi > lo) ? (hi - lo) : 1u;
        v = (seg - 1u) * 256u + ((x - lo) * 256u) / span;
    }
    uint32_t vel = v >> 3;
    if (vel < 1u) vel = 1u;
    if (vel > 127u) vel = 127u;
    return (uint8_t)vel;
}

static inline uint32_t smk37_read_rows(void)
{
    uint32_t pa = FM1_PR(FM1_PA, FM1_IN);
    uint32_t ph = FM1_PR(FM1_PH, FM1_IN);
    uint32_t raw = ((pa >> 2) & 1u)         /* row 0: PA2 */
                 | (((pa >> 5) & 7u) << 1)  /* rows 1..3: PA5..PA7 */
                 | (((pa >> 9) & 1u) << 4)  /* row 4: PA9 */
                 | (((ph >> 6) & 1u) << 5)  /* row 5: PH6 */
                 | (((ph >> 8) & 1u) << 6)  /* row 6: PH8 */
                 | (((ph >> 9) & 1u) << 7); /* row 7: PH9 */
    return (~raw) & 0xFFu;
}

static inline void smk37_blank_led_commons(void)
{
    SMK37_USB2_IO = (SMK37_USB2_IO | 0x1000Fu) | (1u << 17) | (1u << 18);
}

static inline void smk37_set_led_group_common(uint8_t group)
{
    uint32_t v = SMK37_USB2_IO | 0x1000Fu;
    v &= ~((1u << 17) | (1u << 18));
    /* Active low common: group 0 -> bit 17 low; group 1 -> bit 18 low */
    v |= (group == 0u) ? (1u << 18) : (1u << 17);
    SMK37_USB2_IO = v;
}

static inline void smk37_spi2_wait(void)
{
    if (!smk37_st.spi2_busy) return;
    for (uint32_t n = 0u; n < 200000u && !(SMK37_SPI2_CON & 0x8000u); n++)
        ;
    SMK37_SPI2_CON |= 0x4000u;
    smk37_st.spi2_busy = 0u;
}

static inline void smk37_spi2_start(uint8_t col, uint8_t mux, uint8_t led_group)
{
    uint32_t col_word = (col < 8u)
                            ? ~(0x01000000u << col)
                            : ~(0x00010000u << (col - 8u));
    uint32_t led_word = (~(uint32_t)smk37_btn_led_mask[led_group]) & 0xFFFFu;
    led_word = (led_word & ~(7u << 3)) | ((uint32_t)(mux & 7u) << 3);
    uint32_t word = (col_word & 0xFFFF0000u) | led_word;

    smk37_sr_dma[0] = (uint8_t)(word & 0xFFu);
    smk37_sr_dma[1] = (uint8_t)((word >> 8) & 0xFFu);
    smk37_sr_dma[2] = (uint8_t)((word >> 16) & 0xFFu);
    smk37_sr_dma[3] = (uint8_t)((word >> 24) & 0xFFu);

    SMK37_SPI2_CON |= 0x4000u;
    SMK37_SPI2_ADR = (uint32_t)(uintptr_t)smk37_sr_dma;
    SMK37_SPI2_CNT = 4u;
    smk37_st.spi2_busy = 1u;
}

static inline void smk37_latch_pulse(void)
{
    FM1_PR(FM1_PA, FM1_OUT) |= (1u << 1);
    __asm__ volatile("csync" ::: "memory");
    FM1_PR(FM1_PA, FM1_OUT) &= ~(1u << 1);
}

static inline void smk37_adc_start_fast(uint8_t ch)
{
    SMK37_WLA_CON0 &= ~(1u << 14);
    SMK37_ADC_CON = 0x400Du | ((uint32_t)(ch & 0xFu) << 8);
    SMK37_ADC_CON |= (1u << 4);
    SMK37_ADC_CON |= (1u << 6);
    smk37_st.adc_pend = 1u;
}

static inline void smk37_adc_abort(void)
{
    SMK37_ADC_CON = 0x40u;
    SMK37_ADC_CON = 0u;
    smk37_st.adc_pend = 0u;
}

static inline int16_t smk37_med3(int16_t a, int16_t b, int16_t c)
{
    return (a <= b) ? ((b <= c) ? b : ((a <= c) ? c : a))
                    : ((a <= c) ? a : ((b <= c) ? c : b));
}

static inline int32_t smk37_analog_iir_step(int16_t med[3], uint8_t *med_idx,
                                            int32_t *iir_q8, uint8_t *samples,
                                            uint16_t raw)
{
    if (*samples == 0u) {
        med[0] = (int16_t)raw;
        med[1] = (int16_t)raw;
        med[2] = (int16_t)raw;
    } else {
        uint8_t idx = *med_idx;
        med[idx] = (int16_t)raw;
        *med_idx = (uint8_t)((idx + 1u) % 3u);
    }
    int16_t m = smk37_med3(med[0], med[1], med[2]);
    int32_t target_q8 = (int32_t)m << 8;
    if (*samples == 0u) {
        *iir_q8 = target_q8;
    } else {
        *iir_q8 += (target_q8 - *iir_q8) / 4;
    }
    if (*samples < 8u) (*samples)++;
    return (*iir_q8 + 128) >> 8;
}

static void smk37_process_analog(uint8_t mux, uint8_t ch_idx, uint16_t raw)
{
    if (ch_idx < 2u) {
        uint8_t pad = (ch_idx == 0u) ? k_smk37_mux_pad_a[mux] : k_smk37_mux_pad_b[mux];
        uint16_t base = smk37_st.pad_base[pad];
        if (raw < base) {
            if (base > 0u) base--;
        } else if (base < smk37_pad_curve[pad][0] && raw < base + 12u) {
            base += 2u;
        }
        smk37_st.pad_base[pad] = base;

        uint16_t pbit = (uint16_t)(1u << pad);
        if (!(smk37_in.pads & pbit)) {
            if (smk37_st.pad_peak_cnt[pad] > 0u) {
                if (raw > smk37_st.pad_peak[pad]) smk37_st.pad_peak[pad] = raw;
                if (--smk37_st.pad_peak_cnt[pad] == 0u) {
                    uint32_t rel = (smk37_st.pad_peak[pad] > base)
                                       ? (uint32_t)(smk37_st.pad_peak[pad] - base) : 1u;
                    smk37_in.pad_vel[pad] = smk37_eval_curve(rel, smk37_pad_curve[pad]);
                    smk37_in.pads |= pbit;
                    smk37_st.pad_rel_cnt[pad] = 0u;
                }
            } else if (raw >= base + 36u) {
                smk37_st.pad_peak[pad] = raw;
                smk37_st.pad_peak_cnt[pad] = 2u;
            }
        } else {
            if (raw < base + 18u) {
                if (++smk37_st.pad_rel_cnt[pad] >= 2u) {
                    smk37_in.pads &= (uint16_t)~pbit;
                    smk37_st.pad_rel_cnt[pad] = 0u;
                }
            } else {
                smk37_st.pad_rel_cnt[pad] = 0u;
            }
        }
        return;
    }

    /* ch_idx == 2 -> mux C (PA10) */
    if (mux < 4u) {
        uint8_t f = k_smk37_mux_fader[mux];
        uint8_t idx = smk37_st.fader_med_idx[f];
        smk37_st.fader_med[f][idx] = (int16_t)raw;
        smk37_st.fader_med_idx[f] = (uint8_t)((idx + 1u) % 3u);
        int16_t med = smk37_med3(smk37_st.fader_med[f][0],
                                 smk37_st.fader_med[f][1],
                                 smk37_st.fader_med[f][2]);
        int32_t target_q8 = (int32_t)med << 8;
        if (smk37_st.fader_samples[f] < 3u) {
            smk37_st.fader_samples[f]++;
            smk37_st.fader_iir_q8[f] = target_q8;
            if (smk37_st.fader_samples[f] == 3u) smk37_in.fader_ready[f] = 1u;
        } else {
            smk37_st.fader_iir_q8[f] += (target_q8 - smk37_st.fader_iir_q8[f]) / 4;
        }
        int32_t filt = (smk37_st.fader_iir_q8[f] + 128) >> 8;
        int32_t val = (filt * 255 + 511) / 1023;
        if (filt <= 4) val = 0;
        else if (filt >= 1018) val = 255;
        int32_t cur = (int32_t)smk37_in.faders[f];
        if (!smk37_in.fader_ready[f] || val == 0 || val == 255 ||
            val - cur >= 2 || cur - val >= 2) {
            smk37_in.faders[f] = (uint8_t)val;
        }
    } else if (mux == 4u) {
        /* Pitch wheel: 3-sample median + IIR + 8-sample warmup (~535 rest) */
        if (smk37_st.pitch_samples == 0u) {
            smk37_st.pitch_med[0] = (int16_t)raw;
            smk37_st.pitch_med[1] = (int16_t)raw;
            smk37_st.pitch_med[2] = (int16_t)raw;
        } else {
            uint8_t idx = smk37_st.pitch_med_idx;
            smk37_st.pitch_med[idx] = (int16_t)raw;
            smk37_st.pitch_med_idx = (uint8_t)((idx + 1u) % 3u);
        }
        int16_t med = smk37_med3(smk37_st.pitch_med[0], smk37_st.pitch_med[1], smk37_st.pitch_med[2]);
        int32_t target_q8 = (int32_t)med << 8;
        if (smk37_st.pitch_samples < 8u) {
            smk37_st.pitch_samples++;
            if (smk37_st.pitch_samples == 1u) {
                smk37_st.pitch_iir_q8 = target_q8;
            } else {
                smk37_st.pitch_iir_q8 += (target_q8 - smk37_st.pitch_iir_q8) / 4;
            }
            smk37_in.pitch_bend = 0;
            if (smk37_st.pitch_samples == 8u) {
                int32_t filt = (smk37_st.pitch_iir_q8 + 128) >> 8;
                smk37_st.pitch_center    = filt;
                smk37_st.pitch_min       = filt - 70;
                smk37_st.pitch_max       = filt + 70;
                smk37_st.pitch_drift_cnt = 0u;
            }
            return;
        }
        smk37_st.pitch_iir_q8 += (target_q8 - smk37_st.pitch_iir_q8) / 4;
        int32_t filt = (smk37_st.pitch_iir_q8 + 128) >> 8;
        if (filt >= 200 && filt <= 850) {
            if (filt < smk37_st.pitch_min) smk37_st.pitch_min = filt;
            if (filt > smk37_st.pitch_max) smk37_st.pitch_max = filt;
        }
        int32_t diff = filt - smk37_st.pitch_center;
        int32_t dead = (smk37_in.pitch_bend == 0) ? 20 : 14;
        if (diff > -dead && diff < dead) {
            smk37_in.pitch_bend = 0;
            if (++smk37_st.pitch_drift_cnt >= 16u) {
                smk37_st.pitch_drift_cnt = 0u;
                if (diff > 0) smk37_st.pitch_center++;
                else if (diff < 0) smk37_st.pitch_center--;
            }
        } else {
            smk37_st.pitch_drift_cnt = 0u;
            int32_t b;
            if (diff >= dead) {
                int32_t span = smk37_st.pitch_max - smk37_st.pitch_center - 14;
                if (span < 20) span = 20;
                b = ((diff - 14) * 8191) / span;
                if (b > 8191) b = 8191;
            } else {
                int32_t span = smk37_st.pitch_center - smk37_st.pitch_min - 14;
                if (span < 20) span = 20;
                b = ((diff + 14) * 8192) / span;
                if (b < -8192) b = -8192;
            }
            int32_t cur = (int32_t)smk37_in.pitch_bend;
            if (cur == 0 || b == 8191 || b == -8192 || b - cur >= 192 || cur - b >= 192) {
                smk37_in.pitch_bend = (int16_t)b;
            }
        }
    } else if (mux == 5u) {
        /* Mod wheel: inverted (up = lower raw, bottom ~629, top ~474), median + IIR + warmup */
        if (smk37_st.mod_samples == 0u) {
            smk37_st.mod_med[0] = (int16_t)raw;
            smk37_st.mod_med[1] = (int16_t)raw;
            smk37_st.mod_med[2] = (int16_t)raw;
        } else {
            uint8_t idx = smk37_st.mod_med_idx;
            smk37_st.mod_med[idx] = (int16_t)raw;
            smk37_st.mod_med_idx = (uint8_t)((idx + 1u) % 3u);
        }
        int16_t med = smk37_med3(smk37_st.mod_med[0], smk37_st.mod_med[1], smk37_st.mod_med[2]);
        int32_t target_q8 = (int32_t)med << 8;
        if (smk37_st.mod_samples < 8u) {
            smk37_st.mod_samples++;
            if (smk37_st.mod_samples == 1u) {
                smk37_st.mod_iir_q8 = target_q8;
            } else {
                smk37_st.mod_iir_q8 += (target_q8 - smk37_st.mod_iir_q8) / 4;
            }
            smk37_in.mod_wheel = 0u;
            if (smk37_st.mod_samples == 8u) {
                int32_t filt = (smk37_st.mod_iir_q8 + 128) >> 8;
                smk37_st.mod_max = filt;
                smk37_st.mod_min = filt - 120;
            }
            return;
        }
        smk37_st.mod_iir_q8 += (target_q8 - smk37_st.mod_iir_q8) / 4;
        int32_t filt = (smk37_st.mod_iir_q8 + 128) >> 8;
        if (filt >= 200 && filt <= 850) {
            if (filt > smk37_st.mod_max) smk37_st.mod_max = filt;
            if (filt < smk37_st.mod_min) smk37_st.mod_min = filt;
        }
        int32_t span = smk37_st.mod_max - smk37_st.mod_min - 12;
        if (span < 20) span = 20;
        int32_t pos = smk37_st.mod_max - filt;
        int32_t mv;
        if (pos <= 12) {
            mv = 0;
        } else {
            mv = ((pos - 12) * 127) / span;
            if (mv > 127) mv = 127;
        }
        int32_t cur = (int32_t)smk37_in.mod_wheel;
        if (mv == 0 || mv == 127 || mv - cur >= 2 || cur - mv >= 2) {
            smk37_in.mod_wheel = (uint8_t)mv;
        }
    } else if (mux == 6u) {
        smk37_in.pedal_raw = raw;
        uint8_t was_samples = smk37_st.pedal_samples;
        int32_t filt = smk37_analog_iir_step(smk37_st.pedal_med, &smk37_st.pedal_med_idx,
                                             &smk37_st.pedal_iir_q8, &smk37_st.pedal_samples, raw);
        if (was_samples < 8u) {
            smk37_in.pedal_down = 0u;
            if (smk37_st.pedal_samples == 8u) {
                smk37_st.pedal_rest = filt;
                smk37_st.pedal_deb  = 0u;
            }
            return;
        }
        int32_t d = filt - smk37_st.pedal_rest;
        if (d < 0) d = -d;
        uint8_t want = smk37_in.pedal_down ? (d > 180 ? 1u : 0u) : (d >= 280 ? 1u : 0u);
        if (want != smk37_in.pedal_down) {
            if (++smk37_st.pedal_deb >= 3u) {
                smk37_in.pedal_down = want;
                smk37_st.pedal_deb  = 0u;
            }
        } else {
            smk37_st.pedal_deb = 0u;
        }
    } else {
        smk37_in.batt_raw = raw;
    }
}

static void smk37_process_frame(void)
{
    /* 1. 18 Buttons (3-frame debounce) */
    for (uint32_t b = 0u; b < SMK37_NBTN; b++) {
        uint8_t code = k_smk37_btns[b];
        uint8_t closed = (uint8_t)((smk37_st.col_raw[code >> 4] >> (code & 7u)) & 1u);
        uint32_t bit = 1u << b;
        uint8_t on = ((smk37_in.buttons & bit) != 0u) ? 1u : 0u;
        if (closed == on) {
            smk37_st.btn_cnt[b] = 0u;
        } else if (++smk37_st.btn_cnt[b] >= 3u) {
            smk37_st.btn_cnt[b] = 0u;
            smk37_in.buttons ^= bit;
        }
    }

    /* 2. 37 Dual-contact velocity keys */
    uint32_t now_tk = fm1_ticks();
    for (uint32_t k = 0u; k < SMK37_NKEY; k++) {
        uint8_t c1_code = k_smk37_keys[k].c1;
        uint8_t c2_code = k_smk37_keys[k].c2;
        uint8_t c1 = (uint8_t)((smk37_st.col_raw[c1_code >> 4] >> (c1_code & 7u)) & 1u);
        uint8_t c2 = (uint8_t)((smk37_st.col_raw[c2_code >> 4] >> (c2_code & 7u)) & 1u);
        uint64_t kbit = 1ULL << k;
        uint8_t on = ((smk37_in.keys & kbit) != 0ULL) ? 1u : 0u;

        if (!on) {
            if (c1 && !smk37_st.key_c1_seen[k]) {
                smk37_st.key_c1_seen[k] = 1u;
                smk37_st.key_t1[k]      = now_tk;
                smk37_st.key_c2_cnt[k]  = 0u;
            } else if (!c1) {
                smk37_st.key_c1_seen[k] = 0u;
                smk37_st.key_c2_cnt[k]  = 0u;
            }
            if (smk37_st.key_c1_seen[k] && c2) {
                uint32_t dt_01ms = (uint32_t)(now_tk - smk37_st.key_t1[k]) / (100u * FM1_TICKS_PER_US);
                uint32_t T = 10u + dt_01ms;
                uint32_t x = (T > 1022u) ? 1u : (1023u - T);
                smk37_in.key_vel[k] = smk37_eval_curve(x, smk37_key_curve[k]);
                smk37_in.keys |= kbit;
                smk37_st.key_rel_cnt[k] = 0u;
            }
        } else {
            if (!c1) {
                if (++smk37_st.key_rel_cnt[k] >= 5u) {
                    smk37_in.keys &= ~kbit;
                    smk37_st.key_rel_cnt[k] = 0u;
                    smk37_st.key_c1_seen[k] = 0u;
                    smk37_st.key_c2_cnt[k]  = 0u;
                }
            } else {
                smk37_st.key_rel_cnt[k] = 0u;
            }
        }
    }

    /* 3. 8 Quadrature encoders K1..K8 (stable 2 frames + 6-bit history, /4 per detent) */
    for (uint32_t e = 0u; e < SMK37_NENC; e++) {
        uint8_t ca = k_smk37_encs[e][0];
        uint8_t cb = k_smk37_encs[e][1];
        uint8_t a  = (uint8_t)((smk37_st.col_raw[ca >> 4] >> (ca & 7u)) & 1u);
        uint8_t b  = (uint8_t)((smk37_st.col_raw[cb >> 4] >> (cb & 7u)) & 1u);
        uint8_t s  = (uint8_t)(a | (b << 1));

        if (!smk37_st.enc_init) {
            smk37_st.enc_cand[e]   = s;
            smk37_st.enc_stable[e] = s;
            smk37_st.enc_cnt[e]    = 0u;
            smk37_st.enc_hist[e]   = (uint8_t)(s | (s << 2) | (s << 4));
            smk37_st.enc_sub[e]    = 0;
            continue;
        }

        if (s != smk37_st.enc_cand[e]) {
            smk37_st.enc_cand[e] = s;
            smk37_st.enc_cnt[e]  = 1u;
        } else if (smk37_st.enc_cnt[e] < 2u) {
            if (++smk37_st.enc_cnt[e] >= 2u && s != smk37_st.enc_stable[e]) {
                smk37_st.enc_stable[e] = s;
                uint8_t h = (uint8_t)(((smk37_st.enc_hist[e] << 2) | s) & 0x3Fu);
                smk37_st.enc_hist[e] = h;
                if (h == 0x07u || h == 0x1Eu || h == 0x21u || h == 0x38u) {
                    smk37_st.enc_sub[e]--;
                } else if (h == 0x0Bu || h == 0x12u || h == 0x2Du || h == 0x34u) {
                    smk37_st.enc_sub[e]++;
                }
                if (smk37_st.enc_sub[e] >= 4) {
                    smk37_st.enc_sub[e] -= 4;
                    smk37_in.enc_steps[e]++;
                } else if (smk37_st.enc_sub[e] <= -4) {
                    smk37_st.enc_sub[e] += 4;
                    smk37_in.enc_steps[e]--;
                }
            }
        }
    }
    smk37_st.enc_init = 1u;
    smk37_in.frames++;
}

static void smk37_input_init(int (*trim_read_fn)(uint32_t off, void *dst, uint32_t len))
{
    memset((void *)&smk37_in, 0, sizeof(smk37_in));
    memset(&smk37_st, 0, sizeof(smk37_st));
    for (uint32_t p = 0u; p < SMK37_NPAD; p++) smk37_st.pad_base[p] = 100u;
    smk37_btn_led_mask[0] = 0u;
    smk37_btn_led_mask[1] = 0u;
    smk37_load_trim(trim_read_fn);

    /* SPI2 group C: PA3 CLK, PA4 MOSI; PA1 latch, PA0 OE low */
    SMK37_IOMAP_CON1 = (SMK37_IOMAP_CON1 & ~(3u << 16)) | (2u << 16);
    {
        uint32_t ctrl_a = (1u << 0) | (1u << 1) | (1u << 3) | (1u << 4);
        FM1_PR(FM1_PA, FM1_DIE) |= ctrl_a;
        FM1_PR(FM1_PA, FM1_PU)  &= ~ctrl_a;
        FM1_PR(FM1_PA, FM1_PD)  &= ~ctrl_a;
        FM1_PR(FM1_PA, FM1_OUT) &= ~ctrl_a;
        FM1_PR(FM1_PA, FM1_DIR) &= ~ctrl_a;
    }

    /* 8 return rows: PA2, PA5, PA6, PA7, PA9 and PH6, PH8, PH9 (inputs + pull-ups) */
    {
        uint32_t ra = (1u << 2) | (1u << 5) | (1u << 6) | (1u << 7) | (1u << 9);
        uint32_t rh = (1u << 6) | (1u << 8) | (1u << 9);
        FM1_PR(FM1_PA, FM1_DIE) |= ra;
        FM1_PR(FM1_PA, FM1_DIR) |= ra;
        FM1_PR(FM1_PA, FM1_PD)  &= ~ra;
        FM1_PR(FM1_PA, FM1_PU)  |= ra;

        FM1_PR(FM1_PH, FM1_DIE) |= rh;
        FM1_PR(FM1_PH, FM1_DIR) |= rh;
        FM1_PR(FM1_PH, FM1_PD)  &= ~rh;
        FM1_PR(FM1_PH, FM1_PU)  |= rh;
    }

    /* Analog mux inputs: ch1 PA8, ch2 PA10, ch8 PC9 (analog, no pulls; never touch PB1!) */
    {
        uint32_t aa = (1u << 8) | (1u << 10);
        uint32_t ac = (1u << 9);
        FM1_PR(FM1_PA, FM1_DIE) &= ~aa;
        FM1_PR(FM1_PA, FM1_PU)  &= ~aa;
        FM1_PR(FM1_PA, FM1_PD)  &= ~aa;
        FM1_PR(FM1_PA, FM1_DIR) |= aa;

        FM1_PR(FM1_PC, FM1_DIE) &= ~ac;
        FM1_PR(FM1_PC, FM1_PU)  &= ~ac;
        FM1_PR(FM1_PC, FM1_PD)  &= ~ac;
        FM1_PR(FM1_PC, FM1_DIR) |= ac;
    }

    SMK37_SPI2_CON  = 0x4020u;
    SMK37_SPI2_BAUD = 5u;
    SMK37_SPI2_CON |= 1u;

    /* Prime pipeline: shift & latch col 0 + mux 0, then pre-shift col 1 + mux 0 */
    smk37_set_led_group_common(0u);
    smk37_spi2_start(0u, 0u, 0u);
    smk37_spi2_wait();
    smk37_latch_pulse();
    smk37_st.latched_col = 0u;
    smk37_st.latched_mux = 0u;
    smk37_st.adc_ch_idx  = 0u; /* step 0 = 100 us mux settle before sampling */
    smk37_spi2_start(1u, 0u, 0u);
}

/* Called at 10 kHz from TIMER5 / 2. Non-blocking ADC + SPI2 DMA pipeline (< 4 us ISR cost). */
static void smk37_input_tick(void)
{
    /* 4-step mux schedule per address: 0=settle 100us, 1=ch1(PA8), 2=ch8(PC9), 3=ch2(PA10) */
    static const uint8_t k_adc_ch[4] = { 0xFFu, 1u, 8u, 2u };

    /* 1. Harvest previous tick's ADC result (100 us elapsed >= 40 us conversion) */
    if (smk37_st.adc_pend) {
        if (SMK37_ADC_CON & 0x80u) {
            uint16_t raw = (uint16_t)(SMK37_ADC_RES & 0x3FFu);
            smk37_adc_abort();
            smk37_in.adc_ok++;
            if (smk37_st.adc_ch_idx >= 1u && smk37_st.adc_ch_idx <= 3u) {
                smk37_process_analog(smk37_st.latched_mux,
                                     (uint8_t)(smk37_st.adc_ch_idx - 1u), raw);
            }
        } else {
            smk37_adc_abort();
            smk37_in.adc_miss++;
        }
    }

    /* 2. Read return rows for the column latched one step ago (aligned by +1 pipeline offset) */
    uint8_t cur_col = smk37_st.latched_col;
    uint8_t read_col = (uint8_t)((cur_col + 1u) & 15u);
    smk37_st.col_raw[read_col] = (uint8_t)smk37_read_rows();
    if (read_col == SMK37_NCOL - 1u) {
        smk37_process_frame();
    }

    /* 3. Advance 4-step ADC channel / mux schedule */
    uint8_t next_ch = (uint8_t)((smk37_st.adc_ch_idx + 1u) & 3u);
    uint8_t next_mux = smk37_st.latched_mux;
    if (next_ch == 0u) {
        next_mux = (uint8_t)((next_mux + 1u) & 7u);
    }
    smk37_st.adc_ch_idx = next_ch;

    /* 4. Latch the word shifted during previous tick (blank LED commons across latch to prevent ghosting) */
    smk37_spi2_wait();
    uint8_t new_latched_col = (uint8_t)((cur_col + 1u) & 15u);
    if (new_latched_col == 0u) {
        smk37_blank_led_commons();
        smk37_st.led_group ^= 1u;
    }
    smk37_latch_pulse();
    if (new_latched_col == 0u) {
        smk37_set_led_group_common(smk37_st.led_group);
    }
    smk37_st.latched_col = new_latched_col;
    if (next_ch == 0u) {
        /* New mux address just latched: step 0 lets analog muxes settle for 100 us */
        smk37_st.latched_mux = next_mux;
    }

    /* 5. Start next non-blocking ADC conversion (skip on settle step 0) */
    if (k_adc_ch[next_ch] != 0xFFu) {
        smk37_adc_start_fast(k_adc_ch[next_ch]);
    }

    /* 6. Pre-shift next column's 595 word (carrying next_mux for upcoming settle cycle) */
    uint8_t preshift_col = (uint8_t)((new_latched_col + 1u) & 15u);
    uint8_t preshift_grp = (preshift_col == 0u) ? (uint8_t)(smk37_st.led_group ^ 1u) : smk37_st.led_group;
    uint8_t preshift_mux = (next_ch == 3u) ? (uint8_t)((smk37_st.latched_mux + 1u) & 7u) : smk37_st.latched_mux;
    smk37_spi2_start(preshift_col, preshift_mux, preshift_grp);
}

static inline void smk37_set_btn_led(uint8_t id, uint8_t on)
{
    if (id >= SMK37_NLED) return;
    uint8_t  grp = k_smk37_leds[id][0];
    uint16_t bit = (uint16_t)(1u << k_smk37_leds[id][1]);
    if (on) smk37_btn_led_mask[grp] |= bit;
    else    smk37_btn_led_mask[grp] &= (uint16_t)~bit;
}

static inline int32_t smk37_enc_take(uint32_t idx)
{
    if (idx >= SMK37_NENC) return 0;
    __asm__ volatile("cli");
    int32_t v = smk37_in.enc_steps[idx];
    smk37_in.enc_steps[idx] = 0;
    __asm__ volatile("sti");
    return v;
}
