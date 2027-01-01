/* How every mission starts: the age of each player and what it forbids. */
#include <math.h>
#include "dc_live_play.h"
#include "ps2_triggers.h"
#include "ps2_live_test_game.h"

static ps2_live_world_t *mission(int campaign, int number, int rules,
                                 ps2_campaign_session_t **session,
                                 const ps2_live_save_info_t *loading) {
    static ps2_campaign_record_t record;
    ps2_campaign_info_t info;
    char error[256] = "";
    ps2_live_world_t *w;
    assert(ps2_func_188C20(&info, campaign) == 1);
    ps2_func_342820(&record);
    ps2_func_342900(&record, &info);
    if(number >= (int)info.count)
        return NULL;
    record.unlocked = info.count - 1;
    memset(record.status, 1, sizeof record.status);
    *session = ps2_campaign_session_load(&record, number, los_tables, error, sizeof error);
    assert(*session != NULL);
    (*session)->rules = rules;
    if(loading != NULL)
        ps2_func_119858(loading->start_random);
    w = ps2_live_world_create_consuming(*session, elf_path);
    assert(w != NULL);
    return w;
}

static void save_and_load(ps2_live_world_t **w, ps2_campaign_session_t **session, int c, int m) {
    ps2_live_save_info_t info;
    uint8_t *data, *again;
    size_t size, again_size;
    write_save(*w, &data, &size);
    stop(*w, *session);
    assert(ps2_live_save_check(data, size, &info) == 0);
    *w = mission(c, m, PS2_RULES_CURRENT, session, &info);
    if(ps2_live_save_load(*w, data, size) < 0) {
        fprintf(stderr, "load %d.%d: %s\n", c, m, ps2_live_save_last_error());
        assert(0);
    }
    write_save(*w, &again, &again_size);
    assert(again_size == size && memcmp(again, data, size) == 0);
    free(data);
    free(again);
}

static int in(const int32_t *list, int count, int id) {
    for(int i = 0; i < count; ++i)
        if(list[i] == id)
            return 1;
    return 0;
}

static int check_player(const ps2_live_world_t *w, int p) {
    const ps2_scenario_t *s = &w->session->world->scenario;
    const ps2_object_player_t *pl = &w->players[p];
    const int k = p - 1;
    int forbidden = 0;
    /* 4 is the Imperial Age with all its research: the clock shows 3. */
    const int age = s->f51E4[k] < 0 ? 0 : s->f51E4[k] > 3 ? 3 : s->f51E4[k];
    assert((int)pl->resources[6] == age);
    for(int i = 0; i < s->f5230[k]; ++i) {
        const int tech = s->f5270[k][i];
        if(tech >= 0 && tech < w->native_tech_count) {
            assert(w->native_tech_states[p][tech].status == -1);
            ++forbidden;
        }
    }
    for(int id = 0; id < (int)pl->master_count; ++id) {
        const ps2_object_master_t *m = pl->master[id];
        if(m != NULL && (in(s->f5A30[k], s->f59F0[k], id) || in(s->f4CD8[k], s->f61B0[k], id))) {
            assert(m->f43 == 1 && m->f42 == 0);
            ++forbidden;
        }
    }
    if(in(s->f4CD8[k], s->f61B0[k], 0x6D))
        assert(pl->resources[48] == 1.0f);
    return forbidden;
}

/* A mission opens beside something of the player's, not on black map. */
static void check_view(ps2_live_world_t *w, const ps2_campaign_session_t *session) {
    const ps2_object_list_t *mine = &w->players[1].objects;
    float x = -1.0f, y = -1.0f, best = 1e9f;
    assert(ps2_live_world_start_view(w, &session->world->scenario, &x, &y));
    for(int i = 0; i < mine->count; ++i) {
        const float d = hypotf(mine->items[i]->x - x, mine->items[i]->y - y);
        best = d < best ? d : best;
    }
    assert(best < 9.0f);
}

