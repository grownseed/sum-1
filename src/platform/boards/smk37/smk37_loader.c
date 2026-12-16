/* SPDX-License-Identifier: MPL-2.0
 * SUM-1 clean-room M-VAVE SMK-37 RAM Update Loader (ota.bin).
 *
 * Uses felucca-bsp's MPL-2.0 USB, flash, and OTA framing with SMK-37 LCD pins
 * (PB6/PB7/PC8/PB5) and strict SMK-37 flash bounds:
 *   - Writes ONLY app area [0x004000..0x09D000) and update record cleanup in [0x09D000..0x0C0000).
 *   - NEVER erases or writes [0x000000..0x004000), [0x0C0000..0x0C2000) (BTIF/USRTRIM),
 *     or [0x0EA000..0x100000) (USR/key_mac). */
#include <stdint.h>
#include "s1_board_cfg.h"

#define FELUCCA_LOADER      1
#define FELUCCA_CDC         0
#define FELUCCA_OTA         1
#define FELUCCA_OTA_DRYRUN  0
#define FELUCCA_USB_PID     0x0002

#undef FELUCCA_ID
#if defined(S1_SMK_MODEL_PRO) && S1_SMK_MODEL_PRO
#define FELUCCA_ID          "ota-SMK-37 Pro_900"
#elif defined(S1_SMK_MODEL_MKE) && S1_SMK_MODEL_MKE
#define FELUCCA_ID          "ota-MKE-P37_900"
#else
#define FELUCCA_ID          "ota-SMK-37 Elite_900"
#endif

#define LDR_APP_LO          0x00004000u
#define LDR_APP_HI          0x0009D000u
#define LDR_NSEC            ((LDR_APP_HI - LDR_APP_LO) >> 12)
#define LDR_FL_MAX          0x00100000u
#define LDR_NMAX            (LDR_FL_MAX >> 12)
#define LDR_FAST_CHUNK      4096u
#define LDR_FAST_CMD        0x31u
#define LDR_CHECK_CMD       0x32u
#define LDR_CHECK_EVERY     8u
#define LDR_CHECK_MS        100u
#define LDR_TBL             0xD0000000u
#define OTA_FRAME_MAX       4200u
#define RING_PUBLISH()      __asm__ volatile("" ::: "memory")

#include "fm1_time.h"
#include "fm1_sys.h"

#define FL_RANGE_OK(off, n) \
    (FL_IN(off, n, 0x00004000u, 0x0009D000u) || \
     FL_IN(off, n, 0x0009D000u, 0x000C0000u))

#include "fm1_flash.h"
#include "libc.c"
#include "usb.c"
#include "fm1_lcd_hw.h"
#include "fm1_lcd_init.h"

_Static_assert(((LDR_FAST_CHUNK + 15u) * 8u + 6u) / 7u + 2u <= FELUCCA_SX_IN, "FELUCCA_SX_IN too small");
_Static_assert(LDR_FAST_CHUNK + 15u <= OTA_FRAME_MAX, "OTA_FRAME_MAX too small");
_Static_assert(LDR_NMAX * 6u <= LDR_FAST_CHUNK, "sector table fits in one 4 KiB read");

/* ---- Minimal SMK-37 Update Screen (RAM-only buffers for SPI1 DMA) ---- */
#define SCR_BG      0xFFBDu
#define SCR_BAR     0xBA43u
#define SCR_TRACK   0xEEF9u
#define SCR_BAR_X   30u
#define SCR_BAR_Y   138u
#define SCR_BAR_W   180u
#define SCR_BAR_H   14u

static uint16_t scr_strip[240u * 14u];
static uint8_t  scr_arg[16];
static uint32_t scr_shown;
static uint32_t scr_quiet;
static uint32_t scr_wait;
static uint32_t scr_sweep;
static uint8_t  scr_on;
static uint8_t  scr_armed;
static uint8_t  scr_lost;

