/* 275A40: the artifact 159, the only unit of class 1, is never lost. */
#include "ps2_live_test_game.h"

enum { ARTIFACT = 159 };

static void check_masters(const ps2_live_world_t *w) {
    int found = 0;
    for(size_t i = 0; i < w->players[1].master_count; ++i) {
        const ps2_object_master_t *m = w->players[1].master[i];
        if(m != NULL && m->unit_class == 1 && m->type >= GENIE_UNIT_CREATABLE) {
            assert(m->id == ARTIFACT);
            ++found;
        }
    }
    assert(found == 1);
}

static void check_falls(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    float at[2], to[2];
    ps2_object_t *o, *soldier;
    int id;
    check_masters(w);
    find_field(w, 6.0f, at, to);
    soldier = ps2_live_world_spawn_unit(w, 1, MILITIA, to[0], to[1], 0.0f, 2);
    o = ps2_live_world_spawn_unit(w, 1, ARTIFACT, at[0], at[1], 0.0f, 2);
    assert(o != NULL && soldier != NULL);
    id = o->id;
    ticks(w, 2);
    /* Its own place is taken, by itself: the first free one of the ring. */
    assert(o->vtable->set_state(o, 3) >= 0);
    assert(o->owner == &w->players[0] && o->state == 2 && o->hitpoints == 1.0f);
    assert(fabsf(o->x - at[0]) <= 1.0f && fabsf(o->y - at[1]) <= 1.0f);
    ticks(w, 60);
    assert(ps2_func_332E60(&w->registry, id) == o && o->state == 2);
    /* Anything else falls. */
    assert(soldier->vtable->set_state(soldier, 3) >= 0 && soldier->state == 3);
    /* While a game is being made there is nothing to keep. */
    w->native_world_f31 = 2;
    assert(o->vtable->set_state(o, 3) >= 0 && o->state == 3);
    w->native_world_f31 = 0;
    stop(w, session);
}

/* Inside a transport that goes down: from the ship, to dry land. */
static void check_sinks(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    float at[2], to[2];
    ps2_object_t *o, *ship;
    int tile;
    find_field(w, 6.0f, at, to);
    ship = ps2_live_world_spawn_unit(w, 1, 545, at[0], at[1], 0.0f, 2);
    o = ps2_live_world_spawn_unit(w, 1, ARTIFACT, to[0], to[1], 0.0f, 2);
    assert(ship != NULL && o != NULL);
    for(int y = -2; y <= 2; ++y)
        for(int x = -2; x <= 2; ++x)
            w->map_copy.tiles[((int)at[1] + y) * w->map_copy.width + (int)at[0] + x].terrain = 1;
    assert(w->action_make_view.object_vtE4(o, ship, 1) >= 0 && o->f1C == ship);
    assert(o->vtable->set_state(o, 3) >= 0);
    assert(o->f1C == NULL && o->state == 2 && o->owner == &w->players[0]);
    assert(ps2_func_268530(ship) == 0);
    tile = (int)o->y * w->map_copy.width + (int)o->x;
    assert(w->map_copy.tiles[tile].terrain != 1);
    assert(fmaxf(fabsf(o->x - at[0]), fabsf(o->y - at[1])) <= 4.0f);
    stop(w, session);
}

int main(int argc, char **argv) {
    FILE *archive = open_game(argc, argv);
    check_falls();
    check_sinks();
    ps2_los_tables_release(los_tables);
    fclose(archive);
    puts("ps2 live treasure: ok");
    return 0;
}
