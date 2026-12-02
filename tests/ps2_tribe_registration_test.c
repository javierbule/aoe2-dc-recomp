#include "ps2_tribe.h"
#include "ps2_behavior.h"

#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { NODE_COUNT = 6, LOCATION_COUNT = 8 };
static ps2_object_master_t master;
static ps2_object_t object;
static ps2_tribe_build_item_t build_items[NODE_COUNT], build_sentinel;
static ps2_tribe_con_item_t con_items[NODE_COUNT], con_sentinel;
static ps2_tribe_ai_location_t locations[LOCATION_COUNT];
static int32_t flag;
static ps2_tribe_ai_location_view_t location_view;
static ps2_tribe_con_view_t con_view;
static ps2_tribe_ai_owner_view_t owner_view;
static ps2_tribe_build_view_t build_view;
static int32_t ai_ids[LOCATION_COUNT];
static ps2_tribe_ai_ids_view_t ids_view;

/* Scalar bridge: the MIPS differential runner never duplicates native
 * object/master/AI-view layouts, which may evolve independently. */
void tribe_registration_reset(int16_t master_id, int16_t unit_class,
                                int16_t object_id, float x, float y) {
    size_t i;
    memset(&master, 0, sizeof(master));
    memset(&object, 0, sizeof(object));
    memset(build_items, 0, sizeof(build_items));
    memset(con_items, 0, sizeof(con_items));
    memset(&build_sentinel, 0, sizeof(build_sentinel));
    memset(&con_sentinel, 0, sizeof(con_sentinel));
    master.id = master_id;
    master.unit_class = unit_class;
    object.master = &master;
    object.id = object_id;
    object.x = x;
    object.y = y;
    for(i = 0; i < NODE_COUNT; ++i) {
        build_items[i].master_id = -100 - (int32_t)i;
        build_items[i].object_id = -1;
        build_items[i].pending = 7;
        build_items[i].attempts = 9;
        build_items[i].f80 = 39;
        build_items[i].next = i + 1 == NODE_COUNT ?
            &build_sentinel : &build_items[i + 1];
        build_items[i].prev = i == 0 ? &build_sentinel : &build_items[i - 1];
        con_items[i].master_id = -100 - (int32_t)i;
        con_items[i].state = -1;
        con_items[i].next = i + 1 == NODE_COUNT ?
            &con_sentinel : &con_items[i + 1];
    }
    for(i = 0; i < LOCATION_COUNT; ++i) {
        locations[i].master_id = -1;
        locations[i].state = (uint8_t)(20 + i);
        locations[i].x = (uint8_t)(30 + i);
        locations[i].y = (uint8_t)(40 + i);
        locations[i].reserved = (uint8_t)(50 + i);
    }
    flag = 27;
    build_sentinel.next = build_items;
    build_sentinel.prev = &build_items[NODE_COUNT - 1];
    con_sentinel.next = con_items;
    location_view = (ps2_tribe_ai_location_view_t){
        locations, LOCATION_COUNT, LOCATION_COUNT
    };
    con_view = (ps2_tribe_con_view_t){
        &con_sentinel, &location_view
    };
    owner_view = (ps2_tribe_ai_owner_view_t){ &con_view, &flag };
    build_view = (ps2_tribe_build_view_t){
        &build_sentinel, &owner_view
    };
    for(i = 0; i < LOCATION_COUNT; ++i)
        ai_ids[i] = -1;
    ids_view = (ps2_tribe_ai_ids_view_t){ ai_ids, 0, LOCATION_COUNT, LOCATION_COUNT };
}

void tribe_registration_build_item(int index, int32_t master_id,
                                    int32_t object_id, int32_t pending,
                                    int32_t completed, int32_t attempts) {
    assert(index >= 0 && index < NODE_COUNT);
    build_items[index].master_id = master_id;
    build_items[index].object_id = object_id;
    build_items[index].pending = pending;
    build_items[index].completed = completed;
    build_items[index].attempts = attempts;
}

void tribe_registration_con_item(int index, int32_t master_id,
                                  float x, float y, int32_t state) {
    assert(index >= 0 && index < NODE_COUNT);
    con_items[index].master_id = master_id;
    con_items[index].x = x;
    con_items[index].y = y;
    con_items[index].state = state;
}

void tribe_registration_location(int index, int32_t master_id,
                                  unsigned x, unsigned y, unsigned state,
                                  unsigned reserved) {
    assert(index >= 0 && index < LOCATION_COUNT);
    locations[index] = (ps2_tribe_ai_location_t){
        master_id, (uint8_t)state, (uint8_t)x, (uint8_t)y, (uint8_t)reserved
    };
}

void tribe_registration_lists(int build_count, int con_count, int null_end) {
    assert(build_count >= 0 && build_count <= NODE_COUNT);
    assert(con_count >= 0 && con_count <= NODE_COUNT);
    build_sentinel.next = build_count == 0 ?
        (null_end ? NULL : &build_sentinel) : build_items;
    build_sentinel.prev = build_count == 0 ?
        &build_sentinel : &build_items[build_count - 1];
    con_sentinel.next = con_count == 0 ?
        (null_end ? NULL : &con_sentinel) : con_items;
    if(build_count != 0)
        build_items[build_count - 1].next = null_end ? NULL : &build_sentinel;
    if(con_count != 0)
        con_items[con_count - 1].next = null_end ? NULL : &con_sentinel;
}

void tribe_registration_location_count(int32_t count) {
    location_view.count = count;
}

int tribe_registration_build(int32_t skip) {
    return ps2_func_283F70(&build_view, &object, skip);
}

int tribe_registration_con(int32_t state) {
    return ps2_func_285480(&con_view, &object, state);
}

int tribe_registration_remove(int32_t object_id) {
    return ps2_func_284310(&build_view, object_id);
}

int tribe_registration_update_location(int32_t master_id,
                                        uint32_t x, uint32_t y, int32_t state) {
    return ps2_func_29DA50(&location_view, master_id, x, y, state);
}

int tribe_registration_predicate(void) { return ps2_func_297AE0(&object); }
int32_t tribe_registration_flag(void) { return flag; }

int32_t tribe_registration_build_word(int index, int field) {
    const ps2_tribe_build_item_t *item = &build_items[index];
    switch(field) {
    case 0: return item->master_id;
    case 1: return item->object_id;
    case 2: return item->pending;
    case 3: return item->completed;
    case 4: return item->attempts;
    default: return item->f80;
    }
}

