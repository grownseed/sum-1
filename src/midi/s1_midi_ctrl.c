/* SPDX-License-Identifier: MPL-2.0 */
#include "s1_midi_ctrl.h"
#include "../mix/s1_vocoder.h"
#include <stdio.h>
#include <string.h>

#define S1_MIDI_ARP_POOL_MAX 64u

static const uint8_t k_def_cc_num[S1_MIDI_CC_BANKS][S1_MIDI_CC_PER_BANK] = {
    { 74u, 71u, 73u, 72u }, /* 1/4 SYNTH */
    {  1u, 11u, 91u, 93u }, /* 2/4 MOD/FX */
    {  7u, 10u, 64u, 75u }  /* 3/4 MIX/USR */
};

static const char k_def_cc_lbl[S1_MIDI_CC_BANKS][S1_MIDI_CC_PER_BANK][5] = {
    { "CUT", "RES", "ATK", "REL" },
    { "MOD", "EXP", "REV", "CHO" },
    { "VOL", "PAN", "SUS", "BRT" }
};

static const uint8_t k_def_cc_val[S1_MIDI_CC_BANKS][S1_MIDI_CC_PER_BANK] = {
    {  96u,  24u, 16u, 48u },
    {   0u, 127u, 32u,  0u },
    { 100u,  64u,  0u, 64u }
};

static const uint8_t k_white_keys[S1_VOC_WHITE_KEYS] = {
    0u, 2u, 4u, 6u, 7u, 9u, 11u, 12u, 14u, 16u, 18u, 19u, 21u, 23u, 24u, 26u
};

static const uint8_t k_arp_div_ticks[S1_MIDI_DIV_COUNT] = {
    24u, 12u, 8u, 6u, 4u, 3u
};

typedef struct {
    uint8_t len;
    uint8_t iv[12];
} midi_scl_def_t;

static const midi_scl_def_t k_midi_scales[S1_VOC_SCL_COUNT] = {
    { 12u, { 0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 10u, 11u } },
    {  7u, { 0u, 2u, 4u, 5u, 7u, 9u, 11u } },
    {  7u, { 0u, 2u, 3u, 5u, 7u, 8u, 10u } },
    {  7u, { 0u, 2u, 3u, 5u, 7u, 9u, 10u } },
    {  7u, { 0u, 2u, 4u, 5u, 7u, 9u, 10u } },
    {  5u, { 0u, 2u, 4u, 7u, 9u } },
    {  5u, { 0u, 3u, 5u, 7u, 10u } },
    {  6u, { 0u, 3u, 5u, 6u, 7u, 10u } }
};

