#ifdef __clang__
#pragma STDC FP_CONTRACT OFF
#endif
#include "ps2_ai_script.h"
#include "ps2_ai_transport.h"
#include "ps2_ai_units.h"
#include "ps2_live_world.h"
#include "ps2_math.h"
#include "ps2_object.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/* What the computers look after around their town centre every turn: loads,
 * the garrison, repairs and what the enemy builds there (cases 9, C, F and 11
 * of 2B0230). */

enum { TOWN_SIZE = 0x4A, GATHER_DEFENDERS = 0xE8, FIRST_SIGHT = 0xA7, BUILDERS = 4 };
enum { VILLAGER = 4, KING = 59, TOWER = 52 };
/* Orders of a unit: 2BC, 2BE, 2C6, 2CD and 2CE. */
enum { ORDER_ATTACK = 700, ORDER_WALK = 0x2C6 };
enum { DOES_ATTACK = 600, DOES_BUILD = 0x25A, DOES_EXPLORE = 0x262, DOES_REPAIR = 0x26A };

static int town_error(const char *what) {
    fprintf(stderr, "ps2 ai town: %s\n", what);
    return -1;
}

static int outside(const ps2_object_t *o) {
    return o != NULL && o->master != NULL && o->owner != NULL && o->state == 2 && o->f1C == NULL;
}

static int is_villager(const ps2_object_t *o) {
    return outside(o) && o->master->unit_class == VILLAGER && o->fCC != NULL;
}

static int is_soldier(const ps2_object_t *o) {
    static const uint8_t classes[] = {0, 6, 12, 13, 23, 24, 25, 26, 28, 35, 36, 44, 45, 46, 47,
                                      50, 51, 54, 55, 56, 57};
    return outside(o) && o->fCC != NULL && o->master->attack_count > 0 &&
           memchr(classes, o->master->unit_class, sizeof classes) != NULL;
}

static float distance(const ps2_object_t *a, const ps2_object_t *b) {
    float d;
    return ps2_func_2690D0(a, b, &d) < 0 ? INFINITY : d;
}

static const ps2_behavior_state_t *mind(const ps2_object_t *o) {
    const ps2_behavior_slot_t *slot = o->fC8;
    return slot != NULL ? slot->state : NULL;
}

static int32_t order_of(const ps2_object_t *o) { /* 147170 */
    return mind(o) != NULL ? mind(o)->f44[0] : -1;
}

static int32_t work_of(const ps2_object_t *o) { /* 1471A0 */
    return mind(o) != NULL ? mind(o)->f44[2] : -1;
}

static ps2_object_t *target_of(const ps2_live_world_t *w, const ps2_object_t *o) { /* 1471C0 */
    const ps2_action_state_t *a = o->fCC->head != NULL ? o->fCC->head->action : NULL;
    if(mind(o) != NULL && mind(o)->f44[3] >= 0)
        return ps2_func_332E60(&w->registry, mind(o)->f44[3]);
    return a != NULL ? a->target : NULL;
}

static int is_idle(const ps2_object_t *o) {
    const ps2_action_state_t *a = o->fCC->head != NULL ? o->fCC->head->action : NULL;
    return a == NULL || a->f0C < 4u || a->f0C == 13u || a->f0C == 14u;
}

static int order(ps2_live_world_t *w, ps2_object_t *o, ps2_object_t *target, float x, float y) {
    int32_t id = o->id;
    return ps2_live_world_order_units(w, target, x, y, &id, 1) < 0 ? -1 : 1;
}

static ps2_object_t *town_centre(const ps2_live_world_t *w, int player) {
    const ps2_object_list_t *own = &w->players[player].objects;
    for(int16_t i = 0; i < own->count; ++i)
        if(outside(own->items[i]) && own->items[i]->master->id == 109)
            return own->items[i];
    return NULL;
}

/* 29F510: where a load is taken. */
static int takes(int building, int resource) {
    if(building == 109)
        return resource >= 0 && (resource <= 3 || (resource >= 15 && resource <= 17));
    return building == 584 ? resource == 2 || resource == 3 :
           building == 562 ? resource == 1 :
           building == 68 && (resource == 0 || (resource >= 15 && resource <= 17));
}

