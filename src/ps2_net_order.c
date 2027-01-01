#include "ps2_net_order.h"
#include "ps2_live_world.h"
#include "ps2_ai_script.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* What travels of each kind besides the player and the kind. */
enum { UNITS = 1, TARGET = 2, PLACE = 4, VALUE = 8, AMOUNT = 16, POINTS = 32, TEXT = 64 };

static const uint8_t parts[PS2_NET_KINDS] = {
    [PS2_NET_GO] = UNITS | TARGET | PLACE,
    [PS2_NET_STOP] = UNITS,
    [PS2_NET_GARRISON] = UNITS | TARGET,
    [PS2_NET_UNLOAD] = UNITS | PLACE,
    [PS2_NET_UNLOAD_ONE] = UNITS | TARGET | VALUE,
    [PS2_NET_PATROL] = UNITS | POINTS,
    [PS2_NET_WAYPOINT] = UNITS | PLACE,
    [PS2_NET_ATTACK_GROUND] = UNITS | PLACE,
    [PS2_NET_GUARD] = UNITS | TARGET,
    [PS2_NET_FOLLOW] = UNITS | TARGET,
    [PS2_NET_HEAL] = UNITS | TARGET,
    [PS2_NET_CONVERT] = UNITS | TARGET,
    [PS2_NET_REPAIR] = UNITS | TARGET,
    [PS2_NET_DROP_RELIC] = UNITS,
    [PS2_NET_PACK] = UNITS | VALUE,
    [PS2_NET_FORMATION] = UNITS | VALUE,
    [PS2_NET_STANCE] = UNITS | VALUE,
    [PS2_NET_KILL] = UNITS,
    [PS2_NET_BUILD] = UNITS | PLACE | VALUE,
    [PS2_NET_WALLS] = UNITS | VALUE | POINTS,
    [PS2_NET_TRAIN] = UNITS | VALUE | AMOUNT,
    [PS2_NET_UNQUEUE] = UNITS | VALUE,
    [PS2_NET_RESEARCH] = UNITS | VALUE,
    [PS2_NET_GATHER] = UNITS | TARGET | PLACE,
    [PS2_NET_GATHER_OFF] = UNITS,
    [PS2_NET_GATE] = UNITS,
    [PS2_NET_BELL] = UNITS,
    [PS2_NET_BACK_TO_WORK] = UNITS,
    [PS2_NET_WALL] = PLACE | VALUE,
    [PS2_NET_MARKET] = VALUE | AMOUNT,
    [PS2_NET_ALLIED_VICTORY] = VALUE,
    [PS2_NET_DIPLOMACY] = TARGET | VALUE,
    [PS2_NET_TRIBUTE] = TARGET | VALUE | PLACE,
    [PS2_NET_SIGNAL] = PLACE,
    [PS2_NET_PAUSE] = VALUE,
    [PS2_NET_SPEED] = VALUE,
    [PS2_NET_TURN] = VALUE | AMOUNT,
    [PS2_NET_CHAT] = VALUE | TEXT,
    [PS2_NET_SAVE] = VALUE,
};

static int net_error(const char *message) {
    fprintf(stderr, "ps2 net order: %s\n", message);
    return -1;
}

void ps2_net_order_init(ps2_net_order_t *order, const ps2_live_world_t *w, int kind) {
    memset(order, 0, sizeof *order);
    order->kind = (uint8_t)kind;
    order->target = -1;
    order->x = order->y = -1.0f;
    if(w == NULL)
        return;
    order->player = (uint8_t)w->active_player;
    if(kind > PS2_NET_NONE && kind < PS2_NET_KINDS && (parts[kind] & UNITS)) {
        order->count = (uint8_t)(w->selected_count < PS2_NET_ORDER_UNITS ? w->selected_count
                                                                       : PS2_NET_ORDER_UNITS);
        memcpy(order->units, w->selected_ids, order->count * sizeof *order->units);
    }
}

