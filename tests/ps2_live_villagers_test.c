/* 2C4A80 of the villagers (PS2_RULES_HEIGHTS): from a finished building to the
 * next site, and back to gathering when more of the same comes into sight.
 * 14CAC0: units that go back to following or guarding somebody. And what nobody
 * has begun to build (26E940, 26E9C0, 271220, 2D68F0): it is in nobody's way. */
#include "ps2_live_test_game.h"

enum { BUSH = 59, TOWN_CENTER = 109, GALLEY = 539, BOAR = 48, HUNTER = 122, SEED = 5, BUILT = 2, FOLLOW = 0x2C8, GUARD = 0x2BD };

static ps2_behavior_state_t *mind(const ps2_object_t *unit) {
    return ((ps2_behavior_slot_t *)unit->fC8)->state;
}

static void check_sites(int rules) {
    const int now = rules >= PS2_RULES_HEIGHTS;
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, rules, &session, NULL);
    ps2_object_t *villager, *first, *second;
    float from[2], to[2];
    find_field(w, 9.0f, from, to);
    villager = ps2_live_world_spawn_unit(w, 1, VILLAGER, from[0] + 4.0f, from[1] + 3.0f, 0.0f, 2);
    first = ps2_live_world_spawn_unit(w, 1, HOUSE, from[0] + 1.0f, from[1], 0.0f, 0);
    second = ps2_live_world_spawn_unit(w, 1, HOUSE, from[0] + 4.0f, from[1], 0.0f, 0);
    assert(villager != NULL && first != NULL && second != NULL);
    ticks(w, 4);
    choose(w, &villager, 1);
    assert(ps2_live_world_order(w, first, first->x, first->y) == 1);
    for(int i = 0; i < 100 && first->state != BUILT; ++i)
        ticks(w, 10);
    assert(first->state == BUILT && second->state == 0);
    for(int i = 0; i < 100 && second->state != BUILT; ++i)
        ticks(w, 10);
    assert((second->state == BUILT) == now);
    ticks(w, 20);
    assert(!now || ps2_live_world_unit_idle(villager));
    stop(w, session);
}

static void check_gather(int rules) {
    const int now = rules >= PS2_RULES_HEIGHTS;
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, rules, &session, NULL);
    ps2_object_t *villager, *near, *far;
    float from[2], to[2], food;
    find_field(w, 14.0f, from, to);
    villager = ps2_live_world_spawn_unit(w, 1, VILLAGER, from[0] + 4.0f, from[1] + 3.0f, 0.0f, 2);
    near = ps2_live_world_spawn_unit(w, 0, BUSH, from[0] + 1.0f, from[1], 0.0f, 2);
    far = ps2_live_world_spawn_unit(w, 0, BUSH, from[0] + 9.0f, from[1], 0.0f, 2);
    assert(ps2_live_world_spawn_unit(w, 1, TOWN_CENTER, from[0] - 4.0f, from[1] + 3.0f, 0.0f, 2) != NULL);
    assert(villager != NULL && near != NULL && far != NULL);
    ticks(w, 4);
    near->carried_amount = 3.0f;
    choose(w, &villager, 1);
    assert(ps2_live_world_order(w, near, near->x, near->y) == 1);
    ticks(w, 700); /* the little there was is taken home; the other is unseen */
    food = far->carried_amount;
    assert(ps2_live_world_spawn_unit(w, 1, SCOUT, from[0] + 11.0f, from[1] + 3.0f, 0.0f, 2) != NULL);
    ticks(w, 900);
    assert((far->carried_amount < food) == now);
    stop(w, session);
}

/* An order kept in the mind while something else was done. */
static void check_resume(int16_t order) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, PS2_RULES_CURRENT, &session, NULL);
    ps2_object_t *unit, *leader;
    ps2_behavior_state_t *state;
    float from[2], to[2], pos[4] = {0.0f, 0.0f, 0.0f, 2.0f};
    find_field(w, 9.0f, from, to);
    unit = ps2_live_world_spawn_unit(w, 1, MILITIA, from[0], from[1], 0.0f, 2);
    leader = ps2_live_world_spawn_unit(w, 1, ARCHER, to[0], to[1], 0.0f, 2);
    assert(unit != NULL && leader != NULL);
    ticks(w, 4);
    state = mind(unit);
    pos[0] = leader->x;
    pos[1] = leader->y;
    assert(ps2_func_150920(state, pos, (int16_t)unit->id, order, (int16_t)leader->id, 0, -1) == 1);
    state->f44[0] = state->f44[2] = -1;
    for(int i = 0; i < 100 && state->f44[0] != order; ++i)
        ticks(w, 1);
    assert(state->f44[0] == order && state->f44[3] == leader->id);
    ticks(w, 400);
    if(order == FOLLOW)
        assert(fabsf(unit->x - leader->x) < 5.0f);
    stop(w, session);
}

