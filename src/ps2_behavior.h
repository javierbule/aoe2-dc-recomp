#ifndef AOE2DC_PS2_BEHAVIOR_H
#define AOE2DC_PS2_BEHAVIOR_H

#include <stdint.h>
#include "ps2_path.h"

struct ps2_object;

typedef struct {
    uint8_t bytes[8];
} ps2_behavior_point_t;

enum { PS2_BEHAVIOR_POINT_COUNT = 800 };
typedef struct {
    ps2_behavior_point_t points[PS2_BEHAVIOR_POINT_COUNT]; /* original512C00 */
    uint8_t used[PS2_BEHAVIOR_POINT_COUNT / 8];            /* original514500 */
} ps2_behavior_point_pool_t;

typedef struct {
    int16_t id;
    uint8_t payload[18];
} ps2_behavior_record_t; /* original stride20 */

/* Borrowed native view of1460C0's common state, not an installed class.
 * Names identify original offsets. Opaque bytes/words are not interpreted.
 * PS2 vptr is omitted; f178's original self-adjustment remains opaque. */
typedef struct {
    uint8_t f04[39], f2B, f2C, f2D, f2E, f2F, f30, f31, f32, f33, f34, f35;
    uint8_t f36[2];
    struct ps2_object *owner;          /* original38, borrowed */
    uint8_t (*f3C)[24];                /* owned, f33 elements; uninitialized by146140 */
    ps2_behavior_record_t *f40;        /* owned queue; capacity byte may wrap after256 growth */
    int16_t f44[6];
    float f50[3], f5C;
    int16_t f60[4], f68, f6A, f6C;
    uint8_t f6E, f6F;
    uint32_t f70[7], f8C;
    uint8_t f90[20];
    void *fA4;
    uint32_t fA8, fAC, fB0;
    uint8_t fB4[128];
    uint32_t f134, f138, f13C, f140, f144, f148, f14C, f150;
    float f154, f158;
    uint32_t f15C;
    int32_t f160;
    ps2_path_node_t *f164;             /* borrowed actual path-pool node */
    uint32_t f168, f16C;
    int16_t f170;
    uint8_t f172, f173;
    ps2_behavior_point_t *f174;        /* borrowed contiguous slots, f173 entries */
    int32_t f178;
} ps2_behavior_state_t;

/* 1=completed, -1=diagnosed native error, preserving preceding mutations.
 * Construction/reset does not free prior payloads: use on fresh state or
 * after146320. Only f3C/f40 are owned heap allocations. Live path/point
 * references require their original pools when cleaning up.
 * These bodies do not implement execution, subtype methods or object C8. */
int ps2_func_145DE0(ps2_behavior_point_pool_t *pool);
ps2_behavior_point_t *ps2_func_145D00(ps2_behavior_point_pool_t *pool, int32_t count);
int ps2_func_145D50(ps2_behavior_point_pool_t *pool, ps2_behavior_point_t *point);
int ps2_func_1460C0(ps2_behavior_state_t *self);
int ps2_func_146140(ps2_behavior_state_t *self, struct ps2_object *owner, int32_t count);
int ps2_func_146320(ps2_behavior_state_t *self, ps2_path_pools_t *paths,
                    ps2_behavior_point_pool_t *points);
int ps2_func_14BE20(ps2_behavior_state_t *self);
int ps2_func_14BE80(ps2_behavior_state_t *self, uint32_t period);
/* Original target setters called by 13A0A0 on fC8->state. Each saves the
 * previous signed16 value(s) before storing: 147180 f44[0]->f60[0],
 * 1471B0 f44[2]->f60[1], 14BD90 f44[3]/f44[4]->f60[2]/f60[3] plus the
 * f50 x/y/z floats. No range checks or callbacks exist in the original. */
void ps2_func_147180(ps2_behavior_state_t *self, int16_t value);
void ps2_func_1471B0(ps2_behavior_state_t *self, int16_t value);
int ps2_func_14BD20(ps2_behavior_state_t *self, int16_t target_id,
                    float x, float y, float z);
void ps2_func_14BD90(ps2_behavior_state_t *self, int16_t target_id, int16_t target_kind,
                     float x, float y, float z);
/* Complete original target cancellation used by1950D0. On a live state,
 * only target id -1 is a no-op, preserving history AND coordinates.
 * Otherwise captures id/kind, then clears both and the three coordinates. */
void ps2_func_14BCE0(ps2_behavior_state_t *self);
/* Original signed16 field/path predicates require a live common state.
 * 151450 releases its actual node before clearing f164/f168; native
 * failures return -1 and preserve the outstanding reference. */
