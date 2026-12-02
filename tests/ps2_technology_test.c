#include "ps2_technology.h"
#include "ps2_tribe.h"
#include "ps2_visibility.h"
#include "ps2_sprite.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

enum { CAPACITY = 410 };
static ps2_technology_state_t states[CAPACITY];
static ps2_technology_definition_t records[CAPACITY];
static float resources[100];
static int16_t count, table_count;
static int32_t player_id = 1, cheat;
static uint8_t civ = 2, app_flags[4];
static ps2_technology_app_view_t app = {
    &app_flags[0], &app_flags[1], &app_flags[2], &app_flags[3]
};
static const ps2_technology_app_view_t *live_app = &app;
static int calls, call_ids[8];
static float call_amounts[8];
static int fail_resource;
static ps2_event_t event_pool[PS2_EVENT_POOL_COUNT], *event_head;
static int32_t event_gate = 1;
static uint32_t event_time = 17;
static ps2_event_view_t event_view = {
    &event_head, event_pool, PS2_EVENT_POOL_COUNT, &event_gate, &event_time
};

static void put(size_t id, size_t offset, int16_t value) {
    records[id].bytes[offset] = (uint8_t)value;
    records[id].bytes[offset + 1] = (uint8_t)((uint16_t)value >> 8);
}

static int resource(void *self, int16_t id, float amount, uint32_t mode) {
    assert(self == resources && mode == 0 && calls < 8);
    call_ids[calls] = id;
    call_amounts[calls++] = amount;
    return fail_resource ? -1 : 1;
}

static ps2_technology_command_t commands[8][8];
static const ps2_technology_command_t *command_pointers[8];
static int16_t command_counts[8];
static int32_t effect_count = 8;
static ps2_technology_program_view_t programs[8];
static const ps2_technology_effect_view_t effects = {programs, &effect_count, 8};
static uint8_t enabled[8], locked[8];
static ps2_technology_master_view_t masters[8];
static ps2_technology_view_t view;

static ps2_technology_player_view_t player = {
    .self = resources, .id = &player_id, .cheat_resources = &cheat,
    .civilization = &civ, .resources = resources, .resource_capacity = 100,
    .add_resource = resource, .events = &event_view, .technology = &view,
    .masters = masters, .master_capacity = 8
};
static ps2_technology_table_view_t table = {
    records, CAPACITY, &table_count, &effects
};
static ps2_technology_view_t view = {
    states, CAPACITY, &count, &table, &player, &live_app
};

static void reset(int16_t size) {
    int i, j;
    memset(states, 0, sizeof(states));
    memset(records, 0, sizeof(records));
    memset(resources, 0, sizeof(resources));
    memset(app_flags, 0, sizeof(app_flags));
    calls = fail_resource = cheat = 0;
    memset(commands, 0, sizeof(commands));
    memset(command_counts, 0, sizeof(command_counts));
    memset(enabled, 0, sizeof(enabled));
    memset(locked, 0, sizeof(locked));
    for(i = 0; i < 8; ++i) {
        command_pointers[i] = commands[i];
        programs[i] = (ps2_technology_program_view_t){
            &command_counts[i], &command_pointers[i], 8
        };
        masters[i] = (ps2_technology_master_view_t){&enabled[i], &locked[i]};
    }
    event_head = NULL;
    memset(event_pool, 0, sizeof(event_pool));
    count = table_count = size;
    for(i = 0; i < CAPACITY; ++i) {
        for(j = 0; j < 6; ++j) put((size_t)i, 4 + (size_t)j * 2, -1);
        put((size_t)i, 0x20, 10);
        put((size_t)i, 0x22, -1);
        put((size_t)i, 0x36, -1);
    }
}

static void grants_and_recalculation(void) {
    reset(4);
    put(1, 4, 0); put(1, 0x10, 1); put(1, 0x20, 0);
    put(2, 4, 1); put(2, 0x10, 1); put(2, 0x20, 0);
    put(3, 4, 2); put(3, 0x10, 1);
    assert(ps2_func_2D34A0(&view, 0) == 1);
    assert(states[0].status == 3 && states[1].status == 3 &&
           states[2].status == 3 && states[3].status == 1);
    assert(resources[39] == 0.0f);
    states[3].progress = 10;
    assert(ps2_func_2D42A0(&view) == 1 && states[3].status == 3);
    assert(resources[39] == 1.0f);
    assert(ps2_func_2D34A0(&view, 0) == 0);
    assert(ps2_func_2D3430(&view, 0) == 1 && states[0].status == 1);
    assert(ps2_func_2D3430(&view, -1) == 0);
    states[0].status = -1;
    assert(ps2_func_2D3430(&view, 0) == 0);
    reset(1);
    states[0].status = 2;
    assert(ps2_func_2D42A0(&view) == 1 && states[0].status == 2 &&
           resources[39] == 0.0f);
    reset(1);
    states[0].progress = NAN;
    assert(ps2_func_2D42A0(&view) == 1 && states[0].status == 1);
}

static void timed_work_and_cancellation(void) {
    int16_t failure = 0;
    reset(2);
    states[0].status = 1;
    states[0].cost_delta[0] = 1;
    states[0].time_delta = -2;
    put(0, 0x36, 109);
    put(0, 0x14, 3);
    put(0, 0x1A, 10);
    records[0].bytes[0x3C] = 1;
    resources[85] = 1.5f;
    resources[3] = 15.0f;
    assert(ps2_func_2D3EA0(&view, 0, 1, &failure, 109) == 0 && failure == -1);
    assert(resources[3] == 15.0f && states[0].status == 1);
    resources[3] = 50.0f;
    assert(ps2_func_2D3EA0(&view, 0, 1, NULL, 68) == 0);
    assert(ps2_func_2D3EA0(&view, 0, 0, NULL, 109) == 1);
    assert(resources[3] == 50.0f && states[0].status == 1);
    assert(ps2_func_2D3EA0(&view, 0, 1, NULL, 109) == 1);
    assert(resources[3] == 34.0f && states[0].status == 2);
    assert(ps2_func_2D3EA0(&view, 0, 1, NULL, 109) == 0 && resources[3] == 34.0f);
    resources[86] = 0.5f;
    put(1, 4, 0);
    put(1, 0x10, 1);
    assert(ps2_func_2D3790(&view, 0, 2.0f) == 1);
    assert(states[0].progress == 2.0f && states[0].status == 2 &&
           states[1].status == 0);
    assert(ps2_func_2D3790(&view, 0, 1.0f) == 0);
    assert(states[0].status == 3 && states[1].status == 1);
    assert(ps2_func_2D3790(&view, 0, 4.0f) == 0 && states[0].progress == 3.0f);

    reset(102);
    resources[85] = 1.5f;
    states[0].status = 2;
    states[0].progress = 4.0f;
    states[0].cost_delta[0] = 1;
    put(0, 0x14, 3);
    put(0, 0x1A, 10);
    records[0].bytes[0x3C] = 1;
    states[101] = states[0];
    records[101] = records[0];
    assert(ps2_func_2D4110(&view, 0, 1) == 1 && resources[3] == 16.0f);
    assert(states[0].progress == 0.0f && states[0].status == 1);
    assert(ps2_func_2D4110(&view, 0, 1) == 1 && resources[3] == 16.0f);
    assert(ps2_func_2D4110(&view, 101, 1) == 1 && resources[3] == 27.0f);
    states[0].status = 2;
    assert(ps2_func_2D4110(&view, 0, 0) == 1 && resources[3] == 27.0f && calls == 0);
}

