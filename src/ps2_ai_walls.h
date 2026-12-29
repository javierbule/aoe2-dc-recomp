#ifndef AOE2DC_PS2_AI_WALLS_H
#define AOE2DC_PS2_AI_WALLS_H

#include "ps2_ai_script.h"
#include "ps2_scenario.h"

/* What 1D4E70 looks at. Random maps use it before there is a live world. */
typedef struct {
    const ps2_scn_map_t *map;
    const float *costs; /* of a villager */
    int cost_count;
    int players; /* with Gaia */
    int16_t town[PS2_SCN_MAX_PLAYERS][2]; /* 2E6CD0 */
    uint8_t enemies[PS2_SCN_MAX_PLAYERS]; /* bit q - 1 */
    /* Bits 1, 2, 4, 8: the way is open up, left, right and down. */
    int (*edges)(const void *context, int x, int y);
    int (*mine)(const void *context, int x, int y); /* 1D5A30: gold or stone */
    const void *context;
} ps2_walls_view_t;

/* 1D4E70: the pieces of the walls of one player between two squares around
 * its town, in the order of the original list. Returns how many there are
 * (only `room` of them are written) or -1. */
int ps2_walls_find(const ps2_walls_view_t *view, int in, int out, int player,
                   ps2_ai_wall_segment_t *pieces, int room);

#endif
