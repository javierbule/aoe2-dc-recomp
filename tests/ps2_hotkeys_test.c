/* The table of hotkeys, how a key changes, the keyboard and the save of a
 * player with changed keys. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ps2_hotkeys.h"
#include "ps2_player_profile.h"
#include "ps2_ui.h"

static ps2_hotkeys_t keys;

static int at(int group, int item) {
    const int index = ps2_hotkey_index(group, item);
    assert(index >= 0 && ps2_hotkey_group(index) == group && ps2_hotkey_item(index) == item);
    return index;
}

static const char *text(int index) {
    static char out[64];
    ps2_hotkey_text(keys.key[index], keys.mods[index], out, sizeof out);
    return out;
}

static void table(const char *languages) {
    int count = 0;
    ps2_hotkeys_defaults(&keys);
    assert(ps2_hotkey_index(0, 3) < 0 && ps2_hotkey_index(14, 0) < 0);
    for(int i = 0; i < PS2_HOTKEY_COUNT; ++i) {
        count += keys.key[i] != 0;
        /* nobody shares a key by default */
        assert(ps2_hotkeys_find(&keys, ps2_hotkey_group(i), keys.key[i], keys.mods[i]) ==
               ps2_hotkey_item(i) || ps2_hotkeys_find(&keys, ps2_hotkey_group(i), keys.key[i],
               keys.mods[i]) == i);
        assert(ps2_ui_string(ps2_hotkey_name(i))[0] != '\0');
    }
    assert(count == PS2_HOTKEY_COUNT);
    assert(strcmp(text(at(1, 0x1B)), "Ctrl-M") == 0);
    assert(keys.key[at(1, 0x37)] == 0x72 && keys.mods[at(1, 0x37)] == 0); /* F3, pause */
    assert(keys.key[at(1, 0x14)] == 0x6B && keys.key[at(1, 0x15)] == 0x6D);
    assert(keys.key[at(0, 11)] == 'G' && keys.key[at(0, 12)] == 0x2E);
    for(int language = 0; language < 5; ++language) {
        assert(ps2_ui_select_language(languages, language) == 0);
        ps2_hotkeys_defaults(&keys);
        for(int i = 0; i < PS2_HOTKEY_COUNT; ++i) {
            assert(ps2_ui_string(ps2_hotkey_name(i))[0] != '\0');
            assert(text(i)[0] != '\0' && ps2_hotkey_allowed(keys.key[i]));
        }
        for(int group = 0; group < PS2_HOTKEY_GROUPS; ++group)
            assert(ps2_ui_string(ps2_hotkey_group_name(group))[0] != '\0');
    }
    assert(ps2_ui_select_language(languages, 0) == 0);
}

