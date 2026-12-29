#ifndef AOE2DC_DC_HISTORY_H
#define AOE2DC_DC_HISTORY_H

#include <stddef.h>
#include <stdint.h>
#include "ps2_history.h"
#include "ps2_ui.h"

/* The History screen (overlay HIST, 1D98820): the list of texts, the one that
 * is open with its drawings, and a pointer. The caller reads the files and
 * draws the parchment before and the button after. */

enum { /* the button, 1D98B90 */
    DC_HISTORY_BUTTON_X = 0x16E, DC_HISTORY_BUTTON_Y = 0x182,
    DC_HISTORY_BUTTON_W = 0x86, DC_HISTORY_BUTTON_H = 0x1C,
    DC_HISTORY_BUTTON_TEXT = 4002,
    DC_HISTORY_BARS = 50613           /* C5B5, btn_hist.slp */
};
typedef enum { DC_HISTORY_LIST, DC_HISTORY_BUTTON, DC_HISTORY_TEXT } dc_history_focus_t;
typedef enum {
    DC_HISTORY_NO_KEY, DC_HISTORY_UP, DC_HISTORY_DOWN, DC_HISTORY_LEFT, DC_HISTORY_RIGHT,
    DC_HISTORY_PAGE_UP, DC_HISTORY_PAGE_DOWN
} dc_history_key_t;

typedef struct { int first, visible, count; } dc_history_view_t;

typedef struct {
    dc_history_view_t views[2];       /* the list and the text */
    int selected, shown;              /* rows; shown is -1 before the first text */
    char *text;                       /* owned, like the two below */
    uint16_t *lines;                  /* where each line of the text starts */
    ps2_history_picture_t large, small;
    dc_history_focus_t focus;
    int pointer_x, pointer_y;         /* the keys move it too: read it after them */
    int part, bar, grab;              /* what the button holds of which bar */
    int over;                         /* the pointer is still on that part */
    dc_history_key_t key;             /* the one that repeats */
    int closed, want;                 /* the caller opens row want, unless it is -1 */
    uint32_t now_ms, part_ms, key_ms; /* and when each repeats */
} dc_history_t;

typedef struct {
    ps2_surface_t surface;
    const uint16_t *colors;           /* palette 50530 */
    const uint8_t *bars;              /* the picture DC_HISTORY_BARS */
    size_t bars_size;
} dc_history_draw_t;

void dc_history_open(dc_history_t *h, uint32_t now_ms);
/* Takes the text and the two drawings of a row. 0, or -1 without memory. */
int dc_history_show(dc_history_t *h, int row, char *text, ps2_history_picture_t *large,
                    ps2_history_picture_t *small);
void dc_history_close(dc_history_t *h);
/* All return 1 when it must be drawn again. key and pressed: what is held; the
 * keys press and repeat here. */
int dc_history_update(dc_history_t *h, uint32_t now_ms, int x, int y, dc_history_key_t key,
                      int pressed);
int dc_history_key(dc_history_t *h, dc_history_key_t key);
int dc_history_press(dc_history_t *h);
/* -1 after a wrong picture. */
int dc_history_draw(const dc_history_t *h, const dc_history_draw_t *draw);

#endif
