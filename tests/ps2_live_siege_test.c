/* Trebuchets in a running game: they fold to move and unfold to fire. */
#include "ps2_live_test_game.h"
#include "dc_live_play.h"
#include "ps2_ui.h"

enum { FOLDED = 331, READY = 42 };

static ps2_object_t *add(ps2_live_world_t *w, int player, int id, const float at[2], float dx) {
    ps2_object_t *o = ps2_live_world_spawn_unit(w, player, (int16_t)id, at[0] + dx, at[1], 0.0f, 2);
    assert(o != NULL);
    return o;
}

static ps2_object_t *still(ps2_live_world_t *w, int32_t id) {
    return ps2_func_332E60(&w->registry, id);
}

static int kind(const ps2_object_t *o) {
    const ps2_action_state_t *a = ps2_func_139860(o->fCC);
    return a != NULL ? a->kind : 0;
}

static int has_button(const ps2_live_world_t *w, int wanted) {
    ps2_live_cmd_t buttons[24];
    int total, n = ps2_live_world_list_commands_page(w, 0, buttons, 24, &total), found = 0;
    assert(n >= 0);
    for(int i = 0; i < n; ++i)
        found |= buttons[i].kind == wanted;
    return found;
}

static int percent = -1;

static void read_line(const ps2_ui_text_probe_t *line) {
    int value;
    char last = 0;
    if(line->length < 8) {
        char text[8] = {0};
        memcpy(text, line->text, line->length);
        if(sscanf(text, "%d%c", &value, &last) == 2 && last == '%')
            percent = value;
    }
}

/* 2E9630: the panel says how much of it is done. */
static void check_done(const ps2_live_world_t *w, const ps2_object_t *o) {
    static uint16_t frame[640 * 448];
    int16_t done = -1;
    assert(ps2_func_347810(ps2_func_139860(o->fCC), &done) > 0);
    percent = -1;
    ps2_ui_text_probe = read_line;
    assert(dc_live_play_render_host(w, "build/disc/ALL_DATA.BIN", o->x, o->y, frame, 640, 448, 640) == 0);
    ps2_ui_text_probe = NULL;
    printf("%d%% done, the panel says %d\n", done, percent);
    assert(done > 0 && done < 100 && percent == done);
}

static int until(ps2_live_world_t *w, const ps2_object_t *o, int id, int limit) {
    int t;
    for(t = 0; t < limit && (o->master->id != id || kind(o) == 0x7C || kind(o) == 0x7D); ++t)
        ticks(w, 1);
    assert(t < limit);
    return t;
}

