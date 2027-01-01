/* What computers do with groups of units: explore, fish, trade and attack. */
#include "ps2_live_test_game.h"

#include "ps2_ai.h"
#include "ps2_ai_script.h"
#include "ps2_ai_transport.h"
#include "ps2_ai_site.h"
#include "ps2_ai_units.h"

enum { DOCK = 45, MARKET = 84, FISHING_SHIP = 13, CART = 128, COG = 17, FISH = 450, TOWER = 79, GALLEY = 539 };

static ps2_object_t *add(ps2_live_world_t *w, int player, int id, float x, float y) {
    ps2_object_t *o = ps2_live_world_spawn_unit(w, player, (int16_t)id, x, y, 0.0f, 2);
    assert(o != NULL);
    return o;
}

static ps2_object_t *still(ps2_live_world_t *w, int32_t id) {
    return ps2_func_332E60(&w->registry, id);
}

static int explored(const ps2_live_world_t *w, int p) {
    int n = 0;
    for(int y = 0; y < w->map_copy.height; ++y)
        for(int x = 0; x < w->map_copy.width; ++x)
            n += ps2_func_1378C0(w->visibility[p], x, y) != 0;
    return n;
}

static void number(ps2_live_world_t *w, const char *name, int value) {
    const int sn = ps2_ai_units_symbol(name);
    assert(sn >= 0);
    w->ai_players[2]->sn[sn] = value;
}

/* The script stays quiet: only the tactical part works. */
static void silence(ps2_live_world_t *w) {
    for(int i = 0; i < w->ai_players[2]->rule_count; ++i)
        w->ai_players[2]->rules[i].disabled = 1;
}

static ps2_ai_group_t *group_of(ps2_live_world_t *w, int32_t id) {
    ps2_ai_units_t *u = w->ai_players[2]->units;
    for(int i = 0; i < u->group_count; ++i)
        for(int k = 0; k < u->groups[i].count; ++k)
            if(u->groups[i].ids[k] == id)
                return &u->groups[i];
    return NULL;
}

static void check_numbers(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(5, PS2_RULES_CURRENT, &session, NULL);
    const ps2_ai_player_t *ai = w->ai_players[2];
    const int soldiers = ps2_ai_units_symbol("sn-percent-attack-soldiers");
    assert(ai->units != NULL && ps2_ai_units_symbol("sn-nothing") == -1);
    assert(ai->sn[soldiers] == 18); /* 75 at the easiest level, 123350 cuts */
    assert(ps2_ai_units_scaled(w, ai, soldiers, 1) == 1);
    assert(ps2_ai_units_scaled(w, ai, ps2_ai_units_symbol("sn-group-form-distance"), 50) == 30);
    stop(w, session);
    w = start(5, PS2_RULES_MONKS, &session, NULL);
    assert(w->ai_players[2]->units == NULL);
    ticks(w, 200);
    stop(w, session);
}

static void check_soldier_explores(void) {
    ps2_campaign_session_t *session;
    int before, seen[2], old;
    ps2_live_world_t *w = start(5, PS2_RULES_MONKS, &session, NULL);
    ticks(w, 6000);
    old = explored(w, 2);
    stop(w, session);
    for(int turn = 0; turn < 2; ++turn) { /* twice the same */
        w = start(5, PS2_RULES_CURRENT, &session, NULL);
        before = explored(w, 2);
        ticks(w, 3000);
        if(turn == 0)
            assert(w->ai_players[2]->units->group_count > 0 &&
                   w->ai_players[2]->units->groups[0].type == PS2_AI_GROUP_EXPLORE);
        ticks(w, 3000);
        seen[turn] = explored(w, 2);
        stop(w, session);
    }
    assert(seen[0] == seen[1] && seen[0] > before * 3 && seen[0] > old * 2);
    printf("explored %d tiles of 9216 in five minutes, %d without explorers\n", seen[0], old);
}

static void check_villager_explores(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(6, PS2_RULES_CURRENT, &session, NULL);
    ps2_ai_units_t *u;
    ps2_object_t *who;
    float x, y;
    int before;
    silence(w);
    number(w, "sn-number-explore-groups", 0);
    number(w, "sn-cap-civilian-explorers", 1);
    number(w, "sn-total-number-explorers", 4);
    ticks(w, 80);
    u = w->ai_players[2]->units;
    assert(u->civil_count == 0); /* not in the first five seconds */
    ticks(w, 100);
    assert(u->civil_count == 1 && u->group_count == 0);
    who = still(w, u->civil[0]);
    assert(who->master->unit_class == 4);
    x = who->x;
    y = who->y;
    before = explored(w, 2);
    reload(&w, &session, 6);
    silence(w);
    u = w->ai_players[2]->units;
    assert(u->civil_count == 1);
    ticks(w, 1200);
    who = still(w, u->civil[0]);
    assert(hypotf(who->x - x, who->y - y) > 4.0f && explored(w, 2) > before + 100);
    number(w, "sn-cap-civilian-explorers", 0); /* and back to work */
    ticks(w, 80);
    assert(u->civil_count == 0);
    printf("a villager explored %d tiles more\n", explored(w, 2) - before);
    stop(w, session);
}

