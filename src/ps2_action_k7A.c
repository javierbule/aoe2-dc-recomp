#include "ps2_action_k7A.h"
#include "ps2_math.h"
#include "ps2_random.h"
#include "ps2_tribe.h"

#include <stdio.h>
#include <string.h>

static int k7a_error(const char *message) {
    fprintf(stderr, "ps2 action k7A: %s\n", message);
    return -1;
}

static float k7a_timer(const ps2_action_state_t *self) {
    float value;
    memcpy(&value, &self->f2C, sizeof value);
    return value;
}

static void k7a_set_timer(ps2_action_state_t *self, float value) {
    memcpy(&self->f2C, &value, sizeof value);
}

static int k7a_target(ps2_action_state_t *self, ps2_object_t *target, int secondary) {
    int (*method)(ps2_action_state_t *, ps2_object_t *);
    if(self->methods == NULL)
        return k7a_error("missing action methods");
    method = secondary ? self->methods->set_secondary : self->methods->set_target;
    if(method == NULL)
        return k7a_error(secondary ? "missing action vt+60" : "missing action vt+5C");
    return method(self, target) < 0 ? -1 : 1;
}

static int k7a_state(ps2_action_state_t *self, int32_t state,
                     const ps2_action_queue_view_t *queue) {
    if(self->methods == NULL || self->methods->set_state == NULL)
        return k7a_error("missing action vt+64");
    return self->methods->set_state(self, state, queue) < 0 ? -1 : 1;
}

/* set_state then the original's return value. */
static int k7a_state_ret(ps2_action_state_t *self, int32_t state,
                         const ps2_action_queue_view_t *queue, int result) {
    return k7a_state(self, state, queue) < 0 ? -1 : result;
}

static ps2_object_t *k7a_owner(const ps2_action_state_t *self) {
    if(self->owner == NULL)
        k7a_error("missing action owner");
    return self->owner;
}

static ps2_object_player_t *k7a_player(const ps2_object_t *object) {
    if(object->owner == NULL)
        k7a_error("missing object player");
    return object->owner;
}

static const ps2_object_master_t *k7a_master(const ps2_object_t *object) {
    if(object->master == NULL)
        k7a_error("missing object master");
    return object->master;
}

static const ps2_object_task_t *k7a_command(const ps2_action_state_t *self) {
    if(self->command == NULL)
        k7a_error("missing action command");
    return self->command;
}

/* Original 202B10 on the owner's player: its first word. */
static int k7a_f00(const ps2_action_state_t *self, int32_t *value) {
    ps2_object_t *owner = k7a_owner(self);
    ps2_object_player_t *player;
    if(owner == NULL || (player = k7a_player(owner)) == NULL)
        return -1;
    *value = player->resource_f00;
    return 1;
}

/* set_state(f00 == 1 ? one : other). */
static int k7a_state_f00(ps2_action_state_t *self, int32_t one, int32_t other,
                         const ps2_action_queue_view_t *queue, int result) {
    int32_t f00;
    if(k7a_f00(self, &f00) < 0)
        return -1;
    return k7a_state_ret(self, f00 == 1 ? one : other, queue, result);
}

static int k7a_children(ps2_action_state_t *self, const ps2_action_k7A_view_t *view,
                        int32_t *result) {
    int value;
    if(self->children == NULL)
        return k7a_error("missing child action list");
    if(view->queue->update_list_18 == NULL)
        return k7a_error("missing child list vt+18");
    value = view->queue->update_list_18(self->children, view->queue);
    if(value < 0)
        return -1;
    *result = value & 0xFF;
    return 1;
}

static int k7a_notify(ps2_object_t *owner, int32_t event, int32_t value0,
                      int32_t value1, int32_t value2) {
    if(owner->vtable == NULL || owner->vtable->notify_event == NULL)
        return k7a_error("missing owner vt+168");
    return owner->vtable->notify_event(owner, owner->id, owner->id, event, value0, value1,
                                       value2) < 0 ? -1 : 1;
}

static int k7a_set_resource(ps2_object_t *object, int16_t resource, float amount) {
    if(object->vtable == NULL || object->vtable->set_resource == NULL)
        return k7a_error("missing object vt+90");
    return object->vtable->set_resource(object, resource, amount) < 0 ? -1 : 1;
}

