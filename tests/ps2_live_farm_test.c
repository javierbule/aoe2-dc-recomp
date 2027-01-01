/* The first ten minutes as somebody plays them, all by pressing on the screen: a
 * farm is chosen and worked at again, and the next age says what it waits for. */
#include "ps2_live_test_game.h"
#include "dc_live_play.h"
#include "ps2_live_help.h"

enum { FARM = 50, SPENT = 357, MILL = 68, LUMBER = 562, TOWN = 109, FEUDAL = 101 };
static const char *data;

static ps2_object_t *mine(ps2_live_world_t *w, int id) {
    for(int i = 0; i < w->registry.capacity; ++i) {
        ps2_object_t *o = w->registry.objects[i];
        if(o != NULL && o->master != NULL && o->master->id == id && o->owner == &w->players[1])
            return o;
    }
    return NULL;
}

static ps2_object_t *add(ps2_live_world_t *w, int player, int id, float x, float y) {
    ps2_object_t *o = ps2_live_world_spawn_unit(w, player, (int16_t)id, x, y, 0.0f, 2);
    assert(o != NULL);
    return o;
}

/* Where a point of the map is on the screen with the camera on `of`. */
static void at_screen(const ps2_live_world_t *w, const ps2_object_t *of, float x, float y, int *sx, int *sy) {
    float best = FLT_MAX;
    for(int py = 40; py < 420; py += 4)
        for(int px = 60; px < 580; px += 4) {
            float wx, wy;
            if(dc_live_play_pick_terrain(&w->map_copy, of->x, of->y, px, py, &wx, &wy) != 1)
                continue;
            wx = hypotf(wx - x, wy - y);
            if(wx < best) {
                best = wx;
                *sx = px;
                *sy = py;
            }
        }
    assert(best < 0.3f);
}

/* The left button, and the right one. */
static ps2_object_t *press(ps2_live_world_t *w, const ps2_object_t *of, float x, float y) {
    ps2_object_t *got;
    int sx = 0, sy = 0;
    at_screen(w, of, x, y, &sx, &sy);
    assert(dc_live_play_pick_unit_host(w, data, of->x, of->y, sx, sy, NULL, &got) >= 0);
    return got;
}

static ps2_object_t *aim(ps2_live_world_t *w, const ps2_object_t *of, float x, float y) {
    ps2_object_t *got;
    int sx = 0, sy = 0;
    at_screen(w, of, x, y, &sx, &sy);
    assert(dc_live_play_pick_order_host(w, data, of->x, of->y, sx, sy, &got) >= 0);
    return got;
}

static ps2_object_t *build(ps2_live_world_t *w, ps2_object_t *villager, int id, float x, float y) {
    ps2_object_t *made = NULL;
    const float half = id == FARM ? 0.5f : 0.0f;
    choose(w, &villager, 1);
    for(int r = 0; r < 8 && made == NULL; ++r)
        for(int dy = -r; dy <= r && made == NULL; ++dy)
            for(int dx = -r; dx <= r && made == NULL; ++dx) {
                const float px = floorf(x) + (float)dx + half, py = floorf(y) + (float)dy + half;
                if(ps2_live_world_site_clear(w, id, px, py) == 1 &&
                   ps2_live_world_place_building(w, (int16_t)id, px, py) > 0) {
                    for(int k = 0; k < 4000 && ((made = mine(w, id)) == NULL || made->state != 2); ++k)
                        ticks(w, 1);
                }
            }
    assert(made != NULL && made->state == 2);
    return made;
}

/* Every place of the farm answers, but where somebody stands. */
static void check_choose(ps2_live_world_t *w, ps2_object_t *farm, int all) {
    int got = 0, places = 0;
    for(float dy = -1.2f; dy <= 1.3f; dy += 0.6f)
        for(float dx = -1.2f; dx <= 1.3f; dx += 0.6f) {
            ps2_object_t *o = press(w, farm, farm->x + dx, farm->y + dy);
            got += o == farm;
            ++places;
        }
    printf("farm %d: %d of %d places answer\n", farm->master->id, got, places);
    assert(all ? got == places : got > 0);
    assert(press(w, farm, farm->x + 3.4f, farm->y - 3.4f) != farm);
    ps2_live_world_clear_selection(w);
    assert(ps2_live_world_select(w, farm, 0) == 1);
    ticks(w, 4);
    assert(w->selected_count == 1);
}

static void check_works(ps2_live_world_t *w, ps2_object_t *villager, ps2_object_t *farm) {
    const float food = w->players[1].resources[0];
    choose(w, &villager, 1);
    assert(aim(w, farm, farm->x + 0.6f, farm->y - 0.6f) == farm);
    assert(ps2_live_world_order(w, farm, farm->x, farm->y) > 0);
    ticks(w, 1600);
    printf("sent to the farm: %.0f more of food\n", (double)(w->players[1].resources[0] - food));
    assert(w->players[1].resources[0] > food);
}

