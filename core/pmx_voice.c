/* PADMATRIX v1.0.0 - 1-to-4 Layer Morphing Atmospheric Pad Synth Engine
 * 4 Distinct Simultaneous Synth Layers modulated by 4 Independent Cyclic + Random-Walk LFOs:
 *   Layer 0: Warm Analog Super-Saw / PWM Ensemble
 *   Layer 1: Crystal DX7-Style 2-Op FM Glass Pad
 *   Layer 2: 8-Frame Bandlimited Formant / Choir / String Wavetable Morph
 *   Layer 3: Octave Shimmer & Velvet Air Texture
 * Strict float DSP, zero heap allocation, zero mul64+ld16 hazard, smooth long ADSR up to 8s. */
#include "pmx/voice.h"
#include <string.h>

float pmx_sin_tab[256];
static bool g_dsp_tab_ready = false;

void pmx_dsp_tables_init(void)
{
    if (g_dsp_tab_ready) return;
    for (int i = 0; i < 256; ++i) {
        pmx_sin_tab[i] = sinf(PMX_TWO_PI * (float)i * (1.0f / 256.0f));
    }
    g_dsp_tab_ready = true;
}

/* 8-frame x 32-sample smooth harmonic/choral/string wavetable (computed from pure Fourier partials) */
static float g_wt[8][32];
static bool  g_wt_ready = false;

static void init_pad_wavetables(void)
{
    if (g_wt_ready) return;
    /* Harmonic weights for 8 evocative pad timbres: Warm Organ, Glass, Vowel Oo, Vowel Ah, Strings, Bell, Hollow, Choir */
    static const float w[8][6] = {
        { 1.00f, 0.45f, 0.20f, 0.10f, 0.05f, 0.02f }, /* 0: Warm Organ */
        { 0.90f, 0.15f, 0.55f, 0.08f, 0.30f, 0.18f }, /* 1: Glass */
        { 1.00f, 0.65f, 0.18f, 0.05f, 0.02f, 0.01f }, /* 2: Choir Oo */
        { 0.85f, 0.55f, 0.62f, 0.38f, 0.12f, 0.06f }, /* 3: Choir Ah */
        { 0.80f, 0.60f, 0.45f, 0.34f, 0.24f, 0.18f }, /* 4: Lush Strings */
        { 0.75f, 0.10f, 0.40f, 0.52f, 0.12f, 0.35f }, /* 5: Crystal Bell */
        { 0.95f, 0.04f, 0.52f, 0.02f, 0.26f, 0.02f }, /* 6: Hollow Flute */
        { 0.90f, 0.40f, 0.50f, 0.25f, 0.35f, 0.14f }  /* 7: Ethereal Choir */
    };
    for (int f = 0; f < 8; ++f) {
        float peak = 0.01f;
        for (int i = 0; i < 32; ++i) {
            float ph = (float)i * (1.0f / 32.0f);
            float s = 0.0f;
            for (int h = 0; h < 6; ++h) {
                float p = ph * (float)(h + 1);
                p -= (float)(int)p;
                s += w[f][h] * pmx_sin_phase(p);
            }
            g_wt[f][i] = s;
            float a = pmx_absf(s);
            if (a > peak) peak = a;
        }
        float inv = 1.0f / peak;
        for (int i = 0; i < 32; ++i) g_wt[f][i] *= inv;
    }
    g_wt_ready = true;
}

static inline float pad_decay_coef(float tau_s, float inv_sr)
{
    if (tau_s < 0.001f) tau_s = 0.001f;
    return pmx_exp2((-1.44269504f * inv_sr) / tau_s);
}

static inline float read_wt(float ph, float frame_pos)
{
    float fp = pmx_clampf(frame_pos, 0.0f, 6.999f);
    int f0 = (int)fp;
    int f1 = f0 + 1;
    float ff = fp - (float)f0;

    float pos = ph * 32.0f;
    int i0 = (int)pos & 31;
    int i1 = (i0 + 1) & 31;
    float fr = pos - (float)(int)pos;

    float s0 = g_wt[f0][i0] + (g_wt[f0][i1] - g_wt[f0][i0]) * fr;
    float s1 = g_wt[f1][i0] + (g_wt[f1][i1] - g_wt[f1][i0]) * fr;
    return s0 + (s1 - s0) * ff;
}

