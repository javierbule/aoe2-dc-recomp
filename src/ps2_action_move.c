#include "ps2_action_move.h"
#include "ps2_action_attack.h"
#include "ps2_action_build.h"
#include "ps2_action_gather.h"
#include "ps2_action_k3.h"
#include "ps2_action_k67.h"
#include "ps2_action_k6A.h"
#include "ps2_action_k6E.h"
#include "ps2_action_k7A.h"
#include "ps2_action_k7C.h"
#include "ps2_action_k87.h"
#include "ps2_action_make.h"
#include "ps2_action_missile.h"
#include "ps2_behavior.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int move_error(const char *message) {
    fprintf(stderr, "ps2 action move: %s\n", message);
    return -1;
}

static const ps2_action_queue_view_t *move_queue(const ps2_action_update_view_t *view) {
    return view != NULL ? view->queue : NULL;
}

static int move_set_state(ps2_action_state_t *self, int32_t state,
                          const ps2_action_update_view_t *view) {
    if(self->methods == NULL || self->methods->set_state == NULL)
        return move_error("missing action vt+64");
    return self->methods->set_state(self, state, move_queue(view)) < 0 ? -1 : 0;
}

static int move_clear(ps2_action_state_t *self, int secondary) {
    int (*method)(ps2_action_state_t *, ps2_object_t *);
    if(self->methods == NULL)
        return move_error("missing action methods");
    method = secondary ? self->methods->set_secondary : self->methods->set_target;
    if(method == NULL)
        return move_error(secondary ? "missing action vt+60" : "missing action vt+5C");
    return method(self, NULL) < 0 ? -1 : 1;
}

static int move_notify(ps2_object_t *owner, int32_t event, int32_t value0,
                       int32_t value1) {
    if(owner == NULL || owner->vtable == NULL || owner->vtable->notify_event == NULL)
        return move_error("missing owner vt+168");
    return owner->vtable->notify_event(owner, owner->id, owner->id, event, value0,
                                       value1, 0) < 0 ? -1 : 1;
}

static int move_behavior(ps2_object_t *owner, ps2_behavior_slot_t **slot) {
    if(owner == NULL || owner->vtable == NULL || owner->vtable->get_behavior == NULL)
        return move_error("missing owner vt+164");
    return owner->vtable->get_behavior(owner, slot) < 0 ? -1 : 1;
}

static int move_behavior_state(ps2_object_t *owner, ps2_behavior_state_t **state) {
    ps2_behavior_slot_t *slot;
    if(move_behavior(owner, &slot) < 0)
        return -1;
    if(slot == NULL || slot->state == NULL)
        return move_error("missing owner vt+164 behavior state");
    *state = slot->state;
    return 1;
}

static int move_lookup(const ps2_action_state_t *self, int32_t id, ps2_object_t **out) {
    if(self->owner == NULL || self->owner->owner == NULL ||
       self->owner->owner->registry == NULL)
        return move_error("missing action owner world");
    *out = ps2_func_332E60(self->owner->owner->registry, id);
    return 1;
}

/* fp-bit __cmpdf2 reports unordered operands as greater. */
static int move_outside_half(float delta) {
    double value = (double)delta;
    return value < -0.5 || value > 0.5 || value != value;
}

static int move_state3(ps2_action_state_t *self, const ps2_action_update_view_t *view) {
    ps2_behavior_slot_t *slot;
    ps2_behavior_state_t *state;
    int32_t a2 = 0, a3 = 0, t0 = -1, result;
    int kept = 0;
    int r = ps2_func_350440(self);
    if(r < 0)
        return -1;
    if(r == 1) {
        if(move_behavior(self->owner, &slot) < 0)
            return -1;
        if(slot != NULL) {
            if(move_behavior_state(self->owner, &state) < 0)
                return -1;
            if(ps2_func_147170(state) != 0x2C7)
                return move_set_state(self, 1, view);
        }
    }
    if(self->target != NULL) {
        self->x = self->target->x;
        self->y = self->target->y;
        self->z = self->target->z;
    }
    if(move_behavior(self->owner, &slot) < 0)
        return -1;
    if(slot != NULL) {
        if(move_behavior_state(self->owner, &state) < 0)
            return -1;
        if(ps2_func_147170(state) == 0x2C7) {
            if(move_behavior_state(self->owner, &state) < 0)
                return -1;
            a2 = 1;
            if(ps2_func_151220(state) == 1) {
                if(move_behavior_state(self->owner, &state) < 0)
                    return -1;
                t0 = (int32_t)state->f168;
                if(move_behavior_state(self->owner, &state) < 0)
                    return -1;
                a3 = ps2_func_151410(state);
                kept = 1;
            } else {
                float dx = self->x - self->owner->x;
                float dy = self->y - self->owner->y;
                float sum = dx * dx;
                float dy2 = dy * dy;
                sum = sum + dy2;
                if(!(sqrtf(sum) < 3.0f))
                    a3 = 1;
            }
        }
    }
    if(view == NULL || view->owner_path_2F4 == NULL)
        return move_error("missing owner vt+2F4");
    if(view->owner_path_2F4(self->owner, self->target != NULL ? self->target->id : -1,
                            self->x, self->y, self->z, self->f44, a2, a3, t0, &result) < 0)
        return -1;
    /* DC: the original frees the kept patrol route before vt+2F4, because its
     * points are in the object by then; here vt+2F4 reads them from it. */
    if(kept && (move_behavior_state(self->owner, &state) < 0 ||
                ps2_func_151450(state, move_queue(view) != NULL ?
                                move_queue(view)->paths : NULL) < 0))
        return -1;
    return move_set_state(self, result == 1 ? 4 : 0xD, view);
}

