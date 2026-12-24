/* SPDX-License-Identifier: MPL-2.0
 * SUM-1 portable BLE-MIDI Central manager (no hardware access).
 *
 * Handles clean-room BLE advertising scan/parsing, device selection & LAST
 * auto-reconnect (including RPA resolution via IRK), Just Works / Passkey
 * MITM retry, stale-bond recovery, Wi-Fi REC scan pausing, and 70-byte
 * flash store serialization compatible with ble_store.h.
 */
#ifndef S1_BLE_CTRL_H
#define S1_BLE_CTRL_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define S1_BLE_NO_PASSKEY   0xFFFFFFFFu
#define S1_BLE_NAME_MAX     16u
#define S1_BLE_SCAN_MAX     6u
#define S1_BLE_SCAN_SLOTS   8u
#define S1_BLE_STORE_SIZE   70u
#define S1_BLE_STORE_MARK   0xB6u
#define S1_BLE_STORE_VER    1u

/* Store selection & dev.info / dev.sec flags (matches ble_store.h wire layout) */
enum {
    S1_BLE_SEL_NONE = 0u,
    S1_BLE_SEL_LAST = 1u
};

#define S1_BLE_DEV_RANDOM   0x01u
#define S1_BLE_DEV_CENTRAL  0x02u
#define S1_BLE_DEV_BONDED   0x04u
#define S1_BLE_DEV_IRK      0x08u
#define S1_BLE_DEV_USED     0x80u

#define S1_BLE_SEC_AUTH     0x01u
#define S1_BLE_SEC_MITM     0x02u

/* Mirror of ble.h peer security, key mask, state, and failure codes */
#define S1_BLE_PEER_AUTH    0x01u
#define S1_BLE_PEER_MITM    0x02u

#define S1_BLE_KEYS_LTK     0x01u
#define S1_BLE_KEYS_ID      0x02u
#define S1_BLE_KEYS_AUTH    0x04u

enum {
    S1_BLE_HW_IDLE       = 0u,
    S1_BLE_HW_CONNECTING = 1u,
    S1_BLE_HW_SETUP      = 2u,
    S1_BLE_HW_READY      = 3u
};

enum {
    S1_BLE_FAIL_NONE      = 0u,
    S1_BLE_FAIL_LOST      = 1u,
    S1_BLE_FAIL_NO_MIDI   = 2u,
    S1_BLE_FAIL_PAIRING   = 3u,
    S1_BLE_FAIL_AUTH      = 4u,
    S1_BLE_FAIL_GATT      = 5u,
    S1_BLE_FAIL_NEED_MITM = 6u,
    S1_BLE_FAIL_KEY       = 7u,
    S1_BLE_FAIL_NEED_PAIR = 8u
};

typedef enum {
    S1_BLEC_IDLE       = 0u,
    S1_BLEC_SCANNING   = 1u,
    S1_BLEC_CONNECTING = 2u,
    S1_BLEC_PAIRING    = 3u,
    S1_BLEC_CONNECTED  = 4u,
    S1_BLEC_FAILED     = 5u
} s1_ble_cen_phase_t;

typedef struct {
    uint8_t addr[6];
    uint8_t info;
    char    name[S1_BLE_NAME_MAX];
    uint8_t ltk[16];
    uint8_t rand[8];
    uint8_t ediv[2];
    uint8_t irk[16];
    uint8_t sec;
} s1_ble_dev_rec_t;

typedef struct {
    uint8_t          mark;
    uint8_t          ver;
    uint8_t          sel;
    uint8_t          rsv;
    s1_ble_dev_rec_t dev;
} s1_ble_dev_store_t;

typedef struct {
    uint8_t addr[6];
    uint8_t addr_rand;
    uint8_t bars; /* 1..3 */
    char    name[S1_BLE_NAME_MAX + 1u];
} s1_ble_peer_item_t;

typedef struct {
    uint8_t  addr[6];
    uint8_t  addr_rand;
    uint8_t  bonded;
    uint8_t  sec;
    uint8_t  ltk[16];
    uint8_t  rand[8];
    uint16_t ediv;
} s1_ble_connect_req_t;

typedef struct {
    uint8_t  has;
    uint8_t  ltk[16];
    uint8_t  rand[8];
    uint16_t ediv;
    uint8_t  irk[16];
    uint8_t  id[6];
    uint8_t  id_rand;
} s1_ble_keys_t;

typedef struct {
    uint8_t  cen_state;     /* S1_BLE_HW_* */
    uint8_t  cen_fail;      /* S1_BLE_FAIL_* */
    uint8_t  cen_code;
    uint8_t  is_central;    /* 1 when active link is central role */
    uint8_t  is_periph;     /* 1 when active link is peripheral role */
    uint8_t  is_scanning;
    uint8_t  pairing;
    uint8_t  prompted;
    uint8_t  mitm;
    uint32_t passkey;       /* S1_BLE_NO_PASSKEY when none */
} s1_ble_hw_state_t;

