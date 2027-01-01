/* What the computers' scripts order and ask, their walls, and how they answer
 * an attack, in running games. */
#include "ps2_live_test_game.h"

#include "ps2_ai_script.h"
#include "ps2_ai_units.h"
#include "ps2_ai_site.h"
#include "ps2_tribe.h"

#include <time.h>

enum { TOWN_CENTRE = 109, MARKET = 84, STONE_WALL = 117, KNIGHT = 38, MANGONEL = 280, SEED = 77 };

static ps2_ai_player_t *computer(const ps2_live_world_t *w) {
    ps2_ai_player_t *ai = w->ai_players[2];
    assert(ai != NULL && ai->script != NULL);
    return ai;
}

static ps2_object_t *first(const ps2_live_world_t *w, int player, int id) {
    const ps2_object_list_t *own = &w->players[player].objects;
    for(int16_t i = 0; i < own->count; ++i)
        if(own->items[i] != NULL && own->items[i]->master != NULL && own->items[i]->state == 2 &&
           own->items[i]->master->id == id)
            return own->items[i];
    return NULL;
}

static int count(const ps2_live_world_t *w, int player, int id) {
    const ps2_object_list_t *own = &w->players[player].objects;
    int n = 0;
    for(int16_t i = 0; i < own->count; ++i)
        n += own->items[i] != NULL && own->items[i]->master != NULL && own->items[i]->state <= 2 &&
             own->items[i]->master->id == id;
    return n;
}

static ps2_object_t *add(ps2_live_world_t *w, int player, int id, float x, float y) {
    ps2_object_t *o = ps2_live_world_spawn_unit(w, player, (int16_t)id, x, y, 0.0f, 2);
    assert(o != NULL);
    return o;
}

/* Runs one action as a rule of the script would. */
static int run(ps2_live_world_t *w, const char *name, int32_t a, int32_t b, int32_t c) {
    static const int8_t nobody[11];
    const int32_t value[3] = {a, b, c};
    ps2_ai_action_t act = {0};
    assert(ps2_ai_script_action(name, value, 3, &act) == 1);
    return ps2_ai_script_run(w, computer(w), &act, nobody);
}

static int32_t ask(const ps2_live_world_t *w, int fact, int who, int id, int32_t arg) {
    return ps2_ai_script_value(w, computer(w), fact, who, id, arg);
}

/* Whether the computer's own rules stay out of it: the tests give the orders. */
static void quiet(ps2_live_world_t *w) {
    ps2_ai_player_t *ai = computer(w);
    for(int i = 0; i < ai->rule_count; ++i)
        ai->rules[i].disabled = 1;
}

static void check_orders(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, PS2_RULES_CURRENT, &session, NULL);
    ps2_object_player_t *me = &w->players[1], *pc = &w->players[2];
    ps2_ai_script_state_t *s;
    ps2_object_t *town;
    float mine, theirs;
    int before;
    ticks(w, 20);
    quiet(w);
    town = first(w, 2, TOWN_CENTRE);
    assert(town != NULL);
    s = &computer(w)->script->state;

    /* A tribute from the person is counted, and forgotten only by the memory. */
    me->resources[0] = 1000.0f;
    add(w, 1, MARKET, first(w, 1, TOWN_CENTRE)->x + 8.0f, first(w, 1, TOWN_CENTRE)->y);
    theirs = pc->resources[0];
    assert(ps2_live_world_tribute(w, 1, 2, 0, 100.0f, me->resources[46]) > 0);
    assert(pc->resources[0] == theirs + 100.0f);
    assert(s->tribute[1][0] == 100 && s->tribute_memory[1][0] == 100);
    assert(run(w, "clear-tribute-memory", 1, 0, 0) == 1);
    assert(s->tribute[1][0] == 100 && s->tribute_memory[1][0] == 0);

    /* The computer cannot send any without a market. */
    pc->resources[3] = 500.0f;
    mine = me->resources[3];
    assert(run(w, "tribute-to-player", 1, 3, 100) == 0 && me->resources[3] == mine);
    add(w, 2, MARKET, town->x + 8.0f, town->y);
    assert(run(w, "tribute-to-player", 1, 3, 100) > 0);
    assert(me->resources[3] == mine + 100.0f && pc->resources[3] < 400.0f);

    /* What is set aside is given back to spend. */
    assert(run(w, "set-escrow-percentage", 0, 40, 0) == 1 && pc->resource_f5C[0] == 0.4f);
    pc->resource_f4C[0] = 50.0f;
    assert(run(w, "release-escrow", 0, 0, 0) == 1 && pc->resource_f4C[0] == 0.0f);

    assert(run(w, "set-stance", 1, 0, 0) >= 0 && w->diplomacy[2][1] == 0);
    assert(run(w, "set-stance", 1, 3, 0) >= 0 && w->diplomacy[2][1] == 3);
    s->taunt[4] = 1;
    assert(run(w, "acknowledge-taunt", 1, 5, 0) == 1 && s->taunt[4] == 0);
    assert(run(w, "set-doctrine", 7, 0, 0) == 1 && s->doctrine == 7);
    assert(run(w, "chat-to-player-using-id", 1, 22322, 0) >= 0);

    before = count(w, 2, MARKET);
    assert(before == 1 && run(w, "delete-building", MARKET, 0, 0) >= 0);
    ticks(w, 40);
    assert(count(w, 2, MARKET) == 0);
    assert(run(w, "spy", 0, 0, 0) == 0); /* only in a regicide */
    reload(&w, &session, SEED);
    s = &computer(w)->script->state;
    assert(s->tribute[1][0] == 100 && s->doctrine == 7);
    assert(run(w, "resign", 0, 0, 0) == 1 && w->players[2].fBA6 == 2);
    ticks(w, 100);
    stop(w, session);
    puts("orders: ok");
}

/* 282530 and 282650: a kind without a finished one is left alone, and then the
 * first of the list goes, be it a foundation or not. */
static void check_deletes(int rules) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, rules, &session, NULL);
    const int now = rules >= PS2_RULES_DELETES;
    ps2_object_t *town, *site, *market;
    int32_t site_id, market_id;
    ticks(w, 20);
    quiet(w);
    town = first(w, 2, TOWN_CENTRE);
    assert(town != NULL && first(w, 2, MARKET) == NULL);
    site = ps2_live_world_spawn_unit(w, 2, MARKET, town->x + 9.0f, town->y, 0.0f, 0);
    assert(site != NULL && site->state == 0);
    site_id = site->id;
    assert(run(w, "delete-building", MARKET, 0, 0) == 0);
    assert(ps2_func_332E60(&w->registry, site_id) == site && site->state == 0);

    market = add(w, 2, MARKET, town->x, town->y + 9.0f);
    market_id = market->id;
    assert(run(w, "delete-building", MARKET, 0, 0) >= 0);
    ticks(w, 40);
    site = ps2_func_332E60(&w->registry, site_id);
    market = ps2_func_332E60(&w->registry, market_id);
    assert((site != NULL && site->state == 0) == !now);
    assert((market != NULL && market->state == 2) == now);
    stop(w, session);
    printf("deletes, rules %d: ok\n", rules);
}