static void check_one(void) {
    ps2_campaign_session_t *session;
    float at[2], to[2];
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    ps2_object_t *o, *house;
    int32_t id, house_id;
    int t;
    ticks(w, 20);
    war(w);
    find_field(w, 27.0f, at, to);
    o = add(w, 1, FOLDED, at, 0.0f);
    id = o->id;
    choose(w, &o, 1);
    assert(has_button(w, PS2_LIVE_CMD_UNPACK) && !has_button(w, PS2_LIVE_CMD_PACK));
    assert(ps2_live_world_order(w, NULL, at[0] + 4.0f, at[1]) == 1); /* folded, it walks */
    for(t = 0; t < 600 && fabsf(o->x - at[0] - 4.0f) > 0.5f; ++t)
        ticks(w, 1);
    assert(t < 600);
    ticks(w, 20);
    assert(ps2_live_world_pack_selected(w, 1) == 0 && ps2_live_world_pack_selected(w, 0) == 1);
    ticks(w, 30);
    assert(kind(o) == 0x7D && ps2_live_world_pack_selected(w, 0) == 0);
    check_done(w, o);
    reload(&w, &session, 77); /* half unfolded */
    o = still(w, id);
    printf("unfolds in %d ticks\n", 30 + until(w, o, READY, 600));
    choose(w, &o, 1);
    assert(has_button(w, PS2_LIVE_CMD_PACK) && !has_button(w, PS2_LIVE_CMD_UNPACK));
    ticks(w, 20);
    assert(ps2_live_world_order(w, NULL, at[0] + 9.0f, at[1]) >= 0);
    ticks(w, 200);
    assert(fabsf(o->x - at[0] - 4.0f) < 1.0f && o->master->id == READY);
    house = add(w, 2, HOUSE, at, 16.0f); /* in range */
    house_id = house->id;
    assert(ps2_live_world_order(w, house, house->x, house->y) == 1);
    for(t = 0; t < 2000 && (house = still(w, house_id)) != NULL && house->hitpoints > 0.0f; ++t)
        ticks(w, 1);
    assert(t < 2000);
    printf("a house falls in %d ticks\n", t);
    ticks(w, 100);
    assert(ps2_live_world_pack_selected(w, 1) == 1);
    ticks(w, 40);
    assert(kind(o) == 0x7C);
    choose(w, &o, 1);
    check_done(w, o);
    reload(&w, &session, 77); /* half folded */
    o = still(w, id);
    printf("folds in %d ticks\n", 40 + until(w, o, FOLDED, 600));
    ticks(w, 5);
    assert(ps2_func_139720(o->fCC) == 0 && ((ps2_behavior_slot_t *)o->fC8)->state->f44[2] == -1);
    /* Told to attack while folded, it goes in range, unfolds and fires. */
    choose(w, &o, 1);
    house = add(w, 2, HOUSE, at, 26.0f);
    house_id = house->id;
    assert(ps2_live_world_order(w, house, house->x, house->y) == 1);
    for(t = 0; t < 4000 && (house = still(w, house_id)) != NULL && house->hitpoints > 0.0f; ++t) {
        o->hitpoints = (float)o->master->hitpoints; /* the computer's scout answers */
        ticks(w, 1);
    }
    assert(t < 4000 && o->master->id == READY && o->x > at[0] + 6.0f);
    printf("goes and destroys another in %d ticks\n", t);
    /* Stopped while it folds, it stays ready to fire. */
    ticks(w, 40);
    assert(ps2_live_world_pack_selected(w, 1) == 1);
    ticks(w, 30);
    assert(kind(o) == 0x7C && ps2_live_world_stop_selected(w) > 0);
    ticks(w, 5);
    assert(kind(o) != 0x7C && o->master->id == READY && o->graphic == o->master->standing_graphic);
    stop(w, session);
}

/* Several go together. 2790F0 folds only those of the computer players: a
 * person's stay ready until told to fold. */
static void check_group(void) {
    ps2_campaign_session_t *session;
    float at[2], to[2];
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    ps2_object_t *o[4];
    int t, there = 0;
    ticks(w, 20);
    war(w);
    find_field(w, 27.0f, at, to);
    for(int i = 0; i < 4; ++i)
        o[i] = add(w, 1, i < 2 ? FOLDED : READY, at, (float)i * 2.0f);
    choose(w, o, 4);
    assert(has_button(w, PS2_LIVE_CMD_PACK) && has_button(w, PS2_LIVE_CMD_UNPACK));
    for(int turn = 0; turn < 2; ++turn) {
        const int want = turn == 0 ? 2 : 4;
        assert(ps2_live_world_order(w, NULL, to[0], to[1]) > 0);
        for(t = 0, there = 0; t < 3000 && there < want; ++t) {
            ticks(w, 1);
            there = 0;
            for(int i = 0; i < 4; ++i)
                there += o[i]->master->id == FOLDED &&
                         hypotf(o[i]->x - to[0], o[i]->y - to[1]) < 6.0f;
        }
        printf("%d of 4 arrive in %d ticks\n", there, t);
        assert(there == want);
        if(turn == 0) {
            assert(o[2]->master->id == READY && o[3]->master->id == READY &&
                   o[2]->x < at[0] + 8.0f && o[3]->x < at[0] + 8.0f);
            assert(ps2_live_world_pack_selected(w, 1) == 2);
            ticks(w, 260);
        }
    }
    stop(w, session);
}

