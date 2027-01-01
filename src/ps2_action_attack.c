#include "ps2_action_attack.h"
#include "ps2_math.h"
#include "ps2_sprite.h"
#include "ps2_tribe.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

enum {
    EVENT_LOST = 0x1F9, EVENT_DONE = 0x1FA, EVENT_ALLY = 0x1FB, EVENT_VALUE = 0x258
};

static int attack_error(const char *message) {
    fprintf(stderr, "ps2 attack action: %s\n", message);
    return -1;
}

static float timer_get(const ps2_action_state_t *self) {
    float value;
    memcpy(&value, &self->f2C, sizeof value);
    return value;
}

static void timer_set(ps2_action_state_t *self, float value) {
    memcpy(&self->f2C, &value, sizeof value);
}

static int set_state(ps2_action_state_t *self, int32_t state,
                     const ps2_action_attack_view_t *view) {
    if(self->methods == NULL || self->methods->set_state == NULL)
        return attack_error("missing action vt+64");
    return self->methods->set_state(self, state, view->queue) < 0 ? -1 : 1;
}

static int set_target(ps2_action_state_t *self, ps2_object_t *target) {
    if(self->methods == NULL || self->methods->set_target == NULL)
        return attack_error("missing action vt+5C");
    return self->methods->set_target(self, target) < 0 ? -1 : 1;
}

static int set_secondary(ps2_action_state_t *self, ps2_object_t *target) {
    if(self->methods == NULL || self->methods->set_secondary == NULL)
        return attack_error("missing action vt+60");
    return self->methods->set_secondary(self, target) < 0 ? -1 : 1;
}

/* owner vt+168(owner, id, id, event, 0x258, value, 0) */
static int notify(ps2_object_t *owner, int32_t event, int32_t value) {
    if(owner->vtable == NULL || owner->vtable->notify_event == NULL)
        return attack_error("missing owner vt+168");
    return owner->vtable->notify_event(owner, owner->id, owner->id, event, EVENT_VALUE,
                                       value, 0) < 0 ? -1 : 1;
}

static int behavior(ps2_object_t *owner, ps2_behavior_slot_t **slot) {
    *slot = NULL;
    if(owner->vtable == NULL || owner->vtable->get_behavior == NULL)
        return attack_error("missing owner vt+164");
    return owner->vtable->get_behavior(owner, slot) < 0 ? -1 : 1;
}

/* Re-queries vt+164 and requires the slot's state, as the original does. */
static int behavior_state(ps2_object_t *owner, ps2_behavior_state_t **state) {
    ps2_behavior_slot_t *slot;
    if(behavior(owner, &slot) < 0)
        return -1;
    if(slot == NULL || slot->state == NULL)
        return attack_error("missing owner vt+164 behavior state");
    *state = slot->state;
    return 1;
}

static int relation(ps2_object_t *target, ps2_object_t *owner,
                    const ps2_action_attack_view_t *view, int32_t *result) {
    if(view->relation_100 == NULL)
        return attack_error("missing target vt+100");
    if(view->relation_100(target, owner->owner, result) < 0)
        return -1;
    *result &= 0xFF;
    return 1;
}

static int sprites_30(ps2_object_t *owner, const ps2_action_attack_view_t *view,
                      int32_t *result) {
    if(view->sprites_30 == NULL)
        return attack_error("missing sprite list vt+30");
    if(view->sprites_30(owner->sprites, owner->graphic, result) < 0)
        return -1;
    *result &= 0xFF;
    return 1;
}

/* 202B10 returns the player's +00 word. */
static int32_t player_f00(const ps2_object_player_t *player) {
    return player->resource_f00;
}

static const ps2_technology_combat_attributes_t *combat(const ps2_object_master_t *master,
                                                        const ps2_action_attack_view_t *view) {
    if(view->combat_master == NULL) {
        attack_error("missing combat master fields");
        return NULL;
    }
    const ps2_technology_combat_attributes_t *fields = view->combat_master(master);
    if(fields == NULL)
        attack_error("missing live combat master fields");
    return fields;
}

static int valid(const ps2_action_state_t *self, const ps2_action_attack_view_t *view) {
    if(self == NULL || view == NULL)
        return attack_error("invalid action or view");
    if(self->owner == NULL || self->owner->master == NULL || self->owner->owner == NULL)
        return attack_error("missing action owner/master/player");
    return 1;
}