static int build_link_index(const ps2_tribe_build_item_t *item) {
    int i;
    if(item == &build_sentinel)
        return NODE_COUNT;
    for(i = 0; i < NODE_COUNT; ++i)
        if(item == &build_items[i])
            return i;
    assert(item == NULL);
    return -1;
}

int tribe_registration_build_link(int index, int previous) {
    const ps2_tribe_build_item_t *item =
        index == NODE_COUNT ? &build_sentinel : &build_items[index];
    return build_link_index(previous ? item->prev : item->next);
}

void tribe_registration_ids(int count, int limit) {
    ids_view.count = count;
    ids_view.limit = limit;
}
void tribe_registration_id(int index, int32_t value) { ai_ids[index] = value; }
int32_t tribe_registration_get_id(int index) { return ai_ids[index]; }
int32_t tribe_registration_id_count(void) { return ids_view.count; }
int tribe_registration_add_id(int absent) {
    return ps2_func_144AC0(&ids_view, absent ? NULL : &object);
}
int tribe_registration_remove_id(int32_t object_id) {
    return ps2_func_144B70(&ids_view, object_id);
}

int32_t tribe_registration_con_state(int index) { return con_items[index].state; }

uint32_t tribe_registration_location_word(int index, int field) {
    uint32_t word;
    memcpy(&word, (const uint8_t *)&locations[index] + 4 * field, 4);
    return word;
}

static void test_build_matching_and_notification(void) {
    tribe_registration_reset(276, 3, -300, 257.75f, -12.0f);
    tribe_registration_build_item(0, 276, 19, 5, 1, 2);
    tribe_registration_build_item(1, 276, 20, -7, 0, INT_MAX);
    tribe_registration_build_item(2, 276, 21, 6, 0, 4);
    tribe_registration_con_item(0, 276, 257.75f, -12.0f, 9);
    tribe_registration_con_item(1, 276, 257.75f, -12.0f, 10);
    assert(tribe_registration_build(0) == 1);
    assert(build_items[0].object_id == 19);
    assert(build_items[1].object_id == -300);
    assert(build_items[1].pending == 0 && build_items[1].completed == 1);
    assert(build_items[1].attempts == INT_MIN && flag == 1);
    assert(build_items[2].object_id == 21);
    assert(con_items[0].state == 1 && con_items[1].state == 10);
    assert(locations[0].master_id == 276 && locations[0].x == 1 &&
           locations[0].y == 0 && locations[0].state == 1);
    assert(locations[0].reserved == 50);
    assert(tribe_registration_build(-1) == 0);
    assert(build_items[2].object_id == 21);
}

static void test_locations_and_list_terminators(void) {
    int i;
    tribe_registration_reset(100, 4, 17, 1, 2);
    tribe_registration_location(4, 100, 1, 2, 8, 77);
    assert(tribe_registration_update_location(100, 257, 514, 0x123) == 1);
    assert(locations[0].master_id == -1 && locations[4].state == 0x23);
    assert(locations[4].reserved == 77);
    assert(tribe_registration_update_location(101, 258, 515, -1) == 1);
    assert(locations[0].master_id == 101 && locations[0].x == 2 &&
           locations[0].y == 3 && locations[0].state == 255);
    for(i = 0; i < LOCATION_COUNT; ++i)
        locations[i].master_id = 200 + i;
    assert(tribe_registration_update_location(300, 0, 0, 1) == 1);
    assert(locations[0].master_id == 200);
    tribe_registration_lists(0, 0, 0);
    assert(tribe_registration_build(0) == 0);
    tribe_registration_lists(0, 0, 1);
    assert(tribe_registration_build(0) == 0);
    location_view.items = NULL;
    location_view.count = -1;
    assert(tribe_registration_update_location(100, 1, 2, 3) == 1);
}

static void test_exact_positions_and_conversion(void) {
    tribe_registration_reset(100, 3, 17, NAN, INFINITY);
    tribe_registration_con_item(0, 100, NAN, INFINITY, 9);
    assert(tribe_registration_con(0x1234) == 1);
    assert(con_items[0].state == 9);
    assert(locations[0].x == 0 && locations[0].y == 255);
    tribe_registration_reset(100, 3, 17, 1.5f, 2.5f);
    tribe_registration_con_item(0, 100, 1.75f, 2.5f, 9);
    tribe_registration_con_item(1, 100, 1.5f, 2.5f, 10);
    assert(tribe_registration_con(-7) == 1);
    assert(con_items[0].state == 9 && con_items[1].state == -7);
    assert(locations[0].state == 1 && locations[0].x == 1 && locations[0].y == 2);
}

static void test_missing_bindings_are_not_success(void) {
    tribe_registration_reset(276, 3, 17, 1, 2);
    tribe_registration_con_item(0, 276, 1, 2, 9);
    con_view.locations = NULL;
    assert(tribe_registration_build(0) == -1 && con_items[0].state == 1);
    assert(build_items[0].completed == 0 && flag == 27);
    tribe_registration_reset(276, 4, 17, 1, 2);
    tribe_registration_build_item(0, 276, 18, 5, 0, 9);
    owner_view.f1F05C = NULL;
    assert(tribe_registration_build(0) == -1);
    assert(build_items[0].object_id == 17 && build_items[0].completed == 1);
    assert(build_items[0].attempts == 10 && flag == 27);
    assert(ps2_func_283F70(NULL, &object, 0) == -1);
    assert(ps2_func_297AE0(NULL) == -1);
    location_view.count = LOCATION_COUNT + 1;
    assert(tribe_registration_update_location(276, 1, 2, 1) == -1);
}

static void test_build_removal_and_membership(void) {
    tribe_registration_reset(276, 3, 17, 1, 2);
    tribe_registration_build_item(0, 276, 17, 5, 0, 9);
    assert(tribe_registration_remove(17) == 1);
    assert(build_items[0].object_id == -1 && build_items[0].pending == 0 &&
           build_items[0].completed == 0 && build_items[0].f80 == 0);
    assert(build_items[0].next == NULL && build_items[0].prev == NULL);
    assert(build_sentinel.next == &build_items[1] &&
           build_items[1].prev == &build_sentinel && flag == 0);
    tribe_registration_build_item(1, 276, 18, 5, -1, 9);
    flag = 27;
    assert(tribe_registration_remove(18) == 1);
    assert(build_items[1].object_id == 18 && build_items[1].pending == 5 &&
           build_items[1].completed == -1 && build_items[1].f80 == 39);
    assert(flag == 0 && build_sentinel.next == &build_items[2]);
    assert(tribe_registration_remove(999) == 1);
    assert(tribe_registration_add_id(1) == 0);
    assert(tribe_registration_add_id(0) == 1 && ids_view.count == 1 &&
           ai_ids[0] == 17);
    assert(tribe_registration_add_id(0) == 1 && ids_view.count == 1);
    ai_ids[6] = 123;
    ai_ids[7] = 456;
    assert(tribe_registration_remove_id(123) == 1);
    assert(ids_view.count == 0 && ai_ids[6] == 456 && ai_ids[7] == 456);
    assert(tribe_registration_remove_id(999) == 0);
    tribe_registration_ids(0, LOCATION_COUNT + 1);
    assert(tribe_registration_add_id(0) == -1);
    assert(tribe_registration_remove_id(17) == -1);
}

