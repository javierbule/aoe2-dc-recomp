#ifdef __clang__
#pragma STDC FP_CONTRACT OFF
#endif
#include "ps2_ai_site.h"
#include "ps2_ai_script.h"
#include "ps2_ai_transport.h"
#include "ps2_ai_units.h"
#include "ps2_live_world.h"
#include "ps2_math.h"
#include "ps2_object.h"
#include "ps2_random.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The original gives points to every tile around the town, more or less by
 * what stands near, and builds where the footprint adds up to most. It spreads
 * the work over several turns, two milliseconds in each (331270). Here a
 * step is a number of tiles, the same on every machine, and only the tiles
 * that can be chosen count. Games from before PS2_RULES_SPREAD do it at once. */

/* 29D8D0: kinds of building. */
enum {
    MINING_CAMP = 1, MILL = 2, TOWER = 3, WALL = 4, OTHER = 5, WONDER = 6, DOCK = 7, FARM = 8,
    TOWN_CENTRE = 9, HOUSE = 10, LUMBER_CAMP = 11, OUTPOST = 12
};
enum { WOOD = 1, STONE = 2, GOLD = 3 };
/* Strategic numbers. */
enum { TOWN_MIN = 0x49, TOWN_MAX = 0x4A, CAMP_MAX = 0x56, MILL_MAX = 0x57 };
enum { BLOCKED = 0xFF, MARGIN = 5 };

typedef struct { int x0, y0, x1, y1; } area_t; /* both ends inside */

typedef struct {
    ps2_live_world_t *w;
    ps2_ai_player_t *ai;
    int kind, width, height;
    area_t window;
    uint8_t *points;           /* of the window, by rows */
    int stride;
} plan_t;

static int site_error(const char *what) {
    fprintf(stderr, "ps2 ai site: %s\n", what);
    return -1;
}

int ps2_ai_site_create(ps2_ai_player_t *ai) {
    ai->sites = calloc(1, sizeof *ai->sites);
    return ai->sites != NULL;
}

void ps2_ai_site_release(ps2_ai_player_t *ai) {
    free(ai->sites);
    ai->sites = NULL;
}

static int kind_of(int id) {
    switch(id) {
    case 0x6D: return TOWN_CENTRE;
    case 0x32: return FARM;
    case 0x2D: return DOCK;
    case 0x114: return WONDER;
    case 0x46: return HOUSE;
    case 0x248: return MINING_CAMP;
    case 0x232: return LUMBER_CAMP;
    case 0x44: return MILL;
    case 0x9B: case 0x75: case 0x48: return WALL;
    case 0xEC: case 0xEB: case 0xEA: case 0x4F: return TOWER;
    case 0x256: return OUTPOST;
    default: return OTHER;
    }
}

/* What is left to do, in the order of 29B680 and then 298900. */
enum { RESOURCES, GROUND, FIGHTS, OWN, OTHERS, WALLS, WORTH, PICK };

struct ps2_ai_search {
    plan_t p;
    int16_t id;
    int phase, next;           /* the next kind of resource or column */
    int cx, cy, least, most, mine, forward;
    area_t among;              /* the tiles compared, by columns */
    uint16_t *value;
};

/* ---- the points ---- */

static int whole(float v) {
    return ps2_func_123350(v);
}

static uint8_t *point(const plan_t *p, int x, int y) {
    return p->points + (y - p->window.y0) * p->stride + (x - p->window.x0);
}

static int clip(const plan_t *p, area_t *a) {
    if(a->x0 < p->window.x0) a->x0 = p->window.x0;
    if(a->y0 < p->window.y0) a->y0 = p->window.y0;
    if(a->x1 > p->window.x1) a->x1 = p->window.x1;
    if(a->y1 > p->window.y1) a->y1 = p->window.y1;
    return a->x0 <= a->x1 && a->y0 <= a->y1;
}

static area_t grown(area_t a, int by) {
    return (area_t){a.x0 - by, a.y0 - by, a.x1 + by, a.y1 + by};
}

/* 1C1C70 and 1C1E40: up to FE and down to 0; what is blocked stays blocked. */
static void add(const plan_t *p, area_t a, int value) {
    if(!clip(p, &a))
        return;
    for(int y = a.y0; y <= a.y1; ++y) {
        uint8_t *at = point(p, a.x0, y);
        for(int x = a.x0; x <= a.x1; ++x, ++at)
            if(*at != BLOCKED) {
                const int sum = *at + value;
                *at = (uint8_t)(sum < 0 ? 0 : sum < BLOCKED ? sum : BLOCKED - 1);
            }
    }
}