static void scr_cmd(uint8_t c)
{
    fm1_lcd_send_cmd(c);
    (void)fm1_lcd_wait();
    fm1_lcd_deselect();
}

static void scr_data(const void *p, uint32_t n)
{
    fm1_lcd_send_data(p, n);
    (void)fm1_lcd_wait();
    fm1_lcd_deselect();
}

static void scr_window(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1)
{
    scr_arg[0] = (uint8_t)(x0 >> 8); scr_arg[1] = (uint8_t)x0;
    scr_arg[2] = (uint8_t)(x1 >> 8); scr_arg[3] = (uint8_t)x1;
    scr_cmd(0x2A);
    scr_data(scr_arg, 4);
    scr_arg[4] = (uint8_t)(y0 >> 8); scr_arg[5] = (uint8_t)y0;
    scr_arg[6] = (uint8_t)(y1 >> 8); scr_arg[7] = (uint8_t)y1;
    scr_cmd(0x2B);
    scr_data(scr_arg + 4, 4);
    scr_cmd(0x2C);
}

static uint16_t scr_swap(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }

static void scr_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t c)
{
    uint32_t n = w * h;
    uint32_t k = 240u * 14u;
    for (uint32_t i = 0u; i < k && i < n; i++) scr_strip[i] = scr_swap(c);
    scr_window(x, y, x + w - 1u, y + h - 1u);
    while (n > 0u) {
        uint32_t chunk = (k > n) ? n : k;
        scr_data(scr_strip, chunk * 2u);
        n -= chunk;
    }
}

static void ldr_screen_init(void)
{
    fm1_lcd_hw_init();
    fm1_delay_ms(20);
    for (uint32_t i = 0u; i < sizeof(FM1_LCD_INIT); i += 2u + FM1_LCD_INIT[i + 1u]) {
        const uint8_t *c = &FM1_LCD_INIT[i];
        if (c[0] == FM1_LCD_INIT_WAIT) {
            fm1_delay_ms(c[2]);
            continue;
        }
        scr_cmd(c[0]);
        for (uint32_t k = 0u; k < c[1]; k++) scr_arg[k] = c[2u + k];
        if (c[1]) scr_data(scr_arg, c[1]);
    }
    scr_fill(0, 0, 240, 240, SCR_BG);
    scr_fill(SCR_BAR_X, SCR_BAR_Y, SCR_BAR_W, SCR_BAR_H, SCR_TRACK);
    scr_cmd(0x29);
    scr_on = 1u;
}

static void ldr_screen_progress(uint32_t done, uint32_t total)
{
    if (!scr_on || !total) return;
    if (!scr_armed && scr_sweep) {
        scr_fill(SCR_BAR_X + scr_sweep - 1u, SCR_BAR_Y, 24u, SCR_BAR_H, SCR_TRACK);
    }
    scr_armed = 1u;
    uint32_t px = (done >= total) ? SCR_BAR_W : (done * SCR_BAR_W / total);
    if (px > scr_shown) {
        scr_fill(SCR_BAR_X + scr_shown, SCR_BAR_Y, px - scr_shown, SCR_BAR_H, SCR_BAR);
        scr_shown = px;
    }
}

static void ldr_screen_heard(void)
{
    scr_quiet = 0u;
    if (scr_lost) {
        scr_lost = 0u;
        scr_fill(SCR_BAR_X, SCR_BAR_Y - 24u, SCR_BAR_W, 8u, SCR_BG);
    }
}

