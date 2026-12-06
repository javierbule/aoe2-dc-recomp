#include "ps2_live_visibility_save.h"

#include "ps2_campaign_progress.h"
#include "ps2_live_object_manifest.h"
#include "ps2_live_world.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { HEADER_SIZE = 32, PLAYER_SIZE = 88, CRC_SIZE = 4, VERSION = 1 };

typedef struct {
    ps2_explored_tile_t *tiles;
    int32_t count, added, f0C, capacity;
} pending_queue_t;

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

static int coherent_fog(const uint8_t *counts, const void *plane, size_t area,
                        uint32_t visible, uint32_t explored, int encoded,
                        uint32_t explored_total) {
    size_t seen = 0;
    for(size_t i = 0; i < area; ++i) {
        uint32_t bits = encoded ? get_u32((const uint8_t *)plane + i * 4) :
                                  ((const uint32_t *)plane)[i];
        int is_visible = (bits & visible) != 0;
        int is_explored = (bits & explored) != 0;
        if(counts[i] == 0xff) {
            if(is_visible || is_explored)
                return 0;
        } else {
            ++seen;
            if(!is_explored || (counts[i] != 0) != is_visible)
                return 0;
        }
    }
    return seen == explored_total;
}

static ps2_exploration_queue_t *queue_at(ps2_live_world_t *w, size_t player, int q) {
    return q == 0 ? &w->players[player].explored_tiles :
                    &w->players[player].allied_explored_tiles;
}

static int valid_world(const ps2_live_world_t *w, size_t *area, size_t *players) {
    if(w == NULL || w->session == NULL || w->session->world == NULL ||
       w->session->campaign_resource < 0 || w->session->scenario_index < 0 ||
       w->map_copy.tiles == NULL || w->map_copy.width <= 0 ||
       w->map_copy.height <= 0 || w->map_copy.width > 200 ||
       w->map_copy.height > 200 ||
       w->map_copy.width != w->session->world->map.width ||
       w->map_copy.height != w->session->world->map.height ||
       w->registry.player_count == 0 ||
       w->registry.player_count > PS2_SCN_MAX_PLAYERS ||
       w->registry.player_count != (size_t)w->session->world->player_count ||
       w->visibility_tiles == NULL ||
       w->registry.visibility_tiles != w->visibility_tiles ||
       w->registry.visibility_disabled != 0)
        return 0;
    *area = (size_t)w->map_copy.width * (size_t)w->map_copy.height;
    *players = w->registry.player_count;
    if(w->visibility_tile_count != *area)
        return 0;
    for(size_t p = 0; p < *players; ++p) {
        const ps2_visibility_t *v = w->visibility[p];
        const ps2_object_player_t *pl = &w->players[p];
        if(v == NULL || v->owner != pl || v->map != &w->map_copy ||
           v->registry != &w->registry || v->counts != v->buffer ||
           v->area != (int32_t)*area || v->explored < 0 ||
           v->explored > v->area || v->width != w->map_copy.width ||
           v->height != w->map_copy.height || pl->visibility != v ||
           v->visible_bit != (UINT32_C(1) << p) ||
           v->explored_bit != (UINT32_C(1) << (p + 16)) ||
           pl->number != (int32_t)p || pl->ai_exploration != NULL ||
           pl->diplomacy != w->diplomacy[p] ||
           pl->diplomacy_count != PS2_SCN_MAX_PLAYERS)
            return 0;
        for(int q = 0; q < 2; ++q) {
            const ps2_exploration_queue_t *queue =
                q == 0 ? &pl->explored_tiles : &pl->allied_explored_tiles;
            if(queue->tiles == NULL || queue->capacity < 1 ||
               queue->count < 0 || queue->count > queue->capacity ||
               (size_t)queue->count > *area)
                return 0;
        }
    }
    return 1;
}

static void release_pending(pending_queue_t pending[PS2_SCN_MAX_PLAYERS][2],
                            size_t players) {
    for(size_t p = 0; p < players; ++p)
        for(int q = 0; q < 2; ++q)
            free(pending[p][q].tiles);
}

