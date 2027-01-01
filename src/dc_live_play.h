#ifndef AOE2DC_DC_LIVE_PLAY_H
#define AOE2DC_DC_LIVE_PLAY_H

#include <stdint.h>
#include "ps2_campaign.h"
#include "ps2_live_world.h"
#include "ps2_live_save.h"
#include "dc_kcet_hal.h"
#include "dc_video.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    DC_LIVE_SCREEN_W = 640,
    /* Native PS2 playfield height, letterboxed into the 640x480 output. */
    DC_LIVE_SCREEN_H = 448,
    DC_LIVE_PRESENT_Y = 16,
    DC_LIVE_OUTPUT_H = 480,
    DC_LIVE_TEX_W = 1024
};

typedef enum {
    DC_LIVE_DIALOG_NONE,
    DC_LIVE_DIALOG_MENU,
    DC_LIVE_DIALOG_OBJECTIVES,
    DC_LIVE_DIALOG_QUIT,
    DC_LIVE_DIALOG_TIME,
    DC_LIVE_DIALOG_MESSAGES,
    DC_LIVE_DIALOG_RESTART,
    DC_LIVE_DIALOG_OPTIONS,
    DC_LIVE_DIALOG_MEMORY,
    DC_LIVE_DIALOG_DIPLOMACY,
    DC_LIVE_DIALOG_GROUPING,
    DC_LIVE_DIALOG_SHORTCUTS,
    DC_LIVE_DIALOG_ERROR,
    DC_LIVE_DIALOG_SCREEN,
    DC_LIVE_DIALOG_WAITING, /* for the other player, 1108 */
    DC_LIVE_DIALOG_NET_END, /* there is nobody to play with any more: why */
    DC_LIVE_DIALOG_SAVE_OPTIONS, /* 1DA1350: "Save settings?" after OK */
    DC_LIVE_DIALOG_SAVE_FAILED,  /* and why they were not */
    DC_LIVE_DIALOG_VIDEO         /* to keep the new resolution or not */
} dc_live_dialog_t;

enum { DC_LIVE_MINIMAP_NORMAL, DC_LIVE_MINIMAP_COMBAT, DC_LIVE_MINIMAP_ECONOMY };

typedef struct {
    dc_live_dialog_t dialog;
    int selected;
    int direct;         /* opened with a key: leaving it is leaving the menu */
    int message_scroll; /* entries skipped from the newest end */
    dc_options_t options, original_options;
    int screen_x, screen_y;  /* 1D9EEC0 +82C: what its Cancel puts back */
    uint32_t screen_hold_ms; /* 0: no arrow held */
    dc_video_ask_t video_ask;
    int video_left; /* seconds */
    int player_count, players[4];
    int slider_drag_row, slider_drag_x, slider_drag_thumb;
    int slider_mode;   /* 2146F0 part: 1/2 arrows, 3 thumb, 4/5 page areas */
    int slider_inside; /* +0x170: pointer still over the pressed part */
    int slider_repeat; /* +0x17C: 0 idle, 1 initial delay, 2 repeating */
    int slider_mouse_x, slider_mouse_y;
    uint32_t slider_repeat_ms; /* +0x180 2261C0 stamp */
    uint32_t playtime_ms; /* 2261C0 snapshot, not simulated world time. */
    uint32_t played_ms;   /* what the PlayTime Dialog says, 1D9EB20 */
    int group_mode, group_number;
    uint8_t group_present[9];
    uint8_t shortcut_enabled[23];
    int show_building_counts;
    uint8_t has_hints, hints; /* 1D98080: the objectives have two tabs; the second is open */
    int16_t text_scroll, text_max; /* its first line shown and the last one it can be */
    unsigned help_id; /* the open help of a right click, 0 for none */
    int help_x, help_y;
    int minimap_mode; /* minimap+194, DC_LIVE_MINIMAP_... */
    int speed_locked; /* 1DA0870: the list of the speed is grey */
    int net;          /* with somebody else: 1880E0 has Resign instead of Restart */
    unsigned net_text; /* of DC_LIVE_DIALOG_NET_END */
    int save_text;     /* of DC_LIVE_DIALOG_SAVE_FAILED */
    /* 1DA9510, the diplomacy panel. Its orders go out together with OK. */
    struct {
        uint8_t stance[4], self[4], playing[4];
        int popup;           /* row whose three stances are shown, or -1 */
        int market, locked, allied;
        float rate, have[4]; /* wood, food, gold, stone, as the buttons */
        float spent[4], tribute[4][4];
    } diplomacy;
    uint8_t error_input_ready, error_buttons;
} dc_live_menu_t;

