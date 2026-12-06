#include "ps2_tribe.h"
#include "ps2_math.h"
#include "ps2_tracker.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int tribe_error(const char *message) {
    fprintf(stderr, "ps2_tribe: %s\n", message);
    return -1;
}

static int notify(const ps2_tribe_resource_view_t *view,
                    int32_t event, int32_t argument) {
    if(view == NULL || view->app == NULL || view->app->self == NULL ||
       view->app->notify == NULL)
        return tribe_error("missing app vt+44 resource notification");
    return view->app->notify(view->app->self, event, argument, 0, 0, 0) < 0 ?
        -1 : 1;
}

static int resource_valid(const ps2_object_player_t *player, size_t id) {
    return player != NULL && player->resources != NULL &&
        id < player->resource_count;
}

int ps2_func_3330A0(ps2_object_registry_t *world,
                    const ps2_tribe_resource_view_t *view) {
    size_t i, j, k, count;
    const ps2_tribe_app_view_t *app;
    const ps2_tribe_panel_view_t *panel;
    if(world == NULL || world->player_count > PS2_PLAYER_RELATION_COUNT ||
       (world->player_count != 0 && (world->players == NULL || view == NULL ||
        view->players == NULL || view->player_count < world->player_count)))
        return tribe_error("invalid func_3330A0 world/player fields");
    if(view == NULL)
        return tribe_error("missing func_3330A0 service view");
    count = world->player_count;
    for(i = 1; i < count; ++i)
        if(!resource_valid(world->players[i], 183))
            return tribe_error("invalid func_3330A0 active player resources");

    for(i = 0; i < count; ++i) {
        ps2_object_player_t *player = world->players[i];
        ps2_tribe_player_fields_t *fields = &view->players[i];
        if(player == NULL)
            continue;
        player->fog_explored_mask = 0;
        player->fog_visible_mask = 0;
        fields->indirect_mask = 0;
        memset(fields->indirect, 0, sizeof(fields->indirect));
        for(j = 0; j < PS2_PLAYER_RELATION_COUNT; ++j) {
            player->relations[j] = j == i ? 1 : 0;
            if(j == i) {
                player->fog_visible_mask = UINT32_C(1) << i;
                player->fog_explored_mask = UINT32_C(1) << (i + 16);
            }
        }
    }

    for(i = 1; i < count; ++i) {
        ps2_object_player_t *player = world->players[i];
        ps2_tribe_player_fields_t *fields = &view->players[i];
        if(fields->shared_los == 1) {
            for(j = 1; j < count; ++j) {
                const ps2_tribe_player_fields_t *other = &view->players[j];
                if(j == i)
                    continue;
                if(fields->diplomacy == NULL || fields->diplomacy_count <= j)
                    return tribe_error("invalid func_3330A0 diplomacy bytes");
                if(fields->diplomacy[j] != 0)
                    continue;
                if(other->diplomacy == NULL || other->diplomacy_count <= i)
                    return tribe_error("invalid func_3330A0 reciprocal diplomacy");
                if(other->diplomacy[i] != 0)
                    continue;
                player->relations[j] = 1;
                player->fog_visible_mask |= UINT32_C(1) << j;
                player->fog_explored_mask |= UINT32_C(1) << (j + 16);
            }
        }
        if(player->resources[183] != 0.0f)
            for(j = 1; j < count; ++j) {
                player->fog_visible_mask |= UINT32_C(1) << j;
                player->fog_explored_mask |= UINT32_C(1) << (j + 16);
            }
    }

    for(i = 0; i < count; ++i) {
        ps2_object_player_t *player = world->players[i];
        ps2_tribe_player_fields_t *fields = &view->players[i];
        if(player == NULL)
            continue;
        for(j = 1; j < count; ++j) {
            if(j == i || player->relations[j] != 0)
                continue;
            for(k = 1; k < count; ++k)
                if(player->relations[k] == 0 &&
                   world->players[k]->relations[j] == 1 &&
                   world->players[k]->relations[i] == 1) {
                    fields->indirect_mask |= UINT32_C(1) << j;
                    fields->indirect[j] |= UINT32_C(1) << k;
                }
        }
    }
    app = view->app;
    if(app == NULL || app->self == NULL || app->get_panel38 == NULL)
        return tribe_error("missing func_3330A0 app vt+38");
    panel = app->get_panel38(app->self);
    if(panel != NULL) {
        if(panel->self == NULL || panel->refresh == NULL)
            return tribe_error("missing first panel vt+28");
        if(panel->refresh(panel->self, 2) < 0)
            return -1;
    }
    app = view->app;
    if(app == NULL || app->self == NULL || app->get_panel3C == NULL)
        return tribe_error("missing func_3330A0 app vt+3C");
    panel = app->get_panel3C(app->self);
    if(panel != NULL) {
        if(panel->self == NULL || panel->refresh == NULL)
            return tribe_error("missing second panel vt+28");
        if(panel->refresh(panel->self, 2) < 0)
            return -1;
    }
    return 1;
}

int ps2_func_2E2A00(ps2_object_player_t *self,
                    const ps2_tribe_resource_view_t *view,
                    int16_t id, float amount, uint32_t mode) {
    float old_value;
    if(id < 0 || !resource_valid(self, (size_t)id))
        return tribe_error("invalid func_2E2A00 resource storage/index");
    if(id == 3 && mode != 0) {
        if(!resource_valid(self, 49))
            return tribe_error("missing func_2E2A00 resource49");
        self->resources[49] += amount;
    }
    if(id >= 0 && id <= 3 && (uint8_t)mode == 1)
        if(ps2_func_204160(self, (int16_t)(166 + id), amount, mode) < 0)
            return -1;
    if(id == 50) {
        size_t slot;
        ps2_object_registry_t *world = self->registry;
        if(world == NULL || world->player_count > PS2_PLAYER_RELATION_COUNT ||
           world->players == NULL || view == NULL ||
           view->players == NULL || view->player_count < world->player_count)
            return tribe_error("missing func_2E2A00 TRIBE player fields");
        for(slot = 0; slot < world->player_count; ++slot)
            if(world->players[slot] == self)
                break;
        if(slot == world->player_count)
            return tribe_error("func_2E2A00 player absent from world");
        view->players[slot].shared_los = 1;
        if(ps2_func_3330A0(world, view) < 0)
            return -1;
    }
    if(id == 183) {
        if(ps2_func_3330A0(self->registry, view) < 0)
            return -1;
        if(notify(view, 139, self->number) < 0)
            return -1;
    }
    if(!resource_valid(self, (size_t)id))
        return tribe_error("func_2E2A00 resource storage changed by callback");
    old_value = self->resources[id];
    if(ps2_func_204160(self, id, amount, mode) < 0)
        return -1;
    if(id <= 2 || id == 56) {
        float new_value = self->resources[id];
        if((!(old_value < 100.0f) && new_value < 100.0f) ||
           (old_value < 100.0f && !(new_value < 100.0f)))
            return notify(view, 128, id);
    } else if(id == 3)
        return notify(view, 128, id);
    return 1;
}

int ps2_tribe_add_resource(ps2_object_player_t *self, int16_t id,
                            float amount, uint32_t mode) {
    if(self == NULL || self->tribe_resources == NULL)
        return tribe_error("missing TRIBE vt+7C borrowed resource view");
    return ps2_func_2E2A00(self, self->tribe_resources, id, amount, mode);
}

static int32_t ps2_func_13C7C0(const ps2_tribe_build_item_t *self) {
    return self->master_id;
}

static int32_t ps2_func_13CAD0(const ps2_tribe_build_item_t *self) {
    return self->completed;
}

static int32_t ps2_func_13C7D0(const ps2_tribe_build_item_t *self) {
    return self->object_id;
}

static void ps2_func_13C880(ps2_tribe_build_item_t *self, int32_t value) {
    self->object_id = value;
}

static void ps2_func_13CB60(ps2_tribe_build_item_t *self, int32_t value) {
    self->pending = value;
}

static void ps2_func_13CB70(ps2_tribe_build_item_t *self, int32_t value) {
    self->completed = value;
}

static void ps2_func_13CB80(ps2_tribe_build_item_t *self, int32_t value) {
    self->f80 = value;
}

static void ps2_func_13CBE0(ps2_tribe_build_item_t *self) {
    self->attempts = (int32_t)((uint32_t)self->attempts + UINT32_C(1));
}

static void ps2_func_13E1A0(ps2_tribe_con_item_t *self, int32_t value) {
    self->state = value;
}

static int ps2_func_13DDD0(ps2_tribe_build_item_t *item) {
    if(item != NULL) {
        if(item->next == NULL || item->prev == NULL)
            return tribe_error("invalid func_13DDD0 BuildAI item links");
        item->prev->next = item->next;
        item->next->prev = item->prev;
        item->next = NULL;
        item->prev = NULL;
    }
    return 1;
}

