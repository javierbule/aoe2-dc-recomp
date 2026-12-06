#include "ps2_action_k67.h"
#include "ps2_math.h"
#include "ps2_tribe.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int k67_error(const char *message) {
    fprintf(stderr, "ps2 action k67: %s\n", message);
    return -1;
}

static float k67_f2C(const ps2_action_state_t *self) {
    float value;
    memcpy(&value, &self->f2C, sizeof(value));
    return value;
}

static void k67_set_f2C(ps2_action_state_t *self, float value) {
    memcpy(&self->f2C, &value, sizeof(value));
}

static int k67_state(ps2_action_state_t *self, int32_t state,
                     const ps2_action_queue_view_t *queue) {
    if(self->methods == NULL || self->methods->set_state == NULL)
        return k67_error("missing action vt+64");
    return self->methods->set_state(self, state, queue) < 0 ? -1 : 1;
}

static int k67_set_target(ps2_action_state_t *self, ps2_object_t *target) {
    if(self->methods == NULL || self->methods->set_target == NULL)
        return k67_error("missing action vt+5C");
    return self->methods->set_target(self, target) < 0 ? -1 : 1;
}

static int k67_set_secondary(ps2_action_state_t *self, ps2_object_t *target) {
    if(self->methods == NULL || self->methods->set_secondary == NULL)
        return k67_error("missing action vt+60");
    return self->methods->set_secondary(self, target) < 0 ? -1 : 1;
}

static ps2_object_player_t *k67_player(const ps2_object_t *object) {
    if(object == NULL || object->owner == NULL) {
        k67_error("missing object player");
        return NULL;
    }
    return object->owner;
}

static int k67_owner_event(ps2_object_t *owner, int32_t event, int32_t value) {
    if(owner == NULL || owner->vtable == NULL || owner->vtable->notify_event == NULL)
        return k67_error("missing owner vt+168");
    return owner->vtable->notify_event(owner, owner->id, owner->id, event, value, 0, 0)
        < 0 ? -1 : 1;
}

static int k67_game_vt44(const ps2_action_k67_view_t *view, int32_t message, int32_t number,
                         int32_t value, int32_t a4, int32_t a5) {
    if(view->game_vt44 == NULL)
        return k67_error("missing game vt+44");
    return view->game_vt44(view->game, message, number, value, a4, a5) < 0 ? -1 : 1;
}

static int k67_resource(const ps2_object_player_t *player, size_t index, float *value) {
    if(player == NULL || player->resources == NULL || index >= player->resource_count)
        return k67_error("missing player+BAC attribute");
    *value = player->resources[index];
    return 1;
}

static int k67_add_resource(ps2_object_player_t *player, int16_t id, float amount) {
    if(player == NULL || player->vtable == NULL || player->vtable->add_resource == NULL)
        return k67_error("missing player vt+7C");
    return player->vtable->add_resource(player, id, amount, 0) < 0 ? -1 : 1;
}

static int k67_step(const ps2_action_k67_view_t *view, float *step) {
    if(view->world_step == NULL)
        return k67_error("missing owner world+AC");
    *step = *view->world_step;
    return 1;
}

/* 332E60 in owner+8 -> player+B98; 1 when the id is genuinely absent. */
static int k67_lookup(const ps2_action_state_t *self, int32_t id, ps2_object_t **object) {
    const ps2_object_registry_t *world;
    if(self->owner == NULL || self->owner->owner == NULL)
        return k67_error("missing owner player world");
    world = self->owner->owner->registry;
    if(world == NULL || world->capacity <= 0 ||
       world->capacity > PS2_OBJECT_REGISTRY_CAPACITY)
        return k67_error("invalid owner player world");
    *object = ps2_func_332E60(world, id);
    return 1;
}

static int k67_children(ps2_action_state_t *self, const ps2_action_k67_view_t *view,
                        uint8_t *result) {
    int r;
    if(self->children == NULL || view->queue == NULL || view->queue->update_list_18 == NULL)
        return k67_error("missing child-list vt+18");
    if((r = view->queue->update_list_18(self->children, view->queue)) < 0)
        return -1;
    *result = (uint8_t)r;
    return 1;
}

static int k67_distance(const ps2_object_t *owner, const ps2_object_t *target, float *out) {
    return ps2_func_2690D0(owner, target, out) < 0 ? -1 : 1;
}