static void block(const plan_t *p, area_t a) {
    if(clip(p, &a))
        for(int y = a.y0; y <= a.y1; ++y)
            memset(point(p, a.x0, y), BLOCKED, (size_t)(a.x1 - a.x0 + 1));
}

/* 1C1AF0 does nothing when a corner is outside the map. */
static void block_inside(const plan_t *p, area_t a) {
    if(a.x0 >= 0 && a.y0 >= 0 && a.x1 >= 0 && a.y1 >= 0 && a.x0 < p->width &&
       a.x1 < p->width && a.y0 < p->height && a.y1 < p->height)
        block(p, a);
}

static void start_points(const plan_t *p) {
    const area_t *a = &p->window;
    memset(p->points, p->kind == TOWER || p->kind == OUTPOST ? 100 : 60,
           (size_t)p->stride * (size_t)(a->y1 - a->y0 + 1));
    if(p->kind != TOWER && p->kind != WALL && p->kind != OUTPOST)
        return;
    for(int y = a->y0; y <= a->y1; ++y)
        for(int x = a->x0; x <= a->x1; ++x)
            if(x < 5 || y < 5 || x > p->width - 5 || y > p->height - 5)
                add(p, (area_t){x, y, x, y}, -60);
}

/* Which list of resources a class is in, or -1. */
static int resource_of(const ps2_object_t *o) {
    switch(o->master->unit_class) {
    case 15: return WOOD;
    case 8: return STONE;
    case 32: return GOLD;
    case 7: case 9: case 10: case 58: return 0;
    case 33: return o->master->id == 0x7E ? -1 : 0;
    default: return -1;
    }
}

static void count_resource(const plan_t *p, const ps2_object_t *o, int resource, int mine,
                           int has_mill) {
    const float half = o->master->size_y;
    const int unit_class = o->master->unit_class;
    area_t a = {whole(o->x - o->master->size_x - 0.5f), whole(o->y - half - 0.5f),
                whole(o->x + half + 0.5f), whole(o->y + half + 0.5f)};
    const int x = whole(o->x), y = whole(o->y);
    block(p, (area_t){x, y, x, y});
    switch(p->kind) {
    case MINING_CAMP:
        if(resource == WOOD)
            add(p, grown(a, 1), -0x80);
        else if(unit_class == 7)
            add(p, grown(a, 5), -0x80);
        else if(resource != 0) {
            const int times = mine == resource ? 2 : 1;
            add(p, grown(a, 1), times << 3);
            add(p, grown(a, 4), times << 2);
            add(p, grown(a, 9), times << 1);
        }
        return;
    case MILL:
        if(resource == WOOD)
            add(p, grown(a, 1), -5);
        else if(unit_class == 7) {
            add(p, grown(a, 1), 15);
            add(p, grown(a, 3), 15);
        } else if(unit_class == 33) {
            if(o->master->id != 0x59)
                add(p, grown(a, 3), 15);
        } else if(unit_class == 9 || unit_class == 10) {
            if(has_mill)
                add(p, grown(a, 5), 5);
        } else if(resource != 0)
            add(p, grown(a, 3), -0x80);
        return;
    case LUMBER_CAMP:
        if(resource == WOOD) {
            add(p, grown(a, 1), 12);
            add(p, grown(a, 4), 4);
            add(p, grown(a, 9), 1);
        } else if(unit_class == 7)
            add(p, grown(a, 5), -0x80);
        else if(resource != 0)
            add(p, grown(a, 3), -0x80);
        return;
    default:
        add(p, resource == WOOD ? a : grown(a, 2), -5);
    }
}

/* One kind of resource. Gives how many objects it looked at. */
static int count_resources(const plan_t *p, int resource, int mine) {
    const ps2_object_player_t *own = &p->w->players[p->ai->player_index];
    const ps2_object_list_t *lists[2] = {&p->w->players[0].objects,
                                         &p->w->players[0].flag1_objects};
    const area_t reach = grown(p->window, 12);
    int has_mill = 0;
    for(int16_t i = 0; i < own->objects.count && !has_mill; ++i) {
        const ps2_object_t *o = own->objects.items[i];
        has_mill = o != NULL && o->master != NULL && o->state == 2 && o->master->id == 0x44;
    }
    if(resource == WOOD && p->kind != MILL && p->kind != MINING_CAMP && p->kind != LUMBER_CAMP &&
       p->kind != TOWN_CENTRE)
        return 0;
    for(int k = 0; k < 2; ++k)
        for(int16_t i = 0; i < lists[k]->count; ++i) {
            const ps2_object_t *o = lists[k]->items[i];
            if(o == NULL || o->master == NULL || resource_of(o) != resource || o->state > 3 ||
               o->carried_amount <= 0.0f || o->x < (float)reach.x0 ||
               o->x > (float)(reach.x1 + 1) || o->y < (float)reach.y0 ||
               o->y > (float)(reach.y1 + 1) || !ps2_ai_units_knows(p->w, p->ai->player_index, o))
                continue;
            count_resource(p, o, resource, mine, has_mill);
        }
    return lists[0]->count + lists[1]->count;
}

