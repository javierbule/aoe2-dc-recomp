#include "ps2_action.h"
#include "ps2_tribe.h"
#include "ps2_math.h"
#include "ps2_technology.h"
#include "ps2_sprite.h"

#include <stdio.h>
#include <string.h>

static int action_error(const char *message) {
    fprintf(stderr, "ps2 action: %s\n", message);
    return -1;
}

static int16_t action_percentage(float value) {
    uint16_t half = (uint16_t)ps2_func_123350(value);
    return half < 0x8000u ? (int16_t)half : (int16_t)((int32_t)half - 0x10000);
}

static float action_work_timer(const ps2_action_state_t *self) {
    float timer;
    memcpy(&timer, &self->f2C, sizeof timer);
    return timer;
}

int ps2_func_3638E0(const ps2_action_state_t *self, int16_t *id, int16_t *pct) {
    if(self == NULL || id == NULL || pct == NULL)
        return action_error("missing func_3638E0 action/outputs");
    *id = self->research_f58;
    if(self->f0C == 1) {
        *pct = 100;
        return 1;
    }
    if(self->owner == NULL || self->owner->owner == NULL ||
       self->owner->owner->technology == NULL)
        return action_error("missing func_3638E0 owner research");
    return ps2_func_2D4630(self->owner->owner->technology, self->research_f58, pct);
}

int ps2_func_35E400(const ps2_action_state_t *self, int16_t *id, int16_t *pct) {
    const ps2_object_player_t *player;
    const ps2_object_master_t *master;
    if(self == NULL || id == NULL || pct == NULL)
        return action_error("missing func_35E400 action/outputs");
    *id = self->make_f60;
    if(self->f0C == 1 || self->f0C == 10) {
        *pct = 100;
        return 1;
    }
    player = self->owner != NULL ? self->owner->owner : NULL;
    if(player == NULL || self->make_f60 < 0 ||
       (size_t)self->make_f60 >= player->master_count || player->master == NULL ||
       (master = player->master[self->make_f60]) == NULL)
        return action_error("missing func_35E400 private trained master");
    *pct = action_percentage((self->make_f58 * 100.0f) / (float)master->build_time);
    return 1;
}

int ps2_func_35CE40(const ps2_action_state_t *self, int16_t *pct) {
    const ps2_object_player_t *player;
    float duration;
    if(self == NULL || pct == NULL)
        return action_error("missing func_35CE40 action/output");
    if(self->f0C == 1) {
        *pct = 100;
        return 1;
    }
    player = self->owner != NULL ? self->owner->owner : NULL;
    if(player == NULL || player->resources == NULL || player->resource_count <= 62)
        return action_error("missing func_35CE40 duration resource");
    duration = player->resources[62];
    *pct = action_percentage(((duration - action_work_timer(self)) / duration) * 100.0f);
    return 1;
}

int ps2_func_35FF90(const ps2_action_state_t *self, int16_t *pct) {
    if(self == NULL || pct == NULL)
        return action_error("missing transform work action/output");
    if(self->f0C == 1) {
        *pct = 100;
        return 1;
    }
    if(self->owner == NULL || self->owner->master == NULL)
        return action_error("missing transform work owner master");
    *pct = action_percentage((action_work_timer(self) * 100.0f) /
                              (float)self->owner->master->build_time);
    return 1;
}

int ps2_func_365680(const ps2_action_state_t *self, int16_t *pct) {
    return ps2_func_35FF90(self, pct);
}

int ps2_func_347810(const ps2_action_state_t *self, int16_t *pct) {
    if(self == NULL)
        return action_error("missing func_347810 action");
    switch(self->kind) {
        case 0x7B: return ps2_func_35CE40(self, pct);
        case 0x7C: return ps2_func_35FF90(self, pct);
        case 0x7D: return ps2_func_365680(self, pct);
        default: return 1;
    }
}

int ps2_func_347880(const ps2_action_state_t *self, int16_t *id, int16_t *pct) {
    if(self == NULL)
        return action_error("missing func_347880 action");
    switch(self->kind) {
        case 0x67: return ps2_func_3638E0(self, id, pct);
        case 0x66: return ps2_func_35E400(self, id, pct);
        default: return 1;
    }
}

static int32_t action_slot(const void *base, size_t count, size_t stride,
                            const void *item) {
    uintptr_t first = (uintptr_t)base, address = (uintptr_t)item;
    uintptr_t offset;
    if(address < first)
        return -1;
    offset = address - first;
    if(offset % stride != 0 || offset / stride >= count)
        return -1;
    return (int32_t)(offset / stride);
}

int ps2_func_366AA0(ps2_action_pool_t *pool) {
    if(pool == NULL)
        return action_error("missing func_366AA0 action pool");
    for(int32_t i = 0; i < PS2_ACTION_COUNT; ++i) {
        if(pool->actions[i].pool_flag == 0) {
            pool->actions[i].pool_flag = 1;
            return i;
        }
    }
    return -1;
}

ps2_action_state_t *ps2_func_366B70(ps2_action_pool_t *pool) {
    int32_t index = ps2_func_366AA0(pool);
    ps2_action_state_t *action;
    if(index < 0)
        return NULL;
    /* The constructors skip the fields their kind does not use. Clear what
     * the previous owner left, so a saved game does not carry it. */
    action = &pool->actions[index];
    *action = (ps2_action_state_t){.methods = action->methods, .pool_flag = 1};
    return action;
}

ps2_action_state_t *ps2_func_366C30(ps2_action_pool_t *pool) {
    return ps2_func_366B70(pool);
}

int ps2_func_366AF0(ps2_action_pool_t *pool, ps2_action_state_t *self) {
    int32_t slot;
    if(pool == NULL)
        return action_error("missing func_366AF0 action pool");
    if(self == pool->actions + PS2_ACTION_COUNT)
        return action_error("func_366AF0 index past original pool");
    slot = action_slot(pool->actions, PS2_ACTION_COUNT, sizeof(*pool->actions), self);
    if(slot < 0)
        return 0;
    pool->actions[slot].pool_flag = 0;
    return 1;
}

int ps2_func_138B50(ps2_action_node_pool_t *pool, ps2_action_node_t *self) {
    int32_t slot;
    if(pool == NULL)
        return action_error("missing func_138B50 node pool");
    slot = action_slot(pool->nodes, PS2_ACTION_NODE_COUNT, sizeof(*pool->nodes), self);
    if(slot < 0)
        return action_error("func_138B50 node outside original pool");
    pool->nodes[slot].action = NULL;
    return 1;
}

int ps2_func_3669F0(ps2_object_action_pool_t *pool, ps2_object_action_list_t *self) {
    int32_t slot;
    if(pool == NULL)
        return action_error("missing func_3669F0 action-list pool");
    if(self == pool->lists + PS2_OBJECT_ACTION_LIST_COUNT)
        return action_error("func_3669F0 index past original pool");
    slot = action_slot(pool->lists, PS2_OBJECT_ACTION_LIST_COUNT,
                       sizeof(*pool->lists), self);
    if(slot < 0)
        return 0;
    pool->lists[slot].kind = 0;
    return 1;
}

static int action_target(ps2_action_state_t *self, ps2_object_t **field,
                           int32_t *id, ps2_object_t *target) {
    if(*field != NULL && *field != target) {
        ps2_object_t *previous;
        if(self->owner == NULL || self->owner->owner == NULL ||
           self->owner->owner->registry == NULL)
            return action_error("missing original action reference world");
        previous = ps2_func_332E60(self->owner->owner->registry, *id);
        if(previous != NULL) {
            if(previous->vtable == NULL || previous->vtable->remove_reference == NULL)
                return action_error("missing original target object vt+D4");
            if(previous->vtable->remove_reference(previous, self->owner) < 0)
                return -1;
        }
    }
    if(*field != target) {
        *field = target;
        if(*field == NULL) {
            *id = -1;
        } else {
            *id = (*field)->id;
            if((*field)->vtable == NULL || (*field)->vtable->add_reference == NULL)
                return action_error("missing original target object vt+D0");
            if((*field)->vtable->add_reference(*field, self->owner, self->kind, 0) < 0)
                return -1;
        }
    }
    return 1;
}

int ps2_func_13BF50(ps2_action_state_t *self, ps2_object_t *target) {
    if(self == NULL)
        return action_error("invalid func_13BF50 action");
    return action_target(self, &self->target, &self->target_id, target);
}

