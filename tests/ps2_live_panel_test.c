/* Buttons of the order panel: the formation in use, the gather point, healing
 * and converting, relics, several units at once, and the signal. */
#include "ps2_live_test_game.h"
#include "dc_live_play.h"

enum { BARRACKS = 12, STABLE = 101, CARRIER = 0x11E, RELIC = 0x11D, FLARE = 0x112 };

static ps2_object_t *add(ps2_live_world_t *w, int player, int id, const float at[2], float dx) {
    ps2_object_t *o = ps2_live_world_spawn_unit(w, player, (int16_t)id, at[0] + dx, at[1], 0.0f, 2);
    ps2_behavior_slot_t *slot;
    assert(o != NULL);
    slot = o->fC8;
    if(slot != NULL)
        slot->state->f2E = 3;
    return o;
}

static ps2_live_world_t *field(ps2_campaign_session_t **session, float at[2]) {
    float to[2];
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, session, NULL);
    ticks(w, 20);
    war(w);
    find_field(w, 27.0f, at, to);
    return w;
}

/* The button of that kind in any page, or -1; leaves the view in its page. */
static int find(ps2_live_world_t *w, dc_live_commands_t *view, int kind, int id,
                ps2_live_cmd_t *found) {
    ps2_live_cmd_t page[DC_LIVE_COMMAND_PAGE_SIZE];
    int n = dc_live_commands_list(w, view, page);
    for(view->page = 0; view->page * DC_LIVE_COMMAND_PAGE_SIZE < view->total; ++view->page) {
        n = dc_live_commands_list(w, view, page);
        for(int i = 0; i < n; ++i)
            if(page[i].kind == kind && (id < 0 || page[i].master_id == id)) {
                if(found != NULL)
                    *found = page[i];
                return i;
            }
    }
    view->page = 0;
    return -1;
}

static int press(ps2_live_world_t *w, dc_live_commands_t *view, int kind, int id, int16_t *mode) {
    const int hit = find(w, view, kind, id, NULL);
    assert(hit >= 0);
    return dc_live_commands_activate(w, view, hit, mode);
}

static int count_master(const ps2_live_world_t *w, int player, int id) {
    int n = 0;
    for(int i = 0; i < w->players[player].objects.count; ++i) {
        const ps2_object_t *o = w->players[player].objects.items[i];
        /* a flare burns in state 3 */
        n += o != NULL && o->master != NULL && o->master->id == id && (o->state <= 2 || id == FLARE);
    }
    return n;
}

static int failures_pad;

/* The pad reaches every control of every panel, from any other. */
static void check_pad_reach(void) {
    static const int dialogs[] = {
        DC_LIVE_DIALOG_MENU, DC_LIVE_DIALOG_QUIT, DC_LIVE_DIALOG_RESTART, DC_LIVE_DIALOG_OPTIONS,
        DC_LIVE_DIALOG_MEMORY, DC_LIVE_DIALOG_GROUPING, DC_LIVE_DIALOG_SHORTCUTS,
        DC_LIVE_DIALOG_SCREEN, DC_LIVE_DIALOG_DIPLOMACY};
    static const int counts[] = {9, 2, 2, 12, 4, 15, 24, 7, DC_LIVE_DIPLOMACY_ITEMS};
    static const int step[4][2] = {{0, -1}, {0, 1}, {-1, 0}, {1, 0}};
    for(size_t d = 0; d < sizeof dialogs / sizeof *dialogs; ++d) {
        const int diplomacy = dialogs[d] == DC_LIVE_DIALOG_DIPLOMACY;
        for(int c = 0; c < (diplomacy ? 3 * 2 * 2 * 5 : 1); ++c) {
            dc_live_menu_t menu;
            int usable[32], n = 0;
            memset(&menu, 0, sizeof menu);
            menu.dialog = dialogs[d];
            menu.diplomacy.popup = -1;
            if(diplomacy) {
                menu.player_count = 2 + c % 3;
                menu.diplomacy.self[0] = 1;
                menu.diplomacy.market = c / 3 % 2;
                menu.diplomacy.locked = c / 6 % 2;
                menu.diplomacy.popup = c / 12 - 1;
                if(menu.diplomacy.popup >= menu.player_count || menu.diplomacy.popup == 0)
                    continue;
                for(int i = 0; i < 4; ++i) {
                    menu.diplomacy.playing[i] = 1;
                    menu.diplomacy.have[i] = i == 1 ? 0.0f : 500.0f;
                }
            }
            for(int i = 0; i < counts[d]; ++i) {
                int found = !diplomacy;
                for(int y = 0; y < 480 && !found; y += 3)
                    for(int x = 0; x < 640 && !found; x += 3)
                        found = dc_live_menu_hit(&menu, x, y) == i;
                if(found)
                    usable[n++] = i;
            }
            assert(n > 1);
            for(int from = 0; from < n; ++from) {
                int seen[32] = {0}, queue[32], head = 0, tail = 0;
                seen[queue[tail++] = usable[from]] = 1;
                while(head < tail) {
                    const int at = queue[head++];
                    for(int k = 0; k < 4; ++k) {
                        menu.selected = at;
                        dc_live_menu_move(&menu, step[k][0], step[k][1]);
                        if(!seen[menu.selected])
                            seen[queue[tail++] = menu.selected] = 1;
                    }
                }
                for(int to = 0; to < n; ++to)
                    if(!seen[usable[to]]) {
                        fprintf(stderr, "panel %d case %d: the pad cannot go from %d to %d\n",
                                dialogs[d], c, usable[from], usable[to]);
                        failures_pad = 1;
                    }
            }
        }
    }
}

