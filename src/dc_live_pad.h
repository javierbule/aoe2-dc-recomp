#ifndef AOE2DC_DC_LIVE_PAD_H
#define AOE2DC_DC_LIVE_PAD_H

#include <stdint.h>

/* The pad during a game (21F8F0, 21F280 and 244F20). The pad of the original
 * has more buttons, so here X stays for three of them while it is held:
 *   A left button, B right button      cross and circle
 *   Y held                             R1 (Shift) and triangle (long help)
 *   X held: the view with the cross or the stick, and Ctrl     square and L1
 *   L the command panel, R what the cross is for               L2 and R2
 *   Start the menu, X and Start the pause                      START and SELECT
 * With the option of the string 9530 the triggers are the two buttons of the
 * mouse, as L3 and R3, and X with them does what they did alone. */
enum {
    DC_LIVE_PAD_A = 1, DC_LIVE_PAD_B = 2, DC_LIVE_PAD_X = 4, DC_LIVE_PAD_Y = 8,
    DC_LIVE_PAD_START = 16, DC_LIVE_PAD_UP = 32, DC_LIVE_PAD_DOWN = 64,
    DC_LIVE_PAD_LEFT = 128, DC_LIVE_PAD_RIGHT = 256, DC_LIVE_PAD_L = 512, DC_LIVE_PAD_R = 1024,
    DC_LIVE_PAD_CROSS = DC_LIVE_PAD_UP | DC_LIVE_PAD_DOWN | DC_LIVE_PAD_LEFT | DC_LIVE_PAD_RIGHT,
    DC_LIVE_PAD_STEP = 6, DC_LIVE_PAD_STEP_MS = 17 /* pixels of the cross each time it is read */
};

typedef struct {
    unsigned held;
    unsigned ignored;   /* held since a window was open */
    int x_waits, y_waits; /* down, and not used with another button yet */
    int trigger_left, trigger_right; /* which button the trigger is while it is down */
    float rest_x, rest_y;
} dc_live_pad_t;

typedef struct {
    int left, left_pressed, left_released;
    int right_pressed;
    int ctrl, shift;
    int x, y;            /* pressed and let go alone */
    int panel, cross, unit, pause, menu;
    int view_x, view_y;  /* -1 to 1: the cross moves the view */
    int view_stick;      /* the stick moves it, not the pointer */
    int move_x, move_y;  /* pixels of the pointer */
    int jump;            /* dc_live_jump_t, or -1 */
} dc_live_pad_input_t;

/* `buttons` is 1 while the cross goes from button to button (4E32FC). */
void dc_live_pad_read(dc_live_pad_t *pad, unsigned held, int stick, int buttons, int triggers,
                      uint32_t ms, dc_live_pad_input_t *out);
/* A window takes the pad: what is down counts for nothing until it is let go. */
void dc_live_pad_lose(dc_live_pad_t *pad, unsigned held);

#endif
