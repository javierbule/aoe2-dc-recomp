/* PS2_RULES_MINDS: what animals, carts and boats do by themselves (2C3630) and
 * the work of the villagers of a computer (2B9140, 2B9B30, 2C16F0). */
#include "../src/ps2_ai.c"

#include "ps2_live_test_game.h"

enum { SEED = 5, WOLF = 126, DEER = 65, CART = 128, MARKET = 84, FISHER = 13, MINE_CAMP = 584, GOLD = 66 };

static float apart(const ps2_object_t *a, float x, float y) {
    return hypotf(a->x - x, a->y - y);
}

/* A new unit with 40 clear tiles around, and the computer quiet. */
static ps2_live_world_t *field(int rules, ps2_campaign_session_t **session, float at[2]) {
    float to[2];
    ps2_live_world_t *w = start(SEED, rules, session, NULL);
    ps2_ai_player_t *ai = w->ai_players[2];
    for(int i = 0; i < ai->rule_count; ++i)
        ai->rules[i].disabled = 1;
    find_field(w, 12.0f, at, to);
    return w;
}

static void check_wolf(void) {
    for(int rules = PS2_RULES_MINDS - 1; rules <= PS2_RULES_MINDS; ++rules) {
        ps2_campaign_session_t *session;
        float at[2], hitpoints;
        ps2_live_world_t *w = field(rules, &session, at);
        ps2_object_t *prey, *wolf;
        int i, bitten = 0;
        w->difficulty = 2;
        prey = ps2_live_world_spawn_unit(w, 1, VILLAGER, at[0], at[1], 0.0f, 2);
        wolf = ps2_live_world_spawn_unit(w, 0, WOLF, at[0] + 5.0f, at[1], 0.0f, 2);
        assert(prey != NULL && wolf != NULL);
        hitpoints = prey->hitpoints;
        for(i = 0; i < 1000 && !bitten; ++i) {
            ticks(w, 1);
            bitten = prey->hitpoints < hitpoints;
        }
        printf("wolf, rules %d: bitten %d after %d ticks\n", rules, bitten, i);
        assert(bitten == (rules >= PS2_RULES_MINDS));
        stop(w, session);
    }
}

static void check_deer(void) {
    for(int rules = PS2_RULES_MINDS - 1; rules <= PS2_RULES_MINDS; ++rules) {
        ps2_campaign_session_t *session;
        float at[2], most = 0.0f;
        ps2_live_world_t *w = field(rules, &session, at);
        ps2_object_t *deer = ps2_live_world_spawn_unit(w, 0, DEER, at[0], at[1], 0.0f, 2), *man;
        assert(deer != NULL);
        man = ps2_live_world_spawn_unit(w, 1, MILITIA, at[0] + 2.0f, at[1], 0.0f, 2);
        assert(man != NULL);
        for(int i = 0; i < 400; ++i) {
            ticks(w, 1);
            most = fmaxf(most, apart(deer, at[0], at[1]));
        }
        printf("deer, rules %d: %.1f tiles from its place\n", rules, most);
        assert(rules < PS2_RULES_MINDS ? most == 0.0f : most > 2.0f);
        /* Alone again it comes back sooner or later. */
        assert(ps2_live_world_destroy_object(w, man) >= 0);
        for(int i = 0; i < 6000 && apart(deer, at[0], at[1]) > 2.5f; ++i)
            ticks(w, 1);
        assert(apart(deer, at[0], at[1]) <= 2.5f);
        stop(w, session);
    }
}

/* 2C79B0: the empty carts of a computer keep away; those of a person do not. */
static void check_cart(void) {
    for(int player = 1; player <= 2; ++player) {
        ps2_campaign_session_t *session;
        float at[2];
        ps2_live_world_t *w = field(PS2_RULES_MINDS, &session, at);
        ps2_object_t *cart = ps2_live_world_spawn_unit(w, player, CART, at[0] + 6.0f, at[1], 0.0f, 2);
        assert(cart != NULL);
        assert(ps2_live_world_spawn_unit(w, 3 - player, HOUSE, at[0] + 3.0f, at[1], 0.0f, 2) != NULL);
        ticks(w, 200);
        printf("cart of player %d: %.1f tiles\n", player, apart(cart, at[0] + 6.0f, at[1]));
        assert(player == 2 || apart(cart, at[0] + 6.0f, at[1]) == 0.0f);
        stop(w, session);
    }
}