static void availability_and_services(void) {
    int i;
    reset(409);
    for(i = 0; i < count; ++i) states[i].status = -1;
    states[0].status = states[408].status = 0;
    put(0, 0x12, civ);
    app_flags[0] = app_flags[2] = 1;
    assert(ps2_func_2D42A0(&view) == 1);
    assert(states[0].status == -1 && states[408].status == -1 &&
           resources[39] == 1.0f);
    reset(1);
    put(0, 0x12, civ + 1);
    assert(ps2_func_2D42A0(&view) == 1 && states[0].status == -1);
    reset(2);
    put(0, 0x22, 7);
    commands[7][0] = (ps2_technology_command_t){.opcode = 2, .unit_class = 42};
    command_counts[7] = 1;
    assert(ps2_func_2D34A0(&view, 0) == 1 && enabled[0] == 42);
    reset(103);
    cheat = 1;
    assert(ps2_func_2D34A0(&view, 102) == 1);
    assert(event_head == event_pool && event_head->kind == 1 &&
           event_head->timestamp == event_time && event_head->value == 0 &&
           calls == 4 && call_ids[0] == 0 &&
           call_ids[1] == 1 && call_ids[2] == 3 && call_ids[3] == 2);
    assert(call_amounts[0] == 500);
    reset(105);
    cheat = 1;
    assert(ps2_func_2D34A0(&view, 104) == 1 && event_head == NULL && calls == 4);
    assert(call_ids[0] == 91 && call_ids[1] == 92 &&
           call_ids[2] == 94 && call_ids[3] == 93);
    reset(1);
    put(0, 0x36, 0); records[0].bytes[0x3F] = 1;
    put(0, 0x14, 0); put(0, 0x1A, 100); records[0].bytes[0x3C] = 1;
    resources[85] = 0.5f;
    assert(ps2_func_2D34A0(&view, 0) == 1 && calls == 2);
    assert(call_ids[0] == 21 && call_amounts[0] == 1 &&
           call_ids[1] == 99 && call_amounts[1] == 50);
    states[0].status = 0; fail_resource = 1; calls = 0;
    assert(ps2_func_2D34A0(&view, 0) == -1 && states[0].status == 3 && calls == 1);
}

static void costs_and_errors(void) {
    int16_t r0, c0, r1, c1, r2, c2;
    reset(1);
    put(0, 0x14, 2); put(0, 0x1A, 32767); records[0].bytes[0x3C] = 1;
    states[0].cost_delta[0] = 1; resources[85] = 2;
    assert(ps2_func_2D3880(&view, 0, &r0, &c0, &r1, &c1, &r2, &c2) == 1);
    assert(r0 == -1 && c0 == 0 && r1 == -1 && c1 == 0 && r2 == -1 && c2 == 0);
    put(0, 0x1A, 10); states[0].cost_delta[0] = 1;
    resources[85] = NAN;
    assert(ps2_func_2D3880(&view, 0, &r0, &c0, &r1, &c1, &r2, &c2) == 1);
    assert(r0 == -1 && c0 == 0);
    put(1, 0x22, -1);
    assert(ps2_func_2D2E40(&table, 1, &player) == 1); /* inclusive bound */
    assert(ps2_func_2D2E40(&table, 2, &player) == 0);
    put(0, 0x22, 7); table.effects = NULL;
    assert(ps2_func_2D34A0(&view, 0) == -1 && states[0].status == 3);
    table.effects = &effects;
    assert(ps2_func_2D3430(NULL, 0) == -1);
    assert(ps2_func_2D3880(&view, 0, NULL, &c0, &r1, &c1, &r2, &c2) == -1);
    reset(1);
    put(0, 4, CAPACITY); put(0, 0x10, 1);
    assert(ps2_func_2D42A0(&view) == -1);
}

typedef struct {
    int32_t id;
    uint8_t state;
    int allies[4], queries;
    float resources[100];
} population_fixture_t;

static int ally(void *self, int32_t other, int *result) {
    population_fixture_t *p = self;
    assert(other >= 0 && other < 4);
    ++p->queries;
    *result = p->allies[other];
    return 1;
}

static void population_cost(void) {
    population_fixture_t data[4] = {0};
    ps2_technology_player_view_t players[4] = {{0}};
    ps2_technology_player_view_t *slots[4];
    ps2_technology_player_view_t *saved = view.player;
    int16_t world_count = 4;
    ps2_technology_world_view_t world = {&world_count, slots, 4};
    int32_t result;
    int16_t r0, c0, r1, c1, r2, c2;
    int i;
    reset(409);
    for(i = 0; i < 4; ++i) {
        data[i].id = i;
        players[i].self = &data[i];
        players[i].id = &data[i].id;
        players[i].state = &data[i].state;
        players[i].world = &world;
        players[i].resources = data[i].resources;
        players[i].resource_capacity = 100;
        players[i].is_ally = ally;
        slots[i] = &players[i];
    }
    data[2].resources[37] = 100.9f;
    data[3].resources[37] = 60.2f;
    assert(ps2_func_2E6DB0(&players[1], &result) == 1 && result == 160);
    assert(data[1].queries == 2 && data[2].queries == 0);
    data[1].allies[2] = data[2].allies[1] = 1;
    assert(ps2_func_2E6DB0(&players[1], &result) == 1 && result == 60);
    data[3].state = 1;
    assert(ps2_func_2E6DB0(&players[1], &result) == 1 && result == 0);
    data[3].state = 0;
    data[1].allies[2] = 0;
    view.player = &players[1];
    put(408, 0x14, 0); put(408, 0x1A, 10); records[408].bytes[0x3C] = 1;
    assert(ps2_func_2D3880(&view, 408, &r0, &c0, &r1, &c1, &r2, &c2) == 1);
    assert(r0 == 0 && c0 == 1500); /* default multiplier1, population clamp150 */
    states[408].status = 1;
    data[1].resources[0] = 1499.0f;
    assert(ps2_func_2D3EA0(&view, 408, 1, NULL, -1) == 0);
    data[1].resources[0] = 1500.0f;
    assert(ps2_func_2D3EA0(&view, 408, 1, NULL, -1) == 1 &&
           data[1].resources[0] == 0.0f && states[408].status == 2);
    data[2].resources[37] = data[3].resources[37] = -100;
    assert(ps2_func_2D3880(&view, 408, &r0, &c0, &r1, &c1, &r2, &c2) == 1);
    assert(c0 == 10);              /* nonpositive population becomes1 */
    players[1].is_ally = NULL;
    assert(ps2_func_2E6DB0(&players[1], &result) == -1);
    view.player = saved;
}

