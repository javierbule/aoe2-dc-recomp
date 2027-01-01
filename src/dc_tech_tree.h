#ifndef AOE2DC_DC_TECH_TREE_H
#define AOE2DC_DC_TECH_TREE_H

#include <stddef.h>
#include <stdint.h>
#include "ps2_tech_tree.h"
#include "ps2_ui.h"

/* The "One Button Tech Tree Screen" (overlay THELP, 1F68080): the drawing of
 * ps2_tech_tree.c seen through the screen, with a pointer over it. */

enum { DC_TREE_W = 640, DC_TREE_H = 448 };
typedef enum { DC_TREE_NO_WINDOW, DC_TREE_HELP, DC_TREE_CIV, DC_TREE_LIST } dc_tree_window_t;

typedef struct {
    void *context;
    ps2_surface_t surface;
    const uint16_t *colors;                /* palette 50500 */
    /* A whole interface picture, which stays while the screen is open. */
    const uint8_t *(*picture)(void *context, unsigned slp, size_t *size);
} dc_tech_tree_draw_t;

typedef struct {
    ps2_tech_tree_t tree;
    uint8_t *atlas;                        /* resource 194, 1024 bytes a row; owned */
    size_t atlas_size;
    int scroll_x, scroll_y;                /* 0 or less */
    int pointer_x, pointer_y;
    dc_tree_window_t window;
    int node;                              /* of the help or whose way is lit, or -1 */
    int press_x, press_y;                  /* where the last window was asked for */
    int row;                               /* of the list of civilizations, or -1 */
    int closed, want_civ;                  /* the caller loads another civilization */
    uint32_t now_ms, still_ms;
} dc_tech_tree_t;

/* Takes the tree and the atlas and shows the Town Center. */
void dc_tech_tree_open(dc_tech_tree_t *t, ps2_tech_tree_t *tree, uint8_t *atlas,
                       size_t atlas_size, uint32_t now_ms);
/* Another civilization, without moving. */
void dc_tech_tree_replace(dc_tech_tree_t *t, ps2_tech_tree_t *tree);
void dc_tech_tree_close(dc_tech_tree_t *t);
/* All return 1 when it must be drawn again. move: -1, 0 or 1 to see what is
 * to the left or above, or to the right or below. */
int dc_tech_tree_update(dc_tech_tree_t *t, uint32_t now_ms, int x, int y, int move_x, int move_y);
int dc_tech_tree_press(dc_tech_tree_t *t);
int dc_tech_tree_back(dc_tech_tree_t *t);
/* -1 after a missing picture. */
int dc_tech_tree_draw(const dc_tech_tree_t *t, const dc_tech_tree_draw_t *draw);

#endif
