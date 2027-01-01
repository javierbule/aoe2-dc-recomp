#include "ps2_action_build.h"

#include <stdio.h>
#include <string.h>

static int build_error(const char *message) {
    fprintf(stderr, "ps2 action build: %s\n", message);
    return -1;
}

static float build_f2C(const ps2_action_state_t *self) {
    float value;
    memcpy(&value, &self->f2C, sizeof(value));
    return value;
}

static void build_set_f2C(ps2_action_state_t *self, float value) {
    memcpy(&self->f2C, &value, sizeof(value));
}

static int build_set_state(ps2_action_state_t *self, int32_t state,
                           const ps2_action_queue_view_t *queue) {
    if(self->methods == NULL || self->methods->set_state == NULL)
        return build_error("missing action vt+64");
    return self->methods->set_state(self, state, queue) < 0 ? -1 : 1;
}

static int build_set_target(ps2_action_state_t *self, ps2_object_t *target) {
    if(self->methods == NULL || self->methods->set_target == NULL)
        return build_error("missing action vt+5C");
    return self->methods->set_target(self, target) < 0 ? -1 : 1;
}

/* owner+8 -> player+B98 world, as read by the original lookups. */
static const ps2_object_registry_t *build_owner_world(const ps2_action_state_t *self) {
    const ps2_object_registry_t *world;
    if(self->owner == NULL || self->owner->owner == NULL)
        return NULL;
    world = self->owner->owner->registry;
    if(world == NULL || world->capacity <= 0 ||
       world->capacity > PS2_OBJECT_REGISTRY_CAPACITY)
        return NULL;
    return world;
}

static int build_lookup_missing(const ps2_action_state_t *self, int32_t id) {
    const ps2_object_registry_t *world = build_owner_world(self);
    if(world == NULL)
        return build_error("missing owner player world");
    return ps2_func_332E60(world, id) == NULL;
}

static int build_children_18(ps2_action_state_t *self, const ps2_action_build_view_t *view,
                             uint8_t *result) {
    int r;
    if(self->children == NULL || view->queue == NULL || view->queue->update_list_18 == NULL)
        return build_error("missing child-list vt+18");
    r = view->queue->update_list_18(self->children, view->queue);
    if(r < 0)
        return -1;
    *result = (uint8_t)r;
    return 1;
}

static int build_progress(ps2_action_state_t *self, const ps2_action_build_view_t *view) {
    ps2_object_t *target;
    float amount;
    if(view->game_f9C4 == NULL)
        return build_error("missing game+9C4");
    if(*view->game_f9C4 != 0) {
        amount = 1000.0f;
    } else {
        float rate, step;
        if(self->command == NULL || self->owner == NULL || self->owner->master == NULL ||
           build_owner_world(self) == NULL || view->world_step == NULL)
            return build_error("missing build work-rate state");
        target = self->target;
        rate = self->owner->master->fD4 * self->command->data.f1C;
        step = *view->world_step;
        amount = step * rate;
        if(target != NULL) {
            ps2_object_t *resolved;
            float builders;
            if(ps2_func_347BD0(self, view->game_world, &resolved) < 0)
                return -1;
            if(resolved == NULL)
                return build_error("347BD0 resolved no builder-count object");
            builders = (float)resolved->f119;
            if(!(builders <= 1.0f)) {
                float factor = builders - 1.0f;
                factor = 0.33f * factor;
                factor = 1.0f + factor;
                factor = factor / builders;
                amount = amount * factor;
            }
        }
    }
    target = self->target;
    if(target != NULL) {
        int r = view->start != NULL ? view->start(target) : 1;
        if(r < 0)
            return -1;
        r = ps2_func_26EAB0(target, amount);
        if(r < 0)
            return -1;
        if(r == 0)
            return 0;
    }
    target = self->target;
    if(target != NULL) {
        if(target->master == NULL)
            return build_error("missing target master");
        if(target->master->id == 0x32 || target->master->id == 0xC7) {
            build_set_f2C(self, -1.0f);
            return 0;
        }
    }
    return build_set_state(self, 3, view->queue) < 0 ? -1 : 0;
}

static int build_state7(ps2_action_state_t *self, const ps2_action_build_view_t *view) {
    ps2_object_t *target = self->target;
    if(build_f2C(self) < 0.0f && target != NULL && target->state == 2 &&
       (target->carried_resource == 0x10 || target->carried_resource == 0x11) &&
       !(target->carried_amount <= 0.0f)) {
        ps2_object_t *owner;
        if(ps2_func_26A420(self->owner) < 0)
            return -1;
        owner = self->owner;
        if(owner->vtable == NULL || owner->vtable->set_motion_flag == NULL)
            return build_error("missing owner vt+144");
        if(owner->vtable->set_motion_flag(owner, 1) < 0)
            return -1;
        target = self->target;
        if(build_set_target(self, NULL) < 0 || build_set_state(self, 1, view->queue) < 0)
            return -1;
        if(target == NULL)
            return build_error("vt+A8 target cleared before original read");
        if(view->owner_vtA8 == NULL)
            return build_error("missing owner vt+A8");
        return view->owner_vtA8(self->owner, target, target->x, target->y, 0.0f) < 0 ? -1 : 0;
    }
    return build_progress(self, view);
}

