/* The Hotkeys screen: every action with keyboard, pad and mouse, and that its
 * texts fit in the five languages. With a folder, writes its pictures there. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dc_hotkeys.h"
#include "drs.h"

enum { UP, DOWN, LEFT, RIGHT };
enum { ENTER = 0x0D, ESCAPE = 0x1B, PAGE_DOWN = 0x22, END = 0x23, HOME = 0x24 };

static uint16_t pixels[640 * 448], colors[256];
static uint8_t *pictures[3];
static size_t sizes[3];
static int overflows;
static const char *language;

static void room(void *context, int font, int x, int w, const char *text) {
    const int width = ps2_ui_text_width(font, text);
    (void)context;
    if(width > w) {
        printf("%s: \"%s\" at %d takes %d of %d\n", language, text, x, width, w);
        ++overflows;
    }
}

static void draw(const dc_hotkeys_t *h, const char *folder, const char *name) {
    const dc_hotkeys_draw_t d = {NULL, {pixels, 640, 640, 448}, colors, pictures[0], pictures[1],
                                 pictures[2], sizes[0], sizes[1], sizes[2], room};
    char path[512];
    FILE *f;
    assert(dc_hotkeys_draw(h, &d) == 0);
    if(folder == NULL || name == NULL)
        return;
    snprintf(path, sizeof path, "%s/%s-%s.ppm", folder, name, language);
    f = fopen(path, "wb");
    assert(f != NULL);
    fprintf(f, "P6\n640 448\n255\n");
    for(int i = 0; i < 640 * 448; ++i) {
        fputc((pixels[i] >> 11) << 3, f);
        fputc((pixels[i] >> 5 & 63) << 2, f);
        fputc((pixels[i] & 31) << 3, f);
    }
    fclose(f);
}

static void load(const char *data) {
    static const int32_t ids[3] = {DC_HOTKEYS_SCREEN, DC_HOTKEYS_DIALOG, DC_HOTKEYS_TILE};
    drs_archive_t ar;
    uint8_t rgb[256][3];
    FILE *f = fopen(data, "rb");
    assert(f != NULL && drs_open_archive(f, 1, &ar) == 0);
    assert(drs_load_palette(f, &ar, DC_HOTKEYS_PALETTE, rgb) == 0);
    for(int i = 0; i < 256; ++i)
        colors[i] = (uint16_t)((rgb[i][0] & 0xF8) << 8 | (rgb[i][1] & 0xFC) << 3 | rgb[i][2] >> 3);
    for(int i = 0; i < 3; ++i) {
        uint32_t off, size;
        assert(drs_find(&ar, "slp", ids[i], &off, &size) == 0);
        assert(drs_read_blob(f, off, size, &pictures[i]) == 0);
        sizes[i] = size;
    }
    drs_close_archive(&ar);
    fclose(f);
}

static int row_of(const dc_hotkeys_t *h, int index) {
    for(int i = 0; i < h->lists[1].count; ++i)
        if(h->items[i] == index)
            return i;
    return -1;
}

static void keyboard_only(void) {
    ps2_hotkeys_t keys, defaults;
    dc_hotkeys_t h;
    const int stop = ps2_hotkey_index(0, 5), build = ps2_hotkey_index(0, 0);
    ps2_hotkeys_defaults(&keys);
    defaults = keys;
    dc_hotkeys_open(&h, &keys, 1);
    assert(h.focus == DC_HOTKEYS_GROUPS && !h.entered && h.lists[0].count == 14);
    /* by name, like the list of the original */
    for(int i = 1; i < h.lists[1].count; ++i)
        assert(strcmp(ps2_ui_string(ps2_hotkey_name(h.items[i - 1])),
                      ps2_ui_string(ps2_hotkey_name(h.items[i]))) <= 0);
    /* the arrows change of list, and go on inside after Enter */
    assert(dc_hotkeys_key(&h, 0x27, 0, 0) && h.focus == DC_HOTKEYS_ITEMS && h.sound == 0x40FF);
    assert(dc_hotkeys_key(&h, ENTER, 0, 0) && h.entered);
    assert(dc_hotkeys_key(&h, 0x25, 0, 0) && h.focus == DC_HOTKEYS_GROUPS && h.entered);
    assert(dc_hotkeys_key(&h, 0x28, 0, 0) && h.lists[0].selected == 1);
    assert(ps2_hotkey_group(h.items[0]) == 1);
    assert(dc_hotkeys_key(&h, 0x26, 0, 0) && h.lists[0].selected == 0);
    assert(dc_hotkeys_key(&h, 0x27, 0, 0) && h.focus == DC_HOTKEYS_ITEMS && h.entered);
    assert(dc_hotkeys_key(&h, END, 0, 0) && h.lists[1].selected == h.lists[1].count - 1);
    assert(dc_hotkeys_key(&h, HOME, 0, 0) && h.lists[1].selected == 0 && h.lists[1].first == 0);
    assert(dc_hotkeys_key(&h, PAGE_DOWN, 0, 0) && h.lists[1].selected > 1);
    dc_hotkeys_key(&h, HOME, 0, 0);
    while(h.items[h.lists[1].selected] != stop)
        assert(dc_hotkeys_key(&h, 0x28, 0, 0));
    /* Enter takes a key: Esc leaves, digits and F10 are not for it */
    assert(dc_hotkeys_key(&h, ENTER, 0, 0) && h.capture);
    h.sound = 0;
    assert(dc_hotkeys_key(&h, ESCAPE, 0, 0) && !h.capture && h.sound == 0x4028 && h.entered);
    dc_hotkeys_key(&h, ENTER, 0, 0);
    assert(dc_hotkeys_key(&h, '5', 0, 0) && !h.capture && memcmp(&keys, &defaults, sizeof keys) == 0);
    dc_hotkeys_key(&h, ENTER, 0, 0);
    assert(dc_hotkeys_key(&h, 0x79, 0, 0) && !h.capture && !h.changed);
    dc_hotkeys_key(&h, ENTER, 0, 0);
    assert(!dc_hotkeys_key(&h, 0x11, PS2_KEY_CTRL, 0) && h.capture);
    assert(!dc_hotkeys_key(&h, 'J', PS2_KEY_CTRL, 1) && h.capture);
    h.sound = 0;
    assert(dc_hotkeys_key(&h, 'J', PS2_KEY_CTRL, 0) && !h.capture && !h.warning && h.changed);
    assert(keys.key[stop] == 'J' && keys.mods[stop] == PS2_KEY_CTRL && h.sound == 0);
    /* the key of another: it loses it and the warning comes */
    dc_hotkeys_key(&h, ENTER, 0, 0);
    assert(dc_hotkeys_key(&h, defaults.key[build], 0, 0) && h.warning && h.sound == 0x4028);
    assert(keys.key[build] == 0 && keys.key[stop] == defaults.key[build]);
    /* Reset asks; No leaves it */
    assert(dc_hotkeys_key(&h, ESCAPE, 0, 0) && !h.entered && !h.closed);
    assert(dc_hotkeys_key(&h, 0x28, 0, 0) && h.focus == DC_HOTKEYS_CHANGE);
    assert(dc_hotkeys_key(&h, 0x27, 0, 0) && h.focus == DC_HOTKEYS_RESET);
    assert(dc_hotkeys_key(&h, ENTER, 0, 0) && h.dialog == DC_HOTKEYS_ASK_RESET && !h.warning);
    assert(dc_hotkeys_key(&h, 0x27, 0, 0) && h.no);
    assert(dc_hotkeys_key(&h, ENTER, 0, 0) && h.dialog == DC_HOTKEYS_NO_DIALOG);
    assert(keys.key[stop] == defaults.key[build]);
    dc_hotkeys_key(&h, ENTER, 0, 0);
    assert(dc_hotkeys_key(&h, ENTER, 0, 0) && keys.key[stop] == defaults.key[stop]);
    /* Reset all */
    assert(dc_hotkeys_key(&h, 0x27, 0, 0) && h.focus == DC_HOTKEYS_RESET_ALL);
    dc_hotkeys_key(&h, ENTER, 0, 0);
    assert(h.dialog == DC_HOTKEYS_ASK_ALL);
    assert(dc_hotkeys_key(&h, ENTER, 0, 0) && memcmp(&keys, &defaults, sizeof keys) == 0);
    assert(dc_hotkeys_key(&h, ESCAPE, 0, 0) && h.closed);
}

