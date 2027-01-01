#include "ps2_action_k6A.h"

#include <stdio.h>
#include <string.h>

#include "ps2_combat.h"
#include "ps2_math.h"
#include "ps2_spatial.h"
#include "ps2_tribe.h"
#include "ps2_visibility.h"

static int k6_error(const char *message) {
    fprintf(stderr, "ps2 action k6A/6B: %s\n", message);
    return -1;
}

static float k6_f2C(const ps2_action_state_t *self) {
    float value;
    memcpy(&value, &self->f2C, sizeof value);
    return value;
}

static void k6_set_f2C(ps2_action_state_t *self, float value) {
    memcpy(&self->f2C, &value, sizeof value);
}

static int k6_state(ps2_action_state_t *self, int32_t state, const ps2_action_queue_view_t *queue) {
    if(self->methods == NULL || self->methods->set_state == NULL)
        return k6_error("missing action vt+64");
    return self->methods->set_state(self, state, queue) < 0 ? -1 : 1;
}

static int k6_target(ps2_action_state_t *self, ps2_object_t *target) {
    if(self->methods == NULL || self->methods->set_target == NULL)
        return k6_error("missing action vt+5C");
    return self->methods->set_target(self, target) < 0 ? -1 : 1;
}

/* action+08 -> player+B98 world, as read by the original bodies. */
static const ps2_object_registry_t *k6_world(const ps2_action_state_t *self) {
    const ps2_object_registry_t *world;
    if(self->owner == NULL || self->owner->owner == NULL)
        return NULL;
    world = self->owner->owner->registry;
    if(world == NULL || world->capacity <= 0 ||
       world->capacity > PS2_OBJECT_REGISTRY_CAPACITY)
        return NULL;
    return world;
}

static int k6_missing(const ps2_action_state_t *self, int32_t id) {
    const ps2_object_registry_t *world = k6_world(self);
    if(world == NULL)
        return k6_error("missing owner player world");
    return ps2_func_332E60(world, id) == NULL;
}

static int k6_children_18(ps2_action_state_t *self, const ps2_action_queue_view_t *queue,
                          uint8_t *result) {
    int r;
    if(self->children == NULL || queue == NULL || queue->update_list_18 == NULL)
        return k6_error("missing child-list vt+18");
    r = queue->update_list_18(self->children, queue);
    if(r < 0)
        return -1;
    *result = (uint8_t)r;
    return 1;
}

static int k6_step(const float *step, float *out) {
    if(step == NULL)
        return k6_error("missing owner world+AC step");
    *out = *step;
    return 1;
}

/* Retire the target and return to state1; the original then returns0. */
static int k6A_retire(ps2_action_state_t *self, const ps2_action_k6A_view_t *view) {
    if(k6_target(self, NULL) < 0 || k6_state(self, 1, view->queue) < 0)
        return -1;
    return 0;
}

/* 2690D0(owner, target) - 2.0, stored to the original gp-71D8 global. */
static int k6A_gap(ps2_action_state_t *self, const ps2_action_k6A_view_t *view, float *gap) {
    float distance;
    if(ps2_func_2690D0(self->owner, self->target, &distance) < 0)
        return -1;
    distance = distance - 2.0f;
    if(view->distance_4E35E8 == NULL)
        return k6_error("missing original gp-71D8 global");
    *view->distance_4E35E8 = distance;
    *gap = distance;
    return 1;
}

static const float K6A_NEAR = 0.1f; /* gp-7F0C */

