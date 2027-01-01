#include "ps2_hotkeys.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ps2_ui.h"

/* 27C390 (names), 27E4A0 (keys) and 1C1350: group, item, key, modifiers, string
 * of the name and string with the key in the language of the game. */
static const struct {
    uint8_t group, item, key, mods;
    uint16_t name, letter;
} items[PS2_HOTKEY_COUNT] = {
    {0, 0, 0x42, 0, 19214, 4151}, {0, 1, 0x56, 0, 19215, 4154}, {0, 2, 0x52, 0, 19224, 4173},
    {0, 5, 0x53, 0, 19216, 4152}, {0, 6, 0x4C, 0, 19225, 4174}, {0, 7, 0x50, 0, 19241, 4171},
    {0, 8, 0x55, 0, 19242, 4172}, {0, 9, 0x45, 0, 19221, 4168}, {0, 10, 0x43, 0, 19222, 4169},
    {0, 11, 0x47, 0, 19012, 4188}, {0, 12, 0x2E, 0, 19000, 0}, {0, 13, 0x49, 0, 19002, 4156},
    {0, 14, 0x54, 0, 19220, 4158}, {1, 20, 0x6B, 0, 19004, 0}, {1, 21, 0x6D, 0, 19005, 0},
    {1, 22, 0xBE, 0, 19023, 0}, {1, 23, 0x24, 0, 19024, 0}, {1, 24, 0x74, 0, 19736, 0},
    {1, 25, 0x20, 0, 19025, 0}, {1, 26, 0x48, 0, 19026, 4159}, {1, 27, 0x4D, 1, 19027, 4163},
    {1, 28, 0x21, 0, 19028, 0}, {1, 29, 0x22, 0, 19029, 0}, {1, 30, 0x73, 0, 19268, 0},
    {1, 31, 0x42, 1, 19269, 4161}, {1, 32, 0x41, 1, 19270, 4153}, {1, 33, 0x4C, 1, 19271, 4165},
    {1, 34, 0x4B, 1, 19272, 4164}, {1, 35, 0x44, 1, 19273, 4162}, {1, 36, 0x59, 1, 19274, 4166},
    {1, 37, 0x53, 1, 19275, 4184}, {1, 38, 0x49, 1, 19276, 4185}, {1, 39, 0x55, 1, 19277, 4167},
    {1, 41, 0xBC, 0, 19068, 0}, {1, 42, 0x46, 2, 19289, 4170}, {1, 43, 0x56, 1, 19290, 4183},
    {1, 44, 0x47, 1, 19291, 4187}, {1, 45, 0x5A, 1, 19292, 4189}, {1, 46, 0x43, 2, 19293, 4192},
    {1, 47, 0x52, 2, 19294, 4193}, {1, 48, 0x4E, 2, 19295, 4194}, {1, 51, 0x44, 2, 19298, 4195},
    {1, 53, 0x4F, 2, 19300, 4196}, {1, 54, 0x54, 2, 19301, 4197}, {1, 55, 0x72, 0, 19323, 0},
    {2, 0, 0x25, 0, 19006, 0}, {2, 1, 0x27, 0, 19007, 0}, {2, 2, 0x26, 0, 19008, 0},
    {2, 3, 0x28, 0, 19009, 0}, {3, 0, 0x45, 0, 19213, 16344}, {3, 1, 0x49, 0, 19236, 16157},
    {3, 2, 0x53, 0, 19063, 16131}, {3, 3, 0x44, 0, 19067, 16144}, {3, 4, 0x42, 0, 19064, 16135},
    {3, 5, 0x50, 0, 19210, 16202}, {3, 6, 0x4D, 0, 19237, 16161}, {3, 7, 0x57, 0, 19211, 16203},
    {3, 8, 0x54, 0, 19201, 16178}, {3, 9, 0x4A, 0, 19204, 16156}, {3, 10, 0xBF, 0, 19264, 16185},
    {3, 12, 0x46, 0, 19200, 16149}, {3, 13, 0x41, 0, 19062, 16128}, {3, 14, 0x4C, 0, 19206, 16171},
    {3, 15, 0x59, 0, 19065, 16138}, {3, 16, 0x4E, 0, 19238, 16164}, {3, 17, 0x4B, 0, 19205, 16169},
    {3, 18, 0x55, 0, 19208, 16176}, {3, 19, 0x4F, 0, 19209, 16182}, {3, 20, 0x56, 0, 19066, 16142},
    {3, 23, 0x5A, 0, 19283, 16464}, {3, 24, 0x47, 0, 19288, 16487}, {3, 25, 0x52, 0, 19202, 16495},
    {3, 26, 0x51, 0, 19203, 16504}, {3, 27, 0x58, 0, 19243, 4155}, {4, 0, 0x43, 0, 19054, 16121},
    {4, 6, 0x42, 0, 19319, 4191}, {4, 7, 0x57, 0, 19324, 4709}, {5, 0, 0x46, 0, 19045, 16090},
    {5, 1, 0x54, 0, 19044, 16089}, {5, 2, 0x41, 0, 19059, 16436}, {5, 3, 0x43, 0, 19055, 16287},
    {5, 4, 0x52, 0, 19279, 16426}, {5, 5, 0x44, 0, 19280, 16424}, {5, 7, 0x50, 0, 19284, 16443},
    {5, 8, 0x4C, 0, 19320, 16106}, {6, 0, 0x53, 0, 19035, 16079}, {6, 1, 0x45, 0, 19034, 16078},
    {7, 0, 0x41, 0, 19038, 16083}, {7, 1, 0x52, 0, 19043, 16087}, {7, 2, 0x43, 0, 19040, 16085},
    {7, 3, 0x45, 0, 19041, 16086}, {8, 0, 0x53, 0, 19060, 16326}, {8, 1, 0x43, 0, 19031, 16416},
    {8, 2, 0x4E, 0, 19030, 16068}, {9, 0, 0x52, 0, 19056, 16094}, {9, 1, 0x4E, 0, 19049, 16096},
    {9, 2, 0x41, 0, 19285, 16095}, {9, 3, 0x43, 0, 19047, 16093}, {10, 0, 0x54, 0, 19051, 16099},
    {11, 0, 0x54, 0, 19286, 16100}, {12, 1, 0x57, 0, 19303, 4701}, {12, 2, 0x51, 0, 19304, 4702},
    {12, 3, 0x45, 0, 19305, 4703}, {12, 4, 0x46, 0, 19306, 4704}, {12, 5, 0x5A, 0, 19312, 4180},
    {12, 6, 0x58, 0, 19313, 4178}, {12, 7, 0x43, 0, 19314, 4179}, {12, 8, 0x41, 0, 19315, 4175},
    {12, 9, 0x44, 0, 19316, 4176}, {12, 10, 0x4E, 0, 19317, 4157}, {12, 11, 0x4F, 0, 19318, 4177},
    {13, 0, 0x52, 0, 19321, 16097}, {13, 1, 0x54, 0, 19322, 16101},
};