/* ---- kind0x67 ---- */

int ps2_func_363460(ps2_action_state_t *self, const ps2_action_k67_view_t *view) {
    ps2_object_player_t *player;
    if(self == NULL || view == NULL)
        return k67_error("invalid func_363460 action/view");
    if(self->f0C != 1) {
        if(view->world_f31 == NULL)
            return k67_error("missing research cleanup world+31");
        if(*view->world_f31 == 0) {
            if((player = k67_player(self->owner)) == NULL)
                return -1;
            if(view->func_2D4110 == NULL)
                return k67_error("missing cleanup 2D4110 research cancel");
            if(view->func_2D4110(player, self->research_f58, 1) < 0)
                return -1;
            if((player = k67_player(self->owner)) == NULL)
                return -1;
            if(k67_game_vt44(view, 101, player->number, self->research_f58, 0, 0) < 0)
                return -1;
            if((player = k67_player(self->owner)) == NULL)
                return -1;
            if(view->player_vt170 == NULL)
                return k67_error("missing cleanup player vt+170");
            if(view->player_vt170(player, self->research_f58, self->owner->id,
                                  -1, self->research_f48) < 0)
                return -1;
            if(k67_owner_event(self->owner, 0x1F9, 0x26C) < 0)
                return -1;
        }
    }
    return ps2_func_13B820(self, view->queue);
}

int ps2_func_363590(ps2_action_state_t *self, int32_t mode,
                    const ps2_action_k67_view_t *view) {
    ps2_object_player_t *player;
    int16_t failure = 0;
    int result;
    if(self == NULL || view == NULL)
        return k67_error("invalid func_363590 action/view");
    if(mode == 0 || self->research_f58 < 0)
        return 1;
    if(self->owner == NULL || self->owner->master == NULL ||
       (player = k67_player(self->owner)) == NULL)
        return k67_error("missing research admission owner/master");
    if(view->func_2D3EA0 == NULL)
        return k67_error("missing 2D3EA0 research admission");
    /* A location mismatch leaves the native stack word unwritten. Its
     * 2E1980 recipient is empty; initialize that unused word for C safety. */
    result = view->func_2D3EA0(player, self->research_f58, 1, &failure,
                              self->owner->master->id);
    if(result < 0)
        return -1;
    if((result & 255) == 1)
        return k67_state(self, 6, view->queue);
    if((player = k67_player(self->owner)) == NULL)
        return -1;
    if(view->player_vt170 == NULL)
        return k67_error("missing admission-failure player vt+170");
    if(view->player_vt170(player, failure, self->research_f58,
                          self->owner->id, self->research_f48) < 0)
        return -1;
    if(k67_owner_event(self->owner, 0x1F9, 0x26C) < 0)
        return -1;
    return k67_state(self, 1, view->queue);
}

int ps2_func_363670(ps2_action_state_t *self, int32_t state) {
    if(self == NULL)
        return k67_error("missing func_363670 action");
    self->f0C = (uint8_t)state;
    return 1;
}

int ps2_func_363680(ps2_action_state_t *self, const ps2_action_k67_view_t *view) {
    ps2_object_t *owner;
    ps2_object_player_t *player;
    float work;
    int r;
    if(self == NULL || view == NULL)
        return k67_error("invalid func_363680 action/view");
    if(self->f0C == 1)
        return 1;
    if(self->f0C != 6)
        return 0;
    if(view->game_f9C4 == NULL)
        return k67_error("missing game+9C4");
    owner = self->owner;
    if(*view->game_f9C4 != 0) {
        work = 1000.0f;
    } else {
        float step;
        if(owner == NULL || owner->master == NULL || (player = k67_player(owner)) == NULL)
            return k67_error("missing research owner state");
        if(k67_step(view, &step) < 0)
            return -1;
        work = owner->master->fD4 * step;
        if(player->resource_f00 != 0) {
            if(view->func_332DA0 == NULL)
                return k67_error("missing 332DA0 world selector");
            if((r = view->func_332DA0(player->registry)) < 0)
                return -1;
            if(r == 3)
                work = work * 0.75f;
            else if(r == 4)
                work = work * 0.5f;
        }
    }
    owner = self->owner;
    if((player = k67_player(owner)) == NULL)
        return -1;
    if(view->func_2D3790 == NULL)
        return k67_error("missing 2D3790 research progress");
    if((r = view->func_2D3790(player, self->research_f58, work)) < 0)
        return -1;
    if((r & 0xFF) != 0)
        return 0;
    if(k67_state(self, 1, view->queue) < 0)
        return -1;
    owner = self->owner;
    if((player = k67_player(owner)) == NULL)
        return -1;
    if(k67_game_vt44(view, 0x64, player->number, self->research_f58, owner->id, 0) < 0)
        return -1;
    owner = self->owner;
    if((player = k67_player(owner)) == NULL)
        return -1;
    if(view->player_vt174 == NULL)
        return k67_error("missing player vt+174");
    if(view->player_vt174(player, self->research_f58, owner->id, self->research_f48) < 0)
        return -1;
    return k67_owner_event(self->owner, 0x1FA, 0x26C) < 0 ? -1 : 1;
}