/* Who becomes an ally during the game gets a team in the achievements. */
static void check_team_numbers(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, PS2_RULES_CURRENT, &session, NULL);
    ps2_score_summary_t sum;
    ps2_live_world_score_summary(w, &sum);
    assert(sum.team[1] < 2 && sum.team[2] < 2);
    assert(ps2_live_world_set_stance(w, 1, 2, 0) == 1);
    assert(ps2_live_world_set_allied_victory(w, 1, 1) == 1);
    assert(ps2_live_world_set_allied_victory(w, 2, 1) == 1);
    ps2_live_world_score_summary(w, &sum);
    assert(sum.team[1] < 2 && sum.team[2] < 2);
    assert(ps2_live_world_set_stance(w, 2, 1, 0) == 1);
    ps2_live_world_score_summary(w, &sum);
    assert(sum.team[1] == 2 && sum.team[2] == 2);
    stop(w, session);
    puts("team numbers: ok");
}

/* Treason: the king of the enemy in sight for the one who pays, a notice for
 * the player when it is the computer who does it. */
static void check_treason(void) {
    enum { KING = 0x1B2, CASTLE = 82, EYE = 0x2B9 };
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, PS2_RULES_CURRENT, &session, NULL);
    ps2_live_alert_icon_t icon;
    ps2_live_cmd_t orders[40];
    ps2_object_t *castle;
    int listed, button = 0;
    ticks(w, 20);
    quiet(w);
    castle = add(w, 1, CASTLE, first(w, 1, TOWN_CENTRE)->x + 10.0f, first(w, 1, TOWN_CENTRE)->y);
    add(w, 1, KING, castle->x + 4.0f, castle->y);
    add(w, 2, CASTLE, first(w, 2, TOWN_CENTRE)->x + 10.0f, first(w, 2, TOWN_CENTRE)->y);
    add(w, 2, KING, first(w, 2, CASTLE)->x + 4.0f, first(w, 2, CASTLE)->y);
    assert(ps2_live_world_select(w, castle, 0) == 1);
    listed = ps2_live_world_list_commands(w, orders, 40);
    for(int i = 0; i < listed; ++i)
        assert(orders[i].kind != PS2_LIVE_CMD_TREASON);
    session->regicide = 1;
    listed = ps2_live_world_list_commands(w, orders, 40);
    for(int i = 0; i < listed; ++i)
        button += orders[i].kind == PS2_LIVE_CMD_TREASON && orders[i].icon == 0x3A;
    assert(button == 1);
    w->players[1].resources[3] = 399.0f;
    assert(ps2_live_world_spy(w, 1) == 0 && w->players[1].resources[3] == 399.0f);
    while(ps2_live_world_pop_alert_icon(w, &icon) > 0) {}
    w->players[1].resources[3] = 450.0f;
    assert(ps2_live_world_spy(w, 1) == 1 && w->players[1].resources[3] == 50.0f);
    assert(count(w, 1, EYE) == 1 && count(w, 2, EYE) == 0);
    assert(ps2_live_world_pop_alert_icon(w, &icon) == 0);
    w->diplomacy[2][1] = 3;
    w->players[2].resources[3] = 400.0f;
    assert(ps2_live_world_spy(w, 2) == 1 && count(w, 2, EYE) == 1);
    assert(ps2_live_world_pop_alert_icon(w, &icon) > 0 && icon.frame == 6 && icon.player == -1);
    stop(w, session);
    puts("treason: ok");
}

/* Walls of stone and gates are of the feudal age. */
static void allow_stone(ps2_live_world_t *w) {
    static const int16_t id[] = {STONE_WALL, 0x1E7, 0x1EA, 0x299, 0x2A1};
    for(size_t i = 0; i < sizeof id / sizeof *id; ++i) {
        assert(w->players[2].master[id[i]] != NULL);
        ((ps2_object_master_t *)(uintptr_t)w->players[2].master[id[i]])->f42 = 1;
    }
}

