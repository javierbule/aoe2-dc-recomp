#ifndef AOE2DC_DC_CREDITS_H
#define AOE2DC_DC_CREDITS_H

#include <stddef.h>
#include <stdint.h>
#include "ps2_ui.h"

/* The credits of this port, from the main menu: who made it, its version, that
 * the disc is not to be shared and what changed in each version. Those of the
 * original are another screen (23F410). The caller draws the parchment 55210
 * before, and the button after. */

enum {
    DC_CREDITS_LABEL = 61000, DC_CREDITS_HELP = 61001, /* dc_labels.h */
    DC_CREDITS_BUTTON_X = 246, DC_CREDITS_BUTTON_Y = 384,
    DC_CREDITS_BUTTON_W = 148, DC_CREDITS_BUTTON_H = 28,
    DC_CREDITS_BUTTON_TEXT = 9306,
    DC_CREDITS_VIEW_X = 88, DC_CREDITS_VIEW_Y = 58,    /* what moves */
    DC_CREDITS_VIEW_W = 450, DC_CREDITS_VIEW_H = 314,
    DC_CREDITS_BAR_X = 546, DC_CREDITS_BAR_W = 20,
    DC_CREDITS_BARS = 50613, DC_CREDITS_BARS_PALETTE = 50530, /* those of the History */
    DC_CREDITS_ITEMS = 64
};

typedef struct {
    uint8_t kind, font, align;
    int16_t x, y, w, h;               /* from the top of the text */
    const char *text;
} dc_credits_item_t;

typedef struct {
    dc_credits_item_t items[DC_CREDITS_ITEMS];
    int count, height;
    char version[32];
    float at, target;                 /* the first line of pixels in view */
    int part, grab, over;             /* what the mouse holds of the bar */
    int x, y;                         /* and where it is */
    int step, page;                   /* the keys that are held */
    uint32_t now_ms, step_ms, page_ms;
    int closed;
} dc_credits_t;

typedef struct {
    int step;                         /* held: -1 up, 1 down */
    int stick;                        /* -128..127, down is more */
    int page;                         /* held: -1 back, 1 on */
    int end;                          /* -1 to the beginning, 1 to the end */
    int wheel;                        /* notches, down is more */
    int x, y, held, pressed;          /* the mouse */
} dc_credits_input_t;

typedef struct {
    ps2_surface_t surface;
    const uint16_t *back;             /* the parchment, as wide as the screen */
    int back_stride;
    uint16_t bevel[6], text[2];
    const uint16_t *bar_colors;
    const uint8_t *bars;              /* the picture DC_CREDITS_BARS */
    size_t bars_size;
} dc_credits_draw_t;

/* Puts everything in its place, in the language in use. -1 if there is no room. */
int dc_credits_open(dc_credits_t *c, uint32_t now_ms);
/* 1 when it must be drawn again. A press on the button sets closed. */
int dc_credits_update(dc_credits_t *c, uint32_t now_ms, const dc_credits_input_t *input);
int dc_credits_last(const dc_credits_t *c); /* how far it goes */
/* -1 after a wrong picture. */
int dc_credits_draw(const dc_credits_t *c, const dc_credits_draw_t *draw);

/* The notice of each start, before the movies: who made the port, its version,
 * that the disc is not to be shared and how each one makes their own. It goes
 * away by itself, or with any button once it has been seen. */
enum {
    DC_NOTICE_MS = 12000, DC_NOTICE_BUTTONS_MS = 1000,
    DC_NOTICE_X = 92, DC_NOTICE_HINT_Y = 388 /* in the middle of its plate */
};
/* -1 if it does not fit in one screen. */
int dc_notice_open(dc_credits_t *c, uint32_t now_ms);
/* 1 when it must be drawn again: the button can be pressed from now on. closed
 * is set at the end, or with any button from then. */
int dc_notice_update(dc_credits_t *c, uint32_t now_ms, int button);
void dc_notice_draw(const dc_credits_t *c, const dc_credits_draw_t *draw);

#endif
