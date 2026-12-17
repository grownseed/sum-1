/* SPDX-License-Identifier: MPL-2.0
 * Renders timestamped SUM-1 WebSocket capture files (.s1rec) into raw
 * 240x240 RGB565le frames on stdout using the authentic firmware C UI
 * state machine (`s1_ui_render`).
 *
 * Diagnostics and stats are written strictly to stderr so stdout stays pure
 * raw RGB565le video frames suitable for piping directly into ffmpeg.
 */
#include <ctype.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/s1_proto.h"
#include "midi/s1_midi_ctrl.h"
#include "mix/s1_mixer.h"
#include "mix/s1_stream.h"
#include "ui/s1_text.h"
#include "ui/s1_ui.h"

#define REC_MAGIC        "S1REC001"
#define REC_MAGIC_LEN    8u

#define REC_KIND_RX      0x01u
#define REC_KIND_TX      0x02u
#define REC_KIND_CUE     0x10u

typedef struct {
    uint32_t ts_ms;
    uint32_t order;
    uint8_t  kind;
    uint16_t len;
    uint8_t *data;
} rec_evt_t;

typedef struct {
    rec_evt_t *items;
    size_t     count;
    size_t     cap;
} rec_list_t;

typedef struct {
    s1_mixer_t      mix;
    s1_sched_t      sched;
    s1_ui_t         ui;
    s1_sys_status_t sys;

    char ip_buf[32];
    char ver_buf[16];
    char ble_buf[24];

    bool     auto_screen;
    bool     screen_locked_by_cue;
    bool     board_forced;
    uint8_t  forced_board_id;
    bool     seen_init_sync;
    bool     has_first_rx;
    uint32_t first_rx_ts;
    bool     fader_bank_synced;
    uint8_t  last_fader_bank;
} sim_state_t;

static uint16_t read_le16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t read_le32(const uint8_t *p) {
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static void safe_copy_cstr(char *dst, size_t dst_cap, const char *src, size_t src_max) {
    if (!dst || dst_cap == 0u) return;
    size_t n = 0u;
    if (src) {
        while (n < src_max && n + 1u < dst_cap && src[n] != '\0') {
            dst[n] = src[n];
            n++;
        }
    }
    dst[n] = '\0';
}

static bool rec_list_push(rec_list_t *list, uint32_t ts_ms, uint8_t kind,
                          const uint8_t *payload, uint16_t len) {
    if (list->count == list->cap) {
        size_t next_cap = list->cap ? (list->cap * 2u) : 1024u;
        rec_evt_t *next = (rec_evt_t *)realloc(list->items, next_cap * sizeof(rec_evt_t));
        if (!next) return false;
        list->items = next;
        list->cap = next_cap;
    }
    uint8_t *copy = NULL;
    if (len > 0u) {
        copy = (uint8_t *)malloc((size_t)len + 1u);
        if (!copy) return false;
        memcpy(copy, payload, len);
        copy[len] = '\0';
    } else {
        copy = (uint8_t *)malloc(1u);
        if (!copy) return false;
        copy[0] = '\0';
    }
    list->items[list->count].ts_ms = ts_ms;
    list->items[list->count].order = (uint32_t)list->count;
    list->items[list->count].kind  = kind;
    list->items[list->count].len   = len;
    list->items[list->count].data  = copy;
    list->count++;
    return true;
}

static void rec_list_free(rec_list_t *list) {
    if (!list) return;
    for (size_t i = 0u; i < list->count; i++) {
        free(list->items[i].data);
    }
    free(list->items);
    list->items = NULL;
    list->count = 0u;
    list->cap   = 0u;
}

static int cmp_rec_evt(const void *a, const void *b) {
    const rec_evt_t *ea = (const rec_evt_t *)a;
    const rec_evt_t *eb = (const rec_evt_t *)b;
    if (ea->ts_ms < eb->ts_ms) return -1;
    if (ea->ts_ms > eb->ts_ms) return 1;
    if (ea->order < eb->order) return -1;
    if (ea->order > eb->order) return 1;
    return 0;
}

static bool load_s1rec(const char *path, rec_list_t *list) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        perror(path);
        return false;
    }
    uint8_t magic[REC_MAGIC_LEN];
    if (fread(magic, 1u, REC_MAGIC_LEN, f) != REC_MAGIC_LEN ||
        memcmp(magic, REC_MAGIC, REC_MAGIC_LEN) != 0) {
        fprintf(stderr, "error: %s is not a valid S1REC001 file\n", path);
        fclose(f);
        return false;
    }

    uint8_t hdr[7];
    uint8_t buf[65536];
    while (fread(hdr, 1u, sizeof(hdr), f) == sizeof(hdr)) {
        uint32_t ts_ms = read_le32(hdr);
        uint8_t  kind  = hdr[4];
        uint16_t len   = read_le16(hdr + 5);
        if (len > 0u && fread(buf, 1u, len, f) != len) {
            fprintf(stderr, "warning: truncated trailing record in %s ignored\n", path);
            break;
        }
        if (!rec_list_push(list, ts_ms, kind, buf, len)) {
            fprintf(stderr, "error: out of memory reading %s\n", path);
            fclose(f);
            return false;
        }
    }
    fclose(f);
    return true;
}

