/* The keyboard in a running game: what every hotkey of the original does. */
#include "ps2_live_test_game.h"
#include "dc_live_keys.h"

enum { CTRL = PS2_KEY_CTRL, ALT = PS2_KEY_ALT, SHIFT = PS2_KEY_SHIFT };
enum { TOWN = 109, BARRACKS = 12, CASTLE = 82, WOMAN = 293, ARCHERY = 87, TRANSPORT = 545 };

static ps2_live_world_t *w;
static ps2_campaign_session_t *session;
static dc_live_keys_t keys;
static ps2_hotkeys_t table;
static dc_live_commands_t commands;
static int16_t target;
static int32_t idle[2];
static int wide, locked;
static uint32_t now = 5000;
static uint8_t tried[PS2_HOTKEY_COUNT];

static int press(int key, int mods) {
    const dc_live_keys_view_t view = {w, &table, &commands, &target, idle, wide, locked};
    const ps2_key_event_t down = {.key = (uint8_t)key, .mods = (uint8_t)mods, .down = 1},
                          up = {.key = (uint8_t)key, .mods = (uint8_t)mods};
    const int rc = dc_live_keys_press(&keys, &view, &down, now);
    assert(dc_live_keys_press(&keys, &view, &up, now) == DC_LIVE_KEY_NONE);
    assert(rc >= 0);
    now += 100;
    return rc;
}

/* The key that an item has now. */
static int item(int group, int number) {
    const int i = ps2_hotkey_index(group, number);
    assert(i >= 0);
    tried[i] = 1;
    return press(table.key[i], table.mods[i]);
}

static ps2_object_t *add(int id, float x, float y) {
    ps2_object_t *o = ps2_live_world_spawn_unit(w, 1, (int16_t)id, x, y, 0.0f, 2);
    assert(o != NULL);
    return o;
}

static void nothing(void) {
    ps2_live_world_clear_selection(w);
    memset(&commands, 0, sizeof commands);
    target = -1;
}

static void only(ps2_object_t *o) {
    nothing();
    choose(w, &o, 1);
}

static int is_selected(const ps2_object_t *o) {
    for(int i = 0; i < w->selected_count; ++i)
        if(w->selected_ids[i] == o->id)
            return 1;
    return 0;
}

static float site[2];

static void check_game_keys(void) {
    static const struct { int item, wanted; } asks[] = {
        {0x17, DC_LIVE_KEY_LAST_EVENT}, {0x18, DC_LIVE_KEY_PANEL}, {0x1C, DC_LIVE_KEY_OLDER},
        {0x1D, DC_LIVE_KEY_NEWER}, {0x1E, DC_LIVE_KEY_STATS}, {0x2E, DC_LIVE_KEY_MAP_COMBAT},
        {0x2F, DC_LIVE_KEY_MAP_ECONOMY}, {0x30, DC_LIVE_KEY_MAP_NORMAL},
        {0x33, DC_LIVE_KEY_DIPLOMACY}, {0x35, DC_LIVE_KEY_OBJECTIVES},
        {0x36, DC_LIVE_KEY_MESSAGES}};
    static const struct { int item, master; } places[] = {
        {0x1A, 109}, {0x1B, 84}, {0x1F, 12}, {0x20, 87}, {0x21, 101}, {0x22, 49}, {0x23, 45},
        {0x24, 104}, {0x25, 103}, {0x26, 68}, {0x27, 209}, {0x2B, 82}, {0x2C, 584}, {0x2D, 562}};
    nothing();
    for(size_t i = 0; i < sizeof asks / sizeof asks[0]; ++i)
        assert(item(PS2_HOTKEY_GAME, asks[i].item) == asks[i].wanted);
    /* Once a second. */
    now += 1000;
    assert(item(PS2_HOTKEY_GAME, 0x14) == DC_LIVE_KEY_FASTER);
    assert(item(PS2_HOTKEY_GAME, 0x15) == DC_LIVE_KEY_DONE);
    now += 1000;
    assert(item(PS2_HOTKEY_GAME, 0x15) == DC_LIVE_KEY_SLOWER);
    now += 1000;
    locked = 1;
    assert(item(PS2_HOTKEY_GAME, 0x15) == DC_LIVE_KEY_DONE);
    locked = 0;
    assert(item(PS2_HOTKEY_GAME, 0x37) == DC_LIVE_KEY_PAUSE);
    assert(item(PS2_HOTKEY_GAME, 0x37) == DC_LIVE_KEY_DONE);
    now += 1000;
    assert(item(PS2_HOTKEY_GAME, 0x37) == DC_LIVE_KEY_PAUSE);
    assert(item(PS2_HOTKEY_GAME, 0x2A) == DC_LIVE_KEY_DONE && target == DC_LIVE_TARGET_SIGNAL);
    assert(press(0x1B, 0) == DC_LIVE_KEY_DONE && target == -1);
    for(size_t i = 0; i < sizeof places / sizeof places[0]; ++i) {
        ps2_object_t *o = NULL;
        for(int k = 0; o == NULL && k < w->players[1].objects.count; ++k)
            if(w->players[1].objects.items[k]->master->id == places[i].master)
                o = w->players[1].objects.items[k];
        if(o == NULL && places[i].master != 45) /* a dock does not go on land */
            o = add(places[i].master, site[0] + 3.0f + (float)(i % 3) * 6.0f,
                    site[1] + (float)(i / 3) * 6.0f);
        nothing();
        w->has_pending_cam = 0;
        assert(item(PS2_HOTKEY_GAME, places[i].item) == DC_LIVE_KEY_DONE);
        assert(w->selected_count == (o != NULL) && w->has_pending_cam == (o != NULL));
        if(o != NULL)
            assert(ps2_func_332E60(&w->registry, w->selected_ids[0])->master->id ==
                   places[i].master);
    }
    w->has_pending_cam = 0;
    assert(item(PS2_HOTKEY_GAME, 0x19) == DC_LIVE_KEY_DONE && w->has_pending_cam);
    /* Idle ones, or a complaint. */
    idle[0] = idle[1] = -1;
    nothing();
    assert(item(PS2_HOTKEY_GAME, 0x16) == DC_LIVE_KEY_DONE && w->selected_count == 1 &&
           ps2_func_332E60(&w->registry, w->selected_ids[0])->master->f77 == 3);
    nothing();
    assert(item(PS2_HOTKEY_GAME, 0x29) == DC_LIVE_KEY_DONE && w->selected_count == 1 &&
           ps2_func_332E60(&w->registry, w->selected_ids[0])->master->f77 != 3);
    /* The letters of a cheat, and keys of nobody. */
    assert(press('H', CTRL | ALT | SHIFT) == DC_LIVE_KEY_NONE);
    assert(press('0', CTRL | ALT | SHIFT) == DC_LIVE_KEY_NONE && press(0x7B, 0) == 0);
}

