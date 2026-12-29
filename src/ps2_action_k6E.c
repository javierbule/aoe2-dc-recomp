#include "ps2_action_k6E.h"
#include "ps2_action_factory.h"
#include "ps2_action_gather.h"
#include "ps2_math.h"
#include "ps2_spatial.h"
#include "ps2_tribe.h"
#include "ps2_visibility.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int k6e_error(const char *message) {
    fprintf(stderr, "ps2 action k6E: %s\n", message);
    return -1;
}

static float k6e_timer(const ps2_action_state_t *self) {
    float value;
    memcpy(&value, &self->f2C, sizeof value);
    return value;
}

static void k6e_set_timer(ps2_action_state_t *self, float value) {
    memcpy(&self->f2C, &value, sizeof value);
}

static int k6e_target(ps2_action_state_t *self, ps2_object_t *target, int secondary) {
    int (*method)(ps2_action_state_t *, ps2_object_t *);
    if(self->methods == NULL)
        return k6e_error("missing action methods");
    method = secondary ? self->methods->set_secondary : self->methods->set_target;
    if(method == NULL)
        return k6e_error(secondary ? "missing action vt+60" : "missing action vt+5C");
    return method(self, target) < 0 ? -1 : 1;
}

static int k6e_state(ps2_action_state_t *self, int32_t state,
                     const ps2_action_queue_view_t *queue) {
    if(self->methods == NULL || self->methods->set_state == NULL)
        return k6e_error("missing action vt+64");
    return self->methods->set_state(self, state, queue) < 0 ? -1 : 1;
}

/* Tail form shared by the update bodies: vt+64(state), then the original 0. */
static int k6e_set(ps2_action_state_t *self, int32_t state, const ps2_action_k6E_view_t *view) {
    return k6e_state(self, state, view->queue) < 0 ? -1 : 0;
}

/* Every original access reloads action+08. */
static ps2_object_t *k6e_owner(const ps2_action_state_t *self) {
    if(self->owner == NULL)
        k6e_error("missing action owner");
    return self->owner;
}

static ps2_object_player_t *k6e_player(const ps2_action_state_t *self) {
    ps2_object_t *owner = k6e_owner(self);
    if(owner == NULL)
        return NULL;
    if(owner->owner == NULL)
        k6e_error("missing owner player");
    return owner->owner;
}

static const ps2_object_master_t *k6e_master(const ps2_object_t *object) {
    if(object->master == NULL)
        k6e_error("missing object master");
    return object->master;
}

/* Original 202B10: the player's first word. */
static int k6e_player_f00(const ps2_action_state_t *self, int32_t *value) {
    ps2_object_player_t *player = k6e_player(self);
    if(player == NULL)
        return -1;
    *value = player->resource_f00;
    return 1;
}

static int k6e_lookup(const ps2_action_state_t *self, int32_t id, ps2_object_t **object) {
    ps2_object_player_t *player = k6e_player(self);
    if(player == NULL)
        return -1;
    if(player->registry == NULL)
        return k6e_error("missing owner world");
    *object = ps2_func_332E60(player->registry, id);
    return 1;
}

/* Shared prologue of 35B0E0/364490: stale ids, then retired (state>=7). */
static int k6e_release(ps2_action_state_t *self) {
    ps2_object_t *object;
    if(self->target_id != -1) {
        if(k6e_lookup(self, self->target_id, &object) < 0)
            return -1;
        if(object == NULL && k6e_target(self, NULL, 0) < 0)
            return -1;
    }
    if(self->secondary_id != -1) {
        if(k6e_lookup(self, self->secondary_id, &object) < 0)
            return -1;
        if(object == NULL && k6e_target(self, NULL, 1) < 0)
            return -1;
    }
    if(self->target != NULL && self->target->state >= 7 && k6e_target(self, NULL, 0) < 0)
        return -1;
    if(self->secondary != NULL && self->secondary->state >= 7 && k6e_target(self, NULL, 1) < 0)
        return -1;
    return 1;
}

static int k6e_children(ps2_action_state_t *self, const ps2_action_k6E_view_t *view,
                        int32_t *result) {
    int value;
    if(self->children == NULL)
        return k6e_error("missing child action list");
    if(view->queue->update_list_18 == NULL)
        return k6e_error("missing child list vt+18");
    value = view->queue->update_list_18(self->children, view->queue);
    if(value < 0)
        return -1;
    *result = value & 0xFF;
    return 1;
}

static int k6e_notify(ps2_action_state_t *self, int32_t event, int32_t value0,
                      int32_t value1, int32_t value2) {
    ps2_object_t *owner = k6e_owner(self);
    if(owner == NULL)
        return -1;
    if(owner->vtable == NULL || owner->vtable->notify_event == NULL)
        return k6e_error("missing owner vt+168");
    return owner->vtable->notify_event(owner, owner->id, owner->id, event, value0, value1,
                                       value2) < 0 ? -1 : 1;
}

static int k6e_refresh(ps2_action_state_t *self) {
    ps2_object_t *owner;
    k6e_set_timer(self, -3.0f);
    owner = k6e_owner(self);
    if(owner == NULL)
        return -1;
    if(owner->vtable == NULL || owner->vtable->refresh_ghosts == NULL)
        return k6e_error("missing owner vt+2E0");
    return owner->vtable->refresh_ghosts(owner) < 0 ? -1 : 1;
}

static int k6e_object_94(const ps2_action_k6E_view_t *view, ps2_object_t *object,
                         int32_t a1, float amount) {
    if(object == NULL)
        return k6e_error("missing vt+94 object");
    if(view->object_94 == NULL)
        return k6e_error("missing object vt+94");
    return view->object_94(object, a1, 0, amount) < 0 ? -1 : 1;
}

static int k6e_object_2E4(ps2_action_state_t *self, const ps2_action_k6E_view_t *view,
                          ps2_object_t *target, int32_t *result) {
    ps2_object_t *owner = k6e_owner(self);
    if(owner == NULL)
        return -1;
    if(view->object_2E4 == NULL)
        return k6e_error("missing object vt+2E4");
    return view->object_2E4(owner, target, 0.0f, 0.0f, result) < 0 ? -1 : 1;
}

/* timer += step (stored); nonzero when the result is no longer <=0. */
static int k6e_tick(ps2_action_state_t *self, const ps2_action_k6E_view_t *view) {
    float timer = k6e_timer(self) + view->step;
    k6e_set_timer(self, timer);
    return !(timer <= 0.0f);
}
/* ---- kind0x6C ---- */

