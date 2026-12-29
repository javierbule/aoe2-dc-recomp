/* What computers do with groups of units: explore, fish, trade and attack. */
#include "ps2_live_test_game.h"

#include "ps2_ai.h"
#include "ps2_ai_script.h"
#include "ps2_ai_units.h"

enum { DOCK = 45, MARKET = 84, FISHING_SHIP = 13, CART = 128, COG = 17, FISH = 450 };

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

int main(int argc, char **argv) {
    FILE *archive = open_game(argc, argv);
    check_numbers();
    check_soldier_explores();
    check_villager_explores();
    check_fishing();
    check_trade(0);
    check_trade(1);
    check_old_trade();
    check_attack();
    check_answer();
    fclose(archive);
    printf("PS2 computers' groups test passed\n");
    return 0;
}
