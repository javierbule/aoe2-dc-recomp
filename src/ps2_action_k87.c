#include "ps2_action_k87.h"
#include "ps2_action_k7A.h"
#include "ps2_math.h"
#include "ps2_sprite.h"
#include "ps2_tribe.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int k87_error(const char *message) {
    fprintf(stderr, "ps2 action k87: %s\n", message);
    return -1;
}

static float k87_f2C(const ps2_action_state_t *self) {
    float value;
    memcpy(&value, &self->f2C, sizeof value);
    return value;
}

static void k87_set_f2C(ps2_action_state_t *self, float value) {
    memcpy(&self->f2C, &value, sizeof value);
}

static int k87_state(ps2_action_state_t *self, int32_t state,
                     const ps2_action_queue_view_t *queue) {
    if(self->methods == NULL || self->methods->set_state == NULL)
        return k87_error("missing action vt+64");
    return self->methods->set_state(self, state, queue) < 0 ? -1 : 1;
}

static int k87_target(ps2_action_state_t *self, ps2_object_t *target, int secondary) {
    int (*method)(ps2_action_state_t *, ps2_object_t *);
    if(self->methods == NULL)
        return k87_error("missing action methods");
    method = secondary ? self->methods->set_secondary : self->methods->set_target;
    if(method == NULL)
        return k87_error(secondary ? "missing action vt+60" : "missing action vt+5C");
    return method(self, target) < 0 ? -1 : 1;
}

static ps2_object_t *k87_owner(const ps2_action_state_t *self) {
    if(self->owner == NULL)
        k87_error("missing action owner");
    return self->owner;
}

/* 332E60 on owner+8 -> player+B98; 1 when the id is no longer live. */
static int k87_missing(const ps2_action_state_t *self, int32_t id) {
    ps2_object_t *owner = k87_owner(self);
    if(owner == NULL)
        return -1;
    if(owner->owner == NULL || owner->owner->registry == NULL)
        return k87_error("missing owner player world");
    return ps2_func_332E60(owner->owner->registry, id) == NULL;
}

static int k87_notify(ps2_object_t *owner, int32_t event, int32_t value) {
    if(owner->vtable == NULL || owner->vtable->notify_event == NULL)
        return k87_error("missing owner vt+168");
    return owner->vtable->notify_event(owner, owner->id, owner->id, event, value, 0, 0) < 0
        ? -1 : 1;
}

/* owner vt+164 non-NULL gates the vt+168 notification. */
static int k87_gated_notify(const ps2_action_state_t *self, int32_t event) {
    ps2_behavior_slot_t *slot = NULL;
    ps2_object_t *owner = k87_owner(self);
    if(owner == NULL)
        return -1;
    if(owner->vtable == NULL || owner->vtable->get_behavior == NULL)
        return k87_error("missing owner vt+164");
    if(owner->vtable->get_behavior(owner, &slot) < 0)
        return -1;
    if(slot == NULL)
        return 1;
    owner = k87_owner(self);
    if(owner == NULL)
        return -1;
    return k87_notify(owner, event, 0x277);
}

static int k87_children(ps2_action_state_t *self, const ps2_action_queue_view_t *queue,
                        int32_t *result) {
    int value;
    if(self->children == NULL || queue == NULL || queue->update_list_18 == NULL)
        return k87_error("missing child-list vt+18");
    value = queue->update_list_18(self->children, queue);
    if(value < 0)
        return -1;
    *result = value & 0xFF;
    return 1;
}

static int k87_set_resource(ps2_object_t *owner, int16_t id, float amount) {
    if(owner->vtable == NULL || owner->vtable->set_resource == NULL)
        return k87_error("missing owner vt+90");
    return owner->vtable->set_resource(owner, id, amount) < 0 ? -1 : 1;
}

/* Shared tail of the kind0x87 failure paths: gated 0x1F9, then state. */
static int k87_abort(ps2_action_state_t *self, int32_t state,
                     const ps2_action_queue_view_t *queue) {
    if(k87_gated_notify(self, 0x1F9) < 0 || k87_state(self, state, queue) < 0)
        return -1;
    return 0;
}

static int k87_world_step(const ps2_action_state_t *self, const ps2_action_k87_view_t *view,
                          float *step) {
    ps2_object_t *owner = k87_owner(self);
    if(owner == NULL)
        return -1;
    if(owner->owner == NULL || owner->owner->registry == NULL || view->world_step == NULL)
        return k87_error("missing owner world step");
    *step = *view->world_step;
    return 1;
}

static int k87_release_members(ps2_action_state_t *self, const ps2_action_k87_view_t *view) {
    const ps2_action_queue_view_t *queue = view->queue;
    ps2_object_t *owner = k87_owner(self);
    int count, placed;
    if(owner == NULL)
        return -1;
    count = ps2_func_268530(owner);
    if(count < 0)
        return -1;
    if(count <= 0)
        return k87_abort(self, 0xD, queue);
    self->target = ps2_func_268590(k87_owner(self), 0);
    if(view->func_2697C0 == NULL)
        return k87_error("missing 2697C0");
    placed = view->func_2697C0(k87_owner(self), -1);
    if(placed < 0)
        return -1;
    if((placed & 0xFF) != 0) {
        ps2_object_t *target = self->target;
        owner = k87_owner(self);
        if(target == NULL)
            return k87_error("missing member for target vt+58");
        if(view->object_vt58 == NULL)
            return k87_error("missing target vt+58");
        if(view->object_vt58(target, owner->owner) < 0)
            return -1;
    }
    if(k87_target(self, NULL, 0) < 0)
        return -1;
    if((owner = k87_owner(self)) == NULL || k87_set_resource(owner, -1, 0.0f) < 0)
        return -1;
    if(k87_gated_notify(self, 0x1FA) < 0 || k87_state(self, 1, queue) < 0)
        return -1;
    return 0;
}

