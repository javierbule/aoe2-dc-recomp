#ifndef PS2_TRACKER_H
#define PS2_TRACKER_H

#include "ps2_object.h"

#include <stddef.h>
#include <stdint.h>

/* Original per-player visible-object tracker (global gp-0x72B0, built by
 * 3273E0(self, players, classes) with +18=players, +1C=classes+1, +00 a
 * per-player array of class lists, each list a 350-entry (0xAF0) pool, and
 * +20 a 32x32 range table used by the 327A30 query). Entries are the
 * 8-byte records each object references through its +D0 slots: the owner
 * change (6663) and tile update (2472) paths patch bytes5/6/7 of them. */
typedef struct {
    int32_t id;       /* entry+0, object id (sign-extended int16) */
    uint8_t los;      /* entry+4, object+C7 low byte */
    uint8_t owner;    /* entry+5, owner player+BA0 low byte */
    uint8_t x, y;     /* entry+6/+7, tile low bytes */
} ps2_tracker_entry_t;

typedef struct {
    ps2_tracker_entry_t *entries; /* list+0 */
    int16_t capacity;             /* list+4, 350 by 3273E0 */
    int16_t count;                /* list+6 */
} ps2_tracker_list_t;

typedef struct ps2_tracker {
    ps2_tracker_list_t **players; /* +00, players[player][class] */
    int32_t player_count;         /* +18 */
    int32_t class_count;          /* +1C */
} ps2_tracker_t;

/* Complete original 3278E0. Does nothing unless class < +1C (signed).
 * For each player bit below +18 while the 16-bit changed mask
 * (old_mask^new_mask)&0xFFFF is nonzero: a changed bit set in new_mask
 * appends {id, los, owner, x, y} to players[bit][class] and stores the
 * entry in records[bit]; otherwise the list's last entry is moved over
 * records[bit] (patching the moved object's +D0 slot through the world
 * object table at gp-0x72B4 = world+B0 when present), records[bit] is
 * cleared and the count decremented. Returns 1, or diagnosed -1 where the
 * original would access invalid memory (negative class, NULL lists or
 * records, full/empty list, record outside its list, moved id outside the
 * registry), preserving earlier mutations. */
int ps2_func_3278E0(ps2_tracker_t *self, const ps2_object_registry_t *world,
                    int32_t id, int32_t owner, int32_t x, int32_t y,
                    uint8_t los, int32_t class_index, uint32_t old_mask,
                    uint32_t new_mask, uint8_t **records, size_t record_count);

#endif
