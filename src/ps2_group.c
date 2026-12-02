#include "ps2_group.h"

#include <stdio.h>
#include <string.h>
#include <math.h>

static int group_error(const char *message) {
    fprintf(stderr, "ps2 group: %s\n", message);
    return -1;
}

static int valid_registry(const ps2_group_view_t *view) {
    if(view == NULL || view->registry == NULL || view->registry->capacity <= 0 ||
       view->registry->capacity > PS2_OBJECT_REGISTRY_CAPACITY)
        return group_error("missing/invalid actual global object registry");
    return 1;
}

static int valid_ids(int16_t count, size_t capacity, const int32_t *ids) {
    if(count < 0 || (size_t)count > capacity || (count != 0 && ids == NULL))
        return group_error("invalid original member array extent");
    return 1;
}

int ps2_func_333B30(const ps2_group_view_t *view, int32_t id, ps2_group_t **result) {
    ps2_group_t *node;
    if(result == NULL)
        return group_error("missing func_333B30 output");
    *result = NULL;
    if(id == -1)
        return 1;
    if(view == NULL || view->sentinel == NULL)
        return group_error("missing actual world group sentinel");
    for(node = view->sentinel->next; node != view->sentinel; node = node->next) {
        if(node == NULL)
            return group_error("unterminated original world group list");
        if(node->id == id) {
            *result = node;
            break;
        }
    }
    return 1;
}

int32_t ps2_func_1C0440(const ps2_group_t *self, int32_t id) {
    int32_t i;
    if(self == NULL || valid_ids(self->count, self->capacity, self->ids) < 0) {
        group_error("invalid func_1C0440 group");
        return -2;
    }
    for(i = 0; i < self->count; ++i)
        if(self->ids[i] == id)
            return i;
    return -1;
}

int32_t ps2_func_1B12B0(const ps2_group_task_list_t *self, int32_t id) {
    if(self == NULL) {
        group_error("missing func_1B12B0 task list");
        return -2;
    }
    if(self->count <= 0)
        return -1;
    if((size_t)self->count > self->capacity || self->tasks == NULL) {
        group_error("invalid func_1B12B0 task record backing");
        return -2;
    }
    for(int32_t index = 0; index < self->count; ++index)
        if(self->tasks[index].id == id)
            return index;
    return -1;
}

int ps2_func_1B8C80(const ps2_group_t *self, int32_t id) {
    if(self == NULL)
        return group_error("missing func_1B8C80 group");
    if(self->tasks == NULL)
        return 0;
    int32_t index = ps2_func_1B12B0(self->tasks, id);
    if(index == -2)
        return -1;
    if(index == -1)
        return 0;
    return self->tasks->tasks[index].data[0x32 - sizeof(int32_t)] == 3;
}

int ps2_func_1B94D0(const ps2_group_t *self, int32_t id, int32_t *state) {
    if(state == NULL)
        return group_error("missing func_1B94D0 state output");
    int32_t index = ps2_func_1C0440(self, id);
    if(index == -2)
        return -1;
    if(index == -1) {
        *state = -1;
        return 1;
    }
    if(self->members == NULL)
        return group_error("missing func_1B94D0 member record backing");
    uint8_t value = self->members[index].f25;
    *state = value < 128 ? (int32_t)value : (int32_t)value - 256;
    return 1;
}

int ps2_func_1D8FD0(const ps2_group_t *self) {
    if(self == NULL)
        return group_error("missing func_1D8FD0 group");
    volatile float xx = self->f64 * self->f64;
    volatile float yy = self->f68 * self->f68;
    volatile float zz = self->f6C * self->f6C;
    volatile float xy = xx + yy;
    float length = sqrtf(xy + zz);
    return !(length <= 0.0f);
}

int32_t ps2_func_1B5EE0(const ps2_group_bucket_t *self, int32_t id) {
    int32_t i;
    if(self == NULL || valid_ids(self->count, self->capacity, self->ids) < 0) {
        group_error("invalid func_1B5EE0 bucket");
        return -2;
    }
    for(i = 0; i < self->count; ++i)
        if(self->ids[i] == id)
            return i;
    return -1;
}

int ps2_func_1B6A10(const ps2_group_buckets_t *self, int32_t kind,
                    ps2_group_bucket_t **result) {
    ps2_group_bucket_t *node;
    if(self == NULL || result == NULL)
        return group_error("invalid func_1B6A10 bucket list/output");
    *result = NULL;
    for(node = self->sentinel.next; node != &self->sentinel; node = node->next) {
        if(node == NULL)
            return group_error("unterminated original group bucket list");
        if(node->kind == kind) {
            *result = node;
            break;
        }
    }
    return 1;
}

int ps2_func_1B0AE0(const ps2_object_t *self, const ps2_object_t *other,
                    int32_t *kind) {
    const ps2_object_master_t *master;
    if(kind == NULL)
        return group_error("missing func_1B0AE0 output");
    *kind = -1;
    if(self == NULL)
        return 1;
    master = self->master;
    if(master == NULL)
        return group_error("missing original group-classification master");
    if(master->type == 70 && master->f160 > 0) {
        *kind = 3;
        return 1;
    }
    if(other != NULL && master->unit_class == 13) {
        if(self->owner == NULL)
            return group_error("missing original func_202B10 player");
        if(self->owner->resource_f00 == 0 &&
           (master->id == 35 || master->id == 422 || master->id == 548) &&
           other->pool_type == 80) {
            *kind = 0;
            return 1;
        }
    }
    switch(master->unit_class) {
        case 59: case 54: case 51: case 43: case 19: case 13:
        case 18: case 1: case 17: case 4: case 58:
            *kind = 3;
            break;
        case 55: case 44: case 36: case 23: case 26: case 0:
            *kind = 2;
            break;
        case 56: case 50: case 46: case 45: case 28: case 25: case 6:
            *kind = 1;
            break;
        case 47: case 35: case 12: case 57: case 24:
            *kind = 0;
            break;
        default:
            break;
    }
    return 1;
}

