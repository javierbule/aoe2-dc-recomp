/* What units do on their own in a running game: who comes to help (14C480),
 * who a soldier turns to (14D2A0) and when it looks for the next one. */
#include "ps2_live_test_game.h"
#include "ps2_ai_units.h"

static ps2_object_t *add(ps2_live_world_t *w, int player, int id, float x, float y) {
    ps2_object_t *o = ps2_live_world_spawn_unit(w, player, (int16_t)id, x, y, 0.0f, 2);
    assert(o != NULL);
    return o;
}

static ps2_behavior_state_t *mind(const ps2_object_t *o) {
    assert(o->fC8 != NULL);
    return ((ps2_behavior_slot_t *)o->fC8)->state;
}

static int target(const ps2_object_t *o) {
    return mind(o)->f44[3];
}

static void order(ps2_live_world_t *w, ps2_object_t *who, ps2_object_t *at) {
    assert(ps2_func_13A280(who, at, -1, at->x, at->y, at->z, &w->action_queue_view) >= 0);
}

/* An archer that shoots from where the second soldier does not see it: that
 * one goes for it when the first is hit, and not when it is too far away. */
static int helps(int rules, int hit_id, float away, int stance, int reloads) {
    ps2_campaign_session_t *session;
    float at[2], to[2];
    ps2_live_world_t *w = start(77, rules, &session, NULL);
    ps2_object_t *hit, *near, *archer;
    int16_t id, near_id;
    int came = 0;
    ticks(w, 20);
    find_field(w, 24.0f, at, to);
    hit = add(w, 1, hit_id, at[0] + 8.0f, at[1]);
    near = add(w, 1, MILITIA, at[0] + 8.0f - hit->master->size_x - away, at[1]);
    archer = add(w, 2, ARCHER, at[0] + 8.0f + hit->master->size_x + 3.8f, at[1]);
    mind(near)->f2E = (uint8_t)stance;
    if(hit_id == MILITIA)
        mind(hit)->f2E = 3;
    id = archer->id;
    near_id = near->id;
    war(w);
    order(w, archer, hit);
    if(reloads) {
        ticks(w, 60);
        reload(&w, &session, 77);
        near = ps2_func_332E60(&w->registry, near_id);
    }
    for(int t = 0; t < 100 && !came; ++t) {
        ticks(w, 1);
        came = target(near) == id;
    }
    stop(w, session);
    return came;
}

/* A soldier told to kill one of three enemies: how long until it has another. */
static int next_target(int rules) {
    ps2_campaign_session_t *session;
    float at[2], to[2];
    ps2_live_world_t *w = start(77, rules, &session, NULL);
    ps2_object_t *o, *prey[3];
    int16_t ids[3];
    int idle = 0;
    ticks(w, 20);
    find_field(w, 24.0f, at, to);
    o = add(w, 1, MILITIA, at[0] + 8.0f, at[1]);
    for(int i = 0; i < 3; ++i) {
        prey[i] = add(w, 2, MILITIA, at[0] + 10.0f, at[1] - 1.5f + 1.5f * (float)i);
        prey[i]->hitpoints = 1.0f;
        mind(prey[i])->f2E = 3;
        ids[i] = prey[i]->id;
    }
    o->hitpoints = 400.0f;
    war(w);
    order(w, o, prey[1]);
    for(int t = 0; t < 1200; ++t) {
        int left = 0;
        ticks(w, 1);
        for(int i = 0; i < 3; ++i) {
            const ps2_object_t *e = ps2_func_332E60(&w->registry, ids[i]);
            left += e != NULL && e->state <= 2;
        }
        if(left < 2 || (left == 2 && target(o) != -1 && target(o) != ids[1]))
            break;
        idle += left == 2;
        assert(t < 1199);
    }
    stop(w, session);
    return idle;
}

/* What a scout does with the villager of an enemy: it attacks. */
static void check_scout(void) {
    ps2_campaign_session_t *session;
    float at[2], to[2];
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    ps2_object_t *o, *prey;
    const ps2_action_state_t *action;
    ticks(w, 20);
    find_field(w, 24.0f, at, to);
    o = add(w, 1, SCOUT, at[0] + 8.0f, at[1]);
    prey = add(w, 2, VILLAGER, at[0] + 12.0f, at[1]);
    war(w);
    order(w, o, prey);
    action = ps2_func_139860(o->fCC);
    assert(action != NULL);
    printf("scout on a villager: action %X\n", action->kind);
    assert(action->kind != 0x87);
    stop(w, session);
}

