#ifndef AOE2DC_PS2_PATH_H
#define AOE2DC_PS2_PATH_H

#include <stddef.h>
#include <stdint.h>
#include "ps2_spatial.h"

struct ps2_object_master;
struct ps2_object_registry;
struct ps2_object_region_view;

typedef struct ps2_path_search_node {
    uint8_t *cell;                    /* +00, borrowed two-byte hierarchy cell */
    int32_t x, y, level;              /* +04/+08/+0C */
    int32_t start_x, start_y;         /* +10/+14, integer coordinates, not pointers */
    float total, cost;               /* +18/+1C */
    struct ps2_path_search_node *next; /* +20, open/closed/free-list link */
    struct ps2_path_search_node *parent; /* +24, route predecessor */
    uint8_t direction, f29, f2A, f2B; /* +28; constructor preserves the three tail bytes */
} ps2_path_search_node_t;

typedef struct {
    uint8_t *const *columns;         /* original grid[level][x], cells stride2 */
    size_t column_count, row_count; /* borrowed physical backing */
} ps2_path_grid_level_t;

typedef struct {
    const float *costs;              /* original path grid+9C */
    int32_t cost_count;              /* +A0 */
    ps2_path_grid_level_t levels[4]; /* actual grid+00, not obstruction-manager levels */
    int32_t width, height;           /* +E4/+E8 */
    int32_t last_x, last_y;          /* +EC/+F0; stored, NOT recomputed from dimensions */
    int32_t bounds[4];               /* +F4/+F8/+FC/+100, x0/y0/x1/y1 */
    int32_t center[2];               /* +104/+108 */
    ps2_path_search_node_t *free_nodes; /* +80, original recycled search-node list */
    ps2_path_search_node_t *open_nodes, *closed_nodes; /* +28/+54, sentinel+20 links */
    ps2_path_search_node_t *best_node; /* +8C */
    float best_distance;             /* +90 */
    int32_t target[2];               /* +114/+118, mutable polyline projection target */
    int32_t initialization_last[2];  /* +D0/+E0, independent allocated level3 last indices */
    const ps2_scn_map_t *source_map; /* +98 tile rows, borrowing the actual map */
    size_t cost_storage_count;       /* native physical +9C backing, NOT logical +A0 */
} ps2_path_grid_view_t;

typedef struct {
    ps2_path_grid_view_t *const *items; /* path cache+00, borrowed */
    int32_t count;                     /* +04 */
    const struct ps2_object_region_view *terrain; /* actual world+08 costs */
    size_t item_count;                 /* native physical pointer-table size */
    /* DC: builds the grid of a world cost bank on its first lookup. Returns
     * 1 = built, 0 = costs are not a world bank, -1 = diagnosed. May be NULL. */
    int (*build)(void *context, const float *costs, int32_t cost_count,
                 ps2_path_grid_view_t **out);
    void *build_context;
} ps2_path_cache_view_t;

typedef struct ps2_path_cache_owned ps2_path_cache_owned_t;
/* Owns one hierarchy per distinct terrain-cost profile, built from the
 * current obstruction words when 1D7BF0 first asks for it (13 profiles need
 * 1.4 MB on a 200x200 map, but a game uses only a few). The map, costs and
 * obstruction words remain borrowed and must outlive the cache. NULL on error. */
ps2_path_cache_owned_t *ps2_path_cache_create(
    const ps2_scn_map_t *map, ps2_obstruction_grid_t *obstructions,
    const struct ps2_object_region_view *terrain);
const ps2_path_cache_view_t *ps2_path_cache_view(const ps2_path_cache_owned_t *cache);
/* Callback for the obstruction grid's changed hook (1EE700). */
int ps2_path_cache_changed(void *context, int32_t x0, int32_t y0,
                           int32_t x1, int32_t y1);
void ps2_path_cache_release(ps2_path_cache_owned_t *cache);

/* Complete original path-cost comparison/selection, not a grid constructor.
 * 1D20D0 accepts DIFFERENT full-word counts without reading arrays.
 * Equal counts compare float VALUES, unlike regional334F00's passability
 * classification. NaN never equals itself; nonpositive counts need no arrays.
 * Returns1/0 or diagnosed-1; do not repair the original count-mismatch rule.
 * Selectors retain the first matching borrowed record. NULL queries or
 * nonpositive query counts miss without reading cache storage; NULL masters
 * miss without reading the cache/world.1D7BB0 uses signed master+58.
 * Out is cleared on miss/error. Returns1=found,0=miss,-1=diagnosed error.
 * Only visited slots require backing, preserving an early successful match.
 * No path search, world or game class is installed. */
int ps2_func_1D20D0(const float *stored, int32_t stored_count,
                    const float *query, int32_t query_count);
int ps2_func_1D7BF0(const ps2_path_cache_view_t *self,
                    const float *costs, int32_t cost_count, ps2_path_grid_view_t **out);
int ps2_func_1D7BB0(const ps2_path_cache_view_t *self,
                    const struct ps2_object_master *master, ps2_path_grid_view_t **out);

/* Original boundary initialization, not terrain/leaf/split construction.
 * 1D21B0 uses level low8, clears byte1 then byte0 before descending in
 * TL/TR/BL/BR order, and records fully-outside children in bits1/2/4/8.
 * Level0 compares only x<width/y<height after the borrowed-cell lookup.
 * Its return1 means low nibble F,0 means otherwise,-1 diagnosed error.
 * 1D2140 visits independent allocated level3 last indices descending,
 * rereading the row last index for each column; native status1/-1 is
 * distinct from its original void return. Errors preserve earlier clears. */
int ps2_func_1D21B0(ps2_path_grid_view_t *self, int32_t level, int32_t x, int32_t y);
int ps2_func_1D2140(ps2_path_grid_view_t *self);

/* Complete original direction/leaf/split reconstruction. Actual map tiles
 * and GP-world+12B438 obstruction words are borrowed, not a replacement
 * world. Only visited terrain costs/word slots need backing; nonpositive
 * costs skip world access, while unordered costs remain eligible.
 * 1D29F0 clears only byte0, visits left/up/right/down using stored last
 * indices, and tests word bit4000. 1D2460 uses level low8, clears leaf
 * byte1 high bits BEFORE bounds checks, preserves skipped-cell byte0,
 * propagates child directions and retains the original three-link split
 * rule. Split parents promote unsplit children with addition of bit20.
 * Byte outputs may alias; byte1 is reread after the byte0 output store.
 * 1D2320 sorts/expands by one tile with wrap, stores clipped bounds and
 * walks level3 cells ascending. All three originals are void: native
 * 1/-1 is operational status. Errors retain all preceding mutations. */
int ps2_func_1D29F0(ps2_path_grid_view_t *self, const ps2_obstruction_grid_t *world,
                    int32_t x, int32_t y, uint8_t *byte0);
int ps2_func_1D2460(ps2_path_grid_view_t *self, const ps2_obstruction_grid_t *world,
                    int32_t level, int32_t x, int32_t y, uint8_t *byte0, uint8_t *byte1);
int ps2_func_1D2320(ps2_path_grid_view_t *self, const ps2_obstruction_grid_t *world,
                    int32_t x0, int32_t y0, int32_t x1, int32_t y1);

/* Original hierarchy query marking, not graph construction/path search.
 * Grids/columns and shared bounds remain borrowed and immovable.
 * 1D3310 sorts/clips an inclusive rectangle using stored last_x/last_y,
 * writes bounds, then1D3440 toggles byte0 bit20 at byte1-bit20 leaf cells.
 * Rectangle traversal is TL/TR/BR/BL, radius traversal TL/TR/BL/BR.
 * 1D3C70 stores radius bounds/center, toggles byte1 bit10 by the actual
 * 1D40E0 geometric test, then falls back to the coarsest center leaf if
 * NO bits changed, even when geometry was eligible but already marked.
 * The original three outer/rectangle bodies are void: native1/-1 is
 * operational status, not an original v0 value. Partial writes survive errors. */
