#include "ps2_action_k7C.h"
#include "ps2_tribe.h"

#include <stdio.h>
#include <string.h>

static int k7C_error(const char *message) {
    fprintf(stderr, "ps2 action k7C: %s\n", message);
    return -1;
}

static int k7C_state(ps2_action_state_t *self, int32_t state,
                     const ps2_action_queue_view_t *queue) {
    if(self->methods == NULL || self->methods->set_state == NULL)
        return k7C_error("missing original action vt+64");
    return self->methods->set_state(self, state, queue) < 0 ? -1 : 1;
}

static int k7C_target(ps2_action_state_t *self, ps2_object_t *target, int secondary) {
    int (*method)(ps2_action_state_t *, ps2_object_t *);
    if(self->methods == NULL)
        return k7C_error("missing original action methods");
    method = secondary ? self->methods->set_secondary : self->methods->set_target;
    if(method == NULL)
        return k7C_error(secondary ? "missing original action vt+60"
                                   : "missing original action vt+5C");
    return method(self, target) < 0 ? -1 : 1;
}

static float k7C_timer(const ps2_action_state_t *self) {
    float value;
    memcpy(&value, &self->f2C, sizeof value);
    return value;
}

static void k7C_set_timer(ps2_action_state_t *self, float value) {
    memcpy(&self->f2C, &value, sizeof value);
}

static ps2_object_player_t *k7C_player(const ps2_action_state_t *self) {
    if(self->owner == NULL || self->owner->owner == NULL) {
        k7C_error("missing original action owner/player");
        return NULL;
    }
    return self->owner->owner;
}

static int k7C_lookup(const ps2_action_state_t *self, int32_t id, ps2_object_t **out) {
    ps2_object_player_t *player = k7C_player(self);
    if(player == NULL || player->registry == NULL)
        return k7C_error("missing original owner world");
    *out = ps2_func_332E60(player->registry, id);
    return 1;
}

static int k7C_master(const ps2_object_player_t *player, int32_t id,
                      const ps2_object_master_t **out) {
    if(player->master == NULL || id < 0 || (size_t)id >= player->master_count)
        return k7C_error("invalid original player master index");
    *out = player->master[id];
    return 1;
}

static int k7C_change_master(ps2_object_t *owner, const ps2_object_master_t *master,
                             const ps2_action_queue_view_t *queue) {
    if(owner->vtable == NULL || owner->vtable->change_master == NULL)
        return k7C_error("missing original owner vt+68");
    return owner->vtable->change_master(owner, master, queue) < 0 ? -1 : 1;
}

static int k7C_children(ps2_action_state_t *self, const ps2_action_queue_view_t *queue) {
    int result;
    if(queue == NULL || queue->update_list_18 == NULL || self->children == NULL)
        return k7C_error("missing original action child-list vt+18");
    if((result = queue->update_list_18(self->children, queue)) < 0)
        return -1;
    return result & 0xFF;
}

/* Shared state6 work step of 35FE20/365210: returns1 when the owner master
 * build time is reached, 0 otherwise. */
static int k7C_work(ps2_action_state_t *self, const ps2_action_k7C_view_t *view) {
    float work;
    if(view->game_f9C4 == NULL)
        return k7C_error("missing original game+9C4");
    if(self->owner == NULL || self->owner->master == NULL)
        return k7C_error("missing original action owner master");
    if(*view->game_f9C4 != 0) {
        work = 1000.0f;
    } else {
        if(k7C_player(self) == NULL)
            return -1;
        if(view->world_step == NULL)
            return k7C_error("missing original owner world+AC step");
        work = self->owner->master->fD4 * *view->world_step;
    }
    k7C_set_timer(self, k7C_timer(self) + work);
    return !(k7C_timer(self) < (float)self->owner->master->build_time);
}

