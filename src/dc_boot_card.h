#ifndef AOE2DC_DC_BOOT_CARD_H
#define AOE2DC_DC_BOOT_CARD_H

#include <stddef.h>

/* The look at the memory card before the intros (BOOT 142020): without a card,
 * with one that does not answer or without room it asks whether to go on
 * without saving. Only the wording and the sizes are of the VMU. */

enum {
    DC_BOOT_CARD_BLOCK = 512,
    /* The largest saved game measured here, 34 KB, and its header. The original
     * asks for the fixed 512000 bytes of its own. */
    DC_BOOT_CARD_GAME_BLOCKS = 70
};

typedef struct {
    void *context;
    int (*present)(void *context);
    int (*free_blocks)(void *context);           /* -1: it does not answer */
    /* 1 when that file is already there, so its room is not needed; -1: error. */
    int (*has_system)(void *context);
    int (*has_game)(void *context);
} dc_boot_card_io_t;

typedef enum {
    DC_BOOT_CARD_CHECK, DC_BOOT_CARD_ASK, DC_BOOT_CARD_INSERT, DC_BOOT_CARD_DONE
} dc_boot_card_step_t;

typedef struct {
    const dc_boot_card_io_t *io;
    dc_boot_card_step_t step;
    int selected;       /* 0: Yes, go on without saving; 1: No */
    int present;        /* 8484: a change of it looks again */
    int system_blocks;  /* what the players take on an empty card */
    char text[512];
} dc_boot_card_t;

typedef struct { int x, y, w, h; } dc_boot_card_box_t;
typedef struct {
    dc_boot_card_box_t box, yes, no, ok;
    int line_height, lines;
} dc_boot_card_layout_t;

void dc_boot_card_open(dc_boot_card_t *c, const dc_boot_card_io_t *io, int system_blocks);
/* Once a frame. 1 when it must be drawn or it ended (DC_BOOT_CARD_DONE). */
int dc_boot_card_update(dc_boot_card_t *c);
/* 142A90, 142EE0. 1 when something changed; *sound gets the cue, or 0. */
int dc_boot_card_input(dc_boot_card_t *c, int side, int accept, int back, unsigned *sound);
/* Line `index` of the text; 0 after the last one. */
int dc_boot_card_line(const dc_boot_card_t *c, int index, char *out, size_t size);
void dc_boot_card_layout(const dc_boot_card_t *c, int line_height,
                         int (*width)(const char *text), dc_boot_card_layout_t *out);
/* The answer under the pointer, or -1. */
int dc_boot_card_hit(const dc_boot_card_t *c, const dc_boot_card_layout_t *l, int x, int y);

#endif