static void check_walls(int seed) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(seed, PS2_RULES_CURRENT, &session, NULL);
    ps2_ai_player_t *ai = computer(w);
    const ps2_object_t *town = first(w, 2, TOWN_CENTRE);
    ps2_ai_wall_t *wall = &ai->script->state.wall[1];
    int placed, gates = 0, longest = 0;
    assert(town != NULL);
    ticks(w, 20);
    quiet(w);
    allow_stone(w);
    for(int k = 0; k < PS2_AI_WALLS; ++k) {
        const ps2_ai_wall_t *p = &ai->script->state.wall[k];
        int length = 0;
        for(int i = 0; i < p->count; ++i) {
            const ps2_ai_wall_segment_t *g = &ai->script->segments[k][i];
            const int dx = abs(g->x2 - g->x1), dy = abs(g->y2 - g->y1);
            assert(dx == 0 || dy == 0 || dx == dy);
            assert(g->length == (dx > dy ? dx : dy) + 1);
            length += g->length;
            if(!g->natural && g->length > longest)
                longest = g->length;
        }
        assert(length == p->length);
        printf("walls: seed %d perimeter %d: %d pieces, %d tiles, %d wide\n", seed, k + 1,
               p->count, p->length, p->wide);
    }
    if(getenv("WALLS_MAP") != NULL)
        for(int y = 0; y < w->map_copy.height; ++y) {
            for(int x = 0; x < w->map_copy.width; ++x) {
                char c = (int)town->x == x && (int)town->y == y ? 'T' : '.';
                for(int k = 0; k < PS2_AI_WALLS; ++k)
                    for(int i = 0; i < ai->script->state.wall[k].count; ++i) {
                        const ps2_ai_wall_segment_t *g = &ai->script->segments[k][i];
                        const int n = g->length - 1;
                        for(int t = 0; t <= n; ++t)
                            if(g->x1 + (n ? (g->x2 - g->x1) / n * t : 0) == x &&
                               g->y1 + (n ? (g->y2 - g->y1) / n * t : 0) == y)
                                c = g->natural ? '~' : (char)('1' + k);
                    }
                putchar(c);
            }
            putchar('\n');
        }
    assert(longest > 3);

    /* Nothing is built before the perimeter is enabled and has been seen. */
    assert(ask(w, PS2_AI_FACT_WALL_DONE, 0, 2, 0) == 100);
    assert(run(w, "enable-wall-placement", 2, 0, 0) == 1 && wall->enabled);
    assert(run(w, "build-wall", 2, STONE_WALL, 0) == 0);
    for(int i = 0; i < w->map_copy.width * w->map_copy.height; ++i)
        w->registry.visibility_tiles[i] |= w->players[2].fog_explored_mask;
    ticks(w, 40 * (ai->script->state.wall[0].count + wall->count + 4));
    assert(wall->unseen == 0 && wall->missing > 0);
    printf("walls: %d of %d tiles are missing, %d%% done\n", wall->missing, wall->length,
           wall->done);
    w->players[2].resources[2] = 0.0f;
    assert(run(w, "build-wall", 2, STONE_WALL, 0) == 1 && count(w, 2, STONE_WALL) == 0);
    w->players[2].resources[2] = 3000.0f;
    placed = 0;
    for(int i = 0; i < wall->count; ++i) {
        assert(run(w, "build-wall", 2, STONE_WALL, 0) >= 0);
        ticks(w, 40 * (wall->count + 1));
    }
    placed = count(w, 2, STONE_WALL);
    printf("walls: %d sites for %d stone, %d%% done\n", placed,
           (int)(3000.0f - w->players[2].resources[2]), wall->done);
    if(getenv("WALLS_MAP") != NULL)
        for(int y = 0; y < w->map_copy.height; ++y) {
            for(int x = 0; x < w->map_copy.width; ++x) {
                char c = '.';
                const ps2_object_list_t *own = &w->players[2].objects;
                for(int i = 0; i < wall->count; ++i) {
                    const ps2_ai_wall_segment_t *g = &ai->script->segments[1][i];
                    const int n = g->length - 1;
                    for(int t = 0; t <= n; ++t)
                        if(g->x1 + (n ? (g->x2 - g->x1) / n * t : 0) == x &&
                           g->y1 + (n ? (g->y2 - g->y1) / n * t : 0) == y)
                            c = g->natural ? '~' : 'o';
                }
                for(int16_t i = 0; i < own->count; ++i)
                    if(own->items[i]->master->unit_class == 27 && (int)own->items[i]->x == x &&
                       (int)own->items[i]->y == y)
                        c = own->items[i]->state == 2 ? 'W' : 'w';
                putchar(c);
            }
            putchar('\n');
        }
    assert(placed > 0 && wall->done > 0);
    reload(&w, &session, seed);
    ai = computer(w);
    wall = &ai->script->state.wall[1];
    assert(count(w, 2, STONE_WALL) == placed && wall->enabled);

    /* A gate takes the place of the walls under it. */
    {
        ps2_ai_wall_segment_t *g = NULL;
        ps2_object_player_t *pl = &w->players[2];
        for(int i = 0; i < wall->count && g == NULL; ++i)
            if(ai->script->segments[1][i].master != -1 && ai->script->segments[1][i].length > 3)
                g = &ai->script->segments[1][i];
        assert(g != NULL);
        allow_stone(w); /* loading works it out again from what is known */
        assert(ps2_ai_best_unit(pl, 0x1E7) >= 0);
        pl->resources[2] = 500.0f;
        placed = count(w, 2, STONE_WALL);
        gates = ps2_ai_walls_gate(w, ai, 1);
        ticks(w, 40);
        printf("walls: gate %d, %d walls went, %d stone left\n", gates,
               placed - count(w, 2, STONE_WALL), (int)pl->resources[2]);
        assert(gates == 1 && pl->resources[2] < 500.0f && count(w, 2, STONE_WALL) < placed);
        reload(&w, &session, seed);
    }
    stop(w, session);
}

static const ps2_object_t *aim(const ps2_object_t *o) {
    return o->fCC != NULL && o->fCC->head != NULL && o->fCC->head->action != NULL ?
        o->fCC->head->action->target : NULL;
}

/* Soldiers next to the town go for whoever hits a villager there. */
static void check_defence(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, PS2_RULES_CURRENT, &session, NULL);
    ps2_object_t *town, *victim, *enemy, *guard[4];
    ps2_ai_script_state_t *s;
    int came = 0, t;
    ticks(w, 20);
    war(w);
    quiet(w);
    town = first(w, 2, TOWN_CENTRE);
    victim = first(w, 2, VILLAGER);
    if(victim == NULL)
        victim = add(w, 2, VILLAGER, town->x + 4.0f, town->y + 4.0f);
    s = &computer(w)->script->state;
    for(int i = 0; i < 4; ++i)
        guard[i] = add(w, 2, MILITIA, town->x - 5.0f, town->y - 3.0f + (float)i);
    enemy = add(w, 1, KNIGHT, victim->x + 1.0f, victim->y + 1.0f);
    choose(w, &enemy, 1);
    assert(ps2_live_world_order(w, victim, victim->x, victim->y) >= 0);
    for(t = 0; t < 400 && !s->under_attack; ++t)
        ticks(w, 1);
    assert(s->under_attack && s->hits[1] > 0 && s->attacked_count > 0);
    for(int i = 0; i < 4; ++i)
        came += aim(guard[i]) == enemy;
    printf("defence: heard after %d steps, %d of 4 soldiers go for it\n", t, came);
    assert(came == 4);
    reload(&w, &session, SEED);
    s = &computer(w)->script->state;
    assert(s->under_attack && s->hits[1] > 0);
    for(t = 0; t < 2400 && s->under_attack; ++t)
        ticks(w, 1);
    printf("defence: quiet again after %d steps\n", t);
    assert(t < 2400);
    stop(w, session);
}

static float apart(const ps2_object_t *a, const ps2_object_t *b) {
    return hypotf(a->x - b->x, a->y - b->y);
}

/* set-difficulty-parameter: how the units of a computer keep their distance and
 * get out of the way; and the least range of who has one, whoever owns it. */
