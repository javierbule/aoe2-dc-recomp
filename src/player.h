#ifndef AOE2DC_PLAYER_H
#define AOE2DC_PLAYER_H

#include <stdint.h>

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
void input_sync(void);
uint32_t game_hotkeys_held(void);
uint32_t game_hotkeys_pressed(void);
/* Main analog stick (-128..127); returns 0 when no controller is attached. */
int input_analog(int *jx, int *jy);
/* Mouse movement and buttons; returns 0 when no mouse is attached. */
int mouse_read(int *dx, int *dy, uint32_t *held, uint32_t *pressed);
/* Motion and button edges accumulated since the previous read. */
int mouse_read_edges(int *dx, int *dy, uint32_t *held, uint32_t *pressed,
                     uint32_t *released);
/* Mouse movement since the last call; returns 0 when no mouse is attached. */
int mouse_poll(int *dx, int *dy, uint32_t *pressed);
/* Plays the movies in order, keeping video and audio initialized between them.
 * START/A/B/X skips only the current movie. Returns 0 when done or -1 on error
 * (the remaining movies are not played). */
int play_movies(const char *const *paths, unsigned count);

#endif