/* 2C5D40 */
static void check_refuge(void) {
    for(int rules = PS2_RULES_MINDS - 1; rules <= PS2_RULES_MINDS; ++rules) {
        ps2_campaign_session_t *session;
        float at[2];
        ps2_live_world_t *w = field(rules, &session, at);
        ps2_object_t *town = NULL, *man = NULL;
        for(int16_t i = 0; i < w->players[2].objects.count; ++i) {
            ps2_object_t *o = w->players[2].objects.items[i];
            if(o->master->id == 109)
                town = o;
        }
        assert(town != NULL);
        for(int i = 0; i < 40 && man == NULL; ++i) {
            const float x = town->x + 5.0f + (float)(i % 3), y = town->y - 5.0f + (float)(i / 3);
            if(empty_site(w, HOUSE, x, y) == 1)
                man = ps2_live_world_spawn_unit(w, 2, VILLAGER, x, y, 0.0f, 2);
        }
        assert(man != NULL && ps2_live_world_flee(w, man) == 1);
        for(int i = 0; i < 300 && man->f1C == NULL; ++i)
            ticks(w, 1);
        printf("refuge, rules %d: inside %d\n", rules, man->f1C == town);
        assert((man->f1C == town) == (rules >= PS2_RULES_MINDS));
        stop(w, session);
    }
}

/* 289370, 2898E0, D8ED50 and 296490. */
static void check_facts(void) {
    ps2_campaign_session_t *session;
    float at[2];
    ps2_live_world_t *w = field(PS2_RULES_MINDS, &session, at);
    ps2_ai_player_t *ai = w->ai_players[2];
    ps2_ai_node_t *node = &ai->nodes[0], kept = *node;
    ps2_object_t *barracks;
    int same = 0;
    for(int civ = 0; civ < (int)GENIE_CIV_COUNT; ++civ) {
        *node = (ps2_ai_node_t){.op = AI_OP_CIV_SELECTED, .b = (int16_t)civ};
        if(eval_node(w, ai, 0, 0)) {
            ++same;
            assert(session->civilizations[civ] == session->player_civ[2]);
        }
    }
    assert(same == 1);
    session->rules = PS2_RULES_MINDS - 1;
    node->b = 3;
    assert(eval_node(w, ai, 0, 0));
    session->rules = PS2_RULES_MINDS;
    /* A barracks at work is not one that can train. */
    barracks = ps2_live_world_spawn_unit(w, 2, 12, at[0], at[1], 0.0f, 2);
    assert(barracks != NULL && can_work(w, 2, 12));
    for(int i = 0; i < 4; ++i)
        w->players[2].resources[i] = 1000.0f;
    w->players[2].resources[4] = 20.0f;
    assert(ps2_live_world_train_unit_for(w, 2, barracks, MILITIA) > 0);
    ticks(w, 4);
    assert(!can_work(w, 2, 12) && count_player_units(w, 2, 12, 1, 0) == 1);
    *node = kept;
    stop(w, session);
}

static int idle_villagers(const ps2_live_world_t *w) {
    int n = 0;
    for(int16_t i = 0; i < w->players[2].objects.count; ++i) {
        const ps2_object_t *o = w->players[2].objects.items[i];
        n += ai_gatherer(w, w->ai_players[2], o) && ai_villager_needs_task(o);
    }
    return n;
}