int ps2_func_363810(ps2_action_state_t *self, const ps2_action_k67_view_t *view) {
    ps2_object_t *owner;
    ps2_object_player_t *player;
    if(self == NULL || view == NULL)
        return k67_error("invalid func_363810 action/view");
    if(k67_state(self, 1, view->queue) < 0)
        return -1;
    if((player = k67_player(self->owner)) == NULL)
        return -1;
    if(view->func_2D4110 == NULL)
        return k67_error("missing 2D4110 research cancel");
    if(view->func_2D4110(player, self->research_f58, 1) < 0)
        return -1;
    if((player = k67_player(self->owner)) == NULL)
        return -1;
    if(k67_game_vt44(view, 0x65, player->number, self->research_f58, 0, 0) < 0)
        return -1;
    owner = self->owner;
    if((player = k67_player(owner)) == NULL)
        return -1;
    if(view->player_vt170 == NULL)
        return k67_error("missing player vt+170");
    if(view->player_vt170(player, self->research_f58, owner->id, -1, self->research_f48) < 0)
        return -1;
    return k67_owner_event(self->owner, 0x1F9, 0x26C) < 0 ? -1 : 1;
}

/* ---- shared kind0x68/0x69 prologue ---- */

/* Original target/secondary id revalidation and target liveness test.
 * Returns1 to continue, 0 when the original returned0 after vt+5C/vt+64(3),
 * -1 diagnosed. heal selects kind0x69's hitpoint test (f30<0.5 fails). */
static int k68_prologue(ps2_action_state_t *self, const ps2_action_k67_view_t *view,
                        int heal) {
    ps2_object_t *object, *target;
    int lost;
    if(self->target_id != -1) {
        if(k67_lookup(self, self->target_id, &object) < 0)
            return -1;
        if(object == NULL) {
            if(k67_set_target(self, NULL) < 0 || k67_state(self, 3, view->queue) < 0)
                return -1;
            return 0;
        }
    }
    if(self->secondary_id != -1) {
        if(k67_lookup(self, self->secondary_id, &object) < 0)
            return -1;
        if(object == NULL && k67_set_secondary(self, NULL) < 0)
            return -1;
    }
    target = self->target;
    if(target == NULL)
        return 1;
    if(target->state != 2)
        lost = 1;
    else if(heal)
        lost = target->hitpoints < 0.5f;
    else
        lost = target->f1C != NULL;
    if(!lost)
        return 1;
    if(k67_set_target(self, NULL) < 0 || k67_state(self, 3, view->queue) < 0)
        return -1;
    return 0;
}

static int k68_is_ally(const ps2_action_state_t *self, const ps2_object_t *target) {
    ps2_object_player_t *player, *other;
    if((other = k67_player(target)) == NULL || (player = k67_player(self->owner)) == NULL)
        return -1;
    if(player->vtable == NULL || player->vtable->is_ally == NULL)
        return k67_error("missing player vt+24");
    return player->vtable->is_ally(player, other->number);
}

/* Original state0xB/state4 child-list handling shared by 3558E0/359AB0.
 * convert selects 3558E0's state4 result3 distance test. */