static int k87_state7(ps2_action_state_t *self, const ps2_action_k87_view_t *view) {
    const ps2_action_queue_view_t *queue = view->queue;
    ps2_object_t *target = self->target, *owner;
    if(target == NULL)
        return k87_abort(self, 0xD, queue);
    if(target->f1C == NULL) {
        if((owner = k87_owner(self)) == NULL)
            return -1;
        if(view->object_vtE4 == NULL)
            return k87_error("missing target vt+E4");
        if(view->object_vtE4(target, owner, 0) < 0)
            return -1;
        target = self->target;
        if(target == NULL)
            return k87_error("target cleared by vt+E4");
        if((owner = k87_owner(self)) == NULL)
            return -1;
        if(target->f1C != owner)
            return k87_abort(self, 0xD, queue);
        return k87_set_resource(owner, 0x39, 1.0f) < 0 ? -1 : 0;
    }
    {
        int32_t done = 0;
        if((owner = k87_owner(self)) == NULL)
            return -1;
        if(owner->sprites == NULL || view->sprites_30 == NULL)
            return k87_error("missing owner sprite list vt+30");
        if(view->sprites_30(owner->sprites, owner->graphic, &done) < 0)
            return -1;
        if((done & 0xFF) != 1) {
            owner = k87_owner(self);
            if(owner == NULL)
                return -1;
            if(owner->graphic == NULL)
                return k87_error("missing owner graphic");
            if(owner->graphic->flags & 1)
                return 0;
        }
    }
    return k87_state(self, 8, queue) < 0 ? -1 : 0;
}

static int k87_state8(ps2_action_state_t *self, const ps2_action_k87_view_t *view) {
    const ps2_action_queue_view_t *queue = view->queue;
    float timer = k87_f2C(self);
    int32_t result;
    if(self->secondary == NULL)
        return k87_abort(self, 8, queue);
    if(!(timer <= 0.0f)) {
        float step;
        if(k87_world_step(self, view, &step) < 0)
            return -1;
        timer = timer - step;
        k87_set_f2C(self, timer);
        if(timer <= 0.0f)
            return k87_state(self, 8, queue) < 0 ? -1 : 0;
    }
    if(k87_children(self, queue, &result) < 0)
        return -1;
    switch(result) {
        case 1: case 2:
            return k87_release_members(self, view);
        case 3: case 4: case 5: {
            ps2_object_t *owner;
            k87_set_f2C(self, 3.0f);
            if((owner = k87_owner(self)) == NULL)
                return -1;
            if(owner->vtable == NULL || owner->vtable->refresh_ghosts == NULL)
                return k87_error("missing owner vt+2E0");
            return owner->vtable->refresh_ghosts(owner) < 0 ? -1 : 0;
        }
        default:
            return 0;
    }
}

int ps2_func_353C10(ps2_action_state_t *self, const ps2_action_k87_view_t *view) {
    const ps2_action_queue_view_t *queue;
    ps2_object_t *target;
    int32_t result;
    int r;
    if(self == NULL || view == NULL)
        return k87_error("invalid func_353C10 action/view");
    queue = view->queue;
    if(self->target_id != -1) {
        if((r = k87_missing(self, self->target_id)) < 0)
            return -1;
        if(r && k87_target(self, NULL, 0) < 0)
            return -1;
    }
    target = self->target;
    if(target != NULL && target->state >= 7 && k87_target(self, NULL, 0) < 0)
        return -1;
    target = self->target;
    if(target != NULL && target->f1C != NULL && target->f1C != self->owner &&
       k87_target(self, NULL, 0) < 0)
        return -1;
    if(self->secondary_id != -1) {
        if((r = k87_missing(self, self->secondary_id)) < 0)
            return -1;
        if(r && k87_target(self, NULL, 1) < 0)
            return -1;
    }
    target = self->secondary;
    if(target != NULL && target->state >= 7 && k87_target(self, NULL, 1) < 0)
        return -1;
    switch(self->f0C) {
        case 0x0D:
            return 3;
        case 0x01:
            return 1;
        case 0x02:
            return 0;
        case 0x08:
            return k87_state8(self, view);
        case 0x07:
            return k87_state7(self, view);
        case 0x06: {
            ps2_object_t *owner;
            int32_t ready = 0;
            target = self->target;
            if(target == NULL)
                return k87_abort(self, 0xD, queue);
            if((owner = k87_owner(self)) == NULL)
                return -1;
            if(view->owner_vt2E4 == NULL)
                return k87_error("missing owner vt+2E4");
            if(view->owner_vt2E4(owner, target, 0.0f, 0.0f, &ready) < 0)
                return -1;
            if(ready != 0)
                return k87_state(self, 7, queue) < 0 ? -1 : 0;
            return 0;
        }
        case 0x04:
            if(self->target == NULL)
                return k87_abort(self, 0xD, queue);
            if(k87_children(self, queue, &result) < 0)
                return -1;
            switch(result) {
                case 1: case 2:
                    return k87_state(self, 6, queue) < 0 ? -1 : 0;
                case 3: case 4: case 5:
                    return k87_abort(self, 0xD, queue);
                default:
                    return 0;
            }
        case 0x0B:
            if(k87_children(self, queue, &result) < 0)
                return -1;
            if(result >= 1 && result <= 5)
                return k87_abort(self, 0xD, queue);
            return 0;
        default:
            return 0;
    }
}

