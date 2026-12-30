/* PADMATRIX v2.0.0 FM-1 Main Entry Point (FM-1_751) */
#include "pmx_hal.h"
#include "pmx/engine.h"
#include "pmx/ui.h"
#include "pmx/storage.h"

extern void pmx_fm1_bsp_boot_init(void);
extern void pmx_fm1_start_irqs(void);
extern void pmx_fm1_show_audio_err(void);
extern void pmx_fm1_housekeeping(void);
extern void pmx_fm1_wait_tick(void);
extern bool pmx_fm1_midi_consume_panic(void);

static pmx_engine_t g_engine;
static pmx_ui_t     g_ui;

static void fm1_audio_cb(float *out_lr, uint32_t frames, void *user)
{
    pmx_engine_process((pmx_engine_t *)user, out_lr, frames);
}

static void update_leds(const pmx_ui_t *ui, const pmx_engine_t *eng)
{
    for (uint16_t b = 0u; b < PMX_BTN_COUNT; ++b) {
        pmx_hal_led_set_level(b, pmx_ui_btn_led(ui, eng, b));
    }
    for (uint16_t k = 0u; k < 27u; ++k) {
        pmx_hal_led_set_level((uint16_t)(14u + k), pmx_ui_key_led(ui, eng, k));
    }
}

int main(void)
{
    pmx_fm1_bsp_boot_init();

    uint32_t sr = pmx_hal_audio_sample_rate();
    pmx_engine_init(&g_engine, sr);

    pmx_storage_io_t sio = {
        .read       = pmx_hal_storage_read,
        .erase_slot = pmx_hal_storage_erase_slot,
        .write      = pmx_hal_storage_write,
        .slot_count = (uint32_t)pmx_hal_storage_slot_count()
    };
    if (pmx_storage_load(&sio, &g_engine.bank, NULL)) {
        g_engine.flash_ok = true;
        pmx_engine_load_from_slot(&g_engine, g_engine.bank.active_slot);
    }

    pmx_ui_init(&g_ui, pmx_hal_display_framebuffer());
    pmx_ui_render(&g_ui, &g_engine);
    if (g_ui.gfx.dirty) {
        pmx_hal_display_flush_rect(g_ui.gfx.dx0, g_ui.gfx.dy0,
                                   (uint16_t)(g_ui.gfx.dx1 - g_ui.gfx.dx0),
                                   (uint16_t)(g_ui.gfx.dy1 - g_ui.gfx.dy0));
        pmx_gfx_clear_dirty(&g_ui.gfx);
    }

    /* Audio init MUST run with global IRQs disabled and BEFORE fm1_guard_lock_top() */
    bool audio_ok = pmx_hal_audio_start(fm1_audio_cb, sr, 256u, &g_engine);
    pmx_fm1_start_irqs();
    if (!audio_ok) {
        pmx_fm1_show_audio_err();
        g_ui.needs_redraw = true;
    }

    uint32_t last_us = pmx_hal_time_us();
    uint32_t last_led_us = last_us;
    uint32_t last_draw_us = last_us;

    for (;;) {
        pmx_fm1_housekeeping();

        if (pmx_fm1_midi_consume_panic()) {
            (void)pmx_engine_post_panic(&g_engine);
        }
        {
            uint8_t mbuf[32];
            size_t nu = pmx_hal_midi_recv(PMX_MIDI_USB, mbuf, sizeof(mbuf));
            for (size_t i = 0u; i < nu; ++i) (void)pmx_engine_post_midi_byte(&g_engine, mbuf[i]);
            size_t nt = pmx_hal_midi_recv(PMX_MIDI_TRS, mbuf, sizeof(mbuf));
            for (size_t i = 0u; i < nt; ++i) (void)pmx_engine_post_midi_byte(&g_engine, mbuf[i]);
            size_t tx = pmx_engine_pop_midi_tx(&g_engine, mbuf, sizeof(mbuf));
            for (size_t i = 0u; i < tx; ++i) (void)pmx_hal_midi_send(PMX_MIDI_USB, &mbuf[i], 1u);
        }

        uint32_t now_us = pmx_hal_time_us();
        uint32_t dt_ms = (now_us - last_us) / 1000u;
        if (dt_ms >= 20u) {
            last_us = now_us;
            pmx_ui_service(&g_ui, &g_engine, dt_ms);
        }

        pmx_input_event_t evt;
        for (unsigned budget = 0u; budget < 24u && pmx_hal_input_poll(&evt); ++budget) {
            if (evt.type == PMX_EVT_KEY_DOWN)       pmx_ui_on_key(&g_ui, &g_engine, evt.code, true);
            else if (evt.type == PMX_EVT_KEY_UP)    pmx_ui_on_key(&g_ui, &g_engine, evt.code, false);
            else if (evt.type == PMX_EVT_BTN_DOWN)  pmx_ui_on_button(&g_ui, &g_engine, evt.code, true);
            else if (evt.type == PMX_EVT_BTN_UP)    pmx_ui_on_button(&g_ui, &g_engine, evt.code, false);
            else if (evt.type == PMX_EVT_ENC_DELTA) pmx_ui_on_encoder(&g_ui, &g_engine, evt.code, evt.value);
        }

        if (g_ui.flash_save_req) {
            g_ui.flash_save_req = false;
            pmx_storage_result_t res = pmx_storage_save(&sio, &g_engine.bank, true);
            if (res == PMX_STORE_OK) {
                g_engine.flash_ok = true;
                g_engine.flash_saves++;
                pmx_ui_toast(&g_ui, "FLASH A/B SAVED!");
            } else {
                pmx_ui_toast(&g_ui, "FLASH SAVE ERR");
            }
            g_ui.needs_redraw = true;
        }

        if (now_us - last_led_us >= 40000u) {
            last_led_us = now_us;
            update_leds(&g_ui, &g_engine);
        }

        /* Adaptive FPS: drop from 25 FPS (40 ms) to 12 FPS (85 ms) if audio CPU > 70% */
        uint32_t draw_period = (pmx_hal_cpu_load_pct() > 70u) ? 85000u : 40000u;
        if (now_us - last_draw_us < draw_period) {
            pmx_fm1_wait_tick();
            continue;
        }
        last_draw_us = now_us;
        pmx_ui_render(&g_ui, &g_engine);
        if (g_ui.gfx.dirty) {
            pmx_hal_display_flush_rect(g_ui.gfx.dx0, g_ui.gfx.dy0,
                                       (uint16_t)(g_ui.gfx.dx1 - g_ui.gfx.dx0),
                                       (uint16_t)(g_ui.gfx.dy1 - g_ui.gfx.dy0));
            pmx_gfx_clear_dirty(&g_ui.gfx);
        }
        pmx_fm1_wait_tick();
    }
    return 0;
}
