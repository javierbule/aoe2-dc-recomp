#ifndef AOE2DC_PS2_SPRITE_H
#define AOE2DC_PS2_SPRITE_H

#include "ps2_scenario.h"
#include "ps2_sound.h"
#include <stddef.h>
#include <stdint.h>

typedef struct {
  uint16_t f00;
  int32_t f04; /* signed loop count */
  int16_t f08, f0C;
  uint32_t f10;
  const uint32_t *f14, *f18;
  size_t f14_count, f18_count;
} ps2_bitmap_template_t;

typedef struct {
  uint32_t size;          /* original bitmap+00 */
  void *auxiliary;        /* +04 */
  uint8_t *data, *header; /* +08/+0C */
  int16_t f10;
  uint8_t f12, flags; /* +12/+13 */
} ps2_bitmap_t;

/* Complete 25DBF0 data constructor used by terrain overlay allocation.
 * The descriptor/row words are borrowed, not an installed resource class.
 * self must not own an earlier allocation; initialize flags before calling.
 * Preserves 32-bit allocation-size wrapping, signed empty loops, packed
 * byte selection, short offset subtraction and unwritten allocation bytes.
 * Missing tables or writes beyond the computed allocation are diagnosed.
 * 1=completed, -1=diagnosed error, preserving preceding constructor writes. */
int ps2_func_25DBF0(ps2_bitmap_t *self, const ps2_bitmap_template_t *source);
/* Native lifetime helper ONLY for unchanged 25DBF0-owned output; NOT 25DE30.
 * No auxiliary frames, alternate allocators or instance deletion is implied.
 * Clears owned data/header/size; accepts NULL. 1/-1 with diagnostics. */
int ps2_bitmap_owned_release(ps2_bitmap_t *self);

/* Native interfaces, not PS2 layouts or a complete graphic resource class. */
typedef struct ps2_graphic ps2_graphic_t;
typedef struct {
  int16_t frame, sound_id;
} ps2_graphic_sound_event_t;
typedef struct {
  ps2_graphic_sound_event_t events[3]; /* original direction record stride24 */
} ps2_graphic_angle_sound_t;

typedef struct {
  int16_t x, y;
  int16_t direction; /* serialized delta+12, native original delta+2 */
} ps2_graphic_delta_offset_t;

struct ps2_graphic {
  float frame_duration;                 /* graphic+0x20 */
  float speed_multiplier, replay_delay; /* graphic+0x1C/+0x24 */
  uint8_t delta_count, layer;           /* graphic+0x36/+0x37 */
  uint8_t frames, flags;                /* graphic+0x39/+0x3B */
  uint8_t angles, mirror;               /* graphic+0x3A/+0x3C */
  const ps2_graphic_t *const *deltas;   /* native views of delta+0x04 */
  const ps2_graphic_delta_offset_t *delta_offsets;
  size_t delta_capacity;
  int16_t sound_id;     /* raw serialized id, not a loaded sound */
  int16_t id;           /* original graphic+0x34, serialized identity */
  int32_t slp_id;       /* DRS graphics archive id */
  uint8_t angle_sounds; /* graphic+0x38 */
  const ps2_graphic_angle_sound_t *sounds;
  size_t sound_capacity;
};

typedef struct {
  int32_t index, mirror;
} ps2_graphic_frame_t;

typedef struct {
  int (*draw_frame)(void *context, const ps2_graphic_t *graphic,
                    int32_t direction, int32_t frame, int32_t x, int32_t y,
                    uintptr_t render_argument, uint32_t draw_argument,
                    uint8_t minimum_layer);
  void *context;
} ps2_graphic_draw_view_t;

/* Original composite submission to 2622D0: table order, signed heading
 * filters/remapping and two layer-dependent anchors. No implicit root,
 * recursion, modulo heading or frame normalization. Returns the original
 * visited-record count (including filtered records), or diagnosed -1.
 * The two opaque arguments are forwarded, not interpreted here. */
int ps2_func_262570(const ps2_graphic_t *self, int32_t direction, int32_t frame,
                    int32_t x, int32_t y, int32_t ground_x, int32_t ground_y,
                    uintptr_t render_argument, uint32_t draw_argument,
                    uint32_t minimum_layer, const ps2_graphic_draw_view_t *view);