static int k7a_object_94(const ps2_action_k7A_view_t *view, ps2_object_t *object,
                         int32_t a1, float amount) {
    if(view->object_94 == NULL)
        return k7a_error("missing object vt+94");
    return view->object_94(object, a1, 0, amount) < 0 ? -1 : 1;
}

static int k7a_object_360(const ps2_action_k7A_view_t *view, ps2_object_t *object) {
    if(view->object_360 == NULL)
        return k7a_error("missing object vt+360");
    return view->object_360(object) < 0 ? -1 : 1;
}

static int k7a_owner_80(ps2_object_t *owner) {
    if(owner->vtable == NULL || owner->vtable->state3 == NULL)
        return k7a_error("missing owner vt+80");
    return owner->vtable->state3(owner) < 0 ? -1 : 1;
}

static int k7a_terrain(const ps2_action_k7A_view_t *view, ps2_object_t *owner,
                       int32_t terrain) {
    if(view->terrain_270A20 == NULL)
        return k7a_error("missing 270A20 terrain binding");
    return view->terrain_270A20(owner, terrain) < 0 ? -1 : 1;
}

/* Elapsed timer: f2C += step (stored); 1 when the result is not <= 0. */
static int k7a_tick(ps2_action_state_t *self, const ps2_action_k7A_view_t *view) {
    float timer = k7a_timer(self) + view->step;
    k7a_set_timer(self, timer);
    return !(timer <= 0.0f);
}

static int k7a_lookup(const ps2_action_state_t *self, int32_t id, ps2_object_t **object) {
    ps2_object_t *owner = k7a_owner(self);
    ps2_object_player_t *player;
    if(owner == NULL || (player = k7a_player(owner)) == NULL)
        return -1;
    if(player->registry == NULL)
        return k7a_error("missing owner world");
    *object = ps2_func_332E60(player->registry, id);
    return 1;
}

/* Original rng % count with the original's clamp to count-1. */
static int16_t k7a_pick(const int16_t *list, int16_t count) {
    int16_t index = (int16_t)(ps2_func_1AAB30() % count);
    if(!(index < count))
        index = (int16_t)(count - 1);
    return list[index];
}

int ps2_func_2784D0(const ps2_object_t *self, int32_t resource) {
    (void)self;
    switch(resource) {
        case 0: return 4;
        case 3: return 3;
        case 0x38: return 2;
        case 1: return 1;
        case 2: return 0;
        default: return -1;
    }
}

int ps2_func_278530(const ps2_object_t *self, int32_t slot) {
    (void)self;
    switch(slot) {
        case 4: return 0;
        case 3: return 3;
        case 2: return 0x38;
        case 1: return 1;
        case 0: return 2;
        default: return -1;
    }
}

