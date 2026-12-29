#include "ps2_action_core_b.h"
#include "ps2_action_k67.h"
#include "ps2_action_k6A.h"

#include <stdio.h>
#include <string.h>

#include "ps2_math.h"
#include "ps2_path.h"

static const float CORE_B_C_F44 = 0.3f; /* gp-7ED8 */

static int cb_error(const char *message) {
    fprintf(stderr, "ps2 action core_b: %s\n", message);
    return -1;
}

static uint32_t cb_bits(float value) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

/* Wrapping 32-bit arithmetic of the original registers. */
static int32_t cb_add(int32_t a, int32_t b) { return (int32_t)((uint32_t)a + (uint32_t)b); }
static int32_t cb_sub(int32_t a, int32_t b) { return (int32_t)((uint32_t)a - (uint32_t)b); }
static int32_t cb_abs(int32_t v) { return v < 0 ? (int32_t)(0u - (uint32_t)v) : v; } /* 114308 */

static const ps2_action_core_b_view_t *cb_view(const ps2_action_dispatch_view_t *view) {
    if(view == NULL || view->core_b == NULL) {
        cb_error("missing core_b view");
        return NULL;
    }
    return view->core_b;
}

/* Action vt+64 (self, state). */
static int cb_set_state(ps2_action_state_t *self, int32_t state,
                        const ps2_action_dispatch_view_t *view) {
    if(self->methods == NULL || self->methods->set_state == NULL)
        return cb_error("missing original action vt+64");
    return self->methods->set_state(self, state, view->queue) < 0 ? -1 : 1;
}

/* Owner vt+4C (graphic). */
static int cb_graphic(ps2_object_t *owner, const struct ps2_graphic *graphic,
                      const ps2_action_dispatch_view_t *view) {
    if(owner == NULL || owner->vtable == NULL || owner->vtable->set_graphic == NULL)
        return cb_error("missing original owner vt+4C");
    return owner->vtable->set_graphic(owner, view->queue != NULL ? view->queue->graphics : NULL,
                                      graphic) < 0 ? -1 : 1;
}

static int cb_standing(ps2_object_t *owner, const ps2_action_dispatch_view_t *view) {
    if(owner == NULL || owner->master == NULL)
        return cb_error("missing owner master standing graphic");
    return cb_graphic(owner, owner->master->standing_graphic, view);
}

static int cb_notify(ps2_object_t *owner, int32_t event, int32_t value) {
    if(owner == NULL || owner->vtable == NULL || owner->vtable->notify_event == NULL)
        return cb_error("missing original owner vt+168");
    return owner->vtable->notify_event(owner, owner->id, owner->id, event, value, 0, 0) < 0 ? -1 : 1;
}

static int cb_behavior(ps2_object_t *owner, ps2_behavior_slot_t **slot) {
    *slot = NULL;
    if(owner == NULL || owner->vtable == NULL || owner->vtable->get_behavior == NULL)
        return cb_error("missing original owner vt+164");
    return owner->vtable->get_behavior(owner, slot) < 0 ? -1 : 1;
}

static ps2_object_player_t *cb_player(const ps2_action_state_t *self) {
    if(self->owner == NULL || self->owner->owner == NULL) {
        cb_error("missing owner player");
        return NULL;
    }
    return self->owner->owner;
}

static int cb_task(const ps2_action_state_t *self) {
    return self->command == NULL ? cb_error("missing action command") : 1;
}

/* Shared 352360/352460 prologue: release the 347BD0 worker count. */
static int cb_release(ps2_action_state_t *self, const ps2_action_dispatch_view_t *view) {
    const ps2_action_core_b_view_t *cbv;
    ps2_object_t *resolved;
    if(self->f54 == 0)
        return 1;
    if((cbv = cb_view(view)) == NULL || ps2_func_347BD0(self, cbv->game_world, &resolved) < 0)
        return -1;
    if(resolved != NULL)
        resolved->f119--;
    self->f54 = 0;
    return 1;
}

/* Pooled child action (366C30) result handling shared by the kind bodies:
 * NULL selects `failed`, else 139430 and 13C460(1) in the given order. */
static int cb_child(ps2_action_state_t *self, ps2_action_state_t *child, int32_t failed,
                    int flag_first, const ps2_action_dispatch_view_t *view) {
    if(child == NULL)
        return cb_set_state(self, failed, view);
    if(flag_first)
        child->f3C = 1;
    if(ps2_func_139430(self->children, child, view->queue) < 0)
        return -1;
    if(!flag_first)
        child->f3C = 1;
    return 1;
}

static ps2_action_state_t *cb_alloc(const ps2_action_dispatch_view_t *view) {
    if(view->queue == NULL || view->queue->actions == NULL) {
        cb_error("missing original action pool");
        return NULL;
    }
    return ps2_func_366C30(view->queue->actions);
}

static int cb_entry(ps2_action_state_t *self, const ps2_action_dispatch_view_t *view) {
    if(self == NULL || view == NULL)
        return cb_error("missing action or dispatch view");
    return 1;
}

