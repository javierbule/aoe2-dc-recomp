#include "ps2_action.h"
#include "ps2_action_move.h"
#include "ps2_action_dispatch.h"
#include "ps2_action_core_a.h"
#include "ps2_action_core_b.h"
#include "ps2_action_gather.h"
#include "ps2_action_missile.h"
#include "ps2_action_build.h"
#include "ps2_action_k3.h"
#include "ps2_action_k67.h"
#include "ps2_action_k6A.h"
#include "ps2_action_k6E.h"
#include "ps2_action_k7A.h"
#include "ps2_action_k7C.h"
#include "ps2_action_k87.h"
#include "ps2_action_factory.h"
#include "ps2_object_update.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static ps2_action_pool_t actions;
static ps2_action_node_pool_t nodes;
static ps2_object_action_pool_t lists;
static ps2_object_registry_t world;
static ps2_object_player_t player;
static ps2_object_master_t master;
static ps2_object_t objects[4];
static const ps2_action_methods_t base_methods = {
    .set_target = ps2_func_13BF50, .set_secondary = ps2_func_13C010,
    .cleanup = ps2_func_13B820, .begin = ps2_func_13BD20,
    .query_38 = ps2_func_13BD40, .set_state = ps2_func_13BD80,
    .update_30 = ps2_func_13BE90, .update_2C = ps2_func_13BE10
};
static const ps2_object_vtable_t object_methods = {
    .add_reference = ps2_func_269030, .remove_reference = ps2_func_269060,
    .set_state = ps2_func_268200, .visibility_teardown = ps2_func_267EB0
};
static const ps2_action_queue_view_t view = {
    .actions = &actions, .nodes = &nodes, .lists = &lists,
    .update_list_18 = ps2_func_139370
};

static void reset(void) {
    memset(&actions, 0, sizeof(actions));
    memset(&nodes, 0, sizeof(nodes));
    memset(&lists, 0, sizeof(lists));
    memset(&player, 0, sizeof(player));
    memset(&master, 0, sizeof(master));
    memset(objects, 0, sizeof(objects));
    ps2_object_registry_init(&world);
    player.registry = &world;
    for(int i = 0; i < 4; ++i) {
        objects[i].vtable = &object_methods;
        objects[i].master = &master;
        objects[i].owner = &player;
        objects[i].id = (int16_t)i;
        objects[i].state = 2;
        objects[i].flags = 3;
        objects[i].hitpoints = 10.0f;
        world.objects[i] = &objects[i];
    }
}

static ps2_action_node_t *queued(int node, int action, ps2_object_action_list_t *list) {
    ps2_action_state_t *state = &actions.actions[action];
    *state = (ps2_action_state_t){
        .methods = &base_methods, .kind = 9, .owner = &objects[0],
        .target_id = -1, .secondary_id = -1, .pool_flag = 1
    };
    nodes.nodes[node] = (ps2_action_node_t){ state, list->head };
    list->head = &nodes.nodes[node];
    list->owner = &objects[0];
    return list->head;
}

static void check_allocation(void) {
    reset();
    for(int i = 0; i < PS2_ACTION_COUNT; ++i)
        actions.actions[i].pool_flag = 255;
    actions.actions[999].pool_flag = 0;
    actions.actions[999].owner = &objects[2];
    actions.actions[999].kind = 731;
    assert(ps2_func_366C30(&actions) == &actions.actions[999]);
    /* Nothing is left of the previous owner: a saved game must not carry it. */
    assert(actions.actions[999].owner == NULL && actions.actions[999].kind == 0 &&
           actions.actions[999].pool_flag == 1);
    assert(ps2_func_366AA0(&actions) == -1 && ps2_func_366B70(&actions) == NULL);
    assert(ps2_func_366AF0(&actions, &actions.actions[17]) == 1);
    assert(ps2_func_366AF0(&actions, &actions.actions[3]) == 1);
    assert(ps2_func_366AA0(&actions) == 3);
    assert(ps2_func_366B70(&actions) == &actions.actions[17]);
    assert(ps2_func_366C30(&actions) == NULL);
    assert(ps2_func_366B70(NULL) == NULL);
}

static void check_references(void) {
    ps2_action_state_t *state;
    reset();
    state = &actions.actions[0];
    state->owner = &objects[0];
    state->kind = 9;
    assert(ps2_func_13BF50(state, &objects[1]) == 1);
    assert(state->target_id == 1 && objects[1].f3A == 1 && objects[1].flags == 0);
    state->target_id = 2;
    objects[2].f3A = 1;
    objects[2].flags = 0;
    assert(ps2_func_13BF50(state, NULL) == 1);
    assert(objects[1].f3A == 1 && objects[2].f3A == 0 && objects[2].flags == 3);
    assert(state->target == NULL && state->target_id == -1);
    state->target_id = 777;
    assert(ps2_func_13BF50(state, NULL) == 1 && state->target_id == 777);
    assert(ps2_func_13C010(state, &objects[3]) == 1);
    assert(ps2_func_13C010(state, &objects[3]) == 1 && objects[3].f3A == 1);
    assert(ps2_func_13C010(state, NULL) == 1 && objects[3].f3A == 0);

    objects[1].f3A = 249;
    assert(ps2_func_269030(&objects[1], NULL, -1, -1) == 1);
    assert(objects[1].f3A == 250);
    assert(ps2_func_269030(&objects[1], NULL, 0, 0) == 1);
    assert(objects[1].f3A == 250);
    objects[1].f3A = 255;
    assert(ps2_func_269030(&objects[1], NULL, 0, 0) == 1);
    assert(objects[1].f3A == 255);
    objects[1].f3A = 1;
    objects[1].hitpoints = NAN;
    assert(ps2_func_269060(&objects[1], NULL) == 1 && objects[1].flags == 3);
    objects[1].flags = 0;
    objects[1].hitpoints = -1.0f;
    assert(ps2_func_269060(&objects[1], NULL) == 1 && objects[1].flags == 0);
}

static void check_nested_queue(void) {
    ps2_object_action_list_t *list, *children;
    ps2_action_node_t *first, *second, *child;
    reset();
    list = &lists.lists[0];
    children = &lists.lists[4199];
    list->kind = 2;
    children->kind = 2;
    second = queued(4199, 999, list);
    first = queued(0, 0, list);
    child = queued(2100, 500, children);
    first->action->children = children;
    assert(ps2_func_13BF50(first->action, &objects[1]) == 1);
    assert(ps2_func_13C010(child->action, &objects[1]) == 1);
    assert(objects[1].f3A == 2);
    assert(ps2_func_139580(list, &view) == 1);
    assert(list->head == second && list->kind == 2 && list->owner == &objects[0]);
    assert(first->action == NULL && first->next == second);
    assert(child->action == NULL && child->next == NULL);
    assert(children->head == NULL && children->owner == NULL && children->kind == 0);
    assert(actions.actions[0].children == NULL && actions.actions[0].pool_flag == 0);
    assert(actions.actions[500].pool_flag == 0 && actions.actions[999].pool_flag == 1);
    assert(objects[1].f3A == 0 && objects[1].flags == 3);
    objects[0].fCC = list;
    assert(ps2_func_139E10(&objects[0], &view) == 1);
    assert(objects[0].state == 7 && objects[0].hitpoints == 0);
    assert(list->head == NULL && list->owner == &objects[0] && list->kind == 2);
    assert(second->action == NULL && actions.actions[999].pool_flag == 0);
}

static void check_partial_errors(void) {
    ps2_object_action_list_t *list;
    ps2_action_node_t *node;
    ps2_action_methods_t incomplete = base_methods;
    ps2_action_state_t foreign = { 0 };
    reset();
    list = &lists.lists[0];
    node = queued(0, 0, list);
    incomplete.set_secondary = NULL;
    node->action->methods = &incomplete;
    assert(ps2_func_13BF50(node->action, &objects[1]) == 1);
    assert(ps2_func_139580(list, &view) == -1);
    assert(list->head == NULL && actions.actions[0].pool_flag == 0);
    assert(node->action == &actions.actions[0] && objects[1].f3A == 0);
    assert(ps2_func_138D10(list, NULL) == 1);
    assert(ps2_func_138B50(&nodes, nodes.nodes + PS2_ACTION_NODE_COUNT) == -1);
    assert(ps2_func_366AF0(&actions, actions.actions + PS2_ACTION_COUNT) == -1);
    assert(ps2_func_3669F0(&lists, lists.lists + PS2_OBJECT_ACTION_LIST_COUNT) == -1);
    assert(ps2_func_366AF0(&actions, &foreign) == 0);

    reset();
    node = queued(0, 0, &lists.lists[0]);
    incomplete = base_methods;
    incomplete.begin = NULL;
    node->action->methods = &incomplete;
    queued(1, 1, &lists.lists[0]);
    assert(ps2_func_139580(&lists.lists[0], &view) == -1);
    assert(nodes.nodes[1].action == NULL && lists.lists[0].head == node);
}