static int walkable(ps2_live_world_t *w, const ps2_object_t *unit, float x, float y) {
    const int r = ps2_func_1DD7E0(unit, &w->point_query_view, x, y);
    assert(r >= 0);
    return r;
}

static void check_foundation(int rules) {
    const int now = rules >= PS2_RULES_HEIGHTS;
    int paid_back = 0;
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, rules, &session, NULL);
    ps2_object_t *villager, *enemy, *mine, *theirs;
    float from[2], to[2], x, y, wood;
    int16_t id[4];
    find_field(w, 9.0f, from, to);
    x = from[0] + 4.0f;
    y = from[1];
    villager = ps2_live_world_spawn_unit(w, 1, VILLAGER, x + 3.0f, y + 3.0f, 0.0f, 2);
    enemy = ps2_live_world_spawn_unit(w, 2, MILITIA, x, y + 0.2f, 0.0f, 2);
    mine = ps2_live_world_spawn_unit(w, 1, HOUSE, x, y, 0.0f, 0);
    assert(villager != NULL && enemy != NULL && mine != NULL);
    ticks(w, 4);
    assert(walkable(w, villager, x - 0.6f, y) == now);
    assert(ps2_live_world_site_clear(w, HOUSE, x + 1.5f, y) == 0); /* one's own is */
    if(!now) {
        stop(w, session);
        return;
    }
    theirs = ps2_live_world_spawn_unit(w, 2, HOUSE, x + 1.5f, y, 0.0f, 0);
    assert(theirs != NULL);
    id[0] = villager->id, id[1] = enemy->id, id[2] = mine->id, id[3] = theirs->id;
    if(rules == PS2_RULES_CURRENT) {
        reload(&w, &session, SEED);
        villager = w->registry.objects[id[0]], enemy = w->registry.objects[id[1]];
        mine = w->registry.objects[id[2]], theirs = w->registry.objects[id[3]];
        assert(ps2_func_26AD20(mine, 0x800) && walkable(w, villager, x - 0.6f, y) == 1);
    }
    wood = w->players[2].resources[1];
    choose(w, &villager, 1);
    assert(ps2_live_world_order(w, mine, mine->x, mine->y) == 1);
    for(int i = 0; i < 400 && ps2_func_26AD20(mine, 0x800); ++i) {
        ticks(w, 1);
        paid_back |= w->players[2].resources[1] > wood; /* the computer builds as well */
        wood = w->players[2].resources[1];
    }
    /* Who stood there left before the first blow, and what overlapped is gone. */
    assert(!ps2_func_26AD20(mine, 0x800) && mine->state == 0 && mine->construction > 0.0f);
    assert(fabsf(enemy->x - x) >= mine->master->size_x || fabsf(enemy->y - y) >= mine->master->size_y);
    assert(walkable(w, villager, x - 0.6f, y) == 0);
    ticks(w, 4);
    assert(w->registry.objects[id[3]] == NULL || w->registry.objects[id[3]]->state >= 7);
    assert(paid_back || w->players[2].resources[1] > wood);
    stop(w, session);
}