int ps2_func_297AE0(const ps2_object_t *object) {
    int16_t unit_class;
    if(object == NULL || object->master == NULL)
        return tribe_error("invalid func_297AE0 object/master");
    unit_class = object->master->unit_class;
    return unit_class == 52 || unit_class == 39 || unit_class == 27 ||
        unit_class == 49 || unit_class == 3;
}

int ps2_func_29DA50(ps2_tribe_ai_location_view_t *self, int32_t master_id,
                    uint32_t x, uint32_t y, int32_t state) {
    int32_t i, hole = -1;
    uint8_t tile_x = (uint8_t)x, tile_y = (uint8_t)y;
    ps2_tribe_ai_location_t *entry;
    if(self == NULL || (self->count > 0 &&
       (self->items == NULL || (size_t)self->count > self->capacity)))
        return tribe_error("invalid func_29DA50 InfAI location array");
    for(i = 0; i < self->count; ++i) {
        entry = &self->items[i];
        if(entry->master_id == master_id && entry->x == tile_x &&
           entry->y == tile_y) {
            entry->state = (uint8_t)state;
            return 1;
        }
        if(hole == -1 && entry->master_id == -1)
            hole = i;
    }
    if(hole != -1) {
        entry = &self->items[hole];
        entry->master_id = master_id;
        entry->x = tile_x;
        entry->y = tile_y;
        entry->state = (uint8_t)state;
    }
    return 1;
}

int ps2_func_285480(const ps2_tribe_con_view_t *self,
                    const ps2_object_t *object, int32_t state) {
    ps2_tribe_con_item_t *item;
    uint32_t x, y;
    if(self == NULL || self->sentinel == NULL ||
       object == NULL || object->master == NULL)
        return tribe_error("invalid func_285480 ConAI list/object binding");
    item = self->sentinel->next;
    while(item != self->sentinel && item != NULL) {
        if(item->master_id == object->master->id &&
           object->x == item->x && object->y == item->y) {
            ps2_func_13E1A0(item, state);
            break;
        }
        item = item->next;
    }
    x = ps2_func_1233E0(object->x);
    y = ps2_func_1233E0(object->y);
    return ps2_func_29DA50(self->locations, object->master->id, x, y, 1);
}

int ps2_func_283F70(const ps2_tribe_build_view_t *self,
                    const ps2_object_t *object, int32_t skip_build_list) {
    ps2_tribe_build_item_t *item;
    int predicate;
    if(self == NULL)
        return tribe_error("missing func_283F70 BuildAI binding");
    predicate = ps2_func_297AE0(object);
    if(predicate < 0)
        return -1;
    if(predicate != 0) {
        if(self->owner == NULL)
            return tribe_error("missing func_283F70 owning AI backpointer");
        if(ps2_func_285480(self->owner->construction, object, 1) < 0)
            return -1;
    }
    if(skip_build_list != 0)
        return 0;
    if(self->sentinel == NULL)
        return tribe_error("missing func_283F70 BuildAI sentinel");
    item = self->sentinel->next;
    while(item != self->sentinel && item != NULL) {
        if(object->master->id == ps2_func_13C7C0(item) &&
           ps2_func_13CAD0(item) == 0) {
            ps2_func_13C880(item, object->id);
            ps2_func_13CB60(item, 0);
            ps2_func_13CB70(item, 1);
            ps2_func_13CBE0(item);
            if(ps2_func_13C7C0(item) == 276) {
                if(self->owner == NULL || self->owner->f1F05C == NULL)
                    return tribe_error("missing func_283F70 owning AI+1F05C");
                *self->owner->f1F05C = 1;
            }
            return 1;
        }
        item = item->next;
    }
    return 0;
}

int ps2_func_284310(const ps2_tribe_build_view_t *self, int32_t object_id) {
    ps2_tribe_build_item_t *item;
    if(self == NULL || self->sentinel == NULL)
        return tribe_error("missing func_284310 BuildAI sentinel");
    item = self->sentinel->next;
    while(item != self->sentinel && item != NULL) {
        if(ps2_func_13C7D0(item) == object_id) {
            if(ps2_func_13CAD0(item) == 0) {
                ps2_func_13CB60(item, 0);
                ps2_func_13CB70(item, 0);
                ps2_func_13C880(item, -1);
                ps2_func_13CB80(item, 0);
            }
            if(ps2_func_13C7C0(item) == 276) {
                if(self->owner == NULL || self->owner->f1F05C == NULL)
                    return tribe_error("missing func_284310 owning AI+1F05C");
                *self->owner->f1F05C = 0;
            }
            return ps2_func_13DDD0(item);
        }
        item = item->next;
    }
    return 1;
}

static int valid_ai_ids(const ps2_tribe_ai_ids_view_t *self) {
    return self != NULL && self->limit >= 0 &&
        (self->limit == 0 || (self->items != NULL &&
         (size_t)self->limit <= self->capacity));
}

int ps2_func_144AC0(ps2_tribe_ai_ids_view_t *self, const ps2_object_t *object) {
    int32_t i;
    if(object == NULL)
        return 0;
    if(!valid_ai_ids(self))
        return tribe_error("invalid func_144AC0 MainAI id array");
    for(i = 0; i < self->count && i < self->limit; ++i)
        if(self->items[i] == object->id)
            return 1;
    if(self->count < self->limit) {
        if(self->count < 0)
            return tribe_error("negative func_144AC0 MainAI insertion index");
        self->items[self->count] = object->id;
        ++self->count;
    }
    return 1;
}

int ps2_func_144B70(ps2_tribe_ai_ids_view_t *self, int32_t object_id) {
    int32_t i;
    if(!valid_ai_ids(self))
        return tribe_error("invalid func_144B70 MainAI id array");
    for(i = 0; i < self->limit; ++i)
        if(self->items[i] == object_id)
            break;
    if(i == self->limit)
        return 0;
    for(; i < self->limit - 1; ++i)
        self->items[i] = self->items[i + 1];
    self->count = (int32_t)((uint32_t)self->count - UINT32_C(1));
    if(self->count < 0)
        self->count = 0;
    return 1;
}

int ps2_func_1392B0(const ps2_object_t *self, const ps2_tribe_order_head_t **result) {
    ps2_behavior_slot_t *slot;
    if(self == NULL || result == NULL)
        return tribe_error("invalid func_1392B0 object/order output");
    if(ps2_func_1392B0_behavior(self, &slot) < 0)
        return -1;
    *result = slot;
    return 1;
}

int ps2_func_144D00(const ps2_object_t *self, const ps2_tribe_order_head_t **result) {
    (void)self;
    if(result == NULL)
        return tribe_error("missing func_144D00 order output");
    *result = NULL;
    return 1;
}

int ps2_func_13B360(const ps2_object_t *self, ps2_object_vector_t *result) {
    if(self == NULL || result == NULL)
        return tribe_error("invalid func_13B360 object/position output");
    result->x = self->f90;
    result->y = self->f94;
    result->z = self->f98;
    return 1;
}

int ps2_func_26A9E0(const ps2_object_t *self, ps2_object_vector_t *result) {
    if(self == NULL || result == NULL)
        return tribe_error("invalid func_26A9E0 object/position output");
    result->x = self->x;
    result->y = self->z;
    result->z = self->y;
    return 1;
}

static float footprint_margin_squared(float dx, float dy) {
    volatile float dx_squared, dy_squared;
    if(dx < 0.0f)
        dx = 0.0f;
    if(dy < 0.0f)
        dy = 0.0f;
    /* EE MULA/MADD round both products before addition, unlike host FMA. */
    dx_squared = dx * dx;
    dy_squared = dy * dy;
    return dx_squared + dy_squared;
}

static float footprint_margin_distance(float dx, float dy) {
    float result = sqrtf(footprint_margin_squared(dx, dy));
    if(result <= 0.0f)
        result = 0.0f;
    return result;
}

int ps2_func_2690E0(const ps2_object_t *self, const ps2_object_t *other,
                    float x, float y, float *result) {
    float dx, dy;
    if(result == NULL)
        return tribe_error("missing func_2690E0 distance output");
    if(other == NULL) {
        *result = FLT_MAX;
        return 1;
    }
    if(self == NULL || self->master == NULL || other->master == NULL)
        return tribe_error("invalid func_2690E0 object/master");
    dx = (fabsf(other->x - x) - self->master->size_x) - other->master->size_x;
    dy = (fabsf(other->y - y) - self->master->size_y) - other->master->size_y;
    *result = footprint_margin_distance(dx, dy);
    return 1;
}

int ps2_func_2690D0(const ps2_object_t *self, const ps2_object_t *other,
                    float *result) {
    if(self == NULL)
        return tribe_error("missing func_2690D0 object");
    return ps2_func_2690E0(self, other, self->x, self->y, result);
}

