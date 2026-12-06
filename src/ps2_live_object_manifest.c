#include "ps2_live_object_manifest.h"

#include "ps2_campaign_progress.h"
#include "ps2_live_world.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { HEADER_SIZE = 32, RECORD_SIZE = 32, CRC_SIZE = 4, VERSION = 2 };

_Static_assert(sizeof(float) == 4, "object manifest requires binary32 floats");

static void put_u32(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

static uint32_t get_u32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put_float(uint8_t *p, float value) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof bits);
    put_u32(p, bits);
}

static int world_valid(const ps2_live_world_t *w) {
    return w != NULL && w->session != NULL && w->session->world != NULL &&
           w->session->campaign_resource >= 0 && w->session->scenario_index >= 0 &&
           w->map_copy.tiles != NULL && w->map_copy.width > 0 &&
           w->map_copy.height > 0 && w->map_copy.width <= 200 &&
           w->map_copy.height <= 200 &&
           w->map_copy.width == w->session->world->map.width &&
           w->map_copy.height == w->session->world->map.height &&
           w->registry.player_count > 0 &&
           w->registry.player_count <= PS2_SCN_MAX_PLAYERS &&
           w->registry.player_count == (size_t)w->session->world->player_count &&
           w->registry.count >= 0 &&
           w->registry.capacity > 0 &&
           w->registry.capacity <= PS2_OBJECT_REGISTRY_CAPACITY &&
           w->registry.count <= w->registry.capacity;
}

static size_t occupied_slots(const ps2_live_world_t *w) {
    size_t slots = (size_t)w->registry.capacity;
    while(slots > 0 && w->registry.objects[slots - 1] == NULL)
        --slots;
    return slots;
}

static int write_manifest(const ps2_live_world_t *w, uint8_t *out, size_t slots) {
    size_t bytes = HEADER_SIZE + slots * RECORD_SIZE + CRC_SIZE;
    memset(out, 0, bytes);
    memcpy(out, "A2OM", 4);
    put_u32(out + 4, VERSION);
    put_u32(out + 8, (uint32_t)w->session->campaign_resource);
    put_u32(out + 12, (uint32_t)w->session->scenario_index);
    put_u32(out + 16, (uint32_t)w->map_copy.width);
    put_u32(out + 20, (uint32_t)w->map_copy.height);
    put_u32(out + 24, (uint32_t)w->registry.player_count);
    put_u32(out + 28, (uint32_t)slots);
    for(size_t i = 0; i < slots; ++i) {
        const ps2_object_t *obj = w->registry.objects[i];
        uint8_t *rec = out + HEADER_SIZE + i * RECORD_SIZE;
        if(obj == NULL)
            continue;
        if(obj->id != (int32_t)i ||
           obj->owner == NULL || obj->master == NULL ||
           obj->owner->number < 0 ||
           (size_t)obj->owner->number >= w->registry.player_count ||
           obj->owner != &w->players[obj->owner->number] ||
           !isfinite(obj->x) || !isfinite(obj->y) || !isfinite(obj->z) ||
           !isfinite(obj->hitpoints) || !isfinite(obj->f7C))
            return -1;
        rec[0] = 1;
        rec[1] = (uint8_t)obj->owner->number;
        rec[2] = obj->pool_type;
        rec[3] = obj->state;
        rec[4] = (uint8_t)obj->id;
        rec[5] = (uint8_t)((uint16_t)obj->id >> 8);
        rec[6] = (uint8_t)obj->master->id;
        rec[7] = (uint8_t)((uint16_t)obj->master->id >> 8);
        rec[8] = (uint8_t)obj->flags;
        rec[9] = (uint8_t)(obj->flags >> 8);
        rec[10] = obj->heading;
        put_float(rec + 12, obj->x);
        put_float(rec + 16, obj->y);
        put_float(rec + 20, obj->z);
        put_float(rec + 24, obj->hitpoints);
        put_float(rec + 28, obj->f7C);
    }
    put_u32(out + bytes - CRC_SIZE, ps2_save_crc32(out, bytes - CRC_SIZE));
    return 0;
}

int ps2_live_object_manifest_save(const ps2_live_world_t *world,
                                  uint8_t **data, size_t *size) {
    uint8_t *out;
    size_t bytes;
    if(data == NULL || size == NULL || !world_valid(world))
        goto failed;
    size_t slots = occupied_slots(world);
    bytes = HEADER_SIZE + slots * RECORD_SIZE + CRC_SIZE;
    out = malloc(bytes);
    if(out == NULL)
        goto failed;
    if(write_manifest(world, out, slots) < 0) {
        free(out);
        goto failed;
    }
    *data = out;
    *size = bytes;
    return 0;
failed:
    fprintf(stderr, "ps2 live objects: cannot record object manifest\n");
    return -1;
}

int ps2_live_object_manifest_verify(const ps2_live_world_t *world,
                                    const uint8_t *data, size_t size) {
    uint8_t *current;
    int matches;
    if(!world_valid(world) || data == NULL ||
       size != HEADER_SIZE + occupied_slots(world) * RECORD_SIZE + CRC_SIZE ||
       memcmp(data, "A2OM", 4) != 0 || get_u32(data + 4) != VERSION ||
       get_u32(data + 8) != (uint32_t)world->session->campaign_resource ||
       get_u32(data + 12) != (uint32_t)world->session->scenario_index ||
       get_u32(data + 16) != (uint32_t)world->map_copy.width ||
       get_u32(data + 20) != (uint32_t)world->map_copy.height ||
       get_u32(data + 24) != world->registry.player_count ||
       get_u32(data + 28) != (uint32_t)occupied_slots(world) ||
       get_u32(data + size - CRC_SIZE) != ps2_save_crc32(data, size - CRC_SIZE))
        goto failed;
    current = malloc(size);
    if(current == NULL)
        goto failed;
    matches = write_manifest(world, current, occupied_slots(world)) == 0 &&
              memcmp(data, current, size) == 0;
    free(current);
    if(matches)
        return 0;
failed:
    fprintf(stderr, "ps2 live objects: invalid or incompatible object manifest\n");
    return -1;
}
