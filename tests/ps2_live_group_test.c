/* Groups of units in a running game: formations, marches, attacks, patrols. */
#include "ps2_live_test_game.h"

static int verbose;

static int groups(const ps2_live_world_t *w) {
    int n = 0;
    for(const ps2_group_t *g = w->group_sentinel.next; g != &w->group_sentinel; g = g->next)
        ++n;
    return n;
}

static int spawn(ps2_live_world_t *w, int player, int id, int count, const float at[2],
                 ps2_object_t **out) {
    int n = 0;
    for(int row = 0; n < count; ++row)
        for(int i = 0; i < 5 && n < count; ++i, ++n) {
            out[n] = ps2_live_world_spawn_unit(w, player, (int16_t)id, at[0] - 2.0f + (float)i,
                                               at[1] - 2.0f + (float)row, 0.0f, 2);
            assert(out[n] != NULL);
        }
    return n;
}

static ps2_group_t *group_of(const ps2_live_world_t *w, const ps2_object_t *o) {
    ps2_group_t *g;
    assert(ps2_func_333B30(&w->group_view, o->f64, &g) >= 0);
    return g;
}

static void show(const char *title, ps2_object_t **units, int count) {
    float low[2] = {FLT_MAX, FLT_MAX}, high[2] = {-FLT_MAX, -FLT_MAX};
    char grid[40][80];
    int width, height;
    if(!verbose)
        return;
    for(int i = 0; i < count; ++i) {
        low[0] = fminf(low[0], units[i]->x);
        low[1] = fminf(low[1], units[i]->y);
        high[0] = fmaxf(high[0], units[i]->x);
        high[1] = fmaxf(high[1], units[i]->y);
    }
    width = (int)((high[0] - low[0]) * 2.0f) + 1;
    height = (int)((high[1] - low[1]) * 2.0f) + 1;
    printf("%s: x %.2f..%.2f y %.2f..%.2f\n", title, low[0], high[0], low[1], high[1]);
    if(width > 79 || height > 40)
        return;
    memset(grid, '.', sizeof grid);
    for(int i = 0; i < count; ++i)
        grid[(int)((units[i]->y - low[1]) * 2.0f)][(int)((units[i]->x - low[0]) * 2.0f)] =
            units[i]->master->id == MILITIA ? 'M' : units[i]->master->id == ARCHER ? 'A' :
            units[i]->master->id == SCOUT ? 'S' : 'o';
    for(int y = 0; y < height; ++y)
        printf("  %.*s\n", width, grid[y]);
}

static void extent(ps2_object_t **units, int count, float centre[2], float size[2]) {
    float low[2] = {FLT_MAX, FLT_MAX}, high[2] = {-FLT_MAX, -FLT_MAX};
    centre[0] = centre[1] = 0.0f;
    for(int i = 0; i < count; ++i) {
        const float at[2] = {units[i]->x, units[i]->y};
        for(int k = 0; k < 2; ++k) {
            low[k] = fminf(low[k], at[k]);
            high[k] = fmaxf(high[k], at[k]);
            centre[k] += at[k] / (float)count;
        }
    }
    size[0] = high[0] - low[0];
    size[1] = high[1] - low[1];
}

static float nearest_pair(ps2_object_t **units, int count) {
    float best = FLT_MAX;
    for(int i = 0; i < count; ++i)
        for(int k = 0; k < i; ++k)
            best = fminf(best, hypotf(units[i]->x - units[k]->x, units[i]->y - units[k]->y));
    return best;
}

static int moving(ps2_object_t **units, int count) {
    int n = 0;
    for(int i = 0; i < count; ++i)
        n += units[i]->fCC->head != NULL;
    return n;
}

