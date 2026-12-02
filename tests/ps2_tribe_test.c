#include "ps2_tribe.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

enum { PLAYER_COUNT = 9, RESOURCE_COUNT = 200, TRACE_COUNT = 64 };
static ps2_object_registry_t world;
static ps2_object_player_t player[PLAYER_COUNT];
static ps2_object_player_t *slots[PLAYER_COUNT];
static float resources[PLAYER_COUNT][RESOURCE_COUNT];
static uint8_t diplomacy[PLAYER_COUNT][PLAYER_COUNT];
static ps2_tribe_player_fields_t fields[PLAYER_COUNT];
static int32_t trace[TRACE_COUNT][8];
static size_t trace_count;
static unsigned panels;
static int fail_panel, fail_notify;
static int app_token, panel_token[2];
static ps2_tribe_resource_view_t view;
static const ps2_tribe_app_view_t *replacement_app;

static void record(int32_t event, int32_t argument, int32_t extra) {
    assert(trace_count < TRACE_COUNT);
    trace[trace_count][0] = event;
    trace[trace_count][1] = argument;
    trace[trace_count][2] = extra;
    memcpy(&trace[trace_count][3], &resources[1][50], sizeof(float));
    memcpy(&trace[trace_count][4], &resources[1][183], sizeof(float));
    memcpy(&trace[trace_count][5], &resources[1][3], sizeof(float));
    trace[trace_count][6] = (int32_t)player[1].fog_visible_mask;
    trace[trace_count][7] = fields[1].shared_los;
    ++trace_count;
}

static int panel_refresh(void *self, int32_t mode) {
    assert(self == &panel_token[0] || self == &panel_token[1]);
    record(self == &panel_token[0] ? 28 : 29, mode, 0);
    if(self == &panel_token[0] && replacement_app != NULL)
        view.app = replacement_app;
    return fail_panel ? -1 : 1;
}

static const ps2_tribe_panel_view_t panel_views[2] = {
    { &panel_token[0], panel_refresh }, { &panel_token[1], panel_refresh }
};

static const ps2_tribe_panel_view_t *get_panel38(void *self) {
    assert(self == &app_token);
    record(38, 0, 0);
    return panels & 1 ? &panel_views[0] : NULL;
}

static const ps2_tribe_panel_view_t *get_panel3C(void *self) {
    assert(self == &app_token);
    record(39, 0, 0);
    return panels & 2 ? &panel_views[1] : NULL;
}

static int app_notify(void *self, int32_t event, int32_t argument,
                        int32_t a3, int32_t t0, int32_t t1) {
    assert(self == &app_token && a3 == 0 && t0 == 0 && t1 == 0);
    record(event, argument, 0);
    return fail_notify ? -1 : 1;
}

static const ps2_tribe_app_view_t app = {
    &app_token, get_panel38, get_panel3C, app_notify
};
static ps2_tribe_resource_view_t view = { fields, PLAYER_COUNT, &app };
static const ps2_object_player_vtable_t borrowed_resource_vtable = {
    .add_resource = ps2_tribe_add_resource
};

/* These entry points also let the independent MIPS runner inspect the
 * real C structs without mirroring the concurrently evolving object ABI. */
void tribe_test_reset(int count, unsigned present_panels, int absent_gaia) {
    size_t i, j;
    assert(count >= 0 && count <= PLAYER_COUNT);
    memset(&world, 0, sizeof(world));
    memset(player, 0, sizeof(player));
    memset(resources, 0, sizeof(resources));
    memset(fields, 0, sizeof(fields));
    memset(diplomacy, 3, sizeof(diplomacy));
    memset(trace, 0, sizeof(trace));
    trace_count = 0;
    panels = present_panels;
    view.app = &app;
    replacement_app = NULL;
    fail_panel = fail_notify = 0;
    world.player_count = (size_t)count;
    world.players = slots;
    for(i = 0; i < PLAYER_COUNT; ++i) {
        slots[i] = &player[i];
        player[i].registry = &world;
        player[i].tribe_resources = &view;
        player[i].vtable = &borrowed_resource_vtable;
        player[i].number = (int32_t)(100 + i);
        player[i].resources = resources[i];
        player[i].resource_count = RESOURCE_COUNT;
        fields[i].diplomacy = diplomacy[i];
        fields[i].diplomacy_count = PLAYER_COUNT;
        fields[i].indirect_mask = 0xDEADBEEF;
        player[i].fog_visible_mask = 0xDEADBEEF;
        player[i].fog_explored_mask = 0xDEADBEEF;
        for(j = 0; j < PLAYER_COUNT; ++j) {
            fields[i].indirect[j] = 0xDEADBEEF;
            player[i].relations[j] = 7;
        }
    }
    if(absent_gaia)
        slots[0] = NULL;
}