enum { QUERY_OBJECTS = 6 };
static ps2_object_registry_t query_world;
static ps2_object_player_t query_player;
static ps2_object_t query_objects[QUERY_OBJECTS];
static ps2_object_master_t query_masters[QUERY_OBJECTS];
static ps2_tribe_order_head_t query_heads[QUERY_OBJECTS];
static ps2_tribe_order_fields_t query_actions[QUERY_OBJECTS];
static int32_t query_ids[8], tactical_ids[PS2_TRIBE_TAC_LIST_COUNT][8];
static ps2_tribe_ai_ids_view_t query_ids_view, tactical_lists[PS2_TRIBE_TAC_LIST_COUNT];
static ps2_tribe_query_view_t query_view;
static ps2_tribe_tactical_registration_view_t tactical_view;
static int32_t tactical_threshold;

void tribe_registration_query_reset(void) {
    int i, j;
    memset(&query_world, 0, sizeof(query_world));
    memset(&query_player, 0, sizeof(query_player));
    memset(query_objects, 0, sizeof(query_objects));
    memset(query_masters, 0, sizeof(query_masters));
    memset(query_actions, 0, sizeof(query_actions));
    memset(&tactical_view, 0, sizeof(tactical_view));
    query_world.capacity = 16;
    query_player.registry = &query_world;
    query_ids_view = (ps2_tribe_ai_ids_view_t){query_ids, 6, 8, 8};
    query_view = (ps2_tribe_query_view_t){
        &query_player, &query_ids_view, ps2_func_1392B0,
        ps2_func_2A6000, ps2_func_2A5F70
    };
    for(i = 0; i < QUERY_OBJECTS; ++i) {
        query_world.objects[i + 1] = &query_objects[i];
        query_objects[i].id = (int16_t)(i + 1);
        query_objects[i].master = &query_masters[i];
        query_masters[i].id = (int16_t)(20 + i);
        query_masters[i].unit_class = 10;
        query_heads[i].state = &query_actions[i];
        query_objects[i].fC8 = &query_heads[i];
    }
    for(i = 0; i < 8; ++i)
        query_ids[i] = i < QUERY_OBJECTS ? i + 1 : -1;
    for(i = 0; i < PS2_TRIBE_TAC_LIST_COUNT; ++i) {
        for(j = 0; j < 8; ++j)
            tactical_ids[i][j] = -1;
        tactical_lists[i] = (ps2_tribe_ai_ids_view_t){tactical_ids[i], 0, 8, 8};
        tactical_view.ids[i] = &tactical_lists[i];
    }
    tactical_view.main_ai = &query_view;
    tactical_threshold = 10;
    tactical_view.f980 = &tactical_threshold;
    tactical_view.fEFC = (ps2_object_vector_t){-7, -8, -9};
    tactical_view.get_position = ps2_func_13B360;
}

void tribe_registration_query_object(int i, int id, int master_id,
                                    int unit_class, int has_order, int state) {
    assert(i >= 0 && i < QUERY_OBJECTS);
    query_objects[i].id = (int16_t)id;
    query_masters[i].id = (int16_t)master_id;
    query_masters[i].unit_class = (int16_t)unit_class;
    query_objects[i].fC8 = has_order ? &query_heads[i] : NULL;
    query_objects[i].state = (uint8_t)state;
}

void tribe_registration_query_float(int i, int field, float value) {
    assert(i >= 0 && i < QUERY_OBJECTS);
    switch(field) {
    case 0: query_objects[i].x = value; break;
    case 1: query_objects[i].y = value; break;
    case 2: query_objects[i].z = value; break;
    case 3: query_masters[i].size_x = value; break;
    case 4: query_masters[i].size_y = value; break;
    case 5: query_objects[i].f90 = value; break;
    case 6: query_objects[i].f94 = value; break;
    case 7: query_objects[i].f98 = value; break;
    case 8: query_objects[i].carried_amount = value; break;
    default: assert(0);
    }
}

void tribe_registration_query_action(int i, int kind, int f4A, int f4C) {
    assert(i >= 0 && i < QUERY_OBJECTS);
    query_actions[i] = (ps2_tribe_order_fields_t){
        .f44 = {[2] = (int16_t)kind, [3] = (int16_t)f4A, [4] = (int16_t)f4C}
    };
}

void tribe_registration_query_ids(int count, int limit) {
    query_ids_view.count = count;
    query_ids_view.limit = limit;
}

void tribe_registration_query_id(int i, int32_t id) {
    assert(i >= 0 && i < 8);
    query_ids[i] = id;
}

int32_t tribe_registration_query_id_word(int slot) {
    assert(slot >= -1 && slot < 8);
    return slot < 0 ? query_ids_view.count : query_ids[slot];
}

void tribe_registration_query_virtuals(int order, int position,
                                      int match, int classify) {
    query_view.get_order = order == 0 ? NULL :
        order == 1 ? ps2_func_1392B0 : ps2_func_144D00;
    tactical_view.get_position = position == 0 ? NULL :
        position == 1 ? ps2_func_13B360 : ps2_func_26A9E0;
    query_view.match_resource = match ? ps2_func_2A6000 : NULL;
    query_view.resource_class = classify ? ps2_func_2A5F70 : NULL;
}

int tribe_registration_query(int id, int master_id, int unit_class, int kind,
                              int resource, int f4A, int f4C, int state,
                              int max_carried) {
    ps2_object_t *result;
    ps2_tribe_query_filter_t filter = {
        id, master_id, unit_class, kind, resource, f4A, f4C, state, max_carried
    };
    if(ps2_func_144D20(&query_view, &filter, &result) < 0)
        return -2;
    return result == NULL ? 0 : (int)(result - query_objects) + 1;
}

void tribe_registration_tactical_list(int i, int count, int limit) {
    assert(i >= 0 && i < PS2_TRIBE_TAC_LIST_COUNT);
    tactical_lists[i].count = count;
    tactical_lists[i].limit = limit;
}