/* 1D988E0: every mission has hints and something to do, and both fit in the
 * parchment in the five languages; what is done leaves the list. */
static void check_objectives(ps2_live_world_t *w) {
    const ps2_scn_triggers_t *t = &w->session->world->triggers;
    int32_t *states = malloc((size_t)t->count * sizeof *states);
    char text[4096], first[4096];
    int count;
    assert(states != NULL);
    for(int language = 0; language < PS2_LANGUAGE_COUNT; ++language) {
        assert(ps2_ui_select_language("build/disc/LANG", language) == 0);
        for(int k = 0; k < 2; ++k) {
            if(k == 0)
                assert(ps2_triggers_objectives(w, text, sizeof text) > 0);
            else
                ps2_triggers_message(w, 1, text, sizeof text);
            assert(text[0] != '\0');
        }
    }
    assert(ps2_ui_select_language("build/disc/LANG", 0) == 0);
    count = ps2_triggers_objectives(w, first, sizeof first);
    { /* 1D988E0 puts each one above the one before: the highest order is read first */
        const ps2_scn_trigger_t *top = NULL;
        const char *title;
        for(int i = 0; i < t->count; ++i)
            if(t->triggers[i].f05 != 0 && w->trig_enabled[i] == PS2_TRIGGER_ACTIVE &&
               (top == NULL || t->triggers[i].f08 >= top->f08))
                top = &t->triggers[i];
        assert(top != NULL);
        title = top->f10 > 0 ? ps2_ui_string((unsigned)top->f10) : "";
        assert(strncmp(first, title[0] != '\0' ? title : top->description, 8) == 0);
        if(getenv("OBJECTIVES") != NULL)
            printf("----\n%s", first);
    }
    for(int i = 0; i < t->count; ++i) {
        states[i] = w->trig_enabled[i];
        if(t->triggers[i].f05 != 0 && states[i] == PS2_TRIGGER_ACTIVE)
            w->trig_enabled[i] = PS2_TRIGGER_COMPLETED;
    }
    assert(ps2_triggers_objectives(w, text, sizeof text) == count && text[0] == '\0');
    for(int i = 0; i < t->count; ++i)
        w->trig_enabled[i] = states[i];
    assert(ps2_triggers_objectives(w, text, sizeof text) == count && strcmp(text, first) == 0);
    free(states);
}

/* What a right click explains in the windows that have it. */
static void check_right_click(ps2_live_world_t *w, const char *data) {
    static const struct { int dialog, rows; } windows[] = {
        {DC_LIVE_DIALOG_GROUPING, 14}, {DC_LIVE_DIALOG_OPTIONS, 10},
        {DC_LIVE_DIALOG_DIPLOMACY, DC_LIVE_DIPLOMACY_ITEMS - 2}};
    static uint16_t plain[640 * 448], help[640 * 448];
    dc_live_menu_t menu;
    dc_options_t options;
    memset(&options, 0, sizeof options);
    dc_live_menu_open(&menu, w, &options);
    assert(menu.help_id == 0);
    for(int k = 0; k < 3; ++k) {
        int rows = 0;
        menu.dialog = windows[k].dialog;
        menu.help_id = 0;
        assert(dc_live_play_render_menu_host(w, data, 0.0f, 0.0f, plain, 640, 448, 640, &menu) == 0);
        for(int row = 0; row < 32; ++row) {
            menu.help_id = dc_live_menu_help(menu.dialog, row);
            if(menu.help_id == 0)
                continue;
            ++rows;
            for(int language = 0; language < PS2_LANGUAGE_COUNT; ++language) {
                assert(ps2_ui_select_language("build/disc/LANG", language) == 0);
                assert(ps2_ui_string(menu.help_id)[0] != '\0');
                assert((ps2_ui_text_lines(2, 300, ps2_ui_string(menu.help_id)) + 2) *
                       ps2_ui_font_height(2) + 20 <= 448);
            }
            assert(ps2_ui_select_language("build/disc/LANG", 0) == 0);
        }
        assert(rows == windows[k].rows && dc_live_menu_help(menu.dialog, -1) == 0);
        menu.help_id = dc_live_menu_help(menu.dialog, 0);
        menu.help_x = 300;
        menu.help_y = 260;
        assert(dc_live_play_render_menu_host(w, data, 0.0f, 0.0f, help, 640, 448, 640, &menu) == 0);
        assert(memcmp(plain, help, sizeof plain) != 0);
    }
    assert(dc_live_menu_help(DC_LIVE_DIALOG_MENU, 0) == 0);
}