int ps2_func_1962D0(ps2_object_t *self, const ps2_action_attack_view_t *view) {
    const ps2_technology_combat_attributes_t *fields;
    if(self == NULL || self->master == NULL || view == NULL)
        return attack_error("invalid func_1962D0 object");
    fields = combat(self->master, view);
    if(fields == NULL || fields->f100 == NULL)
        return attack_error("missing func_1962D0 master+100");
    memcpy(&self->fFC, fields->f100, sizeof self->fFC);
    return 1;
}

int ps2_func_34A340(ps2_action_state_t *self, const ps2_action_attack_view_t *view) {
    ps2_object_t *owner;
    int32_t result = 0;
    if(valid(self, view) < 0)
        return -1;
    owner = self->owner;
    if(self->target != NULL) {
        if(view->attack_330 == NULL)
            return attack_error("missing owner vt+330");
        if(view->attack_330(owner, self->target, owner, &result) < 0)
            return -1;
    } else {
        if(view->attack_334 == NULL)
            return attack_error("missing owner vt+334");
        if(view->attack_334(owner, owner, self->x, self->y, self->z, &result) < 0)
            return -1;
    }
    self->attack_f84 = 0;
    return result;
}

int ps2_func_3484B0(ps2_action_state_t *self, const ps2_action_attack_view_t *view) {
    if(self == NULL || view == NULL)
        return attack_error("invalid func_3484B0 action");
    if(set_state(self, 1, view) < 0)
        return -1;
    return 1;
}

static int accept_target(ps2_action_state_t *self, ps2_object_t *target,
                         const ps2_action_attack_view_t *view) {
    self->attack_f85 = 0;
    if(set_target(self, target) < 0)
        return -1;
    self->attack_x = target->x;
    self->attack_y = target->y;
    self->attack_z = target->z;
    if(set_state(self, 4, view) < 0)
        return -1;
    return 1;
}

int ps2_func_349800(ps2_action_state_t *self, ps2_object_t *target, float x, float y, float z,
                    const ps2_action_attack_view_t *view) {
    const ps2_technology_combat_attributes_t *fields;
    ps2_object_t *owner;
    float speed, distance, range, value;
    (void)x; (void)y; (void)z;
    if(target == NULL)
        return 0;
    if(valid(self, view) < 0)
        return -1;
    owner = self->owner;
    fields = combat(owner->master, view);
    if(fields == NULL || fields->fFC == NULL)
        return attack_error("missing func_349800 master+FC");
    if(!(*fields->fFC <= 0.0f)) {
        if(target->master == NULL)
            return attack_error("missing func_349800 target master");
        if(target->master->type == 0x50 && target->f130 != NULL)
            target = target->f130;
    }
    if(target == self->target) {
        uint8_t state = self->f0C;
        if(state == 4 || state == 11 || (uint8_t)(state - 5) < 3)
            return 1;
    }
    if(owner->vtable == NULL || owner->vtable->speed == NULL)
        return attack_error("missing owner vt+114");
    if(owner->vtable->speed(owner, &speed) < 0)
        return -1;
    if(!(0.0f == speed)) {
        ps2_behavior_state_t *state;
        int32_t known;
        if(behavior_state(owner, &state) < 0)
            return -1;
        if(view->behavior_D0 == NULL)
            return attack_error("missing behavior vt+D0");
        if(view->behavior_D0(state, target->id, &known) < 0)
            return -1;
        if(known != 0)
            return accept_target(self, target, view);
    }
    if(ps2_func_2690D0(owner, target, &distance) < 0)
        return -1;
    range = self->f44;
    if(view->query_124 == NULL)
        return attack_error("missing owner vt+124");
    if(view->query_124(owner, &value) < 0)
        return -1;
    if(value <= 0.1f)
        range += 0.5f;
    if(!(distance <= range))
        return 0;
    return accept_target(self, target, view);
}

/* Shared tail: optional event, state1, result5. */
static int finish_done(ps2_action_state_t *self, const ps2_action_attack_view_t *view) {
    if(self->f3C == 0 && notify(self->owner, EVENT_DONE, 0) < 0)
        return -1;
    if(set_state(self, 1, view) < 0)
        return -1;
    return 5;
}

