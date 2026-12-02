#include "ps2_action_make.h"
#include "ps2_math.h"
#include "ps2_tribe.h"

#include <stdio.h>
#include <string.h>

static int make_error(const char *message) {
    fprintf(stderr, "ps2 action make: %s\n", message);
    return -1;
}

static int make_state(ps2_action_state_t *self, int32_t state,
                      const ps2_action_queue_view_t *queue) {
    if(self->methods == NULL || self->methods->set_state == NULL)
        return make_error("missing original action vt+64");
    return self->methods->set_state(self, state, queue) < 0 ? -1 : 1;
}

static ps2_object_player_t *make_player(const ps2_action_state_t *self) {
    if(self->owner == NULL || self->owner->owner == NULL) {
        make_error("missing original action owner/player");
        return NULL;
    }
    return self->owner->owner;
}

static int make_owner_event(ps2_object_t *owner, int32_t event, int32_t value) {
    if(owner->vtable == NULL || owner->vtable->notify_event == NULL)
        return make_error("missing original owner vt+168");
    return owner->vtable->notify_event(owner, owner->id, owner->id, event, value, 0, 0)
        < 0 ? -1 : 1;
}

static int make_player_event(ps2_object_t *owner, int32_t event) {
    ps2_object_player_t *player = owner->owner;
    if(player == NULL || player->vtable == NULL || player->vtable->notify_event == NULL)
        return make_error("missing original owner player vt+118");
    return player->vtable->notify_event(player, owner->id, owner->id, event, 0x266, 0, 0)
        < 0 ? -1 : 1;
}

static const ps2_scn_map_t *make_map(const ps2_object_t *owner) {
    if(owner->owner == NULL || owner->owner->registry == NULL ||
       owner->owner->registry->map == NULL) {
        make_error("missing original owner world+3C map");
        return NULL;
    }
    return owner->owner->registry->map;
}

static int make_region(const ps2_action_make_view_t *view, ps2_object_t *owner,
                       int32_t x, int32_t y) {
    int result;
    if(view->func_269E50 == NULL)
        return make_error("missing original 269E50 region service");
    result = view->func_269E50(owner, x, y);
    return result < 0 ? -1 : (result & 0xFF);
}

static int make_terrain(const ps2_action_make_view_t *view, const ps2_scn_map_t *map,
                        int32_t x, int32_t y) {
    int result;
    if(view->func_1CF350 == NULL)
        return make_error("missing original 1CF350 terrain service");
    result = view->func_1CF350(map, (int16_t)x, (int16_t)y);
    return result < 0 ? -1 : (result & 0xFF);
}

int ps2_func_3510E0(const ps2_action_state_t *self, const ps2_action_make_view_t *view,
                    int32_t *region) {
    int32_t x, y;
    int result;
    if(self == NULL || view == NULL || region == NULL || self->owner == NULL)
        return make_error("invalid func_3510E0 action/view");
    if(self->x == -1.0f) {
        *region = -1;
        return 1;
    }
    x = ps2_func_123350(self->x);
    y = ps2_func_123350(self->y);
    if((result = make_region(view, self->owner, x, y)) < 0)
        return -1;
    *region = result;
    return 1;
}