int ps2_func_1D3310(ps2_path_grid_view_t *self, int32_t x0, int32_t y0,
                    int32_t x1, int32_t y1, int32_t enable);
int ps2_func_1D3440(ps2_path_grid_view_t *self, int32_t level,
                    int32_t x, int32_t y, int32_t enable);
int ps2_func_1D3C70(ps2_path_grid_view_t *self, int32_t enable,
                    float x, float y, float extent, float radius);
/* Returns actual count of changed radius bits,0 for a miss, diagnosed-1.
 * Unlike1D3440, bounds are tested before accessing a hierarchy cell. */
int32_t ps2_func_1D3EB0(ps2_path_grid_view_t *self, int32_t level,
                        int32_t x, int32_t y, float center_x, float center_y,
                        float extent, float radius, int32_t enable);
/* Root-tile circle/footprint test: nonzero byte0, adjusted half-tile center/
 * radius, sqrt of squared margins and inclusive comparison. Not the squared
 * distance shortcut in the reference host fallback. Level uses MIPS low5
 * shift bits; bounds misses do not access column storage. 1/0 or diagnosed-1. */
int ps2_func_1D40E0(const ps2_path_grid_view_t *self, int32_t level,
                    int32_t x, int32_t y, float center_x, float center_y,
                    float extent, float radius);

/* Complete original insertion. head is the original sentinel's+20 link,
 * not a replacement sentinel. Nonzero flag pushes at front; zero sorts by
 * ordered total<new_total, inserting before equal/NaN scores. Tail insertion
 * deliberately preserves node->next. Input traversal must be acyclic.
 * NULL node needs no head. Original is void; native1/-1 is operational. */
int ps2_func_1D42A0(ps2_path_search_node_t **head,
                    ps2_path_search_node_t *node, int32_t flag);
/* Pops the real grid free list, or mallocs a standalone search node.
 * out must be independent of grid/node fields. Once detached/allocated,
 * out retains the node even on a later backing error: recover/recycle that
 * node, rather than losing ownership. Early fields and free-head changes
 * survive errors; cell/start/next writes occur after the column lookup.
 * Only direction's low byte is stored; tail bytes are never initialized.
 * 1=constructed, -1=diagnosed error; original pointer return is in out. */
int ps2_func_1D4330(ps2_path_grid_view_t *self, int32_t x, int32_t y, int32_t level,
                    float cost, float estimate, ps2_path_search_node_t *parent,
                    int32_t direction, int32_t start_x, int32_t start_y,
                    ps2_path_search_node_t **out);
/* Child eligibility/cost. Uses nonzero byte0 and rejects byte1 low nibbleF.
 * Cost is wrapped max(target_x-child_x,0)+max(target_y-child_y,0), NOT
 * absolute Manhattan distance. Original negative blocked/wrapped results
 * remain distinguishable from native errors through the out parameter.
 * 1=completed with original result in out; -1=diagnosed backing/output error. */
int ps2_func_1D4E00(const ps2_path_grid_view_t *self, int32_t target_x, int32_t target_y,
                    int32_t level, int32_t child_x, int32_t child_y, int32_t *out);
/* Complete hierarchical target descent: visits TL/BL/TR/BR, chooses the
 * first nonnegative cost strictly below99999, and otherwise still descends
 * through the top-left child. No invented path-failure return or clamping.
 * Original is void; native1/-1 is operational. Level0 writes x then reads y;
 * nonzero levels cache both coordinates. Outputs may alias each other/node
 * coordinates. Nonpositive levels need no grid; partial writes survive errors. */
int ps2_func_1D4C20(const ps2_path_grid_view_t *self, const ps2_path_search_node_t *node,
                    int32_t *out_x, int32_t *out_y, int32_t target_x, int32_t target_y);

/* Complete original portal selectors, not graph search.
 * Both return0 without grid/outputs when the predecessor is NULL, otherwise
 * 1=completed or diagnosed-1.1D4440 projects the previous/target line using
 * wrapped integer products and signed division, then chooses the closest
 * byte0 direction bit. Missing hits leave the variable coordinate at-1.
 * Only its horizontal branch clamps upper bounds to stored limits.
 * 1D48B0 starts at a finer-node midpoint and keeps it when no bit matches;
 * its reverse vertical scan deliberately uses initial y as the column.
 * Forward hits win ties.1D48B0 clamps both final coordinates only above
 * stored limits. Outputs may alias each other/node coordinates/limits;
 * writes and subsequent rereads retain their original order on errors. */
int ps2_func_1D4440(const ps2_path_grid_view_t *self, const ps2_path_search_node_t *node,
                    int32_t *out_x, int32_t *out_y, int32_t previous_x, int32_t previous_y,
                    int32_t target_x, int32_t target_y);
int ps2_func_1D48B0(const ps2_path_grid_view_t *self, const ps2_path_search_node_t *node,
                    int32_t *out_x, int32_t *out_y);

/* Complete original graph expansion/search, not the grid builder or route
 * polyline wrapper.1D3880 checks reciprocal direction bits, descends split
 * edge children or ascends to a leaf, and queues duplicates until closed.
 * Leaf costs use wrapped integer squares, conversion to float and sqrt;
 * a permitted perpendicular turn uses grandparent cost*1.1/start position
 * without changing the actual parent link. Created leaf f29 is the turn flag.
 * 1D35C0 queues the start, preserves early-goal state, processes left/right/
 * up/down in that order and leaves actual open/closed/best/free state live.
 * 1=found with out,0=not found,-1=diagnosed partial error. Out is independent
 * of grid/node fields; a constructor error may publish a detached node there
 * for recovery. Other created nodes remain owned by the real grid lists.
 * Hierarchy/free/open/closed storage must be valid, immovable and disjoint;
 * recursive descent/ascent and input list traversal must terminate. */
int ps2_func_1D3880(ps2_path_grid_view_t *self, int32_t level, int32_t x, int32_t y,
                    float cost, ps2_path_search_node_t *parent, int32_t direction,
                    ps2_path_search_node_t **out);
int ps2_func_1D35C0(ps2_path_grid_view_t *self, int32_t level, int32_t x, int32_t y,
                    int32_t start_x, int32_t start_y, ps2_path_search_node_t **out);

typedef struct ps2_path_node {
    struct ps2_path_node *next, *prev; /* +00/+04, borrowed world-list links */
    int32_t f08;
    float (*vectors)[3];              /* +0C, owned array, original stride12 */
    float f10;
    int32_t f14;
    uint32_t f18;
    void *f1C;                        /* owned allocation, released by100630 */
    uint8_t f20, f21, f22, f23;
} ps2_path_node_t;

typedef struct ps2_path_chain {
    int32_t id;                       /* +00, pool slot retained on release */
    struct ps2_path_chain *child;     /* +04 */
    ps2_path_node_t *node;            /* +08, counted reference */
    int32_t f0C, f10;
    float f14;
    int32_t f18, f1C, f20;           /* f1C is a raw float countdown word */
    uint8_t f24, f25, f26, f27;
} ps2_path_chain_t;

typedef struct {
    float vectors[2][3];
} ps2_path_pair_t;

enum { PS2_PATH_PAIR_COUNT = 768, PS2_PATH_CHAIN_COUNT = 960, PS2_PATH_NODE_COUNT = 960 };