/* Parse SS.mmm, MM:SS.mmm, or HH:MM:SS.mmm into milliseconds */
static bool parse_timestamp_ms(const char *tok, uint32_t *out_ms) {
    if (!tok || !*tok) return false;
    const char *p = tok;
    uint32_t parts[3] = {0u, 0u, 0u};
    int nparts = 0;
    double sec_frac = 0.0;

    while (*p) {
        if (nparts >= 3) return false;
        const char *colon = strchr(p, ':');
        if (colon) {
            char *endp = NULL;
            long v = strtol(p, &endp, 10);
            if (endp != colon || v < 0) return false;
            parts[nparts++] = (uint32_t)v;
            p = colon + 1;
        } else {
            char *endp = NULL;
            sec_frac = strtod(p, &endp);
            if (endp == p || *endp != '\0' || sec_frac < 0.0) return false;
            break;
        }
    }

    uint64_t total_ms = (uint64_t)(sec_frac * 1000.0 + 0.5);
    if (nparts == 1) {
        total_ms += (uint64_t)parts[0] * 60000ULL;
    } else if (nparts == 2) {
        total_ms += (uint64_t)parts[0] * 3600000ULL + (uint64_t)parts[1] * 60000ULL;
    }
    *out_ms = (total_ms > UINT32_MAX) ? UINT32_MAX : (uint32_t)total_ms;
    return true;
}

static bool load_cues_file(const char *path, rec_list_t *list) {
    FILE *f = fopen(path, "r");
    if (!f) {
        perror(path);
        return false;
    }
    char line[512];
    int lineno = 0;
    while (fgets(line, sizeof(line), f)) {
        lineno++;
        char *p = line;
        while (*p && isspace((unsigned char)*p)) p++;
        if (*p == '\0' || *p == '#') continue;

        /* Strip trailing newline/spaces */
        size_t slen = strlen(p);
        while (slen > 0u && isspace((unsigned char)p[slen - 1u])) {
            p[--slen] = '\0';
        }

        /* Split timestamp and cue command */
        char *sp = p;
        while (*sp && !isspace((unsigned char)*sp)) sp++;
        if (*sp == '\0') {
            fprintf(stderr, "warning: %s:%d missing command after timestamp\n", path, lineno);
            continue;
        }
        *sp++ = '\0';
        while (*sp && isspace((unsigned char)*sp)) sp++;
        if (*sp == '\0') continue;

        uint32_t ts_ms = 0u;
        if (!parse_timestamp_ms(p, &ts_ms)) {
            fprintf(stderr, "warning: %s:%d invalid timestamp '%s'\n", path, lineno, p);
            continue;
        }
        size_t cmd_len = strlen(sp);
        if (cmd_len > 65535u) cmd_len = 65535u;
        if (!rec_list_push(list, ts_ms, REC_KIND_CUE, (const uint8_t *)sp, (uint16_t)cmd_len)) {
            fclose(f);
            return false;
        }
    }
    fclose(f);
    return true;
}

static void init_sim_state(sim_state_t *st, bool auto_screen,
                           bool board_forced, uint8_t forced_board_id) {
    memset(st, 0, sizeof(*st));
    s1_mixer_init(&st->mix);
    s1_sched_init(&st->sched, S1_POLL_BULK_EMU);
    s1_ui_init(&st->ui);

    safe_copy_cstr(st->ip_buf, sizeof(st->ip_buf), "192.168.4.1", sizeof(st->ip_buf));
    safe_copy_cstr(st->ver_buf, sizeof(st->ver_buf), S1_VERSION, sizeof(st->ver_buf));
    safe_copy_cstr(st->ble_buf, sizeof(st->ble_buf), "SUM-1", sizeof(st->ble_buf));

    st->sys.usb_role     = S1_USB_ROLE_AUTO;
    st->sys.usb_in_host  = 1u;
    st->sys.hub_found    = 1u;
    st->sys.hub_ports    = 4u;
    st->sys.usb_run      = 1u;
    st->sys.usb_err      = "OK";
    st->sys.wifi_mode    = S1_WIFI_STA;
    st->sys.wifi_link    = S1_WST_CONNECTED;
    st->sys.wifi_clients = 1u;
    st->sys.wifi_rssi    = -48;
    st->sys.wifi_ip_str  = st->ip_buf;
    st->sys.ble_name     = st->ble_buf;
    st->sys.battery_pct  = 100u;
    st->sys.board_id     = board_forced ? forced_board_id : (uint8_t)S1_BOARD_ID;
    st->sys.version      = st->ver_buf;

    if (st->sys.board_id != 0u) {
        st->ui.fader_init_mask = 0x0Fu;
    }

    st->auto_screen     = auto_screen;
    st->board_forced    = board_forced;
    st->forced_board_id = forced_board_id;
}

static void recompute_sched_n(s1_sched_t *sched) {
    uint8_t cnt = 0u;
    for (uint8_t i = 0u; i < S1_MAX_CH; i++) {
        if (sched->occupied[i]) cnt++;
    }
    sched->n = cnt;
}

