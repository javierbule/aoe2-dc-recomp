#include "menu_layout.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "dc_credits.h"
#include "dc_instructions_text.h"
#include "ps2_ui.h"

/* main1 picture buttons (func_002569A0 rects via vt+0x24; frames set with
 * func_002E7FF0 and focus frames with func_002E7F70, SLP 56282). Order is the
 * text list order: Single Player, Multiplayer, Learn to Play, History, Player,
 * Options. */
const ps2_picture_t ps2_main_pictures[PS2_MAIN_PICTURES] = {
    {250, 5, 100, 158, 0, 1},
    {213, 159, 84, 109, 4, 5},
    {20, 2, 100, 150, 12, 13},
    {95, 120, 87, 82, 16, 17},
    {221, 272, 59, 56, 8, 9},
    {93, 257, 80, 84, 20, 21}
};

typedef struct {
    unsigned label_id;
    const char *label_text;
    unsigned help_id;
} list_row_t;

/* func_002587C0: labels via func_002094A0, help via func_001FBEE0. The last one
 * is of this port, in the place where a seventh row of the original would be. */
static const list_row_t main_rows[] = {
    {9500, NULL, 31000}, {9501, NULL, 31001}, {9503, NULL, 31003},
    {9505, NULL, 31005}, {9507, NULL, 31002}, {9506, NULL, 31006},
    {DC_CREDITS_LABEL, NULL, DC_CREDITS_HELP}
};
/* func_002580F0 (Single Player). */
static const list_row_t single_rows[] = {
    {9224, NULL, 31030}, {9226, NULL, 31031}, {9228, NULL, 31032},
    {9227, NULL, 31033}, {9223, NULL, 31036}, {9275, NULL, 31037}
};
/* Player list built after 0x258558: Save, Load/New, Delete, Change Name, Cancel. */
static const list_row_t player_rows[] = {
    {9290, NULL, 50007}, {9291, NULL, 50008}, {9216, NULL, 50010}, {9294, NULL, 50009},
    {9275, NULL, 31037}
};
static const unsigned settings_labels[] = {
    0, 0x25db, 0x25da, 0x25b7, 0x25d1, 0x25d1, 0x25d1, 0x25d1,
    0x25ee, 0x0fa2, 0x2660, 0x244a
};
/* scr3_1 panes: title tab (188,10,264,30), player table (24,40,366,149) and
 * settings pane (390,40): each opens its dialog as a whole (func_003752D0). */
static const int settings_rects[][4] = {
    {188, 10, 264, 30}, {390, 40, 229, 352}, {390, 40, 0, 0},
    {390, 40, 0, 0}, {24, 40, 366, 149}, {0, 0, 0, 0},
    {0, 0, 0, 0}, {0, 0, 0, 0}, {132, 398, 166, 30},
    {306, 398, 140, 30}, {454, 398, 156, 30}, {20, 398, 104, 30}
};
static const unsigned settings_dialog_labels[] = {
    0x34c9, 0x34e5, 0x34c7, 0x34c8, 0x34ca, 0x34cc, 0x34d2,
    0x34cb, 0x34ce, 0x34cf, 0x34d0, 0x34d1, 0x34d4, 0x34d3,
    0x0fa1, 0x0fa2
};
static const int settings_dialog_rects[][4] = {
    {318, 48, 234, 26}, {318, 74, 234, 26}, {318, 100, 234, 26},
    {318, 126, 234, 26}, {318, 152, 234, 26}, {318, 178, 234, 26},
    {318, 204, 234, 26}, {318, 230, 234, 26}, {318, 256, 234, 26},
    {318, 282, 234, 26}, {318, 308, 234, 26}, {109, 335, 213, 22},
    {109, 361, 213, 22}, {320, 335, 213, 22}, /* 384F60 */
    {196, 397, 110, 30}, {334, 397, 110, 30}
};
/* Class 0x900 constructor (0x3802E0): title (230,14,180,32), column headers
 * at y=94, rows every 33 pixels from y=139 with Name 90, Civilization 245,
 * colour 423 and team 507, Technology Tree icon (158,397) and OK/Cancel at
 * (235,397)/(372,397) with width 110. */
static const int civ_dialog_cols[3][2] = {{245, 140}, {423, 24}, {507, 24}};
static const unsigned civ_dialog_help[3] = {0x75fa, 0x7604, 0x7603};
#define CIV_DIALOG_COUNT 15
#define CIV_DIALOG_TECH 12
/* Options: the list of SMENU 1DA0230 in its order (Adjust Screen, the speeds, the
 * volumes, the sound, garrison, L3 and R3), then the taunts (9526), the
 * resolution (dc_video_text) and Back (9306). Closer rows than its 27 to make room. */
static const unsigned options_labels[] = {9543, 9529, 9544, 9518, 9515, 9514, 9516, 13517,
                                          9527, 9530, 9526, 0, 9306};
static const unsigned options_help[] = {31154, 31160, 31155, 31153, 31150, 31151, 31156, 30275,
                                        31161, 31162, 31152, 0, 31037};
enum { OPTIONS_X = 92, OPTIONS_Y = 60, OPTIONS_STEP = 21, OPTIONS_W = 456 };