int ps2_func_366510(ps2_action_state_t *self, const ps2_action_k7A_view_t *view) {
    ps2_object_t *owner;
    ps2_object_player_t *player;
    float timer;
    int32_t value;
    if(self == NULL || view == NULL || view->queue == NULL)
        return k7a_error("invalid func_366510 action/view");
    if((owner = k7a_owner(self)) == NULL || (player = k7a_player(owner)) == NULL)
        return -1;
    if(player->fBA6 != 0 && k7a_owner_80(owner) < 0)
        return -1;
    switch(self->f0C) {
        case 2:
            if((owner = k7a_owner(self)) == NULL)
                return -1;
            /* Flag 0x800 marks a site nobody has worked on yet; the port's
             * sites block from the start and have no such flag. */
            if(ps2_func_26AD20(owner, 0x800) == 0 &&
               (owner->state != 0 || owner->construction > 0.0f) &&
               k7a_state(self, 6, view->queue) < 0)
                return -1;
            return 0;
        case 6:
            if((owner = k7a_owner(self)) == NULL)
                return -1;
            if(owner->state == 2 && k7a_state(self, 7, view->queue) < 0)
                return -1;
            return 0;
        case 7:
            break;
        default:
            return 0;
    }
    if(k7a_timer(self) <= 0.0f)
        return 0;
    if((owner = k7a_owner(self)) == NULL || k7a_player(owner) == NULL)
        return -1;
    timer = k7a_timer(self) - 2.0f * view->step;
    k7a_set_timer(self, timer);
    if(timer < 0.0f)
        self->f2C = 0;
    if(view->game_world_9DA0 != 0)
        return 0;
    value = ps2_func_123350(k7a_timer(self));
    if((owner = k7a_owner(self)) == NULL || (player = k7a_player(owner)) == NULL)
        return -1;
    if(view->game_1888B0 == NULL)
        return k7a_error("missing 1888B0");
    if(view->game_1888B0(view->game, player->number, value) < 0)
        return -1;
    if(0.0f == k7a_timer(self)) {
        if((owner = k7a_owner(self)) == NULL || (player = k7a_player(owner)) == NULL)
            return -1;
        if(view->player_204AF0 == NULL)
            return k7a_error("missing 204AF0");
        if(view->player_204AF0(player) < 0)
            return -1;
        if(view->game_world_f32 == NULL)
            return k7a_error("missing game world+32");
        *view->game_world_f32 = 100;
        return 0;
    }
    value = ps2_func_123350(k7a_timer(self));
    if(value < 1000 && self->countdown_f58 == 0) {
        if((owner = k7a_owner(self)) == NULL || (player = k7a_player(owner)) == NULL)
            return -1;
        if(view->game_44 == NULL)
            return k7a_error("missing game vt+44");
        if(view->game_44(view->game, 0x82, player->number, 1000, owner->id, 0) < 0)
            return -1;
        self->countdown_f58 = 1;
    }
    if(value < 500 && self->countdown_f59 == 0) {
        if((owner = k7a_owner(self)) == NULL || (player = k7a_player(owner)) == NULL)
            return -1;
        if(view->game_44 == NULL)
            return k7a_error("missing game vt+44");
        if(view->game_44(view->game, 0x83, player->number, 500, owner->id, 0) < 0)
            return -1;
        self->countdown_f59 = 1;
    }
    return 0;
}

int ps2_func_357330(ps2_action_state_t *self, const ps2_action_k7A_view_t *view) {
    ps2_object_t *owner;
    float timer;
    if(self == NULL || view == NULL || view->queue == NULL)
        return k7a_error("invalid func_357330 action/view");
    switch(self->f0C) {
        case 1:
            return 1;
        case 0x64: case 0x65:
            if((owner = k7a_owner(self)) == NULL)
                return -1;
            if(owner->f3A == 0)
                return k7a_state_ret(self, 0x66, view->queue, 0);
            if(view->object_94 == NULL)
                return k7a_error("missing object vt+94");
            if(view->object_94(owner, 0, 0, 1000.0f) < 0)
                return -1;
            if(self->f0C != 0x64)
                return 0;
            if((owner = k7a_owner(self)) == NULL || k7a_player(owner) == NULL)
                return -1;
            timer = k7a_timer(self) - view->step;
            k7a_set_timer(self, timer);
            if(!(timer <= 0.0f))
                return 0;
            if((owner = k7a_owner(self)) == NULL || k7a_terrain(view, owner, 8) < 0)
                return -1;
            return k7a_state_ret(self, 0x65, view->queue, 0);
        case 0x66: case 0x67:
            if((owner = k7a_owner(self)) == NULL)
                return -1;
            if(owner->f3A != 0)
                return k7a_state_ret(self, 0x64, view->queue, 0);
            if(k7a_player(owner) == NULL)
                return -1;
            timer = k7a_timer(self) - view->step;
            k7a_set_timer(self, timer);
            if(!(timer <= 0.0f))
                return 0;
            if((owner = k7a_owner(self)) == NULL)
                return -1;
            if(self->f0C == 0x66) {
                if(k7a_terrain(view, owner, 7) < 0)
                    return -1;
                return k7a_state_ret(self, 0x67, view->queue, 0);
            }
            if(k7a_owner_80(owner) < 0)
                return -1;
            return k7a_state_ret(self, 1, view->queue, 0);
        default:
            return 0;
    }
}