static void apply_cue_cmd(sim_state_t *st, const char *cmd, uint32_t ts_ms) {
    if (!cmd || !*cmd) return;

    if (strncmp(cmd, "screen=", 7) == 0) {
        const char *v = cmd + 7;
        if (strcmp(v, "mixer") == 0) {
            st->ui.screen = S1_SCR_MIXER;
            st->screen_locked_by_cue = false;
        } else if (strcmp(v, "midi") == 0) {
            st->ui.screen = S1_SCR_MIDI;
            st->screen_locked_by_cue = false;
        } else if (strcmp(v, "usb_tech") == 0 || strcmp(v, "tech") == 0) {
            st->ui.screen = S1_SCR_USB_TECH;
            st->screen_locked_by_cue = true;
        } else if (strcmp(v, "glo") == 0) {
            st->ui.screen = S1_SCR_GLO;
            st->screen_locked_by_cue = true;
        }
    } else if (strncmp(cmd, "edit_page=", 10) == 0) {
        int pg = atoi(cmd + 10);
        if (pg >= 0 && pg <= 2) {
            st->ui.edit_page = (uint8_t)pg;
            st->ui.k_mode    = S1_KMODE_EDIT;
            st->ui.screen    = S1_SCR_MIXER;
            st->screen_locked_by_cue = false;
        }
    } else if (strncmp(cmd, "glo_sel=", 8) == 0) {
        int sel = atoi(cmd + 8);
        if (sel >= 0 && sel < (int)S1_GLO_COUNT) {
            st->ui.glo_sel = (uint8_t)sel;
            st->ui.screen  = S1_SCR_GLO;
            st->screen_locked_by_cue = true;
        }
    } else if (strncmp(cmd, "kmode=", 6) == 0) {
        const char *v = cmd + 6;
        if (strcmp(v, "levels") == 0)      st->ui.k_mode = S1_KMODE_LEVELS;
        else if (strcmp(v, "fx") == 0)     st->ui.k_mode = S1_KMODE_FX;
        else if (strcmp(v, "edit") == 0)   st->ui.k_mode = S1_KMODE_EDIT;
        else if (strcmp(v, "voc") == 0)    st->ui.k_mode = S1_KMODE_VOC;
    } else if (strncmp(cmd, "scope=", 6) == 0) {
        const char *v = cmd + 6;
        if (strcmp(v, "mst") == 0 || strcmp(v, "master") == 0) {
            st->ui.selected_ch = S1_SCOPE_MASTER;
            st->ui.held_ch = -1;
        } else if (v[0] == 'c' && v[1] == 'h' && v[2] >= '1' && v[2] <= '4') {
            st->ui.selected_ch = (int8_t)(v[2] - '1');
            st->ui.held_ch = -1;
        }
    } else if (strncmp(cmd, "fx=", 3) == 0) {
        int fx = atoi(cmd + 3);
        if (fx >= 0 && fx < (int)S1_FX_COUNT) {
            st->ui.focused_fx = (uint8_t)fx;
            st->ui.k_mode = S1_KMODE_FX;
        }
    } else if (strncmp(cmd, "hud=", 4) == 0) {
        s1_ui_hud(&st->ui, cmd + 4, ts_ms);
    } else if (strncmp(cmd, "auto_screen=", 12) == 0) {
        st->auto_screen = (atoi(cmd + 12) != 0);
    } else if (strncmp(cmd, "marker=", 7) == 0) {
        /* Marker only for timeline alignment; does not alter UI state */
    }
}

