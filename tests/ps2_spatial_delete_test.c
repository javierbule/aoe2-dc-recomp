#include "../src/ps2_object.h"
#include "../src/ps2_group.h"
#include "../src/ps2_sprite.h"
#include "../src/ps2_random.h"
#include "../src/ps2_terrain.h"
#include "../src/ps2_technology.h"
#include "../src/ps2_math.h"

#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const ps2_object_vtable_t methods = {
    .delete_object = ps2_func_2639D0,
    .visibility_teardown = ps2_func_267EB0,
    .detach = ps2_func_268940,
    .leave_group = ps2_func_1520A0
};

static ps2_object_t *new_object(void) {
    ps2_object_t *object = calloc(1, sizeof(*object));
    assert(object != NULL);
    object->vtable = &methods;
    object->id = -1;
    object->f64 = -1;
    object->state = 7;
    object->f58 = malloc(16);
    object->f5C = object->f5E = 2;
    assert(object->f58 != NULL);
    return object;
}

static void check_bucket_boundaries(void) {
    static const unsigned counts[] = {1, 2, 3, 4, 5, 12, 13, 14, 249, 250};
    unsigned cases = 0;
    for(size_t c = 0; c < sizeof(counts) / sizeof(*counts); ++c) {
        unsigned count = counts[c];
        for(unsigned position = 0; position < 3; ++position) {
            for(unsigned nonnull = 0; nonnull < 2; ++nonnull) {
                ps2_scn_tile_t tiles[32] = {{0}};
                ps2_scn_map_t map = {.width = 8, .height = 4, .tiles = tiles};
                ps2_map_objects_t *spatial = ps2_map_objects_create(&map);
                ps2_object_destruction_view_t destruction = {.base_vtable = &methods};
                ps2_object_t others[250] = {{0}}, *target = nonnull ? new_object() : NULL;
                ps2_object_t **before, *expected[250];
                unsigned index = position == 0 ? 0 : position == 1 ? count / 2 : count - 1;
                unsigned old_bucket, new_bucket;
                int32_t available[4];
                assert(spatial != NULL);
                for(unsigned i = 0; i < count; ++i) {
                    expected[i] = i == index ? target : &others[i];
                    assert(ps2_func_1D0CB0(spatial, 1, 1, expected[i]) == 1);
                }
                before = spatial->items[9];
                old_bucket = spatial->bucket[count];
                new_bucket = spatial->bucket[count - 1];
                for(unsigned i = 0; i < 4; ++i)
                    available[i] = spatial->pools[i].available;
                tiles[9].f0F = 0xA7;
                assert(ps2_func_1D09C0(spatial, 1, 1, (int32_t)count, &destruction) == 0);
                assert(tiles[9].f0D == count && tiles[9].f0F == 0xA7);
                assert(ps2_func_1D09C0(spatial, 1, 1, (int32_t)index, &destruction) == 1);
                assert(tiles[9].f0D == count - 1 && tiles[9].f0F == 0);
                expected[index] = expected[count - 1];
                if(count == 1) {
                    assert(spatial->items[9] == before);
                    assert(spatial->pools[old_bucket].free_head == before);
                } else {
                    assert((spatial->items[9] != before) == (new_bucket != old_bucket));
                    for(unsigned i = 0; i < count - 1; ++i)
                        assert(spatial->items[9][i] == expected[i]);
                }
                for(unsigned i = 0; i < 4; ++i) {
                    int32_t delta = (count == 1 || new_bucket != old_bucket) && i == old_bucket;
                    if(count > 1 && new_bucket != old_bucket && i == new_bucket)
                        --delta;
                    assert(spatial->pools[i].available == available[i] + delta);
                }
                ps2_map_objects_release(spatial);
                ++cases;
            }
        }
    }
    printf("indexed spatial deletion: %u bucket/swap/NULL/real-heap cases\n", cases);
}

static void check_real_services(void) {
    ps2_scn_tile_t tiles[32] = {{0}};
    ps2_scn_map_t map = {.width = 8, .height = 4, .tiles = tiles};
    ps2_map_objects_t *spatial = ps2_map_objects_create(&map);
    ps2_object_registry_t *world = calloc(1, sizeof(*world));
    ps2_sprite_node_pool_t *nodes = calloc(1, sizeof(*nodes));
    ps2_static_sprite_pool_t *statics = calloc(1, sizeof(*statics));
    ps2_sprite_creation_view_t sprites = {.nodes = nodes, .statics = statics};
    ps2_graphic_t graphic = {.frames = 1, .angles = 1, .sound_id = -1};
    ps2_object_master_t master = {
        .type = 10, .id = 0, .base_id = 0, .unit_class = 13, .f77 = 2,
        .size_x = 0.25f, .size_y = 0.25f, .size_z = 1.0f,
        .obstruction_kind = 2, .obstruction_category = 5
    };
    const ps2_object_master_t *masters[] = {&master};
    ps2_object_t *owned[4] = {0}, *target = new_object();
    int32_t cache = 0x55, group_id = 700;
    ps2_object_selection_t selection = {.cache = &cache};
    ps2_object_reference_list_t pending = {0};
    ps2_object_player_t player = {
        .master_count = 1, .master = masters, .objects = {owned, 0, 4, 0},
        .registry = world, .vtable = &ps2_rge_object_player_vtable,
        .selection = &selection, .pending_references = &pending,
        .number = 2, .f1B2E = INT16_MIN
    };
    ps2_group_member_t member = {0};
    ps2_group_t group = {.id = 42, .count = 1, .ids = &group_id,
                         .members = &member, .capacity = 1}, sentinel = {0};
    ps2_group_workspace_t scratch = {0};
    ps2_group_view_t groups = {.registry = world, .sentinel = &sentinel, .workspace = &scratch,
                               .leave_group = ps2_group_leave_object};
    uint32_t words[32] = {0};
    ps2_obstruction_grid_t grid = {.width = 8, .height = 4, .tiles = words, .tile_count = 32};
    ps2_obstruction_pool_t *pool = ps2_obstruction_pool_create(8, 8);
    ps2_obstruction_view_t *obstructions = ps2_obstruction_view_create(&grid, pool);
    ps2_object_destruction_view_t destruction = {&world, obstructions, &sprites, &methods};
    ps2_obstruction_record_t *record;
    ps2_sprite_node_t *node;
    ps2_sprite_t *sprite;
    int cell;
    assert(spatial && world && nodes && statics && pool && obstructions);
    ps2_object_registry_init(world);
    world->map = &map;
    world->map_objects = spatial;
    world->groups = &groups;
    sentinel.next = sentinel.prev = &group;
    group.next = group.prev = &sentinel;
    group.buckets.sentinel.next = group.buckets.sentinel.prev = &group.buckets.sentinel;
    target->master = &master;
    target->owner = &player;
    target->id = 700;
    target->state = 2;
    target->f62 = 1;
    target->f64 = 42;
    target->f36 = 1;
    target->x = target->y = 1.5f;
    target->tile = &tiles[9];
    selection.primary = selection.items[0] = target;
    selection.count = 1;
    assert(ps2_func_2077B0(&player, target, 0, 0) == 0);
    assert(ps2_func_183150(nodes) == 1 && ps2_func_184070(statics) == 1);
    target->sprites = malloc(sizeof(*target->sprites));
    assert(target->sprites && ps2_func_1820D0(target->sprites, target));
    assert(ps2_func_182610(target->sprites, &sprites, &graphic, 0, 0, 0, 0) == 1);
    node = target->sprites->head;
    sprite = node->sprite;
    assert(sprite->active == 1);
    assert(ps2_func_1EDA80(obstructions, target) == 1);
    record = target->obstruction;
    cell = record->cell;
    assert(ps2_func_1D0CB0(spatial, 1, 1, target) == 1);
    assert(ps2_func_1D09C0(spatial, 1, 1, 0, &destruction) == 1);
    assert(tiles[9].f0D == 0 && tiles[9].f0F == 0);
    assert(world->count == 0 && world->objects[700] == NULL && player.objects.count == 0);
    assert(player.counts_a.by_id[0] == 0 && player.counts_b.by_class[13] == 0);
    assert(player.f1B2E == INT16_MAX && selection.count == 0 && cache == 0);
    assert(nodes->free_head == node && sprite->active == 0);
    assert(pool->available == pool->total && pool->free_head == record);
    assert(obstructions->cells[cell].count == 0);
    assert(group.count == 0 && group_id == -1 && group.flags == 2);
    for(unsigned i = 0; i < 32; ++i)
        assert(words[i] == 0);
    ps2_map_objects_release(spatial);
    ps2_obstruction_view_release(obstructions);
    ps2_obstruction_pool_release(pool);
    free(statics);
    free(nodes);
    free(world);
}

static void check_errors(void) {
    ps2_scn_tile_t tiles[32] = {{0}};
    ps2_scn_map_t map = {.width = 8, .height = 4, .tiles = tiles};
    ps2_map_objects_t *spatial = ps2_map_objects_create(&map);
    ps2_object_t *target = new_object();
    ps2_object_destruction_view_t destruction = {.base_vtable = &methods};
    ps2_object_vtable_t missing = {0};
    assert(spatial != NULL);
    assert(ps2_func_1D09C0(spatial, 0, 0, 0, NULL) == 0);
    assert(ps2_func_1D0CB0(spatial, 0, 0, target) == 1);
    assert(ps2_func_1D09C0(spatial, 0, 0, -1, &destruction) == -1);
    assert(tiles[0].f0F == 0 && tiles[0].f0D == 1);
    target->vtable = &missing;
    assert(ps2_func_1D09C0(spatial, 0, 0, 0, &destruction) == -1);
    assert(tiles[0].f0F == 1 && tiles[0].f0D == 1);
    target->vtable = &methods;
    assert(ps2_func_1D09C0(spatial, 0, 0, 0, NULL) == -1);
    assert(tiles[0].f0F == 1 && tiles[0].f0D == 1);
    target->f64 = 42;
    assert(ps2_func_1D09C0(spatial, 0, 0, 0, &destruction) == -1);
    assert(target->f58 != NULL && tiles[0].f0F == 1 && tiles[0].f0D == 1);
    target->f64 = -1;
    spatial->pools[0].available = spatial->pools[0].total;
    assert(ps2_func_1D09C0(spatial, 0, 0, 0, &destruction) == -1);
    assert(tiles[0].f0F == 0 && tiles[0].f0D == 1);
    spatial->pools[0].available--;
    spatial->items[0][0] = NULL;
    assert(ps2_func_1D09C0(spatial, 0, 0, 0, NULL) == 1);
    assert(ps2_func_1D09C0(spatial, -1, 0, 0, NULL) == -1);
    tiles[0].f0D = 251;
    assert(ps2_func_1D09C0(spatial, 0, 0, 0, NULL) == -1);
    ps2_map_objects_release(spatial);
}

static void check_shrink_failure(void) {
    ps2_scn_tile_t tiles[32] = {{0}};
    ps2_scn_map_t map = {.width = 8, .height = 4, .tiles = tiles};
    ps2_map_objects_t *spatial = ps2_map_objects_create(&map);
    ps2_object_destruction_view_t destruction = {.base_vtable = &methods};
    ps2_object_t *target = new_object(), others[2] = {{0}};
    ps2_object_t **before;
    int32_t available, grow;
    assert(spatial != NULL);
    assert(ps2_func_1D0CB0(spatial, 0, 0, target) == 1);
    assert(ps2_func_1D0CB0(spatial, 0, 0, &others[0]) == 1);
    assert(ps2_func_1D0CB0(spatial, 0, 0, &others[1]) == 1);
    before = spatial->items[0];
    available = spatial->pools[0].available;
    grow = spatial->pools[0].grow_count;
    spatial->pools[0].available = spatial->pools[0].grow_count = 0;
    assert(ps2_func_1D09C0(spatial, 0, 0, 0, &destruction) == -1);
    assert(tiles[0].f0D == 3 && tiles[0].f0F == 0);
    assert(spatial->items[0] == before && before[0] == &others[1]);
    spatial->pools[0].available = available;
    spatial->pools[0].grow_count = grow;
    ps2_map_objects_release(spatial);
}

static void check_query_filters(void) {
    float costs[33] = {0};
    int32_t ids[] = {-1, 300};
    int32_t hit_count = 1;
    ps2_obstruction_hit_t hits[2] = {{0}};
    ps2_obstruction_record_t record = {.id = -300};
    float point[2] = {-0.0f, NAN};
    ps2_obstruction_view_t query = {0};
    assert(ps2_func_1EE540(NULL, 32) == -1 && ps2_func_1EE540(costs, 31) == -1);
    costs[0] = INFINITY;
    costs[1] = NAN;
    costs[2] = -INFINITY;
    assert(ps2_func_1EE540(costs, 33) == 5);
    costs[2] = INFINITY;
    assert(ps2_func_1EE540(costs, 33) == 7);
    costs[0] = -0.0f;
    costs[1] = costs[2] = 0;
    costs[17] = costs[32] = INFINITY;
    assert(ps2_func_1EE540(costs, 33) == 0);

    assert(ps2_func_1EE8C0(&query, hits, &hit_count, 2) == 1);
    assert(ps2_func_1EE8F0(&query, 0x101, -0.0f) == 1);
    assert(ps2_func_1EE850(&query, 0x100, ids, 2) == 1 &&
           query.query_enabled == 0 && query.query_ids == ids && query.query_id_count == 2);
    assert(ps2_func_1EE850(&query, -1, ids, 2) == 1 &&
           query.query_enabled == 255 && query.query_id_count == 2);
    assert(ps2_func_1EE850(&query, 1, ids, 0) == 1 &&
           query.query_enabled == 0 && query.query_ids == NULL && query.query_id_count == 0);
    assert(ps2_func_1EE850(&query, 1, NULL, 2) == 1 &&
           query.query_enabled == 0 && query.query_ids == NULL && query.query_id_count == 0);
    assert(query.query_hits == hits && query.query_hit_count == &hit_count &&
           query.query_hit_capacity == 2 && query.query_radius_mode == 1 &&
           signbit(query.query_radius));
    assert(ps2_func_1F0290(&query, &record, point) == 1 && hit_count == 2 &&
           hits[1].record == &record && hits[1].id == -300 &&
           signbit(hits[1].point[0]) && isnan(hits[1].point[1]));
    assert(ps2_func_1F0290(&query, NULL, NULL) == 0 && hit_count == 2);
    hit_count = -1;
    assert(ps2_func_1F0290(&query, &record, point) == -1 && hit_count == -1);
}

static void check_query_geometry(void) {
    ps2_obstruction_query_geometry_t geometry = {.segment = {-1, 1, 3, 1}};
    ps2_obstruction_view_t query = {.query_geometry = &geometry, .query_collect = 1};
    ps2_obstruction_view_t other = {.query_geometry = &geometry};
    ps2_obstruction_record_t record = {.id = 42, .geometry = {0, 0, 2, 2, 4, 4, 6, 6}};
    ps2_obstruction_hit_t hits[4] = {{0}};
    int32_t count = 0;
    float x, y;
    assert(ps2_func_1F0530(0, 0, 1, 0, 2, 0) == 1);
    assert(ps2_func_1F0530(0, 0, 1, 0, -1, 0) == -1);
    assert(ps2_func_1F0530(0, 0, 2, 0, 1, 0) == 0);
    assert(ps2_func_1F0530(0, 0, 1, 0, 0, NAN) == 1);
    assert(ps2_func_1EF400(&x, &y, -1, 1, 3, 1, 0, 0, 0, 2) == 1 &&
           x == 0 && y == 1);
    assert(ps2_func_1EF400(&x, &x, -1, 1, 3, 1, 0, 0, 0, 2) == 1 && x == 1);
    assert(ps2_func_1EE8C0(&query, hits, &count, 4) == 1);
    assert(ps2_func_1F0330(&query, &record, 0, 0, 0, 2) == 1 && count == 1);
    assert(hits[0].record == &record && hits[0].point[0] == 1 && hits[0].point[1] == 1);
    count = 0;
    assert(ps2_func_1F0620(&query, &record) == 1 && count == 2);
    assert(hits[0].point[0] == 1 && hits[1].point[0] == 1);
    count = 0;
    assert(ps2_func_1EE8C0(&query, hits, &count, 1) == 1);
    assert(ps2_func_1F0620(&query, &record) == 1 && count == 1);
    geometry.segment[1] = geometry.segment[3] = 2.25f;
    assert(ps2_func_1F0620(&other, &record) == 0);
    assert(ps2_func_1EE8F0(&other, 1, 0.5f) == 1);
    assert(ps2_func_1F0620(&other, &record) == 1);
    assert(ps2_func_1EE8F0(&other, 0x100, 100.0f) == 1);
    assert(ps2_func_1F0620(&other, &record) == 0);
    geometry.segment[0] = 0.5f; geometry.segment[1] = 0.5f;
    geometry.segment[2] = 1.5f; geometry.segment[3] = 1.5f;
    count = 0;
    assert(ps2_func_1F0620(&query, &record) == 1 && count == 0);
    geometry.segment[0] = 3; geometry.segment[1] = 5;
    geometry.segment[2] = 7; geometry.segment[3] = 5;
    record.geometry[0] = record.geometry[2] = -10;
    assert(ps2_func_1F0E00(&query, &record) == 1 && count == 1 &&
           hits[0].point[0] == -10 && hits[0].point[1] == 5);
    query.query_collect = 0;
    assert(ps2_func_1F0330(&query, NULL, 4, 4, 4, 6) == 1);
    query.query_collect = 1;
    assert(ps2_func_1F0330(&query, NULL, 4, 4, 4, 6) == -1);
}

static void check_query_boundaries(void) {
    ps2_obstruction_record_t boundary[4], *records[4] = {0};
    ps2_obstruction_view_t query = {.query_extent = {10, 8}};
    int32_t count = 0;
    memset(boundary, 0xA5, sizeof(boundary));
    for(unsigned i = 0; i < 4; ++i)
        query.query_boundaries[i] = &boundary[i];
    assert(ps2_func_1EF450(&query, &count, records, 0, 4, -2, -2, 12, 12) == 1);
    assert(count == 1 && records[0] == &boundary[0] && records[1] == NULL);
    assert(boundary[0].shape == 2 && boundary[0].kind == 3 && boundary[0].active == 1 &&
           boundary[0].f05 == 0 && boundary[0].f07 == 0xED &&
           boundary[0].object == NULL && boundary[0].next == NULL &&
           (uint32_t)boundary[0].id == UINT32_C(0xFCFF0000));
    assert((uint32_t)boundary[0].cell == UINT32_C(0xA5A5A5A5) &&
           (uint32_t)boundary[0].slot == UINT32_C(0xA5A5A5A5));
    assert(boundary[0].geometry[0] == 0 && boundary[0].geometry[1] == 0 &&
           boundary[0].geometry[2] == 1 && boundary[0].geometry[3] == 1);
    count = 0;
    assert(ps2_func_1EF450(&query, &count, records, 4, 4, -2, -2, 12, 12) == 1);
    assert(count == 4);
    for(unsigned i = 0; i < 4; ++i)
        assert(records[i] == &boundary[i]);
    assert(boundary[2].geometry[0] == 10 && boundary[2].geometry[1] == 10 &&
           boundary[3].geometry[0] == 8 && boundary[3].geometry[1] == 8);
    count = -1;
    assert(ps2_func_1EF450(&query, &count, NULL, 0, 0, 0, 0, 10, 8) == 1 && count == -1);
    query.query_boundaries[0] = NULL;
    assert(ps2_func_1EF450(&query, &count, records, 4, 4, -2, -2, 12, 12) == -1);
}

static void check_hierarchical_query(void) {
    uint32_t tiles[16 * 16] = {0};
    ps2_obstruction_grid_t grid = {.width = 16, .height = 16, .tiles = tiles, .tile_count = 256};
    ps2_obstruction_pool_t *pool = ps2_obstruction_pool_create(8, 8);
    ps2_obstruction_view_t *query = ps2_obstruction_view_create(&grid, pool);
    ps2_obstruction_query_geometry_t geometry = {0};
    ps2_obstruction_record_t obstacles[6] = {0}, *items[6], *results[16] = {0};
    ps2_obstruction_hit_t hits[4] = {{0}};
    ps2_object_t unbound = {0};
    int32_t count = -1, hit_count = 99, allow_id = -1;
    const int cells[6] = {1, 0, 5, 6, 9, 10};
    assert(pool != NULL && query != NULL);
    query->query_geometry = &geometry;
    for(unsigned i = 0; i < 4; ++i) {
        query->query_boundaries[i] = ps2_func_1F2320(pool);
        assert(query->query_boundaries[i] != NULL);
    }
    for(unsigned i = 0; i < 6; ++i) {
        items[i] = &obstacles[i];
        obstacles[i].active = 1;
        obstacles[i].kind = 3;
        obstacles[i].id = (int32_t)i + 1;
        obstacles[i].geometry[2] = obstacles[i].geometry[3] = 16;
        query->cells[cells[i]].records = &items[i];
        query->cells[cells[i]].count = query->cells[cells[i]].capacity = 1;
    }
    assert(ps2_func_1EE8C0(query, hits, &hit_count, 4) == 1);
    assert(ps2_func_1EF900(query, 0x30, &count, results, 16, 16, -2, NULL, 0,
                           1, 1, 15, 15) == 0 && count == 3 && hit_count == 0);
    assert(results[0] == &obstacles[2] && results[1] == &obstacles[0] &&
           results[2] == &obstacles[1]);
    assert(geometry.segment[2] == 1 && geometry.segment[3] == 1);
    assert(ps2_func_1EF900(query, 0, &count, results, 16, 16, -2, NULL, 0,
                           1, 1, 15, 15) == 0 && count == 6);
    for(unsigned i = 0; i < 6; ++i)
        assert(results[i] == &obstacles[i]);
    items[5] = &obstacles[2];
    assert(ps2_func_1EF900(query, 0, &count, results, 16, 16, -2, NULL, 0,
                           1, 1, 15, 15) == 0 && count == 6 && results[5] == results[2]);
    assert(ps2_func_1EF900(query, 0, &count, results, 1, 16, -2, NULL, 0,
                           1, 1, 15, 15) == 1 && count == 1 && results[0] == &obstacles[0]);
    assert(ps2_func_1EF900(query, 0x20, &count, NULL, 0, 0, -2, NULL, 0,
                           1, 1, 15, 15) == 1 && count == 0);
    obstacles[0].active = 0x11;
    assert(ps2_func_1EF900(query, 0x60, &count, results, 16, 16, -2, &allow_id, 1,
                           1, 1, 0, 0) == 0 && count == 2);
    allow_id = 1;
    assert(ps2_func_1EF900(query, 0x60, &count, results, 16, 16, -2, &allow_id, 1,
                           1, 1, 0, 0) == 0 && count == 3);
    assert(ps2_func_1EE850(query, 1, &allow_id, 1) == 1);
    assert(ps2_func_1EF900(query, 0x20, &count, results, 16, 16, -2, NULL, 0,
                           1, 1, 0, 0) == 0 && count == 2);
    assert(ps2_func_1EE850(query, 0, NULL, 0) == 1);
    obstacles[2].object = &unbound;
    assert(ps2_func_1EF900(query, 0x20, &count, results, 16, 16, 0, NULL, 0,
                           1, 1, 0, 0) == -1 && count == 0);
    assert(ps2_func_1EF900(query, 0x20, &count, results, 16, 16, -2, NULL, 0,
                           1, 1, 0, 0) == 0 && count == 3);
    {
        ps2_obstruction_view_t sibling = {
            .query_geometry = &geometry, .cells = query->cells,
            .cell_count = query->cell_count, .query_player = -2
        };
        int32_t sibling_count = 0;
        obstacles[1].geometry[2] = obstacles[1].geometry[3] = 4;
        assert(ps2_func_1F1520(&sibling, 0, &sibling_count, results, 16, 16, NULL, 0) == 1 &&
               sibling_count == 1 && results[0] == &obstacles[1]);
        assert(ps2_func_1EF900(query, 0x20, &count, results, 16, 16, -2, NULL, 0,
                               10, 10, 0, 0) == 0);
        sibling_count = 0;
        assert(ps2_func_1F1520(&sibling, 0, &sibling_count, results, 16, 16, NULL, 0) == 1 &&
               sibling_count == 0);
        obstacles[1].geometry[2] = obstacles[1].geometry[3] = 16;
    }
    assert(ps2_func_1EF900(query, 0, &count, results, 1, 16, -2, NULL, 0,
                           -1, -1, 17, 17) == 1 && count == 1 &&
           results[0] == query->query_boundaries[0]);
    for(unsigned i = 0; i < 6; ++i)
        query->cells[cells[i]].count = 0;
    assert(ps2_func_1EF900(query, 0x20, &count, NULL, 0, 0, -2, NULL, 0,
                           1, 1, 0, 0) == 0 && count == 0);
    ps2_obstruction_view_release(query);
    ps2_obstruction_pool_release(pool);
}