static void check_groups(void) {
    ps2_object_t *a = add(MILITIA, site[0], site[1] - 1.0f), *b = add(MILITIA, site[0] + 1.0f, site[1] - 1.0f),
                 *c = add(ARCHER, site[0] + 2.0f, site[1] - 1.0f), *pair[2] = {a, b};
    nothing();
    choose(w, pair, 2);
    assert(press('3', CTRL) == DC_LIVE_KEY_DONE && a->f37 == 3 && b->f37 == 3);
    only(c);
    assert(press('9', CTRL) == DC_LIVE_KEY_DONE && c->f37 == 9);
    assert(press('3', 0) && w->selected_count == 2 && is_selected(a) && is_selected(b));
    assert(press('9', SHIFT) && w->selected_count == 3 && a->f37 == 3 && c->f37 == 9);
    w->has_pending_cam = 0;
    assert(press('9', 0) && w->selected_count == 1 && !w->has_pending_cam);
    assert(press('3', ALT) && w->selected_count == 2 && w->has_pending_cam);
    assert(press('0', SHIFT) && w->selected_count == 2);
    assert(press('0', CTRL) && a->f37 == 0 && b->f37 == 0 && c->f37 == 9);
    assert(press('0', 0) && w->selected_count == 0);
    assert(press('3', 0) && w->selected_count == 0);
    only(a);
    assert(press(0x1B, 0) && w->selected_count == 0);
}

static int stance(const ps2_object_t *o) {
    return ((const ps2_behavior_slot_t *)o->fC8)->state->f2E;
}