/* 357EE0 state7, cmd f30 == 1: take from the target player's stockpile. */
static int k7a_take_stock(ps2_action_state_t *self, const ps2_action_k7A_view_t *view) {
    ps2_object_t *owner, *target;
    ps2_object_player_t *player;
    const ps2_object_master_t *master;
    int16_t list[6], count = 0, chosen = -1;
    int32_t flag, slot, i;
    float amount;
    if((owner = k7a_owner(self)) == NULL)
        return -1;
    if(view->object_A0 == NULL)
        return k7a_error("missing owner vt+A0");
    if(view->object_A0(owner, &flag) < 0)
        return -1;
    if(flag != 0) {
        if((owner = k7a_owner(self)) == NULL)
            return -1;
        if(view->attack_1962D0 == NULL)
            return k7a_error("missing 1962D0 attack binding");
        if(view->attack_1962D0(owner) < 0)
            return -1;
        if((owner = k7a_owner(self)) == NULL)
            return -1;
        if(view->object_330 == NULL)
            return k7a_error("missing owner vt+330");
        if(view->object_330(owner, self->target, owner) < 0)
            return -1;
    }
    if((owner = k7a_owner(self)) == NULL || k7a_player(owner) == NULL)
        return -1;
    amount = k7a_timer(self) + view->step;
    k7a_set_timer(self, amount);
    if(amount < 0.0f)
        return 0;
    target = self->target;
    if(target == NULL)
        return k7a_error("missing state7 target");
    if((master = k7a_master(target)) == NULL)
        return -1;
    amount = 10.0f + (float)(ps2_func_1AAB30() % 15);
    if(amount < 10.0f)
        amount = 10.0f;
    else if(!(amount <= 25.0f))
        amount = 25.0f;
    for(i = 0; i < 6; i++) {
        if(master->f1B2[i] != 1)
            continue;
        slot = ps2_func_278530(target, i);
        if((player = k7a_player(target)) == NULL)
            return -1;
        if(player->resources == NULL || slot < 0 || (size_t)slot >= player->resource_count)
            return k7a_error("unchecked target player resource index");
        if(player->resources[slot] <= 0.0f)
            continue;
        list[count] = (int16_t)ps2_func_278530(target, i);
        count = (int16_t)(count + 1);
    }
    if(count > 0)
        chosen = k7a_pick(list, count);
    if(chosen == -1)
        return k7a_state_ret(self, 2, view->queue, 0);
    if((player = k7a_player(target)) == NULL)
        return -1;
    if(player->resources == NULL || chosen < 0 || (size_t)chosen >= player->resource_count)
        return k7a_error("unchecked target player resource index");
    if(!(amount <= player->resources[chosen]))
        amount = player->resources[chosen];
    if(amount <= 0.0f)
        return k7a_state_ret(self, 2, view->queue, 0);
    player->resources[chosen] = player->resources[chosen] - amount;
    if((owner = k7a_owner(self)) == NULL || k7a_set_resource(owner, chosen, amount) < 0)
        return -1;
    return k7a_state_ret(self, 8, view->queue, 0);
}

/* 357EE0 state7, cmd f30 != 1: take from the target's carried/slot stores. */
static int k7a_take_carried(ps2_action_state_t *self, const ps2_action_k7A_view_t *view) {
    ps2_object_t *owner, *target = self->target;
    const ps2_object_master_t *master;
    int16_t list[6], count = 0, slot = -1, resource;
    int32_t flag = 0, j;
    float amount, value;
    if((owner = k7a_owner(self)) == NULL || (master = k7a_master(owner)) == NULL)
        return -1;
    resource = target->carried_resource;
    amount = (float)master->f54;
    if(resource == 0xC) {
        if(!(owner->carried_amount <= 0.0f)) {
            slot = (int16_t)ps2_func_2784D0(target, owner->carried_resource);
            if(slot < 0)
                return k7a_error("unchecked target+100 index -1");
            if(target->f100[slot] > 0) {
                if((owner = k7a_owner(self)) == NULL)
                    return -1;
                flag = 1;
                amount = amount - (float)ps2_func_123350(owner->carried_amount);
            } else
                slot = -1;
        }
        if(slot == -1) {
            for(j = 0; j < 6; j++) {
                if(target->f100[j] > 0) {
                    list[count] = (int16_t)j;
                    count = (int16_t)(count + 1);
                }
            }
            if(count > 0)
                slot = k7a_pick(list, count);
        }
        if(slot == -1)
            return k7a_state_ret(self, 8, view->queue, 0);
        value = (float)target->f100[slot];
        if(!(amount <= value))
            amount = value;
        if(amount <= 0.0f)
            return k7a_state_ret(self, 8, view->queue, 0);
        target->f100[slot] = (int16_t)(target->f100[slot] - ps2_func_123350(amount));
        if(k7a_object_94(view, target, 1, -amount) < 0 || k7a_object_360(view, target) < 0)
            return -1;
        if((owner = k7a_owner(self)) == NULL)
            return -1;
        if(flag) {
            if(k7a_object_94(view, owner, 1, amount) < 0)
                return -1;
        } else if(k7a_set_resource(owner, (int16_t)ps2_func_278530(target, slot), amount) < 0)
            return -1;
        return k7a_state_ret(self, 8, view->queue, 0);
    }
    if(!(owner->carried_amount <= 0.0f)) {
        flag = 1;
        amount = amount - (float)ps2_func_123350(owner->carried_amount);
    }
    if(!(amount <= target->carried_amount))
        amount = target->carried_amount;
    if(amount <= 0.0f)
        return k7a_state_ret(self, 8, view->queue, 0);
    if(k7a_object_94(view, target, 1, -amount) < 0)
        return -1;
    if((owner = k7a_owner(self)) == NULL)
        return -1;
    if(flag) {
        if(k7a_object_94(view, owner, 1, amount) < 0)
            return -1;
    } else if(k7a_set_resource(owner, resource, amount) < 0)
        return -1;
    return k7a_state_ret(self, 8, view->queue, 0);
}