static void walk(ps2_live_world_t *w, ps2_object_t *villager, const float to[2]) {
    choose(w, &villager, 1);
    assert(ps2_live_world_order(w, NULL, to[0], to[1]) >= 0);
    ticks(w, 500);
}

static void check_farm(ps2_live_world_t *w, const float at[2], const float to[2]) {
    ps2_object_t *villager = add(w, 1, VILLAGER, at[0], at[1]), *other, *farm, *again;
    build(w, villager, MILL, at[0] + 4, at[1]);
    farm = build(w, villager, FARM, at[0] + 8, at[1]);
    check_choose(w, farm, 0); /* its builder works at it */
    walk(w, villager, to);
    check_choose(w, farm, 1);
    check_works(w, villager, farm); /* after a walk */
    walk(w, villager, to);
    other = add(w, 1, VILLAGER, farm->x + 2.5f, farm->y); /* one that did not build it */
    check_works(w, other, farm);
    walk(w, other, to);
    check_works(w, villager, farm);
    choose(w, &villager, 1); /* until it is spent: the same press lays it again */
    assert(ps2_live_world_order(w, farm, farm->x, farm->y) > 0);
    w->players[1].resources[1] = 0;
    for(int k = 0; k < 400 && mine(w, SPENT) == NULL; ++k)
        ticks(w, 100);
    if((again = mine(w, SPENT)) != NULL) {
        const float x = again->x, y = again->y;
        walk(w, villager, to);
        choose(w, &villager, 1);
        printf("a spent farm: %s under the pointer\n", aim(w, again, x, y) == again ? "it is" : "nothing");
        assert(aim(w, again, x, y) == again);
        w->players[1].resources[1] = 500;
        assert(ps2_live_world_order(w, again, x, y) > 0);
        ticks(w, 1500);
        assert((again = mine(w, FARM)) != NULL && again->state == 2);
        assert(mine(w, SPENT) == NULL);
        check_choose(w, again, 0);
        ticks(w, 4000); /* longer than the spent one would have lasted */
        walk(w, villager, to);
        check_choose(w, again, 1);
    } else
        assert(!"the farm is not spent");
}

/* 32D400: what is in state 3 or being gathered can be chosen too. */
static void check_resources(ps2_live_world_t *w, const float at[2]) {
    static const int16_t ids[] = {66, 102, 59, 411};
    for(size_t i = 0; i < sizeof ids / sizeof ids[0]; ++i) {
        const float x = at[0] + 4.0f * (float)i, y = at[1];
        ps2_object_t *man = add(w, 1, VILLAGER, x - 1.5f, y + 1.5f), *got = NULL;
        ps2_object_t *what = add(w, 0, ids[i], x + 1.0f, y);
        ticks(w, 10);
        for(int again = 0; again < 2; ++again) {
            int found = 0;
            for(int py = 140; py < 270; py += 6)
                for(int px = 270; px < 370; px += 6) {
                    assert(dc_live_play_pick_unit_host(w, data, what->x, what->y, px, py, NULL, &got) >= 0);
                    found += got == what;
                }
            printf("resource %d, state %d: %d places\n", ids[i], what->state, found);
            assert(found > 0 && ps2_live_world_select(w, what, 0) == 1);
            ticks(w, 4);
            assert(w->selected_count == 1);
            choose(w, &man, 1);
            assert(ps2_live_world_order(w, what, what->x, what->y) > 0);
            ticks(w, 200);
        }
    }
}

static int find_age(const ps2_live_world_t *w, ps2_live_cmd_t *age) {
    ps2_live_cmd_t grid[PS2_LIVE_GRID];
    const int n = ps2_live_world_command_grid(w, 0, grid);
    for(int i = 0; i < n; ++i)
        if(grid[i].kind == PS2_LIVE_CMD_TECH && grid[i].master_id >= 101 && grid[i].master_id <= 103) {
            *age = grid[i];
            return i;
        }
    return -1;
}