static const uint16_t group_names[PS2_HOTKEY_GROUPS] = {
    20000, 20001, 20002, 20003, 20004, 20007, 20008, 20009, 20010, 20011, 20012, 20013, 20014,
    20015};

typedef struct { uint16_t id; uint8_t group, item; } button_t;
/* 27CC80, 27DA10 and 27D2E0. Some lead to items that have no name nor key. */
static const button_t buildings[] = {
    {0x4078, 3, 26}, {0x406F, 3, 25}, {0x4067, 3, 24}, {0x4050, 3, 23}, {0x3FDB, 3, 0}, {0x3FDA,
    3, 0}, {0x3FD9, 3, 0}, {0x3FD8, 3, 0}, {0x3FB7, 3, 22}, {0x3F4C, 3, 7}, {0x3F4B, 3, 7},
    {0x3F4A, 3, 5}, {0x3F39, 3, 10}, {0x3F38, 3, 10}, {0x3F37, 3, 10}, {0x401D, 3, 10}, {0x3F36,
    3, 19}, {0x3F31, 3, 18}, {0x3F30, 3, 18}, {0x3F2F, 3, 21}, {0x3F2E, 3, 21}, {0x3F2D, 3, 14},
    {0x3F2C, 3, 14}, {0x3F2B, 3, 14}, {0x3F2A, 3, 17}, {0x3F29, 3, 17}, {0x3F28, 3, 16},
    {0x3F27, 3, 16}, {0x3F26, 3, 16}, {0x3F25, 3, 16}, {0x3F24, 3, 16}, {0x3F23, 3, 6}, {0x3F22,
    3, 6}, {0x3F21, 3, 6}, {0x3F20, 3, 1}, {0x3F1F, 3, 1}, {0x3F1E, 3, 1}, {0x3F1D, 3, 1},
    {0x3F1C, 3, 9}, {0x3F1B, 3, 8}, {0x3F1A, 3, 8}, {0x3F32, 3, 8}, {0x3F15, 3, 12}, {0x3F14, 3,
    3}, {0x3F13, 3, 3}, {0x3F12, 3, 3}, {0x3F11, 3, 3}, {0x3F10, 3, 3}, {0x3F0F, 3, 20},
    {0x3F0E, 3, 20}, {0x3F0D, 3, 15}, {0x3F0C, 3, 15}, {0x3F0B, 3, 15}, {0x3F0A, 3, 15},
    {0x3F09, 3, 4}, {0x3F08, 3, 4}, {0x3F07, 3, 4}, {0x3F06, 3, 2}, {0x3F05, 3, 2}, {0x3F04, 3,
    2}, {0x3F03, 3, 2}, {0x3F02, 3, 13}, {0x3F01, 3, 13}, {0x3F00, 3, 13},
};
static const button_t units[] = {
    {0x3FFD, 13, 0}, {0x3EF1, 13, 1}, {0x40BE, 13, 1}, {0x3EF0, 13, 1}, {0x3EEF, 13, 1},
    {0x3EEE, 13, 1}, {0x3EED, 13, 1}, {0x3EEC, 13, 1}, {0x3EEB, 13, 1}, {0x3EE9, 13, 1},
    {0x3EE8, 13, 1}, {0x3EE7, 13, 1}, {0x3EE6, 13, 1}, {0x3EE5, 13, 1}, {0x4060, 4, 5}, {0x405E,
    4, 4}, {0x405C, 4, 3}, {0x405A, 4, 2}, {0x3EF9, 4, 0}, {0x403C, 8, 0}, {0x3FC6, 8, 0},
    {0x4021, 8, 1}, {0x4020, 8, 1}, {0x4057, 8, 2}, {0x3EC6, 8, 2}, {0x3EC4, 8, 2}, {0x406D, 9,
    2}, {0x4040, 9, 2}, {0x3EDF, 9, 2}, {0x4037, 9, 1}, {0x3EE0, 9, 1}, {0x3EDD, 9, 3}, {0x403E,
    9, 0}, {0x3FA1, 9, 0}, {0x3EDE, 9, 0}, {0x3EE4, 11, 0}, {0x403B, 5, 7}, {0x3F9F, 5, 3},
    {0x3EDB, 5, 2}, {0x3FB5, 5, 2}, {0x4034, 5, 2}, {0x3EDA, 5, 0}, {0x3ED9, 5, 1}, {0x4049, 5,
    8}, {0x3EEA, 5, 8}, {0x4029, 5, 5}, {0x4028, 5, 5}, {0x402D, 5, 4}, {0x402A, 5, 4}, {0x3EE3,
    10, 0}, {0x4019, 6, 1}, {0x4018, 6, 1}, {0x3ECE, 6, 1}, {0x4055, 6, 0}, {0x401B, 6, 0},
    {0x3ED1, 6, 0}, {0x3ED0, 6, 0}, {0x3ECF, 6, 0}, {0x3ED6, 7, 3}, {0x3ED8, 7, 1}, {0x3ED7, 7,
    1}, {0x401C, 7, 2}, {0x3ED5, 7, 2}, {0x4022, 7, 0}, {0x3ED4, 7, 0}, {0x3ED3, 7, 0},
};
static const button_t actions[] = {
    {0xAD, 1, 24}, {0xAF, 1, 23}, {0xAC, 1, 41}, {0xAB, 4, 7}, {0xA3, 4, 6}, {0x23, 12, 11},
    {0x16, 12, 10}, {0x22, 12, 9}, {0x21, 12, 8}, {0x25, 12, 7}, {0x24, 12, 6}, {0x26, 12, 5},
    {0x57, 12, 4}, {0x56, 12, 3}, {0x55, 12, 2}, {0x54, 12, 1}, {0xD, 1, 54}, {0xA8, 1, 53},
    {0x18, 1, 30}, {0xE, 1, 51}, {0x2A, 1, 47}, {0x29, 1, 46}, {0x28, 1, 48}, {0x32, 1, 42},
    {0xA1, 1, 22}, {0x31, 0, 12}, {0xA7, 0, 12}, {0x7B, 0, 11}, {0x1D, 0, 10}, {0x1C, 0, 9},
    {0x33, 0, 13}, {0xAE, 3, 27}, {0xAA, 3, 27}, {0xC, 3, 27}, {0x4E, 0, 6}, {0x7, 0, 6}, {0x6F,
    0, 8}, {0x6E, 0, 7}, {0x5, 0, 5}, {0x1F, 0, 2}, {0x73, 0, 1}, {0x74, 0, 0}, {0x17, 0, 14},
};