static void check_distance(void) {
    float far[2] = {0.0f, 0.0f};
    for(int seldom = 0; seldom <= 100; seldom += 100) {
        ps2_campaign_session_t *session;
        ps2_live_world_t *w = start(SEED, PS2_RULES_CURRENT, &session, NULL);
        ps2_object_t *archer, *soldier;
        float from[2], to[2];
        ticks(w, 20);
        war(w);
        quiet(w);
        assert(run(w, "set-difficulty-parameter", 0, seldom, 0) == 1 &&
               run(w, "set-difficulty-parameter", 1, seldom, 0) == 1);
        find_field(w, 14.0f, from, to);
        archer = add(w, 2, ARCHER, from[0] + 7.0f, from[1]);
        soldier = add(w, 1, MILITIA, from[0] + 5.0f, from[1]);
        soldier->hitpoints = archer->hitpoints = 5000.0f;
        for(int t = 0; t < 400; ++t) {
            const float gone = hypotf(archer->x - from[0] - 7.0f, archer->y - from[1]);
            ticks(w, 1);
            if(gone > far[seldom / 100])
                far[seldom / 100] = gone;
        }
        assert(soldier->hitpoints < 5000.0f);
        stop(w, session);
    }
    printf("distance: an archer goes %.2f away, or %.2f\n", far[0], far[1]);
    assert(far[0] > 4.0f && far[1] < 1.0f);
    {
        ps2_campaign_session_t *session;
        ps2_live_world_t *w = start(SEED, PS2_RULES_CURRENT, &session, NULL);
        ps2_object_t *mangonel, *soldier, *ram;
        float from[2], to[2], most = 0.0f;
        int back = 0;
        ticks(w, 20);
        war(w);
        quiet(w);
        find_field(w, 14.0f, from, to);
        ram = add(w, 1, RAM, from[0] + 9.0f, from[1]);
        soldier = add(w, 2, MILITIA, from[0] + 8.0f, from[1]);
        ram->hitpoints = soldier->hitpoints = 5000.0f;
        ticks(w, 60);
        assert(aim(soldier) == ram);
        mangonel = add(w, 1, MANGONEL, from[0] + 2.0f, from[1]);
        choose(w, &mangonel, 1);
        assert(ps2_live_world_order(w, soldier, soldier->x, soldier->y) >= 0);
        for(int t = 0; t < 1200; ++t) {
            ticks(w, 1);
            if(apart(soldier, ram) > most)
                most = apart(soldier, ram);
            back |= most > 2.0f && aim(soldier) != NULL;
        }
        printf("dodge: the soldier goes %.2f away and fights again %d\n", most, back);
        assert(most > 2.0f && back);
        stop(w, session);
    }
    for(int owner = 1; owner <= 2; ++owner) {
        ps2_campaign_session_t *session;
        ps2_live_world_t *w = start(SEED, PS2_RULES_CURRENT, &session, NULL);
        ps2_object_t *mangonel, *ram;
        float from[2], to[2], most = 0.0f;
        int fired = -1;
        ticks(w, 20);
        war(w);
        quiet(w);
        find_field(w, 14.0f, from, to);
        mangonel = add(w, owner, MANGONEL, from[0] + 6.0f, from[1]);
        ram = add(w, 3 - owner, RAM, from[0] + (owner == 1 ? 8.0f : 11.0f), from[1]);
        ram->hitpoints = 5000.0f;
        if(owner == 1) {
            choose(w, &mangonel, 1);
            assert(ps2_live_world_order(w, ram, ram->x, ram->y) >= 0);
        }
        for(int t = 0; t < 600 && fired < 0; ++t) {
            ticks(w, 1);
            if(apart(mangonel, ram) > most)
                most = apart(mangonel, ram);
            if(mangonel->fF8 > 0)
                fired = t;
        }
        printf("mangonel of %d: least %.1f, away to %.2f, fires after %d\n", owner,
               mangonel->master->f118, most, fired);
        assert(fired >= 0 && most >= mangonel->master->f118);
        stop(w, session);
    }
}

/* A building that does not shoot tells its player too. */
static void check_building(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, PS2_RULES_CURRENT, &session, NULL);
    ps2_object_t *town, *house, *enemy;
    ps2_ai_script_state_t *s;
    int32_t before;
    int t;
    ticks(w, 20);
    war(w);
    quiet(w);
    town = first(w, 2, TOWN_CENTRE);
    house = add(w, 2, HOUSE, town->x + 7.0f, town->y + 1.0f);
    enemy = add(w, 1, KNIGHT, town->x + 9.0f, town->y + 1.0f);
    s = &computer(w)->script->state;
    before = s->hostility[1];
    choose(w, &enemy, 1);
    assert(ps2_live_world_order(w, house, house->x, house->y) >= 0);
    for(t = 0; t < 400 && s->hits[1] == 0; ++t)
        ticks(w, 1);
    printf("defence: house heard after %d steps, hostility %d to %d\n", t, (int)before,
           (int)s->hostility[1]);
    assert(s->hits[1] > 0 && s->under_attack);
    stop(w, session);
}

/* What a computer looks after in its town: repairs, loads, the garrison and
 * what the enemy builds there. */
