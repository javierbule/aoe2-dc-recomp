#ifndef AOE2DC_PS2_SPATIAL_H
#define AOE2DC_PS2_SPATIAL_H

#include <stddef.h>
#include "ps2_scenario.h"

struct ps2_object;
struct ps2_object_region_view;

typedef struct ps2_terrain_overlay_node {
    union {
        ps2_scn_tile_t *tile;
        void *data;
    } item;                         /* original node+00 */
    struct ps2_terrain_overlay_node *next; /* +04 */
} ps2_terrain_overlay_node_t;

typedef struct {
    int16_t alternate;              /* map+14C + terrain*1A0 */
    int32_t priority;               /* map+B4 + terrain*1A0 */
    uint8_t enabled;                /* map+8C + terrain*1A0 */
    uint8_t blend;                  /* map+B8 + terrain*1A0, row of 489B00 */
    uint8_t colors[3];              /* map+BC + terrain*1A0: minimap, by slope */
} ps2_terrain_definition_t;

enum { PS2_TERRAIN_OVERLAY_KINDS = 17 };

typedef struct {
    ps2_scn_map_t *map;
    const ps2_terrain_definition_t *definitions;
    size_t definition_count;
    void **items;                   /* native sidecars for tile+10 */
    size_t item_count;
    ps2_terrain_overlay_node_t *heads[PS2_TERRAIN_OVERLAY_KINDS]; /* map+9048 */
    ps2_terrain_overlay_node_t *tails[PS2_TERRAIN_OVERLAY_KINDS]; /* map+908C */
    ps2_terrain_overlay_node_t *free_heads[PS2_TERRAIN_OVERLAY_KINDS]; /* map+90D0 */
    size_t node_count[PS2_TERRAIN_OVERLAY_KINDS]; /* actual borrowed pool sizes */
} ps2_terrain_map_view_t;

/* Complete original list removal and terrain priority marking. Storage,
 * nodes and payloads are borrowed, stable native references; all 17 pool
 * sizes must describe their actual allocations. No allocator/map constructor
 * or renderer is installed. Opaque PS2 tile pointer words stay untouched.
 * 1D1CC0 moves the active node to its kind's free list, replacing tile with
 * the overlay payload. Empty payload is an ordinary no-op.
 * 1D00C0 resolves each terrain alternate ONCE, preserves the original
 * neighbor-overlay check that removes from the CENTER, and stops immediately
 * at the first higher-priority neighbor in row-major order.
 * 1=completed (including original out-of-map skips); -1=diagnosed error.
 * Errors preserve preceding writes; malformed/missing lists are diagnosed
 * rather than dereferencing NULL or looping forever. */
int ps2_func_1D1CC0(ps2_terrain_map_view_t *self, ps2_scn_tile_t *tile);
int ps2_func_1D00C0(ps2_terrain_map_view_t *self, int32_t x, int32_t y);
/* Original terrain eligibility query, not alternate resolution. Coordinates
 * wrap to signed16; x may cross a row while staying in the tile backing.
 * Returns raw terrain0..32, or0 for >=33 / disabled with negative alternate.
 * Does not consult overlay sidecars. Invalid native storage/physical access
 * returns-1 with a diagnostic. */
int ps2_func_1CF350(const ps2_terrain_map_view_t *self, int32_t x, int32_t y);

typedef struct ps2_obstruction_record {
    uint32_t shape;                 /* +0x00 */
    uint8_t kind, f05, active, f07;  /* +0x04..+0x07 */
    struct ps2_object *object;      /* +0x08, borrowed */
    struct ps2_obstruction_record *next; /* +0x0C */
    int32_t cell, slot, id;         /* +0x10/+0x14/+0x18 */
    uint8_t directions[4];          /* +0x1C */
    float geometry[8];              /* +0x20..+0x3C */
} ps2_obstruction_record_t;

enum { PS2_OBSTRUCTION_RECORD_CAPACITY = 20000, PS2_OBSTRUCTION_BLOCK_SLOTS = 40 };

typedef struct {
    ps2_obstruction_record_t *records; /* blocks[0] */
    ps2_obstruction_record_t *blocks[PS2_OBSTRUCTION_BLOCK_SLOTS]; /* original self+00 */
    int32_t block_sizes[PS2_OBSTRUCTION_BLOCK_SLOTS]; /* original self+08 */
    int32_t block_count;            /* +138818 */
    ps2_obstruction_record_t *free_head; /* +138820 */
    int32_t current_block, offset;  /* +138824/+138828 */
    int32_t total, available, grow_count; /* +13882C/+138830/+138834 */
} ps2_obstruction_pool_t;

