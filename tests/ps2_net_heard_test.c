/* 18E070 and 2902A0: the computers hear the numbers that somebody writes, and
 * one on the same side gives what it is asked for. */
#include "ps2_live_test_game.h"

#include "dc_live_order.h"
#include "ps2_ai_script.h"

static const uint8_t *taunt(const ps2_live_world_t *w, int player) {
    assert(w->ai_players[player] != NULL && w->ai_players[player]->script != NULL);
    return w->ai_players[player]->script->state.taunt;
}

static int marks(const ps2_live_world_t *w) {
    int n = 0;
    for(int i = 0; i < 256; ++i)
        n += taunt(w, 2)[i] != 0;
    return n;
}

static void test_what_is_heard(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    static const char *const none[] = {"hello", "", "0", "-4", "257", "99999999999999999999", ";4", "x4"};
    for(size_t i = 0; i < sizeof none / sizeof *none; ++i) {
        assert(dc_live_order_chat(w, none[i], 0xFFu) >= 0);
        assert(marks(w) == 0);
    }
    assert(dc_live_order_chat(w, "4", 1u << 1) == 1 && marks(w) == 0); /* not for it */
    assert(dc_live_order_chat(w, "4 wood", 0xFFu) == 1 && marks(w) == 1 && taunt(w, 2)[3] == 1);
    assert(dc_live_order_chat(w, " 230", 0xFFu) == 1 && marks(w) == 2 && taunt(w, 2)[229] == 1);
    assert(dc_live_order_chat(w, "256", 0xFFu) == 1 && taunt(w, 2)[255] == 1);
    ps2_net_order_heard(w, 2, 0xFF, "4");
    assert(taunt(w, 2)[3] == 3);
    ps2_net_order_heard(w, 0, 0xFF, "5");
    ps2_net_order_heard(w, 9, 0xFFFFFFFFu, "5");
    assert(taunt(w, 2)[4] == 0);
    stop(w, session);
    /* A game that was saved before goes on as it was. */
    w = start(77, PS2_RULES_HEARD - 1, &session, NULL);
    assert(dc_live_order_chat(w, "4", 0xFFu) == 1 && marks(w) == 0);
    stop(w, session);
}

/* Those of the two easy levels do not have the rules that answer. */
static void harder(ps2_campaign_session_t *session) { session->difficulty = 2; }

/* What the computer has given after somebody asks it, -1 it has not listened. */
enum { NEEDED = 5, WOOD = 1, WONDER = 20 }; /* goals and value of petersen_constants */
typedef struct {
    int number, resource;
    int first; /* what is said before */
    int rich;  /* 1: it has plenty from the beginning */
    int age;   /* 1: it is in the feudal age when asked */
    float gives;
} ask_t;

static float asked(const ask_t *ask, int ally) {
    const int number = ask->number, resource = ask->resource;
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    char text[8];
    const ps2_object_t *town = NULL;
    float before, given = 0.0f;
    for(int k = 0; k < 4 && ask->rich; ++k)
        w->players[2].resources[k] = 3000.0f;
    ticks(w, 1200);
    /* petersen_gather: with less than 100 of wood in the dark age it needs wood, and
     * nothing takes that back until the feudal age. */
    assert((w->ai_players[2]->goals[NEEDED] == WOOD) == !ask->rich);
    if(ask->age != 0) {
        assert(ps2_func_2D34A0(&w->native_tech_views[2], 101) == 1);
        ticks(w, 300);
        w->players[2].resources[1] = 3000.0f;
        ticks(w, 300);
        assert(w->ai_players[2]->goals[NEEDED] != WOOD);
    }
    /* 282F00: nobody gives without a market. */
    for(int i = 0; i < w->players[2].objects.count && town == NULL; ++i)
        if(w->players[2].objects.items[i] != NULL && w->players[2].objects.items[i]->master->id == 109)
            town = w->players[2].objects.items[i];
    assert(town != NULL && ps2_live_world_spawn_unit(w, 2, 84, town->x + 8.0f, town->y, 0.0f, 2) != NULL);
    if(ally) {
        assert(ps2_live_world_set_stance(w, 1, 2, 0) == 1);
        assert(ps2_live_world_set_stance(w, 2, 1, 0) == 1);
    }
    for(int k = 0; k < 4; ++k)
        w->players[2].resources[k] = 3000.0f;
    if(ask->first != 0) {
        snprintf(text, sizeof text, "%d", ask->first);
        assert(dc_live_order_chat(w, text, 0xFFu) == 1);
        ticks(w, 300);
        /* petersen_wonder: an ally that says 200 leaves it without a wonder. */
        assert((w->ai_players[2]->goals[WONDER] == 0) == ally);
    }
    snprintf(text, sizeof text, "%d", number);
    assert(dc_live_order_chat(w, text, 0xFFu) == 1 && taunt(w, 2)[number - 1] == 1);
    for(int t = 0; t < 1200 && given <= 0.0f; ++t) {
        before = w->players[1].resources[resource];
        ticks(w, 1);
        if(w->players[1].resources[resource] - before >= 50.0f)
            given = w->players[1].resources[resource] - before;
    }
    if(given <= 0.0f && taunt(w, 2)[number - 1] != 0)
        given = -1.0f;
    stop(w, session);
    return given;
}

int main(int argc, char **argv) {
    /* petersen_diplomacy: 4 wants that it does not need wood, 5 that it has given up
     * the wonder. */
    static const ask_t ask[] = {
        {3, 0, 0, 0, 0, 100.0f},   {4, 1, 0, 0, 0, -1.0f}, {4, 1, 0, 1, 0, 100.0f},
        {4, 1, 0, 0, 1, 100.0f},   {5, 3, 0, 0, 0, -1.0f}, {5, 3, 200, 0, 0, 100.0f},
        {6, 2, 0, 0, 0, 100.0f}};
    FILE *archive;
    (void)write_save; (void)used_groups;
    if(argc < 3)
        return 2;
    setbuf(stdout, NULL);
    archive = open_game(argc, argv);
    test_what_is_heard();
    start_change = harder;
    for(size_t i = 0; i < sizeof ask / sizeof *ask; ++i) {
        const float friend = asked(&ask[i], 1), enemy = asked(&ask[i], 0);
        printf("%d (after %d, rich %d, age %d): an ally gives %.0f, an enemy %.0f\n", ask[i].number,
               ask[i].first, ask[i].rich, ask[i].age, (double)friend, (double)enemy);
        assert(enemy == -1.0f && friend == ask[i].gives);
    }
    fclose(archive);
    puts("ps2_net_heard_test passed");
    return 0;
}