static void check_town(void) {
    enum { CASTLE = 82, BARRACKS = 12, WATCH_TOWER = 79 };
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, PS2_RULES_CURRENT, &session, NULL);
    ps2_object_t *town, *castle, *worker, *enemy, *barracks, *guard[3];
    float start_hp;
    int t, came = 0;
    ticks(w, 20);
    war(w);
    quiet(w);
    town = first(w, 2, TOWN_CENTRE);
    castle = add(w, 2, CASTLE, town->x + 9.0f, town->y + 1.0f);
    for(int i = 0; i < 4; ++i) {
        w->players[2].resources[i] = 5000.0f;
        add(w, 2, VILLAGER, town->x + 6.0f, town->y - 4.0f + (float)i);
    }
    castle->hitpoints = start_hp = (float)castle->master->hitpoints * 0.5f;
    computer(w)->script->state.number[0xA7] = 0; /* no wait before the first repair */
    for(t = 0; t < 1200 && castle->hitpoints < start_hp + 20.0f; ++t)
        ticks(w, 1);
    printf("town: the castle goes from %.0f to %.0f in %d steps\n", start_hp, castle->hitpoints, t);
    assert(castle->hitpoints >= start_hp + 20.0f);
    castle->hitpoints = (float)castle->master->hitpoints;

    worker = add(w, 2, VILLAGER, town->x - 6.0f, town->y + 2.0f);
    worker->carried_amount = 6.0f;
    worker->carried_resource = 3;
    start_hp = w->players[2].resources[3];
    for(t = 0; t < 600 && w->players[2].resources[3] < start_hp + 6.0f; ++t)
        ticks(w, 1);
    printf("town: an idle villager leaves its load after %d steps\n", t);
    assert(w->players[2].resources[3] >= start_hp + 6.0f);

    worker = NULL; /* whatever its trade is by now */
    for(int16_t i = 0; i < w->players[2].objects.count && worker == NULL; ++i)
        if(w->players[2].objects.items[i]->master->unit_class == 4)
            worker = w->players[2].objects.items[i];
    assert(ps2_live_world_garrison_unit(w, worker, town) >= 0);
    for(t = 0; t < 1200 && worker->f1C == NULL; ++t)
        ticks(w, 1);
    printf("town: a villager is in after %d steps\n", t);
    assert(worker->f1C == town);
    enemy = add(w, 1, KNIGHT, town->x - 5.0f, town->y);
    enemy->hitpoints = 1e6f;
    ps2_live_world_stop_unit(w, enemy);
    ticks(w, 100);
    assert(worker->f1C == town); /* not while somebody waits outside */
    assert(ps2_live_world_destroy_object(w, enemy) >= 0);
    for(t = 0; t < 1200 && worker->f1C != NULL; ++t)
        ticks(w, 1);
    printf("town: and out %d steps after the enemy is gone\n", t);
    assert(worker->f1C == NULL);

    for(int i = 0; i < 3; ++i)
        guard[i] = add(w, 2, MILITIA, town->x - 6.0f, town->y - 3.0f + (float)i);
    barracks = add(w, 1, BARRACKS, town->x - 10.0f, town->y - 1.0f); /* they see it */
    barracks->hitpoints = 5000.0f;
    for(t = 0; t < 400 && came < 3; ++t) {
        ticks(w, 1);
        came = 0;
        for(int i = 0; i < 3; ++i)
            came += aim(guard[i]) == barracks;
    }
    printf("town: %d of 3 soldiers go for the barracks after %d steps\n", came, t);
    assert(came == 3);

    /* Without soldiers two villagers go for one that builds there. */
    for(int i = 0; i < 3; ++i)
        assert(ps2_live_world_destroy_object(w, guard[i]) >= 0);
    assert(ps2_live_world_destroy_object(w, barracks) >= 0);
    for(int16_t i = 0; i < w->players[2].objects.count; ++i) {
        ps2_object_t *o = w->players[2].objects.items[i];
        if(o != NULL && o->master != NULL && o->state == 2 && o->master->type == GENIE_UNIT_CREATABLE &&
           o->master->unit_class != 4)
            assert(ps2_live_world_destroy_object(w, o) >= 0);
    }
    enemy = add(w, 1, VILLAGER, town->x - 13.0f, town->y);
    for(int i = 0; i < 3; ++i)
        add(w, 2, VILLAGER, town->x - 9.0f, town->y - 1.0f + (float)i);
    enemy->hitpoints = 1e6f;
    for(int i = 0; i < 4; ++i)
        w->players[1].resources[i] = 5000.0f;
    for(int i = 0; i < 12 && count(w, 1, HOUSE) == 0; ++i)
        (void)ps2_live_world_place_building_for(w, 1, HOUSE, town->x - 15.0f + (float)(i % 4),
                                                town->y + 6.0f - (float)i);
    choose(w, &enemy, 1);
    {
        ps2_object_t *site = NULL;
        for(int16_t i = 0; i < w->players[1].objects.count; ++i)
            if(w->players[1].objects.items[i] != NULL && w->players[1].objects.items[i]->state == 0)
                site = w->players[1].objects.items[i];
        assert(site != NULL && ps2_live_world_order(w, site, site->x, site->y) >= 0);
    }
    for(t = 0, came = 0; t < 1200 && came < 2; ++t) {
        ticks(w, 1);
        came = 0;
        for(int16_t i = 0; i < w->players[2].objects.count; ++i) {
            const ps2_object_t *o = w->players[2].objects.items[i];
            came += o != NULL && o->master != NULL && o->state == 2 && o->master->unit_class == 4 &&
                    aim(o) == enemy;
        }
    }
    printf("town: %d villagers go for a builder after %d steps\n", came, t);
    assert(came == 2);
    stop(w, session);
}

static int32_t inside(const ps2_object_t *building) {
    return ps2_func_268530(building);
}

static int around(const ps2_live_world_t *w, int unit_class, float x, float y, float reach) {
    int n = 0;
    for(int k = 0; k < 2; ++k) {
        const ps2_object_list_t *list = k == 0 ? &w->players[0].objects : &w->players[0].flag1_objects;
        for(int16_t i = 0; i < list->count; ++i) {
            const ps2_object_t *o = list->items[i];
            n += o != NULL && o->master != NULL && o->master->unit_class == unit_class &&
                 o->state <= 3 && fabsf(o->x - x) <= reach && fabsf(o->y - y) <= reach;
        }
    }
    return n;
}

/* A villager hit at its work far from town: the foundation goes, and for a
 * minute nobody is sent to gather near there; a saved game remembers it. */
static void check_run_away(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, PS2_RULES_CURRENT, &session, NULL);
    ps2_object_t *town, *worker, *enemy, *site = NULL;
    float from[2], to[2];
    int x, y, t, id;
    ticks(w, 20);
    war(w);
    quiet(w);
    town = first(w, 2, TOWN_CENTRE);
    find_field(w, 14.0f, from, to);
    assert(hypotf(from[0] - town->x, from[1] - town->y) > 14.0f);
    worker = add(w, 2, VILLAGER, from[0] + 3.0f, from[1]);
    ticks(w, 40); /* it looks around */
    w->players[2].resources[1] = 1000.0f;
    assert(ps2_live_world_place_building_for(w, 2, HOUSE, from[0] + 6.0f, from[1]) > 0);
    for(int16_t i = 0; i < w->players[2].objects.count; ++i) {
        ps2_object_t *o = w->players[2].objects.items[i];
        if(o != NULL && o->master != NULL && o->master->id == HOUSE && o->state == 0)
            site = o;
    }
    assert(site != NULL);
    id = site->id;
    assert(ps2_func_13A280(worker, site, -1, site->x, site->y, site->z, &w->action_queue_view) >= 0);
    ticks(w, 10);
    assert(aim(worker) == site);
    enemy = add(w, 1, KNIGHT, worker->x - 1.0f, worker->y);
    enemy->hitpoints = 5000.0f;
    choose(w, &enemy, 1);
    assert(ps2_live_world_order(w, worker, worker->x, worker->y) >= 0);
    for(t = 0; t < 400 && !computer(w)->sites->danger[0].used; ++t)
        ticks(w, 1);
    assert(t < 400);
    x = computer(w)->sites->danger[0].x;
    y = computer(w)->sites->danger[0].y;
    ticks(w, 2);
    site = NULL;
    for(int16_t i = 0; i < w->players[2].objects.count; ++i) {
        ps2_object_t *o = w->players[2].objects.items[i];
        if(o != NULL && o->id == id && o->state == 0)
            site = o;
    }
    printf("run: the villager leaves %d,%d after %d steps, foundation %s\n", x, y, t,
           site == NULL ? "given up" : "still there");
    assert(site == NULL);
    assert(ps2_ai_site_dangerous(w, computer(w), x + 6, y) == 1 &&
           ps2_ai_site_dangerous(w, computer(w), x + 7, y) == 0);
    reload(&w, &session, SEED);
    assert(ps2_ai_site_dangerous(w, computer(w), x + 6, y) == 1);
    w->world_time_ms += 600000u;
    assert(ps2_ai_site_dangerous(w, computer(w), x, y) == 0);
    stop(w, session);
}