/* The first open water, SIZE tiles to each side and LENGTH more along x. */
static int find_water(const ps2_live_world_t *w, int size, int length, float at[2]) {
    const ps2_scn_map_t *map = &w->map_copy;
    for(int y = size + 2; y < map->height - size - 2; ++y)
        for(int x = size + 2; x < map->width - size - length - 2; ++x) {
            int good = 1;
            for(int dy = -size; dy <= size && good; ++dy)
                for(int dx = -size; dx <= size + length && good; ++dx) {
                    const int t = map->tiles[(y + dy) * map->width + x + dx].terrain;
                    good = t == 1 || t == 22 || t == 23;
                }
            if(good) {
                at[0] = (float)x + 0.5f;
                at[1] = (float)y + 0.5f;
                return 1;
            }
        }
    return 0;
}

static void check_fishing(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w;
    ps2_object_t *ships[3], *fish;
    int32_t ids[3], shoal;
    float at[2] = {0.0f, 0.0f}, food;
    int fishing = 0, exploring = 0, first = 0;
    start_map = 1;
    w = start(5, PS2_RULES_CURRENT, &session, NULL);
    silence(w);
    number(w, "sn-number-explore-groups", 0);
    number(w, "sn-cap-civilian-explorers", 0);
    assert(find_water(w, 6, 0, at));
    add(w, 2, DOCK, at[0] - 4.0f, at[1]);
    fish = add(w, 0, FISH, at[0] + 4.0f, at[1]);
    shoal = fish->id;
    for(int i = 0; i < 3; ++i) {
        ships[i] = add(w, 2, FISHING_SHIP, at[0], at[1] + (float)(i * 2 - 2));
        ids[i] = ships[i]->id;
    }
    food = w->players[2].resources[0];
    ticks(w, 200);
    for(int i = 0; i < 3; ++i) {
        const ps2_ai_group_t *g = group_of(w, ids[i]);
        assert(g != NULL && g->type == PS2_AI_GROUP_FISH && g->count == 1);
        fishing += g->state == PS2_AI_FISH;
        exploring += g->state == PS2_AI_EXPLORE;
    }
    assert(fishing == 2 && exploring == 1); /* one always looks for more */
    for(int t = 0; t < 6000 && w->players[2].resources[0] <= food; t += 20) {
        ticks(w, 20);
        first = t;
        if(t == 400) {
            reload(&w, &session, 5);
            silence(w);
        }
    }
    printf("fish: food %.0f -> %.0f after %d ticks, shoal %d\n", (double)food,
           (double)w->players[2].resources[0], first, shoal);
    assert(w->players[2].resources[0] > food);
    stop(w, session);
    start_map = 0;
}

/* 295A40: not where something ran away a moment ago, nor where six work. */
static void check_fish_choice(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w;
    ps2_ai_player_t *ai;
    ps2_object_t *fish[2];
    const ps2_ai_group_t *g = NULL;
    float at[2] = {0.0f, 0.0f};
    int32_t id[2];
    for(int turn = 0; turn < 6; ++turn) { /* in 4 and 5 both are as good, and [1] comes first */
        start_map = 1;
        w = start(5, turn != 3 ? PS2_RULES_CURRENT : PS2_RULES_SPREAD, &session, NULL);
        ai = w->ai_players[2];
        silence(w);
        number(w, "sn-number-explore-groups", 0);
        number(w, "sn-cap-civilian-explorers", 0);
        assert(find_water(w, 6, 0, at));
        add(w, 2, DOCK, at[0] - 4.0f, at[1]);
        for(int k = 0; k < 2; ++k) { /* none of the map */
            ps2_object_list_t *l = k ? &w->players[0].flag1_objects : &w->players[0].objects;
            for(int16_t i = 0; i < l->count; ++i) {
                const int class = l->items[i]->master->unit_class;
                if(class == 5 || class == 31 || class == 33)
                    l->items[i]->carried_amount = 0.0f;
            }
        }
        fish[0] = add(w, 0, FISH, at[0] + 1.0f, at[1] + 4.0f);
        fish[1] = add(w, 0, FISH, at[0] + (turn < 4 ? 6.0f : 1.0f), at[1] - 4.0f);
        for(int k = 0; k < 2; ++k)
            id[k] = add(w, 2, FISHING_SHIP, at[0] - (turn < 4 ? 0.0f : (float)k),
                        at[1] - (turn < 4 ? 5.0f * (float)k : 0.0f))->id;
        if(turn == 1 || turn == 3)
            ps2_ai_site_run_from(w, ai, (int)fish[0]->x, (int)fish[0]->y);
        else if(turn == 2)
            fish[0]->f3A = 6;
        else if(turn == 5) { /* one more for every fifty times it was the best */
            const int32_t was[2] = {fish[0]->id, fish[1]->id};
            for(int k = 0; k < 49; ++k)
                assert(ps2_ai_units_pick(w, ai, fish[1]) == 1);
            assert(ps2_ai_units_picked(ai, fish[1]) == 0);
            assert(ps2_ai_units_pick(w, ai, fish[1]) == 1 && ps2_ai_units_pick(w, ai, fish[0]) == 1);
            reload(&w, &session, 5);
            silence(w);
            ai = w->ai_players[2];
            for(int k = 0; k < 2; ++k)
                fish[k] = still(w, was[k]);
            number(w, "sn-number-explore-groups", 0);
            number(w, "sn-cap-civilian-explorers", 0);
            assert(ps2_ai_units_picked(ai, fish[1]) == 1 && ps2_ai_units_picked(ai, fish[0]) == 0);
        }
        for(int t = 0; t < 400; ++t) { /* one of the two looks for more */
            for(int k = 0; k < 2 && !((g = group_of(w, id[k])) != NULL && g->state == PS2_AI_FISH);)
                ++k;
            if(g != NULL && g->state == PS2_AI_FISH)
                break;
            ticks(w, 1);
        }
        assert(g != NULL && g->state == PS2_AI_FISH);
        assert(g->target == fish[turn == 1 || turn == 2 || turn == 4]->id);
        stop(w, session);
    }
    start_map = 0;
}

