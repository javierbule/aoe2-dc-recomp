#include "ps2_action_gather.h"
#include "ps2_math.h"
#include "ps2_tribe.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int gather_error(const char *message) {
    fprintf(stderr, "ps2 action gather: %s\n", message);
    return -1;
}

/* 34DCA0/34DD30 and 35C2B0/35C320 choose the same carried graphic. */
int ps2_action_gather_graphic(const ps2_action_state_t *action, int walking,
                             const struct ps2_graphic **out) {
    if(action == NULL || action->command == NULL || action->owner == NULL ||
       action->owner->master == NULL || out == NULL)
        return gather_error("missing task, worker master or graphic output");
    const ps2_object_task_t *task = action->command;
    const ps2_object_t *worker = action->owner;
    if(task->data.f14 != -1 && worker->carried_resource == task->data.f14 &&
       ps2_func_123350(worker->carried_amount) > 0 && task->graphics[3] != NULL)
        *out = task->graphics[3];
    else
        *out = walking ? task->graphics[0] : worker->master->standing_graphic;
    return 1;
}

static float gather_timer(const ps2_action_state_t *self) {
    float value;
    memcpy(&value, &self->f2C, sizeof value);
    return value;
}

static void gather_set_timer(ps2_action_state_t *self, float value) {
    memcpy(&self->f2C, &value, sizeof value);
}

static int gather_target(ps2_action_state_t *self, ps2_object_t *target, int secondary) {
    int (*method)(ps2_action_state_t *, ps2_object_t *);
    if(self->methods == NULL)
        return gather_error("missing kind5 action methods");
    method = secondary ? self->methods->set_secondary : self->methods->set_target;
    if(method == NULL)
        return gather_error(secondary ? "missing kind5 action vt+60" : "missing kind5 action vt+5C");
    return method(self, target) < 0 ? -1 : 1;
}

static int gather_state(ps2_action_state_t *self, int32_t state,
                        const ps2_action_queue_view_t *queue) {
    if(self->methods == NULL || self->methods->set_state == NULL)
        return gather_error("missing kind5 action vt+64");
    return self->methods->set_state(self, state, queue) < 0 ? -1 : 1;
}

/* Every original access reloads action+08. */
static ps2_object_t *gather_owner(const ps2_action_state_t *self) {
    if(self->owner == NULL)
        gather_error("missing kind5 action owner");
    return self->owner;
}

static ps2_object_player_t *gather_player(const ps2_action_state_t *self) {
    ps2_object_t *owner = gather_owner(self);
    if(owner == NULL)
        return NULL;
    if(owner->owner == NULL)
        gather_error("missing kind5 owner player");
    return owner->owner;
}

static const ps2_object_master_t *gather_master(const ps2_object_t *object) {
    if(object->master == NULL)
        gather_error("missing kind5 object master");
    return object->master;
}

/* Original 202B10: the player's first word. */
static int gather_player_f00(const ps2_action_state_t *self, int32_t *value) {
    ps2_object_player_t *player = gather_player(self);
    if(player == NULL)
        return -1;
    *value = player->resource_f00;
    return 1;
}

/* Original 1471E0: signed16 state+66. */
static int32_t gather_func_1471E0(const ps2_behavior_state_t *self) {
    return self->f60[3];
}

static int gather_lookup(const ps2_action_state_t *self, int32_t id, ps2_object_t **object) {
    ps2_object_player_t *player = gather_player(self);
    if(player == NULL)
        return -1;
    if(player->registry == NULL)
        return gather_error("missing kind5 owner world");
    *object = ps2_func_332E60(player->registry, id);
    return 1;
}

static int gather_children(ps2_action_state_t *self, const ps2_action_gather_view_t *view,
                           int32_t *result) {
    int value;
    if(self->children == NULL)
        return gather_error("missing kind5 child action list");
    if(view->queue->update_list_18 == NULL)
        return gather_error("missing kind5 child list vt+18");
    value = view->queue->update_list_18(self->children, view->queue);
    if(value < 0)
        return -1;
    *result = value & 0xFF;
    return 1;
}

static int gather_notify(ps2_object_t *owner, int32_t event, int32_t value0,
                         int32_t value1, int32_t value2) {
    if(owner->vtable == NULL || owner->vtable->notify_event == NULL)
        return gather_error("missing kind5 owner vt+168");
    return owner->vtable->notify_event(owner, owner->id, owner->id, event, value0, value1,
                                       value2) < 0 ? -1 : 1;
}