enum {
    DC_LIVE_MENU_ERROR_EXIT = -1,
    DC_LIVE_MENU_CONTINUE,
    DC_LIVE_MENU_EXIT,
    DC_LIVE_MENU_RESTART,
    DC_LIVE_MENU_APPLY_OPTIONS,
    DC_LIVE_MENU_CONTROL_GROUP,
    DC_LIVE_MENU_SHORTCUT,
    DC_LIVE_MENU_BUILDING_COUNTS,
    DC_LIVE_MENU_SAVE_GAME, /* the three buttons of the memory card dialog */
    DC_LIVE_MENU_LOAD_GAME,
    DC_LIVE_MENU_DELETE_GAME,
    DC_LIVE_MENU_DIPLOMACY, /* its OK button */
    DC_LIVE_MENU_INSTRUCTIONS, /* row 0 of the options, 1DA1350 */
    DC_LIVE_MENU_HOTKEYS,      /* row 1, 25A9E0 */
    DC_LIVE_MENU_SAVE_OPTIONS  /* with the player, in the VMU */
};

/* Items of the diplomacy panel: 5 for each player (stance and the four
 * tributes), these, and the three stances of the open list. */
enum {
    DC_LIVE_DIPLOMACY_ALLIED = 20,
    DC_LIVE_DIPLOMACY_OK,
    DC_LIVE_DIPLOMACY_CLEAR,
    DC_LIVE_DIPLOMACY_CANCEL,
    DC_LIVE_DIPLOMACY_LIST, /* enemy, neutral, ally */
    DC_LIVE_DIPLOMACY_ITEMS = DC_LIVE_DIPLOMACY_LIST + 3
};

/* Device-independent menu transitions, shared by controller/mouse and host
 * tests. EXIT/RESTART are requests; these functions do not destroy a world. */
int dc_live_menu_activate(dc_live_menu_t *menu);
void dc_live_menu_back(dc_live_menu_t *menu);
/* Fatal errors cannot resume the damaged world or become a game result. */
void dc_live_menu_error(dc_live_menu_t *menu);
/* Text shown by a right click on a row, 0 for none. */
unsigned dc_live_menu_help(int dialog, int row);
/* Finds out how far the text of the objectives scrolls. */
void dc_live_menu_measure(dc_live_menu_t *menu, const ps2_live_world_t *world);
/* First poll captures held buttons; only a later press can acknowledge. */
int dc_live_menu_error_input(dc_live_menu_t *menu, int confirm_held,
                             int mouse_held, int pointer_hit);
int dc_live_play_render_error(uint16_t *fb, int stride, int width, int height,
                              const char *error);
/* First renderer diagnostic from the last composed frame; empty on success. */
const char *dc_live_play_last_render_error(void);
/* A fresh A press or click on OK acknowledges the error before returning. */
void dc_live_play_show_error(const char *error);
void dc_live_menu_open(dc_live_menu_t *menu, const ps2_live_world_t *world,
                       const dc_options_t *options);
void dc_live_menu_adjust(dc_live_menu_t *menu, int delta);
/* Adjust Screen: repeats the chosen arrow while its button is held. */
void dc_live_menu_hold(dc_live_menu_t *menu, int held, uint32_t now_ms);
enum { DC_LIVE_DOUBLE_CLICK_MS = 250 };
/* Tiles a second of the view, for an option of 0 to 100. */
float dc_live_play_scroll_rate(int position, int vertical);

