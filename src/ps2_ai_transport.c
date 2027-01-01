#include "ps2_ai_transport.h"

#include "ps2_ai.h"
#include "ps2_ai_script.h"
#include "ps2_ai_site.h"
#include "ps2_live_world.h"
#include "ps2_random.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { TOWN_CENTRE = 0x6D, SEARCH = 30, SN_FORWARD_BUILDERS = 0xE2 };
enum { ORDER_ATTACK = 700, ORDER_MOVE = 0x2C6, ORDER_BOARD = 0x2CD };

static int transport_error(const char *text) {
    fprintf(stderr, "ps2 ai transport: %s\n", text);
    return -1;
}

static ps2_object_t *mine(const ps2_live_world_t *w, const ps2_ai_player_t *ai, int32_t id) {
    ps2_object_t *o = id < 0 ? NULL : ps2_func_332E60(&w->registry, id);
    return o != NULL && o->master != NULL && o->state <= 2 &&
           o->owner == &w->players[ai->player_index] ? o : NULL;
}

static ps2_object_t *living(const ps2_live_world_t *w, int32_t id) {
    ps2_object_t *o = id < 0 ? NULL : ps2_func_332E60(&w->registry, id);
    return o != NULL && o->master != NULL && o->owner != NULL && o->state <= 2 &&
           o->hitpoints > 0.0f && o->f1C == NULL ? o : NULL;
}

static ps2_behavior_state_t *mind(const ps2_object_t *o) {
    return o->fC8 != NULL ? ((ps2_behavior_slot_t *)o->fC8)->state : NULL;
}

/* No action, or one that has ended. */
static int still(const ps2_object_t *o) {
    const ps2_action_state_t *a =
        o->fCC != NULL && o->fCC->head != NULL ? o->fCC->head->action : NULL;
    return a == NULL || a->f0C == 2;
}

static const ps2_object_t *first_town(const ps2_live_world_t *w, int player) {
    const ps2_object_list_t *own = &w->players[player].objects;
    for(int16_t i = 0; i < own->count; ++i)
        if(own->items[i] != NULL && own->items[i]->master != NULL && own->items[i]->state == 2 &&
           own->items[i]->master->id == TOWN_CENTRE)
            return own->items[i];
    return NULL;
}

/* ------------------------------------------------------------------------
 * The ship of a group. The original links both groups by their numbers
 * (+F4); here the passengers know their ship.
 * ------------------------------------------------------------------------ */

static int taken(const ps2_ai_units_t *u, int32_t ship) {
    for(int i = 0; i < u->group_count; ++i)
        if(u->groups[i].ship == ship)
            return 1;
    return 0;
}

int ps2_ai_transport_free(const ps2_ai_units_t *u) {
    for(int state = PS2_AI_GATHER; state >= 0; --state)
        for(int i = u->group_count; i-- > 0;)
            if(u->groups[i].type == PS2_AI_GROUP_TRANSPORT && u->groups[i].state == state &&
               !taken(u, u->groups[i].ids[0]))
                return i;
    return -1;
}

static int group_of_ship(const ps2_ai_units_t *u, int32_t ship) {
    for(int i = 0; i < u->group_count && ship >= 0; ++i)
        if(u->groups[i].type == PS2_AI_GROUP_TRANSPORT && u->groups[i].ids[0] == ship)
            return i;
    return -1;
}

int ps2_ai_transport_waits(const ps2_ai_group_t *g) {
    return g->state == PS2_AI_BOARD || g->state == PS2_AI_CAST_OFF || g->state == PS2_AI_LAND;
}

void ps2_ai_transport_wait(ps2_ai_group_t *g, const ps2_object_t *target) {
    g->state = PS2_AI_BOARD;
    g->target = target->id;
    g->last_x = target->x;
    g->last_y = target->y;
    g->tries = 0;
    g->ship = -1;
}

static void give_up(const ps2_live_world_t *w, ps2_ai_group_t *g) {
    g->state = PS2_AI_GATHER;
    g->target = -1;
    g->ship = -1;
    g->tries = 0;
    g->since = w->world_time_ms;
}

static int board(ps2_live_world_t *w, ps2_object_t *o, ps2_object_t *ship) { /* 2BBA50 */
    return ps2_live_world_garrison_unit(w, o, ship);
}

/* ------------------------------------------------------------------------
 * 29E360: a beach around the target, joined to it by land and to the ship by
 * water, with nothing in the way two tiles around. Since PS2_RULES_MINDS it
 * takes away for the enemies it remembers and the fights near it, see dangers().
 * ------------------------------------------------------------------------ */

