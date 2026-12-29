#include "ps2_behavior.h"
#include "ps2_object.h"
#include "ps2_random.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

_Static_assert(sizeof(ps2_behavior_point_t) == 8, "behavior point size mismatch");
_Static_assert(sizeof(ps2_behavior_record_t) == 20, "behavior record size mismatch");
#if UINTPTR_MAX == UINT32_MAX
_Static_assert(sizeof(ps2_behavior_state_t) == 376, "behavior native state size mismatch");
#endif

static int behavior_error(const char *message) {
    fprintf(stderr, "ps2 behavior: %s\n", message);
    return -1;
}

int ps2_func_145DE0(ps2_behavior_point_pool_t *pool) {
    if(pool == NULL)
        return behavior_error("missing func_145DE0 point pool");
    memset(pool->points, 0, sizeof(pool->points));
    memset(pool->used, 0, sizeof(pool->used));
    return 1;
}

ps2_behavior_point_t *ps2_func_145D00(ps2_behavior_point_pool_t *pool, int32_t count) {
    int32_t index;
    if(pool == NULL) {
        behavior_error("missing func_145D00 point pool");
        return NULL;
    }
    index = ps2_func_1FC8C0(pool->used, sizeof(pool->used), count);
    return index < 0 ? NULL : &pool->points[index];
}

int ps2_func_145D50(ps2_behavior_point_pool_t *pool, ps2_behavior_point_t *point) {
    uintptr_t begin, address = (uintptr_t)point;
    size_t index;
    if(point == NULL)
        return 1;
    if(pool == NULL)
        return behavior_error("missing func_145D50 point pool");
    begin = (uintptr_t)pool->points;
    if(address < begin || address - begin >= sizeof(pool->points) ||
       (address - begin) % sizeof(*point) != 0)
        return behavior_error("foreign func_145D50 point");
    index = (address - begin) / sizeof(*point);
    pool->used[index / 8] &= (uint8_t)~(1u << (index % 8));
    return 1;
}

static void behavior_clear_path_fields(ps2_behavior_state_t *self) {
    self->f68 = self->f6A = self->f6C = -1;
    self->f6E = 255;
    memset(self->f70, 0, sizeof(self->f70));
}

int ps2_func_1460C0(ps2_behavior_state_t *self) {
    if(self == NULL)
        return behavior_error("invalid func_1460C0 state");
    behavior_clear_path_fields(self);
    self->fA4 = self->f90;
    self->fA8 = self->fAC = 0;
    self->fB0 = 10;
    return 1;
}

int ps2_func_14BE20(ps2_behavior_state_t *self) {
    uint32_t period, random;
    if(self == NULL)
        return behavior_error("invalid func_14BE20 state");
    period = self->f144;
    random = (uint32_t)ps2_func_1AAB30();
    if((period >> 1) == 0)
        return behavior_error("func_14BE20 original zero divisor");
    self->f140 = ((period * 3u) >> 2) + random % (period >> 1);
    return 1;
}

void ps2_func_147180(ps2_behavior_state_t *self, int16_t value) {
    self->f60[0] = self->f44[0];
    self->f44[0] = value;
}

void ps2_func_1471B0(ps2_behavior_state_t *self, int16_t value) {
    self->f60[1] = self->f44[2];
    self->f44[2] = value;
}

void ps2_func_14BD90(ps2_behavior_state_t *self, int16_t target_id, int16_t target_kind,
                     float x, float y, float z) {
    self->f60[2] = self->f44[3];
    self->f60[3] = self->f44[4];
    self->f44[3] = target_id;
    self->f44[4] = target_kind;
    self->f50[0] = x;
    self->f50[1] = y;
    self->f50[2] = z;
}

int ps2_func_14BD20(ps2_behavior_state_t *self, int16_t target_id,
                    float x, float y, float z) {
    const ps2_object_t *target;
    if(self == NULL)
        return behavior_error("invalid func_14BD20 state");
    self->f60[2] = self->f44[3];
    self->f60[3] = self->f44[4];
    self->f44[3] = target_id;
    self->f50[0] = x;
    self->f50[1] = y;
    self->f50[2] = z;
    if(self->owner == NULL || self->owner->owner == NULL ||
       self->owner->owner->registry == NULL)
        return behavior_error("missing func_14BD20 owner/registry");
    target = ps2_func_332E60(self->owner->owner->registry, target_id);
    if(target != NULL) {
        if(target->master == NULL)
            return behavior_error("missing func_14BD20 target master");
        self->f44[4] = target->master->unit_class;
    }
    return 1;
}