static void check_unit_keys(void) {
    ps2_object_t *a = add(MILITIA, site[0], site[1] - 2.0f), *b = add(MILITIA, site[0] + 1.0f, site[1] - 2.0f),
                 *pair[2] = {a, b}, *monk = add(MONK, site[0] + 3.0f, site[1] - 2.0f), *o;
    static const struct { int item, target; } waits[] = {
        {5, DC_LIVE_TARGET_PATROL}, {6, DC_LIVE_TARGET_GUARD}, {7, DC_LIVE_TARGET_FOLLOW}};
    nothing();
    choose(w, pair, 2);
    for(size_t i = 0; i < sizeof waits / sizeof waits[0]; ++i) {
        target = -1;
        assert(item(PS2_HOTKEY_MILITARY, waits[i].item) && target == waits[i].target);
        assert(press(0x1B, 0) && target == -1 && w->selected_count == 2);
    }
    for(int i = 0; i < 4; ++i) {
        static const uint8_t items[4] = {8, 9, 10, 11};
        assert(item(PS2_HOTKEY_MILITARY, items[i]) == DC_LIVE_KEY_DONE);
        assert(stance(a) == i && stance(b) == i);
    }
    for(int i = 1; i <= 4; ++i) {
        static const uint8_t types[4] = {4, 2, 7, 8};
        assert(item(PS2_HOTKEY_MILITARY, i) == DC_LIVE_KEY_DONE);
        assert(ps2_live_world_formation_in_use(w) == types[i - 1]);
    }
    assert(item(PS2_HOTKEY_UNIT, 11) && target == DC_LIVE_TARGET_GARRISON);
    /* With the wide panel over the buttons there are none. */
    wide = 1;
    target = -1;
    assert(item(PS2_HOTKEY_MILITARY, 5) == DC_LIVE_KEY_NONE && target == -1);
    wide = 0;
    only(a);
    assert(ps2_live_world_order(w, NULL, a->x + 8.0f, a->y) > 0);
    ticks(w, 4);
    assert(!ps2_live_world_unit_idle(a));
    assert(item(PS2_HOTKEY_UNIT, 5) == DC_LIVE_KEY_DONE);
    ticks(w, 4);
    assert(ps2_live_world_unit_idle(a));
    /* The first Delete asks, the second is the answer; Escape is No. */
    assert(item(PS2_HOTKEY_UNIT, 12) && commands.confirm && a->state == 2);
    assert(press(0x1B, 0) && !commands.confirm && a->state == 2 && w->selected_count == 1);
    assert(item(PS2_HOTKEY_UNIT, 12) && commands.confirm);
    assert(item(PS2_HOTKEY_UNIT, 12) && !commands.confirm && (a->state > 2 || a->hitpoints <= 0.0f));
    /* 2542F0: so has a villager, in the fourth place. */
    o = add(VILLAGER, site[0] + 5.0f, site[1] - 2.0f);
    only(o);
    assert(item(PS2_HOTKEY_UNIT, 12) && commands.confirm && o->state == 2);
    assert(item(PS2_HOTKEY_UNIT, 12) && !commands.confirm && (o->state > 2 || o->hitpoints <= 0.0f));
    only(monk);
    assert(item(PS2_HOTKEY_UNIT, 9) && target == DC_LIVE_TARGET_HEAL);
    assert(press(0x1B, 0) && target == -1); /* 2526F0: only Cancel meanwhile */
    if(w->players[1].resources[67] <= 0.0f)
        w->players[1].resources[67] = 1.0f;
    assert(item(PS2_HOTKEY_UNIT, 10) && target == DC_LIVE_TARGET_CONVERT);
    assert(press(0x1B, 0) && target == -1);
    o = add(280, site[0] + 6.0f, site[1] - 2.0f); /* mangonel */
    only(o);
    assert(item(PS2_HOTKEY_UNIT, 14) && target == DC_LIVE_TARGET_GROUND);
    assert(press(0x1B, 0) && target == -1);
    o = add(42, site[0] + 8.0f, site[1] - 2.0f); /* trebuchet, ready to fire */
    only(o);
    assert(item(PS2_HOTKEY_UNIT, o->master->unit_class == 0x33 ? 8 : 7) == DC_LIVE_KEY_DONE);
    ticks(w, 200);
    for(int i = 0; i < w->players[1].objects.count; ++i) {
        o = w->players[1].objects.items[i];
        if(o->state == 2 && (o->master->unit_class == 0x33 || o->master->unit_class == 0x36))
            break;
        o = NULL;
    }
    assert(o != NULL);
    only(o); /* not while it still folds or unfolds */
    for(int t = 0; item(PS2_HOTKEY_UNIT, o->master->unit_class == 0x33 ? 8 : 7) != DC_LIVE_KEY_DONE; ++t) {
        assert(t < 2000);
        ticks(w, 1);
    }
    printf("trebuchet: class %x\n", (unsigned)o->master->unit_class);
}