int ps2_func_269190(const ps2_object_t *self, float x, float y, float z,
                    float *result) {
    float dx, dy;
    (void)z;
    if(self == NULL || self->master == NULL || result == NULL)
        return tribe_error("invalid func_269190 object/master/distance output");
    dx = fabsf(x - self->x) - self->master->size_x;
    dy = fabsf(y - self->y) - self->master->size_y;
    *result = footprint_margin_distance(dx, dy);
    return 1;
}

int ps2_func_269220(const ps2_object_t *self, float x, float y, float z,
                    float *result) {
    float dx, dy;
    (void)z;
    if(self == NULL || self->master == NULL || result == NULL)
        return tribe_error("invalid func_269220 object/master/squared-distance output");
    dx = fabsf(x - self->x) - self->master->size_x;
    dy = fabsf(y - self->y) - self->master->size_y;
    *result = footprint_margin_squared(dx, dy);
    return 1;
}

static int query_order(const ps2_tribe_query_view_t *self,
                        const ps2_object_t *object,
                        const ps2_tribe_order_head_t **order) {
    if(self->get_order == NULL)
        return tribe_error("missing func_144D20 object vt+164");
    return self->get_order(object, order) < 0 ? -1 : 1;
}

static int query_action(const ps2_tribe_query_view_t *self,
                        const ps2_object_t *object,
                        const ps2_tribe_order_fields_t **action) {
    const ps2_tribe_order_head_t *head;
    if(query_order(self, object, &head) < 0)
        return -1;
    if(head == NULL || head->state == NULL)
        return tribe_error("missing func_144D20 current order/action");
    *action = head->state;
    return 1;
}

static int query_id_at(const ps2_tribe_ai_ids_view_t *self,
                        int32_t index, int32_t *id) {
    int32_t last = (int32_t)((uint32_t)self->limit - 1u);
    if(last < index)
        index = 0;
    if(self->items == NULL || index < 0 || (size_t)index >= self->capacity)
        return tribe_error("missing AI query id storage/index");
    *id = self->items[index];
    return 1;
}

static int valid_query_ids(const ps2_tribe_ai_ids_view_t *self) {
    return self != NULL && (self->limit <= 0 ||
        (self->items != NULL && (size_t)self->limit <= self->capacity));
}

int ps2_func_144D20(const ps2_tribe_query_view_t *self,
                    const ps2_tribe_query_filter_t *filter,
                    ps2_object_t **result) {
    int32_t i;
    if(self == NULL || filter == NULL || result == NULL || self->ids == NULL ||
       !valid_query_ids(self->ids))
        return tribe_error("invalid func_144D20 query fields");
    *result = NULL;
    for(i = 0; i < self->ids->count; ++i) {
        ps2_object_t *object;
        const ps2_tribe_order_head_t *order;
        const ps2_tribe_order_fields_t *action;
        int32_t id;
        int matches;
        if(query_id_at(self->ids, i, &id) < 0)
            return -1;
        if(self->player == NULL || self->player->registry == NULL)
            return tribe_error("missing func_144D20 owner/world");
        object = ps2_func_332E60(self->player->registry, id);
        if(object == NULL)
            continue;
        if(query_order(self, object, &order) < 0)
            return -1;
        if(order == NULL)
            continue;
        if(filter->object_id != -1 && object->id != filter->object_id)
            continue;
        if((filter->master_id != -1 || filter->unit_class != -1) &&
           object->master == NULL)
            return tribe_error("missing func_144D20 candidate master");
        if(filter->master_id != -1 && object->master->id != filter->master_id)
            continue;
        if(filter->unit_class != -1 && object->master->unit_class != filter->unit_class)
            continue;
        if(filter->order_kind != -1) {
            if(query_action(self, object, &action) < 0)
                return -1;
            if(filter->order_kind != ps2_func_1471A0(action))
                continue;
        }
        if(filter->resource != -1) {
            if(self->match_resource == NULL)
                return tribe_error("missing func_144D20 AI vt+58");
            if(query_id_at(self->ids, i, &id) < 0)
                return -1;
            if(self->match_resource(self, id, filter->resource, &matches) < 0)
                return -1;
            if(matches == 0)
                continue;
        }
        if(filter->order_f4A != -1) {
            if(query_action(self, object, &action) < 0)
                return -1;
            if(filter->order_f4A != ps2_func_1471C0(action))
                continue;
        }
        if(filter->order_f4C != -1) {
            if(query_action(self, object, &action) < 0)
                return -1;
            if(filter->order_f4C != ps2_func_1471D0(action))
                continue;
        }
        if(filter->state != -1 && object->state != filter->state)
            continue;
        if(filter->max_carried != -1 &&
           !(object->carried_amount <= (float)filter->max_carried))
            continue;
        *result = object;
        return 1;
    }
    return 1;
}

/* 1454C0/144FA0's original diagnostic path only reads unused fields;
 * it neither formats nor emits a message, and returns -1 in 144FA0. */
int ps2_func_2A5F70(int32_t resource) {
    switch(resource) {
    case 619: return 3;
    case 620: return 3;
    case 632: return 4;
    case 605: case 613: case 609: case 602: return 4;
    default: return -1;
    }
}

int ps2_func_2A6000(const ps2_tribe_query_view_t *self,
                    int32_t object_id, int32_t resource, int *result) {
    ps2_object_t *object;
    if(self == NULL || self->player == NULL || self->player->registry == NULL ||
       result == NULL)
        return tribe_error("invalid func_2A6000 owner/world/output");
    object = ps2_func_332E60(self->player->registry, object_id);
    if(object == NULL) {
        *result = 0;
        return 1;
    }
    if(object->master == NULL)
        return tribe_error("missing func_2A6000 object master");
    if(self->resource_class == NULL)
        return tribe_error("missing func_2A6000 AI vt+54");
    {
        int32_t unit_class = object->master->unit_class;
        *result = unit_class == self->resource_class(resource);
    }
    return 1;
}

static int tactical_position(ps2_tribe_tactical_registration_view_t *self,
                                const ps2_object_t *object) {
    ps2_object_vector_t position;
    if(self->get_position == NULL)
        return tribe_error("missing func_2B0D70 object vt+220");
    if(self->get_position(object, &position) < 0)
        return -1;
    self->fEFC = position;
    return 1;
}

int ps2_func_2B0D70(ps2_tribe_tactical_registration_view_t *self,
                    const ps2_object_t *object) {
    int16_t unit_class, master_id;
    int list = -1;
    ps2_object_t *other;
    ps2_tribe_query_filter_t filter = { -1, 109, -1, -1, -1, -1, -1, -1, -1 };
    float distance;
    if(self == NULL || object == NULL || object->master == NULL)
        return tribe_error("invalid func_2B0D70 TacAI/object/master");
    unit_class = object->master->unit_class;
    if(unit_class == 4)
        list = PS2_TRIBE_TAC_B4;
    else if(unit_class == 0 || unit_class == 6 ||
            (unit_class >= 23 && unit_class <= 26) ||
            (unit_class >= 35 && unit_class <= 36) ||
            unit_class == 28 || unit_class == 18 ||
            (unit_class >= 12 && unit_class <= 13) ||
            (unit_class >= 50 && unit_class <= 51) ||
            (unit_class >= 54 && unit_class <= 57) ||
            (unit_class >= 43 && unit_class <= 47))
        list = PS2_TRIBE_TAC_D4;
    else if(unit_class == 19)
        list = PS2_TRIBE_TAC_154;
    if(list != -1)
        return ps2_func_144AC0(self->ids[list], object);
    if(unit_class == 2 || (unit_class >= 20 && unit_class <= 22) || unit_class == 53) {
        if(ps2_func_144AC0(self->ids[PS2_TRIBE_TAC_F4], object) < 0)
            return -1;
        switch(unit_class) {
        case 2: list = PS2_TRIBE_TAC_124; break;
        case 20: list = PS2_TRIBE_TAC_134; break;
        case 22: case 53: list = PS2_TRIBE_TAC_104; break;
        case 21: list = PS2_TRIBE_TAC_114; break;
        default: break;
        }
        return ps2_func_144AC0(self->ids[list], object);
    }
    if(unit_class != 3)
        return 1;
    master_id = object->master->id;
    if(master_id == 109) {
        if(ps2_func_144D20(self->main_ai, &filter, &other) < 0)
            return -1;
        if(other == object || other == NULL)
            return tactical_position(self, object);
    } else if(master_id == 87 || master_id == 12 || master_id == 82 ||
              master_id == 104 || master_id == 49 || master_id == 101) {
        if(ps2_func_144D20(self->main_ai, &filter, &other) < 0)
            return -1;
        if(other != NULL) {
            if(ps2_func_2690D0(object, other, &distance) < 0)
                return -1;
            if(self->f980 == NULL)
                return tribe_error("missing func_2B0D70 strategic number+980");
            if(distance < (float)*self->f980)
                return tactical_position(self, object);
        }
    }
    return 1;
}

