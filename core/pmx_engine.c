/* PADMATRIX v2.0.0 - Top-level Audio Engine (Bar-Quantized Acid Ops, Undo, CHOP & MIDI) */
#include "pmx/engine.h"
#include <string.h>

#define PMX_NONE_U32 0xFFFFFFFFu

static void midi_tx_push(pmx_engine_t *eng, uint8_t b)
{
    uint8_t next = (uint8_t)((eng->midi_tx_w + 1u) & 31u);
    if (next != eng->midi_tx_r) {
        eng->midi_tx_buf[eng->midi_tx_w] = b;
        eng->midi_tx_w = next;
    }
}

void pmx_engine_push_undo(pmx_engine_t *eng)
{
    if (!eng) return;
    eng->undo_ring[eng->undo_head] = eng->live;
    eng->undo_head = (uint8_t)((eng->undo_head + 1u) % PMX_UNDO_MAX);
    if (eng->undo_count < PMX_UNDO_MAX) eng->undo_count++;
}

bool pmx_engine_pop_undo(pmx_engine_t *eng)
{
    if (!eng || eng->undo_count == 0u) return false;
    eng->undo_head = (uint8_t)((eng->undo_head + PMX_UNDO_MAX - 1u) % PMX_UNDO_MAX);
    eng->undo_count--;
    eng->live = eng->undo_ring[eng->undo_head];
    uint8_t len = pmx_track_length_steps(&eng->live);
    if (eng->step >= len) eng->step = 0u;
    pmx_engine_sync_hardware(eng);
    eng->dirty_gen++;
    return true;
}

uint32_t pmx_engine_step_len_for(const pmx_engine_t *eng, uint8_t s)
{
    float bpm = (float)pmx_clampi(eng->live.p[AP_BPM], 60, 200);
    float base = (float)eng->sr * 60.0f / (bpm * 4.0f); /* 16th-note step */
    float sw = (float)pmx_clampi(eng->live.p[AP_SWING], 50, 75) * 0.01f;
    float len = (s & 1u) ? base * 2.0f * (1.0f - sw) : base * 2.0f * sw;
    return (len < 16.0f) ? 16u : (uint32_t)len;
}

void pmx_engine_sync_hardware(pmx_engine_t *eng)
{
    if (!eng) return;
    pmx_303_set_speaker(&eng->voice, eng->bank.speaker_mode);
    pmx_fx_set_speaker(&eng->fx, eng->bank.speaker_mode);
    pmx_fx_set_tempo(&eng->fx, (float)pmx_clampi(eng->live.p[AP_BPM], 60, 200));
}

void pmx_engine_init(pmx_engine_t *eng, uint32_t sample_rate)
{
    if (!eng) return;
    memset(eng, 0, sizeof(*eng));
    pmx_dsp_tables_init();
    eng->sr = (sample_rate >= 8000u && sample_rate <= 96000u) ? sample_rate : 44118u;
    eng->rng = 0x303AC1D5u;
    eng->gate_off_at = PMX_NONE_U32;
    eng->chop_white = 255u;
    eng->chop_black = 255u;
    eng->arp_rate = 1u;
    eng->arp_dir  = 1;

    pmx_spsc_init(&eng->cmd_q);
    eng->bank.magic = PMX_MAGIC;
    eng->bank.speaker_mode = 0u; /* FM-1 internal speaker balanced psychoacoustic mode */
    eng->bank.midi_ch = 0u;
    pmx_track_init_default(&eng->live, &eng->rng);

    float sr = (float)eng->sr;
    pmx_303_init(&eng->voice, sr);
    pmx_fx_init(&eng->fx, sr);
    pmx_chop_init(&eng->chop, sr);
    eng->step_len = pmx_engine_step_len_for(eng, 0u);
    pmx_engine_sync_hardware(eng);
}

void pmx_engine_save_to_slot(pmx_engine_t *eng, uint8_t slot)
{
    if (!eng) return;
    slot %= PMX_SLOTS;
    eng->bank.slots[slot] = eng->live;
    eng->bank.slots[slot].used = 1u;
    eng->bank.active_slot = slot;
    eng->dirty_gen++;
}