typedef struct {
    ps2_path_pair_t pairs[PS2_PATH_PAIR_COUNT];    /* A81870, original stride24 */
    uint8_t pair_used[PS2_PATH_PAIR_COUNT / 8];    /* A86070 */
    ps2_path_chain_t chains[PS2_PATH_CHAIN_COUNT]; /* A860E0, original stride40 */
    uint8_t chain_used[PS2_PATH_CHAIN_COUNT / 8];  /* A8F6E0 */
    ps2_path_node_t nodes[PS2_PATH_NODE_COUNT];    /* A8F770, original stride36 */
    uint8_t node_used[PS2_PATH_NODE_COUNT / 8];    /* A97E70 */
    int32_t f32B4;                               /* gp-750C */
} ps2_path_pools_t;

typedef struct ps2_path_world_view {
    ps2_path_pools_t *pools;          /* actual global storage, borrowed */
    ps2_path_node_t *root;           /* world+9D54 list sentinel, borrowed */
    int32_t count, next_id;          /* world+9D78/+9D7C */
    int32_t timestamp;               /* world+18 */
    uint8_t f31;                    /* actual game world's release gate */
    float step;                     /* actual world+AC, borrowed time step */
} ps2_path_world_view_t;

typedef struct {
    int32_t count, capacity;         /* original+8C/+90 */
    int32_t *ids;                    /* original+94, borrowed */
    size_t storage_count;
    int32_t *initial_storage;        /* original embedded+CC, borrowed */
    size_t initial_storage_count;
    uint8_t enabled;                 /* original+88 */
} ps2_path_ignored_ids_view_t;

/* Complete1E6CB0 exclusion setup on actual borrowed registry and obstruction
 * storage. NULL IDs or nonpositive count force enabled0; otherwise it
 * publishes enabled's low byte but gates on the full word. Clears count
 * before the first append.
 * The input IDs are read twice, so they may alias the borrowed output.
 * Native1=completed,-1=diagnosed partial failure; no world is constructed. */
int ps2_func_1E6CB0(ps2_path_ignored_ids_view_t *self,
                    const struct ps2_object_registry *registry,
                    const ps2_obstruction_grid_t *obstructions,
                    int32_t enabled, const int32_t *ids, int32_t count, uint32_t mask);

/* Complete append1E6EC0. Equal count/capacity adds64 with word wrap.
 * Only a resulting capacity64 clears the first64 embedded words and
 * selects that storage. Later capacity growth does NOT allocate or resize.
 * The byte offset count*4 wraps before indexing. Physical storage remains
 * independent; a late error preserves capacity/
 * initialization mutations. ID storage may alias count/capacity; count is
 * reread after the ID store. Initial storage must be separate from this view.
 * Original void; native1=completed,-1=diagnosed partial failure. */
int ps2_func_1E6EC0(ps2_path_ignored_ids_view_t *self, int32_t id);

typedef struct {
    ps2_obstruction_view_t *obstructions; /* original+00, borrowed actual manager */
    int32_t count, capacity;              /* original+98/+9C */
    ps2_obstruction_record_t **records;   /* original+A0, borrowed query workspace */
    size_t record_slots;
    ps2_obstruction_record_t **initial_records; /* original embedded+5CC, borrowed */
    size_t initial_record_slots;
    float bounds[4];                      /* original+BC/+C0/+C4/+C8 */
} ps2_path_collision_query_view_t;

/* Complete1E6FC0 lazy query workspace publication. Only a request256
 * clears/selects256 embedded slots. Other growing requests publish the
 * caller's incoming v0 unchanged: this original body does NOT allocate.
 * Native callers explicitly supply that borrowed pointer/backing; neither
 * is inspected when capacity does not grow. Original v0 is a pointer result;
 * native1/-1 reports completion/failure. Initial storage must not alias self. */
int ps2_func_1E6FC0(ps2_path_collision_query_view_t *self, int32_t capacity,
                    ps2_obstruction_record_t **incoming_v0, size_t incoming_slots);

typedef struct {
    float bounds[4];
    int32_t id;
} ps2_path_polygon_record_t;

typedef struct {
    int32_t instances;          /* original gp-753C */
    float (*scratch)[2];        /* original gp-7538 */
    int32_t capacity;           /* original gp-7534 */
    size_t scratch_count;
    uint8_t owned;
} ps2_path_polygon_shared_view_t;

typedef struct {
    int32_t count;              /* original+00, number of polygon edges */
    float (*points)[2];         /* original+04, borrowed/owned ring vertices */
    size_t point_count;
    int32_t *edge_ids;          /* original+0C, borrowed/owned edge metadata */
    size_t edge_count;
    int32_t capacity;           /* original+08, independent logical capacity */
    uint8_t points_owned, edges_owned;
    float bounds[4];           /* original+10/+14/+18/+1C */
    int32_t record_count;       /* original+20, associated obstruction records */
    int32_t record_capacity;    /* original+24 */
    ps2_path_polygon_record_t *records; /* original+28 */
    size_t record_slots;
    uint8_t records_owned;
} ps2_path_polygon_view_t;

typedef struct {
    int32_t count, capacity;     /* original controller+04/+08 */
    ps2_path_polygon_view_t **polygons; /* original+0C, borrowed active/tail slots */
    size_t polygon_slots;
    ps2_path_polygon_view_t **initial_polygons; /* original embedded+1CC */
    size_t initial_polygon_slots;
    ps2_path_polygon_view_t *pool; /* actual global9397F0, original stride44 */
    size_t pool_count;
    ps2_path_polygon_shared_view_t *shared;
} ps2_path_polygon_bank_view_t;

/* Complete reserve/factory/rectangle builder. Reserve grows on equality,
 * choosing max(request, wrapped capacity+256). Only a resulting256 clears
 * and selects embedded storage; other growth publishes incoming_v0, without
 * allocating. Factory's incoming v0 is its count, NOT a table address:
 * growing beyond the embedded bank publishes NULL/zero native backing and
 * diagnoses the original unmapped word after publishing the output index.
 * Factory reuses non-NULL tail slots, otherwise clears/constructs pool[index].
 * Index may alias count/capacity and is reread before the pointer result.
 * Pool views must be fresh when selected for construction. Table, pool and
 * shared backing must remain live and separate from the native bank view.
 * Builder preserves asymmetric overlap, repeated rescan and swap-to-tail;
 * removed polygons are retained, not destroyed. Bounds may alias retained
 * polygon storage, but not storage freed by a merge.
 * Native1/-1=completed/diagnosed partial failure; result outputs are written
 * only at the original return, except factory's earlier index publication. */
int ps2_func_1E6F50(ps2_path_polygon_bank_view_t *self, int32_t request,
                    ps2_path_polygon_view_t **incoming_v0, size_t incoming_slots);
int ps2_func_1E8200(ps2_path_polygon_bank_view_t *self, int32_t *index,
                    ps2_path_polygon_view_t **out);
int ps2_func_1E7EC0(ps2_path_polygon_bank_view_t *self,
                    const float lower[2], const float upper[2], int32_t *out);

typedef struct {
    ps2_path_polygon_bank_view_t *bank; /* actual controller+04/+08/+0C */
    const ps2_obstruction_grid_t *grid; /* actual controller+00 word plane */
    ps2_map_objects_t *map_objects;    /* actual game+404 -> world+3C map/sidecars */
    const ps2_path_ignored_ids_view_t *ignored;
    int32_t bounds[4];                 /* controller+A4/+A8/+AC/+B0 */
} ps2_path_polygon_input_view_t;