/* A mixed army crosses the field and ends in its formation. */
static void check_march(int type) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    ps2_object_t *units[16];
    float from[2], to[2], centre[2], size[2];
    int n = 0, t;
    ticks(w, 20);
    find_field(w, 27.0f, from, to);
    n += spawn(w, 1, MILITIA, 5, from, units);
    n += spawn(w, 1, ARCHER, 5, (float[2]){from[0], from[1] + 1.0f}, units + n);
    n += spawn(w, 1, SCOUT, 4, (float[2]){from[0], from[1] + 2.0f}, units + n);
    choose(w, units, n);
    if(type != 0) {
        assert(ps2_live_world_formation_selected(w, type) == 1);
        assert(groups(w) == 1 && group_of(w, units[0])->type == (type == 2 ? 0 : type));
        ticks(w, 160);
        show("formed", units, n);
    }
    assert(ps2_live_world_order(w, NULL, to[0], to[1]) == n);
    assert(groups(w) == 1 && group_of(w, units[0])->count == n);
    for(int i = 0; i < n; ++i)
        assert(group_of(w, units[i]) == group_of(w, units[0]));
    for(t = 0; t < 2400 && (groups(w) > 0 || moving(units, n)); ++t) {
        ticks(w, 1);
        if(t % 200 == 100)
            show("walking", units, n);
    }
    show("arrived", units, n);
    extent(units, n, centre, size);
    printf("march %d: %d ticks, centre %.2f,%.2f of %.2f,%.2f, size %.2f x %.2f, near %.2f\n",
           type, t, centre[0], centre[1], to[0], to[1], size[0], size[1], nearest_pair(units, n));
    assert(t < 2400);
    assert(fabsf(centre[0] - to[0]) < 4.0f && fabsf(centre[1] - to[1]) < 3.0f);
    assert(size[0] < 10.0f && size[1] < 14.0f && nearest_pair(units, n) > 0.3f);
    for(int i = 0; i < n; ++i)
        assert(units[i]->f64 == -1);
    stop(w, session);
}

/* The group is made once: a second order keeps it, and stopping ends it. */
static void check_orders(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    ps2_object_t *units[16];
    ps2_live_cmd_t buttons[40];
    float from[2], to[2], centre[2], size[2], before[2];
    int n, group, forms = 0, turns = 0;
    ticks(w, 20);
    find_field(w, 27.0f, from, to);
    n = spawn(w, 1, MILITIA, 10, from, units);
    choose(w, units, 1);
    assert(ps2_live_world_order(w, NULL, to[0], to[1]) == 1 && groups(w) == 0); /* alone */
    assert(ps2_live_world_stop_selected(w) == 1);
    choose(w, units, n);
    for(int i = 0, count = ps2_live_world_list_commands(w, buttons, 40); i < count; ++i)
        forms += buttons[i].kind == PS2_LIVE_CMD_FORMATION;
    assert(forms == 4);
    assert(ps2_live_world_order(w, NULL, to[0], to[1]) == n && groups(w) == 1);
    group = units[0]->f64;
    ticks(w, 100);
    assert(ps2_live_world_order(w, NULL, to[0], to[1] - 2.0f) == n && groups(w) == 1);
    assert(units[0]->f64 == group);
    /* Half of them leave for another place: a group each. */
    choose(w, units, n / 2);
    assert(ps2_live_world_order(w, NULL, from[0], from[1]) == n / 2 && groups(w) == 2);
    assert(units[0]->f64 != group && units[n - 1]->f64 == group);
    ticks(w, 40);
    assert(ps2_live_world_stop_selected(w) == n / 2);
    ticks(w, 2);
    assert(groups(w) == 1 && units[0]->f64 == -1);
    extent(units, n / 2, before, size);
    ticks(w, 40);
    extent(units, n / 2, centre, size);
    assert(hypotf(centre[0] - before[0], centre[1] - before[1]) < 0.3f);
    ticks(w, 900);
    assert(groups(w) == 0);
    /* Patrol, back and forth as a group. */
    choose(w, units, n / 2);
    extent(units, n / 2, before, size);
    assert(ps2_live_world_patrol_selected(w, from[0], from[1]) == n / 2 && groups(w) == 1);
    for(int t = 0; t < 4000 && turns < 4; ++t) {
        const float *goal = turns & 1 ? before : from;
        ticks(w, 1);
        extent(units, n / 2, centre, size);
        turns += hypotf(centre[0] - goal[0], centre[1] - goal[1]) < 2.0f;
    }
    show("patrol", units, n / 2);
    assert(turns == 4 && groups(w) == 1);
    /* An order to one of them takes it out. */
    choose(w, units, 1);
    assert(ps2_live_world_order(w, NULL, to[0], to[1]) == 1);
    assert(units[0]->f64 == -1 && group_of(w, units[1])->count == n / 2 - 1);
    /* So does dying. */
    choose(w, units + 1, 1);
    assert(ps2_live_world_kill_selected(w) == 1);
    ticks(w, 2);
    assert(group_of(w, units[2])->count == n / 2 - 2);
    stop(w, session);
}