int ps2_func_356F80(ps2_action_state_t *self) {
    ps2_object_t *owner, *object;
    ps2_object_player_t *player;
    const ps2_object_master_t *master, *create;
    const ps2_scn_map_t *map;
    const ps2_map_objects_t *objects;
    float ox, oy, sx, sy;
    int16_t x0, y0, x1, y1;
    if(self == NULL)
        return k6e_error("invalid func_356F80 action");
    if((owner = k6e_owner(self)) == NULL || (master = k6e_master(owner)) == NULL)
        return -1;
    ox = owner->x; sx = master->size_x;
    x0 = (int16_t)ps2_func_123350((ox - 1.0f) - sx);
    sy = master->size_y; oy = owner->y;
    y0 = (int16_t)ps2_func_123350((oy - 1.0f) - sy);
    x1 = (int16_t)ps2_func_123350((1.0f + ox) + sx);
    y1 = (int16_t)ps2_func_123350((1.0f + oy) + sy);
    if(owner->owner == NULL)
        return k6e_error("missing owner player");
    if(owner->owner->registry == NULL || (map = owner->owner->registry->map) == NULL)
        return k6e_error("missing func_356F80 owner world map");
    if(x0 < 0)
        x0 = 0;
    if(y0 < 0)
        y0 = 0;
    if(!(x1 < map->width))
        x1 = (int16_t)((int16_t)map->width - 1);
    if(!(y1 < map->height))
        y1 = (int16_t)((int16_t)map->height - 1);
    if(x0 > x1 || y0 > y1)
        return 1;
    objects = owner->owner->registry->map_objects;
    if(map->tiles == NULL || objects == NULL || objects->map != map || objects->items == NULL)
        return k6e_error("missing func_356F80 tile object storage");
    for(int16_t y = y0; y <= y1; ++y) {
        for(int16_t x = x0; x <= x1; ++x) {
            size_t index = (size_t)y * (size_t)map->width + (size_t)x;
            if(map->tiles[index].f0D != 0 && objects->items[index] == NULL)
                return k6e_error("invalid func_356F80 tile object array");
            for(unsigned k = 0; k < map->tiles[index].f0D; ++k) {
                object = objects->items[index][k];
                if(object == NULL)
                    return k6e_error("missing func_356F80 tile object");
                if((owner = k6e_owner(self)) == NULL)
                    return -1;
                if(object->owner == owner->owner)
                    continue;
                if((player = object->owner) == NULL)
                    return k6e_error("missing func_356F80 object player");
                if(self->k6C_f64 == NULL || player->number < 0 ||
                   (size_t)player->number >= self->k6C_f64_count)
                    return k6e_error("invalid func_356F80 action+64 player flag");
                if(self->k6C_f64[player->number] != 0)
                    continue;
                self->k6C_f64[player->number] = 1;
                if(player->master == NULL || player->master_count <= 0xA2 ||
                   (create = player->master[0xA2]) == NULL)
                    return k6e_error("missing func_356F80 player master 0xA2");
                if(create->create == NULL)
                    return k6e_error("missing func_356F80 master+A0 vt+34");
                (void)create->create(create, player, object->x, object->y, object->z);
            }
        }
    }
    return 1;
}

static int k6e_cargo(ps2_action_state_t *self, ps2_object_t *owner) {
    if(owner->carried_resource == self->command->data.f14)
        return 1;
    if(owner->vtable == NULL || owner->vtable->set_resource == NULL)
        return k6e_error("missing owner vt+90");
    return owner->vtable->set_resource(owner, self->command->data.f14, 0.0f);
}

int ps2_func_35A400(ps2_action_state_t *self, int32_t mode,
                    const ps2_action_k6E_view_t *view) {
    ps2_object_t *owner, *target;
    const ps2_object_master_t *master, *rule;
    if(self == NULL || view == NULL || self->command == NULL)
        return k6e_error("invalid func_35A400 action/view/command");
    if((owner = k6e_owner(self)) == NULL || k6e_cargo(self, owner) < 0)
        return -1;
    target = self->target;
    if(mode == 0 || target == NULL)
        return k6e_state(self, 3, view->queue);
    if((master = k6e_master(owner)) == NULL || (rule = k6e_master(target)) == NULL)
        return -1;
    if(rule->type == 0x50 && target->f130 != NULL &&
       (rule = k6e_master(target->f130)) == NULL)
        return -1;
    if(target->owner == owner->owner && owner->carried_amount > 0.0f &&
       (rule->id == master->fD8 || rule->id == master->fDA)) {
        if(k6e_target(self, target, 1) < 0 || k6e_target(self, NULL, 0) < 0)
            return -1;
        self->x = self->y = self->z = -1.0f;
        return k6e_state(self, 8, view->queue);
    }
    return k6e_state(self, 4, view->queue);
}

static int k6e_graphic(ps2_object_t *owner, const struct ps2_graphic *graphic,
                        const ps2_action_k6E_view_t *view) {
    if(owner->vtable == NULL || owner->vtable->set_graphic == NULL)
        return k6e_error("missing owner vt+4C");
    return owner->vtable->set_graphic(owner, view->queue->graphics, graphic);
}

static int k6e_add_child(ps2_action_state_t *self, ps2_object_t *target, float range,
                          int attack, const ps2_action_k6E_view_t *view) {
    const struct ps2_graphic *graphic;
    ps2_action_state_t *child;
    ps2_object_t *owner = self->owner;
    const ps2_object_master_t *master = owner->master;
    const ps2_action_queue_view_t *queue = view->queue;
    int start_before = !attack && target == NULL;
    int rc;
    if(queue->actions == NULL)
        return k6e_error("missing original child action pool");
    if(ps2_action_gather_graphic(self, 1, &graphic) < 0)
        return -1;
    child = ps2_func_366C30(queue->actions);
    if(child == NULL)
        return k6e_state(self, 0xD, queue);
    if(attack)
        rc = ps2_func_347DE0(child, owner, target, graphic,
                             self->command->graphics[1], NULL, range,
                             master->f118, master->f104,
                             master->f108, queue);
    else if(target != NULL)
        rc = ps2_func_34FB10(child, owner, target, graphic, range, queue);
    else
        rc = ps2_func_34FA60(child, owner, graphic, self->x, self->y, self->z,
                             range, queue);
    if(rc < 0)
        return -1;
    child->f3D = 1;
    if(start_before)
        child->f3C = 1;
    if(ps2_func_139430(self->children, child, queue) < 0)
        return -1;
    if(!attack && !start_before)
        child->f3C = 1;
    return 1;
}

static int k6e_find_dropoff(ps2_action_state_t *self, const ps2_object_t *owner,
                             const ps2_action_k6E_view_t *view) {
    ps2_object_t *found = NULL;
    const ps2_object_master_t *master = owner->master;
    if(master->fD8 != -1) {
        if(view->find_1EC080 == NULL)
            return k6e_error("missing object search 1EC080");
        for(int pass = 0; pass < 2 && found == NULL; ++pass) {
            if(view->find_1EC080(&owner->owner->objects, master->fD8, master->fDA,
                                 1, 2, pass == 0 ? self->owner : NULL,
                                 owner->x, owner->y, &found) < 0)
                return -1;
        }
    }
    return k6e_target(self, found, 1);
}