int ps2_func_144D10(const ps2_tribe_query_view_t *self, int32_t object_id,
                    ps2_object_t **result) {
    if(self == NULL || self->player == NULL ||
       self->player->registry == NULL || result == NULL)
        return tribe_error("missing func_144D10 owner/world/output");
    *result = ps2_func_332E60(self->player->registry, object_id);
    return 1;
}

int ps2_func_2BEDE0(ps2_tribe_tactical_removal_view_t *self, int32_t object_id,
                    ps2_tribe_tactical_record_t **result) {
    size_t i;
    if(self == NULL || self->records == NULL || self->records_capacity < 50 ||
       result == NULL)
        return tribe_error("invalid func_2BEDE0 TacAI record array");
    *result = NULL;
    for(i = 0; i < 50; ++i)
        if(self->records[i].words[0] == object_id) {
            *result = &self->records[i];
            break;
        }
    return 1;
}

int ps2_func_2BEF50(ps2_tribe_tactical_removal_view_t *self, int32_t object_id) {
    ps2_tribe_tactical_record_t *record;
    size_t i, j;
    if(self == NULL)
        return tribe_error("missing func_2BEF50 TacAI");
    if(object_id == -1)
        return 0; /* 1454C0's diagnostic path has no observable side effects. */
    if(ps2_func_2BEDE0(self, object_id, &record) < 0)
        return -1;
    if(record == NULL)
        return 0;
    i = (size_t)(record - self->records);
    for(j = 0; j < 5; ++j)
        record->words[j] = -1;
    self->fC14 = (int32_t)((uint32_t)self->fC14 - 1u);
    while(i < 49 && self->records[i + 1].words[0] != -1) {
        for(j = 0; j < 5; ++j) {
            self->records[i].words[j] = self->records[i + 1].words[j];
            self->records[i + 1].words[j] = -1;
        }
        ++i;
    }
    return 1;
}

int ps2_func_2BBCD0(ps2_tribe_tactical_removal_view_t *self, int32_t object_id) {
    ps2_object_t *object;
    const ps2_tribe_order_head_t *head;
    const ps2_tribe_order_fields_t *action;
    const ps2_tribe_query_view_t *main_ai;
    ps2_tribe_tactical_record_t *record;
    int32_t kind, index;
    if(self == NULL || self->registration == NULL)
        return tribe_error("missing func_2BBCD0 TacAI binding");
    if(ps2_func_144B70(self->fC4, object_id) < 0 ||
       ps2_func_2BEF50(self, object_id) < 0)
        return -1;
    main_ai = self->registration->main_ai;
    if(ps2_func_144D10(main_ai, object_id, &object) < 0)
        return -1;
    if(object == NULL)
        return 1;
    if(query_order(main_ai, object, &head) < 0)
        return -1;
    if(head == NULL)
        return 1;
    if(query_action(main_ai, object, &action) < 0)
        return -1;
    kind = ps2_func_1471A0(action);
    if(kind != 609) {
        if(query_action(main_ai, object, &action) < 0)
            return -1;
        kind = ps2_func_1471A0(action);
        if(kind != 613)
            return 1;
    }
    if(ps2_func_2BEDE0(self, object_id, &record) < 0)
        return -1;
    if(record == NULL)
        return 1;
    index = record->words[1];
    if(self->fC90 == NULL || index < 0 || (size_t)index >= self->fC90_capacity)
        return tribe_error("invalid func_2BBCD0 per-kind counter binding");
    self->fC90[index] = (int32_t)((uint32_t)self->fC90[index] - 1u);
    return 1;
}

int ps2_func_2AC2B0(const ps2_tribe_tactical_group_t *self, int32_t object_id) {
    int32_t i;
    if(self == NULL || self->count > 40)
        return tribe_error("invalid func_2AC2B0 group/member count");
    for(i = 0; i < self->count; ++i)
        if(self->members[i] == object_id)
            return 1;
    return 0;
}

int ps2_func_2ABFA0(ps2_tribe_tactical_group_t *self, int32_t object_id) {
    int32_t i, j;
    if(self == NULL || self->count > 40)
        return tribe_error("invalid func_2ABFA0 group/member count");
    for(i = 0; i < self->count; ++i)
        if(self->members[i] == object_id) {
            for(j = i; j < self->count - 1; ++j)
                self->members[j] = self->members[j + 1];
            self->members[self->count - 1] = -1;
            --self->count;
            return 1;
        }
    return 0;
}

int ps2_func_2BE490(ps2_tribe_tactical_removal_view_t *self, int32_t object_id,
                    ps2_tribe_tactical_group_t **result) {
    ps2_tribe_tactical_group_t *group;
    if(self == NULL || self->group_sentinel == NULL || result == NULL)
        return tribe_error("missing func_2BE490 TacAI group sentinel/output");
    *result = NULL;
    for(group = self->group_sentinel->next;
        group != NULL && group != self->group_sentinel; group = group->next) {
        int found = ps2_func_2AC2B0(group, object_id);
        if(found < 0)
            return -1;
        if(found == 1) {
            *result = group;
            break;
        }
    }
    return 1;
}

static void ps2_func_1FE020(ps2_tribe_tactical_group_t *self) {
    if(self->name_heap != NULL) {
        free(self->name_heap);
        self->name_heap = NULL;
    }
    self->name_f20 = 0;
    self->name_f21 = 0;
}

int ps2_func_2BDE20(ps2_tribe_tactical_removal_view_t *self, int32_t group_id) {
    ps2_tribe_tactical_group_t *group;
    if(self == NULL || self->group_sentinel == NULL)
        return tribe_error("missing func_2BDE20 TacAI group sentinel");
    for(group = self->group_sentinel->next;
        group != NULL && group != self->group_sentinel; group = group->next) {
        if(group->id == group_id) {
            if(group->prev == NULL || group->next == NULL)
                return tribe_error("invalid func_2BDE20 group links");
            group->prev->next = group->next;
            group->next->prev = group->prev;
            ps2_func_1FE020(group);
            group->prev = NULL;
            group->next = NULL;
            self->fC20 = (int32_t)((uint32_t)self->fC20 - 1u);
            return 1;
        }
    }
    return 0;
}

int ps2_func_2BE410(ps2_tribe_tactical_removal_view_t *self, int32_t object_id) {
    ps2_tribe_tactical_group_t *group;
    int result;
    if(ps2_func_2BE490(self, object_id, &group) < 0)
        return -1;
    if(group == NULL)
        return 0;
    result = ps2_func_2ABFA0(group, object_id);
    if(result < 0)
        return -1;
    if(group->count == 0 && ps2_func_2BDE20(self, group->id) < 0)
        return -1;
    return result;
}

static int tactical_remove_if_present(ps2_tribe_ai_ids_view_t *list,
                                        int32_t object_id) {
    int32_t i;
    if(!valid_ai_ids(list))
        return tribe_error("invalid func_2B14C0 TacAI id array");
    for(i = 0; i < list->count && i < list->limit; ++i)
        if(list->items[i] == object_id)
            return ps2_func_144B70(list, object_id);
    return 0;
}

int ps2_func_2B14C0(ps2_tribe_tactical_removal_view_t *self, int32_t object_id) {
    static const int primary[] = {
        PS2_TRIBE_TAC_B4, PS2_TRIBE_TAC_D4, PS2_TRIBE_TAC_154, PS2_TRIBE_TAC_F4
    };
    static const int secondary[] = {
        PS2_TRIBE_TAC_104, PS2_TRIBE_TAC_114, PS2_TRIBE_TAC_124, PS2_TRIBE_TAC_134
    };
    size_t i;
    if(ps2_func_2BBCD0(self, object_id) < 0)
        return -1;
    for(i = 0; i < sizeof(primary) / sizeof(primary[0]); ++i) {
        int found = tactical_remove_if_present(
            self->registration->ids[primary[i]], object_id);
        if(found < 0)
            return -1;
        if(found == 1) {
            if(primary[i] == PS2_TRIBE_TAC_F4) {
                for(i = 0; i < sizeof(secondary) / sizeof(secondary[0]); ++i) {
                    found = tactical_remove_if_present(
                        self->registration->ids[secondary[i]], object_id);
                    if(found < 0)
                        return -1;
                    if(found == 1)
                        break;
                }
            }
            break;
        }
    }
    return ps2_func_2BE410(self, object_id);
}

