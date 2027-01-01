#ifdef __clang__
#pragma STDC FP_CONTRACT OFF
#endif
#include "ps2_ai_notice.h"

#include "ps2_ai.h"
#include "ps2_live_world.h"
#include "ps2_math.h"
#include "ps2_object.h"
#include "ps2_tribe.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

enum { EXIT_BLOCKED = 0x68, SITE_TAKEN = 0x88, CANNOT_UNLOAD = 0x207 };
enum { DOCK = 0x2D, BEACH = 2, ORDER_WALK = 0x2C6 };
enum { VILLAGERS, SOLDIERS, WARSHIPS };

static int notice_error(const char *what) {
    fprintf(stderr, "ps2 ai notice: %s\n", what);
    return -1;
}

int ps2_ai_notice_hear(ps2_live_world_t *w, int player, int event, int object) {
    ps2_ai_notices_t *all = &w->ai_notices;
    if(event != EXIT_BLOCKED && event != SITE_TAKEN && event != CANNOT_UNLOAD)
        return 0;
    if(w->session->rules < PS2_RULES_HEIGHTS || player < 0 || player >= PS2_AI_NOTICE_PLAYERS)
        return 1;
    /* A blocked exit is told in every step. */
    for(int32_t i = 0; i < all->count; ++i)
        if(all->waiting[i].event == event && all->waiting[i].object == object &&
           all->waiting[i].player == player)
            return 1;
    if(all->count >= PS2_AI_NOTICES)
        return notice_error("too many notices in one step");
    all->waiting[all->count++] = (ps2_ai_notice_t){(int16_t)event, (int16_t)object,
                                                   (int16_t)player};
    return 1;
}

/* 2B0D70: the lists +B4, +D4 and +104 of the tactical part. */
static int listed(const ps2_object_t *o, int list) {
    const int c = o->master->unit_class;
    if(list == VILLAGERS)
        return c == 4;
    if(list == WARSHIPS)
        return c == 0x16 || c == 0x35;
    return c == 0 || c == 6 || (c >= 0x17 && c <= 0x1A) || c == 0x23 || c == 0x24 || c == 0x1C ||
           c == 0x12 || c == 0xC || c == 0xD || c == 0x32 || c == 0x33 ||
           (c >= 0x36 && c <= 0x39) || (c >= 0x2B && c <= 0x2F);
}

/* 2C2840: who does nothing next to the object steps away from it. */
static int push_away(ps2_live_world_t *w, int player, const ps2_object_t *from, int list,
                     float reach, float far) {
    const ps2_object_list_t *own = &w->players[player].objects;
    const float edge_x = (float)w->map_copy.width - 0.5f, edge_y = (float)w->map_copy.height - 0.5f;
    for(int16_t i = 0; i < own->count; ++i) {
        ps2_object_t *o = own->items[i];
        const ps2_behavior_slot_t *slot;
        float distance, dx, dy, square, x, y;
        if(o == NULL || o->master == NULL || o == from || !listed(o, list) || o->state != 2 ||
           o->f1C != NULL || (slot = o->fC8) == NULL || slot->state == NULL ||
           ps2_func_1471A0(slot->state) != -1)
            continue;
        if(ps2_func_2690D0(from, o, &distance) < 0)
            return -1;
        if(!(distance <= reach))
            continue;
        dx = o->x - from->x;
        dy = o->y - from->y;
        square = dy * dy + dx * dx;
        if(!(square >= 1.0e-7f))
            continue;
        square = 1.0f / sqrtf(square);
        x = fminf(fmaxf(o->x + far * (dx * square), 0.5f), edge_x);
        y = fminf(fmaxf(o->y + far * (dy * square), 0.5f), edge_y);
        if(ps2_group_leave(&w->group_view, o) < 0 ||
           ps2_func_13A280(o, NULL, -1, x, y, o->z, &w->action_queue_view) < 0)
            return -1;
        ps2_func_147180(slot->state, ORDER_WALK);
    }
    return 1;
}

/* 2C29E0: those in front of a building let the new unit out. */
static int clear_exit(ps2_live_world_t *w, int player, const ps2_object_t *building) {
    if(w->world_time_ms - w->ai_notices.exit_ms[player] < 3000u)
        return 1;
    w->ai_notices.exit_ms[player] = w->world_time_ms;
    if(building == NULL)
        return 1;
    return building->master->id == DOCK ? push_away(w, player, building, WARSHIPS, 3.0f, 8.0f)
                                        : push_away(w, player, building, SOLDIERS, 3.0f, 4.0f);
}

/* 2C2AA0: a transport on the beach tries again, and those ashore make room. */
static int clear_beach(ps2_live_world_t *w, int player, ps2_object_t *ship) {
    int ground;
    if(w->world_time_ms - w->ai_notices.beach_ms[player] < 3000u)
        return 1;
    w->ai_notices.beach_ms[player] = w->world_time_ms;
    if(ship == NULL)
        return 1;
    ground = ps2_func_1CF350(&w->terrain_map_view, ps2_func_123350(ship->x),
                             ps2_func_123350(ship->y));
    if(ground != BEACH)
        return ground < 0 ? -1 : 1;
    if(ps2_live_world_unload_effect(w, ship, ship->x, ship->y) < 0 ||
       push_away(w, player, ship, SOLDIERS, 2.0f, 5.0f) < 0)
        return -1;
    return push_away(w, player, ship, VILLAGERS, 2.0f, 5.0f);
}

/* 2B66B0: the site that somebody else took is given up. */
static int drop_site(ps2_live_world_t *w, int player, const ps2_object_t *builder) {
    const ps2_behavior_slot_t *slot;
    ps2_object_t *site;
    if(builder == NULL || builder->owner == NULL || builder->owner->number != player ||
       (slot = builder->fC8) == NULL || slot->state == NULL)
        return 1;
    site = ps2_func_332E60(&w->registry, ps2_func_1471C0(slot->state));
    if(site == NULL || site->master == NULL || site->owner == NULL ||
       site->owner->number != player || site->state >= 3)
        return 1; /* 19C590 6A: nobody deletes what is not theirs */
    return ps2_live_world_destroy_object(w, site);
}

int ps2_ai_notice_step(ps2_live_world_t *w, ps2_ai_player_t *ai) {
    ps2_ai_notices_t *all = &w->ai_notices;
    const int player = ai->player_index;
    int32_t kept = 0;
    int result = 1;
    for(int32_t i = 0; i < all->count; ++i) {
        const ps2_ai_notice_t now = all->waiting[i];
        ps2_object_t *o;
        int done = 1;
        if(now.player != player) {
            all->waiting[kept++] = now;
            continue;
        }
        o = ps2_func_332E60(&w->registry, now.object);
        if(o != NULL && o->master == NULL)
            o = NULL;
        switch(now.event) {
        case EXIT_BLOCKED: done = clear_exit(w, player, o); break;
        case CANNOT_UNLOAD: done = clear_beach(w, player, o); break;
        case SITE_TAKEN: done = drop_site(w, player, o); break;
        default: done = notice_error("unknown notice"); break;
        }
        if(done < 0)
            result = -1;
    }
    all->count = kept;
    return result;
}