static void check_building_retirement(void) {
    ps2_object_footprint_list_t footprints;
    ps2_object_vtable_t methods = object_methods;
    float resources[8] = {0};
    uint32_t cell = 0x1234;
    methods.remove_storage = ps2_func_26C1F0;
    methods.set_resource = ps2_func_268F40;
    reset();
    player.vtable = &ps2_rge_object_player_vtable;
    player.resources = resources;
    player.resource_count = 8;
    player.footprints = &footprints;
    assert(ps2_func_1ECBD0(&footprints, &player) == 1);
    for(int i = 0; i < 2; ++i)
        assert(ps2_func_1ECBF0(&footprints, &objects[i], &cell) == 1);
    objects[0].vtable = &methods;
    objects[0].flags = 0x8003;
    objects[0].fCC = &lists.lists[0];
    objects[0].carried_resource = 4;
    objects[0].carried_amount = 2.25f;
    master.storage[0] = (ps2_object_storage_t){.id = 5, .amount = 3.5f, .mode = 4};
    queued(0, 0, objects[0].fCC);
    assert(ps2_func_26C360(&objects[0], &view) == 1);
    assert(resources[4] == -2.25f && resources[5] == -3.5f);
    assert(objects[0].carried_resource == -1 && objects[0].carried_amount == 0.0f);
    assert(objects[0].state == 7 && objects[0].hitpoints == 0.0f && objects[0].flags == 0);
    assert(nodes.nodes[0].action == NULL && lists.lists[0].head == NULL);
    assert(footprints.count == 1 && footprints.objects[0] == &objects[1]);

    objects[0].state = 1;
    objects[0].carried_resource = 4;
    objects[0].carried_amount = 5.0f;
    methods.remove_storage = NULL;
    assert(ps2_func_26C360(&objects[0], NULL) == 1);
    assert(resources[4] == -2.25f && resources[5] == -3.5f);
    assert(objects[0].carried_resource == 4 && footprints.count == 1);

    methods.remove_storage = ps2_func_26C1F0;
    objects[0].state = 2;
    objects[0].flags = 0x8003;
    objects[0].fCC = NULL;
    assert(ps2_func_1ECBF0(&footprints, &objects[0], &cell) == 1);
    assert(ps2_func_26C360(&objects[0], NULL) == -1);
    assert(resources[4] == -7.25f && resources[5] == -7.0f);
    assert(objects[0].carried_resource == -1 && objects[0].state == 2);
    assert(objects[0].flags == 0x8003 && footprints.count == 2);
}

static void check_unit_order(void) {
    static const ps2_action_methods_t pooled = {
        .set_target = ps2_func_13BF50, .set_secondary = ps2_func_13C010,
        .cleanup = ps2_func_13B820, .begin = ps2_func_13BD20,
        .create_children = ps2_func_13BAD0, .query_38 = ps2_func_13BD40
    };
    static const ps2_object_vtable_t unit_methods = {
        .add_reference = ps2_func_269030, .queue_action = ps2_func_13A9D0
    };
    static ps2_behavior_state_t behavior;
    static ps2_behavior_slot_t slot;
    ps2_action_state_t *action;
    reset();
    for(int i = 0; i < PS2_ACTION_COUNT; ++i)
        actions.actions[i].methods = &pooled;
    objects[0].vtable = &unit_methods;
    objects[1].vtable = &unit_methods;
    objects[1].flags = 0;
    objects[1].x = 4.0f; objects[1].y = 5.0f; objects[1].z = 6.0f;
    master.unit_class = 19;
    lists.lists[0].kind = 1;
    lists.lists[0].owner = &objects[0];
    objects[0].fCC = &lists.lists[0];
    queued(3, 7, &lists.lists[0])->action->methods = &pooled;
    memset(&behavior, 0, sizeof(behavior));
    behavior.f44[0] = 11;
    slot.state = &behavior;
    objects[0].fC8 = &slot;
    assert(ps2_func_13A0A0(&objects[0], &objects[0], 1.0f, 2.0f, 3.0f, &view) == 0 &&
           objects[0].fC5 == 0);
    assert(ps2_func_279430(&objects[0], &objects[1], 1.0f, 2.0f, 3.0f, &view) == 0);
    /* The old head was cleaned up by vt+310 and slot0 holds the new order. */
    action = &actions.actions[0];
    assert(actions.actions[7].pool_flag == 0 && nodes.nodes[3].action == NULL);
    assert(lists.lists[0].head == &nodes.nodes[0] && nodes.nodes[0].action == action);
    assert(action->kind == 1 && action->owner == &objects[0] && action->target == &objects[1] &&
           action->target_id == 1 && action->x == 4.0f && action->z == 6.0f &&
           action->f44 == 0.0f && action->children == &lists.lists[1]);
    assert(objects[1].f3A == 1 && objects[0].fC5 == 1 && (objects[0].flags & 0x400) == 0);
    assert(behavior.f60[0] == 11 && behavior.f44[0] == 0x2C6 && behavior.f44[2] == 0x262 &&
           behavior.f44[3] == 1 && behavior.f44[4] == 19 && behavior.f50[2] == 3.0f);
}

static void check_target_dispatch(void) {
    ps2_action_state_t *action;
    ps2_object_t *resolved;
    ps2_object_vtable_t incomplete = object_methods;
    reset();
    action = &actions.actions[0];
    action->owner = &objects[0];
    action->kind = 0x65;
    assert(ps2_func_13BF50(action, &objects[1]) == 1);
    master.type = 80;
    objects[1].f130 = &objects[3];
    objects[3].f119 = 0;
    action->f54 = 1;
    assert(ps2_func_347BD0(action, &world, &resolved) == 1 && resolved == &objects[3]);
    assert(ps2_func_346830(action, &objects[1], NULL) == 1 &&
           action->f54 == 1 && objects[3].f119 == 0);
    assert(ps2_func_346830(action, &objects[2], NULL) == -1 &&
           action->target == &objects[1] && action->f54 == 1);
    assert(ps2_func_346830(action, &objects[2], &world) == 1 &&
           objects[3].f119 == 255 && action->f54 == 0 &&
           objects[1].f3A == 0 && objects[2].f3A == 1);

    action->kind = 0x6A;
    action->f54 = 9;
    objects[2].f119 = 7;
    world.objects[2] = &objects[1];
    assert(ps2_func_3611F0(action, &world, &resolved) == 1 && resolved == NULL);
    assert(ps2_func_346830(action, NULL, &world) == 1 &&
           action->f54 == 0 && objects[2].f119 == 7 && action->target == NULL);
    world.objects[2] = &objects[2];

    action->kind = 9;
    objects[0].fF8 = 99;
    incomplete.add_reference = NULL;
    objects[1].vtable = &incomplete;
    assert(ps2_func_346830(action, &objects[1], &world) == -1 &&
           objects[0].fF8 == 0 && action->target == &objects[1]);
    objects[1].vtable = &object_methods;
    action->kind = 0x6E;
    action->f64 = 88; action->f74 = 19;
    action->f6C = 2.0f; action->f70 = 3.0f;
    assert(ps2_func_346830(action, &objects[1], &world) == 1 &&
           action->f64 == 0 && action->f74 == 0 &&
           action->f6C == -1.0f && action->f70 == -1.0f);
    action->kind = 2;
    assert(ps2_func_346830(action, NULL, NULL) == 1 && action->target == &objects[1]);
    action->kind = -1;
    assert(ps2_func_346830(action, NULL, NULL) == 1 && action->target == &objects[1]);
}

static void check_order_reuse(void) {
    ps2_action_methods_t methods = base_methods;
    ps2_action_state_t *action;
    ps2_action_node_t *head;
    reset();
    methods.query_38 = ps2_func_3473D0;
    objects[0].fCC = &lists.lists[0];
    head = queued(3, 7, objects[0].fCC);
    action = head->action;
    action->methods = &methods;
    action->kind = 0x88;
    master.id = 0x68;
    assert(ps2_func_13A0A0(&objects[0], &objects[1], 2.0f, 3.0f, 4.0f, &view) == 1);
    assert(action->target == &objects[1] && action->target_id == 1 && action->f0C == 4);
    assert(objects[0].fC5 == 0 && objects[0].fCC->head == head &&
           nodes.nodes[0].action == NULL && actions.actions[0].pool_flag == 0);

    action->kind = 0xC;
    action->secondary_id = 777;
    assert(ps2_func_13A0A0(&objects[0], NULL, -0.0f, 5.5f, 91.0f, &view) == 1);
    assert(action->secondary_id == 0 && signbit(action->x) &&
           action->y == 5.5f && action->z == 91.0f && action->f0C == 0xB);
    assert(action->target == &objects[1] && objects[1].f3A == 1 &&
           objects[0].fC5 == 0 && objects[0].fCC->head == head);
    methods.set_state = NULL;
    assert(ps2_func_13A0A0(&objects[0], NULL, 7.0f, 8.0f, 9.0f, &view) == -1);
    assert(action->x == 7.0f && action->z == 9.0f && objects[0].fC5 == 0);
    methods.set_state = ps2_func_13BD80;
    methods.set_target = NULL;
    action->kind = 0x87;
    assert(ps2_func_13A0A0(&objects[0], NULL, 1.0f, 2.0f, 3.0f, &view) == -1);
    assert(action->x == 7.0f && action->z == 9.0f);
    action->kind = 5;
    assert(ps2_func_13A0A0(&objects[0], NULL, 1.0f, 2.0f, 3.0f, &view) == -1);
    assert(action->x == 1.0f && action->z == 3.0f);
}

