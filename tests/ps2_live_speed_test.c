/* Shortcuts that must not change what a game does: each is compared with the
 * long way round while two armies fight. */
#include "../src/ps2_live_world.c"
#include "ps2_live_test_game.h"

static unsigned seen_checks, target_checks, targets, grid_checks;

/* What monks see and whom a unit goes for, with the list of places and
 * without it. */
static void check_places(ps2_live_world_t *w) {
    for(int32_t i = 0; i < w->registry.capacity; ++i) {
        ps2_object_t *u = w->registry.objects[i], *fast[2], *slow[2];
        ps2_behavior_slot_t *slot = NULL;
        int32_t n[2] = {0, 0}, far[2] = {0, 0};
        if(u == NULL || u->master == NULL || u->master->type < 70 || u->state != 2 ||
           u->owner == NULL || u->owner->number == 0 || u->f1C != NULL)
            continue;
        do {
            live_places_begin(w);
            assert(live_places_ready(w));
            fast[0] = live_monk_sees(w, u, &n[0], &far[0]);
            live_places_end();
            slow[0] = live_monk_sees(w, u, &n[1], &far[1]);
            assert(fast[0] == slow[0] && (slow[0] == NULL || far[0] == far[1]));
            ++seen_checks;
        } while(slow[0] != NULL);
        if(u->vtable == NULL || u->vtable->get_behavior == NULL ||
           u->vtable->get_behavior(u, &slot) < 0 || slot == NULL || slot->state == NULL ||
           u->master->attacks == NULL || u->master->attack_count <= 0)
            continue;
        live_places_begin(w);
        assert(live_auto_target_148050(w, u, slot->state, NULL, 1, &fast[1]) >= 0);
        live_places_end();
        assert(live_auto_target_148050(w, u, slot->state, NULL, 1, &slow[1]) >= 0);
        assert(fast[1] == slow[1]);
        ++target_checks;
        targets += slow[1] != NULL;
    }
}

/* The navigation grids kept up to date against new ones. */
static void check_grids(ps2_live_world_t *w) {
    const ps2_path_cache_view_t *live = ps2_path_cache_view(w->path_cache), *fresh;
    ps2_path_cache_owned_t *cache =
        ps2_path_cache_create(&w->map_copy, &w->obs_grid, &w->region_view);
    fresh = ps2_path_cache_view(cache);
    assert(live != NULL && fresh != NULL);
    for(int i = 0; i < live->count; ++i) {
        const ps2_path_grid_view_t *old = live->items[i];
        ps2_path_grid_view_t *built = NULL;
        assert(ps2_func_1D7BF0(fresh, old->costs, old->cost_count, &built) == 1);
        for(int l = 0; l < 4; ++l)
            for(size_t x = 0; x < old->levels[l].column_count; ++x)
                for(size_t y = 0; y < old->levels[l].row_count; ++y)
                    assert(old->levels[l].columns[x][y * 2] == built->levels[l].columns[x][y * 2]);
        ++grid_checks;
    }
    ps2_path_cache_release(cache);
}

static unsigned slot_walks, box_queries, box_hits;

/* The walk over the slots in use, and what is on a place by the tiles kept
 * beside the obstruction records and by the records alone. */