static uint8_t *put(uint8_t *out, uint32_t value, int bytes) {
    for(int i = 0; i < bytes; ++i)
        *out++ = (uint8_t)(value >> 8 * i);
    return out;
}

static uint32_t get(const uint8_t **in, int bytes) {
    uint32_t value = 0;
    for(int i = 0; i < bytes; ++i)
        value |= (uint32_t)*(*in)++ << 8 * i;
    return value;
}

static size_t length(int kind, int count, int more) {
    const int p = parts[kind];
    return 2u + (p & UNITS ? 1u + 2u * (unsigned)count : 0u) + (p & TARGET ? 2u : 0u) +
           (p & PLACE ? 8u : 0u) + (p & VALUE ? 2u : 0u) + (p & AMOUNT ? 4u : 0u) +
           (p & POINTS ? 1u + 8u * (unsigned)more : 0u) + (p & TEXT ? 1u + (unsigned)more : 0u);
}

static int most(int kind) {
    return parts[kind] & POINTS ? PS2_NET_ORDER_POINTS : parts[kind] & TEXT ? PS2_NET_ORDER_TEXT : 0;
}

static uint8_t *put_float(uint8_t *out, float value) {
    uint32_t bits;
    memcpy(&bits, &value, 4);
    return put(out, bits, 4);
}

static float get_float(const uint8_t **in) {
    const uint32_t bits = get(in, 4);
    float value;
    memcpy(&value, &bits, 4);
    return value;
}

/* Whole letters of one line, as the keyboard gives them. */
static int is_text(const uint8_t *text, int size) {
    for(int i = 0; i < size; ++i)
        if(text[i] < 0x20 || (text[i] >= 0x7F && text[i] <= 0xA0))
            return 0;
    return size > 0;
}

int ps2_net_order_write(const ps2_net_order_t *o, uint8_t *data, size_t size) {
    uint8_t *out = data;
    if(o == NULL || data == NULL || o->kind == PS2_NET_NONE || o->kind >= PS2_NET_KINDS ||
       o->count > PS2_NET_ORDER_UNITS || o->target < INT16_MIN || o->target > INT16_MAX ||
       o->length > most(o->kind) || length(o->kind, o->count, o->length) > size ||
       ((parts[o->kind] & TEXT) && !is_text((const uint8_t *)o->text, o->length)))
        return net_error("it cannot be written");
    out = put(out, o->player, 1);
    out = put(out, o->kind, 1);
    if(parts[o->kind] & UNITS) {
        out = put(out, o->count, 1);
        for(int i = 0; i < o->count; ++i)
            out = put(out, (uint16_t)o->units[i], 2);
    }
    if(parts[o->kind] & TARGET)
        out = put(out, (uint32_t)o->target, 2);
    if(parts[o->kind] & PLACE) {
        out = put_float(out, o->x);
        out = put_float(out, o->y);
    }
    if(parts[o->kind] & VALUE)
        out = put(out, (uint16_t)o->value, 2);
    if(parts[o->kind] & AMOUNT)
        out = put(out, (uint32_t)o->amount, 4);
    if(parts[o->kind] & (POINTS | TEXT))
        out = put(out, o->length, 1);
    for(int i = 0; (parts[o->kind] & POINTS) && i < o->length; ++i)
        out = put_float(put_float(out, o->points[i][0]), o->points[i][1]);
    if(parts[o->kind] & TEXT) {
        memcpy(out, o->text, o->length);
        out += o->length;
    }
    return (int)(out - data);
}