int ps2_func_350E70(const ps2_action_state_t *self, const ps2_action_make_view_t *view) {
    const ps2_object_master_t *master;
    const ps2_scn_map_t *map;
    ps2_object_t *owner;
    int32_t x0, y0, x1, y1, region;
    float ox, oy, sx, sy;
    if(self == NULL || view == NULL || self->owner == NULL || self->owner->master == NULL)
        return make_error("invalid func_350E70 action/owner");
    if(self->command != NULL && self->command->data.f0E == -1)
        return 1;
    owner = self->owner;
    master = owner->master;
    ox = owner->x; sx = master->size_x;
    x0 = ps2_func_123350((ox - sx) - 2.0f);
    sy = master->size_y; oy = owner->y;
    y0 = ps2_func_123350((oy - sy) - 2.0f);
    x1 = ps2_func_123350(2.0f + (ox + sx));
    y1 = ps2_func_123350(2.0f + (oy + sy));
    if((map = make_map(owner)) == NULL)
        return -1;
    if(x0 < 0)
        x0 = 0;
    if(!(x1 < map->width))
        x1 = map->width - 1;
    if(y0 < 0)
        y0 = 0;
    if(!(y1 < map->height))
        y1 = map->height - 1;
    if(ps2_func_3510E0(self, view, &region) < 0)
        return -1;
    if(self->x != -1.0f &&
       (region = make_region(view, owner, ps2_func_123350(self->x),
                             ps2_func_123350(self->y))) < 0)
        return -1;
    for(int32_t y = y0; y <= y1; ++y) {
        for(int32_t x = x0; x <= x1; ++x) {
            int result;
            if(region != -1) {
                if((result = make_region(view, owner, x, y)) < 0)
                    return -1;
                if(result == region)
                    return 1;
                continue;
            }
            if((result = make_terrain(view, map, x, y)) < 0)
                return -1;
            if(result == 2)
                return 1;
            if((result = make_terrain(view, map, x, y)) < 0)
                return -1;
            if(result == 4)
                return 1;
        }
    }
    return 0;
}

static int make_children_done(ps2_action_state_t *self, const ps2_action_make_view_t *view) {
    int result;
    if(view->queue == NULL || view->queue->update_list_18 == NULL || self->children == NULL)
        return make_error("missing original action child-list vt+18");
    if((result = view->queue->update_list_18(self->children, view->queue)) < 0)
        return -1;
    result &= 0xFF;
    return result >= 1 && result <= 5;
}

/* Original state6 unload: the event and final state2 are shared exits. */
static int make_unload(ps2_action_state_t *self, const ps2_action_make_view_t *view) {
    ps2_object_t *owner = self->owner;
    int32_t region;
    int result;
    if(ps2_func_3510E0(self, view, &region) < 0)
        return -1;
    if(region != -1) {
        if(view->func_26A0C0 == NULL)
            return make_error("missing original 26A0C0 region-range service");
        if((result = view->func_26A0C0(owner, region & 0xFF, 2.0f)) < 0)
            return -1;
        if(result == 0)
            return make_player_event(owner, 0x207);
    }
    if(ps2_func_268530(owner) <= 0)
        return 1;
    if((result = ps2_func_350E70(self, view)) < 0)
        return -1;
    if(result != 0) {
        if(ps2_func_3510E0(self, view, &region) < 0)
            return -1;
        if(view->func_2697C0 == NULL)
            return make_error("missing original 2697C0 member placement");
        if((result = view->func_2697C0(owner, region)) < 0)
            return -1;
        if((result & 0xFF) == 0)
            return make_player_event(owner, 0x207);
        if(ps2_func_268530(owner) <= 0)
            return 1;
        return make_player_event(owner, 0x206);
    }
    {
        const ps2_scn_map_t *map = make_map(owner);
        if(map == NULL)
            return -1;
        if(self->x != -1.0f) {
            static const int stops[3] = {1, 0x16, 0x17};
            for(int i = 0; i < 3; ++i) {
                int32_t x = (int16_t)ps2_func_123350(self->x);
                int32_t y = (int16_t)ps2_func_123350(self->y);
                if((result = make_terrain(view, map, x, y)) < 0)
                    return -1;
                if(result == stops[i])
                    return 1;
            }
        }
    }
    return make_player_event(owner, 0x207);
}

int ps2_func_350890(ps2_action_state_t *self, const ps2_action_make_view_t *view) {
    int result, state;
    if(self == NULL || view == NULL || self->owner == NULL)
        return make_error("invalid func_350890 action/view");
    switch(self->f0C) {
        case 0xD:
            if(make_owner_event(self->owner, 0x1F9, 0x266) < 0 ||
               make_state(self, 2, view->queue) < 0)
                return -1;
            return 3;
        case 1: return 1;
        case 2: return 0;
        case 6:
            if(make_unload(self, view) < 0 || make_state(self, 2, view->queue) < 0)
                return -1;
            return 0;
        case 4:
        case 0xB:
            state = self->f0C;
            if((result = make_children_done(self, view)) < 0)
                return -1;
            if(result && make_state(self, state == 4 ? 6 : 2, view->queue) < 0)
                return -1;
            return 0;
        default: return 0;
    }
}