int ps2_hotkey_index(int group, int item) {
    for(int i = 0; i < PS2_HOTKEY_COUNT; ++i)
        if(items[i].group == group && items[i].item == item)
            return i;
    return -1;
}

static int valid(int index) {
    if(index >= 0 && index < PS2_HOTKEY_COUNT)
        return 1;
    fprintf(stderr, "hotkeys: there is no item %d\n", index);
    return 0;
}

int ps2_hotkey_group(int index) { return valid(index) ? items[index].group : -1; }
int ps2_hotkey_item(int index) { return valid(index) ? items[index].item : -1; }
unsigned ps2_hotkey_name(int index) { return valid(index) ? items[index].name : 0; }

unsigned ps2_hotkey_group_name(int group) {
    if(group < 0 || group >= PS2_HOTKEY_GROUPS) {
        fprintf(stderr, "hotkeys: there is no group %d\n", group);
        return 0;
    }
    return group_names[group];
}

/* 1C1070: a number in the string is the code, else its first character. */
static uint8_t default_key(int index) {
    const char *text = items[index].letter != 0 ? ps2_ui_string(items[index].letter) : "";
    int key;
    if(text[0] == '\0')
        return items[index].key;
    key = atoi(text);
    return (uint8_t)(key != 0 ? key : text[0]);
}