static void check_point_clearance(void) {
    uint32_t tiles[16 * 16] = {0};
    ps2_obstruction_grid_t grid = {.width = 16, .height = 16, .tiles = tiles, .tile_count = 256};
    ps2_obstruction_pool_t *pool = ps2_obstruction_pool_create(4, 4);
    ps2_obstruction_view_t *query = ps2_obstruction_view_create(&grid, pool);
    ps2_object_registry_t *world = calloc(1, sizeof(*world));
    ps2_obstruction_query_geometry_t geometry = {0};
    ps2_object_terrain_tables_t tables = {0};
    ps2_object_point_workspace_t workspace = {.count = -99};
    ps2_object_point_query_view_t view = {query, &tables, &workspace};
    ps2_object_player_t owner = {.registry = world};
    ps2_object_master_t master = {.size_x = 0.25f, .terrain_effect_id = 0};
    ps2_object_t object = {.master = &master, .owner = &owner, .id = -37};
    ps2_obstruction_record_t obstacle = {
        .active = 1, .kind = 99, .id = -37, .geometry = {0, 0, 4, 4}
    };
    ps2_obstruction_record_t *item = &obstacle;
    assert(pool != NULL && query != NULL && world != NULL);
    query->query_geometry = &geometry;
    tables.costs[0] = tables.data.costs[0];
    assert(ps2_func_1DD7E0(NULL, NULL, -1, 0) == 0);
    assert(ps2_func_1DD7E0(NULL, &view, 16, 1) == 0 && workspace.count == -99);
    tiles[17] = 0x10000000;
    assert(ps2_func_1DD7E0(&object, &view, 1, 1) == 1 && workspace.count == 0);
    assert(query->query_radius_mode == 0 && query->query_radius == 0);
    assert(query->query_ids == &workspace.excluded_id && workspace.excluded_id == -37 &&
           query->query_enabled == 1 && query->query_id_count == 1);
    tiles[17] = 1;
    workspace.count = 73;
    assert(ps2_func_1DD7E0(&object, &view, 1, 1) == 0 && workspace.count == 73);
    for(unsigned i = 0; i < GENIE_TERRAIN_COST_COUNT; ++i)
        tables.data.costs[0][i] = 1;
    assert(ps2_func_1DD7E0(&object, &view, 1, 1) == 1 && workspace.count == 0);
    query->cells[0].records = &item;
    query->cells[0].count = query->cells[0].capacity = 1;
    assert(ps2_func_1DD7E0(&object, &view, 1, 1) == 1);
    obstacle.id = -38;
    assert(ps2_func_1DD7E0(&object, &view, 1, 1) == 0 &&
           workspace.count == 1 && workspace.records[0] == &obstacle);
    {
        const int32_t ids[] = {-38, -37};
        ps2_object_point_query_view_t missing = view;
        workspace.list_excluded_id = 911;
        assert(ps2_func_1DD980(NULL, NULL, NULL, 0, -1, 0) == 0);
        assert(ps2_func_1DD980(&object, &view, ids, 2, 1, 1) == 1 &&
               query->query_ids == ids && query->query_id_count == 2 &&
               workspace.list_excluded_id == 911);
        workspace.excluded_id = 24;
        assert(ps2_func_1DD980(&object, &view, NULL, 2, 1, 1) == 0 &&
               query->query_ids == &workspace.list_excluded_id &&
               workspace.list_excluded_id == -37 && workspace.excluded_id == 24);
        assert(ps2_func_1DD980(&object, &view, ids, 0, 1, 1) == 0 &&
               query->query_id_count == 1);
        assert(ps2_func_1DD980(&object, &view, ids, -3, 1, 1) == 0);
        obstacle.id = -37;
        assert(ps2_func_1DD980(&object, &view, ids, 1, 1, 1) == 0);
        assert(ps2_func_1DD980(&object, &view, NULL, 0, 1, 1) == 1);
        missing.workspace = NULL;
        assert(ps2_func_1DD980(&object, &missing, ids, 2, 1, 1) == -1 &&
               query->query_radius_mode == 1 && query->query_radius == 0.25f &&
               query->query_ids == ids && query->query_id_count == 2);
        assert(ps2_func_1DD7E0(&object, &view, 1, 1) == 1 &&
               query->query_ids == &workspace.excluded_id && workspace.excluded_id == -37 &&
               workspace.list_excluded_id == -37);
    }
    tiles[17] = 8;
    workspace.count = 73;
    query->query_radius = 4;
    assert(ps2_func_1DD7E0(&object, &view, 1, 1) == 0 &&
           workspace.count == 73 && query->query_radius == 4);
    tiles[17] = 0;
    query->query_geometry = NULL;
    assert(ps2_func_1DD7E0(&object, &view, 1, 1) == -1 &&
           query->query_radius_mode == 1 && query->query_radius == 0.25f);
    free(world);
    ps2_obstruction_view_release(query);
    ps2_obstruction_pool_release(pool);
}

static void check_first_obstruction(void) {
    uint32_t tiles[64] = {0};
    ps2_obstruction_grid_t grid = {.width = 8, .height = 8, .tiles = tiles, .tile_count = 64};
    ps2_obstruction_pool_t *pool = ps2_obstruction_pool_create(4, 4);
    ps2_obstruction_view_t *query = ps2_obstruction_view_create(&grid, pool);
    ps2_obstruction_query_geometry_t geometry = {0};
    ps2_obstruction_record_t obstacle = {
        .active = 1, .kind = 2, .id = 17, .geometry = {2, 2, 6, 6}
    };
    ps2_obstruction_record_t *items[2] = {&obstacle, NULL};
    ps2_obstruction_hit_t hits[4] = {{0}};
    int32_t count = 91;
    assert(pool != NULL && query != NULL);
    query->query_geometry = &geometry;
    query->cells[0].records = items;
    query->cells[0].count = query->cells[0].capacity = 2;
    hits[1].id = 911;
    assert(ps2_func_1EE8C0(query, hits, &count, 4) == 1);
    assert(ps2_func_1EE910(query, 0x10, -2, NULL, 0, 0.5f, 3, 7.5f, 3) == 1 &&
           count == 1 && hits[0].record == &obstacle && hits[0].id == 17 &&
           hits[0].point[0] == 3 && hits[0].point[1] == 3 && hits[1].id == 911);
    obstacle.kind = 99;
    assert(ps2_func_1EE910(query, 0x30, -2, NULL, 0, 3, 3, 99, 99) == 1 &&
           count == 0 && geometry.segment[2] == 3 && geometry.segment[3] == 3);
    assert(ps2_func_1EE910(query, 0x10, -2, NULL, 0, -1, 3, 1, 3) == 1 &&
           count == 0 && query->query_boundaries[0] == NULL);
    query->cells[0].count = 1;
    count = 73;
    assert(ps2_func_1EE850(query, 1, &obstacle.id, 1) == 1);
    assert(ps2_func_1EE910(query, 0x20, -2, NULL, 0, 3, 3, 0, 0) == 0 && count == 73);
    assert(ps2_func_1EE850(query, 0, NULL, 0) == 1);
    obstacle.active |= 0x10;
    assert(ps2_func_1EE910(query, 0x60, -2, NULL, 0, 3, 3, 0, 0) == 0);
    assert(ps2_func_1EE910(query, 0x60, -2, &obstacle.id, 1, 3, 3, 0, 0) == 1);
    query->query_geometry = NULL;
    assert(ps2_func_1EE910(query, 0x50, 73, NULL, 0, 3, 3, 0, 0) == -1 &&
           count == 0 && query->query_player == 73 && query->query_collect == 1 &&
           query->query_filter_active == 1);
    ps2_obstruction_view_release(query);
    ps2_obstruction_pool_release(pool);
}

static void check_path_smoothing(void) {
    uint32_t tiles[64] = {0}, saved_tiles[64];
    ps2_obstruction_grid_t grid = {.width = 8, .height = 8, .tiles = tiles, .tile_count = 64};
    ps2_obstruction_pool_t *pool = ps2_obstruction_pool_create(512, 512);
    ps2_obstruction_view_t *query = ps2_obstruction_view_create(&grid, pool);
    ps2_object_registry_t *world = calloc(1, sizeof(*world));
    ps2_obstruction_query_geometry_t geometry = {0};
    ps2_object_terrain_tables_t tables = {0};
    ps2_object_point_workspace_t workspace = {.count = 99, .hit_count = 73,
                                               .excluded_id = 17, .list_excluded_id = 19,
                                               .segment_excluded_id = 911};
    ps2_object_point_query_view_t view = {query, &tables, &workspace};
    ps2_object_player_t owner = {.registry = world};
    ps2_object_master_t master = {.size_x = 0.25f};
    ps2_object_t object = {.master = &master, .owner = &owner, .id = -37};
    float vertices[5][3] = {{1, 101, 1}, {2, 102, 2}, {3, 103, 3}, {4, 104, 4}, {6, 105, 6}};
    ps2_path_node_t node = {.vectors = vertices, .f20 = 5, .f21 = 5, .f10 = 91, .f18 = 97};
    assert(pool != NULL && query != NULL && world != NULL);
    query->query_geometry = &geometry;
    query->temporary_count = 7;
    tables.costs[0] = tables.data.costs[0];
    for(unsigned i = 0; i < 32; ++i)
        tables.data.costs[0][i] = 1.0f;
    for(unsigned i = 0; i < 64; ++i)
        tiles[i] = 1;
    assert(ps2_func_1DBC70(NULL, NULL, &node) == 1 &&
           ps2_func_1DBC70(&object, NULL, NULL) == 1);
    assert(ps2_func_1DBC70(&object, &view, &node) == 1 && node.f20 == 2 && node.f21 == 5 &&
           node.f10 == 91 && node.f18 == 97 && vertices[0][0] == 1 &&
           vertices[1][0] == 6 && vertices[1][1] == 105 && vertices[1][2] == 6);
    assert(workspace.count == 99 && workspace.hit_count == 73 &&
           workspace.smoothing_excluded_id == -37 && workspace.excluded_id == 17 &&
           workspace.list_excluded_id == 19 && workspace.segment_excluded_id == 911 &&
           query->query_ids == &workspace.smoothing_excluded_id &&
           query->query_id_count == 1 && query->query_enabled == 1 &&
           query->query_collect == 0 && query->query_filter_active == 1 &&
           query->query_radius_mode == 0 && query->query_radius == 0 &&
           query->temporary_count == 7 && pool->available == 512);
    {
        float route[3][3] = {{1, 10, 1}, {1, 11, 5}, {6, 12, 1}}, before[3][3];
        ps2_obstruction_record_t obstacle = {
            .active = 1, .kind = 3, .id = 37, .geometry = {3, 0.5f, 4, 1.5f}
        };
        node.vectors = route;
        node.f20 = node.f21 = 3;
        memcpy(before, route, sizeof(before));
        ps2_obstruction_record_t *obstacles[1] = {&obstacle};
        query->cells[0].records = obstacles;
        query->cells[0].count = 1;
        query->cells[0].capacity = 1;
        assert(ps2_func_1DBC70(&object, &view, &node) == 1 && node.f20 == 3 &&
               memcmp(route, before, sizeof(before)) == 0);
        query->cells[0] = (ps2_obstruction_cell_t){0};
        tiles[1 * 8 + 3] = 8;
        tiles[7 * 8 + 7] = 0x80;
        memcpy(saved_tiles, tiles, sizeof(tiles));
        assert(ps2_func_1DBC70(&object, &view, &node) == 1 && node.f20 == 3 &&
               memcmp(tiles, saved_tiles, sizeof(tiles)) == 0 &&
               query->temporary_count == 7 && query->temporary_head == NULL &&
               pool->available == 512);
        query->query_geometry = NULL;
        assert(ps2_func_1DBC70(&object, &view, &node) == -1 && node.f20 == 3 &&
               query->query_radius_mode == 1 && query->query_radius == 0.25f &&
               query->temporary_head != NULL && tiles[1 * 8 + 3] == 0x88);
        query->query_geometry = &geometry;
        assert(ps2_func_1EE8F0(query, 0, 0) == 1 && ps2_func_1EE070(query) == 1 &&
               memcmp(tiles, saved_tiles, sizeof(tiles)) == 0);
        node.f20 = 128;
        assert(ps2_func_1DBC70(&object, NULL, &node) == 1 && node.f20 == 128);
    }
    free(world);
    ps2_obstruction_view_release(query);
    ps2_obstruction_pool_release(pool);
}

static void check_navigation_masks(void) {
    uint8_t storage[4][16][32] = {{{0}}};
    uint8_t *columns[4][16];
    ps2_path_grid_view_t grid = {.width = 16, .height = 16, .last_x = 8, .last_y = 15};
    for(unsigned level = 0; level < 4; ++level) {
        grid.levels[level].columns = columns[level];
        grid.levels[level].column_count = grid.levels[level].row_count = 16 >> level;
        for(unsigned x = 0; x < 16; ++x) {
            columns[level][x] = storage[level][x];
            for(unsigned y = 0; y < 16; ++y) {
                storage[level][x][y * 2] = 0x11;
                storage[level][x][y * 2 + 1] = level == 0 ? 0x20 : 0;
            }
        }
    }
    assert(ps2_func_1D3310(&grid, 99, 99, -2, -2, 257) == 1 &&
           grid.bounds[0] == 0 && grid.bounds[1] == 0 &&
           grid.bounds[2] == 8 && grid.bounds[3] == 15 &&
           storage[0][8][0] == 0x31 && storage[0][9][0] == 0x11);
    assert(ps2_func_1D3310(&grid, -2, -2, 99, 99, 0) == 1 &&
           storage[0][8][0] == 0x11);
    grid.bounds[2] = 15;
    storage[0][0][0] = 1;
    assert(ps2_func_1D40E0(&grid, 0, 0, 0, 0.1f, 0.1f, 0, 0) == 0 &&
           ps2_func_1D40E0(&grid, 0, 0, 0, 0.5f, 0.5f, 0, 0) == 1);
    storage[0][0][0] = 0;
    assert(ps2_func_1D40E0(&grid, 0, 0, 0, 0.5f, 0.5f, 0, 0) == 0);
    memset(storage, 0, sizeof(storage));
    storage[3][1][3] = 0x20;
    assert(ps2_func_1D3C70(&grid, -1, 9, 9, 0, 0) == 1 &&
           grid.center[0] == 9 && grid.center[1] == 9 &&
           storage[3][1][3] == 0x30 && storage[3][1][2] == 0);
    assert(ps2_func_1D3C70(&grid, 0, 9, 9, 0, 0) == 1 &&
           storage[3][1][3] == 0x20);
    memset(storage, 0, sizeof(storage));
    memcpy(grid.bounds, (int32_t[]){0, 0, 7, 7}, sizeof(grid.bounds));
    storage[2][0][1] = 0x20;
    columns[2][1] = NULL;
    assert(ps2_func_1D3440(&grid, 3, 0, 0, 1) == -1 &&
           storage[2][0][0] == 0x20);
    grid.levels[3].columns = NULL;
    assert(ps2_func_1D3EB0(&grid, 3, 1, 1, 0, 0, 0, 0, 1) == 0);
    {
        ps2_path_grid_view_t empty = {.width = 16, .height = 16, .last_x = 15, .last_y = 15};
        assert(ps2_func_1D3310(&empty, -4, -4, -1, -1, 1) == 1 &&
               empty.bounds[0] == 0 && empty.bounds[1] == 0 &&
               empty.bounds[2] == -1 && empty.bounds[3] == -1);
    }
}

static void check_navigation_nodes(void) {
    uint8_t storage[4][4][8] = {{{0}}};
    uint8_t *columns[4][4];
    ps2_path_grid_view_t grid = {0};
    ps2_path_search_node_t nodes[3] = {{0}}, *created, *heap;
    int32_t x, y, cost;
    for(unsigned level = 0; level < 4; ++level) {
        grid.levels[level].columns = columns[level];
        grid.levels[level].column_count = grid.levels[level].row_count = 4;
        for(unsigned col = 0; col < 4; ++col)
            columns[level][col] = storage[level][col];
    }
    grid.free_nodes = &nodes[0];
    nodes[0].next = &nodes[1];
    nodes[0].f29 = 0xA1;
    nodes[0].f2A = 0xB2;
    nodes[0].f2B = 0xC3;
    assert(ps2_func_1D4330(&grid, 1, 0, 0, 3, 0.25f, &nodes[2], -1, 10, 20, &created) == 1 &&
           created == &nodes[0] && grid.free_nodes == &nodes[1] &&
           created->cell == storage[0][1] && created->next == NULL &&
           created->total == 3.25f && created->direction == 255 &&
           created->start_x == 10 && created->start_y == 20 &&
           created->f29 == 0xA1 && created->f2A == 0xB2 && created->f2B == 0xC3);
    nodes[1].next = &nodes[2];
    nodes[1].cell = storage[0][2];
    nodes[1].start_x = 77;
    grid.levels[1].columns = NULL;
    assert(ps2_func_1D4330(&grid, 0, 0, 1, 2, 4, NULL, 256, 9, 11, &created) == -1 &&
           created == &nodes[1] && grid.free_nodes == &nodes[2] &&
           created->total == 6 && created->direction == 0 &&
           created->cell == storage[0][2] && created->start_x == 77 &&
           created->next == &nodes[2]);
    grid.free_nodes = NULL;
    assert(ps2_func_1D4330(&grid, 0, 0, 0, 1, 2, NULL, 4, 3, 4, &heap) == 1 &&
           heap != NULL && heap->cell == storage[0][0] && heap->next == NULL);
    free(heap);
    assert(ps2_func_1D4330(&grid, 0, 0, 1, 1, 2, NULL, 4, 3, 4, &heap) == -1 &&
           heap != NULL && heap->total == 3);
    free(heap);
    {
        ps2_path_search_node_t list[5] = {
            {.total = 1}, {.total = 3}, {.total = 3}, {.total = 4}, {.total = 7}
        }, nan_node = {.total = NAN}, *head = &list[0];
        list[0].next = &list[1];
        list[3].next = &list[4];
        assert(ps2_func_1D42A0(&head, &list[2], 0) == 1 &&
               list[0].next == &list[2] && list[2].next == &list[1]);
        assert(ps2_func_1D42A0(&head, &list[3], 0) == 1 &&
               list[1].next == &list[3] && list[3].next == &list[4]);
        assert(ps2_func_1D42A0(&head, &nan_node, 0) == 1 &&
               head == &nan_node && nan_node.next == &list[0]);
        assert(ps2_func_1D42A0(NULL, NULL, 0) == 1);
    }
    nodes[0].x = nodes[0].y = 0;
    nodes[0].level = 1;
    storage[0][1][0] = storage[0][1][2] = 1;
    assert(ps2_func_1D4C20(&grid, &nodes[0], &x, &y, 0, 0) == 1 && x == 1 && y == 0);
    storage[0][1][1] = 0xAF;
    assert(ps2_func_1D4C20(&grid, &nodes[0], &x, &y, 0, 0) == 1 && x == 1 && y == 1);
    storage[0][1][3] = 0xFF;
    assert(ps2_func_1D4C20(&grid, &nodes[0], &x, &y, 0, 0) == 1 && x == 0 && y == 0);
    storage[0][1][1] = 0;
    assert(ps2_func_1D4E00(&grid, INT32_MIN, 1, 0, 1, 0, &cost) == 1 &&
           cost == INT32_MIN);
    grid.levels[0].row_count = 1;
    x = -99;
    y = 99;
    assert(ps2_func_1D4C20(&grid, &nodes[0], &x, &y, 0, 0) == -1 && x == -99 && y == 99);
    nodes[0].level = 0;
    nodes[0].x = 5;
    nodes[0].y = 7;
    assert(ps2_func_1D4C20(NULL, &nodes[0], &nodes[0].y, &y, 0, 0) == 1 &&
           nodes[0].y == 5 && y == 5);
    nodes[0].level = -1;
    nodes[0].y = 7;
    assert(ps2_func_1D4C20(NULL, &nodes[0], &nodes[0].y, &y, 0, 0) == 1 &&
           nodes[0].y == 5 && y == 7);
    x = -99;
    assert(ps2_func_1D4C20(NULL, &nodes[0], &x, NULL, 0, 0) == -1 && x == 5);
}

static void check_navigation_edges(void) {
    uint8_t storage[32][64] = {{0}};
    uint8_t *columns[32];
    ps2_path_grid_view_t grid = {.width = 32, .height = 32, .last_x = 31, .last_y = 31};
    ps2_path_search_node_t parent = {.level = 3};
    ps2_path_search_node_t node = {.x = 1, .y = 1, .level = 3, .parent = &parent, .direction = 1};
    int32_t x, y;
    for(unsigned col = 0; col < 32; ++col)
        columns[col] = storage[col];
    grid.levels[0] = (ps2_path_grid_level_t){columns, 32, 32};
    storage[15][8 * 2] = storage[11][8 * 2] = 1;
    assert(ps2_func_1D48B0(&grid, &node, &x, &y) == 1 && x == 11 && y == 8);
    storage[13][8 * 2] = 1;
    assert(ps2_func_1D48B0(&grid, &node, &x, &y) == 1 && x == 13 && y == 8);
    memset(storage, 0, sizeof(storage));
    node.direction = 2;
    storage[8][10 * 2] = storage[12][11 * 2] = 2;
    assert(ps2_func_1D48B0(&grid, &node, &x, &y) == 1 && x == 8 && y == 11);
    grid.last_x = 7;
    grid.last_y = 9;
    assert(ps2_func_1D48B0(&grid, &node, &x, &y) == 1 && x == 7 && y == 9);
    grid.last_x = grid.last_y = 31;
    columns[12] = NULL;
    assert(ps2_func_1D48B0(&grid, &node, &x, &y) == -1 && x == 8 && y == 12);
    columns[12] = storage[12];
    memset(storage, 0, sizeof(storage));
    node.direction = 1;
    storage[9][8 * 2] = storage[13][8 * 2] = 1;
    assert(ps2_func_1D4440(&grid, &node, &x, &y, 14, 0, 8, 16) == 1 && x == 13 && y == 8);
    assert(ps2_func_1D4440(&grid, &node, &x, &y, 0, 16, 0, 16) == 1 && x == 9 && y == 8);
    memset(storage, 0, sizeof(storage));
    assert(ps2_func_1D4440(&grid, &node, &x, &y, 14, 0, 8, 16) == 1 && x == -1 && y == 8);
    node.direction = 4;
    grid.last_x = grid.last_y = 0;
    storage[15][12 * 2] = 4;
    assert(ps2_func_1D4440(&grid, &node, &x, &y, 0, 12, 16, 12) == 1 && x == 15 && y == 12);
    x = 91;
    y = 92;
    columns[15] = NULL;
    assert(ps2_func_1D4440(&grid, &node, &x, &y, 0, 12, 16, 12) == -1 && x == 91 && y == 92);
    columns[15] = storage[15];
    parent.level = 0;
    parent.x = 5;
    node.direction = 1;
    node.x = node.y = 1;
    node.level = 1;
    grid.last_x = grid.last_y = 31;
    assert(ps2_func_1D48B0(&grid, &node, &node.y, &y) == 1 && node.y == 5 && y == 10);
    assert(ps2_func_1D48B0(&grid, &node, &x, NULL) == -1 && x == 5);
    node.parent = NULL;
    assert(ps2_func_1D48B0(NULL, &node, NULL, NULL) == 0 &&
           ps2_func_1D4440(NULL, &node, NULL, NULL, 0, 0, 0, 0) == 0);
}

static void check_navigation_initialization(void) {
    uint8_t storage[4][8][16];
    uint8_t *columns[4][8];
    ps2_path_grid_view_t grid = {.width = 1, .height = 1};
    memset(storage, 0xA5, sizeof(storage));
    for(unsigned level = 0; level < 4; ++level) {
        grid.levels[level] = (ps2_path_grid_level_t){columns[level], 8, 8};
        for(unsigned x = 0; x < 8; ++x)
            columns[level][x] = storage[level][x];
    }
    assert(ps2_func_1D2140(&grid) == 1 && storage[0][0][0] == 0 && storage[0][0][1] == 0 &&
           storage[0][1][1] == 15 && storage[1][0][1] == 14 &&
           storage[2][0][1] == 14 && storage[3][0][1] == 14 &&
           storage[1][1][1] == 15 && storage[3][1][0] == 0xA5);
    grid.width = 0;
    assert(ps2_func_1D21B0(&grid, 3, 0, 0) == 1 && storage[3][0][1] == 15);
    grid.width = 2;
    grid.height = 3;
    assert(ps2_func_1D21B0(&grid, -256, 1, 2) == 0 &&
           storage[0][1][4] == 0 && storage[0][1][5] == 0);
    memset(storage, 0xA5, sizeof(storage));
    grid.width = grid.height = 0;
    columns[0][1] = NULL;
    assert(ps2_func_1D21B0(&grid, 1, 0, 0) < 0 && storage[1][0][0] == 0 &&
           storage[1][0][1] == 1 && storage[0][0][0] == 0 && storage[0][0][1] == 15 &&
           storage[0][0][2] == 0xA5);
}