/* The player's fishing ship sent to a spent fish trap lays it again. */
static void check_fish_trap(void) {
    enum { TRAP = 199, SPENT_TRAP = 278 };
    ps2_campaign_session_t *session;
    ps2_live_world_t *w;
    ps2_object_t *spent, *ship, *trap = NULL;
    float at[2] = {0.0f, 0.0f}, wood;
    int t;
    start_map = 1;
    w = start(5, PS2_RULES_CURRENT, &session, NULL);
    silence(w);
    assert(find_water(w, 6, 0, at));
    for(int id = 0; id < w->effect_count; ++id) /* what lets the player build it */
        for(int k = 0; k < w->effect_cmd_counts[id]; ++k)
            if(w->effect_cmd_ptrs[id][k].opcode == 2 && w->effect_cmd_ptrs[id][k].unit == TRAP)
                assert(ps2_live_world_apply_technology_effect(w, 1, (int16_t)id) == 1);
    spent = add(w, 1, SPENT_TRAP, at[0], at[1]);
    ship = add(w, 1, FISHING_SHIP, at[0] - 4.0f, at[1]);
    ticks(w, 40);
    w->players[1].resources[1] = wood = 1000.0f;
    assert(ps2_live_world_select(w, ship, 0) == 1);
    assert(ps2_live_world_order(w, spent, spent->x, spent->y) == 1);
    for(int16_t i = 0; i < w->players[1].objects.count; ++i) {
        ps2_object_t *o = w->players[1].objects.items[i];
        if(o != NULL && o->master != NULL && o->master->id == TRAP)
            trap = o;
    }
    assert(trap != NULL && trap->state == 0 && w->players[1].resources[1] < wood);
    for(t = 0; t < 6000 && trap->state != 2; ++t)
        ticks(w, 1);
    printf("trap: laid again for %.0f of wood, ready after %d ticks\n",
           wood - w->players[1].resources[1], t);
    assert(trap->state == 2);
    stop(w, session);
    start_map = 0;
}

static void check_trade(int afloat) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w;
    ps2_object_t *cart, *mine, *other;
    const ps2_ai_group_t *g;
    float from[2], to[2], gold;
    int32_t id;
    int t;
    start_map = afloat; /* the second map has water */
    w = start(77, PS2_RULES_CURRENT, &session, NULL);
    silence(w);
    number(w, "sn-number-explore-groups", 0);
    number(w, "sn-cap-civilian-explorers", 0);
    if(afloat) {
        assert(find_water(w, 3, 20, from));
        to[0] = from[0] + 20.0f;
        to[1] = from[1];
    } else {
        find_field(w, 27.0f, from, to);
    }
    w->diplomacy[1][2] = w->diplomacy[2][1] = 0;
    w->players[1].relations[2] = w->players[2].relations[1] = 0;
    mine = add(w, 2, afloat ? DOCK : MARKET, from[0], from[1]);
    other = add(w, 1, afloat ? DOCK : MARKET, to[0], to[1]);
    cart = add(w, 2, afloat ? COG : CART, from[0] + 4.0f, from[1]);
    id = cart->id;
    gold = w->players[2].resources[3];
    ticks(w, 100);
    g = group_of(w, id);
    assert(g != NULL && g->type == (afloat ? PS2_AI_GROUP_COG : PS2_AI_GROUP_CART));
    assert(g->state != PS2_AI_TRADE); /* it does not know that market */
    add(w, 2, afloat ? FISHING_SHIP : SCOUT, to[0], to[1] + (afloat ? 2.5f : 4.0f));
    ticks(w, 100);
    g = group_of(w, id);
    assert(g->state == PS2_AI_TRADE && g->target == other->id);
    reload(&w, &session, 77);
    silence(w);
    for(t = 0; t < 8000 && w->players[2].resources[3] <= gold; t += 20)
        ticks(w, 20);
    printf("trade by %s: gold %.0f -> %.0f after %d ticks\n", afloat ? "sea" : "land", (double)gold,
           (double)w->players[2].resources[3], t);
    assert(w->players[2].resources[3] > gold && mine != NULL);
    stop(w, session);
    start_map = 0;
}