/* 14B320: a computer's soldier under the fire of a ship takes the idle ones along. */
static void check_flee(int rules) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, rules, &session, NULL);
    ps2_object_t *hit, *idle, *ship;
    float from[2], to[2], x;
    find_field(w, 9.0f, from, to);
    ship = ps2_live_world_spawn_unit(w, 1, GALLEY, from[0], from[1], 0.0f, 2);
    hit = ps2_live_world_spawn_unit(w, 2, MONK, from[0] + 4.0f, from[1], 0.0f, 2);
    idle = ps2_live_world_spawn_unit(w, 2, MONK, from[0] + 6.0f, from[1] + 0.5f, 0.0f, 2);
    assert(ship != NULL && hit != NULL && idle != NULL);
    war(w);
    choose(w, &ship, 1);
    assert(ps2_live_world_order(w, hit, hit->x, hit->y) == 1);
    for(int i = 0; i < 200 && mind(hit)->fA8 == 0; ++i)
        ticks(w, 1);
    assert(mind(hit)->fA8 > 0 && hit->state == 2);
    w->players[2].resource_f00 = 1;
    mind(idle)->f44[2] = -1;
    x = idle->x;
    assert(ps2_live_world_flee(w, hit) >= 0);
    ticks(w, 20);
    assert((idle->x > x + 0.3f) == (rules >= PS2_RULES_HEIGHTS));
    stop(w, session);
}

/* The hunters of a computer step back between shots; those of a player do not. */
static float hunt(int computer) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, PS2_RULES_CURRENT, &session, NULL);
    ps2_object_t *hunter, *boar;
    float from[2], to[2], far = 0.0f;
    find_field(w, 14.0f, from, to);
    assert(ps2_live_world_spawn_unit(w, 1, TOWN_CENTER, from[0] - 2.0f, from[1], 0.0f, 2) != NULL);
    hunter = ps2_live_world_spawn_unit(w, 1, VILLAGER, from[0] + 10.8f, from[1], 0.0f, 2);
    boar = ps2_live_world_spawn_unit(w, 0, BOAR, from[0] + 12.0f, from[1], 0.0f, 2);
    assert(hunter != NULL && boar != NULL);
    boar->hitpoints = 40.0f;
    ticks(w, 4);
    w->players[1].resource_f00 = computer;
    choose(w, &hunter, 1);
    assert(ps2_live_world_order(w, boar, boar->x, boar->y) == 1);
    for(int i = 0; i < 2400 && hunter->state == 2; ++i) {
        ticks(w, 1);
        if(boar->state == 2 && hunter->master->id == HUNTER && mind(hunter)->f44[2] == 0x262)
            far += 1.0f;
    }
    assert(hunter->state != 2 || boar->state != 2);
    stop(w, session);
    return far;
}

/* A step of less than a tile is a step too: whoever stands where a building is
 * going to be gets out of it, and it is built. */
static void check_short_step(int rules, int soldier) {
    const int now = rules >= PS2_RULES_HEIGHTS;
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, rules, &session, NULL);
    ps2_object_t *man, *other, *site;
    float at[2], to[2], x;
    find_field(w, 9.0f, at, to);
    man = ps2_live_world_spawn_unit(w, 1, VILLAGER, at[0] - 0.2f, at[1] - 0.4f, 0.0f, 2);
    assert(man != NULL);
    ticks(w, 4);
    x = man->x;
    ps2_live_world_select(w, man, 0);
    assert(ps2_live_world_order(w, NULL, x + 0.7f, man->y) == 1);
    ticks(w, 40);
    assert(now ? fabsf(man->x - x - 0.7f) < 0.2f : man->x == x);
    if(now) {
        other = !soldier ? NULL :
            ps2_live_world_spawn_unit(w, 1, 74, at[0] + 4.0f, at[1] + 0.1f, 0.0f, 2);
        site = ps2_live_world_spawn_unit(w, 1, 117, at[0] + 4.0f, at[1], 0.0f, 0);
        assert(site != NULL && (!soldier || other != NULL));
        if(!soldier) {
            assert(ps2_live_world_order(w, NULL, site->x - 0.2f, site->y - 0.1f) == 1);
            ticks(w, 200);
            assert(fabsf(man->x - site->x) < 0.5f && fabsf(man->y - site->y) < 0.5f);
        }
        assert(ps2_live_world_order(w, site, site->x, site->y) == 1);
        ticks(w, 1200);
        assert(site->state == 2);
    }
    stop(w, session);
}

/* 348930: a building without a behaviour here, whose target is gone from the
 * world, ends the order. */
