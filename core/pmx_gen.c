/* PADMATRIX v1.0.0 - Generative Long-Sustain Harmonic Pad & Chord Progression Engine */
#include "pmx/voice.h"
#include <string.h>

const pmx_param_info_t pmx_param_info[AP_COUNT] = {
    /* GLOBAL */
    [AP_BPM]        = { "BPM",    50, 160,  78 },
    [AP_SWING]      = { "SWING",  50,  75,  50 },
    [AP_LENGTH]     = { "LENGTH",  0,   3,   2 }, /* default 32 steps for evolving chords! */
    [AP_COMPLEXITY] = { "CMPLX",   0, 100,  58 },
    /* ENVELOPE (Lush Long Sustain / Release / Decay) */
    [AP_ENV_A]      = { "ATTACK",  0, 100,  46 },
    [AP_ENV_D]      = { "DECAY",   0, 100,  68 },
    [AP_ENV_S]      = { "SUSTN",   0, 100,  86 },
    [AP_ENV_R]      = { "RELSE",   0, 100,  74 },
    /* LAYERS (1..4 Simultaneous Layers + 4 Vector/Random LFOs) */
    [AP_WAVE]       = { "LAYERS",  1,   4,   3 },
    [AP_CONTOUR]    = { "TIMBRE",  0, 100,  48 },
    [AP_WARM]       = { "LFORAT",  0, 100,  30 },
    [AP_SATUR]      = { "DRIFT",   0, 100,  42 },
    /* PATTERN */
    [AP_DENSITY]    = { "DENSTY", 15, 100,  55 },
    [AP_RANGE]      = { "SPREAD",  1,   3,   2 },
    [AP_SLIDE]      = { "GLIDE",   0, 100,  38 },
    [AP_CHAOS]      = { "CHAOS",   0, 100,  24 },
    /* AUDIO */
    [AP_COMP]       = { "CHORUS",  0, 100,  52 },
    [AP_DIST]       = { "WARMTH",  0, 100,  24 },
    [AP_REVERB]     = { "REVERB",  0, 100,  68 },
    [AP_DELAY]      = { "DELAY",   0, 100,  34 },
    /* 6 LIVE PAD PERFORMANCE KNOBS */
    [AP_CUTOFF]     = { "CUTOFF",  0, 100,  46 },
    [AP_RESO]       = { "RESO",    0, 100,  28 },
    [AP_ENVMOD]     = { "MORPH",   0, 100,  50 },
    [AP_DECAY]      = { "LFO.D",   0, 100,  66 },
    [AP_TUNE]       = { "TUNE",  -12,  12,   0 },
    [AP_ACCENT]     = { "SHIMMR",  0, 100,  48 }
};

static const int8_t k_scales[PMX_SC_COUNT][7] = {
    { 0, 2, 4, 6, 7, 9, 11 }, /* Lydian (floating dream) */
    { 0, 2, 3, 5, 7, 9, 10 }, /* Dorian (warm cinematic) */
    { 0, 2, 3, 5, 7, 8, 10 }, /* Aeolian Minor */
    { 0, 2, 4, 5, 7, 9, 11 }, /* Major */
    { 0, 2, 3, 7, 8, 0,  7 }, /* Hirajoshi */
    { 0, 2, 5, 7, 10, 0, 5 }  /* Quartal / Yo */
};

static const char *const k_scale_names[PMX_SC_COUNT] = {
    "LYDIAN", "DORIAN", "MINOR", "MAJOR", "HIRAJO", "QUARTL"
};

/* 12 Curated Ambient/Cinematic 4-Chord Pad Progressions (scale degrees 0..6) */
static const int8_t k_pad_progs[12][4] = {
    { 0, 4, 1, 0 }, { 0, 5, 3, 4 }, { 0, 1, 4, 3 }, { 0, 6, 4, 0 },
    { 0, 3, 5, 4 }, { 0, 2, 5, 3 }, { 0, 0, 4, 3 }, { 0, 6, 5, 4 },
    { 5, 3, 0, 4 }, { 0, 4, 5, 2 }, { 0, 1, 0, 4 }, { 3, 4, 0, 5 }
};

const char *pmx_scale_name(uint8_t scale) { return k_scale_names[scale % PMX_SC_COUNT]; }

uint8_t pmx_track_length_steps(const pmx_track_t *t)
{
    static const uint8_t lens[4] = { 8u, 16u, 32u, 64u };
    return lens[(uint8_t)pmx_clampi(t->p[AP_LENGTH], 0, 3)];
}

uint8_t pmx_step_to_midi(const pmx_track_t *t, const pmx_step_t *st)
{
    uint8_t sc = t->scale % PMX_SC_COUNT;
    int deg = st->degree;
    int oct_wrap = 0;
    while (deg < 0)  { deg += 7; oct_wrap--; }
    while (deg >= 7) { deg -= 7; oct_wrap++; }
    int semi = (int)t->root + (int)k_scales[sc][deg] + 12 * ((int)st->oct + oct_wrap);
    return (uint8_t)pmx_clampi(semi, 42, 74);
}