/* A computer player's unfolds by itself for what is in range. */
static void check_computer(void) {
    ps2_campaign_session_t *session;
    float at[2], to[2];
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    ps2_object_t *o, *house;
    int t;
    ticks(w, 20);
    war(w);
    find_field(w, 27.0f, at, to);
    o = add(w, 2, FOLDED, at, 0.0f);
    house = add(w, 1, HOUSE, at, 20.0f);
    assert(w->action_make_view.object_vt300(o, house, 0, -1, house->x, house->y, 0.0f) >= 0);
    for(t = 0; t < 4000 && house->hitpoints > 0.0f; ++t)
        ticks(w, 1);
    printf("computer: house %.0f in %d ticks, master %d\n", house->hitpoints, t, o->master->id);
    assert(t < 4000);
    stop(w, session);
}

/* A game of before these rules starts as it did, so its saves load. */
static void check_older(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(77, PS2_RULES_MONKS, &session, NULL);
    ticks(w, 20);
    reload(&w, &session, 77);
    assert(w->session->rules == PS2_RULES_MONKS);
    stop(w, session);
}

/* Orders at random, with some of them killed on the way. */
static void check_chaos(int seed) {
    static const int kinds[] = {FOLDED, READY, MILITIA, RAM, VILLAGER, READY};
    ps2_campaign_session_t *session;
    float at[2], to[2];
    ps2_live_world_t *w = start(seed, PS2_RULES_CURRENT, &session, NULL);
    uint32_t random = (uint32_t)seed * 2654435761u;
    int32_t ids[24];
    int folds = 0, unfolds = 0;
#define NEXT(limit) (((random = random * 1664525u + 1013904223u) >> 12) % (uint32_t)(limit))
    ticks(w, 20);
    war(w);
    find_field(w, 27.0f, at, to);
    for(int i = 0; i < 24; ++i) {
        ps2_object_t *o = ps2_live_world_spawn_unit(w, i < 16 ? 1 : 2, (int16_t)kinds[i % 6],
                                                    at[0] - 2.0f + (float)(i % 8) * 2.0f,
                                                    at[1] - 2.0f + (float)(i / 8) * 2.0f, 0.0f, 2);
        assert(o != NULL);
        ids[i] = o->id;
    }
    for(int turn = 0; turn < 200 && w->outcome == 0; ++turn) {
        ps2_object_t *who[24], *other = still(w, ids[NEXT(24)]);
        int count = 0;
        for(int i = 0; i < 24; ++i) {
            ps2_object_t *o = still(w, ids[i]);
            if(o != NULL && o->owner->number == 1 && o->state == 2 && o->f1C == NULL && NEXT(3) == 0)
                who[count++] = o;
        }
        if(count > 0) {
            const int what = (int)NEXT(8);
            float x = at[0] + (float)NEXT(26), y = at[1] - 3.0f + (float)NEXT(6);
            choose(w, who, count);
            if(what < 4)
                assert(ps2_live_world_pack_selected(w, what & 1) >= 0);
            else if(what < 6 && other != NULL && other->state == 2)
                assert(ps2_live_world_order(w, other, other->x, other->y) >= 0);
            else if(what == 6)
                assert(ps2_live_world_order(w, NULL, x, y) >= 0);
            else
                assert(ps2_live_world_attack_ground(w, x, y) >= 0);
            if(NEXT(30) == 0)
                assert(ps2_live_world_kill_selected(w) >= 0);
        }
        for(int k = 0; k < 40; ++k) {
            ticks(w, 1);
            for(int i = 0; i < 24; ++i) {
                ps2_object_t *o = still(w, ids[i]);
                folds += o != NULL && o->fCC != NULL && kind(o) == 0x7C;
                unfolds += o != NULL && o->fCC != NULL && kind(o) == 0x7D;
            }
        }
        if(turn % 20 == 10)
            reload(&w, &session, seed);
    }
#undef NEXT
    printf("chaos %d: %d ticks folding, %d unfolding\n", seed, folds, unfolds);
    assert(folds > 0 && unfolds > 0);
    stop(w, session);
}