void ps2_hotkeys_default(ps2_hotkeys_t *keys, int index) {
    if(!valid(index))
        return;
    keys->key[index] = default_key(index);
    keys->mods[index] = items[index].mods;
}

void ps2_hotkeys_defaults(ps2_hotkeys_t *keys) {
    for(int i = 0; i < PS2_HOTKEY_COUNT; ++i)
        ps2_hotkeys_default(keys, i);
}

void ps2_hotkeys_save(const ps2_hotkeys_t *keys, ps2_hotkeys_saved_t out) {
    memset(out, 0, sizeof(ps2_hotkeys_saved_t));
    for(int i = 0; i < PS2_HOTKEY_COUNT; ++i)
        if(keys->key[i] != default_key(i) || keys->mods[i] != items[i].mods) {
            out[i][0] = keys->key[i];
            out[i][1] = keys->mods[i] | PS2_HOTKEY_CHANGED;
        }
}

void ps2_hotkeys_load(ps2_hotkeys_t *keys, const ps2_hotkeys_saved_t saved) {
    ps2_hotkeys_defaults(keys);
    for(int i = 0; i < PS2_HOTKEY_COUNT; ++i)
        if(saved[i][1] & PS2_HOTKEY_CHANGED) {
            keys->key[i] = saved[i][0];
            keys->mods[i] = saved[i][1] & (PS2_KEY_CTRL | PS2_KEY_ALT | PS2_KEY_SHIFT);
        }
}

int ps2_hotkeys_find(const ps2_hotkeys_t *keys, int group, int key, int mods) {
    if(key == 0)
        return -1;
    for(int i = 0; i < PS2_HOTKEY_COUNT; ++i)
        if(items[i].group == group && keys->key[i] == key && keys->mods[i] == mods)
            return i;
    return -1;
}

int ps2_hotkeys_conflict(const ps2_hotkeys_t *keys, int group, int key, int mods) {
    int found = -1;
    if(group == PS2_HOTKEY_GAME) {
        for(int other = 0; other < PS2_HOTKEY_GROUPS && found < 0; ++other)
            if(other != PS2_HOTKEY_GAME)
                found = ps2_hotkeys_find(keys, other, key, mods);
    } else
        found = ps2_hotkeys_find(keys, group, key, mods);
    if(found < 0)
        found = ps2_hotkeys_find(keys, PS2_HOTKEY_GAME, key, mods);
    if(found < 0)
        found = ps2_hotkeys_find(keys, PS2_HOTKEY_SCROLL, key, mods);
    return found;
}

int ps2_hotkeys_assign(ps2_hotkeys_t *keys, int index, int key, int mods) {
    int other;
    if(!valid(index))
        return -1;
    other = ps2_hotkeys_conflict(keys, items[index].group, key, mods);
    if(other >= 0)
        keys->key[other] = keys->mods[other] = 0;
    keys->key[index] = (uint8_t)key;
    keys->mods[index] = (uint8_t)mods;
    return other;
}