int ps2_func_13C010(ps2_action_state_t *self, ps2_object_t *target) {
    if(self == NULL)
        return action_error("invalid func_13C010 action");
    return action_target(self, &self->secondary, &self->secondary_id, target);
}

int ps2_func_353560(ps2_action_state_t *self, const ps2_object_registry_t *game_world,
                    ps2_object_t **out) {
    ps2_object_t *target;
    if(self == NULL || out == NULL)
        return action_error("invalid func_353560 action/output");
    if(self->target == NULL) {
        *out = NULL;
        return 1;
    }
    if(game_world == NULL || game_world->capacity <= 0 ||
       game_world->capacity > PS2_OBJECT_REGISTRY_CAPACITY)
        return action_error("missing func_353560 game world");
    target = ps2_func_332E60(game_world, self->target_id);
    if(target != self->target) {
        *out = NULL;
        return 1;
    }
    if(target->master == NULL)
        return action_error("missing func_353560 target master");
    *out = target->master->type == 80 && target->f130 != NULL ? target->f130 : target;
    return 1;
}

int ps2_func_3611F0(ps2_action_state_t *self, const ps2_object_registry_t *game_world,
                    ps2_object_t **out) {
    return ps2_func_353560(self, game_world, out);
}

int ps2_func_347BD0(ps2_action_state_t *self, const ps2_object_registry_t *game_world,
                    ps2_object_t **out) {
    if(self == NULL || out == NULL)
        return action_error("invalid func_347BD0 action/output");
    switch(self->kind) {
        case 0x65:
            return ps2_func_353560(self, game_world, out);
        case 0x6A:
            return ps2_func_3611F0(self, game_world, out);
        default:
            *out = NULL;
            return 1;
    }
}

int ps2_func_34A500(ps2_action_state_t *self, ps2_object_t *target) {
    if(self == NULL)
        return action_error("invalid func_34A500 action");
    if(self->target != target) {
        if(self->owner == NULL)
            return action_error("missing func_34A500 action owner");
        self->owner->fF8 = 0;
    }
    return ps2_func_13BF50(self, target);
}

int ps2_func_3535E0(ps2_action_state_t *self, ps2_object_t *target,
                    const ps2_object_registry_t *game_world) {
    if(self == NULL)
        return action_error("invalid func_3535E0 action");
    if(self->target != target && self->f54 != 0) {
        ps2_object_t *previous;
        if(ps2_func_347BD0(self, game_world, &previous) < 0)
            return -1;
        if(previous != NULL)
            previous->f119 = (uint8_t)(previous->f119 - 1);
        self->f54 = 0;
    }
    return ps2_func_13BF50(self, target);
}

int ps2_func_361270(ps2_action_state_t *self, ps2_object_t *target,
                    const ps2_object_registry_t *game_world) {
    return ps2_func_3535E0(self, target, game_world);
}

int ps2_func_35C6D0(ps2_action_state_t *self, ps2_object_t *target) {
    if(ps2_func_13BF50(self, target) < 0)
        return -1;
    self->f64 = 0;
    self->f74 = 0;
    self->f6C = self->f70 = -1.0f;
    return 1;
}

int ps2_func_346830(ps2_action_state_t *self, ps2_object_t *target,
                    const ps2_object_registry_t *game_world) {
    if(self == NULL)
        return action_error("invalid func_346830 action");
    switch(self->kind) {
        case 9:
            return ps2_func_34A500(self, target);
        case 0x65:
            return ps2_func_3535E0(self, target, game_world);
        case 0x6A:
            return ps2_func_361270(self, target, game_world);
        case 0x6E:
            return ps2_func_35C6D0(self, target);
        case 1: case 3: case 4: case 5: case 8: case 0xC: case 0xD: case 0x15:
        case 0x66: case 0x67: case 0x68: case 0x69: case 0x6B: case 0x6C:
        case 0x6F: case 0x78: case 0x79: case 0x7A: case 0x7B: case 0x7C:
        case 0x7D: case 0x83: case 0x84: case 0x85: case 0x86: case 0x87:
        case 0x88: case 0x95:
            return ps2_func_13BF50(self, target);
        default:
            return 1;
    }
}

int ps2_func_13B820(ps2_action_state_t *self, const ps2_action_queue_view_t *view) {
    if(self == NULL)
        return action_error("invalid func_13B820 action");
    if(self->methods == NULL || self->methods->set_target == NULL)
        return action_error("missing func_13B820 action vt+5C");
    if(self->methods->set_target(self, NULL) < 0)
        return -1;
    if(self->methods == NULL || self->methods->set_secondary == NULL)
        return action_error("missing func_13B820 action vt+60");
    if(self->methods->set_secondary(self, NULL) < 0)
        return -1;
    if(self->children != NULL) {
        if(ps2_func_3669F0(view != NULL ? view->lists : NULL, self->children) < 0)
            return -1;
        /* Global pooled lists really inherit138AB0 at vt+2C (4DF59C). */
        if(ps2_func_138AB0(self->children, view) < 0)
            return -1;
        self->children = NULL;
    }
    return 1;
}

int ps2_func_13BD20(ps2_action_state_t *self, int32_t mode,
                    const ps2_action_queue_view_t *view) {
    (void)self;
    (void)mode;
    (void)view;
    return 1;
}

int ps2_func_139580(ps2_object_action_list_t *self, const ps2_action_queue_view_t *view) {
    ps2_action_node_t *node;
    ps2_action_state_t *action;
    if(self == NULL)
        return action_error("invalid func_139580 action list");
    node = self->head;
    if(node == NULL)
        return 1;
    self->head = node->next;
    action = node->action;
    if(ps2_func_366AF0(view != NULL ? view->actions : NULL, action) < 0)
        return -1;
    if(action == NULL || action->methods == NULL || action->methods->cleanup == NULL)
        return action_error("missing func_139580 action vt+68");
    if(action->methods->cleanup(action, view) < 0)
        return -1;
    if(ps2_func_138B50(view != NULL ? view->nodes : NULL, node) < 0)
        return -1;
    if(self->head != NULL) {
        if(self->owner == NULL)
            return action_error("missing func_139580 current list owner");
        if(self->owner->state < 3) {
            action = self->head->action;
            if(action == NULL || action->methods == NULL || action->methods->begin == NULL)
                return action_error("missing func_139580 next action vt+24");
            if(action->methods->begin(action, 0, view) < 0)
                return -1;
        }
    }
    return 1;
}

int ps2_func_138D10(ps2_object_action_list_t *self, const ps2_action_queue_view_t *view) {
    if(self == NULL)
        return action_error("invalid func_138D10 action list");
    while(self->head != NULL) {
        if(ps2_func_139580(self, view) < 0)
            return -1;
    }
    return 1;
}

int ps2_func_138AB0(ps2_object_action_list_t *self, const ps2_action_queue_view_t *view) {
    if(ps2_func_138D10(self, view) < 0)
        return -1;
    self->owner = NULL;
    self->head = NULL;
    return 1;
}

int ps2_func_1397A0(const ps2_object_action_list_t *self) {
    ps2_action_state_t *action;
    if(self == NULL)
        return action_error("invalid func_1397A0 action list");
    if(self->head == NULL)
        return 0;
    action = self->head->action;
    if(action == NULL || action->methods == NULL || action->methods->query_34 == NULL)
        return action_error("missing func_1397A0 head action vt+34");
    return action->methods->query_34(action);
}

ps2_action_state_t *ps2_func_139860(const ps2_object_action_list_t *self) {
    return self->head != NULL ? self->head->action : NULL;
}

int ps2_func_13AA40(ps2_object_t *self, const ps2_action_queue_view_t *view) {
    int keep;
    if(self == NULL)
        return action_error("invalid func_13AA40 object");
    keep = ps2_func_1397A0(self->fCC);
    if(keep < 0)
        return -1;
    if(keep != 0)
        return 1;
    return ps2_func_138D10(self->fCC, view) < 0 ? -1 : 1;
}

int ps2_func_139E10(ps2_object_t *self, const ps2_action_queue_view_t *view) {
    if(self == NULL)
        return action_error("invalid func_139E10 object");
    if(ps2_func_138D10(self->fCC, view) < 0)
        return -1;
    return ps2_func_267DD0(self);
}

ps2_object_action_list_t *ps2_func_13BAD0(ps2_action_state_t *self, ps2_object_t *unused,
                                          ps2_object_action_pool_t *lists) {
    (void)unused;
    if(self == NULL) {
        action_error("invalid func_13BAD0 action");
        return NULL;
    }
    return ps2_func_3668C0(lists, self->owner);
}