void ps2_func_14BCE0(ps2_behavior_state_t *self) {
    if(self->f44[3] == -1)
        return;
    self->f60[2] = self->f44[3];
    self->f60[3] = self->f44[4];
    self->f44[3] = -1;
    self->f44[4] = -1;
    self->f50[0] = -1.0f;
    self->f50[1] = -1.0f;
    self->f50[2] = -1.0f;
}

int32_t ps2_func_147170(const ps2_behavior_state_t *self) {
    return self->f44[0];
}

int32_t ps2_func_1471A0(const ps2_behavior_state_t *self) {
    return self->f44[2];
}

int32_t ps2_func_1471C0(const ps2_behavior_state_t *self) {
    return self->f44[3];
}

int32_t ps2_func_1471D0(const ps2_behavior_state_t *self) {
    return self->f44[4];
}

int32_t ps2_func_151220(const ps2_behavior_state_t *self) {
    return self->f164 != NULL;
}

int32_t ps2_func_151410(const ps2_behavior_state_t *self) {
    return self->f164 != NULL && (self->f164->f18 & UINT32_C(2)) != 0;
}

int ps2_func_151450(ps2_behavior_state_t *self, ps2_path_pools_t *paths) {
    if(self == NULL)
        return behavior_error("invalid func_151450 state");
    if(self->f164 != NULL) {
        if(ps2_func_1FC810(paths, self->f164) < 0)
            return -1;
        self->f164 = NULL;
    }
    self->f168 = 0;
    return 1;
}

static int16_t behavior_signed_half(uint32_t value) {
    uint16_t half = (uint16_t)value;
    int16_t result;
    memcpy(&result, &half, sizeof(result));
    return result;
}

static int32_t behavior_signed_word(uint32_t value) {
    int32_t result;
    memcpy(&result, &value, sizeof(result));
    return result;
}

int ps2_func_150CE0(ps2_behavior_state_t *self, int32_t sender, int32_t target,
                     int32_t event, int32_t value0, int32_t value1, int32_t value2) {
    ps2_behavior_record_t *record;
    int16_t fields[2];
    uint32_t words[3];
    if(self == NULL || self->f32 > self->f34 ||
       (self->f34 != 0 && self->f40 == NULL))
        return behavior_error("invalid func_150CE0 queue/storage");
    if(self->f32 == self->f34) {
        size_t count = (size_t)self->f34 + 1;
        ps2_behavior_record_t *records = calloc(count, sizeof(*records));
        if(records == NULL)
            return behavior_error("func_150CE0 queue allocation failed");
        for(size_t i = 0; i < count; ++i)
            records[i].id = -1;
        for(size_t i = 0; i < self->f32; ++i) {
            records[i].id = self->f40[i].id;
            memcpy(records[i].payload, self->f40[i].payload, 4);
            /* Original growth resets the padding at record+06/+07. */
            memcpy(records[i].payload + 6, self->f40[i].payload + 6, 12);
        }
        free(self->f40);
        self->f40 = records;
        self->f34 = (uint8_t)count;
    }
    record = &self->f40[self->f32];
    record->id = behavior_signed_half((uint32_t)sender);
    fields[0] = behavior_signed_half((uint32_t)target);
    fields[1] = behavior_signed_half((uint32_t)event);
    memcpy(record->payload, fields, sizeof(fields));
    words[0] = (uint32_t)value0;
    words[1] = (uint32_t)value1;
    words[2] = (uint32_t)value2;
    memcpy(record->payload + 6, words, sizeof(words));
    self->f32 = (uint8_t)(self->f32 + 1u);
    return 1;
}

int ps2_func_14C7F0(ps2_behavior_state_t *self, uint8_t mode, ps2_behavior_vt5C_t vt5C) {
    if(self == NULL || self->owner == NULL)
        return behavior_error("invalid func_14C7F0 state/owner");
    self->f2E = mode;
    self->f154 = self->owner->x;
    self->f158 = self->owner->y;
    if(self->f2E != 3 || (self->f44[0] != 0x2BC && self->f44[2] != 0x258))
        return 1;
    if(vt5C == NULL)
        return behavior_error("func_14C7F0 vt+5C not ported");
    if(vt5C(self, 1) < 0)
        return -1;
    ps2_func_14BCE0(self);
    return 1;
}

static void behavior_order_store(uint8_t *rec, const float pos[4], int16_t issuer,
                                 int16_t order, int16_t target, int16_t word) {
    memcpy(rec + 0, &issuer, 2);
    memcpy(rec + 2, &order, 2);
    memcpy(rec + 4, &word, 2);
    memcpy(rec + 6, &target, 2);
    memcpy(rec + 8, pos, 16);
}

