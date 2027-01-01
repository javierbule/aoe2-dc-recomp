/* What a fight counts, training without houses and the notices of what is done. */
#include "ps2_live_test_game.h"
#include "ps2_triggers.h"
#include "dc_live_play.h"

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

/* The messages with what the text says after the name. */
static int told(const ps2_live_world_t *w, unsigned id) {
    char part[128];
    int n = 0;
    snprintf(part, sizeof part, "%s", strstr(ps2_ui_string(id), "%s") + 2);
    part[strcspn(part, "%")] = 0;
    assert(strlen(part) > 3);
    for(unsigned i = 0; i < w->message_count; ++i)
        n += strstr(ps2_live_world_message(w, i), part) != NULL;
    return n;
}

/* 301A90: where effects 11 and 12 put and send things. */
static void check_places(int rules) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(77, rules, &session, NULL);
    ps2_scn_triggers_t *slot = &session->world->triggers, saved = *slot;
    ps2_scn_effect_t does[5] = {{.type = 11}, {.type = 11}, {.type = 12}, {.type = 11}, {.type = 11}};
    ps2_scn_trigger_t t = {.enabled = 1, .effect_count = 5, .effects = does};
    ps2_object_t *men[6], *house, *scout;
    int32_t chosen[6];
    float from[2], to[2], off = rules >= PS2_RULES_TRIGGERS ? 0.0f : 0.5f, worst = 0.0f;
    int x, y;
    ticks(w, 20);
    find_field(w, 16.0f, from, to);
    x = (int)from[0];
    y = (int)from[1];
    for(int i = 0; i < 6; ++i) {
        men[i] = add(w, 1, MILITIA, from[0] + 4.0f + (float)(i % 3), from[1] + (float)(i / 3), 2);
        chosen[i] = 30000 + i;
        w->scn_unit_ids[w->scn_id_count] = chosen[i];
        w->live_unit_ids[w->scn_id_count++] = men[i]->id;
    }
    for(int k = 0; k < 5; ++k)
        for(size_t i = 0; i < sizeof does[k].param / sizeof does[k].param[0]; ++i)
            does[k].param[i] = -1;
    does[0].param[6] = HOUSE;
    does[1].param[6] = MILITIA;
    does[0].param[7] = does[1].param[7] = 1;
    does[0].param[14] = x;
    does[1].param[14] = x + 3;
    does[2].param[14] = x + 14;
    does[0].param[15] = does[1].param[15] = does[2].param[15] = y;
    does[2].param[4] = 6;
    does[3].param[6] = MILITIA; /* on the house, where there is no room */
    does[3].param[7] = 1;
    does[3].param[14] = x;
    does[3].param[15] = y;
    does[4].param[6] = HOUSE; /* half over the other one */
    does[4].param[7] = 1;
    does[4].param[14] = x + 1;
    does[4].param[15] = y;
    does[2].selected = chosen;
    ps2_triggers_release(w);
    slot->count = 1;
    slot->triggers = &t;
    slot->order = NULL;
    assert(ps2_triggers_init(w) == 0);
    for(int i = 0; i < 80 && w->triggers_fired == 0; ++i)
        ticks(w, 1);
    y = w->players[1].objects.count - (rules >= PS2_RULES_TRIGGERS ? 2 : 4);
    house = w->players[1].objects.items[y];
    scout = w->players[1].objects.items[y + 1];
    y = (int)from[1];
    assert(house->master->id == HOUSE && scout->master->id == MILITIA);
    assert(house->x == (float)x + off && house->y == (float)y + off);
    assert(hypotf(scout->x - (float)x - 3.5f, scout->y - (float)y - 0.5f) < 0.3f);
    ticks(w, 800);
    for(int i = 0; i < 6; ++i) {
        const float d = hypotf(men[i]->x - (float)x - 14.0f, men[i]->y - (float)y);
        if(d > worst)
            worst = d;
    }
    printf("rules %d: six men end up to %.2f tiles from the place\n", rules, worst);
    assert(worst < 3.0f);
    /* 2D6290: of who stands there, only an enemy is in the way of a building. */
    assert(ps2_live_world_create_fits(w, 1, HOUSE, (float)x + 8.0f, (float)y) == 1);
    add(w, 1, MILITIA, (float)x + 8.0f, (float)y, 2);
    assert(ps2_live_world_create_fits(w, 1, HOUSE, (float)x + 8.0f, (float)y) == 1);
    assert(ps2_live_world_create_fits(w, 2, HOUSE, (float)x + 8.0f, (float)y) == 0);
    ps2_triggers_release(w);
    *slot = saved;
    assert(ps2_triggers_init(w) == 0);
    stop(w, session);
}