void tribe_registration_tactical_id(int i, int slot, int32_t id) {
    assert(i >= 0 && i < PS2_TRIBE_TAC_LIST_COUNT && slot >= 0 && slot < 8);
    tactical_ids[i][slot] = id;
}

int32_t tribe_registration_tactical_word(int i, int slot) {
    assert(i >= 0 && i < PS2_TRIBE_TAC_LIST_COUNT && slot >= -1 && slot < 8);
    return slot == -1 ? tactical_lists[i].count : tactical_ids[i][slot];
}

void tribe_registration_tactical_threshold(int value) {
    tactical_threshold = value;
}

int tribe_registration_tactical_add(int i) {
    assert(i >= 0 && i < QUERY_OBJECTS);
    return ps2_func_2B0D70(&tactical_view, &query_objects[i]);
}

float tribe_registration_tactical_position(int field) {
    assert(field >= 0 && field < 3);
    return field == 0 ? tactical_view.fEFC.x :
        field == 1 ? tactical_view.fEFC.y : tactical_view.fEFC.z;
}

float tribe_registration_distance(int a, int b, int explicit_position,
                                  float x, float y) {
    float result;
    assert(a >= 0 && a < QUERY_OBJECTS && b >= -1 && b < QUERY_OBJECTS);
    assert((explicit_position ?
        ps2_func_2690E0(&query_objects[a], b < 0 ? NULL : &query_objects[b], x, y, &result) :
        ps2_func_2690D0(&query_objects[a], b < 0 ? NULL : &query_objects[b], &result)) == 1);
    return result;
}

static void test_real_query_and_tactical_registration(void) {
    int i;
    tribe_registration_query_reset();
    tribe_registration_query_object(1, -32768, 109, 3, 1, 2);
    tribe_registration_query_action(1, 619, 27, -32768);
    tribe_registration_query_float(1, 8, 4.5f);
    assert(tribe_registration_query(-1, 109, 3, 619, 619, 27, -32768, 2, 5) == 2);
    assert(tribe_registration_query(-1, 109, 3, 619, 619, 27, -32768, 2, 4) == 0);
    tribe_registration_query_float(1, 8, NAN);
    assert(tribe_registration_query(-1, 109, 3, -1, -1, -1, -1, -1, 5) == 0);
    assert(tribe_registration_query(-1, 109, 3, -1, -1, -1, -1, -1, -1) == 2);
    tribe_registration_query_virtuals(2, 1, 1, 1);
    assert(tribe_registration_query(-1, -1, -1, -1, -1, -1, -1, -1, -1) == 0);
    tribe_registration_query_virtuals(0, 1, 1, 1);
    assert(tribe_registration_query(999, -1, -1, -1, -1, -1, -1, -1, -1) == -2);
    tribe_registration_query_reset();
    tribe_registration_query_object(0, 1, 109, 3, 1, 0);
    for(i = 0; i < 3; ++i)
        tribe_registration_query_float(0, 5 + i, 20.0f + (float)i);
    assert(tribe_registration_tactical_add(0) == 1);
    for(i = 0; i < 3; ++i)
        assert(tribe_registration_tactical_position(i) == 20.0f + (float)i);
    tribe_registration_query_object(1, 2, 87, 3, 1, 0);
    tribe_registration_query_float(1, 0, 10.0f);
    tribe_registration_query_float(1, 5, 33.0f);
    assert(tribe_registration_tactical_add(1) == 1);
    assert(tribe_registration_tactical_position(0) == 20);
    tribe_registration_tactical_threshold(11);
    assert(tribe_registration_tactical_add(1) == 1);
    assert(tribe_registration_tactical_position(0) == 33);
    tribe_registration_query_virtuals(1, 0, 1, 1);
    assert(tribe_registration_tactical_add(1) == -1);
    tribe_registration_query_object(2, 3, 1, 53, 1, 0);
    assert(tribe_registration_tactical_add(2) == 1);
    assert(tribe_registration_tactical_word(PS2_TRIBE_TAC_F4, -1) == 1);
    assert(tribe_registration_tactical_word(PS2_TRIBE_TAC_104, 0) == 3);
    assert(tribe_registration_tactical_add(2) == 1);
    assert(tribe_registration_tactical_word(PS2_TRIBE_TAC_F4, -1) == 1);
    tactical_view.ids[PS2_TRIBE_TAC_104] = NULL;
    tribe_registration_query_object(2, 4, 1, 53, 1, 0);
    assert(tribe_registration_tactical_add(2) == -1);
    assert(tribe_registration_tactical_word(PS2_TRIBE_TAC_F4, -1) == 2);
    assert(tribe_registration_tactical_word(PS2_TRIBE_TAC_F4, 1) == 4);
    tribe_registration_query_reset();
    tribe_registration_query_ids(2, INT32_MIN);
    assert(tribe_registration_query(-1, 21, -1, -1, -1, -1, -1, -1, -1) == 2);
    tribe_registration_query_ids(2, 0);
    tribe_registration_query_id(0, 2);
    assert(tribe_registration_query(-1, 21, -1, -1, -1, -1, -1, -1, -1) == 2);
    tribe_registration_query_virtuals(1, 1, 0, 1);
    assert(tribe_registration_query(-1, -1, -1, -1, 619, -1, -1, -1, -1) == -2);
    tribe_registration_query_virtuals(1, 1, 1, 0);
    assert(tribe_registration_query(-1, -1, -1, -1, 619, -1, -1, -1, -1) == -2);
    {
        static const float geometry[2][5] = {
            {334.78125f, 92.3125f, -351.75f, -338.25f, 349.75f},
            {612.375f, 479.5625f, 213.875f, -293.1875f, -235.1875f}
        };
        float distance;
        uint32_t bits;
        int j;
        for(i = 0; i < 2; ++i)
            for(j = 0; j < 5; ++j)
                tribe_registration_query_float(i, j, geometry[i][j]);
        distance = tribe_registration_distance(0, 1, 0, 0, 0);
        memcpy(&bits, &distance, sizeof(bits));
        assert(bits == UINT32_C(0x446d4336));
    }
}

static int32_t worker_ids[8], kind_counters[8];
static ps2_tribe_ai_ids_view_t worker_list;
static ps2_tribe_tactical_record_t tactical_records[50];
static ps2_tribe_tactical_group_t tactical_groups[4], group_sentinel;
static ps2_tribe_tactical_removal_view_t removal_view;