/* How many buildings of each page have the key that chooses them. */
static void check_buildings(void) {
    ps2_object_t *man = add(VILLAGER, site[0] + 1.0f, site[1] - 3.0f), *house;
    int found[2] = {0, 0};
    for(int r = 0; r < 4; ++r)
        w->players[1].resources[r] = 90000.0f;
    for(int id = 0; (size_t)id < w->players[1].master_count; ++id) { /* all the ages */
        ps2_object_master_t *m = (ps2_object_master_t *)(uintptr_t)w->players[1].master[id];
        if(m != NULL && m->type == GENIE_UNIT_BUILDING && m->train_location == 118 && m->f43 == 0 &&
           (m->f77 == 2 || m->f77 == 10))
            m->f42 = 1;
    }
    only(man);
    /* Without a page the letters are not buildings: E is of the houses. */
    assert(item(PS2_HOTKEY_BUILD, 0) == DC_LIVE_KEY_NONE && target == -1);
    for(int page = 0; page < 2; ++page) {
        ps2_live_cmd_t list[DC_LIVE_COMMAND_PAGE_SIZE];
        only(man);
        assert(item(PS2_HOTKEY_UNIT, page) == DC_LIVE_KEY_DONE);
        assert(commands.page == PS2_LIVE_PANEL_BUILDINGS + page);
        assert(dc_live_commands_list(w, &commands, list) > commands.cursor &&
               list[commands.cursor].kind == PS2_LIVE_CMD_BUILD);
        /* 247190: Buildings is the economic page, and Military Buildings the other */
        assert(ps2_hotkey_index(PS2_HOTKEY_UNIT, page) == ps2_hotkey_of_action(page ? 0x73 : 0x74));
        for(int i = 0; i < PS2_HOTKEY_COUNT; ++i) {
            if(ps2_hotkey_group(i) != PS2_HOTKEY_BUILD || ps2_hotkey_item(i) == 27)
                continue;
            target = -1;
            dc_live_commands_wait(&commands, -1);
            commands.page = PS2_LIVE_PANEL_BUILDINGS + page; /* a building closes it */
            (void)press(table.key[i], table.mods[i]);
            if(target < 0)
                continue;
            tried[i] = 1;
            ++found[page];
            assert(w->players[1].master[target]->f77 == (page ? 10 : 2));
            assert(ps2_hotkey_of_building((int)w->players[1].master[target]->genie_def->f8C) == i);
        }
    }
    printf("%d economic and %d military buildings with a key\n", found[0], found[1]);
    assert(found[0] == 12 && found[1] == 11);
    target = -1;
    dc_live_commands_wait(&commands, -1);
    commands.page = PS2_LIVE_PANEL_MILITARY;
    assert(item(PS2_HOTKEY_BUILD, 27) && commands.page == PS2_LIVE_PANEL_BUILDINGS);
    target = -1;
    assert(press(0x1B, 0) && commands.page == 0 && w->selected_count == 1);
    /* Another selection forgets the page. */
    assert(item(PS2_HOTKEY_UNIT, 0) && commands.page != 0);
    only(add(MILITIA, site[0] + 2.0f, site[1] - 3.0f));
    commands.page = PS2_LIVE_PANEL_BUILDINGS;
    assert(item(PS2_HOTKEY_BUILD, 0) == DC_LIVE_KEY_NONE && commands.page == 0);
    /* Repair: 2DF990. */
    house = add(HOUSE, site[0] + 3.0f, site[1] - 6.0f);
    only(man);
    assert(item(PS2_HOTKEY_UNIT, 2) && target == DC_LIVE_TARGET_REPAIR);
    assert(dc_live_play_order_target(w, target, house, house->x, house->y) == 0); /* whole */
    house->hitpoints -= 50.0f;
    assert(dc_live_play_order_target(w, target, house, house->x, house->y) == 1);
    ticks(w, 1);
    assert(ps2_func_139860(man->fCC)->kind == 0x6A);
    for(int t = 0; t < 3000 && house->hitpoints < (float)house->master->hitpoints; ++t)
        ticks(w, 1);
    assert(house->hitpoints >= (float)house->master->hitpoints);
}

static int queued(const ps2_object_t *o) {
    int n = 0;
    for(int i = 0; i < o->f157; ++i)
        n += o->f150[i].count;
    return n;
}

