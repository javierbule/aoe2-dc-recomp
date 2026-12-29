#include "ps2_action_factory.h"
#include "ps2_behavior.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int factory_error(const char *message) {
    fprintf(stderr, "ps2 action factory: %s\n", message);
    return -1;
}

static float word_float(uint32_t word) {
    float value;
    memcpy(&value, &word, sizeof value);
    return value;
}

static uint32_t float_word(float value) {
    uint32_t word;
    memcpy(&word, &value, sizeof word);
    return word;
}

static void set_neg1_coords(ps2_action_state_t *self) {
    self->x = -1.0f;
    self->y = -1.0f;
    self->z = -1.0f;
}

static void copy_target_coords(ps2_action_state_t *self, const ps2_object_t *target) {
    self->x = target->x;
    self->y = target->y;
    self->z = target->z;
}

static int call_set_target(ps2_action_state_t *self, ps2_object_t *target) {
    if(self->methods == NULL || self->methods->set_target == NULL)
        return factory_error("missing action vt+5C");
    return self->methods->set_target(self, target) < 0 ? -1 : 1;
}

static int call_set_secondary(ps2_action_state_t *self, ps2_object_t *target) {
    if(self->methods == NULL || self->methods->set_secondary == NULL)
        return factory_error("missing action vt+60");
    return self->methods->set_secondary(self, target) < 0 ? -1 : 1;
}

static int call_behavior_notify(ps2_object_t *owner, int16_t a, int16_t b) {
    ps2_behavior_slot_t *slot = NULL;
    if(owner->vtable == NULL || owner->vtable->get_behavior == NULL)
        return 1;
    if(owner->vtable->get_behavior(owner, &slot) < 0)
        return -1;
    if(slot != NULL) {
        if(slot->state == NULL)
            return factory_error("missing action ctor behavior state");
        ps2_func_147180(slot->state, a);
        ps2_func_1471B0(slot->state, b);
    }
    return 1;
}

static int attack_resolve_defaults(ps2_action_state_t *self) {
    const ps2_object_master_t *master;
    if(self->owner == NULL || self->owner->master == NULL)
        return factory_error("missing attack action owner/master");
    master = self->owner->master;
    if(self->attack_g64 == NULL) {
        self->attack_g64 = master->secondary_walking_graphic != NULL ?
            master->secondary_walking_graphic : master->walking_graphic;
    }
    if(self->attack_g68 == NULL)
        self->attack_g68 = master->attack_graphic;
    if(self->attack_g6C == NULL)
        self->attack_g6C = master->standing_graphic;
    if(self->f44 == 0.0f)
        self->f44 = master->fF8;
    return 1;
}

int ps2_func_347DE0(ps2_action_state_t *self, ps2_object_t *owner,
                    ps2_object_t *target, const struct ps2_graphic *g64,
                    const struct ps2_graphic *g68, const struct ps2_graphic *g6C,
                    float range, float min_range, int16_t missile_id,
                    int16_t fire_flag, const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_347DE0 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 9;
    if(self->owner == NULL || self->owner->master == NULL)
        return factory_error("missing func_347DE0 owner master");
    if(!(self->owner->master->fFC <= 0.0f) && target != NULL) {
        if(target->master == NULL)
            return factory_error("missing func_347DE0 target master");
        if(target->master->type == 0x50 && target->f130 != NULL)
            target = target->f130;
    }
    if(call_set_target(self, target) < 0)
        return -1;
    if(target != NULL) {
        self->attack_x = target->x;
        self->attack_y = target->y;
        self->attack_z = target->z;
    } else {
        self->attack_x = -1.0f;
        self->attack_y = -1.0f;
        self->attack_z = -1.0f;
    }
    set_neg1_coords(self);
    self->attack_g64 = g64;
    self->attack_g68 = g68;
    self->attack_g6C = g6C;
    self->f44 = range;
    self->f70 = min_range;
    self->attack_f80 = missile_id;
    self->attack_f82 = fire_flag;
    self->attack_f84 = 0;
    self->attack_f85 = 0;
    if(target != NULL)
        self->attack_f4C = (target->owner == owner->owner) ? 1u : 0u;
    else
        self->attack_f4C = 0u;
    return attack_resolve_defaults(self);
}

