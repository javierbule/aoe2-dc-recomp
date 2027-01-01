/* master+172: foundations that leave another building when they are finished
 * (26C600) or change owner (26DE90). */
#include "ps2_live_test_game.h"

enum { SEED = 77 };

static int count(const ps2_live_world_t *w, int player, int id, float x, float y) {
    const ps2_object_list_t *own = &w->players[player].objects;
    int n = 0;
    for(int i = 0; i < own->count; ++i) {
        const ps2_object_t *o = own->items[i];
        n += o != NULL && o->state <= 2 && o->master->id == id && fabsf(o->x - x) < 3.0f &&
             fabsf(o->y - y) < 3.0f;
    }
    return n;
}

static ps2_object_t *one(const ps2_live_world_t *w, int player, int id, float x, float y) {
    const ps2_object_list_t *own = &w->players[player].objects;
    for(int i = 0; i < own->count; ++i)
        if(own->items[i] != NULL && own->items[i]->master->id == id &&
           own->items[i]->state <= 2 && own->items[i]->x == x && own->items[i]->y == y)
            return own->items[i];
    return NULL;
}

/* The masters that name one, and no other. */
static void check_masters(const ps2_live_world_t *w) {
    static const int16_t pairs[][2] = {{484, 109}, {487, 64}, {488, 63}, {490, 88}, {491, 88},
                                       {597, 109}, {617, 109}, {621, 109}, {665, 659}, {666, 659},
                                       {673, 667}, {674, 667}};
    size_t found = 0;
    for(size_t i = 0; i < w->players[1].master_count; ++i) {
        const ps2_object_master_t *m = w->players[1].master[i];
        if(m == NULL || m->type != GENIE_UNIT_BUILDING || m->f172 < 0)
            continue;
        assert(found < sizeof(pairs) / sizeof(pairs[0]));
        assert(m->id == pairs[found][0] && m->f172 == pairs[found][1] && m->f1B1 != 0);
        ++found;
    }
    assert(found == sizeof(pairs) / sizeof(pairs[0]));
}

static void check_finished(int id, int leaves, int parts, int rules, int by_hand) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, rules, &session, NULL);
    const int stacked = rules >= PS2_RULES_STACKED;
    float at[2], to[2];
    int foundation, before;
    ps2_object_t *o, *made;
    check_masters(w);
    find_field(w, 10.0f, at, to);
    if(id == 621)
        at[0] = floorf(at[0]), at[1] = floorf(at[1]);
    before = w->players[1].counts_b.by_id[leaves];
    o = ps2_live_world_spawn_unit(w, 1, (int16_t)id, at[0], at[1], 0.0f, 0);
    assert(o != NULL);
    foundation = o->id;
    ticks(w, 2);
    assert(count(w, 1, leaves, at[0], at[1]) == 0);
    if(by_hand) {
        assert(o->vtable->set_state(o, 2) >= 0);
    } else {
        for(int i = 0; i < 4; ++i) {
            ps2_object_t *v = ps2_live_world_spawn_unit(w, 1, VILLAGER, at[0] + 4.0f,
                                                        at[1] + (float)i, 0.0f, 2);
            assert(v != NULL && ps2_func_13A280(v, o, -1, o->x, o->y, o->z,
                                                &w->action_queue_view) >= 0);
        }
        for(int i = 0; i < 4000 && (o = ps2_func_332E60(&w->registry, foundation)) != NULL &&
                       o->state < 2; ++i)
            ticks(w, 1);
    }
    ticks(w, 40);
    made = one(w, 1, leaves, at[0], at[1]);
    if(!stacked) {
        assert(made == NULL && ps2_func_332E60(&w->registry, foundation) != NULL);
        stop(w, session);
        return;
    }
    assert(made != NULL && made->state == 2);
    assert(count(w, 1, leaves, at[0], at[1]) == 1 && count(w, 1, id, at[0], at[1]) == 0);
    assert(ps2_func_332E60(&w->registry, foundation) == NULL);
    assert(made->hitpoints == (float)made->master->hitpoints);
    assert(w->players[1].counts_b.by_id[leaves] == before + 1);
    for(int i = 0; i < 4; ++i) {
        assert((made->child[i] != NULL) == (i < parts));
        assert(made->child[i] == NULL || (made->child[i]->state == 2 && made->child[i]->f130 == made));
    }
    /* The ground still belongs to it: nothing else fits there. */
    assert(empty_site(w, HOUSE, at[0], at[1]) == 0);
    {
        const int made_id = made->id;
        reload(&w, &session, SEED);
        made = ps2_func_332E60(&w->registry, made_id);
        assert(made != NULL && made->master->id == leaves);
        /* 26DE90: nothing is stacked on what is finished. */
        assert(ps2_live_world_change_owner(w, made, 2) >= 0);
        ticks(w, 10);
        assert(count(w, 2, leaves, at[0], at[1]) == 1 && count(w, 1, leaves, at[0], at[1]) == 0);
    }
    stop(w, session);
}

/* 26DE90 with a finished foundation, which no order leaves for long. */
static void check_owner(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, PS2_RULES_CURRENT, &session, NULL);
    float at[2], to[2];
    ps2_object_t *o;
    find_field(w, 10.0f, at, to);
    o = ps2_live_world_spawn_unit(w, 1, 487, at[0], at[1], 0.0f, 2);
    assert(o != NULL && ps2_live_world_change_owner(w, o, 2) >= 0);
    ticks(w, 4);
    assert(count(w, 2, 64, at[0], at[1]) == 1 && count(w, 1, 64, at[0], at[1]) == 0);
    stop(w, session);
}

int main(int argc, char **argv) {
    FILE *archive = open_game(argc, argv);
    check_finished(621, 109, 3, PS2_RULES_PERSONALITY, 1);
    check_finished(621, 109, 3, PS2_RULES_CURRENT, 1);
    check_finished(621, 109, 3, PS2_RULES_CURRENT, 0);
    check_finished(487, 64, 2, PS2_RULES_CURRENT, 1);
    check_finished(487, 64, 2, PS2_RULES_CURRENT, 0);
    check_finished(488, 63, 2, PS2_RULES_CURRENT, 0);
    check_owner();
    ps2_los_tables_release(los_tables);
    fclose(archive);
    puts("ps2 live stacked: ok");
    return 0;
}
