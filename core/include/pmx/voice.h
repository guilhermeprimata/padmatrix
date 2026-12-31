/* PADMATRIX v1.0.0 - 1-to-4 Layer Morphing Atmospheric Pad Voice & Generator API */
#ifndef PMX_VOICE_H
#define PMX_VOICE_H

#include "pmx/dsp.h"

#define PMX_SCOPE_LEN   128u
#define PMX_CHORD_NOTES 3u   /* 3 simultaneous chord tones x up to 4 morphing layers = 12 rich oscillators! */
#define PMX_NUM_LAYERS  4u

typedef struct {
    float    sr, inv_sr;
    uint8_t  speaker_mode;

    /* 3-note polyphonic chord voice state (smoothly voice-led across chord changes) */
    float    pitch_cur[PMX_CHORD_NOTES];
    float    pitch_tgt[PMX_CHORD_NOTES];
    float    ph_l1a[PMX_CHORD_NOTES]; /* Layer 1: Analog Saw/PWM A */
    float    ph_l1b[PMX_CHORD_NOTES]; /* Layer 1: Analog Detuned B */
    float    ph_l2c[PMX_CHORD_NOTES]; /* Layer 2: Crystal FM Carrier */
    float    ph_l2m[PMX_CHORD_NOTES]; /* Layer 2: Crystal FM Modulator */
    float    ph_l3[PMX_CHORD_NOTES];  /* Layer 3: Morphing Formant Wavetable */
    float    ph_l4[PMX_CHORD_NOTES];  /* Layer 4: Octave Shimmer / Velvet Air */

    /* 4 Independent Vector / Random-Walk LFOs modulating layers 1..4 */
    float    lfo_ph[PMX_NUM_LAYERS];
    float    lfo_rnd_cur[PMX_NUM_LAYERS];
    float    lfo_rnd_tgt[PMX_NUM_LAYERS];
    float    lfo_out[PMX_NUM_LAYERS];
    uint32_t lfo_rng;

    /* Long Pad VCA & Filter Bloom Envelopes */
    float    vca_lvl;
    float    flt_env;
    uint8_t  vca_stage; /* 0=idle 1=atk 2=dec 3=sus 4=rel */
    bool     gate, active, accented_note;
    uint8_t  cur_voicing;

    /* Stereo 2-stage ZDF SVF Filter + Air Tilt */
    pmx_svf_t svf_l, svf_r;
    pmx_svf_t svf_l2, svf_r2;
    float     air_lp;

    /* Smoothed control-rate parameters */
    float    sm_cut, sm_res, sm_morph, sm_lfo_d, sm_shimmer, sm_timbre, sm_rate, sm_drift, sm_tune;
    uint32_t ctrl_left;

    /* UI & Reactive Nebula Mascot Telemetry */
    float    ui_cutoff_norm;
    float    ui_reso_norm;
    float    ui_accent_flash;
    float    ui_slide_amt;
    float    ui_layer_lvl[PMX_NUM_LAYERS];
    float    peak;
    int8_t   scope[PMX_SCOPE_LEN];
    uint32_t scope_w, scope_div;
} pmx_303_t;

void pmx_303_init(pmx_303_t *v, float sr);
void pmx_303_set_speaker(pmx_303_t *v, uint8_t mode);
void pmx_303_note_on(pmx_303_t *v, uint8_t midi_note, bool accent, bool slide);
void pmx_303_set_voicing(pmx_303_t *v, uint8_t voicing);
void pmx_303_note_off(pmx_303_t *v);
void pmx_303_all_off(pmx_303_t *v);
void pmx_303_render(pmx_303_t *v, const pmx_track_t *trk, float *out_mono, uint32_t n);
void pmx_pad_render_stereo(pmx_303_t *v, const pmx_track_t *trk, float *out_l, float *out_r, uint32_t n);

/* ---------- Harmonic Pad Generator & 4+4 Alterers ---------- */
uint8_t     pmx_track_length_steps(const pmx_track_t *t);
uint8_t     pmx_step_to_midi(const pmx_track_t *t, const pmx_step_t *st);
const char *pmx_scale_name(uint8_t scale);
void        pmx_track_init_default(pmx_track_t *t, uint32_t *rng);

void pmx_gen_randomize_params(pmx_track_t *t, uint32_t *rng);
void pmx_gen_full(pmx_track_t *t, uint32_t *rng);
void pmx_gen_rhythm(pmx_track_t *t, uint32_t *rng);
void pmx_gen_inspire(pmx_track_t *t, const pmx_track_t *user_src, uint32_t *rng);
void pmx_gen_melody(pmx_track_t *t, uint32_t *rng);
void pmx_alter_melody(pmx_track_t *t, uint8_t level_1_4, uint32_t *rng);
void pmx_alter_rhythm(pmx_track_t *t, uint8_t level_1_4, uint32_t *rng);

#endif