/* SMENU 1DA4F40: rows at (157,150+28i,327,22), Back 4002 at (246,338,148). */
static const unsigned instructions_labels[] = {55000, 55001, 55003, 55004, 55005};
#define INSTRUCTIONS_ROWS ((int)(sizeof(instructions_labels) / sizeof(instructions_labels[0])))
static const dc_screen_t instructions_pages[INSTRUCTIONS_ROWS] = {
    DC_SCREEN_INSTR_MOUSE, DC_SCREEN_INSTR_PAD, DC_SCREEN_INSTR_COMMAND,
    DC_SCREEN_INSTR_SYSTEM, DC_SCREEN_INSTR_DRAG};

/* 1DA2FF0 label columns: right x=510 (A, B, X, Y, R like #1..#4, R1),
 * left START/Directional/sticks/L1 rows; Back at (246,404,148). */
static const struct {
    int x, y, w;
    unsigned label_id; /* original string, or 0 for the Dreamcast text */
    int text;
} pad_items[PS2_INSTR_PAD_CONTROLS] = {
    {480, 62, 130, 0, DC_INSTR_LABEL_A},     {480, 88, 130, 0, DC_INSTR_LABEL_B},
    {480, 114, 130, 0, DC_INSTR_LABEL_X},    {480, 140, 130, 0, DC_INSTR_LABEL_Y},
    {480, 166, 130, 0, DC_INSTR_LABEL_R},    {30, 62, 212, 55015, 0},
    {30, 88, 212, 55014, 0},                 {30, 114, 212, 0, DC_INSTR_LABEL_STICK},
    {30, 140, 212, 0, DC_INSTR_LABEL_L}};

/* 1DA1F30 tabs: sticks (60,214,250,30); the #1/#2 tabs sit beside the
 * Dreamcast A/B buttons. Back at (228,363,184). */
static const struct {
    int x, y, w, h, text;
} mouse_items[PS2_INSTR_MOUSE_TABS] = {
    {60, 214, 250, 30, DC_INSTR_LABEL_STICK},
    {332, 150, 92, 26, DC_INSTR_LABEL_A},
    {332, 118, 92, 26, DC_INSTR_LABEL_B}};

const char *ps2_menu_instruction_text(int key) {
    int language = ps2_ui_language();
    if(key < 0 || key >= DC_INSTR_TEXT_COUNT)
        return "";
    if(language < 0 || language >= PS2_LANGUAGE_COUNT)
        language = 0;
    return dc_instructions_text[language][key];
}

static int instruction_row_of(dc_screen_t screen) {
    int i;
    for(i = 0; i < INSTRUCTIONS_ROWS; ++i)
        if(instructions_pages[i] == screen)
            return i;
    return -1;
}
#define OPTIONS_COUNT ((int)(sizeof(options_labels) / sizeof(options_labels[0])))
enum { SETTINGS_START = 8, SETTINGS_CANCEL, SETTINGS_RESET, SETTINGS_SAVE };
#define SETTINGS_COUNT ((int)(sizeof(settings_labels) / sizeof(settings_labels[0])))
#define SETTINGS_DIALOG_COUNT ((int)(sizeof(settings_dialog_labels) / sizeof(settings_dialog_labels[0])))

/* func_00254BB0: campaign slot hotspots and label rects; slots 4..6 are
 * unused (0,0,1,1). The labels are wider here than the original's 90 and 126,
 * which cut "Joan of Arc" and "Genghis Khan" in some languages. Slot s shows frames 1+4s of SLP 50232, label
 * 34928+30s and description 35928+30s (func_002550A0). */
typedef struct {
    int slot;
    int x, y, w, h;
    int lx, ly, lw, lh;
    dc_screen_t target;
} slot_t;
static const slot_t slots[] = {
    {0, 141, 115, 71, 64, 60, 170, 130, 38, DC_SCREEN_CAM_JOAN},
    {1, 408, 340, 71, 59, 400, 316, 108, 18, DC_SCREEN_CAM_SALADIN},
    {2, 466, 167, 77, 89, 420, 244, 130, 38, DC_SCREEN_CAM_GENGHIS},
    {3, 288, 181, 66, 61, 254, 160, 150, 18, DC_SCREEN_CAM_BARBAROSSA},
    {7, 194, 45, 59, 64, 245, 76, 252, 40, DC_SCREEN_TUTORIAL}
};
#define SLOT_COUNT ((int)(sizeof(slots) / sizeof(slots[0])))

/* func_002553E4 stores whether cam8 was opened from the campaign screen at
 * +0x82C; it then shows "Campaign Menu" (11251) instead of "Main Menu". */
static int tutorial_from_campaigns;
static int game_settings_focus = 1;
static int settings_dialog_victory, settings_dialog_mode;
static int civ_dialog_players = 2;

static const char *scenario_names[PS2_MENU_CAMPAIGNS][PS2_MENU_MAX_SCENARIOS];
static int scenario_counts[PS2_MENU_CAMPAIGNS];
static unsigned scenario_completed[PS2_MENU_CAMPAIGNS];

#define ROWS(a) ((int)(sizeof(a) / sizeof(a[0])))

void ps2_menu_set_dialog(int victory, int mode) {
    settings_dialog_victory = victory;
    settings_dialog_mode = mode;
}