int ps2_func_350650(ps2_action_state_t *self, int32_t mode,
                    const ps2_action_dispatch_view_t *view) {
    if(cb_entry(self, view) < 0)
        return -1;
    if(mode == 0)
        return cb_set_state(self, 2, view);
    if(self->x < 0.0f || self->y < 0.0f)
        return cb_set_state(self, 2, view);
    return cb_set_state(self, 0xB, view);
}

int ps2_func_3506E0(ps2_action_state_t *self, int32_t state,
                    const ps2_action_dispatch_view_t *view) {
    const ps2_action_core_b_view_t *cbv;
    ps2_action_state_t *child;
    ps2_object_t *owner;
    void *grid;
    float x, y;
    if(cb_entry(self, view) < 0 || ps2_func_138D10(self->children, view->queue) < 0)
        return -1;
    self->f0C = (uint8_t)state;
    if(self->f0C == 2)
        return cb_standing(self->owner, view);
    if(self->f0C != 4 && self->f0C != 0xB)
        return 1;
    if((cbv = cb_view(view)) == NULL)
        return -1;
    owner = self->owner;
    if(owner == NULL)
        return cb_error("missing kindC owner");
    if(cbv->func_1D7BB0 == NULL)
        return cb_error("missing original 1D7BB0 path cache");
    if(cbv->func_1D7BB0(owner->master, &grid) < 0)
        return -1;
    x = self->x;
    y = self->y;
    if(grid != NULL) {
        int found;
        if(cbv->func_1D2C70 == NULL)
            return cb_error("missing original 1D2C70 reachable point");
        if((found = cbv->func_1D2C70(grid, self->owner->x, self->owner->y, self->x, self->y,
                                     &x, &y)) < 0)
            return -1;
        if(found != 0) {
            self->x = x;
            self->y = y;
        }
    }
    child = cb_alloc(view);
    if(child != NULL) {
        const struct ps2_graphic *graphic;
        owner = self->owner;
        if(self->command != NULL) {
            graphic = self->command->graphics[0];
        } else {
            if(owner == NULL || owner->master == NULL)
                return cb_error("missing kindC owner master");
            graphic = owner->master->standing_graphic;
        }
        if(ps2_func_34FA60(child, owner, graphic, self->x, self->y, self->z, CORE_B_C_F44,
                           view->queue) < 0)
            return -1;
    }
    if(child == NULL)
        return cb_set_state(self, 2, view);
    if(ps2_func_139430(self->children, child, view->queue) < 0)
        return -1;
    child->f3C = 1;
    return 1;
}

int ps2_func_34E230(ps2_action_state_t *self, int32_t mode,
                    const ps2_action_dispatch_view_t *view) {
    ps2_behavior_slot_t *slot;
    ps2_object_t *target;
    if(cb_entry(self, view) < 0)
        return -1;
    if(mode != 0) {
        if(cb_behavior(self->owner, &slot) < 0)
            return -1;
        if(slot != NULL && (target = self->target) != NULL) {
            const ps2_action_core_b_view_t *cbv;
            ps2_object_player_t *player;
            if(cb_behavior(self->owner, &slot) < 0)
                return -1;
            if(slot == NULL || slot->state == NULL)
                return cb_error("missing kindD behavior state");
            if((player = cb_player(self)) == NULL || (cbv = cb_view(view)) == NULL)
                return -1;
            if(cbv->behavior_1C == NULL)
                return cb_error("missing original behavior vt+1C");
            if(cbv->behavior_1C(slot->state, (int16_t)player->number, 0x2BD, target->id, 0, 0,
                                0x64, target->x, target->y, target->z, 2.0f) < 0)
                return -1;
        }
    }
    return cb_set_state(self, 1, view);
}

int ps2_func_34E400(ps2_action_state_t *self, int32_t mode,
                    const ps2_action_dispatch_view_t *view) {
    ps2_object_t *owner;
    int16_t id;
    (void)mode;
    if(cb_entry(self, view) < 0 || cb_set_state(self, 6, view) < 0 || cb_task(self) < 0)
        return -1;
    id = self->command->data.f14;
    if(id < 0)
        return 1;
    owner = self->owner;
    if(owner == NULL)
        return cb_error("missing kind15 owner");
    if(owner->carried_resource == id)
        return 1;
    if(owner->vtable == NULL || owner->vtable->set_resource == NULL)
        return cb_error("missing original owner vt+90");
    return owner->vtable->set_resource(owner, id, 0.0f) < 0 ? -1 : 1;
}

int ps2_func_34E470(ps2_action_state_t *self, int32_t state,
                    const ps2_action_dispatch_view_t *view) {
    ps2_object_player_t *player;
    size_t index;
    if(cb_entry(self, view) < 0)
        return -1;
    self->f0C = (uint8_t)state;
    if(self->f0C != 6)
        return 1;
    if(cb_task(self) < 0 || (player = cb_player(self)) == NULL)
        return -1;
    index = self->command->data.f14 == 0x10 ? 0x24 : 0x58;
    if(player->resources == NULL || index >= player->resource_count)
        return cb_error("invalid kind15 player resource");
    self->f2C = cb_bits(player->resources[index]);
    self->f64 = self->f2C;
    return 1;
}