/* Complete object/tile polygon ingestion and category6 perimeter scan.
 * Object height, vt2C0/270, ignored IDs and explicit whitelist retain their
 * original precedence. Hint skips a rectangle build only for objects whose
 * two footprint extents are <=0.5; tile-word ingestion uses the hint directly.
 * Records deduplicate through1E46E0.1E7910 also ingests the resolved terrain
 * anchor when outside the supplied inclusive rectangle.
 * The original map/sidecars, ignored IDs and whitelist are borrowed, not
 * constructed here. Objects must have their actual methods; missing dispatch
 * diagnoses failure after preceding changes. Native1/-1 reports completion. */
int ps2_func_1E7C60(ps2_path_polygon_input_view_t *self, const ps2_scn_tile_t *tile,
                    const int32_t *hint, int32_t player, const int32_t *ids,
                    int32_t count, size_t id_slots, float padding);
int ps2_func_1E7BC0(ps2_path_polygon_input_view_t *self, int32_t x, int32_t y,
                    float padding);
int ps2_func_1E7910(ps2_path_polygon_input_view_t *self, int32_t x, int32_t y,
                    const int32_t bounds[4], uint32_t mask, const int32_t *hint,
                    int32_t player, const int32_t *ids, int32_t count,
                    size_t id_slots, float padding);
int ps2_func_1E7450(ps2_path_polygon_input_view_t *self, float padding);
/* Complete initial grid build and two-tile expansion.1E7100 clears active
 * count, clips each bound independently, coalesces blocked row runs and
 * ingests their records/objects before scanning the category6 perimeter.
 * 1E7620 rejects signed wrapped (x1-x0)*(y1-y0)>=101 (no inclusive+1),
 * leaving state unchanged; otherwise ingests only the new halo, publishes
 * expanded bounds, then rescans its perimeter. The unused original a1 of
 * 1E7620 is omitted. Returns1/0/-1=completed/original refusal/diagnosed error.
 * Whitelist is borrowed and may be unused; no fabricated world is created. */
int ps2_func_1E7100(ps2_path_polygon_input_view_t *self, uint32_t mask,
                    int32_t player, const int32_t *ids, int32_t count,
                    size_t id_slots, float padding);
int ps2_func_1E7620(ps2_path_polygon_input_view_t *self, uint32_t mask,
                    int32_t player, const int32_t *ids, int32_t count,
                    size_t id_slots, float padding);

/* Complete constructor, payload cleanup and obstruction-record append.
 * Constructor requires a fresh view, allocates32 vertices/IDs and200 records,
 * then clears bounds and increments the actual shared instance word with wrap.
 * Cleanup releases records/vertices/IDs in that order, decrementing instances
 * only when at least one payload existed; a resulting zero releases scratch.
 * Native cleanup clears freed pointers/ownership, not the retained scalars.
 * Append deduplicates IDs only for low8(flag)==1 and grows by200, copying
 * the old count. Inputs may alias retained records, not freed growth backing.
 * 1/0/-1=completed/duplicate/diagnosed partial failure. Backing and shared
 * state must be separate from the view and remain live for the call. */
int ps2_func_1E3F90(ps2_path_polygon_view_t *polygon, ps2_path_polygon_shared_view_t *shared);
int ps2_func_1E4090(ps2_path_polygon_view_t *polygon, ps2_path_polygon_shared_view_t *shared);
int ps2_func_1E46E0(ps2_path_polygon_view_t *polygon,
                    const ps2_path_polygon_record_t *record, int32_t deduplicate);
/* Complete original point/record merge, including shared scratch reuse,
 * old-vertex-only deduplication, Manhattan pseudo-angle ordering and farthest
 * ties. Scratch growth uses input+old count+16; polygon growth uses the unique
 * count+16 and does not initialize new edge IDs. Call1E5300 when the original
 * caller needs reset IDs. Input vertices may alias the polygon's old backing;
 * scratch must be disjoint from views, polygon backing and input vertices.
 * Count/ownership/backing changes preceding a late error remain observable.
 * Original1E4820 is void; native1/-1=completed/diagnosed partial failure. */
int ps2_func_1E4820(ps2_path_polygon_view_t *polygon, const float (*points)[2],
                    int32_t count, size_t point_slots, ps2_path_polygon_shared_view_t *shared);
int ps2_func_1E4EB0(ps2_path_polygon_view_t *polygon,
                    const ps2_path_polygon_view_t *other, ps2_path_polygon_shared_view_t *shared);

/* Complete rectangle initialization and overlap queries. Initialization
 * resets both counts before reading bounds, then emits four vertices without
 * touching metadata. Inputs may alias retained vertices or bounds.
 * 1E4200 returns0/1/2/3 for disjoint/edge-or-vertex/some/all corners inside;
 * flags are four outside-corner bytes, unchanged on a bounds rejection.
 * NULL flags returns0 without reading other inputs.1E4520 checks vertices
 * both ways, then all but the last consecutive edge, as in the original.
 * Native -1 diagnoses missing backing and preserves earlier mutations. */
int ps2_func_1E4140(ps2_path_polygon_view_t *polygon,
                    const float lower[2], const float upper[2]);
int ps2_func_1E4200(const ps2_path_polygon_view_t *polygon,
                    const float lower[2], const float upper[2], uint8_t outside[4]);
int ps2_func_1E4520(const ps2_path_polygon_view_t *first,
                    const ps2_path_polygon_view_t *second);

/* Complete resize/insertion. Resize stores count first and grows capacity
 * by32 once, copying the NEW count (including initialized old padding).
 * Growth releases only owned backing. Insertion index0 appends; aliases
 * with retained vertices are read after shifting. The input point must not
 * alias an allocation released by growth. Native1/-1 reports completion. */
int ps2_func_1E5380(ps2_path_polygon_view_t *polygon, int32_t count);
int ps2_func_1E5220(ps2_path_polygon_view_t *polygon, const float point[2],
                    int32_t index, int32_t id);
/* Complete cardinal queries:0/1 decrease/increase Y,2/3 decrease/increase X.
 * Record queries use inclusive transverse spans and exclude only the starting
 * face of the supplied record. Edge queries include the closing edge and use
 * the original near-parallel threshold. Equal distances retain the first hit.
 * A miss still copies the transverse coordinate, except1E5D90 copies X
 * instead of Y; other outputs remain intact.
 * Outputs may alias retained vertices/records, not the native view itself.
 * 1E6130 tests strict record interiors, not the polygon hull.
 * Dispatch with a direction outside0..3 returns0 without touching inputs.
 * Native1/0/-1=hit/miss/diagnosed partial failure. */
int ps2_func_1E5450(const ps2_path_polygon_view_t *, const float point[2],
                    int32_t direction, int32_t excluded, float hit[2],
                    int32_t *record, int32_t *face);
int ps2_func_1E5510(const ps2_path_polygon_view_t *, const float point[2],
                    int32_t excluded, float hit[2], int32_t *record, int32_t *face);
int ps2_func_1E5620(const ps2_path_polygon_view_t *, const float point[2],
                    int32_t excluded, float hit[2], int32_t *record, int32_t *face);
int ps2_func_1E5730(const ps2_path_polygon_view_t *, const float point[2],
                    int32_t excluded, float hit[2], int32_t *record, int32_t *face);
int ps2_func_1E5840(const ps2_path_polygon_view_t *, const float point[2],
                    int32_t excluded, float hit[2], int32_t *record, int32_t *face);
int ps2_func_1E5950(const ps2_path_polygon_view_t *, const float point[2],
                    int32_t direction, float hit[2], int32_t *edge);
int ps2_func_1E59F0(const ps2_path_polygon_view_t *, const float point[2],
                    float hit[2], int32_t *edge);
int ps2_func_1E5BC0(const ps2_path_polygon_view_t *, const float point[2],
                    float hit[2], int32_t *edge);
