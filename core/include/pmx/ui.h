/* PADMATRIX v2.0.0 - ACID NEON 240x240 RGB565 UI, Mascot, Help Map & 41-LED Controller */
#ifndef PMX_UI_HEADER_H
#define PMX_UI_HEADER_H

#include "pmx/engine.h"
#include "pmx_hal.h"
#include <stdbool.h>
#include <stdint.h>

#define PMX_UI_W 240u
#define PMX_UI_H 240u

/* Canonical M-VAVE FM-1 panel button IDs (0..13) */
typedef enum {
    PMX_BTN_OCT_MINUS = 0, /* STOP / Cancel slot */
    PMX_BTN_OCT_PLUS  = 1, /* PLAY / Confirm slot */
    PMX_BTN_FX        = 2, /* Alter Melody Level 1 (Weak) */
    PMX_BTN_SEL       = 3, /* Alter Melody Level 2 (Med-Weak) */
    PMX_BTN_ENV       = 4, /* Alter Melody Level 3 (Medium) */
    PMX_BTN_LFO       = 5, /* Alter Melody Level 4 (Strong) */
    PMX_BTN_EDIT      = 6, /* Tap: HELP / Hold + K1..K4: Edit params during play */
    PMX_BTN_GLO       = 7, /* Tap: New Rhythm (keep notes) / Hold: New Notes (keep rhythm) */
    PMX_BTN_HOME      = 8, /* Alter Rhythm Level 1 (Weak) */
    PMX_BTN_SAVE      = 9, /* Tap: Alter Rhythm Level 2 / Hold: Save/Load Slots screen */
    PMX_BTN_ARP       = 10,/* Alter Rhythm Level 3 (Medium) */
    PMX_BTN_SEQ       = 11,/* Alter Rhythm Level 4 (Strong) */
    PMX_BTN_PLAY      = 12,/* Tap: UNDO (8 levels) / Hold: Speaker Mode FM1 SPK <-> LINE */
    PMX_BTN_REC       = 13,/* Tap: New Full Line (params) / Hold: Randomize All + New Line */
    PMX_BTN_COUNT     = 14
} pmx_btn_t;

/* Canonical physical FM-1 encoder IDs (0..6) */
typedef enum {
    PMX_ENC_K1        = 0, /* Page param 1 (stopped) | 303 CUTOFF (playing) */
    PMX_ENC_K2        = 1, /* Page param 2 (stopped) | 303 RESONANCE (playing) */
    PMX_ENC_K3        = 2, /* Page param 3 (stopped) | 303 ENV MOD (playing) */
    PMX_ENC_K4        = 3, /* Page param 4 (stopped) | 303 DECAY (playing) */
    PMX_ENC_ALGORITHM = 4, /* 303 ACCENT */
    PMX_ENC_PRESETS   = 5, /* 303 TUNING */
    PMX_ENC_SELECT    = 6, /* Parameter Page / Slot / Help Page switcher */
    PMX_ENC_COUNT     = 7
} pmx_enc_t;

/* ACID NEON RGB565 Palette */
#define AN_BG       0x0841u /* Deep Void Black */
#define AN_PANEL    0x10A3u /* Dark Slate Grid */
#define AN_PANEL2   0x1925u /* Raised Panel */
#define AN_GRID     0x2967u /* Subtle Grid Lines */
#define AN_YEL      0xFFE0u /* Electric Acid Yellow */
#define AN_GRN      0x3FE6u /* Neon Slime Green */
#define AN_MAG      0xF81Bu /* Hot Acid Magenta */
#define AN_CYN      0x07FFu /* Cyber Cyan */
#define AN_ORG      0xFC60u /* Blaze Orange */
#define AN_RED      0xF904u /* Laser Red */
#define AN_WHT      0xFFFFu /* Crisp White */
#define AN_DIM      0x632Cu /* Muted Label Gray */
#define AN_TRANSP   0x0001u

/* Framebuffer + dirty rectangle tracker */
typedef struct {
    uint16_t *fb;
    bool      dirty;
    uint16_t  dx0, dy0, dx1, dy1;
} pmx_gfx_t;

void pmx_gfx_init(pmx_gfx_t *g, uint16_t *fb);
void pmx_gfx_clear_dirty(pmx_gfx_t *g);
void pmx_gfx_mark_dirty(pmx_gfx_t *g, uint16_t x, uint16_t y, uint16_t w, uint16_t h);
void pmx_gfx_put_pixel(pmx_gfx_t *g, int x, int y, uint16_t c);
void pmx_gfx_fill_rect(pmx_gfx_t *g, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t c);
void pmx_gfx_draw_rect(pmx_gfx_t *g, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t c);
void pmx_gfx_draw_line(pmx_gfx_t *g, int x0, int y0, int x1, int y1, uint16_t c);
void pmx_gfx_fill_circle(pmx_gfx_t *g, int cx, int cy, int r, uint16_t c);
void pmx_gfx_draw_circle(pmx_gfx_t *g, int cx, int cy, int r, uint16_t c);
void pmx_gfx_draw_text(pmx_gfx_t *g, uint16_t x, uint16_t y, const char *s,
                       uint16_t fg, uint16_t bg, uint8_t scale);