/* The army walks to an enemy and fights it around. */
static void check_attack(int type, int building) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    ps2_object_t *units[16], *enemy;
    float from[2], to[2], hits;
    int n = 0, t, busy = 0, id;
    ticks(w, 20);
    war(w);
    find_field(w, 27.0f, from, to);
    n += spawn(w, 1, MILITIA, 5, from, units);
    n += spawn(w, 1, ARCHER, 5, (float[2]){from[0], from[1] + 1.0f}, units + n);
    enemy = ps2_live_world_spawn_unit(w, 2, building ? HOUSE : MILITIA, to[0], to[1], 0.0f, 2);
    assert(enemy != NULL);
    id = enemy->id;
    if(!building) { /* one that moves has to be in sight */
        ps2_object_t *scout = ps2_live_world_spawn_unit(w, 1, SCOUT, to[0] + 3.0f, to[1], 0.0f, 2);
        assert(scout != NULL);
        ((ps2_behavior_slot_t *)scout->fC8)->state->f2E = 3;
        ((ps2_behavior_slot_t *)enemy->fC8)->state->f2E = 3;
        enemy->hitpoints = 400.0f;
        ticks(w, 2);
    }
    hits = enemy->hitpoints;
    choose(w, units, n);
    if(type != 0)
        assert(ps2_live_world_formation_selected(w, type) == 1);
    assert(ps2_live_world_order(w, enemy, to[0], to[1]) == n && groups(w) == 1);
    assert(group_of(w, units[0])->command == 9);
    for(t = 0; t < 3000 && ps2_func_332E60(&w->registry, id) == enemy && enemy->state == 2; ++t) {
        int now = 0;
        ticks(w, 1);
        for(int i = 0; i < n; ++i)
            now += units[i]->fCC->head != NULL && units[i]->fCC->head->action->kind == 9;
        if(now > busy) {
            busy = now;
            show("attack", units, n);
        }
    }
    printf("attack %d %d: %d ticks, %d fighting, %.0f hit points\n", type, building, t, busy,
           ps2_func_332E60(&w->registry, id) == enemy ? enemy->hitpoints : 0.0f);
    assert(hits > 0.0f && t < 3000 && busy >= 8);
    ticks(w, 200);
    assert(groups(w) == 0);
    stop(w, session);
}

/* Villagers and soldiers never mix, and villagers keep their places. */
static void check_villagers(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    ps2_object_t *units[16];
    float from[2], to[2], start_at[16][2], centre[2], size[2], first[2];
    int n;
    ticks(w, 20);
    find_field(w, 27.0f, from, to);
    n = spawn(w, 1, VILLAGER, 5, from, units);
    n += spawn(w, 1, MILITIA, 5, (float[2]){from[0], from[1] + 2.0f}, units + n);
    choose(w, units, n);
    for(int i = 0; i < n; ++i) {
        start_at[i][0] = units[i]->x;
        start_at[i][1] = units[i]->y;
    }
    extent(units, 5, first, size);
    assert(ps2_live_world_order(w, NULL, to[0], to[1]) == n && groups(w) == 1);
    assert(units[0]->f64 == -1 && units[5]->f64 != -1);
    for(int t = 0; t < 1500 && (moving(units, n) || groups(w)); ++t)
        ticks(w, 1);
    show("villagers", units, n);
    extent(units, 5, centre, size);
    for(int i = 0; i < 5; ++i)
        assert(hypotf(units[i]->x - to[0] - (start_at[i][0] - first[0]),
                      units[i]->y - to[1] - (start_at[i][1] - first[1])) < 1.5f);
    stop(w, session);
}