int32_t ps2_func_147170(const ps2_behavior_state_t *self);
int32_t ps2_func_1471A0(const ps2_behavior_state_t *self);
int32_t ps2_func_1471C0(const ps2_behavior_state_t *self);
int32_t ps2_func_1471D0(const ps2_behavior_state_t *self);
int32_t ps2_func_151220(const ps2_behavior_state_t *self);
int32_t ps2_func_151410(const ps2_behavior_state_t *self);
int ps2_func_151450(ps2_behavior_state_t *self, ps2_path_pools_t *paths);
/* Complete common vt+20 and its event queue, not a subtype override or
 * execution/caller installation.147BD0 returns0 when ignored,1 when
 * handled/enqueued, or diagnosed-1.150CE0 stores the first3 arguments'
 * low16 bits and the remaining full words in owned f40 records.
 * Byte count/capacity wrap and growth's padding reset are preserved;
 * fA4 must provide min(signed fA8,signed fB0) live blocked-id shorts. */
int ps2_func_147BD0(ps2_behavior_state_t *self, int32_t sender, int32_t target,
                     int32_t event, int32_t value0, int32_t value1, int32_t value2);
int ps2_func_150CE0(ps2_behavior_state_t *self, int32_t sender, int32_t target,
                     int32_t event, int32_t value0, int32_t value1, int32_t value2);

/* Original owner-change queue reset150F50. If a queued event0x1FA has
 * value0==signed f44[2] while f44[0]==-1, cancels the target
 * (14BCE0) and calls the live state vt+5C(self,1) once. Then stores f138,
 * shrinks the owned queue to f35 records when f35<f32 (free+malloc),
 * zeroes all f34 records with id -1 and clears f32. vt+5C is a borrowed
 * boundary: NULL is diagnosed only when that branch is reached. */
typedef int (*ps2_behavior_vt5C_t)(ps2_behavior_state_t *self, int32_t value);
int ps2_func_150F50(ps2_behavior_state_t *self, uint32_t value,
                    ps2_behavior_vt5C_t vt5C);
/* Original mode setter 14C7F0: stores f2E, copies the live owner's x/y into
 * f154/f158, then for mode3 with f44[0]==0x2BC or f44[2]==0x258 calls the
 * live vt+5C(self,1) BEFORE target cancellation 14BCE0. vt+5C is required
 * only on that branch. 1=completed, -1=diagnosed missing state/owner/vt5C. */
int ps2_func_14C7F0(ps2_behavior_state_t *self, uint8_t mode, ps2_behavior_vt5C_t vt5C);
/* Original target-class code145E30 (master id, unit class) -> 0..11 or0xFF. */
uint8_t ps2_func_145E30(int16_t master_id, int16_t unit_class);
/* Original order snapshot151490. A negative target id or a missing live
 * object in the owner's world returns0 without mutation. Otherwise stores
 * f68/f6A, the world timestamp (f70[0]), the copied origin (f70[1..3]),
 * f6C, 145E30 of the target master into f6E and the copied target position
 * (f70[4..6]); returns1. Positions are copied as three sequential floats.
 * -1 is a diagnosed missing owner/world. */
int ps2_func_151490(ps2_behavior_state_t *self, int16_t f68, int16_t f6A,
                    const float origin[3], int16_t target_id, const float target[3]);
/* Original14BEF0: tail call150F50(self, 0). */
int ps2_func_14BEF0(ps2_behavior_state_t *self, ps2_behavior_vt5C_t vt5C);

/* Original order-record push150920 into the owned 24-byte f3C array
 * (f31 used, f33 capacity bytes; growth by one record wraps like the byte).
 * Record: +0 issuer, +2 order, +4 word, +6 target (int16), +8..+14 floats.
 * front!=0 with existing records inserts at index0 (shifting through the
 * original +0x14 copy); otherwise appends. 1 stored, 0 allocation failure
 * (nothing stored, as in the original), -1 diagnosed invalid state. */
int ps2_func_150920(ps2_behavior_state_t *self, const float pos[4], int16_t issuer,
                    int16_t order, int16_t target, int32_t front, int16_t word);
/* Shared vt+5C of the common table4D79A0 and all twelve subtype tables:
 * 149E30. owner_1AC is the owner object's vt+0x1AC (197A90 in the TRIBE
 * unit/building tables 4DC670/4DC2D0, the empty 13B640 in 4D7230). */
typedef int (*ps2_behavior_owner_1AC_t)(struct ps2_object *owner);
int ps2_func_149E30(ps2_behavior_state_t *self, int32_t value,
                    ps2_behavior_owner_1AC_t owner_1AC);
/* Shared vt+D8 14CAC0 executing f3C[0] and removing record `index`.
 * Only the self-contained orders 0x2C2 (stop) and 0x2D8 are ported; empty
 * jump-table entries and orders outside 700..0x2DA give result 0 like the
 * original; every other order needs subtype vt slots and is diagnosed (-1). */
int ps2_func_14CAC0(ps2_behavior_state_t *self, uint8_t (*record)[24], int32_t index,
                    ps2_behavior_vt5C_t vt5C);
