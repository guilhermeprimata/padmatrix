/* PADMATRIX v2.0.0 - Top-level Acid Line Generator Engine (TB-303 + Sequencer + CHOP + FX + Undo) */
#ifndef PMX_ENGINE_H
#define PMX_ENGINE_H

#include "pmx/types.h"
#include "pmx/spsc.h"
#include "pmx/voice.h"
#include "pmx/fx.h"
#include "pmx/chop.h"

typedef enum {
    PMX_CMD_NONE = 0,
    PMX_CMD_PLAY,
    PMX_CMD_STOP,
    PMX_CMD_GEN_FULL,
    PMX_CMD_GEN_RHYTHM,
    PMX_CMD_GEN_MELODY,
    PMX_CMD_GEN_INSPIRE,
    PMX_CMD_LIVE_KEY,
    PMX_CMD_CLEAR_USER,
    PMX_CMD_ALTER_MELODY,
    PMX_CMD_ALTER_RHYTHM,
    PMX_CMD_UNDO,
    PMX_CMD_CHOP_KEYS,
    PMX_CMD_LOAD_SLOT,
    PMX_CMD_MIDI_BYTE,
    PMX_CMD_PANIC,
    PMX_CMD_SET_SPEAKER
} pmx_cmd_type_t;

typedef enum {
    PMX_OP_NONE = 0,
    PMX_OP_GEN_FULL_PARAMS,
    PMX_OP_GEN_FULL_RAND,
    PMX_OP_GEN_RHYTHM,
    PMX_OP_GEN_MELODY,
    PMX_OP_GEN_INSPIRE,
    PMX_OP_ALT_MELODY,
    PMX_OP_ALT_RHYTHM,
    PMX_OP_LOAD_SLOT
} pmx_pending_op_t;

typedef struct {
    uint32_t     sr;
    uint32_t     rng;
    uint32_t     dirty_gen;
    bool         flash_ok;
    uint32_t     flash_saves;

    pmx_track_t  live;                  /* Active playing/editing track (double-buffered from UI ops) */
    pmx_track_t  user_seed;
    bool         has_user_seed;
    uint8_t      kbd_mode;
    uint8_t      play_mode;
    uint8_t      arp_rate;
    int8_t       rec_oct;
    bool         rec_arm;
    bool         rec_replace;
    uint8_t      step_cursor;
    uint32_t     arp_sample_acc;
    uint8_t      arp_idx;
    int8_t       arp_dir;
    pmx_save_t   bank;                  /* 32 savable slots + global device settings */

    /* 8-level Undo ring buffer */
    pmx_track_t  undo_ring[PMX_UNDO_MAX];
    uint8_t      undo_head;
    uint8_t      undo_count;

    /* Sequencer transport & bar-quantized pending op */
    bool         playing;
    uint8_t      step;
    uint32_t     sample_in_step;
    uint32_t     step_len;
    uint32_t     gate_off_at;
    bool         fired;
    bool         gate_open;
    uint8_t      cur_midi;              /* Currently active MIDI note (for central-octave key LEDs) */
    uint32_t     wraps;

    uint8_t      pending_op;
    uint8_t      pending_arg;
    uint32_t     pending_seed;

    /* Audio engines */
    pmx_303_t    voice;
    pmx_fx_t     fx;
    pmx_chop_t   chop;
    pmx_spsc_t   cmd_q;

    /* Live CHOP key state mirrored for UI/LEDs */
    uint32_t     key_mask;
    uint8_t      chop_white;
    uint8_t      chop_black;

    /* MIDI I/O */
    uint8_t      midi_status;
    uint8_t      midi_d0;
    uint8_t      midi_need;
    uint8_t      midi_tx_buf[32];
    uint8_t      midi_tx_r;
    uint8_t      midi_tx_w;

    float        mono_buf[PMX_MAX_BLOCK];
    float        buf_l[PMX_MAX_BLOCK];
    float        buf_r[PMX_MAX_BLOCK];
} pmx_engine_t;

void   pmx_engine_init(pmx_engine_t *eng, uint32_t sample_rate);
void   pmx_engine_sync_hardware(pmx_engine_t *eng);
void   pmx_engine_process(pmx_engine_t *eng, float *out_lr, uint32_t frames);

/* Command posting (UI -> Audio ISR) */
bool   pmx_engine_post_play(pmx_engine_t *eng, bool start);
bool   pmx_engine_post_gen(pmx_engine_t *eng, uint8_t cmd_type, uint8_t arg, uint32_t seed);
bool   pmx_engine_post_undo(pmx_engine_t *eng);
bool   pmx_engine_post_live_key(pmx_engine_t *eng, uint8_t key_id, bool pressed);
bool   pmx_engine_post_clear_user(pmx_engine_t *eng);
bool   pmx_engine_post_chop_keys(pmx_engine_t *eng, uint32_t key_mask, uint8_t white_idx, uint8_t black_idx);
bool   pmx_engine_post_load_slot(pmx_engine_t *eng, uint8_t slot);
bool   pmx_engine_post_midi_byte(pmx_engine_t *eng, uint8_t byte);
bool   pmx_engine_post_panic(pmx_engine_t *eng);
bool   pmx_engine_post_speaker(pmx_engine_t *eng, uint8_t mode);
size_t pmx_engine_pop_midi_tx(pmx_engine_t *eng, uint8_t *dst, size_t max_len);

/* Synchronous helpers for unit tests & UI direct ops */
void   pmx_engine_push_undo(pmx_engine_t *eng);
bool   pmx_engine_pop_undo(pmx_engine_t *eng);
void   pmx_engine_save_to_slot(pmx_engine_t *eng, uint8_t slot);
void   pmx_engine_load_from_slot(pmx_engine_t *eng, uint8_t slot);
uint32_t pmx_engine_step_len_for(const pmx_engine_t *eng, uint8_t s);

#endif
