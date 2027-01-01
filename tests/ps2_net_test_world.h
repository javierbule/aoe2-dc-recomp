/* What two consoles must have the same, and orders of a person for them. After
 * ps2_live_test_game.h. */
#ifndef AOE2DC_PS2_NET_TEST_WORLD_H
#define AOE2DC_PS2_NET_TEST_WORLD_H

#include "ps2_net_order.h"

enum { RANDOM, CLOCK, OBJECT, MOTION, ORDER, PLAYER, SIGHT, AI, TRIGGER, GROUP,
       TERRAIN, KINDS };
static const char *const kind_names[KINDS] = {"random", "clock", "object", "motion", "order",
                                              "player", "sight", "ai", "trigger", "group",
                                              "terrain"};
typedef struct {
    int32_t tick, objects, outcome, orders;
    uint64_t sum[KINDS];
} record_t;

static record_t now;
static FILE *dump;

static void put(int kind, const char *name, int index, uint32_t value) {
    now.sum[kind] = (now.sum[kind] ^ value ^ (uint64_t)(uint32_t)index << 32) * 1099511628211ull;
    now.sum[kind] ^= now.sum[kind] >> 29;
    if(dump != NULL)
        fprintf(dump, "%s %s %d %08x\n", kind_names[kind], name, index, (unsigned)value);
}

static void put_float(int kind, const char *name, int index, float value) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof bits);
    put(kind, name, index, bits);
}

#define N(kind, i, s, f) put(kind, #f, i, (uint32_t)(s)->f)
#define F(kind, i, s, f) put_float(kind, #f, i, (s)->f)

static void put_behavior(int i, const ps2_behavior_state_t *s) {
    N(ORDER, i, s, f2C); N(ORDER, i, s, f2D); N(ORDER, i, s, f2E); N(ORDER, i, s, f2F);
    N(ORDER, i, s, f30); N(ORDER, i, s, f31); N(ORDER, i, s, f32); N(ORDER, i, s, f35);
    for(int k = 0; k < 6; ++k)
        put(ORDER, "f44", i, (uint32_t)s->f44[k]);
    for(int k = 0; k < 4; ++k)
        put(ORDER, "f60", i, (uint32_t)s->f60[k]);
    for(int k = 0; k < 3; ++k)
        put_float(ORDER, "f50", i, s->f50[k]);
    N(ORDER, i, s, f68); N(ORDER, i, s, f6A); N(ORDER, i, s, f6C); N(ORDER, i, s, f134);
    N(ORDER, i, s, f138); N(ORDER, i, s, f13C); N(ORDER, i, s, f140); N(ORDER, i, s, f144);
    N(ORDER, i, s, f148); N(ORDER, i, s, f14C);
    F(ORDER, i, s, f154); F(ORDER, i, s, f158);
}

static void put_object(int i, const ps2_object_t *o) {
    const ps2_object_action_list_t *list = o->fCC;
    const ps2_behavior_slot_t *slot = o->fC8;
    put(OBJECT, "id", i, (uint32_t)o->id);
    put(OBJECT, "master", i, o->master != NULL ? (uint32_t)o->master->id : ~0u);
    put(OBJECT, "owner", i, o->owner != NULL ? (uint32_t)o->owner->number : ~0u);
    N(OBJECT, i, o, state); N(OBJECT, i, o, flags); N(OBJECT, i, o, carried_resource);
    F(OBJECT, i, o, hitpoints); F(OBJECT, i, o, construction); F(OBJECT, i, o, carried_amount);
    F(OBJECT, i, o, x); F(OBJECT, i, o, y); F(OBJECT, i, o, z);
    put(OBJECT, "inside", i, o->f1C != NULL ? (uint32_t)o->f1C->id : ~0u);
    N(MOTION, i, o, heading); F(MOTION, i, o, f7C); F(MOTION, i, o, f70); F(MOTION, i, o, f74);
    F(MOTION, i, o, f78); F(MOTION, i, o, f80); F(MOTION, i, o, f84);
    N(MOTION, i, o, f60); N(MOTION, i, o, f62); N(MOTION, i, o, f64);
    F(MOTION, i, o, f9C.x); F(MOTION, i, o, f9C.y); F(MOTION, i, o, fA8.x); F(MOTION, i, o, fA8.y);
    N(ORDER, i, o, f10C); N(ORDER, i, o, f10E); F(ORDER, i, o, f110); F(ORDER, i, o, f114);
    N(ORDER, i, o, f118); N(ORDER, i, o, f119); F(ORDER, i, o, f120); N(ORDER, i, o, f15B);
    F(ORDER, i, o, f15C); F(ORDER, i, o, f160); N(ORDER, i, o, f168); N(ORDER, i, o, f157);
    if(slot != NULL && slot->state != NULL)
        put_behavior(i, slot->state);
    if(list != NULL)
        for(const ps2_action_node_t *n = list->head; n != NULL && n->action != NULL; n = n->next) {
            const ps2_action_state_t *a = n->action;
            N(ORDER, i, a, kind); N(ORDER, i, a, f0C); N(ORDER, i, a, target_id);
            N(ORDER, i, a, secondary_id); N(ORDER, i, a, f2C);
            F(ORDER, i, a, x); F(ORDER, i, a, y); F(ORDER, i, a, z); F(ORDER, i, a, f44);
        }
}