static int real_add(void *self, int16_t id, float amount, uint32_t mode) {
    return ps2_tribe_add_resource(self, id, amount, mode);
}

static void effect_programs(void) {
    ps2_technology_player_view_t saved = player;
    ps2_object_player_t live = {0};
    ps2_tribe_resource_view_t tribe = {0};
    int i;
    reset(4);
    live.resources = resources;
    live.resource_count = 100;
    live.tribe_resources = &tribe;
    player.self = &live;
    player.add_resource = real_add;
    player.set_resource = ps2_technology_tribe_set_resource;
    /* Disable is deliberately last: the first pass must still finish it
     * before every resource/master opcode in the second pass. */
    commands[0][0] = (ps2_technology_command_t){
        .opcode = 1, .unit = 21, .value = 12
    };
    commands[0][1] = (ps2_technology_command_t){
        .opcode = 1, .unit = 21, .unit_class = -1, .value = 3
    };
    commands[0][2] = (ps2_technology_command_t){
        .opcode = 2, .unit = 1, .unit_class = 258
    };
    commands[0][3] = (ps2_technology_command_t){.opcode = 102, .value = 1.99f};
    command_counts[0] = 4;
    assert(ps2_func_1AED60(&effects, 0, &player) == 1);
    assert(states[1].status == -1 && resources[21] == 15 && enabled[1] == 2);
    locked[1] = 1;
    commands[0][2].unit_class = 7;
    assert(ps2_func_1AEAE0(&effects, 0, &player) == 1 && enabled[1] == 2);
    assert(ps2_func_2E05F0(&player, 1, 0x10000) == 1 && states[1].status == 0);
    for(i = 0; i < 4; ++i) states[i].status = i;
    commands[0][0] = (ps2_technology_command_t){.opcode = 102, .value = 65535};
    command_counts[0] = 1;
    assert(ps2_func_1AED60(&effects, 0, &player) == 1);
    assert(states[0].status == -1 && states[1].status == -1 &&
           states[2].status == -1 && states[3].status == 3);
    assert(ps2_func_2D4A30(&view, -2) == 1 && states[0].status == 0 &&
           states[3].status == 3);
    commands[0][0].value = -1.99f; /* SDK truncation -1 is the sole skip. */
    assert(ps2_func_1AED60(&effects, 0, &player) == 1 && states[0].status == 0);
    commands[0][0].value = NAN;
    assert(ps2_func_1AED60(&effects, 0, &player) == 1 && states[0].status == -1);
    commands[0][0] = (ps2_technology_command_t){
        .opcode = 1, .unit = 33, .value = 9
    };
    command_counts[0] = 2;
    for(i = 0; i < 6; ++i) {
        if(i == 1 || i == 2) continue;
        commands[0][1].opcode = (uint8_t)i;
        assert(ps2_func_1AED60(&effects, 0, &player) == -1 && resources[33] == 9);
    }
    commands[0][1].opcode = 255;
    assert(ps2_func_1AED60(&effects, 0, &player) == 1);
    assert(ps2_func_1AED60(&effects, -1, NULL) == 1);
    {
        const ps2_technology_effect_view_t empty = {NULL, &effect_count, 0};
        assert(ps2_func_1AED60(&empty, 0, NULL) == 1);
        assert(ps2_func_1AEAE0(&empty, 0, NULL) == 1);
    }
    commands[0][1] = (ps2_technology_command_t){.opcode = 2, .unit = 8};
    assert(ps2_func_1AEAE0(&effects, 0, &player) == -1);
    player = saved;
}

static int panel_reads, notifications;
static const ps2_tribe_panel_view_t *absent_panel(void *self) {
    assert(self == &panel_reads);
    ++panel_reads;
    return NULL;
}

static int resource_notification(void *self, int32_t event_id, int32_t argument,
                                  int32_t a3, int32_t t0, int32_t t1) {
    assert(self == &panel_reads && event_id == 139 && argument == 0 &&
           a3 == 0 && t0 == 0 && t1 == 0);
    ++notifications;
    return 1;
}

static void resource_set_paths(void) {
    ps2_object_player_t live = {0}, *players[] = {&live};
    ps2_object_registry_t world = {0};
    ps2_tribe_player_fields_t fields = {0};
    ps2_tribe_app_view_t app_view = {
        &panel_reads, absent_panel, absent_panel, resource_notification
    };
    ps2_tribe_resource_view_t tribe = {&fields, 1, &app_view};
    float values[184] = {0};
    live.resources = values;
    live.resource_count = 184;
    live.registry = &world;
    world.player_count = 1;
    world.players = players;
    panel_reads = notifications = 0;
    assert(ps2_func_2E2950(&live, &tribe, 50, 7) == 1);
    assert(fields.shared_los == 1 && values[50] == 7 && panel_reads == 2);
    assert(ps2_func_2E2950(&live, &tribe, 183, 3) == 1);
    assert(values[183] == 3 && panel_reads == 4 && notifications == 1);
    assert(ps2_func_2E2950(&live, NULL, 183, 9) == -1 && values[183] == 9);
    live.resource_f00 = 1;
    live.resource_f5C[0] = 0.5f;
    assert(ps2_func_204090(&live, 0, 10) == 1 && live.resource_f4C[0] == 5);
    assert(ps2_func_204090(&live, 0, -1) == 1 && live.resource_f4C[0] == 0);
    assert(ps2_func_204090(&live, 0, NAN) == 1 && isnan(live.resource_f4C[0]));
    assert(ps2_func_204090(&live, -1, 0) == 1);
    assert(ps2_func_204090(&live, 184, 0) == 1);
}

