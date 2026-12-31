/* PADMATRIX v1.0.0 - 1-to-4 Layer Morphing Atmospheric Pad Generator Types (FM-1_751) */
#ifndef PMX_TYPES_H
#define PMX_TYPES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PMX_MAGIC          0x31584D50u /* 'PMX1' */
#define PMX_FORMAT_VERSION 1u
#define PMX_MAX_BLOCK      256u
#define PMX_CTRL_BLOCK     8u

#define PMX_STEPS          64u
#define PMX_SLOTS          32u
#define PMX_UNDO_MAX       8u

/* Editable parameters (0..25):
 * 5 Pages x 4 Knobs (0..19) + 6 Live Pad Performance Knobs (20..25) */
typedef enum {
    /* Page 0: GLOBAL */
    AP_BPM = 0,     /* 50..160 BPM */
    AP_SWING,       /* 50..75 % */
    AP_LENGTH,      /* 0..3 -> 8, 16, 32, 64 steps */
    AP_COMPLEXITY,  /* 0..100 % (chord richness: 5ths -> sus2 -> maj7 -> min9/add11) */
    /* Page 1: ENVELOPE (Long Pad ADSR) */
    AP_ENV_A,       /* 0..100 (15 ms .. 4.2 s) */
    AP_ENV_D,       /* 0..100 (120 ms .. 6.0 s) */
    AP_ENV_S,       /* 0..100 % */
    AP_ENV_R,       /* 0..100 (200 ms .. 7.5 s) */
    /* Page 2: LAYERS (1..4 Layers + 4-LFO Vector/Random Morph) */
    AP_WAVE,        /* 1..4 active simultaneous synth layers! */
    AP_CONTOUR,     /* 0..100 % Timbre character (Analog <-> FM <-> Choir <-> Shimmer) */
    AP_WARM,        /* 0..100 % LFO Speed (0.02 Hz glacial .. 3.5 Hz motion) */
    AP_SATUR,       /* 0..100 % LFO Drift (0=slow vector cycle .. 100=random organic drift) */
    /* Page 3: PATTERN (Harmonic & Swell Generator Controls) */
    AP_DENSITY,     /* 15..100 % Chord density & hold rate */
    AP_RANGE,       /* 1..3 octaves voicing spread */
    AP_SLIDE,       /* 0..100 % Polyphonic glide & tie smoothness */
    AP_CHAOS,       /* 0..100 % Modal borrowing & unexpected voicings */
    /* Page 4: AUDIO (Single-Knob Spatial FX Macros, 0=bypass) */
    AP_COMP,        /* 0..100 % Stereo Ensemble Chorus */
    AP_DIST,        /* 0..100 % Analog Tape Warmth */
    AP_REVERB,      /* 0..100 % Cathedral Shimmer FDN Reverb */
    AP_DELAY,       /* 0..100 % Synced Stereo Space Delay */
    /* 6 Live Pad Performance Knobs (PLAY Screen) */
    AP_CUTOFF,      /* 0..100 % Stereo Filter Cutoff */
    AP_RESO,        /* 0..100 % Filter Resonance */
    AP_ENVMOD,      /* 0..100 % Layer Vector Morph Tilt */
    AP_DECAY,       /* 0..100 % 4-LFO Modulation Depth */
    AP_TUNE,        /* -12..+12 semitones */
    AP_ACCENT,      /* 0..100 % Shimmer / Air Bloom */
    AP_COUNT
} pmx_acid_param_t;

typedef enum {
    PG_GLOBAL = 0,
    PG_ENVELOPE,
    PG_ASPECT,
    PG_PATTERN,
    PG_AUDIO,
    PG_COUNT
} pmx_param_page_t;

#define PMX_RF_ON      0x01u
#define PMX_RF_TIE     0x02u
#define PMX_RF_ACCENT  0x04u
#define PMX_MF_SLIDE   0x01u

typedef struct {
    uint8_t r_flags;   /* PMX_RF_ON | PMX_RF_TIE | PMX_RF_ACCENT */
    uint8_t gate;      /* 20..100 % of step duration */
    int8_t  degree;    /* scale degree root of chord */
    int8_t  oct;       /* octave offset + voicing quality packed cleanly */
    uint8_t m_flags;   /* bit0=glide, bits1..3=voicing (0=open5,1=sus2,2=min7,3=maj7,4=min9,5=quartal) */
} pmx_step_t;

typedef enum {
    PMX_SC_LYDIAN = 0,
    PMX_SC_DORIAN,
    PMX_SC_MINOR,
    PMX_SC_MAJOR,
    PMX_SC_HIRAJOSHI,
    PMX_SC_QUARTAL,
    PMX_SC_COUNT
} pmx_scale_t;

typedef struct {
    uint8_t    used;
    uint8_t    root;          /* MIDI root C3..B3 (48..59) */
    uint8_t    scale;         /* pmx_scale_t */
    uint8_t    reserved;
    int16_t    p[AP_COUNT];
    pmx_step_t steps[PMX_STEPS];
} pmx_track_t;

typedef struct {
    uint32_t    magic;
    uint8_t     active_slot;
    uint8_t     speaker_mode; /* 0 = FM1 SPK, 1 = LINE/PHONES */
    uint8_t     midi_ch;
    uint8_t     reserved;
    pmx_track_t slots[PMX_SLOTS];
} pmx_save_t;

typedef struct {
    const char *name;
    int16_t     min;
    int16_t     max;
    int16_t     def;
} pmx_param_info_t;

extern const pmx_param_info_t pmx_param_info[AP_COUNT];


/* Track Origin & Safe Live/Step/Arp Keyboard Recording Modes (v2) */
#define PMX_ORIGIN_GEN      0u
#define PMX_ORIGIN_USER     1u
#define PMX_ORIGIN_INSPIRED 2u
#define PMX_KBD_CHOP        0u
#define PMX_KBD_PLAY        1u
#define PMX_MF_RAW_MIDI     0x80u

typedef enum {
    PMX_PMODE_LIVE = 0,
    PMX_PMODE_STEP,
    PMX_PMODE_ARP_UP,
    PMX_PMODE_ARP_DN,
    PMX_PMODE_ARP_UD,
    PMX_PMODE_ARP_RND,
    PMX_PMODE_COUNT
} pmx_play_mode_t;

#endif