/* Time of the world for a frame, at a DC_GAME_SPEED_; rest starts at 0.
 * 344120: the normal speed is 2, two seconds of the world in a real one. */
enum { DC_LIVE_SPEED_NORMAL = 2 };
uint32_t dc_live_play_step_ms(uint32_t dt_ms, int speed, uint32_t *rest);
/* Real ms of the step due in this frame, 0 for none; waited: kept by the caller. */
uint32_t dc_live_play_due_ms(uint32_t frame_ms, uint32_t *waited);
/* world+10 and world+14: when it was opened, and the time of the saved game. */
typedef struct {
    uint32_t start_ms, before_ms;
} dc_live_played_t;
uint32_t dc_live_played_ms(const dc_live_played_t *played, uint32_t now_ms);
uint32_t dc_live_played_save(dc_live_played_t *played, uint32_t now_ms);
void dc_live_menu_open_grouping(dc_live_menu_t *menu,
                                const ps2_live_world_t *world,
                                const dc_options_t *options);
/* The dialogs with a key of their own, which come back to the game. */
void dc_live_menu_open_dialog(dc_live_menu_t *menu, const ps2_live_world_t *world,
                              const dc_options_t *options, dc_live_dialog_t dialog);
/* Shared pointer geometry, including the original grouping keypad. */
int dc_live_menu_hit(const dc_live_menu_t *menu, int x, int y);
void dc_live_menu_move(dc_live_menu_t *menu, int dx, int dy);
void dc_live_menu_open_shortcuts(dc_live_menu_t *menu,
                                 const ps2_live_world_t *world,
                                 const dc_options_t *options);
/* Dispatches the verified 1D9CC70/2460D0 building and centre-selection actions.
 * Building-count visibility uses its own menu request. */
int dc_live_menu_apply_shortcut(const dc_live_menu_t *menu,
                                ps2_live_world_t *world);
/* 1DAC350: the stances that changed, the allied victory and the tributes. */
int dc_live_menu_apply_diplomacy(const dc_live_menu_t *menu, ps2_live_world_t *world);
/* Original slider pointer handling (2146F0/214900/213FF0/214EB0): arrows and
 * page areas step on press and auto-repeat while held; the thumb drags.
 * Returns 1 while consuming the pointer, including release outside the
 * control; changes only the options draft. */
int dc_live_menu_drag_slider(dc_live_menu_t *menu, int x, int y,
                             int pressed, int held, uint32_t now_ms);

/* 2FC780 waits this long after the victory/defeat text before leaving. */
enum { DC_LIVE_OUTCOME_DELAY_MS = 5001 };

/* Snapshot of the finished game's players (names, colours, status, score)
 * for the Achievements screen; names follow the diplomacy dialog rules. */
void dc_live_play_capture_summary(const ps2_live_world_t *w, ps2_score_summary_t *out);
/* Summary left by the last non-campaign game that reached victory/defeat,
 * or NULL. Cleared by dc_live_play_clear_summary(). */
const ps2_score_summary_t *dc_live_play_summary(void);
void dc_live_play_clear_summary(void);

/* Pointer edge scrolling: sets *dx and *dy to -1, 0 or 1 when the cursor rests
 * within the scroll margin of a screen border (left/right, top/bottom). */
/* 21EAF0: pixels a second of the pointer for an axis of the stick, -128..127. */
float dc_live_play_stick(int axis);
/* 21F090: the same for the cross, on a controller without a stick. */
float dc_live_play_cross(int less, int more);
void dc_live_play_edge_scroll(int x, int y, int *dx, int *dy);

/* Intersects the same pixel-snapped triangles and draw order as the terrain.
 * Returns -1 on invalid map/input, 0 when the pointer is outside the map,
 * or 1 with the visible terrain coordinate. */