static void check_slots_and_boxes(ps2_live_world_t *w) {
    const ps2_object_registry_t *slots = &w->registry;
    ps2_obstruction_query_geometry_t place;
    ps2_obstruction_view_t view = *w->obs_view;
    static uint32_t seed = 5;
    int32_t next = 0;
    for(int32_t i = 0; i < slots->capacity; ++i) {
        if(slots->objects[i] == NULL)
            continue;
        next = ps2_object_registry_next(slots, next);
        assert(next == i);
        ++next;
    }
    assert(ps2_object_registry_next(slots, next) == slots->capacity);
    ++slot_walks;
    view.query_geometry = &place;
    view.query_player = -2;
    view.query_enabled = view.query_filter_active = 0;
    for(int32_t c = 0; c < view.cell_count; ++c) {
        const ps2_obstruction_cell_t *cell = &view.cells[c];
        uint32_t *tiles, *kept;
        if(cell->count == 0)
            continue;
        tiles = (uint32_t *)(void *)(cell->records + cell->capacity);
        kept = malloc((size_t)cell->count * sizeof *kept);
        assert(kept != NULL);
        memcpy(kept, tiles, (size_t)cell->count * sizeof *kept);
        for(int n = 0; n < 24; ++n) {
            ps2_obstruction_record_t *found[2][64];
            int32_t count[2] = {0, 0};
            const ps2_obstruction_record_t *near;
            const float *g;
            seed = seed * 1664525u + 1013904223u;
            near = cell->records[(seed >> 8) % (uint32_t)cell->count];
            g = &near->geometry[near->directions[0]];
            /* On the very edges of a record, and a little to each side. */
            for(int k = 0; k < 4; ++k)
                place.bounds[k] = g[(seed >> (12 + k) & 1u) != 0 ? k : (k + 2) % 4] +
                    ((float)(seed >> (16 + k * 2) & 3u) - 1.0f) * (n % 3 == 0 ? 0.0f :
                                                                  n % 3 == 1 ? 0.0001f : 0.7f);
            view.query_radius_mode = n % 2;
            view.query_radius = n % 4 == 1 ? 0.2f : 0.5f;
            for(int k = 0; k < 2; ++k) {
                if(k == 1)
                    for(int32_t i = 0; i < cell->count; ++i)
                        tiles[i] = UINT32_C(0xFFFF0000);
                assert(ps2_func_1F1520(&view, c, &count[k], found[k], 64, 64, NULL, 0) >= 0);
            }
            memcpy(tiles, kept, (size_t)cell->count * sizeof *kept);
            assert(count[0] == count[1] &&
                   memcmp(found[0], found[1], (size_t)count[0] * sizeof *found[0]) == 0);
            ++box_queries;
            box_hits += (unsigned)count[0];
        }
        free(kept);
    }
}

static void check_conversion(void) {
    static const struct { float value; int32_t cut; } cases[] = {
        {0.0f, 0}, {-0.0f, 0}, {0.99999994f, 0}, {-0.99999994f, 0}, {1.0f, 1}, {-1.5f, -1},
        {8388607.5f, 8388607}, {2147483520.0f, 2147483520}, {2147483648.0f, INT32_MAX},
        {-2147483520.0f, -2147483520}, {-2147483648.0f, INT32_MIN}, {1e20f, INT32_MAX},
        {-1e20f, INT32_MIN}, {INFINITY, INT32_MAX}, {-INFINITY, INT32_MIN}, {NAN, 0},
        {FLT_MIN / 2.0f, 0}};
    for(size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i)
        assert(ps2_func_123350(cases[i].value) == cases[i].cut);
}

static unsigned searches, kept_answers;

/* Nine pieces of a wall in a square near a town, and the one in the middle: nobody gets
 * to it, however far round the search goes. */
static const ps2_object_t *walled_in(ps2_live_world_t *w, float cx, float cy) {
    enum { WALL = 117 };
    const ps2_object_t *middle = NULL;
    for(int far = 5; far < 20; ++far)
        for(int side = 0; side < 4; ++side) {
            const float x = floorf(cx) + 0.5f + (float)(side == 0 ? far : side == 1 ? -far : 0);
            const float y = floorf(cy) + 0.5f + (float)(side == 2 ? far : side == 3 ? -far : 0);
            int clear = x > 3.0f && y > 3.0f && x < (float)w->map_copy.width - 3.0f &&
                        y < (float)w->map_copy.height - 3.0f;
            for(int k = 0; clear && k < 9; ++k)
                clear = empty_site(w, WALL, x + (float)(k % 3 - 1), y + (float)(k / 3 - 1));
            for(int k = 0; clear && k < 9; ++k) {
                const ps2_object_t *o = ps2_live_world_spawn_unit(
                    w, 0, WALL, x + (float)(k % 3 - 1), y + (float)(k / 3 - 1), 0.0f, 2);
                assert(o != NULL);
                middle = k == 4 ? o : middle;
            }
            if(clear)
                return middle;
        }
    return NULL;
}

/* 1FF060 to a tile that cannot be entered: the memo against the search. The
 * places are fixed, so the armies come and go inside what a search has read. */