static void check_order_classification(void) {
    ps2_action_state_t *action;
    ps2_action_methods_t methods = base_methods;
    ps2_object_master_t target_master = { .type = 80, .id = 123 };
    ps2_object_master_t redirected_master = { .id = 0x6D };
    ps2_object_player_t foreign = {0};
    ps2_object_task_t command = {0};
    reset();
    action = &actions.actions[0];
    action->owner = &objects[0];
    action->methods = &methods;
    action->target_id = action->secondary_id = -1;
    master.fD8 = 0x6D;
    master.fDA = -1;
    objects[0].carried_amount = NAN;
    objects[1].master = &target_master;
    objects[1].f130 = &objects[2];
    objects[2].master = &redirected_master;
    objects[2].owner = &foreign;
    assert(ps2_func_34DE00(action, &objects[1], 1.0f, 2.0f, 3.0f, &view) == 1);
    assert(action->secondary == &objects[1] && objects[1].f3A == 1 &&
           objects[2].f3A == 0 && action->f0C == 8 && action->z == -1.0f);
    action->command = &command;
    command.data.f30 = 1;
    action->f0C = 0;
    action->x = 17.0f;
    assert(ps2_func_3590E0(action, &objects[1], 1.0f, 2.0f, 3.0f, &view) == 1);
    assert(action->x == 17.0f && action->secondary == &objects[1] && action->f0C == 8);
    assert(ps2_func_35D5D0(action, NULL, 0.0f, 0.0f, 0.0f, &view) == 0 &&
           action->f0C == 0xD);
    assert(ps2_func_35ED10(action, NULL, 0.0f, 0.0f, 0.0f, &view) == 1);
}

static void check_action_execution(void) {
    ps2_action_methods_t methods = base_methods;
    ps2_object_vtable_t moving = object_methods;
    ps2_action_state_t *action;
    ps2_path_pair_t pair = {{{1.0f, 2.0f, 3.0f}, {4.0f, 5.0f, 6.0f}}};
    reset();
    action = queued(0, 0, &lists.lists[0])->action;
    methods.begin = ps2_func_34FC50;
    methods.cleanup = ps2_func_34FBD0;
    action->methods = &methods;
    action->children = &lists.lists[1];
    action->children->kind = 1;
    moving.speed = ps2_func_2796A0;
    moving.set_graphic = ps2_func_279060;
    moving.stop_motion = ps2_func_1E02D0;
    moving.set_motion_258 = ps2_func_1DFEF0;
    moving.set_motion_260 = ps2_func_1DFF80;
    moving.set_motion_flag = ps2_func_1DEB30;
    objects[0].vtable = &moving;
    assert(ps2_func_13BF50(action, &objects[1]) == 1);
    objects[1].x = 0.01f;
    assert(ps2_func_34FC50(action, 1, &view) == 1 && action->f0C == 1);
    objects[1].x = nextafterf(0.01f, INFINITY);
    assert(ps2_func_34FC50(action, 1, &view) == 1 && action->f0C == 0xD);
    master.speed = 1.0f;
    assert(ps2_func_34FC50(action, 1, &view) == 1 && action->f0C == 3);
    methods.set_state = ps2_func_34FD10;
    assert(ps2_func_34FD10(action, 260, &view) == 1 && action->f0C == 4);
    methods.update_30 = NULL;
    assert(ps2_func_34FD10(action, 4, &view) == -1 && action->f0C == 4);
    methods.update_30 = ps2_func_13BE90;
    methods.set_state = ps2_func_13BD80;
    objects[0].flags |= 0x40;
    objects[0].fBC = &pair;
    objects[0].f5C = 8;
    objects[0].f5E = 9;
    action->f0C = 1;
    assert(ps2_func_139370(&lists.lists[0], &view) == 1);
    assert(lists.lists[0].head == NULL && action->pool_flag == 0 &&
           action->children == NULL && objects[1].f3A == 0);
    assert(pair.vectors[0][2] == 0.0f && pair.vectors[1][2] == 0.0f &&
           (objects[0].flags & 0x40) == 0 && objects[0].f5C == 0 && objects[0].f5E == 0);
    assert(objects[0].fBC == &pair && pair.vectors[0][0] == 1.0f &&
           pair.vectors[1][1] == 5.0f);
}

static void check_motion_completion(void) {
    ps2_object_master_t target_master = { .size_x = 0.25f, .size_y = 0.25f };
    ps2_action_state_t action = {0};
    reset();
    master.size_x = 1.0f;
    master.size_y = 0.5f;
    objects[0].x = 5.0f;
    objects[0].y = 4.0f;
    objects[1].master = &target_master;
    objects[1].x = 7.5f;
    objects[1].y = 4.0f;
    action.owner = &objects[0];
    action.target = &objects[1];
    action.f44 = 1.25f;
    assert(ps2_func_350440(&action) == 1);
    action.f44 = nextafterf(1.25f, 0.0f);
    assert(ps2_func_350440(&action) == 0);

    action.target = NULL;
    action.x = 7.5f;
    action.y = 4.0f;
    action.z = INFINITY;
    action.f44 = 1.25f;
    assert(ps2_func_350440(&action) == 0);
    action.f44 = 1.5f;
    assert(ps2_func_350440(&action) == 1);
    action.x = NAN;
    assert(ps2_func_350440(&action) == 0);
}

static void check_path_ignore_action_state(void) {
    ps2_object_vtable_t methods = {
        .get_action_state = ps2_func_13AF70, .is_path_ignored = ps2_func_1DEAD0
    };
    ps2_action_state_t action = {.f0C = 6};
    ps2_action_node_t node = {.action = &action};
    ps2_object_action_list_t list = {.head = &node};
    ps2_object_t object = {.vtable = &methods, .fCC = &list, .flags = 0x40, .state = 5};
    uint8_t state = 77;
    assert(ps2_func_13AF70(&object, &state) == 1 && state == 6);
    assert(ps2_func_1DEAD0(&object) == 0);
    action.f0C = 7;
    assert(ps2_func_1DEAD0(&object) == 0);
    action.f0C = 5;
    assert(ps2_func_1DEAD0(&object) == 1);
    object.flags = 0;
    assert(ps2_func_1DEAD0(&object) == 0);
    list.head = NULL;
    assert(ps2_func_13AF70(&object, &state) == 1 && state == 0);
    list.head = &node;
    node.action = NULL;
    state = 77;
    assert(ps2_func_13AF70(&object, &state) == -1 && state == 77);
    assert(ps2_func_1DEAD0(&object) == -1);
    methods.get_action_state = NULL;
    assert(ps2_func_1DEAD0(&object) == -1);
}

static void check_motion_search_attempts(void) {
    ps2_object_player_t player = {.motion_f04 = 0, .motion_f08 = -1, .motion_f0C = -1};
    assert(ps2_func_2030D0(&player, 0) == 1);
    assert(ps2_func_203120(&player) == 1 && ps2_func_2030D0(&player, 0) == 0);
    player.motion_f08 = 255;
    assert(ps2_func_2030D0(&player, 255) == 0 && ps2_func_2030D0(&player, 256) == 1);
    player.motion_f0C = INT32_MAX;
    player.motion_f08 = -1;
    assert(ps2_func_203120(&player) == 1 && player.motion_f0C == INT32_MIN &&
           ps2_func_2030D0(&player, INT32_MIN) == 1);
    assert(player.motion_f04 == 0 && player.motion_f08 == -1);
}

static int test_farm_captured_calls;
static ps2_object_player_t *test_farm_captured_player;
static int test_target_vt58(ps2_object_t *self, ps2_object_player_t *p) {
    test_farm_captured_calls++;
    test_farm_captured_player = p;
    self->owner = p;
    return 1;
}

static int test_func_3478D0(ps2_action_state_t *self, const struct ps2_graphic **g) {
    (void)self;
    *g = NULL;
    return 1;
}

static int test_aim_point(ps2_action_state_t *self, float *x, float *y, float *z) {
    *x = self->x;
    *y = self->y;
    *z = self->z;
    return 1;
}

static int test_target_speed(ps2_object_t *self, float *result) {
    (void)self;
    *result = 2.0f;
    return 1;
}

static int test_target_angle(ps2_object_t *self, float *result) {
    (void)self;
    *result = 0.0f; /* cos(0)=1, sin(0)=0 via half_sine table */
    return 1;
}

static int test_set_graphic_calls;
static const ps2_graphic_t *test_last_graphic;
static int test_set_graphic(ps2_object_t *self,
                            const struct ps2_object_graphic_view *gv,
                            const struct ps2_graphic *g) {
    (void)self; (void)gv;
    test_set_graphic_calls++;
    test_last_graphic = g;
    return 1;
}

static void test_set_angle(ps2_object_t *self, float angle) {
    self->f7C = angle;
}

static int test_set_resource(ps2_object_t *self, int16_t type, float amount) {
    self->carried_resource = type;
    self->carried_amount = amount;
    return 1;
}

static int test_tech_work_calls;
static float test_tech_work_last;
static int test_func_2D3790(ps2_object_player_t *p, int16_t tech, float work) {
    (void)p; (void)tech;
    test_tech_work_calls++;
    test_tech_work_last = work;
    return 0; /* 0 = completed */
}

static int test_game_vt44_calls;
static int test_game_vt44(void *game, int32_t msg, int32_t num, int32_t val,
                          int32_t a4, int32_t a5) {
    (void)game; (void)msg; (void)num; (void)val; (void)a4; (void)a5;
    test_game_vt44_calls++;
    return 1;
}

static int test_player_vt174(ps2_object_player_t *self, int32_t tech, int32_t obj, int32_t val) {
    (void)self; (void)tech; (void)obj; (void)val;
    return 1;
}

static int test_notify_168_calls;
static int test_notify_event(ps2_object_t *self, int32_t sender, int32_t target,
                             int32_t event, int32_t v0, int32_t v1, int32_t v2) {
    (void)self; (void)sender; (void)target; (void)event; (void)v0; (void)v1; (void)v2;
    test_notify_168_calls++;
    return 1;
}

static int test_get_behavior_null(const ps2_object_t *self, ps2_behavior_slot_t **slot) {
    (void)self;
    *slot = NULL;
    return 1;
}

