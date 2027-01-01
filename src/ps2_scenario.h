#ifndef AOE2DC_PS2_SCENARIO_H
#define AOE2DC_PS2_SCENARIO_H

/* Port of the SLES-50282 scenario object reader (AGE2.ELF):
 *   func_00304460  TRIBE scenario constructor (0x61F8 bytes, vptr 0x4DE720)
 *   func_00239410  RGE scenario constructor (vptr 0x4DAFC0)
 * Field comments give the PS2 object offset. */

#include <stddef.h>
#include <stdint.h>

#define PS2_SCN_PLAYERS 16
#define PS2_SCN_TEXT 0xE0 /* func_00239E90 buffer size */
enum { PS2_SCN_SCALE_X = 30, PS2_SCN_SCALE_Y = 15 }; /* 1C93C0 */

/* Returns the localized string for an id, or NULL (gp-0x7640 vt+0x28). */
typedef const char *(*ps2_string_lookup_t)(int32_t id);

/* func_002D4B80 entry, 0x30 bytes. */
typedef struct ps2_timeline_entry {
    int32_t f00;                 /* +0x00 */
    int8_t f04;                  /* +0x04 */
    int16_t f06;                 /* +0x06 */
    int8_t f08;                  /* +0x08 */
    int32_t f0C, f10, f14;       /* +0x0C */
    int16_t f18;                 /* +0x18 */
    void *object_a;              /* +0x1C, func_001EC550(player, f20) */
    int16_t f20;                 /* +0x20 */
    void *object_b;              /* +0x24, func_001EC550(player, f28) */
    int16_t f28;                 /* +0x28 */
    struct ps2_timeline_entry *next; /* +0x2C */
    int16_t player_a, player_b;  /* DC: stack temps 0x6C/0x6E kept for tests */
} ps2_timeline_entry_t;

/* func_002D4B80 object, 0x14 bytes. */
typedef struct {
    void *world;                 /* +0x00 */
    ps2_timeline_entry_t *first; /* +0x04 */
    int16_t count;               /* +0x08 */
    int16_t f0A;                 /* +0x0A */
    int32_t f0C;                 /* +0x0C */
} ps2_timeline_t;

/* func_00201300 object, 0x24 bytes. */
typedef struct {
    uint8_t *data;               /* +0x00 header + palette + pixels */
    uint8_t *header;             /* +0x04 */
    uint8_t *pixels;             /* +0x08 data + 0x428 */
    void *surface;               /* +0x0C */
    int32_t exists;              /* +0x10 */
    int32_t width;               /* +0x14 */
    int32_t height;              /* +0x18 */
    int16_t orientation;         /* +0x1C */
} ps2_scn_bitmap_t;

