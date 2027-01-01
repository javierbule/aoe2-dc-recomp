#ifndef AOE2DC_MENU_LAYOUT_H
#define AOE2DC_MENU_LAYOUT_H

#include "dc_kcet_hal.h"

/* Screen model of the original PS2 menus, rebuilt from the constructors in
 * SLES-50282 (addresses cited in menu_layout.c). Geometry is in 640x448
 * framebuffer coordinates; labels are string-table ids (func_00225660). */

typedef enum {
    PS2_ITEM_LIST,   /* text button of the main1 list, 367,70+38i,224x34 */
    PS2_ITEM_SLOT,   /* campaign picture button on the cam screen */
    PS2_ITEM_FLAG,   /* scenario flag on a cam1..cam8 screen */
    PS2_ITEM_BUTTON  /* bevelled text button */
} ps2_item_kind_t;

typedef struct {
    ps2_item_kind_t kind;
    int x, y, w, h;      /* hit and draw rect */
    int frame;           /* SLP frame for SLOT/FLAG */
    int focus_frame;     /* SLP frame while focused */
    int label[4];        /* label rect for SLOT/FLAG */
    unsigned label_id;   /* 0: use label_text */
    const char *label_text;
    unsigned help_id;    /* description shown while focused, 0 for none */
} ps2_item_t;

/* Picture buttons of main1 (SLP 56282), linked to the root list rows. */
typedef struct {
    int x, y, w, h;
    int frame, focus_frame;
} ps2_picture_t;
#define PS2_MAIN_PICTURES 6
extern const ps2_picture_t ps2_main_pictures[PS2_MAIN_PICTURES];

#define PS2_MENU_CAMPAIGNS 5
#define PS2_MENU_MAX_SCENARIOS 7

/* Campaign index (D_391CF0 order cam1, cam2, cam3, cam4, cam8) or -1. */
int ps2_menu_campaign_index(dc_screen_t screen);
/* Campaign number used by the cam .sin and flag tables (1..4, 8) or 0. */
int ps2_menu_campaign_number(dc_screen_t screen);
/* Scenario names of a campaign screen; the strings must outlive the menu. */
void ps2_menu_set_scenarios(dc_screen_t screen, const char *const *names, int count);
const char *ps2_menu_scenario_name(dc_screen_t screen, int index);
/* Bit i set when func_00342CD0(record, i) is non-zero (cam8 flag frames). */
void ps2_menu_set_completed(dc_screen_t screen, unsigned mask);
int ps2_menu_scenario_count(dc_screen_t screen);

int ps2_menu_count(dc_screen_t screen);
/* Fills *out; returns 0, or -1 for an invalid choice. */
int ps2_menu_item(dc_screen_t screen, int choice, ps2_item_t *out);
/* Plaque title of the main1 sub-lists (0x8BC at 382,16,193,24), 0 for none. */
unsigned ps2_menu_list_title(dc_screen_t screen);
int ps2_menu_is_main(dc_screen_t screen);
/* 385390: the victory and the mode (PS2_RMS_MODE_*) hide rows of the settings. */
void ps2_menu_set_dialog(int victory, int mode);
int ps2_menu_setting_shown(int victory, int mode, int row);
/* Number of occupied slots (2..4) of the Civilization Setting dialog. */
void ps2_menu_set_dialog_players(int count);

typedef enum {
    PS2_MENU_INVALID = -1,
    PS2_MENU_NAVIGATE,
    PS2_MENU_SCENARIO,
    PS2_MENU_MULTIPLAYER,
    PS2_MENU_GAME_MODE, /* Single Player rows 1..3: Random Map, Regicide, Death Match */
    PS2_MENU_SETTING,
    PS2_MENU_OPEN_SETTINGS,
    PS2_MENU_OPEN_CIVS,
    PS2_MENU_APPLY_SETTINGS,
    PS2_MENU_CANCEL_SETTINGS,
    PS2_MENU_RESET_SETTINGS,
    PS2_MENU_SAVE_SETTINGS,
    PS2_MENU_START_GAME,
    PS2_MENU_REQUEST,
    PS2_MENU_PLAYER, /* MAIN_PLAYER row handled by the original profile flow */
    PS2_MENU_SAVED_GAMES, /* Single Player row 4: list of games on the card */
    PS2_MENU_HOTKEYS, /* Options, 25A9E0 */
    PS2_MENU_TECH_TREE, /* Civilization Setting, 381280 */
    PS2_MENU_HISTORY, /* MAIN row 3: the screen is already the new one */
    PS2_MENU_PORT_CREDITS /* MAIN row 6, the same */
} ps2_menu_action_t;
/* *request receives a dc_request_t for PS2_MENU_REQUEST. */
ps2_menu_action_t ps2_menu_activate(dc_screen_t *screen, int choice, int *request);
/* Focus set by the screen constructor. */
int ps2_menu_default_focus(dc_screen_t screen);
/* ESC/B; returns the choice to focus on the new screen. */
int ps2_menu_back(dc_screen_t *screen);
/* Item under a framebuffer point, or -1 (main1 pictures map to list rows). */
int ps2_menu_hit(dc_screen_t screen, int x, int y);

typedef enum { MENU_UP, MENU_DOWN, MENU_LEFT, MENU_RIGHT } menu_direction_t;
/* Nearest item in a direction; returns current if there is none. */
/* Left and right change the value of this item instead of moving. */
int ps2_menu_steps(dc_screen_t screen, int choice);
int ps2_menu_move(dc_screen_t screen, int current, menu_direction_t direction);

/* Control Instructions pages: Dreamcast controls of 1DA2FF0 (A, B, X, Y, R,
 * START, Directional buttons, Analog stick, L) and 1DA1F30 tabs (stick, A, B),
 * each followed by Back. */
#define PS2_INSTR_PAD_CONTROLS 9
#define PS2_INSTR_MOUSE_TABS 3
/* Dreamcast text DC_INSTR_* (dc_instructions_text.h) in the UI language. */
const char *ps2_menu_instruction_text(int key);

#endif
