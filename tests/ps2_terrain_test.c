#include "../src/ps2_terrain.h"
#include "../src/ps2_random.h"
#include "../src/ps2_visibility.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { TERRAIN_TEST_AREA = 64, TERRAIN_TEST_DEFINITIONS = 33 };

static float test_float(int32_t bits) {
    float result;
    memcpy(&result, &bits, sizeof(result));
    return result;
}

static int32_t test_word(float value) {
    int32_t result;
    memcpy(&result, &value, sizeof(result));
    return result;
}

static uint32_t node_token(const ps2_terrain_overlay_node_t *node,
                            const ps2_terrain_overlay_node_t *nodes) {
    return node == NULL ? 0 : UINT32_C(0x16000000) + (uint32_t)(node - nodes) * 8;
}

/* Deliberately independent of the shared ctypes/native-struct ABI. */
int verify_terrain_case(const int32_t *cfg, const int32_t *definition_words,
                         const uint8_t *input, uint8_t *output, int32_t *report) {
    static const ps2_object_vtable_t methods = {
        .set_state = ps2_func_268200, .state7 = ps2_func_267DD0,
        .visibility_teardown = ps2_func_267EB0
    };
    ps2_scn_tile_t tiles[TERRAIN_TEST_AREA];
    ps2_scn_map_t map = {cfg[1], cfg[2], tiles};
    ps2_terrain_definition_t definitions[TERRAIN_TEST_DEFINITIONS];
    ps2_terrain_population_t population[TERRAIN_TEST_DEFINITIONS];
    ps2_terrain_overlay_node_t nodes[TERRAIN_TEST_AREA] = {0};
    uint8_t payloads[TERRAIN_TEST_AREA][16];
    void *items[TERRAIN_TEST_AREA] = {0};
    ps2_terrain_map_view_t overlays = {
        .map = &map, .definitions = definitions, .definition_count = TERRAIN_TEST_DEFINITIONS,
        .items = items, .item_count = TERRAIN_TEST_AREA
    };
    ps2_object_registry_t *world = calloc(1, sizeof(*world));
    ps2_object_master_t building_master = {0}, object_master[4] = {{0}};
    ps2_object_t building = {0}, objects[4] = {{0}}, *object_buffer[4];
    ps2_object_t **object_items[TERRAIN_TEST_AREA] = {0};
    ps2_map_objects_t spatial = {.map = &map, .items = object_items};
    ps2_object_player_t owner = {0}, other = {0}, *players[2] = {&owner, &other};
    const ps2_object_master_t *masters[128] = {0};
    ps2_visibility_t *visibility = calloc(1, sizeof(*visibility));
    uint32_t words[TERRAIN_TEST_AREA];
    float costs[TERRAIN_TEST_DEFINITIONS];
    ps2_terrain_placement_t placements[4], placement;
    ps2_terrain_update_view_t updates = {
        .terrain = &overlays, .terrain_count = 33,
        .population = population, .population_count = TERRAIN_TEST_DEFINITIONS,
        .objects = &spatial, .placements = placements, .placement_count = 4,
        .game_mode = cfg[12]
    };
    uint8_t deferred = (uint8_t)cfg[18];
    ps2_building_terrain_view_t view = {
        .updates = &updates, .deferred = &deferred,
        .map_f8ECD = (uint8_t)cfg[16], .map_f8ECE = (uint8_t)cfg[17]
    };
    int32_t blocker = -1777;
    int area = map.width * map.height, occupied_index = cfg[4] * map.width + cfg[3];
    int result = -1;
    assert(world != NULL && visibility != NULL && area > 0 && area <= TERRAIN_TEST_AREA);
    assert(cfg[19] >= 0 && cfg[19] <= 4);
    memset(report, 0, 512 * sizeof(*report));
    memcpy(tiles, input, (size_t)area * sizeof(*tiles));
    memset(population, 0, sizeof(population));
    for(int i = 0; i < TERRAIN_TEST_DEFINITIONS; ++i) {
        definitions[i] = (ps2_terrain_definition_t){
            (int16_t)definition_words[i * 3], definition_words[i * 3 + 1],
            (uint8_t)definition_words[i * 3 + 2], 0, {0}
        };
        population[i].count = (int16_t)(cfg[24] & 7);
        for(int j = 0; j < population[i].count; ++j) {
            population[i].ids[j] = cfg[24] & 256 ? -1 : (int16_t)(100 + j % 4);
            population[i].density[j] = (int16_t)cfg[46];
            population[i].mode[j] = (uint8_t)((cfg[47] + j) % 3);
        }
        costs[i] = cfg[31] == 1 || (cfg[31] == 2 && i % 3 == 0) ? 0.0f : 1.0f;
    }
    for(int i = 0; i < area; ++i) {
        int kind = tiles[i].f04;
        int active = ((uint32_t)cfg[23] >> (i % 32)) & 1;
        assert(kind < PS2_TERRAIN_OVERLAY_KINDS);
        words[i] = (uint32_t)cfg[15];
        nodes[i].item.data = payloads[i];
        overlays.node_count[kind]++;
        if(active) {
            items[i] = payloads[i];
            nodes[i].item.tile = &tiles[i];
            if(overlays.tails[kind] != NULL)
                overlays.tails[kind]->next = &nodes[i];
            else
                overlays.heads[kind] = &nodes[i];
            overlays.tails[kind] = &nodes[i];
        } else {
            nodes[i].next = overlays.free_heads[kind];
            overlays.free_heads[kind] = &nodes[i];
        }
    }
    world->map = &map;
    world->visibility_tiles = words;
    world->current_player = cfg[14] ? 0 : 1;
    world->player_count = 2;
    world->players = players;
    world->map_objects = &spatial;
    owner.registry = other.registry = world;
    owner.visibility = other.visibility = visibility;
    owner.master = masters; owner.master_count = 128;
    owner.fog_visible_mask = other.fog_visible_mask = 1;
    owner.fog_explored_mask = other.fog_explored_mask = 2;
    visibility->registry = world;
    visibility->owner = &owner;
    visibility->map = &map;
    visibility->width = map.width; visibility->height = map.height;
    visibility->counts = visibility->buffer;
    building_master.id = (int16_t)cfg[13];
    building_master.f4C = test_float(cfg[25]); building_master.f50 = test_float(cfg[26]);
    building_master.size_x = test_float(cfg[36]); building_master.size_y = test_float(cfg[37]);
    building_master.size_z = test_float(cfg[38]);
    building_master.unit_class = (int16_t)cfg[48];
    building.master = &building_master; building.owner = &owner;
    building.x = test_float(cfg[27]); building.y = test_float(cfg[28]);
    placement = (ps2_terrain_placement_t){
        &building_master, (int16_t)cfg[32], (int16_t)cfg[33], (int16_t)cfg[34],
        (uint8_t)cfg[29], costs, TERRAIN_TEST_DEFINITIONS, ps2_func_1C7860
    };
    for(int i = 0; i < 4; ++i) {
        object_master[i].id = (int16_t)(100 + i);
        object_master[i].type = (uint8_t)cfg[50];
        object_master[i].unit_class = (int16_t)cfg[49];
        object_master[i].size_x = test_float(cfg[36]);
        object_master[i].size_y = test_float(cfg[37]);
        object_master[i].size_z = test_float(cfg[38]);
        object_master[i].f4C = test_float(cfg[25]);
        object_master[i].f50 = test_float(cfg[26]);
        object_master[i].f40 = (uint8_t)cfg[51];
        masters[100 + i] = &object_master[i];
        placements[i] = placement; placements[i].master = &object_master[i];
        objects[i].master = &object_master[i];
        objects[i].owner = (cfg[45] & (1 << i)) ? &other : &owner;
        objects[i].state = (uint8_t)cfg[52];
        objects[i].pool_type = (uint8_t)cfg[50];
        objects[i].id = (int16_t)(700 + i);
        objects[i].hitpoints = 123.5f + (float)i;
        objects[i].vtable = &methods;
        objects[i].x = building.x + (float)i * 0.25f;
        objects[i].y = building.y + (float)i * 0.25f;
        object_buffer[i] = &objects[i];
    }
    if(cfg[19] > 0) {
        assert(occupied_index >= 0 && occupied_index < area);
        tiles[occupied_index].f0D = (uint8_t)cfg[19];
        object_items[occupied_index] = object_buffer;
    }
    ps2_func_119858((uint32_t)cfg[11]);
    switch(cfg[0]) {
        case 0:
            updates.terrain_count = (int16_t)cfg[53];
            result = ps2_func_1CF9B0(&updates, cfg[9] ? &owner : NULL,
                cfg[3], cfg[4], cfg[5], cfg[6], cfg[7], (uint8_t)cfg[8], cfg[10]);
            break;
        case 1:
            result = ps2_func_270BA0(&building, &view, cfg[7]);
            break;
        case 2:
            result = ps2_func_270A20(&building, &view, cfg[7]);
            break;
        case 3:
            result = ps2_func_1CDF30(&updates, &owner, cfg[4], cfg[3], cfg[20],
                                      cfg[10], cfg[21], cfg[22]);
            break;
        case 4:
            building_master.id = (int16_t)cfg[35];
            result = ps2_func_1C7860(&updates, &placement, &owner,
                building.x, building.y, &blocker, (uint8_t)cfg[39], (uint8_t)cfg[40],
                0, cfg[41], (uint8_t)cfg[42], (uint8_t)cfg[43],
                cfg[44] ? &objects[0] : NULL, 0,
                cfg[54] ? &objects[0] : NULL);
            break;
        case 5:
            building.f15A = (uint8_t)cfg[18];
            result = ps2_func_270E30(&building, &view);
            deferred = building.f15A;
            break;
        default:
            assert(0);
    }
    report[0] = result;
    report[1] = ps2_func_119868();
    report[2] = deferred;
    report[3] = blocker;
    report[4] = test_word(building_master.size_z);
    for(int i = 0; i < 4; ++i) {
        report[8 + i * 3] = objects[i].state;
        report[9 + i * 3] = test_word(objects[i].hitpoints);
        report[10 + i * 3] = objects[i].flags;
    }
    for(int i = 0; i < PS2_TERRAIN_OVERLAY_KINDS; ++i) {
        report[32 + i * 3] = (int32_t)node_token(overlays.heads[i], nodes);
        report[33 + i * 3] = (int32_t)node_token(overlays.tails[i], nodes);
        report[34 + i * 3] = (int32_t)node_token(overlays.free_heads[i], nodes);
    }
    for(int i = 0; i < area; ++i) {
        uint32_t token;
        uintptr_t payload = (uintptr_t)nodes[i].item.data;
        uintptr_t start = (uintptr_t)tiles;
        if(payload >= start && payload < start + (size_t)area * sizeof(*tiles))
            token = UINT32_C(0x14000000) + (uint32_t)(payload - start);
        else
            token = UINT32_C(0x17000000) + (uint32_t)i * 16;
        report[96 + i * 2] = (int32_t)token;
        report[97 + i * 2] = (int32_t)node_token(nodes[i].next, nodes);
        tiles[i].object = items[i] == NULL ? 0 : UINT32_C(0x17000000) + (uint32_t)i * 16;
    }
    memcpy(output, tiles, (size_t)area * sizeof(*tiles));
    free(visibility);
    free(world);
    return result;
}