static int test_get_position(const ps2_object_t *self, ps2_object_vector_t *pos) {
    pos->x = self->x;
    pos->y = self->z;
    pos->z = self->y;
    return 1;
}

static int test_motion_speed_candidate(const ps2_object_t *self, float base,
                                       float factor, float step, float *speed) {
    (void)self; (void)step;
    *speed = base + (factor - base) * 0.5f;
    return 1;
}

static float test_last_264;
static int test_obj_264(ps2_object_t *self, float val) {
    (void)self;
    test_last_264 = val;
    return 1;
}

static int test_head_28_ret;
static int test_action_28(ps2_action_state_t *act, const ps2_action_queue_view_t *qv) {
    (void)act; (void)qv;
    return test_head_28_ret;
}

static int test_tick_action_calls;
static int test_tick_action_update(ps2_action_state_t *act,
                                   const ps2_action_queue_view_t *qv) {
    (void)act; (void)qv;
    ++test_tick_action_calls;
    return 0;
}

static int test_tick_is_moving(const ps2_object_t *self) {
    (void)self;
    return 0;
}

static int test_tick_obstruction(ps2_obstruction_view_t *manager,
                                 ps2_object_t *object, int32_t mode) {
    (void)manager; (void)object; (void)mode;
    return 1;
}

static void check_object_registry_tick(void) {
    ps2_object_update_view_t update;
    ps2_path_world_view_t path_world = {.step = 0.5f};
    ps2_object_vtable_t methods = object_methods;
    ps2_sprite_list_t sprites = {0};
    static ps2_sprite_node_pool_t sprite_nodes;
    ps2_object_action_list_t list = {0};
    ps2_action_node_t node = {0};
    ps2_action_state_t action = {0};
    ps2_action_methods_t action_methods = {.update_30 = test_tick_action_update};
    float rate = 0.25f;

    reset();
    methods.is_moving = test_tick_is_moving;
    objects[0].pool_type = 0x0A;
    objects[0].state = 5;
    objects[0].flags = 0;
    objects[0].carried_resource = 1;
    objects[0].carried_amount = 10.0f;
    objects[0].master = &master;
    objects[0].owner = &player;
    memcpy(&master.f6C, &rate, sizeof(master.f6C));

    objects[1].pool_type = 0x28;
    objects[1].state = 1;
    objects[1].flags = 0;
    objects[1].vtable = &methods;
    objects[1].master = &master;
    objects[1].owner = &player;
    objects[1].sprites = &sprites;
    objects[1].fCC = &list;
    sprites.owner = &objects[1];
    list.owner = &objects[1];
    list.head = &node;
    node.action = &action;
    action.methods = &action_methods;
    action.owner = &objects[1];
    player.number = 1;
    world.capacity = 2;
    world.objects[0] = &objects[0];
    world.objects[1] = &objects[1];
    world.used[0] = 3;

    memset(&update, 0, sizeof(update));
    update.actions = &view;
    update.world = &path_world;
    update.sprite_nodes = &sprite_nodes;
    update.func_1EE040 = test_tick_obstruction;
    test_tick_action_calls = 0;
    assert(ps2_object_update_registry_tick(&world, &update) == 1);
    assert(objects[0].carried_amount == 9.0f);
    assert(test_tick_action_calls == 1);

    objects[0].pool_type = 0x50;
    assert(ps2_object_update_registry_tick(&world, &update) == -1);
    assert(test_tick_action_calls == 1);
}

/* 346050 routes all 32 active kinds directly to their ported bodies: idle
 * kinds return 0, active kinds invoke their native implementation, and a
 * missing sub-view on a listed kind is diagnosed (-1) instead of skipped. */
static void check_update_dispatch(void) {
    reset();
    static ps2_action_update_view_t dispatch;
    ps2_action_k3_view_t k3v = {.queue = &view};
    ps2_action_gather_view_t gv = {.queue = &view};
    ps2_action_k67_view_t k67v = {.queue = &view};
    ps2_action_k7C_view_t k7Cv = {.queue = &view};
    ps2_action_k87_view_t k87v = {.queue = &view};
    ps2_action_state_t action;
    memset(&dispatch, 0, sizeof(dispatch));
    memset(&action, 0, sizeof(action));
    action.methods = &base_methods;
    action.owner = &objects[0];
    action.target_id = -1;
    action.secondary_id = -1;

    const int16_t idle[] = {2, 6, 7, 0xA, 0xB, 0x14, 0x40};
    for (size_t i = 0; i < sizeof(idle) / sizeof(idle[0]); i++) {
        action.kind = idle[i];
        assert(ps2_func_346050(&action, &dispatch) == 0);
    }

    /* Missing sub-views on active kinds are diagnosed (-1). */
    action.f0C = 6;
    const int16_t need_subview[] = {3, 5, 8, 9, 0xC, 0x65, 0x66, 0x67, 0x68,
                                    0x69, 0x6A, 0x6B, 0x6C, 0x6E, 0x6F, 0x78,
                                    0x79, 0x7A, 0x7B, 0x7C, 0x7D, 0x84,
                                    0x85, 0x86, 0x87, 0x88, 0x95};
    for (size_t i = 0; i < sizeof(need_subview) / sizeof(need_subview[0]); i++) {
        action.kind = need_subview[i];
        assert(ps2_func_346050(&action, &dispatch) == -1);
    }
    action.kind = 4;
    action.f0C = 0x0B; /* state 0B requires dispatch.queue */
    assert(ps2_func_346050(&action, &dispatch) == -1);

    /* Wired sub-views execute the real per-kind vt+30 bodies cleanly. */
    dispatch.queue = &view;
    dispatch.k3 = &k3v;
    dispatch.gather = &gv;
    dispatch.k67 = &k67v;
    dispatch.k7C = &k7Cv;
    dispatch.k87 = &k87v;

    action.kind = 3;
    action.f0C = 1;
    assert(ps2_func_346050(&action, &dispatch) == 1);

    action.kind = 4;
    action.f0C = 1;
    assert(ps2_func_346050(&action, &dispatch) == 1);

    action.kind = 5;
    action.f0C = 1;
    assert(ps2_func_346050(&action, &dispatch) == 1);

    action.kind = 0x67;
    action.f0C = 1;
    assert(ps2_func_346050(&action, &dispatch) == 1);

    action.kind = 0x7C;
    action.f0C = 1;
    assert(ps2_func_346050(&action, &dispatch) == 1);

    action.kind = 0x83;
    action.f0C = 2;
    assert(ps2_func_346050(&action, &dispatch) == 0);

    action.kind = 0x85;
    action.f0C = 1;
    assert(ps2_func_346050(&action, &dispatch) == 1);

    assert(ps2_func_346050(&action, NULL) == -1);
}

static void check_unified_dispatch_and_bijection(void) {
    reset();
    /* 2784D0 / 278530 resource <-> slot bijection */
    const int32_t pairs[][2] = {{0, 4}, {3, 3}, {0x38, 2}, {1, 1}, {2, 0}};
    for (size_t i = 0; i < 5; i++) {
        assert(ps2_func_2784D0(NULL, pairs[i][0]) == pairs[i][1]);
        assert(ps2_func_278530(NULL, pairs[i][1]) == pairs[i][0]);
    }
    assert(ps2_func_2784D0(NULL, -1) == -1 && ps2_func_2784D0(NULL, 99) == -1);
    assert(ps2_func_278530(NULL, -1) == -1 && ps2_func_278530(NULL, 5) == -1);

    /* Base defaults 13BD30 (0) and 13C250 (1) */
    ps2_action_state_t act = {.methods = &base_methods, .owner = &objects[0],
                              .target_id = -1, .secondary_id = -1};
    assert(ps2_func_13BD30(&act) == 0);
    assert(ps2_func_13C250(&act, &master, NULL, NULL) == 1);

    /* Unified 345C60 (vt+34) and 346440 (vt+3C) across idle and active kinds */
    ps2_action_dispatch_view_t dv;
    ps2_action_k67_view_t k67v = {.queue = &view};
    ps2_action_k6A_view_t k6Av = {.queue = &view, .game_world = &world};
    ps2_action_k7A_view_t k7Av = {.queue = &view};
    ps2_action_k87_view_t k87v = {.queue = &view};
    memset(&dv, 0, sizeof(dv));
    dv.queue = &view;
    dv.k67 = &k67v;
    dv.k6A = &k6Av;
    dv.k7A = &k7Av;
    dv.k87 = &k87v;

    act.kind = 2;
    assert(ps2_func_345C60(&act, &dv) == 0);
    assert(ps2_func_346440(&act, NULL, 1.0f, 2.0f, 0.0f, &dv) == 0);

    act.kind = 4;
    act.f0C = 2;
    assert(ps2_func_345C60(&act, &dv) == 0);
    assert(ps2_func_346440(&act, NULL, -1.0f, 5.0f, 0.0f, &dv) == 1 && act.f0C == 3);
    assert(ps2_func_346440(&act, NULL, 4.0f, 5.0f, 1.0f, &dv) == 1 &&
           act.f0C == 0xB && act.x == 4.0f && act.y == 5.0f && act.z == 1.0f);

    act.kind = 0x7C;
    act.f0C = 6;
    assert(ps2_func_345C60(&act, &dv) == 1 && act.f0C == 1);

    act.kind = 0x88;
    act.f0C = 6;
    assert(ps2_func_345C60(&act, &dv) == 1 && act.f0C == 2);
}