int ps2_func_13BA60(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || view == NULL || view->lists == NULL)
        return action_error("invalid func_13BA60 action/list pool");
    self->kind = 0;
    self->owner = owner;
    self->f0C = 0;
    self->target = NULL;
    self->secondary = NULL;
    self->x = self->y = self->z = 0.0f;
    self->f2C = 0;
    self->command = NULL;
    if(self->methods == NULL || self->methods->create_children == NULL)
        return action_error("missing func_13BA60 action vt+14");
    self->children = self->methods->create_children(self, self->owner, view->lists);
    self->graphic = NULL;
    self->f3C = 0;
    self->f3D = 0;
    return 1;
}

int ps2_func_13B740(ps2_action_state_t *self, ps2_object_t *owner, int32_t initialize,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL)
        return action_error("invalid func_13B740 action");
    self->target_id = -1;
    self->secondary_id = -1;
    self->f3D = 0;
    return initialize != 0 ? ps2_func_13BA60(self, owner, view) : 1;
}

static int action_default_graphic(ps2_action_state_t *self, const char *name) {
    const ps2_object_master_t *master;
    if(self->graphic != NULL)
        return 1;
    if(self->owner == NULL || (master = self->owner->master) == NULL) {
        fprintf(stderr, "ps2 action: missing %s owner master\n", name);
        return -1;
    }
    self->graphic = master->walking_graphic != NULL ? master->walking_graphic
                                                    : master->standing_graphic;
    return 1;
}

int ps2_func_34FA60(ps2_action_state_t *self, ps2_object_t *owner,
                    const struct ps2_graphic *graphic, float x, float y, float z,
                    float f44, const ps2_action_queue_view_t *view) {
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 1;
    self->x = x;
    self->y = y;
    self->z = z;
    self->f44 = f44;
    self->graphic = graphic;
    return action_default_graphic(self, "func_34FA60");
}

int ps2_func_34FB10(ps2_action_state_t *self, ps2_object_t *owner, ps2_object_t *target,
                    const struct ps2_graphic *graphic, float f44,
                    const ps2_action_queue_view_t *view) {
    if(ps2_func_13B740(self, owner, 1, view) < 0)
        return -1;
    self->kind = 1;
    if(self->methods == NULL || self->methods->set_target == NULL)
        return action_error("missing func_34FB10 action vt+5C");
    if(self->methods->set_target(self, target) < 0)
        return -1;
    if(target != NULL) {
        self->x = target->x;
        self->y = target->y;
        self->z = target->z;
    }
    self->f44 = f44;
    self->graphic = graphic;
    return action_default_graphic(self, "func_34FB10");
}

int ps2_func_13BD40(ps2_action_state_t *self, ps2_object_t *target,
                    float x, float y, float z, const ps2_action_queue_view_t *view) {
    (void)self;
    (void)target;
    (void)x;
    (void)y;
    (void)z;
    (void)view;
    return 0;
}

int ps2_func_1397E0(const ps2_object_action_list_t *list, ps2_object_t *target,
                    float x, float y, float z, const ps2_action_queue_view_t *view) {
    ps2_action_state_t *action;
    if(list == NULL)
        return action_error("invalid func_1397E0 list");
    if(list->head == NULL)
        return 0;
    action = list->head->action;
    if(action == NULL || action->methods == NULL || action->methods->query_38 == NULL)
        return action_error("missing func_1397E0 head action vt+38");
    return action->methods->query_38(action, target, x, y, z, view);
}

static int action_order_target(ps2_action_state_t *self, ps2_object_t *target,
                                int secondary) {
    int (*method)(ps2_action_state_t *, ps2_object_t *);
    if(self->methods == NULL)
        return action_error("missing original order action methods");
    method = secondary ? self->methods->set_secondary : self->methods->set_target;
    if(method == NULL)
        return action_error(secondary ? "missing original order action vt+60"
                                      : "missing original order action vt+5C");
    return method(self, target);
}

static int action_order_state(ps2_action_state_t *self, int32_t state,
                               const ps2_action_queue_view_t *view) {
    if(self->methods == NULL || self->methods->set_state == NULL)
        return action_error("missing original order action vt+64");
    return self->methods->set_state(self, state, view);
}

static int action_order_rule(ps2_object_t *target, ps2_object_t **rule) {
    *rule = target;
    if(target == NULL)
        return 1;
    if(target->master == NULL)
        return action_error("missing original order target master");
    if(target->master->type == 80 && target->f130 != NULL) {
        *rule = target->f130;
        if((*rule)->master == NULL)
            return action_error("missing original order redirected master");
    }
    return 1;
}

static int16_t action_carried_target_id(int16_t resource) {
    switch(resource) {
        case 0: return 0x44;
        case 1: return 0x232;
        case 2: case 3: case 0x38: return 0x248;
        default: return -1;
    }
}

int ps2_func_13BD80(ps2_action_state_t *self, int32_t state,
                    const ps2_action_queue_view_t *view) {
    (void)view;
    if(self == NULL)
        return action_error("invalid func_13BD80 action");
    self->f0C = (uint8_t)state;
    return 1;
}

int ps2_func_13BE10(ps2_action_state_t *self, const ps2_action_queue_view_t *view) {
    (void)view;
    if(self == NULL)
        return action_error("invalid func_13BE10 action");
    if(self->target != NULL && self->target->state >= 7 &&
       action_order_target(self, NULL, 0) < 0)
        return -1;
    if(self->secondary != NULL && self->secondary->state >= 7 &&
       action_order_target(self, NULL, 1) < 0)
        return -1;
    return 1;
}

int ps2_func_13BE90(ps2_action_state_t *self, const ps2_action_queue_view_t *view) {
    if(ps2_func_13BE10(self, view) < 0)
        return -1;
    if(self->children == NULL)
        return action_error("missing func_13BE90 child list");
    if(self->children->head != NULL) {
        if(view == NULL || view->update_list_18 == NULL)
            return action_error("missing func_13BE90 child-list vt+18");
        return view->update_list_18(self->children, view);
    }
    return self->f0C == 1 ? 1 : 0;
}

int ps2_func_139370(ps2_object_action_list_t *self, const ps2_action_queue_view_t *view) {
    ps2_action_state_t *action;
    ps2_action_node_t *node;
    int result;
    if(self == NULL)
        return action_error("invalid func_139370 action list");
    if(self->head == NULL)
        return 1;
    action = self->head->action;
    if(action == NULL || action->methods == NULL || action->methods->update_30 == NULL)
        return action_error("missing func_139370 head action vt+30");
    result = action->methods->update_30(action, view);
    if(result < 0)
        return -1;
    result = (uint8_t)result;
    if(self->head == NULL)
        return result;
    node = self->head->next;
    while(node != NULL) {
        action = node->action;
        if(action == NULL || action->methods == NULL || action->methods->update_2C == NULL)
            return action_error("missing func_139370 following action vt+2C");
        if(action->methods->update_2C(action, view) < 0)
            return -1;
        node = node->next;
    }
    if(result == 1 && ps2_func_139580(self, view) < 0)
        return -1;
    return result;
}

int ps2_func_34DE00(ps2_action_state_t *self, ps2_object_t *target,
                    float x, float y, float z, const ps2_action_queue_view_t *view) {
    ps2_object_t *rule;
    int eligible = 0;
    if(self == NULL)
        return action_error("invalid func_34DE00 action");
    if(action_order_rule(target, &rule) < 0)
        return -1;
    if(target != NULL) {
        if(self->owner == NULL)
            return action_error("missing func_34DE00 action owner");
        if(target->owner == self->owner->owner) {
            if(self->owner->master == NULL)
                return action_error("missing func_34DE00 owner master");
            eligible = (rule->master->id == self->owner->master->fD8 ||
                         rule->master->id == self->owner->master->fDA) &&
                        !(self->owner->carried_amount <= 0.0f);
        }
    }
    if(eligible) {
        if(target == self->secondary && self->f0C == 8)
            return 1;
        if(action_order_target(self, NULL, 0) < 0)
            return -1;
        self->x = self->y = self->z = -1.0f;
        if(action_order_target(self, target, 1) < 0 ||
           action_order_state(self, 8, view) < 0)
            return -1;
    } else {
        self->x = x; self->y = y; self->z = z;
        if(action_order_target(self, NULL, 0) < 0 ||
           action_order_state(self, 0xF, view) < 0)
            return -1;
    }
    return 1;
}