#ifndef PS2_TERRAIN_VERIFY_SHIM
static void terrain_initialize(ps2_object_t *self, const ps2_object_master_t *master,
                                 ps2_object_player_t *owner, int enabled,
                                 float x, float y, float z) {
    assert(ps2_func_263700(self, owner->registry->initialization, master, owner,
                           enabled, x, y, z) == 1);
}

static int terrain_move(ps2_object_t *self, const ps2_object_derived_motion_view_t *view,
                          float x, float y, float z, float *height) {
    return ps2_func_266D20(self, view->base, x, y, z, height);
}

static const ps2_object_vtable_t population_methods = {
    .initialize = terrain_initialize, .set_graphic = ps2_func_2673D0,
    .move = terrain_move, .set_elevation = ps2_func_267380,
    .reveal = ps2_func_268A60, .remove_vision = ps2_func_268C30,
    .set_state = ps2_func_268200, .state7 = ps2_func_267DD0,
    .visibility_teardown = ps2_func_267EB0,
    .delete_object = ps2_func_2639D0
};

static void check_real_population_creation_and_removal(void) {
    ps2_scn_tile_t tiles[64] = {{0}};
    ps2_scn_map_t map = {8, 8, tiles};
    ps2_terrain_definition_t definition = {.alternate = -1, .enabled = 1};
    ps2_terrain_population_t population = {.ids = {0}, .density = {2250},
                                             .mode = {1}, .count = 1};
    void *overlays[64] = {0};
    ps2_terrain_map_view_t terrain = {
        .map = &map, .definitions = &definition, .definition_count = 1,
        .items = overlays, .item_count = 64
    };
    ps2_map_objects_t *spatial = ps2_map_objects_create(&map);
    ps2_object_pool_t *pool = calloc(1, sizeof(*pool));
    ps2_object_registry_t *world = calloc(1, sizeof(*world));
    ps2_object_master_t master = {
        .type = 20, .id = 0, .base_id = 0, .unit_class = 13, .hitpoints = 123,
        .create = ps2_func_1C2DC0, .standing_graphic_id = -1, .creation_sound_id = -1,
        .size_x = 0.25f, .size_y = 0.25f, .f4C = 0.25f, .f50 = 0.25f
    };
    const ps2_object_master_t *masters[] = {&master};
    ps2_object_t *registered[16] = {0};
    ps2_object_player_t owner = {
        .master = masters, .master_count = 1, .objects = {registered, 0, 16, 0},
        .registry = world, .pool = pool, .vtable = &ps2_rge_object_player_vtable
    };
    ps2_object_motion_view_t motion = {
        .map_objects = spatial, .limit_x = 8.0f, .limit_y = 8.0f,
        .scale_x = 30, .scale_y = 15
    };
    ps2_object_derived_motion_view_t derived = {.base = &motion};
    ps2_object_graphic_view_t graphics = {0};
    ps2_object_initialization_view_t initialization = {.motion = &derived, .graphics = &graphics};
    float cost = 1.0f;
    ps2_terrain_placement_t placement = {
        .master = &master, .adjacent = -1, .terrain_a = -1, .terrain_b = -1,
        .costs = &cost, .cost_count = 1, .check = ps2_func_1C7860
    };
    ps2_object_destruction_view_t destruction = {.game_world = &world,
                                                   .base_vtable = &population_methods};
    ps2_terrain_update_view_t updates = {
        .terrain = &terrain, .terrain_count = 1, .population = &population,
        .population_count = 1, .objects = spatial, .destruction = &destruction,
        .placements = &placement, .placement_count = 1
    };
    assert(spatial != NULL && pool != NULL && world != NULL);
    for(unsigned i = 0; i < 3; ++i)
        master.storage[i].id = -1;
    ps2_object_registry_init(world);
    world->map = &map; world->map_objects = spatial;
    world->initialization = &initialization;
    ps2_func_366F90(pool);
    for(unsigned i = 0; i < 4; ++i)
        ps2_object_pool_normal_slot(pool, i)->vtable = &population_methods;
    ps2_func_119858(1);
    assert(ps2_func_1CDF30(&updates, &owner, 2, 2, -1, 0, -1, -1) == 1);
    assert(owner.objects.count >= 2 && owner.objects.count <= 3);
    assert(world->count == owner.objects.count && pool->next == owner.objects.count);
    assert(tiles[18].f0D == owner.objects.count);
    for(int i = 0; i < owner.objects.count; ++i) {
        assert(registered[i] == ps2_object_pool_normal_slot(pool, (size_t)i) && world->objects[registered[i]->id] == registered[i]);
        assert(registered[i]->x == 2.5f && registered[i]->y == 2.5f);
        assert(registered[i]->hitpoints == 123.0f && registered[i]->tile == &tiles[18]);
    }
    ps2_map_objects_release(spatial);
    ps2_object_pool_release(pool);
    free(pool);

    spatial = ps2_map_objects_create(&map);
    updates.objects = spatial; world->map_objects = spatial;
    world->count = 0; owner.objects.count = 0;
    memset(world->objects, 0, sizeof(world->objects));
    memset(&owner.counts_a, 0, sizeof(owner.counts_a));
    memset(&owner.counts_b, 0, sizeof(owner.counts_b));
    population.ids[0] = -1;
    for(int i = 0; i < 2; ++i) {
        ps2_object_t *object = calloc(1, sizeof(*object));
        assert(object != NULL);
        object->master = &master; object->owner = &owner;
        object->vtable = &population_methods; object->state = 7; object->f64 = -1;
        object->id = (int16_t)(700 + i); object->tile = &tiles[18];
        assert(ps2_func_2077B0(&owner, object, 0, 0) == i);
        object->player_index = (int16_t)i;
        assert(ps2_func_1D0CB0(spatial, 2, 2, object) == 1);
    }
    assert(ps2_func_1CDF30(&updates, &owner, 2, 2, -1, 1, -1, -1) == 1);
    assert(owner.objects.count == 0 && world->count == 0);
    assert(tiles[18].f0D == 0 && tiles[18].f0F == 0);
    assert(world->objects[700] == NULL && world->objects[701] == NULL);
    ps2_map_objects_release(spatial);
    free(world);
}