static void check_building_lost_target(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, PS2_RULES_CURRENT, &session, NULL);
    ps2_object_t *castle, *enemy;
    ps2_action_state_t *act = NULL;
    float at[2], to[2];
    find_field(w, 9.0f, at, to);
    castle = ps2_live_world_spawn_unit(w, 1, 33, at[0], at[1], 0.0f, 2);
    enemy = ps2_live_world_spawn_unit(w, 2, 74, at[0] + 4.0f, at[1], 0.0f, 2);
    assert(castle != NULL && enemy != NULL && castle->fC8 == NULL);
    ticks(w, 4);
    ps2_live_world_select(w, castle, 0);
    ps2_live_world_order(w, enemy, enemy->x, enemy->y);
    for(int i = 0; i < 100 && act == NULL; ++i) {
        act = castle->fCC != NULL && castle->fCC->head != NULL ? castle->fCC->head->action : NULL;
        if(act != NULL && (act->kind != 9 || act->target == NULL))
            act = NULL;
        if(act == NULL)
            ticks(w, 1);
    }
    assert(act != NULL);
    act->target = NULL;   /* its id stays */
    ticks(w, 200);
    stop(w, session);
}

/* 2C4A80: with no other site, a computer's builder drops the building task when
 * it is told to look for one (0x202); a person's keeps it. */
static void check_no_more_sites(int player) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, PS2_RULES_CURRENT, &session, NULL);
    ps2_object_t *man;
    float at[2], to[2];
    find_field(w, 9.0f, at, to);
    man = ps2_live_world_spawn_unit(w, player, VILLAGER, at[0], at[1], 0.0f, 2);
    assert(man != NULL && (man->owner->resource_f00 != 0) == (player == 2));
    mind(man)->f44[2] = 0x25A;
    mind(man)->f44[3] = -1;
    assert(man->vtable->notify_event(man, man->id, man->id, 0x202, 0x25A, 0, 0) >= 0);
    for(int i = 0; i < 3 && mind(man)->f44[2] == 0x25A; ++i)
        ticks(w, 1);
    assert((mind(man)->f44[2] == 0x25A) == (player == 1));
    stop(w, session);
}

/* 2E4140: an upgrade of a player that has an ally's archer in a tower. */
static void check_upgrade_with_ally_inside(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, PS2_RULES_CURRENT, &session, NULL);
    ps2_object_t *tower, *archer, *own;
    float at[2], to[2], arrows;
    find_field(w, 9.0f, at, to);
    assert(ps2_live_world_set_stance(w, 1, 2, 0) >= 0 && ps2_live_world_set_stance(w, 2, 1, 0) >= 0);
    tower = ps2_live_world_spawn_unit(w, 1, 79, at[0], at[1], 0.0f, 2);
    archer = ps2_live_world_spawn_unit(w, 2, 4, at[0] + 1.5f, at[1], 0.0f, 2);
    own = ps2_live_world_spawn_unit(w, 1, 74, at[0] + 5.0f, at[1], 0.0f, 2);
    assert(tower != NULL && archer != NULL && own != NULL);
    assert(ps2_live_world_garrison_unit(w, archer, tower) >= 0);
    for(int i = 0; i < 200 && archer->f1C == NULL; ++i)
        ticks(w, 1);
    assert(archer->f1C == tower);
    arrows = tower->f120;
    assert(ps2_live_world_upgrade_unit(w, 1, 74, 75) >= 0);
    assert(own->master->id == 75 || own->master->hitpoints > 40);
    assert(fabsf(tower->f120 - arrows) < 0.001f);
    stop(w, session);
}

int main(int argc, char **argv) {
    FILE *archive = open_game(argc, argv);
    check_sites(PS2_RULES_PERSONALITY);
    check_sites(PS2_RULES_CURRENT);
    check_gather(PS2_RULES_PERSONALITY);
    check_gather(PS2_RULES_CURRENT);
    check_foundation(PS2_RULES_PERSONALITY);
    check_foundation(PS2_RULES_CURRENT);
    check_flee(PS2_RULES_PERSONALITY);
    check_flee(PS2_RULES_CURRENT);
    assert(hunt(0) == 0.0f && hunt(1) > 0.0f);
    check_resume(FOLLOW);
    check_resume(GUARD);
    check_short_step(PS2_RULES_HEIGHTS - 1, 0);
    check_short_step(PS2_RULES_CURRENT, 0);
    check_short_step(PS2_RULES_CURRENT, 1);
    check_building_lost_target();
    check_upgrade_with_ally_inside();
    check_no_more_sites(1);
    check_no_more_sites(2);
    ps2_los_tables_release(los_tables);
    fclose(archive);
    puts("live villagers: ok");
    return 0;
}