/* Everybody gets work at once, in the shares of the numbers. */
static void check_shares(void) {
    ps2_campaign_session_t *session;
    float at[2];
    ps2_live_world_t *w = field(PS2_RULES_MINDS, &session, at);
    ps2_ai_player_t *ai = w->ai_players[2];
    int32_t *number = ai->script->state.number;
    const ps2_object_t *town = w->players[2].objects.items[0];
    ps2_object_t *camp, *seam, *man;
    ai_share_t share;
    int made = 0, before = 0, after = 0;
    memset(ai->script->tasks, 0, sizeof ai->script->tasks);
    ai->script->task_count = 0;
    number[0x75] = 50;
    number[0x78] = 50;
    number[0x76] = number[0x77] = 0;
    for(int i = 0; i < 200 && made < 6; ++i) {
        const float x = town->x - 7.0f + (float)(i % 14), y = town->y - 7.0f + (float)(i / 14);
        if(empty_site(w, HOUSE, x, y) == 1 &&
           ps2_live_world_spawn_unit(w, 2, VILLAGER, x, y, 0.0f, 2) != NULL)
            ++made;
    }
    assert(made == 6);
    for(int i = 0, bushes = 0; i < 400 && bushes < 4; ++i) {
        const float x = town->x + 3.0f + (float)(i % 4), y = town->y - 5.0f + (float)(i / 4 % 10);
        if(empty_site(w, HOUSE, x, y) == 1)
            bushes += ps2_live_world_spawn_unit(w, 0, 59, x, y, 0.0f, 2) != NULL;
    }
    ticks(w, 360);
    ai_share(w, ai, &share);
    printf("shares: food %d of %d, wood %d of %d, idle %d\n", share.works[0], share.want[0],
           share.works[1], share.want[1], idle_villagers(w));
    assert(idle_villagers(w) == 0 && share.works[2] == 0 && share.works[3] == 0);
    assert(abs(share.works[0] - share.works[1]) <= 1);

    /* 2C16F0: those that mine gold look again when a camp is up. */
    camp = NULL;
    seam = ps2_live_world_spawn_unit(w, 0, GOLD, at[0] + 3.0f, at[1], 0.0f, 2);
    man = ps2_live_world_spawn_unit(w, 2, VILLAGER, at[0], at[1], 0.0f, 2);
    assert(seam != NULL && man != NULL);
    ps2_ai_script_task(w, ai, man->id, 3);
    ticks(w, 1);
    before = ai_target(man) == seam;
    camp = ps2_live_world_spawn_unit(w, 2, MINE_CAMP, at[0] + 6.0f, at[1], 0.0f, 0);
    assert(camp != NULL);
    camp->hitpoints = (float)camp->master->hitpoints;
    assert(camp->vtable->set_state(camp, 2) >= 0);
    after = ai_target(man) == seam;
    printf("camp: gold seam %d, then %d\n", before, after);
    assert(!before && after);
    /* 2C17D0: not the one that builds it, though it carries gold and had that
     * work too: the camp is finished from inside its own action. */
    for(int turn = 0; turn < 3; ++turn) {
        const ps2_action_state_t *work = NULL;
        ps2_object_t *next = ps2_live_world_spawn_unit(w, 2, MINE_CAMP, at[0] + 1.0f,
                                                       at[1] + 3.0f - 3.0f * (float)turn, 0.0f, 0);
        assert(next != NULL);
        assert(ps2_func_13A280(man, next, -1, next->x, next->y, next->z,
                               &w->action_queue_view) >= 0);
        for(int i = 0; i < 3000 && next->state != 2; ++i) {
            man->carried_resource = 3;
            man->carried_amount = 5.0f;
            ps2_ai_script_task(w, ai, man->id, 3);
            work = man->fCC->head != NULL ? man->fCC->head->action : NULL;
            if(next->hitpoints + 2.0f < (float)next->master->hitpoints) /* no need to wait */
                next->hitpoints = (float)next->master->hitpoints - 2.0f;
            ticks(w, 1);
        }
        assert(next->state == 2 && work != NULL && work->kind == 0x65);
        printf("camp %d built by a miner: its action goes on %d\n", turn,
               man->fCC->head != NULL && man->fCC->head->action == work);
        ticks(w, 200);
        assert(man->state == 2);
    }
    stop(w, session);
}