static void check_paint_notifications(void) {
    int32_t cfg[64] = {0}, defs[99], report[512];
    uint8_t input[64 * 28] = {0}, output[sizeof(input)];
    for(int i = 0; i < 33; ++i) {
        defs[i * 3] = -1; defs[i * 3 + 1] = i; defs[i * 3 + 2] = 1;
    }
    cfg[1] = cfg[2] = 8; cfg[3] = cfg[4] = cfg[5] = cfg[6] = 2;
    cfg[7] = 1; cfg[8] = 1; cfg[23] = -1; cfg[53] = 33;
    assert(verify_terrain_case(cfg, defs, input, output, report) == 1);
    assert(output[(2 * 8 + 2) * 28 + 5] == 1);
    assert(output[(1 * 8 + 1) * 28 + 7] == 0xCC);
    assert(output[(3 * 8 + 3) * 28 + 7] == 0xCC);
    assert(output[0 * 28 + 7] == 0);
    assert(report[96 + (2 * 8 + 2) * 2] == 0x17000120);
    assert(report[34] != 0);
    cfg[8] = 0;
    assert(verify_terrain_case(cfg, defs, input, output, report) == 1);
    assert(output[(2 * 8 + 2) * 28 + 5] == 0);
    assert(output[(2 * 8 + 2) * 28 + 7] == 0xCC);
    defs[3 + 2] = 0; defs[3] = 2; defs[6 + 2] = 2;
    assert(verify_terrain_case(cfg, defs, input, output, report) == 1);
    assert(memcmp(input, output, 16) == 0);
    defs[6 + 2] = 1;
    assert(verify_terrain_case(cfg, defs, input, output, report) == 1);
    assert(output[(2 * 8 + 2) * 28 + 7] == 0xCC);
}

