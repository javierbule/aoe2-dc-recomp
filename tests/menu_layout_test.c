#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>

#include "../src/dc_credits.h"
#include "../src/dc_instructions.h"
#include "../src/menu_layout.h"
#include "../src/ps2_ui.h"
#include "../src/disc_read.h"

static void test_sector_reads(void) {
    static uint8_t input[70013], output[66001];
    static const struct { uint32_t offset; size_t size; } cases[] = {
        {17, 66000}, {32760, 4101}, {69997, 16}, {2048, 32768}
    };
    FILE *file = tmpfile();
    assert(file != NULL && setvbuf(file, NULL, _IONBF, 0) == 0);
    for(size_t i = 0; i < sizeof(input); ++i)
        input[i] = (uint8_t)(i * 13u + i / 251u);
    assert(fwrite(input, 1, sizeof(input), file) == sizeof(input));
    for(size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        memset(output, 0, sizeof(output));
        assert(disc_read_exact(file, cases[i].offset, output + 1, cases[i].size) == 0);
        assert(memcmp(output + 1, input + cases[i].offset, cases[i].size) == 0);
    }
    assert(disc_read_exact(file, sizeof(input) - 4u, output, 5) < 0);
    fclose(file);
}

/* 1DA7A10, 1DA7670, 1DA71E0 and 1DA7DB0. */
static void test_instruction_pages(void) {
    dc_instr_demo_t demo;
    dc_instr_demo_input_t in = {.now = 1000, .x = 100, .y = 200, .pressed = 1};
    int x = 0, y = 0;
    assert(!dc_instructions_is_demo(DC_SCREEN_INSTR_PAD) && dc_instructions_is_demo(DC_SCREEN_INSTR_DRAG));
    for(int page = 0; page < 2; ++page) {
        dc_instructions_demo_open(&demo, (dc_screen_t)(DC_SCREEN_INSTR_COMMAND + page), 1000);
        in = (dc_instr_demo_input_t){.now = 1000, .x = 100, .y = 200, .pressed = 1};
        assert(!dc_instructions_demo_update(&demo, &in) && demo.state == 0);
        in.pressed = 0;
        in.now = 1500; /* it blinks */
        assert(dc_instructions_demo_update(&demo, &in) && demo.bright);
        assert(dc_instructions_demo_move(&demo, &in.x, &in.y)); /* to the icon, and a press there */
        in.pressed = 1;
        assert(dc_instructions_demo_update(&demo, &in) && demo.state == 1 && demo.sound == 0x4016);
        in.pressed = 0;
        in.now = 6499;
        assert(!dc_instructions_demo_update(&demo, &in) && demo.state == 1);
        in.now = 6500; /* five seconds */
        assert(dc_instructions_demo_update(&demo, &in) && demo.state == 0);
        in.key = 1; /* the button of the pad, that ends it too */
        assert(dc_instructions_demo_update(&demo, &in) && demo.state == 1);
        assert(dc_instructions_demo_update(&demo, &in) && demo.state == 0);
        assert(dc_instructions_demo_move(&demo, &in.x, &in.y));
        assert(ps2_menu_hit(DC_SCREEN_INSTR_COMMAND, in.x, in.y) == 0);
    }
    dc_instructions_demo_open(&demo, DC_SCREEN_INSTR_DRAG, 0);
    assert(!dc_instructions_demo_move(&demo, &x, &y));
    in = (dc_instr_demo_input_t){.now = 100, .x = 200, .y = 200, .pressed = 1, .held = 1};
    assert(!dc_instructions_demo_update(&demo, &in) && demo.state == 0); /* beside the field */
    in.x = 535;
    in.y = 190;
    assert(dc_instructions_demo_update(&demo, &in) && demo.state == 1);
    in.pressed = 0;
    in.x = 600;
    in.y = 290;
    assert(dc_instructions_demo_update(&demo, &in) && demo.state == 1);
    in.held = 0;
    assert(dc_instructions_demo_update(&demo, &in) && demo.state == 2 && demo.chosen == 2);
    in.pressed = 1; /* again, and this time all of them from the other corner */
    assert(dc_instructions_demo_update(&demo, &in) && demo.state == 0 && demo.chosen == 0);
    in.held = 1;
    assert(dc_instructions_demo_update(&demo, &in) && demo.state == 1);
    in.pressed = in.held = 0;
    in.x = in.y = 0; /* it does not leave the field */
    assert(dc_instructions_demo_update(&demo, &in) && demo.state == 2 && demo.chosen == 7);
}