int ps2_func_350C60(ps2_action_state_t *self, const ps2_action_queue_view_t *view) {
    if(self == NULL)
        return make_error("invalid func_350C60 action");
    return make_state(self, 2, view);
}

int ps2_func_350CD0(ps2_action_state_t *self, ps2_object_t *target, float x, float y,
                    float z, const ps2_action_make_view_t *view) {
    int32_t region;
    float distance;
    int result;
    if(self == NULL || view == NULL || self->owner == NULL)
        return make_error("invalid func_350CD0 action/view");
    self->secondary_id = 1;
    if((region = make_region(view, self->owner, ps2_func_123350(x),
                             ps2_func_123350(y))) < 0 ||
       ps2_func_269190(self->owner, x, y, self->owner->z, &distance) < 0)
        return -1;
    /* The original -1 test follows a low-byte mask, so it never skips. */
    if(view->func_26A0C0 == NULL)
        return make_error("missing original 26A0C0 region-range service");
    if((result = view->func_26A0C0(self->owner, region, 2.0f)) < 0)
        return -1;
    if(result == 1 && distance <= 2.0f) {
        self->x = x; self->y = y; self->z = z;
        return make_state(self, 6, view->queue);
    }
    /* Soft-float 1234E0/100190: fp-bit compare treats NaN as >= 0. */
    if((double)x < 0.0 || (double)y < 0.0)
        return 1;
    self->x = x; self->y = y; self->z = z;
    return make_state(self, target == self->owner ? 4 : 0xB, view->queue);
}

static float make_timer(const ps2_action_state_t *self) {
    float value;
    memcpy(&value, &self->f2C, sizeof value);
    return value;
}

static int make_world_step(const ps2_action_make_view_t *view, float *step) {
    if(view->world_step == NULL)
        return make_error("missing original owner world+AC step");
    *step = *view->world_step;
    return 1;
}

static int make_game_event(const ps2_action_make_view_t *view, int32_t message,
                           int32_t number, int32_t value, int32_t a4) {
    if(view->game_vt44 == NULL)
        return make_error("missing original game vt+44");
    return view->game_vt44(view->game, message, number, value, a4, 0) < 0 ? -1 : 1;
}

/* Original 207AB0(-1), then minus 2E6C60 storage booked through vt+7C(0x51). */
static int make_book(ps2_object_player_t *player, int16_t id,
                     const ps2_action_make_view_t *view) {
    float storage;
    if(view->func_207AB0 == NULL || view->func_2E6C60 == NULL)
        return make_error("missing original 207AB0/2E6C60 player services");
    if(view->func_207AB0(player, id, -1) < 0 || view->func_2E6C60(player, id, &storage) < 0)
        return -1;
    if(player->vtable == NULL || player->vtable->add_resource == NULL)
        return make_error("missing original player vt+7C");
    return player->vtable->add_resource(player, 0x51, -storage, 0) < 0 ? -1 : 1;
}

int ps2_func_35E220(ps2_action_state_t *self, const ps2_action_make_view_t *view,
                    ps2_object_t **created) {
    const ps2_object_master_t *master;
    ps2_object_player_t *player;
    ps2_object_t *object;
    int32_t id;
    float x = -1.0f, y = -1.0f;
    int result;
    if(self == NULL || view == NULL || created == NULL || self->owner == NULL)
        return make_error("invalid func_35E220 action/view");
    id = self->make_f60;
    if(id == 0x53) {
        if(view->func_1AAB30 == NULL)
            return make_error("missing original 1AAB30 RNG");
        if(view->func_1AAB30() % 100 >= 50)
            id = 0x125;
    }
    if((player = make_player(self)) == NULL)
        return -1;
    if(player->master == NULL || id < 0 || (size_t)id >= player->master_count)
        return make_error("invalid func_35E220 player master id");
    master = player->master[id];
    if(view->func_271B40 == NULL)
        return make_error("missing original 271B40 exit search");
    if((result = view->func_271B40(self->owner, master, &x, &y)) < 0)
        return -1;
    if(result == 0)
        return 0;
    if(master == NULL || master->create == NULL)
        return make_error("missing original master+A0 vt+34");
    object = master->create(master, self->owner->owner, x, y, self->owner->z);
    *created = object;
    return object != NULL;
}

