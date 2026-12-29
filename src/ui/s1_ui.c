/* SPDX-License-Identifier: MPL-2.0 */
#include "s1_ui.h"
#include "s1_text.h"
#include "s1_qr.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

static unsigned pct255(int v) { return (unsigned)((v * 100 + 127) / 255); }
static unsigned pct200(int v) { return (unsigned)((v * 100 + 100) / 200); }
static void __attribute__((format(printf, 3, 4)))
s1_ui_hudf(s1_ui_t *ui, uint32_t now_ms, const char *fmt, ...);

const uint8_t s1_ch_black_keys[S1_MAX_CH] = { 1u, 3u, 5u, 8u };
const uint8_t s1_mute_black_keys[S1_MAX_CH] = { 10u, 13u, 15u, 17u };
const uint8_t s1_scene_black_keys[S1_SCENE_COUNT] = { 20u, 22u };
const uint8_t s1_fx_white_keys[S1_FX_COUNT] = {
    0u, 2u, 4u, 6u, 7u, 9u, 11u, 12u, 14u, 16u, 18u, 19u, 21u, 23u, 24u, 26u
};
const uint8_t s1_voc_white_keys[S1_VOC_WHITE_KEYS] = {
    0u, 2u, 4u, 6u, 7u, 9u, 11u, 12u, 14u, 16u, 18u, 19u, 21u, 23u, 24u, 26u
};

static void s1_scene_capture(s1_scene_t *sc, const s1_mixer_t *mix) {
    if (!sc || !mix) return;
    sc->master_trim = mix->master_trim;
    sc->master_pan  = mix->master_pan;
    sc->master_mute = mix->master_mute;
    sc->master_lim  = mix->master_lim;
    sc->master_mono = mix->master_mono;
    sc->song_root   = mix->song_root;
    sc->song_scale  = mix->song_scale;
    sc->low_db      = mix->master_eq.low_db;
    sc->mid_db      = mix->master_eq.mid_db;
    sc->hi_db       = mix->master_eq.hi_db;
    sc->mid_frq     = mix->master_eq.mid_frq;
    for (uint8_t fx = 0u; fx < S1_FX_MASTER_COUNT; fx++) {
        for (uint8_t p = 0u; p < S1_FX_PARAMS; p++) {
            sc->master_fx[fx][p] = mix->master_fx[fx].p[p];
        }
    }
    for (uint8_t ch = 0u; ch < S1_MAX_CH; ch++) {
        const s1_mix_ch_t *mc = &mix->ch[ch];
        s1_scene_ch_t *dst    = &sc->ch[ch];
        dst->level   = mc->level;
        dst->pan     = mc->pan;
        dst->mute    = mc->mute;
        dst->solo    = mc->solo;
        dst->low_db  = mc->eq.low_db;
        dst->mid_db  = mc->eq.mid_db;
        dst->hi_db   = mc->eq.hi_db;
        dst->mid_frq = mc->eq.mid_frq;
        for (uint8_t fx = 0u; fx < S1_SCENE_CH_FX_CNT; fx++) {
            for (uint8_t p = 0u; p < S1_FX_PARAMS; p++) {
                dst->fx[fx][p] = mc->fx[fx].p[p];
            }
        }
    }
    sc->valid = 1u;
}

static void s1_scene_recall(const s1_scene_t *sc, s1_mixer_t *mix) {
    if (!sc || !sc->valid || !mix) return;
    mix->master_trim = sc->master_trim;
    mix->master_pan  = sc->master_pan;
    mix->master_mute = sc->master_mute;
    mix->master_lim  = sc->master_lim;
    mix->master_mono = sc->master_mono;
    mix->song_root         = sc->song_root;
    mix->song_scale        = sc->song_scale;
    mix->master_eq.low_db  = sc->low_db;
    mix->master_eq.mid_db  = sc->mid_db;
    mix->master_eq.hi_db   = sc->hi_db;
    mix->master_eq.mid_frq = sc->mid_frq;
    for (uint8_t fx = 0u; fx < S1_FX_MASTER_COUNT; fx++) {
        for (uint8_t p = 0u; p < S1_FX_PARAMS; p++) {
            mix->master_fx[fx].p[p] = sc->master_fx[fx][p];
        }
    }
    for (uint8_t ch = 0u; ch < S1_MAX_CH; ch++) {
        s1_mix_ch_t *mc        = &mix->ch[ch];
        const s1_scene_ch_t *s = &sc->ch[ch];
        mc->level      = s->level;
        mc->pan        = s->pan;
        mc->mute       = s->mute;
        mc->solo       = s->solo;
        mc->eq.low_db  = s->low_db;
        mc->eq.mid_db  = s->mid_db;
        mc->eq.hi_db   = s->hi_db;
        mc->eq.mid_frq = s->mid_frq;
        for (uint8_t fx = 0u; fx < S1_SCENE_CH_FX_CNT; fx++) {
            for (uint8_t p = 0u; p < S1_FX_PARAMS; p++) {
                mc->fx[fx].p[p] = s->fx[fx][p];
            }
        }
    }
}

static bool s1_scene_matches(const s1_scene_t *sc, const s1_mixer_t *mix) {
    if (!sc || !sc->valid || !mix) return false;
    if (mix->master_trim != sc->master_trim ||
        mix->master_pan  != sc->master_pan  ||
        mix->master_mute != sc->master_mute ||
        mix->master_lim  != sc->master_lim  ||
        mix->master_mono != sc->master_mono ||
        mix->song_root   != sc->song_root   ||
        mix->song_scale  != sc->song_scale  ||
        mix->master_eq.low_db  != sc->low_db  ||
        mix->master_eq.mid_db  != sc->mid_db  ||
        mix->master_eq.hi_db   != sc->hi_db   ||
        mix->master_eq.mid_frq != sc->mid_frq) {
        return false;
    }
    for (uint8_t fx = 0u; fx < S1_FX_MASTER_COUNT; fx++) {
        for (uint8_t p = 0u; p < S1_FX_PARAMS; p++) {
            if (mix->master_fx[fx].p[p] != sc->master_fx[fx][p]) return false;
        }
    }
    for (uint8_t ch = 0u; ch < S1_MAX_CH; ch++) {
        const s1_mix_ch_t *mc  = &mix->ch[ch];
        const s1_scene_ch_t *s = &sc->ch[ch];
        if (mc->level != s->level || mc->pan != s->pan ||
            mc->mute != s->mute || mc->solo != s->solo ||
            mc->eq.low_db != s->low_db || mc->eq.mid_db != s->mid_db ||
            mc->eq.hi_db != s->hi_db || mc->eq.mid_frq != s->mid_frq) {
            return false;
        }
        for (uint8_t fx = 0u; fx < S1_SCENE_CH_FX_CNT; fx++) {
            for (uint8_t p = 0u; p < S1_FX_PARAMS; p++) {
                if (mc->fx[fx].p[p] != s->fx[fx][p]) return false;
            }
        }
    }
    return true;
}