static void master_attributes(void) {
    uint8_t byte = 255;
    int16_t hitpoints = 32767, capacity = -10;
    float los = 3, x = 4, y = 5, resource_amount = 10.75f;
    float speed = 1, b0 = 2, d0 = 3, d4 = 4;
    ps2_technology_master_attributes_t fields = {
        &byte, &los, &x, &y, &hitpoints, &capacity, &resource_amount,
        &speed, &b0, &d0, &d4
    };
    assert(ps2_func_1C6E40(&fields, 0x100, 1.99f) == 1 && hitpoints == -32768);
    assert(ps2_func_1C6E40(&fields, 2, 1.99f) == 1 && byte == 0);
    assert(ps2_func_1C6D60(&fields, 2, -1) == 1 && byte == 0);
    assert(ps2_func_1C6E40(&fields, 21, -1.99f) == 1 && resource_amount == 9.75f);
    assert(ps2_func_1C6F60(&fields, 14, 0.25f) == 1 && capacity == -2);
    assert(ps2_func_1C6F60(&fields, 21, 0.5f) == 1 && resource_amount == 5);
    assert(ps2_func_1C27C0(&fields, 0x10D, 7) == 1 && d4 == 7);
    assert(ps2_func_1C2810(&fields, 23, 2) == 1 && d0 == 5);
    assert(ps2_func_1C2870(&fields, 6, 3) == 1 && b0 == 6);
    assert(ps2_func_1C58B0(&fields, 5, 9) == 1 && speed == 9);
    assert(ps2_func_1C58F0(&fields, 1, 0.5f) == 1 && los == 3.5f);
    assert(ps2_func_1C5930(&fields, 4, 2) == 1 && y == 10);
    assert(ps2_func_1C2F10(&fields, 3, 7) == 1 && x == 7);
    assert(ps2_func_1C2F50(&fields, 5, -1) == 1 && speed == 8);
    assert(ps2_func_1C2F90(&fields, 5, 0.5f) == 1 && speed == 4);
    assert(ps2_func_1C6D60(&fields, 0, NAN) == 1 && hitpoints == 0);
    assert(ps2_func_1C6D60(&fields, 21, INFINITY) == 1 &&
           resource_amount == 2147483648.0f);
    fields.f3E = NULL;
    assert(ps2_func_1C2870(&fields, 0, 1) == -1);
    assert(ps2_func_1C2870(&fields, 255, 1) == 1);
    assert(ps2_func_1C6D60(NULL, 0, 1) == -1);
}

static void attached_unit_accounting(void) {
    ps2_object_master_t parent_master = {.type = 80, .unit_class = 0};
    ps2_object_master_t child_master = {.type = 70, .unit_class = 36};
    ps2_object_master_t projectile_master = {.type = 60};
    const ps2_object_master_t *slots[] = {
        &parent_master, &child_master, &projectile_master
    };
    ps2_object_player_t owner = {.master = slots, .master_count = 3};
    ps2_object_t parent = {.master = &parent_master, .owner = &owner, .f120 = 10};
    ps2_object_t child = {.master = &child_master, .owner = &owner};
    ps2_object_t sibling = {.master = &child_master, .owner = &owner};
    ps2_technology_attack_t own[] = {{3, 8}, {4, 4}, {1, 99}};
    ps2_technology_attack_t carried[] = {{3, 3}, {4, 1}};
    ps2_technology_attack_t projectile[] = {{3, 16}, {4, 200}};
    const ps2_technology_attack_t *attacks[] = {own, carried, projectile};
    int16_t counts[] = {3, 2, 2};
    int32_t ids[] = {-1, -1, -1};
    float gate[] = {2, 2, 2}, divisor[] = {2, 2, 2}, rate, amount = 5;
    ps2_technology_cargo_master_t masters[] = {
        {&parent_master, &gate[0], &divisor[0], &ids[0], &counts[0], &attacks[0], 3},
        {&child_master, &gate[1], &divisor[1], &ids[1], &counts[1], &attacks[1], 2},
        {&projectile_master, &gate[2], &divisor[2], &ids[2], &counts[2], &attacks[2], 2}
    };
    const ps2_technology_cargo_view_t view = {masters, 3};
    parent.f20 = &child;
    child.f20 = &sibling;
    assert(ps2_func_2786F0(&view, &parent, &rate) == 1 && rate == 6);
    ids[0] = 2;
    assert(ps2_func_2786F0(&view, &parent, &rate) == 1 && rate == 8);
    attacks[2] = NULL;
    assert(ps2_func_2786F0(&view, &parent, &rate) == 1 && rate == 0);
    attacks[2] = projectile;
    parent_master.unit_class = 4;
    assert(ps2_func_2786F0(&view, &parent, &rate) == 1 && rate == 2.5f);
    parent_master.unit_class = 0;
    ids[0] = -1;
    assert(ps2_func_278900(&view, &child, &amount, 4) == 1 && amount == 4.5f);
    assert(ps2_func_278870(&view, &child, &amount, 4) == 1 && amount == 5);
    assert(ps2_func_278EE0(&view, &parent) == 1 &&
           fabsf(parent.f120 - (10.0f - 2.0f / 6.0f - 2.0f / 6.0f)) < 0.00001f);
    assert(ps2_func_278FA0(&view, &parent) == 1 && parent.f120 == 10);
    {
        uint32_t bits;
        divisor[0] = NAN;
        assert(ps2_func_278EE0(&view, &parent) == 1 && isnan(parent.f120));
        memcpy(&bits, &parent.f120, sizeof(bits));
        assert((bits & 0x80000000u) == 0);
        divisor[0] = 2;
        parent.f120 = 10;
    }
    parent.f1C = &child;
    assert(ps2_func_278EE0(NULL, &parent) == 1 && parent.f120 == 10);
    parent.f1C = NULL;
    masters[1].attack_capacity = 1;
    assert(ps2_func_278EE0(&view, &parent) == -1 && parent.f120 == 10);
    masters[1].attack_capacity = 2;
    sibling.master = &projectile_master;
    projectile_master.type = 70;
    masters[2].attack_capacity = 1;
    assert(ps2_func_278EE0(&view, &parent) == -1 &&
           parent.f120 == 10.0f - 2.0f / 6.0f);
    masters[2].attack_capacity = 2;
    sibling.master = &child_master;
    projectile_master.type = 60;
    gate[1] = 1;
    assert(ps2_func_2786F0(&view, &child, &rate) == 1 && rate == 0);
    child_master.unit_class = 4;
    assert(ps2_func_2786F0(&view, &child, &rate) == 1 && rate == 2.5f);
    divisor[1] = 0;
    assert(ps2_func_2786F0(&view, &child, &rate) == 1 && rate == 0);
    child_master.unit_class = 1;
    assert(ps2_func_278870(NULL, &child, NULL, 1) == 1);
    assert(ps2_func_2786F0(NULL, &child, &rate) == -1);
    assert(ps2_func_278FA0(&view, NULL) == -1);
}