static void check_searches(ps2_live_world_t *w, const float at[2], const float to[2]) {
    static struct ps2_path_tile_memo *memo;
    ps2_path_tile_search_view_t *view = &w->tile_search_view;
    struct ps2_path_tile_memo *own = view->memo;
    const int32_t collected = view->collected_count;
    ps2_path_node_t node[2];
    const ps2_object_t *unit = NULL;
    if(memo == NULL)
        assert((memo = ps2_path_tile_memo_create()) != NULL);
    for(int k = 0; k < 2; ++k)
        assert(ps2_func_1FD400(&node[k], 170) == &node[k] &&
               ps2_func_1FDE40(&node[k], 8) == 1);
    static int32_t wall = -1;
    for(int32_t i = 0; wall < 0 && i < w->registry.capacity; ++i) {
        const ps2_object_t *u = w->registry.objects[i];
        if(u != NULL && u->master != NULL && u->master->id == 109) { /* town centre */
            assert((unit = walled_in(w, u->x, u->y)) != NULL);
            wall = unit->id;
        }
    }
    unit = w->registry.objects[wall];
    assert(unit != NULL);
    const int32_t gx = (int32_t)unit->x, gy = (int32_t)unit->y, home = unit->id;
    unit = NULL;
    for(int32_t i = 0; i < w->registry.capacity && unit == NULL; ++i) {
        const ps2_object_t *u = w->registry.objects[i];
        if(u != NULL && u->master != NULL && u->master->id == VILLAGER && u->state == 2)
            unit = u;
    }
    assert(unit != NULL);
    for(int place = 0; place < 6; ++place) {
        const float *from = place < 3 ? at : to;
        const int32_t x = (int32_t)from[0] + place % 3 * 4, y = (int32_t)from[1] + place % 3;
        const int32_t target = place % 2 != 0 ? home : -1;
        float cost[2] = {-1.0f, -1.0f};
        int result[2];
        int32_t expanded[2];
        for(int k = 0; k < 2; ++k) {
            view->memo = k == 0 ? memo : NULL;
            node[k].f20 = 0;
            result[k] = ps2_func_1FF060(view, x, y, gx, gy, unit, target, &cost[k], 0.0f,
                                        -1, -1, &node[k], 0);
            expanded[k] = view->expanded;
        }
        assert(result[0] >= 0 && result[0] == result[1] && cost[0] == cost[1]);
        assert(expanded[0] == expanded[1] && view->collected_count == 0);
        assert(node[0].f20 == node[1].f20 && node[0].f14 == node[1].f14 &&
               memcmp(node[0].vectors, node[1].vectors,
                      node[0].f20 * sizeof(*node[0].vectors)) == 0);
        ++searches;
    }
    view->memo = own;
    view->collected_count = collected;
    for(int k = 0; k < 2; ++k)
        assert(ps2_func_1FDFC0(&node[k]) == 1);
    kept_answers = ps2_path_tile_memo_answers(memo);
    if(searches == 600 * 6)
        ps2_path_tile_memo_release(memo);
}

int main(int argc, char **argv) {
    static const int kinds[] = {MILITIA, ARCHER, MONK, SCOUT, RAM, VILLAGER};
    ps2_campaign_session_t *session;
    float at[2], to[2];
    FILE *archive = open_game(argc, argv);
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    check_conversion();
    ticks(w, 20);
    war(w);
    find_field(w, 27.0f, at, to);
    for(int i = 0; i < 36; ++i)
        assert(ps2_live_world_spawn_unit(w, 1 + i % 2, (int16_t)kinds[i / 2 % 6],
                                         at[0] + (float)(i % 2 * 12) + (float)(i / 12),
                                         at[1] - 3.0f + (float)(i / 2 % 6), 0.0f, 2) != NULL);
    for(int round = 0; round < 60; ++round) {
        check_places(w);
        if(round % 6 == 0) {
            /* A building going up blocks tiles, one coming down frees them. */
            (void)ps2_live_world_place_building_for(w, 1, HOUSE, to[0] - (float)round / 6.0f * 2.0f,
                                                    to[1] + 3.0f);
            ticks(w, 1);
            check_grids(w);
            check_slots_and_boxes(w);
        }
        for(int i = 0; i < 10; ++i) {
            check_searches(w, at, to);
            ticks(w, 2);
        }
    }
    check_grids(w);
    assert(searches == 600 * 6 && kept_answers > 100 && kept_answers < searches);
    assert(seen_checks > 1000 && target_checks > 500 && targets > 50 && grid_checks > 0);
    printf("ps2_live_speed_test: %u views, %u targets (%u found) and %u grids alike\n",
           seen_checks, target_checks, targets, grid_checks);
    printf("ps2_live_speed_test: %u searches without a way alike, %u of them kept\n",
           searches, kept_answers);
    assert(slot_walks == 10 && box_queries > 1000 && box_hits > 1000 &&
           box_hits < 60 * box_queries);
    printf("ps2_live_speed_test: %u places looked up alike, %u records on them\n",
           box_queries, box_hits);
    stop(w, session);
    ps2_los_tables_release(los_tables);
    fclose(archive);
    return 0;
}
