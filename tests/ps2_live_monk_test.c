/* Monks and repairs in a running game: who converts, heals and mends, what it
 * costs, and what is left of it in a saved game. */
#include "ps2_live_test_game.h"

enum { WALL = 117, TOWER = 79 };

static ps2_object_t *add(ps2_live_world_t *w, int player, int id, const float at[2], float dx) {
    ps2_object_t *o = ps2_live_world_spawn_unit(w, player, (int16_t)id, at[0] + dx, at[1], 0.0f, 2);
    ps2_behavior_slot_t *slot;
    assert(o != NULL);
    slot = o->fC8;
    if(slot != NULL) /* nobody fights on its own here */
        slot->state->f2E = 3;
    return o;
}

static ps2_object_t *still(ps2_live_world_t *w, int32_t id) {
    return ps2_func_332E60(&w->registry, id);
}

static int busy(const ps2_object_t *o) {
    return ps2_func_139720(o->fCC) != 0;
}

static ps2_live_world_t *field(int seed, ps2_campaign_session_t **session, float from[2]) {
    float to[2];
    ps2_live_world_t *w = start(seed, PS2_RULES_CURRENT, session, NULL);
    ticks(w, 20);
    war(w);
    find_field(w, 27.0f, from, to);
    return w;
}

static void order(ps2_live_world_t *w, ps2_object_t *who, ps2_object_t *target) {
    choose(w, &who, 1);
    assert(ps2_live_world_order(w, target, target->x, target->y) >= 0);
}

static void check_convert(void) {
    ps2_campaign_session_t *session;
    float at[2];
    ps2_live_world_t *w = field(77, &session, at);
    ps2_object_t *monk = add(w, 1, MONK, at, 0.0f), *enemy = add(w, 2, MILITIA, at, 14.0f);
    const int32_t id = enemy->id, monk_id = monk->id;
    const float lost = w->players[2].resources[0x9A], won = w->players[1].resources[0x29];
    int t, saved = 0;
    assert(monk->carried_amount == 100.0f);
    order(w, monk, enemy);
    for(t = 0; t < 2400 && still(w, id)->owner->number == 2; ++t) {
        const ps2_action_state_t *action = ps2_func_139860(still(w, monk_id)->fCC);
        const int converting = action != NULL && action->kind == 0x68 && action->f0C == 7;
        assert(action != NULL && action->kind == 0x68);
        ticks(w, 1);
        if((t == 20 && !saved) || (converting && saved == 1)) {
            reload(&w, &session, 77); /* on the way, and in the middle of it */
            ++saved;
        }
    }
    assert(t < 2400 && t > 80 && saved == 2);
    monk = still(w, monk_id);
    assert(still(w, id)->owner->number == 1 && still(w, id)->hitpoints > 0.0f);
    assert(monk->carried_amount < 1.0f && still(w, id)->f124 == 0);
    assert(w->players[2].resources[0x9A] == lost + 1.0f &&
           w->players[1].resources[0x29] == won + 1.0f);
    ticks(w, 5);
    assert(!busy(monk));
    printf("converted in %d ticks\n", t);
    /* Without faith it says so, and gets it back with time. */
    enemy = add(w, 2, MILITIA, at, 5.0f);
    order(w, monk, enemy);
    ticks(w, 5);
    assert(!busy(monk) && strcmp(w->chat_text, ps2_ui_string(3047)) == 0);
    ticks(w, 2000);
    assert(monk->carried_amount == 100.0f && enemy->owner->number == 2);
    /* A house needs a technology, a wall can never be converted. */
    enemy = add(w, 2, HOUSE, at, 10.0f);
    order(w, monk, enemy);
    ticks(w, 5);
    assert(!busy(monk) && strcmp(w->chat_text, ps2_ui_string(3049)) == 0);
    w->players[1].resources[0x1C] = 1.0f;
    order(w, monk, enemy);
    for(t = 0; t < 9000 && enemy->owner->number == 2; ++t)
        ticks(w, 1);
    assert(enemy->owner->number == 1);
    stop(w, session);
}