/* Original 1EC080 gaia-list search, kept only within 3 tiles of x/y. */
static int make_find(ps2_object_list_t *list, int32_t id, float x, float y,
                     const ps2_action_make_view_t *view, ps2_object_t **found) {
    ps2_object_t *object;
    float dx, dy;
    if(view->func_1EC080 == NULL)
        return make_error("missing original 1EC080 list search");
    if(view->func_1EC080(list, id, -1, 0, 0, 0, x, y, &object) < 0)
        return -1;
    if(object != NULL) {
        dx = object->x - x;
        dy = object->y - y;
        if(dx < -3.0f || !(dx <= 3.0f) || dy < -3.0f || !(dy <= 3.0f))
            object = NULL;
    }
    *found = object;
    return 1;
}

static int make_rally(ps2_object_t *owner, ps2_object_t *created, ps2_object_t **rally,
                      float x, float y, const ps2_action_make_view_t *view) {
    ps2_object_registry_t *world = owner->owner->registry;
    ps2_object_player_t *gaia;
    int32_t id;
    int count;
    *rally = NULL;
    id = owner->f168;
    if(id != -1) {
        if(world == NULL)
            return make_error("missing original owner world");
        *rally = ps2_func_332E60(world, id);
    }
    if(*rally == owner) {
        if(view->object_vt20C == NULL)
            return make_error("missing original building vt+20C");
        if((count = view->object_vt20C(owner)) < 0)
            return -1;
        int stay = count < 10;
        if(!stay) {
            if((count = view->object_vt20C(owner)) < 0)
                return -1;
            if(owner->master == NULL)
                return make_error("missing original building master");
            stay = count < owner->master->f01;
        }
        if(stay) {
            if(view->object_vtE4 == NULL)
                return make_error("missing original object vt+E4");
            return view->object_vtE4(created, owner, 1) < 0 ? -1 : 0;
        }
    }
    if(id == -1 || *rally != NULL)
        return 1;
    id = owner->f16A;
    if(world == NULL || world->players == NULL || world->player_count < 1 ||
       (gaia = world->players[0]) == NULL)
        return make_error("missing original world+54 gaia player");
    if(make_find(&gaia->objects, id, x, y, view, rally) < 0)
        return -1;
    if(*rally != NULL)
        return 1;
    return make_find(&gaia->flag1_objects, id, x, y, view, rally);
}