static void check_navigation_reconstruction(void) {
    uint8_t storage[4][8][16], *columns[4][8], outputs[2] = {0x77, 0x88};
    ps2_scn_tile_t tiles[16 * 16] = {{0}};
    uint32_t words[16 * 16] = {0};
    float costs[2] = {0, 1};
    ps2_scn_map_t map = {16, 16, tiles};
    ps2_obstruction_grid_t world = {.width = 16, .height = 16, .tiles = words,
                                    .tile_count = 16 * 16};
    ps2_path_grid_view_t grid = {.width = 16, .height = 16, .last_x = 15, .last_y = 15,
                                  .costs = costs, .source_map = &map, .cost_storage_count = 2,
                                  .bounds = {0, 0, 15, 15}};
    memset(storage, 0xA5, sizeof(storage));
    for(unsigned level = 0; level < 4; ++level) {
        grid.levels[level] = (ps2_path_grid_level_t){columns[level], 8, 8};
        for(unsigned x = 0; x < 8; ++x)
            columns[level][x] = storage[level][x];
    }
    for(unsigned i = 0; i < 16 * 16; ++i) tiles[i].terrain = 1;
    tiles[0].terrain = 0;
    assert(ps2_func_1D29F0(&grid, NULL, 0, 0, outputs) == 1 && outputs[0] == 0);
    tiles[0].terrain = 1;
    words[0] = 0x4000;
    assert(ps2_func_1D29F0(&grid, &world, 0, 0, outputs) == 1 && outputs[0] == 0);
    words[0] = 0;
    world.tile_count = 2;
    grid.last_x = grid.last_y = 1;
    outputs[0] = 0x77;
    assert(ps2_func_1D2460(&grid, &world, 256, 0, 0, outputs, outputs + 1) < 0 &&
           storage[0][0][0] == 4 && storage[0][0][1] == 5 &&
           outputs[0] == 0x77 && outputs[1] == 0x88);
    world.tile_count = 16 * 16;
    grid.last_x = grid.last_y = 15;
    assert(ps2_func_1D2140(&grid) == 1 &&
           ps2_func_1D2320(&grid, &world, 6, 6, 0, 0) == 1 &&
           grid.bounds[0] == 0 && grid.bounds[1] == 0 &&
           grid.bounds[2] == 7 && grid.bounds[3] == 7 &&
           storage[3][0][0] == 12 && storage[3][0][1] == 0x20);
    words[1] = words[17] = 0x4000;
    assert(ps2_func_1D2320(&grid, &world, 0, 0, 6, 6) == 1 &&
           (storage[2][0][1] & 0x40) != 0 && (storage[3][0][1] & 0x40) != 0 &&
           (storage[2][1][1] & 0x20) != 0);
    grid.bounds[0] = 1;
    storage[0][0][0] = 0x87;
    storage[0][0][1] = 0xAA;
    assert(ps2_func_1D2460(&grid, NULL, -256, 0, 0, storage[0][0] + 1, outputs + 1) == 1 &&
           storage[0][0][1] == 0x87 && outputs[1] == 0x87);
    assert(ps2_func_1D2320(&grid, NULL, INT32_MIN, 1, INT32_MIN, 1) == 1 &&
           grid.bounds[0] == INT32_MAX && grid.bounds[2] == INT32_MIN + 1);
}

static void check_path_ignored_ids(void) {
    int32_t initial[128], other[128];
    memset(initial, 0xA5, sizeof(initial));
    memset(other, 0x3C, sizeof(other));
    ps2_path_ignored_ids_view_t state = {.ids = other, .storage_count = 128,
                                        .initial_storage = initial, .initial_storage_count = 128};
    assert(ps2_func_1E6EC0(&state, 17) == 1 && state.count == 1 &&
           state.capacity == 64 && state.ids == initial && initial[0] == 17 &&
           initial[63] == 0 && (uint32_t)initial[64] == 0xA5A5A5A5u &&
           other[0] == 0x3C3C3C3C);
    state.count = state.capacity = 64;
    assert(ps2_func_1E6EC0(&state, -7) == 1 && state.count == 65 &&
           state.capacity == 128 && state.ids == initial && initial[0] == 17 &&
           initial[64] == -7 && (uint32_t)initial[65] == 0xA5A5A5A5u);
    state.count = 0;
    state.capacity = 1;
    state.ids = &state.count;
    state.storage_count = 1;
    assert(ps2_func_1E6EC0(&state, INT32_MAX) == 1 && state.count == INT32_MIN &&
           state.capacity == 1);
    assert(ps2_func_1E6EC0(&state, INT32_MAX) == 1 && state.count == INT32_MIN &&
           state.capacity == 1);
    state.ids = initial;
    state.storage_count = 128;
    state.count = state.capacity = INT32_MIN;
    assert(ps2_func_1E6EC0(&state, 41) == 1 && state.count == INT32_MIN + 1 &&
           state.capacity == INT32_MIN + 64 && initial[0] == 41);
    state.count = state.capacity = 128;
    state.ids = initial;
    state.storage_count = 128;
    assert(ps2_func_1E6EC0(&state, 99) == -1 && state.count == 128 &&
           state.capacity == 192 && (uint32_t)initial[127] == 0xA5A5A5A5u);
}

static void check_path_exclusion_setup(void) {
    ps2_object_registry_t *registry = calloc(1, sizeof(*registry));
    ps2_object_master_t master = {.size_x = 0.5f, .size_y = 0.5f};
    ps2_object_t object = {.master = &master, .x = 1.5f, .y = 2.5f};
    uint32_t words[16] = {0};
    int32_t initial[64], input[] = {3, 5, 3};
    ps2_obstruction_grid_t grid = {.width = 4, .height = 4, .tiles = words,
                                   .tile_count = 16};
    ps2_path_ignored_ids_view_t state = {.initial_storage = initial,
                                        .initial_storage_count = 64};
    assert(registry != NULL);
    registry->capacity = 8;
    registry->objects[3] = &object;
    words[2 * 4 + 1] = 0x40;
    assert(ps2_func_1E6CB0(&state, registry, &grid, 0x101, input, 3, 0) == 1);
    assert(state.enabled == 1 && state.count == 5 && state.capacity == 64 &&
           state.ids == initial && initial[0] == 3 && initial[1] == 5 &&
           initial[2] == 3 && (uint32_t)initial[3] == 0xFC000102u &&
           (uint32_t)initial[4] == 0xFC000102u);
    assert(ps2_func_1E6CB0(&state, registry, &grid, 0, NULL, 3, 0) == 1 &&
           state.enabled == 0 && state.count == 0 && state.capacity == 64);
    assert(ps2_func_1E6CB0(&state, NULL, NULL, 1, NULL, 3, 0) == 1 &&
           state.enabled == 0 && state.count == 0 && state.capacity == 64);
    assert(ps2_func_1E6CB0(&state, NULL, NULL, 1, input, -1, 0) == 1 &&
           state.enabled == 0 && state.count == 0 && state.capacity == 64);
    assert(ps2_func_1E6CB0(&state, registry, &grid, 1, input, 3, 0xff) == 1 &&
           state.count == 3);
    grid.tile_count = 1;
    assert(ps2_func_1E6CB0(&state, registry, &grid, 1, input, 3, 0) == -1 &&
           state.count == 3 && state.enabled == 1);
    grid.tile_count = 16;
    object.x = -1.5f;
    assert(ps2_func_1E6CB0(&state, registry, &grid, 1, input, 3, 0) == 1 &&
           state.count == 3);
    object.x = 1.5f;
    state.capacity = 0;
    state.ids = NULL;
    initial[0] = 3;
    initial[1] = 5;
    initial[2] = 3;
    assert(ps2_func_1E6CB0(&state, registry, &grid, 1, initial, 3, 0) == 1 &&
           state.count == 4 && initial[0] == 3 && initial[1] == 0 &&
           initial[2] == 0 && (uint32_t)initial[3] == 0xFC000102u);
    free(registry);
}

static void check_collision_workspace(void) {
    ps2_obstruction_record_t record = {0};
    ps2_obstruction_record_t *initial[260], *previous[1] = {&record};
    ps2_path_collision_query_view_t state = {.count = 17, .records = previous, .record_slots = 1,
                                            .initial_records = initial, .initial_record_slots = 260};
    for(unsigned i = 0; i < 260; ++i)
        initial[i] = &record;
    assert(ps2_func_1E6FC0(&state, 256, NULL, 0) == 1 &&
           state.capacity == 256 && state.records == initial && state.record_slots == 260 &&
           state.count == 17 && initial[0] == NULL && initial[255] == NULL &&
           initial[256] == &record);
    assert(ps2_func_1E6FC0(&state, 300, previous, 1) == 1 &&
           state.capacity == 300 && state.records == previous && state.record_slots == 1);
    assert(ps2_func_1E6FC0(&state, 299, NULL, 0) == 1 &&
           state.capacity == 300 && state.records == previous);
    state.capacity = 0;
    state.initial_record_slots = 255;
    assert(ps2_func_1E6FC0(&state, 256, NULL, 0) == -1 &&
           state.capacity == 0 && state.records == previous && state.count == 17);
}

static void check_polygon_intersection(void) {
    float line[4] = {0, 3, 6, 3}, edge[4] = {2, 2, 2, 4};
    float points[4][2] = {{2, 2}, {4, 2}, {4, 4}, {2, 4}};
    float near_points[4][2] = {{1, 2}, {2, 2}, {2, 4}, {1, 4}};
    int32_t edge_ids[4] = {17, -7, 19, 23}, metadata = 99;
    ps2_path_polygon_view_t polygon = {.count = 4, .points = points, .point_count = 4};
    ps2_path_polygon_view_t near_polygon = {.count = 4, .points = near_points, .point_count = 4};
    const ps2_path_polygon_view_t *items[2] = {&polygon, &near_polygon};
    ps2_path_polygon_set_view_t set = {.count = 2, .items = items, .item_count = 2};
    float hit[2] = {91, 93};
    int32_t index = 97, polygon_index = 99;
    polygon.edge_ids = edge_ids;
    polygon.edge_count = 4;
    assert(ps2_func_1E4F40(&polygon, 3, 3) == 1 &&
           ps2_func_1E4F40(&polygon, 4, 3) == 0 &&
           ps2_func_1E4F40(&polygon, 3, 4) == 0);
    assert(ps2_func_1E5340(&polygon, 1, &metadata) == 1 && metadata == -7);
    assert(ps2_func_1E5300(&polygon) == 1 && edge_ids[0] == -1 && edge_ids[3] == -1);
    assert(ps2_func_1E3E60(line, edge, hit) == 1 && hit[0] == 2 && hit[1] == 3);
    edge[0] = edge[2] = 8;
    assert(ps2_func_1E3E60(line, edge, hit) == 0 && hit[0] == 2 && hit[1] == 3);
    assert(ps2_func_1E5010(&polygon, 0, line, line + 2, hit, &index) == 1 &&
           index == 0 && hit[0] == 2 && hit[1] == 3);
    line[0] = 2;
    assert(ps2_func_1E5010(&polygon, 0, line, line + 2, hit, &index) == 1 &&
           index == 2 && hit[0] == 4 && hit[1] == 3);
    assert(ps2_func_1E5010(&polygon, 1, line, line + 2, hit, &index) == 1 &&
           index == 0 && hit[0] == 2 && hit[1] == 3);
    polygon.point_count = 2;
    assert(ps2_func_1E5010(&polygon, 0, line, line + 2, hit, &index) == -1 &&
           index == -1);
    polygon.point_count = 4;
    line[0] = 0;
    assert(ps2_func_1E8BA0(&set, 0, line, line + 2, hit, &polygon_index, &index) == 1 &&
           polygon_index == 1 && index == 0 && hit[0] == 1 && hit[1] == 3);
    set.count = 0;
    assert(ps2_func_1E8BA0(&set, 0, line, line + 2, hit, &polygon_index, &index) == 0 &&
           polygon_index == 1 && index == 0 && hit[0] == 1);
    set.count = 2;
    set.item_count = 1;
    assert(ps2_func_1E8BA0(&set, 0, line, line + 2, hit, &polygon_index, &index) == -1 &&
           polygon_index == 0 && hit[0] == 2);
}

static void check_collision_candidates(void) {
    ps2_path_collision_candidate_t pool[256] = {0}, sentinel = {0};
    ps2_path_collision_candidate_t *closed[8] = {0}, *recycled[8] = {0};
    uint8_t used = 0;
    ps2_path_candidate_state_t state = {
        .banks = {{.sentinel = &sentinel, .closed = {
            .items = closed, .capacity = 8, .item_count = 8}}},
        .recycled = {.items = recycled, .capacity = 8, .item_count = 8},
        .pool = pool, .pool_count = 256, .pool_used = &used
    };
    ps2_path_collision_candidate_t *first = NULL, *second = NULL, *out = NULL;
    float point[2] = {1, 0}, target[2] = {6, 0};
    assert(ps2_func_1E82D0(&state, 0, 1, NULL, point, target, 3, 1, 77, 0, &first) == 1);
    point[0] = 2;
    assert(ps2_func_1E82D0(&state, 0, 1, first, point, target, 3, 2, 79, 0, &second) == 1 &&
           sentinel.next == second && second->next == first && first->prev == second &&
           first->estimate == 5 && second->cost == 1 && used == 2);
    assert(ps2_func_1E82D0(&state, 0, 1, first, point, target, 3, 2, 83, 0, &out) == 0 &&
           out == NULL && used == 2);
    assert(ps2_func_1E6B00(&state, 0) == 1 && sentinel.next == NULL &&
           state.banks[0].closed.count == 2 && closed[0] == second && closed[1] == first &&
           first->polygon == -1 && second->edge == -1);
    assert(ps2_func_1E67A0(&state, 0) == 1 && state.banks[0].closed.count == 0 &&
           state.recycled.count == 2 && recycled[0] == second && recycled[1] == first);
    assert(ps2_func_1E82D0(&state, 0, 0, NULL, point, NULL, 7, 9, 89, 0, &out) == 1 &&
           out == first && out->cost == 0 && out->tag == 89 && used == 2 &&
           state.recycled.count == 1 && closed[0] == first);
    assert(ps2_func_1E82D0(&state, 0, 1, NULL, point, NULL, 7, 9, 90, 0, &out) == 0 &&
           out == NULL);
    assert(ps2_func_1E82D0(&state, 0, 1, NULL, point, NULL, 7, 9, 90, 1, &out) == 1 &&
           out == second && sentinel.next == second);
    state.recycled.count = 0;
    used = 255;
    assert(ps2_func_1E82D0(&state, 0, 0, NULL, point, NULL, 7, 9, 91, 0, &out) == 1 &&
           out == &pool[255] && used == 0);
    assert(ps2_func_1E82D0(&state, 0, 0, NULL, point, NULL, 7, 9, 93, 0, &out) == 1 &&
           out == &pool[0] && used == 1);
    sentinel.next = second;
    second->prev = &sentinel;
    second->next = first;
    first->prev = second;
    first->next = NULL;
    state.banks[0].closed.count = 0;
    state.banks[0].closed.item_count = 0;
    assert(ps2_func_1E8A10(&state, 0, second) == -1 &&
           sentinel.next == first && first->prev == &sentinel &&
           state.banks[0].closed.count == 1);
    state.banks[0].closed = (ps2_path_candidate_array_t){.count = 1};
    assert(ps2_func_1E6B00(&state, 0) == -1 && sentinel.next == first &&
           state.banks[0].closed.count == 1 && /* and it stays as it was */
           state.banks[0].closed.capacity == 0);
    sentinel.next = NULL;
    state.banks[0].closed = (ps2_path_candidate_array_t){0};
    state.recycled = (ps2_path_candidate_array_t){0};
    assert(ps2_func_1E82D0(&state, 0, 0, NULL, point, NULL, 7, 9, 97, 0, &out) == 1 &&
           state.banks[0].closed.owned && state.banks[0].closed.capacity == 1);
    assert(ps2_func_1E67A0(&state, 0) == 1 && state.recycled.owned &&
           state.recycled.count == 1 && state.recycled.items[0] == out &&
           state.banks[0].closed.count == 0);
    free(state.banks[0].closed.items);
    free(state.recycled.items);
}

static void check_polygon_insertion(void) {
    ps2_path_polygon_view_t polygon = {
        .count = 4, .capacity = 4, .point_count = 8, .edge_count = 8,
        .points_owned = 1, .edges_owned = 1
    };
    polygon.points = malloc(8 * sizeof(*polygon.points));
    polygon.edge_ids = malloc(8 * sizeof(*polygon.edge_ids));
    assert(polygon.points != NULL && polygon.edge_ids != NULL);
    for(int i = 0; i < 8; ++i) {
        polygon.points[i][0] = (float)i;
        polygon.points[i][1] = (float)(i + 10);
        polygon.edge_ids[i] = i + 100;
    }
    assert(ps2_func_1E5380(&polygon, 5) == 1 && polygon.count == 5 &&
           polygon.capacity == 36 && polygon.points[4][0] == 4 && polygon.edge_ids[4] == 104);
    assert(ps2_func_1E5220(&polygon, polygon.points[4], 1, 197) == 1 &&
           polygon.count == 6 && polygon.capacity == 36 &&
           polygon.points[1][0] == 3 && polygon.points[1][1] == 13 &&
           polygon.edge_ids[1] == 197 && polygon.points[5][0] == 4);
    float point[2] = {7, 17};
    assert(ps2_func_1E5220(&polygon, point, 0, 199) == 1 &&
           polygon.count == 7 && polygon.points[6][0] == 7 && polygon.edge_ids[6] == 199);
    polygon.edge_count = 2;
    assert(ps2_func_1E5220(&polygon, point, 1, 211) == -1 && polygon.count == 8);
    free(polygon.points);
    free(polygon.edge_ids);
}

static void check_polygon_storage(void) {
    ps2_path_polygon_view_t polygon = {.bounds = {71, 73, 79, 83}};
    ps2_path_polygon_shared_view_t shared = {.instances = INT32_MAX};
    ps2_path_polygon_record_t record = {{1, 2, 3, 4}, 197};
    assert(ps2_func_1E3F90(&polygon, &shared) == 1 && shared.instances == INT32_MIN &&
           polygon.capacity == 32 && polygon.record_capacity == 200 && polygon.bounds[0] == 0);
    assert(ps2_func_1E46E0(&polygon, &record, 1) == 1 &&
           ps2_func_1E46E0(&polygon, &record, 257) == 0 && polygon.record_count == 1 &&
           ps2_func_1E46E0(&polygon, &record, 2) == 1 && polygon.record_count == 2 &&
           ps2_func_1E46E0(&polygon, polygon.records, 0) == 1 && polygon.record_count == 3);
    polygon.record_capacity = 3;
    ps2_path_polygon_record_t *original_records = polygon.records;
    assert(ps2_func_1E46E0(&polygon, polygon.records, 0) == -1 &&
           polygon.record_capacity == 3 && polygon.record_count == 3 &&
           polygon.records == original_records && polygon.records[0].id == 197);
    polygon.record_capacity = 3;
    assert(ps2_func_1E46E0(&polygon, &record, 256) == 1 &&
           polygon.record_capacity == 203 && polygon.record_count == 4 &&
           polygon.record_slots == 203 &&
           polygon.records[0].id == 197 && polygon.records[3].bounds[3] == 4);
    assert(ps2_func_1E4090(&polygon, &shared) == 1 &&
           shared.instances == INT32_MAX && polygon.capacity == 32 &&
           polygon.record_count == 4 && polygon.records == NULL);
    shared.instances = 0;
    shared.scratch = malloc(8 * sizeof(*shared.scratch));
    shared.capacity = 8;
    shared.scratch_count = 8;
    shared.owned = 1;
    assert(shared.scratch != NULL && ps2_func_1E4090(&polygon, &shared) == 1 &&
           shared.instances == 0 && shared.scratch == NULL && shared.capacity == 0);
    polygon = (ps2_path_polygon_view_t){.record_count = 1};
    assert(ps2_func_1E46E0(&polygon, &record, 0) == -1 &&
           polygon.record_count == 1 && polygon.record_capacity == 0);
    float borrowed[4][2] = {{0}};
    polygon = (ps2_path_polygon_view_t){
        .records = malloc(sizeof(*polygon.records)), .records_owned = 1,
        .record_count = 1, .record_capacity = 1, .record_slots = 1,
        .points = borrowed, .point_count = 4, .count = 4, .capacity = 4
    };
    shared.instances = 1;
    assert(polygon.records != NULL && ps2_func_1E4090(&polygon, &shared) == -1 &&
           polygon.records == NULL && polygon.points == borrowed && shared.instances == 1 &&
           polygon.count == 4 && polygon.record_count == 1);
}

static void check_polygon_merge(void) {
    ps2_path_polygon_view_t polygon = {0}, other = {0};
    ps2_path_polygon_shared_view_t shared = {0};
    const float duplicate[5][2] = {{5, 5}, {5, 1}, {1, 1}, {1, 5}, {5, 5}};
    float lower[2] = {3, 1}, upper[2] = {7, 5};
    ps2_path_polygon_record_t records[2] = {{{1, 1, 5, 5}, 197}, {{3, 1, 7, 5}, 199}};
    assert(ps2_func_1E3F90(&polygon, &shared) == 1 &&
           ps2_func_1E3F90(&other, &shared) == 1);
    polygon.capacity = 0;
    assert(ps2_func_1E4820(&polygon, duplicate, 5, 5, &shared) == 1 &&
           polygon.count == 5 && polygon.capacity == 21 && polygon.point_count == 21 &&
           polygon.points[4][0] == polygon.points[0][0] &&
           polygon.points[4][1] == polygon.points[0][1] && ps2_func_1E5300(&polygon) == 1);
    assert(ps2_func_1E4140(&other, lower, upper) == 1 &&
           ps2_func_1E46E0(&polygon, records, 1) == 1 &&
           ps2_func_1E46E0(&other, records, 1) == 1 &&
           ps2_func_1E46E0(&other, records + 1, 1) == 1);
    float (*scratch)[2] = shared.scratch;
    assert(ps2_func_1E4EB0(&polygon, &other, &shared) == 1 &&
           polygon.count == 4 && polygon.record_count == 2 && polygon.records[1].id == 199 &&
           polygon.bounds[0] == 1 && polygon.bounds[2] == 7 && polygon.edge_ids[0] == -1 &&
           ps2_func_1E4EB0(&polygon, &other, &shared) == 1 &&
           shared.scratch == scratch && polygon.record_count == 2);
    assert(ps2_func_1E4090(&other, &shared) == 1 && shared.instances == 1 &&
           shared.scratch == scratch && ps2_func_1E4090(&polygon, &shared) == 1 &&
           shared.instances == 0 && shared.scratch == NULL);
    const float line[4][2] = {{0, 0}, {1, 0}, {2, 0}, {3, 0}};
    assert(ps2_func_1E3F90(&polygon, &shared) == 1 &&
           ps2_func_1E4820(&polygon, line, 4, 4, &shared) == 1 &&
           polygon.count == 2 && polygon.points[0][0] == 3 && polygon.points[1][0] == 0 &&
           ps2_func_1E4090(&polygon, &shared) == 1);
    float borrowed[1][2] = {{1, 1}}, tiny_scratch[1][2];
    const float duplicates[4][2] = {{1, 1}, {1, 1}, {1, 1}, {1, 1}};
    const float distinct[1][2] = {{2, 2}};
    polygon = (ps2_path_polygon_view_t){
        .count = 1, .capacity = 1, .points = borrowed, .point_count = 1
    };
    shared = (ps2_path_polygon_shared_view_t){
        .scratch = tiny_scratch, .capacity = 5, .scratch_count = 1
    };
    assert(ps2_func_1E4820(&polygon, duplicates, 4, 4, &shared) == 1 &&
           polygon.count == 1 && ps2_func_1E4820(&polygon, distinct, 1, 1, &shared) == -1 &&
           polygon.count == 1 && tiny_scratch[0][0] == 1);
}

static void check_polygon_bank(void) {
    ps2_path_polygon_view_t pool[4] = {{0}}, *initial[256], *out = NULL;
    ps2_path_polygon_shared_view_t shared = {0};
    ps2_path_polygon_bank_view_t bank = {
        .initial_polygons = initial, .initial_polygon_slots = 256,
        .pool = pool, .pool_count = 4, .shared = &shared
    };
    int32_t index = 97;
    for(unsigned i = 0; i < 256; ++i)
        initial[i] = pool;
    assert(ps2_func_1E8200(&bank, &index, &out) == 1 &&
           index == 0 && out == pool && bank.count == 1 && bank.capacity == 256 &&
           initial[1] == NULL && pool[0].capacity == 32 && shared.instances == 1);
    pool[0].record_count = 7;
    bank.count = 0;
    assert(ps2_func_1E8200(&bank, &index, &out) == 1 &&
           out == pool && pool[0].record_count == 7 && shared.instances == 1);
    initial[1] = pool + 1;
    bank.count = 0;
    assert(ps2_func_1E8200(&bank, &bank.count, &out) == 1 &&
           bank.count == 1 && out == pool + 1 && shared.instances == 1);
    bank.count = 254;
    initial[254] = pool;
    assert(ps2_func_1E8200(&bank, &index, &out) == 1 &&
           index == 254 && bank.count == 255 && out == pool);
    assert(ps2_func_1E8200(&bank, &index, &out) == -1 &&
           index == 255 && bank.count == 255 && bank.capacity == 512 &&
           bank.polygons == NULL && bank.polygon_slots == 0 && out == pool);
    ps2_path_polygon_view_t *incoming[1] = {pool};
    assert(ps2_func_1E6F50(&bank, 512, incoming, 1) == 1 &&
           bank.capacity == 768 && bank.polygons == incoming && bank.polygon_slots == 1 &&
           ps2_func_1E6F50(&bank, 767, NULL, 0) == 1 && bank.polygons == incoming);
    bank.capacity = INT32_MAX;
    assert(ps2_func_1E6F50(&bank, INT32_MAX, incoming, 1) == 1 &&
           bank.capacity == INT32_MAX && bank.polygons == incoming);
    bank.capacity = 0;
    bank.initial_polygon_slots = 255;
    assert(ps2_func_1E6F50(&bank, 1, NULL, 0) == -1 &&
           bank.capacity == 0 && bank.polygons == incoming);
    assert(ps2_func_1E4090(pool, &shared) == 1 && shared.instances == 0);

    bank = (ps2_path_polygon_bank_view_t){
        .initial_polygons = initial, .initial_polygon_slots = 256,
        .pool = pool, .pool_count = 4, .shared = &shared
    };
    float bounds[3][4] = {{4, 3, 5, 4}, {3, 2, 4, 3}, {1, 4, 6, 6}};
    ps2_path_polygon_record_t record = {{4, 3, 5, 4}, 197};
    for(unsigned i = 0; i < 3; ++i) {
        assert(ps2_func_1E8200(&bank, &index, &out) == 1 &&
               ps2_func_1E4140(out, bounds[i], bounds[i] + 2) == 1 &&
               ps2_func_1E46E0(out, &record, 1) == 1);
        ++record.id;
    }
    float lower[2] = {0, 0}, upper[2] = {2, 5};
    assert(ps2_func_1E7EC0(&bank, lower, upper, &index) == 1 &&
           index == 0 && bank.count == 1 && initial[0] == pool + 2 &&
           pool[2].record_count == 3 && shared.instances == 3 &&
           initial[1] == pool + 1 && initial[2] == pool);
    lower[0] = lower[1] = 20;
    upper[0] = upper[1] = 21;
    assert(ps2_func_1E7EC0(&bank, lower, upper, &index) == 1 &&
           index == 1 && bank.count == 2 && initial[1] == pool + 1 &&
           pool[1].record_count == 0 && shared.instances == 3);
    float contained_lower[2] = {20.25f, 20.25f}, contained_upper[2] = {20.75f, 20.75f};
    float (*points)[2] = pool[1].points;
    assert(ps2_func_1E7EC0(&bank, contained_lower, contained_upper, &index) == 1 &&
           index == 1 && bank.count == 2 && pool[1].points == points && pool[1].count == 4);
    initial[0] = NULL;
    index = 97;
    assert(ps2_func_1E7EC0(&bank, lower, upper, &index) == -1 &&
           index == 97 && bank.count == 2);
    for(unsigned i = 0; i < 3; ++i)
        assert(ps2_func_1E4090(pool + i, &shared) == 1);
    assert(shared.instances == 0 && shared.scratch == NULL);
}