/* 385390, and 37ECC0 for the pane of the game settings: a regicide has no
 * victory to choose, and neither it nor a death match has resources. */
int ps2_menu_setting_shown(int victory, int mode, int row) {
    enum { REGICIDE = 1, DEATHMATCH = 2 };
    if(row == 4)
        return mode != REGICIDE && mode != DEATHMATCH;
    if(row == 8)
        return mode != REGICIDE;
    if(row == 9 || row == 10)
        return mode != REGICIDE && victory == row - 2;
    return 1;
}

void ps2_menu_set_dialog_players(int count) {
    civ_dialog_players = count < 2 ? 2 : count > 4 ? 4 : count;
}

static int civ_dialog_item_visible(int choice) {
    return choice >= 12 || choice % 4 < civ_dialog_players;
}

static int settings_dialog_item_visible(int choice) {
    return ps2_menu_setting_shown(settings_dialog_victory, settings_dialog_mode, choice);
}

int ps2_menu_campaign_index(dc_screen_t screen) {
    switch(screen) {
        case DC_SCREEN_CAM_JOAN: return 0;
        case DC_SCREEN_CAM_SALADIN: return 1;
        case DC_SCREEN_CAM_GENGHIS: return 2;
        case DC_SCREEN_CAM_BARBAROSSA: return 3;
        case DC_SCREEN_TUTORIAL: return 4;
        default: return -1;
    }
}

int ps2_menu_campaign_number(dc_screen_t screen) {
    static const int numbers[PS2_MENU_CAMPAIGNS] = {1, 2, 3, 4, 8};
    int c = ps2_menu_campaign_index(screen);
    return c < 0 ? 0 : numbers[c];
}

void ps2_menu_set_scenarios(dc_screen_t screen, const char *const *names, int count) {
    int c = ps2_menu_campaign_index(screen), i;
    if(c < 0)
        return;
    if(names == NULL || count < 0)
        count = 0;
    if(count > PS2_MENU_MAX_SCENARIOS)
        count = PS2_MENU_MAX_SCENARIOS;
    for(i = 0; i < count; ++i)
        scenario_names[c][i] = names[i];
    scenario_counts[c] = count;
}

void ps2_menu_set_completed(dc_screen_t screen, unsigned mask) {
    int c = ps2_menu_campaign_index(screen);
    if(c >= 0)
        scenario_completed[c] = mask;
}

/* func_002561F0: the flag count is func_00344760 (func_00342B60, unlocked
 * scenarios + 1); cam8 always creates 7 flags when that count is positive. */
int ps2_menu_scenario_count(dc_screen_t screen) {
    int c = ps2_menu_campaign_index(screen);
    int number = ps2_menu_campaign_number(screen);
    int cap = ps2_ui_flag_capacity(number);
    int n;
    if(c < 0 || scenario_counts[c] <= 0)
        return 0;
    n = number == 8 ? 7 : scenario_counts[c];
    return n < cap ? n : cap;
}

const char *ps2_menu_scenario_name(dc_screen_t screen, int index) {
    int c = ps2_menu_campaign_index(screen);
    if(c < 0 || index < 0 || index >= scenario_counts[c])
        return NULL;
    return scenario_names[c][index];
}

static const list_row_t *list_rows(dc_screen_t screen, int *count) {
    switch(screen) {
        case DC_SCREEN_MAIN: *count = ROWS(main_rows); return main_rows;
        case DC_SCREEN_MAIN_SINGLE: *count = ROWS(single_rows); return single_rows;
        case DC_SCREEN_MAIN_PLAYER: *count = ROWS(player_rows); return player_rows;
        default: *count = 0; return NULL;
    }
}

int ps2_menu_is_main(dc_screen_t screen) {
    int count;
    return list_rows(screen, &count) != NULL;
}

unsigned ps2_menu_list_title(dc_screen_t screen) {
    switch(screen) {
        case DC_SCREEN_MAIN_SINGLE: return 9500; /* 0x258130 */
        case DC_SCREEN_MAIN_PLAYER: return 9507; /* 0x258558 */
        default: return 0;
    }
}

int ps2_menu_count(dc_screen_t screen) {
    int count;
    if(screen == DC_SCREEN_LANGUAGE)
        return PS2_LANGUAGE_COUNT;
    if(screen == DC_SCREEN_TITLE || screen == DC_SCREEN_PLAYER_SELECT)
        return 1;
    if(list_rows(screen, &count) != NULL)
        return count;
    if(screen == DC_SCREEN_GAME_SETTINGS)
        return SETTINGS_COUNT;
    if(screen == DC_SCREEN_SETTINGS_DIALOG)
        return SETTINGS_DIALOG_COUNT;
    if(screen == DC_SCREEN_CIV_DIALOG)
        return CIV_DIALOG_COUNT;
    if(screen == DC_SCREEN_OPTIONS)
        return OPTIONS_COUNT;
    if(screen == DC_SCREEN_INSTRUCTIONS)
        return INSTRUCTIONS_ROWS + 1;
    if(screen == DC_SCREEN_INSTR_PAD)
        return PS2_INSTR_PAD_CONTROLS + 1;
    if(screen == DC_SCREEN_INSTR_MOUSE)
        return PS2_INSTR_MOUSE_TABS + 1;
    if(screen == DC_SCREEN_INSTR_COMMAND || screen == DC_SCREEN_INSTR_SYSTEM ||
       screen == DC_SCREEN_INSTR_DRAG)
        return 1;
    if(screen == DC_SCREEN_CAMPAIGNS)
        return SLOT_COUNT + 1;
    if(ps2_menu_campaign_index(screen) >= 0)
        return ps2_menu_scenario_count(screen) + 2;
    return 0;
}