int ps2_live_visibility_save(const ps2_live_world_t *w,
                             uint8_t **data, size_t *size) {
    uint8_t *manifest = NULL, *out, *cursor;
    size_t manifest_size, area, players, bytes;
    if(data == NULL || size == NULL || !valid_world(w, &area, &players))
        goto failed;
    if(ps2_live_object_manifest_save(w, &manifest, &manifest_size) < 0)
        goto failed;
    for(size_t p = 0; p < players; ++p)
        if(!coherent_fog(w->visibility[p]->buffer, w->visibility_tiles, area,
                         w->visibility[p]->visible_bit, w->visibility[p]->explored_bit,
                         0, (uint32_t)w->visibility[p]->explored))
            goto failed;
    bytes = HEADER_SIZE + manifest_size + area * 4 + CRC_SIZE;
    for(size_t p = 0; p < players; ++p) {
        bytes += PLAYER_SIZE + area;
        for(int q = 0; q < 2; ++q) {
            const ps2_exploration_queue_t *queue =
                q == 0 ? &w->players[p].explored_tiles :
                         &w->players[p].allied_explored_tiles;
            bytes += (size_t)queue->count * 8;
        }
    }
    out = malloc(bytes);
    if(out == NULL)
        goto failed;
    memset(out, 0, bytes);
    memcpy(out, "A2VS", 4);
    put_u32(out + 4, VERSION);
    put_u32(out + 8, (uint32_t)w->session->campaign_resource);
    put_u32(out + 12, (uint32_t)w->session->scenario_index);
    put_u32(out + 16, (uint32_t)w->map_copy.width);
    put_u32(out + 20, (uint32_t)w->map_copy.height);
    put_u32(out + 24, (uint32_t)players);
    put_u32(out + 28, (uint32_t)manifest_size);
    cursor = out + HEADER_SIZE;
    memcpy(cursor, manifest, manifest_size);
    cursor += manifest_size;
    for(size_t i = 0; i < area; ++i, cursor += 4)
        put_u32(cursor, w->visibility_tiles[i]);
    for(size_t p = 0; p < players; ++p) {
        const ps2_visibility_t *v = w->visibility[p];
        const ps2_object_player_t *pl = &w->players[p];
        uint8_t *meta = cursor;
        put_u32(meta, (uint32_t)v->explored);
        put_u32(meta + 4, pl->fog_explored_mask);
        put_u32(meta + 8, pl->fog_visible_mask);
        memcpy(meta + 36, w->diplomacy[p], PS2_SCN_MAX_PLAYERS);
        for(int j = 0; j < PS2_SCN_MAX_PLAYERS; ++j)
            put_u32(meta + 48 + j * 4, (uint32_t)pl->relations[j]);
        for(int q = 0; q < 2; ++q) {
            const ps2_exploration_queue_t *queue =
                q == 0 ? &pl->explored_tiles : &pl->allied_explored_tiles;
            put_u32(meta + 12 + q * 12, (uint32_t)queue->count);
            put_u32(meta + 16 + q * 12, (uint32_t)queue->added);
            put_u32(meta + 20 + q * 12, (uint32_t)queue->f0C);
        }
        cursor += PLAYER_SIZE;
        memcpy(cursor, v->buffer, area);
        cursor += area;
        for(int q = 0; q < 2; ++q) {
            const ps2_exploration_queue_t *queue =
                q == 0 ? &pl->explored_tiles : &pl->allied_explored_tiles;
            for(int32_t i = 0; i < queue->count; ++i, cursor += 8) {
                put_u32(cursor, (uint32_t)queue->tiles[i].x);
                put_u32(cursor + 4, (uint32_t)queue->tiles[i].y);
            }
        }
    }
    put_u32(cursor, ps2_save_crc32(out, bytes - CRC_SIZE));
    free(manifest);
    *data = out;
    *size = bytes;
    return 0;
failed:
    free(manifest);
    fprintf(stderr, "ps2 live visibility: cannot serialize fog and exploration\n");
    return -1;
}

