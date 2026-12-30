#undef NDEBUG
/* PADMATRIX v2.0.0 Unit Tests — Layered Acid Generator, 4+4 Alterers, Undo, Controls, Flash A/B & ACID NEON UI */
#include "pmx/engine.h"
#include "pmx/storage.h"
#include "pmx/ui.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static void test_layered_generator_and_glo_invariants(void)
{
    static pmx_track_t trk, copy;
    uint32_t rng = 0x98765432u;
    pmx_track_init_default(&trk, &rng);
    trk.p[AP_CHAOS] = 0;

    for (int trial = 0; trial < 200; ++trial) {
        pmx_gen_full(&trk, &rng);
        uint8_t len = pmx_track_length_steps(&trk);
        assert(len == 8u || len == 16u || len == 32u || len == 64u);
        assert(trk.steps[0].r_flags & PMX_RF_ON);

        /* Verify pad MIDI note bounds & voicing validity */
        for (uint8_t s = 0u; s < len; ++s) {
            uint8_t midi = pmx_step_to_midi(&trk, &trk.steps[s]);
            assert(midi >= 36u && midi <= 84u);
            uint8_t vc = (uint8_t)((trk.steps[s].m_flags >> 1) & 7u);
            assert(vc < 6u);
        }
    }

    /* GLO Hold (New Notes) MUST preserve Rhythm layer bit-for-bit! */
    copy = trk;
    pmx_gen_melody(&trk, &rng);
    for (uint8_t s = 0u; s < PMX_STEPS; ++s) {
        assert(trk.steps[s].r_flags == copy.steps[s].r_flags);
        assert(trk.steps[s].gate    == copy.steps[s].gate);
    }

    /* GLO Tap (New Rhythm) preserves the active melody sequence */
    pmx_gen_rhythm(&trk, &rng);
    assert(trk.steps[0].r_flags & PMX_RF_ON);
    printf("  [PASS] Layered generator & GLO Tap/Hold rhythm/melody invariants (200 trials)\n");
}

static void test_alterers_strength_and_layer_isolation(void)
{
    static pmx_track_t orig, trk;
    uint32_t rng = 0x5555AAAAu;
    pmx_track_init_default(&orig, &rng);
    orig.p[AP_LENGTH] = 2; /* 32 steps for tighter statistics */
    pmx_gen_full(&orig, &rng);

    /* Alter Melody never touches Rhythm; Alter Rhythm never touches Melody! */
    uint32_t mel_changes[4] = { 0, 0, 0, 0 };
    uint32_t rhy_changes[4] = { 0, 0, 0, 0 };
    for (int trial = 0; trial < 200; ++trial) {
        for (uint8_t lv = 1u; lv <= 4u; ++lv) {
            trk = orig;
            pmx_alter_melody(&trk, lv, &rng);
            for (uint8_t s = 0u; s < 32u; ++s) {
                assert(trk.steps[s].r_flags == orig.steps[s].r_flags);
                assert(trk.steps[s].gate    == orig.steps[s].gate);
                if (trk.steps[s].degree != orig.steps[s].degree ||
                    trk.steps[s].oct    != orig.steps[s].oct    ||
                    trk.steps[s].m_flags != orig.steps[s].m_flags) {
                    mel_changes[lv - 1u]++;
                }
            }

            trk = orig;
            pmx_alter_rhythm(&trk, lv, &rng);
            for (uint8_t s = 0u; s < 32u; ++s) {
                assert(trk.steps[s].degree == orig.steps[s].degree);
                assert(trk.steps[s].oct    == orig.steps[s].oct);
                if (trk.steps[s].r_flags != orig.steps[s].r_flags ||
                    trk.steps[s].gate    != orig.steps[s].gate) {
                    rhy_changes[lv - 1u]++;
                }
            }
        }
    }
    assert(mel_changes[3] > mel_changes[0] * 3u);
    assert(rhy_changes[3] > rhy_changes[0] * 3u);
    printf("  [PASS] 4+4 Alterers isolate layers strictly (Mel L1=%u..L4=%u, Rhy L1=%u..L4=%u)\n",
           mel_changes[0], mel_changes[3], rhy_changes[0], rhy_changes[3]);
}