static int k6A_work(ps2_action_state_t *self, const ps2_action_k6A_view_t *view) {
    ps2_object_t *target = self->target, *owner = self->owner;
    float amount, step;
    int32_t result = 0;
    uint8_t type;
    if(self->command == NULL || owner == NULL || owner->master == NULL ||
       k6_world(self) == NULL)
        return k6_error("missing kind6A work-rate state");
    if(k6_step(view->world_step, &step) < 0)
        return -1;
    amount = step * (owner->master->fD4 * self->command->data.f1C);
    if(target != NULL) {
        ps2_object_t *resolved;
        float workers;
        if(ps2_func_347BD0(self, view->game_world, &resolved) < 0)
            return -1;
        if(resolved == NULL)
            return k6_error("347BD0 resolved no worker-count object");
        workers = (float)resolved->f119;
        if(!(workers <= 1.0f)) {
            float factor = workers - 1.0f;
            factor = 0.5f * factor;
            factor = 1.0f + factor;
            factor = factor / workers;
            amount = amount * factor;
        }
    }
    target = self->target;
    if(target == NULL || target->master == NULL)
        return k6_error("missing kind6A work target/master");
    type = target->master->type;
    if(type == 0x46 || type == 0x50) {
        if(self->owner == NULL || view->target_vt370 == NULL)
            return k6_error("missing target vt+370");
        if(view->target_vt370(target, self->owner->owner, 1, amount, &result) < 0)
            return -1;
    } else {
        if(view->target_vt98 == NULL)
            return k6_error("missing target vt+98");
        if(view->target_vt98(target, amount, &result) < 0)
            return -1;
    }
    switch(result & 0xFF) {
    case 1:
        return k6_state(self, 1, view->queue) < 0 ? -1 : 0;
    case 2:
        owner = self->owner;
        if(owner == NULL || owner->vtable == NULL || owner->vtable->notify_event == NULL)
            return k6_error("missing owner vt+168");
        if(owner->vtable->notify_event(owner, owner->id, owner->id, 0x1FB, 0x26A, 0, 0) < 0)
            return -1;
        owner = self->owner;
        if(owner == NULL || owner->owner == NULL || self->target == NULL)
            return k6_error("missing game vt+44 owner player/target");
        if(view->game_vt44 == NULL)
            return k6_error("missing game vt+44");
        if(view->game_vt44(view->game, 0x6B, owner->owner->number, self->target->id, 0, 0) < 0)
            return -1;
        return k6_state(self, 2, view->queue) < 0 ? -1 : 0;
    default:
        return 0;
    }
}