static int count_ground(const plan_t *p, area_t a) {
    const ps2_obstruction_grid_t *grid = &p->w->obs_grid;
    if(!clip(p, &a))
        return 1;
    if(grid->tiles == NULL || grid->width != p->width || grid->height != p->height)
        return site_error("the map of what is taken is missing");
    for(int x = a.x0; x <= a.x1; ++x)
        for(int y = a.y0; y <= a.y1; ++y) {
            const ps2_scn_tile_t *tile = &p->w->map_copy.tiles[y * p->width + x];
            if((grid->tiles[y * p->width + x] & 0x4003u) != 0)
                *point(p, x, y) = BLOCKED;
            if(p->kind != MILL && p->kind != TOWER && p->kind != DOCK &&
               (tile->terrain == 1 || tile->terrain == 22 || tile->terrain == 23)) {
                *point(p, x, y) = BLOCKED;
                add(p, (area_t){x - 3, y - 3, x + 3, y + 3}, -10);
            }
            if(p->kind == TOWER)
                add(p, (area_t){x, y, x, y}, tile->elevation);
        }
    return 1;
}

static void count_fights(const plan_t *p) {
    for(int i = 0; i < PS2_AI_FIGHTS; ++i) {
        const ps2_ai_fight_t *f = &p->ai->sites->fight[i];
        const area_t a = {f->x0 - 4, f->y0 - 4, f->x1 + 4, f->y1 + 4};
        if(!f->used || f->against != p->ai->player_index)
            continue;
        if(p->kind == TOWER || p->kind == WALL)
            add(p, a, 1);
        else if(p->w->world_time_ms - f->when < 300000u)
            add(p, a, -16);
    }
}

static area_t footprint(const ps2_object_t *o) { /* 2A02C0 */
    const int half = whole(o->master->size_x), x = whole(o->x), y = whole(o->y);
    const int last = o->master->size_x == (float)half ? half - 1 : half;
    return (area_t){x - half, y - half, x + last, y + last};
}

static float at_most(float value, float limit) {
    return value < limit ? value : limit;
}

static void add_far(const plan_t *p, area_t a, float by, int value) {
    add(p, grown(a, whole(by)), value);
}

static int is_dropsite(int kind) {
    return kind == MINING_CAMP || kind == MILL || kind == LUMBER_CAMP;
}

static void count_own(const plan_t *p, const ps2_object_t *o) {
    const int kind = kind_of(o->master->id);
    const float sight = at_most(o->master->los, 6.0f);
    const float reach = is_dropsite(kind) ? 5.0f : sight;
    area_t a = footprint(o);
    int value;
    if(kind == TOWN_CENTRE && p->kind != FARM && p->kind != WONDER)
        a = grown(a, 3);
    a.x0 = a.x0 < 0 ? 0 : a.x0;
    a.y0 = a.y0 < 0 ? 0 : a.y0;
    a.x1 = a.x1 < p->width ? a.x1 : p->width - 1;
    a.y1 = a.y1 < p->height ? a.y1 : p->height - 1;
    block(p, a);
    switch(p->kind) {
    case TOWER:
        if(kind == TOWER) {
            const int range = whole(o->master->fF8);
            const area_t wide = {a.x0 - range < 0 ? 0 : a.x0 - range,
                                 a.y0 - range < 0 ? 0 : a.y0 - range,
                                 a.x1 + range < p->width ? a.x1 + range : p->width - 1,
                                 a.y1 + range < p->height ? a.y1 + range : p->height - 1};
            const float half = o->master->fF8 * 0.5f;
            add(p, wide, -10);
            add(p, (area_t){whole((float)wide.x0 + half), whole((float)wide.y0 + half),
                            whole((float)wide.x1 - half), whole((float)wide.y1 - half)}, -10);
        }
        break;
    case OUTPOST:
        add_far(p, a, kind == TOWER ? o->master->fF8 :
                kind == TOWN_CENTRE ? o->master->los / 2.0f : o->master->los, -20);
        break;
    case MINING_CAMP: case MILL: case LUMBER_CAMP:
        add_far(p, a, kind == TOWN_CENTRE ? sight / 2.0f : reach, -10);
        break;
    case TOWN_CENTRE:
        add_far(p, a, reach, -10);
        break;
    case OTHER:
        add(p, grown(a, whole(kind == TOWN_CENTRE ? sight / 4.0f : sight) * 2), -60);
        break;
    case FARM: case WONDER:
        if(p->kind == FARM) {
            if(kind != MILL && kind != FARM && kind != TOWN_CENTRE)
                break;
            value = kind == MILL ? 120 : kind == TOWN_CENTRE ? 240 : 60;
        } else
            value = kind == FARM || kind == MILL || kind == HOUSE ? 120 :
                    kind == TOWER || kind == OUTPOST ? 180 : kind == TOWN_CENTRE ? 240 : 60;
        add_far(p, a, sight, value);
        add(p, grown(a, whole(sight) >> 1), value);
        add(p, grown(a, whole(sight) / 3), value);
        break;
    default: /* houses and walls */
        break;
    }
}