int ps2_func_150920(ps2_behavior_state_t *self, const float pos[4], int16_t issuer,
                    int16_t order, int16_t target, int32_t front, int16_t word) {
    if(self == NULL || pos == NULL || (self->f31 != 0 && self->f3C == NULL))
        return behavior_error("invalid func_150920 state/orders");
    if(self->f33 == self->f31) {
        int32_t capacity = self->f33 + 1;
        uint8_t (*grown)[24] = malloc((size_t)capacity * sizeof(*grown));
        if(grown == NULL)
            return 0;
        for(int32_t i = 0; i < self->f31; ++i)
            memcpy(grown[i], self->f3C[i], 24);
        free(self->f3C);
        self->f3C = grown;
        self->f33 = (uint8_t)capacity;
    }
    if(front == 0 || self->f31 == 0) {
        behavior_order_store(self->f3C[self->f31], pos, issuer, order, target, word);
    } else {
        /* The original moves each record i to i+1 in ascending order, so
         * every slot after index0 receives a copy of the first record. */
        for(int32_t i = 0; i < self->f31; ++i)
            memcpy(self->f3C[i + 1], self->f3C[i], 24);
        behavior_order_store(self->f3C[0], pos, issuer, order, target, word);
    }
    ++self->f31;
    return 1;
}

int ps2_func_149E30(ps2_behavior_state_t *self, int32_t value,
                    ps2_behavior_owner_1AC_t owner_1AC) {
    if(self == NULL || self->owner == NULL || self->owner->master == NULL)
        return behavior_error("invalid func_149E30 state/owner");
    self->f60[1] = self->f44[2];
    if(value == 0 || self->f44[2] + 100 == self->f44[0] || self->f44[0] == 0x2C7) {
        self->f60[0] = self->f44[0];
        self->f44[0] = -1;
        self->f44[1] = -1;
        if(self->owner->master->unit_class != 0x12) {
            self->f154 = self->owner->x;
            self->f158 = self->owner->y;
        }
    }
    if(owner_1AC == NULL)
        return behavior_error("unbound func_149E30 owner vt+1AC");
    if(owner_1AC(self->owner) < 0)
        return -1;
    self->f44[2] = -1;
    return 1;
}

int ps2_func_14CAC0(ps2_behavior_state_t *self, uint8_t (*record)[24], int32_t index,
                    ps2_behavior_vt5C_t vt5C) {
    int16_t order, word;
    int handled = 0;
    if(self == NULL || record == NULL)
        return behavior_error("invalid func_14CAC0 state/record");
    memcpy(&order, record[0] + 2, 2);
    memcpy(&word, record[0] + 4, 2);
    switch(order) {
    case 0x2C2:
        ps2_func_14BCE0(self);
        if(vt5C == NULL)
            return behavior_error("func_14CAC0 vt+5C not bound");
        if(vt5C(self, 1) < 0)
            return -1;
        handled = 1;
        break;
    case 0x2C7: case 0x2C4: case 0x2CB: case 0x2CC: case 0x2CF: case 0x2D0:
    case 0x2D5: case 0x2D6: case 0x2D7:
        break; /* original jump-table entries 14CE60/14CE80: no handler */
    case 0x2D8:
        self->f44[2] = 0x274;
        self->f44[0] = 0x2D8;
        handled = 1;
        break;
    default: {
        char message[64];
        if(order < 700 || order > 0x2DA)
            break; /* outside the original jump table: result 0 */
        snprintf(message, sizeof message, "func_14CAC0 order 0x%X subtype vt not ported",
                 (unsigned)(uint16_t)order);
        return behavior_error(message);
    }
    }
    if(handled) {
        if(order == 0x2C2) {
            self->f44[0] = -1;
            self->f44[1] = -1;
        } else {
            self->f44[0] = order;
            self->f44[1] = word;
        }
    }
    if(index >= 0 && index < self->f31 && self->f3C != NULL) {
        /* The original shift copies +0..+0x13 only; +0x14 keeps its value. */
        for(; index < self->f31 - 1; ++index)
            memcpy(self->f3C[index], self->f3C[index + 1], 0x14);
        --self->f31;
    }
    return 1;
}