static void apply_meters_pkt(sim_state_t *st, const uint8_t *buf, uint32_t ts_ms) {
    s1_mixer_t *mix = &st->mix;
    s1_ui_t *ui = &st->ui;
    s1_sys_status_t *sys = &st->sys;

    uint8_t active_mask = buf[16];
    uint8_t mute_solo   = buf[17];

    for (uint8_t i = 0u; i < S1_MAX_CH; i++) {
        s1_mix_ch_t *c = &mix->ch[i];
        uint8_t act = (active_mask >> i) & 1u;
        c->active = act;
        st->sched.occupied[i] = act;
        if (act) {
            if (c->src_rate == 0u) c->src_rate = S1_DAC_RATE;
            if (st->sched.cfg[i].rate == 0u) {
                st->sched.cfg[i].rate     = c->src_rate;
                st->sched.cfg[i].channels = 2u;
                st->sched.cfg[i].subframe = 2u;
                st->sched.cfg[i].hub_port = (uint8_t)(i + 1u);
                st->sched.cfg[i].interval = 1u;
                st->sched.cfg[i].addr     = (uint8_t)(i + 2u);
                st->sched.cfg[i].ep       = 1u;
            }
            uint16_t pl = (uint16_t)buf[6u + i] << 7;
            uint16_t pr = (uint16_t)buf[10u + i] << 7;
            c->peak_l = pl;
            c->peak_r = pr;
            if (pl > c->peak_hold_l) c->peak_hold_l = pl;
            if (pr > c->peak_hold_r) c->peak_hold_r = pr;
        } else {
            c->peak_l      = 0u;
            c->peak_r      = 0u;
            c->peak_hold_l = 0u;
            c->peak_hold_r = 0u;
        }
        c->mute = (mute_solo >> i) & 1u;
        c->solo = (mute_solo >> (4u + i)) & 1u;
    }
    recompute_sched_n(&st->sched);

    uint16_t mpl = (uint16_t)buf[14] << 7;
    uint16_t mpr = (uint16_t)buf[15] << 7;
    mix->master_peak_l = mpl;
    mix->master_peak_r = mpr;
    if (mpl > mix->master_hold_l) mix->master_hold_l = mpl;
    if (mpr > mix->master_hold_r) mix->master_hold_r = mpr;

    mix->master_clip = (active_mask >> 4) & 1u;
    mix->bpm_running = (active_mask >> 5) & 1u;
    ui->save_dirty   = (active_mask >> 6) & 1u;
    mix->dac_enabled = (active_mask >> 7) & 1u;

    uint8_t b18 = buf[18];
    mix->master_mute = b18 & 1u;
    mix->master_mono = (b18 >> 1) & 1u;
    uint8_t vcode = (b18 >> 2) & 0x07u;
    uint8_t scode = (b18 >> 5) & 0x07u;
    mix->voc_ch = (vcode >= 1u && vcode <= S1_MAX_CH) ? (int8_t)(vcode - 1u) : -1;

    int8_t prev_scope = ui->selected_ch;
    uint8_t prev_ffx  = ui->focused_fx;
    s1_kmode_t prev_km = ui->k_mode;

    ui->selected_ch = (scode >= 1u && scode <= S1_MAX_CH) ? (int8_t)(scode - 1u) : S1_SCOPE_MASTER;
    ui->held_ch = -1;

    uint8_t b19 = buf[19];
    uint8_t ffx = b19 & 0x0Fu;
    if (ffx < S1_FX_COUNT) ui->focused_fx = ffx;
    uint8_t km = (b19 >> 4) & 0x03u;
    ui->k_mode = (s1_kmode_t)km;
    ui->voc_hold = (b19 >> 6) & 1u;
    sys->usb_in_host = (b19 >> 7) & 1u;

    mix->bpm = read_le16(buf + 20);
    mix->beat_phase = ((uint32_t)buf[22]) << 16;
    sys->battery_pct = buf[23];

    uint8_t b24 = buf[24];
    sys->usb_role  = (s1_usb_role_t)(b24 & 0x03u);
    sys->wifi_mode = (s1_wifi_mode_t)((b24 >> 2) & 0x03u);
    sys->wifi_link = (s1_wifi_link_t)((b24 >> 4) & 0x07u);
    uint8_t clk_bit = (b24 >> 7) & 1u;
    if (!sys->midi_clk_on && clk_bit) {
        sys->midi_clk_on = 1u;
    } else if (!clk_bit) {
        sys->midi_clk_on = 0u;
    }

    sys->wifi_rssi = (int8_t)buf[25];

    if (mix->voc_ch < 0 && buf[26] >= 1u && buf[26] <= S1_MAX_CH) {
        uint8_t tch = (uint8_t)(buf[26] - 1u);
        mix->tuner_ch = (int8_t)tch;
        mix->ch[tch].at_st.voiced           = (buf[27] != 0u) ? 1u : 0u;
        mix->ch[tch].at_st.last_target_midi = buf[28];
        mix->ch[tch].at_st.last_cents       = (int8_t)buf[29];
    } else {
        mix->tuner_ch = -1;
        for (uint8_t v = 0u; v < S1_VOC_VOICES; v++) {
            mix->voc_notes[v] = buf[26u + v];
        }
    }

    /* Synthesize talkover ducker pill activity from source channel peak */
    if (mix->duck.src >= 1u && mix->duck.src <= S1_MAX_CH) {
        uint8_t dch = (uint8_t)(mix->duck.src - 1u);
        uint16_t pk = (mix->ch[dch].peak_l > mix->ch[dch].peak_r)
                          ? mix->ch[dch].peak_l : mix->ch[dch].peak_r;
        uint16_t thr = (uint16_t)((uint32_t)mix->duck.thresh * 100u + 512u);
        mix->duck_active = (mix->ch[dch].active && !mix->ch[dch].mute && pk > thr) ? 1u : 0u;
    } else {
        mix->duck_active = 0u;
    }

    if (st->auto_screen && !st->screen_locked_by_cue && st->seen_init_sync &&
        st->has_first_rx && ts_ms > st->first_rx_ts + 1500u) {
        if (ui->selected_ch != prev_scope || ui->k_mode != prev_km ||
            ui->focused_fx != prev_ffx || mix->voc_ch >= 0) {
            ui->screen = S1_SCR_MIXER;
        }
    }
}

