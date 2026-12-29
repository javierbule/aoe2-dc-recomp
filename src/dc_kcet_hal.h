#ifndef AOE2DC_DC_KCET_HAL_H
#define AOE2DC_DC_KCET_HAL_H

#include "ps2_score.h"

typedef enum {
    DC_SCREEN_MAIN = 0,      /* main1 (.sin 50081): root list of func_002587C0 */
    DC_SCREEN_MAIN_SINGLE,   /* same screen, Single Player list (func_002580F0) */
    DC_SCREEN_MAIN_PLAYER,   /* same screen, Player list */
    DC_SCREEN_CAMPAIGNS,     /* cam (.sin 50267), func_00254BB0 */
    DC_SCREEN_CAM_JOAN,      /* cam1 */
    DC_SCREEN_CAM_SALADIN,   /* cam2 */
    DC_SCREEN_CAM_GENGHIS,   /* cam3 */
    DC_SCREEN_CAM_BARBAROSSA,/* cam4 */
    DC_SCREEN_TUTORIAL,      /* cam8, William Wallace */
    DC_SCREEN_HISTORY,       /* scr_hist (.sin 50062), 1D98820 */
    DC_SCREEN_GAME_SETTINGS, /* original FUN_003752D0 random-game setup */
    DC_SCREEN_SETTINGS_DIALOG, /* scr3_2: Game Settings popup */
    DC_SCREEN_OPTIONS,       /* main1 Options: sound, music, scroll, taunts */
    DC_SCREEN_CIV_DIALOG,    /* scr3_2 "Civilization Setting" (class 0x900) */
    DC_SCREEN_LANGUAGE,      /* bootstrap 148C50/148D60, before the intros */
    DC_SCREEN_ACHIEVEMENTS,  /* .sin 50061, 23ADC0 except campaign 8 */
    DC_SCREEN_CAMPAIGN_END,  /* original localized MULTIMCD epilogue */
    DC_SCREEN_CREDITS,       /* 23F410 after winning the final campaign scenario */
    DC_SCREEN_TITLE,         /* bootstrap 1439A0, after the intros */
    DC_SCREEN_KONAMI,        /* bootstrap 144030/144370, between ESLOGO and AGE2 */
    DC_SCREEN_PLAYER_SELECT, /* scr_sl, 33DAF0; initial selection and Load/New */
    DC_SCREEN_INSTRUCTIONS,  /* SMENU 1DA4F40, Control Instructions Menu */
    DC_SCREEN_INSTR_MOUSE,   /* 1DA1F30, controller used as a mouse */
    DC_SCREEN_INSTR_PAD,     /* 1DA2FF0, controller page (Dreamcast pad) */
    DC_SCREEN_INSTR_COMMAND, /* 1DA5AD0 mode 0, Command window */
    DC_SCREEN_INSTR_SYSTEM,  /* 1DA5AD0 mode 1, System Menu */
    DC_SCREEN_INSTR_DRAG,    /* 1DA5AD0 mode 2, drag selection */
    DC_SCREEN_ASPECT,        /* Dreamcast startup display aspect selector */
    DC_SCREEN_COUNT
} dc_screen_t;

typedef enum {
    DC_ASPECT_4_3,
    DC_ASPECT_16_9
} dc_display_aspect_t;

typedef struct {
    int x;
    int width;
    int y;
    int height;
} dc_display_viewport_t;

int dc_display_set_aspect(dc_display_aspect_t aspect);
dc_display_aspect_t dc_display_get_aspect(void);
dc_display_viewport_t dc_display_viewport(void);

/* Native slider positions from SMENU 1DA09F0: volumes use 50 positions
 * (attenuation = 50 - position), scroll uses 100 (prefs+0x8C = 110 - position;
 * game init writes raw 10, i.e. position 100). Arrows step 5, track pages 10. */
#define DC_OPTIONS_VOLUME_POSITIONS 50
#define DC_OPTIONS_SCROLL_POSITIONS 100
#define DC_OPTIONS_SCROLL_INITIAL 100
#define DC_OPTIONS_SLIDER_LINE 5
#define DC_OPTIONS_SLIDER_PAGE 10

enum { DC_GAME_SPEED_SLOW = -1, DC_GAME_SPEED_NORMAL, DC_GAME_SPEED_FAST };
#define DC_OPTIONS_SCREEN_LIMIT 32

/* Options chosen on the Options screen; persist across menu visits. */
typedef struct {
    int sound_volume;  /* 0..50; native attenuation zero precedes slider clamping */
    int music_volume;  /* 0..50; the Options widget displays at most 49 */
    int stereo;        /* 0: mono */
    int scroll_speed;  /* 0..100 slider position */
    int audio_taunts;
    int game_speed;    /* DC_GAME_SPEED_, 0: normal */
    int screen_x, screen_y; /* -32..32, 1D9EEC0 Adjust Screen */
} dc_options_t;
const dc_options_t *dc_options_get(void);
/* Replaces validated live options; -1 on invalid values (diagnosed). */
int dc_options_apply(const dc_options_t *options);

/* Actions requested from the menus; handled by main.c. */
typedef enum {
    DC_REQUEST_NONE = 0,
    DC_REQUEST_PLAY_SCENARIO,
    DC_REQUEST_LANGUAGE_SELECTED,
    DC_REQUEST_INTRO_FINISHED,
    DC_REQUEST_ASPECT_SELECTED
} dc_request_t;

typedef struct {
    int drs_valid;
    int resources_loaded;
    int hud_rendered;
    int math_ok;
    int font_ok;
    int zone_ok;
    int unit_ok;
    int ai_ok;
    int trade_ok;
    int abi_ok;
    int slp_ok;
    int input_ok;
    unsigned frames_pumped;
    unsigned nonzero_pixels;
    unsigned units_linked;
    char age_str[32];
    char pop_str[24];
} dc_decomp_stats_t;

/* Runs selected upstream smoke tests and reports linked source files, not gameplay coverage. */
int dc_decomp_run(const char *alldata_path, unsigned max_frames, dc_decomp_stats_t *out_stats);

/* Stores the finished game's summary for DC_SCREEN_ACHIEVEMENTS (23ADC0).
 * Returns 0 when it holds a valid summary, -1 otherwise (and clears it). */
int dc_decomp_set_achievements(const ps2_score_summary_t *summary);
/* 1 while an Achievements summary waits to be shown. */
int dc_decomp_achievements_ready(void);
/* 2FC780/2F8EA0/2F9560: Logros, winning epilogue, then originating campaign. */
dc_screen_t dc_decomp_return_screen(void);

/* Composes every original menu screen and focus state from ALL_DATA.BIN and
 * the ELF tables, checking that navigation reuses the resident resources. */
int dc_decomp_verify_screens(const char *alldata_path, const char *elf_path);

/* Runs the original PS2 menus (main1, cam, cam1..cam8) and the bootstrap
 * language selector/title, with campaign scenarios from the ported func_188C20
 * chain. Returns a dc_request_t (> 0) for Dreamcast-only actions, or -1 on
 * error. Data stay loaded except after language selection or the Konami logo,
 * when movie playback needs the memory back. */
int dc_decomp_screen(const char *alldata_path, const char *elf_path,
                     dc_screen_t initial_screen);

/* Launches the live playable scenario loop using the selected campaign session
 * prepared in the menu, freeing menu graphics first to stay inside 16 MiB RAM. */
int dc_decomp_play_scenario(const char *alldata_path, const char *elf_path);

#endif