typedef struct {
    void    (*scan_set)(void *ctx, bool on);
    uint8_t (*scan_take)(void *ctx, uint8_t *pdu, uint16_t *rssi);
    bool    (*connect)(void *ctx, const s1_ble_connect_req_t *req);
    void    (*cancel)(void *ctx);
    void    (*get_state)(void *ctx, s1_ble_hw_state_t *out);
    bool    (*take_keys)(void *ctx, s1_ble_keys_t *out);
    bool    (*rpa_resolve)(void *ctx, const uint8_t irk[16], const uint8_t addr[6]);
} s1_ble_ops_t;

typedef struct {
    uint8_t  used;
    uint8_t  midi;
    uint8_t  addr_rand;
    uint8_t  addr[6];
    uint8_t  name_type; /* 0, 0x08 short, 0x09 complete */
    char     name[S1_BLE_NAME_MAX + 1u];
    uint16_t rssi;
    uint8_t  hits;
    uint32_t seen_ms;
    uint32_t order;
} s1_ble_scan_slot_t;

typedef struct {
    s1_ble_ops_t       ops;
    void              *ctx;
    s1_ble_dev_store_t store;

    s1_ble_scan_slot_t scan[S1_BLE_SCAN_SLOTS];
    uint32_t           scan_next_order;
    uint32_t           last_age_ms;
    s1_ble_peer_item_t visible[S1_BLE_SCAN_MAX];
    uint8_t            visible_cnt;

    s1_ble_cen_phase_t phase;
    uint8_t            scan_active;
    uint8_t            scan_paused;
    uint8_t            attempt_active;   /* 1 = tracking active connect/link */
    uint8_t            attempt_to_last;  /* 1 = targeting stored LAST */
    uint8_t            attempt_was_ready;
    uint8_t            attempt_mitm;
    uint8_t            attempt_escalated;
    uint8_t            attempt_tries;
    uint8_t            key_fails;
    uint8_t            rpa_searching;    /* 1 = scanning to resolve LAST IRK */
    uint8_t            attempt_addr[6];
    uint8_t            attempt_rand;
    char               attempt_name[S1_BLE_NAME_MAX + 1u];
    uint32_t           attempt_t0;

    uint8_t            bg_active;        /* 1 = duty-cycled LAST search running */
    uint32_t           bg_start_ms;
    uint32_t           bg_next_try_ms;

    uint8_t            hint_valid;       /* bit0: addr, bit1: irk */
    uint8_t            hint_addr[6];
    uint8_t            hint_rand;
    uint8_t            hint_irk[16];

    uint8_t            has_pending_keys;
    s1_ble_keys_t      pending_keys;

    uint8_t            failed_hold;
    uint8_t            passkey_valid;
    uint32_t           passkey;
    char               peer_name[S1_BLE_NAME_MAX + 1u];
    char               status_msg[32];
} s1_ble_ctrl_t;

void s1_ble_ctrl_init(s1_ble_ctrl_t *c,
                      const s1_ble_ops_t *ops,
                      void *ctx,
                      const uint8_t store_raw[S1_BLE_STORE_SIZE]);

void s1_ble_ctrl_poll(s1_ble_ctrl_t *c,
                      uint32_t now_ms,
                      bool ble_enabled,
                      bool devs_open,
                      bool wifi_rec_active,
                      uint8_t store_raw_out[S1_BLE_STORE_SIZE],
                      bool *store_changed,
                      bool *newly_paired_out);

void s1_ble_ctrl_select_none(s1_ble_ctrl_t *c,
                             uint8_t store_raw_out[S1_BLE_STORE_SIZE],
                             bool *store_changed);

void s1_ble_ctrl_select_last(s1_ble_ctrl_t *c,
                             uint32_t now_ms,
                             uint8_t store_raw_out[S1_BLE_STORE_SIZE],
                             bool *store_changed);

bool s1_ble_ctrl_pick_scan(s1_ble_ctrl_t *c,
                           uint8_t scan_idx,
                           uint32_t now_ms);

void s1_ble_ctrl_forget_last(s1_ble_ctrl_t *c,
                             uint8_t store_raw_out[S1_BLE_STORE_SIZE],
                             bool *store_changed);

void s1_ble_ctrl_on_ble_off(s1_ble_ctrl_t *c);

bool s1_ble_ctrl_has_last(const s1_ble_ctrl_t *c);
void s1_ble_ctrl_last_name(const s1_ble_ctrl_t *c, char out[S1_BLE_NAME_MAX + 1u]);

#ifdef __cplusplus
}
#endif

#endif /* S1_BLE_CTRL_H */