static void put_player(const ps2_live_world_t *w, int p) {
    const ps2_object_player_t *pl = &w->players[p];
    const ps2_ai_player_t *ai = w->ai_players[p];
    N(PLAYER, p, pl, resource_f00); N(PLAYER, p, pl, fBA6); N(PLAYER, p, pl, f1B2E);
    N(PLAYER, p, pl, objects.count);
    for(size_t k = 0; pl->resources != NULL && k < pl->resource_count; ++k)
        put_float(PLAYER, "resource", p * 1000 + (int)k, pl->resources[k]);
    for(int q = 0; q < PS2_SCN_MAX_PLAYERS; ++q) {
        put(PLAYER, "relation", p * 100 + q, (uint32_t)pl->relations[q]);
        put(PLAYER, "diplomacy", p * 100 + q, w->diplomacy[p][q]);
    }
    for(int t = 0; w->native_tech_states[p] != NULL && t < w->native_tech_count; ++t) {
        put(PLAYER, "tech", p * 1000 + t, (uint32_t)w->native_tech_states[p][t].status);
        put_float(PLAYER, "progress", p * 1000 + t, w->native_tech_states[p][t].progress);
    }
    N(SIGHT, p, pl, fog_explored_mask); N(SIGHT, p, pl, fog_visible_mask);
    if(ai != NULL) {
        for(int k = 0; k < 64; ++k)
            put(AI, "goal", p * 1000 + k, (uint32_t)ai->goals[k]);
        for(int k = 0; k < 128; ++k)
            put(AI, "number", p * 1000 + k, (uint32_t)ai->sn[k]);
        for(int k = 0; k < 16; ++k)
            put(AI, "timer", p * 1000 + k, ai->timer_enabled[k] ? ai->timer_trigger_ms[k] : 0);
        N(AI, p, ai, last_rand); N(AI, p, ai, econ_accum_ms);
    }
}

static void observe(const ps2_live_world_t *w) {
    now.objects = 0;
    now.outcome = w->outcome;
    for(int k = 0; k < KINDS; ++k)
        now.sum[k] = 1469598103934665603ull;
    put(RANDOM, "state", 0, ps2_random_get_state());
    N(CLOCK, 0, w, world_time_ms); N(CLOCK, 0, w, sound_view.world_random);
    N(CLOCK, 0, w, registry.ai_active_player); N(CLOCK, 0, w, registry.cursor);
    for(int i = 0; i < w->registry.capacity; ++i)
        if(w->registry.objects[i] != NULL) {
            put_object(i, w->registry.objects[i]);
            ++now.objects;
        }
    for(int p = 0; p < (int)w->registry.player_count; ++p)
        put_player(w, p);
    for(int k = 0; k < 3; ++k)
        put_float(PLAYER, "market", k, w->market_price[k]);
    for(int k = 0; k < w->map_copy.width * w->map_copy.height; ++k)
        put(TERRAIN, "tile", k, w->map_copy.tiles[k].terrain);
    for(size_t k = 0; k < w->visibility_tile_count; ++k)
        put(SIGHT, "tile", (int)k, w->visibility_tiles[k]);
    for(int k = 0; k < 256; ++k)
        put(AI, "event", k, (uint32_t)w->ai_events[k] << 8 | w->ai_signals[k]);
    for(int k = 0; w->trig_enabled != NULL && k < w->session->world->triggers.count; ++k) {
        put(TRIGGER, "enabled", k, w->trig_enabled[k]);
        put(TRIGGER, "start", k, w->trig_start_ms[k]);
    }
    for(const ps2_group_t *g = w->group_sentinel.next; g != &w->group_sentinel; g = g->next) {
        N(GROUP, g->id, g, count); N(GROUP, g->id, g, order); N(GROUP, g->id, g, leader);
        F(GROUP, g->id, g, position[0]); F(GROUP, g->id, g, position[1]);
        for(int k = 0; k < g->count; ++k)
            put(GROUP, "member", g->id, (uint32_t)g->ids[k]);
    }
}