static void combat_attributes(void) {
    ps2_technology_attack_t armor[] = {{1, 7}, {3, 32767}, {3, -32768}, {-1, -9}};
    ps2_technology_attack_t attacks[] = {{1, 7}, {3, 9}, {3, -3}, {-1, -9}};
    ps2_technology_attack_t *armor_pointer = armor, *attack_pointer = attacks;
    int16_t count = 4, fF6 = 19, f104 = -1, f106 = 32767;
    uint8_t fE8 = 250, f12C = 99;
    float fF8 = 2, fFC = 3, f100 = 4, f118 = 5, speed = 1;
    ps2_technology_master_attributes_t scalar = {.fA4 = &speed};
    ps2_technology_combat_attributes_t fields = {
        &scalar, &fF8, &fFC, &f100, &f118, &fF6, &f104, &f106, &fE8, &f12C,
        &armor_pointer, &attack_pointer, &count, &count, 4, 4
    };
    assert(ps2_func_1C3B70(&fields, 8, 3 * 256 + 2) == 1 && armor[3].amount == 2);
    assert(ps2_func_1C3CB0(&fields, 8, 3 * 256 + 2) == 1 &&
           armor[1].amount == -32767 && armor[2].amount == -32768);
    assert(ps2_func_1C3F00(&fields, 8, 3 * 256 + 50) == 1 &&
           armor[1].amount == -16383);
    assert(ps2_func_1C3B70(&fields, 9, 256 + 1) == 1 && attacks[1].amount == 1);
    assert(ps2_func_1C3CB0(&fields, 9, 256 + 5) == 1 && attacks[0].amount == 12);
    assert(ps2_func_1C3B70(&fields, 16, 65537) == 1 && f104 == 1);
    assert(ps2_func_1C3CB0(&fields, 16, 1.99f) == 1 && f104 == 2);
    assert(ps2_func_1C3CB0(&fields, 18, -3.9f) == 1 && fF6 == -3);
    assert(ps2_func_1C3F00(&fields, 18, 0.5f) == 1 && fF6 == -1);
    assert(ps2_func_1C3B70(&fields, 15, -1) == 1 && fE8 == 0);
    assert(ps2_func_1C3CB0(&fields, 15, -1) == 1 && fE8 == 255);
    assert(ps2_func_1C3F00(&fields, 15, 0.5f) == 1 && fE8 == 128);
    assert(ps2_func_1C4EF0(&fields, 5, 2) == 1 && speed == 2);
    assert(ps2_func_1C4F60(&fields, 19, 7) == 1 && f12C == 7);
    assert(ps2_func_1C4FD0(&fields, 19, 0.5f) == 1 && f12C == 0);
    fields.armor_capacity = 1;
    assert(ps2_func_1C3B70(&fields, 8, 256 + 2) == -1 && armor[1].amount == -16383);
    armor_pointer = NULL;
    fields.armor_count = NULL;
    assert(ps2_func_1C3CB0(&fields, 8, 256 + 2) == 1);
    assert(ps2_func_1C3B70(NULL, 8, 0) == -1);
}

static void object_and_player_attributes(void) {
    static const ps2_object_vtable_t object_vtable = {0};
    ps2_object_master_t a = {.hitpoints = 10, .type = 10, .unit_class = 7, .speed = 1};
    ps2_object_master_t b = {.hitpoints = 10, .type = 20, .unit_class = 7, .speed = 2};
    const ps2_object_master_t *slots[] = {&a, &b};
    ps2_object_t objects[] = {
        {.vtable = &object_vtable, .master = &a, .hitpoints = 5},
        {.vtable = &object_vtable, .master = &b, .hitpoints = 4},
        {.vtable = &object_vtable, .master = &a, .hitpoints = 2}
    };
    ps2_object_t *primary[] = {&objects[0], &objects[0], &objects[1]};
    ps2_object_t *secondary[] = {&objects[0], &objects[2]};
    ps2_object_player_t owner = {
        .master = slots, .master_count = 2,
        .objects = {primary, 3, 3, 0}, .flag1_objects = {secondary, 2, 2, 0}
    };
    const ps2_technology_master_attributes_t scalar[] = {
        {.f3E = &a.hitpoints, .fA4 = &a.speed},
        {.f3E = &b.hitpoints, .fA4 = &b.speed}
    };
    ps2_technology_attribute_master_t masters[] = {
        {&a, 0x1C6D60, &scalar[0], NULL, NULL},
        {&b, 0x1C2F10, &scalar[1], NULL, NULL}
    };
    const ps2_technology_attribute_object_t binding = {&object_vtable, 0x267750};
    const ps2_technology_attribute_view_t attributes = {
        &owner, masters, 2, 2, &binding, 1, NULL
    };
    assert(ps2_func_204EA0(&attributes, 0, 7, 0, 15) == 1 &&
           a.hitpoints == 15 && b.hitpoints == 10 &&
           objects[0].hitpoints == 15 && objects[2].hitpoints == 3);
    assert(ps2_func_205160(&attributes, -1, 7, 0, 1) == 1 &&
           a.hitpoints == 16 && b.hitpoints == 11 && objects[0].hitpoints == 18);
    assert(ps2_func_205420(&attributes, 2, 7, 5, 2) == 1 && a.speed == 1 && b.speed == 4);
    slots[1] = NULL;
    assert(ps2_func_204EA0(&attributes, 1, 7, 0, 1) == 1 && a.hitpoints == 16);
    slots[1] = &b;
    masters[0].set_entry = 0xDEADBEEF;
    assert(ps2_func_204EA0(&attributes, 0, -1, 0, 8) == -1 &&
           a.hitpoints == 16 && objects[0].hitpoints == 2);
    masters[0].set_entry = 0x1C6D60;
    {
        const int16_t count = 1;
        const int32_t program_count = 1;
        const ps2_technology_command_t command = {.opcode = 5, .unit = 0, .value = 2};
        const ps2_technology_command_t *commands = &command;
        const ps2_technology_program_view_t program = {&count, &commands, 1};
        const ps2_technology_effect_view_t manager = {&program, &program_count, 1};
        ps2_technology_player_view_t target = {.self = &owner, .attributes = &attributes};
        assert(ps2_func_1AED60(&manager, 0, &target) == 1 &&
               a.hitpoints == 32 && objects[0].hitpoints == 16);
    }
    assert(ps2_func_273810(&objects[0], 102, 3) == 1 && objects[0].f120 == 3);
    assert(ps2_func_273840(&objects[0], 102, 2) == 1 && objects[0].f120 == 5);
    assert(ps2_func_273870(&objects[0], 102, 2) == 1 && objects[0].f120 == 10);
    assert(ps2_func_26E1E0(&objects[0], 17, 258) == 1 && objects[0].heading == 2);
    ps2_scn_tile_t tile = {0};
    objects[0].tile = &tile;
    objects[0].state = 2;
    assert(ps2_func_267750(&objects[0], 1, 3) == -1);
    objects[0].tile = NULL;
    assert(ps2_func_2678A0(&objects[0], 0, 0) == 1);
    assert(ps2_func_2679A0(&objects[0], 0, 0.5f) == 1);
    assert(ps2_func_2E3F00(NULL, 0, 0, 0, 1) == -1);
}