int ps2_func_147A50(ps2_behavior_state_t *self, int16_t issuer, int16_t order,
                    int16_t target, int32_t immediate, int32_t save, int16_t word,
                    const float pos[4], ps2_behavior_vt5C_t vt5C) {
    if(self == NULL || self->owner == NULL || pos == NULL)
        return behavior_error("invalid func_147A50 state/owner");
    if(self->owner->state >= 3)
        return 0;
    if(immediate == 0)
        return ps2_func_150920(self, pos, issuer, order, target, save, word) < 0 ? -1 : 1;
    if(save == 1) {
        float current[4] = {self->f50[0], self->f50[1], self->f50[2], self->f5C};
        if(ps2_func_150920(self, current, (int16_t)self->owner->id, self->f44[0],
                           self->f44[3], 1, self->f44[1]) < 0)
            return -1;
    }
    if(ps2_func_150920(self, pos, issuer, order, target, 1, word) < 0)
        return -1;
    if(order != 0x2D9) {
        ps2_func_14BCE0(self);
        if(vt5C == NULL)
            return behavior_error("func_147A50 vt+5C not bound");
        if(vt5C(self, 1) < 0)
            return -1;
    }
    if(ps2_func_150F50(self, 0, vt5C) < 0)
        return -1;
    return ps2_func_14CAC0(self, self->f3C, 0, vt5C) < 0 ? -1 : 1;
}

int ps2_func_150F50(ps2_behavior_state_t *self, uint32_t value,
                    ps2_behavior_vt5C_t vt5C) {
    int32_t count, i;
    if(self == NULL || (self->f32 != 0 && self->f40 == NULL))
        return behavior_error("invalid func_150F50 state/queue");
    count = self->f32;
    for(i = 0; i < count; ++i) {
        const ps2_behavior_record_t *record = &self->f40[i];
        int16_t event;
        int32_t target;
        memcpy(&event, record->payload + 2, sizeof(event));
        if(event != 0x1FA)
            continue;
        memcpy(&target, record->payload + 6, sizeof(target));
        /* Original tests: target!=0x262, or f44[2] is 0x262/0x268. */
        if(target == 0x262 && self->f44[2] != 0x262 && self->f44[2] != 0x268)
            continue;
        if(self->f44[0] != -1 || self->f44[2] != target)
            continue;
        ps2_func_14BCE0(self);
        if(vt5C == NULL)
            return behavior_error("func_150F50 vt+5C not ported");
        if(vt5C(self, 1) < 0)
            return -1;
        break;
    }
    self->f138 = value;
    if(self->f35 < self->f32) {
        free(self->f40);
        self->f40 = NULL;
        self->f34 = self->f35;
        if(self->f34 != 0) {
            self->f40 = malloc((size_t)self->f34 * sizeof(*self->f40));
            if(self->f40 == NULL)
                return behavior_error("func_150F50 queue allocation failed");
        }
    }
    if(self->f34 != 0) {
        if(self->f40 == NULL)
            return behavior_error("func_150F50 queue storage missing");
        memset(self->f40, 0, (size_t)self->f34 * sizeof(*self->f40));
        for(i = 0; i < self->f34; ++i)
            self->f40[i].id = -1;
    }
    self->f32 = 0;
    return 1;
}

int ps2_func_147BD0(ps2_behavior_state_t *self, int32_t sender, int32_t target,
                     int32_t event, int32_t value0, int32_t value1, int32_t value2) {
    int16_t event_id = behavior_signed_half((uint32_t)event);
    if(self == NULL || self->owner == NULL)
        return behavior_error("invalid func_147BD0 state/owner");
    if(self->owner->state != 2)
        return 0;
    if(event_id == 699) {
        int32_t count = behavior_signed_word(self->fA8);
        int32_t capacity = behavior_signed_word(self->fB0);
        int16_t sender_id = behavior_signed_half((uint32_t)sender);
        int found = 0;
        if(count > 0 && capacity > 0) {
            if(self->fA4 == NULL)
                return behavior_error("missing func_147BD0 blocked-id storage");
            for(int32_t i = 0; i < count && i < capacity; ++i) {
                int16_t id;
                memcpy(&id, (const uint8_t *)self->fA4 + (size_t)i * sizeof(id), sizeof(id));
                if(id == sender_id) {
                    found = 1;
                    break;
                }
            }
        }
        if(!found)
            return 0;
    }
    if(event_id == 507 && value0 != self->f44[2])
        return 0;
    if(event_id == 506 && value0 == 610 && self->f44[2] != 610 && self->f44[2] != 616)
        return 1;
    return ps2_func_150CE0(self, sender, target, event, value0, value1, value2);
}

int ps2_func_14BE80(ps2_behavior_state_t *self, uint32_t period) {
    uint32_t random;
    if(self == NULL)
        return behavior_error("invalid func_14BE80 state");
    if(period < 1000)
        period = 1000;
    random = (uint32_t)ps2_func_1AAB30();
    self->f16C = ((period * 3u) >> 2) + random % (period >> 1);
    return 1;
}