static void check_population_notification(void) {
    int32_t cfg[64] = {0}, defs[99], report[512];
    uint8_t input[64 * 28] = {0}, output[sizeof(input)];
    for(int i = 0; i < 33; ++i) {
        defs[i * 3] = -1; defs[i * 3 + 1] = i; defs[i * 3 + 2] = 1;
    }
    cfg[0] = 3; cfg[1] = cfg[2] = 8; cfg[3] = cfg[4] = 2;
    cfg[19] = 4; cfg[24] = 2; cfg[20] = 0;
    cfg[21] = cfg[22] = 101; cfg[45] = 4; cfg[52] = 4;
    assert(verify_terrain_case(cfg, defs, input, output, report) == 1);
    assert(report[8] == 7 && report[9] == 0);
    assert(report[11] == 4 && report[14] == 4 && report[17] == 4);
    cfg[20] = -1;
    assert(verify_terrain_case(cfg, defs, input, output, report) == 1);
    assert(report[8] == 7 && report[11] == 4 && report[14] == 4 && report[17] == 7);
    cfg[24] = 0;
    assert(verify_terrain_case(cfg, defs, input, output, report) == 1);
    assert(report[8] == 4 && report[17] == 4);
    cfg[19] = 0; cfg[24] = 3; cfg[46] = 2250; cfg[31] = 1;
    cfg[32] = cfg[33] = cfg[34] = -1;
    cfg[25] = cfg[26] = test_word(0.25f);
    assert(verify_terrain_case(cfg, defs, input, output, report) == 1);
    cfg[47] = 1; cfg[24] = 1; cfg[46] = 1000; cfg[31] = 0;
    assert(verify_terrain_case(cfg, defs, input, output, report) == -1);
    input[(2 * 8 + 2) * 28 + 13] = 251;
    assert(verify_terrain_case(cfg, defs, input, output, report) == -1);
}