int ps2_func_360700(ps2_action_state_t *self, const ps2_action_k6A_view_t *view) {
    ps2_object_t *target;
    uint8_t result;
    float gap;
    int r;
    if(self == NULL || view == NULL)
        return k6_error("invalid func_360700 action/view");
    if(self->target_id != -1) {
        if((r = k6_missing(self, self->target_id)) < 0)
            return -1;
        if(r)
            return k6A_retire(self, view);
    }
    if(self->secondary_id != -1) {
        if((r = k6_missing(self, self->secondary_id)) < 0)
            return -1;
        if(r) {
            if(self->methods == NULL || self->methods->set_secondary == NULL)
                return k6_error("missing action vt+60");
            if(self->methods->set_secondary(self, NULL) < 0)
                return -1;
        }
    }
    target = self->target;
    if(target != NULL && (target->state != 2 || target->hitpoints < 0.5f))
        return k6A_retire(self, view);
    if(target != NULL) {
        ps2_object_player_t *player;
        if(self->owner == NULL || self->owner->owner == NULL || target->owner == NULL)
            return k6_error("missing vt+24 players");
        player = self->owner->owner;
        if(player->vtable == NULL || player->vtable->is_ally == NULL)
            return k6_error("missing player vt+24");
        if((r = player->vtable->is_ally(player, target->owner->number)) < 0)
            return -1;
        if(r == 0) {
            if(self->target == NULL || self->target->owner == NULL)
                return k6_error("missing target player after vt+24");
            if(self->target->owner->number != 0)
                return k6A_retire(self, view);
        }
    }
    switch(self->f0C) {
    case 0x0D: {
        ps2_object_t *owner = self->owner;
        if(owner == NULL || owner->vtable == NULL || owner->vtable->notify_event == NULL)
            return k6_error("missing owner vt+168");
        if(owner->vtable->notify_event(owner, owner->id, owner->id, 0x1F9, 0x26A, 0, 0) < 0)
            return -1;
        return k6_state(self, 2, view->queue) < 0 ? -1 : 3;
    }
    case 0x01:
        return 1;
    case 0x02:
        return 0;
    case 0x0A:
        if(self->target == NULL)
            return 0;
        {
            float step, value;
            if(k6_world(self) == NULL || k6_step(view->world_step, &step) < 0)
                return k6_error("missing owner world step");
            value = k6_f2C(self) - step;
            k6_set_f2C(self, value);
            if(!(value <= 0.0f))
                return 0;
        }
        if(k6A_gap(self, view, &gap) < 0)
            return -1;
        if(gap <= K6A_NEAR)
            return k6_state(self, 6, view->queue) < 0 ? -1 : 0;
        k6_set_f2C(self, 1.0f);
        return 0;
    case 0x07:
        target = self->target;
        if(target == NULL)
            return k6_state(self, 1, view->queue) < 0 ? -1 : 0;
        if(target->x == self->x && self->y == target->y)
            return k6A_work(self, view);
        if(k6A_gap(self, view, &gap) < 0)
            return -1;
        if(!(gap <= K6A_NEAR))
            return k6_state(self, 4, view->queue) < 0 ? -1 : 0;
        self->x = self->target->x;
        self->y = self->target->y;
        self->z = self->target->z;
        return 0;
    case 0x06: {
        int32_t ready = 0;
        target = self->target;
        if(target == NULL)
            return k6_state(self, 1, view->queue) < 0 ? -1 : 0;
        if(self->owner == NULL || view->owner_vt2E4 == NULL)
            return k6_error("missing owner vt+2E4");
        if(view->owner_vt2E4(self->owner, target, 0.0f, 0.0f, &ready) < 0)
            return -1;
        if(ready != 0)
            return k6_state(self, 7, view->queue) < 0 ? -1 : 0;
        return 0;
    }
    case 0x04:
        if(k6_children_18(self, view->queue, &result) < 0)
            return -1;
        switch(result) {
        case 1: case 2: case 3:
            if(k6A_gap(self, view, &gap) < 0)
                return -1;
            return k6_state(self, gap <= K6A_NEAR ? 6 : 0xA, view->queue) < 0 ? -1 : 0;
        case 4: case 5:
            return k6A_retire(self, view);
        default:
            return 0;
        }
    case 0x0B:
        if(k6_children_18(self, view->queue, &result) < 0)
            return -1;
        switch(result) {
        case 1: case 2: case 3: case 5:
            return k6_state(self, 1, view->queue) < 0 ? -1 : 0;
        case 4:
            if(k6_target(self, NULL) < 0)
                return -1;
            return k6_state(self, 0xB, view->queue) < 0 ? -1 : 0;
        default:
            return 0;
        }
    default:
        return 0;
    }
}

int ps2_func_360E20(ps2_action_state_t *self, const ps2_action_queue_view_t *view) {
    if(self == NULL)
        return k6_error("invalid func_360E20 action");
    return k6_state(self, 2, view) < 0 ? -1 : 1;
}

int ps2_func_360EB0(ps2_action_state_t *self, ps2_object_t *target, float x, float y,
                    float z, const ps2_action_k6A_view_t *view) {
    if(self == NULL || view == NULL)
        return k6_error("invalid func_360EB0 action/view");
    if(target == NULL) {
        self->x = x; self->y = y; self->z = z;
        if(k6_target(self, NULL) < 0 || k6_state(self, 0xB, view->queue) < 0)
            return -1;
        return 1;
    }
    if(target == self->target && (self->f0C == 4 || self->f0C == 6))
        return 1;
    if(k6_target(self, target) < 0)
        return -1;
    self->x = target->x; self->y = target->y; self->z = target->z;
    if(ps2_func_360FA0(self, view) < 0 || k6_state(self, 4, view->queue) < 0)
        return -1;
    return 1;
}