int ps2_func_352DA0(ps2_action_state_t *self, const ps2_action_build_view_t *view) {
    ps2_object_t *target;
    uint8_t result;
    int r;
    if(self == NULL || view == NULL)
        return build_error("invalid func_352DA0 action/view");
    if(self->target_id != -1) {
        if((r = build_lookup_missing(self, self->target_id)) < 0)
            return -1;
        if(r) {
            if(build_set_target(self, NULL) < 0)
                return -1;
            if(self->f0C != 2)
                return build_set_state(self, 3, view->queue) < 0 ? -1 : 0;
        }
    }
    if(self->secondary_id != -1) {
        if((r = build_lookup_missing(self, self->secondary_id)) < 0)
            return -1;
        if(r) {
            if(self->methods == NULL || self->methods->set_secondary == NULL)
                return build_error("missing action vt+60");
            if(self->methods->set_secondary(self, NULL) < 0)
                return -1;
        }
    }
    target = self->target;
    if(target != NULL && target->state != 0 && build_f2C(self) == 0.0f) {
        float hitpoints = target->hitpoints;
        if(target->master == NULL)
            return build_error("missing target master");
        if(!(hitpoints <= 1.0f) && hitpoints < (float)target->master->hitpoints) {
            ps2_object_t *owner = self->owner;
            ps2_object_player_t *player;
            if(ps2_func_26A420(owner) < 0)
                return -1;
            owner = self->owner;
            target = self->target;
            if(owner->owner == NULL || target == NULL || target->owner == NULL)
                return build_error("missing vt+3C notification players");
            player = owner->owner;
            if(view->player_vt3C == NULL)
                return build_error("missing player vt+3C");
            return view->player_vt3C(player, player->number, owner->id, 0x2CE, target->id,
                                     target->owner->number, 1, target->x, target->y,
                                     target->z, 1.0f, 100) < 0 ? -1 : 0;
        }
        if(build_set_target(self, NULL) < 0)
            return -1;
    }
    switch(self->f0C) {
        case 0x0D: {
            ps2_object_t *owner = self->owner;
            if(owner == NULL || owner->vtable == NULL || owner->vtable->notify_event == NULL)
                return build_error("missing owner vt+168");
            if(owner->vtable->notify_event(owner, owner->id, owner->id, 0x1F9, 0x25A, 0, 0) < 0)
                return -1;
            return build_set_state(self, 2, view->queue) < 0 ? -1 : 3;
        }
        case 0x01:
            return 1;
        case 0xDE: {
            float value;
            if(build_owner_world(self) == NULL || view->world_step == NULL)
                return build_error("missing owner world step");
            value = build_f2C(self) - *view->world_step;
            build_set_f2C(self, value);
            if(value <= 0.0f) {
                self->f2C = 0;
                return build_set_state(self, 7, view->queue) < 0 ? -1 : 0;
            }
            return 0;
        }
        case 0x02:
            return build_set_state(self, 0x0D, view->queue) < 0 ? -1 : 0;
        case 0x07:
            return build_state7(self, view);
        case 0x06: {
            int32_t ready = 0;
            if(self->owner == NULL || view->owner_vt2E4 == NULL)
                return build_error("missing owner vt+2E4");
            if(view->owner_vt2E4(self->owner, self->target, 0.0f, 0.0f, &ready) < 0)
                return -1;
            if(ready != 0)
                return build_set_state(self, 7, view->queue) < 0 ? -1 : 0;
            return 0;
        }
        case 0xDF:
        case 0x04:
            if(build_children_18(self, view, &result) < 0)
                return -1;
            switch(result) {
                case 1: case 2:
                    return build_set_state(self, self->f0C == 0xDF ? 4 : 6, view->queue) < 0
                        ? -1 : 0;
                case 3:
                    return build_set_state(self, 3, view->queue) < 0 ? -1 : 0;
                case 4: case 5:
                    if(build_set_target(self, NULL) < 0)
                        return -1;
                    return build_set_state(self, 0x0B, view->queue) < 0 ? -1 : 0;
                default:
                    return 0;
            }
        case 0x0B:
            if(build_children_18(self, view, &result) < 0)
                return -1;
            switch(result) {
                case 1: case 2: case 3: case 5:
                    return build_set_state(self, 3, view->queue) < 0 ? -1 : 0;
                case 4:
                    if(build_set_target(self, NULL) < 0)
                        return -1;
                    return build_set_state(self, 0x0B, view->queue) < 0 ? -1 : 0;
                default:
                    return 0;
            }
        default:
            return 0;
    }
}

int ps2_func_353440(ps2_action_state_t *self, const ps2_action_queue_view_t *view) {
    if(self == NULL)
        return build_error("invalid func_353440 action");
    return build_set_state(self, 2, view) < 0 ? -1 : 1;
}

int ps2_func_353480(ps2_action_state_t *self, ps2_object_t *target, float x, float y,
                    float z, const ps2_action_queue_view_t *view) {
    if(self == NULL)
        return build_error("invalid func_353480 action");
    if(target != NULL) {
        if(target->owner == NULL || self->owner == NULL || self->owner->owner == NULL)
            return build_error("missing func_353480 players");
        if(target->owner->number == self->owner->owner->number) {
            if(target == self->target && (self->f0C == 4 || self->f0C == 6))
                return 1;
            if(build_set_target(self, target) < 0 || build_set_state(self, 4, view) < 0)
                return -1;
            return 1;
        }
    }
    self->x = x;
    self->y = y;
    self->z = z;
    if(build_set_target(self, NULL) < 0 || build_set_state(self, 0x0B, view) < 0)
        return -1;
    return 1;
}