typedef struct {
    /* RGE scenario */
    ps2_timeline_t *timeline;                    /* +0x0000 */
    void *world;                                 /* +0x0004 */
    uint8_t f0008;                               /* +0x0008 */
    char player_name[PS2_SCN_PLAYERS][256];      /* +0x0010 */
    int32_t player_name_id[PS2_SCN_PLAYERS];     /* +0x1010 */
    char *instructions;                          /* +0x1050, PS2_SCN_TEXT bytes */
    char *message[5];                            /* +0x1054 */
    int32_t message_id[5];                       /* +0x1068 */
    char *ai_name[PS2_SCN_PLAYERS];              /* +0x131C, PS2_SCN_TEXT bytes */
    char *city_plan_name[PS2_SCN_PLAYERS];       /* +0x135C, PS2_SCN_TEXT bytes */
    char *personality_name[PS2_SCN_PLAYERS];     /* +0x139C, PS2_SCN_TEXT bytes */
    uint8_t ai_type[PS2_SCN_PLAYERS];            /* +0x13DC */
    int32_t f13EC[6][PS2_SCN_PLAYERS];           /* +0x13EC..0x156C */
    char cinematic[4][PS2_SCN_TEXT];             /* +0x156C pregame, victory, loss, bitmap */
    float version;                               /* +0x18EC */
    int32_t f18F0[PS2_SCN_PLAYERS];              /* +0x18F0 */
    int32_t f1930[PS2_SCN_PLAYERS];              /* +0x1930 */
    int32_t f1970[PS2_SCN_PLAYERS];              /* +0x1970, setup civ ids, slot0 = player1 before remapping */
    int32_t f19B0[PS2_SCN_PLAYERS];              /* +0x19B0, active setup slots (23A490) */
    ps2_scn_bitmap_t *bitmap;                    /* +0x19F0 */
    /* TRIBE scenario */
    int32_t resources[PS2_SCN_PLAYERS][6];       /* +0x19F4 */
    int32_t f1B74[6];                            /* +0x1B74 */
    uint8_t f1B8C[PS2_SCN_PLAYERS][12][0x3C];    /* +0x1B8C */
    int32_t f488C[PS2_SCN_PLAYERS][PS2_SCN_PLAYERS]; /* +0x488C */
    int32_t f4C8C[PS2_SCN_PLAYERS];              /* +0x4C8C */
    int32_t f4CCC;                               /* +0x4CCC */
    int32_t f4CD4;                               /* +0x4CD4 */
    int32_t f4CD8[PS2_SCN_PLAYERS][20];          /* +0x4CD8 */
    int32_t f51D8[3];                            /* +0x51D8 */
    int32_t f51E4[PS2_SCN_PLAYERS];              /* +0x51E4 */
    int32_t f5224, f5228, f522C;                 /* +0x5224 */
    int32_t f5230[PS2_SCN_PLAYERS];              /* +0x5230 */
    int32_t f5270[PS2_SCN_PLAYERS][30];          /* +0x5270 */
    int32_t f59F0[PS2_SCN_PLAYERS];              /* +0x59F0 */
    int32_t f5A30[PS2_SCN_PLAYERS][30];          /* +0x5A30 */
    int32_t f61B0[PS2_SCN_PLAYERS];              /* +0x61B0 */
    int32_t f61F0, f61F4;                        /* +0x61F0 */
} ps2_scenario_t;

/* func_00239410 / func_00304460. The object is caller storage, as after
 * operator new(0x61F8). */
ps2_scenario_t *ps2_func_239410(ps2_scenario_t *self, int fd, void *world,
                                ps2_string_lookup_t lookup);
ps2_scenario_t *ps2_func_304460(ps2_scenario_t *self, int fd, void *world,
                                ps2_string_lookup_t lookup);
/* Releases what the constructors allocated (DC: destructor not ported yet). */
void ps2_scenario_release(ps2_scenario_t *self);

/* ---- func_00332450 (RGE world scenario load) and what it reads ---- */

#define PS2_SCN_MAX_PLAYERS 9     /* tmp map table in func_332450 */
#define PS2_SCN_COND_PARAMS 16    /* func_300CC0 */
#define PS2_SCN_EFFECT_PARAMS 23  /* func_301760 */

/* func_001C98A0 / func_001C9FA0: tile stride 0x1C. Pointer slots remain
 * opaque PS2 words so the layout is the same on 32- and 64-bit hosts. */
typedef struct {
    int16_t screen_x, screen_y;  /* tile+0x00/+0x02 */
    uint8_t f04;                 /* tile+0x04 */
    uint8_t terrain;             /* tile+0x05 */
    uint8_t elevation;           /* tile+0x06 */
    uint8_t f07, f08, f09, f0A, f0B, f0C, f0D, f0E, f0F;
    uint32_t object, overlay;    /* tile+0x10/+0x14, unresolved PS2 slots */
    uint8_t f18[4];              /* tile+0x18..0x1B */
} ps2_scn_tile_t;

typedef struct {
    int32_t width, height;       /* map+0x08, map+0x0C */
    ps2_scn_tile_t *tiles;       /* rows at map+0x8E8C, row-major */
} ps2_scn_map_t;

/* DC native-layout entry to the geometry part of func_1CF3E0 with all three
 * flags zero, before any objects occupy the map. Requires allocated tiles.
 * Does not invoke the general ps2_terrain update/population services,
 * visibility callbacks or engine managers. */
void ps2_scn_map_rebuild_geometry(ps2_scn_map_t *map);
/* func_1CAFB0 with flag 0 (world coordinates, no viewport subtraction).
 * Returns 0 with a diagnostic for invalid/non-finite native inputs. */
int ps2_scn_map_to_screen(const ps2_scn_map_t *map, float x, float y,
                          int32_t *screen_x, int32_t *screen_y);

typedef struct {
    float height, bias;
} ps2_scn_slope_t;