static void check_training(void) {
    int count = 0;
    for(int r = 0; r < 4; ++r)
        w->players[1].resources[r] = 90000.0f;
    for(int id = 0; (size_t)id < w->players[1].master_count; ++id) {
        ps2_object_master_t *m = (ps2_object_master_t *)(uintptr_t)w->players[1].master[id];
        const int key = m != NULL && m->genie_def != NULL && m->type >= GENIE_UNIT_CREATABLE &&
                        m->type != GENIE_UNIT_BUILDING
                            ? ps2_hotkey_of_unit((int)m->genie_def->f8C) : -1;
        ps2_object_t *o = NULL;
        int before, old;
        if(key < 0 || m->train_location < 0 || m->f43 != 0 || m->build_time <= 0 ||
           (size_t)m->train_location >= w->players[1].master_count ||
           w->players[1].master[m->train_location] == NULL)
            continue;
        for(int k = 0; o == NULL && k < w->players[1].objects.count; ++k)
            if(w->players[1].objects.items[k]->master->id == m->train_location &&
               w->players[1].objects.items[k]->state == 2)
                o = w->players[1].objects.items[k];
        if(o == NULL) /* a dock */
            o = add(m->train_location, site[0] - 6.0f, site[1] + 6.0f);
        for(int k = 0; (size_t)k < w->players[1].master_count; ++k) { /* the only one */
            ps2_object_master_t *other = (ps2_object_master_t *)(uintptr_t)w->players[1].master[k];
            if(other != NULL && other->type >= GENIE_UNIT_CREATABLE &&
               other->type != GENIE_UNIT_BUILDING && other->train_location == m->train_location)
                other->f42 = 0;
        }
        old = m->f42;
        m->f42 = 1;
        only(o);
        while(o->f157 > 0)
            assert(ps2_live_world_train_units(w, o, o->f150[0].id, -5, &commands.notice) >= 0);
        before = queued(o);
        dc_live_commands_wait(&commands, -1);
        if(m->f144 > 20) { /* 250A20: on the second panel of the dock */
            ps2_live_cmd_t list[DC_LIVE_COMMAND_PAGE_SIZE];
            assert(dc_live_commands_list(w, &commands, list) >= 0); /* another selection */
            commands.page = PS2_LIVE_PANEL_MORE;
        }
        {
            const int took = press(table.key[key], table.mods[key]);
            if(took != DC_LIVE_KEY_DONE)
                fprintf(stderr, "unit %d of %d: its key %x gives %d, page %d, notice %d\n", id,
                        o->master->id, table.key[key], took, commands.page, commands.notice);
            assert(took == DC_LIVE_KEY_DONE);
        }
        if(queued(o) != before + 1)
            printf("unit %d of %d: %d\n", id, o->master->id, queued(o) - before);
        assert(queued(o) == before + 1);
        assert(press(table.key[key], table.mods[key] | SHIFT) == DC_LIVE_KEY_DONE &&
               queued(o) == before + 2);
        tried[key] = 1;
        m->f42 = (uint8_t)old;
        ++count;
    }
    printf("%d units with a key\n", count);
    assert(count > 25);
}

static void fill(ps2_object_t *tower, ps2_object_t *in[6]) {
    static const int ids[6] = {MILITIA, MILITIA, ARCHER, ARCHER, VILLAGER, WOMAN};
    for(int i = 0; i < 6; ++i) {
        in[i] = add(ids[i], tower->x + 3.0f + (float)i, tower->y + 3.0f);
        assert(ps2_live_world_garrison_unit(w, in[i], tower) == 1);
    }
    for(int t = 0; t < 1200 && ps2_func_268530(tower) < 6; ++t)
        ticks(w, 1);
    assert(ps2_func_268530(tower) == 6);
}

static unsigned inside(const ps2_object_t *tower, ps2_object_t *const in[6]) {
    unsigned set = 0;
    for(int i = 0; i < 6; ++i)
        set |= (unsigned)(in[i]->f1C == tower) << i;
    return set;
}

/* 2EEA30 and 2CFC20: which ones leave. */
static void check_unload(void) {
    static const struct { int mode, unit; unsigned stay; } cases[] = {
        {PS2_LIVE_UNLOAD_ONE, 0, 0x3E}, {PS2_LIVE_UNLOAD_KIND, 0, 0x3C},
        {PS2_LIVE_UNLOAD_KIND, 5, 0x0F}, /* men and women are the same */
        {PS2_LIVE_UNLOAD_OTHERS, 2, 0x04}, {PS2_LIVE_UNLOAD_OTHER_KINDS, 2, 0x0C},
        {PS2_LIVE_UNLOAD_OTHER_KINDS, 4, 0x30}};
    ps2_object_t *castle = NULL, *in[6];
    for(int k = 0; castle == NULL && k < w->players[1].objects.count; ++k)
        if(w->players[1].objects.items[k]->master->id == CASTLE)
            castle = w->players[1].objects.items[k];
    assert(castle != NULL);
    for(size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        fill(castle, in);
        assert(ps2_live_world_unload_like(w, castle, in[cases[i].unit], cases[i].mode) > 0);
        assert(inside(castle, in) == cases[i].stay);
        only(castle);
        assert(item(PS2_HOTKEY_UNIT, 6) == DC_LIVE_KEY_DONE && ps2_func_268530(castle) == 0);
        for(int k = 0; k < 6; ++k) {
            only(in[k]);
            assert(ps2_live_world_kill_selected(w) == 1);
        }
        ticks(w, 100);
    }
}

/* 251EC0 and 2521F0: a building with idle ones comes out once in a round, and the
 * round goes on from the one selected. */