static int k68_children_state(ps2_action_state_t *self, const ps2_action_k67_view_t *view,
                              uint8_t state, int convert) {
    uint8_t r;
    if(k67_children(self, view, &r) < 0)
        return -1;
    if(state == 0xB) {
        if(r == 5 || r == 2 || r == 1)
            return k67_state(self, 3, view->queue) < 0 ? -1 : 0;
        if(r == 3)
            return k67_state(self, 0xD, view->queue) < 0 ? -1 : 0;
    } else {
        if(r == 1 || r == 2)
            return k67_state(self, 6, view->queue) < 0 ? -1 : 0;
        if(r == 3) {
            if(convert) {
                float distance;
                if(k67_distance(self->owner, self->target, &distance) < 0)
                    return -1;
                if(distance <= self->convert_f64)
                    return k67_state(self, 6, view->queue) < 0 ? -1 : 0;
            }
            return k67_state(self, 0xD, view->queue) < 0 ? -1 : 0;
        }
        if(r == 5) {
            if(k67_set_target(self, NULL) < 0)
                return -1;
            return k67_state(self, 0xB, view->queue) < 0 ? -1 : 0;
        }
    }
    if(r == 4) {
        if(k67_set_target(self, NULL) < 0)
            return -1;
        return k67_state(self, 0xB, view->queue) < 0 ? -1 : 0;
    }
    return 0;
}

static int k68_engage(ps2_action_state_t *self, const ps2_action_k67_view_t *view,
                      int *engaged) {
    int32_t result;
    *engaged = 0;
    if(self->target == NULL)
        return k67_state(self, 3, view->queue) < 0 ? -1 : 1;
    if(view->owner_vt2E4 == NULL)
        return k67_error("missing owner vt+2E4");
    if(self->owner == NULL)
        return k67_error("missing action owner");
    if(view->owner_vt2E4(self->owner, self->target, 0.0f, 0.0f, &result) < 0)
        return -1;
    if(result == 0)
        return 1;
    *engaged = 1;
    return k67_state(self, 7, view->queue) < 0 ? -1 : 1;
}

/* ---- kind0x68 ---- */

int ps2_func_356680(ps2_action_state_t *self, const ps2_action_k67_view_t *view) {
    ps2_object_t *target;
    if(self == NULL || view == NULL)
        return k67_error("invalid func_356680 action/view");
    if(self->convert_f7C == 0)
        return 0;
    self->convert_f7C = 0;
    target = self->target;
    if(target == NULL)
        return 0;
    if(view->object_vt214 == NULL)
        return k67_error("missing target vt+214");
    return view->object_vt214(target) < 0 ? -1 : 0;
}

static int k68_get_slot(ps2_object_t *owner, ps2_behavior_slot_t **slot) {
    *slot = NULL;
    if(owner->vtable == NULL || owner->vtable->get_behavior == NULL)
        return k67_error("missing owner vt+164");
    return owner->vtable->get_behavior(owner, slot) < 0 ? -1 : 1;
}