static int is_water(int terrain) {
    return terrain == 1 || terrain == 0x16 || terrain == 0x17;
}

static int terrain_at(const ps2_live_world_t *w, int x, int y) {
    return w->map_copy.tiles[(size_t)y * (size_t)w->map_copy.width + (size_t)x].terrain;
}

static int clamped(int value, int size) {
    return value < 0 ? 0 : value >= size ? size - 1 : value;
}

typedef struct {
    int x0, y0, most;
    uint8_t tile[2 * SEARCH + 1][2 * SEARCH + 1];
} danger_map_t;

static void danger_add(danger_map_t *m, int x0, int y0, int x1, int y1, int much) { /* 1C1C70 */
    for(int y = y0 < m->y0 ? m->y0 : y0; y <= y1 && y <= m->y0 + 2 * SEARCH; ++y)
        for(int x = x0 < m->x0 ? m->x0 : x0; x <= x1 && x <= m->x0 + 2 * SEARCH; ++x) {
            uint8_t *at = &m->tile[y - m->y0][x - m->x0];
            *at = (uint8_t)(*at + much > 254 ? 254 : *at + much);
            if(*at > m->most)
                m->most = *at;
        }
}

static int danger_at(const danger_map_t *m, int x, int y) {
    return m->most > 0 ? SEARCH * m->tile[y - m->y0][x - m->x0] / m->most : 0;
}

/* 29E8C0 and 29EA50, around the target: what its owner sees from there, five
 * times more if it can shoot, and where the computer has fought against it.
 * The original puts the corner of both maps on the target, and reads outside
 * them for half of the places; here they are around it. NULL no memory. */
static danger_map_t *dangers(const ps2_live_world_t *w, const ps2_ai_player_t *ai, int owner,
                             int tx, int ty) {
    danger_map_t *m = calloc(2, sizeof *m);
    const ps2_ai_units_t *u = ai->units;
    if(m == NULL)
        return NULL;
    m[0].x0 = m[1].x0 = tx - SEARCH;
    m[0].y0 = m[1].y0 = ty - SEARCH;
    for(int32_t i = 0; u != NULL && i < u->sighting_count; ++i) {
        const ps2_object_t *o = u->sightings[i].player == owner
                                    ? ps2_func_332E60(&w->registry, u->sightings[i].id) : NULL;
        int x, y, r;
        if(o == NULL || o->master == NULL)
            continue;
        x = ps2_func_123350(o->x);
        y = ps2_func_123350(o->y);
        r = ps2_func_123350(o->master->los);
        danger_add(&m[0], x - r, y - r, x + r, y + r, o->master->attack_count > 0 ? 5 : 1);
    }
    for(int i = 0; ai->sites != NULL && i < PS2_AI_FIGHTS; ++i) {
        const ps2_ai_fight_t *f = &ai->sites->fight[i];
        if(f->used && f->against == owner)
            danger_add(&m[1], f->x0, f->y0, f->x1, f->y1, 1);
    }
    return m;
}

