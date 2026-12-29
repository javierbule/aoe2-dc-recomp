/* What a fight counts, training without houses and the notices of what is done. */
#include "ps2_live_test_game.h"
#include "ps2_triggers.h"

enum { TC = 109, BARRACKS = 12, TOWER = 79, CASTLE = 0x52, WALL = 117, SHEEP = 0x252,
       TREBUCHET = 42, FLAG = 600, TRANSPORT = 545 };

static ps2_object_t *add(ps2_live_world_t *w, int player, int id, float x, float y, int state) {
    ps2_object_t *o = ps2_live_world_spawn_unit(w, player, (int16_t)id, x, y, 0.0f, (uint8_t)state);
    assert(o != NULL);
    return o;
}

static int records(const ps2_live_world_t *w) {
    return w->obs_pool->total - w->obs_pool->available;
}

/* A flag has no height: it stands in nobody's way and leaves nothing behind. */
static void check_flag(int rules) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(77, rules, &session, NULL);
    float at[2], to[2];
    ps2_object_t *flag;
    int32_t id;
    int before;
    ticks(w, 20);
    find_field(w, 12.0f, at, to);
    before = records(w);
    flag = add(w, 1, FLAG, at[0], at[1], 2);
    id = flag->id;
    assert((flag->obstruction != NULL) == (rules < PS2_RULES_COUNTS));
    assert(flag->vtable->set_state(flag, 8) >= 0);
    ticks(w, 10);
    assert(ps2_func_332E60(&w->registry, id) == NULL && records(w) == before);
    stop(w, session);
}

static void kill(ps2_live_world_t *w, ps2_object_t *o, ps2_object_t *by) {
    static const ps2_technology_attack_t attacks[2] = {{3, 30000}, {4, 30000}};
    for(int i = 0; i < 10000 && o->hitpoints >= 1.0f; ++i)
        assert(ps2_func_274320(o, 1.0f, 2, attacks, by->owner, by, &w->combat_damage_view) == 1);
    assert(o->hitpoints < 1.0f);
}

static float value(const ps2_live_world_t *w, int player, int id) {
    float sum = 0.0f;
    const ps2_object_master_t *m = w->players[player].master[id];
    for(int i = 0; i < 3; ++i)
        if(m->costs[i].id >= 0 && m->costs[i].mode == 1)
            sum += (float)m->costs[i].amount;
    return sum;
}

static int events(const ps2_live_world_t *w, int player, int kind) {
    int n = 0;
    for(const ps2_event_t *e = w->score_event_head[player]; e != NULL; e = e->next)
        n += e->kind == kind;
    return n;
}

/* Kills one of player 2 and compares every count that may change. */
static void counted(ps2_live_world_t *w, int id, float x, float y, ps2_object_t *by, int unit,
                    int building) {
    static const int own[] = {0x14, 0x2B, 0xAA, 0xAC, 0x46, 0x77, 0x6F, 0x7F};
    static const int his[] = {0x9A, 0x9B, 0x98, 0x99, 0x88, 0x90};
    const int is_building = w->players[2].master[id]->type == 80;
    const float v = unit || building ? value(w, 2, id) : 0.0f;
    const float now[8] = {(float)unit, (float)building, v, is_building ? v : 0.0f,
                          (float)unit, (float)building, unit ? v : 0.0f, building ? v : 0.0f};
    const float lost[6] = {(float)unit, (float)building, v, is_building ? v : 0.0f,
                           (float)unit, (float)building};
    float a[8], b[6];
    ps2_object_t *o = add(w, 2, id, x, y, 2);
    for(int i = 0; i < 8; ++i)
        a[i] = w->players[1].resources[own[i]];
    for(int i = 0; i < 6; ++i)
        b[i] = w->players[2].resources[his[i]];
    kill(w, o, by);
    for(int i = 0; i < 8; ++i)
        if(w->players[1].resources[own[i]] != a[i] + now[i]) {
            fprintf(stderr, "master %d count %x: %g + %g\n", id, own[i], (double)a[i], (double)now[i]);
            assert(0);
        }
    for(int i = 0; i < 6; ++i)
        assert(w->players[2].resources[his[i]] == b[i] + lost[i]);
}