int ps2_func_1E5D90(const ps2_path_polygon_view_t *, const float point[2],
                    float hit[2], int32_t *edge);
int ps2_func_1E5F60(const ps2_path_polygon_view_t *, const float point[2],
                    float hit[2], int32_t *edge);
int ps2_func_1E6130(const ps2_path_polygon_view_t *, const float point[2]);
int ps2_func_1E4F40(const ps2_path_polygon_view_t *polygon, float x, float y);
int ps2_func_1E5300(ps2_path_polygon_view_t *polygon);
/* Original -1 means an invalid index and may also be stored metadata;
 * the separate native status reports a backing error without conflating it. */
int ps2_func_1E5340(const ps2_path_polygon_view_t *polygon, int32_t index, int32_t *out);

/* Original1E3E60 finite segment intersection: near parallel/collinear lines
 * do not intersect, and both segment parameters admit the original epsilon.
 * The intersection output is written X then Y; input/output aliases remain
 * observable. Returns1/0, or -1 on missing physical native backing. */
int ps2_func_1E3E60(const float first[4], const float second[4], float intersection[2]);
/* Complete1E5010 closest intersection against a borrowed polygon ring.
 * Resets the output index to -1 first; an intersection at segment start is
 * ignored unless include_start is nonzero. The last edge wraps to point0;
 * a hit on that edge changes the output index to0. Existing output point
 * is untouched on misses. 1/0/-1=hit/miss/diagnosed backing failure. */
int ps2_func_1E5010(const ps2_path_polygon_view_t *polygon, int32_t include_start,
                    const float from[2], const float to[2], float hit[2], int32_t *edge);

typedef struct {
    int32_t count;                               /* original+04 */
    const ps2_path_polygon_view_t *const *items; /* original+0C, borrowed polygons */
    size_t item_count;
} ps2_path_polygon_set_view_t;

/* Complete1E8BA0: searches borrowed polygons for the nearest crossing from
 * the segment origin. Writes the point, outer polygon index and inner edge
 * only on improvement; leaves outputs unchanged when no crossing is found.
 * Returns1/0/-1=hit/miss/diagnosed backing failure. */
int ps2_func_1E8BA0(const ps2_path_polygon_set_view_t *set, int32_t include_start,
                    const float from[2], const float to[2], float hit[2],
                    int32_t *polygon_index, int32_t *edge);

typedef struct ps2_path_collision_candidate {
    float point[2];                                   /* +00/+04 */
    struct ps2_path_collision_candidate *parent;      /* +08 */
    struct ps2_path_collision_candidate *next, *prev; /* +0C/+10 */
    float estimate, cost;                            /* +14/+18 */
    int32_t polygon, edge, tag;                       /* +1C/+20/+24 */
} ps2_path_collision_candidate_t;

typedef struct {
    ps2_path_collision_candidate_t **items;
    int32_t count, capacity;
    size_t item_count;
    uint8_t owned; /* growth may release only an actually owned allocation */
} ps2_path_candidate_array_t;

typedef struct {
    ps2_path_collision_candidate_t *sentinel; /* original self+14+bank*40 */
    ps2_path_candidate_array_t closed;        /* self+64/+68/+6C+bank*12 */
} ps2_path_candidate_bank_t;

typedef struct {
    ps2_path_candidate_bank_t banks[2];
    ps2_path_candidate_array_t recycled; /* original self+7C/+80/+84 */
    ps2_path_collision_candidate_t *pool; /* actual global 93C3F0, borrowed */
    size_t pool_count;
    uint8_t *pool_used; /* actual global GP-7540; deliberately wraps at256 */
} ps2_path_candidate_state_t;

/* Complete original worklist recycling and candidate construction.
 * Sentinels, pool and list nodes are actual borrowed storage, not a world.
 * Lists must be acyclic. Array capacity and physical storage are independent;
 * growing a borrowed allocation is diagnosed rather than freeing it.
 * Partial list/array mutations survive errors; out must be independent.
 * 1E82D0 returns1/0/-1=created/suppressed/diagnosed error; the original
 * pointer result is published in out. Other routines return native1/-1. */
int ps2_func_1E67A0(ps2_path_candidate_state_t *self, int32_t bank);
int ps2_func_1E6B00(ps2_path_candidate_state_t *self, int32_t bank);
int ps2_func_1E8A10(ps2_path_candidate_state_t *self, int32_t bank,
                    ps2_path_collision_candidate_t *node);
/* Complete original parent-chain smoothing and route prepending. Temporary
 * setup and the obstruction query both use current->grandparent endpoints;
 * the latter rereads the parent chain after setup. Clear queries unlink only
 * the intermediate parent, without recycling it. Prepending starts from the
 * original head and keeps existing output vertices. Temporary obstacles/query
 * mutations remain for the original caller's cleanup. The borrowed parent chain must be acyclic
 * and live. No manager/output access is needed for an empty chain.
 * Native1/-1 reports completion/diagnosed partial failure. */
int ps2_func_1EB0D0(ps2_path_collision_query_view_t *self, ps2_path_node_t *output,
                    ps2_path_collision_candidate_t *head, int32_t mask,
                    int32_t player, const int32_t *allow_ids, int32_t allow_count);
int ps2_func_1E82D0(ps2_path_candidate_state_t *self, int32_t bank, int32_t open,
                    ps2_path_collision_candidate_t *parent, const float point[2],
                    const float target[2], int32_t polygon, int32_t edge,
                    int32_t tag, int32_t compare_coordinates,
                    ps2_path_collision_candidate_t **out);

typedef struct {
    ps2_path_candidate_state_t *candidates;
    ps2_path_collision_query_view_t *query;
    const ps2_path_polygon_input_view_t *input;
    uint8_t any_exit;                /* as in the collision search */
} ps2_path_collision_frontier_view_t;

/* Complete14-word resets of the arrays originally at controller+B4/B8.
 * Only f20 is cleared, in slot order0..3; owned payload/capacity remains.
 * The unused original a1 is omitted. Native1/-1 reports completion or
 * missing backing after the preceding slot mutations. */
int ps2_func_1EB210(ps2_path_node_t *nodes, size_t node_slots);
int ps2_func_1EB250(ps2_path_node_t *nodes, size_t node_slots);

/* Complete1EA7E0 frontier against one actual polygon. State/views, output
 * nodes and optional face IDs are borrowed and remain live. Output slots
 * are indexed by direction, not the duplicate-scan index; count increments
 * only when that direction equals count, as in the original; any_exit starts
 * such a slot afresh instead of adding to an earlier way out. Physical slots
 * are independent of max_results. Existing vertices are retained except
 * for the original f20 reset on direction-slot reuse. Query temporaries and
 * candidate lists remain live for the higher caller's cleanup.
 * Original statuses0..6 are retained; native backing errors return-1.
 * Output count/changed are reset before the original invalid-input gate.
 * Returned count/changed/face outputs must be separate from views/payloads. */
int ps2_func_1EA7E0(ps2_path_collision_frontier_view_t *self,
                    const ps2_path_polygon_view_t *polygon,
                    const float start[2], const float target[2],
                    const struct ps2_object *target_object, float radius, float margin,
                    int32_t mask, int32_t iterations, uint8_t offset, int32_t player,
                    ps2_path_node_t *nodes, size_t node_slots, int32_t *faces,
                    size_t face_slots, int32_t max_results, int32_t *count,
                    const int32_t *allow_ids, int32_t allow_count, uint8_t *changed);