static void check_formation(void) {
    static const int16_t types[] = {4, 7, 8, 2}, lit[] = {0x42, 0x44, 0x43, 0x41},
                         off[] = {0x2B, 0x3F, 0x3E, 0x28};
    ps2_campaign_session_t *session;
    float at[2];
    ps2_live_world_t *w = field(&session, at);
    ps2_object_t *men[5];
    dc_live_commands_t view = {0};
    int16_t mode = -1;
    for(int i = 0; i < 5; ++i)
        men[i] = add(w, 1, MILITIA, at, (float)i);
    choose(w, men, 5);
    assert(ps2_live_world_formation_in_use(w) == 2);
    for(int k = 0; k < 4; ++k) {
        assert(press(w, &view, PS2_LIVE_CMD_FORMATION, types[k], &mode) == 1);
        assert(ps2_live_world_formation_in_use(w) == types[k]);
        for(int j = 0; j < 4; ++j) {
            ps2_live_cmd_t button;
            assert(find(w, &view, PS2_LIVE_CMD_FORMATION, types[j], &button) >= 0);
            assert(button.icon == (j == k ? lit[j] : off[j]));
        }
        ticks(w, 10);
        assert(ps2_live_world_formation_in_use(w) == types[k]);
    }
    stop(w, session);
}

static void check_gather(void) {
    ps2_campaign_session_t *session;
    float at[2];
    ps2_live_world_t *w = field(&session, at);
    ps2_object_t *barracks = add(w, 1, BARRACKS, at, 0.0f), *house = add(w, 1, HOUSE, at, 8.0f);
    ps2_object_t *man = add(w, 1, MILITIA, at, 12.0f);
    dc_live_commands_t view = {0};
    ps2_live_cmd_t page[DC_LIVE_COMMAND_PAGE_SIZE];
    int16_t mode = -1;
    choose(w, &house, 1);
    assert(find(w, &view, PS2_LIVE_CMD_GATHER, -1, NULL) < 0);
    choose(w, &barracks, 1);
    assert(press(w, &view, PS2_LIVE_CMD_GATHER, -1, &mode) == 1 && mode == DC_LIVE_TARGET_GATHER);
    assert(dc_live_commands_list(w, &view, page) == 2 && page[0].icon == 0x2E && page[1].icon == 0 &&
           page[0].kind == PS2_LIVE_CMD_GATHER_OFF && page[1].kind == PS2_LIVE_CMD_GATHER_CANCEL);
    assert(barracks->f15B == 0);
    assert(dc_live_play_order_target(w, mode, NULL, at[0] + 5.0f, at[1] + 1.0f) == 1);
    assert(barracks->f15B == 1 && barracks->f15C == at[0] + 5.0f && barracks->f168 == -1);
    /* A soldier counts as the place he is at, a building as itself. */
    assert(dc_live_play_order_target(w, mode, man, man->x, man->y) == 1);
    assert(barracks->f168 == -1 && barracks->f15C == man->x);
    assert(dc_live_play_order_target(w, mode, house, house->x, house->y) == 1);
    assert(barracks->f168 == house->id);
    assert(dc_live_play_target_minimap(w, mode, 508, 392) == 1 && barracks->f168 == -1);
    assert(dc_live_play_target_minimap(w, mode, 100, 100) == 0);
    /* Its two buttons: leave it as it is, and no gather point. */
    assert(dc_live_commands_activate(w, &view, 1, &mode) == 1 && mode == -1 && view.gather == 0);
    assert(barracks->f15B == 1);
    assert(press(w, &view, PS2_LIVE_CMD_GATHER, -1, &mode) == 1);
    assert(dc_live_commands_activate(w, &view, 0, &mode) == 1 && mode == -1);
    assert(barracks->f15B == 0 && barracks->f15C == -1.0f);
    stop(w, session);
}