static void apply_ch_snapshot_pkt(sim_state_t *st, const uint8_t *buf, size_t len) {
    if (len < S1_PKT_CH_SNAP_LEN) return;
    uint8_t ch = buf[4];
    if (ch >= S1_MAX_CH) return;

    s1_mix_ch_t *c = &st->mix.ch[ch];
    uint8_t fl = buf[5];
    uint8_t active = fl & 1u;
    c->active            = active;
    c->mute              = (fl >> 1) & 1u;
    c->solo              = (fl >> 2) & 1u;
    c->in_cfg.phase_inv  = (fl >> 3) & 1u;
    c->in_cfg.low_cut    = (fl >> 4) & 0x03u;
    c->in_cfg.in_mode    = (fl >> 6) & 0x03u;
    c->level             = buf[6];
    c->pan               = (int8_t)buf[7];
    c->in_cfg.pre_db     = (int8_t)buf[8];

    uint8_t  channels = buf[9];
    uint8_t  subframe = buf[10];
    uint8_t  hub_port = buf[11];
    uint32_t rate     = read_le32(buf + 12);
    c->src_rate       = rate ? rate : S1_DAC_RATE;

    st->sched.occupied[ch]      = active;
    st->sched.cfg[ch].channels  = channels ? channels : 2u;
    st->sched.cfg[ch].subframe  = subframe ? subframe : 2u;
    st->sched.cfg[ch].hub_port  = hub_port ? hub_port : (uint8_t)(ch + 1u);
    st->sched.cfg[ch].rate      = c->src_rate;
    st->sched.cfg[ch].interval  = 1u;
    st->sched.cfg[ch].addr      = (uint8_t)(ch + 2u);
    st->sched.cfg[ch].ep        = 1u;
    recompute_sched_n(&st->sched);

    if (!active) {
        c->peak_l      = 0u;
        c->peak_r      = 0u;
        c->peak_hold_l = 0u;
        c->peak_hold_r = 0u;
    }

    c->voc.mix     = buf[16];
    c->voc.carrier = buf[17];
    c->voc.root    = buf[18];
    c->voc.scale   = buf[19];
    c->voc.chord   = buf[20];
    c->voc.octave  = (int8_t)buf[21];
    c->voc.formant = (int8_t)buf[22];
    c->voc.release = buf[23];
    c->voc.key_ovr = buf[24];
    c->fx_bypass   = buf[25];

    for (uint8_t fx = 0u; fx < S1_FX_COUNT; fx++) {
        for (uint8_t p = 0u; p < S1_FX_PARAMS; p++) {
            c->fx[fx].p[p] = buf[26u + (size_t)fx * S1_FX_PARAMS + p];
        }
    }
    c->eq.low_db  = (int8_t)buf[90];
    c->eq.mid_db  = (int8_t)buf[91];
    c->eq.mid_frq = buf[92];
    c->eq.hi_db   = (int8_t)buf[93];
}

static void apply_master_snapshot_pkt(sim_state_t *st, const uint8_t *buf, size_t len) {
    if (len < S1_PKT_MST_SNAP_LEN) return;
    s1_mixer_t *mix = &st->mix;
    s1_sys_status_t *sys = &st->sys;

    uint8_t flags = buf[5];
    mix->master_mute      = flags & 1u;
    mix->dac_enabled      = (flags >> 1) & 1u;
    mix->master_mono      = (flags >> 2) & 1u;
    mix->bpm_running      = (flags >> 3) & 1u;
    st->ui.save_dirty     = (flags >> 5) & 1u;
    mix->master_fx_bypass = (flags >> 6) & 1u;
    mix->master_fade_out  = (flags >> 7) & 1u;

    mix->master_vol  = buf[6];
    mix->master_trim = buf[7];
    mix->master_pan  = (int8_t)buf[8];
    mix->master_lim  = buf[9];
    mix->song_root   = buf[10];
    mix->song_scale  = buf[11];
    mix->bpm         = read_le16(buf + 12);

    sys->usb_role   = (s1_usb_role_t)(buf[14] & 0x03u);
    st->sched.mode  = (s1_poll_mode_t)(buf[15] & 0x01u);
    sys->wifi_mode  = (s1_wifi_mode_t)(buf[16] & 0x03u);
    sys->ble_enabled = buf[17] & 1u;
    uint8_t clk_mode = (buf[17] >> 1) & 0x03u;
    if (clk_mode == 0u && ((flags >> 4) & 1u)) clk_mode = 1u;
    sys->midi_clk_on = clk_mode;

    mix->master_eq.low_db  = (int8_t)buf[18];
    mix->master_eq.mid_db  = (int8_t)buf[19];
    mix->master_eq.mid_frq = buf[20];
    mix->master_eq.hi_db   = (int8_t)buf[21];

    mix->duck.src    = buf[22];
    mix->duck.depth  = buf[23];
    mix->duck.thresh = buf[24];
    mix->duck.rel    = buf[25];

    for (uint8_t fx = 0u; fx < S1_FX_MASTER_COUNT; fx++) {
        for (uint8_t p = 0u; p < S1_FX_PARAMS; p++) {
            mix->master_fx[fx].p[p] = buf[26u + (size_t)fx * S1_FX_PARAMS + p];
        }
    }
    st->seen_init_sync = true;
}