/* Complete collision-path helpers, not the full1E9150 search/constructor.
 * 1E7020 publishes radius/minX before reading manager dimensions; failures
 * preserve preceding writes. 1E7070 returns1 inside inclusive stored bounds,
 * 0 outside/unordered upper comparisons,-1 on missing native state.
 * 1E8CD0 returns1 after original append attempts,0 when no local path works,
 * -1 on a diagnosed dependency failure. It leaves temporary obstacles for
 * its original caller to clean up, and does not reset the output polyline.
 * Original masks, target-ID exception, two candidate order and aliases of
 * endpoints/query workspace remain observable. */
int ps2_func_1E7020(ps2_path_collision_query_view_t *self, float radius);
int ps2_func_1E7070(const ps2_path_collision_query_view_t *self, float x, float y);
int ps2_func_1E8CD0(ps2_path_collision_query_view_t *self,
                    const float start[2], const float target[2], float radius,
                    int32_t mask, int32_t target_id, ps2_path_node_t *node,
                    int32_t player, const int32_t *allow_ids, int32_t allow_count);

typedef struct {
    ps2_path_candidate_state_t *candidates;
    ps2_path_collision_query_view_t *query;
    ps2_path_polygon_input_view_t *input;
    const struct ps2_object_registry *registry;
    ps2_path_ignored_ids_view_t *ignored; /* same borrowed state as input->ignored */
    ps2_path_node_t *routes[2];       /* original controller+B4/B8, four nodes each */
    size_t route_slots[2];
    int32_t limit;                   /* original controller+10, NOT pool capacity */
    uint8_t whole_way;               /* every point before a candidate is in the map */
    uint8_t any_exit;                /* a way out of the start counts on any side */
} ps2_path_collision_search_view_t;

/* Complete original1E9150 caller. Views borrow the same actual controller,
 * manager, world/map and exclusion state; lists/backing remain live.
 * Only !reuse_bounds resets the input rectangle before the output gate.
 * Proximity returns0 without resetting output; modes0/1 try the existing
 * local route first. Full search retains candidate lists and route payloads,
 * performs the original two-halo limit and cleans query temporaries only
 * at the original normal exits. Native errors preserve partial mutations.
 * Returns original0/1/2/3/4 or diagnosed-1; no class/world is installed.
 * Whitelist physical slots are independent of its signed logical count. */
int ps2_func_1E9150(ps2_path_collision_search_view_t *self,
                    int32_t target_id, int32_t mask, ps2_path_node_t *output,
                    uint8_t reuse_bounds, int32_t player,
                    const int32_t *allow_ids, int32_t allow_count, size_t allow_slots,
                    float start_x, float start_y, float radius,
                    float target_x, float target_y, float margin, int32_t mode);

/* Complete167-word1FE0A0 wrapper. Resolves the original target before its
 * output/list gates, retains payload when clearing f20, checks x/z against
 * the actual registry map and publishes its timestamp before cost/exclusion
 * setup. Then calls the full search in mode0. No cleanup is added to its
 * early exits. Costs require their original32 slots; other lists are borrowed.
 * Returns original0/1/2/3/4 or diagnosed-1 with preceding mutations retained. */
int ps2_func_1FE0A0(ps2_path_collision_search_view_t *self,
                    const float start[3], const float target[3], int32_t target_id,
                    const int32_t *ignored_ids, int32_t ignored_count,
                    const int32_t *allow_ids, int32_t allow_count, size_t allow_slots,
                    ps2_path_node_t *output, float radius, float margin,
                    const float *costs, size_t cost_slots, uint8_t reuse_bounds,
                    int32_t player);

/* Complete original movement-route distance/estimate helpers. Integer
 * differences, products, shifts and sums wrap before signed conversion;
 * EE SQRT.S takes the magnitude of a negative wrapped squared sum.
 * Estimates borrow the actual initialized B66760 table; only the selected
 * low-byte diagonal index needs backing. Outputs may alias that table.
 * Estimate status1/-1 is distinct from the original signed cost result. */
float ps2_func_2008B0(int32_t x0, int32_t y0, int32_t x1, int32_t y1);
float ps2_func_2008E0(int32_t x0, int32_t y0, int32_t x1, int32_t y1);
int ps2_func_200910(int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                    const int32_t *diagonal_costs, size_t diagonal_slots, int32_t *out);
int ps2_func_2009A0(int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                    const int32_t *diagonal_costs, size_t diagonal_slots, int32_t *out);

typedef struct {
    uint8_t x, y, padding[2]; /* original eight-byte record; copies retain padding */
    int32_t cost;
} ps2_path_route_heap_record_t;

typedef struct {
    ps2_path_route_heap_record_t *records; /* original controller+4F61C, borrowed */
    size_t record_slots;                  /* includes the original root sentinel */
    int32_t count;                        /* original controller+CE62C */
} ps2_path_route_heap_view_t;

/* Complete original sift bodies. Neither changes count nor removes a record.
 * Insertion promotes equal costs, reads slot0 and requires its original
 * smaller-cost sentinel to terminate. Repair uses cursor < (count >> 1),
 * NOT a conventional heap boundary, and promotes equal-cost children.
 * Whole-record promotions copy padding; the final saved restore writes only
 * x/y/cost, retaining destination padding. Native1/-1 replaces void return;
 * backing/sentinel errors retain preceding copies. No queue is constructed. */
int ps2_func_2010C0(ps2_path_route_heap_view_t *self, int32_t index);
int ps2_func_201190(ps2_path_route_heap_view_t *self, int32_t index);

/* Complete tile obstacle test200A30. Reads the actual map object sidecars,
 * skips height<=0, and returns1 at the first remaining object whose signed
 * id is absent from the borrowed allow list. NaN heights remain eligible.
 * Empty tiles/nonpositive list counts do not require array backing.
 * Returns1/0 or diagnosed-1; no object callbacks or world are substituted. */
int ps2_func_200A30(const ps2_map_objects_t *map_objects, int32_t x, int32_t y,
                    const int32_t *allow_ids, int32_t allow_count, size_t allow_slots);

/* Complete65-word332C90 tile owner/class lookup. Negative/out-of-map
 * coordinates publish count0 without accessing object arrays. Otherwise
 * publishes the tile count before scanning; a NULL member is an immediate
 * genuine miss. player==-1 bypasses owner reads, and nonzero invert excludes
 * matching owners rather than selecting them. Class/id reads are signed16.
 * Independent outputs receive the original count/id (-1 on a genuine miss).
 * Native1/-1 is operational status; preceding count writes survive errors. */
int ps2_func_332C90(const struct ps2_object_registry *world,
                    int32_t player, int32_t unit_class, int32_t x, int32_t y,
                    int32_t *count, int32_t invert, int32_t *id);

/* Complete original200FF0 collection. Clears output count
 * before its source gate and visits source[count] down through source[0],
 * intentionally requiring the extra source slot for a positive count.
 * Duplicate scan stops at BOTH output count/capacity; full output skips
 * appends without growing. Input/output IDs may alias. Native1/-1 replaces
 * void return, with prior count reset/appends preserved on backing errors. */
int ps2_func_200FF0(const int32_t *ids, int32_t count, size_t slots,
                    ps2_path_ignored_ids_view_t *output);

typedef struct {
    const struct ps2_object_registry *world; /* original controller+10 */
    const ps2_path_route_heap_view_t *heap;  /* slot1 is original current+4F624 */
    const uint8_t *directions;              /* controller+14, column stride255 */
    size_t direction_slots;
    int32_t width, height;                  /* controller+04/+08, not map dimensions */
    uint8_t generation;                    /* controller+CE634 */
    int32_t collected_count;               /* controller+CE638 */
    int32_t *collected_ids;                 /* controller+CE63C, borrowed */
    size_t collected_slots;
} ps2_path_tile_route_view_t;

