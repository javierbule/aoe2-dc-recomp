#include "ps2_action_core_a.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "ps2_action_gather.h"
#include "ps2_action_k3.h"
#include "ps2_action_missile.h"
#include "ps2_math.h"
#include "ps2_random.h"
#include "ps2_sprite.h"
#include "ps2_tribe.h"

#ifdef __clang__
#pragma STDC FP_CONTRACT OFF
#endif

static const uint32_t CORE_A_PI_BITS = 0x40490FDBu;     /* gp-7FC0 */
static const uint32_t CORE_A_TWO_PI_BITS = 0x40C90FDBu; /* gp-7EEC */
static const uint32_t CORE_A_LEAD_CLAMP = 0x3F933333u;  /* gp-7EDC, 1.15f */

static int ca_error(const char *message) {
    fprintf(stderr, "ps2 action core_a: %s\n", message);
    return -1;
}

static float ca_float(uint32_t bits) {
    float value;
    memcpy(&value, &bits, sizeof value);
    return value;
}

static uint32_t ca_bits(float value) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof bits);
    return bits;
}

static const ps2_action_core_a_view_t *ca_view(const ps2_action_dispatch_view_t *view) {
    if(view == NULL || view->core_a == NULL) {
        ca_error("missing core_a view");
        return NULL;
    }
    return view->core_a;
}

static int ca_entry(ps2_action_state_t *self, const ps2_action_dispatch_view_t *view) {
    if(self == NULL || view == NULL)
        return ca_error("invalid action/view");
    return 1;
}

static int ca_set_state(ps2_action_state_t *self, int32_t state,
                        const ps2_action_dispatch_view_t *view) {
    if(self->methods == NULL || self->methods->set_state == NULL)
        return ca_error("missing original action vt+64");
    return self->methods->set_state(self, state, view->queue) < 0 ? -1 : 1;
}

static int ca_set_target(ps2_action_state_t *self, ps2_object_t *target) {
    if(self->methods == NULL || self->methods->set_target == NULL)
        return ca_error("missing original action vt+5C");
    return self->methods->set_target(self, target) < 0 ? -1 : 1;
}

static int ca_set_secondary(ps2_action_state_t *self, ps2_object_t *target) {
    if(self->methods == NULL || self->methods->set_secondary == NULL)
        return ca_error("missing original action vt+60");
    return self->methods->set_secondary(self, target) < 0 ? -1 : 1;
}

static int ca_graphic(ps2_object_t *owner, const struct ps2_graphic *graphic,
                      const ps2_action_dispatch_view_t *view) {
    if(owner == NULL || owner->vtable == NULL || owner->vtable->set_graphic == NULL)
        return ca_error("missing original owner vt+4C");
    return owner->vtable->set_graphic(owner, view->queue != NULL ? view->queue->graphics : NULL,
                                      graphic) < 0 ? -1 : 1;
}

static int ca_standing(ps2_object_t *owner, const ps2_action_dispatch_view_t *view) {
    if(owner == NULL || owner->master == NULL)
        return ca_error("missing owner master standing graphic");
    return ca_graphic(owner, owner->master->standing_graphic, view);
}

static int ca_notify(ps2_object_t *owner, int32_t target_id, int32_t event,
                     int32_t value0, int32_t value1, int32_t value2) {
    if(owner == NULL || owner->vtable == NULL || owner->vtable->notify_event == NULL)
        return ca_error("missing original owner vt+168");
    return owner->vtable->notify_event(owner, owner->id, target_id, event, value0,
                                       value1, value2) < 0 ? -1 : 1;
}

static ps2_action_state_t *ca_alloc(const ps2_action_dispatch_view_t *view, int *ok) {
    *ok = 1;
    if(view->queue == NULL || view->queue->actions == NULL) {
        *ok = 0;
        ca_error("missing original action pool");
        return NULL;
    }
    return ps2_func_366C30(view->queue->actions);
}

/* ---- Kind 0x3 (34A630 / 34A680 / 34A780) ---- */

int ps2_func_34A630(ps2_action_state_t *self, const ps2_action_dispatch_view_t *view) {
    if(ca_entry(self, view) < 0)
        return -1;
    return ps2_func_13B820(self, view->queue);
}

static int k3_game_notice(ps2_action_state_t *self, int32_t msg,
                          const ps2_action_core_a_view_t *cav) {
    if(self->owner == NULL || self->owner->owner == NULL)
        return ca_error("missing kind3 owner player");
    if(cav->game == NULL || cav->game_vt48 == NULL)
        return ca_error("missing kind3 game vt+48");
    return cav->game_vt48(cav->game, msg, self->owner->owner->number) < 0 ? -1 : 1;
}

