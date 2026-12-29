#include "ps2_action_missile.h"
#include "ps2_math.h"
#include "ps2_random.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#ifdef __clang__
#pragma STDC FP_CONTRACT OFF
#endif

enum { MISSILE_ATAN_LAST = 1024 };
static const uint32_t MISSILE_PI_BITS = 0x40490FDBu;      /* gp-7FC0 */
static const uint32_t MISSILE_HALF_PI_BITS = 0x3FC90FDBu; /* gp-7F7C */
static const uint32_t MISSILE_LAND_BITS = 0x3DCCCCCDu;    /* gp-7F0C */

static int missile_error(const char *message) {
    fprintf(stderr, "ps2 action missile: %s\n", message);
    return -1;
}

static float missile_bits(uint32_t bits) {
    float value;
    memcpy(&value, &bits, sizeof value);
    return value;
}

static int missile_owner(const ps2_action_state_t *self, ps2_object_t **out) {
    ps2_object_t *obj = self->owner;
    if(obj == NULL || obj->master == NULL || obj->vtable == NULL)
        return missile_error("missing func_34EF30 owner object");
    *out = obj;
    return 1;
}

static int missile_set_state(ps2_action_state_t *self, const ps2_action_missile_view_t *view) {
    if(self->methods->set_state == NULL)
        return missile_error("func_34EF30 action vt+64 not bound");
    return self->methods->set_state(self, 1, view->queue) < 0 ? -1 : 1;
}

static int missile_338(ps2_object_t *self, ps2_object_t *target, ps2_object_t *a2,
                       const ps2_object_t *at, float factor) {
    if(self->vtable == NULL || self->vtable->attack_338 == NULL)
        return missile_error("func_34EF30 object vt+338 not bound");
    return self->vtable->attack_338(self, target, a2, at->x, at->y, at->z, factor) < 0 ? -1 : 1;
}

static int missile_32C(ps2_object_t *self, const ps2_object_t *at) {
    if(self->vtable == NULL || self->vtable->attack_32C == NULL)
        return missile_error("func_34EF30 object vt+32C not bound");
    return self->vtable->attack_32C(self, self, NULL, NULL, at->x, at->y, at->z) < 0 ? -1 : 1;
}

static int missile_lookup(const ps2_action_state_t *self, int32_t id, int *missing) {
    ps2_object_t *obj;
    if(missile_owner(self, &obj) < 0)
        return -1;
    if(obj->owner == NULL || obj->owner->registry == NULL)
        return missile_error("missing func_34EF30 owner world");
    *missing = ps2_func_332E60(obj->owner->registry, id) == NULL;
    return 1;
}

int ps2_func_2683F0(const ps2_object_t *self) {
    if(self == NULL)
        return missile_error("invalid func_2683F0 object");
    return self->state >= 3;
}

int ps2_func_1DD6D0(ps2_object_t *self, float x, float y, float z) {
    if(self == NULL)
        return missile_error("invalid func_1DD6D0 object");
    self->f70 = x;
    self->f74 = y;
    self->f78 = z;
    return 1;
}

int ps2_func_1D8800(ps2_object_t *self, const ps2_object_derived_motion_view_t *motion) {
    float x, y, z, height = 0.0f;
    const ps2_scn_map_t *map;
    if(self == NULL || self->vtable == NULL)
        return missile_error("invalid func_1D8800 object");
    x = self->x + self->f70;
    y = self->y + self->f74;
    z = self->z + self->f78;
    if(x < 0.0f)
        goto outside;
    if(self->owner == NULL || self->owner->registry == NULL ||
       (map = self->owner->registry->map) == NULL)
        return missile_error("missing func_1D8800 world map");
    if(!(x < (float)map->width) || y < 0.0f || !(y < (float)map->height))
        goto outside;
    goto move;
outside:
    if(self->vtable->state3 == NULL)
        return missile_error("func_1D8800 object vt+80 not bound");
    if(self->vtable->state3(self) < 0)
        return -1;
move:
    if(self->vtable->move == NULL)
        return missile_error("func_1D8800 object vt+44 not bound");
    if(self->vtable->move(self, motion, x, y, z, &height) < 0)
        return -1;
    return height == self->z;
}