static void complete_base_copy(void) {
    ps2_graphic_t graphic = {0};
    ps2_sound_t sound = {0};
    ps2_object_damage_graphic_t damage[2] = {
        {.graphic = &graphic, .graphic_id = 1, .f04 = 255, .f05 = 128, .padding06 = {17, 91}},
        {.graphic_id = -1, .f04 = 17, .f05 = 2}
    };
    ps2_object_master_t a = {
        .id = -7, .f0C = 19, .unit_class = -10, .f41 = 255, .f42 = 4,
        .f43 = 7, .f8C = UINT32_C(0xFEDCBA98), .speed = 99, .build_time = 17
    };
    ps2_object_master_t b = {
        .id = 31, .base_id = 12, .type = 10, .f0C = -3, .unit_class = 5,
        .f41 = 128, .f42 = 1, .f43 = 2, .f8C = 9,
        .standing_graphic = &graphic, .creation_sound = &sound,
        .damage_graphics = damage, .damage_capacity = 2, .damage_count = 2,
        .padding79 = {0x12, 0x34, 0x56}, .speed = 2, .build_time = 3
    };
    const uint32_t nan = UINT32_C(0x7F800123);
    memcpy(&b.f94, &nan, 4);
    assert(ps2_func_1C6C20(&a, &b) == 1);
    assert(a.id == -7 && a.f0C == 19 && a.unit_class == -10 &&
           a.f41 == 255 && a.f42 == 4 && a.f43 == 7 && a.f8C == UINT32_C(0xFEDCBA98));
    assert(b.id == 31 && b.f0C == -7 && b.f41 == 1);
    assert(a.base_id == 12 && a.standing_graphic == &graphic && a.creation_sound == &sound &&
           a.damage_graphics == damage && a.damage_count == 2 && a.damage_capacity == 2);
    assert(memcmp(&a.f94, &nan, 4) == 0 && a.padding79[2] == 0x56 &&
           damage[0].padding06[1] == 91 && a.speed == 99 && a.build_time == 17);
    a.f41 = 0;
    a.f0C = 8;
    assert(ps2_func_1C6C20(&a, &a) == 1 && a.f41 == 1 && a.f0C == -7);
    b.damage_count = 0;
    assert(ps2_func_1C6C20(&a, &b) == 1 && a.damage_graphics == NULL &&
           b.damage_graphics == damage);
    b.damage_count = 2;
    b.standing_graphic_id = 0;
    b.secondary_graphic_id = b.dying_graphic_id = -1;
    b.creation_sound_id = 0;
    b.f2C_id = b.f34_id = b.f38_id = -1;
    {
        const ps2_graphic_t *graphics[] = {NULL, &graphic};
        const ps2_sound_t *sounds[] = {&sound};
        assert(ps2_object_master_bind_references(&b, graphics, 1, sounds, 1) == -1 &&
               b.standing_graphic == &graphic && damage[0].graphic == &graphic);
        assert(ps2_object_master_bind_references(&b, graphics, 2, sounds, 1) == 1 &&
               b.standing_graphic == NULL && b.creation_sound == &sound &&
               damage[0].graphic == &graphic && damage[1].graphic == NULL);
        assert(ps2_object_master_bind_references(&b, NULL, 0, NULL, 0) == 1 &&
               b.creation_sound == NULL && damage[0].graphic == NULL);
    }
    b.damage_capacity = 1;
    a.f41 = 7;
    assert(ps2_func_1C6C20(&a, &b) == -1 && a.f41 == 7 && b.f41 == 1);
    assert(ps2_func_1C6C20(NULL, &b) == -1);
}

static void complete_derived_copies(void) {
    int (*const copy[])(ps2_object_master_t *, ps2_object_master_t *) = {
        ps2_func_1C2ED0, ps2_func_1C49E0, ps2_func_1C5850
    };
    const uint8_t types[] = {20, 25, 30};
    const uint32_t snan = UINT32_C(0xFF800123), negative_zero = UINT32_C(0x80000000);
    ps2_graphic_t graphics[2] = {0};
    const ps2_graphic_t *bank[] = {&graphics[0], &graphics[1], NULL};
    for(unsigned i = 0; i < 3; ++i) {
        ps2_object_master_t source = {
            .type = types[i], .id = 17, .f0C = 19, .f41 = 0,
            .walking_graphic = &graphics[0], .secondary_walking_graphic = &graphics[1],
            .walking_graphic_id = 0, .secondary_walking_graphic_id = 1,
            .trail_master_id = -32768, .trail_mode = 255,
            .fBC = 10, .fC0 = 11, .fC4 = 12, .paddingB7 = 13
        };
        ps2_object_master_t destination = {
            .id = -7, .f0C = -3, .f41 = 255, .unit_class = -10,
            .walking_graphic = &graphics[1], .secondary_walking_graphic = NULL,
            .walking_graphic_id = 1, .secondary_walking_graphic_id = 2,
            .fB0 = 7, .trail_master_id = 23, .trail_mode = 24, .trail_spacing = 25,
            .fBC = -10, .fC0 = -11, .fC4 = -12, .paddingB7 = 91, .build_time = 99
        };
        memcpy(&source.speed, &snan, 4);
        memcpy(&source.fB0, &snan, 4);
        memcpy(&source.trail_spacing, &negative_zero, 4);
        assert(copy[i](&destination, &source) == 1);
        assert(memcmp(&destination.speed, &snan, 4) == 0 &&
               destination.id == -7 && destination.f0C == -3 && destination.f41 == 255 &&
               destination.unit_class == -10 && source.f0C == -7 && source.f41 == 1);
        assert(destination.fBC == -10 && destination.fC0 == -11 &&
               destination.fC4 == -12 && destination.paddingB7 == 91 &&
               destination.build_time == 99);
        if(i == 2) {
            assert(destination.walking_graphic == &graphics[0] &&
                   destination.secondary_walking_graphic == &graphics[1] &&
                   destination.walking_graphic_id == 0 &&
                   destination.secondary_walking_graphic_id == 1 &&
                   destination.trail_master_id == -32768 && destination.trail_mode == 255 &&
                   memcmp(&destination.fB0, &snan, 4) == 0 &&
                   memcmp(&destination.trail_spacing, &negative_zero, 4) == 0);
        } else {
            assert(destination.walking_graphic == &graphics[1] &&
                   destination.secondary_walking_graphic == NULL &&
                   destination.walking_graphic_id == 1 &&
                   destination.secondary_walking_graphic_id == 2 &&
                   destination.fB0 == 7 && destination.trail_master_id == 23 &&
                   destination.trail_mode == 24 && destination.trail_spacing == 25);
        }
        assert(copy[i](&source, &source) == 1 && source.f0C == 17 && source.f41 == 1 &&
               memcmp(&source.speed, &snan, 4) == 0);
        source.damage_count = 1;
        assert(copy[i](&destination, &source) == -1);
        assert(copy[i](NULL, &source) == -1 && copy[i](&destination, NULL) == -1);
    }
    ps2_object_master_t master = {
        .type = 30, .standing_graphic_id = -1, .secondary_graphic_id = -1,
        .dying_graphic_id = -1, .walking_graphic_id = 0, .secondary_walking_graphic_id = 3
    };
    assert(ps2_object_master_bind_references(&master, bank, 3, NULL, 0) == -1 &&
           master.walking_graphic == NULL);
    master.secondary_walking_graphic_id = 1;
    assert(ps2_object_master_bind_references(&master, bank, 3, NULL, 0) == 1 &&
           master.walking_graphic == bank[0] && master.secondary_walking_graphic == bank[1]);
    master.walking_graphic_id = -32768;
    master.secondary_walking_graphic_id = 2;
    assert(ps2_object_master_bind_references(&master, bank, 3, NULL, 0) == 1 &&
           master.walking_graphic == NULL && master.secondary_walking_graphic == NULL);
    master.walking_graphic_id = master.secondary_walking_graphic_id = 1;
    assert(ps2_object_master_bind_references(&master, bank, 3, NULL, 0) == 1);
    assert(ps2_object_master_bind_references(&master, NULL, 0, NULL, 0) == 1 &&
           master.walking_graphic == NULL && master.secondary_walking_graphic == NULL);
}