static void pad_only(void) {
    ps2_hotkeys_t keys;
    dc_hotkeys_t h;
    ps2_hotkeys_defaults(&keys);
    dc_hotkeys_open(&h, &keys, 1);
    assert(dc_hotkeys_input(&h, RIGHT, 0, 0) && dc_hotkeys_input(&h, -1, 1, 0) && h.entered);
    assert(dc_hotkeys_input(&h, DOWN, 0, 0) && h.lists[1].selected == 1);
    assert(dc_hotkeys_input(&h, -1, 1, 0) && h.capture);
    assert(!dc_hotkeys_input(&h, DOWN, 0, 0) && !dc_hotkeys_input(&h, -1, 1, 0) && h.capture);
    assert(dc_hotkeys_input(&h, -1, 0, 1) && !h.capture && !h.closed);
    assert(dc_hotkeys_input(&h, -1, 0, 1) && !h.entered && dc_hotkeys_input(&h, UP, 0, 0));
    assert(h.focus == DC_HOTKEYS_BACK);
    /* the cross repeats inside a list */
    h.focus = DC_HOTKEYS_ITEMS;
    h.entered = 1;
    h.lists[1].selected = 0;
    assert(dc_hotkeys_update(&h, 1000, 0, 0, 0, DOWN) && h.lists[1].selected == 1);
    assert(!dc_hotkeys_update(&h, 1200, 0, 0, 0, DOWN));
    assert(dc_hotkeys_update(&h, 1250, 0, 0, 0, DOWN) && h.lists[1].selected == 2);
    assert(!dc_hotkeys_update(&h, 1260, 0, 0, 0, -1));
    h.entered = 0;
    h.focus = DC_HOTKEYS_BACK;
    assert(dc_hotkeys_input(&h, -1, 1, 0) && h.closed);
}

