/* The texts of a running game: none over another, none cut, none out of its
 * place, in the five languages of the disc and with the longest contents.
 * With AOE2DC_TEXT_SHOTS=folder it also writes the screens as PPM files. */
#include "dc_labels.h"
#include "ps2_live_test_game.h"
#include "dc_live_help.h"
#include "dc_live_play.h"
#include "ps2_live_help.h"

enum { WIDTH = 640, HEIGHT = 448, VIEW_TOP = 0x29, VIEW_BOTTOM = 0x12F, PANEL_RIGHT = 0x194, LINES = 512 };

static uint16_t frame[WIDTH * HEIGHT], marked[WIDTH * HEIGHT];
static ps2_ui_text_probe_t lines[LINES];
static int split[LINES]; /* the line ends inside a word */
static char texts[LINES][96];
static int line_count, problems, scenes, language, first_language, last_language = PS2_LANGUAGE_COUNT;
static const char *data_path;
static float view_x, view_y;

static void keep_line(const ps2_ui_text_probe_t *line) {
    size_t n = line->length, first = 0;
    assert(line_count < LINES);
    while(first < n && line->text[first] == ' ')
        ++first;
    while(n > first && (line->text[n - 1] == ' ' || line->text[n - 1] == '\n'))
        --n;
    if(n == first)
        return;
    split[line_count] = line->box_w > 0 && n == line->length && line->text[n - 1] != '-' &&
                        strchr(" \r\n", line->text[n]) == NULL;
    lines[line_count] = *line;
    if(line->font == 5) /* the letters of font 4, 10 apart */
        lines[line_count].h = ps2_ui_font_height(4);
    { /* A window can draw on a part of the frame; what it clips is not seen. */
        const ptrdiff_t at = line->surface->pixels - frame;
        const int left = (int)(at % WIDTH), top = (int)(at / WIDTH);
        ps2_ui_text_probe_t *l = &lines[line_count];
        assert(line->surface->stride == WIDTH);
        l->x += left;
        l->y += top;
        l->box_x += left;
        l->box_y += top;
        if(l->y < top) {
            l->h -= top - l->y;
            l->y = top;
        }
        if(l->y + l->h > top + line->surface->height)
            l->h = top + line->surface->height - l->y;
        if(l->h <= 0)
            return;
        if(l->x < left || l->x + l->w > left + line->surface->width)
            l->cut = 1;
    }
    if(n > sizeof texts[0] - 1)
        n = sizeof texts[0] - 1;
    memcpy(texts[line_count], line->text + first, n - first);
    texts[line_count][n - first] = '\0';
    ++line_count;
}

static void problem(const char *scene, const char *what, int a, int b) {
    ++problems;
    printf("%s, %s: %s: \"%s\" (%d,%d %dx%d in %d,%d %dx%d)", ps2_ui_language_code(language), scene,
           what, texts[a], lines[a].x, lines[a].y, lines[a].w, lines[a].h, lines[a].box_x,
           lines[a].box_y, lines[a].box_w, lines[a].box_h);
    if(b >= 0)
        printf(" and \"%s\" (%d,%d %dx%d)", texts[b], lines[b].x, lines[b].y, lines[b].w, lines[b].h);
    putchar('\n');
}

