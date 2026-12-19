/* SPDX-License-Identifier: MPL-2.0
 * SUM-1 portable standard MIDI-In router & external clock sync engine.
 */
#include "s1_midi_in.h"
#include <string.h>

static uint8_t val7_to_u8(uint8_t v7) {
    v7 &= 0x7Fu;
    return (uint8_t)((v7 << 1) | (v7 >> 6));
}

static int8_t val7_to_pan(uint8_t v7) {
    v7 &= 0x7Fu;
    if (v7 == 64u) return 0;
    if (v7 < 64u) return (int8_t)((int)v7 - 64);
    return (int8_t)(((int)(v7 - 64u) * 64 + 31) / 63);
}

static int8_t val7_to_eq_db(uint8_t v7) {
    v7 &= 0x7Fu;
    if (v7 == 64u) return 0;
    if (v7 < 64u) return (int8_t)(-(((int)(64u - v7) * 12 + 32) / 64));
    return (int8_t)(((int)(v7 - 64u) * 12 + 31) / 63);
}

/* Shared FX (CC 42..57) and Mixer+EQ (CC 85..93) handler.
 * target: 0 = Master, 1..4 = Track 1..4. Returns true if CC was consumed. */
static bool apply_target_cc(s1_mixer_t *mix, uint8_t target,
                            uint8_t cc, uint8_t val, s1_midi_in_out_t *out) {
    if (target > S1_MAX_CH) return false;
    uint16_t dirty_bit = (target == 0u) ? (1u << 4) : (uint16_t)(1u << (target - 1u));
    if (cc >= 42u && cc <= 57u) {
        uint8_t fx = (uint8_t)(cc - 42u);
        uint8_t u8 = val7_to_u8(val);
        if (target == 0u) {
            if (fx < S1_FX_MASTER_COUNT) {
                mix->master_fx[fx].p[0] = u8;
                out->bbs_dirty_mask |= dirty_bit;
            }
        } else {
            mix->ch[target - 1u].fx[fx].p[0] = u8;
            out->bbs_dirty_mask |= dirty_bit;
        }
        return true;
    }
    if (cc >= 85u && cc <= 93u) {
        s1_eq_cfg_t *eq = (target == 0u) ? &mix->master_eq : &mix->ch[target - 1u].eq;
        uint8_t ci = (target == 0u) ? 0u : (uint8_t)(target - 1u);
        switch (cc) {
        case 85u:
            if (target == 0u) mix->master_trim = val7_to_u8(val);
            else              mix->ch[ci].level = val7_to_u8(val);
            break;
        case 86u:
            if (target == 0u) mix->master_pan = val7_to_pan(val);
            else              mix->ch[ci].pan = val7_to_pan(val);
            break;
        case 87u:
            if (target == 0u) mix->master_mute = (val >= 64u) ? 1u : 0u;
            else              mix->ch[ci].mute = (val >= 64u) ? 1u : 0u;
            break;
        case 88u:
            if (target == 0u) return true; /* Solo = track only */
            mix->ch[ci].solo = (val >= 64u) ? 1u : 0u;
            break;
        case 89u:
            if (target == 0u) mix->master_fx_bypass = (val >= 64u) ? 1u : 0u;
            else              mix->ch[ci].fx_bypass = (val >= 64u) ? 1u : 0u;
            break;
        case 90u: eq->low_db  = val7_to_eq_db(val); break;
        case 91u: eq->mid_db  = val7_to_eq_db(val); break;
        case 92u: eq->hi_db   = val7_to_eq_db(val); break;
        case 93u: eq->mid_frq = val7_to_u8(val);    break;
        default: break;
        }
        out->bbs_dirty_mask |= dirty_bit;
        return true;
    }
    return false;
}