/* Original 1F1ED0 setup, 1F20E0/1F21E0 bookkeeping, 1F2320 allocation and
 * 1F24A0 LIFO return. Not a manager/world constructor. The original holds
 * all 20000 records in one buffer; here they come in blocks, the first of
 * `initial` records and the rest of `grow`, allocated when needed. Records
 * never move. Past 20000 the original would clear the live ones: here it is
 * an error. Foreign pointers/count corruption fail
 * explicitly. Return each allocated record exactly once to its own pool;
 * return only overwrites next, and allocation preserves the remaining data.
 * All records/references are borrowed from the immovable owning pool.
 * create/get: NULL on diagnosed error; return: 1/-1. */
ps2_obstruction_pool_t *ps2_obstruction_pool_create(int32_t initial, int32_t grow);
ps2_obstruction_record_t *ps2_func_1F2320(ps2_obstruction_pool_t *self);
int ps2_func_1F24A0(ps2_obstruction_pool_t *self, ps2_obstruction_record_t *record);
/* Native lifetime helper, not original 1F2010/1F1FC0. Does not destroy or
 * detach payload objects: callers must discard their borrowed references.
 * NULL is accepted. */
void ps2_obstruction_pool_release(ps2_obstruction_pool_t *self);

/* DC: one of them goes up whenever obstruction bit 4000 or the terrain of a
 * map tile changes, the only things that the navigation grids are made from:
 * the first for the whole map, the others for each part of 16x16 tiles. */
extern uint32_t ps2_navigation_source_version;
enum { PS2_NAVIGATION_PARTS = 13 };
extern uint32_t ps2_navigation_part_version[PS2_NAVIGATION_PARTS][PS2_NAVIGATION_PARTS];

typedef int (*ps2_obstruction_changed_t)(void *context, int32_t x0, int32_t y0,
                                          int32_t x1, int32_t y1);

typedef struct {
    int32_t width, height;         /* manager+12B424/+12B428 */
    uint32_t *tiles;               /* native contiguous view of +12B438 rows */
    size_t tile_count;
    ps2_obstruction_changed_t changed; /* +12B5A4 */
    void *context;                 /* +12B5A8 */
} ps2_obstruction_grid_t;

/* Original obstruction word-plane updates, NOT the visibility word plane.
 * Borrowed storage/callback only, not a manager/world constructor. Bounds are
 * inclusive, neither sorted nor clipped. A nonempty rectangle must fit the
 * complete 1..200 native grid; invalid storage/bounds are diagnosed.
 * Empty-column rows ending at INT32_MAX are diagnosed instead of entering
 * the original endless wrapping row loop.
 * Both preserve each low byte and replace the upper 24 bits. The setter
 * packs category/player and special-cases full-word category==5.
 * The callback receives all four original bounds, once AFTER the writes,
 * even for an empty rectangle. NULL means a genuinely absent callback, not
 * an unported path invalidator. Its native result is >=0 on completion or
 * <0 on error; an error does not roll back preceding writes.
 * Original unused t3 object argument of 1EE5A0 is omitted.
 * 1=completed, -1=diagnosed error. */
int ps2_func_1EE5A0(const ps2_obstruction_grid_t *self,
                    int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                    int32_t category, int32_t player);
int ps2_func_1EE660(const ps2_obstruction_grid_t *self,
                    int32_t x0, int32_t y0, int32_t x1, int32_t y1);
int ps2_func_1EE700(ps2_obstruction_grid_t *self,
                    ps2_obstruction_changed_t changed, void *context);
/* Original manager terrain-class refresh: replaces each tile word's low byte
 * with table 392070[map terrain], keeping the obstruction bits above it.
 * The original reads the map from manager+12B420; the native view passes it.
 * 1=completed, -1=diagnosed mismatched/missing storage. */
int ps2_func_1ED9B0(ps2_obstruction_grid_t *self, const ps2_scn_map_t *map);
/* Original mask of the FIRST32 terrain costs using the table at392070.
 * Unordered costs are included, just like positive costs. The unused
 * manager argument is omitted. Returns0..7, or diagnosed-1 on short storage. */
int ps2_func_1EE540(const float *costs, size_t cost_count);

typedef struct {
    ps2_obstruction_record_t **records;
    int32_t count, capacity;           /* original cell stride12 */
} ps2_obstruction_cell_t;

typedef struct {
    int32_t grid_shift, tile_shift, span, first_cell;
    ps2_obstruction_cell_t *cells;     /* original level stride20 */
} ps2_obstruction_level_t;

/* The original backs every cell with a fixed 192-pointer slice; a fuller cell
 * spills over its neighbours. DC: each cell owns a list that starts at
 * CELL_CHUNK pointers and doubles, so no crowd can corrupt another cell. */
