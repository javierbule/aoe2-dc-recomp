#ifndef AOE2DC_DC_LIVE_NET_H
#define AOE2DC_DC_LIVE_NET_H

#include "dc_live_order.h"

/* The time of a game with somebody else, which no screen stops. */
enum {
    DC_LIVE_NET_WAIT_MS = 3000,     /* then it says that it waits (1108) */
    DC_LIVE_NET_SUMMARY_MS = 180000 /* 23ED50: the results leave by themselves */
};

typedef struct {
    ps2_net_game_t *game;
    ps2_live_world_t *world;
    uint32_t next_ms, last_ms, wait_from;
    int frame_ms;
    int speed, match_speed; /* of the options and of the match, as last seen */
    int before;             /* the speed of the options before the game */
    uint8_t started, waiting;
} dc_live_net_t;

/* When the map is made: from here on the other can start. 1 or -1. */
int dc_live_net_begin(dc_live_net_t *net, ps2_net_game_t *game, ps2_live_world_t *w,
                      uint32_t now_ms);
/* Every frame of every screen: sends, receives and plays what is due. 1, 0
 * when it waits for the other, -1 when the game is over (ps2_net_game_end_string). */
int dc_live_net_frame(dc_live_net_t *net, uint32_t now_ms);
/* 1 when it has waited for so long that it has to be said. */
int dc_live_net_waits(const dc_live_net_t *net, uint32_t now_ms);
/* Gives the options back. The game stays open: who opened it closes it. */
void dc_live_net_end(dc_live_net_t *net);

#endif