/* A person's cart, in a game of before carts traded: its order was asleep. */
static void check_old_trade(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(77, PS2_RULES_MONKS, &session, NULL);
    ps2_object_t *cart, *other;
    float from[2], to[2], gold;
    int t;
    find_field(w, 27.0f, from, to);
    add(w, 1, MARKET, from[0], from[1]);
    other = add(w, 2, MARKET, to[0], to[1]);
    cart = add(w, 1, CART, from[0] + 4.0f, from[1]);
    choose(w, &cart, 1);
    assert(ps2_live_world_order(w, other, other->x, other->y) >= 0);
    assert(cart->fCC->head != NULL && cart->fCC->head->action->kind == 0x6F);
    cart->fCC->head->action->f0C = 0; /* as those games left it */
    reload(&w, &session, 77);
    gold = w->players[1].resources[3];
    for(t = 0; t < 4000 && w->players[1].resources[3] <= gold; t += 20)
        ticks(w, 20);
    printf("trade in an old game: gold %.0f -> %.0f after %d ticks\n", (double)gold,
           (double)w->players[1].resources[3], t);
    assert(w->players[1].resources[3] > gold);
    stop(w, session);
}

/* A monk of the computer takes the relic it knows to its monastery. */
static void check_relic(void) {
    enum { MONASTERY = 0x68, MONK_ID = 125, RELIC = 0x11D };
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    const ps2_ai_group_t *g;
    ps2_object_t *home, *relic;
    float from[2], to[2];
    int32_t monk, treasure, church;
    int t, brought = 0;
    silence(w);
    number(w, "sn-percent-attack-soldiers", 0);
    find_field(w, 20.0f, from, to);
    monk = add(w, 2, MONK_ID, from[0] + 5.0f, from[1])->id;
    relic = ps2_live_world_spawn_unit(w, 0, RELIC, to[0], to[1], 0.0f, 2);
    assert(relic != NULL && relic->master->unit_class == 42);
    treasure = relic->id;
    ticks(w, 40);
    g = group_of(w, monk);
    assert(g == NULL || g->target != treasure || g->state == PS2_AI_GATHER);
    add(w, 2, SCOUT, to[0] - 2.0f, to[1]); /* it sees the relic */
    home = add(w, 2, MONASTERY, from[0], from[1]);
    church = home->id;
    for(t = 0; t < 400 && ((g = group_of(w, monk)) == NULL || g->target != treasure ||
                           g->state != PS2_AI_FETCH); ++t)
        ticks(w, 1);
    assert(g != NULL && g->type == PS2_AI_GROUP_RELIC && g->state == PS2_AI_FETCH);
    ticks(w, 60);
    reload(&w, &session, 77);
    silence(w);
    for(t = 0; t < 6000; t += 10) {
        ticks(w, 10);
        g = group_of(w, monk);
        brought |= g != NULL && g->state == PS2_AI_BRING;
        relic = ps2_func_332E60(&w->registry, treasure);
        if(brought && g == NULL)
            break;
    }
    home = still(w, church);
    printf("relic: brought %d after %d ticks, %d inside the monastery\n", brought, t,
           ps2_func_268530(home));
    assert(brought && ps2_func_268530(home) == 1);
    stop(w, session);
}

/* What it would attack: a wonder, a king or a monk with a relic only when they count. */
static void check_prizes(void) {
    enum { KING = 0x1B2, WONDER = 0x114, MONASTERY = 0x68, WITH_RELIC = 0x11E };
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    ps2_ai_group_t g = {.type = PS2_AI_GROUP_ATTACK, .state = PS2_AI_GATHER, .count = 1,
                        .target = -1, .skipped = -1, .ship = -1, .last_x = -1.0f, .last_y = -1.0f};
    ps2_ai_player_t *ai = w->ai_players[2];
    ps2_object_t *king, *wonder, *temple, *bearer, *target;
    float from[2], to[2];
    int crosses;
    silence(w);
    war(w);
    find_field(w, 27.0f, from, to);
    add(w, 1, HOUSE, from[0] + 4.0f, from[1]);
    king = add(w, 1, KING, to[0], to[1] + 3.0f);
    bearer = add(w, 1, WITH_RELIC, to[0] - 4.0f, to[1] + 6.0f);
    assert(bearer->master->unit_class == 43);
    bearer->hitpoints = 1e6f; /* or it would be the first for how little it lasts */
    temple = add(w, 1, MONASTERY, to[0] - 6.0f, to[1]);
    wonder = add(w, 1, WONDER, to[0], to[1]);
    add(w, 2, SCOUT, to[0] - 3.0f, to[1] + 3.0f);
    add(w, 2, SCOUT, from[0] + 2.0f, from[1]);
    g.ids[0] = add(w, 2, MILITIA, from[0], from[1])->id;
    ticks(w, 2);
#define PICKS(what) (assert(ps2_ai_units_choose_target(w, ai, &g, PS2_AI_BY_LAND, &target, &crosses) == 1), \
                     target == (what))
    assert(PICKS(temple));
    ai->script->state.relics[1] = 1;
    assert(PICKS(bearer));
    ai->script->state.wonder[1] = 1;
    assert(PICKS(wonder));
    session->regicide = 1; /* of two of them, the first of the list */
    assert(PICKS(king));
