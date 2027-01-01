#ifndef AOE2DC_DC_HOTKEYS_H
#define AOE2DC_DC_HOTKEYS_H

#include <stddef.h>
#include <stdint.h>
#include "ps2_hotkeys.h"
#include "ps2_ui.h"

/* The Hotkeys screen (25A9E0), shared by the options of the main menu and the
 * ones of a game. The caller draws the screen and gives it the input. */

enum { /* resources of the .sin 55002 and its dialog, 55003 */
    DC_HOTKEYS_SCREEN = 56008, DC_HOTKEYS_DIALOG = 56009, DC_HOTKEYS_TILE = 56010,
    DC_HOTKEYS_PALETTE = 50531,
    DC_HOTKEYS_ROW_LIMIT = 48
};
typedef enum { /* the order of the ring, 25A9E0 */
    DC_HOTKEYS_GROUPS, DC_HOTKEYS_ITEMS, DC_HOTKEYS_CHANGE, DC_HOTKEYS_RESET,
    DC_HOTKEYS_RESET_ALL, DC_HOTKEYS_BACK, DC_HOTKEYS_FOCUS_COUNT
} dc_hotkeys_focus_t;
typedef enum {
    DC_HOTKEYS_NO_DIALOG, DC_HOTKEYS_ASK_RESET, DC_HOTKEYS_ASK_ALL, DC_HOTKEYS_NO_KEYBOARD
} dc_hotkeys_dialog_t;
enum { DC_HOTKEYS_MOVE = 0x40FF, DC_HOTKEYS_WARN = 0x4028 }; /* sounds */

typedef struct { int first, selected, count; } dc_hotkeys_list_t;

typedef struct {
    ps2_hotkeys_t *keys;
    dc_hotkeys_list_t lists[2];         /* groups and items */
    uint8_t items[DC_HOTKEYS_ROW_LIMIT];/* index in the table of each row, by name */
    dc_hotkeys_focus_t focus;
    int entered;                        /* +200 == 2: the list takes the arrows */
    int capture;                        /* +804: the next key is for the item */
    int cursor;
    uint32_t cursor_ms;
    int warning;                        /* 4D15: another item lost its key */
    dc_hotkeys_dialog_t dialog;
    int no;                             /* the button of the dialog */
    int part, bar, over, grab;          /* what the mouse holds of a scroll bar */
    uint32_t part_ms;
    int direction;                      /* held on the pad, which repeats */
    uint32_t direction_ms;
    int click_row, click_list;
    uint32_t click_ms;
    int changed;                        /* some key is not what it was */
    int closed;
    unsigned sound;                     /* the caller plays it and clears it */
} dc_hotkeys_t;

/* 1DA1350: without a keyboard only a message. */
void dc_hotkeys_open(dc_hotkeys_t *h, ps2_hotkeys_t *keys, int keyboard);
/* These return 1 when it must be drawn again. direction 0..3 is up, down,
 * left, right, or -1. */
int dc_hotkeys_input(dc_hotkeys_t *h, int direction, int accept, int back);
int dc_hotkeys_key(dc_hotkeys_t *h, int key, int mods, int repeat);
int dc_hotkeys_press(dc_hotkeys_t *h, int x, int y, uint32_t now_ms);
/* Each frame: the cursor, the pointer while the button is held, and the
 * direction held on the pad, or -1. */
int dc_hotkeys_update(dc_hotkeys_t *h, uint32_t now_ms, int x, int y, int pressed, int direction);

typedef struct {
    void *context;
    ps2_surface_t surface;
    const uint16_t *colors;             /* palette DC_HOTKEYS_PALETTE */
    /* The kind-3 pictures of above; -1 when one is wrong. Without the one of
     * the screen, it is already in the surface. */
    const uint8_t *screen, *dialog, *tile;
    size_t screen_size, dialog_size, tile_size;
#ifndef _arch_dreamcast
    /* Every text drawn and the room it has, for the tests. */
    void (*text)(void *context, int font, int x, int w, const char *text);
#endif
} dc_hotkeys_draw_t;
int dc_hotkeys_draw(const dc_hotkeys_t *h, const dc_hotkeys_draw_t *draw);

#endif
