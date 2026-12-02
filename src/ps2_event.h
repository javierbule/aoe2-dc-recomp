#ifndef AOE2DC_PS2_EVENT_H
#define AOE2DC_PS2_EVENT_H

#include <stddef.h>
#include <stdint.h>

typedef struct ps2_event ps2_event_t;
struct ps2_event {
    uint8_t kind, reserved[3];       /* original event+00..03 */
    int32_t gate;                    /* +04 */
    uint32_t timestamp;              /* +08; zero marks a free slot */
    float x, y, value;               /* +0C/+10/+14 */
    ps2_event_t *next;               /* +18; original record stride28 */
};

enum { PS2_EVENT_POOL_COUNT = 36 };

/* Borrowed live fields, NOT a player class or a PS2 memory layout.
 * head is actual owner+1E0, pool owner+1E4 (36 records), gate owner+5DC;
 * world_time is actual global game+404 -> world+18. Nothing is allocated,
 * freed or owned here. Storage and links must remain live during a call.
 * A zero timestamp can make an already linked record allocatable: retain
 * the original behavior rather than silently repairing its pool/list. */
typedef struct {
    ps2_event_t **head;
    ps2_event_t *pool;
    size_t pool_capacity;
    const int32_t *gate;
    const uint32_t *world_time;
} ps2_event_view_t;

/* Complete 27B6B0: first slot with timestamp==0, NOT gate==0.
 * 1=checked result (NULL means exhausted), -1=diagnosed native input error. */
int ps2_func_27B6B0(const ps2_event_view_t *view, ps2_event_t **result);

/* Complete 27B700: 1=inserted/processed (even if 27B950 rejects the new
 * record), 0=gate<=0 or exhausted, -1=diagnosed native error.
 * Only low8 kind11 calls27B950: the kind12 BEQ at27B7C4 targets27B7EC,
 * bypassing that call. kind truncates to low8; argument uses the unsigned
 * shift/OR/float/double sequence, not a direct uint32 cast.
 * Missing world time is only an error when insertion reaches that read.
 * Errors preserve preceding writes; there is no rollback. */
int ps2_func_27B700(const ps2_event_view_t *view, uint32_t kind,
                    float x, float y, uint32_t argument);

/* Complete 27B950: writes value=1; with >=4 kind11 records, examines only
 * the first three kind11 records and removes the one with greatest
 * positive (event.y - candidate.y), or removes event when none qualifies.
 * 1=retained event, 0=rejected event, -1=diagnosed native input error.
 * List links must reference this pool and terminate in at most36 nodes.
 * Native IEEE float32 arithmetic is not an EE exceptional-FPU emulator. */
int ps2_func_27B950(const ps2_event_view_t *view, ps2_event_t *event);

#endif