static void mouse_only(void) {
    ps2_hotkeys_t keys;
    dc_hotkeys_t h;
    ps2_hotkeys_defaults(&keys);
    dc_hotkeys_open(&h, &keys, 1);
    /* second group; its bar, held */
    assert(dc_hotkeys_press(&h, 0x40, 0x81 + 30, 1000) && h.lists[0].selected == 1 && h.entered);
    assert(h.lists[1].count == 35 || h.lists[1].count > 20);
    assert(dc_hotkeys_press(&h, 0xF6 + 0x172 - 8, 0x81 + 0xB4 - 7, 1000) && h.lists[1].first == 1);
    assert(!dc_hotkeys_update(&h, 1100, 0xF6 + 0x172 - 8, 0x81 + 0xB4 - 7, 1, -1));
    assert(dc_hotkeys_update(&h, 1250, 0xF6 + 0x172 - 8, 0x81 + 0xB4 - 7, 1, -1));
    assert(h.lists[1].first == 2);
    assert(dc_hotkeys_update(&h, 1260, 0, 0, 0, -1) && !h.part);
    /* twice on a row takes a key; anywhere else leaves it */
    assert(dc_hotkeys_press(&h, 0x100, 0x81 + 25, 2000) && h.lists[1].selected == 3 && !h.capture);
    assert(dc_hotkeys_press(&h, 0x100, 0x81 + 25, 2300) && h.capture);
    assert(dc_hotkeys_update(&h, 2400, 0, 0, 0, -1) && h.cursor);
    assert(dc_hotkeys_press(&h, 5, 5, 3000) && !h.capture && !h.entered);
    assert(dc_hotkeys_press(&h, 0x120, 0x160, 4000) && h.capture);
    assert(dc_hotkeys_press(&h, 0x1B0, 0x160, 5000) && h.dialog == DC_HOTKEYS_ASK_RESET);
    assert(!dc_hotkeys_press(&h, 5, 5, 5100));
    assert(dc_hotkeys_press(&h, 95 + 270, 149 + 120, 5200) && !h.dialog && !h.changed);
    assert(dc_hotkeys_press(&h, 0xF0, 0x190, 6000) && h.closed);
}

int main(int argc, char **argv) {
    static const char *const names[] = {"EN", "FR", "GR", "IT", "SP"};
    const char *folder = argc > 4 ? argv[4] : NULL;
    ps2_hotkeys_t keys;
    dc_hotkeys_t h;
    if(argc < 4) {
        fprintf(stderr, "usage: dc_hotkeys_test AGE2.ELF LANG ALL_DATA.BIN [pictures]\n");
        return 2;
    }
    assert(ps2_ui_load(argv[1]) == 0);
    load(argv[3]);
    keyboard_only();
    pad_only();
    mouse_only();
    for(int i = 0; i < 5; ++i) {
        assert(ps2_ui_select_language(argv[2], i) == 0);
        language = names[i];
        ps2_hotkeys_defaults(&keys);
        dc_hotkeys_open(&h, &keys, 1);
        draw(&h, folder, "groups");
        for(int group = 0; group < PS2_HOTKEY_GROUPS; ++group) {
            h.lists[0].selected = group;
            dc_hotkeys_input(&h, RIGHT, 0, 0);
            dc_hotkeys_open(&h, &keys, 1);
            h.entered = 1;
            for(int j = 0; j < group; ++j)
                dc_hotkeys_input(&h, DOWN, 0, 0);
            h.focus = DC_HOTKEYS_ITEMS;
            for(int j = 0; j < h.lists[1].count; ++j) {
                draw(&h, folder, group == 1 && j == 12 ? "game" : NULL);
                dc_hotkeys_input(&h, DOWN, 0, 0);
            }
        }
        assert(row_of(&h, ps2_hotkey_index(13, 0)) >= 0);
        dc_hotkeys_input(&h, -1, 1, 0);
        dc_hotkeys_update(&h, 100, 0, 0, 0, -1);
        h.warning = 1;
        draw(&h, folder, "capture");
        h.capture = 0;
        h.dialog = DC_HOTKEYS_ASK_RESET;
        draw(&h, folder, "reset");
        h.dialog = DC_HOTKEYS_ASK_ALL;
        draw(&h, folder, "all");
        dc_hotkeys_open(&h, &keys, 0);
        draw(&h, folder, "nokeyboard");
        assert(dc_hotkeys_input(&h, -1, 1, 0) && h.closed);
    }
    for(int i = 0; i < 3; ++i)
        free(pictures[i]);
    printf("dc_hotkeys_test: ok, %d texts without room\n", overflows);
    assert(overflows == 0);
    return 0;
}
