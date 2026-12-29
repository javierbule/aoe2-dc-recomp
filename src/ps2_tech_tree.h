#ifndef AOE2DC_PS2_TECH_TREE_H
#define AOE2DC_PS2_TECH_TREE_H

#include <stddef.h>
#include <stdint.h>

/* The technology tree of a civilization (overlay THELP, class 1F68080):
 * which nodes it has, where they go and which lines join them. No drawing. */

enum {
    PS2_TECH_TREE_ENTRY = 164,        /* the tree in ALL_DATA.BIN */
    PS2_TECH_TREE_CIVS = 13,
    PS2_TECH_TREE_CELL = 74,          /* E3C..E48 */
    PS2_TECH_TREE_HEIGHT = 0x2E2,     /* E60 */
    PS2_TECH_TREE_NEEDS = 4,          /* 1F74A10 shows no more */
    PS2_TECH_TREE_PATH_RECTS = 96
};
typedef enum {
    PS2_TREE_BUILDING = 1, PS2_TREE_UNIT = 3, PS2_TREE_TECH = 4
} ps2_tree_kind_t;                    /* node +204 */

typedef struct {
    int16_t id, x, y;                 /* place in the whole drawing */
    int16_t name;                     /* text, or 0: +9000/+10000 on the cell, +21000 help */
    int16_t icon;                     /* frame of its sheet, or -1 */
    uint8_t kind, state, mode;        /* +204; +1FC: 3 no, 5 yes; +200 line mode */
    uint8_t first;                    /* +25C: hangs from the building itself */
    int16_t building;                 /* +260 */
    int16_t from;                     /* node above that leads to it, or -1 */
    uint8_t need_count;
    int16_t needs[PS2_TECH_TREE_NEEDS]; /* nodes of other buildings, or -1 */
    int16_t cost[4];                  /* food, wood, stone, gold */
    int16_t hp, attack, range, armor, pierce, garrison; /* not for techs */
} ps2_tree_node_t;

typedef struct { int16_t x0, y0, x1, y1; } ps2_tree_rect_t; /* both ends inside */

typedef struct {
    int civ, width, node_count, line_count;
    ps2_tree_node_t *nodes;           /* buildings first, from left to right */
    ps2_tree_rect_t *lines;
} ps2_tech_tree_t;

/* Raw entries 164, 165, 166 and 172 + civ. */
typedef struct {
    const uint8_t *tree, *techs, *effects, *civ;
    size_t tree_size, tech_size, effect_size, civ_size;
} ps2_tech_tree_data_t;

/* civ 1..13. 0, or -1 after a diagnostic; the tree is then empty. */
int ps2_tech_tree_build(ps2_tech_tree_t *tree, const ps2_tech_tree_data_t *data, int civ);
void ps2_tech_tree_free(ps2_tech_tree_t *tree);
int ps2_tech_tree_find(const ps2_tech_tree_t *tree, int kind, int id);
/* 1F734C0: node under a point of the drawing, or -1. */
int ps2_tech_tree_hit(const ps2_tech_tree_t *tree, int x, int y);
/* 1F724A0: frames and lines from a node up to its first building. */
int ps2_tech_tree_path(const ps2_tech_tree_t *tree, int node,
                       ps2_tree_rect_t out[PS2_TECH_TREE_PATH_RECTS]);
/* 216C40: the <cost>, <hp>... marks of a help text; words gives the strings. */
void ps2_tech_tree_text(const ps2_tree_node_t *node, const char *text,
                        const char *(*words)(unsigned id), char *out, size_t size);

#endif