int ps2_func_146140(ps2_behavior_state_t *self, struct ps2_object *owner, int32_t count) {
    if(self == NULL)
        return behavior_error("invalid func_146140 state");
    self->owner = owner;
    self->f31 = self->f32 = 0;
    self->f33 = self->f34 = self->f35 = (uint8_t)count;
    for(size_t i = 0; i < 6; ++i)
        self->f44[i] = -1;
    for(size_t i = 0; i < 3; ++i)
        self->f50[i] = -1.0f;
    for(size_t i = 0; i < 4; ++i)
        self->f60[i] = -1;
    self->f5C = 2.0f;
    self->f138 = self->f13C = self->f148 = self->f14C = self->f134 = 0;
    self->f144 = 3000;
    self->f150 = 1000;
    memset(self->f04, 0, sizeof(self->f04));
    self->f2C = self->f2D = 0;
    self->f2E = 3;
    if(owner == NULL)
        return behavior_error("missing func_146140 owner");
    self->f154 = owner->x;
    self->f158 = owner->y;
    self->f15C = 0;
    self->f2F = 0;
    self->f160 = -1;
    self->f164 = NULL;
    self->f168 = 0;
    self->f8C = (uint32_t)ps2_func_1AAB30() % 500u;
    self->f172 = self->f173 = 0;
    self->f174 = NULL;
    self->f170 = -1;
    self->f30 = 0;
    self->f3C = malloc((size_t)self->f33 * sizeof(*self->f3C));
    if(self->f3C == NULL && self->f33 != 0)
        return behavior_error("func_146140 first buffer allocation failed");
    self->f40 = malloc((size_t)self->f34 * sizeof(*self->f40));
    if(self->f40 == NULL && self->f34 != 0)
        return behavior_error("func_146140 second buffer allocation failed");
    if(self->f34 != 0)
        memset(self->f40, 0, (size_t)self->f34 * sizeof(*self->f40));
    for(size_t i = 0; i < self->f34; ++i)
        self->f40[i].id = -1;
    if(ps2_func_14BE20(self) < 0)
        return -1;
    return ps2_func_14BE80(self, 1000);
}

int ps2_func_146320(ps2_behavior_state_t *self, ps2_path_pools_t *paths,
                    ps2_behavior_point_pool_t *points) {
    if(self == NULL)
        return behavior_error("invalid func_146320 state");
    free(self->f3C);
    self->f3C = NULL;
    free(self->f40);
    self->f40 = NULL;
    if(self->f164 != NULL) {
        if(ps2_func_1FC810(paths, self->f164) < 0)
            return -1;
        self->f164 = NULL;
    }
    if(self->f174 != NULL) {
        for(size_t i = 0; i < self->f173; ++i)
            if(ps2_func_145D50(points, self->f174 + i) < 0)
                return -1;
        self->f174 = NULL;
    }
    self->f172 = self->f173 = 0;
    behavior_clear_path_fields(self);
    self->owner = NULL;
    return 1;
}

int ps2_func_2C2C20(ps2_behavior_pool_t *pool, ps2_behavior_point_pool_t *points) {
    if(pool == NULL)
        return behavior_error("missing func_2C2C20 pool");
    pool->available = PS2_BEHAVIOR_SLOT_COUNT;
    pool->next = 0;
    pool->free_head = NULL;
    for(size_t i = 0; i < PS2_BEHAVIOR_SLOT_COUNT; ++i) {
        if(pool->slots[i].state == NULL)
            return behavior_error("missing func_2C2C20 common state");
        pool->slots[i].state->f2B = 0;
    }
    return ps2_func_145DE0(points);
}

ps2_behavior_slot_t *ps2_func_2C2D20(ps2_behavior_pool_t *pool, int32_t kind) {
    ps2_behavior_slot_t *slot;
    if(pool == NULL) {
        behavior_error("missing func_2C2D20 pool");
        return NULL;
    }
    if(pool->free_head != NULL) {
        slot = pool->free_head;
        pool->free_head = slot->next;
    } else {
        if(pool->next < 0 || pool->next >= PS2_BEHAVIOR_SLOT_COUNT) {
            behavior_error("func_2C2D20 original pool exhausted or invalid cursor");
            return NULL;
        }
        slot = &pool->slots[pool->next++];
    }
    if(slot->state == NULL) {
        behavior_error("missing func_2C2D20 common state");
        return NULL;
    }
    /* 146320 already freed what the previous owner had; clear the rest, so a
     * saved game does not carry it. */
    memset(slot->state, 0, sizeof(*slot->state));
    memset(slot->f20, 0, sizeof(slot->f20));
    slot->f34 = 0;
    slot->state->f2B = (uint8_t)kind;
    slot->next = NULL;
    pool->available--;
    return slot;
}