float *tribe_test_resources(int index) { return resources[index]; }
float *tribe_test_f4C(int index) { return player[index].resource_f4C; }
float *tribe_test_f5C(int index) { return player[index].resource_f5C; }
void tribe_test_bookkeeping(int index, int32_t enabled) {
    player[index].resource_f00 = enabled;
}
uint8_t *tribe_test_diplomacy(int index) { return diplomacy[index]; }
ps2_tribe_player_fields_t *tribe_test_fields(int index) { return &fields[index]; }
int32_t *tribe_test_relations(int index) { return player[index].relations; }
uint32_t tribe_test_mask(int index, int explored) {
    return explored ? player[index].fog_explored_mask : player[index].fog_visible_mask;
}
size_t tribe_test_trace_count(void) { return trace_count; }
const int32_t *tribe_test_trace(size_t index) { return trace[index]; }
int tribe_test_recompute(void) { return ps2_func_3330A0(&world, &view); }
int tribe_test_resource(int index, int16_t id, float amount, uint32_t mode) {
    return player[index].vtable->add_resource(&player[index], id, amount, mode);
}
void tribe_test_rebind_app(void) {
    static ps2_tribe_app_view_t first_app;
    first_app = app;
    first_app.get_panel3C = NULL;
    view.app = &first_app;
    replacement_app = &app;
}

static void test_resource_modes_and_thresholds(void) {
    tribe_test_reset(4, 3, 0);
    resources[1][3] = 10;
    assert(tribe_test_resource(1, 3, 2, 0x100) == 1);
    assert(resources[1][49] == 2 && resources[1][169] == 0);
    assert(resources[1][3] == 12 && trace_count == 1);
    assert(trace[0][0] == 128 && trace[0][1] == 3);
    assert(tribe_test_resource(1, 3, -3, 0x101) == 1);
    assert(resources[1][49] == -1 && resources[1][169] == -3);
    player[1].resource_f00 = 1;
    player[1].resource_f5C[0] = 0.5f;
    resources[1][0] = 99;
    assert(tribe_test_resource(1, 0, 1, 1) == 1);
    assert(resources[1][166] == 1 && player[1].resource_f4C[0] == 0.5f);
    assert(trace_count == 3 && trace[2][1] == 0);
    assert(tribe_test_resource(1, 0, 1, 0) == 1 && trace_count == 3);
    assert(tribe_test_resource(1, 0, -2, 0) == 1 && trace_count == 4);
    resources[1][56] = 99;
    assert(tribe_test_resource(1, 56, NAN, 0) == 1 && trace_count == 5);
    resources[1][4] = 99;
    assert(tribe_test_resource(1, 4, 2, 0) == 1 && trace_count == 5);
}