static int gather_refresh(ps2_action_state_t *self) {
    ps2_object_t *owner;
    gather_set_timer(self, -3.0f);
    owner = gather_owner(self);
    if(owner == NULL)
        return -1;
    if(owner->vtable == NULL || owner->vtable->refresh_ghosts == NULL)
        return gather_error("missing kind5 owner vt+2E0");
    return owner->vtable->refresh_ghosts(owner) < 0 ? -1 : 1;
}

static int gather_object_94(const ps2_action_gather_view_t *view, ps2_object_t *object,
                            int32_t a1, float amount) {
    if(object == NULL)
        return gather_error("missing kind5 vt+94 object");
    if(view->object_94 == NULL)
        return gather_error("missing kind5 object vt+94");
    return view->object_94(object, a1, 0, amount) < 0 ? -1 : 1;
}

static int gather_object_150(const ps2_action_gather_view_t *view, ps2_object_t *owner,
                             const ps2_object_t *target, int32_t *result) {
    const ps2_object_master_t *master = gather_master(target);
    if(master == NULL)
        return -1;
    if(view->object_150 == NULL)
        return gather_error("missing kind5 object vt+150");
    if(view->object_150(owner, master->id, result) < 0)
        return -1;
    *result &= 0xFF;
    return 1;
}

static int gather_game_44(ps2_action_state_t *self, const ps2_action_gather_view_t *view) {
    ps2_object_t *owner = gather_owner(self);
    if(owner == NULL)
        return -1;
    if(owner->owner == NULL)
        return gather_error("missing kind5 owner player");
    if(view->game_44 == NULL)
        return gather_error("missing kind5 game vt+44");
    return view->game_44(view->game, 0x7F, owner->owner->number, owner->id, 0, 0) < 0 ? -1 : 1;
}

/* Shared tail: villager masters 0x103/0xD6, or 0xD carrying task0x31,
 * select state0xF2; others the supplied state. */
static int gather_fallback(ps2_action_state_t *self, int32_t state,
                           const ps2_action_gather_view_t *view) {
    ps2_object_t *owner = gather_owner(self);
    const ps2_object_master_t *master;
    if(owner == NULL || (master = gather_master(owner)) == NULL)
        return -1;
    if(master->id == 0x103 || master->id == 0xD6 ||
       (master->id == 0xD && self->gather_f50 == 0x31))
        state = 0xF2;
    return gather_state(self, state, view->queue) < 0 ? -1 : 0;
}

static int gather_timer_tick(ps2_action_state_t *self, const ps2_action_gather_view_t *view,
                             int *expired) {
    float timer = gather_timer(self) + view->step;
    gather_set_timer(self, timer);
    *expired = !(timer <= 0.0f);
    return 1;
}

static int gather_search(ps2_action_state_t *self, const ps2_action_gather_view_t *view) {
    ps2_object_t *owner, *found = NULL;
    const ps2_object_master_t *master;
    int expired;
    if(!(gather_timer(self) < 0.0f))
        return 0;
    gather_timer_tick(self, view, &expired);
    if(!expired)
        return 0;
    gather_set_timer(self, -10.0f);
    if(self->secondary != NULL) {
        if((owner = gather_owner(self)) == NULL)
            return -1;
        return gather_notify(owner, 0x202, 0x261, self->gather_f50, self->secondary->id) < 0 ? -1 : 0;
    }
    if((owner = gather_owner(self)) == NULL || (master = gather_master(owner)) == NULL)
        return -1;
    if(master->fD8 == -1)
        return gather_notify(owner, 0x202, 0x261, self->gather_f50, -1) < 0 ? -1 : 0;
    if(owner->owner == NULL)
        return gather_error("missing kind5 owner player");
    if(view->find_1EC080 == NULL)
        return gather_error("missing kind5 object search 1EC080");
    if(view->find_1EC080(&owner->owner->objects, master->fD8, master->fDA, 1, 2, owner,
                         owner->x, owner->y, &found) < 0)
        return -1;
    if((owner = gather_owner(self)) == NULL)
        return -1;
    return gather_notify(owner, 0x202, 0x261, self->gather_f50,
                         found != NULL ? found->id : 0) < 0 ? -1 : 0;
}

