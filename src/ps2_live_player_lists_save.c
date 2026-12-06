#include "ps2_live_player_lists_save.h"

#include "ps2_campaign_progress.h"
#include "ps2_live_object_manifest.h"
#include "ps2_live_world.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { HEADER_SIZE = 16, LIST_HEADER = 8, CRC_SIZE = 4,
       LIST_COUNT = 3, VERSION = 1 };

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

static const ps2_object_list_t *view_list_at(const ps2_live_world_t *w,
                                             size_t player, size_t kind) {
    const ps2_object_player_t *pl = &w->players[player];
    return kind == 0 ? &pl->objects :
           kind == 1 ? &pl->flag1_objects : &pl->flag4_objects;
}

static ps2_object_list_t *list_at(ps2_live_world_t *w, size_t player, size_t kind) {
    ps2_object_player_t *pl = &w->players[player];
    return kind == 0 ? &pl->objects :
           kind == 1 ? &pl->flag1_objects : &pl->flag4_objects;
}

static ps2_object_t **backing_at(const ps2_live_world_t *w,
                                 size_t player, size_t kind) {
    return kind == 0 ? w->player_object_items[player] :
           kind == 1 ? w->player_flag1_items[player] : w->player_flag4_items[player];
}

static int valid_world(const ps2_live_world_t *w, size_t *players) {
    if(w == NULL || w->registry.player_count == 0 ||
       w->registry.player_count > PS2_SCN_MAX_PLAYERS ||
       w->registry.capacity <= 0 ||
       w->registry.capacity > PS2_OBJECT_REGISTRY_CAPACITY)
        return 0;
    *players = w->registry.player_count;
    for(size_t p = 0; p < *players; ++p) {
        for(size_t kind = 0; kind < LIST_COUNT; ++kind) {
            const ps2_object_list_t *list = view_list_at(w, p, kind);
            if(list->items == NULL || list->items != backing_at(w, p, kind) ||
               list->capacity <= 0 || list->count < 0 ||
               list->count > list->capacity)
                return 0;
        }
    }
    return 1;
}

static int valid_member(const ps2_live_world_t *w, size_t player, size_t kind,
                        uint32_t id) {
    const ps2_object_t *obj;
    if(id >= (uint32_t)w->registry.capacity ||
       (obj = w->registry.objects[id]) == NULL ||
       obj->id != (int32_t)id || obj->owner != &w->players[player])
        return 0;
    return ((obj->flags & 1u) != 0 ? 1u :
            (obj->flags & 4u) != 0 ? 2u : 0u) == kind;
}

static int complete_roster(const ps2_live_world_t *w, const uint8_t *seen) {
    for(int32_t id = 0; id < w->registry.capacity; ++id)
        if((w->registry.objects[id] != NULL) != (seen[id] != 0))
            return 0;
    return 1;
}

int ps2_live_player_lists_save(const ps2_live_world_t *w,
                               uint8_t **data, size_t *size) {
    uint8_t *manifest = NULL, *seen = NULL, *out = NULL, *cursor;
    size_t manifest_size, players, bytes;
    if(data == NULL || size == NULL || !valid_world(w, &players) ||
       ps2_live_object_manifest_save(w, &manifest, &manifest_size) < 0)
        goto failed;
    seen = calloc((size_t)w->registry.capacity, 1);
    if(seen == NULL)
        goto failed;
    bytes = HEADER_SIZE + manifest_size + CRC_SIZE +
            players * LIST_COUNT * LIST_HEADER;
    for(size_t p = 0; p < players; ++p)
        for(size_t kind = 0; kind < LIST_COUNT; ++kind) {
            const ps2_object_list_t *list = view_list_at(w, p, kind);
            for(int16_t i = 0; i < list->count; ++i) {
                const ps2_object_t *obj = list->items[i];
                if(obj == NULL ||
                   !valid_member(w, p, kind, (uint32_t)obj->id) ||
                   w->registry.objects[obj->id] != obj ||
                   obj->player_index != i || seen[obj->id] != 0)
                    goto failed;
                seen[obj->id] = 1;
            }
            bytes += (size_t)list->count * 4;
        }
    if(!complete_roster(w, seen))
        goto failed;
    out = malloc(bytes);
    if(out == NULL)
        goto failed;
    memcpy(out, "A2PL", 4);
    put_u32(out + 4, VERSION);
    put_u32(out + 8, (uint32_t)manifest_size);
    put_u32(out + 12, (uint32_t)players);
    cursor = out + HEADER_SIZE;
    memcpy(cursor, manifest, manifest_size);
    cursor += manifest_size;
    for(size_t p = 0; p < players; ++p)
        for(size_t kind = 0; kind < LIST_COUNT; ++kind) {
            const ps2_object_list_t *list = view_list_at(w, p, kind);
            put_u32(cursor, (uint32_t)list->count);
            put_u32(cursor + 4, list->frozen);
            cursor += LIST_HEADER;
            for(int16_t i = 0; i < list->count; ++i, cursor += 4)
                put_u32(cursor, (uint32_t)list->items[i]->id);
        }
    put_u32(cursor, ps2_save_crc32(out, bytes - CRC_SIZE));
    free(manifest);
    free(seen);
    *data = out;
    *size = bytes;
    return 0;
failed:
    free(manifest);
    free(seen);
    free(out);
    fprintf(stderr, "ps2 live lists: cannot serialize player object lists\n");
    return -1;
}