int ps2_func_350C90(ps2_action_state_t *self, ps2_object_t *target,
                    float x, float y, float z, const ps2_action_queue_view_t *view) {
    (void)target;
    if(self == NULL)
        return action_error("invalid func_350C90 action");
    self->secondary_id = 0;
    self->x = x; self->y = y; self->z = z;
    return action_order_state(self, 0xB, view) < 0 ? -1 : 1;
}

int ps2_func_352080(ps2_action_state_t *self, ps2_object_t *target,
                    float x, float y, float z, const ps2_action_queue_view_t *view) {
    if(self == NULL)
        return action_error("invalid func_352080 action");
    if(target != NULL) {
        if(action_order_target(self, NULL, 0) < 0 ||
           action_order_target(self, target, 0) < 0)
            return -1;
        return action_order_state(self, 5, view) < 0 ? -1 : 1;
    }
    self->x = x; self->y = y; self->z = z;
    return action_order_state(self, 4, view) < 0 ? -1 : 1;
}

int ps2_func_353470(ps2_action_state_t *self, ps2_object_t *target,
                    float x, float y, float z, const ps2_action_queue_view_t *view) {
    return ps2_func_13BD40(self, target, x, y, z, view);
}

int ps2_func_354560(ps2_action_state_t *self, ps2_object_t *target,
                    float x, float y, float z, const ps2_action_queue_view_t *view) {
    ps2_object_t *rule;
    int eligible = 0;
    if(self == NULL)
        return action_error("invalid func_354560 action");
    if(action_order_rule(target, &rule) < 0)
        return -1;
    if(target != NULL) {
        if(self->owner == NULL)
            return action_error("missing func_354560 action owner");
        eligible = target->owner == self->owner->owner && rule->master->id == 0x6D &&
                    self->owner->carried_resource == 0x39;
    }
    if(eligible) {
        if(action_order_target(self, NULL, 0) < 0 ||
           action_order_target(self, target, 1) < 0 ||
           action_order_state(self, 8, view) < 0)
            return -1;
    } else {
        if(action_order_target(self, NULL, 0) < 0)
            return -1;
        self->x = x; self->y = y; self->z = z;
        if(action_order_state(self, 0xB, view) < 0)
            return -1;
    }
    return 1;
}

int ps2_func_3590E0(ps2_action_state_t *self, ps2_object_t *target,
                    float x, float y, float z, const ps2_action_queue_view_t *view) {
    ps2_object_t *rule;
    int eligible;
    if(self == NULL)
        return action_error("invalid func_3590E0 action");
    if(action_order_rule(target, &rule) < 0)
        return -1;
    if(self->owner == NULL)
        return action_error("missing func_3590E0 action owner");
    eligible = target != NULL && target->owner == self->owner->owner &&
                (rule->master->id == 0x6D ||
                 rule->master->id == action_carried_target_id(self->owner->carried_resource)) &&
                !(self->owner->carried_amount <= 0.0f);
    if(eligible) {
        if(target == self->secondary && self->f0C == 8)
            return 1;
        if(self->command == NULL)
            return action_error("missing func_3590E0 command");
        if(self->command->data.f30 == 0) {
            if(action_order_target(self, NULL, 0) < 0)
                return -1;
            self->x = self->y = self->z = -1.0f;
        }
        if(action_order_target(self, target, 1) < 0 ||
           action_order_state(self, 8, view) < 0)
            return -1;
    } else {
        self->x = x; self->y = y; self->z = z;
        if(self->command == NULL)
            return action_error("missing func_3590E0 command");
        if(self->command->data.f30 == 0 && action_order_target(self, NULL, 0) < 0)
            return -1;
        if(action_order_state(self, 0xF, view) < 0)
            return -1;
    }
    return 1;
}

int ps2_func_35C410(ps2_action_state_t *self, ps2_object_t *target,
                    float x, float y, float z, const ps2_action_queue_view_t *view) {
    return ps2_func_34DE00(self, target, x, y, z, view);
}

int ps2_func_35D5D0(ps2_action_state_t *self, ps2_object_t *target,
                    float x, float y, float z, const ps2_action_queue_view_t *view) {
    (void)x; (void)y; (void)z;
    if(self == NULL)
        return action_error("invalid func_35D5D0 action");
    if(target != NULL && target->master == NULL)
        return action_error("missing func_35D5D0 target master");
    if(target != NULL && target->master->id == 0x68) {
        if(target == self->target)
            return 1;
        if(action_order_target(self, target, 0) < 0 ||
           action_order_state(self, 4, view) < 0)
            return -1;
        return 1;
    }
    return action_order_state(self, 0xD, view) < 0 ? -1 : 0;
}

int ps2_func_35ED10(ps2_action_state_t *self, ps2_object_t *target,
                    float x, float y, float z, const ps2_action_queue_view_t *view) {
    (void)x; (void)y; (void)z;
    if(self == NULL)
        return action_error("invalid func_35ED10 action");
    if(target != NULL && target->master == NULL)
        return action_error("missing func_35ED10 target master");
    if(target != NULL && target->master->unit_class == 0x2A) {
        if(target == self->target)
            return 1;
        if(action_order_target(self, target, 0) < 0 ||
           action_order_state(self, 4, view) < 0)
            return -1;
    } else if(action_order_state(self, 0xD, view) < 0) {
        return -1;
    }
    return 1;
}

int ps2_func_364B60(ps2_action_state_t *self, ps2_object_t *target,
                    float x, float y, float z, const ps2_action_queue_view_t *view) {
    int eligible = 0;
    if(self == NULL)
        return action_error("invalid func_364B60 action");
    if(target != NULL) {
        if(self->owner == NULL)
            return action_error("missing func_364B60 action owner");
        if(target->owner == self->owner->owner) {
            if(target->master == NULL || self->owner->master == NULL)
                return action_error("missing func_364B60 master");
            eligible = target->master->id == self->owner->master->fD8;
        }
    }
    if(eligible) {
        if(target == self->secondary && self->f0C == 8)
            return 1;
        if(action_order_target(self, target, 1) < 0 ||
           action_order_state(self, 8, view) < 0)
            return -1;
    } else {
        self->x = x; self->y = y; self->z = z;
        if(action_order_target(self, NULL, 0) < 0 ||
           action_order_state(self, 0xB, view) < 0)
            return -1;
    }
    return 1;
}

int ps2_func_35F730(ps2_action_state_t *self, ps2_object_t *target,
                    float x, float y, float z, const ps2_action_queue_view_t *view) {
    int eligible = 0;
    if(self == NULL)
        return action_error("invalid func_35F730 action");
    if(target != NULL) {
        if(self->owner == NULL)
            return action_error("missing func_35F730 action owner");
        if(target->owner == self->owner->owner) {
            if(target->master == NULL || self->owner->master == NULL)
                return action_error("missing func_35F730 master");
            eligible = target->master->id == self->owner->master->fD8;
        }
    }
    if(eligible)
        return ps2_func_364B60(self, target, x, y, z, view);
    self->x = x; self->y = y; self->z = z;
    if(action_order_target(self, NULL, 0) < 0)
        return -1;
    if(self->owner == NULL || self->owner->owner == NULL ||
       self->owner->owner->registry == NULL || self->owner->owner->registry->map == NULL)
        return action_error("missing func_35F730 owner map");
    const ps2_scn_map_t *map = self->owner->owner->registry->map;
    int state = x <= 2.0f || y <= 2.0f ||
                !(x < (float)map->width - 2.0f) || !(y < (float)map->height - 2.0f)
                    ? 4 : 0xB;
    return action_order_state(self, state, view) < 0 ? -1 : 1;
}

int ps2_func_360E50(ps2_action_state_t *self, ps2_object_t *target,
                    float x, float y, float z, const ps2_action_queue_view_t *view) {
    (void)target;
    if(self == NULL)
        return action_error("invalid func_360E50 action");
    self->x = x; self->y = y; self->z = z;
    if(action_order_target(self, NULL, 0) < 0 ||
       action_order_state(self, 0xB, view) < 0)
        return -1;
    return 1;
}