/* 2B5A40: a villager with nothing to do does not keep its load. */
static int bring_loads(ps2_live_world_t *w, int p) {
    const ps2_object_list_t *own = &w->players[p].objects;
    for(int16_t i = 0; i < own->count; ++i) {
        ps2_object_t *v = own->items[i], *best = NULL;
        float near = 1000.0f;
        if(!is_villager(v) || v->carried_amount <= 0.0f || !is_idle(v))
            continue;
        for(int16_t k = 0; k < own->count; ++k) {
            ps2_object_t *b = own->items[k];
            float d;
            if(!outside(b) || !takes(b->master->id, v->carried_resource) ||
               !ps2_live_world_same_land(w, v, b))
                continue;
            d = sqrtf((b->x - v->x) * (b->x - v->x) + (b->y - v->y) * (b->y - v->y));
            if(best == NULL || d < near) {
                best = b;
                near = d;
            }
        }
        if(best != NULL && order(w, v, best, best->x, best->y) < 0)
            return -1;
    }
    return 0;
}

/* 297AE0. */
static int is_target(const ps2_object_t *o) {
    const int c = o->master->unit_class;
    return c == TOWER || c == 39 || c == 27 || c == 49 || c == 3;
}

/* 2A4000: what others than allies have in the town, as far as it was seen. */
static int intrudes(const ps2_live_world_t *w, int p, const ps2_object_t *town,
                    const ps2_object_t *o, int32_t size) {
    const int q = o != NULL && o->owner != NULL ? o->owner->number : -1;
    return outside(o) && q >= 0 && q != p && (q != 0 || o->master->id == 126) &&
           w->diplomacy[p][q] != 0 && ps2_ai_units_knows(w, p, o) &&
           distance(town, o) <= (float)size;
}

static int in_sight(const ps2_live_world_t *w, int p, const ps2_object_t *o) {
    return w->visibility[p] == NULL ||
           ps2_func_1378C0(w->visibility[p], ps2_func_123350(o->x), ps2_func_123350(o->y)) == 0x0F;
}

/* 2C2590: when nobody that fights is within its reach, everyone but a king
 * leaves a building. */
static int let_out(ps2_live_world_t *w, int p, const ps2_object_t *town, int32_t size) {
    const ps2_object_list_t *own = &w->players[p].objects;
    for(int16_t i = 0; i < own->count; ++i) {
        ps2_object_t *b = own->items[i];
        float reach;
        int danger = 0;
        if(!outside(b) || !is_target(b) || ps2_func_268530(b) <= 0 || ps2_func_26AD20(b, 0x10) > 0)
            continue;
        reach = b->master->fF8 < 1.0f ? b->master->los : b->master->fF8;
        for(int q = 0; town != NULL && q < (int)w->registry.player_count && !danger; ++q)
            for(int16_t k = 0; k < w->players[q].objects.count && !danger; ++k) {
                const ps2_object_t *e = w->players[q].objects.items[k];
                danger = e != NULL && e->master != NULL && !is_target(e) &&
                         e->master->unit_class != VILLAGER && intrudes(w, p, town, e, size) &&
                         in_sight(w, p, e) && distance(b, e) <= reach;
            }
        if(danger)
            continue;
        for(int k = ps2_func_268530(b); --k >= 0;) {
            ps2_object_t *o = ps2_func_268590(b, k);
            if(o != NULL && o->master != NULL && o->f118 == 0 && o->owner == b->owner &&
               o->master->unit_class != KING && ps2_live_world_let_out(w, b, o) < 0)
                return -1;
        }
    }
    return 0;
}

/* 2C1510: what matters most of what somebody builds in the town. */
static int32_t matters(int id) {
    static const struct { int16_t id; int32_t value; } list[] = {
        {0x48, 2}, {0x75, 3}, {0x9B, 3}, {0x1E7, 4}, {0x256, 5}, {199, 10}, {0x32, 10},
        {0xD1, 20}, {0x67, 20}, {0x232, 30}, {0x44, 40}, {0x248, 50}, {0x54, 100}, {0x46, 250},
        {0x2D, 500}, {0x65, 500}, {0x31, 500}, {0x68, 500}, {0x0C, 500}, {0x57, 500},
        {0x6D, 1000}, {0x4F, 2000}, {0xEA, 3000}, {0xEB, 4000}, {0xEC, 5000}, {0x52, 10000},
        {0x114, 20000}};
    for(size_t i = 0; i < sizeof list / sizeof *list; ++i)
        if(list[i].id == id)
            return list[i].value;
    return -1;
}