/* The orders come from their own series, so that the game's is only drawn
 * from by the game. */
static uint32_t order_state;
static int draw(int limit) {
    order_state ^= order_state << 13;
    order_state ^= order_state >> 17;
    order_state ^= order_state << 5;
    return (int)(order_state % (uint32_t)limit);
}

static ps2_object_t *any_object(ps2_live_world_t *w) {
    for(int tries = 0; tries < 200; ++tries) {
        ps2_object_t *o = w->registry.objects[draw(w->registry.capacity)];
        if(o != NULL && o->state == 2 && o->master != NULL && o->owner != NULL && o->f1C == NULL &&
           (o->owner->number != 0 || o->master->type >= GENIE_UNIT_CREATABLE ||
            o->master->unit_class == 15))
            return o;
    }
    return NULL;
}

static int near_object(const ps2_object_t *a, float *x, float *y) {
    *x = floorf(a->x) + (float)draw(13) - 6.0f;
    *y = floorf(a->y) + (float)draw(13) - 6.0f;
    return 1;
}

typedef int (*wanted_t)(const ps2_object_t *);
static int is_unit(const ps2_object_t *o) { return o->master->type == GENIE_UNIT_CREATABLE; }
static int is_building(const ps2_object_t *o) { return o->master->type == GENIE_UNIT_BUILDING; }
static int is_monk(const ps2_object_t *o) { return o->master->unit_class == 18; }
static int is_relic_monk(const ps2_object_t *o) { return o->master->unit_class == 0x2B; }
static int is_gate(const ps2_object_t *o) { return o->master->unit_class == 39; }
static int is_center(const ps2_object_t *o) { return o->master->id == 109; }
static int is_villager(const ps2_object_t *o) { return o->master->unit_class == 4; }
static int is_trebuchet(const ps2_object_t *o) {
    return o->master->unit_class == 0x36 || o->master->unit_class == 0x33;
}
static int is_siege(const ps2_object_t *o) { return o->master->unit_class == 13; }
static int is_hurt(const ps2_object_t *o) {
    return is_unit(o) && o->hitpoints < (float)o->master->hitpoints;
}
static int is_broken(const ps2_object_t *o) {
    return is_building(o) && o->hitpoints < (float)o->master->hitpoints;
}
static int is_shelter(const ps2_object_t *o) {
    return is_building(o) && o->master->f01 > 0;
}
static int is_full(const ps2_object_t *o) { return is_building(o) && ps2_func_268530(o) > 0; }
static int is_relic(const ps2_object_t *o) { return o->master->id == 0x11D; }

static ps2_object_t *one_of(ps2_live_world_t *w, int player, wanted_t wanted) {
    const ps2_object_list_t *own = &w->players[player].objects;
    const int from = own->count > 0 ? draw(own->count) : 0;
    for(int k = 0; k < own->count; ++k) {
        ps2_object_t *o = own->items[(from + k) % own->count];
        if(o != NULL && o->state == 2 && o->master != NULL && o->f1C == NULL && wanted(o))
            return o;
    }
    return NULL;
}

static void add_units(ps2_live_world_t *w, ps2_net_order_t *order, wanted_t wanted, int want) {
    for(int tries = 0; tries < want * 3 && order->count < want; ++tries) {
        const ps2_object_t *o = one_of(w, order->player, wanted);
        int known = 0;
        if(o == NULL)
            return;
        for(int k = 0; k < order->count; ++k)
            known |= order->units[k] == o->id;
        if(!known)
            order->units[order->count++] = (int16_t)o->id;
    }
}