typedef struct ps2_graphic_table ps2_graphic_table_t;
/* Owned, stable-address metadata from reader 261920 and binding 261E20.
 * Keeps all delta views and directional sound frame/id events, not the
 * sandbox's first-four subset. Sound IDs are not resolved resources.
 * Requires exact
 * EOF; archive form loads entry 163 without disturbing scenario staging.
 * NULL on diagnosed error. This does not load SLP/audio resource classes.
 * Negative/absent/out-of-range graphic IDs are ordinary lookup misses. */
ps2_graphic_table_t *ps2_graphic_table_load(const uint8_t *buf, size_t size);
ps2_graphic_table_t *ps2_graphic_table_load_archive(void);
const ps2_graphic_t *ps2_graphic_table_find(const ps2_graphic_table_t *table,
                                            int id);
/* Borrowed GENIE_MAX_GRAPHICS-slot reference bank, valid until table release.
 */
const ps2_graphic_t *const *
ps2_graphic_table_references(const ps2_graphic_table_t *table);
void ps2_graphic_table_release(ps2_graphic_table_t *table);

typedef struct {
  const ps2_graphic_t *graphic; /* sprite+0x00 */
  int16_t f04, f06;
  uint8_t frame, kind, f0A, active; /* +0x08/+0x09/+0x0A/+0x0B */
} ps2_sprite_t;

typedef struct {
  ps2_sprite_t base;
  float frame_duration, f10; /* +0x0C/+0x10 */
  uint32_t f14;              /* previous speed float32 bits */
  uint8_t f18, f19, f1A, f1B;
} ps2_animated_sprite_t;

#ifdef _arch_dreamcast
enum { PS2_ANIMATED_SPRITE_COUNT = 1500 };
#else
enum { PS2_ANIMATED_SPRITE_COUNT = 6000 };
#endif
typedef struct {
  ps2_animated_sprite_t sprites[PS2_ANIMATED_SPRITE_COUNT];
} ps2_animated_sprite_pool_t;

#ifdef _arch_dreamcast
enum { PS2_STATIC_SPRITE_COUNT = 2400 };
#else
enum { PS2_STATIC_SPRITE_COUNT = 4000 };
#endif
typedef struct {
  ps2_sprite_t sprites[PS2_STATIC_SPRITE_COUNT];
} ps2_static_sprite_pool_t;

typedef struct ps2_sprite_node ps2_sprite_node_t;
struct ps2_sprite_node {
  ps2_sprite_t *sprite;
  ps2_sprite_node_t *next;
  uint8_t animated, order, flags, extra_refs; /* node+0x08..0x0B */
};

#ifdef _arch_dreamcast
enum { PS2_SPRITE_NODE_COUNT = 4400 };
#else
enum { PS2_SPRITE_NODE_COUNT = 10000 };
#endif
typedef struct {
  ps2_sprite_node_t nodes[PS2_SPRITE_NODE_COUNT];
  ps2_sprite_node_t *free_head;
} ps2_sprite_node_pool_t;

struct ps2_object;
typedef struct ps2_sprite_list {
  ps2_sprite_node_t *head;  /* list+0x00 */
  struct ps2_object *owner; /* list+0x04, borrowed */
} ps2_sprite_list_t;

typedef struct ps2_sprite_creation_view {
  ps2_static_sprite_pool_t *statics;    /* actual global 532300 */
  ps2_animated_sprite_pool_t *animated; /* actual global 53DE80 */
  ps2_sprite_node_pool_t *nodes;        /* actual global 514E30 */
  const ps2_graphic_sound_view_t *sounds;
} ps2_sprite_creation_view_t;

typedef struct {
  const ps2_graphic_draw_view_t *graphics;
  const ps2_graphic_sound_view_t *sounds;
  int32_t queue_mask; /* original gp-73CC, nonzero suppresses animation sound */
  int preserve_pending_sound; /* read-only sprite queries, not a draw */
  /* owner+8->player: player+B98->world+98 versus player+BA0 */
  int (*owner_view)(void *context, const struct ps2_object *owner,
                     int16_t *world_player, int32_t *owner_player);
  void *context;
} ps2_sprite_draw_view_t;

/* Original list initializer: head=NULL, borrowed owner, native methods
 * provided by this module instead of a stored PS2 vtable pointer.
 * Returns self, or NULL with diagnostics for a missing list. */
