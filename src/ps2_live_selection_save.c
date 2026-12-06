#include "ps2_live_selection_save.h"

#include "ps2_campaign_progress.h"
#include "ps2_live_object_manifest.h"
#include "ps2_live_world.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { HEADER_SIZE = 16, STATE_SIZE = 16, CRC_SIZE = 4, VERSION = 1 };

_Static_assert(sizeof(float) == 4, "selection save requires binary32 floats");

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

static int valid_selection(const ps2_live_world_t *w, const uint8_t *ids,
                           size_t count) {
    for(size_t i = 0; i < count; ++i) {
        uint32_t id = get_u32(ids + i * 4);
        if(id >= (uint32_t)w->registry.capacity ||
           w->registry.objects[id] == NULL)
            return 0;
        for(size_t j = 0; j < i; ++j)
            if(get_u32(ids + j * 4) == id)
                return 0;
    }
    return 1;
}

int ps2_live_selection_save(const ps2_live_world_t *w,
                            uint8_t **data, size_t *size) {
    uint8_t *manifest = NULL, *out = NULL, *ids;
    size_t manifest_size, bytes;
    if(data == NULL || size == NULL ||
       ps2_live_object_manifest_save(w, &manifest, &manifest_size) < 0)
        goto failed;
    if(w->active_player < 0 ||
       (size_t)w->active_player >= w->registry.player_count ||
       w->registry.current_player != w->active_player ||
       w->selected_count < 0 || w->selected_count > PS2_LIVE_MAX_SELECTION ||
       w->has_last_order > 1 || !isfinite(w->last_order_x) ||
       !isfinite(w->last_order_y))
        goto failed;
    bytes = HEADER_SIZE + manifest_size + STATE_SIZE +
            (size_t)w->selected_count * 4 + CRC_SIZE;
    out = malloc(bytes);
    if(out == NULL)
        goto failed;
    memcpy(out, "A2SL", 4);
    put_u32(out + 4, VERSION);
    put_u32(out + 8, (uint32_t)manifest_size);
    put_u32(out + 12, (uint32_t)w->selected_count);
    memcpy(out + HEADER_SIZE, manifest, manifest_size);
    uint8_t *state = out + HEADER_SIZE + manifest_size;
    put_u32(state, (uint32_t)w->active_player);
    put_u32(state + 4, w->has_last_order);
    put_float(state + 8, w->last_order_x);
    put_float(state + 12, w->last_order_y);
    ids = state + STATE_SIZE;
    for(int i = 0; i < w->selected_count; ++i)
        put_u32(ids + (size_t)i * 4, (uint32_t)(int32_t)w->selected_ids[i]);
    if(!valid_selection(w, ids, (size_t)w->selected_count))
        goto failed;
    put_u32(out + bytes - CRC_SIZE, ps2_save_crc32(out, bytes - CRC_SIZE));
    free(manifest);
    *data = out;
    *size = bytes;
    return 0;
failed:
    free(out);
    free(manifest);
    fprintf(stderr, "ps2 live selection: cannot serialize HUD selection\n");
    return -1;
}

int ps2_live_selection_restore(ps2_live_world_t *w,
                               const uint8_t *data, size_t size) {
    const uint8_t *state, *ids;
    size_t manifest_size, count, bytes;
    if(w == NULL || data == NULL || size < HEADER_SIZE + CRC_SIZE ||
       memcmp(data, "A2SL", 4) != 0 || get_u32(data + 4) != VERSION ||
       get_u32(data + size - CRC_SIZE) != ps2_save_crc32(data, size - CRC_SIZE))
        goto failed;
    manifest_size = get_u32(data + 8);
    count = get_u32(data + 12);
    if(count > PS2_LIVE_MAX_SELECTION ||
       manifest_size > size - HEADER_SIZE - CRC_SIZE ||
       ps2_live_object_manifest_verify(w, data + HEADER_SIZE, manifest_size) < 0)
        goto failed;
    bytes = HEADER_SIZE + manifest_size + STATE_SIZE + count * 4 + CRC_SIZE;
    if(size != bytes)
        goto failed;
    state = data + HEADER_SIZE + manifest_size;
    ids = state + STATE_SIZE;
    if(get_u32(state) >= w->registry.player_count ||
       get_u32(state + 4) > 1 ||
       !isfinite(get_float(state + 8)) ||
       !isfinite(get_float(state + 12)) ||
       !valid_selection(w, ids, count))
        goto failed;
    w->active_player = (int)get_u32(state);
    w->registry.current_player = (int16_t)w->active_player;
    w->has_last_order = (uint8_t)get_u32(state + 4);
    w->last_order_x = get_float(state + 8);
    w->last_order_y = get_float(state + 12);
    w->selected_count = (int)count;
    memset(w->selected_ids, 0, sizeof w->selected_ids);
    for(size_t i = 0; i < count; ++i)
        w->selected_ids[i] = (int16_t)get_u32(ids + i * 4);
    return 0;
failed:
    fprintf(stderr, "ps2 live selection: invalid or incompatible HUD selection\n");
    return -1;
}