/* First and last column with ink in each row of a letter, drawn alone. */
static int letter_rows(int font, unsigned letter, int first[32], int last[32]) {
    static uint16_t px[32 * 32];
    ps2_surface_t s = {px, 32, 32, 32};
    const char text[2] = {(char)letter, 0};
    int rows = 0;
    memset(px, 0, sizeof px);
    ps2_ui_draw_text(&s, font, 4, 4, text, 0xFFFF, 0); /* the edge is as the background */
    for(int y = 0; y < 32; ++y) {
        int a = 0, b = 31;
        while(a < 32 && px[y * 32 + a] == 0)
            ++a;
        if(a == 32 && rows > 0)
            break;
        if(a == 32)
            continue;
        while(px[y * 32 + b] == 0)
            --b;
        first[rows] = a;
        last[rows++] = b;
    }
    return rows;
}

static void test_accents(void) {
    int a[32], b[32], c[32], d[32];
    for(int font = 0; font < 6; ++font) {
        for(int i = 0; i < 6; ++i) {
            const int side = i & 1 ? 1 : -1; /* grave, acute */
            assert(letter_rows(font, (unsigned char)"\350\351\362\363\371\372"[i], a, b) >= 2);
            assert((a[0] + b[0] - a[1] - b[1]) * side > 0);
        }
        assert(ps2_ui_text_width(font, "\362") == ps2_ui_text_width(font, "\363"));
        assert(letter_rows(font, 0xDC, a, b) >= 2 && letter_rows(font, 0xC4, c, d) >= 2);
        assert(a[0] == a[1] && b[0] == b[1] && b[0] - a[0] == d[0] - c[0]);
    }
}

static void test_ui_tables(const char *elf) {
    static uint16_t pixels[320 * 448];
    ps2_surface_t surface = {pixels, 320, 320, 448};
    int r[8];
    assert(ps2_ui_load(elf) == 0);
    assert(strcmp(ps2_ui_string(11242), "Campaigns") == 0);
    assert(strcmp(ps2_ui_string(9500), "Single Player") == 0);
    assert(strcmp(ps2_ui_string(36170), "") == 0);
    assert(ps2_ui_font_entry(2) == 5);
    assert(ps2_ui_font_height(2) > 0);
    assert(ps2_ui_text_width(2, "Campaigns") > ps2_ui_text_width(2, "Camp"));
    assert(ps2_ui_text_width(1, "\x11\x03\x11") > 0);
    ps2_ui_draw_text(&surface, 1, 0, 0, "\x11\x03\x11", 0xffff, 0);
    {
        int lit = 0;
        for(size_t i = 0; i < sizeof pixels / sizeof pixels[0]; ++i)
            lit += pixels[i] != 0;
        assert(lit > 0);
    }
    memset(pixels, 0, sizeof pixels);
    assert(ps2_ui_draw_text_box(&surface, 1, 0, 0, 320, 448,
                                "\x11\x03\x11", PS2_ALIGN_LEFT, 0, 1,
                                0xffff, 0) == 1);
    {
        int lit = 0;
        for(size_t i = 0; i < sizeof pixels / sizeof pixels[0]; ++i)
            lit += pixels[i] != 0;
        assert(lit > 0);
    }
    assert(ps2_ui_draw_text_box(&surface, 1, 0, 0, 320, 448, "A\n\nB",
                                PS2_ALIGN_LEFT, 0, 1, 0xffff, 0) == 3);
    assert(ps2_ui_draw_native_wrapped_text_box(
               &surface, 1, 0, 0, ps2_ui_text_width(1, "More"), 448,
               "More houses needed", PS2_ALIGN_LEFT, 0x5050ff) > 1);
    assert(!ps2_ui_text_box_fits(1, 320, 2 * ps2_ui_font_height(1), "A\n\nB"));
    assert(ps2_ui_flag_capacity(1) == 6 && ps2_ui_flag_capacity(8) == 7);
    assert(ps2_ui_flag_rect(1, 0, r) == 0);
    assert(r[0] == 243 && r[1] == 141 && r[2] == 69 && r[3] == 58);
    assert(r[4] == 192 && r[5] == 192 && r[6] == 108 && r[7] == 100);
    assert(ps2_ui_flag_rect(8, 0, r) == 0 && r[0] == 148 && r[1] == 26);
}

static void check_pad_reach(dc_screen_t screen) {
    int seen[32] = {0}, queue[32], head = 0, tail = 0, request = 0;
    ps2_item_t it;
    if(ps2_menu_count(screen) == 0)
        return;
    seen[queue[tail++] = ps2_menu_default_focus(screen)] = 1;
    while(head < tail) {
        const int from = queue[head++];
        for(int d = MENU_UP; d <= MENU_RIGHT; ++d) {
            const int to = d >= MENU_LEFT && ps2_menu_steps(screen, from)
                               ? from : ps2_menu_move(screen, from, (menu_direction_t)d);
            if(!seen[to])
                seen[queue[tail++] = to] = 1;
        }
    }
    for(int i = 0; i < ps2_menu_count(screen); ++i) {
        dc_screen_t pressed = screen;
        if(!seen[i] && ps2_menu_activate(&pressed, i, &request) != PS2_MENU_INVALID &&
           !(ps2_menu_item(screen, i, &it) == 0 && it.w == 0)) {
            fprintf(stderr, "screen %d: the pad does not reach item %d of %d\n", screen, i,
                    ps2_menu_count(screen));
            assert(0);
        }
    }
}