int ps2_func_362A30(ps2_action_state_t *self, ps2_object_t *target,
                    float x, float y, float z, const ps2_action_queue_view_t *view) {
    int eligible;
    if(self == NULL || self->owner == NULL)
        return action_error("invalid func_362A30 action/owner");
    if(target != NULL && target->owner == self->owner->owner && target->master == NULL)
        return action_error("missing func_362A30 target master");
    eligible = target != NULL && target->owner == self->owner->owner &&
                (target->master->id == 0x6D ||
                 target->master->id == action_carried_target_id(self->owner->carried_resource)) &&
                !(self->owner->carried_amount <= 0.0f);
    if(eligible) {
        if(target == self->secondary && self->f0C == 8)
            return 1;
        if(action_order_target(self, NULL, 0) < 0)
            return -1;
        self->x = self->y = self->z = -1.0f;
        if(action_order_target(self, target, 1) < 0 ||
           action_order_state(self, 8, view) < 0)
            return -1;
    } else {
        self->x = x; self->y = y; self->z = z;
        if(action_order_target(self, NULL, 0) < 0 ||
           action_order_state(self, 0xF, view) < 0)
            return -1;
    }
    return 1;
}

int ps2_func_3473D0(ps2_action_state_t *self, ps2_object_t *target,
                    float x, float y, float z, const ps2_action_queue_view_t *view) {
    if(self == NULL)
        return action_error("invalid func_3473D0 action");
    switch(self->kind) {
        case 5: return ps2_func_34DE00(self, target, x, y, z, view);
        case 0xC: return ps2_func_350C90(self, target, x, y, z, view);
        case 0x6B: return ps2_func_352080(self, target, x, y, z, view);
        case 0x65: return ps2_func_353470(self, target, x, y, z, view);
        case 0x87: return ps2_func_354560(self, target, x, y, z, view);
        case 0x7A: return ps2_func_3590E0(self, target, x, y, z, view);
        case 0x6E: return ps2_func_35C410(self, target, x, y, z, view);
        case 0x88: return ps2_func_35D5D0(self, target, x, y, z, view);
        case 0x84: return ps2_func_35ED10(self, target, x, y, z, view);
        case 0x83: return ps2_func_35F730(self, target, x, y, z, view);
        case 0x6A: return ps2_func_360E50(self, target, x, y, z, view);
        case 0x95: return ps2_func_362A30(self, target, x, y, z, view);
        case 0x6F: return ps2_func_364B60(self, target, x, y, z, view);
        case 1: case 3: case 4: case 8: case 9: case 0xD: case 0x15:
        case 0x66: case 0x67: case 0x68: case 0x69: case 0x6C:
        case 0x78: case 0x79: case 0x7B: case 0x7C: case 0x7D:
        case 0x85: case 0x86:
            return ps2_func_13BD40(self, target, x, y, x, view);
        default: return 0;
    }
}

int ps2_func_34FC50(ps2_action_state_t *self, int32_t mode,
                    const ps2_action_queue_view_t *view) {
    float distance, speed;
    (void)mode;
    if(self == NULL)
        return action_error("invalid func_34FC50 action");
    if(ps2_func_2690D0(self->owner, self->target, &distance) < 0)
        return -1;
    if(distance <= 0.01f)
        return action_order_state(self, 1, view) < 0 ? -1 : 1;
    if(self->owner->vtable == NULL || self->owner->vtable->speed == NULL)
        return action_error("missing func_34FC50 owner vt+114");
    if(self->owner->vtable->speed(self->owner, &speed) < 0)
        return -1;
    return action_order_state(self, speed == 0.0f ? 0xD : 3, view) < 0 ? -1 : 1;
}

int ps2_func_34FD10(ps2_action_state_t *self, int32_t state,
                    const ps2_action_queue_view_t *view) {
    const struct ps2_graphic *graphic;
    if(self == NULL)
        return action_error("invalid func_34FD10 action");
    self->f0C = (uint8_t)state;
    state = self->f0C;
    if(state == 4) {
        graphic = self->graphic;
    } else if((state == 1 || state == 0xD || state == 0xE) && self->f3C == 0) {
        if(self->owner == NULL || self->owner->master == NULL)
            return action_error("missing func_34FD10 owner master");
        graphic = self->owner->master->standing_graphic;
    } else {
        return 1;
    }
    if(self->owner == NULL || self->owner->vtable == NULL ||
       self->owner->vtable->set_graphic == NULL)
        return action_error("missing func_34FD10 owner vt+4C");
    if(self->owner->vtable->set_graphic(self->owner, view != NULL ? view->graphics : NULL,
                                       graphic) < 0)
        return -1;
    if(state == 4) {
        if(self->methods == NULL || self->methods->update_30 == NULL)
            return action_error("missing func_34FD10 action vt+30");
        if(self->methods->update_30(self, view) < 0)
            return -1;
    }
    return 1;
}

int ps2_func_34FBD0(ps2_action_state_t *self, const ps2_action_queue_view_t *view) {
    if(self == NULL || self->owner == NULL)
        return action_error("invalid func_34FBD0 action/owner");
    if(self->owner->vtable == NULL || self->owner->vtable->stop_motion == NULL)
        return action_error("missing func_34FBD0 owner vt+274");
    if(self->owner->vtable->stop_motion(self->owner, view != NULL ? view->paths : NULL) < 0)
        return -1;
    return ps2_func_13B820(self, view);
}

int ps2_func_350440(const ps2_action_state_t *self) {
    float distance;
    if(self == NULL)
        return action_error("invalid func_350440 action");
    if(self->target != NULL) {
        if(ps2_func_2690D0(self->owner, self->target, &distance) < 0)
            return -1;
    } else if(ps2_func_269190(self->owner, self->x, self->y, self->z, &distance) < 0) {
        return -1;
    }
    return distance <= self->f44 ? 1 : 0;
}

ps2_action_node_t *ps2_func_138AE0(ps2_action_node_pool_t *nodes) {
    if(nodes == NULL) {
        action_error("missing func_138AE0 node pool");
        return NULL;
    }
    for(int32_t i = 0; i < 1000; ++i) {
        ps2_action_node_t *node = &nodes->nodes[i];
        if(node->action == NULL) {
            node->action = NULL;
            node->next = NULL;
            return node;
        }
    }
    return NULL;
}

int ps2_func_139430(ps2_object_action_list_t *list, ps2_action_state_t *action,
                    const ps2_action_queue_view_t *view) {
    ps2_action_node_t *node;
    if(list == NULL || list->owner == NULL || action == NULL || view == NULL)
        return action_error("invalid func_139430 list/owner/action");
    if(list->owner->state >= 3) {
        if(ps2_func_366AF0(view->actions, action) < 0)
            return -1;
        if(action->methods == NULL || action->methods->cleanup == NULL)
            return action_error("missing func_139430 action vt+68");
        return action->methods->cleanup(action, view);
    }
    node = ps2_func_138AE0(view->nodes);
    if(node == NULL)
        return action_error("func_139430 node scan exhausted");
    node->action = action;
    node->next = list->head;
    list->head = node;
    if(action->methods == NULL || action->methods->begin == NULL)
        return action_error("missing func_139430 action vt+24");
    return action->methods->begin(action, 1, view);
}

int ps2_func_139620(ps2_object_action_list_t *self, ps2_action_state_t **out,
                    const ps2_action_queue_view_t *view) {
    ps2_action_node_t *node;
    ps2_action_state_t *next;
    if(self == NULL || self->owner == NULL || out == NULL || view == NULL)
        return action_error("invalid func_139620 action list");
    *out = NULL;
    if((node = self->head) == NULL)
        return 1;
    self->head = node->next;
    *out = node->action;
    if(ps2_func_138B50(view->nodes, node) < 0)
        return -1;
    if(self->head == NULL || self->owner->state >= 3)
        return 1;
    next = self->head->action;
    if(next == NULL || next->methods == NULL || next->methods->begin == NULL)
        return action_error("missing func_139620 next action vt+24");
    return next->methods->begin(next, 0, view) < 0 ? -1 : 1;
}

int ps2_func_1396A0(ps2_object_action_list_t *self, ps2_action_state_t *action,
                    const ps2_action_queue_view_t *view) {
    ps2_action_node_t *node;
    if(self == NULL || self->owner == NULL || action == NULL || view == NULL)
        return action_error("invalid func_1396A0 action list");
    if(self->owner->state >= 3) {
        if(ps2_func_366AF0(view->actions, action) < 0)
            return -1;
        if(action->methods == NULL || action->methods->cleanup == NULL)
            return action_error("missing func_1396A0 action vt+68");
        return action->methods->cleanup(action, view) < 0 ? -1 : 1;
    }
    if((node = ps2_func_138AE0(view->nodes)) == NULL)
        return action_error("func_1396A0 node scan exhausted");
    node->action = action;
    node->next = self->head;
    self->head = node;
    return 1;
}