int ps2_func_34A680(ps2_action_state_t *self, int32_t mode,
                    const ps2_action_dispatch_view_t *view) {
    const ps2_action_core_a_view_t *cav;
    ps2_object_t *target;
    int32_t v0;
    (void)mode;
    if(ca_entry(self, view) < 0)
        return -1;
    if(self->owner == NULL)
        return ca_error("missing func_34A680 owner");
    if(self->owner->f1C != NULL)
        return ca_set_state(self, 0xD, view);
    target = self->target;
    if(target == NULL)
        return ca_set_state(self, 4, view);
    if((cav = ca_view(view)) == NULL)
        return -1;
    if(cav->object_vtE0 == NULL)
        return ca_error("missing kind3 target vt+E0");
    if(cav->object_vtE0(target, &v0) < 0)
        return -1;
    if((v0 & 0xFF) != 0)
        return ca_set_state(self, 4, view);
    target = self->target;
    if(target == NULL || target->master == NULL)
        return ca_error("missing kind3 target master");
    if(k3_game_notice(self, target->master->type == 0x50 ? 0xBF9 : 0xBFA, cav) < 0)
        return -1;
    return ca_set_state(self, 0xB, view);
}

int ps2_func_34A780(ps2_action_state_t *self, int32_t state,
                    const ps2_action_dispatch_view_t *view) {
    const ps2_action_core_a_view_t *cav;
    ps2_action_state_t *child;
    ps2_object_t *target;
    int32_t mode_s2 = 0, res;
    int is_type80 = 0, ok;
    if(ca_entry(self, view) < 0)
        return -1;
    if(ps2_func_138D10(self->children, view->queue) < 0)
        return -1;
    self->f0C = (uint8_t)state;
    switch(self->f0C) {
    case 1:
    case 0xD:
    case 0xE:
        if(self->children != NULL && ps2_func_138D10(self->children, view->queue) < 0)
            return -1;
        return ca_standing(self->owner, view);
    case 2:
        self->f2C = ca_bits(1.0f);
        return ca_standing(self->owner, view);
    case 0xB:
        if((cav = ca_view(view)) == NULL)
            return -1;
        if(cav->func_34B350 == NULL)
            return ca_error("missing func_34B350");
        if(cav->func_34B350(self, &self->x, &self->y, &res) < 0)
            return -1;
        child = ca_alloc(view, &ok);
        if(!ok)
            return -1;
        if(child != NULL) {
            if(self->command == NULL)
                return ca_error("missing kind3 action command");
            if(ps2_func_34FA60(child, self->owner, self->command->graphics[0],
                               self->x, self->y, self->z, 0.0f, view->queue) < 0)
                return -1;
        }
        if(child == NULL)
            return ca_set_state(self, 0xD, view);
        if(ps2_func_139430(self->children, child, view->queue) < 0)
            return -1;
        child->f3C = 1;
        child->f3D = 2;
        return 1;
    case 4:
        target = self->target;
        if(target != NULL) {
            if(target->master == NULL)
                return ca_error("missing kind3 target master");
            if(target->master->type == 0x50)
                is_type80 = 1;
        }
        if(target != NULL) {
            if((cav = ca_view(view)) == NULL)
                return -1;
            if(cav->object_vtE0 == NULL)
                return ca_error("missing kind3 target vt+E0");
            if(cav->object_vtE0(target, &res) < 0)
                return -1;
            if((res & 0xFF) == 0) {
                if(k3_game_notice(self, is_type80 ? 0xBF9 : 0xBFA, cav) < 0)
                    return -1;
                return ca_set_state(self, 0xB, view);
            }
        }
        if(self->target != NULL) {
            float dist;
            if(self->command == NULL)
                return ca_error("missing kind3 action command");
            if(ps2_func_2690D0(self->owner, self->target, &dist) < 0)
                return -1;
            if(dist <= self->command->data.f24) {
                if(view->k3 == NULL || view->k3->func_34AF70 == NULL)
                    return ca_error("missing kind3 func_34AF70");
                if(view->k3->func_34AF70(self, view->queue, &res) < 0)
                    return -1;
                if(res != 0)
                    return ca_set_state(self, 1, view);
            }
        }
        if(is_type80) {
            child = ca_alloc(view, &ok);
            if(!ok)
                return -1;
            if(child != NULL) {
                if(self->command == NULL)
                    return ca_error("missing kind3 action command");
                if(ps2_func_34FB10(child, self->owner, self->target,
                                   self->command->graphics[0], self->command->data.f24,
                                   view->queue) < 0)
                    return -1;
            }
        } else {
            if((cav = ca_view(view)) == NULL)
                return -1;
            if(cav->func_34B350 == NULL)
                return ca_error("missing func_34B350");
            if(cav->func_34B350(self, &self->x, &self->y, &mode_s2) < 0)
                return -1;
            child = ca_alloc(view, &ok);
            if(!ok)
                return -1;
            if(child != NULL) {
                if(self->command == NULL)
                    return ca_error("missing kind3 action command");
                if(ps2_func_34FA60(child, self->owner, self->command->graphics[0],
                                   self->x, self->y, self->z, 0.0f, view->queue) < 0)
                    return -1;
            }
        }
        if(child == NULL)
            return ca_set_state(self, 0xD, view);
        if(ps2_func_139430(self->children, child, view->queue) < 0)
            return -1;
        child->f3C = 1;
        child->f3D = 2;
        if(!is_type80 && self->target != NULL) {
            if((cav = ca_view(view)) == NULL)
                return -1;
            if(mode_s2 == 1) {
                if(cav->target_vt17C == NULL)
                    return ca_error("missing kind3 target vt+17C");
                if(cav->target_vt17C(self->target, 1, 0, self->x, self->y,
                                     self->target->z, 0.0f) < 0)
                    return -1;
            } else if(mode_s2 == 2) {
                if(self->owner == NULL || cav->target_vt17C == NULL)
                    return ca_error("missing kind3 owner/target vt+17C");
                if(cav->target_vt17C(self->target, 2, 0, self->owner->x, self->owner->y,
                                     self->target->z, 0.0f) < 0)
                    return -1;
            }
        }
        return 1;
    default:
        return 1;
    }
}

