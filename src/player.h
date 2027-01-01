#ifndef AOE2DC_PLAYER_H
#define AOE2DC_PLAYER_H

#include <stdint.h>
#include "ps2_hotkeys.h"

enum {
    GAME_KEY_1   = 1u << 0,
    GAME_KEY_2   = 1u << 1,
    GAME_KEY_3   = 1u << 2,
    GAME_KEY_4   = 1u << 3,
    GAME_KEY_5   = 1u << 4,
    GAME_KEY_H   = 1u << 5,
    GAME_KEY_ESC = 1u << 6,
    GAME_KEY_W   = 1u << 7,
    GAME_KEY_A   = 1u << 8,
    GAME_KEY_S   = 1u << 9,
    GAME_KEY_D   = 1u << 10
};

uint32_t input_held(void);
uint32_t input_pressed(void);
/* Text editors consume physical keyboard events separately from controller
 * buttons, so Z/X/Space/Backspace remain characters rather than menu actions. */
uint32_t input_controller_pressed(void);
uint32_t input_controller_held(void);
void input_sync(void);
uint32_t game_hotkeys_held(void);
uint32_t game_hotkeys_pressed(void);
/* The keyboard as the hotkeys want it: every key since the last call, also the
 * ones that were let go between two slow frames. 0 without a keyboard. */
int keyboard_poll(ps2_keyboard_t *kb, uint32_t now_ms);
/* The wheel and the side button as keys of it (ps2_keyboard_wheel). `pressed` as
 * mouse_read gives it. What it turned a while ago does not count. */
void mouse_keys(ps2_keyboard_t *kb, const ps2_hotkeys_t *keys, uint32_t pressed, int scroll[2]);
/* While it is on its keys are not buttons of the pad too. */
void keyboard_raw(int on);
/* The next letter written, with the layout of the keyboard, or -1. */
int keyboard_letter(void);
/* Main analog stick (-128..127); returns 0 when no controller is attached. */
int input_analog(int *jx, int *jy);
/* Mouse movement and buttons; returns 0 when no mouse is attached. */
int mouse_read(int *dx, int *dy, uint32_t *held, uint32_t *pressed);
/* Turns of its wheel since the last call. */
int mouse_wheel(void);
/* Held in the keyboard: *page -1 or 1 with Page Up or Down, *end with Home or End. */
void keyboard_pages(int *page, int *end);
/* Motion and button edges accumulated since the previous read. */
int mouse_read_edges(int *dx, int *dy, uint32_t *held, uint32_t *pressed,
                     uint32_t *released);
/* Mouse movement since the last call; returns 0 when no mouse is attached. */
int mouse_poll(int *dx, int *dy, uint32_t *pressed);
/* Plays the movies in order, keeping video and audio initialized between them.
 * A, B, Enter, Space, Esc or a click skips the current movie, and START on the
 * pad skips all of them (movie_skip). Returns 0 when done, 1 after START, or
 * -1 on error (the remaining movies are not played). */
int play_movies(const char *const *paths, unsigned count);

#endif