int ps2_func_13A9D0(ps2_object_t *self, ps2_action_state_t *action,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL)
        return action_error("invalid func_13A9D0 object");
    if(ps2_func_138D10(self->fCC, view) < 0)
        return -1;
    return action != NULL ? ps2_func_139430(self->fCC, action, view) : 1;
}

int ps2_func_13A0A0(ps2_object_t *self, ps2_object_t *target, float x, float y, float z,
                    const ps2_action_queue_view_t *view) {
    ps2_action_state_t *action;
    ps2_behavior_slot_t *behavior;
    int handled;
    if(self == NULL || view == NULL)
        return action_error("invalid func_13A0A0 object/view");
    if(target == self)
        return 0;
    handled = ps2_func_1397E0(self->fCC, target, x, y, z, view);
    if(handled < 0)
        return -1;
    if(handled != 0)
        return 1;
    action = ps2_func_366C30(view->actions);
    if(action != NULL) {
        int status = target != NULL
            ? ps2_func_34FB10(action, self, target, NULL, 0.0f, view)
            : ps2_func_34FA60(action, self, NULL, x, y, z, 0.0f, view);
        if(status < 0)
            return -1;
    }
    behavior = self->fC8;
    if(behavior != NULL) {
        if(behavior->state == NULL)
            return action_error("missing func_13A0A0 behavior state");
        ps2_func_147180(behavior->state, 0x2C6);
        ps2_func_1471B0(behavior->state, 0x262);
        if(target != NULL) {
            if(target->master == NULL)
                return action_error("missing func_13A0A0 target master");
            ps2_func_14BD90(behavior->state, target->id, target->master->unit_class, x, y, z);
        } else {
            ps2_func_14BD90(behavior->state, -1, -1, x, y, z);
        }
    }
    if(action != NULL) {
        if(self->vtable == NULL || self->vtable->queue_action == NULL)
            return action_error("missing func_13A0A0 object vt+310");
        if(self->vtable->queue_action(self, action, view) < 0)
            return -1;
    }
    ++self->fC5;
    return 0;
}

int ps2_func_279430(ps2_object_t *self, ps2_object_t *target, float x, float y, float z,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL)
        return action_error("invalid func_279430 object");
    if(ps2_func_26AD60(self, 0x400) < 0)
        return -1;
    return ps2_func_13A0A0(self, target, x, y, z, view);
}

int ps2_func_13BD10(const ps2_action_state_t *self, int16_t *kind) {
    if(self == NULL || kind == NULL)
        return action_error("missing func_13BD10 original action");
    *kind = self->kind;
    return 1;
}

int ps2_func_13BD50(ps2_action_state_t *self, ps2_object_t *target, float x, float y, float z) {
    (void)self; (void)target; (void)x; (void)y; (void)z;
    return 0;
}

int ps2_func_13C470(const ps2_action_state_t *self, ps2_object_t **target) {
    if(self == NULL || target == NULL)
        return action_error("missing func_13C470 original action");
    *target = NULL;
    if(self->target_id < 0)
        return 1;
    if(self->owner == NULL || self->owner->owner == NULL || self->owner->owner->registry == NULL)
        return action_error("missing func_13C470 original owner world");
    *target = ps2_func_332E60(self->owner->owner->registry, self->target_id);
    return 1;
}

static ps2_action_state_t *action_head(const ps2_object_action_list_t *list, const char *where) {
    if(list->head->action == NULL)
        action_error(where);
    return list->head->action;
}

int ps2_func_1398F0(const ps2_object_action_list_t *self, const ps2_object_task_t **command) {
    ps2_action_state_t *action;
    if(self == NULL || command == NULL)
        return action_error("missing func_1398F0 original action list");
    *command = NULL;
    if(self->head == NULL)
        return 1;
    if((action = action_head(self, "missing func_1398F0 original head action")) == NULL)
        return -1;
    *command = action->command;
    return 1;
}

int ps2_func_139820(const ps2_object_action_list_t *self, ps2_object_t *target,
                    float x, float y, float z) {
    ps2_action_state_t *action;
    if(self == NULL)
        return action_error("missing func_139820 original action list");
    if(self->head == NULL)
        return 0;
    if((action = action_head(self, "missing func_139820 original head action")) == NULL)
        return -1;
    if(action->methods == NULL || action->methods->retarget == NULL)
        return action_error("unbound func_139820 head action vt+3C");
    return action->methods->retarget(action, target, x, y, z);
}

int ps2_func_139720(const ps2_object_action_list_t *self) {
    if(self == NULL)
        return action_error("missing func_139720 original action list");
    return self->head != NULL;
}

int ps2_func_366E20(ps2_object_action_list_t *self, const ps2_object_task_t *task,
                    ps2_object_t *target, float x, float y, float z,
                    const ps2_action_queue_view_t *view, ps2_action_state_t **result) {
    int (*create)(ps2_object_action_list_t *, const ps2_object_task_t *, ps2_object_t *,
                  float, float, float, const ps2_action_queue_view_t *, ps2_action_state_t **);
    if(self == NULL || result == NULL)
        return action_error("missing func_366E20 original action list");
    *result = NULL;
    switch((int8_t)self->kind) {
    case 1:
        create = view != NULL ? view->create_rge_task_action : NULL;
        break;
    case 2:
        create = view != NULL ? view->create_tribe_task_action : NULL;
        break;
    default:
        return 0;
    }
    if(create == NULL)
        return action_error("unbound func_366E20 actual task-action factory");
    return create(self, task, target, x, y, z, view, result);
}

static int order_kind(ps2_action_state_t *action, int16_t *kind) {
    if(action->methods == NULL || action->methods->kind_of == NULL)
        return action_error("unbound func_13A280 action vt+20");
    return action->methods->kind_of(action, kind);
}

static ps2_action_state_t *order_head(const ps2_object_t *self) {
    ps2_action_state_t *action;
    if(self->fCC == NULL)
        return action_error("missing func_13A280 original action list"), NULL;
    action = ps2_func_139860(self->fCC);
    if(action == NULL)
        action_error("missing func_13A280 original head action");
    return action;
}

static int order_set(ps2_object_t *self, int16_t kind, ps2_object_t *target,
                     float x, float y, float z, const ps2_action_queue_view_t *view) {
    if(self->vtable == NULL || self->vtable->set_order == NULL)
        return action_error("unbound func_13A280 object vt+31C");
    return self->vtable->set_order(self, kind, target, x, y, z, view);
}

static int order_select(const ps2_object_master_t *list_master, ps2_object_t *self,
                        ps2_object_t *target, int32_t kind, float x, float y,
                        const ps2_action_queue_view_t *view, ps2_object_task_t **task) {
    const ps2_object_task_list_t *list = list_master->tasks;
    if(list == NULL || list->methods == NULL || list->methods->select == NULL)
        return action_error("unbound func_13A280 master task-list vt+0C");
    return list->methods->select(list, self, self->master, target, kind, 0, x, y,
                                 view != NULL ? view->terrain : NULL, task);
}

int ps2_func_13AE00(ps2_object_t *self, ps2_object_t *target, float x, float y,
                    const ps2_action_queue_view_t *view, ps2_object_task_t **task) {
    if(task == NULL)
        return action_error("missing func_13AE00 task output");
    *task = NULL;
    if(self == NULL || self->master == NULL)
        return action_error("missing func_13AE00 original object/master");
    if(order_select(self->master, self, target, -1, x, y, view, task) < 0)
        return -1;
    if(*task != NULL || self->master->fCE == 0)
        return 1;
    if(self->owner == NULL || (self->owner->master_count != 0 && self->owner->master == NULL))
        return action_error("missing func_13AE00 original owner masters");
    for(size_t i = 0; i < self->owner->master_count; ++i) {
        const ps2_object_master_t *other = self->owner->master[i];
        if(other == NULL || other->unit_class != self->master->unit_class ||
           other->type != self->master->type || other->fCE != self->master->fCE)
            continue;
        if(order_select(other, self, target, -1, x, y, view, task) < 0)
            return -1;
        if(*task != NULL) {
            if(self->vtable == NULL || self->vtable->change_master == NULL)
                return action_error("unbound func_13AE00 object vt+68");
            return self->vtable->change_master(self, other, view) < 0 ? -1 : 1;
        }
    }
    return 1;
}