/* Shared vt+1C 147A50 (all thirteen behavior tables): AI/command order.
 * immediate=original t0 (b24); save=t1 (b25) pushes the current order
 * first, and is also the front flag of the queued (immediate==0) push;
 * word=original t2 stored at record+4. Returns1 handled,
 * 0 when the owner is dying (state>=3), -1 diagnosed. */
int ps2_func_147A50(ps2_behavior_state_t *self, int16_t issuer, int16_t order,
                    int16_t target, int32_t immediate, int32_t save, int16_t word,
                    const float pos[4], ps2_behavior_vt5C_t vt5C);

typedef struct ps2_behavior_slot {
    ps2_behavior_state_t *state;       /* original slot+00, borrowed common state */
    struct ps2_behavior_slot *next;   /* original slot+68, free-list link */
    float f20[3];                     /* kind3 local origin, original slot+20/24/28 */
    uint32_t f34;                     /* kind4 local word, original slot+34 */
} ps2_behavior_slot_t;

#ifdef _arch_dreamcast
enum { PS2_BEHAVIOR_SLOT_COUNT = 320 };
#else
enum { PS2_BEHAVIOR_SLOT_COUNT = 1260 };
#endif
typedef struct {
    ps2_behavior_slot_t slots[PS2_BEHAVIOR_SLOT_COUNT]; /* original DB3D70, stride488 */
    ps2_behavior_slot_t *free_head;   /* original gp-7360 */
    int32_t next;                     /* original gp-735C */
    uint32_t available;               /* original gp-7358, wrapping word */
} ps2_behavior_pool_t;

/* Original pool-lifetime view. Each slot must already reference its real
 * common state; these functions do not construct the eleven subtype
 * interfaces or replace their initialization/execution.
 * The verified pooled common vt+0C is146320. All other state is preserved.
 * 2C2C20 clears tags/counters and the point pool WITHOUT freeing live
 * payloads; use only after discarding references/cleaning live states.
 * 2C2C80 really cleans only nonzero tags, then clears every next link.
 * Allocation returns a borrowed slot, or NULL with diagnostics. */
int ps2_func_2C2C20(ps2_behavior_pool_t *pool, ps2_behavior_point_pool_t *points);
int ps2_func_2C2C80(ps2_behavior_pool_t *pool, ps2_path_pools_t *paths,
                    ps2_behavior_point_pool_t *points);
ps2_behavior_slot_t *ps2_func_2C2D20(ps2_behavior_pool_t *pool, int32_t kind);
int ps2_func_2C2DC0(ps2_behavior_pool_t *pool, ps2_behavior_slot_t *self,
                    ps2_path_pools_t *paths, ps2_behavior_point_pool_t *points);

/* Borrowed initialization view, not a constructed subtype or installed vtable.
 * payload is the original interface's local +08..+13: kind3 copies x/y/z,
 * kind4 clears the first word; other initializers preserve every byte.
 * Common buffers must be cleaned before reinitializing. */
typedef struct {
    ps2_behavior_state_t *state;
    uint8_t payload[12];
} ps2_behavior_interface_t;

int ps2_func_2CA9B0(ps2_behavior_interface_t *self, struct ps2_object *owner, int32_t count);
int ps2_func_2C4610(ps2_behavior_interface_t *self, struct ps2_object *owner, int32_t count);
int ps2_func_2C7FC0(ps2_behavior_interface_t *self, struct ps2_object *owner, int32_t count);
int ps2_func_2C3800(ps2_behavior_interface_t *self, struct ps2_object *owner, int32_t count);
int ps2_func_2C3FD0(ps2_behavior_interface_t *self, struct ps2_object *owner, int32_t count);
int ps2_func_2C6040(ps2_behavior_interface_t *self, struct ps2_object *owner, int32_t count);
int ps2_func_2C9DF0(ps2_behavior_interface_t *self, struct ps2_object *owner, int32_t count);
int ps2_func_2C8610(ps2_behavior_interface_t *self, struct ps2_object *owner, int32_t count);
int ps2_func_2C9810(ps2_behavior_interface_t *self, struct ps2_object *owner, int32_t count);
int ps2_func_2C72E0(ps2_behavior_interface_t *self, struct ps2_object *owner, int32_t count);
int ps2_func_2C7B60(ps2_behavior_interface_t *self, struct ps2_object *owner, int32_t count);
/* Tags >=11 are an original no-op, without touching owner or drawing RNG. */
int ps2_func_2C3040(ps2_behavior_interface_t *self, struct ps2_object *owner, int32_t count);

/* Original factory using borrowed, preconstructed common-state slots.
 * Frees prior C8 before selection; genuine no-behavior classes leave C8 NULL.
 * The pooled vt+08 target is2C3040, not an installed native vtable.
 * Partial initialization remains attached to C8 and returns a diagnosed -1.
 * No subtype execution, complete class or game-world construction is implied. */
int ps2_func_276D50(struct ps2_object *self, ps2_behavior_pool_t *pool,
                    ps2_path_pools_t *paths, ps2_behavior_point_pool_t *points);

#endif