int ps2_func_296E80(ps2_tribe_info_registration_view_t *self, int32_t id,
                    ps2_tribe_info_object_record_t **result) {
    int32_t i;
    if(result == NULL)
        return tribe_error("missing func_296E80 output");
    *result = NULL;
    if(id == -1)
        return 1;
    if(self == NULL || (self->object_count > 0 &&
       (self->objects == NULL || (size_t)self->object_count > self->objects_capacity)))
        return tribe_error("invalid func_296E80 InfAI object records");
    for(i = 0; i < self->object_count; ++i)
        if(self->objects[i].id == id) {
            *result = &self->objects[i];
            break;
        }
    return 1;
}

int ps2_func_297BD0(const ps2_object_t *object) {
    if(object == NULL || object->master == NULL)
        return tribe_error("invalid func_297BD0 object/master");
    return object->master->unit_class == 39;
}

int ps2_func_2B61F0(const int32_t *values, size_t capacity,
                    int32_t index, int32_t *result) {
    if(result == NULL)
        return tribe_error("missing func_2B61F0 output");
    if(index < 0 || index >= 239) {
        *result = -1;
        return 1;
    }
    if(values == NULL || (size_t)index >= capacity)
        return tribe_error("missing func_2B61F0 strategic number binding");
    *result = values[index];
    return 1;
}

int32_t ps2_func_29F9D0(float distance) {
    return (int32_t)((uint32_t)ps2_func_123350(distance) << 1);
}

int ps2_func_29F260(ps2_tribe_info_registration_view_t *self, ps2_object_t *object,
                    int32_t allow_tc, int32_t *associated_id, float *distance) {
    int region, candidate_region;
    int32_t i;
    float best = FLT_MAX;
    if(self == NULL || associated_id == NULL || distance == NULL)
        return tribe_error("invalid func_29F260 InfAI/output");
    *associated_id = -1;
    region = ps2_func_269FF0(object, self->region);
    if(region < 0)
        return -1;
    if(!valid_query_ids(self->buildings))
        return tribe_error("invalid func_29F260 building ids");
    for(i = 0; i < self->buildings->count; ++i) {
        ps2_object_t *building;
        int32_t id, unit_class, master_id;
        int candidate = 0;
        float dx, dy, squared;
        volatile float dx_squared, dy_squared;
        if(query_id_at(self->buildings, i, &id) < 0)
            return -1;
        if(self->game_world == NULL || *self->game_world == NULL)
            return tribe_error("missing func_29F260 actual global app+404");
        building = ps2_func_332E60(*self->game_world, id);
        if(building == NULL)
            continue;
        if(building->master == NULL)
            return tribe_error("missing func_29F260 building master");
        master_id = building->master->id;
        if(master_id == 109 && allow_tc == 0)
            continue;
        if(object == NULL || object->master == NULL)
            return tribe_error("missing func_29F260 resource object/master");
        unit_class = object->master->unit_class;
        switch(unit_class) {
        case 8: case 32: candidate = master_id == 584 || master_id == 109; break;
        case 15: candidate = master_id == 562 || master_id == 109; break;
        case 31: case 5: candidate = master_id == 45; break;
        case 33: case 58: case 49: case 10: case 9: case 7:
            candidate = master_id == 68 || master_id == 109;
            break;
        default: break;
        }
        if(!candidate)
            continue;
        if(unit_class != 33) {
            int32_t x = ps2_func_123350(building->x);
            int32_t y = ps2_func_123350(building->y);
            candidate_region = ps2_func_269E50(object, self->region, x, y);
            if(candidate_region < 0)
                return -1;
            if(candidate_region != region)
                continue;
        }
        dx = building->x - object->x;
        dy = building->y - object->y;
        dx_squared = dx * dx;
        dy_squared = dy * dy;
        squared = dx_squared + dy_squared;
        if(squared < best) {
            best = squared;
            *associated_id = building->id;
        }
    }
    *distance = sqrtf(best);
    return 1;
}

static int valid_resource_records(const ps2_tribe_resource_records_view_t *view) {
    return view->count <= 0 ||
        (view->items != NULL && (size_t)view->count <= view->capacity);
}

int ps2_func_29F740(ps2_tribe_info_registration_view_t *self, int32_t resource) {
    int32_t i;
    ps2_tribe_resource_records_view_t *list;
    if(self == NULL || resource < 0 || resource >= 4)
        return tribe_error("invalid func_29F740 resource index");
    list = &self->resources[resource];
    list->minimum = INT32_MAX;
    list->best_id = -1;
    if(!valid_resource_records(list))
        return tribe_error("invalid func_29F740 resource array");
    for(i = 0; i < list->count; ++i) {
        ps2_object_t *object;
        int32_t associated;
        float distance;
        if(list->items[i].disabled == 1)
            continue;
        if(ps2_func_144D10(self->main_ai, list->items[i].id, &object) < 0)
            return -1;
        if(object == NULL)
            continue;
        if(ps2_func_29F260(self, object, 1, &associated, &distance) < 0)
            return -1;
        if(!(distance <= 255.0f))
            distance = 255.0f;
        list->items[i].score = ps2_func_29F9D0(distance);
        list->items[i].distance = (uint8_t)ps2_func_1233E0(distance);
        list->items[i].associated_id = associated;
        if(list->items[i].distance < list->minimum) {
            list->minimum = list->items[i].distance;
            list->best_id = list->items[i].id;
        }
    }
    if(list->minimum == INT32_MAX)
        list->minimum = -1;
    return 1;
}

int ps2_func_29EC20(ps2_tribe_info_registration_view_t *self, ps2_object_t *object) {
    int32_t kind, i, associated, minimum, threshold;
    int is_new = 1;
    float distance;
    ps2_object_t *tc;
    ps2_tribe_resource_records_view_t *list;
    ps2_tribe_resource_record_t *record = NULL;
    ps2_tribe_query_filter_t filter = {-1, 109, -1, -1, -1, -1, -1, -1, -1};
    if(self == NULL || object == NULL || object->master == NULL)
        return tribe_error("invalid func_29EC20 InfAI/object/master");
    switch(object->master->unit_class) {
    case 15: kind = 1; break;
    case 8: kind = 2; break;
    case 32: kind = 3; break;
    default: kind = 0; break;
    }
    list = &self->resources[kind];
    if(list->count == 0) {
        static const int order[] = {1, 2, 3, 0};
        for(i = 0; i < 4; ++i)
            self->resources[i].limit = i == 1 ? 2000 : 200;
        for(i = 0; i < 4; ++i) {
            ps2_tribe_resource_records_view_t *target = &self->resources[order[i]];
            if(target->inline_items == NULL ||
               target->inline_capacity < (size_t)target->limit)
                return tribe_error("missing func_29EC20 inline resource storage");
            target->items = target->inline_items;
            target->capacity = target->inline_capacity;
        }
    }
    if(list->count == list->limit)
        return 0;
    if(!valid_resource_records(list))
        return tribe_error("invalid func_29EC20 resource array");
    for(i = 0; i < list->count; ++i)
        if(list->items[i].id == object->id) {
            record = &list->items[i];
            is_new = 0;
            break;
        }
    if(is_new) {
        if(list->count < 0 || list->items == NULL || (size_t)list->count >= list->capacity)
            return tribe_error("invalid func_29EC20 resource insertion index");
        record = &list->items[list->count];
        record->id = object->id;
        record->x = (uint8_t)ps2_func_1233E0(object->x);
        record->y = (uint8_t)ps2_func_1233E0(object->y);
        record->f16 = record->f10 = record->disabled = 0;
        record->resource = (uint8_t)kind;
    }
    if(ps2_func_29F260(self, object, 1, &associated, &distance) < 0)
        return -1;
    if(!(distance <= 255.0f))
        distance = 255.0f;
    record->score = ps2_func_29F9D0(distance);
    record->associated_id = associated;
    record->distance = (uint8_t)ps2_func_1233E0(distance);
    if(is_new)
        record->f0C = -1;
    minimum = ps2_func_123350(distance);
    if(minimum < list->minimum || list->minimum == -1) {
        list->minimum = minimum;
        list->best_id = record->id;
    }
    if(!is_new)
        return 1;
    list->count = (int32_t)((uint32_t)list->count + 1u);
    if(ps2_func_144D20(self->main_ai, &filter, &tc) < 0)
        return -1;
    if(kind == 1 || (kind == 0 && object->master->unit_class != 7))
        return 1;
    if(tc != NULL) {
        if(ps2_func_2690D0(object, tc, &distance) < 0 ||
           ps2_func_2B61F0(self->strategic_numbers, self->strategic_numbers_capacity,
                           kind == 0 ? 87 : 86, &threshold) < 0)
            return -1;
        if(!(distance < (float)threshold))
            return 1;
    }
    if(kind == 2)
        self->f1CC4 = 1;
    else if(kind == 3)
        self->f1CC0 = 1;
    else
        self->f1CBC = 1;
    return 1;
}