static int k7a_take(ps2_action_state_t *self, const ps2_action_k7A_view_t *view) {
    const ps2_object_task_t *command;
    ps2_object_t *owner;
    if(self->target == NULL) {
        if((owner = k7a_owner(self)) == NULL)
            return -1;
        return k7a_state_ret(self, !(owner->carried_amount <= 0.0f) ? 8 : 3, view->queue, 0);
    }
    if((command = k7a_command(self)) == NULL)
        return -1;
    if(command->data.f30 != 1)
        return k7a_take_carried(self, view);
    return k7a_take_stock(self, view);
}

static int k7a_approach(ps2_action_state_t *self, const ps2_action_k7A_view_t *view) {
    const ps2_object_task_t *command;
    const ps2_object_master_t *master;
    ps2_object_t *owner, *target = self->target;
    int32_t result;
    if(target == NULL)
        return k7a_state_ret(self, 3, view->queue, 0);
    if((owner = k7a_owner(self)) == NULL)
        return -1;
    if(view->object_2E4 == NULL)
        return k7a_error("missing owner vt+2E4");
    if(view->object_2E4(owner, target, 0.0f, 0.0f, &result) < 0)
        return -1;
    if(result == 0)
        return 0;
    if((command = k7a_command(self)) == NULL)
        return -1;
    if(command->data.f30 == 0) {
        if((target = self->target) == NULL)
            return k7a_error("missing state6 target");
        if(target->carried_amount <= 0.0f) {
            if((owner = k7a_owner(self)) == NULL || (master = k7a_master(target)) == NULL)
                return -1;
            if(view->object_150 == NULL)
                return k7a_error("missing owner vt+150");
            if(view->object_150(owner, master->id, &result) < 0)
                return -1;
            if((result & 0xFF) == 0) {
                if(k7a_target(self, NULL, 0) < 0)
                    return -1;
                return k7a_state_ret(self, 3, view->queue, 0);
            }
        }
    }
    return k7a_state_ret(self, 7, view->queue, 0);
}