int ps2_func_3523F0(ps2_action_state_t *self, int32_t mode,
                    const ps2_action_dispatch_view_t *view) {
    if(cb_entry(self, view) < 0)
        return -1;
    if(mode == 0)
        return cb_set_state(self, 3, view);
    return cb_set_state(self, self->target != NULL ? 4 : 3, view);
}

int ps2_func_352360(ps2_action_state_t *self, const ps2_action_dispatch_view_t *view) {
    if(cb_entry(self, view) < 0 || cb_release(self, view) < 0)
        return -1;
    return ps2_func_13B820(self, view->queue);
}

static int k65_game_event(ps2_action_state_t *self, const ps2_action_core_b_view_t *cbv) {
    ps2_object_player_t *player = cb_player(self);
    if(player == NULL)
        return -1;
    if(self->target == NULL || self->target->master == NULL)
        return cb_error("missing kind65 target master");
    if(cbv->game_vt44 == NULL)
        return cb_error("missing original game vt+44");
    return cbv->game_vt44(cbv->game, 0x88, player->number, self->target->master->id,
                          self->owner->id, 0) < 0 ? -1 : 1;
}

/* 352460 state 7 tail: tile adjacency, graphic, sound and worker count. */
static int k65_adjacent(ps2_action_state_t *self, const ps2_action_dispatch_view_t *view,
                        const ps2_action_core_b_view_t *cbv) {
    ps2_object_t *owner = self->owner, *target = self->target;
    const ps2_object_master_t *tm;
    ps2_object_player_t *player;
    int32_t ox, oy, tx, ty, dx, dy, a, b, c, d;
    float tsx, tsy;
    ox = ps2_func_123350(owner->x);
    oy = ps2_func_123350(owner->y);
    tx = ps2_func_123350(target->x);
    ty = ps2_func_123350(target->y);
    if((tm = target->master) == NULL)
        return cb_error("missing kind65 target master");
    tsy = tm->size_y;
    tsx = tm->size_x;
    if((float)ps2_func_123350(tsx) == tsx && (float)ps2_func_123350(tsy) == tsy) {
        if(oy < ty) {
            if(tx < ox)
                ty = cb_sub(ty, 1);
        } else if(ty < oy && ox < tx) {
            ty = cb_sub(ty, 1);
        }
    }
    dx = cb_sub(ox, tx);
    dy = cb_sub(oy, ty);
    if(cb_abs(dx) == cb_abs(dy)) {
        int32_t id, count;
        a = ox;
        b = oy;
        c = ox;
        d = oy;
        if(dx > 0 && dy > 0) {
            b = cb_sub(oy, 1);
            c = cb_sub(ox, 1);
        } else if(dx < 0 && dy < 0) {
            a = cb_add(ox, 1);
            d = cb_add(oy, 1);
        } else if(dx >= 0 || dy <= 0) {
            a = cb_sub(ox, 1);
            d = cb_add(oy, 1);
        } else {
            b = cb_sub(oy, 1);
            c = cb_add(ox, 1);
        }
        if((player = cb_player(self)) == NULL)
            return -1;
        if(ps2_func_332C90(player->registry, player->number, 0x1B, a, b, &count, 1, &id) < 0)
            return -1;
        if(id != -1) {
            if((player = cb_player(self)) == NULL)
                return -1;
            if(ps2_func_332C90(player->registry, player->number, 0x1B, c, d, &count, 1,
                               &id) < 0)
                return -1;
            if(id != -1)
                return cb_set_state(self, 2, view);
        }
    }
    if(self->target == NULL || self->target->master == NULL || cb_task(self) < 0)
        return cb_error("missing kind65 target/command graphic");
    if(cb_graphic(self->owner, self->command->graphics[self->target->master->id == 0x32 ? 2 : 1],
                  view) < 0)
        return -1;
    if(self->command->sounds[0] != NULL) {
        if(cbv->func_25F6E0 == NULL)
            return cb_error("missing original 25F6E0 sound");
        if(cbv->func_25F6E0(self->command->sounds[0], 0, 0, -1, -1) < 0)
            return -1;
    }
    if(self->f54 == 0) {
        ps2_object_t *resolved;
        if(ps2_func_347BD0(self, cbv->game_world, &resolved) < 0)
            return -1;
        if(resolved != NULL) {
            resolved->f119++;
            self->f54 = 1;
        }
    }
    return 1;
}