static void complete_family40_commands(void) {
    uint8_t blob[GENIE_MAX_UNITS + 120] = {0};
    ps2_graphic_t graphic = {0};
    ps2_sound_t sound = {0};
    const ps2_graphic_t *graphics[] = {&graphic};
    const ps2_sound_t *sounds[] = {&sound};
    const uint32_t nan = UINT32_C(0x7F800123);
    ps2_object_task_t initialized;
    memset(&initialized, 0x5A, sizeof(initialized));
    assert(ps2_func_2CBC10(&initialized, 65537) == &initialized &&
           initialized.data.id == 1 && initialized.data.f0E == -1 &&
           initialized.data.padding05 == 0x5A && initialized.data.padding13 == 0x5A &&
           initialized.data.padding29[2] == 0x5A && initialized.graphics[3] == NULL);
    assert(ps2_func_2CBCA0(&initialized, 65536) == 1 &&
           ps2_func_2CBCA0(&initialized, 32768) == 1);
    ps2_object_task_t *owned = ps2_func_2CC240(NULL, 65537, -32769);
    assert(owned != NULL && owned->data.id == 32767 &&
           ps2_func_2CBCA0(owned, 65537) == 1);
    assert(ps2_func_2CC240(NULL, 2, 0) == NULL);
    blob[3] = 1; blob[4] = 2;
    blob[6] = 1; blob[8] = 7; blob[65] = 1; blob[67] = 9;
    memcpy(blob + 8 + 19, &nan, 4);
    ps2_object_task_bank_t *bank = ps2_object_task_bank_load(blob, sizeof(blob),
                                                             graphics, 1, sounds, 1);
    assert(bank != NULL && bank->lists[0] == NULL &&
           bank->lists[3]->count == 2 && bank->lists[3]->methods == NULL);
    ps2_object_task_list_t *list = bank->lists[3];
    assert(list->tasks[0]->data.kind == 1 && list->tasks[0]->data.id == 7 &&
           list->tasks[1]->data.id == 9 &&
           memcmp(&list->tasks[0]->data.f1C, &nan, 4) == 0 &&
           list->tasks[0]->graphics[3] == &graphic && list->tasks[0]->sounds[1] == &sound);
    const ps2_object_task_t task_before = *list->tasks[0];
    blob[8 + 45] = 254; blob[8 + 46] = 255;
    assert(ps2_func_2CBCF0(list->tasks[0], blob + 8, 57, graphics, 1, sounds, 1, NULL) == -1 &&
           memcmp(list->tasks[0], &task_before, sizeof(task_before)) == 0);
    blob[8 + 45] = blob[8 + 46] = 0;
    assert(ps2_func_2CBCF0(list->tasks[0], blob + 8, 56, NULL, 0, NULL, 0, NULL) == -1 &&
           memcmp(list->tasks[0], &task_before, sizeof(task_before)) == 0);
    size_t used = 123;
    assert(ps2_func_2CC080(list, blob + 4, 119, graphics, 1, sounds, 1, &used) == -1 &&
           list->count == 2 && list->tasks[0]->data.id == 7 && used == 123);
    assert(ps2_object_task_bank_load(blob, sizeof(blob) - 1, NULL, 0, NULL, 0) == NULL);
    ps2_object_master_t a = {.id = -7, .paddingCF = 91, .fBC = 17, .build_time = 99};
    ps2_object_master_t b = {
        .type = 40, .id = 3, .base_id = 749, .fCC = -32768, .fCE = 255,
        .fD8 = -19, .fDA = 32767, .fDC = &sound, .fDC_id = 0, .fE0_id = -1
    };
    memcpy(&b.fD0, &nan, 4);
    assert(ps2_object_master_bind_tasks(&b, bank) == 1 && b.tasks == list);
    assert(ps2_func_1C2740(&a, &b) == 1 && a.id == -7 && b.f0C == -7 &&
           a.tasks == list && a.fDC == &sound && a.fDC_id == 0 && a.fE0 == NULL &&
           a.fD8 == -19 && a.fDA == 32767 && a.fCE == 255 && a.fCC == -32768 &&
           a.paddingCF == 91 && a.fBC == 17 && a.build_time == 99 &&
           memcmp(&a.fD0, &nan, 4) == 0);
    assert(ps2_func_1C2740(&b, &b) == 1 && b.tasks == list && b.f0C == 3);
    assert(ps2_func_1C2740(NULL, &b) == -1);
    b.id = -1;
    assert(ps2_object_master_bind_tasks(&b, bank) == -1 && b.tasks == list);
    assert(ps2_object_master_bind_tasks(&b, NULL) == 1 && b.tasks == NULL);
    uint8_t negative[] = {0, 128};
    assert(ps2_func_2CC080(list, negative, 2, NULL, 0, NULL, 0, &used) == 1 &&
           list->count == -32768 && list->tasks == NULL && used == 2);
    assert(ps2_func_2CC1A0(list) == 1 && list->count == 0 && list->tasks == NULL);
    blob[6] = 2;
    assert(ps2_func_2CC080(list, blob + 4, sizeof(blob) - 4,
                            NULL, 0, NULL, 0, NULL) == -1 && list->count == 0);
    ps2_object_task_bank_release(bank);
}