/* 2F9F30 cases 5 to 7, and effects 5 and 16 of the triggers. */
static void check_told(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    ps2_scn_triggers_t *slot = &session->world->triggers, saved = *slot;
    ps2_scn_effect_t does[2] = {{.type = 5}, {.type = 16}};
    ps2_scn_trigger_t t = {.enabled = 1, .effect_count = 2, .effects = does};
    dc_live_glide_t glide = {0};
    float gold, x = 10.0f, y = 10.0f, last = 0.0f, fastest = 0.0f;
    int n = 0;
    ticks(w, 20);
    for(int k = 0; k < 2; ++k)
        for(size_t i = 0; i < sizeof does[k].param / sizeof does[k].param[0]; ++i)
            does[k].param[i] = -1;
    does[0].param[1] = 50; /* gold of the second player for the first */
    does[0].param[2] = 3;
    does[0].param[7] = 2;
    does[0].param[8] = does[1].param[7] = 1;
    does[1].param[14] = 30;
    does[1].param[15] = 40;
    ps2_triggers_release(w);
    slot->count = 1;
    slot->triggers = &t;
    slot->order = NULL;
    assert(ps2_triggers_init(w) == 0);
    w->players[2].resources[3] = 500.0f;
    gold = w->players[1].resources[3];
    for(int i = 0; i < 80 && w->has_pending_cam == 0; ++i)
        ticks(w, 1);
    assert(w->players[1].resources[3] == gold + 50.0f && told(w, 3009) == 1);
    assert(w->has_pending_cam == PS2_LIVE_CAM_GLIDES && w->pending_cam_x == 30.0f &&
           w->pending_cam_y == 40.0f);
    ps2_triggers_release(w);
    *slot = saved;
    assert(ps2_triggers_init(w) == 0);
    dc_live_play_glide_start(&glide, x, y, 30.0f, 40.0f);
    for(; dc_live_play_glide(&glide, 0.02f, &x, &y) == 1; ++n) {
        const float gone = hypotf(x - 10.0f, y - 10.0f);
        assert(n < 1000 && (gone >= last || x == 30.0f)); /* a little past it, then there */
        if(gone - last > fastest)
            fastest = gone - last;
        last = gone;
    }
    printf("the view gets there in %.2f s, up to %.2f tiles a step\n", (float)n * 0.02f, fastest);
    assert(x == 30.0f && y == 40.0f && n > 20 && fastest > 1.0f);
    ps2_live_world_set_player_status(w, 2, 2);
    assert(told(w, 3014) == 1 && told(w, 3013) == 0);
    ps2_live_world_set_player_status(w, 2, 2);
    ps2_live_world_resign(w, 2);
    assert(told(w, 3014) == 1 && told(w, 3013) == 0);
    ps2_live_world_set_player_status(w, 2, 0);
    ps2_live_world_resign(w, 2);
    assert(told(w, 3013) == 1);
    ps2_live_world_set_player_status(w, 1, 2);
    assert(told(w, 3014) == 1 && w->outcome == -1);
    stop(w, session);
}

/* An ally inside a tower keeps its own player's master when the tower improves. */
static void check_ally_inside(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(81, PS2_RULES_CURRENT, &session, NULL);
    ps2_object_t *tower, *archer, *guard;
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
    /* The player takes out only its own. */
    guard = add(w, 2, 4, at[0] - 3.0f, at[1], 2);
    assert(ps2_live_world_garrison_unit(w, guard, tower) == 1);
    for(int i = 0; i < 400 && guard->f1C == NULL; ++i)
        ticks(w, 1);
    assert(guard->f1C == tower && ps2_live_world_select(w, tower, 0) == 1);
    assert(ps2_live_world_unload_selected(w, at[0], at[1]) == 1);
    printf("ally: the archer is out at %.1f,%.1f, the other stays\n", archer->x, archer->y);
    assert(archer->f1C == NULL && archer->state == 2 && guard->f1C == tower);
    assert(ps2_live_world_unload_selected(w, at[0], at[1]) == 0 && guard->f1C == tower);
    stop(w, session);
}