int ps2_func_33D590(float a, float b, const float *table, float *out) {
    int swapped = 0, negative_b = 0, negative_a = 0;
    int32_t index;
    float value;
    if(out == NULL)
        return missile_error("missing func_33D590 output");
    if(b < 0.0f) {
        negative_b = 1;
        b = -b;
    }
    if(a < 0.0f) {
        negative_a = 1;
        a = -a;
    }
    if(b < a) {
        value = b;
        b = a;
        swapped = 1;
        a = value;
    }
    if(0.0f == b) {
        *out = 0.0f;
        return 1;
    }
    value = a / b;
    index = ps2_func_123350(1024.0f * value);
    if(table == NULL || index < 0 || index > MISSILE_ATAN_LAST)
        return missile_error("func_33D590 atan table index outside 4D2310");
    value = table[index];
    if(swapped)
        value = missile_bits(MISSILE_HALF_PI_BITS) - value;
    if(negative_b)
        value = missile_bits(MISSILE_PI_BITS) - value;
    if(negative_a)
        value = -value;
    *out = value;
    return 1;
}

int ps2_func_367560(const ps2_object_t *self) {
    if(self == NULL)
        return missile_error("invalid func_367560 object");
    if(self->master == NULL)
        return 0;
    if(self->pool_type == 0x50) {
        int flag = ps2_func_26AD20(self, 0x800);
        if(flag < 0)
            return -1;
        if(flag)
            return 0;
    }
    return self->master->f73;
}

int ps2_func_34E890(ps2_action_state_t *self, float *x, float *y, float *z) {
    const ps2_object_t *owner, *shooter;
    const ps2_object_master_t *master, *target;
    float spread, dx, dy;
    int accuracy;
    if(self == NULL || self->owner == NULL || self->owner->master == NULL ||
       x == NULL || y == NULL || z == NULL)
        return missile_error("missing projectile aiming state");
    owner = self->owner;
    shooter = self->secondary != NULL ? self->secondary : owner;
    master = shooter->master;
    target = self->target != NULL ? self->target->master : NULL;
    if(master == NULL || (self->target != NULL && target == NULL))
        return missile_error("missing shooter/target master");
    *x = self->x;
    *y = self->y;
    *z = self->z + (target != NULL ? target->size_z / 3.0f : 0.0f);
    accuracy = master->f106;
    if(self->secondary != NULL && master->unit_class == 0x36 && target != NULL &&
       target->size_x < 1.0f &&
       (target->unit_class == 0x1B || target->unit_class == 0x34 ||
        target->unit_class == 3))
        accuracy = 80;
    if((ps2_func_1AAB30() * 100) / 32767 <= accuracy)
        return 1;
    if(self->missile_f80 == 0)
        self->missile_f80 = 1;
    dx = *x - owner->x;
    dy = *y - owner->y;
    spread = sqrtf(dx * dx + dy * dy);
    spread *= master->genie_def != NULL ? master->genie_def->accuracy_dispersion : 0.0f;
    if((int32_t)owner->fF8 > 0 && owner->master->id == 0x210)
        spread /= (float)owner->fF8;
    *x += spread * (float)ps2_func_1AAB30() / 32767.0f - spread / 2.0f;
    *y += spread * (float)ps2_func_1AAB30() / 32767.0f - spread / 2.0f;
    return 1;
}

static int missile_listed(const ps2_missile_hit_list_t *list, const ps2_object_t *object,
                          int stop) {
    int found = 0;
    unsigned visited = 0;
    if(list == NULL)
        return 0;
    for(const ps2_missile_hit_node_t *node = list->head; node != NULL; node = node->next) {
        if(++visited > 0x100000u)
            return missile_error("func_34EF30 cyclic hit list");
        if(node->object == object) {
            found = 1;
            if(stop)
                break;
        }
    }
    return found;
}

/* Gate of 367560 against owner master+E9: 1 when the hit passes. */
static int missile_roll(const ps2_action_state_t *self, const ps2_object_t *hit) {
    ps2_object_t *obj;
    uint8_t accuracy;
    int value;
    if(missile_owner(self, &obj) < 0)
        return -1;
    accuracy = obj->master->fE9;
    if((value = ps2_func_367560(hit)) < 0)
        return -1;
    return (int32_t)(value & 0xFF) >= (int32_t)accuracy;
}