/* Shared piecewise arithmetic of 1CAFB0/266D20, verified against their
 * original jump tables. The movement default for slope >16 is flat. */
ps2_scn_slope_t ps2_scn_tile_slope(uint8_t slope, float x, float y);

/* Original inclusive dirty rectangle: normalize, clip, then write f07=0xCC
 * and f0A=low byte of flag. Wholly outside rectangles do nothing.
 * Reset 1C9F00 only writes f07/f08/f09/f0A/f0E.
 * Both require allocated 1..200 by 1..200 native maps, like projection.
 * Return 1, or -1 with diagnostics for invalid native input. */
int ps2_func_1C9E00(ps2_scn_map_t *map, int32_t x0, int32_t y0,
                   int32_t x1, int32_t y1, uint32_t flag);
int ps2_func_1C9F00(ps2_scn_map_t *map);

typedef struct {
    int8_t x0, y0, x1, y1; /* original packed map+8ED8 entry */
} ps2_scn_region_t;

/* Original terrain-link queries, not region-table construction.
 * Follow tilef0B==0x20 links using the real signed nibble offsets.
 * 1CA560 resolves ordinary/tag0x40 anchors; 1CA670 requires tag0x40 and
 * a nonzero f0C entry in the supplied borrowed map+8ED8 table. Its signed
 * byte offsets are subtracted/added without clipping or normalization.
 * Outputs start at input x/y and remain so on miss. Returns 1 = resolved,
 * 0 = original miss/outside, -1 = diagnosed invalid native input/metadata
 * or cyclic malformed links (original would never terminate).
 * No tile/map mutations, invented region metadata or reveal callbacks. */
int ps2_func_1CA560(const ps2_scn_map_t *map, int32_t x, int32_t y,
                   int32_t *anchor_x, int32_t *anchor_y);
int ps2_func_1CA670(const ps2_scn_map_t *map, const ps2_scn_region_t *regions,
                   uint32_t region_count, int32_t x, int32_t y,
                   int32_t *x0, int32_t *y0, int32_t *x1, int32_t *y1);

typedef struct {
    int16_t x, y;
} ps2_scn_region_point_t;

typedef struct {
    int16_t count, capacity;
    ps2_scn_region_point_t points[];
} ps2_scn_region_points_t;

enum { PS2_SCN_REGION_CAPACITY = 128 }; /* original 512-byte tables */

typedef struct {
    int32_t count, capacity; /* original map+8ED0/+8ED4 */
    ps2_scn_region_t regions[PS2_SCN_REGION_CAPACITY]; /* +8ED8 -> 938AC0 */
    ps2_scn_region_points_t *points[PS2_SCN_REGION_CAPACITY]; /* +8EDC -> 938CC0 */
} ps2_scn_region_table_t;

/* Native metadata lifetime, NOT a map constructor/destructor or tile setup.
 * Init only fresh/released storage. Mirrors the original count0/capacity128
 * and zeroed static tables; owns all point records made by 1CA7F0.
 * Release frees records and clears this view; NULL OK. */
int ps2_scn_region_table_init(ps2_scn_region_table_t *self);
void ps2_scn_region_table_release(ps2_scn_region_table_t *self);

/* Complete original metadata producer. Sorts endpoints, but never clips
 * bounds to the map. Rejects no-intersection and 1x1 rectangles with 0.
 * Deduplicates the four packed offset bytes, returning a 1-based id.
 * New records retain the original corner/stride-two insertion order and
 * point capacity; maps/tiles are NOT changed. Map shape must be 1..200,
 * but tiles need not exist yet. Use table.regions/count with 1CA670.
 * Diagnosed -1 for invalid views, native table exhaustion, unrepresentable
 * point capacity or OOM; no partial entry is published on failure. */
int ps2_func_1CA7F0(const ps2_scn_map_t *map, ps2_scn_region_table_t *table,
                   int32_t x, int32_t y, int32_t x0, int32_t y0,
                   int32_t x1, int32_t y1);