static void check_idle_inside(void) {
    ps2_object_t *castle = NULL, *in[6];
    for(int k = 0; castle == NULL && k < w->players[1].objects.count; ++k)
        if(w->players[1].objects.items[k]->master->id == CASTLE)
            castle = w->players[1].objects.items[k];
    assert(castle != NULL);
    fill(castle, in);
    for(int military = 0; military < 2; ++military) {
        int32_t last = -1;
        int first = -1, twice = 0, count = 0;
        nothing();
        memset(w->idle_in, 0, sizeof w->idle_in);
        for(int i = 0; i < 400 && !twice; ++i) {
            const ps2_object_t *o = ps2_live_world_next_idle_unit(w, military, &last);
            assert(o != NULL && o->f1C == NULL);
            if(first < 0)
                first = o->id;
            else if(o->id == first)
                twice = 1;
            if(!twice)
                count += o == castle;
        }
        assert(twice && count == 1);
    }
    {
        ps2_object_t *a = add(VILLAGER, site[0], site[1] - 6.0f),
                     *b = add(VILLAGER, site[0] + 1.0f, site[1] - 6.0f),
                     *c = add(MILITIA, site[0] + 2.0f, site[1] - 6.0f);
        int32_t last = -1;
        only(a);
        assert(ps2_live_world_next_idle_unit(w, 0, &last) == b && last == b->id);
        only(c); /* of another class: from the last one */
        last = a->id;
        assert(ps2_live_world_next_idle_unit(w, 0, &last) == b);
    }
    only(castle);
    assert(item(PS2_HOTKEY_UNIT, 6) == DC_LIVE_KEY_DONE && ps2_func_268530(castle) == 0);
    for(int k = 0; k < 6; ++k) {
        only(in[k]);
        assert(ps2_live_world_kill_selected(w) == 1);
    }
    ticks(w, 100);
}

static void check_filter(void) {
    ps2_object_t *units[5] = {add(MILITIA, site[0], site[1] - 4.0f), add(MILITIA, site[0] + 1.0f, site[1] - 4.0f),
                              add(ARCHER, site[0] + 2.0f, site[1] - 4.0f), add(VILLAGER, site[0] + 3.0f, site[1] - 4.0f),
                              add(WOMAN, site[0] + 4.0f, site[1] - 4.0f)};
    choose(w, units, 5);
    assert(ps2_live_world_select_filter(w, units[0], 1, 0) == 4 && !is_selected(units[0]));
    choose(w, units, 5);
    assert(ps2_live_world_select_filter(w, units[0], 0, 1) == 2 && is_selected(units[1]));
    choose(w, units, 5);
    assert(ps2_live_world_select_filter(w, units[4], 0, 1) == 2 && is_selected(units[3]));
    choose(w, units, 5);
    assert(ps2_live_world_select_filter(w, units[0], 1, 1) == 3 && !is_selected(units[1]));
}

/* 24E270: the trap of a fishing ship has no page; a trebuchet is set up. */
static void check_boat_and_trebuchet(void) {
    enum { FISHING_SHIP = 13, FISH_TRAP = 199, PACKED = 331 };
    ps2_object_master_t *trap = (ps2_object_master_t *)(uintptr_t)w->players[1].master[FISH_TRAP];
    ps2_object_t *trebuchet = add(PACKED, site[0] + 5.0f, site[1] - 4.0f);
    trap->f42 = 1;
    only(add(FISHING_SHIP, site[0], site[1] + 2.0f));
    target = -1;
    assert(item(PS2_HOTKEY_BUILD, 25) == DC_LIVE_KEY_DONE && target == FISH_TRAP);
    target = -1;
    only(trebuchet);
    assert(item(PS2_HOTKEY_UNIT, 8) == DC_LIVE_KEY_DONE);
    ticks(w, 400);
    assert(trebuchet->master->id == 42);
}

static int mark_clock(void *context, int32_t *ms) {
    (void)context;
    *ms = (int32_t)now;
    return 1;
}