static uint8_t pick_voicing(uint8_t cmplx, uint8_t chaos, uint32_t *rng)
{
    uint32_t r = pmx_rng_range(rng, 100u);
    if (cmplx < 30u) return (r < 55u) ? 0u : 1u; /* Open 5th / Sus2 */
    if (cmplx < 65u) return (uint8_t)(1u + (r % 3u)); /* Sus2 / Min7 / Maj7 */
    return (uint8_t)(2u + (r % (chaos > 50u ? 4u : 3u))); /* Min7 / Maj7 / Min9 / Quartal */
}

void pmx_gen_randomize_params(pmx_track_t *t, uint32_t *rng)
{
    t->p[AP_BPM]        = (int16_t)(58 + (int)pmx_rng_range(rng, 58u)); /* 58..115 BPM */
    t->p[AP_SWING]      = 50;
    t->p[AP_LENGTH]     = (int16_t)(1 + (int)pmx_rng_range(rng, 3u));  /* 16, 32, or 64 */
    t->p[AP_COMPLEXITY] = (int16_t)(25 + (int)pmx_rng_range(rng, 70u));
    t->p[AP_ENV_A]      = (int16_t)(24 + (int)pmx_rng_range(rng, 58u));
    t->p[AP_ENV_D]      = (int16_t)(40 + (int)pmx_rng_range(rng, 52u));
    t->p[AP_ENV_S]      = (int16_t)(65 + (int)pmx_rng_range(rng, 32u));
    t->p[AP_ENV_R]      = (int16_t)(52 + (int)pmx_rng_range(rng, 44u));
    t->p[AP_WAVE]       = (int16_t)(1 + (int)pmx_rng_range(rng, 4u));  /* 1..4 Layers! */
    t->p[AP_CONTOUR]    = (int16_t)(10 + (int)pmx_rng_range(rng, 85u));
    t->p[AP_WARM]       = (int16_t)(14 + (int)pmx_rng_range(rng, 58u));
    t->p[AP_SATUR]      = (int16_t)(15 + (int)pmx_rng_range(rng, 80u));
    t->p[AP_DENSITY]    = (int16_t)(30 + (int)pmx_rng_range(rng, 55u));
    t->p[AP_RANGE]      = (int16_t)(1 + (int)pmx_rng_range(rng, 3u));
    t->p[AP_SLIDE]      = (int16_t)(15 + (int)pmx_rng_range(rng, 65u));
    t->p[AP_CHAOS]      = (int16_t)(10 + (int)pmx_rng_range(rng, 55u));
    t->p[AP_COMP]       = (int16_t)(25 + (int)pmx_rng_range(rng, 55u));
    t->p[AP_DIST]       = (int16_t)(10 + (int)pmx_rng_range(rng, 40u));
    t->p[AP_REVERB]     = (int16_t)(48 + (int)pmx_rng_range(rng, 44u));
    t->p[AP_DELAY]      = (int16_t)(18 + (int)pmx_rng_range(rng, 45u));
    t->p[AP_CUTOFF]     = (int16_t)(32 + (int)pmx_rng_range(rng, 42u));
    t->p[AP_RESO]       = (int16_t)(15 + (int)pmx_rng_range(rng, 38u));
    t->p[AP_ENVMOD]     = (int16_t)(20 + (int)pmx_rng_range(rng, 65u));
    t->p[AP_DECAY]      = (int16_t)(40 + (int)pmx_rng_range(rng, 55u));
    t->p[AP_ACCENT]     = (int16_t)(25 + (int)pmx_rng_range(rng, 60u));
}

void pmx_gen_full(pmx_track_t *t, uint32_t *rng)
{
    static const uint8_t k_roots[6] = { 48u, 50u, 52u, 53u, 55u, 57u }; /* C3..A3 */
    t->root  = k_roots[pmx_rng_range(rng, 6u)];
    t->scale = (uint8_t)pmx_rng_range(rng, PMX_SC_COUNT);
    pmx_gen_rhythm(t, rng);
    pmx_gen_melody(t, rng);
    t->used = 1u;
}

/* Pad Rhythm = Long sustained chord holds (4..16 steps tied) + breathing swells! */
void pmx_gen_rhythm(pmx_track_t *t, uint32_t *rng)
{
    uint8_t dens = (uint8_t)pmx_clampi(t->p[AP_DENSITY], 15, 100);
    /* Chord change interval: lower density = longer 16-step drones; higher density = 4..8 step swells */
    uint8_t span = (dens < 40u) ? 16u : ((dens < 75u) ? 8u : 4u);

    for (uint8_t s = 0u; s < PMX_STEPS; ++s) {
        uint8_t pos = s % span;
        if (pos == 0u) {
            t->steps[s].r_flags = PMX_RF_ON | ((pmx_rng_range(rng, 100u) < 35u) ? PMX_RF_ACCENT : 0u);
            t->steps[s].gate    = 100u;
        } else if (pos < span - 1u) {
            /* Sustain smoothly across tied steps! (MUST include PMX_RF_ON so engine holds gate open) */
            t->steps[s].r_flags = (uint8_t)(PMX_RF_ON | PMX_RF_TIE);
            t->steps[s].gate    = 100u;
        } else {
            /* Optional brief breath before next chord swell (if density < 80%) */
            bool breathe = (dens < 80u) && (pmx_rng_range(rng, 100u) < 40u);
            t->steps[s].r_flags = breathe ? 0u : (uint8_t)(PMX_RF_ON | PMX_RF_TIE);
            t->steps[s].gate    = breathe ? 70u : 100u;
        }
    }
}