static int count_master(const ps2_live_world_t *w, int id) {
    int n = 0;
    for(int i = 0; i < w->players[0].objects.count; ++i) {
        const ps2_object_t *o = w->players[0].objects.items[i];
        n += o != NULL && o->state == 2 && o->master->id == id;
    }
    return n;
}

/* A dead monk leaves its relic (273970), and what is built and lost counts
 * for the score (26C600). */
static void check_worth(int rules) {
    enum { RELIC = 0x11D, CARRIER = 0x11E, OTHER = 0x135, OTHER_RELIC = 0x12A, CASTLE = 82 };
    ps2_campaign_session_t *session;
    float at[2], to[2], units, *r;
    ps2_live_world_t *w = start(77, rules, &session, NULL);
    ps2_object_t *monk, *other, *man, *home, *castle;
    int relics, others;
    const int now = rules >= PS2_RULES_MINDS;
    ticks(w, 20);
    find_field(w, 24.0f, at, to);
    r = w->players[1].resources;
    relics = count_master(w, RELIC);
    others = count_master(w, OTHER_RELIC);
    monk = add(w, 1, CARRIER, at[0] + 2.0f, at[1]);
    other = add(w, 1, OTHER, at[0] + 4.0f, at[1]);
    assert(monk->vtable->set_state(monk, 3) >= 0 && other->vtable->set_state(other, 3) >= 0);
    ticks(w, 5);
    assert(count_master(w, RELIC) == relics + now && count_master(w, OTHER_RELIC) == others + now);
    units = r[98];
    man = add(w, 1, MILITIA, at[0] + 6.0f, at[1]);
    assert(r[98] == units + (now ? 80.0f : 0.0f)); /* 60 of food and 20 of gold */
    assert(man->vtable->set_state(man, 3) >= 0);
    assert(r[98] == units);
    units = r[98];
    home = add(w, 1, HOUSE, at[0] + 10.0f, at[1]);
    assert(r[98] == units + (now ? 30.0f : 0.0f));
    assert(home->vtable->set_state(home, 3) >= 0 && r[98] == units);
    castle = add(w, 1, CASTLE, at[0] + 16.0f, at[1]);
    assert(r[173] == (float)now && r[184] == (now ? 650.0f : 0.0f) && r[98] == units);
    assert(castle->vtable->set_state(castle, 3) >= 0);
    printf("worth after the castle: %.0f of %.0f\n", r[98], units);
    assert(r[173] == (float)now && r[0x86] == 0.0f && (now ? r[98] < units : r[98] == units));
    ticks(w, 50);
    stop(w, session);
}

static int ground(const ps2_live_world_t *w, float x, float y) {
    return w->map_copy.tiles[(int)y * w->map_copy.width + (int)x].terrain;
}

/* 26B710: where a farm was, bare ground is left; and 26C600: water, where a
 * bridge was. */
static void check_ground(int rules) {
    enum { FARM = 50, BRIDGE = 606 };
    ps2_campaign_session_t *session;
    float at[2], to[2];
    ps2_live_world_t *w = start(77, rules, &session, NULL);
    ps2_object_t *farm, *bridge;
    int32_t id;
    const int now = rules >= PS2_RULES_MINDS;
    ticks(w, 20);
    find_field(w, 24.0f, at, to);
    farm = add(w, 1, FARM, at[0] + 5.5f, at[1]);
    bridge = add(w, 0, BRIDGE, at[0] + 14.5f, at[1]);
    ticks(w, 5);
    id = farm->id;
    w->map_copy.tiles[(int)at[1] * w->map_copy.width + (int)(at[0] + 14.5f)].terrain = 28;
    printf("a farm on %d", ground(w, at[0] + 5.5f, at[1]));
    assert(farm->vtable->set_state(farm, 3) >= 0 && bridge->vtable->set_state(bridge, 3) >= 0);
    assert(ground(w, at[0] + 14.5f, at[1]) == (now ? 1 : 28));
    for(int t = 0; t < 20000 && ps2_func_332E60(&w->registry, id) != NULL; ++t)
        ticks(w, 1);
    printf(" leaves %d\n", ground(w, at[0] + 5.5f, at[1]));
    assert(ps2_func_332E60(&w->registry, id) == NULL);
    /* The spent farm left in its place keeps the soil, 8, until it goes too. */
    for(int t = 0; t < 20000 && ground(w, at[0] + 5.5f, at[1]) == 8; ++t)
        ticks(w, 1);
    assert((ground(w, at[0] + 5.5f, at[1]) == 27) == now);
    stop(w, session);
}

