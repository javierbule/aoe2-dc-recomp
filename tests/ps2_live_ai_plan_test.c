/* What computers plan to build (283A10): attempts, waits and failures. */
#include "ps2_live_test_game.h"

#include "ps2_ai.h"
#include "ps2_ai_plan.h"
#include "ps2_ai_script.h"
#include "ps2_ai_site.h"

enum { SEED = 5, WALL = 117, MILL = 68, BARRACKS = 12 };

static ps2_ai_player_t *quiet(ps2_live_world_t *w) {
    ps2_ai_player_t *ai = w->ai_players[2];
    for(int i = 0; i < ai->rule_count; ++i)
        ai->rules[i].disabled = 1;
    for(int i = 0; i < 4; ++i)
        w->players[2].resources[i] = 5000.0f;
    ai->plan->count = 0;
    return ai;
}

static const ps2_ai_plan_item_t *item_of(const ps2_ai_player_t *ai, int type) {
    for(int i = 0; i < ai->plan->count; ++i)
        if(ai->plan->item[i].type == type)
            return &ai->plan->item[i];
    return NULL;
}

/* How many calls pass between two answers with this item once it waits. */
static void check_list(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, PS2_RULES_CURRENT, &session, NULL);
    ps2_ai_player_t *ai = quiet(w);
    const ps2_ai_plan_item_t *item;
    static const int types[2] = {HOUSE, MILL}, waits[2] = {25, 150}, back[2] = {25, 1};
    for(int k = 0; k < 2; ++k) {
        int n;
        ai->plan->count = 0;
        assert(ps2_ai_plan_add(ai, types[k], 0) == 1 && ps2_ai_plan_add(ai, types[k], 0) == 0);
        assert(ps2_ai_plan_waiting(ai, types[k]) && !ps2_ai_plan_waiting(ai, BARRACKS));
        for(n = 1; n <= 25; ++n) {
            item = ps2_ai_plan_next(w, ai);
            assert(item != NULL && item->attempts == n && !item->skip);
        }
        assert(ps2_ai_plan_next(w, ai) == NULL); /* the 26th */
        assert(ai->plan->item[0].skip && ai->plan->item[0].attempts == waits[k]);
        for(n = 0; n < waits[k]; ++n)
            assert(ps2_ai_plan_next(w, ai) == NULL);
        assert(ai->plan->item[0].skip && ai->plan->item[0].attempts == 0);
        /* The camps come back for one attempt only, the others for all. */
        for(n = 0; (item = ps2_ai_plan_next(w, ai)) != NULL; ++n)
            assert(!item->skip);
        assert(n == back[k] && ai->plan->item[0].skip);
    }
    /* The one that was tried goes behind the rest. */
    ai->plan->count = 0;
    ps2_ai_plan_add(ai, HOUSE, 0);
    ps2_ai_plan_add(ai, MILL, 0);
    ps2_ai_plan_add(ai, BARRACKS, 0);
    assert(ps2_ai_plan_next(w, ai)->type == HOUSE);
    assert(ps2_ai_plan_next(w, ai)->type == MILL);
    assert(ps2_ai_plan_next(w, ai)->type == BARRACKS);
    assert(ps2_ai_plan_next(w, ai)->type == HOUSE);
    /* Without wood each turn counts as an attempt of all of them. */
    w->players[2].resources[1] = 0.0f;
    assert(ps2_ai_plan_next(w, ai) == NULL);
    assert(item_of(ai, HOUSE)->attempts == 3 && item_of(ai, MILL)->attempts == 2);
    w->players[2].resources[1] = 5000.0f;
    ai->plan->item[0].going = 1;
    assert(ps2_ai_plan_next(w, ai)->type != ai->plan->item[0].type);
    stop(w, session);
    w = start(SEED, PS2_RULES_STACKED, &session, NULL);
    assert(w->ai_players[2]->plan == NULL);
    ticks(w, 200);
    stop(w, session);
}

static ps2_object_t *foundation(ps2_live_world_t *w, int uid) {
    const ps2_object_list_t *own = &w->players[2].objects;
    for(int i = 0; i < own->count; ++i)
        if(own->items[i] != NULL && own->items[i]->f178 == uid && own->items[i]->state < 3)
            return own->items[i];
    return NULL;
}