int ps2_hotkeys_reset(ps2_hotkeys_t *keys, int index) {
    int key, before, mods, other;
    if(!valid(index))
        return -1;
    key = default_key(index);
    before = keys->key[index];
    mods = keys->mods[index];
    other = ps2_hotkeys_conflict(keys, items[index].group, key, items[index].mods);
    if(other >= 0)
        keys->key[other] = keys->mods[other] = 0;
    keys->key[index] = (uint8_t)key;
    /* 25BBB0 puts back the modifiers read before the default ones. */
    keys->mods[index] = (uint8_t)mods;
    return before != key ? other : -1;
}

static unsigned key_name(int key) {
    static const struct { uint8_t key; uint16_t name; } names[] = {
        {0xFB, 0x4D08}, {0xFC, 0x4D07}, {0xFD, 0x4D00}, {0xFE, 0x4CFF}, {0xFF, 0x4CFE},
        {0xBF, 0x4C93}, {0xBC, 0x4CFC}, {0xDE, 0x4CFB}, {0xBA, 0x4CFA}, {0xDC, 0x4CF9},
        {0xDD, 0x4CF8}, {0xDB, 0x4CF7}, {0xC0, 0x4D09}, {0xBB, 0x4C90}, {0xBD, 0x4C91},
        {0xBE, 0x4C92}, {0x2E, 0x4C44}, {0x2D, 0x4C43}, {0x0D, 0x4C2F}, {0x09, 0x4C2D},
        {0x08, 0x4C2C}};
    for(size_t i = 0; i < sizeof names / sizeof names[0]; ++i)
        if(names[i].key == key)
            return names[i].name;
    if(key >= 0x20 && key <= 0x28)
        return 0x4C36u + (unsigned)(key - 0x20);
    if(key >= 0x60 && key <= 0x87 && key != 0x79)
        return 0x4C49u + (unsigned)(key - 0x60);
    return 0;
}

void ps2_hotkey_text(int key, int mods, char *out, size_t size) {
    const unsigned id = key_name(key);
    const char letter[2] = {(char)key, '\0'};
    const char *name = id != 0 ? ps2_ui_string(id) : letter;
    if(size == 0)
        return;
    out[0] = '\0';
    if(id == 0 && !(key >= '0' && key <= '9') && !(key >= 'A' && key <= 'Z'))
        return;
    snprintf(out, size, "%s%s%s%s", mods & PS2_KEY_CTRL ? "Ctrl-" : "",
             mods & PS2_KEY_ALT ? "Alt-" : "", mods & PS2_KEY_SHIFT ? "Shift-" : "", name);
}

int ps2_hotkey_allowed(int key) {
    return key != 0x79 && ((key >= 'A' && key <= 'Z') || key_name(key) != 0);
}

static int of_button(const button_t *list, size_t count, int id) {
    for(size_t i = 0; i < count; ++i)
        if(list[i].id == id)
            return ps2_hotkey_index(list[i].group, list[i].item);
    return -1;
}

int ps2_hotkey_of_building(int letter) {
    return of_button(buildings, sizeof buildings / sizeof buildings[0], letter);
}
int ps2_hotkey_of_unit(int letter) {
    return of_button(units, sizeof units / sizeof units[0], letter);
}
int ps2_hotkey_of_action(int action) {
    return of_button(actions, sizeof actions / sizeof actions[0], action);
}

int ps2_keyboard_key(int usage, int numlock) {
    const uint8_t *table = ps2_ui_ptr(0x48A470, 256 * 2);
    const uint8_t *pad = ps2_ui_ptr(0x48A8C0, 10 * 2);
    int key;
    if(table == NULL || pad == NULL || usage < 4 || usage > 255)
        return 0;
    key = table[usage * 2];
    if(!numlock && key >= 0x60 && key <= 0x69)
        return pad[(key - 0x60) * 2];
    return !numlock && key == 0x6E ? 0x2E : key;
}

int ps2_keyboard_mods(const ps2_keyboard_t *kb) {
    return (kb->held[0x11] ? PS2_KEY_CTRL : 0) | (kb->held[0x12] ? PS2_KEY_ALT : 0) |
           (kb->held[0x10] ? PS2_KEY_SHIFT : 0);
}