/* ACID NEON high-impact widgets (core/pmx_gfx.c) */
void pmx_gfx_acid_knob(pmx_gfx_t *g, int cx, int cy, int r, uint8_t pct,
                       uint16_t col, const char *label, const char *val);
void pmx_gfx_acid_blob(pmx_gfx_t *g, int cx, int cy, int r, float cutoff, float reso,
                       float accent_flash, float slide_amt, float dist_amt,
                       uint8_t bpm, float complexity, float weight, uint32_t anim_ms);
void pmx_gfx_acid_cassette(pmx_gfx_t *g, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                           const char *label, bool used, bool selected, bool cur_active, uint16_t col);
void pmx_gfx_acid_help_board(pmx_gfx_t *g, uint32_t anim_ms);

/* UI Screens */
typedef enum {
    PMX_SCR_SPLASH = 0,
    PMX_SCR_PARAMS,      /* Default when stopped (or EDIT held): 5 Color Tabs x 4 Neon Knobs */
    PMX_SCR_PLAY,        /* Active playback: 16-LED Ring + Reactive ACID BLOB + 6 TB-303 Top HUD + Scope */
    PMX_SCR_KEYB,
    PMX_SCR_SLOTS,       /* SAVE hold: 32 Cassette Slots (A1..D8), SAVE/LOAD toggle, OCT+ confirm / OCT- cancel */
    PMX_SCR_HELP,        /* EDIT tap: FM-1 Visual Map + 3 interactive explanation pages */
    PMX_SCR_SCREENSAVER, /* 30s idle stopped: Floating Blob over Synthwave Acid Grid */
    PMX_SCR_COUNT
} pmx_screen_t;

/* Fun trigger animation overlays (~650 ms) */
typedef enum {
    PMX_FXANIM_NONE = 0,
    PMX_FXANIM_DICE,     /* REC tap: rolling acid dice */
    PMX_FXANIM_SLOTMACH, /* REC hold: slot machine parameter jackpots */
    PMX_FXANIM_DRUM,     /* GLO tap: bouncing rhythm drum */
    PMX_FXANIM_NOTES,    /* GLO hold: raining acid notes */
    PMX_FXANIM_ALTER_M,  /* FX..LFO: pulsing melody strength bar */
    PMX_FXANIM_ALTER_R,  /* HOME..SEQ: pulsing rhythm strength bar */
    PMX_FXANIM_TAPESAVE,
    PMX_FXANIM_INSPIRE  /* Cassette save confirmation */
} pmx_fxanim_t;

typedef struct {
    pmx_gfx_t    gfx;
    pmx_screen_t screen;
    pmx_screen_t return_screen;

    pmx_param_page_t param_page; /* 0..4: GLOBAL, ENVELOPE, ASPECT, PATTERN, AUDIO */
    uint8_t      slot_cursor;    /* 0..31 */
    bool         slot_mode_load; /* false=SAVE, true=LOAD */
    bool         slot_confirm_overwrite;
    uint8_t      help_page;
    uint16_t     user_overwrite_ms;      /* 0..2 */

    /* Button hold tracking */
    bool         btn_down[PMX_BTN_COUNT];
    uint16_t     btn_hold_ms[PMX_BTN_COUNT];
    bool         btn_hold_fired[PMX_BTN_COUNT];

    /* Flash & Animation State */
    uint32_t     splash_ms;
    uint32_t     anim_ms;
    uint32_t     idle_ms;
    uint16_t     beat1_flash_ms;
    pmx_fxanim_t fxanim;
    uint8_t      fxanim_level;
    uint16_t     fxanim_ms;
    char         toast[30];
    uint16_t     toast_ms;

    /* Hardware Flash save request */
    bool         flash_save_req;
    uint16_t     save_led_ms;

    bool         needs_redraw;
    uint8_t      last_step;
    bool         last_playing;
} pmx_ui_t;

void    pmx_ui_init(pmx_ui_t *ui, uint16_t *fb);
void    pmx_ui_toast(pmx_ui_t *ui, const char *msg);
void    pmx_ui_service(pmx_ui_t *ui, pmx_engine_t *eng, uint32_t dt_ms);
void    pmx_ui_on_button(pmx_ui_t *ui, pmx_engine_t *eng, uint16_t btn_id, bool pressed);
void    pmx_ui_on_key(pmx_ui_t *ui, pmx_engine_t *eng, uint16_t key_id, bool pressed);
void    pmx_ui_on_encoder(pmx_ui_t *ui, pmx_engine_t *eng, uint16_t enc_id, int16_t delta);
void    pmx_ui_render(pmx_ui_t *ui, const pmx_engine_t *eng);
uint8_t pmx_ui_btn_led(const pmx_ui_t *ui, const pmx_engine_t *eng, uint16_t btn_id);
uint8_t pmx_ui_key_led(const pmx_ui_t *ui, const pmx_engine_t *eng, uint16_t key_id);

#endif