static void set_rect(int *r, int x, int y, int w, int h) {
    r[0] = x;
    r[1] = y;
    r[2] = w;
    r[3] = h;
}

static void button(ps2_item_t *out, int x, int y, int w, int h, unsigned label_id) {
    out->kind = PS2_ITEM_BUTTON;
    out->x = x;
    out->y = y;
    out->w = w;
    out->h = h;
    out->label_id = label_id;
    set_rect(out->label, x, y, w, h);
}

int ps2_menu_item(dc_screen_t screen, int choice, ps2_item_t *out) {
    int count = ps2_menu_count(screen);
    const list_row_t *rows;
    if(out == NULL || choice < 0 || choice >= count)
        return -1;
    out->frame = -1;
    out->label_id = 0;
    out->label_text = NULL;
    out->help_id = 0;
    if(screen == DC_SCREEN_PLAYER_SELECT) {
        button(out, 74, 340, ps2_ui_text_width(2, ps2_ui_string(9231)) + 2,
               22, 9231);
        return 0;
    }
    if(screen == DC_SCREEN_TITLE) {
        const char *text = ps2_ui_title_label();
        int height = ps2_ui_font_height(2);
        if(text == NULL || height <= 0)
            return -1;
        /* Bootstrap 143B90 includes both edges of (260,360)..(400,380). */
        button(out, 260, 360, 141, 21, 60000);
        out->label_text = text;
        int width = ps2_ui_text_width(2, text);
        set_rect(out->label, 320 - width / 2, 360, width, height);
        return 0;
    }
    if(screen == DC_SCREEN_LANGUAGE) {
        const char *text = ps2_ui_language_label(ps2_ui_language(), choice + 1);
        int height = ps2_ui_font_height(2);
        if(text == NULL || height <= 0)
            return -1;
        out->kind = PS2_ITEM_LIST;
        out->label_text = text;
        out->w = ps2_ui_text_width(2, text);
        out->h = height;
        out->x = 320 - out->w / 2;
        out->y = 60 + (choice * 2 + 3) * height;
        set_rect(out->label, out->x, out->y, out->w, out->h);
        return 0;
    }
    if(screen == DC_SCREEN_OPTIONS) {
        const int back = choice == OPTIONS_COUNT - 1;
        out->kind = PS2_ITEM_BUTTON;
        out->x = back ? 250 : OPTIONS_X;
        out->y = back ? 378 : OPTIONS_Y + choice * OPTIONS_STEP;
        out->w = back ? 140 : OPTIONS_W;
        out->h = back ? 28 : OPTIONS_STEP - 1;
        out->label_id = options_labels[choice];
        out->help_id = options_help[choice];
        set_rect(out->label, out->x, out->y, out->w, out->h);
        return 0;
    }
    if(screen == DC_SCREEN_INSTRUCTIONS) {
        if(choice == INSTRUCTIONS_ROWS) {
            button(out, 246, 338, 148, 30, 4002);
            return 0;
        }
        out->kind = PS2_ITEM_LIST;
        out->x = 157;
        out->y = 150 + 28 * choice;
        out->w = 327;
        out->h = 22;
        out->label_id = instructions_labels[choice];
        set_rect(out->label, out->x, out->y, out->w, out->h);
        return 0;
    }
    if(screen == DC_SCREEN_INSTR_PAD) {
        if(choice == PS2_INSTR_PAD_CONTROLS) {
            button(out, 246, 404, 148, 30, 4002);
            return 0;
        }
        out->kind = PS2_ITEM_LIST;
        out->x = pad_items[choice].x;
        out->y = pad_items[choice].y;
        out->w = pad_items[choice].w;
        out->h = 22;
        out->label_id = pad_items[choice].label_id;
        if(out->label_id == 0)
            out->label_text = ps2_menu_instruction_text(pad_items[choice].text);
        set_rect(out->label, out->x, out->y, out->w, out->h);
        return 0;
    }
    if(screen == DC_SCREEN_INSTR_MOUSE) {
        if(choice == PS2_INSTR_MOUSE_TABS) {
            button(out, 228, 363, 184, 30, 4002);
            return 0;
        }
        button(out, mouse_items[choice].x, mouse_items[choice].y,
               mouse_items[choice].w, mouse_items[choice].h, 0);
        out->label_text = ps2_menu_instruction_text(mouse_items[choice].text);
        return 0;
    }
    if(screen == DC_SCREEN_INSTR_COMMAND || screen == DC_SCREEN_INSTR_SYSTEM ||
       screen == DC_SCREEN_INSTR_DRAG) {
        button(out, 492, 58, 122, 30, 4002); /* 1DA5AD0 Back */
        return 0;
    }
    if(screen == DC_SCREEN_GAME_SETTINGS) {
        out->kind = PS2_ITEM_BUTTON;
        out->x = settings_rects[choice][0];
        out->y = settings_rects[choice][1];
        out->w = settings_rects[choice][2];
        out->h = settings_rects[choice][3];
        out->label_id = settings_labels[choice];
        set_rect(out->label, out->x, out->y, out->w, out->h);
        return 0;
    }
    if(screen == DC_SCREEN_SETTINGS_DIALOG) {
        out->kind = PS2_ITEM_BUTTON;
        out->x = settings_dialog_rects[choice][0];
        out->y = settings_dialog_rects[choice][1];
        out->w = settings_dialog_rects[choice][2];
        out->h = settings_dialog_rects[choice][3];
        out->label_id = settings_dialog_labels[choice];
        if(!settings_dialog_item_visible(choice))
            out->x = out->y = out->w = out->h = 0;
        set_rect(out->label, out->x, out->y, out->w, out->h);
        return 0;
    }
    if(screen == DC_SCREEN_CIV_DIALOG) {
        out->kind = PS2_ITEM_BUTTON;
        if(choice < 12) {
            out->x = civ_dialog_cols[choice / 4][0];
            out->y = 139 + 33 * (choice % 4);
            out->w = civ_dialog_cols[choice / 4][1];
            out->h = 24;
            out->help_id = civ_dialog_help[choice / 4];
            if(!civ_dialog_item_visible(choice))
                out->x = out->y = out->w = out->h = 0;
        } else if(choice == CIV_DIALOG_TECH) {
            out->x = 158;
            out->y = 397;
            out->w = 49;
            out->h = 30;
            out->help_id = 0x7606;
        } else {
            out->x = choice == 13 ? 235 : 372;
            out->y = 397;
            out->w = 110;
            out->h = 30;
            out->label_id = choice == 13 ? 0x0fa1 : 0x0fa2;
            out->help_id = choice == 13 ? 0 : 0x7596;
        }
        set_rect(out->label, out->x, out->y, out->w, out->h);
        return 0;
    }
    rows = list_rows(screen, &count);
    if(rows != NULL) {
        /* func_002587C0/func_002580F0: vt+0x24(367, 70 + 38i, 224, 34). */
        out->kind = PS2_ITEM_LIST;
        out->x = 367;
        out->y = 70 + 38 * choice;
        out->w = 224;
        out->h = 34;
        set_rect(out->label, out->x, out->y, out->w, out->h);
        out->label_id = rows[choice].label_id;
        out->label_text = rows[choice].label_text;
        out->help_id = rows[choice].help_id;
        return 0;
    }
    if(screen == DC_SCREEN_CAMPAIGNS) {
        if(choice == SLOT_COUNT) {
            button(out, 240, 388, 160, 30, 11241); /* "Main Menu", ESC (0x2CC = 27) */
            return 0;
        }
        out->kind = PS2_ITEM_SLOT;
        out->x = slots[choice].x;
        out->y = slots[choice].y;
        out->w = slots[choice].w;
        out->h = slots[choice].h;
        out->frame = 1 + 4 * slots[choice].slot;
        out->focus_frame = out->frame + 1;
        set_rect(out->label, slots[choice].lx, slots[choice].ly, slots[choice].lw,
                 slots[choice].lh);
        out->label_id = 34928u + 30u * (unsigned)slots[choice].slot;
        out->help_id = 35928u + 30u * (unsigned)slots[choice].slot;
        return 0;
    } else {
        /* func_002553E4: flags, then "Campaign Menu" / "Main Menu" and "Save". */
        int c = ps2_menu_campaign_number(screen);
        int n = ps2_menu_scenario_count(screen);
        if(choice == n) {
            button(out, 220, 388, 200, 30,
                   c == 8 && !tutorial_from_campaigns ? 11252 : 11251);
        } else if(choice == n + 1) {
            button(out, 28, 388, 110, 30, 9290);
        } else {
            int r[8];
            if(ps2_ui_flag_rect(c, choice, r) != 0)
                return -1;
            out->kind = PS2_ITEM_FLAG;
            out->x = r[0];
            out->y = r[1];
            out->w = r[2];
            out->h = r[3];
            /* func_002E7FF0 (frame) / func_002E7F70 (focus frame): cam1..4
             * keep 1+4i; cam8 uses 2+4i for both when func_00342CD0(i) is
             * set, else 1+4i and focus 2+4i. */
            out->frame = 1 + 4 * choice;
            out->focus_frame = out->frame;
            if(c == 8) {
                int ci = ps2_menu_campaign_index(screen);
                if(scenario_completed[ci] & (1u << choice))
                    out->frame += 1;
                out->focus_frame = 2 + 4 * choice;
            }
            /* create_text with string 0x7FFF + 0x872 + 30 (c - 1) + i. */
            out->label_id = 34929u + 30u * (unsigned)(c - 1) + (unsigned)choice;
            /* The original splits the words wider than the label, and the
             * fourth of Genghis Khan touches the second. */
            if(c == 3 && choice == 3)
                r[4] -= 22;
            for(const char *p = ps2_ui_string(out->label_id); *p != '\0';) {
                char word[64];
                const int length = (int)strcspn(p, " \n");
                snprintf(word, sizeof word, "%.*s", length, p);
                if(ps2_ui_text_width(2, word) > r[6]) {
                    const int more = ps2_ui_text_width(2, word) - r[6];
                    r[4] -= more / 2;
                    r[6] += more;
                }
                p += length;
                p += *p != '\0';
            }
            set_rect(out->label, r[4], r[5], r[6], r[7]);
        }
        return 0;
    }
}