#undef PICKS
    puts("prizes: relic, wonder and king ahead of a monastery");
    stop(w, session);
}

static void check_attack(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    ps2_ai_group_t *g = NULL;
    ps2_object_t *house, *scout;
    int32_t ids[8], home;
    float from[2], to[2], hp;
    int t, moving = 0, together = 0, near = 0;
    silence(w);
    war(w);
    number(w, "sn-number-explore-groups", 0);
    number(w, "sn-cap-civilian-explorers", 0);
    number(w, "sn-percent-attack-soldiers", 100);
    find_field(w, 27.0f, from, to);
    for(int i = 0; i < 8; ++i)
        ids[i] = add(w, 2, i < 4 ? MILITIA : ARCHER, from[0] + (float)(i % 4), from[1] + (float)(i / 4))->id;
    house = add(w, 1, HOUSE, to[0], to[1]);
    home = house->id;
    hp = house->hitpoints;
    ticks(w, 10);
    assert(group_of(w, ids[0]) == NULL);
    assert(ps2_ai_units_attack_now(w, w->ai_players[2]) == 0);
    scout = add(w, 2, SCOUT, to[0] - 2.0f, to[1] - 3.0f); /* not called: it only sees the house */
    ((ps2_behavior_slot_t *)scout->fC8)->state->f2E = 3;
    g = group_of(w, ids[0]);
    assert(g != NULL && g->type == PS2_AI_GROUP_ATTACK);
    for(int i = 1; i < 8; ++i)
        assert(group_of(w, ids[i]) == g);
    for(t = 0; t < 400 && g->state != PS2_AI_ATTACK; ++t) {
        ticks(w, 1);
        g = group_of(w, ids[0]);
        assert(g != NULL);
    }
    assert(g->state == PS2_AI_ATTACK);
    ticks(w, 60);
    g = group_of(w, ids[0]);
    for(int i = 0; i < 8; ++i) { /* one group of the engine, with its formation */
        moving += still(w, ids[i])->f64 != -1;
        together += still(w, ids[i])->f64 == still(w, ids[0])->f64;
    }
    printf("attack: target %d (house %d), %d in a group, %d in the same\n", g->target, home, moving,
           together);
    assert(moving == 8 && together == 8);
    assert(still(w, home)->hitpoints == hp); /* nobody is there yet */
    reload(&w, &session, 77);
    silence(w);
    for(t = 0; t < 6000; t += 20) {
        house = still(w, home);
        if(house == NULL || house->hitpoints < hp)
            break;
        ticks(w, 20);
    }
    assert(t > 0 && t < 6000);
    for(int i = 0; i < 8; ++i) {
        const ps2_object_t *o = still(w, ids[i]);
        near += o != NULL && hypotf(o->x - to[0], o->y - to[1]) < 9.0f;
    }
    printf("attack: the house was hit after %d ticks, %d of 8 beside it\n", t, near);
    assert(near >= 6);
    stop(w, session);
}

/* 2B66B0: whatever is hit, and not only a villager, hurries the attack. */
static void check_hurry(void) {
    for(int rules = PS2_RULES_MINDS - 1; rules <= PS2_RULES_MINDS; ++rules) {
        const int now = rules == PS2_RULES_MINDS;
        ps2_campaign_session_t *session;
        ps2_live_world_t *w = start(77, rules, &session, NULL);
        ps2_ai_player_t *ai = w->ai_players[2];
        ps2_object_t *unit, *knight;
        float from[2], to[2];
        int32_t delay;
        silence(w);
        war(w);
        find_field(w, 27.0f, from, to);
        unit = add(w, 2, MILITIA, from[0], from[1]);
        knight = add(w, 1, 38, from[0] + 8.0f, from[1]);
        ticks(w, 1);
        ai->units->may_attack = 0;
        ai->script->state.number[0x86] = 0;
        ai->script->state.recent_count = 0;
        w->difficulty = 3;
        delay = ai->script->state.number[0x68];
        ps2_ai_script_attacked(ai, unit, knight);
        assert(ps2_ai_defence_step(w, ai) > 0);
        assert(ai->script->state.number[0x68] == delay - (now ? 2 : 0) && !ai->units->may_attack);
        ai->script->state.recent_count = 0;
        w->difficulty = 2;
        ps2_ai_script_attacked(ai, unit, knight);
        assert(ps2_ai_defence_step(w, ai) > 0 && ai->units->may_attack == now);
        stop(w, session);
    }
    puts("hurry: a soldier that is hit brings the attack forward");
}