int ps2_func_2C2DC0(ps2_behavior_pool_t *pool, ps2_behavior_slot_t *self,
                    ps2_path_pools_t *paths, ps2_behavior_point_pool_t *points) {
    if(self == NULL)
        return 1;
    if(ps2_func_146320(self->state, paths, points) < 0)
        return -1;
    self->state->f2B = 0;
    if(pool == NULL)
        return behavior_error("missing func_2C2DC0 pool");
    self->next = pool->free_head;
    pool->free_head = self;
    pool->available++;
    return 1;
}

int ps2_func_2C2C80(ps2_behavior_pool_t *pool, ps2_path_pools_t *paths,
                    ps2_behavior_point_pool_t *points) {
    if(pool == NULL)
        return behavior_error("missing func_2C2C80 pool");
    pool->next = 0;
    pool->free_head = NULL;
    pool->available = PS2_BEHAVIOR_SLOT_COUNT;
    for(size_t i = 0; i < PS2_BEHAVIOR_SLOT_COUNT; ++i) {
        ps2_behavior_slot_t *slot = &pool->slots[i];
        if(slot->state == NULL)
            return behavior_error("missing func_2C2C80 common state");
        if(slot->state->f2B != 0) {
            if(ps2_func_146320(slot->state, paths, points) < 0)
                return -1;
            slot->state->f2B = 0;
        }
        slot->next = NULL;
    }
    return 1;
}

static int behavior_initialize_subtype(ps2_behavior_interface_t *self,
                                        struct ps2_object *owner, int32_t count,
                                        unsigned kind) {
    static const uint8_t lists[][39] = {
        {0, 3, 4, 26, 24, 6, 35, 25, 17, 12, 23, 36, 28, 18, 13, 27, 22, 20, 2, 21,
         44, 46, 43, 45, 47, 50, 51, 53, 54, 55, 56, 57, 19, 59, 52, 49, 39, 42},
        {3, 7, 8, 9, 10, 15, 17, 18, 32, 33, 27, 49, 39, 52, 58, 0, 4, 26, 24, 6,
         35, 25, 12, 23, 36, 28, 22, 44, 46, 45, 47, 50, 52, 55, 56, 57, 19},
        {3, 22, 20, 2, 21, 5, 31, 33, 53, 52, 27, 39, 49},
        {0, 4, 26, 24, 6, 25, 17, 10, 12, 35, 23, 36, 28, 18, 13, 44, 46, 43, 45, 47,
         50, 51, 54, 55, 56, 57, 19, 59},
        {4, 0, 26, 24, 6, 25, 12, 35, 23, 36, 28, 44, 46, 45, 50, 56, 57, 9},
        {3, 0, 4, 26, 24, 6, 25, 17, 10, 12, 35, 23, 36, 28, 18, 13, 44, 46, 43, 45,
         47, 50, 51, 54, 55, 56, 57, 19, 52, 42},
        {0, 3, 4, 26, 24, 6, 35, 25, 17, 12, 23, 36, 28, 18, 13, 27, 22, 20, 2, 21,
         44, 46, 43, 45, 47, 50, 51, 52, 53, 54, 55, 39, 56, 57, 19, 59, 39, 49, 42},
        {0, 3, 4, 26, 24, 6, 35, 25, 17, 12, 23, 36, 28, 18, 13, 27, 22, 20, 2, 21,
         44, 46, 43, 45, 47, 50, 51, 52, 53, 54, 55, 39, 56, 57, 19, 59, 49, 42},
        {0, 3, 4, 26, 24, 6, 35, 25, 17, 12, 23, 36, 28, 18, 13, 27, 22, 20, 2, 21,
         44, 46, 43, 45, 47, 50, 51, 52, 53, 54, 55, 39, 56, 57, 19, 59, 49, 10, 42},
        {3, 17, 18, 52, 19},
        {3, 22, 20, 2, 21, 53, 52, 27, 39, 49}
    };
    static const uint8_t lengths[] = {38, 37, 13, 28, 18, 30, 39, 38, 39, 5, 10};
    ps2_behavior_state_t *state;
    const ps2_object_master_t *master;
    int32_t player_kind = 0;
    if(self == NULL)
        return behavior_error("missing subtype initialization interface");
    state = self->state;
    if(ps2_func_146140(state, owner, count) < 0)
        return -1;
    master = owner->master;
    if((kind == 3 || kind == 6 || kind == 7 || kind == 9) && master == NULL)
        return behavior_error("missing subtype initialization master");
    if(kind == 6 || kind == 7) {
        if(owner->owner == NULL)
            return behavior_error("missing subtype initialization player");
        player_kind = owner->owner->resource_f00; /* original202B10 */
    }
    memcpy(state->f04, lists[kind], sizeof(state->f04));
    state->f2C = lengths[kind];
    switch(kind) {
        case 3:
            state->f144 = 4000;
            if(ps2_func_14BE20(state) < 0)
                return -1;
            memcpy(self->payload, &owner->x, sizeof(float));
            memcpy(self->payload + 4, &owner->y, sizeof(float));
            memcpy(self->payload + 8, &owner->z, sizeof(float));
            if(master->unit_class == 59)
                state->f2E = 0;
            break;
        case 4:
            state->f2E = 0;
            state->f144 = 6000;
            if(ps2_func_14BE20(state) < 0)
                return -1;
            memset(self->payload, 0, 4);
            break;
        case 5:
            state->f2E = 1;
            state->f144 = 500; /* Original does not resample f140 here. */
            break;
        case 6:
            state->f2E = player_kind != 0 ||
                master->unit_class == 54 || master->unit_class == 51 ||
                master->id == 279 || master->id == 542 ? 0 : 1;
            state->f144 = 1000;
            if(ps2_func_14BE20(state) < 0)
                return -1;
            break;
        case 7:
            if(player_kind == 1) {
                state->f2C = 39;
                state->f04[38] = 10;
            }
            state->f144 = 1500;
            if(ps2_func_14BE20(state) < 0)
                return -1;
            if(player_kind == 0 && master->unit_class == 47 && master->base_id != 546)
                state->f2E = 2;
            else if(player_kind == 0 && (master->id == 527 || master->id == 528))
                state->f2E = 3;
            else
                state->f2E = master->f160 != 0 ? 1 : 0;
            break;
        case 8:
            state->f2E = 0;
            state->f144 = 1000;
            if(ps2_func_14BE20(state) < 0)
                return -1;
            break;
        case 9:
            if(master->unit_class == 2) {
                static const uint8_t class2[] = {3, 22, 20, 2, 21, 53, 52};
                memcpy(state->f04, class2, sizeof(class2));
                state->f2C = sizeof(class2);
            }
            state->f2E = 0;
            break;
        default:
            state->f2E = 0;
            break;
    }
    return 1;
}

