#include "ps2_live_index_save.h"

#include "ps2_campaign_progress.h"
#include "ps2_live_object_manifest.h"
#include "ps2_live_world.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { HEADER_SIZE = 16, CRC_SIZE = 4, RECORD_SIZE = 8, VERSION = 1 };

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

static int valid_index(const ps2_live_world_t *w, size_t *players) {
    if(w == NULL || w->registry.player_count == 0 ||
       w->registry.player_count > PS2_SCN_MAX_PLAYERS ||
       w->registry.capacity <= 0 ||
       w->registry.capacity > PS2_OBJECT_REGISTRY_CAPACITY)
        return 0;
    *players = w->registry.player_count;
    for(size_t p = 0; p < *players; ++p) {
        const ps2_object_index_t *index = &w->player_index[p];
        if(w->players[p].object_index != index ||
           index->records != w->player_index_records[p] ||
           index->counts != w->player_index_counts[p] ||
           index->capacities != w->player_index_capacities[p] ||
           index->capacities == NULL ||
           index->category_count != PS2_LIVE_INDEX_CATEGORIES ||
           index->enabled < 0 || index->enabled > PS2_LIVE_INDEX_CATEGORIES)
            return 0;
        for(size_t c = 0; c < PS2_LIVE_INDEX_CATEGORIES; ++c) {
            int32_t count = index->counts[c];
            size_t capacity = index->capacities[c];
            if(capacity > PS2_LIVE_INDEX_CAPACITY || count < 0 ||
               (size_t)count > capacity ||
               (capacity == 0) != (index->records[c] == NULL))
                return 0;
        }
    }
    return 1;
}

int ps2_live_index_save(const ps2_live_world_t *w,
                        uint8_t **data, size_t *size) {
    uint8_t *manifest = NULL, *out = NULL, *cursor;
    size_t manifest_size, players, bytes;
    if(data == NULL || size == NULL || !valid_index(w, &players) ||
       ps2_live_object_manifest_save(w, &manifest, &manifest_size) < 0)
        goto failed;
    bytes = HEADER_SIZE + manifest_size + CRC_SIZE +
            players * (1 + PS2_LIVE_INDEX_CATEGORIES) * 4;
    for(size_t p = 0; p < players; ++p)
        for(size_t c = 0; c < PS2_LIVE_INDEX_CATEGORIES; ++c) {
            const ps2_object_index_t *index = &w->player_index[p];
            for(int32_t i = 0; i < index->counts[c]; ++i) {
                int32_t id = index->records[c][i].id;
                if(id < 0 || id >= w->registry.capacity)
                    goto failed;
            }
            bytes += (size_t)index->counts[c] * RECORD_SIZE;
        }
    out = malloc(bytes);
    if(out == NULL)
        goto failed;
    memcpy(out, "A2IX", 4);
    put_u32(out + 4, VERSION);
    put_u32(out + 8, (uint32_t)manifest_size);
    put_u32(out + 12, (uint32_t)players);
    cursor = out + HEADER_SIZE;
    memcpy(cursor, manifest, manifest_size);
    cursor += manifest_size;
    for(size_t p = 0; p < players; ++p) {
        const ps2_object_index_t *index = &w->player_index[p];
        put_u32(cursor, (uint32_t)index->enabled);
        cursor += 4;
        for(size_t c = 0; c < PS2_LIVE_INDEX_CATEGORIES; ++c) {
            put_u32(cursor, (uint32_t)index->counts[c]);
            cursor += 4;
            for(int32_t i = 0; i < index->counts[c]; ++i) {
                put_u32(cursor, (uint32_t)index->records[c][i].id);
                put_u32(cursor + 4, index->records[c][i].data);
                cursor += RECORD_SIZE;
            }
        }
    }
    put_u32(cursor, ps2_save_crc32(out, bytes - CRC_SIZE));
    free(manifest);
    *data = out;
    *size = bytes;
    return 0;
failed:
    free(out);
    free(manifest);
    fprintf(stderr, "ps2 live index: cannot serialize explored-object index\n");
    return -1;
}