/* Original building-footprint region clear/mark. These change only tile
 * f0B bits0x60 and f0C, not visibility or obstruction planes. Both sort and
 * clip inclusive bounds, but an original 1x1 rectangle is a successful NO-OP
 * even for NULL map. Mark requires the anchor in the sorted pre-clip bounds;
 * it packs saturated -8..7 relative links and calls the real 1CA7F0 for the
 * anchor. A table is needed only if the clipped loop visits that anchor.
 * Clear preserves the original fixed inner-loop pointer: only the clipped
 * leftmost column is cleared, not every tile in the rectangle.
 * 1=completed, 0=original outside/anchor skip, -1=diagnosed native error.
 * Errors preserve earlier tile writes; clearing does not free metadata. */
int ps2_func_1CA430(ps2_scn_map_t *map, int32_t x0, int32_t y0,
                   int32_t x1, int32_t y1);
int ps2_func_1CA180(ps2_scn_map_t *map, ps2_scn_region_table_t *table,
                   int32_t x, int32_t y, int32_t x0, int32_t y0,
                   int32_t x1, int32_t y1);

/* Original point append to an allocated header+capacity-pairs record.
 * Skips NULL, (0,0), a full record and duplicates. Comparisons use the
 * original full signed words; stored coordinates retain their low shorts.
 * 1 = appended, 0 = original skip, -1 = diagnosed invalid native count.
 * The supplied allocation must actually hold its stated capacity. */
int ps2_func_1CAC00(ps2_scn_region_points_t *self, int32_t x, int32_t y);

/* func_332450 unit record (arguments of player vt+0x64). */
typedef struct {
    float x, y, z;               /* sp+0xD8/0xDC/0xE0 */
    int32_t id;                  /* sp+0xCC -> world+0x8C */
    int16_t type;                /* sp+0xEA */
    uint8_t state;               /* sp+0xEF */
    float angle;                 /* sp+0xE4 */
    int16_t frame;               /* sp+0xEC, -1 for version word "1.14" */
    int32_t garrison;            /* sp+0xD0 */
} ps2_scn_unit_t;

/* func_315560 victory condition entry (0x34 bytes). */
typedef struct {
    uint8_t type;                /* +0x00 */
    int32_t f04;                 /* +0x04 */
    int32_t player;              /* sp+0x8C, resolved to +0x08 */
    int32_t f0C, f10, f14, f18, f1C, f20; /* +0x0C..+0x20 */
    int32_t object_a, object_b;  /* sp+0x90/0x94, resolved to +0x24/+0x28 */
    uint8_t f2C, f2D, f2E;       /* +0x2C */
} ps2_scn_victory_entry_t;

/* func_317780 point entry. */
typedef struct {
    uint8_t f00, f01, f02, f04;  /* +0x00 +0x01 +0x02 +0x04 */
    int32_t f08, f0C, f10, f14, f18, f1C, f20; /* +0x08..+0x20 */
} ps2_scn_victory_point_t;

/* func_00315560 object (0x28 bytes, vptr 0x4DEAA0; TRIBE func_3071A0 sets 0x4DE760). */
typedef struct {
    float version;               /* sp+0x9C */
    int32_t count;               /* +0x04 */
    uint8_t f0C;                 /* +0x0C */
    ps2_scn_victory_entry_t *entries;
    int32_t f18, f1C, f20;       /* +0x18 +0x1C +0x20 */
    int32_t point_count;         /* sp+0x98 */
    ps2_scn_victory_point_t *points;
} ps2_scn_victory_t;

/* Player fields read by TRIBE player vt+0x68 (0x2DDA20) and vt+0x70 (0x2DDBD0). */
typedef struct {
    int present;                 /* DC: slot was read from the file */
    float attr[0x39];            /* player+0xBAC attributes */
    uint64_t attr_mask;          /* slots the scenario explicitly overrides */
    char *name;                  /* +0xB9C */
    float view_x, view_y;        /* +0xC6C +0xC70 */
    int16_t fC74, fC76;          /* +0xC74 +0xC76 */
    uint8_t fC58;                /* +0xC58, NOT civilization (+0xC59) */
    uint8_t relation[PS2_SCN_MAX_PLAYERS]; /* +0xBD8 bytes */
    int32_t stance[PS2_SCN_MAX_PLAYERS];   /* +0xBDC */
    int32_t f204A50;             /* argument for func_204A50 */
    ps2_scn_victory_t victory;   /* +0xB90, vt+0x124 -> func_3071A0 */
    int32_t unit_count;
    ps2_scn_unit_t *units;
} ps2_scn_player_t;