static void check_core_a_and_b(void) {
    static const ps2_action_methods_t pooled = {
        .set_target = ps2_func_13BF50, .set_secondary = ps2_func_13C010,
        .cleanup = ps2_func_13B820, .begin = ps2_func_13BD20,
        .create_children = ps2_func_13BAD0, .query_38 = ps2_func_13BD40,
        .set_state = ps2_func_13BD80
    };
    reset();
    for (int i = 0; i < PS2_ACTION_COUNT; ++i)
        actions.actions[i].methods = &pooled;
    ps2_object_vtable_t vtbl = object_methods;
    vtbl.set_graphic = test_set_graphic;
    vtbl.set_angle = test_set_angle;
    vtbl.set_resource = test_set_resource;
    vtbl.get_behavior = test_get_behavior_null;
    vtbl.notify_event = test_notify_event;
    for (int i = 0; i < 4; i++)
        objects[i].vtable = &vtbl;

    ps2_action_core_a_view_t ca;
    ps2_action_core_b_view_t cb;
    ps2_action_dispatch_view_t dv;
    ps2_action_attack_view_t av;
    ps2_action_missile_view_t mv;
    ps2_action_gather_view_t gv;
    static float half_sine[2048];
    static float atan_table[1025];
    static int32_t zero_word = 0;
    for (int i = 0; i < 2048; i++)
        half_sine[i] = sinf((float)i * (3.14159265358979323846f / 2048.0f));
    for (int i = 0; i <= 1024; i++)
        atan_table[i] = atanf((float)i / 1024.0f);

    memset(&ca, 0, sizeof(ca));
    memset(&cb, 0, sizeof(cb));
    memset(&dv, 0, sizeof(dv));
    memset(&av, 0, sizeof(av));
    memset(&mv, 0, sizeof(mv));
    memset(&gv, 0, sizeof(gv));

    ca.game_f9C4 = &zero_word;
    ca.func_3478D0 = test_func_3478D0;
    ca.target_vt58 = test_target_vt58;
    ca.func_34E890 = test_aim_point;
    ca.half_sine = half_sine;
    ca.target_vt10C = test_target_speed;
    ca.target_vt110 = test_target_angle;
    mv.atan_table = atan_table;
    mv.queue = &view;
    cb.game_world = &world;

    dv.queue = &view;
    dv.core_a = &ca;
    dv.core_b = &cb;
    dv.attack = &av;
    dv.missile = &mv;
    dv.gather = &gv;

    /* 1. Kind 5 (Gather) vt+24 & vt+64 state 6: enemy farm capture vs unbuilt */
    ps2_object_player_t enemy_player;
    ps2_object_master_t farm_master;
    ps2_object_task_t gather_task;
    memset(&enemy_player, 0, sizeof(enemy_player));
    memset(&farm_master, 0, sizeof(farm_master));
    memset(&gather_task, 0, sizeof(gather_task));
    enemy_player.registry = &world;
    farm_master.id = 0x32;
    farm_master.unit_class = 0x31; /* Farm */
    objects[1].master = &farm_master;
    objects[1].owner = &enemy_player;
    objects[1].state = 2;
    objects[1].construction = 0.0f;

    ps2_object_action_list_t gchild_list = {0};
    ps2_action_state_t *gact = &actions.actions[0];
    *gact = (ps2_action_state_t){
        .methods = &base_methods, .kind = 5, .owner = &objects[0],
        .children = &gchild_list, .command = &gather_task,
        .target_id = -1, .secondary_id = -1, .pool_flag = 1
    };
    assert(ps2_func_345880(gact, 1, &dv) == 1 && gact->f0C == 3);
    assert(ps2_func_13BF50(gact, &objects[1]) == 1);

    test_farm_captured_calls = 0;
    /* Unbuilt enemy farm (construction <= 0.0f) transitions to state 1 without capture */
    assert(ps2_func_346C10(gact, 6, &dv) == 1);
    assert(test_farm_captured_calls == 0 && gact->f0C == 1);

    /* Built enemy farm (construction > 0.0f) captures via target_vt58(owner->owner) */
    objects[1].construction = 100.0f;
    objects[1].owner = &enemy_player;
    assert(ps2_func_346C10(gact, 6, &dv) == 1);
    assert(test_farm_captured_calls == 1 && test_farm_captured_player == &player);
    assert(gact->f0C == 6);

    /* 2. Kind 8 (Missile) vt+24, vt+64 state 3 ballistics + lead, and vt+68 */
    ps2_object_master_t proj_master;
    ps2_graphic_t proj_gfx;
    memset(&proj_master, 0, sizeof(proj_master));
    memset(&proj_gfx, 0, sizeof(proj_gfx));
    proj_master.speed = 5.0f;
    proj_master.f12C = 1; /* lead moving target */
    proj_master.f130 = 0.1f; /* gravity */
    proj_gfx.frames = 1;
    objects[2].master = &proj_master;
    objects[2].graphic = &proj_gfx;
    objects[2].x = 0.0f;
    objects[2].y = 0.0f;
    objects[2].z = 0.0f;
    objects[3].x = 10.0f;
    objects[3].y = 0.0f;
    objects[3].z = 0.0f;

    ps2_action_state_t *mact = &actions.actions[1];
    *mact = (ps2_action_state_t){
        .methods = &base_methods, .kind = 8, .owner = &objects[2],
        .target = &objects[3], .target_id = 3, .secondary_id = -1,
        .x = 10.0f, .y = 0.0f, .z = 0.0f, .pool_flag = 1
    };
    assert(ps2_func_345880(mact, 1, &dv) == 1 && mact->f0C == 3);
    assert(ps2_func_346C10(mact, 3, &dv) == 1);
    assert(mact->missile_f64 > 0.99f && mact->missile_f68 == 0.0f);
    assert(mact->missile_f74 < 0.0f && mact->missile_f70 > 0.0f);
    assert(mact->f0C == 4);
    assert(ps2_func_3450C0(mact, &dv) == 1);

    /* 3. Kind 9 (Attack) vt+64 state 4 child move creation + state 7 graphic */
    ps2_graphic_t move_gfx = {0}, wait_gfx = {0}, atk_gfx = {0};
    ps2_object_action_list_t *child_list = ps2_func_3668C0(&lists, &objects[0]);
    assert(child_list != NULL);
    objects[0].x = 1.0f;
    objects[0].y = 1.0f;
    objects[3].x = 8.0f;
    objects[3].y = 6.0f;
    ps2_action_state_t *aact = &actions.actions[2];
    *aact = (ps2_action_state_t){
        .methods = &pooled, .kind = 9, .owner = &objects[0],
        .children = child_list, .target = &objects[3], .target_id = 3,
        .secondary_id = -1, .f3D = 7, .f2C = 99,
        .attack_g64 = &move_gfx, .attack_g68 = &atk_gfx,
        .attack_g6C = &wait_gfx, .f44 = 1.5f, .pool_flag = 1
    };
    assert(ps2_func_346C10(aact, 4, &dv) == 1);
    assert(child_list->head != NULL && child_list->head->action != NULL);
    assert(child_list->head->action->kind == 1);
    assert(child_list->head->action->f3C == 1 && child_list->head->action->f3D == 7);
    assert(aact->f2C == 0);

    test_set_graphic_calls = 0;
    assert(ps2_func_346C10(aact, 7, &dv) == 1);
    assert(test_set_graphic_calls == 1 && test_last_graphic == &atk_gfx &&
           aact->attack_f84 == 1);
    assert(ps2_func_3450C0(aact, &dv) == 1);

    /* 4. Core B: Kind 0x15 vt+24/64 (resource snapshot) and Kind 0xD vt+24 */
    float player_res[0x60];
    uint32_t expected_bits = 0;
    float snap_val = 17.5f;
    memset(player_res, 0, sizeof(player_res));
    player_res[0x24] = snap_val;
    memcpy(&expected_bits, &snap_val, sizeof(expected_bits));
    player.resources = player_res;
    player.resource_count = 0x60;
    gather_task.data.f14 = 0x10;
    objects[0].carried_resource = -1;

    ps2_action_state_t *k15 = &actions.actions[10];
    *k15 = (ps2_action_state_t){
        .methods = &pooled, .kind = 0x15, .owner = &objects[0],
        .command = &gather_task, .target_id = -1, .secondary_id = -1, .pool_flag = 1
    };
    assert(ps2_func_345880(k15, 0, &dv) == 1 && k15->f0C == 6 &&
           objects[0].carried_resource == 0x10);
    assert(ps2_func_346C10(k15, 6, &dv) == 1 &&
           k15->f2C == expected_bits && k15->f64 == expected_bits);
    assert(ps2_func_346C10(k15, 1, &dv) == 1 && k15->f0C == 1);

    ps2_action_state_t *kd = &actions.actions[11];
    *kd = (ps2_action_state_t){
        .methods = &pooled, .kind = 0xD, .owner = &objects[0],
        .target_id = -1, .secondary_id = -1, .x = -1.0f, .pool_flag = 1
    };
    assert(ps2_func_345880(kd, 1, &dv) == 1 && kd->f0C == 1);
}

