#include "ps2_action_k3.h"

#include <stdio.h>
#include <string.h>

#include "ps2_action_missile.h"
#include "ps2_behavior.h"
#include "ps2_tribe.h"

static int k3_error(const char *message) {
    fprintf(stderr, "ps2 action k3: %s\n", message);
    return -1;
}

static int k3_set_state(ps2_action_state_t *self, int32_t state,
                        const ps2_action_queue_view_t *queue) {
    if(self->methods == NULL || self->methods->set_state == NULL)
        return k3_error("missing action vt+64");
    return self->methods->set_state(self, state, queue) < 0 ? -1 : 1;
}

static int k3_set_target(ps2_action_state_t *self, ps2_object_t *target) {
    if(self->methods == NULL || self->methods->set_target == NULL)
        return k3_error("missing action vt+5C");
    return self->methods->set_target(self, target) < 0 ? -1 : 1;
}

/* vt+5C(NULL) then vt+64(0x0B), the shared retire sequence. */
static int k3_retire(ps2_action_state_t *self, const ps2_action_queue_view_t *queue) {
    if(k3_set_target(self, NULL) < 0)
        return -1;
    return k3_set_state(self, 0x0B, queue);
}

static int k3_children_18(ps2_action_state_t *self, const ps2_action_queue_view_t *queue,
                          int32_t *result) {
    int r;
    if(self->children == NULL || queue == NULL || queue->update_list_18 == NULL)
        return k3_error("missing child-list vt+18");
    r = queue->update_list_18(self->children, queue);
    if(r < 0)
        return -1;
    *result = r & 0xFF;
    return 1;
}

/* owner+8 -> player+B98 world lookup; 1 when the id is no longer live. */
static int k3_lookup_missing(const ps2_action_state_t *self, int32_t id) {
    const ps2_object_registry_t *world;
    if(self->owner == NULL || self->owner->owner == NULL)
        return k3_error("missing owner player world");
    world = self->owner->owner->registry;
    if(world == NULL || world->capacity <= 0 || world->capacity > PS2_OBJECT_REGISTRY_CAPACITY)
        return k3_error("missing owner player world");
    return ps2_func_332E60(world, id) == NULL;
}

static float k3_f2C(const ps2_action_state_t *self) {
    float value;
    memcpy(&value, &self->f2C, sizeof(value));
    return value;
}

static int k3_notify(ps2_object_t *owner, int32_t value) {
    if(owner->vtable == NULL || owner->vtable->notify_event == NULL)
        return k3_error("missing owner vt+168");
    return owner->vtable->notify_event(owner, owner->id, owner->id, 0x1F9, value, 0, 0) < 0
               ? -1 : 1;
}

static int k3_validate_target(ps2_action_state_t *self, const ps2_action_queue_view_t *queue) {
    ps2_object_t *target;
    int r;
    if(self->target_id != -1) {
        if((r = k3_lookup_missing(self, self->target_id)) < 0)
            return -1;
        if(r)
            return k3_retire(self, queue);
    }
    target = self->target;
    if(target == NULL)
        return 1;
    if(target->state >= 3)
        return k3_retire(self, queue);
    {
        ps2_object_player_t *player = self->owner->owner;
        if(player == NULL || target->owner == NULL)
            return k3_error("missing owner/target player");
        if(player->vtable == NULL || player->vtable->is_ally == NULL)
            return k3_error("missing player vt+24");
        if((r = player->vtable->is_ally(player, target->owner->number)) < 0)
            return -1;
    }
    if(r != 0)
        return 1;
    target = self->target;
    if(target == NULL || target->owner == NULL)
        return k3_error("missing target player after vt+24");
    if(target->owner->number == 0)
        return 1;
    return k3_retire(self, queue);
}

static int k3_state4(ps2_action_state_t *self, const ps2_action_k3_view_t *view) {
    const ps2_action_queue_view_t *queue = view->queue;
    ps2_object_t *target = self->target;
    int32_t result;
    int r;
    if(target == NULL)
        return k3_retire(self, queue) < 0 ? -1 : 0;
    if((r = ps2_func_2683F0(target)) < 0)
        return -1;
    if(r != 0)
        return k3_retire(self, queue) < 0 ? -1 : 0;
    if(k3_children_18(self, queue, &result) < 0)
        return -1;
    switch(result) {
        case 1:
        case 2: {
            float distance;
            if(ps2_func_2690D0(self->owner, self->target, &distance) < 0)
                return -1;
            if(self->command == NULL)
                return k3_error("missing action command");
            if(distance <= self->command->data.f24) {
                if(view->func_34AF70 == NULL)
                    return k3_error("missing func_34AF70");
                if(view->func_34AF70(self, queue, &result) < 0)
                    return -1;
                return k3_set_state(self, result != 0 ? 1 : 2, queue) < 0 ? -1 : 0;
            }
            return k3_set_state(self, 2, queue) < 0 ? -1 : 0;
        }
        case 3:
            if(self->f64 == 1) {
                self->f64 = 0;
                return k3_set_state(self, 4, queue) < 0 ? -1 : 0;
            }
            return k3_set_state(self, 2, queue) < 0 ? -1 : 0;
        case 4:
        case 5:
            return k3_retire(self, queue) < 0 ? -1 : 0;
        default:
            return 0;
    }
}