/* 2BF550: as many as the number CC says go for a boar together. */
static void check_hunt(void) {
    ps2_campaign_session_t *session;
    float at[2];
    ps2_live_world_t *w = field(PS2_RULES_MINDS, &session, at);
    ps2_ai_player_t *ai = w->ai_players[2];
    int32_t *number = ai->script->state.number;
    ps2_object_t *boar = NULL;
    int most = 0;
    number[0x75] = 100;
    number[0x76] = number[0x77] = number[0x78] = 0;
    number[0xCC] = 3;
    ai->sn[SN_MAX_HUNT_DROP] = 255;
    for(int i = 0; i < w->map_copy.width * w->map_copy.height; ++i)
        w->registry.visibility_tiles[i] |= w->players[2].fog_explored_mask;
    /* The mill makes it cheaper than the deer. */
    assert(ps2_live_world_spawn_unit(w, 2, 68, at[0] + 6.5f, at[1] + 3.0f, 0.0f, 2) != NULL);
    boar = ps2_live_world_spawn_unit(w, 0, BOAR, at[0] + 6.5f, at[1], 0.0f, 2);
    assert(boar != NULL);
    for(int i = 0; i < 4; ++i)
        assert(ps2_live_world_spawn_unit(w, 2, VILLAGER, at[0], at[1] - 2.0f + (float)i, 0.0f,
                                         2) != NULL);
    for(int i = 0; i < 2400 && boar->state == 2; ++i) {
        const ps2_object_list_t *own = &w->players[2].objects;
        int now = 0;
        ticks(w, 1);
        for(int16_t k = 0; k < own->count; ++k)
            now += ai_gatherer(w, ai, own->items[k]) && ai_target(own->items[k]) == boar;
        most = now > most ? now : most;
    }
    printf("boar: %d hunters, state %d\n", most, boar->state);
    assert(most >= 3 && boar->state > 2);
    stop(w, session);
}

static int thinks(ps2_live_world_t *w, int32_t id) { /* players-building-type-count */
    return count_seen(w, 2, 1, id);
}

/* The memory of the others (297000): a computer does not know what is built on
 * a tile that it explored but does not see, nor that what it saw has fallen. */
static void check_memory(void) {
    ps2_campaign_session_t *session;
    for(int rules = PS2_RULES_MINDS - 1; rules <= PS2_RULES_MINDS; ++rules) {
        const int now = rules == PS2_RULES_MINDS;
        float at[2];
        ps2_live_world_t *w = field(rules, &session, at);
        const ps2_ai_units_t *u = w->ai_players[2]->units;
        const int x = (int)at[0], y = (int)at[1];
        ps2_object_t *mine, *scout, *still;
        ps2_ai_units_t *room;
        int32_t scout_id;
        uint32_t *tiles = w->visibility[2]->registry->visibility_tiles;
        int32_t id;
        ticks(w, 130);
        for(int dy = -3; dy <= 3; ++dy)
            for(int dx = -3; dx <= 3; ++dx)
                tiles[(y + dy) * w->map_copy.width + x + dx] |= w->players[2].fog_explored_mask;
        mine = ps2_live_world_spawn_unit(w, 1, MARKET, at[0], at[1], 0.0f, 2);
        assert(mine != NULL);
        id = mine->id;
        ticks(w, 130);
        assert(ps2_func_1378C0(w->visibility[2], x, y) == -0x80 ||
               ps2_func_1378C0(w->visibility[2], x, y) == 0x80);
        assert(ps2_ai_units_knows(w, 2, mine) == !now && thinks(w, MARKET) == !now);
        scout = ps2_live_world_spawn_unit(w, 2, MILITIA, at[0] + 4.0f, at[1], 0.0f, 2);
        assert(scout != NULL);
        scout_id = scout->id;
        ticks(w, 130);
        assert(ps2_ai_units_knows(w, 2, mine) && thinks(w, MARKET) == 1);
        if(!now) {
            assert(u->sighting_count == 0);
            stop(w, session);
            continue;
        }
        assert(ps2_ai_units_sighting(u, id) != NULL && ps2_ai_units_sighting(u, id)->x == x);
        reload(&w, &session, SEED);
        u = w->ai_players[2]->units;
        assert(ps2_ai_units_sighting(u, id) != NULL && thinks(w, MARKET) == 1);
        still = w->registry.objects[scout_id];
        assert(still != NULL);
        /* It falls and nobody hears of it until the next count. */
        assert(ps2_live_world_destroy_object(w, w->registry.objects[id]) >= 0);
        for(int i = 0; i < 40 && ps2_func_332E60(&w->registry, id) != NULL; ++i)
            ticks(w, 100);
        printf("memory: %d seen of %zu bytes, a fallen market counts %d\n",
               (int)u->sighting_count, sizeof *u->sightings, thinks(w, MARKET));
        assert(ps2_func_332E60(&w->registry, id) == NULL && thinks(w, MARKET) == 1);
        w->ai_players[2]->units->recounted_ms = w->world_time_ms - 300001u;
        assert(ps2_ai_units_watch(w, w->ai_players[2]) == 0);
        assert(thinks(w, MARKET) == 0 && ps2_ai_units_sighting(u, id) == NULL);
        /* Twenty minutes unseen: known, but it does not count. */
        mine = ps2_live_world_spawn_unit(w, 1, MARKET, at[0], at[1], 0.0f, 2);
        assert(mine != NULL && ps2_ai_units_watch(w, w->ai_players[2]) == 0);
        id = mine->id;
        assert(thinks(w, MARKET) == 1);
        /* 2A0A20: it goes only for somebody whose buildings it knows. */
        assert(ps2_ai_script_enemy(w, w->ai_players[2]) == 1);
        assert(ps2_live_world_destroy_object(w, still) >= 0);
        ticks(w, 300);
        w->world_time_ms += 1300000u;
        assert(ps2_ai_units_watch(w, w->ai_players[2]) == 0);
        assert(ps2_ai_units_knows(w, 2, mine) && thinks(w, MARKET) == 0);
        assert(ps2_ai_script_enemy(w, w->ai_players[2]) == -1);
        /* When there is no more room the oldest goes. */
        room = w->ai_players[2]->units;
        room->sightings = realloc(room->sightings, PS2_AI_SIGHTINGS * sizeof *room->sightings);
        assert(room->sightings != NULL);
        room->sighting_count = room->sighting_capacity = PS2_AI_SIGHTINGS;
        for(int k = 0; k < PS2_AI_SIGHTINGS; ++k)
            room->sightings[k] = (ps2_ai_sighting_t){(int16_t)(10000 + k), 1, 1, 1, 1, 1,
                                                     w->world_time_ms - 9000u + (uint32_t)k * 2u -
                                                     (k == 77 ? 5000u : 0u)};
        assert(ps2_live_world_spawn_unit(w, 2, MILITIA, at[0] + 4.0f, at[1], 0.0f, 2) != NULL);
        for(int i = 0; i < 20 && ps2_ai_units_sighting(u, id) == NULL; ++i) {
            ticks(w, 1);
            assert(ps2_ai_units_watch(w, w->ai_players[2]) == 0);
        }
        assert(u->sighting_count == PS2_AI_SIGHTINGS && ps2_ai_units_sighting(u, id) != NULL &&
               ps2_ai_units_sighting(u, 10077) == NULL);
        for(int k = 1; k < u->sighting_count; ++k)
            assert(u->sightings[k - 1].id < u->sightings[k].id);
        stop(w, session);
    }
}