int ps2_func_2CA9B0(ps2_behavior_interface_t *self, struct ps2_object *owner, int32_t count) {
    return behavior_initialize_subtype(self, owner, count, 0);
}

int ps2_func_2C4610(ps2_behavior_interface_t *self, struct ps2_object *owner, int32_t count) {
    return behavior_initialize_subtype(self, owner, count, 1);
}

int ps2_func_2C7FC0(ps2_behavior_interface_t *self, struct ps2_object *owner, int32_t count) {
    return behavior_initialize_subtype(self, owner, count, 2);
}

int ps2_func_2C3800(ps2_behavior_interface_t *self, struct ps2_object *owner, int32_t count) {
    return behavior_initialize_subtype(self, owner, count, 3);
}

int ps2_func_2C3FD0(ps2_behavior_interface_t *self, struct ps2_object *owner, int32_t count) {
    return behavior_initialize_subtype(self, owner, count, 4);
}

int ps2_func_2C6040(ps2_behavior_interface_t *self, struct ps2_object *owner, int32_t count) {
    return behavior_initialize_subtype(self, owner, count, 5);
}

int ps2_func_2C9DF0(ps2_behavior_interface_t *self, struct ps2_object *owner, int32_t count) {
    return behavior_initialize_subtype(self, owner, count, 6);
}

int ps2_func_2C8610(ps2_behavior_interface_t *self, struct ps2_object *owner, int32_t count) {
    return behavior_initialize_subtype(self, owner, count, 7);
}

int ps2_func_2C9810(ps2_behavior_interface_t *self, struct ps2_object *owner, int32_t count) {
    return behavior_initialize_subtype(self, owner, count, 8);
}

int ps2_func_2C72E0(ps2_behavior_interface_t *self, struct ps2_object *owner, int32_t count) {
    return behavior_initialize_subtype(self, owner, count, 9);
}

int ps2_func_2C7B60(ps2_behavior_interface_t *self, struct ps2_object *owner, int32_t count) {
    return behavior_initialize_subtype(self, owner, count, 10);
}

int ps2_func_2C3040(ps2_behavior_interface_t *self, struct ps2_object *owner, int32_t count) {
    if(self == NULL || self->state == NULL)
        return behavior_error("missing func_2C3040 interface or common state");
    if(self->state->f2B >= 11)
        return 1;
    return behavior_initialize_subtype(self, owner, count, self->state->f2B);
}

