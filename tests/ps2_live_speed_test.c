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
        assert(live_auto_target_148050(w, u, slot->state, &fast[1]) >= 0);
        live_places_end();
        assert(live_auto_target_148050(w, u, slot->state, &slow[1]) >= 0);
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
        }
        ticks(w, 20);
    }
    check_grids(w);
    assert(seen_checks > 1000 && target_checks > 500 && targets > 50 && grid_checks > 0);
    printf("ps2_live_speed_test: %u views, %u targets (%u found) and %u grids alike\n",
           seen_checks, target_checks, targets, grid_checks);
    stop(w, session);
    ps2_los_tables_release(los_tables);
    fclose(archive);
    return 0;
}
