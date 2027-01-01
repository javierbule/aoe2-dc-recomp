/* What a player remembers of the buildings that go out of sight
 * (PS2_RULES_HEIGHTS): 1ECE10 makes the memory, 1AA560 takes it away, and what
 * nobody has begun to build is not watched (26E940, 26E9C0). */
#include "ps2_live_test_game.h"

enum { SEED = 5 };

static ps2_object_t *memory(const ps2_live_world_t *w, int player, int *count) {
    const ps2_object_list_t *list = &w->players[player].flag4_objects;
    ps2_object_t *found = NULL;
    *count = 0;
    for(int i = 0; i < list->count; ++i)
        if(list->items[i]->state < 7) {
            found = list->items[i];
            ++*count;
        }
    return found;
}

static int sees(const ps2_live_world_t *w, const ps2_object_t *o) {
    return ps2_func_197F40(o, &w->players[1]);
}

static void walk(ps2_live_world_t *w, ps2_object_t **scout, float x, float y) {
    const int32_t id = (*scout)->id;
    choose(w, scout, 1);
    assert(ps2_live_world_order(w, NULL, x, y) == 1);
    for(int i = 0; i < 60 && w->registry.objects[id] != NULL &&
                    (i < 2 || !ps2_live_world_unit_idle(w->registry.objects[id])); ++i)
        ticks(w, 10);
    *scout = w->registry.objects[id];
    assert(*scout != NULL && fabsf((*scout)->x - x) < 2.0f);
}

static void check_memory(int rules, int save) {
    const int now = rules >= PS2_RULES_HEIGHTS;
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, rules, &session, NULL);
    ps2_object_t *scout, *house, *site, *m;
    float from[2], to[2];
    int count, house_id;
    find_field(w, 24.0f, from, to);
    house = ps2_live_world_spawn_unit(w, 2, HOUSE, from[0], from[1], 0.0f, 2);
    site = ps2_live_world_spawn_unit(w, 2, HOUSE, from[0], from[1] + 3.0f, 0.0f, 0);
    scout = ps2_live_world_spawn_unit(w, 1, SCOUT, from[0] + 3.0f, from[1], 0.0f, 2);
    assert(house != NULL && site != NULL && scout != NULL);
    house_id = house->id;
    ticks(w, 4);
    assert(sees(w, house) == 0x0F && sees(w, site) == 0x0F);
    assert(memory(w, 1, &count) == NULL && ps2_live_world_pick(w, house->x, house->y, 0.5f) == house);
    walk(w, &scout, to[0], to[1]);
    assert(sees(w, house) == 0x80);
    m = memory(w, 1, &count);
    assert(count == now);
    assert(ps2_live_world_pick(w, house->x, house->y, 0.5f) == (now ? house : NULL));
    if(!now) {
        stop(w, session);
        return;
    }
    assert(m->pool_type == 0x19 && m->ghost_source == house && m->ghost_owner == 2 &&
           m->ghost_master == house->master && m->owner == &w->players[1] &&
           ps2_live_world_remembered(w, m));
    assert(memory(w, 2, &count) == NULL && count == 0); /* its owner sees it */
    { /* A route may ask it, under the id of a dead companion. */
        uint8_t doing = 9;
        assert(m->vtable->get_action_state(m, &doing) == 1 && doing == 0 &&
               m->vtable->is_path_ignored(m) == 0 && m->vtable->is_moving(m) == 0);
    }
    if(save) {
        const int scout_id = scout->id;
        reload(&w, &session, SEED);
        house = w->registry.objects[house_id];
        scout = w->registry.objects[scout_id];
        m = memory(w, 1, &count);
        assert(count == 1 && m->ghost_source == house);
    }
    /* It falls unseen: the memory stays, but nobody can be sent to it. */
    assert(ps2_live_world_destroy_object(w, house) >= 0);
    ticks(w, 400);
    assert(w->registry.objects[house_id] != house || house->state >= 3);
    m = memory(w, 1, &count);
    assert(count == 1 && m->ghost_source == NULL && ps2_live_world_remembered(w, m));
    assert(ps2_live_world_pick(w, from[0], from[1], 0.5f) == NULL);
    walk(w, &scout, from[0] + 3.0f, from[1]);
    ticks(w, 4);
    assert(memory(w, 1, &count) == NULL);
    walk(w, &scout, to[0], to[1]);
    assert(memory(w, 1, &count) == NULL);
    stop(w, session);
}

/* Coming back and leaving again and again leaves one memory each time. */
static void check_many(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, PS2_RULES_CURRENT, &session, NULL);
    ps2_object_t *scout;
    float from[2], to[2];
    int count;
    find_field(w, 24.0f, from, to);
    for(int i = 0; i < 3; ++i)
        assert(ps2_live_world_spawn_unit(w, 2, HOUSE, from[0] - 2.0f + (float)i * 2.0f, from[1],
                                         0.0f, 2) != NULL);
    scout = ps2_live_world_spawn_unit(w, 1, SCOUT, to[0], to[1], 0.0f, 2);
    ticks(w, 4);
    for(int i = 0; i < 4; ++i) {
        walk(w, &scout, from[0], from[1] + 3.0f);
        (void)memory(w, 1, &count);
        assert(count == 0);
        walk(w, &scout, to[0], to[1]);
        (void)memory(w, 1, &count);
        assert(count == 3);
    }
    stop(w, session);
}

int main(int argc, char **argv) {
    FILE *archive = open_game(argc, argv);
    check_memory(PS2_RULES_HEIGHTS - 1, 0);
    check_memory(PS2_RULES_CURRENT, 0);
    check_memory(PS2_RULES_CURRENT, 1);
    check_many();
    ps2_los_tables_release(los_tables);
    fclose(archive);
    puts("live memory: ok");
    return 0;
}