static int main_row_of(dc_screen_t screen) {
    switch(screen) {
        case DC_SCREEN_MAIN_SINGLE: return 0;
        case DC_SCREEN_TUTORIAL: return 2;
        case DC_SCREEN_HISTORY: return 3;
        case DC_SCREEN_MAIN_PLAYER: return 4;
        case DC_SCREEN_OPTIONS: return 5;
        case DC_SCREEN_PORT_CREDITS: return 6;
        default: return 0;
    }
}

int ps2_menu_default_focus(dc_screen_t screen) {
    if(screen == DC_SCREEN_LANGUAGE)
        return ps2_ui_language();
    if(screen == DC_SCREEN_CAMPAIGNS)
        return SLOT_COUNT; /* func_00254BB0: func_001F6750(this, 0x96C) */
    if(ps2_menu_campaign_index(screen) >= 0)
        return 0; /* First campaign mission is the initial selection. */
    if(screen == DC_SCREEN_GAME_SETTINGS)
        return SETTINGS_START; /* 3752D0 */
    return 0;
}

int ps2_menu_back(dc_screen_t *screen) {
    dc_screen_t from = *screen;
    if(from == DC_SCREEN_MAIN || from == DC_SCREEN_LANGUAGE ||
       from == DC_SCREEN_TITLE || from == DC_SCREEN_PLAYER_SELECT)
        return 0;
    if(from == DC_SCREEN_GAME_SETTINGS) {
        *screen = DC_SCREEN_MAIN_SINGLE;
        return game_settings_focus;
    }
    if(from == DC_SCREEN_SETTINGS_DIALOG) {
        *screen = DC_SCREEN_GAME_SETTINGS;
        return 1;
    }
    if(from == DC_SCREEN_CIV_DIALOG) {
        *screen = DC_SCREEN_GAME_SETTINGS;
        return 4;
    }
    if(from == DC_SCREEN_INSTRUCTIONS) {
        *screen = DC_SCREEN_OPTIONS;
        return 0;
    }
    if(instruction_row_of(from) >= 0) {
        *screen = DC_SCREEN_INSTRUCTIONS; /* 1DA5850 refocuses the page's row */
        return instruction_row_of(from);
    }
    if(ps2_menu_campaign_index(from) >= 0 &&
       (from != DC_SCREEN_TUTORIAL || tutorial_from_campaigns)) {
        *screen = DC_SCREEN_CAMPAIGNS;
        return ps2_menu_default_focus(*screen);
    }
    *screen = DC_SCREEN_MAIN;
    return main_row_of(from);
}