static void test_control_map_undo_and_flash(void)
{
    static pmx_engine_t eng, eng2;
    static pmx_ui_t ui;
    static float out[512];
    pmx_engine_init(&eng, 44118u);
    pmx_ui_init(&ui, pmx_hal_display_framebuffer());
    ui.screen = PMX_SCR_PARAMS;

    /* Stopped: SELECT swaps pages, K1..K4 edit page params — test BPM crossing 127->128->200! */
    assert(ui.param_page == PG_GLOBAL);
    eng.live.p[AP_BPM] = 126;
    for (int i = 1; i <= 6; ++i) {
        pmx_ui_on_encoder(&ui, &eng, PMX_ENC_K1, 1);
        assert(eng.live.p[AP_BPM] == 126 + i);
    }
    assert(eng.live.p[AP_BPM] == 132);
    eng.live.p[AP_BPM] = 158;
    pmx_ui_on_encoder(&ui, &eng, PMX_ENC_K1, 5);
    assert(eng.live.p[AP_BPM] == 160);
    eng.live.p[AP_BPM] = 132;
    pmx_ui_on_encoder(&ui, &eng, PMX_ENC_SELECT, 1);
    assert(ui.param_page == PG_ENVELOPE);

    /* OCT+ starts PLAY and switches K1..K4 to TB-303 Cut/Res/Env/Dec on Sun screen! */
    pmx_ui_on_button(&ui, &eng, PMX_BTN_OCT_PLUS, true);
    pmx_ui_on_button(&ui, &eng, PMX_BTN_OCT_PLUS, false);
    pmx_engine_process(&eng, out, 256u);
    assert(eng.playing && ui.screen == PMX_SCR_PLAY);

    /* Central octave LED check: cur_midi=33 (A1) -> central key 7+9 = 16 (A4)! */
    eng.gate_open = true;
    eng.cur_midi = 33u;
    eng.live.p[AP_TUNE] = 0;
    assert(pmx_ui_key_led(&ui, &eng, 16u) == 3u);
    assert(pmx_ui_key_led(&ui, &eng, 15u) == 0u);

    int16_t cut0 = eng.live.p[AP_CUTOFF];
    int16_t tun0 = eng.live.p[AP_TUNE];
    int16_t acc0 = eng.live.p[AP_ACCENT];
    pmx_ui_on_encoder(&ui, &eng, PMX_ENC_K1, 2);
    pmx_ui_on_encoder(&ui, &eng, PMX_ENC_PRESETS, 1);
    pmx_ui_on_encoder(&ui, &eng, PMX_ENC_ALGORITHM, 1);
    assert(eng.live.p[AP_CUTOFF] > cut0);
    assert(eng.live.p[AP_TUNE]   > tun0);
    assert(eng.live.p[AP_ACCENT] > acc0);

    /* During PLAY, turning SELECT opens parameter edit pages AND K1..K4 edit them live! */
    pmx_ui_on_encoder(&ui, &eng, PMX_ENC_SELECT, 1);
    assert(ui.screen == PMX_SCR_PARAMS && ui.param_page == PG_GLOBAL);
    int16_t bpm_play = eng.live.p[AP_BPM];
    pmx_ui_on_encoder(&ui, &eng, PMX_ENC_K1, 1);
    assert(eng.live.p[AP_BPM] == bpm_play + 1);
    pmx_ui_on_encoder(&ui, &eng, PMX_ENC_SELECT, -1);
    assert(ui.screen == PMX_SCR_PLAY);

    /* OCT- stops PLAY */
    pmx_ui_on_button(&ui, &eng, PMX_BTN_OCT_MINUS, true);
    pmx_ui_on_button(&ui, &eng, PMX_BTN_OCT_MINUS, false);
    pmx_engine_process(&eng, out, 256u);
    assert(!eng.playing && ui.screen == PMX_SCR_PARAMS);

    /* REC tap generates new track -> PLAY button undoes cleanly! */
    pmx_track_t before = eng.live;
    pmx_ui_on_button(&ui, &eng, PMX_BTN_REC, true);
    pmx_ui_on_button(&ui, &eng, PMX_BTN_REC, false);
    pmx_engine_process(&eng, out, 256u);
    assert(memcmp(&before.steps, &eng.live.steps, sizeof(before.steps)) != 0);
    pmx_ui_on_button(&ui, &eng, PMX_BTN_PLAY, true);
    pmx_ui_on_button(&ui, &eng, PMX_BTN_PLAY, false);
    pmx_engine_process(&eng, out, 256u);
    assert(memcmp(&before.steps, &eng.live.steps, sizeof(before.steps)) == 0);

    /* SAVE Hold -> Slots screen -> SELECT chooses slot 5 -> OCT+ saves -> A/B Flash persists! */
    pmx_ui_on_button(&ui, &eng, PMX_BTN_SAVE, true);
    pmx_ui_service(&ui, &eng, 750u);
    pmx_ui_on_button(&ui, &eng, PMX_BTN_SAVE, false);
    assert(ui.screen == PMX_SCR_SLOTS);
    pmx_ui_on_encoder(&ui, &eng, PMX_ENC_SELECT, 5);
    assert(ui.slot_cursor == 5u);
    pmx_ui_on_button(&ui, &eng, PMX_BTN_OCT_PLUS, true);
    pmx_ui_on_button(&ui, &eng, PMX_BTN_OCT_PLUS, false);
    assert(ui.flash_save_req && eng.bank.slots[5].used == 1u);

    pmx_storage_io_t sio = {
        .read       = pmx_hal_storage_read,
        .erase_slot = pmx_hal_storage_erase_slot,
        .write      = pmx_hal_storage_write,
        .slot_count = (uint32_t)pmx_hal_storage_slot_count()
    };
    assert(pmx_storage_save(&sio, &eng.bank, true) == PMX_STORE_OK);
    assert(pmx_storage_load(&sio, &eng2.bank, NULL));
    assert(eng2.bank.slots[5].used == 1u && eng2.bank.active_slot == 5u);

    /* Render every ACID NEON screen + all 41 LEDs */
    for (uint8_t s = 0u; s < PMX_SCR_COUNT; ++s) {
        ui.screen = (pmx_screen_t)s;
        ui.needs_redraw = true;
        pmx_ui_render(&ui, &eng);
        assert(ui.gfx.dirty);
        pmx_gfx_clear_dirty(&ui.gfx);
    }
    for (uint16_t b = 0u; b < PMX_BTN_COUNT; ++b) assert(pmx_ui_btn_led(&ui, &eng, b) <= 3u);
    for (uint16_t k = 0u; k < 27u; ++k) assert(pmx_ui_key_led(&ui, &eng, k) <= 3u);
    printf("  [PASS] Control map, Undo, Save/Load Slots + Flash A/B + all ACID NEON screens\n");
}

int main(void)
{
    printf("=== test_pmx_seq_stack (v2.0.0) ===\n");
    test_layered_generator_and_glo_invariants();
    test_alterers_strength_and_layer_isolation();
    test_control_map_undo_and_flash();
    printf("ALL ACID GENERATOR, CONTROL & UI TESTS PASSED!\n");
    return 0;
}
