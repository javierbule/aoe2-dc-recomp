#include "ps2_tracker.h"

#include <stdio.h>

static int tracker_error(const char *message) {
    fprintf(stderr, "ps2_tracker: %s\n", message);
    return -1;
}

int ps2_func_3278E0(ps2_tracker_t *self, const ps2_object_registry_t *world,
                    int32_t id, int32_t owner, int32_t x, int32_t y,
                    uint8_t los, int32_t class_index, uint32_t old_mask,
                    uint32_t new_mask, uint8_t **records, size_t record_count) {
    if(self == NULL)
        return tracker_error("3278E0 missing tracker global gp-0x72B0");
    uint32_t changed = (old_mask ^ new_mask) & 0xFFFFu;
    if(class_index >= self->class_count)
        return 1;
    for(int32_t player = 0; player < self->player_count && changed != 0;
        changed >>= 1, new_mask >>= 1) {
        if((changed & 1u) == 0) {
            player++;
            continue;
        }
        if(self->players == NULL || self->players[player] == NULL)
            return tracker_error("3278E0 missing player class lists");
        if(class_index < 0)
            return tracker_error("3278E0 negative class index");
        ps2_tracker_list_t *list = &self->players[player][class_index];
        if((new_mask & 1u) != 0) {
            if(list->entries == NULL || list->count < 0 ||
               list->count >= list->capacity)
                return tracker_error("3278E0 class list cannot append");
            ps2_tracker_entry_t *entry = &list->entries[list->count];
            entry->id = id;
            entry->owner = (uint8_t)owner;
            entry->x = (uint8_t)x;
            entry->y = (uint8_t)y;
            entry->los = los;
            list->count++;
            if(records == NULL || (size_t)player >= record_count)
                return tracker_error("3278E0 missing object +D0 record slot");
            records[player] = (uint8_t *)entry;
        } else {
            if(records == NULL || (size_t)player >= record_count)
                return tracker_error("3278E0 missing object +D0 record slot");
            ps2_tracker_entry_t *slot = (ps2_tracker_entry_t *)records[player];
            if(list->entries == NULL || list->count <= 0)
                return tracker_error("3278E0 class list cannot remove");
            ps2_tracker_entry_t *last = &list->entries[list->count - 1];
            if(last != slot) {
                if(slot == NULL || slot < list->entries || slot > last)
                    return tracker_error("3278E0 +D0 record outside class list");
                *slot = *last;
                if(world == NULL)
                    return tracker_error("3278E0 missing world object table gp-0x72B4");
                if(slot->id < 0 || slot->id >= PS2_OBJECT_REGISTRY_CAPACITY)
                    return tracker_error("3278E0 moved id outside object table");
                ps2_object_t *moved = world->objects[slot->id];
                if(moved != NULL) {
                    if((size_t)player >= sizeof(moved->fD0) / sizeof(moved->fD0[0]))
                        return tracker_error("3278E0 moved object +D0 slot out of range");
                    moved->fD0[player] = (uint8_t *)slot;
                }
            }
            records[player] = NULL;
            list->count--;
        }
        player++;
    }
    return 1;
}
