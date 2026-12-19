/* SPDX-License-Identifier: MPL-2.0
 * SUM-1 portable standard MIDI-In router & external clock sync engine.
 *
 * Routes incoming standard BLE-MIDI / USB-Device MIDI channel & realtime
 * messages cleanly alongside BBS SysEx without hardware dependencies:
 *  - MIDI Ch 16 (0-indexed 15): Mixer & Scene remote control + Vocoder play
 *  - MIDI Ch 1..15 (0-indexed 0..14): Channel-matched USB hub / TRS bridge,
 *    or polyphonic Vocoder fallback when no hub synth matches & Vocoder is active
 *  - Realtime (0xF8/0xFA/0xFB/0xFC): External BPM & transport sync when GLO
 *    MIDI CLK == S1_MCLK_EXT (with downstream forwarding to hub/TRS synths)
 */
#ifndef S1_MIDI_IN_H
#define S1_MIDI_IN_H

#include <stdint.h>
#include <stdbool.h>
#include "../mix/s1_mixer.h"
#include "../ui/s1_ui.h"

#ifdef __cplusplus
extern "C" {
#endif

#define S1_MIDI_IN_MIXER_CH 15u /* MIDI Channel 16 (0-indexed) */
#define S1_MIDI_IN_VOC_MAX  8u
#define S1_MIDI_IN_CLK_WIN  24u /* 1 beat = 24 PPQN ticks */

typedef struct {
    /* External MIDI Vocoder polyphony + sustain tracking */
    uint8_t  voc_held[S1_MIDI_IN_VOC_MAX];
    uint8_t  voc_sust[S1_MIDI_IN_VOC_MAX];
    uint8_t  voc_sustain;
    uint8_t  tap_prev;
    uint8_t  sel_target; /* CH 16 target: 0=Master, 1..4=Track 1..4 */

    /* External 24 PPQN MIDI clock BPM estimator */
    uint32_t clk_ts[S1_MIDI_IN_CLK_WIN];
    uint32_t clk_last_ms;
    uint8_t  clk_idx;
    uint8_t  clk_cnt;
    uint8_t  clk_tick24;
    uint8_t  clk_locked;
} s1_midi_in_t;

typedef struct {
    uint8_t  bridge_port_mask; /* bits 0..3 -> forward UMP to USB hub P1..P4 */
    uint8_t  bridge_trs;       /* 1 -> forward UMP to TRS MIDI Out */
    uint8_t  bridge_coalesce;  /* 1 -> coalesce matching CC / pitch bend */
    uint32_t bridge_ump;       /* cable-0 normalized UMP to forward */
    uint8_t  fwd_rt;           /* non-zero (0xF8/0xFA/0xFB/0xFC) in EXT SYNC mode */
    uint16_t bbs_dirty_mask;   /* bits 0..3 = CH1..4, bit 4 = Master snapshot dirty */
} s1_midi_in_out_t;

void s1_midi_in_init(s1_midi_in_t *mi);
void s1_midi_in_reset_clk(s1_midi_in_t *mi);
void s1_midi_in_clear_voc(s1_midi_in_t *mi, s1_ui_t *ui, s1_mixer_t *mix);

typedef struct {
    uint8_t status;   /* running channel status (0x80..0xEF), 0=none */
    uint8_t data[2];
    uint8_t need;     /* expected data bytes for current status (1 or 2) */
    uint8_t got;      /* collected data bytes so far */
    uint8_t in_sysex; /* 1 while skipping SysEx (0xF0..0xF7) */
} s1_midi_byte_parser_t;

bool s1_midi_in_parse_byte(s1_midi_byte_parser_t *p, uint8_t b, uint32_t *ump_out);

void s1_midi_in_process_ump(s1_midi_in_t *mi,
                            uint32_t ump,
                            s1_mixer_t *mix,
                            s1_ui_t *ui,
                            uint8_t hub_conn_mask,
                            uint8_t midi_clk_mode,
                            uint32_t now_ms,
                            s1_midi_in_out_t *out);

#ifdef __cplusplus
}
#endif

#endif /* S1_MIDI_IN_H */
