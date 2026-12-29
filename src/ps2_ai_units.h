#ifndef AOE2DC_PS2_AI_UNITS_H
#define AOE2DC_PS2_AI_UNITS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct ps2_ai_player;
struct ps2_live_world;
struct ps2_object;

/* The part of the original tactical loop (2B0230) that moves units in groups:
 * explorers, fishing ships, trade and attacks. Games started before
 * PS2_RULES_AI_UNITS have none of it. */

/* Kinds of group (group+34). */
enum {
    PS2_AI_GROUP_ATTACK = 100,
    PS2_AI_GROUP_EXPLORE = 0x65,
    PS2_AI_GROUP_BOAT_ATTACK = 0x66,
    PS2_AI_GROUP_BOAT_EXPLORE = 0x67,
    PS2_AI_GROUP_TRANSPORT = 0x68,
    PS2_AI_GROUP_FISH = 0x69,
    PS2_AI_GROUP_COG = 0x6A,
    PS2_AI_GROUP_BUILDERS = 0x6B,  /* build near the enemy */
    PS2_AI_GROUP_CART = 0x6D
};

/* What a group is doing (group+E4). */
enum {
    PS2_AI_GATHER = 1,
    PS2_AI_ATTACK = 2,
    PS2_AI_EXPLORE = 6,
    PS2_AI_FISH = 8,
    PS2_AI_TRADE = 9,
    PS2_AI_CARRY = 0xA,      /* a transport that some group has taken */
    PS2_AI_BOARD = 0xB,      /* looking for a transport and going aboard */
    PS2_AI_CAST_OFF = 0xD,   /* waiting for the last ones */
    PS2_AI_LAND = 0xE,       /* at sea, and until everybody is out */
    PS2_AI_LOOK = 0x12
};

enum { PS2_AI_GROUP_MEMBERS = 40, PS2_AI_CIVIL_EXPLORERS = 40 };

/* A unit on its way: the tile it left from and the one it goes to. */
typedef struct {
    uint8_t from_x, from_y, to_x, to_y;
} ps2_ai_walk_t;

typedef struct {
    uint8_t type, state;
    uint8_t tries;           /* +241: turns spent gathering or calling again */
    uint8_t blocked;         /* its last target could not be reached */
    int16_t count;
    ps2_ai_walk_t walk;
    int32_t target;          /* +E8 */
    int32_t skipped;         /* a target left for a while after failing */
    uint32_t skipped_ms;
    uint32_t since;          /* +158 */
    uint32_t when;           /* +200 */
    /* +228: where the previous target was, -1 none. For a transport, where it
     * unloads (+208). */
    float last_x, last_y;
    int16_t ship;            /* +F4: the transport of these passengers, -1 none */
    int16_t ids[PS2_AI_GROUP_MEMBERS];
} ps2_ai_group_t;

typedef struct ps2_ai_units {
    int32_t width, height;
    uint8_t *marks;          /* +9C00 in two bits a tile, see ps2_ai_units.c */
    size_t mark_bytes;
    uint8_t visits[16];      /* times sent to each part of the map */
    uint32_t rest_ms;        /* villagers found nothing to explore until then */
    int32_t civil_count;
    int16_t civil[PS2_AI_CIVIL_EXPLORERS]; /* +C4 */
    ps2_ai_walk_t civil_walk[PS2_AI_CIVIL_EXPLORERS];
    int32_t group_count, group_capacity;
    ps2_ai_group_t *groups;
} ps2_ai_units_t;

/* 0 when there is no memory. */
int ps2_ai_units_create(const struct ps2_live_world *w, struct ps2_ai_player *ai);
void ps2_ai_units_release(struct ps2_ai_player *ai);

/* Strategic numbers of this part, by their name in the scripts: where they are
 * in ai->sn, or -1. */
int ps2_ai_units_symbol(const char *name);
/* 2B6220: the value to keep, after the limits and the difficulty. */
int32_t ps2_ai_units_scaled(const struct ps2_live_world *w, const struct ps2_ai_player *ai,
                            int sn, int32_t value);

/* Every step of the world: explorers that have arrived go on. */
int ps2_ai_units_walk(struct ps2_live_world *w, struct ps2_ai_player *ai);
/* With the rules, before the villagers get their work. */
int ps2_ai_units_tick(struct ps2_live_world *w, struct ps2_ai_player *ai);
int ps2_ai_units_attack_now(struct ps2_live_world *w, struct ps2_ai_player *ai); /* 2BFA60 */

int ps2_ai_units_explorer(const struct ps2_ai_player *ai, int32_t id); /* a villager that explores */
int ps2_ai_units_attacking(const struct ps2_ai_player *ai, int32_t id); /* in a group of type 100 */
int ps2_ai_units_seen(const struct ps2_live_world *w, int player, int x, int y);
/* Resources and buildings of others are known once their tile was seen. */
int ps2_ai_units_knows(const struct ps2_live_world *w, int player, const struct ps2_object *o);
/* 285420: where to build a dock. 1 found, 0 nowhere, -1 error. */
int ps2_ai_units_dock_site(struct ps2_live_world *w, const struct ps2_ai_player *ai,
                           int16_t master_id, float *x, float *y);

/* 2B66B0, something of the computer was hit. Whether its group goes on with
 * what it does: explorers always, those that attack when `ignore` (sn 0xE7). */
int ps2_ai_units_unmoved(const struct ps2_ai_player *ai, int32_t id, int ignore);
/* On its way to attack or explore: nobody else gives it orders. */
int ps2_ai_units_busy(const struct ps2_ai_player *ai, int32_t id);
/* 2BE250 and 2AC370: the nearest group with nothing to do, within `distance`,
 * goes for the attacker. 1 one went, 0 none, -1 error. */
int ps2_ai_units_respond(struct ps2_live_world *w, struct ps2_ai_player *ai,
                         struct ps2_object *attacker, int32_t distance);

ps2_ai_group_t *ps2_ai_units_new_group(ps2_ai_units_t *units, int type);

#ifdef __cplusplus
}
#endif

#endif