enum { PS2_OBSTRUCTION_CELL_COUNT = 1365, PS2_OBSTRUCTION_CELL_CHUNK = 8 };

typedef struct {
    ps2_obstruction_record_t *record; /* original entry+00 */
    int32_t id;                      /* original entry+04 */
    float point[2];                  /* original entry+08/+0C */
} ps2_obstruction_hit_t;

typedef struct {
    float segment[4];               /* shared original947960..94796C */
    float bounds[4];                /* gp minX,minY,maxX,maxY */
} ps2_obstruction_query_geometry_t;

typedef struct {
    ps2_obstruction_grid_t *grid;       /* borrowed, stable shape/lifetime */
    ps2_obstruction_pool_t *pool;       /* borrowed, stable lifetime */
    int32_t span, level_count, cell_count;
    int32_t lookup[32];                /* manager+12B450 */
    ps2_obstruction_level_t levels[8];  /* manager+12B4D0 */
    ps2_obstruction_cell_t *cells;      /* original headers at self+27420 */
    ps2_obstruction_record_t ***storage; /* owned per-cell lists (original self+2B41C) */
    int32_t special_count;             /* manager+12B440, f07==ED records */
    uint8_t query_enabled;             /* manager+12B584 */
    int32_t query_id_count;            /* manager+12B588 */
    const int32_t *query_ids;          /* manager+12B58C, borrowed */
    ps2_obstruction_hit_t *query_hits; /* manager+12B590, borrowed */
    int32_t *query_hit_count;         /* manager+12B594, borrowed */
    int32_t query_hit_capacity;       /* manager+12B598 */
    uint8_t query_radius_mode;         /* manager+12B59E */
    float query_radius;                /* manager+12B5A0 */
    ps2_obstruction_query_geometry_t *query_geometry; /* borrowed SHARED globals */
    float query_extent[2];             /* manager+12B42C/+430 */
    ps2_obstruction_record_t *query_boundaries[4]; /* manager+12B5B4..5C0 */
    uint8_t query_collect, query_filter_active; /* manager+12B59C/+59D */
    int32_t query_player;              /* manager+12B5B0 */
    int32_t temporary_count;           /* manager+12B43C */
    ps2_obstruction_record_t *temporary_head; /* manager+12B5AC, borrowed pool chain */
} ps2_obstruction_view_t;

/* Original query-state setters, not the collision query itself.
 * 1EE850 stores the enabled low byte but tests its FULL word before storing
 * ids/count. NULL ids or count<=0 clears all three fields. Does not read ids;
 * their backing must remain valid while a later query uses the filter.
 * No manager/class is constructed. Returns1, or diagnosed-1 on NULL self. */
int ps2_func_1EE850(ps2_obstruction_view_t *self, int32_t enabled,
                    const int32_t *ids, int32_t count);
int ps2_func_1EE8C0(ps2_obstruction_view_t *self,
                    ps2_obstruction_hit_t *hits, int32_t *count, int32_t capacity);
int ps2_func_1EE8F0(ps2_obstruction_view_t *self, int32_t mode, float radius);
/* Original detailed hit append: 0=full before reading record/point/storage,
 * 1=appended, -1=diagnosed invalid backing/count. Borrow capacity entries. */
int ps2_func_1F0290(ps2_obstruction_view_t *self,
                    ps2_obstruction_record_t *record, const float point[2]);
/* Original geometric bodies. 1F0530 returns the original orientation-1/0/1,
 * including the collinear behind/beyond rules and unordered comparisons.
 * The others return1/0 or diagnosed-1, except1EF400/1EF450 return status1/-1.
 * 1EF400 does not special-case parallel/degenerate lines; outputs may alias.
 * Managers using geometry must borrow the SAME global bank, not private copies.
 * 1F0330 collects the original record-diagonal intersection, NOT the tested
 * edge's intersection, and rectangle tests preserve all four hit appends.
 * 1EF450 borrows four reserved records. It can write its first result even
 * when logical capacity<=0; record_slots is the actual physical array size.
 * Missing native storage is diagnosed only on a path that needs it.
 * These bodies do not construct a manager or install an object class. */
int ps2_func_1EF400(float *x, float *y, float x0, float y0, float x1, float y1,
                    float x2, float y2, float x3, float y3);
int ps2_func_1EF450(ps2_obstruction_view_t *self, int32_t *count,
                    ps2_obstruction_record_t **records, int32_t capacity,
                    size_t record_slots, float x0, float y0, float x1, float y1);
