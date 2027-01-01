#include "ps2_ai_site.h"
#include "ps2_ai_units.h"

#include "ps2_ai.h"
#include "ps2_ai_script.h"
#include "ps2_ai_transport.h"
#include "ps2_combat.h"
#include "ps2_live_world.h"
#include "ps2_random.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------------
 * Strategic numbers (tactical part+858), with the defaults of 2A6BB0. They
 * live in ai->sn from SN_FIRST on, and are saved there: only add at the end.
 * ------------------------------------------------------------------------ */

enum { AS_IT_IS, BY_SIZE, BY_PERCENT, UP_TO_ONE, UP_TO_THIRTY };

enum {
    SN_FIRST = 64,
    SN_CIVIL_PERCENT = SN_FIRST, SN_CIVIL_CAP, SN_CIVIL_LEAST, SN_EXPLORERS,
    SN_EXPLORED_ENOUGH, SN_EXPLORED_HALF, SN_ENEMY_OBJECTS, SN_EXPLORE_GROUPS,
    SN_EXPLORE_SIZE, SN_BOAT_EXPLORE_GROUPS, SN_BOAT_EXPLORE_SIZE, SN_IDLE_LIMIT,
    SN_GATHER_SPACING, SN_ATTACK_SOLDIERS, SN_ATTACK_BOATS, SN_DO_NOT_SCALE,
    SN_FORM_DISTANCE, SN_FISH_DROP, SN_DOCK_WATER, SN_SPECIAL_ATTACK, SN_END
};

static const struct {
    const char *name;
    int16_t value;
    uint8_t limit;
} numbers[SN_END - SN_FIRST] = {
    {"sn-percent-civilian-explorers", 34, AS_IT_IS},      /* 00 */
    {"sn-cap-civilian-explorers", 2, AS_IT_IS},           /* 03 */
    {"sn-minimum-civilian-explorers", 0, AS_IT_IS},       /* 23 */
    {"sn-total-number-explorers", 4, AS_IT_IS},           /* 12 */
    {"sn-percent-exploration-required", 100, AS_IT_IS},   /* 20 */
    {"sn-percent-half-exploration", 50, AS_IT_IS},        /* B3 */
    {"sn-number-enemy-objects-required", 10, AS_IT_IS},   /* 91 */
    {"sn-number-explore-groups", 0, AS_IT_IS},            /* 2A */
    {"sn-minimum-explore-group-size", 1, UP_TO_ONE},      /* 2B */
    {"sn-number-boat-explore-groups", 0, AS_IT_IS},       /* 3D */
    {"sn-minimum-boat-explore-group-size", 1, AS_IT_IS},  /* 3E */
    {"sn-consecutive-idle-unit-limit", 15, AS_IT_IS},     /* 4C */
    {"sn-attack-group-gather-spacing", 4, AS_IT_IS},      /* 29 */
    {"sn-percent-attack-soldiers", 75, BY_PERCENT},       /* E3 */
    {"sn-percent-attack-boats", 75, BY_PERCENT},          /* E4 */
    {"sn-do-not-scale-for-difficulty-level", 0, AS_IT_IS}, /* E5 */
    {"sn-group-form-distance", 20, UP_TO_THIRTY},         /* E6 */
    {"sn-maximum-fish-boat-drop-distance", -1, AS_IT_IS}, /* EC */
    {"sn-minimum-water-body-size-for-dock", 300, AS_IT_IS}, /* 70 */
    {"sn-special-attack-type1", -1, AS_IT_IS}             /* 6A */
};
_Static_assert(SN_END <= 128, "strategic numbers do not fit in ai->sn");

int ps2_ai_units_symbol(const char *name) {
    for(int i = 0; i < SN_END - SN_FIRST; ++i)
        if(strcmp(numbers[i].name, name) == 0)
            return SN_FIRST + i;
    return -1;
}

int32_t ps2_ai_units_scaled(const ps2_live_world_t *w, const ps2_ai_player_t *ai,
                            int sn, int32_t value) {
    static const float part[5] = {1.0f, 1.0f, 0.75f, 0.5f, 0.25f};
    if(sn < SN_FIRST || sn >= SN_END)
        return value;
    switch(numbers[sn - SN_FIRST].limit) {
    case BY_PERCENT:
        if(value > 0 && ai->sn[SN_DO_NOT_SCALE] != 1 && w->difficulty < 5) {
            value = ps2_func_123350((float)value * part[w->difficulty]);
            return value == 0 ? 1 : value;
        }
        return value;
    case UP_TO_ONE: return value > 1 ? 1 : value;
    case UP_TO_THIRTY: return value > 30 ? 30 : value;
    default: return value;
    }
}

/* ------------------------------------------------------------------------
 * Small questions about the world.
 * ------------------------------------------------------------------------ */

static int ai_units_error(const char *text) {
    fprintf(stderr, "ps2 ai units: %s\n", text);
    return -1;
}

static ps2_object_t *unit_of(const ps2_live_world_t *w, int32_t id) {
    return id < 0 ? NULL : ps2_func_332E60(&w->registry, id);
}

static int alive(const ps2_object_t *o) {
    return o != NULL && o->master != NULL && o->owner != NULL && o->state <= 2;
}

static float distance2(const ps2_object_t *a, float x, float y) {
    return (a->x - x) * (a->x - x) + (a->y - y) * (a->y - y);
}

static int in_map(const ps2_live_world_t *w, int x, int y) {
    return x >= 0 && y >= 0 && x < w->map_copy.width && y < w->map_copy.height;
}

/* 0 never seen, 0x80 seen before, 0x0F in sight. */
static int sight(const ps2_live_world_t *w, int p, int x, int y) {
    const ps2_visibility_t *view = w->visibility[p];
    uint32_t flags;
    if(view == NULL)
        return 0x0F;
    if(x < 0 || y < 0 || x >= view->width || y >= view->height || view->counts == NULL)
        return ps2_func_1378C0(view, x, y);
    /* The same without its checks: explorers ask for the whole map at once. */
    flags = view->registry->visibility_tiles[y * view->width + x];
    if((flags & view->owner->fog_visible_mask) != 0)
        return 0x0F;
    return (flags & view->owner->fog_explored_mask) != 0 ? 0x80 : 0;
}

int ps2_ai_units_seen(const ps2_live_world_t *w, int player, int x, int y) {
    return in_map(w, x, y) && sight(w, player, x, y) != 0;
}

/* Where an id is in the memory, or where it would go. */
static int32_t sighting_at(const ps2_ai_units_t *u, int32_t id) {
    int32_t low = 0, high = u->sighting_count;
    while(low < high) {
        const int32_t middle = (low + high) / 2;
        if(u->sightings[middle].id < id)
            low = middle + 1;
        else
            high = middle;
    }
    return low;
}

const ps2_ai_sighting_t *ps2_ai_units_sighting(const ps2_ai_units_t *u, int32_t id) {
    const int32_t at = sighting_at(u, id);
    return at < u->sighting_count && u->sightings[at].id == id ? &u->sightings[at] : NULL;
}

/* 297390 leaves out what nobody has begun to build. */
static int not_begun(const ps2_object_t *o, const ps2_object_player_t *me) {
    const ps2_object_t *whole = o->f130 != NULL ? o->f130 : o;
    return whole->pool_type == 0x50 && whole->owner != me && ps2_func_26AD20(whole, 0x800);
}

/* 297390: whether q tells p what it sees, sn-coop-share-information. */
static int tells(const ps2_live_world_t *w, int q, int p) {
    const ps2_ai_player_t *ally = q == p ? NULL : w->ai_players[q];
    return ally != NULL && ally->script != NULL && ally->script->state.number[0xC2] == 1 &&
           w->diplomacy[q][p] == 0 && w->diplomacy[p][q] == 0;
}

int ps2_ai_units_knows(const ps2_live_world_t *w, int player, const ps2_object_t *o) {
    const int x = ps2_func_123350(o->x), y = ps2_func_123350(o->y);
    const int now = w->session->rules >= PS2_RULES_HEIGHTS;
    const ps2_object_player_t *me = &w->players[player];
    const ps2_ai_units_t *u = w->ai_players[player] != NULL ? w->ai_players[player]->units : NULL;
    int seen;
    if(now && not_begun(o, me))
        return 0;
    /* 6C: everybody hears of a wonder. */
    if(now && o->master->id == 0x114 && (o->state == 0 || o->state == 2))
        return 1;
    if(!in_map(w, x, y))
        return 0;
    seen = sight(w, player, x, y);
    if(w->session->rules >= PS2_RULES_MINDS && u != NULL && o->owner != NULL && o->owner != me &&
       o->owner->number > 0)
        return seen == 0x0F || ps2_ai_units_sighting(u, o->id) != NULL;
    if(seen > 0)
        return 1;
    if(!now || o->owner == NULL || o->owner->number == 0 || w->registry.player_count <= 3)
        return 0;
    for(int q = 1; (size_t)q < w->registry.player_count && q < PS2_SCN_MAX_PLAYERS; ++q)
        if(tells(w, q, player) && sight(w, q, x, y) > 0)
            return 1;
    return 0;
}

/* 297000: a new one goes to the place of the oldest when there is no room. */
static int note(const ps2_live_world_t *w, ps2_ai_units_t *u, const ps2_object_t *o) {
    int32_t at = sighting_at(u, o->id);
    ps2_ai_sighting_t *s;
    if(at == u->sighting_count || u->sightings[at].id != o->id) {
        if(u->sighting_count == PS2_AI_SIGHTINGS) {
            int32_t oldest = 0;
            for(int32_t i = 1; i < u->sighting_count; ++i)
                if(u->sightings[i].when < u->sightings[oldest].when)
                    oldest = i;
            --u->sighting_count;
            memmove(&u->sightings[oldest], &u->sightings[oldest + 1],
                    (size_t)(u->sighting_count - oldest) * sizeof *u->sightings);
            at -= oldest < at;
        } else if(u->sighting_count == u->sighting_capacity) {
            int32_t capacity = u->sighting_capacity == 0 ? 32 : u->sighting_capacity * 2;
            if(capacity > PS2_AI_SIGHTINGS)
                capacity = PS2_AI_SIGHTINGS;
            s = realloc(u->sightings, (size_t)capacity * sizeof *s);
            if(s == NULL)
                return ai_units_error("no memory to remember what is seen");
            u->sightings = s;
            u->sighting_capacity = capacity;
        }
        memmove(&u->sightings[at + 1], &u->sightings[at],
                (size_t)(u->sighting_count - at) * sizeof *u->sightings);
        ++u->sighting_count;
        u->sightings[at].counted = 1;
    }
    s = &u->sightings[at];
    s->id = (int16_t)o->id;
    s->master = o->master->id;
    s->player = (uint8_t)o->owner->number;
    s->x = (uint8_t)ps2_func_123350(o->x);
    s->y = (uint8_t)ps2_func_123350(o->y);
    s->when = w->world_time_ms;
    return 0;
}

/* 2A07D0, every five minutes: what was destroyed is forgotten only here, and
 * what nobody has seen for twenty minutes stops counting. */
static void recount(const ps2_live_world_t *w, ps2_ai_units_t *u) {
    const uint32_t now = w->world_time_ms, since = now < 1200000u ? 0 : now - 1200000u;
    int32_t kept = 0;
    if(now - u->recounted_ms <= 300000u)
        return;
    for(int32_t i = 0; i < u->sighting_count; ++i) {
        ps2_ai_sighting_t s = u->sightings[i];
        if(unit_of(w, s.id) == NULL)
            continue;
        s.counted = s.when >= since;
        u->sightings[kept++] = s;
    }
    u->sighting_count = kept;
    u->recounted_ms = now;
}

/* 297930 and 29ACF0: gates, trade carts and the like are not worth a note. */
static int worth_note(const ps2_object_t *o) {
    const int c = o->master->unit_class;
    return c == 0 || (c >= 2 && c <= 4) || c == 6 || c == 10 || c == 12 || c == 13 || c == 17 ||
           c == 18 || (c >= 20 && c <= 28) || c == 35 || c == 36 || c == 42 ||
           (c >= 43 && c <= 47) || (c >= 49 && c <= 57) || c == 59;
}

/* 294150: what there is on a tile that p has just explored. */
int ps2_ai_units_found(ps2_live_world_t *w, int p, const ps2_object_t *o) {
    if(w->session->rules < PS2_RULES_MINDS || !alive(o) || o->owner->number <= 0 ||
       !worth_note(o) ||
       (o->master->f57 == 0 &&
        sight(w, p, ps2_func_123350(o->x), ps2_func_123350(o->y)) != 0x0F))
        return 0;
    for(int q = 1; (size_t)q < w->registry.player_count && q < PS2_SCN_MAX_PLAYERS; ++q) {
        const ps2_ai_player_t *ai = w->ai_players[q];
        if(ai == NULL || ai->units == NULL || o->owner == &w->players[q] ||
           not_begun(o, &w->players[q]) ||
           (q != p && (w->registry.player_count <= 3 || !tells(w, p, q))))
            continue;
        if(note(w, ai->units, o) < 0)
            return -1;
    }
    return 0;
}

/* 297AE0 */
static int fixed_defence(const ps2_object_t *o) {
    const int c = o->master->unit_class;
    return c == 3 || c == 0x1B || c == 0x27 || c == 0x31 || c == 0x34;
}

int ps2_ai_units_lost(ps2_live_world_t *w, int p, const ps2_object_t *killer) {
    ps2_ai_player_t *ai = p > 0 && p < PS2_SCN_MAX_PLAYERS ? w->ai_players[p] : NULL;
    ps2_ai_units_t *u = ai != NULL ? ai->units : NULL;
    ps2_ai_killer_t *k = NULL;
    float range;
    int radius;
    if(u == NULL || w->session->rules < PS2_RULES_MINDS || killer == NULL || killer->id < 0 ||
       killer->master == NULL || killer->owner == NULL || killer->owner->number <= 0 ||
       killer->owner == &w->players[p])
        return 0;
    /* 297880: whoever did it is seen. */
    if(worth_note(killer) && !not_begun(killer, &w->players[p]) && note(w, u, killer) < 0)
        return -1;
    if(!fixed_defence(killer)) /* the rest do not count when 2A2360 reads them */
        return 0;
    for(int32_t i = 0; i < u->killer_count && k == NULL; ++i)
        if(u->killers[i].id == killer->id)
            k = &u->killers[i];
    if(k == NULL && u->killer_count == PS2_AI_KILLERS) { /* 2A36D0 */
        k = &u->killers[0];
        for(int32_t i = 1; i < u->killer_count; ++i)
            if(u->killers[i].when < k->when)
                k = &u->killers[i];
    } else if(k == NULL) {
        if(u->killer_count == u->killer_capacity) {
            int32_t capacity = u->killer_capacity == 0 ? 8 : u->killer_capacity * 2;
            if(capacity > PS2_AI_KILLERS)
                capacity = PS2_AI_KILLERS;
            if((k = realloc(u->killers, (size_t)capacity * sizeof *k)) == NULL)
                return ai_units_error("no memory for those that kill");
            u->killers = k;
            u->killer_capacity = capacity;
        }
        k = &u->killers[u->killer_count++];
    }
    if(ps2_func_197CB0(killer, &range) < 0)
        return -1;
    radius = ps2_func_123350(range);
    *k = (ps2_ai_killer_t){(int16_t)killer->id, (uint8_t)killer->owner->number,
                           (uint8_t)ps2_func_123350(killer->x),
                           (uint8_t)ps2_func_123350(killer->y),
                           (uint8_t)(radius < 4 ? 4 : radius > 255 ? 255 : radius),
                           w->world_time_ms};
    return 0;
}