void tribe_registration_removal_links(int count, int null_end) {
    int i;
    assert(count >= 0 && count <= 4);
    group_sentinel.next = count == 0 ?
        (null_end ? NULL : &group_sentinel) : tactical_groups;
    group_sentinel.prev = count == 0 ? &group_sentinel : &tactical_groups[count - 1];
    for(i = 0; i < count; ++i) {
        tactical_groups[i].prev = i == 0 ? &group_sentinel : &tactical_groups[i - 1];
        tactical_groups[i].next = i + 1 == count ?
            (null_end ? NULL : &group_sentinel) : &tactical_groups[i + 1];
    }
}

void tribe_registration_removal_reset(void) {
    int i, j;
    for(i = 0; i < 4; ++i)
        free(tactical_groups[i].name_heap);
    memset(tactical_groups, 0, sizeof(tactical_groups));
    memset(&group_sentinel, 0, sizeof(group_sentinel));
    for(i = 0; i < 8; ++i) {
        worker_ids[i] = -1;
        kind_counters[i] = i + 20;
    }
    worker_list = (ps2_tribe_ai_ids_view_t){worker_ids, 0, 8, 8};
    for(i = 0; i < 50; ++i)
        for(j = 0; j < 6; ++j)
            tactical_records[i].words[j] = j == 0 ? -1 : 1000 + i * 10 + j;
    for(i = 0; i < 4; ++i) {
        tactical_groups[i].id = 100 + i;
        for(j = 0; j < 40; ++j)
            tactical_groups[i].members[j] = -1;
        tactical_groups[i].name_f20 = 17;
        tactical_groups[i].name_f21 = 19;
    }
    removal_view = (ps2_tribe_tactical_removal_view_t){
        &tactical_view, &worker_list, tactical_records, 50, 0,
        kind_counters, 8, &group_sentinel, 4
    };
    tribe_registration_removal_links(4, 0);
}

void tribe_registration_removal_record(int i, int field, int32_t value) {
    assert(i >= 0 && i < 50 && field >= 0 && field < 6);
    tactical_records[i].words[field] = value;
}

int32_t tribe_registration_removal_record_word(int i, int field) {
    assert(i >= 0 && i < 50 && field >= 0 && field < 6);
    return tactical_records[i].words[field];
}

void tribe_registration_removal_scalar(int kind, int i, int32_t value) {
    assert(i >= 0 && i < 8);
    switch(kind) {
    case 0: removal_view.fC14 = value; break;
    case 1: removal_view.fC20 = value; break;
    case 2: kind_counters[i] = value; break;
    case 3: worker_ids[i] = value; break;
    case 4: worker_list.count = value; break;
    case 5: worker_list.limit = value; break;
    default: assert(0);
    }
}

int32_t tribe_registration_removal_scalar_word(int kind, int i) {
    assert(i >= 0 && i < 8);
    switch(kind) {
    case 0: return removal_view.fC14;
    case 1: return removal_view.fC20;
    case 2: return kind_counters[i];
    case 3: return worker_ids[i];
    case 4: return worker_list.count;
    case 5: return worker_list.limit;
    default: assert(0); return 0;
    }
}

void tribe_registration_removal_group(int i, int id, int count,
                                      int heap, int f20, int f21) {
    assert(i >= 0 && i < 4);
    free(tactical_groups[i].name_heap);
    tactical_groups[i].id = id;
    tactical_groups[i].count = count;
    tactical_groups[i].name_heap = heap ? malloc(16) : NULL;
    assert(!heap || tactical_groups[i].name_heap != NULL);
    tactical_groups[i].name_f20 = (uint8_t)f20;
    tactical_groups[i].name_f21 = (uint8_t)f21;
}

void tribe_registration_removal_member(int i, int slot, int32_t id) {
    assert(i >= 0 && i < 4 && slot >= 0 && slot < 40);
    tactical_groups[i].members[slot] = id;
}

int32_t tribe_registration_removal_member_word(int i, int slot) {
    assert(i >= 0 && i < 4 && slot >= 0 && slot < 40);
    return tactical_groups[i].members[slot];
}

int32_t tribe_registration_removal_group_word(int i, int field) {
    ps2_tribe_tactical_group_t *group, *link;
    assert(i >= 0 && i <= 4);
    group = i == 4 ? &group_sentinel : &tactical_groups[i];
    switch(field) {
    case 0: return group->count;
    case 1: case 2:
        link = field == 1 ? group->next : group->prev;
        return link == NULL ? -1 : link == &group_sentinel ? 4 :
            (int32_t)(link - tactical_groups);
    case 3: return group->name_heap != NULL;
    case 4: return group->name_f20;
    case 5: return group->name_f21;
    default: assert(0); return 0;
    }
}

int tribe_registration_removal_call(int kind, int32_t id) {
    ps2_tribe_tactical_group_t *group;
    ps2_tribe_tactical_record_t *record;
    switch(kind) {
    case 0: return ps2_func_2B14C0(&removal_view, id);
    case 1: return ps2_func_2BBCD0(&removal_view, id);
    case 2: return ps2_func_2BEF50(&removal_view, id);
    case 3: return ps2_func_2BE410(&removal_view, id);
    case 4: return ps2_func_2BDE20(&removal_view, id);
    case 5:
        if(ps2_func_2BEDE0(&removal_view, id, &record) < 0)
            return -2;
        return record == NULL ? -1 : (int)(record - tactical_records);
    case 6:
        if(ps2_func_2BE490(&removal_view, id, &group) < 0)
            return -2;
        return group == NULL ? -1 : (int)(group - tactical_groups);
    default: assert(0); return -2;
    }
}

