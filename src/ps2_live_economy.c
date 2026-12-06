#include "ps2_live_economy.h"

#include "ps2_campaign_progress.h"
#include "ps2_live_world.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    ECONOMY_HEADER_SIZE = 24,
    ECONOMY_PLAYER_SIZE = PS2_LIVE_PLAYER_RESOURCE_COUNT * 4,
    ECONOMY_CRC_SIZE = 4,
    ECONOMY_VERSION = 1
};

_Static_assert(sizeof(float) == 4, "economy saves require binary32 floats");

static void put_u32(uint8_t *out, uint32_t n) {
    out[0] = (uint8_t)n;
    out[1] = (uint8_t)(n >> 8);
    out[2] = (uint8_t)(n >> 16);
    out[3] = (uint8_t)(n >> 24);
}

static uint32_t get_u32(const uint8_t *in) {
    return (uint32_t)in[0] | (uint32_t)in[1] << 8 |
           (uint32_t)in[2] << 16 | (uint32_t)in[3] << 24;
}

static int valid_world(const ps2_live_world_t *w, size_t *players) {
    if(w == NULL || w->session == NULL || w->session->world == NULL ||
       w->session->campaign_resource < 0 || w->session->scenario_index < 0 ||
       w->map_copy.width <= 0 || w->map_copy.height <= 0 ||
       w->map_copy.width > 200 || w->map_copy.height > 200 ||
       w->registry.player_count == 0 ||
       w->registry.player_count > PS2_SCN_MAX_PLAYERS ||
       w->registry.player_count != (size_t)w->session->world->player_count)
        return 0;
    *players = w->registry.player_count;
    for(size_t p = 0; p < *players; ++p)
        if(w->players[p].resources == NULL ||
           w->players[p].resource_count != PS2_LIVE_PLAYER_RESOURCE_COUNT)
            return 0;
    return 1;
}

int ps2_live_economy_save(const ps2_live_world_t *world,
                          uint8_t **data, size_t *size) {
    uint8_t *out;
    size_t count, bytes;
    if(data == NULL || size == NULL || !valid_world(world, &count))
        goto failed;
    bytes = ECONOMY_HEADER_SIZE + count * ECONOMY_PLAYER_SIZE + ECONOMY_CRC_SIZE;
    out = malloc(bytes);
    if(out == NULL)
        goto failed;
    memcpy(out, "A2ER", 4);
    put_u32(out + 4, ECONOMY_VERSION);
    put_u32(out + 8, (uint32_t)count);
    put_u32(out + 12, (uint32_t)world->session->campaign_resource);
    put_u32(out + 16, (uint32_t)world->session->scenario_index);
    put_u32(out + 20, (uint32_t)world->map_copy.width |
                         (uint32_t)world->map_copy.height << 16);
    for(size_t p = 0; p < count; ++p)
        for(size_t i = 0; i < PS2_LIVE_PLAYER_RESOURCE_COUNT; ++i) {
            uint32_t raw;
            float value = world->players[p].resources[i];
            if(!isfinite(value)) {
                free(out);
                goto failed;
            }
            memcpy(&raw, &value, sizeof raw);
            put_u32(out + ECONOMY_HEADER_SIZE + p * ECONOMY_PLAYER_SIZE + 4 * i, raw);
        }
    put_u32(out + bytes - ECONOMY_CRC_SIZE,
            ps2_save_crc32(out, bytes - ECONOMY_CRC_SIZE));
    *data = out;
    *size = bytes;
    return 0;
failed:
    fprintf(stderr, "ps2 live economy: cannot serialize player resources\n");
    return -1;
}

int ps2_live_economy_restore(ps2_live_world_t *world,
                             const uint8_t *data, size_t size) {
    float *resources;
    size_t count, bytes;
    if(data == NULL || !valid_world(world, &count))
        goto failed;
    bytes = ECONOMY_HEADER_SIZE + count * ECONOMY_PLAYER_SIZE + ECONOMY_CRC_SIZE;
    if(size != bytes || memcmp(data, "A2ER", 4) != 0 ||
       get_u32(data + 4) != ECONOMY_VERSION || get_u32(data + 8) != count ||
       get_u32(data + 12) != (uint32_t)world->session->campaign_resource ||
       get_u32(data + 16) != (uint32_t)world->session->scenario_index ||
       get_u32(data + 20) !=
           ((uint32_t)world->map_copy.width | (uint32_t)world->map_copy.height << 16) ||
       get_u32(data + size - ECONOMY_CRC_SIZE) !=
           ps2_save_crc32(data, size - ECONOMY_CRC_SIZE))
        goto failed;
    resources = malloc(count * ECONOMY_PLAYER_SIZE);
    if(resources == NULL)
        goto failed;
    for(size_t p = 0; p < count; ++p)
        for(size_t i = 0; i < PS2_LIVE_PLAYER_RESOURCE_COUNT; ++i) {
            uint32_t raw = get_u32(data + ECONOMY_HEADER_SIZE +
                                   p * ECONOMY_PLAYER_SIZE + 4 * i);
            float value;
            memcpy(&value, &raw, sizeof value);
            if(!isfinite(value)) {
                free(resources);
                goto failed;
            }
            resources[p * PS2_LIVE_PLAYER_RESOURCE_COUNT + i] = value;
        }
    for(size_t p = 0; p < count; ++p)
        memcpy(world->players[p].resources,
               resources + p * PS2_LIVE_PLAYER_RESOURCE_COUNT, ECONOMY_PLAYER_SIZE);
    free(resources);
    return 0;
failed:
    fprintf(stderr, "ps2 live economy: invalid, incompatible or unallocatable resource save\n");
    return -1;
}