static void ldr_screen_tick(void)
{
    if (!scr_on) return;
    if (!scr_armed) {
        if (++scr_wait >= 200u) {
            scr_wait = 0u;
            if (scr_sweep) scr_fill(SCR_BAR_X + scr_sweep - 1u, SCR_BAR_Y, 24u, SCR_BAR_H, SCR_TRACK);
            scr_sweep = (scr_sweep && scr_sweep + 6u <= SCR_BAR_W - 24u + 1u) ? (scr_sweep + 6u) : 1u;
            scr_fill(SCR_BAR_X + scr_sweep - 1u, SCR_BAR_Y, 24u, SCR_BAR_H, SCR_BAR);
        }
        return;
    }
    if (!scr_lost && ++scr_quiet >= 4000u) {
        scr_lost = 1u;
        scr_fill(SCR_BAR_X, SCR_BAR_Y - 24u, SCR_BAR_W, 8u, 0xF800u);
    }
}

static void ldr_screen_done(void)
{
    if (!scr_on) return;
    ldr_screen_progress(1u, 1u);
    scr_fill(SCR_BAR_X, SCR_BAR_Y, SCR_BAR_W, SCR_BAR_H, 0x07E0u);
}

static uint32_t ldr_ms(void)
{
    static uint32_t last, acc, ms;
    uint32_t now = fm1_ticks();
    acc += now - last;
    last = now;
    ms += acc / (1000u * FM1_TICKS_PER_US);
    acc %= 1000u * FM1_TICKS_PER_US;
    return ms;
}

static void ldr_poll(void)
{
    static uint32_t last;
    uint32_t now = fm1_ticks();
    fm1_wdt_feed();
    if ((uint32_t)(now - last) >= 500u * FM1_TICKS_PER_US) {
        last = now;
        usb_poll();
        if (sx_made != sx_taken || usb.ota_req) ldr_screen_heard();
        else                                   ldr_screen_tick();
    }
}

static uint32_t ota_now_ms(void) { return ldr_ms(); }
static void ota_idle(void)
{
    ldr_poll();
    if (usb.config) {
        ep1_rx();
        ep1_tx();
        if (sx_made != sx_taken) ldr_screen_heard();
    }
}
static int ota_erase(uint32_t off) { (void)off; return -1; }
static int ota_prog(uint32_t off, const void *p, uint32_t n) { (void)off; (void)p; (void)n; return -1; }
static int ota_fread(uint32_t off, void *p, uint32_t n) { return fl_read_ram(off, p, n); }
static void ota_show(uint32_t step, int32_t code) { (void)step; (void)code; }
static void ota_commit(const uint8_t *parm) { (void)parm; }
#include "ota.c"

/* ---- Clean-room SMK-37 Loader Core ---- */
static uint8_t ldr_hdr[0x400], ldr_sec[0x1000], ldr_cur[0x1000];
static uint8_t ldr_fast_on;

static void smk_sfc(uint8_t *p, uint32_t n, uint32_t base_off, uint32_t key)
{
    for (uint32_t i = 0u; i < n; i += 32u) {
        uint32_t k = key ^ ((base_off + i) >> 2);
        for (uint32_t j = 0u; j < 32u && (i + j) < n; j++) {
            p[i + j] ^= (uint8_t)k;
            k = ((k << 1) ^ ((k & 0x8000u) ? 0x1021u : 0u)) & 0xFFFFu;
        }
    }
}

static int smk_chip_key(uint32_t *key)
{
    uint8_t e[32], blob[34];
    for (uint32_t off = 32u; off < 0x400u; off += 32u) {
        if (fl_read_ram(off, e, 32u)) return -1;
        ota_jl_enc(e, 32u);
        if (ota_crc16(e + 2, 30u, 0u) != ota_rd16(e)) return -2;
        if (!ota_memeq(e + 16, (const uint8_t *)"isd_config.ini", 15u)) {
            if (ota_rd16(e + 14)) return -3;
            continue;
        }
        if (fl_read_ram(ota_rd32(e + 4), blob, 34u) ||
            ota_crc16(blob, 32u, 0u) != ota_rd16(blob + 32)) {
            return -4;
        }
        uint32_t sum = 0u, k = 0u;
        for (uint32_t i = 0u; i < 16u; i++) sum += blob[i];
        sum &= 0xFFu;
        sum = (sum >= 0xE0u) ? 0xAAu : (sum <= 0x10u ? 0x55u : sum);
        for (uint32_t i = 0u; i < 16u; i++) {
            if ((uint32_t)(blob[16u + i] ^ blob[15u - i]) < sum) k |= 1u << i;
        }
        *key = k;
        return 0;
    }
    return -3;
}