int ps2_live_index_restore(ps2_live_world_t *w,
                           const uint8_t *data, size_t size) {
    ps2_object_index_record_t *pending[PS2_SCN_MAX_PLAYERS][PS2_LIVE_INDEX_CATEGORIES] = {{0}};
    size_t pending_capacities[PS2_SCN_MAX_PLAYERS][PS2_LIVE_INDEX_CATEGORIES] = {{0}};
    const uint8_t *records[PS2_SCN_MAX_PLAYERS][PS2_LIVE_INDEX_CATEGORIES];
    int32_t counts[PS2_SCN_MAX_PLAYERS][PS2_LIVE_INDEX_CATEGORIES], enabled[PS2_SCN_MAX_PLAYERS];
    const uint8_t *cursor, *end;
    size_t players, manifest_size;
    if(data == NULL || !valid_index(w, &players) ||
       size < HEADER_SIZE + CRC_SIZE ||
       memcmp(data, "A2IX", 4) != 0 || get_u32(data + 4) != VERSION ||
       get_u32(data + 12) != players ||
       get_u32(data + size - CRC_SIZE) != ps2_save_crc32(data, size - CRC_SIZE))
        goto failed;
    manifest_size = get_u32(data + 8);
    end = data + size - CRC_SIZE;
    cursor = data + HEADER_SIZE;
    if(manifest_size > (size_t)(end - cursor) ||
       ps2_live_object_manifest_verify(w, cursor, manifest_size) < 0)
        goto failed;
    cursor += manifest_size;
    for(size_t p = 0; p < players; ++p) {
        if((size_t)(end - cursor) < 4)
            goto failed;
        enabled[p] = (int32_t)get_u32(cursor);
        cursor += 4;
        if(enabled[p] < 0 || enabled[p] > PS2_LIVE_INDEX_CATEGORIES)
            goto failed;
        for(size_t c = 0; c < PS2_LIVE_INDEX_CATEGORIES; ++c) {
            uint32_t count;
            if((size_t)(end - cursor) < 4)
                goto failed;
            count = get_u32(cursor);
            cursor += 4;
            if(count > PS2_LIVE_INDEX_CAPACITY ||
               count > (size_t)(end - cursor) / RECORD_SIZE)
                goto failed;
            counts[p][c] = (int32_t)count;
            records[p][c] = cursor;
            for(size_t i = 0; i < count; ++i) {
                if(get_u32(cursor + i * RECORD_SIZE) >=
                   (uint32_t)w->registry.capacity)
                    goto failed;
            }
            cursor += count * RECORD_SIZE;
        }
    }
    if(cursor != end)
        goto failed;
    for(size_t p = 0; p < players; ++p)
        for(size_t c = 0; c < PS2_LIVE_INDEX_CATEGORIES; ++c)
            if((size_t)counts[p][c] > w->player_index_capacities[p][c]) {
                size_t capacity = w->player_index_capacities[p][c];
                if(capacity == 0)
                    capacity = 16;
                while(capacity < (size_t)counts[p][c]) {
                    if(capacity > PS2_LIVE_INDEX_CAPACITY / 2) {
                        capacity = PS2_LIVE_INDEX_CAPACITY;
                        break;
                    }
                    capacity *= 2;
                }
                pending[p][c] = malloc(capacity * sizeof(**pending[p]));
                if(pending[p][c] == NULL)
                    goto failed;
                pending_capacities[p][c] = capacity;
            }
    for(size_t p = 0; p < players; ++p) {
        w->player_index[p].enabled = enabled[p];
        for(size_t c = 0; c < PS2_LIVE_INDEX_CATEGORIES; ++c) {
            ps2_object_index_record_t *dest = w->player_index_records[p][c];
            if(pending[p][c] != NULL) {
                free(dest);
                dest = pending[p][c];
                w->player_index_records[p][c] = dest;
                w->player_index_capacities[p][c] = pending_capacities[p][c];
                pending[p][c] = NULL;
            }
            for(int32_t i = 0; i < counts[p][c]; ++i) {
                dest[i].id = (int32_t)get_u32(records[p][c] + (size_t)i * RECORD_SIZE);
                dest[i].data = get_u32(records[p][c] + (size_t)i * RECORD_SIZE + 4);
            }
            w->player_index_counts[p][c] = counts[p][c];
        }
    }
    return 0;
failed:
    for(size_t p = 0; p < PS2_SCN_MAX_PLAYERS; ++p)
        for(size_t c = 0; c < PS2_LIVE_INDEX_CATEGORIES; ++c)
            free(pending[p][c]);
    fprintf(stderr, "ps2 live index: invalid or incompatible explored-object index\n");
    return -1;
}