/* Complete293-word200B50 reconstruction. NULL output returns0 without
 * controller/object access; otherwise clears f20, publishes world timestamp,
 * walks the current byte coordinates using actual direction/generation data
 * and prepends only turns plus the start. Payload/capacity remain owned.
 * Optional class lookup retains duplicate IDs from shifted3x3 neighborhoods,
 * stopping at128, with the original asymmetric edge clipping. No search,
 * controller or world is constructed. Returns original1/0 or diagnosed-1.
 * Invalid backing, nonadvancing directions and byte-coordinate cycles
 * diagnose without rolling back earlier route/collection mutations. */
int ps2_func_200B50(ps2_path_tile_route_view_t *self, const struct ps2_object *object,
                    int32_t start_x, int32_t start_y, ps2_path_node_t *output,
                    int32_t player, int32_t unit_class);

typedef struct {
    int32_t width, height;                  /* controller+04/+08 */
    const struct ps2_object_registry *world; /* controller+10 */
    const ps2_map_objects_t *map_objects;   /* controller+0C map's real sidecars */
    const struct ps2_object_region_view *terrain; /* actual world+68 cost banks */
    const ps2_obstruction_grid_t *obstructions;   /* actual global manager+12B438 */
    uint8_t *directions;                    /* controller+14, column stride255 */
    size_t direction_slots;
    int32_t *scores;                        /* controller+FE18, column stride255 */
    size_t score_slots;
    ps2_path_route_heap_view_t heap;         /* controller+4F61C/+CE62C */
    int32_t expanded;                       /* controller+CE630 */
    uint8_t generation;                     /* controller+CE634 */
    int32_t collected_count;                /* controller+CE638 */
    int32_t *collected_ids;                  /* controller+CE63C, borrowed */
    size_t collected_slots;                 /* slots128..130 ARE terrain overrides */
    const int32_t *diagonal_costs;           /* actual initialized B66760 */
    size_t diagonal_slots;
    size_t member_id_slots;                 /* native physical extent of object+58 */
    int32_t budget;                         /* actual global GP-7A00 */
    struct ps2_path_tile_memo *memo;        /* port: NULL searches every time */
} ps2_path_tile_search_view_t;

/* A unit that cannot reach its target searches again and again. The memo keeps
 * the way such a search ends with everything it read, and answers for it while
 * all of that is still the same. */
struct ps2_path_tile_memo *ps2_path_tile_memo_create(void);
void ps2_path_tile_memo_release(struct ps2_path_tile_memo *memo);
uint32_t ps2_path_tile_memo_answers(const struct ps2_path_tile_memo *memo);

/* Complete original1556-word1FF060. This borrows the actual controller,
 * world/costs/global obstruction plane and current object virtuals; it does
 * not construct or install them. All four initial coordinates use width,
 * accepting equality; later neighbor bounds use width/height separately.
 * Generation reset clears65025 bytes; queue sifts retain original equality
 * and padding behavior. Pop copies the pre-decrement count slot to slot1.
 * Whitelist duplicates/order, two mask calls, wrapped budgets/scores,
 * diagonal checks, class fallback and prior-current success cost are retained.
 * collected_ids[128..130] must back the original overlapping terrain overrides,
 * not a disjoint replacement array. Returns original1/0 or diagnosed-1;
 * missing bindings/storage retain all preceding controller/output mutations. */
int ps2_func_1FF060(ps2_path_tile_search_view_t *self,
                    int32_t start_x, int32_t start_y, int32_t goal_x, int32_t goal_y,
                    const struct ps2_object *object, int32_t target_id,
                    float *cost, float margin, int32_t player, int32_t unit_class,
                    ps2_path_node_t *output, uint8_t alternate_proximity);

/* Original word-bit predicate used on chain.f20 by1E0500.
 * Indices outside0..31 return0 without accessing flags; a missing word
 * at a valid index returns a diagnosed-1. */
int ps2_func_1DAA60(const int32_t *flags, int32_t bit);

/* Original pool/reset/allocation and complete release bodies, not a
 * pathfinder or a world constructor. Storage must remain immovable.
 * 1FCB60 clears only bitmaps/counter and writes chain ids: it does NOT
 * release active payloads or clear the remaining record fields.
 * Fresh storage may be zeroed like original BSS; reset only when no live
 * allocations/references remain. Allocators preserve untouched payload.
 * NULL allocations diagnose exhaustion. Releases accept NULL, preserve
 * already-free no-ops, and diagnose foreign pointers/missing services.
 * Release status: 1=completed, -1=diagnosed failure with partial mutations.
 * All node/vector/extra ownership must follow these native allocators;
 * native arrays omit the platform-specific PS2 C++ runtime cookie. */
int ps2_func_1FCB60(ps2_path_pools_t *pools);
/* Original bitmap span allocator: count<2 allocates one bit, including
 * zero/negative counts. Returns first index, -1 (scan exhausted) or -2
 * (full/remaining span too short), with diagnostics on native failures.
 * The native boundary rejects missing/empty/overflowing bitmap storage. */
int32_t ps2_func_1FC8C0(uint8_t *used, int32_t bytes, int32_t count);
ps2_path_pair_t *ps2_func_1FC3B0(ps2_path_pools_t *pools);
int ps2_func_1FC460(ps2_path_pools_t *pools, ps2_path_pair_t *pair);
ps2_path_chain_t *ps2_func_1FC4F0(ps2_path_pools_t *pools);
/* Fresh node initialization, shared by the pooled allocator. Does not
 * release prior owned payloads; initialize only fresh/released storage. */
ps2_path_node_t *ps2_func_1FD400(ps2_path_node_t *node, int32_t id);
ps2_path_node_t *ps2_func_1FC6C0(ps2_path_pools_t *pools, int32_t id);
int ps2_func_1FC810(ps2_path_pools_t *pools, ps2_path_node_t *node);
/* 1=allocated/grown, 0=nonpositive request or sufficient signed-byte
 * capacity, -1=diagnosed native error. f20/f21 are read as signed bytes;
 * successful capacity is truncated to a byte, like the original. */
int ps2_func_1FDE40(ps2_path_node_t *node, int32_t count);
int ps2_func_1FDFC0(ps2_path_node_t *node);
/* Complete deleting-destructor wrapper. NULL is a no-op; owned payloads
 * are always released. Signed LOW16 flags>0 also free the node itself:
 * only an owned standalone malloc node may use that mode. Stack/pool
 * nodes require nonpositive low16 flags.1FC810 calls1FDFC0 directly
 * after clearing its bit, without deleting the pooled node itself.
 * Returns native operational status, not the original (possibly freed) pointer. */
int ps2_func_1FD480(ps2_path_node_t *node, int32_t flags);
/* Original polyline operations. Out-of-range1FD4E0 writes a zero vector.
 * Insert/append preserve signed-byte count/capacity and the original
 * initial4-then8 growth. Points must survive any required reallocation;
 * without growth, prepend reads the point after shifting.
 * 1=completed, 0=original no-op/failure branch, -1=diagnosed native error. */
int ps2_func_1FD4E0(float result[3], const ps2_path_node_t *node, int32_t index);
int ps2_func_1FD540(ps2_path_node_t *node, const float point[3]);
int ps2_func_1FD630(ps2_path_node_t *node, const float point[3]);
/* Complete original route1D2DE0. The unused original a2 argument is
 * omitted. Rectangles are borrowed four-word records, read again during
 * normal cleanup; backing_count bounds native accesses, not the loop.
 * Rectangle marks precede SDK coordinate conversion bounds checks;
 * invalid coordinates return0 without undoing marks or resetting node.
 * Radius/search then reset the polyline count, select found1/best2/none3,
 * prepend target/portals/start, unmark radius and recycle open then closed.
 * Best may point into the recycled free list on return; target is mutable.
 * No finally-style cleanup on early errors.1/2/3/0 are original results;
 * -1 diagnoses a partial error. Detached is independent mandatory output,
 * cleared normally and publishing a failed search constructor for recovery.
 * Node/vector ownership follows1FD400/1FDE40/1FDFC0, not search-node pools. */