int ps2_func_1F0530(float ax, float ay, float bx, float by, float cx, float cy);
int ps2_func_1F0330(ps2_obstruction_view_t *self, ps2_obstruction_record_t *record,
                    float x0, float y0, float x1, float y1);
int ps2_func_1F0620(ps2_obstruction_view_t *self, ps2_obstruction_record_t *record);
int ps2_func_1F0E00(ps2_obstruction_view_t *self, ps2_obstruction_record_t *record);
/* Boolean variants stop at the FIRST intersecting edge, unlike the
 * collect-all bodies above; detailed hits retain that short-circuit order. */
int ps2_func_1F0A10(ps2_obstruction_view_t *self, ps2_obstruction_record_t *record);
int ps2_func_1F1190(ps2_obstruction_view_t *self, ps2_obstruction_record_t *record);
/* Original cell scans and hierarchical point/segment query. Unused a2 flags
 * of the cell bodies are omitted. Results retain traversal/duplicate order.
 * record_slots describes the physical result backing, independently of the
 * original signed logical capacity. Borrowed cells and their storage remain
 * stable; live counts/records and query fields are reloaded at callback points.
 * Object vt+2C0 is required only for non-NULL payloads with player!=-2.
 * Unbound methods are diagnosed, never replaced with the RGE implementation.
 * 1EF900 returns1 on its original filled branch,0 after completing traversal,
 * -1 on a diagnosed missing dependency/backing. Earlier mutations survive.
 * No world, hierarchy constructor, placement method or orders are installed. */
int ps2_func_1F1520(ps2_obstruction_view_t *self, int32_t cell, int32_t *count,
                    ps2_obstruction_record_t **records, int32_t capacity,
                    size_t record_slots, const int32_t *allow_ids, int32_t allow_count);
int ps2_func_1EFF50(ps2_obstruction_view_t *self, int32_t cell, int32_t *count,
                    ps2_obstruction_record_t **records, int32_t capacity,
                    size_t record_slots, const int32_t *allow_ids, int32_t allow_count);
int ps2_func_1EF900(ps2_obstruction_view_t *self, uint32_t flags, int32_t *count,
                    ps2_obstruction_record_t **records, int32_t capacity,
                    size_t record_slots, int32_t player,
                    const int32_t *allow_ids, int32_t allow_count,
                    float x0, float y0, float x1, float y1);
/* Complete original first-obstruction scans/query. 1=blocked,0=clear,-1=error.
 * 1EE910 returns blocked immediately outside the manager bounds, without
 * touching reserved boundary records. No record-output bank/counter is bound
 * or filled; aliases of the installed detailed-hit counter remain observable.
 * Flags retain point/segment, detailed-hit reset and allow-list semantics.
 * Earlier query-field mutations survive errors; no class/world is installed. */
int ps2_func_1EEEA0(ps2_obstruction_view_t *self, int32_t cell,
                    const int32_t *allow_ids, int32_t allow_count);
int ps2_func_1EF180(ps2_obstruction_view_t *self, int32_t cell,
                    const int32_t *allow_ids, int32_t allow_count);
int ps2_func_1EE910(ps2_obstruction_view_t *self, uint32_t flags, int32_t player,
                    const int32_t *allow_ids, int32_t allow_count,
                    float x0, float y0, float x1, float y1);

/* Owned native cell view of the hierarchy geometry produced inside 1ED3C0.
 * NOT 1ED150/1ED3C0 constructors: no world, path manager, reserved records,
 * callback installation or class vptr is supplied. Borrow the actual grid
 * and pool; grid dimensions must be 1..200 with maximum >=4.
 * Uses the original shared, fixed 192-slot chunks, not independent growing
 * cell arrays. Larger cells can alias a subsequent chunk as in the source;
 * writes outside the whole backing are diagnosed. NULL on diagnosed error. */
ps2_obstruction_view_t *ps2_obstruction_view_create(ps2_obstruction_grid_t *grid,
                                                   ps2_obstruction_pool_t *pool);
/* Drops cell storage, not borrowed grid/pool/objects. Callers must discard
 * references to this hierarchy before releasing it. Accepts NULL. */
void ps2_obstruction_view_release(ps2_obstruction_view_t *self);
/* Complete original temporary terrain obstacles, not a manager constructor.
 * 1EE130 XORs tile bit80 BEFORE allocating a kind3 rectangle record. Its id
 * packs x in bits8..15 and y in bits0..7; only visited native tiles need backing.
 * 1EE350 preserves original float comparisons, radius expansion, SDK
 * conversion and clipped inclusive row-major traversal. Empty bounds need
 * no tile/pool storage. The tested mask is low8(flags)|80.
 * 1EE070 XORs each tile, removes its actual cell entry and returns its record
 * to the same pool. The head is cleared only after complete cleanup; the
 * signed count wraps and is not reset or inferred from the chain.
 * 1=completed,-1=diagnosed error; all preceding mutations survive errors. */
