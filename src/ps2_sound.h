#ifndef AOE2DC_PS2_SOUND_H
#define AOE2DC_PS2_SOUND_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint16_t sample, f02;              /* original entry+00/+02 */
    int16_t weight, filter_a, filter_b; /* +04/+06/+08 */
    uint16_t f0A;
} ps2_sound_entry_t;

typedef struct {
    int16_t count;                    /* original sound+00 */
    const ps2_sound_entry_t *entries;  /* original sound+04, borrowed */
    size_t capacity;
} ps2_sound_t;

typedef struct {
    uint8_t disabled;                 /* original gp-73B4 */
    uint32_t world_random;            /* actual game+404 -> world+94 */
    int (*set_levels)(void *context, int32_t pan, int32_t volume); /* 25D2D0 */
    int (*play)(void *context, uint16_t sample);                  /* 25D060 */
    void *context;
} ps2_sound_view_t;

/* Original weighted selection/control, with explicit platform boundaries
 * for 25D2D0 (levels) and 25D060 (play). No backend is installed by this
 * module: it does not load samples, construct a sound class or emulate SPU.
 * The original unused a1 argument is omitted. Filters use signed low16;
 * -1 is a wildcard only in an entry. Uses the original wrapping multiply,
 * unsigned division, reverse scan, signed weights and arithmetic shifts.
 * Both backend callbacks return >=0 on completion, <0 on diagnosed error.
 * 1=selected and both backend calls completed, 0=disabled/empty/no match,
 * -1=diagnosed invalid storage, missing required backend or backend failure.
 * Disabled/empty/no-match branches never require the playback backend.
 * Earlier backend mutations are not rolled back if playback fails. */
int ps2_func_25F6E0(const ps2_sound_t *self, const ps2_sound_view_t *view,
                    int32_t pan, int32_t attenuation, int32_t filter_a, int32_t filter_b);

struct ps2_graphic;
struct ps2_object;
struct ps2_object_audio_view;
typedef struct ps2_graphic_sound_view {
    const ps2_sound_t *const *sounds; /* actual sound resource lookup, borrowed */
    size_t sound_count;
    const ps2_sound_view_t *playback;
    const struct ps2_object_audio_view *object_audio;
} ps2_graphic_sound_view_t;

/* Original main/directional graphic-sound dispatch, using real 26A700 and
 * 25F6E0 bodies. start/end/direction use signed low16. A negative event
 * frame terminates the three-entry scan. Forward object-free events pass
 * 0/0 levels, whereas wrap events retain supplied pan/attenuation.
 * The table contains genuinely loaded sound views or genuinely absent
 * NULL entries; raw graphic sound IDs alone do not provide sound resources.
 * Object audio context is required only when that original branch runs.
 * 1=completed (possibly no sound), -1=diagnosed missing/invalid service or
 * backend failure, without rollback of earlier playback/level changes. */
int ps2_func_261ED0(const struct ps2_graphic *self, const ps2_graphic_sound_view_t *view,
                    int32_t start, int32_t end, int32_t direction,
                    const struct ps2_object *object, int32_t pan, int32_t attenuation);

/* Shared original arithmetic of 26A700/2617B0, preserving word wrap and
 * aliased outputs. 0/1=inaudible/audible, -1=diagnosed invalid outputs or
 * zero viewport. screen_y is a signed word, not a truncated short. */
int ps2_sound_project_levels(float dx, float dy, float scale, int32_t screen_y,
                             int32_t viewport_height, int32_t *pan, int32_t *attenuation);

struct ps2_effect;
typedef struct {
    float camera_x, camera_y, world_fA4; /* actual world+9C/+A0/+A4 */
    int32_t viewport_height;           /* actual game+6C -> +34 */
    const ps2_graphic_sound_view_t *graphics;
} ps2_effect_audio_view_t;

/* Original flag8 gate and spatialized graphic dispatch at frames0->1,
 * without object visibility tests. The explicit view replaces the actual
 * manager world and global viewport; it is unused when flag8 is clear.
 * 1=completed (possibly inaudible), -1=diagnosed service/backend error. */
int ps2_func_2617B0(const struct ps2_effect *effect, const ps2_effect_audio_view_t *view);

#endif