/* 2BD3E0: a group of ships takes another in the place of the one it lost. */
static void check_fleet(void) {
    start_map = 1;
    for(int rules = PS2_RULES_MINDS - 1; rules <= PS2_RULES_MINDS; ++rules) {
        const int now = rules == PS2_RULES_MINDS;
        ps2_campaign_session_t *session;
        ps2_live_world_t *w = start(5, rules, &session, NULL);
        ps2_ai_player_t *ai = w->ai_players[2];
        ps2_ai_group_t *g;
        int32_t ids[4];
        float at[2] = {0.0f, 0.0f};
        silence(w);
        number(w, "sn-number-boat-explore-groups", 0);
        ai->script->state.number[0x3A] = 1;
        ai->script->state.number[0x3B] = 3;
        assert(find_water(w, 6, 0, at));
        for(int i = 0; i < 3; ++i)
            ids[i] = add(w, 2, GALLEY, at[0], at[1] + (float)(i * 2 - 2))->id;
        ticks(w, 200);
        g = group_of(w, ids[0]);
        assert(g != NULL && g->type == PS2_AI_GROUP_BOAT_ATTACK && g->alone && g->count == 3);
        assert(ps2_live_world_destroy_object(w, still(w, ids[1])) >= 0);
        ids[3] = add(w, 2, GALLEY, at[0] + 3.0f, at[1])->id;
        ticks(w, 200);
        g = group_of(w, ids[0]);
        printf("fleet, rules %d: %d ships\n", rules, g != NULL ? g->count : 0);
        assert(g != NULL && g->count == (now ? 3 : 2) && (group_of(w, ids[3]) == g) == now);
        stop(w, session);
    }
    start_map = 0;
}

/* 2A37A0: a group goes around the tower that killed one of its own, for a
 * quarter of an hour. */
static void check_killer(void) {
    float nearest[3];
    for(int turn = 0; turn < 3; ++turn) { /* 0 older rules, 1 too long ago, 2 known */
        ps2_campaign_session_t *session;
        ps2_live_world_t *w = start(77, turn == 0 ? PS2_RULES_MINDS - 1 : PS2_RULES_MINDS, &session,
                                    NULL);
        ps2_object_t *victim, *tower, *scout;
        ps2_ai_units_t *u = w->ai_players[2]->units;
        ps2_ai_group_t *g = NULL;
        int32_t ids[8], tower_id, victim_id, leader;
        float from[2], to[2], at[2], hp;
        int t;
        silence(w);
        war(w);
        number(w, "sn-number-explore-groups", 0);
        number(w, "sn-cap-civilian-explorers", 0);
        number(w, "sn-percent-attack-soldiers", 100);
        find_field(w, 36.0f, from, to); /* the grid closes pieces of up to eight tiles */
        at[0] = from[0] + 16.0f;
        at[1] = from[1];
        tower = add(w, 1, TOWER, at[0], at[1]);
        tower_id = tower->id;
        victim = add(w, 2, VILLAGER, at[0] + 2.0f, at[1] + 2.0f);
        victim_id = victim->id;
        victim->hitpoints = 1.0f;
        for(t = 0; t < 600 && still(w, victim_id) != NULL && still(w, victim_id)->state == 2; ++t)
            ticks(w, 1);
        assert(t < 600);
        assert(u->killer_count == (turn > 0));
        if(turn > 0) {
            assert(u->killers[0].id == tower_id && u->killers[0].player == 1 &&
                   u->killers[0].radius >= 4 && ps2_ai_units_sighting(u, tower_id) != NULL);
            reload(&w, &session, 77);
            silence(w);
            u = w->ai_players[2]->units;
            assert(u->killer_count == 1 && u->killers[0].id == tower_id);
            if(turn == 1)
                u->killers[0].when = w->world_time_ms - 900001u;
        }
        for(int i = 0; i < 8; ++i) {
            ids[i] = add(w, 2, MILITIA, from[0] + (float)(i % 4), from[1] + (float)(i / 4))->id;
            still(w, ids[i])->hitpoints = 3000.0f;
        }
        hp = add(w, 1, HOUSE, to[0], to[1])->hitpoints;
        ticks(w, 10);
        assert(ps2_ai_units_attack_now(w, w->ai_players[2]) == 0);
        g = group_of(w, ids[0]);
        assert(g != NULL);
        g->skipped = tower_id; /* or it would go for the tower itself */
        g->skipped_ms = w->world_time_ms;
        scout = add(w, 2, SCOUT, to[0] - 1.0f, to[1] - 3.0f);
        scout->hitpoints = 3000.0f;
        ((ps2_behavior_slot_t *)scout->fC8)->state->f2E = 3;
        nearest[turn] = 100.0f;
        leader = ids[0];
        for(t = 0; t < 4000; ++t) {
            const ps2_object_t *o = still(w, leader);
            ticks(w, 1);
            g = group_of(w, leader);
            if(g != NULL && g->state == PS2_AI_ATTACK && nearest[turn] == 100.0f)
                printf("  target %d of master %d at %.0f %.0f\n", g->target,
                       still(w, g->target)->master->id, (double)g->last_x, (double)g->last_y);
            if(g == NULL || g->state != PS2_AI_ATTACK)
                continue;
            nearest[turn] = fminf(nearest[turn], hypotf(o->x - at[0], o->y - at[1]));
            if(o->x > at[0] + 9.0f)
                break;
        }
        (void)hp;
        printf("killer, turn %d: %.1f tiles from the tower in %d ticks\n", turn, nearest[turn], t);
        stop(w, session);
    }
    assert(nearest[2] > nearest[1] + 3.0f && nearest[2] > nearest[0] + 3.0f);
}