/* 2A3AE0. Villagers go only for towers that cannot shoot at their feet and
 * that no other building there covers (2A4380). */
static ps2_object_t *worst(ps2_live_world_t *w, int p, const ps2_object_t *town, int32_t size,
                           const ps2_object_t *unit) {
    ps2_object_t *best = NULL;
    float most = 0.0f;
    for(int q = 1; q < (int)w->registry.player_count && q < PS2_SCN_MAX_PLAYERS; ++q)
        for(int16_t i = 0; i < w->players[q].objects.count; ++i) {
            ps2_object_t *b = w->players[q].objects.items[i];
            float value;
            int covered = 0;
            if(b == NULL || b->master == NULL || !is_target(b) || !intrudes(w, p, town, b, size) ||
               b->hitpoints == 0.0f)
                continue;
            if(unit->master->unit_class == VILLAGER) {
                if(b->master->unit_class != TOWER || b->master->f118 < 1e-7f)
                    continue;
                for(int r = 1; r < (int)w->registry.player_count && r < PS2_SCN_MAX_PLAYERS; ++r)
                    for(int16_t k = 0; k < w->players[r].objects.count && !covered; ++k) {
                        const ps2_object_t *o = w->players[r].objects.items[k];
                        covered = o != b && o != NULL && o->master != NULL && is_target(o) &&
                                  intrudes(w, p, town, o, size) &&
                                  distance(o, b) < o->master->fF8 + 1.0f;
                    }
                if(covered)
                    continue;
            }
            value = (float)matters(b->master->id) - distance(unit, b) * 10.0f - 0.2f * b->hitpoints;
            if(best == NULL || value > most) {
                best = b;
                most = value;
            }
        }
    return best;
}

/* 2C11A0. */
static int defend(ps2_live_world_t *w, int p, const ps2_object_t *town, int32_t size,
                  ps2_object_t *o) {
    const ps2_action_state_t *a = o->fCC->head != NULL ? o->fCC->head->action : NULL;
    const int villager = o->master->unit_class == VILLAGER;
    ps2_object_t *target;
    int32_t now = -1;
    int zone;
    if(a != NULL && (a->kind == 0x7C || a->kind == 0x7D))
        return 0;
    if(work_of(o) == DOES_ATTACK) {
        if((target = target_of(w, o)) != NULL && target->master != NULL) {
            if(!is_target(target))
                return 0;
            now = matters(target->master->id);
        }
    } else if(!villager && work_of(o) != -1 && work_of(o) != DOES_EXPLORE)
        return 0;
    if(villager && (order_of(o) == ORDER_WALK || order_of(o) == ORDER_ATTACK))
        return 0;
    target = worst(w, p, town, size, o);
    if(target == NULL || matters(target->master->id) <= now)
        return 0;
    zone = ps2_ai_units_zone_at(w, o, ps2_func_123350(o->x), ps2_func_123350(o->y));
    if(zone < 0 || !ps2_ai_units_beside(w, o, target, zone))
        return 0;
    return order(w, o, target, target->x, target->y);
}

/* 2C19A0: villagers do not chase others out of the town, and with less than
 * two soldiers two of them go for each one that builds in it. */
static int against_builders(ps2_live_world_t *w, int p, const ps2_object_t *town, int32_t size) {
    const ps2_object_list_t *own = &w->players[p].objects;
    int soldiers = 0;
    for(int16_t i = 0; i < own->count; ++i) {
        ps2_object_t *v = own->items[i], *target;
        soldiers += is_soldier(v);
        if(is_villager(v) && order_of(v) == ORDER_ATTACK && (target = target_of(w, v)) != NULL &&
           target->master != NULL && target->master->unit_class == VILLAGER &&
           distance(town, v) > (float)size && ps2_live_world_stop_unit(w, v) < 0)
            return -1;
    }
    if(soldiers >= 2)
        return 0;
    for(int q = 1; q < (int)w->registry.player_count && q < PS2_SCN_MAX_PLAYERS; ++q)
        for(int16_t i = 0; i < w->players[q].objects.count; ++i) {
            ps2_object_t *e = w->players[q].objects.items[i];
            int sent = 0, limit, fought = 0;
            if(!is_villager(e) || !intrudes(w, p, town, e, size) || !in_sight(w, p, e) ||
               work_of(e) != DOES_BUILD)
                continue;
            for(int16_t k = 0; k < own->count; ++k) {
                const ps2_object_t *o = own->items[k];
                const int fights = (is_villager(o) || is_soldier(o)) && work_of(o) == DOES_ATTACK &&
                                   target_of(w, o) == e;
                sent += fights && is_villager(o);
                fought += fights && is_soldier(o);
            }
            limit = 2 - sent;
            for(int16_t k = 0; k < own->count && sent < limit && fought == 0; ++k) {
                ps2_object_t *v = own->items[k];
                if(!is_villager(v) || work_of(v) == DOES_ATTACK || order_of(v) == ORDER_ATTACK ||
                   order_of(v) == ORDER_WALK || distance(v, e) > 10.0f ||
                   !ps2_live_world_same_land(w, v, e))
                    continue;
                if(order(w, v, e, e->x, e->y) < 0)
                    return -1;
                ++sent;
            }
        }
    return 0;
}