static int landing_place(ps2_live_world_t *w, ps2_object_t *leader, ps2_object_t *ship,
                         const ps2_object_t *target, int tx, int ty, int out[2]) {
    const int width = w->map_copy.width, height = w->map_copy.height;
    danger_map_t *danger = NULL;
    int gx = tx, gy = ty, near = -1, ground, sea, best = INT_MIN;
    out[0] = tx;
    out[1] = ty;
    if(target == NULL)
        return 0;
    for(int x = clamped(tx - 4, width); x <= clamped(tx + 4, width); ++x) /* 26A1B0 */
        for(int y = clamped(ty - 4, height); y <= clamped(ty + 4, height); ++y) {
            const int d = (x - tx) * (x - tx) + (y - ty) * (y - ty);
            if((terrain_at(w, x, y) == 2 || terrain_at(w, x, y) == 0) && (near < 0 || d < near)) {
                near = d;
                gx = x;
                gy = y;
            }
        }
    if((ground = ps2_ai_units_zone_at(w, leader, gx, gy)) < 0 ||
       (sea = ps2_ai_units_zone_at(w, ship, ps2_func_123350(ship->x),
                                   ps2_func_123350(ship->y))) < 0)
        return -1;
    if(w->session->rules >= PS2_RULES_MINDS &&
       (danger = dangers(w, w->ai_players[leader->owner->number], target->owner->number, tx,
                         ty)) == NULL)
        return transport_error("no memory to choose where to land");
    for(int x = clamped(tx - SEARCH, width); x <= clamped(tx + SEARCH, width); ++x)
        for(int y = clamped(ty - SEARCH, height); y <= clamped(ty + SEARCH, height); ++y) {
            int clear = 1, score;
            if(terrain_at(w, x, y) != 2 || !ps2_ai_units_seen(w, leader->owner->number, x, y) ||
               ps2_ai_units_zone_at(w, leader, x, y) != ground ||
               ps2_ai_units_zone_at(w, ship, x, y) != sea)
                continue;
            for(int i = clamped(x - 2, width); i <= clamped(x + 2, width) && clear; ++i)
                for(int j = clamped(y - 2, height); j <= clamped(y + 2, height) && clear; ++j) {
                    if(is_water(terrain_at(w, i, j)))
                        continue;
                    if((clear = ps2_func_1DD7E0(leader, &w->point_query_view, (float)i,
                                                (float)j)) < 0) {
                        free(danger);
                        return -1;
                    }
                }
            if(!clear)
                continue;
            score = ps2_func_123350(sqrtf((float)((tx - x) * (tx - x) + (ty - y) * (ty - y)))) +
                    ps2_func_1AAB30() % (SEARCH * 3);
            if(danger != NULL)
                score -= danger_at(&danger[0], x, y) + danger_at(&danger[1], x, y);
            if(score > best) {
                best = score;
                out[0] = x;
                out[1] = y;
            }
        }
    free(danger);
    return best != INT_MIN;
}

/* ------------------------------------------------------------------------
 * The trip.
 * ------------------------------------------------------------------------ */

static int run_board(ps2_live_world_t *w, ps2_ai_player_t *ai, ps2_ai_group_t *g) { /* 2B3180 */
    ps2_ai_units_t *u = ai->units;
    ps2_object_t *ship;
    int at = group_of_ship(u, g->ship), waiting = 0;
    if(at < 0) {
        g->ship = -1;
        if((at = ps2_ai_transport_free(u)) < 0)
            return 0;
        g->ship = u->groups[at].ids[0];
        u->groups[at].state = PS2_AI_CARRY;
    }
    if((ship = mine(w, ai, g->ship)) == NULL)
        return 0;
    if(ps2_func_268530(ship) < (int)ship->master->f01)
        for(int i = 0; i < g->count; ++i) {
            ps2_object_t *o = mine(w, ai, g->ids[i]);
            const ps2_behavior_state_t *state = o != NULL ? mind(o) : NULL;
            if(state == NULL || o->f1C == ship || state->f44[2] != -1)
                continue;
            waiting = 1;
            if(board(w, o, ship) < 0)
                return -1;
        }
    if(!waiting)
        g->state = PS2_AI_CAST_OFF;
    return 0;
}

/* 2AC0A0: the ship is full. Those left behind make a group of their own, or
 * none if they are fewer than three. */
static int leave_behind(ps2_live_world_t *w, ps2_ai_player_t *ai, int group) {
    ps2_ai_units_t *u = ai->units;
    ps2_ai_group_t *g = &u->groups[group], *rest;
    int16_t left[PS2_AI_GROUP_MEMBERS];
    int count = 0, inside = 0;
    for(int i = 0; i < g->count; ++i) {
        const ps2_object_t *o = mine(w, ai, g->ids[i]);
        if(o != NULL && o->f1C == NULL)
            left[count++] = g->ids[i];
        else
            g->ids[inside++] = g->ids[i];
    }
    g->count = (int16_t)inside;
    if(count < 3)
        return 0;
    if((rest = ps2_ai_units_new_group(u, g->type)) == NULL)
        return transport_error("no memory for a group");
    rest->since = w->world_time_ms;
    for(int i = 0; i < count; ++i) {
        rest->ids[rest->count++] = left[i];
        if(ps2_live_world_stop_unit(w, mine(w, ai, left[i])) < 0)
            return -1;
    }
    return 0;
}