static int gather_move(ps2_action_state_t *self, const ps2_action_gather_view_t *view) {
    int32_t result, f00;
    if(gather_children(self, view, &result) < 0)
        return -1;
    switch(result) {
        case 5: case 2: case 1:
            if(self->f0C == 0xF2 && gather_game_44(self, view) < 0)
                return -1;
            if(self->f0C == 0xB)
                return gather_state(self, 3, view->queue) < 0 ? -1 : 0;
            if(gather_player_f00(self, &f00) < 0)
                return -1;
            return gather_state(self, f00 == 1 ? 1 : 2, view->queue) < 0 ? -1 : 0;
        case 3:
            if(self->f0C == 0xF2 && gather_game_44(self, view) < 0)
                return -1;
            if(gather_player_f00(self, &f00) < 0)
                return -1;
            if(f00 == 1)
                return gather_state(self, 0xD, view->queue) < 0 ? -1 : 0;
            return gather_state(self, self->f0C == 0xB ? 3 : 2, view->queue) < 0 ? -1 : 0;
        case 4:
            if(gather_target(self, NULL, 0) < 0)
                return -1;
            return gather_state(self, self->f0C == 0xB ? 0xB : self->f0C == 0xF ? 0xF : 0xF2,
                                view->queue) < 0 ? -1 : 0;
        default:
            return 0;
    }
}

static int gather_approach(ps2_action_state_t *self, const ps2_action_gather_view_t *view) {
    int32_t result, f00;
    int expired;
    if(gather_timer(self) < 0.0f) {
        gather_timer_tick(self, view, &expired);
        if(!expired)
            return 0;
        self->f2C = 0;
        return gather_state(self, self->gather_f6C < 2 ? 0xB : 4, view->queue) < 0 ? -1 : 0;
    }
    if(gather_children(self, view, &result) < 0)
        return -1;
    switch(result) {
        case 1: case 2:
            return gather_state(self, 6, view->queue) < 0 ? -1 : 0;
        case 3:
            if(gather_player_f00(self, &f00) < 0)
                return -1;
            if(f00 == 1)
                return gather_state(self, 0xD, view->queue) < 0 ? -1 : 0;
            return gather_refresh(self) < 0 ? -1 : 0;
        case 5: case 4:
            if(gather_target(self, NULL, 0) < 0)
                return -1;
            return gather_state(self, 0xB, view->queue) < 0 ? -1 : 0;
        default:
            return 0;
    }
}

static int gather_arrive(ps2_action_state_t *self, const ps2_action_gather_view_t *view) {
    ps2_object_t *owner = gather_owner(self), *target;
    int32_t result;
    if(owner == NULL)
        return -1;
    if(self->target == NULL) {
        if(!(owner->carried_amount <= 0.0f))
            return gather_state(self, 8, view->queue) < 0 ? -1 : 0;
        return gather_fallback(self, 3, view);
    }
    if(view->object_2E4 == NULL)
        return gather_error("missing kind5 object vt+2E4");
    if(view->object_2E4(owner, self->target, 0.0f, 0.0f, &result) < 0)
        return -1;
    if(result == 0)
        return 0;
    target = self->target;
    if(target == NULL)
        return gather_error("missing kind5 target after vt+2E4");
    if(target->carried_amount <= 0.0f) {
        if((owner = gather_owner(self)) == NULL ||
           gather_object_150(view, owner, target, &result) < 0)
            return -1;
        if(result == 0) {
            if(gather_target(self, NULL, 0) < 0)
                return -1;
            return gather_fallback(self, 3, view);
        }
    }
    if(gather_state(self, 7, view->queue) < 0)
        return -1;
    self->gather_f68 = 0.0f;
    return 0;
}