ps2_sprite_list_t *ps2_func_1820D0(ps2_sprite_list_t *self,
                                   struct ps2_object *owner);

/* 0/1 = original predicate, -1 = diagnosed invalid native input.
 * The delta query tests immediate child layers, without recursion. A NULL
 * delta buffer falls back to the graphic's own layer, even for count > 0.
 * Views and child resources remain externally owned. */
int ps2_func_2634A0(const ps2_graphic_t *self);
int ps2_func_183740(const ps2_sprite_t *self);

/* Original frame-index output and v0 mirror result, without clamping inputs.
 * The two-angle mirrored case returns direction itself, not a boolean.
 * Preserves 32-bit wrapping. Returns 1, or -1 on diagnosed NULL input. */
int ps2_func_2621E0(const ps2_graphic_t *self, int32_t direction, int32_t frame,
                    ps2_graphic_frame_t *out);

/* Complete animated-sprite initializer, not an object initializer or a
 * renderer. Preserves active, uses the shared original RNG only on the
 * original flag/duration branch, and keeps the original frame-count edge.
 * Returns 1, or -1 with diagnostics for NULL input. */
int ps2_func_183780(ps2_animated_sprite_t *self, const ps2_graphic_t *graphic);
/* Static initializer preserves active and dispatches the real 0->1
 * graphic sound interval only when play_sound!=0. A missing required
 * sound resource/backend is diagnosed, possibly after field writes. */
int ps2_func_183240(ps2_sprite_t *self, const ps2_graphic_t *graphic,
                    int32_t direction, const struct ps2_object *owner,
                    int play_sound, const ps2_graphic_sound_view_t *sounds);
int ps2_func_183390(ps2_sprite_t *self, int32_t x, int32_t y);
/* Original static/animated drawing. Primary anchors include the sprite's
 * short offsets; alternate anchors do not. Heading is signed low16 for
 * drawing but unmodified for sound. f0A requires the actual owner view,
 * and NULL owner hides a flagged sprite. Animation sound clears f19 even
 * when hidden/fog-suppressed, but not when graphic is NULL.
 * 1/-1 with diagnostics; earlier draw/sound side effects survive errors. */
int ps2_func_183460(const ps2_sprite_t *self, int32_t direction,
                    int32_t x, int32_t y, int32_t ground_x, int32_t ground_y,
                    uintptr_t render_argument, uint32_t draw_argument,
                    const struct ps2_object *owner,
                    const ps2_sprite_draw_view_t *view);
int ps2_func_183CC0(ps2_animated_sprite_t *self, int32_t direction,
                    int32_t x, int32_t y, int32_t ground_x, int32_t ground_y,
                    uintptr_t render_argument, uint32_t draw_argument,
                    const struct ps2_object *owner,
                    const ps2_sprite_draw_view_t *view);
/* Original list drawing: low16 anchors, static/animated dispatch and flag2
 * suppression of subsequent equal-order nodes, even after a hidden draw.
 * Empty lists need no pool/backend. Visited nodes must belong to the pool.
 * Animated nodes reference a real animated sprite base. 1/-1. */
int ps2_func_1829F0(const ps2_sprite_list_t *self,
                    const ps2_sprite_node_pool_t *pool, int32_t direction,
                    int32_t x, int32_t y, int32_t ground_x, int32_t ground_y,
                    uintptr_t render_argument, uint32_t draw_argument,
                    const ps2_sprite_draw_view_t *view);

/* Complete field/control update, not drawing or sound dispatch. A sprite
 * without a graphic or with f1B == 0 only clears f19/f1A, as original.
 * Returns 1, or -1 with diagnostics for invalid native input, unsupported
 * float-to-word conversion, or the original zero-frame infinite loop.
 * Errors can follow partial updates; no rollback is performed.
 * Native float32 arithmetic is not a bit-exact EE FPU emulation. */
int ps2_func_1839D0(ps2_animated_sprite_t *self, float elapsed, float speed);

/* Reset only clears active; it does not destroy resources or owners.
 * Allocate the first inactive slot, or return NULL on pool exhaustion.
 * Release accepts an already inactive sprite, matching the original.
 * Invalid native arguments are diagnosed; pool storage must stay in place. */