static int info_update_owner(ps2_tribe_info_registration_view_t *self,
                            int32_t id, const ps2_object_t *object) {
    ps2_tribe_info_object_record_t *record;
    if(ps2_func_296E80(self, id, &record) < 0)
        return -1;
    if(record != NULL) {
        if(object->owner == NULL)
            return tribe_error("missing InfAI object owner");
        record->owner = (uint8_t)object->owner->number;
    }
    return 1;
}

static int info_refresh_resources(ps2_tribe_info_registration_view_t *self,
                                    int16_t master_id, int adding) {
    switch(master_id) {
    case 109:
        if(ps2_func_29F740(self, 0) < 0 || ps2_func_29F740(self, 1) < 0)
            return -1;
        /* fall through */
    case 584:
        if(ps2_func_29F740(self, 3) < 0 || ps2_func_29F740(self, 2) < 0)
            return -1;
        break;
    case 68:
        if(ps2_func_29F740(self, 0) < 0)
            return -1;
        break;
    case 45:
        if(adding && ps2_func_29F740(self, 0) < 0)
            return -1;
        break;
    case 562:
        if(ps2_func_29F740(self, 1) < 0)
            return -1;
        break;
    default: break;
    }
    return 1;
}

static int info_master_count(ps2_tribe_info_registration_view_t *self,
                                const ps2_object_t *object, int change) {
    int32_t id = object->master->id;
    if(self->master_counts == NULL || id < 0 || (size_t)id >= self->master_counts_capacity)
        return tribe_error("missing InfAI per-master counter binding");
    self->master_counts[id] = (int32_t)((uint32_t)self->master_counts[id] + (uint32_t)change);
    return 1;
}

int ps2_func_29A690(ps2_tribe_info_registration_view_t *self, ps2_object_t *object) {
    int predicate;
    if(object == NULL || object->id < 0)
        return 1;
    if(self == NULL)
        return tribe_error("missing func_29A690 InfAI");
    if(info_update_owner(self, object->id, object) < 0 ||
       ps2_func_144AC0(self->known_objects, object) < 0)
        return -1;
    predicate = ps2_func_297AE0(object);
    if(predicate < 0)
        return -1;
    if(predicate == 1) {
        if(ps2_func_144AC0(self->buildings, object) < 0 ||
           info_refresh_resources(self, object->master->id, 1) < 0)
            return -1;
        if(object->master->id == 50 && ps2_func_29EC20(self, object) < 0)
            return -1;
        self->f1C88 = (int32_t)((uint32_t)self->f1C88 + 1u);
    }
    return info_master_count(self, object, 1);
}

static void ps2_func_299EF0(void) {
    /* The original body is exactly JR RA; NOP. */
}

int ps2_func_29A960(ps2_tribe_info_registration_view_t *self, int32_t id) {
    ps2_object_t *object;
    int predicate;
    if(self == NULL)
        return tribe_error("missing func_29A960 InfAI");
    if(ps2_func_144B70(self->buildings, id) < 0 ||
       ps2_func_144B70(self->known_objects, id) < 0 ||
       ps2_func_144D10(self->main_ai, id, &object) < 0)
        return -1;
    if(object == NULL)
        return 1;
    if(info_update_owner(self, id, object) < 0)
        return -1;
    if(object->master == NULL)
        return tribe_error("missing func_29A960 object master");
    if(info_refresh_resources(self, object->master->id, 0) < 0)
        return -1;
    predicate = ps2_func_297BD0(object);
    if(predicate < 0)
        return -1;
    if(predicate == 1)
        ps2_func_299EF0();
    if(info_master_count(self, object, -1) < 0)
        return -1;
    predicate = ps2_func_297AE0(object);
    if(predicate < 0)
        return -1;
    if(predicate == 1)
        self->f1C88 = (int32_t)((uint32_t)self->f1C88 - 1u);
    return 1;
}

int ps2_func_2A5EA0(ps2_tribe_main_registration_view_t *self, ps2_object_t *object) {
    if(object == NULL)
        return 0;
    if(self == NULL)
        return tribe_error("missing func_2A5EA0 TRIBE MainAI");
    if(ps2_func_2B0D70(self->tactical, object) < 0 ||
       ps2_func_29A690(self->info, object) < 0)
        return -1;
    return ps2_func_144AC0(self->ids, object);
}

int ps2_func_2A5F10(ps2_tribe_main_registration_view_t *self, int32_t object_id) {
    if(self == NULL)
        return tribe_error("missing func_2A5F10 TRIBE MainAI");
    if(ps2_func_2B14C0(self->tactical_removal, object_id) < 0 ||
       ps2_func_284310(self->build, object_id) < 0 ||
       ps2_func_29A960(self->info, object_id) < 0)
        return -1;
    return ps2_func_144B70(self->ids, object_id);
}

int ps2_func_2E14C0(ps2_tribe_player_registration_view_t *self, ps2_object_t *object,
                    uint8_t flag1, uint8_t flag4) {
    int index;
    int16_t original_index;
    if(self == NULL)
        return tribe_error("missing func_2E14C0 TRIBE player view");
    index = ps2_func_2077B0(self->player, object, flag1, flag4);
    if(index < 0 && !ps2_object_player_add_skipped(self->player, index, flag1, flag4))
        return -1;
    original_index = (int16_t)index;
    if(object->master->unit_class == 11)
        return original_index;
    if(self->ai != NULL && object->id >= 0) {
        int32_t skip;
        if(self->ai_add == NULL)
            return tribe_error("missing func_2E14C0 actual AI vt+48");
        if(self->ai_add(self->ai, object) < 0)
            return -1;
        if(self->player->registry == NULL)
            return tribe_error("missing func_2E14C0 player world/mode");
        skip = self->player->registry->mode == 2 || self->player->registry->mode == 3 ? 0 : 1;
        if(self->ai == NULL)
            return tribe_error("missing func_2E14C0 reloaded AI");
        if(ps2_func_283F70(self->ai->build, object, skip) < 0)
            return -1;
    }
    if(object->master->unit_class == 42 || object->master->unit_class == 43)
        if(ps2_func_1ECAE0(self->f26AC, object) == NULL)
            return -1;
    if(object->master->type == 80 && object->master->f1A2 >= 0)
        if(ps2_func_1ECAE0(self->f26B0, object) == NULL)
            return -1;
    return original_index;
}

int ps2_func_2E15D0(ps2_tribe_player_registration_view_t *self, ps2_object_t *object,
                    uint8_t flag1, uint8_t flag4, int16_t index) {
    if(self == NULL || object == NULL)
        return tribe_error("missing func_2E15D0 TRIBE player/object");
    if(self->ai != NULL) {
        if(object->master == NULL)
            return tribe_error("missing func_2E15D0 object master");
        if(object->master->unit_class != 11 && object->id >= 0) {
            if(self->ai_remove == NULL)
                return tribe_error("missing func_2E15D0 actual AI vt+4C");
            if(self->ai_remove(self->ai, object->id) < 0)
                return -1;
        }
    }
    if(ps2_func_207890(self->player, object, flag1, flag4, index) < 0)
        return -1;
    if(object->master->unit_class == 42 || object->master->unit_class == 43)
        if(ps2_func_1ECA30(self->f26AC, object, NULL) < 0)
            return -1;
    if(object->master->type == 80 && object->master->f1A2 >= 0)
        if(ps2_func_1ECA30(self->f26B0, object, NULL) < 0)
            return -1;
    return 1;
}

enum { TASK_CONTINUE = 2 };

static int task_entry305(const ps2_object_task_list_t *self, int32_t index,
                         ps2_object_task_t **task) {
    if(self->tasks == NULL || (size_t)index >= self->capacity || self->tasks[index] == NULL)
        return tribe_error("missing func_305F30 original task entry");
    *task = self->tasks[index];
    return 1;
}

/* First task with f06==code (and f08/f0A filters when not -1); with honour
 * set, kind must be -1 or code. 1 found, 0 none, -1 error. */
static int task_find305(const ps2_object_task_list_t *self, int16_t code, int16_t f08,
                        int16_t f0A, int16_t kind, int honour, ps2_object_task_t **result) {
    ps2_object_task_t *task;
    for(int32_t i = 0, count = self->count; i < count; ++i) {
        if(task_entry305(self, i, &task) < 0)
            return -1;
        if(task->data.f06 != code || (f08 != -1 && task->data.f08 != f08) ||
           (f0A != -1 && task->data.f0A != f0A))
            continue;
        if(!honour || kind == -1 || kind == code) {
            *result = task;
            return 1;
        }
    }
    return 0;
}

static const ps2_object_master_t *master305(const ps2_object_t *object) {
    if(object->master == NULL)
        tribe_error("missing func_305F30 original object master");
    return object->master;
}

