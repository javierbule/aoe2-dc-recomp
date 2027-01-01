#ifndef AOE2DC_PS2_RMS_GEN_H
#define AOE2DC_PS2_RMS_GEN_H

#include <stddef.h>
#include "ps2_campaign.h"
#include "ps2_rms.h"

/* The random map generator of the original (22F520 and its modules), for games
 * with PS2_RULES_BEACHES or later; older games keep the one of ps2_rms.c. */
typedef struct ps2_rms_gen ps2_rms_gen_t;

typedef struct {
    int size, players; /* players without Gaia */
    int teams_together;
    int regicide, deathmatch;
    int cliffs; /* PS2_RULES_CLIFFS */
    int clearings; /* PS2_RULES_CLEARINGS */
    uint8_t allies[PS2_SCN_MAX_PLAYERS]; /* bit q: players p and q are allies */
    /* The words of the script, one after another. */
    int sizes; /* the names of the original for the sizes */
    void (*word)(const void *context, int index, char *out, size_t room);
    const void *context;
    int words;
} ps2_rms_gen_input_t;

/* 2324A0: reads the script. NULL, with a diagnostic, when it cannot. */
ps2_rms_gen_t *ps2_rms_gen_parse(const ps2_rms_gen_input_t *input);
/* 22C280, 22B330, 236FC0 and 2352A0: terrain and heights of a zeroed map. */
int ps2_rms_gen_land(ps2_rms_gen_t *self, ps2_scn_map_t *map);
/* 22D1A0: trees and objects, once the session has its civilizations and
 * terrain tables. Sets the units and the starting view of every player. */
int ps2_rms_gen_objects(ps2_rms_gen_t *self, ps2_campaign_session_t *session);
void ps2_rms_gen_release(ps2_rms_gen_t *self);

#endif