static void test_real_tactical_removal(void) {
    tribe_registration_query_reset();
    tribe_registration_removal_reset();
    tribe_registration_removal_scalar(0, 0, INT32_MIN);
    tribe_registration_removal_record(0, 0, 1);
    tribe_registration_removal_record(1, 0, 1);
    tribe_registration_removal_record(1, 1, 3);
    tribe_registration_query_action(0, 609, 0, 0);
    tribe_registration_tactical_list(PS2_TRIBE_TAC_B4, 1, 8);
    tribe_registration_tactical_id(PS2_TRIBE_TAC_B4, 0, 1);
    tribe_registration_tactical_list(PS2_TRIBE_TAC_D4, 1, 8);
    tribe_registration_tactical_id(PS2_TRIBE_TAC_D4, 0, 1);
    tribe_registration_removal_group(0, 100, 1, 1, 77, 88);
    tribe_registration_removal_member(0, 0, 1);
    assert(tribe_registration_removal_call(0, 1) == 1);
    assert(removal_view.fC14 == INT32_MAX && kind_counters[3] == 22);
    assert(tactical_records[0].words[0] == 1);
    assert(tactical_records[1].words[0] == -1);
    assert(tactical_records[0].words[5] == 1005);
    assert(tactical_records[1].words[5] == 1015);
    assert(tactical_lists[PS2_TRIBE_TAC_B4].count == 0);
    assert(tactical_lists[PS2_TRIBE_TAC_D4].count == 1);
    assert(tactical_groups[0].name_heap == NULL && tactical_groups[0].name_f20 == 0 &&
           tactical_groups[0].name_f21 == 0 && tactical_groups[0].next == NULL &&
           tactical_groups[0].prev == NULL && removal_view.fC20 == 3);
    tribe_registration_removal_reset();
    tribe_registration_query_virtuals(0, 1, 1, 1);
    tribe_registration_removal_record(0, 0, 1);
    tribe_registration_removal_scalar(3, 0, 1);
    tribe_registration_removal_scalar(4, 0, 1);
    assert(tribe_registration_removal_call(0, 1) == -1);
    assert(worker_list.count == 0 && tactical_records[0].words[0] == -1);
    tribe_registration_query_virtuals(1, 1, 1, 1);
    tribe_registration_tactical_list(PS2_TRIBE_TAC_B4, 0, 8);
    tribe_registration_tactical_list(PS2_TRIBE_TAC_D4, 0, 8);
    tribe_registration_tactical_list(PS2_TRIBE_TAC_F4, 1, 8);
    tribe_registration_tactical_id(PS2_TRIBE_TAC_F4, 0, 1);
    tribe_registration_tactical_list(PS2_TRIBE_TAC_104, 0, 8);
    tribe_registration_tactical_id(PS2_TRIBE_TAC_104, 7, 1);
    tribe_registration_tactical_list(PS2_TRIBE_TAC_114, 1, 8);
    tribe_registration_tactical_id(PS2_TRIBE_TAC_114, 0, 1);
    assert(tribe_registration_removal_call(0, 1) == 0);
    assert(tactical_lists[PS2_TRIBE_TAC_F4].count == 0);
    assert(tactical_lists[PS2_TRIBE_TAC_104].count == 0 &&
           tactical_ids[PS2_TRIBE_TAC_104][7] == 1);
    assert(tactical_lists[PS2_TRIBE_TAC_114].count == 0);
    tribe_registration_removal_reset();
}

static ps2_tribe_info_registration_view_t info_view;
static ps2_tribe_main_registration_view_t main_view;
static ps2_tribe_player_registration_view_t player_view;
static ps2_tribe_info_object_record_t info_objects[8];
static ps2_tribe_resource_record_t resource_inline[4][2000], resource_external[4][8];
static int32_t info_known[8], info_buildings[8], info_master_counts[750], strategic_numbers[239];
static ps2_tribe_ai_ids_view_t info_known_view, info_buildings_view;
static ps2_region_state_t info_region;
static ps2_region_cache_t info_cache;
static ps2_region_state_t *info_cache_items[1];
static ps2_object_region_view_t info_region_view;
static ps2_scn_map_t info_map;
static const ps2_object_registry_t *info_global_world;
static const ps2_object_master_t *registration_masters[750];
static ps2_object_t *registration_lists[3][8];
static ps2_object_linked_list_t registration_special[2];

void tribe_registration_info_reset(void) {
    int i, j;
    assert(ps2_func_1EC9E0(&registration_special[0]) == 1);
    assert(ps2_func_1EC9E0(&registration_special[1]) == 1);
    tribe_registration_query_reset();
    tribe_registration_removal_reset();
    tribe_registration_reset(1, 10, 1, 0, 0);
    memset(&info_view, 0, sizeof(info_view));
    memset(info_objects, 0x66, sizeof(info_objects));
    memset(resource_inline, 0x55, sizeof(resource_inline));
    memset(resource_external, 0x55, sizeof(resource_external));
    memset(info_master_counts, 0, sizeof(info_master_counts));
    memset(&info_region, 0, sizeof(info_region));
    memset(&info_cache, 0, sizeof(info_cache));
    memset(&info_map, 0, sizeof(info_map));
    memset(registration_masters, 0, sizeof(registration_masters));
    memset(registration_lists, 0, sizeof(registration_lists));
    info_map.width = info_map.height = 64;
    query_world.map = &info_map;
    for(i = 0; i < 4096; ++i)
        info_region.labels[i] = (uint8_t)(i % 64 < 32 ? 1 : 2);
    info_region.tiles.map = &info_map;
    info_region.tiles.tiles = info_region.labels;
    info_region.tiles.tile_count = 4096;
    info_cache_items[0] = &info_region;
    info_cache.items = info_cache_items;
    info_cache.count = 1;
    info_region_view = (ps2_object_region_view_t){&info_cache, NULL, 0, 0};
    info_global_world = &query_world;
    info_known_view = (ps2_tribe_ai_ids_view_t){info_known, 0, 8, 8};
    info_buildings_view = (ps2_tribe_ai_ids_view_t){info_buildings, 0, 8, 8};
    for(i = 0; i < 8; ++i) {
        info_known[i] = info_buildings[i] = -1;
        info_objects[i].id = -1;
    }
    for(i = 0; i < 239; ++i)
        strategic_numbers[i] = 20;
    tactical_view.f980 = &strategic_numbers[74];
    for(i = 0; i < 4; ++i) {
        int capacity = i == 1 ? 2000 : 200;
        info_view.resources[i] = (ps2_tribe_resource_records_view_t){
            resource_inline[i], 0, capacity, -1, -1, (size_t)capacity,
            resource_inline[i], (size_t)capacity
        };
    }
    info_view.main_ai = &query_view;
    info_view.game_world = &info_global_world;
    info_view.region = &info_region_view;
    info_view.known_objects = &info_known_view;
    info_view.buildings = &info_buildings_view;
    info_view.objects = info_objects;
    info_view.object_count = 8;
    info_view.objects_capacity = 8;
    info_view.master_counts = info_master_counts;
    info_view.master_counts_capacity = 750;
    info_view.strategic_numbers = strategic_numbers;
    info_view.strategic_numbers_capacity = 239;
    query_player.number = 3;
    query_player.master = registration_masters;
    query_player.master_count = 750;
    query_player.objects = (ps2_object_list_t){registration_lists[0], 0, 8, 0};
    query_player.flag1_objects = (ps2_object_list_t){registration_lists[1], 0, 8, 0};
    query_player.flag4_objects = (ps2_object_list_t){registration_lists[2], 0, 8, 0};
    query_world.vtable = &ps2_rge_object_registry_vtable;
    query_world.count = 6;
    for(i = 0; i < 6; ++i) {
        query_objects[i].owner = &query_player;
        query_masters[i].f77 = 2;
        query_masters[i].f172 = query_masters[i].f1A0 = -1;
        query_masters[i].f178[0] = -1;
        registration_masters[query_masters[i].id] = &query_masters[i];
        for(j = 0; j < 3; ++j)
            query_masters[i].storage[j].id = -1;
    }
    main_view = (ps2_tribe_main_registration_view_t){
        &query_ids_view, &tactical_view, &removal_view, &info_view, &build_view
    };
    player_view = (ps2_tribe_player_registration_view_t){
        &query_player, &main_view, &registration_special[0], &registration_special[1],
        ps2_func_2A5EA0, ps2_func_2A5F10
    };
}