/* 30A310: Shift gives a patrol more points, for one unit and for a group. */
static void check_patrol(void) {
    const float x = site[0], y = site[1];
    const float at[3][2] = {{x + 4.0f, y}, {x + 4.0f, y + 4.0f}, {x, y + 4.0f}};
    dc_live_patrol_t points = {0};
    ps2_live_patrol_t route;
    ps2_object_t *men[3] = {add(MILITIA, x, y), add(MILITIA, x, y + 0.5f), add(MILITIA, x + 0.5f, y)};
    int seen = 0, order[6] = {0};
    only(men[0]);
    target = -1;
    {
        const int key = ps2_hotkey_of_action(0x26);
        assert(press(table.key[key], table.mods[key]) == DC_LIVE_KEY_DONE && target == DC_LIVE_TARGET_PATROL);
    }
    target = -1;
    w->effect_emission_view.clock = mark_clock;
    assert(dc_live_play_patrol(w, &points, at[0][0], at[0][1], 1) == 2 && points.count == 1);
    assert(dc_live_play_patrol(w, &points, at[1][0], at[1][1], 1) == 2 && points.count == 2);
    assert(dc_live_play_patrol(w, &points, at[2][0], at[2][1], 0) == 1 && points.count == 0);
    for(int t = 0; t < 6000 && seen < 6; ++t) { /* there and back by the same points */
        static const int way[6] = {0, 1, 2, 1, 0, 1};
        ticks(w, 1);
        if(fabsf(men[0]->x - at[way[seen]][0]) < 0.8f && fabsf(men[0]->y - at[way[seen]][1]) < 0.8f)
            order[seen++] = t;
    }
    printf("patrol by points: %d of 6 (%d %d %d %d %d %d)\n", seen, order[0], order[1], order[2],
           order[3], order[4], order[5]);
    assert(seen == 6);
    assert(ps2_live_world_patrol_route(w, men[0], &route) == 1 && route.count == 4);
    choose(w, men, 3);
    for(int i = 0; i < 9; ++i)
        assert(dc_live_play_patrol(w, &points, at[i % 3][0], at[i % 3][1], 1) == 2);
    assert(dc_live_play_patrol(w, &points, x, y, 1) == 1 && points.count == 0); /* the tenth is the last */
    assert(dc_live_play_patrol_minimap(w, &points, 100, 100, 1) == -2 && points.count == 0);
    assert(dc_live_play_patrol_minimap(w, &points, 508, 392, 1) == 2 && points.count == 1);
    assert(points.at[0][0] == floorf(points.at[0][0]) + 0.5f);
    assert(dc_live_play_patrol(w, &points, x + 4.0f, y, 0) == 1 && points.count == 0);
    choose(w, men, 2); /* two units are not one point more */
    assert(dc_live_play_patrol(w, &points, at[0][0], at[0][1], 0) == 1);
    ticks(w, 400);
    assert(ps2_live_world_stop_selected(w) > 0);
    only(men[0]);
    assert(dc_live_play_patrol(w, &points, men[0]->x + 0.2f, men[0]->y, 0) == 0);
}

/* 252D80, 252FC0 and 2532E0. */
static void check_jump(void) {
    enum { UP = DC_LIVE_JUMP_UP, DOWN = DC_LIVE_JUMP_DOWN, RIGHT = DC_LIVE_JUMP_RIGHT, LEFT = DC_LIVE_JUMP_LEFT };
    static const struct { int way, x, y; } steps[] = {
        {RIGHT, 0x1BA + 17, 0x18E + 17}, {RIGHT, 0x21F + 17, 0x18E + 17}, {RIGHT, 0x243 + 17, 0x180 + 17},
        {RIGHT, 0x243 + 17, 0x180 + 17}, {UP, 0x243 + 17, 0x140 + 17}, {UP, 0x24E + 16, 7 + 16},
        {UP, 0x24E + 16, 7 + 16}, {DOWN, 0x243 + 17, 0x140 + 17}, {LEFT, 0x196 + 17, 0x140 + 17},
        {DOWN, 0x196 + 17, 0x180 + 17}, {LEFT, 0x196 + 17, 0x180 + 17}};
    /* 0 1 2 . .  over  5 . 7 . . : the one in the middle is off */
    dc_live_commands_t view = {.total = 5, .slots = {0, -2, 2, 5, 7}};
    int x = 300, y = 200;
    assert(dc_live_play_jump(NULL, LEFT, &x, &y) == 0 && x == 300 && y == 200);
    x = 0x196 + 3, y = 0x180 + 3;
    for(size_t i = 0; i < sizeof steps / sizeof steps[0]; ++i) {
        assert(dc_live_play_jump(NULL, (dc_live_jump_t)steps[i].way, &x, &y) == 1);
        assert(x == steps[i].x && y == steps[i].y);
    }
    x = 60, y = 440; /* nowhere: to the first button */
    assert(dc_live_play_jump(&view, DOWN, &x, &y) == 1 && dc_live_commands_hit(&view, x, y) == 0);
    assert(dc_live_play_jump(&view, RIGHT, &x, &y) == 1 && dc_live_commands_hit(&view, x, y) == 2);
    assert(dc_live_play_jump(&view, DOWN, &x, &y) == 1 && dc_live_commands_hit(&view, x, y) == 4);
    assert(dc_live_play_jump(&view, LEFT, &x, &y) == 1 && dc_live_commands_hit(&view, x, y) == 3);
    assert(dc_live_play_jump(&view, UP, &x, &y) == 1 && dc_live_commands_hit(&view, x, y) == 0);
    for(int i = 0; i < 3; ++i)
        assert(dc_live_play_jump(&view, RIGHT, &x, &y) == 1);
    assert(dc_live_commands_hit(&view, x, y) < 0); /* out to those of the map */
    x = 0x196 + 17, y = 0x180 + 17;
    assert(dc_live_play_jump(&view, LEFT, &x, &y) == 1 && dc_live_commands_hit(&view, x, y) == 4);
    x = y = 0; /* 2537E0 */
    dc_live_play_first_button(&view, &x, &y);
    assert(dc_live_commands_hit(&view, x, y) == 0);
}