static int k6e_sheep_idle(ps2_object_t *sheep, const ps2_action_k6E_view_t *view) {
    ps2_object_t *target = NULL;
    float x;
    if(sheep->vtable == NULL || sheep->vtable->current_target == NULL)
        return k6e_error("missing sheep vt+DC");
    if(sheep->vtable->current_target(sheep, &target) < 0)
        return -1;
    if(target != NULL)
        return 0;
    if(view->object_138 == NULL)
        return k6e_error("missing sheep vt+138");
    if(view->object_138(sheep, &x) < 0)
        return -1;
    return x == -1.0f;
}

static int k6e_sheep_move(ps2_object_t *sheep, ps2_object_t *dropoff,
                          const ps2_action_k6E_view_t *view) {
    if(sheep->vtable == NULL || sheep->vtable->default_order == NULL)
        return k6e_error("missing sheep vt+B0");
    return sheep->vtable->default_order(sheep, dropoff, dropoff->x, dropoff->y,
                                        dropoff->z, view->queue);
}

/* 35C710 follows visible, idle sheep within three tiles, at most 16 in total. */
static int k6e_sheep_group(ps2_object_t *sheep, ps2_object_t *dropoff,
                           const ps2_action_k6E_view_t *view, int16_t seen[16],
                           unsigned *count) {
    const ps2_object_player_t *player = sheep->owner;
    const ps2_object_registry_t *registry = player->registry;
    const ps2_scn_map_t *map = registry != NULL ? registry->map : NULL;
    const ps2_map_objects_t *objects = registry != NULL ? registry->map_objects : NULL;
    if(map == NULL || map->tiles == NULL || objects == NULL ||
       objects->map != map || objects->items == NULL || player->visibility == NULL)
        return k6e_error("missing live herd map/visibility");
    seen[(*count)++] = sheep->id;
    int32_t tx = ps2_func_123350(sheep->x), ty = ps2_func_123350(sheep->y);
    for(int32_t x = tx - 3; x <= tx + 3 && *count < 16; ++x) {
        for(int32_t y = ty - 3; y <= ty + 3 && *count < 16; ++y) {
            if(x < 0 || y < 0 || x >= map->width || y >= map->height)
                continue;
            int visible = ps2_func_1378C0(player->visibility, x, y);
            if(visible < 0)
                return -1;
            if(visible != 0x0F)
                continue;
            size_t index = (size_t)y * (size_t)map->width + (size_t)x;
            if(map->tiles[index].f0D != 0 && objects->items[index] == NULL)
                return k6e_error("missing herd tile object array");
            for(unsigned k = 0; k < map->tiles[index].f0D && *count < 16; ++k) {
                ps2_object_t *other = objects->items[index][k];
                if(other == NULL || other->master == NULL)
                    return k6e_error("missing herd tile object/master");
                if(other->owner != player || other->state != 2 || other->master->id != 0x252)
                    continue;
                unsigned i = 0;
                while(i < *count && seen[i] != other->id)
                    ++i;
                if(i < *count)
                    continue;
                int idle = k6e_sheep_idle(other, view);
                if(idle < 0)
                    return -1;
                if(idle && (k6e_sheep_move(other, dropoff, view) < 0 ||
                            k6e_sheep_group(other, dropoff, view, seen, count) < 0))
                    return -1;
            }
        }
    }
    return 1;
}

static int k6e_arrive_at_sheep(ps2_action_state_t *self, ps2_object_t *sheep,
                               const ps2_action_k6E_view_t *view) {
    ps2_object_t *dropoff = NULL;
    float distance;
    if(sheep->owner == self->owner->owner) {
        if(self->k6E_f68 != -1) {
            if(k6e_lookup(self, self->k6E_f68, &dropoff) < 0)
                return -1;
        } else {
            if(view->find_1EC080 == NULL)
                return k6e_error("missing sheep drop-off search 1EC080");
            if(view->find_1EC080(&sheep->owner->objects, 109, 68, 1, 2, NULL,
                                 sheep->x, sheep->y, &dropoff) < 0)
                return -1;
        }
    }
    if(dropoff == NULL)
        return k6e_state(self, 0xC, view->queue);
    self->k6E_f68 = dropoff->id;
    if(ps2_func_2690D0(sheep, dropoff, &distance) < 0)
        return -1;
    if(distance <= 3.0f)
        return k6e_state(self, 0xC, view->queue);
    if(self->f64 == 0) {
        if(distance >= 30.0f)
            return k6e_state(self, 0xC, view->queue);
        int idle = k6e_sheep_idle(sheep, view);
        if(idle < 0)
            return -1;
        self->f64 = 1;
        if(idle) {
            int16_t seen[16];
            unsigned count = 0;
            if(k6e_sheep_move(sheep, dropoff, view) < 0 ||
               k6e_sheep_group(sheep, dropoff, view, seen, &count) < 0)
                return -1;
        }
    }
    return k6e_state(self, 0xA, view->queue);
}