int ps2_func_1EE130(ps2_obstruction_view_t *self, int32_t x, int32_t y);
int ps2_func_1EE350(ps2_obstruction_view_t *self, int32_t flags,
                    float x0, float y0, float x1, float y1);
int ps2_func_1EE070(ps2_obstruction_view_t *self);
/* Complete original object obstruction insert/update. Master+82/+83 control
 * the original skips, grid updates and rectangle/circle records. Preserves
 * callback order, swap-last cell moves, direction-byte changes and epsilon.
 * Explicit status: 1=original completion; 0=original zero-kind/category skip
 * or unsupported kind AFTER its original record/cell mutations.
 * -1=diagnosed missing view/storage, corrupt record/cell, invalid geometry
 * or callback failure; preceding mutations are not rolled back.
 * Does not move the object or install an object/world class. */
/* Tiles that object marks in the obstruction grid: x0, y0, x1, y1. */
void ps2_obstruction_tile_bounds(const struct ps2_object *object, int32_t bounds[4]);
int ps2_func_1EDA80(ps2_obstruction_view_t *self, struct ps2_object *object);
/* Complete original removal. Unlike insertion, category zero does NOT skip,
 * and object+50 is read AFTER the grid callback. Kind1 only clears grid bits;
 * kind0 or a missing post-callback record returns0; actual removal returns1.
 * The owner is not read. Errors return-1 without rolling back earlier effects. */
int ps2_func_1EDF20(ps2_obstruction_view_t *self, struct ps2_object *object);
/* Original cell swap-last and pool return. Does NOT clear the object's
 * borrowed record pointer or record payload, nor the cell's stale last slot.
 * f07==ED decrements special_count with original signed-word wrapping.
 * NULL record is a completed no-op (1), even with NULL self.
 * Invalid membership/storage/pool returns-1, with no rollback. */
int ps2_func_1EE780(ps2_obstruction_view_t *self, ps2_obstruction_record_t *record);
/* Complete object+54 chain removal: captures next BEFORE each pool return,
 * then clears the object's head only after all removals succeed.
 * Does not touch object+50. Empty chains need no hierarchy.
 * Returns 1/-1; an error preserves the head but not earlier cell/pool changes. */
int ps2_func_1EE720(ps2_obstruction_view_t *self, struct ps2_object *object);

typedef struct {
    struct ps2_object ***blocks;       /* descriptor+0x00 */
    int32_t *block_sizes;              /* +0x08 */
    int32_t index;                     /* +0x0C */
    int32_t block_count, capacity;     /* +0x10/+0x14 */
    struct ps2_object **free_head;     /* +0x18 */
    int32_t current_block, offset;     /* +0x1C/+0x20 */
    int32_t total, available;          /* +0x24/+0x28 */
    int32_t grow_count, width;         /* +0x2C/+0x30 */
    int32_t f34, f38, f3C, f40;
} ps2_spatial_pool_t;

typedef struct {
    ps2_scn_map_t *map;                 /* borrowed, stable storage */
    struct ps2_object ***items;        /* native sidecars for tile+0x14 */
    uint8_t bucket[251];               /* original map+0x8F00 table */
    ps2_spatial_pool_t pools[4];        /* original map+0x8F24, stride 0x44 */
} ps2_map_objects_t;

/* Original spatial-pool setup 1D0430, not a map/world constructor.
 * Requires an empty, allocated 1..200 map with area >=32; smaller maps
 * produce zero-size original pool chunks and are diagnosed instead.
 * Owns sidecars/chunks, not the map or object payloads. Tile stride remains
 * 28: native pointers never go into the opaque PS2 words. Occupancy count
 * is the actual tile f0D. Only one view may manage a map at a time.
 * NULL on diagnosed error. */
ps2_map_objects_t *ps2_map_objects_create(ps2_scn_map_t *map);
/* Native lifetime wrapper: drops references and clears tile counts, then
 * releases the original pools (1D06A0); never destroys payload objects.
 * The borrowed map/tiles must still be live and unchanged in shape. */
void ps2_map_objects_release(ps2_map_objects_t *self);

/* Original bucket allocation and LIFO release. Buffer width is determined
 * by bucket (0..3), not its current occupancy. Return each buffer exactly
 * once to its own bucket. Contents, except the free link, are preserved.
 * NULL/-1 on diagnosed invalid input or allocation failure. */
struct ps2_object **ps2_func_1D0DC0(ps2_map_objects_t *self, int32_t bucket);
int ps2_func_1D0EC0(ps2_map_objects_t *self, int32_t bucket, struct ps2_object **buffer);