static void check_k67_research_and_object_update(void) {
    reset();
    ps2_object_vtable_t vtbl = object_methods;
    vtbl.get_behavior = test_get_behavior_null;
    vtbl.notify_event = test_notify_event;
    vtbl.get_position = test_get_position;
    vtbl.motion_speed_candidate = test_motion_speed_candidate;
    objects[0].vtable = &vtbl;

    /* Kind 0x67 research completion under game+9C4 fast-work gate */
    int32_t fast_gate = 1;
    float step = 0.25f;
    ps2_action_k67_view_t k67v;
    memset(&k67v, 0, sizeof(k67v));
    k67v.queue = &view;
    k67v.game_f9C4 = &fast_gate;
    k67v.world_step = &step;
    k67v.func_2D3790 = test_func_2D3790;
    k67v.game_vt44 = test_game_vt44;
    k67v.player_vt174 = test_player_vt174;

    ps2_action_state_t ract;
    memset(&ract, 0, sizeof(ract));
    ract.methods = &base_methods;
    ract.kind = 0x67;
    ract.f0C = 6;
    ract.owner = &objects[0];
    ract.target_id = -1;
    ract.secondary_id = -1;
    ract.research_f58 = 42; /* tech id */

    test_tech_work_calls = 0;
    test_game_vt44_calls = 0;
    test_notify_168_calls = 0;
    assert(ps2_func_363680(&ract, &k67v) == 1);
    assert(test_tech_work_calls == 1 && test_tech_work_last == 1000.0f);
    assert(test_game_vt44_calls == 1 && test_notify_168_calls == 1 && ract.f0C == 1);

    /* Object update chain: 2660C0 carried-resource decay (8x non-Gaia vs 1x Gaia),
     * 1FCC40 path step, 1392C0 head action retirement, and 367CD0 type switch. */
    ps2_path_world_view_t pw = {.step = 0.5f};
    ps2_object_update_view_t uv;
    memset(&uv, 0, sizeof(uv));
    uv.actions = &view;
    uv.world = &pw;
    uv.object_264 = test_obj_264;
    uv.action_28 = test_action_28;

    /* Non-Gaia player (number=1): state 5 decays carried_amount by 8x * rate * step */
    float rate = 0.25f;
    memcpy(&master.f6C, &rate, sizeof(master.f6C));
    player.number = 1;
    objects[0].pool_type = 0x0A;
    objects[0].state = 5;
    objects[0].flags = 0;
    objects[0].carried_resource = 1;
    objects[0].carried_amount = 10.0f;
    assert(ps2_func_367CD0(&objects[0], &uv) == 0);
    /* 10.0f - (0.25f * 0.5f * 8.0f) = 9.0f */
    assert(objects[0].carried_amount == 9.0f);

    /* Gaia player (number=0): decays by 1x * rate * step = 0.125f */
    player.number = 0;
    assert(ps2_func_367CD0(&objects[0], &uv) == 0);
    assert(objects[0].carried_amount == 8.875f);

    /* Unlisted pool_type returns 0 without callbacks */
    objects[0].pool_type = 0x19;
    assert(ps2_func_367CD0(&objects[0], &uv) == 0);

    /* 1FCC40 gets position, updates pair->vectors[0][2] via vt+278, calls object_264 */
    ps2_path_pair_t pair = {{{3.0f, 4.0f, 1.0f}, {3.0f, 4.0f, 3.0f}}};
    test_last_264 = 0.0f;
    assert(ps2_func_1FCC40(&pair, 0.5f, &objects[0], &uv) == 1);
    assert(pair.vectors[0][2] == 2.0f && test_last_264 == 1.0f);

    /* 1392C0 retires head via 139580 when action_28 low byte is 1 */
    ps2_object_action_list_t alist = {0};
    queued(0, 20, &alist);
    test_head_28_ret = 1;
    assert(ps2_func_1392C0(&alist, &uv) == 1);
    assert(alist.head == NULL);
}

static int ma_obj58_calls, ma_flare_calls, ma_ai_calls, ma_32c_calls, ma_gate_calls;
static int ma_eject_calls, ma_heal_calls, ma_notify_calls, ma_34b_calls;
static int16_t ma_notify_last_msg, ma_notify_last_val;
static int ma_ws_ret;
static int16_t ma_ws_kind;

static int ma_obj58(ps2_object_t *self, ps2_object_player_t *p) {
    (void)self; (void)p;
    ma_obj58_calls++;
    return 1;
}
static int ma_game38(void *game, void **panel) {
    *panel = game;
    return 1;
}
static int ma_flare(void *panel, int16_t id, int32_t a, int32_t b, int32_t c) {
    (void)panel; (void)id; (void)a; (void)b; (void)c;
    ma_flare_calls++;
    return 1;
}
static int ma_ai(ps2_behavior_state_t *st, uint32_t tm) {
    (void)st; (void)tm;
    ma_ai_calls++;
    return 1;
}
static int ma_32c(ps2_object_t *self, ps2_object_t *a1, ps2_object_t *a2, ps2_object_t *a3,
                  float x, float y, float z) {
    (void)self; (void)a1; (void)a2; (void)a3; (void)x; (void)y; (void)z;
    ma_32c_calls++;
    return 1;
}
static int ma_gate(ps2_object_t *self) {
    (void)self;
    ma_gate_calls++;
    return 1;
}
static int ma_eject(ps2_object_t *self, ps2_object_t *unit, float x, float y) {
    (void)self; (void)unit; (void)x; (void)y;
    ma_eject_calls++;
    return 1;
}
static int ma_heal(ps2_object_t *self, float amt) {
    self->hitpoints += amt;
    ma_heal_calls++;
    return 1;
}
static int ma_game_notify(void *game, int32_t msg, int32_t p, int32_t v) {
    (void)game; (void)p;
    ma_notify_calls++;
    ma_notify_last_msg = (int16_t)msg;
    ma_notify_last_val = (int16_t)v;
    return 1;
}
static int ma_ws(ps2_object_t *self, int16_t *k, int16_t *a2, int16_t *a3,
                 int32_t a4, int32_t a5) {
    (void)self; (void)a4; (void)a5;
    *k = ma_ws_kind; *a2 = 0; *a3 = 0;
    return ma_ws_ret;
}
static int ma_sound_play(void *ctx, uint16_t sid) {
    (void)ctx; (void)sid;
    return 1;
}
static int ma_34b350(ps2_action_state_t *self, float *x, float *y, int32_t *res) {
    (void)self; *x = 4.0f; *y = 5.0f; *res = 1;
    ma_34b_calls++;
    return 1;
}
static int ma_map_size;
static int ma_damage(ps2_object_t *self, const struct ps2_object_damage_view *d) {
    (void)self; (void)d;
    return 1;
}
static int ma_obj304(ps2_object_t *self, int32_t task) {
    (void)self; (void)task;
    return 1;
}
static int ma_list_18(ps2_object_action_list_t *l, const ps2_action_queue_view_t *v) {
    (void)l; (void)v;
    return 1;
}
static int ma_2feaa0(void *game, int32_t *sz) {
    (void)game; *sz = ma_map_size;
    return 1;
}