static void count_others(const plan_t *p, const ps2_object_t *o, int forward) {
    const int kind = kind_of(o->master->id);
    const int ally = p->w->diplomacy[p->ai->player_index][o->owner->number] == 0;
    area_t a = footprint(o);
    if(forward && !ally) {
        a = grown(a, whole(o->master->los) + 2);
        a.x0 = a.x0 < 0 ? 0 : a.x0;
        a.y0 = a.y0 < 0 ? 0 : a.y0;
        a.x1 = a.x1 < p->width ? a.x1 : p->width - 1;
        a.y1 = a.y1 < p->height ? a.y1 : p->height - 1;
        block(p, a);
        return;
    }
    if(!ally && (kind == TOWER || kind == TOWN_CENTRE || o->master->id == 0x52)) {
        const float range = o->master->fF8;
        a = (area_t){whole(((float)a.x0 - range) + 0.5f), whole(((float)a.y0 - range) + 0.5f),
                     whole((float)a.x1 + range + 0.5f), whole((float)a.y1 + range + 0.5f)};
    }
    block_inside(p, a);
}

static int is_building(const ps2_object_t *o) {
    return o != NULL && o->master != NULL && o->owner != NULL && o->state <= 2 &&
           o->master->type == GENIE_UNIT_BUILDING;
}

static int seen_kind(const ps2_object_t *o) { /* 297AE0 */
    const int c = o->master->unit_class;
    return c == 52 || c == 39 || c == 27 || c == 49 || c == 3;
}

static void count_mine(const plan_t *p) {
    const ps2_object_list_t *own = &p->w->players[p->ai->player_index].objects;
    for(int16_t i = 0; i < own->count && p->kind != DOCK; ++i)
        if(is_building(own->items[i]) && seen_kind(own->items[i]))
            count_own(p, own->items[i]);
}

static void count_theirs(const plan_t *p, int forward) {
    const int me = p->ai->player_index;
    for(int q = 0; q < (int)p->w->registry.player_count && q < PS2_SCN_MAX_PLAYERS; ++q) {
        const ps2_object_list_t *theirs = &p->w->players[q].objects;
        for(int16_t i = 0; q != me && i < theirs->count; ++i) {
            const ps2_object_t *o = theirs->items[i];
            if(is_building(o) && seen_kind(o) && ps2_ai_units_knows(p->w, me, o))
                count_others(p, o, forward);
        }
    }
}

/* What the walls will need. */
static void keep_walls(const plan_t *p) {
    const ps2_ai_script_t *s = p->ai->script;
    for(int k = 0; k < PS2_AI_WALLS; ++k) {
        if(s->state.wall[k].enabled == 0 || s->segments[k] == NULL)
            continue;
        for(int i = 0; i < s->state.wall[k].count; ++i) {
            const ps2_ai_wall_segment_t *g = &s->segments[k][i];
            int x = g->x1, y = g->y1;
            for(int n = 0; n < 400; ++n, x += (g->x2 > x) - (g->x2 < x),
                                         y += (g->y2 > y) - (g->y2 < y)) {
                block(p, (area_t){x, y, x, y});
                if(x == g->x2 && y == g->y2)
                    break;
            }
        }
    }
}

/* ---- what it remembers ---- */