/* ---- Kind 0x4 (34B7D0 / 34B830) ---- */

int ps2_func_34B7D0(ps2_action_state_t *self, int32_t mode,
                    const ps2_action_dispatch_view_t *view) {
    (void)mode;
    if(ca_entry(self, view) < 0)
        return -1;
    return ca_set_state(self, self->x == -1.0f ? 3 : 0xB, view);
}

int ps2_func_34B830(ps2_action_state_t *self, int32_t state,
                    const ps2_action_dispatch_view_t *view) {
    const struct ps2_graphic *graphic;
    ps2_action_state_t *child;
    int ok;
    if(ca_entry(self, view) < 0)
        return -1;
    if(ps2_func_138D10(self->children, view->queue) < 0)
        return -1;
    self->f0C = (uint8_t)state;
    switch(self->f0C) {
    case 1:
    case 0xD:
    case 0xE:
        return ca_standing(self->owner, view);
    case 3:
        if(ca_notify(self->owner, self->owner != NULL ? self->owner->id : 0,
                     0x202, 0x25D, 0, 0) < 0)
            return -1;
        return ca_standing(self->owner, view);
    case 2:
        if(ca_standing(self->owner, view) < 0 ||
           ca_set_target(self, NULL) < 0 ||
           ca_set_secondary(self, NULL) < 0)
            return -1;
        self->x = -1.0f;
        self->y = -1.0f;
        self->z = -1.0f;
        return 1;
    case 0xB:
        if(self->command != NULL && self->command->graphics[0] != NULL) {
            graphic = self->command->graphics[0];
        } else {
            if(self->owner == NULL || self->owner->master == NULL)
                return ca_error("missing kind4 owner master walking graphic");
            graphic = self->owner->master->walking_graphic;
        }
        child = ca_alloc(view, &ok);
        if(!ok)
            return -1;
        if(child != NULL &&
           ps2_func_34FA60(child, self->owner, graphic, self->x, self->y, self->z,
                           0.0f, view->queue) < 0)
            return -1;
        if(child == NULL)
            return ca_set_state(self, 0xD, view);
        child->f3C = 1;
        return ps2_func_139430(self->children, child, view->queue);
    default:
        return 1;
    }
}

/* ---- Kind 0x5 (34BFA0 / 34C180) ---- */

int ps2_func_34BFA0(ps2_action_state_t *self, int32_t mode,
                    const ps2_action_dispatch_view_t *view) {
    ps2_object_t *owner, *target, *rule_obj;
    if(ca_entry(self, view) < 0)
        return -1;
    owner = self->owner;
    if(owner == NULL || self->command == NULL)
        return ca_error("missing func_34BFA0 owner/command");
    if(owner->carried_resource != self->command->data.f14) {
        if(owner->vtable == NULL || owner->vtable->set_resource == NULL)
            return ca_error("missing func_34BFA0 owner vt+90");
        if(owner->vtable->set_resource(owner, self->command->data.f14, 0.0f) < 0)
            return -1;
    }
    if(self->gather_f50 == 0x31 && self->target != NULL && self->target->f3A >= 2) {
        if(ca_set_target(self, NULL) < 0)
            return -1;
        return ca_set_state(self, 1, view);
    }
    if(mode == 0)
        return ca_set_state(self, 3, view);
    target = self->target;
    if(target == NULL)
        return ca_set_state(self, 3, view);
    if(target->master == NULL)
        return ca_error("missing func_34BFA0 target master");
    rule_obj = (target->master->type == 0x50 && target->f130 != NULL) ? target->f130 : target;
    owner = self->owner;
    if(owner == NULL || owner->master == NULL || rule_obj->master == NULL)
        return ca_error("missing func_34BFA0 owner/rule master");
    if(target->owner == owner->owner &&
       (rule_obj->master->id == owner->master->fD8 ||
        rule_obj->master->id == owner->master->fDA) &&
       !(owner->carried_amount <= 0.0f)) {
        if(ca_set_secondary(self, target) < 0 || ca_set_target(self, NULL) < 0)
            return -1;
        self->x = -1.0f;
        self->y = -1.0f;
        self->z = -1.0f;
        return ca_set_state(self, 8, view);
    }
    return ca_set_state(self, 4, view);
}