/* Any order of a player, most of them possible. */
static void make_order(ps2_live_world_t *w, int player, ps2_net_order_t *order) {
    static const int16_t sites[] = {HOUSE, 12, 87, 68, 50, 72, 72, 117, 79};
    const int other = 3 - player;
    ps2_object_t *target = NULL, *first;
    /* The simple ones more often: they make the rest possible. */
    int kind = draw(3) == 0 ? PS2_NET_GO : 1 + draw(PS2_NET_WORLD_KINDS - 1);
    if(kind == PS2_NET_RESIGN || (kind == PS2_NET_KILL && draw(4) != 0))
        kind = PS2_NET_GO;
    ps2_net_order_init(order, NULL, kind);
    order->player = (uint8_t)player;
    order->x = 2.0f + (float)draw((w->map_copy.width - 4) * 4) / 4.0f;
    order->y = 2.0f + (float)draw((w->map_copy.height - 4) * 4) / 4.0f;
    switch(kind) {
    case PS2_NET_GO:
        if(draw(5) == 0) {
            add_units(w, order, is_monk, 2);
            target = one_of(w, 0, is_relic);
        } else {
            add_units(w, order, is_unit, 1 + draw(20));
            target = draw(2) ? any_object(w) : NULL;
        }
        break;
    case PS2_NET_GARRISON:
        add_units(w, order, draw(3) == 0 ? is_relic_monk : is_unit, 1 + draw(6));
        target = one_of(w, player, is_shelter);
        break;
    case PS2_NET_UNLOAD: case PS2_NET_BACK_TO_WORK:
        order->x = order->y = -1.0f;
        add_units(w, order, is_full, 2);
        break;
    case PS2_NET_UNLOAD_ONE:
        add_units(w, order, is_full, 1);
        if((first = order->count > 0 ? ps2_func_332E60(&w->registry, order->units[0]) : NULL) != NULL)
            target = ps2_func_268590(first, draw(ps2_func_268530(first)));
        order->value = (int16_t)(PS2_LIVE_UNLOAD_ONE + draw(4));
        break;
    case PS2_NET_ATTACK_GROUND: add_units(w, order, is_siege, 3); break;
    case PS2_NET_GUARD: case PS2_NET_FOLLOW:
        add_units(w, order, is_unit, 1 + draw(5));
        target = one_of(w, player, is_unit);
        break;
    case PS2_NET_HEAL:
        add_units(w, order, is_monk, 3);
        target = one_of(w, player, is_hurt);
        break;
    case PS2_NET_CONVERT:
        add_units(w, order, is_monk, 3);
        target = one_of(w, other, is_unit);
        break;
    case PS2_NET_REPAIR:
        add_units(w, order, is_villager, 1 + draw(4));
        target = one_of(w, player, is_broken);
        break;
    case PS2_NET_PATROL:
        add_units(w, order, is_unit, 1 + draw(8));
        order->length = (uint8_t)(1 + draw(PS2_NET_ORDER_POINTS));
        for(int i = 0; i < order->length; ++i)
            for(int k = 0; k < 2; ++k)
                order->points[i][k] = (float)draw(w->map_copy.width) + 0.5f;
        break;
    case PS2_NET_WALLS:
        add_units(w, order, is_villager, 1 + draw(4));
        order->value = (int16_t)(draw(2) ? 72 : 117);
        if((first = one_of(w, player, is_building)) != NULL)
            near_object(first, &order->x, &order->y);
        order->length = 2;
        order->points[0][0] = order->x;
        order->points[0][1] = order->y;
        order->points[1][0] = fmaxf(0.0f, order->x - 4.0f + (float)draw(9));
        order->points[1][1] = fmaxf(0.0f, order->y - 4.0f + (float)draw(9));
        break;
    case PS2_NET_DROP_RELIC: add_units(w, order, is_relic_monk, 2); break;
    case PS2_NET_PACK: add_units(w, order, is_trebuchet, 3); order->value = (int16_t)draw(2); break;
    case PS2_NET_FORMATION:
        add_units(w, order, is_unit, 2 + draw(10));
        order->value = (int16_t[]){2, 4, 7, 8}[draw(4)];
        break;
    case PS2_NET_STANCE:
        add_units(w, order, is_unit, 1 + draw(10));
        order->value = (int16_t)draw(4);
        break;
    case PS2_NET_BUILD: case PS2_NET_WALL:
        add_units(w, order, is_villager, 1 + draw(4));
        if((first = one_of(w, player, is_building)) != NULL)
            near_object(first, &order->x, &order->y);
        order->value = kind == PS2_NET_WALL ? (int16_t)(draw(2) ? 72 : 117) : sites[draw(9)];
        order->x += 0.5f * (float)(order->value == 72 || order->value == 117 || order->value == 79);
        order->y += 0.5f * (float)(order->value == 72 || order->value == 117 || order->value == 79);
        break;
    case PS2_NET_TRAIN: { /* what some building makes */
        const ps2_object_player_t *pl = &w->players[player];
        order->amount = draw(6) == 0 ? -1 : 1 + draw(5);
        for(int tries = 0; tries < 400 && target == NULL; ++tries) {
            const int id = draw((int)pl->master_count);
            const ps2_object_master_t *m = pl->master[id];
            if(m == NULL || m->type < GENIE_UNIT_CREATABLE || m->f42 == 0)
                continue;
            if((target = one_of(w, player, is_building)) != NULL &&
               target->master->id != m->train_location)
                target = NULL;
            order->value = (int16_t)id;
        }
        if(target != NULL)
            order->units[order->count++] = (int16_t)target->id;
        target = NULL;
        break;
    }
    case PS2_NET_RESEARCH: /* one that some building offers */
        order->value = (int16_t)draw(w->native_tech_count);
        for(int t = 0; t < w->native_tech_count && order->count == 0; ++t) {
            const int id = (order->value + t) % w->native_tech_count;
            const uint8_t *place = &w->native_tech_defs[id].bytes[0x36];
            const ps2_object_list_t *own = &w->players[player].objects;
            for(int k = 0; w->native_tech_states[player][id].status == 1 && k < own->count; ++k)
                if(own->items[k] != NULL && own->items[k]->state == 2 && order->count == 0 &&
                   own->items[k]->master->id == place[0] + 256 * place[1]) {
                    order->units[order->count++] = (int16_t)own->items[k]->id;
                    order->value = (int16_t)id;
                }
        }
        break;
    case PS2_NET_GATHER: case PS2_NET_GATHER_OFF: add_units(w, order, is_building, 3); break;
    case PS2_NET_GATE: add_units(w, order, is_gate, 1); break;
    case PS2_NET_BELL: add_units(w, order, is_center, 1); break;
    case PS2_NET_MARKET: order->value = (int16_t)draw(3); order->amount = draw(2); break;
    case PS2_NET_ALLIED_VICTORY: order->value = (int16_t)draw(2); break;
    case PS2_NET_DIPLOMACY:
        order->target = 1 + draw((int)w->registry.player_count - 1);
        order->value = (int16_t[]){3, 3, 1, 0}[draw(4)];
        break;
    case PS2_NET_TRIBUTE:
        order->target = 1 + draw((int)w->registry.player_count - 1);
        order->value = (int16_t)draw(4);
        order->x = 100.0f;
        break;
    default: add_units(w, order, is_unit, 1 + draw(12)); break;
    }
    if(target != NULL)
        order->target = target->id;
}