static int smk_ldr_head(uint8_t *hdr, uint8_t *b, uint32_t *fl_off, uint32_t *fl_size,
                        uint32_t *want, uint32_t *key)
{
    uint32_t ota_off, ota_len;
    int rc;
    *want = ~0u;
    if ((rc = ota_ufw(hdr, fl_off, fl_size, &ota_off, &ota_len)) != 0) return rc;
    if (!*fl_off || *fl_size < LDR_APP_HI || *fl_size > LDR_FL_MAX) return -3;
    for (uint32_t i = 0u; i < ota_rd16(hdr + 8); i++) {
        if (ota_rd16(hdr + 0x40u + i * 0x50u) == 0u) {
            *want = ota_rd16(hdr + 0x40u + i * 0x50u + 4u);
        }
    }
    if ((rc = smk_chip_key(key)) != 0) return -40 + rc;
    if (ota_read(*fl_off + LDR_APP_LO, b, 32u)) return -5;
    smk_sfc(b, 32u, 0u, *key);
    if (ota_crc16(b + 2, 30u, 0u) != ota_rd16(b)) return -6;
    return 0;
}

static int smk_write_sector(uint32_t s, const uint8_t *sec, uint8_t *cur, uint32_t erased)
{
    uint32_t took;
    for (uint32_t tries = 0u; tries < 2u; tries++) {
        if (!(erased && !tries) && fl_erase4k_ram(s, &took)) return -9;
        for (uint32_t k = 0u; k < 0x1000u; k += 256u) {
            if (fl_prog_ram(s + k, sec + k, 256u, &took)) return -10;
        }
        if (fl_read_ram(s, cur, 0x1000u)) return -8;
        if (ota_memeq(sec, cur, 0x1000u)) return 0;
    }
    return -11;
}

static uint32_t smk_crc32(const uint8_t *p, uint32_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    while (n--) {
        c ^= *p++;
        for (uint32_t k = 0u; k < 8u; k++) {
            c = (c >> 1) ^ ((c & 1u) ? 0xEDB88320u : 0u);
        }
    }
    return ~c;
}

static uint32_t smk_zeros4k(uint32_t c)
{
    return ((c & 0x8000u) ? ((c << 1) ^ 0x1021u) : (c << 1)) & 0xFFFFu;
}

static int smk_table_ok(const uint8_t *t, uint32_t n, uint32_t want)
{
    uint32_t c = 0u;
    for (uint32_t k = 0u; k < n; k++) {
        c = smk_zeros4k(c) ^ ota_rd16(t + k * 6u);
    }
    return c == want;
}

static int smk_same(const uint8_t *b, const uint8_t *t)
{
    return ota_crc16(b, 0x1000u, 0u) == ota_rd16(t) && smk_crc32(b, 0x1000u) == ota_rd32(t + 2);
}

static int smk_is_record(const uint8_t *r)
{
    return ota_rd16(r + 6) == 0x5441u && ota_rd16(r) && ota_rd16(r) == ota_crc16(r + 2, 78u, 0u);
}

static int smk_record_kill(uint32_t at, uint8_t *r)
{
    static uint8_t zero[80];
    uint32_t k, took;
    for (k = 0u; k < 8u; k++) r[k] = 0u;
    while (k < 80u && !ota_crc16(r + 2, 78u, 0u)) r[k++] = 0u;
    if (!ota_crc16(r + 2, 78u, 0u) || fl_prog_ram(at, zero, k, &took) || fl_read_ram(at, r, 80u)) {
        return -1;
    }
    for (uint32_t i = 0u; i < k; i++) {
        if (r[i]) return -1;
    }
    return ota_crc16(r + 2, 78u, 0u) ? 0 : -1;
}