int ps2_action_find_task(ps2_object_t *self, const ps2_object_master_t *master,
                         ps2_object_t *target, int32_t kind, float x, float y,
                         const ps2_action_queue_view_t *view, ps2_object_task_t **task) {
    *task = NULL;
    if(order_select(master, self, target, kind, x, y, view, task) < 0)
        return -1;
    if(*task == NULL && master->fCE != 0)
        for(size_t i = 0; i < self->owner->master_count && *task == NULL; ++i) {
            const ps2_object_master_t *other = self->owner->master[i];
            if(other == NULL || other->unit_class != master->unit_class ||
               other->type != master->type || other->fCE != master->fCE)
                continue;
            if(order_select(other, self, target, kind, x, y, view, task) < 0)
                return -1;
        }
    return *task != NULL;
}

int ps2_func_139EA0(ps2_object_t *self, ps2_object_t *target, float x, float y,
                    const ps2_action_queue_view_t *view,
                    int (*range_124)(ps2_object_t *, float *), int32_t *kind, float *range) {
    ps2_object_task_t *task = NULL;
    *kind = -1;
    *range = 0.0f;
    if(self == NULL || self->master == NULL || self->owner == NULL)
        return action_error("missing func_139EA0 original object/master/owner");
    if(target == self)
        return 1;
    if(ps2_action_find_task(self, self->master, target, -1, x, y, view, &task) < 0)
        return -1;
    if(task == NULL)
        return 1;
    *kind = task->data.f06;
    *range = task->data.f24;
    if(*kind == 0x68) {
        if(target == NULL || target->master == NULL || self->owner->resources == NULL ||
           self->owner->resource_count <= 28)
            return action_error("missing func_139EA0 original target/resources");
        *range = 1.0f;
        if((target->master->unit_class != 3 && target->master->unit_class != 0x34) ||
           self->owner->resources[28] > 1.0f)
            return range_124(self, range) < 0 ? -1 : 1;
    }
    return 1;
}

int ps2_func_13A280(ps2_object_t *self, ps2_object_t *target, int32_t kind,
                    float x, float y, float z, const ps2_action_queue_view_t *view) {
    ps2_object_task_t *task = NULL, *saved;
    const ps2_object_task_t *command;
    ps2_action_state_t *action;
    ps2_object_t *current;
    int16_t action_kind;
    int handled = 0, result;
    if(target == self)
        return 1;
    if(self == NULL || self->master == NULL)
        return action_error("missing func_13A280 original object/master");
    if(order_select(self->master, self, target, kind, x, y, view, &task) < 0)
        return -1;
    if(task == NULL || task->data.f06 == 7) {
        saved = task;
        if(self->master->fCE != 0) {
            for(int32_t i = 0;; ++i) {
                const ps2_object_master_t *other;
                if(self->owner == NULL)
                    return action_error("missing func_13A280 original owner");
                if((size_t)i >= self->owner->master_count || i == INT32_MAX)
                    break;
                if(self->owner->master == NULL)
                    return action_error("missing func_13A280 original owner masters");
                other = self->owner->master[i];
                if(other == NULL)
                    continue;
                if(self->master == NULL)
                    return action_error("func_13A280 callback removed original master");
                if(other->unit_class != self->master->unit_class ||
                   other->type != self->master->type || other->fCE != self->master->fCE)
                    continue;
                if(order_select(other, self, target, kind, x, y, view, &task) < 0)
                    return -1;
                if(task != NULL && (saved == NULL || saved->data.f06 != task->data.f06)) {
                    if(self->vtable == NULL || self->vtable->change_master == NULL)
                        return action_error("unbound func_13A280 object vt+68");
                    if(self->vtable->change_master(self, other, view) < 0)
                        return -1;
                    break;
                }
            }
        }
        if(task == NULL)
            task = saved;
    }
    if(task == NULL && (int16_t)kind != -1)
        return 1;
    if(self->fCC == NULL)
        return action_error("missing func_13A280 original action list");
    if(ps2_func_1398F0(self->fCC, &command) < 0)
        return -1;
    if(command != NULL && command == task) {
        result = ps2_func_139820(self->fCC, target, x, y, z);
        if(result < 0)
            return -1;
        if(result) {
            if((action = order_head(self)) == NULL || order_kind(action, &action_kind) < 0 ||
               order_set(self, action_kind, target, x, y, z, view) < 0)
                return -1;
            handled = 1;
        }
    }
    if(self->fCC == NULL)
        return action_error("missing func_13A280 original action list");
    if(ps2_func_139720(self->fCC)) {
        if((action = order_head(self)) == NULL)
            return -1;
        if(action->methods == NULL || action->methods->target_object == NULL)
            return action_error("unbound func_13A280 action vt+54");
        if(action->methods->target_object(action, &current) < 0)
            return -1;
        if(current == target) {
            if((action = order_head(self)) == NULL || order_kind(action, &action_kind) < 0)
                return -1;
            if(action_kind == 9) {
                if((action = order_head(self)) == NULL)
                    return -1;
                if(action->methods == NULL || action->methods->retarget == NULL)
                    return action_error("unbound func_13A280 action vt+3C");
                result = action->methods->retarget(action, target, x, y, z);
                if(result < 0)
                    return -1;
                if(result) {
                    if((action = order_head(self)) == NULL || order_kind(action, &action_kind) < 0 ||
                       order_set(self, action_kind, target, x, y, z, view) < 0)
                        return -1;
                    handled = 1;
                }
            }
        }
    }
    if(handled)
        return 1;
    action = NULL;
    if(task != NULL) {
        if(self->fCC == NULL)
            return action_error("missing func_13A280 original action list");
        if(ps2_func_366E20(self->fCC, task, target, x, y, z, view, &action) < 0)
            return -1;
    }
    if(action != NULL) {
        if(order_kind(action, &action_kind) < 0 ||
           order_set(self, action_kind, target, x, y, z, view) < 0)
            return -1;
        if(self->vtable == NULL || self->vtable->queue_action == NULL)
            return action_error("unbound func_13A280 object vt+310");
        return self->vtable->queue_action(self, action, view) < 0 ? -1 : 1;
    }
    if(self->master == NULL)
        return action_error("func_13A280 callback removed original master");
    if(self->master->speed <= 0.0f)
        return 1;
    if(order_set(self, 1, target, x, y, z, view) < 0)
        return -1;
    if(self->vtable == NULL || self->vtable->default_order == NULL)
        return action_error("unbound func_13A280 object vt+B0");
    return self->vtable->default_order(self, target, x, y, z, view) < 0 ? -1 : 1;
}

static ps2_behavior_state_t *order_state(const ps2_object_t *self) {
    const ps2_behavior_slot_t *slot = self->fC8;
    if(slot->state == NULL)
        action_error("missing order-state fC8 behavior state");
    return slot->state;
}

static int order_position(const ps2_object_t *object, float out[3]) {
    ps2_object_vector_t v;
    if(object->vtable == NULL || object->vtable->get_position == NULL)
        return action_error("unbound order-state object vt+220");
    if(object->vtable->get_position(object, &v) < 0)
        return -1;
    out[0] = v.x; out[1] = v.y; out[2] = v.z;
    return 1;
}

static int order_state_apply(ps2_object_t *self, int16_t code0, int16_t code1, ps2_object_t *target,
                             float x, float y, float z, int repeat_target,
                             const ps2_action_queue_view_t *view) {
    ps2_behavior_state_t *state;
    float origin[3], position[3];
    int16_t id = -1, unit_class = -1;
    if((state = order_state(self)) == NULL)
        return -1;
    ps2_func_147180(state, code0);
    if(self->fC8 == NULL || (state = order_state(self)) == NULL)
        return action_error("missing order-state fC8");
    ps2_func_1471B0(state, code1);
    if(target != NULL) {
        if(target->master == NULL)
            return action_error("missing order-state target master");
        id = (int16_t)target->id;
        unit_class = target->master->unit_class;
    }
    for(int i = 0; i < 1 + repeat_target; ++i) {
        if(self->fC8 == NULL || (state = order_state(self)) == NULL)
            return action_error("missing order-state fC8");
        ps2_func_14BD90(state, id, unit_class, x, y, z);
    }
    if(target == NULL) {
        position[0] = x; position[1] = z; position[2] = y;
    }
    if(order_position(self, origin) < 0 || (target != NULL && order_position(target, position) < 0))
        return -1;
    if(target != NULL)
        id = (int16_t)target->id;
    if(self->fC8 == NULL || (state = order_state(self)) == NULL)
        return action_error("missing order-state fC8");
    if(ps2_func_151490(state, code0, code1, origin, id, position) < 0)
        return -1;
    if(self->fC8 == NULL || (state = order_state(self)) == NULL)
        return action_error("missing order-state fC8");
    return ps2_func_14BEF0(state, view != NULL ? view->behavior_vt5C : NULL) < 0 ? -1 : 1;
}