static int missile_mode0(ps2_action_state_t *self, ps2_object_t *hit,
                         const ps2_action_missile_view_t *view) {
    ps2_object_t *obj, *target = self->target;
    if(hit != target)
        return 1;
    if(missile_owner(self, &obj) < 0)
        return -1;
    if(self->secondary != NULL) {
        if(missile_338(self->secondary, target, self->secondary, obj, 1.0f) < 0)
            return -1;
    } else if(obj->missile_f107 == 0 && missile_338(obj, target, obj, obj, 1.0f) < 0) {
        return -1;
    }
    if(missile_owner(self, &obj) < 0)
        return -1;
    return obj->master->f12E == 0 ? missile_set_state(self, view) : 1;
}

static int missile_mode1(ps2_action_state_t *self, ps2_object_t *hit,
                         const ps2_action_missile_view_t *view) {
    ps2_object_t *obj;
    ps2_object_player_t *player, *hit_player;
    const ps2_object_master_t *master;
    float factor;
    int result;
    if(missile_owner(self, &obj) < 0)
        return -1;
    if(hit->owner == NULL || obj->owner == NULL)
        return missile_error("invalid func_34EF30 hit player");
    hit_player = hit->owner;
    player = obj->owner;
    if(hit_player == player)
        return 1;
    if(hit->master == NULL)
        return missile_error("invalid func_34EF30 hit master");
    if(hit->master->type == 0x3C)
        return 1;
    if(player->vtable == NULL || player->vtable->is_ally == NULL)
        return missile_error("func_34EF30 player vt+24 not bound");
    if((result = player->vtable->is_ally(player, hit_player->number)) < 0)
        return -1;
    if(result != 0)
        return 1;
    if(hit != self->target && hit->owner->number == 0)
        return 1;
    if(hit != self->target) {
        if((result = missile_roll(self, hit)) <= 0)
            return result;
    }
    factor = self->target == hit ? 1.0f : 0.5f;
    if(self->secondary != NULL) {
        if(missile_owner(self, &obj) < 0 ||
           missile_338(self->secondary, hit, self->secondary, obj, factor) < 0)
            return -1;
    } else {
        if(missile_owner(self, &obj) < 0)
            return -1;
        if(obj->missile_f107 == 0 && missile_338(obj, hit, obj, obj, factor) < 0)
            return -1;
    }
    if(missile_owner(self, &obj) < 0)
        return -1;
    master = obj->master;
    if(master->f12E == 0)
        return missile_set_state(self, view);
    if(master->dying_graphic != NULL) {
        if(view->emit_effect == NULL)
            return missile_error("func_34EF30 260AB0 not bound");
        if(view->emit_effect(view->effects, master->dying_graphic, obj->heading, 0, -1,
                             obj->x, obj->y, obj->z, view->emission) == NULL)
            return -1;
    }
    if(hit != self->target)
        return 1;
    if((result = missile_roll(self, hit)) < 0)
        return -1;
    return result ? 1 : missile_set_state(self, view);
}

static int missile_mode2(ps2_action_state_t *self, ps2_object_t *hit,
                         const ps2_action_missile_view_t *view) {
    ps2_object_t *obj, *attacker = self->secondary;
    if(attacker != NULL) {
        if(hit == attacker)
            return 1;
        if(missile_owner(self, &obj) < 0)
            return -1;
    } else {
        if(missile_owner(self, &obj) < 0)
            return -1;
        if(obj->missile_f107 != 0)
            return 1;
        attacker = obj;
    }
    if(hit->owner == NULL || obj->owner == NULL)
        return missile_error("invalid func_34EF30 hit player");
    if(hit->owner != obj->owner && hit->owner->number != 0) {
        if(missile_338(attacker, hit, attacker, obj, 1.0f) < 0)
            return -1;
    } else if(missile_32C(attacker, obj) < 0) {
        return -1;
    }
    if(missile_owner(self, &obj) < 0)
        return -1;
    return obj->master->f12E == 0 ? missile_set_state(self, view) : 1;
}