static void check_town(void) {
    ps2_object_t *town = NULL;
    for(int k = 0; town == NULL && k < w->players[1].objects.count; ++k)
        if(w->players[1].objects.items[k]->master->id == TOWN)
            town = w->players[1].objects.items[k];
    assert(town != NULL);
    while(town->f157 > 0)
        assert(ps2_live_world_train_units(w, town, town->f150[0].id, -5, &commands.notice) >= 0);
    only(town);
    assert(item(PS2_HOTKEY_UNIT, 13) && target == DC_LIVE_TARGET_GATHER);
    nothing();
    choose(w, &town, 1);
    assert(!ps2_live_world_bell_rung(town));
    assert(item(PS2_HOTKEY_TOWN, 6) == DC_LIVE_KEY_DONE && ps2_live_world_bell_rung(town));
    ticks(w, 600);
    if(ps2_func_268530(town) > 0) {
        assert(item(PS2_HOTKEY_TOWN, 7) == DC_LIVE_KEY_DONE && ps2_func_268530(town) == 0);
        assert(ps2_live_world_bell_rung(town)); /* 2E4E30 leaves it on */
    }
    assert(item(PS2_HOTKEY_TOWN, 6) == DC_LIVE_KEY_DONE && !ps2_live_world_bell_rung(town));
}

/* Leaving a dialog that was opened with its key is going back to the game. */
static void check_dialogs(void) {
    static const dc_live_dialog_t dialogs[] = {
        DC_LIVE_DIALOG_DIPLOMACY, DC_LIVE_DIALOG_OBJECTIVES, DC_LIVE_DIALOG_MESSAGES};
    const dc_options_t options = {0};
    dc_live_menu_t menu;
    for(int i = 0; i < 3; ++i) {
        dc_live_menu_open_dialog(&menu, w, &options, dialogs[i]);
        assert(menu.dialog == dialogs[i]);
        dc_live_menu_back(&menu);
        assert(menu.dialog == DC_LIVE_DIALOG_NONE);
        dc_live_menu_open(&menu, w, &options);
        menu.dialog = dialogs[i];
        dc_live_menu_back(&menu);
        assert(menu.dialog == DC_LIVE_DIALOG_MENU);
    }
    menu.dialog = DC_LIVE_DIALOG_OPTIONS;
    menu.selected = 1;
    assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_HOTKEYS &&
           menu.dialog == DC_LIVE_DIALOG_OPTIONS);
}

/* A key that the player changed does the same with its new letter. */
static void check_changed(void) {
    const int stop_key = ps2_hotkey_index(PS2_HOTKEY_UNIT, 5);
    only(add(MILITIA, site[0], site[1] - 5.0f));
    assert(press('J', CTRL) == DC_LIVE_KEY_NONE);
    (void)ps2_hotkeys_assign(&table, ps2_hotkey_index(PS2_HOTKEY_GAME, 0x35), 'J', CTRL);
    assert(press('J', CTRL) == DC_LIVE_KEY_OBJECTIVES);
    assert(stop_key >= 0);
    ps2_hotkeys_defaults(&table);
}

int main(int argc, char **argv) {
    FILE *archive = open_game(argc, argv);
    float to[2];
    int left = 0;
    w = start(77, PS2_RULES_CURRENT, &session, NULL);
    ticks(w, 20);
    find_field(w, 27.0f, site, to);
    ps2_hotkeys_defaults(&table);
    nothing();
    idle[0] = idle[1] = -1;
    check_game_keys();
    check_groups();
    check_unit_keys();
    check_buildings();
    check_filter();
    check_unload();
    check_idle_inside();
    check_training();
    check_boat_and_trebuchet();
    check_patrol();
    check_jump();
    check_town();
    check_dialogs();
    check_changed();
    ticks(w, 200);
    for(int i = 0; i < PS2_HOTKEY_COUNT; ++i)
        if(!tried[i]) {
            printf("not tried: %d,%d %s\n", ps2_hotkey_group(i), ps2_hotkey_item(i),
                   ps2_ui_string(ps2_hotkey_name(i)));
            ++left;
        }
    printf("%d of %d hotkeys pressed\n", PS2_HOTKEY_COUNT - left, PS2_HOTKEY_COUNT);
    stop(w, session);
    ps2_los_tables_release(los_tables);
    fclose(archive);
    puts("live keys tests passed");
    return 0;
}
