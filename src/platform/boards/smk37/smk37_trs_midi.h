/* SPDX-License-Identifier: MPL-2.0
 * SUM-1 clean-room M-VAVE SMK-37 TRS MIDI Out (UART1 TX on PC7, 31250 baud).
 *
 * Non-blocking 128-byte ring drained one byte per poll tick so audio/USB ISRs
 * are never stalled. */
#pragma once
#include <stdint.h>

#define SMK37_UT1_CON0      (*(volatile uint32_t *)0x12100u)
#define SMK37_UT1_CON1      (*(volatile uint32_t *)0x12104u)
#define SMK37_UT1_BAUD      (*(volatile uint32_t *)0x12108u)
#define SMK37_UT1_BUF       (*(volatile uint32_t *)0x1210Cu)
#define SMK37_CLK_CON1      (*(volatile uint32_t *)0x10010u)
#define SMK37_IOMAP_CON3    (*(volatile uint32_t *)0x51028u)
#define SMK37_PC_OUT        (*(volatile uint32_t *)0x50080u)
#define SMK37_PC_DIR        (*(volatile uint32_t *)0x50088u)
#define SMK37_PC_DIE        (*(volatile uint32_t *)0x5008Cu)
#define SMK37_PC_PU         (*(volatile uint32_t *)0x50090u)
#define SMK37_PC_PD         (*(volatile uint32_t *)0x50094u)

#define SMK37_TRS_RING_N    128u
static volatile uint8_t smk37_trs_ring[SMK37_TRS_RING_N];
static volatile uint16_t smk37_trs_w, smk37_trs_r;
static uint8_t smk37_trs_ready;

static void smk37_trs_midi_init(void)
{
    SMK37_UT1_CON0 = 0x3400u; /* off, pendings cleared */
    SMK37_UT1_CON1 = 0u;
    SMK37_CLK_CON1 = (SMK37_CLK_CON1 & ~(3u << 10)) | (1u << 10); /* PLL48M */

    /* Route UART1 TX via IOMAP_CON3 bits [23:20] = 1, bit 7 clear */
    SMK37_IOMAP_CON3 = (SMK37_IOMAP_CON3 & ~((1u << 7) | (0xFu << 20))) | (1u << 20);
    {
        uint32_t m = (1u << 7); /* PC7 */
        SMK37_PC_PU  |= m;
        SMK37_PC_PD  |= m;
        SMK37_PC_OUT &= ~m;
        SMK37_PC_DIR &= ~m;
        SMK37_PC_DIE |= m;
    }

    SMK37_UT1_BAUD = 383u; /* 48000000 / (31250 * 4) - 1 */
    SMK37_UT1_CON0 = 0x3400u;
    __asm__ volatile("csync" ::: "memory");
    SMK37_UT1_CON0 |= 1u; /* UTEN */
    smk37_trs_ready = 1u;
}

static inline void smk37_trs_midi_put(uint8_t b)
{
    if (!smk37_trs_ready) return;
    uint16_t nxt = (uint16_t)((smk37_trs_w + 1u) & (SMK37_TRS_RING_N - 1u));
    if (nxt == smk37_trs_r) return;
    smk37_trs_ring[smk37_trs_w] = b;
    smk37_trs_w = nxt;
}

static inline void smk37_trs_midi_send_ump(uint32_t ump)
{
    uint8_t cin = (uint8_t)(ump & 0x0Fu);
    uint8_t b0  = (uint8_t)((ump >> 8) & 0xFFu);
    uint8_t b1  = (uint8_t)((ump >> 16) & 0xFFu);
    uint8_t b2  = (uint8_t)((ump >> 24) & 0xFFu);
    uint8_t n   = 0u;
    if (cin == 0x8u || cin == 0x9u || cin == 0xAu || cin == 0xBu || cin == 0xEu) n = 3u;
    else if (cin == 0xCu || cin == 0xDu) n = 2u;
    else if (cin == 0xFu) n = 1u;
    if (n >= 1u) smk37_trs_midi_put(b0);
    if (n >= 2u) smk37_trs_midi_put(b1);
    if (n >= 3u) smk37_trs_midi_put(b2);
}

static inline void smk37_trs_midi_poll(void)
{
    if (!smk37_trs_ready || smk37_trs_r == smk37_trs_w) return;
    if (SMK37_UT1_CON0 & (1u << 15)) { /* TPND */
        SMK37_UT1_CON0 |= (1u << 13);  /* clear TPND */
        SMK37_UT1_BUF = smk37_trs_ring[smk37_trs_r];
        smk37_trs_r = (uint16_t)((smk37_trs_r + 1u) & (SMK37_TRS_RING_N - 1u));
    }
}