int ps2_net_order_read(ps2_net_order_t *o, const uint8_t *data, size_t size) {
    const uint8_t *in = data;
    if(o == NULL || data == NULL || size < 2 || data[1] == PS2_NET_NONE || data[1] >= PS2_NET_KINDS)
        return -1;
    ps2_net_order_init(o, NULL, data[1]);
    o->player = data[0];
    in += 2;
    if(parts[o->kind] & UNITS) {
        if(size < 3 || data[2] > PS2_NET_ORDER_UNITS)
            return -1;
        o->count = data[2];
    }
    if(length(o->kind, o->count, 0) > size)
        return -1;
    if(parts[o->kind] & UNITS) {
        ++in;
        for(int i = 0; i < o->count; ++i)
            o->units[i] = (int16_t)get(&in, 2);
    }
    if(parts[o->kind] & TARGET)
        o->target = (int16_t)get(&in, 2);
    if(parts[o->kind] & PLACE) {
        o->x = get_float(&in);
        o->y = get_float(&in);
        if(!isfinite(o->x) || !isfinite(o->y))
            return -1;
    }
    if(parts[o->kind] & VALUE)
        o->value = (int16_t)get(&in, 2);
    if(parts[o->kind] & AMOUNT)
        o->amount = (int32_t)get(&in, 4);
    if(parts[o->kind] & (POINTS | TEXT)) {
        if(*in > most(o->kind) || length(o->kind, o->count, *in) > size)
            return -1;
        o->length = *in++;
    }
    for(int i = 0; (parts[o->kind] & POINTS) && i < o->length; ++i) {
        o->points[i][0] = get_float(&in);
        o->points[i][1] = get_float(&in);
        if(!isfinite(o->points[i][0]) || !isfinite(o->points[i][1]))
            return -1;
    }
    if(parts[o->kind] & TEXT) {
        if(!is_text(in, o->length))
            return -1;
        memcpy(o->text, in, o->length);
        o->text[o->length] = '\0';
        in += o->length;
    }
    return (int)(in - data);
}

static int inside(const ps2_live_world_t *w, float x, float y) {
    return x >= 0.0f && y >= 0.0f && x < (float)w->map_copy.width && y < (float)w->map_copy.height;
}

/* The building of a button, if it still stands and is the player's. */
static ps2_object_t *own_building(ps2_live_world_t *w, const ps2_net_order_t *o) {
    ps2_object_t *b = o->count > 0 ? ps2_func_332E60(&w->registry, o->units[0]) : NULL;
    return b != NULL && b->state == 2 && b->master != NULL && b->owner != NULL &&
           b->owner->number == o->player && b->master->type == GENIE_UNIT_BUILDING ? b : NULL;
}

static int research(ps2_live_world_t *w, const ps2_net_order_t *o) {
    ps2_object_t *b = own_building(w, o);
    if(b == NULL || b->f12C == NULL || o->value < 0 || o->value >= w->native_tech_count)
        return 0;
    return ps2_live_world_research_tech_for(w, o->player, b, o->value);
}

static int train(ps2_live_world_t *w, const ps2_net_order_t *o, int *detail) {
    const ps2_object_player_t *pl = &w->players[o->player];
    ps2_object_t *b = own_building(w, o);
    const ps2_object_master_t *m;
    if(b == NULL || o->value < 0 || (size_t)o->value >= pl->master_count ||
       (m = pl->master[o->value]) == NULL || m->type < GENIE_UNIT_CREATABLE ||
       m->train_location != b->master->id ||
       o->amount == 0 || o->amount < -15 || o->amount > 15)
        return 0;
    return ps2_live_world_train_units(w, b, o->value, o->amount, detail);
}

static int unqueue(ps2_live_world_t *w, const ps2_net_order_t *o) {
    ps2_object_t *b = own_building(w, o);
    if(b == NULL || o->value < -1 || o->value > 39)
        return 0;
    return o->value < 0 ? ps2_live_world_stop_building(w, b) :
        ps2_live_world_unqueue(w, b, o->value);
}

/* A person cannot ask for more: the screen looks at the same before. The other
 * console may not have looked. */
