/* What a computer does when the world tells it something (2E2510): 68 a blocked
 * exit, 207 a transport that cannot unload, 88 a site that somebody else took;
 * and what it knows without seeing it, 6C and 20D. PS2_RULES_HEIGHTS. */
#include "ps2_live_test_game.h"
#include "ps2_ai_script.h"
#include "ps2_ai_units.h"

enum { SEED = 5, BARRACKS = 12, WONDER = 0x114, TRANSPORT = 545, WALK = 0x2C6, BEACH = 2 };

static ps2_behavior_state_t *mind(const ps2_object_t *unit) {
    return ((ps2_behavior_slot_t *)unit->fC8)->state;
}

static void tell(ps2_live_world_t *w, int sender, int event, int value) {
    ps2_object_player_t *p = &w->players[2];
    assert(p->vtable->notify_event(p, sender, 2, event, value, 0, 0) == 1);
}

static int walks(const ps2_object_t *unit) {
    return mind(unit)->f44[0] == WALK;
}

static void beach(ps2_live_world_t *w, const float at[2]) {
    w->map_copy.tiles[(int)at[1] * w->map_copy.width + (int)at[0]].terrain = BEACH;
}

/* Those next to a building or a ship step away; the others stay. */
static void check_room(int rules, int ship, int save) {
    const int now = rules >= PS2_RULES_HEIGHTS;
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, rules, &session, NULL);
    ps2_object_t *from, *unit[3]; /* near, far and a villager */
    int32_t id[4];
    float at[2], to[2], x, y;
    find_field(w, 9.0f, at, to);
    assert(w->ai_players[2] != NULL);
    ticks(w, 85);
    if(ship)
        beach(w, at);
    from = ps2_live_world_spawn_unit(w, 2, ship ? TRANSPORT : BARRACKS, at[0], at[1], 0.0f, 2);
    unit[0] = ps2_live_world_spawn_unit(w, 2, MILITIA, at[0] + (ship ? 1.5f : 3.0f), at[1], 0.0f, 2);
    unit[1] = ps2_live_world_spawn_unit(w, 2, MILITIA, at[0] + 8.0f, at[1], 0.0f, 2);
    unit[2] = ps2_live_world_spawn_unit(w, 2, VILLAGER, at[0], at[1] + (ship ? 1.5f : 3.0f), 0.0f, 2);
    assert(from != NULL && unit[0] != NULL && unit[1] != NULL && unit[2] != NULL);
    x = unit[0]->x;
    y = unit[2]->y;
    for(int i = 0; i < 2; ++i)
        tell(w, ship ? from->id : 2, ship ? 0x207 : 0x68, ship ? 0 : from->id);
    assert(w->ai_notices.count == now);
    id[3] = from->id;
    for(int i = 0; i < 3; ++i)
        id[i] = unit[i]->id;
    if(save)
        reload(&w, &session, SEED);
    if(save && ship)
        beach(w, at);
    ticks(w, 1);
    from = w->registry.objects[id[3]];
    for(int i = 0; i < 3; ++i)
        unit[i] = w->registry.objects[id[i]];
    assert(w->ai_notices.count == 0);
    assert(walks(unit[0]) == now && !walks(unit[1]) && walks(unit[2]) == (now && ship));
    if(now) {
        /* Not again before three seconds. */
        const uint32_t when = ship ? w->ai_notices.beach_ms[2] : w->ai_notices.exit_ms[2];
        assert(when == w->world_time_ms);
        if(save)
            reload(&w, &session, SEED), from = w->registry.objects[id[3]];
        tell(w, ship ? from->id : 2, ship ? 0x207 : 0x68, ship ? 0 : from->id);
        ticks(w, 8);
        assert((ship ? w->ai_notices.beach_ms[2] : w->ai_notices.exit_ms[2]) == when);
        assert(w->registry.objects[id[0]]->x > x + 0.2f);
        assert(!ship || w->registry.objects[id[2]]->y > y + 0.2f);
    }
    stop(w, session);
}

/* The builder of a site that somebody else took gives it up. */
static void check_site(int rules) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, rules, &session, NULL);
    ps2_object_t *villager, *site, *mine;
    float at[2], to[2];
    find_field(w, 9.0f, at, to);
    villager = ps2_live_world_spawn_unit(w, 2, VILLAGER, at[0] + 3.0f, at[1], 0.0f, 2);
    site = ps2_live_world_spawn_unit(w, 2, HOUSE, at[0], at[1], 0.0f, 0);
    mine = ps2_live_world_spawn_unit(w, 1, HOUSE, at[0] + 7.0f, at[1], 0.0f, 0);
    assert(villager != NULL && site != NULL && mine != NULL);
    mind(villager)->f44[3] = mine->id; /* nobody deletes what is not theirs */
    tell(w, 2, 0x88, villager->id);
    ticks(w, 1);
    assert(mine->state == 0 && mine->hitpoints >= 1.0f && site->state == 0);
    mind(villager)->f44[3] = site->id;
    tell(w, 2, 0x88, villager->id);
    ticks(w, 1);
    assert((site->state != 0 || site->hitpoints < 1.0f) == (rules >= PS2_RULES_HEIGHTS));
    stop(w, session);
}

/* What is known without having seen it. */
static void check_knowledge(int rules) {
    const int now = rules >= PS2_RULES_HEIGHTS;
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, rules, &session, NULL);
    ps2_object_t *wonder, *house;
    float at[2], to[2];
    find_field(w, 9.0f, at, to);
    house = ps2_live_world_spawn_unit(w, 1, HOUSE, at[0], at[1], 0.0f, 0);
    wonder = ps2_live_world_spawn_unit(w, 1, WONDER, at[0] + 5.0f, at[1], 0.0f, 0);
    assert(house != NULL && wonder != NULL);
    ticks(w, 1);
    assert(!ps2_ai_units_seen(w, 2, (int)at[0], (int)at[1]) && !ps2_ai_units_knows(w, 2, house));
    assert(!ps2_ai_units_knows(w, 2, wonder)); /* nobody has begun it in the new rules */
    ps2_func_26AD60(wonder, 0x800);
    ps2_func_26AD60(house, 0x800);
    assert(ps2_ai_units_knows(w, 2, wonder) == now && !ps2_ai_units_knows(w, 2, house));
    stop(w, session);
}

int main(int argc, char **argv) {
    FILE *archive = open_game(argc, argv);
    for(int rules = PS2_RULES_HEIGHTS - 1; rules <= PS2_RULES_CURRENT; ++rules) {
        check_room(rules, 0, 0);
        check_room(rules, 1, 0);
        check_site(rules);
        check_knowledge(rules);
    }
    check_room(PS2_RULES_CURRENT, 0, 1);
    check_room(PS2_RULES_CURRENT, 1, 1);
    ps2_los_tables_release(los_tables);
    fclose(archive);
    puts("live ai notices: ok");
    return 0;
}