static inline int clamp_i(int v, int lo, int hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

static inline int wrap_i(int v, int mod) {
    int r = v % mod;
    return (r < 0) ? (r + mod) : r;
}

static void emit_evt(s1_midi_out_buf_t *out, uint8_t port_mask, uint32_t ump, bool coalesce) {
    if (!out || port_mask == 0u || out->cnt >= S1_MIDI_OUT_CAP) return;
    out->evts[out->cnt].port_mask = (uint8_t)(port_mask & 0x0Fu);
    out->evts[out->cnt].coalesce  = coalesce ? 1u : 0u;
    out->evts[out->cnt].ump       = ump;
    out->cnt++;
}

static int find_white_key_deg(uint8_t key_idx) {
    for (uint8_t w = 0u; w < S1_VOC_WHITE_KEYS; w++) {
        if (k_white_keys[w] == key_idx) return (int)w;
    }
    return -1;
}

static bool note_in_arr(const uint8_t arr[S1_MIDI_MAX_HOLD], uint8_t note) {
    for (uint8_t i = 0u; i < S1_MIDI_MAX_HOLD; i++) {
        if (arr[i] == note) return true;
    }
    return false;
}

static bool add_note_vel_slot(uint8_t arr[S1_MIDI_MAX_HOLD], uint8_t vels[S1_MIDI_MAX_HOLD],
                              uint8_t note, uint8_t vel) {
    for (uint8_t i = 0u; i < S1_MIDI_MAX_HOLD; i++) {
        if (arr[i] == note) {
            if (vels) vels[i] = vel;
            return true;
        }
    }
    for (uint8_t i = 0u; i < S1_MIDI_MAX_HOLD; i++) {
        if (arr[i] == 0xFFu) {
            arr[i] = note;
            if (vels) vels[i] = vel;
            return true;
        }
    }
    return false;
}

static void remove_note_vel_slot(uint8_t arr[S1_MIDI_MAX_HOLD], uint8_t vels[S1_MIDI_MAX_HOLD],
                                 uint8_t note) {
    for (uint8_t i = 0u; i < S1_MIDI_MAX_HOLD; i++) {
        if (arr[i] == note) {
            arr[i] = 0xFFu;
            if (vels) vels[i] = 0u;
        }
    }
}

static bool any_note_in_arr(const uint8_t arr[S1_MIDI_MAX_HOLD]) {
    for (uint8_t i = 0u; i < S1_MIDI_MAX_HOLD; i++) {
        if (arr[i] != 0xFFu) return true;
    }
    return false;
}

static bool arp_has_notes(const s1_midi_port_t *mp) {
    if (any_note_in_arr(mp->live_notes)) return true;
    if (mp->hold_on && any_note_in_arr(mp->held_notes)) return true;
    return false;
}

static void release_note_array(s1_midi_port_t *p, uint8_t port,
                               uint8_t arr[S1_MIDI_MAX_HOLD], uint8_t vels[S1_MIDI_MAX_HOLD],
                               const uint8_t skip_if_in[S1_MIDI_MAX_HOLD],
                               bool emit_off, s1_midi_out_buf_t *out) {
    uint8_t pmask = (uint8_t)(1u << port);
    for (uint8_t i = 0u; i < S1_MIDI_MAX_HOLD; i++) {
        uint8_t n = arr[i];
        if (n == 0xFFu) continue;
        arr[i] = 0xFFu;
        if (vels) vels[i] = 0u;
        if (emit_off && (!skip_if_in || !note_in_arr(skip_if_in, n))) {
            emit_evt(out, pmask, s1_midi_ump_note_off(p->cfg.cable, p->cfg.ch, n), false);
        }
    }
}

static void emit_unique_note_offs_all(const s1_midi_port_t *mp, uint8_t port, s1_midi_out_buf_t *out) {
    uint8_t seen[S1_MIDI_MAX_HOLD * 2u];
    uint8_t scnt = 0u;
    uint8_t pmask = (uint8_t)(1u << port);
    for (uint8_t pass = 0u; pass < 2u; pass++) {
        const uint8_t *src = (pass == 0u) ? mp->live_notes : mp->held_notes;
        for (uint8_t i = 0u; i < S1_MIDI_MAX_HOLD; i++) {
            uint8_t n = src[i];
            if (n == 0xFFu) continue;
            bool dup = false;
            for (uint8_t j = 0u; j < scnt; j++) {
                if (seen[j] == n) { dup = true; break; }
            }
            if (dup) continue;
            if (scnt < sizeof(seen)) seen[scnt++] = n;
            emit_evt(out, pmask, s1_midi_ump_note_off(mp->cfg.cable, mp->cfg.ch, n), false);
        }
    }
}

static int deg_to_midi_abs(int deg, uint8_t song_root, uint8_t song_scale) {
    uint8_t sidx = (song_scale < S1_VOC_SCL_COUNT) ? song_scale : (uint8_t)S1_VOC_SCL_MAJ;
    const midi_scl_def_t *sd = &k_midi_scales[sidx];
    int len = (int)sd->len;
    int octs = (deg >= 0) ? (deg / len) : ((deg - (len - 1)) / len);
    int step = deg - octs * len;
    int note = 48 + (int)(song_root % 12u) + octs * 12 + (int)sd->iv[step];
    return clamp_i(note, 0, 127);
}

static int snap_note_to_scale(int raw_note, uint8_t song_root, uint8_t song_scale, int *deg_out) {
    if (deg_out) *deg_out = -1;
    uint8_t sidx = (song_scale < S1_VOC_SCL_COUNT) ? song_scale : (uint8_t)S1_VOC_SCL_MAJ;
    if (sidx == S1_VOC_SCL_CHR) {
        return clamp_i(raw_note, 0, 127);
    }
    const midi_scl_def_t *sd = &k_midi_scales[sidx];
    int root = (int)(song_root % 12u);
    int rel = wrap_i(raw_note - root, 12);

    /* Search delta = 0, -1, +1, -2, +2, ... so ties snap downward */
    int best_delta = 0;
    int best_step  = 0;
    bool found = false;
    for (int dist = 0; dist <= 6 && !found; dist++) {
        int cands[2] = { -dist, dist };
        int ncand = (dist == 0) ? 1 : 2;
        for (int ci = 0; ci < ncand && !found; ci++) {
            int d = cands[ci];
            int pc = wrap_i(rel + d, 12);
            for (uint8_t s = 0u; s < sd->len; s++) {
                if ((int)sd->iv[s] == pc) {
                    best_delta = d;
                    best_step  = (int)s;
                    found = true;
                    break;
                }
            }
        }
    }

    int snapped = raw_note + best_delta;
    if (deg_out) {
        int base_c3 = 48 + root;
        int diff = snapped - base_c3;
        int octs = (diff >= 0) ? (diff / 12) : ((diff - 11) / 12);
        *deg_out = octs * (int)sd->len + best_step;
    }
    return clamp_i(snapped, 0, 127);
}

static int map_key_note_and_deg(const s1_midi_ctrl_t *mc, uint8_t port, uint8_t key_idx,
                                bool is_ext, uint8_t song_root, uint8_t song_scale,
                                int *deg_out) {
    if (deg_out) *deg_out = -1;
    if (!mc || port >= S1_MIDI_PORTS) return -1;
    uint8_t limit = is_ext ? S1_MIDI_EXT_KEY_COUNT : S1_MIDI_KEY_COUNT;
    if (key_idx >= limit) return -1;
    const s1_midi_dev_cfg_t *c = &mc->port[port].cfg;
    int oct = clamp_i((int)c->oct, -3, 3);

    if (c->key_mode == S1_MIDI_KEY_SCL) {
        int deg = -1;
        if (is_ext) {
            static const int8_t k_semi_deg[12] = { 0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6 };
            int step_in_oct = (int)k_semi_deg[key_idx % 12u];
            if (step_in_oct < 0) return -1;
            deg = (int)(key_idx / 12u) * 7 + step_in_oct;
        } else {
            deg = find_white_key_deg(key_idx);
            if (deg < 0) return -1;
        }
        uint8_t sidx = (song_scale < S1_VOC_SCL_COUNT) ? song_scale : (uint8_t)S1_VOC_SCL_MAJ;
        const midi_scl_def_t *sd = &k_midi_scales[sidx];
        int note = deg_to_midi_abs(deg + oct * (int)sd->len, song_root, song_scale);
        if (deg_out) *deg_out = deg + oct * (int)sd->len;
        return note;
    }

    int raw = (is_ext ? 48 : 53) + (int)key_idx + oct * 12;
    if (c->key_mode == S1_MIDI_KEY_SNP) {
        return snap_note_to_scale(raw, song_root, song_scale, deg_out);
    }
    return clamp_i(raw, 0, 127);
}

static uint8_t build_key_chord(const s1_midi_ctrl_t *mc, uint8_t port, uint8_t key_idx,
                               bool is_ext, uint8_t song_root, uint8_t song_scale,
                               uint8_t out_notes[4]) {
    int deg = -1;
    int base_i = map_key_note_and_deg(mc, port, key_idx, is_ext, song_root, song_scale, &deg);
    if (base_i < 0) return 0u;
    uint8_t base = (uint8_t)base_i;

    uint8_t cands[4];
    uint8_t ccnt = 1u;
    cands[0] = base;

    uint8_t chord = mc->port[port].cfg.chord_mode;
    uint8_t sidx = (song_scale < S1_VOC_SCL_COUNT) ? song_scale : (uint8_t)S1_VOC_SCL_MAJ;
    bool diatonic7 = (mc->port[port].cfg.key_mode != S1_MIDI_KEY_CHR) &&
                     (deg >= -48) && (k_midi_scales[sidx].len == 7u);
    bool minor_ish = (sidx == S1_VOC_SCL_PMN || sidx == S1_VOC_SCL_BLU);

    switch (chord) {
    case S1_MIDI_CHD_OCT:
        cands[ccnt++] = (uint8_t)clamp_i((int)base + 12, 0, 127);
        break;
    case S1_MIDI_CHD_5TH:
        cands[ccnt++] = (uint8_t)clamp_i((int)base + 7, 0, 127);
        cands[ccnt++] = (uint8_t)clamp_i((int)base + 12, 0, 127);
        break;
    case S1_MIDI_CHD_TRI:
        if (diatonic7) {
            cands[ccnt++] = (uint8_t)deg_to_midi_abs(deg + 2, song_root, song_scale);
            cands[ccnt++] = (uint8_t)deg_to_midi_abs(deg + 4, song_root, song_scale);
        } else {
            cands[ccnt++] = (uint8_t)clamp_i((int)base + (minor_ish ? 3 : 4), 0, 127);
            cands[ccnt++] = (uint8_t)clamp_i((int)base + 7, 0, 127);
        }
        break;
    case S1_MIDI_CHD_7TH:
        if (diatonic7) {
            cands[ccnt++] = (uint8_t)deg_to_midi_abs(deg + 2, song_root, song_scale);
            cands[ccnt++] = (uint8_t)deg_to_midi_abs(deg + 4, song_root, song_scale);
            cands[ccnt++] = (uint8_t)deg_to_midi_abs(deg + 6, song_root, song_scale);
        } else {
            cands[ccnt++] = (uint8_t)clamp_i((int)base + (minor_ish ? 3 : 4), 0, 127);
            cands[ccnt++] = (uint8_t)clamp_i((int)base + 7, 0, 127);
            cands[ccnt++] = (uint8_t)clamp_i((int)base + (minor_ish ? 10 : 11), 0, 127);
        }
        break;
    case S1_MIDI_CHD_SUS2:
        cands[ccnt++] = (uint8_t)clamp_i((int)base + 2, 0, 127);
        cands[ccnt++] = (uint8_t)clamp_i((int)base + 7, 0, 127);
        break;
    case S1_MIDI_CHD_SUS4:
        cands[ccnt++] = (uint8_t)clamp_i((int)base + 5, 0, 127);
        cands[ccnt++] = (uint8_t)clamp_i((int)base + 7, 0, 127);
        break;
    default:
        break;
    }

    uint8_t ucnt = 0u;
    for (uint8_t i = 0u; i < ccnt; i++) {
        bool dup = false;
        for (uint8_t j = 0u; j < ucnt; j++) {
            if (out_notes[j] == cands[i]) { dup = true; break; }
        }
        if (!dup) out_notes[ucnt++] = cands[i];
    }
    return ucnt;
}

static void arp_stop_note(s1_midi_port_t *mp, uint8_t port, s1_midi_out_buf_t *out) {
    if (mp->arp_playing_note != 0xFFu) {
        emit_evt(out, (uint8_t)(1u << port),
                 s1_midi_ump_note_off(mp->cfg.cable, mp->cfg.ch, mp->arp_playing_note), false);
        mp->arp_playing_note = 0xFFu;
    }
}

static uint32_t arp_xorshift32(s1_midi_port_t *mp) {
    uint32_t x = mp->arp_rng ? mp->arp_rng : 0x13579BDFu;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    mp->arp_rng = x;
    return x;
}

static uint8_t arp_build_pool(const s1_midi_port_t *mp,
                              uint8_t notes[S1_MIDI_ARP_POOL_MAX],
                              uint8_t vels[S1_MIDI_ARP_POOL_MAX]) {
    uint8_t base_n[S1_MIDI_MAX_HOLD];
    uint8_t base_v[S1_MIDI_MAX_HOLD];
    uint8_t bcnt = 0u;

    for (uint8_t pass = 0u; pass < 2u; pass++) {
        if (pass == 1u && !mp->hold_on) break;
        const uint8_t *sn = (pass == 0u) ? mp->live_notes : mp->held_notes;
        const uint8_t *sv = (pass == 0u) ? mp->live_vel   : mp->held_vel;
        for (uint8_t i = 0u; i < S1_MIDI_MAX_HOLD; i++) {
            uint8_t n = sn[i];
            if (n == 0xFFu) continue;
            bool dup = false;
            for (uint8_t j = 0u; j < bcnt; j++) {
                if (base_n[j] == n) { dup = true; break; }
            }
            if (dup) continue;
            uint8_t v = (sv[i] > 0u) ? sv[i] : mp->cfg.vel;
            if (v == 0u) v = 1u;
            if (bcnt < S1_MIDI_MAX_HOLD) {
                base_n[bcnt] = n;
                base_v[bcnt] = (uint8_t)(v & 0x7Fu);
                bcnt++;
            }
        }
    }
    if (bcnt == 0u) return 0u;

    uint8_t mode = mp->cfg.arp_mode;
    if (mode != S1_MIDI_ARP_ORD && mode != S1_MIDI_ARP_RND) {
        /* Insertion sort ascending by MIDI note */
        for (uint8_t i = 1u; i < bcnt; i++) {
            uint8_t kn = base_n[i];
            uint8_t kv = base_v[i];
            int j = (int)i - 1;
            while (j >= 0 && base_n[j] > kn) {
                base_n[j + 1] = base_n[j];
                base_v[j + 1] = base_v[j];
                j--;
            }
            base_n[j + 1] = kn;
            base_v[j + 1] = kv;
        }
    }

    uint8_t oct_cnt = (uint8_t)((mp->cfg.arp_oct & 3u) + 1u);
    uint8_t pcnt = 0u;
    for (uint8_t o = 0u; o < oct_cnt; o++) {
        int off = (int)o * 12;
        for (uint8_t i = 0u; i < bcnt && pcnt < S1_MIDI_ARP_POOL_MAX; i++) {
            int n = (int)base_n[i] + off;
            if (n > 127) continue;
            notes[pcnt] = (uint8_t)n;
            vels[pcnt]  = base_v[i];
            pcnt++;
        }
    }
    return pcnt;
}

static uint8_t arp_seq_push(uint8_t seq[128], uint8_t n, uint8_t v) {
    if (n < 128u) seq[n++] = v;
    return n;
}

static uint8_t arp_build_sequence(uint8_t mode, uint8_t len, uint8_t seq[128]) {
    if (len == 0u) return 0u;
    if (len == 1u) {
        seq[0] = 0u;
        return 1u;
    }
    uint8_t n = 0u;
    switch (mode) {
    case S1_MIDI_ARP_UP:
    case S1_MIDI_ARP_ORD:
        for (uint8_t i = 0u; i < len; i++) n = arp_seq_push(seq, n, i);
        break;
    case S1_MIDI_ARP_DN:
        for (int i = (int)len - 1; i >= 0; i--) n = arp_seq_push(seq, n, (uint8_t)i);
        break;
    case S1_MIDI_ARP_UD:
        for (uint8_t i = 0u; i < len; i++) n = arp_seq_push(seq, n, i);
        for (int i = (int)len - 2; i >= 1; i--) n = arp_seq_push(seq, n, (uint8_t)i);
        break;
    case S1_MIDI_ARP_DU:
        for (int i = (int)len - 1; i >= 0; i--) n = arp_seq_push(seq, n, (uint8_t)i);
        for (uint8_t i = 1u; i + 1u < len; i++) n = arp_seq_push(seq, n, i);
        break;
    case S1_MIDI_ARP_UDI:
        for (uint8_t i = 0u; i < len; i++) n = arp_seq_push(seq, n, i);
        for (int i = (int)len - 1; i >= 0; i--) n = arp_seq_push(seq, n, (uint8_t)i);
        break;
    case S1_MIDI_ARP_DUI:
        for (int i = (int)len - 1; i >= 0; i--) n = arp_seq_push(seq, n, (uint8_t)i);
        for (uint8_t i = 0u; i < len; i++) n = arp_seq_push(seq, n, i);
        break;
    case S1_MIDI_ARP_CNV:
    case S1_MIDI_ARP_CNV_D: {
        int lo = 0, hi = (int)len - 1;
        while (lo <= hi) {
            n = arp_seq_push(seq, n, (uint8_t)lo);
            if (lo < hi) n = arp_seq_push(seq, n, (uint8_t)hi);
            lo++;
            hi--;
        }
        if (mode == S1_MIDI_ARP_CNV_D && n > 2u) {
            uint8_t m = n;
            for (int i = (int)m - 2; i >= 1; i--) {
                n = arp_seq_push(seq, n, seq[i]);
            }
        }
        break;
    }
    case S1_MIDI_ARP_DIV: {
        if (len & 1u) {
            int mid = (int)(len / 2u);
            n = arp_seq_push(seq, n, (uint8_t)mid);
            for (int d = 1; d <= mid; d++) {
                n = arp_seq_push(seq, n, (uint8_t)(mid - d));
                n = arp_seq_push(seq, n, (uint8_t)(mid + d));
            }
        } else {
            int lo = (int)(len / 2u) - 1;
            int hi = (int)(len / 2u);
            while (lo >= 0) {
                n = arp_seq_push(seq, n, (uint8_t)lo);
                n = arp_seq_push(seq, n, (uint8_t)hi);
                lo--;
                hi++;
            }
        }
        break;
    }
    case S1_MIDI_ARP_THU:
    case S1_MIDI_ARP_THD:
        for (uint8_t i = 1u; i < len; i++) {
            n = arp_seq_push(seq, n, 0u);
            n = arp_seq_push(seq, n, i);
        }
        if (mode == S1_MIDI_ARP_THD && len >= 4u) {
            for (int i = (int)len - 2; i >= 2; i--) {
                n = arp_seq_push(seq, n, 0u);
                n = arp_seq_push(seq, n, (uint8_t)i);
            }
        }
        break;
    case S1_MIDI_ARP_PKU:
    case S1_MIDI_ARP_PKD: {
        uint8_t top = (uint8_t)(len - 1u);
        for (uint8_t i = 0u; i < top; i++) {
            n = arp_seq_push(seq, n, i);
            n = arp_seq_push(seq, n, top);
        }
        if (mode == S1_MIDI_ARP_PKD && len >= 4u) {
            for (int i = (int)len - 3; i >= 1; i--) {
                n = arp_seq_push(seq, n, (uint8_t)i);
                n = arp_seq_push(seq, n, top);
            }
        }
        break;
    }
    default:
        return 0u;
    }
    return n;
}

static void arp_fire_step(s1_midi_port_t *mp, uint8_t port, uint32_t now_ms,
                          uint16_t bpm, s1_midi_out_buf_t *out) {
    arp_stop_note(mp, port, out);
    if (mp->cfg.arp_mode == S1_MIDI_ARP_OFF) return;

    uint8_t notes[S1_MIDI_ARP_POOL_MAX];
    uint8_t vels[S1_MIDI_ARP_POOL_MAX];
    uint8_t len = arp_build_pool(mp, notes, vels);
    if (len == 0u) return;

    uint8_t idx = 0u;
    if (mp->cfg.arp_mode == S1_MIDI_ARP_RND) {
        idx = (uint8_t)(arp_xorshift32(mp) % len);
        if (len > 1u && idx == mp->arp_last_idx) {
            idx = (uint8_t)((idx + 1u) % len);
        }
    } else {
        uint8_t seq[128];
        uint8_t seq_len = arp_build_sequence(mp->cfg.arp_mode, len, seq);
        if (seq_len == 0u) return;
        uint8_t pos = (uint8_t)(mp->arp_step_idx % seq_len);
        idx = seq[pos];
        mp->arp_step_idx = (uint8_t)((pos + 1u) % seq_len);
    }
    mp->arp_last_idx = idx;

    uint8_t div = (mp->cfg.arp_div < S1_MIDI_DIV_COUNT) ? mp->cfg.arp_div : (uint8_t)S1_MIDI_DIV_16;
    uint32_t div_ticks = (uint32_t)k_arp_div_ticks[div];
    uint32_t eff_bpm = (bpm < 40u) ? 40u : ((bpm > 240u) ? 240u : (uint32_t)bpm);
    uint32_t step_ms = (2500u * div_ticks) / eff_bpm;
    uint32_t gate_pct = (uint32_t)clamp_i((int)mp->cfg.arp_gate, 10, 95);
    uint32_t gate_ms = (step_ms * gate_pct) / 100u;
    uint32_t max_gate = (step_ms > 14u) ? (step_ms - 4u) : step_ms;
    if (gate_ms < 10u) gate_ms = (max_gate < 10u) ? max_gate : 10u;
    if (gate_ms > max_gate) gate_ms = max_gate;

    uint8_t n = notes[idx];
    uint8_t v = vels[idx] ? vels[idx] : 1u;
    emit_evt(out, (uint8_t)(1u << port),
             s1_midi_ump_note_on(mp->cfg.cable, mp->cfg.ch, n, (uint8_t)(v & 0x7Fu)), false);
    mp->arp_playing_note = n;
    mp->arp_gate_off_ms  = now_ms + gate_ms;
}

void s1_midi_dev_cfg_default(s1_midi_dev_cfg_t *cfg) {
    if (!cfg) return;
    memset(cfg, 0, sizeof(*cfg));
    cfg->ch           = 0u;
    cfg->cable        = 0u;
    cfg->vel          = 100u;
    cfg->oct          = 0;
    cfg->key_mode     = S1_MIDI_KEY_CHR;
    cfg->clk_en       = 1u;
    cfg->pgm          = S1_MIDI_PGM_UNSET;
    cfg->multi_cc_idx = 0u;
    cfg->chord_mode   = S1_MIDI_CHD_OFF;
    cfg->arp_mode     = S1_MIDI_ARP_OFF;
    cfg->arp_div      = S1_MIDI_DIV_16;
    cfg->arp_oct      = 0u;
    cfg->arp_gate     = 60u;
    for (uint8_t b = 0u; b < S1_MIDI_CC_BANKS; b++) {
        for (uint8_t k = 0u; k < S1_MIDI_CC_PER_BANK; k++) {
            cfg->cc_num[b][k] = k_def_cc_num[b][k];
            memcpy(cfg->cc_lbl[b][k], k_def_cc_lbl[b][k], 5u);
        }
    }
}

void s1_midi_port_reset(s1_midi_port_t *p) {
    if (!p) return;
    memset(p, 0, sizeof(*p));
    s1_midi_dev_cfg_default(&p->cfg);
    for (uint8_t b = 0u; b < S1_MIDI_CC_BANKS; b++) {
        for (uint8_t k = 0u; k < S1_MIDI_CC_PER_BANK; k++) {
            p->cc_val[b][k] = k_def_cc_val[b][k];
        }
    }
    for (uint8_t i = 0u; i < S1_MIDI_MAX_HOLD; i++) {
        p->held_notes[i] = 0xFFu;
        p->live_notes[i] = 0xFFu;
        p->live_keys[i]  = 0xFFu;
    }
    p->last_chord_mode  = S1_MIDI_CHD_TRI;
    p->last_arp_mode    = S1_MIDI_ARP_UP;
    p->arp_playing_note = 0xFFu;
    p->arp_dir          = 1;
    p->arp_rng          = 0x13579BDFu;
}

void s1_midi_ctrl_init(s1_midi_ctrl_t *mc) {
    if (!mc) return;
    memset(mc, 0, sizeof(*mc));
    for (uint8_t p = 0u; p < S1_MIDI_PORTS; p++) {
        s1_midi_port_reset(&mc->port[p]);
        mc->port[p].arp_rng = 0x13579BDFu ^ ((uint32_t)(p + 1u) * 0x9E3779B9u);
    }
    mc->active_port = 0u;
    mc->target_mask = 0x01u;
    mc->layer_all   = 0u;
    mc->bank        = 0u;
    mc->edit_open   = 0u;
    mc->edit_page   = 0u;
    mc->dirty       = 0u;
}

const char *s1_midi_bank_name(uint8_t bank) {
    static const char *const k_names[S1_MIDI_BANK_COUNT] = {
        "SYNTH", "MOD/FX", "MIX/USR", "MULTI"
    };
    return (bank < S1_MIDI_BANK_COUNT) ? k_names[bank] : "SYNTH";
}

const char *s1_midi_key_mode_name(uint8_t mode) {
    static const char *const k_names[S1_MIDI_KEY_MODE_COUNT] = {
        "CHR", "SCL", "SNP"
    };
    return (mode < S1_MIDI_KEY_MODE_COUNT) ? k_names[mode] : "CHR";
}

const char *s1_midi_chord_name(uint8_t chord) {
    static const char *const k_names[S1_MIDI_CHD_COUNT] = {
        "OFF", "OCT", "5TH", "TRI", "7TH", "SS2", "SS4"
    };
    return (chord < S1_MIDI_CHD_COUNT) ? k_names[chord] : "OFF";
}

const char *s1_midi_arp_mode_name(uint8_t mode) {
    static const char *const k_names[S1_MIDI_ARP_COUNT] = {
        "OFF", "UP", "DOWN", "UP/DOWN", "DOWN/UP", "UP/DOWN+", "DOWN/UP+", "CONVERGE",
        "DIVERGE", "CNV/DIV", "THUMB UP", "THUMB UD", "PINKY UP", "PINKY UD", "ORDER", "RANDOM"
    };
    return (mode < S1_MIDI_ARP_COUNT) ? k_names[mode] : "OFF";
}

const char *s1_midi_arp_mode_tag(uint8_t mode) {
    static const char *const k_tags[S1_MIDI_ARP_COUNT] = {
        "OFF", "UP", "DN", "UD", "DU", "UD+", "DU+", "CNV",
        "DIV", "C&D", "THU", "THD", "PKU", "PKD", "ORD", "RND"
    };
    return (mode < S1_MIDI_ARP_COUNT) ? k_tags[mode] : "OFF";
}

const char *s1_midi_arp_div_name(uint8_t div) {
    static const char *const k_names[S1_MIDI_DIV_COUNT] = {
        "1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32"
    };
    return (div < S1_MIDI_DIV_COUNT) ? k_names[div] : "1/16";
}

void s1_midi_note_name(uint8_t midi_note, char out[6]) {
    static const char *const k_n[12] = {
        "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
    };
    if (!out) return;
    int oct = (int)(midi_note / 12u) - 1;
    snprintf(out, 6u, "%s%d", k_n[midi_note % 12u], oct);
}

uint8_t s1_midi_connected_mask(const s1_midi_port_info_t infos[S1_MIDI_PORTS]) {
    if (!infos) return 0u;
    uint8_t m = 0u;
    for (uint8_t i = 0u; i < S1_MIDI_PORTS; i++) {
        if (infos[i].connected) m |= (uint8_t)(1u << i);
    }
    return m;
}

uint8_t s1_midi_ctrl_clk_mask(const s1_midi_ctrl_t *mc) {
    if (!mc) return 0x0Fu;
    uint8_t m = 0u;
    for (uint8_t p = 0u; p < S1_MIDI_PORTS; p++) {
        if (mc->port[p].cfg.clk_en) m |= (uint8_t)(1u << p);
    }
    return m;
}

void s1_midi_ctrl_sync_ports(s1_midi_ctrl_t *mc, const s1_midi_port_info_t infos[S1_MIDI_PORTS]) {
    if (!mc || !infos) return;
    uint8_t cm = s1_midi_connected_mask(infos);
    if (cm == 0u) {
        mc->target_mask = (uint8_t)(1u << (mc->active_port & 3u));
        return;
    }
    if (!(cm & (1u << mc->active_port))) {
        for (uint8_t p = 0u; p < S1_MIDI_PORTS; p++) {
            if (cm & (1u << p)) {
                mc->active_port = p;
                break;
            }
        }
    }
    if (mc->layer_all) {
        mc->target_mask = cm;
    } else {
        mc->target_mask &= cm;
        mc->target_mask |= (uint8_t)(1u << mc->active_port);
    }
}

int s1_midi_ctrl_key_to_note(const s1_midi_ctrl_t *mc, uint8_t port, uint8_t key_idx,
                             uint8_t song_root, uint8_t song_scale) {
    return map_key_note_and_deg(mc, port, key_idx, false, song_root, song_scale, NULL);
}

int s1_midi_ctrl_ext_key_to_note(const s1_midi_ctrl_t *mc, uint8_t port, uint8_t ext_key_idx,
                                  uint8_t song_root, uint8_t song_scale) {
    return map_key_note_and_deg(mc, port, ext_key_idx, true, song_root, song_scale, NULL);
}

static void handle_keys_common(s1_midi_ctrl_t *mc, uint64_t down, uint64_t prev,
                               uint8_t key_count, bool is_ext,
                               const uint8_t *key_vel,
                               uint8_t song_root, uint8_t song_scale,
                               s1_midi_out_buf_t *out) {
    if (!mc) return;
    uint64_t mask = (key_count >= 64u) ? ~0ULL : ((1ULL << key_count) - 1ULL);
    down &= mask;
    prev &= mask;
    uint64_t pressed  = down & ~prev;
    uint64_t released = prev & ~down;
    if (!pressed && !released) return;

    for (uint8_t p = 0u; p < S1_MIDI_PORTS; p++) {
        if (!(mc->target_mask & (1u << p))) continue;
        s1_midi_port_t *mp = &mc->port[p];
        uint8_t pmask = (uint8_t)(1u << p);
        bool arp_on = (mp->cfg.arp_mode != S1_MIDI_ARP_OFF);
        bool had_pool = arp_has_notes(mp);
        bool cleared_old_latch = false;

        if (released) {
            for (uint8_t i = 0u; i < S1_MIDI_MAX_HOLD; i++) {
                uint8_t k = mp->live_keys[i];
                uint8_t n = mp->live_notes[i];
                if (k >= key_count || n == 0xFFu) continue;
                if (released & (1ULL << k)) {
                    mp->live_keys[i]  = 0xFFu;
                    mp->live_notes[i] = 0xFFu;
                    mp->live_vel[i]   = 0u;
                    if (!arp_on && !mp->hold_on &&
                        !note_in_arr(mp->live_notes, n) &&
                        !note_in_arr(mp->held_notes, n)) {
                        emit_evt(out, pmask, s1_midi_ump_note_off(mp->cfg.cable, mp->cfg.ch, n), false);
                    }
                }
            }
        }

        if (pressed) {
            bool had_live = any_note_in_arr(mp->live_notes);
            for (uint8_t k = 0u; k < key_count; k++) {
                if (!(pressed & (1ULL << k))) continue;
                uint8_t chord_notes[4];
                uint8_t ncnt = build_key_chord(mc, p, k, is_ext, song_root, song_scale, chord_notes);
                if (ncnt == 0u) continue;
                if (mp->hold_on && !had_live && !cleared_old_latch) {
                    cleared_old_latch = true;
                    release_note_array(mp, p, mp->held_notes, mp->held_vel,
                                       mp->live_notes, !arp_on, out);
                }
                uint8_t vel = (key_vel && key_vel[k] > 0u)
                                  ? (uint8_t)(key_vel[k] & 0x7Fu)
                                  : mp->cfg.vel;
                if (vel == 0u) vel = 1u;

                for (uint8_t ci = 0u; ci < ncnt; ci++) {
                    uint8_t n = chord_notes[ci];
                    bool already_live = note_in_arr(mp->live_notes, n);
                    bool already_held = mp->hold_on && note_in_arr(mp->held_notes, n);
                    for (uint8_t i = 0u; i < S1_MIDI_MAX_HOLD; i++) {
                        if (mp->live_keys[i] == 0xFFu) {
                            mp->live_keys[i]  = k;
                            mp->live_notes[i] = n;
                            mp->live_vel[i]   = vel;
                            break;
                        }
                    }
                    if (mp->hold_on) (void)add_note_vel_slot(mp->held_notes, mp->held_vel, n, vel);
                    if (!arp_on) {
                        /* Only re-trigger when not already held by another voice, or always for crisp re-attack */
                        (void)already_live;
                        (void)already_held;
                        emit_evt(out, pmask, s1_midi_ump_note_on(mp->cfg.cable, mp->cfg.ch, n, vel), false);
                    }
                }
            }
        }

        if (arp_on) {
            bool now_pool = arp_has_notes(mp);
            if (!now_pool) {
                arp_stop_note(mp, p, out);
                mp->arp_trig_now = 0u;
                mp->arp_step_idx = 0u;
                mp->arp_dir      = 1;
            } else if (!had_pool || (mp->hold_on && cleared_old_latch)) {
                mp->arp_step_idx = 0u;
                mp->arp_dir      = 1;
                mp->arp_trig_now = 1u;
                mp->arp_tick_rem = 0u;
            }
        }
    }
}

void s1_midi_ctrl_handle_keys(s1_midi_ctrl_t *mc, uint32_t keys_down, uint32_t prev_keys,
                              uint8_t song_root, uint8_t song_scale, s1_midi_out_buf_t *out) {
    handle_keys_common(mc, (uint64_t)keys_down, (uint64_t)prev_keys,
                       S1_MIDI_KEY_COUNT, false, NULL, song_root, song_scale, out);
}

void s1_midi_ctrl_handle_ext_keys(s1_midi_ctrl_t *mc, uint64_t ext_down, uint64_t prev_ext,
                                  const uint8_t key_vel[S1_MIDI_EXT_KEY_COUNT],
                                  uint8_t song_root, uint8_t song_scale, s1_midi_out_buf_t *out) {
    handle_keys_common(mc, ext_down, prev_ext,
                       S1_MIDI_EXT_KEY_COUNT, true, key_vel, song_root, song_scale, out);
}

void s1_midi_ctrl_send_pitch_bend(s1_midi_ctrl_t *mc, int16_t bend14, s1_midi_out_buf_t *out) {
    if (!mc) return;
    for (uint8_t p = 0u; p < S1_MIDI_PORTS; p++) {
        if (!(mc->target_mask & (1u << p))) continue;
        s1_midi_port_t *mp = &mc->port[p];
        emit_evt(out, (uint8_t)(1u << p),
                 s1_midi_ump_pitch_bend(mp->cfg.cable, mp->cfg.ch, bend14), false);
    }
}

void s1_midi_ctrl_send_mod(s1_midi_ctrl_t *mc, uint8_t mod7, s1_midi_out_buf_t *out) {
    if (!mc) return;
    uint8_t v = (uint8_t)(mod7 & 0x7Fu);
    for (uint8_t p = 0u; p < S1_MIDI_PORTS; p++) {
        if (!(mc->target_mask & (1u << p))) continue;
        s1_midi_port_t *mp = &mc->port[p];
        emit_evt(out, (uint8_t)(1u << p),
                 s1_midi_ump_cc(mp->cfg.cable, mp->cfg.ch, 1u, v), true);
    }
}

void s1_midi_ctrl_send_sustain(s1_midi_ctrl_t *mc, bool down, s1_midi_out_buf_t *out) {
    if (!mc) return;
    uint8_t v = down ? 127u : 0u;
    for (uint8_t p = 0u; p < S1_MIDI_PORTS; p++) {
        if (!(mc->target_mask & (1u << p))) continue;
        s1_midi_port_t *mp = &mc->port[p];
        emit_evt(out, (uint8_t)(1u << p),
                 s1_midi_ump_cc(mp->cfg.cable, mp->cfg.ch, 64u, v), false);
    }
}

void s1_midi_ctrl_set_chord_mode(s1_midi_ctrl_t *mc, uint8_t port, uint8_t chord_mode,
                                 s1_midi_out_buf_t *out) {
    if (!mc || port >= S1_MIDI_PORTS) return;
    uint8_t cm = (chord_mode < S1_MIDI_CHD_COUNT) ? chord_mode : (uint8_t)S1_MIDI_CHD_OFF;
    s1_midi_port_t *mp = &mc->port[port];
    if (mp->cfg.chord_mode == cm) return;
    s1_midi_ctrl_release_port(mc, port, out);
    mp->cfg.chord_mode = cm;
    if (cm != S1_MIDI_CHD_OFF) mp->last_chord_mode = cm;
    mc->dirty = 1u;
}

void s1_midi_ctrl_toggle_chord(s1_midi_ctrl_t *mc, s1_midi_out_buf_t *out,
                               char *hud, size_t hud_cap) {
    if (!mc) return;
    uint8_t ap = mc->active_port & 3u;
    uint8_t target = mc->port[ap].cfg.chord_mode
                         ? (uint8_t)S1_MIDI_CHD_OFF
                         : (mc->port[ap].last_chord_mode ? mc->port[ap].last_chord_mode : (uint8_t)S1_MIDI_CHD_TRI);
    for (uint8_t p = 0u; p < S1_MIDI_PORTS; p++) {
        if (!(mc->target_mask & (1u << p))) continue;
        s1_midi_ctrl_set_chord_mode(mc, p, target, out);
    }
    if (hud && hud_cap > 0u) {
        snprintf(hud, hud_cap, "P%u CHORD: %s", (unsigned)(ap + 1u), s1_midi_chord_name(target));
    }
}

void s1_midi_ctrl_set_arp_mode(s1_midi_ctrl_t *mc, uint8_t port, uint8_t arp_mode,
                               s1_midi_out_buf_t *out) {
    if (!mc || port >= S1_MIDI_PORTS) return;
    uint8_t am = (arp_mode < S1_MIDI_ARP_COUNT) ? arp_mode : (uint8_t)S1_MIDI_ARP_OFF;
    s1_midi_port_t *mp = &mc->port[port];
    uint8_t old = mp->cfg.arp_mode;
    if (old == am) return;

    if (am != S1_MIDI_ARP_OFF) mp->last_arp_mode = am;
    if (old == S1_MIDI_ARP_OFF && am != S1_MIDI_ARP_OFF) {
        /* Cut sustained voices and immediately begin arpeggiating any held/live pool */
        emit_unique_note_offs_all(mp, port, out);
        mp->cfg.arp_mode = am;
        mp->arp_step_idx = 0u;
        mp->arp_dir      = 1;
        mp->arp_tick_rem = 0u;
        mp->arp_free_acc = 0u;
        mp->arp_trig_now = arp_has_notes(mp) ? 1u : 0u;
    } else if (old != S1_MIDI_ARP_OFF && am == S1_MIDI_ARP_OFF) {
        arp_stop_note(mp, port, out);
        mp->cfg.arp_mode = S1_MIDI_ARP_OFF;
        mp->arp_trig_now = 0u;
        mp->arp_tick_rem = 0u;
        mp->arp_free_acc = 0u;
        for (uint8_t i = 0u; i < S1_MIDI_MAX_HOLD; i++) {
            mp->live_keys[i]  = 0xFFu;
            mp->live_notes[i] = 0xFFu;
            mp->live_vel[i]   = 0u;
            mp->held_notes[i] = 0xFFu;
            mp->held_vel[i]   = 0u;
        }
    } else {
        mp->cfg.arp_mode = am;
        mp->arp_step_idx = 0u;
        mp->arp_dir      = 1;
    }
    mc->dirty = 1u;
}

void s1_midi_ctrl_toggle_arp(s1_midi_ctrl_t *mc, s1_midi_out_buf_t *out,
                             char *hud, size_t hud_cap) {
    if (!mc) return;
    uint8_t ap = mc->active_port & 3u;
    uint8_t target = mc->port[ap].cfg.arp_mode
                         ? (uint8_t)S1_MIDI_ARP_OFF
                         : (mc->port[ap].last_arp_mode ? mc->port[ap].last_arp_mode : (uint8_t)S1_MIDI_ARP_UP);
    for (uint8_t p = 0u; p < S1_MIDI_PORTS; p++) {
        if (!(mc->target_mask & (1u << p))) continue;
        s1_midi_ctrl_set_arp_mode(mc, p, target, out);
    }
    if (hud && hud_cap > 0u) {
        snprintf(hud, hud_cap, "P%u ARP: %s", (unsigned)(ap + 1u), s1_midi_arp_mode_name(target));
    }
}

void s1_midi_ctrl_arp_flush_triggers(s1_midi_ctrl_t *mc, uint32_t now_ms, uint16_t bpm,
                                     s1_midi_out_buf_t *out) {
    if (!mc) return;
    for (uint8_t p = 0u; p < S1_MIDI_PORTS; p++) {
        s1_midi_port_t *mp = &mc->port[p];
        if (mp->cfg.arp_mode == S1_MIDI_ARP_OFF) {
            if (mp->arp_playing_note != 0xFFu) arp_stop_note(mp, p, out);
            mp->arp_trig_now = 0u;
            continue;
        }
        if (mp->arp_playing_note != 0xFFu && (int32_t)(now_ms - mp->arp_gate_off_ms) >= 0) {
            arp_stop_note(mp, p, out);
        }
        if (mp->arp_trig_now) {
            mp->arp_trig_now = 0u;
            if (arp_has_notes(mp)) {
                uint8_t div = (mp->cfg.arp_div < S1_MIDI_DIV_COUNT) ? mp->cfg.arp_div : (uint8_t)S1_MIDI_DIV_16;
                mp->arp_tick_rem = k_arp_div_ticks[div];
                mp->arp_free_acc = 0u;
                mp->arp_last_ms  = now_ms;
                arp_fire_step(mp, p, now_ms, bpm, out);
            }
        }
    }
}

void s1_midi_ctrl_arp_tick(s1_midi_ctrl_t *mc, uint32_t now_ms, uint16_t bpm,
                           uint8_t clk_ticks_24ppqn, bool ext_clk_active,
                           s1_midi_out_buf_t *out) {
    if (!mc) return;
    uint32_t eff_bpm = (bpm < 40u) ? 40u : ((bpm > 240u) ? 240u : (uint32_t)bpm);

    for (uint8_t p = 0u; p < S1_MIDI_PORTS; p++) {
        s1_midi_port_t *mp = &mc->port[p];
        if (mp->cfg.arp_mode == S1_MIDI_ARP_OFF) {
            if (mp->arp_playing_note != 0xFFu) arp_stop_note(mp, p, out);
            mp->arp_trig_now = 0u;
            mp->arp_last_ms  = now_ms;
            mp->arp_free_acc = 0u;
            continue;
        }

        uint32_t dt_ms = (mp->arp_last_ms == 0u) ? 0u : (uint32_t)(now_ms - mp->arp_last_ms);
        mp->arp_last_ms = now_ms;
        if (dt_ms > 50u) dt_ms = 50u;

        if (mp->arp_playing_note != 0xFFu && (int32_t)(now_ms - mp->arp_gate_off_ms) >= 0) {
            arp_stop_note(mp, p, out);
        }

        uint8_t ticks = 0u;
        if (ext_clk_active) {
            ticks = clk_ticks_24ppqn;
            mp->arp_free_acc = 0u;
        } else {
            mp->arp_free_acc += dt_ms * eff_bpm;
            while (mp->arp_free_acc >= 2500u && ticks < 8u) {
                mp->arp_free_acc -= 2500u;
                ticks++;
            }
        }

        if (!arp_has_notes(mp)) {
            arp_stop_note(mp, p, out);
            mp->arp_trig_now = 0u;
            mp->arp_tick_rem = 0u;
            continue;
        }

        uint8_t div = (mp->cfg.arp_div < S1_MIDI_DIV_COUNT) ? mp->cfg.arp_div : (uint8_t)S1_MIDI_DIV_16;
        uint8_t div_ticks = k_arp_div_ticks[div];

        if (mp->arp_trig_now) {
            mp->arp_trig_now = 0u;
            mp->arp_tick_rem = div_ticks;
            mp->arp_free_acc = 0u;
            arp_fire_step(mp, p, now_ms, (uint16_t)eff_bpm, out);
            continue;
        }

        if (mp->arp_tick_rem == 0u) mp->arp_tick_rem = div_ticks;
        while (ticks > 0u) {
            if (ticks >= mp->arp_tick_rem) {
                ticks = (uint8_t)(ticks - mp->arp_tick_rem);
                mp->arp_tick_rem = div_ticks;
                arp_fire_step(mp, p, now_ms, (uint16_t)eff_bpm, out);
            } else {
                mp->arp_tick_rem = (uint8_t)(mp->arp_tick_rem - ticks);
                ticks = 0u;
            }
        }
    }
}

void s1_midi_ctrl_release_live(s1_midi_ctrl_t *mc, s1_midi_out_buf_t *out) {
    if (!mc) return;
    for (uint8_t p = 0u; p < S1_MIDI_PORTS; p++) {
        s1_midi_port_t *mp = &mc->port[p];
        bool arp_on = (mp->cfg.arp_mode != S1_MIDI_ARP_OFF);
        uint8_t pmask = (uint8_t)(1u << p);
        for (uint8_t i = 0u; i < S1_MIDI_MAX_HOLD; i++) {
            uint8_t n = mp->live_notes[i];
            mp->live_notes[i] = 0xFFu;
            mp->live_vel[i]   = 0u;
            mp->live_keys[i]  = 0xFFu;
            if (!arp_on && n != 0xFFu && !mp->hold_on && !note_in_arr(mp->held_notes, n)) {
                emit_evt(out, pmask, s1_midi_ump_note_off(mp->cfg.cable, mp->cfg.ch, n), false);
            }
        }
        if (arp_on && !arp_has_notes(mp)) {
            arp_stop_note(mp, p, out);
            mp->arp_trig_now = 0u;
        }
    }
}

void s1_midi_ctrl_release_port(s1_midi_ctrl_t *mc, uint8_t port, s1_midi_out_buf_t *out) {
    if (!mc || port >= S1_MIDI_PORTS) return;
    s1_midi_port_t *mp = &mc->port[port];
    bool arp_on = (mp->cfg.arp_mode != S1_MIDI_ARP_OFF);
    for (uint8_t i = 0u; i < S1_MIDI_MAX_HOLD; i++) mp->live_keys[i] = 0xFFu;
    release_note_array(mp, port, mp->live_notes, mp->live_vel, mp->held_notes, !arp_on, out);
    release_note_array(mp, port, mp->held_notes, mp->held_vel, NULL, !arp_on, out);
    arp_stop_note(mp, port, out);
    mp->arp_trig_now = 0u;
    mp->arp_tick_rem = 0u;
    mp->hold_on = 0u;
}

void s1_midi_ctrl_toggle_hold(s1_midi_ctrl_t *mc, s1_midi_out_buf_t *out) {
    if (!mc) return;
    uint8_t ap = mc->active_port & 3u;
    uint8_t next_hold = mc->port[ap].hold_on ? 0u : 1u;
    for (uint8_t p = 0u; p < S1_MIDI_PORTS; p++) {
        if (!(mc->target_mask & (1u << p))) continue;
        s1_midi_port_t *mp = &mc->port[p];
        bool arp_on = (mp->cfg.arp_mode != S1_MIDI_ARP_OFF);
        mp->hold_on = next_hold;
        if (next_hold) {
            for (uint8_t i = 0u; i < S1_MIDI_MAX_HOLD; i++) {
                if (mp->live_notes[i] != 0xFFu) {
                    (void)add_note_vel_slot(mp->held_notes, mp->held_vel,
                                            mp->live_notes[i], mp->live_vel[i]);
                }
            }
        } else {
            release_note_array(mp, p, mp->held_notes, mp->held_vel, mp->live_notes, !arp_on, out);
            if (arp_on && !arp_has_notes(mp)) {
                arp_stop_note(mp, p, out);
                mp->arp_trig_now = 0u;
            }
        }
    }
}

void s1_midi_ctrl_panic(s1_midi_ctrl_t *mc, s1_midi_out_buf_t *out) {
    if (!mc) return;
    for (uint8_t p = 0u; p < S1_MIDI_PORTS; p++) {
        s1_midi_port_t *mp = &mc->port[p];
        s1_midi_ctrl_release_port(mc, p, out);
        uint8_t pmask = (uint8_t)(1u << p);
        emit_evt(out, pmask, s1_midi_ump_cc(mp->cfg.cable, mp->cfg.ch, 123u, 0u), false);
        emit_evt(out, pmask, s1_midi_ump_cc(mp->cfg.cable, mp->cfg.ch, 120u, 0u), false);
    }
}

void s1_midi_ctrl_select_port(s1_midi_ctrl_t *mc, uint8_t port, s1_midi_out_buf_t *out) {
    if (!mc || port >= S1_MIDI_PORTS) return;
    s1_midi_ctrl_release_live(mc, out);
    mc->active_port = port;
    mc->layer_all   = 0u;
    mc->target_mask = (uint8_t)(1u << port);
}

void s1_midi_ctrl_step_port(s1_midi_ctrl_t *mc, uint8_t conn_mask, int8_t dir, s1_midi_out_buf_t *out) {
    if (!mc) return;
    uint8_t step = (dir < 0) ? (uint8_t)(S1_MIDI_PORTS - 1u) : 1u;
    if (conn_mask == 0u) {
        uint8_t cand = (uint8_t)((mc->active_port + step) & 3u);
        s1_midi_ctrl_select_port(mc, cand, out);
        return;
    }
    for (uint8_t off = 1u; off <= S1_MIDI_PORTS; off++) {
        uint8_t cand = (uint8_t)((mc->active_port + (uint8_t)(off * step)) & 3u);
        if (conn_mask & (1u << cand)) {
            if (cand == mc->active_port && !mc->layer_all &&
                mc->target_mask == (uint8_t)(1u << cand)) {
                return;
            }
            s1_midi_ctrl_select_port(mc, cand, out);
            return;
        }
    }
}

void s1_midi_ctrl_cycle_port(s1_midi_ctrl_t *mc, uint8_t conn_mask, s1_midi_out_buf_t *out) {
    if (!mc || conn_mask == 0u) return;
    s1_midi_ctrl_step_port(mc, conn_mask, 1, out);
}

void s1_midi_ctrl_toggle_layer_all(s1_midi_ctrl_t *mc, uint8_t conn_mask) {
    if (!mc) return;
    mc->layer_all = mc->layer_all ? 0u : 1u;
    if (mc->layer_all && conn_mask != 0u) {
        mc->target_mask = conn_mask;
    } else {
        mc->target_mask = (uint8_t)(1u << (mc->active_port & 3u));
    }
}

void s1_midi_ctrl_toggle_port_layer(s1_midi_ctrl_t *mc, uint8_t port, s1_midi_out_buf_t *out) {
    if (!mc || port >= S1_MIDI_PORTS) return;
    if (port == mc->active_port) return;
    uint8_t bit = (uint8_t)(1u << port);
    if (mc->target_mask & bit) {
        s1_midi_port_t *mp = &mc->port[port];
        bool arp_on = (mp->cfg.arp_mode != S1_MIDI_ARP_OFF);
        for (uint8_t i = 0u; i < S1_MIDI_MAX_HOLD; i++) mp->live_keys[i] = 0xFFu;
        release_note_array(mp, port, mp->live_notes, mp->live_vel, mp->held_notes, !arp_on, out);
        if (arp_on && !arp_has_notes(mp)) {
            arp_stop_note(mp, port, out);
            mp->arp_trig_now = 0u;
        }
        mc->target_mask &= (uint8_t)~bit;
        mc->layer_all = 0u;
    } else {
        mc->target_mask |= bit;
    }
}

static int cc_knob_delta(int8_t d) {
    int a = (d < 0) ? -(int)d : (int)d;
    int mult = (a >= 3) ? 6 : (a == 2 ? 3 : 1);
    return (int)d * mult;
}

void s1_midi_ctrl_turn_cc(s1_midi_ctrl_t *mc, uint8_t knob, int8_t delta,
                          uint8_t conn_mask, s1_midi_out_buf_t *out,
                          char *hud, size_t hud_cap) {
    if (!mc || knob >= S1_MIDI_CC_PER_BANK || delta == 0) return;
    int step = cc_knob_delta(delta);

    if (mc->bank == S1_MIDI_BANK_MULTI) {
        uint8_t port = knob;
        s1_midi_port_t *mp = &mc->port[port];
        uint8_t idx = (mp->cfg.multi_cc_idx < S1_MIDI_TOTAL_CCS) ? mp->cfg.multi_cc_idx : 0u;
        uint8_t b = (uint8_t)(idx / S1_MIDI_CC_PER_BANK);
        uint8_t k = (uint8_t)(idx % S1_MIDI_CC_PER_BANK);
        int nv = clamp_i((int)mp->cc_val[b][k] + step, 0, 127);
        mp->cc_val[b][k] = (uint8_t)nv;
        if (conn_mask == 0u || (conn_mask & (1u << port))) {
            emit_evt(out, (uint8_t)(1u << port),
                     s1_midi_ump_cc(mp->cfg.cable, mp->cfg.ch, mp->cfg.cc_num[b][k], (uint8_t)nv),
                     true);
        }
        if (hud && hud_cap > 0u) {
            snprintf(hud, hud_cap, "P%u %s:%d", (unsigned)(port + 1u), mp->cfg.cc_lbl[b][k], nv);
        }
        return;
    }

    uint8_t b  = mc->bank;
    uint8_t ap = mc->active_port & 3u;
    int nv = clamp_i((int)mc->port[ap].cc_val[b][knob] + step, 0, 127);
    for (uint8_t p = 0u; p < S1_MIDI_PORTS; p++) {
        if (!(mc->target_mask & (1u << p))) continue;
        s1_midi_port_t *mp = &mc->port[p];
        mp->cc_val[b][knob] = (uint8_t)nv;
        emit_evt(out, (uint8_t)(1u << p),
                 s1_midi_ump_cc(mp->cfg.cable, mp->cfg.ch, mp->cfg.cc_num[b][knob], (uint8_t)nv),
                 true);
    }
    if (hud && hud_cap > 0u) {
        snprintf(hud, hud_cap, "P%u %s(C%u):%d",
                 (unsigned)(ap + 1u), mc->port[ap].cfg.cc_lbl[b][knob],
                 (unsigned)mc->port[ap].cfg.cc_num[b][knob], nv);
    }
}

void s1_midi_ctrl_turn_pgm(s1_midi_ctrl_t *mc, int8_t delta, uint32_t now_ms,
                           char *hud, size_t hud_cap) {
    if (!mc || delta == 0) return;
    uint8_t ap = mc->active_port & 3u;
    s1_midi_port_t *mp = &mc->port[ap];
    int cur = (mp->cfg.pgm == S1_MIDI_PGM_UNSET) ? 0 : (int)mp->cfg.pgm;
    int nxt = wrap_i(cur + (int)delta, 128);
    mp->cfg.pgm     = (uint8_t)nxt;
    mp->pgm_pending = 1u;
    mp->pgm_due_ms  = now_ms + S1_MIDI_PGM_DEBOUNCE_MS;
    mc->dirty       = 1u;
    if (hud && hud_cap > 0u) {
        snprintf(hud, hud_cap, "P%u PGM:%03d*", (unsigned)(ap + 1u), nxt);
    }
}

void s1_midi_ctrl_turn_oct(s1_midi_ctrl_t *mc, int8_t delta, s1_midi_out_buf_t *out,
                           char *hud, size_t hud_cap) {
    if (!mc || delta == 0) return;
    s1_midi_ctrl_release_live(mc, out);
    uint8_t ap = mc->active_port & 3u;
    int8_t noct = (int8_t)clamp_i((int)mc->port[ap].cfg.oct + (int)delta, -3, 3);
    for (uint8_t p = 0u; p < S1_MIDI_PORTS; p++) {
        if (mc->target_mask & (1u << p)) {
            mc->port[p].cfg.oct = noct;
        }
    }
    mc->dirty = 1u;
    if (hud && hud_cap > 0u) {
        snprintf(hud, hud_cap, "P%u OCT:%+d", (unsigned)(ap + 1u), (int)noct);
    }
}

void s1_midi_ctrl_turn_edit(s1_midi_ctrl_t *mc, uint8_t knob, int8_t delta,
                            uint8_t *song_root, uint8_t *song_scale,
                            s1_midi_out_buf_t *out, uint8_t *clk_mask_changed,
                            char *hud, size_t hud_cap) {
    if (clk_mask_changed) *clk_mask_changed = 0u;
    if (!mc || knob >= S1_MIDI_CC_PER_BANK || delta == 0) return;
    uint8_t ap = mc->active_port & 3u;
    s1_midi_port_t *mp = &mc->port[ap];

    /* Page 0: 1/4 ROUT */
    if (mc->edit_page == 0u) {
        if (knob == 0u) {
            s1_midi_ctrl_release_port(mc, ap, out);
            mp->cfg.ch = (uint8_t)wrap_i((int)mp->cfg.ch + (int)delta, 16);
            if (hud && hud_cap > 0u) snprintf(hud, hud_cap, "P%u CH:%02u", (unsigned)(ap + 1u), (unsigned)(mp->cfg.ch + 1u));
        } else if (knob == 1u) {
            int step = ((int)delta) * 4;
            mp->cfg.vel = (uint8_t)clamp_i((int)mp->cfg.vel + step, 1, 127);
            if (hud && hud_cap > 0u) snprintf(hud, hud_cap, "P%u VEL:%u", (unsigned)(ap + 1u), (unsigned)mp->cfg.vel);
        } else if (knob == 2u) {
            s1_midi_ctrl_release_port(mc, ap, out);
            mp->cfg.key_mode = (uint8_t)wrap_i((int)mp->cfg.key_mode + (int)delta, (int)S1_MIDI_KEY_MODE_COUNT);
            if (hud && hud_cap > 0u) snprintf(hud, hud_cap, "P%u KEY:%s", (unsigned)(ap + 1u), s1_midi_key_mode_name(mp->cfg.key_mode));
        } else {
            mp->cfg.clk_en = mp->cfg.clk_en ? 0u : 1u;
            if (clk_mask_changed) *clk_mask_changed = 1u;
            if (hud && hud_cap > 0u) snprintf(hud, hud_cap, "P%u CLK:%s", (unsigned)(ap + 1u), mp->cfg.clk_en ? "ON" : "OFF");
        }
        mc->dirty = 1u;
        return;
    }

    /* Page 1: 2/4 PLAY */
    if (mc->edit_page == 1u) {
        if (knob == 0u) {
            s1_midi_ctrl_release_port(mc, ap, out);
            mp->cfg.key_mode = (uint8_t)wrap_i((int)mp->cfg.key_mode + (int)delta, (int)S1_MIDI_KEY_MODE_COUNT);
            mc->dirty = 1u;
            if (hud && hud_cap > 0u) snprintf(hud, hud_cap, "P%u KEY:%s", (unsigned)(ap + 1u), s1_midi_key_mode_name(mp->cfg.key_mode));
        } else if (knob == 1u) {
            uint8_t nxt = (uint8_t)wrap_i((int)mp->cfg.chord_mode + (int)delta, (int)S1_MIDI_CHD_COUNT);
            s1_midi_ctrl_set_chord_mode(mc, ap, nxt, out);
            if (hud && hud_cap > 0u) snprintf(hud, hud_cap, "P%u CHD:%s", (unsigned)(ap + 1u), s1_midi_chord_name(nxt));
        } else if (knob == 2u) {
            if (song_root) {
                *song_root = (uint8_t)wrap_i((int)(*song_root) + (int)delta, 12);
                if (hud && hud_cap > 0u) snprintf(hud, hud_cap, "ROOT: %s", s1_voc_root_name(*song_root));
            }
        } else {
            if (song_scale) {
                *song_scale = (uint8_t)wrap_i((int)(*song_scale) + (int)delta, (int)S1_VOC_SCL_COUNT);
                if (hud && hud_cap > 0u) snprintf(hud, hud_cap, "SCALE: %s", s1_voc_scale_name(*song_scale));
            }
        }
        return;
    }

    /* Page 2: 3/4 ARP */
    if (mc->edit_page == 2u) {
        if (knob == 0u) {
            uint8_t nxt = (uint8_t)wrap_i((int)mp->cfg.arp_mode + (int)delta, (int)S1_MIDI_ARP_COUNT);
            s1_midi_ctrl_set_arp_mode(mc, ap, nxt, out);
            if (hud && hud_cap > 0u) snprintf(hud, hud_cap, "P%u ARP:%s", (unsigned)(ap + 1u), s1_midi_arp_mode_name(nxt));
        } else if (knob == 1u) {
            uint8_t nxt = (uint8_t)wrap_i((int)mp->cfg.arp_div + (int)delta, (int)S1_MIDI_DIV_COUNT);
            mp->cfg.arp_div = nxt;
            mc->dirty = 1u;
            if (hud && hud_cap > 0u) snprintf(hud, hud_cap, "P%u DIV:%s", (unsigned)(ap + 1u), s1_midi_arp_div_name(nxt));
        } else if (knob == 2u) {
            uint8_t nxt = (uint8_t)clamp_i((int)mp->cfg.arp_oct + (int)delta, 0, 3);
            mp->cfg.arp_oct = nxt;
            mc->dirty = 1u;
            if (hud && hud_cap > 0u) snprintf(hud, hud_cap, "P%u OCT:%u", (unsigned)(ap + 1u), (unsigned)(nxt + 1u));
        } else {
            uint8_t nxt = (uint8_t)clamp_i((int)mp->cfg.arp_gate + (int)delta * 5, 10, 95);
            mp->cfg.arp_gate = nxt;
            mc->dirty = 1u;
            if (hud && hud_cap > 0u) snprintf(hud, hud_cap, "P%u GATE:%u%%", (unsigned)(ap + 1u), (unsigned)nxt);
        }
        return;
    }

    /* Page 3: 4/4 MAP */
    if (mc->bank == S1_MIDI_BANK_MULTI) {
        uint8_t p = knob;
        s1_midi_port_t *tp = &mc->port[p];
        uint8_t nxt = (uint8_t)wrap_i((int)tp->cfg.multi_cc_idx + (int)delta, (int)S1_MIDI_TOTAL_CCS);
        tp->cfg.multi_cc_idx = nxt;
        mc->dirty = 1u;
        if (hud && hud_cap > 0u) {
            uint8_t b = (uint8_t)(nxt / S1_MIDI_CC_PER_BANK);
            uint8_t k = (uint8_t)(nxt % S1_MIDI_CC_PER_BANK);
            snprintf(hud, hud_cap, "P%u MLT:%s(C%u)", (unsigned)(p + 1u), tp->cfg.cc_lbl[b][k], (unsigned)tp->cfg.cc_num[b][k]);
        }
    } else {
        uint8_t b = mc->bank;
        uint8_t nxt = (uint8_t)wrap_i((int)mp->cfg.cc_num[b][knob] + (int)delta, 128);
        mp->cfg.cc_num[b][knob] = nxt;
        snprintf(mp->cfg.cc_lbl[b][knob], 5u, "C%03u", (unsigned)nxt);
        mc->dirty = 1u;
        if (hud && hud_cap > 0u) {
            snprintf(hud, hud_cap, "K%u CC:%03u", (unsigned)(knob + 1u), (unsigned)nxt);
        }
    }
}

void s1_midi_ctrl_tick(s1_midi_ctrl_t *mc, uint32_t now_ms, s1_midi_out_buf_t *out) {
    if (!mc) return;
    for (uint8_t p = 0u; p < S1_MIDI_PORTS; p++) {
        s1_midi_port_t *mp = &mc->port[p];
        if (mp->pgm_pending && (int32_t)(now_ms - mp->pgm_due_ms) >= 0) {
            mp->pgm_pending = 0u;
            if (mp->cfg.pgm < 128u) {
                emit_evt(out, (uint8_t)(1u << p),
                         s1_midi_ump_pgm(mp->cfg.cable, mp->cfg.ch, mp->cfg.pgm), false);
            }
        }
    }
}

void s1_midi_ctrl_set_cc_direct(s1_midi_ctrl_t *mc, uint8_t port, uint8_t cc_idx,
                                uint8_t val, s1_midi_out_buf_t *out) {
    if (!mc || port >= S1_MIDI_PORTS || cc_idx >= S1_MIDI_TOTAL_CCS) return;
    uint8_t b = (uint8_t)(cc_idx / S1_MIDI_CC_PER_BANK);
    uint8_t k = (uint8_t)(cc_idx % S1_MIDI_CC_PER_BANK);
    uint8_t v = (uint8_t)clamp_i((int)val, 0, 127);
    s1_midi_port_t *mp = &mc->port[port];
    mp->cc_val[b][k] = v;
    emit_evt(out, (uint8_t)(1u << port),
             s1_midi_ump_cc(mp->cfg.cable, mp->cfg.ch, mp->cfg.cc_num[b][k], v), true);
}

void s1_midi_ctrl_send_note_direct(s1_midi_ctrl_t *mc, uint8_t port, uint8_t note,
                                   uint8_t vel, s1_midi_out_buf_t *out) {
    if (!mc || port >= S1_MIDI_PORTS) return;
    s1_midi_port_t *mp = &mc->port[port];
    uint8_t n = (uint8_t)(note & 0x7Fu);
    uint8_t pmask = (uint8_t)(1u << port);
    if (vel > 0u) {
        (void)add_note_vel_slot(mp->held_notes, mp->held_vel, n, (uint8_t)(vel & 0x7Fu));
        emit_evt(out, pmask, s1_midi_ump_note_on(mp->cfg.cable, mp->cfg.ch, n, (uint8_t)(vel & 0x7Fu)), false);
    } else {
        remove_note_vel_slot(mp->held_notes, mp->held_vel, n);
        if (!note_in_arr(mp->live_notes, n)) {
            emit_evt(out, pmask, s1_midi_ump_note_off(mp->cfg.cable, mp->cfg.ch, n), false);
        }
    }
}

uint32_t s1_midi_ctrl_active_key_mask(const s1_midi_ctrl_t *mc, uint32_t keys_down,
                                      uint8_t song_root, uint8_t song_scale) {
    if (!mc) return 0u;
    uint8_t ap = mc->active_port & 3u;
    const s1_midi_port_t *mp = &mc->port[ap];
    uint32_t mask = keys_down & ((1u << S1_MIDI_KEY_COUNT) - 1u);
    if (mp->cfg.key_mode == S1_MIDI_KEY_SCL) {
        mask &= 0x05AD5AD5u; /* white keys only */
    }
    if (mp->hold_on || any_note_in_arr(mp->held_notes) || mp->arp_playing_note != 0xFFu) {
        for (uint8_t k = 0u; k < S1_MIDI_KEY_COUNT; k++) {
            int note = s1_midi_ctrl_key_to_note(mc, ap, k, song_root, song_scale);
            if (note >= 0) {
                uint8_t un = (uint8_t)note;
                if (note_in_arr(mp->held_notes, un) || mp->arp_playing_note == un) {
                    mask |= (1u << k);
                }
            }
        }
    }
    return mask;
}