void tribe_registration_info_ids(int building, int count, int limit) {
    ps2_tribe_ai_ids_view_t *view = building ? &info_buildings_view : &info_known_view;
    view->count = count;
    view->limit = limit;
}

void tribe_registration_info_id(int building, int slot, int32_t id) {
    assert(slot >= 0 && slot < 8);
    (building ? info_buildings : info_known)[slot] = id;
}

int32_t tribe_registration_info_id_word(int building, int slot) {
    assert(slot >= -1 && slot < 8);
    return slot == -1 ? (building ? info_buildings_view.count : info_known_view.count) :
        (building ? info_buildings : info_known)[slot];
}

void tribe_registration_info_object(int slot, int32_t id, unsigned owner) {
    assert(slot >= 0 && slot < 8);
    info_objects[slot].id = id;
    info_objects[slot].owner = (uint8_t)owner;
}

int32_t tribe_registration_info_object_word(int slot, int field) {
    assert(slot >= 0 && slot < 8);
    return field ? info_objects[slot].owner : info_objects[slot].id;
}

void tribe_registration_resource_meta(int kind, int count, int limit,
                                      int minimum, int best_id, int external) {
    ps2_tribe_resource_records_view_t *view;
    assert(kind >= 0 && kind < 4);
    view = &info_view.resources[kind];
    view->count = count;
    view->limit = limit;
    view->minimum = minimum;
    view->best_id = best_id;
    view->items = external ? resource_external[kind] : resource_inline[kind];
    view->capacity = external ? 8 : view->inline_capacity;
}

int32_t tribe_registration_resource_meta_word(int kind, int field) {
    ps2_tribe_resource_records_view_t *view;
    assert(kind >= 0 && kind < 4);
    view = &info_view.resources[kind];
    switch(field) {
    case 0: return view->count;
    case 1: return view->limit;
    case 2: return view->minimum;
    case 3: return view->best_id;
    case 4: return view->items == view->inline_items;
    default: assert(0); return 0;
    }
}

void tribe_registration_resource_word(int kind, int slot, int field, uint32_t value) {
    assert(kind >= 0 && kind < 4 && slot >= 0 && slot < 8 && field >= 0 && field < 6);
    memcpy((uint8_t *)&info_view.resources[kind].items[slot] + field * 4,
           &value, sizeof(value));
}

uint32_t tribe_registration_resource_get_word(int kind, int bank, int slot, int field) {
    uint32_t result;
    const ps2_tribe_resource_record_t *record;
    assert(kind >= 0 && kind < 4 && slot >= 0 && slot < 8 && field >= 0 && field < 6);
    record = (bank == 0 ? info_view.resources[kind].items :
        bank == 1 ? resource_inline[kind] : resource_external[kind]) + slot;
    memcpy(&result, (const uint8_t *)record + field * 4, sizeof(result));
    return result;
}

void tribe_registration_info_scalar(int kind, int index, int32_t value) {
    assert(index >= 0 && index < 750);
    switch(kind) {
    case 0: info_view.object_count = value; break;
    case 1: info_view.f1C88 = value; break;
    case 2: info_view.f1CBC = value; break;
    case 3: info_view.f1CC0 = value; break;
    case 4: info_view.f1CC4 = value; break;
    case 5: info_master_counts[index] = value; break;
    case 6: assert(index < 239); strategic_numbers[index] = value; break;
    case 7: query_player.number = value; break;
    case 8: assert(index < 6); query_objects[index].f60 = (int16_t)value; break;
    case 9: info_view.region = value ? &info_region_view : NULL; break;
    default: assert(0);
    }
}

int32_t tribe_registration_info_scalar_word(int kind, int index) {
    assert(index >= 0 && index < 750);
    switch(kind) {
    case 0: return info_view.object_count;
    case 1: return info_view.f1C88;
    case 2: return info_view.f1CBC;
    case 3: return info_view.f1CC0;
    case 4: return info_view.f1CC4;
    case 5: return info_master_counts[index];
    case 6: assert(index < 239); return strategic_numbers[index];
    case 7: return query_player.number;
    case 8: assert(index < 6); return query_objects[index].f60;
    default: assert(0); return 0;
    }
}

int tribe_registration_info_call(int kind, int arg) {
    switch(kind) {
    case 0: assert(arg >= -1 && arg < 6);
        return ps2_func_29A690(&info_view, arg < 0 ? NULL : &query_objects[arg]);
    case 1: return ps2_func_29A960(&info_view, arg);
    case 2: return ps2_func_29F740(&info_view, arg);
    case 3: assert(arg >= 0 && arg < 6);
        return ps2_func_29EC20(&info_view, &query_objects[arg]);
    case 4: assert(arg >= -1 && arg < 6);
        return ps2_func_2A5EA0(&main_view, arg < 0 ? NULL : &query_objects[arg]);
    case 5: return ps2_func_2A5F10(&main_view, arg);
    default: assert(0); return -1;
    }
}

float tribe_registration_info_distance(int object_index, int allow_tc, int *associated) {
    float result;
    assert(object_index >= 0 && object_index < 6);
    assert(ps2_func_29F260(&info_view, &query_objects[object_index],
                          allow_tc, associated, &result) == 1);
    return result;
}

void tribe_registration_player_config(int ai, int add, int remove,
                                      int mode, int type, int f1A2) {
    int id = query_masters[0].id;
    player_view.ai = ai ? &main_view : NULL;
    player_view.ai_add = add ? ps2_func_2A5EA0 : NULL;
    player_view.ai_remove = remove ? ps2_func_2A5F10 : NULL;
    query_world.mode = (uint8_t)mode;
    query_masters[0].type = (uint8_t)type;
    query_masters[0].f1A2 = (int16_t)f1A2;
    assert(id >= 0 && id < 750);
    registration_masters[id] = &query_masters[0];
}