ps2_menu_action_t ps2_menu_activate(dc_screen_t *screen, int choice, int *request) {
    int count = ps2_menu_count(*screen);
    if(request != NULL)
        *request = DC_REQUEST_NONE;
    if(choice < 0 || choice >= count)
        return PS2_MENU_INVALID;
    switch(*screen) {
        case DC_SCREEN_TITLE:
            *screen = DC_SCREEN_PLAYER_SELECT;
            return PS2_MENU_NAVIGATE;
        case DC_SCREEN_LANGUAGE:
            if(request != NULL)
                *request = DC_REQUEST_LANGUAGE_SELECTED;
            return PS2_MENU_REQUEST;
        case DC_SCREEN_MAIN: {
            static const dc_screen_t targets[] = {
                DC_SCREEN_MAIN_SINGLE, DC_SCREEN_COUNT, DC_SCREEN_TUTORIAL,
                DC_SCREEN_HISTORY, DC_SCREEN_MAIN_PLAYER, DC_SCREEN_OPTIONS,
                DC_SCREEN_PORT_CREDITS};
            if(targets[choice] == DC_SCREEN_COUNT)
                return PS2_MENU_MULTIPLAYER;
            if(targets[choice] == DC_SCREEN_TUTORIAL)
                tutorial_from_campaigns = 0;
            *screen = targets[choice];
            return *screen == DC_SCREEN_HISTORY        ? PS2_MENU_HISTORY
                   : *screen == DC_SCREEN_PORT_CREDITS ? PS2_MENU_PORT_CREDITS
                                                       : PS2_MENU_NAVIGATE;
        }
        case DC_SCREEN_MAIN_SINGLE:
            if(choice == 0) {
                *screen = DC_SCREEN_CAMPAIGNS;
                return PS2_MENU_NAVIGATE;
            }
            if(choice == count - 1) {
                ps2_menu_back(screen);
                return PS2_MENU_NAVIGATE;
            }
            if(choice >= 1 && choice <= 3) {
                game_settings_focus = choice;
                *screen = DC_SCREEN_GAME_SETTINGS;
                return PS2_MENU_GAME_MODE;
            }
            return PS2_MENU_SAVED_GAMES;
        case DC_SCREEN_GAME_SETTINGS:
            if(choice > 0 && choice < 4)
                return PS2_MENU_OPEN_SETTINGS;
            if(choice >= 4 && choice < 8) {
                if(choice - 4 >= civ_dialog_players)
                    return PS2_MENU_INVALID;
                *screen = DC_SCREEN_CIV_DIALOG;
                return PS2_MENU_OPEN_CIVS;
            }
            if(choice == 0)
                return PS2_MENU_INVALID;
            if(choice == SETTINGS_START)
                return PS2_MENU_START_GAME;
            if(choice == SETTINGS_RESET)
                return PS2_MENU_RESET_SETTINGS;
            if(choice == SETTINGS_SAVE)
                return PS2_MENU_SAVE_SETTINGS;
            ps2_menu_back(screen);
            return PS2_MENU_NAVIGATE;
        case DC_SCREEN_SETTINGS_DIALOG:
            if(choice < SETTINGS_DIALOG_COUNT - 2 &&
               settings_dialog_item_visible(choice))
                return PS2_MENU_SETTING;
            if(choice < SETTINGS_DIALOG_COUNT - 2)
                return PS2_MENU_INVALID;
            ps2_menu_back(screen);
            return choice == SETTINGS_DIALOG_COUNT - 2
                       ? PS2_MENU_APPLY_SETTINGS
                       : PS2_MENU_CANCEL_SETTINGS;
        case DC_SCREEN_CIV_DIALOG:
            if(choice < CIV_DIALOG_TECH)
                return civ_dialog_item_visible(choice) ? PS2_MENU_SETTING
                                                       : PS2_MENU_INVALID;
            if(choice == CIV_DIALOG_TECH)
                return PS2_MENU_TECH_TREE;
            ps2_menu_back(screen);
            return choice == 13 ? PS2_MENU_APPLY_SETTINGS
                                : PS2_MENU_CANCEL_SETTINGS;
        case DC_SCREEN_OPTIONS:
            if(choice == 0) {
                *screen = DC_SCREEN_INSTRUCTIONS;
                return PS2_MENU_NAVIGATE;
            }
            if(choice == 1)
                return PS2_MENU_HOTKEYS;
            if(choice < OPTIONS_COUNT - 1)
                return PS2_MENU_SETTING;
            ps2_menu_back(screen);
            return PS2_MENU_NAVIGATE;
        case DC_SCREEN_INSTRUCTIONS:
            if(choice < INSTRUCTIONS_ROWS)
                *screen = instructions_pages[choice];
            else
                ps2_menu_back(screen);
            return PS2_MENU_NAVIGATE;
        case DC_SCREEN_INSTR_PAD:
        case DC_SCREEN_INSTR_MOUSE:
            if(choice < count - 1)
                return PS2_MENU_INVALID; /* Controls only show their text. */
            ps2_menu_back(screen);
            return PS2_MENU_NAVIGATE;
        case DC_SCREEN_INSTR_COMMAND:
        case DC_SCREEN_INSTR_SYSTEM:
        case DC_SCREEN_INSTR_DRAG:
            ps2_menu_back(screen);
            return PS2_MENU_NAVIGATE;
        case DC_SCREEN_MAIN_PLAYER:
            if(choice == count - 1) {
                ps2_menu_back(screen);
                return PS2_MENU_NAVIGATE;
            }
            return PS2_MENU_PLAYER;
        case DC_SCREEN_PLAYER_SELECT:
            return PS2_MENU_PLAYER;
        case DC_SCREEN_CAMPAIGNS:
            if(choice == SLOT_COUNT) {
                ps2_menu_back(screen);
            } else {
                *screen = slots[choice].target;
                if(*screen == DC_SCREEN_TUTORIAL)
                    tutorial_from_campaigns = 1;
            }
            return PS2_MENU_NAVIGATE;
        default: {
            int n = ps2_menu_scenario_count(*screen);
            if(choice < n)
                return PS2_MENU_SCENARIO;
            if(choice == n) {
                ps2_menu_back(screen);
                return PS2_MENU_NAVIGATE;
            }
            return PS2_MENU_PLAYER; /* Save: 255990 opens 33DAF0(2), as 2591A0 does */
        }
    }
}