int ps2_func_3544E0(ps2_action_state_t *self, const ps2_action_queue_view_t *view) {
    if(self == NULL)
        return k87_error("invalid func_3544E0 action");
    if(k87_gated_notify(self, 0x1F9) < 0 || k87_state(self, 1, view) < 0)
        return -1;
    return 1;
}

int ps2_func_3546A0(ps2_action_state_t *self, ps2_object_t *target, float x, float y,
                    float z, const ps2_action_queue_view_t *view) {
    const ps2_object_t *rule;
    ps2_object_t *owner;
    (void)x; (void)y; (void)z;
    if(self == NULL)
        return k87_error("invalid func_3546A0 action");
    if(target == NULL)
        return 0;
    if(target == self->target &&
       (self->f0C == 4 || self->f0C == 6 || self->f0C == 7))
        return 1;
    if(target == self->secondary && self->f0C == 8)
        return 1;
    if(target->master == NULL)
        return k87_error("missing func_3546A0 target master");
    rule = target;
    if(target->master->type == 0x50 && target->f130 != NULL)
        rule = target->f130;
    if((owner = k87_owner(self)) == NULL)
        return -1;
    if(target->owner != owner->owner)
        return 0;
    if(rule->master == NULL)
        return k87_error("missing func_3546A0 rule master");
    if(rule->master->id != 0x6D || owner->carried_resource != 0x39)
        return 0;
    if(k87_target(self, NULL, 0) < 0 || k87_target(self, target, 1) < 0 ||
       k87_state(self, 8, view) < 0)
        return -1;
    return 1;
}

int ps2_func_35D1D0(ps2_action_state_t *self, const ps2_action_k87_view_t *view) {
    const ps2_action_queue_view_t *queue;
    ps2_object_t *target, *owner;
    int32_t result;
    int r;
    if(self == NULL || view == NULL)
        return k87_error("invalid func_35D1D0 action/view");
    queue = view->queue;
    if(self->target_id != -1) {
        if((r = k87_missing(self, self->target_id)) < 0)
            return -1;
        if(r && k87_target(self, NULL, 0) < 0)
            return -1;
    }
    if(self->secondary_id != -1) {
        if((r = k87_missing(self, self->secondary_id)) < 0)
            return -1;
        if(r && k87_target(self, NULL, 1) < 0)
            return -1;
    }
    target = self->target;
    if(target != NULL && target->state >= 7 && k87_target(self, NULL, 0) < 0)
        return -1;
    target = self->secondary;
    if(target != NULL && target->state >= 7 && k87_target(self, NULL, 1) < 0)
        return -1;
    switch(self->f0C) {
        case 0x0D:
            if((owner = k87_owner(self)) == NULL || k87_notify(owner, 0x1F9, 0x267) < 0 ||
               k87_state(self, 2, queue) < 0)
                return -1;
            return 3;
        case 0x01:
            return 1;
        case 0x04: {
            float timer;
            target = self->target;
            if(target != NULL && target->master == NULL)
                return k87_error("missing func_35D1D0 target master");
            if(target == NULL || target->master->id != 0x68)
                return k87_state(self, 0xD, queue) < 0 ? -1 : 0;
            timer = k87_f2C(self);
            if(timer < 0.0f) {
                float step;
                if(k87_world_step(self, view, &step) < 0)
                    return -1;
                timer = timer + step;
                k87_set_f2C(self, timer);
                if(timer <= 0.0f)
                    return 0;
                self->f2C = 0;
                return k87_state(self, self->target != NULL ? 4 : 0xD, queue) < 0 ? -1 : 0;
            }
            if(k87_children(self, queue, &result) < 0)
                return -1;
            switch(result) {
                case 1: case 2:
                    return k87_state(self, 6, queue) < 0 ? -1 : 0;
                case 5:
                    if(k87_target(self, NULL, 0) < 0)
                        return -1;
                    return k87_state(self, 0xD, queue) < 0 ? -1 : 0;
                case 3: case 4:
                    k87_set_f2C(self, -0.5f);
                    return 0;
                default:
                    return 0;
            }
        }
        case 0x06: {
            ps2_object_player_t *player, *gaia;
            const ps2_object_registry_t *world;
            ps2_object_t *created = NULL;
            int32_t pan = 0, attenuation = 0;
            if(self->target == NULL)
                return 0;
            if((owner = k87_owner(self)) == NULL)
                return -1;
            if(owner->owner == NULL || (world = owner->owner->registry) == NULL)
                return k87_error("missing owner player world");
            if(world->players == NULL || world->player_count == 0 ||
               (gaia = world->players[0]) == NULL)
                return k87_error("missing world+54 gaia player");
            if(view->player_vtA4 == NULL)
                return k87_error("missing gaia player vt+A4");
            if(view->player_vtA4(gaia, 0x11D, 0, owner->x, owner->y, owner->z, &created) < 0)
                return -1;
            if(created == NULL)
                return 6;
            if(view->object_vtE4 == NULL)
                return k87_error("missing created object vt+E4");
            if(view->object_vtE4(created, self->target, 0) < 0)
                return -1;
            if(view->func_26A700 == NULL)
                return k87_error("missing 26A700");
            r = view->func_26A700(k87_owner(self), &pan, &attenuation);
            if(r < 0)
                return -1;
            if(r != 0 && view->sound_660 != NULL) {
                if(view->func_25F6E0 == NULL)
                    return k87_error("missing 25F6E0");
                if(view->func_25F6E0(view->sound_660, pan, attenuation, -1, -1) < 0)
                    return -1;
            }
            if((owner = k87_owner(self)) == NULL)
                return -1;
            player = owner->owner;
            if(player->master == NULL || player->master_count <= 0x7D)
                return k87_error("missing player master 0x7D");
            if(owner->vtable == NULL || owner->vtable->change_master == NULL)
                return k87_error("missing owner vt+68");
            return owner->vtable->change_master(owner, player->master[0x7D], queue) < 0
                ? -1 : 0;
        }
        default:
            return 0;
    }
}