static void renew(const ps2_live_world_t *w, ps2_ai_units_t *u, int p);

/* In the original each unit tells what it sees every four or five seconds
 * (14BF10). Here, all together once a turn. At the start (2E0FD0) it also knows
 * the buildings of what is already explored, by what is left of them there. */
int ps2_ai_units_watch(ps2_live_world_t *w, ps2_ai_player_t *ai) {
    ps2_ai_units_t *u = ai->units;
    const int p = ai->player_index;
    int eyes[PS2_SCN_MAX_PLAYERS], count = 1;
    if(u == NULL || w->session->rules < PS2_RULES_MINDS)
        return 0;
    eyes[0] = p;
    for(int q = 1; w->registry.player_count > 3 && (size_t)q < w->registry.player_count &&
                   q < PS2_SCN_MAX_PLAYERS; ++q)
        if(tells(w, q, p))
            eyes[count++] = q;
    recount(w, u);
    renew(w, u, p);
    for(int q = 1; (size_t)q < w->registry.player_count && q < PS2_SCN_MAX_PLAYERS; ++q) {
        const ps2_object_list_t *list = &w->players[q].objects;
        for(int16_t i = 0; q != p && i < list->count; ++i) {
            const ps2_object_t *o = list->items[i];
            int x, y, seen = 0;
            if(!alive(o) || o->f1C != NULL || o->id < 0 || !worth_note(o))
                continue;
            x = ps2_func_123350(o->x);
            y = ps2_func_123350(o->y);
            if(!in_map(w, x, y))
                continue;
            for(int k = 0; k < count && !seen; ++k) {
                const int how = sight(w, eyes[k], x, y);
                seen = how == 0x0F || (how != 0 && k == 0 && !u->looked &&
                                       (o->master->f57 != 0 ||
                                        o->master->type == GENIE_UNIT_BUILDING));
            }
            if(seen && !not_begun(o, &w->players[p]) && note(w, u, o) < 0)
                return -1;
        }
    }
    u->looked = 1;
    return 0;
}

/* 3357B0: the zones of the map for units with a table of costs. Without the
 * matrix of neighbours, which nobody asks for here and has room for 96 zones:
 * the maps of the port are more broken than that. NULL with a notice. */
static const ps2_region_state_t *zones_for(ps2_live_world_t *w, int table) {
    ps2_spatial_work_pool_t pool = {0};
    ps2_region_state_t *zones;
    const float *costs;
    int slot, result;
    if(table < 0 || (size_t)table >= w->region_view.cost_bank_count || w->region_bank == NULL) {
        (void)ai_units_error("unit without a table of terrain costs");
        return NULL;
    }
    if(w->ai_zone_of[table] != 0)
        return &w->region_bank->slots[w->ai_zone_of[table] - 1];
    costs = w->region_view.costs[table];
    for(int i = 0; i < w->ai_zone_count; ++i) {
        slot = PS2_REGION_CACHE_SLOTS - 1 - i;
        zones = &w->region_bank->slots[slot];
        if((result = ps2_func_334F00(zones->costs, zones->tiles.cost_count, costs,
                                     w->region_view.cost_count)) < 0)
            return NULL;
        if(result != 0) {
            w->ai_zone_of[table] = (int8_t)(slot + 1);
            return zones;
        }
    }
    slot = PS2_REGION_CACHE_SLOTS - 1 - w->ai_zone_count;
    if(slot < w->region_cache.count) {
        (void)ai_units_error("too many kinds of zones");
        return NULL;
    }
    zones = &w->region_bank->slots[slot];
    memset(zones, 0, sizeof *zones);
    memcpy(zones->costs, costs, sizeof *costs * (size_t)w->region_view.cost_count);
    zones->tiles = (ps2_region_tiles_t){.map = &w->map_copy, .tiles = zones->labels,
        .tile_count = sizeof zones->labels, .costs = zones->costs,
        .cost_count = w->region_view.cost_count,
        .flags = zones->graph_storage + PS2_REGION_MATRIX_BYTES * 2, .pool = &pool};
    result = ps2_func_1D81C0(&pool, sizeof(ps2_region_work_node_t), 256, 1);
    if(result >= 0)
        result = ps2_func_334520(&zones->tiles);
    ps2_func_1D8160(&pool, 0);
    zones->tiles.pool = NULL;
    if(result < 0)
        return NULL;
    ++w->ai_zone_count;
    w->ai_zone_of[table] = (int8_t)(slot + 1);
    return zones;
}

/* 269E50 and 269FF0: the zone of a tile for a unit, and the one it is in. */
static int zone_at(ps2_live_world_t *w, const ps2_object_t *o, int x, int y) {
    const ps2_region_state_t *zones = zones_for(w, o->master->terrain_effect_id);
    return zones == NULL ? -1 : ps2_func_334FC0(&zones->tiles, x, y);
}

int ps2_ai_units_zone_at(ps2_live_world_t *w, const ps2_object_t *o, int x, int y) {
    return zone_at(w, o, x, y);
}

static int zone_of(ps2_live_world_t *w, const ps2_object_t *o) {
    return zone_at(w, o, ps2_func_123350(o->x), ps2_func_123350(o->y));
}

static ps2_ai_player_t *owner_ai(const ps2_live_world_t *w, const ps2_object_t *o) {
    return w->ai_players[o->owner->number];
}

static int class_in(const ps2_object_t *o, uint64_t classes) {
    const int c = o->master->unit_class;
    return c >= 0 && c < 64 && (classes >> c & 1) != 0;
}

#define C(n) (UINT64_C(1) << (n))
static const uint64_t soldiers = C(0) | C(6) | C(12) | C(13) | C(18) | C(23) | C(24) | C(25) |
    C(26) | C(28) | C(35) | C(36) | C(43) | C(44) | C(45) | C(46) | C(47) | C(50) | C(51) |
    C(54) | C(55) | C(56) | C(57);
static const uint64_t warboats = C(22) | C(53);
static const uint64_t boats = C(2) | C(20) | C(21) | C(22) | C(53); /* 297B50 */
enum { CLASS_COG = 2, CLASS_VILLAGER = 4, CLASS_CART = 19, CLASS_TRANSPORT = 20,
       CLASS_FISHING = 21, CLASS_WALL = 27, CLASS_MONK = 18, CLASS_RELIC = 42,
       CLASS_MONK_WITH_RELIC = 43,
       CLASS_TOWER = 52, CLASS_GATE = 39 };

static const ps2_action_state_t *doing(const ps2_object_t *o) {
    return o->fCC != NULL && o->fCC->head != NULL ? o->fCC->head->action : NULL;
}

/* 2BFCD0: nothing under way, neither alone nor in a group that has an order.
 * The tasks of a computer wait in state 3 until it gives another one. */
static int resting(const ps2_live_world_t *w, const ps2_object_t *o) {
    const ps2_action_state_t *a = doing(o);
    if(o->f64 != -1) {
        ps2_group_t *group;
        if(ps2_func_333B30(&w->group_view, o->f64, &group) < 0)
            return 0;
        if(group != NULL && group->command != -1)
            return 0;
    }
    return a == NULL || a->f0C < 4u || a->f0C == 13u || a->f0C == 14u;
}

static ps2_behavior_state_t *mind(const ps2_object_t *o) {
    ps2_behavior_slot_t *slot = o->fC8;
    return slot != NULL ? slot->state : NULL;
}

static int current_enemy(const ps2_live_world_t *w, int p) {
    if(w->ai_players[p] != NULL && w->ai_players[p]->script != NULL)
        return ps2_ai_script_enemy(w, w->ai_players[p]);
    for(int q = 1; q < (int)w->registry.player_count && q < PS2_SCN_MAX_PLAYERS; ++q)
        if(q != p && w->players[q].fBA6 != 2 && w->diplomacy[p][q] == 3)
            return q;
    return -1;
}

/* ------------------------------------------------------------------------
 * The map of the explorers (information part+9C00). What was seen comes from
 * the visibility; these marks add the rest.
 * ------------------------------------------------------------------------ */

enum { UNMARKED, MARK_SENT, MARK_FAILED, MARK_AGAIN }; /* FF, 0, 1, 2 there */

static int mark_of(const ps2_ai_units_t *u, int x, int y) {
    const size_t at = (size_t)y * (size_t)u->width + (size_t)x;
    return u->marks[at >> 2] >> (at & 3) * 2 & 3;
}

static void set_mark(ps2_ai_units_t *u, int x, int y, int mark) {
    const size_t at = (size_t)y * (size_t)u->width + (size_t)x;
    const unsigned shift = (unsigned)(at & 3) * 2;
    u->marks[at >> 2] = (uint8_t)((u->marks[at >> 2] & ~(3u << shift)) | (unsigned)mark << shift);
}

/* 295980 and the test of 295440: only soldiers and ships go again to a place
 * that was seen before. */
static int unexplored(const ps2_live_world_t *w, const ps2_ai_units_t *u, const ps2_object_t *o,
                      int x, int y) {
    const int seen = sight(w, o->owner->number, x, y), mark = mark_of(u, x, y);
    if(seen == 0x0F)
        return 0;
    return (seen == 0 && mark == UNMARKED) ||
           (mark == MARK_AGAIN && o->master->unit_class != CLASS_VILLAGER);
}

static int free_at(ps2_live_world_t *w, const ps2_object_t *o, int x, int y) {
    return ps2_func_1DD7E0(o, &w->point_query_view, (float)x + 0.5f, (float)y + 0.5f);
}

/* A good place to go: 1, 0 not, -1 error. */
static int explorable(ps2_live_world_t *w, const ps2_ai_units_t *u, ps2_object_t *o, int zone,
                      int x, int y) {
    int there;
    if(!in_map(w, x, y) || !unexplored(w, u, o, x, y))
        return 0;
    if((there = zone_at(w, o, x, y)) != zone)
        return there < 0 ? -1 : 0;
    return free_at(w, o, x, y);
}

/* 2BEA80: the nearest of the places around the town, three rings of eight. */
static int around_town(ps2_live_world_t *w, const ps2_ai_units_t *u, ps2_object_t *o, int zone,
                       int out[2]) {
    static const int8_t way[8][2] = {{-1, -1}, {0, -1}, {1, -1}, {1, 0},
                                     {1, 1}, {0, 1}, {-1, 1}, {-1, 0}};
    const ps2_object_list_t *own = &o->owner->objects;
    const ps2_object_t *town = NULL;
    float best = 0.0f;
    int found = 0;
    for(int16_t i = 0; i < own->count && town == NULL; ++i)
        if(alive(own->items[i]) && own->items[i]->master->id == 109)
            town = own->items[i];
    if(town == NULL)
        return 0;
    for(int ring = 10; ring <= 20; ring += 5)
        for(int k = 0; k < 8; ++k) {
            const int x = ps2_func_123350(town->x) + way[k][0] * ring;
            const int y = ps2_func_123350(town->y) + way[k][1] * ring;
            const int good = explorable(w, u, o, zone, x, y);
            const float d = distance2(o, (float)x + 0.5f, (float)y + 0.5f);
            if(good < 0)
                return -1;
            if(good && (!found || d < best)) {
                found = 1;
                best = d;
                out[0] = x;
                out[1] = y;
            }
        }
    return found;
}

/* 295440: turns around the unit until it leaves the map on all sides. */
static int around_unit(ps2_live_world_t *w, const ps2_ai_units_t *u, ps2_object_t *o, int zone,
                       int out[2]) {
    static const int8_t way[4][2] = {{0, 1}, {1, 0}, {0, -1}, {-1, 0}};
    int x = ps2_func_123350(o->x), y = ps2_func_123350(o->y);
    int side = ps2_func_1AAB30() & 3, left = 0;
    for(int length = 1; left != 15; ++length)
        for(int pair = 0; pair < 2; ++pair, side = (side + 3) & 3)
            for(int k = 0; k < length; ++k) {
                int good;
                x += way[side][0];
                y += way[side][1];
                left |= (x < 0) | (y < 0) << 1 | (x >= w->map_copy.width) << 2 |
                        (y >= w->map_copy.height) << 3;
                if((good = explorable(w, u, o, zone, x, y)) < 0)
                    return -1;
                if(good) {
                    out[0] = x;
                    out[1] = y;
                    return 1;
                }
            }
    return 0;
}

/* 295440, no way to the place: a corner of the part of the map that is least
 * explored, of sixteen. */
static void away(const ps2_live_world_t *w, ps2_ai_units_t *u, int p, int out[2]) {
    const int cx = u->width / 4, cy = u->height / 4;
    int best = 0, least = INT32_MAX, corner;
    for(int part = 0; part < 16; ++part) {
        int seen = 0, cost;
        for(int y = 0; y < cy; ++y)
            for(int x = 0; x < cx; ++x)
                seen += sight(w, p, part % 4 * cx + x, part / 4 * cy + y) != 0;
        cost = seen * 100 / (cx * cy) + ps2_func_1AAB30() % 100 + 25 * u->visits[part];
        if(cost < least) {
            least = cost;
            best = part;
        }
    }
    if(u->visits[best] < 255)
        ++u->visits[best];
    corner = ps2_func_1AAB30() & 3;
    out[0] = best % 4 * cx + ((corner & 1) != 0 ? cx - 1 : 0);
    out[1] = best / 4 * cy + ((corner & 2) != 0 ? cy - 1 : 0);
}

/* 2A0E40: everything known of the zone may be visited again. */
static int again(ps2_live_world_t *w, ps2_ai_units_t *u, ps2_object_t *o, int zone) {
    for(int y = 0; y < u->height; ++y)
        for(int x = 0; x < u->width; ++x) {
            const int seen = sight(w, o->owner->number, x, y);
            if(seen != 0x0F && (seen != 0 || mark_of(u, x, y) == MARK_SENT) &&
               zone_at(w, o, x, y) == zone)
                set_mark(u, x, y, MARK_AGAIN);
        }
    return 0;
}

/* 294150, every two minutes: when less than a twentieth of the map is still to
 * be explored (2A0A30), all that is known and not in sight is again (295320). */
static void renew(const ps2_live_world_t *w, ps2_ai_units_t *u, int p) {
    int left = 0;
    if(w->world_time_ms - u->renewed_ms <= 120000u)
        return;
    u->renewed_ms = w->world_time_ms;
    for(int pass = 0; pass < 2; ++pass) {
        for(int y = 0; y < u->height; ++y)
            for(int x = 0; x < u->width; ++x) {
                const int seen = sight(w, p, x, y), mark = mark_of(u, x, y);
                const int unknown = seen == 0 && mark == UNMARKED;
                if(pass == 0)
                    left += unknown || mark == MARK_AGAIN;
                else if(!unknown && seen != 0x0F)
                    set_mark(u, x, y, MARK_AGAIN);
            }
        if((float)left / (float)(u->width * u->height) >= 0.05f)
            return;
    }
}

