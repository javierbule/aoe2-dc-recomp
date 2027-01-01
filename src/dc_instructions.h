#ifndef AOE2DC_DC_INSTRUCTIONS_H
#define AOE2DC_DC_INSTRUCTIONS_H

#include <stdint.h>
#include "menu_layout.h"
#include "ps2_ui.h"

/* The pages of Control Instructions (SMENU 1DA4F40, 1DA2FF0, 1DA1F30, 1DA5AD0),
 * the same from the main menu and from the options of a game. Their items and
 * moves are in menu_layout.c; the caller draws the background before. */
typedef struct {
    int mode;                  /* 0 command window, 1 system menu, 2 frame */
    int state;                 /* 0 waits, 1 done or the frame is open, 2 its units are chosen */
    int bright, chosen;        /* a bit of each unit of the third page */
    int from_x, from_y, x, y;
    uint32_t at;
    unsigned sound;            /* the caller plays it and puts 0 */
} dc_instr_demo_t;

typedef struct {
    uint32_t now;
    int x, y;                  /* of the pointer */
    int pressed, held;         /* A or the left button */
    int key;                   /* L in the first page, START in the second */
} dc_instr_demo_input_t;

typedef struct {
    void *context;
    const dc_instr_demo_t *demo; /* what the last three pages show */
    ps2_surface_t surface;
    uint16_t bevel[6], text[2], focus[2]; /* each text with its shade */
    int lit;                              /* the control shown is in its bright half */
    /* A picture of the interface, clear in 255. 0 or -1. */
    int (*picture)(void *context, unsigned slp, unsigned frame, int x, int y);
    /* A button, or NULL for the plain one of these pages. */
    void (*button)(void *context, const ps2_item_t *item, int focused);
} dc_instructions_draw_t;

/* On the page of the mouse, the parchment of 56271 that goes over the DualShock
 * of its background 56268: the caller puts it there. */
enum { DC_INSTR_PATCH_SLP = 56271, DC_INSTR_PATCH_X = 96, DC_INSTR_PATCH_Y = 66,
       DC_INSTR_PATCH_W = 262, DC_INSTR_PATCH_H = 176 };

int dc_instructions_is_page(dc_screen_t screen);
/* The last three pages try what they tell (1DA7A10, 1DA7670 and 1DA6F50). */
int dc_instructions_is_demo(dc_screen_t screen);
void dc_instructions_demo_open(dc_instr_demo_t *demo, dc_screen_t screen, uint32_t now);
/* 1 if the page must be drawn again. */
int dc_instructions_demo_update(dc_instr_demo_t *demo, const dc_instr_demo_input_t *input);
/* 1DA8140: up and down take the pointer to the icon and to Back. 1 if it moves. */
int dc_instructions_demo_move(const dc_instr_demo_t *demo, int *x, int *y);
void dc_instructions_draw(const dc_instructions_draw_t *draw, dc_screen_t screen, int selected);

#endif