/* A march, an attack and a patrol go on after loading. */
static void check_saves(int type) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    ps2_object_t *units[16], *house;
    int32_t ids[16], house_id;
    float from[2], to[2], centre[2], size[2];
    int n = 0, t, turns = 0;
    ticks(w, 20);
    war(w);
    find_field(w, 27.0f, from, to);
    n += spawn(w, 1, MILITIA, 5, from, units);
    n += spawn(w, 1, ARCHER, 5, (float[2]){from[0], from[1] + 1.0f}, units + n);
    for(int i = 0; i < n; ++i)
        ids[i] = units[i]->id;
#define AGAIN() do { \
        reload(&w, &session, 77); \
        for(int i = 0; i < n; ++i) \
            assert((units[i] = ps2_func_332E60(&w->registry, ids[i])) != NULL); \
    } while(0)
    choose(w, units, n);
    if(type != 0)
        assert(ps2_live_world_formation_selected(w, type) == 1);
    assert(ps2_live_world_order(w, NULL, to[0], to[1]) == n);
    AGAIN();
    for(t = 0; t < 2400 && (groups(w) > 0 || moving(units, n)); ++t) {
        ticks(w, 1);
        if(t % 150 == 90)
            AGAIN();
    }
    extent(units, n, centre, size);
    show("loaded", units, n);
    assert(t < 2400 && fabsf(centre[0] - to[0]) < 4.0f && fabsf(centre[1] - to[1]) < 3.0f);
    choose(w, units, n);
    assert(ps2_live_world_patrol_selected(w, from[0], from[1]) == n && groups(w) == 1);
    for(t = 0; t < 4000 && turns < 3; ++t) {
        const float *goal = turns & 1 ? to : from;
        ticks(w, 1);
        if(t % 400 == 200)
            AGAIN();
        extent(units, n, centre, size);
        turns += hypotf(centre[0] - goal[0], centre[1] - goal[1]) < 4.0f;
    }
    assert(turns == 3 && groups(w) == 1);
    house = ps2_live_world_spawn_unit(w, 2, HOUSE, to[0], to[1], 0.0f, 2);
    assert(house != NULL);
    house_id = house->id;
    choose(w, units, n);
    assert(ps2_live_world_order(w, house, to[0], to[1]) == n);
    for(t = 0; t < 5000 && (house = ps2_func_332E60(&w->registry, house_id)) != NULL &&
               house->state == 2; ++t) {
        ticks(w, 1);
        if(t % 100 == 50 && t < 700)
            AGAIN();
    }
    assert(t < 5000);
    /* Villagers on their way, that may cross each other. */
    assert(spawn(w, 1, VILLAGER, 4, from, units) == 4);
    n = 4;
    for(int i = 0; i < n; ++i)
        ids[i] = units[i]->id;
    choose(w, units, n);
    assert(ps2_live_world_order(w, NULL, to[0], to[1]) == n && units[0]->f5C == n - 1);
    ticks(w, 30);
    AGAIN();
    assert(units[0]->f5C == n - 1 && ((int32_t *)units[0]->f58)[0] == ids[1]);
    for(t = 0; t < 2000 && moving(units, n); ++t)
        ticks(w, 1);
    extent(units, n, centre, size);
    assert(t < 2000 && fabsf(centre[0] - to[0]) < 2.0f);
#undef AGAIN
    stop(w, session);
}

/* A game saved before there were groups goes on as it did. */
static void check_old_rules(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(77, PS2_RULES_MARKET, &session, NULL);
    ps2_object_t *units[8];
    ps2_live_cmd_t buttons[40];
    float from[2], to[2];
    ticks(w, 20);
    find_field(w, 27.0f, from, to);
    assert(spawn(w, 1, MILITIA, 8, from, units) == 8);
    choose(w, units, 8);
    for(int i = 0, count = ps2_live_world_list_commands(w, buttons, 40); i < count; ++i)
        assert(buttons[i].kind != PS2_LIVE_CMD_FORMATION);
    assert(ps2_live_world_formation_selected(w, 4) == 0);
    assert(ps2_live_world_order(w, NULL, to[0], to[1]) == 8 && groups(w) == 0);
    assert(ps2_live_world_patrol_selected(w, to[0], to[1]) == 8 && groups(w) == 0);
    ticks(w, 100);
    assert(ps2_live_world_stop_selected(w) == 8 && groups(w) == 0);
    stop(w, session);
}