int ps2_func_276D50(struct ps2_object *self, ps2_behavior_pool_t *pool,
                    ps2_path_pools_t *paths, ps2_behavior_point_pool_t *points) {
    const ps2_object_master_t *master;
    ps2_behavior_slot_t *slot;
    ps2_behavior_interface_t interface;
    unsigned kind;
    int result;
    if(self == NULL)
        return behavior_error("missing func_276D50 object");
    if(self->fC8 != NULL) {
        if(ps2_func_2C2DC0(pool, self->fC8, paths, points) < 0)
            return -1;
        self->fC8 = NULL;
    }
    master = self->master;
    if(master == NULL)
        return behavior_error("missing func_276D50 master");
    if(master->unit_class == 54 || master->unit_class == 51 ||
       master->id == 35 || master->id == 422 || master->id == 548 ||
       master->id == 550 || master->id == 588 || master->id == 36 ||
       master->id == 279 || master->id == 280 || master->id == 542) {
        kind = 6;
    } else {
        switch(master->unit_class) {
            case 58: case 34: case 33: case 32: case 31: case 30: case 29:
            case 16: case 15: case 14: case 11: case 8: case 7: case 5: case 1:
                return 1;
            case 49: case 52: case 39: case 27: case 3:
                kind = master->unit_class == 52 || master->f158 >= 0 ? 8 : 0;
                break;
            case 20:
                kind = 10;
                break;
            case 19: case 2:
                kind = 9;
                break;
            case 21:
                kind = 2;
                break;
            case 10:
                kind = 4;
                break;
            case 59: case 9:
                kind = 3;
                break;
            case 53: case 43: case 18:
                kind = 5;
                break;
            case 4:
                kind = 1;
                break;
            default:
                kind = 7;
                break;
        }
    }
    slot = ps2_func_2C2D20(pool, (int32_t)kind);
    if(slot == NULL)
        return -1;
    interface.state = slot->state;
    memset(interface.payload, 0, sizeof(interface.payload));
    if(kind == 3)
        memcpy(interface.payload, slot->f20, sizeof(slot->f20));
    else if(kind == 4)
        memcpy(interface.payload, &slot->f34, sizeof(slot->f34));
    result = ps2_func_2C3040(&interface, self, 2);
    if(kind == 3)
        memcpy(slot->f20, interface.payload, sizeof(slot->f20));
    else if(kind == 4)
        memcpy(&slot->f34, interface.payload, sizeof(slot->f34));
    self->fC8 = slot;
    return result;
}

uint8_t ps2_func_145E30(int16_t master_id, int16_t unit_class) {
    switch(unit_class) {
    case 0x15: case 2: return 11;
    case 0x14: return 10;
    case 0x35: case 0x16: return 9;
    case 0x2B: case 0x12: case 0x11: return 8;
    case 0x3B: case 0x3A: case 0x13: case 4: return 7;
    case 0x37: case 0xD:
        return master_id == 0x23 || master_id == 0x1A6 || master_id == 0x224 ? 5 : 6;
    case 0x2C: case 0x24: case 0x17: case 0x1A: case 0:
        return (uint32_t)(master_id - 6) < 2 ? 4 : 3;
    case 0x2E: case 0x1C: return 2;
    case 0x32: case 0x39: case 0x38: case 0x2F: case 0x2D: case 0x23: case 0xC: case 0x18: case 6:
        return 1;
    case 0x36: case 0x34: case 0x33: case 0x31: case 0x1B: case 3: case 0x27:
        return 0;
    default:
        return 0xFF;
    }
}

int ps2_func_151490(ps2_behavior_state_t *self, int16_t f68, int16_t f6A,
                    const float origin[3], int16_t target_id, const float target[3]) {
    float p[3], q[3];
    const ps2_object_registry_t *world;
    ps2_object_t *object;
    if(self == NULL || origin == NULL || target == NULL)
        return behavior_error("missing func_151490 original state/positions");
    memcpy(p, origin, sizeof p);
    memcpy(q, target, sizeof q);
    if(target_id < 0)
        return 0;
    if(self->owner == NULL || self->owner->owner == NULL || self->owner->owner->registry == NULL)
        return behavior_error("missing func_151490 original owner world");
    world = self->owner->owner->registry;
    object = ps2_func_332E60(world, target_id);
    if(object == NULL)
        return 0;
    if(object->master == NULL)
        return behavior_error("missing func_151490 target master");
    self->f68 = f68;
    self->f6A = f6A;
    self->f70[0] = (uint32_t)world->timestamp;
    memcpy(&self->f70[1], p, sizeof p);
    self->f6C = target_id;
    self->f6E = ps2_func_145E30(object->master->id, object->master->unit_class);
    memcpy(&self->f70[4], q, sizeof q);
    return 1;
}

int ps2_func_14BEF0(ps2_behavior_state_t *self, ps2_behavior_vt5C_t vt5C) {
    return ps2_func_150F50(self, 0, vt5C);
}