static void tribe_master_attributes(void) {
    ps2_technology_master_attributes_t scalar = {0};
    ps2_technology_combat_attributes_t combat = {.base = &scalar};
    int16_t ids[] = {0, 3, 0}, amounts[] = {32767, -10, -7};
    uint8_t modes[] = {1, 0, 255}, byte = 255;
    int16_t time = -7, field170 = -10;
    float field148 = 2;
    ps2_technology_tribe_master_attributes_t fields = {
        .base = &combat, .f13E = &time, .f170 = &field170,
        .f148 = &field148, .f145 = &byte
    };
    for(unsigned i = 0; i < 3; ++i)
        fields.costs[i] = (ps2_technology_cost_fields_t){&ids[i], &amounts[i], &modes[i]};
    assert(ps2_func_2D7860(&fields, 103, 1.99f) == 1 &&
           amounts[0] == -32768 && amounts[1] == -10 && amounts[2] == -6);
    assert(ps2_func_2D7A20(&fields, 100, 0.5f) == 1 &&
           amounts[0] == -16383 && amounts[1] == -10 && amounts[2] == -2);
    modes[1] = 2;
    assert(ps2_func_2D76C0(&fields, 105, 9.99f) == 1 &&
           amounts[1] == 9 && amounts[0] == -16383);
    assert(ps2_func_2D7860(&fields, 107, -1) == 1 && byte == 255);
    assert(ps2_func_2D7A20(&fields, 107, 0.5f) == 1 && byte == 128);
    assert(ps2_func_2D76C0(&fields, 101, -1.99f) == 1 && time == -1);
    assert(ps2_func_2D7860(&fields, 102, 3) == 1 && field148 == 5);
    assert(ps2_func_2D5A60(&fields, 17, -3.99f) == 1 && field170 == -3);
    assert(ps2_func_2D5AB0(&fields, 17, 1.99f) == 1 && field170 == -2);
    assert(ps2_func_2D5B10(&fields, 17, 100) == 1 && field170 == -2);
    fields.costs[0].id = NULL;
    fields.costs[1].amount = NULL;
    assert(ps2_func_2D76C0(&fields, 100, 4) == -1 &&
           amounts[0] == 4 && amounts[1] == 9 && amounts[2] == -2);
}

static void real_attribute_vision(void) {
    static ps2_object_registry_t registry;
    static ps2_visibility_t visibility;
    ps2_scn_tile_t tiles[25] = {{0}};
    ps2_scn_map_t map = {5, 5, tiles};
    uint32_t words[25] = {0};
    const ps2_object_vtable_t methods = {
        .reveal = ps2_func_26D960, .remove_vision = ps2_func_26DA20
    };
    ps2_object_player_t owner = {
        .registry = &registry, .number = 1, .visibility = &visibility
    };
    ps2_object_master_t master = {
        .type = 80, .id = 83, .los = 0, .size_x = 0.5f, .size_y = 0.5f
    };
    ps2_object_t object = {
        .vtable = &methods, .master = &master, .owner = &owner,
        .pool_type = 80, .state = 2, .x = 2, .y = 2, .tile = &tiles[12]
    };
    memset(&registry, 0, sizeof(registry));
    registry.map = &map;
    registry.visibility_tiles = words;
    registry.current_player = -1;
    assert(ps2_func_2083D0(&owner.explored_tiles, 25) == 1);
    assert(ps2_func_1374E0(&visibility, &map, &owner) == 1);
    assert(ps2_func_267750(&object, 1, 1) == 1 &&
           visibility.explored == 4 && owner.explored_tiles.count == 4);
    assert(ps2_func_2678A0(&object, 1, 1) == 1 &&
           visibility.explored == 4 && owner.explored_tiles.count == 4);
    {
        unsigned visible = 0;
        for(unsigned i = 0; i < 25; ++i)
            if(visibility.counts[i] != 255) {
                assert(visibility.counts[i] == 2);
                ++visible;
            }
        assert(visible == 4);
    }
    assert(ps2_func_2679A0(&object, 1, 2) == 1 && visibility.explored == 4);
    {
        const ps2_object_master_t *masters[] = {&master};
        ps2_object_t *objects[] = {&object};
        ps2_technology_master_attributes_t scalar = {.f1C = &master.los};
        ps2_technology_combat_attributes_t combat = {.base = &scalar};
        ps2_technology_tribe_master_attributes_t tribe = {.base = &combat};
        ps2_technology_attribute_master_t master_binding = {
            .identity = &master, .set_entry = 0x2D5A60, .tribe = &tribe
        };
        ps2_technology_attribute_object_t object_binding = {&methods, 0x26E1E0};
        ps2_technology_attribute_view_t attributes = {
            .player = &owner, .masters = &master_binding, .master_binding_count = 1,
            .master_capacity = 1, .objects = &object_binding, .object_binding_count = 1
        };
        const ps2_technology_command_t command = {
            .opcode = 0, .unit = 0, .unit_class = -1, .attribute = 1, .value = 1
        }, *commands = &command;
        const int16_t command_count = 1;
        const int32_t program_count = 1;
        ps2_technology_program_view_t program = {&command_count, &commands, 1};
        ps2_technology_effect_view_t effects = {&program, &program_count, 1};
        ps2_technology_player_view_t player = {.self = &owner, .attributes = &attributes};
        owner.master = masters;
        owner.master_count = 1;
        owner.objects = (ps2_object_list_t){.items = objects, .count = 1, .capacity = 1};
        assert(ps2_func_1AEAE0(&effects, 0, &player) == 1 && master.los == 1 &&
               visibility.explored == 4 && owner.explored_tiles.count == 4);
        for(unsigned i = 0; i < 25; ++i)
            if(visibility.counts[i] != 255)
                assert(visibility.counts[i] == 3);
    }
    ps2_exploration_queue_release(&owner.explored_tiles);
}

int main(void) {
    grants_and_recalculation();
    timed_work_and_cancellation();
    availability_and_services();
    costs_and_errors();
    population_cost();
    effect_programs();
    resource_set_paths();
    master_attributes();
    attached_unit_accounting();
    combat_attributes();
    object_and_player_attributes();
    complete_base_copy();
    complete_derived_copies();
    complete_family40_commands();
    tribe_master_attributes();
    real_attribute_vision();
    puts("ps2_technology: control, real attribute dispatch/selectors, inherited masters, cargo, visibility, resources and errors passed");
    return 0;
}
