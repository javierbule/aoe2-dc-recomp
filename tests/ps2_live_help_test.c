/* What the game says while playing: what a click would do, the long help, the
 * statistics, the review of messages, and the marks on the ground. */
#include "ps2_live_test_game.h"
#include "dc_live_help.h"
#include "dc_live_play.h"
#include "ps2_triggers.h"

enum { BARRACKS = 12, LUMBER_CAMP = 0x232, TC = 109, PAD = 200, TREE = 0xF, GOLD = 0x20, STONE = 8,
       FORAGE = 7, SHEEP = 58 };

static ps2_object_t *add(ps2_live_world_t *w, int player, int id, float x, float y, int state) {
    ps2_object_t *o = ps2_live_world_spawn_unit(w, player, (int16_t)id, x, y, 0.0f, (uint8_t)state);
    assert(o != NULL);
    return o;
}

static ps2_object_t *wild(ps2_live_world_t *w, int class) {
    for(int i = 0; i < w->registry.capacity; ++i) {
        ps2_object_t *o = w->registry.objects[i];
        if(o != NULL && o->master != NULL && o->owner == &w->players[0] && o->state <= 2 &&
           o->master->unit_class == class)
            return o;
    }
    return NULL;
}

static void expect(ps2_live_world_t *w, const ps2_object_t *target, int mode, int cursor, int text) {
    ps2_live_hover_t h;
    assert(ps2_live_help_hover(w, target, mode, &h) == 0);
    if(h.cursor != cursor || h.text != (unsigned)text) {
        fprintf(stderr, "class %d master %d: cursor %d text %u, not %d and %d\n",
                target != NULL ? target->master->unit_class : -1,
                target != NULL ? target->master->id : -1, h.cursor, h.text, cursor, text);
        assert(0);
    }
    assert(text == 0 || ps2_ui_string((unsigned)text)[0] != '\0');
}

static void check_pointer(ps2_live_world_t *w, const float at[2], const float to[2]) {
    ps2_object_t *man = add(w, 1, VILLAGER, at[0], at[1], 2);
    ps2_object_t *militia = add(w, 1, MILITIA, at[0] + 1, at[1], 2);
    ps2_object_t *monk = add(w, 1, MONK, at[0] + 2, at[1], 2);
    ps2_object_t *house = add(w, 1, HOUSE, at[0], at[1] + 3, 2);
    ps2_object_t *site = add(w, 1, HOUSE, at[0] + 3, at[1] + 3, 0);
    ps2_object_t *camp = add(w, 1, LUMBER_CAMP, at[0], at[1] - 3, 2);
    ps2_object_t *foe = add(w, 2, MILITIA, to[0], to[1], 2);
    ps2_object_t *foe_house = add(w, 2, HOUSE, to[0], to[1] + 3, 2);
    ps2_object_t *ram = add(w, 1, RAM, at[0] + 4, at[1], 2);
    ps2_object_t *tree = wild(w, TREE), *gold = add(w, 0, 66, at[0] + 6, at[1], 2);
    ps2_object_t *stone = add(w, 0, 102, at[0] + 7, at[1], 2);
    ps2_object_t *berries = add(w, 0, 59, at[0] + 8, at[1], 2), *sheep = wild(w, SHEEP);
    float faith;
    assert(tree != NULL && gold->master->unit_class == GOLD && stone->master->unit_class == STONE &&
           berries->master->unit_class == FORAGE);
    war(w);

    /* Nobody selected: who could do something with it. */
    ps2_live_world_clear_selection(w);
    expect(w, NULL, 0, 0, 0);
    expect(w, man, 0, 0, 3800);
    expect(w, militia, 0, 0, 3803);
    expect(w, house, 0, 0, 3801);
    expect(w, tree, 0, 0, 3822);
    expect(w, gold, 0, 0, 3825);
    expect(w, foe, 0, 0, 0);

    choose(w, &man, 1);
    man->carried_amount = 0.0f;
    expect(w, tree, 0, 3, 3708 + PAD);
    expect(w, gold, 0, 3, 3712 + PAD);
    expect(w, stone, 0, 3, 3711 + PAD);
    expect(w, berries, 0, 3, 3709 + PAD);
    if(sheep != NULL)
        expect(w, sheep, 0, 3, 3729 + PAD);
    expect(w, site, 0, 3, 3755 + PAD);
    expect(w, house, 0, 0, 3801);
    house->hitpoints -= 10.0f;
    expect(w, house, 0, 3, 3705 + PAD);
    ram->hitpoints -= 10.0f;
    expect(w, ram, 0, 3, 3733 + PAD);
    ram->hitpoints += 10.0f;
    expect(w, foe, 0, 4, 3701 + PAD);
    man->carried_amount = 5.0f;
    man->carried_resource = 1;
    expect(w, camp, 0, 3, 3723 + PAD);

    choose(w, &militia, 1);
    expect(w, foe, 0, 4, 3701 + PAD);
    expect(w, foe_house, 0, 4, 3702 + PAD);
    expect(w, tree, 0, 0, 3822); /* it cannot: say who could */
    expect(w, foe, PS2_LIVE_POINTER_PATROL, 0x12, 3721 + PAD);
    expect(w, NULL, PS2_LIVE_POINTER_SIGNAL, 10, 3717 + PAD);
    expect(w, NULL, PS2_LIVE_POINTER_UNLOAD, 0xF, 3715 + PAD);

    choose(w, &monk, 1);
    faith = monk->carried_amount;
    monk->carried_amount = 100.0f;
    expect(w, foe, 0, 5, 3751 + PAD);
    expect(w, foe, PS2_LIVE_POINTER_HEAL, 0, 0);
    monk->carried_amount = 20.0f;
    expect(w, foe, 0, 0, 0);
    expect(w, militia, 0, 0, 3803);
    militia->hitpoints -= 5.0f;
    expect(w, militia, 0, 5, 3700 + PAD);
    monk->hitpoints -= 5.0f;
    expect(w, monk, 0, 0, 3806); /* the only one cannot heal itself */
    monk->carried_amount = faith;
    ps2_live_world_clear_selection(w);
}

