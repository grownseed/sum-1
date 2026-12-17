/* SPDX-License-Identifier: MPL-2.0
 * SUM-1 board configuration for M-VAVE SMK-37 (Pro / Elite / MKE-P37, AC791N / WL82).
 *
 * Protected flash ranges (NEVER erased or written by SUM-1 or its loader):
 *   0x000000..0x003FFF : SPL / boot config
 *   0x0C0000..0x0C0FFF : BTIF (Bluetooth pairing)
 *   0x0C1000..0x0C1FFF : USRTRIM ('trimdat' factory key/pad/pedal calibration)
 *   0x0F4000..0x0FFFFF : USR stock resources + key_mac */
#ifndef S1_BOARD_CFG_H
#define S1_BOARD_CFG_H

#define S1_BOARD_FM1            0
#define S1_BOARD_SMK37          1

#if defined(FELUCCA_UART) && FELUCCA_UART
#error "FM-1 TRS MIDI IN (PH8) must be disabled on SMK-37 (PH8 is matrix row)"
#endif

#if defined(S1_SMK_MODEL_PRO) && S1_SMK_MODEL_PRO
#define S1_BOARD_ID             1u
#define S1_BOARD_NAME           "SMK-37 Pro"
#define FELUCCA_USB_PRODUCT     "SUM-1 SMK-37 Pro"
#define S1_DEF_FELUCCA_ID       "SMK-37 Pro_8915"
#define OTA_REC_NAME            "ota-SMK-37 Pro_016"
#elif defined(S1_SMK_MODEL_MKE) && S1_SMK_MODEL_MKE
#define S1_BOARD_ID             3u
#define S1_BOARD_NAME           "MKE-P37"
#define FELUCCA_USB_PRODUCT     "SUM-1 MKE-P37"
#define S1_DEF_FELUCCA_ID       "MKE-P37_8915"
#define OTA_REC_NAME            "ota-MKE-P37_016"
#else
#define S1_BOARD_ID             2u
#define S1_BOARD_NAME           "SMK-37 Elite"
#define FELUCCA_USB_PRODUCT     "SUM-1 SMK-37 Elite"
#define S1_DEF_FELUCCA_ID       "SMK-37 Elite_8915"
#define OTA_REC_NAME            "ota-SMK-37 Elite_016"
#endif

#ifndef FELUCCA_ID
#define FELUCCA_ID              S1_DEF_FELUCCA_ID
#endif

/* ---- Flash map & M-UPGRADE OTA ---- */
#define FL_APP_END              0x0009D000u
#define FM1_FLASH_PLAIN_LO      0x0009D000u
#define OTA_AREA                0x000BB000u
#define OTA_AREA_LEN            0x5000u

#define S1_WIFI_CFG_FLASH_OFF   0x0009D000u
#define S1_STORE_SEC0           0x0009E000u
#define S1_STORE_SEC1           0x0009F000u
#define S1_SCENE_SEC            0x000A0000u
#define S1_MIDI_STORE_SEC0      0x000A1000u
#define S1_MIDI_STORE_SEC1      0x000A2000u

/* Split-window Wi-Fi OTA staging: 24 sectors in VM + 41 sectors in USRFLASH = 65 sectors (260 KiB),
 * strictly skipping M-UPGRADE staging [0x0BB000..0x0C0000) and BTIF/USRTRIM [0x0C0000..0x0C2000). */
#define S1_OTA_APP_LO           0x00004000u
#define S1_OTA_APP_END          0x0009D000u
#define S1_OTA_STAGE_LO         0x000A3000u
#define S1_OTA_STAGE_HI         0x000BB000u
#define S1_OTA_STAGE2_LO        0x000C2000u
#define S1_OTA_STAGE2_HI        0x000EB000u

#define S1_FLASH_JEDEC_OK(id)   ((id) == 0xEB6014u || (id) == 0x856014u || (id) == 0xB36014u)

#define FM1_FLASH_WRITE_REGIONS(X) \
    X(0x00004000u, 0x0009D000u) \
    X(0x0009D000u, 0x000C0000u) \
    X(0x000C2000u, 0x000EB000u)

/* Compile-time flash-safety guards against protected SMK-37 ranges */
#define S1_SMK_SAFE_VM(off, sz) \
    ((off) >= 0x0009D000u && ((off) + (sz)) <= 0x000BB000u)
#define S1_SMK_SAFE_USRFL(off, sz) \
    ((off) >= 0x000C2000u && ((off) + (sz)) <= 0x000EB000u)

_Static_assert(S1_OTA_APP_LO >= 0x00004000u && S1_OTA_APP_END <= 0x0009D000u, "SMK37 app bounds");
_Static_assert(S1_SMK_SAFE_VM(S1_WIFI_CFG_FLASH_OFF, 4096u), "SMK37 wifi cfg bounds");
_Static_assert(S1_SMK_SAFE_VM(S1_STORE_SEC0, 4096u), "SMK37 store sec0 bounds");
_Static_assert(S1_SMK_SAFE_VM(S1_STORE_SEC1, 4096u), "SMK37 store sec1 bounds");
_Static_assert(S1_SMK_SAFE_VM(S1_SCENE_SEC, 4096u), "SMK37 scene sec bounds");
_Static_assert(S1_SMK_SAFE_VM(S1_MIDI_STORE_SEC0, 4096u), "SMK37 midi sec0 bounds");
_Static_assert(S1_SMK_SAFE_VM(S1_MIDI_STORE_SEC1, 4096u), "SMK37 midi sec1 bounds");
_Static_assert(S1_SMK_SAFE_VM(S1_OTA_STAGE_LO, S1_OTA_STAGE_HI - S1_OTA_STAGE_LO), "SMK37 OTA stage1 bounds");
_Static_assert(S1_SMK_SAFE_USRFL(S1_OTA_STAGE2_LO, S1_OTA_STAGE2_HI - S1_OTA_STAGE2_LO), "SMK37 OTA stage2 bounds");
_Static_assert(OTA_AREA >= 0x000BB000u && (OTA_AREA + OTA_AREA_LEN) <= 0x000C0000u, "SMK37 OTA_AREA bounds");

/* ---- Board hardware capabilities & UI labels ---- */
#define S1_CAP_KEYS             37u
#define S1_CAP_PADS             16u
#define S1_CAP_FADERS           4u
#define S1_CAP_WHEELS           2u
#define S1_CAP_RGB              1u
#define S1_CAP_TRS_MIDI_OUT     1u
#define S1_KNOB_LABEL_BASE      5u

#endif /* S1_BOARD_CFG_H */