static void check_playable_milestone_a(void) {
    ps2_action_dispatch_view_t dv;
    ps2_object_master_t m_old, m_new;
    ps2_graphic_t g0 = {0}, g1 = {0}, ga = {0}, gb = {0}, g_atk_new = {0};
    ps2_object_task_t old_t, new_t;
    ps2_action_state_t act;

    reset();
    memset(&dv, 0, sizeof(dv));
    memset(&m_old, 0, sizeof(m_old));
    memset(&m_new, 0, sizeof(m_new));
    memset(&old_t, 0, sizeof(old_t));
    memset(&new_t, 0, sizeof(new_t));

    /* 1. 3504D0 (kind 1) & 34A3B0 (kind 9) via 346FF0 */
    m_old.standing_graphic = &g0;
    m_old.attack_graphic = &ga;
    m_new.standing_graphic = &g1;
    m_new.attack_graphic = &g_atk_new;
    old_t.graphics[0] = &gb;
    new_t.graphics[0] = &ga;
    objects[0].master = &m_old;

    memset(&act, 0, sizeof(act));
    act.kind = 1;
    act.owner = &objects[0];
    act.graphic = &gb;
    assert(ps2_func_346FF0(&act, &m_new, &old_t, &new_t, &dv) == 1 && act.graphic == &ga);

    act.kind = 9;
    act.attack_g64 = &gb;
    act.attack_g68 = &ga;
    act.attack_g6C = &g0;
    assert(ps2_func_346FF0(&act, &m_new, &old_t, &new_t, &dv) == 1);
    assert(act.attack_g64 == &ga && act.attack_g68 == &g_atk_new && act.attack_g6C == &g1);

    /* 2. 196610, 2734F0, 280680, 270450, 35D7C0, 270660, 26D010, 367CD0 */
    static ps2_sprite_node_pool_t snpool;
    static uint32_t vis_tiles[64];
    static ps2_scn_tile_t tiles[64];
    ps2_scn_map_t map = {.width = 8, .height = 8, .tiles = tiles};
    ps2_tracker_t tracker;
    ps2_behavior_state_t bstate;
    ps2_behavior_slot_t bslot = {.state = &bstate};
    ps2_sprite_list_t slist = {0};
    ps2_graphic_t bldg_gfx = {.frames = 4, .angles = 4, .sound_id = -1};
    ps2_sound_view_t sview = {.play = ma_sound_play};
    ps2_path_world_view_t pworld = {.step = 0.5f};
    ps2_object_vtable_t ovt = object_methods;
    ps2_object_player_vtable_t pvt = {.add_resource = ps2_func_204160};
    float pres[128] = {0};
    ps2_object_player_t p1 = {0};
    ps2_object_master_t trained_m = {0};
    const ps2_object_master_t *p1_masters[4] = {&m_old, &trained_m, NULL, NULL};
    ps2_object_production_t prod_q[2] = {{1, 2}, {0, 0}};
    ps2_object_action_list_t lfCC = {.owner = &objects[0]},
                             l128 = {.owner = &objects[0]},
                             l12C = {.owner = &objects[0]},
                             l14C = {.owner = &objects[0]};
    ps2_object_production_cancel_view_t pcv = {
        .queue = &view, .game = &ma_notify_calls, .game_notify = ma_game_notify
    };
    ps2_object_update_view_t uv;
    int dummy_game = 1;

    memset(&tracker, 0, sizeof(tracker));
    memset(&bstate, 0, sizeof(bstate));
    memset(&snpool, 0, sizeof(snpool));
    memset(vis_tiles, 0, sizeof(vis_tiles));
    world.map = &map;
    world.visibility_tiles = vis_tiles;
    ps2_object_player_t *w_players[2] = {&player, &p1};
    world.players = w_players;
    world.player_count = 2;
    world.current_player = 1;
    world.step_ms = 250;
    world.timestamp = 2500;
    world.ai_active_player = 1;
    world.ai_player_time[1] = 77;
    p1.registry = &world;
    p1.number = 1;
    p1.vtable = &pvt;
    p1.resources = pres;
    p1.resource_count = 128;
    p1.master = p1_masters;
    p1.master_count = 4;
    pres[4] = 10.0f;
    pres[32] = 20.0f;
    pres[81] = 0.0f;
    pres[11] = 2.0f;
    pres[35] = 4.0f;
    pres[65] = 2.0f;
    pres[96] = 0.5f;

    trained_m.type = GENIE_UNIT_CREATABLE;
    trained_m.id = 1;
    trained_m.storage[0] = (ps2_object_storage_t){.id = 4, .amount = -1.0f, .mode = 2};

    m_old.type = GENIE_UNIT_BUILDING;
    m_old.id = 0x68;
    m_old.unit_class = 0x27;
    m_old.hitpoints = 100;
    m_old.build_time = 10;
    m_old.f1AC = 2.0f;

    ovt.get_behavior = NULL;
    ovt.state7 = NULL;
    ovt.detach = ps2_func_2685C0;
    ovt.set_graphic = ps2_func_2673D0;
    ovt.update_damage = ma_damage;
    ovt.is_moving = test_tick_is_moving;

    objects[0].pool_type = 0x50;
    objects[0].vtable = &ovt;
    objects[0].master = &m_old;
    objects[0].owner = &p1;
    objects[0].state = 2;
    objects[0].hitpoints = 100.0f;
    objects[0].f144 = 500;
    objects[0].f16C = 2;
    objects[0].f150 = malloc(sizeof(prod_q));
    assert(objects[0].f150 != NULL);
    memcpy(objects[0].f150, prod_q, sizeof(prod_q));
    objects[0].f157 = 1;
    objects[0].f158 = 2;
    objects[0].f154 = -1;
    objects[0].fCC = &lfCC;
    objects[0].f128 = &l128;
    objects[0].f12C = &l12C;
    objects[0].f14C = &l14C;
    objects[0].sprites = &slist;
    objects[0].graphic = &bldg_gfx;
    objects[0].tile = &tiles[0];
    objects[0].x = 1.0f; objects[0].y = 1.0f;
    objects[0].fC8 = &bslot;
    objects[0].flags = 0x80;
    vis_tiles[1 * 8 + 1] = 1u; /* Gaia bit changed! */
    player.number = 0;

    ps2_action_methods_t ma_methods = base_methods;
    ma_methods.create_children = ps2_func_13BAD0;
    for(int i = 0; i < PS2_ACTION_COUNT; ++i)
        actions.actions[i].methods = &ma_methods;

    ma_obj58_calls = ma_flare_calls = ma_ai_calls = ma_32c_calls = ma_gate_calls = 0;
    ma_eject_calls = ma_heal_calls = ma_notify_calls = 0;
    ma_ws_ret = 0; ma_ws_kind = 0;

    ps2_action_queue_view_t qv_ma = view;
    qv_ma.update_list_18 = ma_list_18;
    pcv.queue = &qv_ma;
    memset(&uv, 0, sizeof(uv));
    uv.actions = &qv_ma;
    uv.world = &pworld;
    uv.sprite_nodes = &snpool;
    uv.func_1EE040 = test_tick_obstruction;
    uv.tracker = &tracker;
    uv.game_world = &world;
    uv.game = &dummy_game;
    uv.sound = &sview;
    uv.object_304 = ma_obj304;
    uv.object_58 = ma_obj58;
    uv.game_38 = ma_game38;
    uv.flare_31A160 = ma_flare;
    uv.behavior_1471F0 = ma_ai;
    uv.object_32C = ma_32c;
    uv.gate_271640 = ma_gate;
    uv.eject_26F590 = ma_eject;
    uv.object_98 = ma_heal;
    uv.production = &pcv;
    uv.building_work_state = ma_ws;

    assert(ps2_func_367CD0(&objects[0], &uv) == 0);
    assert(ma_gate_calls == 1 && ma_ai_calls == 1);
    assert(objects[0].f144 == 2500 && pres[3] == 1.0f && pres[100] == 1.0f);
    assert(l14C.head == NULL);
    assert(objects[0].f150[0].count == 1 && objects[0].f157 == 1);
    assert(objects[0].f159 == 1 && pres[0x50] == -1.0f);
    free(objects[0].f150);
    objects[0].f150 = NULL;

    /* 3. 14BD20 behavior snapshot */
    bstate.owner = &objects[1];
    objects[1].master = &m_old;
    m_old.unit_class = 42;
    assert(ps2_func_14BD20(&bstate, 1, 7.0f, 8.0f, 9.0f) == 1);
    assert(bstate.f44[3] == 1 && bstate.f44[4] == 42 && bstate.f50[2] == 9.0f);

    /* 4. 138F90 & 27FF20 action factory */
    ps2_action_factory_view_t fview = {
        .func_34B350 = ma_34b350, .game = &dummy_game, .game_2FEAA0 = ma_2feaa0
    };
    ps2_action_queue_view_t qfview = view;
    ps2_object_task_t task = {0};
    ps2_action_state_t *out_act = NULL;
    qfview.factory = &fview;
    qfview.create_rge_task_action = ps2_func_138F90;
    qfview.create_tribe_task_action = ps2_func_27FF20;

    task.data.f06 = 4;
    assert(ps2_func_138F90(&l128, &task, NULL, 3.0f, 4.0f, 0.0f, &qfview, &out_act) == 1);
    assert(out_act != NULL && out_act->kind == 4 && out_act->x == 3.0f);

    task.data.f06 = 10;
    assert(ps2_func_138F90(&l128, &task, NULL, 0.0f, 0.0f, 0.0f, &qfview, &out_act) == -1);

    task.data.f06 = 120;
    ma_map_size = 5;
    assert(ps2_func_27FF20(&l128, &task, NULL, 0.0f, 0.0f, 0.0f, &qfview, &out_act) == 1);
    assert(out_act != NULL && out_act->kind == 0x78 && out_act->k78_f64 == 4000.0f);

    task.data.f06 = 3;
    l128.owner = &objects[1];
    assert(ps2_func_27FF20(&l128, &task, &objects[2], 0.0f, 0.0f, 0.0f, &qfview, &out_act) == 1);
    assert(ma_34b_calls == 1 && out_act->kind == 3 && out_act->x == 4.0f);

    task.data.f06 = 108;
    assert(ps2_func_27FF20(&l128, &task, NULL, 1.0f, 2.0f, 0.0f, &qfview, &out_act) == 1);
    assert(out_act != NULL && out_act->kind == 0x6C && out_act->k6C_f64_count == 2);
    free(out_act->k6C_f64);
}

static void work_state_queries(void) {
    float resources[63] = {0};
    ps2_object_master_t trained = {.build_time = 20};
    ps2_object_master_t master = {.build_time = 40};
    const ps2_object_master_t *masters[1] = {&trained};
    ps2_object_player_t player = {.master = masters, .master_count = 1,
        .resources = resources, .resource_count = 63};
    ps2_object_action_list_t regular = {0}, research = {0}, production = {0};
    ps2_object_t building = {.owner = &player, .master = &master,
        .fCC = &regular, .f12C = &research, .f14C = &production};
    ps2_action_state_t action = {.owner = &building, .kind = 0x66,
        .f0C = 6, .make_f60 = 0, .make_f58 = 30};
    ps2_action_node_t node = {.action = &action};
    int16_t kind = -8, id = -9, pct = -10;
    uint8_t flag = 9;
    assert(ps2_func_26EC90(&building, &kind, &id, &pct, &flag, 7) == 0 &&
           kind == 0 && id == -1 && pct == 0 && flag == 9);
    regular.head = &node;
    assert(ps2_func_26EC90(&building, &kind, &id, &pct, &flag, 0) == 1 &&
           kind == 0x66 && id == 0 && pct == 150 && flag == 9);
    action.make_f58 = 7000;
    assert(ps2_func_35E400(&action, &id, &pct) == 1 && pct == -30536);
    action.f0C = 10;
    assert(ps2_func_35E400(&action, &id, &pct) == 1 && pct == 100);
    action.f0C = 6;
    action.kind = 0x7C;
    float timer = 15;
    memcpy(&action.f2C, &timer, sizeof timer);
    assert(ps2_func_26EC90(&building, &kind, &id, &pct, &flag, 0) == 1 &&
           kind == 0x7C && id == -1 && pct == 37 && flag == 9);
    action.kind = 0x7D;
    assert(ps2_func_2794A0(&building, &kind, &id, &pct) == 1 && pct == 37);
    action.kind = 0x7B;
    resources[62] = 20;
    timer = 5;
    memcpy(&action.f2C, &timer, sizeof timer);
    assert(ps2_func_2794A0(&building, &kind, &id, &pct) == 1 && pct == 75);
    player.resource_f00 = 1;
    ps2_object_production_t queued = {.id = 8, .count = 1};
    building.f150 = &queued;
    building.f157 = 1;
    assert(ps2_func_26EC90(&building, &kind, &id, &pct, &flag, 0) == 1 &&
           kind == 0x66 && id == 8 && pct == 0 && flag == 0);
    flag = 9;
    action.kind = 0x67;
    action.f0C = 1;
    action.research_f58 = 22;
    research.head = &node;
    building.owner = NULL;
    assert(ps2_func_26EC90(&building, &kind, &id, &pct, &flag, 0) == 1 &&
           kind == 0x67 && id == 22 && pct == 100 && flag == 9);
    action.f0C = 6;
    pct = -10;
    assert(ps2_func_3638E0(&action, &id, &pct) == -1 && id == 22 && pct == -10);
}