static void check_texts(ps2_live_world_t *w) {
    const ps2_object_master_t *m = w->players[1].master[ARCHER];
    ps2_live_cmd_t c = {.kind = PS2_LIVE_CMD_TRAIN, .master_id = ARCHER, .wood = 25, .gold = 45};
    char text[1536], want[256];
    ps2_live_help_command(w, &c, 0, text, sizeof text);
    snprintf(want, sizeof want, "%s (%s: 25  %s: 45)", ps2_ui_string((unsigned)m->f06),
             ps2_ui_string(4302), ps2_ui_string(4304));
    assert(strcmp(text, want) == 0);
    ps2_live_help_command(w, &c, 1, text, sizeof text);
    snprintf(want, sizeof want, "%s25 %s, 45 %s", ps2_ui_string(20200), ps2_ui_string(4302),
             ps2_ui_string(4304));
    assert(strstr(text, want) != NULL && strchr(text, '<') == NULL);
    snprintf(want, sizeof want, "%s%d", ps2_ui_string(20201), m->hitpoints);
    assert(strstr(text, want) != NULL);
    ps2_live_help_expand(w, "a <what> b < c", m, &c, text, sizeof text);
    assert(strcmp(text, "a  b < c") == 0);
    ps2_live_help_expand(w, "<cost><hp><attack>", m, &c, text, 12); /* never past its end */
    assert(strlen(text) == 11);
    for(int kind = PS2_LIVE_CMD_GARRISON; kind <= PS2_LIVE_CMD_REPAIR; ++kind) {
        c = (ps2_live_cmd_t){.kind = kind, .master_id = kind == PS2_LIVE_CMD_FORMATION ? 2 : 0,
                             .gold = 70};
        snprintf(c.label, sizeof c.label, "x");
        ps2_live_help_command(w, &c, 0, text, sizeof text);
        assert(strcmp(text, kind == PS2_LIVE_CMD_TREASON ? ps2_ui_string(40112) : "x") == 0);
        ps2_live_help_command(w, &c, 1, text, sizeof text);
        assert(text[0] != '\0' && strchr(text, '%') == NULL);
    }
}