static int k65_attack(ps2_action_state_t *self, const ps2_action_dispatch_view_t *view,
                      const ps2_action_core_b_view_t *cbv) {
    ps2_object_t *target = self->target, *owner = self->owner;
    int result;
    if(target == NULL)
        return cb_set_state(self, 3, view);
    if((result = ps2_func_26AD20(target, 0x800)) < 0)
        return -1;
    if(result != 0) {
        if(target->master == NULL)
            return cb_error("missing kind65 target master");
        if(cbv->master_vt3C == NULL)
            return cb_error("missing original master+A0 vt+3C");
        if((result = cbv->master_vt3C(target->master, target->owner, target,
                                      target->x, target->y)) < 0)
            return -1;
        if((result & 0xFF) != 0) {
            if(k65_game_event(self, cbv) < 0)
                return -1;
            return cb_set_state(self, 2, view);
        }
        target = self->target;
        if(cbv->func_2D68F0 == NULL)
            return cb_error("missing original 2D68F0");
        if((result = cbv->func_2D68F0(target->master, target->owner, target, 0,
                                      target->x, target->y)) < 0)
            return -1;
        if((result & 0xFF) != 0) {
            float dx, dy;
            target = self->target;
            owner = self->owner;
            dx = owner->x - target->x;
            dy = owner->y - target->y;
            if(dx <= 0.0f)
                dx = -dx;
            if(dy <= 0.0f)
                dy = -dy;
            if(dx < target->master->size_x && dy < target->master->size_y)
                return cb_set_state(self, 0xDF, view);
            return cb_set_state(self, 0xDE, view);
        }
    }
    if(self->owner == NULL || self->target == NULL)
        return cb_error("missing kind65 owner/target");
    return k65_adjacent(self, view, cbv);
}

int ps2_func_352460(ps2_action_state_t *self, int32_t state,
                    const ps2_action_dispatch_view_t *view) {
    const ps2_action_core_b_view_t *cbv;
    ps2_action_state_t *child;
    ps2_object_t *owner, *target;
    ps2_object_player_t *player;
    if(cb_entry(self, view) < 0 || cb_release(self, view) < 0 ||
       ps2_func_138D10(self->children, view->queue) < 0)
        return -1;
    self->f0C = (uint8_t)state;
    switch(self->f0C) {
    case 1:
    case 0xD:
        if(cb_standing(self->owner, view) < 0)
            return -1;
        if((target = self->target) == NULL)
            return 1;
        if((player = cb_player(self)) == NULL)
            return -1;
        if(player->vtable == NULL || player->vtable->notify_location == NULL)
            return cb_error("missing original player vt+158");
        return player->vtable->notify_location(player, 6, -1, 0, target->f178, self->owner->id,
                                               target->x, target->y) < 0 ? -1 : 1;
    case 0xDE:
        self->f2C = cb_bits(1.0f);
        return 1;
    case 3:
        if(cb_notify(self->owner, 0x202, 0x25A) < 0)
            return -1;
        return cb_standing(self->owner, view);
    case 2:
        if(cb_standing(self->owner, view) < 0)
            return -1;
        if(self->methods == NULL || self->methods->set_target == NULL ||
           self->methods->set_secondary == NULL)
            return cb_error("missing original action vt+5C/60");
        if(self->methods->set_target(self, NULL) < 0 ||
           self->methods->set_secondary(self, NULL) < 0)
            return -1;
        self->x = -1.0f;
        self->y = -1.0f;
        self->z = -1.0f;
        return 1;
    case 0xB:
        child = cb_alloc(view);
        if(child != NULL) {
            if(cb_task(self) < 0)
                return -1;
            if(ps2_func_34FA60(child, self->owner, self->command->graphics[0], self->x, self->y,
                               self->z, 0.0f, view->queue) < 0)
                return -1;
        }
        return cb_child(self, child, 0xD, 1, view);
    case 4:
        if((target = self->target) != NULL) {
            self->x = target->x;
            self->y = self->target->y;
            self->z = self->target->z;
        }
        child = cb_alloc(view);
        if(child != NULL) {
            if(cb_task(self) < 0)
                return -1;
            if(ps2_func_34FB10(child, self->owner, self->target, self->command->graphics[0],
                               self->command->data.f24, view->queue) < 0)
                return -1;
        }
        return cb_child(self, child, 0xD, 0, view);
    case 0xDF: {
        int32_t x0, y0, x1, y1, bx = 0, by = 0;
        float ex, ey, tx, ty;
        int found;
        target = self->target;
        owner = self->owner;
        if(target == NULL || owner == NULL || target->master == NULL || owner->master == NULL)
            return cb_error("missing kind65 owner/target master");
        if((cbv = cb_view(view)) == NULL)
            return -1;
        tx = target->x;
        ty = target->y;
        ex = owner->master->size_x + target->master->size_x;
        ey = owner->master->size_y + target->master->size_y;
        x0 = ps2_func_123350(tx - ex);
        y0 = ps2_func_123350(ty - ey);
        x1 = ps2_func_123350(tx + ex);
        y1 = ps2_func_123350(ty + ey);
        if(cbv->func_1E3900 == NULL)
            return cb_error("missing original 1E3900");
        if((found = cbv->func_1E3900(owner, x0, y0, x1, y1, &bx, &by)) < 0)
            return -1;
        if(found == 0) {
            if(k65_game_event(self, cbv) < 0)
                return -1;
            return cb_set_state(self, 2, view);
        }
        child = cb_alloc(view);
        if(child != NULL) {
            if(cb_task(self) < 0)
                return -1;
            if(ps2_func_34FA60(child, self->owner, self->command->graphics[0],
                               0.5f + (float)bx, 0.5f + (float)by, self->owner->z, 0.0f,
                               view->queue) < 0)
                return -1;
        }
        return cb_child(self, child, 0xD, 0, view);
    }
    case 6:
        if((target = self->target) == NULL)
            return cb_set_state(self, 3, view);
        owner = self->owner;
        if(owner == NULL || owner->master == NULL || target->master == NULL)
            return cb_error("missing kind65 owner/target master");
        if(owner->master->id == 0xD && target->master->id != 0xC7) {
            if(self->methods == NULL || self->methods->set_target == NULL)
                return cb_error("missing original action vt+5C");
            if(self->methods->set_target(self, NULL) < 0)
                return -1;
        }
        if(cb_task(self) < 0)
            return -1;
        return cb_graphic(self->owner, self->command->graphics[0], view);
    case 7:
        if((cbv = cb_view(view)) == NULL)
            return -1;
        return k65_attack(self, view, cbv);
    default:
        return 1;
    }
}