void pmx_engine_load_from_slot(pmx_engine_t *eng, uint8_t slot)
{
    if (!eng) return;
    slot %= PMX_SLOTS;
    if (eng->bank.slots[slot].used) {
        pmx_engine_push_undo(eng);
        eng->live = eng->bank.slots[slot];
        eng->bank.active_slot = slot;
        uint8_t len = pmx_track_length_steps(&eng->live);
        if (eng->step >= len) eng->step = 0u;
        pmx_engine_sync_hardware(eng);
        eng->dirty_gen++;
    }
}

static void apply_track_op(pmx_engine_t *eng, uint8_t op, uint8_t arg, uint32_t seed)
{
    uint32_t rng = seed ? seed : (eng->rng ^ 0xA55A1234u);
    pmx_engine_push_undo(eng);
    switch (op) {
    case PMX_OP_GEN_FULL_PARAMS: pmx_gen_full(&eng->live, &rng); break;
    case PMX_OP_GEN_FULL_RAND:   pmx_gen_randomize_params(&eng->live, &rng); pmx_gen_full(&eng->live, &rng); break;
    case PMX_OP_GEN_RHYTHM:      pmx_gen_rhythm(&eng->live, &rng); break;
    case PMX_OP_GEN_INSPIRE: {
        const pmx_track_t *src = eng->has_user_seed ? &eng->user_seed : &eng->live;
        pmx_gen_inspire(&eng->live, src, &rng);
        break;
    }
    case PMX_OP_GEN_MELODY:      pmx_gen_melody(&eng->live, &rng); break;
    case PMX_OP_ALT_MELODY:      pmx_alter_melody(&eng->live, arg, &rng); break;
    case PMX_OP_ALT_RHYTHM:      pmx_alter_rhythm(&eng->live, arg, &rng); break;
    case PMX_OP_LOAD_SLOT:       pmx_engine_load_from_slot(eng, arg); break;
    default: break;
    }
    eng->rng = rng;
    pmx_engine_sync_hardware(eng);
    eng->dirty_gen++;
}

static void seq_start(pmx_engine_t *eng)
{
    eng->step = 0u;
    eng->sample_in_step = 0u;
    eng->fired = false;
    eng->gate_open = false;
    eng->gate_off_at = PMX_NONE_U32;
    eng->step_len = pmx_engine_step_len_for(eng, 0u);
    eng->playing = true;
}

static void seq_stop(pmx_engine_t *eng)
{
    if (eng->gate_open) pmx_303_note_off(&eng->voice);
    eng->gate_open = false;
    eng->playing = false;
    eng->gate_off_at = PMX_NONE_U32;
    eng->pending_op = PMX_OP_NONE;
}

static void fire_step(pmx_engine_t *eng)
{
    const uint8_t len = pmx_track_length_steps(&eng->live);
    const pmx_step_t *st = &eng->live.steps[eng->step];
    eng->step_len = pmx_engine_step_len_for(eng, eng->step);

    if (!(st->r_flags & PMX_RF_ON)) {
        if (eng->gate_open) {
            pmx_303_note_off(&eng->voice);
            eng->gate_open = false;
        }
        eng->gate_off_at = PMX_NONE_U32;
        return;
    }

    uint8_t midi = pmx_step_to_midi(&eng->live, st);
    eng->cur_midi = midi;
    bool acc = (st->r_flags & PMX_RF_ACCENT) != 0u;
    uint8_t prev = (uint8_t)((eng->step + len - 1u) % len);
    bool prev_slid = (eng->live.steps[prev].r_flags & PMX_RF_ON) && (eng->live.steps[prev].m_flags & PMX_MF_SLIDE);

    pmx_303_set_voicing(&eng->voice, (uint8_t)((st->m_flags >> 1) & 7u));
    if (st->r_flags & PMX_RF_TIE) {
        if (!eng->gate_open) pmx_303_note_on(&eng->voice, midi, acc, false);
    } else if (prev_slid && eng->gate_open) {
        pmx_303_note_on(&eng->voice, midi, acc, true);
    } else {
        pmx_303_note_on(&eng->voice, midi, acc, false);
    }
    eng->gate_open = true;

    uint8_t nxt = (uint8_t)((eng->step + 1u) % len);
    bool hold = (eng->live.steps[nxt].r_flags & PMX_RF_ON) &&
                ((eng->live.steps[nxt].r_flags & PMX_RF_TIE) || (st->m_flags & PMX_MF_SLIDE)) && len > 1u;
    if (hold || st->gate >= 100u) {
        eng->gate_off_at = PMX_NONE_U32;
    } else {
        uint32_t g = (eng->step_len * (uint32_t)pmx_clampi(st->gate, 20, 99)) / 100u;
        if (g < 4u) g = 4u;
        eng->gate_off_at = g;
    }
}