static void check_polygon_grid_input(void) {
    ps2_scn_tile_t tiles[64] = {{0}};
    uint32_t words[64] = {0};
    ps2_object_t **items[64] = {0};
    ps2_scn_map_t map = {.width = 8, .height = 8, .tiles = tiles};
    ps2_map_objects_t objects = {.map = &map, .items = items};
    ps2_obstruction_grid_t grid = {.width = 8, .height = 8, .tiles = words, .tile_count = 64};
    ps2_path_polygon_view_t pool[8] = {{0}}, *initial[256] = {0}, *polygon;
    ps2_path_polygon_shared_view_t shared = {0};
    ps2_path_polygon_bank_view_t bank = {
        .initial_polygons = initial, .initial_polygon_slots = 256,
        .pool = pool, .pool_count = 8, .shared = &shared
    };
    ps2_path_ignored_ids_view_t ignored = {0};
    ps2_path_polygon_input_view_t input = {
        .bank = &bank, .grid = &grid, .map_objects = &objects, .ignored = &ignored,
        .bounds = {2, 2, 4, 2}
    };
    int32_t hint, whitelist = 197;
    float lower[2] = {0, 0}, upper[2] = {1, 1};
    ps2_path_pair_t pair = {.vectors = {{1, 0, 0}, {0, 0, 0}}};
    ps2_object_vtable_t methods = {
        .ignore_obstruction = ps2_func_13B6F0, .is_moving = ps2_func_1E0270
    };
    ps2_object_master_t master = {.size_x = 0.5f, .size_y = 0.5f, .size_z = 1};
    ps2_object_t object = {.vtable = &methods, .master = &master, .id = 197,
                           .x = 3.5f, .y = 3.5f, .fBC = &pair};
    ps2_object_t *occupants[1] = {&object};
    objects.pools[0].width = 1;
    tiles[27].f0D = 1;
    items[27] = occupants;
    assert(ps2_func_1E8200(&bank, &hint, &polygon) == 1 &&
           ps2_func_1E4140(polygon, lower, upper) == 1 &&
           ps2_func_1E7C60(&input, tiles + 27, &hint, 1, NULL, 0, 0, 0.25f) == 1 &&
           polygon->record_count == 0);
    assert(ps2_func_1E7C60(&input, tiles + 27, &hint, 1, &whitelist, 1, 1, 0.25f) == 1 &&
           polygon->record_count == 1 && polygon->records[0].id == 197 &&
           polygon->records[0].bounds[0] == 2.75f && polygon->count == 4);
    ignored.ids = &whitelist;
    ignored.count = 1;
    ignored.storage_count = 1;
    methods.is_moving = NULL;
    assert(ps2_func_1E7C60(&input, tiles + 27, &hint, 1, NULL, 0, 0, 0.25f) == 1 &&
           ps2_func_1E7C60(&input, tiles + 27, &hint, 1, &whitelist, 1, 1, 0.25f) == 1 &&
           polygon->record_count == 1);
    ignored.count = 0;
    assert(ps2_func_1E7C60(&input, tiles + 27, &hint, 1, NULL, 0, 0, 0.25f) == -1);
    methods.is_moving = ps2_func_1E0270;
    master.size_z = 0;
    assert(ps2_func_1E7C60(&input, tiles + 27, NULL, 1, NULL, 0, 0, 0.25f) == 1);
    master.size_z = 1;
    pair.vectors[0][0] = 0;
    master.size_x = 1;
    assert(ps2_func_1E7C60(&input, tiles + 27, &hint, 1, NULL, 0, 0, 0.25f) == 1 &&
           bank.count == 2 && pool[1].record_count == 1 && pool[1].bounds[0] == 2.25f);
    tiles[27].f0D = 0;
    words[18] = words[19] = 1;
    ignored.count = -1;
    assert(ps2_func_1E7910(&input, 2, 2, input.bounds, 0xff, &hint,
                           1, NULL, 0, 0, 0.25f) == 1 && pool[0].record_count == 1);
    ignored.count = 0;
    assert(ps2_func_1E7100(&input, 0, 1, NULL, 0, 0, 0.25f) == 1 &&
           bank.count == 1 && initial[0]->record_count == 2 &&
           initial[0]->bounds[0] == 1.75f && initial[0]->bounds[2] == 4.25f);
    for(unsigned i = 0; i < 8; ++i)
        if(pool[i].points != NULL)
            assert(ps2_func_1E4090(pool + i, &shared) == 1);

    ps2_scn_tile_t wide_tiles[400] = {{0}};
    uint32_t wide_words[400] = {0};
    map = (ps2_scn_map_t){.width = 200, .height = 2, .tiles = wide_tiles};
    objects.map = &map;
    grid = (ps2_obstruction_grid_t){
        .width = 200, .height = 2, .tiles = wide_words, .tile_count = 400
    };
    input.bounds[0] = 2;
    input.bounds[1] = 0;
    input.bounds[2] = 99;
    input.bounds[3] = 1;
    assert(ps2_func_1E7620(&input, 0xff, 1, NULL, 0, 0, 0.25f) == 0 &&
           input.bounds[0] == 2 && input.bounds[2] == 99);
    input.bounds[2] = 98;
    assert(ps2_func_1E7620(&input, 0xff, 1, NULL, 0, 0, 0.25f) == 1 &&
           input.bounds[0] == 0 && input.bounds[2] == 100 &&
           input.bounds[1] == 0 && input.bounds[3] == 1);
    input.bank = NULL;
    assert(ps2_func_1E7C60(&input, wide_tiles, NULL, 1, NULL, 0, 0, 0.25f) == 1);
}

static void check_polygon_rectangles(void) {
    float points[8][2] = {{1, 1}, {5, 5}}, other_points[4][2];
    int32_t ids[8] = {71, 73, 79, 83};
    ps2_path_polygon_view_t polygon = {
        .count = 6, .capacity = 8, .points = points, .point_count = 8,
        .edge_ids = ids, .edge_count = 8, .record_count = 7
    };
    ps2_path_polygon_view_t other = {
        .capacity = 4, .points = other_points, .point_count = 4
    };
    float lower[2] = {2, 2}, upper[2] = {4, 4};
    uint8_t outside[4] = {91, 92, 93, 94};
    assert(ps2_func_1E4140(&polygon, points[0], points[1]) == 1 &&
           polygon.count == 4 && polygon.record_count == 0 &&
           points[0][0] == 5 && points[0][1] == 5 && points[1][1] == 1 &&
           points[2][0] == 1 && points[3][1] == 5 && ids[0] == 71 && ids[3] == 83);
    assert(ps2_func_1E4200(&polygon, lower, upper, outside) == 3 &&
           outside[0] == 0 && outside[3] == 0);
    lower[0] = lower[1] = 0;
    upper[0] = upper[1] = 2;
    assert(ps2_func_1E4200(&polygon, lower, upper, outside) == 2 &&
           outside[0] == 1 && outside[1] == 1 && outside[2] == 0 && outside[3] == 1);
    upper[0] = upper[1] = 6;
    assert(ps2_func_1E4200(&polygon, lower, upper, outside) == 1 && outside[2] == 1);
    lower[1] = 2;
    upper[1] = 4;
    assert(ps2_func_1E4200(&polygon, lower, upper, outside) == 1 &&
           ps2_func_1E4140(&other, lower, upper) == 1 &&
           ps2_func_1E4520(&polygon, &other) == 1);
    lower[0] = lower[1] = 6;
    upper[0] = upper[1] = 7;
    outside[0] = 97;
    assert(ps2_func_1E4200(&polygon, lower, upper, outside) == 0 && outside[0] == 97 &&
           ps2_func_1E4200(NULL, NULL, NULL, NULL) == 0);
    float reverse_points[4][2] = {{1, 5}, {1, 1}, {5, 1}, {5, 5}};
    float touching_points[2][2] = {{5, 3}, {6, 3}}, hit[2];
    ps2_path_polygon_view_t reverse = {
        .count = 4, .points = reverse_points, .point_count = 4, .bounds = {1, 1, 5, 5}
    };
    ps2_path_polygon_view_t touching = {
        .count = 2, .points = touching_points, .point_count = 2, .bounds = {5, 3, 6, 3}
    };
    int32_t edge;
    assert(ps2_func_1E5010(&touching, 1, reverse_points[2], reverse_points[3], hit, &edge) == 1 &&
           ps2_func_1E4520(&reverse, &touching) == 0);
    lower[0] = lower[1] = 2;
    upper[0] = upper[1] = 4;
    polygon.points = NULL;
    assert(ps2_func_1E4200(&polygon, lower, upper, outside) == -1 && outside[0] == 1);
    assert(ps2_func_1E4140(&polygon, lower, NULL) == -1 &&
           polygon.count == 0 && polygon.record_count == 0 &&
           polygon.bounds[0] == 2 && polygon.bounds[1] == 2 && polygon.bounds[2] == 5);
}

static void check_polygon_direction_queries(void) {
    float points[4][2] = {{1, 1}, {5, 1}, {5, 5}, {1, 5}};
    ps2_path_polygon_record_t records[2] = {
        {.bounds = {1, 1, 5, 5}, .id = 17}, {.bounds = {1, 1, 5, 5}, .id = 19}
    };
    ps2_path_polygon_view_t polygon = {
        .count = 4, .points = points, .point_count = 4,
        .record_count = 2, .records = records, .record_slots = 2
    };
    float point[2] = {3, 3}, hit[2] = {91, 93};
    int32_t record = 97, face = 99, edge = 101;
    assert(ps2_func_1E6130(&polygon, point) == 1 &&
           ps2_func_1E5450(&polygon, point, 0, -1, hit, &record, &face) == 1 &&
           hit[0] == 3 && hit[1] == 1 && record == 0 && face == 2);
    point[1] = 5;
    assert(ps2_func_1E6130(&polygon, point) == 0 &&
           ps2_func_1E5450(&polygon, point, 0, -1, hit, &record, &face) == 1 &&
           hit[1] == 5 && record == 0 && face == 0 &&
           ps2_func_1E5450(&polygon, point, 0, 0, hit, &record, &face) == 1 &&
           hit[1] == 5 && record == 1);
    polygon.record_count = 1;
    assert(ps2_func_1E5450(&polygon, point, 0, 0, hit, &record, &face) == 1 &&
           hit[1] == 1 && record == 0 && face == 2);
    point[0] = 0;
    hit[1] = 93;
    assert(ps2_func_1E5450(&polygon, point, 1, -1, hit, &record, &face) == 0 &&
           hit[0] == 0 && hit[1] == 93 && record == 0 && face == 2);
    point[0] = 3;
    point[1] = 3;
    assert(ps2_func_1E5950(&polygon, point, 2, hit, &edge) == 1 &&
           hit[0] == 1 && hit[1] == 93 && edge == 0 &&
           ps2_func_1E5950(&polygon, point, 3, hit, &edge) == 1 &&
           hit[0] == 5 && edge == 2);
    point[0] = 1;
    assert(ps2_func_1E5950(&polygon, point, 0, hit, &edge) == 1 &&
           hit[1] == 3 && edge == 0 &&
           ps2_func_1E5450(NULL, NULL, -1, 0, NULL, NULL, NULL) == 0 &&
           ps2_func_1E5950(NULL, NULL, 4, NULL, NULL) == 0);
    polygon.points = NULL;
    assert(ps2_func_1E5950(&polygon, point, 2, hit, &edge) == -1 && hit[1] == 3);
    polygon.records = NULL;
    assert(ps2_func_1E6130(&polygon, point) == -1 &&
           ps2_func_1E5450(&polygon, point, 1, 0, hit, &record, &face) == -1);
}

static void check_collision_frontier(void) {
    uint32_t words[256];
    ps2_obstruction_grid_t grid = {.width = 16, .height = 16, .tiles = words, .tile_count = 256};
    ps2_obstruction_pool_t *pool = ps2_obstruction_pool_create(64, 64);
    ps2_obstruction_view_t *manager = ps2_obstruction_view_create(&grid, pool);
    ps2_obstruction_query_geometry_t geometry = {0};
    ps2_path_collision_query_view_t query = {.obstructions = manager};
    ps2_path_polygon_input_view_t input = {.bounds = {0, 0, 15, 15}};
    ps2_path_collision_candidate_t sentinels[2] = {{0}}, candidate_pool[256] = {{0}};
    uint8_t used = 0, changed = 97;
    ps2_path_candidate_state_t candidates = {
        .banks = {{.sentinel = sentinels}, {.sentinel = sentinels + 1}},
        .pool = candidate_pool, .pool_count = 256, .pool_used = &used
    };
    ps2_path_collision_frontier_view_t frontier = {
        .candidates = &candidates, .query = &query, .input = &input
    };
    float points[4][2] = {{1, 1}, {12, 1}, {12, 12}, {1, 12}};
    ps2_path_polygon_record_t record = {.bounds = {1, 1, 3, 3}};
    ps2_path_polygon_view_t polygon = {
        .count = 4, .points = points, .point_count = 4,
        .records = &record, .record_slots = 1
    };
    ps2_path_node_t nodes[4] = {{0}};
    float start[2] = {2, 2}, target[2] = {9, 9};
    int32_t count = 91, faces[4] = {93, 95, 97, 99};
    assert(pool != NULL && manager != NULL);
    manager->query_geometry = &geometry;
    for(unsigned i = 0; i < 256; ++i)
        words[i] = 1;
    for(unsigned mode = 0; mode < 3; ++mode) {
        words[85] = mode == 1 ? 0 : 1;
        assert(ps2_func_1EA7E0(&frontier, &polygon, start, mode == 2 ? NULL : target,
                                NULL, 0, 0, 1, 8, 0, 1, nodes, 4, faces, 4,
                                mode == 2 ? 1 : 4, &count, NULL, 0, &changed) ==
               (mode == 2 ? 4 : 0));
        assert(count == (mode == 2 ? 1 : 0) &&
               nodes[0].f20 == (mode == 1 ? 3 : 2) &&
               nodes[0].vectors[0][0] == 2 && nodes[0].vectors[0][2] == 2);
        if(mode != 2)
            assert(nodes[0].vectors[nodes[0].f20 - 1][0] == 9 &&
                   nodes[0].vectors[nodes[0].f20 - 1][2] == 9);
        else
            assert(changed == 1 && nodes[0].vectors[1][0] == 2 &&
                   nodes[0].vectors[1][2] == 1 && nodes[1].f20 == 0 &&
                   candidates.banks[1].closed.count == 2 && sentinels[1].next == NULL);
        assert(ps2_func_1EE070(manager) == 1 && words[85] == (mode == 1 ? 0 : 1));
        float (*retained)[3] = nodes[0].vectors;
        uint8_t capacity = nodes[0].f21;
        assert(ps2_func_1EB210(nodes, 4) == 1 && nodes[0].vectors == retained &&
               nodes[0].f21 == capacity);
        for(unsigned i = 0; i < 4; ++i)
            assert(ps2_func_1FDFC0(nodes + i) == 1);
    }
    polygon.record_count = 1;
    assert(ps2_func_1EA7E0(&frontier, &polygon, start, target, NULL, 0, 0, 1, 8,
                            0, 1, nodes, 4, faces, 4, 4, &count, NULL, 0, &changed) == 3 &&
           count == 0 && changed == 0 && nodes[0].f20 == 0);
    assert(ps2_func_1EA7E0(&frontier, &polygon, start, NULL, NULL, 1, 0, 1, 8,
                            0, 1, nodes, 4, faces, 4, 4, &count, NULL, 0, &changed) == 5 &&
           count > 0 && changed == 1 && nodes[0].f20 >= 2);
    assert(ps2_func_1EE070(manager) == 1);
    for(unsigned i = 0; i < 4; ++i)
        assert(ps2_func_1FDFC0(nodes + i) == 1);
    nodes[3].f20 = 7;
    assert(ps2_func_1EB250(nodes, 3) == -1 && nodes[0].f20 == 0 &&
           nodes[2].f20 == 0 && nodes[3].f20 == 7 &&
           ps2_func_1EB250(nodes, 4) == 1 && nodes[3].f20 == 0);
    assert(ps2_func_1EA7E0(NULL, NULL, NULL, NULL, NULL, 0, 0, 1, 1, 0, 1,
                            NULL, 0, NULL, 0, 0, &count, NULL, 0, &changed) == 6 &&
           count == 0 && changed == 0);
    for(unsigned i = 0; i < 2; ++i)
        free(candidates.banks[i].closed.items);
    free(candidates.recycled.items);
    ps2_obstruction_view_release(manager);
    ps2_obstruction_pool_release(pool);
}

static void check_collision_search(void) {
    uint32_t words[256];
    ps2_obstruction_grid_t grid = {.width = 16, .height = 16, .tiles = words, .tile_count = 256};
    ps2_obstruction_pool_t *pool = ps2_obstruction_pool_create(64, 64);
    ps2_obstruction_view_t *manager = ps2_obstruction_view_create(&grid, pool);
    ps2_obstruction_query_geometry_t geometry = {0};
    ps2_obstruction_record_t *query_records[256];
    ps2_path_collision_query_view_t query = {
        .obstructions = manager, .initial_records = query_records, .initial_record_slots = 256
    };
    ps2_path_polygon_view_t polygon_pool[16] = {{0}}, *polygons[256] = {0};
    ps2_path_polygon_shared_view_t shared = {0};
    ps2_path_polygon_bank_view_t bank = {
        .polygons = polygons, .capacity = 256, .polygon_slots = 256,
        .pool = polygon_pool, .pool_count = 16, .shared = &shared
    };
    int32_t ids[64] = {0};
    ps2_path_ignored_ids_view_t ignored = {
        .ids = ids, .capacity = 64, .storage_count = 64,
        .initial_storage = ids, .initial_storage_count = 64
    };
    ps2_scn_tile_t tiles[256] = {{0}};
    ps2_object_t **items[256] = {0};
    ps2_scn_map_t map = {.width = 16, .height = 16, .tiles = tiles};
    ps2_map_objects_t map_objects = {.map = &map, .items = items};
    ps2_object_registry_t registry = {.capacity = 32, .map = &map, .timestamp = 123};
    ps2_path_polygon_input_view_t input = {
        .bank = &bank, .grid = &grid, .map_objects = &map_objects, .ignored = &ignored,
        .bounds = {0, 0, 15, 15}
    };
    ps2_path_collision_candidate_t sentinels[2] = {{0}}, candidate_pool[256] = {{0}};
    uint8_t used = 0;
    ps2_path_candidate_state_t candidates = {
        .banks = {{.sentinel = sentinels}, {.sentinel = sentinels + 1}},
        .pool = candidate_pool, .pool_count = 256, .pool_used = &used
    };
    ps2_path_node_t routes[8] = {{0}}, output = {0};
    ps2_path_collision_search_view_t search = {
        .candidates = &candidates, .query = &query, .input = &input,
        .registry = &registry, .ignored = &ignored, .routes = {routes, routes + 4},
        .route_slots = {4, 4}, .limit = 32
    };
    float costs[32], start[3] = {2, 91, 2}, target[3] = {13, 97, 13};
    assert(pool != NULL && manager != NULL);
    manager->query_geometry = &geometry;
    for(unsigned i = 0; i < 256; ++i)
        words[i] = 1;
    for(unsigned i = 0; i < 32; ++i)
        costs[i] = 1;
    for(unsigned i = 0; i < 4; ++i) {
        manager->query_boundaries[i] = ps2_func_1F2320(pool);
        assert(manager->query_boundaries[i] != NULL);
    }
    assert(ps2_func_1E9150(&search, -1, 1, &output, 1, -2, NULL, 0, 0,
                            2, 2, 0, 13, 13, 0, 2) == 1 &&
           output.f20 == 2 && output.vectors[0][0] == 2 &&
           output.vectors[1][2] == 13 && candidates.banks[0].closed.count == 2 &&
           sentinels[0].next == NULL && manager->query_radius_mode == 0);
    float (*retained)[3] = output.vectors;
    uint8_t capacity = output.f21;
    assert(ps2_func_1E9150(&search, -1, 1, &output, 1, -2, NULL, 0, 0,
                            2, 2, 0, 2, 2, 0, 2) == 0 &&
           output.f20 == 2 && output.vectors == retained);
    registry.capacity = 0;
    assert(ps2_func_1FE0A0(&search, start, target, 1, NULL, 0, NULL, 0, 0,
                            &output, 0, 0, costs, 32, 0, -2) == -1 &&
           output.f20 == 2 && output.vectors == retained);
    registry.capacity = 32;
    assert(ps2_func_1E9150(&search, -1, 1, NULL, 0, -2, NULL, 0, 0,
                            2, 2, 0, 13, 13, 0, 2) == 4 &&
           input.bounds[0] == -1 && input.bounds[3] == -1);
    output.f14 = 77;
    assert(ps2_func_1FE0A0(&search, start, target, -1, NULL, 1, NULL, 0, 0,
                            &output, 0, 0, costs, 32, 0, -2) == 4 &&
           output.f20 == 0 && output.f14 == 77 &&
           output.vectors == retained && output.f21 == capacity);
    assert(ps2_func_1FE0A0(&search, start, target, -1, NULL, 0, NULL, 0, 0,
                            &output, 0, 0, costs, 31, 0, -2) == -1 &&
           output.f14 == 123 && input.bounds[0] == -1);
    assert(ps2_func_1FE0A0(&search, start, target, -1, NULL, -1, NULL, -1, 0,
                            &output, 0, 0, costs, 32, 0, -2) == 1 &&
           output.f20 == 2 && output.f14 == 123 &&
           output.vectors == retained && ignored.enabled == 0 && ignored.count == 0 &&
           output.vectors[0][1] == 0 && output.vectors[1][1] == 0);
    for(unsigned i = 0; i < 8; ++i)
        assert(ps2_func_1FDFC0(routes + i) == 1);
    assert(ps2_func_1FDFC0(&output) == 1);
    for(unsigned i = 0; i < 16; ++i)
        assert(ps2_func_1E4090(polygon_pool + i, &shared) == 1);
    for(unsigned i = 0; i < 2; ++i)
        free(candidates.banks[i].closed.items);
    free(candidates.recycled.items);
    ps2_obstruction_view_release(manager);
    ps2_obstruction_pool_release(pool);
}