static void check_queue(void) {
    ps2_campaign_session_t *session;
    float at[2], had[4];
    ps2_live_world_t *w = field(&session, at);
    ps2_object_player_t *p = &w->players[1];
    ps2_object_t *barracks = add(w, 1, BARRACKS, at, 0.0f);
    dc_live_commands_t view = {0};
    int hit, before = count_master(w, 1, MILITIA);
    float reserved;
    p->resources[4] = 100.0f; /* room in the houses */
    for(int i = 0; i < 4; ++i)
        had[i] = p->resources[i] = 5000.0f;
    reserved = p->resources[80];
    choose(w, &barracks, 1);
    hit = find(w, &view, PS2_LIVE_CMD_TRAIN, MILITIA, NULL);
    assert(hit >= 0);
    assert(dc_live_commands_queue(w, &view, hit, 5) == 5 && barracks->f158 == 5 && view.notice == 0);
    assert(p->resources[80] == reserved + 5.0f && p->resources[0] < had[0]);
    assert(dc_live_commands_activate(w, &view, hit, NULL) == 1 && barracks->f158 == 6);
    assert(dc_live_commands_queue(w, &view, hit, -1) == 1 && barracks->f158 == 5);
    assert(dc_live_commands_queue(w, &view, hit, 5) == 5 && dc_live_commands_queue(w, &view, hit, 5) == 5);
    assert(barracks->f158 == 15 && dc_live_commands_queue(w, &view, hit, 5) == 0 && view.notice == 3088);
    /* Taking them all out gives everything back and stops the work. */
    ticks(w, 20);
    assert(barracks->f14C->head != NULL);
    for(int left = 15; left > 0; left -= 5)
        assert(dc_live_commands_queue(w, &view, hit, -5) == 5);
    assert(barracks->f158 == 0 && barracks->f157 == 0 && barracks->f150 == NULL &&
           barracks->f14C->head == NULL && p->resources[80] == reserved);
    for(int i = 0; i < 4; ++i)
        assert(p->resources[i] == had[i]);
    assert(dc_live_commands_queue(w, &view, hit, -5) == 0);
    /* Paying for two and a half: two, and why not more. */
    p->resources[0] = p->master[MILITIA]->costs[0].id == 0 ? 2.5f * p->master[MILITIA]->costs[0].amount
                                                         : 2.5f * p->master[MILITIA]->costs[1].amount;
    assert(dc_live_commands_queue(w, &view, hit, 5) == 2 && view.notice == 3001);
    for(int t = 0; t < 3000 && barracks->f158 != 0; ++t)
        ticks(w, 1);
    assert(barracks->f158 == 0 && count_master(w, 1, MILITIA) == before + 2);
    assert(p->resources[80] == reserved);
    /* Without houses it waits, and says so once. */
    p->resources[0] = 5000.0f;
    p->resources[4] = 0.0f;
    clear_area(w, at[0], at[1], 1);
    assert(dc_live_commands_queue(w, &view, hit, 5) == 5);
    ticks(w, 5);
    assert(strcmp(w->chat_text, ps2_ui_string(3075)) == 0);
    {
        const unsigned messages = w->message_count;
        ticks(w, 50);
        assert(w->message_count == messages && barracks->f158 == 5);
    }
    stop(w, session);
}