static int k7a_deposit(ps2_action_state_t *self, const ps2_action_k7A_view_t *view) {
    const ps2_object_task_t *command;
    ps2_object_t *owner;
    ps2_object_player_t *player;
    float distance;
    int32_t result, value;
    if(k7a_timer(self) < 0.0f) {
        if((owner = k7a_owner(self)) == NULL || k7a_player(owner) == NULL)
            return -1;
        if(!k7a_tick(self, view))
            return 0;
        self->f2C = 0;
        return k7a_state_ret(self, 8, view->queue, 0);
    }
    if(k7a_children(self, view, &result) < 0)
        return -1;
    switch(result) {
        case 2: case 1:
            break;
        case 5: case 4: case 3:
            goto refresh;
        default:
            return 0;
    }
    if(self->secondary == NULL)
        return k7a_state_ret(self, 8, view->queue, 0);
    if((owner = k7a_owner(self)) == NULL)
        return -1;
    if(ps2_func_2690D0(owner, self->secondary, &distance) < 0)
        return -1;
    if(!(distance <= 1.0f))
        goto refresh;
    if((command = k7a_command(self)) == NULL)
        return -1;
    if(command->sounds[1] != NULL &&
       ps2_func_25F6E0(command->sounds[1], view->sounds, 0, 0, -1, -1) < 0)
        return -1;
    if((owner = k7a_owner(self)) == NULL)
        return -1;
    owner->carried_amount = (float)ps2_func_123350(0.5f + owner->carried_amount);
    if((owner = k7a_owner(self)) == NULL || (player = k7a_player(owner)) == NULL)
        return -1;
    if(player->vtable == NULL || player->vtable->add_resource == NULL)
        return k7a_error("missing player vt+7C");
    if(player->vtable->add_resource(player, owner->carried_resource, owner->carried_amount, 1) < 0)
        return -1;
    if((owner = k7a_owner(self)) == NULL)
        return -1;
    value = ps2_func_123350(owner->carried_amount);
    if((player = k7a_player(owner)) == NULL)
        return -1;
    if(view->player_60 == NULL)
        return k7a_error("missing player vt+60");
    if(view->player_60(player, owner->id, owner->carried_resource, value) < 0)
        return -1;
    if((owner = k7a_owner(self)) == NULL || k7a_set_resource(owner, -1, 0.0f) < 0)
        return -1;
    if((command = k7a_command(self)) == NULL)
        return -1;
    if(command->data.f30 == 1)
        return k7a_state_ret(self, 1, view->queue, 0);
    if(self->target != NULL) {
        if(k7a_target(self, NULL, 1) < 0)
            return -1;
        return k7a_state_ret(self, 4, view->queue, 0);
    }
    if(!(self->x == -1.0f) && !(self->y == -1.0f) && command->data.f28 != 0)
        return k7a_state_ret(self, 0xB, view->queue, 0);
    return k7a_state_f00(self, 1, 2, view->queue, 0);
refresh:
    k7a_set_timer(self, -3.0f);
    if((owner = k7a_owner(self)) == NULL)
        return -1;
    if(owner->vtable == NULL || owner->vtable->refresh_ghosts == NULL)
        return k7a_error("missing owner vt+2E0");
    return owner->vtable->refresh_ghosts(owner) < 0 ? -1 : 0;
}

static int k7a_move(ps2_action_state_t *self, const ps2_action_k7A_view_t *view) {
    int32_t result;
    if(k7a_children(self, view, &result) < 0)
        return -1;
    switch(result) {
        case 5: case 2: case 1:
            if(self->f0C == 0xB)
                return k7a_state_ret(self, 3, view->queue, 0);
            return k7a_state_f00(self, 1, 2, view->queue, 0);
        case 3:
            return k7a_state_f00(self, 0xD, 3, view->queue, 0);
        case 4:
            if(k7a_target(self, NULL, 0) < 0)
                return -1;
            return k7a_state_ret(self, self->f0C == 0xB ? 0xB : 0xF, view->queue, 0);
        default:
            return 0;
    }
}

static int k7a_approach_children(ps2_action_state_t *self, const ps2_action_k7A_view_t *view) {
    int32_t result;
    if(k7a_children(self, view, &result) < 0)
        return -1;
    switch(result) {
        case 1: case 2:
            return k7a_state_ret(self, 6, view->queue, 0);
        case 3:
            return k7a_state_f00(self, 0xD, 3, view->queue, 0);
        case 5: case 4:
            if(k7a_target(self, NULL, 0) < 0)
                return -1;
            return k7a_state_ret(self, 0xB, view->queue, 0);
        default:
            return 0;
    }
}

static int k7a_search(ps2_action_state_t *self, const ps2_action_k7A_view_t *view) {
    ps2_object_t *owner;
    if(!(k7a_timer(self) < 0.0f))
        return 0;
    if((owner = k7a_owner(self)) == NULL || k7a_player(owner) == NULL)
        return -1;
    if(!k7a_tick(self, view))
        return 0;
    k7a_set_timer(self, -10.0f);
    if((owner = k7a_owner(self)) == NULL)
        return -1;
    return k7a_notify(owner, 0x202, 0x261, self->gather_f50, 0) < 0 ? -1 : 0;
}