static int run_cast_off(ps2_live_world_t *w, ps2_ai_player_t *ai, int group) { /* 2B33C0 */
    ps2_ai_units_t *u = ai->units;
    ps2_ai_group_t *g = &u->groups[group], *carrier;
    const int at = group_of_ship(u, g->ship);
    ps2_object_t *ship = at < 0 ? NULL : mine(w, ai, g->ship);
    int aboard = 1, place[2];
    if(ship == NULL) {
        give_up(w, g);
        return 0;
    }
    if(ps2_func_268530(ship) >= (int)ship->master->f01 && leave_behind(w, ai, group) < 0)
        return -1;
    g = &u->groups[group]; /* a new group may have moved them */
    for(int i = 0; i < g->count; ++i) {
        ps2_object_t *o = mine(w, ai, g->ids[i]);
        const ps2_behavior_state_t *state = o != NULL ? mind(o) : NULL;
        if(state == NULL)
            continue;
        if(o->f1C == NULL) {
            aboard = 0;
            if(state->f44[0] != ORDER_ATTACK && state->f44[0] != ORDER_BOARD &&
               board(w, o, ship) < 0)
                return -1;
        } else if(o->f1C != ship) { /* 2ABFA0 */
            memmove(&g->ids[i], &g->ids[i + 1],
                    sizeof *g->ids * (size_t)(--g->count - i));
            --i;
        } else if(state->f44[2] != -1 && ps2_live_world_stop_unit(w, o) < 0)
            return -1;
    }
    if(!aboard || g->count == 0)
        return 0;
    if(landing_place(w, mine(w, ai, g->ids[0]), ship, living(w, g->target),
                     ps2_func_123350(g->last_x), ps2_func_123350(g->last_y), place) < 0 ||
       ps2_live_world_unload_effect(w, ship, (float)place[0] + 0.5f,
                                    (float)place[1] + 0.5f) < 0)
        return -1;
    carrier = &u->groups[at];
    carrier->last_x = (float)place[0];
    carrier->last_y = (float)place[1];
    carrier->state = PS2_AI_CARRY;
    g->state = PS2_AI_LAND;
    g->tries = 0;
    return 0;
}

static int order(ps2_live_world_t *w, ps2_object_t *o, ps2_object_t *target, float x, float y) {
    if(ps2_group_leave(&w->group_view, o) < 0)
        return -1;
    return ps2_func_13A280(o, target, -1, x, y, o->z, &w->action_queue_view) < 0 ? -1 : 1;
}

/* 1 the unit can walk to the target, 0 not, -1 error. */
static int reaches(ps2_live_world_t *w, const ps2_object_t *o, const ps2_object_t *target) {
    const int zone = ps2_ai_units_zone_at(w, o, ps2_func_123350(o->x), ps2_func_123350(o->y));
    return zone < 0 ? -1 : ps2_ai_units_beside(w, o, target, zone);
}

static int run_land(ps2_live_world_t *w, ps2_ai_player_t *ai, ps2_ai_group_t *g) { /* 2B3750 */
    ps2_ai_units_t *u = ai->units;
    const int at = group_of_ship(u, g->ship);
    ps2_object_t *ship = at < 0 ? NULL : mine(w, ai, g->ship), *target = living(w, g->target);
    const ps2_object_t *town;
    int32_t ids[PS2_AI_GROUP_MEMBERS];
    int inside = 0, way;
    if(ship == NULL) {
        give_up(w, g);
        return 0;
    }
    for(int i = 0; i < g->count; ++i) {
        ps2_object_t *o = mine(w, ai, g->ids[i]);
        const ps2_behavior_state_t *state = o != NULL ? mind(o) : NULL;
        if(state == NULL)
            continue;
        if(o->f1C != NULL) {
            inside = 1;
        } else if(g->type == PS2_AI_GROUP_ATTACK && target != NULL) {
            if(state->f44[3] == target->id)
                continue;
            if((way = reaches(w, o, target)) < 0 ||
               (way && order(w, o, target, target->x, target->y) < 0))
                return -1;
        } else if(state->f44[0] != ORDER_MOVE && ps2_live_world_stop_unit(w, o) < 0)
            return -1;
    }
    if(inside) {
        if(still(ship) &&
           ps2_live_world_unload_effect(w, ship, u->groups[at].last_x + 0.5f,
                                        u->groups[at].last_y + 0.5f) < 0)
            return -1;
        return 0;
    }
    u->groups[at].state = PS2_AI_GATHER;
    if((town = first_town(w, ai->player_index)) != NULL &&
       order(w, ship, NULL, town->x, town->y) < 0)
        return -1;
    g->ship = -1;
    g->tries = 0;
    if(g->type != PS2_AI_GROUP_ATTACK) {
        g->state = PS2_AI_GATHER;
        return 0;
    }
    way = target == NULL ? 0 : reaches(w, mine(w, ai, g->ids[0]), target);
    if(way <= 0) {
        give_up(w, g);
        return way;
    }
    g->state = PS2_AI_ATTACK;
    for(int i = 0; i < g->count; ++i)
        ids[i] = g->ids[i];
    return ps2_live_world_order_units(w, target, target->x, target->y, ids, g->count) < 0 ? -1 : 0;
}

