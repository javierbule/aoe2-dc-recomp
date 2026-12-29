/* Computers that cross the water: soldiers of an attack and villagers that
 * build ahead go aboard a transport, sail, land and go on. */
#include "ps2_live_test_game.h"

#include "ps2_ai.h"
#include "ps2_ai_script.h"
#include "ps2_ai_units.h"

enum { TRANSPORT = 545, TOWN = 109, FORWARD_BUILDERS = 0xE2, SEED = 5 };

static int sea_axis, sea_at, side_of_2; /* 0 the water runs along y, 1 along x */

/* A strait between the two towns, with a beach on each side and nothing on
 * it, on flat ground, and no soldiers but those of the test. */
static void strait(ps2_campaign_session_t *session) {
    ps2_scn_map_t *map = &session->world->map;
    float town[2][2] = {{0}};
    for(int p = 1; p <= 2; ++p)
        for(int i = 0; i < session->world->player[p].unit_count; ++i)
            if(session->world->player[p].units[i].type == TOWN) {
                town[p - 1][0] = session->world->player[p].units[i].x;
                town[p - 1][1] = session->world->player[p].units[i].y;
            }
    sea_axis = fabsf(town[0][0] - town[1][0]) < fabsf(town[0][1] - town[1][1]);
    sea_at = (int)((town[0][sea_axis] + town[1][sea_axis]) / 2.0f);
    side_of_2 = town[1][sea_axis] > town[0][sea_axis] ? 1 : -1;
    for(int y = 0; y < map->height; ++y)
        for(int x = 0; x < map->width; ++x) {
            const int d = abs((sea_axis ? y : x) - sea_at);
            map->tiles[y * map->width + x].terrain = d <= 5 ? 1 : d <= 7 ? 2 : 0;
            map->tiles[y * map->width + x].elevation = 0;
        }
    ps2_scn_map_rebuild_geometry(map);
    for(int p = 0; p <= 2; ++p) {
        int left = 0;
        for(int i = 0; i < session->world->player[p].unit_count; ++i) {
            const ps2_scn_unit_t u = session->world->player[p].units[i];
            if(fabsf((sea_axis ? u.y : u.x) - (float)sea_at) > 14.0f && u.type != SCOUT)
                session->world->player[p].units[left++] = u;
        }
        session->world->player[p].unit_count = left;
    }
}

/* How far from the middle of the water, towards the town of the computer. */
static float inland(const ps2_object_t *o) {
    return ((sea_axis ? o->y : o->x) - (float)sea_at - 0.5f) * (float)side_of_2;
}

static ps2_object_t *add(ps2_live_world_t *w, int player, int id, float from_sea, float along) {
    const float d = (float)sea_at + 0.5f + from_sea * (float)side_of_2;
    ps2_object_t *o = ps2_live_world_spawn_unit(w, player, (int16_t)id, sea_axis ? along : d,
                                                sea_axis ? d : along, 0.0f, 2);
    assert(o != NULL);
    return o;
}

static ps2_object_t *still(ps2_live_world_t *w, int32_t id) {
    return ps2_func_332E60(&w->registry, id);
}

static void number(ps2_live_world_t *w, const char *name, int value) {
    const int sn = ps2_ai_units_symbol(name);
    assert(sn >= 0);
    w->ai_players[2]->sn[sn] = value;
}

/* As if its ships had been everywhere. */
static void know_all(ps2_live_world_t *w) {
    assert(ps2_func_1384C0(w->visibility[2], 0, 0, w->map_copy.width - 1, w->map_copy.height - 1,
                           0) >= 0);
}

/* Only the tactical part works. */
static void silence(ps2_live_world_t *w) {
    for(int i = 0; i < w->ai_players[2]->rule_count; ++i)
        w->ai_players[2]->rules[i].disabled = 1;
    number(w, "sn-number-explore-groups", 0);
    number(w, "sn-cap-civilian-explorers", 0);
    number(w, "sn-percent-attack-soldiers", 100);
    number(w, "sn-group-form-distance", 8);
}

static ps2_ai_group_t *group_of(ps2_live_world_t *w, int32_t id) {
    ps2_ai_units_t *u = w->ai_players[2]->units;
    for(int i = 0; i < u->group_count; ++i)
        for(int k = 0; k < u->groups[i].count; ++k)
            if(u->groups[i].ids[k] == id)
                return &u->groups[i];
    return NULL;
}

static int count_type(const ps2_live_world_t *w, int type) {
    const ps2_ai_units_t *u = w->ai_players[2]->units;
    int n = 0;
    for(int i = 0; i < u->group_count; ++i)
        n += u->groups[i].type == type;
    return n;
}

