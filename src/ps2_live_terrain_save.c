#include "ps2_live_terrain_save.h"

#include "ps2_campaign_progress.h"
#include "ps2_live_world.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { TERRAIN_HEADER_SIZE = 24, TERRAIN_CRC_SIZE = 4, TERRAIN_VERSION = 1 };

static void put_u32(uint8_t *out, uint32_t value) {
    out[0] = (uint8_t)value;
    out[1] = (uint8_t)(value >> 8);
    out[2] = (uint8_t)(value >> 16);
    out[3] = (uint8_t)(value >> 24);
}

static uint32_t get_u32(const uint8_t *data) {
    return (uint32_t)data[0] | (uint32_t)data[1] << 8 |
           (uint32_t)data[2] << 16 | (uint32_t)data[3] << 24;
}

static int terrain_world_valid(const ps2_live_world_t *world, size_t *tiles) {
    if(world == NULL || world->session == NULL || world->session->world == NULL ||
       world->session->campaign_resource < 0 || world->session->scenario_index < 0 ||
       world->map_copy.tiles == NULL || world->map_copy.width <= 0 ||
       world->map_copy.height <= 0 || world->map_copy.width > 200 ||
       world->map_copy.height > 200 ||
       world->map_copy.width != world->session->world->map.width ||
       world->map_copy.height != world->session->world->map.height)
        return 0;
    *tiles = (size_t)world->map_copy.width * (size_t)world->map_copy.height;
    return 1;
}

int ps2_live_terrain_save(const ps2_live_world_t *world,
                          uint8_t **data, size_t *size) {
    uint8_t *out;
    size_t tiles, bytes;
    if(data == NULL || size == NULL || !terrain_world_valid(world, &tiles))
        goto failed;
    for(size_t i = 0; i < tiles; ++i)
        if(world->map_copy.tiles[i].terrain >= GENIE_MAX_TERRAINS)
            goto failed;
    bytes = TERRAIN_HEADER_SIZE + tiles + TERRAIN_CRC_SIZE;
    out = malloc(bytes);
    if(out == NULL)
        goto failed;
    memcpy(out, "A2TM", 4);
    put_u32(out + 4, TERRAIN_VERSION);
    put_u32(out + 8, (uint32_t)world->session->campaign_resource);
    put_u32(out + 12, (uint32_t)world->session->scenario_index);
    put_u32(out + 16, (uint32_t)world->map_copy.width);
    put_u32(out + 20, (uint32_t)world->map_copy.height);
    for(size_t i = 0; i < tiles; ++i)
        out[TERRAIN_HEADER_SIZE + i] = world->map_copy.tiles[i].terrain;
    put_u32(out + bytes - TERRAIN_CRC_SIZE,
            ps2_save_crc32(out, bytes - TERRAIN_CRC_SIZE));
    *data = out;
    *size = bytes;
    return 0;
failed:
    fprintf(stderr, "ps2 live terrain: cannot serialize mutable terrain\n");
    return -1;
}

int ps2_live_terrain_restore(ps2_live_world_t *world,
                             const uint8_t *data, size_t size) {
    uint8_t *previous;
    size_t tiles, bytes;
    int32_t x1, y1;
    if(data == NULL || !terrain_world_valid(world, &tiles))
        goto failed;
    bytes = TERRAIN_HEADER_SIZE + tiles + TERRAIN_CRC_SIZE;
    if(size != bytes || memcmp(data, "A2TM", 4) != 0 ||
       get_u32(data + 4) != TERRAIN_VERSION ||
       get_u32(data + 8) != (uint32_t)world->session->campaign_resource ||
       get_u32(data + 12) != (uint32_t)world->session->scenario_index ||
       get_u32(data + 16) != (uint32_t)world->map_copy.width ||
       get_u32(data + 20) != (uint32_t)world->map_copy.height ||
       get_u32(data + size - TERRAIN_CRC_SIZE) !=
           ps2_save_crc32(data, size - TERRAIN_CRC_SIZE) ||
       world->obs_grid.tiles == NULL || world->obs_grid.tile_count < tiles ||
       world->obs_grid.width != world->map_copy.width ||
       world->obs_grid.height != world->map_copy.height ||
       world->path_cache == NULL || world->region_cache.bank == NULL ||
       world->region_cache.map != &world->map_copy ||
       world->region_cache.count < 0 ||
       world->region_cache.count > PS2_REGION_CACHE_SLOTS ||
       (world->region_cache.count > 0 && world->region_cache.items == NULL) ||
       world->registry.count < 0 || world->registry.count > PS2_OBJECT_REGISTRY_CAPACITY)
        goto failed;
    for(size_t i = 0; i < tiles; ++i)
        if(data[TERRAIN_HEADER_SIZE + i] >= GENIE_MAX_TERRAINS)
            goto failed;
    previous = malloc(tiles);
    if(previous == NULL)
        goto failed;
    for(size_t i = 0; i < tiles; ++i) {
        previous[i] = world->map_copy.tiles[i].terrain;
        world->map_copy.tiles[i].terrain = data[TERRAIN_HEADER_SIZE + i];
    }
    ++ps2_navigation_source_version;
    x1 = world->map_copy.width - 1;
    y1 = world->map_copy.height - 1;
    if(ps2_func_1ED9B0(&world->obs_grid, &world->map_copy) < 0 ||
       ps2_path_cache_changed(world->path_cache, 0, 0, x1, y1) < 0) {
        for(size_t i = 0; i < tiles; ++i)
            world->map_copy.tiles[i].terrain = previous[i];
        ++ps2_navigation_source_version;
        free(previous);
        if(ps2_func_1ED9B0(&world->obs_grid, &world->map_copy) < 0 ||
           ps2_path_cache_changed(world->path_cache, 0, 0, x1, y1) < 0)
            fprintf(stderr, "ps2 live terrain: failed to rebuild caches during rollback\n");
        goto failed;
    }
    free(previous);
    if(ps2_func_335960(&world->region_cache) < 0)
        goto failed;
    for(int32_t i = 0; i < world->registry.count; ++i)
        if(world->registry.objects[i] != NULL)
            world->registry.objects[i]->f60 = -1;
    if(ps2_func_1C9E00(&world->map_copy, 0, 0, x1, y1, 0) < 0)
        goto failed;
    return 0;
failed:
    fprintf(stderr, "ps2 live terrain: invalid, incompatible or unallocatable terrain save\n");
    return -1;
}