int ps2_func_35D5A0(ps2_action_state_t *self, const ps2_action_queue_view_t *view) {
    if(self == NULL)
        return k87_error("invalid func_35D5A0 action");
    return k87_state(self, 2, view) < 0 ? -1 : 1;
}

int ps2_func_35D660(ps2_action_state_t *self, ps2_object_t *target, float x, float y,
                    float z, const ps2_action_queue_view_t *view) {
    (void)x; (void)y; (void)z;
    if(self == NULL)
        return k87_error("invalid func_35D660 action");
    if(target != NULL) {
        if(target->master == NULL)
            return k87_error("missing func_35D660 target master");
        if(target->master->id == 0x68) {
            if(target == self->target)
                return 1;
            if(k87_target(self, target, 0) < 0 || k87_state(self, 4, view) < 0)
                return -1;
            return 1;
        }
    }
    return k87_state(self, 0xD, view) < 0 ? -1 : 0;
}

/* 356900 states 04/0x64: shared timer/child body. */
static int k85_wait(ps2_action_state_t *self, const ps2_action_k87_view_t *view,
                    int32_t state, int32_t next) {
    const ps2_action_queue_view_t *queue = view->queue;
    float timer = k87_f2C(self);
    int32_t result;
    if(timer < 0.0f) {
        float step;
        if(k87_world_step(self, view, &step) < 0)
            return -1;
        timer = timer + step;
        k87_set_f2C(self, timer);
        if(timer <= 0.0f)
            return 0;
        self->f2C = 0;
        return k87_state(self, self->target != NULL ? state : 0xD, queue) < 0 ? -1 : 0;
    }
    if(k87_children(self, queue, &result) < 0)
        return -1;
    switch(result) {
        case 1: case 2:
            return k87_state(self, next, queue) < 0 ? -1 : 0;
        case 5:
            if(k87_target(self, NULL, 0) < 0)
                return -1;
            return k87_state(self, 0xD, queue) < 0 ? -1 : 0;
        case 3: case 4:
            k87_set_f2C(self, -0.5f);
            return 0;
        default:
            return 0;
    }
}

int ps2_func_356900(ps2_action_state_t *self, const ps2_action_k87_view_t *view) {
    ps2_object_t *target;
    int r;
    if(self == NULL || view == NULL)
        return k87_error("invalid func_356900 action/view");
    if(self->target_id != -1) {
        if((r = k87_missing(self, self->target_id)) < 0)
            return -1;
        if(r && k87_target(self, NULL, 0) < 0)
            return -1;
    }
    target = self->target;
    if(target != NULL && target->state >= 7 && k87_target(self, NULL, 0) < 0)
        return -1;
    switch(self->f0C) {
        case 0x0D:
            return 3;
        case 0x01:
            return 1;
        case 0x64:
            return k85_wait(self, view, 0x64, 6);
        case 0x04:
            return k85_wait(self, view, 4, 0x64);
        default:
            return 0;
    }
}