int ps2_func_35DDD0(ps2_action_state_t *self, const ps2_action_make_view_t *view) {
    ps2_object_player_t *player;
    ps2_object_t *owner, *created = NULL, *rally;
    ps2_object_task_t *task;
    float x, y;
    int result;
    if(self == NULL || view == NULL || self->owner == NULL)
        return make_error("invalid func_35DDD0 action/view");
    if((result = ps2_func_35E220(self, view, &created)) < 0)
        return -1;
    owner = self->owner;
    if((player = make_player(self)) == NULL)
        return -1;
    if((result & 0xFF) == 0) {
        if(make_state(self, 0xA, view->queue) < 0 ||
           make_game_event(view, 0x68, player->number, self->make_f60, owner->id) < 0)
            return -1;
        return 0;
    }
    if(make_book(player, self->make_f60, view) < 0 || make_state(self, 1, view->queue) < 0 ||
       make_game_event(view, 0x66, player->number, self->make_f60, owner->id) < 0)
        return -1;
    if(view->player_vt168 == NULL)
        return make_error("missing original player vt+168");
    if(view->player_vt168(player, self->make_f60, owner->id, self->make_f48, created->id) < 0 ||
       make_owner_event(owner, 0x1FA, 0x26B) < 0)
        return -1;
    if(owner->f15B == 0)
        return 1;
    x = owner->f15C;
    y = owner->f160;
    if((result = make_rally(owner, created, &rally, x, y, view)) <= 0)
        return result < 0 ? -1 : 1;
    if(created->vtable == NULL || created->vtable->set_motion_flag == NULL)
        return make_error("missing original object vt+144");
    if(created->vtable->set_motion_flag(created, 1) < 0)
        return -1;
    if(rally != NULL && rally->master != NULL && rally->master->type == 0x50) {
        const ps2_object_master_t *master = created->master;
        if(master == NULL || master->tasks == NULL || master->tasks->methods == NULL ||
           master->tasks->methods->select == NULL)
            return make_error("missing original new master+C8 vt+0C");
        if(master->tasks->methods->select(master->tasks, created, master, rally, 3, 0, x, y,
                                          view->terrain, &task) < 0)
            return -1;
        if(task != NULL) {
            if(view->object_vt300 == NULL)
                return make_error("missing original object vt+300");
            return view->object_vt300(created, rally, 0, 3, x, y, 0.0f) < 0 ? -1 : 1;
        }
    } else if(rally != NULL && rally->master == NULL) {
        return make_error("missing original rally master");
    }
    if(view->object_vtA8 == NULL)
        return make_error("missing original object vt+A8");
    return view->object_vtA8(created, rally, x, y, 0.0f) < 0 ? -1 : 1;
}

int ps2_func_35DC40(ps2_action_state_t *self, const ps2_action_make_view_t *view) {
    ps2_object_player_t *player;
    const ps2_object_master_t *master;
    float work, step, timer;
    int result;
    if(self == NULL || view == NULL)
        return make_error("invalid func_35DC40 action/view");
    switch(self->f0C) {
        case 1: return 1;
        case 0xA:
            if(make_world_step(view, &step) < 0)
                return -1;
            timer = make_timer(self) - step;
            memcpy(&self->f2C, &timer, sizeof timer);
            if(!(timer <= 0.0f))
                return 0;
            break;
        case 6:
            if((player = make_player(self)) == NULL)
                return -1;
            if(view->game_f9C4 == NULL)
                return make_error("missing original game+9C4");
            if(*view->game_f9C4 != 0) {
                work = 1000.0f;
            } else {
                if(self->owner->master == NULL)
                    return make_error("missing original owner master");
                if(make_world_step(view, &step) < 0)
                    return -1;
                work = self->owner->master->fD4 * step;
            }
            if(player->resource_f00 != 0) {
                if(view->func_332DA0 == NULL)
                    return make_error("missing original 332DA0 world selector");
                if((result = view->func_332DA0(player->registry)) < 0)
                    return -1;
                if(result == 3)
                    work *= 0.75f;
                else if(result == 4)
                    work *= 0.5f;
            }
            self->make_f58 += work;
            if(player->master == NULL || self->make_f60 < 0 ||
               (size_t)self->make_f60 >= player->master_count ||
               (master = player->master[self->make_f60]) == NULL)
                return make_error("invalid func_35DC40 trained master");
            if(self->make_f58 < (float)master->build_time)
                return 0;
            break;
        default: return 0;
    }
    if((result = ps2_func_35DDD0(self, view)) < 0)
        return -1;
    return result != 0;
}

int ps2_func_35E310(ps2_action_state_t *self, const ps2_action_make_view_t *view) {
    ps2_object_player_t *player;
    if(self == NULL || view == NULL || (player = make_player(self)) == NULL)
        return make_error("invalid func_35E310 action/view");
    if(make_book(player, self->make_f60, view) < 0 || make_state(self, 1, view->queue) < 0)
        return -1;
    if(self->f3C == 0) {
        if(view->func_2E04D0 == NULL)
            return make_error("missing original 2E04D0 refund");
        if(view->func_2E04D0(player, self->make_f60) < 0)
            return -1;
    }
    if(make_game_event(view, 0x67, player->number, self->make_f60, 0) < 0 ||
       make_owner_event(self->owner, 0x1F9, 0x26B) < 0)
        return -1;
    return 1;
}