static int may_build(const ps2_live_world_t *w, const ps2_net_order_t *o,
                     const ps2_object_master_t *m, int *detail) {
    if(w->session->people == 0)
        return 1;
    for(int i = 0; i < o->count; ++i) {
        const ps2_object_t *u = ps2_func_332E60(&w->registry, o->units[i]);
        if(u != NULL && u->master != NULL && u->owner == &w->players[o->player] && u->state == 2 &&
           (m->train_location == 13 ? u->master->unit_class == 0x15 :
            u->master->unit_class == 4 || u->master->id == 83 || u->master->id == 293))
        {
            /* What the screen would have said, had it been so two turns before. */
            const int refusal = ps2_live_world_build_refusal(w, o->value);
            if(refusal > 0)
                *detail = refusal;
            return refusal == 0;
        }
    }
    return 0;
}

static int build(ps2_live_world_t *w, const ps2_net_order_t *o, int *detail) {
    const ps2_object_player_t *pl = &w->players[o->player];
    const ps2_object_master_t *m;
    int id;
    if(!inside(w, o->x, o->y) || o->value < 0 || (size_t)o->value >= pl->master_count ||
       (m = pl->master[o->value]) == NULL || m->type != GENIE_UNIT_BUILDING ||
       !(m->size_x > 0.0f) || !(m->size_y > 0.0f) || m->terrain_effect_id < 0 ||
       (size_t)m->terrain_effect_id >= GENIE_TERRAIN_TABLE_COUNT)
        return 0;
    if(!may_build(w, o, m, detail))
        return 0;
    if(o->kind == PS2_NET_WALL) /* walls and gates */
        return m->f42 == 0 || (m->unit_class != 27 && m->unit_class != 39) ? 0 :
            ps2_live_world_place_wall(w, o->player, o->value, o->x, o->y);
    id = ps2_live_world_place_building(w, o->value, o->x, o->y);
    if(id == -2) /* something is there */
        *detail = 3094;
    return id == -2 ? 0 : id;
}

static int walls(ps2_live_world_t *w, const ps2_net_order_t *o, int *detail) {
    const ps2_object_player_t *pl = &w->players[o->player];
    const ps2_object_master_t *m;
    if(o->length != 2 || !inside(w, o->points[0][0], o->points[0][1]) ||
       !inside(w, o->points[1][0], o->points[1][1]) || o->value < 0 ||
       (size_t)o->value >= pl->master_count || (m = pl->master[o->value]) == NULL ||
       m->type != GENIE_UNIT_BUILDING || m->unit_class != 27 || m->f42 == 0 ||
       !may_build(w, o, m, detail))
        return 0;
    return ps2_live_world_build_walls(w, o->value, (int)o->points[0][0], (int)o->points[0][1],
                                      (int)o->points[1][0], (int)o->points[1][1]);
}

static int patrol(ps2_live_world_t *w, const ps2_net_order_t *o) {
    if(o->length < 1)
        return 0;
    for(int i = 0; i < o->length; ++i)
        if(!inside(w, o->points[i][0], o->points[i][1]))
            return 0;
    return ps2_live_world_patrol_points(w, (const float (*)[2])o->points, o->length);
}

static int flare(ps2_live_world_t *w, const ps2_net_order_t *o) {
    uint8_t recipients[PS2_SCN_MAX_PLAYERS] = {0};
    if(!inside(w, o->x, o->y))
        return 0;
    recipients[o->player] = 1; /* as ps2_live_world_send_signal */
    return ps2_live_world_receive_signal(w, o->player, recipients, o->x, o->y, -1, 0);
}

/* Those that name their player, and tell the one at the screen about others. */
static int run_player(ps2_live_world_t *w, const ps2_net_order_t *o) {
    const int other = o->target >= 1 && o->target < (int32_t)w->registry.player_count &&
                      o->target != o->player;
    switch(o->kind) {
    case PS2_NET_SPY: return ps2_live_world_spy(w, o->player);
    case PS2_NET_ALLIED_VICTORY:
        return ps2_live_world_set_allied_victory(w, o->player, o->value != 0);
    case PS2_NET_DIPLOMACY:
        return !other || (o->value != 0 && o->value != 1 && o->value != 3) ? 0 :
            ps2_live_world_set_stance(w, o->player, (int)o->target, o->value);
    case PS2_NET_TRIBUTE: /* 2CE8A0; nobody without a market has the button */
        return !other || o->value < 0 || o->value > 3 || !(o->x > 0.0f) ||
               !ps2_live_world_has_market(w, o->player) ? 0 :
            ps2_live_world_tribute(w, o->player, (int)o->target, o->value, o->x,
                                   w->players[o->player].resources[46]);
    case PS2_NET_SIGNAL: return flare(w, o);
    case PS2_NET_RESIGN: ps2_live_world_set_player_status(w, o->player, 2); return 1; /* 18C610 */
    default: return -2;
    }
}

