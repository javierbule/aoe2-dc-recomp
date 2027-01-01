#ifdef __clang__
#pragma STDC FP_CONTRACT OFF
#endif
#include "ps2_ai_plan.h"
#include "ps2_ai_script.h"
#include "ps2_ai_site.h"
#include "ps2_ai_transport.h"
#include "ps2_ai_units.h"
#include "ps2_group_order.h"
#include "ps2_live_world.h"
#include "ps2_math.h"
#include "ps2_object.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Strategic numbers. */
enum { CAP_BUILDERS = 4, SKIP_AFTER = 0x72, TRIED_A_TURN = 0x73, EXPLORED_FIRST = 0xA7 };
enum { DOCK = 0x2D, MILL = 0x44, LUMBER_CAMP = 0x232, MINING_CAMP = 0x248, WONDER = 0x114 };
enum { CLASS_WALL = 0x1B };

int ps2_ai_plan_create(ps2_ai_player_t *ai) {
    ai->plan = calloc(1, sizeof *ai->plan);
    return ai->plan != NULL;
}

void ps2_ai_plan_release(ps2_ai_player_t *ai) {
    if(ai->plan != NULL)
        ps2_ai_site_end(ai->plan->search);
    free(ai->plan);
    ai->plan = NULL;
}

/* ---- the list ---- */

int ps2_ai_plan_waiting(const ps2_ai_player_t *ai, int32_t type) {
    for(int i = 0; i < ai->plan->count; ++i)
        if(ai->plan->item[i].type == type)
            return 1;
    return 0;
}

ps2_ai_plan_item_t *ps2_ai_plan_item(const ps2_ai_player_t *ai, int32_t uid) {
    for(int i = 0; i < ai->plan->count; ++i)
        if(ai->plan->item[i].uid == uid)
            return &ai->plan->item[i];
    return NULL;
}

int ps2_ai_plan_add(ps2_ai_player_t *ai, int32_t type, int forward) {
    ps2_ai_plan_t *plan = ai->plan;
    if(plan->count == PS2_AI_PLAN_ITEMS || ps2_ai_plan_waiting(ai, type))
        return 0;
    plan->item[plan->count++] = (ps2_ai_plan_item_t){
        .uid = ++plan->last_uid, .type = (int16_t)type, .forward = forward != 0};
    return 1;
}

static void drop(ps2_ai_plan_t *plan, int i) {
    --plan->count;
    memmove(plan->item + i, plan->item + i + 1, sizeof *plan->item * (size_t)(plan->count - i));
}

static int is_camp(int type) {
    return type == LUMBER_CAMP || type == MINING_CAMP || type == MILL;
}

ps2_ai_plan_item_t *ps2_ai_plan_next(const ps2_live_world_t *w, ps2_ai_player_t *ai) {
    const ps2_object_player_t *own = &w->players[ai->player_index];
    const int32_t *number = ai->script->state.number;
    const int limit = number[SKIP_AFTER];
    ps2_ai_plan_t *plan = ai->plan;
    int tried = 0;
    for(int i = 0; i < plan->count && tried <= number[TRIED_A_TURN]; ++i) {
        ps2_ai_plan_item_t *item = &plan->item[i], chosen;
        if(item->going)
            continue;
        if(item->skip && item->attempts > 0) {
            --item->attempts;
            continue;
        }
        if(item->skip) {
            item->skip = 0;
            if(is_camp(item->type))
                item->attempts = limit - 1;
        }
        ++tried;
        if(++item->attempts > limit) {
            item->skip = 1;
            item->attempts = is_camp(item->type) ? limit * 6 : limit;
            continue;
        }
        if((size_t)item->type >= own->master_count || own->master[item->type] == NULL ||
           (own->master[item->type]->f42 == 0 && item->type != 0x6D) || /* 2E0F80 */
           ps2_func_2E01E0(own, item->type, 1.0f, NULL, 1, 0, 0) <= 0)  /* 2A6AD0 */
            continue;
        /* 2848C0 only says no when there are places prepared, and none are. */
        chosen = *item;
        drop(plan, i);
        plan->item[plan->count] = chosen; /* 13DD80 */
        return &plan->item[plan->count++];
    }
    return NULL;
}

