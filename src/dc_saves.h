#ifndef AOE2DC_DC_SAVES_H
#define AOE2DC_DC_SAVES_H

#include <stddef.h>
#include <stdint.h>
#include "ps2_live_save.h"
#include "ps2_ui.h"

/* Saved games on the VMU and the original save, load and delete screens
 * (33DAF0 list, 341040 dialogs), shared by the main menu and the game menu. */

enum {
    DC_SAVES_LIMIT = 100,      /* 50130 */
    DC_SAVES_NAME = 13,
    DC_SAVES_ROWS = 13,
    DC_SAVES_BLOCK = 512,
    DC_SAVES_PACKAGE = 128,    /* VMU header before the data */
    DC_SAVES_HEAD = DC_SAVES_BLOCK - DC_SAVES_PACKAGE
};

/* The card. Every call looks for it again: it may have been removed. */
typedef struct {
    void *context;
    /* Free blocks, or -1 without a card that can be read. place gets "A1". */
    int (*free_blocks)(void *context, char place[3]);
    /* Names and blocks of this port's saved games; count or -1. */
    int (*list)(void *context, char (*names)[DC_SAVES_NAME], int *blocks, int limit);
    /* The first DC_SAVES_HEAD bytes, or fewer in a short file; 0 or -1. */
    int (*head)(void *context, const char *name, uint8_t *out, size_t *size);
    int (*read)(void *context, const char *name, uint8_t **data, size_t *size);
    int (*write)(void *context, const char *name, const char *title,
                 const uint8_t *data, size_t size);
    int (*remove)(void *context, const char *name);
} dc_saves_io_t;

typedef struct {
    char name[DC_SAVES_NAME];
    int blocks, valid;
    ps2_live_save_info_t info;
} dc_saves_entry_t;

/* What the front end keeps in ps2_live_save_info_t.ui. */
typedef struct {
    uint8_t year, month, day, hour, minute, second;
    uint8_t played[2]; /* seconds; 0 in the saves of before */
    float camera_x, camera_y;
} dc_saves_view_t;

/* And what it adds for a game of two consoles, to find the other half of it:
 * both have the same but for the player. id 0: it was a game of one. */
typedef struct {
    uint32_t id, turn, sum;
    uint8_t player, played; /* and its third byte, also in a game of one */
    uint8_t spare[2];
} dc_saves_net_t;

typedef enum { DC_SAVES_SAVE, DC_SAVES_LOAD, DC_SAVES_DELETE } dc_saves_mode_t;
typedef enum { DC_SAVES_OPEN, DC_SAVES_CLOSED, DC_SAVES_LOADED } dc_saves_result_t;

typedef enum {
    DC_SAVES_LIST, DC_SAVES_ASK_LOAD, DC_SAVES_ASK_OVER, DC_SAVES_ASK_NEW,
    DC_SAVES_ASK_DELETE, DC_SAVES_CHECKING, DC_SAVES_READING, DC_SAVES_WRITING,
    DC_SAVES_DELETING, DC_SAVES_MESSAGE, DC_SAVES_DONE
} dc_saves_step_t;

typedef struct {
    const dc_saves_io_t *io;
    dc_saves_mode_t mode;
    dc_saves_step_t step;
    dc_saves_result_t result;
    int selected, first, target, count;
    int free_blocks, need_blocks;
    int shown;                 /* the working message is on the screen */
    int leave;                 /* the message ends the screen */
    unsigned message;
    uint32_t done_ms;
    char place[3];
    uint8_t *data;             /* game to save, or the one just read */
    size_t size;
    ps2_live_save_info_t info;
    dc_saves_entry_t *entries;
} dc_saves_t;

/* For DC_SAVES_SAVE takes the malloc'd game; NULL says it cannot be saved. */
void dc_saves_open(dc_saves_t *s, dc_saves_mode_t mode, const dc_saves_io_t *io,
                   uint8_t *data, size_t size);
/* Only shows a message, and ends. */
void dc_saves_open_message(dc_saves_t *s, dc_saves_mode_t mode, const dc_saves_io_t *io,
                           unsigned message);
void dc_saves_close(dc_saves_t *s);
/* direction -1, or 0..3 for up, down, left, right. 1 when it must be drawn. */
int dc_saves_input(dc_saves_t *s, int direction, int accept, int back);
int dc_saves_hit(const dc_saves_t *s, int x, int y);
/* 1 when the next update will read or write the card, which takes long. Until
 * it ends nothing else may touch `s`; only the card is waited for. */
int dc_saves_works(const dc_saves_t *s);
/* After each frame was shown: does the pending work. 1 when it must be drawn. */
int dc_saves_update(dc_saves_t *s, uint32_t now_ms);

typedef struct {
    void *context;
    ps2_surface_t surface;
    int (*screen)(void *context);  /* 55110 */
    int (*panel)(void *context);   /* 55105 at 157,129 */
    int (*button)(void *context, int x, int y, int w, int h, unsigned label, int focused);
} dc_saves_draw_t;
int dc_saves_draw(const dc_saves_t *s, const dc_saves_draw_t *draw);

/* 33F9D0: campaign and mission, or game mode and map, with the date. */
void dc_saves_label(const ps2_live_save_info_t *info, int date, char *out, size_t size);
dc_saves_view_t dc_saves_view(const ps2_live_save_info_t *info);
void dc_saves_set_view(ps2_live_save_info_t *info, float camera_x, float camera_y);
dc_saves_net_t dc_saves_net(const ps2_live_save_info_t *info);
void dc_saves_set_net(ps2_live_save_info_t *info, uint32_t id, int32_t turn, uint32_t sum,
                      int player);
/* 331CA0, world+14: how long it has been played. To be set after the other two. */
uint32_t dc_saves_played_ms(const ps2_live_save_info_t *info);
void dc_saves_set_played(ps2_live_save_info_t *info, uint32_t ms);

#ifdef _arch_dreamcast
const dc_saves_io_t *dc_saves_vmu(void);
#endif

#endif
