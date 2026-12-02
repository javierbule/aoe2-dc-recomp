#ifndef AOE2DC_PS2_VISIBILITY_H
#define AOE2DC_PS2_VISIBILITY_H

#include "ps2_object.h"

enum { PS2_VISIBILITY_TILE_CAPACITY = 40000 };

enum {
    PS2_LOS_REGION_BASE = 0x38CEE0,
    PS2_LOS_REGION_SIZE = 0x2C14,
    PS2_LOS_RADIUS_COUNT = 21,
    PS2_LOS_SPAN_CAPACITY = 42
};

typedef struct {
    int32_t y, x0, x1;
} ps2_los_span_t;

typedef struct ps2_los_tables {
    ps2_los_span_t rows[2][PS2_LOS_RADIUS_COUNT][PS2_LOS_SPAN_CAPACITY];
    uint8_t count[2][PS2_LOS_RADIUS_COUNT]; /* excludes sentinel y==999 */
} ps2_los_tables_t;

/* Owns decoded copies of both original 21-radius tables, not a circle formula.
 * Input is exactly ELF vaddr 38CEE0..38FAF4, not the complete ELF file.
 * Resolves original words at 38FA40/38FAA0 into native rows, retaining each
 * sentinel. Returns NULL with diagnostics for malformed input or OOM.
 * Tables must remain stable/live while pointers from 137A40 are borrowed. */
ps2_los_tables_t *ps2_los_tables_load(const uint8_t *region, size_t size);
void ps2_los_tables_release(ps2_los_tables_t *tables);
/* Original lookup clamps radius to 0..20 and selects table 1 iff mode !=0.
 * NULL with diagnostics for missing/invalid native tables. */
const ps2_los_span_t *ps2_func_137A40(const ps2_los_tables_t *tables,
                                    int32_t radius, int32_t mode);

typedef struct ps2_visibility {
    ps2_object_registry_t *registry; /* original +0x04, borrowed world view */
    ps2_object_player_t *owner;      /* +0x08 */
    ps2_scn_map_t *map;              /* +0x0C */
    uint8_t *counts;                /* +0x10, points into buffer when active */
    int32_t width, height;          /* +0x14/+0x18 */
    int32_t explored, area;         /* +0x1C/+0x20 */
    uint32_t visible_bit, visible_inverse;   /* +0x24/+0x28 */
    uint32_t explored_bit, explored_inverse; /* +0x2C/+0x30 */
    uint8_t buffer[PS2_VISIBILITY_TILE_CAPACITY]; /* +0x38 */
} ps2_visibility_t;

/* Original per-player count initialization, not world/player construction.
 * The native view must remain at this address. Borrows live owner, registry,
 * map/tiles and an area-sized registry->visibility_tiles word plane.
 * Map shape must stay unchanged, with 1..200 tiles per axis.
 * Initializes the entire original 40000-byte buffer to 0xFF; leaves the
 * shared plane and the owner's query masks unchanged.
 * 1 = initialized, -1 = diagnosed invalid input (view unchanged). */
int ps2_func_1374E0(ps2_visibility_t *self, ps2_scn_map_t *map,
                   ps2_object_player_t *owner);

/* Original reset: clears the active buffer, drops counts/owner/map and
 * preserves registry, dimensions, statistics, masks and shared tile words.
 * Does not free this view or its borrowed objects. 1 / diagnosed -1. */
int ps2_func_1377A0(ps2_visibility_t *self);

/* Original shared-word query using the live owner's masks, not count bytes.
 * Returns 0x0F visible (priority), 0x80 explored, 0 unknown; -1 on
 * diagnosed invalid native view/coordinates. */
int ps2_func_1378C0(const ps2_visibility_t *self, int32_t x, int32_t y);

/* Original rectangular visibility removal. Clips but does NOT normalize
 * reversed endpoints. Preserves 0xFF sentinel, clamps count zero, clears
 * only this view's visible bit when the resulting count is zero and
 * writes tile f09=0x80 then iff mark_current !=0.
 * A nonzero registry->visibility_disabled suppresses all mutations.
 * 1 = completed/original skip, -1 = diagnosed invalid view.
 * No reveal notifications or renderer are supplied. */
int ps2_func_138320(ps2_visibility_t *self, int32_t x0, int32_t y0,
                   int32_t x1, int32_t y1, int32_t mark_current);