int ps2_func_35A580(ps2_action_state_t *self, int32_t state,
                    const ps2_action_k6E_view_t *view) {
    ps2_object_t *owner, *target, *dropoff = NULL;
    const ps2_object_master_t *master, *tm;
    const struct ps2_graphic *graphic;
    float range, distance;
    if(self == NULL || view == NULL || view->queue == NULL || self->command == NULL)
        return k6e_error("invalid func_35A580 action/view/command");
    if(ps2_func_138D10(self->children, view->queue) < 0)
        return -1;
    self->f0C = (uint8_t)state;
    if((owner = k6e_owner(self)) == NULL || (master = k6e_master(owner)) == NULL ||
       k6e_player(self) == NULL)
        return -1;
    target = self->target;
    range = self->command->data.f24;
    switch(self->f0C) {
    case 1: case 2: case 0xD: case 0xE:
        self->f2C = 0;
        if(ps2_action_gather_graphic(self, 0, &graphic) < 0 ||
           k6e_graphic(owner, graphic, view) < 0)
            return -1;
        if(self->f0C == 2) {
            if(k6e_target(self, NULL, 0) < 0 || k6e_target(self, NULL, 1) < 0)
                return -1;
            self->x = self->y = self->z = -1.0f;
        }
        return 1;
    case 3:
        if(self->gather_f50 == 10)
            return k6e_state(self, owner->owner->resource_f00 != 0 ? 1 : 2,
                              view->queue);
        dropoff = self->secondary;
        if(dropoff == NULL && master->fD8 != -1) {
            if(view->find_1EC080 == NULL)
                return k6e_error("missing object search 1EC080");
            if(view->find_1EC080(&owner->owner->objects, master->fD8, master->fDA,
                                 1, 2, owner, owner->x, owner->y, &dropoff) < 0)
                return -1;
        }
        if(k6e_notify(self, 0x202, 0x265, self->gather_f50,
                      dropoff != NULL ? dropoff->id : -1) < 0 ||
           ps2_action_gather_graphic(self, 0, &graphic) < 0 ||
           k6e_graphic(owner, graphic, view) < 0)
            return -1;
        k6e_set_timer(self, -10.0f);
        return 1;
    case 4:
        self->f2C = 0;
        if(target == NULL)
            return k6e_state(self, 0xD, view->queue);
        if((tm = k6e_master(target)) == NULL)
            return -1;
        self->x = target->x; self->y = target->y; self->z = target->z;
        if(target->state < 3) {
            if(tm->id != 0x252 || target->owner != owner->owner)
                return k6e_state(self, 0xC, view->queue);
            range = 1.5f;
        }
        return k6e_add_child(self, target, range, 0, view);
    case 6:
        if(target != NULL && (tm = k6e_master(target)) == NULL)
            return -1;
        if(target != NULL && tm->id == 0x252) {
            if(target->state < 3)
                return k6e_arrive_at_sheep(self, target, view);
            if(ps2_func_2690D0(owner, target, &distance) < 0)
                return -1;
            if(distance > range + 0.1f)
                return k6e_state(self, 4, view->queue);
        }
        self->f2C = 0;
        if(ps2_action_gather_graphic(self, 1, &graphic) < 0)
            return -1;
        return k6e_graphic(owner, graphic, view);
    case 7:
        self->f2C = 0;
        if(k6e_cargo(self, owner) < 0 ||
           k6e_graphic(owner, self->command->graphics[2], view) < 0)
            return -1;
        if(self->command->sounds[0] != NULL)
            return ps2_func_25F6E0(self->command->sounds[0], view->sounds,
                                   0, 0, -1, -1);
        return 1;
    case 8:
        if(owner->carried_amount <= 0.0f) {
            if(target != NULL && target->carried_amount <= 0.0f &&
               k6e_target(self, NULL, 0) < 0)
                return -1;
            return k6e_state(self, 3, view->queue);
        }
        if(self->secondary == NULL && k6e_find_dropoff(self, owner, view) < 0)
            return -1;
        if(self->secondary == NULL) {
            if(k6e_notify(self, 0x203, 0x265, 0, 0) < 0)
                return -1;
            return k6e_state(self, owner->owner->resource_f00 != 0 ? 1 : 2,
                              view->queue);
        }
        return k6e_add_child(self, self->secondary, range, 0, view);
    case 0xA: {
        const ps2_object_graphic_view_t *bank = view->queue->graphics;
        size_t index = master->id == 0x250 ? 3439u : master->id == 0x24E ? 3437u : 0u;
        int32_t result;
        if(target == NULL)
            return k6e_error("missing sheep to follow");
        self->f74 = 0;
        self->f6C = target->x;
        self->f70 = target->y;
        if(k6e_object_2E4(self, view, target, &result) < 0)
            return -1;
        if(index != 0) {
            if(bank == NULL || bank->graphics == NULL || index >= bank->graphic_count)
                return k6e_error("missing sheep follow graphic bank");
            if(k6e_graphic(owner, bank->graphics[index], view) < 0)
                return -1;
        }
        k6e_set_timer(self, -1.0f);
        return 1;
    }
    case 0xB: case 0xF:
        self->f2C = 0;
        return k6e_add_child(self, NULL, range, 0, view);
    case 0xC:
        self->f2C = 0;
        return k6e_add_child(self, target, master->fF8, 1, view);
    default:
        return k6e_error("unported func_35A580 state");
    }
}

int ps2_func_356ED0(ps2_action_state_t *self, const ps2_action_k6E_view_t *view) {
    float timer;
    if(self == NULL || view == NULL || view->queue == NULL)
        return k6e_error("invalid func_356ED0 action/view");
    switch(self->f0C) {
        case 1:
            return 1;
        case 6:
            if(ps2_func_356F80(self) < 0)
                return -1;
            return k6e_set(self, 0xA, view);
        case 0xA:
            if(k6e_owner(self) == NULL)
                return -1;
            timer = k6e_timer(self) - view->step;
            k6e_set_timer(self, timer);
            return timer <= 0.0f ? k6e_set(self, 6, view) : 0;
        default:
            return 0;
    }
}

/* ---- kind0x6E ---- */

static int k6e_search(ps2_action_state_t *self, const ps2_action_k6E_view_t *view) {
    ps2_object_t *owner, *found = NULL;
    const ps2_object_master_t *master;
    if(!(k6e_timer(self) < 0.0f))
        return 0;
    if(k6e_owner(self) == NULL)
        return -1;
    /* Soft-float 1234E0/100170: the fp-bit compare makes NaN count as >0. */
    if(!k6e_tick(self, view))
        return 0;
    k6e_set_timer(self, -10.0f);
    if(self->secondary != NULL)
        return k6e_notify(self, 0x202, 0x265, self->gather_f50, self->secondary->id) < 0 ? -1 : 0;
    if((owner = k6e_owner(self)) == NULL || (master = k6e_master(owner)) == NULL)
        return -1;
    if(master->fD8 == -1)
        return k6e_notify(self, 0x202, 0x265, self->gather_f50, -1) < 0 ? -1 : 0;
    if(owner->owner == NULL)
        return k6e_error("missing owner player");
    if(view->find_1EC080 == NULL)
        return k6e_error("missing object search 1EC080");
    if(view->find_1EC080(&owner->owner->objects, master->fD8, master->fDA, 1, 2, owner,
                         owner->x, owner->y, &found) < 0)
        return -1;
    return k6e_notify(self, 0x202, 0x265, self->gather_f50,
                      found != NULL ? found->id : 0) < 0 ? -1 : 0;
}

static int k6e_approach(ps2_action_state_t *self, const ps2_action_k6E_view_t *view) {
    int32_t result, f00;
    if(k6e_timer(self) < 0.0f) {
        if(k6e_owner(self) == NULL)
            return -1;
        if(!k6e_tick(self, view))
            return 0;
        self->f2C = 0;
        return k6e_set(self, self->gather_f50 == 10 ? 4 : 0xB, view);
    }
    if(k6e_children(self, view, &result) < 0)
        return -1;
    switch(result) {
        case 1: case 2:
            return k6e_set(self, 6, view);
        case 3:
            if(k6e_player_f00(self, &f00) < 0)
                return -1;
            if(f00 == 1)
                return k6e_set(self, 0xD, view);
            return k6e_refresh(self) < 0 ? -1 : 0;
        case 4: case 5:
            if(k6e_target(self, NULL, 0) < 0)
                return -1;
            return k6e_set(self, 0xB, view);
        default:
            return 0;
    }
}