/* Open, lush chord voicings (intervals in semitones from chord root) */
static const int8_t k_voicing_iv[6][PMX_CHORD_NOTES] = {
    { 0, 7, 14 }, /* 0: Open 5th + 9th (cinematic ambient) */
    { 0, 2,  7 }, /* 1: Sus2 floating */
    { 0, 3, 10 }, /* 2: Minor 7th */
    { 0, 4, 11 }, /* 3: Major 7th (Lydian dream) */
    { 0, 7, 15 }, /* 4: Wide Min9 spread */
    { 0, 5, 10 }  /* 5: Quartal modern pad */
};

static inline float step_lfo_rnd(uint32_t *rng)
{
    return pmx_rng_f(rng);
}

void pmx_303_init(pmx_303_t *v, float sr)
{
    memset(v, 0, sizeof(*v));
    init_pad_wavetables();
    v->sr = (sr >= 8000.0f) ? sr : 44118.0f;
    v->inv_sr = 1.0f / v->sr;
    v->lfo_rng = 0x9AD7F013u;

    for (uint8_t n = 0u; n < PMX_CHORD_NOTES; ++n) {
        v->pitch_cur[n] = 52.0f + (float)k_voicing_iv[3][n];
        v->pitch_tgt[n] = v->pitch_cur[n];
        v->ph_l1a[n] = (float)n * 0.17f;
        v->ph_l1b[n] = (float)n * 0.31f + 0.11f;
        v->ph_l2c[n] = (float)n * 0.23f;
        v->ph_l3[n]  = (float)n * 0.13f;
    }
    for (uint8_t l = 0u; l < PMX_NUM_LAYERS; ++l) {
        v->lfo_ph[l] = (float)l * 0.25f; /* Quadrature-spaced slow LFOs */
        v->lfo_rnd_cur[l] = 0.5f;
        v->lfo_rnd_tgt[l] = step_lfo_rnd(&v->lfo_rng);
        v->lfo_out[l] = 0.5f;
        v->ui_layer_lvl[l] = 0.5f;
    }

    v->sm_cut = 44.0f; v->sm_res = 26.0f; v->sm_morph = 50.0f;
    v->sm_lfo_d = 64.0f; v->sm_shimmer = 45.0f; v->sm_timbre = 48.0f;
    v->sm_rate = 32.0f; v->sm_drift = 40.0f; v->sm_tune = 0.0f;
    v->cur_voicing = 3u;
    pmx_svf_reset(&v->svf_l);  pmx_svf_reset(&v->svf_r);
    pmx_svf_reset(&v->svf_l2); pmx_svf_reset(&v->svf_r2);
}

void pmx_303_set_speaker(pmx_303_t *v, uint8_t mode)
{
    v->speaker_mode = mode ? 1u : 0u;
}

void pmx_303_set_voicing(pmx_303_t *v, uint8_t voicing)
{
    v->cur_voicing = voicing % 6u;
}

void pmx_303_note_on(pmx_303_t *v, uint8_t midi_note, bool accent, bool slide)
{
    uint8_t vc = v->cur_voicing % 6u;
    for (uint8_t n = 0u; n < PMX_CHORD_NOTES; ++n) {
        float tgt = (float)midi_note + (float)k_voicing_iv[vc][n];
        while (tgt > 84.0f) tgt -= 12.0f;
        while (tgt < 40.0f) tgt += 12.0f;
        v->pitch_tgt[n] = tgt;
        if (!v->active && !slide) {
            v->pitch_cur[n] = tgt;
        }
    }
    v->accented_note = accent;
    v->gate = true;
    v->active = true;
    if (!slide || v->vca_stage == 0u || v->vca_stage == 4u) {
        v->vca_stage = 1u;
    }
    if (accent) {
        v->ui_accent_flash = 1.0f;
    }
}

void pmx_303_note_off(pmx_303_t *v)
{
    v->gate = false;
    if (v->active) v->vca_stage = 4u;
}