int ps2_func_13B0B0(ps2_object_t *self, int16_t kind, ps2_object_t *target,
                    float x, float y, float z, const ps2_action_queue_view_t *view) {
    int16_t code0 = -1, code1 = -1;
    if(self == NULL)
        return action_error("missing func_13B0B0 original object");
    if(self->fC8 == NULL)
        return 1;
    switch(kind) {
    case 0x6A: code1 = 0x26A; code0 = 0x2CE; break;
    case 0x69: code1 = 0x25B; code0 = 0x2BF; break;
    case 0x68: code1 = 0x25C; code0 = 0x2C0; break;
    case 0x6F: code1 = 0x267; code0 = 0x2CB; break;
    case 0x0C: code1 = 0x266; code0 = 0x2CA; break;
    case 0x6E: code1 = 0x265; code0 = 0x2C9; break;
    case 0x01: code1 = 0x262; code0 = 0x2C6; break;
    case 0x05: code1 = 0x261; code0 = 0x2C5; break;
    case 0x04: code1 = 0x25D; code0 = 0x2C1; break;
    case 0x03: code1 = 0x269; code0 = 0x2CD; break;
    case 0x65: code1 = 0x25A; code0 = 0x2BE; break;
    case 0x09: code1 = 0x258; code0 = 0x2BC; break;
    default: break;
    }
    return order_state_apply(self, code0, code1, target, x, y, z, 0, view);
}

int ps2_func_279910(ps2_object_t *self, int16_t kind, ps2_object_t *target,
                    float x, float y, float z, const ps2_action_queue_view_t *view) {
    int16_t code0, code1;
    if(self == NULL)
        return action_error("missing func_279910 original object");
    if(self->fC8 == NULL)
        return 1;
    switch(kind) {
    case 0x7A: case 0x84: case 0x87: case 0x88: code1 = 0x277; code0 = 0x2DB; break;
    case 0x95: code1 = 0x278; code0 = 0x2DC; break;
    default: return ps2_func_13B0B0(self, kind, target, x, y, z, view);
    }
    return order_state_apply(self, code0, code1, target, x, y, z, 1, view);
}

int ps2_func_139920(ps2_object_action_list_t *self, const ps2_object_master_t *master,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL)
        return action_error("missing func_139920 action list");
    for(ps2_action_node_t *node = self->head; node != NULL; node = node->next) {
        ps2_action_state_t *action = node->action;
        if(action == NULL || action->methods == NULL || action->methods->upgrade_master == NULL)
            return action_error("unbound func_139920 action vt+48");
        if(action->methods->upgrade_master(action, master, view) < 0)
            return -1;
    }
    return 1;
}

int ps2_func_139980(ps2_object_action_list_t *self, const ps2_object_master_t *master,
                    const ps2_object_task_t *old_task, const ps2_object_task_t *new_task) {
    if(self == NULL)
        return action_error("missing func_139980 action list");
    for(ps2_action_node_t *node = self->head; node != NULL; node = node->next) {
        ps2_action_state_t *action = node->action;
        if(action == NULL || action->methods == NULL ||
           action->methods->upgrade_graphics == NULL)
            return action_error("unbound func_139980 action vt+4C");
        if(action->methods->upgrade_graphics(action, master, old_task, new_task) < 0)
            return -1;
    }
    return 1;
}

static int action_upgrade_object_graphic(ps2_object_t *self, const ps2_graphic_t *graphic,
                                         const ps2_action_queue_view_t *view) {
    if(self->vtable == NULL || self->vtable->set_graphic == NULL)
        return action_error("unbound type upgrade object vt+4C");
    return self->vtable->set_graphic(self, view != NULL && view->master_change != NULL ?
        view->master_change->graphics : NULL, graphic) < 0 ? -1 : 1;
}

int ps2_func_13C0D0(ps2_action_state_t *self, const ps2_object_master_t *master,
                    const ps2_action_queue_view_t *view) {
    const ps2_object_task_t *task = NULL;
    const ps2_graphic_t *graphic = NULL;
    if(self == NULL || master == NULL)
        return action_error("invalid func_13C0D0 action/new master");
    if(self->methods == NULL || self->methods->upgrade_graphics == NULL)
        return action_error("unbound func_13C0D0 action vt+4C");
    if(self->command != NULL && master->tasks != NULL) {
        const ps2_object_task_list_t *list = master->tasks;
        int index = list->count - 1;
        if(list->count > 0 && (list->tasks == NULL || (size_t)list->count > list->capacity))
            return action_error("invalid func_13C0D0 new task list");
        for(; index >= 0; --index) {
            if(list->tasks[index] == NULL)
                return action_error("missing func_13C0D0 new task");
            if(view != NULL && view->task_by_kind
                   ? list->tasks[index]->data.f06 == self->command->data.f06
                   : list->tasks[index]->data.id == self->command->data.id)
                break;
        }
        if(index < 0)
            return 1;
        task = list->tasks[index];
        if(self->owner == NULL)
            return action_error("missing func_13C0D0 owner");
        for(int i = 0; i < 4 && graphic == NULL; ++i)
            if(self->owner->graphic == task->graphics[i])
                graphic = task->graphics[i];
        if(graphic != NULL && action_upgrade_object_graphic(self->owner, graphic, view) < 0)
            return -1;
    }
    if(self->methods->upgrade_graphics(self, master, task != NULL ? self->command : NULL,
                                       task) < 0 ||
       ps2_func_139980(self->children, master, task != NULL ? self->command : NULL, task) < 0)
        return -1;
    if(task != NULL)
        self->command = task;
    return 1;
}

int ps2_func_13ABF0(ps2_object_t *self, const ps2_object_master_t *master,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL)
        return action_error("invalid func_13ABF0 object");
    if(ps2_func_139920(self->fCC, master, view) < 0)
        return -1;
    return ps2_func_1DF2C0(self, master, view != NULL ? view->master_change : NULL);
}

int ps2_func_196A60(ps2_object_t *self, const ps2_object_master_t *master,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || self->master == NULL || master == NULL)
        return action_error("invalid func_196A60 object/current/new master");
    if(self->graphic == self->master->attack_graphic && master->attack_graphic != NULL &&
       action_upgrade_object_graphic(self, master->attack_graphic, view) < 0)
        return -1;
    return ps2_func_13ABF0(self, master, view);
}

int ps2_func_2738A0(ps2_object_t *self, const ps2_object_master_t *master,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || self->master == NULL || master == NULL)
        return action_error("invalid func_2738A0 object/current/new master");
    if(self->master->f164 != NULL) {
        int count = ps2_func_268530(self);
        if(count < 0)
            return -1;
        if(count > 0) {
            const ps2_sprite_creation_view_t *sprites =
                view != NULL && view->master_change != NULL ? view->master_change->sprites : NULL;
            const ps2_object_master_t *old = self->master;
            int result;
            if(sprites == NULL || self->sprites == NULL)
                return action_error("missing func_2738A0 sprite services");
            if(ps2_func_1827B0(self->sprites, sprites->nodes, old->f164) < 0)
                return -1;
            self->master = master;
            result = ps2_func_182610(self->sprites, sprites, master->f164, 90, 0, 0, 0);
            self->master = old;
            if(result < 0)
                return -1;
        }
    }
    if(self->master->unit_class == 0x2F && master->unit_class != 0x2F && self->fC8 != NULL &&
       ps2_func_14C7F0(((ps2_behavior_slot_t *)self->fC8)->state, 0, view != NULL ? view->behavior_vt5C : NULL) < 0)
        return -1;
    return ps2_func_196A60(self, master, view);
}

int ps2_func_26EDF0(ps2_object_t *self, const ps2_object_master_t *master,
                    const ps2_action_queue_view_t *view) {
    if(self == NULL || self->master == NULL || master == NULL)
        return action_error("invalid func_26EDF0 object/current/new master");
    if(self->graphic == self->master->construction_graphic &&
       action_upgrade_object_graphic(self, master->construction_graphic, view) < 0)
        return -1;
    if(ps2_func_2738A0(self, master, view) < 0)
        return -1;
    if(self->master->f1B0 != 0)
        return ps2_func_26E560(self, view != NULL ? view->neighbors : NULL, 1) < 0 ? -1 : 1;
    return 1;
}