static void apply_sys_diag_pkt(sim_state_t *st, const uint8_t *buf, uint32_t ts_ms) {
    static const char *const k_fbank_names[4] = { "LVL", "PAN", "ECH", "RVB" };
    s1_sys_status_t *sys = &st->sys;

    sys->isr_max_us   = read_le32(buf + 4);
    sys->isr_overruns = read_le32(buf + 8);
    sys->alnk_max_us  = read_le32(buf + 12);
    st->sched.txns_per_s = read_le32(buf + 16);

    uint8_t b21 = buf[21];
    sys->hub_found    = b21 & 1u;
    sys->hub_ports    = (b21 >> 1) & 0x0Fu;
    sys->usb_run      = (b21 >> 5) & 1u;
    sys->usb_in_host  = (b21 >> 6) & 1u;
    sys->usb_dev_conn = (b21 >> 7) & 1u;

    uint8_t b22 = buf[22];
    sys->wifi_clients = b22 & 0x3Fu;
    sys->fader_bank   = (b22 >> 6) & 0x03u;

    uint8_t b23 = buf[23];
    sys->probed = b23 & 0x0Fu;
    if (!st->board_forced) {
        sys->board_id = (b23 >> 4) & 0x0Fu;
    }

    if (sys->board_id != 0u) {
        st->ui.fader_init_mask = 0x0Fu;
        if (!st->fader_bank_synced) {
            st->ui.fader_bank     = sys->fader_bank;
            st->last_fader_bank   = sys->fader_bank;
            st->fader_bank_synced = true;
        } else if (sys->fader_bank != st->last_fader_bank) {
            st->ui.fader_bank   = sys->fader_bank;
            st->last_fader_bank = sys->fader_bank;
            char msg[40];
            snprintf(msg, sizeof(msg), "FADER BANK: %s", k_fbank_names[sys->fader_bank & 3u]);
            s1_ui_hud(&st->ui, msg, ts_ms);
        }
    }

    for (uint8_t ch = 0u; ch < S1_MAX_CH; ch++) {
        size_t base = 24u + (size_t)ch * 4u;
        uint8_t  del = buf[base + 0u];
        uint8_t  eps = buf[base + 1u];
        uint16_t und = read_le16(buf + base + 2u);
        st->mix.ch[ch].underruns     = und;
        st->sched.st[ch].errs        = eps;
        st->sched.st[ch].errs_per_s  = eps;
        uint32_t rate = st->sched.cfg[ch].rate ? st->sched.cfg[ch].rate : st->mix.ch[ch].src_rate;
        if (rate == 0u) rate = S1_DAC_RATE;
        if (st->sched.occupied[ch]) {
            st->sched.cfg[ch].rate = rate;
            st->sched.st[ch].frames_per_s =
                (del == 0u) ? 0u : (uint32_t)(((uint64_t)rate * (uint64_t)del + 99ULL) / 100ULL);
        }
    }

    if (buf[40] != 0u) {
        safe_copy_cstr(st->ip_buf, sizeof(st->ip_buf), (const char *)(buf + 40), 16u);
    }
    if (buf[56] != 0u) {
        safe_copy_cstr(st->ver_buf, sizeof(st->ver_buf), (const char *)(buf + 56), 6u);
    }
}

static void apply_midi_snapshot_pkt(sim_state_t *st, const uint8_t *buf, uint32_t ts_ms) {
    uint8_t port = buf[4];
    if (port >= S1_MIDI_PORTS) return;

    s1_midi_ctrl_t *mc = &st->ui.midi;
    s1_midi_port_t *mp = &mc->port[port];
    s1_midi_port_info_t *pi = &st->sys.midi_ports[port];

    uint8_t prev_active = mc->active_port;
    uint8_t prev_bank   = mc->bank;
    uint8_t prev_layer  = mc->layer_all;
    uint8_t prev_tmask  = mc->target_mask;
    uint8_t prev_hold   = mp->hold_on;
    uint8_t prev_pgm    = mp->cfg.pgm;
    uint8_t prev_cc[S1_MIDI_TOTAL_CCS];
    for (uint8_t i = 0u; i < S1_MIDI_TOTAL_CCS; i++) {
        prev_cc[i] = mp->cc_val[i / S1_MIDI_CC_PER_BANK][i % S1_MIDI_CC_PER_BANK];
    }

    uint8_t fl = buf[5];
    pi->connected = fl & 1u;
    pi->hub_port  = (uint8_t)(port + 1u);
    safe_copy_cstr(pi->name, sizeof(pi->name), (const char *)(buf + 13), 8u);

    uint8_t mcnt = 0u;
    uint8_t cmask = 0u;
    for (uint8_t p = 0u; p < S1_MIDI_PORTS; p++) {
        if (st->sys.midi_ports[p].connected) {
            mcnt++;
            cmask |= (uint8_t)(1u << p);
        }
    }
    st->sys.midi_out_cnt = mcnt;
    st->ui.midi_conn_mask = cmask;

    mp->cfg.key_mode = (fl >> 1) & 1u;
    mp->cfg.clk_en   = (fl >> 2) & 1u;
    mp->hold_on      = (fl >> 3) & 1u;
    mc->layer_all    = (fl >> 4) & 1u;
    uint8_t armed    = (fl >> 5) & 1u;
    if (armed) mc->target_mask |= (uint8_t)(1u << port);
    else       mc->target_mask &= (uint8_t)~(1u << port);

    mc->active_port = buf[6] & 0x03u;
    mc->bank        = (buf[6] >> 4) & 0x03u;
    mp->cfg.ch      = buf[7] & 0x0Fu;
    mp->cfg.cable   = buf[8] & 0x0Fu;
    mp->cfg.vel     = buf[9];
    mp->cfg.oct     = (int8_t)buf[10];
    mp->cfg.pgm     = buf[11];
    mp->cfg.multi_cc_idx = buf[12];

    bool cc_changed = false;
    for (uint8_t i = 0u; i < S1_MIDI_TOTAL_CCS; i++) {
        uint8_t b = (uint8_t)(i / S1_MIDI_CC_PER_BANK);
        uint8_t k = (uint8_t)(i % S1_MIDI_CC_PER_BANK);
        mp->cfg.cc_num[b][k] = buf[21u + i] & 0x7Fu;
        mp->cc_val[b][k]     = buf[33u + i] & 0x7Fu;
        if (mp->cc_val[b][k] != prev_cc[i]) cc_changed = true;
        for (uint8_t j = 0u; j < 4u; j++) {
            uint8_t ch = buf[45u + (size_t)i * 4u + j];
            mp->cfg.cc_lbl[b][k][j] = (ch >= 0x20u && ch <= 0x7Eu) ? (char)ch : '\0';
        }
        mp->cfg.cc_lbl[b][k][4] = '\0';
    }

    if (st->auto_screen && !st->screen_locked_by_cue && st->seen_init_sync &&
        st->has_first_rx && ts_ms > st->first_rx_ts + 1500u) {
        if (mc->active_port != prev_active || mc->bank != prev_bank ||
            mc->layer_all != prev_layer || mc->target_mask != prev_tmask ||
            mp->hold_on != prev_hold || mp->cfg.pgm != prev_pgm || cc_changed) {
            st->ui.screen = S1_SCR_MIDI;
        }
    }
}