static int foundations(const ps2_live_world_t *w, int id, float x, float y) {
    int n = 0;
    for(int16_t i = 0; i < w->players[1].objects.count; ++i) {
        const ps2_object_t *o = w->players[1].objects.items[i];
        n += o != NULL && o->master != NULL && o->master->id == id && o->state == 0 &&
             fabsf(o->x - x) < 0.1f && fabsf(o->y - y) < 0.1f;
    }
    return n;
}

/* A click on a spent farm or fish trap lays it again, if there is wood. */
static void check_again(int spent, int again, int worker) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    ps2_object_t *old, *unit;
    float at[2], to[2];
    ticks(w, 20);
    find_field(w, 14.0f, at, to);
    at[0] += 5.0f;
    for(int id = 0; id < w->effect_count; ++id) /* what lets the player build it */
        for(int k = 0; k < w->effect_cmd_counts[id]; ++k)
            if(w->effect_cmd_ptrs[id][k].opcode == 2 && w->effect_cmd_ptrs[id][k].unit == again)
                assert(ps2_live_world_apply_technology_effect(w, 1, (int16_t)id) == 1);
    old = add(w, 1, spent, at[0], at[1], 2);
    unit = add(w, 1, worker, at[0] - 4.0f, at[1], 2);
    ticks(w, 40);
    assert(ps2_live_world_select(w, unit, 0) == 1);
    w->players[1].resources[1] = 0.0f;
    assert(ps2_live_world_order(w, old, old->x, old->y) == 1);
    assert(message(w, 3002) == 1 && foundations(w, again, at[0], at[1]) == 0);
    w->players[1].resources[1] = 500.0f;
    assert(ps2_live_world_order(w, old, old->x, old->y) == 1);
    printf("again: %d gives %d for %.0f of wood\n", spent, again,
           500.0f - w->players[1].resources[1]);
    assert(foundations(w, again, at[0], at[1]) == 1 && w->players[1].resources[1] < 500.0f);
    stop(w, session);
}

/* The first place where the second player can put a barracks. */
static void find_site(ps2_live_world_t *w, float at[2]) {
    const int active = w->active_player;
    w->active_player = 2;
    for(int y = 8; y < w->map_copy.height - 8; ++y)
        for(int x = 8; x < w->map_copy.width - 8; ++x) {
            at[0] = (float)x + 0.5f;
            at[1] = (float)y + 0.5f;
            if(clear_area(w, at[0], at[1], 4) && ps2_live_world_site_clear(w, BARRACKS, at[0], at[1]) == 1) {
                w->active_player = active;
                return;
            }
        }
    assert(!"no site for a barracks in this map");
}

/* 2CD150: with 200 buildings nobody starts another, the computers neither. */
static void check_limit(int rules) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(77, rules, &session, NULL);
    float at[2];
    int16_t *houses = (int16_t *)&w->players[2].counts_a.by_class[3], before;
    int id;
    ticks(w, 20);
    find_site(w, at);
    for(int r = 0; r < 4; ++r)
        w->players[2].resources[r] = 5000.0f;
    before = *houses;
    *houses = 200;
    id = ps2_live_world_place_building_for(w, 2, BARRACKS, at[0], at[1]);
    assert((id > 0) == (rules < PS2_RULES_EVENTS));
    *houses = before;
    find_site(w, at);
    id = ps2_live_world_place_building_for(w, 2, BARRACKS, at[0], at[1]);
    assert(id > 0);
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
    check_told();
    check_limit(PS2_RULES_EVENTS - 1);
    check_limit(PS2_RULES_CURRENT);
    check_places(PS2_RULES_WALLS);
    check_places(PS2_RULES_CURRENT);
    check_ally_inside();
    check_again(0x165, 50, 83);
    ps2_los_tables_release(los_tables);
    fclose(archive);
    puts("live counts: flags, kills, razed buildings, queue without houses and notices OK");
    return 0;
}