int ps2_func_348000(ps2_action_state_t *self, ps2_object_t *owner,
                    float x, float y, float z,
                    const struct ps2_graphic *g64, const struct ps2_graphic *g68,
                    const struct ps2_graphic *g6C, float range, float min_range,
                    int16_t missile_id, int16_t fire_flag,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_348000 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 9;
    self->attack_x = -1.0f;
    self->attack_y = -1.0f;
    self->attack_z = -1.0f;
    self->x = x;
    self->y = y;
    self->z = z;
    self->attack_g64 = g64;
    self->attack_g68 = g68;
    self->attack_g6C = g6C;
    self->f44 = range;
    self->f70 = min_range;
    self->attack_f80 = missile_id;
    self->attack_f82 = fire_flag;
    self->attack_f84 = 0;
    self->attack_f4C = 0u;
    self->attack_f85 = 2u;
    return attack_resolve_defaults(self);
}

int ps2_func_34A590(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, ps2_object_t *target,
                    const ps2_action_queue_view_t *view) {
    int32_t res = 0;
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_34A590 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->f64 = 1u;
    self->kind = 3;
    self->command = command;
    if(target != NULL) {
        if(target->master == NULL)
            return factory_error("missing func_34A590 target master");
        if(target->master->type == 0x50 && target->f130 != NULL)
            target = target->f130;
    }
    if(call_set_target(self, target) < 0)
        return -1;
    if(view == NULL || view->factory == NULL || view->factory->func_34B350 == NULL)
        return factory_error("missing func_34A590 34B350 entry-point search");
    if(view->factory->func_34B350(self, &self->x, &self->y, &res) < 0)
        return -1;
    return 1;
}

int ps2_func_34B760(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, float x, float y, float z,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_34B760 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 4;
    self->command = command;
    self->x = x;
    self->y = y;
    self->z = z;
    return 1;
}

int ps2_func_34BCE0(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, ps2_object_t *target,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_34BCE0 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->gather_f50 = -1;
    self->kind = 5;
    self->command = command;
    if(call_set_target(self, target) < 0)
        return -1;
    if(target != NULL) {
        if(target->master == NULL)
            return factory_error("missing func_34BCE0 target master");
        copy_target_coords(self, target);
        self->gather_f50 = target->master->unit_class;
    }
    self->gather_f6C = 1u;
    self->gather_f6D = 0u;
    self->gather_f64 = 0.0f;
    self->gather_f68 = 0.0f;
    self->gather_f6E = 0u;
    self->gather_f6F = 0u;
    if(self->command != NULL && self->gather_f50 == 49) {
        const ps2_object_task_t *cmd = self->command;
        const ps2_object_master_t *master;
        ps2_object_t *live_owner = self->owner;
        float mult = 1.0f;
        float denom, num, div1;
        self->gather_f6C = 4u;
        self->gather_f6D = 0u;
        if(cmd->data.f16 != -1) {
            if(live_owner == NULL || live_owner->owner == NULL ||
               live_owner->owner->resources == NULL ||
               cmd->data.f16 < 0 ||
               (size_t)cmd->data.f16 >= live_owner->owner->resource_count)
                return factory_error("invalid func_34BCE0 resource index");
            mult = live_owner->owner->resources[cmd->data.f16];
        }
        if(live_owner == NULL || live_owner->master == NULL)
            return factory_error("missing func_34BCE0 owner master");
        master = live_owner->master;
        denom = master->fD4 * cmd->data.f1C;
        num = (float)master->f54 * mult;
        div1 = num / denom;
        self->gather_f64 = div1 / (float)self->gather_f6C;
        self->gather_f68 = 0.0f;
    }
    return 1;
}

int ps2_func_34BE60(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, float x, float y, float z,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_34BE60 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 5;
    self->command = command;
    self->x = x;
    self->y = y;
    self->z = z;
    self->gather_f50 = -1;
    self->gather_f6C = 1u;
    self->gather_f6D = 0u;
    self->gather_f64 = 0.0f;
    self->gather_f68 = 0.0f;
    self->gather_f6E = 0u;
    self->gather_f6F = 0u;
    return 1;
}

int ps2_func_34E1E0(ps2_action_state_t *self, ps2_object_t *owner,
                    ps2_object_t *target, const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_34E1E0 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 0x0D;
    return call_set_target(self, target);
}

int ps2_func_34E370(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_34E370 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 0x15;
    self->command = command;
    self->f64 = float_word(120.0f);
    return 1;
}