/* Clear target, state13, optional lost event, result3. */
static int finish_lost(ps2_action_state_t *self, const ps2_action_attack_view_t *view) {
    if(set_target(self, NULL) < 0 || set_state(self, 13, view) < 0)
        return -1;
    if(self->f3C == 0 && notify(self->owner, EVENT_LOST, 0) < 0)
        return -1;
    return 3;
}

/* true when the owner's player is numbered, its +00 word is clear and the
 * behavior target f44[0] is -1 (or with check_f00==0 only the last two). */
static int behavior_idle(ps2_object_t *owner, int check_f00, int *idle) {
    ps2_behavior_slot_t *slot;
    ps2_behavior_state_t *state;
    *idle = 1;
    if(owner->owner->number == 0)
        return 1;
    if(check_f00 && player_f00(owner->owner) != 0)
        return 1;
    if(behavior(owner, &slot) < 0)
        return -1;
    if(slot == NULL) {
        *idle = 0;
        return 1;
    }
    if(behavior_state(owner, &state) < 0)
        return -1;
    *idle = ps2_func_147170(state) == -1;
    return 1;
}

static int update_lost_target(ps2_action_state_t *self, const ps2_object_registry_t *world,
                              ps2_group_t *group, const ps2_action_attack_view_t *view) {
    ps2_object_t *owner = self->owner;
    ps2_behavior_slot_t *slot;
    ps2_behavior_state_t *state;
    float speed;
    int idle;
    if(self->target != NULL && ps2_func_332E60(world, self->target_id) == NULL &&
       set_target(self, NULL) < 0)
        return -1;
    if(behavior(owner, &slot) < 0)
        return -1;
    if(slot != NULL) {
        ps2_object_t *target = self->target;
        if(target != NULL && target->owner == NULL)
            return attack_error("missing target player");
        if(target == NULL || target->owner->number != 0 || owner->master->unit_class != 4) {
            if(behavior_state(owner, &state) < 0)
                return -1;
            ps2_func_14BCE0(state);
        }
    }
    if(set_target(self, NULL) < 0)
        return -1;
    self->x = self->y = self->z = -1.0f;
    owner = self->owner;
    if(behavior_idle(owner, 1, &idle) < 0)
        return -1;
    if(idle)
        return finish_done(self, view);
    if(behavior(owner, &slot) < 0)
        return -1;
    if(slot == NULL) {
        /* DC: only the buildings that shoot have a behaviour here. Whatever it
         * said, at speed 0 the original ends the order. */
        if(owner->vtable == NULL || owner->vtable->speed == NULL)
            return attack_error("missing owner vt+114");
        if(owner->vtable->speed(owner, &speed) < 0)
            return -1;
        if(speed <= 0.0f)
            return finish_done(self, view);
    }
    if(behavior_state(owner, &state) < 0)
        return -1;
    if(state->f2E == 0) {
        if(owner->vtable == NULL || owner->vtable->speed == NULL)
            return attack_error("missing owner vt+114");
        if(owner->vtable->speed(owner, &speed) < 0)
            return -1;
        if(!(speed <= 0.0f) && self->owner->master->unit_class != 4) {
            uint32_t fEC = 0;
            if(group != NULL) {
                if(view->group_fEC == NULL)
                    return attack_error("missing group+EC");
                if(view->group_fEC(group, &fEC) < 0)
                    return -1;
            }
            if(group == NULL || fEC == 0) {
                if(set_state(self, 5, view) < 0)
                    return -1;
                return 5;
            }
        }
    }
    return finish_done(self, view);
}

/* Returns 0..5, or 6 to continue with the common checks at 348E54. */
static int update_live_target(ps2_action_state_t *self, const ps2_action_attack_view_t *view) {
    ps2_object_t *owner = self->owner, *target = self->target;
    int32_t rel;
    int idle;
    if(target->x == self->attack_x && target->y == self->attack_y)
        return 6;
    self->attack_x = target->x;
    self->attack_y = target->y;
    self->attack_z = target->z;
    if(relation(target, owner, view, &rel) < 0)
        return -1;
    if(target->master == NULL)
        return attack_error("missing target master");
    if(rel == 0xF || (rel == 0x80 && target->master->f57 != 0)) {
        if(self->f0C != 5 && self->f0C != 11)
            return 6;
        return set_state(self, 4, view) < 0 ? -1 : 0;
    }
    if(self->f0C != 4 && self->f0C != 5)
        return 6;
    if(behavior_idle(owner, 0, &idle) < 0)
        return -1;
    if(idle)
        return finish_lost(self, view);
    if(self->f0C == 5)
        return 6;
    return set_state(self, 5, view) < 0 ? -1 : 0;
}

