/* SPDX-License-Identifier: MPL-2.0
 * SUM-1 clean-room M-VAVE SMK-37 16-pad WS2812 RGB LED driver.
 *
 * Shares SPI1 with the ST7789V LCD:
 *   LCD  uses SPI1 group A (IOMAP_CON1 bit 4 = 0, PB6/PB7, CS PC8)
 *   Pads use  SPI1 group B (IOMAP_CON1 bit 4 = 1, MOSI PC10, BAUD 8 ~= 6.67 MHz)
 * PC9 (group B CLK) is untouched because it is ADC ch8 for bottom-row pads!
 *
 * Always flush from the main loop ONLY when LCD transfers are finished (PC8 high). */
#pragma once
#include <stdint.h>
#include <string.h>
#include "fm1_gpio.h"
#include "fm1_lcd_hw.h"

#define SMK37_PAD_COUNT      16u
#define SMK37_PAD_RST_BYTES  256u
#define SMK37_PAD_TRAIL_BYTES 64u
#define SMK37_PAD_FRAME_LEN  (SMK37_PAD_RST_BYTES + SMK37_PAD_COUNT * 24u + SMK37_PAD_TRAIL_BYTES)

/* Hardware pad index (0..7 top row L..R, 8..15 bottom row L..R) -> WS2812 chain slot */
static const uint8_t k_smk37_pad_chain[SMK37_PAD_COUNT] = {
    0u, 15u, 14u, 13u, 12u, 11u, 10u, 9u,
    1u,  2u,  3u,  4u,  5u,  6u,  7u, 8u
};

static uint8_t smk37_pad_dma[SMK37_PAD_FRAME_LEN] __attribute__((aligned(4)));
static uint8_t smk37_pad_rgb_cur[SMK37_PAD_COUNT][3];
static uint8_t smk37_pad_dirty;
static uint8_t smk37_pad_bright_level; /* 0=HIGH 100%, 1=MED 50%, 2=LOW 25%, 3=OFF 0% */

static void smk37_padled_init(void)
{
    memset(smk37_pad_dma, 0, sizeof(smk37_pad_dma));
    /* Pre-fill all 16x24 LED bit slots with 0xC0 (WS2812 '0' bit) so unlit pads never emit 0x00 reset pulses. */
    memset(&smk37_pad_dma[SMK37_PAD_RST_BYTES], 0xC0u, SMK37_PAD_COUNT * 24u);
    memset(smk37_pad_rgb_cur, 0, sizeof(smk37_pad_rgb_cur));
    /* Keep PC10 clean low push-pull output between LED frames so WS2812 latch is always met. */
    FM1_PR(FM1_PC, FM1_PU)  &= ~(1u << 10);
    FM1_PR(FM1_PC, FM1_PD)  &= ~(1u << 10);
    FM1_PR(FM1_PC, FM1_DIE) |= (1u << 10);
    FM1_LCD_PC_OUT &= ~(1u << 10);
    FM1_LCD_PC_DIR &= ~(1u << 10);
    smk37_pad_dirty = 1u;
}

static void smk37_padled_encode_byte(uint8_t *dst, uint8_t val)
{
    for (uint32_t b = 0u; b < 8u; b++) {
        dst[b] = (val & (0x80u >> b)) ? 0xF0u : 0xC0u;
    }
}

static uint8_t smk37_padled_scale(uint8_t v)
{
    if (smk37_pad_bright_level == 0u) return v;
    if (smk37_pad_bright_level >= 3u || v == 0u) return 0u;
    uint8_t s = (uint8_t)(v >> smk37_pad_bright_level);
    return (s == 0u) ? 1u : s;
}

static void smk37_padled_encode_pad(uint8_t pad)
{
    uint32_t slot = k_smk37_pad_chain[pad];
    uint8_t *dst = &smk37_pad_dma[SMK37_PAD_RST_BYTES + slot * 24u];
    /* WS2812 GRB byte order */
    smk37_padled_encode_byte(dst + 0u,  smk37_padled_scale(smk37_pad_rgb_cur[pad][1]));
    smk37_padled_encode_byte(dst + 8u,  smk37_padled_scale(smk37_pad_rgb_cur[pad][0]));
    smk37_padled_encode_byte(dst + 16u, smk37_padled_scale(smk37_pad_rgb_cur[pad][2]));
}

static void smk37_padled_set_brightness(uint8_t level)
{
    level &= 3u;
    if (smk37_pad_bright_level == level) return;
    smk37_pad_bright_level = level;
    for (uint8_t p = 0u; p < SMK37_PAD_COUNT; p++) {
        smk37_padled_encode_pad(p);
    }
    smk37_pad_dirty = 1u;
}

static void smk37_padled_set(uint8_t pad, uint8_t r, uint8_t g, uint8_t b)
{
    if (pad >= SMK37_PAD_COUNT) return;
    if (smk37_pad_rgb_cur[pad][0] == r &&
        smk37_pad_rgb_cur[pad][1] == g &&
        smk37_pad_rgb_cur[pad][2] == b) {
        return;
    }
    smk37_pad_rgb_cur[pad][0] = r;
    smk37_pad_rgb_cur[pad][1] = g;
    smk37_pad_rgb_cur[pad][2] = b;

    smk37_padled_encode_pad(pad);
    smk37_pad_dirty = 1u;
}

static void smk37_padled_flush(void)
{
    if (!smk37_pad_dirty) return;
    smk37_pad_dirty = 0u;

    /* Ensure LCD is deselected and SPI1 is disabled/idle before switching pin group */
    FM1_LCD_PC_OUT |= FM1_LCD_CS;
    FM1_LCD_PC_OUT &= ~(1u << 10);
    FM1_LCD_PC_DIR &= ~(1u << 10);

    FM1_LCD_SPI_CON = 0x4020u;   /* EN=0 before IOMAP/BAUD change */
    __asm__ volatile("csync" ::: "memory");
    FM1_LCD_IOMAP_CON1 |= 0x10u; /* SPI1 group B -> MOSI on PC10 */
    FM1_LCD_SPI_BAUD = 8u;       /* ~6.67 MHz (1.2 us per WS2812 bit) */
    FM1_LCD_SPI_CON = 0x4021u;
    __asm__ volatile("csync" ::: "memory");
    FM1_LCD_SPI_ADR = (uint32_t)(uintptr_t)smk37_pad_dma;
    FM1_LCD_SPI_CNT = (uint32_t)sizeof(smk37_pad_dma);
    (void)fm1_lcd_wait();

    FM1_LCD_SPI_CON = 0x4020u;   /* EN=0 before restoring group A */
    FM1_LCD_PC_OUT &= ~(1u << 10);
    FM1_LCD_IOMAP_CON1 &= ~0x10u; /* Restore SPI1 group A for ST7789V LCD */
    FM1_LCD_SPI_BAUD = 4u;
    FM1_LCD_SPI_CON = 0x4021u;
    __asm__ volatile("csync" ::: "memory");
}