int ps2_func_357EE0(ps2_action_state_t *self, const ps2_action_k7A_view_t *view) {
    ps2_object_t *object;
    if(self == NULL || view == NULL || view->queue == NULL)
        return k7a_error("invalid func_357EE0 action/view");
    if(self->target_id != -1) {
        if(k7a_lookup(self, self->target_id, &object) < 0)
            return -1;
        if(object == NULL && k7a_target(self, NULL, 0) < 0)
            return -1;
    }
    if(self->secondary_id != -1) {
        if(k7a_lookup(self, self->secondary_id, &object) < 0)
            return -1;
        if(object == NULL && k7a_target(self, NULL, 1) < 0)
            return -1;
    }
    if(self->target != NULL && self->target->state >= 7 && k7a_target(self, NULL, 0) < 0)
        return -1;
    if(self->secondary != NULL && self->secondary->state >= 7 && k7a_target(self, NULL, 1) < 0)
        return -1;
    if(self->target != NULL && self->target->f1C != NULL && self->target->f1C != self->owner &&
       k7a_target(self, NULL, 0) < 0)
        return -1;
    switch(self->f0C) {
        case 0xD:
            if((object = k7a_owner(self)) == NULL ||
               k7a_notify(object, 0x1F9, 0x261, 0, 0) < 0)
                return -1;
            return k7a_state_f00(self, 1, 2, view->queue, 3);
        case 1: return 1;
        case 2: return 0;
        case 8: return k7a_deposit(self, view);
        case 7: return k7a_take(self, view);
        case 6: return k7a_approach(self, view);
        case 4: return k7a_approach_children(self, view);
        case 0xF: case 0xB: return k7a_move(self, view);
        case 3: return k7a_search(self, view);
        default: return 0;
    }
}

int ps2_func_3590B0(ps2_action_state_t *self, const ps2_action_queue_view_t *view) {
    if(self == NULL)
        return k7a_error("invalid func_3590B0 action");
    return k7a_state_ret(self, 2, view, 1);
}

int ps2_func_359540(ps2_action_state_t *self, int32_t a1) {
    const ps2_object_task_t *command;
    ps2_object_t *owner, *target;
    int32_t slot;
    if(self == NULL)
        return k7a_error("invalid func_359540 action");
    if((owner = k7a_owner(self)) == NULL)
        return -1;
    if(owner->carried_amount <= 0.0f)
        return k7a_set_resource(owner, -1, 0.0f);
    if(owner->carried_resource == 0x39)
        return 1;
    if(a1 == 0 && (target = self->target) != NULL) {
        if((command = k7a_command(self)) == NULL)
            return -1;
        if(command->data.f30 == 0) {
            if(target->carried_resource == 0xC) {
                slot = (int16_t)ps2_func_2784D0(target, owner->carried_resource);
                if(slot != -1 && target->f100[slot] > 0)
                    return 1;
            } else if(owner->carried_resource == target->carried_resource)
                return 1;
        }
    }
    if((owner = k7a_owner(self)) == NULL)
        return -1;
    return k7a_set_resource(owner, -1, 0.0f);
}

int ps2_func_347C30(ps2_action_state_t *self, int32_t a1, const ps2_action_k7A_view_t *view) {
    if(self == NULL)
        return k7a_error("invalid func_347C30 action");
    if(self->kind == 0x95) {
        if(view == NULL || view->action_362DF0 == NULL)
            return k7a_error("missing kind0x95 362DF0");
        return view->action_362DF0(self, a1) < 0 ? -1 : 1;
    }
    if(self->kind == 0x7A)
        return ps2_func_359540(self, a1);
    return 1;
}

