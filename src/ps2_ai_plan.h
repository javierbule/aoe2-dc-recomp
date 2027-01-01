#ifndef AOE2DC_PS2_AI_PLAN_H
#define AOE2DC_PS2_AI_PLAN_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct ps2_ai_player;
struct ps2_ai_search;
struct ps2_live_world;
struct ps2_object;

/* The list of what a computer wants to build (its build AI, 283A10), in games
 * from PS2_RULES_PLAN on. The rules only add to it; once a turn one item is
 * tried, and those that keep failing wait while the rest go first. */

enum { PS2_AI_PLAN_ITEMS = 64 };

typedef struct { /* 13C6F0 */
    int32_t uid;             /* +B4: also in the foundation, +178 */
    int32_t attempts;
    int16_t type;            /* the first building of its line */
    uint8_t skip;            /* it failed too often: attempts go down until 0 */
    uint8_t going;           /* its foundation is there */
    uint8_t forward;
} ps2_ai_plan_item_t;

typedef struct ps2_ai_plan {
    int32_t last_uid, count;
    uint8_t wonder;          /* tactical AI+CE4: nothing else is started */
    /* +E30: the item a place is being looked for, 0 none. A game that is loaded
     * starts looking again. */
    int32_t looking, mine;
    float middle[2];
    struct ps2_ai_search *search;
    ps2_ai_plan_item_t item[PS2_AI_PLAN_ITEMS];
} ps2_ai_plan_t;

/* 0 when there is no memory. */
int ps2_ai_plan_create(struct ps2_ai_player *ai);
void ps2_ai_plan_release(struct ps2_ai_player *ai);

int ps2_ai_plan_waiting(const struct ps2_ai_player *ai, int32_t type); /* 2847C0 */
/* 284720: 1 added, 0 there is one already. */
int ps2_ai_plan_add(struct ps2_ai_player *ai, int32_t type, int forward);
/* 283A10: the item to try now, which goes to the end of the list. NULL none. */
ps2_ai_plan_item_t *ps2_ai_plan_next(const struct ps2_live_world *w, struct ps2_ai_player *ai);
ps2_ai_plan_item_t *ps2_ai_plan_item(const struct ps2_ai_player *ai, int32_t uid); /* 13DF00 */
/* 2BF170 and the clock: the first buildings wait for some of the map. */
int ps2_ai_plan_started(const struct ps2_live_world *w, const struct ps2_ai_player *ai);
int ps2_ai_plan_builders(const struct ps2_live_world *w, const struct ps2_ai_player *ai);
/* 2B8E30: who would go to build there, or NULL. */
struct ps2_object *ps2_ai_plan_builder(const struct ps2_live_world *w,
                                       const struct ps2_ai_player *ai, float x, float y);
/* 284090: one of its buildings was finished. */
void ps2_ai_plan_built(struct ps2_ai_player *ai, const struct ps2_object *building);
/* 284410: item `uid` could not be built at x, y. `blocker` is what stood there
 * and `builder` who went, or -1. The builder stops in ps2_live_world.c. */
int ps2_ai_plan_failed(struct ps2_live_world *w, struct ps2_ai_player *ai, float x, float y,
                       int code, int32_t blocker, int32_t uid);
/* 2B0230 case 0xB: one villager for a foundation that has none, and those that
 * nobody can reach go. -1 error. */
int ps2_ai_plan_tend(struct ps2_live_world *w, struct ps2_ai_player *ai);

#ifdef __cplusplus
}
#endif

#endif