static void apply_rx_packet(sim_state_t *st, const uint8_t *buf, size_t len, uint32_t ts_ms) {
    if (!buf || len < S1_PKT_SIMPLE_LEN) return;
    if (buf[0] != S1_PKT_MAGIC_0 || buf[1] != S1_PKT_MAGIC_1 || buf[2] != S1_PKT_VERSION) {
        return;
    }
    if (!s1_proto_verify_crc(buf, len)) return;

    if (!st->has_first_rx) {
        st->has_first_rx = true;
        st->first_rx_ts  = ts_ms;
    }

    switch (buf[3]) {
    case S1_PKT_METERS:
        if (len >= S1_PKT_METERS_LEN) apply_meters_pkt(st, buf, ts_ms);
        break;
    case S1_PKT_BUS_SNAPSHOT:
        if (buf[4] == 0xFFu) apply_master_snapshot_pkt(st, buf, len);
        else                 apply_ch_snapshot_pkt(st, buf, len);
        break;
    case S1_PKT_SYS_DIAG:
        if (len >= S1_PKT_DIAG_LEN) apply_sys_diag_pkt(st, buf, ts_ms);
        break;
    case S1_PKT_MIDI_SNAPSHOT:
        if (len >= S1_PKT_MIDI_SNAP_LEN) apply_midi_snapshot_pkt(st, buf, ts_ms);
        break;
    case S1_PKT_MIDI_LABEL:
        (void)s1_proto_apply_midi_label(buf, len, &st->ui.midi, NULL);
        break;
    case S1_PKT_PARAM_SET: {
        s1_param_evt_t evt;
        if (s1_proto_parse_param(buf, len, &evt)) {
            s1_ui_actions_t act;
            if (s1_proto_apply_param(&st->mix, &st->ui, &evt, ts_ms, &act)) {
                if (st->auto_screen && !st->screen_locked_by_cue && st->seen_init_sync &&
                    st->has_first_rx && ts_ms > st->first_rx_ts + 1500u) {
                    if (evt.group == S1_PG_MIDI) {
                        st->ui.screen = S1_SCR_MIDI;
                    } else if (evt.group == S1_PG_STRIP || evt.group == S1_PG_IN ||
                               evt.group == S1_PG_FX || evt.group == S1_PG_VOC ||
                               evt.group == S1_PG_EQ || evt.group == S1_PG_DUCK ||
                               evt.group == S1_PG_ACTION) {
                        st->ui.screen = S1_SCR_MIXER;
                    }
                }
            }
        }
        break;
    }
    default:
        break;
    }
}

static uint16_t decay_hold(uint16_t hold, uint16_t peak, uint16_t step) {
    if (peak >= hold) return peak;
    uint16_t diff = (uint16_t)(hold - peak);
    return (diff > step) ? (uint16_t)(hold - step) : peak;
}