static int k6e_arrive(ps2_action_state_t *self, const ps2_action_k6E_view_t *view) {
    int32_t result;
    if(self->target == NULL)
        return k6e_set(self, 3, view);
    if(k6e_object_2E4(self, view, self->target, &result) < 0)
        return -1;
    if(result == 0)
        return k6e_set(self, 3, view);
    if(self->target == NULL)
        return k6e_error("missing target after vt+2E4");
    if(self->target->carried_amount <= 0.0f) {
        if(k6e_target(self, NULL, 0) < 0)
            return -1;
        return k6e_set(self, 3, view);
    }
    return k6e_set(self, 7, view);
}
static int k6e_work(ps2_action_state_t *self, const ps2_action_k6E_view_t *view) {
    ps2_object_t *owner;
    ps2_object_player_t *player;
    const ps2_object_master_t *master;
    float amount, gathered, mult, cap, room, over, rest, total;
    if(self->target == NULL) {
        if((owner = k6e_owner(self)) == NULL)
            return -1;
        return k6e_set(self, owner->carried_amount <= 0.0f ? 3 : 8, view);
    }
    if(view->game_f9C4 != 0)
        amount = self->target->carried_amount;
    else {
        if(self->command == NULL)
            return k6e_error("missing command");
        if((owner = k6e_owner(self)) == NULL || (master = k6e_master(owner)) == NULL ||
           k6e_player(self) == NULL)
            return -1;
        amount = view->step * (master->fD4 * self->command->data.f1C);
    }
    if(!(amount <= self->target->carried_amount))
        amount = self->target->carried_amount;
    if(self->command == NULL)
        return k6e_error("missing command");
    mult = 1.0f;
    if(self->command->data.f16 != -1) {
        if((player = k6e_player(self)) == NULL)
            return -1;
        if(player->resources == NULL || self->command->data.f16 < 0 ||
           (size_t)self->command->data.f16 >= player->resource_count)
            return k6e_error("invalid resource multiplier index");
        mult = player->resources[self->command->data.f16];
    }
    if((owner = k6e_owner(self)) == NULL || (master = k6e_master(owner)) == NULL)
        return -1;
    gathered = amount * mult;
    cap = (float)master->f54 * mult;
    room = cap - owner->carried_amount;
    if(!(gathered <= room)) {
        over = gathered - room;
        rest = over / mult;
        gathered = gathered - over;
        amount = amount - rest;
    }
    if(k6e_object_94(view, self->target, 1, -amount) < 0)
        return -1;
    if(self->target == NULL)
        return k6e_error("missing target after vt+94");
    if(self->target->carried_amount < 0.1f) {
        gathered = gathered + (0.01f + self->target->carried_amount);
        if(k6e_object_94(view, self->target, 0, 0.0f) < 0)
            return -1;
    }
    if(k6e_object_94(view, k6e_owner(self), 1, gathered) < 0)
        return -1;
    if((owner = k6e_owner(self)) == NULL)
        return -1;
    total = owner->carried_amount;
    rest = fabsf(total - cap);
    if(total < cap && rest < 0.1f) {
        if(self->target == NULL)
            return k6e_error("missing target");
        if(!(self->target->carried_amount < rest)) {
            if(k6e_object_94(view, self->target, 1, -rest) < 0 ||
               k6e_object_94(view, k6e_owner(self), 1, rest) < 0)
                return -1;
        }
    }
    if(!(rest < 0.1f)) {
        if(self->target == NULL)
            return k6e_error("missing target");
        if(!(self->target->carried_amount <= 0.0f))
            return 0;
    }
    return k6e_set(self, 8, view);
}

/* One owner vt+164 call; the original dereferences the head unchecked. */
static int k6e_head(ps2_action_state_t *self, ps2_behavior_slot_t **head) {
    ps2_object_t *owner = k6e_owner(self);
    if(owner == NULL)
        return -1;
    if(owner->vtable == NULL || owner->vtable->get_behavior == NULL)
        return k6e_error("missing owner vt+164");
    *head = NULL;
    return owner->vtable->get_behavior(owner, head) < 0 ? -1 : 1;
}

static int k6e_head_state(ps2_action_state_t *self, ps2_behavior_slot_t **head) {
    if(k6e_head(self, head) < 0)
        return -1;
    if(*head == NULL || (*head)->state == NULL)
        return k6e_error("missing order head state");
    return 1;
}

/* vt+164, then 1471D0 (use_66=0) or 1471E0 (head state+66) on its state. */
static int k6e_head_value(ps2_action_state_t *self, int use_66, int32_t *value) {
    ps2_behavior_slot_t *head;
    if(k6e_head_state(self, &head) < 0)
        return -1;
    *value = use_66 ? head->state->f60[3] : ps2_func_1471D0(head->state);
    return 1;
}

static int k6e_head_168(const ps2_action_k6E_view_t *view, ps2_behavior_slot_t *head,
                        int32_t value, int32_t *result) {
    if(head == NULL)
        return k6e_error("missing order head");
    if(view->head_168 == NULL)
        return k6e_error("missing order head vt+168");
    return view->head_168(head, value, result) < 0 ? -1 : 1;
}

/* 35BE90 chain: returns the head vt+168 order (s1) and state vt+4C pick (s0). */
static int k6e_next_order(ps2_action_state_t *self, const ps2_action_k6E_view_t *view,
                          int32_t *order, int32_t *chosen) {
    ps2_behavior_slot_t *head;
    int32_t value, secondary;
    *order = -1;
    *chosen = -1;
    if(k6e_head(self, &head) < 0)
        return -1;
    if(head == NULL)
        return 1;
    for(int use_66 = 0;; use_66 = 1) {
        if(k6e_head_value(self, use_66, &value) < 0)
            return -1;
        if(value != -1) {
            /* The vt+168 head comes from the first of two further vt+164 calls. */
            if(k6e_head(self, &head) < 0 || k6e_head_value(self, use_66, &value) < 0 ||
               k6e_head_168(view, head, value, order) < 0)
                return -1;
            break;
        }
        if(use_66) {
            if(k6e_head(self, &head) < 0 ||
               k6e_head_168(view, head, self->gather_f50, order) < 0)
                return -1;
            break;
        }
    }
    if(*order == -1)
        return 1;
    secondary = -1;
    if(self->secondary != NULL) {
        if(k6e_head_state(self, &head) < 0)
            return -1;
        if(self->secondary == NULL)
            return k6e_error("missing secondary after vt+164");
        secondary = self->secondary->id;
    } else if(k6e_head_state(self, &head) < 0)
        return -1;
    if(view->state_4C == NULL)
        return k6e_error("missing order state vt+4C");
    return view->state_4C(head->state, *order, secondary, *order == 0 ? 2 : -1, 0,
                          chosen) < 0 ? -1 : 1;
}