/* The two tabs, and the hints that need the scroll bar. */
static void check_tabs(ps2_live_world_t *w, const char *data) {
    static uint16_t open[640 * 448], tab[640 * 448], down[640 * 448];
    dc_live_menu_t menu;
    dc_options_t options;
    memset(&options, 0, sizeof options);
    dc_live_menu_open(&menu, w, &options);
    menu.selected = 2; /* objectives */
    assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_CONTINUE);
    assert(menu.dialog == DC_LIVE_DIALOG_OBJECTIVES && menu.has_hints && menu.selected == 0);
    dc_live_menu_measure(&menu, w);
    assert(menu.text_max == 0 && dc_live_menu_hit(&menu, 580, 100) < 0);
    assert(dc_live_play_render_menu_host(w, data, 0.0f, 0.0f, open, 640, 448, 640, &menu) == 0);
    dc_live_menu_move(&menu, 0, -1);
    assert(menu.selected == 2 && dc_live_menu_hit(&menu, 250, 400) == 2);
    dc_live_menu_activate(&menu);
    dc_live_menu_measure(&menu, w);
    printf("the hints scroll %d lines\n", menu.text_max);
    assert(menu.hints == 1 && menu.text_max > 0 && dc_live_menu_hit(&menu, 580, 100) == 3);
    assert(dc_live_play_render_menu_host(w, data, 0.0f, 0.0f, tab, 640, 448, 640, &menu) == 0);
    for(int i = 0; i < 60; ++i)
        dc_live_menu_move(&menu, 0, 1);
    assert(menu.selected == 2 && menu.text_scroll == menu.text_max);
    assert(dc_live_play_render_menu_host(w, data, 0.0f, 0.0f, down, 640, 448, 640, &menu) == 0);
    assert(memcmp(open, tab, sizeof open) != 0 && memcmp(tab, down, sizeof tab) != 0);
    if(getenv("AOE2DC_TEXT_SHOTS") != NULL)
        for(int k = 0; k < 3; ++k) {
            char path[512];
            FILE *f;
            snprintf(path, sizeof path, "%s/objectives%d.ppm", getenv("AOE2DC_TEXT_SHOTS"), k);
            assert((f = fopen(path, "wb")) != NULL);
            fprintf(f, "P6\n640 448\n255\n");
            for(int i = 0; i < 640 * 448; ++i) {
                const unsigned p = (k == 0 ? open : k == 1 ? tab : down)[i];
                fputc((int)(p >> 11 << 3), f);
                fputc((int)((p >> 5 & 63) << 2), f);
                fputc((int)((p & 31) << 3), f);
            }
            fclose(f);
        }
    dc_live_menu_move(&menu, 1, 0);
    assert(menu.selected == 0);
    dc_live_menu_activate(&menu);
    assert(menu.dialog == DC_LIVE_DIALOG_MENU);
}

/* 2D6290: the last mission of Genghis takes out a stretch of bridge and puts two
 * broken pieces there, which only fit once it is gone. */