int ps2_func_3592E0(ps2_action_state_t *self, ps2_object_t *target,
                    float x, float y, float z, const ps2_action_k7A_view_t *view) {
    const ps2_object_task_t *command;
    const ps2_object_master_t *master;
    ps2_object_t *rule, *owner;
    int16_t carried_id;
    if(self == NULL || view == NULL)
        return k7a_error("invalid func_3592E0 action/view");
    if(target == NULL) {
        self->x = x; self->y = y; self->z = z;
        if((command = k7a_command(self)) == NULL)
            return -1;
        if(command->data.f30 == 0 && k7a_target(self, NULL, 0) < 0)
            return -1;
        return k7a_state_ret(self, 0xF, view->queue, 1);
    }
    if(target == self->target && (self->f0C == 4 || self->f0C == 6 || self->f0C == 7))
        return 1;
    if((master = k7a_master(target)) == NULL)
        return -1;
    rule = target;
    if(master->type == 0x50 && target->f130 != NULL)
        rule = target->f130;
    if((owner = k7a_owner(self)) == NULL)
        return -1;
    switch(owner->carried_resource) {
        case 0: carried_id = 0x44; break;
        case 1: carried_id = 0x232; break;
        case 2: case 3: case 0x38: carried_id = 0x248; break;
        default: carried_id = -1; break;
    }
    if(target->owner == owner->owner) {
        if((master = k7a_master(rule)) == NULL)
            return -1;
        if(master->id == 0x6D || master->id == carried_id) {
            if((command = k7a_command(self)) == NULL)
                return -1;
            if(command->data.f30 == 0) {
                self->f2C = 0;
                if(k7a_target(self, NULL, 0) < 0)
                    return -1;
                self->x = self->y = self->z = -1.0f;
            }
            if(k7a_target(self, target, 1) < 0)
                return -1;
            return k7a_state_ret(self, 8, view->queue, 1);
        }
    }
    if(k7a_target(self, target, 0) < 0)
        return -1;
    self->x = target->x; self->y = target->y; self->z = target->z;
    if(k7a_target(self, NULL, 1) < 0 || ps2_func_347C30(self, 0, view) < 0)
        return -1;
    return k7a_state_ret(self, 4, view->queue, 1);
}

int ps2_func_35CC10(ps2_action_state_t *self, const ps2_action_k7A_view_t *view) {
    const ps2_object_master_t *master;
    ps2_object_t *owner;
    ps2_object_player_t *player;
    float amount, maximum, ratio, extra = 0.0f, timer;
    if(self == NULL || view == NULL || view->queue == NULL)
        return k7a_error("invalid func_35CC10 action/view");
    switch(self->f0C) {
        case 1: return 1;
        case 0xD: return k7a_state_ret(self, 1, view->queue, 3);
        case 6: break;
        default: return 0;
    }
    if(view->game_f9C4 != 0)
        amount = 1000.0f;
    else {
        if((owner = k7a_owner(self)) == NULL || (master = k7a_master(owner)) == NULL ||
           k7a_player(owner) == NULL)
            return -1;
        maximum = (float)master->hitpoints;
        amount = master->fD4 * view->step;
        if(owner->hitpoints < maximum) {
            ratio = owner->hitpoints / maximum;
            if(ratio < 0.5f)
                ratio = 0.5f;
            amount = amount * ratio;
        }
    }
    timer = k7a_timer(self) - amount;
    k7a_set_timer(self, timer);
    if(!(timer <= 0.0f))
        return 0;
    if((owner = k7a_owner(self)) == NULL)
        return -1;
    if(owner->carried_resource == 4)
        extra = owner->carried_amount;
    if(k7a_set_resource(owner, 4, 5.0f + extra) < 0)
        return -1;
    if((owner = k7a_owner(self)) == NULL || k7a_object_360(view, owner) < 0)
        return -1;
    if((owner = k7a_owner(self)) == NULL || (player = k7a_player(owner)) == NULL)
        return -1;
    if(player->vtable == NULL || player->vtable->add_resource == NULL)
        return k7a_error("missing player vt+7C");
    if(player->vtable->add_resource(player, 4, 5.0f, 0) < 0)
        return -1;
    if(k7a_state(self, 1, view->queue) < 0)
        return -1;
    if((owner = k7a_owner(self)) == NULL || (player = k7a_player(owner)) == NULL)
        return -1;
    if(player->registry == NULL)
        return k7a_error("missing owner world");
    if(player->number == (int32_t)player->registry->current_player) {
        if(view->sounds == NULL || view->sounds->play == NULL)
            return k7a_error("missing 25D060 playback");
        if(view->sounds->play(view->sounds->context, 0x4089) < 0)
            return -1;
    }
    return 1;
}

int ps2_func_35CDE0(ps2_action_state_t *self, const ps2_action_queue_view_t *view) {
    ps2_object_t *owner;
    ps2_object_player_t *player;
    if(self == NULL)
        return k7a_error("invalid func_35CDE0 action");
    if(k7a_state(self, 1, view) < 0)
        return -1;
    if((owner = k7a_owner(self)) == NULL || (player = k7a_player(owner)) == NULL)
        return -1;
    if(player->resources == NULL || player->resource_count < 2)
        return k7a_error("missing player resource1");
    player->resources[1] = player->resources[1] + 50.0f;
    return 1;
}