int ps2_func_3505E0(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, float x, float y, float z,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_3505E0 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 0x0C;
    self->command = command;
    self->x = x;
    self->y = y;
    self->z = z;
    return 1;
}

int ps2_func_351190(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, ps2_object_t *target,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_351190 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 0x6B;
    self->command = command;
    return call_set_target(self, target);
}

int ps2_func_3511F0(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, float x, float y, float z,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_3511F0 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 0x6B;
    self->command = command;
    self->x = x;
    self->y = y;
    self->z = z;
    return 1;
}

int ps2_func_352230(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, ps2_object_t *target,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_352230 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 0x65;
    self->command = command;
    self->f54 = 0u;
    if(target != NULL) {
        if(self->owner == NULL || self->owner->owner == NULL || target->owner == NULL)
            return factory_error("missing func_352230 owner player");
        if(self->owner->owner->number == target->owner->number) {
            if(call_set_target(self, target) < 0)
                return -1;
            copy_target_coords(self, target);
        }
    }
    return 1;
}

int ps2_func_3522E0(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, float x, float y, float z,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_3522E0 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 0x65;
    self->command = command;
    self->x = x;
    self->y = y;
    self->z = z;
    self->f54 = 0u;
    return 1;
}

int ps2_func_353680(ps2_action_state_t *self, ps2_object_t *owner,
                    ps2_object_t *target, const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_353680 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 0x87;
    return call_set_target(self, target);
}

static void init_convert_defaults(ps2_action_state_t *self) {
    self->convert_f64 = 1.0f;
    self->convert_f68 = -1.0f;
    self->convert_f7C = 0u;
    self->convert_f7D = 0u;
    self->k68_f6C = 0u;
    self->convert_f70 = 0.0f;
    self->convert_f74 = 0.0f;
    self->convert_f78 = -1;
}

int ps2_func_354AD0(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, ps2_object_t *target,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_354AD0 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    init_convert_defaults(self);
    self->kind = 0x68;
    self->command = command;
    if(call_set_target(self, target) < 0)
        return -1;
    if(target != NULL) {
        copy_target_coords(self, target);
        self->convert_f70 = self->x;
        self->convert_f74 = self->y;
    }
    self->attack_f4C = 0u;
    return 1;
}

int ps2_func_354B90(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, float x, float y, float z,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_354B90 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    init_convert_defaults(self);
    self->kind = 0x68;
    self->command = command;
    self->x = x;
    self->y = y;
    self->z = z;
    self->attack_f4C = 0u;
    return 1;
}

static int alloc_k6C_flags(ps2_action_state_t *self) {
    size_t count;
    if(self->owner == NULL || self->owner->owner == NULL ||
       self->owner->owner->registry == NULL)
        return factory_error("missing k6C owner/registry");
    count = self->owner->owner->registry->player_count;
    self->k6C_f64 = count > 0 ? calloc(count, 1) : NULL;
    if(count > 0 && self->k6C_f64 == NULL)
        return factory_error("k6C flag allocation failed");
    self->k6C_f64_count = count;
    return 1;
}

int ps2_func_356D10(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, ps2_object_t *target,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_356D10 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 0x6C;
    self->command = command;
    if(call_set_target(self, target) < 0)
        return -1;
    return alloc_k6C_flags(self);
}

int ps2_func_356D90(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, float x, float y, float z,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_356D90 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 0x6C;
    self->command = command;
    self->x = x;
    self->y = y;
    self->z = z;
    return alloc_k6C_flags(self);
}

int ps2_func_357260(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_357260 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 0x79;
    self->command = command;
    return 1;
}

int ps2_func_357540(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, ps2_object_t *target,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_357540 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 0x7A;
    self->command = command;
    if(call_set_target(self, target) < 0)
        return -1;
    if(target != NULL) {
        if(target->master == NULL)
            return factory_error("missing func_357540 target master");
        copy_target_coords(self, target);
        self->gather_f50 = target->master->id;
    }
    if(self->command != NULL && self->command->data.f30 == 1) {
        if(call_behavior_notify(self->owner, 731, 631) < 0)
            return -1;
    }
    return 1;
}

int ps2_func_359670(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, ps2_object_t *target,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_359670 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 0x69;
    self->command = command;
    if(call_set_target(self, target) < 0)
        return -1;
    if(target == NULL)
        return factory_error("missing func_359670 target");
    copy_target_coords(self, target);
    return 1;
}