/* 294150 clears the marks of what comes into sight. */
static void look_around(ps2_ai_units_t *u, const ps2_object_t *o) {
    const int cx = ps2_func_123350(o->x), cy = ps2_func_123350(o->y);
    const int r = ps2_func_123350(o->master->los);
    for(int y = cy - r; y <= cy + r; ++y)
        for(int x = cx - r; x <= cx + r; ++x)
            if(x >= 0 && y >= 0 && x < u->width && y < u->height &&
               (x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r &&
               mark_of(u, x, y) == MARK_AGAIN)
                set_mark(u, x, y, MARK_SENT);
}

/* ------------------------------------------------------------------------
 * Orders.
 * ------------------------------------------------------------------------ */

static int order_alone(ps2_live_world_t *w, ps2_object_t *o, ps2_object_t *target, float x,
                       float y) {
    if(ps2_group_leave(&w->group_view, o) < 0)
        return -1;
    return ps2_func_13A280(o, target, -1, x, y, o->z, &w->action_queue_view) < 0 ? -1 : 1;
}

/* 2BB3D0: order 2C1, which ends with the task 25D. Such a unit does not turn
 * to fight when it is attacked (14D2A0). */
static int order_explore(ps2_live_world_t *w, ps2_object_t *o, ps2_ai_walk_t *walk, int x, int y) {
    ps2_behavior_state_t *state = mind(o);
    walk->from_x = (uint8_t)ps2_func_123350(o->x);
    walk->from_y = (uint8_t)ps2_func_123350(o->y);
    walk->to_x = (uint8_t)x;
    walk->to_y = (uint8_t)y;
    if(order_alone(w, o, NULL, (float)x + 0.5f, (float)y + 0.5f) < 0)
        return -1;
    if(state != NULL) {
        ps2_func_147180(state, 0x2C1);
        ps2_func_1471B0(state, 0x25D);
    }
    return 1;
}

/* 2E2510 when an explorer arrives, 2BB100 when it starts: the next place.
 * The original looks for a path to it first (1FE830). Here the zone answers,
 * and an explorer that did not move from where it was had none.
 * 1 on its way, 0 nothing left. */
static int explore(ps2_live_world_t *w, ps2_object_t *o, ps2_ai_walk_t *walk) {
    ps2_ai_units_t *u = owner_ai(w, o)->units;
    ps2_behavior_state_t *state = mind(o);
    const int zone = zone_of(w, o);
    const int stuck = state != NULL && state->f44[2] == 0x25D &&
        walk->from_x == ps2_func_123350(o->x) && walk->from_y == ps2_func_123350(o->y) &&
        (walk->to_x != walk->from_x || walk->to_y != walk->from_y);
    int at[2], found;
    if(zone < 0)
        return -1;
    if(stuck) {
        set_mark(u, walk->to_x, walk->to_y, MARK_FAILED);
        away(w, u, o->owner->number, at);
        return order_explore(w, o, walk, at[0], at[1]);
    }
    if((found = around_town(w, u, o, zone, at)) == 0)
        found = around_unit(w, u, o, zone, at);
    if(found < 0)
        return -1;
    if(found) {
        set_mark(u, at[0], at[1], MARK_SENT);
        return order_explore(w, o, walk, at[0], at[1]);
    }
    if(state != NULL && state->f44[2] == 0x25D) {
        ps2_func_147180(state, -1);
        ps2_func_1471B0(state, -1);
    }
    return again(w, u, o, zone);
}

/* 2B9880: not while it fights, flees, or does something it was told to do. */
static int may_explore(const ps2_live_world_t *w, const ps2_object_t *o) {
    const ps2_behavior_state_t *state = mind(o);
    if(!resting(w, o))
        return 0;
    if(state == NULL || doing(o) == NULL)
        return 1;
    return state->f44[2] != 0x258 && state->f44[2] != 0x265 && state->f44[2] != 0x25A &&
           state->f44[2] != 0x26A;
}

/* ------------------------------------------------------------------------
 * Groups.
 * ------------------------------------------------------------------------ */

ps2_ai_group_t *ps2_ai_units_new_group(ps2_ai_units_t *u, int type) {
    ps2_ai_group_t *g;
    if(u->group_count == u->group_capacity) {
        ps2_ai_group_t *grown = realloc(u->groups, sizeof *grown * (size_t)(u->group_capacity + 4));
        if(grown == NULL)
            return NULL;
        u->groups = grown;
        u->group_capacity += 4;
    }
    g = &u->groups[u->group_count++];
    memset(g, 0, sizeof *g);
    g->type = (uint8_t)type;
    g->state = PS2_AI_GATHER;
    g->target = g->skipped = -1;
    g->last_x = g->last_y = -1.0f;
    g->ship = -1;
    return g;
}

static void drop_group(ps2_ai_units_t *u, int i) {
    memmove(&u->groups[i], &u->groups[i + 1], sizeof *u->groups * (size_t)(--u->group_count - i));
}

static int count_groups(const ps2_ai_units_t *u, int type) {
    int n = 0;
    for(int i = 0; i < u->group_count; ++i)
        n += u->groups[i].type == type;
    return n;
}

int ps2_ai_units_in_group(const ps2_ai_units_t *u, int32_t id) { /* 2BE490 */
    for(int i = 0; i < u->group_count; ++i)
        for(int k = 0; k < u->groups[i].count; ++k)
            if(u->groups[i].ids[k] == id)
                return 1;
    return 0;
}

int ps2_ai_units_attacking(const ps2_ai_player_t *ai, int32_t id) {
    const ps2_ai_units_t *u = ai->units;
    for(int i = 0; u != NULL && i < u->group_count; ++i)
        for(int k = 0; k < u->groups[i].count && u->groups[i].type == PS2_AI_GROUP_ATTACK; ++k)
            if(u->groups[i].ids[k] == id)
                return 1;
    return 0;
}

int ps2_ai_units_boats_away(const ps2_ai_player_t *ai) {
    int n = 0;
    for(int i = 0; ai->units != NULL && i < ai->units->group_count; ++i)
        if(ai->units->groups[i].type == PS2_AI_GROUP_BOAT_ATTACK)
            n += ai->units->groups[i].count;
    return n;
}

int ps2_ai_units_explorer(const ps2_ai_player_t *ai, int32_t id) {
    for(int i = 0; ai->units != NULL && i < ai->units->civil_count; ++i)
        if(ai->units->civil[i] == id)
            return 1;
    return 0;
}

static void tidy(const ps2_live_world_t *w, const ps2_ai_player_t *ai) {
    ps2_ai_units_t *u = ai->units;
    const ps2_object_player_t *me = &w->players[ai->player_index];
    int left = 0;
    for(int i = 0; i < u->civil_count; ++i) {
        const ps2_object_t *o = unit_of(w, u->civil[i]);
        if(!alive(o) || o->owner != me)
            continue;
        u->civil[left] = u->civil[i];
        u->civil_walk[left++] = u->civil_walk[i];
    }
    u->civil_count = left;
    for(int i = u->group_count; i-- > 0;) {
        ps2_ai_group_t *g = &u->groups[i];
        left = 0;
        for(int k = 0; k < g->count; ++k) {
            const ps2_object_t *o = unit_of(w, g->ids[k]);
            if(alive(o) && o->owner == me)
                g->ids[left++] = g->ids[k];
        }
        g->count = (int16_t)left;
        if(left == 0)
            drop_group(u, i);
    }
}

/* The units of some classes that no group has. Inside a building or a ship
 * they cannot take part. */
static int free_units(const ps2_live_world_t *w, const ps2_ai_player_t *ai, uint64_t classes,
                      int32_t *ids, int limit, int *all) {
    const ps2_object_list_t *own = &w->players[ai->player_index].objects;
    int n = 0;
    *all = 0;
    for(int16_t i = 0; i < own->count; ++i) {
        const ps2_object_t *o = own->items[i];
        /* By class alone: the trebuchets are of the type of the buildings. */
        if(!alive(o) || o->state != 2 || !class_in(o, classes))
            continue;
        ++*all;
        if(o->f1C == NULL && o->fCC != NULL && n < limit && !ps2_ai_units_in_group(ai->units, o->id))
            ids[n++] = o->id;
    }
    return n;
}

/* One turn of 1A0F50: the unit with the most others of its zone within the
 * distance, and all those. Takes them out of `ids`, leaving -1. */
static int cluster(ps2_live_world_t *w, int32_t *ids, int n, float distance, int16_t *out) {
    int best = -1, most = 0, zone = 0, count = 0;
    for(int i = 0; i < n; ++i) {
        ps2_object_t *a = unit_of(w, ids[i]);
        int near = 1, here;
        if(a == NULL)
            continue;
        if((here = zone_of(w, a)) < 0)
            return -1;
        for(int k = 0; k < n; ++k) {
            const ps2_object_t *b = k == i ? NULL : unit_of(w, ids[k]);
            near += b != NULL && distance2(a, b->x, b->y) <= distance * distance &&
                    zone_at(w, a, ps2_func_123350(b->x), ps2_func_123350(b->y)) == here;
        }
        if(near > most) {
            most = near;
            best = i;
            zone = here;
        }
    }
    if(best < 0)
        return 0;
    {
        const ps2_object_t *a = unit_of(w, ids[best]);
        out[count++] = (int16_t)ids[best];
        ids[best] = -1;
        for(int k = 0; k < n; ++k) {
            ps2_object_t *b = unit_of(w, ids[k]);
            if(b == NULL || distance2(a, b->x, b->y) > distance * distance || zone_of(w, b) != zone)
                continue;
            out[count++] = (int16_t)ids[k];
            ids[k] = -1;
        }
    }
    return count;
}

/* ------------------------------------------------------------------------
 * Villagers that explore.
 * ------------------------------------------------------------------------ */

int ps2_ai_units_explored(const ps2_live_world_t *w, int p) { /* 137A20 */
    int seen = 0;
    const int total = w->map_copy.width * w->map_copy.height;
    for(int y = 0; y < w->map_copy.height; ++y)
        for(int x = 0; x < w->map_copy.width; ++x)
            seen += sight(w, p, x, y) != 0;
    return ps2_func_123350((float)seen * 100.0f / (float)total);
}

static int count_enemy_objects(const ps2_live_world_t *w, int p) { /* 2963B0 */
    const int q = current_enemy(w, p);
    int n = 0;
    for(int16_t i = 0; q >= 0 && i < w->players[q].objects.count; ++i) {
        const ps2_object_t *o = w->players[q].objects.items[i];
        n += alive(o) && ps2_ai_units_knows(w, p, o);
    }
    return n;
}

static int wanted_civil(const ps2_live_world_t *w, const ps2_ai_player_t *ai, int villagers) {
    const int32_t *sn = ai->sn; /* 2B1C60 */
    int wanted, soldiers_out = 0, percent;
    if(villagers < 3)
        return villagers == 1 ? 1 : villagers == 0 ? 0 :
            sn[SN_CIVIL_CAP] != -1 && sn[SN_CIVIL_CAP] < 1 ? 0 : 1;
    wanted = (int)ceilf((float)sn[SN_CIVIL_PERCENT] * (float)villagers / 100.0f);
    for(int i = 0; i < ai->units->group_count; ++i)
        if(ai->units->groups[i].type == PS2_AI_GROUP_EXPLORE)
            soldiers_out += ai->units->groups[i].count;
    if(soldiers_out + wanted > sn[SN_EXPLORERS])
        wanted = sn[SN_EXPLORERS] - soldiers_out;
    if(sn[SN_CIVIL_CAP] != -1 && wanted > sn[SN_CIVIL_CAP])
        wanted = sn[SN_CIVIL_CAP];
    if(wanted <= 0)
        return 0;
    percent = ps2_ai_units_explored(w, ai->player_index);
    if(percent >= sn[SN_EXPLORED_ENOUGH] &&
       count_enemy_objects(w, ai->player_index) > sn[SN_ENEMY_OBJECTS])
        return wanted < sn[SN_CIVIL_LEAST] ? wanted : sn[SN_CIVIL_LEAST];
    return percent >= sn[SN_EXPLORED_HALF] ? wanted / 2 : wanted;
}

static int civil_explorers(ps2_live_world_t *w, ps2_ai_player_t *ai) { /* 2B1EB0 */
    const ps2_object_list_t *own = &w->players[ai->player_index].objects;
    ps2_ai_units_t *u = ai->units;
    int villagers = 0, wanted;
    if(w->world_time_ms < 5000u)
        return 0;
    for(int16_t i = 0; i < own->count; ++i)
        villagers += alive(own->items[i]) && own->items[i]->state == 2 &&
                     own->items[i]->master->unit_class == CLASS_VILLAGER;
    wanted = wanted_civil(w, ai, villagers);
    if(wanted > PS2_AI_CIVIL_EXPLORERS)
        wanted = PS2_AI_CIVIL_EXPLORERS;
    while(u->civil_count < wanted) {
        const ps2_object_t *pick = NULL;
        for(int pass = 0; pass < 2 && pick == NULL; ++pass) /* idle, then without a load */
            for(int16_t i = 0; i < own->count && pick == NULL; ++i) {
                const ps2_object_t *o = own->items[i];
                if(!alive(o) || o->state != 2 || o->master->unit_class != CLASS_VILLAGER ||
                   o->f1C != NULL || o->fCC == NULL || o->carried_amount > 0.0f ||
                   ps2_ai_units_explorer(ai, o->id) || (pass == 0 && !resting(w, o)) ||
                   (pass == 1 && doing(o) != NULL && doing(o)->kind == 0x65))
                    continue;
                pick = o;
            }
        if(pick == NULL)
            break;
        u->civil[u->civil_count] = pick->id;
        memset(&u->civil_walk[u->civil_count++], 0, sizeof *u->civil_walk);
        if(!resting(w, pick) &&
           ps2_live_world_stop_unit(w, unit_of(w, pick->id)) < 0)
            return -1;
    }
    while(u->civil_count > (wanted > 0 ? wanted : 0)) {
        ps2_object_t *o = unit_of(w, u->civil[0]);
        --u->civil_count;
        memmove(u->civil, u->civil + 1, sizeof *u->civil * (size_t)u->civil_count);
        memmove(u->civil_walk, u->civil_walk + 1,
                sizeof *u->civil_walk * (size_t)u->civil_count);
        if(o != NULL && ps2_live_world_stop_unit(w, o) < 0) /* 2B9770 */
            return -1;
    }
    return 0;
}

int ps2_ai_units_walk(ps2_live_world_t *w, ps2_ai_player_t *ai) {
    ps2_ai_units_t *u = ai->units;
    for(int i = 0; i < u->civil_count && w->world_time_ms >= u->rest_ms; ++i) {
        ps2_object_t *o = unit_of(w, u->civil[i]);
        int going;
        if(!alive(o) || o->state != 2 || o->owner->number != ai->player_index || o->f1C != NULL ||
           !may_explore(w, o))
            continue;
        if((going = explore(w, o, &u->civil_walk[i])) < 0)
            return -1;
        if(going == 0)
            u->rest_ms = w->world_time_ms + 15000u;
    }
    for(int i = 0; i < u->group_count; ++i) {
        ps2_ai_group_t *g = &u->groups[i];
        ps2_object_t *o = unit_of(w, g->ids[0]);
        const ps2_behavior_state_t *state = alive(o) ? mind(o) : NULL;
        int going;
        if(g->state != PS2_AI_EXPLORE || state == NULL || o->owner->number != ai->player_index ||
           o->state != 2 || state->f44[2] != 0x25D || !may_explore(w, o))
            continue;
        if((going = explore(w, o, &g->walk)) < 0)
            return -1;
        if(going == 0)
            g->since = w->world_time_ms; /* 2B6180 */
    }
    return 0;
}

/* ------------------------------------------------------------------------
 * Soldiers and ships that explore: groups of one.
 * ------------------------------------------------------------------------ */

static int explorers_wanted(const ps2_ai_player_t *ai, int afloat, int all) { /* 2BBE90 */
    const int32_t size = ai->sn[afloat ? SN_BOAT_EXPLORE_SIZE : SN_EXPLORE_SIZE];
    const int32_t most = ai->sn[afloat ? SN_BOAT_EXPLORE_GROUPS : SN_EXPLORE_GROUPS];
    const int wanted = size < 1 ? 0 : (all + size - 1) / size;
    return wanted > most ? most : wanted;
}

static int explore_groups(ps2_live_world_t *w, ps2_ai_player_t *ai, int afloat) {
    ps2_ai_units_t *u = ai->units;
    const int type = afloat ? PS2_AI_GROUP_BOAT_EXPLORE : PS2_AI_GROUP_EXPLORE;
    int32_t ids[PS2_AI_GROUP_MEMBERS];
    int all, n, wanted, have = count_groups(u, type);
    if(ai->sn[afloat ? SN_BOAT_EXPLORE_GROUPS : SN_EXPLORE_GROUPS] <= 0 && have == 0)
        return 0;
    n = free_units(w, ai, afloat ? warboats : soldiers, ids, PS2_AI_GROUP_MEMBERS, &all);
    if(afloat && w->session->rules >= PS2_RULES_ATTACKERS && ai->script != NULL) {
        /* 2BCA20: at sea those that attack come first. */
        const int32_t *number = ai->script->state.number;
        const int32_t least = number[0x3B], groups = least < 1 ? 0 : (all + least - 1) / least;
        all -= (groups < number[0x3A] ? groups : number[0x3A]) * least;
    }
    wanted = explorers_wanted(ai, afloat, all);
    for(; have < wanted; ++have) { /* 2BC490 */
        ps2_ai_group_t *g;
        int32_t pick = -1;
        for(int i = 0; i < n && pick < 0; ++i) {
            const ps2_object_t *o = unit_of(w, ids[i]);
            if(o != NULL && (o->master->id == 448 || o->master->id == 546))
                pick = ids[i];
        }
        if(pick < 0) {
            int32_t good[PS2_AI_GROUP_MEMBERS];
            int16_t near[PS2_AI_GROUP_MEMBERS];
            int count;
            for(int i = 0; i < n; ++i) { /* 2BF950 */
                const ps2_object_t *o = unit_of(w, ids[i]);
                good[i] = o != NULL && o->master->f160 == 0 && o->master->speed >= 0.81f ? ids[i]
                                                                                         : -1;
            }
            if((count = cluster(w, good, n, (float)ai->sn[SN_FORM_DISTANCE], near)) < 0)
                return -1;
            if(count == 0)
                break;
            pick = near[0];
        }
        if((g = ps2_ai_units_new_group(u, type)) == NULL)
            return ai_units_error("no memory for a group");
        g->ids[g->count++] = (int16_t)pick;
        for(int i = 0; i < n; ++i)
            if(ids[i] == pick)
                ids[i] = -1;
    }
    for(int i = u->group_count; i-- > 0 && have > (wanted > 0 ? wanted : 0);)
        if(u->groups[i].type == type) {
            ps2_object_t *o = unit_of(w, u->groups[i].ids[0]);
            if(u->groups[i].state == PS2_AI_EXPLORE && o != NULL &&
               ps2_live_world_stop_unit(w, o) < 0)
                return -1;
            drop_group(u, i);
            --have;
        }
    return 0;
}

static int start_exploring(ps2_live_world_t *w, ps2_ai_group_t *g, ps2_object_t *o) {
    g->state = PS2_AI_EXPLORE;
    g->since = w->world_time_ms;
    return explore(w, o, &g->walk) < 0 ? -1 : 0;
}

static int run_explorer(ps2_live_world_t *w, ps2_ai_player_t *ai, ps2_ai_group_t *g,
                        ps2_object_t *o) { /* 2B2A90, 2B40F0 */
    look_around(ai->units, o);
    if(g->state == PS2_AI_EXPLORE &&
       (!may_explore(w, o) ||
        w->world_time_ms - g->since <= (uint32_t)ai->sn[SN_IDLE_LIMIT] * 1000u))
        return 0;
    return start_exploring(w, g, o);
}

/* ------------------------------------------------------------------------
 * Fishing (2BCA20, 2B4F80 and 295A40): each ship is a group of its own.
 * ------------------------------------------------------------------------ */

static int each_alone(ps2_live_world_t *w, ps2_ai_player_t *ai, uint64_t classes, int type) {
    int32_t ids[PS2_AI_GROUP_MEMBERS];
    int all, n = free_units(w, ai, classes, ids, PS2_AI_GROUP_MEMBERS, &all);
    for(int i = 0; i < n; ++i) {
        ps2_ai_group_t *g = ps2_ai_units_new_group(ai->units, type);
        if(g == NULL)
            return ai_units_error("no memory for a group");
        g->ids[g->count++] = (int16_t)ids[i];
    }
    return 0;
}

static int ships_exploring(const ps2_ai_units_t *u) { /* 2BF8E0 */
    int n = 0;
    for(int i = 0; i < u->group_count; ++i)
        n += u->groups[i].type >= 0x66 && u->groups[i].type <= 0x6A &&
             u->groups[i].state == PS2_AI_EXPLORE;
    return n;
}

static int skipping(const ps2_live_world_t *w, const ps2_ai_group_t *g, int32_t id) {
    return g->skipped == id && w->world_time_ms - g->skipped_ms < 60000u;
}

static void skip_target(const ps2_live_world_t *w, ps2_ai_group_t *g) {
    g->skipped = g->target;
    g->skipped_ms = w->world_time_ms;
}

/* 29F260: tiles from the fish to where it is taken, as the list of resources
 * has them. Those of the shore belong to the mill, also when a ship asks. */
static int fish_distance(ps2_live_world_t *w, const ps2_object_list_t *own,
                         const ps2_object_t *f, const ps2_object_t *ship) {
    const int shore = f->master->unit_class == 33;
    float near = 255.0f * 255.0f;
    int zone = -1;
    if(!shore)
        zone = zone_at(w, ship, ps2_func_123350(f->x), ps2_func_123350(f->y));
    for(int16_t j = 0; j < own->count; ++j) {
        const ps2_object_t *d = own->items[j];
        if(!alive(d) || d->state != 2 ||
           (shore ? d->master->id != 68 && d->master->id != 109 : d->master->id != 45) ||
           (!shore && zone_at(w, ship, ps2_func_123350(d->x), ps2_func_123350(d->y)) != zone))
            continue;
        near = fminf(near, distance2(d, f->x, f->y));
    }
    return ps2_func_123350(sqrtf(near));
}

/* 295A40 for a ship. */
int ps2_ai_units_picked(const ps2_ai_player_t *ai, const ps2_object_t *o) {
    const ps2_ai_units_t *u = ai->units;
    const int class = o->master->unit_class;
    for(int32_t i = 0; u != NULL && i < u->pick_count; ++i)
        if(u->picks[i].id == o->id)
            return u->picks[i].times / (class == 7 || class == 58 ? 150 : 50);
    return 0;
}

int ps2_ai_units_pick(const ps2_live_world_t *w, ps2_ai_player_t *ai, const ps2_object_t *o) {
    ps2_ai_units_t *u = ai->units;
    int32_t at = 0;
    if(u == NULL || o == NULL || w->session->rules < PS2_RULES_FISHING)
        return 1;
    while(at < u->pick_count && u->picks[at].id < o->id)
        ++at;
    if(at < u->pick_count && u->picks[at].id == o->id) {
        ++u->picks[at].times;
        return 1;
    }
    if(u->pick_count == u->pick_capacity) {
        const int32_t capacity = u->pick_capacity == 0 ? 64 : u->pick_capacity * 2;
        ps2_ai_pick_t *more = realloc(u->picks, (size_t)capacity * sizeof *more);
        if(more == NULL)
            return 0;
        u->picks = more;
        u->pick_capacity = capacity;
    }
    memmove(u->picks + at + 1, u->picks + at, (size_t)(u->pick_count++ - at) * sizeof *u->picks);
    u->picks[at] = (ps2_ai_pick_t){o->id, 1};
    return 1;
}

static void forget_picks(const ps2_live_world_t *w, ps2_ai_units_t *u) { /* 29F910 */
    int32_t kept = 0;
    for(int32_t i = 0; i < u->pick_count; ++i)
        if(ps2_func_332E60(&w->registry, u->picks[i].id) != NULL)
            u->picks[kept++] = u->picks[i];
    u->pick_count = kept;
}

static ps2_object_t *best_fish(ps2_live_world_t *w, ps2_ai_player_t *ai,
                               const ps2_ai_group_t *g, ps2_object_t *ship) {
    const ps2_object_list_t *own = &w->players[ai->player_index].objects;
    const ps2_object_list_t *lists[2] = {&w->players[0].objects, &w->players[0].flag1_objects};
    ps2_object_t *best = NULL;
    int best_cost = 0;
    const int zone = zone_of(w, ship);
    for(int k = 0; k < 2; ++k)
        for(int16_t i = 0; i < lists[k]->count; ++i) {
            ps2_object_t *f = lists[k]->items[i];
            float far;
            int cost, x, y;
            if(f == NULL || f->master == NULL || f->state > 5 || f->carried_amount <= 0.0f ||
               !class_in(f, C(5) | C(31) | C(33)) || skipping(w, g, f->id) ||
               f->f3A >= (f->master->unit_class == 33 ? 3 : 6) ||
               !ps2_ai_units_knows(w, ai->player_index, f))
                continue;
            x = ps2_func_123350(f->x);
            y = ps2_func_123350(f->y);
            if(zone_at(w, ship, x, y) != zone || ps2_ai_site_dangerous(w, ai, x, y))
                continue;
            cost = fish_distance(w, own, f, ship);
            if(ai->sn[SN_FISH_DROP] != -1 && cost > ai->sn[SN_FISH_DROP])
                continue;
            far = sqrtf(distance2(ship, f->x, f->y));
            cost = cost * 20 + (far <= 2.0f ? -40 : far > 4.0f ? 40 : 0) + /* 29F9D0 doubles it */
                   (f->master->unit_class == 33 ? 50 : 0) + ps2_ai_units_picked(ai, f);
            if(best != NULL && cost >= best_cost)
                continue;
            best = f;
            best_cost = cost;
        }
    if(!ps2_ai_units_pick(w, ai, best))
        (void)ai_units_error("no memory to remember a fish");
    return best;
}

static ps2_object_t *find_fish(ps2_live_world_t *w, ps2_ai_player_t *ai,
                               const ps2_ai_group_t *g, ps2_object_t *ship) {
    const ps2_object_list_t *own = &w->players[ai->player_index].objects;
    const ps2_object_list_t *lists[2] = {&w->players[0].objects, &w->players[0].flag1_objects};
    ps2_object_t *best = NULL;
    int best_cost = 0;
    const int zone = zone_of(w, ship);
    if(w->session->rules >= PS2_RULES_FISHING)
        return best_fish(w, ai, g, ship);
    for(int k = 0; k < 2; ++k)
        for(int16_t i = 0; i < lists[k]->count; ++i) {
            ps2_object_t *f = lists[k]->items[i];
            float near = 255.0f * 255.0f, far;
            int cost, room, reached = 0;
            if(f == NULL || f->master == NULL || f->state > 5 || f->carried_amount <= 0.0f ||
               !class_in(f, C(5) | C(31) | C(33)) || skipping(w, g, f->id) ||
               !ps2_ai_units_knows(w, ai->player_index, f))
                continue;
            for(int16_t j = 0; j < own->count; ++j) {
                const ps2_object_t *d = own->items[j];
                if(alive(d) && d->state == 2 && d->master->id == 45)
                    near = fminf(near, distance2(d, f->x, f->y));
            }
            near = sqrtf(near);
            if(ai->sn[SN_FISH_DROP] > 0 && ps2_func_123350(near) > ai->sn[SN_FISH_DROP])
                continue;
            far = sqrtf(distance2(ship, f->x, f->y));
            cost = ps2_func_123350(near) * 10 + (far <= 2.0f ? -40 : far > 4.0f ? 40 : 0) +
                   (f->master->unit_class == 33 ? 50 : 0);
            if(best != NULL && cost >= best_cost)
                continue;
            room = f->master->unit_class == 33 ? 3 : 6;
            for(int16_t j = 0; j < own->count && room > 0; ++j) {
                const ps2_object_t *o = own->items[j];
                if(alive(o) && o != ship && doing(o) != NULL && doing(o)->target == f)
                    --room;
            }
            for(int y = -1; y <= 1 && !reached; ++y) /* 1FE830: some water beside it */
                for(int x = -1; x <= 1 && !reached; ++x) {
                    const int tx = ps2_func_123350(f->x) + x, ty = ps2_func_123350(f->y) + y;
                    reached = in_map(w, tx, ty) && zone_at(w, ship, tx, ty) == zone;
                }
            if(room <= 0 || !reached)
                continue;
            best = f;
            best_cost = cost;
        }
    return best;
}

static int run_fishing(ps2_live_world_t *w, ps2_ai_player_t *ai, ps2_ai_group_t *g,
                       ps2_object_t *o) {
    ps2_object_t *fish;
    look_around(ai->units, o);
    if(g->state == PS2_AI_EXPLORE) {
        if(ships_exploring(ai->units) < 2 || find_fish(w, ai, g, o) == NULL)
            return run_explorer(w, ai, g, o);
        g->state = PS2_AI_GATHER;
    }
    if(g->state == PS2_AI_FISH) {
        fish = unit_of(w, g->target);
        if(fish != NULL && fish->state <= 5 && !resting(w, o))
            return 0;
        /* The original finds the way first (1FE830): one that did not leave had
         * none. Any other may go back to the same fish. */
        if(fish != NULL && fish->state <= 5 && fish->carried_amount > 0.0f &&
           (w->session->rules < PS2_RULES_FISHING ||
            (g->walk.from_x == ps2_func_123350(o->x) && g->walk.from_y == ps2_func_123350(o->y) &&
             distance2(o, fish->x, fish->y) > 9.0f)))
            skip_target(w, g);
        g->state = PS2_AI_GATHER;
        g->target = -1;
    }
    fish = ships_exploring(ai->units) > 0 ? find_fish(w, ai, g, o) : NULL;
    if(fish == NULL)
        return start_exploring(w, g, o);
    g->state = PS2_AI_FISH;
    g->target = fish->id;
    if(w->session->rules >= PS2_RULES_FISHING) {
        g->walk.from_x = (uint8_t)ps2_func_123350(o->x);
        g->walk.from_y = (uint8_t)ps2_func_123350(o->y);
    }
    return order_alone(w, o, fish, fish->x, fish->y) < 0 ? -1 : 0;
}

/* ------------------------------------------------------------------------
 * Trade.
 * ------------------------------------------------------------------------ */

/* 2E55B0: what a trip between two buildings of a kind is worth. */
static float trade_profit(const ps2_live_world_t *w, const ps2_object_t *a,
                          const ps2_object_t *b) {
    const float dx = fmaxf(fabsf(a->x - b->x) - a->master->size_x * 2.0f - 1.0f, 0.0f);
    const float dy = fmaxf(fabsf(a->y - b->y) - a->master->size_y * 2.0f - 1.0f, 0.0f);
    const float d = sqrtf(dx * dx + dy * dy);
    return 0.23f * d * 2.0f * (0.3f + d / (float)w->map_copy.width);
}

/* 29B490: the nearest market, or dock, that is known, not of an enemy and
 * worth the trip from the computer's own. */
static int find_partner(ps2_live_world_t *w, const ps2_ai_player_t *ai, ps2_object_t *o,
                        ps2_object_t **out) {
    const int p = ai->player_index, id = o->master->unit_class == CLASS_COG ? 45 : 84;
    const int zone = zone_of(w, o);
    float best = 0.0f;
    *out = NULL;
    for(int q = 1; q < (int)w->registry.player_count && q < PS2_SCN_MAX_PLAYERS; ++q) {
        const ps2_object_list_t *list = &w->players[q].objects;
        if(q == p || w->diplomacy[p][q] == 3 || w->players[q].fBA6 == 2)
            continue;
        for(int16_t i = 0; i < list->count; ++i) {
            ps2_object_t *b = list->items[i], *home = NULL;
            float d;
            int reached = 0;
            if(!alive(b) || b->state != 2 || b->master->id != id || !ps2_ai_units_knows(w, p, b))
                continue;
            if(ps2_func_1EC350(&w->players[p].objects, id, 1, 2, NULL, NULL, b->x, b->y,
                               &home) < 0)
                return -1;
            if(home == NULL || trade_profit(w, b, home) < 0.1f)
                continue;
            for(int y = -3; y <= 3 && !reached; ++y) /* 1FE830 */
                for(int x = -3; x <= 3 && !reached; ++x) {
                    const int tx = ps2_func_123350(b->x) + x, ty = ps2_func_123350(b->y) + y;
                    reached = in_map(w, tx, ty) && zone_at(w, o, tx, ty) == zone;
                }
            d = distance2(o, b->x, b->y);
            if(!reached || (*out != NULL && d >= best))
                continue;
            *out = b;
            best = d;
        }
    }
    return *out != NULL;
}

static int run_trade(ps2_live_world_t *w, ps2_ai_player_t *ai, ps2_ai_group_t *g,
                     ps2_object_t *o) { /* 2B4DC0 carts, 2B4F80 cogs */
    ps2_object_t *partner;
    if(find_partner(w, ai, o, &partner) < 0)
        return -1;
    if(g->type == PS2_AI_GROUP_COG)
        look_around(ai->units, o);
    if(partner == NULL) {
        if(g->state == PS2_AI_TRADE && !alive(unit_of(w, g->target))) {
            g->state = PS2_AI_GATHER;
            g->target = -1;
        }
        return g->type == PS2_AI_GROUP_COG && g->state != PS2_AI_TRADE ? run_explorer(w, ai, g, o)
                                                                       : 0;
    }
    /* A trader on its way changes to a partner that is nearer once unloaded. */
    if(g->state == PS2_AI_TRADE && !resting(w, o) && alive(unit_of(w, g->target)) &&
       (partner->id == g->target || g->type == PS2_AI_GROUP_CART || o->carried_amount > 0.0f))
        return 0;
    g->state = PS2_AI_TRADE;
    g->target = partner->id;
    return order_alone(w, o, partner, partner->x, partner->y) < 0 ? -1 : 0;
}

/* ------------------------------------------------------------------------
 * Attacks.
 * ------------------------------------------------------------------------ */

int ps2_ai_units_attack_now(ps2_live_world_t *w, ps2_ai_player_t *ai) { /* 2BFA60 */
    ps2_ai_units_t *u = ai->units;
    for(int pass = 0; pass < 2; ++pass) {
        const int percent = ai->sn[pass == 0 ? SN_ATTACK_SOLDIERS : SN_ATTACK_BOATS];
        uint64_t classes = pass == 0 ? soldiers & ~C(43) : warboats;
        int32_t ids[PS2_AI_GROUP_MEMBERS];
        int all, n, number, left;
        if(percent <= 0)
            continue;
        if(pass == 0 && w->difficulty >= 3)
            classes &= ~C(18); /* 2BC840 */
        tidy(w, ai);
        /* 1A0F50 looks at the first forty. */
        n = free_units(w, ai, classes, ids, PS2_AI_GROUP_MEMBERS, &all);
        number = (n * percent + 99) / 100;
        left = number < n ? number : n;
        while(left > 0) {
            int16_t together[PS2_AI_GROUP_MEMBERS];
            const int count = cluster(w, ids, n, (float)ai->sn[SN_FORM_DISTANCE], together);
            ps2_ai_group_t *g;
            if(count < 0)
                return -1;
            if(count == 0)
                break;
            if((g = ps2_ai_units_new_group(u, pass == 0 ? PS2_AI_GROUP_ATTACK
                                                       : PS2_AI_GROUP_BOAT_ATTACK)) == NULL)
                return ai_units_error("no memory for a group");
            g->since = w->world_time_ms;
            for(int i = 0; i < count && left > 0; ++i, --left) {
                g->ids[g->count++] = together[i];
                if(ps2_live_world_stop_unit(w, unit_of(w, together[i])) < 0)
                    return -1;
            }
        }
    }
    return 0;
}

void ps2_ai_units_let_attack(ps2_ai_player_t *ai, int why) { /* 2BEA40 */
    const int32_t only = ai->script->state.number[0x86];
    if(only == 0 || only == why)
        ai->units->may_attack = 1;
}

/* 2AF010: the groups grow with the minutes, and the first may leave. */
static void attack_clock(const ps2_live_world_t *w, ps2_ai_player_t *ai) {
    int32_t *number = ai->script->state.number;
    if((uint32_t)number[0x63] * 60000u < w->world_time_ms - ai->units->grown_ms) {
        number[0x1A] += number[0x5E];
        number[0x10] += number[0x5D];
        if(number[0x1A] < 0)
            number[0x1A] = 0;
        if(number[0x10] < 0)
            number[0x10] = 0;
        if(number[0x10] > number[0x1A])
            number[0x10] = number[0x1A];
        ai->units->grown_ms = w->world_time_ms;
    }
    if((uint32_t)number[0x68] <= w->world_time_ms / 1000u)
        ps2_ai_units_let_attack(ai, 2);
}

/* 2BBE90 and 2BC490, 2BCA20 and 2BD3E0: how many groups attack without being
 * told, and who goes in each. No script of the disc asks for any. */
static int attack_groups(ps2_live_world_t *w, ps2_ai_player_t *ai, int afloat) {
    ps2_ai_units_t *u = ai->units;
    const int32_t *number = ai->script->state.number;
    const int type = afloat ? PS2_AI_GROUP_BOAT_ATTACK : PS2_AI_GROUP_ATTACK;
    const int32_t most = number[afloat ? 0x3A : 0x24], least = number[afloat ? 0x3B : 0x10];
    int32_t ids[PS2_AI_GROUP_MEMBERS];
    int all, n, wanted = 0, have = count_groups(u, type);
    n = free_units(w, ai, afloat ? warboats
                                 : w->difficulty >= 3 ? soldiers & ~(C(43) | C(18)) : soldiers & ~C(43),
                   ids, PS2_AI_GROUP_MEMBERS, &all);
    if(!afloat) { /* +D8 has them all, and explorers come first */
        int32_t spare[PS2_AI_GROUP_MEMBERS];
        (void)free_units(w, ai, soldiers, spare, PS2_AI_GROUP_MEMBERS, &all);
        all -= explorers_wanted(ai, 0, all) * ai->sn[SN_EXPLORE_SIZE];
    }
    if(all > 0 && most > 0)
        wanted = least < 1 ? most : (all + least - 1) / least < most ? (all + least - 1) / least : most;
    for(int i = 0; i < u->group_count && have > wanted; ++i) {
        ps2_ai_group_t *g = &u->groups[i];
        if(g->type != type || (afloat && g->state > PS2_AI_GATHER))
            continue;
        if(!g->alone) /* the oldest was told to: none goes */
            break;
        drop_group(u, i--);
        --have;
    }
    /* 2BD3E0: a group of ships that has lost some takes others in their place,
     * the nearest to it, wherever it is. */
    for(int i = 0; afloat && w->session->rules >= PS2_RULES_MINDS && i < u->group_count; ++i) {
        ps2_ai_group_t *g = &u->groups[i];
        while(g->type == type && g->alone && g->count > 0 && g->count < least &&
              g->count < PS2_AI_GROUP_MEMBERS) {
            const ps2_object_t *leader = unit_of(w, g->ids[0]);
            int near = -1;
            for(int k = 0; k < n; ++k)
                if(unit_of(w, ids[k]) != NULL &&
                   (near < 0 || distance2(unit_of(w, ids[k]), leader->x, leader->y) <
                                    distance2(unit_of(w, ids[near]), leader->x, leader->y)))
                    near = k;
            if(near < 0)
                break;
            g->ids[g->count++] = (int16_t)ids[near];
            ids[near] = -1;
        }
    }
    for(; have < wanted; ++have) {
        int16_t who[PS2_AI_GROUP_MEMBERS];
        int count = 0, size = least;
        ps2_ai_group_t *g;
        if(!afloat) {
            size += ps2_func_1AAB30() % (number[0x62] + 1 > 0 ? number[0x62] + 1 : 1);
            if(size > number[0x1A])
                size = number[0x1A];
            if((count = cluster(w, ids, n, (float)ai->sn[SN_FORM_DISTANCE], who)) < 0)
                return -1;
            for(int i = size < 0 ? 0 : size; i < count; ++i) /* the rest stay free */
                for(int k = 0; k < n; ++k)
                    if(ids[k] == -1) {
                        ids[k] = who[i];
                        break;
                    }
        } else
            while(count < size && count < PS2_AI_GROUP_MEMBERS) { /* the nearest to 0,0 */
                int near = -1;
                for(int i = 0; i < n; ++i) {
                    const ps2_object_t *o = unit_of(w, ids[i]);
                    if(o != NULL && (near < 0 || distance2(o, 0.0f, 0.0f) <
                                                     distance2(unit_of(w, ids[near]), 0.0f, 0.0f)))
                        near = i;
                }
                if(near < 0)
                    break;
                who[count++] = (int16_t)ids[near];
                ids[near] = -1;
            }
        if(count > size)
            count = size;
        if(count <= 0)
            break;
        if((g = ps2_ai_units_new_group(u, type)) == NULL)
            return ai_units_error("no memory for a group");
        g->since = w->world_time_ms;
        g->alone = 1;
        for(int i = 0; i < count; ++i) {
            g->ids[g->count++] = who[i];
            if(ps2_live_world_stop_unit(w, unit_of(w, who[i])) < 0)
                return -1;
        }
    }
    return 0;
}

typedef struct {
    ps2_object_t *object;
    float quick, distance;
    uint8_t same_zone, wall, minor;
} candidate_t;

enum { CANDIDATES = 256 };

/* 2A1B60: ahead of everything what it was told to look for, then by zone,
 * walls last, buildings of little worth after the rest. */
static int rank(const candidate_t *c, int special, int blocked) {
    if(special)
        return 100;
    return (c->same_zone ? 8 : 0) + ((c->wall != 0) == (blocked != 0) ? 4 : 0) + (c->minor ? 0 : 2);
}

/* 2A17D0. 1 what ends the game goes first: the kings of a regicide, a wonder
 * that stands and the monasteries with the relics of who has them all. 2 the
 * rest of that player's monasteries and its monks with a relic. */
static int prized(const ps2_live_world_t *w, const ps2_ai_player_t *ai, const ps2_object_t *e) {
    const ps2_ai_script_state_t *known = ai->script != NULL ? &ai->script->state : NULL;
    const int owner = e->owner->number, id = e->master->id;
    if(w->session->regicide && e->master->unit_class == 0x3B)
        return 1;
    if(known != NULL && owner >= 0 && owner <= 8) {
        if(known->relics[owner] && (e->master->unit_class == CLASS_MONK_WITH_RELIC || id == 0x68))
            return id == 0x68 && ps2_func_268530(e) > 0 ? 1 : 2;
        if(known->wonder[owner] && id == 0x114)
            return 1;
    }
    return id == 0x68 && ai->sn[SN_SPECIAL_ATTACK] == 1;
}

int ps2_ai_units_beside(ps2_live_world_t *w, const ps2_object_t *unit, const ps2_object_t *o,
                        int zone) {
    /* The ground under a building is not. */
    const int around = o->master->type == GENIE_UNIT_BUILDING ? 3 : 0;
    const int ox = ps2_func_123350(o->x), oy = ps2_func_123350(o->y);
    for(int y = oy - around; y <= oy + around; ++y)
        for(int x = ox - around; x <= ox + around; ++x)
            if(in_map(w, x, y) && zone_at(w, unit, x, y) == zone)
                return 1;
    return 0;
}

/* 1DE0C0, a way when the water counts as ground: the zones of the unit joined
 * by it. joined[a] == joined[b] when there is one. */
static uint8_t join(uint8_t *joined, uint8_t a) {
    while(joined[a] != a)
        a = joined[a] = joined[joined[a]];
    return a;
}

static int join_by_water(ps2_live_world_t *w, const ps2_object_t *unit, uint8_t joined[256]) {
    const ps2_region_state_t *zones = zones_for(w, unit->master->terrain_effect_id);
    const int width = w->map_copy.width, height = w->map_copy.height;
    if(zones == NULL)
        return -1;
    for(int i = 0; i < 256; ++i)
        joined[i] = (uint8_t)i;
    for(int y = 0; y < height; ++y)
        for(int x = 0; x < width; ++x)
            for(int k = 0; k < 2; ++k) {
                const int x2 = x + (k == 0), y2 = y + (k == 1);
                int open = 1;
                if(x2 >= width || y2 >= height)
                    continue;
                for(int e = 0; e < 2; ++e) {
                    const int t = w->map_copy.tiles[(e ? y2 : y) * width + (e ? x2 : x)].terrain;
                    open &= t == 1 || t == 0x16 || t == 0x17 || zones->costs[t] > 0.0f;
                }
                if(open)
                    joined[join(joined, (uint8_t)ps2_func_334FC0(&zones->tiles, x, y))] =
                        join(joined, (uint8_t)ps2_func_334FC0(&zones->tiles, x2, y2));
            }
    for(int i = 0; i < 256; ++i)
        joined[i] = join(joined, (uint8_t)i);
    return 0;
}

static int across(ps2_live_world_t *w, const ps2_object_t *unit, const ps2_object_t *o,
                  const uint8_t *joined, int zone) {
    const int around = o->master->type == GENIE_UNIT_BUILDING ? 3 : 0;
    const int ox = ps2_func_123350(o->x), oy = ps2_func_123350(o->y);
    for(int y = oy - around; y <= oy + around; ++y)
        for(int x = ox - around; x <= ox + around; ++x)
            if(in_map(w, x, y) && joined[zone_at(w, unit, x, y) & 0xFF] == joined[zone & 0xFF])
                return 1;
    return 0;
}

/* 2A2360, 2A0F80 and 2A17D0. The damage of the members is worked out once for
 * each kind of unit, not for each unit, which only leaves out the slope. A
 * target of the same zone counts as reached: another_target looks for the way.
 * When the group finds that it is not, it leaves it for a minute and tries the
 * walls first. `shut`: targets left out. */
static int choose_target(ps2_live_world_t *w, const ps2_ai_player_t *ai, const ps2_ai_group_t *g,
                         int way, int blocked, const int32_t *shut, int shut_count,
                         ps2_object_t **out, int *crosses) {
    const int p = ai->player_index, enemy = current_enemy(w, p);
    const int afloat = g->type == PS2_AI_GROUP_BOAT_ATTACK;
    const ps2_object_list_t *list;
    struct { ps2_object_t *unit; int count; } kinds[PS2_AI_GROUP_MEMBERS];
    candidate_t *found;
    ps2_object_t *leader = unit_of(w, g->ids[0]);
    float x = 0.0f, y = 0.0f, low_q = INFINITY, high_q = 0.0f, low_d = INFINITY, high_d = 0.0f;
    float best_score = 0.0f;
    int kind_count = 0, count = 0, best_rank = 0, zone, result = 0;
    uint8_t joined[256];
    *out = NULL;
    *crosses = 0;
    if(enemy < 0)
        return 0;
    if((zone = zone_of(w, leader)) < 0 ||
       (way != PS2_AI_BY_LAND && join_by_water(w, leader, joined) < 0))
        return -1;
    for(int i = 0; i < g->count; ++i) {
        ps2_object_t *o = unit_of(w, g->ids[i]);
        int k = 0;
        x += o->x / (float)g->count;
        y += o->y / (float)g->count;
        while(k < kind_count && kinds[k].unit->master != o->master)
            ++k;
        if(k == kind_count) {
            kinds[kind_count].unit = o;
            kinds[kind_count++].count = 0;
        }
        ++kinds[k].count;
    }
    if((found = malloc(sizeof *found * CANDIDATES)) == NULL)
        return ai_units_error("no memory to choose a target");
    list = &w->players[enemy].objects;
    for(int16_t i = 0; i < list->count && count < CANDIDATES; ++i) {
        ps2_object_t *e = list->items[i];
        candidate_t *c = &found[count];
        const int ex = alive(e) ? ps2_func_123350(e->x) : -1;
        const int ey = alive(e) ? ps2_func_123350(e->y) : -1;
        float force = 0.0f;
        int seen, near;
        if(ex < 0 || !in_map(w, ex, ey) || e->hitpoints <= 0.0f || e->f1C != NULL ||
           (e->master->type != GENIE_UNIT_CREATABLE && e->master->type != GENIE_UNIT_BUILDING) ||
           skipping(w, g, e->id))
            continue;
        near = 0;
        for(int k = 0; k < shut_count; ++k)
            near |= shut[k] == e->id;
        if(near)
            continue;
        seen = sight(w, p, ex, ey);
        if(seen == 0 || (seen == 0x80 && e->master->f57 == 0 &&
                         e->master->type != GENIE_UNIT_BUILDING) ||
           (seen == 0x80 && w->session->rules >= PS2_RULES_MINDS && !ps2_ai_units_knows(w, p, e)))
            continue;
        if(!afloat && class_in(e, boats))
            continue;
        near = ps2_ai_units_beside(w, leader, e, zone);
        if(afloat && !class_in(e, boats) && e->master->id != 45 &&
           (e->master->unit_class != CLASS_WALL || !near))
            continue;
        for(int k = 0; k < kind_count; ++k) {
            const ps2_object_master_t *m = kinds[k].unit->master;
            float factor, damage = 0.0f;
            if(m->attack_count > 0 && m->attacks != NULL &&
               (ps2_func_368B60(kinds[k].unit, e, &w->combat_damage_view, &factor) < 0 ||
                ps2_func_1960D0(e, m->attack_count, m->attacks, factor,
                                w->combat_damage_view.terrain_tables, &damage) < 0)) {
                free(found);
                return -1;
            }
            force += (float)kinds[k].count * damage / (m->f100 > 0.0f ? m->f100 : 1.0f);
        }
        *c = (candidate_t){e, force < 1e-7f ? 9999.0f : e->hitpoints / force,
                           sqrtf((e->x - x) * (e->x - x) + (e->y - y) * (e->y - y)),
                           (uint8_t)near,
                           e->master->unit_class == CLASS_WALL || e->master->unit_class == CLASS_GATE,
                           0};
        switch(e->master->id) {
        case 0x46: case 0x232: case 0x248: case 0x67: case 0x32: case 0xD1: case 0x44:
            c->minor = 1;
            break;
        default: break;
        }
        low_q = fminf(low_q, c->quick);
        high_q = fmaxf(high_q, c->quick);
        low_d = fminf(low_d, c->distance);
        high_d = fmaxf(high_d, c->distance);
        ++count;
    }
    for(int i = 0; i < count; ++i) {
        const candidate_t *c = &found[i];
        const int prize = prized(w, ai, c->object);
        const int r = rank(c, prize == 1, blocked);
        /* The second part uses the numbers of the first, as the original. */
        const float quick = high_q - low_q < 1e-7f ? 25.0f
            : 25.0f - (c->quick - low_q) / (high_q - low_q) * 25.0f;
        float score = 2.0f * quick + (high_d - low_d < 1e-7f ? 25.0f
            : 25.0f - (c->distance - low_d) / (high_d - low_d) * 25.0f);
        if(prize != 0) /* of the first kind the first of the list */
            score = prize == 1 ? 0.0f : c->same_zone ? 74.9f : 99.9f;
        if(way == PS2_AI_ONLY_ACROSS && c->same_zone)
            continue;
        if((!c->same_zone && (way == PS2_AI_BY_LAND ||
                              !across(w, leader, c->object, joined, zone))) || (result && (r < best_rank || (r == best_rank && score <= best_score))))
            continue;
        result = 1;
        *out = c->object;
        *crosses = !c->same_zone;
        best_rank = r;
        best_score = score;
    }
    free(found);
    return result;
}

int ps2_ai_units_choose_target(ps2_live_world_t *w, ps2_ai_player_t *ai, ps2_ai_group_t *g,
                               int way, ps2_object_t **out, int *crosses) {
    return choose_target(w, ai, g, way, g->blocked, NULL, 0, out, crosses);
}

static int order_group(ps2_live_world_t *w, const ps2_ai_group_t *g, ps2_object_t *target, float x,
                       float y, const float (*points)[2], int n) {
    int32_t ids[PS2_AI_GROUP_MEMBERS];
    for(int i = 0; i < g->count; ++i)
        ids[i] = g->ids[i];
    return ps2_live_world_order_units_through(w, target, x, y, ids, g->count, points, n);
}

enum { WAY_POINTS = 128 };

/* 2A2360 and 2A2250: the way to the target around the buildings that killed
 * something of the computer in the last quarter of an hour. How many points;
 * 0 when there is no such way, and then it goes straight on (1DDE40). Without
 * those buildings it is the way that the group finds alone. */
static int way_around(ps2_live_world_t *w, const ps2_ai_player_t *ai, const ps2_ai_group_t *g,
                      const ps2_object_t *target, float (*points)[2]) {
    const ps2_ai_units_t *u = ai->units;
    const ps2_object_t *leader = unit_of(w, g->ids[0]);
    int32_t zones[PS2_AI_KILLERS][4];
    ps2_path_grid_view_t *grid = NULL;
    ps2_path_node_t route;
    float range = 16.0f;
    int n = 0, count = 0, r;
    if(w->session->rules < PS2_RULES_MINDS || leader == NULL)
        return 0;
    for(int32_t i = 0; i < u->killer_count; ++i) {
        const ps2_ai_killer_t *k = &u->killers[i];
        if(k->player != target->owner->number || w->world_time_ms - k->when > 900000u ||
           unit_of(w, k->id) == NULL)
            continue;
        zones[n][0] = k->x - k->radius;
        zones[n][1] = k->y - k->radius;
        zones[n][2] = k->x + k->radius;
        zones[n++][3] = k->y + k->radius;
    }
    if(n == 0)
        return 0;
    if(ps2_func_1D7BB0(ps2_path_cache_view(w->path_cache), leader->master, &grid) < 0)
        return -1;
    if(grid == NULL)
        return 0;
    for(int i = 0; i < g->count; ++i) {
        float reach;
        if(ps2_func_197CB0(unit_of(w, g->ids[i]), &reach) < 0)
            return -1;
        range = fminf(range, reach);
    }
    if(target->master->unit_class == 0x21) /* 1FE830 */
        range = 0.0f;
    if(w->detached_search != NULL)
        return ai_units_error("unrecovered search of a way");
    memset(&route, 0, sizeof route);
    if(ps2_func_1FD400(&route, -1) == NULL)
        return -1;
    r = ps2_func_1D2DE0(grid, &route, n, zones, PS2_AI_KILLERS, leader->x, leader->y, target->x,
                        target->y, target->master->size_x + leader->master->size_x, range,
                        &w->detached_search);
    if(r >= 0 && (r & 0xFF) == 1 && (int8_t)route.f20 > 2)
        for(; count < (int8_t)route.f20 && count < WAY_POINTS; ++count) {
            float at[3];
            if(ps2_func_1FD4E0(at, &route, count) < 0) {
                r = -1;
                break;
            }
            points[count][0] = (float)(int)at[0] + 0.5f; /* 19CE60 */
            points[count][1] = (float)(int)at[2] + 0.5f;
        }
    if(ps2_func_1FD480(&route, -1) < 0 || r < 0)
        return -1;
    return count;
}

/* 1DDE40: whether the walls of the owner of a target are all that is between it
 * and a unit. `first`: what to attack, the wall of that way that comes first.
 * In the original the list of them is always empty, as it is given no room
 * (200FF0), and a group stays in front of the walls for ever. */
static int behind_walls(ps2_live_world_t *w, ps2_object_t *who, ps2_object_t *target,
                        float range, ps2_object_t **first) {
    const ps2_region_state_t *zones = zones_for(w, who->master->terrain_effect_id);
    const int x = ps2_func_123350(who->x), y = ps2_func_123350(who->y);
    const int to_x = ps2_func_123350(target->x), to_y = ps2_func_123350(target->y);
    const int around = ps2_func_123350(range);
    ps2_path_node_t route;
    int joined, r;
    if(zones == NULL)
        return -1;
    joined = zone_at(w, who, x, y) == zone_at(w, who, to_x, to_y);
    for(int ty = to_y - around; ty <= to_y + around && !joined; ++ty) /* 335040 */
        for(int tx = to_x - around; tx <= to_x + around && !joined; ++tx)
            joined = in_map(w, tx, ty) &&
                     sqrtf((float)((tx - to_x) * (tx - to_x) + (ty - to_y) * (ty - to_y))) <= range &&
                     zone_at(w, who, tx, ty) == zone_at(w, who, x, y);
    if(!joined)
        return 0;
    memset(&route, 0, sizeof route);
    if(ps2_func_1FD400(&route, -1) == NULL)
        return -1;
    r = ps2_func_1FF060(&w->tile_search_view, x, y, to_x, to_y, who, target->id, NULL, range,
                        target->owner->number, CLASS_WALL, &route, 0);
    if(ps2_func_1FD480(&route, -1) < 0 || r < 0)
        return -1;
    *first = target;
    for(int i = w->tile_search_view.collected_count; i-- > 0 && *first == target;) {
        ps2_object_t *wall = unit_of(w, w->tile_search_view.collected_ids[i]);
        if(wall != NULL && alive(wall) && wall->hitpoints > 0.0f)
            *first = wall;
    }
    return (r & 0xFF) != 0;
}

enum { WAYS_A_TURN = 4 };

/* 2A2360 and 1DDE40: a target that the leader cannot get to is left for the
 * next one at once, unless only walls are in the way: then it breaks through. The original goes through
 * all of them, for as long as a turn lasts, and goes on in the next one; here
 * there are four searches each turn. Without a way to any there is no target.
 * Before PS2_RULES_WAYS no more than those four were looked at, the walls came
 * first and without a way to any the group walked to the first. */
static int another_target(ps2_live_world_t *w, const ps2_ai_player_t *ai, ps2_ai_group_t *g,
                          int way, ps2_object_t **target, int *crosses) {
    const int all = w->session->rules >= PS2_RULES_WAYS;
    ps2_ai_units_t *u = ai->units;
    ps2_object_t *leader = unit_of(w, g->ids[0]), *next = *target, *first;
    int32_t here[WAYS_A_TURN], *shut = all ? u->shut : here;
    float range = 16.0f;
    int over = *crosses, n = 0, r;
    if(w->session->rules < PS2_RULES_REACHES || leader == NULL)
        return 0;
    for(int i = 0; i < g->count; ++i) {
        float reach;
        if(ps2_func_197CB0(unit_of(w, g->ids[i]), &reach) < 0)
            return -1;
        range = fminf(range, reach);
    }
    if(all) {
        if(u->shut_leader == leader->id)
            n = u->shut_count;
        else if(u->shut_leader != -1 && w->world_time_ms - u->shut_ms < 2000u)
            return 1; /* one group after another: the other is still looking */
        u->shut_leader = -1;
        if(n > 0 && choose_target(w, ai, g, way, g->blocked, shut, n, &next, &over) < 0)
            return -1;
    }
    for(int seen = 0; next != NULL; ) {
        first = next;
        r = over ? 1 : ps2_live_world_reaches(w, leader, next, range);
        ++seen;
        if(r == 0 && all) { /* and that is another search */
            r = behind_walls(w, leader, next, range, &first);
            ++seen;
        }
        if(r < 0)
            return -1;
        if(r) {
            if(n > 0 && !all) {
                g->skipped = shut[0];
                g->skipped_ms = w->world_time_ms;
                g->blocked = 1;
            }
            *target = first;
            *crosses = over;
            return 0;
        }
        shut[n++] = next->id;
        if(seen >= WAYS_A_TURN || n == PS2_AI_SHUT) {
            if(!all)
                return 0;
            if(n < PS2_AI_SHUT) {
                u->shut_leader = leader->id;
                u->shut_ms = w->world_time_ms;
                u->shut_count = n;
            }
            *target = NULL;
            return 1;
        }
        if(choose_target(w, ai, g, way, all ? g->blocked : 1, shut, n, &next, &over) < 0)
            return -1;
    }
    if(all)
        *target = NULL;
    return 0;
}

/* 2AC370, order 2: also remembers where it went. */
static int attack_through(ps2_live_world_t *w, const ps2_ai_group_t *g, ps2_object_t *target,
                          const float (*points)[2], int n) {
    const ps2_object_t *leader = unit_of(w, g->ids[0]);
    const int x = ps2_func_123350(target->x), y = ps2_func_123350(target->y);
    if(leader != NULL)
        ps2_ai_site_fight(w, owner_ai(w, leader), x - 7, y - 7, x + 7, y + 7,
                          target->owner->number);
    return order_group(w, g, target, target->x, target->y, points, n);
}

static int attack_with(ps2_live_world_t *w, const ps2_ai_group_t *g, ps2_object_t *target) {
    return attack_through(w, g, target, NULL, 0);
}

int ps2_ai_units_send(ps2_live_world_t *w, ps2_ai_group_t *g, ps2_object_t *target) {
    g->state = PS2_AI_ATTACK;
    g->target = target->id;
    g->last_x = target->x;
    g->last_y = target->y;
    g->tries = 0;
    return attack_with(w, g, target) < 0 ? -1 : 1;
}

static int stop_group(ps2_live_world_t *w, const ps2_ai_group_t *g) {
    for(int i = 0; i < g->count; ++i)
        if(ps2_live_world_stop_unit(w, unit_of(w, g->ids[i])) < 0)
            return -1;
    return 0;
}

static int group_resting(const ps2_live_world_t *w, const ps2_ai_group_t *g) {
    for(int i = 0; i < g->count; ++i)
        if(!resting(w, unit_of(w, g->ids[i])))
            return 0;
    return 1;
}

static const ps2_ai_group_t *group_of(const ps2_ai_player_t *ai, int32_t id) {
    const ps2_ai_units_t *u = ai->units;
    for(int i = 0; u != NULL && i < u->group_count; ++i)
        for(int k = 0; k < u->groups[i].count; ++k)
            if(u->groups[i].ids[k] == id)
                return &u->groups[i];
    return NULL;
}

int ps2_ai_units_unmoved(const ps2_ai_player_t *ai, int32_t id, int ignore) {
    const ps2_ai_group_t *g = group_of(ai, id);
    return g != NULL &&
           (g->type == PS2_AI_GROUP_EXPLORE || g->type == PS2_AI_GROUP_BOAT_EXPLORE ||
            (ignore && g->state == PS2_AI_ATTACK));
}

int ps2_ai_units_busy(const ps2_ai_player_t *ai, int32_t id) {
    const ps2_ai_group_t *g = group_of(ai, id);
    return g != NULL && (g->state == PS2_AI_ATTACK || g->state == PS2_AI_EXPLORE);
}

int ps2_ai_units_respond(ps2_live_world_t *w, ps2_ai_player_t *ai, ps2_object_t *attacker,
                         int32_t distance) {
    static const uint8_t types[2] = {PS2_AI_GROUP_ATTACK, PS2_AI_GROUP_BOAT_ATTACK};
    const float spacing = (float)ai->sn[SN_GATHER_SPACING] + 1.0f;
    ps2_ai_units_t *u = ai->units;
    if(u == NULL)
        return 0;
    tidy(w, ai);
    for(int pass = class_in(attacker, boats) ? 1 : 0; pass < 2; ++pass) {
        ps2_ai_group_t *best = NULL;
        ps2_object_t *leader;
        int32_t near = distance;
        int zone;
        for(int i = 0; i < u->group_count; ++i) {
            ps2_ai_group_t *g = &u->groups[i];
            int32_t away;
            int ready = g->type == types[pass] && !ps2_ai_transport_waits(g) &&
                        group_resting(w, g);
            leader = unit_of(w, g->ids[0]);
            for(int k = 1; k < g->count && ready; ++k)
                ready = distance2(unit_of(w, g->ids[k]), leader->x, leader->y) <= spacing * spacing;
            if(!ready)
                continue;
            away = ps2_func_123350(sqrtf(distance2(leader, attacker->x, attacker->y)));
            if(away < near) {
                near = away;
                best = g;
            }
        }
        if(best == NULL)
            continue;
        leader = unit_of(w, best->ids[0]);
        if((zone = zone_of(w, leader)) < 0)
            return -1;
        if(zone_at(w, leader, ps2_func_123350(attacker->x), ps2_func_123350(attacker->y)) != zone)
            return 0;
        return ps2_ai_units_send(w, best, attacker);
    }
    return 0;
}

static void gather_again(const ps2_live_world_t *w, ps2_ai_group_t *g) { /* 2ACC60 */
    g->state = PS2_AI_GATHER;
    g->target = -1;
    g->tries = 0;
    g->since = w->world_time_ms;
}

/* 2B2A90: together, or tired of waiting. */
static int gathered(ps2_live_world_t *w, const ps2_ai_player_t *ai, ps2_ai_group_t *g) {
    ps2_object_t *leader = unit_of(w, g->ids[0]);
    const float spacing = (float)ai->sn[SN_GATHER_SPACING] + 1.0f;
    int all = 1;
    if(g->tries >= 11)
        return 1;
    for(int i = 1; i < g->count; ++i) {
        ps2_object_t *o = unit_of(w, g->ids[i]);
        if(distance2(o, leader->x, leader->y) <= spacing * spacing)
            continue;
        all = 0;
        if(resting(w, o) && order_alone(w, o, NULL, leader->x, leader->y) < 0)
            return -1;
    }
    g->tries = (uint8_t)(g->tries + !all);
    return all;
}

static int run_attack(ps2_live_world_t *w, ps2_ai_player_t *ai, ps2_ai_group_t *g) {
    ps2_object_t *target = unit_of(w, g->target);
    const int p = ai->player_index;
    float points[WAY_POINTS][2];
    int together, crosses, way, n;
    if(g->state == PS2_AI_LOOK) { /* 2B41D0 */
        const uint32_t spent = w->world_time_ms - g->when;
        if((spent <= 500u || !group_resting(w, g)) && spent <= 15000u)
            return 0;
        gather_again(w, g);
    }
    if(g->state == PS2_AI_ATTACK) { /* 2B3C60 */
        int lost = !alive(target) || target->hitpoints <= 0.0f || target->f1C != NULL ||
                   w->diplomacy[p][target->owner->number] != 3;
        if(!lost && target->master->type != GENIE_UNIT_BUILDING) {
            const int seen = sight(w, p, ps2_func_123350(target->x), ps2_func_123350(target->y));
            lost = seen == 0 || (seen == 0x80 && target->master->f57 == 0);
        }
        if(!lost) {
            g->last_x = target->x;
            g->last_y = target->y;
            if(!group_resting(w, g)) {
                g->tries = 0;
                return 0;
            }
            if(++g->tries <= 3)
                return attack_with(w, g, target) < 0 ? -1 : 0;
            skip_target(w, g);
            g->blocked = 1;
        } else {
            g->blocked = 0;
            if(stop_group(w, g) < 0)
                return -1;
        }
        gather_again(w, g);
    }
    if((together = gathered(w, ai, g)) <= 0)
        return together;
    if(g->type == PS2_AI_GROUP_BOAT_ATTACK && count_enemy_objects(w, p) == 0) {
        /* 2B2A90: ships without an enemy look for one first. */
        for(int i = 0; i < g->count; ++i) {
            ps2_object_t *o = unit_of(w, g->ids[i]);
            if(resting(w, o) && explore(w, o, &g->walk) < 0)
                return -1;
        }
        return 0;
    }
    if(g->alone && !ai->units->may_attack)
        return 0;
    /* 2B4580. Ships do not go aboard another. */
    way = g->type == PS2_AI_GROUP_ATTACK && ps2_ai_transport_free(ai->units) >= 0 ? PS2_AI_ANY_WAY
                                                                                  : PS2_AI_BY_LAND;
    if(ps2_ai_units_choose_target(w, ai, g, way, &target, &crosses) < 0)
        return -1;
    if(target != NULL && (n = another_target(w, ai, g, way, &target, &crosses)) != 0)
        return n < 0 ? -1 : 0; /* still looking */
    g->tries = 0;
    if(target != NULL && crosses) {
        ps2_ai_transport_wait(g, target);
        return 0;
    }
    if(target != NULL) {
        g->state = PS2_AI_ATTACK;
        g->target = target->id;
        g->last_x = target->x;
        g->last_y = target->y;
        if((n = way_around(w, ai, g, target, points)) < 0)
            return -1;
        return attack_through(w, g, target, points, n) < 0 ? -1 : 0;
    }
    g->blocked = 0;
    if(w->world_time_ms - g->since > 5000u) {
        const ps2_object_t *leader = unit_of(w, g->ids[0]);
        float x = (g->last_x < 0.0f ? leader->x : g->last_x) + (float)(ps2_func_1AAB30() % 41 - 20);
        float y = (g->last_y < 0.0f ? leader->y : g->last_y) + (float)(ps2_func_1AAB30() % 41 - 20);
        x = fminf(fmaxf(x, 1.0f), (float)w->map_copy.width - 1.0f);
        y = fminf(fmaxf(y, 1.0f), (float)w->map_copy.height - 1.0f);
        g->state = PS2_AI_LOOK;
        g->when = w->world_time_ms;
        return order_group(w, g, NULL, x, y, NULL, 0) < 0 ? -1 : 0;
    }
    return 0;
}

/* ------------------------------------------------------------------------
 * Relics (2B42A0, 2B4420): each monk without a group goes for one of its own.
 * ------------------------------------------------------------------------ */

/* 29FC40: the nearest one nobody else goes for, away from enemies. */
static ps2_object_t *find_relic(ps2_live_world_t *w, const ps2_ai_player_t *ai,
                                const ps2_object_t *monk) {
    const ps2_object_list_t *lists[2] = {&w->players[0].objects, &w->players[0].flag1_objects};
    const int p = ai->player_index, zone = zone_of(w, monk);
    ps2_object_t *best = NULL;
    int best_cost = 0;
    for(int k = 0; k < 2; ++k)
        for(int16_t i = 0; i < lists[k]->count; ++i) {
            ps2_object_t *r = lists[k]->items[i];
            int x, y, cost, enemies = 0, taken = 0;
            if(r == NULL || r->master == NULL || r->master->unit_class != CLASS_RELIC ||
               r->state > 2 || r->f1C != NULL || !ps2_ai_units_knows(w, p, r))
                continue;
            x = ps2_func_123350(r->x);
            y = ps2_func_123350(r->y);
            for(int g = 0; g < ai->units->group_count; ++g) /* 2C2280 */
                taken |= ai->units->groups[g].type == PS2_AI_GROUP_RELIC &&
                         ai->units->groups[g].target == r->id;
            if(taken || zone_at(w, monk, x, y) != zone)
                continue;
            for(size_t q = 1; q < w->registry.player_count; ++q) { /* 29E230 */
                const ps2_object_list_t *theirs = &w->players[q].objects;
                for(int16_t j = 0; w->diplomacy[p][q] == 3 && j < theirs->count; ++j) {
                    const ps2_object_t *e = theirs->items[j];
                    if(alive(e) && e->f1C == NULL && ps2_ai_units_knows(w, p, e)) {
                        const ps2_ai_sighting_t *was = ps2_ai_units_sighting(ai->units, e->id);
                        const int dx = (was != NULL ? was->x : ps2_func_123350(e->x)) - x;
                        const int dy = (was != NULL ? was->y : ps2_func_123350(e->y)) - y;
                        enemies += dx * dx + dy * dy <= 25;
                    }
                }
            }
            cost = (enemies + 1) * ps2_func_123350(sqrtf(distance2(monk, r->x, r->y)));
            if(best != NULL && cost >= best_cost)
                continue;
            best = r;
            best_cost = cost;
        }
    return best;
}

/* 2A3980: the nearest monastery that is not about to fall. */
static ps2_object_t *find_monastery(const ps2_live_world_t *w, const ps2_ai_player_t *ai,
                                    const ps2_object_t *monk) {
    const ps2_object_list_t *own = &w->players[ai->player_index].objects;
    ps2_object_t *best = NULL;
    for(int16_t i = 0; i < own->count; ++i) {
        ps2_object_t *m = own->items[i];
        if(alive(m) && m->master->id == 0x68 &&
           m->hitpoints > 0.2f * (float)m->master->hitpoints &&
           (best == NULL || distance2(monk, m->x, m->y) < distance2(monk, best->x, best->y)))
            best = m;
    }
    return best;
}

/* One of each a turn. */
static int relic_groups(ps2_live_world_t *w, ps2_ai_player_t *ai) {
    static const uint8_t classes[2] = {CLASS_MONK, CLASS_MONK_WITH_RELIC};
    int32_t ids[PS2_AI_GROUP_MEMBERS];
    for(int k = 0; k < 2; ++k) {
        int all, n = free_units(w, ai, C(classes[k]), ids, PS2_AI_GROUP_MEMBERS, &all);
        ps2_ai_group_t *g;
        ps2_object_t *relic = NULL;
        for(int i = 0; i < n; ++i)
            if(resting(w, unit_of(w, ids[i]))) {
                ids[0] = ids[i];
                n = -1;
            }
        if(n != -1 || (k == 0 && (relic = find_relic(w, ai, unit_of(w, ids[0]))) == NULL))
            continue;
        if((g = ps2_ai_units_new_group(ai->units, PS2_AI_GROUP_RELIC)) == NULL)
            return ai_units_error("no memory for a group");
        g->ids[g->count++] = (int16_t)ids[0];
        g->state = k == 0 ? PS2_AI_GATHER : PS2_AI_FETCH;
        g->target = relic != NULL ? relic->id : -1;
    }
    return 0;
}

/* 2B4A70, 2B3EE0 and 2B3FB0. The group is over when count is 0. The relic is
 * always of the zone of the monk, so that it never needs a ship. */
static int run_relic(ps2_live_world_t *w, ps2_ai_player_t *ai, ps2_ai_group_t *g,
                     ps2_object_t *o) {
    const int has = o->master->unit_class == CLASS_MONK_WITH_RELIC;
    ps2_object_t *relic = unit_of(w, g->target), *home;
    if(g->state == PS2_AI_GATHER) {
        if(relic == NULL && (relic = find_relic(w, ai, o)) == NULL) {
            g->count = 0;
            return 0;
        }
        if(find_monastery(w, ai, o) == NULL) {
            g->target = -1;
            return 0;
        }
        g->target = relic->id;
        g->last_x = relic->x;
        g->last_y = relic->y;
        g->state = PS2_AI_FETCH;
        return order_group(w, g, relic, relic->x, relic->y, NULL, 0) < 0 ? -1 : 0;
    }
    if(g->state == PS2_AI_FETCH) {
        if(has)
            g->state = PS2_AI_BRING;
        else if(relic == NULL || relic->f1C != NULL)
            g->count = 0;
        return 0;
    }
    if(!has) {
        g->count = 0;
        return 0;
    }
    if((home = find_monastery(w, ai, o)) == NULL)
        return 0;
    g->target = home->id;
    if(doing(o) != NULL && doing(o)->kind == 3)
        return 0;
    return order_group(w, g, home, home->x, home->y, NULL, 0) < 0 ? -1 : 0;
}

/* ------------------------------------------------------------------------
 * Docks (284C30, 285420, 296540): on water beside a beach. The random maps
 * from before PS2_RULES_BEACHES have none, and there any shore will do.
 * ------------------------------------------------------------------------ */

static int is_water(int terrain) {
    return terrain == 1 || terrain == 0x16 || terrain == 0x17;
}

static int shore_beyond(const ps2_live_world_t *w, int x, int y) {
    for(int dy = -2; dy <= 2; ++dy)
        for(int dx = -2; dx <= 2; ++dx) {
            const int terrain = in_map(w, x + dx, y + dy) ?
                w->map_copy.tiles[(y + dy) * w->map_copy.width + x + dx].terrain : 1;
            if(!is_water(terrain) && terrain != 4 && terrain != 15 && terrain != 26)
                return 1;
        }
    return 0;
}

/* 296B70: whole tiles to the nearest dock, -1 none. */
static int nearest_dock(const ps2_object_list_t *own, int x, int y) {
    int near = -1;
    for(int16_t i = 0; i < own->count; ++i) {
        const ps2_object_t *o = own->items[i];
        int dx, dy, d;
        if(!alive(o) || o->master->id != 45)
            continue;
        dx = x - ps2_func_123350(o->x);
        dy = y - ps2_func_123350(o->y);
        d = ps2_func_123350(sqrtf((float)(dx * dx + dy * dy)));
        if(d != 0 && (near == -1 || d < near))
            near = d;
    }
    return near;
}

static int docks_in(const ps2_live_world_t *w, const ps2_ai_player_t *ai,
                    const ps2_region_state_t *zones, int zone) { /* 296A50 */
    const ps2_object_list_t *own = &w->players[ai->player_index].objects;
    int n = 0;
    for(int16_t i = 0; i < own->count; ++i) {
        const ps2_object_t *o = own->items[i];
        n += alive(o) && o->master->id == 45 &&
             (ps2_func_334FC0(&zones->tiles, ps2_func_123350(o->x), ps2_func_123350(o->y)) &
              0xFF) == zone;
    }
    return n;
}

/* 296540: the cheapest place in the biggest water met so far without a dock,
 * or else the cheapest, give or take a number drawn at the start. It does not
 * ask whether the dock fits; here the ones that do not are passed over. */
static int dock_by_columns(ps2_live_world_t *w, const ps2_ai_player_t *ai,
                           const ps2_object_master_t *dock, const ps2_region_state_t *zones,
                           const ps2_object_t *town, const int size[256], float *ox, float *oy) {
    const ps2_object_list_t *own = &w->players[ai->player_index].objects;
    const int width = w->map_copy.width, height = w->map_copy.height;
    const float loose = (float)(ps2_func_1AAB30() % 50);
    int refused[16][2], count = 0;
    int16_t docks[256];
    memset(docks, 0xFF, sizeof docks);
    for(;;) {
        int biggest = -1, first[2] = {-1, -1}, any[2] = {-1, -1}, clear, active;
        const int *at = first;
        float least = INFINITY, cheap = -1.0f;
        for(int x = 1; x < width - 2; ++x)
            for(int y = 1; y < height - 2; ++y) {
                int zone, near, skip = 0;
                float cost;
                if(!is_water(w->map_copy.tiles[y * width + x].terrain) ||
                   sight(w, ai->player_index, x, y) == 0 ||
                   size[zone = ps2_func_334FC0(&zones->tiles, x, y) & 0xFF] <
                       ai->sn[SN_DOCK_WATER] || zone == 0xFF ||
                   !ps2_live_world_on_shore(w, dock, (float)x + 0.5f, (float)y + 0.5f)) /* 296CE0 */
                    continue;
                for(int k = 0; k < count; ++k)
                    skip |= refused[k][0] == x && refused[k][1] == y;
                if(skip)
                    continue;
                if(docks[zone] < 0)
                    docks[zone] = (int16_t)docks_in(w, ai, zones, zone);
                cost = distance2(town, (float)x, (float)y) + (float)docks[zone] * 1000.0f;
                if(docks[zone] == 0 && size[zone] > biggest)
                    biggest = size[zone];
                if((near = nearest_dock(own, x, y)) != -1)
                    cost += (float)(100000 / near);
                if(size[zone] == biggest && cost < least) {
                    least = cost;
                    first[0] = x;
                    first[1] = y;
                }
                if(any[0] == -1 || cost < cheap + loose) {
                    cheap = cost;
                    any[0] = x;
                    any[1] = y;
                }
            }
        if(first[0] == -1)
            at = any;
        if(at[0] == -1)
            return 0;
        *ox = (float)at[0] + 0.5f;
        *oy = (float)at[1] + 0.5f;
        active = w->active_player;
        w->active_player = ai->player_index;
        clear = ps2_live_world_site_clear(w, dock->id, *ox, *oy);
        w->active_player = active;
        if(clear != 0)
            return clear;
        if(count == 16)
            return 0;
        refused[count][0] = at[0];
        refused[count++][1] = at[1];
    }
}

int ps2_ai_units_dock_site(ps2_live_world_t *w, const ps2_ai_player_t *ai, int16_t master_id,
                           float *ox, float *oy) {
    enum { TRIES = 12, DOCKS = 16 };
    const ps2_object_player_t *me = &w->players[ai->player_index];
    const ps2_object_master_t *ship = me->master_count > 19 ? me->master[19] : NULL;
    const ps2_object_master_t *dock = master_id >= 0 && (size_t)master_id < me->master_count ?
                                      me->master[master_id] : NULL;
    const int real = w->session->rules >= PS2_RULES_BEACHES;
    const int width = w->map_copy.width, height = w->map_copy.height;
    const ps2_region_state_t *zones;
    int refused[TRIES][2], refused_count = 0, dock_count = 0, biggest = -1, active;
    struct { float x, y; int zone; } docks[DOCKS];
    uint8_t taken[256] = {0};
    int size[256] = {0}, sand = 0; /* 335210 */
    const ps2_object_t *town = NULL;
    if(ship == NULL && me->master_count > 13)
        ship = me->master[13];
    if(ship == NULL || dock == NULL)
        return ai_units_error("no ship to look for water");
    if((zones = zones_for(w, ship->terrain_effect_id)) == NULL)
        return -1;
    for(int16_t i = 0; i < me->objects.count; ++i) {
        const ps2_object_t *o = me->objects.items[i];
        if(!alive(o))
            continue;
        if(town == NULL || (o->master->id == 109 && town->master->id != 109))
            town = o;
        if(o->master->id == 45 && dock_count < DOCKS) {
            docks[dock_count].x = o->x;
            docks[dock_count].y = o->y;
            docks[dock_count].zone = ps2_func_334FC0(&zones->tiles, ps2_func_123350(o->x),
                                                     ps2_func_123350(o->y)) & 0xFF;
            taken[docks[dock_count++].zone] = 1;
        }
    }
    if(town == NULL)
        return 0;
    for(int i = 0; i < width * height; ++i) {
        ++size[ps2_func_334FC0(&zones->tiles, i % width, i / width) & 0xFF];
        sand |= w->map_copy.tiles[i].terrain == 2;
    }
    if(w->session->rules >= PS2_RULES_FISHING)
        return dock_by_columns(w, ai, dock, zones, town, size, ox, oy);
    /* The biggest water without a dock comes first. */
    for(int pass = 0; pass < 2 + TRIES; ++pass) {
        float best = INFINITY;
        int at[2] = {-1, -1}, biggest_size = 0, clear;
        for(int y = 1; y <= height - 3; ++y)
            for(int x = 1; x <= width - 3; ++x) {
                int zone, beach = 0, skip = 0, inside = 0;
                float cost, near = INFINITY;
                if(!is_water(w->map_copy.tiles[y * width + x].terrain) ||
                   sight(w, ai->player_index, x, y) == 0)
                    continue;
                for(int k = 0; k < 9 && sand && !real; ++k) /* 296CE0 */
                    beach |= w->map_copy.tiles[(y + k / 3 - 1) * width + x + k % 3 - 1].terrain == 2;
                if(real)
                    beach = ps2_live_world_on_shore(w, dock, (float)x + 0.5f, (float)y + 0.5f);
                else if(!sand) { /* the whole dock is on water, two tiles from the land */
                    beach = 1;
                    for(int k = 0; k < 9; ++k)
                        beach &= is_water(w->map_copy.tiles[(y + k / 3 - 1) * width + x + k % 3 - 1]
                                              .terrain);
                    beach = beach && shore_beyond(w, x, y);
                }
                if(!beach)
                    continue;
                zone = ps2_func_334FC0(&zones->tiles, x, y) & 0xFF;
                if(zone >= 255 || size[zone] < ai->sn[SN_DOCK_WATER])
                    continue;
                if(pass == 0) {
                    if(!taken[zone] && size[zone] > biggest_size) {
                        biggest_size = size[zone];
                        biggest = zone;
                    }
                    continue;
                }
                if(biggest >= 0 && zone != biggest)
                    continue;
                for(int k = 0; k < refused_count; ++k)
                    skip |= abs(refused[k][0] - x) <= 1 && abs(refused[k][1] - y) <= 1;
                if(skip)
                    continue;
                for(int k = 0; k < dock_count; ++k) {
                    near = fminf(near, hypotf(docks[k].x - (float)x, docks[k].y - (float)y));
                    inside += docks[k].zone == zone;
                }
                cost = distance2(town, (float)x + 0.5f, (float)y + 0.5f) + 1000.0f * (float)inside +
                       (dock_count > 0 ? 100000.0f / fmaxf(near, 1.0f) : 0.0f);
                if(cost < best) {
                    best = cost;
                    at[0] = x;
                    at[1] = y;
                }
            }
        if(pass == 0)
            continue;
        if(at[0] < 0) {
            if(biggest < 0 || refused_count == 0)
                return 0;
            biggest = -1;
            continue;
        }
        active = w->active_player;
        w->active_player = ai->player_index;
        clear = ps2_live_world_site_clear(w, master_id, (float)at[0] + 0.5f, (float)at[1] + 0.5f);
        w->active_player = active;
        if(clear < 0)
            return -1;
        if(clear == 1) {
            *ox = (float)at[0] + 0.5f;
            *oy = (float)at[1] + 0.5f;
            return 1;
        }
        if(refused_count == TRIES)
            return 0;
        refused[refused_count][0] = at[0];
        refused[refused_count++][1] = at[1];
    }
    return 0;
}

/* ------------------------------------------------------------------------ */

int ps2_ai_units_tick(ps2_live_world_t *w, ps2_ai_player_t *ai) {
    ps2_ai_units_t *u = ai->units;
    const int transports = w->session->rules >= PS2_RULES_TRANSPORTS;
    const int alone = w->session->rules >= PS2_RULES_ATTACKERS && ai->script != NULL;
    tidy(w, ai);
    forget_picks(w, u);
    if(alone)
        attack_clock(w, ai);
    if(explore_groups(w, ai, 0) < 0 || (alone && attack_groups(w, ai, 0) < 0) || civil_explorers(w, ai) < 0 ||
       (alone && attack_groups(w, ai, 1) < 0) || explore_groups(w, ai, 1) < 0 ||
       each_alone(w, ai, C(CLASS_FISHING), PS2_AI_GROUP_FISH) < 0 ||
       each_alone(w, ai, C(CLASS_COG), PS2_AI_GROUP_COG) < 0 ||
       (transports && each_alone(w, ai, C(CLASS_TRANSPORT), PS2_AI_GROUP_TRANSPORT) < 0) ||
       each_alone(w, ai, C(CLASS_CART), PS2_AI_GROUP_CART) < 0 || relic_groups(w, ai) < 0)
        return -1;
    for(int i = 0; i < u->group_count; ++i) {
        ps2_ai_group_t *g = &u->groups[i];
        ps2_object_t *o = unit_of(w, g->ids[0]);
        int done = 0;
        if(ps2_ai_transport_waits(g)) {
            if(ps2_ai_transport_run(w, ai, i) < 0)
                return -1;
            if(u->groups[i].count == 0)
                drop_group(u, i--);
            continue;
        }
        if(o->f1C != NULL)
            continue;
        switch(g->type) {
        case PS2_AI_GROUP_EXPLORE:
        case PS2_AI_GROUP_BOAT_EXPLORE: done = run_explorer(w, ai, g, o); break;
        case PS2_AI_GROUP_FISH: done = run_fishing(w, ai, g, o); break;
        case PS2_AI_GROUP_COG:
        case PS2_AI_GROUP_CART: done = run_trade(w, ai, g, o); break;
        case PS2_AI_GROUP_ATTACK:
        case PS2_AI_GROUP_BOAT_ATTACK: done = run_attack(w, ai, g); break;
        case PS2_AI_GROUP_RELIC:
            done = run_relic(w, ai, g, o);
            if(g->count == 0)
                drop_group(u, i--);
            break;
        case PS2_AI_GROUP_TRANSPORT:
        case PS2_AI_GROUP_BUILDERS: break;
        default: return ai_units_error("unknown kind of group");
        }
        if(done < 0)
            return -1;
    }
    return transports ? ps2_ai_transport_tick(w, ai) : 0;
}

int ps2_ai_units_create(const ps2_live_world_t *w, ps2_ai_player_t *ai) {
    ps2_ai_units_t *u = calloc(1, sizeof *u);
    if(u == NULL)
        return 0;
    u->shut_leader = -1;
    u->width = w->map_copy.width;
    u->height = w->map_copy.height;
    u->mark_bytes = ((size_t)u->width * (size_t)u->height + 3) / 4;
    if((u->marks = calloc(u->mark_bytes, 1)) == NULL) {
        free(u);
        return 0;
    }
    ai->units = u;
    for(int i = 0; i < SN_END - SN_FIRST; ++i)
        ai->sn[SN_FIRST + i] = ps2_ai_units_scaled(w, ai, SN_FIRST + i, numbers[i].value);
    return 1;
}

void ps2_ai_units_release(ps2_ai_player_t *ai) {
    if(ai->units == NULL)
        return;
    free(ai->units->groups);
    free(ai->units->picks);
    free(ai->units->sightings);
    free(ai->units->killers);
    free(ai->units->marks);
    free(ai->units);
    ai->units = NULL;
}
