#ifndef AOE2DC_PS2_HOTKEYS_H
#define AOE2DC_PS2_HOTKEYS_H

#include <stddef.h>
#include <stdint.h>

/* The hotkeys of the original (tribe_app+1070) and its USB keyboard layer
 * (36E510). Keys are the virtual codes of Windows, as there. */
enum { PS2_HOTKEY_GROUPS = 14, PS2_HOTKEY_COUNT = 113 };
enum { PS2_KEY_CTRL = 1, PS2_KEY_ALT = 2, PS2_KEY_SHIFT = 4 };
enum { PS2_HOTKEY_UNIT = 0, PS2_HOTKEY_GAME = 1, PS2_HOTKEY_SCROLL = 2,
       PS2_HOTKEY_BUILD = 3, PS2_HOTKEY_TOWN = 4, PS2_HOTKEY_MILITARY = 12 };

typedef struct {
    uint8_t key[PS2_HOTKEY_COUNT];  /* 0: none */
    uint8_t mods[PS2_HOTKEY_COUNT];
} ps2_hotkeys_t;

/* What a player changed, for the profile: {key, mods | PS2_HOTKEY_CHANGED},
 * or zeros for the default. */
enum { PS2_HOTKEY_CHANGED = 0x80 };
typedef uint8_t ps2_hotkeys_saved_t[PS2_HOTKEY_COUNT][2];

/* Position of an item in the table, or -1; and the reverse. */
int ps2_hotkey_index(int group, int item);
int ps2_hotkey_group(int index);
int ps2_hotkey_item(int index);
unsigned ps2_hotkey_name(int index);       /* string ids */
unsigned ps2_hotkey_group_name(int group);

/* 27BC50 and 27E4A0. Attack Ground is another letter in German. */
void ps2_hotkeys_defaults(ps2_hotkeys_t *keys);
void ps2_hotkeys_default(ps2_hotkeys_t *keys, int index);
void ps2_hotkeys_save(const ps2_hotkeys_t *keys, ps2_hotkeys_saved_t out);
void ps2_hotkeys_load(ps2_hotkeys_t *keys, const ps2_hotkeys_saved_t saved);
/* 1C11B0: the item of a group with exactly that key, or -1. */
int ps2_hotkeys_find(const ps2_hotkeys_t *keys, int group, int key, int mods);
/* 27E110: who else loses the key when it goes to an item of `group`, or -1. */
int ps2_hotkeys_conflict(const ps2_hotkeys_t *keys, int group, int key, int mods);
/* 25C530: gives the key to an item; the item that lost its own, or -1. */
int ps2_hotkeys_assign(ps2_hotkeys_t *keys, int index, int key, int mods);
/* 25B8B0, Reset: only a key that really changes is taken from another. */
int ps2_hotkeys_reset(ps2_hotkeys_t *keys, int index);
/* 25C530: keys the screen does not take (F10, digits and those with no name). */
int ps2_hotkey_allowed(int key);
/* 300240: "Ctrl-M"; empty for a key with no name. */
void ps2_hotkey_text(int key, int mods, char *out, size_t size);

/* 27CC80, 27DA10 and 27D2E0: hotkey of a button, or -1. The first two take
 * master+8C, the string id of the letter the building or unit had. */
int ps2_hotkey_of_building(int letter);
int ps2_hotkey_of_unit(int letter);
int ps2_hotkey_of_action(int action);

/* A packet of the keyboard: HID usages, as on the maple bus. */
typedef struct {
    uint8_t mods, leds; /* bits of the HID modifiers; bit 0 of leds is Num Lock */
    uint8_t keys[6];
} ps2_keyboard_packet_t;

typedef struct {
    uint8_t key, mods;
    uint8_t down, repeat;
} ps2_key_event_t;

enum { PS2_KEYBOARD_EVENTS = 32 };
typedef struct {
    uint8_t held[256];      /* 48A270 */
    uint8_t last;           /* 4E3648, the one that repeats */
    uint32_t repeat_ms;     /* 4E364C */
    ps2_key_event_t events[PS2_KEYBOARD_EVENTS];
    unsigned first, count;
} ps2_keyboard_t;

/* 36E010: the key of a usage, or 0. */
int ps2_keyboard_key(int usage, int numlock);
/* 36E350, 36E0A0 and 36E1F0 for one packet. */
void ps2_keyboard_packet(ps2_keyboard_t *kb, const ps2_keyboard_packet_t *packet,
                         uint32_t now_ms);
/* 36E160: first after 500 ms, then each 50. */
void ps2_keyboard_repeat(ps2_keyboard_t *kb, uint32_t now_ms);
/* 36E5E0 without a keyboard: everything is let go. */
void ps2_keyboard_gone(ps2_keyboard_t *kb);
int ps2_keyboard_next(ps2_keyboard_t *kb, ps2_key_event_t *event);
int ps2_keyboard_mods(const ps2_keyboard_t *kb);

/* 30DFB0: is the scroll key of a direction held (0 left, 1 right, 2 up, 3 down). */
int ps2_hotkeys_scroll(const ps2_hotkeys_t *keys, const ps2_keyboard_t *kb, int direction);

/* The wheel and the side button of the mouse are keys too. */
enum { PS2_KEY_SIDE2 = 0xFB, PS2_KEY_SIDE = 0xFC, PS2_KEY_WHEEL_DOWN = 0xFE, PS2_KEY_WHEEL_UP = 0xFF };
/* 2456A0: turns of the wheel, less than 0 up. When a scroll key is that one the
 * view goes there, a notch for each turn: `scroll` gets the notches to the
 * right and down. `keys` may be NULL: then it is only a key. */
void ps2_keyboard_wheel(ps2_keyboard_t *kb, const ps2_hotkeys_t *keys, int turns, int scroll[2]);
/* 245590: down and up at once. */
void ps2_keyboard_side(ps2_keyboard_t *kb, int second);

#endif