static int events(const ps2_live_world_t *w, int player, int kind, float *x) {
    int n = 0;
    for(const ps2_event_t *e = w->score_event_head[player]; e != NULL; e = e->next)
        if(e->kind == kind) {
            ++n;
            if(x != NULL)
                *x = e->x;
        }
    return n;
}

/* 27AC90: a battle is told on the time line once it is over, with whom it was;
 * and the castle, when it is finished. */
static void check_battle(int rules) {
    ps2_campaign_session_t *session;
    float at[2], to[2], who = 0.0f;
    ps2_live_world_t *w = start(77, rules, &session, NULL);
    const int now = rules >= PS2_RULES_MINDS;
    float *r = w->players[1].resources;
    while(w->score_history[1].count == 0)
        ticks(w, 1);
    find_field(w, 24.0f, at, to);
    r[170] += 0.5f * r[164] + 1000.0f;
    r[111] += 0.5f * r[164] + 1000.0f;
    add(w, 1, 82, at[0] + 10.0f, at[1]);
    while(w->score_history[1].count == 1)
        ticks(w, 1);
    assert(w->score_battle[1].fighting == now && events(w, 1, 11, NULL) == 0);
    reload(&w, &session, 77);
    assert(w->score_battle[1].fighting == now);
    while(w->score_history[1].count == 2)
        ticks(w, 1);
    assert(events(w, 1, 11, &who) == now && who == 2.0f * (float)now);
    assert(events(w, 1, 6, NULL) == now && w->score_battle[1].fighting == 0);
    stop(w, session);
}

/* 3499D0: who shoots turns to its target, which the fog may hide from it. */
static void check_facing(int rules) {
    ps2_campaign_session_t *session;
    float at[2], to[2], life, turned;
    ps2_live_world_t *w = start(77, rules, &session, NULL);
    ps2_object_t *archer, *prey;
    const int now = rules >= PS2_RULES_MINDS;
    ticks(w, 20);
    find_field(w, 24.0f, at, to);
    archer = add(w, 1, ARCHER, at[0] + 8.0f, at[1]);
    prey = add(w, 2, HOUSE, at[0] + 11.0f, at[1]);
    archer->f7C = 3.0f; /* it looks away */
    life = prey->hitpoints;
    war(w);
    order(w, archer, prey);
    for(int t = 0; t < 400 && prey->hitpoints == life; ++t)
        ticks(w, 1);
    assert(prey->hitpoints < life);
    turned = archer->f7C;
    printf("an archer hits looking along %.2f\n", turned);
    assert((turned < 0.5f || turned > 5.8f) == now);
    stop(w, session);
}

/* 151230 and 1512B0: a soldier that left its patrol to fight goes back to it
 * after a later order, once that is done or, on the defensive, on the way. */
static void check_patrol(int rules, int stance, int save) {
    ps2_campaign_session_t *session;
    ps2_live_patrol_t route, loaded;
    float at[2], to[2], far = 0.0f;
    ps2_live_world_t *w = start(77, rules, &session, NULL);
    ps2_object_t *o, *prey;
    const int now = rules >= PS2_RULES_MINDS;
    int32_t id;
    int back = 0;
    ticks(w, 20);
    find_field(w, 24.0f, at, to);
    o = add(w, 1, MILITIA, at[0] + 4.0f, at[1]);
    id = o->id;
    mind(o)->f2E = (uint8_t)stance;
    war(w);
    assert(ps2_live_world_patrol(w, o, at[0] + 10.0f, at[1]) == 1);
    ticks(w, 10);
    assert(mind(o)->f44[0] == 0x2C7 && mind(o)->f164 == NULL);
    prey = add(w, 2, MILITIA, o->x + 3.0f, at[1]);
    mind(prey)->f2E = 3;
    for(int t = 0; t < 400 && mind(o)->f164 == NULL; ++t)
        ticks(w, 1);
    assert(mind(o)->f164 != NULL && target(o) == prey->id);
    /* Away from the patrol, and at peace. */
    w->players[1].relations[2] = w->players[2].relations[1] = w->diplomacy[1][2] = w->diplomacy[2][1] = 0;
    assert(ps2_live_world_order_units(w, NULL, at[0] + 22.0f, at[1], &id, 1) >= 0);
    assert((mind(o)->f164 != NULL) == now);
    if(save && now) {
        assert(ps2_live_world_patrol_route(w, o, &route) == 1);
        reload(&w, &session, 77);
        o = ps2_func_332E60(&w->registry, id);
        assert(ps2_live_world_patrol_route(w, o, &loaded) == 1 && mind(o)->f164 != NULL);
        assert(memcmp(&route, &loaded, sizeof route) == 0);
    }
    for(int t = 0; t < 1200 && !back; ++t) {
        ticks(w, 1);
        far = fmaxf(far, o->x - at[0]);
        back = mind(o)->f44[0] == 0x2C7 && mind(o)->f164 == NULL;
    }
    printf("patrol after an order, stance %d: back %d, went %.1f tiles\n", stance, back, far);
    assert(back == now);
    assert(now && stance == 1 ? far > 14.0f && far < 17.0f : far > 21.0f);
    if(now) { /* the patrol is under way again: this time the order ends it */
        assert(ps2_live_world_order_units(w, NULL, at[0] + 22.0f, at[1], &id, 1) >= 0);
        ticks(w, 900);
        assert(mind(o)->f164 == NULL && mind(o)->f44[0] != 0x2C7 && o->x - at[0] > 21.0f);
    }
    stop(w, session);
}