bool s1_midi_in_parse_byte(s1_midi_byte_parser_t *p, uint8_t b, uint32_t *ump_out) {
    if (!p || !ump_out) return false;
    if (b >= 0xF8u) {
        *ump_out = 0x0Fu | ((uint32_t)b << 8);
        return true;
    }
    if (b == 0xF0u) {
        p->in_sysex = 1u;
        p->status   = 0u;
        p->got      = 0u;
        p->need     = 0u;
        return false;
    }
    if (b == 0xF7u) {
        p->in_sysex = 0u;
        p->status   = 0u;
        p->got      = 0u;
        p->need     = 0u;
        return false;
    }
    if (b >= 0x80u) {
        p->in_sysex = 0u;
        p->got      = 0u;
        if (b >= 0xF0u) {
            p->status = 0u;
            p->need   = 0u;
            return false;
        }
        p->status = b;
        uint8_t st = (uint8_t)(b & 0xF0u);
        p->need = (st == 0xC0u || st == 0xD0u) ? 1u : 2u;
        return false;
    }
    if (p->in_sysex || p->status == 0u || p->need == 0u) return false;
    p->data[p->got++] = b;
    if (p->got < p->need) return false;
    uint8_t cin = (uint8_t)(p->status >> 4);
    uint32_t pkt = (uint32_t)cin |
                   ((uint32_t)p->status << 8) |
                   ((uint32_t)p->data[0] << 16) |
                   ((p->need == 2u) ? ((uint32_t)p->data[1] << 24) : 0u);
    p->got = 0u; /* retain status/need for MIDI running status */
    *ump_out = pkt;
    return true;
}

static void voc_arr_add(uint8_t arr[S1_MIDI_IN_VOC_MAX], uint8_t note) {
    if (note == 0u || note > 127u) return;
    uint8_t len = 0u;
    for (uint8_t i = 0u; i < S1_MIDI_IN_VOC_MAX; i++) {
        if (arr[i] == note) {
            /* Move most recent note to the end so newest 4 notes win */
            for (uint8_t j = i; j + 1u < S1_MIDI_IN_VOC_MAX; j++) arr[j] = arr[j + 1u];
            arr[S1_MIDI_IN_VOC_MAX - 1u] = 0u;
            break;
        }
    }
    while (len < S1_MIDI_IN_VOC_MAX && arr[len] != 0u) len++;
    if (len >= S1_MIDI_IN_VOC_MAX) {
        for (uint8_t i = 0u; i + 1u < S1_MIDI_IN_VOC_MAX; i++) arr[i] = arr[i + 1u];
        arr[S1_MIDI_IN_VOC_MAX - 1u] = note;
    } else {
        arr[len] = note;
    }
}

static void voc_arr_remove(uint8_t arr[S1_MIDI_IN_VOC_MAX], uint8_t note) {
    for (uint8_t i = 0u; i < S1_MIDI_IN_VOC_MAX; i++) {
        if (arr[i] == note) {
            for (uint8_t j = i; j + 1u < S1_MIDI_IN_VOC_MAX; j++) arr[j] = arr[j + 1u];
            arr[S1_MIDI_IN_VOC_MAX - 1u] = 0u;
            return;
        }
    }
}

static void voc_refresh_ui(const s1_midi_in_t *mi, s1_ui_t *ui, s1_mixer_t *mix) {
    if (!mi || !ui || !mix) return;
    uint8_t combined[S1_MIDI_IN_VOC_MAX];
    memset(combined, 0, sizeof(combined));
    for (uint8_t i = 0u; i < S1_MIDI_IN_VOC_MAX; i++) {
        if (mi->voc_sust[i]) voc_arr_add(combined, mi->voc_sust[i]);
    }
    for (uint8_t i = 0u; i < S1_MIDI_IN_VOC_MAX; i++) {
        if (mi->voc_held[i]) voc_arr_add(combined, mi->voc_held[i]);
    }
    uint8_t cnt = 0u;
    while (cnt < S1_MIDI_IN_VOC_MAX && combined[cnt] != 0u) cnt++;
    uint8_t start = (cnt > S1_VOC_VOICES) ? (uint8_t)(cnt - S1_VOC_VOICES) : 0u;
    memset(ui->voc_ext_notes, 0, sizeof(ui->voc_ext_notes));
    for (uint8_t v = 0u; v < S1_VOC_VOICES && (start + v) < cnt; v++) {
        ui->voc_ext_notes[v] = combined[start + v];
    }
    s1_ui_voc_sync_ext(ui, mix);
}