static const ps2_action_make_view_t *k66_make(const ps2_action_dispatch_view_t *view) {
    if(view->make == NULL || view->make->func_207AB0 == NULL || view->make->func_2E6C60 == NULL) {
        cb_error("missing original 207AB0/2E6C60 player services");
        return NULL;
    }
    return view->make;
}

static int k66_storage(ps2_object_player_t *player, int16_t id, int32_t amount, int negate,
                       const ps2_action_make_view_t *make) {
    float storage;
    if(make->func_207AB0(player, id, amount) < 0 || make->func_2E6C60(player, id, &storage) < 0)
        return -1;
    if(player->vtable == NULL || player->vtable->add_resource == NULL)
        return cb_error("missing original player vt+7C");
    return player->vtable->add_resource(player, 0x51, negate ? -storage : storage, 0) < 0 ? -1 : 1;
}

int ps2_func_35D8A0(ps2_action_state_t *self, const ps2_action_dispatch_view_t *view) {
    const ps2_action_core_b_view_t *cbv;
    ps2_behavior_slot_t *slot;
    if(cb_entry(self, view) < 0)
        return -1;
    if(self->f0C == 6 || self->f0C == 0xA) {
        if((cbv = cb_view(view)) == NULL)
            return -1;
        if(cbv->game_world == NULL)
            return cb_error("missing game+404 world");
        if(cbv->game_world->mode == 0) {
            const ps2_action_make_view_t *make;
            ps2_object_player_t *player;
            if((player = cb_player(self)) == NULL || (make = k66_make(view)) == NULL ||
               k66_storage(player, self->make_f60, -1, 1, make) < 0)
                return -1;
            if(self->f3C == 0) {
                if(make->func_2E04D0 == NULL)
                    return cb_error("missing original 2E04D0 refund");
                if(make->func_2E04D0(cb_player(self), self->make_f60) < 0)
                    return -1;
            }
        }
    }
    if(cb_behavior(self->owner, &slot) < 0)
        return -1;
    if(slot != NULL && cb_notify(self->owner, 0x1FA, 0x26B) < 0)
        return -1;
    return ps2_func_13B820(self, view->queue);
}

static int k66_refuse(ps2_action_state_t *self, int32_t id, const ps2_action_core_b_view_t *cbv) {
    ps2_object_player_t *player = cb_player(self);
    if(player == NULL)
        return -1;
    if(cbv->player_vt164 == NULL)
        return cb_error("missing original player vt+164");
    return cbv->player_vt164(player, 0, id, self->owner->id, self->make_f48) < 0 ? -1 : 1;
}

int ps2_func_35DA00(ps2_action_state_t *self, int32_t mode,
                    const ps2_action_dispatch_view_t *view) {
    const ps2_action_core_b_view_t *cbv;
    ps2_object_player_t *player;
    int32_t id;
    if(cb_entry(self, view) < 0)
        return -1;
    if(mode == 0)
        return 1;
    if((cbv = cb_view(view)) == NULL)
        return -1;
    id = self->make_f60;
    if(id < 0)
        return k66_refuse(self, id, cbv);
    if((player = cb_player(self)) == NULL)
        return -1;
    if(player->master == NULL || (size_t)id >= player->master_count)
        return cb_error("invalid kind66 player master id");
    if(player->master[id] == NULL)
        return k66_refuse(self, id, cbv);
    if(self->f3C != 1) {
        int result;
        if(cbv->func_2E03F0 == NULL)
            return cb_error("missing original 2E03F0");
        if((result = cbv->func_2E03F0(player, id, 1, 1.0f)) < 0)
            return -1;
        if(result == 0) {
            if(k66_refuse(self, self->make_f60, cbv) < 0 ||
               cb_notify(self->owner, 0x1F9, 0x26B) < 0)
                return -1;
            return cb_set_state(self, 1, view);
        }
    }
    {
        const ps2_action_make_view_t *make = k66_make(view);
        if(make == NULL || k66_storage(cb_player(self), self->make_f60, 1, 0, make) < 0)
            return -1;
    }
    return cb_set_state(self, 6, view);
}

