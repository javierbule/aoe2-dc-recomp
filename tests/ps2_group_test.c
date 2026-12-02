#include "ps2_group.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int calls;
static int leave_group(ps2_object_t *object) {
    assert(object->f64 == 42);
    ++calls;
    return 1;
}

static int fail_leave_group(ps2_object_t *object) {
    (void)object;
    ++calls;
    return -1;
}

static void empty_buckets(ps2_group_buckets_t *list) {
    list->count = 0;
    list->sentinel.next = list->sentinel.prev = &list->sentinel;
}

static void append_bucket(ps2_group_buckets_t *list, ps2_group_bucket_t *bucket) {
    bucket->next = &list->sentinel;
    bucket->prev = list->sentinel.prev;
    bucket->prev->next = bucket;
    list->sentinel.prev = bucket;
    ++list->count;
}

static void test_search_and_classification(void) {
    ps2_group_t sentinel = {0}, first = {0}, second = {0}, *found;
    ps2_group_view_t view = {.sentinel = &sentinel};
    ps2_object_master_t master = {.unit_class = 13, .id = 35};
    ps2_object_player_t player = {0};
    ps2_object_t object = {.master = &master, .owner = &player};
    ps2_object_t other = {.pool_type = 80};
    int32_t kind, ids[] = {7, 7, -1};
    sentinel.next = &first;
    first.next = &second;
    second.next = &sentinel;
    first.id = second.id = 42;
    first.ids = ids;
    first.count = first.capacity = 3;
    assert(ps2_func_333B30(NULL, -1, &found) == 1 && found == NULL);
    assert(ps2_func_333B30(&view, 42, &found) == 1 && found == &first);
    assert(ps2_func_333B30(&view, 41, &found) == 1 && found == NULL);
    assert(ps2_func_1C0440(&first, 7) == 0);
    assert(ps2_func_1C0440(&first, -1) == 2);
    assert(ps2_func_1C0440(&first, 8) == -1);
    assert(ps2_func_1B0AE0(&object, &other, &kind) == 1 && kind == 0);
    player.resource_f00 = 1;
    assert(ps2_func_1B0AE0(&object, &other, &kind) == 1 && kind == 3);
    player.resource_f00 = 0;
    master.id = 422;
    assert(ps2_func_1B0AE0(&object, &other, &kind) == 1 && kind == 0);
    master.type = 70;
    master.f160 = 1;
    assert(ps2_func_1B0AE0(&object, &other, &kind) == 1 && kind == 3);
    master.type = 80;
    master.unit_class = 55;
    assert(ps2_func_1B0AE0(&object, NULL, &kind) == 1 && kind == 2);
    master.unit_class = 56;
    assert(ps2_func_1B0AE0(&object, NULL, &kind) == 1 && kind == 1);
    master.unit_class = 47;
    assert(ps2_func_1B0AE0(&object, NULL, &kind) == 1 && kind == 0);
    master.unit_class = -1;
    assert(ps2_func_1B0AE0(&object, NULL, &kind) == 1 && kind == -1);
    assert(ps2_func_1B0AE0(NULL, NULL, &kind) == 1 && kind == -1);
}

static void test_removal(ps2_object_registry_t *registry) {
    int32_t ids[] = {5, 6, 5}, bucket_ids[] = {5, 6, 5}, wrong_ids[] = {5};
    ps2_group_member_t members[3];
    ps2_group_t group = {.id = 42, .count = 3, .ids = ids, .members = members,
                         .capacity = 3, .flags = UINT32_C(0x80000000)};
    ps2_group_bucket_t bucket = {.kind = 3, .count = 3, .ids = bucket_ids, .capacity = 3};
    ps2_group_bucket_t wrong = {.kind = 2, .count = 1, .ids = wrong_ids, .capacity = 1};
    ps2_group_workspace_t scratch = {0};
    ps2_group_view_t view = {.registry = registry, .workspace = &scratch,
                             .leave_group = ps2_group_leave_object};
    ps2_object_vtable_t missing_method = {0};
    ps2_object_vtable_t failed_method = {.leave_group = fail_leave_group};
    ps2_object_vtable_t actual_method = {.leave_group = leave_group};
    ps2_object_master_t master = {.unit_class = 13, .id = 200};
    ps2_object_t object = {.master = &master, .f64 = 42};
    ps2_group_member_t moved;
    memset(members, 0xA5, sizeof(members));
    members[1].words[4] = 123;
    moved = members[1];
    registry->objects[5] = registry->objects[6] = &object;
    empty_buckets(&group.buckets);
    append_bucket(&group.buckets, &wrong);
    append_bucket(&group.buckets, &bucket);
    calls = 0;
    view.leave_group = NULL;
    assert(ps2_func_1B8910(&group, &view, 5) == -1);
    assert(group.count == 3 && object.f64 == 42 && calls == 0);
    view.leave_group = ps2_group_leave_object;
    assert(ps2_func_1B8910(&group, &view, 5) == -1);
    object.vtable = &missing_method;
    assert(ps2_func_1B8910(&group, &view, 5) == -1);
    assert(group.count == 3 && object.f64 == 42 && calls == 0);
    object.vtable = &failed_method;
    assert(ps2_func_1B8910(&group, &view, 5) == -1);
    assert(group.count == 3 && object.f64 == 42 && calls == 1);
    object.vtable = &actual_method;
    assert(ps2_func_1B8910(&group, &view, 5) == 1 && calls == 2);
    assert(object.f64 == -1 && group.count == 2 && bucket.count == 2);
    assert(group.flags == UINT32_C(0x80000002));
    assert(ids[0] == 6 && ids[1] == 5 && ids[2] == -1);
    assert(memcmp(&members[0], &moved, sizeof(moved)) == 0);
    assert(members[2].words[0] == UINT32_MAX && members[2].words[8] == 0);
    assert(members[2].f24 == 0 && members[2].f25 == UINT8_MAX && members[2].f26 == 0);
    assert(wrong.count == 1 && wrong.ids[0] == 5);
    assert(bucket.unique_count == 1 && bucket.master_ids[0] == 200);
    assert(bucket.master_counts[0] == 2);
    assert(ps2_func_1B8910(&group, &view, 9) == 0 && calls == 2);

    registry->objects[5] = NULL;
    view.leave_group = NULL;
    assert(ps2_func_1B8910(&group, &view, 5) == 1 && calls == 2);
    assert(group.count == 1 && wrong.count == 0 && bucket.count == 2);
    assert(ps2_func_1B8910(&group, &view, 6) == 1 && calls == 2);
    assert(group.count == 0 && bucket.count == 1);
    registry->objects[6] = NULL;
}