static void test_recompute_and_order(void) {
    tribe_test_reset(5, 3, 1);
    fields[2].shared_los = 1;
    diplomacy[2][1] = diplomacy[1][2] = 0;
    diplomacy[2][3] = diplomacy[3][2] = 0;
    resources[4][183] = NAN;
    assert(tribe_test_recompute() == 1);
    assert(player[1].fog_visible_mask == 2);
    assert(player[2].fog_visible_mask == 14);
    assert(player[4].fog_visible_mask == 30);
    assert(player[4].relations[1] == 0);
    assert(fields[1].indirect_mask == 12 && fields[1].indirect[2] == 4 &&
           fields[1].indirect[3] == 4);
    assert(fields[3].indirect_mask == 6 && fields[3].indirect[1] == 4 &&
           fields[3].indirect[2] == 4);
    assert(trace_count == 4 && trace[0][0] == 38 && trace[1][0] == 28 &&
           trace[2][0] == 39 && trace[3][0] == 29);
    trace_count = 0;
    assert(tribe_test_resource(1, 50, 7, 0) == 1);
    assert(fields[1].shared_los == 1 && player[1].relations[2] == 1);
    assert(resources[1][50] == 7 && trace[1][3] == 0);
    trace_count = 0;
    assert(tribe_test_resource(1, 183, 1, 0) == 1);
    assert(resources[1][183] == 1 && player[1].fog_visible_mask == 6);
    assert(trace_count == 5 && trace[4][0] == 139 && trace[4][1] == 101 &&
           trace[4][4] == 0 && trace[4][6] == 6);
    assert(tribe_test_recompute() == 1 && player[1].fog_visible_mask == 30);
    fields[1].shared_los = 2;
    assert(tribe_test_recompute() == 1 && player[1].relations[2] == 0);
}

static void test_missing_services(void) {
    ps2_tribe_resource_view_t missing = view;
    tribe_test_reset(3, 0, 0);
    assert(tribe_test_recompute() == 1 && trace_count == 2);
    missing.app = NULL;
    assert(ps2_func_3330A0(&world, &missing) == -1);
    assert(player[1].fog_visible_mask == 2 && fields[1].indirect_mask == 0);
    assert(ps2_func_2E2A00(&player[1], &missing, 3, 1, 0) == -1);
    assert(resources[1][3] == 1);
    assert(tribe_test_resource(1, -1, 1, 0) == -1);
    assert(tribe_test_resource(1, RESOURCE_COUNT, 1, 0) == -1);
    fields[1].shared_los = 1;
    fields[1].diplomacy_count = 0;
    assert(tribe_test_recompute() == -1);
    tribe_test_reset(3, 3, 0);
    fail_panel = 1;
    assert(tribe_test_resource(1, 50, 1, 0) == -1);
    assert(resources[1][50] == 0 && fields[1].shared_los == 1 && trace_count == 2);
    tribe_test_reset(3, 0, 0);
    fail_notify = 1;
    assert(tribe_test_resource(1, 183, 1, 0) == -1);
    assert(resources[1][183] == 0 && trace_count == 3);
}

static void test_borrowed_vtable_adapter(void) {
    const ps2_object_player_vtable_t borrowed = {
        .add_resource = ps2_tribe_add_resource
    };
    tribe_test_reset(3, 0, 0);
    player[1].vtable = &borrowed;
    assert(player[1].vtable->add_resource(&player[1], 3, 5, 0x100) == 1);
    assert(resources[1][3] == 5 && resources[1][49] == 5 &&
           resources[1][169] == 0);
    assert(player[1].vtable->add_resource(&player[1], 3, 2, 0x101) == 1);
    assert(resources[1][3] == 7 && resources[1][49] == 7 &&
           resources[1][169] == 2);
    player[1].tribe_resources = NULL;
    assert(player[1].vtable->add_resource(&player[1], 3, 10, 0x101) == -1);
    assert(resources[1][3] == 7 && resources[1][49] == 7 &&
           resources[1][169] == 2);
    assert(ps2_tribe_add_resource(NULL, 3, 10, 0x101) == -1);
}

static void test_app_rebinding(void) {
    ps2_tribe_app_view_t first_app = app;
    tribe_test_reset(3, 3, 0);
    tribe_test_rebind_app();
    assert(tribe_test_recompute() == 1);
    assert(trace_count == 4 && trace[0][0] == 38 && trace[1][0] == 28 &&
           trace[2][0] == 39 && trace[3][0] == 29);
    assert(view.app == &app);
    tribe_test_reset(3, 0, 0);
    first_app.get_panel3C = NULL;
    view.app = &first_app;
    assert(tribe_test_recompute() == -1);
    assert(trace_count == 1 && player[1].fog_visible_mask == 2);
    view.app = &app;
}

int main(void) {
    test_resource_modes_and_thresholds();
    test_recompute_and_order();
    test_missing_services();
    test_borrowed_vtable_adapter();
    test_app_rebinding();
    puts("ps2_tribe_test: resource override, diplomacy/masks, app order and errors passed");
    return 0;
}