int ps2_func_356380(ps2_action_state_t *self, const ps2_action_k67_view_t *view) {
    ps2_object_t *owner, *target;
    ps2_behavior_slot_t *slot;
    float distance, gap = 0.0f;
    uint8_t seen = 0;
    if(self == NULL || view == NULL || self->owner == NULL)
        return k67_error("invalid func_356380 action/view");
    if(self->f0C != 6 && self->f0C != 7 && self->target == NULL) {
        ps2_object_t *found;
        if(k67_lookup(self, self->convert_f78, &found) < 0)
            return -1;
        if(found != NULL) {
            owner = self->owner;
            if(k67_distance(owner, found, &distance) < 0)
                return -1;
            if(owner->master == NULL)
                return k67_error("missing owner master");
            if(distance < owner->master->los) {
                if(self->methods == NULL || self->methods->retarget == NULL)
                    return k67_error("missing action vt+3C");
                if(self->methods->retarget(self, found, found->x, found->y, found->z) < 0)
                    return -1;
                return 1;
            }
        }
    }
    if(self->target == NULL)
        return 0;
    owner = self->owner;
    if(k68_get_slot(owner, &slot) < 0)
        return -1;
    if(slot != NULL) {
        int32_t x, y;
        int r;
        if(k68_get_slot(self->owner, &slot) < 0)
            return -1;
        if(slot == NULL)
            return k67_error("missing owner vt+164 slot");
        if((target = self->target) == NULL)
            return k67_error("missing convert target");
        x = ps2_func_123350(target->x);
        if((target = self->target) == NULL)
            return k67_error("missing convert target");
        y = ps2_func_123350(target->y);
        if(k67_player(self->owner) == NULL)
            return -1;
        if(view->func_14BDC0 == NULL)
            return k67_error("missing 14BDC0 visibility query");
        if((r = view->func_14BDC0(slot->state, self->owner->owner->visibility, x, y)) < 0)
            return -1;
        seen = (uint8_t)r;
    }
    if(seen == 0xF) {
        if((target = self->target) == NULL)
            return k67_error("missing convert target");
        self->convert_f70 = target->x;
        if((target = self->target) == NULL)
            return k67_error("missing convert target");
        self->convert_f74 = target->y;
    }
    if(k67_distance(self->owner, self->target, &distance) < 0)
        return -1;
    if(distance <= self->convert_f64)
        return 1;
    if(seen != 0xF) {
        float dx, dy, acc;
        if((target = self->target) == NULL)
            return k67_error("missing convert target");
        dx = self->convert_f70 - target->x;
        dy = self->convert_f74 - target->y;
        acc = dx * dx;
        dy = dy * dy;
        gap = sqrtf(acc + dy);
        if(self->owner->master == NULL)
            return k67_error("missing owner master");
        if(!(gap <= self->owner->master->los)) {
            self->x = self->convert_f70;
            self->y = self->convert_f74;
            if((target = self->target) == NULL)
                return k67_error("missing convert target");
            self->convert_f78 = target->id;
            if(k67_set_target(self, NULL) < 0 || k67_state(self, 0xB, view->queue) < 0)
                return -1;
            return 3;
        }
    }
    if(distance <= self->convert_f64)
        return 5;
    if(self->owner->master == NULL)
        return k67_error("missing owner master");
    if(gap <= self->owner->master->los)
        return 5;
    return k67_state(self, 4, view->queue) < 0 ? -1 : 4;
}

static int k68_notify_target(ps2_action_state_t *self) {
    ps2_object_t *target = self->target;
    int16_t owner_id;
    if(self->owner == NULL)
        return k67_error("missing action owner");
    owner_id = self->owner->id;
    if(target->master == NULL)
        return k67_error("missing target master");
    if(target->vtable == NULL || target->vtable->notify_event == NULL)
        return k67_error("missing target vt+168");
    return target->vtable->notify_event(target, owner_id, target->id, 0x1F4, owner_id,
                                        ps2_func_123350(target->hitpoints),
                                        target->master->hitpoints) < 0 ? -1 : 1;
}

static int k68_convert_class(const ps2_object_master_t *master) {
    int16_t cls = master->unit_class;
    if(master->id == 0x1C0 || master->id == 0x222)
        return 1;
    return cls == 2 || (uint32_t)((int32_t)cls - 0x14) < 3u || cls == 0x35 ||
        master->f77 == 2 || master->f77 == 10;
}