/* What the orders need and a short game does not have. */
static void furnish(ps2_live_world_t *w) {
    static const int16_t masters[] = {84, 104, 82, 209, 12, 49, 87, 487, 79, MONK, MONK, MONK,
                                      331, 280, 0x11E, ARCHER, ARCHER, SCOUT, MILITIA, RAM};
    const int active = w->active_player;
    for(int p = 1; p <= 2; ++p) {
        const ps2_object_t *center = one_of(w, p, is_center);
        w->active_player = p; /* a site is clear for somebody */
        assert(center != NULL);
        for(int r = 0; r < 4; ++r)
            w->players[p].resources[r] = 20000.0f;
        w->players[p].resources[32] = 150.0f;
        w->players[p].resources[78] = p == 1 ? 0.3f : 0.15f; /* one with guilds */
        for(size_t k = 0; k < sizeof masters / sizeof *masters; ++k) {
            const ps2_object_master_t *m = w->players[p].master[masters[k]];
            int done = 0;
            assert(m != NULL);
            for(int far = 5; far < 30 && !done; ++far)
                for(int side = 0; side < 8 * far && !done; ++side) {
                    const int at = side % (2 * far) - far, edge = side / (2 * far);
                    const float x = floorf(center->x) + (float)(edge == 0 ? at : edge == 1 ? far :
                                                                edge == 2 ? -at : -far);
                    const float y = floorf(center->y) + (float)(edge == 0 ? -far : edge == 1 ? at :
                                                                edge == 2 ? far : -at);
                    if(x < 5.0f || y < 5.0f || x > (float)w->map_copy.width - 5.0f ||
                       y > (float)w->map_copy.height - 5.0f ||
                       ps2_live_world_site_clear(w, m->type == GENIE_UNIT_BUILDING ? masters[k] :
                                                 HOUSE, x, y) != 1)
                        continue;
                    done = ps2_live_world_spawn_unit(w, p, masters[k], x, y, 0.0f, 2) != NULL;
                }
        }
        if((center = one_of(w, p, is_center)) != NULL)
            for(int k = 0; k < 2; ++k)
                (void)ps2_live_world_spawn_unit(w, 0, 0x11D, center->x + 5.0f + (float)k,
                                                center->y + 5.0f, 0.0f, 2);
        if(center != NULL) /* to repair; not one_of, which draws other numbers on each side */
            ((ps2_object_t *)(uintptr_t)center)->hitpoints *= 0.5f;
    }
    w->active_player = active;
}

#endif