/* Orders of all kinds at random, with losses, for ten minutes. */
static void check_chaos(int seed) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(seed, PS2_RULES_CURRENT, &session, NULL);
    static const int kinds[] = {MILITIA, ARCHER, SCOUT, RAM, VILLAGER, MONK};
    static const int types[] = {2, 4, 7, 8};
    ps2_object_t *units[40];
    int32_t ids[40];
    float from[2], to[2];
    uint32_t random = (uint32_t)seed * 2654435761u;
    int n = 0, most = 0, emptied = 0;
    ticks(w, 20);
    war(w);
    find_field(w, 27.0f, from, to);
    for(int k = 0; k < 6; ++k)
        n += spawn(w, 1, kinds[k], k < 3 ? 8 : 4, (float[2]){from[0] + (float)(k % 3) * 5.0f,
                   from[1] + (float)(k / 3) * 2.0f}, units + n);
    for(int i = 0; i < n; ++i)
        ids[i] = units[i]->id;
    for(int turn = 0; turn < 240 && w->outcome == 0; ++turn) {
        ps2_object_t *chosen[40], *other = NULL;
        int count = 0, what;
        float x, y;
#define NEXT(limit) ((random = random * 1664525u + 1013904223u) >> 12) % (uint32_t)(limit)
        for(int i = 0; i < n; ++i) {
            ps2_object_t *o = ps2_func_332E60(&w->registry, ids[i]);
            if(o != NULL && o->owner == &w->players[1] && o->state == 2 && o->f1C == NULL &&
               NEXT(3) != 0)
                chosen[count++] = o;
        }
        if(count == 0)
            break;
        choose(w, chosen, count);
        what = (int)(NEXT(12));
        x = (float)(NEXT(w->map_copy.width - 2)) + 1.0f;
        y = (float)(NEXT(w->map_copy.height - 2)) + 1.0f;
        for(int tries = 0; tries < 200 && other == NULL; ++tries) {
            ps2_object_t *o = w->registry.objects[NEXT(w->registry.capacity)];
            if(o != NULL && o->master != NULL && o->state == 2 && o->master->type >= 70 &&
               o->owner->number == (what & 1 ? 1 : 2))
                other = o;
        }
        if(what < 4)
            assert(ps2_live_world_order(w, NULL, x, y) >= 0);
        else if(what < 8 && other != NULL)
            assert(ps2_live_world_order(w, other, other->x, other->y) >= 0);
        else if(what == 8)
            assert(ps2_live_world_patrol_selected(w, x, y) >= 0);
        else if(what == 9 && other != NULL)
            assert(ps2_live_world_guard_selected(w, other) >= 0);
        else if(what == 10)
            assert(ps2_live_world_stop_selected(w) >= 0);
        else
            assert(ps2_live_world_formation_selected(w, types[NEXT(4)]) >= 0);
#undef NEXT
        if(turn % 40 == 39) /* converted on the way */
            assert(ps2_live_world_change_owner(w, chosen[0], 2) >= 0);
        if(turn % 20 == 5) { /* with groups that the order left empty */
            emptied += groups(w) - used_groups(w);
            reload(&w, &session, seed);
        }
        ticks(w, 50);
        if(turn % 20 == 10)
            reload(&w, &session, seed);
        most = groups(w) > most ? groups(w) : most;
    }
    printf("chaos %d: up to %d groups, %u ms played\n", seed, most, w->world_time_ms);
    assert(most > 1 && emptied > 0);
    stop(w, session);
}

int main(int argc, char **argv) {
    static const int types[] = {0, 2, 4, 7, 8};
    FILE *archive = open_game(argc, argv);
    verbose = argc > 3;
    for(size_t i = 0; i < sizeof types / sizeof *types; ++i)
        check_march(types[i]);
    check_orders();
    check_villagers();
    for(size_t i = 0; i < sizeof types / sizeof *types; ++i)
        check_attack(types[i], i & 1);
    check_attack(0, 1);
    check_old_rules();
    for(size_t i = 0; i < sizeof types / sizeof *types; ++i)
        check_saves(types[i]);
    for(int seed = 77; seed < 80; ++seed)
        check_chaos(seed);
    ps2_los_tables_release(los_tables);
    fclose(archive);
    puts("live group tests passed");
    return 0;
}