int ps2_func_365BA0(ps2_action_state_t *self, const ps2_action_k87_view_t *view) {
    const ps2_action_queue_view_t *queue;
    ps2_object_t *target, *owner;
    int32_t result;
    int r;
    if(self == NULL || view == NULL)
        return k87_error("invalid func_365BA0 action/view");
    queue = view->queue;
    if(self->target_id != -1) {
        if((r = k87_missing(self, self->target_id)) < 0)
            return -1;
        if(r) {
            if(k87_target(self, NULL, 0) < 0)
                return -1;
            if(self->f0C != 2)
                return k87_state(self, 3, queue) < 0 ? -1 : 0;
        }
    }
    if(self->secondary_id != -1) {
        if((r = k87_missing(self, self->secondary_id)) < 0)
            return -1;
        if(r && k87_target(self, NULL, 1) < 0)
            return -1;
    }
    switch(self->f0C) {
        case 0x0D:
            return k87_state(self, 2, queue) < 0 ? -1 : 3;
        case 0x01:
            return 1;
        case 0x02:
            return 0;
        case 0x06: {
            ps2_object_player_t *player;
            int32_t ready = 0, index;
            target = self->target;
            if(target == NULL)
                return k87_state(self, 3, queue) < 0 ? -1 : 0;
            if(view->object_vtE0 == NULL)
                return k87_error("missing target vt+E0");
            if(view->object_vtE0(target, &ready) < 0)
                return -1;
            if(ready == 0)
                return 0;
            if((owner = k87_owner(self)) == NULL)
                return -1;
            owner->f118 = 5;
            if(view->object_vtE4 == NULL)
                return k87_error("missing owner vt+E4");
            if(view->object_vtE4(owner, self->target, 0) < 0)
                return -1;
            if(k87_state(self, 1, queue) < 0 || (owner = k87_owner(self)) == NULL)
                return -1;
            player = owner->owner;
            index = (int32_t)self->f64;
            if(player == NULL || player->master == NULL || index < 0 ||
               (size_t)index >= player->master_count)
                return k87_error("missing player master f64");
            if(owner->vtable == NULL || owner->vtable->change_master == NULL)
                return k87_error("missing owner vt+68");
            return owner->vtable->change_master(owner, player->master[index], queue) < 0
                ? -1 : 1;
        }
        case 0x04:
            if(k87_children(self, queue, &result) < 0)
                return -1;
            switch(result) {
                case 1: case 2:
                    return k87_state(self, 6, queue) < 0 ? -1 : 0;
                case 3:
                    return k87_state(self, 3, queue) < 0 ? -1 : 0;
                case 4: case 5:
                    if(k87_target(self, NULL, 0) < 0)
                        return -1;
                    return k87_state(self, 0xB, queue) < 0 ? -1 : 0;
                default:
                    return 0;
            }
        case 0x0B:
            if(k87_children(self, queue, &result) < 0)
                return -1;
            switch(result) {
                case 1: case 2: case 3: case 5:
                    return k87_state(self, 3, queue) < 0 ? -1 : 0;
                case 4:
                    if(k87_target(self, NULL, 0) < 0)
                        return -1;
                    return k87_state(self, 0xB, queue) < 0 ? -1 : 0;
                default:
                    return 0;
            }
        default:
            return 0;
    }
}

int ps2_func_365ED0(ps2_action_state_t *self, const ps2_action_queue_view_t *view) {
    if(self == NULL)
        return k87_error("invalid func_365ED0 action");
    return k87_state(self, 2, view) < 0 ? -1 : 1;
}

/* Original 202B10 on the owner's player: its +00 word. */
static int k95_player_word(const ps2_action_state_t *self, int32_t *word) {
    ps2_object_t *owner = k87_owner(self);
    if(owner == NULL)
        return -1;
    if(owner->owner == NULL)
        return k87_error("missing owner player");
    *word = owner->owner->resource_f00;
    return 1;
}

/* vt+64(202B10 == 1 ? yes : no). */
static int k95_player_state(ps2_action_state_t *self, int32_t yes, int32_t no,
                            const ps2_action_queue_view_t *queue) {
    int32_t word;
    if(k95_player_word(self, &word) < 0)
        return -1;
    return k87_state(self, word == 1 ? yes : no, queue);
}

static const ps2_object_task_t *k95_command(const ps2_action_state_t *self) {
    if(self->command == NULL)
        k87_error("missing kind0x95 command");
    return self->command;
}

static int k95_refresh(ps2_action_state_t *self) {
    ps2_object_t *owner;
    k87_set_f2C(self, -3.0f);
    if((owner = k87_owner(self)) == NULL)
        return -1;
    if(owner->vtable == NULL || owner->vtable->refresh_ghosts == NULL)
        return k87_error("missing owner vt+2E0");
    return owner->vtable->refresh_ghosts(owner) < 0 ? -1 : 0;
}

/* States 0xCA/07 without a target: 3 when the owner carries nothing, else 8. */
static int k95_lost_target(ps2_action_state_t *self, const ps2_action_queue_view_t *queue) {
    ps2_object_t *owner = k87_owner(self);
    if(owner == NULL)
        return -1;
    return k87_state(self, owner->carried_amount <= 0.0f ? 3 : 8, queue) < 0 ? -1 : 0;
}

/* Owner vt+150(target master id), low byte. */
static int k95_vt150(const ps2_action_k87_view_t *view, ps2_object_t *owner,
                     const ps2_object_t *target, int32_t *result) {
    if(target->master == NULL)
        return k87_error("missing kind0x95 target master");
    if(view->object_vt150 == NULL)
        return k87_error("missing owner vt+150");
    if(view->object_vt150(owner, target->master->id, result) < 0)
        return -1;
    *result &= 0xFF;
    return 1;
}