static int k5_apply_347A10(ps2_action_state_t *self, const ps2_action_dispatch_view_t *view,
                           const ps2_action_core_a_view_t *cav) {
    const struct ps2_graphic *graphic = NULL;
    if(cav->func_347A10 == NULL)
        return ca_error("missing func_347A10");
    if(cav->func_347A10(self, &graphic) < 0)
        return -1;
    return ca_graphic(self->owner, graphic, view);
}

int ps2_func_34C180(ps2_action_state_t *self, int32_t state,
                    const ps2_action_dispatch_view_t *view) {
    const ps2_action_core_a_view_t *cav;
    const struct ps2_graphic *graphic = NULL;
    ps2_action_state_t *child;
    ps2_object_t *owner, *target, *found = NULL;
    int32_t res;
    int ok;
    if(ca_entry(self, view) < 0)
        return -1;
    if(ps2_func_138D10(self->children, view->queue) < 0)
        return -1;
    self->f0C = (uint8_t)state;
    switch(self->f0C) {
    case 1:
    case 0xD:
    case 0xE:
        if((cav = ca_view(view)) == NULL)
            return -1;
        self->f2C = 0;
        return k5_apply_347A10(self, view, cav);
    case 2:
        if((cav = ca_view(view)) == NULL)
            return -1;
        self->f2C = 0;
        if(k5_apply_347A10(self, view, cav) < 0 ||
           ca_set_target(self, NULL) < 0 ||
           ca_set_secondary(self, NULL) < 0)
            return -1;
        self->x = -1.0f;
        self->y = -1.0f;
        self->z = -1.0f;
        return 1;
    case 3:
        if((cav = ca_view(view)) == NULL)
            return -1;
        owner = self->owner;
        if(owner == NULL || owner->master == NULL || owner->owner == NULL)
            return ca_error("missing kind5 state3 owner/master/player");
        if(self->secondary != NULL) {
            if(ca_notify(owner, owner->id, 0x202, 0x261, self->gather_f50,
                         self->secondary->id) < 0)
                return -1;
        } else if(owner->master->fD8 == -1) {
            if(ca_notify(owner, owner->id, 0x202, 0x261, self->gather_f50,
                         view->gather != NULL && view->gather->built_only ? -1 : 0) < 0)
                return -1;
        } else {
            if(view->gather == NULL || view->gather->find_1EC080 == NULL)
                return ca_error("missing kind5 find_1EC080");
            if(view->gather->find_1EC080(&owner->owner->objects, owner->master->fD8,
                                         owner->master->fDA,
                                              view->gather->built_only ? 1 : 0, 2,
                                              view->gather->built_only ? owner : NULL,
                                         owner->x, owner->y, &found) < 0)
                return -1;
            owner = self->owner;
            if(ca_notify(owner, owner->id, 0x202, 0x261, self->gather_f50,
                         found != NULL ? found->id : 0) < 0)
                return -1;
        }
        self->f2C = ca_bits(-10.0f);
        return k5_apply_347A10(self, view, cav);
    case 0xF:
    case 0xB:
    case 0xF2:
        self->f2C = 0;
        child = ca_alloc(view, &ok);
        if(!ok)
            return -1;
        if(child != NULL) {
            if((cav = ca_view(view)) == NULL)
                return -1;
            if(cav->func_3478D0 == NULL || self->command == NULL)
                return ca_error("missing kind5 func_3478D0/command");
            if(cav->func_3478D0(self, &graphic) < 0 ||
               ps2_func_34FA60(child, self->owner, graphic, self->x, self->y, self->z,
                               self->command->data.f24, view->queue) < 0)
                return -1;
        }
        if(child == NULL)
            return ca_set_state(self, 0xD, view);
        child->f3C = 1;
        return ps2_func_139430(self->children, child, view->queue);
    case 4: {
        int fast_path = 0;
        self->f2C = 0;
        target = self->target;
        if(target == NULL)
            return ca_set_state(self, 0xD, view);
        self->x = target->x;
        self->y = target->y;
        self->z = target->z;
        if((cav = ca_view(view)) == NULL)
            return -1;
        if(self->gather_f6C == 1) {
            fast_path = 1;
        } else if(cav->game_f9C4 != NULL && *cav->game_f9C4 != 0) {
            fast_path = 1;
        }
        if(fast_path) {
            child = ca_alloc(view, &ok);
            if(!ok)
                return -1;
            if(child != NULL) {
                if(cav->func_3478D0 == NULL || self->command == NULL)
                    return ca_error("missing kind5 func_3478D0/command");
                if(cav->func_3478D0(self, &graphic) < 0 ||
                   ps2_func_34FB10(child, self->owner, self->target, graphic,
                                   self->command->data.f24, view->queue) < 0)
                    return -1;
            }
        } else {
            const ps2_object_master_t *tm;
            int32_t x0, y0, w, h, tx, ty, tries = 0;
            if(self->target->master == NULL)
                return ca_error("missing kind5 target master");
            tm = self->target->master;
            x0 = ps2_func_123350(self->x - tm->size_x);
            y0 = ps2_func_123350(self->y - tm->size_y);
            w = ps2_func_123350(2.0f * tm->size_x);
            h = ps2_func_123350(2.0f * tm->size_y);
            tx = self->gather_f6E;
            ty = self->gather_f6F;
            while(tries < 10 &&
                  (uint8_t)tx == self->gather_f6E &&
                  (uint8_t)ty == self->gather_f6F) {
                int32_t rx = ps2_func_1AAB30();
                int32_t ry = ps2_func_1AAB30();
                tx = (int32_t)((uint32_t)x0 + (uint32_t)(w != 0 ? (rx % w) : 0));
                ty = (int32_t)((uint32_t)y0 + (uint32_t)(h != 0 ? (ry % h) : 0));
                ++tries;
            }
            self->gather_f6E = (uint8_t)tx;
            self->gather_f6F = (uint8_t)ty;
            child = ca_alloc(view, &ok);
            if(!ok)
                return -1;
            if(child != NULL) {
                float fx = (float)tx, fy = (float)ty;
                if(cav->func_3478D0 == NULL || self->command == NULL)
                    return ca_error("missing kind5 func_3478D0/command");
                if(cav->func_3478D0(self, &graphic) < 0 ||
                   ps2_func_34FA60(child, self->owner, graphic, fx, fy, self->z,
                                   self->command->data.f24, view->queue) < 0)
                    return -1;
            }
        }
        if(child == NULL)
            return ca_set_state(self, 0xD, view);
        if(ps2_func_139430(self->children, child, view->queue) < 0)
            return -1;
        child->f3C = 1;
        return 1;
    }
    case 6:
        if((cav = ca_view(view)) == NULL)
            return -1;
        target = self->target;
        if(target != NULL) {
            if(target->master == NULL || self->owner == NULL)
                return ca_error("missing kind5 state6 target master/owner");
            if(target->master->unit_class == 0x31 && target->owner != self->owner->owner) {
                if(target->construction <= 0.0f)
                    return ca_set_state(self, 1, view);
                if(cav->target_vt58 == NULL)
                    return ca_error("missing kind5 target vt+58");
                if(cav->target_vt58(target, self->owner->owner) < 0)
                    return -1;
            }
        }
        target = self->target;
        if(target != NULL) {
            if(target->master == NULL)
                return ca_error("missing kind5 state6 target master");
            if((target->master->id == 0x32 || target->master->id == 0xC7) &&
               target->state < 2)
                return ca_set_state(self, 3, view);
        }
        self->f2C = 0;
        if(cav->func_3478D0 == NULL)
            return ca_error("missing kind5 func_3478D0");
        if(cav->func_3478D0(self, &graphic) < 0)
            return -1;
        return ca_graphic(self->owner, graphic, view);
    case 7:
        self->f2C = 0;
        owner = self->owner;
        if(owner == NULL || self->command == NULL)
            return ca_error("missing kind5 state7 owner/command");
        if(owner->carried_resource != self->command->data.f14) {
            if(owner->vtable == NULL || owner->vtable->set_resource == NULL)
                return ca_error("missing kind5 owner vt+90");
            if(owner->vtable->set_resource(owner, self->command->data.f14, 0.0f) < 0)
                return -1;
        }
        if(ca_graphic(self->owner, self->command->graphics[1], view) < 0)
            return -1;
        if(self->command->sounds[0] != NULL) {
            if(view->gather == NULL)
                return ca_error("missing kind5 gather view for sound");
            if(ps2_func_25F6E0(self->command->sounds[0], view->gather->sounds,
                               0, 0, -1, -1) < 0)
                return -1;
        }
        return 1;
    case 8:
        if((cav = ca_view(view)) == NULL)
            return -1;
        self->gather_f6D = 0;
        owner = self->owner;
        if(owner == NULL || owner->master == NULL || owner->owner == NULL)
            return ca_error("missing kind5 state8 owner/master/player");
        if(owner->carried_amount <= 0.0f) {
            target = self->target;
            if(target != NULL && target->carried_amount <= 0.0f) {
                if(target->master == NULL || cav->owner_vt150 == NULL)
                    return ca_error("missing kind5 target master / owner vt+150");
                if(cav->owner_vt150(owner, target->master->id, &res) < 0)
                    return -1;
                if((res & 0xFF) == 0 && ca_set_target(self, NULL) < 0)
                    return -1;
            }
            return ca_set_state(self, 3, view);
        }
        if(self->secondary == NULL) {
            if(owner->master->fD8 == -1) {
                if(ca_set_secondary(self, NULL) < 0)
                    return -1;
            } else {
                if(cav->owner_vt158 == NULL || view->gather == NULL ||
                   view->gather->find_1EC080 == NULL)
                    return ca_error("missing kind5 owner vt+158 / find_1EC080");
                if(cav->owner_vt158(owner, &res) < 0)
                    return -1;
                if((res & 0xFF) == 1) {
                    found = NULL;
                    owner = self->owner;
                    if(view->gather->find_1EC080(&owner->owner->objects,
                                                 owner->master->fD8, owner->master->fDA,
                                                 1, 2, owner, owner->x, owner->y,
                                                 &found) < 0 ||
                       ca_set_secondary(self, found) < 0)
                        return -1;
                }
                if(self->secondary == NULL) {
                    found = NULL;
                    owner = self->owner;
                    if(view->gather->find_1EC080(&owner->owner->objects,
                                                 owner->master->fD8, owner->master->fDA,
                                                 1, 2, NULL, owner->x, owner->y,
                                                 &found) < 0 ||
                       ca_set_secondary(self, found) < 0)
                        return -1;
                }
            }
        }
        if(self->secondary == NULL) {
            if(ca_notify(self->owner, self->owner->id, 0x203, 0x261, 0, 0) < 0)
                return -1;
            return ca_set_state(self, 0xD, view);
        }
        child = ca_alloc(view, &ok);
        if(!ok)
            return -1;
        if(child != NULL) {
            if(cav->func_3478D0 == NULL || self->command == NULL)
                return ca_error("missing kind5 func_3478D0/command");
            if(cav->func_3478D0(self, &graphic) < 0 ||
               ps2_func_34FB10(child, self->owner, self->secondary, graphic,
                               self->command->data.f24, view->queue) < 0)
                return -1;
        }
        if(child == NULL)
            return ca_set_state(self, 0xD, view);
        if(ps2_func_139430(self->children, child, view->queue) < 0)
            return -1;
        child->f3C = 1;
        return 1;
    default:
        return 1;
    }
}