static int inside(int x, int y, int rx, int ry, int rw, int rh) {
    return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}

int ps2_menu_hit(dc_screen_t screen, int x, int y) {
    int i, count = ps2_menu_count(screen);
    ps2_item_t item;
    for(i = 0; i < count; ++i)
        if(!(screen == DC_SCREEN_GAME_SETTINGS && (i == 0 || i == 2 || i == 3)) &&
           ps2_menu_item(screen, i, &item) == 0 &&
           inside(x, y, item.x, item.y, item.w, item.h))
            return i;
    if(screen == DC_SCREEN_MAIN)
        for(i = 0; i < PS2_MAIN_PICTURES; ++i) {
            const ps2_picture_t *p = &ps2_main_pictures[i];
            if(inside(x, y, p->x, p->y, p->w, p->h))
                return i;
        }
    return -1;
}

/* Neighbour in a closed chain, as 1F6B40 links the controls. */
static int chain_step(const int *chain, int count, int current, int step) {
    for(int i = 0; i < count; ++i)
        if(chain[i] == current)
            return chain[(i + step + count) % count];
    return current;
}

/* 381DB0: each player's row and the bottom buttons are chains; so is every
 * column, the civilizations closing with OK, colours and teams with Cancel.
 * The tree icon sits between the last and the first civilization. */