int ps2_func_1B64E0(ps2_group_bucket_t *self, const ps2_group_view_t *view) {
    int32_t i, unique = 0;
    ps2_group_workspace_t *scratch;
    if(self == NULL || valid_ids(self->count, self->capacity, self->ids) < 0 ||
       valid_registry(view) < 0 || view->workspace == NULL)
        return group_error("missing func_1B64E0 bucket/world/scratch");
    scratch = view->workspace;
    memset(scratch->counts, 0, PS2_GROUP_MASTER_SLOTS);
    for(i = 0; i < self->count; ++i) {
        ps2_object_t *object = ps2_func_332E60(view->registry, self->ids[i]);
        int32_t j;
        if(object == NULL)
            continue;
        if(object->master == NULL)
            return group_error("missing original member master in func_1B64E0");
        for(j = 0; j < unique; ++j)
            if(scratch->ids[j] == object->master->id)
                break;
        if(j < unique) {
            scratch->counts[j] = (uint8_t)(scratch->counts[j] + 1);
        } else {
            scratch->ids[unique] = object->master->id;
            scratch->counts[unique] = 1;
            /* The original appends its 51st distinct id before stopping,
             * but copies only the first50 slots to the bucket. */
            if(++unique >= 51)
                break;
        }
    }
    memcpy(self->master_ids, scratch->ids, sizeof(self->master_ids));
    memcpy(self->master_counts, scratch->counts, sizeof(self->master_counts));
    self->unique_count = unique;
    return 1;
}

int ps2_func_1B5E50(ps2_group_bucket_t *self, const ps2_group_view_t *view, int32_t id) {
    int32_t index = ps2_func_1B5EE0(self, id);
    if(index == -2)
        return -1;
    if(index == -1)
        return 0;
    for(; index < self->count - 1; ++index)
        self->ids[index] = self->ids[index + 1];
    self->ids[index] = -1;
    --self->count;
    return ps2_func_1B64E0(self, view);
}

int ps2_func_1B6830(ps2_group_buckets_t *self, const ps2_group_view_t *view, int32_t id) {
    ps2_object_t *object;
    ps2_group_bucket_t *bucket;
    int32_t kind;
    if(self == NULL || valid_registry(view) < 0)
        return group_error("missing func_1B6830 bucket list/world");
    object = ps2_func_332E60(view->registry, id);
    if(object == NULL) {
        for(bucket = self->sentinel.next; bucket != &self->sentinel; bucket = bucket->next) {
            int result;
            if(bucket == NULL)
                return group_error("unterminated original group bucket list");
            result = ps2_func_1B5E50(bucket, view, id);
            if(result != 0)
                return result;
        }
        return 0;
    }
    if(ps2_func_1B0AE0(object, NULL, &kind) < 0)
        return -1;
    if(kind == -1)
        return 0;
    if(ps2_func_1B6A10(self, kind, &bucket) < 0)
        return -1;
    return bucket == NULL ? 0 : ps2_func_1B5E50(bucket, view, id);
}

int ps2_func_1B8910(ps2_group_t *self, const ps2_group_view_t *view, int32_t id) {
    ps2_object_t *object;
    int32_t index = ps2_func_1C0440(self, id);
    ps2_group_member_t *last;
    if(index == -2)
        return -1;
    if(index == -1)
        return 0;
    if(valid_registry(view) < 0)
        return -1;
    object = ps2_func_332E60(view->registry, id);
    if(object != NULL && object->f64 == self->id) {
        if(view->leave_group == NULL)
            return group_error("actual object vt+23C not bound");
        if(view->leave_group(object) < 0)
            return -1;
        object->f64 = -1;
    }
    if(self->members == NULL)
        return group_error("missing original group member records");
    for(; index < self->count - 1; ++index) {
        self->ids[index] = self->ids[index + 1];
        self->members[index] = self->members[index + 1];
    }
    self->ids[self->count - 1] = -1;
    last = &self->members[self->count - 1];
    last->words[0] = UINT32_MAX;
    memset(&last->words[1], 0, 8 * sizeof(last->words[0]));
    last->f24 = 0;
    last->f25 = UINT8_MAX;
    last->f26 = 0;
    --self->count;
    if(ps2_func_1B6830(&self->buckets, view, id) < 0)
        return -1;
    self->flags |= UINT32_C(2);       /* original word4923B4 */
    return 1;
}

int ps2_group_leave_object(ps2_object_t *self) {
    if(self == NULL || self->vtable == NULL || self->vtable->leave_group == NULL)
        return group_error("actual object vt+23C not bound");
    if(self->vtable->leave_group(self) < 0)
        return -1;
    return 1;
}

int ps2_func_1520A0(ps2_object_t *self) {
    (void)self;
    return 1;
}