static int move_state4(ps2_action_state_t *self, const ps2_action_update_view_t *view) {
    ps2_object_t *target = self->target, *owner;
    int32_t result;
    if(target != NULL) {
        float dx = self->x - target->x;
        float dy = self->y - target->y;
        if(move_outside_half(dx) || move_outside_half(dy)) {
            if(self->f3D == 0) {
                if(move_notify(self->owner, 0x1FC, 0, 0) < 0)
                    return -1;
                return move_set_state(self, 3, view);
            }
            if(self->f3D == 1)
                return move_set_state(self, 3, view);
        }
    }
    if(view == NULL || view->owner_path_288 == NULL)
        return move_error("missing owner vt+288");
    if(view->owner_path_288(self->owner, &result) < 0)
        return -1;
    if(result == 1)
        return move_set_state(self, 0xD, view);
    if(result != 2)
        return 0;
    owner = self->owner;
    target = self->target;
    if(owner->master == NULL)
        return move_error("missing owner master");
    if(owner->master->id == 0x7D && target != NULL) {
        if(target->master == NULL)
            return move_error("missing target master");
        if(target->master->id == 0x11D) {
            float dx = owner->f90 - target->x;
            float dy = owner->f98 - target->y;
            if(dx < -1.0f || !(dx <= 1.0f) || dy < -1.0f || !(dy <= 1.0f))
                return 0;
        }
    }
    return move_set_state(self, 1, view);
}

int ps2_func_34FDC0(ps2_action_state_t *self, const ps2_action_update_view_t *view) {
    ps2_object_t *found;
    int dead = 0;
    if(self == NULL || self->owner == NULL)
        return move_error("invalid func_34FDC0 action/owner");
    if(self->target != NULL && self->target->state >= 7) {
        dead = 1;
    } else if(self->target_id != -1) {
        if(move_lookup(self, self->target_id, &found) < 0)
            return -1;
        dead = found == NULL;
    }
    if(dead) {
        if(move_clear(self, 0) < 0)
            return -1;
        if(self->f3C == 1)
            return 5;
        if(move_notify(self->owner, 0x1FB, 0x262, self->target_id) < 0)
            return -1;
        return 4;
    }
    if(self->secondary_id != -1) {
        if(move_lookup(self, self->secondary_id, &found) < 0)
            return -1;
        if(found == NULL && move_clear(self, 1) < 0)
            return -1;
    }
    switch(self->f0C) {
    case 0xD:
        if(self->f3C == 0 && move_notify(self->owner, 0x1F9, 0x262, 0) < 0)
            return -1;
        return 3;
    case 1:
        if(self->f3C == 0 && move_notify(self->owner, 0x1FA, 0x262, 0) < 0)
            return -1;
        return 1;
    case 4:
        return move_state4(self, view);
    case 3:
        return move_state3(self, view);
    default:
        return 0;
    }
}

