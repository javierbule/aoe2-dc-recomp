#include <assert.h>
#include <stdio.h>
#include <string.h>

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

static void test_ui_tables(const char *elf) {
    int r[8];
    assert(ps2_ui_load(elf) == 0);
    assert(strcmp(ps2_ui_string(11242), "Campaigns") == 0);
    assert(strcmp(ps2_ui_string(9500), "Single Player") == 0);
    assert(strcmp(ps2_ui_string(36170), "") == 0);
    assert(ps2_ui_font_entry(2) == 5);
    assert(ps2_ui_font_height(2) > 0);
    assert(ps2_ui_text_width(2, "Campaigns") > ps2_ui_text_width(2, "Camp"));
    assert(ps2_ui_flag_capacity(1) == 6 && ps2_ui_flag_capacity(8) == 7);
    assert(ps2_ui_flag_rect(1, 0, r) == 0);
    assert(r[0] == 243 && r[1] == 141 && r[2] == 69 && r[3] == 58);
    assert(r[4] == 192 && r[5] == 192 && r[6] == 108 && r[7] == 100);
    assert(ps2_ui_flag_rect(8, 0, r) == 0 && r[0] == 148 && r[1] == 26);
}

static void test_navigation(void) {
    static const char *const names[] = {"s1", "s2", "s3", "s4", "s5", "s6", "s7"};
    dc_screen_t screen = DC_SCREEN_MAIN;
    int request, i;
    ps2_item_t it;

    assert(ps2_menu_count(DC_SCREEN_MAIN) == 6);
    assert(ps2_menu_item(DC_SCREEN_MAIN, 0, &it) == 0 && it.label_id == 9500);
    assert(it.x == 367 && it.y == 70 && it.w == 224 && it.h == 34);
    assert(ps2_menu_item(DC_SCREEN_MAIN, 5, &it) == 0 && it.y == 70 + 38 * 5);
    /* Main pictures map to their list rows on the root list. */
    assert(ps2_menu_hit(DC_SCREEN_MAIN, 300, 60) == 0);
    assert(ps2_menu_hit(DC_SCREEN_MAIN, 120, 300) == 5);
    assert(ps2_menu_hit(DC_SCREEN_MAIN_SINGLE, 300, 60) == -1);
    assert(ps2_menu_move(DC_SCREEN_MAIN, 0, MENU_DOWN) == 1);
    assert(ps2_menu_move(DC_SCREEN_MAIN, 0, MENU_UP) == 0);

    assert(ps2_menu_activate(&screen, 1, &request) == PS2_MENU_NOT_PORTED);
    assert(screen == DC_SCREEN_MAIN);
    assert(ps2_menu_activate(&screen, 3, &request) == PS2_MENU_NOT_PORTED);
    assert(screen == DC_SCREEN_MAIN);
    assert(ps2_menu_activate(&screen, 4, &request) == PS2_MENU_NOT_PORTED);
    assert(screen == DC_SCREEN_MAIN);
    assert(ps2_menu_activate(&screen, 0, &request) == PS2_MENU_NAVIGATE);
    assert(screen == DC_SCREEN_MAIN_SINGLE && ps2_menu_list_title(screen) == 9500);
    assert(ps2_menu_activate(&screen, 1, &request) == PS2_MENU_GAME_MODE);
    assert(screen == DC_SCREEN_GAME_SETTINGS);
    assert(ps2_menu_count(screen) == 10);
    assert(ps2_menu_default_focus(screen) == 1);
    assert(ps2_menu_item(screen, 1, &it) == 0 && it.label_id == 0x25db);
    assert(ps2_menu_item(screen, 2, &it) == 0 && it.label_id == 0x25da);
    assert(ps2_menu_item(screen, 8, &it) == 0 && it.label_id == 0x25ee);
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
    assert(ps2_menu_item(screen, 11, &it) == 0 && it.w == 0);
    assert(ps2_menu_activate(&screen, 9, &request) == PS2_MENU_INVALID);
    assert(ps2_menu_move(screen, 8, MENU_DOWN) == 15);
    ps2_menu_set_dialog_victory(7);
    assert(ps2_menu_item(screen, 9, &it) == 0 && it.w > 0);
    assert(ps2_menu_move(screen, 8, MENU_DOWN) == 9);
    assert(ps2_menu_activate(&screen, 0, &request) == PS2_MENU_SETTING);
    assert(ps2_menu_activate(&screen, 14, &request) == PS2_MENU_APPLY_SETTINGS);
    assert(screen == DC_SCREEN_GAME_SETTINGS);
    ps2_menu_set_dialog_victory(0);
    assert(ps2_menu_activate(&screen, 1, &request) == PS2_MENU_OPEN_SETTINGS);
    screen = DC_SCREEN_SETTINGS_DIALOG;
    assert(ps2_menu_activate(&screen, 15, &request) == PS2_MENU_CANCEL_SETTINGS);
    assert(screen == DC_SCREEN_GAME_SETTINGS);
    assert(ps2_menu_move(screen, 0, MENU_DOWN) == 1);
    ps2_menu_set_dialog_players(2);
    assert(ps2_menu_activate(&screen, 6, &request) == PS2_MENU_INVALID);
    assert(ps2_menu_activate(&screen, 5, &request) == PS2_MENU_OPEN_CIVS);
    assert(screen == DC_SCREEN_CIV_DIALOG && ps2_menu_count(screen) == 15);
    assert(ps2_menu_item(screen, 2, &it) == 0 && it.w == 0);
    assert(ps2_menu_item(screen, 1, &it) == 0 && it.x == 245 && it.y == 172);
    assert(ps2_menu_move(screen, 1, MENU_DOWN) == 13);
    assert(ps2_menu_move(screen, 0, MENU_RIGHT) == 4);
    assert(ps2_menu_activate(&screen, 2, &request) == PS2_MENU_INVALID);
    assert(ps2_menu_activate(&screen, 8, &request) == PS2_MENU_SETTING);
    assert(ps2_menu_activate(&screen, 12, &request) == PS2_MENU_NOT_PORTED);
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
    assert(ps2_menu_activate(&screen, 4, &request) == PS2_MENU_NOT_PORTED);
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
    assert(ps2_menu_activate(&screen, 7, &request) == PS2_MENU_NOT_PORTED);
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

    assert(ps2_menu_activate(&screen, 1, &request) == PS2_MENU_NOT_PORTED);
    assert(screen == DC_SCREEN_MAIN);
    assert(ps2_menu_activate(&screen, 6, &request) == PS2_MENU_INVALID);
    assert(ps2_menu_activate(&screen, 5, &request) == PS2_MENU_NAVIGATE);
    assert(screen == DC_SCREEN_OPTIONS && ps2_menu_count(screen) == 6);
    assert(ps2_menu_item(screen, 0, &it) == 0 && it.label_id == 9514);
    assert(ps2_menu_activate(&screen, 4, &request) == PS2_MENU_SETTING);
    assert(ps2_menu_activate(&screen, 5, &request) == PS2_MENU_NAVIGATE);
    assert(screen == DC_SCREEN_MAIN);
    screen = DC_SCREEN_OPTIONS;
    assert(ps2_menu_back(&screen) == 5 && screen == DC_SCREEN_MAIN);
    screen = DC_SCREEN_HISTORY;
    assert(ps2_menu_count(screen) == 0);
    assert(ps2_menu_back(&screen) == 3 && screen == DC_SCREEN_MAIN);

    /* Every item is reachable by its own hit rect. */
    for(screen = DC_SCREEN_MAIN; screen < DC_SCREEN_COUNT; ++screen)
        for(i = 0; i < ps2_menu_count(screen); ++i) {
            assert(ps2_menu_item(screen, i, &it) == 0);
            if(screen == DC_SCREEN_GAME_SETTINGS && i == 0)
                assert(ps2_menu_hit(screen, it.x + it.w / 2, it.y + it.h / 2) == -1);
            else if((screen == DC_SCREEN_GAME_SETTINGS && (i == 2 || i == 3)) ||
                    (screen == DC_SCREEN_SETTINGS_DIALOG &&
                     ((i == 9 || i == 10) || (i >= 11 && i <= 13))) ||
                    (screen == DC_SCREEN_CIV_DIALOG && i < 12 && i % 4 >= 2))
                assert(it.w == 0 && it.h == 0);
            else
                assert(ps2_menu_hit(screen, it.x + it.w / 2, it.y + it.h / 2) == i);
        }
}

int main(int argc, char **argv) {
    if(argc != 2) {
        fprintf(stderr, "usage: %s AGE2.ELF\n", argv[0]);
        return 2;
    }
    test_sector_reads();
    test_ui_tables(argv[1]);
    test_navigation();
    ps2_ui_unload();
    puts("menu_layout: ok");
    return 0;
}