/* 1A2880: a monk with all its faith is worth a tenth of the life of each. */
static void check_odds(int rules) {
    ps2_campaign_session_t *session;
    float at[2], to[2], plain;
    ps2_live_world_t *w = start(77, rules, &session, NULL);
    ps2_object_t *ours[2], *enemy[1];
    const int now = rules >= PS2_RULES_MINDS;
    ticks(w, 20);
    find_field(w, 24.0f, at, to);
    ours[0] = add(w, 1, MILITIA, at[0] + 8.0f, at[1]);
    ours[1] = add(w, 1, 125, at[0] + 10.0f, at[1]);
    enemy[0] = add(w, 2, MILITIA, at[0] + 14.0f, at[1]);
    plain = ps2_func_1A2880(w, ours, 1, enemy, 1);
    assert(isfinite(plain) && plain > 0.0f);
    ours[1]->carried_amount = 50.0f;
    assert(ps2_func_1A2880(w, ours, 2, enemy, 1) == plain);
    assert(isinf(ps2_func_1A2880(w, ours + 1, 1, enemy, 1)));
    ours[1]->carried_amount = 100.0f;
    assert((ps2_func_1A2880(w, ours, 2, enemy, 1) < plain) == now);
    if(now)
        assert(fabsf(ps2_func_1A2880(w, ours + 1, 1, enemy, 1) - 10.0f) < 0.001f);
    else
        assert(isinf(ps2_func_1A2880(w, ours + 1, 1, enemy, 1)));
    stop(w, session);
}

/* A building under attack is marked (2CAC20), also in a saved game, until
 * nobody aims at it (1471F0). */
static void check_building(int rules) {
    const int now = rules >= PS2_RULES_WAYS;
    ps2_campaign_session_t *session;
    float at[2], to[2];
    ps2_live_world_t *w = start(77, rules, &session, NULL);
    int32_t house, foe[2];
    int t, hit = 0;
    ticks(w, 20);
    find_field(w, 24.0f, at, to);
    house = add(w, 1, HOUSE, at[0] + 8.0f, at[1])->id;
    for(int i = 0; i < 2; ++i)
        foe[i] = add(w, 2, MILITIA, at[0] + 11.0f, at[1] + (float)i)->id;
    war(w);
    for(int i = 0; i < 2; ++i)
        order(w, w->registry.objects[foe[i]], w->registry.objects[house]);
    assert(ps2_func_26AD20(w->registry.objects[house], 0x10) == 0);
    for(t = 0; t < 400 && !hit; ++t) {
        const ps2_object_t *o = w->registry.objects[house];
        ticks(w, 1);
        hit = o->hitpoints < (float)o->master->hitpoints;
    }
    ticks(w, 60);
    assert(hit && (ps2_func_26AD20(w->registry.objects[house], 0x10) != 0) == now);
    reload(&w, &session, 77);
    assert((ps2_func_26AD20(w->registry.objects[house], 0x10) != 0) == now);
    for(int i = 0; i < 2; ++i) {
        ps2_object_t *o = w->registry.objects[foe[i]];
        ticks(w, 2);
        assert((ps2_func_26AD20(w->registry.objects[house], 0x10) != 0) == now);
        mind(o)->f2E = 3;
        assert(ps2_live_world_stop_unit(w, o) >= 0);
    }
    ticks(w, 3);
    assert(ps2_func_26AD20(w->registry.objects[house], 0x10) == 0);
    stop(w, session);
}