int ps2_func_34E4E0(ps2_action_state_t *self, const ps2_action_update_view_t *view) {
    ps2_object_t *owner;
    float f2C, f64;
    if(self == NULL)
        return move_error("invalid func_34E4E0 action");
    if(self->f0C == 1)
        return 1;
    if(self->f0C != 6)
        return 0;
    memcpy(&f2C, &self->f2C, sizeof f2C);
    memcpy(&f64, &self->f64, sizeof f64);
    owner = self->owner;
    if(owner == NULL)
        return move_error("missing func_34E4E0 owner");
    if(f2C <= 0.0f && !(f64 <= 0.0f)) {
        if(owner->carried_amount <= 0.0f) {
            if(owner->vtable == NULL || owner->vtable->state3 == NULL)
                return move_error("missing owner vt+80");
            if(owner->vtable->state3(owner) < 0)
                return -1;
        }
        return 0;
    }
    {
        const ps2_object_task_t *command = self->command;
        ps2_object_player_t *player = owner->owner;
        float before, amount, rate;
        if(command == NULL || owner->master == NULL || player == NULL)
            return move_error("missing func_34E4E0 command/master/player");
        if(view == NULL || view->world_step == NULL)
            return move_error("missing func_34E4E0 world+AC");
        before = owner->carried_amount;
        rate = owner->master->fD4 * command->data.f1C;
        amount = *view->world_step * rate;
        if(command->data.f30 != 0) {
            if(player->vtable == NULL || player->vtable->add_resource == NULL)
                return move_error("missing player vt+7C");
            if(player->vtable->add_resource(player, command->data.f14, amount, 0) < 0)
                return -1;
        } else {
            if(view->owner_vt94 == NULL)
                return move_error("missing owner vt+94");
            if(view->owner_vt94(owner, 1, 1, amount) < 0)
                return -1;
        }
        memcpy(&f2C, &self->f2C, sizeof f2C);
        f2C = f2C - (self->owner->carried_amount - before);
        memcpy(&self->f2C, &f2C, sizeof f2C);
    }
    return 0;
}

int ps2_func_346050(ps2_action_state_t *self, const ps2_action_update_view_t *view) {
    if(self == NULL)
        return move_error("invalid func_346050 action");
    switch(self->kind) {
    case 0x1:  return ps2_func_34FDC0(self, view);
    case 0x3:  return ps2_func_34AB60(self, view != NULL ? view->k3 : NULL);
    case 0x4:  return ps2_func_34BA30(self, move_queue(view));
    case 0x5:  return ps2_func_34CA90(self, view != NULL ? view->gather : NULL);
    case 0x8:  return ps2_func_34EF30(self, view != NULL ? view->missile : NULL);
    case 0x9:  return ps2_func_348930(self, view != NULL ? view->attack : NULL);
    case 0xC:  return ps2_func_350890(self, view != NULL ? view->make : NULL);
    case 0xD:  return ps2_func_13BE90(self, move_queue(view));
    case 0x15: return ps2_func_34E4E0(self, view);
    case 0x65: return ps2_func_352DA0(self, view != NULL ? view->build : NULL);
    case 0x66: return ps2_func_35DC40(self, view != NULL ? view->make : NULL);
    case 0x67: return ps2_func_363680(self, view != NULL ? view->k67 : NULL);
    case 0x68: return ps2_func_3558E0(self, view != NULL ? view->k67 : NULL);
    case 0x69: return ps2_func_359AB0(self, view != NULL ? view->k67 : NULL);
    case 0x6A: return ps2_func_360700(self, view != NULL ? view->k6A : NULL);
    case 0x6B: return ps2_func_351530(self, view != NULL ? view->k6B : NULL);
    case 0x6C: return ps2_func_356ED0(self, view != NULL ? view->k6E : NULL);
    case 0x6E: return ps2_func_35B0E0(self, view != NULL ? view->k6E : NULL);
    case 0x6F: return ps2_func_364490(self, view != NULL ? view->k6E : NULL);
    case 0x78: return ps2_func_366510(self, view != NULL ? view->k7A : NULL);
    case 0x79: return ps2_func_357330(self, view != NULL ? view->k7A : NULL);
    case 0x7A: return ps2_func_357EE0(self, view != NULL ? view->k7A : NULL);
    case 0x7B: return ps2_func_35CC10(self, view != NULL ? view->k7A : NULL);
    case 0x7C: return ps2_func_35FE20(self, view != NULL ? view->k7C : NULL);
    case 0x7D: return ps2_func_365210(self, view != NULL ? view->k7C : NULL);
    case 0x83: return ps2_func_35F600(self, view != NULL ? view->k7C : NULL);
    case 0x84: return ps2_func_35E7C0(self, view != NULL ? view->k7C : NULL);
    case 0x85: return ps2_func_356900(self, view != NULL ? view->k87 : NULL);
    case 0x86: return ps2_func_365BA0(self, view != NULL ? view->k87 : NULL);
    case 0x87: return ps2_func_353C10(self, view != NULL ? view->k87 : NULL);
    case 0x88: return ps2_func_35D1D0(self, view != NULL ? view->k87 : NULL);
    case 0x95: return ps2_func_361BF0(self, view != NULL ? view->k87 : NULL);
    default:
        return 0;
    }
}