static void decay_peak_holds(s1_mixer_t *mix, uint32_t fps) {
    uint16_t step = (uint16_t)((420u * 30u) / (fps ? fps : 30u));
    if (step == 0u) step = 1u;
    mix->master_hold_l = decay_hold(mix->master_hold_l, mix->master_peak_l, step);
    mix->master_hold_r = decay_hold(mix->master_hold_r, mix->master_peak_r, step);
    for (uint8_t i = 0u; i < S1_MAX_CH; i++) {
        mix->ch[i].peak_hold_l = decay_hold(mix->ch[i].peak_hold_l, mix->ch[i].peak_l, step);
        mix->ch[i].peak_hold_r = decay_hold(mix->ch[i].peak_hold_r, mix->ch[i].peak_r, step);
    }
}

static void usage(const char *prog) {
    fprintf(stderr,
            "usage: %s <input.s1rec> [--fps N] [--start MS] [--end MS] "
            "[--cues file.txt] [--no-auto-screen] [--board-id N]\n",
            prog);
}

int main(int argc, char **argv) {
    if (argc < 2) {
        usage(argv[0]);
        return 2;
    }

    const char *in_path   = NULL;
    const char *cues_path = NULL;
    uint32_t    fps       = 30u;
    uint32_t    start_ms  = 0u;
    bool        has_end   = false;
    uint32_t    end_ms    = 0u;
    bool        auto_scr  = true;
    bool        board_frc = false;
    uint8_t     board_id  = (uint8_t)S1_BOARD_ID;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--fps") == 0 && i + 1 < argc) {
            int v = atoi(argv[++i]);
            if (v < 1 || v > 120) {
                fprintf(stderr, "error: --fps must be 1..120\n");
                return 2;
            }
            fps = (uint32_t)v;
        } else if (strcmp(argv[i], "--start") == 0 && i + 1 < argc) {
            long v = atol(argv[++i]);
            if (v < 0) v = 0;
            start_ms = (uint32_t)v;
        } else if (strcmp(argv[i], "--end") == 0 && i + 1 < argc) {
            long v = atol(argv[++i]);
            if (v < 0) v = 0;
            end_ms  = (uint32_t)v;
            has_end = true;
        } else if (strcmp(argv[i], "--cues") == 0 && i + 1 < argc) {
            cues_path = argv[++i];
        } else if (strcmp(argv[i], "--no-auto-screen") == 0) {
            auto_scr = false;
        } else if (strcmp(argv[i], "--board-id") == 0 && i + 1 < argc) {
            board_frc = true;
            board_id  = (uint8_t)atoi(argv[++i]);
        } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            usage(argv[0]);
            return 0;
        } else if (argv[i][0] == '-') {
            fprintf(stderr, "error: unknown option %s\n", argv[i]);
            usage(argv[0]);
            return 2;
        } else if (!in_path) {
            in_path = argv[i];
        } else {
            fprintf(stderr, "error: unexpected argument %s\n", argv[i]);
            return 2;
        }
    }

    if (!in_path) {
        usage(argv[0]);
        return 2;
    }

    rec_list_t events = {0};
    if (!load_s1rec(in_path, &events)) {
        rec_list_free(&events);
        return 1;
    }
    if (cues_path && !load_cues_file(cues_path, &events)) {
        rec_list_free(&events);
        return 1;
    }

    if (events.count > 1u) {
        qsort(events.items, events.count, sizeof(rec_evt_t), cmp_rec_evt);
    }

    if (!has_end) {
        end_ms = (events.count > 0u) ? events.items[events.count - 1u].ts_ms : 0u;
    }
    if (end_ms < start_ms) {
        end_ms = start_ms;
    }

    sim_state_t st;
    init_sim_state(&st, auto_scr, board_frc, board_id);

    uint16_t fb[S1_FB_W * S1_FB_H];
    size_t ev_idx = 0u;
    uint64_t frames_out = 0ULL;

    for (uint64_t f = 0ULL;; f++) {
        uint64_t t64 = (uint64_t)start_ms + (f * 1000ULL) / (uint64_t)fps;
        if (t64 > (uint64_t)end_ms) break;
        uint32_t t_ms = (uint32_t)t64;

        while (ev_idx < events.count && events.items[ev_idx].ts_ms <= t_ms) {
            const rec_evt_t *ev = &events.items[ev_idx];
            if (ev->kind == REC_KIND_RX) {
                apply_rx_packet(&st, ev->data, ev->len, ev->ts_ms);
            } else if (ev->kind == REC_KIND_CUE) {
                apply_cue_cmd(&st, (const char *)ev->data, ev->ts_ms);
            }
            ev_idx++;
        }

        decay_peak_holds(&st.mix, fps);
        s1_ui_render(&st.ui, fb, &st.mix, &st.sched, &st.sys, t_ms);
        if (fwrite(fb, sizeof(uint16_t), S1_FB_W * S1_FB_H, stdout) != (size_t)(S1_FB_W * S1_FB_H)) {
            fprintf(stderr, "error: broken stdout pipe while writing frame %llu\n",
                    (unsigned long long)f);
            rec_list_free(&events);
            return 1;
        }
        frames_out++;
    }

    fflush(stdout);
    fprintf(stderr, "sim_video_render: rendered %llu frames (%u fps, %u..%u ms, %zu events)\n",
            (unsigned long long)frames_out, (unsigned)fps,
            (unsigned)start_ms, (unsigned)end_ms, events.count);
    rec_list_free(&events);
    return 0;
}