static void check_monks(void) {
    ps2_campaign_session_t *session;
    float at[2];
    ps2_live_world_t *w = field(&session, at);
    ps2_object_t *monk = add(w, 1, MONK, at, 0.0f), *friend = add(w, 1, MILITIA, at, 6.0f);
    ps2_object_t *enemy = add(w, 2, MILITIA, at, 14.0f), *both[2];
    dc_live_commands_t view = {0};
    int16_t mode = -1;
    int t;
    friend->hitpoints = 10.0f;
    choose(w, &monk, 1);
    assert(press(w, &view, PS2_LIVE_CMD_HEAL, -1, &mode) == 1 && mode == DC_LIVE_TARGET_HEAL);
    assert(dc_live_play_order_target(w, mode, enemy, enemy->x, enemy->y) == 0);
    assert(dc_live_play_order_target(w, mode, NULL, enemy->x, enemy->y) == 0);
    assert(dc_live_play_order_target(w, mode, friend, friend->x, friend->y) == 1);
    for(t = 0; t < 2400 && friend->hitpoints < 40.0f; ++t)
        ticks(w, 1);
    assert(t < 2400);
    assert(press(w, &view, PS2_LIVE_CMD_CONVERT, -1, &mode) == 1 && mode == DC_LIVE_TARGET_CONVERT);
    assert(dc_live_play_order_target(w, mode, friend, friend->x, friend->y) == 0);
    assert(dc_live_play_order_target(w, mode, enemy, enemy->x, enemy->y) == 1);
    for(t = 0; t < 2400 && enemy->owner->number == 2; ++t)
        ticks(w, 1);
    assert(t < 2400);
    /* Not with others chosen, nor when that player cannot convert. */
    both[0] = monk;
    both[1] = friend;
    choose(w, both, 2);
    assert(find(w, &view, PS2_LIVE_CMD_HEAL, -1, NULL) < 0);
    choose(w, &monk, 1);
    w->players[1].resources[67] = 0.0f;
    assert(find(w, &view, PS2_LIVE_CMD_CONVERT, -1, NULL) < 0 &&
           find(w, &view, PS2_LIVE_CMD_HEAL, -1, NULL) >= 0);
    stop(w, session);
}

static void check_relic(void) {
    ps2_campaign_session_t *session;
    float at[2];
    ps2_live_world_t *w = field(&session, at);
    ps2_object_t *monk = add(w, 1, MONK, at, 0.0f), *relic = add(w, 0, RELIC, at, 6.0f);
    const int all = count_master(w, 0, RELIC);
    const int32_t id = monk->id;
    dc_live_commands_t view = {0};
    int16_t mode = -1;
    int t;
    choose(w, &monk, 1);
    assert(find(w, &view, PS2_LIVE_CMD_DROP_RELIC, -1, NULL) < 0);
    assert(ps2_live_world_order(w, relic, relic->x, relic->y) >= 0);
    for(t = 0; t < 1200 && monk->master->id != CARRIER; ++t)
        ticks(w, 1);
    assert(t < 1200 && count_master(w, 0, RELIC) == all - 1);
    {
        ps2_live_alert_icon_t icon;
        assert(ps2_live_world_pop_alert_icon(w, &icon) == 1 && icon.frame == 4);
    }
    ticks(w, 5);
    reload(&w, &session, 77);
    monk = ps2_func_332E60(&w->registry, id);
    choose(w, &monk, 1);
    assert(find(w, &view, PS2_LIVE_CMD_HEAL, -1, NULL) < 0);
    assert(press(w, &view, PS2_LIVE_CMD_DROP_RELIC, -1, &mode) == 1 && mode == -1);
    assert(monk->master->id == MONK && count_master(w, 0, RELIC) == all);
    for(int i = 0; i < w->players[0].objects.count; ++i) {
        const ps2_object_t *o = w->players[0].objects.items[i];
        if(o != NULL && o->master->id == RELIC && hypotf(o->x - monk->x, o->y - monk->y) < 2.0f)
            relic = w->players[0].objects.items[i], t = -1;
    }
    assert(t == -1);
    ticks(w, 40);
    /* It can be taken again. */
    choose(w, &monk, 1);
    assert(ps2_live_world_order(w, relic, relic->x, relic->y) >= 0);
    for(t = 0; t < 1200 && monk->master->id != CARRIER; ++t)
        ticks(w, 1);
    assert(t < 1200);
    ticks(w, 20);
    reload(&w, &session, 77);
    monk = ps2_func_332E60(&w->registry, id);
    { /* and kept in a monastery, that pays for it */
        ps2_object_t *church = add(w, 1, 104, at, 14.0f);
        float gold;
        choose(w, &monk, 1);
        assert(ps2_live_world_order(w, church, church->x, church->y) >= 0);
        for(t = 0; t < 1200 && monk->master->id == CARRIER; ++t)
            ticks(w, 1);
        printf("deposit %d ticks, inside %d\n", t, ps2_func_268530(church));
        assert(t < 1200 && ps2_func_268530(church) == 1);
        gold = w->players[1].resources[3];
        ticks(w, 400);
        printf("gold %.2f\n", w->players[1].resources[3] - gold);
        assert(w->players[1].resources[3] > gold);
    }
    stop(w, session);
}