static int aboard(ps2_live_world_t *w, const int32_t *ids, int count, int32_t ship) {
    int n = 0;
    for(int i = 0; i < count; ++i) {
        const ps2_object_t *o = still(w, ids[i]);
        n += o != NULL && o->f1C != NULL && o->f1C->id == ship;
    }
    return n;
}

static int across(ps2_live_world_t *w, const int32_t *ids, int count) {
    int n = 0;
    for(int i = 0; i < count; ++i) {
        const ps2_object_t *o = still(w, ids[i]);
        n += o != NULL && o->f1C == NULL && inland(o) < -5.0f;
    }
    return n;
}

enum { MEN = 5 };

static ps2_live_world_t *attackers(int rules, ps2_campaign_session_t **session, int32_t *ids,
                                   int count, int32_t *ship) {
    ps2_live_world_t *w = start(SEED, rules, session, NULL);
    silence(w);
    know_all(w);
    war(w);
    for(int i = 0; i < count; ++i)
        ids[i] = add(w, 2, MILITIA, 10.0f + (float)(i / 6), 45.0f + (float)(i % 6))->id;
    *ship = add(w, 2, TRANSPORT, 1.0f, 48.0f)->id;
    ticks(w, 10);
    assert(ps2_ai_units_attack_now(w, w->ai_players[2]) == 0);
    return w;
}

/* Soldiers go over, with a save when nobody is aboard yet (1), at sea (2) or
 * while they land (3). 0 plays it without stopping. */
static void check_attack(int save) {
    ps2_campaign_session_t *session;
    int32_t ids[MEN], ship;
    int saved = save == 0, most = 0, landed = 0, fought = 0;
    ps2_live_world_t *w = attackers(PS2_RULES_CURRENT, &session, ids, MEN, &ship);
    const ps2_ai_group_t *g;
    for(int t = 0; t < 4000 && !fought; ++t) {
        int in, over;
        ticks(w, 1);
        in = aboard(w, ids, MEN, ship);
        over = across(w, ids, MEN);
        g = group_of(w, ids[0]);
        most = in > most ? in : most;
        assert(g == NULL || g->type == PS2_AI_GROUP_ATTACK);
        if(!saved && g != NULL &&
           ((save == 1 && g->state == PS2_AI_BOARD && g->ship == ship && in == 0) ||
            (save == 2 && g->state == PS2_AI_LAND && in == MEN &&
             fabsf(inland(still(w, ship))) < 2.0f) ||
            (save == 3 && g->state == PS2_AI_LAND && in == 0))) {
            const int state = g->state;
            reload(&w, &session, SEED);
            silence(w);
            g = group_of(w, ids[0]);
            assert(g != NULL && g->state == state && g->ship == ship);
            assert(aboard(w, ids, MEN, ship) == in);
            saved = 1;
        }
        landed |= over == MEN;
        g = group_of(w, ids[0]);
        fought = landed && g != NULL && g->state == PS2_AI_ATTACK && g->ship == -1 &&
                 still(w, g->target) != NULL && still(w, g->target)->owner->number == 1;
    }
    assert(saved && most == MEN && landed && fought);
    {
        const int32_t target = group_of(w, ids[0])->target;
        const float before = still(w, target)->hitpoints;
        int hurt = 0;
        for(int t = 0; t < 4000 && !hurt; ++t) {
            ticks(w, 1);
            hurt = still(w, target) == NULL || still(w, target)->hitpoints < before;
        }
        assert(hurt); /* the attack goes on */
        g = group_of(w, ship);
        assert(g != NULL && g->type == PS2_AI_GROUP_TRANSPORT && g->state == PS2_AI_GATHER);
        assert(inland(still(w, ship)) > 0.0f); /* it came back */
    }
    printf("attack %d: %d soldiers crossed, landed and fought\n", save, most);
    stop(w, session);
}

static void check_old_rules(void) {
    ps2_campaign_session_t *session;
    int32_t ids[MEN], ship;
    ps2_live_world_t *w = attackers(PS2_RULES_COUNTS, &session, ids, MEN, &ship);
    w->ai_players[2]->script->state.number[FORWARD_BUILDERS] = 2;
    for(int t = 0; t < 1500; ++t) {
        ticks(w, 1);
        assert(aboard(w, ids, MEN, ship) == 0);
    }
    assert(count_type(w, PS2_AI_GROUP_TRANSPORT) == 0 && count_type(w, PS2_AI_GROUP_BUILDERS) == 0);
    puts("old rules: nobody goes aboard");
    stop(w, session);
}