static void check_built(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, PS2_RULES_CURRENT, &session, NULL);
    ps2_ai_player_t *ai = quiet(w);
    ps2_object_t *b = NULL;
    int32_t id;
    ps2_ai_plan_add(ai, HOUSE, 0);
    for(int i = 0; i < 4000 && b == NULL; ++i) {
        ticks(w, 1);
        b = foundation(w, ai->plan->last_uid);
    }
    assert(b != NULL && b->master->id == HOUSE && b->state == 0);
    assert(item_of(ai, HOUSE)->going && ps2_ai_plan_builders(w, ai) == 1);
    id = b->id;
    reload(&w, &session, SEED);
    ai = w->ai_players[2];
    for(int i = 0; i < ai->rule_count; ++i)
        ai->rules[i].disabled = 1;
    assert(ai->plan->count == 1 && ai->plan->item[0].going && ai->plan->item[0].type == HOUSE);
    b = ps2_func_332E60(&w->registry, id);
    assert(b != NULL && b->f178 == ai->plan->item[0].uid);
    for(int i = 0; i < 4000 && b->state != 2; ++i)
        ticks(w, 1);
    assert(b->state == 2 && ai->plan->count == 0);
    /* Losing it later does not bring it back. */
    assert(ps2_live_world_destroy(w, b) >= 0);
    ticks(w, 40);
    assert(ai->plan->count == 0);
    stop(w, session);
}

/* 2BA570: nobody gets to a foundation behind walls, so it goes, its wood comes
 * back and the place is written down. */
static void check_unreachable(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, PS2_RULES_CURRENT, &session, NULL);
    ps2_ai_player_t *ai = quiet(w);
    float at[2], to[2], wood;
    ps2_object_t *b, *v;
    int32_t id;
    int x, y, failed = 0;
    float most = 0.0f;
    find_field(w, 9.0f, at, to);
    at[0] = floorf(at[0]);
    at[1] = floorf(at[1]);
    x = (int)at[0];
    y = (int)at[1];
    v = ps2_live_world_spawn_unit(w, 2, VILLAGER, at[0] + 7.0f, at[1], 0.0f, 2);
    b = ps2_live_world_spawn_unit(w, 2, HOUSE, at[0], at[1], 0.0f, 0);
    assert(b != NULL && v != NULL);
    id = b->id;
    for(int i = -3; i <= 2; ++i)
        for(int k = -3; k <= 2; ++k)
            if(i == -3 || i == 2 || k == -3 || k == 2)
                assert(ps2_live_world_spawn_unit(w, 1, WALL, (float)(x + i) + 0.5f,
                                                 (float)(y + k) + 0.5f, 0.0f, 2) != NULL);
    ps2_ai_plan_add(ai, HOUSE, 0);
    ai->plan->item[0].going = 1;
    b->f178 = ai->plan->item[0].uid;
    ps2_ai_site_remember(ai, HOUSE, x, y, PS2_AI_PLACE_BUILT);
    wood = w->players[2].resources[1];
    /* The same turn starts it again somewhere else. */
    for(int i = 0; i < 6000 && ps2_func_332E60(&w->registry, id) != NULL; ++i) {
        ticks(w, 1);
        if(w->players[2].resources[1] > most)
            most = w->players[2].resources[1];
    }
    assert(ps2_func_332E60(&w->registry, id) == NULL);
    assert(most >= wood && ai->plan->count == 1 && ai->plan->item[0].attempts == 1);
    b = foundation(w, ai->plan->item[0].uid);
    assert(b == NULL || (int)b->x != x || (int)b->y != y);
    for(int i = 0; i < PS2_AI_PLACES; ++i)
        failed |= ai->sites->place[i].state == PS2_AI_PLACE_FAILED &&
                  ai->sites->place[i].master == HOUSE && ai->sites->place[i].x == x &&
                  ai->sites->place[i].y == y;
    assert(failed);
    for(int i = 0; i < 6000 && ai->plan->count > 0; ++i)
        ticks(w, 1);
    assert(ai->plan->count == 0);
    stop(w, session);
}