static void check_counts(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    float at[2], to[2];
    ps2_object_t *by, *o;
    for(int t = 0; t < 4000 && w->score_history[1].count <= 0; ++t)
        ticks(w, 1); /* no time line before its first point */
    war(w);
    find_field(w, 27.0f, at, to);
    by = add(w, 1, MILITIA, at[0], at[1], 2);
    counted(w, ARCHER, at[0] + 4, at[1], by, 1, 0);
    counted(w, HOUSE, at[0] + 8, at[1], by, 0, 1);
    counted(w, TREBUCHET, at[0] + 12, at[1], by, 1, 0);
    counted(w, WALL, at[0] + 15, at[1], by, 0, 0);
    counted(w, SHEEP, at[0] + 17, at[1], by, 0, 0);
    assert(events(w, 1, 7) == 0);
    counted(w, CASTLE, at[0] + 22, at[1], by, 0, 1);
    assert(events(w, 1, 7) == 1);
    ticks(w, 40);
    /* The parts of a town center take the damage to the whole. */
    o = NULL;
    for(int i = 0; i < w->players[2].objects.count; ++i)
        if(w->players[2].objects.items[i]->master->id == TC)
            o = w->players[2].objects.items[i];
    assert(o != NULL);
    for(int i = 0; i < 4; ++i)
        if(o->child[i] != NULL) {
            static const ps2_technology_attack_t hit[1] = {{4, 100}};
            const float before = o->hitpoints;
            assert(ps2_func_274320(o->child[i], 1.0f, 1, hit, by->owner, by,
                                   &w->combat_damage_view) == 1);
            assert(o->hitpoints < before && o->child[i]->hitpoints == o->hitpoints);
        }
    reload(&w, &session, 77);
    ticks(w, 100);
    stop(w, session);
}

static int message(const ps2_live_world_t *w, unsigned id) {
    int n = 0;
    for(unsigned i = 0; i < w->message_count; ++i)
        n += strcmp(ps2_live_world_message(w, i), ps2_ui_string(id)) == 0;
    return n;
}

static int picture(ps2_live_world_t *w, int32_t sheet, int32_t frame) {
    ps2_live_alert_icon_t icon;
    int n = 0;
    while(ps2_live_world_pop_alert_icon(w, &icon))
        n += icon.picture == sheet && icon.frame == frame;
    return n;
}

static void check_queue_and_notices(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    ps2_object_player_t *pl = &w->players[1];
    float at[2], to[2], room;
    char text[256], name[128];
    ps2_object_t *barracks, *house, *tc = NULL;
    const ps2_object_master_t *m = pl->master[MILITIA];
    int32_t id;
    int t, had;
    ticks(w, 20);
    find_field(w, 16.0f, at, to);
    for(int i = 0; i < pl->objects.count; ++i)
        if(pl->objects.items[i]->master->id == TC)
            tc = pl->objects.items[i];
    assert(tc != NULL);
    barracks = add(w, 1, BARRACKS, at[0], at[1], 2);
    id = barracks->id;
    pl->resources[0] = pl->resources[1] = pl->resources[2] = pl->resources[3] = 5000.0f;
    room = pl->resources[4];
    pl->resources[4] = 0.0f;
    assert(ps2_live_world_train_unit(w, barracks, MILITIA) == 1);
    had = (int)pl->resources[11];
    ticks(w, 100);
    assert(barracks->f157 == 1 && barracks->f154 == 4 && (int)pl->resources[11] == had);
    reload(&w, &session, 77);
    pl = &w->players[1];
    m = pl->master[MILITIA];
    barracks = ps2_func_332E60(&w->registry, id);
    pl->resources[4] = room + 20.0f;
    (void)picture(w, 0, 0);
    for(t = 0; t < 3000 && (int)pl->resources[11] == had; ++t)
        ticks(w, 1);
    assert(t < 3000 && picture(w, 0xC62A, m->f44) == 1);
    printf("waits for a house, then trains in %d ticks\n", t);

    house = add(w, 1, HOUSE, at[0] + 8, at[1], 0);
    assert(house->vtable->set_state(house, 2) >= 0);
    assert(picture(w, 0xC612, house->master->f44 + house->master->f170) == 1);
    add(w, 2, HOUSE, at[0] + 12, at[1], 2);
    assert(picture(w, 0xC612, house->master->f44 + house->master->f170) == 0);

    for(int i = 0; i < pl->objects.count; ++i)
        if(pl->objects.items[i]->master->id == TC)
            tc = pl->objects.items[i];
    assert(ps2_live_world_research_tech(w, tc, 22) >= 0);
    {
        ps2_live_cmd_t loom;
        assert(ps2_live_world_technology_command(w, 1, 22, &loom) == 1);
        for(t = 0; t < 2000 && picture(w, 0xC629, loom.icon) == 0; ++t)
            ticks(w, 1);
        assert(t < 2000);
    }
    /* Everybody hears of the age of another, without a picture. */
    assert(w->action_research_view.game_vt44(w, 0x64, 2, 0x65, 0, 0) == 1);
    ps2_live_world_player_name(w, 2, name, sizeof name);
    snprintf(text, sizeof text, ps2_ui_string(3036), name);
    assert(strcmp(w->chat_text, text) == 0 && picture(w, 0xC629, 0) == 0);

    assert(w->player_vtable.notify_event(pl, tc->id, tc->id, 0x207, 0, 0, 0) >= 0);
    assert(message(w, 3007) == 1);
    assert(w->player_vtable.notify_event(pl, tc->id, tc->id, 0x206, 0, 0, 0) >= 0);
    assert(message(w, 3008) == 1);
    assert(w->player_vtable.notify_event(&w->players[2], tc->id, tc->id, 0x206, 0, 0, 0) >= 0);
    assert(message(w, 3008) == 1);
    assert(w->action_make_view.game_vt44(w, 0x68, 1, MILITIA, barracks->id, 0) >= 0);
    assert(message(w, 3010) == 1);
    assert(w->action_core_b_view.game_vt44(w, 0x88, 1, 50, barracks->id, 0) >= 0);
    assert(message(w, 3094) == 1);
    pl->relations[2] = w->players[2].relations[1] = 1;
    w->diplomacy[1][2] = w->diplomacy[2][1] = 1;
    assert(w->native_tribe_app.notify(w, 139, 2, 0, 0, 0) >= 0 && message(w, 3099) == 0);
    war(w);
    assert(w->native_tribe_app.notify(w, 139, 2, 0, 0, 0) >= 0 && message(w, 3099) == 1);
    stop(w, session);
}