int ps2_func_35DB90(ps2_action_state_t *self, int32_t state,
                    const ps2_action_dispatch_view_t *view) {
    const ps2_object_master_t *master;
    ps2_object_player_t *player;
    ps2_object_t *owner;
    if(cb_entry(self, view) < 0)
        return -1;
    self->f0C = (uint8_t)state;
    if(self->f0C == 0xA) {
        self->f2C = cb_bits(5.0f);
        return 1;
    }
    if(self->f0C != 6)
        return 1;
    if((player = cb_player(self)) == NULL)
        return -1;
    if(player->master == NULL || self->make_f60 < 0 ||
       (size_t)self->make_f60 >= player->master_count)
        return cb_error("invalid kind66 player master id");
    master = player->master[self->make_f60];
    owner = self->owner;
    if(master != NULL && owner->state == 2) {
        if(owner->master == NULL)
            return cb_error("missing kind66 owner master");
        if(owner->master->id == master->train_location)
            return 1;
    }
    return cb_set_state(self, 1, view);
}

/* ---- monks (68 convert, 69 heal) and repair (6A) ------------------------- */

static int cb_sound(const ps2_action_state_t *self, const ps2_action_dispatch_view_t *view) {
    const ps2_action_core_b_view_t *cbv = cb_view(view);
    if(cbv == NULL)
        return -1;
    if(self->command->sounds[0] == NULL)
        return 1;
    if(cbv->func_25F6E0 == NULL)
        return cb_error("missing original 25F6E0 sound");
    return cbv->func_25F6E0(self->command->sounds[0], 0, 0, -1, -1) < 0 ? -1 : 1;
}

static int cb_copy_target(ps2_action_state_t *self) {
    const ps2_object_t *target = self->target;
    if(target == NULL)
        return cb_error("missing action target");
    self->x = target->x;
    self->y = target->y;
    self->z = target->z;
    return 1;
}

/* Walk to the target, within range; NULL target walks to x/y/z. */
static int cb_walk(ps2_action_state_t *self, ps2_object_t *target, float range, int32_t failed,
                   const ps2_action_dispatch_view_t *view, ps2_action_state_t **walk) {
    ps2_action_state_t *child = cb_alloc(view);
    int r;
    if(walk != NULL)
        *walk = child;
    if(child != NULL) {
        if(cb_task(self) < 0)
            return -1;
        r = target != NULL
            ? ps2_func_34FB10(child, self->owner, target, self->command->graphics[0], range,
                              view->queue)
            : ps2_func_34FA60(child, self->owner, self->command->graphics[0], self->x, self->y,
                              self->z, range, view->queue);
        if(r < 0)
            return -1;
    }
    return cb_child(self, child, failed, 0, view);
}

static int cb_resource(const ps2_object_player_t *player, size_t index, float *value) {
    if(player == NULL || player->resources == NULL || index >= player->resource_count)
        return cb_error("missing player resource");
    *value = player->resources[index];
    return 1;
}

static int cb_game(const ps2_action_state_t *self, int32_t message, int32_t a4,
                   const ps2_action_dispatch_view_t *view) {
    const ps2_action_core_b_view_t *cbv = cb_view(view);
    if(cbv == NULL || cbv->game_vt44 == NULL)
        return cb_error("missing original game vt+44");
    return cbv->game_vt44(cbv->game, message, self->owner->owner->number, a4, 0, 0) < 0 ? -1 : 1;
}

/* This unit cannot be converted: computers walk there, players stop. */
static int k68_refuse(ps2_action_state_t *self, int32_t message, int32_t a4,
                      const ps2_action_dispatch_view_t *view) {
    const int computer = self->owner->owner->resource_f00 == 1; /* 202B10 */
    if(cb_set_state(self, computer ? 0xB : 0xD, view) < 0)
        return -1;
    return cb_game(self, message, a4, view);
}