static inline int clamp_i(int v, int lo, int hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

static void ui_edit_eq_knob(s1_eq_cfg_t *eq, uint8_t p, int8_t d,
                            int8_t scope, char *msg, size_t cap) {
    char bus[8];
    if (scope >= 0) snprintf(bus, sizeof(bus), "CH%d", (int)scope + 1);
    else            snprintf(bus, sizeof(bus), "MST");
    if (p == 0u) {
        eq->low_db = (int8_t)clamp_i((int)eq->low_db + (int)d, -12, 12);
        snprintf(msg, cap, "%s EQ LO:%+ddB", bus, (int)eq->low_db);
    } else if (p == 1u) {
        eq->mid_db = (int8_t)clamp_i((int)eq->mid_db + (int)d, -12, 12);
        snprintf(msg, cap, "%s EQ MD:%+ddB", bus, (int)eq->mid_db);
    } else if (p == 2u) {
        eq->mid_frq = (uint8_t)clamp_i((int)eq->mid_frq + (int)d * 16, 0, 255);
        char fbuf[10];
        s1_eq_format_frq(eq->mid_frq, fbuf, sizeof(fbuf));
        snprintf(msg, cap, "%s EQ FQ:%s", bus, fbuf);
    } else {
        eq->hi_db = (int8_t)clamp_i((int)eq->hi_db + (int)d, -12, 12);
        snprintf(msg, cap, "%s EQ HI:%+ddB", bus, (int)eq->hi_db);
    }
}

/* 8x9 open ring (MSB = col 0): once at x+2 for Mono, twice (x, x+5) for interlocking Stereo */
static const uint8_t k_ring8[9] = { 0x3Cu, 0x66u, 0xC3u, 0x81u, 0x81u, 0x81u, 0xC3u, 0x66u, 0x3Cu };
static void draw_ring8(uint16_t *fb, int ox, int oy, uint16_t col) {
    if (!s1_fb_band_intersects(oy, 9)) return;
    for (int r = 0; r < 9; r++) {
        uint8_t bits = k_ring8[r];
        for (int c = 0; c < 8; c++) {
            if (bits & (0x80u >> c)) s1_pixel(fb, ox + c, oy + r, col);
        }
    }
}
static void draw_ch_icon(uint16_t *fb, int x, int y, uint8_t nch, uint32_t rate, bool dimmed) {
    uint16_t col = dimmed ? s1_rgb(176, 198, 210) :
                   (rate >= 48000u) ? s1_rgb(96, 232, 255) :
                   (rate >= 40000u) ? s1_rgb(80, 255, 152) :
                                      s1_rgb(255, 208, 64);
    if (nch <= 1u) {
        draw_ring8(fb, x + 2, y, col);
    } else {
        draw_ring8(fb, x, y, col);
        draw_ring8(fb, x + 5, y, col);
    }
}

typedef struct {
    const char *lbl;
    const char *val;
    int         bar_val, bar_min, bar_max;
    uint16_t    lbl_col, val_col, bar_col, brd_col, bg_col;
    uint8_t     badge_num; /* 0 = text lbl, 1..4 = channel pill [1..4] */
    uint16_t    badge_fg;
} s1_kcard_t;

static void draw_card(uint16_t *fb, int x, int y, int w, int h, uint16_t fill, uint16_t brd) {
    s1_fill(fb, x, y, w, h, fill);
    s1_rect(fb, x, y, w, h, brd);
}

static void draw_k_card(uint16_t *fb, uint8_t p, const s1_kcard_t *c) {
    int cx = 5 + (int)(p & 1u) * 116;
    int cy = 171 + (int)(p >> 1) * 34;
    uint16_t m_bg = s1_rgb(22, 28, 34);
    uint16_t dim  = s1_rgb(176, 198, 210);

    draw_card(fb, cx, cy, 114, 31, c->bg_col, c->brd_col);

    char ktag[4];
    ktag[0] = 'K';
    ktag[1] = (char)('0' + (int)S1_KNOB_LABEL_BASE + (int)p);
    ktag[2] = '\0';
    s1_text(fb, cx + 4, cy + 3, ktag, dim, 1);
    if (c->badge_num > 0u) {
        char bn[2] = { (char)('0' + c->badge_num), '\0' };
        s1_fill(fb, cx + 4, cy + 12, 12, 9, c->lbl_col);
        s1_text(fb, cx + 7, cy + 13, bn, c->badge_fg, 1);
    } else {
        s1_text(fb, cx + 4, cy + 12, c->lbl, c->lbl_col, 1);
    }

    int vx = cx + 110 - (int)strlen(c->val) * 12;
    if (vx < cx + 28) vx = cx + 28;
    s1_text(fb, vx, cy + 4, c->val, c->val_col, 2);

    if (c->bar_max <= c->bar_min) {
        s1_fill(fb, cx + 4, cy + 23, 106, 5, m_bg);
        return;
    }
    int v = clamp_i(c->bar_val, c->bar_min, c->bar_max);
    int span = c->bar_max - c->bar_min;
    if (c->bar_min < 0 && c->bar_max > 0) {
        int zx = cx + 4 + ((-c->bar_min) * 106) / span;
        int vx_px = cx + 4 + ((v - c->bar_min) * 106) / span;
        s1_fill(fb, cx + 4, cy + 23, 106, 5, m_bg);
        if (vx_px > zx)      s1_fill(fb, zx, cy + 23, vx_px - zx, 5, c->bar_col);
        else if (vx_px < zx) s1_fill(fb, vx_px, cy + 23, zx - vx_px, 5, c->bar_col);
        s1_fill(fb, zx, cy + 22, 1, 7, dim);
    } else {
        uint16_t bv = (uint16_t)(((int32_t)(v - c->bar_min) * 32767) / span);
        s1_bar(fb, cx + 4, cy + 23, 106, 5, bv, c->bar_col, m_bg);
    }
}

static inline bool eq_is_active(const s1_eq_cfg_t *eq) {
    return eq && (eq->low_db != 0 || eq->mid_db != 0 || eq->hi_db != 0);
}

static inline bool fx_is_ch_only(uint8_t fx) {
    return fx >= S1_FX_MASTER_COUNT;
}

static int wrap_i(int v, int mod) {
    int r = v % mod;
    return (r < 0) ? (r + mod) : r;
}

static uint16_t extract_wkey_mask(uint32_t keys) {
    uint16_t m = 0u;
    for (uint8_t w = 0u; w < S1_VOC_WHITE_KEYS; w++) {
        if (keys & (1u << s1_voc_white_keys[w])) m |= (uint16_t)(1u << w);
    }
    return m;
}

static const uint8_t k_smk_voc_wkeys[22] = {
    0u, 2u, 4u, 5u, 7u, 9u, 11u, 12u, 14u, 16u, 17u,
    19u, 21u, 23u, 24u, 26u, 28u, 29u, 31u, 33u, 35u, 36u
};

static uint32_t extract_ext_wkey_mask(uint64_t ext_keys) {
    uint32_t m = 0u;
    for (uint8_t w = 0u; w < 22u; w++) {
        if (ext_keys & (1ULL << k_smk_voc_wkeys[w])) m |= (1u << w);
    }
    return m;
}

static void voc_sync_notes(const s1_ui_t *ui, s1_mixer_t *mix, uint32_t keys_down,
                           bool ext_valid, uint64_t ext_down) {
    if (!ui || !mix || mix->voc_ch < 0 || mix->voc_ch >= (int8_t)S1_MAX_CH) return;
    uint8_t notes[S1_VOC_VOICES];
    s1_voc_cfg_t eff = s1_mixer_eff_voc(mix, (uint8_t)mix->voc_ch);
    if (ext_valid) {
        uint32_t held_w = extract_ext_wkey_mask(ext_down);
        uint32_t act_w  = ui->voc_hold ? (ui->voc_latch_ext_wmask | held_w) : held_w;
        s1_voc_build_notes32(&eff, act_w, 22u, ui->voc_last_wkey, notes);
    } else {
        uint16_t held_w = extract_wkey_mask(keys_down);
        uint16_t act_w  = ui->voc_hold ? (ui->voc_latch_wmask | held_w) : held_w;
        s1_voc_build_notes(&eff, act_w, ui->voc_last_wkey, notes);
    }
    for (uint8_t v = 0u; v < S1_VOC_VOICES; v++) {
        uint8_t en = ui->voc_ext_notes[v];
        if (en == 0u) continue;
        bool dup = false;
        for (uint8_t j = 0u; j < S1_VOC_VOICES; j++) {
            if (notes[j] == en) { dup = true; break; }
        }
        if (dup) continue;
        for (uint8_t j = 0u; j < S1_VOC_VOICES; j++) {
            if (notes[j] == 0u) { notes[j] = en; break; }
        }
    }
    for (uint8_t v = 0u; v < S1_VOC_VOICES; v++) mix->voc_notes[v] = notes[v];
}

void s1_ui_voc_sync_ext(const s1_ui_t *ui, s1_mixer_t *mix) {
    if (!ui || !mix || mix->voc_ch < 0 || mix->voc_ch >= (int8_t)S1_MAX_CH) return;
    voc_sync_notes(ui, mix, ui->prev_keys, ui->ext_prev_keys != 0ULL, ui->ext_prev_keys);
}

static inline uint8_t lerp_u8(uint8_t a, uint8_t b, int32_t t_q8) {
    return (uint8_t)((int32_t)a + (((int32_t)b - (int32_t)a) * t_q8) / 256);
}

static inline int8_t lerp_i8(int8_t a, int8_t b, int32_t t_q8) {
    return (int8_t)((int32_t)a + (((int32_t)b - (int32_t)a) * t_q8) / 256);
}

void s1_ui_glide_tick(s1_ui_t *ui, s1_mixer_t *mix, uint32_t now_ms) {
    if (!ui || !mix || !ui->glide_active) return;
    if (ui->glide_target >= S1_SCENE_COUNT || !ui->scenes[ui->glide_target].valid) {
        ui->glide_active = 0u;
        return;
    }
    const s1_scene_t *a = &ui->glide_from;
    const s1_scene_t *b = &ui->scenes[ui->glide_target];
    uint32_t el = (uint32_t)(now_ms - ui->glide_start_ms);
    if (ui->glide_dur_ms == 0u || el >= (uint32_t)ui->glide_dur_ms) {
        s1_scene_recall(b, mix);
        ui->glide_active = 0u;
        return;
    }
    int32_t t_q8 = (int32_t)((el * 256u) / (uint32_t)ui->glide_dur_ms);
    mix->master_trim       = lerp_u8(a->master_trim, b->master_trim, t_q8);
    mix->master_pan        = lerp_i8(a->master_pan, b->master_pan, t_q8);
    mix->master_lim        = lerp_u8(a->master_lim, b->master_lim, t_q8);
    mix->master_eq.low_db  = lerp_i8(a->low_db, b->low_db, t_q8);
    mix->master_eq.mid_db  = lerp_i8(a->mid_db, b->mid_db, t_q8);
    mix->master_eq.hi_db   = lerp_i8(a->hi_db, b->hi_db, t_q8);
    mix->master_eq.mid_frq = lerp_u8(a->mid_frq, b->mid_frq, t_q8);
    for (uint8_t fx = 0u; fx < S1_FX_MASTER_COUNT; fx++) {
        for (uint8_t p = 0u; p < S1_FX_PARAMS; p++) {
            mix->master_fx[fx].p[p] = lerp_u8(a->master_fx[fx][p], b->master_fx[fx][p], t_q8);
        }
    }
    for (uint8_t ch = 0u; ch < S1_MAX_CH; ch++) {
        s1_mix_ch_t *mc = &mix->ch[ch];
        const s1_scene_ch_t *sa = &a->ch[ch];
        const s1_scene_ch_t *sb = &b->ch[ch];
        mc->level      = lerp_u8(sa->level, sb->level, t_q8);
        mc->pan        = lerp_i8(sa->pan, sb->pan, t_q8);
        mc->eq.low_db  = lerp_i8(sa->low_db, sb->low_db, t_q8);
        mc->eq.mid_db  = lerp_i8(sa->mid_db, sb->mid_db, t_q8);
        mc->eq.hi_db   = lerp_i8(sa->hi_db, sb->hi_db, t_q8);
        mc->eq.mid_frq = lerp_u8(sa->mid_frq, sb->mid_frq, t_q8);
        for (uint8_t fx = 0u; fx < S1_SCENE_CH_FX_CNT; fx++) {
            for (uint8_t p = 0u; p < S1_FX_PARAMS; p++) {
                mc->fx[fx].p[p] = lerp_u8(sa->fx[fx][p], sb->fx[fx][p], t_q8);
            }
        }
    }
}

bool s1_ui_recall_scene(s1_ui_t *ui, s1_mixer_t *mix, uint8_t idx, uint32_t now_ms) {
    if (!ui || !mix || idx >= S1_SCENE_COUNT || !ui->scenes[idx].valid) return false;
    uint8_t gl = ui->scene_glide;
    if (gl == 0u) {
        ui->glide_active = 0u;
        s1_scene_recall(&ui->scenes[idx], mix);
        ui->active_scene = (int8_t)idx;
        s1_ui_hudf(ui, now_ms, "SCENE %u RECALLED", (unsigned)(idx + 1u));
        return true;
    }
    const s1_scene_t *sc = &ui->scenes[idx];
    s1_scene_capture(&ui->glide_from, mix);
    /* Apply discrete state immediately, glide continuous params smoothly */
    mix->master_mute = sc->master_mute;
    mix->master_mono = sc->master_mono;
    mix->song_root   = sc->song_root;
    mix->song_scale  = sc->song_scale;
    for (uint8_t ch = 0u; ch < S1_MAX_CH; ch++) {
        mix->ch[ch].mute = sc->ch[ch].mute;
        mix->ch[ch].solo = sc->ch[ch].solo;
    }
    ui->glide_active   = 1u;
    ui->glide_target   = idx;
    ui->glide_start_ms = now_ms;
    ui->glide_dur_ms   = (gl == 1u) ? 500u : 2000u;
    ui->active_scene   = (int8_t)idx;
    s1_ui_hudf(ui, now_ms, "SCENE %u GLIDE %s", (unsigned)(idx + 1u),
               (gl == 1u) ? "0.5S" : "2.0S");
    return true;
}

bool s1_ui_store_scene(s1_ui_t *ui, const s1_mixer_t *mix, uint8_t idx, uint32_t now_ms) {
    if (!ui || !mix || idx >= S1_SCENE_COUNT) return false;
    s1_scene_capture(&ui->scenes[idx], mix);
    ui->active_scene = (int8_t)idx;
    ui->scenes_dirty = 1u;
    ui->save_dirty   = 1u;
    s1_ui_hudf(ui, now_ms, "SCENE %u SAVED", (unsigned)(idx + 1u));
    return true;
}

bool s1_ui_clear_scene(s1_ui_t *ui, uint8_t idx, uint32_t now_ms) {
    if (!ui || idx >= S1_SCENE_COUNT) return false;
    ui->scenes[idx].valid = 0u;
    ui->scenes_dirty      = 1u;
    ui->save_dirty        = 1u;
    if (ui->active_scene == (int8_t)idx) ui->active_scene = -1;
    if (ui->glide_active && ui->glide_target == idx) ui->glide_active = 0u;
    s1_ui_hudf(ui, now_ms, "SCENE %u CLEARED", (unsigned)(idx + 1u));
    return true;
}

uint8_t s1_ui_scene_flags(const s1_ui_t *ui, const s1_mixer_t *mix, uint8_t pad_led_level) {
    uint8_t fl = 0u;
    if (ui) {
        if (ui->scenes[0].valid) fl |= 0x01u;
        if (ui->scenes[1].valid) fl |= 0x02u;
        if (ui->active_scene >= 0 && ui->active_scene < (int8_t)S1_SCENE_COUNT) {
            uint8_t idx = (uint8_t)ui->active_scene;
            if (ui->scenes[idx].valid &&
                (ui->glide_active || !mix || s1_scene_matches(&ui->scenes[idx], mix))) {
                fl |= (uint8_t)((idx + 1u) << 2);
            }
        }
        fl |= (uint8_t)(((ui->scene_glide <= 2u) ? ui->scene_glide : 0u) << 4);
    }
    fl |= (uint8_t)((pad_led_level & 3u) << 6);
    return fl;
}

static uint32_t smk_pads_to_mix_keys(uint16_t pads, uint8_t fx_page, bool scene_layer) {
    uint32_t m = 0u;
    uint8_t base_fx = (fx_page != 0u) ? 8u : 0u;
    /* Top row (pads 0..7): FX 1..8 (page 0) or FX 9..16 (page 1) */
    for (uint8_t p = 0u; p < 8u; p++) {
        if (pads & (1u << p)) m |= (1u << s1_fx_white_keys[base_fx + p]);
    }
    if (scene_layer) {
        /* While PATCH is held on MIXER: bottom-left pads 8..9 trigger Quick Mix/FX Scenes 1..2 */
        for (uint8_t s = 0u; s < S1_SCENE_COUNT; s++) {
            if (pads & (1u << (8u + s))) m |= (1u << s1_scene_black_keys[s]);
        }
    } else {
        /* Bottom row left (pads 8..11): CH1..CH4 select */
        for (uint8_t ch = 0u; ch < S1_MAX_CH; ch++) {
            if (pads & (1u << (8u + ch))) m |= (1u << s1_ch_black_keys[ch]);
        }
    }
    /* Bottom row right (pads 12..15): CH1..CH4 direct mute */
    for (uint8_t ch = 0u; ch < S1_MAX_CH; ch++) {
        if (pads & (1u << (12u + ch))) m |= (1u << s1_mute_black_keys[ch]);
    }
    return m;
}

static void ui_process_wheels(s1_ui_t *ui, const s1_input_t *in, s1_mixer_t *mix,
                              uint32_t now_ms, s1_ui_actions_t *act) {
    bool fx_wheel_mode = (ui->screen == S1_SCR_MIXER && s1_ui_active_kmode(ui) == S1_KMODE_FX);
    if (!fx_wheel_mode && ui->wheel_fx_pitch_active) {
        mix->master_fx[S1_FX_LPF].p[0] = ui->wheel_saved_lpf;
        mix->master_fx[S1_FX_HPF].p[0] = ui->wheel_saved_hpf;
        ui->wheel_fx_pitch_active      = 0u;
    }

    if (in->pitch_valid) {
        int32_t dp = (int32_t)in->pitch_bend - (int32_t)ui->last_pitch_bend;
        if ((in->pitch_bend == 0 && ui->last_pitch_bend != 0) || dp >= 64 || dp <= -64) {
            ui->last_pitch_bend = in->pitch_bend;
            if (fx_wheel_mode) {
                char msg[40];
                if (in->pitch_bend == 0) {
                    if (ui->wheel_fx_pitch_active) {
                        mix->master_fx[S1_FX_LPF].p[0] = ui->wheel_saved_lpf;
                        mix->master_fx[S1_FX_HPF].p[0] = ui->wheel_saved_hpf;
                        ui->wheel_fx_pitch_active      = 0u;
                    }
                    snprintf(msg, sizeof(msg), "MST FLT DRY");
                } else {
                    if (!ui->wheel_fx_pitch_active) {
                        ui->wheel_saved_lpf       = mix->master_fx[S1_FX_LPF].p[0];
                        ui->wheel_saved_hpf       = mix->master_fx[S1_FX_HPF].p[0];
                        ui->wheel_fx_pitch_active = 1u;
                    }
                    if (in->pitch_bend < 0) {
                        uint8_t depth = (uint8_t)(((-(int32_t)in->pitch_bend) * 255) / 8192);
                        mix->master_fx[S1_FX_LPF].p[0] = depth;
                        mix->master_fx[S1_FX_HPF].p[0] = ui->wheel_saved_hpf;
                        snprintf(msg, sizeof(msg), "MST LPF %u%%",
                                 pct255((int)depth ));
                    } else {
                        uint8_t depth = (uint8_t)(((int32_t)in->pitch_bend * 255) / 8191);
                        mix->master_fx[S1_FX_HPF].p[0] = depth;
                        mix->master_fx[S1_FX_LPF].p[0] = ui->wheel_saved_lpf;
                        snprintf(msg, sizeof(msg), "MST HPF %u%%",
                                 pct255((int)depth ));
                    }
                }
                s1_ui_hud(ui, msg, now_ms);
            } else {
                s1_midi_ctrl_send_pitch_bend(&ui->midi, in->pitch_bend, &act->midi_out);
                if (ui->screen != S1_SCR_GLO) {
                    char msg[40];
                    if (in->pitch_bend == 0) {
                        snprintf(msg, sizeof(msg), "PITCH C");
                    } else {
                        int pct = ((int)in->pitch_bend * 100) / 8192;
                        snprintf(msg, sizeof(msg), "PITCH %+d%%", pct);
                    }
                    s1_ui_hud(ui, msg, now_ms);
                }
            }
        }
    }
    if (in->mod_valid) {
        int dm = (int)in->mod_wheel - (int)ui->last_mod_wheel;
        bool edge = (in->mod_wheel == 0u && ui->last_mod_wheel != 0u) ||
                    (in->mod_wheel == 127u && ui->last_mod_wheel != 127u) ||
                    dm >= 2 || dm <= -2;
        if (edge) {
            ui->last_mod_wheel = in->mod_wheel;
            if (fx_wheel_mode) {
                int8_t scope = s1_ui_active_scope(ui);
                uint8_t disp_fx = (scope < 0 && fx_is_ch_only(ui->focused_fx))
                                      ? (uint8_t)S1_FX_LPF : ui->focused_fx;
                uint8_t val = (uint8_t)(((uint32_t)in->mod_wheel * 255u + 63u) / 127u);
                if (scope >= 0) {
                    mix->ch[scope].fx[disp_fx].p[0] = val;
                } else {
                    mix->master_fx[disp_fx].p[0] = val;
                }
                char msg[40];
                unsigned pct = pct255((int)val );
                if (scope >= 0) {
                    snprintf(msg, sizeof(msg), "CH%d %s %u%%", (int)scope + 1, s1_fx_tag(disp_fx), pct);
                } else {
                    snprintf(msg, sizeof(msg), "MST %s %u%%", s1_fx_tag(disp_fx), pct);
                }
                s1_ui_hud(ui, msg, now_ms);
            } else {
                s1_midi_ctrl_send_mod(&ui->midi, in->mod_wheel, &act->midi_out);
                if (ui->screen != S1_SCR_GLO) {
                    s1_ui_hudf(ui, now_ms, "MOD %u", (unsigned)in->mod_wheel);
                }
            }
        }
    }
}

static void fmt_pan(int8_t pan, char *out, size_t cap);

static void ui_process_faders(s1_ui_t *ui, const s1_input_t *in, s1_mixer_t *mix, uint32_t now_ms) {
    static const char *const k_bank_names[4] = { "LVL", "PAN", "ECHO", "REVERB" };
    uint8_t ext_pressed = (uint8_t)(in->ext_btns & (uint8_t)~ui->ext_prev_btns);

    if (ext_pressed & (1u << S1_EXT_BTN_FADER_BANK)) {
        ui->fader_bank = (uint8_t)((ui->fader_bank + 1u) & 3u);
        for (uint8_t c = 0u; c < S1_MAX_CH; c++) ui->fader_caught[c] = 0u;
        s1_ui_hudf(ui, now_ms, "FADER BANK: %s", k_bank_names[ui->fader_bank]);
    }

    for (uint8_t c = 0u; c < S1_MAX_CH; c++) {
        if (!(in->fader_valid_mask & (1u << c))) continue;
        uint8_t fv = in->faders[c];
        if (!(ui->fader_init_mask & (1u << c))) {
            ui->fader_init_mask |= (uint8_t)(1u << c);
            ui->fader_last[c] = fv;
            continue;
        }
        int delta = (int)fv - (int)ui->fader_last[c];
        if (delta < 2 && delta > -2 && fv != 0u && fv != 255u) continue;
        if (delta == 0) continue;

        uint8_t cur8 = 0u;
        if (ui->fader_bank == 0u) {
            cur8 = mix->ch[c].level;
        } else if (ui->fader_bank == 1u) {
            int p8 = (int)mix->ch[c].pan * 2 + 128;
            cur8 = (uint8_t)clamp_i(p8, 0, 255);
        } else if (ui->fader_bank == 2u) {
            cur8 = mix->ch[c].fx[S1_FX_ECHO].p[0];
        } else {
            cur8 = mix->ch[c].fx[S1_FX_REVERB].p[0];
        }

        if (!ui->fader_caught[c]) {
            uint8_t prev = ui->fader_last[c];
            bool crossed = (prev <= cur8 && fv >= cur8) || (prev >= cur8 && fv <= cur8);
            int dist = (int)fv - (int)cur8;
            if (crossed || (dist >= -8 && dist <= 8)) {
                ui->fader_caught[c] = 1u;
                if (ui->takeover_ch == (int8_t)c) ui->takeover_ch = -1;
            }
        }
        ui->fader_last[c] = fv;
        if (!ui->fader_caught[c]) {
            ui->takeover_ch       = (int8_t)c;
            ui->takeover_target   = cur8;
            ui->takeover_phys     = fv;
            ui->takeover_until_ms = now_ms + 1500u;
            s1_ui_hudf(ui, now_ms, "CH%u %s: MOVE %s",
                     (unsigned)(c + 1u), k_bank_names[ui->fader_bank],
                     (fv < cur8) ? "UP" : "DN");
            continue;
        }

        char msg[40];
        if (ui->fader_bank == 0u) {
            mix->ch[c].level = fv;
            snprintf(msg, sizeof(msg), "CH%u LVL %u%%",
                     (unsigned)(c + 1u), pct200((int)fv ));
        } else if (ui->fader_bank == 1u) {
            int pan = clamp_i(((int)fv - 128) / 2, -64, 64);
            if (fv >= 124u && fv <= 132u) pan = 0;
            mix->ch[c].pan = (int8_t)pan;
            char pbuf[12];
            fmt_pan(mix->ch[c].pan, pbuf, sizeof(pbuf));
            snprintf(msg, sizeof(msg), "CH%u PAN %s", (unsigned)(c + 1u), pbuf);
        } else if (ui->fader_bank == 2u) {
            mix->ch[c].fx[S1_FX_ECHO].p[0] = fv;
            snprintf(msg, sizeof(msg), "CH%u ECH %u%%",
                     (unsigned)(c + 1u), pct255((int)fv ));
        } else {
            mix->ch[c].fx[S1_FX_REVERB].p[0] = fv;
            snprintf(msg, sizeof(msg), "CH%u RVB %u%%",
                     (unsigned)(c + 1u), pct255((int)fv ));
        }
        s1_ui_hud(ui, msg, now_ms);
    }
}

static void voc_exit(s1_ui_t *ui, s1_mixer_t *mix, s1_kmode_t next_mode) {
    ui->k_mode              = next_mode;
    ui->voc_hold            = 0u;
    ui->voc_latch_wmask     = 0u;
    ui->voc_latch_ext_wmask = 0u;
    mix->voc_ch             = -1;
    for (uint8_t v = 0u; v < S1_VOC_VOICES; v++) {
        mix->voc_notes[v]     = 0u;
        ui->voc_ext_notes[v]  = 0u;
    }
}

static int s1_fader_delta(int8_t d) {
    int a = (d < 0) ? -(int)d : (int)d;
    int mult = (a >= 3) ? 16 : (a == 2 ? 12 : 8);
    return (int)d * mult;
}

static int s1_pan_delta(int8_t d) {
    int a = (d < 0) ? -(int)d : (int)d;
    int mult = (a >= 3) ? 8 : (a == 2 ? 6 : 4);
    return (int)d * mult;
}

static int8_t pan_step_detent(int8_t cur, int8_t enc_d) {
    int nxt = clamp_i((int)cur + s1_pan_delta(enc_d), -64, 64);
    if ((cur < 0 && nxt > 0) || (cur > 0 && nxt < 0)) nxt = 0;
    return (int8_t)nxt;
}

static void fmt_pan(int8_t pan, char *out, size_t cap) {
    if (pan == 0) {
        snprintf(out, cap, "C");
    } else if (pan < 0) {
        int pct = ((int)(-pan) * 100 + 32) / 64;
        snprintf(out, cap, "L%d", pct);
    } else {
        int pct = ((int)pan * 100 + 32) / 64;
        snprintf(out, cap, "R%d", pct);
    }
}

void s1_ui_init(s1_ui_t *ui) {
    if (!ui) return;
    memset(ui, 0, sizeof(*ui));
    ui->screen        = S1_SCR_MIXER;
    ui->selected_ch   = -1;
    ui->held_ch       = -1;
    ui->wk_held       = -1;
    ui->sel_scope     = -1;
    ui->octm_scope    = -1;
    ui->active_scene  = -1;
    ui->sc_held       = -1;
    ui->takeover_ch   = -1;
    ui->focused_fx    = S1_FX_LPF;
    ui->k_mode         = S1_KMODE_LEVELS;
    ui->env_prev_mode  = S1_KMODE_LEVELS;
    ui->edit_prev_mode = S1_KMODE_LEVELS;
    ui->voc_prev_mode  = S1_KMODE_LEVELS;
    s1_midi_ctrl_init(&ui->midi);
}

int8_t s1_ui_active_scope(const s1_ui_t *ui) {
    if (!ui) return -1;
    return (ui->held_ch >= 0) ? ui->held_ch : ui->selected_ch;
}

s1_kmode_t s1_ui_active_kmode(const s1_ui_t *ui) {
    if (!ui) return S1_KMODE_LEVELS;
    return ui->env_held ? S1_KMODE_LEVELS : ui->k_mode;
}

static bool handle_seq_top_pads(s1_ui_t *ui, uint16_t pads_down, uint16_t pad_press,
                                s1_mixer_t *mix, const s1_sys_status_t *sys,
                                uint32_t now_ms, s1_ui_actions_t *act) {
    uint16_t top = (uint16_t)(pad_press & 0x00FFu);
    if (top == 0u) return false;
    uint8_t ap = ui->midi.active_port & 3u;
    uint8_t held_pad_cnt = 0u;
    for (uint8_t p = 0u; p < S1_MIDI_PORTS; p++) {
        if (pads_down & (1u << p)) held_pad_cnt++;
    }
    for (uint8_t p = 0u; p < S1_MIDI_PORTS; p++) {
        if (top & (1u << p)) {
            if (ui->midi_conn_mask != 0u && !(ui->midi_conn_mask & (1u << p))) {
                s1_ui_hudf(ui, now_ms, "P%u: NO MIDI", (unsigned)(p + 1u));
            } else if (held_pad_cnt > 1u) {
                s1_midi_ctrl_toggle_port_layer(&ui->midi, p, &act->midi_out);
                s1_ui_hudf(ui, now_ms, "P%u LAYER %s", (unsigned)(p + 1u),
                         (ui->midi.target_mask & (1u << p)) ? "ON" : "OFF");
            } else {
                s1_midi_ctrl_select_port(&ui->midi, p, &act->midi_out);
                const char *nm = sys->midi_ports[p].name[0] ? sys->midi_ports[p].name : "EMPTY";
                s1_ui_hudf(ui, now_ms, "TARGET P%u: %s", (unsigned)(p + 1u), nm);
            }
            break;
        }
    }
    if (top & (1u << 4)) {
        s1_midi_ctrl_toggle_hold(&ui->midi, &act->midi_out);
        s1_ui_hud(ui, ui->midi.port[ap].hold_on ? "MIDI HOLD ON" : "MIDI HOLD OFF", now_ms);
    }
    if (top & (1u << 5)) {
        s1_midi_ctrl_toggle_layer_all(&ui->midi, ui->midi_conn_mask);
        s1_ui_hud(ui, ui->midi.layer_all ? "MIDI LAYER ALL" : "MIDI LAYER ONE", now_ms);
    }
    if (top & (1u << 6)) {
        ui->tap_cnt         = 0u;
        ui->tap_idx         = 0u;
        mix->bpm_running    = mix->bpm_running ? 0u : 1u;
        act->midi_transport = mix->bpm_running ? 1u : 2u;
        s1_ui_hudf(ui, now_ms, "CLK %s %uBPM",
                 mix->bpm_running ? "PLAY" : "STOP", (unsigned)mix->bpm);
    }
    if (top & (1u << 7)) {
        s1_midi_ctrl_panic(&ui->midi, &act->midi_out);
        s1_ui_hud(ui, "MIDI PANIC SENT", now_ms);
    }
    return true;
}

void s1_ui_hud(s1_ui_t *ui, const char *msg, uint32_t now_ms) {
    if (!ui || !msg) return;
    snprintf(ui->hud_msg, sizeof(ui->hud_msg), "%s", msg);
    ui->hud_until_ms = now_ms + 1500u;
}

static void __attribute__((format(printf, 3, 4)))
s1_ui_hudf(s1_ui_t *ui, uint32_t now_ms, const char *fmt, ...) {
    if (!ui || !fmt) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(ui->hud_msg, sizeof(ui->hud_msg), fmt, ap);
    va_end(ap);
    ui->hud_until_ms = now_ms + 1500u;
}

void s1_ui_tap_tempo(s1_ui_t *ui, s1_mixer_t *mix, uint32_t now_ms) {
    if (!ui || !mix) return;
    uint32_t dt = ui->last_tap_ms ? (now_ms - ui->last_tap_ms) : 0u;
    ui->last_tap_ms = now_ms;
    if (dt >= 250u && dt <= 1500u) {
        ui->tap_dt[ui->tap_idx] = (uint16_t)dt;
        ui->tap_idx = (uint8_t)((ui->tap_idx + 1u) & 3u);
        if (ui->tap_cnt < 4u) ui->tap_cnt++;
        uint32_t sum = 0u;
        for (uint8_t i = 0u; i < ui->tap_cnt; i++) sum += ui->tap_dt[i];
        uint32_t avg_dt = (sum + ui->tap_cnt / 2u) / ui->tap_cnt;
        uint32_t nbpm = (60000u + avg_dt / 2u) / avg_dt;
        if (nbpm < S1_BPM_MIN) nbpm = S1_BPM_MIN;
        if (nbpm > S1_BPM_MAX) nbpm = S1_BPM_MAX;
        mix->bpm = (uint16_t)nbpm;
        s1_ui_hudf(ui, now_ms, "TAP BPM: %u", (unsigned)mix->bpm);
    } else {
        ui->tap_cnt = 0u;
        ui->tap_idx = 0u;
        s1_ui_hud(ui, "TAP AGAIN FOR BPM", now_ms);
    }
}

static int8_t pick_first_active_ch(const s1_mixer_t *mix) {
    for (uint8_t ch = 0; ch < S1_MAX_CH; ch++) {
        if (mix->ch[ch].active) return (int8_t)ch;
    }
    return 0;
}

static inline uint8_t glo_row_count(const s1_sys_status_t *sys) {
    return (sys && sys->board_id != 0u) ? (uint8_t)S1_GLO_COUNT : (uint8_t)S1_GLO_PAD_LED;
}

static void glo_activate_item(s1_ui_t *ui, s1_mixer_t *mix, const s1_sched_t *sched,
                              const s1_sys_status_t *sys, int dir, uint32_t now_ms,
                              s1_ui_actions_t *act) {
    switch (ui->glo_sel) {
    case S1_GLO_USB_ROLE: {
        int cur = (int)sys->usb_role;
        int nxt = (cur + (dir >= 0 ? 1 : 2)) % 3;
        act->set_usb_role = 1u;
        act->new_usb_role = (s1_usb_role_t)nxt;
        const char *rn = (nxt == S1_USB_ROLE_AUTO) ? "AUTO (HOST)" :
                         (nxt == S1_USB_ROLE_HOST) ? "HOST ONLY" : "DEVICE (PC)";
        s1_ui_hudf(ui, now_ms, "USB: %s", rn);
        break;
    }
    case S1_GLO_USB_POLL: {
        s1_poll_mode_t nxt = (sched->mode == S1_POLL_BULK_EMU) ? S1_POLL_ISO : S1_POLL_BULK_EMU;
        act->set_poll_mode = 1u;
        act->new_poll_mode = nxt;
        s1_ui_hud(ui, nxt == S1_POLL_BULK_EMU ? "POLL: BULK-EMU" : "POLL: ISO", now_ms);
        break;
    }
    case S1_GLO_USB_RESCAN:
        act->trigger_rescan = 1u;
        s1_ui_hud(ui, "USB RESCAN...", now_ms);
        break;
    case S1_GLO_WIFI: {
        int cur = (int)sys->wifi_mode;
        int nxt = (cur + (dir >= 0 ? 1 : 2)) % 3;
        act->set_wifi_mode = 1u;
        act->new_wifi_mode = (s1_wifi_mode_t)nxt;
        const char *wn = (nxt == S1_WIFI_OFF) ? "OFF" :
                         (nxt == S1_WIFI_SOFTAP) ? "SOFTAP" : "STA";
        s1_ui_hudf(ui, now_ms, "WIFI: %s", wn);
        break;
    }
    case S1_GLO_BLE: {
        uint8_t next = sys->ble_enabled ? 0u : 1u;
        act->set_ble_enable = 1u;
        act->new_ble_enable = next;
        s1_ui_hud(ui, next ? "BLE MIDI: ON" : "BLE MIDI: OFF", now_ms);
        break;
    }
    case S1_GLO_BLE_DEV:
        if (!sys->ble_enabled) {
            s1_ui_hud(ui, "ENABLE BLE FIRST", now_ms);
        } else {
            ui->ble_devs_open = 1u;
            ui->ble_dev_sel   = 0u;
        }
        break;
    case S1_GLO_DAC_OUT:
        mix->dac_enabled = mix->dac_enabled ? 0u : 1u;
        s1_ui_hud(ui, mix->dac_enabled ? "DAC: ON 3.5MM" : "DAC: MUTED", now_ms);
        break;
    case S1_GLO_MIDI_CLK: {
        int cur = (sys->midi_clk_on <= 2u) ? (int)sys->midi_clk_on : (int)S1_MCLK_MASTER;
        int nxt = (cur + (dir >= 0 ? 1 : 2)) % 3;
        act->set_midi_clk = 1u;
        act->new_midi_clk = (uint8_t)nxt;
        const char *cn = (nxt == (int)S1_MCLK_MASTER) ? "MIDI CLK: MASTER" :
                         (nxt == (int)S1_MCLK_EXT)    ? "MIDI CLK: EXT SYNC" :
                                                        "MIDI CLK: OFF";
        s1_ui_hud(ui, cn, now_ms);
        break;
    }
    case S1_GLO_SCN_GLIDE: {
        int cur = (sys->scene_glide <= 2u) ? (int)sys->scene_glide : (int)(ui->scene_glide <= 2u ? ui->scene_glide : 0u);
        int nxt = (cur + (dir >= 0 ? 1 : 2)) % 3;
        ui->scene_glide      = (uint8_t)nxt;
        act->set_scene_glide = 1u;
        act->new_scene_glide = (uint8_t)nxt;
        static const char *const k_sg_hud[3] = {
            "SCN GLIDE: INST", "SCN GLIDE: 0.5S", "SCN GLIDE: 2.0S"
        };
        s1_ui_hud(ui, k_sg_hud[nxt], now_ms);
        break;
    }
    case S1_GLO_BBS_QR:
        ui->qr_open = 1u;
        break;
    case S1_GLO_PAD_LED: {
        int cur = (int)(sys->pad_led_level & 3u);
        int nxt = (cur + (dir >= 0 ? 1 : 3)) % 4;
        act->set_pad_led = 1u;
        act->new_pad_led = (uint8_t)nxt;
        static const char *const k_pad_hud[4] = {
            "PAD LED: HIGH", "PAD LED: MED", "PAD LED: LOW", "PAD LED: OFF"
        };
        s1_ui_hud(ui, k_pad_hud[nxt], now_ms);
        break;
    }
    default:
        break;
    }
}

void s1_ui_process_input(s1_ui_t *ui,
                         const s1_input_t *in,
                         s1_mixer_t *mix,
                         const s1_sched_t *sched,
                         const s1_sys_status_t *sys,
                         uint32_t now_ms,
                         s1_ui_actions_t *act) {
    if (!ui || !in || !mix || !sched || !sys || !act) return;
    memset(act, 0, sizeof(*act));

    uint16_t pressed = (uint16_t)(in->buttons & ~ui->prev_buttons);
    uint8_t  ext_pressed = (uint8_t)(in->ext_btns & (uint8_t)~ui->ext_prev_btns);
    uint16_t pad_press = (uint16_t)(in->pads & (uint16_t)~ui->prev_pads);
    uint32_t k_down  = in->keys & 0x07FFFFFFu;
    uint32_t prev_k  = ui->prev_keys & 0x07FFFFFFu;
    uint32_t k_press = k_down & ~prev_k;
    uint64_t ext_k_down = in->ext_keys & ((1ULL << S1_MIDI_EXT_KEY_COUNT) - 1ULL);
    uint64_t ext_prev_k = ui->ext_prev_keys & ((1ULL << S1_MIDI_EXT_KEY_COUNT) - 1ULL);
    ui->prev_buttons  = in->buttons;
    ui->prev_pads     = in->pads;
    ui->prev_keys     = k_down;
    ui->ext_prev_keys = ext_k_down;

    /* Detect USB channel hot-plug rising edges to auto-peek device names for 2.5 s */
    {
        uint8_t act_mask = 0u;
        for (uint8_t ch = 0u; ch < S1_MAX_CH; ch++) {
            if (mix->ch[ch].active) {
                act_mask |= (uint8_t)(1u << ch);
                if (!(ui->prev_active_mask & (1u << ch))) {
                    ui->auto_peek_until_ms[ch] = now_ms + 2500u;
                }
            }
        }
        ui->prev_active_mask = act_mask;
    }

    ui->midi_conn_mask = s1_midi_connected_mask(sys->midi_ports);
    s1_midi_ctrl_sync_ports(&ui->midi, sys->midi_ports);
    s1_midi_ctrl_tick(&ui->midi, now_ms, &act->midi_out);

    /* Keep UI scene_glide in sync with sys status if provided and run active glide */
    if (sys->scene_glide <= 2u) ui->scene_glide = sys->scene_glide;
    s1_ui_glide_tick(ui, mix, now_ms);
    if (ui->glide_active && (in->enc[S1_ENC_K1] || in->enc[S1_ENC_K2] ||
                             in->enc[S1_ENC_K3] || in->enc[S1_ENC_K4] ||
                             in->enc[S1_ENC_SELECT] || in->enc[S1_ENC_ALGO])) {
        ui->glide_active = 0u;
    }

    /* Tier-2 physical faders 1..4 (with FADER BANK + soft takeover) & global wheels + pedal */
    ui_process_faders(ui, in, mix, now_ms);
    ui_process_wheels(ui, in, mix, now_ms, act);
    if (in->pedal_valid && in->pedal_down != ui->prev_pedal) {
        ui->prev_pedal = in->pedal_down;
        if (ui->screen == S1_SCR_MIXER && ui->k_mode == S1_KMODE_VOC) {
            if (in->pedal_down) {
                ui->voc_hold            = 1u;
                ui->voc_latch_wmask     = extract_wkey_mask(k_down);
                ui->voc_latch_ext_wmask = in->ext_keys_valid ? extract_ext_wkey_mask(ext_k_down) : 0u;
                s1_ui_hud(ui, "VOC PEDAL HOLD", now_ms);
            } else {
                ui->voc_hold            = 0u;
                ui->voc_latch_wmask     = 0u;
                ui->voc_latch_ext_wmask = 0u;
                voc_sync_notes(ui, mix, k_down, in->ext_keys_valid != 0u, ext_k_down);
                s1_ui_hud(ui, "VOC PEDAL OFF", now_ms);
            }
        } else {
            s1_midi_ctrl_send_sustain(&ui->midi, in->pedal_down != 0u, &act->midi_out);
            if (ui->screen != S1_SCR_GLO) {
                s1_ui_hud(ui, in->pedal_down ? "SUSTAIN ON" : "SUSTAIN OFF", now_ms);
            }
        }
    }
    ui->ext_prev_btns = in->ext_btns;

    /* Dedicated physical Master Volume potentiometer (always true hardware position) */
    if (in->master_pot_valid) {
        if (!ui->master_pot_init) {
            ui->master_pot_init = 1u;
            ui->last_master_pot = in->master_pot;
            mix->master_vol     = in->master_pot;
        } else {
            int diff = (int)in->master_pot - (int)ui->last_master_pot;
            if (diff >= 3 || diff <= -3) {
                ui->last_master_pot = in->master_pot;
                mix->master_vol     = in->master_pot;
                if (ui->screen != S1_SCR_GLO) {
                    s1_ui_hudf(ui, now_ms, "MASTER VOL %u%%",
                             pct255((int)in->master_pot ));
                }
            }
        }
    }

    /* Screen navigation (on SMK-37 MIXER: tap PATCH resets to Master, hold PATCH + pad 8/9 accesses Scenes 1/2) */
    if (pressed & (1u << S1_BTN_HOME)) {
        if (ui->screen == S1_SCR_MIDI) {
            s1_midi_ctrl_release_live(&ui->midi, &act->midi_out);
            ui->midi.edit_open = 0u;
            ui->midi_sel_held  = 0u;
            ui->arp_held       = 0u;
            ui->midi_chd_held  = 0u;
            ui->midi_arp_held  = 0u;
            ui->midi_lfo_held  = 0u;
            ui->env_held       = 0u;
            ui->rec_held       = 0u;
            ui->edit_held      = 0u;
            ui->eq_held        = 0u;
            ui->eq_was_focused = 0u;
            ui->eq_reset_fired = 0u;
            ui->home_held      = 0u;
            ui->home_used_for_scene = 0u;
            ui->seq_held       = 0u;
            ui->seq_used_for_midi = 0u;
            ui->screen         = S1_SCR_MIXER;
            s1_ui_hud(ui, "MIXER", now_ms);
        } else if (ui->screen == S1_SCR_GLO && ui->qr_open) {
            ui->qr_open = 0u;
            ui->home_used_for_scene = 0u;
            return;
        } else if (ui->screen == S1_SCR_GLO && ui->ble_devs_open) {
            ui->home_held           = 0u;
            ui->home_used_for_scene = 0u;
            ui->seq_held            = 0u;
            ui->seq_used_for_midi   = 0u;
            ui->ble_devs_open       = 0u;
        } else if (ui->screen != S1_SCR_MIXER) {
            ui->home_held           = 0u;
            ui->home_used_for_scene = 0u;
            ui->seq_held            = 0u;
            ui->seq_used_for_midi   = 0u;
            ui->ble_devs_open       = 0u;
            ui->screen              = S1_SCR_MIXER;
        } else {
            ui->home_held           = 1u;
            ui->home_down_ms        = now_ms;
            ui->home_used_for_scene = (in->ext_keys_valid && (in->pads & ((1u << 8) | (1u << 9)))) ? 1u : 0u;
        }
    } else if (ui->home_held && ui->screen == S1_SCR_MIXER) {
        if (in->ext_keys_valid && (in->pads & ((1u << 8) | (1u << 9)))) {
            ui->home_used_for_scene = 1u;
        }
        if (!(in->buttons & (1u << S1_BTN_HOME))) {
            ui->home_held = 0u;
            if (!ui->home_used_for_scene && (now_ms - ui->home_down_ms) < S1_BK_HOLD_MS) {
                if (ui->k_mode == S1_KMODE_VOC) voc_exit(ui, mix, S1_KMODE_LEVELS);
                ui->selected_ch = -1;
                if (fx_is_ch_only(ui->focused_fx)) ui->focused_fx = S1_FX_LPF;
                ui->k_mode            = S1_KMODE_LEVELS;
                ui->edit_page         = 0u;
                ui->edit_held         = 0u;
                ui->edit_just_entered = 0u;
                ui->eq_held           = 0u;
                ui->eq_was_focused    = 0u;
                ui->eq_reset_fired    = 0u;
                ui->env_held          = 0u;
                s1_ui_hud(ui, "SCOPE: MASTER", now_ms);
            }
            ui->home_used_for_scene = 0u;
        }
    } else if (pressed & (1u << S1_BTN_GLO)) {
        ui->glo_held       = 1u;
        ui->glo_down_ms    = now_ms;
        ui->quick_map_open = 0u;
        return;
    } else if (ui->glo_held) {
        if (!ui->quick_map_open && (uint32_t)(now_ms - ui->glo_down_ms) >= 400u) {
            ui->quick_map_open = 1u;
        }
        if (!(in->buttons & (1u << S1_BTN_GLO))) {
            ui->glo_held = 0u;
            if (ui->quick_map_open) {
                ui->quick_map_open = 0u;
                return;
            }
            ui->home_held           = 0u;
            ui->home_used_for_scene = 0u;
            ui->seq_held            = 0u;
            ui->seq_used_for_midi   = 0u;
            if (ui->screen == S1_SCR_MIDI) {
                s1_midi_ctrl_release_live(&ui->midi, &act->midi_out);
                ui->midi.edit_open = 0u;
                ui->midi_sel_held  = 0u;
                ui->arp_held       = 0u;
                ui->midi_chd_held  = 0u;
                ui->midi_arp_held  = 0u;
                ui->midi_lfo_held  = 0u;
            } else if (ui->screen == S1_SCR_MIXER && in->ext_keys_valid) {
                s1_midi_ctrl_release_live(&ui->midi, &act->midi_out);
            }
            if (ui->screen == S1_SCR_MIXER || ui->screen == S1_SCR_MIDI) {
                ui->screen = S1_SCR_GLO;
            } else if (ui->screen == S1_SCR_GLO) {
                ui->ble_devs_open = 0u;
                ui->qr_open       = 0u;
                ui->screen = S1_SCR_USB_TECH;
            } else {
                ui->screen = S1_SCR_MIXER;
            }
            ui->env_held          = 0u;
            ui->edit_held         = 0u;
            ui->edit_just_entered = 0u;
            ui->eq_held           = 0u;
            ui->eq_was_focused    = 0u;
            ui->eq_reset_fired    = 0u;
            ui->rec_held          = 0u;
            ui->sel_held          = 0u;
            ui->octm_held         = 0u;
            ui->sc_held           = -1;
            ui->sc_store_fired    = 0u;
        }
        return;
    } else if (pressed & (1u << S1_BTN_SEQ)) {
        ui->home_held           = 0u;
        ui->home_used_for_scene = 0u;
        ui->env_held            = 0u;
        ui->edit_held         = 0u;
        ui->edit_just_entered = 0u;
        ui->eq_held           = 0u;
        ui->eq_was_focused    = 0u;
        ui->eq_reset_fired    = 0u;
        ui->rec_held          = 0u;
        ui->sel_held          = 0u;
        ui->octm_held         = 0u;
        ui->sc_held           = -1;
        ui->sc_store_fired    = 0u;
        ui->midi_sel_held     = 0u;
        ui->arp_held          = 0u;
        ui->midi_chd_held     = 0u;
        ui->midi_arp_held     = 0u;
        ui->midi_lfo_held     = 0u;
        if (ui->screen == S1_SCR_MIDI) {
            ui->seq_held          = 0u;
            ui->seq_used_for_midi = 0u;
            s1_midi_ctrl_release_live(&ui->midi, &act->midi_out);
            ui->midi.edit_open = 0u;
            ui->screen         = S1_SCR_MIXER;
            s1_ui_hud(ui, "MIXER", now_ms);
        } else if (ui->screen == S1_SCR_MIXER && in->ext_keys_valid) {
            /* SMK-37 MIXER: hold SEQ + pads 1..8 switches/layers MIDI target without leaving MIXER */
            ui->seq_held          = 1u;
            ui->seq_down_ms       = now_ms;
            ui->seq_used_for_midi = (in->pads & 0x00FFu) ? 1u : 0u;
        } else {
            ui->seq_held          = 0u;
            ui->seq_used_for_midi = 0u;
            if (ui->k_mode == S1_KMODE_VOC) voc_exit(ui, mix, S1_KMODE_LEVELS);
            ui->screen         = S1_SCR_MIDI;
            ui->ble_devs_open  = 0u;
            ui->midi.edit_open = 0u;
            if (ui->midi_conn_mask == 0u) {
                s1_ui_hud(ui, "MIDI: NO DEVS", now_ms);
            } else {
                uint8_t ap = ui->midi.active_port & 3u;
                const char *nm = sys->midi_ports[ap].name[0] ? sys->midi_ports[ap].name : "READY";
                s1_ui_hudf(ui, now_ms, "MIDI P%u: %s", (unsigned)(ap + 1u), nm);
            }
            return;
        }
    } else if (ui->seq_held && ui->screen == S1_SCR_MIXER) {
        if (in->ext_keys_valid && (in->pads & 0x00FFu)) {
            ui->seq_used_for_midi = 1u;
        }
        if (!(in->buttons & (1u << S1_BTN_SEQ))) {
            ui->seq_held = 0u;
            if (!ui->seq_used_for_midi && (now_ms - ui->seq_down_ms) < S1_BK_HOLD_MS) {
                if (ui->k_mode == S1_KMODE_VOC) voc_exit(ui, mix, S1_KMODE_LEVELS);
                ui->screen         = S1_SCR_MIDI;
                ui->ble_devs_open  = 0u;
                ui->midi.edit_open = 0u;
                ui->seq_used_for_midi = 0u;
                if (ui->midi_conn_mask == 0u) {
                    s1_ui_hud(ui, "MIDI: NO DEVS", now_ms);
                } else {
                    uint8_t ap = ui->midi.active_port & 3u;
                    const char *nm = sys->midi_ports[ap].name[0] ? sys->midi_ports[ap].name : "READY";
                    s1_ui_hudf(ui, now_ms, "MIDI P%u: %s", (unsigned)(ap + 1u), nm);
                }
                return;
            }
            ui->seq_used_for_midi = 0u;
        }
    }

    if (pressed & (1u << S1_BTN_SAVE)) {
        act->trigger_save = 1u;
        s1_ui_hud(ui, "SAVED", now_ms);
    }

    /* ---- GLO Settings Screen Navigation (PRE/K1:NAV, SEL/OCT:SET) ---- */
    if (ui->screen == S1_SCR_GLO) {
        if (ui->qr_open) {
            bool flip = ((pressed & (1u << S1_BTN_SEL)) != 0u) ||
                        ((pressed & (1u << S1_BTN_OCT_P)) != 0u) ||
                        ((pressed & (1u << S1_BTN_OCT_M)) != 0u) ||
                        (in->enc[S1_ENC_SELECT] != 0) ||
                        (in->enc[S1_ENC_K2] != 0) ||
                        (in->enc[S1_ENC_PRESETS] != 0) ||
                        (ext_pressed & ((1u << S1_EXT_BTN_PREV) | (1u << S1_EXT_BTN_NEXT)));
            if (flip) {
                ui->qr_open = (ui->qr_open == 1u) ? 2u : 1u;
            }
            return;
        }
        if (ui->ble_devs_open) {
            if (!sys->ble_enabled) {
                ui->ble_devs_open = 0u;
                return;
            }
            uint8_t extra = sys->ble_has_last ? 2u : 0u;
            int total = 1 + (int)extra + (int)sys->ble_scan_cnt;
            if (ui->ble_dev_sel >= (uint8_t)total) ui->ble_dev_sel = (uint8_t)(total - 1);
            int nav = (int)in->enc[S1_ENC_PRESETS] + (int)in->enc[S1_ENC_K1];
            if (ext_pressed & (1u << S1_EXT_BTN_PREV)) nav -= 1;
            if (ext_pressed & (1u << S1_EXT_BTN_NEXT)) nav += 1;
            if (nav != 0) {
                int sel = ((int)ui->ble_dev_sel + nav) % total;
                if (sel < 0) sel += total;
                ui->ble_dev_sel = (uint8_t)sel;
            }
            if (pressed & (1u << S1_BTN_OCT_M)) {
                ui->ble_devs_open = 0u;
                return;
            }
            if ((pressed & (1u << S1_BTN_REC)) && sys->ble_has_last) {
                act->ble_dev_action = S1_BLE_ACT_FORGET;
                s1_ui_hud(ui, "BLE FORGOT LAST", now_ms);
                return;
            }
            bool pick = ((pressed & (1u << S1_BTN_SEL)) != 0u) ||
                        ((pressed & (1u << S1_BTN_OCT_P)) != 0u) ||
                        (in->enc[S1_ENC_SELECT] != 0) ||
                        (in->enc[S1_ENC_K2] != 0);
            if (pick) {
                uint8_t row = ui->ble_dev_sel;
                if (row == 0u) {
                    act->ble_dev_action = S1_BLE_ACT_PERIPH;
                    s1_ui_hud(ui, "BLE: PERIPHERAL", now_ms);
                } else if (sys->ble_has_last && row == 1u) {
                    act->ble_dev_action = S1_BLE_ACT_LAST;
                    s1_ui_hud(ui, "BLE: CONNECT LAST", now_ms);
                } else if (sys->ble_has_last && row == 2u) {
                    act->ble_dev_action = S1_BLE_ACT_FORGET;
                    s1_ui_hud(ui, "BLE FORGOT LAST", now_ms);
                } else {
                    uint8_t pidx = (uint8_t)(row - (1u + extra));
                    if (pidx < sys->ble_scan_cnt) {
                        act->ble_dev_action = S1_BLE_ACT_PICK;
                        act->ble_pick_idx   = pidx;
                        s1_ui_hudf(ui, now_ms, "PAIR: %.12s", sys->ble_scan_list[pidx].name);
                    }
                }
            }
            return;
        }
        int n = (int)glo_row_count(sys);
        if (ui->glo_sel >= (uint8_t)n) ui->glo_sel = 0u;
        int nav = (int)in->enc[S1_ENC_PRESETS] + (int)in->enc[S1_ENC_K1];
        if (ext_pressed & (1u << S1_EXT_BTN_PREV)) nav -= 1;
        if (ext_pressed & (1u << S1_EXT_BTN_NEXT)) nav += 1;
        if (nav != 0) {
            int sel = ((int)ui->glo_sel + nav) % n;
            if (sel < 0) sel += n;
            ui->glo_sel = (uint8_t)sel;
        }
        int set_dir = 0;
        if (pressed & (1u << S1_BTN_SEL))   set_dir = +1;
        if (pressed & (1u << S1_BTN_OCT_P)) set_dir = +1;
        if (pressed & (1u << S1_BTN_OCT_M)) set_dir = -1;
        if (in->enc[S1_ENC_SELECT] != 0)    set_dir = (in->enc[S1_ENC_SELECT] > 0) ? +1 : -1;
        if (in->enc[S1_ENC_K2] != 0)        set_dir = (in->enc[S1_ENC_K2] > 0) ? +1 : -1;
        if (set_dir != 0) {
            glo_activate_item(ui, mix, sched, sys, set_dir, now_ms, act);
        }
        return;
    }

    /* ---- Global Tempo Clock & Tap Tempo (outside SEQ: ARP tap = Tap Tempo, hold >= 350ms = Start/Stop) ---- */
    if (ui->screen != S1_SCR_MIDI) {
        if (pressed & (1u << S1_BTN_ARP)) {
            ui->arp_held      = 1u;
            ui->arp_down_ms   = now_ms;
            ui->arp_clk_fired = 0u;
        } else if (ui->arp_held && (in->buttons & (1u << S1_BTN_ARP))) {
            if (!ui->arp_clk_fired && (uint32_t)(now_ms - ui->arp_down_ms) >= S1_BK_HOLD_MS) {
                ui->arp_clk_fired   = 1u;
                ui->tap_cnt         = 0u;
                ui->tap_idx         = 0u;
                mix->bpm_running    = mix->bpm_running ? 0u : 1u;
                act->midi_transport = mix->bpm_running ? 1u : 2u;
                s1_ui_hudf(ui, now_ms, "CLK %s %uBPM",
                         mix->bpm_running ? "PLAY" : "STOP", (unsigned)mix->bpm);
            }
        } else if (ui->arp_held && !(in->buttons & (1u << S1_BTN_ARP))) {
            ui->arp_held = 0u;
            if (!ui->arp_clk_fired) {
                s1_ui_tap_tempo(ui, mix, ui->arp_down_ms);
                ui->hud_until_ms = now_ms + 1500u;
            }
        }
    }

    /* ---- Dedicated USB-MIDI Controller Screen (S1_SCR_MIDI) ---- */
    if (ui->screen == S1_SCR_MIDI) {
        static const char *const k_midi_edit_names[S1_MIDI_EDIT_PAGES] = {
            "ROUT", "PLAY", "ARP", "MAP"
        };

        /* ENV / CHORD: short tap toggles 1-finger Chord ON/OFF; hold >= 350ms opens MIDI EDIT 2/4 PLAY */
        if (pressed & (1u << S1_BTN_ENV)) {
            ui->midi_chd_held       = 1u;
            ui->midi_chd_down_ms    = now_ms;
            ui->midi_chd_edit_fired = 0u;
        } else if (ui->midi_chd_held && (in->buttons & (1u << S1_BTN_ENV))) {
            if (!ui->midi_chd_edit_fired && (uint32_t)(now_ms - ui->midi_chd_down_ms) >= S1_BK_HOLD_MS) {
                ui->midi_chd_edit_fired = 1u;
                ui->midi.edit_open      = 1u;
                ui->midi.edit_page      = 1u;
                s1_ui_hud(ui, "MIDI EDIT 2/4 PLAY", now_ms);
            }
        } else if (ui->midi_chd_held && !(in->buttons & (1u << S1_BTN_ENV))) {
            ui->midi_chd_held = 0u;
            if (!ui->midi_chd_edit_fired) {
                char msg[40];
                s1_midi_ctrl_toggle_chord(&ui->midi, &act->midi_out, msg, sizeof(msg));
                s1_ui_hud(ui, msg, now_ms);
            }
        }

        /* ARP: short tap toggles Arpeggiator ON/OFF; hold >= 350ms opens MIDI EDIT 3/4 ARP */
        if (pressed & (1u << S1_BTN_ARP)) {
            ui->midi_arp_held       = 1u;
            ui->midi_arp_down_ms    = now_ms;
            ui->midi_arp_edit_fired = 0u;
        } else if (ui->midi_arp_held && (in->buttons & (1u << S1_BTN_ARP))) {
            if (!ui->midi_arp_edit_fired && (uint32_t)(now_ms - ui->midi_arp_down_ms) >= S1_BK_HOLD_MS) {
                ui->midi_arp_edit_fired = 1u;
                ui->midi.edit_open      = 1u;
                ui->midi.edit_page      = 2u;
                s1_ui_hud(ui, "MIDI EDIT 3/4 ARP", now_ms);
            }
        } else if (ui->midi_arp_held && !(in->buttons & (1u << S1_BTN_ARP))) {
            ui->midi_arp_held = 0u;
            if (!ui->midi_arp_edit_fired) {
                char msg[40];
                s1_midi_ctrl_toggle_arp(&ui->midi, &act->midi_out, msg, sizeof(msg));
                s1_ui_hud(ui, msg, now_ms);
            }
        }

        /* LFO / NOTE REP: tap = Tap Tempo, hold >= 350ms = MIDI Clock Start/Stop */
        if (pressed & (1u << S1_BTN_LFO)) {
            ui->midi_lfo_held      = 1u;
            ui->midi_lfo_down_ms   = now_ms;
            ui->midi_lfo_clk_fired = 0u;
        } else if (ui->midi_lfo_held && (in->buttons & (1u << S1_BTN_LFO))) {
            if (!ui->midi_lfo_clk_fired && (uint32_t)(now_ms - ui->midi_lfo_down_ms) >= S1_BK_HOLD_MS) {
                ui->midi_lfo_clk_fired = 1u;
                ui->tap_cnt            = 0u;
                ui->tap_idx            = 0u;
                mix->bpm_running       = mix->bpm_running ? 0u : 1u;
                act->midi_transport    = mix->bpm_running ? 1u : 2u;
                s1_ui_hudf(ui, now_ms, "CLK %s %uBPM",
                         mix->bpm_running ? "PLAY" : "STOP", (unsigned)mix->bpm);
            }
        } else if (ui->midi_lfo_held && !(in->buttons & (1u << S1_BTN_LFO))) {
            ui->midi_lfo_held = 0u;
            if (!ui->midi_lfo_clk_fired) {
                s1_ui_tap_tempo(ui, mix, ui->midi_lfo_down_ms);
                ui->hud_until_ms = now_ms + 1500u;
            }
        }

        if (pressed & (1u << S1_BTN_FX) || (ext_pressed & (1u << S1_EXT_BTN_KNOB_BANK))) {
            if (ui->midi.edit_open) {
                ui->midi.edit_open = 0u;
                s1_ui_hudf(ui, now_ms, "BANK %u/4 %s",
                         (unsigned)(ui->midi.bank + 1u), s1_midi_bank_name(ui->midi.bank));
            } else {
                ui->midi.bank = (uint8_t)((ui->midi.bank + 1u) % S1_MIDI_BANK_COUNT);
                s1_ui_hudf(ui, now_ms, "BANK %u/4 %s",
                         (unsigned)(ui->midi.bank + 1u), s1_midi_bank_name(ui->midi.bank));
            }
        }

        if (pressed & (1u << S1_BTN_EDIT)) {
            ui->edit_held        = 1u;
            ui->edit_down_ms     = now_ms;
            ui->edit_reset_fired = 0u;
            if (!ui->midi.edit_open) {
                ui->midi.edit_open    = 1u;
                ui->midi.edit_page    = 0u;
                ui->edit_just_entered = 1u;
                s1_ui_hud(ui, "MIDI EDIT 1/4 ROUT", now_ms);
            } else {
                ui->edit_just_entered = 0u;
            }
        } else if (ui->edit_held && (in->buttons & (1u << S1_BTN_EDIT))) {
            if (!ui->edit_reset_fired && (uint32_t)(now_ms - ui->edit_down_ms) >= S1_LONG_PRESS_MS) {
                ui->edit_reset_fired = 1u;
                uint8_t ap = ui->midi.active_port & 3u;
                s1_midi_ctrl_release_port(&ui->midi, ap, &act->midi_out);
                s1_midi_port_reset(&ui->midi.port[ap]);
                ui->midi.dirty         = 1u;
                act->set_midi_clk_mask = 1u;
                act->midi_clk_mask     = s1_midi_ctrl_clk_mask(&ui->midi);
                s1_ui_hudf(ui, now_ms, "P%u MIDI RESET", (unsigned)(ap + 1u));
            }
        } else if (ui->edit_held && !(in->buttons & (1u << S1_BTN_EDIT))) {
            ui->edit_held = 0u;
            if (!ui->edit_reset_fired && !ui->edit_just_entered) {
                if ((uint8_t)(ui->midi.edit_page + 1u) < S1_MIDI_EDIT_PAGES) {
                    ui->midi.edit_page++;
                    s1_ui_hudf(ui, now_ms, "MIDI EDIT %u/4 %s",
                               (unsigned)(ui->midi.edit_page + 1u),
                               k_midi_edit_names[ui->midi.edit_page]);
                } else {
                    ui->midi.edit_open = 0u;
                    ui->midi.edit_page = 0u;
                    s1_ui_hud(ui, "MIDI EDIT EXIT", now_ms);
                }
            }
            ui->edit_just_entered = 0u;
        }

        if (ext_pressed & ((1u << S1_EXT_BTN_PREV) | (1u << S1_EXT_BTN_NEXT))) {
            int8_t dir = (ext_pressed & (1u << S1_EXT_BTN_NEXT)) ? 1 : -1;
            if (ui->midi.edit_open) {
                int np = wrap_i((int)ui->midi.edit_page + (int)dir, (int)S1_MIDI_EDIT_PAGES);
                ui->midi.edit_page = (uint8_t)np;
                s1_ui_hudf(ui, now_ms, "MIDI EDIT %u/4 %s",
                           (unsigned)(ui->midi.edit_page + 1u),
                           k_midi_edit_names[ui->midi.edit_page]);
            } else {
                s1_midi_ctrl_step_port(&ui->midi, ui->midi_conn_mask, dir, &act->midi_out);
                uint8_t ap = ui->midi.active_port & 3u;
                const char *nm = sys->midi_ports[ap].name[0] ? sys->midi_ports[ap].name : "EMPTY";
                s1_ui_hudf(ui, now_ms, "TARGET P%u: %s", (unsigned)(ap + 1u), nm);
            }
        }

        if (pressed & (1u << S1_BTN_SEL)) {
            ui->midi_sel_held      = 1u;
            ui->midi_sel_down_ms   = now_ms;
            ui->midi_sel_lyr_fired = 0u;
        } else if (ui->midi_sel_held && (in->buttons & (1u << S1_BTN_SEL))) {
            if (!ui->midi_sel_lyr_fired && (uint32_t)(now_ms - ui->midi_sel_down_ms) >= 450u) {
                ui->midi_sel_lyr_fired = 1u;
                s1_midi_ctrl_toggle_layer_all(&ui->midi, ui->midi_conn_mask);
                s1_ui_hud(ui, ui->midi.layer_all ? "LAYER: ALL PORTS" : "LAYER: SINGLE", now_ms);
            }
        } else if (ui->midi_sel_held && !(in->buttons & (1u << S1_BTN_SEL))) {
            ui->midi_sel_held = 0u;
            if (!ui->midi_sel_lyr_fired) {
                if (ui->midi_conn_mask != 0u) {
                    s1_midi_ctrl_cycle_port(&ui->midi, ui->midi_conn_mask, &act->midi_out);
                } else {
                    uint8_t nxt = (uint8_t)((ui->midi.active_port + 1u) & 3u);
                    s1_midi_ctrl_select_port(&ui->midi, nxt, &act->midi_out);
                }
                uint8_t ap = ui->midi.active_port & 3u;
                const char *nm = sys->midi_ports[ap].name[0] ? sys->midi_ports[ap].name : "EMPTY";
                s1_ui_hudf(ui, now_ms, "TARGET P%u: %s", (unsigned)(ap + 1u), nm);
            }
        }

        if (pressed & (1u << S1_BTN_PLAY)) {
            s1_midi_ctrl_toggle_hold(&ui->midi, &act->midi_out);
            uint8_t ap = ui->midi.active_port & 3u;
            s1_ui_hud(ui, ui->midi.port[ap].hold_on ? "MIDI HOLD ON" : "MIDI HOLD OFF", now_ms);
        }

        if (pressed & (1u << S1_BTN_REC)) {
            ui->rec_held        = 1u;
            ui->rec_down_ms     = now_ms;
            ui->rec_reset_fired = 0u;
            s1_ui_hud(ui, "HOLD REC: PANIC...", now_ms);
        } else if (ui->rec_held && (in->buttons & (1u << S1_BTN_REC))) {
            if (!ui->rec_reset_fired && (uint32_t)(now_ms - ui->rec_down_ms) >= S1_LONG_PRESS_MS) {
                ui->rec_reset_fired = 1u;
                s1_midi_ctrl_panic(&ui->midi, &act->midi_out);
                s1_ui_hud(ui, "MIDI PANIC SENT", now_ms);
            }
        } else if (ui->rec_held && !(in->buttons & (1u << S1_BTN_REC))) {
            ui->rec_held = 0u;
            if (!ui->rec_reset_fired) {
                s1_ui_hud(ui, "HOLD REC FOR PANIC", now_ms);
            }
        }

        if (pressed & ((1u << S1_BTN_OCT_M) | (1u << S1_BTN_OCT_P))) {
            int8_t d = (pressed & (1u << S1_BTN_OCT_P)) ? 1 : -1;
            char msg[40];
            s1_midi_ctrl_turn_oct(&ui->midi, d, &act->midi_out, msg, sizeof(msg));
            s1_ui_hud(ui, msg, now_ms);
        }

        /* Keyboard input: 37-key velocity bed when ext_keys_valid, else 27-key FM-1 bed */
        uint8_t ap = ui->midi.active_port & 3u;
        if (ui->midi.port[ap].cfg.key_mode == S1_MIDI_KEY_SCL) {
            if (k_press & (1u << S1_VOC_HOLD_KEY)) {
                s1_midi_ctrl_toggle_hold(&ui->midi, &act->midi_out);
                s1_ui_hud(ui, ui->midi.port[ap].hold_on ? "MIDI HOLD ON" : "MIDI HOLD OFF", now_ms);
            }
            uint8_t held_bk_cnt = 0u;
            for (uint8_t p = 0u; p < S1_MAX_CH; p++) {
                if (k_down & (1u << s1_ch_black_keys[p])) held_bk_cnt++;
            }
            if (held_bk_cnt == 0u) ui->midi_bk_used = 0u;
            for (uint8_t p = 0u; p < S1_MAX_CH; p++) {
                if (k_press & (1u << s1_ch_black_keys[p])) {
                    if (ui->midi_conn_mask != 0u && !(ui->midi_conn_mask & (1u << p))) {
                        s1_ui_hudf(ui, now_ms, "P%u: NO MIDI", (unsigned)(p + 1u));
                    } else if (held_bk_cnt > 1u) {
                        s1_midi_ctrl_toggle_port_layer(&ui->midi, p, &act->midi_out);
                        ui->midi_bk_used = 1u;
                        s1_ui_hudf(ui, now_ms, "P%u LAYER %s", (unsigned)(p + 1u),
                                 (ui->midi.target_mask & (1u << p)) ? "ON" : "OFF");
                    } else if (!ui->midi_bk_used) {
                        s1_midi_ctrl_select_port(&ui->midi, p, &act->midi_out);
                        const char *nm = sys->midi_ports[p].name[0] ? sys->midi_ports[p].name : "EMPTY";
                        s1_ui_hudf(ui, now_ms, "TARGET P%u: %s", (unsigned)(p + 1u), nm);
                    }
                    break;
                }
            }
            if (in->ext_keys_valid) {
                /* All white keys across 37-key bed (0x156AD56ADULL = C3..C6 white keys) */
                const uint64_t wmask37 = 0x156AD56ADULL;
                s1_midi_ctrl_handle_ext_keys(&ui->midi, ext_k_down & wmask37, ext_prev_k & wmask37,
                                             in->key_vel, mix->song_root, mix->song_scale, &act->midi_out);
            } else {
                s1_midi_ctrl_handle_keys(&ui->midi, k_down & 0x05AD5AD5u, prev_k & 0x05AD5AD5u,
                                         mix->song_root, mix->song_scale, &act->midi_out);
            }
        } else {
            if (in->ext_keys_valid) {
                s1_midi_ctrl_handle_ext_keys(&ui->midi, ext_k_down, ext_prev_k,
                                             in->key_vel, mix->song_root, mix->song_scale, &act->midi_out);
            } else {
                s1_midi_ctrl_handle_keys(&ui->midi, k_down, prev_k,
                                         mix->song_root, mix->song_scale, &act->midi_out);
            }
        }

        /* Tier-2 SEQ RGB Pads: 0..3 = P1..P4 select/layer, 4 = Hold, 5 = Layer All, 6 = Clk, 7 = Panic, 8..11 = CC Bank 1..4 */
        if (pad_press != 0u) {
            (void)handle_seq_top_pads(ui, in->pads, pad_press, mix, sys, now_ms, act);
            for (uint8_t b = 0u; b < S1_MIDI_BANK_COUNT; b++) {
                if (pad_press & (1u << (8u + b))) {
                    ui->midi.bank = b;
                    s1_ui_hudf(ui, now_ms, "MIDI CC BANK %u", (unsigned)(b + 1u));
                    break;
                }
            }
            for (uint8_t ch = 0u; ch < S1_MAX_CH; ch++) {
                if (pad_press & (1u << (12u + ch))) {
                    mix->ch[ch].mute = mix->ch[ch].mute ? 0u : 1u;
                    s1_ui_hudf(ui, now_ms, "CH%u %s",
                             (unsigned)(ch + 1u), mix->ch[ch].mute ? "MUTED" : "UNMUTED");
                }
            }
        }

        /* Encoders in MIDI Mode: PRESETS=BPM, SELECT=Port Audio Vol, ALGO=Program Change, K1..4=CC/EDIT/ENV */
        if (in->enc[S1_ENC_PRESETS] != 0) {
            int d = (int)in->enc[S1_ENC_PRESETS];
            int step = (d >= 2 || d <= -2) ? (d * 2) : d;
            int nb = clamp_i((int)mix->bpm + step, (int)S1_BPM_MIN, (int)S1_BPM_MAX);
            mix->bpm = (uint16_t)nb;
            s1_ui_hudf(ui, now_ms, "BPM: %d", nb);
        }
        if (in->enc[S1_ENC_SELECT] != 0) {
            ap = ui->midi.active_port & 3u;
            if (mix->ch[ap].active) {
                int v = clamp_i((int)mix->ch[ap].level + s1_fader_delta(in->enc[S1_ENC_SELECT]), 0, 255);
                mix->ch[ap].level = (uint8_t)v;
                s1_ui_hudf(ui, now_ms, "CH%u LVL %u%%", (unsigned)(ap + 1u), (unsigned)((v * 100 + 100) / 200));
            } else {
                int v = clamp_i((int)mix->master_trim + s1_fader_delta(in->enc[S1_ENC_SELECT]), 0, 255);
                mix->master_trim = (uint8_t)v;
                s1_ui_hudf(ui, now_ms, "MST TRIM %u%%", (unsigned)((v * 100 + 100) / 200));
            }
        }
        if (in->enc[S1_ENC_ALGO] != 0) {
            char msg[40];
            s1_midi_ctrl_turn_pgm(&ui->midi, in->enc[S1_ENC_ALGO], now_ms, msg, sizeof(msg));
            s1_ui_hud(ui, msg, now_ms);
        }
        const uint8_t k_enc[S1_FX_PARAMS] = { S1_ENC_K1, S1_ENC_K2, S1_ENC_K3, S1_ENC_K4 };
        for (uint8_t p = 0u; p < S1_FX_PARAMS; p++) {
            int8_t d = in->enc[k_enc[p]];
            if (d == 0) continue;
            char msg[40];
            msg[0] = '\0';
            if (ui->midi.edit_open) {
                uint8_t clk_chg = 0u;
                uint8_t sroot  = mix->song_root;
                uint8_t sscale = mix->song_scale;
                s1_midi_ctrl_turn_edit(&ui->midi, p, d, &sroot, &sscale,
                                       &act->midi_out, &clk_chg, msg, sizeof(msg));
                if (sroot != mix->song_root)   mix->song_root  = sroot;
                if (sscale != mix->song_scale) mix->song_scale = sscale;
                if (clk_chg) {
                    act->set_midi_clk_mask = 1u;
                    act->midi_clk_mask     = s1_midi_ctrl_clk_mask(&ui->midi);
                }
            } else {
                s1_midi_ctrl_turn_cc(&ui->midi, p, d, ui->midi_conn_mask, &act->midi_out, msg, sizeof(msg));
            }
            if (msg[0]) s1_ui_hud(ui, msg, now_ms);
        }
        s1_midi_ctrl_arp_flush_triggers(&ui->midi, now_ms, mix->bpm, &act->midi_out);
        return;
    }

    /* ---- Keyboard Input: Vocoder Mode (LFO) vs Normal Mixer/FX Mode ---- */
    if (ui->k_mode == S1_KMODE_VOC) {
        /* Black keys 1..4 (and bottom-left pads 8..11 on SMK-37) select target input channel directly */
        for (uint8_t ch = 0u; ch < S1_MAX_CH; ch++) {
            bool sel_ch = (k_press & (1u << s1_ch_black_keys[ch])) != 0u ||
                          (in->ext_keys_valid && (pad_press & (1u << (8u + ch))) != 0u);
            if (sel_ch) {
                ui->selected_ch = (int8_t)ch;
                ui->held_ch     = -1;
                if (mix->voc_ch != (int8_t)ch) {
                    mix->voc_ch = (int8_t)ch;
                    s1_voc_reset_state(&mix->voc_st);
                }
                voc_sync_notes(ui, mix, k_down, in->ext_keys_valid != 0u, ext_k_down);
                s1_ui_hudf(ui, now_ms, "VOC -> CH%u", (unsigned)(ch + 1u));
                break;
            }
        }
        /* Rightmost black key (or SMK-37 top pad 5) toggles HOLD latch */
        if ((k_press & (1u << S1_VOC_HOLD_KEY)) ||
            (in->ext_keys_valid && (pad_press & (1u << 4)) != 0u)) {
            ui->voc_hold = ui->voc_hold ? 0u : 1u;
            ui->voc_latch_wmask     = ui->voc_hold ? extract_wkey_mask(k_down) : 0u;
            ui->voc_latch_ext_wmask = (ui->voc_hold && in->ext_keys_valid)
                                          ? extract_ext_wkey_mask(ext_k_down) : 0u;
            s1_ui_hud(ui, ui->voc_hold ? "VOC HOLD ON" : "VOC HOLD OFF", now_ms);
        }
        /* SMK-37 bottom-right Orange pads (13..16) keep CH1..CH4 mute accessible in Vocoder */
        if (in->ext_keys_valid && (pad_press & 0xF000u) != 0u) {
            for (uint8_t ch = 0u; ch < S1_MAX_CH; ch++) {
                if (pad_press & (1u << (12u + ch))) {
                    mix->ch[ch].mute = mix->ch[ch].mute ? 0u : 1u;
                    s1_ui_hudf(ui, now_ms, "CH%u %s",
                             (unsigned)(ch + 1u), mix->ch[ch].mute ? "MUTED" : "UNMUTED");
                }
            }
        }
        /* White keys play melody / chords (16 on FM-1, all 22 white keys across C3..C6 on SMK-37) */
        if (in->ext_keys_valid) {
            uint32_t press_w32 = extract_ext_wkey_mask(ext_k_down & ~ext_prev_k);
            uint32_t held_w32  = extract_ext_wkey_mask(ext_k_down);
            if (press_w32 != 0u) {
                for (uint8_t w = 0u; w < 22u; w++) {
                    if (press_w32 & (1u << w)) ui->voc_last_wkey = w;
                }
                if (ui->voc_hold) {
                    ui->voc_latch_ext_wmask = held_w32;
                    ui->voc_latch_wmask     = extract_wkey_mask(k_down);
                }
            }
        } else {
            uint16_t press_w = extract_wkey_mask(k_press);
            uint16_t held_w  = extract_wkey_mask(k_down);
            if (press_w != 0u) {
                for (uint8_t w = 0u; w < S1_VOC_WHITE_KEYS; w++) {
                    if (press_w & (uint16_t)(1u << w)) ui->voc_last_wkey = w;
                }
                if (ui->voc_hold) ui->voc_latch_wmask = held_w;
            }
        }
        voc_sync_notes(ui, mix, k_down, in->ext_keys_valid != 0u, ext_k_down);
        ui->wk_held        = -1;
        ui->wk_reset_fired = 0u;
        ui->wk_was_focused = 0u;
        ui->sc_held        = -1;
        ui->sc_store_fired = 0u;
        ui->eq_held        = 0u;
        ui->eq_was_focused = 0u;
        ui->eq_reset_fired = 0u;
    } else {
        if (in->ext_keys_valid) {
            /* On SMK-37 MIXER: 37 velocity keys play active MIDI synth(s) while pads drive Mixer FX/CH/Mute;
             * holding SEQ overlays MIDI P1..P4 / Hold / Layer / Clock / Panic onto top pads 1..8. */
            s1_midi_ctrl_handle_ext_keys(&ui->midi, ext_k_down, ext_prev_k, in->key_vel,
                                         mix->song_root, mix->song_scale, &act->midi_out);
            uint16_t mix_pads = in->pads;
            if (ui->seq_held) {
                if (handle_seq_top_pads(ui, in->pads, (uint16_t)(pad_press & 0x00FFu), mix, sys, now_ms, act)) {
                    ui->seq_used_for_midi = 1u;
                }
                mix_pads &= 0xFF00u;
            }
            k_down  = smk_pads_to_mix_keys(mix_pads, ui->pad_fx_page, ui->home_held != 0u);
            k_press = k_down & ~ui->pad_prev_mix_keys;
            ui->pad_prev_mix_keys = k_down;
        }
        /* ---- Hybrid Black Keys (Tap-to-Lock CH1..4 + Hold-to-Peek) ---- */
        int8_t cur_bk = -1;
        for (uint8_t ch = 0; ch < S1_MAX_CH; ch++) {
            if (k_down & (1u << s1_ch_black_keys[ch])) {
                cur_bk = (int8_t)ch;
                break;
            }
        }

        if (cur_bk >= 0 && ui->held_ch != cur_bk) {
            /* Newly pressed Black Key */
            ui->held_ch            = cur_bk;
            ui->bk_down_ms         = now_ms;
            ui->bk_used_while_held = 0u;
        } else if (cur_bk < 0 && ui->held_ch >= 0) {
            /* Black Key released: short tap toggles latched channel; hold snaps back */
            int8_t released = ui->held_ch;
            uint32_t dur    = now_ms - ui->bk_down_ms;
            ui->held_ch = -1;
            if (!ui->bk_used_while_held && dur < S1_BK_HOLD_MS) {
                if (ui->selected_ch == released) {
                    ui->selected_ch = -1;
                    if (fx_is_ch_only(ui->focused_fx)) ui->focused_fx = S1_FX_LPF;
                    if (ui->k_mode == S1_KMODE_EDIT) ui->edit_page = 0u;
                    s1_ui_hud(ui, "SCOPE: MASTER", now_ms);
                } else {
                    ui->selected_ch = released;
                    s1_ui_hudf(ui, now_ms, "SELECTED CH%d", (int)released + 1);
                }
            }
        }
    }

    int8_t scope = s1_ui_active_scope(ui);
    bool rec_used_for_scene = false;

    if (ui->k_mode != S1_KMODE_VOC) {
        /* Track whether user interacted while holding a Black Key (turns it into momentary peek) */
        bool any_activity = (k_press != 0u) || (pressed != 0u) || (ext_pressed != 0u);
        for (uint32_t e = 0; e < S1_ENC_COUNT; e++) {
            if (in->enc[e] != 0) any_activity = true;
        }
        if (ui->held_ch >= 0 && any_activity) {
            /* Don't count the Black Key's own initial press as activity */
            uint32_t bk_bit = 1u << s1_ch_black_keys[ui->held_ch];
            if ((k_press & ~bk_bit) != 0u || pressed != 0u || ext_pressed != 0u ||
                in->enc[S1_ENC_K1] || in->enc[S1_ENC_K2] || in->enc[S1_ENC_K3] || in->enc[S1_ENC_K4] ||
                in->enc[S1_ENC_SELECT] || in->enc[S1_ENC_ALGO] || in->enc[S1_ENC_PRESETS]) {
                ui->bk_used_while_held = 1u;
            }
        }

        /* ---- White Keys (Focus FX for K1-K4 editing; Re-tap to unselect; Long-press >= 550 ms resets FX) ---- */
        int8_t cur_wk = -1;
        for (uint8_t fx = 0; fx < S1_FX_COUNT; fx++) {
            uint32_t bit = 1u << s1_fx_white_keys[fx];
            if (k_press & bit) {
                bool was_focused = (ui->k_mode == S1_KMODE_FX &&
                                    ui->focused_fx == fx &&
                                    !(fx_is_ch_only(fx) && scope < 0));
                if (fx_is_ch_only(fx) && scope < 0) {
                    ui->selected_ch = pick_first_active_ch(mix);
                    scope = s1_ui_active_scope(ui);
                }
                ui->wk_held        = (int8_t)fx;
                ui->wk_down_ms     = now_ms;
                ui->wk_reset_fired = 0u;
                ui->wk_was_focused = was_focused ? 1u : 0u;
                if (!was_focused) {
                    ui->focused_fx = fx;
                    ui->k_mode     = S1_KMODE_FX;
                    ui->env_held   = 0u;
                    char msg[40];
                    if (scope >= 0) {
                        snprintf(msg, sizeof(msg), "CH%d FX: %s", (int)scope + 1, s1_fx_name(fx));
                    } else {
                        snprintf(msg, sizeof(msg), "MST FX: %s", s1_fx_name(fx));
                    }
                    s1_ui_hud(ui, msg, now_ms);
                }
                cur_wk = (int8_t)fx;
                break;
            }
        }
        if (cur_wk < 0 && ui->wk_held >= 0) {
            uint32_t bit = 1u << s1_fx_white_keys[ui->wk_held];
            if (k_down & bit) {
                if (!ui->wk_reset_fired && (uint32_t)(now_ms - ui->wk_down_ms) >= S1_LONG_PRESS_MS) {
                    ui->wk_reset_fired = 1u;
                    s1_mixer_reset_fx(mix, scope, (uint8_t)ui->wk_held);
                    char msg[40];
                    if (scope >= 0) {
                        snprintf(msg, sizeof(msg), "CH%d %s RESET", (int)scope + 1, s1_fx_tag((uint8_t)ui->wk_held));
                    } else {
                        snprintf(msg, sizeof(msg), "MST %s RESET", s1_fx_tag((uint8_t)ui->wk_held));
                    }
                    s1_ui_hud(ui, msg, now_ms);
                }
            } else {
                if (ui->wk_was_focused && !ui->wk_reset_fired && ui->k_mode == S1_KMODE_FX) {
                    ui->k_mode = S1_KMODE_LEVELS;
                    s1_ui_hudf(ui, now_ms, "K%u-%u: MIX LEVELS",
                             (unsigned)S1_KNOB_LABEL_BASE, (unsigned)(S1_KNOB_LABEL_BASE + 3u));
                }
                ui->wk_held        = -1;
                ui->wk_reset_fired = 0u;
                ui->wk_was_focused = 0u;
            }
        }

        /* ---- Black Keys 5..8: Direct CH1..CH4 Mute Toggles (without changing scope) ---- */
        for (uint8_t ch = 0u; ch < S1_MAX_CH; ch++) {
            if (k_press & (1u << s1_mute_black_keys[ch])) {
                mix->ch[ch].mute = mix->ch[ch].mute ? 0u : 1u;
                s1_ui_hudf(ui, now_ms, "CH%u %s",
                         (unsigned)(ch + 1u), mix->ch[ch].mute ? "MUTED" : "UNMUTED");
            }
        }

        /* ---- Black Keys 9..10: Quick Mix/FX Scenes (hold >= 550ms save, tap recall, REC+tap clear) ---- */
        int8_t cur_sc = -1;
        for (uint8_t s = 0u; s < S1_SCENE_COUNT; s++) {
            if (k_press & (1u << s1_scene_black_keys[s])) {
                if (in->buttons & (1u << S1_BTN_REC)) {
                    rec_used_for_scene    = true;
                    ui->rec_reset_fired   = 1u;
                    ui->scenes[s].valid   = 0u;
                    ui->scenes_dirty      = 1u;
                    if (ui->active_scene == (int8_t)s) ui->active_scene = -1;
                    s1_ui_hudf(ui, now_ms, "SCENE %u CLEARED", (unsigned)(s + 1u));
                    ui->sc_held        = -1;
                    ui->sc_store_fired = 0u;
                } else {
                    ui->sc_held        = (int8_t)s;
                    ui->sc_down_ms     = now_ms;
                    ui->sc_store_fired = 0u;
                }
                cur_sc = (int8_t)s;
                break;
            }
        }
        if (cur_sc < 0 && ui->sc_held >= 0) {
            uint8_t s = (uint8_t)ui->sc_held;
            uint32_t bit = 1u << s1_scene_black_keys[s];
            if (k_down & bit) {
                if (!ui->sc_store_fired && (uint32_t)(now_ms - ui->sc_down_ms) >= S1_LONG_PRESS_MS) {
                    ui->sc_store_fired = 1u;
                    s1_scene_capture(&ui->scenes[s], mix);
                    ui->scenes_dirty = 1u;
                    ui->active_scene = (int8_t)s;
                    s1_ui_hudf(ui, now_ms, "SCENE %u SAVED", (unsigned)(s + 1u));
                }
            } else {
                if (!ui->sc_store_fired) {
                    if (ui->scenes[s].valid) {
                        s1_scene_recall(&ui->scenes[s], mix);
                        ui->active_scene = (int8_t)s;
                        s1_ui_hudf(ui, now_ms, "SCENE %u RECALLED", (unsigned)(s + 1u));
                    } else {
                        s1_ui_hudf(ui, now_ms, "HOLD TO SAVE S%u", (unsigned)(s + 1u));
                    }
                }
                ui->sc_held        = -1;
                ui->sc_store_fired = 0u;
            }
        }

        /* ---- FM-1 Black Key 11 (F#5): Direct 3-Band EQ toggle (re-tap exits, hold resets flat) ---- */
        if (!in->ext_keys_valid) {
            uint32_t eq_bit = 1u << S1_EQ_BLACK_KEY;
            if (k_press & eq_bit) {
                bool was_focused = (ui->k_mode == S1_KMODE_EQ);
                ui->eq_held        = 1u;
                ui->eq_down_ms     = now_ms;
                ui->eq_reset_fired = 0u;
                ui->eq_was_focused = was_focused ? 1u : 0u;
                if (!was_focused) {
                    ui->k_mode   = S1_KMODE_EQ;
                    ui->env_held = 0u;
                    char msg[40];
                    if (scope >= 0) snprintf(msg, sizeof(msg), "CH%d EQ", (int)scope + 1);
                    else            snprintf(msg, sizeof(msg), "MST EQ");
                    s1_ui_hud(ui, msg, now_ms);
                }
            } else if (ui->eq_held == 1u) {
                if (k_down & eq_bit) {
                    if (!ui->eq_reset_fired && (uint32_t)(now_ms - ui->eq_down_ms) >= S1_LONG_PRESS_MS) {
                        ui->eq_reset_fired = 1u;
                        s1_mixer_reset_eq((scope >= 0) ? &mix->ch[scope].eq : &mix->master_eq);
                        char msg[40];
                        if (scope >= 0) snprintf(msg, sizeof(msg), "CH%d EQ RESET", (int)scope + 1);
                        else            snprintf(msg, sizeof(msg), "MST EQ RESET");
                        s1_ui_hud(ui, msg, now_ms);
                    }
                } else {
                    if (ui->eq_was_focused && !ui->eq_reset_fired && ui->k_mode == S1_KMODE_EQ) {
                        ui->k_mode = S1_KMODE_LEVELS;
                        s1_ui_hudf(ui, now_ms, "K%u-%u: MIX LEVELS",
                                 (unsigned)S1_KNOB_LABEL_BASE, (unsigned)(S1_KNOB_LABEL_BASE + 3u));
                    }
                    ui->eq_held        = 0u;
                    ui->eq_reset_fired = 0u;
                    ui->eq_was_focused = 0u;
                }
            }
        }
    }

    /* ---- SMK-37 KNOB BANK: Direct 3-Band EQ toggle (re-tap exits, hold resets flat) ---- */
    if (ext_pressed & (1u << S1_EXT_BTN_KNOB_BANK)) {
        bool was_focused = (ui->k_mode == S1_KMODE_EQ);
        if (ui->k_mode == S1_KMODE_VOC) voc_exit(ui, mix, S1_KMODE_EQ);
        ui->eq_held        = 2u;
        ui->eq_down_ms     = now_ms;
        ui->eq_reset_fired = 0u;
        ui->eq_was_focused = was_focused ? 1u : 0u;
        if (!was_focused) {
            ui->k_mode   = S1_KMODE_EQ;
            ui->env_held = 0u;
            char msg[40];
            if (scope >= 0) snprintf(msg, sizeof(msg), "CH%d EQ", (int)scope + 1);
            else            snprintf(msg, sizeof(msg), "MST EQ");
            s1_ui_hud(ui, msg, now_ms);
        }
    } else if (ui->eq_held == 2u) {
        if (in->ext_btns & (1u << S1_EXT_BTN_KNOB_BANK)) {
            if (!ui->eq_reset_fired && (uint32_t)(now_ms - ui->eq_down_ms) >= S1_LONG_PRESS_MS) {
                ui->eq_reset_fired = 1u;
                s1_mixer_reset_eq((scope >= 0) ? &mix->ch[scope].eq : &mix->master_eq);
                char msg[40];
                if (scope >= 0) snprintf(msg, sizeof(msg), "CH%d EQ RESET", (int)scope + 1);
                else            snprintf(msg, sizeof(msg), "MST EQ RESET");
                s1_ui_hud(ui, msg, now_ms);
            }
        } else {
            if (ui->eq_was_focused && !ui->eq_reset_fired && ui->k_mode == S1_KMODE_EQ) {
                ui->k_mode = S1_KMODE_LEVELS;
                s1_ui_hudf(ui, now_ms, "K%u-%u: MIX LEVELS",
                         (unsigned)S1_KNOB_LABEL_BASE, (unsigned)(S1_KNOB_LABEL_BASE + 3u));
            }
            ui->eq_held        = 0u;
            ui->eq_reset_fired = 0u;
            ui->eq_was_focused = 0u;
        }
    }

    if (ext_pressed & ((1u << S1_EXT_BTN_PREV) | (1u << S1_EXT_BTN_NEXT))) {
        if (ui->k_mode == S1_KMODE_EDIT) {
            char msg[40];
            if (scope >= 0) {
                ui->edit_page = (ui->edit_page == 0u) ? 1u : 0u;
                snprintf(msg, sizeof(msg), "CH%d EDIT %u/2 %s", (int)scope + 1,
                         (unsigned)(ui->edit_page + 1u), (ui->edit_page == 0u) ? "KEY" : "IN");
            } else {
                static const char *const k_me[3] = { "KEY", "DUCK", "SEND" };
                int dir = (ext_pressed & (1u << S1_EXT_BTN_NEXT)) ? 1 : -1;
                ui->edit_page = (uint8_t)wrap_i((int)ui->edit_page + dir, 3);
                snprintf(msg, sizeof(msg), "MST EDIT %u/3 %s",
                         (unsigned)(ui->edit_page + 1u), k_me[ui->edit_page % 3u]);
            }
            s1_ui_hud(ui, msg, now_ms);
        } else {
            ui->pad_fx_page = ui->pad_fx_page ? 0u : 1u;
            s1_ui_hud(ui, ui->pad_fx_page ? "FX PADS 9-16" : "FX PADS 1-8", now_ms);
        }
    }

    if (pressed & (1u << S1_BTN_ENV)) {
        ui->env_held            = 1u;
        ui->env_down_ms         = now_ms;
        ui->env_used_while_held = 0u;
        ui->env_prev_mode       = ui->k_mode;
    } else if (ui->env_held && !(in->buttons & (1u << S1_BTN_ENV))) {
        uint32_t dur = now_ms - ui->env_down_ms;
        ui->env_held = 0u;
        if (!ui->env_used_while_held && dur < S1_BK_HOLD_MS) {
            if (ui->env_prev_mode == S1_KMODE_LEVELS) {
                ui->k_mode   = S1_KMODE_FX;
                s1_ui_hudf(ui, now_ms, "K%u-%u: FX EDIT",
                         (unsigned)S1_KNOB_LABEL_BASE, (unsigned)(S1_KNOB_LABEL_BASE + 3u));
            } else {
                if (ui->env_prev_mode == S1_KMODE_VOC) voc_exit(ui, mix, S1_KMODE_LEVELS);
                ui->k_mode   = S1_KMODE_LEVELS;
                s1_ui_hudf(ui, now_ms, "K%u-%u: MIX LEVELS",
                         (unsigned)S1_KNOB_LABEL_BASE, (unsigned)(S1_KNOB_LABEL_BASE + 3u));
            }
        } else {
            ui->k_mode   = ui->env_prev_mode;
        }
    }

    /* ---- FX Button (Return K1-K4 directly to last focused FX) ---- */
    if (pressed & (1u << S1_BTN_FX)) {
        if (ui->k_mode == S1_KMODE_VOC) voc_exit(ui, mix, S1_KMODE_FX);
        if (scope < 0 && fx_is_ch_only(ui->focused_fx)) ui->focused_fx = S1_FX_LPF;
        ui->k_mode   = S1_KMODE_FX;
        ui->env_held = 0u;
        char msg[40];
        if (scope >= 0) {
            snprintf(msg, sizeof(msg), "CH%d FX: %s", (int)scope + 1, s1_fx_name(ui->focused_fx));
        } else {
            snprintf(msg, sizeof(msg), "MST FX: %s", s1_fx_name(ui->focused_fx));
        }
        s1_ui_hud(ui, msg, now_ms);
    }

    /* ---- LFO Button = Toggle Channel Vocoder Mode ---- */
    if (pressed & (1u << S1_BTN_LFO)) {
        ui->env_held = 0u;
        if (ui->k_mode == S1_KMODE_VOC) {
            voc_exit(ui, mix, ui->voc_prev_mode);
            s1_ui_hud(ui, "VOCODER OFF", now_ms);
        } else {
            if (in->ext_keys_valid) {
                s1_midi_ctrl_release_live(&ui->midi, &act->midi_out);
            }
            int8_t vch = (scope >= 0) ? scope : pick_first_active_ch(mix);
            ui->selected_ch         = vch;
            ui->held_ch             = -1;
            ui->wk_held             = -1;
            ui->voc_prev_mode       = ui->k_mode;
            ui->k_mode              = S1_KMODE_VOC;
            ui->voc_hold            = 0u;
            ui->voc_latch_wmask     = 0u;
            ui->voc_latch_ext_wmask = 0u;
            ui->voc_last_wkey       = 0u;
            mix->voc_ch             = vch;
            s1_voc_reset_state(&mix->voc_st);
            voc_sync_notes(ui, mix, k_down, in->ext_keys_valid != 0u, ext_k_down);
            s1_ui_hudf(ui, now_ms, "CH%d VOCODER", (int)vch + 1);
        }
    }

    /* ---- Multi-Page EDIT Button (3 pages on Master, 2 pages on Channel; release advances, long-press resets current page) ---- */
    if (pressed & (1u << S1_BTN_EDIT)) {
        ui->edit_held        = 1u;
        ui->edit_down_ms     = now_ms;
        ui->edit_reset_fired = 0u;
        ui->env_held         = 0u;
        if (ui->k_mode != S1_KMODE_EDIT) {
            if (ui->k_mode == S1_KMODE_VOC) {
                voc_exit(ui, mix, S1_KMODE_LEVELS);
                ui->edit_prev_mode = S1_KMODE_LEVELS;
            } else {
                ui->edit_prev_mode = ui->k_mode;
            }
            ui->k_mode            = S1_KMODE_EDIT;
            ui->edit_page         = 0u;
            ui->edit_just_entered = 1u;
            if (scope >= 0) {
                s1_ui_hudf(ui, now_ms, "CH%d EDIT 1/2 KEY", (int)scope + 1);
            } else {
                s1_ui_hud(ui, "MST EDIT 1/3 KEY", now_ms);
            }
        } else {
            ui->edit_just_entered = 0u;
        }
    } else if (ui->edit_held && (in->buttons & (1u << S1_BTN_EDIT))) {
        if (!ui->edit_reset_fired && (uint32_t)(now_ms - ui->edit_down_ms) >= S1_LONG_PRESS_MS) {
            ui->edit_reset_fired = 1u;
            if (scope < 0) {
                if (ui->edit_page == 0u) {
                    mix->song_root   = 0u;
                    mix->song_scale  = S1_VOC_SCL_MAJ;
                    mix->master_lim  = 0u;
                    mix->master_mono = 0u;
                    s1_ui_hud(ui, "MST KEY RESET", now_ms);
                } else if (ui->edit_page == 1u) {
                    s1_mixer_reset_duck(&mix->duck);
                    s1_ui_hud(ui, "DUCKER RESET", now_ms);
                } else {
                    s1_mixer_reset_send(&mix->send);
                    act->send_changed = 1u;
                    s1_ui_hud(ui, "USB SEND RESET", now_ms);
                }
            } else if (ui->edit_page == 0u) {
                mix->ch[scope].voc.key_ovr = 0u;
                mix->ch[scope].voc.root    = 0u;
                mix->ch[scope].voc.scale   = S1_VOC_SCL_MAJ;
                mix->ch[scope].voc.octave  = 0;
                s1_ui_hudf(ui, now_ms, "CH%d KEY RESET", (int)scope + 1);
            } else {
                s1_mixer_reset_ch_in(&mix->ch[scope].in_cfg);
                s1_ui_hudf(ui, now_ms, "CH%d IN RESET", (int)scope + 1);
            }
        }
    } else if (ui->edit_held && !(in->buttons & (1u << S1_BTN_EDIT))) {
        ui->edit_held = 0u;
        if (!ui->edit_reset_fired && !ui->edit_just_entered) {
            if (scope >= 0) {
                if (ui->edit_page == 0u) {
                    ui->edit_page = 1u;
                    s1_ui_hudf(ui, now_ms, "CH%d EDIT 2/2 IN", (int)scope + 1);
                } else {
                    ui->k_mode    = ui->edit_prev_mode;
                    ui->edit_page = 0u;
                    s1_ui_hud(ui, "EDIT EXIT", now_ms);
                }
            } else if (ui->edit_page == 0u) {
                ui->edit_page = 1u;
                s1_ui_hud(ui, "MST EDIT 2/3 DUCK", now_ms);
            } else if (ui->edit_page == 1u) {
                ui->edit_page = 2u;
                s1_ui_hud(ui, "MST EDIT 3/3 SEND", now_ms);
            } else {
                ui->k_mode    = ui->edit_prev_mode;
                ui->edit_page = 0u;
                s1_ui_hud(ui, "EDIT EXIT", now_ms);
            }
        }
        ui->edit_just_entered = 0u;
    }

    /* ---- OCT- / OCT+: Vocoder Octave (in LFO) or FX Bypass & Smooth Master Fade ---- */
    if (ui->k_mode == S1_KMODE_VOC) {
        ui->octm_held = 0u;
        if (pressed & ((1u << S1_BTN_OCT_M) | (1u << S1_BTN_OCT_P))) {
            int8_t vch = (mix->voc_ch >= 0 && mix->voc_ch < (int8_t)S1_MAX_CH) ? mix->voc_ch : scope;
            if (vch >= 0) {
                int delta = (pressed & (1u << S1_BTN_OCT_P)) ? +1 : -1;
                int8_t oct = (int8_t)clamp_i((int)mix->ch[vch].voc.octave + delta, -1, 1);
                mix->ch[vch].voc.octave = oct;
                voc_sync_notes(ui, mix, k_down, in->ext_keys_valid != 0u, ext_k_down);
                s1_ui_hudf(ui, now_ms, "VOC OCT %+d", (int)oct);
            }
        }
    } else {
        if (pressed & (1u << S1_BTN_OCT_M)) {
            ui->octm_held    = 1u;
            ui->octm_down_ms = now_ms;
            ui->octm_scope   = scope;
            uint8_t prev     = (scope >= 0) ? mix->ch[scope].fx_bypass : mix->master_fx_bypass;
            uint8_t next     = prev ? 0u : 1u;
            ui->octm_prev_byp = prev;
            if (scope >= 0) mix->ch[scope].fx_bypass = next;
            else            mix->master_fx_bypass   = next;
            char msg[40];
            if (scope >= 0) snprintf(msg, sizeof(msg), "CH%d FX %s", (int)scope + 1, next ? "BYPASS" : "ON");
            else            snprintf(msg, sizeof(msg), "MST FX %s", next ? "BYPASS" : "ON");
            s1_ui_hud(ui, msg, now_ms);
        } else if (ui->octm_held && !(in->buttons & (1u << S1_BTN_OCT_M))) {
            ui->octm_held = 0u;
            if ((uint32_t)(now_ms - ui->octm_down_ms) >= S1_BK_HOLD_MS) {
                int8_t bsc = ui->octm_scope;
                if (bsc >= 0 && bsc < (int8_t)S1_MAX_CH) mix->ch[bsc].fx_bypass = ui->octm_prev_byp;
                else if (bsc < 0)                        mix->master_fx_bypass  = ui->octm_prev_byp;
                char msg[40];
                if (bsc >= 0) snprintf(msg, sizeof(msg), "CH%d FX %s", (int)bsc + 1, ui->octm_prev_byp ? "BYPASS" : "ON");
                else          snprintf(msg, sizeof(msg), "MST FX %s", ui->octm_prev_byp ? "BYPASS" : "ON");
                s1_ui_hud(ui, msg, now_ms);
            }
        }
        if (pressed & (1u << S1_BTN_OCT_P)) {
            mix->master_fade_out = mix->master_fade_out ? 0u : 1u;
            s1_ui_hud(ui, mix->master_fade_out ? "FADING OUT..." : "FADING IN...", now_ms);
        }
    }

    /* BPM Transport moved to global ARP hold above */

    /* ---- PLAY = Mute, SEL = Solo, REC = Reset active scope ---- */
    if (pressed & (1u << S1_BTN_PLAY)) {
        if (scope >= 0) {
            mix->ch[scope].mute = mix->ch[scope].mute ? 0u : 1u;
            s1_ui_hudf(ui, now_ms, "CH%d %s", (int)scope + 1, mix->ch[scope].mute ? "MUTED" : "UNMUTED");
        } else {
            mix->master_mute = mix->master_mute ? 0u : 1u;
            s1_ui_hud(ui, mix->master_mute ? "MASTER MUTED" : "MASTER ON", now_ms);
        }
    }
    /* ---- SEL: Master clears all solos; Channel tap toggles solo, hold clears all solos ---- */
    if (pressed & (1u << S1_BTN_SEL)) {
        if (scope < 0) {
            bool had = false;
            for (uint8_t ch = 0; ch < S1_MAX_CH; ch++) {
                if (mix->ch[ch].solo) { mix->ch[ch].solo = 0u; had = true; }
            }
            if (had) s1_ui_hud(ui, "SOLOS CLEARED", now_ms);
            ui->sel_held = 0u;
        } else {
            ui->sel_held        = 1u;
            ui->sel_down_ms     = now_ms;
            ui->sel_clear_fired = 0u;
            ui->sel_scope       = scope;
        }
    } else if (ui->sel_held && (in->buttons & (1u << S1_BTN_SEL))) {
        if (!ui->sel_clear_fired && (uint32_t)(now_ms - ui->sel_down_ms) >= S1_LONG_PRESS_MS) {
            ui->sel_clear_fired = 1u;
            bool had = false;
            for (uint8_t ch = 0; ch < S1_MAX_CH; ch++) {
                if (mix->ch[ch].solo) { mix->ch[ch].solo = 0u; had = true; }
            }
            s1_ui_hud(ui, had ? "SOLOS CLEARED" : "NO SOLOS", now_ms);
        }
    } else if (ui->sel_held && !(in->buttons & (1u << S1_BTN_SEL))) {
        ui->sel_held = 0u;
        if (!ui->sel_clear_fired && ui->sel_scope >= 0 && ui->sel_scope < (int8_t)S1_MAX_CH) {
            mix->ch[ui->sel_scope].solo = mix->ch[ui->sel_scope].solo ? 0u : 1u;
            s1_ui_hudf(ui, now_ms, "CH%d %s", (int)ui->sel_scope + 1,
                     mix->ch[ui->sel_scope].solo ? "SOLO ON" : "SOLO OFF");
        }
    }

    /* ---- REC: Hold >= 550 ms resets active scope (guards against accidental live taps) ---- */
    if (pressed & (1u << S1_BTN_REC)) {
        ui->rec_held        = 1u;
        ui->rec_down_ms     = now_ms;
        ui->rec_reset_fired = rec_used_for_scene ? 1u : 0u;
        if (!rec_used_for_scene) {
            s1_ui_hud(ui, "HOLD REC: RST...", now_ms);
        }
    } else if (ui->rec_held && (in->buttons & (1u << S1_BTN_REC))) {
        if (!ui->rec_reset_fired && (uint32_t)(now_ms - ui->rec_down_ms) >= S1_LONG_PRESS_MS) {
            ui->rec_reset_fired = 1u;
            if (scope >= 0) {
                s1_mixer_reset_channel(mix, (uint8_t)scope);
                if (ui->k_mode == S1_KMODE_VOC) voc_sync_notes(ui, mix, k_down, in->ext_keys_valid != 0u, ext_k_down);
                s1_ui_hudf(ui, now_ms, "CH%d RESET", (int)scope + 1);
            } else {
                for (uint8_t i = 0; i < S1_FX_COUNT; i++) {
                    s1_mixer_reset_fx(mix, -1, i);
                }
                mix->master_pan  = 0;
                mix->master_trim = 200u;
                mix->master_lim  = 0u;
                mix->master_mono = 0u;
                s1_mixer_reset_eq(&mix->master_eq);
                s1_mixer_reset_duck(&mix->duck);
                s1_mixer_reset_send(&mix->send);
                act->send_changed = 1u;
                s1_ui_hud(ui, "MASTER RESET", now_ms);
            }
        }
    } else if (ui->rec_held && !(in->buttons & (1u << S1_BTN_REC))) {
        ui->rec_held = 0u;
        if (!ui->rec_reset_fired) {
            s1_ui_hud(ui, "HOLD REC TO RST", now_ms);
        }
    }

    /* ---- Encoders ----
     *   PRESETS   = Master BPM (40..240, accelerated on fast turns)
     *   SELECT    = Active scope Level (CH N level or Master Trim)
     *   ALGORITHM = Active scope Pan / Master Balance
     *   K1..K4    = 4 parameters of focused FX (or Anti-FB when EDIT active) */
    if (in->enc[S1_ENC_PRESETS] != 0) {
        int d = (int)in->enc[S1_ENC_PRESETS];
        int step = (d >= 2 || d <= -2) ? (d * 2) : d;
        int nb = clamp_i((int)mix->bpm + step, (int)S1_BPM_MIN, (int)S1_BPM_MAX);
        mix->bpm = (uint16_t)nb;
        s1_ui_hudf(ui, now_ms, "BPM: %d", nb);
    }

    s1_kmode_t km = s1_ui_active_kmode(ui);
    int8_t vch = (mix->voc_ch >= 0 && mix->voc_ch < (int8_t)S1_MAX_CH) ? mix->voc_ch : scope;

    if (in->enc[S1_ENC_SELECT] != 0) {
        if (km == S1_KMODE_VOC && vch >= 0) {
            int v = clamp_i((int)mix->ch[vch].voc.mix + (int)in->enc[S1_ENC_SELECT] * 16, 0, 255);
            mix->ch[vch].voc.mix = (uint8_t)v;
            s1_ui_hudf(ui, now_ms, "VOC MIX %u%%", (unsigned)((v * 100 + 127) / 255));
        } else if (scope >= 0) {
            int v = clamp_i((int)mix->ch[scope].level + s1_fader_delta(in->enc[S1_ENC_SELECT]), 0, 255);
            mix->ch[scope].level = (uint8_t)v;
            s1_ui_hudf(ui, now_ms, "CH%d LVL %u%%", (int)scope + 1, (unsigned)((v * 100 + 100) / 200));
        } else {
            int v = clamp_i((int)mix->master_trim + s1_fader_delta(in->enc[S1_ENC_SELECT]), 0, 255);
            mix->master_trim = (uint8_t)v;
            s1_ui_hudf(ui, now_ms, "MST TRIM %u%%", (unsigned)((v * 100 + 100) / 200));
        }
    }

    if (in->enc[S1_ENC_ALGO] != 0) {
        if (scope >= 0) {
            mix->ch[scope].pan = pan_step_detent(mix->ch[scope].pan, in->enc[S1_ENC_ALGO]);
            char pbuf[12], msg[40];
            fmt_pan(mix->ch[scope].pan, pbuf, sizeof(pbuf));
            snprintf(msg, sizeof(msg), "CH%d PAN %s", (int)scope + 1, pbuf);
            s1_ui_hud(ui, msg, now_ms);
        } else {
            mix->master_pan = pan_step_detent(mix->master_pan, in->enc[S1_ENC_ALGO]);
            char pbuf[12], msg[40];
            fmt_pan(mix->master_pan, pbuf, sizeof(pbuf));
            snprintf(msg, sizeof(msg), "MST BAL %s", pbuf);
            s1_ui_hud(ui, msg, now_ms);
        }
    }

    /* K1..K4 -> 4-ch Mix Levels (ENV), focused FX params (FX), EDIT pages, or Vocoder (LFO) */
    const uint8_t k_enc[S1_FX_PARAMS] = { S1_ENC_K1, S1_ENC_K2, S1_ENC_K3, S1_ENC_K4 };
    for (uint8_t p = 0; p < S1_FX_PARAMS; p++) {
        int8_t d = in->enc[k_enc[p]];
        if (d == 0) continue;
        if (ui->env_held) ui->env_used_while_held = 1u;
        if (km == S1_KMODE_VOC && vch >= 0) {
            s1_voc_cfg_t *vc = &mix->ch[vch].voc;
            char msg[40];
            if (p == 0u) {
                vc->carrier = (uint8_t)wrap_i((int)vc->carrier + (int)d, (int)S1_VOC_CAR_COUNT);
                snprintf(msg, sizeof(msg), "VOC CAR: %s", s1_voc_carrier_name(vc->carrier));
            } else if (p == 1u) {
                vc->formant = (int8_t)clamp_i((int)vc->formant + (int)d, -3, 3);
                snprintf(msg, sizeof(msg), "VOC FMT: %+d", (int)vc->formant);
            } else if (p == 2u) {
                vc->release = (uint8_t)clamp_i((int)vc->release + (int)d * 16, 0, 255);
                snprintf(msg, sizeof(msg), "VOC REL: %u%%",
                         pct255((int)vc->release ));
            } else {
                vc->chord = (uint8_t)wrap_i((int)vc->chord + (int)d, (int)S1_VOC_CHD_COUNT);
                snprintf(msg, sizeof(msg), "VOC CHD: %s", s1_voc_chord_name(vc->chord));
            }
            voc_sync_notes(ui, mix, k_down, in->ext_keys_valid != 0u, ext_k_down);
            s1_ui_hud(ui, msg, now_ms);
        } else if (km == S1_KMODE_EQ) {
            char msg[40];
            s1_eq_cfg_t *eq = (scope >= 0) ? &mix->ch[scope].eq : &mix->master_eq;
            ui_edit_eq_knob(eq, p, d, scope, msg, sizeof(msg));
            s1_ui_hud(ui, msg, now_ms);
        } else if (km == S1_KMODE_EDIT) {
            char msg[40];
            if (scope < 0) {
                if (ui->edit_page == 0u) {
                    if (p == 0u) {
                        mix->song_root = (uint8_t)wrap_i((int)mix->song_root + (int)d, 12);
                        snprintf(msg, sizeof(msg), "SONG ROOT: %s", s1_voc_root_name(mix->song_root));
                    } else if (p == 1u) {
                        mix->song_scale = (uint8_t)wrap_i((int)mix->song_scale + (int)d, (int)S1_VOC_SCL_COUNT);
                        snprintf(msg, sizeof(msg), "SONG SCL: %s", s1_voc_scale_name(mix->song_scale));
                    } else if (p == 2u) {
                        mix->master_lim = (uint8_t)clamp_i((int)mix->master_lim + (int)d * 8, 0, 255);
                        snprintf(msg, sizeof(msg), "MST LIM: %u%%",
                                 pct255((int)mix->master_lim ));
                    } else {
                        mix->master_mono = mix->master_mono ? 0u : 1u;
                        snprintf(msg, sizeof(msg), "MST OUT: %s", mix->master_mono ? "MONO" : "ST");
                    }
                } else if (ui->edit_page == 1u) {
                    if (p == 0u) {
                        char sbuf[8];
                        mix->duck.src = (uint8_t)wrap_i((int)mix->duck.src + (int)d, (int)S1_DUCK_SRC_MAX + 1);
                        s1_duck_format_src(mix->duck.src, sbuf, sizeof(sbuf));
                        snprintf(msg, sizeof(msg), "DUCK SRC: %s", sbuf);
                    } else if (p == 1u) {
                        mix->duck.depth = (uint8_t)clamp_i((int)mix->duck.depth + (int)d * 8, 0, 255);
                        unsigned db = ((uint32_t)mix->duck.depth * 24u + 127u) / 255u;
                        snprintf(msg, sizeof(msg), db ? "DUCK DEP: -%udB" : "DUCK DEP: 0dB", db);
                    } else if (p == 2u) {
                        mix->duck.thresh = (uint8_t)clamp_i((int)mix->duck.thresh + (int)d * 8, 0, 255);
                        snprintf(msg, sizeof(msg), "DUCK THR: %u%%",
                                 pct255((int)mix->duck.thresh ));
                    } else {
                        mix->duck.rel = (uint8_t)clamp_i((int)mix->duck.rel + (int)d * 8, 0, 255);
                        char rbuf[10];
                        s1_duck_format_rel(mix->duck.rel, rbuf, sizeof(rbuf));
                        snprintf(msg, sizeof(msg), "DUCK REL: %s", rbuf);
                    }
                } else {
                    if (p == 0u) {
                        char dbuf[8];
                        mix->send.dst = (uint8_t)wrap_i((int)mix->send.dst + (int)d, (int)S1_SEND_DST_MAX + 1);
                        act->send_changed = 1u;
                        s1_send_format_dst(mix->send.dst, dbuf, sizeof(dbuf));
                        snprintf(msg, sizeof(msg), mix->send.dst ? "SEND DST: %s" : "SEND: OFF", dbuf);
                    } else if (p == 1u) {
                        mix->send.src = (uint8_t)wrap_i((int)mix->send.src + (int)d, (int)S1_SEND_SRC_COUNT);
                        snprintf(msg, sizeof(msg), "SEND SRC: %s", s1_send_src_name(mix->send.src));
                    } else if (p == 2u) {
                        mix->send.tap = mix->send.tap ? S1_SEND_TAP_PRE : S1_SEND_TAP_POST;
                        snprintf(msg, sizeof(msg), "SEND TAP: %s", s1_send_tap_name(mix->send.tap));
                    } else {
                        int v = clamp_i((int)mix->send.level + s1_fader_delta(d), 0, 255);
                        mix->send.level = (uint8_t)v;
                        snprintf(msg, sizeof(msg), "SEND LVL: %u%%", (unsigned)((v * 100 + 100) / 200));
                    }
                }
            } else if (ui->edit_page == 0u) {
                s1_voc_cfg_t *vc = &mix->ch[scope].voc;
                if (p == 0u) {
                    if (!vc->key_ovr) {
                        vc->root    = mix->song_root;
                        vc->scale   = mix->song_scale;
                        vc->key_ovr = 1u;
                    } else {
                        vc->key_ovr = 0u;
                    }
                    snprintf(msg, sizeof(msg), "CH%d KEY: %s", (int)scope + 1, vc->key_ovr ? "CH" : "GLB");
                } else if (p == 1u) {
                    if (!vc->key_ovr) {
                        vc->root    = mix->song_root;
                        vc->scale   = mix->song_scale;
                        vc->key_ovr = 1u;
                    }
                    vc->root = (uint8_t)wrap_i((int)vc->root + (int)d, 12);
                    snprintf(msg, sizeof(msg), "CH%d ROOT: %s", (int)scope + 1, s1_voc_root_name(vc->root));
                } else if (p == 2u) {
                    if (!vc->key_ovr) {
                        vc->root    = mix->song_root;
                        vc->scale   = mix->song_scale;
                        vc->key_ovr = 1u;
                    }
                    vc->scale = (uint8_t)wrap_i((int)vc->scale + (int)d, (int)S1_VOC_SCL_COUNT);
                    snprintf(msg, sizeof(msg), "CH%d SCL: %s", (int)scope + 1, s1_voc_scale_name(vc->scale));
                } else {
                    vc->octave = (int8_t)clamp_i((int)vc->octave + (int)d, -1, 1);
                    snprintf(msg, sizeof(msg), "CH%d RNG: %s", (int)scope + 1, s1_at_range_name(vc->octave));
                }
            } else {
                s1_ch_in_t *ic = &mix->ch[scope].in_cfg;
                if (p == 0u) {
                    ic->pre_db = (int8_t)clamp_i((int)ic->pre_db + (int)d, -12, 18);
                    snprintf(msg, sizeof(msg), "CH%d PRE: %+ddB", (int)scope + 1, (int)ic->pre_db);
                } else if (p == 1u) {
                    ic->in_mode = (uint8_t)wrap_i((int)ic->in_mode + (int)d, (int)S1_IN_MODE_COUNT);
                    snprintf(msg, sizeof(msg), "CH%d IN: %s", (int)scope + 1, s1_in_mode_name(ic->in_mode));
                } else if (p == 2u) {
                    ic->phase_inv = ic->phase_inv ? 0u : 1u;
                    snprintf(msg, sizeof(msg), "CH%d PHS: %s", (int)scope + 1, ic->phase_inv ? "INV" : "NRM");
                } else {
                    ic->low_cut = (uint8_t)wrap_i((int)ic->low_cut + (int)d, 4);
                    snprintf(msg, sizeof(msg), "CH%d LC: %s", (int)scope + 1, s1_low_cut_name(ic->low_cut));
                }
            }
            s1_ui_hud(ui, msg, now_ms);
        } else if (km == S1_KMODE_LEVELS) {
            int v = clamp_i((int)mix->ch[p].level + s1_fader_delta(d), 0, 255);
            mix->ch[p].level = (uint8_t)v;
            s1_ui_hudf(ui, now_ms, "CH%u LVL %u%%", (unsigned)(p + 1u), (unsigned)((v * 100 + 100) / 200));
        } else {
            if (scope < 0 && fx_is_ch_only(ui->focused_fx)) ui->focused_fx = S1_FX_LPF;
            s1_fx_slot_t *arr = s1_mixer_bus_fx(mix, scope);
            if (!arr) continue;
            bool discrete = (p == 1u && (ui->focused_fx == S1_FX_GATE || ui->focused_fx == S1_FX_TREM ||
                                         ui->focused_fx == S1_FX_KILL || ui->focused_fx == S1_FX_ECHO ||
                                         ui->focused_fx == S1_FX_STUT || ui->focused_fx == S1_FX_CHOIR));
            int delta = discrete ? ((int)d * 32) : s1_fader_delta(d);
            int v = clamp_i((int)arr[ui->focused_fx].p[p] + delta, 0, 255);
            arr[ui->focused_fx].p[p] = (uint8_t)v;
            char vbuf[16], msg[40];
            s1_fx_format_param(ui->focused_fx, p, (uint8_t)v, vbuf, sizeof(vbuf));
            if (scope >= 0) {
                snprintf(msg, sizeof(msg), "CH%d %s %s:%s",
                         (int)scope + 1, s1_fx_tag(ui->focused_fx), s1_fx_param_name(ui->focused_fx, p), vbuf);
            } else {
                snprintf(msg, sizeof(msg), "MST %s %s:%s",
                         s1_fx_tag(ui->focused_fx), s1_fx_param_name(ui->focused_fx, p), vbuf);
            }
            s1_ui_hud(ui, msg, now_ms);
        }
    }

    int8_t  final_scope = s1_ui_active_scope(ui);
    s1_kmode_t final_km = s1_ui_active_kmode(ui);
    mix->tuner_ch = (ui->screen == S1_SCR_MIXER &&
                     final_km == S1_KMODE_FX &&
                     ui->focused_fx == S1_FX_TUNE &&
                     final_scope >= 0)
                        ? final_scope
                        : -1;
    s1_midi_ctrl_arp_flush_triggers(&ui->midi, now_ms, mix->bpm, &act->midi_out);
}

static void set_ch_mute_pad_leds(const s1_mixer_t *mix, s1_leds_t *leds) {
    for (uint8_t ch = 0u; ch < S1_MAX_CH; ch++) {
        if (mix->ch[ch].mute) {
            leds->pad_rgb[12u + ch][0] = 112u; leds->pad_rgb[12u + ch][1] = 48u; leds->pad_rgb[12u + ch][2] = 4u;
        } else if (mix->ch[ch].active) {
            leds->pad_rgb[12u + ch][0] = 28u; leds->pad_rgb[12u + ch][1] = 12u; leds->pad_rgb[12u + ch][2] = 2u;
        } else {
            leds->pad_rgb[12u + ch][0] = 10u; leds->pad_rgb[12u + ch][1] = 4u; leds->pad_rgb[12u + ch][2] = 1u;
        }
    }
}

static void set_seq_top_pad_leds(const s1_ui_t *ui, const s1_mixer_t *mix, s1_leds_t *leds) {
    uint8_t ap = ui->midi.active_port & 3u;
    const s1_midi_port_t *mp = &ui->midi.port[ap];
    for (uint8_t p = 0u; p < S1_MIDI_PORTS; p++) {
        if (p == ap) {
            leds->pad_rgb[p][0] = 16u; leds->pad_rgb[p][1] = 104u; leds->pad_rgb[p][2] = 112u;
        } else if (ui->midi.target_mask & (1u << p)) {
            leds->pad_rgb[p][0] = 84u; leds->pad_rgb[p][1] = 28u; leds->pad_rgb[p][2] = 112u;
        } else if (ui->midi_conn_mask & (1u << p)) {
            leds->pad_rgb[p][0] = 4u; leds->pad_rgb[p][1] = 20u; leds->pad_rgb[p][2] = 22u;
        } else {
            leds->pad_rgb[p][0] = 0u; leds->pad_rgb[p][1] = 0u; leds->pad_rgb[p][2] = 0u;
        }
    }
    if (mp->hold_on) {
        leds->pad_rgb[4][0] = 16u; leds->pad_rgb[4][1] = 112u; leds->pad_rgb[4][2] = 40u;
    } else {
        leds->pad_rgb[4][0] = 3u; leds->pad_rgb[4][1] = 14u; leds->pad_rgb[4][2] = 6u;
    }
    if (ui->midi.layer_all) {
        leds->pad_rgb[5][0] = 96u; leds->pad_rgb[5][1] = 24u; leds->pad_rgb[5][2] = 112u;
    } else {
        leds->pad_rgb[5][0] = 10u; leds->pad_rgb[5][1] = 4u; leds->pad_rgb[5][2] = 12u;
    }
    if (mix->bpm_running) {
        if ((mix->beat_phase >> 22) == 0u) {
            leds->pad_rgb[6][0] = 48u; leds->pad_rgb[6][1] = 120u; leds->pad_rgb[6][2] = 24u;
        } else {
            leds->pad_rgb[6][0] = 12u; leds->pad_rgb[6][1] = 64u; leds->pad_rgb[6][2] = 16u;
        }
    } else {
        leds->pad_rgb[6][0] = 4u; leds->pad_rgb[6][1] = 16u; leds->pad_rgb[6][2] = 4u;
    }
    if (ui->prev_pads & (1u << 7)) {
        leds->pad_rgb[7][0] = 120u; leds->pad_rgb[7][1] = 12u; leds->pad_rgb[7][2] = 12u;
    } else {
        leds->pad_rgb[7][0] = 24u; leds->pad_rgb[7][1] = 4u; leds->pad_rgb[7][2] = 4u;
    }
}

void s1_ui_compute_leds(const s1_ui_t *ui, const s1_mixer_t *mix, uint32_t now_ms, s1_leds_t *leds) {
    if (!ui || !mix || !leds) return;
    memset(leds, 0, sizeof(*leds));

    int8_t scope = s1_ui_active_scope(ui);

    if (ui->screen == S1_SCR_MIDI) {
        leds->ext_btn[S1_EXT_BTN_KNOB_BANK] = (ui->midi.bank != 0u) ? 2u : 1u;
        uint8_t mcnt = 0u;
        for (uint8_t p = 0u; p < S1_MIDI_PORTS; p++) {
            if (ui->midi_conn_mask & (1u << p)) mcnt++;
        }
        uint8_t dir_lvl = (ui->midi.edit_open || ui->midi_conn_mask == 0u || mcnt >= 2u) ? 2u : 1u;
        leds->ext_btn[S1_EXT_BTN_PREV] = dir_lvl;
        leds->ext_btn[S1_EXT_BTN_NEXT] = dir_lvl;
    } else {
        leds->ext_btn[S1_EXT_BTN_KNOB_BANK] = (ui->screen == S1_SCR_MIXER && s1_ui_active_kmode(ui) == S1_KMODE_EQ) ? 2u : 1u;
        leds->ext_btn[S1_EXT_BTN_PREV]      = (ui->screen == S1_SCR_MIXER && ui->k_mode != S1_KMODE_EDIT && ui->pad_fx_page == 0u) ? 2u : 1u;
        leds->ext_btn[S1_EXT_BTN_NEXT]      = (ui->screen == S1_SCR_MIXER && ui->k_mode != S1_KMODE_EDIT && ui->pad_fx_page != 0u) ? 2u : 1u;
    }
    leds->ext_btn[S1_EXT_BTN_FADER_BANK] = (ui->fader_bank != 0u) ? 2u : 1u;

    /* Screen indicator buttons */
    leds->btn[S1_BTN_HOME] = (ui->screen == S1_SCR_MIXER) ? 2u : 1u;
    if (ui->screen == S1_SCR_GLO) {
        leds->btn[S1_BTN_GLO] = 2u;
    } else if (ui->screen == S1_SCR_USB_TECH) {
        leds->btn[S1_BTN_GLO] = ((now_ms % 600u) < 350u) ? 2u : 1u;
    } else {
        leds->btn[S1_BTN_GLO] = 1u;
    }

    /* SEQ = MIDI Control screen toggle (0=no MIDI devs on FM-1, 1=ready/TRS-out, 2=active);
     * ARP = Tap Tempo / Hold Clock Start-Stop (pulses on beat while running) */
    if (ui->screen == S1_SCR_MIDI || ui->seq_held) {
        leds->btn[S1_BTN_SEQ] = 2u;
    } else {
        leds->btn[S1_BTN_SEQ] = (ui->midi_conn_mask != 0u || S1_CAP_TRS_MIDI_OUT != 0u) ? 1u : 0u;
    }
    if (mix->bpm_running) {
        leds->btn[S1_BTN_ARP] = ((mix->beat_phase >> 22) == 0u) ? 2u : 1u;
    } else {
        leds->btn[S1_BTN_ARP] = 1u;
    }
    leds->btn[S1_BTN_SAVE] = ui->save_dirty ? 2u : 1u;

    if (ui->screen == S1_SCR_MIDI) {
        uint8_t ap = ui->midi.active_port & 3u;
        const s1_midi_port_t *mp = &ui->midi.port[ap];
        if (mp->cfg.arp_mode != S1_MIDI_ARP_OFF) {
            leds->btn[S1_BTN_ARP] = (mp->arp_playing_note != 0xFFu) ? 2u : 1u;
        } else {
            leds->btn[S1_BTN_ARP] = 1u;
        }
        leds->btn[S1_BTN_OCT_M] = (mp->cfg.oct < 0) ? 2u : 1u;
        leds->btn[S1_BTN_OCT_P] = (mp->cfg.oct > 0) ? 2u : 1u;
        leds->btn[S1_BTN_ENV]   = (mp->cfg.chord_mode != S1_MIDI_CHD_OFF) ? 2u : 1u;
        leds->btn[S1_BTN_EDIT]  = ui->midi.edit_open ? 2u : 1u;
        leds->btn[S1_BTN_FX]    = !ui->midi.edit_open ? 2u : 1u;
        leds->btn[S1_BTN_LFO]   = mix->bpm_running ? (((mix->beat_phase >> 22) == 0u) ? 2u : 1u) : 1u;
        leds->btn[S1_BTN_PLAY]  = 0u;
        leds->play_green        = mp->hold_on ? 2u : 1u;
        leds->btn[S1_BTN_SEL]   = ui->midi.layer_all ? 2u : 1u;
        leds->btn[S1_BTN_REC]   = (ui->rec_held && !ui->rec_reset_fired) ? 2u : 1u;

        uint32_t act_k = s1_midi_ctrl_active_key_mask(&ui->midi, ui->prev_keys,
                                                      mix->song_root, mix->song_scale);
        if (mp->cfg.key_mode == S1_MIDI_KEY_SCL) {
            for (uint8_t p = 0u; p < S1_MAX_CH; p++) {
                uint8_t k = s1_ch_black_keys[p];
                if (ui->midi.target_mask & (1u << p))      leds->key[k] = 2u;
                else if (ui->midi_conn_mask & (1u << p))   leds->key[k] = 1u;
                else                                       leds->key[k] = 0u;
            }
            leds->key[S1_VOC_HOLD_KEY] = mp->hold_on ? 2u : 1u;
            s1_voc_cfg_t tmp_v;
            s1_voc_cfg_default(&tmp_v);
            tmp_v.root  = mix->song_root;
            tmp_v.scale = mix->song_scale;
            for (uint8_t w = 0u; w < S1_VOC_WHITE_KEYS; w++) {
                uint8_t k = s1_voc_white_keys[w];
                if (act_k & (1u << k))              leds->key[k] = 2u;
                else if (s1_voc_is_root_wkey(&tmp_v, w)) leds->key[k] = 1u;
                else                                leds->key[k] = 0u;
            }
        } else if (mp->cfg.key_mode == S1_MIDI_KEY_SNP) {
            uint8_t root_pc = (uint8_t)(mix->song_root % 12u);
            for (uint8_t k = 0u; k < S1_KEY_COUNT; k++) {
                uint8_t pc = (uint8_t)((53u + k) % 12u);
                if (act_k & (1u << k))  leds->key[k] = 2u;
                else if (pc == root_pc) leds->key[k] = 1u;
                else                    leds->key[k] = 0u;
            }
        } else {
            leds->key[7]  = 1u; /* C4 landmark */
            leds->key[19] = 1u; /* C5 landmark */
            for (uint8_t k = 0u; k < S1_KEY_COUNT; k++) {
                if (act_k & (1u << k)) leds->key[k] = 2u;
            }
        }
        /* RGB Pads on SEQ screen: P1..P4 (0..3), Hold (4), Layer All (5), Clock (6), Panic (7),
         * CC Banks 1..4 (8..11), CH1..4 Mute (12..15) */
        set_seq_top_pad_leds(ui, mix, leds);
        for (uint8_t b = 0u; b < S1_MIDI_BANK_COUNT; b++) {
            if (ui->midi.bank == b) {
                leds->pad_rgb[8u + b][0] = 16u; leds->pad_rgb[8u + b][1] = 56u; leds->pad_rgb[8u + b][2] = 112u;
            } else {
                leds->pad_rgb[8u + b][0] = 4u; leds->pad_rgb[8u + b][1] = 14u; leds->pad_rgb[8u + b][2] = 28u;
            }
        }
        set_ch_mute_pad_leds(mix, leds);
        return;
    }

    if (ui->screen == S1_SCR_GLO) {
        leds->btn[S1_BTN_OCT_M] = 1u;
        leds->btn[S1_BTN_OCT_P] = 1u;
    } else if (ui->k_mode == S1_KMODE_VOC) {
        int8_t vch = (mix->voc_ch >= 0 && mix->voc_ch < (int8_t)S1_MAX_CH) ? mix->voc_ch : scope;
        int8_t oct = (vch >= 0) ? mix->ch[vch].voc.octave : 0;
        leds->btn[S1_BTN_OCT_M] = (oct < 0) ? 2u : 1u;
        leds->btn[S1_BTN_OCT_P] = (oct > 0) ? 2u : 1u;
    } else {
        bool sc_byp = (scope >= 0) ? (mix->ch[scope].fx_bypass != 0u) : (mix->master_fx_bypass != 0u);
        leds->btn[S1_BTN_OCT_M] = sc_byp ? 2u : 1u;
        bool fading = (mix->master_fade_q20 > 0 && mix->master_fade_q20 < (1 << 20));
        if (fading) {
            leds->btn[S1_BTN_OCT_P] = ((now_ms % 400u) < 200u) ? 2u : 1u;
        } else {
            leds->btn[S1_BTN_OCT_P] = (mix->master_fade_out || mix->master_fade_q20 == 0) ? 2u : 1u;
        }
    }

    /* K1..K4 mode indicator buttons (ENV = Levels, FX = Focused FX, EDIT = Song/Ch setup, LFO = Vocoder) */
    s1_kmode_t km = s1_ui_active_kmode(ui);
    leds->btn[S1_BTN_ENV]  = (km == S1_KMODE_LEVELS) ? 2u : 1u;
    leds->btn[S1_BTN_FX]   = (km == S1_KMODE_FX)     ? 2u : 1u;
    leds->btn[S1_BTN_EDIT] = (km == S1_KMODE_EDIT)   ? 2u : 1u;
    leds->btn[S1_BTN_LFO]  = (ui->k_mode == S1_KMODE_VOC) ? 2u : 1u;

    /* Mute (PLAY: green=active, red=muted) and Solo (SEL) reflect active scope */
    bool scope_muted = (scope >= 0)
                           ? (mix->ch[scope].mute != 0u)
                           : (mix->master_mute != 0u || !mix->dac_enabled);
    if (scope_muted) {
        leds->btn[S1_BTN_PLAY] = 2u; /* red LED */
        leds->play_green       = 0u;
    } else {
        leds->btn[S1_BTN_PLAY] = 0u;
        leds->play_green       = 2u; /* green LED */
    }

    bool solo_lit = false;
    if (scope >= 0) {
        solo_lit = (mix->ch[scope].solo != 0u);
    } else {
        for (uint8_t ch = 0; ch < S1_MAX_CH; ch++) {
            if (mix->ch[ch].solo) solo_lit = true;
        }
    }
    leds->btn[S1_BTN_SEL] = solo_lit ? 2u : 1u;
    leds->btn[S1_BTN_REC] = (ui->rec_held && !ui->rec_reset_fired) ? 2u : 1u;

    /* First 4 Black Keys = Inputs CH1..CH4:
     * - unplugged: 0 (no glow)
     * - plugged in idle: 1 (faint glow)
     * - active scope (held or tap-selected): 2 (full bright glow) */
    for (uint8_t ch = 0; ch < S1_MAX_CH; ch++) {
        uint8_t k = s1_ch_black_keys[ch];
        if (scope == (int8_t)ch) {
            leds->key[k] = 2u;
        } else if (mix->ch[ch].active) {
            leds->key[k] = 1u;
        } else {
            leds->key[k] = 0u;
        }
    }

    if (ui->k_mode == S1_KMODE_VOC) {
        /* Vocoder Keyboard: rightmost black key = HOLD (1 dim / 2 latched);
         * FM-1 16 white keys = root hints (1 dim) + playing notes/chords (2 bright).
         * SMK-37 RGB pads keep Pad 5 = Vocoder HOLD, 9..12 = Blue CH select, 13..16 = Orange CH mute. */
        leds->key[S1_VOC_HOLD_KEY] = ui->voc_hold ? 2u : 1u;
        uint16_t held_w = extract_wkey_mask(ui->prev_keys);
        uint16_t act_w  = ui->voc_hold ? (ui->voc_latch_wmask | held_w) : held_w;
        uint8_t vch = (mix->voc_ch >= 0 && mix->voc_ch < (int8_t)S1_MAX_CH)
                          ? (uint8_t)mix->voc_ch : 0u;
        s1_voc_cfg_t eff_v = s1_mixer_eff_voc(mix, vch);
        for (uint8_t w = 0u; w < S1_VOC_WHITE_KEYS; w++) {
            uint8_t k = s1_voc_white_keys[w];
            if (act_w & (uint16_t)(1u << w)) {
                leds->key[k] = 2u;
            } else if (s1_voc_is_root_wkey(&eff_v, w)) {
                leds->key[k] = 1u;
            } else {
                leds->key[k] = 0u;
            }
        }
        if (ui->voc_hold) {
            leds->pad_rgb[4][0] = 16u; leds->pad_rgb[4][1] = 112u; leds->pad_rgb[4][2] = 40u;
        } else {
            leds->pad_rgb[4][0] = 3u; leds->pad_rgb[4][1] = 14u; leds->pad_rgb[4][2] = 6u;
        }
        for (uint8_t ch = 0u; ch < S1_MAX_CH; ch++) {
            if (vch == ch) {
                leds->pad_rgb[8u + ch][0] = 16u; leds->pad_rgb[8u + ch][1] = 56u; leds->pad_rgb[8u + ch][2] = 112u;
            } else if (mix->ch[ch].active) {
                leds->pad_rgb[8u + ch][0] = 4u; leds->pad_rgb[8u + ch][1] = 14u; leds->pad_rgb[8u + ch][2] = 36u;
            }
        }
        set_ch_mute_pad_leds(mix, leds);
    } else {
        /* All 16 White Keys = FX status & K1..K4 focus on active scope (selected/held CH or Master):
         * - enabled (p[0] > 0) & focused in FX mode: pulse 2 <-> 1 (400 ms bright, 200 ms dim)
         * - enabled (p[0] > 0) & unfocused: solid 2 (full bright)
         * - disabled (0%) & focused in FX mode: blink 1 <-> 0 (300 ms dim, 300 ms off)
         * - off otherwise: 0 */
        uint16_t active_fx = s1_mixer_bus_fx_mask(mix, scope);
        uint8_t eff_focus = (scope < 0 && fx_is_ch_only(ui->focused_fx))
                                ? (uint8_t)S1_FX_LPF : ui->focused_fx;
        uint32_t phase = now_ms % 600u;
        for (uint8_t fx = 0; fx < S1_FX_COUNT; fx++) {
            uint8_t k = s1_fx_white_keys[fx];
            if (scope < 0 && fx_is_ch_only(fx)) {
                leds->key[k] = 0u;
            } else if (km == S1_KMODE_FX && fx == eff_focus) {
                if (active_fx & S1_FX_BIT(fx)) {
                    leds->key[k] = (phase < 400u) ? 2u : 1u;
                } else {
                    leds->key[k] = (phase < 300u) ? 1u : 0u;
                }
            } else if (active_fx & S1_FX_BIT(fx)) {
                leds->key[k] = 2u;
            } else {
                leds->key[k] = 0u;
            }
        }

        /* Top pad row (0..7): Green for FX 1..8 (page 0), Teal for FX 9..16 (page 1) */
        static const uint8_t k_fx_pad_pal[2][5][3] = {
            /* Page 0 (FX 1..8): Green */
            {
                { 16u, 112u, 28u }, /* [0] active / focused-bright */
                { 44u,  80u, 48u }, /* [1] focused-active-dim */
                {  8u,  44u, 14u }, /* [2] focused-inactive-bright */
                {  2u,  10u,  4u }, /* [3] focused-inactive-dim */
                {  2u,  12u,  4u }, /* [4] inactive-idle */
            },
            /* Page 1 (FX 9..16): Teal */
            {
                {  8u, 100u, 104u }, /* [0] active / focused-bright */
                { 36u,  76u,  84u }, /* [1] focused-active-dim */
                {  4u,  40u,  44u }, /* [2] focused-inactive-bright */
                {  1u,  10u,  11u }, /* [3] focused-inactive-dim */
                {  1u,  12u,  14u }, /* [4] inactive-idle */
            },
        };
        uint8_t page_idx = (ui->pad_fx_page != 0u) ? 1u : 0u;
        uint8_t fx_base  = (page_idx != 0u) ? 8u : 0u;
        if (ui->seq_held) {
            set_seq_top_pad_leds(ui, mix, leds);
        } else {
            for (uint8_t p = 0u; p < 8u; p++) {
                uint8_t fx = (uint8_t)(fx_base + p);
                if (scope < 0 && fx_is_ch_only(fx)) {
                    /* Channel-only FX are inactive on Master scope -> dark */
                    continue;
                }
                uint8_t st = 4u;
                if (km == S1_KMODE_FX && fx == eff_focus) {
                    if (active_fx & S1_FX_BIT(fx)) {
                        st = (phase < 400u) ? 0u : 1u;
                    } else {
                        st = (phase < 300u) ? 2u : 3u;
                    }
                } else if (active_fx & S1_FX_BIT(fx)) {
                    st = 0u;
                }
                leds->pad_rgb[p][0] = k_fx_pad_pal[page_idx][st][0];
                leds->pad_rgb[p][1] = k_fx_pad_pal[page_idx][st][1];
                leds->pad_rgb[p][2] = k_fx_pad_pal[page_idx][st][2];
            }
        }

        /* Bottom row left (8..11): PATCH held -> Magenta/Violet Scenes 1..2 on pads 8..9; else Blue CH1..4 */
        if (ui->home_held) {
            for (uint8_t s = 0u; s < S1_SCENE_COUNT; s++) {
                if (ui->active_scene == (int8_t)s && s1_scene_matches(&ui->scenes[s], mix)) {
                    leds->pad_rgb[8u + s][0] = 112u; leds->pad_rgb[8u + s][1] = 24u; leds->pad_rgb[8u + s][2] = 112u;
                } else if (ui->scenes[s].valid) {
                    leds->pad_rgb[8u + s][0] = 44u; leds->pad_rgb[8u + s][1] = 24u; leds->pad_rgb[8u + s][2] = 96u;
                } else {
                    leds->pad_rgb[8u + s][0] = 10u; leds->pad_rgb[8u + s][1] = 4u; leds->pad_rgb[8u + s][2] = 20u;
                }
            }
        } else {
            for (uint8_t ch = 0u; ch < S1_MAX_CH; ch++) {
                if (scope == (int8_t)ch) {
                    leds->pad_rgb[8u + ch][0] = 16u; leds->pad_rgb[8u + ch][1] = 56u; leds->pad_rgb[8u + ch][2] = 112u;
                } else if (mix->ch[ch].active) {
                    leds->pad_rgb[8u + ch][0] = 4u; leds->pad_rgb[8u + ch][1] = 16u; leds->pad_rgb[8u + ch][2] = 44u;
                } else {
                    leds->pad_rgb[8u + ch][0] = 2u; leds->pad_rgb[8u + ch][1] = 6u; leds->pad_rgb[8u + ch][2] = 18u;
                }
            }
        }
        set_ch_mute_pad_leds(mix, leds);

        /* Black keys 5..8 = Direct CH1..CH4 Mute toggles (2=muted, 1=active unmuted, 0=unplugged) */
        for (uint8_t ch = 0u; ch < S1_MAX_CH; ch++) {
            uint8_t k = s1_mute_black_keys[ch];
            if (mix->ch[ch].mute) {
                leds->key[k] = 2u;
            } else if (mix->ch[ch].active) {
                leds->key[k] = 1u;
            } else {
                leds->key[k] = 0u;
            }
        }

        /* Black keys 9..10 = Quick Mix/FX Scenes (0=empty, 1=stored/modified, 2=active match) */
        for (uint8_t s = 0u; s < S1_SCENE_COUNT; s++) {
            uint8_t k = s1_scene_black_keys[s];
            if (!ui->scenes[s].valid) {
                leds->key[k] = 0u;
            } else if (ui->active_scene == (int8_t)s && s1_scene_matches(&ui->scenes[s], mix)) {
                leds->key[k] = 2u;
            } else {
                leds->key[k] = 1u;
            }
        }

        /* Black key 11 (F#5) = Direct 3-Band EQ (mirrors FX white-key LED states) */
        {
            bool sc_eq_on = eq_is_active((scope >= 0) ? &mix->ch[scope].eq : &mix->master_eq);
            if (km == S1_KMODE_EQ) {
                leds->key[S1_EQ_BLACK_KEY] = sc_eq_on
                    ? ((phase < 400u) ? 2u : 1u)
                    : ((phase < 300u) ? 1u : 0u);
            } else {
                leds->key[S1_EQ_BLACK_KEY] = sc_eq_on ? 2u : 0u;
            }
        }
    }
}

static void draw_meter_hold(uint16_t *fb, int x, int y, int w, int h, uint16_t hold_val) {
    if (hold_val <= 512u || w < 4 || h <= 0) return;
    uint32_t v = hold_val;
    uint32_t lifted = (v < 8192u) ? (v * 2u) : (16384u + ((v - 8192u) * 2u) / 3u);
    if (lifted > 32767u) lifted = 32767u;
    int px = (int)((lifted * (uint32_t)w) / 32767u);
    if (px < 2) px = 2;
    if (px > w) px = w;
    uint16_t col = (v >= 28000u) ? s1_rgb(255, 84, 84) : s1_rgb(255, 255, 255);
    s1_fill(fb, x + px - 2, y, 2, h, col);
}

static void draw_inline_meters(uint16_t *fb, int mx, int my, int mw,
                               uint16_t pl, uint16_t hl, uint16_t pr, uint16_t hr,
                               uint16_t m_bg) {
    if (mw < 16) return;
    s1_meter(fb, mx, my, mw, 4, pl, m_bg);
    draw_meter_hold(fb, mx, my, mw, 4, hl);
    s1_meter(fb, mx, my + 5, mw, 4, pr, m_bg);
    draw_meter_hold(fb, mx, my + 5, mw, 4, hr);
}

static uint16_t fx_amt_color(uint8_t amt) {
    int g, b;
    if (amt <= 102u) {
        g = 242 - (34 * (int)amt) / 102;
        b = 152 - (88 * (int)amt) / 102;
    } else if (amt <= 191u) {
        int t = (int)amt - 102;
        g = 208 - (72 * t) / 89;
        b = 64 - (24 * t) / 89;
    } else {
        int t = (int)amt - 191;
        g = 136 - (60 * t) / 64;
        b = 40 + (36 * t) / 64;
    }
    return s1_rgb(255u, (uint8_t)g, (uint8_t)b);
}

/* Draw the subtle 16-FX status row (2-letter tags aligned across all channels & Master).
 * Enabled FX (p[0] > 0) shift across a warm thermal gradient by AMT/SND/MIX
 * (muted amber when bypassed); disabled FX stay faded (white + underline if focused). */
static void render_fx_tag_row(uint16_t *fb, int y, const s1_fx_slot_t *slots, bool bus_active,
                              bool is_focused_bus, uint8_t focused_fx, bool hide_fx_focus,
                              bool is_master, bool fx_bypass) {
    uint16_t c_byp     = s1_rgb(156, 126, 68);
    uint16_t c_off     = bus_active ? s1_rgb(108, 126, 138) : s1_rgb(48, 58, 66);
    uint16_t c_na      = s1_rgb(48, 58, 66);
    uint16_t c_foc_off = s1_rgb(255, 255, 255);

    for (uint8_t fx = 0; fx < S1_FX_COUNT; fx++) {
        int tx = 9 + (int)fx * 14;
        if (is_master && fx_is_ch_only(fx)) {
            s1_text(fb, tx, y, s1_fx_tag(fx), c_na, 1);
            continue;
        }
        uint8_t amt = (bus_active && slots) ? slots[fx].p[0] : 0u;
        bool on  = (amt > 0u);
        uint16_t c_on = fx_bypass ? c_byp : fx_amt_color(amt);
        bool foc = is_focused_bus && !hide_fx_focus && (focused_fx == fx);
        s1_text(fb, tx, y, s1_fx_tag(fx), on ? c_on : (foc ? c_foc_off : c_off), 1);
        if (foc) {
            s1_fill(fb, tx, y + 8, 11, 1, on ? c_on : c_foc_off);
        }
    }
}

/* Top status bar connectivity icons + BPM + active channel count */
static void render_top_status_bar(const s1_ui_t *ui, uint16_t *fb, const s1_mixer_t *mix,
                                  const s1_sched_t *sched, const s1_sys_status_t *sys,
                                  uint32_t now_ms) {
    if (!s1_fb_band_intersects(0, 23)) return;
    uint16_t bar_bg    = s1_rgb(8, 12, 16);
    uint16_t bar_line  = s1_rgb(72, 130, 140);
    uint16_t fg        = s1_rgb(255, 255, 255);
    uint16_t dim       = s1_rgb(176, 198, 210);
    uint16_t col_off   = s1_rgb(118, 134, 146);
    uint16_t col_green = s1_rgb(80, 255, 152);
    uint16_t col_acc   = s1_rgb(56, 255, 196);
    uint16_t col_cyan  = s1_rgb(96, 232, 255);
    uint16_t col_blue  = s1_rgb(112, 180, 255);
    uint16_t col_amber = s1_rgb(255, 208, 64);
    uint16_t col_red   = s1_rgb(255, 84, 84);

    s1_fill(fb, 0, 0, S1_FB_W, 22, bar_bg);
    s1_fill(fb, 0, 22, S1_FB_W, 1, bar_line);

    /* Brand */
    s1_text(fb, 4, 7, "SUM", fg, 1);
    s1_text(fb, 22, 7, "-1", col_amber, 1);
    if (ui->save_dirty) {
        s1_fill(fb, 34, 5, 3, 3, col_amber);
    }

    /* Active scope pill (MID, MST, or CH1..4) */
    {
        int8_t scope = s1_ui_active_scope(ui);
        char sc_buf[4] = { 'C', 'H', (char)('1' + scope), '\0' };
        uint16_t sc_bg = (ui->screen == S1_SCR_MIDI) ? col_cyan :
                         (scope >= 0) ? col_amber : col_acc;
        const char *sc_txt = (ui->screen == S1_SCR_MIDI) ? "MID" :
                             (scope >= 0) ? sc_buf : "MST";
        s1_fill(fb, 38, 4, 24, 13, sc_bg);
        s1_text(fb, 41, 7, sc_txt, s1_rgb(0, 0, 0), 1);
    }

    /* Compact BPM badge (x=66..104) */
    {
        char bbuf[10];
        snprintf(bbuf, sizeof(bbuf), "%3uB", (unsigned)mix->bpm);
        uint16_t bc = mix->bpm_running ? col_green : dim;
        s1_text(fb, 66, 7, bbuf, bc, 1);
        if (mix->bpm_running && (mix->beat_phase >> 22) == 0u) {
            s1_fill(fb, 92, 8, 4, 4, col_amber);
        }
    }

    /* 1. USB icon (2x: x=112..125, y=4..17) */
    if (sys->usb_in_host) {
        static const uint8_t k_usb_host[7] = { 0x08u, 0x1Cu, 0x2Au, 0x08u, 0x1Cu, 0x1Cu, 0x08u };
        uint16_t uc = (sched->n > 0u) ? col_green : col_amber;
        s1_icon_2x(fb, 112, 4, k_usb_host, 7, 7, uc);
    } else {
        static const uint8_t k_usb_dev[7] = { 0x08u, 0x1Cu, 0x08u, 0x2Au, 0x2Au, 0x1Cu, 0x08u };
        uint16_t uc = sys->usb_dev_conn ? col_cyan : col_blue;
        s1_icon_2x(fb, 112, 4, k_usb_dev, 7, 7, uc);
    }

    /* 2. Wi-Fi icon (2x: x=132..145, y=6..15) */
    if (sys->wifi_mode == S1_WIFI_SOFTAP) {
        static const uint8_t k_softap[5] = { 0x22u, 0x49u, 0x5Du, 0x49u, 0x22u };
        s1_icon_2x(fb, 132, 6, k_softap, 7, 5, col_amber);
        if (sys->wifi_clients > 0u) {
            s1_fill(fb, 138, 10, 2, 2, s1_rgb(255, 240, 180));
        }
    } else {
        static const uint8_t k_wifi_outer[2] = { 0x3Eu, 0x41u };
        static const uint8_t k_wifi_mid[1]   = { 0x1Cu };
        static const uint8_t k_wifi_dot[1]   = { 0x08u };
        uint16_t c_out, c_mid, c_dot;
        if (sys->wifi_mode == S1_WIFI_OFF || sys->wifi_link == S1_WST_OFF) {
            c_out = c_mid = c_dot = col_off;
        } else if (sys->wifi_link == S1_WST_CONNECTED) {
            c_out = c_mid = c_dot = col_green;
        } else if (sys->wifi_link == S1_WST_JOINING) {
            uint32_t phase = (now_ms / 250u) % 3u;
            c_out = (phase == 2u) ? col_amber : col_off;
            c_mid = (phase >= 1u) ? col_amber : col_off;
            c_dot = col_amber;
        } else {
            c_out = c_mid = c_dot = col_red;
            s1_fill(fb, 144, 4,  2, 8, s1_rgb(255, 220, 120));
            s1_fill(fb, 144, 14, 2, 2, s1_rgb(255, 220, 120));
        }
        s1_icon_2x(fb, 132, 6,  k_wifi_outer, 7, 2, c_out);
        s1_icon_2x(fb, 132, 10, k_wifi_mid,   7, 1, c_mid);
        s1_icon_2x(fb, 132, 14, k_wifi_dot,   7, 1, c_dot);
    }

    /* 3. Bluetooth icon (2x: x=153..162, y=4..17) */
    {
        static const uint8_t k_bt[7] = { 0x04u, 0x06u, 0x15u, 0x0Eu, 0x15u, 0x06u, 0x04u };
        uint16_t bc = !sys->ble_enabled ? col_off :
                      sys->ble_connected ? col_cyan :
                      (sys->ble_cen_phase == S1_BLEC_SCANNING ||
                       sys->ble_cen_phase == S1_BLEC_CONNECTING ||
                       sys->ble_cen_phase == S1_BLEC_PAIRING) ? col_amber : col_blue;
        s1_icon_2x(fb, 153, 4, k_bt, 5, 7, bc);
    }

    /* 4. Battery indicator (x=172..191, y=5..16) */
    {
        uint8_t pct = (sys->battery_pct > 100u) ? 100u : sys->battery_pct;
        bool on_usb = (sys->usb_vbus != 0u);
        bool low_crit = (!on_usb && pct < 15u);
        uint16_t frame_col = on_usb   ? s1_rgb(135, 225, 250) :
                             low_crit ? col_red : s1_rgb(220, 236, 242);
        uint16_t fill_col  = (pct >= 50u) ? col_green : (pct >= 20u) ? col_amber : col_red;

        s1_rect(fb, 172, 5, 18, 12, frame_col);
        s1_fill(fb, 190, 8, 2, 6, frame_col);

        bool blink_hide = (low_crit && (((now_ms / 450u) & 1u) != 0u));
        int bw = (pct == 0u) ? 0 : (((int)pct * 14 + 50) / 100);
        if (pct > 0u && bw < 2) bw = 2;
        if (bw > 14) bw = 14;
        if (bw > 0 && !blink_hide) {
            s1_fill(fb, 174, 7, bw, 8, fill_col);
        }
        if (on_usb && s1_fb_band_intersects(7, 6)) {
            static const uint8_t k_bolt[7] = { 0x06u, 0x0Cu, 0x1Eu, 0x0Cu, 0x18u, 0x10u, 0x00u };
            for (int r = 0; r < 6; r++) {
                uint8_t bits = k_bolt[r];
                for (int c = 0; c < 5; c++) {
                    if (bits & (0x10u >> c)) {
                        s1_pixel(fb, 179 + c, 7 + r, bar_bg);
                        s1_pixel(fb, 178 + c, 7 + r, fg);
                    }
                }
            }
        }
    }

    /* Divider + active channel count badge (0/4 .. 4/4) */
    s1_fill(fb, 198, 4, 2, 14, s1_rgb(84, 108, 118));
    {
        char ccnt[8];
        uint8_t n = (sched->n > S1_MAX_CH) ? (uint8_t)S1_MAX_CH : sched->n;
        snprintf(ccnt, sizeof(ccnt), "%u/%u", (unsigned)n, (unsigned)S1_MAX_CH);
        s1_fill(fb, 204, 4, 31, 13, (n > 0u) ? s1_rgb(20, 74, 62) : s1_rgb(22, 30, 36));
        s1_text(fb, 211, 7, ccnt, (n > 0u) ? col_green : col_off, 1);
    }
}

static void draw_pill(uint16_t *fb, int *bx, int y, int bmax, int w,
                      const char *txt, uint16_t bg_c, uint16_t fg_c) {
    if (*bx + w > bmax) return;
    s1_fill(fb, *bx, y + 2, w, 9, bg_c);
    int pad = (w - (int)strlen(txt) * 6 + 1) / 2;
    s1_text(fb, *bx + pad, y + 3, txt, fg_c, 1);
    *bx += w + 2;
}

static void draw_rpill(uint16_t *fb, int *bx, int y, int w,
                       const char *txt, uint16_t bg_c, uint16_t fg_c) {
    *bx -= w + 2;
    s1_fill(fb, *bx, y, w, 9, bg_c);
    int pad = (w - (int)strlen(txt) * 6 + 1) / 2;
    s1_text(fb, *bx + pad, y + 1, txt, fg_c, 1);
}

static void draw_centered_hud(uint16_t *fb, int y_s2, int y_s1, const char *msg, uint16_t col) {
    int hlen = (int)strlen(msg);
    int sc = (hlen <= 18) ? 2 : 1;
    int hx = 120 - hlen * 3 * sc;
    if (hx < 6) hx = 6;
    s1_text(fb, hx, (sc == 2) ? y_s2 : y_s1, msg, col, sc);
}

static void draw_rtext(uint16_t *fb, int y, const char *s, uint16_t col) {
    int x = 234 - (int)strlen(s) * 6;
    if (x < 6) x = 6;
    s1_text(fb, x, y, s, col, 1);
}

static const char *ch_dev_name(const s1_sched_t *sched, const s1_sys_status_t *sys, uint8_t ch) {
    if (sched && sched->occupied[ch] && sched->cfg[ch].name[0]) return sched->cfg[ch].name;
    if (sys && sys->midi_ports[ch].connected && sys->midi_ports[ch].name[0]) return sys->midi_ports[ch].name;
    return "USB AUDIO";
}

static void draw_eq_mini_curve(uint16_t *fb, int x, int y, int w, int h,
                               const s1_eq_cfg_t *eq) {
    if (!eq || w < 24 || h < 9) return;
    uint16_t c_bg   = s1_rgb(12, 18, 22);
    uint16_t c_brd  = s1_rgb(44, 62, 70);
    uint16_t c_zero = s1_rgb(64, 86, 94);
    uint16_t c_acc  = s1_rgb(56, 255, 196);
    uint16_t c_cyn  = s1_rgb(96, 232, 255);
    uint16_t c_amb  = s1_rgb(255, 208, 64);

    s1_fill(fb, x, y, w, h, c_bg);
    s1_rect(fb, x, y, w, h, c_brd);
    int mid_y = y + h / 2;
    s1_fill(fb, x + 1, mid_y, w - 2, 1, c_zero);

    int iw = w - 2;
    int max_off = (h - 3) / 2;
    if (max_off < 2) max_off = 2;
    int mpos = ((int)eq->mid_frq * 19 + 127) / 255 + 4; /* column 4..23 in 28-step space */

    for (int col = 0; col < iw; col++) {
        int u = (col * 27) / (iw > 1 ? (iw - 1) : 1); /* 0..27 log-ish freq index */
        /* Low shelf weight: 256 at left -> 0 by ~u=11 */
        int wl = (u <= 3) ? 256 : (u < 11 ? ((11 - u) * 256) / 8 : 0);
        /* High shelf weight: 0 until ~u=16 -> 256 at right */
        int wh = (u >= 24) ? 256 : (u > 16 ? ((u - 16) * 256) / 8 : 0);
        /* Mid bell weight: triangular^2 approx around mpos */
        int dm = u - mpos;
        if (dm < 0) dm = -dm;
        int wm = (dm >= 7) ? 0 : ((7 - dm) * (7 - dm) * 256) / 49;

        int db_q8 = (int)eq->low_db * wl + (int)eq->mid_db * wm + (int)eq->hi_db * wh;
        if (db_q8 > 12 * 256) db_q8 = 12 * 256;
        if (db_q8 < -12 * 256) db_q8 = -12 * 256;
        int dy = (db_q8 * max_off) / (12 * 256);
        if (dy > 0) {
            s1_fill(fb, x + 1 + col, mid_y - dy, 1, dy, s1_rgb(20, 108, 86));
            s1_fill(fb, x + 1 + col, mid_y - dy, 1, 1, c_acc);
        } else if (dy < 0) {
            s1_fill(fb, x + 1 + col, mid_y + 1, 1, -dy, s1_rgb(22, 82, 104));
            s1_fill(fb, x + 1 + col, mid_y - dy, 1, 1, c_cyn);
        } else {
            s1_fill(fb, x + 1 + col, mid_y, 1, 1, c_amb);
        }
    }
}

static void draw_duck_mini_meter(uint16_t *fb, int x, int y, int w,
                                 const s1_mixer_t *mix) {
    uint16_t c_bg  = s1_rgb(18, 24, 30);
    uint16_t c_acc = s1_rgb(56, 255, 196);
    uint16_t c_amb = s1_rgb(255, 208, 64);
    uint16_t c_fg  = s1_rgb(255, 255, 255);
    /* Top bar: trigger envelope + vertical threshold tick */
    int env = clamp_i(mix->duck_env, 0, 16000);
    int ew = (env * w) / 16000;
    s1_fill(fb, x, y, w, 5, c_bg);
    if (ew > 0) s1_fill(fb, x, y, ew, 5, mix->duck_active ? c_amb : c_acc);
    int thr_env = 16000 - ((int)mix->duck.thresh * 15000) / 256;
    thr_env = clamp_i(thr_env, 0, 16000);
    int tx = x + (thr_env * (w - 2)) / 16000;
    s1_fill(fb, tx, y - 1, 2, 7, c_fg);

    /* Bottom bar: right-to-left gain reduction */
    int gr = clamp_i(32768 - mix->duck_gain_q15, 0, 32768);
    int gw = (gr * w) / 32768;
    s1_fill(fb, x, y + 7, w, 6, c_bg);
    if (gw > 0) {
        s1_fill(fb, x + w - gw, y + 7, gw, 6, c_amb);
    }
    if (mix->duck_active && gr > 1024) {
        char db[8];
        int approx_db = (gr * 24) / 32768;
        if (approx_db < 1) approx_db = 1;
        snprintf(db, sizeof(db), "-%d", approx_db);
        s1_text(fb, x - 20, y + 6, db, c_amb, 1);
    }
}

static void draw_gr_mini_bar(uint16_t *fb, int x, int y, int w, int h, int32_t gain_q15) {
    uint16_t c_bg  = s1_rgb(18, 24, 30);
    uint16_t c_amb = s1_rgb(255, 208, 64);
    uint16_t c_dim = s1_rgb(176, 198, 210);
    int gr = clamp_i(32768 - gain_q15, 0, 32768);
    int gw = (gr * w) / 32768;
    s1_text(fb, x - 16, y, "GR", (gw > 0) ? c_amb : c_dim, 1);
    s1_fill(fb, x, y + 1, w, h, c_bg);
    if (gw > 0) s1_fill(fb, x + w - gw, y + 1, gw, h, c_amb);
}

static bool render_hold_progress(const s1_ui_t *ui, uint16_t *fb,
                                 const s1_mixer_t *mix, uint32_t now_ms) {
    const char *label = NULL;
    char lbuf[28];
    uint32_t elapsed = 0u;
    uint32_t target  = S1_LONG_PRESS_MS;
    bool danger = false;

    if (ui->rec_held && !ui->rec_reset_fired) {
        elapsed = (uint32_t)(now_ms - ui->rec_down_ms);
        danger = true;
        if (ui->screen == S1_SCR_MIDI) {
            label = "HOLD: MIDI PANIC";
        } else {
            int8_t sc = s1_ui_active_scope(ui);
            if (sc < 0) label = "HOLD: RESET MST";
            else { snprintf(lbuf, sizeof(lbuf), "HOLD: RESET CH%d", (int)sc + 1); label = lbuf; }
        }
    } else if (ui->screen == S1_SCR_MIXER && ui->wk_held >= 0 && !ui->wk_reset_fired) {
        elapsed = (uint32_t)(now_ms - ui->wk_down_ms);
        snprintf(lbuf, sizeof(lbuf), "HOLD: RST %s", s1_fx_name((uint8_t)ui->wk_held));
        label = lbuf;
    } else if (ui->screen == S1_SCR_MIXER && ui->sc_held >= 0 && !ui->sc_store_fired) {
        elapsed = (uint32_t)(now_ms - ui->sc_down_ms);
        snprintf(lbuf, sizeof(lbuf), "HOLD: SAVE SC%d", (int)ui->sc_held + 1);
        label = lbuf;
    } else if (ui->screen == S1_SCR_MIXER && ui->eq_held && !ui->eq_reset_fired) {
        elapsed = (uint32_t)(now_ms - ui->eq_down_ms);
        label = "HOLD: FLAT EQ";
    } else if ((ui->screen == S1_SCR_MIXER || ui->screen == S1_SCR_MIDI) &&
               ui->edit_held && !ui->edit_reset_fired) {
        elapsed = (uint32_t)(now_ms - ui->edit_down_ms);
        label = "HOLD: RST PAGE";
    } else if (ui->screen == S1_SCR_MIXER && ui->sel_held && !ui->sel_clear_fired) {
        elapsed = (uint32_t)(now_ms - ui->sel_down_ms);
        label = "HOLD: CLR SOLOS";
    } else if (ui->screen == S1_SCR_MIDI && ui->midi_sel_held && !ui->midi_sel_lyr_fired) {
        elapsed = (uint32_t)(now_ms - ui->midi_sel_down_ms);
        target  = 450u;
        label = ui->midi.layer_all ? "HOLD: LAYER ONE" : "HOLD: LAYER ALL";
    }
    (void)mix;

    if (!label || elapsed < 120u || target <= 120u) return false;
    uint32_t num = elapsed - 120u;
    uint32_t den = target - 120u;
    if (num > den) num = den;

    int py = (ui->screen == S1_SCR_MIDI) ? 209 : 151;
    uint16_t brd = danger ? s1_rgb(255, 84, 84) : s1_rgb(255, 208, 64);
    uint16_t fill = s1_rgb(14, 18, 24);
    s1_fill(fb, 4, py, 232, 16, fill);
    s1_rect(fb, 4, py, 232, 16, brd);
    s1_text(fb, 10, py + 4, label, brd, 1);

    int bx = 128, bw = 102;
    s1_fill(fb, bx, py + 4, bw, 8, s1_rgb(26, 34, 40));
    int fw = (int)((num * (uint32_t)bw) / den);
    if (fw > 0) s1_fill(fb, bx, py + 4, fw, 8, brd);
    return true;
}

static void render_takeover_gauge(const s1_ui_t *ui, uint16_t *fb, int py) {
    static const char *const k_ft[4] = { "LVL", "PAN", "ECH", "RVB" };
    int c = (int)ui->takeover_ch;
    if (c < 0 || c >= (int)S1_MAX_CH) return;
    uint16_t bg   = s1_rgb(10, 14, 18);
    uint16_t trk  = s1_rgb(24, 34, 42);
    uint16_t acc  = s1_rgb(56, 255, 196);
    uint16_t amb  = s1_rgb(255, 208, 64);
    uint16_t cyn  = s1_rgb(96, 232, 255);
    uint16_t fg   = s1_rgb(255, 255, 255);

    s1_fill(fb, 4, py + 1, 232, 17, bg);
    char lbl[20];
    snprintf(lbl, sizeof(lbl), "F%d %s %s", c + 1, k_ft[ui->fader_bank & 3u],
             (ui->takeover_phys < ui->takeover_target) ? ">>" : "<<");
    s1_text(fb, 6, py + 5, lbl, amb, 1);

    int tx = 84, tw = 148, ty = py + 6;
    s1_fill(fb, tx, ty, tw, 6, trk);
    int px = tx + ((int)ui->takeover_phys * (tw - 4)) / 255;
    int rx = tx + ((int)ui->takeover_target * (tw - 2)) / 255;
    if (px < rx) s1_fill(fb, px, ty + 1, rx - px, 4, s1_rgb(38, 92, 108));
    else if (rx < px) s1_fill(fb, rx, ty + 1, px - rx, 4, s1_rgb(38, 92, 108));
    s1_fill(fb, px, ty - 1, 4, 8, cyn);
    s1_fill(fb, rx, ty - 2, 2, 10, (ui->takeover_phys == ui->takeover_target) ? acc : fg);
}

static void render_mixer_screen(const s1_ui_t *ui, uint16_t *fb, const s1_mixer_t *mix,
                                const s1_sched_t *sched, const s1_sys_status_t *sys,
                                uint32_t now_ms) {
    uint16_t bg        = s1_rgb(0, 0, 0);
    uint16_t card_on   = s1_rgb(10, 14, 18);
    uint16_t card_off  = s1_rgb(4, 6, 8);
    uint16_t card_mute = s1_rgb(36, 10, 12);
    uint16_t brd_on    = s1_rgb(72, 148, 152);
    uint16_t brd_off   = s1_rgb(48, 58, 66);
    uint16_t fg        = s1_rgb(255, 255, 255);
    uint16_t dim       = s1_rgb(176, 198, 210);
    uint16_t grey      = s1_rgb(118, 134, 146);
    uint16_t acc       = s1_rgb(56, 255, 196);
    uint16_t amber     = s1_rgb(255, 208, 64);
    uint16_t cyan      = s1_rgb(96, 232, 255);
    uint16_t red       = s1_rgb(255, 84, 84);
    uint16_t m_bg      = s1_rgb(22, 28, 34);

    int8_t scope = s1_ui_active_scope(ui);
    s1_kmode_t km = s1_ui_active_kmode(ui);
    bool hide_fx_focus = (km != S1_KMODE_FX);

    s1_fill(fb, 0, 0, S1_FB_W, S1_FB_H, bg);
    render_top_status_bar(ui, fb, mix, sched, sys, now_ms);

    /* ---- Master Output Strip (y = 24..47, h = 24) ---- */
    {
        int my = 24;
        bool mst_scope = (scope < 0);
        bool mst_muted = (mix->master_mute != 0u || !mix->dac_enabled);

        s1_fill(fb, 2, my, 236, 24, mst_muted ? card_mute : card_on);
        uint16_t m_brd = mst_muted ? red : (mst_scope ? acc : brd_on);
        s1_rect(fb, 2, my, 236, 24, m_brd);
        if (mst_scope) {
            s1_rect(fb, 3, my + 1, 234, 22, m_brd);
        }

        uint16_t mst_bg = mst_muted ? red : (mst_scope ? acc : s1_rgb(36, 84, 88));
        uint16_t mst_fg = (mst_muted || mst_scope) ? bg : fg;
        s1_fill(fb, 6, my + 2, 24, 9, mst_bg);
        s1_text(fb, 9, my + 3, "MST", mst_fg, 1);

        char pbuf[8], rbuf[16];
        fmt_pan(mix->master_pan, pbuf, sizeof(pbuf));
        snprintf(rbuf, sizeof(rbuf), "%s %3u%%", pbuf, pct255((int)mix->master_vol ));
        int mrx = 234 - (int)strlen(rbuf) * 6;
        if (mrx < 176) mrx = 176;
        s1_text(fb, mrx, my + 3, rbuf, mst_scope ? acc : fg, 1);

        int mbx = 36;
        int mbmax = mrx - 36;
        if (ui->home_held) {
            draw_pill(fb, &mbx, my, mbmax, 34, "NAMES", cyan, bg);
        }
        if (mst_muted) {
            draw_pill(fb, &mbx, my, mbmax, 34, "MUTED", red, bg);
        } else if (!sys->usb_in_host && mbx + 36 <= mbmax) {
            s1_text(fb, mbx, my + 3, "PC DEV", cyan, 1);
            mbx += 38;
        }

        if (mix->master_fx_bypass) {
            draw_pill(fb, &mbx, my, mbmax, 20, "BYP", amber, bg);
        }
        if (mix->duck.src > 0u && mix->duck_active) {
            draw_pill(fb, &mbx, my, mbmax, 15, "DK", amber, bg);
        }
        if (mix->send.dst > 0u) {
            if (mix->send_loop_blocked) {
                draw_pill(fb, &mbx, my, mbmax, 15, "LP", red, bg);
            } else if (sys->send_active) {
                draw_pill(fb, &mbx, my, mbmax, 15, "TX", cyan, bg);
            }
        }
        if (mix->master_fade_out || mix->master_fade_q20 < (1 << 20)) {
            draw_pill(fb, &mbx, my, mbmax, 26, "FADE", cyan, bg);
        }
        if (mix->master_clip) {
            draw_pill(fb, &mbx, my, mbmax, 26, "CLIP", red, bg);
        }
        if (mix->master_mono) {
            draw_pill(fb, &mbx, my, mbmax, 20, "MNO", cyan, bg);
        }
        if (mix->master_lim > 0u) {
            draw_pill(fb, &mbx, my, mbmax, 20, "LIM", acc, bg);
        }
        if (eq_is_active(&mix->master_eq) || (km == S1_KMODE_EQ && mst_scope)) {
            draw_pill(fb, &mbx, my, mbmax, 15, "EQ",
                      (km == S1_KMODE_EQ && mst_scope) ? amber : acc, bg);
        }
        for (uint8_t s = 0u; s < S1_SCENE_COUNT; s++) {
            if (!ui->scenes[s].valid) continue;
            bool act = (ui->active_scene == (int8_t)s && s1_scene_matches(&ui->scenes[s], mix));
            char stag[3] = { 'S', (char)('1' + s), '\0' };
            draw_pill(fb, &mbx, my, mbmax, 15, stag,
                      act ? amber : s1_rgb(48, 38, 16),
                      act ? bg : amber);
        }
        if (ui->fader_init_mask != 0u) {
            static const char *const k_ftag[4] = { "F:LVL", "F:PAN", "F:ECH", "F:RVB" };
            uint16_t fbg = (ui->fader_bank == 0u) ? s1_rgb(28, 72, 82) : amber;
            uint16_t ffg = (ui->fader_bank == 0u) ? fg : bg;
            draw_pill(fb, &mbx, my, mbmax, 32, k_ftag[ui->fader_bank & 3u], fbg, ffg);
        }

        draw_inline_meters(fb, mbx + 2, my + 2, (mrx - 4) - (mbx + 2),
                           mix->master_peak_l, mix->master_hold_l,
                           mix->master_peak_r, mix->master_hold_r, m_bg);

        /* 13-FX enabled row underneath inline Master header */
        uint8_t mst_foc = fx_is_ch_only(ui->focused_fx) ? (uint8_t)S1_FX_LPF : ui->focused_fx;
        render_fx_tag_row(fb, my + 13, mix->master_fx, true, mst_scope, mst_foc, hide_fx_focus,
                          true, mix->master_fx_bypass != 0u);
    }

    /* ---- 4 Input Channel Strips (y = 49, 74, 99, 124; each 24 px tall) ---- */
    bool any_solo = false;
    for (uint8_t ch = 0; ch < S1_MAX_CH; ch++) {
        if (mix->ch[ch].active && mix->ch[ch].solo) any_solo = true;
    }
    for (uint8_t ch = 0; ch < S1_MAX_CH; ch++) {
        int cy = 49 + (int)ch * 25;
        const s1_mix_ch_t *mc = &mix->ch[ch];
        bool active = (mc->active != 0u);
        bool sel    = (scope == (int8_t)ch);
        bool solo_dimmed = (active && any_solo && !mc->solo);

        s1_fill(fb, 2, cy, 236, 24, !active ? card_off : (mc->mute ? card_mute : card_on));
        uint16_t brd = sel ? amber : (active ? (solo_dimmed ? brd_off : brd_on) : brd_off);
        s1_rect(fb, 2, cy, 236, 24, brd);
        if (sel) {
            s1_rect(fb, 3, cy + 1, 234, 22, amber);
        }

        /* Channel badge 1..4 */
        uint16_t badge_bg = !active     ? s1_rgb(36, 44, 52) :
                            sel         ? amber :
                            mc->mute    ? red :
                            mc->solo    ? cyan :
                            solo_dimmed ? s1_rgb(64, 82, 92) : acc;
        uint16_t badge_fg = !active ? s1_rgb(156, 172, 184) : (solo_dimmed && !sel && !mc->mute ? fg : bg);
        s1_fill(fb, 6, cy + 2, 12, 9, badge_bg);
        char cnum[2] = { (char)('1' + ch), '\0' };
        s1_text(fb, 9, cy + 3, cnum, badge_fg, 1);

        if (!active) {
            if (sys->midi_ports[ch].connected) {
                char mhdr[24];
                const char *nm = sys->midi_ports[ch].name[0] ? sys->midi_ports[ch].name : "DEV";
                snprintf(mhdr, sizeof(mhdr), "MIDI: %.10s", nm);
                s1_text(fb, 22, cy + 3, mhdr, cyan, 1);
                s1_text(fb, 172, cy + 3, "SEQ:CTRL", dim, 1);
            } else {
                s1_text(fb, 22, cy + 3, "UNPLUGGED", grey, 1);
                s1_fill(fb, 88, cy + 2, 104, 4, s1_rgb(18, 22, 26));
                s1_fill(fb, 88, cy + 7, 104, 4, s1_rgb(18, 22, 26));
            }
            continue;
        }

        /* Active header: mono/stereo ring icon + badges + inline L/R meters + pan & level % */
        uint8_t nch = sched->occupied[ch] ? sched->cfg[ch].channels : 2u;
        draw_ch_icon(fb, 20, cy + 2, nch, mc->src_rate, solo_dimmed);

        char pbuf[8], rbuf[16];
        fmt_pan(mc->pan, pbuf, sizeof(pbuf));
        unsigned pct = pct200((int)mc->level );
        snprintf(rbuf, sizeof(rbuf), "%s %3u%%", pbuf, pct);
        int rx = 234 - (int)strlen(rbuf) * 6;
        if (rx < 176) rx = 176;
        s1_text(fb, rx, cy + 3, rbuf, sel ? amber : (solo_dimmed ? dim : fg), 1);

        bool auto_peek = ((int32_t)(ui->auto_peek_until_ms[ch] - now_ms) > 0);
        if (ui->home_held || auto_peek) {
            s1_text(fb, 38, cy + 3, ch_dev_name(sched, sys, ch),
                    sel ? amber : (solo_dimmed ? dim : cyan), 1);
        } else {
            int bx = 36;
            int bmax = rx - 36;
            if (mc->mute) {
                draw_pill(fb, &bx, cy, bmax, 11, "M", red, bg);
            }
            if (mc->solo) {
                draw_pill(fb, &bx, cy, bmax, 11, "S", cyan, bg);
            }
            if (mix->voc_ch == (int8_t)ch) {
                draw_pill(fb, &bx, cy, bmax, 23, "VOC", s1_rgb(156, 68, 220), fg);
            }
            if (mc->clip > 0u) {
                draw_pill(fb, &bx, cy, bmax, 11, "C", red, bg);
            }
            if (mc->fx_bypass) {
                draw_pill(fb, &bx, cy, bmax, 22, "BYP", amber, bg);
            }
            if (eq_is_active(&mc->eq) || (km == S1_KMODE_EQ && sel)) {
                draw_pill(fb, &bx, cy, bmax, 15, "EQ",
                          (km == S1_KMODE_EQ && sel) ? amber : acc, bg);
            }
            if (mc->in_cfg.pre_db != 0 || mc->in_cfg.in_mode != 0u ||
                mc->in_cfg.phase_inv != 0u || mc->in_cfg.low_cut != 0u) {
                draw_pill(fb, &bx, cy, bmax, 15, "IN", cyan, bg);
            }

            int mx = bx + 2;
            int mw = (rx - 4) - mx;
            draw_inline_meters(fb, mx, cy + 2, mw,
                               mc->peak_l, mc->peak_hold_l,
                               mc->peak_r, mc->peak_hold_r, m_bg);
            if (mw >= 54 && mc->peak_l < 96u && mc->peak_r < 96u &&
                mc->peak_hold_l < 96u && mc->peak_hold_r < 96u) {
                const char *dn = ch_dev_name(sched, sys, ch);
                int maxc = mw / 6;
                if (maxc > 12) maxc = 12;
                char hint[14];
                int k = 0;
                while (k < maxc && dn[k] != '\0') { hint[k] = dn[k]; k++; }
                hint[k] = '\0';
                if (k > 0) {
                    s1_text(fb, mx + 2, cy + 3, hint, s1_rgb(92, 118, 128), 1);
                }
            }
        }

        /* 16-FX enabled row underneath inline header */
        render_fx_tag_row(fb, cy + 13, mc->fx, true, sel, ui->focused_fx, hide_fx_focus,
                          false, mc->fx_bypass != 0u);
    }

    /* ---- Expanded Bottom 2x2 Parameter Panel (y = 149..238, h = 90) ---- */
    {
        int py = 149;
        bool hud_on = (ui->hud_msg[0] != '\0' && (int32_t)(ui->hud_until_ms - now_ms) > 0);
        uint16_t mag = s1_rgb(232, 148, 255);
        uint16_t strip_brd = (km == S1_KMODE_VOC) ? mag :
                             (km == S1_KMODE_EDIT) ? cyan :
                             (km == S1_KMODE_EQ) ? amber :
                             (km == S1_KMODE_LEVELS || hud_on) ? acc : brd_on;
        draw_card(fb, 2, py, 236, 90, card_on, strip_brd);
        s1_fill(fb, 3, py + 19, 234, 1, brd_off);

        int8_t vch = (mix->voc_ch >= 0 && mix->voc_ch < (int8_t)S1_MAX_CH) ? mix->voc_ch : 0;
        uint8_t disp_fx = (scope < 0 && fx_is_ch_only(ui->focused_fx))
                              ? (uint8_t)S1_FX_LPF : ui->focused_fx;
        if (render_hold_progress(ui, fb, mix, now_ms)) {
            /* Hold-to-confirm bar occupies panel header */
        } else if (ui->takeover_ch >= 0 && (int32_t)(ui->takeover_until_ms - now_ms) > 0) {
            render_takeover_gauge(ui, fb, py);
        } else if (hud_on) {
            draw_centered_hud(fb, py + 3, py + 6, ui->hud_msg, fg);
        } else {
            char title[24];
            uint16_t title_col = amber;
            if (km == S1_KMODE_VOC) {
                snprintf(title, sizeof(title), "CH%d VOC", (int)vch + 1);
                title_col = mag;
            } else if (km == S1_KMODE_LEVELS) {
                snprintf(title, sizeof(title),
                         (ui->env_held && ui->k_mode != S1_KMODE_LEVELS) ? "LEVELS (HOLD)" : "MIX LEVELS");
                title_col = acc;
            } else if (km == S1_KMODE_EQ) {
                if (scope < 0) snprintf(title, sizeof(title), "MST EQ");
                else           snprintf(title, sizeof(title), "CH%d EQ", (int)scope + 1);
                title_col = amber;
            } else if (km == S1_KMODE_EDIT) {
                if (scope < 0) {
                    uint8_t mp = (ui->edit_page < 3u) ? ui->edit_page : 0u;
                    snprintf(title, sizeof(title), "MST EDIT %u/3", (unsigned)(mp + 1u));
                } else {
                    snprintf(title, sizeof(title), "CH%d EDIT %u/2",
                             (int)scope + 1, (unsigned)((ui->edit_page & 1u) + 1u));
                }
                title_col = cyan;
            } else if (scope >= 0) {
                snprintf(title, sizeof(title), "CH%d %s", (int)scope + 1, s1_fx_name(disp_fx));
            } else {
                snprintf(title, sizeof(title), "MST %s", s1_fx_name(disp_fx));
            }
            s1_text(fb, 6, py + 3, title, title_col, 2);

            if (km == S1_KMODE_VOC) {
                s1_voc_cfg_t eff = s1_mixer_eff_voc(mix, (uint8_t)vch);
                char vinfo[28];
                unsigned mpct = pct255((int)eff.mix );
                if (eff.octave != 0) {
                    snprintf(vinfo, sizeof(vinfo), "%s %s %+d %s:%u%%",
                             s1_voc_root_name(eff.root), s1_voc_scale_name(eff.scale),
                             (int)eff.octave, ui->voc_hold ? "HLD" : "MIX", mpct);
                } else {
                    snprintf(vinfo, sizeof(vinfo), "%s %s %s:%u%%",
                             s1_voc_root_name(eff.root), s1_voc_scale_name(eff.scale),
                             ui->voc_hold ? "HLD" : "MIX", mpct);
                }
                draw_rtext(fb, py + 6, vinfo, ui->voc_hold ? amber : dim);
            } else if (km == S1_KMODE_FX && scope >= 0 && disp_fx == S1_FX_TUNE) {
                const s1_mix_ch_t *mc = &mix->ch[scope];
                s1_voc_cfg_t eff = s1_mixer_eff_voc(mix, (uint8_t)scope);
                const char *rname = s1_voc_root_name(eff.root);
                const char *sname = s1_voc_scale_name(eff.scale);
                char tinfo[28];
                uint16_t tcol = dim;
                bool voiced = (mc->at_st.voiced && mc->at_st.last_target_midi > 0u);
                if (voiced) {
                    int cents = clamp_i((int)mc->at_st.last_cents, -50, 50);
                    s1_fill(fb, 154, py + 2, 80, 5, m_bg);
                    s1_fill(fb, 194, py + 1, 1, 7, dim);
                    int nx = 154 + ((cents + 50) * 77) / 100;
                    uint16_t ncol = (cents >= -5 && cents <= 5) ? acc : amber;
                    s1_fill(fb, nx, py + 2, 3, 5, ncol);
                }
                if (mc->fx[S1_FX_TUNE].p[0] > 0u) {
                    if (voiced) {
                        char nbuf[8];
                        s1_at_format_note(mc->at_st.last_target_midi, nbuf, sizeof(nbuf));
                        int cents = (int)mc->at_st.last_cents;
                        snprintf(tinfo, sizeof(tinfo), "%s %s %s%+dc", rname, sname, nbuf, cents);
                        tcol = (cents >= -10 && cents <= 10) ? acc : amber;
                    } else {
                        snprintf(tinfo, sizeof(tinfo), "%s %s %s",
                                 rname, sname, s1_at_range_name(eff.octave));
                    }
                } else if (voiced) {
                    char nbuf[8];
                    s1_at_format_note(mc->at_st.last_target_midi, nbuf, sizeof(nbuf));
                    int cents = (int)mc->at_st.last_cents;
                    snprintf(tinfo, sizeof(tinfo), "TUNER %s %+dc", nbuf, cents);
                    tcol = (cents >= -5 && cents <= 5) ? acc : amber;
                } else {
                    snprintf(tinfo, sizeof(tinfo), "TUNER (%s)", s1_at_range_name(eff.octave));
                }
                draw_rtext(fb, voiced ? (py + 10) : (py + 6), tinfo, tcol);
            } else if (km == S1_KMODE_FX && scope >= 0 && disp_fx == S1_FX_CHOIR) {
                const s1_mix_ch_t *mc = &mix->ch[scope];
                s1_voc_cfg_t eff = s1_mixer_eff_voc(mix, (uint8_t)scope);
                const char *rname = s1_voc_root_name(eff.root);
                const char *sname = s1_voc_scale_name(eff.scale);
                const char *vname = s1_cho_voicing_name((uint8_t)(mc->fx[S1_FX_CHOIR].p[1] >> 5));
                char cinfo[28];
                snprintf(cinfo, sizeof(cinfo), "%s %s %s", rname, sname, vname);
                draw_rtext(fb, py + 6, cinfo, (mc->fx[S1_FX_CHOIR].p[0] > 0u) ? acc : dim);
            } else if (km == S1_KMODE_EQ) {
                const s1_eq_cfg_t *eq = (scope >= 0) ? &mix->ch[scope].eq : &mix->master_eq;
                draw_eq_mini_curve(fb, 140, py + 2, 94, 15, eq);
            } else if (km == S1_KMODE_EDIT) {
                if (scope < 0 && ui->edit_page == 1u) {
                    draw_duck_mini_meter(fb, 162, py + 3, 72, mix);
                } else if (scope < 0 && ui->edit_page == 2u) {
                    if (mix->send.dst == 0u) {
                        draw_rtext(fb, py + 2, (S1_KNOB_LABEL_BASE > 1u) ? "PARA:PG" : "EDIT:PG", dim);
                        draw_rtext(fb, py + 10, "HOLD:RST", dim);
                    } else if (mix->send_loop_blocked) {
                        draw_rtext(fb, py + 6, "LOOP BLOCK!", red);
                    } else if (sys->audio_out[mix->send.dst - 1u].connected) {
                        const s1_audio_out_info_t *ao = &sys->audio_out[mix->send.dst - 1u];
                        char sinfo[24];
                        if (mix->send_mix_minus && mix->send_dst_ch >= 0) {
                            snprintf(sinfo, sizeof(sinfo), "%u.%uK %c -C%d",
                                     (unsigned)(ao->rate / 1000u),
                                     (unsigned)((ao->rate % 1000u) / 100u),
                                     (ao->channels == 1u) ? 'M' : 'S',
                                     (int)mix->send_dst_ch + 1);
                        } else {
                            snprintf(sinfo, sizeof(sinfo), "%u.%uK %c",
                                     (unsigned)(ao->rate / 1000u),
                                     (unsigned)((ao->rate % 1000u) / 100u),
                                     (ao->channels == 1u) ? 'M' : 'S');
                        }
                        draw_rtext(fb, py + 6, sinfo, acc);
                    } else {
                        draw_rtext(fb, py + 6, "NO UAC OUT", amber);
                    }
                } else {
                    draw_rtext(fb, py + 2, (S1_KNOB_LABEL_BASE > 1u) ? "PARA:PG" : "EDIT:PG", dim);
                    draw_rtext(fb, py + 10, "HOLD:RST", dim);
                }
            } else if (km == S1_KMODE_FX && disp_fx == S1_FX_COMP) {
                int32_t cg = (scope >= 0) ? mix->ch[scope].dsp.comp_gain : mix->master_dsp.comp_gain;
                draw_gr_mini_bar(fb, 158, py + 6, 76, 6, cg);
            } else if (km == S1_KMODE_LEVELS) {
                if (!(ui->env_held && ui->k_mode != S1_KMODE_LEVELS)) {
                    draw_rtext(fb, py + 2, (S1_KNOB_LABEL_BASE > 1u) ? "PAD:FX" : "KEY:FX", dim);
                    draw_rtext(fb, py + 10, (S1_KNOB_LABEL_BASE > 1u) ? "PATCH+P:SC" : "EDIT:CFG", dim);
                }
            } else {
                draw_rtext(fb, py + 6,
                           (S1_KNOB_LABEL_BASE > 1u) ? "HOLD PAD:RST" : "HOLD KEY:RST", dim);
            }
        }

        /* 4 large 2x2 parameter cards */
        for (uint8_t p = 0; p < S1_FX_PARAMS; p++) {
            char vbuf[12];
            s1_kcard_t kc = { "", vbuf, 0, 0, 255, cyan, fg, cyan, brd_off, s1_rgb(14, 20, 26), 0u, bg };
            vbuf[0] = '\0';

            if (km == S1_KMODE_VOC) {
                const s1_voc_cfg_t *vc = &mix->ch[vch].voc;
                kc.lbl_col = mag;
                kc.bar_col = mag;
                if (p == 0u) {
                    kc.lbl = "CAR"; kc.val = s1_voc_carrier_name(vc->carrier);
                    kc.bar_val = (int)vc->carrier; kc.bar_max = (int)S1_VOC_CAR_COUNT - 1;
                } else if (p == 1u) {
                    kc.lbl = "FMT"; snprintf(vbuf, sizeof(vbuf), "%+d", (int)vc->formant);
                    kc.bar_val = (int)vc->formant; kc.bar_min = -3; kc.bar_max = 3;
                    if (vc->formant != 0) kc.val_col = amber;
                } else if (p == 2u) {
                    kc.lbl = "REL"; snprintf(vbuf, sizeof(vbuf), "%u%%", pct255((int)vc->release ));
                    kc.bar_val = (int)vc->release;
                } else {
                    kc.lbl = "CH"; kc.val = s1_voc_chord_name(vc->chord);
                    kc.bar_val = (int)vc->chord; kc.bar_max = (int)S1_VOC_CHD_COUNT - 1;
                }
            } else if (km == S1_KMODE_EQ) {
                const s1_eq_cfg_t *eq = (scope >= 0) ? &mix->ch[scope].eq : &mix->master_eq;
                kc.lbl_col = amber;
                kc.bar_col = amber;
                if (p == 2u) {
                    kc.lbl = "FQ"; s1_eq_format_frq(eq->mid_frq, vbuf, sizeof(vbuf));
                    kc.bar_val = (int)eq->mid_frq; kc.bar_col = cyan;
                } else {
                    int8_t db = (p == 0u) ? eq->low_db : ((p == 1u) ? eq->mid_db : eq->hi_db);
                    kc.lbl = (p == 0u) ? "LO" : ((p == 1u) ? "MD" : "HI");
                    if (db == 0) {
                        kc.val = "0dB";
                    } else {
                        uint16_t dc = (db > 0) ? acc : cyan;
                        snprintf(vbuf, sizeof(vbuf), "%+ddB", (int)db);
                        kc.val_col = dc;
                        kc.bar_col = dc;
                    }
                    kc.bar_val = (int)db; kc.bar_min = -12; kc.bar_max = 12;
                }
            } else if (km == S1_KMODE_EDIT) {
                if (scope < 0) {
                    if (ui->edit_page == 0u) {
                        if (p == 0u) {
                            kc.lbl = "RT"; kc.val = s1_voc_root_name(mix->song_root);
                            kc.bar_val = (int)mix->song_root; kc.bar_max = 11;
                        } else if (p == 1u) {
                            kc.lbl = "SC"; kc.val = s1_voc_scale_name(mix->song_scale);
                            kc.bar_val = (int)mix->song_scale; kc.bar_max = (int)S1_VOC_SCL_COUNT - 1;
                        } else if (p == 2u) {
                            kc.lbl = "LIM"; snprintf(vbuf, sizeof(vbuf), "%u%%", pct255((int)mix->master_lim ));
                            kc.bar_val = (int)mix->master_lim; kc.bar_col = acc;
                            if (mix->master_lim) kc.val_col = acc;
                        } else {
                            kc.lbl = "OUT"; kc.val = mix->master_mono ? "MNO" : "ST";
                            kc.bar_val = mix->master_mono ? 1 : 0; kc.bar_max = 1;
                        }
                    } else if (ui->edit_page == 1u) {
                        if (p == 0u) {
                            kc.lbl = "SRC";
                            s1_duck_format_src(mix->duck.src, vbuf, sizeof(vbuf));
                            kc.val = vbuf;
                            if (mix->duck.src > 0u) kc.val_col = acc;
                            kc.bar_val = (int)mix->duck.src; kc.bar_max = (int)S1_DUCK_SRC_MAX; kc.bar_col = acc;
                        } else if (p == 1u) {
                            unsigned db = ((uint32_t)mix->duck.depth * 24u + 127u) / 255u;
                            kc.lbl = "DEP";
                            if (db == 0u) kc.val = "0dB";
                            else          snprintf(vbuf, sizeof(vbuf), "-%udB", db);
                            kc.bar_val = (int)mix->duck.depth; kc.bar_col = amber;
                        } else if (p == 2u) {
                            kc.lbl = "THR"; snprintf(vbuf, sizeof(vbuf), "%u%%", pct255((int)mix->duck.thresh ));
                            kc.bar_val = (int)mix->duck.thresh;
                        } else {
                            kc.lbl = "REL"; s1_duck_format_rel(mix->duck.rel, vbuf, sizeof(vbuf));
                            kc.bar_val = (int)mix->duck.rel;
                        }
                    } else if (p == 0u) {
                        bool ao_conn = (mix->send.dst > 0u && sys->audio_out[mix->send.dst - 1u].connected);
                        kc.lbl = "DST";
                        s1_send_format_dst(mix->send.dst, vbuf, sizeof(vbuf));
                        kc.val = vbuf;
                        if (mix->send.dst > 0u) kc.val_col = ao_conn ? acc : amber;
                        kc.bar_val = (int)mix->send.dst; kc.bar_max = (int)S1_SEND_DST_MAX;
                        kc.bar_col = ao_conn ? acc : amber;
                    } else if (p == 1u) {
                        kc.lbl = "SRC";
                        kc.val = s1_send_src_name(mix->send.src);
                        if (mix->send_loop_blocked) {
                            kc.val_col = red;
                            kc.bar_col = red;
                        } else if (mix->send_mix_minus) {
                            kc.val_col = acc;
                            kc.bar_col = acc;
                        }
                        kc.bar_val = (int)mix->send.src; kc.bar_max = (int)S1_SEND_SRC_COUNT - 1;
                    } else if (p == 2u) {
                        kc.lbl = "TAP";
                        kc.val = s1_send_tap_name(mix->send.tap);
                        kc.val_col = cyan;
                        kc.bar_col = cyan;
                        kc.bar_val = mix->send.tap ? 1 : 0; kc.bar_max = 1;
                    } else {
                        kc.lbl = "LVL";
                        snprintf(vbuf, sizeof(vbuf), "%u%%", (unsigned)(((int)mix->send.level * 100 + 100) / 200));
                        kc.bar_val = (int)mix->send.level;
                    }
                } else if (ui->edit_page == 0u) {
                    s1_voc_cfg_t eff = s1_mixer_eff_voc(mix, (uint8_t)scope);
                    if (p == 0u) {
                        kc.lbl = "LNK"; kc.val = eff.key_ovr ? "CH" : "GLB";
                        kc.bar_val = eff.key_ovr ? 1 : 0; kc.bar_max = 1;
                    } else if (p == 1u) {
                        kc.lbl = "RT"; kc.val = s1_voc_root_name(eff.root);
                        kc.bar_val = (int)eff.root; kc.bar_max = 11;
                    } else if (p == 2u) {
                        kc.lbl = "SC"; kc.val = s1_voc_scale_name(eff.scale);
                        kc.bar_val = (int)eff.scale; kc.bar_max = (int)S1_VOC_SCL_COUNT - 1;
                    } else {
                        kc.lbl = "RNG"; kc.val = s1_at_range_name(eff.octave);
                        kc.bar_val = (int)eff.octave + 1; kc.bar_max = 2;
                    }
                } else {
                    const s1_ch_in_t *ic = &mix->ch[scope].in_cfg;
                    if (p == 0u) {
                        kc.lbl = "PRE";
                        if (ic->pre_db == 0) kc.val = "0dB";
                        else                 { snprintf(vbuf, sizeof(vbuf), "%+ddB", (int)ic->pre_db); kc.val_col = acc; }
                        kc.bar_val = (int)ic->pre_db; kc.bar_min = -12; kc.bar_max = 18; kc.bar_col = acc;
                    } else if (p == 1u) {
                        kc.lbl = "IN"; kc.val = s1_in_mode_name(ic->in_mode);
                        kc.bar_val = (int)ic->in_mode; kc.bar_max = (int)S1_IN_MODE_COUNT - 1;
                    } else if (p == 2u) {
                        kc.lbl = "PHS"; kc.val = ic->phase_inv ? "INV" : "NRM";
                        kc.bar_val = ic->phase_inv ? 1 : 0; kc.bar_max = 1; kc.bar_col = amber;
                    } else {
                        kc.lbl = "LC"; kc.val = s1_low_cut_name(ic->low_cut);
                        kc.bar_val = (int)ic->low_cut; kc.bar_max = 3;
                    }
                }
            } else if (km == S1_KMODE_LEVELS) {
                bool ch_act = (mix->ch[p].active != 0u);
                bool ch_mut = (mix->ch[p].mute != 0u);
                bool ch_sel = (scope == (int8_t)p);
                uint16_t lc = ch_mut ? red : (ch_act ? (ch_sel ? amber : acc) : grey);
                snprintf(vbuf, sizeof(vbuf), "%u%%", pct200((int)mix->ch[p].level ));
                kc.bar_val   = (int)mix->ch[p].level;
                kc.lbl_col   = ch_mut ? red : (ch_act ? (ch_sel ? amber : acc) : s1_rgb(36, 44, 52));
                kc.val_col   = lc;
                kc.bar_col   = lc;
                if (ch_mut) { kc.bg_col = card_mute; kc.brd_col = red; }
                kc.badge_num = (uint8_t)(p + 1u);
                kc.badge_fg  = ch_act ? bg : s1_rgb(156, 172, 184);
            } else {
                const s1_fx_slot_t *arr = (scope >= 0) ? mix->ch[scope].fx : mix->master_fx;
                bool fx_on = (arr[disp_fx].p[0] > 0u);
                uint8_t fval = arr[disp_fx].p[p];
                kc.lbl = s1_fx_param_name(disp_fx, p);
                s1_fx_format_param(disp_fx, p, fval, vbuf, sizeof(vbuf));
                kc.bar_val = (int)fval;
                if (p == 0u) {
                    uint16_t p0 = fx_on ? acc : amber;
                    kc.lbl_col = amber;
                    kc.val_col = p0;
                    kc.bar_col = acc;
                    kc.brd_col = p0;
                } else {
                    kc.lbl_col = dim;
                    if (!fx_on) { kc.val_col = dim; kc.bar_col = grey; }
                }
            }
            draw_k_card(fb, p, &kc);
        }
    }
}

static void render_usb_tech_screen(const s1_ui_t *ui, uint16_t *fb, const s1_mixer_t *mix,
                                   const s1_sched_t *sched, const s1_sys_status_t *sys,
                                   uint32_t now_ms) {
    uint16_t bg    = s1_rgb(0, 0, 0);
    uint16_t card  = s1_rgb(10, 14, 18);
    uint16_t fg    = s1_rgb(255, 255, 255);
    uint16_t acc   = s1_rgb(56, 255, 196);
    uint16_t amber = s1_rgb(255, 208, 64);
    uint16_t dim   = s1_rgb(176, 198, 210);
    uint16_t red   = s1_rgb(255, 84, 84);

    s1_fill(fb, 0, 0, S1_FB_W, S1_FB_H, bg);
    render_top_status_bar(ui, fb, mix, sched, sys, now_ms);

    char line[48];
    uint16_t cyan  = s1_rgb(96, 232, 255);
    const char *mname = (sched->mode == S1_POLL_BULK_EMU) ? "BULK-EMU" : "ISO";
    snprintf(line, sizeof(line), "USB %s  POLL:%s  MIDI:%u",
             sys->usb_in_host ? "HOST" : "DEV", mname, (unsigned)sys->midi_out_cnt);
    s1_text(fb, 4, 26, line, acc, 1);

    snprintf(line, sizeof(line), "HUB:%uP PRB:%u TXN:%u/S LOAD:%u%%",
             (unsigned)sys->hub_ports, (unsigned)sys->probed,
             (unsigned)sched->txns_per_s, (unsigned)s1_bus_load_pct(sched));
    s1_text(fb, 4, 38, line, fg, 1);

    for (uint8_t i = 0; i < S1_MAX_CH; i++) {
        int y = 48 + (int)i * 33;
        const s1_audio_out_info_t *ao = &sys->audio_out[i];
        bool has_any = sched->occupied[i] || sys->midi_ports[i].connected || ao->connected;
        draw_card(fb, 2, y, 236, 31, card, has_any ? s1_rgb(72, 148, 152) : s1_rgb(48, 58, 66));
        if (sched->occupied[i]) {
            const s1_ch_cfg_t *c = &sched->cfg[i];
            const s1_ch_stats_t *st = &sched->st[i];
            uint32_t dpct = s1_delivery_pct(sched, i);
            char fbuf[24];
            if (ao->connected) {
                snprintf(line, sizeof(line), "C%u P%u+O", (unsigned)(i + 1u), (unsigned)c->hub_port);
                s1_text(fb, 6, y + 3, line, acc, 1);
            } else {
                snprintf(line, sizeof(line), "C%u P%u", (unsigned)(i + 1u), (unsigned)c->hub_port);
                s1_text(fb, 6, y + 3, line, fg, 1);
            }
            s1_text(fb, ao->connected ? 54 : 42, y + 3, ch_dev_name(sched, sys, i), cyan, 1);
            snprintf(fbuf, sizeof(fbuf), "%u.%uK %ux%u",
                     (unsigned)(c->rate / 1000u), (unsigned)((c->rate % 1000u) / 100u),
                     (unsigned)c->channels, (unsigned)(c->subframe * 8u));
            draw_rtext(fb, y + 3, fbuf, fg);

            snprintf(line, sizeof(line), "A%u %u%% E:%u U:%u O:%u",
                     (unsigned)c->addr, (unsigned)dpct, (unsigned)st->errs,
                     (unsigned)mix->ch[i].underruns, (unsigned)mix->ch[i].overruns);
            s1_text(fb, 6, y + 17, line, (dpct >= 95u && st->errs == 0u) ? acc : amber, 1);
            draw_inline_meters(fb, 152, y + 16, 80,
                               mix->ch[i].peak_l, mix->ch[i].peak_hold_l,
                               mix->ch[i].peak_r, mix->ch[i].peak_hold_r, s1_rgb(22, 28, 34));
        } else if (ao->connected) {
            const char *nm = ao->name[0] ? ao->name : "UAC OUT";
            snprintf(line, sizeof(line), "C%u OUT: %.10s", (unsigned)(i + 1u), nm);
            s1_text(fb, 6, y + 11, line, ao->quarantined ? red : (ao->active ? acc : cyan), 1);
            char fbuf[24];
            snprintf(fbuf, sizeof(fbuf), "%u.%uK %ux16",
                     (unsigned)(ao->rate / 1000u), (unsigned)((ao->rate % 1000u) / 100u),
                     (unsigned)ao->channels);
            draw_rtext(fb, y + 11, fbuf, ao->active ? acc : fg);
        } else if (sys->midi_ports[i].connected) {
            const char *nm = sys->midi_ports[i].name[0] ? sys->midi_ports[i].name : "DEV";
            snprintf(line, sizeof(line), "C%u  MIDI: %.15s", (unsigned)(i + 1u), nm);
            s1_text(fb, 6, y + 11, line, cyan, 1);
        } else {
            snprintf(line, sizeof(line), "C%u  -- EMPTY --", (unsigned)(i + 1u));
            s1_text(fb, 6, y + 11, line, dim, 1);
        }
    }

    if (mix->send.dst == 0u) {
        s1_text(fb, 4, 183, "TX: OFF", dim, 1);
    } else if (mix->send_loop_blocked) {
        snprintf(line, sizeof(line), "TX P%u: LOOP BLOCKED", (unsigned)mix->send.dst);
        s1_text(fb, 4, 183, line, red, 1);
    } else if (sys->send_quarantined) {
        snprintf(line, sizeof(line), "TX P%u: QUARANTINED", (unsigned)mix->send.dst);
        s1_text(fb, 4, 183, line, red, 1);
    } else if (sys->send_active) {
        const s1_audio_out_info_t *ao = &sys->audio_out[mix->send.dst - 1u];
        snprintf(line, sizeof(line), "TX P%u %u.%uK %ux16 %u/S E:%u U:%u",
                 (unsigned)mix->send.dst,
                 (unsigned)(ao->rate / 1000u), (unsigned)((ao->rate % 1000u) / 100u),
                 (unsigned)ao->channels,
                 (unsigned)sys->send_tx_pkts_s,
                 (unsigned)sys->send_tx_errs_s,
                 (unsigned)mix->send_underruns);
        bool clean = (sys->send_tx_errs_s == 0u && mix->send_underruns == 0u);
        s1_text(fb, 4, 183, line, clean ? acc : amber, 1);
    } else {
        snprintf(line, sizeof(line), "TX P%u: WAITING UAC OUT", (unsigned)mix->send.dst);
        s1_text(fb, 4, 183, line, amber, 1);
    }

    snprintf(line, sizeof(line), "ISR:%uUS AUD:%uUS ERR:%s",
             (unsigned)sys->isr_max_us, (unsigned)sys->alnk_max_us,
             sys->usb_err ? sys->usb_err : "OK");
    s1_text(fb, 4, 195, line, (sys->isr_overruns > 0u) ? red : dim, 1);

    snprintf(line, sizeof(line), "WIFI:%s  FW:%s",
             sys->wifi_ip_str ? sys->wifi_ip_str : "OFF",
             sys->version ? sys->version : "SUM1");
    s1_text(fb, 4, 207, line, dim, 1);

    bool hud_on = (ui->hud_msg[0] != '\0' && (int32_t)(ui->hud_until_ms - now_ms) > 0);
    s1_fill(fb, 2, 220, 236, 18, s1_rgb(16, 46, 44));
    if (hud_on) {
        draw_centered_hud(fb, 222, 225, ui->hud_msg, amber);
    } else {
        s1_text(fb, 36, 225, "GLO / HOME: RETURN TO MIXER", acc, 1);
    }
}

/* SUM-1 GLO Settings & Connectivity screen */
static void render_glo_screen(const s1_ui_t *ui, uint16_t *fb, const s1_mixer_t *mix,
                              const s1_sched_t *sched, const s1_sys_status_t *sys,
                              uint32_t now_ms) {
    uint16_t bg    = s1_rgb(0, 0, 0);
    uint16_t card  = s1_rgb(10, 14, 18);
    uint16_t selbg = s1_rgb(28, 86, 80);
    uint16_t fg    = s1_rgb(255, 255, 255);
    uint16_t acc   = s1_rgb(56, 255, 196);
    uint16_t amber = s1_rgb(255, 208, 64);
    uint16_t cyan  = s1_rgb(96, 232, 255);
    uint16_t red   = s1_rgb(255, 84, 84);
    uint16_t dim   = s1_rgb(176, 198, 210);

    s1_fill(fb, 0, 0, S1_FB_W, S1_FB_H, bg);
    s1_rect(fb, 2, 2, 236, 236, acc);
    s1_fill(fb, 2, 2, 236, 20, s1_rgb(20, 68, 62));
    s1_text(fb, 10, 8, "SUM", fg, 1);
    s1_text(fb, 28, 8, "-1", amber, 1);
    {
        const char *ver = (sys->version && sys->version[0]) ? sys->version : "0.4.0";
        char vtag[16];
        snprintf(vtag, sizeof(vtag), (ver[0] == 'v' || ver[0] == 'V') ? "%.12s" : "v%.12s", ver);
        s1_text(fb, 44, 8, vtag, acc, 1);
        int hdr_x = 44 + (int)(strlen(vtag) + 1u) * 6;
        if (hdr_x > 118) hdr_x = 118;
        s1_text(fb, hdr_x, 8, "SETTINGS", cyan, 1);
    }

    char bat[16];
    snprintf(bat, sizeof(bat), "BAT %u%%", (unsigned)sys->battery_pct);
    s1_text(fb, 176, 8, bat, acc, 1);

    /* ---- Always-Visible Reachable Endpoints Strip ---- */
    draw_card(fb, 4, 25, 232, 46, card, s1_rgb(72, 148, 152));

    char line[48];
    if (sys->usb_in_host) {
        snprintf(line, sizeof(line), "USB:  HOST (%uCH %uMIDI)",
                 (unsigned)sched->n, (unsigned)sys->midi_out_cnt);
        s1_text(fb, 8, 29, line, (sched->n > 0u) ? acc : fg, 1);
        draw_rtext(fb, 29, (sched->n > 0u) ? "[ON]" : "[--]", (sched->n > 0u) ? acc : dim);
    } else if (sys->ncm_ready) {
        s1_text(fb, 8, 29, "USB:  192.168.8.1 (NCM)", cyan, 1);
        draw_rtext(fb, 29, "[PC]", cyan);
    } else {
        s1_text(fb, 8, 29, "USB:  DEVICE (PC/MIDI)", sys->usb_dev_conn ? cyan : fg, 1);
        draw_rtext(fb, 29, sys->usb_dev_conn ? "[PC]" : "[--]", sys->usb_dev_conn ? cyan : dim);
    }

    if (sys->wifi_mode == S1_WIFI_OFF) {
        s1_text(fb, 8, 42, "WIFI: OFF (RF SAVING)", dim, 1);
    } else if (sys->wifi_mode == S1_WIFI_STA && sys->wifi_link == S1_WST_FAILED) {
        snprintf(line, sizeof(line), "WIFI: ERR: %.22s",
                 (sys->wifi_err_str && sys->wifi_err_str[0]) ? sys->wifi_err_str : "CONNECT FAIL");
        s1_text(fb, 8, 42, line, red, 1);
    } else if (sys->wifi_mode == S1_WIFI_STA && sys->wifi_link == S1_WST_JOINING) {
        snprintf(line, sizeof(line), "WIFI: %.24s",
                 (sys->wifi_err_str && sys->wifi_err_str[0]) ? sys->wifi_err_str : "JOINING...");
        s1_text(fb, 8, 42, line, amber, 1);
    } else if (sys->wifi_link == S1_WST_AP_ACTIVE || sys->wifi_link == S1_WST_CONNECTED) {
        snprintf(line, sizeof(line), "WIFI: %.16s sum1.local",
                 (sys->wifi_ip_str && sys->wifi_ip_str[0]) ? sys->wifi_ip_str : "192.168.4.1");
        s1_text(fb, 8, 42, line, acc, 1);
    } else {
        snprintf(line, sizeof(line), "WIFI: %.24s",
                 (sys->wifi_ip_str && sys->wifi_ip_str[0]) ? sys->wifi_ip_str : "STARTING...");
        s1_text(fb, 8, 42, line, amber, 1);
    }

    if (!sys->ble_enabled) {
        s1_text(fb, 8, 55, "BLE:  OFF (RF SAVING)", dim, 1);
        draw_rtext(fb, 55, "[--]", dim);
    } else if (sys->ble_is_central && sys->ble_connected) {
        snprintf(line, sizeof(line), "BLE:  >%.17s",
                 sys->ble_peer_name[0] ? sys->ble_peer_name : "MIDI");
        s1_text(fb, 8, 55, line, cyan, 1);
        draw_rtext(fb, 55, "[CTR]", cyan);
    } else if (sys->ble_cen_phase == S1_BLEC_CONNECTING || sys->ble_cen_phase == S1_BLEC_PAIRING) {
        snprintf(line, sizeof(line), "BLE:  >%.17s",
                 sys->ble_peer_name[0] ? sys->ble_peer_name : "SEARCH...");
        s1_text(fb, 8, 55, line, amber, 1);
        draw_rtext(fb, 55, (sys->ble_cen_phase == S1_BLEC_PAIRING) ? "[PR]" : "[..]", amber);
    } else {
        const char *bname = (sys->ble_name && sys->ble_name[0]) ? sys->ble_name : "SUM-1";
        snprintf(line, sizeof(line), "BLE:  %.18s", bname);
        s1_text(fb, 8, 55, line, sys->ble_connected ? cyan : fg, 1);
        draw_rtext(fb, 55, sys->ble_connected ? "[ON]" : "[ADV]", sys->ble_connected ? cyan : acc);
    }

    /* ---- Navigable Settings Rows ---- */
    const char *role_val = (sys->usb_role == S1_USB_ROLE_AUTO) ? "AUTO (HOST)" :
                           (sys->usb_role == S1_USB_ROLE_HOST) ? "HOST ONLY" : "DEVICE (PC)";
    const char *poll_val = (sched->mode == S1_POLL_BULK_EMU) ? "BULK-EMU" : "ISO";
    const char *wifi_val =
        (sys->wifi_mode == S1_WIFI_OFF)    ? "OFF" :
        (sys->wifi_mode == S1_WIFI_SOFTAP) ? "SOFTAP" :
        (sys->wifi_link == S1_WST_FAILED)  ? "STA (ERR!)" :
        (sys->wifi_link == S1_WST_JOINING) ? "STA (JOIN...)" : "STA (OK)";
    const char *ble_val  = !sys->ble_enabled ? "OFF" :
                           sys->ble_connected ? "CONNECTED" : "ADV";
    char ble_dev_buf[24];
    if (!sys->ble_enabled) {
        snprintf(ble_dev_buf, sizeof(ble_dev_buf), "OFF");
    } else if (sys->ble_is_central && sys->ble_connected) {
        snprintf(ble_dev_buf, sizeof(ble_dev_buf), ">%.12s",
                 sys->ble_peer_name[0] ? sys->ble_peer_name : "MIDI");
    } else if (sys->ble_cen_phase == S1_BLEC_PAIRING) {
        snprintf(ble_dev_buf, sizeof(ble_dev_buf), "PAIR...");
    } else if (sys->ble_cen_phase == S1_BLEC_CONNECTING) {
        snprintf(ble_dev_buf, sizeof(ble_dev_buf), "CONN...");
    } else if (sys->ble_has_last && sys->ble_sel_last) {
        snprintf(ble_dev_buf, sizeof(ble_dev_buf), "L:%.10s",
                 sys->ble_last_name[0] ? sys->ble_last_name : "DEV");
    } else {
        snprintf(ble_dev_buf, sizeof(ble_dev_buf), "SCAN / PAIR >");
    }
    const char *dac_val  = mix->dac_enabled ? "ON (3.5MM)" : "MUTED";
    const char *mclk_val = (sys->midi_clk_on == S1_MCLK_MASTER) ? "MASTER (TX)" :
                           (sys->midi_clk_on == S1_MCLK_EXT)    ? "EXT SYNC" : "OFF";
    static const char *const k_sg_vals[3]  = { "INST", "0.5S", "2.0S" };
    const char *sg_val   = k_sg_vals[(sys->scene_glide <= 2u) ? sys->scene_glide : (ui->scene_glide <= 2u ? ui->scene_glide : 0u)];
    static const char *const k_pad_vals[4] = { "HIGH", "MED (50%)", "LOW (25%)", "OFF" };
    const char *pad_val  = k_pad_vals[sys->pad_led_level & 3u];

    const char *labels[S1_GLO_COUNT] = {
        "USB ROLE", "USB POLL", "USB RESCAN", "WIFI", "BLE MIDI", "BLE DEV",
        "DAC OUT", "MIDI CLK", "SCN GLIDE", "BBS QR", "PAD LED"
    };
    const char *vals[S1_GLO_COUNT] = {
        role_val, poll_val, "PRESS SEL >", wifi_val, ble_val, ble_dev_buf,
        dac_val, mclk_val, sg_val, "SHOW >", pad_val
    };

    uint8_t nrows = glo_row_count(sys);
    uint8_t vis   = (nrows > 8u) ? 8u : nrows;
    uint8_t top   = (ui->glo_sel >= vis) ? (uint8_t)(ui->glo_sel - vis + 1u) : 0u;
    int step = 13;
    int rh   = 12;
    int ty   = 2;
    int ry0  = 74;
    for (uint8_t v = 0; v < vis; v++) {
        uint8_t i = (uint8_t)(top + v);
        int ry = ry0 + (int)v * step;
        bool is_sel = (i == ui->glo_sel);
        if (is_sel) {
            s1_fill(fb, 4, ry, 232, rh, selbg);
            s1_fill(fb, 4, ry, 3, rh, acc);
            s1_text(fb, 10, ry + ty, ">", amber, 1);
        }
        s1_text(fb, 19, ry + ty, labels[i], is_sel ? fg : dim, 1);
        uint16_t vc = is_sel ? amber : fg;
        if (i == S1_GLO_WIFI && sys->wifi_mode == S1_WIFI_STA && sys->wifi_link == S1_WST_FAILED) {
            vc = red;
        } else if (!is_sel && i == S1_GLO_WIFI && sys->wifi_mode == S1_WIFI_STA && sys->wifi_link == S1_WST_CONNECTED) {
            vc = acc;
        } else if (!is_sel && i == S1_GLO_BLE) {
            vc = !sys->ble_enabled ? dim : (sys->ble_connected ? cyan : acc);
        } else if (!is_sel && i == S1_GLO_BLE_DEV) {
            vc = !sys->ble_enabled ? dim :
                 (sys->ble_is_central && sys->ble_connected) ? cyan :
                 (sys->ble_cen_phase == S1_BLEC_CONNECTING || sys->ble_cen_phase == S1_BLEC_PAIRING) ? amber :
                 (sys->ble_cen_phase == S1_BLEC_FAILED) ? red : acc;
        } else if (!is_sel && i == S1_GLO_MIDI_CLK && sys->midi_clk_on == S1_MCLK_EXT) {
            vc = cyan;
        } else if (!is_sel && i == S1_GLO_SCN_GLIDE && (sys->scene_glide > 0u || ui->scene_glide > 0u)) {
            vc = acc;
        } else if (!is_sel && i == S1_GLO_BBS_QR) {
            vc = cyan;
        } else if (!is_sel && ((i == S1_GLO_WIFI && sys->wifi_mode == S1_WIFI_OFF) ||
                               (i == S1_GLO_DAC_OUT && !mix->dac_enabled) ||
                               (i == S1_GLO_MIDI_CLK && sys->midi_clk_on == S1_MCLK_OFF) ||
                               (i == S1_GLO_PAD_LED && (sys->pad_led_level & 3u) == 3u))) {
            vc = dim;
        }
        s1_text(fb, 104, ry + ty, vals[i], vc, 1);
    }
    if (top > 0u) s1_text(fb, 224, 73, "^", acc, 1);
    if ((uint8_t)(top + vis) < nrows) s1_text(fb, 224, 169, "v", acc, 1);

    /* ---- Live Diagnostic Footer ---- */
    snprintf(line, sizeof(line), "HUB:%uP CH:%u BPM:%u ISR:%uUS",
             (unsigned)sys->hub_ports, (unsigned)sched->n,
             (unsigned)mix->bpm, (unsigned)sys->isr_max_us);
    s1_text(fb, 6, 183, line, fg, 1);

    snprintf(line, sizeof(line), "FW:%s  RSSI:%ddBm",
             sys->version ? sys->version : "SUM1", (int)sys->wifi_rssi);
    s1_text(fb, 6, 195, line, dim, 1);
    if (sys->wifi_mode == S1_WIFI_STA && sys->wifi_link == S1_WST_CONNECTED) {
        int rssi = (int)sys->wifi_rssi;
        int bars = (rssi >= -55) ? 4 : (rssi >= -68) ? 3 : (rssi >= -78) ? 2 : 1;
        uint16_t bcol = (bars >= 3) ? acc : (bars == 2 ? amber : red);
        for (int b = 0; b < 4; b++) {
            int bh = 3 + b * 2;
            s1_fill(fb, 214 + b * 5, 203 - bh, 3, bh, (b < bars) ? bcol : s1_rgb(48, 58, 66));
        }
    }

    /* ---- Bottom Control Hint Bar (or active HUD banner) ---- */
    bool hud_on = (ui->hud_msg[0] != '\0' && (int32_t)(ui->hud_until_ms - now_ms) > 0);
    s1_fill(fb, 3, 214, 234, 23, s1_rgb(16, 46, 44));
    if (hud_on) {
        draw_centered_hud(fb, 219, 222, ui->hud_msg, amber);
    } else {
        s1_text(fb, 12, 222,
                (S1_KNOB_LABEL_BASE > 1u) ? "K4/K5:NAV K2/OCT:SET GLB:USB" : "PRE/K1:NAV SEL/OCT:SET GLO:USB",
                acc, 1);
    }
}

static void render_midi_screen(const s1_ui_t *ui, uint16_t *fb, const s1_mixer_t *mix,
                               const s1_sched_t *sched, const s1_sys_status_t *sys,
                               uint32_t now_ms) {
    uint16_t bg     = s1_rgb(0, 0, 0);
    uint16_t card   = s1_rgb(10, 14, 18);
    uint16_t brd    = s1_rgb(72, 148, 152);
    uint16_t fg     = s1_rgb(255, 255, 255);
    uint16_t dim    = s1_rgb(176, 198, 210);
    uint16_t grey   = s1_rgb(118, 134, 146);
    uint16_t acc    = s1_rgb(56, 255, 196);
    uint16_t cyan   = s1_rgb(96, 232, 255);
    uint16_t amber  = s1_rgb(255, 208, 64);
    uint16_t violet = s1_rgb(210, 152, 255);
    uint16_t green  = s1_rgb(80, 255, 152);

    s1_fill(fb, 0, 0, S1_FB_W, S1_FB_H, bg);
    render_top_status_bar(ui, fb, mix, sched, sys, now_ms);

    const s1_midi_ctrl_t *mc = &ui->midi;
    uint8_t ap = mc->active_port & 3u;
    const s1_midi_port_t *mp = &mc->port[ap];

    /* ---- 1. 4 Hub Port Tabs (y=24..38) ---- */
    for (uint8_t p = 0u; p < S1_MIDI_PORTS; p++) {
        int tx = 2 + (int)p * 59;
        bool conn = (sys->midi_ports[p].connected != 0u);
        bool is_ap = (p == ap);
        bool is_lyr = (!is_ap && (mc->target_mask & (1u << p)) != 0u);
        uint16_t tbg = is_ap ? cyan : (is_lyr ? s1_rgb(64, 34, 102) : (conn ? s1_rgb(18, 44, 52) : s1_rgb(8, 12, 16)));
        uint16_t tbd = is_ap ? cyan : (is_lyr ? violet : (conn ? brd : s1_rgb(48, 58, 66)));
        uint16_t tfg = is_ap ? bg : (is_lyr ? fg : (conn ? cyan : grey));
        draw_card(fb, tx, 24, 58, 14, tbg, tbd);

        char tlbl[12];
        if (conn) {
            const char *nm = sys->midi_ports[p].name[0] ? sys->midi_ports[p].name : "MIDI";
            snprintf(tlbl, sizeof(tlbl), "%u%c%.7s", (unsigned)(p + 1u), is_lyr ? '*' : ':', nm);
        } else {
            snprintf(tlbl, sizeof(tlbl), "%u:---", (unsigned)(p + 1u));
        }
        s1_text(fb, tx + 2, 28, tlbl, tfg, 1);
    }

    /* ---- 2. Target Summary Strip (y=40..53) ---- */
    draw_card(fb, 2, 40, 236, 13, card, brd);
    {
        char pgb[8], sum[36];
        if (mp->cfg.pgm >= 128u) snprintf(pgb, sizeof(pgb), "---");
        else snprintf(pgb, sizeof(pgb), "%03u%c", (unsigned)mp->cfg.pgm, mp->pgm_pending ? '*' : ' ');
        snprintf(sum, sizeof(sum), "CH%02u P:%s O:%+d V:%u",
                 (unsigned)(mp->cfg.ch + 1u), pgb, (int)mp->cfg.oct, (unsigned)mp->cfg.vel);
        s1_text(fb, 6, 43, sum, fg, 1);

        int bx = 236;
        if (!mp->cfg.clk_en && bx - 17 >= 134) {
            draw_rpill(fb, &bx, 42, 15, "NC", s1_rgb(112, 34, 34), amber);
        }
        if (bx - 23 >= 134) {
            draw_rpill(fb, &bx, 42, 21, s1_midi_key_mode_name(mp->cfg.key_mode),
                       mp->cfg.key_mode ? s1_rgb(76, 56, 18) : s1_rgb(28, 44, 52),
                       mp->cfg.key_mode ? amber : fg);
        }
        if (mp->cfg.chord_mode != S1_MIDI_CHD_OFF && bx - 23 >= 134) {
            draw_rpill(fb, &bx, 42, 21, s1_midi_chord_name(mp->cfg.chord_mode),
                       s1_rgb(28, 56, 86), cyan);
        }
        if (mp->cfg.arp_mode != S1_MIDI_ARP_OFF) {
            const char *anm = s1_midi_arp_mode_name(mp->cfg.arp_mode);
            int aw = (int)strlen(anm) * 6 + 4;
            if (bx - (aw + 2) >= 134) {
                draw_rpill(fb, &bx, 42, aw, anm, s1_rgb(72, 28, 86), violet);
            } else if (bx - 23 >= 134) {
                draw_rpill(fb, &bx, 42, 21, s1_midi_arp_mode_tag(mp->cfg.arp_mode),
                           s1_rgb(72, 28, 86), violet);
            }
        }
        if (ui->midi_conn_mask == 0u) {
            if ((sys && sys->board_id != 0u) || S1_CAP_TRS_MIDI_OUT != 0u) {
                if (bx - 23 >= 134) draw_rpill(fb, &bx, 42, 21, "TRS", s1_rgb(20, 62, 76), cyan);
            } else {
                if (bx - 35 >= 134) draw_rpill(fb, &bx, 42, 33, "NOUSB", s1_rgb(80, 48, 14), amber);
            }
        }
        if ((mc->layer_all || ((mc->target_mask & (uint8_t)~(1u << ap)) != 0u)) && bx - 23 >= 134) {
            draw_rpill(fb, &bx, 42, 21, "LYR", violet, bg);
        }
        if (mp->hold_on && bx - 23 >= 134) {
            draw_rpill(fb, &bx, 42, 21, "HLD", green, bg);
        }
    }

    /* ---- 3. 2x2 Control Cards (y=55..159) ---- */
    for (uint8_t k = 0u; k < S1_MIDI_CC_PER_BANK; k++) {
        int cx = 2 + (int)(k & 1u) * 119;
        int cy = 55 + (int)(k >> 1) * 53;
        bool m_disc = (!mc->edit_open && mc->bank == S1_MIDI_BANK_MULTI && !sys->midi_ports[k].connected);
        bool cc_on  = (!mc->edit_open && mc->bank != S1_MIDI_BANK_MULTI && mp->cc_val[mc->bank][k] > 0u);
        uint16_t cbg  = m_disc ? s1_rgb(4, 6, 8) : card;
        uint16_t cbrd = mc->edit_open ? amber :
                        (m_disc ? s1_rgb(48, 58, 66) :
                        (cc_on ? ((k == 0u) ? cyan : acc) : s1_rgb(48, 58, 66)));
        draw_card(fb, cx, cy, 117, 51, cbg, cbrd);

        char top_l[14], top_r[10], big[12];
        uint16_t bar_val = 0u;
        uint16_t bar_col = cyan;

        if (mc->edit_open) {
            bar_col = amber;
            if (mc->edit_page == 0u) {
                if (k == 0u) {
                    snprintf(top_l, sizeof(top_l), "K%u CHANNEL", (unsigned)(k + S1_KNOB_LABEL_BASE));
                    snprintf(top_r, sizeof(top_r), "1..16");
                    snprintf(big, sizeof(big), "CH%02u", (unsigned)(mp->cfg.ch + 1u));
                    bar_val = (uint16_t)(((uint32_t)mp->cfg.ch * 32767u) / 15u);
                } else if (k == 1u) {
                    snprintf(top_l, sizeof(top_l), "K%u VELOCITY", (unsigned)(k + S1_KNOB_LABEL_BASE));
                    snprintf(top_r, sizeof(top_r), "1..127");
                    snprintf(big, sizeof(big), "%3u", (unsigned)mp->cfg.vel);
                    bar_val = (uint16_t)(((uint32_t)mp->cfg.vel * 32767u) / 127u);
                } else if (k == 2u) {
                    snprintf(top_l, sizeof(top_l), "K%u KEYMAP", (unsigned)(k + S1_KNOB_LABEL_BASE));
                    snprintf(top_r, sizeof(top_r), "MODE");
                    snprintf(big, sizeof(big), "%s", s1_midi_key_mode_name(mp->cfg.key_mode));
                    bar_val = (uint16_t)(((uint32_t)mp->cfg.key_mode * 32767u) / (S1_MIDI_KEY_MODE_COUNT - 1u));
                } else {
                    snprintf(top_l, sizeof(top_l), "K%u MIDI CLK", (unsigned)(k + S1_KNOB_LABEL_BASE));
                    snprintf(top_r, sizeof(top_r), "SYNC");
                    snprintf(big, sizeof(big), "%s", mp->cfg.clk_en ? "ON" : "OFF");
                    bar_val = mp->cfg.clk_en ? 32767u : 0u;
                }
            } else if (mc->edit_page == 1u) {
                if (k == 0u) {
                    snprintf(top_l, sizeof(top_l), "K%u KEYMAP", (unsigned)(k + S1_KNOB_LABEL_BASE));
                    snprintf(top_r, sizeof(top_r), "MODE");
                    snprintf(big, sizeof(big), "%s", s1_midi_key_mode_name(mp->cfg.key_mode));
                    bar_val = (uint16_t)(((uint32_t)mp->cfg.key_mode * 32767u) / (S1_MIDI_KEY_MODE_COUNT - 1u));
                } else if (k == 1u) {
                    snprintf(top_l, sizeof(top_l), "K%u CHORD", (unsigned)(k + S1_KNOB_LABEL_BASE));
                    snprintf(top_r, sizeof(top_r), "1-FGR");
                    snprintf(big, sizeof(big), "%s", s1_midi_chord_name(mp->cfg.chord_mode));
                    bar_val = (uint16_t)(((uint32_t)mp->cfg.chord_mode * 32767u) / (S1_MIDI_CHD_COUNT - 1u));
                    bar_col = mp->cfg.chord_mode ? cyan : amber;
                } else if (k == 2u) {
                    snprintf(top_l, sizeof(top_l), "K%u ROOT", (unsigned)(k + S1_KNOB_LABEL_BASE));
                    snprintf(top_r, sizeof(top_r), "SONG");
                    snprintf(big, sizeof(big), "%s", s1_voc_root_name(mix->song_root));
                    bar_val = (uint16_t)(((uint32_t)(mix->song_root % 12u) * 32767u) / 11u);
                } else {
                    snprintf(top_l, sizeof(top_l), "K%u SCALE", (unsigned)(k + S1_KNOB_LABEL_BASE));
                    snprintf(top_r, sizeof(top_r), "SONG");
                    snprintf(big, sizeof(big), "%s", s1_voc_scale_name(mix->song_scale));
                    bar_val = (uint16_t)(((uint32_t)(mix->song_scale % S1_VOC_SCL_COUNT) * 32767u) / (S1_VOC_SCL_COUNT - 1u));
                }
            } else if (mc->edit_page == 2u) {
                if (k == 0u) {
                    snprintf(top_l, sizeof(top_l), "K%u ARP MODE", (unsigned)(k + S1_KNOB_LABEL_BASE));
                    snprintf(top_r, sizeof(top_r), "DIR");
                    snprintf(big, sizeof(big), "%s", s1_midi_arp_mode_name(mp->cfg.arp_mode));
                    bar_val = (uint16_t)(((uint32_t)mp->cfg.arp_mode * 32767u) / (S1_MIDI_ARP_COUNT - 1u));
                    bar_col = mp->cfg.arp_mode ? violet : amber;
                } else if (k == 1u) {
                    snprintf(top_l, sizeof(top_l), "K%u ARP DIV", (unsigned)(k + S1_KNOB_LABEL_BASE));
                    snprintf(top_r, sizeof(top_r), "RATE");
                    snprintf(big, sizeof(big), "%s", s1_midi_arp_div_name(mp->cfg.arp_div));
                    bar_val = (uint16_t)(((uint32_t)mp->cfg.arp_div * 32767u) / (S1_MIDI_DIV_COUNT - 1u));
                } else if (k == 2u) {
                    snprintf(top_l, sizeof(top_l), "K%u ARP OCT", (unsigned)(k + S1_KNOB_LABEL_BASE));
                    snprintf(top_r, sizeof(top_r), "1..4");
                    snprintf(big, sizeof(big), "%u OCT", (unsigned)((mp->cfg.arp_oct & 3u) + 1u));
                    bar_val = (uint16_t)(((uint32_t)(mp->cfg.arp_oct & 3u) * 32767u) / 3u);
                } else {
                    snprintf(top_l, sizeof(top_l), "K%u ARP GATE", (unsigned)(k + S1_KNOB_LABEL_BASE));
                    snprintf(top_r, sizeof(top_r), "LEN");
                    snprintf(big, sizeof(big), "%2u%%", (unsigned)mp->cfg.arp_gate);
                    bar_val = (uint16_t)(((uint32_t)(mp->cfg.arp_gate - 10u) * 32767u) / 85u);
                }
            } else if (mc->bank == S1_MIDI_BANK_MULTI) {
                uint8_t idx = (mc->port[k].cfg.multi_cc_idx < S1_MIDI_TOTAL_CCS) ? mc->port[k].cfg.multi_cc_idx : 0u;
                uint8_t b = (uint8_t)(idx / S1_MIDI_CC_PER_BANK);
                uint8_t s = (uint8_t)(idx % S1_MIDI_CC_PER_BANK);
                snprintf(top_l, sizeof(top_l), "K%u P%u:%s", (unsigned)(k + S1_KNOB_LABEL_BASE), (unsigned)(k + 1u), mc->port[k].cfg.cc_lbl[b][s]);
                snprintf(top_r, sizeof(top_r), "MLT");
                snprintf(big, sizeof(big), "C%03u", (unsigned)mc->port[k].cfg.cc_num[b][s]);
                bar_val = (uint16_t)(((uint32_t)mc->port[k].cfg.cc_num[b][s] * 32767u) / 127u);
            } else {
                uint8_t b = mc->bank;
                snprintf(top_l, sizeof(top_l), "K%u %s", (unsigned)(k + S1_KNOB_LABEL_BASE), mp->cfg.cc_lbl[b][k]);
                snprintf(top_r, sizeof(top_r), "MAP");
                snprintf(big, sizeof(big), "C%03u", (unsigned)mp->cfg.cc_num[b][k]);
                bar_val = (uint16_t)(((uint32_t)mp->cfg.cc_num[b][k] * 32767u) / 127u);
            }
        } else if (mc->bank == S1_MIDI_BANK_MULTI) {
            const s1_midi_port_t *tp = &mc->port[k];
            uint8_t idx = (tp->cfg.multi_cc_idx < S1_MIDI_TOTAL_CCS) ? tp->cfg.multi_cc_idx : 0u;
            uint8_t b = (uint8_t)(idx / S1_MIDI_CC_PER_BANK);
            uint8_t s = (uint8_t)(idx % S1_MIDI_CC_PER_BANK);
            uint8_t val = tp->cc_val[b][s];
            snprintf(top_l, sizeof(top_l), "P%u %s", (unsigned)(k + 1u), tp->cfg.cc_lbl[b][s]);
            snprintf(top_r, sizeof(top_r), "C%03u", (unsigned)tp->cfg.cc_num[b][s]);
            snprintf(big, sizeof(big), "%3u", (unsigned)val);
            bar_val = (uint16_t)(((uint32_t)val * 32767u) / 127u);
            bar_col = sys->midi_ports[k].connected ? violet : grey;
        } else {
            uint8_t b = mc->bank;
            uint8_t val = mp->cc_val[b][k];
            snprintf(top_l, sizeof(top_l), "K%u %s", (unsigned)(k + S1_KNOB_LABEL_BASE), mp->cfg.cc_lbl[b][k]);
            snprintf(top_r, sizeof(top_r), "C%03u", (unsigned)mp->cfg.cc_num[b][k]);
            snprintf(big, sizeof(big), "%3u", (unsigned)val);
            bar_val = (uint16_t)(((uint32_t)val * 32767u) / 127u);
            bar_col = (k == 0u) ? cyan : acc;
        }

        s1_text(fb, cx + 5, cy + 4, top_l, m_disc ? grey : (mc->edit_open ? amber : cyan), 1);
        int rx = cx + 113 - (int)strlen(top_r) * 6;
        s1_text(fb, rx, cy + 4, top_r, m_disc ? grey : dim, 1);
        s1_text(fb, cx + 6, cy + 16, big, m_disc ? grey : fg, 2);
        s1_bar(fb, cx + 6, cy + 39, 105, 7, bar_val, bar_col, s1_rgb(22, 28, 34));
    }

    /* ---- 4. Mini 27-Key Strip + Active Notes + Master Mini Meter (y=161..206) ---- */
    draw_card(fb, 2, 161, 236, 45, card, brd);
    {
        uint32_t act_k = s1_midi_ctrl_active_key_mask(mc, ui->prev_keys, mix->song_root, mix->song_scale);
        s1_voc_cfg_t tmp_v;
        s1_voc_cfg_default(&tmp_v);
        tmp_v.root  = mix->song_root;
        tmp_v.scale = mix->song_scale;

        /* 16 white keys (x=8..231, 14px pitch) */
        for (uint8_t w = 0u; w < S1_VOC_WHITE_KEYS; w++) {
            uint8_t k = s1_voc_white_keys[w];
            int kx = 8 + (int)w * 14;
            bool down = ((act_k & (1u << k)) != 0u);
            bool mark = (mp->cfg.key_mode == S1_MIDI_KEY_SCL)
                            ? s1_voc_is_root_wkey(&tmp_v, w)
                            : (k == 7u || k == 19u);
            uint16_t kwc = down ? cyan : (mark ? s1_rgb(72, 152, 164) : s1_rgb(224, 234, 238));
            s1_fill(fb, kx, 165, 13, 22, kwc);
        }
        /* 11 black keys drawn over white key gaps */
        static const uint8_t k_bk_idx[11]  = { 1u, 3u, 5u, 8u, 10u, 13u, 15u, 17u, 20u, 22u, 25u };
        static const uint8_t k_bk_wpos[11] = { 0u, 1u, 2u, 4u,  5u,  7u,  8u,  9u, 11u, 12u, 14u };
        for (uint8_t b = 0u; b < 11u; b++) {
            uint8_t k = k_bk_idx[b];
            int bx = 8 + (int)k_bk_wpos[b] * 14 + 10;
            bool down = ((act_k & (1u << k)) != 0u);
            uint16_t bkc = down ? amber :
                           (mp->cfg.key_mode == S1_MIDI_KEY_SCL ? s1_rgb(40, 48, 56) :
                           (mp->cfg.key_mode == S1_MIDI_KEY_SNP ? s1_rgb(18, 28, 36) :
                            s1_rgb(8, 12, 16)));
            draw_card(fb, bx, 165, 8, 13, bkc, down ? fg : s1_rgb(72, 92, 104));
        }

        /* Active note readout + compact Master L/R meter */
        char notes_str[28];
        notes_str[0] = '\0';
        size_t pos = 0u;
        uint8_t seen_notes[4];
        uint8_t shown = 0u;
        if (mp->cfg.arp_mode != S1_MIDI_ARP_OFF && mp->arp_playing_note != 0xFFu) {
            char nb[6];
            s1_midi_note_name(mp->arp_playing_note, nb);
            int w = snprintf(notes_str, sizeof(notes_str), "ARP %s", nb);
            if (w > 0) {
                pos = (size_t)w;
                seen_notes[shown++] = mp->arp_playing_note;
            }
        }
        for (uint8_t pass = 0u; pass < 2u && shown < 4u; pass++) {
            const uint8_t *src = (pass == 0u) ? mp->live_notes : mp->held_notes;
            for (uint8_t i = 0u; i < S1_MIDI_MAX_HOLD && shown < 4u; i++) {
                uint8_t n = src[i];
                if (n == 0xFFu) continue;
                bool dup = false;
                for (uint8_t j = 0u; j < shown; j++) {
                    if (seen_notes[j] == n) { dup = true; break; }
                }
                if (dup) continue;
                seen_notes[shown] = n;
                char nb[6];
                s1_midi_note_name(n, nb);
                int w = snprintf(notes_str + pos, sizeof(notes_str) - pos, "%s%s", shown ? " " : "", nb);
                if (w > 0 && pos + (size_t)w < sizeof(notes_str)) {
                    pos += (size_t)w;
                    shown++;
                }
            }
        }
        s1_text(fb, 6, 192, shown ? notes_str : "READY", shown ? cyan : dim, 1);

        s1_text(fb, 114, 192, "MST", dim, 1);
        s1_meter(fb, 136, 191, 98, 3, mix->master_peak_l, s1_rgb(22, 28, 34));
        s1_meter(fb, 136, 196, 98, 3, mix->master_peak_r, s1_rgb(22, 28, 34));
    }

    /* ---- 5. Bottom Status Strip (y=207..238) ---- */
    {
        int py = 207;
        bool hud_on = (ui->hud_msg[0] != '\0' && (int32_t)(ui->hud_until_ms - now_ms) > 0);
        uint16_t sbrd = mc->edit_open ? amber : cyan;
        draw_card(fb, 2, py, 236, 32, card, sbrd);

        if (render_hold_progress(ui, fb, mix, now_ms)) {
            /* Hold-to-confirm bar overlays top of bottom strip */
        } else if (hud_on) {
            draw_centered_hud(fb, py + 9, py + 12, ui->hud_msg, fg);
        } else {
            char title[24];
            static const char *const k_epn[S1_MIDI_EDIT_PAGES] = { "ROUT", "PLAY", "ARP", "MAP" };
            if (mc->edit_open) {
                uint8_t ep = (mc->edit_page < S1_MIDI_EDIT_PAGES) ? mc->edit_page : 0u;
                snprintf(title, sizeof(title), "MIDI EDIT %u/4 %s", (unsigned)(ep + 1u), k_epn[ep]);
            } else {
                snprintf(title, sizeof(title), "%u/4 %s", (unsigned)(mc->bank + 1u), s1_midi_bank_name(mc->bank));
            }
            s1_text(fb, 6, py + 4, title, sbrd, 1);
            draw_rtext(fb, py + 4,
                       (S1_KNOB_LABEL_BASE > 1u) ? "CHD/ARP:ON PARA:EDIT" : "ENV/ARP:ON EDT:EDIT", dim);

            char foot[40];
            if (mix->ch[ap].active) {
                unsigned pct = pct200((int)mix->ch[ap].level);
                snprintf(foot, sizeof(foot),
                         (S1_KNOB_LABEL_BASE > 1u) ? "K2:CH%u %u%%  K3:PGM  PLAY:HLD" : "SEL:CH%u %u%%  ALG:PGM  PLAY:HLD",
                         (unsigned)(ap + 1u), pct);
            } else {
                snprintf(foot, sizeof(foot),
                         (S1_KNOB_LABEL_BASE > 1u) ? "K2:MST TRIM  K3:PGM  PLAY:HLD" : "SEL:MST TRIM  ALG:PGM  PLAY:HLD");
            }
            s1_text(fb, 6, py + 19, foot, dim, 1);
        }
    }
}

static void render_ble_devices_screen(const s1_ui_t *ui, uint16_t *fb,
                                      const s1_sys_status_t *sys, uint32_t now_ms) {
    uint16_t bg    = s1_rgb(0, 0, 0);
    uint16_t card  = s1_rgb(10, 14, 18);
    uint16_t selbg = s1_rgb(20, 62, 74);
    uint16_t fg    = s1_rgb(255, 255, 255);
    uint16_t acc   = s1_rgb(56, 255, 196);
    uint16_t amber = s1_rgb(255, 208, 64);
    uint16_t cyan  = s1_rgb(96, 232, 255);
    uint16_t red   = s1_rgb(255, 84, 84);
    uint16_t dim   = s1_rgb(176, 198, 210);

    s1_fill(fb, 0, 0, S1_FB_W, S1_FB_H, bg);
    s1_rect(fb, 2, 2, 236, 236, acc);
    s1_fill(fb, 2, 2, 236, 20, s1_rgb(20, 68, 62));
    s1_text(fb, 10, 8, "SUM", fg, 1);
    s1_text(fb, 28, 8, "-1", amber, 1);
    s1_text(fb, 48, 8, "BLE DEVICES", cyan, 1);

    const char *pill = sys->ble_scan_paused ? "[REC!]" :
                       (sys->ble_cen_phase == S1_BLEC_CONNECTED) ? "[CONN]" :
                       (sys->ble_cen_phase == S1_BLEC_PAIRING) ? "[PAIR]" :
                       (sys->ble_cen_phase == S1_BLEC_CONNECTING) ? "[..]" :
                       (sys->ble_cen_phase == S1_BLEC_SCANNING) ? "[SCAN]" : "[ADV]";
    uint16_t pcol = sys->ble_scan_paused ? amber :
                    (sys->ble_cen_phase == S1_BLEC_CONNECTED) ? cyan :
                    (sys->ble_cen_phase == S1_BLEC_FAILED) ? red : acc;
    draw_rtext(fb, 8, pill, pcol);

    /* Status strip */
    draw_card(fb, 4, 25, 232, 18, card, s1_rgb(72, 148, 152));
    const char *stxt = sys->ble_status_msg[0] ? sys->ble_status_msg :
                       sys->ble_scan_paused ? "SCAN PAUSED (REC)" :
                       (sys->ble_cen_phase == S1_BLEC_CONNECTED && sys->ble_peer_name[0]) ? sys->ble_peer_name :
                       "SCANNING BLE-MIDI...";
    uint16_t scol = (sys->ble_cen_phase == S1_BLEC_FAILED) ? red :
                    (sys->ble_cen_phase == S1_BLEC_CONNECTED) ? cyan :
                    sys->ble_scan_paused ? amber : dim;
    s1_text(fb, 10, 31, stxt, scol, 1);

    /* Scrollable device list (up to 8 visible rows, 18 px each) */
    uint8_t extra = sys->ble_has_last ? 2u : 0u;
    uint8_t total = (uint8_t)(1u + extra + sys->ble_scan_cnt);
    uint8_t sel   = (ui->ble_dev_sel < total) ? ui->ble_dev_sel : (uint8_t)(total - 1u);
    uint8_t start = (sel >= 8u) ? (uint8_t)(sel - 7u) : 0u;
    uint8_t shown = 0u;
    for (uint8_t r = start; r < total && shown < 8u; r++, shown++) {
        int ry = 46 + (int)shown * 19;
        bool is_sel = (r == sel);
        if (is_sel) {
            s1_fill(fb, 4, ry, 232, 17, selbg);
            s1_fill(fb, 4, ry, 3, 17, acc);
            s1_text(fb, 10, ry + 5, ">", amber, 1);
        }
        char label[28];
        if (r == 0u) {
            snprintf(label, sizeof(label), "PERIPHERAL (ADV)");
            s1_text(fb, 19, ry + 5, label, is_sel ? fg : dim, 1);
            if (!sys->ble_sel_last && !sys->ble_is_central) {
                draw_rtext(fb, ry + 5, "[*]", acc);
            }
        } else if (sys->ble_has_last && r == 1u) {
            snprintf(label, sizeof(label), "LAST: %.14s",
                     sys->ble_last_name[0] ? sys->ble_last_name : "DEVICE");
            s1_text(fb, 19, ry + 5, label, is_sel ? fg : cyan, 1);
            if (sys->ble_is_central && sys->ble_connected) {
                draw_rtext(fb, ry + 5, "[ON]", cyan);
            } else if (sys->ble_sel_last) {
                draw_rtext(fb, ry + 5, "[*]", amber);
            }
        } else if (sys->ble_has_last && r == 2u) {
            s1_text(fb, 19, ry + 5, "FORGET LAST", is_sel ? red : dim, 1);
        } else {
            uint8_t pidx = (uint8_t)(r - (1u + extra));
            if (pidx < sys->ble_scan_cnt) {
                const s1_ble_peer_item_t *it = &sys->ble_scan_list[pidx];
                s1_text(fb, 19, ry + 5, it->name, is_sel ? fg : acc, 1);
                for (int b = 0; b < 3; b++) {
                    int bh = 3 + b * 2;
                    uint16_t bc = (b < (int)it->bars) ? ((it->bars >= 3u) ? acc : amber) : s1_rgb(48, 58, 66);
                    s1_fill(fb, 214 + b * 5, ry + 13 - bh, 3, bh, bc);
                }
            }
        }
    }

    if (sys->ble_scan_cnt == 0u && !sys->ble_scan_paused) {
        int ny = 46 + (int)shown * 19 + 4;
        if (ny < 196) {
            s1_text(fb, 19, ny, "(LISTENING FOR MIDI...)", dim, 1);
        }
    }

    /* Bottom hint bar (or active HUD) */
    bool hud_on = (ui->hud_msg[0] != '\0' && (int32_t)(ui->hud_until_ms - now_ms) > 0);
    s1_fill(fb, 3, 214, 234, 23, s1_rgb(16, 46, 44));
    if (hud_on) {
        draw_centered_hud(fb, 219, 222, ui->hud_msg, amber);
    } else {
        s1_text(fb, 10, 222,
                (S1_KNOB_LABEL_BASE > 1u) ? "K4/K5:NAV K2:PICK OCT-:BACK" : "PRE/K1:NAV SEL:PICK OCT-:BACK",
                acc, 1);
    }
}

static void render_qr_screen(const s1_ui_t *ui, uint16_t *fb, const s1_sys_status_t *sys) {
    uint16_t bg    = s1_rgb(0, 0, 0);
    uint16_t fg    = s1_rgb(255, 255, 255);
    uint16_t acc   = s1_rgb(56, 255, 196);
    uint16_t amber = s1_rgb(255, 208, 64);
    uint16_t cyan  = s1_rgb(96, 232, 255);
    uint16_t dim   = s1_rgb(176, 198, 210);

    s1_fill(fb, 0, 0, S1_FB_W, S1_FB_H, bg);
    s1_rect(fb, 2, 2, 236, 236, acc);
    s1_fill(fb, 2, 2, 236, 20, s1_rgb(20, 68, 62));
    s1_text(fb, 10, 8, "SUM", fg, 1);
    s1_text(fb, 28, 8, "-1", amber, 1);
    bool wifi_qr = (ui->qr_open == 2u);
    s1_text(fb, 48, 8, wifi_qr ? "SOFTAP WIFI QR" : "BBS QUICK CONNECT", cyan, 1);

    char payload[56];
    char caption[40];
    if (wifi_qr) {
        snprintf(payload, sizeof(payload), "WIFI:T:WPA;S:SUM-1;P:SUM1DEBUG;;");
        snprintf(caption, sizeof(caption), "SSID: SUM-1  PW: SUM1DEBUG");
    } else {
        const char *ip = (sys->wifi_ip_str && sys->wifi_ip_str[0]) ? sys->wifi_ip_str : "192.168.4.1";
        snprintf(payload, sizeof(payload), "http://%.36s", ip);
        snprintf(caption, sizeof(caption), "http://%.28s", ip);
    }

    uint8_t mod[S1_QR_MAX_CELLS];
    uint8_t sz = s1_qr_encode(payload, mod, sizeof(mod));
    if (sz > 0u) {
        int mpx = (sz <= 25u) ? 6 : 5;
        int qpx = (int)sz * mpx;
        int pad = 6;
        int box = qpx + pad * 2;
        int bx  = (S1_FB_W - box) / 2;
        int by  = 28;
        s1_fill(fb, bx, by, box, box, fg);
        for (int y = 0; y < (int)sz; y++) {
            for (int x = 0; x < (int)sz; x++) {
                if (mod[y * sz + x]) {
                    s1_fill(fb, bx + pad + x * mpx, by + pad + y * mpx, mpx, mpx, bg);
                }
            }
        }
    } else {
        s1_text(fb, 66, 108, "QR ENCODE ERR", amber, 1);
    }

    int clen = (int)strlen(caption);
    int cx = 120 - clen * 3;
    if (cx < 6) cx = 6;
    s1_text(fb, cx, 198, caption, fg, 1);
    s1_text(fb, 54, 208, wifi_qr ? "SCAN TO JOIN HOTSPOT" : "SCAN TO OPEN BBS", dim, 1);

    s1_fill(fb, 3, 219, 234, 18, s1_rgb(16, 46, 44));
    s1_text(fb, 34, 224, "SEL:URL/WIFI  HOME:BACK", acc, 1);
}

static void render_quick_map_overlay(const s1_ui_t *ui, uint16_t *fb) {
    uint16_t bg    = s1_rgb(6, 10, 14);
    uint16_t card  = s1_rgb(12, 18, 24);
    uint16_t fg    = s1_rgb(255, 255, 255);
    uint16_t acc   = s1_rgb(56, 255, 196);
    uint16_t amb   = s1_rgb(255, 208, 64);
    uint16_t cyn   = s1_rgb(96, 232, 255);
    uint16_t mag   = s1_rgb(232, 148, 255);
    uint16_t red   = s1_rgb(255, 84, 84);
    uint16_t dim   = s1_rgb(176, 198, 210);
    bool is_smk = (S1_KNOB_LABEL_BASE > 1u);
    bool in_seq = (ui->screen == S1_SCR_MIDI);
    bool in_voc = (ui->screen == S1_SCR_MIXER && ui->k_mode == S1_KMODE_VOC);

    s1_fill(fb, 8, 24, 224, 196, bg);
    s1_rect(fb, 8, 24, 224, 196, acc);
    s1_rect(fb, 9, 25, 222, 194, acc);
    s1_fill(fb, 10, 26, 220, 18, s1_rgb(16, 48, 46));
    const char *title = in_seq ? "QUICK MAP: SEQ" : (in_voc ? "QUICK MAP: VOC" : "QUICK MAP: MIXER");
    s1_text(fb, 16, 31, title, acc, 1);
    s1_text(fb, 168, 31, is_smk ? "SMK-37" : "FM-1", amb, 1);

    if (is_smk) {
        /* 2x8 RGB pad grid diagram */
        int gx = 16, gy = 54, pw = 25, ph = 24;
        for (int p = 0; p < 16; p++) {
            int col = p & 7;
            int row = p >> 3;
            int x = gx + col * (pw + 1);
            int y = gy + row * (ph + 4);
            uint16_t fill = card;
            uint16_t brd  = dim;
            const char *lbl = "";
            if (in_seq) {
                if (row == 0 && col < 4) { fill = s1_rgb(14, 52, 68); brd = cyn; static const char *const t[4]={"P1","P2","P3","P4"}; lbl = t[col]; }
                else if (row == 0) { static const char *const t[4]={"HLD","LYR","CLK","PNC"}; fill = s1_rgb(42, 22, 58); brd = mag; lbl = t[col-4]; }
                else if (col < 4) { static const char *const t[4]={"B1","B2","B3","B4"}; fill = s1_rgb(18, 48, 38); brd = acc; lbl = t[col]; }
                else { static const char *const t[4]={"M1","M2","M3","M4"}; fill = s1_rgb(56, 24, 14); brd = amb; lbl = t[col-4]; }
            } else {
                if (row == 0) { fill = s1_rgb(12, 48, 42); brd = acc; static const char *const t[8]={"F1","F2","F3","F4","F5","F6","F7","F8"}; lbl = t[col]; }
                else if (col < 4) { fill = s1_rgb(16, 40, 74); brd = cyn; static const char *const t[4]={"C1","C2","C3","C4"}; lbl = t[col]; }
                else { fill = s1_rgb(56, 26, 12); brd = amb; static const char *const t[4]={"M1","M2","M3","M4"}; lbl = t[col-4]; }
            }
            s1_fill(fb, x, y, pw, ph, fill);
            s1_rect(fb, x, y, pw, ph, brd);
            s1_text(fb, x + (pw - (int)strlen(lbl) * 6) / 2, y + 8, lbl, fg, 1);
        }
        if (in_seq) {
            s1_text(fb, 16, 118, "CHD/ARP: ON/OFF (HOLD:EDIT)", cyn, 1);
            s1_text(fb, 16, 131, "NOTE REP: TAP/CLK  PARA:PG", fg, 1);
            s1_text(fb, 16, 144, "K5-8:CC  K2:VOL  K3:PGM", dim, 1);
            s1_text(fb, 16, 157, "HOLD REC: MIDI PANIC", red, 1);
        } else {
            s1_text(fb, 16, 118, "</>: FX 1-8 / 9-16  KBK:EQ", acc, 1);
            s1_text(fb, 16, 131, "PATCH+P9/10: SCENES 1/2", mag, 1);
            s1_text(fb, 16, 144, "SEQ+TOP PADS: MIDI TARGETS", cyn, 1);
            s1_text(fb, 16, 157, "HOLD PATCH: USB NAMES", fg, 1);
            s1_text(fb, 16, 170, "HOLD REC: RST  FBK:FADERS", amb, 1);
        }
    } else {
        /* Mini 27-key FM-1 keyboard legend */
        int kx = 16, ky = 54;
        for (int w = 0; w < 16; w++) {
            uint16_t wc = (w >= 13 && !in_voc) ? s1_rgb(48, 34, 62) : s1_rgb(206, 218, 224);
            s1_fill(fb, kx + w * 13, ky, 12, 34, wc);
        }
        static const uint8_t k_bp[11] = { 0, 1, 2, 4, 5, 7, 8, 9, 11, 12, 14 };
        for (int b = 0; b < 11; b++) {
            uint16_t bc = (b < 4) ? cyn : (b < 8) ? red : (b < 10) ? mag : amb;
            s1_fill(fb, kx + (int)k_bp[b] * 13 + 8, ky, 8, 20, bc);
        }
        s1_text(fb, 16, 94,  "BK1-4:CH", cyn, 1);
        s1_text(fb, 70, 94,  "BK5-8:MUTE", red, 1);
        s1_text(fb, 136, 94, "9-10:SC", mag, 1);
        s1_text(fb, 184, 94, "11:EQ", amb, 1);

        if (in_seq) {
            s1_text(fb, 16, 114, "SEL:PORT  HOLD SEL:LYR ALL", cyn, 1);
            s1_text(fb, 16, 127, "FX:CC BNK  PLAY:HOLD LATCH", acc, 1);
            s1_text(fb, 16, 140, "ENV/ARP:ON (HOLD:EDIT 2/3)", fg, 1);
            s1_text(fb, 16, 153, "LFO:TAP/CLK  HOLD REC:PNC", amb, 1);
        } else if (in_voc) {
            s1_text(fb, 16, 114, "WKEYS:PLAY  BK11:HOLD", mag, 1);
            s1_text(fb, 16, 127, "K1:CAR K2:FMT K3:REL K4:CH", fg, 1);
            s1_text(fb, 16, 140, "OCT-/+:OCTAVE  SEL:MIX", cyn, 1);
            s1_text(fb, 16, 153, "LFO / HOME: EXIT VOCODER", dim, 1);
        } else {
            s1_text(fb, 16, 114, "W1-13:LP..ST  14-16:TN/CH/FB", acc, 1);
            s1_text(fb, 16, 127, "OCT-:FX BYP   OCT+:M FADE", cyn, 1);
            s1_text(fb, 16, 140, "ARP:TAP/CLK   ENV:LVLS/FX", fg, 1);
            s1_text(fb, 16, 153, "HOLD HOME: USB NAMES", fg, 1);
            s1_text(fb, 16, 166, "HOLD REC: RST  EDIT: 1-3 PG", amb, 1);
        }
    }
    s1_fill(fb, 10, 194, 220, 24, s1_rgb(16, 46, 44));
    s1_text(fb, 54, 202, is_smk ? "RELEASE GLOBE TO CLOSE" : "RELEASE GLO TO CLOSE", acc, 1);
}

static void render_passkey_overlay(uint16_t *fb, uint32_t passkey) {
    uint16_t bg    = s1_rgb(12, 18, 24);
    uint16_t amber = s1_rgb(255, 208, 64);
    uint16_t cyan  = s1_rgb(96, 232, 255);
    uint16_t fg    = s1_rgb(255, 255, 255);
    s1_fill(fb, 22, 68, 196, 104, bg);
    s1_rect(fb, 22, 68, 196, 104, amber);
    s1_rect(fb, 23, 69, 194, 102, amber);
    s1_fill(fb, 24, 70, 192, 20, s1_rgb(48, 36, 10));
    s1_text(fb, 42, 76, "BLE PAIRING PASSKEY", amber, 1);
    char pk[12];
    snprintf(pk, sizeof(pk), "%06u", (unsigned)(passkey % 1000000u));
    /* 6 chars * 12px = 72px centered in 240px -> x = 84 */
    s1_text(fb, 84, 108, pk, cyan, 2);
    s1_text(fb, 66, 146, "ENTER ON DEVICE", fg, 1);
}

void s1_ui_render(const s1_ui_t *ui, uint16_t *fb, const s1_mixer_t *mix,
                  const s1_sched_t *sched, const s1_sys_status_t *sys, uint32_t now_ms) {
    if (!ui || !fb || !mix || !sched || !sys) return;
    if (ui->screen == S1_SCR_GLO) {
        if (ui->qr_open) {
            render_qr_screen(ui, fb, sys);
        } else if (ui->ble_devs_open) {
            render_ble_devices_screen(ui, fb, sys, now_ms);
        } else {
            render_glo_screen(ui, fb, mix, sched, sys, now_ms);
        }
    } else if (ui->screen == S1_SCR_USB_TECH) {
        render_usb_tech_screen(ui, fb, mix, sched, sys, now_ms);
    } else if (ui->screen == S1_SCR_MIDI) {
        render_midi_screen(ui, fb, mix, sched, sys, now_ms);
    } else {
        render_mixer_screen(ui, fb, mix, sched, sys, now_ms);
    }
    if (ui->quick_map_open) {
        render_quick_map_overlay(ui, fb);
    }
    if (sys->ble_passkey_valid) {
        render_passkey_overlay(fb, sys->ble_passkey);
    }
}