static void check_parent_chain_route(void) {
    uint32_t tiles[64];
    ps2_obstruction_grid_t grid = {.width = 8, .height = 8, .tiles = tiles, .tile_count = 64};
    ps2_obstruction_pool_t *pool = ps2_obstruction_pool_create(64, 64);
    ps2_obstruction_view_t *manager = ps2_obstruction_view_create(&grid, pool);
    ps2_obstruction_query_geometry_t geometry = {0};
    ps2_path_collision_query_view_t query = {.obstructions = manager};
    ps2_path_collision_candidate_t chain[3] = {
        {.point = {6, 1}, .parent = chain + 1},
        {.point = {2, 4}, .parent = chain + 2},
        {.point = {1, 1}}
    };
    ps2_path_node_t output = {0};
    float old[3] = {91, 92, 93};
    assert(pool != NULL && manager != NULL);
    manager->query_geometry = &geometry;
    for(unsigned i = 0; i < 64; ++i)
        tiles[i] = 1;
    tiles[26] = 0;
    assert(ps2_func_1EB0D0(NULL, NULL, NULL, 1, 1, NULL, 0) == 1 &&
           ps2_func_1FD630(&output, old) == 1 &&
           ps2_func_1EB0D0(&query, &output, chain, 1, 1, NULL, 0) == 1 &&
           chain[0].parent == chain + 2 && chain[1].parent == chain + 2 &&
           output.f20 == 3 && output.vectors[0][0] == 1 && output.vectors[1][0] == 6 &&
           output.vectors[2][0] == 91 && manager->temporary_count == 0);
    assert(ps2_func_1FDFC0(&output) == 1);
    chain[0].parent = chain + 1;
    tiles[26] = 1;
    tiles[12] = 0;
    assert(ps2_func_1EB0D0(&query, &output, chain, 1, 1, NULL, 0) == 1 &&
           chain[0].parent == chain + 1 && output.f20 == 3 &&
           output.vectors[0][0] == 1 && output.vectors[1][1] == 0 &&
           output.vectors[1][2] == 4 && manager->temporary_head != NULL);
    assert(ps2_func_1EE070(manager) == 1 && tiles[12] == 0 &&
           ps2_func_1FDFC0(&output) == 1);
    assert(ps2_func_1EB0D0(NULL, &output, chain, 1, 1, NULL, 0) == -1 &&
           output.f20 == 0 && chain[0].parent == chain + 1);
    ps2_obstruction_view_release(manager);
    ps2_obstruction_pool_release(pool);
}

static void check_local_collision_path(void) {
    uint32_t tiles[64] = {0};
    ps2_obstruction_grid_t grid = {.width = 8, .height = 8, .tiles = tiles, .tile_count = 64};
    ps2_obstruction_pool_t *pool = ps2_obstruction_pool_create(16, 16);
    ps2_obstruction_view_t *query = ps2_obstruction_view_create(&grid, pool);
    ps2_obstruction_query_geometry_t geometry = {0};
    ps2_obstruction_record_t obstacles[2] = {
        {.kind = 3, .active = 1, .id = 17, .directions = {0, 1, 2, 3},
         .geometry = {3, 3, 5, 5}},
        {.kind = 3, .active = 1, .id = 19, .directions = {0, 1, 2, 3},
         .geometry = {3, 3, 5, 5}}
    };
    ps2_obstruction_record_t *records[8], *items[2] = {obstacles, obstacles + 1};
    ps2_path_collision_query_view_t state = {.obstructions = query, .records = records,
                                            .capacity = 8, .record_slots = 8};
    float start[2] = {1, 4}, target[2] = {7, 4}, vertices[8][3] = {{91, 92, 93}};
    ps2_path_node_t node = {.vectors = vertices, .f20 = 1, .f21 = 8, .f10 = 97};
    assert(pool != NULL && query != NULL);
    query->query_geometry = &geometry;
    for(unsigned i = 0; i < 64; ++i)
        tiles[i] = 1;
    assert(ps2_func_1E7020(&state, 0.25f) == 1 &&
           ps2_func_1E7070(&state, 0.25f, 7.75f) == 1 &&
           ps2_func_1E7070(&state, NAN, 4) == 0);
    assert(ps2_func_1E8CD0(&state, start, target, 0.25f, 1, -1, &node, -2, NULL, 0) == 1 &&
           node.f20 == 3 && vertices[0][0] == 91 && vertices[1][0] == 1 &&
           vertices[1][1] == 0 && vertices[2][0] == 7 && node.f10 == 97);
    query->cells[0].records = items;
    query->cells[0].count = 1;
    query->cells[0].capacity = 2;
    node.f20 = 0;
    assert(ps2_func_1E8CD0(&state, start, target, 0.25f, 1, -1, &node, -2, NULL, 0) == 1 &&
           node.f20 == 3 && vertices[1][0] == 4 && vertices[1][2] < 3 &&
           vertices[2][0] == 7);
    node.f20 = 0;
    query->cells[0].count = 2;
    assert(ps2_func_1E8CD0(&state, start, target, 0.25f, 1, -1, &node, -2, NULL, 0) == 0 &&
           node.f20 == 0 && state.count == 2);
    obstacles[0].id = -1;
    assert(ps2_func_1E8CD0(&state, start, target, 0.25f, 1, -1, &node, -2, NULL, 0) == 1 &&
           node.f20 == 3);
    state.obstructions = NULL;
    assert(ps2_func_1E7020(&state, 3) == -1 &&
           state.bounds[0] == 3 && state.bounds[1] == 0.25f && state.bounds[2] == 7.75f);
    ps2_obstruction_view_release(query);
    ps2_obstruction_pool_release(pool);
}

static void check_map_generated_navigation_route(void) {
    uint8_t storage[4][16][32], *columns[4][16];
    ps2_scn_tile_t tiles[16 * 16] = {{0}};
    uint32_t words[16 * 16] = {0};
    float costs[1] = {1};
    ps2_scn_map_t map = {16, 16, tiles};
    ps2_obstruction_grid_t world = {.width = 16, .height = 16, .tiles = words,
                                    .tile_count = 16 * 16};
    ps2_path_search_node_t pool[88] = {{0}}, *detached, *node;
    ps2_path_node_t polyline = {0};
    ps2_path_grid_view_t grid = {.width = 16, .height = 16, .last_x = 15, .last_y = 15,
                                  .costs = costs, .source_map = &map, .cost_storage_count = 1,
                                  .initialization_last = {1, 1}, .free_nodes = pool};
    for(unsigned level = 0; level < 4; ++level) {
        grid.levels[level] = (ps2_path_grid_level_t){columns[level], 16, 16};
        for(unsigned x = 0; x < 16; ++x)
            columns[level][x] = storage[level][x];
    }
    for(unsigned i = 0; i < 87; ++i) pool[i].next = pool + i + 1;
    words[1] = words[17] = 0x4000;
    assert(ps2_func_1D2140(&grid) == 1 &&
           ps2_func_1D2320(&grid, &world, 0, 0, 15, 15) == 1 &&
           ps2_func_1FD400(&polyline, 7) == &polyline);
    assert(ps2_func_1D2DE0(&grid, &polyline, 0, NULL, 0,
                          2.5f, 2.5f, 13.5f, 13.5f, 0, 0, &detached) == 1 &&
           detached == NULL && polyline.f20 >= 2 &&
           polyline.vectors[0][0] == 2.5f && polyline.vectors[0][2] == 2.5f &&
           polyline.vectors[polyline.f20 - 1][0] == 13.5f &&
           polyline.vectors[polyline.f20 - 1][2] == 13.5f &&
           grid.open_nodes == NULL && grid.closed_nodes == NULL);
    unsigned count = 0;
    for(node = grid.free_nodes; node != NULL; node = node->next)
        assert(++count <= 88);
    assert(count == 88 && ps2_func_1FDFC0(&polyline) == 1);

    ps2_path_pools_t pools = {0};
    ps2_path_node_t root;
    ps2_path_world_view_t path_world = {.pools = &pools, .root = &root,
                                        .next_id = 1, .timestamp = 77};
    float output_x = -19, output_y = -23;
    assert(ps2_func_1FCB60(&pools) == 1 && ps2_func_1FD400(&root, -1) == &root);
    assert(ps2_func_1D2C70(&grid, &path_world, 2.5f, 2.5f, 13.5f, 13.5f,
                           &output_x, &output_y, &detached) == 1 &&
           output_x == 13.5f && output_y == 13.5f && detached == NULL &&
           path_world.count == 0 && path_world.next_id == 2 &&
           root.next == &root && root.prev == &root && pools.node_used[0] == 0 &&
           pools.nodes[0].vectors == NULL);
    assert(ps2_func_1D2C70(&grid, &path_world, 2.5f, 2.5f, 13.5f, 11.5f,
                           &output_x, &output_x, &detached) == 1 &&
           output_x == 11.5f && path_world.count == 0 && path_world.next_id == 3);
    output_x = -19;
    assert(ps2_func_1D2C70(&grid, &path_world, -1, 2.5f, 13.5f, 13.5f,
                           &output_x, &output_y, &detached) == 0 &&
           output_x == -19 && output_y == 13.5f && path_world.count == 0 &&
           path_world.next_id == 4 && pools.node_used[0] == 0);
    path_world.next_id = 0;
    assert(ps2_func_1D2C70(&grid, &path_world, 2.5f, 2.5f, 13.5f, 11.5f,
                           &output_x, &output_y, &detached) == 1 &&
           output_x == 13.5f && output_y == 11.5f && path_world.count == 1 &&
           root.next == &pools.nodes[0] && pools.node_used[0] == 1);
    assert(ps2_func_3335C0(NULL, 0) == 0 && ps2_func_3335C0(NULL, -1) == 0 &&
           ps2_func_3335C0(&path_world, 0) == 0 && path_world.count == 1 &&
           ps2_func_333660(&path_world, root.next) == 1 && path_world.count == 0);
    memset(words, 0xFF, sizeof(words));
    assert(ps2_func_1D2320(&grid, &world, 0, 0, 15, 15) == 1 &&
           ps2_func_1D2C70(&grid, &path_world, 2.5f, 2.5f, 13.5f, 13.5f,
                           &output_x, &output_y, &detached) == 0 &&
           output_x == 13.5f && output_y == 11.5f && path_world.count == 0 &&
           root.next == &root && root.prev == &root && pools.node_used[0] == 0);
    assert(ps2_func_3335C0(&path_world, 123) == 0 && path_world.count == 0);
    memset(words, 0, sizeof(words));
    assert(ps2_func_1D2320(&grid, &world, 0, 0, 15, 15) == 1);
    output_x = -19;
    assert(ps2_func_1D2C70(&grid, &path_world, 2.5f, 2.5f, 13.5f, 11.5f,
                           &output_x, NULL, &detached) == -1 &&
           output_x == 13.5f && detached == NULL && path_world.count == 1 &&
           root.next == &pools.nodes[0] && pools.nodes[0].vectors != NULL &&
           ps2_func_333660(&path_world, root.next) == 1 && path_world.count == 0);
    memset(pools.node_used, 0xFF, sizeof(pools.node_used));
    int32_t next_id = path_world.next_id;
    output_x = -19;
    assert(ps2_func_1D2C70(&grid, &path_world, 2.5f, 2.5f, 13.5f, 11.5f,
                           &output_x, &output_y, &detached) == -1 &&
           output_x == -19 && output_y == 11.5f && path_world.count == 0 &&
           path_world.next_id == next_id && root.next == &root && root.prev == &root);
}

static void check_navigation_search(void) {
    uint8_t storage[4][8][16] = {{{0}}};
    uint8_t *columns[4][8];
    ps2_path_search_node_t nodes[8] = {{0}}, *found;
    ps2_path_search_node_t grand = {.cost = 10};
    ps2_path_search_node_t parent = {.start_x = 1, .start_y = 1, .direction = 1, .parent = &grand};
    ps2_path_grid_view_t grid = {.center = {4, 4}};
    for(unsigned level = 0; level < 4; ++level) {
        grid.levels[level] = (ps2_path_grid_level_t){columns[level], 8, 8};
        for(unsigned x = 0; x < 8; ++x)
            columns[level][x] = storage[level][x];
    }
    for(unsigned i = 0; i < 7; ++i)
        nodes[i].next = &nodes[i + 1];
    grid.free_nodes = nodes;
    nodes[0].f2A = 0xB7;
    storage[0][3][6] = 2;
    storage[0][3][7] = 0x20;
    assert(ps2_func_1D3880(&grid, 0, 3, 3, 5, &parent, 258, &found) == 0 &&
           found == NULL && grid.open_nodes == &nodes[0] &&
           nodes[0].parent == &parent && nodes[0].f29 == 1 && nodes[0].f2A == 0xB7 &&
           nodes[0].start_x == 3 && nodes[0].start_y == 3 &&
           nodes[0].cost == 11.0f + sqrtf(18.0f) && storage[0][3][6] == 0x12);
    parent.f29 = 1;
    storage[0][3][7] = 0x30;
    assert(ps2_func_1D3880(&grid, 0, 3, 3, 5, &parent, 2, &found) == 1 &&
           found == &nodes[1] && nodes[1].f29 == 0 &&
           nodes[1].cost == 5.0f + sqrtf(8.0f) && grid.open_nodes == &nodes[1] &&
           nodes[1].next == &nodes[0]);
    memset(storage, 0, sizeof(storage));
    grid.open_nodes = NULL;
    storage[1][1][2] = 1;
    storage[1][1][3] = 0x40;
    storage[0][2][4] = storage[0][3][4] = 1;
    storage[0][2][5] = 0x20;
    storage[0][3][5] = 0x30;
    assert(ps2_func_1D3880(&grid, 1, 1, 1, 0, &parent, 1, &found) == 1 &&
           found == &nodes[3] && found->x == 3 && found->y == 2 &&
           storage[0][2][4] == 0x11 && storage[0][3][4] == 0x11);
    memset(storage, 0, sizeof(storage));
    storage[0][2][4] = storage[1][1][2] = 2;
    storage[1][1][3] = 0x30;
    assert(ps2_func_1D3880(&grid, 0, 2, 2, 0, &parent, 2, &found) == 1 &&
           found == &nodes[4] && found->level == 1 && found->start_x == 3 && found->start_y == 3);
    memset(storage, 0, sizeof(storage));
    grid.open_nodes = NULL;
    storage[1][1][2] = storage[0][2][4] = 1;
    storage[1][1][3] = 0x40;
    storage[0][2][5] = 0x20;
    columns[0][3] = NULL;
    assert(ps2_func_1D3880(&grid, 1, 1, 1, 0, &parent, 1, &found) < 0 &&
           found == NULL && grid.open_nodes == &nodes[5] && grid.free_nodes == &nodes[6] &&
           storage[0][2][4] == 0x11);
    columns[0][3] = storage[0][3];
    for(unsigned goal = 0; goal < 3; ++goal) {
        memset(storage, 0, sizeof(storage));
        memset(nodes, 0, sizeof(nodes));
        for(unsigned i = 0; i < 7; ++i)
            nodes[i].next = &nodes[i + 1];
        grid.free_nodes = nodes;
        grid.open_nodes = grid.closed_nodes = NULL;
        grid.best_node = &nodes[7];
        grid.best_distance = 77;
        grid.center[0] = 4;
        grid.center[1] = 2;
        storage[0][2][4] = 4;
        storage[0][3][4] = 6;
        storage[0][4][4] = 2;
        storage[0][2][5] = goal == 2 ? 0x30 : 0x20;
        storage[0][3][5] = 0x20;
        storage[0][4][5] = goal == 1 ? 0x30 : 0x20;
        int status = ps2_func_1D35C0(&grid, 0, 2, 2, 2, 2, &found);
        if(goal == 2) {
            assert(status == 1 && found == &nodes[0] && grid.closed_nodes == NULL &&
                   grid.best_node == &nodes[7] && grid.best_distance == 77 && storage[0][2][4] == 4);
        } else if(goal == 1) {
            assert(status == 1 && found == &nodes[2] && found->x == 4 && found->y == 2 &&
                   found->cost == 2 && found->parent == &nodes[1] &&
                   grid.open_nodes == found && grid.closed_nodes == &nodes[1] &&
                   grid.best_node == &nodes[1] && grid.best_distance == 1);
        } else {
            assert(status == 0 && found == NULL && grid.open_nodes == NULL &&
                   grid.closed_nodes == &nodes[2] && grid.best_node == &nodes[2] &&
                   grid.best_distance == 0 && storage[0][4][4] == 0x32);
        }
    }
}

static void check_navigation_route(void) {
    uint8_t storage[4][8][16] = {{{0}}};
    uint8_t *columns[4][8];
    ps2_path_search_node_t nodes[8] = {{0}}, *detached;
    ps2_path_grid_view_t grid = {.width = 8, .height = 8, .last_x = 7, .last_y = 7};
    ps2_path_node_t polyline = {0};
    const int32_t rectangle[1][4] = {{2, 2, 2, 2}};
    for(unsigned level = 0; level < 4; ++level) {
        grid.levels[level] = (ps2_path_grid_level_t){columns[level], 8, 8};
        for(unsigned x = 0; x < 8; ++x) {
            columns[level][x] = storage[level][x];
            for(unsigned y = 0; y < 8; ++y) {
                storage[level][x][y * 2] = level ? 15 : 0;
                storage[level][x][y * 2 + 1] = level ? 0x40 : 0x20;
            }
        }
    }
    for(unsigned i = 0; i < 7; ++i)
        nodes[i].next = &nodes[i + 1];
    grid.free_nodes = nodes;
    assert(ps2_func_1FD400(&polyline, 73) == &polyline);
    storage[0][2][4] = 4;
    storage[0][3][4] = 6;
    storage[0][4][4] = 2;
    assert(ps2_func_1D2DE0(&grid, &polyline, 0, NULL, 0, 2.5f, 2.5f, 4.5f, 2.5f,
                           0, 0, &detached) == 1 && detached == NULL);
    assert(polyline.f20 == 4 && polyline.vectors[0][0] == 2.5f &&
           polyline.vectors[1][0] == 3.5f && polyline.vectors[2][0] == 4.5f &&
           polyline.vectors[3][0] == 4.5f && polyline.vectors[3][1] == 0 &&
           polyline.vectors[3][2] == 2.5f && grid.target[0] == 3 &&
           grid.open_nodes == NULL && grid.closed_nodes == NULL &&
           storage[0][2][4] == 4 && storage[0][3][4] == 6 &&
           storage[0][4][4] == 2 && storage[0][4][5] == 0x20);
    unsigned recycled = 0;
    for(ps2_path_search_node_t *node = grid.free_nodes; node != NULL; node = node->next) {
        assert(++recycled <= 8);
        assert(node >= nodes && node < nodes + 8);
    }
    assert(recycled == 8);
    storage[0][4][4] = 0;
    assert(ps2_func_1D2DE0(&grid, &polyline, 0, NULL, 0, 2.5f, 2.5f, 4.5f, 2.5f,
                           0, 0, &detached) == 2 && polyline.f20 == 3 &&
           polyline.vectors[2][0] == 3.5f && grid.best_node != NULL &&
           grid.open_nodes == NULL && grid.closed_nodes == NULL);
    assert(ps2_func_1D2DE0(&grid, &polyline, 1, rectangle, 1, -1, 2.5f, 4.5f, 2.5f,
                           0, 0, &detached) == 0 && polyline.f20 == 3 &&
           storage[0][2][4] == 0x24);
    assert(ps2_func_1D2DE0(&grid, &polyline, 2, rectangle, 1, 2.5f, 2.5f, 4.5f, 2.5f,
                           0, 0, &detached) < 0 && polyline.f20 == 3 &&
           storage[0][2][4] == 0x24);
    storage[0][2][4] = 0;
    assert(ps2_func_1D2DE0(&grid, &polyline, 0, NULL, 0, 2.5f, 2.5f, 4.5f, 2.5f,
                           0, 0, &detached) == 3 && polyline.f20 == 0 &&
           grid.best_node == NULL && grid.open_nodes == NULL && grid.closed_nodes == NULL);
    assert(ps2_func_1FDFC0(&polyline) == 1);
}

static unsigned candidate_position_calls;
static ps2_object_vector_t *candidate_first_position;

static int record_candidate_position(const ps2_object_t *self, ps2_object_vector_t *position) {
    if(candidate_position_calls++ == 0)
        candidate_first_position = position;
    else
        assert(candidate_first_position != position);
    return ps2_func_13B360(self, position);
}

static void check_candidate_adjustment(void) {
    static const ps2_object_vtable_t methods = {
        .speed = ps2_func_1DEA80, .get_position = ps2_func_13B360
    };
    static const ps2_object_vtable_t recorded = {
        .speed = ps2_func_1DEA80, .get_position = record_candidate_position
    };
    static const ps2_object_vtable_t missing_position = {.speed = ps2_func_1DEA80};
    ps2_object_registry_t *world = calloc(1, sizeof(*world));
    ps2_object_player_t owner = {.registry = world};
    ps2_object_master_t master = {.size_x = 0.5f, .size_y = 0.5f};
    ps2_object_t self = {.master = &master, .owner = &owner};
    ps2_object_t other = {
        .master = &master, .vtable = &methods, .id = 3, .x = 4, .y = 4, .f90 = 4, .f98 = 4
    };
    ps2_object_t parent = {.pool_type = 80, .f130 = &other, .id = 3};
    ps2_obstruction_record_t record = {.object = &parent}, empty = {0};
    ps2_object_point_workspace_t workspace = {.count = 2, .records = {&record, &record}};
    float point[3] = {4, 7, 4}, scratch[3] = {91, 92, 93};
    assert(world != NULL);
    ps2_object_registry_init(world);
    world->objects[3] = &parent;
    assert(ps2_func_1E2790(&self, &workspace, point, scratch) == 1 &&
           point[0] == 3 && point[1] == 7 && point[2] == 3 &&
           scratch[0] == 3 && scratch[1] == 7 && scratch[2] == 3);
    other.y = 100;
    other.f98 = -100;
    other.vtable = &recorded;
    workspace.count = 1;
    memcpy(point, (float[]){4, 7, 4}, sizeof(point));
    assert(ps2_func_1E2790(&self, &workspace, point, scratch) == 1 &&
           point[0] == 3 && point[1] == 7 && point[2] == 3 &&
           candidate_position_calls == 2);
    other.vtable = &methods;
    workspace.count = 2;
    workspace.records[0] = &empty;
    memcpy(point, (float[]){4, 7, 4}, sizeof(point));
    memcpy(scratch, (float[]){91, 92, 93}, sizeof(scratch));
    assert(ps2_func_1E2790(&self, &workspace, point, scratch) == 0 &&
           point[0] == 4 && point[1] == 7 && point[2] == 4 &&
           scratch[0] == 91 && scratch[1] == 92 && scratch[2] == 93);
    workspace.count = 1;
    workspace.records[0] = &record;
    other.y = other.f98 = 4;
    point[0] = nextafterf(1.0e-7f, 0);
    point[1] = -0.0f;
    point[2] = 0;
    assert(ps2_func_1E2790(&self, &workspace, point, scratch) == 0 &&
           point[0] == 0 && !signbit(point[1]) && point[2] == 0);
    point[0] = 1.0e-7f;
    point[1] = -0.0f;
    assert(ps2_func_1E2790(&self, &workspace, point, scratch) == 0 &&
           point[0] == 1.0e-7f && signbit(point[1]));
    other.vtable = &missing_position;
    memcpy(point, (float[]){4, 7, 4}, sizeof(point));
    memcpy(scratch, (float[]){91, 92, 93}, sizeof(scratch));
    assert(ps2_func_1E2790(&self, &workspace, point, scratch) == -1 &&
           point[0] == 4 && point[1] == 7 && point[2] == 4 &&
           scratch[0] == 4 && scratch[1] == 7 && scratch[2] == 4);
    other.vtable = NULL;
    point[0] = 4;
    memcpy(scratch, (float[]){91, 92, 93}, sizeof(scratch));
    assert(ps2_func_1E2790(&self, &workspace, point, scratch) == -1 &&
           point[0] == 4 && scratch[0] == 91);
    parent.id = -1;
    owner.registry = NULL;
    assert(ps2_func_1E2790(&self, &workspace, point, scratch) == 0 &&
           point[0] == 4 && scratch[0] == 91);
    workspace.count = -1;
    assert(ps2_func_1E2790(NULL, &workspace, point, NULL) == 0 && point[0] == 4);
    free(world);
}

static void check_segment_query(void) {
    uint32_t tiles[256] = {0}, saved_tiles[256];
    ps2_obstruction_grid_t grid = {.width = 16, .height = 16, .tiles = tiles, .tile_count = 256};
    ps2_obstruction_pool_t *pool = ps2_obstruction_pool_create(512, 512);
    ps2_obstruction_view_t *query = ps2_obstruction_view_create(&grid, pool);
    ps2_object_registry_t *world = calloc(1, sizeof(*world));
    ps2_obstruction_query_geometry_t geometry = {0};
    ps2_object_terrain_tables_t tables = {0};
    ps2_object_point_workspace_t workspace = {.count = 99, .hit_count = 73,
                                               .excluded_id = 17, .list_excluded_id = 19};
    ps2_object_point_query_view_t point = {query, &tables, &workspace};
    ps2_scn_map_t game_map = {.width = 8, .height = 12};
    ps2_object_segment_query_view_t view = {&point, &game_map};
    ps2_object_player_t owner = {.registry = world};
    ps2_object_master_t master = {.size_x = 0.5f};
    ps2_object_t object = {.master = &master, .owner = &owner, .id = -37};
    const float start[3] = {NAN, 123.0f, -1.0f}, end[3] = {1.0f, -777.0f, INFINITY};
    float saved_start[3], saved_end[3];
    const int32_t ids[] = {-38, -37};
    assert(pool != NULL && query != NULL && world != NULL);
    query->query_geometry = &geometry;
    query->temporary_count = 7;
    tables.costs[0] = tables.data.costs[0];
    for(unsigned i = 0; i < 4; ++i) {
        query->query_boundaries[i] = ps2_func_1F2320(pool);
        assert(query->query_boundaries[i] != NULL);
    }
    tiles[5 * 16 + 5] = 0x80;
    memcpy(saved_tiles, tiles, sizeof(tiles));
    memcpy(saved_start, start, sizeof(start));
    memcpy(saved_end, end, sizeof(end));
    assert(ps2_func_1DB890(NULL, NULL, NULL, NULL, NULL, 0, 0, 1) == 1);
    assert(ps2_func_1DB890(&object, &view, start, end, NULL, -3, 0.5f, 257) == 1);
    assert(workspace.count > 0 && workspace.hit_count > 0);
    assert(query->query_hits == workspace.hits && query->query_hit_count == &workspace.hit_count &&
           query->query_hit_capacity == 25 && query->query_collect == 1);
    assert(query->query_ids == &workspace.segment_excluded_id &&
           workspace.segment_excluded_id == -37 && workspace.excluded_id == 17 &&
           workspace.list_excluded_id == 19);
    assert(geometry.segment[0] == 8.0f - 0.1f && geometry.segment[1] == 0 &&
           geometry.segment[2] == 1 && geometry.segment[3] == 12.0f - 0.1f);
    assert(query->query_radius_mode == 0 && query->query_radius == 0 &&
           query->temporary_count == 7 && query->temporary_head == NULL);
    assert(memcmp(tiles, saved_tiles, sizeof(tiles)) == 0 &&
           memcmp(start, saved_start, sizeof(start)) == 0 &&
           memcmp(end, saved_end, sizeof(end)) == 0);
    assert(ps2_func_1EE130(query, 6, 6) == 1);
    ps2_obstruction_record_t *retained = query->temporary_head;
    int32_t available = pool->available;
    assert(ps2_func_1DB890(&object, &view, start, end, ids, 2, 0.5f, 2) == 1);
    assert(query->query_ids == ids && query->query_id_count == 2 &&
           query->temporary_head == retained && query->temporary_count == 8 &&
           pool->available == available && tiles[6 * 16 + 6] == 0x80);
    assert(ps2_func_1EE070(query) == 1 && query->temporary_count == 7);
    view.game_map = NULL;
    workspace.count = workspace.hit_count = 99;
    assert(ps2_func_1DB890(&object, &view, start, end, NULL, 0, 0.5f, 1) == -1);
    assert(workspace.count == 0 && workspace.hit_count == 0 &&
           query->query_hits == workspace.hits &&
           query->query_ids == &workspace.segment_excluded_id &&
           query->query_radius_mode == 1 && query->query_radius == 0.25f);
    free(world);
    ps2_obstruction_view_release(query);
    ps2_obstruction_pool_release(pool);
}