static void check_bridge(void) {
    enum { DESTROY = 13, LEFT = 739, RIGHT = 740 };
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = mission(2, 5, PS2_RULES_CURRENT, &session, NULL);
    ps2_scn_triggers_t *t = &session->world->triggers;
    int found = 0;
    assert(ps2_live_world_create_fits(w, 2, LEFT, 66.0f, 78.5f) == 0);
    for(int i = 0; i < t->count; ++i)
        t->triggers[i].enabled = i == DESTROY;
    t->triggers[DESTROY].condition_count = 0;
    ps2_triggers_release(w);
    assert(ps2_triggers_init(w) == 0);
    ticks(w, 40);
    for(int i = 0; i < w->players[2].objects.count; ++i) {
        const ps2_object_t *o = w->players[2].objects.items[i];
        if(o != NULL && o->master != NULL && o->state == 2 && o->y == 78.5f)
            found += (o->master->id == LEFT && o->x == 66.0f) ||
                     (o->master->id == RIGHT && o->x == 70.0f);
    }
    assert(found == 2);
    stop(w, session);
}

static int run_events(ps2_live_world_t *w, ps2_scn_trigger_t *triggers, int count, uint32_t ms) {
    const int fired = w->triggers_fired;
    w->session->world->triggers = (ps2_scn_triggers_t){.version = 1.6, .count = count,
                                                       .triggers = triggers};
    ps2_triggers_release(w);
    assert(ps2_triggers_init(w) == 0);
    for(uint32_t at = 0; at < ms; at += 50)
        assert(ps2_triggers_tick(w, 50) >= 0);
    return w->triggers_fired - fired;
}

static int32_t scenario_id(const ps2_live_world_t *w, const ps2_object_t *o) {
    for(int i = 0; i < w->scn_id_count; ++i)
        if(w->live_unit_ids[i] == o->id)
            return w->scn_unit_ids[i];
    return -1;
}

/* 303720, 302E00, 3014A0 and 302350: triggers look once a second, one that asks
 * about what is gone breaks, and an order whose last unit is gone is not given. */
static void check_events(int rules) {
    const int now = rules >= PS2_RULES_EVENTS;
    enum { MONK = 125, GONE = 999999, OTHER = 2 };
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = mission(0, 0, rules, &session, NULL);
    const ps2_scn_triggers_t original = session->world->triggers;
    ps2_scn_condition_t c = {.type = 1};
    ps2_scn_effect_t e[2] = {{.type = 10}, {.type = 9}};
    ps2_scn_trigger_t t = {.enabled = 1, .looping = 1};
    int32_t order[2] = {1, 0}, chosen[2];
    ps2_object_t *man = NULL;
    memset(c.param, -1, sizeof c.param);
    memset(e[0].param, -1, sizeof e[0].param);
    memset(e[1].param, -1, sizeof e[1].param);
    assert(run_events(w, &t, 1, 10050) == (now ? 10 : 41));
    /* a timer that starts again each time */
    t.condition_count = 1;
    t.conditions = &c;
    if(now) {
        c.type = 10;
        c.param[7] = 3;
        assert(run_events(w, &t, 1, 10050) == 3);
        c.type = 1;
        c.param[7] = -1;
    }
    c.param[2] = GONE;
    c.param[9] = c.param[10] = 0;
    c.param[11] = c.param[12] = 5;
    assert(run_events(w, &t, 1, 3000) == 0);
    assert(w->trig_enabled[0] == (now ? PS2_TRIGGER_ERROR : PS2_TRIGGER_ACTIVE));
    c.type = 6;
    assert(run_events(w, &t, 1, 1050) > 0);
    /* a monk is no soldier: 1EC7B0 asks master+74 */
    assert(ps2_live_world_spawn_unit(w, OTHER, MONK, 60.5f, 60.5f, 0.0f, 2) != NULL);
    memset(c.param, -1, sizeof c.param);
    c.type = 3;
    c.param[5] = OTHER;
    c.param[14] = 4;
    c.param[0] = 0;
    for(int i = 0; i < w->players[OTHER].objects.count; ++i)
        c.param[0] += w->players[OTHER].objects.items[i]->state == 2 &&
                      w->players[OTHER].objects.items[i]->master->f74 == 4;
    ++c.param[0];
    if(now)
        assert(run_events(w, &t, 1, 1050) == 0);
    /* the last one chosen decides */
    t.condition_count = 0;
    t.looping = 0;
    for(int i = 0; i < w->players[1].objects.count && man == NULL; ++i)
        if(w->players[1].objects.items[i]->master->type == 70 &&
           scenario_id(w, w->players[1].objects.items[i]) >= 0)
            man = w->players[1].objects.items[i];
    assert(man != NULL);
    e[0].type = 18;
    e[0].param[4] = 2;
    e[0].param[8] = 2;
    e[0].selected = chosen;
    chosen[0] = scenario_id(w, man);
    chosen[1] = GONE;
    t.effect_count = 1;
    t.effects = e;
    if(now) {
        assert(run_events(w, &t, 1, 1050) == 1 && man->owner == &w->players[1]);
        chosen[1] = chosen[0];
        chosen[0] = GONE;
    }
    assert(run_events(w, &t, 1, 1050) == 1 && man->owner == &w->players[2]);
    /* as they were made, not as the editor shows them */
    e[0] = (ps2_scn_effect_t){.type = 18, .selected = chosen};
    memset(e[0].param, -1, sizeof e[0].param);
    chosen[0] = chosen[1] = scenario_id(w, man);
    e[0].param[4] = 1;
    e[1] = e[0];
    e[0].param[8] = 3;
    e[1].param[8] = 1;
    t.effect_count = 2;
    t.effect_order = order;
    assert(run_events(w, &t, 1, 1050) == 1);
    assert(man->owner == &w->players[now ? 1 : 3]);
    session->world->triggers = original;
    stop(w, session);
}

