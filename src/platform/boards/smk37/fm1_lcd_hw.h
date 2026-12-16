/* SPDX-License-Identifier: MPL-2.0
 * SUM-1 clean-room M-VAVE SMK-37 ST7789V LCD hardware transport.
 *
 * Wiring on SMK-37 (Pro / Elite / MKE-P37):
 *   SPI1 group A (IOMAP_CON1 bit 4 = 0): CLK PB6, MOSI PB7
 *   D/C: PB5 (low = command, high = data)
 *   CS:  PC8 (active low)
 *   Backlight: always on when powered (never touch PA2: PA2 is a key-matrix row). */
#pragma once
#include <stdint.h>
#include "fm1_cc.h"

#ifndef FM1_LCD_REG
#define FM1_LCD_REG(addr) (*(volatile uint32_t *)(addr))
#endif

#define FM1_LCD_PB_OUT     FM1_LCD_REG(0x50040u)
#define FM1_LCD_PB_DIR     FM1_LCD_REG(0x50048u)
#define FM1_LCD_PC_OUT     FM1_LCD_REG(0x50080u)
#define FM1_LCD_PC_DIR     FM1_LCD_REG(0x50088u)
#define FM1_LCD_IOMAP_CON1 FM1_LCD_REG(0x51020u)
#define FM1_LCD_SPI_CON    FM1_LCD_REG(0x11D00u)
#define FM1_LCD_SPI_BAUD   FM1_LCD_REG(0x11D04u)
#define FM1_LCD_SPI_BUF    FM1_LCD_REG(0x11D08u)
#define FM1_LCD_SPI_ADR    FM1_LCD_REG(0x11D0Cu)
#define FM1_LCD_SPI_CNT    FM1_LCD_REG(0x11D10u)

#define FM1_LCD_DC         (1u << 5)   /* PB5 */
#define FM1_LCD_CLK        (1u << 6)   /* PB6 */
#define FM1_LCD_DO         (1u << 7)   /* PB7 */
#define FM1_LCD_CS         (1u << 8)   /* PC8 */

static uint32_t fm1_lcd_timeouts;

FM1_INLINE void fm1_lcd_hw_init(void)
{
    FM1_LCD_IOMAP_CON1 &= ~0x10u; /* SPI1 group A: PB6 CLK, PB7 MOSI */
    FM1_LCD_PC_OUT |= FM1_LCD_CS;
    FM1_LCD_PC_DIR &= ~FM1_LCD_CS;
    FM1_LCD_PB_OUT &= ~(FM1_LCD_DC | FM1_LCD_CLK | FM1_LCD_DO);
    FM1_LCD_PB_DIR &= ~(FM1_LCD_DC | FM1_LCD_CLK | FM1_LCD_DO);
    FM1_LCD_SPI_CON = 0x4021u;
    FM1_LCD_SPI_BAUD = 4u;
}

FM1_INLINE void fm1_lcd_backlight(uint32_t on)
{
    (void)on; /* Backlight is wired on whenever unit is powered; never touch PA2. */
}

FM1_INLINE void fm1_lcd_baud(uint32_t b) { FM1_LCD_SPI_BAUD = b; }

static int fm1_lcd_wait(void)
{
    uint32_t n;
    int rc = 0;
    for (n = 0; n < 4000000u && !(FM1_LCD_SPI_CON & 0x8000u); n++)
        ;
    if (n == 4000000u) {
        fm1_lcd_timeouts++;
        rc = -1;
    }
    FM1_LCD_SPI_CON |= 0x4000u;
    return rc;
}

FM1_INLINE void fm1_lcd_spi_off(void) { FM1_LCD_SPI_CON &= ~1u; }

FM1_INLINE void fm1_lcd_deselect(void) { FM1_LCD_PC_OUT |= FM1_LCD_CS; }

FM1_INLINE void fm1_lcd_send_cmd(uint8_t c)
{
    FM1_LCD_PB_OUT &= ~FM1_LCD_DC;
    FM1_LCD_PC_OUT &= ~FM1_LCD_CS;
    FM1_LCD_SPI_CON |= 0x4000u;
    FM1_LCD_SPI_BUF = c;
}

FM1_INLINE void fm1_lcd_send_data(const void *p, uint32_t n)
{
    FM1_LCD_PB_OUT |= FM1_LCD_DC;
    FM1_LCD_PC_OUT &= ~FM1_LCD_CS;
    FM1_LCD_SPI_CON |= 0x4000u;
    FM1_LCD_SPI_ADR = (uint32_t)(uintptr_t)p;
    FM1_LCD_SPI_CNT = n;
}