int ps2_func_3596F0(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, float x, float y, float z,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_3596F0 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 0x69;
    self->command = command;
    self->x = x;
    self->y = y;
    self->z = z;
    return 1;
}

int ps2_func_35A210(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, ps2_object_t *target,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_35A210 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 0x6E;
    self->command = command;
    self->f64 = 0u;
    self->f74 = 0;
    self->f6C = -1.0f;
    self->f70 = -1.0f;
    self->k6E_f68 = -1;
    set_neg1_coords(self);
    self->gather_f50 = -1;
    if(call_set_target(self, target) < 0)
        return -1;
    if(target != NULL && target->state < 7) {
        if(target->master == NULL)
            return factory_error("missing func_35A210 target master");
        copy_target_coords(self, target);
        self->gather_f50 = target->master->unit_class;
    }
    return 1;
}

int ps2_func_35A2E0(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, float x, float y, float z,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_35A2E0 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 0x6E;
    self->command = command;
    self->f64 = 0u;
    self->f74 = 0;
    self->f6C = -1.0f;
    self->f70 = -1.0f;
    self->k6E_f68 = -1;
    self->x = x;
    self->y = y;
    self->z = z;
    self->gather_f50 = -1;
    return 1;
}

int ps2_func_35CA80(ps2_action_state_t *self, int32_t f48_word,
                    const ps2_action_queue_view_t *view, ps2_object_t *owner) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_35CA80 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->make_f48 = f48_word;
    self->kind = 0x7B;
    return 1;
}

int ps2_func_35CF40(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, ps2_object_t *target,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_35CF40 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 0x88;
    self->command = command;
    if(target != NULL) {
        if(call_set_target(self, target) < 0)
            return -1;
        set_neg1_coords(self);
    }
    return call_behavior_notify(self->owner, 731, 631);
}

int ps2_func_35E530(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, ps2_object_t *target,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_35E530 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 0x84;
    self->command = command;
    if(target != NULL) {
        if(call_set_target(self, target) < 0)
            return -1;
        set_neg1_coords(self);
    }
    return call_behavior_notify(self->owner, 731, 631);
}

int ps2_func_35EE90(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, float x, float y, float z,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_35EE90 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 0x83;
    self->command = command;
    self->x = x;
    self->y = y;
    self->z = z;
    self->f64 = (uint32_t)-1;
    return 1;
}

int ps2_func_360080(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, ps2_object_t *target,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_360080 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 0x6A;
    self->command = command;
    self->f64 &= ~0xFFu;
    self->k6A_f64 = 0u;
    self->f54 = 0u;
    if(call_set_target(self, target) < 0)
        return -1;
    if(target != NULL) {
        copy_target_coords(self, target);
        if(view == NULL || view->factory == NULL || view->factory->k6A == NULL)
            return factory_error("missing func_360080 k6A view for 360FA0");
        if(ps2_func_360FA0(self, view->factory->k6A) < 0)
            return -1;
    }
    return 1;
}

int ps2_func_360110(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, float x, float y, float z,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_360110 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 0x6A;
    self->command = command;
    self->x = x;
    self->y = y;
    self->z = z;
    self->f54 = 0u;
    self->f64 &= ~0xFFu;
    self->k6A_f64 = 0u;
    return 1;
}

int ps2_func_361370(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, ps2_object_t *target,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_361370 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 0x95;
    self->command = command;
    if(call_set_target(self, target) < 0)
        return -1;
    if(target != NULL)
        copy_target_coords(self, target);
    return call_behavior_notify(self->owner, 732, 632);
}

int ps2_func_363410(ps2_action_state_t *self, ps2_object_t *owner,
                    int16_t tech, int32_t value, const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_363410 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->research_f48 = value;
    self->kind = 0x67;
    self->research_f58 = tech;
    return 1;
}

int ps2_func_363A00(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, ps2_object_t *target,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_363A00 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 0x6F;
    self->command = command;
    if(target != NULL && target->state == 2) {
        if(self->owner == NULL)
            return factory_error("missing func_363A00 owner");
        if(target->owner == self->owner->owner) {
            if(call_set_secondary(self, target) < 0)
                return -1;
            set_neg1_coords(self);
        } else {
            if(call_set_target(self, target) < 0)
                return -1;
            copy_target_coords(self, target);
        }
    }
    self->k6F_f64 = -1.0f;
    self->k6F_f68 = -1.0f;
    return 1;
}