static int smk_finish(uint8_t *b)
{
    uint32_t took;
    for (uint32_t i = 0u; i < 4u; i++) {
        if (!ota_read(0xF0000000u, b, 8u)) break;
    }
    fm1_updata_parm_clear();

    /* Erase our own M-UPGRADE staging area [0x0BB000..0x0C0000) and kill any stray
     * update record inside VM [0x09D000..0x0BB000). Never touches >= 0x0C0000. */
    for (uint32_t s = 0x000BB000u; s < 0x000C0000u; s += 0x1000u) {
        (void)fl_erase4k_ram(s, &took);
    }
    for (uint32_t s = 0x0009E000u; s <= 0x000BB000u; s += 0x1000u) {
        uint8_t r[80];
        if (fl_read_ram(s - 0x100u, r, 80u)) break;
        if (!smk_is_record(r)) continue;
        if (smk_record_kill(s - 0x100u, r)) {
            (void)fl_erase4k_ram(s - 0x1000u, &took);
        }
    }
    return 0;
}

static void smk_check_note(uint32_t k, uint32_t n)
{
    uint8_t b[4] = {
        (uint8_t)k, (uint8_t)(k >> 8),
        (uint8_t)n, (uint8_t)(n >> 8)
    };
    ota_send_msg(LDR_CHECK_CMD, b, 4u);
}

static int smk_ldr_fast(void)
{
    static uint8_t tbl[LDR_NMAX * 6u];
    uint32_t fl_off, fl_size, key, want;
    int rc;
    if ((rc = smk_ldr_head(ldr_hdr, ldr_sec, &fl_off, &fl_size, &want, &key)) != 0) return rc;
    if (fl_size & 0xFFFu) return -12;
    uint32_t n = fl_size >> 12;
    uint32_t total = n * 6u + (LDR_APP_HI - LDR_APP_LO);
    if (ota_read(LDR_TBL + fl_off, tbl, n * 6u)) return -7;
    if (!smk_table_ok(tbl, n, want)) return -12;
    ldr_screen_progress(n * 6u, total);
    ldr_poll();

    uint32_t done = 0u, note_k = 0u, note_ms = ota_now_ms();
    for (uint32_t s = LDR_APP_LO; s < LDR_APP_HI; s += 0x1000u) {
        const uint8_t *t = tbl + (s >> 12) * 6u;
        if (fl_read_ram(s, ldr_cur, 0x1000u)) return -8;
        if (!smk_same(ldr_cur, t)) {
            fl_saved_t er_saved;
            uint32_t er_issued = 0u, took = 0u;
            if (fl_erase4k_begin_ram(s, &er_saved, &er_issued)) return -9;
            rc = -13;
            for (uint32_t again = 0u; again < 3u; again++) {
                if (ota_read(fl_off + s, ldr_sec, 0x1000u)) { rc = -7; break; }
                if (smk_same(ldr_sec, t)) { rc = 0; break; }
            }
            if (fl_erase4k_end_ram(&er_saved, er_issued, &took)) return -9;
            if (rc) return rc;
            if ((rc = smk_write_sector(s, ldr_sec, ldr_cur, 1u)) != 0) return rc;
        }
        done += 0x1000u;
        uint32_t k = done >> 12;
        if (k == LDR_NSEC || (k - note_k) >= LDR_CHECK_EVERY || (ota_now_ms() - note_ms) >= LDR_CHECK_MS) {
            note_k = k;
            note_ms = ota_now_ms();
            smk_check_note(k, LDR_NSEC);
        }
        ldr_screen_progress(n * 6u + done, total);
        ldr_poll();
    }
    return smk_finish(ldr_sec);
}