int ps2_live_player_lists_restore(ps2_live_world_t *w,
                                  const uint8_t *data, size_t size) {
    const uint8_t *entries[PS2_SCN_MAX_PLAYERS][LIST_COUNT], *cursor, *end;
    int32_t counts[PS2_SCN_MAX_PLAYERS][LIST_COUNT];
    uint8_t frozen[PS2_SCN_MAX_PLAYERS][LIST_COUNT], *seen = NULL;
    size_t players, manifest_size;
    if(data == NULL || !valid_world(w, &players) ||
       size < HEADER_SIZE + CRC_SIZE ||
       memcmp(data, "A2PL", 4) != 0 || get_u32(data + 4) != VERSION ||
       get_u32(data + 12) != players ||
       get_u32(data + size - CRC_SIZE) != ps2_save_crc32(data, size - CRC_SIZE))
        goto failed;
    manifest_size = get_u32(data + 8);
    cursor = data + HEADER_SIZE;
    end = data + size - CRC_SIZE;
    if(manifest_size > (size_t)(end - cursor) ||
       ps2_live_object_manifest_verify(w, cursor, manifest_size) < 0)
        goto failed;
    cursor += manifest_size;
    seen = calloc((size_t)w->registry.capacity, 1);
    if(seen == NULL)
        goto failed;
    for(size_t p = 0; p < players; ++p)
        for(size_t kind = 0; kind < LIST_COUNT; ++kind) {
            uint32_t count, gate;
            ps2_object_list_t *list = list_at(w, p, kind);
            if((size_t)(end - cursor) < LIST_HEADER)
                goto failed;
            count = get_u32(cursor);
            gate = get_u32(cursor + 4);
            cursor += LIST_HEADER;
            if(count > (uint32_t)list->capacity ||
               count > (size_t)(end - cursor) / 4 || gate > UINT8_MAX)
                goto failed;
            counts[p][kind] = (int32_t)count;
            frozen[p][kind] = (uint8_t)gate;
            entries[p][kind] = cursor;
            for(size_t i = 0; i < count; ++i) {
                uint32_t id = get_u32(cursor + i * 4);
                if(!valid_member(w, p, kind, id) || seen[id] != 0)
                    goto failed;
                seen[id] = 1;
            }
            cursor += count * 4;
        }
    if(cursor != end || !complete_roster(w, seen))
        goto failed;
    free(seen);
    for(size_t p = 0; p < players; ++p)
        for(size_t kind = 0; kind < LIST_COUNT; ++kind) {
            ps2_object_list_t *list = list_at(w, p, kind);
            for(int16_t i = 0; i < list->count; ++i)
                list->items[i] = NULL;
            for(int32_t i = 0; i < counts[p][kind]; ++i) {
                uint32_t id = get_u32(entries[p][kind] + (size_t)i * 4);
                ps2_object_t *obj = w->registry.objects[id];
                list->items[i] = obj;
                obj->player_index = (int16_t)i;
            }
            list->count = (int16_t)counts[p][kind];
            list->frozen = frozen[p][kind];
        }
    return 0;
failed:
    free(seen);
    fprintf(stderr, "ps2 live lists: invalid or incompatible player object lists\n");
    return -1;
}