static void test_base_method_composition(ps2_object_registry_t *registry) {
    int32_t ids[] = {5};
    ps2_group_member_t member = {0};
    ps2_group_t group = {.id = 42, .count = 1, .ids = ids, .members = &member,
                         .capacity = 1};
    ps2_object_vtable_t vtable = {.leave_group = ps2_func_1520A0};
    ps2_object_master_t master = {.unit_class = 13};
    ps2_object_t object = {.vtable = &vtable, .master = &master, .f64 = 42};
    ps2_group_view_t view = {.registry = registry, .leave_group = ps2_group_leave_object};
    empty_buckets(&group.buckets);
    registry->objects[5] = &object;
    assert(ps2_group_leave_object(NULL) == -1);
    assert(ps2_func_1B8910(&group, &view, 5) == 1);
    assert(object.f64 == -1 && group.count == 0 && ids[0] == -1 && group.flags == 2);
    registry->objects[5] = NULL;
}

static void test_summary_limits(ps2_object_registry_t *registry) {
    ps2_object_master_t masters[51] = {{0}};
    ps2_object_t objects[51] = {{0}};
    int32_t ids[300];
    ps2_group_workspace_t scratch;
    ps2_group_bucket_t bucket = {.ids = ids, .capacity = 300};
    ps2_group_view_t view = {.registry = registry, .workspace = &scratch};
    int i;
    memset(&scratch, 0x5A, sizeof(scratch));
    for(i = 0; i < 51; ++i) {
        masters[i].id = (int16_t)(100 + i);
        objects[i].master = &masters[i];
        registry->objects[i] = &objects[i];
        ids[i] = i;
    }
    bucket.count = 51;
    assert(ps2_func_1B64E0(&bucket, &view) == 1);
    assert(bucket.unique_count == 51 && scratch.ids[50] == 150 && scratch.counts[50] == 1);
    assert(bucket.master_ids[49] == 149 && bucket.master_counts[49] == 1);
    bucket.count = 260;
    for(i = 0; i < bucket.count; ++i)
        ids[i] = 0;
    assert(ps2_func_1B64E0(&bucket, &view) == 1);
    assert(bucket.unique_count == 1 && bucket.master_counts[0] == 4);
    assert(bucket.master_ids[1] == 101 && bucket.master_counts[1] == 0);
    bucket.count = 0;
    assert(ps2_func_1B64E0(&bucket, &view) == 1);
    assert(bucket.unique_count == 0 && bucket.master_ids[0] == 100);
    assert(bucket.master_counts[0] == 0 && scratch.counts[50] == 1);
    for(i = 0; i < 51; ++i)
        registry->objects[i] = NULL;
}

static void test_partial_error(ps2_object_registry_t *registry) {
    int32_t ids[] = {99}, bucket_ids[] = {99};
    ps2_group_member_t member = {0};
    ps2_group_t group = {.count = 1, .ids = ids, .members = &member, .capacity = 1};
    ps2_group_bucket_t bucket = {.count = 1, .ids = bucket_ids, .capacity = 1};
    ps2_group_view_t view = {.registry = registry};
    empty_buckets(&group.buckets);
    append_bucket(&group.buckets, &bucket);
    assert(ps2_func_1B8910(&group, &view, 99) == -1);
    assert(group.count == 0 && ids[0] == -1 && bucket.count == 0 && bucket_ids[0] == -1);
    assert(group.flags == 0);
}

int main(void) {
    ps2_object_registry_t *registry = calloc(1, sizeof(*registry));
    assert(registry != NULL);
    registry->capacity = PS2_OBJECT_REGISTRY_CAPACITY;
    test_search_and_classification();
    test_removal(registry);
    test_base_method_composition(registry);
    test_summary_limits(registry);
    test_partial_error(registry);
    free(registry);
    puts("ps2 group focused tests passed");
    return 0;
}