static int update_reload(ps2_action_state_t *self, const ps2_action_attack_view_t *view) {
    ps2_object_t *owner = self->owner;
    int32_t value, frame;
    if(self->attack_f84 == 0) {
        if(view->query_A0 == NULL)
            return attack_error("missing owner vt+A0");
        if(view->query_A0(owner, &value) < 0)
            return -1;
        if((value & 0xFF) == 1) {
            if(self->target == NULL && self->attack_f85 == 0)
                return set_state(self, 2, view) < 0 ? -1 : 0;
            if(ps2_func_1962D0(owner, view) < 0 || set_state(self, 6, view) < 0)
                return -1;
            if(self->f0C == 13 || self->f0C == 4 || self->f0C == 5)
                return 0;
            if(set_state(self, 7, view) < 0)
                return -1;
        }
    }
    if(self->attack_f84 == 0) {
        if(sprites_30(owner, view, &value) < 0)
            return -1;
        if(value != 1) {
            if(owner->graphic == NULL)
                return attack_error("missing owner graphic");
            if(owner->graphic->flags & 1)
                return 0;
        }
        if(self->target == NULL && self->attack_f85 == 0)
            return set_state(self, 2, view) < 0 ? -1 : 0;
        return set_state(self, 6, view) < 0 ? -1 : 0;
    }
    if(owner->master->unit_class == 0x33 && player_f00(owner->owner) != 0)
        return ps2_func_34A340(self, view) < 0 ? -1 : 1;
    {
        const ps2_technology_combat_attributes_t *fields = combat(owner->master, view);
        if(fields == NULL || fields->f104 == NULL)
            return attack_error("missing master+104");
        if(*fields->f104 == -1) {
            if(owner->graphic == NULL)
                return attack_error("missing owner graphic");
            frame = (int16_t)ps2_func_123350(0.5f * (float)owner->graphic->frames);
        } else {
            frame = self->attack_f82;
        }
    }
    if(frame != 0) {
        if(view->sprites_2C == NULL)
            return attack_error("missing sprite list vt+2C");
        if(view->sprites_2C(owner->sprites, owner->graphic, frame, &value) < 0)
            return -1;
        if(value == 0)
            return 0;
    }
    return ps2_func_34A340(self, view) < 0 ? -1 : 0;
}

static int update_children(ps2_action_state_t *self, const ps2_action_attack_view_t *view) {
    ps2_object_t *owner = self->owner, *target;
    int32_t result, rel;
    float distance;
    if(self->children == NULL || view->queue == NULL || view->queue->update_list_18 == NULL)
        return attack_error("missing child list vt+18");
    result = view->queue->update_list_18(self->children, view->queue);
    if(result < 0)
        return -1;
    result &= 0xFF;
    if(result == 0) {
        target = self->target;
        if(target == NULL || fabsf(self->f44) <= 1.0e-7f)
            return 0;
        if(ps2_func_2690D0(owner, target, &distance) < 0)
            return -1;
        if(distance <= self->f44 && set_state(self, 6, view) < 0)
            return -1;
        return 0;
    }
    if(result == 3) {
        if(set_state(self, 13, view) < 0)
            return -1;
        if(self->f3C == 0 && notify(self->owner, EVENT_LOST, 0) < 0)
            return -1;
        return 3;
    }
    if(result == 4) {
        if(set_state(self, 14, view) < 0)
            return -1;
        if(self->f3C == 0 && notify(self->owner, EVENT_ALLY, self->target_id) < 0)
            return -1;
        return 4;
    }
    if(result != 1 && result != 2)
        return 0;
    if(self->f0C == 5 || self->f0C == 11) {
        target = self->target;
        if(target == NULL) {
            if(self->f3C == 0 && notify(self->owner, EVENT_DONE, 0) < 0)
                return -1;
            return set_state(self, 1, view) < 0 ? -1 : 1;
        }
        if(relation(target, owner, view, &rel) < 0)
            return -1;
        if(target->master == NULL)
            return attack_error("missing target master");
        if(rel == 0 || (rel == 0x80 && target->master->f57 == 0)) {
            if(self->f0C == 5) {
                ps2_object_player_t *player = self->owner->owner;
                if(player->number != 0 && !(self->f44 < 1.0f) && player_f00(player) == 0)
                    return set_state(self, 11, view) < 0 ? -1 : 0;
            }
            return finish_lost(self, view);
        }
    }
    return set_state(self, 6, view) < 0 ? -1 : 0;
}