static void check_heal(void) {
    ps2_campaign_session_t *session;
    float at[2];
    ps2_live_world_t *w = field(78, &session, at);
    ps2_object_t *monk = add(w, 1, MONK, at, 0.0f), *hurt[4];
    int32_t ids[4];
    int t;
    /* It heals on its own who is near, ours before the allies. */
    hurt[0] = add(w, 1, MILITIA, at, 3.0f);
    hurt[1] = add(w, 1, ARCHER, at, 4.0f);
    hurt[2] = add(w, 1, RAM, at, -3.0f);
    hurt[3] = add(w, 1, MILITIA, at, 14.0f);
    for(int i = 0; i < 4; ++i)
        hurt[i]->hitpoints = 10.0f;
    for(t = 0; t < 2400 && (hurt[0]->hitpoints < 40.0f || hurt[1]->hitpoints < 30.0f); ++t) {
        ticks(w, 1);
        if(t == 200) {
            const int32_t id = monk->id;
            for(int i = 0; i < 4; ++i)
                ids[i] = hurt[i]->id;
            reload(&w, &session, 78);
            monk = still(w, id);
            for(int i = 0; i < 4; ++i)
                hurt[i] = still(w, ids[i]);
        }
    }
    assert(t < 2400 && hurt[2]->hitpoints == 10.0f && hurt[3]->hitpoints == 10.0f);
    printf("healed two in %d ticks\n", t);
    ticks(w, 40);
    order(w, monk, hurt[3]); /* told to, it goes farther */
    for(t = 0; t < 2400 && hurt[3]->hitpoints < 40.0f; ++t)
        ticks(w, 1);
    assert(t < 2400);
    ticks(w, 40);
    assert(!busy(monk));
    stop(w, session);
}

static void check_repair(int target_id, float from) {
    ps2_campaign_session_t *session;
    float at[2], had[4], most;
    ps2_live_world_t *w = field(77, &session, at);
    ps2_object_t *man = add(w, 1, VILLAGER, at, 0.0f), *target = add(w, 1, target_id, at, 8.0f);
    int32_t id = target->id, man_id = man->id;
    int t;
    for(int i = 0; i < 4; ++i)
        w->players[1].resources[i] = 1000.0f;
    most = (float)target->master->hitpoints;
    target->hitpoints = from;
    memcpy(had, w->players[1].resources, sizeof had);
    order(w, man, target);
    for(t = 0; t < 12000 && still(w, id)->hitpoints < most; ++t) {
        ticks(w, 1);
        if(t == 30 || t == 200)
            reload(&w, &session, 77);
    }
    assert(t < 12000);
    ticks(w, 5);
    assert(!busy(still(w, man_id)) && still(w, id)->f119 == 0);
    printf("master %d mended in %d ticks for %.1f %.1f %.1f %.1f\n", target_id, t,
           had[0] - w->players[1].resources[0], had[1] - w->players[1].resources[1],
           had[2] - w->players[1].resources[2], had[3] - w->players[1].resources[3]);
    for(int i = 0; i < 3; ++i) {
        const ps2_object_cost_t *cost = &still(w, id)->master->costs[i];
        if(cost->id < 0 || cost->id > 3 || cost->mode == 0 || cost->amount == 0)
            continue; /* half its price for a whole one */
        assert(fabsf(had[cost->id] - w->players[1].resources[cost->id] -
                     (float)cost->amount * (most - from) / most * 0.5f) < 0.6f);
    }
    /* With nothing to pay it stops at once, and keeps the order. */
    target = still(w, id);
    man = still(w, man_id);
    target->hitpoints = from;
    memset(w->players[1].resources, 0, sizeof had);
    order(w, man, target);
    ticks(w, 200);
    assert(ps2_func_139860(man->fCC)->f0C == 2 && target->hitpoints == from &&
           strcmp(w->chat_text, ps2_ui_string(3018)) == 0);
    stop(w, session);
}

/* A computer player's monk looks for somebody by itself. */
static void check_computer(void) {
    ps2_campaign_session_t *session;
    float at[2];
    ps2_live_world_t *w = field(77, &session, at);
    ps2_object_t *monk = add(w, 2, MONK, at, 0.0f), *man = add(w, 1, MILITIA, at, 6.0f);
    int t;
    w->difficulty = 1; /* the easy ones look less far, 149A00 */
    ((ps2_behavior_slot_t *)monk->fC8)->state->f2E = 1;
    for(t = 0; t < 4000 && man->owner->number == 1; ++t)
        ticks(w, 1);
    assert(man->owner->number == 2);
    printf("the computer converted in %d ticks\n", t);
    stop(w, session);
}