static void handle_midi_byte(pmx_engine_t *eng, uint8_t b)
{
    if (b >= 0xF8u) {
        if (b == 0xFAu) seq_start(eng);
        else if (b == 0xFCu) seq_stop(eng);
        else if (b == 0xFBu) eng->playing = true;
        return;
    }
    if (b & 0x80u) {
        if (b >= 0xF0u) { eng->midi_status = 0u; eng->midi_need = 0u; return; }
        eng->midi_status = b;
        uint8_t hi = (uint8_t)(b & 0xF0u);
        eng->midi_need = (hi == 0xC0u || hi == 0xD0u) ? 1u : 2u;
        return;
    }
    if (eng->midi_status == 0u || eng->midi_need == 0u) return;
    if (eng->midi_need == 2u) { eng->midi_d0 = b; eng->midi_need = 1u; return; }

    uint8_t ch = (uint8_t)(eng->midi_status & 0x0Fu);
    uint8_t hi = (uint8_t)(eng->midi_status & 0xF0u);
    eng->midi_need = (hi == 0xC0u || hi == 0xD0u) ? 1u : 2u;
    if (ch != eng->bank.midi_ch) return;

    if (hi == 0xB0u) {
        uint8_t cc = eng->midi_d0;
        int8_t val = (int8_t)((b * 100u) / 127u);
        if (cc == 74u)      eng->live.p[AP_CUTOFF] = val;
        else if (cc == 71u) eng->live.p[AP_RESO]   = val;
        else if (cc == 73u) eng->live.p[AP_ENVMOD] = val;
        else if (cc == 72u) eng->live.p[AP_DECAY]  = val;
    }
}

static void queue_or_apply(pmx_engine_t *eng, uint8_t op, uint8_t arg, uint32_t seed)
{
    if (eng->playing) {
        /* Apply seamlessly at bar wrap (or immediately on step 0) without cutting notes mid-step */
        eng->pending_op   = op;
        eng->pending_arg  = arg;
        eng->pending_seed = seed;
    } else {
        apply_track_op(eng, op, arg, seed);
    }
}


static void record_user_note(pmx_engine_t *eng, uint8_t step_idx, uint8_t midi, bool accent)
{
    uint8_t len = pmx_track_length_steps(&eng->live);
    step_idx %= len;
    if (eng->live.reserved != PMX_ORIGIN_USER) {
        pmx_engine_push_undo(eng);
        if (eng->rec_replace) {
            for (uint8_t s = 0u; s < PMX_STEPS; ++s) eng->live.steps[s].r_flags = 0u;
        }
    }
    pmx_step_t *st = &eng->live.steps[step_idx];
    st->r_flags = (uint8_t)(PMX_RF_ON | (accent ? PMX_RF_ACCENT : 0u));
    st->gate    = 80u;
    st->oct     = (int8_t)pmx_clampi((int)midi, 36, 84);
    st->degree  = 0;
    st->m_flags = PMX_MF_RAW_MIDI;
    eng->live.reserved = PMX_ORIGIN_USER;
    eng->user_seed     = eng->live;
    eng->has_user_seed = true;
    eng->dirty_gen++;
}

static void handle_live_key(pmx_engine_t *eng, uint8_t key_id, bool pressed)
{
    if (!eng || key_id >= 27u) return;
    uint8_t midi = (uint8_t)pmx_clampi(48 + (int)key_id + (int)eng->rec_oct * 12, 36, 84);
    if (pressed) {
        eng->cur_midi = midi;
        if (eng->play_mode == PMX_PMODE_LIVE) {
            pmx_303_note_on(&eng->voice, midi, false, false);
            if (eng->rec_arm && eng->playing) {
                uint8_t ts = eng->step;
                if (eng->sample_in_step > eng->step_len / 2u) ts = (uint8_t)((ts + 1u) % pmx_track_length_steps(&eng->live));
                record_user_note(eng, ts, midi, false);
            }
        } else if (eng->play_mode == PMX_PMODE_STEP) {
            pmx_303_note_on(&eng->voice, midi, false, false);
            record_user_note(eng, eng->step_cursor, midi, false);
            eng->step_cursor = (uint8_t)((eng->step_cursor + 1u) % pmx_track_length_steps(&eng->live));
        } else if ((eng->key_mask & ~(1u << key_id)) == 0u) {
            eng->arp_sample_acc = 0u; eng->arp_idx = 0u; eng->arp_dir = 1;
        }
    } else if (eng->play_mode == PMX_PMODE_LIVE || eng->play_mode == PMX_PMODE_STEP) {
        if (eng->key_mask == 0u) pmx_303_note_off(&eng->voice);
    }
}