static int missile_hits(ps2_action_state_t *self, ps2_missile_hit_list_t *hits,
                        const ps2_action_missile_view_t *view) {
    unsigned visited = 0;
    for(ps2_missile_hit_node_t *node = hits->head; node != NULL && self->f0C != 1;
        node = node->next) {
        int found, result = 1;
        if(++visited > 0x100000u)
            return missile_error("func_34EF30 cyclic hit list");
        if(node->object == NULL)
            return missile_error("func_34EF30 empty hit node");
        if((found = missile_listed(self->missile_hits, node->object, 1)) < 0)
            return -1;
        if(found)
            continue;
        switch(self->missile_f80) {
        case 0: result = missile_mode0(self, node->object, view); break;
        case 1: result = missile_mode1(self, node->object, view); break;
        case 2: result = missile_mode2(self, node->object, view); break;
        default: break;
        }
        if(result < 0)
            return -1;
    }
    if(self->missile_hits != NULL) {
        if(view->release_hits == NULL)
            return missile_error("func_34EF30 1ECFD0 not bound");
        if(view->release_hits(view, self->missile_hits, 1) < 0)
            return -1;
    }
    self->missile_hits = hits;
    return 1;
}

static int missile_landed_target(ps2_action_state_t *self, const ps2_action_missile_view_t *view) {
    ps2_object_t *obj, *target = self->target;
    const ps2_object_master_t *master;
    float dx, dy;
    int found;
    if((found = missile_listed(self->missile_hits, target, 0)) != 0)
        return found < 0 ? -1 : 1;
    if(missile_owner(self, &obj) < 0)
        return -1;
    master = obj->master;
    if(master->f12D != 0 && master->f12D != 2) {
        if(master->f12D != 1)
            return 1;
        if(target->owner == NULL)
            return missile_error("invalid func_34EF30 target player");
        if(obj->owner == target->owner)
            return 1;
    }
    if(target->master == NULL)
        return missile_error("invalid func_34EF30 target master");
    dx = obj->x - target->x;
    if(dx < 0.0f)
        dx = -dx;
    dy = obj->y - target->y;
    if(dy < 0.0f)
        dy = -dy;
    if(!(dx < master->size_x + target->master->size_x))
        return 1;
    if(!(dy < master->size_y + target->master->size_y))
        return 1;
    if(self->secondary != NULL) {
        if(missile_338(self->secondary, target, self->secondary, obj, 1.0f) < 0)
            return -1;
    } else if(obj->missile_f107 == 0 && missile_338(obj, target, obj, obj, 1.0f) < 0) {
        return -1;
    }
    return missile_set_state(self, view);
}

static int missile_landed(ps2_action_state_t *self, const ps2_action_missile_view_t *view) {
    ps2_object_t *obj;
    if(self->secondary != NULL) {
        if(missile_owner(self, &obj) < 0 || missile_32C(self->secondary, obj) < 0)
            return -1;
    } else {
        if(missile_owner(self, &obj) < 0)
            return -1;
        if(obj->missile_f107 == 0 && missile_32C(obj, obj) < 0)
            return -1;
    }
    if(missile_set_state(self, view) < 0 || missile_owner(self, &obj) < 0)
        return -1;
    if(obj->vtable->state7 == NULL)
        return missile_error("func_34EF30 object vt+7C not bound");
    return obj->vtable->state7(obj) < 0 ? -1 : 1;
}

static int missile_orient(ps2_action_state_t *self, float step, float dz,
                          const ps2_action_missile_view_t *view) {
    ps2_object_t *obj;
    const ps2_graphic_t *graphic;
    float angle, value;
    if(missile_owner(self, &obj) < 0)
        return -1;
    if((graphic = obj->graphic) == NULL)
        return missile_error("missing func_34EF30 owner graphic");
    if(graphic->frames < 2 || (graphic->flags & 1) == 1)
        return 1;
    if(ps2_func_33D590(step, dz / 2.0f, view->atan_table, &angle) < 0 ||
       missile_owner(self, &obj) < 0)
        return -1;
    graphic = obj->graphic;
    value = (float)graphic->frames;
    value = angle * value;
    return ps2_func_182E00(obj->sprites, view->sprite_nodes, graphic,
                           ps2_func_123350(value / missile_bits(MISSILE_PI_BITS))) < 0 ? -1 : 1;
}