static int smk_ldr_classic(void)
{
    static uint16_t sc[LDR_NSEC];
    uint32_t fl_off, fl_size, key, want;
    int rc;
    if ((rc = smk_ldr_head(ldr_hdr, ldr_sec, &fl_off, &fl_size, &want, &key)) != 0) return rc;
    uint32_t total = fl_size + (LDR_APP_HI - LDR_APP_LO);
    uint32_t crc = 0u;
    for (uint32_t i = 0u; i < fl_size;) {
        uint32_t n = ((fl_size - i) > 512u) ? 512u : (fl_size - i);
        if (ota_read(fl_off + i, ldr_sec, n)) return -7;
        crc = ota_crc16(ldr_sec, n, crc);
        if (!((i + n) & 0xFFFu)) {
            ldr_screen_progress(i + n, total);
            ldr_poll();
        }
        if (i >= LDR_APP_LO && i < LDR_APP_HI) {
            uint32_t k = (i - LDR_APP_LO) >> 12;
            sc[k] = (uint16_t)ota_crc16(ldr_sec, n, (i & 0xFFFu) ? sc[k] : 0u);
        }
        i += n;
    }
    if (crc != want) return -12;

    uint32_t done = 0u;
    for (uint32_t s = LDR_APP_LO; s < LDR_APP_HI; s += 0x1000u) {
        uint32_t again;
        for (again = 0u; again < 3u; again++) {
            for (uint32_t k = 0u; k < 0x1000u; k += 512u) {
                if (ota_read(fl_off + s + k, ldr_sec + k, 512u)) return -7;
            }
            if (ota_crc16(ldr_sec, 0x1000u, 0u) == sc[(s - LDR_APP_LO) >> 12]) break;
        }
        if (again == 3u) return -13;
        if (fl_read_ram(s, ldr_cur, 0x1000u)) return -8;
        if (!ota_memeq(ldr_sec, ldr_cur, 0x1000u) &&
            (rc = smk_write_sector(s, ldr_sec, ldr_cur, 0u)) != 0) {
            return rc;
        }
        done += 0x1000u;
        ldr_screen_progress(fl_size + done, total);
        ldr_poll();
    }
    return smk_finish(ldr_sec);
}

static void smk_ldr_fast_hello(void)
{
    static uint8_t r[3] = { 1u, (uint8_t)LDR_FAST_CHUNK, (uint8_t)(LDR_FAST_CHUNK >> 8) };
    if (ota_dec[6] != 1u || ota_rd16(ota_dec + 7) < LDR_FAST_CHUNK) return;
    ldr_fast_on = 1u;
    ota_send_msg(LDR_FAST_CMD, r, 3u);
}

static void smk_ldr_main(void)
{
    fm1_wdt_arm(0x0D);
    fm1_time_init();
    ldr_screen_init();
    usb_start();
    for (;;) {
        ldr_poll();
        usb_retry(ldr_ms());
        if (usb.uboot_req) {
            usb_detach();
            fm1_delay_ms(30);
            fm1_enter_uboot();
        }
        if (ota_service() == 10u && ota_dec[2] == LDR_FAST_CMD) {
            smk_ldr_fast_hello();
        }
        if (usb.ota_req) {
            usb.ota_req = 0u;
            uint32_t fast = ldr_fast_on;
            ldr_fast_on = 0u;
            ldr_screen_progress(0u, 1u);
            if ((fast ? smk_ldr_fast() : smk_ldr_classic()) == 0) {
                ldr_screen_done();
                fm1_delay_ms(200);
                usb_detach();
                fm1_delay_ms(30);
                fm1_core_reset();
            }
        }
    }
}

extern uint32_t _bss_start[], _bss_end[];

void ldr_cstart(void)
{
    fm1_updata_parm_clear();
    FM1_FLASH_ICFG_WRITE(FM1_FLASH_ICFG_READ() & ~0x100u);
    fm1_cpu1_stop();
    for (uint32_t *p = _bss_start; p < _bss_end; p++) *p = 0u;
    smk_ldr_main();
}