/* More soldiers than room: the rest make another group and wait their turn. */
static void check_full(void) {
    enum { MANY = 14 };
    ps2_campaign_session_t *session;
    int32_t ids[MANY], ship;
    int room, split = 0, over = 0;
    ps2_live_world_t *w = attackers(PS2_RULES_CURRENT, &session, ids, MANY, &ship);
    room = still(w, ship)->master->f01;
    assert(room < MANY - 2);
    for(int t = 0; t < 8000 && over < MANY - 2; ++t) {
        ticks(w, 1);
        assert(aboard(w, ids, MANY, ship) <= room);
        split |= count_type(w, PS2_AI_GROUP_ATTACK) > 1;
        over = across(w, ids, MANY);
        for(int i = 0; i < MANY; ++i) /* nobody shoots them meanwhile */
            if(still(w, ids[i]) != NULL)
                still(w, ids[i])->hitpoints = (float)still(w, ids[i])->master->hitpoints;
    }
    printf("full: room for %d, %d of %d crossed\n", room, over, MANY);
    assert(split && over >= MANY - 2);
    stop(w, session);
}

/* The transport sinks while they wait, or with them at sea. */
static void check_sunk(int at_sea) {
    ps2_campaign_session_t *session;
    int32_t ids[MEN], ship;
    int sunk = 0;
    ps2_live_world_t *w = attackers(PS2_RULES_CURRENT, &session, ids, MEN, &ship);
    for(int t = 0; t < 3000 && !sunk; ++t) {
        const ps2_ai_group_t *g;
        ticks(w, 1);
        g = group_of(w, ids[0]);
        if(g != NULL && g->ship == ship && g->state == (at_sea ? PS2_AI_LAND : PS2_AI_BOARD) &&
           aboard(w, ids, MEN, ship) == (at_sea ? MEN : 0)) {
            assert(ps2_live_world_destroy_object(w, still(w, ship)) >= 0);
            sunk = 1;
        }
    }
    assert(sunk);
    ticks(w, 600);
    assert(count_type(w, PS2_AI_GROUP_TRANSPORT) == 0);
    if(at_sea)
        for(int i = 0; i < MEN; ++i)
            assert(still(w, ids[i]) == NULL || still(w, ids[i])->state > 2);
    else
        assert(group_of(w, ids[0]) != NULL && group_of(w, ids[0])->ship == -1);
    printf("sunk %s: the groups are clean\n", at_sea ? "at sea" : "before leaving");
    stop(w, session);
}

static void check_builders(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(SEED, PS2_RULES_CURRENT, &session, NULL);
    int32_t ids[2] = {-1, -1};
    int over = 0, seen = 0;
    silence(w);
    know_all(w);
    war(w);
    ticks(w, 100);
    assert(count_type(w, PS2_AI_GROUP_BUILDERS) == 0); /* the usual number is none */
    w->ai_players[2]->script->state.number[FORWARD_BUILDERS] = 2;
    ticks(w, 100);
    assert(count_type(w, PS2_AI_GROUP_BUILDERS) == 1); /* they wait for a ship */
    (void)add(w, 2, TRANSPORT, 1.0f, 48.0f);
    for(int t = 0; t < 8000 && over < 2; ++t) {
        const ps2_ai_units_t *u = w->ai_players[2]->units;
        ticks(w, 1);
        for(int i = 0; i < u->group_count && !seen; ++i)
            if(u->groups[i].type == PS2_AI_GROUP_BUILDERS) {
                assert(u->groups[i].count == 2);
                ids[0] = u->groups[i].ids[0];
                ids[1] = u->groups[i].ids[1];
                seen = 1;
            }
        over = across(w, ids, 2);
    }
    assert(over == 2 && still(w, ids[0])->master->unit_class == 4);
    ticks(w, 200);
    assert(group_of(w, ids[0])->state == PS2_AI_GATHER && group_of(w, ids[0])->ship == -1);
    puts("builders: two villagers crossed and stay there");
    stop(w, session);
}

int main(int argc, char **argv) {
    FILE *archive = open_game(argc, argv);
    const int part = argc > 3 ? atoi(argv[3]) : -1;
    start_change = strait;
    if(part < 0 || part == 0) {
        check_attack(0);
        check_attack(1);
        check_old_rules();
    }
    if(part < 0 || part == 1) {
        check_attack(2);
        check_attack(3);
        check_sunk(0);
        check_sunk(1);
    }
    if(part < 0 || part == 2) {
        check_full();
        check_builders();
    }
    fclose(archive);
    printf("PS2 computers' transports test passed\n");
    return 0;
}