int ps2_func_35FE20(ps2_action_state_t *self, const ps2_action_k7C_view_t *view) {
    const ps2_object_master_t *master;
    ps2_object_player_t *player;
    ps2_object_t *owner;
    int16_t id;
    int r;
    if(self == NULL || view == NULL)
        return k7C_error("invalid func_35FE20 action/view");
    switch(self->f0C) {
        case 0xD: case 1: return 1;
        case 6: break;
        default: return 0;
    }
    if((r = k7C_work(self, view)) <= 0)
        return r;
    if(k7C_state(self, 1, view->queue) < 0)
        return -1;
    owner = self->owner;
    if(owner == NULL || owner->master == NULL)
        return k7C_error("missing original action owner master");
    id = owner->master->f1A2;
    if(id == -1)
        return 1;
    if((player = k7C_player(self)) == NULL || k7C_master(player, id, &master) < 0)
        return -1;
    if(master != NULL) {
        self->transform_f58 = 2;
        if(k7C_change_master(self->owner, master, view->queue) < 0)
            return -1;
    }
    return 1;
}

int ps2_func_35FF60(ps2_action_state_t *self, const ps2_action_queue_view_t *queue) {
    if(self == NULL)
        return k7C_error("invalid func_35FF60 action");
    return k7C_state(self, 1, queue) < 0 ? -1 : 1;
}

static int k7D_complete(ps2_action_state_t *self, const ps2_action_k7C_view_t *view) {
    const ps2_object_master_t *master, *part;
    ps2_object_player_t *player;
    ps2_object_t *owner, *target, *created;
    ps2_behavior_slot_t *slot;
    float y, value;
    owner = self->owner;
    if(owner->vtable == NULL || owner->vtable->set_graphic == NULL)
        return k7C_error("missing original owner vt+4C");
    if(owner->vtable->set_graphic(owner, view->queue != NULL ? view->queue->graphics : NULL,
                                  owner->master->standing_graphic) < 0)
        return -1;
    if((master = self->owner->master) == NULL)
        return k7C_error("missing original owner master");
    for(int i = 0; i < 4; ++i) {
        int16_t id = master->f178[i];
        if(id == -1)
            continue;
        owner = self->owner;
        if((player = k7C_player(self)) == NULL || k7C_master(player, id, &part) < 0)
            return -1;
        if(part == NULL || part->create == NULL)
            return k7C_error("missing original part master+A0 vt+34");
        created = part->create(part, player, owner->x + master->f180[i],
                               owner->y + master->f190[i], owner->z);
        self->owner->child[i] = created;
        if(created != NULL) {
            created->f130 = self->owner;
            created->hitpoints = self->owner->hitpoints;
        }
    }
    self->transform_f58 = 2;
    if(k7C_state(self, 1, view->queue) < 0)
        return -1;
    if((target = self->target) == NULL)
        return 1;
    owner = self->owner;
    y = target->y;
    if(owner->vtable == NULL || owner->vtable->get_behavior == NULL)
        return k7C_error("missing original owner vt+164");
    if(owner->vtable->get_behavior(owner, &slot) < 0)
        return -1;
    if(view->object_vt124 == NULL)
        return k7C_error("missing original owner vt+124");
    if(view->object_vt124(owner, &value) < 0)
        return -1;
    if(slot == NULL || slot->state == NULL)
        return k7C_error("missing original owner vt+164 behavior state");
    if(view->behavior_1C == NULL)
        return k7C_error("missing original behavior state vt+1C");
    if(owner->owner == NULL)
        return k7C_error("missing original owner player");
    if(view->behavior_1C(slot->state, (int16_t)owner->owner->number, 0x2BC, target->id, 0, 0,
                         0x32, target->x, y, y, value) < 0)
        return -1;
    return 1;
}