int ps2_func_363AE0(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, float x, float y, float z,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_363AE0 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 0x6F;
    self->command = command;
    self->x = x;
    self->y = y;
    self->z = z;
    self->k6F_f64 = -1.0f;
    self->k6F_f68 = -1.0f;
    return 1;
}

int ps2_func_35FAC0(ps2_action_state_t *self, ps2_object_t *owner, int32_t f48_word,
                    const ps2_action_queue_view_t *view) {
    ps2_behavior_slot_t *slot = NULL;
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_35FAC0 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->make_f48 = f48_word;
    self->kind = 0x7C;
    self->transform_f58 = 0u;
    self->f2C = 0u;
    if(owner->vtable == NULL || owner->vtable->get_behavior == NULL)
        return factory_error("missing func_35FAC0 owner vt+164");
    if(owner->vtable->get_behavior(owner, &slot) < 0)
        return -1;
    if(slot != NULL && slot->state != NULL) {
        ps2_func_147180(slot->state, 0x2DB);
        ps2_func_1471B0(slot->state, 0x277);
    }
    return 1;
}

int ps2_func_364E20(ps2_action_state_t *self, ps2_object_t *owner,
                    ps2_object_t *target, int32_t f48_word,
                    float x, float y, const ps2_action_queue_view_t *view) {
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_364E20 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->make_f48 = f48_word;
    self->kind = 0x7D;
    self->transform_f58 = 0u;
    if(call_set_target(self, target) < 0)
        return -1;
    self->x = x;
    self->y = y;
    self->f44 = 0.0f;
    self->f2C = 0u;
    if(target != NULL) {
        ps2_object_t *live = self->owner;
        int16_t id;
        if(live == NULL || live->master == NULL || live->owner == NULL)
            return factory_error("missing func_364E20 owner master/player");
        id = live->master->f1A2;
        if(id != -1) {
            const ps2_object_player_t *player = live->owner;
            if(player->master == NULL || id < 0 || (size_t)id >= player->master_count)
                return factory_error("invalid func_364E20 master id");
            if(player->master[id] != NULL)
                self->f44 = player->master[id]->fF8;
        }
    }
    return 1;
}

int ps2_func_365FA0(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_action_queue_view_t *view) {
    int32_t map_size = 0;
    float seconds;
    if(self == NULL || owner == NULL)
        return factory_error("invalid func_365FA0 action/owner");
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 0x78;
    self->countdown_f58 = 0u;
    self->countdown_f59 = 0u;
    if(view == NULL || view->factory == NULL || view->factory->game_2FEAA0 == NULL)
        return factory_error("missing func_365FA0 game_2FEAA0");
    if(view->factory->game_2FEAA0(view->factory->game, &map_size) < 0)
        return -1;
    switch((uint32_t)map_size) {
    case 0:
    case 1:
    case 2:
        seconds = 2000.0f;
        break;
    case 3:
        seconds = 3000.0f;
        break;
    case 4:
        seconds = 3500.0f;
        break;
    case 5:
        seconds = word_float(0x457A0000u);
        break;
    default:
        seconds = 3000.0f;
        break;
    }
    self->k78_f64 = seconds;
    self->f2C = float_word(seconds);
    return 1;
}

static ps2_action_state_t *alloc_action_slot(const ps2_action_queue_view_t *view,
                                             int *error) {
    ps2_action_state_t *action;
    *error = 0;
    if(view == NULL || view->actions == NULL) {
        *error = factory_error("missing action pool");
        return NULL;
    }
    action = ps2_func_366B70(view->actions);
    if(action == NULL)
        return NULL;
    return action;
}