static ps2_object_t *pressed(ps2_live_world_t *w, const ps2_object_t *view, int x, int y, int how,
                             const ps2_object_t *previous) {
    const char *data = "build/disc/ALL_DATA.BIN";
    ps2_object_t *found = NULL;
    const int result =
        how == 0   ? dc_live_play_pick_object_host(w, data, view->x, view->y, x, y, &found)
        : how == 1 ? dc_live_play_pick_unit_host(w, data, view->x, view->y, x, y, previous,
                                                 &found)
                   : dc_live_play_pick_order_host(w, data, view->x, view->y, x, y, &found);
    assert(result == (found != NULL));
    return found;
}

/* The leftmost pixel of what stands in the middle, on some row of it. */
static void left_edge(ps2_live_world_t *w, const ps2_object_t *o, int *x, int *y) {
    for(*y = 60; *y < 300; *y += 6)
        for(*x = 220; *x < 420; *x += 6)
            if(pressed(w, o, *x, *y, 0, NULL) == o) {
                while(pressed(w, o, *x - 1, *y, 0, NULL) == o)
                    --*x;
                return;
            }
    assert(!"not on the screen");
}

/* 322910, 32D400 and 32DA90: near is enough, and the same place gives way. */
static void check_press(ps2_live_world_t *w, const float at[2], const float to[2]) {
    ps2_object_t *man = add(w, 1, MILITIA, to[0], to[1] - 6, 2), *under, *gold, *foe, *villager;
    int x, y;
    ticks(w, 2);
    left_edge(w, man, &x, &y);
    assert(pressed(w, man, x - 8, y, 0, NULL) == NULL && pressed(w, man, x - 8, y, 1, NULL) == man);
    assert(pressed(w, man, x - 60, y, 1, NULL) == NULL);

    under = add(w, 1, MILITIA, man->x + 0.1f, man->y - 0.1f, 2);
    {
        ps2_object_t *first = pressed(w, man, x + 4, y, 1, NULL);
        ps2_object_t *next = pressed(w, man, x + 4, y, 1, first);
        assert((first == man && next == under) || (first == under && next == man));
        assert(pressed(w, man, x + 4, y, 1, next) == first);
    }
    /* The selection decides: a villager the gold, a soldier the enemy. */
    villager = add(w, 1, VILLAGER, at[0], at[1], 2);
    foe = add(w, 2, MILITIA, to[0] - 4.2f, to[1] - 1.8f, 2);
    ticks(w, 2);
    gold = add(w, 0, 66, to[0] - 5, to[1] - 1, 2);
    left_edge(w, gold, &x, &y);
    printf("press: gold is of kind %d, a house of kind %d\n", gold->master->f75,
           w->players[1].master[HOUSE]->f75);
    choose(w, &villager, 1);
    assert(pressed(w, gold, x - 8, y, 0, NULL) == NULL && pressed(w, gold, x - 8, y, 2, NULL) == gold);
    choose(w, &man, 1);
    assert(pressed(w, foe, 320, 170, 2, NULL) == foe);
    assert(pressed(w, gold, x - 8, y, 2, NULL) != gold);
    ps2_live_world_clear_selection(w);
}

/* 2FFAE0: the computer is somebody of its civilization, in every language. */
static void check_names(ps2_live_world_t *w, const ps2_campaign_session_t *session) {
    const int civ = session->world->scenario.f1970[1];
    char name[64], player[64];
    unsigned found;
    for(int language = 0; language < PS2_LANGUAGE_COUNT; ++language) {
        assert(ps2_ui_select_language("build/disc/LANG", language) == 0);
        ps2_live_world_player_name(w, 2, name, sizeof name);
        snprintf(player, sizeof player, ps2_ui_string(9652), 2);
        assert(name[0] != '\0' && strcmp(name, player) != 0);
        for(found = 0; found < 20 &&
                       strcmp(name, ps2_ui_string(4401u + (unsigned)(civ - 1) * 20u + found)) != 0;)
            ++found;
        assert(found < 19);
        printf("computer: %s\n", name);
    }
    assert(ps2_ui_select_language("build/disc/LANG", 0) == 0);
}

static int stat(const ps2_live_stat_t *rows, int count, unsigned text) {
    for(int i = 0; i < count; ++i) {
        int value;
        if(sscanf(rows[i].text, ps2_ui_string(text), &value) == 1)
            return value;
    }
    return 0;
}