int dc_live_play_pick_terrain(const ps2_scn_map_t *map, float cam_x,
                              float cam_y, int cursor_x, int cursor_y,
                              float *out_x, float *out_y);

/* Inverse minimap diamond, clamped to valid map coordinates. Same return
 * convention as terrain picking; does not change the camera. */
int dc_live_play_pick_minimap(const ps2_scn_map_t *map, int x, int y,
                              float *out_x, float *out_y);
/* 1 if consumed inside the diamond (even with no selection), 0 outside,
 * -1 on invalid input/order failure. */
int dc_live_play_order_minimap(ps2_live_world_t *w, int x, int y);
/* Native 1A2DC0/1A2EF0 row matrix, 1A4960 projection and 1A5010 picking.
 * Picking returns tile centres, 0 outside, or a diagnosed -1. */
int dc_live_play_native_minimap_project(const ps2_scn_map_t *map,
                                         float x, float y, int *px, int *py);
int dc_live_play_native_minimap_pick(const ps2_scn_map_t *map,
                                      int px, int py, float *x, float *y);
/* 307640 timed, double-outline event markers, using the native interface
 * palette and the unscaled panel clock. Returns 0 or a diagnosed -1. */
int dc_live_play_draw_minimap_events(const ps2_live_world_t *w,
                                      const uint16_t *palette, uint16_t *fb,
                                      int stride, int fb_w, int fb_h);

/* Pixel hit-test of the visible object sprites, using their draw order,
 * frame, hotspot, mirror and deltas. Does not consume animation sounds.
 * Returns -1 on error, 0 for no object, 1 with an object (annex -> parent). */
int dc_live_play_pick_object_host(const ps2_live_world_t *w, const char *data_path,
                                  float cam_x, float cam_y, int x, int y,
                                  ps2_object_t **out);

/* What a press at x,y is meant for: up to 15 pixels away, and units before
 * buildings. 322910 gathers, 30DDB0 scores. */
/* 32D400: what the left button selects. Pressed again on the same place,
 * previous gives way to the next one below. */
int dc_live_play_pick_unit_host(const ps2_live_world_t *w, const char *data_path, float cam_x,
                                float cam_y, int x, int y,
                                const ps2_object_t *previous, ps2_object_t **out);
/* 322910: all that is near x,y in the order in which it is tried, with levels. */
int dc_live_play_near_host(const ps2_live_world_t *w, const char *data_path, float cam_x,
                           float cam_y, int x, int y, ps2_object_t *objects[64], int levels[64]);
/* 30A7F0: the target of a button that waits for one (DC_LIVE_TARGET_*), NULL for
 * none of its task; place changes when only where the target is matters. */
int dc_live_play_pick_mode_host(ps2_live_world_t *w, const char *data_path, float cam_x,
                                float cam_y, int x, int y, int mode, ps2_object_t **out,
                                float place[2]);

/* 31EEC0 and 32CBA0: what an order had as its target under the pointer still is
 * for 300 ms and 20 pixels after losing it, with the same selection. */
typedef struct {
    uint32_t mark;
    int32_t id, hot;
    int on, x, y;
    uint64_t ms;
} dc_live_target_t;
void dc_live_play_keep_target(dc_live_target_t *last, const ps2_live_world_t *w, int32_t id,
                              int ordered, int x, int y, uint64_t now);
ps2_object_t *dc_live_play_last_target(const dc_live_target_t *last, const ps2_live_world_t *w,
                                       int x, int y, uint64_t now);

/* 32DA90: what the selection has most to do with. */
int dc_live_play_pick_order_host(ps2_live_world_t *w, const char *data_path, float cam_x,
                                 float cam_y, int x, int y, ps2_object_t **out);

typedef struct {
    float world_x, world_y;
    int16_t points[4][2];
} dc_live_build_preview_t;

/* 1C84B0 grid alignment and 2D5F70 footprint, shared by preview and click.
 * 1 = playfield candidate, 0 = pointer over UI, -1 = diagnosed invalid data. */
