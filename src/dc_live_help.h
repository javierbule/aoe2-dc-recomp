#ifndef AOE2DC_DC_LIVE_HELP_H
#define AOE2DC_DC_LIVE_HELP_H

#include <stdint.h>
#include "ps2_live_help.h"
#include "ps2_ui.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The help of what is under the pointer (24B2B0) and the statistics over the
 * map (212140 rows), as they are shown. dc_live_play.c says what there is. */

enum { DC_LIVE_HELP_WAIT_MS = 125, DC_LIVE_HELP_STILL = 20 };

/* One thing with help: a string, or a command button. */
typedef struct {
    uint32_t key;          /* tells one from another; 0 nothing */
    unsigned brief, whole; /* string ids, 0 none */
    const char *name;      /* what goes in a %s */
    ps2_live_cmd_t command; /* kind 0 when it is not a command button */
} dc_live_help_item_t;

typedef struct {
    dc_live_help_item_t item;
    int shown, held;
    int x, y;                /* where the wait began */
    uint64_t since, last_ms; /* the wait, and the last time something was shown */
} dc_live_help_t;

/* One frame: the item under the pointer and whether Y asks for the whole
 * help. 24B2B0: 125 ms with the pointer still, or at once after another. */
void dc_live_help_update(dc_live_help_t *help, const dc_live_help_item_t *item, int x, int y,
                         int held, uint64_t now_ms);

/* The view of the world, where all this goes. */
typedef struct {
    int left, top, right, bottom;
    int free_y; /* the first line below the messages on screen */
} dc_live_help_view_t;

/* Draws what is shown. paper is the 8 bit picture behind the whole help, or
 * NULL for a plain dark one; stats_w what the statistics take on the right. */
void dc_live_help_draw(const dc_live_help_t *help, const ps2_live_world_t *w,
                       ps2_surface_t *surface, const dc_live_help_view_t *view,
                       const uint8_t *paper, int paper_w, int paper_h, const uint16_t *palette,
                       int stats_w);

/* Statistics: how wide they are, and the rows, the first at the bottom. color
 * gives the text colour of each player. */
int dc_live_stats_width(const ps2_live_stat_t *rows, int count, int mode);
void dc_live_stats_draw(const ps2_live_stat_t *rows, int count, int mode,
                        ps2_surface_t *surface, const dc_live_help_view_t *view,
                        const uint16_t color[PS2_SCN_MAX_PLAYERS]);

#ifdef __cplusplus
}
#endif
#endif