static void check_signal(void) {
    ps2_campaign_session_t *session;
    float at[2];
    ps2_live_world_t *w = field(&session, at);
    int t;
    assert(count_master(w, 1, FLARE) == 0);
    assert(dc_live_play_order_target(w, DC_LIVE_TARGET_SIGNAL, NULL, at[0], at[1]) == 1);
    assert(count_master(w, 1, FLARE) == 1 && count_master(w, 2, FLARE) == 0);
    assert(dc_live_play_order_target(w, DC_LIVE_TARGET_SIGNAL, NULL, -3.0f, 5.0f) == 0);
    ticks(w, 5);
    reload(&w, &session, 77);
    for(t = 0; t < 4000 && count_master(w, 1, FLARE) != 0; ++t)
        ticks(w, 1);
    printf("the signal lasted %d ticks\n", t);
    assert(t > 10 && t < 4000);
    assert(dc_live_play_target_minimap(w, DC_LIVE_TARGET_SIGNAL, 508, 392) == 1 &&
           count_master(w, 1, FLARE) == 1);
    stop(w, session);
}

static uint16_t frame[640 * 448];

static uint16_t rgb(int r, int g, int b) {
    return (uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | b >> 3);
}

/* Is the mark of that size and colour where the object is? */
static int marked(const ps2_live_world_t *w, const ps2_object_t *o, int radius, uint16_t color) {
    int px, py;
    assert(dc_live_play_native_minimap_project(&w->map_copy, o->x, o->y, &px, &py) == 0);
    for(int k = -radius; k <= radius; ++k)
        if(frame[(py + k) * 640 + px + k] != color || frame[(py + k) * 640 + px - k] != color)
            return 0;
    return 1;
}

static void draw(ps2_live_world_t *w, const char *data, int mode, const char *name) {
    dc_live_menu_t menu = {0};
    const char *folder = getenv("AOE2DC_TEXT_SHOTS");
    menu.minimap_mode = mode;
    assert(dc_live_play_render_menu_host(w, data, 0.0f, 0.0f, frame, 640, 448, 640, &menu) >= 0);
    if(folder != NULL) {
        char path[512];
        FILE *f;
        snprintf(path, sizeof path, "%s/%s.ppm", folder, name);
        f = fopen(path, "wb");
        assert(f != NULL);
        fprintf(f, "P6 640 448 255\n");
        for(int i = 0; i < 640 * 448; ++i) {
            const uint8_t c[3] = {(uint8_t)(frame[i] >> 11 << 3), (uint8_t)((frame[i] >> 5 & 63) << 2),
                                  (uint8_t)((frame[i] & 31) << 3)};
            fwrite(c, 1, 3, f);
        }
        fclose(f);
    }
}

/* 307B80: crosses, with a colour for each thing of Gaia. */
static void check_minimap(const char *data) {
    ps2_campaign_session_t *session;
    float at[2];
    ps2_live_world_t *w = field(&session, at);
    const uint16_t blue = rgb(0, 0, 255), red = rgb(255, 0, 0), white = 0xFFFF;
    ps2_object_t *relic = add(w, 0, RELIC, at, 5.0f), *wonder = add(w, 1, 0x114, at, 0.0f),
                 *villager = add(w, 1, VILLAGER, at, 14.0f), *market = add(w, 1, 0x54, at, 19.0f);
    const float over[2] = {at[0], at[1] + 5.0f};
    ps2_object_t *gold = add(w, 0, 66, over, -1.0f), *stone = add(w, 0, 102, over, 3.0f),
                 *archer = add(w, 2, ARCHER, over, 6.0f), *soldier = add(w, 1, MILITIA, over, 11.0f);
    int yes = 0, no = 0;
    ticks(w, 3);
    draw(w, data, DC_LIVE_MINIMAP_NORMAL, "minimap-normal");
    assert(marked(w, relic, 1, white) && marked(w, gold, 1, rgb(255, 199, 0)) &&
           marked(w, stone, 1, rgb(145, 145, 145)));
    assert(marked(w, wonder, 1, blue) && marked(w, villager, 1, blue) && marked(w, archer, 1, red));
    choose(w, &villager, 1);
    draw(w, data, DC_LIVE_MINIMAP_NORMAL, "minimap-selected");
    assert(marked(w, villager, 1, white));
    draw(w, data, DC_LIVE_MINIMAP_COMBAT, "minimap-combat");
    assert(!marked(w, relic, 1, white) && !marked(w, wonder, 1, blue) && marked(w, archer, 1, red) &&
           marked(w, soldier, 1, blue));
    ps2_live_world_clear_selection(w);
    for(int t = 0; t < 40; ++t) { /* idle villagers blink */
        ticks(w, 1);
        w->panel_time_ms += 50;
        memset(w->events.valid, 0, sizeof w->events.valid); /* the archer attacks */
        draw(w, data, DC_LIVE_MINIMAP_ECONOMY, "minimap-economy");
        assert(marked(w, relic, 1, white) && marked(w, market, 1, blue) &&
               !marked(w, archer, 1, red) && !marked(w, soldier, 1, blue));
        if(marked(w, villager, 1, blue)) ++yes; else ++no;
    }
    assert(yes > 5 && no > 5);
    stop(w, session);
}