int dc_live_play_build_preview(const ps2_live_world_t *w, int16_t master_id,
                               float cam_x, float cam_y, int cursor_x,
                               int cursor_y, dc_live_build_preview_t *out);

enum { DC_LIVE_COMMAND_PAGE_SIZE = PS2_LIVE_GRID };

typedef struct {
    int page;    /* PS2_LIVE_PANEL_ */
    int cursor, total, player;
    int confirm; /* asking whether to destroy the selected object */
    int waiting; /* 1 + the building or DC_LIVE_TARGET_ that waits for a click, or 0 */
    int notice;  /* string of why the last button did not do it all, or 0 */
    int32_t selected_id;
    int8_t slots[PS2_LIVE_GRID]; /* where each button is; -1 - slot when it is off */
} dc_live_commands_t;

/* The buttons of the panel in the order of their places, for the pointer, the
 * pad and the keys. Selection changes go back to the first page; a button that
 * is off or gone returns 0. The output holds DC_LIVE_COMMAND_PAGE_SIZE. */
void dc_live_commands_wait(dc_live_commands_t *view, int build_master_id);
int dc_live_commands_list(const ps2_live_world_t *w, dc_live_commands_t *view,
                          ps2_live_cmd_t *out);
int dc_live_commands_move(const ps2_live_world_t *w, dc_live_commands_t *view,
                          int delta);
int dc_live_commands_hit(const dc_live_commands_t *view, int x, int y);
int dc_live_play_first_button(const dc_live_commands_t *view, int *px, int *py);
/* build_master_id >= 0 places that building; these wait for a target click. */
enum { DC_LIVE_TARGET_GARRISON = -2, DC_LIVE_TARGET_UNLOAD = -3,
       DC_LIVE_TARGET_PATROL = -4, DC_LIVE_TARGET_GROUND = -5,
       DC_LIVE_TARGET_GUARD = -6, DC_LIVE_TARGET_FOLLOW = -7,
       DC_LIVE_TARGET_HEAL = -8, DC_LIVE_TARGET_CONVERT = -9,
       DC_LIVE_TARGET_GATHER = -10, DC_LIVE_TARGET_SIGNAL = -11,
       DC_LIVE_TARGET_REPAIR = -12,
       DC_LIVE_PROMPT_SITE = -50, DC_LIVE_PROMPT_WALL = -51 /* only for the prompt */ };
/* 208000 and 208110: the view goes to another place faster in the middle of the
 * way than at its ends. 1 while it moves. */
typedef struct {
    float x0, y0, dx, dy, length, done; /* tiles */
} dc_live_glide_t;
void dc_live_play_glide_start(dc_live_glide_t *g, float cam_x, float cam_y, float x, float y);
int dc_live_play_glide(dc_live_glide_t *g, float seconds, float *cam_x, float *cam_y);
/* While a wall or gate waits for its place: a wall is drawn from where the
 * button goes down to where it comes up (30D290), a gate turns with the walls
 * under the pointer. 1 the click is used, 0 not, -1 error. */
typedef struct {
    int active, x0, y0, x1, y1; /* tiles */
} dc_live_wall_t;
int dc_live_play_wall_input(ps2_live_world_t *w, dc_live_wall_t *wall, int16_t *master_id,
                            float cam_x, float cam_y, int x, int y, int pressed, int held,
                            int again);
/* What the button waits for, a string id. */
int dc_live_play_target_prompt(int mode);
/* The minimap serves for the gather point and the signal (309B40). 1 used,
 * 0 not on it or not for this mode, -1 error. */
int dc_live_play_target_minimap(ps2_live_world_t *w, int mode, int x, int y);
/* Actions 0x12 and 0x71 over a unit button: 1 or 5 more, or fewer when
 * negative. How many; 0 also when `hit` is not one of those buttons. */
int dc_live_commands_queue(ps2_live_world_t *w, dc_live_commands_t *view,
                           int hit, int quantity);
/* Mode 0x6D of 30A7F0: with `more` the click is one point more, nine at most,
 * and the last one gives the order. 2 a point, 1 ordered, 0 refused, -1 error. */