/* 331270: one player after another, and nobody is left out of the lists. */
static const ps2_object_t *seen[2], *seen_first;
static int (*real_damage)(ps2_object_t *, const ps2_object_damage_view_t *);

static int note_damage(ps2_object_t *self, const ps2_object_damage_view_t *view) {
    if(seen_first == NULL && (self == seen[0] || self == seen[1]))
        seen_first = self;
    return real_damage(self, view);
}

static void check_turns(int rules) {
    ps2_campaign_session_t *session;
    float at[2], to[2];
    ps2_live_world_t *w = start(77, rules, &session, NULL);
    ps2_object_t *pair[2];
    int listed = 0, all = 0;
    ticks(w, 20);
    find_field(w, 24.0f, at, to);
    /* The one of the second player has the lower id. */
    pair[1] = add(w, 2, MILITIA, at[0] + 8.0f, at[1]);
    pair[0] = add(w, 1, MILITIA, at[0] + 8.9f, at[1]);
    assert(pair[1]->id < pair[0]->id);
    for(int i = 0; i < w->registry.capacity; ++i)
        all += w->registry.objects[i] != NULL;
    for(size_t p = 0; p < w->registry.player_count; ++p)
        listed += w->players[p].objects.count + w->players[p].flag1_objects.count +
                  w->players[p].flag4_objects.count;
    printf("rules %d: %d objects, %d in the lists\n", rules, all, listed);
    assert(all == listed);
    for(int i = 0; i < 2; ++i)
        seen[i] = pair[i];
    seen_first = NULL;
    real_damage = w->unit_vtable.update_damage;
    w->unit_vtable.update_damage = note_damage;
    ticks(w, 1);
    assert(seen_first == pair[rules >= PS2_RULES_WAYS ? 0 : 1]);
    stop(w, session);
}

int main(int argc, char **argv) {
    FILE *archive = open_game(argc, argv);
    int before, after;
    assert(!helps(PS2_RULES_NUMBERS, MILITIA, 2.0f, 0, 0));
    assert(helps(PS2_RULES_CURRENT, MILITIA, 2.0f, 0, 0));
    assert(!helps(PS2_RULES_CURRENT, MILITIA, 2.0f, 1, 0)); /* over 5 tiles from its place */
    assert(helps(PS2_RULES_CURRENT, MILITIA, 0.8f, 1, 0));
    assert(!helps(PS2_RULES_CURRENT, MILITIA, 2.0f, 2, 0)); /* it holds its ground */
    assert(!helps(PS2_RULES_CURRENT, MILITIA, 5.0f, 0, 0));
    assert(!helps(PS2_RULES_NUMBERS, HOUSE, 1.5f, 0, 0));
    assert(helps(PS2_RULES_CURRENT, HOUSE, 1.5f, 0, 0));
    assert(helps(PS2_RULES_CURRENT, HOUSE, 1.5f, 0, 1));
    before = next_target(PS2_RULES_NUMBERS);
    after = next_target(PS2_RULES_CURRENT);
    printf("steps without a target between two enemies: %d, before %d\n", after, before);
    assert(after < before && after <= 5);
    check_building(PS2_RULES_GROUND);
    check_building(PS2_RULES_CURRENT);
    check_turns(PS2_RULES_GROUND);
    check_turns(PS2_RULES_CURRENT);
    check_scout();
    check_odds(PS2_RULES_NUMBERS);
    check_odds(PS2_RULES_CURRENT);
    check_worth(PS2_RULES_NUMBERS);
    check_worth(PS2_RULES_CURRENT);
    check_ground(PS2_RULES_NUMBERS);
    check_ground(PS2_RULES_CURRENT);
    check_facing(PS2_RULES_NUMBERS);
    check_facing(PS2_RULES_CURRENT);
    check_battle(PS2_RULES_NUMBERS);
    check_battle(PS2_RULES_CURRENT);
    check_patrol(PS2_RULES_NUMBERS, 0, 0);
    check_patrol(PS2_RULES_CURRENT, 0, 0);
    check_patrol(PS2_RULES_CURRENT, 0, 1);
    check_patrol(PS2_RULES_CURRENT, 1, 0);
    check_patrol(PS2_RULES_CURRENT, 1, 1);
    ps2_los_tables_release(los_tables);
    fclose(archive);
    puts("live minds tests passed");
    return 0;
}
