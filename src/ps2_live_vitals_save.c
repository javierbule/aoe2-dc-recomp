#include "ps2_live_vitals_save.h"

#include "ps2_campaign_progress.h"
#include "ps2_live_object_manifest.h"
#include "ps2_live_world.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { HEADER_SIZE = 16, MANIFEST_HEADER = 32, MANIFEST_RECORD = 32,
       CRC_SIZE = 4, VERSION = 2 };

_Static_assert(sizeof(float) == 4, "vitals save requires binary32 floats");

static void put_u32(uint8_t *p, uint32_t n) {
    p[0] = (uint8_t)n;
    p[1] = (uint8_t)(n >> 8);
    p[2] = (uint8_t)(n >> 16);
    p[3] = (uint8_t)(n >> 24);
}

static uint32_t get_u32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static float get_float(const uint8_t *p) {
    uint32_t bits = get_u32(p);
    float value;
    memcpy(&value, &bits, sizeof value);
    return value;
}

static uint32_t float_bits(float value) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof bits);
    return bits;
}

int ps2_live_vitals_save(const ps2_live_world_t *world,
                         uint8_t **data, size_t *size) {
    uint8_t *manifest = NULL, *out = NULL;
    size_t manifest_size, bytes, slots;
    if(data == NULL || size == NULL ||
       ps2_live_object_manifest_save(world, &manifest, &manifest_size) < 0)
        goto failed;
    slots = (manifest_size - MANIFEST_HEADER - CRC_SIZE) / MANIFEST_RECORD;
    bytes = HEADER_SIZE + manifest_size + slots * 4 + CRC_SIZE;
    out = malloc(bytes);
    if(out == NULL)
        goto failed;
    memcpy(out, "A2HP", 4);
    put_u32(out + 4, VERSION);
    put_u32(out + 8, (uint32_t)manifest_size);
    put_u32(out + 12, (uint32_t)slots);
    memcpy(out + HEADER_SIZE, manifest, manifest_size);
    for(size_t i = 0; i < slots; ++i) {
        const ps2_object_t *obj = world->registry.objects[i];
        if(obj != NULL && !isfinite(obj->construction))
            goto failed;
        put_u32(out + HEADER_SIZE + manifest_size + i * 4,
                obj != NULL ? float_bits(obj->construction) : 0u);
    }
    put_u32(out + bytes - CRC_SIZE, ps2_save_crc32(out, bytes - CRC_SIZE));
    free(manifest);
    *data = out;
    *size = bytes;
    return 0;
failed:
    free(out);
    free(manifest);
    fprintf(stderr, "ps2 live vitals: cannot serialize object health and construction\n");
    return -1;
}

int ps2_live_vitals_restore(ps2_live_world_t *world,
                            const uint8_t *data, size_t size) {
    uint8_t *identity;
    const uint8_t *manifest, *progress;
    size_t count, manifest_size, bytes;
    if(world == NULL || data == NULL ||
       size < HEADER_SIZE + MANIFEST_HEADER + 2 * CRC_SIZE ||
       memcmp(data, "A2HP", 4) != 0 || get_u32(data + 4) != VERSION)
        goto failed;
    count = get_u32(data + 12);
    if(count > PS2_OBJECT_REGISTRY_CAPACITY)
        goto failed;
    manifest_size = MANIFEST_HEADER + count * MANIFEST_RECORD + CRC_SIZE;
    bytes = HEADER_SIZE + manifest_size + count * 4 + CRC_SIZE;
    if(size != bytes || get_u32(data + 8) != manifest_size ||
       get_u32(data + size - CRC_SIZE) != ps2_save_crc32(data, size - CRC_SIZE))
        goto failed;
    manifest = data + HEADER_SIZE;
    progress = manifest + manifest_size;
    identity = malloc(manifest_size);
    if(identity == NULL)
        goto failed;
    memcpy(identity, manifest, manifest_size);
    for(size_t i = 0; i < count; ++i) {
        const ps2_object_t *obj = world->registry.objects[i];
        const uint8_t *rec = manifest + MANIFEST_HEADER + i * MANIFEST_RECORD;
        uint8_t *identity_rec = identity + MANIFEST_HEADER + i * MANIFEST_RECORD;
        float hp = get_float(rec + 24);
        float construction = get_float(progress + i * 4);
        if(obj == NULL) {
            if(rec[0] != 0 || get_u32(progress + i * 4) != 0)
                goto identity_failed;
            continue;
        }
        if(obj->master == NULL ||
           !isfinite(hp) || !isfinite(construction) ||
           !isfinite(obj->hitpoints) || !isfinite(obj->construction) ||
           (float_bits(hp) != float_bits(obj->hitpoints) &&
            ((obj->state < 3 && hp < 1.0f) ||
             obj->master->damage_count != 0)) ||
           (float_bits(construction) != float_bits(obj->construction) &&
            (obj->pool_type != 0x50 || obj->state != 0 ||
             construction < 0.0f || obj->master->build_time <= 0 ||
             construction >= (float)obj->master->build_time)))
            goto identity_failed;
        put_u32(identity_rec + 24, float_bits(obj->hitpoints));
    }
    put_u32(identity + manifest_size - CRC_SIZE,
            ps2_save_crc32(identity, manifest_size - CRC_SIZE));
    if(ps2_live_object_manifest_verify(world, identity, manifest_size) < 0)
        goto identity_failed;
    free(identity);
    for(size_t i = 0; i < count; ++i) {
        ps2_object_t *obj = world->registry.objects[i];
        if(obj != NULL) {
            obj->hitpoints = get_float(manifest + MANIFEST_HEADER +
                                       i * MANIFEST_RECORD + 24);
            obj->construction = get_float(progress + i * 4);
        }
    }
    return 0;
identity_failed:
    free(identity);
failed:
    fprintf(stderr, "ps2 live vitals: invalid or incompatible object vitality save\n");
    return -1;
}