/* Actual tile array append/removal, including duplicates/NULL payloads,
 * first-match swap-last removal and original grow/shrink bucket changes.
 * Append: 1=appended, 0=original 250-object cap, -1=diagnosed error.
 * Remove: 1=removed, 0=ordinary miss, -1=diagnosed error.
 * Removing the last object preserves the stale sidecar buffer pointer;
 * it must not be dereferenced with f0D==0, matching the original slot.
 * Errors may follow partial mutations, with no rollback. */
int ps2_func_1D0CB0(ps2_map_objects_t *self, int32_t x, int32_t y, struct ps2_object *object);
int ps2_func_1D0B40(ps2_map_objects_t *self, int32_t x, int32_t y, struct ps2_object *object);

struct ps2_object_destruction_view;
/* Original indexed deletion, NOT pointer removal 1D0B40. Captures the tile's
 * count/bucket/buffer, sets f0F while invoking actual vt+08(object,1), then
 * clears f0F and performs swap-last/pool return/shrink using the saved count.
 * The borrowed destruction view supplies actual destructor services; no
 * payload is recycled or dispatched through vt+14. NULL payloads are valid.
 * Returns 1=deleted, 0=empty/out-of-range index, -1=diagnosed error (including
 * negative indices on occupied tiles, unsafe in the original). Earlier
 * mutations survive errors, including f0F==1 if the destructor fails.
 * A freed last buffer remains as the stale sidecar when count becomes zero. */
int ps2_func_1D09C0(ps2_map_objects_t *self, int32_t x, int32_t y, int32_t index,
                    const struct ps2_object_destruction_view *destruction);

/* Original first match by signed master class, in actual tile-array order.
 * The class argument is compared as a full word. Does not filter owner,
 * object state or duplicates, and does not dereference an empty tile's
 * stale buffer. No mutations except result. Returns 1=found, 0=absent,
 * -1=diagnosed invalid view/storage/payload, with result cleared. */
int ps2_func_1D1100(const ps2_map_objects_t *self, int32_t x, int32_t y,
                    int32_t unit_class, struct ps2_object **result);

/* Complete original tile search by signed master+08 id versus full-word id.
 * A nonzero full-word filter_state checks the low byte of state. Exactly
 * -1 in either target coordinate returns the first matching object;
 * otherwise selects nearest squared float32 distance, preserving first
 * ties and original unordered comparisons. Coordinates <=-1 suppress only
 * the regional filter; NaN does not. A non-NULL reference uses its real
 * 269E50/cache/generator through regions before reading the tile count,
 * then compares candidate regions through that SAME reference object.
 * Empty tiles can therefore still mutate its cache/f60.
 * Returns 1=found, 0=absent, -1=diagnosed error with result cleared.
 * Earlier cache mutations survive errors. No world/class is installed. */
int ps2_func_1D0F00(const ps2_map_objects_t *self, int32_t x, int32_t y,
                    int32_t master_id, int32_t filter_state, uint32_t state,
                    struct ps2_object *reference, const struct ps2_object_region_view *regions,
                    float target_x, float target_y, struct ps2_object **result);

/* Complete original regional-cache cost comparison. The native boundary
 * takes the actual stored array/count (original region+ECF0/+ECF4) directly.
 * Matching means equal full-word counts and equal <=0 classification for
 * every cost, NOT equal float values. NaN belongs to the >0/unordered group.
 * Equal nonpositive counts match without accessing arrays, as originally.
 * Returns 1=compatible (original self pointer), 0=different, -1=diagnosed
 * missing positive-length storage. Neither array is modified. */
int ps2_func_334F00(const float *stored, int32_t stored_count,
                    const float *query, int32_t query_count);

typedef struct ps2_spatial_work_chunk {
    uint8_t *data;
    struct ps2_spatial_work_chunk *next;
} ps2_spatial_work_chunk_t;

typedef struct {
    ps2_spatial_work_chunk_t *chunks; /* +00 */
    uint32_t element_size, chunk_count; /* +04/+08 */
    uint32_t available, capacity;     /* +0C/+10 */
    void **items;                    /* +14 */
    uint8_t clear;                   /* +18 */
} ps2_spatial_work_pool_t;