static void test_navigation(void) {
    static const char *const names[] = {"s1", "s2", "s3", "s4", "s5", "s6", "s7"};
    dc_screen_t screen = DC_SCREEN_MAIN;
    int request, i;
    ps2_item_t it;

    assert(ps2_menu_count(DC_SCREEN_MAIN) == 7); /* the six of the original and the credits */
    assert(ps2_menu_item(DC_SCREEN_MAIN, 0, &it) == 0 && it.label_id == 9500);
    assert(it.x == 367 && it.y == 70 && it.w == 224 && it.h == 34);
    assert(ps2_menu_item(DC_SCREEN_MAIN, 5, &it) == 0 && it.y == 70 + 38 * 5);
    assert(ps2_menu_item(DC_SCREEN_MAIN, 6, &it) == 0 && it.label_id == DC_CREDITS_LABEL);
    assert(it.x == 367 && it.y == 70 + 38 * 6 && it.w == 224 && it.h == 34);
    assert(ps2_menu_hit(DC_SCREEN_MAIN, 400, 310) == 6);
    assert(ps2_menu_move(DC_SCREEN_MAIN, 5, MENU_DOWN) == 6);
    assert(ps2_menu_activate(&screen, 6, &request) == PS2_MENU_PORT_CREDITS);
    assert(screen == DC_SCREEN_PORT_CREDITS && ps2_menu_count(screen) == 0);
    assert(ps2_menu_back(&screen) == 6 && screen == DC_SCREEN_MAIN);
    /* Main pictures map to their list rows on the root list. */
    assert(ps2_menu_hit(DC_SCREEN_MAIN, 300, 60) == 0);
    assert(ps2_menu_hit(DC_SCREEN_MAIN, 120, 300) == 5);
    assert(ps2_menu_hit(DC_SCREEN_MAIN_SINGLE, 300, 60) == -1);
    assert(ps2_menu_move(DC_SCREEN_MAIN, 0, MENU_DOWN) == 1);
    assert(ps2_menu_move(DC_SCREEN_MAIN, 0, MENU_UP) == 0);

    assert(ps2_menu_activate(&screen, 1, &request) == PS2_MENU_MULTIPLAYER);
    assert(screen == DC_SCREEN_MAIN);
    assert(ps2_menu_activate(&screen, 3, &request) == PS2_MENU_HISTORY);
    assert(screen == DC_SCREEN_HISTORY);
    assert(ps2_menu_back(&screen) == 3 && screen == DC_SCREEN_MAIN);
    assert(ps2_menu_activate(&screen, 4, &request) == PS2_MENU_NAVIGATE);
    assert(screen == DC_SCREEN_MAIN_PLAYER);
    { /* 258530: every row has its help */
        static const unsigned help[5] = {50007, 50008, 50010, 50009, 31037};
        for(int i = 0; i < 5; ++i) {
            ps2_item_t row;
            assert(ps2_menu_item(screen, i, &row) == 0 && row.help_id == help[i]);
            assert(ps2_ui_string(row.help_id)[0] != '\0');
        }
    }
    assert(ps2_menu_activate(&screen, 1, &request) == PS2_MENU_PLAYER);
    assert(screen == DC_SCREEN_MAIN_PLAYER);
    assert(ps2_menu_back(&screen) == 4);
    assert(screen == DC_SCREEN_MAIN);
    assert(ps2_menu_activate(&screen, 0, &request) == PS2_MENU_NAVIGATE);
    assert(screen == DC_SCREEN_MAIN_SINGLE && ps2_menu_list_title(screen) == 9500);
    assert(ps2_menu_activate(&screen, 1, &request) == PS2_MENU_GAME_MODE);
    assert(screen == DC_SCREEN_GAME_SETTINGS);
    assert(ps2_menu_count(screen) == 12);
    assert(ps2_menu_default_focus(screen) == 8);
    assert(ps2_menu_item(screen, 1, &it) == 0 && it.label_id == 0x25db);
    assert(ps2_menu_item(screen, 2, &it) == 0 && it.label_id == 0x25da);
    assert(ps2_menu_item(screen, 8, &it) == 0 && it.label_id == 0x25ee);
    assert(ps2_menu_activate(&screen, 10, &request) == PS2_MENU_RESET_SETTINGS);
    assert(ps2_menu_activate(&screen, 11, &request) == PS2_MENU_SAVE_SETTINGS);
    assert(screen == DC_SCREEN_GAME_SETTINGS);
    assert(ps2_menu_move(screen, 11, MENU_RIGHT) == 8 && ps2_menu_move(screen, 10, MENU_RIGHT) == 11);
    assert(ps2_menu_move(screen, 8, MENU_LEFT) == 11 && ps2_menu_move(screen, 9, MENU_RIGHT) == 10);
    /* 37C970: the table over Start and the settings over Reset, each one place. */
    assert(ps2_menu_move(screen, 8, MENU_UP) == 4 && ps2_menu_move(screen, 4, MENU_DOWN) == 8);
    assert(ps2_menu_move(screen, 9, MENU_UP) == 1 && ps2_menu_move(screen, 1, MENU_DOWN) == 10);
    assert(ps2_menu_move(screen, 11, MENU_DOWN) == 4 && ps2_menu_move(screen, 4, MENU_RIGHT) == 1);
    assert(!ps2_menu_steps(screen, 1) && !ps2_menu_steps(screen, 4));
    assert(ps2_menu_hit(screen, 40, 80) == 4 && ps2_menu_hit(screen, 40, 170) == 4 &&
           ps2_menu_hit(screen, 600, 380) == 1);
    assert(ps2_menu_item(screen, 0, &it) == 0);
    assert(ps2_menu_hit(screen, it.x + it.w / 2, it.y + it.h / 2) == -1);
    assert(ps2_menu_activate(&screen, 0, &request) == PS2_MENU_INVALID);
    assert(ps2_menu_activate(&screen, 1, &request) == PS2_MENU_OPEN_SETTINGS);
    assert(screen == DC_SCREEN_GAME_SETTINGS);
    assert(ps2_menu_activate(&screen, 1, &request) == PS2_MENU_OPEN_SETTINGS);
    screen = DC_SCREEN_SETTINGS_DIALOG;
    assert(ps2_menu_count(screen) == 16);
    assert(ps2_menu_default_focus(screen) == 0);
    assert(ps2_menu_item(screen, 0, &it) == 0 && it.label_id == 0x34c9);
    assert(ps2_menu_item(screen, 8, &it) == 0 && it.label_id == 0x34ce);
    assert(ps2_menu_item(screen, 9, &it) == 0 && it.w == 0);
    assert(ps2_menu_item(screen, 11, &it) == 0 && it.x == 109 && it.y == 335 && it.w == 213);
    assert(ps2_menu_activate(&screen, 9, &request) == PS2_MENU_INVALID);
    /* 384960: the boxes under the rows, Lock Teams and Cancel beside them. */
    assert(ps2_menu_move(screen, 8, MENU_DOWN) == 11 && ps2_menu_move(screen, 11, MENU_DOWN) == 12);
    assert(ps2_menu_move(screen, 12, MENU_DOWN) == 14 && ps2_menu_move(screen, 14, MENU_DOWN) == 0);
    assert(ps2_menu_move(screen, 11, MENU_RIGHT) == 13 && ps2_menu_move(screen, 13, MENU_LEFT) == 11);
    assert(ps2_menu_move(screen, 13, MENU_UP) == 8 && ps2_menu_move(screen, 13, MENU_DOWN) == 15);
    assert(ps2_menu_move(screen, 15, MENU_UP) == 13 && ps2_menu_move(screen, 15, MENU_DOWN) == 0);
    assert(ps2_menu_steps(screen, 10) && !ps2_menu_steps(screen, 11) && !ps2_menu_steps(screen, 13));
    assert(ps2_menu_activate(&screen, 13, &request) == PS2_MENU_SETTING);
    /* 385390: a regicide has no resources and no victory, a death match no resources. */
    ps2_menu_set_dialog(7, 1);
    for(i = 0; i < 14; ++i)
        assert(ps2_menu_item(screen, i, &it) == 0 && (it.w == 0) == (i == 4 || (i >= 8 && i <= 10)));
    assert(ps2_menu_move(screen, 3, MENU_DOWN) == 5 && ps2_menu_move(screen, 7, MENU_DOWN) == 11);
    ps2_menu_set_dialog(8, 2);
    for(i = 0; i < 14; ++i)
        assert(ps2_menu_item(screen, i, &it) == 0 && (it.w == 0) == (i == 4 || i == 9));
    ps2_menu_set_dialog(7, 0);
    assert(ps2_menu_item(screen, 9, &it) == 0 && it.w > 0);
    assert(ps2_menu_move(screen, 8, MENU_DOWN) == 9);
    assert(ps2_menu_activate(&screen, 0, &request) == PS2_MENU_SETTING);
    assert(ps2_menu_activate(&screen, 14, &request) == PS2_MENU_APPLY_SETTINGS);
    assert(screen == DC_SCREEN_GAME_SETTINGS);
    ps2_menu_set_dialog(0, 0);
    assert(ps2_menu_activate(&screen, 1, &request) == PS2_MENU_OPEN_SETTINGS);
    screen = DC_SCREEN_SETTINGS_DIALOG;
    assert(ps2_menu_activate(&screen, 15, &request) == PS2_MENU_CANCEL_SETTINGS);
    assert(screen == DC_SCREEN_GAME_SETTINGS);
    assert(ps2_menu_move(screen, 0, MENU_DOWN) == 8);
    ps2_menu_set_dialog_players(2);
    assert(ps2_menu_activate(&screen, 6, &request) == PS2_MENU_INVALID);
    assert(ps2_menu_activate(&screen, 4, &request) == PS2_MENU_OPEN_CIVS);
    assert(screen == DC_SCREEN_CIV_DIALOG && ps2_menu_count(screen) == 15);
    assert(ps2_menu_item(screen, 2, &it) == 0 && it.w == 0);
    assert(ps2_menu_item(screen, 1, &it) == 0 && it.x == 245 && it.y == 172);
    assert(ps2_menu_move(screen, 1, MENU_DOWN) == 13);
    assert(ps2_menu_move(screen, 0, MENU_RIGHT) == 4);
    assert(ps2_menu_activate(&screen, 2, &request) == PS2_MENU_INVALID);
    assert(ps2_menu_activate(&screen, 8, &request) == PS2_MENU_SETTING);
    assert(ps2_menu_activate(&screen, 12, &request) == PS2_MENU_TECH_TREE);
    ps2_menu_set_dialog_players(4);
    assert(ps2_menu_activate(&screen, 3, &request) == PS2_MENU_SETTING);
    assert(ps2_menu_activate(&screen, 14, &request) == PS2_MENU_CANCEL_SETTINGS);
    assert(screen == DC_SCREEN_GAME_SETTINGS);
    screen = DC_SCREEN_CIV_DIALOG;
    assert(ps2_menu_back(&screen) == 4 && screen == DC_SCREEN_GAME_SETTINGS);
    ps2_menu_set_dialog_players(2);
    assert(ps2_menu_activate(&screen, 8, &request) == PS2_MENU_START_GAME);
    assert(ps2_menu_activate(&screen, 9, &request) == PS2_MENU_NAVIGATE);
    assert(screen == DC_SCREEN_MAIN_SINGLE);
    assert(ps2_menu_activate(&screen, 2, &request) == PS2_MENU_GAME_MODE);
    assert(screen == DC_SCREEN_GAME_SETTINGS);
    assert(ps2_menu_back(&screen) == 2 && screen == DC_SCREEN_MAIN_SINGLE);
    screen = DC_SCREEN_MAIN_SINGLE;
    assert(ps2_menu_activate(&screen, 4, &request) == PS2_MENU_SAVED_GAMES);
    assert(request == DC_REQUEST_NONE);
    assert(ps2_menu_activate(&screen, 0, &request) == PS2_MENU_NAVIGATE);
    assert(screen == DC_SCREEN_CAMPAIGNS);
    assert(ps2_menu_count(screen) == 6);
    assert(ps2_menu_default_focus(screen) == 5);
    assert(ps2_menu_item(screen, 5, &it) == 0 && it.label_id == 11241);
    assert(ps2_menu_item(screen, 4, &it) == 0 && it.label_id == 35138 && it.frame == 29);
    assert(it.focus_frame == 30);

    ps2_menu_set_scenarios(DC_SCREEN_CAM_GENGHIS, names, 6);
    ps2_menu_set_scenarios(DC_SCREEN_TUTORIAL, names, 1); /* new profile */
    ps2_menu_set_completed(DC_SCREEN_TUTORIAL, 1u << 1);
    assert(ps2_menu_activate(&screen, 2, &request) == PS2_MENU_NAVIGATE);
    assert(screen == DC_SCREEN_CAM_GENGHIS && ps2_menu_campaign_number(screen) == 3);
    assert(ps2_menu_count(screen) == 8 && ps2_menu_default_focus(screen) == 0);
    assert(ps2_menu_item(screen, 0, &it) == 0 && it.kind == PS2_ITEM_FLAG);
    assert(it.label_id == 34989 && it.label_text == NULL);
    assert(strcmp(ps2_ui_string(it.label_id), "1. Crucible") == 0);
    assert(it.frame == 1 && it.focus_frame == 1);
    assert(ps2_menu_item(screen, 2, &it) == 0 && it.frame == 9 && it.focus_frame == 9);
    assert(ps2_menu_item(screen, 6, &it) == 0 && it.label_id == 11251);
    assert(ps2_menu_activate(&screen, 0, &request) == PS2_MENU_SCENARIO);
    assert(ps2_menu_activate(&screen, 7, &request) == PS2_MENU_PLAYER);
    assert(ps2_menu_activate(&screen, 6, &request) == PS2_MENU_NAVIGATE);
    assert(screen == DC_SCREEN_CAMPAIGNS);

    /* cam8 shows "Campaign Menu" only when opened from the campaign screen. */
    assert(ps2_menu_activate(&screen, 4, &request) == PS2_MENU_NAVIGATE);
    assert(screen == DC_SCREEN_TUTORIAL && ps2_menu_count(screen) == 9);
    assert(ps2_menu_item(screen, 0, &it) == 0 && it.label_id == 35139);
    assert(it.frame == 1 && it.focus_frame == 2);
    assert(ps2_menu_item(screen, 1, &it) == 0 && it.frame == 6 && it.focus_frame == 6);
    assert(ps2_menu_item(screen, 7, &it) == 0 && it.label_id == 11251);
    assert(ps2_menu_back(&screen) == 5 && screen == DC_SCREEN_CAMPAIGNS);
    assert(ps2_menu_back(&screen) == 0 && screen == DC_SCREEN_MAIN);
    assert(ps2_menu_activate(&screen, 2, &request) == PS2_MENU_NAVIGATE);
    assert(screen == DC_SCREEN_TUTORIAL);
    assert(ps2_menu_item(screen, 7, &it) == 0 && it.label_id == 11252);
    assert(ps2_menu_back(&screen) == 2 && screen == DC_SCREEN_MAIN);

    assert(ps2_menu_activate(&screen, 1, &request) == PS2_MENU_MULTIPLAYER);
    assert(screen == DC_SCREEN_MAIN);
    assert(ps2_menu_activate(&screen, 7, &request) == PS2_MENU_INVALID);
    assert(ps2_menu_activate(&screen, 5, &request) == PS2_MENU_NAVIGATE);
    assert(screen == DC_SCREEN_OPTIONS && ps2_menu_count(screen) == 13);
    assert(ps2_menu_item(screen, 0, &it) == 0 && it.label_id == 9543);
    assert(ps2_menu_item(screen, 1, &it) == 0 && it.label_id == 9529);
    assert(ps2_menu_activate(&screen, 1, &request) == PS2_MENU_HOTKEYS);
    assert(screen == DC_SCREEN_OPTIONS);
    assert(ps2_menu_item(screen, 2, &it) == 0 && it.label_id == 9544);
    assert(ps2_menu_activate(&screen, 2, &request) == PS2_MENU_SETTING);
    assert(!ps2_menu_steps(screen, 2) && ps2_menu_steps(screen, 3) && !ps2_menu_steps(screen, 12));
    assert(ps2_menu_activate(&screen, 5, &request) == PS2_MENU_SETTING);
    assert(ps2_menu_activate(&screen, 11, &request) == PS2_MENU_SETTING); /* the resolution */
    /* Instructions -> controller page -> back keeps the page's row. */
    assert(ps2_menu_activate(&screen, 0, &request) == PS2_MENU_NAVIGATE);
    assert(screen == DC_SCREEN_INSTRUCTIONS && ps2_menu_count(screen) == 6);
    assert(ps2_menu_activate(&screen, 1, &request) == PS2_MENU_NAVIGATE);
    assert(screen == DC_SCREEN_INSTR_PAD);
    assert(ps2_menu_count(screen) == PS2_INSTR_PAD_CONTROLS + 1);
    assert(ps2_menu_item(screen, 0, &it) == 0 && it.label_text != NULL &&
           it.label_text[0] != '\0');
    assert(ps2_menu_activate(&screen, 0, &request) == PS2_MENU_INVALID);
    assert(ps2_menu_move(screen, 0, MENU_DOWN) == 1);
    assert(ps2_menu_back(&screen) == 1 && screen == DC_SCREEN_INSTRUCTIONS);
    assert(ps2_menu_activate(&screen, 4, &request) == PS2_MENU_NAVIGATE);
    assert(screen == DC_SCREEN_INSTR_DRAG && ps2_menu_count(screen) == 1);
    assert(ps2_menu_activate(&screen, 0, &request) == PS2_MENU_NAVIGATE);
    assert(screen == DC_SCREEN_INSTRUCTIONS);
    assert(ps2_menu_back(&screen) == 0 && screen == DC_SCREEN_OPTIONS);
    assert(ps2_menu_activate(&screen, 12, &request) == PS2_MENU_NAVIGATE);
    assert(screen == DC_SCREEN_MAIN);
    screen = DC_SCREEN_OPTIONS;
    assert(ps2_menu_back(&screen) == 5 && screen == DC_SCREEN_MAIN);
    screen = DC_SCREEN_HISTORY;
    assert(ps2_menu_count(screen) == 0);
    assert(ps2_menu_back(&screen) == 3 && screen == DC_SCREEN_MAIN);

    /* And the pad reaches everything that can be pressed. */
    for(int players = 2; players <= 4; ++players) {
        ps2_menu_set_dialog_players(players);
        for(screen = DC_SCREEN_MAIN; screen < DC_SCREEN_COUNT; ++screen)
            check_pad_reach(screen);
    }
    for(screen = DC_SCREEN_CAMPAIGNS; screen < DC_SCREEN_COUNT; ++screen)
        for(i = 1; ps2_menu_campaign_index(screen) >= 0 && i <= PS2_MENU_MAX_SCENARIOS; ++i) {
            static const char *const missions[PS2_MENU_MAX_SCENARIOS] = {
                "One", "Two", "Three", "Four", "Five", "Six", "Seven"};
            ps2_menu_set_scenarios(screen, missions, i);
            check_pad_reach(screen);
            ps2_menu_set_scenarios(screen, NULL, 0);
        }
    ps2_menu_set_dialog_players(2);
    assert(ps2_menu_move(DC_SCREEN_CIV_DIALOG, 13, MENU_LEFT) == 12);
    assert(ps2_menu_move(DC_SCREEN_CIV_DIALOG, 12, MENU_UP) == 1);
    assert(ps2_menu_move(DC_SCREEN_CIV_DIALOG, 9, MENU_DOWN) == 14);
    assert(ps2_menu_move(DC_SCREEN_CIV_DIALOG, 8, MENU_RIGHT) == 0);
    assert(ps2_menu_move(DC_SCREEN_SETTINGS_DIALOG, 8, MENU_DOWN) == 11);

    /* Every item is reachable by its own hit rect. */
    for(screen = DC_SCREEN_MAIN; screen < DC_SCREEN_COUNT; ++screen)
        for(i = 0; i < ps2_menu_count(screen); ++i) {
            assert(ps2_menu_item(screen, i, &it) == 0);
            if(screen == DC_SCREEN_GAME_SETTINGS && i == 0)
                assert(ps2_menu_hit(screen, it.x + it.w / 2, it.y + it.h / 2) == -1);
            else if((screen == DC_SCREEN_GAME_SETTINGS &&
                     (i == 2 || i == 3 || (i >= 5 && i <= 7))) ||
                    (screen == DC_SCREEN_SETTINGS_DIALOG && (i == 9 || i == 10)) ||
                    (screen == DC_SCREEN_CIV_DIALOG && i < 12 && i % 4 >= 2))
                assert(it.w == 0 && it.h == 0);
            else
                assert(ps2_menu_hit(screen, it.x + it.w / 2, it.y + it.h / 2) == i);
        }
}