/* Original state7 conversion attempt after the timer expired. */
static int k68_attempt(ps2_action_state_t *self, const ps2_action_k67_view_t *view) {
    ps2_object_t *owner, *target;
    ps2_object_player_t *oplayer, *tplayer;
    const ps2_object_master_t *omaster, *tmaster;
    float bonus = 0.0f, attr, f4, f5, f6, a2, a3, b0, b1;
    int32_t roll, threshold;
    target = self->target;
    if(target != NULL) {
        if((tplayer = k67_player(target)) == NULL)
            return -1;
        if(tplayer->number > 0) {
            owner = self->owner;
            if(view->player_vtA4 == NULL)
                return k67_error("missing target player vt+A4");
            if(view->player_vtA4(tplayer, 0x70, 0, owner->x, owner->y, owner->z) < 0)
                return -1;
        }
    }
    if(view->func_1AAB30 == NULL)
        return k67_error("missing 1AAB30 RNG");
    roll = (int32_t)((uint32_t)view->func_1AAB30() * 100u) / 0x7FFF;
    owner = self->owner;
    if((omaster = owner->master) == NULL)
        return k67_error("missing owner master");
    if(omaster->unit_class != 0x35) {
        if((target = self->target) == NULL || target->master == NULL)
            return k67_error("missing convert target master");
        if(k68_convert_class(target->master))
            bonus = bonus + 3.0f;
    }
    if((target = self->target) == NULL || (tplayer = k67_player(target)) == NULL)
        return k67_error("missing convert target player");
    if(k67_resource(tplayer, 0x134 / 4, &attr) < 0)
        return -1;
    if(!(0.0f == attr))
        bonus = bonus + attr;
    if(!(bonus <= 0.0f))
        roll = ps2_func_123350((float)roll * bonus);
    if((tmaster = target->master) == NULL)
        return k67_error("missing convert target master");
    if(tmaster->unit_class == 3 || tmaster->unit_class == 0x34) {
        if((oplayer = k67_player(owner)) == NULL)
            return -1;
        if(k67_resource(oplayer, 0x2D8 / 4, &attr) < 0 ||
           k67_resource(oplayer, 0x2D4 / 4, &f5) < 0 ||
           k67_resource(oplayer, 0x2D0 / 4, &f4) < 0)
            return -1;
        threshold = ps2_func_123350(attr);
    } else {
        if(self->command == NULL)
            return k67_error("missing convert command");
        threshold = omaster->f106;
        f4 = self->command->data.f1C;
        f5 = self->command->data.f20;
    }
    if((oplayer = k67_player(owner)) == NULL)
        return -1;
    if(k67_resource(tplayer, 0x2C8 / 4, &a2) < 0 || k67_resource(tplayer, 0x2CC / 4, &a3) < 0 ||
       k67_resource(oplayer, 0x2C0 / 4, &b0) < 0 || k67_resource(oplayer, 0x2C4 / 4, &b1) < 0)
        return -1;
    f6 = self->convert_f68;
    a2 = b0 + a2;
    a3 = b1 + a3;
    f4 = f4 + a2;
    f5 = f5 + a3;
    if(f6 < f4)
        threshold = -1000;
    else if(!(f6 < f5))
        threshold = 1000;
    if(threshold < roll)
        return k67_state(self, 4, view->queue) < 0 ? -1 : 0;
    if(k67_game_vt44(view, 0x7B, oplayer->number, tplayer->number, target->id,
                     ps2_func_123350(100.0f * f6)) < 0)
        return -1;
    if(ps2_func_356680(self, view) < 0)
        return -1;
    if((target = self->target) == NULL)
        return k67_error("missing convert target after 356680");
    roll = 0;
    if(target->master != NULL) {
        for(int i = 0; i < 3; ++i) {
            const ps2_object_cost_t *cost = &target->master->costs[i];
            if(cost->id < 0)
                continue;
            if(cost->mode == 1)
                roll += cost->amount;
        }
    }
    if((tplayer = k67_player(target)) == NULL || k67_add_resource(tplayer, 0x9A, 1.0f) < 0)
        return -1;
    if((target = self->target) == NULL || (tplayer = k67_player(target)) == NULL)
        return k67_error("missing convert target player");
    if(k67_add_resource(tplayer, 0x62, (float)(int32_t)(0u - (uint32_t)roll)) < 0)
        return -1;
    if((target = self->target) == NULL || (tplayer = k67_player(target)) == NULL)
        return k67_error("missing convert target player");
    if(k67_resource(tplayer, 0x188 / 4, &attr) < 0)
        return -1;
    if(attr < 0.0f) {
        if(view->player_vt78 == NULL)
            return k67_error("missing target player vt+78");
        if(view->player_vt78(tplayer, 0x62, 0.0f) < 0)
            return -1;
    }
    if((target = self->target) == NULL || (oplayer = k67_player(self->owner)) == NULL)
        return k67_error("missing convert target/owner player");
    if(view->object_vt58 == NULL)
        return k67_error("missing target vt+58");
    if(view->object_vt58(target, oplayer) < 0)
        return -1;
    if((oplayer = k67_player(self->owner)) == NULL || k67_add_resource(oplayer, 0x29, 1.0f) < 0)
        return -1;
    if((oplayer = k67_player(self->owner)) == NULL ||
       k67_add_resource(oplayer, 0xAA, (float)roll) < 0)
        return -1;
    owner = self->owner;
    if(owner->vtable == NULL || owner->vtable->set_resource == NULL)
        return k67_error("missing owner vt+90");
    if(owner->vtable->set_resource(owner, 0x22, 0.0f) < 0)
        return -1;
    if(k67_state(self, 3, view->queue) < 0)
        return -1;
    return k67_state(self, 4, view->queue) < 0 ? -1 : 0;
}

