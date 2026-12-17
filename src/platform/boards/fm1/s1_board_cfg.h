/* SPDX-License-Identifier: MPL-2.0
 * SUM-1 board configuration for M-VAVE FM-1 (AC7911B / WL82). */
#ifndef S1_BOARD_CFG_H
#define S1_BOARD_CFG_H

#define S1_BOARD_FM1            1
#define S1_BOARD_SMK37          0
#define S1_BOARD_ID             0u

#define S1_BOARD_NAME           "FM-1"
#define FELUCCA_USB_PRODUCT     "SUM-1 FM-1"
#ifndef FELUCCA_ID
#define FELUCCA_ID              "FM-1_8915"
#endif

/* ---- Flash map & M-UPGRADE OTA ---- */
#define FL_APP_END              0x00093000u
#define OTA_AREA                0x000E0000u
#define OTA_AREA_LEN            0x5000u
#define OTA_REC_NAME            "ota-FM-1_015"

#define S1_WIFI_CFG_FLASH_OFF   0x00097000u
#define S1_STORE_SEC0           0x000FD000u
#define S1_STORE_SEC1           0x000FE000u
#define S1_SCENE_SEC            0x000FC000u
#define S1_MIDI_STORE_SEC0      0x000E5000u
#define S1_MIDI_STORE_SEC1      0x000E6000u

#define S1_OTA_APP_LO           0x00004000u
#define S1_OTA_APP_END          0x00093000u
#define S1_OTA_STAGE_LO         0x0009A000u
#define S1_OTA_STAGE_HI         0x000E0000u
#define S1_OTA_STAGE2_LO        0u
#define S1_OTA_STAGE2_HI        0u

#define S1_FLASH_JEDEC_OK(id)   ((id) == 0x856014u || (id) == 0xB36014u)

/* Allow RAM-staged Wi-Fi OTA to write [0x4000, FL_APP_END) while keeping [0, 0x4000)
 * (SPL / UBOOT boot head) permanently write-protected. */
#define FM1_FLASH_WRITE_REGIONS(X) \
    X(0x00004000u, FL_APP_END) \
    X(FL_DATA_LO, FL_DATA_HI) X(FL_GLOB_LO, FL_GLOB_HI) \
    X(FL_AUTO_LO, FL_AUTO_HI) X(FL_XDATA0_LO, FL_XDATA0_HI) \
    X(FL_XDATA1_LO, FL_XDATA1_HI) X(FL_OTA_LO, FL_OTA_HI)

/* ---- Board hardware capabilities & UI labels ---- */
#define S1_CAP_KEYS             27u
#define S1_CAP_PADS             0u
#define S1_CAP_FADERS           0u
#define S1_CAP_WHEELS           0u
#define S1_CAP_RGB              0u
#define S1_CAP_TRS_MIDI_OUT     0u
#define S1_KNOB_LABEL_BASE      1u

#endif /* S1_BOARD_CFG_H */