int ps2_func_365210(ps2_action_state_t *self, const ps2_action_k7C_view_t *view) {
    ps2_object_t *found;
    float distance;
    int r;
    if(self == NULL || view == NULL)
        return k7C_error("invalid func_365210 action/view");
    if(self->target != NULL && self->target_id == -1)
        self->target = NULL;
    if(self->target_id != -1) {
        if(k7C_lookup(self, self->target_id, &found) < 0)
            return -1;
        if(found == NULL || (self->target != NULL && self->target->state >= 3)) {
            if(k7C_target(self, NULL, 0) < 0)
                return -1;
        }
    }
    switch(self->f0C) {
        case 1: case 0xD: return 1;
        case 6:
            if((r = k7C_work(self, view)) <= 0)
                return r;
            return k7D_complete(self, view);
        case 0xB: break;
        default: return 0;
    }
    if((r = k7C_children(self, view->queue)) < 0)
        return -1;
    switch(r) {
        case 1: case 2:
            return k7C_state(self, 6, view->queue) < 0 ? -1 : 0;
        case 4:
            if(k7C_target(self, NULL, 0) < 0 || k7C_state(self, 0xB, view->queue) < 0)
                return -1;
            return 0;
        case 0: case 3: break;
        default: return 0;
    }
    if(self->target != NULL) {
        if(ps2_func_2690D0(self->owner, self->target, &distance) < 0)
            return -1;
        if(distance <= self->f44)
            return k7C_state(self, 6, view->queue) < 0 ? -1 : 0;
        if(r != 3)
            return 0;
        return k7C_state(self, 0xD, view->queue) < 0 ? -1 : 0;
    }
    if(r == 3)
        return k7C_state(self, 6, view->queue) < 0 ? -1 : 0;
    if(ps2_func_269190(self->owner, self->x, self->y, 0.0f, &distance) < 0)
        return -1;
    if(distance <= self->f44)
        return k7C_state(self, 6, view->queue) < 0 ? -1 : 0;
    return 0;
}

int ps2_func_365650(ps2_action_state_t *self, const ps2_action_queue_view_t *queue) {
    if(self == NULL)
        return k7C_error("invalid func_365650 action");
    return k7C_state(self, 1, queue) < 0 ? -1 : 1;
}

int ps2_func_35F600(ps2_action_state_t *self, const ps2_action_k7C_view_t *view) {
    (void)self; (void)view;
    return 0;
}

int ps2_func_35F700(ps2_action_state_t *self, const ps2_action_queue_view_t *queue) {
    if(self == NULL)
        return k7C_error("invalid func_35F700 action");
    return k7C_state(self, 2, queue) < 0 ? -1 : 1;
}

int ps2_func_35F8B0(ps2_action_state_t *self, ps2_object_t *target, float x, float y,
                    float z, const ps2_action_queue_view_t *queue) {
    ps2_object_t *owner;
    if(self == NULL)
        return k7C_error("invalid func_35F8B0 action");
    if(target == NULL) {
        self->x = x; self->y = y; self->z = z;
        if(k7C_target(self, NULL, 0) < 0 || k7C_state(self, 0xB, queue) < 0)
            return -1;
        return 1;
    }
    if(target == self->target && (self->f0C == 4 || self->f0C == 6 || self->f0C == 7))
        return 1;
    owner = self->owner;
    if(owner == NULL)
        return k7C_error("missing original action owner");
    if(target->owner == owner->owner) {
        if(owner->master == NULL || target->master == NULL)
            return k7C_error("missing original func_35F8B0 master");
        if(target->master->id == owner->master->fD8) {
            if(k7C_target(self, target, 1) < 0 || k7C_state(self, 8, queue) < 0)
                return -1;
            return 1;
        }
    }
    if(k7C_target(self, target, 0) < 0 || k7C_state(self, 4, queue) < 0)
        return -1;
    return 1;
}

/* Original35E7C0 state6 replacement masters for target masters0x11D..0x12A
 * (index = master - 0x11D); 0 marks the genuine no-op entries. */
static const int16_t k84_masters[14] = {
    0x11E, 0, 0x12C, 0x12D, 0x12E, 0x12F, 0, 0x130, 0, 0x131, 0x132, 0x133, 0x134, 0x135};

static int k84_retire(ps2_action_state_t *self) {
    ps2_object_t *found;
    if(self->target_id != -1) {
        if(k7C_lookup(self, self->target_id, &found) < 0)
            return -1;
        if(found == NULL && k7C_target(self, NULL, 0) < 0)
            return -1;
    }
    if(self->secondary_id != -1) {
        if(k7C_lookup(self, self->secondary_id, &found) < 0)
            return -1;
        if(found == NULL && k7C_target(self, NULL, 1) < 0)
            return -1;
    }
    if(self->target != NULL && self->target->state >= 7 && k7C_target(self, NULL, 0) < 0)
        return -1;
    if(self->secondary != NULL && self->secondary->state >= 7 && k7C_target(self, NULL, 1) < 0)
        return -1;
    return 1;
}