static void tick_arpeggiator(pmx_engine_t *eng, uint32_t sub)
{
    if (eng->kbd_mode != PMX_KBD_PLAY || eng->play_mode < PMX_PMODE_ARP_UP || eng->key_mask == 0u) return;
    uint8_t notes[27], ncnt = 0u;
    for (uint8_t k = 0u; k < 27u; ++k) if (eng->key_mask & (1u << k)) notes[ncnt++] = k;
    if (ncnt == 0u) return;
    static const float k_div[4] = { 2.0f, 4.0f, 6.0f, 8.0f };
    float bpm = (float)pmx_clampi(eng->live.p[AP_BPM], 50, 200);
    uint32_t period = (uint32_t)((float)eng->sr * 60.0f / (bpm * k_div[eng->arp_rate & 3u]));
    if (period < 512u) period = 512u;
    if (eng->arp_sample_acc == 0u) {
        uint8_t pick = 0u;
        if (eng->play_mode == PMX_PMODE_ARP_UP) { pick = eng->arp_idx % ncnt; eng->arp_idx = (uint8_t)((eng->arp_idx + 1u) % ncnt); }
        else if (eng->play_mode == PMX_PMODE_ARP_DN) { pick = (uint8_t)((ncnt - 1u) - (eng->arp_idx % ncnt)); eng->arp_idx = (uint8_t)((eng->arp_idx + 1u) % ncnt); }
        else if (eng->play_mode == PMX_PMODE_ARP_UD) {
            if (eng->arp_idx >= ncnt) eng->arp_idx = (uint8_t)(ncnt - 1u);
            pick = eng->arp_idx;
            if (ncnt > 1u) {
                int nxt = (int)eng->arp_idx + (int)eng->arp_dir;
                if (nxt >= (int)ncnt) { nxt = (int)ncnt - 2; eng->arp_dir = -1; }
                else if (nxt < 0) { nxt = 1; eng->arp_dir = 1; }
                eng->arp_idx = (uint8_t)pmx_clampi(nxt, 0, (int)ncnt - 1);
            }
        } else pick = (uint8_t)pmx_rng_range(&eng->rng, ncnt);
        uint8_t midi = (uint8_t)pmx_clampi(48 + (int)notes[pick] + (int)eng->rec_oct * 12, 36, 84);
        eng->cur_midi = midi;
        pmx_303_note_on(&eng->voice, midi, (pick == 0u), false);
        if (eng->rec_arm && eng->playing) record_user_note(eng, eng->step, midi, (pick == 0u));
    }
    eng->arp_sample_acc += sub;
    if (eng->arp_sample_acc >= period) eng->arp_sample_acc = 0u;
}