/* 284410 with each answer to an order to build. */
static void check_blocker(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, PS2_RULES_CURRENT, &session, NULL);
    ps2_ai_player_t *ai = quiet(w);
    float at[2], to[2];
    ps2_object_t *v;
    find_field(w, 12.0f, at, to);
    v = ps2_live_world_spawn_unit(w, 2, VILLAGER, at[0] + 0.3f, at[1], 0.0f, 2);
    assert(v != NULL);
    ps2_ai_plan_add(ai, HOUSE, 0);
    ai->plan->item[0].going = 1;
    /* 6, a unit in the way: the PS2 leaves it where it is. */
    assert(w->players[2].vtable->notify_location(&w->players[2], 6, v->id, 0,
                                                 ai->plan->item[0].uid, -1, at[0], at[1]) >= 0);
    assert(!ai->plan->item[0].going);
    assert(v->fCC->head == NULL || v->fCC->head->action->kind != 1);
    ai->plan->item[0].going = 1;
    assert(w->players[2].vtable->notify_location(&w->players[2], 8, v->id, 0,
                                                 ai->plan->item[0].uid, -1, at[0], at[1]) >= 0);
    assert(!ai->plan->item[0].going);
    for(int i = 0; i < 80 && fabsf(v->x - at[0]) < 1.5f && fabsf(v->y - at[1]) < 1.5f; ++i)
        ticks(w, 1);
    assert(fabsf(v->x - at[0]) >= 1.5f || fabsf(v->y - at[1]) >= 1.5f);
    stop(w, session);
}

/* 29B680 in steps gives the place it gives at once. */
static void check_steps(void) {
    static const int16_t types[] = {HOUSE, MILL, 562, 584, 50, BARRACKS, 79, 598, 276, 109};
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, PS2_RULES_CURRENT, &session, NULL);
    ps2_ai_player_t *ai = quiet(w);
    int longest = 0, places = 0;
    ticks(w, 1500);
    for(size_t i = 0; i < sizeof types / sizeof *types; ++i)
        for(int tiles = 1; tiles <= 8000; tiles *= 20) {
            float once[2] = {0.0f, 0.0f}, slow[2] = {0.0f, 0.0f};
            ps2_ai_search_t *search;
            int a, b, steps = 0;
            uint32_t after;
            ps2_ai_sites_t before = *ai->sites;
            ps2_func_119858(1234);
            a = ps2_ai_site_find(w, ai, types[i], NULL, 3, &once[0], &once[1]);
            after = ps2_random_get_state();
            *ai->sites = before;
            ps2_func_119858(1234);
            b = ps2_ai_site_begin(w, ai, types[i], NULL, 3, &search);
            while(b == 1 && (b = ps2_ai_site_step(search, tiles, &slow[0], &slow[1])) == 2) {
                ++steps;
                b = 1;
            }
            ps2_ai_site_end(search);
            assert(a == b && once[0] == slow[0] && once[1] == slow[1]);
            assert(ps2_random_get_state() == after);
            *ai->sites = before;
            places += a == 1;
            longest = steps > longest ? steps : longest;
        }
    assert(places >= 20 && longest > 50);
    /* In a game: it goes on by itself, also after loading. */
    ai->plan->count = 0;
    ps2_ai_plan_add(ai, HOUSE, 0);
    for(int i = 0; i < 400 && !ai->plan->looking; ++i)
        ticks(w, 1);
    assert(ai->plan->looking == ai->plan->item[0].uid && ai->plan->search != NULL);
    reload(&w, &session, SEED);
    ai = w->ai_players[2];
    for(int i = 0; i < ai->rule_count; ++i)
        ai->rules[i].disabled = 1;
    assert(ai->plan->looking == ai->plan->item[0].uid && ai->plan->search == NULL);
    for(int i = 0; i < 40 && ai->plan->looking; ++i)
        ticks(w, 1);
    assert(!ai->plan->looking && ai->plan->item[0].going);
    stop(w, session);
}

int main(int argc, char **argv) {
    FILE *archive = open_game(argc, argv);
    check_list();
    check_built();
    check_unreachable();
    check_blocker();
    check_steps();
    ps2_los_tables_release(los_tables);
    fclose(archive);
    puts("ps2 live ai plan: ok");
    return 0;
}