/* An action that ends its owner's list while it runs is back in the pool, where
 * the next one takes its place: from there on nobody may read it nor write in
 * it. Here the place is filled with rubbish the moment it is given back. */
static ps2_action_state_t *freed;
static int freed_count;

static int free_running(void) {
    memset(freed, 0xA5, sizeof *freed);
    ++freed_count;
    return 1;
}
static int free_vtB8(ps2_object_t *o) { (void)o; return free_running(); }
static int give_vt58(ps2_object_t *o, ps2_object_player_t *p) { o->owner = p; return 1; }
static int free_vt58(ps2_object_t *o, ps2_object_player_t *p) { o->owner = p; return free_running(); }
static int free_vtA8(ps2_object_t *o, ps2_object_t *t, float x, float y, float z) {
    (void)o; (void)t; (void)x; (void)y; (void)z;
    return free_running();
}
static int free_change_master(ps2_object_t *o, const ps2_object_master_t *m,
                              const ps2_action_queue_view_t *q) {
    (void)q;
    o->master = m;
    return free_running();
}
static int quiet_object(ps2_object_t *o) { (void)o; return 1; }
static int quiet_motion_flag(ps2_object_t *o, int32_t on) { (void)o; (void)on; return 1; }
static void *no_panel(void *game) { (void)game; return NULL; }
static int no_flare(void *p, int16_t a, int32_t b, int32_t c, int32_t d) {
    (void)p; (void)a; (void)b; (void)c; (void)d;
    return 1;
}
static int no_sound(int32_t id) { (void)id; return 1; }
static int no_ping(void *p, ps2_object_t *o, int32_t m) { (void)p; (void)o; (void)m; return 1; }
static int no_message(void *g, int32_t a, int32_t b, int32_t c) {
    (void)g; (void)a; (void)b; (void)c;
    return 1;
}
static int no_game_44(void *g, int32_t a, int32_t b, int32_t c, int32_t d, int32_t e) {
    (void)g; (void)a; (void)b; (void)c; (void)d; (void)e;
    return 1;
}
static int make_cart(ps2_object_player_t *p, int32_t id, int32_t a, float x, float y, float z,
                     ps2_object_t **out) {
    (void)p; (void)id; (void)a; (void)x; (void)y; (void)z;
    *out = &objects[3];
    return 1;
}
static int quiet_E4(ps2_object_t *o, ps2_object_t *a, int32_t b) { (void)o; (void)a; (void)b; return 1; }
static int not_heard(const ps2_object_t *o, int32_t *pan, int32_t *attenuation) {
    (void)o; (void)pan; (void)attenuation;
    return 0;
}

static void check_freed(int result, int expected) {
    const uint8_t *bytes = (const uint8_t *)freed;
    assert(result == expected && freed_count == 1);
    for(size_t i = 0; i < sizeof *freed; ++i)
        assert(bytes[i] == 0xA5);
    freed_count = 0;
}

static void check_freed_while_running(void) {
    static ps2_object_player_t other;
    static ps2_object_master_t carried, plain;
    static ps2_scn_tile_t tiles[64];
    ps2_object_t *here[2] = {&objects[0], &objects[1]}, **cells[64] = {0};
    ps2_object_player_t *players[2] = {&player, &other};
    ps2_object_vtable_t methods = object_methods;
    ps2_object_action_list_t children = {0};
    const float step = 0.1f;
    const int32_t work = 0;
    methods.change_master = free_change_master;
    methods.set_motion_flag = quiet_motion_flag;
    freed = &actions.actions[0];

    /* 351530, state 6: an animal that somebody finds changes hands (vt+58). */
    reset();
    memset(&other, 0, sizeof other);
    other.registry = &world;
    other.number = 1;
    world.players = players;
    world.player_count = 2;
    world.current_player = 1;
    ps2_scn_map_t map = {.width = 8, .height = 8, .tiles = tiles};
    ps2_map_objects_t on_map = {.map = &map, .items = cells};
    memset(tiles, 0, sizeof tiles);
    tiles[2 * 8 + 2].f0D = 2;
    cells[2 * 8 + 2] = here;
    world.map = &map;
    world.map_objects = &on_map;
    objects[0].x = objects[0].y = objects[1].x = objects[1].y = 2.5f;
    objects[1].owner = &other;
    const ps2_action_k6B_view_t found = {
        .queue = &view, .world_step = &step, .owner_vtB8 = quiet_object, .owner_vt58 = free_vt58,
        .game_world = &world, .game_panel_38 = no_panel, .game_panel_3C = no_panel,
        .flare_31A160 = no_flare, .play_sound_25D060 = no_sound, .notify_3074B0 = no_ping,
        .message_252D40 = no_message};
    *freed = (ps2_action_state_t){.methods = &base_methods, .kind = 0x6B, .f0C = 6,
                                  .owner = &objects[0], .children = &children,
                                  .target_id = -1, .secondary_id = -1, .pool_flag = 1};
    check_freed(ps2_func_351530(freed, &found), 0);
    assert(objects[0].owner == &other);

    /* State 64, which nobody sets: back to Gaia (vt+B8, then vt+58). */
    ps2_action_k6B_view_t back = found;
    back.owner_vtB8 = free_vtB8;
    back.owner_vt58 = give_vt58;
    *freed = (ps2_action_state_t){.methods = &base_methods, .kind = 0x6B, .f0C = 0x64,
                                  .owner = &objects[0], .children = &children,
                                  .target_id = -1, .secondary_id = -1, .pool_flag = 1};
    check_freed(ps2_func_351530(freed, &back), 0);
    assert(objects[0].owner == &player);

    /* 35E7C0, state 6: a monk with its relic is another master (vt+68). */
    reset();
    world.players = players;
    world.player_count = 2;
    objects[0].vtable = &methods;
    objects[0].master = &plain;
    objects[1].master = &carried;
    carried.id = 0x11D;
    const ps2_action_k7C_view_t relic = {.queue = &view, .world_step = &step, .game_f9C4 = &work,
                                         .game_vt44 = no_game_44, .object_vt7C = quiet_object};
    static const ps2_object_master_t *all[0x200];
    for(size_t i = 0; i < 0x200; ++i)
        all[i] = &plain;
    player.master = all;
    player.master_count = 0x200;
    *freed = (ps2_action_state_t){.methods = &base_methods, .kind = 0x84, .f0C = 6,
                                  .owner = &objects[0], .children = &children,
                                  .target = &objects[1], .target_id = 1, .secondary_id = -1,
                                  .pool_flag = 1};
    check_freed(ps2_func_35E7C0(freed, &relic), 1);

    /* 35D1D0, state 6: and an ordinary one again when it leaves it. */
    const ps2_action_k87_view_t leave = {.queue = &view, .world_step = &step,
                                         .player_vtA4 = make_cart, .object_vtE4 = quiet_E4,
                                         .func_26A700 = not_heard};
    *freed = (ps2_action_state_t){.methods = &base_methods, .kind = 0x88, .f0C = 6,
                                  .owner = &objects[0], .children = &children,
                                  .target = &objects[1], .target_id = 1, .secondary_id = -1,
                                  .pool_flag = 1};
    check_freed(ps2_func_35D1D0(freed, &leave), 0);

    /* 352DA0, state 7: the farmer goes to its new farm (vt+A8). */
    const ps2_action_build_view_t farm = {.queue = &view, .game_world = &world,
                                          .game_f9C4 = &work, .world_step = &step,
                                          .owner_vtA8 = free_vtA8};
    const float over = -1.0f;
    objects[1].carried_resource = 0x10;
    objects[1].carried_amount = 175.0f;
    *freed = (ps2_action_state_t){.methods = &base_methods, .kind = 0x65, .f0C = 7,
                                  .owner = &objects[0], .children = &children,
                                  .target = &objects[1], .target_id = 1, .secondary_id = -1,
                                  .pool_flag = 1};
    memcpy(&freed->f2C, &over, sizeof over);
    check_freed(ps2_func_352DA0(freed, &farm), 0);
}

int main(void) {
    work_state_queries();
    check_allocation();
    check_unit_order();
    check_target_dispatch();
    check_order_reuse();
    check_order_classification();
    check_action_execution();
    check_motion_completion();
    check_references();
    check_nested_queue();
    check_partial_errors();
    check_building_retirement();
    check_path_ignore_action_state();
    check_motion_search_attempts();
    check_update_dispatch();
    check_unified_dispatch_and_bijection();
    check_core_a_and_b();
    check_k67_research_and_object_update();
    check_object_registry_tick();
    check_playable_milestone_a();
    check_freed_while_running();
    puts("ps2_action_test: order reuse, movement/list execution, unified dispatch, core_a/core_b, k3..k87, object update, factory, references, cleanup and partial errors passed");
    return 0;
}