/* Game Speed (331270) and Adjust Screen (1D9EEC0) of the options. */

/* Y goes to the next order when it comes up, unless a click used it. */
static void check_tap(void) {
    int waiting = 0;
    assert(!dc_live_play_tap(&waiting, 1, 1, 0, 0, 0) && !dc_live_play_tap(&waiting, 1, 0, 0, 0, 0));
    assert(dc_live_play_tap(&waiting, 0, 0, 1, 0, 0) && !dc_live_play_tap(&waiting, 0, 0, 0, 0, 0));
    assert(!dc_live_play_tap(&waiting, 1, 1, 0, 0, 0) && !dc_live_play_tap(&waiting, 1, 0, 0, 1, 0));
    assert(!dc_live_play_tap(&waiting, 1, 0, 0, 0, 0) && !dc_live_play_tap(&waiting, 0, 0, 1, 0, 0));
    assert(!dc_live_play_tap(&waiting, 1, 1, 0, 1, 0) && !dc_live_play_tap(&waiting, 0, 0, 1, 0, 0));
    assert(!dc_live_play_tap(&waiting, 1, 1, 0, 0, 0) && !dc_live_play_tap(&waiting, 0, 0, 1, 1, 0));
    /* the other button wants the next order now, and only once */
    assert(!dc_live_play_tap(&waiting, 1, 1, 0, 0, 0) && dc_live_play_tap(&waiting, 1, 0, 0, 0, 1));
    assert(!dc_live_play_tap(&waiting, 1, 0, 0, 0, 1) && !dc_live_play_tap(&waiting, 0, 0, 1, 0, 0));
    /* it came up while a window was open */
    assert(!dc_live_play_tap(&waiting, 1, 1, 0, 0, 0) && !dc_live_play_tap(&waiting, 0, 0, 0, 0, 0));
    assert(waiting == 0);
}