static void check_stats(ps2_live_world_t *w, const float at[2]) {
    ps2_live_stat_t rows[PS2_LIVE_STAT_ROWS];
    int count = ps2_live_help_stats(w, PS2_LIVE_STATS_COMBAT, rows);
    const int before = stat(rows, count, 20515), archers = stat(rows, count, 20516);
    add(w, 1, MILITIA, at[0], at[1] + 1, 2);
    add(w, 1, ARCHER, at[0] + 1, at[1] + 1, 2);
    count = ps2_live_help_stats(w, PS2_LIVE_STATS_COMBAT, rows);
    assert(stat(rows, count, 20515) == before + 1 && stat(rows, count, 20516) == archers + 1 &&
           rows[0].player == 1);
    count = ps2_live_help_stats(w, PS2_LIVE_STATS_ECONOMY, rows);
    {
        const int idle = stat(rows, count, 20512), miners = stat(rows, count, 20505);
        add(w, 1, VILLAGER, at[0], at[1] + 2, 2);
        add(w, 1, 0x7C, at[0] + 1, at[1] + 2, 2);
        count = ps2_live_help_stats(w, PS2_LIVE_STATS_ECONOMY, rows);
        assert(stat(rows, count, 20512) + stat(rows, count, 20505) == idle + miners + 2 &&
               rows[0].player == -1);
    }
    for(int i = 1; i <= 2; ++i)
        w->scores[i].total = i * 1000;
    count = ps2_live_help_stats(w, PS2_LIVE_STATS_SCORES, rows);
    assert(count == 2 && rows[0].player == 1 && rows[1].player == 2 &&
           strcmp(rows[1].text, "2000/2000") == 0);
    w->players[2].counts_a.by_id[276] = 1; /* it has a wonder */
    count = ps2_live_help_stats(w, PS2_LIVE_STATS_SCORES, rows);
    assert(strncmp(rows[1].text, ps2_ui_string(3106), strlen(ps2_ui_string(3106))) == 0);
    w->players[2].counts_a.by_id[276] = 0;
    w->players[2].fBA6 = 2;
    count = ps2_live_help_stats(w, PS2_LIVE_STATS_SCORES, rows);
    assert(count == 1 && rows[0].player == 1);
    w->players[2].fBA6 = 0;
}

static void check_review(ps2_live_world_t *w) {
    int first;
    while(w->message_count < 10)
        assert(ps2_live_world_record_message(w, "x") == 0);
    first = (int)w->message_count;
    assert(ps2_live_help_review(w, -1, 1) == -1 && ps2_live_help_review(w, -1, -1) == first - 4);
    assert(ps2_live_help_review(w, 3, -1) == 0 && ps2_live_help_review(w, 0, 1) == 4);
    assert(ps2_live_help_review(w, first - 4, 1) == -1);
}

static void check_wait(void) {
    dc_live_help_t h = {0};
    dc_live_help_item_t a = {.key = 1, .brief = 42000}, b = {.key = 2, .brief = 42201};
    dc_live_help_update(&h, &a, 100, 100, 0, 1000);
    dc_live_help_update(&h, &a, 130, 100, 0, 1100); /* it moved: again */
    dc_live_help_update(&h, &a, 130, 100, 0, 1200);
    assert(!h.shown);
    dc_live_help_update(&h, &a, 131, 100, 0, 1225);
    assert(h.shown);
    dc_live_help_update(&h, &b, 200, 100, 0, 1300);
    assert(h.shown && h.item.key == 2);
    dc_live_help_update(&h, NULL, 300, 100, 0, 1400);
    assert(!h.shown);
    dc_live_help_update(&h, &a, 100, 100, 0, 1500);
    assert(h.shown);
    dc_live_help_update(&h, NULL, 300, 100, 0, 1600);
    dc_live_help_update(&h, &a, 100, 100, 0, 1800);
    assert(!h.shown);
    dc_live_help_update(&h, &a, 100, 100, 1, 1816); /* asking for it does not wait */
    assert(h.shown && h.held);
}

static int mark_clock(void *context, int32_t *timestamp);

/* 31A160: an outline blinks a quarter of a second on and a quarter off for a
 * second and a half, one per mask, and an order to the ground puts it out. */