/* Where the computer builds: camps beside what they take, farms around the
 * town centre, and nothing where it has been hit. */
static void check_sites(int seed) {
    enum { MILL = 68, LUMBER = 562, CAMP = 584, FARM = 50, BARRACKS = 12, TOWER = 79 };
    static const int16_t built[] = {LUMBER, CAMP, MILL, FARM, HOUSE, BARRACKS, TOWER};
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(seed, PS2_RULES_CURRENT, &session, NULL);
    ps2_ai_player_t *ai;
    const ps2_object_t *town;
    float at[7][2], x, y;
    clock_t begun;
    ticks(w, 20);
    quiet(w);
    ai = computer(w);
    town = first(w, 2, TOWN_CENTRE);
    assert(ai->sites != NULL);
    for(int i = 0; i < w->map_copy.width * w->map_copy.height; ++i)
        w->registry.visibility_tiles[i] |= w->players[2].fog_explored_mask;
    ai->script->state.number[0x4A] = 20;
    ai->script->state.number[0x56] = ai->script->state.number[0x57] = 30;
    for(int k = 0; k < 7; ++k) {
        begun = clock();
        assert(ps2_ai_site_find(w, ai, built[k], NULL, 3, &at[k][0], &at[k][1]) == 1);
        printf("sites: seed %d, building %d at %.1f,%.1f, %.1f from the town centre, %.2f ms\n", seed,
               built[k], at[k][0], at[k][1], hypotf(at[k][0] - town->x, at[k][1] - town->y),
               (double)(clock() - begun) * 1000.0 / CLOCKS_PER_SEC);
    }
    printf("sites: %d trees, %d gold and %d bushes beside their camps\n",
           around(w, 15, at[0][0], at[0][1], 4.0f), around(w, 32, at[1][0], at[1][1], 5.0f),
           around(w, 7, at[2][0], at[2][1], 5.0f));
    assert(around(w, 15, at[0][0], at[0][1], 4.0f) >= 5);
    assert(around(w, 32, at[1][0], at[1][1], 5.0f) >= 3);
    assert(around(w, 7, at[2][0], at[2][1], 5.0f) >= 3);
    assert(hypotf(at[3][0] - town->x, at[3][1] - town->y) < 8.0f);

    /* Five minutes away from where it was hit. */
    x = at[4][0];
    y = at[4][1];
    ps2_ai_site_fight(w, ai, (int)x, (int)y, (int)x, (int)y, 2);
    assert(ps2_ai_site_find(w, ai, HOUSE, NULL, -1, &at[4][0], &at[4][1]) == 1);
    printf("sites: the house goes to %.1f,%.1f after a fight\n", at[4][0], at[4][1]);
    assert(fabsf(at[4][0] - x) > 4.0f || fabsf(at[4][1] - y) > 4.0f);

    /* Nobody builds on what it has not seen, nor castles on a slope. */
    {
        int unseen = 0, seen = 0, steep = 0;
        for(int i = 0; i < w->map_copy.width * w->map_copy.height; ++i)
            w->registry.visibility_tiles[i] &= ~w->players[1].fog_explored_mask;
        for(int k = 0; k < 2; ++k) {
            for(int ty = 6; ty < w->map_copy.height - 6; ++ty)
                for(int tx = 6; tx < w->map_copy.width - 6; ++tx) {
                    const float px = (float)tx, py = (float)ty;
                    const int free_place = empty_site(w, 82, px, py) == 1;
                    const int allowed = ps2_live_world_site_clear(w, 82, px, py);
                    if(k == 0)
                        unseen += allowed;
                    else {
                        seen += allowed;
                        steep += free_place && !allowed;
                    }
                    assert(!allowed || free_place);
                }
            for(int i = 0; i < w->map_copy.width * w->map_copy.height; ++i)
                w->registry.visibility_tiles[i] |= w->players[1].fog_explored_mask;
        }
        printf("sites: %d places for a castle in sight of %d, %d too steep\n", unseen, seen,
               steep);
        assert(unseen * 3 < seen && steep > 0);
    }
    stop(w, session);
}

/* Two allied computers against the person: villagers go in, the ally turns
 * against the attacker, and both hear what is said to everybody. 2BF4A0: an
 * ally that may not attack yet does nothing. */