static void event(ps2_keyboard_t *kb, int key, int down, int repeat) {
    ps2_key_event_t *e;
    if(kb->count == PS2_KEYBOARD_EVENTS) {
        fprintf(stderr, "keyboard: too many keys waiting\n");
        return;
    }
    e = &kb->events[(kb->first + kb->count++) % PS2_KEYBOARD_EVENTS];
    e->key = (uint8_t)key;
    e->mods = (uint8_t)ps2_keyboard_mods(kb);
    e->down = (uint8_t)down;
    e->repeat = (uint8_t)repeat;
}

static void modifier(ps2_keyboard_t *kb, int key, int held) {
    if(held == (kb->held[key] != 0))
        return;
    kb->held[key] = held ? 0x80 : 0;
    event(kb, key, held, 0);
}

void ps2_keyboard_packet(ps2_keyboard_t *kb, const ps2_keyboard_packet_t *packet,
                         uint32_t now_ms) {
    uint8_t now[256] = {0};
    modifier(kb, 0x12, (packet->mods & 0x44) != 0);
    modifier(kb, 0x11, (packet->mods & 0x11) != 0);
    modifier(kb, 0x10, (packet->mods & 0x22) != 0);
    for(int i = 0; i < 6; ++i) {
        const int key = ps2_keyboard_key(packet->keys[i], packet->leds & 1);
        if(key == 0)
            continue;
        now[key] = 1;
        if(!kb->held[key]) {
            kb->held[key] = 0x80;
            kb->last = (uint8_t)key;
            kb->repeat_ms = now_ms + 500;
            event(kb, key, 1, 0);
        }
    }
    for(int key = 0; key < 256; ++key)
        if(kb->held[key] && !now[key] && (key < 0x10 || key > 0x12)) {
            kb->held[key] = 0;
            event(kb, key, 0, 0);
            kb->last = 0;
        }
}

void ps2_keyboard_repeat(ps2_keyboard_t *kb, uint32_t now_ms) {
    if(kb->last == 0 || !kb->held[kb->last] || (int32_t)(now_ms - kb->repeat_ms) <= 0)
        return;
    kb->repeat_ms = now_ms + 50;
    event(kb, kb->last, 1, 1);
}

void ps2_keyboard_gone(ps2_keyboard_t *kb) {
    for(int key = 0; key < 256; ++key)
        if(kb->held[key]) {
            kb->held[key] = 0;
            if(key < 0x10 || key > 0x12)
                event(kb, key, 0, 0);
        }
    kb->last = 0;
}

int ps2_keyboard_next(ps2_keyboard_t *kb, ps2_key_event_t *out) {
    if(kb->count == 0)
        return 0;
    *out = kb->events[kb->first];
    kb->first = (kb->first + 1) % PS2_KEYBOARD_EVENTS;
    --kb->count;
    return 1;
}

int ps2_hotkeys_scroll(const ps2_hotkeys_t *keys, const ps2_keyboard_t *kb, int direction) {
    const int index = ps2_hotkey_index(PS2_HOTKEY_SCROLL, direction);
    return index >= 0 && keys->key[index] != 0 && kb->held[keys->key[index]] != 0;
}

void ps2_keyboard_side(ps2_keyboard_t *kb, int second) {
    const int key = second ? PS2_KEY_SIDE2 : PS2_KEY_SIDE;
    event(kb, key, 1, 0);
    event(kb, key, 0, 0);
}

void ps2_keyboard_wheel(ps2_keyboard_t *kb, const ps2_hotkeys_t *keys, int turns, int scroll[2]) {
    static const uint8_t order[4] = {2, 3, 0, 1};
    const int key = turns < 0 ? PS2_KEY_WHEEL_UP : PS2_KEY_WHEEL_DOWN;
    const int mods = ps2_keyboard_mods(kb) & (PS2_KEY_CTRL | PS2_KEY_SHIFT);
    int count = turns < 0 ? -turns : turns;
    if(scroll != NULL)
        scroll[0] = scroll[1] = 0;
    if(count == 0)
        return;
    for(int i = 0; keys != NULL && scroll != NULL && i < 4; ++i) {
        const int at = ps2_hotkey_index(PS2_HOTKEY_SCROLL, order[i]);
        if(at >= 0 && keys->key[at] == key &&
           (keys->mods[at] & (PS2_KEY_CTRL | PS2_KEY_SHIFT)) == mods) {
            scroll[order[i] >= 2] = order[i] & 1 ? count : -count;
            return;
        }
    }
    for(count = count > 4 ? 4 : count; count > 0; --count) {
        event(kb, key, 1, 0);
        event(kb, key, 0, 0);
    }
}