int ps2_func_138F90(ps2_object_action_list_t *list, const ps2_object_task_t *task,
                    ps2_object_t *target, float x, float y, float z,
                    const ps2_action_queue_view_t *view,
                    ps2_action_state_t **result) {
    ps2_action_state_t *action = NULL;
    ps2_object_t *owner;
    int err = 0;
    if(result != NULL)
        *result = NULL;
    if(list == NULL || task == NULL || result == NULL)
        return factory_error("invalid func_138F90 list/task/result");
    owner = list->owner;
    if(owner == NULL)
        return factory_error("missing func_138F90 list owner");
    switch(task->data.f06) {
    case 13:
        action = alloc_action_slot(view, &err);
        if(err < 0)
            return -1;
        if(action != NULL && ps2_func_34E1E0(action, owner, target, view) < 0)
            return -1;
        break;
    case 21:
        action = alloc_action_slot(view, &err);
        if(err < 0)
            return -1;
        if(action != NULL && ps2_func_34E370(action, owner, task, view) < 0)
            return -1;
        break;
    case 5:
        action = alloc_action_slot(view, &err);
        if(err < 0)
            return -1;
        if(action != NULL) {
            int ok = target != NULL ?
                ps2_func_34BCE0(action, owner, task, target, view) :
                ps2_func_34BE60(action, owner, task, x, y, z, view);
            if(ok < 0)
                return -1;
        }
        break;
    case 4:
        action = alloc_action_slot(view, &err);
        if(err < 0)
            return -1;
        if(action != NULL && ps2_func_34B760(action, owner, task, x, y, z, view) < 0)
            return -1;
        break;
    case 7:
        if(owner->vtable != NULL && owner->vtable->get_behavior != NULL) {
            ps2_behavior_slot_t *slot = NULL;
            if(owner->vtable->get_behavior(owner, &slot) < 0)
                return -1;
            if(slot != NULL) {
                if(slot->state == NULL)
                    return factory_error("missing func_138F90 behavior state");
                ps2_func_1471B0(slot->state, 600);
                if(target != NULL) {
                    if(ps2_func_14BD20(slot->state, target->id,
                                       target->x, target->y, target->z) < 0)
                        return -1;
                } else {
                    if(ps2_func_14BD20(slot->state, -1, x, y, z) < 0)
                        return -1;
                }
            }
        }
        action = alloc_action_slot(view, &err);
        if(err < 0)
            return -1;
        if(action != NULL) {
            const ps2_object_master_t *master = owner->master;
            int ok;
            if(master == NULL)
                return factory_error("missing func_138F90 owner master");
            ok = target != NULL ?
                ps2_func_347DE0(action, owner, target,
                                task->graphics[0], task->graphics[1], NULL,
                                task->data.f24, master->f118,
                                master->f104, master->f108, view) :
                ps2_func_348000(action, owner, x, y, z,
                                task->graphics[0], task->graphics[1], NULL,
                                task->data.f24, master->f118,
                                master->f104, master->f108, view);
            if(ok < 0)
                return -1;
        }
        break;
    case 10:
        return factory_error("unimplemented original func_138F90 debug trap for task 10");
    default:
        *result = NULL;
        return 0;
    }
    *result = action;
    return action != NULL ? 1 : 0;
}