void pmx_gen_melody(pmx_track_t *t, uint32_t *rng)
{
    uint8_t cmplx = (uint8_t)pmx_clampi(t->p[AP_COMPLEXITY], 0, 100);
    uint8_t chaos = (uint8_t)pmx_clampi(t->p[AP_CHAOS], 0, 100);
    uint8_t slide = (uint8_t)pmx_clampi(t->p[AP_SLIDE], 0, 100);
    uint8_t range = (uint8_t)pmx_clampi(t->p[AP_RANGE], 1, 3);
    const int8_t *prog = k_pad_progs[pmx_rng_range(rng, 12u)];

    for (uint8_t s = 0u; s < PMX_STEPS; ++s) {
        uint8_t bar = (uint8_t)((s / 8u) & 3u);
        int8_t deg  = prog[bar];
        if (chaos > 40u && pmx_rng_range(rng, 100u) < (uint32_t)(chaos / 3u)) {
            deg = (int8_t)((deg + 2) % 7);
        }
        int8_t oct = (range >= 3u && (bar & 1u) && pmx_rng_range(rng, 100u) < 35u) ? 1 : 0;
        uint8_t vc = pick_voicing(cmplx, chaos, rng);
        uint8_t mf = (uint8_t)((vc << 1) | ((pmx_rng_range(rng, 100u) < slide) ? PMX_MF_SLIDE : 0u));

        t->steps[s].degree  = deg;
        t->steps[s].oct     = oct;
        t->steps[s].m_flags = mf;
    }
}

void pmx_alter_melody(pmx_track_t *t, uint8_t level_1_4, uint32_t *rng)
{
    static const uint8_t k_prob[4] = { 20u, 40u, 65u, 90u };
    uint8_t prob = k_prob[(level_1_4 > 0u ? level_1_4 - 1u : 0u) & 3u];
    uint8_t cmplx = (uint8_t)pmx_clampi(t->p[AP_COMPLEXITY], 0, 100);
    uint8_t chaos = (uint8_t)pmx_clampi(t->p[AP_CHAOS], 0, 100);

    for (uint8_t s = 0u; s < PMX_STEPS; ++s) {
        if (!(t->steps[s].r_flags & PMX_RF_ON)) continue;
        if (pmx_rng_range(rng, 100u) >= prob) continue;
        int8_t delta = (pmx_rng_range(rng, 2u) ? 1 : -1) * (int8_t)(level_1_4 >= 3u ? 2 : 1);
        t->steps[s].degree = (int8_t)((t->steps[s].degree + delta + 7) % 7);
        uint8_t vc = pick_voicing(cmplx, chaos, rng);
        t->steps[s].m_flags = (uint8_t)((vc << 1) | (t->steps[s].m_flags & PMX_MF_SLIDE));
    }
}

void pmx_alter_rhythm(pmx_track_t *t, uint8_t level_1_4, uint32_t *rng)
{
    static const uint8_t k_prob[4] = { 18u, 36u, 58u, 82u };
    uint8_t prob = k_prob[(level_1_4 > 0u ? level_1_4 - 1u : 0u) & 3u];

    for (uint8_t s = 4u; s < PMX_STEPS; s += 4u) {
        if (pmx_rng_range(rng, 100u) >= prob) continue;
        uint32_t r = pmx_rng_range(rng, 100u);
        if (r < 45u) {
            t->steps[s].r_flags = PMX_RF_ON | ((r < 20u) ? PMX_RF_ACCENT : 0u);
            t->steps[s].gate    = 100u;
        } else if (r < 80u) {
            t->steps[s].r_flags = (uint8_t)(PMX_RF_ON | PMX_RF_TIE);
            t->steps[s].gate    = 100u;
        } else {
            t->steps[s].r_flags = 0u; /* Breathing rest */
            t->steps[s].gate    = 80u;
        }
    }
}

void pmx_track_init_default(pmx_track_t *t, uint32_t *rng)
{
    memset(t, 0, sizeof(*t));
    for (int i = 0; i < AP_COUNT; ++i) t->p[i] = pmx_param_info[i].def;
    t->root  = 52u; /* E3 Lydian */
    t->scale = PMX_SC_LYDIAN;
    pmx_gen_full(t, rng);
}