static void check_building_fog_and_extents(void) {
    int32_t cfg[64] = {0}, defs[99], report[512];
    uint8_t input[64 * 28] = {0}, output[sizeof(input)];
    for(int i = 0; i < 33; ++i) {
        defs[i * 3] = -1; defs[i * 3 + 1] = i; defs[i * 3 + 2] = 1;
    }
    cfg[0] = 2; cfg[1] = cfg[2] = 8; cfg[7] = 8; cfg[13] = 109;
    cfg[25] = cfg[26] = test_word(2.0f);
    cfg[27] = cfg[28] = test_word(3.0f); cfg[18] = 255;
    assert(verify_terrain_case(cfg, defs, input, output, report) == 1);
    assert(report[2] == 27 && memcmp(input, output, sizeof(input)) == 0);
    cfg[0] = 5; cfg[18] = 27;
    assert(verify_terrain_case(cfg, defs, input, output, report) == 1);
    assert(report[2] == 255 && output[(1 * 8 + 1) * 28 + 5] == 27 &&
           output[(5 * 8 + 5) * 28 + 7] == 0xCC);
    cfg[18] = 255;
    assert(verify_terrain_case(cfg, defs, input, output, report) == 1);
    assert(report[2] == 255 && memcmp(input, output, sizeof(input)) == 0);
    ps2_object_t deferred = {.f15A = 255};
    assert(ps2_func_270E30(&deferred, NULL) == 1 && deferred.f15A == 255);
    deferred.f15A = 27;
    assert(ps2_func_270E30(&deferred, NULL) == -1 && deferred.f15A == 27);
    cfg[0] = 2;
    cfg[15] = 2;
    assert(verify_terrain_case(cfg, defs, input, output, report) == 1);
    assert(report[2] == 255);
    assert(output[(1 * 8 + 1) * 28 + 5] == 27);
    assert(output[(3 * 8 + 1) * 28 + 5] == 0);
    assert(output[(4 * 8 + 2) * 28 + 5] == 0);
    assert(output[(4 * 8 + 3) * 28 + 5] == 27);
    assert(output[(5 * 8 + 5) * 28 + 7] == 0xCC);
    cfg[12] = 7; cfg[15] = 1;
    assert(verify_terrain_case(cfg, defs, input, output, report) == 1);
    assert(memcmp(input, output, sizeof(input)) == 0);
    cfg[13] = 50;
    assert(verify_terrain_case(cfg, defs, input, output, report) == 1);
    assert(output[(3 * 8 + 1) * 28 + 5] == 27);
}