int ps2_func_1D2DE0(ps2_path_grid_view_t *self, ps2_path_node_t *node,
                    int32_t rectangle_count, const int32_t (*rectangles)[4], size_t backing_count,
                    float start_x, float start_y, float target_x, float target_y,
                    float extent, float radius, ps2_path_search_node_t **detached);
/* Original reachable-point caller: pooled temporary, full route with zero
 * rectangles/extent/radius, then reverse signed-byte scan of level0 edges.
 * Only a found point writes X then Y; outputs may alias and remain unchanged
 * on a miss. Normal completion removes the temporary by positive ID only.
 * Nonpositive IDs retain their original linked ownership; errors preserve
 * partial world/grid mutations and publish a failed search via detached.
 * Returns1=found,0=miss,-1=diagnosed native error, including allocation failure. */
int ps2_func_1D2C70(ps2_path_grid_view_t *self, ps2_path_world_view_t *world,
                    float start_x, float start_y, float target_x, float target_y,
                    float *out_x, float *out_y, ps2_path_search_node_t **detached);
/* Removal decrements signed-byte count BEFORE shifting; a missing buffer
 * diagnoses after that mutation. Removing the last vector needs no buffer.
 * Negative indices return0 without node access; other no-ops retain count. */
int ps2_func_1FD6F0(ps2_path_node_t *node, int32_t index);
/* Acyclic child traversal.1FCE00/60 exclude the root and return-1/NULL
 * without children;1FCE30 returns the terminal node even when NULL.
 * 1FCE90 resolves a missing terminal node from the actual game-world
 * list without attaching it, then compares cursor against signed count-1.
 * 1FCF10 traverses children but reads/decrements the ROOT's signed byte,
 * returns its prior value and decrements only when the full commit word==1.
 * Boolean status is1/0 or diagnosed-1. Pointer errors diagnose NULL. */
int32_t ps2_func_1FCE00(const ps2_path_chain_t *chain);
ps2_path_node_t *ps2_func_1FCE30(const ps2_path_chain_t *chain);
ps2_path_chain_t *ps2_func_1FCE60(const ps2_path_chain_t *chain);
int ps2_func_1FCE90(const ps2_path_world_view_t *world, const ps2_path_chain_t *chain);
int32_t ps2_func_1FCF10(ps2_path_chain_t *chain, int32_t commit);
/* Counted-node attachment releases the prior node with the real world.
 * NULL new nodes are an original no-op. Child attachment does not release
 * a prior child.1FDA20 copies count words; its source must remain live
 * while the node's previous owned allocation is released. */
int ps2_func_1FCF40(ps2_path_world_view_t *world, ps2_path_chain_t *chain,
                    ps2_path_node_t *node, float range, int32_t target_id);
int ps2_func_1FCFD0(ps2_path_world_view_t *world, ps2_path_chain_t *chain,
                    ps2_path_node_t *node);
int ps2_func_1FD030(ps2_path_chain_t *chain, ps2_path_chain_t *child, int32_t mode);
/* Reset/release then mark state6; errors do not mark a completed reset.
 * 1FD070 changes a bit only for indices0..31 and enable==1 sets it.
 * Bit2 also sets bit2 throughout the child chain, even when clearing
 * the parent's bit2. Child chains must obey the original acyclic ownership. */
int ps2_func_1FD040(ps2_path_world_view_t *world, ps2_path_chain_t *chain);
int ps2_func_1FD070(ps2_path_chain_t *chain, int32_t bit, int32_t enable);
/* Recompute the full3D polyline length into f10 using the real shared
 * scratch. Signed-byte counts<=1 clear f10 without touching scratch.
 * 1FD830 advances/reverses an index; commit==1 toggles the direction
 * at an endpoint. Word wrapping and signed-byte count are preserved. */
int ps2_func_1FD770(ps2_path_node_t *node, float scratch[3]);
int32_t ps2_func_1FD830(ps2_path_node_t *node, int32_t index, int32_t commit);
int ps2_func_1FDA20(ps2_path_node_t *node, const void *source, int32_t count);
/* Complete auxiliary-ID query. f23 is an unsigned byte; zero count does
 * not read f1C. A nonzero count requires that many live int32 ID words.
 * Returns original0/1 or diagnosed-1, without changing the node/payload. */
int ps2_func_1FD9D0(const ps2_path_node_t *node, int32_t id);
/* scratch is the actual shared E4A088/E4A08C/E4A090 vector. Preserve
 * ordered writes/reads even when input, output or scratch overlap. */
int ps2_func_315110(float result[3], const float a[3], const float b[3],
                    float scratch[3]);
/* Complete original scalar multiply/add/negate/cross bodies used by motion.
 * scratch is the actual shared E4A088 vector, not a private replacement.
 * Each component is read/computed then written to scratch in original order;
 * the final result copy is also ordered. All three views may overlap,
 * including shifted overlaps. Cross rounds both products before subtracting,
 * preserving the original MULA.S/MSUB.S sequence, not a fused host shortcut.
 * Native status1/-1 replaces the unused original return register. */
int ps2_func_314FE0(float result[3], const float a[3], float scale, float scratch[3]);
int ps2_func_3150A0(float result[3], const float a[3], const float b[3], float scratch[3]);
int ps2_func_315180(float result[3], const float a[3], float scratch[3]);
int ps2_func_3151E0(float result[3], const float a[3], const float b[3], float scratch[3]);
/* Complete3154A0 dot-to-angle guards. Reads both vectors without normalizing
 * or writing them. Rounds the three products/additions in original order;
 * abs(dot)<GP-7F9C returns PI/2, unordered/dot>=1 returns0, dot<=-1 returns
 * PI, otherwise invokes the SDK acosf boundary. Native status1/-1 is
 * separate from the original float return; errors preserve angle. */
int ps2_func_3154A0(const float a[3], const float b[3], float *angle);
int ps2_func_1FC610(ps2_path_world_view_t *world, ps2_path_chain_t *chain);
int ps2_func_1FCD90(ps2_path_world_view_t *world, ps2_path_chain_t *chain);
int ps2_func_1FD370(ps2_path_world_view_t *world, ps2_path_chain_t *chain);
/* Original world-list insertion/unlink, including signed-word wrapping.
 * The caller supplies the real initialized sentinel. Removal of NULL
 * returns0; success returns1, failure-1. Neither installs a world class. */
ps2_path_node_t *ps2_func_333500(ps2_path_world_view_t *world);
int ps2_func_333660(ps2_path_world_view_t *world, ps2_path_node_t *node);
/* Complete ID-based removal: IDs<=0 miss without accessing the world.
 * Otherwise unlink/release the first match;1=removed,0=miss,-1=error. */
int ps2_func_3335C0(ps2_path_world_view_t *world, int32_t id);
/* First matching node in the initialized circular world list; id-1 misses
 * without world access. Out is cleared;1=found,0=miss,-1=diagnosed error.
 * Lookup does not attach/count a node or use world.count as a loop limit. */
int ps2_func_3334A0(const ps2_path_world_view_t *world, int32_t id, ps2_path_node_t **out);
int ps2_func_333EB0(const ps2_path_world_view_t *world, float *out);

#endif