static void shot(const char *scene) {
    const char *folder = getenv("AOE2DC_TEXT_SHOTS");
    char path[512];
    FILE *f;
    if(folder == NULL)
        return;
    snprintf(path, sizeof path, "%s/%s-%s.ppm", folder, scene, ps2_ui_language_code(language));
    f = fopen(path, "wb");
    assert(f != NULL);
    fprintf(f, "P6\n%d %d\n255\n", WIDTH, HEIGHT);
    for(int i = 0; i < WIDTH * HEIGHT; ++i) {
        const uint16_t p = frame[i];
        const uint8_t rgb[3] = {(uint8_t)((p >> 11) * 255 / 31), (uint8_t)(((p >> 5) & 63) * 255 / 63),
                                (uint8_t)((p & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

/* game: the lines are those of the game screen and not of a window on it. */
static void check(const char *scene, int game, int first) {
    ++scenes;
    for(int i = first; i < line_count; ++i) {
        const ps2_ui_text_probe_t *a = &lines[i];
        if(a->x < 0 || a->y < 0 || a->x + a->w > WIDTH || a->y + a->h > HEIGHT)
            problem(scene, "out of the screen", i, -1);
        if(dc_label_foreign(texts[i]))
            problem(scene, "names the PlayStation 2", i, -1);
        if(split[i])
            problem(scene, "a word split", i, -1);
        if(a->cut)
            problem(scene, "cut", i, -1);
        if(game && a->y < VIEW_TOP && a->box_x == 0x1BC) { /* the age, between its bars */
            if(a->x < 0x1B0 || a->x + a->w > 0x24A)
                problem(scene, "out of its frame", i, -1);
        } else if(a->box_w > 0 && a->w > a->box_w)
            problem(scene, "wider than its place", i, -1);
        if(game && ((a->y < VIEW_TOP && a->y + a->h > VIEW_TOP) ||
                    (a->y < VIEW_BOTTOM && a->y + a->h > VIEW_BOTTOM)))
            problem(scene, "over the edge of the view", i, -1);
        if(game && a->y >= VIEW_BOTTOM && a->x < PANEL_RIGHT && a->x + a->w > PANEL_RIGHT)
            problem(scene, "on the minimap", i, -1);
        for(int j = first; j < i; ++j) {
            const ps2_ui_text_probe_t *b = &lines[j];
            /* The last rows of a line only have the tails of some letters. */
            if(a->x < b->x + b->w && b->x < a->x + a->w && a->y + 3 < b->y + b->h &&
               b->y + 3 < a->y + a->h)
                problem(scene, "over another", i, j);
        }
    }
}

static void begin(void) {
    line_count = 0;
    ps2_ui_text_probe = keep_line;
}

static void finish(const char *scene, int game, int rc) {
    ps2_ui_text_probe = NULL;
    assert(rc == 0);
    check(scene, game >= 0, game >= 0 ? 0 : -game - 1);
}

static void draw(ps2_live_world_t *w, const char *scene) {
    begin();
    finish(scene, 1, dc_live_play_render_host(w, data_path, view_x, view_y, frame, WIDTH, HEIGHT, WIDTH));
}

static void draw_menu(ps2_live_world_t *w, const char *scene, dc_live_menu_t *menu) {
    int under = 0;
    if(menu->dialog != DC_LIVE_DIALOG_NONE) { /* its picture hides those of the game */
        begin();
        finish("under a window", 0, dc_live_play_render_host(w, data_path, view_x, view_y, frame, WIDTH,
                                                             HEIGHT, WIDTH));
        under = line_count;
    }
    begin();
    finish(scene, menu->dialog == DC_LIVE_DIALOG_NONE ? 1 : -under - 1,
           dc_live_play_render_menu_host(w, data_path, view_x, view_y, frame, WIDTH, HEIGHT, WIDTH, menu));
}

/* With the pointer and its help. The panel of the whole help hides what there
 * was under it: only its own lines count then. */
static int draw_view(ps2_live_world_t *w, const char *scene, const dc_live_view_host_t *view) {
    int rc, first = 0;
    begin();
    rc = dc_live_play_render_view_host(w, data_path, view_x, view_y, frame, WIDTH, HEIGHT, WIDTH, view);
    ps2_ui_text_probe = NULL;
    assert(rc == 0);
    for(int i = 0; i < line_count; ++i) /* it draws twice to know the panel */
        if(i > 0 && lines[i].y < VIEW_TOP && lines[i].box_w == 0 && lines[i].x == 50)
            first = i;
    for(int i = first; view->whole && i < line_count; ++i)
        if(lines[i].box_x == 0xF8 && lines[i].box_w == 384) {
            check(scene, 1, i);
            for(int k = i; k < line_count; ++k)
                if(lines[k].box_x != 0xF8 || lines[k].y + lines[k].h > VIEW_BOTTOM - 8)
                    problem(scene, "out of the panel of the help", k, -1);
            return 1;
        }
    check(scene, 1, first);
    return 0;
}

static void clear_texts(ps2_live_world_t *w) {
    w->instruction_text[0] = w->instruction_extra[0][0] = w->instruction_extra[1][0] = '\0';
    memset(w->instruction_left_ms, 0, sizeof w->instruction_left_ms);
    memset(w->chat_left_ms, 0, sizeof w->chat_left_ms);
}

/* The bar on top with every age, with big numbers and with alerts. */
static void check_bar(ps2_live_world_t *w) {
    static const float amounts[] = {0.0f, 1200.0f, 99999.0f};
    ps2_object_player_t *p = &w->players[w->active_player];
    ps2_live_alert_icon_t alerts[5] = {{.picture = -1, .frame = 1, .player = 2}, {.picture = -1, .frame = 1, .player = 2},
                                       {.picture = -1, .frame = 1, .player = 2}, {.picture = -1, .frame = 1, .player = 2},
                                       {.picture = -1, .frame = 1, .player = 2}};
    float kept[4];
    memcpy(kept, p->resources, sizeof kept);
    for(int age = 0; age < 4; ++age)
        for(int k = 0; k < 3; ++k) {
            char scene[64];
            p->resources[6] = (float)age;
            for(int r = 0; r < 4; ++r)
                p->resources[r] = amounts[k];
            p->resources[32] = k == 0 ? 75.0f : 200.0f;
            p->resources[11] = k == 0 ? 4.0f : 200.0f;
            snprintf(scene, sizeof scene, "bar age %d amount %.0f", age, amounts[k]);
            draw(w, scene);
            if(age == 1 && k == 2)
                shot("bar");
        }
    begin();
    finish("alerts", 1, dc_live_play_render_alerts_host(w, data_path, view_x, view_y, frame, WIDTH, HEIGHT,
                                                        WIDTH, alerts, 5));
    shot("alerts");
    for(int i = 0; i < line_count; ++i)
        assert(lines[i].x + lines[i].w <= 0x1B3 || lines[i].y >= VIEW_TOP);
    memcpy(p->resources, kept, sizeof kept);
    p->resources[6] = 0.0f;
}

/* Every notice alone, eight of them together and a row of long ones. */
static void check_notices(ps2_live_world_t *w) {
    static const int notices[] = {3018, 3030, 3047, 3049, 3050, 3058, 3063, 3086, 3087, 3093};
    dc_live_menu_t counts = {.dialog = DC_LIVE_DIALOG_NONE, .show_building_counts = 1};
    enum { COUNT = sizeof notices / sizeof notices[0] };
    clear_texts(w);
    for(int i = 0; i < COUNT; ++i) {
        clear_texts(w);
        assert(ps2_live_world_record_message(w, ps2_ui_string((unsigned)notices[i])) == 0);
        draw_menu(w, "notice", &counts);
    }
    for(int i = 0; i < 9; ++i)
        assert(ps2_live_world_record_message(w, ps2_ui_string((unsigned)notices[i % COUNT])) == 0);
    draw_menu(w, "notices", &counts);
    shot("notices");
    clear_texts(w);
}

/* The notices of what was done or could not be, and their pictures. */
static void check_done(ps2_live_world_t *w) {
    static const int notices[] = {3007, 3008, 3010, 3011, 3051, 3065, 3066, 3088, 3094, 3098, 3099};
    const ps2_object_player_t *p = &w->players[w->active_player];
    const ps2_object_master_t *house = p->master[70], *castle = p->master[82], *man = p->master[74];
    const ps2_live_alert_icon_t alerts[5] = {
        {0xC612, house->f44 + house->f170, -1}, {0xC62A, man->f44, w->active_player},
        {0xC612, castle->f44 + castle->f170, -1}, {0xC629, 6, w->active_player}, {-1, 3, 2}};
    clear_texts(w);
    for(size_t i = 0; i < sizeof notices / sizeof notices[0]; ++i) {
        clear_texts(w);
        assert(ps2_live_world_record_message(w, ps2_ui_string((unsigned)notices[i])) == 0);
        draw(w, "done notice");
    }
    for(unsigned id = 3036; id <= 3038; ++id) {
        char name[128], text[256];
        ps2_live_world_player_name(w, 2, name, sizeof name);
        snprintf(text, sizeof text, ps2_ui_string(id), name);
        clear_texts(w);
        assert(ps2_live_world_record_message(w, text) == 0);
        draw(w, "age notice");
    }
    begin();
    finish("done", 1, dc_live_play_render_alerts_host(w, data_path, view_x, view_y, frame, WIDTH, HEIGHT,
                                                      WIDTH, alerts, 5));
    shot("done");
    clear_texts(w);
}

/* What the buttons wait for and the warning when a building does not fit. */
static void check_prompts(void) {
    static const int prompts[] = {3092, 0xC01, 0xBE5, 0xBFF, 0xC00, 3053, 3094, 0xBE3, 0xBE4, 0xC0C,
                                  0xC19, 3088, 3001, 3002, 3003, 3004, 3046};
    for(int id = 11300; id <= 11302; ++id) { /* the years left of a wonder or the relics */
        char text[128];
        snprintf(text, sizeof text, ps2_ui_string((unsigned)id), 9999);
        if(ps2_ui_text_width(1, text) > 198) {
            printf("%s: clock %d is wider than its place\n", ps2_ui_language_code(language), id);
            ++problems;
        }
    }
    for(size_t i = 0; i < sizeof prompts / sizeof prompts[0]; ++i)
        if(ps2_ui_text_width(1, ps2_ui_string((unsigned)prompts[i])) > WIDTH - 16) {
            printf("%s: prompt %d is wider than the view\n", ps2_ui_language_code(language), prompts[i]);
            ++problems;
        }
}

/* Windows of the menu, with each of their rows chosen. */
static void check_windows(ps2_live_world_t *w) {
    static const struct { int dialog, rows; const char *name; } windows[] = {
        {DC_LIVE_DIALOG_MENU, 9, "menu"}, {DC_LIVE_DIALOG_OBJECTIVES, 3, "objectives"},
        {DC_LIVE_DIALOG_QUIT, 2, "quit"}, {DC_LIVE_DIALOG_TIME, 1, "time"},
        {DC_LIVE_DIALOG_MESSAGES, 1, "messages"}, {DC_LIVE_DIALOG_RESTART, 2, "restart"},
        {DC_LIVE_DIALOG_OPTIONS, 1, "options"}, {DC_LIVE_DIALOG_SCREEN, 8, "screen position"},
        {DC_LIVE_DIALOG_SAVE_OPTIONS, 2, "save options"}, {DC_LIVE_DIALOG_SAVE_FAILED, 1, "not saved"},
        {DC_LIVE_DIALOG_VIDEO, 2, "resolution"},
        {DC_LIVE_DIALOG_MEMORY, 1, "memory"},
        {DC_LIVE_DIALOG_DIPLOMACY, 1, "diplomacy"}, {DC_LIVE_DIALOG_GROUPING, 1, "grouping"},
        {DC_LIVE_DIALOG_SHORTCUTS, 24, "shortcuts"}};
    for(size_t i = 0; i < sizeof windows / sizeof windows[0]; ++i)
        for(int row = 0; row < windows[i].rows; ++row) {
            dc_live_menu_t menu;
            dc_options_t options;
            memset(&menu, 0, sizeof menu);
            memset(&options, 0, sizeof options);
            options.sound_volume = options.music_volume = options.scroll_speed = 100;
            dc_live_menu_open(&menu, w, &options);
            menu.dialog = windows[i].dialog;
            menu.selected = row;
            menu.save_text = 50118;
            menu.played_ms = 359999000u;
            if(menu.dialog == DC_LIVE_DIALOG_OPTIONS)
                for(int speed = DC_GAME_SPEED_SLOW; speed <= DC_GAME_SPEED_FAST; ++speed) {
                    menu.options.game_speed = speed;
                    draw_menu(w, "speed", &menu);
                }
            for(size_t k = 0; k < sizeof menu.shortcut_enabled / sizeof menu.shortcut_enabled[0]; ++k)
                menu.shortcut_enabled[k] = 1;
            if(menu.dialog == DC_LIVE_DIALOG_VIDEO || (menu.dialog == DC_LIVE_DIALOG_SCREEN && row == 7))
                for(menu.options.video = DC_VIDEO_COUNT - 1; menu.options.video > 0; --menu.options.video) {
                    menu.video_left = 10;
                    draw_menu(w, windows[i].name, &menu);
                }
            draw_menu(w, windows[i].name, &menu);
            if(menu.dialog == DC_LIVE_DIALOG_SCREEN && (row == 0 || row == 5 || row == 6)) { /* its labels fit */
                static const unsigned labels[3] = {0x260E, 4001, 4002};
                static const int centers[3] = {0x140, 0xF0, 0x190};
                const int k = row == 0 ? 0 : row - 4;
                const int half = ps2_ui_text_width(2, ps2_ui_string(labels[k])) / 2 + 4;
                assert(dc_live_menu_hit(&menu, centers[k] - half, k == 0 ? 0x80 : 0x134) == row &&
                       dc_live_menu_hit(&menu, centers[k] + half, k == 0 ? 0x80 : 0x134) == row);
            }
            if(row == 0)
                shot(windows[i].name);
        }
    { /* paying tributes, and the list of stances of the second player open */
        dc_live_menu_t menu;
        dc_options_t options;
        memset(&menu, 0, sizeof menu);
        memset(&options, 0, sizeof options);
        dc_live_menu_open(&menu, w, &options);
        menu.dialog = DC_LIVE_DIALOG_DIPLOMACY;
        menu.diplomacy.market = 1;
        menu.diplomacy.rate = 0.3f;
        for(int k = 0; k < 4; ++k)
            menu.diplomacy.have[k] = 99999.0f;
        for(int i = 0; i < menu.player_count; ++i)
            for(int k = 0; k < 4; ++k)
                menu.diplomacy.tribute[i][k] = menu.diplomacy.self[i] ? 0.0f : 1000.0f;
        menu.diplomacy.popup = -1;
        draw_menu(w, "tributes", &menu);
        shot("tributes");
        menu.diplomacy.popup = 1;
        draw_menu(w, "stances", &menu);
    }
    for(int outcome = -1; outcome <= 1; outcome += 2) {
        w->outcome = outcome;
        draw(w, outcome > 0 ? "won" : "lost");
        shot(outcome > 0 ? "won" : "lost");
    }
    w->outcome = 0;
}

/* Every unit and building chosen, with both widths of the panel, and the name
 * of each of its buttons. */
static void check_objects(ps2_live_world_t *w, const float at[2], int drawn) {
    for(int id = 0; id < PS2_OBJECT_MASTER_LIMIT; ++id) {
        const ps2_object_master_t *m = w->players[1].master[id];
        ps2_object_t *o;
        dc_live_commands_t view = {0};
        ps2_live_cmd_t buttons[DC_LIVE_COMMAND_PAGE_SIZE];
        char scene[64];
        int total = 0;
        if(m == NULL || m->genie_def == NULL || (m->type != 70 && m->type != 80) || m->f44 < 0)
            continue;
        o = ps2_live_world_spawn_unit(w, 1, (int16_t)id, at[0], at[1], 0.0f, 2);
        if(o == NULL)
            continue;
        if((ps2_live_world_select(w, o, 0) > 0 || w->selected_count == 1) && drawn) {
            for(int wide = 0; wide < 2; ++wide) {
                snprintf(scene, sizeof scene, "object %d%s", id, wide ? " wide" : "");
                begin();
                finish(scene, 1, dc_live_play_render_panel_host(w, data_path, view_x, view_y, frame, WIDTH,
                                                                HEIGHT, WIDTH, wide, -1));
                if(id == VILLAGER || id == 109 || id == 76 || id == 301)
                    shot(scene);
            }
            for(int whole = 0; whole < 2; ++whole) /* the portrait, the points and the rows */
                for(int k = 0; k < 5; ++k) {
                    const dc_live_view_host_t view = {.cursor_x = 0xE3 + (k == 1 ? 0x40 : 0x12),
                        .cursor_y = 0x133 + (k < 2 ? 0x25 : 0x44 + 20 * (k - 2)), .whole = whole};
                    if(m->unit_class != 4 && m->unit_class != 3 && m->unit_class != 0x12 && id != 13 && k > 1)
                        continue;
                    snprintf(scene, sizeof scene, "object %d part %d%s", id, k, whole ? " whole" : "");
                    draw_view(w, scene, &view);
                    if(k == 2 && whole && id == 109)
                        shot("part");
                }
            for(int page = 0; page < PS2_LIVE_PANELS; ++page) {
            if(page > 0 && (page == PS2_LIVE_PANEL_MORE ? id != 45 && id != 84 : id != VILLAGER))
                continue;
            view = (dc_live_commands_t){.page = page};
            assert((total = dc_live_commands_list(w, &view, buttons)) >= 0);
            for(int k = 0; k < total && k < 40; ++k) {
                int before = view.cursor;
                snprintf(scene, sizeof scene, "object %d page %d button %d", id, page, k);
                begin();
                finish(scene, 1, dc_live_play_render_commands_host(w, data_path, view_x, view_y, frame, WIDTH,
                                                                   HEIGHT, WIDTH, &view));
                if(id == VILLAGER && k == 0)
                    shot("button");
                {
                    const dc_live_view_host_t help = {.cursor_x = 320, .cursor_y = 200, .whole = 1,
                                                      .commands = &view};
                    snprintf(scene, sizeof scene, "object %d page %d button %d whole", id, page, k);
                    if(!draw_view(w, scene, &help) && buttons[before].kind != PS2_LIVE_CMD_LABEL)
                        problem(scene, "no whole help", 0, -1);
                    if((id == VILLAGER && k == 0) || (id == 87 && k == 0) || (id == 109 && k == 1) || (id == 12 && k == 0))
                        shot(id == VILLAGER ? "whole" : id == 87 ? "whole archer" : id == 12 ? "whole barracks"
                                                                                  : "whole town");
                }
                if(dc_live_commands_move(w, &view, 1) < 0 || view.cursor == before)
                    break;
            }
            }
        }
        assert(ps2_live_world_kill_selected(w) >= 0);
        ps2_live_world_clear_selection(w);
        ticks(w, 1);
    }
}

/* What a button waits for, on the picture, and the soldiers of a formation. */
static void check_targets(ps2_live_world_t *w, const float at[2]) {
    static const int ids[] = {MONK, MONK, 12, 12, 0x11E};
    static const int16_t modes[] = {DC_LIVE_TARGET_HEAL, DC_LIVE_TARGET_CONVERT, DC_LIVE_TARGET_GATHER,
                                    DC_LIVE_TARGET_SIGNAL, -1};
    static const char *const names[] = {"heal", "convert", "gather", "signal", "relic"};
    ps2_object_t *men[4];
    dc_live_commands_t view = {.selected_id = -1};
    for(int i = 0; i < 5; ++i) {
        ps2_object_t *o = ps2_live_world_spawn_unit(w, 1, (int16_t)ids[i], at[0], at[1], 0.0f, 2);
        assert(o != NULL);
        choose(w, &o, 1);
        begin();
        finish(names[i], 1, dc_live_play_render_build_host(w, data_path, view_x, view_y, frame, WIDTH, HEIGHT,
                                                           WIDTH, modes[i], 32, 340));
        shot(names[i]);
        assert(ps2_live_world_kill_selected(w) >= 0);
        ps2_live_world_clear_selection(w);
        ticks(w, 1);
    }
    for(int i = 0; i < 4; ++i)
        men[i] = ps2_live_world_spawn_unit(w, 1, MILITIA, at[0] + (float)i, at[1], 0.0f, 2);
    choose(w, men, 4);
    assert(ps2_live_world_formation_selected(w, 7) >= 1);
    view.selected_id = w->selected_ids[0];
    view.player = w->active_player;
    for(view.page = 0; view.page < 3; ++view.page) {
        char scene[32];
        snprintf(scene, sizeof scene, "formation %d", view.page);
        begin();
        finish(scene, 1, dc_live_play_render_commands_host(w, data_path, view_x, view_y, frame, WIDTH, HEIGHT,
                                                           WIDTH, &view));
        shot(scene);
    }
    for(int i = 0; i < 4; ++i) {
        choose(w, &men[i], 1);
        assert(ps2_live_world_kill_selected(w) >= 0);
    }
    ps2_live_world_clear_selection(w);
    ticks(w, 1);
}

/* The clock of the marks: the game takes that of the console. */
static int32_t clock_ms = 1000;
static int mark_clock(void *context, int32_t *timestamp) {
    (void)context;
    *timestamp = clock_ms;
    return 1;
}

/* The buttons and counters of the screen, what the pointer can be on, the
 * statistics beside everything else and the review of old messages. */
static void check_help(ps2_live_world_t *w, const float at[2]) {
    static const int16_t places[][2] = {{0x25E, 0x12}, {0x1A0, 0x150}, {0x250, 0x150}, {0x1A0, 0x190},
        {0x250, 0x190}, {0x1D0, 0x1A0}, {0x230, 0x1A0}, {20, 25}, {100, 25}, {180, 25}, {260, 25},
        {340, 25}, {0x1FD, 0x170}};
    static const int orders[] = {DC_LIVE_TARGET_UNLOAD, DC_LIVE_TARGET_PATROL, DC_LIVE_TARGET_GUARD,
                                 DC_LIVE_TARGET_FOLLOW, DC_LIVE_TARGET_GATHER, DC_LIVE_TARGET_SIGNAL, DC_LIVE_TARGET_REPAIR};
    ps2_object_t *units[2];
    char scene[64];
    clear_texts(w);
    for(size_t i = 0; i < sizeof places / sizeof places[0]; ++i)
        for(int whole = 0; whole < 2; ++whole) {
            const dc_live_view_host_t v = {.cursor_x = places[i][0], .cursor_y = places[i][1], .whole = whole};
            snprintf(scene, sizeof scene, "place %d%s", (int)i, whole ? " whole" : "");
            if(draw_view(w, scene, &v) != whole)
                problem(scene, "no whole help", 0, -1);
            if(i == 0 || i == 12)
                shot(scene);
        }
    /* All the texts of the pointer, at the foot of the view or replaced. */
    for(unsigned id = 3800; id < 3970; ++id) {
        const char *text = ps2_ui_string(id);
        if(text[0] != '\0' && ps2_ui_text_lines(1, 0x1B0, text) > 3) {
            printf("%s: help %u takes more than three lines\n", ps2_ui_language_code(language), id);
            ++problems;
        }
        if(dc_label_foreign(text)) {
            printf("%s: help %u names the PlayStation 2\n", ps2_ui_language_code(language), id);
            ++problems;
        }
    }
    units[0] = ps2_live_world_spawn_unit(w, 1, VILLAGER, at[0], at[1], 0.0f, 2);
    units[1] = ps2_live_world_spawn_unit(w, 1, HOUSE, at[0], at[1] + 3.0f, 0.0f, 2);
    assert(units[0] != NULL && units[1] != NULL);
    choose(w, units, 1);
    units[1]->hitpoints -= 9.0f;
    for(size_t i = 0; i < sizeof orders / sizeof orders[0]; ++i) {
        const dc_live_view_host_t v = {.cursor_x = 300, .cursor_y = 200, .order = orders[i]};
        snprintf(scene, sizeof scene, "order %d", -orders[i]);
        draw_view(w, scene, &v);
    }
    {
        const dc_live_view_host_t v = {.cursor_x = 300, .cursor_y = 200, .target = units[1], .menu_lit = 1};
        draw_view(w, "repair", &v);
        shot("repair");
    }
    {
        const dc_live_view_host_t v = {.cursor_x = 300, .cursor_y = 350, .paused = 1};
        draw_view(w, "paused", &v);
        shot("paused");
    }
    { /* the flag of the gather point and the mark of an order */
        const dc_live_view_host_t v = {.cursor_x = 300, .cursor_y = 90};
        ps2_object_t *barracks = ps2_live_world_spawn_unit(w, 1, 12, at[0] - 3.0f, at[1] + 3.0f, 0.0f, 2);
        assert(barracks != NULL);
        w->effect_emission_view.clock = mark_clock;
        choose(w, &barracks, 1);
        assert(ps2_live_world_order(w, NULL, at[0] + 3.0f, at[1]) > 0);
        assert(ps2_live_world_update_gather_flag(w) == 1);
        assert(ps2_live_world_emit_command_marker(w, 0xB91, 0, -1, at[0] - 1.0f, at[1] - 3.0f, 1) == 1);
        clock_ms += 400;
        ticks(w, 2);
        draw_view(w, "flag", &v);
        shot("flag");
        memcpy(marked, frame, sizeof marked);
        clock_ms += 1000; /* its six pictures are over: the frame changes */
        draw_view(w, "flag", &v);
        assert(memcmp(marked, frame, sizeof marked) != 0);
        assert(ps2_live_world_kill_selected(w) >= 0);
        ps2_live_world_clear_selection(w);
        assert(ps2_live_world_update_gather_flag(w) == 1);
    }
    ps2_live_world_clear_selection(w);
    for(int k = 0; k < 24; ++k) /* some of every kind */
        assert(ps2_live_world_spawn_unit(w, 1, (int16_t[]){VILLAGER, 0x7C, 0xDA, 0xD8, 0x162, 0xD6, 0xDE,
                   0xD4, 0x38, 0x250, 13, 128, MILITIA, ARCHER, RAM, 539, 39, SCOUT, MONK, 0x7A, 0x7B,
                   0x78, 0x9C, 0x76}[k], at[0] + (float)(k % 6), at[1] + (float)(k / 6), 0.0f, 2) != NULL);
    for(int i = 1; i <= 2; ++i)
        w->scores[i].total = 9000 + i;
    for(int busy = 0; busy < 3; ++busy) {
        if(busy > 0)
            for(int i = 0; i < 9; ++i)
                assert(ps2_live_world_record_message(w, ps2_ui_string(i & 1 ? 3047 : 3063)) == 0);
        if(busy > 1)
            snprintf(w->instruction_text, sizeof w->instruction_text, "%s", ps2_ui_string(44015));
        for(int mode = 0; mode < 3; ++mode) {
            const dc_live_view_host_t v = {.cursor_x = 300, .cursor_y = 200, .stats = 1, .minimap_mode = mode,
                                           .order = DC_LIVE_TARGET_SIGNAL};
            snprintf(scene, sizeof scene, "statistics %d busy %d", mode, busy);
            draw_view(w, scene, &v);
            shot(scene);
        }
    }
    { /* every work at once: more lines than the view has at their distance */
        ps2_live_stat_t rows[13];
        uint16_t color[PS2_SCN_MAX_PLAYERS] = {0};
        ps2_surface_t surface = {frame, WIDTH, WIDTH, HEIGHT};
        for(int clocks = 0; clocks < 2; ++clocks) {
            const dc_live_help_view_t v = {0, VIEW_TOP + 40 * clocks, WIDTH, VIEW_BOTTOM, 0};
            memset(frame, 0, sizeof frame);
            for(int i = 0; i < 13; ++i) {
                rows[i].player = -1;
                snprintf(rows[i].text, sizeof rows[i].text, ps2_ui_string(i == 12 ? 20523u : 20503u + (unsigned)i), 200);
            }
            begin();
            dc_live_stats_draw(rows, 13, PS2_LIVE_STATS_ECONOMY, &surface, &v, color);
            finish("every work", 1, line_count == 13 ? 0 : -1);
        }
        shot("every work");
    }
    clear_texts(w);
    {
        const dc_live_view_host_t v = {.cursor_x = 300, .cursor_y = 200,
                                       .review = ps2_live_help_review(w, -1, -1) + 1};
        assert(v.review > 0);
        draw_view(w, "review", &v);
        shot("review");
    }
    {
        ps2_object_t *many[4];
        for(int k = 0; k < 4; ++k)
            many[k] = ps2_live_world_spawn_unit(w, 1, k == 3 ? 0x11E : MILITIA, at[0] + (float)k, at[1], 0.0f, 2);
        choose(w, many, 4);
        for(int whole = 0; whole < 2; ++whole) {
            const dc_live_view_host_t v = {.cursor_x = 0xE3 + 20, .cursor_y = 0x133 + 20, .whole = whole};
            draw_view(w, whole ? "several whole" : "several", &v);
            shot(whole ? "several whole" : "several");
        }
    }
    ps2_live_world_clear_selection(w);
}

/* The instructions of the campaigns, as many at once as the scenario puts,
 * with notices under them. */
static void check_missions(ps2_live_world_t *w, ps2_campaign_session_t *game) {
    int shown = 0, longest = 0;
    for(int c = 0; c < 9; ++c) {
        ps2_campaign_info_t info;
        ps2_campaign_record_t rec;
        char message[256];
        if(ps2_func_188C20(&info, c) != 1)
            continue;
        memset(&rec, 0, sizeof rec);
        ps2_func_342900(&rec, &info);
        rec.unlocked = (int)info.count;
        memset(rec.status, 2, sizeof rec.status);
        for(int s = 0; s < (int)info.count; ++s) {
            ps2_campaign_session_t *mission =
                ps2_campaign_session_load(&rec, s, los_tables, message, sizeof message);
            const ps2_scn_triggers_t *all;
            const int32_t kept = game->campaign_resource;
            assert(mission != NULL);
            all = &mission->world->triggers;
            game->campaign_resource = 1;
            for(language = first_language; language < last_language; ++language) {
                assert(ps2_ui_select_language("build/disc/LANG", language) == 0);
                clear_texts(w);
                for(int i = 0; i < all->count; ++i)
                    for(int e = 0; e < all->triggers[i].effect_count; ++e) {
                        const ps2_scn_effect_t *f = &all->triggers[i].effects[e];
                        const char *text;
                        char scene[64];
                        int slot, count;
                        if(f->type != 20)
                            continue;
                        text = f->param[10] > 0 ? ps2_ui_string((unsigned)f->param[10]) : "";
                        if(text[0] == '\0')
                            text = f->text != NULL ? f->text : "";
                        slot = f->param[22] > 0 && f->param[22] < 3 ? f->param[22] : 0;
                        snprintf(slot == 0 ? w->instruction_text : w->instruction_extra[slot - 1],
                                 512, "%s", text);
                        memset(w->chat_left_ms, 0, sizeof w->chat_left_ms);
                        for(int k = 0; k < 4; ++k)
                            assert(ps2_live_world_record_message(w, ps2_ui_string(3047)) == 0);
                        snprintf(scene, sizeof scene, "mission %d-%d trigger %d", c + 1, s + 1, i);
                        draw(w, scene);
                        ++shown;
                        count = ps2_ui_text_lines(1, 0x1A4, text);
                        if(count > longest) {
                            longest = count;
                            shot("longest");
                        }
                    }
            }
            game->campaign_resource = kept;
            ps2_campaign_session_release(mission);
        }
    }
    clear_texts(w);
    printf("%d instructions of the missions, up to %d lines\n", shown, longest);
}

/* 245F90 and 245C70: seconds on screen, and what stays until cleared. */
static void check_times(ps2_live_world_t *w) {
    for(int p = 0; p < PS2_SCN_MAX_PLAYERS; ++p) /* nobody else talks meanwhile */
        for(int i = 0; w->ai_players[p] != NULL && i < w->ai_players[p]->rule_count; ++i)
            w->ai_players[p]->rules[i].disabled = 1;
    clear_texts(w);
    strcpy(w->instruction_text, "A");
    strcpy(w->instruction_extra[0], "B");
    w->instruction_left_ms[1] = 1000;
    assert(ps2_live_world_record_message(w, "C") == 0);
    draw(w, "times");
    assert(line_count > 3);
    const int before = line_count;
    ticks(w, 400); /* 253F20 and 212770: the time of the world does not count */
    draw(w, "times");
    assert(line_count == before);
    ps2_live_world_age_texts(w, 999);
    draw(w, "times");
    assert(line_count == before && w->instruction_left_ms[1] == 1);
    ps2_live_world_age_texts(w, 51);
    draw(w, "times");
    assert(line_count == before - 1 && w->instruction_left_ms[1] == -1 && w->instruction_left_ms[0] == 0);
    ps2_live_world_age_texts(w, PS2_LIVE_CHAT_MS - 1051);
    draw(w, "times");
    assert(line_count == before - 1);
    ps2_live_world_age_texts(w, 1);
    draw(w, "times");
    assert(line_count == before - 2 && w->instruction_extra[0][0] == 'B');
    clear_texts(w);
}

int main(int argc, char **argv) {
    FILE *archive = open_game(argc, argv);
    ps2_campaign_session_t *session;
    float at[2], to[2];
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, &session, NULL);
    data_path = argv[1];
    if(argc > 3) { /* one language, to check them at the same time */
        first_language = atoi(argv[3]);
        last_language = first_language + 1;
        assert(first_language >= 0 && last_language <= PS2_LANGUAGE_COUNT);
    }
    ticks(w, 20);
    find_field(w, 9.0f, at, to);
    view_x = at[0];
    view_y = at[1];
    ps2_live_world_clear_selection(w);
    check_times(w);
    check_objects(w, at, 0); /* having had them all gives one button more */
    for(language = first_language; language < last_language; ++language) {
        assert(ps2_ui_select_language("build/disc/LANG", language) == 0);
        check_bar(w);
        check_notices(w);
        check_done(w);
        check_prompts();
        check_windows(w);
        check_objects(w, at, 1);
        check_targets(w, at);
        check_help(w, at);
    }
    check_missions(w, session);
    language = 0;
    stop(w, session);
    ps2_los_tables_release(los_tables);
    fclose(archive);
    printf("%d screens, %d problems\n", scenes, problems);
    return problems != 0;
}