typedef struct {
    int count;
    float at[PS2_LIVE_PATROL_POINTS - 1][2];
} dc_live_patrol_t;
int dc_live_play_patrol(ps2_live_world_t *w, dc_live_patrol_t *patrol, float x, float y,
                        int more);
/* 32BF70: Shift and the right button keep a point to go through before the
 * place of the next order, with a mark. 0 when nobody took it. */
int dc_live_play_waypoint(ps2_live_world_t *w, float x, float y);
/* 328D50: the same on the minimap. 1 on it, 0 outside, -1 error. */
int dc_live_play_waypoint_minimap(ps2_live_world_t *w, int x, int y);
/* dc_live_play_patrol with a click on the minimap; -2 outside of it. */
int dc_live_play_patrol_minimap(ps2_live_world_t *w, dc_live_patrol_t *patrol, int x, int y,
                                int more);
/* 252D80: moves the pointer from a button to the next one. 0 over the map. */
typedef enum {
    DC_LIVE_JUMP_UP, DC_LIVE_JUMP_DOWN, DC_LIVE_JUMP_RIGHT, DC_LIVE_JUMP_LEFT
} dc_live_jump_t;
int dc_live_play_jump(const dc_live_commands_t *view, dc_live_jump_t direction, int *px,
                      int *py);
/* The click that follows. 1 ordered, 0 refused, -1 error. */
int dc_live_play_order_target(ps2_live_world_t *w, int mode, ps2_object_t *target,
                              float x, float y);
int dc_live_commands_activate(ps2_live_world_t *w, dc_live_commands_t *view,
                              int hit, int16_t *build_master_id);

/* Host tests: emulates a console with `bytes` for raw SLPs, decoded frames and
 * terrain textures, evicting the least recently used. 0 = no limit. */
void dc_live_play_set_cache_limit_host(size_t bytes);
void dc_live_play_set_cache_pool_host(int segments);

/* Renders one live isometric frame (terrain, fog, sorted DRS SLP objects,
 * selection/HP overlays and HUD) into RGB565 fb16.
 * Uses the owned sprite lists and consumes their pending animation sounds,
 * including f19 reset, as in 183CC0. Not a side-effect-free snapshot.
 * Returns 0 on success, -1 on invalid args/data error. */
int dc_live_play_render_host(const ps2_live_world_t *w, const char *data_path,
                             float cam_x, float cam_y, uint16_t *fb16,
                             int fb_w, int fb_h, int stride);
int dc_live_play_render_menu_host(const ps2_live_world_t *w, const char *data_path,
                                  float cam_x, float cam_y, uint16_t *fb16,
                                  int fb_w, int fb_h, int stride,
                                  const dc_live_menu_t *menu);
/* Same frame with the object panel in the narrow (0, state 2) or wide
 * (1, state 0) layout toggled by the 0xAD HUD button; -1 means no
 * pressed cell. */
/* Host render with the 2F57F0 notification window holding `count` icons. */
int dc_live_play_render_alerts_host(const ps2_live_world_t *w,
                                    const char *data_path, float cam_x,
                                    float cam_y, uint16_t *fb16, int fb_w,
                                    int fb_h, int stride,
                                    const ps2_live_alert_icon_t *alerts,
                                    int count);
/* The game as the player sees it with the pointer somewhere: its help, short
 * or whole, the statistics and the review of old messages. */
typedef struct {
    int cursor_x, cursor_y, wide, minimap_mode;
    int order;          /* DC_LIVE_TARGET_*, or 0 */
    int whole;          /* Y held */
    int stats;          /* shortcut 17 */
    int review;         /* first message + 1, or 0 */
    int menu_lit;       /* the other picture of the Menu button */
    int paused;         /* with the keyboard */
    const ps2_object_t *target; /* object under the pointer */
    const dc_live_commands_t *commands; /* a button chosen with the pad, or NULL */
} dc_live_view_host_t;
int dc_live_play_render_view_host(const ps2_live_world_t *w, const char *data_path,
                                  float cam_x, float cam_y, uint16_t *fb16, int fb_w,
                                  int fb_h, int stride, const dc_live_view_host_t *view);