static int k6e_deposit(ps2_action_state_t *self, const ps2_action_k6E_view_t *view) {
    ps2_object_t *owner, *object;
    ps2_object_player_t *player;
    float distance;
    int32_t result, resource, value, order, chosen, f00;
    if(k6e_timer(self) < 0.0f) {
        if(k6e_owner(self) == NULL)
            return -1;
        if(!k6e_tick(self, view))
            return 0;
        self->f2C = 0;
        if(k6e_target(self, NULL, 1) < 0)
            return -1;
        return k6e_set(self, 8, view);
    }
    if(k6e_children(self, view, &result) < 0)
        return -1;
    switch(result) {
        case 1: case 2:
            break;
        case 3: case 4: case 5:
            return k6e_refresh(self) < 0 ? -1 : 0;
        default:
            return 0;
    }
    if(self->secondary == NULL)
        return k6e_set(self, 8, view);
    if((owner = k6e_owner(self)) == NULL)
        return -1;
    if(ps2_func_2690D0(owner, self->secondary, &distance) < 0)
        return -1;
    if(!(distance <= 1.0f))
        return k6e_refresh(self) < 0 ? -1 : 0;
    if(self->command == NULL)
        return k6e_error("missing command");
    if(self->command->sounds[1] != NULL &&
       ps2_func_25F6E0(self->command->sounds[1], view->sounds, 0, 0, -1, -1) < 0)
        return -1;
    if(self->command == NULL)
        return k6e_error("missing command");
    resource = self->command->data.f18;
    if(resource == -1) {
        if((owner = k6e_owner(self)) == NULL)
            return -1;
        resource = owner->carried_resource;
    }
    if((player = k6e_player(self)) == NULL)
        return -1;
    owner = self->owner;
    if(player->vtable == NULL || player->vtable->add_resource == NULL)
        return k6e_error("missing player vt+7C");
    if(player->vtable->add_resource(player, (int16_t)resource, owner->carried_amount, 1) < 0)
        return -1;
    if((owner = k6e_owner(self)) == NULL)
        return -1;
    value = ps2_func_123350(owner->carried_amount);
    if((player = k6e_player(self)) == NULL)
        return -1;
    owner = self->owner;
    if(view->player_60 == NULL)
        return k6e_error("missing player vt+60");
    if(view->player_60(player, owner->id, (int16_t)resource, value) < 0)
        return -1;
    if((owner = k6e_owner(self)) == NULL)
        return -1;
    if(owner->vtable == NULL || owner->vtable->set_resource == NULL)
        return k6e_error("missing owner vt+90");
    if(owner->vtable->set_resource(owner, -1, 0.0f) < 0)
        return -1;
    if(self->target != NULL) {
        if(k6e_target(self, NULL, 1) < 0)
            return -1;
        return k6e_set(self, 4, view);
    }
    if(k6e_next_order(self, view, &order, &chosen) < 0)
        return -1;
    if(chosen != -1) {
        if(k6e_lookup(self, chosen, &object) < 0)
            return -1;
        if(object == NULL)
            return 0;
        if(self->methods == NULL || self->methods->retarget == NULL)
            return k6e_error("missing action vt+3C");
        return self->methods->retarget(self, object, object->x, object->y, object->z) < 0 ? -1 : 0;
    }
    if(k6e_player_f00(self, &f00) < 0)
        return -1;
    if(f00 == 1 && order != 0)
        return k6e_set(self, 1, view);
    if(self->x == -1.0f || self->y == -1.0f) {
        if(k6e_player_f00(self, &f00) < 0)
            return -1;
        return k6e_set(self, f00 != 0 ? 1 : 2, view);
    }
    return k6e_set(self, 0xB, view);
}

static int k6e_follow(ps2_action_state_t *self, const ps2_action_k6E_view_t *view) {
    ps2_object_t *target = self->target, *current = NULL;
    float value, distance, timer;
    int32_t result;
    if(target == NULL)
        return k6e_set(self, 3, view);
    if(target->vtable == NULL || target->vtable->current_target == NULL)
        return k6e_error("missing target vt+DC");
    if(target->vtable->current_target(target, &current) < 0)
        return -1;
    if(current == NULL) {
        if((target = self->target) == NULL)
            return k6e_error("missing target after vt+DC");
        if(view->object_138 == NULL)
            return k6e_error("missing object vt+138");
        if(view->object_138(target, &value) < 0)
            return -1;
        if(value == -1.0f)
            return k6e_set(self, 0xC, view);
    }
    if(k6e_owner(self) == NULL)
        return -1;
    timer = k6e_timer(self) + view->step;
    k6e_set_timer(self, timer);
    if(timer < 0.0f)
        return 0;
    if((target = self->target) == NULL)
        return k6e_error("missing target");
    if(target->x == self->f6C && target->y == self->f70)
        return k6e_set(self, 0xC, view);
    if((ps2_func_2690D0(k6e_owner(self), target, &distance)) < 0)
        return -1;
    if(!(distance <= 1.5f))
        return k6e_set(self, 4, view);
    if(self->target == NULL)
        return k6e_error("missing target");
    self->f6C = self->target->x;
    if(self->target == NULL)
        return k6e_error("missing target");
    self->f70 = self->target->y;
    if(k6e_object_2E4(self, view, self->target, &result) < 0)
        return -1;
    k6e_set_timer(self, -1.0f);
    return 0;
}
static int k6e_move(ps2_action_state_t *self, const ps2_action_k6E_view_t *view) {
    int32_t result, f00;
    if(k6e_children(self, view, &result) < 0)
        return -1;
    switch(result) {
        case 3:
            if(k6e_player_f00(self, &f00) < 0)
                return -1;
            if(f00 == 1)
                return k6e_set(self, 0xD, view);
            return k6e_set(self, self->f0C == 0xB ? 3 : 2, view);
        case 1: case 2: case 5:
            if(self->f0C == 0xB)
                return k6e_set(self, 3, view);
            if(k6e_player_f00(self, &f00) < 0)
                return -1;
            return k6e_set(self, f00 != 0 ? 1 : 2, view);
        case 4:
            if(k6e_target(self, NULL, 0) < 0)
                return -1;
            return k6e_set(self, self->f0C == 0xB ? 0xB : 0xF, view);
        default:
            return 0;
    }
}

static int k6e_return(ps2_action_state_t *self, const ps2_action_k6E_view_t *view) {
    int32_t result;
    if(k6e_children(self, view, &result) < 0)
        return -1;
    switch(result) {
        case 1: case 2: case 5:
            return k6e_set(self, self->target != NULL ? 4 : 3, view);
        case 4:
            if(k6e_target(self, NULL, 0) < 0)
                return -1;
            return k6e_set(self, 0xB, view);
        case 3:
            return k6e_set(self, 3, view);
        default:
            return 0;
    }
}

int ps2_func_35B0E0(ps2_action_state_t *self, const ps2_action_k6E_view_t *view) {
    int32_t f00;
    if(self == NULL || view == NULL || view->queue == NULL)
        return k6e_error("invalid func_35B0E0 action/view");
    if(k6e_release(self) < 0)
        return -1;
    switch(self->f0C) {
        case 1:
            if(k6e_player_f00(self, &f00) < 0)
                return -1;
            if(f00 == 0 && k6e_state(self, 2, view->queue) < 0)
                return -1;
            return 1;
        case 3: return k6e_search(self, view);
        case 4: return k6e_approach(self, view);
        case 6: return k6e_arrive(self, view);
        case 7: return k6e_work(self, view);
        case 8: return k6e_deposit(self, view);
        case 0xA: return k6e_follow(self, view);
        case 0xB: case 0xF: return k6e_move(self, view);
        case 0xC: return k6e_return(self, view);
        case 0xD:
            return k6e_notify(self, 0x1F9, 0x265, 0, 0) < 0 ? -1 : 3;
        default:
            return 0;
    }
}

