#ifndef AOE2DC_DC_INSTRUCTIONS_H
#define AOE2DC_DC_INSTRUCTIONS_H

#include <stdint.h>
#include "menu_layout.h"
#include "ps2_ui.h"

/* The pages of Control Instructions (SMENU 1DA4F40, 1DA2FF0, 1DA1F30, 1DA5AD0),
 * the same from the main menu and from the options of a game. Their items and
 * moves are in menu_layout.c; the caller draws the background before. */
typedef struct {
    void *context;
    ps2_surface_t surface;
    uint16_t bevel[6], text[2], focus[2]; /* each text with its shade */
    int lit;                              /* the control shown is in its bright half */
    /* A picture of the interface, frame 0, clear in 255. 0 or -1. */
    int (*picture)(void *context, unsigned slp, int x, int y);
    /* A button, or NULL for the plain one of these pages. */
    void (*button)(void *context, const ps2_item_t *item, int focused);
} dc_instructions_draw_t;

/* On the page of the mouse, the parchment of 56271 that goes over the DualShock
 * of its background 56268: the caller puts it there. */
enum { DC_INSTR_PATCH_SLP = 56271, DC_INSTR_PATCH_X = 96, DC_INSTR_PATCH_Y = 66,
       DC_INSTR_PATCH_W = 262, DC_INSTR_PATCH_H = 176 };

int dc_instructions_is_page(dc_screen_t screen);
void dc_instructions_draw(const dc_instructions_draw_t *draw, dc_screen_t screen, int selected);

#endif