int ps2_func_34EF30(ps2_action_state_t *self, const ps2_action_missile_view_t *view) {
    ps2_object_t *obj;
    ps2_missile_hit_list_t *hits = NULL;
    float x, y, z, dt, step, dx, dy, dz, distance;
    int missing, landed;
    if(self == NULL || self->methods == NULL || view == NULL)
        return missile_error("invalid func_34EF30 action/view");
    if(missile_owner(self, &obj) < 0)
        return -1;
    x = obj->x;
    y = obj->y;
    z = obj->z;
    dt = view->world_fAC;
    step = dt * obj->master->speed;
    if(self->target_id != -1) {
        if(missile_lookup(self, self->target_id, &missing) < 0)
            return -1;
        if(missing) {
            if(self->methods->set_target == NULL)
                return missile_error("func_34EF30 action vt+5C not bound");
            if(self->methods->set_target(self, NULL) < 0)
                return -1;
        }
    }
    if(self->secondary_id != -1) {
        if(missile_lookup(self, self->secondary_id, &missing) < 0)
            return -1;
        if(missing) {
            if(self->methods->set_secondary == NULL)
                return missile_error("func_34EF30 action vt+60 not bound");
            if(self->methods->set_secondary(self, NULL) < 0)
                return -1;
        }
    }
    if(self->target != NULL) {
        if((missing = ps2_func_2683F0(self->target)) < 0)
            return -1;
        if(missing) {
            if(self->methods->set_target == NULL)
                return missile_error("func_34EF30 action vt+5C not bound");
            if(self->methods->set_target(self, NULL) < 0)
                return -1;
        }
    }
    if(self->secondary != NULL) {
        if((missing = ps2_func_2683F0(self->secondary)) < 0)
            return -1;
        if(missing) {
            if(self->methods->set_secondary == NULL)
                return missile_error("func_34EF30 action vt+60 not bound");
            if(self->methods->set_secondary(self, NULL) < 0)
                return -1;
        }
    }
    if(self->f0C == 1)
        return 1;
    if(self->f0C != 4)
        return 0;

    memcpy(&distance, &self->f2C, sizeof distance);
    distance = distance + step;
    memcpy(&self->f2C, &distance, sizeof distance);
    self->missile_f78 = self->missile_f78 - step;
    dz = self->missile_f6C * step;
    dx = self->missile_f64 * step;
    dy = self->missile_f68 * step;
    if(missile_owner(self, &obj) < 0)
        return -1;
    if(!(distance < obj->missile_f100) && self->missile_f78 < -2.0f &&
       missile_set_state(self, view) < 0)
        return -1;
    if(missile_owner(self, &obj) < 0)
        return -1;
    if(!(0.0f == obj->master->f130)) {
        float drop = self->missile_f74 * dt, rise = self->missile_f70, half;
        half = drop / 2.0f;
        half = rise + half;
        half = dt * half;
        rise = rise + drop;
        dz = dz + half;
        self->missile_f70 = rise;
    }
    if(missile_owner(self, &obj) < 0 || ps2_func_1DD6D0(obj, dx, dy, dz) < 0 ||
       missile_orient(self, step, dz, view) < 0 || missile_owner(self, &obj) < 0)
        return -1;
    obj->missile_f106 = self->missile_f78 <= missile_bits(MISSILE_LAND_BITS) ? 0 : 1;
    if((landed = ps2_func_1D8800(self->owner, view->motion)) < 0)
        return -1;
    landed &= 0xFF;
    if(view->collect_hits == NULL || view->release_hits == NULL)
        return missile_error("func_34EF30 1D8900/1ECFD0 not bound");
    if(view->collect_hits(view, self->owner, x, y, z, &hits) < 0)
        return -1;
    if(hits != NULL && missile_hits(self, hits, view) < 0) {
        (void)view->release_hits(view, hits, 1);
        return -1;
    }
    if(landed && self->f0C != 1 && self->target != NULL &&
       missile_landed_target(self, view) < 0)
        return -1;
    if(landed && self->f0C != 1 && missile_landed(self, view) < 0)
        return -1;
    return 0;
}