static int gather_work(ps2_action_state_t *self, const ps2_action_gather_view_t *view) {
    ps2_object_t *owner, *target;
    ps2_object_player_t *player;
    const ps2_object_master_t *master;
    float amount, gathered, mult, cap, total, over, rest;
    int32_t result;
    uint8_t limit = self->gather_f6C;
    if(limit >= 2 && (int32_t)self->gather_f6D + 1 < (int32_t)limit && view->game_f9C4 == 0) {
        if(gather_owner(self) == NULL)
            return -1;
        self->gather_f68 = self->gather_f68 + view->step;
        if(!(self->gather_f68 < self->gather_f64)) {
            if(self->target == NULL) {
                if((owner = gather_owner(self)) == NULL)
                    return -1;
                if(!(owner->carried_amount <= 0.0f))
                    return gather_state(self, 8, view->queue) < 0 ? -1 : 0;
            }
            self->gather_f6D = (uint8_t)(self->gather_f6D + 1);
            return gather_state(self, 4, view->queue) < 0 ? -1 : 0;
        }
    }
    target = self->target;
    if(target == NULL) {
        if((owner = gather_owner(self)) == NULL)
            return -1;
        return gather_state(self, !(owner->carried_amount <= 0.0f) ? 8 : 3, view->queue) < 0 ? -1 : 0;
    }
    if(view->game_f9C4 != 0)
        amount = target->carried_amount;
    else {
        if(self->command == NULL)
            return gather_error("missing kind5 command");
        if((owner = gather_owner(self)) == NULL || (master = gather_master(owner)) == NULL)
            return -1;
        amount = view->step * (master->fD4 * self->command->data.f1C);
    }
    if(!(amount <= self->target->carried_amount))
        amount = self->target->carried_amount;
    if(self->command == NULL)
        return gather_error("missing kind5 command");
    mult = 1.0f;
    if(self->command->data.f16 != -1) {
        if((player = gather_player(self)) == NULL)
            return -1;
        if(player->resources == NULL || self->command->data.f16 < 0 ||
           (size_t)self->command->data.f16 >= player->resource_count)
            return gather_error("invalid kind5 resource multiplier index");
        mult = player->resources[self->command->data.f16];
    }
    if((owner = gather_owner(self)) == NULL || (master = gather_master(owner)) == NULL)
        return -1;
    gathered = amount * mult;
    total = gathered + owner->carried_amount;
    cap = (float)master->f54 * mult;
    if(!(total <= cap)) {
        over = total - cap;
        rest = over / mult;
        gathered = gathered - over;
        amount = amount - rest;
    }
    if(gather_object_94(view, self->target, 1, -amount) < 0)
        return -1;
    if(self->target == NULL)
        return gather_error("missing kind5 target after vt+94");
    if(self->target->carried_amount < 0.1f) {
        gathered = gathered + (0.01f + self->target->carried_amount);
        if(gather_object_94(view, self->target, 0, 0.0f) < 0)
            return -1;
    }
    if(gather_object_94(view, gather_owner(self), 1, gathered) < 0)
        return -1;
    if((owner = gather_owner(self)) == NULL)
        return -1;
    total = owner->carried_amount;
    rest = fabsf(total - cap);
    if(total < cap && rest < 0.1f) {
        if(self->target == NULL)
            return gather_error("missing kind5 target");
        if(!(self->target->carried_amount < rest)) {
            if(gather_object_94(view, self->target, 1, -rest) < 0 ||
               gather_object_94(view, gather_owner(self), 1, rest) < 0)
                return -1;
        }
    }
    if(!(rest < 0.1f)) {
        if((target = self->target) == NULL)
            return gather_error("missing kind5 target");
        if(!(target->carried_amount <= 0.0f))
            return 0;
        if((owner = gather_owner(self)) == NULL ||
           gather_object_150(view, owner, target, &result) < 0)
            return -1;
        if(result != 0)
            return 0;
    }
    return gather_state(self, 8, view->queue) < 0 ? -1 : 0;
}

static int gather_head(ps2_action_state_t *self, ps2_behavior_slot_t **head) {
    ps2_object_t *owner = gather_owner(self);
    if(owner == NULL)
        return -1;
    if(owner->vtable == NULL || owner->vtable->get_behavior == NULL)
        return gather_error("missing kind5 owner vt+164");
    *head = NULL;
    return owner->vtable->get_behavior(owner, head) < 0 ? -1 : 1;
}

static int gather_head_state(ps2_action_state_t *self, int use_66, int32_t *value,
                             ps2_behavior_slot_t **head) {
    if(gather_head(self, head) < 0)
        return -1;
    if(*head == NULL || (*head)->state == NULL)
        return gather_error("missing kind5 order head state");
    *value = use_66 ? gather_func_1471E0((*head)->state) : ps2_func_1471D0((*head)->state);
    return 1;
}

static int gather_head_168(ps2_action_state_t *self, const ps2_action_gather_view_t *view,
                           int use_66, int32_t *result) {
    ps2_behavior_slot_t *head, *again;
    int32_t value;
    if(gather_head(self, &head) < 0 || gather_head_state(self, use_66, &value, &again) < 0)
        return -1;
    if(head == NULL)
        return gather_error("missing kind5 order head");
    if(view->head_168 == NULL)
        return gather_error("missing kind5 order head vt+168");
    return view->head_168(head, value, result) < 0 ? -1 : 1;
}