/* ---- Kind 0x8 (34E7B0 / 34E7F0 / 34EB20) ---- */

int ps2_func_34E7B0(ps2_action_state_t *self, const ps2_action_dispatch_view_t *view) {
    if(ca_entry(self, view) < 0)
        return -1;
    if(self->missile_hits != NULL) {
        if(view->missile == NULL || view->missile->release_hits == NULL)
            return ca_error("missing kind8 1ECFD0 release_hits");
        if(view->missile->release_hits(view->missile, self->missile_hits, 1) < 0)
            return -1;
        self->missile_hits = NULL;
    }
    return ps2_func_13B820(self, view->queue);
}

int ps2_func_34E7F0(ps2_action_state_t *self, int32_t mode,
                    const ps2_action_dispatch_view_t *view) {
    if(ca_entry(self, view) < 0)
        return -1;
    if(mode == 0)
        return ca_set_state(self, 4, view);
    if(self->target != NULL)
        return ca_set_state(self, 3, view);
    if(self->x == -1.0f || self->y == -1.0f)
        return ca_set_state(self, 1, view);
    return ca_set_state(self, 3, view);
}

int ps2_func_34EB20(ps2_action_state_t *self, int32_t state,
                    const ps2_action_dispatch_view_t *view) {
    const ps2_action_core_a_view_t *cav;
    ps2_object_t *owner;
    float tx = 0.0f, ty = 0.0f, tz = 0.0f;
    float dx, dy, dz, dist, angle;
    if(ca_entry(self, view) < 0)
        return -1;
    self->f0C = (uint8_t)state;
    if(self->f0C == 1) {
        if(self->owner == NULL || self->owner->vtable == NULL ||
           self->owner->vtable->state3 == NULL)
            return ca_error("missing kind8 owner vt+80");
        return self->owner->vtable->state3(self->owner) < 0 ? -1 : 1;
    }
    if(self->f0C != 3)
        return 1;
    if((cav = ca_view(view)) == NULL)
        return -1;
    if(cav->func_34E890 == NULL || view->missile == NULL)
        return ca_error("missing kind8 func_34E890 / missile view");
    if(cav->func_34E890(self, &tx, &ty, &tz) < 0)
        return -1;
    owner = self->owner;
    if(owner == NULL || owner->master == NULL || owner->vtable == NULL)
        return ca_error("missing kind8 owner/master/vtable");
    dx = tx - owner->x;
    dz = tz - owner->z;
    dy = ty - owner->y;
    {
        float xy2 = dx * dx + dy * dy;
        dist = sqrtf(xy2 + dz * dz);
    }
    self->missile_f78 = dist;

    if(owner->master->f12C == 1 && self->target != NULL) {
        float tspd = 0.0f;
        if(cav->target_vt10C == NULL)
            return ca_error("missing kind8 target vt+10C");
        if(cav->target_vt10C(self->target, &tspd) < 0)
            return -1;
        if(!(tspd <= 0.0f)) {
            float f24 = 0.0f, ang = 0.0f, cos_v = 0.0f, sin_v = 0.0f;
            float clamp = ca_float(CORE_A_LEAD_CLAMP);
            float pi = ca_float(CORE_A_PI_BITS), two_pi = ca_float(CORE_A_TWO_PI_BITS);
            float vx, vy, px, py, d2, mspd, denom;
            if(cav->target_vt10C(self->target, &f24) < 0)
                return -1;
            if(!(f24 <= clamp))
                f24 = clamp;
            if(cav->target_vt110 == NULL || cav->half_sine == NULL)
                return ca_error("missing kind8 target vt+110 / half_sine");
            if(cav->target_vt110(self->target, &ang) < 0 ||
               ps2_func_33D560(cav->half_sine,
                               ps2_func_123350((pi + 4096.0f * ang) / two_pi),
                               &cos_v) < 0)
                return -1;
            vx = f24 * cos_v;
            if(cav->target_vt110(self->target, &ang) < 0 ||
               ps2_func_33D530(cav->half_sine,
                               ps2_func_123350((pi + 4096.0f * ang) / two_pi),
                               &sin_v) < 0)
                return -1;
            vy = f24 * sin_v;
            px = dx + vx;
            py = dy + vy;
            d2 = sqrtf((px * px + py * py) + dz * dz);
            mspd = self->owner->master->speed;
            denom = mspd + (dist - d2);
            if(!(denom <= mspd / 2.0f)) {
                float t_lead = dist / denom;
                dx = dx + vx * t_lead;
                dy = dy + vy * t_lead;
                dist = sqrtf((dx * dx + dy * dy) + dz * dz);
            }
        }
    }

    self->missile_f64 = dx / dist;
    self->missile_f68 = dy / dist;
    self->missile_f6C = dz / dist;
    if(ps2_func_33D590(self->missile_f68, self->missile_f64,
                       view->missile->atan_table, &angle) < 0)
        return -1;
    owner = self->owner;
    if(owner->vtable->set_angle == NULL)
        return ca_error("missing kind8 owner vt+C4");
    owner->vtable->set_angle(owner, angle);
    self->f2C = 0;

    owner = self->owner;
    if(0.0f == owner->master->f130) {
        self->missile_f70 = 0.0f;
        self->missile_f74 = 0.0f;
    } else {
        float half_t = 0.0f, grav, f2, acc_z;
        if(!(owner->master->speed <= 0.0f))
            half_t = dist / owner->master->speed;
        half_t = half_t / 2.0f;
        grav = self->owner->master->f130;
        if(grav <= 0.0f) {
            float gd = grav * dist;
            f2 = dist * gd;
        } else {
            f2 = -(grav * dist);
        }
        acc_z = (2.0f * f2) / (half_t * half_t);
        self->missile_f74 = acc_z;
        self->missile_f70 = (-acc_z) * half_t;
    }

    owner = self->owner;
    if(owner->graphic == NULL)
        return ca_error("missing kind8 owner graphic");
    if(owner->graphic->frames >= 2 && (owner->graphic->flags & 1) != 1) {
        float pitch = 0.0f, scaled;
        int16_t frame;
        if(ps2_func_33D590(owner->master->speed,
                           (self->missile_f6C + self->missile_f70) / 2.0f,
                           view->missile->atan_table, &pitch) < 0)
            return -1;
        owner = self->owner;
        scaled = pitch * (float)owner->graphic->frames;
        frame = (int16_t)ps2_func_123350(scaled / ca_float(CORE_A_PI_BITS));
        if(ps2_func_182E00(owner->sprites, view->missile->sprite_nodes,
                           owner->graphic, frame) < 0)
            return -1;
    }
    return ca_set_state(self, 4, view);
}