int ps2_func_354D20(ps2_action_state_t *self, int32_t mode,
                    const ps2_action_dispatch_view_t *view) {
    ps2_object_t *target, *owner;
    ps2_object_player_t *player;
    float redemption, atonement, monks, ships;
    int c, id;
    if(cb_entry(self, view) < 0)
        return -1;
    owner = self->owner;
    target = self->target;
    if(target == NULL)
        return cb_set_state(self, 3, view);
    if(owner == NULL || owner->master == NULL || (player = owner->owner) == NULL ||
       target->master == NULL)
        return cb_error("missing kind68 owner or target");
    c = target->master->unit_class;
    id = target->master->id;
    self->attack_f4C = target->owner == player;
    if(c == 0x3A)
        return cb_set_state(self, 0xD, view);
    if(id == 0x6D || (id >= 0x26A && id <= 0x26D) || c == 0x1B || c == 0x27 || id == 0x9F ||
       id == 0x114 || id == 0x52 || id == 0x68 || id == 0x32 || id == 0xC7)
        return k68_refuse(self, 0x79, 0, view);
    if(owner->carried_amount < 100.0f) {
        if(cb_set_state(self, 0xD, view) < 0)
            return -1;
        return cb_game(self, owner->master->unit_class == 0x35 ? 0x81 : 0x76, 0, view);
    }
    if(cb_resource(player, 0x43, &monks) < 0 || cb_resource(player, 0x1B, &atonement) < 0 ||
       cb_resource(player, 0x1C, &redemption) < 0 || cb_resource(player, 0x57, &ships) < 0)
        return -1;
    self->convert_f64 = (c != 3 && c != 0xB && c != 0x27 && c != 0x36 && c != 0x33 &&
                         c != 0x34 && id != 0x23 && id != 0x1A6 && id != 0x224) ||
                        1.0f < redemption ? owner->master->fF8 : 0.5f;
    if(c == 0x1E)
        return cb_set_state(self, 0xD, view);
    if(monks <= 0.0f)
        return k68_refuse(self, 0x77, 1, view);
    if(id == 0x1AE || id == 0x275)
        return k68_refuse(self, 0x77, 2, view);
    if((c == 0x12 || c == 0x2B) && atonement <= 0.0f)
        return k68_refuse(self, 0x77, 0, view);
    if((c == 0x36 || c == 0x33 || id == 0x117 || id == 0x21E || c == 0xD) && redemption <= 0.0f)
        return k68_refuse(self, 0x87, 0, view);
    if((c == 3 || c == 0xB || c == 0x27 || c == 0x34) && redemption <= 0.0f)
        return k68_refuse(self, 0x78, 0, view);
    if(owner->master->unit_class == 0x12 && ships <= 0.0f &&
       (c == 2 || c == 0x14 || c == 0x15 || c == 0x16 || c == 0x35))
        return k68_refuse(self, 0x77, 0, view);
    if(c == 0x3B)
        return k68_refuse(self, 0x77, 0, view);
    return cb_set_state(self, mode == 0 ? 3 : 4, view);
}

/* 356620: the target knows that somebody is converting it. */
static int k68_mark(ps2_action_state_t *self) {
    if(self->convert_f7C != 0)
        return 1;
    if(self->target == NULL)
        return 0;
    ++self->target->f124; /* 279650, vt+210 */
    self->convert_f7C = 1;
    return 1;
}

int ps2_func_355540(ps2_action_state_t *self, int32_t state,
                    const ps2_action_dispatch_view_t *view) {
    ps2_action_state_t *walk;
    ps2_object_t *owner, *target;
    int r;
    if(cb_entry(self, view) < 0 || ps2_func_138D10(self->children, view->queue) < 0)
        return -1;
    self->f0C = (uint8_t)state;
    owner = self->owner;
    switch(self->f0C) {
    case 1:
    case 0xD:
    case 0xE:
        if(ps2_func_356680(self, view->k67) < 0 || cb_standing(owner, view) < 0)
            return -1;
        if(owner->vtable->leave_group == NULL)
            return cb_error("missing original owner vt+23C");
        return owner->vtable->leave_group(owner) < 0 ? -1 : 1;
    case 7:
        if(cb_task(self) < 0 || cb_graphic(owner, self->command->graphics[1], view) < 0 ||
           cb_sound(self, view) < 0)
            return -1;
        target = self->target;
        if(target != NULL && target->owner != NULL && target->owner->number > 0) {
            if(view->k67 == NULL || view->k67->player_vtA4 == NULL)
                return cb_error("missing target player vt+A4");
            if(view->k67->player_vtA4(target->owner, 0x70, 0, owner->x, owner->y, owner->z) < 0)
                return -1;
        }
        self->f2C = cb_bits(owner->master->f100);
        if(self->convert_f68 < 0.0f)
            self->convert_f68 = 0.0f;
        return 1;
    case 6:
        if(cb_task(self) < 0 || cb_graphic(owner, self->command->graphics[0], view) < 0)
            return -1;
        if(owner->master->unit_class == 0x35 && k68_mark(self) == 0)
            return cb_set_state(self, 0xD, view);
        return 1;
    case 4:
        if(cb_copy_target(self) < 0)
            return -1;
        r = cb_walk(self, self->target, self->convert_f64, 0xD, view, &walk);
        if(r > 0 && walk != NULL)
            walk->f3D = 2;
        return r;
    case 0xB:
        if(ps2_func_356680(self, view->k67) < 0)
            return -1;
        return cb_walk(self, NULL, self->convert_f64, 0xD, view, NULL);
    case 2:
        return ps2_func_356680(self, view->k67) < 0 ? -1 : cb_standing(owner, view);
    case 3:
        if(ps2_func_356680(self, view->k67) < 0 || cb_notify(owner, 0x202, 0x25C) < 0)
            return -1;
        return cb_standing(owner, view);
    default:
        return 1;
    }
}

int ps2_func_354C30(ps2_action_state_t *self, const ps2_action_dispatch_view_t *view) {
    if(cb_entry(self, view) < 0 || ps2_func_356680(self, view->k67) < 0)
        return -1;
    return ps2_func_13B820(self, view->queue);
}

int ps2_func_359760(ps2_action_state_t *self, int32_t mode,
                    const ps2_action_dispatch_view_t *view) {
    int c;
    (void)mode;
    if(cb_entry(self, view) < 0)
        return -1;
    if(self->target == NULL)
        return cb_set_state(self, 3, view);
    if(self->target->master == NULL)
        return cb_error("missing kind69 target master");
    c = self->target->master->unit_class;
    if(c != 0x15 && c != 2 && c != 0x14 && c != 0x16 && c != 0x35)
        return cb_set_state(self, 4, view);
    return 1;
}