static void check_age(ps2_live_world_t *w, const float at[2]) {
    static const char *const words[PS2_LANGUAGE_COUNT][3] = {
        {"two", "Mill", "Barracks"}, {"deux", "moulin", "caserne"}, {"zwei", "hle", "Kaserne"},
        {"due", "mulino", "porto"}, {"dos", "molino", "cuarteles"}};
    ps2_object_t *town = mine(w, TOWN), *villager = add(w, 1, VILLAGER, at[0], at[1]);
    dc_live_commands_t panel = {0};
    ps2_live_cmd_t age;
    int16_t waiting = -1;
    char text[1536];
    int at_button;
    assert(town != NULL);
    w->players[1].resources[0] = 2000;
    w->players[1].resources[1] = 2000;
    choose(w, &town, 1);
    at_button = find_age(w, &age);
    assert(at_button >= 0 && age.off && age.master_id == FEUDAL);
    for(int language = 0; language < PS2_LANGUAGE_COUNT; ++language) {
        assert(ps2_ui_select_language("build/disc/LANG", language) == 0);
        for(int k = 101; k <= 103; ++k) {
            ps2_live_cmd_t c = age;
            c.master_id = (int16_t)k;
            ps2_live_help_command(w, &c, 0, text, sizeof text);
            assert(strstr(text, "500") != NULL && strchr(text, '<') == NULL);
            for(int i = 0; k == 101 && i < 3; ++i)
                assert(strstr(text, words[language][i]) != NULL);
            assert(ps2_ui_text_lines(1, 0x1B0, text) <= 6);
            c.off = 0;
            ps2_live_help_command(w, &c, 0, text, sizeof text);
            assert(strchr(text, '\n') == NULL); /* lit, it is the line of the original */
        }
    }
    assert(ps2_ui_select_language("build/disc/LANG", 0) == 0);
    assert(dc_live_commands_activate(w, &panel, at_button, &waiting) == 0 && panel.notice == 3062);
    build(w, villager, LUMBER, at[0] + 4, at[1] + 4);
    build(w, villager, MILL, at[0] - 5, at[1] + 4);
    w->players[1].resources[0] = 499;
    choose(w, &town, 1);
    assert(ps2_live_world_train_unit(w, town, VILLAGER) == 1); /* 250A20: not while it trains */
    assert(find_age(w, &age) < 0);
    assert(ps2_live_world_unqueue(w, town, 0) >= 0);
    w->players[1].resources[0] = 499;
    at_button = find_age(w, &age);
    assert(at_button >= 0 && !age.off); /* with its buildings it is lit */
    panel.notice = 0;
    assert(dc_live_commands_activate(w, &panel, at_button, &waiting) == 0 && panel.notice == 3001);
    assert(ps2_live_world_research_progress(w, town, NULL, NULL) == 0);
    w->players[1].resources[0] = 500; /* the food comes with the town centre chosen */
    panel.notice = 0;
    assert(dc_live_commands_activate(w, &panel, at_button, &waiting) > 0 && panel.notice == 0);
    ticks(w, 2);
    assert(ps2_live_world_research_progress(w, town, NULL, NULL) == 1 &&
           w->players[1].resources[0] == 0.0f);
    ticks(w, 3200);
    printf("age %.0f\n", (double)w->players[1].resources[6]);
    assert(w->players[1].resources[6] == 1.0f);
}

/* 266D20: on a map with hills everything stands on the ground, also what never
 * moves; and in a game saved before that, once it is loaded. */
static void check_heights(void) {
    ps2_campaign_session_t *session;
    int high = 0;
    char message[256] = "";
    const ps2_rms_config_t map = {.map_index = 8, .map_size = 96, .player_count = 2, .player_civ = 1, .ai_civ = 13,
                                  .population = 75, .rules = PS2_RULES_CURRENT, .seed = 77}; /* highland */
    ps2_live_world_t *w;
    session = ps2_rms_generate_session(&map, los_tables, message, sizeof message);
    assert(session != NULL);
    w = ps2_live_world_create_consuming(session, elf_path);
    assert(w != NULL);
    for(int pass = 0; pass < 2; ++pass) {
        for(int i = 0; i < w->registry.capacity; ++i) {
            ps2_object_t *o = w->registry.objects[i];
            if(o == NULL || o->master == NULL || o->tile == NULL || o->f1C != NULL)
                continue;
            if(pass == 1 && o->pool_type == 0x46)
                continue;
            assert(o->z >= (float)o->tile->elevation - 0.01f && o->z <= (float)o->tile->elevation + 1.01f);
            high += o->z > 1.0f;
            if(pass == 0)
                o->z = 0.0f;
        }
        assert(high > 100);
        if(pass == 0) {
            high = 0;
            assert(ps2_live_world_restore_heights(w) == 1);
        }
    }
    printf("%d things on the hills, each at its height\n", high);
    stop(w, session);
}

int main(int argc, char **argv) {
    FILE *archive = open_game(argc, argv);
    ps2_campaign_session_t *session;
    ps2_live_world_t *w;
    float at[2], to[2];
    data = argv[1];
    for(int k = 0; k < 3; ++k) {
        w = start(77, PS2_RULES_CURRENT, &session, NULL);
        ticks(w, 20);
        w->players[1].resources[1] = 2000;
        find_field(w, 12.0f, at, to);
        if(k == 0)
            check_farm(w, at, to);
        else if(k == 1)
            check_resources(w, at);
        else
            check_age(w, at);
        stop(w, session);
    }
    check_heights();
    ps2_los_tables_release(los_tables);
    fclose(archive);
    printf("live farm tests passed\n");
    return 0;
}