static void drain_commands(pmx_engine_t *eng)
{
    pmx_msg_t msg;
    while (pmx_spsc_pop(&eng->cmd_q, &msg)) {
        switch (msg.type) {
        case PMX_CMD_PLAY:
            if (!eng->playing) { seq_start(eng); midi_tx_push(eng, 0xFAu); }
            break;
        case PMX_CMD_STOP:
            if (eng->playing) { seq_stop(eng); midi_tx_push(eng, 0xFCu); }
            break;
        case PMX_CMD_GEN_FULL:
            queue_or_apply(eng, msg.a ? PMX_OP_GEN_FULL_RAND : PMX_OP_GEN_FULL_PARAMS, 0u, (uint32_t)msg.i32);
            break;
        case PMX_CMD_GEN_RHYTHM:
            queue_or_apply(eng, PMX_OP_GEN_RHYTHM, 0u, (uint32_t)msg.i32);
            break;
        case PMX_CMD_GEN_INSPIRE:
            queue_or_apply(eng, PMX_OP_GEN_INSPIRE, 0u, (uint32_t)msg.i32);
            break;
        case PMX_CMD_LIVE_KEY:
            handle_live_key(eng, msg.a, msg.b != 0u);
            break;
        case PMX_CMD_CLEAR_USER:
            pmx_engine_push_undo(eng);
            for (uint8_t s = 0u; s < PMX_STEPS; ++s) eng->live.steps[s].r_flags = 0u;
            eng->live.reserved = PMX_ORIGIN_USER;
            eng->user_seed     = eng->live;
            eng->has_user_seed = true;
            eng->step_cursor   = 0u;
            eng->dirty_gen++;
            break;
        case PMX_CMD_GEN_MELODY:
            queue_or_apply(eng, PMX_OP_GEN_MELODY, 0u, (uint32_t)msg.i32);
            break;
        case PMX_CMD_ALTER_MELODY:
            queue_or_apply(eng, PMX_OP_ALT_MELODY, msg.a, (uint32_t)msg.i32);
            break;
        case PMX_CMD_ALTER_RHYTHM:
            queue_or_apply(eng, PMX_OP_ALT_RHYTHM, msg.a, (uint32_t)msg.i32);
            break;
        case PMX_CMD_UNDO:
            (void)pmx_engine_pop_undo(eng);
            break;
        case PMX_CMD_LOAD_SLOT:
            queue_or_apply(eng, PMX_OP_LOAD_SLOT, msg.a, 0u);
            break;
        case PMX_CMD_CHOP_KEYS:
            eng->key_mask   = (uint32_t)msg.i32;
            eng->chop_white = msg.a;
            eng->chop_black = msg.b;
            pmx_chop_set_keys(&eng->chop, eng->key_mask, eng->chop_white, eng->chop_black);
            break;
        case PMX_CMD_MIDI_BYTE:
            handle_midi_byte(eng, msg.a);
            break;
        case PMX_CMD_SET_SPEAKER:
            eng->bank.speaker_mode = msg.a ? 1u : 0u;
            pmx_engine_sync_hardware(eng);
            break;
        case PMX_CMD_PANIC:
            seq_stop(eng);
            pmx_303_all_off(&eng->voice);
            pmx_fx_reset(&eng->fx);
            pmx_chop_set_keys(&eng->chop, 0u, 255u, 255u);
            break;
        default:
            break;
        }
    }
}

void pmx_engine_process(pmx_engine_t *eng, float *out_lr, uint32_t frames)
{
    if (!eng || !out_lr || frames == 0u) return;
    drain_commands(eng);

    float bpm = (float)pmx_clampi(eng->live.p[AP_BPM], 60, 200);
    pmx_fx_set_tempo(&eng->fx, bpm);

    uint32_t done = 0u;
    while (done < frames) {
        uint32_t sub = frames - done;
        if (sub > PMX_MAX_BLOCK) sub = PMX_MAX_BLOCK;

        tick_arpeggiator(eng, sub);

        if (eng->playing) {
            if (!eng->fired && eng->sample_in_step == 0u) {
                fire_step(eng);
                eng->fired = true;
            }
            if (eng->gate_off_at != PMX_NONE_U32 && eng->sample_in_step >= eng->gate_off_at) {
                if (eng->gate_open) { pmx_303_note_off(&eng->voice); eng->gate_open = false; }
                eng->gate_off_at = PMX_NONE_U32;
            }
            uint32_t dist = (eng->step_len > eng->sample_in_step) ? (eng->step_len - eng->sample_in_step) : 1u;
            if (eng->gate_off_at != PMX_NONE_U32 && eng->gate_off_at > eng->sample_in_step) {
                uint32_t gd = eng->gate_off_at - eng->sample_in_step;
                if (gd < dist) dist = gd;
            }
            if (dist < sub) sub = dist ? dist : 1u;
        }

        pmx_pad_render_stereo(&eng->voice, &eng->live, eng->buf_l, eng->buf_r, sub);
        pmx_fx_pre_chop(&eng->fx, &eng->live, NULL, eng->buf_l, eng->buf_r, sub);
        pmx_chop_process(&eng->chop, eng->buf_l, eng->buf_r, sub, bpm);
        pmx_fx_post_chop(&eng->fx, &eng->live, eng->buf_l, eng->buf_r, &out_lr[done * 2u], sub);

        if (eng->playing) {
            eng->sample_in_step += sub;
            if (eng->sample_in_step >= eng->step_len) {
                eng->sample_in_step = 0u;
                eng->fired = false;
                eng->step++;
                uint8_t len = pmx_track_length_steps(&eng->live);
                /* Trigger pending generator/alterer at bar wrap (every 16 steps or pattern wrap) so changes feel snappy & tight! */
                bool bar_boundary = ((eng->step % 16u) == 0u) || (eng->step >= len);
                if (eng->step >= len) {
                    eng->step = 0u;
                    eng->wraps++;
                }
                if (bar_boundary && eng->pending_op != PMX_OP_NONE) {
                    uint8_t op = eng->pending_op;
                    uint8_t arg = eng->pending_arg;
                    uint32_t seed = eng->pending_seed;
                    eng->pending_op = PMX_OP_NONE;
                    apply_track_op(eng, op, arg, seed);
                }
                eng->step_len = pmx_engine_step_len_for(eng, eng->step);
            }
        }
        done += sub;
    }
}

