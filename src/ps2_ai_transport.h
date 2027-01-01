#ifndef AOE2DC_PS2_AI_TRANSPORT_H
#define AOE2DC_PS2_AI_TRANSPORT_H

#include "ps2_ai_units.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Groups that cross the water: transports (68), the soldiers of an attack and
 * the villagers that build ahead (6B). Only with PS2_RULES_TRANSPORTS. */

/* Used by ps2_ai_units.c, inside its turn. */

/* A transport that nobody waits for: its group, or -1. 2BE010. */
int ps2_ai_transport_free(const ps2_ai_units_t *u);
/* 2B3180, 2B33C0 and 2B3750, for the states from PS2_AI_BOARD on. */
int ps2_ai_transport_run(struct ps2_live_world *w, struct ps2_ai_player *ai, int group);
int ps2_ai_transport_waits(const ps2_ai_group_t *g); /* in one of those states */
/* 2B2E10: the group waits for a ship to go to the target. */
void ps2_ai_transport_wait(ps2_ai_group_t *g, const struct ps2_object *target);
/* 2B25D0 and the end of 2B5A40. */
int ps2_ai_transport_tick(struct ps2_live_world *w, struct ps2_ai_player *ai);

/* Kept by ps2_ai_units.c. */

enum { PS2_AI_BY_LAND, PS2_AI_ANY_WAY, PS2_AI_ONLY_ACROSS };
/* 2A2360: 1 found, 0 none, -1 error. `crosses`: there is water between. */
int ps2_ai_units_choose_target(struct ps2_live_world *w, struct ps2_ai_player *ai,
                               ps2_ai_group_t *g, int way, struct ps2_object **out,
                               int *crosses);
int ps2_ai_units_zone_at(struct ps2_live_world *w, const struct ps2_object *o, int x, int y);
/* Whether the object, or the ground around it if it is a building, is in a
 * zone for the unit. */
int ps2_ai_units_beside(struct ps2_live_world *w, const struct ps2_object *unit,
                        const struct ps2_object *o, int zone);
int ps2_ai_units_in_group(const ps2_ai_units_t *u, int32_t id); /* 2BE490 */
int ps2_ai_units_explored(const struct ps2_live_world *w, int player); /* 137A20, percent */
int ps2_ai_units_send(struct ps2_live_world *w, ps2_ai_group_t *g,
                      struct ps2_object *target); /* 2AC370: the group attacks it */

#ifdef __cplusplus
}
#endif

#endif