static void change(void) {
    const int stop = at(0, 5), house = at(3, 0), pause = at(1, 0x37), left = at(2, 0);
    ps2_hotkeys_saved_t saved;
    ps2_hotkeys_t again;
    ps2_hotkeys_defaults(&keys);
    ps2_hotkeys_save(&keys, saved);
    for(int i = 0; i < PS2_HOTKEY_COUNT; ++i)
        assert(saved[i][0] == 0 && saved[i][1] == 0);
    /* another group may have the same key: E heals and builds houses */
    assert(keys.key[house] == 'E' && keys.key[at(0, 9)] == 'E');
    assert(ps2_hotkeys_assign(&keys, stop, 'J', PS2_KEY_ALT | PS2_KEY_SHIFT) < 0);
    assert(keys.key[stop] == 'J' && keys.mods[stop] == (PS2_KEY_ALT | PS2_KEY_SHIFT));
    /* one of the same group loses it */
    assert(ps2_hotkeys_assign(&keys, stop, 'G', 0) == at(0, 11));
    assert(keys.key[at(0, 11)] == 0 && keys.mods[at(0, 11)] == 0);
    /* the ones of the game are against every group, and those of scrolling */
    assert(ps2_hotkeys_assign(&keys, stop, 0x72, 0) == pause && keys.key[pause] == 0);
    assert(ps2_hotkeys_assign(&keys, pause, 0x25, 0) == left && keys.key[left] == 0);
    ps2_hotkeys_save(&keys, saved);
    ps2_hotkeys_load(&again, (const uint8_t (*)[2])saved);
    assert(memcmp(&again, &keys, sizeof keys) == 0);
    /* 25B8B0 leaves the modifiers of before with the key of the default */
    ps2_hotkeys_assign(&keys, stop, 'J', PS2_KEY_CTRL);
    ps2_hotkeys_reset(&keys, stop);
    assert(keys.key[stop] == 'S' && keys.mods[stop] == PS2_KEY_CTRL);
    ps2_hotkeys_assign(&keys, stop, 'J', 0);
    ps2_hotkeys_reset(&keys, stop);
    assert(keys.key[stop] == 'S' && keys.mods[stop] == 0);
    for(int key = '0'; key <= '9'; ++key)
        assert(!ps2_hotkey_allowed(key));
    assert(!ps2_hotkey_allowed(0x79) && !ps2_hotkey_allowed(0) && ps2_hotkey_allowed('Q'));
    assert(ps2_hotkey_of_action(0x7B) == at(0, 11) && ps2_hotkey_of_action(0x5) == at(0, 5));
    assert(ps2_hotkey_of_action(0x7777) < 0);
}

static int next(ps2_keyboard_t *kb, int key, int mods, int down, int repeat) {
    ps2_key_event_t e;
    return ps2_keyboard_next(kb, &e) && e.key == key && e.mods == mods && e.down == down &&
           e.repeat == repeat;
}