int ps2_func_3558E0(ps2_action_state_t *self, const ps2_action_k67_view_t *view) {
    ps2_object_t *target, *owner;
    int r;
    if(self == NULL || view == NULL || self->owner == NULL)
        return k67_error("invalid func_3558E0 action/view");
    if((r = k68_prologue(self, view, 0)) <= 0)
        return r;
    target = self->target;
    if(target != NULL) {
        if((r = k68_is_ally(self, target)) < 0)
            return -1;
        if(r == 1) {
            uint8_t state = self->f0C;
            if(state == 7 || state == 6 || state == 4) {
                owner = self->owner;
                if(owner->master == NULL)
                    return k67_error("missing owner master");
                if(owner->master->unit_class != 0x35 || self->convert_f7C != 0) {
                    if(owner->vtable == NULL || owner->vtable->set_resource == NULL)
                        return k67_error("missing owner vt+90");
                    if(owner->vtable->set_resource(owner, 0x22, 0.0f) < 0)
                        return -1;
                }
            }
            if(k67_state(self, 1, view->queue) < 0 ||
               k67_owner_event(self->owner, 0x1FB, 0x25C) < 0)
                return -1;
            return 4;
        }
    }
    if(ps2_func_356380(self, view) < 0)
        return -1;
    switch(self->f0C) {
        case 0xD:
            if(k67_owner_event(self->owner, 0x1F9, 0x25C) < 0 ||
               k67_state(self, 2, view->queue) < 0)
                return -1;
            return 3;
        case 1:
            return 1;
        case 2:
            return 0;
        case 0xB:
        case 4:
            return k68_children_state(self, view, self->f0C, 1);
        case 6: {
            int engaged;
            if(k68_engage(self, view, &engaged) < 0)
                return -1;
            if(!engaged || !(self->convert_f68 <= 0.0f))
                return 0;
            {
                ps2_object_player_t *oplayer, *tplayer;
                int32_t value = ps2_func_123350(100.0f * self->convert_f68);
                if((target = self->target) == NULL)
                    return k67_error("missing convert target");
                if((oplayer = k67_player(self->owner)) == NULL ||
                   (tplayer = k67_player(target)) == NULL)
                    return -1;
                if(k67_game_vt44(view, 0x89, oplayer->number, tplayer->number, target->id,
                                 value) < 0)
                    return -1;
            }
            if(self->target == NULL)
                return k67_error("missing convert target");
            if(k68_notify_target(self) < 0)
                return -1;
            if(view->game_1468_1064 == NULL)
                return k67_error("missing game+1468 +1064");
            if(*view->game_1468_1064 != NULL) {
                if(view->func_3074B0 == NULL)
                    return k67_error("missing 3074B0");
                if(view->func_3074B0(*view->game_1468_1064, self->owner, 1) < 0)
                    return -1;
            }
            return 0;
        }
        case 7: {
            float step;
            if(self->target == NULL)
                return k67_state(self, 3, view->queue) < 0 ? -1 : 0;
            if(k68_notify_target(self) < 0)
                return -1;
            if(k67_player(self->owner) == NULL || k67_step(view, &step) < 0)
                return -1;
            self->convert_f68 = self->convert_f68 + step;
            if(k67_step(view, &step) < 0)
                return -1;
            k67_set_f2C(self, k67_f2C(self) - step);
            if(!(k67_f2C(self) <= 0.0f))
                return 0;
            return k68_attempt(self, view);
        }
        default:
            return 0;
    }
}

static int k68_retarget(ps2_action_state_t *self, ps2_object_t *target,
                        const ps2_action_queue_view_t *view, int convert) {
    if(self == NULL)
        return k67_error("invalid action retarget");
    if(target == NULL)
        return 0;
    if(target == self->target) {
        uint8_t state = self->f0C;
        if(state == 4 || (uint8_t)(state - 6) < 2)
            return 1;
    }
    if(k67_set_target(self, target) < 0)
        return -1;
    self->x = target->x;
    self->y = target->y;
    self->z = target->z;
    if(convert) {
        self->convert_f70 = self->x;
        self->convert_f74 = self->y;
        self->convert_f78 = -1;
    }
    if(self->methods == NULL || self->methods->begin == NULL)
        return k67_error("missing action vt+24");
    return self->methods->begin(self, 1, view) < 0 ? -1 : 1;
}