void pmx_303_all_off(pmx_303_t *v)
{
    v->gate = false;
    v->active = false;
    v->vca_stage = 0u;
    v->vca_lvl = 0.0f;
    v->flt_env = 0.0f;
    v->peak = 0.0f;
    pmx_svf_reset(&v->svf_l);  pmx_svf_reset(&v->svf_r);
    pmx_svf_reset(&v->svf_l2); pmx_svf_reset(&v->svf_r2);
}

void pmx_pad_render_stereo(pmx_303_t *v, const pmx_track_t *trk, float *out_l, float *out_r, uint32_t n)
{
    const uint8_t num_layers = (uint8_t)pmx_clampi(trk->p[AP_WAVE], 1, 4);
    const float env_a = (float)pmx_clampi(trk->p[AP_ENV_A], 0, 100) * 0.01f;
    const float env_d = (float)pmx_clampi(trk->p[AP_ENV_D], 0, 100) * 0.01f;
    const float env_s = (float)pmx_clampi(trk->p[AP_ENV_S], 0, 100) * 0.01f;
    const float env_r = (float)pmx_clampi(trk->p[AP_ENV_R], 0, 100) * 0.01f;
    const float glide = (float)pmx_clampi(trk->p[AP_SLIDE], 0, 100) * 0.01f;

    /* Long Pad ADSR times: Attack 15ms..3.8s, Decay 120ms..5.5s, Release 200ms..6.8s */
    const float atk_s = 0.015f + env_a * env_a * 3.80f;
    const float dec_s = 0.120f + env_d * env_d * 5.40f;
    const float rel_s = 0.200f + env_r * env_r * 6.60f;
    const float atk_inc  = v->inv_sr / atk_s;
    const float dec_coef = pad_decay_coef(dec_s, v->inv_sr);
    const float rel_coef = pad_decay_coef(rel_s, v->inv_sr);
    const float glide_tau = 0.020f + glide * 0.260f;
    const float glide_a  = 1.0f - pad_decay_coef(glide_tau, v->inv_sr);

    /* Polyrhythmic prime-ratio LFO speeds so 4 layers never repeat rigidly! */
    static const float k_lfo_mult[4] = { 1.00f, 0.73f, 1.37f, 0.51f };
    static const float k_detune_hz[3] = { 0.9965f, 1.0038f, 0.9942f };

    float inc_l1a[PMX_CHORD_NOTES], inc_l1b[PMX_CHORD_NOTES];
    float inc_l2m[PMX_CHORD_NOTES], inc_l4[PMX_CHORD_NOTES];
    float lw[PMX_NUM_LAYERS] = { 0.0f, 0.0f, 0.0f, 0.0f };
    float norm_g = 1.0f;
    float fm_idx = 0.35f;
    float wt_pos = 1.5f;
    float blk_pk = 0.0f;

    for (uint32_t i = 0u; i < n; ++i) {
        if (v->ctrl_left == 0u) {
            v->ctrl_left = PMX_CTRL_BLOCK;
            const float sm = 0.055f;
            v->sm_cut     += ((float)pmx_clampi(trk->p[AP_CUTOFF],  0, 100) - v->sm_cut)     * sm;
            v->sm_res     += ((float)pmx_clampi(trk->p[AP_RESO],    0, 100) - v->sm_res)     * sm;
            v->sm_morph   += ((float)pmx_clampi(trk->p[AP_ENVMOD],  0, 100) - v->sm_morph)   * sm;
            v->sm_lfo_d   += ((float)pmx_clampi(trk->p[AP_DECAY],   0, 100) - v->sm_lfo_d)   * sm;
            v->sm_shimmer += ((float)pmx_clampi(trk->p[AP_ACCENT],  0, 100) - v->sm_shimmer) * sm;
            v->sm_timbre  += ((float)pmx_clampi(trk->p[AP_CONTOUR], 0, 100) - v->sm_timbre)  * sm;
            v->sm_rate    += ((float)pmx_clampi(trk->p[AP_WARM],    0, 100) - v->sm_rate)    * sm;
            v->sm_drift   += ((float)pmx_clampi(trk->p[AP_SATUR],   0, 100) - v->sm_drift)   * sm;
            v->sm_tune    += ((float)pmx_clampi(trk->p[AP_TUNE],  -12,  12) - v->sm_tune)    * sm;

            /* Advance 4 independent slow cyclic + smooth random-walk LFOs */
            float rate_n  = v->sm_rate * 0.01f;
            float drift_n = v->sm_drift * 0.01f;
            float depth_n = v->sm_lfo_d * 0.01f;
            float base_hz = 0.025f + rate_n * rate_n * 2.80f;
            float dt_ctrl = (float)PMX_CTRL_BLOCK * v->inv_sr;

            for (uint8_t l = 0u; l < PMX_NUM_LAYERS; ++l) {
                float dph = base_hz * k_lfo_mult[l] * dt_ctrl;
                v->lfo_ph[l] += dph;
                if (v->lfo_ph[l] >= 1.0f) {
                    v->lfo_ph[l] -= 1.0f;
                    v->lfo_rnd_tgt[l] = step_lfo_rnd(&v->lfo_rng);
                }
                v->lfo_rnd_cur[l] += (v->lfo_rnd_tgt[l] - v->lfo_rnd_cur[l]) * pmx_clampf(dph * 3.5f, 0.0005f, 0.08f);
                float cyc = 0.5f + 0.5f * pmx_sin_phase(v->lfo_ph[l]);
                float raw_lfo = cyc * (1.0f - drift_n) + v->lfo_rnd_cur[l] * drift_n;
                v->lfo_out[l] = 0.5f + (raw_lfo - 0.5f) * (0.25f + 0.75f * depth_n);
            }

            /* Compute dynamic vector layer weights (1..4 active layers modulated by LFO 0..3!) */
            float morph_n = v->sm_morph * 0.01f;
            float shim_n  = v->sm_shimmer * 0.01f;
            float sum_w   = 0.001f;
            for (uint8_t l = 0u; l < PMX_NUM_LAYERS; ++l) {
                if (l < num_layers) {
                    /* Vector tilt: morph=0 favors lower/warm layers, morph=1 favors upper/glass/shimmer */
                    float pos = (num_layers > 1u) ? ((float)l / (float)(num_layers - 1u)) : 0.0f;
                    float tilt = 1.0f - pmx_absf(pos - morph_n) * 0.65f;
                    float w_l = (0.35f + 0.65f * v->lfo_out[l]) * tilt;
                    if (l == 3u) w_l *= (0.45f + 0.85f * shim_n);
                    lw[l] = w_l;
                    sum_w += w_l;
                    v->ui_layer_lvl[l] = pmx_clampf(w_l, 0.0f, 1.0f);
                } else {
                    lw[l] = 0.0f;
                    v->ui_layer_lvl[l] = 0.0f;
                }
            }
            norm_g = 0.88f / (0.60f + 0.40f * sum_w);

            /* Update chord pitch glides & oscillator phase increments */
            float max_slide = 0.0f;
            for (uint8_t c = 0u; c < PMX_CHORD_NOTES; ++c) {
                float diff = v->pitch_tgt[c] - v->pitch_cur[c];
                v->pitch_cur[c] += diff * pmx_clampf(glide_a * (float)PMX_CTRL_BLOCK, 0.01f, 0.9f);
                float ad = pmx_absf(diff);
                if (ad > max_slide) max_slide = ad;
                float f = pmx_midi_hz(v->pitch_cur[c] + v->sm_tune);
                inc_l1a[c] = f * v->inv_sr;
                inc_l1b[c] = f * k_detune_hz[c] * v->inv_sr;
                inc_l2m[c] = f * ((c == 2u) ? 3.0f : 2.0f) * v->inv_sr;
                inc_l4[c]  = f * 2.0f * v->inv_sr;
            }
            v->ui_slide_amt = pmx_clampf(max_slide * 0.25f, 0.0f, 1.0f);

            /* Update stereo filter cutoff (modulated gently by LFO 0 + pad bloom envelope!) */
            float cut_n = v->sm_cut * 0.01f;
            float res_n = v->sm_res * 0.01f;
            float lfo_cut = (v->lfo_out[0] - 0.5f) * 0.35f * depth_n;
            float eff_cut = pmx_clampf(cut_n + lfo_cut + v->flt_env * 0.28f + shim_n * 0.14f, 0.04f, 0.98f);
            float fc_l = 140.0f * pmx_exp2(eff_cut * 6.4f); /* ~140 Hz .. 11.8 kHz */
            float fc_r = fc_l * (1.0f + (v->lfo_out[1] - 0.5f) * 0.14f); /* Subtle stereo filter width! */
            float k_q  = 1.85f - res_n * 1.45f; /* Lush musical resonance without harsh self-oscillation */
            pmx_svf_set_g(&v->svf_l,  pmx_g_of(fc_l, v->inv_sr), k_q);
            pmx_svf_set_g(&v->svf_r,  pmx_g_of(fc_r, v->inv_sr), k_q);
            pmx_svf_set_g(&v->svf_l2, pmx_g_of(fc_l * 1.25f, v->inv_sr), 1.414f);
            pmx_svf_set_g(&v->svf_r2, pmx_g_of(fc_r * 1.25f, v->inv_sr), 1.414f);

            float timb_n = v->sm_timbre * 0.01f;
            fm_idx = 0.18f + timb_n * 0.95f * (0.5f + 0.5f * v->lfo_out[1]);
            wt_pos = pmx_clampf(timb_n * 5.8f + v->lfo_out[2] * 1.8f, 0.0f, 6.95f);

            v->ui_cutoff_norm = eff_cut;
            v->ui_reso_norm   = res_n;
            v->ui_accent_flash *= 0.92f;
        }
        v->ctrl_left--;

        /* Long Pad VCA & Bloom Envelope */
        if (v->vca_stage == 1u) {
            v->vca_lvl += atk_inc;
            v->flt_env += atk_inc * 0.75f;
            if (v->flt_env > 1.0f) v->flt_env = 1.0f;
            if (v->vca_lvl >= 1.0f) { v->vca_lvl = 1.0f; v->vca_stage = 2u; }
        } else if (v->vca_stage == 2u) {
            v->vca_lvl = env_s + (v->vca_lvl - env_s) * dec_coef;
            v->flt_env *= dec_coef;
            if (pmx_absf(v->vca_lvl - env_s) < 0.002f) v->vca_stage = 3u;
        } else if (v->vca_stage == 3u) {
            v->vca_lvl += (env_s - v->vca_lvl) * 0.001f;
            v->flt_env *= dec_coef;
        } else if (v->vca_stage == 4u) {
            v->vca_lvl *= rel_coef;
            v->flt_env *= rel_coef;
            if (v->vca_lvl < 0.00025f) {
                v->vca_lvl = 0.0f; v->flt_env = 0.0f;
                v->vca_stage = 0u; v->active = false;
            }
        }

        if (!v->active || v->vca_lvl <= 0.0001f) {
            out_l[i] = 0.0f;
            out_r[i] = 0.0f;
            continue;
        }

        /* Synthesize 3-note chord across 1..4 active morphing layers with gentle stereo spread */
        float sum_l = 0.0f, sum_r = 0.0f;
        float pwm = 0.25f + 0.50f * v->lfo_out[0];

        for (uint8_t c = 0u; c < PMX_CHORD_NOTES; ++c) {
            /* Layer 0: Warm Analog Super-Saw + PWM (Always active when num_layers >= 1) */
            v->ph_l1a[c] += inc_l1a[c]; if (v->ph_l1a[c] >= 1.0f) v->ph_l1a[c] -= 1.0f;
            v->ph_l1b[c] += inc_l1b[c]; if (v->ph_l1b[c] >= 1.0f) v->ph_l1b[c] -= 1.0f;
            float saw_a = 2.0f * v->ph_l1a[c] - 1.0f - pmx_polyblep(v->ph_l1a[c], inc_l1a[c]);
            float pw_b  = (v->ph_l1b[c] < pwm ? 1.0f : -1.0f)
                        + pmx_polyblep(v->ph_l1b[c], inc_l1b[c])
                        - pmx_polyblep(v->ph_l1b[c] >= pwm ? v->ph_l1b[c] - pwm : v->ph_l1b[c] + 1.0f - pwm, inc_l1b[c]);
            float s0 = (0.60f * saw_a + 0.40f * pw_b) * lw[0];
            /* Pan chord notes smoothly across stereo field (root centered for sub clarity!) */
            float pl = (c == 0u) ? 0.50f : ((c == 1u) ? 0.68f : 0.32f);
            float pr = 1.0f - pl;
            sum_l += s0 * pl;
            sum_r += s0 * pr;

            /* Layer 1: Crystal DX7-Style 2-Op FM Glass */
            if (num_layers >= 2u) {
                v->ph_l2c[c] += inc_l1a[c]; if (v->ph_l2c[c] >= 1.0f) v->ph_l2c[c] -= 1.0f;
                v->ph_l2m[c] += inc_l2m[c]; if (v->ph_l2m[c] >= 1.0f) v->ph_l2m[c] -= 1.0f;
                float mod = pmx_sin_phase(v->ph_l2m[c]) * fm_idx * 0.16f;
                float cp  = v->ph_l2c[c] + mod;
                cp -= (float)(int)cp; if (cp < 0.0f) cp += 1.0f;
                float s1 = pmx_sin_phase(cp) * lw[1];
                sum_l += s1 * pr;
                sum_r += s1 * pl;
            }

            /* Layer 2: 8-Frame Morphing Choir/Formant Wavetable */
            if (num_layers >= 3u) {
                v->ph_l3[c] += inc_l1b[c]; if (v->ph_l3[c] >= 1.0f) v->ph_l3[c] -= 1.0f;
                float s2 = read_wt(v->ph_l3[c], wt_pos) * lw[2];
                sum_l += s2 * 0.55f;
                sum_r += s2 * 0.45f;
            }

            /* Layer 3: Octave Shimmer & Velvet Air */
            if (num_layers >= 4u) {
                v->ph_l4[c] += inc_l4[c]; if (v->ph_l4[c] >= 1.0f) v->ph_l4[c] -= 1.0f;
                float s3 = pmx_sin_phase(v->ph_l4[c]) * lw[3] * 0.55f;
                sum_l += s3 * pl;
                sum_r += s3 * pr;
            }
        }

        /* Subtle velvet air whisper on Layer 4 */
        if (num_layers >= 4u) {
            float wn = (pmx_rng_f(&v->lfo_rng) * 2.0f - 1.0f) * 0.14f;
            v->air_lp += 0.14f * (wn - v->air_lp);
            float air = (wn - v->air_lp) * lw[3] * 0.45f;
            sum_l += air;
            sum_r -= air * 0.8f;
        }

        float env_g = v->vca_lvl * norm_g;
        float fl = pmx_tanh(sum_l * env_g * 1.45f);
        float fr = pmx_tanh(sum_r * env_g * 1.45f);

        pmx_svf_run(&v->svf_l, fl);
        pmx_svf_run(&v->svf_r, fr);
        pmx_svf_run(&v->svf_l2, v->svf_l.lp);
        pmx_svf_run(&v->svf_r2, v->svf_r.lp);

        float yl = v->svf_l2.lp * 2.15f;
        float yr = v->svf_r2.lp * 2.15f;
        out_l[i] = yl;
        out_r[i] = yr;

        float a = pmx_absf(yl); float b = pmx_absf(yr);
        float p = (a > b) ? a : b;
        if (p > blk_pk) blk_pk = p;
        if (++v->scope_div >= 3u) {
            v->scope_div = 0u;
            int sv = (int)(0.5f * (yl + yr) * 115.0f);
            v->scope[v->scope_w & (PMX_SCOPE_LEN - 1u)] = (int8_t)pmx_clampi(sv, -127, 127);
            v->scope_w++;
        }
    }
    v->peak = v->peak * 0.72f + blk_pk * 0.28f;
}

void pmx_303_render(pmx_303_t *v, const pmx_track_t *trk, float *out_mono, uint32_t n)
{
    float tmp_l[PMX_MAX_BLOCK], tmp_r[PMX_MAX_BLOCK];
    uint32_t done = 0u;
    while (done < n) {
        uint32_t sub = n - done;
        if (sub > PMX_MAX_BLOCK) sub = PMX_MAX_BLOCK;
        pmx_pad_render_stereo(v, trk, tmp_l, tmp_r, sub);
        for (uint32_t i = 0u; i < sub; ++i) out_mono[done + i] = 0.5f * (tmp_l[i] + tmp_r[i]);
        done += sub;
    }
}