/* 1DDE40: a house with walls all around has no way to it. */
static void check_walled(void) {
    static const int rules[3] = {PS2_RULES_DELETES, PS2_RULES_REACHES, PS2_RULES_CURRENT};
    int hit[3];
    for(int turn = 0; turn < 3; ++turn) {
        ps2_campaign_session_t *session;
        ps2_live_world_t *w = start(77, rules[turn], &session, NULL);
        ps2_object_t *scout;
        ps2_ai_group_t *g = NULL;
        int32_t ids[4], walls[24], house;
        float from[2], to[2], hp = 0.0f;
        float start_distance[24], reached = 0.0f;
        int t, n = 0, first = -1;
        silence(w);
        war(w);
        number(w, "sn-number-explore-groups", 0);
        number(w, "sn-cap-civilian-explorers", 0);
        number(w, "sn-percent-attack-soldiers", 100);
        find_field(w, 27.0f, from, to);
        for(int i = 0; i < 4; ++i)
            ids[i] = add(w, 2, MILITIA, from[0] + (float)i, from[1])->id;
        house = add(w, 1, HOUSE, to[0], to[1])->id;
        for(int y = -3; y <= 3; ++y)
            for(int x = -3; x <= 3; ++x)
                if(abs(x) == 3 || abs(y) == 3) {
                    const ps2_object_t *wall = add(w, 1, 0x75, floorf(to[0]) + 0.5f + (float)x,
                                                   floorf(to[1]) + 0.5f + (float)y);
                    start_distance[n] = hypotf(wall->x - from[0], wall->y - from[1]);
                    walls[n++] = wall->id;
                    hp = wall->hitpoints;
                }
        assert(n == 24);
        ticks(w, 10);
        assert(ps2_ai_units_attack_now(w, w->ai_players[2]) == 0);
        scout = add(w, 2, SCOUT, to[0] - 1.8f, to[1] - 1.8f); /* inside: it sees it */
        ((ps2_behavior_slot_t *)scout->fC8)->state->f2E = 3;
        hit[turn] = -1;
        for(t = 0; t < 6000 && hit[turn] < 0; ++t) {
            ticks(w, 1);
            g = group_of(w, ids[0]);
            if(first < 0 && g != NULL && g->state == PS2_AI_ATTACK)
                first = g->target;
            for(int i = 0; i < n; ++i)
                if(walls[i] == first)
                    reached = start_distance[i];
            for(int i = 0; i < n; ++i)
                if(still(w, walls[i]) == NULL || still(w, walls[i])->hitpoints < hp)
                    hit[turn] = t;
        }
        printf("walled, rules %d: first for %s, a wall is hit after %d ticks\n",
               w->session->rules, first == house ? "the house" : "another", hit[turn]);
        assert((first == house) == (turn == 0));
        for(int i = 0; turn == 2 && i < n; ++i) /* of those on the way, the nearest */
            assert(first == walls[i] || still(w, walls[i]) == NULL ||
                   start_distance[i] >= reached - 2.0f);
        stop(w, session);
    }
    assert(hit[1] >= 0 && hit[2] >= 0 && (hit[0] < 0 || hit[1] <= hit[0]) && hit[2] < hit[1] + 100);
}

/* sn-number-attack-groups: they are made without an order, and leave when
 * sn-initial-attack-delay says. */
static void check_attackers(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    ps2_ai_player_t *ai = w->ai_players[2];
    ps2_ai_group_t *g;
    int32_t ids[8], home;
    float from[2], to[2];
    int t, in = 0;
    silence(w);
    war(w);
    number(w, "sn-number-explore-groups", 0);
    number(w, "sn-cap-civilian-explorers", 0);
    ai->script->state.number[0x24] = 2;
    ai->script->state.number[0x10] = 3;
    ai->script->state.number[0x1A] = 3;
    ai->script->state.number[0x68] = 60;
    ai->script->state.number[0x86] = 2;
    find_field(w, 27.0f, from, to);
    for(int i = 0; i < 8; ++i)
        ids[i] = add(w, 2, MILITIA, from[0] + (float)(i % 4), from[1] + (float)(i / 4))->id;
    home = add(w, 1, HOUSE, to[0], to[1])->id;
    ((ps2_behavior_slot_t *)add(w, 2, SCOUT, to[0] - 2.0f, to[1] - 3.0f)->fC8)->state->f2E = 3;
    ticks(w, 200);
    assert(ai->units->group_count == 2 && !ai->units->may_attack);
    reload(&w, &session, 77);
    silence(w);
    ai = w->ai_players[2];
    ticks(w, 200);
    for(int i = 0; i < 2; ++i) {
        g = &ai->units->groups[i];
        assert(g->type == PS2_AI_GROUP_ATTACK && g->alone && g->count == 3 &&
               g->state == PS2_AI_GATHER);
    }
    for(int i = 0; i < 8; ++i)
        in += group_of(w, ids[i]) != NULL;
    assert(in >= 5); /* the scouts may be in one */
    for(t = 0; t < 1600 && ai->units->groups[0].state == PS2_AI_GATHER; ++t)
        ticks(w, 1);
    printf("alone: two groups of three, off at %u ms\n", w->world_time_ms);
    assert(ai->units->may_attack && w->world_time_ms >= 60000u);
    assert(ai->units->groups[0].state == PS2_AI_ATTACK && ai->units->groups[0].target == home);
    ai->script->state.number[0x24] = 1;
    ticks(w, 80);
    assert(ai->units->group_count == 1);
    ai->units->groups[0].alone = 0; /* one that was told to stays */
    ai->script->state.number[0x24] = 0;
    ticks(w, 80);
    assert(ai->units->group_count == 1);
    stop(w, session);
}