/* Original generic record-pool services used by regional generation.
 * Configure writes ONLY size/count/low-byte clear; fresh descriptors must
 * first be zeroed, as in 334220. It is not a constructor/reset.
 * Allocation grows linked chunks, preserves the original 4x payload
 * allocation and pointer-stack capacity rule, and pops in reverse order.
 * clear!=0 zeros only the returned element; other bytes remain untouched.
 * Return pushes a member onto the original LIFO, including duplicates.
 * NULL/foreign members, overflow and full pointer stacks are diagnosed,
 * not "fixed" by growing the stack beyond the original rule.
 * Destroy preserves descriptor fields, as originally. Positive signed
 * low-half mode also frees the descriptor; use only with owned heap storage.
 * It invalidates every borrowed record. Never destroy/reuse it twice.
 * Status: 1=completed, -1=diagnosed error; allocate=NULL on error. */
int ps2_func_1D81C0(ps2_spatial_work_pool_t *self,
                    uint32_t element_size, uint32_t chunk_count, uint32_t clear);
void *ps2_func_1D81E0(ps2_spatial_work_pool_t *self);
int ps2_func_1D8340(ps2_spatial_work_pool_t *self, void *record);
int ps2_func_1D8160(ps2_spatial_work_pool_t *self, uint32_t mode);

typedef struct ps2_region_work_node {
    int32_t x, y;
    struct ps2_region_work_node *next; /* original stride12, native pointer */
} ps2_region_work_node_t;

/* Complete original regional FIFO; pass its actual pool (region+ED08).
 * Append does NOT clear next itself: it relies on the pool's clear flag.
 * Empty pop returns0 without reading pool/tail/coordinate outputs.
 * Pop writes x/y, advances head, returns its node to the pool, then clears
 * tail if empty. Earlier mutations survive a diagnosed pool error.
 * Append=1/-1; pop=1/0/-1. Head/tail and records must remain live. */
int ps2_func_333F40(ps2_spatial_work_pool_t *pool,
                    ps2_region_work_node_t **head, ps2_region_work_node_t **tail,
                    int32_t x, int32_t y);
int ps2_func_333EC0(ps2_spatial_work_pool_t *pool,
                    ps2_region_work_node_t **head, ps2_region_work_node_t **tail,
                    int32_t *x, int32_t *y);

typedef struct {
    const ps2_scn_map_t *map;          /* borrowed region+ECF8 */
    uint8_t *tiles;                   /* +ECE8/+ECEC, rows use map width */
    size_t tile_count;
    const float *costs;               /* +ECF0 */
    int32_t cost_count;               /* +ECF4 */
    uint8_t *flags;                   /* borrowed 255 bytes at +EBE4 */
    int32_t region_count;             /* +ECFC */
    ps2_spatial_work_pool_t *pool;    /* +ED08 */
} ps2_region_tiles_t;

/* Original regional flood and label generation, not 334220 or a cache/world
 * constructor. All map/label/cost/pool storage is borrowed and immovable.
 * Maps are 1..200 per axis. The pool must clear complete native queue nodes.
 * Flood visits left/up/right/down with <=0 versus positive/unordered costs;
 * it does NOT label its starting tile. Both arguments use their low byte;
 * label255 is reserved for unvisited cells and is diagnosed.
 * Generation resets flags, keeps the original CROSSED width/height scan,
 * wraps ids at255, and writes region_count only after completion. Native
 * row/backing overreads are diagnosed rather than sorting map dimensions.
 * Returns1/-1. Earlier label/flag/pool mutations survive errors. On error
 * discard the generation and destroy its pool, which still owns all nodes.
 * These functions do not build adjacency matrices or publish a cache. */
int ps2_func_334B30(ps2_region_tiles_t *self, int32_t x, int32_t y,
                    uint32_t classification, uint32_t label);
int ps2_func_334520(ps2_region_tiles_t *self);

typedef struct {
    const int32_t *count;             /* borrowed actual region+ECFC */
    uint8_t *adjacent;                /* +ED00 */
    size_t adjacent_size;
    uint8_t *bridges;                 /* +ED04 */
    size_t bridges_size;
} ps2_region_graph_t;

/* Original matrix query and first common-adjacent-region assignment.
 * Borrow actual count/storage, not a separately recomputed graph. Both
 * ids use their low byte; id==count is accepted, as in the original.
 * Matrix indexing preserves word wrapping. Backings may overlap: no
 * independent 96x96 copies or automatic symmetric bridge are introduced.
 * Query returns byte0..255 or-1; bridge assignment returns1/-1, including
 * original outside/no-common no-ops. Missing/short accessed storage fails
 * explicitly. Neither routine generates matrices or creates a cache. */
int ps2_func_334710(const ps2_region_graph_t *self, uint32_t first, uint32_t second);
int ps2_func_334A30(ps2_region_graph_t *self, uint32_t first, uint32_t second);
/* Original directed adjacency mark, with the original WIDTH bound on BOTH
 * x and y. graph.count must borrow the actual region count of tiles.
 * The neighbor label is not filtered against count. Ordinary outside/id
 * skips return1 without accessing matrix/labels; native overreads return-1.
 * Label storage and matrices may alias. No symmetric mark is added. */
