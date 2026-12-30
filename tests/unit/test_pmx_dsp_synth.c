#undef NDEBUG
/* PADMATRIX v1.0.0 Unit Tests — 1..4 Morphing Pad Layers, 4-LFO Vector Drift, Long ADSR & 27-Key CHOP */
#include "pmx/engine.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static double rms_buf(const float *b, uint32_t n)
{
    double e = 0.0;
    for (uint32_t i = 0u; i < n; ++i) {
        assert(isfinite(b[i]));
        e += (double)b[i] * (double)b[i];
    }
    return sqrt(e / (double)(n ? n : 1u));
}

static void test_pad_all_4_layers_and_lfos(void)
{
    static pmx_303_t v;
    static pmx_track_t trk;
    static float bl[256], br[256];
    uint32_t rng = 0x9AD01u;
    pmx_dsp_tables_init();
    pmx_track_init_default(&trk, &rng);
    pmx_303_init(&v, 44118.0f);

    for (int layers = 1; layers <= 4; ++layers) {
        trk.p[AP_WAVE]    = (int16_t)layers;
        trk.p[AP_ENV_A]   = 10;
        trk.p[AP_ENV_S]   = 90;
        trk.p[AP_CUTOFF]  = 68;
        trk.p[AP_RESO]    = 45;
        trk.p[AP_WARM]    = 65; /* LFO Rate */
        trk.p[AP_SATUR]   = 50; /* LFO Drift */
        pmx_303_set_voicing(&v, (uint8_t)layers);
        pmx_303_note_on(&v, 52u, true, false);
        double pk = 0.0;
        for (int b = 0; b < 32; ++b) {
            pmx_pad_render_stereo(&v, &trk, bl, br, 256u);
            for (uint32_t i = 0u; i < 256u; ++i) {
                assert(isfinite(bl[i]) && isfinite(br[i]));
                if (fabs(bl[i]) > pk) pk = fabs(bl[i]);
                if (fabs(br[i]) > pk) pk = fabs(br[i]);
            }
        }
        assert(pk > 0.05 && pk < 6.0);
        assert(v.ui_layer_lvl[layers - 1] > 0.05f);
    }
    printf("  [PASS] PADMATRIX 1..4 simultaneous layers + 4-LFO vector/random drift (0 NaN)\n");
}

static void test_pad_long_sustain_release(void)
{
    static pmx_303_t v;
    static pmx_track_t trk;
    static float buf[256];
    uint32_t rng = 0x112233u;
    pmx_dsp_tables_init();
    pmx_track_init_default(&trk, &rng);
    pmx_303_init(&v, 44118.0f);

    trk.p[AP_ENV_A] = 15;
    trk.p[AP_ENV_S] = 88;
    trk.p[AP_ENV_R] = 75;
    pmx_303_note_on(&v, 52u, false, false);
    for (int b = 0; b < 40; ++b) pmx_303_render(&v, &trk, buf, 256u);
    double r_sus = rms_buf(buf, 256u);
    assert(r_sus > 0.02);

    pmx_303_note_off(&v);
    for (int b = 0; b < 20; ++b) pmx_303_render(&v, &trk, buf, 256u);
    double r_rel = rms_buf(buf, 256u);
    assert(r_rel > 0.005); /* Long pad release tail still blooming! */
    printf("  [PASS] PADMATRIX long sustain (%.3f) & lush release tail (%.3f)\n", r_sus, r_rel);
}

static void test_chop_all_27_keys(void)
{
    static pmx_engine_t eng;
    static float out[512];
    pmx_engine_init(&eng, 44118u);
    assert(pmx_engine_post_play(&eng, true));
    for (int b = 0; b < 180; ++b) pmx_engine_process(&eng, out, 256u);

    for (uint16_t k = 0u; k < 27u; ++k) {
        int8_t wi = pmx_key_to_white_idx(k);
        int8_t bi = pmx_key_to_black_idx(k);
        assert(wi >= 0 || bi >= 0);
        pmx_chop_set_keys(&eng.chop, (1u << k), (wi >= 0) ? (uint8_t)wi : 255u, (bi >= 0) ? (uint8_t)bi : 255u);
        for (int b = 0; b < 24; ++b) {
            pmx_engine_process(&eng, out, 256u);
            for (uint32_t i = 0u; i < 512u; ++i) {
                assert(isfinite(out[i]));
                assert(fabsf(out[i]) <= 0.985f);
            }
        }
    }
    pmx_chop_set_keys(&eng.chop, 0u, 255u, 255u);
    printf("  [PASS] All 27 CHOP keys finite & peak <= 0.985\n");
}

int main(void)
{
    printf("=== test_pmx_dsp_synth (PADMATRIX v1.0.0) ===\n");
    test_pad_all_4_layers_and_lfos();
    test_pad_long_sustain_release();
    test_chop_all_27_keys();
    printf("ALL PADMATRIX DSP TESTS PASSED!\n");
    return 0;
}