static int k6A_action_state(ps2_object_t *object, uint8_t *state) {
    if(object == NULL || object->vtable == NULL || object->vtable->get_action_state == NULL)
        return k6_error("missing object vt+14C");
    return object->vtable->get_action_state(object, state) < 0 ? -1 : 1;
}

static int k6A_head_action(const ps2_action_state_t *self, ps2_action_state_t **action) {
    if(self->target == NULL || self->target->fCC == NULL)
        return k6_error("missing target action list for139860");
    *action = ps2_func_139860(self->target->fCC);
    if(*action == NULL)
        return k6_error("13C430/13C440 on an empty target action list");
    return 1;
}

int ps2_func_360FA0(ps2_action_state_t *self, const ps2_action_k6A_view_t *view) {
    ps2_object_t **items, *owner;
    int16_t unit_class;
    int32_t from[2], to[2], out[2] = {0, 0}, result = 0;
    if(self == NULL || view == NULL || self->target == NULL || self->target->master == NULL)
        return k6_error("invalid func_360FA0 action/target");
    unit_class = self->target->master->unit_class;
    if(!(unit_class == 0x14 || unit_class == 0x15 || unit_class == 0x16 || unit_class == 2 ||
         unit_class == 0x35))
        return 1;
    if(self->owner == NULL || self->owner->owner == NULL)
        return k6_error("missing func_360FA0 owner player");
    items = self->owner->owner->objects.items;
    for(int32_t i = 0; i < self->owner->owner->objects.count; ++i) {
        ps2_object_t *item, *current = NULL;
        uint8_t state;
        if(items == NULL || (item = items[i]) == NULL)
            return k6_error("missing func_360FA0 player object");
        if(item == self->owner)
            continue;
        if(item->master == NULL)
            return k6_error("missing func_360FA0 object master");
        if(item->master->id != 0x9C)
            continue;
        if(item->vtable == NULL || item->vtable->current_target == NULL)
            return k6_error("missing object vt+DC");
        if(item->vtable->current_target(item, &current) < 0)
            return -1;
        if(current != self->target)
            continue;
        if(k6A_action_state(item, &state) < 0)
            return -1;
        if(state == 2)
            continue;
        if(k6A_action_state(self->target, &state) < 0)
            return -1;
        if(state == 0xB) {
            ps2_action_state_t *action;
            if(k6A_head_action(self, &action) < 0)
                return -1;
            self->x = action->x;
            if(k6A_head_action(self, &action) < 0)
                return -1;
            self->y = action->y;
        } else {
            self->x = self->target->x;
            self->y = self->target->y;
        }
        return 1;
    }
    owner = self->owner;
    from[0] = ps2_func_123350(owner->x);
    from[1] = ps2_func_123350(self->owner->y);
    to[0] = ps2_func_123350(self->target->x);
    to[1] = ps2_func_123350(self->target->y);
    if(view->owner_vt1D4 == NULL)
        return k6_error("missing owner vt+1D4");
    if(view->owner_vt1D4(self->owner, from, to, out, 2, 2, 1, &result) < 0)
        return -1;
    if(result != 1)
        return 1;
    self->x = 0.5f + (float)out[0];
    self->y = 0.5f + (float)out[1];
    if(self->target == NULL || view->target_vt17C == NULL)
        return k6_error("missing target vt+17C");
    if(view->target_vt17C(self->target, 1, 0, self->x, self->y, self->target->z, 0.0f) < 0)
        return -1;
    if(self->target == NULL)
        return k6_error("missing target after vt+17C");
    self->f64 = (self->f64 & ~0xFFu) | self->target->fC5;
    return 1;
}

/* ---- kind0x6B ---- */