int ps2_func_3562B0(ps2_action_state_t *self, ps2_object_t *target, float x, float y,
                    float z, const ps2_action_queue_view_t *view) {
    (void)x; (void)y; (void)z;
    return k68_retarget(self, target, view, 1);
}

/* ---- kind0x69 ---- */

int ps2_func_359AB0(ps2_action_state_t *self, const ps2_action_k67_view_t *view) {
    ps2_object_t *target, *owner;
    int r;
    if(self == NULL || view == NULL || self->owner == NULL)
        return k67_error("invalid func_359AB0 action/view");
    if((r = k68_prologue(self, view, 1)) <= 0)
        return r;
    target = self->target;
    if(target != NULL) {
        if((r = k68_is_ally(self, target)) < 0)
            return -1;
        if(r == 0) {
            if(k67_state(self, 1, view->queue) < 0 ||
               k67_owner_event(self->owner, 0x1FB, 0x25B) < 0)
                return -1;
            return 4;
        }
    }
    switch(self->f0C) {
        case 0xD:
            if(k67_owner_event(self->owner, 0x1F9, 0x25B) < 0 ||
               k67_state(self, 2, view->queue) < 0)
                return -1;
            return 3;
        case 1:
            return 1;
        case 2:
            return 0;
        case 0xB:
        case 4:
            return k68_children_state(self, view, self->f0C, 0);
        case 6: {
            int engaged;
            return k68_engage(self, view, &engaged) < 0 ? -1 : 0;
        }
        case 7: {
            float amount, step, rate, attr;
            ps2_object_player_t *player;
            target = self->target;
            if(target == NULL)
                return k67_state(self, 3, view->queue) < 0 ? -1 : 0;
            if(!(target->x == self->x && self->y == target->y)) {
                float distance, range;
                int32_t ignored;
                owner = self->owner;
                if(k67_distance(owner, target, &distance) < 0)
                    return -1;
                if((player = k67_player(self->owner)) == NULL ||
                   k67_resource(player, 0x168 / 4, &attr) < 0)
                    return -1;
                range = 0.0f == attr ? 0.1f : attr;
                if(!(distance <= range) && !(distance <= 0.5f))
                    return k67_state(self, 3, view->queue) < 0 ? -1 : 0;
                if((target = self->target) == NULL)
                    return k67_error("missing heal target");
                self->x = target->x;
                self->y = target->y;
                self->z = target->z;
                if(view->owner_vt2E4 == NULL)
                    return k67_error("missing owner vt+2E4");
                if(view->owner_vt2E4(self->owner, self->target, 0.0f, 0.0f, &ignored) < 0)
                    return -1;
            }
            owner = self->owner;
            if(owner->master == NULL || self->command == NULL ||
               (player = k67_player(owner)) == NULL)
                return k67_error("missing heal rate state");
            rate = owner->master->fD4 * self->command->data.f1C;
            if(k67_step(view, &step) < 0 || k67_resource(player, 0x164 / 4, &attr) < 0)
                return -1;
            amount = step * rate;
            if(!(attr <= 0.0f))
                amount = amount * attr;
            if((target = self->target) == NULL)
                return k67_error("missing heal target");
            if(view->object_vt98 == NULL)
                return k67_error("missing target vt+98");
            if((r = view->object_vt98(target, amount)) < 0)
                return -1;
            r &= 0xFF;
            if(r == 1)
                return k67_state(self, 3, view->queue) < 0 ? -1 : 0;
            if(r == 2) {
                if(k67_owner_event(self->owner, 0x1FB, 0x25B) < 0 ||
                   k67_state(self, 2, view->queue) < 0)
                    return -1;
            }
            return 0;
        }
        default:
            return 0;
    }
}

int ps2_func_35A080(ps2_action_state_t *self, ps2_object_t *target, float x, float y,
                    float z, const ps2_action_queue_view_t *view) {
    (void)x; (void)y; (void)z;
    return k68_retarget(self, target, view, 0);
}