int ps2_func_34AB60(ps2_action_state_t *self, const ps2_action_k3_view_t *view) {
    const ps2_action_queue_view_t *queue;
    ps2_object_t *target;
    int32_t result;
    int r;
    if(self == NULL || view == NULL || self->owner == NULL)
        return k3_error("invalid func_34AB60 action/view");
    queue = view->queue;
    if(k3_validate_target(self, queue) < 0)
        return -1;
    if(self->secondary_id != -1) {
        if((r = k3_lookup_missing(self, self->secondary_id)) < 0)
            return -1;
        if(r) {
            if(self->methods == NULL || self->methods->set_secondary == NULL)
                return k3_error("missing action vt+60");
            if(self->methods->set_secondary(self, NULL) < 0)
                return -1;
        }
    }
    target = self->target;
    if(target != NULL) {
        if((r = ps2_func_268500(target)) < 0)
            return -1;
        if(r != 0) {
            int32_t limit, count;
            target = self->target;
            if(target->master == NULL)
                return k3_error("missing target master");
            limit = target->master->f01;
            if((count = ps2_func_268530(target)) < 0)
                return -1;
            if(count >= limit && k3_retire(self, queue) < 0)
                return -1;
        }
    }
    switch(self->f0C) {
        case 0x0D:
            return k3_notify(self->owner, 0x269) < 0 ? -1 : 3;
        case 1:
            return 1;
        case 2: {
            float value;
            if(self->owner->owner == NULL || view->world_step == NULL)
                return k3_error("missing owner world step");
            value = k3_f2C(self) - *view->world_step;
            memcpy(&self->f2C, &value, sizeof(value));
            if(value <= 0.0f && k3_set_state(self, 4, queue) < 0)
                return -1;
            return 0;
        }
        case 4:
            return k3_state4(self, view);
        case 0x0B:
            if(k3_children_18(self, queue, &result) < 0)
                return -1;
            if(result >= 1 && result <= 3 && k3_set_state(self, 1, queue) < 0)
                return -1;
            return 0;
        default:
            return 0;
    }
}

int ps2_func_34BA30(ps2_action_state_t *self, const ps2_action_queue_view_t *queue) {
    int32_t result;
    if(self == NULL)
        return k3_error("invalid func_34BA30 action");
    switch(self->f0C) {
        case 0x0D: {
            ps2_object_t *owner = self->owner;
            ps2_behavior_slot_t *slot = NULL;
            if(owner == NULL || owner->vtable == NULL || owner->vtable->get_behavior == NULL)
                return k3_error("missing owner vt+164");
            if(owner->vtable->get_behavior(owner, &slot) < 0)
                return -1;
            if(slot == NULL || slot->state == NULL)
                return k3_error("missing owner vt+164 behavior state");
            if(k3_notify(owner, ps2_func_1471A0(slot->state)) < 0)
                return -1;
            return k3_set_state(self, 2, queue) < 0 ? -1 : 3;
        }
        case 1:
            return 1;
        case 2:
            return 0;
        case 0x0B:
            if(k3_children_18(self, queue, &result) < 0)
                return -1;
            switch(result) {
                case 1:
                case 2:
                case 3:
                case 5:
                    return k3_set_state(self, 3, queue) < 0 ? -1 : 0;
                case 4:
                    return k3_retire(self, queue) < 0 ? -1 : 0;
                default:
                    return 0;
            }
        default:
            return 0;
    }
}

int ps2_func_34BBA0(ps2_action_state_t *self, ps2_object_t *target, float x, float y,
                    float z, const ps2_action_queue_view_t *queue) {
    (void)target;
    if(self == NULL)
        return k3_error("invalid func_34BBA0 action");
    if(x < 0.0f || y < 0.0f)
        return k3_set_state(self, 3, queue) < 0 ? -1 : 1;
    self->x = x;
    self->y = y;
    self->z = z;
    return k3_set_state(self, 0x0B, queue) < 0 ? -1 : 1;
}