static void check_motion_ignore_bank(void) {
    int32_t backing[131], saved[131];
    ps2_object_t child = {.id = INT16_MIN, .pool_type = 30};
    ps2_object_t parent = {.id = INT16_MAX, .pool_type = 80,
                            .child = {&child}, .f130 = &child};
    ps2_object_ignore_workspace_t workspace = {backing + 1, 129, 127};
    memset(backing, 0xA5, sizeof(backing));
    assert(ps2_func_1DBB90(&parent, &workspace) == 0 && workspace.count == 129 &&
           workspace.ids[127] == INT16_MAX && workspace.ids[128] == INT16_MIN);
    assert((uint32_t)backing[0] == UINT32_C(0xA5A5A5A5) &&
           (uint32_t)backing[130] == UINT32_C(0xA5A5A5A5));
    workspace.count = 127;
    workspace.id_slots = 128;
    workspace.ids[128] = 911;
    assert(ps2_func_1DBB90(&parent, &workspace) == -1 && workspace.count == 128 &&
           workspace.ids[127] == INT16_MAX && workspace.ids[128] == 911);
    memcpy(saved, backing, sizeof(backing));
    assert(ps2_func_1DBB80(&workspace) == 1 && workspace.count == 0 &&
           memcmp(backing, saved, sizeof(backing)) == 0);
    assert(ps2_func_1DBB90(ps2_func_1DBE50(&parent), &workspace) == 1 &&
           workspace.count == 1 && workspace.ids[0] == INT16_MIN);
    parent.pool_type = 70;
    assert(ps2_func_1DBB90(ps2_func_1DBE50(&parent), &workspace) == 1 &&
           workspace.count == 2 && workspace.ids[1] == INT16_MAX);
    workspace.count = 128;
    workspace.ids = NULL;
    assert(ps2_func_1DBB90(&parent, &workspace) == 0 && workspace.count == 128);
    assert(ps2_func_1DBB90(NULL, NULL) == 0);
}

static void check_perimeter_search(void) {
    static const ps2_object_vtable_t moving = {.can_occupy = ps2_func_1DD7E0};
    static const ps2_object_vtable_t base = {.can_occupy = ps2_func_14AEF0};
    ps2_scn_tile_t tiles[256] = {{0}};
    uint32_t words[256] = {0};
    ps2_scn_map_t map = {.width = 16, .height = 16, .tiles = tiles};
    ps2_terrain_map_view_t terrain = {.map = &map};
    ps2_terrain_update_view_t update = {.terrain = &terrain, .game_mode = 7};
    ps2_obstruction_grid_t grid = {.width = 16, .height = 16, .tiles = words, .tile_count = 256};
    ps2_obstruction_pool_t *pool = ps2_obstruction_pool_create(4, 4);
    ps2_obstruction_view_t *query = ps2_obstruction_view_create(&grid, pool);
    ps2_object_registry_t *world = calloc(1, sizeof(*world));
    ps2_obstruction_query_geometry_t geometry = {0};
    ps2_object_terrain_tables_t tables = {0};
    ps2_object_point_workspace_t workspace = {.count = -99};
    ps2_object_point_query_view_t point = {query, &tables, &workspace};
    ps2_object_player_t owner = {.registry = world};
    ps2_object_master_t master = {.size_x = 0.25f, .size_y = 0.25f, .size_z = 1};
    ps2_object_t object = {.master = &master, .owner = &owner, .vtable = &moving, .id = -37};
    ps2_terrain_placement_t placement = {
        .master = &master, .adjacent = -1, .terrain_a = -1, .terrain_b = -1,
        .costs = tables.data.costs[0], .cost_count = 32, .check = ps2_func_1C7860
    };
    ps2_object_perimeter_view_t view = {&placement, &update, NULL, &point};
    float x = 2, y = 3;
    assert(pool != NULL && query != NULL && world != NULL);
    world->map = &map;
    query->query_geometry = &geometry;
    tables.costs[0] = tables.data.costs[0];
    for(unsigned i = 0; i < 32; ++i)
        tables.data.costs[0][i] = 1;
    ps2_func_119858(0);
    assert(ps2_func_2699A0(&object, &view, -1, &x, &y, &object, 5, 5, 1, 1) == 1);
    assert(x == 3.74f && y >= 4 && y <= 6 && workspace.count == 0);
    ps2_func_119858(15134);
    x = 2; y = 3;
    assert(ps2_func_2699A0(&object, &view, -1, &x, &y, &object, 5, 5, 1, 1) == 1);
    assert(x == 2 && y == 3);
    ps2_func_119858(0);
    assert(ps2_func_2699A0(&object, &view, -1, &x, &x, &object, 5, 5, 1, 1) == 1);
    assert(x >= 4 && x <= 6);
    object.vtable = &base;
    ps2_func_119858(0);
    assert(ps2_func_2699A0(&object, &view, -1, &x, &y, &object, 5, 5, 1, 1) == 0);
    object.vtable = NULL;
    tables.data.costs[0][0] = 0;
    assert(ps2_func_2699A0(&object, &view, -1, &x, &y, &object, 5, 5, 1, 1) == 0);
    tables.data.costs[0][0] = 1;
    assert(ps2_func_2699A0(&object, &view, -1, &x, &y, &object, 5, 5, 1, 1) == -1);
    object.vtable = &moving;
    assert(ps2_func_2699A0(&object, &view, 1, &x, &y, &object, 5, 5, 1, 1) == -1);
    placement.check = NULL;
    assert(ps2_func_2699A0(&object, &view, -1, &x, &y, &object, 5, 5, 1, 1) == -1);
    free(world);
    ps2_obstruction_view_release(query);
    ps2_obstruction_pool_release(pool);
}

static int member_calls, member_drop_methods;

static int record_detach(ps2_object_t *self) {
    assert(member_calls == 0 && self->x == 4 && self->y == 4 && self->z == 2);
    member_calls = 1;
    return 0;
}

static int record_move(ps2_object_t *self, const ps2_object_derived_motion_view_t *view,
                       float x, float y, float z, float *height) {
    assert(member_calls == 1 && view == NULL && height != NULL && z == 2);
    member_calls = 2;
    self->x = x;
    self->y = y;
    if(member_drop_methods)
        self->vtable = NULL;
    return 1;
}

static void check_member_placement(void) {
    static const ps2_object_vtable_t member_methods = {
        .can_occupy = ps2_func_1DD7E0, .detach = record_detach, .move = record_move,
        .get_behavior = ps2_func_1392B0_behavior
    };
    ps2_scn_tile_t tiles[256] = {{0}};
    uint32_t words[256] = {0};
    ps2_scn_map_t map = {.width = 16, .height = 16, .tiles = tiles};
    ps2_terrain_map_view_t terrain = {.map = &map};
    ps2_terrain_update_view_t update = {.terrain = &terrain, .game_mode = 7};
    ps2_obstruction_grid_t grid = {.width = 16, .height = 16, .tiles = words, .tile_count = 256};
    ps2_obstruction_pool_t *pool = ps2_obstruction_pool_create(4, 4);
    ps2_obstruction_view_t *query = ps2_obstruction_view_create(&grid, pool);
    ps2_object_registry_t *world = calloc(1, sizeof(*world));
    ps2_behavior_state_t *state = calloc(1, sizeof(*state));
    ps2_behavior_slot_t slot = {.state = state};
    ps2_obstruction_query_geometry_t geometry = {0};
    ps2_object_terrain_tables_t tables = {0};
    ps2_object_point_workspace_t workspace = {.count = -99};
    ps2_object_point_query_view_t point = {query, &tables, &workspace};
    ps2_object_player_t owner = {.registry = world};
    ps2_object_master_t master = {.size_x = 0.25f, .size_y = 0.25f, .size_z = 1};
    ps2_object_master_t other = master;
    ps2_object_t member = {.master = &master, .owner = &owner, .vtable = &member_methods,
                           .id = -38, .fC8 = &slot};
    ps2_object_t self = {.master = &master, .owner = &owner, .id = -37, .f20 = &member,
                         .x = 4, .y = 4, .z = 2};
    ps2_terrain_placement_t placement = {
        .master = &master, .adjacent = -1, .terrain_a = -1, .terrain_b = -1,
        .costs = tables.data.costs[0], .cost_count = 32, .check = ps2_func_1C7860
    };
    const ps2_terrain_placement_t *bound[] = {&placement};
    float search_x = 0, search_y = 0;
    ps2_object_member_placement_view_t view = {
        bound, 1, &update, NULL, &point, NULL, &search_x, &search_y
    };
    assert(pool != NULL && query != NULL && world != NULL && state != NULL);
    world->map = &map;
    query->query_geometry = &geometry;
    tables.costs[0] = tables.data.costs[0];
    for(unsigned i = 0; i < 32; ++i)
        tables.data.costs[0][i] = 1;
    ps2_func_119858(0);
    assert(ps2_func_2697C0(&self, &view, -1) == 1);
    assert(member_calls == 2 && member.z == 2 && state->f154 == member.x &&
           state->f158 == member.y && member.x == 3.49f);
    self.f1C = &member;
    assert(ps2_func_2697C0(&self, &view, -1) == 0);
    self.f1C = NULL;
    member.master = &other;
    assert(ps2_func_2697C0(&self, &view, -1) == -1);
    member.master = &master;
    slot.state = NULL;
    member_calls = 0;
    member.x = member.y = 0;
    ps2_func_119858(0);
    assert(ps2_func_2697C0(&self, &view, -1) == -1 && member_calls == 2);
    slot.state = state;
    state->f154 = -19;
    member_calls = 0;
    member_drop_methods = 1;
    ps2_func_119858(0);
    assert(ps2_func_2697C0(&self, &view, -1) == -1 && member_calls == 2 &&
           member.vtable == NULL && state->f154 == -19);
    member_drop_methods = 0;
    free(state);
    free(world);
    ps2_obstruction_view_release(query);
    ps2_obstruction_pool_release(pool);
}

static int diplomacy_exits[8], diplomacy_exit_count, diplomacy_exit_ok;
static int diplomacy_notifications[8], diplomacy_notification_count, diplomacy_deaths;

static int diplomacy_test_state7(ps2_object_t *self) {
    assert(self->f1C == NULL);
    ++diplomacy_deaths;
    self->state = 7;
    return 1;
}

static int diplomacy_test_eject(ps2_object_t *building, ps2_object_t *unit,
                                float x, float y) {
    assert(unit->f1C == building && x == -1.0f && y == -1.0f);
    assert(diplomacy_exit_count < 8);
    diplomacy_exits[diplomacy_exit_count++] = unit->id;
    return diplomacy_exit_ok ? ps2_func_268940(unit) : 0;
}

static const ps2_object_diplomacy_view_t diplomacy_test_view = {
    .eject = diplomacy_test_eject
};

static int diplomacy_test_notify(ps2_object_t *self, int32_t player, uint8_t stance) {
    assert(self->owner->diplomacy[player] == stance);
    assert(diplomacy_notification_count < 8);
    diplomacy_notifications[diplomacy_notification_count++] = self->id;
    return self->master->type == 80 ?
        ps2_func_26F910(self, &diplomacy_test_view, player, stance) :
        ps2_func_278590(self, &diplomacy_test_view, player, stance);
}

static void check_diplomacy_changes(void) {
    static const ps2_object_vtable_t methods = {
        .diplomacy_changed = diplomacy_test_notify,
        .detach = ps2_func_268940, .remove_attachment = ps2_func_2689C0,
        .state7 = diplomacy_test_state7
    };
    uint8_t bytes[4] = {3, 0, 3, 3}, before[4];
    ps2_object_player_t owner = {.number = 1, .diplomacy = bytes, .diplomacy_count = 4};
    ps2_object_player_t enemy = {.number = 2}, other = {.number = 3};
    ps2_object_master_t building_master = {.type = 80}, unit_master = {.type = 70};
    ps2_object_t building = {
        .id = 10, .owner = &owner, .master = &building_master, .vtable = &methods
    };
    ps2_object_t foreign_building = {
        .owner = &enemy, .master = &building_master, .vtable = &methods
    };
    ps2_object_t ours = {.id = 11, .owner = &owner, .master = &unit_master, .vtable = &methods};
    ps2_object_t a = {.id = 20, .owner = &enemy, .master = &unit_master, .vtable = &methods};
    ps2_object_t b = {.id = 21, .owner = &other, .master = &unit_master, .vtable = &methods};
    ps2_object_t c = {.id = 22, .owner = &enemy, .master = &unit_master, .vtable = &methods};
    ps2_object_t *objects[] = {&building, &ours};
    owner.objects = (ps2_object_list_t){.items = objects, .count = 2, .capacity = 2};
    assert(ps2_func_268980(&building, &a) == 1);
    assert(ps2_func_268980(&building, &b) == 1);
    assert(ps2_func_268980(&building, &c) == 1);
    assert(ps2_func_268980(&foreign_building, &ours) == 1);
    diplomacy_exit_ok = 1;
    diplomacy_exit_count = diplomacy_notification_count = diplomacy_deaths = 0;
    assert(ps2_func_205930(&owner, 2, 0x100) == 1);
    assert(bytes[2] == 0 && owner.diplomacy_stances[2] == 2);
    assert(diplomacy_exit_count == 0 && ours.f1C == &foreign_building);
    diplomacy_notification_count = 0;
    assert(ps2_func_205930(&owner, 2, 1) == 1);
    assert(bytes[2] == 1 && owner.diplomacy_stances[2] == 3);
    assert(diplomacy_notification_count == 2 &&
           diplomacy_notifications[0] == 10 && diplomacy_notifications[1] == 11);
    assert(diplomacy_exit_count == 3 && diplomacy_exits[0] == 22 &&
           diplomacy_exits[1] == 20 && diplomacy_exits[2] == 11);
    assert(building.f20 == &b && b.f20 == NULL && b.f1C == &building);
    assert(a.f1C == NULL && c.f1C == NULL && ours.f1C == NULL && diplomacy_deaths == 0);

    assert(ps2_func_268980(&building, &a) == 1);
    assert(ps2_func_278590(&a, NULL, 1, 3) == -1 && a.f1C == &building);
    diplomacy_exit_ok = 0;
    diplomacy_notification_count = 0;
    assert(ps2_func_205930(&owner, 2, 3) == 1);
    assert(owner.diplomacy_stances[2] == 4 && a.f1C == NULL &&
           a.state == 7 && diplomacy_deaths == 1 && b.f1C == &building);
    owner.objects.count = 0;
    assert(ps2_func_205930(&owner, 0, 255) == 1 && owner.diplomacy_stances[0] == 0);
    assert(ps2_func_205930(&owner, 1, 255) == 1 && owner.diplomacy_stances[1] == 1);
    owner.objects.count = 1;
    building.vtable = NULL;
    assert(ps2_func_205930(&owner, 2, 0) == -1 &&
           bytes[2] == 0 && owner.diplomacy_stances[2] == 2);
    memcpy(before, bytes, sizeof before);
    assert(ps2_func_205930(&owner, -1, 1) == -1);
    assert(ps2_func_205930(&owner, 4, 1) == -1);
    assert(memcmp(before, bytes, sizeof before) == 0);
}

static void check_building_clearance_filter(void) {
    static const ps2_object_player_vtable_t player_methods = {.is_ally = ps2_func_202B90};
    static const ps2_object_vtable_t building_methods = {.ignore_obstruction = ps2_func_271500};
    uint8_t owner_diplomacy[3] = {3, 3, 0}, other_diplomacy[3] = {3, 0, 3};
    ps2_object_registry_t *world = calloc(1, sizeof(*world));
    ps2_object_player_t owner = {
        .number = 1, .registry = world, .vtable = &player_methods,
        .diplomacy = owner_diplomacy, .diplomacy_count = 3
    };
    ps2_object_player_t other = {
        .number = 2, .registry = world, .vtable = &player_methods,
        .diplomacy = other_diplomacy, .diplomacy_count = 3
    };
    ps2_object_player_t *players[3] = {NULL, &owner, &other};
    ps2_object_master_t master = {.unit_class = 39, .f1A2 = 0};
    ps2_object_t building = {.vtable = &building_methods, .master = &master, .owner = &owner};
    ps2_object_player_t self_only = {.number = -17};
    ps2_obstruction_record_t obstacle = {
        .object = &building, .active = 1, .geometry = {0, 0, 4, 4}
    };
    ps2_obstruction_record_t *item = &obstacle, *results[1];
    ps2_obstruction_cell_t cell = {.records = &item, .count = 1, .capacity = 1};
    ps2_obstruction_query_geometry_t geometry = {.bounds = {1, 1, 1, 1}};
    ps2_obstruction_view_t query = {
        .cells = &cell, .cell_count = 1, .query_geometry = &geometry, .query_player = 2
    };
    int32_t count = 0;
    assert(world != NULL);
    world->players = players;
    world->player_count = 3;
    assert(ps2_func_202B90(&self_only, -17) == 1 && ps2_func_202B90(&self_only, 0) == 0);
    assert(ps2_func_202B90(&owner, 3) == 0 && ps2_func_202B90(&owner, 2) == 1);
    assert(ps2_func_271500(&building, 2) == 1);
    assert(ps2_func_1F1520(&query, 0, &count, results, 1, 1, NULL, 0) == 1 && count == 0);
    other_diplomacy[1] = 3;
    assert(ps2_func_271500(&building, 2) == 0);
    assert(ps2_func_1F1520(&query, 0, &count, results, 1, 1, NULL, 0) == 1 &&
           count == 1 && results[0] == &obstacle);
    other.vtable = NULL;
    assert(ps2_func_271500(&building, 2) == -1);
    owner_diplomacy[2] = 3;
    owner.relations[2] = 1;
    assert(ps2_func_271500(&building, 2) == 0 && ps2_func_202B90(&owner, 2) == 0);
    owner_diplomacy[2] = 0;
    building.flags = 0x2000;
    assert(ps2_func_271500(&building, 2) == 0);
    building.flags = 0;
    master.f1A2 = -1;
    assert(ps2_func_271500(&building, 2) == 0);
    master.f1A2 = 0;
    master.unit_class = 3;
    building.owner = NULL;
    assert(ps2_func_271500(&building, 2) == 0);
    free(world);
}

static void check_movement_route_helpers(void) {
    int32_t diagonal[256], estimate = -77;
    for(size_t i = 0; i < 256; ++i)
        diagonal[i] = (int32_t)i * 23;
    assert(ps2_func_2008B0(0, 0, 3, 4) == 5.0f);
    assert(ps2_func_2008E0(0, 0, 65536, 1) == 1.0f);
    assert(ps2_func_2008B0(0, 0, 32768, 32768) == 0x1.6a09e6p+15f);
    assert(ps2_func_200910(7, 5, 0, 0, diagonal, 256, &estimate) == 1 &&
           estimate == 147);
    assert(ps2_func_2009A0(INT32_MIN, 0, INT32_MAX, 0,
                         diagonal, 256, &estimate) == 1 && estimate == 5881);
    assert(ps2_func_200910(0, 0, 5, 7, diagonal, 6, &diagonal[5]) == 1 &&
           diagonal[5] == 147);
    assert(ps2_func_2009A0(0, 0, 5, 7, diagonal, 5, &estimate) == -1 &&
           estimate == 5881);

    ps2_path_route_heap_record_t records[8];
    for(size_t i = 0; i < 8; ++i) {
        records[i] = (ps2_path_route_heap_record_t){
            (uint8_t)i, (uint8_t)(i + 10), {(uint8_t)i, 0xA5}, (int32_t)i * 10
        };
    }
    records[0].cost = INT32_MIN;
    records[3].cost = 10;
    ps2_path_route_heap_view_t heap = {records, 8, 3};
    assert(ps2_func_2010C0(&heap, 3) == 1);
    assert(records[1].x == 3 && records[1].cost == 10 && records[1].padding[0] == 1);
    assert(records[3].x == 1 && records[3].padding[0] == 1 && heap.count == 3);
    ps2_path_route_heap_record_t before = records[1];
    records[2].cost = -20;
    assert(ps2_func_201190(&heap, 1) == 1 &&
           memcmp(&before, &records[1], sizeof(before)) == 0);
    heap.count = 4;
    assert(ps2_func_201190(&heap, 1) == 1 && records[1].x == 2 &&
           records[2].x == 3 && records[2].cost == 10 && records[2].padding[0] == 2);

    records[1].cost = 100;
    records[2].cost = 90;
    records[3].cost = 80;
    heap.count = 8;
    heap.record_slots = 4;
    before = records[3];
    assert(ps2_func_201190(&heap, 1) == -1 &&
           memcmp(&before, &records[1], sizeof(before)) == 0 && heap.count == 8);
    records[0].cost = INT32_MAX;
    assert(ps2_func_2010C0(&heap, 1) == -1 && records[1].x == records[0].x &&
           records[1].cost == INT32_MAX);
    assert(ps2_func_2010C0(NULL, 0) == 1);
}

static void check_movement_route_obstacles(void) {
    ps2_scn_tile_t tiles[9] = {{0}};
    ps2_scn_map_t map = {.width = 3, .height = 3, .tiles = tiles};
    ps2_map_objects_t sidecar = {.map = &map};
    ps2_object_master_t master = {.size_z = 0.0f};
    ps2_object_t object = {.master = &master, .id = -5};
    ps2_object_t *items[2] = {&object, NULL};
    ps2_object_t **tile_items[9] = {NULL};
    tile_items[4] = items;
    sidecar.items = tile_items;
    sidecar.pools[0].width = 2;
    assert(ps2_func_200A30(&sidecar, 1, 1, NULL, 10, 0) == 0);
    tiles[4].f0D = 1;
    assert(ps2_func_200A30(&sidecar, 1, 1, NULL, 10, 0) == 0);
    master.size_z = 1.0f;
    tiles[4].f0D = 2;
    assert(ps2_func_200A30(&sidecar, 1, 1, NULL, 0, 0) == 1);
    tiles[4].f0D = 1;
    int32_t allowed[] = {-5};
    assert(ps2_func_200A30(&sidecar, 1, 1, allowed, 1, 1) == 0);
    assert(ps2_func_200A30(&sidecar, 1, 1, allowed, 1, 0) == -1);
    int32_t tile_count = 77, found_id = 88;
    assert(ps2_func_332C90(NULL, 1, 27, -1, 0, &tile_count, 0, &found_id) == 1 &&
           tile_count == 0 && found_id == -1);
    ps2_object_registry_t *world = calloc(1, sizeof(*world));
    assert(world != NULL);
    world->map = &map;
    world->map_objects = &sidecar;
    master.unit_class = 27;
    assert(ps2_func_332C90(world, -1, 27, 1, 1, &tile_count, 0, &found_id) == 1 &&
           tile_count == 1 && found_id == -5);
    assert(ps2_func_332C90(world, 1, 27, 1, 1, &tile_count, 0, &found_id) == -1 &&
           tile_count == 1);
    ps2_object_player_t owner = {.number = 1};
    object.owner = &owner;
    assert(ps2_func_332C90(world, 1, 27, 1, 1, &tile_count, 256, &found_id) == 1 &&
           found_id == -1);
    assert(ps2_func_332C90(world, 1, 27, 1, 1, &tile_count, 0, &found_id) == 1 &&
           found_id == -5);
    items[0] = NULL;
    assert(ps2_func_332C90(world, 1, 27, 1, 1, &tile_count, 0, &found_id) == 1 &&
           tile_count == 1 && found_id == -1);
    free(world);

    int32_t ids[] = {1, 2, 9, 77}, output_ids[4] = {0};
    ps2_path_ignored_ids_view_t output = {
        .count = 99, .capacity = 4, .ids = output_ids, .storage_count = 4, .enabled = 9
    };
    assert(ps2_func_200FF0(ids, 2, 4, &output) == 1 && output.count == 3 &&
           output_ids[0] == 9 && output_ids[1] == 2 && output_ids[2] == 1);
    output.ids = ids;
    assert(ps2_func_200FF0(ids, 2, 4, &output) == 1 && output.count == 2 &&
           ids[0] == 9 && ids[1] == 2 && output.enabled == 9);
    output.ids = output_ids;
    output.storage_count = 1;
    assert(ps2_func_200FF0(ids, 2, 4, &output) == -1 &&
           output.count == 1 && output_ids[0] == 9);
    assert(ps2_func_200FF0(ids, 2, 2, &output) == -1 && output.count == 0);
    assert(ps2_func_200FF0(NULL, 0, 0, &output) == 1 && output.count == 0);
}