/* 294150: with the map explored, what is not in sight is to be explored again. */
static void check_renewed(void) {
    for(int rules = PS2_RULES_MINDS - 1; rules <= PS2_RULES_MINDS; ++rules) {
        const int now = rules == PS2_RULES_MINDS;
        ps2_campaign_session_t *session;
        ps2_live_world_t *w = start(SEED, rules, &session, NULL);
        ps2_ai_units_t *u = w->ai_players[2]->units;
        const int size = u->width * u->height;
        int marked[2] = {0, 0};
        ticks(w, 130);
        for(int step = 0; step < 2; ++step) {
            u->renewed_ms = w->world_time_ms - 120001u;
            assert(ps2_ai_units_watch(w, w->ai_players[2]) == 0);
            for(int i = 0; i < size; ++i)
                marked[step] += (u->marks[i >> 2] >> (i & 3) * 2 & 3) == 3;
            for(int i = 0; i < size; ++i)
                w->visibility[2]->registry->visibility_tiles[i] |= w->players[2].fog_explored_mask;
        }
        printf("to explore again: %d, then %d of %d\n", marked[0], marked[1], size);
        assert(marked[0] == 0 && (now ? marked[1] > size * 9 / 10 : marked[1] == 0));
        stop(w, session);
    }
}

/* 2C5F80: a villager told to stand its ground does not go back to its place. */
static void check_leash(void) {
    for(int rules = PS2_RULES_MINDS - 1; rules <= PS2_RULES_MINDS; ++rules) {
        const int now = rules == PS2_RULES_MINDS;
        ps2_campaign_session_t *session;
        float at[2], x;
        ps2_live_world_t *w = field(rules, &session, at);
        ps2_object_t *one = ps2_live_world_spawn_unit(w, 1, VILLAGER, at[0], at[1], 0.0f, 2);
        ps2_behavior_state_t *mind;
        assert(one != NULL && one->fC8 != NULL);
        mind = ((ps2_behavior_slot_t *)one->fC8)->state;
        assert(mind->f2B == 1);
        ticks(w, 10);
        mind->f2E = 2;
        mind->f154 = at[0] + 3.0f;
        mind->f158 = at[1];
        x = one->x;
        ticks(w, 200);
        printf("a villager out of its place moves %.2f\n", (double)(one->x - x));
        assert(now ? one->x == x : one->x > x + 1.0f);
        stop(w, session);
    }
}