int ps2_func_334990(const ps2_region_tiles_t *tiles, const ps2_region_graph_t *graph,
                    uint32_t region, int32_t x, int32_t y);

enum {
    PS2_REGION_MATRIX_BYTES = 0x2400,
    PS2_REGION_GRAPH_BYTES = 0xECE8 - 0xA3E4
};

/* Original matrix generation: two exact9216-byte clears, all9 neighbors
 * in original order, then directed bridge searches. Storage MUST be the
 * shared original matrix/flags span, with tiles.flags at storage+18432
 * and graph.count borrowing tiles.region_count. It must remain immovable.
 * The native span stops at original ECE8: reads/writes into PS2 pointer
 * metadata are diagnosed, never represented by invented independent arrays.
 * Earlier shared writes/pointer assignments survive errors. Returns1/-1.
 * This is not the region constructor, cache, or world installation. */
int ps2_func_334770(ps2_region_tiles_t *tiles, ps2_region_graph_t *graph,
                    uint8_t *storage, size_t storage_size);

typedef struct {
    ps2_region_tiles_t tiles;
    ps2_region_graph_t graph;
    uint32_t counts[255];
    uint8_t labels[40000];
    float costs[32];
    uint8_t graph_storage[PS2_REGION_GRAPH_BYTES];
} ps2_region_state_t;

/* Owned, immovable native bridge for a cleared334430 slot followed by the
 * complete334220 generation chain. Borrows only the stable map; copies
 * 1..32 actual cost words. Uses the original clearing pool/chunk256 and
 * releases that temporary pool after flood/matrix generation.
 * The original16-slot global cache is NOT supplied by this helper.
 * NULL on diagnosed invalid native input, OOM or generation failure;
 * no partially generated record is published. Release accepts NULL. */
ps2_region_state_t *ps2_region_state_create(const ps2_scn_map_t *map,
                                            const float *costs, int32_t cost_count);
void ps2_region_state_release(ps2_region_state_t *self);

#ifdef _arch_dreamcast
enum { PS2_REGION_CACHE_SLOTS = 4 };
#else
enum { PS2_REGION_CACHE_SLOTS = 16 };
#endif

typedef struct {
    ps2_region_state_t slots[PS2_REGION_CACHE_SLOTS];
} ps2_region_bank_t;

typedef struct {
    ps2_region_state_t **items;       /* +00, NULL or actual pointer table */
    int32_t count;                   /* +04 */
    const ps2_scn_map_t *map;         /* +08, borrowed */
    ps2_region_state_t *slots[PS2_REGION_CACHE_SLOTS]; /* +0C */
    ps2_region_bank_t *bank;          /* native view of shared F999A0 records */
} ps2_region_cache_t;

/* Native lifetime for the original shared16-record bank. All caches of
 * the same original runtime MUST borrow the same immovable bank. A miss
 * in a second cache overwrites its corresponding shared record, exactly
 * as originally; cached references are not independent owned copies.
 * Release only after discarding all cache/record references. */
ps2_region_bank_t *ps2_region_bank_create(void);
void ps2_region_bank_release(ps2_region_bank_t *self);

/* Complete original cost-compatible lookup/create, full-word indexed
 * lookup and clearing. Fresh cache descriptors are zeroed, then borrow
 * actual map/bank. Misses clear/generate the actual fixed bank slot;
 * native errors never publish a partial new slot or change index.
 * Cache clear invalidates shared records, including other caches' refs;
 * it preserves map/bank and does nothing with absent/nonpositive tables.
 * 3357B0 writes the original low-half index; index must remain live and
 * must not alias cache/bank metadata. Capacity16 exhaustion is diagnosed.
 * Pointer APIs return NULL for diagnosed errors (and335920 ordinary miss);
 * clear returns1/-1. No world/class/cache success substitute is installed. */
ps2_region_state_t *ps2_func_3357B0(ps2_region_cache_t *self,
                                    const float *costs, int32_t cost_count, int16_t *index);
ps2_region_state_t *ps2_func_335920(const ps2_region_cache_t *self, int32_t index);
int ps2_func_335960(ps2_region_cache_t *self);
/* Original raw regional row lookup. Full-word x may cross a row boundary
 * within the borrowed label backing, including negative x on later rows.
 * Unresolved rows or reads outside that backing return-1 with diagnostics;
 * successful reads return the actual byte, without filtering region ids. */
int ps2_func_334FC0(const ps2_region_tiles_t *self, int32_t x, int32_t y);

#endif