static void check_movement_tile_route(void) {
    ps2_scn_tile_t tiles[9] = {{0}};
    ps2_scn_map_t map = {.width = 3, .height = 3, .tiles = tiles};
    ps2_map_objects_t sidecar = {.map = &map};
    ps2_object_master_t master = {.unit_class = 27};
    ps2_object_t obstacle = {.master = &master, .id = 5};
    ps2_object_t *items[] = {&obstacle}, **tile_items[9] = {NULL};
    tile_items[4] = items;
    tiles[4].f0D = 1;
    sidecar.items = tile_items;
    sidecar.pools[0].width = 1;
    ps2_object_registry_t *world = calloc(1, sizeof(*world));
    uint8_t *directions = calloc(65025, 1);
    assert(world != NULL && directions != NULL);
    world->map = &map;
    world->map_objects = &sidecar;
    world->timestamp = 123;
    ps2_path_route_heap_record_t records[2] = {{0}, {.x = 2, .y = 2}};
    ps2_path_route_heap_view_t heap = {records, 2, 1};
    int32_t collected[128] = {0};
    ps2_path_tile_route_view_t route = {
        .world = world, .heap = &heap, .directions = directions, .direction_slots = 65025,
        .width = 3, .height = 3, .generation = 8,
        .collected_ids = collected, .collected_slots = 128
    };
    directions[2 * 255 + 2] = 8 | 4;
    directions[255 + 1] = 8 | 4;
    ps2_object_t object = {.z = 2.0f};
    ps2_path_node_t output;
    assert(ps2_func_1FD400(&output, 170) == &output);
    assert(ps2_func_1FDE40(&output, 8) == 1);
    float (*payload)[3] = output.vectors;
    assert(ps2_func_200B50(&route, &object, 0, 0, &output, -1, 27) == 1 &&
           output.f20 == 2 && output.f14 == 123 && output.vectors == payload &&
           output.vectors[0][0] == 0.5f && output.vectors[0][1] == 2.0f &&
           output.vectors[1][0] == 2.5f && route.collected_count == 2 &&
           collected[0] == 5 && collected[1] == 5);
    route.collected_slots = 1;
    assert(ps2_func_200B50(&route, &object, 0, 0, &output, -1, 27) == -1 &&
           output.f20 == 1 && route.collected_count == 1 && collected[0] == 5);
    route.direction_slots = 1;
    assert(ps2_func_200B50(&route, &object, 0, 0, &output, -1, -1) == -1 &&
           output.f20 == 0 && output.f14 == 123 && route.collected_count == 1);
    route.direction_slots = 65025;
    route.generation = 16;
    assert(ps2_func_200B50(&route, &object, 0, 0, &output, -1, -1) == -1 &&
           output.f20 == 0 && route.collected_count == 0);
    assert(ps2_func_200B50(NULL, NULL, 0, 0, NULL, -1, -1) == 0);
    assert(ps2_func_1FDFC0(&output) == 1);
    free(directions);
    free(world);
}

static void check_motion_vector_aliases(void) {
    float arena[10] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
    assert(ps2_func_3150A0(arena, arena + 1, arena + 2, arena + 2) == 1 &&
           arena[0] == 5 && arena[1] == 9 && arena[2] == 14);
    for(unsigned i = 0; i < 10; ++i)
        arena[i] = (float)(i + 1);
    assert(ps2_func_314FE0(arena + 3, arena, 2.0f, arena + 2) == 1 &&
           arena[3] == 2 && arena[4] == 2 && arena[5] == 2);
    for(unsigned i = 0; i < 10; ++i)
        arena[i] = (float)(i + 1);
    assert(ps2_func_3151E0(arena + 6, arena, arena + 3, arena + 2) == 1 &&
           arena[6] == -3 && arena[7] == -18 && arena[8] == 41);
    float a[3] = {2, 0, 0}, b[3] = {2, 0, 0}, angle = 99;
    assert(ps2_func_3154A0(a, b, &angle) == 1 && angle == 0.0f);
    b[0] = -2.0f;
    assert(ps2_func_3154A0(a, b, &angle) == 1 && angle == 0x1.921fb6p+1f);
    assert(ps2_func_3154A0(NULL, b, &angle) == -1 && angle == 0x1.921fb6p+1f);
}

static void check_motion_rotation_aliases(void) {
    float table[2048] = {0}, value = 99;
    table[1024] = 1.0f;
    table[1023] = 0.75f;
    assert(ps2_func_33D560(table, INT32_MAX, &value) == 1 && value == 0.75f);
    assert(ps2_func_33D530(table, 2048, &value) == 1 &&
           value == 0.0f && signbit(value));
    assert(ps2_func_33D530(NULL, 0, &value) == -1 && signbit(value));

    float matrix[12] = {0, 2, 3, 4};
    const float expected[12] = {4, 2, 11, 0, 10, 9, 10, 0, 5, 14, 16, 0};
    assert(ps2_func_1D7ED0(matrix, matrix + 1, 0x1.921fb6p+0f, table) == 1);
    assert(memcmp(matrix, expected, sizeof(matrix)) == 0);
    assert(ps2_func_1D7ED0(matrix, matrix + 1, 0.0f, NULL) == -1);
    assert(memcmp(matrix, expected, sizeof(matrix)) == 0);

    float arena[12] = {1, 2, 3, 99, 4, 5, 6, 99, 7, 8, 9, 99};
    assert(ps2_func_1D8000(arena + 2, arena, arena + 1) == 1 &&
           arena[2] == 305 && arena[3] == 617 && arena[4] == 929);
    assert(ps2_func_1D8000(arena + 2, NULL, arena + 1) == -1 &&
           arena[2] == 305 && arena[3] == 617 && arena[4] == 929);

    ps2_object_vtable_t methods = {.set_motion_orientation = ps2_func_1DFC50};
    ps2_object_t object = {.vtable = &methods, .f9C = {1, 0, 0},
                           .fA8 = {0, 0, -1}, .f7C = 99};
    float axis[3] = {0, 1, 0}, scratch[3];
    assert(ps2_func_26AA00(&object, &object.f9C, NULL, scratch) == 1 &&
           object.heading == 7 && object.f7C == 99);
    assert(ps2_func_1DFC50(&object, &object.f9C, axis, NULL, scratch) == 1 &&
           object.f9C.x == 1 && object.fA8.z == -1);
    object.heading = 99;
    assert(ps2_func_1E00E0(&object, 0.0f, axis, table, NULL, scratch) == 1 &&
           object.heading == 7 && object.f7C == 0x1.921fb6p+2f);
    object.vtable = NULL;
    object.f9C.x = 2;
    object.f7C = 99;
    assert(ps2_func_1E00E0(&object, 0.0f, axis, table, NULL, scratch) == -1 &&
           object.f9C.x == 1 && object.f7C == 99);
}

static void check_group_motion_queries(void) {
    ps2_group_task_t tasks[2] = {{.id = 7}, {.id = 7}};
    tasks[0].data[0x32 - sizeof(int32_t)] = 3;
    ps2_group_task_list_t list = {.count = 2, .tasks = tasks, .capacity = 2};
    int32_t ids[2] = {7, 7}, state = 91;
    ps2_group_member_t members[2] = {{.f25 = 254}, {.f25 = 3}};
    ps2_group_t group = {.count = 2, .ids = ids, .members = members,
                         .capacity = 2, .tasks = &list};
    assert(ps2_func_1B12B0(&list, 7) == 0 && ps2_func_1B8C80(&group, 7) == 1);
    assert(ps2_func_1B94D0(&group, 7, &state) == 1 && state == -2);
    group.members = NULL;
    assert(ps2_func_1B94D0(&group, 9, &state) == 1 && state == -1);
    state = 91;
    assert(ps2_func_1B94D0(&group, 7, &state) == -1 && state == 91);
    list.count = INT32_MIN;
    list.tasks = NULL;
    assert(ps2_func_1B12B0(&list, 7) == -1 && ps2_func_1B8C80(&group, 7) == 0);
    list.count = 1;
    assert(ps2_func_1B12B0(&list, 7) == -2);

    ps2_group_t sentinel = {.next = &group};
    group.next = &sentinel;
    group.id = 42;
    group.members = members;
    group.motion_gate_70 = ps2_func_1D8FD0;
    ps2_group_view_t groups = {.sentinel = &sentinel};
    ps2_object_registry_t world = {.groups = &groups};
    ps2_object_player_t owner = {.registry = &world};
    ps2_object_t object = {.owner = &owner, .id = 7, .f64 = 42};
    float speed = 91;
    group.tasks = NULL;
    members[0].f25 = 2;
    assert(ps2_func_1E0340(&object, 5, 2, 0.5f, &speed) == 1 && speed == 0);
    members[0].f25 = 255;
    assert(ps2_func_1E0340(&object, -5, 2, 0.5f, &speed) == 1 && speed == 0);
    assert(ps2_func_1E0340(&object, 9, 0, 1, &speed) == 1 && speed == 9);
    speed = 91;
    assert(ps2_func_1E0340(&object, 10, 0, 1, &speed) == -1 && speed == 91);
    speed = 91;
    group.motion_gate_70 = NULL;
    assert(ps2_func_1E0340(&object, 5, 2, 0.5f, &speed) == -1 && speed == 91);
}

static void check_motion_integrator_vectors(void) {
    ps2_object_t object = {.f9C = {2, 3, 4}, .f90 = 1, .f94 = 2, .f98 = 3};
    ps2_path_chain_t chain = {.f18 = 17, .f1C = 18, .f20 = 19};
    float wait;
    uint32_t wait_word = 0x80000000u;
    memcpy(&wait, &wait_word, sizeof(wait));
    assert(ps2_func_1E04C0(&object, wait) == 1 && chain.f1C == 18);
    object.fB4 = &chain;
    assert(ps2_func_1E04C0(&object, wait) == 1 &&
           (uint32_t)chain.f1C == wait_word && chain.f18 == 17 && chain.f20 == 19);
    wait_word = 0x7FC12345u;
    memcpy(&wait, &wait_word, sizeof(wait));
    assert(ps2_func_1E04C0(&object, wait) == 1 &&
           (uint32_t)chain.f1C == wait_word && chain.f18 == 17 && chain.f20 == 19);
    int32_t member_id = 91;
    assert(ps2_func_2719E0(NULL, INT32_MIN, &member_id) == 1 && member_id == -1);
    assert(ps2_func_2719E0(NULL, 4, &member_id) == 1 && member_id == -1);
    assert(ps2_func_2719E0(&object, 0, &member_id) == 1 && member_id == -1);
    ps2_object_t child = {.id = INT16_MIN};
    object.child[3] = &child;
    assert(ps2_func_2719E0(&object, 3, &member_id) == 1 && member_id == INT16_MIN);
    member_id = 91;
    assert(ps2_func_2719E0(NULL, 0, &member_id) == -1 && member_id == 91);
    float current[3] = {0, 0, 0}, goal[3] = {3, 4, 4};
    ps2_object_master_t master = {0};
    object.master = &master;
    assert(ps2_func_1E3650(&object, NULL) == 0 && ps2_func_1E3690(&object, NULL) == 0);
    ps2_graphic_t walking = {0};
    master.walking_graphic = &walking;
    assert(ps2_func_1E3690(&object, NULL) == -1 && object.graphic == NULL);
    float out[3] = {91, 92, 93}, scratch[3];
    assert(ps2_func_1E2CE0(&object, goal, goal, out, NULL) == 1 &&
           out[0] == 2 && out[1] == 3 && out[2] == 4);
    assert(ps2_func_1E2CE0(&object, current, goal, out, scratch) == 1 &&
           out[0] == 0.6f && out[1] == 0 && out[2] == 0.8f &&
           scratch[1] == 4);
    float point[3] = {-3, 20, -4};
    assert(ps2_func_1E2F00(&object, goal, current, point, scratch) == 2);
    assert(ps2_func_1E2F00(&object, goal, current, goal, scratch) == 1);
    assert(ps2_func_1E3490(out, &object, 0.5f, NULL, NULL) == 1 &&
           out[0] == 1 && out[1] == 2 && out[2] == 3);

    ps2_path_pair_t pair = {.vectors = {{1, 2, 3}, {4, 5, 6}}};
    object.fBC = &pair;
    assert(ps2_func_1E3490(out, &object, 0.5f, goal, scratch) == -1 &&
           out[0] == 1 && out[1] == 2 && out[2] == 3 &&
           scratch[0] == 3 && scratch[1] == 4.5f && scratch[2] == 6);
}

static int invalid_tick_stop(ps2_object_t *self, ps2_path_pools_t *paths) {
    (void)self;
    (void)paths;
    return 0;
}

static int tick_constraint_adapter(ps2_object_t *self, ps2_path_pools_t *paths,
                                  const float point[3], int32_t endpoint, int32_t changed,
                                  float scratch[3]) {
    (void)endpoint;
    return ps2_func_1E30A0(self, paths, point, changed, scratch);
}

