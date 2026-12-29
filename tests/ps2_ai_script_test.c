/* What the computers' scripts order and ask, their walls, and how they answer
 * an attack, in running games. */
#include "ps2_live_test_game.h"

#include "ps2_ai_script.h"
#include "ps2_tribe.h"

enum { TOWN_CENTRE = 109, MARKET = 84, STONE_WALL = 117, KNIGHT = 38, SEED = 77 };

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

static int32_t inside(const ps2_object_t *building) {
    return ps2_func_268530(building);
}

/* Two allied computers against the person: villagers go in, the ally turns
 * against the attacker, and both hear what is said to everybody. */
static void check_allies(void) {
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
    assert(ps2_ai_script_forward(w, computer(w), &x, &y) == 1);
    printf("allies: forward at %.0f,%.0f, own town %.0f,%.0f, rival %.0f,%.0f\n", (double)x,
           (double)y, (double)first(w, 2, TOWN_CENTRE)->x, (double)first(w, 2, TOWN_CENTRE)->y,
           (double)first(w, 1, TOWN_CENTRE)->x, (double)first(w, 1, TOWN_CENTRE)->y);

    town = first(w, 2, TOWN_CENTRE);
    s->number[0xC4] = 1;
    s->number[0xC5] = 0;
    s->help_leader = 2;
    ps2_ai_script_feel(w->ai_players[3]->script, 1, 0, 60, 0);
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
    assert(most > 0 && ally->hostility[1] == 100);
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

int main(int argc, char **argv) {
    FILE *archive;
    setvbuf(stdout, NULL, _IONBF, 0);
    archive = open_game(argc, argv);
    check_orders();
    check_walls(SEED);
    check_walls(1234);
    check_defence();
    check_building();
    check_allies();
    check_game(SEED, 8);
    check_game(1234, 8);
    ps2_los_tables_release(los_tables);
    fclose(archive);
    puts("computer script tests passed");
    return 0;
}