/* ---- Kind 0x9 (348190 / 348300 / 3484E0) ---- */

int ps2_func_348190(ps2_action_state_t *self, const ps2_action_dispatch_view_t *view) {
    if(ca_entry(self, view) < 0)
        return -1;
    return ps2_func_13B820(self, view->queue);
}

int ps2_func_348300(ps2_action_state_t *self, int32_t mode,
                    const ps2_action_dispatch_view_t *view) {
    ps2_behavior_slot_t *slot = NULL;
    ps2_object_t *owner;
    int32_t word = -1, dummy = 0, known = 0;
    float speed = 0.0f;
    if(ca_entry(self, view) < 0)
        return -1;
    if(view->attack == NULL)
        return ca_error("missing kind9 attack view");
    owner = self->owner;
    if(owner == NULL || owner->vtable == NULL || owner->vtable->get_behavior == NULL)
        return ca_error("missing kind9 owner vt+164");
    if(owner->vtable->get_behavior(owner, &slot) < 0)
        return -1;
    if(slot == NULL)
        return ca_set_state(self, 0xD, view);
    owner = self->owner;
    if(owner->f1C != NULL)
        return ca_set_state(self, 0xD, view);
    if(mode != 0)
        owner->fF8 = 0;
    if(view->attack->func_3499D0 == NULL)
        return ca_error("missing kind9 func_3499D0");
    if(view->attack->func_3499D0(self, &word, view->attack, &dummy) < 0)
        return -1;
    if(view->attack->start_by_result) /* 348398: from here on the answer rules */
        mode = dummy;
    if(mode == 2 && ca_set_state(self, 0xD, view) < 0)
        return -1;
    owner = self->owner;
    if(owner->vtable == NULL || owner->vtable->speed == NULL)
        return ca_error("missing kind9 owner vt+114");
    if(owner->vtable->speed(owner, &speed) < 0)
        return -1;
    if(!(0.0f == speed)) {
        slot = NULL;
        owner = self->owner;
        if(owner->vtable->get_behavior == NULL)
            return ca_error("missing kind9 owner vt+164");
        if(owner->vtable->get_behavior(owner, &slot) < 0)
            return -1;
        if(slot == NULL || slot->state == NULL || view->attack->behavior_D0 == NULL)
            return ca_error("missing kind9 behavior state / vt+D0");
        if(view->attack->behavior_D0(slot->state, self->target_id, &known) < 0)
            return -1;
        if(known != 0)
            return ca_set_state(self, 4, view);
    }
    if(mode == 0)
        return ca_set_state(self, word == 1 ? 6 : 0xD, view);
    return ca_set_state(self, 6, view);
}