/* ---- who builds ---- */

int ps2_ai_plan_started(const ps2_live_world_t *w, const ps2_ai_player_t *ai) {
    const int32_t enough = ai->script->state.number[EXPLORED_FIRST];
    return w->world_time_ms >= 90000u || enough < 1 ||
           ps2_ai_units_explored(w, ai->player_index) >= enough;
}

static const ps2_action_state_t *doing(const ps2_object_t *o) {
    return o->fCC != NULL && o->fCC->head != NULL ? o->fCC->head->action : NULL;
}

static int is_villager(const ps2_object_t *o) {
    return o != NULL && o->master != NULL && o->state == 2 && o->fCC != NULL &&
           o->f1C == NULL && o->master->unit_class == 4;
}

/* The foundation it works on. One that found no way waits in state 3. */
static const ps2_object_t *building_now(const ps2_object_t *o) {
    const ps2_action_state_t *a = doing(o);
    return a != NULL && a->kind == 0x65 && a->f0C != 3 ? a->target : NULL;
}

int ps2_ai_plan_builders(const ps2_live_world_t *w, const ps2_ai_player_t *ai) { /* 2C2120 */
    const ps2_object_list_t *own = &w->players[ai->player_index].objects;
    int n = 0;
    for(int16_t i = 0; i < own->count; ++i)
        n += is_villager(own->items[i]) && building_now(own->items[i]) != NULL;
    return n;
}

ps2_object_t *ps2_ai_plan_builder(const ps2_live_world_t *w, const ps2_ai_player_t *ai, float x,
                                  float y) {
    const ps2_object_list_t *own = &w->players[ai->player_index].objects;
    ps2_object_t *best = NULL;
    float least = 0.0f;
    for(int16_t i = 0; i < own->count; ++i) {
        ps2_object_t *o = own->items[i];
        float d;
        if(!is_villager(o) || o->master->id == 0x103 || o->master->id == 0xD6 ||
           o->carried_amount > 7.0f || building_now(o) != NULL)
            continue;
        d = (o->x - x) * (o->x - x) + (o->y - y) * (o->y - y);
        if(best == NULL || d < least) {
            best = o;
            least = d;
        }
    }
    return best;
}

/* 1FE830 looks for the whole way. The zones say no sooner, and so does having
 * just failed to get there. */
static int can_go(ps2_live_world_t *w, ps2_object_t *who, ps2_object_t *b) {
    const ps2_action_state_t *a = doing(who);
    int way;
    if(a != NULL && a->kind == 0x65 && a->f0C == 3 && a->target == b)
        return 0;
    way = ps2_ai_site_reach(w, who, b->master, b->x, b->y);
    return way <= 0 || w->session->rules < PS2_RULES_HEIGHTS ? way
                                                             : ps2_live_world_route(w, who, b);
}

int ps2_ai_plan_tend(ps2_live_world_t *w, ps2_ai_player_t *ai) {
    const ps2_object_list_t *own = &w->players[ai->player_index].objects;
    int walls = 0;
    if(!ps2_ai_plan_started(w, ai) ||
       ps2_ai_plan_builders(w, ai) >= ai->script->state.number[CAP_BUILDERS])
        return 0;
    for(int16_t i = 0; i < own->count; ++i) {
        const ps2_object_t *b = is_villager(own->items[i]) ? building_now(own->items[i]) : NULL;
        walls += b != NULL && b->master != NULL && b->master->unit_class == CLASS_WALL;
    }
    for(int16_t i = 0; i < own->count; ++i) {
        ps2_object_t *b = own->items[i], *who;
        const int16_t before = own->count;
        int busy = 0, way;
        if(b == NULL || b->master == NULL || b->state != 0 || b->f130 != NULL ||
           b->master->type != GENIE_UNIT_BUILDING)
            continue;
        for(int16_t k = 0; k < own->count && !busy; ++k)
            busy = is_villager(own->items[k]) && building_now(own->items[k]) == b;
        if(busy || (b->master->unit_class == CLASS_WALL && walls >= 2) ||
           (who = ps2_ai_plan_builder(w, ai, b->x, b->y)) == NULL)
            continue;
        if((way = can_go(w, who, b)) < 0)
            return -1;
        if(way)
            return ps2_func_13A280(who, b, -1, b->x, b->y, b->z, &w->action_queue_view) < 0
                       ? -1 : 1;
        if(b->master->id == WONDER || b->master->unit_class == CLASS_WALL)
            continue;
        if(ps2_live_world_destroy(w, b) < 0) /* 2BF100 */
            return -1;
        if(own->count < before)
            --i;
    }
    return 0;
}