/* 2B6220: the numbers no script sets also depend on the level, and on the kind of map. */
static void check_levels(void) {
    for(int rules = PS2_RULES_MINDS - 1; rules <= PS2_RULES_MINDS; ++rules) {
        const int now = rules == PS2_RULES_MINDS;
        ps2_campaign_session_t *session;
        float at[2];
        ps2_live_world_t *w = field(rules, &session, at);
        ps2_ai_player_t bare = {.player_index = 2};
        assert(session->random_map);
        w->difficulty = 3;
        assert(ps2_ai_script_create(w, &bare) == 1);
        assert(bare.script->state.number[0x10] == (now ? 2 : 4));
        assert(bare.script->state.number[0x1A] == (now ? 5 : 10));
        assert(bare.script->state.number[0x13] == (now ? 20 : 50));
        ps2_ai_script_set_number(w, &bare, 0x68, 100);
        assert(bare.script->state.number[0x68] == 1000);
        session->random_map = 0;
        ps2_ai_script_set_number(w, &bare, 0x68, 100);
        assert(bare.script->state.number[0x68] == (now ? 1300 : 1000));
        w->difficulty = 1;
        ps2_ai_script_set_number(w, &bare, 0x1A, 10);
        ps2_ai_script_set_number(w, &bare, 0xE4, 100);
        assert(bare.script->state.number[0x1A] == (now ? 8 : 10));
        assert(bare.script->state.number[0xE4] == 100);
        session->random_map = 1;
        ps2_ai_script_release(&bare);
        stop(w, session);
    }
}

/* The same bytes from a game that goes on and from one that was loaded. */
static void check_saved(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, PS2_RULES_MINDS, &session, NULL);
    ticks(w, 3000);
    reload(&w, &session, SEED);
    ticks(w, 1200);
    stop(w, session);
}

/* 202830: the units of the loser stop where they are; older rules killed them. */
static void check_loser(void) {
    ps2_campaign_session_t *session;
    for(int rules = PS2_RULES_MINDS - 1; rules <= PS2_RULES_MINDS; ++rules) {
        const int now = rules == PS2_RULES_MINDS;
        float at[2], x, y;
        ps2_live_world_t *w = field(rules, &session, at);
        ps2_object_t *o = ps2_live_world_spawn_unit(w, 2, MILITIA, at[0], at[1], 0.0f, 2);
        int32_t id;
        int before = 0, after = 0;
        assert(o != NULL);
        id = o->id;
        while(w->world_time_ms <= 60000u)
            ticks(w, 10);
        o = ps2_func_332E60(&w->registry, id);
        assert(o != NULL && o->state == 2);
        assert(ps2_live_world_order_units(w, NULL, at[0] + 6.0f, at[1], &id, 1) >= 0);
        ticks(w, 10);
        for(int i = 0; i < w->players[2].objects.count; ++i)
            before += w->players[2].objects.items[i]->state == 2;
        ps2_live_world_resign(w, 2);
        for(int i = 0; i < w->players[2].objects.count; ++i)
            after += w->players[2].objects.items[i]->state == 2;
        assert(w->players[2].fBA6 == 2 && before > 0 && after == (now ? before : 0));
        if(now) {
            x = o->x, y = o->y;
            ticks(w, 40);
            o = ps2_func_332E60(&w->registry, id);
            assert(o != NULL && o->state == 2 && o->x == x && o->y == y);
        }
        stop(w, session);
    }
}

int main(int argc, char **argv) {
    FILE *archive = open_game(argc, argv);
    check_wolf();
    check_deer();
    check_cart();
    check_refuge();
    check_facts();
    check_shares();
    check_hunt();
    check_memory();
    check_loser();
    check_renewed();
    check_leash();
    check_levels();
    check_saved();
    ps2_los_tables_release(los_tables);
    fclose(archive);
    puts("ps2 live minds: ok");
    return 0;
}