int ps2_func_35C3A0(ps2_action_state_t *self, const ps2_action_queue_view_t *view) {
    int32_t f00;
    if(self == NULL)
        return k6e_error("invalid func_35C3A0 action");
    if(k6e_player_f00(self, &f00) < 0)
        return -1;
    return k6e_state(self, f00 != 0 ? 1 : 2, view) < 0 ? -1 : 1;
}

int ps2_func_35C580(ps2_action_state_t *self, ps2_object_t *target,
                    float x, float y, float z, const ps2_action_queue_view_t *view) {
    ps2_object_t *owner;
    const ps2_object_master_t *master, *owner_master;
    if(self == NULL)
        return k6e_error("invalid func_35C580 action");
    if(target == NULL) {
        self->x = x; self->y = y; self->z = z;
        if(k6e_target(self, NULL, 0) < 0 || k6e_state(self, 0xF, view) < 0)
            return -1;
        return 1;
    }
    if((owner = k6e_owner(self)) == NULL)
        return -1;
    if(target->owner == owner->owner) {
        if((master = k6e_master(target)) == NULL || (owner_master = k6e_master(owner)) == NULL)
            return -1;
        if((master->id == owner_master->fD8 || master->id == owner_master->fDA) &&
           !(owner->carried_amount <= 0.0f)) {
            if(k6e_target(self, NULL, 0) < 0)
                return -1;
            self->f2C = 0;
            self->x = self->y = self->z = -1.0f;
            if(k6e_target(self, target, 1) < 0 || k6e_state(self, 8, view) < 0)
                return -1;
            return 1;
        }
    }
    if(k6e_target(self, target, 0) < 0 || k6e_target(self, NULL, 1) < 0 ||
       k6e_state(self, 4, view) < 0)
        return -1;
    return 1;
}

/* ---- kind0x6F ---- */

/* Shared head of states 4/8/0xB: a negative f2C timer ticks (expired is
 * set once it passes 0, clearing it); otherwise the child list result. */
static int k6e_6F_wait(ps2_action_state_t *self, const ps2_action_k6E_view_t *view,
                       int *expired, int32_t *result) {
    *expired = 0;
    *result = -1;
    if(k6e_timer(self) < 0.0f) {
        if(k6e_owner(self) == NULL)
            return -1;
        if(k6e_tick(self, view)) {
            self->f2C = 0;
            *expired = 1;
        }
        return 1;
    }
    return k6e_children(self, view, result);
}

int ps2_func_364490(ps2_action_state_t *self, const ps2_action_k6E_view_t *view) {
    ps2_object_t *target, *owner;
    int32_t result;
    int expired;
    if(self == NULL || view == NULL || view->queue == NULL)
        return k6e_error("invalid func_364490 action/view");
    if(k6e_release(self) < 0)
        return -1;
    if((target = self->target) != NULL) {
        if((owner = k6e_owner(self)) == NULL)
            return -1;
        if(owner->owner == NULL || target->owner == NULL)
            return k6e_error("missing func_364490 target/owner player");
        if(owner->owner->number == target->owner->number) {
            if(k6e_target(self, NULL, 0) < 0 || k6e_target(self, NULL, 1) < 0 ||
               k6e_state(self, 1, view->queue) < 0)
                return -1;
            if(self->f3C == 0 && k6e_notify(self, 0x1FB, 0x267, self->target_id, 0) < 0)
                return -1;
            return 4;
        }
    }
    switch(self->f0C) {
        case 0: /* not in the original: saves of before this kind was ported */
            return k6e_set(self, self->target != NULL ? 4 : self->secondary != NULL ? 8 : 2, view);
        case 0xD:
            if(k6e_notify(self, 0x1F9, 0x267, 0, 0) < 0 || k6e_state(self, 2, view->queue) < 0)
                return -1;
            return 3;
        case 1:
            return 1;
        case 2:
            return 0;
        case 0x65:
            return k6e_set(self, self->target != NULL ? 4 : 2, view);
        case 8:
            if(k6e_6F_wait(self, view, &expired, &result) < 0)
                return -1;
            if(expired)
                return k6e_set(self, 8, view);
            switch(result) {
                case 1: case 2:
                    return k6e_set(self, self->secondary != NULL ? 0x65 : 8, view);
                case 3: case 4: case 5:
                    k6e_set_timer(self, -0.5f);
                    return 0;
                default:
                    return 0;
            }
        case 6:
            if((target = self->target) == NULL)
                return k6e_set(self, 8, view);
            if(k6e_object_2E4(self, view, target, &result) < 0)
                return -1;
            return result != 0 ? k6e_set(self, 0x64, view) : 0;
        case 4:
            if(k6e_6F_wait(self, view, &expired, &result) < 0)
                return -1;
            if(expired)
                return k6e_set(self, self->target != NULL ? 4 : 8, view);
            switch(result) {
                case 1: case 2:
                    return k6e_set(self, 6, view);
                case 5:
                    if(k6e_target(self, NULL, 0) < 0)
                        return -1;
                    return k6e_set(self, 8, view);
                case 3: case 4:
                    k6e_set_timer(self, -0.5f);
                    return 0;
                default:
                    return 0;
            }
        case 0xB:
            if(k6e_6F_wait(self, view, &expired, &result) < 0)
                return -1;
            if(expired)
                return k6e_set(self, self->target != NULL ? 4 : 2, view);
            switch(result) {
                case 1: case 2: case 5:
                    return k6e_set(self, 2, view);
                case 3: case 4:
                    k6e_set_timer(self, -0.5f);
                    return 0;
                default:
                    return 0;
            }
        default:
            return 0;
    }
}

float ps2_func_271A30(const ps2_object_t *self, float x, float y, float rate, float speed) {
    float dx = fabsf(x - self->x) - 2.0f * self->master->size_x - 1.0f;
    float dy = fabsf(y - self->y) - 2.0f * self->master->size_y - 1.0f;
    float d;
    if(dx < 0.0f)
        dx = 0.0f;
    if(dy < 0.0f)
        dy = 0.0f;
    d = sqrtf(dx * dx + dy * dy);
    if(d < 0.1f)
        d = 0.1f;
    return (0.3f + d / (float)self->owner->registry->map->width) * (2.0f * d * rate) / speed;
}

static int k6e_6F_empty(ps2_object_t *owner) {
    owner->carried_amount = 0.0f;
    owner->carried_resource = -1;
    return 1;
}