static void check_allies(int deaf) {
    ps2_rms_config_t map = {.map_size = 96, .player_count = 3, .player_civ = 1, .ai_civ = 13,
                            .difficulty = 1, .population = 75, .rules = PS2_RULES_CURRENT,
                            .seed = SEED};
    char message[256] = "";
    ps2_campaign_session_t *session = ps2_rms_generate_session(&map, los_tables, message,
                                                               sizeof message);
    ps2_live_world_t *w;
    ps2_ai_script_state_t *s, *ally;
    ps2_object_t *town, *enemy;
    int32_t id;
    float x, y;
    int t, taunt = 0, before, most = 0;
    assert(session != NULL);
    session->rules = map.rules;
    w = ps2_live_world_create_consuming(session, elf_path);
    assert(w != NULL && w->ai_players[3] != NULL && w->ai_players[3]->script != NULL);
    ticks(w, 20);
    war(w);
    quiet(w);
    for(int i = 0; i < w->ai_players[3]->rule_count; ++i)
        w->ai_players[3]->rules[i].disabled = 1;
    assert(ps2_live_world_set_stance(w, 2, 3, 0) >= 0 && ps2_live_world_set_stance(w, 3, 2, 0) >= 0);
    s = &computer(w)->script->state;
    ally = &w->ai_players[3]->script->state;

    for(id = 1; id < 30000 && taunt == 0; ++id) { /* a text that starts with a number */
        const char *text = ps2_ui_string((unsigned)id);
        const int number = text != NULL ? atoi(text) : 0;
        if(number >= 1 && number <= 30)
            taunt = number;
    }
    assert(taunt != 0 && run(w, "chat-to-all-using-id", id - 1, 0, 0) >= 0);
    assert(ally->taunt[taunt - 1] == 2 && s->taunt[taunt - 1] == 0);

    add(w, 2, MILITIA, 4.0f + first(w, 2, TOWN_CENTRE)->x, 5.0f + first(w, 2, TOWN_CENTRE)->y);
    before = count(w, 2, MILITIA);
    assert(run(w, "delete-unit", MILITIA, 0, 0) >= 0);
    ticks(w, 100);
    assert(count(w, 2, MILITIA) == before - 1);

    /* Forward buildings need an enemy building that has been seen. */
    (void)ps2_ai_script_forward(w, computer(w), &x, &y);
    for(int i = 0; i < w->map_copy.width * w->map_copy.height; ++i)
        w->registry.visibility_tiles[i] |= w->players[2].fog_explored_mask;
    if(w->session->rules >= PS2_RULES_MINDS) { /* 2A0A20: and that it remembers */
        ps2_object_t *scout;
        assert(ps2_ai_script_forward(w, computer(w), &x, &y) == 0);
        scout = add(w, 2, MILITIA, first(w, 1, TOWN_CENTRE)->x + 5.0f, first(w, 1, TOWN_CENTRE)->y);
        ticks(w, 45);
        assert(ps2_live_world_destroy_object(w, scout) >= 0);
        ticks(w, 5);
    }
    assert(ps2_ai_script_forward(w, computer(w), &x, &y) == 1);
    printf("allies: forward at %.0f,%.0f, own town %.0f,%.0f, rival %.0f,%.0f\n", (double)x,
           (double)y, (double)first(w, 2, TOWN_CENTRE)->x, (double)first(w, 2, TOWN_CENTRE)->y,
           (double)first(w, 1, TOWN_CENTRE)->x, (double)first(w, 1, TOWN_CENTRE)->y);

    town = first(w, 2, TOWN_CENTRE);
    s->number[0xC4] = 1;
    s->number[0xC5] = 0;
    s->help_leader = 2;
    ps2_ai_script_feel(w->ai_players[3]->script, 1, 0, 60, 0);
    if(deaf) {
        ally->number[0x86] = 1;
        w->ai_players[3]->units->may_attack = 0;
    }
    for(int i = 0; i < 3; ++i)
        add(w, 2, VILLAGER, town->x + 4.0f, town->y - 1.0f + (float)i);
    enemy = add(w, 1, KNIGHT, town->x + 4.5f, town->y + 0.5f);
    choose(w, &enemy, 1);
    assert(ps2_live_world_order(w, town, town->x, town->y) >= 0);
    for(t = 0; t < 400; ++t) {
        ticks(w, 1);
        if(inside(town) > most)
            most = inside(town);
    }
    printf("allies: %d villagers went in, the ally's hostility is %d\n", most,
           (int)ally->hostility[1]);
    assert(most > 0 && ally->hostility[1] == (deaf ? 60 : 100));
    stop(w, session);
}

/* Whole games by the shipped script, saved and gone on with: the same bytes. */
static void check_game(int seed, int minutes) {
    ps2_campaign_session_t *session;
    uint8_t *one, *two;
    size_t one_size, two_size;
    ps2_live_world_t *w = start(seed, PS2_RULES_CURRENT, &session, NULL);
    ticks(w, minutes * 1200);
    reload(&w, &session, seed);
    ticks(w, 1200);
    write_save(w, &one, &one_size);
    stop(w, session);
    w = start(seed, PS2_RULES_CURRENT, &session, NULL);
    ticks(w, minutes * 1200);
    reload(&w, &session, seed);
    ticks(w, 1200);
    write_save(w, &two, &two_size);
    printf("game: seed %d, %d minutes, %d objects of the computer, %lu bytes\n", seed, minutes + 1,
           w->players[2].objects.count, (unsigned long)one_size);
    assert(one_size == two_size && memcmp(one, two, one_size) == 0);
    free(one);
    free(two);
    stop(w, session);
}

static int character_level;
static void set_level(ps2_campaign_session_t *session) { session->difficulty = character_level; }

/* 143AD0: three computers in ten get a character from the moderate level on,
 * and a saved game keeps it. */
static void check_character(int level, int most) {
    int drawn[4] = {0}, extra[4] = {0}, kinds = 1;
    character_level = level;
    start_change = set_level;
    for(int seed = 1; seed <= 60; ++seed) {
        ps2_campaign_session_t *session;
        ps2_live_world_t *w = start(seed, PS2_RULES_SITES, &session, NULL);
        const int plain = computer(w)->rule_count;
        int rules, k = 0;
        stop(w, session);
        w = start(seed, PS2_RULES_CURRENT, &session, NULL);
        rules = computer(w)->rule_count - plain;
        while(k < kinds && extra[k] != rules)
            ++k;
        assert(rules >= 0 && k < 4);
        if(k == kinds) {
            extra[kinds++] = rules;
            ticks(w, 20);
            reload(&w, &session, seed);
            assert(computer(w)->rule_count - plain == rules);
        }
        ++drawn[k];
        stop(w, session);
    }
    start_change = NULL;
    printf("character at level %d: %d without", level, drawn[0]);
    for(int k = 1; k < kinds; ++k)
        printf(", %d with %d rules", drawn[k], extra[k]);
    puts("");
    assert(kinds == most && (most == 1 || (drawn[0] > 30 && drawn[0] < 54)));
}

static void put16(uint8_t **at, unsigned value) {
    *(*at)++ = (uint8_t)value;
    *(*at)++ = (uint8_t)(value >> 8);
}

/* An archive with one script, as the disc has them: words by number. */
static uint8_t *pack(const char *text, size_t *size) {
    enum { WORD = 60, WORDS = 400 };
    const size_t script = 4 + 2 * 36;
    uint8_t *raw = calloc(1, script + 2 * WORDS + WORDS * WORD), *at = raw;
    char (*word)[WORD] = calloc(WORDS, WORD);
    int words = 0;
    size_t strings;
    assert(raw != NULL && word != NULL);
    put16(&at, 2);
    put16(&at, WORD);
    strcpy((char *)at, "randomgame");
    at[32] = (uint8_t)script;
    at = raw + script;
    while(*(text += strspn(text, " ")) != '\0') {
        const size_t n = strcspn(text, " ");
        int i = 0;
        assert(n < WORD);
        while(i < words && (strlen(word[i]) != n || memcmp(word[i], text, n) != 0))
            ++i;
        if(i == words) {
            assert(words < WORDS);
            memcpy(word[words++], text, n);
        }
        put16(&at, (unsigned)i);
        text += n;
    }
    put16(&at, 0xFFFF);
    strings = (size_t)(at - raw);
    raw[4 + 36 + 32] = (uint8_t)strings;
    raw[4 + 36 + 33] = (uint8_t)(strings >> 8);
    memcpy(at, word, (size_t)words * WORD);
    *size = strings + (size_t)words * WORD;
    free(word);
    return raw;
}