/* A castle makes them, although they are not of the type of other units. */
static void check_training(void) {
    ps2_campaign_session_t *session;
    float at[2], to[2];
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    ps2_object_player_t *p = &w->players[1];
    ps2_object_t *castle;
    int people, t;
    find_field(w, 20.0f, at, to);
    castle = add(w, 1, 82, at, 0.0f);
    ps2_object_master_table_entry(w->player_master_tables[1], FOLDED)->f42 = 1;
    for(int i = 0; i < 4; ++i)
        p->resources[i] = 5000.0f;
    choose(w, &castle, 1);
    people = ps2_live_world_population(w, 1);
    assert(people == (int)p->resources[11]);
    assert(ps2_live_world_train_unit(w, castle, FOLDED) == 1 && castle->f157 == 1);
    ticks(w, 20);
    reload(&w, &session, 77); /* half made */
    p = &w->players[1];
    for(t = 0; t < 1000 && ps2_live_world_population(w, 1) == people; ++t)
        ticks(w, 1);
    assert(t < 1000 && (int)p->resources[11] == people + 1);
    assert(p->objects.items[p->objects.count - 1]->master->id == FOLDED);
    stop(w, session);
}

/* A castle takes the order to attack, and the player hears of what is too
 * close or too far to be hit. */
static void check_ranges(void) {
    ps2_campaign_session_t *session;
    float at[2], to[2], hits;
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    ps2_object_t *castle, *mangonel, *near_house, *far_house, *second;
    const char *close = ps2_ui_string(0xBFB), *away = ps2_ui_string(0xBFC);
    int t;
    ticks(w, 20);
    war(w);
    find_field(w, 27.0f, at, to);
    castle = add(w, 1, 82, at, 0.0f);
    near_house = add(w, 2, HOUSE, at, 7.0f);
    second = add(w, 2, HOUSE, (float[2]){at[0], at[1] + 3.0f}, 7.0f);
    far_house = add(w, 2, HOUSE, at, 20.0f);
    ticks(w, 5);
    choose(w, &castle, 1);
    for(int k = 0; k < 2; ++k) { /* the one it is told to, whichever */
        ps2_object_t *target = k ? second : near_house;
        w->chat_text[0] = 0;
        hits = target->hitpoints;
        assert(ps2_live_world_would_attack(w, target) == 1);
        assert(ps2_live_world_order(w, target, target->x, target->y) == 1);
        assert(w->chat_text[0] == 0 && castle->f15B == 0);
        for(t = 0; t < 600 && target->hitpoints == hits; ++t)
            ticks(w, 1);
        printf("castle hits house %d after %d ticks\n", k, t);
        assert(t < 600);
    }
    hits = far_house->hitpoints;
    assert(ps2_live_world_order(w, far_house, far_house->x, far_house->y) >= 0);
    assert(strcmp(w->chat_text, away) == 0);
    ticks(w, 200);
    assert(far_house->hitpoints == hits && castle->f15B == 0);
    w->chat_text[0] = 0;
    assert(ps2_live_world_order(w, NULL, at[0], at[1] + 5.0f) == 1 && castle->f15B != 0);
    assert(w->chat_text[0] == 0); /* its gather point */
    mangonel = add(w, 1, 280, at, 18.0f);
    choose(w, &mangonel, 1);
    assert(ps2_live_world_order(w, far_house, far_house->x, far_house->y) == 1);
    assert(strcmp(w->chat_text, close) == 0);
    w->chat_text[0] = 0;
    assert(ps2_live_world_order(w, second, second->x, second->y) == 1);
    assert(w->chat_text[0] == 0); /* it can come nearer */
    assert(ps2_live_world_attack_ground(w, mangonel->x + 1.0f, mangonel->y) == 1);
    assert(strcmp(w->chat_text, close) == 0);
    stop(w, session);
}

int main(int argc, char **argv) {
    FILE *archive = open_game(argc, argv);
    check_one();
    check_training();
    check_ranges();
    check_group();
    check_computer();
    check_older();
    for(int seed = 77; seed < 80; ++seed)
        check_chaos(seed);
    ps2_los_tables_release(los_tables);
    fclose(archive);
    puts("live siege tests passed");
    return 0;
}