int ps2_func_27FF20(ps2_object_action_list_t *list, const ps2_object_task_t *task,
                    ps2_object_t *target, float x, float y, float z,
                    const ps2_action_queue_view_t *view,
                    ps2_action_state_t **result) {
    ps2_action_state_t *action = NULL;
    ps2_object_t *owner;
    int err = 0;
    if(result != NULL)
        *result = NULL;
    if(list == NULL || task == NULL || result == NULL)
        return factory_error("invalid func_27FF20 list/task/result");
    owner = list->owner;
    if(owner == NULL)
        return factory_error("missing func_27FF20 list owner");
    switch(task->data.f06) {
    case 136:
        action = alloc_action_slot(view, &err);
        if(err < 0) return -1;
        if(action != NULL && ps2_func_35CF40(action, owner, task, target, view) < 0)
            return -1;
        break;
    case 135:
        action = alloc_action_slot(view, &err);
        if(err < 0) return -1;
        if(action != NULL && ps2_func_353680(action, owner, target, view) < 0)
            return -1;
        break;
    case 125:
        action = alloc_action_slot(view, &err);
        if(err < 0) return -1;
        if(action != NULL && ps2_func_364E20(action, owner, target, -1, x, y, view) < 0)
            return -1;
        break;
    case 132:
        action = alloc_action_slot(view, &err);
        if(err < 0) return -1;
        if(action != NULL && ps2_func_35E530(action, owner, task, target, view) < 0)
            return -1;
        break;
    case 131:
        action = alloc_action_slot(view, &err);
        if(err < 0) return -1;
        if(action != NULL && ps2_func_35EE90(action, owner, task, x, y, z, view) < 0)
            return -1;
        break;
    case 12:
        action = alloc_action_slot(view, &err);
        if(err < 0) return -1;
        if(action != NULL && ps2_func_3505E0(action, owner, task, x, y, z, view) < 0)
            return -1;
        break;
    case 3:
        action = alloc_action_slot(view, &err);
        if(err < 0) return -1;
        if(action != NULL && ps2_func_34A590(action, owner, task, target, view) < 0)
            return -1;
        break;
    case 111:
        action = alloc_action_slot(view, &err);
        if(err < 0) return -1;
        if(action != NULL) {
            int ok = target != NULL ?
                ps2_func_363A00(action, owner, task, target, view) :
                ps2_func_363AE0(action, owner, task, x, y, z, view);
            if(ok < 0) return -1;
        }
        break;
    case 106:
        action = alloc_action_slot(view, &err);
        if(err < 0) return -1;
        if(action != NULL) {
            int ok = target != NULL ?
                ps2_func_360080(action, owner, task, target, view) :
                ps2_func_360110(action, owner, task, x, y, z, view);
            if(ok < 0) return -1;
        }
        break;
    case 110:
        action = alloc_action_slot(view, &err);
        if(err < 0) return -1;
        if(action != NULL) {
            int ok = target != NULL ?
                ps2_func_35A210(action, owner, task, target, view) :
                ps2_func_35A2E0(action, owner, task, x, y, z, view);
            if(ok < 0) return -1;
        }
        break;
    case 149:
        action = alloc_action_slot(view, &err);
        if(err < 0) return -1;
        if(action != NULL && ps2_func_361370(action, owner, task, target, view) < 0)
            return -1;
        break;
    case 122:
        action = alloc_action_slot(view, &err);
        if(err < 0) return -1;
        if(action != NULL && ps2_func_357540(action, owner, task, target, view) < 0)
            return -1;
        break;
    case 121:
        action = alloc_action_slot(view, &err);
        if(err < 0) return -1;
        if(action != NULL && ps2_func_357260(action, owner, task, view) < 0)
            return -1;
        break;
    case 108:
        action = alloc_action_slot(view, &err);
        if(err < 0) return -1;
        if(action != NULL) {
            int ok = target != NULL ?
                ps2_func_356D10(action, owner, task, target, view) :
                ps2_func_356D90(action, owner, task, x, y, z, view);
            if(ok < 0) return -1;
        }
        break;
    case 120:
        action = alloc_action_slot(view, &err);
        if(err < 0) return -1;
        if(action != NULL && ps2_func_365FA0(action, owner, view) < 0)
            return -1;
        break;
    case 107:
        action = alloc_action_slot(view, &err);
        if(err < 0) return -1;
        if(action != NULL) {
            int ok = target != NULL ?
                ps2_func_351190(action, owner, task, target, view) :
                ps2_func_3511F0(action, owner, task, x, y, z, view);
            if(ok < 0) return -1;
        }
        break;
    case 123:
        action = alloc_action_slot(view, &err);
        if(err < 0) return -1;
        if(action != NULL && ps2_func_35CA80(action, -1, view, owner) < 0)
            return -1;
        break;
    case 105:
        action = alloc_action_slot(view, &err);
        if(err < 0) return -1;
        if(action != NULL) {
            int ok = target != NULL ?
                ps2_func_359670(action, owner, task, target, view) :
                ps2_func_3596F0(action, owner, task, x, y, z, view);
            if(ok < 0) return -1;
        }
        break;
    case 104:
        action = alloc_action_slot(view, &err);
        if(err < 0) return -1;
        if(action != NULL) {
            int ok = target != NULL ?
                ps2_func_354AD0(action, owner, task, target, view) :
                ps2_func_354B90(action, owner, task, x, y, z, view);
            if(ok < 0) return -1;
        }
        break;
    case 101:
        action = alloc_action_slot(view, &err);
        if(err < 0) return -1;
        if(action != NULL) {
            int ok = target != NULL ?
                ps2_func_352230(action, owner, task, target, view) :
                ps2_func_3522E0(action, owner, task, x, y, z, view);
            if(ok < 0) return -1;
        }
        break;
    default:
        return ps2_func_138F90(list, task, target, x, y, z, view, result);
    }
    *result = action;
    return action != NULL ? 1 : 0;
}