int ps2_func_352000(ps2_action_state_t *self, const ps2_action_queue_view_t *view) {
    int r;
    if(self == NULL)
        return k6_error("invalid func_352000 action");
    if((r = ps2_func_139720(self->children)) < 0)
        return -1;
    if(r) {
        if(ps2_func_138D10(self->children, view) < 0)
            return -1;
        self->x = self->y = self->z = -1.0f;
        if(k6_target(self, NULL) < 0)
            return -1;
    }
    return k6_state(self, 6, view) < 0 ? -1 : 1;
}

int ps2_func_352110(ps2_action_state_t *self, ps2_object_t *target, float x, float y,
                    float z, const ps2_action_queue_view_t *view) {
    if(self == NULL)
        return k6_error("invalid func_352110 action");
    if(target != NULL) {
        if(k6_target(self, target) < 0 || k6_state(self, 5, view) < 0)
            return -1;
        return 1;
    }
    if(k6_target(self, NULL) < 0)
        return -1;
    self->x = x; self->y = y; self->z = z;
    return k6_state(self, 4, view) < 0 ? -1 : 1;
}

int ps2_func_351C80(ps2_action_state_t *self, ps2_object_player_t *player,
                    const ps2_action_k6B_view_t *view) {
    if(self == NULL || view == NULL)
        return k6_error("invalid func_351C80 action/view");
    return ps2_func_351C90(self, self->owner, player, 1, view) < 0 ? -1 : 1;
}

enum { K6B_SLOTS = 12 }; /* original stack arrays sp+110/sp+140 */

static int k6B_tile(const ps2_object_registry_t *world, int32_t x, int32_t y,
                    unsigned *count, ps2_object_t ***objects) {
    const ps2_scn_map_t *map = world->map;
    int32_t index;
    if(map == NULL || map->tiles == NULL || x < 0 || y < 0 || x >= map->width ||
       y >= map->height)
        return k6_error("invalid func_351700 tile");
    index = y * map->width + x;
    *count = map->tiles[index].f0D;
    *objects = NULL;
    if(*count != 0) {
        if(world->map_objects == NULL || world->map_objects->map != map ||
           world->map_objects->items == NULL || world->map_objects->items[index] == NULL)
            return k6_error("missing func_351700 tile object sidecar");
        *objects = world->map_objects->items[index];
    }
    return 1;
}

static int k6B_player(const ps2_object_registry_t *world, int32_t index,
                      ps2_object_player_t **player) {
    if(world->players == NULL || index < 0 || (size_t)index >= world->player_count)
        return k6_error("func_351700 player index outside world+54");
    *player = world->players[index];
    return 1;
}

