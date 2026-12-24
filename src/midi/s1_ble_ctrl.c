/* SPDX-License-Identifier: MPL-2.0
 * SUM-1 portable BLE-MIDI Central manager (clean-room implementation).
 */
#include "s1_ble_ctrl.h"
#include <stdio.h>
#include <string.h>

_Static_assert(sizeof(s1_ble_dev_rec_t) == 66u, "s1_ble_dev_rec_t must be 66 bytes");
_Static_assert(sizeof(s1_ble_dev_store_t) == S1_BLE_STORE_SIZE, "s1_ble_dev_store_t must be 70 bytes");

#define BLE_ADV_IND         0u
#define BLE_SCAN_RSP        4u
#define BLE_PICK_TIMEOUT_MS 10000u
#define BLE_BG_FAST_DUR_MS  30000u
#define BLE_BG_FAST_TRY_MS  2000u
#define BLE_BG_FAST_GAP_MS  1000u
#define BLE_BG_SLOW_TRY_MS  1000u
#define BLE_BG_SLOW_GAP_MS  9000u
#define BLE_AGE_PERIOD_MS   1000u
#define BLE_AGE_MIDI_MS     10000u
#define BLE_AGE_UNCONF_MS   3000u
#define BLE_PICK_MAX_TRIES  4u
#define BLE_BG_MAX_TRIES    2u
#define BLE_MAX_KEY_FAILS   2u

/* BLE-MIDI 1.0 Service UUID: 03B80E5A-EDE8-4B33-A751-6CE34EC4C700 (little-endian) */
static const uint8_t k_midi_svc_uuid[16] = {
    0x00u, 0xC7u, 0xC4u, 0x4Eu, 0xE3u, 0x6Cu, 0x51u, 0xA7u,
    0x33u, 0x4Bu, 0xE8u, 0xEDu, 0x5Au, 0x0Eu, 0xB8u, 0x03u
};

static uint16_t rd16_le(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0]) | ((uint16_t)p[1] << 8));
}

