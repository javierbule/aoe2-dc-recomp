#ifndef AOE2DC_PS2_MULTIMEDIA_H
#define AOE2DC_PS2_MULTIMEDIA_H

#include <stddef.h>
#include <stdint.h>

enum { PS2_MULT_TEXT, PS2_MULT_PICTURE, PS2_MULT_SOUND, PS2_MULT_WINDOW, PS2_MULT_MULTI };

typedef struct {
    int id, kind, x, y, width, height, frame, state, fade;
    uint32_t start, duration, color;
    uint16_t cue;
    char *text;
} ps2_multimedia_event_t;

typedef struct {
    ps2_multimedia_event_t *events;
    size_t count;
    char *script;
    uint32_t end, background_resource, pictures_resource, palette_resource;
    uint32_t text_color;
} ps2_multimedia_t;

/* Original MULTIMCD 1D98080/1D99730/1D99810/1D991F0 chain.
 * The localized overlay and its MIPS address operands are read, never executed.
 * Result owns its script/events; release it after use. */
int ps2_multimedia_load(ps2_multimedia_t *out, const char *path,
                        int campaign, int scenario);
void ps2_multimedia_release(ps2_multimedia_t *data);
/* 1D99D30/1D988D0: updates event states; returns 1 past the WND deadline. */
int ps2_multimedia_update(ps2_multimedia_t *data, uint32_t time);
int ps2_multimedia_visible(const ps2_multimedia_event_t *event);
/* 1D98E20 changes fade/state after drawing each visible picture or text. */
void ps2_multimedia_presented(ps2_multimedia_event_t *event);
/* 1D99DC0: A advances to the earliest active text end, after one second. */
uint32_t ps2_multimedia_advance(const ps2_multimedia_t *data, uint32_t time);

#endif