int ps2_func_351C90(ps2_action_state_t *self, ps2_object_t *object,
                    ps2_object_player_t *player, int32_t flag,
                    const ps2_action_k6B_view_t *view) {
    const ps2_object_registry_t *world;
    ps2_object_player_t *active = NULL;
    int32_t x0, y0, x1, y1, x, y;
    if(self == NULL || object == NULL || player == NULL || view == NULL ||
       object->master == NULL || view->owner_vtB8 == NULL || view->owner_vt58 == NULL ||
       view->game_panel_38 == NULL || view->game_panel_3C == NULL ||
       view->flare_31A160 == NULL || view->play_sound_25D060 == NULL ||
       view->notify_3074B0 == NULL || view->message_252D40 == NULL)
        return k6_error("invalid func_351C90 action/object/player/view");
    if(view->owner_vtB8(object) < 0 || view->owner_vt58(object, player) < 0)
        return -1;
    /* 202B10 only reads the player's first word, nonzero for a live player.
     * 297390 registers the object in the AI section at player+1B6C. */
    if(player->ai_exploration != NULL)
        return k6_error("func_351C90 AI 297390 not ported");
    if(ps2_func_186010(view->game_world, &active) < 0)
        return -1;
    if(active == player) {
        void *panel = view->game_panel_38(view->game);
        if(panel != NULL)
            (void)view->flare_31A160(panel, object->id, 0x5DC, 2, 4);
        if(flag != 0 && object->master->id == 0x252) {
            view->play_sound_25D060(0x4029);
            panel = view->game_panel_3C(view->game);
            if(panel != NULL)
                (void)view->notify_3074B0(panel, object, 1);
            (void)view->message_252D40(view->game, -1, 1, player->number);
        }
    }
    if(object->master->id != 0x252)
        return 1;
    if(object->owner == NULL)
        return k6_error("missing func_351C90 object owner");
    {
        ps2_object_t *found = NULL;
        if(ps2_func_1EC080(&object->owner->objects, 0x6D, 0x44, 1, 2, NULL, object->x,
                           object->y, &found) < 0)
            return -1;
        if(found != NULL) {
            if(object->vtable == NULL || object->vtable->default_order == NULL)
                return k6_error("missing func_351C90 object vt+B0");
            if(object->vtable->default_order(object, found, found->x, found->y, found->z,
                                             view->queue) < 0)
                return -1;
        }
    }
    if(object->owner->registry == NULL || object->owner->registry->map == NULL)
        return k6_error("missing func_351C90 owner world/map");
    world = object->owner->registry;
    x0 = ps2_func_123350(object->x) - 3;
    x1 = ps2_func_123350(object->x) + 3;
    y0 = ps2_func_123350(object->y) - 3;
    y1 = ps2_func_123350(object->y) + 3;
    if(x0 < 0)
        x0 = 0;
    if(y0 < 0)
        y0 = 0;
    if(!(x1 < world->map->width))
        x1 = world->map->width - 1;
    if(!(y1 < world->map->height))
        y1 = world->map->height - 1;
    for(x = x0; x <= x1; ++x) {
        for(y = y0; y <= y1; ++y) {
            unsigned i = 0, count;
            ps2_object_t **objects;
            if(object->owner == NULL)
                return k6_error("missing func_351C90 owner visibility");
            if((ps2_func_1378C0(object->owner->visibility, x, y) & 0xFF) != 0x0F)
                continue;
            for(;;) {
                ps2_object_t *other;
                if(k6B_tile(world, x, y, &count, &objects) < 0)
                    return -1;
                if(i >= count)
                    break;
                other = objects[i++];
                if(other == NULL || other->master == NULL || other->owner == NULL)
                    return k6_error("missing func_351C90 tile object/master/owner");
                if(other->master->id == 0x252 && other->owner->number == 0 &&
                   other->state == 2 &&
                   ps2_func_351C90(self, other, player, 0, view) < 0)
                    return -1;
            }
        }
    }
    return 1;
}