bool pmx_engine_post_play(pmx_engine_t *eng, bool start)
{
    if (!eng) return false;
    pmx_msg_t m = { .type = (uint8_t)(start ? PMX_CMD_PLAY : PMX_CMD_STOP) };
    return pmx_spsc_push(&eng->cmd_q, &m);
}

bool pmx_engine_post_gen(pmx_engine_t *eng, uint8_t cmd_type, uint8_t arg, uint32_t seed)
{
    if (!eng) return false;
    pmx_msg_t m = { .type = cmd_type, .a = arg, .i32 = (int32_t)seed };
    return pmx_spsc_push(&eng->cmd_q, &m);
}

bool pmx_engine_post_undo(pmx_engine_t *eng)
{
    if (!eng) return false;
    pmx_msg_t m = { .type = PMX_CMD_UNDO };
    return pmx_spsc_push(&eng->cmd_q, &m);
}

bool pmx_engine_post_chop_keys(pmx_engine_t *eng, uint32_t key_mask, uint8_t white_idx, uint8_t black_idx)
{
    if (!eng) return false;
    pmx_msg_t m = { .type = PMX_CMD_CHOP_KEYS, .a = white_idx, .b = black_idx, .i32 = (int32_t)key_mask };
    return pmx_spsc_push(&eng->cmd_q, &m);
}

bool pmx_engine_post_load_slot(pmx_engine_t *eng, uint8_t slot)
{
    if (!eng) return false;
    pmx_msg_t m = { .type = PMX_CMD_LOAD_SLOT, .a = slot };
    return pmx_spsc_push(&eng->cmd_q, &m);
}

bool pmx_engine_post_midi_byte(pmx_engine_t *eng, uint8_t byte)
{
    if (!eng) return false;
    pmx_msg_t m = { .type = PMX_CMD_MIDI_BYTE, .a = byte };
    return pmx_spsc_push(&eng->cmd_q, &m);
}

bool pmx_engine_post_panic(pmx_engine_t *eng)
{
    if (!eng) return false;
    pmx_msg_t m = { .type = PMX_CMD_PANIC };
    return pmx_spsc_push(&eng->cmd_q, &m);
}

bool pmx_engine_post_speaker(pmx_engine_t *eng, uint8_t mode)
{
    if (!eng) return false;
    pmx_msg_t m = { .type = PMX_CMD_SET_SPEAKER, .a = mode };
    return pmx_spsc_push(&eng->cmd_q, &m);
}

size_t pmx_engine_pop_midi_tx(pmx_engine_t *eng, uint8_t *dst, size_t max_len)
{
    if (!eng || !dst || max_len == 0u) return 0u;
    size_t n = 0u;
    while (n < max_len && eng->midi_tx_r != eng->midi_tx_w) {
        dst[n++] = eng->midi_tx_buf[eng->midi_tx_r];
        eng->midi_tx_r = (uint8_t)((eng->midi_tx_r + 1u) & 31u);
    }
    return n;
}

bool pmx_engine_post_live_key(pmx_engine_t *eng, uint8_t key_id, bool pressed)
{
    if (!eng) return false;
    pmx_msg_t m = { .type = PMX_CMD_LIVE_KEY, .a = key_id, .b = pressed ? 1u : 0u };
    return pmx_spsc_push(&eng->cmd_q, &m);
}

bool pmx_engine_post_clear_user(pmx_engine_t *eng)
{
    if (!eng) return false;
    pmx_msg_t m = { .type = PMX_CMD_CLEAR_USER };
    return pmx_spsc_push(&eng->cmd_q, &m);
}