/* Complete original circular removal, using the original span table.
 * Radius above 20 is capped; negative removal radii are diagnosed rather
 * than reading before the original table. Same count/gate/dirty semantics
 * as 138320. Table payload must be an unmodified successful load.
 * 1 = completed/original skip, -1 = diagnosed invalid view/table/radius. */
int ps2_func_137EA0(ps2_visibility_t *self, const ps2_los_tables_t *tables,
                   int32_t x, int32_t y, int32_t radius, int32_t mode,
                   int32_t mark_current);

/* Complete object vision removal: base, building override and type dispatcher.
 * player is the explicit original argument, not necessarily self->owner.
 * Borrows player->visibility, registry current-player id and LOS tables.
 * NULL player and nonpositive resolved range are original skips. Range -1
 * uses the SDK conversion of master LOS. Only rectangle's low byte selects
 * the rectangular branch; master id112 forces circular. The building
 * override uses flag0x4000 and converted size parity to select circle mode.
 * 1 = completed/original skip; -1 = diagnosed invalid/missing native service.
 * No vtable, movement or world constructor is installed. */
int ps2_func_268C30(const ps2_object_t *self, ps2_object_player_t *player,
                   int32_t rectangle, int32_t range, int32_t mode);
int ps2_func_26DA20(const ps2_object_t *self, ps2_object_player_t *player,
                   int32_t rectangle, int32_t range, int32_t mode);
int ps2_func_368AB0(const ps2_object_t *self, ps2_object_player_t *player,
                   int32_t rectangle, int32_t range, int32_t mode);

/* Complete object vision reveal and building/type overrides, with the real
 * circle/rectangle/SDK/flag callees. Geometry/LOS/id112/current-player and
 * low-byte rectangle rules follow the removal counterpart.
 * Actual asymmetry: a building WITHOUT flag4000 forces rectangle1 for
 * reveal only; with the flag it retains rectangle and uses converted size
 * parity for circle mode. Never substitute the removal override here.
 * Returns newly discovered count (circle excludes nested-region count),
 * 0 for original skips, -1 for diagnosed missing/invalid native services.
 * player is explicit and need not equal self->owner. No movement, complete
 * class initializer or class vptr is installed. */
int ps2_func_268A60(const ps2_object_t *self, ps2_object_player_t *player,
                   int32_t rectangle, int32_t range, int32_t mode);
int ps2_func_26D960(const ps2_object_t *self, ps2_object_player_t *player,
                   int32_t rectangle, int32_t range, int32_t mode);
int ps2_func_368A70(const ps2_object_t *self, ps2_object_player_t *player,
                   int32_t rectangle, int32_t range, int32_t mode);

/* Original player+BB0/BC4 coordinate queues, not reveal notifications.
 * Initialize only fresh/unowned storage. Positive capacity is required:
 * zero would keep doubling to zero and write outside the original buffer.
 * Append retains duplicates and signed coordinates; the delta wraps as an
 * original word independently of the live count. Clear retains storage
 * unless f0C!=0, in which case it reallocates eight zeroed slots.
 * Successful calls return 1, invalid state/allocation failure diagnosed -1.
 * Native allocation failures leave the existing queue unchanged. */
int ps2_func_2083D0(ps2_exploration_queue_t *self, int32_t capacity);
int ps2_func_2082B0(ps2_exploration_queue_t *self, int32_t x, int32_t y);
int ps2_func_208380(ps2_exploration_queue_t *self);
/* Batch is borrowed until growth, reallocating clear or release, not
 * transferred; ordinary clear does not invalidate its storage address. */
int ps2_func_208480(const ps2_exploration_queue_t *self,
                    const ps2_explored_tile_t **tiles, int32_t *count);
int ps2_func_2084A0(ps2_exploration_queue_t *self, int32_t *added);
/* Native embedded-storage lifetime wrapper for 208420: frees the owned
 * buffer and clears the view, never frees the enclosing player. NULL OK. */
void ps2_exploration_queue_release(ps2_exploration_queue_t *self);

/* Complete original exploration-only rectangle, not visible-count reveal.
 * Only count 0xFF changes to 0; appends discovery coordinates to the real
 * owner queue and (iff current player's relation[owner.number]==1) its
 * allied queue. Sets explored bit, optional dirty0x80 and explored total.
 * Current player -1 means no allied lookup. Borrows registry->players;
 * both queues used must have been initialized. Does not normalize bounds.
 * Returns newly explored tile count, or diagnosed -1. Queue allocation
 * failure aborts explicitly; earlier successful tile/queue updates remain.
 * This entry performs no AI callback or active visibility; no world is constructed. */