static int k95_state3(ps2_action_state_t *self, const ps2_action_k87_view_t *view) {
    const ps2_object_task_t *command;
    ps2_object_t *owner;
    float timer = k87_f2C(self), step;
    if(!(timer < 0.0f))
        return 0;
    if(k87_world_step(self, view, &step) < 0)
        return -1;
    timer = timer + step;
    k87_set_f2C(self, timer);
    if(timer <= 0.0f)
        return 0;
    k87_set_f2C(self, -10.0f);
    if((owner = k87_owner(self)) == NULL || (command = k95_command(self)) == NULL)
        return -1;
    if(owner->vtable == NULL || owner->vtable->notify_event == NULL)
        return k87_error("missing owner vt+168");
    return owner->vtable->notify_event(owner, owner->id, owner->id, 0x202, 0x278,
                                       command->data.f0A, 0) < 0 ? -1 : 0;
}

static int k95_state4(ps2_action_state_t *self, const ps2_action_k87_view_t *view) {
    const ps2_action_queue_view_t *queue = view->queue;
    ps2_object_t *target = self->target, *owner;
    int32_t result;
    if((owner = k87_owner(self)) == NULL)
        return -1;
    if(target != NULL && target->owner != owner->owner &&
       (!(target->x == self->x) || !(target->y == self->y))) {
        int32_t x = ps2_func_123350(self->target->x);
        int32_t y = ps2_func_123350(self->target->y);
        int seen;
        if((owner = k87_owner(self)) == NULL)
            return -1;
        if(owner->owner == NULL)
            return k87_error("missing owner player");
        if(view->func_1378C0 == NULL)
            return k87_error("missing 1378C0");
        seen = view->func_1378C0(owner->owner->visibility, x, y);
        if(seen < 0)
            return -1;
        if((seen & 0xFF) != 0x0F &&
           (k87_target(self, NULL, 0) < 0 || k87_state(self, 4, queue) < 0))
            return -1;
    }
    if(k87_children(self, queue, &result) < 0)
        return -1;
    switch(result) {
        case 1: case 2:
            return k87_state(self, 6, queue) < 0 ? -1 : 0;
        case 3:
            return k95_player_state(self, 0xD, 3, queue) < 0 ? -1 : 0;
        case 4: case 5:
            if(k87_target(self, NULL, 0) < 0)
                return -1;
            return k87_state(self, 0xB, queue) < 0 ? -1 : 0;
        default:
            return 0;
    }
}

static int k95_state6(ps2_action_state_t *self, const ps2_action_k87_view_t *view) {
    const ps2_action_queue_view_t *queue = view->queue;
    ps2_object_t *target = self->target, *owner;
    int32_t ready = 0, kept;
    if(target == NULL)
        return k87_state(self, 3, queue) < 0 ? -1 : 0;
    if((owner = k87_owner(self)) == NULL)
        return -1;
    if(view->owner_vt2E4 == NULL)
        return k87_error("missing owner vt+2E4");
    if(view->owner_vt2E4(owner, target, 0.0f, 0.0f, &ready) < 0)
        return -1;
    if(ready == 0)
        return 0;
    if((target = self->target) == NULL)
        return k87_error("target cleared by owner vt+2E4");
    if(target->carried_amount <= 0.0f) {
        if((owner = k87_owner(self)) == NULL || k95_vt150(view, owner, target, &kept) < 0)
            return -1;
        if(kept == 0) {
            if(k87_target(self, NULL, 0) < 0)
                return -1;
            return k87_state(self, 3, queue) < 0 ? -1 : 0;
        }
    }
    return k87_state(self, 0xCA, queue) < 0 ? -1 : 0;
}

static int k95_stateCA(ps2_action_state_t *self, const ps2_action_k87_view_t *view) {
    const ps2_action_queue_view_t *queue = view->queue;
    ps2_object_t *owner;
    if(self->target == NULL)
        return k95_lost_target(self, queue);
    if(view->func_362EE0 == NULL)
        return k87_error("missing 362EE0");
    if(view->func_362EE0(self) < 0)
        return -1;
    if(self->target == NULL)
        return k87_error("target cleared by 362EE0");
    if((owner = k87_owner(self)) == NULL)
        return -1;
    if(self->target->owner != owner->owner)
        return 0;
    return k87_state(self, 7, queue) < 0 ? -1 : 0;
}