/* 288BF0, 288A20 and 28BD80. */
static void check_market(void) {
    static const char text[] =
        "( defrule ( true ) => ( set-goal 1 0 ) ( set-goal 2 0 ) ( set-goal 3 0 ) ) "
        "( defrule ( can-sell-commodity wood ) => ( set-goal 1 1 ) ) "
        "( defrule ( can-buy-commodity wood ) => ( set-goal 2 1 ) ) "
        "( defrule ( check-multi ) => ( set-goal 3 1 ) )";
    for(int rules = PS2_RULES_MINDS - 1; rules <= PS2_RULES_MINDS; ++rules) {
        const int before = rules < PS2_RULES_MINDS;
        ps2_campaign_session_t *session;
        ps2_live_world_t *w = start(SEED, rules, &session, NULL);
        ps2_object_player_t *pl = &w->players[2];
        size_t size;
        uint8_t *raw = pack(text, &size);
        ps2_ai_player_t *ai;
        add(w, 2, MARKET, first(w, 2, TOWN_CENTRE)->x + 8.0f, first(w, 2, TOWN_CENTRE)->y);
        ps2_ai_release(w->ai_players[2]);
        w->ai_players[2] = ai = ps2_ai_create_for_player(w, 2, raw, size);
        free(raw);
        assert(ai != NULL && session->people == 0);
        pl->resources[1] = 150.0f;
        pl->resources[3] = 1000.0f;
        ps2_ai_tick(w, ai, 2000);
        assert(ai->goals[1] == 1 && ai->goals[2] == 1 && ai->goals[3] == 0);
        pl->resource_f4C[1] = 60.0f;
        pl->resource_f4C[3] = 950.0f;
        session->people = 1u << 1 | 1u << 3;
        ps2_ai_tick(w, ai, 2000);
        assert(ai->goals[1] == before && ai->goals[2] == before && ai->goals[3] == !before);
        stop(w, session);
    }
}

/* What no script of the disc says. */
static void check_language(void) {
    static const char text[] =
        "( defrule first ( goal 4 0 ) => ( set-goal 1 1 ) ( disable-rule 1 ) ) "
        "( defrule second ( true ) => ( set-goal 2 1 ) ) "
        "( defrule second ( true ) => ( set-goal 3 1 ) ) "
        "( defrule ( goal 4 1 ) => ( enable-rule 1 ) ( disable-rule 9 ) ) "
        "( defrule ( xnor ( true ) ( true ) ) => ( set-goal 5 1 ) ) "
        "( defrule ( xnor ( false ) ( false ) ) => ( set-goal 6 1 ) ) "
        "( defrule ( xnor ( true ) ( false ) ) => ( set-goal 7 1 ) ) "
        "( defrule ( trace-fact 3 ) => ( chat-to-all \"hello\" ) ( set-author-name \"a\" ) "
        "( set-author-email \"b\" ) ( set-author-version \"c\" ) ( set-goal 8 1 ) ) "
        "( defrule ( cc-players-building-count 2 == 2 ) => ( set-goal 9 1 ) ) "
        "( defrule ( cc-players-building-count 2 > 2 ) => ( set-goal 10 1 ) ) "
        "( defrule ( can-build-gate 1 ) => ( set-goal 11 1 ) ) "
        "( defrule ( can-build-wall 1 stone-wall ) => ( set-goal 12 1 ) ) "
        "( defrule ( true ) => ( set-strategic-number sn-scaling-frequency 7 ) "
        "( set-goal 13 elite-berserk ) ( set-goal 14 fish-trap ) ( set-goal 15 berserk-line ) ) "
        "( defrule ( strategic-number sn-scaling-frequency == 7 ) => ( set-goal 16 1 ) ) "
        "( defrule ( and ( true ) ( true ) ) => ( set-goal 17 1 ) ) "
        "( defrule ( or ( false ) ( and ( true ) ( false ) ) ) => ( set-goal 18 1 ) ) "
        "( defrule ( nand ( true ) ( false ) ) => ( set-goal 19 1 ) ) "
        "( defrule ( nor ( true ) ( false ) ) => ( set-goal 20 1 ) ) "
        "( defrule ( xor ( true ) ( false ) ) => ( set-goal 21 1 ) )";
    static const int32_t expected[22] = {0, 1, 0, 0, 0, 1, 1, 0, 1, 1, 0,
                                         0, 0, 694, 199, -283, 1, 1, 0, 1, 0, 1};
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, PS2_RULES_CURRENT, &session, NULL);
    size_t size;
    uint8_t *raw = pack(text, &size);
    ps2_ai_player_t *ai;
    ps2_object_player_t *pl = &w->players[2];
    ps2_ai_release(w->ai_players[2]);
    w->ai_players[2] = ai = ps2_ai_create_for_player(w, 2, raw, size);
    free(raw);
    assert(ai != NULL && ai->rule_count == 19);
    pl->counts_a.train_118 = 2;
    ps2_ai_tick(w, ai, 2000);
    ps2_ai_tick(w, ai, 2000);
    for(int i = 1; i < 22; ++i)
        assert(ai->goals[i] == expected[i]);
    assert(ai->script->state.number[0x63] == 7);
    ai->goals[4] = 1; /* the rules come back once the fourth has run */
    ps2_ai_tick(w, ai, 2000);
    assert(ai->goals[2] == 0);
    ps2_ai_tick(w, ai, 2000);
    assert(ai->goals[2] == 1 && ai->goals[3] == 1);
    stop(w, session);
}

int main(int argc, char **argv) {
    FILE *archive;
    setvbuf(stdout, NULL, _IONBF, 0);
    archive = open_game(argc, argv);
    check_character(0, 4);
    check_character(2, 4);
    check_character(3, 1);
    check_market();
    check_language();
    check_orders();
    check_deletes(PS2_RULES_REGICIDE);
    check_deletes(PS2_RULES_CURRENT);
    check_treason();
    check_team_numbers();
    check_walls(SEED);
    check_walls(1234);
    check_defence();
    check_distance();
    check_building();
    check_town();
    check_run_away();
    check_sites(SEED);
    check_sites(1234);
    check_allies(0);
    check_allies(1);
    check_game(SEED, 8);
    check_game(1234, 8);
    ps2_los_tables_release(los_tables);
    fclose(archive);
    puts("computer script tests passed");
    return 0;
}