/* 2C0BF0: first the soldiers on their own, then the groups near the town and,
 * if no soldier went, the villagers. */
static int clear_town(ps2_live_world_t *w, ps2_ai_player_t *ai, const ps2_object_t *town,
                      int32_t size) {
    const int p = ai->player_index;
    const ps2_object_list_t *own = &w->players[p].objects;
    int sent = 0, any = 0, r;
    for(int q = 1; q < (int)w->registry.player_count && q < PS2_SCN_MAX_PLAYERS && !any; ++q)
        for(int16_t i = 0; i < w->players[q].objects.count && !any; ++i) {
            const ps2_object_t *b = w->players[q].objects.items[i];
            any = b != NULL && b->master != NULL && is_target(b) && intrudes(w, p, town, b, size);
        }
    if(!any)
        return 0;
    for(int16_t i = 0; i < own->count; ++i)
        if(is_soldier(own->items[i]) && !ps2_ai_units_in_group(ai->units, own->items[i]->id)) {
            if((r = defend(w, p, town, size, own->items[i])) < 0)
                return -1;
            sent += r;
        }
    for(int i = 0; i < ai->units->group_count; ++i) {
        ps2_ai_group_t *g = &ai->units->groups[i];
        ps2_object_t *leader, *target;
        int32_t now = -1;
        int zone;
        if(g->type != PS2_AI_GROUP_ATTACK || g->count < 1 ||
           (g->state > PS2_AI_ATTACK && g->state != PS2_AI_LOOK) ||
           hypotf(g->last_x - town->x, g->last_y - town->y) >= 1.2f * (float)size)
            continue;
        leader = ps2_func_332E60(&w->registry, g->ids[0]);
        if(!outside(leader))
            continue;
        if(g->state == PS2_AI_ATTACK) {
            target = g->target < 0 ? NULL : ps2_func_332E60(&w->registry, g->target);
            if(target != NULL && target->master != NULL) {
                if(!is_target(target))
                    continue;
                now = matters(target->master->id);
            }
        }
        target = worst(w, p, town, size, leader);
        if(target == NULL || target->id == g->target || matters(target->master->id) < now ||
           matters(target->master->id) <= matters(0x46))
            continue;
        zone = ps2_ai_units_zone_at(w, leader, ps2_func_123350(leader->x),
                                    ps2_func_123350(leader->y));
        if(zone < 0 || !ps2_ai_units_beside(w, leader, target, zone))
            continue;
        if(ps2_ai_units_send(w, g, target) < 0)
            return -1;
    }
    for(int16_t i = 0; i < own->count && sent == 0; ++i)
        if(is_villager(own->items[i]) && defend(w, p, town, size, own->items[i]) < 0)
            return -1;
    return 0;
}

/* 144FE0: the most damaged one of a kind, by its share. */
static ps2_object_t *most_damaged(const ps2_live_world_t *w, int p, int id, int even_attacked) {
    const ps2_object_list_t *own = &w->players[p].objects;
    ps2_object_t *best = NULL;
    int most = 0;
    for(int16_t i = 0; i < own->count; ++i) {
        ps2_object_t *b = own->items[i];
        int lost;
        if(!outside(b) || b->master->id != id || b->master->hitpoints <= 0 || b->f3B != 0 ||
           (!even_attacked && ps2_func_26AD20(b, 0x10) > 0))
            continue;
        lost = ps2_func_123350((float)b->master->hitpoints - b->hitpoints) * 100 /
               b->master->hitpoints;
        if(lost > most) {
            most = lost;
            best = b;
        }
    }
    return best;
}