/* A blow to the computer calls the nearest group with nothing to do. */
static void check_answer(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    ps2_ai_player_t *ai = w->ai_players[2];
    ps2_object_t *unit[4], *house, *knight;
    float from[2], to[2];
    silence(w);
    war(w);
    number(w, "sn-number-explore-groups", 0);
    number(w, "sn-cap-civilian-explorers", 0);
    number(w, "sn-percent-attack-soldiers", 100);
    number(w, "sn-group-form-distance", 6); /* without the scout of the town */
    find_field(w, 27.0f, from, to);
    for(int i = 0; i < 4; ++i)
        unit[i] = add(w, 2, MILITIA, from[0] + (float)i, from[1]);
    house = add(w, 2, HOUSE, from[0] + 6.0f, from[1]);
    ticks(w, 10);
    assert(ps2_ai_units_attack_now(w, ai) == 0);
    knight = add(w, 1, 38, from[0] + 8.0f, from[1]);
    ai->script->state.number[0x14] = 5; /* too far */
    ps2_ai_script_attacked(ai, house, knight);
    assert(ps2_ai_defence_step(w, ai) > 0 && ai->script->state.hits[1] == 1);
    assert(group_of(w, unit[0]->id)->state == PS2_AI_GATHER);
    ai->script->state.recent_count = 0;
    ai->script->state.number[0x14] = 25;
    for(int i = 0; i < 4; ++i)
        assert(ps2_live_world_stop_unit(w, unit[i]) == 1);
    ps2_ai_script_attacked(ai, house, knight);
    assert(ps2_ai_defence_step(w, ai) > 0 && ai->script->state.hits[1] == 2);
    assert(group_of(w, unit[0]->id)->state == PS2_AI_ATTACK &&
           group_of(w, unit[0]->id)->target == knight->id);
    ai->script->state.number[0xE7] = 1; /* and goes on when it is hit itself */
    ps2_ai_script_attacked(ai, unit[1], knight);
    assert(ps2_ai_defence_step(w, ai) > 0 && ai->script->state.hits[1] == 2);
    for(int t = 0; t < 2000 && (knight = still(w, knight->id)) != NULL &&
        knight->hitpoints >= (float)knight->master->hitpoints; ++t)
        ticks(w, 1);
    assert(knight == NULL || knight->hitpoints < (float)knight->master->hitpoints);
    puts("answer: a waiting group goes for the attacker");
    stop(w, session);
}

/* 2B9B30: a villager brings its number 0x94 of a resource before it changes. */
static void check_tasks(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    ps2_ai_player_t *ai = w->ai_players[2];
    ps2_ai_script_t *s = ai->script;
    int kind = -1, most = 0;
    assert(s->state.number[0x94] == 20 && s->state.number[0x95] == 40 && s->task_count == 0);
    for(int t = 0; t < 12000 && most < 20; ++t) {
        ticks(w, 1);
        for(int i = 0; i < s->task_count; ++i)
            most = s->tasks[i].brought > most ? s->tasks[i].brought : most;
    }
    assert(s->task_count > 0 && most >= 20);
    ps2_ai_script_task(w, ai, s->tasks[0].id, 3);
    assert(ps2_ai_script_task_left(ai, s->tasks[0].id, &kind) == 20 && kind == 3);
    ps2_ai_script_brought(ai, s->tasks[0].id, 1, 15); /* not what it was sent for */
    ps2_ai_script_brought(ai, s->tasks[0].id, 3, 15);
    assert(ps2_ai_script_task_left(ai, s->tasks[0].id, NULL) == 5);
    ps2_ai_script_brought(ai, s->tasks[0].id, 3, 15);
    assert(ps2_ai_script_task_left(ai, s->tasks[0].id, NULL) == 0);
    s->state.number[0x95] = 10;
    ps2_ai_script_task(w, ai, s->tasks[0].id, 0);
    assert(ps2_ai_script_task_left(ai, s->tasks[0].id, NULL) == 10);
    assert(ps2_ai_script_task_left(ai, -5, NULL) == 0);
    printf("tasks: %d villagers, the best brought %d\n", (int)s->task_count, most);
    stop(w, session);
    w = start(77, PS2_RULES_TRIGGERS, &session, NULL);
    ticks(w, 1500);
    assert(w->ai_players[2]->script->task_count == 0);
    stop(w, session);
}

int main(int argc, char **argv) {
    FILE *archive = open_game(argc, argv);
    check_numbers();
    check_soldier_explores();
    check_villager_explores();
    check_fishing();
    check_fish_choice();
    check_fish_trap();
    check_trade(0);
    check_trade(1);
    check_old_trade();
    check_relic();
    check_prizes();
    check_attack();
    check_killer();
    check_walled();
    check_hurry();
    check_fleet();
    check_attackers();
    check_answer();
    check_tasks();
    fclose(archive);
    printf("PS2 computers' groups test passed\n");
    return 0;
}