int ps2_func_1841B0(ps2_animated_sprite_pool_t *pool);
ps2_animated_sprite_t *ps2_func_184210(ps2_animated_sprite_pool_t *pool,
                                       const ps2_graphic_t *graphic);
int ps2_func_183920(ps2_animated_sprite_t *self);
int ps2_func_183380(ps2_sprite_t *self);
int ps2_func_184070(ps2_static_sprite_pool_t *pool);
ps2_sprite_t *ps2_func_1840D0(ps2_static_sprite_pool_t *pool,
                              const ps2_graphic_t *graphic, int32_t direction,
                              const struct ps2_object *owner, int play_sound,
                              const ps2_graphic_sound_view_t *sounds);
/* Original flag1 chooses animated versus static pool. Only the static
 * branch emits initialization sound. No default pools/backend or class
 * installation. NULL on exhaustion/error; previous mutations survive. */
ps2_sprite_t *ps2_func_263450(const ps2_graphic_t *graphic,
                              const struct ps2_object *owner, int32_t direction,
                              const ps2_sprite_creation_view_t *view);

/* Node-pool reset zeroes all nodes and rebuilds the free chain; it does not
 * destroy sprites. Allocation pops without clearing fields; release pushes
 * LIFO and accepts NULL. Release each allocated node exactly once.
 * Pool storage must remain in place after reset.
 * Invalid native pointers and original allocation exhaustion are diagnosed. */
int ps2_func_183150(ps2_sprite_node_pool_t *pool);
ps2_sprite_node_t *ps2_func_1831B0(ps2_sprite_node_pool_t *pool);
int ps2_func_183210(ps2_sprite_node_pool_t *pool, ps2_sprite_node_t *node);

/* Complete original removal/reference decrement and temporal list update.
 * The explicit pool replaces the original global, not the sprite factory.
 * Animated nodes must reference the base of a ps2_animated_sprite_t.
 * Lists borrow their owner, sprites and allocated nodes; all must stay live.
 * Flag-1 completion ignores extra_refs, as original. The update also keeps
 * the original link cursor unchanged for flag-1 survivors.
 * 1 = success (including a removal miss), -1 = diagnosed invalid native
 * data or a callee error. Errors may follow partial mutations, no rollback.
 * No drawing or class construction is implied. */
int ps2_func_1827B0(ps2_sprite_list_t *self, ps2_sprite_node_pool_t *pool,
                    const ps2_graphic_t *graphic);
int ps2_func_182890(ps2_sprite_list_t *self, ps2_sprite_node_pool_t *pool,
                    float elapsed, float speed);
/* Clear every reachable node, ignoring flags/extra_refs; owner is preserved.
 * The adoption method clears first, then installs a disjoint, live chain
 * from the same pool without cloning it. No sprite/list storage is freed.
 * Same status and partial-error contracts as removal/update above. */
int ps2_func_1824A0(ps2_sprite_list_t *self, ps2_sprite_node_pool_t *pool);
int ps2_func_1825D0(ps2_sprite_list_t *self, ps2_sprite_node_pool_t *pool,
                    ps2_sprite_node_t *head);
/* Original list destructor. Low signed16 mode > 0 frees the list itself,
 * which must then be malloc-compatible. Other modes only clear it.
 * NULL self is unchanged. A callee error preserves remaining list fields. */
int ps2_func_1820F0(ps2_sprite_list_t *self, ps2_sprite_node_pool_t *pool,
                    int32_t mode);
/* Rebuild through the real sprite/node factories, restoring self's old head.
 * Returns a separately owned node chain in copy (including a partial chain
 * on a diagnosed error); the caller must adopt/clear it. Sprite animation
 * state is initialized, not copied. Duplicate graphics merge as in182610.
 * The output must not alias self->head; invalid aliasing is diagnosed
 * before any allocation or mutation. */
int ps2_func_182550(ps2_sprite_list_t *self,
                    const ps2_sprite_creation_view_t *view,
                    ps2_sprite_node_t **copy);
/* Original frame methods. The getter returns the first matching frame or0,
 * the setter updates every match. Animated set also writes f18. No clamping
 * to the graphic's frame count. Get:0..255/-1 error; setters:1/-1 error. */
