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
 * explorers, fishing ships, trade, relics and attacks. Games started before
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
    PS2_AI_GROUP_RELIC = 0x6C,     /* a monk that fetches one */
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
    PS2_AI_LOOK = 0x12,
    PS2_AI_FETCH = 0x13,     /* on its way to a relic */
    PS2_AI_BRING = 0x14      /* with it, to a monastery */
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
    uint8_t alone;           /* made by attack_groups, not by an order (+204 & 8) */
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

/* 295A40, +16 of a resource: how many times it was the best. It goes back to 0
 * after 255, as there. */
typedef struct {
    int16_t id;
    uint8_t times;
} ps2_ai_pick_t;

/* 297000, +1CE0: something of another player that was seen, where and when. */
typedef struct {
    int16_t id, master;
    uint8_t player, x, y;
    uint8_t counted;         /* 2A06C0: it is in the counters of 2A09C0 */
    uint32_t when;
} ps2_ai_sighting_t;

enum { PS2_AI_SIGHTINGS = 500 }; /* +274 */

/* 2A37A0, +199EC: a building that killed something of the computer. One for
 * each building, the original has one for each death. */
typedef struct {
    int16_t id;
    uint8_t player, x, y, radius;
    uint32_t when;
} ps2_ai_killer_t;

enum { PS2_AI_KILLERS = 50, PS2_AI_SHUT = 128 };

typedef struct ps2_ai_units {
    int32_t width, height;
    uint8_t *marks;          /* +9C00 in two bits a tile, see ps2_ai_units.c */
    size_t mark_bytes;
    uint8_t visits[16];      /* times sent to each part of the map */
    uint32_t rest_ms;        /* villagers found nothing to explore until then */
    uint32_t grown_ms;       /* +C3C: when the attack groups last grew */
    uint8_t may_attack;      /* +CE0: the groups made alone may leave */
    int32_t pick_count, pick_capacity;
    ps2_ai_pick_t *picks;    /* by id */
    int32_t civil_count;
    int16_t civil[PS2_AI_CIVIL_EXPLORERS]; /* +C4 */
    ps2_ai_walk_t civil_walk[PS2_AI_CIVIL_EXPLORERS];
    int32_t group_count, group_capacity;
    ps2_ai_group_t *groups;
    int32_t sighting_count, sighting_capacity;
    ps2_ai_sighting_t *sightings; /* by id */
    uint32_t recounted_ms;   /* +1C98 */
    uint32_t renewed_ms;     /* +1C9C */
    uint8_t looked;          /* 2E0FD0 is done */
    int32_t killer_count, killer_capacity;
    ps2_ai_killer_t *killers;
    /* Targets without a way that the group of this leader has looked at, -1
     * none (+154 of a group). Not saved: it looks again. */
    int32_t shut_leader, shut_count, shut[PS2_AI_SHUT];
    uint32_t shut_ms;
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

/* What the picks of a resource add to its cost, and one more: 0 no memory. */
int ps2_ai_units_picked(const struct ps2_ai_player *ai, const struct ps2_object *o);
int ps2_ai_units_pick(const struct ps2_live_world *w, struct ps2_ai_player *ai,
                      const struct ps2_object *o);

int ps2_ai_units_boats_away(const struct ps2_ai_player *ai); /* 2BFA10 */
int ps2_ai_units_explorer(const struct ps2_ai_player *ai, int32_t id); /* a villager that explores */
int ps2_ai_units_attacking(const struct ps2_ai_player *ai, int32_t id); /* in a group of type 100 */
int ps2_ai_units_seen(const struct ps2_live_world *w, int player, int x, int y);
/* Resources are known once their tile was seen. What other players have, since
 * PS2_RULES_MINDS, once it was seen itself; before, like the resources. */
int ps2_ai_units_knows(const struct ps2_live_world *w, int player, const struct ps2_object *o);
/* 14BF10 and 294150: takes note of what is in sight. 0 done, -1 no memory. */
int ps2_ai_units_watch(struct ps2_live_world *w, struct ps2_ai_player *ai);
/* 294150: player p has explored the tile of an object. 0 done, -1 no memory. */
int ps2_ai_units_found(struct ps2_live_world *w, int p, const struct ps2_object *o);
/* 2E24B0: `killer` has destroyed something of player p. 0 done, -1 no memory. */
int ps2_ai_units_lost(struct ps2_live_world *w, int p, const struct ps2_object *killer);
/* What is remembered of an object, or NULL. */
const ps2_ai_sighting_t *ps2_ai_units_sighting(const ps2_ai_units_t *u, int32_t id);
/* 285420: where to build a dock. 1 found, 0 nowhere, -1 error. */
int ps2_ai_units_dock_site(struct ps2_live_world *w, const struct ps2_ai_player *ai,
                           int16_t master_id, float *x, float *y);

/* 1A2880: seconds that some units need to kill all the others. */
float ps2_func_1A2880(const struct ps2_live_world *w, struct ps2_object *const *ours, int count,
                      struct ps2_object *const *theirs, int enemies);
/* 2B66B0, something of the computer was hit. Whether its group goes on with
 * what it does: explorers always, those that attack when `ignore` (sn 0xE7). */
int ps2_ai_units_unmoved(const struct ps2_ai_player *ai, int32_t id, int ignore);
/* On its way to attack or explore: nobody else gives it orders. */
int ps2_ai_units_busy(const struct ps2_ai_player *ai, int32_t id);
/* 2BEA40. Why: 2 it is time, 3 a villager was hit. */
void ps2_ai_units_let_attack(struct ps2_ai_player *ai, int why);
/* 2BE250 and 2AC370: the nearest group with nothing to do, within `distance`,
 * goes for the attacker. 1 one went, 0 none, -1 error. */
int ps2_ai_units_respond(struct ps2_live_world *w, struct ps2_ai_player *ai,
                         struct ps2_object *attacker, int32_t distance);

/* ps2_ai_town.c. Once a turn, before the villagers get their work. */
int ps2_ai_town_turn(struct ps2_live_world *w, struct ps2_ai_player *ai);

ps2_ai_group_t *ps2_ai_units_new_group(ps2_ai_units_t *units, int type);

#ifdef __cplusplus
}
#endif

#endif