static ps2_object_player_t *owner305(const ps2_object_t *object) {
    if(object->owner == NULL)
        tribe_error("missing func_305F30 original object owner");
    return object->owner;
}

static int ally305(const ps2_object_player_t *self, const ps2_object_player_t *other) {
    if(self == NULL || other == NULL)
        return tribe_error("missing func_305F30 original diplomacy owner");
    if(self->vtable == NULL || self->vtable->is_ally == NULL)
        return tribe_error("missing func_305F30 actual player vt+24");
    return self->vtable->is_ally(self, other->number);
}

/* Original0x87/0x7A block: resources[95]==value, actor master0x1C0/0x222,
 * target class, then player vt+20 against the target owner. */
static int siege305(const ps2_object_task_list_t *self, ps2_object_t *actor,
                    ps2_object_t *target, float value, int16_t unit_class,
                    int16_t code, ps2_object_task_t **result) {
    const ps2_object_master_t *m;
    ps2_object_player_t *owner = owner305(actor), *other;
    int status;
    if(owner == NULL)
        return -1;
    if(owner->resources == NULL || owner->resource_count <= 95)
        return tribe_error("missing func_305F30 original owner resource95");
    if(!(value == owner->resources[95]))
        return TASK_CONTINUE;
    if((m = master305(actor)) == NULL)
        return -1;
    if(m->id != 0x1C0 && m->id != 0x222)
        return TASK_CONTINUE;
    if(target == NULL)
        return TASK_CONTINUE;
    if((m = master305(target)) == NULL)
        return -1;
    if(m->unit_class != unit_class)
        return TASK_CONTINUE;
    if((other = owner305(target)) == NULL)
        return -1;
    if(owner->vtable == NULL || owner->vtable->is_enemy == NULL)
        return tribe_error("missing func_305F30 actual player vt+20");
    if((status = owner->vtable->is_enemy(owner, other->number)) <= 0)
        return status < 0 ? -1 : TASK_CONTINUE;
    status = task_find305(self, code, -1, -1, -1, 0, result);
    return status == 0 ? TASK_CONTINUE : status;
}

/* Original garrison block (mode1 or kind3 with a target). */
static int garrison305(const ps2_object_task_list_t *self, ps2_object_t *actor,
                       const ps2_object_master_t *master, ps2_object_t *target,
                       int16_t kind, ps2_object_task_t **result, int *fallback) {
    const ps2_object_master_t *tm, *bm;
    ps2_object_player_t *aowner, *towner;
    ps2_object_t *building;
    ps2_object_task_t *task;
    int status;
    if(actor == NULL)
        return tribe_error("missing func_305F30 original garrison actor");
    aowner = actor->owner;
    towner = target->owner;
    if(towner != aowner) {
        if((status = ally305(aowner, towner)) <= 0)
            return status < 0 ? -1 : TASK_CONTINUE;
        if((status = ally305(towner, aowner)) <= 0)
            return status < 0 ? -1 : TASK_CONTINUE;
    }
    if(towner == NULL)
        return tribe_error("missing func_305F30 original target owner");
    if(towner->number == 0 || target->state != 2)
        return TASK_CONTINUE;
    if((tm = master305(target)) == NULL)
        return -1;
    if(tm->type != 0x50)
        return TASK_CONTINUE;
    if(master == NULL)
        return tribe_error("missing func_305F30 original actor master argument");
    if(master->type != 0x46)
        return TASK_CONTINUE;
    building = target->f130 != NULL ? target->f130 : target;
    if((bm = master305(building)) == NULL)
        return -1;
    if(bm->f01 != 0) {
        for(int32_t i = 0, count = self->count; i < count; ++i) {
            uint8_t mask;
            int16_t work = 0, a2 = 0, a3 = 0;
            if(task_entry305(self, i, &task) < 0)
                return -1;
            if(task->data.f06 != 3 || task->data.f08 != 3 || (kind != -1 && kind != 3))
                continue;
            switch(master->unit_class) {
            case 0x2B: case 0x12: mask = 8; break;
            case 0x3B: case 0x13: case 4: mask = 1; break;
            case 0x24: case 0x39: case 0x2F: case 0xC: mask = 4; break;
            case 0x2C: case 0: case 0x38: case 0x2E: case 0x2D: case 6: case 0x32:
                mask = 2; break;
            default: continue;
            }
            if((bm->f1A8 & mask) == 0)
                continue;
            if(building->vtable == NULL || building->vtable->work_state == NULL)
                return tribe_error("missing func_305F30 actual building vt+36C");
            if(building->vtable->work_state(building, &work, &a2, &a3, NULL, 0) < 0)
                return -1;
            if(work == 0x7C || work == 0x7D)
                return 0;
            *result = task;
            return 1;
        }
    }
    if(kind == -1 && master->unit_class == 4)
        *fallback = 1;
    return TASK_CONTINUE;
}

/* Original carried-resource deposit pairs (v1/a0 in 306574..30662C). */
static void deposit305(int16_t unit_class, int16_t resource, int16_t *a, int16_t *b) {
    *a = *b = -1;
    if(unit_class == 0x15) {
        if(resource == 9 || resource == 0x11)
            *a = 0x2D;
        return;
    }
    switch(resource) {
    case 0: case 0x10: case 0xF: case 0x11: *a = 0x6D; *b = 0x44; break;
    case 3: case 0x38: case 2: *a = 0x6D; *b = 0x248; break;
    case 1: *a = 0x6D; *b = 0x232; break;
    default: break;
    }
}

static int repairable305(const ps2_object_master_t *m) {
    switch(m->unit_class) {
    case 0x14: case 0x15: case 0x16: case 2: case 0xD: case 0x33:
    case 0x35: case 0x36: case 0x37: return 1;
    default: return m->type == 0x50;
    }
}

/* Original monk block; always decides (0 NULL, 1 task, -1 error). */
static int monk305(const ps2_object_task_list_t *self, ps2_object_t *actor,
                   ps2_object_t *target, int16_t kind, ps2_object_task_t **result) {
    const ps2_object_master_t *tm;
    ps2_object_player_t *towner;
    int status;
    if(target != NULL && target->owner != actor->owner && target->state < 3) {
        if((towner = owner305(target)) == NULL)
            return -1;
        if(towner->number > 0) {
            if((status = ally305(actor->owner, towner)) < 0)
                return -1;
            if(status == 0) {
                if((tm = master305(target)) == NULL)
                    return -1;
                switch(tm->unit_class) {
                case 1: case 0x2A: case 0x3A: case 0xE: break;
                default:
                    if(tm->id == 0x32)
                        break;
                    return task_find305(self, 0x68, -1, -1, kind, 1, result);
                }
            }
        }
    }
    if(target != NULL) {
        if((tm = master305(target)) == NULL)
            return -1;
        if(tm->unit_class == 0x2A && (status = task_find305(self, 0x84, -1, -1, kind, 1, result)) != 0)
            return status;
    }
    if(target == NULL)
        return 0;
    if(target->owner != actor->owner && (status = ally305(actor->owner, target->owner)) <= 0)
        return status;
    if((tm = master305(target)) == NULL)
        return -1;
    if(!(target->hitpoints < (float)tm->hitpoints) || target->state >= 3)
        return 0;
    switch(tm->unit_class) {
    case 0x15: case 2: case 0x14: case 0x16: case 0x35: case 0x33: case 0x36:
    case 0xD: case 0x37: case 1: case 0x1B: case 0x34: case 0x27: case 3:
        return 0;
    default:
        return task_find305(self, 0x69, -1, -1, kind, 1, result);
    }
}