/* Where the goods come from; 0 when nobody knows. */
static int k6e_6F_origin(ps2_action_state_t *self) {
    if(self->target != NULL && (self->k6F_f68 < 0.0f || self->k6F_f64 < 0.0f)) {
        self->k6F_f68 = self->target->y;
        self->k6F_f64 = self->target->x;
    }
    return !(self->k6F_f68 < 0.0f) && !(self->k6F_f64 < 0.0f);
}

int ps2_func_363C00(ps2_action_state_t *self, int32_t mode,
                    const ps2_action_k6E_view_t *view) {
    if(self == NULL || view == NULL)
        return k6e_error("invalid func_363C00 action/view");
    return k6e_state(self, mode == 0 ? 3 : self->target != NULL ? 4 :
                     self->secondary != NULL ? 8 : 2, view->queue);
}

int ps2_func_363C90(ps2_action_state_t *self, int32_t state,
                    const ps2_action_k6E_view_t *view) {
    ps2_object_t *owner, *target, *home = NULL;
    const ps2_object_master_t *master;
    const struct ps2_graphic *graphic;
    float gold;
    if(self == NULL || view == NULL || view->queue == NULL || self->command == NULL)
        return k6e_error("invalid func_363C90 action/view/command");
    if(ps2_func_138D10(self->children, view->queue) < 0)
        return -1;
    self->f0C = (uint8_t)state;
    if((owner = k6e_owner(self)) == NULL || (master = k6e_master(owner)) == NULL ||
       k6e_player(self) == NULL)
        return -1;
    target = self->target;
    switch(self->f0C) {
    case 2: case 3:
        if(self->f0C == 3 && k6e_notify(self, 0x202, 0x267, 0, 0) < 0)
            return -1;
        if(ps2_action_gather_graphic(self, 0, &graphic) < 0 ||
           k6e_graphic(owner, graphic, view) < 0)
            return -1;
        if(self->f0C == 3)
            return 1;
        if(k6e_target(self, NULL, 0) < 0 || k6e_target(self, NULL, 1) < 0)
            return -1;
        self->x = self->y = self->z = -1.0f;
        return 1;
    case 0xB:
        return k6e_add_child(self, NULL, 0.0f, 0, view);
    case 4:
        if(target == NULL)
            return k6e_state(self, 8, view->queue);
        self->x = target->x;
        self->y = target->y;
        self->z = target->z;
        return k6e_add_child(self, target, self->command->data.f24, 0, view);
    case 6:
        if(target == NULL || target->owner->number == owner->owner->number) {
            if(k6e_target(self, NULL, 0) < 0)
                return -1;
            return k6e_state(self, 8, view->queue);
        }
        if(ps2_action_gather_graphic(self, 1, &graphic) < 0)
            return -1;
        return k6e_graphic(owner, graphic, view);
    case 0x64:
        if(target == NULL)
            return k6e_error("trade without a market");
        self->k6F_f64 = target->x;
        self->k6F_f68 = target->y;
        if(k6e_graphic(owner, self->command->graphics[1], view) < 0 ||
           (self->command->sounds[0] != NULL &&
            ps2_func_25F6E0(self->command->sounds[0], view->sounds, 0, 0, -1, -1) < 0))
            return -1;
        owner->carried_resource = 3;
        owner->carried_amount = 1.0f;
        return k6e_state(self, 8, view->queue);
    case 8:
        home = self->secondary;
        if(home == NULL || home->master->id != master->fD8 || home->owner != owner->owner) {
            home = NULL;
            if(master->fD8 != -1) {
                if(view->find_1EC080 == NULL)
                    return k6e_error("missing object search 1EC080");
                if(view->find_1EC080(&owner->owner->objects, master->fD8, master->fDA, 1, 2,
                                     owner, owner->x, owner->y, &home) < 0)
                    return -1;
            }
            if(k6e_target(self, home, 1) < 0)
                return -1;
        }
        if(self->secondary == NULL) {
            if(k6e_notify(self, 0x203, 0x267, 0, 0) < 0)
                return -1;
            return k6e_state(self, 0xD, view->queue);
        }
        if(k6e_add_child(self, self->secondary, 0.0f, 0, view) < 0)
            return -1;
        if(self->f0C != 8) /* no action left in the pool */
            return 1;
        if(!k6e_6F_origin(self))
            return k6e_6F_empty(owner);
        if(owner->carried_amount <= 0.0f)
            return 1;
        owner->carried_amount = ps2_func_271A30(self->secondary, self->k6F_f64, self->k6F_f68,
                                                master->fD4, master->speed);
        owner->carried_resource = 3;
        return 1;
    case 0x65:
        if(owner->carried_amount <= 0.0f)
            return 1;
        if(k6e_6F_origin(self)) {
            if(self->secondary == NULL)
                return k6e_error("trade without a home");
            if(owner->owner->vtable == NULL || owner->owner->vtable->add_resource == NULL)
                return k6e_error("missing player vt+7C");
            gold = ps2_func_271A30(self->secondary, self->k6F_f64, self->k6F_f68, master->fD4,
                                   master->speed);
            if(owner->owner->vtable->add_resource(owner->owner, 3, gold, 1) < 0 ||
               owner->owner->vtable->add_resource(owner->owner, 0x65, gold, 0) < 0)
                return -1;
        }
        return k6e_6F_empty(owner);
    default:
        return 1;
    }
}

int ps2_func_363B60(ps2_action_state_t *self) {
    if(self == NULL || self->owner == NULL)
        return k6e_error("invalid func_363B60 action");
    return k6e_6F_empty(self->owner);
}

int ps2_func_364B30(ps2_action_state_t *self, const ps2_action_queue_view_t *view) {
    if(self == NULL)
        return k6e_error("invalid func_364B30 action");
    return k6e_state(self, 2, view) < 0 ? -1 : 1;
}

int ps2_func_364C40(ps2_action_state_t *self, ps2_object_t *target,
                    float x, float y, float z, const ps2_action_queue_view_t *view) {
    ps2_object_t *owner;
    const ps2_object_master_t *master, *owner_master;
    if(self == NULL)
        return k6e_error("invalid func_364C40 action");
    if(target != NULL && target->state == 2) {
        if(target == self->target &&
           (self->f0C == 4 || self->f0C == 6 || self->f0C == 7))
            return 1;
        if((owner = k6e_owner(self)) == NULL)
            return -1;
        if(target->owner == owner->owner) {
            if((master = k6e_master(target)) == NULL || (owner_master = k6e_master(owner)) == NULL)
                return -1;
            if(master->id == owner_master->fD8) {
                if(k6e_target(self, target, 1) < 0 || k6e_state(self, 8, view) < 0)
                    return -1;
                return 1;
            }
        }
        if(k6e_target(self, target, 0) < 0 || k6e_state(self, 4, view) < 0)
            return -1;
        return 1;
    }
    self->x = x; self->y = y; self->z = z;
    if(k6e_target(self, NULL, 0) < 0 || k6e_state(self, 0xB, view) < 0)
        return -1;
    return 1;
}