static int civ_dialog_move(int current, menu_direction_t direction) {
    const int step = direction == MENU_UP || direction == MENU_LEFT ? -1 : 1;
    int chain[5], n = 0;
    if(direction == MENU_LEFT || direction == MENU_RIGHT) {
        for(int i = current < 12 ? current % 4 : 12; i < (current < 12 ? 12 : 15);
            i += current < 12 ? 4 : 1)
            chain[n++] = i;
    } else if(current == CIV_DIALOG_TECH) {
        return step < 0 ? civ_dialog_players - 1 : 0;
    } else {
        const int column = current < 12 ? current / 4 : current == 13 ? 0 : 1;
        for(int i = 0; i < civ_dialog_players; ++i)
            chain[n++] = column * 4 + i;
        chain[n++] = column == 0 ? 13 : 14;
    }
    return chain_step(chain, n, current, step);
}

/* 384960: one column with Team Together, All Techs and OK under it. Lock Teams
 * and Cancel are beside it, between its last row and its first. */
static int settings_dialog_move(int current, menu_direction_t direction) {
    enum { TOGETHER = 11, TECHS, LOCK, OK, CANCEL };
    const int step = direction == MENU_UP ? -1 : 1;
    int chain[SETTINGS_DIALOG_COUNT], n = 0;
    if(direction == MENU_LEFT || direction == MENU_RIGHT)
        return current == OK ? CANCEL : current == CANCEL ? OK :
               current == TOGETHER ? LOCK : current == LOCK ? TOGETHER : current;
    for(int i = 0; i < TOGETHER; ++i)
        if(settings_dialog_item_visible(i))
            chain[n++] = i;
    if(current == LOCK)
        return direction == MENU_UP ? chain[n - 1] : CANCEL;
    if(current == CANCEL)
        return direction == MENU_UP ? LOCK : chain[0];
    chain[n++] = TOGETHER;
    chain[n++] = TECHS;
    chain[n++] = OK;
    return chain_step(chain, n, current, step);
}

/* 37C970: the table is over Start and the settings are over Reset. */
static int game_settings_move(int current, menu_direction_t direction) {
    static const int row[] = {SETTINGS_SAVE, SETTINGS_START, SETTINGS_CANCEL, SETTINGS_RESET};
    if(direction == MENU_LEFT || direction == MENU_RIGHT)
        return current == 1 ? 4 : current == 4 ? 1 :
               chain_step(row, 4, current, direction == MENU_LEFT ? -1 : 1);
    return current == 1 ? SETTINGS_RESET : current == 4 ? SETTINGS_START :
           current == SETTINGS_RESET || current == SETTINGS_CANCEL ? 1 : 4;
}

int ps2_menu_steps(dc_screen_t screen, int choice) {
    if(screen == DC_SCREEN_SETTINGS_DIALOG)
        return choice < 11;
    return screen == DC_SCREEN_OPTIONS && choice > 2 && choice < OPTIONS_COUNT - 1;
}

int ps2_menu_move(dc_screen_t screen, int current, menu_direction_t direction) {
    int best = current, best_score = 0x7fffffff, i, count = ps2_menu_count(screen);
    ps2_item_t from, to;
    if(screen == DC_SCREEN_LANGUAGE) {
        if(current < 0 || current >= PS2_LANGUAGE_COUNT)
            return ps2_menu_default_focus(screen);
        if(direction == MENU_UP)
            return (current + 4) % PS2_LANGUAGE_COUNT;
        if(direction == MENU_DOWN)
            return (current + 1) % PS2_LANGUAGE_COUNT;
        return current;
    }
    if((screen == DC_SCREEN_GAME_SETTINGS && current == 0) ||
       (screen == DC_SCREEN_SETTINGS_DIALOG &&
        !settings_dialog_item_visible(current)) ||
       (screen == DC_SCREEN_CIV_DIALOG && !civ_dialog_item_visible(current)))
        return ps2_menu_default_focus(screen);
    if(screen == DC_SCREEN_CIV_DIALOG)
        return civ_dialog_move(current, direction);
    if(screen == DC_SCREEN_SETTINGS_DIALOG)
        return settings_dialog_move(current, direction);
    if(screen == DC_SCREEN_GAME_SETTINGS)
        return game_settings_move(current, direction);
    if(ps2_menu_item(screen, current, &from) != 0)
        return count > 0 ? 0 : current;
    for(i = 0; i < count; ++i) {
        int dx, dy, along, across, score;
        if(i == current || ps2_menu_item(screen, i, &to) != 0)
            continue;
        dx = (to.x + to.w / 2) - (from.x + from.w / 2);
        dy = (to.y + to.h / 2) - (from.y + from.h / 2);
        switch(direction) {
            case MENU_UP: along = -dy; across = dx; break;
            case MENU_DOWN: along = dy; across = dx; break;
            case MENU_LEFT: along = -dx; across = dy; break;
            default: along = dx; across = dy; break;
        }
        if(along <= 0)
            continue;
        score = along + 2 * (across < 0 ? -across : across);
        if(score < best_score) {
            best_score = score;
            best = i;
        }
    }
    return best;
}