int ps2_ai_transport_run(ps2_live_world_t *w, ps2_ai_player_t *ai, int group) {
    ps2_ai_group_t *g = &ai->units->groups[group];
    switch(g->state) {
    case PS2_AI_BOARD: return run_board(w, ai, g);
    case PS2_AI_CAST_OFF: return run_cast_off(w, ai, group);
    case PS2_AI_LAND: return run_land(w, ai, g);
    default: return transport_error("the group is not waiting for a ship");
    }
}

/* ------------------------------------------------------------------------
 * Villagers that build ahead (2B25D0).
 * ------------------------------------------------------------------------ */

/* The first villagers of the list. The original could take the same one for
 * two groups; not here. */
static int new_builders(ps2_live_world_t *w, ps2_ai_player_t *ai, int count) {
    const ps2_object_list_t *own = &w->players[ai->player_index].objects;
    ps2_ai_units_t *u = ai->units;
    ps2_ai_group_t *g = NULL;
    for(int16_t i = 0; i < own->count && count > 0; ++i) {
        const ps2_object_t *o = own->items[i];
        if(o == NULL || o->master == NULL || o->state != 2 || o->master->unit_class != 4 ||
           o->fCC == NULL || ps2_ai_units_in_group(u, o->id))
            continue;
        if(g == NULL && (g = ps2_ai_units_new_group(u, PS2_AI_GROUP_BUILDERS)) == NULL)
            return transport_error("no memory for a group");
        if(g->count == PS2_AI_GROUP_MEMBERS)
            break;
        g->ids[g->count++] = (int16_t)o->id;
        --count;
        for(int k = 0; k < u->civil_count; ++k)
            if(u->civil[k] == o->id) {
                --u->civil_count;
                memmove(&u->civil[k], &u->civil[k + 1],
                        sizeof *u->civil * (size_t)(u->civil_count - k));
                memmove(&u->civil_walk[k], &u->civil_walk[k + 1],
                        sizeof *u->civil_walk * (size_t)(u->civil_count - k));
                break;
            }
    }
    return 0;
}

int ps2_ai_transport_tick(ps2_live_world_t *w, ps2_ai_player_t *ai) {
    ps2_ai_units_t *u = ai->units;
    const int wanted = ai->script != NULL ? ai->script->state.number[SN_FORWARD_BUILDERS] : 0;
    const ps2_object_t *town = first_town(w, ai->player_index);
    int have = 0;
    for(int i = 0; i < u->group_count; ++i) {
        ps2_ai_group_t *g = &u->groups[i];
        if(g->type == PS2_AI_GROUP_TRANSPORT && g->state == PS2_AI_CARRY && !taken(u, g->ids[0]))
            g->state = PS2_AI_GATHER;
        if(g->type == PS2_AI_GROUP_BUILDERS)
            have += g->count;
    }
    if(have < wanted && new_builders(w, ai, wanted - have) < 0)
        return -1;
    for(int i = 0; i < u->group_count && ps2_ai_transport_free(u) >= 0; ++i) {
        ps2_ai_group_t *g = &u->groups[i];
        ps2_object_t *leader, *target;
        int crosses, found, zone;
        if(g->type != PS2_AI_GROUP_BUILDERS || g->state > PS2_AI_GATHER ||
           (leader = mine(w, ai, g->ids[0])) == NULL || leader->f1C != NULL)
            continue;
        if(town != NULL) { /* once across, there they stay */
            zone = ps2_ai_units_zone_at(w, leader, ps2_func_123350(leader->x),
                                        ps2_func_123350(leader->y));
            if(zone < 0 || (found = ps2_ai_units_beside(w, leader, town, zone)) < 0)
                return -1;
            if(!found)
                continue;
        }
        if((found = ps2_ai_units_choose_target(w, ai, g, PS2_AI_ONLY_ACROSS, &target,
                                               &crosses)) < 0)
            return -1;
        if(found && crosses)
            ps2_ai_transport_wait(g, target);
    }
    return 0;
}