static void remember(ps2_ai_sites_t *s, int master, int x, int y, int state) { /* 29DA50 */
    for(int i = 0; i < PS2_AI_PLACES; ++i) { /* they fill from the start */
        ps2_ai_place_t *at = &s->place[i];
        if(at->state == PS2_AI_PLACE_FREE)
            *at = (ps2_ai_place_t){(int16_t)master, (uint8_t)x, (uint8_t)y, (uint8_t)state};
        else if(at->master != master || at->x != x || at->y != y)
            continue;
        at->state = (uint8_t)state;
        return;
    }
}

void ps2_ai_site_remember(ps2_ai_player_t *ai, int master, int x, int y, int state) {
    remember(ai->sites, master, x, y, state);
}

void ps2_ai_site_mark(ps2_ai_player_t *ai, int master, int x, int y, int state) {
    ps2_ai_place_t *place = ai->sites->place;
    int count = 0, at = -1;
    for(; count < PS2_AI_PLACES && place[count].state != PS2_AI_PLACE_FREE; ++count)
        if(at < 0 && place[count].master == master && place[count].x == x && place[count].y == y)
            at = count;
    if(at < 0)
        return;
    place[at].state = (uint8_t)state;
    if(state == PS2_AI_PLACE_FREE) { /* here they have no holes */
        place[at] = place[count - 1];
        place[count - 1].state = PS2_AI_PLACE_FREE;
    }
}

static int failed_there(const ps2_ai_sites_t *s, int master, int x, int y) { /* 29DBF0 */
    for(int i = 0; i < PS2_AI_PLACES && s->place[i].state != PS2_AI_PLACE_FREE; ++i)
        if(s->place[i].state == PS2_AI_PLACE_FAILED && s->place[i].master == master &&
           s->place[i].x == x && s->place[i].y == y)
            return 1;
    return 0;
}

static int same_near(const ps2_ai_sites_t *s, int master, int x, int y, int reach) { /* 29DC70 */
    for(int i = 0; i < PS2_AI_PLACES && s->place[i].state != PS2_AI_PLACE_FREE; ++i)
        if(s->place[i].state == PS2_AI_PLACE_BUILT && s->place[i].master == master &&
           abs(s->place[i].x - x) <= reach && abs(s->place[i].y - y) <= reach)
            return 1;
    return 0;
}

static int known(const ps2_ai_sites_t *s, int master, int x, int y) {
    for(int i = 0; i < PS2_AI_PLACES && s->place[i].state != PS2_AI_PLACE_FREE; ++i)
        if(s->place[i].master == master && s->place[i].x == x && s->place[i].y == y)
            return 1;
    return 0;
}

/* 285480 tells of every building as it appears, once: with a plan, what failed
 * there afterwards stays. */
static void remember_own(const ps2_live_world_t *w, ps2_ai_player_t *ai) {
    const ps2_object_list_t *own = &w->players[ai->player_index].objects;
    for(int16_t i = 0; i < own->count; ++i)
        if(is_building(own->items[i]) &&
           (ai->plan == NULL || !known(ai->sites, own->items[i]->master->id,
                                       whole(own->items[i]->x), whole(own->items[i]->y))))
            remember(ai->sites, own->items[i]->master->id, whole(own->items[i]->x),
                     whole(own->items[i]->y), PS2_AI_PLACE_BUILT);
}

void ps2_ai_site_fight(const ps2_live_world_t *w, ps2_ai_player_t *ai, int x0, int y0, int x1,
                       int y1, int against) {
    const int width = w->map_copy.width, height = w->map_copy.height;
    ps2_ai_fight_t *f = NULL;
    if(ai->sites == NULL)
        return;
    /* With no room, over the last one: 29DD60 looks for the latest. */
    for(int i = 0; i < PS2_AI_FIGHTS; ++i) {
        ps2_ai_fight_t *at = &ai->sites->fight[i];
        if(!at->used) {
            f = at;
            break;
        }
        if(f == NULL || f->when < at->when)
            f = at;
    }
    *f = (ps2_ai_fight_t){(uint8_t)(x0 < 0 ? 0 : x0), (uint8_t)(y0 < 0 ? 0 : y0),
                          (uint8_t)(x1 < width ? x1 : width - 1),
                          (uint8_t)(y1 < height ? y1 : height - 1),
                          (uint8_t)against, 1, w->world_time_ms};
}

void ps2_ai_site_run_from(const ps2_live_world_t *w, ps2_ai_player_t *ai, int x, int y) {
    ps2_ai_danger_t *d = NULL;
    if(ai->sites == NULL)
        return;
    for(int i = 0; i < PS2_AI_DANGERS; ++i) { /* they fill from the start */
        ps2_ai_danger_t *at = &ai->sites->danger[i];
        if(!at->used || (at->x == x && at->y == y)) {
            d = at;
            break;
        }
        if(d == NULL || at->when < d->when)
            d = at;
    }
    *d = (ps2_ai_danger_t){(uint8_t)x, (uint8_t)y, 1, w->world_time_ms};
}