static int gather_deposit(ps2_action_state_t *self, const ps2_action_gather_view_t *view) {
    ps2_object_t *owner, *object;
    ps2_object_player_t *player;
    ps2_behavior_slot_t *head;
    float distance;
    int32_t result, resource, value, chosen = -1, f00;
    int expired;
    if(gather_timer(self) < 0.0f) {
        gather_timer_tick(self, view, &expired);
        if(!expired)
            return 0;
        self->f2C = 0;
        return gather_state(self, 8, view->queue) < 0 ? -1 : 0;
    }
    if(gather_children(self, view, &result) < 0)
        return -1;
    switch(result) {
        case 2: case 1:
            break;
        case 5: case 4: case 3:
            return gather_refresh(self) < 0 ? -1 : 0;
        default:
            return 0;
    }
    if(self->secondary == NULL)
        return gather_state(self, 8, view->queue) < 0 ? -1 : 0;
    if(ps2_func_2690D0(gather_owner(self), self->secondary, &distance) < 0)
        return -1;
    if(!(distance <= 1.0f))
        return gather_refresh(self) < 0 ? -1 : 0;
    if(self->command == NULL)
        return gather_error("missing kind5 command");
    if(self->command->sounds[1] != NULL &&
       ps2_func_25F6E0(self->command->sounds[1], view->sounds, 0, 0, -1, -1) < 0)
        return -1;
    resource = self->command->data.f18;
    if(resource == -1) {
        if((owner = gather_owner(self)) == NULL)
            return -1;
        resource = owner->carried_resource;
    }
    if((player = gather_player(self)) == NULL)
        return -1;
    owner = self->owner;
    if(player->vtable == NULL || player->vtable->add_resource == NULL)
        return gather_error("missing kind5 player vt+7C");
    if(player->vtable->add_resource(player, (int16_t)resource, owner->carried_amount, 1) < 0)
        return -1;
    if((owner = gather_owner(self)) == NULL)
        return -1;
    value = ps2_func_123350(owner->carried_amount);
    if((player = gather_player(self)) == NULL)
        return -1;
    owner = self->owner;
    if(view->player_60 == NULL)
        return gather_error("missing kind5 player vt+60");
    if(view->player_60(player, owner->id, (int16_t)resource, value) < 0)
        return -1;
    if((owner = gather_owner(self)) == NULL)
        return -1;
    if(owner->vtable == NULL || owner->vtable->set_resource == NULL)
        return gather_error("missing kind5 owner vt+90");
    if(owner->vtable->set_resource(owner, -1, 0.0f) < 0)
        return -1;
    if(self->target != NULL) {
        if(gather_target(self, NULL, 1) < 0)
            return -1;
        return gather_state(self, 4, view->queue) < 0 ? -1 : 0;
    }
    if(gather_head(self, &head) < 0)
        return -1;
    if(head != NULL) {
        if(gather_head_state(self, 0, &value, &head) < 0)
            return -1;
        if(value != -1) {
            if(gather_head_168(self, view, 0, &result) < 0)
                return -1;
        } else {
            if(gather_head_state(self, 1, &value, &head) < 0)
                return -1;
            if(value != -1) {
                if(gather_head_168(self, view, 1, &result) < 0)
                    return -1;
            } else {
                if(gather_head(self, &head) < 0)
                    return -1;
                if(head == NULL)
                    return gather_error("missing kind5 order head");
                if(view->head_168 == NULL)
                    return gather_error("missing kind5 order head vt+168");
                if(view->head_168(head, self->gather_f50, &result) < 0)
                    return -1;
            }
        }
        if(result != -1) {
            int32_t secondary = -1;
            if(self->secondary != NULL) {
                if(gather_head(self, &head) < 0)
                    return -1;
                if(self->secondary == NULL)
                    return gather_error("missing kind5 secondary after vt+164");
                secondary = self->secondary->id;
            } else if(gather_head(self, &head) < 0)
                return -1;
            if(head == NULL || head->state == NULL)
                return gather_error("missing kind5 order head state");
            if(view->state_4C == NULL)
                return gather_error("missing kind5 order state vt+4C");
            if(view->state_4C(head->state, result, secondary, -1, 0, &chosen) < 0)
                return -1;
        }
    }
    if(chosen != -1) {
        if(gather_lookup(self, chosen, &object) < 0)
            return -1;
        if(object == NULL)
            return 0;
        if(self->methods == NULL || self->methods->retarget == NULL)
            return gather_error("missing kind5 action vt+3C");
        return self->methods->retarget(self, object, object->x, object->y, object->z) < 0 ? -1 : 0;
    }
    if(self->x == -1.0f || self->y == -1.0f) {
        if(gather_player_f00(self, &f00) < 0)
            return -1;
        return gather_state(self, f00 == 1 ? 1 : 2, view->queue) < 0 ? -1 : 0;
    }
    return gather_fallback(self, 0xB, view);
}