int ps2_func_351700(const ps2_action_state_t *self, ps2_object_player_t **player) {
    const ps2_object_registry_t *world;
    ps2_object_t *owner;
    int32_t counts[K6B_SLOTS] = {0}, own, players, found_own = 0, special = 0;
    float distances[K6B_SLOTS];
    int16_t x0, y0, x1, y1, active;
    int32_t last;
    if(player == NULL)
        return k6_error("missing func_351700 output");
    *player = NULL;
    if(self == NULL || (owner = self->owner) == NULL || owner->owner == NULL ||
       (world = owner->owner->registry) == NULL || world->map == NULL)
        return k6_error("invalid func_351700 owner/world/map");
    x0 = (int16_t)(ps2_func_123350(owner->x) - 3);
    y0 = (int16_t)(ps2_func_123350(owner->y) - 3);
    x1 = (int16_t)(ps2_func_123350(owner->x) + 3);
    y1 = (int16_t)(ps2_func_123350(owner->y) + 3);
    own = owner->owner->number;
    players = (int16_t)world->player_count;
    if((size_t)players != world->player_count || players > K6B_SLOTS)
        return k6_error("func_351700 player count exceeds original stack arrays");
    for(int32_t i = 0; i < K6B_SLOTS; ++i)
        distances[i] = 999.0f;
    if(x0 < 0)
        x0 = 0;
    if(y0 < 0)
        y0 = 0;
    if(!(x1 < world->map->width))
        x1 = (int16_t)((int16_t)world->map->width - 1);
    if(!(y1 < world->map->height))
        y1 = (int16_t)((int16_t)world->map->height - 1);
    for(int16_t y = y0; y <= y1; ++y) {
        for(int16_t x = x0; x <= x1; ++x) {
            unsigned count;
            ps2_object_t **objects;
            if(k6B_tile(world, x, y, &count, &objects) < 0)
                return -1;
            for(unsigned i = 0; i < count; ++i) {
                ps2_object_t *object = objects[i];
                ps2_object_player_t *other;
                int32_t number, flag = 0;
                int16_t unit_class;
                float distance;
                if(object == NULL || (other = object->owner) == NULL || object->master == NULL)
                    return k6_error("missing func_351700 tile object/player/master");
                number = other->number;
                if(number == 0)
                    continue;
                unit_class = object->master->unit_class;
                if(unit_class == 1 || unit_class == 0x2A || unit_class == 0xB ||
                   unit_class == 0xE || unit_class == 0x1E || unit_class == 0x3A ||
                   unit_class == 3 || unit_class == 0x34 || unit_class == 0x1B ||
                   unit_class == 0x27 || unit_class == 0x31 || unit_class == 0x25)
                    continue;
                if(object->state != 2)
                    continue;
                if(self->owner == NULL || self->owner->master == NULL)
                    return k6_error("missing func_351700 owner master");
                if(self->owner->master->id == 0x252) {
                    if(other->resources == NULL || other->resource_count <= 97)
                        return k6_error("missing func_351700 player resource97");
                    if(!(other->resources[97] <= 0.0f))
                        flag = 1;
                }
                if(number == own) {
                    if(flag)
                        return 1;
                    found_own = 1;
                }
                /* Only slots below world+50 are initialized by the original. */
                if(number < 0 || number >= players)
                    return k6_error("func_351700 player number outside initialized slots");
                counts[number] += 1;
                if(flag) {
                    counts[number] += 100;
                    special = 1;
                }
                if(ps2_func_2690D0(object, self->owner, &distance) < 0)
                    return -1;
                if(distance < distances[number])
                    distances[number] = distance;
            }
        }
    }
    if(found_own && !special)
        return 1;
    active = 0;
    last = -1;
    for(int32_t i = 1; i < players; ++i) {
        if(counts[i] > 0) {
            active = (int16_t)(active + 1);
            last = i;
        }
    }
    if(active == 0)
        return 1;
    if(active == 1) {
        if(last > 0)
            return k6B_player(world, last, player);
        return 1;
    }
    if(!special) {
        float best = 999.0f;
        int32_t chosen = -1;
        for(int32_t i = 1; i < players; ++i) {
            if(distances[i] < best) {
                best = distances[i];
                chosen = i;
            }
        }
        return chosen > 0 ? k6B_player(world, chosen, player) : 1;
    }
    {
        int32_t best = 0, chosen = -1;
        for(int32_t i = 1; i < players; ++i) {
            if(best < counts[i]) {
                best = counts[i];
                chosen = i;
            }
        }
        return chosen > 0 ? k6B_player(world, chosen, player) : 1;
    }
}

int ps2_func_351270(ps2_action_state_t *self, int32_t mode,
                    const ps2_action_queue_view_t *queue) {
    if(self == NULL || queue == NULL)
        return k6_error("invalid func_351270 action/view");
    if(mode == 0)
        return 1;
    if(self->target != NULL)
        return k6_state(self, 5, queue);
    return k6_state(self, self->x == -1.0f || self->y == -1.0f ? 6 : 4, queue);
}