/* Case C: one villager at a time repairs the wonder, the castles and the
 * monasteries, as long as there are builders to spare. */
static int repair(ps2_live_world_t *w, ps2_ai_player_t *ai) {
    const ps2_object_list_t *own = &w->players[ai->player_index].objects;
    const int32_t *number = ai->script->state.number;
    ps2_object_t *b = NULL, *best = NULL;
    float near = 0.0f;
    int builders = 0, wonder = 0;
    if(w->world_time_ms < 90000u && ps2_ai_units_explored(w, ai->player_index) < number[FIRST_SIGHT])
        return 0;
    for(int16_t i = 0; i < own->count; ++i) {
        wonder |= outside(own->items[i]) && own->items[i]->master->id == 0x114;
        builders += is_villager(own->items[i]) && work_of(own->items[i]) == DOES_BUILD;
    }
    if(!wonder && builders >= number[BUILDERS])
        return 0;
    if((!wonder || (b = most_damaged(w, ai->player_index, 0x114, 1)) == NULL) &&
       (b = most_damaged(w, ai->player_index, 0x52, 0)) == NULL &&
       (b = most_damaged(w, ai->player_index, 0x68, 0)) == NULL)
        return 0;
    for(int16_t i = 0; i < own->count; ++i) { /* 2B8E30 */
        ps2_object_t *v = own->items[i];
        float d;
        if(!is_villager(v))
            continue;
        if(work_of(v) == DOES_REPAIR && target_of(w, v) == b)
            return 0;
        if(v->master->id == 259 || v->master->id == 214 || v->carried_amount > 7.0f ||
           order_of(v) == 0x2BE || order_of(v) == 0x2CE || order_of(v) == ORDER_ATTACK ||
           order_of(v) == 0x2CD || !ps2_live_world_same_land(w, v, b))
            continue;
        d = hypotf(v->x - b->x, v->y - b->y);
        if(best == NULL || d < near) {
            best = v;
            near = d;
        }
    }
    return best == NULL ? 0 : order(w, best, b, b->x, b->y);
}

/* 2C0850: soldiers with nothing to do wait next to the last building that
 * matters (2B0D70). */
static int gather(ps2_live_world_t *w, ps2_ai_player_t *ai, const ps2_object_t *town,
                  int32_t size) {
    static const int16_t kinds[] = {87, 12, 82, 104, 49, 101};
    const ps2_object_list_t *own = &w->players[ai->player_index].objects;
    const ps2_object_t *place = town;
    for(int16_t i = 0; i < own->count; ++i)
        for(size_t k = 0; outside(own->items[i]) && k < sizeof kinds / sizeof *kinds; ++k)
            if(own->items[i]->master->id == kinds[k] && distance(own->items[i], town) < (float)size &&
               (place == town || own->items[i]->id > place->id))
                place = own->items[i];
    for(int16_t i = 0; i < own->count; ++i) {
        ps2_object_t *o = own->items[i];
        if(!is_soldier(o) || ps2_ai_units_in_group(ai->units, o->id) || !is_idle(o) ||
           work_of(o) != -1 || hypotf(o->x - place->x, o->y - place->y) < 7.0f ||
           !ps2_live_world_same_land(w, o, place))
            continue;
        if(order(w, o, NULL, place->x, place->y) < 0)
            return -1;
    }
    return 0;
}

int ps2_ai_town_turn(ps2_live_world_t *w, ps2_ai_player_t *ai) {
    const int p = ai->player_index;
    const ps2_object_t *town;
    int32_t size;
    if(ai->script == NULL || ai->units == NULL)
        return 0;
    town = town_centre(w, p);
    size = ai->script->state.number[TOWN_SIZE];
    if(town != NULL &&
       (against_builders(w, p, town, size) < 0 || clear_town(w, ai, town, size) < 0))
        return town_error("the town could not be defended");
    if(repair(w, ai) < 0)
        return town_error("a repair failed");
    if(bring_loads(w, p) < 0 || let_out(w, p, town, size) < 0)
        return town_error("villagers could not be ordered");
    /* Once a minute; a turn is two seconds. */
    if(town != NULL && ai->script->state.number[GATHER_DEFENDERS] == 1 &&
       !ai->script->state.under_attack && w->world_time_ms % 60000u < 2000u &&
       gather(w, ai, town, size) < 0)
        return town_error("the soldiers could not gather");
    return 0;
}