int ps2_func_305F30(const ps2_object_task_list_t *self, ps2_object_t *actor,
                    const ps2_object_master_t *master, ps2_object_t *target,
                    int32_t kind, int32_t mode, float x, float y,
                    const ps2_terrain_map_view_t *terrain, ps2_object_task_t **result) {
    const ps2_object_master_t *tm, *am;
    ps2_object_player_t *aowner, *towner;
    ps2_object_task_t *task;
    int16_t k = (int16_t)kind;
    int fallback = 0, status;
    if(self == NULL || result == NULL)
        return tribe_error("missing func_305F30 original task list/result");
    *result = NULL;
    if((mode == 1 || k == 3) && target != NULL) {
        status = garrison305(self, actor, master, target, k, result, &fallback);
        if(status != TASK_CONTINUE)
            return status;
    }
    if(k == 3) {
        if(target == NULL)
            return 0;
        if((tm = master305(target)) == NULL)
            return -1;
        if(tm->unit_class != 0x14)
            return 0;
    }
    if(mode == 2)
        return 0;
    if(target != NULL) {
        if((tm = master305(target)) == NULL)
            return -1;
        if(tm->type == 0x50 && target->f130 != NULL)
            target = target->f130;
    }
    if(actor != NULL && actor->carried_resource == 0x39 && target != NULL && target->state == 2) {
        if((towner = owner305(target)) == NULL || (aowner = owner305(actor)) == NULL ||
           (towner->number == aowner->number && (tm = master305(target)) == NULL))
            return -1;
        if(towner->number == aowner->number && tm->id == 0x6D &&
           (status = task_find305(self, 0x87, -1, -1, -1, 0, result)) != 0)
            return status;
    }
    if(actor != NULL) {
        if((status = siege305(self, actor, target, 2.0f, 4, 0x87, result)) != TASK_CONTINUE)
            return status;
        if((status = siege305(self, actor, target, 3.0f, 3, 0x7A, result)) != TASK_CONTINUE)
            return status;
    }
    if(actor == NULL)
        return tribe_error("missing func_305F30 original actor for carried resource");
    if(actor->carried_resource != -1 && !(actor->carried_amount <= 0.0f) &&
       target != NULL && target->state == 2) {
        int16_t a, b;
        if((towner = owner305(target)) == NULL || (aowner = owner305(actor)) == NULL)
            return -1;
        if(towner->number == aowner->number) {
            if(master == NULL)
                return tribe_error("missing func_305F30 original actor master argument");
            deposit305(master->unit_class, actor->carried_resource, &a, &b);
            if(a != -1 || b != -1) {
                if((tm = master305(target)) == NULL)
                    return -1;
                if(tm->id == a || tm->id == b) {
                    for(int32_t i = 0, count = self->count; i < count; ++i) {
                        int16_t code;
                        if(task_entry305(self, i, &task) < 0)
                            return -1;
                        code = task->data.f06;
                        if(task->data.f14 != actor->carried_resource ||
                           (code != 5 && code != 0x6E && code != 0x6F))
                            continue;
                        if(k == -1 || k == code) {
                            *result = task;
                            return 1;
                        }
                    }
                    return 0;
                }
            }
        }
    }
    if(target != NULL && target->owner == actor->owner) {
        if((tm = master305(target)) == NULL)
            return -1;
        if(tm->type == 0x50 && target->state == 0) {
            int16_t work = 0, a2 = 0, a3 = 0;
            if(target->vtable == NULL || target->vtable->work_state == NULL)
                return tribe_error("missing func_305F30 actual building vt+36C");
            if(target->vtable->work_state(target, &work, &a2, &a3, NULL, 0) < 0)
                return -1;
            if(a3 == 0x64)
                work = 0;
            if(work != 0x7C && work != 0x7D)
                return task_find305(self, 0x65, -1, -1, k, 1, result);
        }
    }
    if(target != NULL) {
        if((tm = master305(target)) == NULL)
            return -1;
        if(tm->id == 0x32) {
            int flag = 0;
            for(int32_t i = 0; i < self->count; ++i) {
                ps2_object_t *current = NULL;
                if(task_entry305(self, i, &task) < 0)
                    return -1;
                if(task->data.f06 != 5 || task->data.f0A != 0x32 || (k != -1 && k != 5))
                    continue;
                if(actor->vtable == NULL || actor->vtable->current_target == NULL)
                    return tribe_error("missing func_305F30 actual actor vt+DC");
                if(actor->vtable->current_target(actor, &current) < 0)
                    return -1;
                flag = 1;
                if(current == target || target->f3A == 0) {
                    *result = task;
                    return 1;
                }
            }
            if(!flag && (am = master305(actor)) == NULL)
                return -1;
            if((flag || am->unit_class == 4) && k == -1)
                return 0;
        }
        towner = target->owner;
        aowner = actor->owner;
        status = 1;
        if(towner != aowner && (status = ally305(aowner, towner)) > 0)
            status = ally305(towner, aowner);
        if(status < 0)
            return -1;
        if(status > 0 && target->state < 3) {
            if((tm = master305(target)) == NULL)
                return -1;
            if(tm->unit_class == 0x14) {
                if((status = task_find305(self, 3, 0x14, -1, k, 1, result)) != 0)
                    return status;
                if(k == 3)
                    return 0;
                if(k == -1)
                    fallback = 1;
            }
        }
        if(target->state < 3) {
            if((tm = master305(target)) == NULL)
                return -1;
            if(tm->id == 0x2D || tm->id == 0x54)
                for(int32_t i = 0, count = self->count; i < count; ++i) {
                    if(task_entry305(self, i, &task) < 0)
                        return -1;
                    if(task->data.f06 != 0x6F ||
                       (task->data.f0A != tm->id && task->data.f08 != tm->unit_class))
                        continue;
                    if(k == -1 || k == 0x6F) {
                        *result = task;
                        return 1;
                    }
                }
        }
        status = 1;
        if(target->owner != actor->owner) {
            if((towner = owner305(target)) == NULL)
                return -1;
            if(towner->number != 0 && (status = ally305(actor->owner, towner)) < 0)
                return -1;
        }
        if(status > 0) {
            if((tm = master305(target)) == NULL)
                return -1;
            if(repairable305(tm) && target->hitpoints < (float)tm->hitpoints && target->state < 3)
                for(int32_t i = 0, count = self->count; i < count; ++i) {
                    if(task_entry305(self, i, &task) < 0)
                        return -1;
                    if(task->data.f06 != 0x6A || (task->data.f08 != -1 && task->data.f08 != 0))
                        continue;
                    if(k == -1 || k == 0x6A) {
                        *result = task;
                        return 1;
                    }
                }
        }
    }
    if(fallback)
        return 0;
    if(master == NULL)
        return tribe_error("missing func_305F30 original actor master argument");
    if(master->unit_class == 0x12)
        return monk305(self, actor, target, k, result);
    if(master->unit_class == 0x35 && target != NULL && target->owner != actor->owner &&
       target->state < 3) {
        if((towner = owner305(target)) == NULL)
            return -1;
        if(towner->number > 0) {
            if((status = ally305(actor->owner, towner)) < 0)
                return -1;
            if(status == 0) {
                if((tm = master305(target)) == NULL)
                    return -1;
                if(tm->unit_class == 2 || (tm->unit_class >= 0x14 && tm->unit_class <= 0x16) ||
                   tm->unit_class == 0x35)
                    return task_find305(self, 0x68, -1, -1, k, 1, result);
            }
        }
    }
    if(target != NULL && target->state < 3) {
        status = 1;
        if(target->owner != actor->owner) {
            if((status = ally305(actor->owner, target->owner)) < 0)
                return -1;
            if(status == 0 && (tm = master305(target)) == NULL)
                return -1;
        }
        if(status > 0 || tm->unit_class == 1)
            for(int32_t i = 0, count = self->count; i < count; ++i) {
                if(task_entry305(self, i, &task) < 0)
                    return -1;
                if(task->data.f06 != 0xD)
                    continue;
                if(k != 0xD)
                    return 0;
                *result = task;
                return 1;
            }
    }
    if(target != NULL) {
        if((tm = master305(target)) == NULL)
            return -1;
        if(tm->id == 0x252) {
            if((am = master305(actor)) == NULL)
                return -1;
            if(am->unit_class == 4)
                return task_find305(self, 0x6E, -1, 0x252, k, 1, result);
        }
    }
    return ps2_func_2CC2A0(self, actor, master, target, -1, 0, x, y, terrain, result);
}

static int tribe_tracker_update(ps2_object_t *self,
                                const ps2_tribe_master_change_view_t *view,
                                int32_t id, int add) {
    int32_t x = ps2_func_123350(self->x);
    int32_t y = ps2_func_123350(self->y);
    if(self->owner == NULL || self->master == NULL)
        return tribe_error("195130 missing owner/master for tracker update");
    uint32_t mask = self->fF4;
    return ps2_func_3278E0(view->tracker, view->world, id, self->owner->number,
                           x, y, self->fC7, self->master->unit_class,
                           add ? 0u : mask, add ? mask : 0u, self->fD0,
                           sizeof(self->fD0) / sizeof(self->fD0[0])) < 0 ? -1 : 1;
}

int ps2_func_195130(ps2_object_t *self, const ps2_object_master_t *master,
                    const ps2_tribe_master_change_view_t *view) {
    if(self == NULL || view == NULL)
        return tribe_error("195130 missing unit or view");
    int32_t id = self->id;
    if(id >= 0 && tribe_tracker_update(self, view, id, 0) < 0)
        return -1;
    if(view->base_change_master == NULL)
        return tribe_error("195130 missing base master change 139DE0");
    if(view->base_change_master(self, master, view->base_view) < 0)
        return -1;
    id = self->id;
    if(id >= 0 && tribe_tracker_update(self, view, id, 1) < 0)
        return -1;
    return 1;
}