/* ---- what became of it ---- */

void ps2_ai_plan_built(ps2_ai_player_t *ai, const ps2_object_t *building) {
    ps2_ai_plan_t *plan = ai->plan;
    for(int i = 0; i < plan->count; ++i)
        if(building->f178 != -1 ? plan->item[i].uid == building->f178
                                : plan->item[i].type == building->master->id) {
            drop(plan, i);
            return;
        }
}

/* 2B0AF0: something of its own with nothing to do goes to the nearest of eight
 * places around the box. */
static int step_aside(ps2_live_world_t *w, ps2_object_t *o, float x0, float y0, float x1,
                      float y1) {
    const float mx = (x0 + x1) / 2.0f, my = (y0 + y1) / 2.0f;
    const float at[8][2] = {{x0 - 2.0f, y0 - 2.0f}, {mx, y0 - 2.0f}, {x1 + 2.0f, y0 - 2.0f},
                            {x1 + 2.0f, my}, {x1 + 2.0f, y1 + 2.0f}, {mx, y1 + 2.0f},
                            {x0 - 2.0f, y1 + 2.0f}, {x0 - 2.0f, my}};
    float least = -1.0f;
    int best = -1;
    if(doing(o) != NULL && doing(o)->f0C != 3) /* 2B90A0 */
        return 0;
    for(int i = 0; i < 8; ++i) {
        const float dx = at[i][0] - o->x, dy = at[i][1] - o->y;
        const float d = sqrtf(dx * dx + dy * dy);
        const int room = ps2_func_1DD7E0(o, &w->point_query_view, at[i][0], at[i][1]);
        if(room < 0)
            return -1;
        if(room == 1 && (best < 0 || d < least)) {
            best = i;
            least = d;
        }
    }
    if(best < 0)
        return 0;
    if(ps2_group_leave(&w->group_view, o) < 0)
        return -1;
    return ps2_func_13A280(o, NULL, -1, at[best][0], at[best][1], o->z, &w->action_queue_view) < 0
               ? -1 : 1;
}

static int can_move(const ps2_object_t *o) { /* 2A6080 */
    switch(o->master->unit_class) {
    case 3: case 5: case 7: case 8: case 14: case 15: case 16: case 27: case 30: case 31:
    case 32: case 33: return 0;
    default: return 1;
    }
}

int ps2_ai_plan_failed(ps2_live_world_t *w, ps2_ai_player_t *ai, float x, float y, int code,
                       int32_t blocker, int32_t uid) {
    ps2_ai_plan_t *plan = ai->plan;
    ps2_ai_plan_item_t *item = ps2_ai_plan_item(ai, uid);
    /* No order of the PS2 gives code 8: a unit in the way answers 6. */
    if(code == 8 && blocker >= 0) {
        ps2_object_t *o = ps2_func_332E60(&w->registry, blocker);
        const ps2_object_master_t *m =
            item != NULL ? w->players[ai->player_index].master[item->type] : NULL;
        const float hx = m != NULL ? m->size_x : 2.0f, hy = m != NULL ? m->size_y : 2.0f;
        if(o != NULL && o->master != NULL && o->owner == &w->players[ai->player_index] &&
           can_move(o) && step_aside(w, o, x - hx, y - hy, x + hx, y + hy) < 0)
            return -1;
    }
    if(item == NULL)
        return 1;
    item->going = 0;
    ps2_ai_site_mark(ai, item->type, ps2_func_123350(x), ps2_func_123350(y),
                     code == -1 ? PS2_AI_PLACE_FREE : PS2_AI_PLACE_FAILED);
    if(item->type == WONDER)
        plan->wonder = 0;
    return 1;
}