/* Presses the wide panel at a place of the screen: what its cells do (2EEA30),
 * and in *text the help of the place. 0 when no cell is there. */
int dc_live_play_press_panel_host(ps2_live_world_t *w, const char *data_path,
                                  uint16_t *fb16, int fb_w, int fb_h, int stride,
                                  int x, int y, unsigned *text);
int dc_live_play_render_panel_host(const ps2_live_world_t *w, const char *data_path,
                                   float cam_x, float cam_y, uint16_t *fb16,
                                   int fb_w, int fb_h, int stride, int wide,
                                   int pressed_cell);
int dc_live_play_render_commands_host(const ps2_live_world_t *w,
                                      const char *data_path, float cam_x,
                                      float cam_y, uint16_t *fb16, int fb_w,
                                      int fb_h, int stride,
                                      const dc_live_commands_t *view);
/* 2EF250: topmost cell in a multiple-selection panel; 1 for a hit, 0 for
 * empty space, -1 for invalid arguments. Does not change the selection. */
int dc_live_play_pick_panel_host(const ps2_live_world_t *w, int wide, int x,
                                  int y, ps2_object_t **out);
/* Selects the clicked multiple-selection cell; returns 1 if consumed,
 * 0 for an empty cell, -1 for invalid arguments. */
int dc_live_play_select_panel(ps2_live_world_t *w, int wide, int x, int y,
                               int append);
int dc_live_play_render_build_host(const ps2_live_world_t *w, const char *data_path,
                                   float cam_x, float cam_y, uint16_t *fb16,
                                   int fb_w, int fb_h, int stride,
                                   int16_t master_id, int cursor_x, int cursor_y);

/* 31C8D0: the box between two places of the playfield adds whom of the player's
 * it touches or, with nobody, what is near its middle. Returns 1, or -1 for a
 * diagnosed failure. */
int dc_live_play_select_drag_host(ps2_live_world_t *w, const char *data_path, float cam_x,
                                  float cam_y, int x0, int y0, int x1, int y1);

/* 30C000 double click on `clicked`: adds the owned objects of the same type
 * whose anchor lies in the playfield and are drawn for the active player. */
int dc_live_play_select_same_type(ps2_live_world_t *w, float cam_x,
                                  float cam_y, ps2_object_t *clicked,
                                  int append);

/* The mission being played, what to load into it and what the player chose. */
typedef struct {
    ps2_live_save_info_t info;    /* campaign, scenario and rms are filled */
    uint8_t *load, *previous;     /* malloc'd; previous is the game just left */
    size_t load_size, previous_size;
    int load_failed;              /* tell the player when the game starts */
    int loaded;                   /* world+9D90: it comes from a saved game */
    struct ps2_net_game *net;     /* with somebody else, in PS2_NET_LOADING; or NULL */
} dc_live_game_t;

enum {
    DC_LIVE_LOAD_FAILED = -2, /* game->load did not become a game; nothing shown */
    DC_LIVE_RESTART = 2,
    DC_LIVE_LOAD = 3          /* game->load is another game to play */
};

/* Runs an interactive playable scenario session on Dreamcast from an already
 * loaded ps2_campaign_session_t. Caller retains ownership of session if non-NULL,
 * but creation consumes its map and civilization tables: it cannot run twice.
 * Returns 1 on victory, 0 on normal non-victory exit, DC_LIVE_RESTART on
 * confirmed restart (caller reloads the original session), DC_LIVE_LOAD,
 * DC_LIVE_LOAD_FAILED, or -1 on initialization failure. */
int dc_live_play_run(ps2_campaign_session_t *session, const char *data_path,
                     const char *elf_path, dc_live_game_t *game);

#ifdef __cplusplus
}
#endif

#endif