int ps2_ai_site_dangerous(const ps2_live_world_t *w, const ps2_ai_player_t *ai, int x, int y) {
    for(int i = 0; ai->sites != NULL && i < PS2_AI_DANGERS && ai->sites->danger[i].used; ++i) {
        const ps2_ai_danger_t *d = &ai->sites->danger[i];
        if(w->world_time_ms - d->when < 60000u &&
           (d->x - x) * (d->x - x) + (d->y - y) * (d->y - y) < 37)
            return 1;
    }
    return 0;
}

/* ---- the choice ---- */

static const ps2_object_t *nearest_villager(const ps2_live_world_t *w, int player, float x,
                                            float y) {
    const ps2_object_list_t *own = &w->players[player].objects;
    const ps2_object_t *best = NULL;
    float least = INFINITY;
    for(int16_t i = 0; i < own->count; ++i) {
        const ps2_object_t *o = own->items[i];
        float d;
        if(o == NULL || o->master == NULL || o->state != 2 || o->f1C != NULL ||
           o->master->unit_class != 4)
            continue;
        d = (o->x - x) * (o->x - x) + (o->y - y) * (o->y - y);
        if(d < least) {
            least = d;
            best = o;
        }
    }
    return best;
}

/* 1FEBA0 looks for the whole way; the zones tell whether there is one. */
static int can_reach(ps2_live_world_t *w, const ps2_object_t *who, area_t a) {
    const int zone = ps2_ai_units_zone_at(w, who, whole(who->x), whole(who->y));
    if(zone < 0)
        return -1;
    for(int y = a.y0 - 1; y <= a.y1 + 1; ++y)
        for(int x = a.x0 - 1; x <= a.x1 + 1; ++x)
            if(x >= 0 && y >= 0 && x < w->map_copy.width && y < w->map_copy.height &&
               ps2_ai_units_zone_at(w, who, x, y) == zone)
                return 1;
    return 0;
}

int ps2_ai_site_reach(ps2_live_world_t *w, const ps2_object_t *who, const ps2_object_master_t *m,
                      float x, float y) {
    return can_reach(w, who, (area_t){whole(x - m->size_x), whole(y - m->size_y),
                                      whole(x + m->size_x) - 1, whole(y + m->size_y) - 1});
}

/* The points of the tiles it would take, or -1 when it does not fit. */
static int add_up(const plan_t *p, area_t a) {
    int sum = 0;
    if(a.x0 < 0 || a.y0 < 0 || a.x1 >= p->width || a.y1 >= p->height)
        return -1;
    for(int y = a.y0; y <= a.y1; ++y) {
        const uint8_t *at = point(p, a.x0, y);
        for(int x = a.x0; x <= a.x1; ++x, ++at) {
            if(*at == BLOCKED)
                return -1;
            sum += *at;
        }
    }
    return sum;
}

enum { NO_PLACE = 0xFFFF };

/* What a place is worth, or NO_PLACE: at most 49 tiles of FE. */
static unsigned worth(const plan_t *p, int id, int size, int x, int y, int cx, int cy) {
    const int half = size >> 1, odd = size & 1;
    const int room = p->kind == FARM || p->kind == WALL || p->kind == OUTPOST ||
                     p->kind == WONDER ? 0 : 1; /* a tile free all around */
    int sum = add_up(p, (area_t){x - half - room, y - half - room, x + half - 1 + odd + room,
                                 y + half - 1 + odd + room});
    if(sum < 0)
        return NO_PLACE;
    if(is_dropsite(p->kind)) {
        const int far = whole(sqrtf((float)((x - cx) * (x - cx) + (y - cy) * (y - cy)))) - 10;
        if(same_near(p->ai->sites, id, x, y, 10))
            sum /= 10;
        if(far > 0 && size * size * 60 < sum - far / 5)
            sum -= far / 5;
    } else if(p->kind != WONDER && p->kind != HOUSE && p->kind != FARM &&
              same_near(p->ai->sites, id, x, y, size))
        sum /= 10;
    return (unsigned)sum;
}