/* The computer still needs its houses first. */
static void check_computer_queue(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    ps2_object_player_t *pl = &w->players[2];
    float at[2], to[2];
    ps2_object_t *barracks;
    ticks(w, 20);
    find_field(w, 16.0f, at, to);
    barracks = add(w, 2, BARRACKS, at[0], at[1], 2);
    assert(pl->resource_f00 != 0);
    pl->resources[0] = pl->resources[1] = pl->resources[3] = 5000.0f;
    pl->resources[32] = pl->resources[11];
    assert(ps2_live_world_train_unit_for(w, 2, barracks, MILITIA) == 0);
    stop(w, session);
}

static void check_objectives(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    ps2_scn_triggers_t *slot = &session->world->triggers, saved = *slot;
    ps2_scn_effect_t wake = {.type = 8};
    ps2_scn_trigger_t t[3] = {{.enabled = 1, .effect_count = 1, .effects = &wake},
                              {.enabled = 0, .f05 = 1, .condition_count = 0},
                              {.enabled = 0, .f05 = 1}};
    ticks(w, 20);
    for(size_t i = 0; i < sizeof wake.param / sizeof wake.param[0]; ++i)
        wake.param[i] = -1;
    wake.param[13] = 1;
    ps2_triggers_release(w);
    slot->count = 3;
    slot->triggers = t;
    slot->order = NULL;
    assert(ps2_triggers_init(w) == 0);
    ticks(w, 80);
    assert(w->trig_enabled[1] == 2 && message(w, 3098) == 1);
    ps2_triggers_release(w);
    *slot = saved;
    assert(ps2_triggers_init(w) == 0);
    stop(w, session);
}

/* An ally inside a tower keeps its own player's master when the tower improves. */
static void check_ally_inside(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(81, PS2_RULES_CURRENT, &session, NULL);
    ps2_object_t *tower, *archer;
    float at[2], to[2];
    ticks(w, 20);
    find_field(w, 12.0f, at, to);
    w->players[1].diplomacy[2] = w->players[2].diplomacy[1] = 0;
    w->diplomacy[1][2] = w->diplomacy[2][1] = 0;
    tower = add(w, 2, TOWER, at[0], at[1], 2);
    archer = add(w, 1, 4, at[0] + 3.0f, at[1], 2);
    assert(ps2_live_world_garrison_unit(w, archer, tower) == 1);
    for(int i = 0; i < 400 && archer->f1C == NULL; ++i)
        ticks(w, 1);
    assert(archer->f1C == tower);
    for(int id = 0; id < w->effect_count; ++id)
        if(w->effect_cmd_counts[id] == 1 && w->effect_cmd_ptrs[id][0].opcode == 4)
            assert(ps2_live_world_apply_technology_effect(w, 2, (int16_t)id) == 1);
    ticks(w, 20);
    stop(w, session);
}

int main(int argc, char **argv) {
    FILE *archive = open_game(argc, argv);
    check_flag(PS2_RULES_CURRENT);
    check_flag(PS2_RULES_COUNTS - 1);
    check_counts();
    check_queue_and_notices();
    check_computer_queue();
    check_objectives();
    check_ally_inside();
    ps2_los_tables_release(los_tables);
    fclose(archive);
    puts("live counts: flags, kills, razed buildings, queue without houses and notices OK");
    return 0;
}