static const ps2_object_t *type70_blocker;
static ps2_object_player_t *type70_current;
static const ps2_object_garrison_query_view_t *type70_query_view;
static int32_t type70_capacity_result;

static int type70_capacity(ps2_object_t *blocker, int32_t *result) {
    assert(blocker == type70_blocker);
    *result = type70_capacity_result;
    return 1;
}

static int type70_can_garrison(ps2_object_t *blocker,
                                    ps2_object_player_t *current,
                                    int16_t selected, int32_t zero) {
    assert(blocker == type70_blocker && current == type70_current);
    assert(selected == 3 && zero == 0);
    return ps2_func_278990(blocker, current, selected, zero, type70_query_view);
}

static void check_type70_placement(void) {
    ps2_scn_tile_t tiles[64] = {{0}};
    ps2_scn_map_t map = {.width = 8, .height = 8, .tiles = tiles};
    ps2_terrain_map_view_t terrain = {.map = &map};
    ps2_object_t blocker = {.id = 42, .x = 3.5f, .y = 3.5f,
                             .state = 2, .pool_type = 80, .hitpoints = 100.0f};
    ps2_object_t *bucket[] = {&blocker}, **items[64] = {0};
    ps2_map_objects_t spatial = {.map = &map, .items = items};
    ps2_object_master_t master = {.type = 70, .size_x = 0.5f,
                                   .size_y = 0.5f, .size_z = 1.0f, .unit_class = 4};
    ps2_object_master_t other_master = {.type = 80, .size_x = 0.5f,
                                         .size_y = 0.5f, .size_z = 1.0f,
                                         .hitpoints = 100, .f01 = 4, .f1A8 = 1};
    ps2_object_task_t task = {.data = {.f06 = 3, .f08 = 3}};
    ps2_object_task_t *tasks[] = {&task};
    ps2_object_task_list_t task_list = {.tasks = tasks, .count = 1, .capacity = 1};
    const ps2_object_master_t *masters[4] = {NULL, NULL, NULL, &master};
    float fraction = 0.2f;
    ps2_object_garrison_query_view_t garrison = {
        .minimum_health_fraction = &fraction, .capacity = type70_capacity
    };
    float cost = 1.0f;
    ps2_terrain_placement_t placement = {
        .master = &master, .adjacent = -1, .terrain_a = -1, .terrain_b = -1,
        .costs = &cost, .cost_count = 1, .check = ps2_func_2D7F90
    };
    ps2_object_registry_t *world = calloc(1, sizeof(*world));
    ps2_object_player_t owner = {.registry = world}, *players[] = {&owner};
    int16_t selected = 3;
    ps2_terrain_update_view_t view = {
        .terrain = &terrain, .objects = &spatial, .game_mode = 7,
        .mode7_master_id = &selected, .mode7_can_garrison = type70_can_garrison
    };
    int32_t blocked = -1;
    assert(world != NULL);
    blocker.master = &other_master;
    blocker.owner = &owner;
    master.tasks = &task_list;
    owner.master = masters;
    owner.master_count = 4;
    tiles[3 * 8 + 3].f0D = 1;
    items[3 * 8 + 3] = bucket;
    world->capacity = 128;
    world->objects[42] = &blocker;
    world->players = players;
    world->player_count = 1;
    world->current_player = 0;
    type70_blocker = &blocker;
    type70_current = &owner;
    type70_query_view = &garrison;
    type70_capacity_result = 0x101;
    assert(ps2_func_314550(world, 0, 3, 0x103, 0x103) == 1);
    task.data.f08 = 0x103;
    assert(ps2_func_314550(world, 0, 3, 3, 3) == 0);
    task.data.f08 = 3;
    assert(ps2_func_278990(NULL, NULL, -1, 0, NULL) == 0);
    blocker.hitpoints = 20.0f;
    assert(ps2_func_278990(&blocker, &owner, 3, 0, &garrison) == 0);
    blocker.hitpoints = 100.0f;
    assert(ps2_func_1C7860(&view, &placement, &owner, 3.5f, 3.5f,
                            &blocked, 0, 0, 0, 0, 0, 1, NULL, 0, NULL) == 6);
    assert(ps2_func_2D7F90(&view, &placement, &owner, 3.5f, 3.5f,
                            &blocked, 0, 0, 0, 0, 0, 1, NULL, 0, NULL) == 9);
    assert(blocked == 42);
    type70_capacity_result = 0x102;
    assert(ps2_func_278990(&blocker, &owner, 3, 0, &garrison) == 0);
    type70_capacity_result = 0x101;
    other_master.unit_class = 20;
    assert(ps2_func_278990(&blocker, &owner, 3, 0, &garrison) == 0);
    task.data.f08 = 20;
    assert(ps2_func_278990(&blocker, &owner, 3, 0, &garrison) == 1);
    other_master.type = blocker.pool_type = 70;
    blocker.f68 = (uint32_t)test_word(NAN);
    assert(ps2_func_2D7F90(&view, &placement, &owner, 3.5f, 3.5f,
                            &blocked, 0, 0, 0, 0, 0, 1, NULL, 2, NULL) == 6);
    other_master.type = blocker.pool_type = 80;
    task.data.f08 = 3;
    other_master.unit_class = 0;
    view.mode7_can_garrison = NULL;
    assert(ps2_func_2D7F90(&view, &placement, &owner, 3.5f, 3.5f,
                            &blocked, 0, 0, 0, 0, 0, 1, NULL, 0, NULL) == -1);
    selected = -1;
    assert(ps2_func_2D7F90(&view, &placement, &owner, 3.5f, 3.5f,
                            &blocked, 0, 0, 0, 0, 0, 1, NULL, 0, NULL) == 6);
    view.game_mode = 0;
    assert(ps2_func_2D7F90(&view, &placement, &owner, 3.5f, 3.5f,
                            &blocked, 0, 0, 0, 0, 0, 1, NULL, 0, NULL) == 6);
    assert(ps2_func_2D7F90(&view, &placement, &owner, 3.5f, 3.5f,
                            &blocked, 0, 0, 0, 0, 0, 1, &blocker, 0, NULL) == 0);
    /* 2D7F90: a dock nobody has started lets the ships through, whichever its age. */
    view.game_mode = 0;
    other_master.type = blocker.pool_type = 80;
    other_master.unit_class = 3;
    other_master.id = 51;
    blocker.hitpoints = 100.0f;
    blocker.flags |= 0x800;
    for(int rule = 0; rule < 2; ++rule) {
        view.open_docks = (uint8_t)rule;
        assert(ps2_func_2D7F90(&view, &placement, &owner, 3.5f, 3.5f,
                                &blocked, 0, 0, 0, 0, 1, 1, NULL, 0, NULL) == (rule ? 0 : 6));
    }
    other_master.unit_class = 51; /* a trebuchet does not */
    assert(ps2_func_2D7F90(&view, &placement, &owner, 3.5f, 3.5f,
                            &blocked, 0, 0, 0, 0, 1, 1, NULL, 0, NULL) == 6);
    master.size_x = master.size_y = 0.0f;
    assert(ps2_func_1C7860(&view, &placement, &owner, 9.0f, 3.5f,
                            NULL, 0, 0, 0, 0, 0, 1, NULL, 0, NULL) == 7);
    assert(ps2_func_2D7F90(&view, &placement, &owner, 9.0f, 3.5f,
                            NULL, 0, 0, 0, 0, 0, 1, NULL, 0, NULL) == 0);
    free(world);
}

int main(void) {
    check_paint_notifications();
    check_population_notification();
    check_building_fog_and_extents();
    check_real_population_creation_and_removal();
    check_type70_placement();
    puts("original terrain paint/population/fog/overlay composition: PASS");
    return 0;
}
#endif