int tribe_registration_player_call(int remove, int flag1, int flag4, int index) {
    return remove ?
        ps2_func_2E15D0(&player_view, &query_objects[0],
                        (uint8_t)flag1, (uint8_t)flag4, (int16_t)index) :
        ps2_func_2E14C0(&player_view, &query_objects[0],
                        (uint8_t)flag1, (uint8_t)flag4);
}

int32_t tribe_registration_player_word(int field, int index) {
    assert(index >= 0 && index < 750);
    switch(field) {
    case 0: return query_player.counts_a.by_id[index];
    case 1: return query_player.counts_b.by_id[index];
    case 2: return query_player.counts_a.by_class[index % 100];
    case 3: return query_player.counts_b.by_class[index % 100];
    case 4: return query_world.count;
    case 5: assert(index < 16);
        return query_world.objects[index] == NULL ? -1 :
            (int)(query_world.objects[index] - query_objects);
    case 6: return query_player.objects.count;
    case 7: return query_player.flag1_objects.count;
    case 8: return query_player.flag4_objects.count;
    case 9: assert(index < 2); return registration_special[index].count;
    default: assert(0); return -1;
    }
}

static void test_full_info_and_tribe_player_registration(void) {
    int associated;
    float distance;
    tribe_registration_info_reset();
    tribe_registration_query_object(0, 1, 50, 7, 1, 0);
    tribe_registration_query_object(1, 2, 109, 3, 1, 0);
    tribe_registration_query_float(1, 0, 10);
    tribe_registration_query_float(1, 1, 10);
    tribe_registration_info_ids(1, 1, 8);
    tribe_registration_info_id(1, 0, 2);
    distance = tribe_registration_info_distance(0, 1, &associated);
    assert(associated == 2 && distance > 14 && distance < 15);
    assert(tribe_registration_info_call(3, 0) == 1);
    assert(info_view.resources[0].count == 1 && resource_inline[0][0].id == 1 &&
           resource_inline[0][0].score == 28 && resource_inline[0][0].associated_id == 2 &&
           resource_inline[0][0].distance == 14 && resource_inline[0][0].reserved == 0x55 &&
           info_view.f1CBC == 1);
    assert(tribe_registration_info_call(3, 0) == 1 && info_view.resources[0].count == 1);
    tribe_registration_query_object(0, 1, 20, 4, 1, 0);
    tribe_registration_info_object(0, 1, 99);
    assert(tribe_registration_info_call(0, 0) == 1);
    assert(info_objects[0].owner == 3 && info_master_counts[20] == 1 && info_view.f1C88 == 0);
    tribe_registration_info_reset();
    tribe_registration_query_object(0, 1, 20, 42, 1, 0);
    tribe_registration_player_config(1, 1, 1, 2, 80, 0);
    assert(tribe_registration_player_call(0, 0, 0, -1) == 0);
    assert(query_player.objects.count == 1 && registration_special[0].count == 1 &&
           registration_special[1].count == 1 && info_master_counts[20] == 1 &&
           info_known_view.count == 1 && query_world.count == 7);
    assert(tribe_registration_player_call(1, 0, 0, 0) == 1);
    assert(query_player.objects.count == 0 && registration_special[0].count == 0 &&
           registration_special[1].count == 0 && info_master_counts[20] == 0 &&
           info_known_view.count == 0 && query_world.objects[1] == NULL);
    tribe_registration_info_reset();
    tribe_registration_query_object(0, 1, 20, 3, 1, 0);
    tribe_registration_player_config(1, 0, 1, 2, 80, 0);
    assert(tribe_registration_player_call(0, 0, 0, -1) == -1);
    assert(query_player.objects.count == 1 && info_known_view.count == 0);
    tribe_registration_info_reset();
    tribe_registration_query_object(0, 1, 20, 11, 1, 0);
    tribe_registration_player_config(1, 0, 0, 2, 80, 0);
    assert(tribe_registration_player_call(0, 0, 0, -1) == 0);
    assert(registration_special[1].count == 0 && info_known_view.count == 0);
    assert(tribe_registration_player_call(1, 0, 0, 0) == 1);
    tribe_registration_info_reset();
    tribe_registration_query_object(0, 1, 20, 3, 1, 0);
    tribe_registration_player_config(1, 1, 0, 2, 80, 0);
    assert(tribe_registration_player_call(0, 0, 0, -1) == 0);
    assert(tribe_registration_player_call(1, 0, 0, 0) == -1);
    assert(query_player.objects.count == 1);
    tribe_registration_info_reset();
}

static void test_shared_current_behavior_queries(void) {
    ps2_behavior_state_t state = {0};
    ps2_behavior_slot_t slot = {.state = &state};
    tribe_registration_query_reset();
    query_objects[0].fC8 = &slot;
    ps2_func_1471B0(&state, 0x2BE);
    ps2_func_14BD90(&state, 4, 42, 0, 0, 0);
    assert(tribe_registration_query(1, -1, -1, 0x2BE, -1, 4, 42, -1, -1) == 1);
    ps2_func_1471B0(&state, 0x2BB);
    assert(tribe_registration_query(1, -1, -1, 0x2BE, -1, -1, -1, -1, -1) == 0);
    assert(tribe_registration_query(1, -1, -1, 0x2BB, -1, 4, 42, -1, -1) == 1);
    query_objects[0].fC8 = &query_heads[0];
}

static void test_squared_footprint_distance(void) {
    ps2_object_master_t footprint = {.size_x = 1, .size_y = 2};
    ps2_object_t target = {.master = &footprint};
    float squared = 91;
    assert(ps2_func_269220(&target, 3, 5, NAN, &squared) == 1 && squared == 13);
    assert(ps2_func_269220(&target, 0.5f, 1, 0, &squared) == 1 && squared == 0);
    assert(ps2_func_269220(&target, NAN, 5, 0, &squared) == 1 && isnan(squared));
    target.master = NULL;
    squared = 91;
    assert(ps2_func_269220(&target, 3, 5, 0, &squared) == -1 && squared == 91);
}

int main(void) {
    test_build_matching_and_notification();
    test_locations_and_list_terminators();
    test_exact_positions_and_conversion();
    test_missing_bindings_are_not_success();
    test_build_removal_and_membership();
    test_real_query_and_tactical_registration();
    test_real_tactical_removal();
    test_full_info_and_tribe_player_registration();
    test_shared_current_behavior_queries();
    test_squared_footprint_distance();
    puts("TRIBE AI registration prerequisites: passed");
    return 0;
}