/* The points of a column of places. */
static void compare_column(const ps2_ai_search_t *s, const ps2_object_master_t *m, int x) {
    const plan_t *p = &s->p;
    const int size = whole(m->size_x * 2.0f);
    const int ring = p->kind == WALL || p->kind == TOWER || p->kind == OUTPOST;
    uint16_t *at = s->value + (x - s->among.x0) * (s->among.y1 - s->among.y0 + 1);
    for(int y = s->among.y0; y <= s->among.y1; ++y, ++at)
        *at = (uint16_t)(ring && abs(x - s->cx) <= s->least && abs(y - s->cy) <= s->least
                             ? NO_PLACE : worth(p, m->id, size, x, y, s->cx, s->cy));
}

/* The best, then the nearest, then any. The original asks whether the building
 * fits as it goes, which is the slow part: here only the chosen one is asked,
 * and when it does not fit another is chosen. 1 found, 0 nowhere, 2 again. */
static int pick(ps2_ai_search_t *s, const ps2_object_master_t *m, float *out_x, float *out_y) {
    const area_t *a = &s->among;
    const float middle = (whole(m->size_x * 2.0f) & 1) != 0 ? 0.5f : 0.0f;
    const int across = a->y1 - a->y0 + 1;
    int best = -1, bx = 0, by = 0, best_far = 0, found = 0;
    for(int x = a->x0; x <= a->x1; ++x) {
        const uint16_t *at = s->value + (x - a->x0) * across;
        for(int y = a->y0; y <= a->y1; ++y, ++at) {
            int far;
            if(*at == NO_PLACE || *at < best)
                continue;
            far = (x - s->cx) * (x - s->cx) + (y - s->cy) * (y - s->cy);
            if(*at == best && (far - best_far >= 2 ||
                               (far - best_far > -2 && (ps2_func_1AAB30() & 1) == 0)))
                continue;
            best = *at;
            best_far = far;
            bx = x;
            by = y;
        }
    }
    if(best < 0)
        return 0;
    if(!failed_there(s->p.ai->sites, m->id, bx, by)) {
        const int active = s->p.w->active_player;
        s->p.w->active_player = s->p.ai->player_index;
        found = ps2_live_world_site_clear(s->p.w, m->id, (float)bx + middle, (float)by + middle);
        s->p.w->active_player = active;
    }
    s->value[(bx - a->x0) * across + by - a->y0] = NO_PLACE;
    *out_x = (float)bx + middle;
    *out_y = (float)by + middle;
    return found == 0 ? 2 : found;
}

void ps2_ai_site_end(ps2_ai_search_t *s) {
    if(s == NULL)
        return;
    free(s->p.points);
    free(s->value);
    free(s);
}

int ps2_ai_site_begin(ps2_live_world_t *w, ps2_ai_player_t *ai, int16_t master_id,
                      const float *forward, int mine, ps2_ai_search_t **out) {
    const ps2_object_player_t *own = &w->players[ai->player_index];
    const ps2_object_t *middle = NULL;
    const int32_t *number;
    plan_t p = {.w = w, .ai = ai, .width = w->map_copy.width, .height = w->map_copy.height};
    ps2_ai_search_t *s;
    int cx, cy, least = 4, most;
    *out = NULL;
    if(ai->sites == NULL || ai->script == NULL || master_id < 0 ||
       (size_t)master_id >= own->master_count || own->master[master_id] == NULL)
        return site_error("there is no such building");
    p.kind = kind_of(master_id);
    number = ai->script->state.number;
    for(int16_t i = 0; i < own->objects.count; ++i) {
        const ps2_object_t *o = own->objects.items[i];
        if(o == NULL || o->master == NULL || o->state != 2)
            continue;
        if(o->master->id == 109) {
            middle = o;
            break;
        }
        if(middle == NULL)
            middle = o;
    }
    if(middle == NULL)
        return 0;
    cx = whole(forward != NULL ? forward[0] : middle->x);
    cy = whole(forward != NULL ? forward[1] : middle->y);
    switch(p.kind) {
    case TOWER: case WALL: least = number[TOWN_MIN]; most = number[TOWN_MAX]; break;
    case OUTPOST: least = number[TOWN_MAX]; most = number[TOWN_MAX] * 2; break;
    case MILL: most = number[MILL_MAX]; break;
    case MINING_CAMP: case LUMBER_CAMP: least = 7; most = number[CAMP_MAX]; break;
    default: most = number[TOWN_MAX]; break;
    }
    if(forward != NULL) {
        least = 0;
        most = 20;
    }
    if(most <= least)
        return 0;
    if(most > 255)
        most = 255;

    remember_own(w, ai);
    p.window = (area_t){cx - most - MARGIN, cy - most - MARGIN, cx + most + MARGIN,
                        cy + most + MARGIN};
    if(p.window.x0 < 0) p.window.x0 = 0;
    if(p.window.y0 < 0) p.window.y0 = 0;
    if(p.window.x1 >= p.width) p.window.x1 = p.width - 1;
    if(p.window.y1 >= p.height) p.window.y1 = p.height - 1;
    if(p.window.x0 > p.window.x1 || p.window.y0 > p.window.y1)
        return 0;
    p.stride = p.window.x1 - p.window.x0 + 1;
    if((s = calloc(1, sizeof *s)) == NULL)
        return site_error("no memory to choose a place");
    p.points = malloc((size_t)p.stride * (size_t)(p.window.y1 - p.window.y0 + 1));
    s->p = p;
    s->id = master_id;
    s->cx = cx;
    s->cy = cy;
    s->least = least;
    s->most = most;
    s->mine = mine;
    s->forward = forward != NULL;
    s->among = (area_t){cx - most < 0 ? 0 : cx - most, cy - most < 0 ? 0 : cy - most,
                        cx + most < p.width ? cx + most : p.width - 1,
                        cy + most < p.height ? cy + most : p.height - 1};
    if(s->among.x0 > s->among.x1 || s->among.y0 > s->among.y1) {
        ps2_ai_site_end(s);
        return 0;
    }
    s->value = malloc((size_t)(s->among.x1 - s->among.x0 + 1) *
                      (size_t)(s->among.y1 - s->among.y0 + 1) * sizeof *s->value);
    if(p.points == NULL || s->value == NULL) {
        ps2_ai_site_end(s);
        return site_error("no memory to choose a place");
    }
    start_points(&s->p);
    *out = s;
    return 1;
}