int ps2_func_1835F0(const ps2_sprite_t *self);
int ps2_func_183F00(const ps2_animated_sprite_t *self);
int ps2_func_183600(ps2_sprite_t *self, int32_t frame);
int ps2_func_183F10(ps2_animated_sprite_t *self, int32_t frame);
int ps2_func_182D20(const ps2_sprite_list_t *self,
                    const ps2_sprite_node_pool_t *pool,
                    const ps2_graphic_t *graphic);
int ps2_func_182E00(ps2_sprite_list_t *self, const ps2_sprite_node_pool_t *pool,
                    const ps2_graphic_t *graphic, int32_t frame);
/* Original addition: dirty before duplicate lookup, wrapping extra_refs,
 * ascending low-byte order (new first among equals), real factory and
 * low16 offsets. Reused nodes retain extra_refs. NULL graphic is a no-op;
 * otherwise errors are diagnosed, without rollback of earlier writes. */
int ps2_func_182610(ps2_sprite_list_t *self,
                    const ps2_sprite_creation_view_t *view,
                    const ps2_graphic_t *graphic, int32_t order, int32_t x,
                    int32_t y, int32_t direction);
/* Heading notification only dispatches static 0->1 sound intervals;
 * animated 183F60 is an actual no-op. No frame or heading is stored here. */
int ps2_func_183610(const ps2_sprite_t *self, int32_t direction,
                    const struct ps2_object *owner,
                    const ps2_graphic_sound_view_t *sounds);
int ps2_func_182E90(const ps2_sprite_list_t *self,
                    const ps2_sprite_node_pool_t *pool, int32_t direction,
                    const ps2_graphic_sound_view_t *sounds);

typedef struct ps2_effect ps2_effect_t;
struct ps2_effect {
  int32_t screen_x, screen_y; /* +00/+04, sign-extended shorts */
  int32_t timestamp, direction, f10, frame_interval, bucket; /* +08..+18 */
  float x, y, z;                                             /* +1C/+20/+24 */
  const ps2_graphic_t *graphic;                              /* +28 */
  ps2_scn_tile_t *tile;                                      /* +2C */
  ps2_effect_t *next, *prev;             /* +30/+34, active/free links */
  ps2_effect_t *bucket_next, *tile_next; /* +38/+3C */
  uint8_t flags, f41[3];                 /* +40..+43 */
};

enum { PS2_EFFECT_CHUNK_COUNT = 100, PS2_EFFECT_BUCKET_COUNT = 60 };
typedef struct ps2_effect_chunk {
  ps2_effect_t effects[PS2_EFFECT_CHUNK_COUNT];
  struct ps2_effect_chunk *next; /* original chunk+1A90 */
} ps2_effect_chunk_t;

typedef struct {
  ps2_scn_map_t *map;        /* actual world+3C, borrowed */
  int32_t timestamp;         /* actual world+18 */
  ps2_effect_t **tile_heads; /* native sidecars for tile+18 */
  size_t tile_count;
  int16_t scale_x, scale_y; /* map+8EB4/+8EB2 */
} ps2_effect_world_view_t;

typedef struct ps2_effect_manager {
  ps2_effect_chunk_t *chunks;                     /* +00 */
  ps2_effect_t *free_head, *active;               /* +04/+08 */
  ps2_effect_t *buckets[PS2_EFFECT_BUCKET_COUNT]; /* +0C */
  int32_t cursor;                                 /* +FC */
  const ps2_effect_world_view_t *world; /* +100, borrowed stable view */
  int32_t timestamp, counter;           /* +104/+108 */
} ps2_effect_manager_t;

typedef struct ps2_effect_emission_view {
  int32_t game_world_random; /* actual global game->world+94 */
  int (*clock)(void *context,
               int32_t *timestamp); /* 2261C0 platform boundary */
  void *clock_context;
  const ps2_effect_audio_view_t *audio;
} ps2_effect_emission_view_t;

/* Original manager initialization and 100-record chunk growth. Init only
 * fresh/released storage. Growth zeroes the new chunk and pushes records
 * 0..99 onto the existing free chain; no payload resources are constructed.
 * The supplied world view must stay live. 1=completed, -1=diagnosed error. */
int ps2_func_260950(ps2_effect_manager_t *self,
                    const ps2_effect_world_view_t *world);