static void handle_voc_msg(s1_midi_in_t *mi, s1_ui_t *ui, s1_mixer_t *mix,
                           uint8_t st, uint8_t b1, uint8_t b2) {
    if (!mi || !ui || !mix || mix->voc_ch < 0) return;
    if (st == 0x90u && b2 > 0u) {
        if (b1 > 0u) {
            voc_arr_add(mi->voc_held, b1);
            if (mi->voc_sustain) voc_arr_add(mi->voc_sust, b1);
            voc_refresh_ui(mi, ui, mix);
        }
    } else if (st == 0x80u || (st == 0x90u && b2 == 0u)) {
        if (b1 > 0u) {
            voc_arr_remove(mi->voc_held, b1);
            if (!mi->voc_sustain) voc_arr_remove(mi->voc_sust, b1);
            voc_refresh_ui(mi, ui, mix);
        }
    } else if (st == 0xB0u) {
        if (b1 == 64u) {
            bool down = (b2 >= 64u);
            mi->voc_sustain = down ? 1u : 0u;
            if (down) {
                for (uint8_t i = 0u; i < S1_MIDI_IN_VOC_MAX; i++) {
                    if (mi->voc_held[i]) voc_arr_add(mi->voc_sust, mi->voc_held[i]);
                }
            } else {
                memset(mi->voc_sust, 0, sizeof(mi->voc_sust));
            }
            voc_refresh_ui(mi, ui, mix);
        } else if (b1 == 120u || b1 == 123u) {
            s1_midi_in_clear_voc(mi, ui, mix);
        }
    }
}

void s1_midi_in_init(s1_midi_in_t *mi) {
    if (!mi) return;
    memset(mi, 0, sizeof(*mi));
}

void s1_midi_in_reset_clk(s1_midi_in_t *mi) {
    if (!mi) return;
    memset(mi->clk_ts, 0, sizeof(mi->clk_ts));
    mi->clk_last_ms = 0u;
    mi->clk_idx     = 0u;
    mi->clk_cnt     = 0u;
    mi->clk_tick24  = 0u;
    mi->clk_locked  = 0u;
}

void s1_midi_in_clear_voc(s1_midi_in_t *mi, s1_ui_t *ui, s1_mixer_t *mix) {
    if (!mi) return;
    memset(mi->voc_held, 0, sizeof(mi->voc_held));
    memset(mi->voc_sust, 0, sizeof(mi->voc_sust));
    mi->voc_sustain = 0u;
    if (ui) {
        memset(ui->voc_ext_notes, 0, sizeof(ui->voc_ext_notes));
        if (mix && mix->voc_ch >= 0) s1_ui_voc_sync_ext(ui, mix);
    }
}