static int run_selected(ps2_live_world_t *w, const ps2_net_order_t *o, int *detail) {
    ps2_object_t *target = o->target >= 0 ? ps2_func_332E60(&w->registry, o->target) : NULL, *b;
    switch(o->kind) {
    case PS2_NET_GO:
        return inside(w, o->x, o->y) ? ps2_live_world_order(w, target, o->x, o->y) : 0;
    case PS2_NET_STOP: return ps2_live_world_stop_selected(w);
    case PS2_NET_GARRISON: return ps2_live_world_garrison(w, target);
    case PS2_NET_UNLOAD: return ps2_live_world_unload_selected(w, o->x, o->y);
    case PS2_NET_UNLOAD_ONE:
        b = o->count > 0 ? ps2_func_332E60(&w->registry, o->units[0]) : NULL;
        return b == NULL || target == NULL || target->f1C != b || b->state != 2 ||
               o->value < PS2_LIVE_UNLOAD_ONE || o->value > PS2_LIVE_UNLOAD_OTHER_KINDS ? 0 :
            ps2_live_world_unload_like(w, b, target, o->value);
    case PS2_NET_PATROL: return patrol(w, o);
    case PS2_NET_WAYPOINT:
        return !inside(w, o->x, o->y) ? 0 : ps2_live_world_waypoint_selected(w, o->x, o->y);
    case PS2_NET_ATTACK_GROUND:
        return inside(w, o->x, o->y) ? ps2_live_world_attack_ground(w, o->x, o->y) : 0;
    case PS2_NET_GUARD: return target == NULL ? 0 : ps2_live_world_guard_selected(w, target);
    case PS2_NET_FOLLOW: return target == NULL ? 0 : ps2_live_world_follow_selected(w, target);
    case PS2_NET_HEAL: return ps2_live_world_heal_selected(w, target);
    case PS2_NET_CONVERT: return ps2_live_world_convert_selected(w, target);
    case PS2_NET_REPAIR: return ps2_live_world_repair_selected(w, target);
    case PS2_NET_DROP_RELIC: return ps2_live_world_drop_relic(w);
    case PS2_NET_PACK: return ps2_live_world_pack_selected(w, o->value != 0);
    case PS2_NET_FORMATION:
        return o->value != 2 && o->value != 4 && o->value != 7 && o->value != 8 ? 0 :
            ps2_live_world_formation_selected(w, o->value);
    case PS2_NET_STANCE:
        return o->value < 0 || o->value > 3 ? 0 : ps2_live_world_stance_selected(w, o->value);
    case PS2_NET_KILL: return ps2_live_world_kill_selected(w);
    case PS2_NET_BUILD: case PS2_NET_WALL: return build(w, o, detail);
    case PS2_NET_WALLS: return walls(w, o, detail);
    case PS2_NET_TRAIN: return train(w, o, detail);
    case PS2_NET_UNQUEUE: return unqueue(w, o);
    case PS2_NET_RESEARCH: return research(w, o);
    case PS2_NET_GATHER:
        return inside(w, o->x, o->y) ? ps2_live_world_gather_selected(w, target, o->x, o->y) : 0;
    case PS2_NET_GATHER_OFF: return ps2_live_world_gather_off(w);
    case PS2_NET_GATE:
        return (b = own_building(w, o)) == NULL || b->master->unit_class != 39 ? 0 :
            ps2_live_world_toggle_gate(w, b);
    case PS2_NET_BELL: return ps2_live_world_ring_bell(w, detail);
    case PS2_NET_BACK_TO_WORK: return ps2_live_world_back_to_work(w);
    case PS2_NET_MARKET:
        return o->value < 0 || o->value > 2 || /* nor these buttons */
               (w->session->people != 0 && !ps2_live_world_has_market(w, o->player)) ? 0 :
            ps2_live_world_market_trade(w, o->player, o->value, o->amount != 0);
    default: return net_error("unknown kind");
    }
}

