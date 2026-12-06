#include "ps2_live_rally_save.h"

#include "ps2_campaign_progress.h"
#include "ps2_live_object_manifest.h"
#include "ps2_live_world.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { HEADER_SIZE = 16, RECORD_SIZE = 20, CRC_SIZE = 4, VERSION = 1 };

_Static_assert(sizeof(float) == 4, "rally save requires binary32 floats");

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

static void put_float(uint8_t *p, float value) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof bits);
    put_u32(p, bits);
}

static float get_float(const uint8_t *p) {
    uint32_t bits = get_u32(p);
    float value;
    memcpy(&value, &bits, sizeof value);
    return value;
}

static int valid_settings(float x, float y, int32_t target, int32_t master,
                          int32_t capacity) {
    return isfinite(x) && isfinite(y) &&
           (target == -1 || (target >= 0 && target < capacity)) &&
           master >= -1 && master < PS2_OBJECT_MASTER_LIMIT;
}

int ps2_live_rally_save(const ps2_live_world_t *w,
                        uint8_t **data, size_t *size) {
    uint8_t *manifest = NULL, *out = NULL, *cursor;
    size_t manifest_size, slots, count = 0, bytes;
    if(data == NULL || size == NULL ||
       ps2_live_object_manifest_save(w, &manifest, &manifest_size) < 0)
        goto failed;
    slots = get_u32(manifest + 28);
    for(size_t i = 0; i < slots; ++i) {
        const ps2_object_t *obj = w->registry.objects[i];
        if(obj == NULL || obj->pool_type != 0x50)
            continue;
        if(!valid_settings(obj->f15C, obj->f160, obj->f168, obj->f16A,
                           w->registry.capacity))
            goto failed;
        ++count;
    }
    bytes = HEADER_SIZE + manifest_size + count * RECORD_SIZE + CRC_SIZE;
    out = malloc(bytes);
    if(out == NULL)
        goto failed;
    memcpy(out, "A2RP", 4);
    put_u32(out + 4, VERSION);
    put_u32(out + 8, (uint32_t)manifest_size);
    put_u32(out + 12, (uint32_t)count);
    cursor = out + HEADER_SIZE;
    memcpy(cursor, manifest, manifest_size);
    cursor += manifest_size;
    for(size_t i = 0; i < slots; ++i) {
        const ps2_object_t *obj = w->registry.objects[i];
        if(obj == NULL || obj->pool_type != 0x50)
            continue;
        put_u32(cursor, obj->f15B);
        put_float(cursor + 4, obj->f15C);
        put_float(cursor + 8, obj->f160);
        put_u32(cursor + 12, (uint32_t)(int32_t)obj->f168);
        put_u32(cursor + 16, (uint32_t)(int32_t)obj->f16A);
        cursor += RECORD_SIZE;
    }
    put_u32(cursor, ps2_save_crc32(out, bytes - CRC_SIZE));
    free(manifest);
    *data = out;
    *size = bytes;
    return 0;
failed:
    free(out);
    free(manifest);
    fprintf(stderr, "ps2 live rally: cannot serialize building rally settings\n");
    return -1;
}

int ps2_live_rally_restore(ps2_live_world_t *w,
                           const uint8_t *data, size_t size) {
    const uint8_t *records;
    size_t manifest_size, count = 0, slots;
    if(w == NULL || data == NULL || size < HEADER_SIZE + CRC_SIZE ||
       memcmp(data, "A2RP", 4) != 0 || get_u32(data + 4) != VERSION ||
       get_u32(data + size - CRC_SIZE) != ps2_save_crc32(data, size - CRC_SIZE))
        goto failed;
    manifest_size = get_u32(data + 8);
    if(manifest_size > size - HEADER_SIZE - CRC_SIZE ||
       ps2_live_object_manifest_verify(w, data + HEADER_SIZE, manifest_size) < 0)
        goto failed;
    slots = get_u32(data + HEADER_SIZE + 28);
    for(size_t i = 0; i < slots; ++i)
        if(w->registry.objects[i] != NULL && w->registry.objects[i]->pool_type == 0x50)
            ++count;
    if(get_u32(data + 12) != count ||
       count > (size - HEADER_SIZE - manifest_size - CRC_SIZE) / RECORD_SIZE ||
       size != HEADER_SIZE + manifest_size + count * RECORD_SIZE + CRC_SIZE)
        goto failed;
    records = data + HEADER_SIZE + manifest_size;
    for(size_t i = 0; i < count; ++i) {
        const uint8_t *rec = records + i * RECORD_SIZE;
        if(get_u32(rec) > UINT8_MAX ||
           !valid_settings(get_float(rec + 4), get_float(rec + 8),
                           (int32_t)get_u32(rec + 12),
                           (int32_t)get_u32(rec + 16), w->registry.capacity))
            goto failed;
    }
    for(size_t slot = 0, i = 0; slot < slots; ++slot) {
        ps2_object_t *obj = w->registry.objects[slot];
        if(obj == NULL || obj->pool_type != 0x50)
            continue;
        const uint8_t *rec = records + i++ * RECORD_SIZE;
        obj->f15B = (uint8_t)get_u32(rec);
        obj->f15C = get_float(rec + 4);
        obj->f160 = get_float(rec + 8);
        obj->f168 = (int16_t)(int32_t)get_u32(rec + 12);
        obj->f16A = (int16_t)(int32_t)get_u32(rec + 16);
    }
    return 0;
failed:
    fprintf(stderr, "ps2 live rally: invalid or incompatible building rally save\n");
    return -1;
}