static void check_complete_motion_tick_accesses(void) {
    int32_t ids[255];
    for(int32_t i = 0; i < 255; ++i)
        ids[i] = i - 127;
    ps2_path_node_t node = {0};
    assert(ps2_func_1FD9D0(&node, 0) == 0);
    node.f23 = 255;
    assert(ps2_func_1FD9D0(&node, 0) == -1);
    node.f1C = ids;
    assert(ps2_func_1FD9D0(&node, 127) == 1 && ps2_func_1FD9D0(&node, 128) == 0);
    node.f23 = 254;
    assert(ps2_func_1FD9D0(&node, 127) == 0 && ids[254] == 127);

    ps2_object_master_t master = {.speed = 0.0f};
    ps2_object_vtable_t methods = {
        .speed = ps2_func_2796A0, .stop_motion = ps2_func_1E02D0,
        .set_motion_258 = ps2_func_1DFEF0, .set_motion_260 = ps2_func_1DFF80,
        .set_motion_flag = ps2_func_1DEB30
    };
    ps2_object_t object = {.master = &master, .vtable = &methods, .flags = 0x40};
    ps2_path_chain_t chain = {.f18 = -1, .f0C = -1};
    object.fB4 = &chain;
    assert(ps2_func_1E04C0(&object, 2.0f) == 1);
    assert(ps2_func_1E04F0(&object, NULL) == 1 && object.flags == 0x40);
    master.speed = 1.0f;
    ps2_object_registry_t registry = {0};
    ps2_object_player_t player = {.registry = &registry};
    ps2_path_world_view_t clock = {.step = 0.5f};
    ps2_object_motion_tick_view_t view = {.owner_world = &clock};
    object.owner = &player;
    methods.stop_motion = NULL;
    assert(ps2_func_1E0500(&object, &view) == -1);
    float wait;
    memcpy(&wait, &chain.f1C, sizeof(wait));
    assert(wait == 1.5f && object.flags == 0x40);
    methods.stop_motion = invalid_tick_stop;
    assert(ps2_func_1E0500(&object, &view) == -1 && object.flags == 0x40);
    memcpy(&wait, &chain.f1C, sizeof(wait));
    assert(wait == 1.0f);
    methods.stop_motion = ps2_func_1E02D0;
    assert(ps2_func_1E0500(&object, &view) == 0 && object.flags == 0);
    memcpy(&wait, &chain.f1C, sizeof(wait));
    assert(wait == 0.5f);
    object.fB4 = NULL;
    assert(ps2_func_1E0500(&object, &view) == 1);
    object.fB4 = &chain;
    chain.f0C = 7;
    assert(ps2_func_1E04C0(&object, 0.25f) == 1);
    assert(ps2_func_1E0500(&object, &view) == -1 && chain.f1C == 0);
    view.owner_world = NULL;
    assert(ps2_func_1E04C0(&object, 2.0f) == 1);
    int32_t old_wait = chain.f1C;
    assert(ps2_func_1E0500(&object, &view) == -1 && chain.f1C == old_wait);

    ps2_path_pools_t *pools = calloc(1, sizeof(*pools));
    assert(pools != NULL);
    ps2_path_node_t root;
    assert(ps2_func_1FD400(&root, -1) == &root);
    clock = (ps2_path_world_view_t){.pools = pools, .root = &root, .next_id = 7, .step = 0.5f};
    ps2_path_node_t *route = ps2_func_333500(&clock);
    ps2_path_chain_t *live_chain = ps2_func_1FC4F0(pools), *pending = NULL;
    assert(route != NULL && live_chain != NULL && ps2_func_1FDE40(route, 3) == 1);
    float points[3][3] = {{1.25f, 0, 0.25f}, {1.25f, 0, 2.5f}, {1.25f, 0, 3.5f}};
    memcpy(route->vectors, points, sizeof(points));
    route->f20 = route->f22 = 3;
    live_chain->node = route;
    live_chain->f0C = 7;
    live_chain->f18 = -1;
    live_chain->f20 = 1;
    live_chain->f25 = 1;
    live_chain->f27 = 3;
    ps2_scn_tile_t tiles[15] = {0};
    ps2_scn_map_t map = {.width = 3, .height = 5, .tiles = tiles};
    registry.map = &map;
    master.size_x = master.size_y = master.size_z = 1;
    object.fB4 = live_chain;
    object.fC4 = 255;
    object.f90 = object.f98 = 0.25f;
    player.motion_f04 = player.motion_f0C = 0;
    player.motion_f08 = -1;
    const int32_t disabled = 0;
    view = (ps2_object_motion_tick_view_t){
        .owner_world = &clock, .game_world = &clock,
        .pending_chain = &pending, .grid_enabled = &disabled,
        .polygon_enabled = &disabled, .tile_enabled = &disabled
    };
    float scratch[3];
    view.scratch = scratch;
    assert(ps2_func_1E0500(&object, &view) == 0 && live_chain->f10 == 2 &&
           live_chain->f26 == 2 && object.fC4 == 0 && pending == NULL);
    points[1][2] = 0.25f;
    memcpy(route->vectors, points, sizeof(points));
    route->f20 = 2;
    live_chain->f10 = live_chain->f20 = 0;
    live_chain->f26 = 2;
    player.motion_f04 = -1;
    assert(ps2_func_1E0500(&object, &view) == 2 && pending == NULL &&
           player.motion_f0C == 1 && clock.count == 1 && clock.next_id == 9 &&
           pools->chain_used[0] == 1 && pools->node_used[0] == 1 &&
           live_chain->node == NULL && route->f22 == 2);
    assert(ps2_func_1FC610(&clock, live_chain) == 1 &&
           ps2_func_333660(&clock, route) == 1);
    for(int state = 4; state <= 5; ++state) {
        for(int mode = 1; mode <= 3; ++mode) {
            route = ps2_func_333500(&clock);
            live_chain = ps2_func_1FC4F0(pools);
            ps2_path_chain_t *child = ps2_func_1FC4F0(pools);
            assert(route != NULL && live_chain != NULL && child != NULL &&
                   ps2_func_1FDE40(route, 3) == 1);
            memcpy(route->vectors, points, sizeof(points));
            route->f20 = route->f22 = 3;
            route->f18 = mode == 2 ? 3 : 0;
            live_chain->node = child->node = route;
            live_chain->f0C = child->f0C = route->f08;
            live_chain->f18 = child->f18 = -1;
            live_chain->f26 = (uint8_t)state;
            child->f25 = 1;
            child->f26 = 2;
            assert(ps2_func_1FD030(live_chain, child, mode) == 1);
            assert(ps2_func_1E04C0(&(ps2_object_t){.fB4 = child}, 2.0f) == 1);
            old_wait = child->f1C;
            object.fB4 = live_chain;
            object.fC4 = 255;
            player.motion_f04 = player.motion_f0C = 0;
            assert(ps2_func_1E0500(&object, &view) == 0 && object.fB4 == child &&
                   child->f1C == old_wait && child->f26 == 2 &&
                   live_chain->child == NULL && live_chain->node == NULL &&
                   route->f22 == 2 && object.fC4 == 0 &&
                   pools->chain_used[0] == 2 && pools->node_used[0] == 1 &&
                   clock.count == 1 && pending == NULL);
            if(mode == 2)
                assert(child->f10 == 1 && route->f18 == 7);
            assert(ps2_func_1FC610(&clock, child) == 1 &&
                   ps2_func_333660(&clock, route) == 1);
        }
    }
    methods.move = ps2_func_197E40;
    methods.set_elevation = ps2_func_1DD650;
    master.size_x = master.size_y = master.size_z = 0;
    master.terrain_effect_id = -1;
    clock.timestamp = 77;
    ps2_object_motion_view_t base_motion = {
        .limit_x = 3, .limit_y = 5, .scale_x = 32767, .scale_y = 32767
    };
    ps2_object_derived_motion_view_t derived_motion = {
        .base = &base_motion, .world_timestamp = clock.timestamp
    };
    view.motion = &derived_motion;
    tiles[1].elevation = 5;
    ps2_object_t carrier = {.id = 5};
    for(int attached = 0; attached <= 1; ++attached) {
        route = ps2_func_333500(&clock);
        live_chain = ps2_func_1FC4F0(pools);
        assert(route != NULL && live_chain != NULL && ps2_func_1FDE40(route, 3) == 1);
        memcpy(route->vectors, points, sizeof(points));
        route->f20 = 2;
        route->f22 = 3;
        live_chain->node = route;
        live_chain->f0C = route->f08;
        live_chain->f10 = 1;
        live_chain->f18 = -1;
        live_chain->f20 = 3;
        object.fB4 = live_chain;
        object.tile = &tiles[1];
        object.x = attached ? 1.25f : 1.1f;
        object.y = attached ? 0.25f : 0.1f;
        object.z = 0;
        object.f90 = object.f98 = 0.25f;
        object.f94 = 0;
        object.fC0 = -1;
        object.f1C = attached ? &carrier : NULL;
        object.screen_x = object.screen_y = object.ground_x = object.ground_y = -99;
        assert(ps2_func_1E0500(&object, &view) == 2 && object.x == 1.25f &&
               object.y == 0.25f && object.z == (attached ? 0 : 5) &&
               object.f90 == object.x && object.f94 == object.z && object.f98 == object.y &&
               object.fC0 == 77 && live_chain->f10 == 0 && live_chain->node == NULL &&
               route->f22 == 2 && clock.count == 1 && pending == NULL);
        assert(object.screen_x == (attached ? -99 : 16383) &&
               object.screen_y == (attached ? -99 : 4) &&
               object.ground_x == object.screen_x && object.ground_y == object.screen_y);
        assert(ps2_func_1FC610(&clock, live_chain) == 1 &&
               ps2_func_333660(&clock, route) == 1);
    }
    methods.desired_direction = ps2_func_1E2CE0;
    methods.motion_step_point = ps2_func_1E3490;
    methods.motion_step_status = ps2_func_1E2F00;
    methods.terrain_speed = ps2_func_1E2C90;
    methods.turn_motion = ps2_func_1E2E10;
    methods.constrain_motion = tick_constraint_adapter;
    master.speed = 2.0f;
    master.fBC = 0.25f;
    master.turn_rate = ps2_func_1C2AE0;
    master.motion_limit_58 = ps2_func_1C56E0;
    master.motion_limit_5C = ps2_func_1C56F0;
    route = ps2_func_333500(&clock);
    live_chain = ps2_func_1FC4F0(pools);
    object.fBC = ps2_func_1FC3B0(pools);
    assert(route != NULL && live_chain != NULL && object.fBC != NULL &&
           ps2_func_1FDE40(route, 3) == 1);
    object.fBC->vectors[0][2] = 2.0f;
    memcpy(route->vectors, points, sizeof(points));
    route->f20 = 2;
    route->f22 = 3;
    live_chain->node = route;
    live_chain->f0C = route->f08;
    live_chain->f18 = -1;
    live_chain->f26 = 2;
    live_chain->f27 = 3;
    object.fB4 = live_chain;
    object.f1C = NULL;
    object.f64 = -1;
    object.f90 = object.f98 = 0.25f;
    object.f94 = 0;
    object.f9C = (ps2_object_vector_t){.x = 1};
    object.fA8 = (ps2_object_vector_t){.z = 1};
    assert(ps2_func_1E0500(&object, &view) == 0 && object.fB4 != live_chain &&
           object.fB4->child == live_chain && object.fB4->f24 == 1 &&
           object.fB4->node != NULL && object.fB4->node != route &&
           object.fB4->node->f20 == 2 && object.fB4->node->f22 == 1 &&
           object.fB4->node->vectors[0][0] == 0.25f &&
           object.fB4->node->vectors[1][0] == 1.25f &&
           clock.count == 2 && route->f22 == 3 && pending == NULL);
    assert(ps2_func_1FC610(&clock, object.fB4) == 1 && clock.count == 1 &&
           pools->chain_used[0] == 0 && pools->node_used[0] == 1 &&
           route->f22 == 2 && ps2_func_1FC460(pools, object.fBC) == 1 &&
           ps2_func_333660(&clock, route) == 1);
    ps2_scn_tile_t extended_tiles[45] = {0};
    map.width = 9;
    map.tiles = extended_tiles;
    master.size_x = master.size_y = master.size_z = 1;
    master.terrain_effect_id = 0;
    float costs[32];
    for(unsigned i = 0; i < 32; ++i)
        costs[i] = 1.0f;
    const float *banks[] = {costs};
    ps2_object_region_view_t terrain = {.costs = banks, .cost_bank_count = 1, .cost_count = 32};
    ps2_path_cache_view_t cache = {.terrain = &terrain};
    const int32_t enabled = 1;
    view.cache = &cache;
    view.grid_enabled = view.tile_enabled = &enabled;
    route = ps2_func_333500(&clock);
    live_chain = ps2_func_1FC4F0(pools);
    assert(route != NULL && live_chain != NULL && ps2_func_1FDE40(route, 3) == 1);
    for(unsigned i = 0; i < 3; ++i) {
        route->vectors[i][0] = 7.25f;
        route->vectors[i][1] = 0;
        route->vectors[i][2] = 1.25f;
    }
    route->f20 = route->f22 = 3;
    live_chain->node = route;
    live_chain->f0C = route->f08;
    live_chain->f18 = -1;
    live_chain->f25 = live_chain->f26 = 2;
    live_chain->f27 = 3;
    object.fB4 = live_chain;
    object.fBC = NULL;
    object.tile = NULL;
    object.fC4 = 0;
    object.x = object.y = object.f90 = object.f98 = 1.25f;
    player.motion_f04 = 1;
    player.motion_f0C = 0;
    assert(ps2_func_1E0500(&object, &view) == 0 && object.fB4 != live_chain &&
           object.fB4->child == live_chain && object.fB4->f24 == 1 &&
           object.fB4->f25 == 1 && object.fB4->f26 == 2 &&
           object.fB4->node->f20 == 2 && object.fB4->node->f22 == 1 &&
           object.fB4->node->vectors[0][0] == 1.25f &&
           object.fB4->node->vectors[1][0] == 7.25f &&
           player.motion_f0C == 1 && object.fC4 == 1 && pending == NULL &&
           clock.count == 2);
    assert(ps2_func_1FC610(&clock, object.fB4) == 1 && clock.count == 1 &&
           pools->chain_used[0] == 0 && pools->node_used[0] == 1 &&
           route->f22 == 2 && ps2_func_333660(&clock, route) == 1);
    uint8_t grid_storage[4][16][32] = {{{0}}}, *grid_columns[4][16];
    uint32_t grid_words[9 * 3] = {0};
    ps2_obstruction_grid_t grid_world = {
        .width = 9, .height = 3, .tiles = grid_words, .tile_count = 9 * 3
    };
    ps2_path_search_node_t search_nodes[88] = {{0}}, *detached = NULL;
    ps2_path_grid_view_t grid = {
        .width = 9, .height = 3, .last_x = 8, .last_y = 2,
        .costs = costs, .cost_count = 32, .cost_storage_count = 32,
        .source_map = &map, .initialization_last = {1, 0}, .free_nodes = search_nodes
    };
    map.height = 3;
    for(unsigned level = 0; level < 4; ++level) {
        grid.levels[level] = (ps2_path_grid_level_t){grid_columns[level], 16, 16};
        for(unsigned x = 0; x < 16; ++x)
            grid_columns[level][x] = grid_storage[level][x];
    }
    for(unsigned i = 0; i < 87; ++i)
        search_nodes[i].next = &search_nodes[i + 1];
    assert(ps2_func_1D2140(&grid) == 1 &&
           ps2_func_1D2320(&grid, &grid_world, 0, 0, 8, 2) == 1);
    ps2_path_grid_view_t *cached_grids[] = {&grid};
    cache.items = cached_grids;
    cache.count = cache.item_count = 1;
    view.detached = &detached;
    for(unsigned repeat = 0; repeat < 2; ++repeat) {
        route = ps2_func_333500(&clock);
        live_chain = ps2_func_1FC4F0(pools);
        assert(route != NULL && live_chain != NULL && ps2_func_1FDE40(route, 3) == 1);
        for(unsigned i = 0; i < 3; ++i) {
            route->vectors[i][0] = 7.25f;
            route->vectors[i][1] = 0;
            route->vectors[i][2] = 1.25f;
        }
        route->f20 = route->f22 = 3;
        live_chain->node = route;
        live_chain->f0C = route->f08;
        live_chain->f18 = -1;
        live_chain->f25 = live_chain->f26 = 2;
        live_chain->f27 = 3;
        object.fB4 = live_chain;
        object.fC4 = 0;
        player.motion_f0C = 0;
        assert(ps2_func_1E04F0(&object, &view) == 0 &&
               object.fB4 != live_chain && object.fB4->child == live_chain &&
               object.fB4->f25 == 1 && object.fB4->node->f20 == 2 &&
               object.fB4->node->f22 == 1 &&
               object.fB4->node->vectors[0][0] == 1.25f &&
               object.fB4->node->vectors[1][0] == 7.25f &&
               object.fB4->node->vectors[0][2] == 1.25f &&
               object.fB4->node->vectors[1][2] == 1.25f &&
               clock.count == 2 && player.motion_f0C == 1 && object.fC4 == 1 &&
               pending == NULL && detached == NULL &&
               grid.open_nodes == NULL && grid.closed_nodes == NULL);
        unsigned recycled = 0;
        for(ps2_path_search_node_t *item = grid.free_nodes; item != NULL; item = item->next)
            assert(++recycled <= 88);
        assert(recycled == 88 &&
               ps2_func_1FC610(&clock, object.fB4) == 1 && clock.count == 1 &&
               route->f22 == 2 && ps2_func_333660(&clock, route) == 1);
    }
    static uint8_t directions[65025];
    static int32_t scores[65025];
    static ps2_path_route_heap_record_t heap_records[65026];
    int32_t collected[131], diagonal[256];
    memset(directions, 0x55, sizeof(directions));
    memset(scores, 0x55, sizeof(scores));
    memset(heap_records, 0x55, sizeof(heap_records));
    for(unsigned i = 0; i < 131; ++i)
        collected[i] = i >= 128 ? -1 : (int32_t)i;
    for(unsigned i = 0; i < 256; ++i)
        diagonal[i] = (int32_t)(i * 22 + i / 2);
    ps2_map_objects_t tile_objects = {.map = &map};
    registry.map_objects = &tile_objects;
    ps2_path_tile_search_view_t tile_search = {
        .width = 9, .height = 3, .world = &registry, .map_objects = &tile_objects,
        .terrain = &terrain, .obstructions = &grid_world,
        .directions = directions, .direction_slots = 65025,
        .scores = scores, .score_slots = 65025,
        .heap = {.records = heap_records, .record_slots = 65026},
        .generation = 248, .collected_ids = collected, .collected_slots = 131,
        .diagonal_costs = diagonal, .diagonal_slots = 256, .budget = -1
    };
    view.grid_enabled = &disabled;
    view.tile = &tile_search;
    for(unsigned i = 0; i < 27; ++i)
        grid_words[i] = 1;
    ps2_obstruction_pool_t *query_pool = ps2_obstruction_pool_create(512, 512);
    ps2_obstruction_view_t *query = ps2_obstruction_view_create(&grid_world, query_pool);
    assert(query_pool != NULL && query != NULL);
    ps2_obstruction_query_geometry_t query_geometry = {0};
    ps2_object_terrain_tables_t query_tables = {0};
    ps2_object_point_workspace_t query_workspace = {0};
    query_tables.costs[0] = costs;
    query->query_geometry = &query_geometry;
    for(unsigned i = 0; i < 4; ++i) {
        query->query_boundaries[i] = ps2_func_1F2320(query_pool);
        assert(query->query_boundaries[i] != NULL);
    }
    ps2_object_point_query_view_t query_point = {query, &query_tables, &query_workspace};
    ps2_object_segment_query_view_t query_segment = {&query_point, &map};
    int32_t ignored_ids[129] = {0};
    ps2_object_ignore_workspace_t ignored = {.ids = ignored_ids, .id_slots = 129};
    view.point = &query_point;
    view.segment = &query_segment;
    view.ignored = &ignored;
    ps2_object_t attached = {.id = 5};
    object.f1C = &attached;
    float half_sine[2048], axis[3] = {0, 1, 0};
    for(unsigned i = 0; i < 2048; ++i)
        half_sine[i] = sinf((float)i * 0x1.921fb6p+1f / 2048.0f);
    methods.rotate_motion = ps2_func_1E00E0;
    methods.set_motion_orientation = ps2_func_1DFC50;
    view.half_sine = half_sine;
    view.axis = axis;
    for(unsigned repeat = 0; repeat < 2; ++repeat) {
        route = ps2_func_333500(&clock);
        live_chain = ps2_func_1FC4F0(pools);
        assert(route != NULL && live_chain != NULL && ps2_func_1FDE40(route, 3) == 1);
        for(unsigned i = 0; i < 3; ++i) {
            route->vectors[i][0] = 7.25f;
            route->vectors[i][1] = 0;
            route->vectors[i][2] = 1.25f;
        }
        route->f20 = route->f22 = 3;
        live_chain->node = route;
        live_chain->f0C = route->f08;
        live_chain->f18 = -1;
        live_chain->f25 = live_chain->f26 = 2;
        live_chain->f27 = 3;
        object.fB4 = live_chain;
        object.fC4 = 0;
        player.motion_f0C = 0;
        assert(ps2_func_1E04F0(&object, &view) == 0 && object.fB4 != live_chain &&
               object.fB4->child == live_chain && object.fB4->f25 == 0 &&
               object.fB4->node->f20 >= 2 && object.fB4->node->f22 == 1 &&
               object.fB4->node->vectors[0][0] == 1.5f &&
               object.fB4->node->vectors[0][2] == 1.5f &&
               object.fB4->node->vectors[object.fB4->node->f20 - 1][0] == 7.5f &&
               object.fB4->node->vectors[object.fB4->node->f20 - 1][2] == 1.5f &&
               tile_search.expanded > 0 && tile_search.generation == repeat * 8 &&
               pending == NULL && player.motion_f0C == 1 && clock.count == 2);
        assert(ps2_func_1FC610(&clock, object.fB4) == 1 && clock.count == 1 &&
               route->f22 == 2 && ps2_func_333660(&clock, route) == 1);
    }
    int32_t collision_ids[64] = {0};
    ps2_obstruction_record_t *collision_records[256] = {0};
    ps2_path_ignored_ids_view_t collision_ignored = {
        .initial_storage = collision_ids, .initial_storage_count = 64
    };
    ps2_path_polygon_input_view_t collision_input = {
        .grid = &grid_world, .map_objects = &tile_objects, .ignored = &collision_ignored
    };
    ps2_path_collision_query_view_t collision_query = {
        .obstructions = query, .initial_records = collision_records,
        .initial_record_slots = 256
    };
    ps2_path_collision_search_view_t collision_search = {
        .registry = &registry, .query = &collision_query,
        .input = &collision_input, .ignored = &collision_ignored
    };
    registry.capacity = 1;
    registry.objects[object.id] = &object;
    view.polygon_enabled = &enabled;
    view.collision = &collision_search;
    view.terrain = &terrain;
    for(unsigned repeat = 0; repeat < 2; ++repeat) {
        for(unsigned i = 0; i < 4; ++i)
            collision_input.bounds[i] = (int32_t)(repeat * 4 + i);
        route = ps2_func_333500(&clock);
        live_chain = ps2_func_1FC4F0(pools);
        assert(route != NULL && live_chain != NULL && ps2_func_1FDE40(route, 3) == 1);
        for(unsigned i = 0; i < 3; ++i) {
            route->vectors[i][0] = 7.25f;
            route->vectors[i][1] = 0;
            route->vectors[i][2] = 1.25f;
        }
        route->f20 = route->f22 = 3;
        live_chain->node = route;
        live_chain->f0C = route->f08;
        live_chain->f18 = -1;
        live_chain->f25 = live_chain->f26 = 2;
        live_chain->f27 = 3;
        object.fB4 = live_chain;
        object.fC4 = 0;
        player.motion_f0C = 0;
        assert(ps2_func_1E04F0(&object, &view) == 0 &&
               object.fB4 != live_chain && object.fB4->child == live_chain &&
               object.fB4->node->f20 == 2 && object.fB4->node->f22 == 1 &&
               object.fB4->node->vectors[0][0] == 1.25f &&
               object.fB4->node->vectors[0][2] == 1.25f &&
               object.fB4->node->vectors[1][0] == 7.25f &&
               object.fB4->node->vectors[1][2] == 1.25f &&
               collision_ignored.enabled == 1 && collision_ignored.count == 1 &&
               collision_ignored.ids == collision_ids && collision_ids[0] == object.id &&
               collision_query.count == 0 && collision_query.records == collision_records &&
               pending == NULL && detached == NULL &&
               player.motion_f0C == 1 && clock.count == 2);
        for(unsigned i = 0; i < 4; ++i)
            assert(collision_input.bounds[i] == -1);
        assert(ps2_func_1FC610(&clock, object.fB4) == 1 && clock.count == 1 &&
               route->f22 == 2 && ps2_func_333660(&clock, route) == 1);
    }
    uint32_t wide_words[30] = {0};
    ps2_scn_tile_t wide_tiles[30] = {0};
    ps2_obstruction_grid_t wide_world = {
        .width = 10, .height = 3, .tiles = wide_words, .tile_count = 30
    };
    for(unsigned i = 0; i < 30; ++i)
        wide_words[i] = 1;
    map.width = grid.width = 10;
    map.tiles = wide_tiles;
    grid.last_x = 9;
    assert(ps2_func_1D2140(&grid) == 1 &&
           ps2_func_1D2320(&grid, &wide_world, 0, 0, 9, 2) == 1);
    ps2_obstruction_view_release(query);
    ps2_obstruction_pool_release(query_pool);
    query_pool = ps2_obstruction_pool_create(512, 512);
    query = ps2_obstruction_view_create(&wide_world, query_pool);
    assert(query_pool != NULL && query != NULL);
    query->query_geometry = &query_geometry;
    query_point.obstructions = query;
    for(unsigned i = 0; i < 4; ++i) {
        query->query_boundaries[i] = ps2_func_1F2320(query_pool);
        assert(query->query_boundaries[i] != NULL);
    }
    view.grid_enabled = &enabled;
    view.polygon_enabled = &disabled;
    view.collision = NULL;
    object.f1C = &attached;
    for(unsigned repeat = 0; repeat < 2; ++repeat) {
        route = ps2_func_333500(&clock);
        live_chain = ps2_func_1FC4F0(pools);
        assert(route != NULL && live_chain != NULL && ps2_func_1FDE40(route, 3) == 1);
        for(unsigned i = 0; i < 3; ++i) {
            route->vectors[i][0] = 9.25f;
            route->vectors[i][1] = 0;
            route->vectors[i][2] = 1.25f;
        }
        route->f20 = route->f22 = 3;
        live_chain->node = route;
        live_chain->f0C = route->f08;
        live_chain->f18 = -1;
        live_chain->f25 = live_chain->f26 = 2;
        live_chain->f27 = 3;
        object.fB4 = live_chain;
        object.fC4 = 0;
        player.motion_f0C = 0;
        assert(ps2_func_1E04F0(&object, &view) == 0 &&
               object.fB4 != live_chain && object.fB4->child == live_chain &&
               object.fB4->node->f20 == 3 && object.fB4->node->f22 == 1 &&
               object.fB4->node->vectors[0][0] == 1.25f &&
               object.fB4->node->vectors[1][0] == 8.5f &&
               object.fB4->node->vectors[1][2] == 1.5f &&
               object.fB4->node->vectors[2][0] == 9.25f &&
               object.fB4->node->vectors[2][2] == 1.25f &&
               grid.open_nodes == NULL && grid.closed_nodes == NULL &&
               pending == NULL && detached == NULL &&
               tile_search.generation == 8 && clock.count == 2);
        unsigned recycled = 0;
        for(ps2_path_search_node_t *item = grid.free_nodes; item != NULL; item = item->next)
            assert(++recycled <= 88);
        assert(recycled == 88 &&
               ps2_func_1FC610(&clock, object.fB4) == 1 && clock.count == 1 &&
               route->f22 == 2 && ps2_func_333660(&clock, route) == 1);
    }
    ps2_obstruction_view_release(query);
    ps2_obstruction_pool_release(query_pool);
    assert(ps2_func_1FC460(pools, object.fBC) == 1);
    free(pools);
}

static void check_motion_turn_constraints(void) {
    ps2_scn_tile_t tiles[4] = {0};
    ps2_scn_map_t map = {.width = 2, .height = 2, .tiles = tiles};
    ps2_object_registry_t world = {.map = &map};
    ps2_object_player_t player = {.registry = &world};
    ps2_object_master_t master = {
        .speed = 1.0f, .fBC = 0.25f, .motion_limit_58 = ps2_func_1C56E0,
        .motion_limit_5C = ps2_func_1C56F0, .turn_rate = ps2_func_1C2AE0
    };
    ps2_object_vtable_t methods = {
        .set_motion_258 = ps2_func_1DFEF0, .set_motion_260 = ps2_func_1DFF80,
        .terrain_speed = ps2_func_1E2C90
    };
    ps2_object_t object = {
        .master = &master, .owner = &player, .vtable = &methods,
        .f90 = 0.5f, .f94 = 2.0f, .f98 = 0.5f, .f9C = {.x = 1.0f}
    };
    float current[3] = {1, 0, 0}, goal[3] = {0, 0, 1}, scratch[3], angle = 99;
    int32_t changed = 99;
    assert(ps2_func_1E2E10(&object, current, goal, 0.5f, &changed, &angle, scratch) == 1 &&
           changed == 1 && angle == -0.125f);
    angle = 99;
    assert(ps2_func_1E2E10(&object, current, goal, 0.5f, &changed, &angle, NULL) == -1 &&
           changed == 1 && angle == 99);
    master.turn_rate = NULL;
    changed = 99;
    assert(ps2_func_1E2E10(&object, current, goal, 0.5f, &changed, &angle, scratch) == -1 &&
           changed == 99 && angle == 99);
    master.turn_rate = ps2_func_1C2AE0;
    ps2_object_master_t clone = {0};
    assert(ps2_func_1C2ED0(&clone, &master) == 1);
    clone.fBC = 0.125f;
    object.master = &clone;
    assert(ps2_func_1E2E10(&object, current, goal, 1.0f, &changed, &angle, scratch) == 1 &&
           changed == 1 && angle == -0.125f);
    object.master = &master;
    ps2_path_pools_t *paths = calloc(1, sizeof(*paths));
    assert(paths != NULL);
    assert(ps2_func_1E30A0(&object, paths, NULL, 0, NULL) == 1 &&
           object.fBC != NULL && object.fBC->vectors[1][2] == 0x1.fffffep+127f);
    object.fBC->vectors[0][2] = 0.25f;
    float point[3] = {0.5f, 2.0f, 1.5f};
    methods.set_motion_258 = NULL;
    assert(ps2_func_1E30A0(&object, paths, point, 256, scratch) == -1 &&
           object.fBC->vectors[1][2] == -0x1.fffffep+127f &&
           object.fBC->vectors[0][2] == 0.25f);
    methods.set_motion_258 = ps2_func_1DFEF0;
    assert(ps2_func_1E30A0(&object, paths, point, 0, scratch) == 1 &&
           object.fBC->vectors[1][2] == 0x1.fffffep+127f &&
           scratch[0] == 0.0f && scratch[1] == 0.0f && scratch[2] == 1.0f);
    assert(ps2_func_1FC460(paths, object.fBC) == 1);
    object.fBC = NULL;
    free(paths);
}

static void check_movement_tile_search(void) {
    ps2_scn_tile_t tiles[9] = {{0}};
    ps2_scn_map_t map = {.width = 3, .height = 3, .tiles = tiles};
    ps2_map_objects_t sidecar = {.map = &map};
    uint32_t words[9] = {0};
    ps2_obstruction_grid_t grid = {.width = 3, .height = 3, .tiles = words, .tile_count = 9};
    float costs[32] = {0};
    const float *banks[] = {costs};
    ps2_object_region_view_t terrain = {.costs = banks, .cost_bank_count = 1, .cost_count = 32};
    const ps2_object_vtable_t methods = {.speed = ps2_func_2796A0};
    ps2_object_master_t master = {.id = 42, .speed = 1.0f};
    ps2_object_player_t owner = {0};
    ps2_object_t object = {.vtable = &methods, .master = &master, .owner = &owner, .f64 = -1};
    ps2_object_registry_t *world = calloc(1, sizeof(*world));
    uint8_t *directions = malloc(65025);
    int32_t *scores = calloc(65025, sizeof(*scores));
    ps2_path_route_heap_record_t records[32] = {{0}};
    int32_t collected[131] = {0}, diagonal[256] = {[1] = 22, [2] = 45};
    assert(world != NULL && directions != NULL && scores != NULL);
    world->map = &map;
    world->map_objects = &sidecar;
    world->timestamp = 123;
    collected[128] = collected[129] = collected[130] = -1;
    memset(directions, 0x55, 65025);
    ps2_path_tile_search_view_t view = {
        .width = 3, .height = 3, .world = world, .map_objects = &sidecar,
        .terrain = &terrain, .obstructions = &grid, .directions = directions,
        .direction_slots = 65025, .scores = scores, .score_slots = 65025,
        .heap = {.records = records, .record_slots = 32},
        .generation = 240, .collected_ids = collected, .collected_slots = 131,
        .diagonal_costs = diagonal, .diagonal_slots = 256, .budget = -1
    };
    ps2_path_node_t output;
    assert(ps2_func_1FD400(&output, 170) == &output && ps2_func_1FDE40(&output, 8) == 1);
    float (*payload)[3] = output.vectors;
    float cost = 99.0f;
    assert(ps2_func_1FF060(&view, 0, 0, 2, 2, &object, -1, &cost, 0.0f,
                           -1, -1, &output, 0) == 1);
    assert(cost == 45.0f && output.f20 == 2 && output.f14 == 123 &&
           output.vectors == payload && output.vectors[0][0] == 0.5f &&
           output.vectors[1][0] == 2.5f && view.generation == 0);
    for(unsigned x = 0; x < 255; ++x)
        for(unsigned y = 0; y < 255; ++y)
            if(x >= 3 || y >= 3)
                assert(directions[x * 255 + y] == 255);
    for(unsigned i = 0; i < 9; ++i)
        words[i] = 1;
    assert(ps2_func_1FF060(&view, 0, 0, 2, 2, &object, -1, &cost, 0.0f,
                           -1, -1, &output, 0) == 0 &&
           output.f20 == 1 && output.vectors == payload && cost == 45.0f);
    assert(ps2_func_1FF060(NULL, 0, 0, 2, 2, NULL, -1, &cost, 0.0f,
                           -1, -1, &output, 0) == 0 && output.f20 == 0 && cost == 0.0f);
    for(unsigned i = 0; i < 9; ++i)
        words[i] = 0;
    output.f20 = 2;
    cost = 99.0f;
    view.directions = NULL;
    assert(ps2_func_1FF060(&view, 0, 0, 2, 2, &object, -1, &cost, 0.0f,
                           -1, -1, &output, 0) == -1 &&
           output.f20 == 2 && cost == 99.0f && view.heap.count == 0 && view.expanded == 1);
    assert(ps2_func_1FDFC0(&output) == 1);
    free(scores);
    free(directions);
    free(world);
}

int main(void) {
    check_query_filters();
    check_query_geometry();
    check_query_boundaries();
    check_hierarchical_query();
    check_point_clearance();
    check_first_obstruction();
    check_path_smoothing();
    check_navigation_masks();
    check_navigation_nodes();
    check_navigation_edges();
    check_navigation_initialization();
    check_navigation_reconstruction();
    check_path_ignored_ids();
    check_path_exclusion_setup();
    check_collision_workspace();
    check_polygon_intersection();
    check_collision_candidates();
    check_polygon_insertion();
    check_polygon_rectangles();
    check_polygon_storage();
    check_polygon_merge();
    check_polygon_bank();
    check_polygon_grid_input();
    check_polygon_direction_queries();
    check_collision_frontier();
    check_collision_search();
    check_movement_route_helpers();
    check_movement_route_obstacles();
    check_movement_tile_route();
    check_movement_tile_search();
    check_motion_vector_aliases();
    check_motion_rotation_aliases();
    check_group_motion_queries();
    check_motion_integrator_vectors();
    check_complete_motion_tick_accesses();
    check_motion_turn_constraints();
    check_parent_chain_route();
    check_local_collision_path();
    check_map_generated_navigation_route();
    check_navigation_search();
    check_navigation_route();
    check_candidate_adjustment();
    check_segment_query();
    check_motion_ignore_bank();
    check_perimeter_search();
    check_member_placement();
    check_diplomacy_changes();
    check_building_clearance_filter();
    check_bucket_boundaries();
    check_real_services();
    check_errors();
    check_shrink_failure();
    puts("original 1D09C0 -> vt08/2639D0/2637C0/267EB0 and real services: PASS");
    return 0;
}