void s1_midi_in_process_ump(s1_midi_in_t *mi,
                            uint32_t ump,
                            s1_mixer_t *mix,
                            s1_ui_t *ui,
                            uint8_t hub_conn_mask,
                            uint8_t midi_clk_mode,
                            uint32_t now_ms,
                            s1_midi_in_out_t *out) {
    if (out) memset(out, 0, sizeof(*out));
    if (!mi || !mix || !ui || !out) return;

    uint8_t cin = (uint8_t)(ump & 0x0Fu);
    uint8_t b0  = (uint8_t)((ump >> 8) & 0xFFu);
    uint8_t b1  = (uint8_t)((ump >> 16) & 0x7Fu);
    uint8_t b2  = (uint8_t)((ump >> 24) & 0x7Fu);

    /* ---- 1. Realtime MIDI Clock & Transport ---- */
    if (cin == 0x0Fu || b0 >= 0xF8u) {
        if (midi_clk_mode != S1_MCLK_EXT) return;
        if (b0 == 0xF8u) {
            if (mi->clk_cnt > 0u && (uint32_t)(now_ms - mi->clk_last_ms) > 500u) {
                s1_midi_in_reset_clk(mi);
            }
            uint32_t oldest = mi->clk_ts[mi->clk_idx];
            mi->clk_ts[mi->clk_idx] = now_ms;
            if (mi->clk_cnt >= S1_MIDI_IN_CLK_WIN) {
                uint32_t dt = now_ms - oldest;
                if (dt >= 250u && dt <= 1500u) {
                    uint32_t raw_bpm = (60000u + dt / 2u) / dt;
                    if (raw_bpm < S1_BPM_MIN) raw_bpm = S1_BPM_MIN;
                    if (raw_bpm > S1_BPM_MAX) raw_bpm = S1_BPM_MAX;
                    uint16_t prev_bpm = mix->bpm;
                    int32_t diff = (int32_t)raw_bpm - (int32_t)prev_bpm;
                    if (diff < 0) diff = -diff;
                    if (!mi->clk_locked || diff >= 3) {
                        mix->bpm       = (uint16_t)raw_bpm;
                        mi->clk_locked = 1u;
                    } else {
                        mix->bpm = (uint16_t)((prev_bpm * 3u + raw_bpm + 2u) / 4u);
                    }
                    if (mix->bpm != prev_bpm) {
                        out->bbs_dirty_mask |= (1u << 4);
                    }
                }
            }
            mi->clk_idx = (uint8_t)((mi->clk_idx + 1u) % S1_MIDI_IN_CLK_WIN);
            if (mi->clk_cnt < S1_MIDI_IN_CLK_WIN) mi->clk_cnt++;
            mi->clk_last_ms = now_ms;
            mi->clk_tick24  = (uint8_t)((mi->clk_tick24 + 1u) % S1_MIDI_IN_CLK_WIN);
            out->fwd_rt     = 0xF8u;
        } else if (b0 == 0xFAu) {
            mix->bpm_running    = 1u;
            mix->beat_phase     = 0u;
            mi->clk_tick24      = 0u;
            out->fwd_rt         = 0xFAu;
            out->bbs_dirty_mask |= (1u << 4);
        } else if (b0 == 0xFBu) {
            mix->bpm_running    = 1u;
            out->fwd_rt         = 0xFBu;
            out->bbs_dirty_mask |= (1u << 4);
        } else if (b0 == 0xFCu) {
            mix->bpm_running    = 0u;
            out->fwd_rt         = 0xFCu;
            out->bbs_dirty_mask |= (1u << 4);
        }
        return;
    }

    if (cin < 0x08u || cin > 0x0Eu || b0 < 0x80u || b0 >= 0xF0u) return;

    uint8_t st = (uint8_t)(b0 & 0xF0u);
    uint8_t ch = (uint8_t)(b0 & 0x0Fu);

    /* ---- 2. Dedicated Mixer Remote + Vocoder Channel (MIDI Ch 16) ---- */
    if (ch == S1_MIDI_IN_MIXER_CH) {
        if (st == 0x90u || st == 0x80u) {
            handle_voc_msg(mi, ui, mix, st, b1, b2);
            return;
        }
        if (st == 0xC0u) {
            if (b1 < S1_SCENE_COUNT && s1_ui_recall_scene(ui, mix, b1, now_ms)) {
                out->bbs_dirty_mask |= 0x1Fu;
            }
            return;
        }
        if (st == 0xB0u) {
            if (b1 >= 80u && b1 <= 84u) {
                if (b2 >= 64u) mi->sel_target = (uint8_t)(b1 - 80u);
                return;
            }
            if (apply_target_cc(mix, mi->sel_target, b1, b2, out)) {
                return;
            }
            if (b1 >= 20u && b1 <= 23u) {
                uint8_t ci = (uint8_t)(b1 - 20u);
                mix->ch[ci].level = val7_to_u8(b2);
                out->bbs_dirty_mask |= (uint16_t)(1u << ci);
            } else if (b1 >= 24u && b1 <= 27u) {
                uint8_t ci = (uint8_t)(b1 - 24u);
                mix->ch[ci].pan = val7_to_pan(b2);
                out->bbs_dirty_mask |= (uint16_t)(1u << ci);
            } else if (b1 >= 28u && b1 <= 31u) {
                uint8_t ci = (uint8_t)(b1 - 28u);
                mix->ch[ci].mute = (b2 >= 64u) ? 1u : 0u;
                out->bbs_dirty_mask |= (uint16_t)(1u << ci);
            } else if (b1 >= 102u && b1 <= 105u) {
                uint8_t ci = (uint8_t)(b1 - 102u);
                mix->ch[ci].solo = (b2 >= 64u) ? 1u : 0u;
                out->bbs_dirty_mask |= (uint16_t)(1u << ci);
            } else if (b1 >= 106u && b1 <= 109u) {
                uint8_t ci = (uint8_t)(b1 - 106u);
                mix->ch[ci].fx_bypass = (b2 >= 64u) ? 1u : 0u;
                out->bbs_dirty_mask |= (uint16_t)(1u << ci);
            } else if (b1 == 7u) {
                mix->master_vol = val7_to_u8(b2);
                out->bbs_dirty_mask |= (1u << 4);
            } else if (b1 == 9u) {
                uint8_t high = (b2 >= 64u) ? 1u : 0u;
                if (high && !mi->tap_prev) {
                    s1_ui_tap_tempo(ui, mix, now_ms);
                    out->bbs_dirty_mask |= (1u << 4);
                }
                mi->tap_prev = high;
            } else if (b1 == 10u) {
                mix->master_pan = val7_to_pan(b2);
                out->bbs_dirty_mask |= (1u << 4);
            } else if (b1 == 11u) {
                mix->master_trim = val7_to_u8(b2);
                out->bbs_dirty_mask |= (1u << 4);
            } else if (b1 == 12u) {
                mix->master_fx_bypass = (b2 >= 64u) ? 1u : 0u;
                out->bbs_dirty_mask |= (1u << 4);
            } else if (b1 == 14u) {
                mix->master_mute = (b2 >= 64u) ? 1u : 0u;
                out->bbs_dirty_mask |= (1u << 4);
            } else if (b1 == 15u) {
                mix->master_fade_out = (b2 >= 64u) ? 1u : 0u;
                out->bbs_dirty_mask |= (1u << 4);
            } else if (b1 == 64u || b1 == 120u || b1 == 123u) {
                handle_voc_msg(mi, ui, mix, st, b1, b2);
            }
        }
        return;
    }

    /* ---- 3. Direct Target FX/Mixer/EQ CCs (MIDI Ch 11..15: Master, Track 1..4) ---- */
    if (st == 0xB0u && ch >= 10u && ch <= 14u) {
        if (apply_target_cc(mix, (uint8_t)(ch - 10u), b1, b2, out)) {
            return;
        }
    }

    /* ---- 4. Musical Channels (MIDI Ch 1..15): Hub Synth Match / Vocoder Fallback / Bridge ---- */
    uint8_t match_mask = 0u;
    for (uint8_t p = 0u; p < S1_MIDI_PORTS; p++) {
        if ((hub_conn_mask & (1u << p)) && (ui->midi.port[p].cfg.ch & 0x0Fu) == ch) {
            match_mask |= (uint8_t)(1u << p);
        }
    }

    if (mix->voc_ch >= 0 && match_mask == 0u) {
        if (st == 0x90u || st == 0x80u ||
            (st == 0xB0u && (b1 == 64u || b1 == 120u || b1 == 123u))) {
            handle_voc_msg(mi, ui, mix, st, b1, b2);
            return;
        }
    }

    out->bridge_port_mask = match_mask ? match_mask : (uint8_t)(ui->midi.target_mask & hub_conn_mask);
    out->bridge_trs       = 1u;
    out->bridge_coalesce  = (st == 0xB0u || st == 0xE0u) ? 1u : 0u;
    out->bridge_ump       = ump & ~0xF0u;
}