static void check_blink(ps2_live_world_t *w, ps2_object_t *a, ps2_object_t *b) {
    const uint32_t start = w->panel_time_ms;
    const uint8_t f36 = a->f36;
    w->effect_emission_view.clock = mark_clock;
    assert(a->id != b->id);
    ps2_live_world_blink(w, NULL, 2);
    assert(ps2_live_world_blink_flags(w, a->id) == 0);
    ps2_live_world_blink(w, a, 2);
    for (uint32_t t = 0; t <= 2000; t += 50) {
        w->panel_time_ms = start + t;
        assert(ps2_live_world_blink_flags(w, a->id) ==
               (t <= 1500 && t / 256 % 2 == 0 ? 2 : 0));
        assert(ps2_live_world_blink_flags(w, b->id) == 0);
    }
    ps2_live_world_blink(w, a, 2);
    assert(w->update_view.flare_31A160(w, a->id, 1500, 2, 4) == 1);
    assert(ps2_live_world_blink_flags(w, a->id) == 6);
    ps2_live_world_blink(w, b, 2);
    assert(ps2_live_world_blink_flags(w, a->id) == 4 &&
           ps2_live_world_blink_flags(w, b->id) == 2);
    assert(ps2_live_world_emit_command_marker(w, 0xB91, 0, -1, a->x, a->y, 1) == 1);
    assert(ps2_live_world_blink_flags(w, b->id) == 0 && a->f36 == f36);
    assert(ps2_live_world_clear_command_markers(w) == 1);
    w->panel_time_ms = start + 5000;
}

/* The flag of the gather point follows the selection and changes nothing. */
static void check_flag(ps2_live_world_t *w, const float at[2], const float to[2]) {
    ps2_object_t *barracks = add(w, 1, BARRACKS, at[0], at[1] + 5, 2);
    ps2_object_t *other = add(w, 1, HOUSE, at[0] + 5, at[1] + 5, 2);
    uint8_t *before, *after;
    size_t size, again;
    uint32_t dice;
    choose(w, &barracks, 1);
    assert(ps2_live_world_update_gather_flag(w) == 1 && w->gather_flag == NULL);
    assert(ps2_live_world_order(w, NULL, to[0], to[1]) > 0 && barracks->f15B != 0);
    write_save(w, &before, &size);
    dice = ps2_random_get_state();
    assert(ps2_live_world_update_gather_flag(w) == 1 && w->gather_flag != NULL);
    assert((w->gather_flag->flags & 0x10u) == 0 && w->gather_flag->graphic->id == 0xB92 &&
           w->gather_flag->x == barracks->f15C && w->gather_flag->y == barracks->f160);
    assert(ps2_random_get_state() == dice);
    write_save(w, &after, &again);
    assert(size == again && memcmp(before, after, size) == 0);
    free(before);
    free(after);
    assert(ps2_live_world_order(w, NULL, at[0], at[1]) > 0);
    assert(ps2_live_world_update_gather_flag(w) == 1 && w->gather_flag->x == barracks->f15C);
    check_blink(w, barracks, other);
    choose(w, &other, 1);
    assert(ps2_live_world_update_gather_flag(w) == 1 && (w->gather_flag->flags & 0x10u) != 0);
    ps2_live_world_clear_selection(w);
    ticks(w, 200);
    assert((w->gather_flag->flags & 4u) != 0);
}

/* The clock of the marks: the game takes that of the console. */
static int mark_clock(void *context, int32_t *timestamp) {
    (void)context;
    *timestamp = 1000;
    return 1;
}

/* 32E6B0: one mark of an order at a time, and a game with one is saved. */
static void check_mark(ps2_live_world_t **w, ps2_campaign_session_t **session, const float to[2]) {
    (*w)->effect_emission_view.clock = mark_clock;
    for(int i = 0; i < 2; ++i) /* the second takes the place of the first */
        assert(ps2_live_world_emit_command_marker(*w, 0xB91, 0, -1, to[0] + (float)i, to[1], 1) == 1 &&
               (*w)->command_marker_write == 1);
    reload(w, session, 77);
    assert((*w)->command_markers[0] == NULL); /* it is only for the eyes: not saved */
}

static int said(const ps2_live_world_t *w, unsigned id) {
    int n = 0;
    for(unsigned i = 0; i < w->message_count; ++i)
        n += strcmp(ps2_live_world_message(w, i), ps2_ui_string(id)) == 0;
    return n;
}

