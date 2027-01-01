#ifndef AOE2DC_PS2_TERRAIN_H
#define AOE2DC_PS2_TERRAIN_H

#include "ps2_object.h"

enum { PS2_TERRAIN_POPULATION_CAPACITY = 30 };

typedef struct ps2_terrain_update_view ps2_terrain_update_view_t;
typedef struct ps2_terrain_placement ps2_terrain_placement_t;
typedef int (*ps2_terrain_placement_check_t)(
    const ps2_terrain_update_view_t *view, const ps2_terrain_placement_t *self,
    ps2_object_player_t *owner, float x, float y, int32_t *blocking_id,
    uint8_t fog, uint8_t check_slope, int32_t unused, int32_t terrain_size,
    uint8_t ignore_height, uint8_t check_objects, const ps2_object_t *ignore,
    uint8_t collision_filter, const ps2_object_t *height_object);

typedef struct {
    int16_t ids[PS2_TERRAIN_POPULATION_CAPACITY];       /* map+192, stride1A0 */
    int16_t density[PS2_TERRAIN_POPULATION_CAPACITY];   /* map+1CE */
    uint8_t mode[PS2_TERRAIN_POPULATION_CAPACITY];      /* map+20A */
    int16_t count;                                   /* map+228 */
} ps2_terrain_population_t;

struct ps2_terrain_placement {
    ps2_object_master_t *master; /* borrowed actual master, not a copied class */
    int16_t adjacent, terrain_a, terrain_b; /* master+46/+48/+4A */
    uint8_t slope;                         /* master+56 */
    const float *costs;                    /* world+68[master+58] */
    size_t cost_count;
    ps2_terrain_placement_check_t check;    /* actual master vt+3C, never a base fallback */
};

struct ps2_terrain_update_view {
    ps2_terrain_map_view_t *terrain;
    int16_t terrain_count;                    /* map+8EA8 */
    const ps2_terrain_population_t *population;
    size_t population_count;
    ps2_map_objects_t *objects;               /* same map's actual object plane */
    const struct ps2_object_destruction_view *destruction;
    const ps2_terrain_placement_t *placements; /* actual master's borrowed metadata */
    size_t placement_count;
    int32_t game_mode;                        /* game+1C8 */
    uint8_t open_docks;                       /* PS2_RULES_EVENTS: 2D7F90 tells trebuchets by class, not by id,
                                               * and leaves the objects out of 1C7860 */
    const int16_t *mode7_master_id;           /* game+40C, editor's selected master */
    int (*mode7_can_garrison)(ps2_object_t *blocker,
                                  ps2_object_player_t *current,
                                  int16_t selected, int32_t allied); /* 278990 */
};

/* Original placement validator, including terrain costs, adjacency, slope,
 * fog, object-height and object-overlap queries. All metadata is borrowed
 * from the named original fields; no class/table is installed here.
 * The master id59 size_z=1 write is intentional. Returns original 0..7,
 * or diagnosed -1 for missing/unsafe native storage. */
int ps2_func_1C7860(const ps2_terrain_update_view_t *view,
                    const ps2_terrain_placement_t *self,
                    ps2_object_player_t *owner, float x, float y,
                    int32_t *blocking_id, uint8_t fog, uint8_t check_slope,
                    int32_t unused, int32_t terrain_size, uint8_t ignore_height,
                    uint8_t check_objects, const ps2_object_t *ignore,
                    uint8_t collision_filter, const ps2_object_t *height_object);

/* Original type70 master vt+3C (2D7F90), not the interchangeable base gate.
 * The mode7 garrison callback must be bound to real 278990 before use;
 * otherwise a collision requiring it fails explicitly. */
int ps2_func_2D7F90(const ps2_terrain_update_view_t *view,
                    const ps2_terrain_placement_t *self,
                    ps2_object_player_t *owner, float x, float y,
                    int32_t *blocking_id, uint8_t fog, uint8_t check_slope,
                    int32_t unused, int32_t terrain_size, uint8_t ignore_height,
                    uint8_t check_objects, const ps2_object_t *ignore,
                    uint8_t collision_filter, const ps2_object_t *height_object);

/* Complete original population notification. Coordinates and old_terrain
 * use their original signed16 accesses, but generation uses full-word x/y.
 * Removes matching old terrain objects (or dispatches real vt7C), preserves
 * inclusive id exclusions, RNG order, density chunks and reused positions.
 * Placement and creation dispatch through real native original services;
 * missing services fail explicitly, never a successful empty notification.
 * Bind 1C7860 only for masters whose actual vt3C selects it; building
 * override2D6290 is not interchangeable with that base implementation.
 * The original unused a2 argument is omitted. Returns 1 / diagnosed -1.
 * Earlier object/terrain/RNG mutations survive errors. */
int ps2_func_1CDF30(const ps2_terrain_update_view_t *self,
                    ps2_object_player_t *owner, int32_t y, int32_t x,
                    int32_t old_terrain, int32_t remove,
                    int32_t exclude_first, int32_t exclude_last);

/* Complete rectangle update: low-byte terrain eligibility/one-hop enabled
 * alias, original signed16 clip, optional writes AND population notification,
 * expanded overlay removal/priority pass and dirty rectangle.
 * A NULL owner is the actual no-population branch, not an empty callback.
 * The original unused a2 argument is omitted. Clip's zero return is not an
 * original early exit; unsafe physical accesses are diagnosed instead.
 * Returns 1 / -1, with no rollback of preceding effects. */
int ps2_func_1CF9B0(const ps2_terrain_update_view_t *self,
                    ps2_object_player_t *owner,
                    int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                    int32_t terrain, uint8_t paint, int32_t remove);

typedef struct ps2_building_terrain_view {
    const ps2_terrain_update_view_t *updates; /* object's owner's actual map */
    uint8_t *deferred;                       /* borrowed object+15A */
    uint8_t map_f8ECD, map_f8ECE;             /* current player's actual map */
} ps2_building_terrain_view_t;

/* Complete original building paint and fog/deferred wrapper. Uses master
 * f4C/f50 (NOT size_x/y), epsilon0.001, id109 exclusions, terrain27 whitelist,
 * actual current-player1378C0 and map flags. Dirty/overlay notification only
 * follows an original write; terrain27 is not itself on the whitelist.
 * No object/master vtable or constructor is installed. Returns 1 / -1. */
int ps2_func_270BA0(ps2_object_t *self,
                    const ps2_building_terrain_view_t *view, int32_t terrain);
int ps2_func_270A20(ps2_object_t *self,
                    const ps2_building_terrain_view_t *view, int32_t terrain);
/* Original draw-time deferred terrain flush: FF does not access services.
 * Clears object+15A only after 270BA0 completes; errors preserve it and
 * propagate without rolling back any preceding terrain writes. */
int ps2_func_270E30(ps2_object_t *self,
                    const ps2_building_terrain_view_t *view);

/* DC: with a person at each of two screens the ground under a building changes
 * at once in both worlds. What the one at this screen has not seen (270A20
 * would have left it for later) is kept here, only to draw: it is in no sum
 * and in no saved game. When it is full, more ground shows as it is. */
typedef struct ps2_hidden_ground {
    uint16_t count;
    uint8_t noting, drawn;
    struct { uint16_t tile; uint8_t before, now; } items[1024];
} ps2_hidden_ground_t;
/* Around the drawing: puts the old ground in the map, and the true one back. */
void ps2_ground_hide(const ps2_object_registry_t *world, int everything_seen);
void ps2_ground_show(const ps2_object_registry_t *world);

#endif