static int k95_state7(ps2_action_state_t *self, const ps2_action_k87_view_t *view) {
    const ps2_action_queue_view_t *queue = view->queue;
    ps2_object_t *target = self->target, *owner;
    ps2_object_player_t *player;
    float dx, dy, amount, rate, gained, total, capacity;
    int32_t kept;
    if(target == NULL)
        return k95_lost_target(self, queue);
    if((owner = k87_owner(self)) == NULL)
        return -1;
    if(target->owner != owner->owner)
        return k87_state(self, 0xCA, queue) < 0 ? -1 : 0;
    dx = target->x - owner->x;
    dy = target->y - owner->y;
    if(!(dx <= 1.0f) || dx < -1.0f || !(dy <= 1.0f) || dy < -1.0f)
        return k87_state(self, 4, queue) < 0 ? -1 : 0;
    if(view->game_f9C4 == NULL)
        return k87_error("missing game+9C4");
    if(*view->game_f9C4 != 0) {
        amount = target->carried_amount;
    } else {
        const ps2_object_task_t *command = k95_command(self);
        float step;
        if(command == NULL || k87_world_step(self, view, &step) < 0)
            return -1;
        if(owner->master == NULL)
            return k87_error("missing owner master");
        amount = step * (owner->master->fD4 * command->data.f1C);
    }
    if(!(amount <= self->target->carried_amount))
        amount = self->target->carried_amount;
    {
        const ps2_object_task_t *command = k95_command(self);
        if(command == NULL)
            return -1;
        player = owner->owner;
        if(command->data.f16 != -1) {
            if(player->resources == NULL || command->data.f16 < 0 ||
               (size_t)command->data.f16 >= player->resource_count)
                return k87_error("missing owner player resource command+16");
            rate = player->resources[command->data.f16];
        } else {
            rate = 1.0f;
        }
    }
    gained = amount * rate;
    if(owner->master == NULL)
        return k87_error("missing owner master");
    total = gained + owner->carried_amount;
    capacity = (float)owner->master->f54 * rate;
    if(!(total <= capacity)) {
        float excess = total - capacity;
        amount = amount - excess / rate;
        gained = gained - excess;
    }
    if(view->object_vt94 == NULL)
        return k87_error("missing object vt+94");
    if(view->object_vt94(self->target, 1, 0, -amount) < 0)
        return -1;
    if((target = self->target) == NULL || (owner = k87_owner(self)) == NULL)
        return k87_error("missing kind0x95 target/owner after vt+94");
    owner->carried_resource = target->carried_resource;
    target = self->target;
    if(target->carried_amount <= 0.0f) {
        if(target->vtable == NULL || target->vtable->state3 == NULL)
            return k87_error("missing target vt+80");
        if(target->vtable->state3(target) < 0)
            return -1;
    }
    if((owner = k87_owner(self)) == NULL || view->object_vt94(owner, 1, 0, gained) < 0)
        return -1;
    if((owner = k87_owner(self)) == NULL)
        return -1;
    if(!(fabsf(owner->carried_amount - capacity) < 0.5f)) {
        if((target = self->target) == NULL)
            return k87_error("missing kind0x95 target");
        if(!(target->carried_amount <= 0.0f))
            return 0;
        if(k95_vt150(view, owner, target, &kept) < 0)
            return -1;
        if(kept != 0)
            return 0;
    }
    return k87_state(self, 8, queue) < 0 ? -1 : 0;
}

static int k95_drop_off(ps2_action_state_t *self, const ps2_action_k87_view_t *view) {
    const ps2_action_queue_view_t *queue = view->queue;
    const ps2_object_task_t *command;
    ps2_object_t *owner;
    ps2_object_player_t *player;
    float distance;
    int32_t amount;
    if(self->secondary == NULL)
        return k87_state(self, 8, queue) < 0 ? -1 : 0;
    if((owner = k87_owner(self)) == NULL ||
       ps2_func_2690D0(owner, self->secondary, &distance) < 0)
        return -1;
    if(!(distance <= 1.0f))
        return k95_refresh(self);
    if((command = k95_command(self)) == NULL)
        return -1;
    if(command->sounds[1] != NULL) {
        if(view->func_25F6E0 == NULL)
            return k87_error("missing 25F6E0");
        if(view->func_25F6E0(command->sounds[1], 0, 0, -1, -1) < 0)
            return -1;
    }
    if((owner = k87_owner(self)) == NULL)
        return -1;
    owner->carried_amount = (float)ps2_func_123350(0.5f + owner->carried_amount);
    player = owner->owner;
    if(player == NULL || player->vtable == NULL || player->vtable->add_resource == NULL)
        return k87_error("missing owner player vt+7C");
    if(player->vtable->add_resource(player, owner->carried_resource, owner->carried_amount,
                                    1) < 0)
        return -1;
    if((owner = k87_owner(self)) == NULL)
        return -1;
    amount = ps2_func_123350(owner->carried_amount);
    if(view->player_vt60 == NULL)
        return k87_error("missing owner player vt+60");
    if(view->player_vt60(owner->owner, owner->id, owner->carried_resource, amount) < 0)
        return -1;
    if((owner = k87_owner(self)) == NULL || k87_set_resource(owner, -1, 0.0f) < 0)
        return -1;
    if(self->target != NULL) {
        if(k87_target(self, NULL, 1) < 0)
            return -1;
        return k87_state(self, 4, queue) < 0 ? -1 : 0;
    }
    if(!(self->x == -1.0f) && !(self->y == -1.0f)) {
        if((command = k95_command(self)) == NULL)
            return -1;
        if(command->data.f28 != 0)
            return k87_state(self, 0xB, queue) < 0 ? -1 : 0;
    }
    return k95_player_state(self, 1, 2, queue) < 0 ? -1 : 0;
}

static int k95_state8(ps2_action_state_t *self, const ps2_action_k87_view_t *view) {
    const ps2_action_queue_view_t *queue = view->queue;
    float timer = k87_f2C(self);
    int32_t result;
    if(timer < 0.0f) {
        float step;
        if(k87_world_step(self, view, &step) < 0)
            return -1;
        timer = timer + step;
        k87_set_f2C(self, timer);
        if(timer <= 0.0f)
            return 0;
        self->f2C = 0;
        return k87_state(self, 8, queue) < 0 ? -1 : 0;
    }
    if(k87_children(self, queue, &result) < 0)
        return -1;
    switch(result) {
        case 1: case 2:
            return k95_drop_off(self, view);
        case 3: case 4: case 5:
            return k95_refresh(self);
        default:
            return 0;
    }
}