static void keyboard(void) {
    static ps2_keyboard_t kb;
    ps2_key_event_t e;
    const ps2_keyboard_packet_t none = {0}, a = {0, 0, {4}}, ab = {0, 0, {4, 5}},
        ctrl_m = {1, 0, {0x10}}, pad8 = {0, 0, {0x60}}, pad8_num = {0, 1, {0x60}}, left = {0, 0, {0x50}};
    ps2_keyboard_packet(&kb, &a, 1000);
    assert(next(&kb, 'A', 0, 1, 0) && !ps2_keyboard_next(&kb, &e));
    ps2_keyboard_packet(&kb, &a, 1016);
    assert(!ps2_keyboard_next(&kb, &e));
    ps2_keyboard_repeat(&kb, 1500);
    assert(!ps2_keyboard_next(&kb, &e));
    ps2_keyboard_repeat(&kb, 1501);
    assert(next(&kb, 'A', 0, 1, 1));
    ps2_keyboard_repeat(&kb, 1551);
    assert(!ps2_keyboard_next(&kb, &e));
    ps2_keyboard_repeat(&kb, 1552);
    assert(next(&kb, 'A', 0, 1, 1));
    ps2_keyboard_packet(&kb, &ab, 1560);
    assert(next(&kb, 'B', 0, 1, 0));
    ps2_keyboard_packet(&kb, &none, 1570);
    assert(next(&kb, 'A', 0, 0, 0) && next(&kb, 'B', 0, 0, 0));
    ps2_keyboard_repeat(&kb, 9000);
    assert(!ps2_keyboard_next(&kb, &e));
    ps2_keyboard_packet(&kb, &ctrl_m, 9100);
    assert(ps2_keyboard_mods(&kb) == PS2_KEY_CTRL);
    while(ps2_keyboard_next(&kb, &e))
        if(e.key == 'M')
            assert(e.mods == PS2_KEY_CTRL && e.down);
    ps2_keyboard_packet(&kb, &none, 9200);
    assert(ps2_keyboard_mods(&kb) == 0);
    while(ps2_keyboard_next(&kb, &e)) {}
    ps2_keyboard_packet(&kb, &pad8, 9300); /* without Num Lock it is an arrow */
    assert(next(&kb, 0x26, 0, 1, 0));
    ps2_keyboard_packet(&kb, &pad8_num, 9310);
    assert(kb.held[0x68] && !kb.held[0x26]);
    while(ps2_keyboard_next(&kb, &e)) {}
    ps2_hotkeys_defaults(&keys);
    { /* 2456A0 and 245590: the wheel and the side button */
        const int up = at(PS2_HOTKEY_SCROLL, 2);
        const int key = keys.key[up], mods = keys.mods[up];
        int go[2] = {9, 9};
        char name[64];
        ps2_keyboard_wheel(&kb, &keys, -2, go);
        assert(go[0] == 0 && go[1] == 0);
        for(int i = 0; i < 2; ++i)
            assert(next(&kb, 0xFF, 0, 1, 0) && next(&kb, 0xFF, 0, 0, 0));
        keys.key[up] = 0xFF;
        keys.mods[up] = 0;
        ps2_keyboard_wheel(&kb, &keys, -3, go);
        assert(go[0] == 0 && go[1] == -3 && !ps2_keyboard_next(&kb, &e));
        ps2_keyboard_wheel(&kb, &keys, 1, go);
        assert(go[1] == 0 && next(&kb, 0xFE, 0, 1, 0) && next(&kb, 0xFE, 0, 0, 0));
        ps2_keyboard_wheel(&kb, NULL, 0, NULL);
        for(int k = 0; k < 2; ++k) {
            ps2_keyboard_side(&kb, k);
            assert(next(&kb, 0xFC - k, 0, 1, 0) && next(&kb, 0xFC - k, 0, 0, 0) &&
                   !ps2_keyboard_next(&kb, &e));
        }
        keys.key[up] = (uint8_t)key;
        keys.mods[up] = (uint8_t)mods;
        for(int k = 0xFB; k <= 0xFF; k += k == 0xFC ? 2 : 1) {
            ps2_hotkey_text(k, 0, name, sizeof name);
            printf("mouse key %02X: %s\n", k, name);
            assert(ps2_hotkey_allowed(k) && name[0] != '\0');
        }
    }
    ps2_keyboard_packet(&kb, &left, 9400);
    assert(ps2_hotkeys_scroll(&keys, &kb, 0) && !ps2_hotkeys_scroll(&keys, &kb, 1));
    for(int i = 0; i < 4; ++i) { /* the four arrows: left, right, up, down */
        const ps2_keyboard_packet_t arrow = {0, 0, {(uint8_t)"\x50\x4F\x52\x51"[i]}};
        ps2_keyboard_packet(&kb, &arrow, 9410);
        for(int k = 0; k < 4; ++k)
            assert(ps2_hotkeys_scroll(&keys, &kb, k) == (k == i));
    }
    ps2_keyboard_gone(&kb); /* unplugged with a key down */
    assert(!ps2_hotkeys_scroll(&keys, &kb, 3) && kb.last == 0);
    for(int i = 0; i < 100; ++i) { /* nobody reads: it only forgets, no more */
        ps2_keyboard_packet(&kb, &ab, 10000);
        ps2_keyboard_packet(&kb, &none, 10001);
    }
    for(int i = 0; ps2_keyboard_next(&kb, &e); ++i)
        assert(i < PS2_KEYBOARD_EVENTS);
}

