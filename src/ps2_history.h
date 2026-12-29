#ifndef AOE2DC_PS2_HISTORY_H
#define AOE2DC_PS2_HISTORY_H

#include <stddef.h>
#include <stdint.h>

/* The History of the main menu (overlay HIST, 1D98820): 51 rows, each with its
 * text in the overlay of the language and two drawings. No screen here. */

enum {
    PS2_HISTORY_ROWS = 51,
    PS2_HISTORY_TITLES = 20311,       /* 4F57: the name of the first row */
    PS2_HISTORY_LARGE = 56279,        /* DBD7 and DBD8, a frame for each row */
    PS2_HISTORY_SMALL = 56280
};

/* Reads a piece of a file; 0 when it is whole. */
typedef struct {
    int (*read)(void *context, uint32_t offset, void *out, size_t size);
    void *context;
} ps2_history_file_t;

typedef struct {
    uint32_t at[PS2_HISTORY_ROWS], size[PS2_HISTORY_ROWS]; /* in the overlay */
} ps2_history_t;

typedef struct {
    uint8_t *px;                      /* 255 is clear; owned */
    int w, h, stride;
} ps2_history_picture_t;

/* The table of the texts. 0, or -1 when the file is not that overlay. */
int ps2_history_open(ps2_history_t *history, const ps2_history_file_t *file);
/* 1D990D0: rows 13 and 32 only separate the others. */
int ps2_history_has_text(int row);
/* The text of a row, to be freed, or NULL. */
char *ps2_history_text(const ps2_history_t *history, const ps2_history_file_t *file, int row);
/* Only the frame of the row: both pictures whole take 2.4 MB. base and size are
 * those of the SLP in the file. 0 or -1. */
int ps2_history_picture(ps2_history_picture_t *picture, const ps2_history_file_t *file,
                        uint32_t base, uint32_t size, int row);

#endif