int ps2_func_348930(ps2_action_state_t *self, const ps2_action_attack_view_t *view) {
    const ps2_object_registry_t *world;
    ps2_object_t *owner, *target;
    ps2_group_t *group;
    int32_t value;
    int result, idle;
    if(valid(self, view) < 0)
        return -1;
    owner = self->owner;
    world = owner->owner->registry;
    if(world == NULL)
        return attack_error("missing owner world");
    timer_set(self, timer_get(self) + view->step);
    if(self->target != NULL && self->target_id == -1)
        self->target = NULL;
    if(self->secondary != NULL && self->secondary_id == -1)
        self->secondary = NULL;
    if(ps2_func_333B30(world->groups, owner->f64, &group) < 0)
        return -1;
    if(self->target_id != -1) {
        target = self->target;
        if(target == NULL || ps2_func_332E60(world, self->target_id) == NULL ||
           self->target->state >= 3)
            return update_lost_target(self, world, group, view);
        result = update_live_target(self, view);
        if(result != 6)
            return result;
    }
    if(self->secondary_id != -1 && ps2_func_332E60(world, self->secondary_id) == NULL &&
       set_secondary(self, NULL) < 0)
        return -1;
    owner = self->owner;
    target = self->target;
    if(target != NULL && owner->owner->number != 0) {
        if(target->master == NULL || target->owner == NULL)
            return attack_error("missing target master/player");
        if(self->attack_f4C == 0 || target->master->unit_class != 0x3A) {
            ps2_object_player_t *player = owner->owner;
            if(player->vtable == NULL || player->vtable->is_ally == NULL)
                return attack_error("missing player vt+24");
            value = player->vtable->is_ally(player, target->owner->number);
            if(value < 0)
                return -1;
            if(value != 0) {
                if(set_state(self, 1, view) < 0)
                    return -1;
                if(self->f3C == 0 && notify(self->owner, EVENT_ALLY, self->target_id) < 0)
                    return -1;
                return 1;
            }
        }
    }
    target = self->target;
    if(target != NULL && target->f1C != NULL) {
        if(behavior_idle(self->owner, 1, &idle) < 0)
            return -1;
        if(idle) {
            if(set_state(self, 1, view) < 0)
                return -1;
            if(self->f3C == 0 && notify(self->owner, EVENT_ALLY, self->target_id) < 0)
                return -1;
            return 4;
        }
        if(set_target(self, NULL) < 0)
            return -1;
        self->x = self->y = self->z = -1.0f;
        {
            ps2_behavior_slot_t *slot;
            ps2_behavior_state_t *state;
            if(behavior(self->owner, &slot) < 0)
                return -1;
            if(slot != NULL) {
                if(behavior_state(self->owner, &state) < 0)
                    return -1;
                ps2_func_14BCE0(state);
            }
        }
        return set_state(self, 5, view) < 0 ? -1 : 0;
    }
    switch(self->f0C) {
    case 13:
        return notify(self->owner, EVENT_LOST, 0) < 0 ? -1 : 3;
    case 1:
        return 1;
    case 2:
        if(sprites_30(self->owner, view, &value) < 0)
            return -1;
        if(value != 1)
            return 0;
        if(set_target(self, NULL) < 0)
            return -1;
        if(self->f3C == 0 && notify(self->owner, EVENT_DONE, 0) < 0)
            return -1;
        if(set_state(self, 1, view) < 0)
            return -1;
        return self->f3C == 1 ? 5 : 2;
    case 7:
        return update_reload(self, view);
    case 6: {
        int32_t word = -1;
        if(view->func_3499D0 == NULL)
            return attack_error("missing func_3499D0");
        if(view->func_3499D0(self, &word, view, &value) < 0)
            return -1;
        if(value == 2)
            return set_state(self, 13, view) < 0 ? -1 : 0;
        if(value == 1) {
            if(ps2_func_1962D0(self->owner, view) < 0 || set_state(self, 7, view) < 0)
                return -1;
        }
        return 0;
    }
    case 11:
    case 5:
    case 4:
        return update_children(self, view);
    default:
        return 0;
    }
}
