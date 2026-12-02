#ifndef AOE2DC_DC_LIVE_PLAY_H
#define AOE2DC_DC_LIVE_PLAY_H

#include <stdint.h>
#include "ps2_campaign.h"
#include "ps2_live_world.h"
#include "dc_kcet_hal.h"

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
    DC_LIVE_DIALOG_DIPLOMACY
} dc_live_dialog_t;

typedef struct {
    dc_live_dialog_t dialog;
    int selected;
    int message_scroll; /* entries skipped from the newest end */
    dc_options_t options, original_options;
    int player_count, players[4];
    int slider_drag_row, slider_drag_x, slider_drag_thumb;
    int slider_mode;   /* 2146F0 part: 1/2 arrows, 3 thumb, 4/5 page areas */
    int slider_inside; /* +0x170: pointer still over the pressed part */
    int slider_repeat; /* +0x17C: 0 idle, 1 initial delay, 2 repeating */
    int slider_mouse_x, slider_mouse_y;
    uint32_t slider_repeat_ms; /* +0x180 2261C0 stamp */
    uint32_t playtime_ms; /* 2261C0 snapshot, not simulated world time. */
} dc_live_menu_t;

enum {
    DC_LIVE_MENU_CONTINUE,
    DC_LIVE_MENU_EXIT,
    DC_LIVE_MENU_RESTART,
    DC_LIVE_MENU_APPLY_OPTIONS
};

/* Device-independent menu transitions, shared by controller/mouse and host
 * tests. EXIT/RESTART are requests; these functions do not destroy a world. */
int dc_live_menu_activate(dc_live_menu_t *menu);
void dc_live_menu_back(dc_live_menu_t *menu);
void dc_live_menu_open(dc_live_menu_t *menu, const ps2_live_world_t *world,
                       const dc_options_t *options);
void dc_live_menu_adjust(dc_live_menu_t *menu, int delta);
/* Original slider pointer handling (2146F0/214900/213FF0/214EB0): arrows and
 * page areas step on press and auto-repeat while held; the thumb drags.
 * Returns 1 while consuming the pointer, including release outside the
 * control; changes only the options draft. */
int dc_live_menu_drag_slider(dc_live_menu_t *menu, int x, int y,
                             int pressed, int held, uint32_t now_ms);

/* Pointer edge scrolling: sets *dx and *dy to -1, 0 or 1 when the cursor rests
 * within the scroll margin of a screen border (left/right, top/bottom). */
void dc_live_play_edge_scroll(int x, int y, int *dx, int *dy);

/* Intersects the same pixel-snapped triangles and draw order as the terrain.
 * Returns -1 on invalid map/input, 0 when the pointer is outside the map,
 * or 1 with the visible terrain coordinate. */
int dc_live_play_pick_terrain(const ps2_scn_map_t *map, float cam_x,
                              float cam_y, int cursor_x, int cursor_y,
                              float *out_x, float *out_y);

typedef struct {
    float world_x, world_y;
    int16_t points[4][2];
} dc_live_build_preview_t;

/* 1C84B0 grid alignment and 2D5F70 footprint, shared by preview and click.
 * 1 = playfield candidate, 0 = pointer over UI, -1 = diagnosed invalid data. */
int dc_live_play_build_preview(const ps2_live_world_t *w, int16_t master_id,
                               float cam_x, float cam_y, int cursor_x,
                               int cursor_y, dc_live_build_preview_t *out);

/* Renders one live isometric frame (terrain, fog, sorted DRS SLP objects,
 * selection/HP overlays and HUD) into RGB565 fb16.
 * Returns 0 on success, -1 on invalid args/data error. */
int dc_live_play_render_host(const ps2_live_world_t *w, const char *data_path,
                             float cam_x, float cam_y, uint16_t *fb16,
                             int fb_w, int fb_h, int stride);
int dc_live_play_render_menu_host(const ps2_live_world_t *w, const char *data_path,
                                  float cam_x, float cam_y, uint16_t *fb16,
                                  int fb_w, int fb_h, int stride,
                                  const dc_live_menu_t *menu);
int dc_live_play_render_build_host(const ps2_live_world_t *w, const char *data_path,
                                   float cam_x, float cam_y, uint16_t *fb16,
                                   int fb_w, int fb_h, int stride,
                                   int16_t master_id, int cursor_x, int cursor_y);

/* Handle a drag release in playfield coordinates. Returns 1 if it consumed
 * the release (including an empty box), 0 if it is still a click. */
int dc_live_play_select_drag(ps2_live_world_t *w, float cam_x, float cam_y,
                             int x0, int y0, int x1, int y1);

/* 30C000 double click on `clicked`: adds the owned objects of the same type
 * whose anchor lies in the playfield and are drawn for the active player. */
int dc_live_play_select_same_type(ps2_live_world_t *w, float cam_x,
                                  float cam_y, ps2_object_t *clicked,
                                  int append);

/* Runs an interactive playable scenario session on Dreamcast from an already
 * loaded ps2_campaign_session_t. Caller retains ownership of session if non-NULL.
 * Returns 1 on victory, 0 on normal non-victory exit, 2 on confirmed restart
 * (caller reloads the original session), -1 on initialization failure. */
int dc_live_play_run(const ps2_campaign_session_t *session,
                     const char *data_path, const char *elf_path);

#ifdef __cplusplus
}
#endif

#endif