/* 2BA160: whoever is nearest has to be able to get there. */
static int check_way(const ps2_ai_search_t *s, const ps2_object_master_t *m, float x, float y) {
    const ps2_object_t *who = nearest_villager(s->p.w, s->p.ai->player_index, x, y);
    const int way = who != NULL ? ps2_ai_site_reach(s->p.w, who, m, x, y) : 0;
    if(who != NULL && way == 0)
        remember(s->p.ai->sites, s->id, whole(x), whole(y), PS2_AI_PLACE_FAILED);
    return way;
}

int ps2_ai_site_step(ps2_ai_search_t *s, int32_t tiles, float *x, float *y) {
    const ps2_object_player_t *own = &s->p.w->players[s->p.ai->player_index];
    const ps2_object_master_t *m = own->master[s->id];
    const area_t *a = &s->among;
    if(m == NULL)
        return site_error("there is no such building");
    do {
        int found;
        switch(s->phase) {
        case RESOURCES:
            tiles -= count_resources(&s->p, s->next, s->mine);
            if(++s->next < 4)
                break;
            s->next = s->cx - s->most - 2;
            s->phase = GROUND;
            break;
        case GROUND:
            if(count_ground(&s->p, (area_t){s->next, s->cy - s->most - 2, s->next,
                                            s->cy + s->most + 2}) < 0)
                return -1;
            tiles -= a->y1 - a->y0 + 5;
            s->phase += ++s->next > s->cx + s->most + 2;
            break;
        case FIGHTS:
            count_fights(&s->p);
            ++s->phase;
            break;
        case OWN:
            count_mine(&s->p);
            tiles -= 1000;
            ++s->phase;
            break;
        case OTHERS:
            count_theirs(&s->p, s->forward);
            tiles -= 1000;
            ++s->phase;
            break;
        case WALLS:
            keep_walls(&s->p);
            s->next = a->x0;
            ++s->phase;
            break;
        case WORTH: /* it adds up the whole footprint of each */
            compare_column(s, m, s->next);
            tiles -= (a->y1 - a->y0 + 1) * 4;
            s->phase += ++s->next > a->x1;
            break;
        default:
            if((found = pick(s, m, x, y)) != 2)
                return found <= 0 ? found : check_way(s, m, *x, *y);
            tiles -= (a->x1 - a->x0 + 1) * (a->y1 - a->y0 + 1) / 4;
        }
    } while(tiles > 0);
    return 2;
}

int ps2_ai_site_find(ps2_live_world_t *w, ps2_ai_player_t *ai, int16_t master_id,
                     const float *forward, int mine, float *x, float *y) {
    ps2_ai_search_t *s;
    int result = ps2_ai_site_begin(w, ai, master_id, forward, mine, &s);
    if(result <= 0)
        return result;
    while((result = ps2_ai_site_step(s, INT32_MAX, x, y)) == 2) {
    }
    ps2_ai_site_end(s);
    return result;
}