static void check_options(void) {
    const dc_options_t options = {40, 40, 1, DC_OPTIONS_SCROLL_INITIAL, 1, 0, 0, 0};
    static const uint32_t expected[3] = {750, 1000, 1500};
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(1, PS2_RULES_CURRENT, &session, NULL);
    dc_live_menu_t menu;
    uint32_t before;
    for(int speed = DC_GAME_SPEED_SLOW; speed <= DC_GAME_SPEED_FAST; ++speed) {
        uint32_t rest = 0, total = 0;
        for(int i = 0; i < 40; ++i) /* a second of frames of 25 ms */
            total += dc_live_play_step_ms(25, speed, &rest);
        assert(total == expected[speed + 1] * DC_LIVE_SPEED_NORMAL);
    }
    before = w->world_time_ms;
    assert(ps2_live_world_tick(w, 150) >= 0 && w->world_time_ms == before + 150);
    assert(ps2_live_world_tick(w, 5000) >= 0 &&
           w->world_time_ms == before + 150 + PS2_LIVE_TICK_MAX_MS);

    dc_live_menu_open(&menu, w, &options);
    check_pad_reach();
    assert(!failures_pad);

    menu.dialog = DC_LIVE_DIALOG_OPTIONS;
    menu.selected = 7;
    dc_live_menu_adjust(&menu, 1);
    assert(menu.options.game_speed == DC_GAME_SPEED_FAST);
    dc_live_menu_adjust(&menu, 1);
    assert(menu.options.game_speed == DC_GAME_SPEED_SLOW);
    dc_live_menu_adjust(&menu, -1);
    assert(menu.options.game_speed == DC_GAME_SPEED_FAST);
    dc_live_menu_adjust(&menu, -1);
    assert(menu.options.game_speed == DC_GAME_SPEED_NORMAL);

    menu.selected = 0; /* the instructions, over the options; hot keys need a keyboard */
    assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_INSTRUCTIONS);
    assert(menu.dialog == DC_LIVE_DIALOG_OPTIONS && menu.selected == 0);
    dc_live_menu_adjust(&menu, 1);
    menu.selected = 1;
    assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_CONTINUE);
    assert(menu.dialog == DC_LIVE_DIALOG_OPTIONS);
    menu.selected = 2;
    assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_CONTINUE);
    assert(menu.dialog == DC_LIVE_DIALOG_SCREEN && menu.selected == 0);
    dc_live_menu_move(&menu, 0, 1);
    assert(menu.selected == 1);
    dc_live_menu_move(&menu, 0, 1);
    assert(menu.selected == 3 && dc_live_menu_hit(&menu, 0x105, 0xD5) == 3);
    (void)dc_live_menu_activate(&menu);
    assert(menu.options.screen_x == -1 && menu.options.screen_y == 0);
    dc_live_menu_hold(&menu, 1, 1000);
    dc_live_menu_hold(&menu, 1, 1249);
    assert(menu.options.screen_x == -1);
    for(int i = 1; i < 60; ++i)
        dc_live_menu_hold(&menu, 1, 1000 + 250u * (uint32_t)i);
    assert(menu.options.screen_x == -DC_OPTIONS_SCREEN_LIMIT);
    dc_live_menu_back(&menu); /* Cancel */
    assert(menu.dialog == DC_LIVE_DIALOG_OPTIONS && menu.selected == 2 && menu.options.screen_x == 0);
    (void)dc_live_menu_activate(&menu);
    menu.selected = 2;
    (void)dc_live_menu_activate(&menu);
    menu.selected = 5; /* OK */
    (void)dc_live_menu_activate(&menu);
    assert(menu.dialog == DC_LIVE_DIALOG_OPTIONS && menu.options.screen_y == 1);
    dc_live_menu_back(&menu); /* the cancelled options keep it, as the original profile */
    assert(menu.dialog == DC_LIVE_DIALOG_MENU && menu.options.screen_y == 1);
    stop(w, session);
}

/* A terrain runs into its neighbours of a lower priority (3213B0): one tile
 * of water changes the eight around it and nothing else, and one of a lower
 * priority changes only itself. */
static void check_shore(const char *data_path) {
    enum { W = 640, H = 448, VIEW = 300, WATER = 1, GRASS = 0, DIRT = 6 };
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(5, PS2_RULES_CURRENT, &session, NULL);
    const int width = w->map_copy.width, cx = width / 2, cy = w->map_copy.height / 2;
    ps2_scn_tile_t *middle = &w->map_copy.tiles[cy * width + cx];
    uint16_t *plain = malloc(W * H * sizeof *plain), *mixed = malloc(W * H * sizeof *mixed);
    assert(plain != NULL && mixed != NULL);
    for(int i = 0; i < width * w->map_copy.height; ++i) {
        w->map_copy.tiles[i].terrain = GRASS;
        w->map_copy.tiles[i].elevation = 0;
        w->map_copy.tiles[i].f04 = 0;
        w->visibility_tiles[i] = UINT32_MAX;
    }
    assert(dc_live_play_render_host(w, data_path, (float)cx + 0.5f, (float)cy + 0.5f, plain, W, H, W) == 0);
    for(int pass = 0; pass < 2; ++pass) {
        /* Half sizes of the diamond that may change, and what lies inside. */
        const int half = pass == 0 ? 92 : 32;
        int inside = 0, outside = 0, sx = 0, sy = 0, n = 0;
        middle->terrain = pass == 0 ? WATER : DIRT;
        assert(dc_live_play_render_host(w, data_path, (float)cx + 0.5f, (float)cy + 0.5f, mixed, W, H, W) == 0);
        for(int y = 30; y < VIEW; ++y)
            for(int x = 0; x < W; ++x)
                if(plain[y * W + x] != mixed[y * W + x])
                    sx += x, sy += y, ++n;
        assert(n > 0);
        sx /= n;
        sy /= n;
        for(int y = 30; y < VIEW; ++y)
            for(int x = 0; x < W; ++x)
                if(plain[y * W + x] != mixed[y * W + x]) {
                    if(abs(x - sx) + 2 * abs(y - sy) <= half + 6)
                        ++inside;
                    else
                        ++outside;
                }
        assert(outside == 0);
        assert(pass == 0 ? inside > 1500 : inside > 300 && inside <= 931);
    }
    free(plain);
    free(mixed);
    stop(w, session);
}