int ps2_func_3597F0(ps2_action_state_t *self, int32_t state,
                    const ps2_action_dispatch_view_t *view) {
    float range;
    if(cb_entry(self, view) < 0 || ps2_func_138D10(self->children, view->queue) < 0)
        return -1;
    self->f0C = (uint8_t)state;
    switch(self->f0C) {
    case 7:
        if(cb_task(self) < 0 || cb_graphic(self->owner, self->command->graphics[1], view) < 0)
            return -1;
        return cb_sound(self, view);
    case 6:
        if(cb_copy_target(self) < 0 || cb_task(self) < 0)
            return -1;
        return cb_graphic(self->owner, self->command->graphics[0], view);
    case 4:
        if(cb_copy_target(self) < 0 || cb_resource(cb_player(self), 0x5A, &range) < 0)
            return -1;
        return cb_walk(self, self->target, range != 0.0f ? range : 0.1f, 0xD, view, NULL);
    case 0xB:
        return cb_walk(self, NULL, 0.0f, 0xD, view, NULL);
    case 3:
        if(cb_notify(self->owner, 0x202, 0x25B) < 0)
            return -1;
        return cb_standing(self->owner, view);
    case 2:
        return cb_standing(self->owner, view);
    default:
        return 1;
    }
}

int ps2_func_3602D0(ps2_action_state_t *self, int32_t mode,
                    const ps2_action_dispatch_view_t *view) {
    if(cb_entry(self, view) < 0)
        return -1;
    return cb_set_state(self, mode == 0 || self->target == NULL ? 3 : 4, view);
}

int ps2_func_360320(ps2_action_state_t *self, int32_t state,
                    const ps2_action_dispatch_view_t *view) {
    const ps2_action_core_b_view_t *cbv;
    ps2_object_t *resolved, *target;
    int c;
    if(cb_entry(self, view) < 0 || cb_release(self, view) < 0 ||
       ps2_func_138D10(self->children, view->queue) < 0)
        return -1;
    self->f0C = (uint8_t)state;
    switch(self->f0C) {
    case 1:
        if(self->methods == NULL || self->methods->set_target == NULL)
            return cb_error("missing original action vt+5C");
        if(self->methods->set_target(self, NULL) < 0 ||
           (self->f3C == 0 && cb_notify(self->owner, 0x1FA, 0x26A) < 0))
            return -1;
        return cb_standing(self->owner, view);
    case 2:
        return cb_standing(self->owner, view);
    case 3:
        if(cb_notify(self->owner, 0x202, 0x26A) < 0)
            return -1;
        return cb_standing(self->owner, view);
    case 4: {
        ps2_action_state_t *child;
        if(self->target != NULL && cb_copy_target(self) < 0)
            return -1;
        if(self->owner == NULL || self->owner->master == NULL || cb_task(self) < 0)
            return cb_error("missing kind6A owner master");
        child = cb_alloc(view);
        if(child != NULL && ps2_func_34FB10(child, self->owner, self->target,
                                            self->command->graphics[0],
                                            self->owner->master->fF8, view->queue) < 0)
            return -1;
        return cb_child(self, child, 0xD, 0, view);
    }
    case 6:
        if(cb_copy_target(self) < 0 || cb_task(self) < 0)
            return -1;
        return cb_graphic(self->owner, self->command->graphics[0], view);
    case 7:
        if(cb_task(self) < 0 || cb_graphic(self->owner, self->command->graphics[1], view) < 0 ||
           cb_sound(self, view) < 0 || (cbv = cb_view(view)) == NULL)
            return -1;
        if(self->f54 != 0)
            return 1;
        if(ps2_func_347BD0(self, cbv->game_world, &resolved) < 0)
            return -1;
        if(resolved != NULL) {
            ++resolved->f119;
            self->f54 = 1;
        }
        return 1;
    case 0xA:
        if(cb_standing(self->owner, view) < 0)
            return -1;
        self->f2C = cb_bits(1.0f);
        target = self->target;
        if(target == NULL)
            return 1;
        c = target->master->unit_class;
        if((c == 0x14 || c == 0x15 || c == 0x16 || c == 2 || c == 0x35) &&
           target->fC5 == (uint8_t)self->f64) {
            if(view->k6A == NULL || view->k6A->target_vt17C == NULL)
                return cb_error("missing target vt+17C");
            return view->k6A->target_vt17C(target, 1, 0, self->owner->x, self->owner->y,
                                           self->owner->z, 0.0f) < 0 ? -1 : 1;
        }
        return 1;
    case 0xB:
        return cb_walk(self, NULL, 0.0f, 0xD, view, NULL);
    default:
        return 1;
    }
}

int ps2_func_360190(ps2_action_state_t *self, const ps2_action_dispatch_view_t *view) {
    if(cb_entry(self, view) < 0 || cb_release(self, view) < 0)
        return -1;
    return ps2_func_13B820(self, view->queue);
}