int ps2_live_visibility_restore(ps2_live_world_t *w,
                                const uint8_t *data, size_t size) {
    pending_queue_t pending[PS2_SCN_MAX_PLAYERS][2] = {{{0}}};
    const uint8_t *cursor, *end, *meta[PS2_SCN_MAX_PLAYERS];
    const uint8_t *counts[PS2_SCN_MAX_PLAYERS];
    size_t area, players, manifest_size;
    if(data == NULL || !valid_world(w, &area, &players) ||
       size < HEADER_SIZE + CRC_SIZE ||
       memcmp(data, "A2VS", 4) != 0 || get_u32(data + 4) != VERSION ||
       get_u32(data + 8) != (uint32_t)w->session->campaign_resource ||
       get_u32(data + 12) != (uint32_t)w->session->scenario_index ||
       get_u32(data + 16) != (uint32_t)w->map_copy.width ||
       get_u32(data + 20) != (uint32_t)w->map_copy.height ||
       get_u32(data + 24) != players ||
       get_u32(data + size - CRC_SIZE) != ps2_save_crc32(data, size - CRC_SIZE))
        goto failed;
    manifest_size = get_u32(data + 28);
    end = data + size - CRC_SIZE;
    cursor = data + HEADER_SIZE;
    if(manifest_size > (size_t)(end - cursor) ||
       ps2_live_object_manifest_verify(w, cursor, manifest_size) < 0)
        goto failed;
    cursor += manifest_size;
    if(area > (size_t)(end - cursor) / 4)
        goto failed;
    const uint8_t *plane = cursor;
    cursor += area * 4;
    for(size_t p = 0; p < players; ++p) {
        uint32_t mask = (UINT32_C(1) << players) - 1u;
        if((size_t)(end - cursor) < PLAYER_SIZE + area)
            goto failed;
        meta[p] = cursor;
        counts[p] = cursor + PLAYER_SIZE;
        if(get_u32(meta[p]) > area ||
           (get_u32(meta[p] + 4) & ~(mask << 16)) != 0 ||
           (get_u32(meta[p] + 8) & ~mask) != 0 ||
           memcmp(meta[p] + 36, w->diplomacy[p], PS2_SCN_MAX_PLAYERS) != 0)
            goto failed;
        for(int j = 0; j < PS2_SCN_MAX_PLAYERS; ++j)
            if(get_u32(meta[p] + 48 + j * 4) !=
               (uint32_t)w->players[p].relations[j])
                goto failed;
        if(!coherent_fog(counts[p], plane, area,
                         w->visibility[p]->visible_bit,
                         w->visibility[p]->explored_bit, 1, get_u32(meta[p])))
            goto failed;
        cursor += PLAYER_SIZE + area;
        for(int q = 0; q < 2; ++q) {
            pending_queue_t *item = &pending[p][q];
            uint32_t count = get_u32(meta[p] + 12 + q * 12);
            if(count > area || (size_t)count > (size_t)(end - cursor) / 8)
                goto failed;
            item->count = (int32_t)count;
            item->added = (int32_t)get_u32(meta[p] + 16 + q * 12);
            item->f0C = (int32_t)get_u32(meta[p] + 20 + q * 12);
            item->capacity = item->count > 8 ? item->count : 8;
            item->tiles = calloc((size_t)item->capacity, sizeof(*item->tiles));
            if(item->tiles == NULL)
                goto failed;
            for(int32_t i = 0; i < item->count; ++i, cursor += 8) {
                item->tiles[i].x = (int32_t)get_u32(cursor);
                item->tiles[i].y = (int32_t)get_u32(cursor + 4);
            }
        }
    }
    if(cursor != end)
        goto failed;
    for(size_t i = 0; i < area; ++i)
        w->visibility_tiles[i] = get_u32(plane + i * 4);
    for(size_t p = 0; p < players; ++p) {
        ps2_visibility_t *v = w->visibility[p];
        v->explored = (int32_t)get_u32(meta[p]);
        w->players[p].fog_explored_mask = get_u32(meta[p] + 4);
        w->players[p].fog_visible_mask = get_u32(meta[p] + 8);
        memcpy(v->buffer, counts[p], area);
        for(int q = 0; q < 2; ++q) {
            ps2_exploration_queue_t *queue = queue_at(w, p, q);
            pending_queue_t *item = &pending[p][q];
            free(queue->tiles);
            queue->tiles = item->tiles;
            queue->capacity = item->capacity;
            queue->count = item->count;
            queue->added = item->added;
            queue->f0C = item->f0C;
            item->tiles = NULL;
        }
    }
    return 0;
failed:
    release_pending(pending, PS2_SCN_MAX_PLAYERS);
    fprintf(stderr, "ps2 live visibility: invalid or incompatible fog save\n");
    return -1;
}