/* A game of before these rules starts as it did, so its saves load. */
static void check_older(void) {
    ps2_campaign_session_t *session;
    float at[2], to[2];
    ps2_live_world_t *w = start(77, PS2_RULES_GROUPS, &session, NULL);
    ps2_object_t *monk;
    int32_t id;
    ticks(w, 20);
    find_field(w, 27.0f, at, to);
    monk = add(w, 1, MONK, at, 0.0f);
    id = monk->id;
    assert(monk->carried_amount == 100.0f);
    reload(&w, &session, 77);
    assert(w->session->rules == PS2_RULES_GROUPS && still(w, id)->carried_amount == 100.0f);
    stop(w, session);
}

/* Orders at random to monks and villagers of both sides. */
static int chaos_seen[3]; /* of all the seeds: one alone may not mend */

static void check_chaos(int seed) {
    ps2_campaign_session_t *session;
    float at[2];
    ps2_live_world_t *w = field(seed, &session, at);
    static const int kinds[] = {MONK, VILLAGER, MILITIA, RAM, MONK, SCOUT};
    int32_t ids[36];
    uint32_t random = (uint32_t)seed * 2654435761u;
    int n = 0, seen[3] = {0};
#define NEXT(limit) (((random = random * 1664525u + 1013904223u) >> 12) % (uint32_t)(limit))
    for(int i = 0; i < 36; ++i) {
        ps2_object_t *o = ps2_live_world_spawn_unit(w, i < 24 ? 1 : 2, kinds[i % 6],
                                                    at[0] - 2.0f + (float)(i % 9) * 1.5f,
                                                    at[1] - 2.0f + (float)(i / 9), 0.0f, 2);
        assert(o != NULL);
        ids[n++] = o->id;
    }
    for(int turn = 0; turn < 240 && w->outcome == 0; ++turn) {
        ps2_object_t *who[36], *other = NULL;
        int count = 0;
        for(int i = 0; i < 4; ++i)
            if(w->players[1].resources[i] < 100.0f && turn % 7)
                w->players[1].resources[i] = 500.0f;
        for(int i = 0; i < n; ++i) {
            ps2_object_t *o = still(w, ids[i]);
            if(o != NULL && o->owner->number == 1 && o->state == 2 && o->f1C == NULL && NEXT(4) == 0)
                who[count++] = o;
        }
        for(int tries = 0; tries < 200 && other == NULL; ++tries) {
            ps2_object_t *o = NEXT(3) ? still(w, ids[NEXT(n)])
                                      : w->registry.objects[NEXT(w->registry.capacity)];
            if(o != NULL && o->master != NULL && o->state == 2 && o->master->type >= 70 &&
               o->f1C == NULL)
                other = o;
        }
        if(other != NULL && other->owner->number == 1 && NEXT(2))
            other->hitpoints = 1.0f + other->hitpoints * 0.5f;
        if(count > 0 && other != NULL) {
            choose(w, who, count);
            assert(ps2_live_world_order(w, NEXT(5) ? other : NULL, other->x, other->y) >= 0);
        }
        for(int k = 0; k < 50; ++k) {
            ticks(w, 1);
            for(int i = 0; i < n; ++i) {
                ps2_object_t *o = still(w, ids[i]);
                ps2_action_state_t *a = o != NULL && o->fCC != NULL ? ps2_func_139860(o->fCC) : NULL;
                if(a != NULL && a->kind >= 0x68 && a->kind <= 0x6A && a->f0C == 7)
                    ++seen[a->kind - 0x68];
            }
        }
        if(turn % 20 == 10)
            reload(&w, &session, seed);
    }
#undef NEXT
    printf("chaos %d: %d %d %d ticks converting, healing and mending\n", seed, seen[0], seen[1],
           seen[2]);
    for(int i = 0; i < 3; ++i)
        chaos_seen[i] += seen[i];
    stop(w, session);
}

int main(int argc, char **argv) {
    FILE *archive = open_game(argc, argv);
    check_convert();
    check_heal();
    check_repair(HOUSE, 700.0f);
    check_repair(RAM, 50.0f);
    check_repair(WALL, 700.0f);
    check_repair(TOWER, 400.0f);
    check_computer();
    check_older();
    for(int seed = 77; seed < 80; ++seed)
        check_chaos(seed);
    assert(chaos_seen[0] > 0 && chaos_seen[1] > 0 && chaos_seen[2] > 0);
    ps2_los_tables_release(los_tables);
    fclose(archive);
    puts("live monk tests passed");
    return 0;
}