/* func_00300CC0 condition (0x4C bytes). */
typedef struct {
    int32_t type;                /* +0x04 */
    int32_t index;               /* +0x08 */
    int32_t param[PS2_SCN_COND_PARAMS]; /* +0x0C */
} ps2_scn_condition_t;

/* func_00301760 effect (0x74 bytes). */
typedef struct {
    int32_t type;                /* +0x04 */
    int32_t index;               /* +0x08 */
    int32_t param[PS2_SCN_EFFECT_PARAMS]; /* +0x0C */
    int32_t *selected;           /* +0x68, param[4] ids */
    char *text;                  /* +0x6C */
    char *sound;                 /* +0x70 */
} ps2_scn_effect_t;

/* func_003027D0 trigger (0x40 bytes). */
typedef struct {
    int32_t enabled;             /* +0x00 */
    uint8_t looping, f05;        /* +0x04 +0x05 */
    int32_t f08, f10, f38;       /* +0x08 +0x10 +0x38 */
    char *description;           /* +0x0C */
    char *name;                  /* +0x14 */
    int32_t effect_count;        /* +0x30 */
    ps2_scn_effect_t *effects;   /* +0x28 */
    int32_t *effect_order;       /* +0x2C */
    int32_t condition_count;     /* +0x20 */
    ps2_scn_condition_t *conditions; /* +0x18 */
    int32_t *condition_order;    /* +0x1C */
} ps2_scn_trigger_t;

/* func_003033E0 trigger system (0x30 bytes). */
typedef struct {
    double version;              /* gp-0x78E8 */
    uint8_t f04;                 /* +0x04 */
    int32_t count;               /* +0x18 */
    ps2_scn_trigger_t *triggers; /* +0x10 */
    int32_t *order;              /* +0x14 */
} ps2_scn_triggers_t;

/* Original 303640/302BE0/301970/300DE0 trigger block, little endian.
 * Not a complete game save. Encoded data are caller-owned.
 * Decode replaces a zero-initialized/owned destination only on success and
 * reports the exact block length; trailing bytes belong to the enclosing file.
 * Failure leaves destination, output pointer/size and consumed unchanged. */
int ps2_scn_triggers_encode(const ps2_scn_triggers_t *s, uint8_t **data, size_t *size);
int ps2_scn_triggers_decode(const uint8_t *data, size_t size,
                             ps2_scn_triggers_t *out, size_t *consumed);
void ps2_scn_triggers_release(ps2_scn_triggers_t *s);

typedef struct {
    int32_t next_object_id;      /* sp+0xC4 -> world+0x88 */
    ps2_scenario_t scenario;     /* world+0x74, vt+0x90 */
    ps2_scn_map_t map;           /* world+0x3C, vt+0x48 */
    int32_t player_count;        /* sp+0xC8 */
    int32_t player_map[PS2_SCN_MAX_PLAYERS]; /* sp+0x90 */
    ps2_scn_player_t player[PS2_SCN_MAX_PLAYERS];
    ps2_scn_triggers_t triggers; /* world+0x10000-0x61C8 */
    int32_t end_pos;             /* DC: memfile position before func_226BF0 */
} ps2_scn_world_t;

/* TRIBE func_00314710 -> RGE func_00332450 + func_003033E0. version_word is
 * the 4 bytes func_3322F0 read; world_players stands for world+0x50 and
 * player_slot for a2+0x270 (NULL = identity). Consumes the fd up to the
 * trigger block and closes it (func_226BF0). Returns 1 when the world and
 * trigger block were read; an invalid trigger block releases the partial world.
 * Terrain geometry is rebuilt; engine object creation, full map
 * manager construction and game setup are not supplied. */
int ps2_func_314710(ps2_scn_world_t *w, int fd, const int32_t *player_slot,
                    const char version_word[4], ps2_string_lookup_t lookup);
void ps2_scn_world_release(ps2_scn_world_t *w);

/* TRIBE player vt+0x68 and its RGE part for data up to 1.05. */
void ps2_func_2DDA20(ps2_scn_player_t *p, int fd, const int32_t *map, float version,
                     int self, int world_players);
void ps2_func_203210(ps2_scn_player_t *p, int fd, const int32_t *map, float version,
                     int self, int world_players);

#endif
