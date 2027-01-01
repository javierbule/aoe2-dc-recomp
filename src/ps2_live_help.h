#ifndef AOE2DC_PS2_LIVE_HELP_H
#define AOE2DC_PS2_LIVE_HELP_H

#include <stddef.h>
#include <stdint.h>
#include "ps2_live_world.h"

#ifdef __cplusplus
extern "C" {
#endif

/* What the game tells the player while playing: what a click would do, the
 * long help of the buttons, the statistics over the map and the review of old
 * messages. No drawing here (dc_live_help.c); every text and table is read
 * from the player's own executable. */

/* 2E2EF0: the original pointer modes (game+1CC) it tells apart. */
enum {
    PS2_LIVE_POINTER_NORMAL = 0,
    PS2_LIVE_POINTER_BUILD = 0x07,
    PS2_LIVE_POINTER_GROUND = 0x64,
    PS2_LIVE_POINTER_CONVERT = 0x65,
    PS2_LIVE_POINTER_HEAL = 0x66,
    PS2_LIVE_POINTER_REPAIR = 0x68,
    PS2_LIVE_POINTER_UNLOAD = 0x69,
    PS2_LIVE_POINTER_FOLLOW = 0x6A,
    PS2_LIVE_POINTER_GUARD = 0x6B,
    PS2_LIVE_POINTER_PATROL = 0x6D,
    PS2_LIVE_POINTER_GATHER = 0x6F,
    PS2_LIVE_POINTER_GARRISON = 0x71,
    PS2_LIVE_POINTER_SIGNAL = 0x88,
    PS2_LIVE_POINTER_ENTER = 0x100 /* normal, with app+1944 or Alt: shelters first */
};

enum { PS2_LIVE_CURSOR_ENTER = 0xE };

typedef struct {
    int cursor;    /* frame of the pointer, 0 the arrow */
    unsigned text; /* string id, 0 none */
} ps2_live_hover_t;

/* 2E2EF0 with the texts of the pad: what is under the pointer (NULL nothing)
 * for the selection and the mode. 0, or -1 with a diagnosed error. */
int ps2_live_help_hover(const ps2_live_world_t *w, const ps2_object_t *target, int mode,
                        ps2_live_hover_t *out);

/* 216C40: copies text with its <cost>, <hp>, <attack>... filled in from the
 * master (NULL for a technology) and the price of the command. */
void ps2_live_help_expand(const ps2_live_world_t *w, const char *text,
                          const ps2_object_master_t *master, const ps2_live_cmd_t *price,
                          char *out, size_t size);
/* 250A20: the button of the next age while its two buildings are missing. */
int ps2_live_help_age_waits(const ps2_live_cmd_t *command);
/* The two texts of a command button: 248A10's line with the price, and the
 * whole explanation. Empty when it has none. */
void ps2_live_help_command(const ps2_live_world_t *w, const ps2_live_cmd_t *command, int whole,
                           char *out, size_t size);

/* 249510, 24A260 and 249CF0: the lines over the map. rows[0] is the lowest. */
enum { PS2_LIVE_STATS_SCORES, PS2_LIVE_STATS_COMBAT, PS2_LIVE_STATS_ECONOMY,
       PS2_LIVE_STAT_ROWS = 15 };
typedef struct {
    int player; /* whose colour it takes, or -1 */
    char text[48];
} ps2_live_stat_t;
int ps2_live_help_stats(const ps2_live_world_t *w, int mode,
                        ps2_live_stat_t rows[PS2_LIVE_STAT_ROWS]);

/* 252980: first message to show after moving `step` (-1 older, 1 newer) from
 * `first`, or -1 when the messages of the moment are back. first < 0 starts
 * from them. */
int ps2_live_help_review(const ps2_live_world_t *w, int first, int step);

#ifdef __cplusplus
}
#endif
#endif