int ps2_func_260A20(ps2_effect_manager_t *self);
/* Original allocation/emission, actual projection and audio dispatch.
 * The explicit view is needed only for the graphic flag4 random phase,
 * effect flag20 clock, or effect flag8 audio branch. No default clock or
 * audio backend is installed. Random and world time are the actual values.
 * Clamps to width-1/height-1; preserves stale nonbucket links/payload.
 * NULL means a diagnosed failure, possibly AFTER inserting the effect.
 * No rollback. The original single bucket-index subtraction is preserved;
 * an index still outside0..59 is diagnosed rather than corrupting memory. */
ps2_effect_t *ps2_func_260AB0(ps2_effect_manager_t *self,
                              const ps2_graphic_t *graphic, int32_t direction,
                              uint32_t flags, int32_t lifetime, float x,
                              float y, float z,
                              const ps2_effect_emission_view_t *view);
/* Complete original tile relinking/terrain projection. An effect belongs
 * to a live chunk of this manager; all tile chains use those same chunks.
 * Coordinates are already clamped by the caller, not by this routine.
 * Relinks even within the same tile, raises z only below terrain, and
 * sign-extends each wrapped 16-bit projection into its 32-bit field.
 * Sidecars must cover the unchanged 1..200 native map and remain live.
 * 1=completed, -1=diagnosed invalid storage/coordinates/cyclic traversal;
 * errors can follow partial updates. Does not draw, emit or play sound. */
int ps2_func_261340(ps2_effect_manager_t *self, ps2_effect_t *effect);
/* Original position setter (NULL effect is a no-op), release, time-bucket
 * update and clear. Release gates on flag4, clears all flags, unlinks tile,
 * bucket and active lists, then pushes LIFO; other payload/links survive.
 * Update uses the original unsigned elapsed >1000 test, 60-bucket cursor
 * and f10 round count. Clear syncs timestamp, but preserves cursor/counter.
 * NULL manager/effect release is a no-op. Other invalid storage/chains and
 * the original nonadvancing clear loop are diagnosed. Same 1/-1 status.
 * No drawing, effect emission, real-time clock or audio is supplied here. */
int ps2_func_260FD0(ps2_effect_manager_t *self, ps2_effect_t *effect, float x,
                    float y, float z);
/* Original visibility setter; NULL is a no-op. Nonzero clears flag10. */
int ps2_func_261000(ps2_effect_t *effect, int32_t visible);

typedef struct {
  int (*begin)(void *context, int32_t mode); /* original 17DCA0 */
  int32_t *screen_y_state;                  /* shared original gp-73C8 */
  /* Original 262570 submission: both anchor pairs are x/y, palette and
   * flags are zero, and the caller's opaque t0 word is forwarded unchanged.
   * Callbacks return nonnegative on completion or diagnosed -1. */
  int (*draw_graphic)(void *context, const ps2_graphic_t *graphic,
                      int32_t direction, int32_t frame, int32_t x, int32_t y,
                      uint32_t draw_argument);
  void *context;
  int (*clock)(void *context, int32_t *timestamp); /* original 2261C0 */
  void *clock_context;
} ps2_effect_draw_view_t;

/* Complete original per-tile effect submission, not a rasterizer. Traverses
 * tile_next, preserves visibility/hidden gates, signed frame selection,
 * unsigned clock subtraction/division and explicit flag1 looping.
 * Head and visited links must belong to this manager's live chunks.
 * Empty/hidden chains need no drawing backend. Status1/-1; earlier callback
 * effects and screen_y_state writes survive errors. No default clock/backend. */
int ps2_func_261040(const ps2_effect_manager_t *self,
                    const ps2_effect_t *head, int32_t origin_x, int32_t origin_y,
                    uint32_t draw_argument, uint32_t visibility,
                    const ps2_effect_draw_view_t *view);
int ps2_func_260ED0(ps2_effect_manager_t *self, ps2_effect_t *effect);
int ps2_func_2611E0(ps2_effect_manager_t *self);
int ps2_func_2612C0(ps2_effect_manager_t *self);
/* Native lifetime helper, not original 2609B0. Discard external effect
 * references/tile heads before release; borrowed views are not freed.
 * Clears this manager after releasing its chunks. NULL is accepted. */
void ps2_effect_manager_release(ps2_effect_manager_t *self);

#endif