int main(int argc, char **argv) {
    FILE *archive = open_game(argc, argv);
    check_bridge();
    check_events(PS2_RULES_CURRENT);
    check_events(PS2_RULES_NUMBERS);
    ps2_campaign_session_t *session;
    ps2_live_world_t *w;
    int missions = 0, forbidden = 0, aged = 0;
    for(int c = 0; c < 5; ++c)
        for(int m = 0; (w = mission(c, m, PS2_RULES_CURRENT, &session, NULL)) != NULL; ++m) {
            for(int p = 1; p < (int)w->registry.player_count; ++p) {
                forbidden += check_player(w, p);
                aged += w->players[p].resources[6] > 0.0f;
            }
            assert(session->world->scenario.timeline == NULL || /* so 2D5000 has nothing to do */
                   session->world->scenario.timeline->first == NULL);
            check_view(w, session);
            check_objectives(w);
            if(c == 0 && m == 1)
                check_tabs(w, argv[1]);
            if(c == 0 && m == 1)
                check_right_click(w, argv[1]);
            save_and_load(&w, &session, c, m); /* and it stays so in a save */
            ticks(w, 20);
            for(int p = 1; p < (int)w->registry.player_count; ++p)
                (void)check_player(w, p);
            stop(w, session);
            ++missions;
        }
    for(int m = 2; m < 4; ++m) { /* 489AD0 */
        w = mission(4, m, PS2_RULES_CURRENT, &session, NULL);
        for(int p = 1; p < (int)w->registry.player_count; ++p)
            assert((w->players[p].master[109]->f01 == 0) == (m < 3) &&
                   (w->players[p].master[79]->f01 == 0) == (m < 3));
        stop(w, session);
    }
    printf("%d missions, %d players past the first age, %d things forbidden\n", missions, aged,
           forbidden);
    assert(missions == 31 && aged > 60 && forbidden > 20);
    w = mission(0, 0, PS2_RULES_COUNTS, &session, NULL); /* a game saved before this */
    assert(w->players[1].resources[6] == 0.0f);
    stop(w, session);
    ps2_los_tables_release(los_tables);
    fclose(archive);
    puts("live mission tests passed");
    return 0;
}