static void test_languages(const char *elf) {
    static const char *const campaigns[] = {
        "Campaigns", "Campagnes", "Kampagnen", "Campagne", "Campa\361as"
    };
    static const char *const last[] = {
        "", "DEBUT DE LA PARTIE", "SPIELSTART", "INIZIO PARTITA", "INICIAR JUEGO"
    };
    char directory[512], boot[528], bad_dir[] = "/tmp/aoe2dc-language-XXXXXX";
    char bad_path[sizeof bad_dir + 16];
    const char *slash = strrchr(elf, '/');
    const uint8_t *font = ps2_ui_ptr(0x47BDE0, 32 * 9);
    uint8_t font_copy[32 * 9];
    int rect[8], saved[8];
    ps2_item_t item;
    dc_screen_t screen = DC_SCREEN_LANGUAGE;
    int request;
    assert(snprintf(directory, sizeof directory, "%.*sLANG",
                    slash != NULL ? (int)(slash - elf + 1) : 0, elf) > 0);
    snprintf(boot, sizeof boot, "%s/BOOT.ELF", directory);
    assert(ps2_ui_load_language_menu(boot) == 0);
    assert(strcmp(ps2_ui_title_label(), "GAME START") == 0);
    assert(strcmp(ps2_ui_language_label(0, 0), "Language Select") == 0);
    assert(strcmp(ps2_ui_language_label(4, 5), "Espa\361ol") == 0);
    assert(ps2_ui_language_label(-1, 0) == NULL);
    memcpy(font_copy, font, sizeof font_copy);
    assert(ps2_ui_flag_rect(8, 0, saved) == 0);
    for(int language = 0; language < PS2_LANGUAGE_COUNT; ++language) {
        assert(ps2_ui_select_language(directory, language) == 0);
        assert(ps2_ui_language() == language);
        assert(ps2_ui_title_label() != NULL && ps2_ui_title_label()[0] != '\0');
        if(language == 4)
            assert(strcmp(ps2_ui_title_label(), "INICIAR JUEGO") == 0);
        dc_screen_t title = DC_SCREEN_TITLE;
        assert(ps2_menu_count(title) == 1 && ps2_menu_default_focus(title) == 0);
        assert(ps2_menu_item(title, 0, &item) == 0);
        assert(strcmp(item.label_text, ps2_ui_title_label()) == 0);
        assert(item.label[0] == 320 - ps2_ui_text_width(2, item.label_text) / 2);
        assert(item.label[1] == 360);
        assert(ps2_menu_hit(title, 260, 360) == 0);
        assert(ps2_menu_hit(title, 400, 380) == 0);
        assert(ps2_menu_hit(title, 259, 360) == -1);
        assert(ps2_menu_hit(title, 401, 380) == -1);
        assert(ps2_menu_hit(title, 320, 359) == -1);
        assert(ps2_menu_hit(title, 320, 381) == -1);
        assert(ps2_menu_back(&title) == 0 && title == DC_SCREEN_TITLE);
        assert(ps2_menu_move(title, 0, MENU_UP) == 0);
        assert(ps2_menu_activate(&title, 1, &request) == PS2_MENU_INVALID);
        assert(title == DC_SCREEN_TITLE && request == DC_REQUEST_NONE);
        assert(ps2_menu_activate(&title, 0, &request) == PS2_MENU_NAVIGATE);
        assert(title == DC_SCREEN_PLAYER_SELECT && request == DC_REQUEST_NONE);
        assert(ps2_menu_item(title, 0, &item) == 0 && item.label_id == 9231);
        assert(item.x == 74 && item.y == 340 && item.h == 22);
        assert(strcmp(ps2_ui_string(11242), campaigns[language]) == 0);
        if(language != 0)
            assert(strcmp(ps2_ui_string(60000), last[language]) == 0);
        assert(strcmp(ps2_ui_string(65535), "") == 0);
        assert(ps2_ui_ptr(0x47BDE0, sizeof font_copy) == font);
        assert(memcmp(font, font_copy, sizeof font_copy) == 0);
        assert(ps2_ui_flag_rect(8, 0, rect) == 0 &&
               memcmp(rect, saved, sizeof rect) == 0);
        assert(ps2_menu_default_focus(screen) == language);
        assert(ps2_menu_back(&screen) == 0 && screen == DC_SCREEN_LANGUAGE);
        assert(ps2_menu_move(screen, 0, MENU_UP) == 4);
        assert(ps2_menu_move(screen, 4, MENU_DOWN) == 0);
        assert(ps2_menu_move(screen, language, MENU_LEFT) == language);
        for(int i = 0; i < PS2_LANGUAGE_COUNT; ++i) {
            assert(ps2_menu_item(screen, i, &item) == 0);
            assert(item.x == 320 - item.w / 2 && item.y == 114 + i * 36);
            assert(strcmp(item.label_text,
                          ps2_ui_language_label(language, i + 1)) == 0);
            assert(ps2_menu_hit(screen, item.x + item.w / 2, item.y + 9) == i);
            assert(ps2_menu_activate(&screen, i, &request) == PS2_MENU_REQUEST);
            assert(request == DC_REQUEST_LANGUAGE_SELECTED);
        }
    }
    const char *previous = ps2_ui_string(11242);
    assert(ps2_ui_select_language(directory, PS2_LANGUAGE_COUNT) < 0);
    assert(mkdtemp(bad_dir) != NULL);
    assert(ps2_ui_select_language(bad_dir, 0) < 0);
    snprintf(bad_path, sizeof bad_path, "%s/FR.ELF", bad_dir);
    FILE *bad = fopen(bad_path, "wb");
    assert(bad != NULL && fwrite("\177ELF\1\1", 1, 6, bad) == 6);
    assert(fclose(bad) == 0);
    assert(ps2_ui_select_language(bad_dir, 1) < 0);
    assert(ps2_ui_load_language_menu(bad_path) < 0);
    assert(ps2_ui_language() == 4 && ps2_ui_string(11242) == previous);
    assert(strcmp(ps2_ui_language_label(0, 0), "Language Select") == 0);
    assert(strcmp(ps2_ui_title_label(), "INICIAR JUEGO") == 0);
    assert(unlink(bad_path) == 0 && rmdir(bad_dir) == 0);
    assert(ps2_ui_select_language(directory, 0) == 0);
}

int main(int argc, char **argv) {
    if(argc != 2) {
        fprintf(stderr, "usage: %s AGE2.ELF\n", argv[0]);
        return 2;
    }
    test_instruction_pages();
    test_sector_reads();
    test_ui_tables(argv[1]);
    test_accents();
    test_languages(argv[1]);
    test_navigation();
    ps2_ui_unload();
    assert(ps2_ui_title_label() == NULL);
    /* the same after a second load */
    assert(ps2_ui_load(argv[1]) == 0 && ps2_ui_load(argv[1]) == 0);
    test_accents();
    ps2_ui_unload();
    puts("menu_layout: ok");
    return 0;
}