int ps2_func_3484E0(ps2_action_state_t *self, int32_t state,
                    const ps2_action_dispatch_view_t *view) {
    ps2_action_state_t *child = NULL;
    int32_t word = -1, res = 0;
    int ok;
    if(ca_entry(self, view) < 0)
        return -1;
    if(ps2_func_138D10(self->children, view->queue) < 0)
        return -1;
    self->f0C = (uint8_t)state;
    switch(self->f0C) {
    case 1:
    case 0xD:
    case 0xE:
        return ca_graphic(self->owner, self->attack_g6C, view);
    case 7:
        if(ca_graphic(self->owner, self->attack_g68, view) < 0)
            return -1;
        self->attack_f84 = 1;
        return 1;
    case 2:
        self->attack_f85 = 0;
        return 1;
    case 4:
    case 5:
    case 0xB:
        if(self->attack_f85 > 0)
            self->attack_f85--;
        if(self->f0C == 5) {
            child = ca_alloc(view, &ok);
            if(!ok)
                return -1;
            if(child != NULL &&
               ps2_func_34FA60(child, self->owner, self->attack_g64,
                               self->attack_x, self->attack_y, self->attack_z,
                               self->f44, view->queue) < 0)
                return -1;
        } else if(self->f0C == 0xB) {
            child = ca_alloc(view, &ok);
            if(!ok)
                return -1;
            if(child != NULL &&
               ps2_func_34FA60(child, self->owner, self->attack_g64,
                               self->attack_x, self->attack_y, self->attack_z,
                               0.0f, view->queue) < 0)
                return -1;
        } else if(self->target != NULL) {
            child = ca_alloc(view, &ok);
            if(!ok)
                return -1;
            if(child != NULL &&
               ps2_func_34FB10(child, self->owner, self->target, self->attack_g64,
                               self->f44, view->queue) < 0)
                return -1;
        } else if(self->x != -1.0f) {
            child = ca_alloc(view, &ok);
            if(!ok)
                return -1;
            if(child != NULL &&
               ps2_func_34FA60(child, self->owner, self->attack_g64,
                               self->x, self->y, self->z, self->f44, view->queue) < 0)
                return -1;
        } else if(self->attack_x != -1.0f) {
            child = ca_alloc(view, &ok);
            if(!ok)
                return -1;
            if(child != NULL &&
               ps2_func_34FA60(child, self->owner, self->attack_g64,
                               self->attack_x, self->attack_y, self->attack_z,
                               self->f44, view->queue) < 0)
                return -1;
        }
        if(child == NULL) {
            if(self->f3C == 0 &&
               ca_notify(self->owner, self->owner != NULL ? self->owner->id : 0,
                         0x1F9, 0x258, 0, 0) < 0)
                return -1;
            return ca_set_state(self, 1, view);
        }
        child->f3C = 1;
        if(ps2_func_139430(self->children, child, view->queue) < 0)
            return -1;
        child->f3D = self->f3D;
        self->f2C = 0;
        return 1;
    case 6:
        if(self->target == NULL && self->x == -1.0f) {
            if(self->f3C == 0 &&
               ca_notify(self->owner, self->owner != NULL ? self->owner->id : 0,
                         0x1FA, 0x258, 0, 0) < 0)
                return -1;
            return ca_set_state(self, 1, view);
        }
        if(self->attack_f85 > 0 && self->target != NULL)
            self->attack_f85 = 0;
        if(view->attack == NULL || view->attack->func_3499D0 == NULL)
            return ca_error("missing kind9 func_3499D0");
        if(view->attack->func_3499D0(self, &word, view->attack, &res) < 0)
            return -1;
        if(res == 1) {
            if(ps2_func_1962D0(self->owner, view->attack) < 0)
                return -1;
            return ca_set_state(self, 7, view);
        }
        if(res == 2)
            return ca_set_state(self, 0xD, view);
        return ca_graphic(self->owner,
                          self->attack_f80 == -1 ? self->attack_g68 : self->attack_g6C,
                          view);
    default:
        return 1;
    }
}