/* The fog and the black come into a tile from its neighbours (31EEC0): every
 * pixel is as it was, under the fog or black, the middle of a tile is always
 * its own, and what the player sees does not change. */
static void check_fog_borders(const char *data_path) {
    enum { W = 640, H = 448, VIEW = 300 };
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(5, PS2_RULES_CURRENT, &session, NULL);
    const ps2_visibility_t *vis = w->visibility[w->active_player];
    const uint32_t seen = vis->owner->fog_visible_mask | vis->owner->fog_explored_mask;
    const int width = w->map_copy.width, height = w->map_copy.height;
    const int cx = width / 2, cy = height / 2;
    const size_t bytes = (size_t)width * (size_t)height * sizeof *w->visibility_tiles;
    uint16_t *all = malloc(W * H * sizeof *all), *fb = malloc(W * H * sizeof *fb);
    uint32_t *kept = malloc(bytes);
    assert(all != NULL && fb != NULL && kept != NULL);
    w->object_audio_view.map_f8ECE = 1;
    for(int sloped = 0; sloped < 2; ++sloped) {
        int dark = 0, dim = 0, lit = 0;
        for(int i = 0; i < width * height; ++i) {
            const int x = i % width;
            w->map_copy.tiles[i].terrain = 0;
            w->map_copy.tiles[i].f04 = 0;
            /* A step across the view, with the slopes the map gives it. */
            w->map_copy.tiles[i].elevation = sloped && x > cx ? 1 : 0;
            w->visibility_tiles[i] = UINT32_MAX;
        }
        assert(dc_live_play_render_host(w, data_path, (float)cx + 0.5f, (float)cy + 0.5f, all, W, H, W) == 0);
        for(int i = 0; i < width * height; ++i) {
            const int kind = (i % width * 5 + i / width * 3) % 7;
            w->visibility_tiles[i] = kind < 4 ? seen : kind < 6 ? vis->owner->fog_explored_mask : 0u;
        }
        memcpy(kept, w->visibility_tiles, bytes);
        assert(dc_live_play_render_host(w, data_path, (float)cx + 0.5f, (float)cy + 0.5f, fb, W, H, W) == 0);
        assert(memcmp(kept, w->visibility_tiles, bytes) == 0);
        for(int y = 45; y < VIEW; ++y)
            for(int x = 60; x < W - 60; ++x) { /* a unit stands at the side */
                const uint16_t p = all[y * W + x], q = fb[y * W + x];
                const uint16_t half = (uint16_t)(p >> 1 & 0x7BEF);
                if(q == p) ++lit;
                else if(q == 0) ++dark;
                else if(q == half) ++dim;
                else assert(!"neither seen, fogged nor black");
            }
        assert(lit > 20000 && dim > 20000 && dark > 10000);
        for(int dy = -3; dy <= 3 && !sloped; ++dy)
            for(int dx = -3; dx <= 3; ++dx) {
                const int x = W / 2 + (dx + dy) * 30, y = 172 + (dy - dx) * 15;
                const uint32_t flags = kept[(cy + dy) * width + cx + dx];
                const uint16_t p = all[y * W + x], q = fb[y * W + x];
                if(y < 50 || y > 290) continue;
                assert(q == (flags == seen ? p : flags != 0 ? (uint16_t)(p >> 1 & 0x7BEF) : 0));
            }
    }
    free(all);
    free(fb);
    free(kept);
    stop(w, session);
}

int main(int argc, char **argv) {
    FILE *archive = open_game(argc, argv);
    check_tap();
    check_minimap(argv[1]);
    check_shore(argv[1]);
    check_fog_borders(argv[1]);
    check_options();
    check_formation();
    check_gather();
    check_queue();
    check_monks();
    check_relic();
    check_signal();
    ps2_los_tables_release(los_tables);
    fclose(archive);
    puts("live panel tests passed");
    return 0;
}