int ps2_func_351310(ps2_action_state_t *self, int32_t state,
                    const ps2_action_queue_view_t *queue) {
    ps2_object_t *owner, *target;
    ps2_action_state_t *child;
    const struct ps2_graphic *graphic;
    int rc;
    if(self == NULL || queue == NULL)
        return k6_error("invalid func_351310 action/view");
    self->f0C = (uint8_t)state;
    owner = self->owner;
    if(state == 0xA) {
        if(owner != NULL && owner->owner == NULL)
            return k6_error("missing herdable owner player");
        k6_set_f2C(self, owner == NULL || owner->owner->number != 0 ? 1.0f : 0.5f);
        return 1;
    }
    if(state != 4 && state != 5)
        return 1;
    if(owner == NULL || owner->master == NULL || self->command == NULL ||
       queue->actions == NULL)
        return k6_error("missing herdable owner, task or child pool");
    if(ps2_func_138D10(self->children, queue) < 0)
        return -1;
    target = self->target;
    if(state == 5) {
        if(target == NULL || target->master == NULL)
            return k6_error("missing herdable move target/master");
        self->x = target->x; self->y = target->y; self->z = target->z;
    }
    child = ps2_func_366C30(queue->actions);
    if(child == NULL) {
        self->x = self->y = self->z = -1.0f;
        return k6_target(self, NULL);
    }
    graphic = self->command->graphics[0];
    if(state == 5) {
        float range = owner->master->id == 0x252 && target->master->type == 0x50 ? 1.0f : 0.0f;
        rc = ps2_func_34FB10(child, owner, target, graphic, range, queue);
    } else {
        rc = ps2_func_34FA60(child, owner, graphic, self->x, self->y, self->z,
                             0.0f, queue);
    }
    if(rc < 0 || ps2_func_139430(self->children, child, queue) < 0)
        return -1;
    return k6_state(self, 6, queue);
}

int ps2_func_351530(ps2_action_state_t *self, const ps2_action_k6B_view_t *view) {
    int r;
    if(self == NULL || view == NULL)
        return k6_error("invalid func_351530 action/view");
    if((r = ps2_func_139720(self->children)) < 0)
        return -1;
    if(r) {
        uint8_t result;
        if(k6_children_18(self, view->queue, &result) < 0)
            return -1;
        if(result >= 1 && result <= 5) {
            if(ps2_func_138D10(self->children, view->queue) < 0)
                return -1;
            self->x = self->y = self->z = -1.0f;
            if(k6_target(self, NULL) < 0)
                return -1;
        }
    }
    switch(self->f0C) {
    case 0x01:
        return 1;
    case 0x64: {
        ps2_object_t *owner = self->owner;
        ps2_object_player_t *gaia;
        if(owner == NULL || view->owner_vtB8 == NULL)
            return k6_error("missing owner vt+B8");
        if(owner->owner == NULL || owner->owner->registry == NULL)
            return k6_error("missing owner world for vt+58");
        if(k6B_player(owner->owner->registry, 0, &gaia) < 0)
            return -1;
        if(view->owner_vt58 == NULL)
            return k6_error("missing owner vt+58");
        /* The original sets the state last, but vt+B8 empties the list of the
         * owner and with it this action. Nothing in between looks at it. */
        if(k6_state(self, 6, view->queue) < 0 || view->owner_vtB8(owner) < 0 ||
           view->owner_vt58(owner, gaia) < 0)
            return -1;
        return 0;
    }
    case 0x06: {
        ps2_object_player_t *player;
        if(ps2_func_351700(self, &player) < 0)
            return -1;
        if(player != NULL) {
            if(ps2_func_138D10(self->children, view->queue) < 0 ||
               ps2_func_351C80(self, player, view) < 0)
                return -1;
            return 0;
        }
        return k6_state(self, 0xA, view->queue) < 0 ? -1 : 0;
    }
    case 0x0A: {
        float step, value;
        if(k6_world(self) == NULL || k6_step(view->world_step, &step) < 0)
            return k6_error("missing owner world step");
        value = k6_f2C(self) - step;
        k6_set_f2C(self, value);
        /* Soft-float 1234E0/100140: fp-bit compare, NaN is not <= 0. */
        if((double)value <= 0.0)
            return k6_state(self, 6, view->queue) < 0 ? -1 : 0;
        return 0;
    }
    default:
        return 0;
    }
}
