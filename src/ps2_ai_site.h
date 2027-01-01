#ifndef AOE2DC_PS2_AI_SITE_H
#define AOE2DC_PS2_AI_SITE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct ps2_ai_player;
struct ps2_live_world;
struct ps2_object;
struct ps2_object_master;

/* Where the computers build (298900 and 29B680), in games from
 * PS2_RULES_SITES on. */

enum { PS2_AI_PLACES = 200, PS2_AI_FIGHTS = 25, PS2_AI_DANGERS = 16 };
enum { PS2_AI_PLACE_FREE = 0, PS2_AI_PLACE_BUILT = 1, PS2_AI_PLACE_FAILED = 2 };

typedef struct { /* info AI+9C38: where it built, or could not */
    int16_t master;
    uint8_t x, y, state;
} ps2_ai_place_t;

typedef struct { /* +A2D0: where it was hit, or went to attack */
    uint8_t x0, y0, x1, y1;
    uint8_t against, used;   /* the player that was hit */
    uint32_t when;
} ps2_ai_fight_t;

typedef struct { /* +C of the resources around: villagers ran from here */
    uint8_t x, y, used;
    uint32_t when;
} ps2_ai_danger_t;

typedef struct ps2_ai_sites {
    ps2_ai_place_t place[PS2_AI_PLACES];
    ps2_ai_fight_t fight[PS2_AI_FIGHTS];
    ps2_ai_danger_t danger[PS2_AI_DANGERS];
} ps2_ai_sites_t;

/* 0 when there is no memory. */
int ps2_ai_site_create(struct ps2_ai_player *ai);
void ps2_ai_site_release(struct ps2_ai_player *ai);

/* The best place for a building: 1 found, 0 nowhere this time, -1 error.
 * `forward`, when there is one, is the middle of the search near the enemy.
 * `mine` is what a mining camp is wanted for most: 2 stone, 3 gold or -1. */
int ps2_ai_site_find(struct ps2_live_world *w, struct ps2_ai_player *ai, int16_t master_id,
                     const float *forward, int mine, float *x, float *y);

/* The same in steps of so many tiles. begin: 1 started, 0 nowhere, -1 error;
 * step: 2 there is more to do, and then what find answers. */
typedef struct ps2_ai_search ps2_ai_search_t;
int ps2_ai_site_begin(struct ps2_live_world *w, struct ps2_ai_player *ai, int16_t master_id,
                      const float *forward, int mine, ps2_ai_search_t **search);
int ps2_ai_site_step(ps2_ai_search_t *search, int32_t tiles, float *x, float *y);
void ps2_ai_site_end(ps2_ai_search_t *search);

/* 29DA50 writes a place down; 29DB00 only changes one that was. */
void ps2_ai_site_remember(struct ps2_ai_player *ai, int master, int x, int y, int state);
void ps2_ai_site_mark(struct ps2_ai_player *ai, int master, int x, int y, int state);
/* Whether it can walk to a building there: 1, 0 or -1 error. */
int ps2_ai_site_reach(struct ps2_live_world *w, const struct ps2_object *who,
                      const struct ps2_object_master *m, float x, float y);

/* 29DD60: something happened to `against` in these tiles. */
void ps2_ai_site_fight(const struct ps2_live_world *w, struct ps2_ai_player *ai, int x0, int y0,
                       int x1, int y1, int against);

/* 2A0420: for a minute nobody is sent to gather within six tiles. */
void ps2_ai_site_run_from(const struct ps2_live_world *w, struct ps2_ai_player *ai, int x, int y);
int ps2_ai_site_dangerous(const struct ps2_live_world *w, const struct ps2_ai_player *ai, int x,
                          int y);

#ifdef __cplusplus
}
#endif

#endif