static int gather_finish(ps2_action_state_t *self, const ps2_action_gather_view_t *view) {
    ps2_object_t *owner = gather_owner(self);
    int32_t f00;
    if(owner == NULL || gather_notify(owner, 0x1F9, 0x261, 0, 0) < 0 ||
       gather_player_f00(self, &f00) < 0 ||
       gather_state(self, f00 == 1 ? 1 : 2, view->queue) < 0)
        return -1;
    return 3;
}

int ps2_func_34CA90(ps2_action_state_t *self, const ps2_action_gather_view_t *view) {
    ps2_object_t *object;
    if(self == NULL || view == NULL || view->queue == NULL)
        return gather_error("invalid func_34CA90 action/view");
    if(self->target_id != -1) {
        if(gather_lookup(self, self->target_id, &object) < 0)
            return -1;
        if(object == NULL && gather_target(self, NULL, 0) < 0)
            return -1;
    }
    if(self->secondary_id != -1) {
        if(gather_lookup(self, self->secondary_id, &object) < 0)
            return -1;
        if(object == NULL && gather_target(self, NULL, 1) < 0)
            return -1;
    }
    if(self->target != NULL && self->target->state >= 7 && gather_target(self, NULL, 0) < 0)
        return -1;
    if(self->secondary != NULL && self->secondary->state >= 7 && gather_target(self, NULL, 1) < 0)
        return -1;
    switch(self->f0C) {
        case 0xD: return gather_finish(self, view);
        case 1: return 1;
        case 2: return 0;
        case 8: return gather_deposit(self, view);
        case 7: return gather_work(self, view);
        case 6: return gather_arrive(self, view);
        case 4: return gather_approach(self, view);
        case 0xF2: case 0xF: case 0xB: return gather_move(self, view);
        case 3: return gather_search(self, view);
        default: return 0;
    }
}

int ps2_func_34DDD0(ps2_action_state_t *self, const ps2_action_queue_view_t *view) {
    if(self == NULL)
        return gather_error("invalid func_34DDD0 action");
    return gather_state(self, 2, view) < 0 ? -1 : 1;
}

int ps2_func_34DF70(ps2_action_state_t *self, ps2_object_t *target,
                    float x, float y, float z, const ps2_action_queue_view_t *view) {
    const ps2_object_t *rule;
    const ps2_object_master_t *master, *owner_master;
    ps2_object_t *owner;
    if(self == NULL)
        return gather_error("invalid func_34DF70 action");
    if(target == NULL) {
        self->x = x; self->y = y; self->z = z;
        if(gather_target(self, NULL, 0) < 0 || gather_state(self, 0xF, view) < 0)
            return -1;
        return 1;
    }
    if((master = gather_master(target)) == NULL)
        return -1;
    if(target == self->target) {
        switch(self->f0C) {
            case 4: case 6: case 7: case 0xB: case 0xF:
                return 1;
            default:
                break;
        }
    } else if(master->id == 0x31 && target->f3A > 0) {
        if(gather_target(self, NULL, 0) < 0 || gather_state(self, 1, view) < 0)
            return -1;
        return 1;
    }
    rule = target;
    if(master->type == 0x50 && target->f130 != NULL)
        rule = target->f130;
    if((owner = gather_owner(self)) == NULL)
        return -1;
    if(target->owner == owner->owner) {
        if(rule->master == NULL || (owner_master = gather_master(owner)) == NULL)
            return gather_error("missing func_34DF70 rule/owner master");
        if((rule->master->id == owner_master->fD8 || rule->master->id == owner_master->fDA) &&
           !(owner->carried_amount <= 0.0f)) {
            self->f2C = 0;
            if(gather_target(self, NULL, 0) < 0)
                return -1;
            self->x = self->y = self->z = -1.0f;
            if(gather_target(self, target, 1) < 0 || gather_state(self, 8, view) < 0)
                return -1;
            return 1;
        }
    }
    if(gather_target(self, target, 0) < 0)
        return -1;
    self->x = target->x; self->y = target->y; self->z = target->z;
    if(gather_target(self, NULL, 1) < 0 || gather_state(self, 4, view) < 0)
        return -1;
    return 1;
}