int ps2_func_1384C0(ps2_visibility_t *self, int32_t x0, int32_t y0,
                   int32_t x1, int32_t y1, int32_t mark_current);

/* Complete original visible rectangle, using the same real discovery queues
 * and exact ally relation as 1384C0. FF discovery becomes count1, sets both
 * bits and queues; count0 becomes1 and sets only visibility, not discovery.
 * The byte increment holds postincrement250 at249; 251..255 are NOT all
 * saturated. A resulting1 optionally writes dirty0F. Clips without sorting.
 * Returns newly discovered count / diagnosed -1; partial earlier mutations
 * remain on allocation failure. This original entry has NO AI notification
 * or terrain-region query (unlike circular137AA0). No world is constructed. */
int ps2_func_138040(ps2_visibility_t *self, int32_t x0, int32_t y0,
                   int32_t x1, int32_t y1, int32_t mark_current);

/* Complete original visible circle. Uses the real LOS spans and queues,
 * player vt+58 when player+00!=0, and original region expansion through
 * 1CA560/1CA670/1384C0 when the resolved anchor is still FF. Borrows
 * registry->region_table only on a path actually requiring its metadata.
 * The typed callback must be the genuine player's method: missing services
 * are diagnosed, never replaced with an empty callback. Current player
 * NULL is an original no-alliance skip here, unlike the rectangle.
 * Both initial exploration and first visibility notify independently.
 * Same byte/dirty semantics as the rectangle. Return counts discoveries in
 * the circle loop only, NOT additional discoveries by nested 1384C0.
 * Cap radius20, diagnose negative radii. -1 = diagnosed invalid view/service;
 * earlier successful mutations may remain. No class/world is constructed. */
int ps2_func_137AA0(ps2_visibility_t *self, const ps2_los_tables_t *tables,
                   int32_t x, int32_t y, int32_t radius, int32_t mode,
                   int32_t mark_current);

typedef struct {
    int32_t width, height;   /* original byte grid+04/+08 */
    int32_t x, y;           /* +0C/+10, signed coordinate origin */
    uint8_t *tiles;         /* native contiguous view of original +18 row pointers */
    size_t size;           /* native bounds for the borrowed buffer */
} ps2_byte_grid_t;

typedef struct ps2_ai_exploration {
    int32_t width, height;  /* original AI+3624 section+268/+26C */
    ps2_byte_grid_t grid;   /* section+9C00 */
} ps2_ai_exploration_t;

/* Original byte-grid reads (1C1A40 tail-calls 1C1A50) and bounded write.
 * Coordinate subtraction wraps as a signed original word, not int64.
 * Metadata and contiguous row-major buffer are borrowed and stay unchanged
 * except for the selected byte. Reads return 0..255; an invalid native
 * read is diagnosed -1, never a fabricated 0xFF. Write returns 1 if written,
 * 0 for the original outside-grid skip, or diagnosed -1 for missing storage.
 * Only the low byte of value is stored. No grid constructor is implied. */
int ps2_func_1C1A40(const ps2_byte_grid_t *self, int32_t x, int32_t y);
int ps2_func_1C1A50(const ps2_byte_grid_t *self, int32_t x, int32_t y);
int ps2_func_1C1A80(const ps2_byte_grid_t *self, int32_t x, int32_t y, int32_t value);

/* Complete AI section query/mark and real TRIBE player vt+58 notification.
 * AI bounds are tested before grid access. Query returns 1 iff the byte is
 * not 0xFF, 0 outside AI bounds/unexplored, or diagnosed -1. Mark writes zero
 * and returns 1 / original outside skip 0 / diagnosed -1.
 * ai_exploration==NULL represents an actually absent original player+1B6C
 * pointer (original skip), NEVER a substitute for an unported live AI.
 * A live AI requires its real initialized section/buffer; these functions
 * do not construct AI/player classes or install a partial player vtable. */
int ps2_func_295980(const ps2_ai_exploration_t *self, int32_t x, int32_t y);
int ps2_func_2959F0(const ps2_ai_exploration_t *self, int32_t x, int32_t y);
int ps2_func_2E6EA0(const ps2_object_player_t *self, int32_t x, int32_t y);

#endif