int ps2_func_361BF0(ps2_action_state_t *self, const ps2_action_k87_view_t *view) {
    const ps2_action_queue_view_t *queue;
    ps2_object_t *target, *owner;
    int32_t result;
    int r;
    if(self == NULL || view == NULL)
        return k87_error("invalid func_361BF0 action/view");
    queue = view->queue;
    if(self->target_id != -1) {
        if((r = k87_missing(self, self->target_id)) < 0)
            return -1;
        if(r && k87_target(self, NULL, 0) < 0)
            return -1;
    }
    if(self->secondary_id != -1) {
        if((r = k87_missing(self, self->secondary_id)) < 0)
            return -1;
        if(r && k87_target(self, NULL, 1) < 0)
            return -1;
    }
    target = self->target;
    if(target != NULL && target->state >= 7 && k87_target(self, NULL, 0) < 0)
        return -1;
    target = self->secondary;
    if(target != NULL && target->state >= 7 && k87_target(self, NULL, 1) < 0)
        return -1;
    target = self->target;
    if(target != NULL && target->f1C != NULL && target->f1C != self->owner &&
       k87_target(self, NULL, 0) < 0)
        return -1;
    switch(self->f0C) {
        case 0x0D:
            if((owner = k87_owner(self)) == NULL || k87_notify(owner, 0x1F9, 0x278) < 0 ||
               k95_player_state(self, 1, 2, queue) < 0)
                return -1;
            return 3;
        case 0x01:
            return 1;
        case 0x02:
            return 0;
        case 0x08:
            return k95_state8(self, view);
        case 0x07:
            return k95_state7(self, view);
        case 0xCA:
            return k95_stateCA(self, view);
        case 0x06:
            return k95_state6(self, view);
        case 0x04:
            return k95_state4(self, view);
        case 0x0F: case 0x0B:
            if(k87_children(self, queue, &result) < 0)
                return -1;
            switch(result) {
                case 1: case 2: case 5:
                    if(self->f0C == 0xB)
                        return k87_state(self, 3, queue) < 0 ? -1 : 0;
                    return k95_player_state(self, 1, 2, queue) < 0 ? -1 : 0;
                case 3:
                    return k95_player_state(self, 0xD, 3, queue) < 0 ? -1 : 0;
                case 4:
                    if(k87_target(self, NULL, 0) < 0)
                        return -1;
                    return k87_state(self, self->f0C == 0xB ? 0xB : 0xF, queue) < 0 ? -1 : 0;
                default:
                    return 0;
            }
        case 0x03:
            return k95_state3(self, view);
        default:
            return 0;
    }
}

int ps2_func_362A00(ps2_action_state_t *self, const ps2_action_queue_view_t *view) {
    if(self == NULL)
        return k87_error("invalid func_362A00 action");
    return k87_state(self, 2, view) < 0 ? -1 : 1;
}

int ps2_func_362BE0(ps2_action_state_t *self, ps2_object_t *target, float x, float y,
                    float z, const ps2_action_k87_view_t *view) {
    const ps2_action_queue_view_t *queue;
    ps2_action_k7A_view_t k7a;
    ps2_object_t *owner;
    int32_t site;
    if(self == NULL || view == NULL)
        return k87_error("invalid func_362BE0 action/view");
    queue = view->queue;
    if(target == NULL) {
        self->x = x; self->y = y; self->z = z;
        if(k87_target(self, NULL, 0) < 0 || k87_state(self, 0xF, queue) < 0)
            return -1;
        return 1;
    }
    if(target == self->target &&
       (self->f0C == 4 || self->f0C == 6 || self->f0C == 7))
        return 1;
    if((owner = k87_owner(self)) == NULL)
        return -1;
    switch(owner->carried_resource) {
        case 0: site = 0x44; break;
        case 1: site = 0x232; break;
        case 2: case 3: case 0x38: site = 0x248; break;
        default: site = -1; break;
    }
    if(target->owner == owner->owner) {
        if(target->master == NULL)
            return k87_error("missing func_362BE0 target master");
        if(target->master->id == 0x6D || target->master->id == site) {
            self->f2C = 0;
            if(k87_target(self, NULL, 0) < 0)
                return -1;
            self->x = -1.0f; self->y = -1.0f; self->z = -1.0f;
            if(k87_target(self, target, 1) < 0 || k87_state(self, 8, queue) < 0)
                return -1;
            return 1;
        }
    }
    if(k87_target(self, target, 0) < 0)
        return -1;
    self->x = target->x; self->y = target->y; self->z = target->z;
    if(k87_target(self, NULL, 1) < 0)
        return -1;
    memset(&k7a, 0, sizeof k7a);
    k7a.action_362DF0 = view->func_362DF0;
    if(ps2_func_347C30(self, 0, &k7a) < 0 || k87_state(self, 4, queue) < 0)
        return -1;
    return 1;
}