static void wr16_le(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static void copy_name_trunc(char dst[S1_BLE_NAME_MAX + 1u], const char *src) {
    size_t i = 0u;
    if (src) {
        while (i < S1_BLE_NAME_MAX && src[i] != '\0') {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = '\0';
}

static void fmt_addr_short(const uint8_t a[6], char out[S1_BLE_NAME_MAX + 1u]) {
    snprintf(out, S1_BLE_NAME_MAX + 1u, "%02X:%02X..%02X:%02X",
             (unsigned)a[5], (unsigned)a[4], (unsigned)a[1], (unsigned)a[0]);
}

static void set_status(s1_ble_ctrl_t *c, const char *fmt, const char *arg) {
    if (arg) snprintf(c->status_msg, sizeof(c->status_msg), fmt, arg);
    else     snprintf(c->status_msg, sizeof(c->status_msg), "%s", fmt);
}

static void store_reset(s1_ble_dev_store_t *s) {
    memset(s, 0, sizeof(*s));
    s->mark = S1_BLE_STORE_MARK;
    s->ver  = S1_BLE_STORE_VER;
    s->sel  = S1_BLE_SEL_NONE;
}

static bool store_has_last(const s1_ble_dev_store_t *s) {
    return (s->dev.info & (S1_BLE_DEV_USED | S1_BLE_DEV_CENTRAL)) ==
           (S1_BLE_DEV_USED | S1_BLE_DEV_CENTRAL);
}

static void store_load_raw(s1_ble_dev_store_t *s, const uint8_t raw[S1_BLE_STORE_SIZE]) {
    if (!raw) {
        store_reset(s);
        return;
    }
    memcpy(s, raw, S1_BLE_STORE_SIZE);
    if (s->mark != S1_BLE_STORE_MARK || s->ver != S1_BLE_STORE_VER || s->sel > S1_BLE_SEL_LAST) {
        store_reset(s);
        return;
    }
    if (!store_has_last(s)) {
        memset(&s->dev, 0, sizeof(s->dev));
        s->sel = S1_BLE_SEL_NONE;
    }
}

static void store_emit_raw(const s1_ble_dev_store_t *s, uint8_t out[S1_BLE_STORE_SIZE], bool *changed) {
    if (out) memcpy(out, s, S1_BLE_STORE_SIZE);
    if (changed) *changed = true;
}

static void store_set_last(s1_ble_dev_store_t *s, const uint8_t addr[6], uint8_t addr_rand, const char *name) {
    bool keep = store_has_last(s) &&
                (((s->dev.info & S1_BLE_DEV_RANDOM) ? 1u : 0u) == (addr_rand ? 1u : 0u)) &&
                (memcmp(s->dev.addr, addr, 6u) == 0);
    if (!keep) memset(&s->dev, 0, sizeof(s->dev));
    memcpy(s->dev.addr, addr, 6u);
    s->dev.info = (uint8_t)((s->dev.info & (S1_BLE_DEV_BONDED | S1_BLE_DEV_IRK)) |
                            S1_BLE_DEV_USED | S1_BLE_DEV_CENTRAL |
                            (addr_rand ? S1_BLE_DEV_RANDOM : 0u));
    memset(s->dev.name, 0, sizeof(s->dev.name));
    if (name) {
        for (size_t i = 0u; i < S1_BLE_NAME_MAX && name[i] != '\0'; i++) {
            s->dev.name[i] = name[i];
        }
    }
    s->sel = S1_BLE_SEL_LAST;
}

static void store_apply_keys(s1_ble_dev_store_t *s, const s1_ble_keys_t *k) {
    if (!store_has_last(s) || !k) return;
    if (k->has & S1_BLE_KEYS_LTK) {
        memcpy(s->dev.ltk, k->ltk, 16u);
        memcpy(s->dev.rand, k->rand, 8u);
        wr16_le(s->dev.ediv, k->ediv);
        s->dev.info |= S1_BLE_DEV_BONDED;
        if (k->has & S1_BLE_KEYS_AUTH) s->dev.sec |= S1_BLE_SEC_AUTH;
        else                           s->dev.sec &= (uint8_t)~S1_BLE_SEC_AUTH;
    }
    if (k->has & S1_BLE_KEYS_ID) {
        memcpy(s->dev.irk, k->irk, 16u);
        memcpy(s->dev.addr, k->id, 6u);
        s->dev.info = (uint8_t)((s->dev.info & ~S1_BLE_DEV_RANDOM) |
                                (k->id_rand ? S1_BLE_DEV_RANDOM : 0u) |
                                S1_BLE_DEV_IRK);
    }
}

bool s1_ble_ctrl_has_last(const s1_ble_ctrl_t *c) {
    return c && store_has_last(&c->store);
}

void s1_ble_ctrl_last_name(const s1_ble_ctrl_t *c, char out[S1_BLE_NAME_MAX + 1u]) {
    if (!out) return;
    out[0] = '\0';
    if (!c || !store_has_last(&c->store)) return;
    size_t n = 0u;
    while (n < S1_BLE_NAME_MAX && c->store.dev.name[n] != '\0') {
        out[n] = c->store.dev.name[n];
        n++;
    }
    out[n] = '\0';
    if (n == 0u) fmt_addr_short(c->store.dev.addr, out);
}

static void parse_ad_name(char dst[S1_BLE_NAME_MAX + 1u], const uint8_t *src, uint32_t len) {
    uint32_t i = 0u, o = 0u;
    while (i < len && o < S1_BLE_NAME_MAX) {
        uint8_t ch = src[i++];
        if (ch == 0u) break;
        if (ch >= 0x20u && ch < 0x7Fu) {
            dst[o++] = (char)ch;
        } else if (ch >= 0xC0u) {
            dst[o++] = '?';
            while (i < len && (src[i] & 0xC0u) == 0x80u) i++;
        } else {
            dst[o++] = '?';
        }
    }
    dst[o] = '\0';
}

static void scan_rebuild_visible(s1_ble_ctrl_t *c) {
    uint8_t idx[S1_BLE_SCAN_SLOTS];
    uint8_t n = 0u;
    uint32_t max_strength = 0u;
    uint8_t max_hits = 1u;
    for (uint8_t i = 0u; i < S1_BLE_SCAN_SLOTS; i++) {
        const s1_ble_scan_slot_t *e = &c->scan[i];
        if (!e->used || !e->midi) continue;
        idx[n++] = i;
        if (e->rssi > max_strength) max_strength = e->rssi;
        if (e->hits > max_hits) max_hits = e->hits;
    }
    /* Sort confirmed peers by RSSI (falling back to hit count, then order) */
    for (uint8_t i = 0u; i < n; i++) {
        for (uint8_t j = (uint8_t)(i + 1u); j < n; j++) {
            const s1_ble_scan_slot_t *a = &c->scan[idx[i]];
            const s1_ble_scan_slot_t *b = &c->scan[idx[j]];
            bool swap = (b->rssi > a->rssi) ||
                        (b->rssi == a->rssi && b->hits > a->hits) ||
                        (b->rssi == a->rssi && b->hits == a->hits && b->order < a->order);
            if (swap) {
                uint8_t t = idx[i];
                idx[i] = idx[j];
                idx[j] = t;
            }
        }
    }
    uint8_t out_n = (n > S1_BLE_SCAN_MAX) ? (uint8_t)S1_BLE_SCAN_MAX : n;
    c->visible_cnt = out_n;
    for (uint8_t k = 0u; k < out_n; k++) {
        const s1_ble_scan_slot_t *e = &c->scan[idx[k]];
        s1_ble_peer_item_t *v = &c->visible[k];
        memcpy(v->addr, e->addr, 6u);
        v->addr_rand = e->addr_rand;
        if (max_strength > 0u && e->rssi > 0u) {
            uint32_t ratio = (uint32_t)e->rssi * 3u;
            v->bars = (ratio >= max_strength * 2u) ? 3u :
                      (ratio >= max_strength)      ? 2u : 1u;
        } else {
            uint32_t ratio = (uint32_t)e->hits * 3u;
            v->bars = (ratio >= (uint32_t)max_hits * 2u) ? 3u :
                      (ratio >= (uint32_t)max_hits)      ? 2u : 1u;
        }
        if (e->name[0] != '\0') copy_name_trunc(v->name, e->name);
        else                    fmt_addr_short(e->addr, v->name);
    }
}

static void scan_ingest_pdu(s1_ble_ctrl_t *c, const uint8_t *pdu, uint8_t len, uint16_t rssi, uint32_t now_ms) {
    if (len < 8u) return;
    uint8_t ptype = (uint8_t)(pdu[0] & 0x0Fu);
    if (ptype != BLE_ADV_IND && ptype != BLE_SCAN_RSP) return;
    uint8_t plen = pdu[1];
    if ((uint32_t)(plen + 2u) > (uint32_t)len || plen < 6u) return;

    uint8_t addr_rand = (pdu[0] & 0x40u) ? 1u : 0u;
    const uint8_t *addr = pdu + 2u;
    const uint8_t *ad   = pdu + 8u;
    uint32_t ad_len     = (uint32_t)(plen - 6u);

    bool has_midi = false;
    uint8_t name_type = 0u;
    const uint8_t *name_ptr = NULL;
    uint32_t name_len = 0u;
    uint32_t pos = 0u;
    while (pos < ad_len) {
        uint32_t flen = ad[pos];
        if (flen == 0u) break;
        if (pos + 1u + flen > ad_len) break;
        uint8_t ftype = ad[pos + 1u];
        const uint8_t *fdata = ad + pos + 2u;
        uint32_t dlen = flen - 1u;
        if (ftype == 0x06u || ftype == 0x07u) {
            for (uint32_t k = 0u; k + 16u <= dlen; k += 16u) {
                if (memcmp(fdata + k, k_midi_svc_uuid, 16u) == 0) {
                    has_midi = true;
                }
            }
        } else if (ftype == 0x08u || ftype == 0x09u) {
            if (name_type != 0x09u) {
                name_type = ftype;
                name_ptr  = fdata;
                name_len  = dlen;
            }
        }
        pos += 1u + flen;
    }

    int slot = -1;
    for (uint8_t i = 0u; i < S1_BLE_SCAN_SLOTS; i++) {
        if (c->scan[i].used && c->scan[i].addr_rand == addr_rand &&
            memcmp(c->scan[i].addr, addr, 6u) == 0) {
            slot = (int)i;
            break;
        }
    }
    if (slot < 0) {
        if (ptype == BLE_SCAN_RSP && !has_midi && name_type == 0u) return;
        for (uint8_t i = 0u; i < S1_BLE_SCAN_SLOTS; i++) {
            if (!c->scan[i].used) { slot = (int)i; break; }
        }
        if (slot < 0) {
            int victim = -1;
            uint32_t oldest = 0xFFFFFFFFu;
            for (uint8_t i = 0u; i < S1_BLE_SCAN_SLOTS; i++) {
                if (!c->scan[i].midi && c->scan[i].seen_ms <= oldest) {
                    oldest = c->scan[i].seen_ms;
                    victim = (int)i;
                }
            }
            if (victim < 0 && has_midi) {
                for (uint8_t i = 0u; i < S1_BLE_SCAN_SLOTS; i++) {
                    if (c->scan[i].seen_ms <= oldest) {
                        oldest = c->scan[i].seen_ms;
                        victim = (int)i;
                    }
                }
            }
            if (victim < 0) return;
            slot = victim;
        }
        memset(&c->scan[slot], 0, sizeof(c->scan[slot]));
        c->scan[slot].used      = 1u;
        c->scan[slot].addr_rand = addr_rand;
        memcpy(c->scan[slot].addr, addr, 6u);
    }

    s1_ble_scan_slot_t *e = &c->scan[slot];
    if (has_midi && !e->midi) {
        e->midi  = 1u;
        e->order = ++c->scan_next_order;
    }
    if (name_type != 0u && (name_type == 0x09u || e->name_type != 0x09u)) {
        e->name_type = name_type;
        parse_ad_name(e->name, name_ptr, name_len);
    }
    if (rssi > 0u) e->rssi = rssi;
    if (e->hits < 250u) e->hits++;
    e->seen_ms = now_ms;
    if (e->midi) scan_rebuild_visible(c);
}

static void scan_age(s1_ble_ctrl_t *c, uint32_t now_ms) {
    bool changed = false;
    for (uint8_t i = 0u; i < S1_BLE_SCAN_SLOTS; i++) {
        s1_ble_scan_slot_t *e = &c->scan[i];
        if (!e->used) continue;
        uint32_t max_age = e->midi ? BLE_AGE_MIDI_MS : BLE_AGE_UNCONF_MS;
        if ((uint32_t)(now_ms - e->seen_ms) >= max_age) {
            if (e->midi) changed = true;
            memset(e, 0, sizeof(*e));
        } else {
            e->hits = (uint8_t)(e->hits >> 1);
        }
    }
    if (changed) scan_rebuild_visible(c);
}

static void set_scan(s1_ble_ctrl_t *c, bool on) {
    uint8_t want = on ? 1u : 0u;
    if (c->scan_active == want) return;
    c->scan_active = want;
    if (c->ops.scan_set) c->ops.scan_set(c->ctx, on);
}

static bool hint_matches(const s1_ble_ctrl_t *c, const uint8_t addr[6], uint8_t rnd) {
    if ((c->hint_valid & 1u) && c->hint_rand == rnd && memcmp(c->hint_addr, addr, 6u) == 0) {
        return true;
    }
    if (rnd && (c->hint_valid & 2u) && c->ops.rpa_resolve) {
        return c->ops.rpa_resolve(c->ctx, c->hint_irk, addr);
    }
    return false;
}

static bool start_connect(s1_ble_ctrl_t *c, const uint8_t addr[6], uint8_t rnd,
                          const char *name, uint32_t now_ms) {
    if (!c->ops.connect) return false;
    s1_ble_connect_req_t req;
    memset(&req, 0, sizeof(req));
    memcpy(req.addr, addr, 6u);
    req.addr_rand = rnd ? 1u : 0u;

    if ((c->attempt_to_last && (c->store.dev.sec & S1_BLE_SEC_MITM)) ||
        hint_matches(c, addr, rnd)) {
        c->attempt_mitm = 1u;
    }
    if (c->attempt_mitm) req.sec |= S1_BLE_PEER_MITM;

    if (c->attempt_to_last && (c->store.dev.info & S1_BLE_DEV_BONDED) &&
        !c->attempt_escalated &&
        (!c->attempt_mitm || (c->store.dev.sec & S1_BLE_SEC_AUTH))) {
        req.bonded = 1u;
        memcpy(req.ltk, c->store.dev.ltk, 16u);
        memcpy(req.rand, c->store.dev.rand, 8u);
        req.ediv = rd16_le(c->store.dev.ediv);
        if (c->store.dev.sec & S1_BLE_SEC_AUTH) req.sec |= S1_BLE_PEER_AUTH;
    }

    set_scan(c, false);
    c->rpa_searching = 0u;
    if (!c->ops.connect(c->ctx, &req)) return false;

    memcpy(c->attempt_addr, addr, 6u);
    c->attempt_rand = rnd ? 1u : 0u;
    copy_name_trunc(c->attempt_name, name);
    copy_name_trunc(c->peer_name, name);
    c->attempt_t0        = now_ms;
    c->attempt_active    = 1u;
    c->attempt_was_ready = 0u;
    c->phase             = S1_BLEC_CONNECTING;
    c->failed_hold       = 0u;
    set_status(c, "CONNECTING: %s", c->attempt_name);
    return true;
}

void s1_ble_ctrl_init(s1_ble_ctrl_t *c,
                      const s1_ble_ops_t *ops,
                      void *ctx,
                      const uint8_t store_raw[S1_BLE_STORE_SIZE]) {
    if (!c) return;
    memset(c, 0, sizeof(*c));
    if (ops) c->ops = *ops;
    c->ctx     = ctx;
    c->passkey = S1_BLE_NO_PASSKEY;
    store_load_raw(&c->store, store_raw);
    if (c->store.sel == S1_BLE_SEL_LAST && store_has_last(&c->store)) {
        c->bg_active = 1u;
    }
}

void s1_ble_ctrl_on_ble_off(s1_ble_ctrl_t *c) {
    if (!c) return;
    set_scan(c, false);
    if (c->ops.cancel) c->ops.cancel(c->ctx);
    c->attempt_active    = 0u;
    c->attempt_was_ready = 0u;
    c->attempt_mitm      = 0u;
    c->attempt_escalated = 0u;
    c->attempt_tries     = 0u;
    c->rpa_searching     = 0u;
    c->scan_paused       = 0u;
    c->failed_hold       = 0u;
    c->passkey_valid     = 0u;
    c->passkey           = S1_BLE_NO_PASSKEY;
    c->has_pending_keys  = 0u;
    c->peer_name[0]      = '\0';
    c->status_msg[0]     = '\0';
    c->phase             = S1_BLEC_IDLE;
}

void s1_ble_ctrl_select_none(s1_ble_ctrl_t *c,
                             uint8_t store_raw_out[S1_BLE_STORE_SIZE],
                             bool *store_changed) {
    if (!c) return;
    c->store.sel = S1_BLE_SEL_NONE;
    store_emit_raw(&c->store, store_raw_out, store_changed);
    c->bg_active         = 0u;
    c->failed_hold       = 0u;
    c->attempt_active    = 0u;
    c->attempt_was_ready = 0u;
    c->attempt_mitm      = 0u;
    c->attempt_escalated = 0u;
    c->attempt_tries     = 0u;
    c->rpa_searching     = 0u;
    c->passkey_valid     = 0u;
    c->passkey           = S1_BLE_NO_PASSKEY;
    c->has_pending_keys  = 0u;
    c->peer_name[0]      = '\0';
    c->phase             = S1_BLEC_IDLE;
    set_status(c, "PERIPHERAL (ADV)", NULL);
    if (c->ops.cancel) c->ops.cancel(c->ctx);
}

void s1_ble_ctrl_select_last(s1_ble_ctrl_t *c,
                             uint32_t now_ms,
                             uint8_t store_raw_out[S1_BLE_STORE_SIZE],
                             bool *store_changed) {
    if (!c || !store_has_last(&c->store)) return;
    c->store.sel = S1_BLE_SEL_LAST;
    store_emit_raw(&c->store, store_raw_out, store_changed);
    c->failed_hold       = 0u;
    c->key_fails         = 0u;
    c->attempt_to_last   = 1u;
    c->attempt_mitm      = 0u;
    c->attempt_escalated = 0u;
    c->attempt_tries     = 1u;
    c->bg_active         = 1u;
    c->bg_start_ms       = now_ms;
    c->bg_next_try_ms    = now_ms;
    c->has_pending_keys  = 0u;

    char lname[S1_BLE_NAME_MAX + 1u];
    s1_ble_ctrl_last_name(c, lname);
    if (c->store.dev.info & S1_BLE_DEV_IRK) {
        c->rpa_searching = 1u;
        c->attempt_t0    = now_ms;
        copy_name_trunc(c->peer_name, lname);
        set_scan(c, true);
        c->phase = S1_BLEC_CONNECTING;
        set_status(c, "SEARCHING: %s", lname);
    } else {
        uint8_t rnd = (c->store.dev.info & S1_BLE_DEV_RANDOM) ? 1u : 0u;
        (void)start_connect(c, c->store.dev.addr, rnd, lname, now_ms);
    }
}

bool s1_ble_ctrl_pick_scan(s1_ble_ctrl_t *c, uint8_t scan_idx, uint32_t now_ms) {
    if (!c || scan_idx >= c->visible_cnt) return false;
    const s1_ble_peer_item_t *v = &c->visible[scan_idx];
    c->failed_hold       = 0u;
    c->key_fails         = 0u;
    c->attempt_to_last   = 0u;
    c->attempt_mitm      = 0u;
    c->attempt_escalated = 0u;
    c->attempt_tries     = 1u;
    c->bg_active         = 0u;
    c->has_pending_keys  = 0u;
    return start_connect(c, v->addr, v->addr_rand, v->name, now_ms);
}

void s1_ble_ctrl_forget_last(s1_ble_ctrl_t *c,
                             uint8_t store_raw_out[S1_BLE_STORE_SIZE],
                             bool *store_changed) {
    if (!c) return;
    store_reset(&c->store);
    store_emit_raw(&c->store, store_raw_out, store_changed);
    c->bg_active         = 0u;
    c->failed_hold       = 0u;
    c->key_fails         = 0u;
    c->hint_valid        = 0u;
    c->has_pending_keys  = 0u;
    c->rpa_searching     = 0u;
    if (c->attempt_active && c->attempt_to_last) {
        if (c->ops.cancel) c->ops.cancel(c->ctx);
        c->attempt_active    = 0u;
        c->attempt_was_ready = 0u;
        c->peer_name[0]      = '\0';
        c->phase             = S1_BLEC_IDLE;
    }
    set_status(c, "FORGOT LAST DEVICE", NULL);
}

static void record_mitm_hint(s1_ble_ctrl_t *c) {
    memcpy(c->hint_addr, c->attempt_addr, 6u);
    c->hint_rand  = c->attempt_rand;
    c->hint_valid = 1u;
    if (c->has_pending_keys && (c->pending_keys.has & S1_BLE_KEYS_ID)) {
        memcpy(c->hint_irk, c->pending_keys.irk, 16u);
        c->hint_valid |= 2u;
    }
}

static void handle_attempt_ended(s1_ble_ctrl_t *c, const s1_ble_hw_state_t *hw, uint32_t now_ms,
                                 uint8_t store_raw_out[S1_BLE_STORE_SIZE], bool *store_changed) {
    uint8_t fail = hw->cen_fail;
    bool was_ready = (c->attempt_was_ready != 0u);
    bool to_last   = (c->attempt_to_last != 0u);
    uint8_t max_tries = to_last ? (c->bg_active ? BLE_BG_MAX_TRIES : BLE_PICK_MAX_TRIES) : BLE_PICK_MAX_TRIES;

    c->attempt_active    = 0u;
    c->attempt_was_ready = 0u;
    c->passkey_valid     = 0u;
    c->passkey           = S1_BLE_NO_PASSKEY;

    if (fail == S1_BLE_FAIL_NEED_MITM && !c->attempt_escalated) {
        c->attempt_mitm      = 1u;
        c->attempt_escalated = 1u;
        record_mitm_hint(c);
        if (to_last && store_has_last(&c->store)) {
            c->store.dev.sec |= S1_BLE_SEC_MITM;
            store_emit_raw(&c->store, store_raw_out, store_changed);
        }
        (void)start_connect(c, c->attempt_addr, c->attempt_rand, c->attempt_name, now_ms);
        return;
    }

    if (fail == S1_BLE_FAIL_KEY && to_last && store_has_last(&c->store)) {
        c->key_fails++;
        if (c->key_fails < BLE_MAX_KEY_FAILS && !hw->prompted) {
            (void)start_connect(c, c->attempt_addr, c->attempt_rand, c->attempt_name, now_ms);
            return;
        }
        c->store.dev.info &= (uint8_t)~S1_BLE_DEV_BONDED;
        c->store.dev.sec  &= (uint8_t)~S1_BLE_SEC_AUTH;
        store_emit_raw(&c->store, store_raw_out, store_changed);
        c->key_fails   = 0u;
        c->bg_active   = 0u;
        c->failed_hold = 1u;
        c->phase       = S1_BLEC_FAILED;
        set_status(c, "FAILED: KEY LOST", NULL);
        return;
    }

    if (!was_ready && fail == S1_BLE_FAIL_LOST && !hw->prompted && c->attempt_tries < max_tries) {
        c->attempt_tries++;
        (void)start_connect(c, c->attempt_addr, c->attempt_rand, c->attempt_name, now_ms);
        return;
    }

    /* Clean disconnect after being ready while LAST is selected -> resume bg search */
    if (was_ready && to_last && c->store.sel == S1_BLE_SEL_LAST && store_has_last(&c->store)) {
        c->bg_active      = 1u;
        c->bg_start_ms    = now_ms;
        c->bg_next_try_ms = now_ms + BLE_BG_FAST_GAP_MS;
        c->peer_name[0]   = '\0';
        c->phase          = S1_BLEC_IDLE;
        set_status(c, "DISCONNECTED", NULL);
        return;
    }

    if (c->bg_active && !was_ready && fail == S1_BLE_FAIL_LOST && !hw->prompted) {
        uint32_t el = (uint32_t)(now_ms - c->bg_start_ms);
        uint32_t gap = (el < BLE_BG_FAST_DUR_MS) ? BLE_BG_FAST_GAP_MS : BLE_BG_SLOW_GAP_MS;
        c->bg_next_try_ms = now_ms + gap;
        c->phase          = S1_BLEC_IDLE;
        return;
    }

    c->bg_active   = 0u;
    c->failed_hold = 1u;
    c->phase       = S1_BLEC_FAILED;
    switch (fail) {
    case S1_BLE_FAIL_NO_MIDI:   set_status(c, "FAILED: NO BLE-MIDI", NULL); break;
    case S1_BLE_FAIL_PAIRING:   set_status(c, "FAILED: PAIR FAIL", NULL);   break;
    case S1_BLE_FAIL_AUTH:      set_status(c, "FAILED: AUTH FAIL", NULL);   break;
    case S1_BLE_FAIL_GATT:      set_status(c, "FAILED: GATT ERR", NULL);    break;
    case S1_BLE_FAIL_NEED_PAIR: set_status(c, "FAILED: NEEDS PAIR", NULL);  break;
    default:                    set_status(c, "FAILED: LOST", NULL);        break;
    }
}

void s1_ble_ctrl_poll(s1_ble_ctrl_t *c,
                      uint32_t now_ms,
                      bool ble_enabled,
                      bool devs_open,
                      bool wifi_rec_active,
                      uint8_t store_raw_out[S1_BLE_STORE_SIZE],
                      bool *store_changed,
                      bool *newly_paired_out) {
    if (store_changed) *store_changed = false;
    if (newly_paired_out) *newly_paired_out = false;
    if (!c) return;

    if (!ble_enabled) {
        s1_ble_ctrl_on_ble_off(c);
        return;
    }

    s1_ble_hw_state_t hw;
    memset(&hw, 0, sizeof(hw));
    hw.passkey = S1_BLE_NO_PASSKEY;
    if (c->ops.get_state) c->ops.get_state(c->ctx, &hw);

    /* Surface live passkey across any screen while SMP displays it */
    if (hw.passkey != S1_BLE_NO_PASSKEY) {
        c->passkey_valid = 1u;
        c->passkey       = hw.passkey;
    } else {
        c->passkey_valid = 0u;
        c->passkey       = S1_BLE_NO_PASSKEY;
    }

    /* Absorb newly arrived initiator bond/identity keys */
    if (c->ops.take_keys) {
        s1_ble_keys_t k;
        while (c->ops.take_keys(c->ctx, &k)) {
            c->pending_keys     = k;
            c->has_pending_keys = 1u;
            if (c->attempt_was_ready && c->attempt_to_last && store_has_last(&c->store)) {
                store_apply_keys(&c->store, &k);
                c->has_pending_keys = 0u;
                store_emit_raw(&c->store, store_raw_out, store_changed);
                if (newly_paired_out) *newly_paired_out = true;
            }
        }
    }

    /* Pause scanning and new background searches during Wi-Fi REC (keep active links alive) */
    if (wifi_rec_active) {
        c->scan_paused = devs_open ? 1u : 0u;
        set_scan(c, false);
        c->rpa_searching = 0u;
    } else {
        c->scan_paused = 0u;
    }

    /* Drain any queued advertising reports */
    if (c->ops.scan_take) {
        uint8_t pdu[40];
        uint16_t rssi = 0u;
        while (true) {
            uint8_t n = c->ops.scan_take(c->ctx, pdu, &rssi);
            if (n == 0u) break;
            if (c->rpa_searching && store_has_last(&c->store) &&
                (c->store.dev.info & S1_BLE_DEV_IRK) && n >= 8u && (pdu[0] & 0x0Fu) == BLE_ADV_IND) {
                uint8_t rnd = (pdu[0] & 0x40u) ? 1u : 0u;
                const uint8_t *addr = pdu + 2u;
                if (rnd && c->ops.rpa_resolve && c->ops.rpa_resolve(c->ctx, c->store.dev.irk, addr)) {
                    char lname[S1_BLE_NAME_MAX + 1u];
                    s1_ble_ctrl_last_name(c, lname);
                    c->attempt_to_last = 1u;
                    if (start_connect(c, addr, rnd, lname, now_ms)) {
                        return;
                    }
                    break;
                }
            }
            if (devs_open) {
                scan_ingest_pdu(c, pdu, n, rssi, now_ms);
            }
        }
    }

    if (devs_open && !wifi_rec_active && (uint32_t)(now_ms - c->last_age_ms) >= BLE_AGE_PERIOD_MS) {
        c->last_age_ms = now_ms;
        scan_age(c, now_ms);
    }

    /* Track active connect attempt / live central link */
    if (c->attempt_active) {
        if (hw.cen_state == S1_BLE_HW_READY) {
            if (!c->attempt_was_ready) {
                c->attempt_was_ready = 1u;
                c->key_fails         = 0u;
                c->attempt_tries     = 0u;
                c->bg_active         = 0u;
                store_set_last(&c->store, c->attempt_addr, c->attempt_rand, c->attempt_name);
                c->attempt_to_last   = 1u;
                if (c->has_pending_keys) {
                    store_apply_keys(&c->store, &c->pending_keys);
                    c->has_pending_keys = 0u;
                    if (newly_paired_out) *newly_paired_out = true;
                }
                if (c->attempt_mitm) c->store.dev.sec |= S1_BLE_SEC_MITM;
                store_emit_raw(&c->store, store_raw_out, store_changed);
            }
            c->phase = S1_BLEC_CONNECTED;
            copy_name_trunc(c->peer_name, c->attempt_name);
            set_status(c, "CONNECTED: %s", c->peer_name);
            return;
        }
        if (hw.cen_state == S1_BLE_HW_SETUP) {
            c->phase = hw.pairing ? S1_BLEC_PAIRING : S1_BLEC_CONNECTING;
            set_status(c, hw.pairing ? "PAIRING: %s" : "CONNECTING: %s", c->attempt_name);
            return;
        }
        if (hw.cen_state == S1_BLE_HW_CONNECTING) {
            uint32_t el = (uint32_t)(now_ms - c->attempt_t0);
            uint32_t lim = (c->bg_active && c->attempt_to_last)
                               ? (((uint32_t)(now_ms - c->bg_start_ms) < BLE_BG_FAST_DUR_MS)
                                      ? BLE_BG_FAST_TRY_MS : BLE_BG_SLOW_TRY_MS)
                               : BLE_PICK_TIMEOUT_MS;
            if (el >= lim) {
                if (c->ops.cancel) c->ops.cancel(c->ctx);
                c->attempt_active = 0u;
                if (c->bg_active && c->attempt_to_last) {
                    uint32_t gap = ((uint32_t)(now_ms - c->bg_start_ms) < BLE_BG_FAST_DUR_MS)
                                       ? BLE_BG_FAST_GAP_MS : BLE_BG_SLOW_GAP_MS;
                    c->bg_next_try_ms = now_ms + gap;
                    c->phase          = S1_BLEC_IDLE;
                } else {
                    c->failed_hold = 1u;
                    c->phase       = S1_BLEC_FAILED;
                    set_status(c, "FAILED: NOT FOUND", NULL);
                }
            }
            return;
        }
        /* hw.cen_state == IDLE: attempt ended or disconnected */
        handle_attempt_ended(c, &hw, now_ms, store_raw_out, store_changed);
        return;
    }

    /* RPA search window timeout */
    if (c->rpa_searching) {
        uint32_t el = (uint32_t)(now_ms - c->bg_start_ms);
        uint32_t lim = (el < BLE_BG_FAST_DUR_MS) ? BLE_BG_FAST_TRY_MS : BLE_BG_SLOW_TRY_MS;
        if ((uint32_t)(now_ms - c->attempt_t0) >= lim) {
            c->rpa_searching = 0u;
            if (!devs_open) set_scan(c, false);
            if (c->bg_active) {
                c->bg_next_try_ms = now_ms + ((el < BLE_BG_FAST_DUR_MS) ? BLE_BG_FAST_GAP_MS : BLE_BG_SLOW_GAP_MS);
                c->phase          = S1_BLEC_IDLE;
            } else {
                c->failed_hold = 1u;
                c->phase       = S1_BLEC_FAILED;
                set_status(c, "FAILED: NOT FOUND", NULL);
            }
        }
        return;
    }

    /* Foreground scan when BLE DEVICES screen is open */
    if (devs_open) {
        if (!wifi_rec_active && !hw.is_periph) {
            set_scan(c, true);
            if (!c->failed_hold) {
                c->phase = S1_BLEC_SCANNING;
                set_status(c, "SCANNING BLE-MIDI...", NULL);
            }
        } else if (wifi_rec_active) {
            set_scan(c, false);
            if (!c->failed_hold) {
                c->phase = S1_BLEC_IDLE;
                set_status(c, "SCAN PAUSED (REC)", NULL);
            }
        }
        return;
    }

    /* No foreground scan: stop scanning if it was left on */
    set_scan(c, false);

    /* Background duty-cycled LAST auto-reconnect when peripheral isn't busy */
    if (!wifi_rec_active && !hw.is_periph && !c->failed_hold &&
        c->store.sel == S1_BLE_SEL_LAST && store_has_last(&c->store)) {
        if (!c->bg_active) {
            c->bg_active      = 1u;
            c->bg_start_ms    = now_ms;
            c->bg_next_try_ms = now_ms;
        }
        if ((int32_t)(now_ms - c->bg_next_try_ms) >= 0) {
            char lname[S1_BLE_NAME_MAX + 1u];
            s1_ble_ctrl_last_name(c, lname);
            c->attempt_to_last   = 1u;
            c->attempt_mitm      = 0u;
            c->attempt_escalated = 0u;
            c->attempt_tries     = 1u;
            if (c->store.dev.info & S1_BLE_DEV_IRK) {
                c->rpa_searching = 1u;
                c->attempt_t0    = now_ms;
                copy_name_trunc(c->peer_name, lname);
                set_scan(c, true);
                c->phase = S1_BLEC_CONNECTING;
                set_status(c, "SEARCHING: %s", lname);
            } else {
                uint8_t rnd = (c->store.dev.info & S1_BLE_DEV_RANDOM) ? 1u : 0u;
                if (!start_connect(c, c->store.dev.addr, rnd, lname, now_ms)) {
                    c->bg_next_try_ms = now_ms + BLE_BG_FAST_GAP_MS;
                }
            }
        }
        return;
    }

    if (!c->failed_hold) {
        c->phase = S1_BLEC_IDLE;
    }
}