static int run(ps2_live_world_t *w, const ps2_net_order_t *o, int *detail, int of_partner) {
    int16_t selected[PS2_LIVE_MAX_SELECTION];
    int count, active, sound, result, unheard, foreign;
    float last_x, last_y;
    uint32_t events;
    uint8_t has_last;
    if(w == NULL || o == NULL || o->player < 1 || o->player >= w->registry.player_count ||
       o->kind == PS2_NET_NONE || o->kind >= PS2_NET_WORLD_KINDS)
        return net_error("it cannot be carried out");
    if(detail == NULL)
        detail = &unheard;
    *detail = 0;
    if(w->session->people != 0 && w->players[o->player].fBA6 == 2) /* nobody orders after losing */
        return 0;
    if((result = run_player(w, o)) != -2)
        return result;
    /* What is selected now, as in a game of one: nothing to put back. */
    foreign = o->player != w->active_player || of_partner;
    if(!foreign &&
       ((parts[o->kind] & UNITS) == 0 ||
        (o->count == w->selected_count &&
         memcmp(o->units, w->selected_ids, o->count * sizeof *o->units) == 0)))
        return run_selected(w, o, detail);
    count = w->selected_count;
    memcpy(selected, w->selected_ids, sizeof selected);
    active = w->active_player;
    sound = w->sound_master;
    last_x = w->last_order_x;
    last_y = w->last_order_y;
    has_last = w->has_last_order;
    events = w->audio_events;
    w->selected_count = o->count;
    memcpy(w->selected_ids, o->units, o->count * sizeof *o->units);
    w->active_player = o->player;
    if(foreign) {
        w->sound_master = 0;
        w->order_quiet = 1;
    }
    result = run_selected(w, o, detail);
    w->active_player = active;
    w->selected_count = 0;
    for(int i = 0; i < count; ++i) { /* but not who died or went in */
        const ps2_object_t *u = ps2_func_332E60(&w->registry, selected[i]);
        if(u != NULL && u->state < 3 && u->f1C == NULL)
            w->selected_ids[w->selected_count++] = selected[i];
    }
    if(foreign) {
        w->sound_master = sound;
        w->order_quiet = 0;
        w->last_order_x = last_x;
        w->last_order_y = last_y;
        w->has_last_order = has_last;
        w->audio_events = events;
    }
    return result;
}

int ps2_net_order_run(ps2_live_world_t *w, const ps2_net_order_t *o, int *detail) {
    return run(w, o, detail, 0);
}

int ps2_net_order_run_partner(ps2_live_world_t *w, const ps2_net_order_t *o, int *detail) {
    return run(w, o, detail, 1);
}

/* 2902A0: a bit for who said it, until the script takes notice (acknowledge-taunt). */
void ps2_net_order_heard(ps2_live_world_t *w, int from, unsigned players, const char *text) {
    const long number = strtol(text, NULL, 10);
    if(w->session == NULL || w->session->rules < PS2_RULES_HEARD || number < 1 || number > 256 ||
       from < 1 || from > 8)
        return;
    for(int p = 1; p < (int)w->registry.player_count && p <= 8; ++p)
        if((players >> p & 1u) != 0 && w->ai_players[p] != NULL && w->ai_players[p]->script != NULL)
            w->ai_players[p]->script->state.taunt[number - 1] |= (uint8_t)(1u << (from - 1));
}