/* 302E00: announced once until they are read, also in a saved game. */
static void check_objectives(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    ps2_scn_triggers_t *slot = &session->world->triggers, saved = *slot;
    ps2_scn_effect_t wake[2] = {{.type = 8}, {.type = 8}};
    ps2_scn_condition_t later = {.type = 10};
    ps2_scn_trigger_t t[4] = {{.enabled = 1, .effect_count = 1, .effects = &wake[0]},
                              {.enabled = 0, .f05 = 1},
                              {.enabled = 1, .effect_count = 1, .effects = &wake[1],
                               .condition_count = 1, .conditions = &later},
                              {.enabled = 0, .f05 = 1}};
    ps2_live_save_info_t info = {.campaign = -1, .rms = {.rules = PS2_RULES_CURRENT}};
    uint8_t *unread, *read;
    size_t unread_size, read_size;
    for(int k = 0; k < 2; ++k)
        for(size_t i = 0; i < sizeof wake[0].param / sizeof wake[0].param[0]; ++i)
            wake[k].param[i] = -1;
    for(size_t i = 0; i < sizeof later.param / sizeof later.param[0]; ++i)
        later.param[i] = -1;
    wake[0].param[13] = 1;
    wake[1].param[13] = 3;
    ticks(w, 20);
    ps2_triggers_release(w);
    slot->count = 4;
    slot->triggers = t;
    slot->order = NULL;
    assert(ps2_triggers_init(w) == 0);
    w->trig_enabled[2] = 0;
    assert(w->objectives_changed == 0 && !ps2_triggers_objective_touched(w));
    ticks(w, 80);
    assert(said(w, 3098) == 1 && w->objectives_changed == 1);
    assert(ps2_live_save_write(w, &info, &unread, &unread_size) >= 0);
    w->objectives_changed = 0; /* the player opens Objectives */
    assert(ps2_live_save_write(w, &info, &read, &read_size) >= 0);
    assert(read_size <= unread_size + 2 &&
           (read_size != unread_size || memcmp(read, unread, read_size) != 0));
    for(int k = 0; k < 2; ++k) { /* and each comes back as it was */
        ps2_campaign_session_t *other;
        ps2_live_world_t *v = start(77, PS2_RULES_CURRENT, &other, NULL);
        ps2_scn_triggers_t *there = &other->world->triggers, kept = *there;
        ps2_triggers_release(v);
        *there = *slot;
        assert(ps2_triggers_init(v) == 0);
        if(ps2_live_save_load(v, k ? read : unread, k ? read_size : unread_size) < 0) {
            fprintf(stderr, "load: %s\n", ps2_live_save_last_error());
            assert(0);
        }
        assert(v->objectives_changed == !k && ps2_triggers_objective_touched(v));
        ps2_triggers_release(v);
        *there = kept;
        assert(ps2_triggers_init(v) == 0);
        stop(v, other);
    }
    free(unread);
    free(read);
    t[2].condition_count = 0; /* now the other one */
    w->trig_enabled[2] = 1;
    ticks(w, 80);
    assert(said(w, 3098) == 2 && w->objectives_changed == 1);
    ps2_triggers_release(w);
    *slot = saved;
    assert(ps2_triggers_init(w) == 0);
    stop(w, session);
}

int main(int argc, char **argv) {
    FILE *archive = open_game(argc, argv);
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    float at[2], to[2];
    ticks(w, 20);
    find_field(w, 12.0f, at, to);
    check_wait();
    check_names(w, session);
    check_pointer(w, at, to);
    for(int language = 0; language < PS2_LANGUAGE_COUNT; ++language) {
        assert(ps2_ui_select_language("build/disc/LANG", language) == 0);
        check_texts(w);
    }
    assert(ps2_ui_select_language("build/disc/LANG", 0) == 0);
    check_press(w, at, to);
    check_stats(w, at);
    check_review(w);
    check_flag(w, at, to);
    reload(&w, &session, 77);
    assert(w->gather_flag == NULL);
    check_mark(&w, &session, to);
    stop(w, session);
    check_objectives();
    ps2_los_tables_release(los_tables);
    fclose(archive);
    puts("live help: pointer, presses, texts, statistics, messages, flag and objectives OK");
    return 0;
}