int ps2_live_visibility_save_compact(const ps2_live_world_t *world,
                                     uint8_t **data, size_t *size) {
    uint8_t *raw = NULL, *packed = NULL;
    size_t raw_size, bound, pos = 16, i = 0;
    if(data == NULL || size == NULL ||
       ps2_live_visibility_save(world, &raw, &raw_size) < 0)
        goto failed;
    bound = 16 + raw_size + (raw_size + 127) / 128 + CRC_SIZE;
    packed = malloc(bound);
    if(packed == NULL)
        goto failed;
    memcpy(packed, "A2VZ", 4);
    put_u32(packed + 4, 1);
    put_u32(packed + 8, (uint32_t)raw_size);
    while(i < raw_size) {
        size_t run = 1;
        while(i + run < raw_size && run < 130 && raw[i + run] == raw[i])
            ++run;
        if(run >= 3) {
            packed[pos++] = (uint8_t)(0x80u | (run - 3));
            packed[pos++] = raw[i];
            i += run;
        } else {
            size_t start = i;
            i += run;
            while(i < raw_size && i - start < 128) {
                run = 1;
                while(i + run < raw_size && run < 3 && raw[i + run] == raw[i])
                    ++run;
                if(run >= 3)
                    break;
                i += run < 128 - (i - start) ? run : 128 - (i - start);
            }
            packed[pos++] = (uint8_t)(i - start - 1);
            memcpy(packed + pos, raw + start, i - start);
            pos += i - start;
        }
    }
    put_u32(packed + 12, (uint32_t)(pos - 16));
    put_u32(packed + pos, ps2_save_crc32(packed, pos));
    free(raw);
    *data = packed;
    *size = pos + CRC_SIZE;
    return 0;
failed:
    free(raw);
    free(packed);
    fprintf(stderr, "ps2 live visibility: cannot compress fog save\n");
    return -1;
}

int ps2_live_visibility_restore_compact(ps2_live_world_t *world,
                                        const uint8_t *data, size_t size) {
    uint8_t *raw;
    size_t area, players, raw_size, input = 16, output = 0, limit;
    int result;
    if(data == NULL || !valid_world(world, &area, &players) ||
       size < 16 + CRC_SIZE || memcmp(data, "A2VZ", 4) != 0 ||
       get_u32(data + 4) != 1 ||
       get_u32(data + 12) != size - 16 - CRC_SIZE ||
       get_u32(data + size - CRC_SIZE) != ps2_save_crc32(data, size - CRC_SIZE))
        goto failed;
    raw_size = get_u32(data + 8);
    limit = 32 + (32 + PS2_OBJECT_REGISTRY_CAPACITY * 32 + CRC_SIZE) +
            area * 4 + players * (PLAYER_SIZE + area + 16 * area) + CRC_SIZE;
    if(raw_size < 32 + CRC_SIZE || raw_size > limit)
        goto failed;
    raw = malloc(raw_size);
    if(raw == NULL)
        goto failed;
    while(input < size - CRC_SIZE) {
        uint8_t tag = data[input++];
        size_t length = (tag & 0x80u) ? (size_t)(tag & 0x7fu) + 3u :
                                      (size_t)tag + 1u;
        if(length > raw_size - output ||
           (tag & 0x80u ? input >= size - CRC_SIZE :
                          length > size - CRC_SIZE - input)) {
            free(raw);
            goto failed;
        }
        if(tag & 0x80u)
            memset(raw + output, data[input++], length);
        else {
            memcpy(raw + output, data + input, length);
            input += length;
        }
        output += length;
    }
    if(output != raw_size) {
        free(raw);
        goto failed;
    }
    result = ps2_live_visibility_restore(world, raw, raw_size);
    free(raw);
    return result;
failed:
    fprintf(stderr, "ps2 live visibility: invalid or unallocatable compressed fog save\n");
    return -1;
}