static void profile(void) {
    ps2_player_profiles_t *in = calloc(1, sizeof *in), *out = calloc(1, sizeof *out);
    uint8_t *data = malloc(PS2_PLAYER_PROFILE_FILE_MAX);
    size_t size, plain;
    assert(in != NULL && out != NULL && data != NULL);
    in->count = 2;
    assert(ps2_player_profile_init(&in->profiles[0], "PLAYER") == 0);
    assert(ps2_player_profile_init(&in->profiles[1], "ANA") == 0);
    assert(ps2_player_profiles_encode(in, data, PS2_PLAYER_PROFILE_FILE_MAX, &plain) == 0);
    assert(plain == 16 + 2 * PS2_PLAYER_PROFILE_RECORD_SIZE + 4 && data[4] == 3); /* as before */
    assert(ps2_player_profiles_decode(data, plain, out) == 0);
    assert(memcmp(in->profiles, out->profiles, sizeof in->profiles) == 0);
    ps2_hotkeys_defaults(&keys);
    ps2_hotkeys_assign(&keys, at(0, 5), 'G', PS2_KEY_CTRL | PS2_KEY_SHIFT);
    ps2_hotkeys_assign(&keys, at(1, 0x37), 'P', 0);
    ps2_hotkeys_save(&keys, in->profiles[1].hotkeys);
    assert(ps2_player_profiles_encode(in, data, PS2_PLAYER_PROFILE_FILE_MAX, &size) == 0);
    /* P was Pack: three changes */
    assert(size == plain + 3 * 4 && data[4] == 4);
    assert(ps2_player_profiles_decode(data, size, out) == 0);
    assert(memcmp(in->profiles, out->profiles, sizeof in->profiles) == 0);
    for(size_t cut = 20; cut < size; ++cut) {
        const uint32_t crc = ps2_save_crc32(data, cut - 4);
        uint8_t *copy = malloc(cut);
        memcpy(copy, data, cut);
        for(int i = 0; i < 4; ++i)
            copy[cut - 4 + (size_t)i] = (uint8_t)(crc >> (8 * i));
        assert(ps2_player_profiles_decode(copy, cut, out) == (cut >= plain && (cut - plain) % 4 == 0 ? 0 : -1));
        free(copy);
    }
    { /* a file of version 3 never had them */
        uint32_t crc;
        data[4] = 3;
        crc = ps2_save_crc32(data, size - 4);
        for(int i = 0; i < 4; ++i)
            data[size - 4 + (size_t)i] = (uint8_t)(crc >> (8 * i));
        assert(ps2_player_profiles_decode(data, size, out) == -1);
        data[4] = 4;
    }
    for(int field = 0; field < 4; ++field) { /* a player, a key or modifiers that do not exist */
        uint8_t *entry = data + plain - 4;
        const uint8_t kept = entry[field], bad[4] = {2, PS2_HOTKEY_COUNT, 1, 8};
        uint32_t crc;
        entry[field] = bad[field];
        crc = ps2_save_crc32(data, size - 4);
        for(int i = 0; i < 4; ++i)
            data[size - 4 + (size_t)i] = (uint8_t)(crc >> (8 * i));
        assert(ps2_player_profiles_decode(data, size, out) == (field == 2 ? 0 : -1));
        entry[field] = kept;
    }
    for(int i = 0; i < PS2_HOTKEY_COUNT; ++i) { /* the largest */
        in->profiles[1].hotkeys[i][0] = 'A';
        in->profiles[1].hotkeys[i][1] = PS2_HOTKEY_CHANGED | 7;
    }
    in->profiles[1].net = in->profiles[1].setup; /* the room of a game of two */
    in->video = 1;
    in->count = PS2_PLAYER_PROFILE_LIMIT;
    for(int i = 0; i < PS2_PLAYER_PROFILE_LIMIT; ++i)
        in->profiles[i] = in->profiles[1];
    assert(ps2_player_profiles_encode(in, data, PS2_PLAYER_PROFILE_FILE_MAX, &size) == 0);
    assert(size == PS2_PLAYER_PROFILE_FILE_MAX && ps2_player_profiles_decode(data, size, out) == 0);
    printf("profile: %u bytes a player, 4 more a key; %u with all the keys\n",
           (unsigned)PS2_PLAYER_PROFILE_RECORD_SIZE,
           (unsigned)(PS2_PLAYER_PROFILE_RECORD_SIZE + 4 * PS2_HOTKEY_COUNT));
    free(in);
    free(out);
    free(data);
}

int main(int argc, char **argv) {
    if(argc < 3) {
        fprintf(stderr, "usage: ps2_hotkeys_test AGE2.ELF LANG\n");
        return 2;
    }
    assert(ps2_ui_load(argv[1]) == 0);
    table(argv[2]);
    change();
    keyboard();
    profile();
    ps2_ui_unload();
    printf("ps2_hotkeys_test: ok\n");
    return 0;
}
