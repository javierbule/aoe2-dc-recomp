#ifndef AOE2DC_PS2_LIVE_SAVE_H
#define AOE2DC_PS2_LIVE_SAVE_H

#include <stddef.h>
#include <stdint.h>
#include "ps2_rms.h"

struct ps2_live_world;
struct ps2_live_save_base;

/* Saved games of this port. The original writes the whole world to a memory
 * card of 8 MB; a VMU has about 100 KB, so a save only holds what differs from
 * the start of the mission, which is rebuilt from the disc when loading.
 * Routes are computed again and arrows in flight are not kept. */
enum { PS2_LIVE_SAVE_VERSION = 1, PS2_LIVE_SAVE_UI_SIZE = 32 };

typedef struct {
    int32_t campaign;           /* 0..4 campaign record, -1 random map */
    int32_t scenario;           /* mission within the campaign */
    int32_t campaign_resource, scenario_index;
    ps2_rms_config_t rms;       /* random map settings, with the seed */
    uint32_t start_random;      /* shared RNG just before creating the world */
    uint32_t start_check;       /* what the rebuilt start must look like */
    uint32_t world_time_ms;
    int32_t width, height, players, triggers, difficulty;
    uint8_t ui[PS2_LIVE_SAVE_UI_SIZE]; /* the front end's own few bytes */
} ps2_live_save_info_t;

/* Fingerprint of the world just created, or NULL without memory. */
struct ps2_live_save_base *ps2_live_save_base_create(struct ps2_live_world *w,
                                                    uint32_t start_random);
void ps2_live_save_base_release(struct ps2_live_save_base *base);

/* The caller fills campaign, scenario, rms and ui; the rest comes from the
 * world, which is not changed. 0 with malloc'd data, or -1. */
int ps2_live_save_write(const struct ps2_live_world *w, const ps2_live_save_info_t *info,
                        uint8_t **data, size_t *size);
/* Reads and checks only the start of a save (less than 300 bytes). 0 or -1. */
int ps2_live_save_peek(const uint8_t *data, size_t size, ps2_live_save_info_t *info);
/* Checks the format, lengths, both CRCs and that the contents decode to valid
 * values, without a world. 0, or -1 for anything that must not be loaded. */
int ps2_live_save_check(const uint8_t *data, size_t size, ps2_live_save_info_t *info);
/* w must have just been created from the same mission or settings, after
 * ps2_func_119858(info.start_random). 0, or -1: then w must be released. */
int ps2_live_save_load(struct ps2_live_world *w, const uint8_t *data, size_t size);
const char *ps2_live_save_last_error(void);

#endif