static int k84_state4(ps2_action_state_t *self, const ps2_action_k7C_view_t *view) {
    float timer;
    int r;
    if(self->target != NULL && self->target->master == NULL)
        return k7C_error("missing original func_35E7C0 target master");
    if(self->target == NULL || self->target->master->unit_class != 0x2A)
        return k7C_state(self, 0xD, view->queue) < 0 ? -1 : 0;
    timer = k7C_timer(self);
    if(timer < 0.0f) {
        if(view->world_step == NULL)
            return k7C_error("missing original owner world+AC step");
        timer = timer + *view->world_step;
        k7C_set_timer(self, timer);
        if(timer <= 0.0f)
            return 0;
        self->f2C = 0;
        return k7C_state(self, self->target != NULL ? 4 : 0xD, view->queue) < 0 ? -1 : 0;
    }
    if((r = k7C_children(self, view->queue)) < 0)
        return -1;
    switch(r) {
        case 1: case 2:
            return k7C_state(self, 6, view->queue) < 0 ? -1 : 0;
        case 5:
            if(k7C_target(self, NULL, 0) < 0 || k7C_state(self, 0xD, view->queue) < 0)
                return -1;
            return 0;
        case 3: case 4:
            self->f2C = 0xBF000000u;
            return 0;
        default: return 0;
    }
}

static int k84_state6(ps2_action_state_t *self, const ps2_action_k7C_view_t *view) {
    const ps2_object_master_t *master;
    ps2_object_player_t *player;
    ps2_object_t *target = self->target, *owner;
    int16_t id, replacement;
    if(target == NULL)
        return 0;
    if(target->master == NULL)
        return k7C_error("missing original func_35E7C0 target master");
    id = target->master->id;
    if(view->object_vt7C == NULL)
        return k7C_error("missing original target vt+7C");
    if(view->object_vt7C(target) < 0 || k7C_target(self, NULL, 0) < 0)
        return -1;
    if((player = k7C_player(self)) == NULL)
        return -1;
    if(view->game_vt44 == NULL)
        return k7C_error("missing original game vt+44");
    if(view->game_vt44(view->game, 0x8C, player->number, self->owner->id, 0, 0) < 0)
        return -1;
    if(id < 0x11D || id > 0x12A || (replacement = k84_masters[id - 0x11D]) == 0)
        return 0;
    owner = self->owner;
    if((player = k7C_player(self)) == NULL || k7C_master(player, replacement, &master) < 0 ||
       k7C_change_master(owner, master, view->queue) < 0)
        return -1;
    return 1;
}

int ps2_func_35E7C0(ps2_action_state_t *self, const ps2_action_k7C_view_t *view) {
    ps2_object_t *owner;
    if(self == NULL || view == NULL)
        return k7C_error("invalid func_35E7C0 action/view");
    if(k84_retire(self) < 0)
        return -1;
    switch(self->f0C) {
        case 0xD:
            owner = self->owner;
            if(owner == NULL || owner->vtable == NULL || owner->vtable->notify_event == NULL)
                return k7C_error("missing original owner vt+168");
            if(owner->vtable->notify_event(owner, owner->id, owner->id, 0x1F9, 0x267, 0, 0) < 0 ||
               k7C_state(self, 2, view->queue) < 0)
                return -1;
            return 3;
        case 1: return 1;
        case 6: return k84_state6(self, view);
        case 4: return k84_state4(self, view);
        default: return 0;
    }
}

int ps2_func_35ECE0(ps2_action_state_t *self, const ps2_action_queue_view_t *queue) {
    if(self == NULL)
        return k7C_error("invalid func_35ECE0 action");
    return k7C_state(self, 2, queue) < 0 ? -1 : 1;
}

int ps2_func_35EDA0(ps2_action_state_t *self, ps2_object_t *target, float x, float y,
                    float z, const ps2_action_queue_view_t *queue) {
    (void)x; (void)y; (void)z;
    if(self == NULL)
        return k7C_error("invalid func_35EDA0 action");
    if(target != NULL && target->master == NULL)
        return k7C_error("missing func_35EDA0 target master");
    if(target != NULL && target->master->unit_class == 0x2A) {
        if(target == self->target)
            return 1;
        if(k7C_target(self, target, 0) < 0 || k7C_state(self, 4, queue) < 0)
            return -1;
    } else if(k7C_state(self, 0xD, queue) < 0) {
        return -1;
    }
    return 1;
}
