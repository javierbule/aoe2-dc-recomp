#ifndef AOE2DC_DC_LIVE_ORDER_H
#define AOE2DC_DC_LIVE_ORDER_H

#include "ps2_live_world.h"
#include "ps2_net_game.h"

/* The orders of the person at the screen. In a game of one they are carried
 * out at once and these say what came of it, as the ps2_live_world_ functions:
 * above 0 done, 0 not possible, -1 error. With somebody else they go to both
 * consoles, 1 only says that the order left, and what comes of it is said
 * later (dc_live_order_notice). They are for what is selected. */
int dc_live_order(ps2_live_world_t *w, int kind);
int dc_live_order_value(ps2_live_world_t *w, int kind, int value, int amount);
int dc_live_order_on(ps2_live_world_t *w, int kind, const ps2_object_t *target, float x, float y);
int dc_live_order_build(ps2_live_world_t *w, int master, float x, float y);
int dc_live_order_walls(ps2_live_world_t *w, int master, int x0, int y0, int x1, int y1);
int dc_live_order_patrol(ps2_live_world_t *w, const float (*points)[2], int count);
int dc_live_order_unload(ps2_live_world_t *w, const ps2_object_t *container,
                         const ps2_object_t *unit, int mode);
int dc_live_order_player(ps2_live_world_t *w, int kind, int other, int value, float amount);
int dc_live_order_chat(ps2_live_world_t *w, const char *text, unsigned players);

/* The string of why the last orders could not be, once; 0 there is none. */
int dc_live_order_notice(void);
/* The slot to save in, that somebody has chosen, once; -1 there is none. */
int dc_live_order_save(void);

/* "%s disconnected.", when the match ends because of that. */
void dc_live_order_lost(void);
/* With somebody else, until it is called with NULL: before the map is ready. */
void dc_live_order_net(ps2_net_game_t *game, ps2_live_world_t *w);
ps2_net_game_t *dc_live_order_game(void);

#endif
