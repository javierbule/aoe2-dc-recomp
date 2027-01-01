#include "../src/dc_labels.h"
#include "../src/ps2_ai.h"
#include "../src/ps2_ai_units.h"
#include "../src/dc_live_play.h"
#include "../src/drs.h"
#include "../src/genie_data.h"
#include "../src/ps2_campaign.h"
#include "../src/ps2_campaign_progress.h"
#include "../src/ps2_combat.h"
#include "../src/ps2_command_buffer.h"
#include "../src/ps2_live_economy.h"
#include "../src/ps2_live_clock_save.h"
#include "../src/ps2_live_index_save.h"
#include "../src/ps2_live_object_manifest.h"
#include "../src/ps2_live_player_lists_save.h"
#include "../src/ps2_live_rally_save.h"
#include "../src/ps2_live_selection_save.h"
#include "../src/ps2_live_terrain_save.h"
#include "../src/ps2_live_ui_save.h"
#include "../src/ps2_live_vitals_save.h"
#include "../src/ps2_live_visibility_save.h"
#include "../src/ps2_live_world.h"
#include "../src/ps2_math.h"
#include "../src/ps2_random.h"
#include "../src/ps2_technology.h"
#include "../src/ps2_triggers.h"
#include "../src/ps2_ui.h"

#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#ifdef __APPLE__
#include <malloc/malloc.h>
#endif
#include <string.h>

static uint16_t emitted_sample;

/* Nothing stands there, whoever has seen it and however steep it is. */
static int empty_site(ps2_live_world_t *w, int16_t id, float x, float y) {
  ps2_campaign_session_t *session = (ps2_campaign_session_t *)(uintptr_t)w->session;
  const int rules = session->rules;
  int clear;
  session->rules = rules < PS2_RULES_SITES ? rules : PS2_RULES_SITES - 1;
  clear = ps2_live_world_site_clear(w, id, x, y);
  session->rules = rules;
  return clear;
}

static void check_signal_slot_setup(void) {
  ps2_live_signal_routes_t routes = {0}, previous;
  int32_t states[9] = {0, 4, 2, 2, 4, 2};
  uint8_t orders[8] = {8, 3, 3, 8, 1, 0, 0, 0}, saved_orders[8];
  static const int32_t expected[9] = {0, 1, 2, 2, 3, 4, 0, 0, 0};
  uint8_t command[32];
  for (size_t i = 0; i < 9; ++i)
    routes.slot_players[i] = 99;
  routes.recipients[1] = 7;
  routes.muted[3] = 9;
  assert(ps2_live_signal_assign_slots(&routes, 5, 5, states, orders) == 4);
  assert(memcmp(routes.slot_players, expected, sizeof expected) == 0 &&
         orders[0] == 2 && orders[3] == 4 &&
         orders[1] == 3 && orders[2] == 3 && orders[4] == 1);
  assert(routes.recipients[1] == 7 && routes.recipients[2] == 0 &&
         routes.muted[3] == 9);
  assert(ps2_live_signal_mark_local(&routes, 2) == 1 &&
         routes.recipients[2] == 1 && routes.recipients[3] == 1 &&
         routes.recipients[1] == 7 && routes.muted[3] == 9);
  assert(ps2_live_signal_build_command(&routes, command, 1.5f, 2.5f, -1, 2, 3) == 1 &&
         command[9] == 1 && command[10] == 1 && command[11] == 0 &&
         command[12] == 0);
  assert(ps2_live_signal_assign_slots(&routes, 5, 2, states, orders) == 2 &&
         orders[0] == 1 && routes.slot_players[1] == 1 &&
         routes.slot_players[2] == 2 && routes.slot_players[3] == 0 &&
         routes.slot_players[4] == 0 && routes.slot_players[5] == 0);
  orders[1] = 0;
  previous = routes;
  memcpy(saved_orders, orders, sizeof saved_orders);
  assert(ps2_live_signal_assign_slots(&routes, 5, 2, states, orders) == -1 &&
         memcmp(&previous, &routes, sizeof routes) == 0 &&
         memcmp(saved_orders, orders, sizeof orders) == 0);
  orders[1] = 3;
  assert(ps2_live_signal_assign_slots(&routes, 1, 5, states, orders) == 1 &&
         orders[0] == 2 && routes.slot_players[1] == 1);
  assert(ps2_live_signal_assign_slots(&routes, 0, 5, states, orders) == 0);
  for (size_t i = 0; i < 9; ++i)
    assert(routes.slot_players[i] == 0);
  assert(routes.recipients[1] == 7 && routes.recipients[2] == 1 &&
         routes.recipients[3] == 1 && routes.muted[3] == 9);
  states[1] = states[2] = 2;
  states[3] = 4;
  orders[0] = orders[1] = 9;
  assert(ps2_live_signal_assign_slots(&routes, 3, 3, states, orders) == 2 &&
         routes.slot_players[1] == 1 && routes.slot_players[2] == 1 &&
         routes.slot_players[3] == 2 && orders[2] == 1);
  puts("native signal slots: duplicate human positions, AI exclusion of "
       "future human orders, comms count bounds and persistent preferences OK");
}

typedef struct {
  uint32_t time, calls;
  ps2_command_comms_t *disconnect;
} command_test_clock_t;

static uint32_t command_test_clock(void *userdata) {
  command_test_clock_t *clock = userdata;
  ++clock->calls;
  if (clock->disconnect != NULL) {
    clock->disconnect->network_mode = 1;
    clock->disconnect = NULL;
  }
  return clock->time;
}

static uint8_t *command_owned_copy(const uint8_t *data, size_t size) {
  uint8_t *owned = malloc(size);
  assert(owned != NULL);
  memcpy(owned, data, size);
  return owned;
}

typedef struct {
  uint32_t category, subtype;
  uint32_t subtypes[32];
  int32_t parameter;
  int calls;
} command_notice_t;

static void command_test_publish(void *userdata, uint32_t category,
                                 uint32_t subtype, int32_t parameter) {
  command_notice_t *notice = userdata;
  notice->category = category;
  notice->subtype = subtype;
  notice->parameter = parameter;
  assert(notice->calls < 32);
  notice->subtypes[notice->calls] = subtype;
  ++notice->calls;
}

static void check_command_slot_setup(void) {
  ps2_command_buffer_t *buffer = malloc(sizeof *buffer);
  ps2_command_arena_t *arena = malloc(sizeof *arena);
  ps2_command_comms_t comms, previous;
  ps2_live_signal_routes_t routes = {0};
  command_notice_t notice = {0};
  uint8_t orders[8], saved_orders[8];
  assert(buffer != NULL && arena != NULL);
  assert(ps2_func_197FF0(buffer, arena) == 1);
  assert(ps2_command_comms_init(&comms, buffer, 0x109, 0,
                                command_test_publish, &notice) == 1);
  memset(orders, 0xA5, sizeof orders);
  assert(ps2_live_signal_assign_slots(&routes, 8, comms.slot_count,
                                      comms.slot_states, orders) == 0);
  comms.slot_states[0] = 55;
  comms.slot_ready[1] = 7;
  comms.slot_peers[2] = 55;
  comms.slot_states[9] = 6;
  comms.slot_ready[9] = 9;
  comms.host = 1;
  assert(ps2_func_37D040(&comms, 0, orders) == 1);
  assert(comms.slot_states[0] == 55 && comms.slot_ready[1] == 7 &&
         comms.slot_states[9] == 0 && comms.slot_ready[9] == 0 &&
         comms.slot_peers[2] == 0 && comms.slot_update_pending == 1 &&
         notice.calls == 17 && notice.subtypes[0] == 0x17AE);
  for (int slot = 2; slot <= 9; ++slot) {
    assert(notice.subtypes[slot * 2 - 3] == 0x17AC &&
           notice.subtypes[slot * 2 - 2] == 0x17AE);
    if (slot < 9)
      assert(comms.slot_ready[slot] == 1);
  }
  assert(ps2_live_signal_assign_slots(&routes, 8, comms.slot_count,
                                      comms.slot_states, orders) == 8);
  for (int slot = 1; slot < 9; ++slot)
    assert(routes.slot_players[slot] == slot && orders[slot - 1] == slot);
  assert(ps2_live_signal_mark_local(&routes, 1) == 1);
  for (int slot = 1; slot < 9; ++slot)
    assert(routes.recipients[slot] == (slot == 1));

  notice = (command_notice_t){0};
  orders[0] = 9;
  memcpy(saved_orders, orders, sizeof orders);
  assert(ps2_func_37D040(&comms, 1, orders) == 1 &&
         memcmp(saved_orders, orders, sizeof orders) == 0);
  assert(ps2_live_signal_assign_slots(&routes, 8, comms.slot_count,
                                      comms.slot_states, orders) == 8 &&
         orders[0] == 9 && orders[1] == 1);

  notice = (command_notice_t){0};
  assert(ps2_command_comms_init(&comms, buffer, 0x108, 0,
                                command_test_publish, &notice) == 1);
  comms.slot_states[9] = 6;
  assert(ps2_func_37D040(&comms, 0, orders) == 1 &&
         notice.calls == 15 && comms.slot_states[9] == 6);
  assert(ps2_live_signal_assign_slots(&routes, 8, comms.slot_count,
                                      comms.slot_states, orders) == 8);

  notice = (command_notice_t){0};
  assert(ps2_command_comms_init(&comms, buffer, 2, 0,
                                command_test_publish, &notice) == 1);
  assert(ps2_func_37D040(&comms, 0, orders) == 1 && notice.calls == 3);
  assert(ps2_live_signal_assign_slots(&routes, 8, comms.slot_count,
                                      comms.slot_states, orders) == 2 &&
         routes.slot_players[1] == 1 && routes.slot_players[2] == 2 &&
         routes.slot_players[3] == 0);
  previous = comms;
  assert(ps2_func_190EF0(&comms, 0, 4) == 1 &&
         ps2_func_190EF0(&comms, 3, 4) == 1 &&
         memcmp(&previous, &comms, sizeof comms) == 0 && notice.calls == 3);
  comms.slot_peers[1] = 1;
  memcpy(saved_orders, orders, sizeof orders);
  previous = comms;
  assert(ps2_func_37D040(&comms, 0, orders) == -1 &&
         memcmp(saved_orders, orders, sizeof orders) == 0 &&
         memcmp(&previous, &comms, sizeof comms) == 0);
  comms.slot_peers[1] = 0;
  comms.network_session_active = 1;
  previous = comms;
  assert(ps2_func_37D040(&comms, 0, orders) == -1 &&
         memcmp(&previous, &comms, sizeof comms) == 0);
  comms.network_session_active = 0;
  assert(ps2_func_190EF0(&comms, 1, 7) == -1 && notice.calls == 3);
  assert(ps2_func_190EF0(&comms, 1, 1) == 1 && comms.slot_ready[1] == 1);
  assert(ps2_func_190EF0(&comms, 1, 5) == 1 && comms.slot_ready[1] == 1);
  assert(ps2_func_190EF0(&comms, 1, 3) == 1 && comms.slot_ready[1] == 0);
  assert(ps2_func_190EF0(&comms, 1, 6) == 1 && comms.slot_ready[1] == 1);
  assert(ps2_func_190EF0(&comms, 1, 2) == 1 && comms.slot_ready[1] == 1);
  assert(notice.calls == 10 && notice.category == 0x400 && notice.parameter == 0);
  assert(ps2_command_comms_init(&comms, buffer, 8, 1,
                                command_test_publish, &notice) == 1);
  previous = comms;
  memcpy(saved_orders, orders, sizeof orders);
  assert(ps2_func_37D040(&comms, 0, orders) == -1 &&
         memcmp(&previous, &comms, sizeof comms) == 0 &&
         memcmp(saved_orders, orders, sizeof orders) == 0 && notice.calls == 10);
  free(arena);
  free(buffer);
  puts("native offline slots: setup-dialog slots, ordered notifications, readiness, "
       "file orders, configured bounds, local routing and unsupported-peer guards OK");
}

static void check_command_session_reset(void) {
  ps2_command_buffer_t *buffer = malloc(sizeof *buffer);
  ps2_command_buffer_t *secondary = malloc(sizeof *secondary);
  ps2_command_arena_t *arena = malloc(sizeof *arena);
  ps2_command_comms_t comms;
  command_notice_t notice = {0};
  const uint8_t packet[32] = {0x73};
  const uint8_t *data;
  int32_t size = 1;
  assert(buffer != NULL && secondary != NULL && arena != NULL);
  assert(ps2_func_197FF0(buffer, arena) == 1 &&
         ps2_func_197FF0(secondary, arena) == 1);
  assert(ps2_command_comms_init(&comms, buffer, 9, 0,
                                command_test_publish, &notice) == 1);
  comms.secondary_buffer = secondary;
  comms.sync_pending = 1;
  comms.sync_resource_active = 1;
  assert(ps2_func_18A810(&comms, packet, sizeof packet, 1) == 1);
  assert(ps2_func_1983D0(secondary, 7, packet, sizeof packet, 2, 8, 0, 2) == 1);
  uint32_t cursor = arena->cursor;
  assert(ps2_func_189B40(&comms) == -1 && comms.current_turn == 4 &&
         comms.sync_pending == 1 && buffer->records[0].processed == -1 &&
         secondary->records[0].processed == -1 && arena->cursor == cursor);
  comms.sync_resource_active = 0;
  assert(ps2_func_189B40(&comms) == 1 && comms.current_turn == 0 &&
         comms.state == 3 && comms.sync_pending == 0 &&
         buffer->write_slot == 1 && buffer->sequence == 1 &&
         buffer->sequence_turn == 4 && buffer->history[0][0] == 1 &&
         secondary->write_slot == 1 && secondary->history[1][0] == 1 &&
         buffer->records[0].processed == 1 &&
         secondary->records[0].processed == 1 && arena->cursor == cursor);
  assert(ps2_func_18A780(&comms, &data, &size) == 0 &&
         ps2_func_198620(secondary, &data, &size) == 0);
  assert(ps2_func_18A810(&comms, packet, sizeof packet, 1) == 1 &&
         buffer->records[1].sequence == 1 && buffer->records[1].turn == 2 &&
         buffer->records[1].data == arena->data + cursor);
  assert(ps2_func_189B40(&comms) == 1);
  assert(ps2_func_18A810(&comms, packet, sizeof packet, 1) == 1 &&
         buffer->records[2].sequence == 2 && buffer->records[2].turn == 2);
  assert(ps2_func_18A780(&comms, &data, &size) == 1 &&
         data == buffer->records[2].data && size == 32 && notice.calls == 0);
  free(arena);
  free(secondary);
  free(buffer);
  puts("native comms reset: both buffers acknowledged, pending-sync guard, "
       "retained storage/history and per-turn sequence across sessions OK");
}

static void check_tutorial_player_setup(void) {
  ps2_command_buffer_t *buffer = malloc(sizeof *buffer);
  ps2_command_arena_t *arena = malloc(sizeof *arena);
  ps2_command_comms_t comms, previous;
  ps2_command_player_setup_t setup, saved;
  ps2_live_signal_routes_t routes = {0};
  command_notice_t notice = {0};
  int32_t active[9] = {0}, human[9] = {0};
  assert(buffer != NULL && arena != NULL);
  assert(ps2_func_197FF0(buffer, arena) == 1);
  assert(ps2_command_comms_init(&comms, buffer, 9, 0,
                                command_test_publish, &notice) == 1);
  memset(&setup, 0xA5, sizeof setup);
  saved = setup;
  assert(ps2_command_prepare_tutorial_slots(NULL, &setup, active, human) == 0 &&
         memcmp(&setup, &saved, sizeof setup) == 0 && notice.calls == 0);
  active[1] = -1;
  active[3] = active[5] = 1;
  human[3] = 2;
  human[5] = 1;
  assert(ps2_command_prepare_tutorial_slots(&comms, &setup, active, human) == 1 &&
         setup.player_count == 3 && notice.calls == 17 &&
         setup.source_players[0] == 5 && setup.source_players[1] == 3 &&
         setup.source_players[2] == 1 && setup.orders[0] == 6 &&
         setup.orders[1] == 4 && setup.orders[2] == 2);
  for (int slot = 0; slot < 9; ++slot) {
    if (slot < 3)
      assert(setup.enabled[slot] == 1);
    else
      assert(setup.source_players[slot] == saved.source_players[slot] &&
             setup.orders[slot] == saved.orders[slot] &&
             setup.enabled[slot] == saved.enabled[slot]);
  }
  assert(comms.slot_states[1] == 2 && comms.slot_states[2] == 4 &&
         comms.slot_states[3] == 4 && comms.slot_states[4] == 0);
  assert(ps2_live_signal_assign_slots(&routes, setup.player_count, comms.slot_count,
                                      comms.slot_states, setup.orders) == 3 &&
         setup.orders[0] == 6 && setup.orders[1] == 1 &&
         setup.orders[2] == 2);
  notice = (command_notice_t){0};
  human[1] = 1;
  assert(ps2_command_prepare_tutorial_slots(&comms, &setup, active, human) == 1 &&
         setup.source_players[0] == 1 && setup.source_players[2] == 5);
  notice = (command_notice_t){0};
  human[1] = human[5] = 0;
  assert(ps2_command_prepare_tutorial_slots(&comms, &setup, active, human) == 1 &&
         setup.source_players[0] == 1 && comms.slot_states[1] == 2);
  comms.slot_peers[1] = 1;
  saved = setup;
  previous = comms;
  assert(ps2_command_prepare_tutorial_slots(&comms, &setup, active, human) == -1 &&
         memcmp(&setup, &saved, sizeof setup) == 0 &&
         memcmp(&comms, &previous, sizeof comms) == 0 && notice.calls == 17);
  notice = (command_notice_t){0};
  assert(ps2_command_comms_init(&comms, buffer, 2, 0,
                                command_test_publish, &notice) == 1);
  assert(ps2_command_prepare_tutorial_slots(&comms, &setup, active, human) == 1 &&
         setup.player_count == 3 && comms.slot_count == 2 &&
         comms.slot_states[3] == 0 && notice.calls == 3);
  notice = (command_notice_t){0};
  assert(ps2_command_comms_init(&comms, buffer, 9, 0,
                                command_test_publish, &notice) == 1);
  for (int source = 0; source < 9; ++source)
    active[source] = 1;
  human[8] = 1;
  assert(ps2_command_prepare_tutorial_slots(&comms, &setup, active, human) == 1 &&
         setup.player_count == 9 && setup.source_players[0] == 8 &&
         setup.source_players[8] == 0 && setup.orders[0] == 9 &&
         comms.slot_states[9] == 4 && notice.calls == 17);
  free(arena);
  free(buffer);
  puts("native tutorial slots: active packing, first-human swap, exact human "
       "flag, nine header positions, preserved suffix and separate app/comms limits OK");
}

static void check_command_submission(void) {
  ps2_command_buffer_t *buffer = malloc(sizeof *buffer);
  ps2_command_arena_t *arena = malloc(sizeof *arena);
  ps2_command_manager_t *manager = malloc(sizeof *manager);
  ps2_command_comms_t comms = {
      .buffer = buffer, .current_turn = 40, .origin = 1, .delivery_delay = 2,
      .state = 4
  };
  ps2_command_flush_guard_t guard = {0};
  command_test_clock_t clock = {.time = 100};
  ps2_command_construction_t construction = {
      .coordinates = {0, 10.5f, 11.5f, 123}, .object_id = 101, .master_id = 700,
      .target = 999, .player = 1, .flags = 3, .option = 4, .mode = 5,
      .tail0 = 6, .tail1 = 7
  };
  uint8_t signal[32] = {0x73}, stop[12] = {1, 2, 0, 0, 1, 0, 0, 0, 2};
  uint8_t order[24] = {2, 0, 0, 0, 77, 0, 0, 0, 1};
  const uint8_t *data;
  uint8_t *owned;
  int32_t size = 1;
  assert(buffer != NULL && arena != NULL && manager != NULL);
  assert(ps2_func_197FF0(buffer, arena) == 1);
  memset(manager->pending, 0xA5, sizeof manager->pending);
  assert(ps2_command_manager_init(manager, &comms, &guard, command_test_clock, &clock) == 1);
  assert(ps2_func_19EF50(manager, &construction) == 1);
  construction.coordinates[0] = -0.0f;
  construction.player = 2;
  construction.object_id = 102;
  assert(ps2_func_19EF50(manager, &construction) == 1);
  construction.coordinates[0] = NAN;
  construction.object_id = 103;
  assert(ps2_func_19EF50(manager, &construction) == 1);
  construction.object_id = 104;
  assert(ps2_func_19EF50(manager, &construction) == 1);
  owned = command_owned_copy(signal, sizeof signal);
  assert(ps2_func_19E680(manager, owned, sizeof signal, 1) == 1);
  assert(manager->pending_count == 0 && manager->previous == owned &&
         guard.entered == 0 && buffer->write_slot == 4);
  assert(ps2_func_18A780(&comms, &data, &size) == 1 && size == 48 &&
         data[0] == 10 && data[1] == 2 && data[2] == 2 &&
         data[4] == 102 && data[40] == 101 && data[44] == 102 &&
         data[11] == 0xA5 && data[23] == 0x80 &&
         data[32] == 0 && data[33] == 0 && data[34] == 0 && data[35] == 0);
  assert(buffer->history[1][0] == 3 && buffer->history[0][0] == 1);
  assert(ps2_func_18A780(&comms, &data, &size) == 1 &&
         size == 40 && data[4] == 103);
  assert(ps2_func_18A780(&comms, &data, &size) == 1 &&
         size == 40 && data[4] == 104);
  assert(ps2_func_18A780(&comms, &data, &size) == 1 && data[0] == 0x73);
  {
    uint32_t calls = clock.calls;
    clock.time = 101;
    assert(ps2_func_19E680(manager, command_owned_copy(signal, sizeof signal),
                          sizeof signal, 1) == 1);
    assert(buffer->write_slot == 5 && clock.calls == calls + 2);
  }
  clock.time = 100;
  assert(ps2_func_19E680(manager, command_owned_copy(stop, sizeof stop),
                        sizeof stop, 1) == 1);
  clock.time = 599;
  owned = command_owned_copy(stop, sizeof stop);
  owned[2] = 9;
  assert(ps2_func_19E680(manager, owned, sizeof stop, 1) == 0 &&
         manager->previous == owned && manager->previous_time == 599);
  clock.time = 600;
  assert(ps2_func_19E680(manager, command_owned_copy(stop, sizeof stop),
                        sizeof stop, 1) == 0);
  clock.time = 1100;
  assert(ps2_func_19E680(manager, command_owned_copy(stop, sizeof stop),
                        sizeof stop, 1) == 1 && buffer->write_slot == 7);
  {
    float value = 0.5f;
    memcpy(order + 12, &value, sizeof value);
    value = -0.5f;
    memcpy(order + 16, &value, sizeof value);
    order[20] = 99;
    assert(ps2_func_19E680(manager, command_owned_copy(order, sizeof order),
                          sizeof order, 1) == 1);
    value = 65536.25f;
    memcpy(order + 12, &value, sizeof value);
    value = 0.75f;
    memcpy(order + 16, &value, sizeof value);
    assert(ps2_func_19E680(manager, command_owned_copy(order, sizeof order),
                          sizeof order, 1) == 0);
    clock.time = UINT32_MAX - 200u;
    assert(ps2_func_19E680(manager, command_owned_copy(order, sizeof order),
                          sizeof order, 1) == 0);
    clock.time = 100;
    assert(ps2_func_19E680(manager, command_owned_copy(order, sizeof order),
                          sizeof order, 1) == 0);
    order[20] = 98;
    assert(ps2_func_19E680(manager, command_owned_copy(order, sizeof order),
                          sizeof order, 1) == 1);
    owned = command_owned_copy(stop, 4);
    uint8_t *previous = manager->previous;
    uint32_t write = buffer->write_slot;
    assert(ps2_func_19E680(manager, owned, 4, 1) == -1 &&
           manager->previous == previous && buffer->write_slot == write);
    free(owned);
  }
  ps2_command_manager_release(manager);
  assert(ps2_func_197FF0(buffer, arena) == 1);
  assert(ps2_command_manager_init(manager, &comms, &guard, command_test_clock, &clock) == 1);
  construction.coordinates[0] = 1;
  construction.object_id = 201;
  construction.flags = 1;
  assert(ps2_func_19EF50(manager, &construction) == 1);
  construction.object_id = 202;
  construction.flags = 2;
  assert(ps2_func_19EF50(manager, &construction) == 1);
  clock.disconnect = &comms;
  owned = command_owned_copy(signal, sizeof signal);
  assert(ps2_func_19E680(manager, owned, sizeof signal, 1) == -1);
  assert(buffer->write_slot == 1 && manager->pending_count == 1 &&
         manager->pending[0][4] == 202 && guard.entered == 0 &&
         manager->previous[0] == 10);
  comms.network_mode = 0;
  assert(ps2_func_19E680(manager, owned, sizeof signal, 1) == 1);
  assert(buffer->write_slot == 3 && manager->pending_count == 0 &&
         buffer->records[0].data[4] == 201 && buffer->records[1].data[4] == 202 &&
         buffer->records[2].data[0] == 0x73);
  for (int i = 0; i < 200; ++i) {
    construction.object_id = i;
    assert(ps2_func_19EF50(manager, &construction) == 1);
  }
  assert(ps2_func_19EF50(manager, &construction) == -1 &&
         manager->pending_count == 200);
  guard.entered = 1;
  assert(ps2_func_19EFF0(manager) == 1 && manager->pending_count == 200);
  guard.entered = 0;
  assert(ps2_func_19EFF0(manager) == 1 && manager->pending_count == 0);
  assert(buffer->records[3].size == 840 && buffer->records[3].data[1] == 200 &&
         buffer->records[3].data[40] == 0 && buffer->records[3].data[836] == 199);
  ps2_command_manager_release(manager);
  free(manager);
  free(arena);
  free(buffer);
  puts("native command submission: original construction runs/bytes, signed "
       "500ms duplicate gate, owned-packet refresh, Signal bypass and partial "
       "flush failure/retry OK");
}

static void check_command_buffer(void) {
  ps2_command_buffer_t *buffer = malloc(sizeof *buffer);
  ps2_command_arena_t *arena = malloc(sizeof *arena);
  uint8_t packet[32] = {1}, *large = malloc(PS2_COMMAND_ARENA_SIZE);
  const uint8_t *data;
  int32_t size = 1;
  assert(buffer != NULL && arena != NULL && large != NULL);
  assert(ps2_func_197FF0(buffer, arena) == 1);
  assert(ps2_func_198790(buffer, 0) == 2);
  assert(ps2_func_198790(buffer, 100) == 1);
  for (int i = 2; i <= 254; ++i)
    assert(ps2_func_198790(buffer, 100) == i);
  assert(ps2_func_198790(buffer, 100) == 0 && buffer->sequence == 255);
  assert(ps2_func_198790(buffer, 100) == 0 && buffer->sequence == 0);
  assert(ps2_func_198790(buffer, 100) == 1);
  assert(ps2_func_198790(buffer, 101) == 1);

  assert(ps2_func_1983D0(buffer, 20, packet, 32, 2, 3, 7, 2) == 1);
  packet[0] = 2;
  assert(ps2_func_1983D0(buffer, 20, packet, 32, 1, 3, 8, 2) == 1);
  packet[0] = 3;
  assert(ps2_func_1983D0(buffer, 20, packet, 32, 1, 2, 9, 1) == 1);
  packet[0] = 4;
  assert(ps2_func_1983D0(buffer, 20, packet, 32, 1, 2, 10, 0) == 1);
  assert(ps2_func_1983D0(buffer, 20, packet, 32, 0, 0, 0, 0) == 1);
  assert(ps2_func_1983D0(buffer, 20, packet, 32, -1, 7, 0, 0) == 1);
  assert(buffer->records[5].key == UINT32_MAX - 999u + 7u);
  assert(buffer->peak == 2 && buffer->peak_player == 2 && buffer->peak_turn == 20);
  assert(ps2_func_1986A0(buffer, 19, &data, &size) == 0 &&
         data == NULL && size == 1);
  size = 0;
  assert(ps2_func_1986A0(buffer, 20, &data, &size) == 1 &&
         data[0] == 3 && size == 0);
  size = 1;
  assert(ps2_func_1986A0(buffer, 20, &data, &size) == 1 &&
         data[0] == 4 && size == 32);
  assert(ps2_func_1986A0(buffer, 20, &data, &size) == 1 && data[0] == 2);
  assert(ps2_func_1986A0(buffer, 20, &data, &size) == 1 && data[0] == 1);
  assert(ps2_func_1986A0(buffer, 20, &data, &size) == 1 &&
         data == buffer->records[5].data);
  assert(ps2_func_1986A0(buffer, 20, &data, &size) == 0);
  assert(ps2_func_198620(buffer, &data, &size) == 1 &&
         data == buffer->records[4].data);
  assert(ps2_func_198620(buffer, &data, &size) == 0);
  assert(ps2_func_198270(buffer, 0, 0) == 500);

  assert(ps2_func_197FF0(buffer, arena) == 1);
  assert(ps2_func_1983D0(buffer, -2, packet, 3, 2, 1, 1, 0) == 1);
  assert(arena->cursor == 4);
  assert(ps2_func_1983D0(buffer, 7, packet, 4, 1, 1, 1, 0) == 1);
  assert(arena->cursor == 12);
  assert(ps2_func_198330(buffer, 1) == 1);
  assert(ps2_func_198270(buffer, UINT32_MAX - 2u, UINT32_MAX) == 1);
  assert(ps2_func_198620(buffer, &data, &size) == 0);

  assert(ps2_func_197FF0(buffer, arena) == 1);
  for (int i = 0; i <= 500; ++i) {
    packet[0] = (uint8_t)i;
    assert(ps2_func_1983D0(buffer, i, packet, 32, 1, (uint32_t)i, i, 0) == 1);
  }
  packet[0] = 99;
  assert(ps2_func_198620(buffer, &data, &size) == 1 &&
         data[0] == (uint8_t)500 && data == arena->data + 18000);
  assert(buffer->records[0].context_owner == 500 &&
         buffer->records[0].sequence == (uint8_t)500);
  arena->cursor = 59960;
  assert(ps2_func_1983D0(buffer, 0, packet, 32, 1, 1, 0, 0) == 1);
  assert(buffer->records[buffer->last_slot].data == arena->data + 59960 &&
         arena->cursor == 59996);
  assert(ps2_func_1983D0(buffer, 0, NULL, 0, 1, 1, 0, 0) == 1);
  assert(buffer->records[buffer->last_slot].data == arena->data &&
         arena->cursor == 4);
  memset(large, 0xA5, PS2_COMMAND_ARENA_SIZE);
  assert(ps2_func_1983D0(buffer, 0, large, PS2_COMMAND_ARENA_SIZE, 1, 1, 0, 0) == 1);
  assert(arena->cursor == 60004 &&
         memcmp(buffer->records[buffer->last_slot].data, large,
                PS2_COMMAND_ARENA_SIZE) == 0);
  assert(ps2_func_1983D0(buffer, 0, packet, 3, 1, 1, 0, 0) == 1);
  assert(arena->cursor == 4 && buffer->records[buffer->last_slot].data == arena->data);
  {
    uint32_t cursor = arena->cursor, write = buffer->write_slot;
    assert(ps2_func_1983D0(buffer, 0, packet, -1, 1, 1, 0, 0) == -1);
    assert(ps2_func_1983D0(buffer, 0, NULL, 1, 1, 1, 0, 0) == -1);
    assert(arena->cursor == cursor && buffer->write_slot == write);
    assert(ps2_func_198190(buffer) == 1 && arena->cursor == cursor);
    assert(ps2_func_198620(buffer, &data, &size) == 0);
  }
  {
    command_notice_t notice = {0};
    ps2_command_comms_t comms = {
        .buffer = buffer, .current_turn = 100, .origin = 3, .delivery_delay = 2,
        .state = 4, .poll_timestamp = 900,
        .publish = command_test_publish, .publish_userdata = &notice
    };
    assert(ps2_func_197FF0(buffer, arena) == 1);
    assert(ps2_func_18A9C0(&comms) == 0 && comms.current_turn == 100);
    assert(ps2_func_190D30(&comms) == 1 && comms.state == 5 &&
           notice.calls == 1 && notice.category == 0x400 &&
           notice.subtype == 0x17A3 && notice.parameter == 3);
    assert(ps2_func_18A9C0(&comms) == -1 && comms.current_turn == 100);
    comms.origin = 7;
    assert(ps2_func_190CB0(&comms) == 1 && comms.state == 4 &&
           notice.calls == 2 && notice.category == 0x400 &&
           notice.subtype == 0x17A2 && notice.parameter == 7);
    comms.publish = NULL;
    assert(ps2_func_190D30(&comms) == -1 && comms.state == 4 &&
           notice.calls == 2);
    comms.publish = command_test_publish;
    assert(ps2_func_190B90(&comms, 3) == 1 &&
           notice.subtype == 0x17A3 && notice.parameter == 3);
    assert(ps2_func_190BB0(&comms, 7) == 1 &&
           notice.subtype == 0x17A2 && notice.parameter == 7);
    comms.origin = 3;
    assert(ps2_func_18A810(&comms, packet, 32, 2) == 1);
    assert(buffer->sequence_turn == 100 && buffer->records[0].turn == 102 &&
           buffer->records[0].origin == 3 && buffer->records[0].sequence == 1 &&
           buffer->records[0].context_owner == 0 && buffer->history[1][0] == 1);
    assert(ps2_func_18A780(&comms, &data, &size) == 1 && size == 32 &&
           comms.last_poll_timestamp == 900);
    assert(ps2_func_18A840(&comms, packet, 32, 7, 1) == 1);
    assert(buffer->records[1].context_owner == 7 &&
           buffer->records[1].sequence == 2);
    comms.network_mode = 1;
    comms.poll_timestamp = 1000;
    assert(ps2_func_18A9C0(&comms) == -1 && comms.current_turn == 100 &&
           notice.calls == 4);
    assert(ps2_func_190D30(&comms) == -1 &&
           ps2_func_190CB0(&comms) == -1 && comms.state == 4 &&
           notice.calls == 4);
    assert(ps2_func_18A780(&comms, &data, &size) == 0 &&
           comms.last_poll_timestamp == 1000);
    assert(ps2_func_18A810(&comms, packet, 32, 1) == -1 &&
           buffer->write_slot == 2);
    comms.current_turn = 102;
    size = 0;
    assert(ps2_func_18A780(&comms, &data, &size) == 1 &&
           data == buffer->records[1].data && size == 32);
    comms.network_mode = 0;
    comms.current_turn = INT32_MAX;
    assert(ps2_func_18A810(&comms, packet, 32, 1) == 1);
    assert(buffer->records[2].turn == INT32_MIN + 1);
    comms.network_mode = 1;
    comms.state = 3;
    assert(ps2_func_18A780(&comms, &data, &size) == 1 &&
           data == buffer->records[2].data);
  }
  free(large);
  free(arena);
  free(buffer);
  puts("native command buffer: unsigned turn ordering, byte sequence wrap, "
       "slot/arena replacement, shared packet views and acknowledgment OK");
}

static void check_menu_transitions(void) {
  dc_live_menu_t menu = {.dialog = DC_LIVE_DIALOG_MENU, .selected = 6};
  assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_CONTINUE);
  assert(menu.dialog == DC_LIVE_DIALOG_RESTART && menu.selected == 1);
  assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_CONTINUE);
  assert(menu.dialog == DC_LIVE_DIALOG_MENU && menu.selected == 6);
  assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_CONTINUE);
  menu.selected = 0;
  assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_RESTART);
  dc_live_menu_back(&menu);
  assert(menu.dialog == DC_LIVE_DIALOG_MENU && menu.selected == 6);

  menu.selected = 0;
  menu.message_scroll = 15;
  assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_CONTINUE);
  assert(menu.dialog == DC_LIVE_DIALOG_MESSAGES && menu.message_scroll == 0);
  dc_live_menu_back(&menu);
  assert(menu.dialog == DC_LIVE_DIALOG_MENU && menu.selected == 0);
  menu.selected = 7;
  assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_CONTINUE);
  assert(menu.dialog == DC_LIVE_DIALOG_QUIT && menu.selected == 1);
  menu.selected = 0;
  assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_EXIT);
  dc_live_menu_back(&menu);
  assert(menu.dialog == DC_LIVE_DIALOG_MENU && menu.selected == 7);

  dc_live_menu_error(&menu);
  dc_live_menu_back(&menu);
  assert(menu.dialog == DC_LIVE_DIALOG_ERROR);
  assert(dc_live_menu_error_input(&menu, 1, 0, -1) == DC_LIVE_MENU_CONTINUE);
  for (int i = 0; i < 400; ++i)
    assert(dc_live_menu_error_input(&menu, 1, 0, -1) == DC_LIVE_MENU_CONTINUE);
  assert(dc_live_menu_error_input(&menu, 0, 0, -1) == DC_LIVE_MENU_CONTINUE);
  assert(dc_live_menu_error_input(&menu, 1, 0, -1) == DC_LIVE_MENU_ERROR_EXIT);

  dc_live_menu_error(&menu);
  assert(dc_live_menu_error_input(&menu, 0, 1, -1) == DC_LIVE_MENU_CONTINUE);
  assert(dc_live_menu_error_input(&menu, 0, 1, 0) == DC_LIVE_MENU_CONTINUE);
  assert(dc_live_menu_error_input(&menu, 0, 0, 0) == DC_LIVE_MENU_CONTINUE);
  assert(dc_live_menu_error_input(&menu, 0, 1, -1) == DC_LIVE_MENU_CONTINUE);
  assert(dc_live_menu_error_input(&menu, 0, 1, 0) == DC_LIVE_MENU_CONTINUE);
  assert(dc_live_menu_error_input(&menu, 0, 0, 0) == DC_LIVE_MENU_CONTINUE);
  assert(dc_live_menu_error_input(&menu, 0, 1, 0) == DC_LIVE_MENU_ERROR_EXIT);
}

static int trigger_vision(const ps2_object_t *o, ps2_object_player_t *p,
                          int32_t rectangle, int32_t range, int32_t mode) {
  return o != NULL && p != NULL && rectangle == 0 && range == -1 && mode == 0
             ? 1 : -1;
}

static int trigger_owner_event(ps2_object_t *o, int32_t sender, int32_t target,
                               int32_t event, int32_t player, int32_t b,
                               int32_t c) {
  return o->id == sender && sender == target && event == 0x20B &&
         player == o->owner->number && b == 0 && c == 0 ? 1 : -1;
}

/* What the kill and remove methods of the object must do here. */
static int trigger_kill(ps2_object_t *o) {
  o->hitpoints = 0.0f;
  o->state = 3;
  return 1;
}

static int trigger_remove(ps2_object_t *o) {
  assert(ps2_func_207890(o->owner, o, 0, 0, o->player_index) >= 0);
  o->hitpoints = 0.0f;
  o->state = 5;
  return 1;
}

static void check_trigger_target_sets(void) {
  enum { TARGETS = 130, OBJECTS = TARGETS + 4, PLAYERS = 3 };
  static const int effect_types[] = {14, 15, 18, 14};
  ps2_live_world_t *w = calloc(1, sizeof *w);
  ps2_scn_world_t *scenario = calloc(1, sizeof *scenario);
  ps2_object_t *objects = calloc(OBJECTS, sizeof *objects);
  ps2_campaign_session_t session = {.world = scenario};
  ps2_object_master_t masters[2] = {
      {.id = 0, .type = GENIE_UNIT_COMBAT, .unit_class = 4, .f77 = 2, .hitpoints = 100},
      {.id = 1, .type = GENIE_UNIT_COMBAT, .unit_class = 4, .f77 = 2, .hitpoints = 100}};
  const ps2_object_master_t *master_table[] = {&masters[0], &masters[1]};
  ps2_object_t *items[PLAYERS][OBJECTS];
  int32_t scenario_ids[OBJECTS], selected[TARGETS + 2];
  int16_t live_ids[OBJECTS];
  const ps2_object_vtable_t object_methods = {
      .remove_vision = trigger_vision, .reveal = trigger_vision,
      .notify_event = trigger_owner_event,
      .state3 = trigger_kill, .state7 = trigger_remove};
  const ps2_object_player_vtable_t player_methods = {
      .add = ps2_func_2077B0, .remove = ps2_func_207890};

  assert(w != NULL && scenario != NULL && objects != NULL);
  for (size_t test = 0; test < sizeof effect_types / sizeof effect_types[0];
       ++test) {
    ps2_scn_effect_t effect = {.type = effect_types[test]};
    ps2_scn_trigger_t trigger = {
        .enabled = 1, .effect_count = 1, .effects = &effect};
    int explicit_selection = test == 3;

    memset(w, 0, sizeof *w);
    memset(objects, 0, OBJECTS * sizeof *objects);
    memset(items, 0, sizeof items);
    ps2_object_registry_init(&w->registry);
    w->registry.player_count = PLAYERS;
    w->registry.players = w->player_ptrs;
    w->session = &session;
    w->active_player = 1;
    w->scn_id_count = OBJECTS;
    w->scn_unit_ids = scenario_ids;
    w->live_unit_ids = live_ids;
    for (int p = 0; p < PLAYERS; ++p) {
      ps2_object_player_t *pl = &w->players[p];
      w->player_ptrs[p] = pl;
      pl->number = p;
      pl->registry = &w->registry;
      pl->master = master_table;
      pl->master_count = 2;
      pl->vtable = &player_methods;
      pl->objects.items = items[p];
      pl->objects.capacity = OBJECTS;
    }
    for (int i = 0; i < OBJECTS; ++i) {
      ps2_object_t *o = &objects[i];
      o->master = &masters[i == TARGETS + 1 ? 1 : 0];
      o->owner = &w->players[i == TARGETS + 3 ? 0 : 1];
      o->vtable = &object_methods;
      o->id = (int16_t)i;
      o->state = i == TARGETS + 2 ? 3 : 2;
      o->hitpoints = 100.0f;
      o->x = i == TARGETS ? 30.5f : 10.5f;
      o->y = 20.5f;
      scenario_ids[i] = 1000 + i;
      live_ids[i] = (int16_t)i;
      o->player_index = (int16_t)ps2_func_2077B0(o->owner, o, 0, 0);
      assert(o->player_index >= 0);
    }
    for (int i = 0; i < PS2_SCN_EFFECT_PARAMS; ++i)
      effect.param[i] = -1;
    effect.param[6] = 0;
    effect.param[7] = 1;
    effect.param[8] = 2;
    effect.param[16] = 10;
    effect.param[17] = 20;
    effect.param[18] = 11;
    effect.param[19] = 21;
    if (explicit_selection) {
      selected[0] = -1;
      selected[1] = scenario_ids[TARGETS + 2];
      for (int i = 0; i < TARGETS; ++i)
        selected[i + 2] = scenario_ids[TARGETS - 1 - i];
      effect.selected = selected;
      effect.param[4] = TARGETS + 2;
      effect.param[6] = 1;
      effect.param[7] = 0;
    }
    scenario->triggers =
        (ps2_scn_triggers_t){.count = 1, .triggers = &trigger};
    assert(ps2_triggers_init(w) == 0);
    assert(ps2_triggers_tick(w, 250) == 1);
    assert(w->triggers_fired == 1);
    assert(ps2_triggers_tick(w, 250) == 0);
    for (int i = 0; i < TARGETS; ++i) {
      ps2_object_t *o = &objects[i];
      if (effect.type == 18) {
        assert(o->owner == &w->players[2]);
        assert(o->state == 2 && o->hitpoints == 100.0f);
        assert(items[2][i] == o && o->player_index == i);
        assert(ps2_func_332E60(&w->registry, i) == o);
      } else {
        assert(o->state == (effect.type == 15 ? 5 : 3));
        assert(o->hitpoints == 0.0f);
        assert(ps2_func_332E60(&w->registry, i) ==
               (effect.type == 15 ? NULL : o));
      }
    }
    for (int i = TARGETS; i < OBJECTS; ++i) {
      ps2_object_t *o = &objects[i];
      assert(o->state == (i == TARGETS + 2 ? 3 : 2));
      assert(o->hitpoints == 100.0f);
      assert(o->owner == &w->players[i == TARGETS + 3 ? 0 : 1]);
      assert(ps2_func_332E60(&w->registry, i) == o);
    }
    assert(w->players[0].objects.count == 1);
    if (effect.type == 18 || effect.type == 15) {
      assert(w->players[1].objects.count == 3);
      assert(w->players[1].counts_a.by_id[0] == 2);
      assert(w->players[1].counts_b.by_id[0] == 2);
    } else {
      assert(w->players[1].objects.count == TARGETS + 3);
    }
    assert(w->players[2].objects.count == (effect.type == 18 ? TARGETS : 0));
    assert(w->registry.count == (effect.type == 15 ? 4 : OBJECTS));
    if (test == 0) {
      ps2_scn_condition_t selection = {.type = 11};
      ps2_scn_effect_t noop = {.type = 0};
      ps2_scn_trigger_t selected_trigger = {
          .enabled = 1, .condition_count = 1, .conditions = &selection,
          .effect_count = 1, .effects = &noop};
      ps2_object_t *selected_object = &objects[TARGETS];
      selection.param[2] = scenario_ids[TARGETS];
      w->selected_count = 1;
      w->selected_ids[0] = selected_object->id;
      selected_object->state = 3;
      assert(selected_object->owner == &w->players[w->active_player]);
      assert(ps2_live_world_find_scn_id(w, selection.param[2]) == selected_object);
      ps2_triggers_release(w);
      scenario->triggers =
          (ps2_scn_triggers_t){.count = 1, .triggers = &selected_trigger};
      assert(ps2_triggers_init(w) == 0);
      assert(ps2_triggers_tick(w, 250) == 1);
      selected_object->state = 2;
      w->selected_count = 0;
    }
    ps2_triggers_release(w);
    printf("trigger targets: effect=%d selected=%d, %d targets and filters OK\n",
           effect.type, explicit_selection, TARGETS);
  }
  free(objects);
  free(scenario);
  free(w);
}

static void check_live_native_upgrade(ps2_live_world_t *w) {
  ps2_object_player_t *player = &w->players[1];
  ps2_object_t *unit = NULL;
  int16_t from_id = -1, to_id = -1;
  for(int i = 0; i < player->objects.count && unit == NULL; ++i) {
    ps2_object_t *candidate = player->objects.items[i];
    if(candidate == NULL || candidate->master == NULL || candidate->master->type != 70 ||
       candidate->state != 2 || candidate->master->hitpoints <= 0 || candidate->fCC == NULL)
      continue;
    for(int j = 0; j < PS2_OBJECT_MASTER_LIMIT; ++j) {
      const ps2_object_master_t *target = player->master[j];
      if(target != NULL && target != candidate->master && target->type == 70 &&
         target->unit_class == candidate->master->unit_class &&
         target->hitpoints > 0 && target->standing_graphic != NULL) {
        unit = candidate; from_id = candidate->master->id; to_id = (int16_t)j;
        break;
      }
    }
  }
  assert(unit != NULL && player->vtable->upgrade != NULL);
  const ps2_object_civ_t *civ = w->session->player_civ[1];
  if(civ == NULL) civ = w->session->player_civ[0];
  ps2_object_master_t source_before, other_before;
  memcpy(&source_before, civ->masters.master[from_id], sizeof(source_before));
  const ps2_object_master_t *other = w->players[2].master[from_id];
  assert(other != NULL);
  memcpy(&other_before, other, sizeof(other_before));
  const ps2_object_master_t *target = player->master[to_id];
  float old_hp = unit->hitpoints;
  int16_t old_max = unit->master->hitpoints;
  /* 267C20 scales in integers and keeps the object's own type. */
  float expected_hp = (float)((int32_t)target->hitpoints * (int32_t)old_hp / (int32_t)old_max);
  const int16_t command_count = 1;
  const int32_t effect_count = 1;
  const ps2_technology_command_t command = {
      .opcode = 3, .unit = from_id, .unit_class = to_id};
  const ps2_technology_command_t *commands = &command;
  const ps2_technology_program_view_t program = {
      &command_count, &commands, 1};
  const ps2_technology_effect_view_t effects = {&program, &effect_count, 1, NULL, NULL};
  assert(ps2_func_1AED60(&effects, 0, &w->native_tech_players[1]) == 1);
  ps2_object_master_t *original_entry = ps2_object_master_table_entry(w->player_master_tables[1], from_id);
  assert(unit->master == original_entry && unit->hitpoints == expected_hp);
  assert(original_entry->id == from_id && original_entry->hitpoints == target->hitpoints &&
         original_entry->attack_count == target->attack_count &&
         (target->attack_count <= 0 || original_entry->attacks != target->attacks));
  assert(original_entry->attack_count > 0 && original_entry->attacks[0].kind >= 0 &&
         original_entry->attacks[0].kind <= 255);
  int16_t attack_before = original_entry->attacks[0].amount;
  int16_t target_attack_before = target->attacks[0].amount;
  const ps2_technology_command_t attack = {
      .opcode = 4, .unit = from_id, .unit_class = -1, .attribute = 9,
      .value = (float)(original_entry->attacks[0].kind * 256 + 2)};
  const ps2_technology_command_t *attack_commands = &attack;
  const ps2_technology_program_view_t attack_program = {
      &command_count, &attack_commands, 1};
  const ps2_technology_effect_view_t attack_effects = {&attack_program, &effect_count, 1, NULL, NULL};
  assert(ps2_func_1AED60(&attack_effects, 0, &w->native_tech_players[1]) == 1 &&
         original_entry->attacks[0].amount == attack_before + 2 &&
         target->attacks[0].amount == target_attack_before);
  assert(memcmp(civ->masters.master[from_id], &source_before, sizeof(source_before)) == 0 &&
         memcmp(other, &other_before, sizeof(other_before)) == 0);
  assert(ps2_live_world_upgrade_unit(w, 1, -1, to_id) == -1);
  printf("native upgrade: %d -> %d, real object/health change, private source identity and player/civ isolation OK\n",
         from_id, to_id);
}

static void check_live_native_technology_effect(ps2_live_world_t *w) {
  ps2_object_master_t *master = ps2_object_master_table_entry(w->player_master_tables[1], 83);
  const ps2_object_master_t *other = w->players[2].master[83];
  const ps2_object_master_t *template = w->session->player_civ[1]->masters.master[83];
  ps2_object_master_t other_before, template_before;
  ps2_object_t *villager = NULL;
  int16_t old_max = master->hitpoints;
  float expected_hp = 0.0f;
  int16_t old_status = w->native_tech_states[1][22].status;
  assert(other != NULL && template != NULL && old_max > 0 && master->unit_class == 4);
  memcpy(&other_before, other, sizeof other_before);
  memcpy(&template_before, template, sizeof template_before);
  for(int i = 0; i < w->players[1].objects.count; ++i) {
    ps2_object_t *object = w->players[1].objects.items[i];
    if(object->master == master) {
      villager = object;
      expected_hp = (float)ps2_func_123350(
          0.5f + object->hitpoints * (float)(old_max + 15) / (float)old_max);
      break;
    }
  }
  assert(ps2_live_world_apply_technology_effect(w, 1, 22) == 1);
  assert(master->hitpoints == old_max + 15 &&
         (villager == NULL || villager->hitpoints == expected_hp));
  assert(w->native_tech_states[1][22].status == old_status &&
         memcmp(other, &other_before, sizeof other_before) == 0 &&
         memcmp(template, &template_before, sizeof template_before) == 0);
  assert(ps2_live_world_apply_technology_effect(w, 1, -1) == -1);
  printf("native technology effect: actual Loom program changes private masters/live HP without fake completion\n");
}

static void check_live_native_resource_effects(ps2_live_world_t *w) {
  ps2_object_player_t *player = &w->players[1];
  ps2_tribe_player_fields_t fields[PS2_SCN_MAX_PLAYERS];
  uint32_t visible[PS2_SCN_MAX_PLAYERS], explored[PS2_SCN_MAX_PLAYERS];
  int32_t relations[PS2_SCN_MAX_PLAYERS][PS2_PLAYER_RELATION_COUNT];
  const int ids[] = {0, 3, 49, 50, 56, 166, 183};
  float resources[sizeof ids / sizeof ids[0]], bookkeeping[4];
  float other_gold = w->players[2].resources[3];
  const int16_t command_count = 3;
  const int32_t effect_count = 1;
  const ps2_technology_command_t commands[] = {
      {.opcode = 1, .unit = 3, .unit_class = 1, .value = 7.0f},
      {.opcode = 1, .unit = 56, .value = 123.0f},
      {.opcode = 1, .unit = 183, .value = 1.0f}};
  const ps2_technology_command_t *command_ptr = commands;
  const ps2_technology_program_view_t program = {
      &command_count, &command_ptr, 3};
  const ps2_technology_effect_view_t effects = {&program, &effect_count, 1, NULL, NULL};
  memcpy(fields, w->native_tribe_players, sizeof fields);
  memcpy(bookkeeping, player->resource_f4C, sizeof bookkeeping);
  for(size_t i = 0; i < sizeof ids / sizeof ids[0]; ++i)
    resources[i] = player->resources[ids[i]];
  for(size_t p = 0; p < w->registry.player_count; ++p) {
    visible[p] = w->players[p].fog_visible_mask;
    explored[p] = w->players[p].fog_explored_mask;
    memcpy(relations[p], w->players[p].relations, sizeof relations[p]);
  }
  assert(ps2_func_1AED60(&effects, 0, &w->native_tech_players[1]) == 1 &&
         player->resources[3] == resources[1] + 7.0f &&
         player->resources[49] == resources[2] &&
         player->resources[56] == 123.0f && player->resources[183] == 1.0f &&
         (player->fog_visible_mask & (UINT32_C(1) << 2)) != 0 &&
         w->players[2].resources[3] == other_gold);
  assert(player->vtable->add_resource(player, 50, 1.0f, 0) == 1 &&
         w->native_tribe_players[1].shared_los == 1);
  assert(player->vtable->add_resource(player, 0, 5.0f, 1) == 1 &&
         player->resources[0] == resources[0] + 5.0f &&
         player->resources[166] == resources[5] + 5.0f);
  const ps2_tribe_panel_view_t unbound = {.self = w};
  w->native_primary_panel = &unbound;
  assert(player->vtable->add_resource(player, 3, 1.0f, 0) == -1 &&
         player->resources[3] == resources[1] + 8.0f);
  w->native_primary_panel = NULL;
  for(size_t i = 0; i < sizeof ids / sizeof ids[0]; ++i)
    player->resources[ids[i]] = resources[i];
  memcpy(player->resource_f4C, bookkeeping, sizeof bookkeeping);
  memcpy(w->native_tribe_players, fields, sizeof fields);
  for(size_t p = 0; p < w->registry.player_count; ++p) {
    w->players[p].fog_visible_mask = visible[p];
    w->players[p].fog_explored_mask = explored[p];
    memcpy(w->players[p].relations, relations[p], sizeof relations[p]);
  }
  ps2_object_master_t *master = ps2_object_master_table_entry(w->player_master_tables[1], 83);
  uint8_t enabled = master->f42, locked = master->f43;
  uint8_t other_enabled = w->players[2].master[83]->f42;
  master->f42 = master->f43 = 1;
  assert(ps2_func_204290(&w->native_tech_players[1], 83, 0) == 1 && master->f42 == 1);
  master->f43 = 0;
  assert(ps2_func_204290(&w->native_tech_players[1], 83, 0) == 1 && master->f42 == 0);
  assert(ps2_func_204290(&w->native_tech_players[1], 83, 1) == 1 && master->f42 == 1 &&
         w->players[2].master[83]->f42 == other_enabled);
  master->f42 = enabled;
  master->f43 = locked;
  printf("native live resources: original add/set, LOS, income and absent-panel guards; private availability OK\n");
}

static void check_native_research_catalog(ps2_live_world_t *w) {
  int16_t status = -2;
  assert(w->native_tech_count == 426 && w->effect_count == 438 &&
         w->native_tech_table.records == w->native_tech_defs &&
         w->native_tech_table.effects == &w->tech_effect_view &&
         w->tech_effect_view.programs == w->effect_programs);
  assert(w->native_tech_defs[22].bytes[4] == 104 &&
         w->effect_cmd_counts[22] == 3 &&
         w->effect_programs[22].commands == &w->effect_cmd_ptrs[22] &&
         w->effect_cmd_ptrs[22][0].opcode == 4 &&
         w->effect_cmd_ptrs[22][0].value == 15.0f);
  assert(w->tech_count == 0 && w->tech_defs == NULL &&
         w->tech_status[1] == NULL);
  assert(w->native_tech_states[1][104].status == 3);
  for(size_t p = 0; p < w->registry.player_count; ++p) {
    ps2_technology_view_t *view = &w->native_tech_views[p];
    assert(w->native_player_tech_count[p] == 426 &&
           view->table == &w->native_tech_table &&
           view->player == &w->native_tech_players[p] &&
           view->states == w->native_tech_states[p] &&
           view->player->self == &w->players[p] &&
           view->player->resources == w->players[p].resources);
    assert(ps2_func_2D33E0(view, 22, &status) == 1 &&
           status == w->native_tech_states[p][22].status);
    assert(ps2_func_2D33E0(view, 426, &status) == 1 && status == -1);
  }
  assert(w->registry.player_count >= 3 &&
         w->native_tech_states[1] != w->native_tech_states[2]);
  int16_t original = w->native_tech_states[1][22].status;
  int16_t other = w->native_tech_states[2][22].status;
  w->native_tech_states[1][22].status = 3;
  assert(w->native_tech_states[2][22].status == other);
  w->native_tech_states[1][22].status = original;
  printf("native research catalog: 426 definitions, 438 effects, independent constructor states; legacy research gated\n");
}

static void check_native_civ_research_fixture(const ps2_live_world_t *w) {
  const ps2_object_civ_t *civ = w->session->player_civ[1];
  ps2_technology_state_t states[PS2_TECHNOLOGY_STATE_CAPACITY];
  ps2_technology_view_t view = w->native_tech_views[1];
  ps2_technology_player_view_t owner = w->native_tech_players[1];
  size_t changed = 0;
  assert(civ != NULL && civ->info.tech_tree_id >= 0 &&
         civ->info.tech_tree_id < w->effect_count);
  memset(states, 0, sizeof states);
  view.states = states;
  owner.technology = &view;
  assert(ps2_func_1AEE80(&w->tech_effect_view, civ->info.tech_tree_id,
                        &owner) == 1);
  for(int i = 0; i < w->native_tech_count; ++i)
    if(states[i].status != 0 || states[i].cost_delta[0] != 0 ||
       states[i].cost_delta[1] != 0 || states[i].cost_delta[2] != 0 ||
       states[i].time_delta != 0)
      ++changed;
  for(int i = 0; i < w->native_tech_count; ++i) {
    const ps2_technology_state_t *live = &w->native_tech_states[1][i];
    assert((states[i].status != -1 || live->status == -1) &&
           memcmp(states[i].cost_delta, live->cost_delta,
                  sizeof states[i].cost_delta) == 0 &&
           states[i].time_delta == live->time_delta);
  }
  assert(changed > 0);
  printf("native civ research: tree effect %d adjusts %zu live player states\n",
         civ->info.tech_tree_id, changed);
}

/* Returns whether two players of one civilization were compared. */
static int check_native_master_isolation(ps2_live_world_t *w) {
  int paired = 0, players = (int)w->registry.player_count;
  assert(w->player_master_tables[0] == NULL);
  /* 255BF0: Gaia plus the players that the scenario header activates. */
  assert(players == w->session->world->player_count);
  for(int p = players; p < PS2_SCN_MAX_PLAYERS; ++p)
    assert(w->player_master_tables[p] == NULL && w->players[p].objects.count == 0 &&
           w->ai_players[p] == NULL);
  for(int p = 0; p < players; ++p) {
    const ps2_object_civ_t *source = w->session->player_civ[p];
    if(source == NULL) source = w->session->player_civ[0];
    assert(source != NULL);
    for(unsigned i = 0; i < PS2_OBJECT_MASTER_LIMIT; ++i) {
      const ps2_object_master_t *master = w->players[p].master[i];
      assert((master == NULL) == (source->masters.master[i] == NULL));
      if(master == NULL) continue;
      if(p == 0) {
        assert(master == source->masters.master[i]);
      } else {
        assert(master == ps2_object_master_table_entry(w->player_master_tables[p], i) &&
               master != source->masters.master[i]);
        if(master->damage_count > 0)
          assert(master->damage_graphics != source->masters.master[i]->damage_graphics);
        if(master->attack_count > 0)
          assert(master->attacks != source->masters.master[i]->attacks);
        if(master->armor_count > 0)
          assert(master->armor != source->masters.master[i]->armor);
      }
    }
    for(int q = 1; p > 0 && q < p; ++q) {
      const ps2_object_civ_t *other_source = w->session->player_civ[q];
      ps2_object_master_t *master = ps2_object_master_table_entry(w->player_master_tables[p], 4);
      const ps2_object_master_t *other = w->players[q].master[4];
      if(other_source == NULL) other_source = w->session->player_civ[0];
      if(other_source != source) continue;
      assert(master != other && master->attacks != other->attacks &&
             master->armor != other->armor && master->attack_count > 0 &&
             master->armor_count > 0);
      {
        int16_t attack = master->attacks[0].amount, armor = master->armor[0].amount;
        int16_t other_attack = other->attacks[0].amount, other_armor = other->armor[0].amount;
        int16_t source_attack = source->masters.master[4]->attacks[0].amount;
        int16_t source_armor = source->masters.master[4]->armor[0].amount;
        master->attacks[0].amount = -1234;
        master->armor[0].amount = -2345;
        assert(other->attacks[0].amount == other_attack && other->armor[0].amount == other_armor &&
               source->masters.master[4]->attacks[0].amount == source_attack &&
               source->masters.master[4]->armor[0].amount == source_armor);
        master->attacks[0].amount = attack;
        master->armor[0].amount = armor;
      }
      paired = 1;
    }
  }
  return paired;
}

static void check_native_trigger_conditions(ps2_live_world_t *w) {
  ps2_scn_triggers_t original = w->session->world->triggers;
  ps2_scn_condition_t condition = {.type = 2};
  ps2_scn_effect_t effect = {.type = 0};
  ps2_scn_trigger_t trigger = {.enabled = 1, .condition_count = 1,
                               .conditions = &condition, .effect_count = 1,
                               .effects = &effect};
  ps2_object_t *a = NULL, *b = NULL;
  float old_ax, old_ay, old_bx, old_by;
  uint8_t old_state;
  int32_t first_scn_id;
  int bound;

  for (int i = 0; i < PS2_SCN_COND_PARAMS; ++i)
    condition.param[i] = -1;
  for (int i = 0; i < w->scn_id_count; ++i) {
    ps2_object_t *o = ps2_live_world_find_scn_id(w, w->scn_unit_ids[i]);
    if (o == NULL || o->master == NULL)
      continue;
    if (a == NULL) {
      a = o;
      condition.param[2] = w->scn_unit_ids[i];
    } else if (o != a) {
      b = o;
      condition.param[3] = w->scn_unit_ids[i];
      break;
    }
  }
  assert(a != NULL && b != NULL);
  bound = ps2_func_123350(a->master->size_x + b->master->size_x) + 2;
  assert(bound > 0 && bound < 100);
  old_ax = a->x;
  old_ay = a->y;
  old_bx = b->x;
  old_by = b->y;
  w->session->world->triggers =
      (ps2_scn_triggers_t){.count = 1, .triggers = &trigger};
  ps2_triggers_release(w);
  b->x = a->x + (float)bound + 0.25f;
  b->y = a->y + (float)bound + 0.25f;
  assert(ps2_triggers_init(w) == 0);
  assert(ps2_triggers_tick(w, 250) == 1);
  ps2_triggers_release(w);
  old_state = a->state;
  a->state = 3;
  assert(ps2_live_world_find_scn_id(w, condition.param[2]) == a);
  assert(ps2_triggers_init(w) == 0);
  assert(ps2_triggers_tick(w, 250) == 1);
  ps2_triggers_release(w);
  a->state = old_state;
  b->x = a->x + (float)bound + 1.25f;
  assert(ps2_triggers_init(w) == 0);
  assert(ps2_triggers_tick(w, 250) == 0);
  ps2_triggers_release(w);
  condition.type = 3;
  condition.param[0] = 0;
  condition.param[4] = 32767;
  condition.param[5] = w->active_player;
  assert(ps2_triggers_init(w) == 0);
  assert(ps2_triggers_tick(w, 250) == 1);
  ps2_triggers_release(w);
  condition.type = 5;
  assert(ps2_triggers_init(w) == 0);
  assert(ps2_triggers_tick(w, 250) == 1);
  ps2_triggers_release(w);
  condition.type = 4;
  condition.param[0] = -1;
  assert(ps2_triggers_init(w) == 0);
  assert(ps2_triggers_tick(w, 250) == 0);
  ps2_triggers_release(w);
  condition.type = 1;
  condition.param[9] = 0;
  condition.param[10] = 0;
  condition.param[11] = 1;
  condition.param[12] = 1;
  a->x = -0.25f;
  a->y = 0.25f;
  assert(ps2_triggers_init(w) == 0);
  assert(ps2_triggers_tick(w, 250) == 1);
  ps2_triggers_release(w);
  old_state = a->state;
  a->state = 3;
  assert(ps2_live_world_find_scn_id(w, condition.param[2]) == a);
  assert(ps2_triggers_init(w) == 0);
  assert(ps2_triggers_tick(w, 250) == 1);
  ps2_triggers_release(w);
  a->state = old_state;
  a->x = 1.5f;
  condition.param[9] = 2;
  assert(ps2_triggers_init(w) == 0);
  assert(ps2_triggers_tick(w, 250) == 0);
  ps2_triggers_release(w);
  condition.param[9] = -1;
  a->x = 10.25f;
  assert(ps2_triggers_init(w) == 0);
  assert(ps2_triggers_tick(w, 250) == 0);
  ps2_triggers_release(w);
  condition.type = 6;
  old_state = a->state;
  a->state = 3;
  assert(ps2_live_world_find_scn_id(w, condition.param[2]) == a);
  assert(ps2_triggers_init(w) == 0);
  assert(ps2_triggers_tick(w, 250) == 0);
  ps2_triggers_release(w);
  first_scn_id = condition.param[2];
  condition.param[2] = 32767;
  assert(ps2_triggers_init(w) == 0);
  assert(ps2_triggers_tick(w, 250) == 1);
  ps2_triggers_release(w);
  condition.param[2] = first_scn_id;
  condition.type = 7;
  condition.param[5] = a->owner->number;
  assert(ps2_triggers_init(w) == 0);
  assert(ps2_triggers_tick(w, 250) == 1);
  ps2_triggers_release(w);
  a->state = old_state;
  a->x = old_ax;
  a->y = old_ay;
  b->x = old_bx;
  b->y = old_by;
  {
    int player = w->active_player;
    uint8_t old_status = w->players[player].fBA6;
    assert(w->players[player].objects.count > 0);
    condition.type = 13;
    condition.param[5] = player;
    for(uint8_t status = 0; status <= 2; ++status) {
      w->players[player].fBA6 = status;
      assert(ps2_triggers_init(w) == 0);
      assert(ps2_triggers_tick(w, 250) == (status == 2));
      ps2_triggers_release(w);
    }
    w->players[player].fBA6 = old_status;
    condition.param[5] = PS2_SCN_MAX_PLAYERS;
    assert(ps2_triggers_init(w) == 0);
    assert(ps2_triggers_tick(w, 250) == -1);
    assert(w->trig_enabled[0] == PS2_TRIGGER_ACTIVE);
    condition.param[5] = player;
    assert(ps2_triggers_tick(w, 250) == (old_status == 2));
    ps2_triggers_release(w);
  }
  {
    int player = w->active_player;
    int16_t old_status = w->native_tech_states[player][22].status;
    int16_t other_status = w->native_tech_states[2][22].status;
    condition.param[5] = player;
    condition.param[6] = 22;
    for(int type = 9; type <= 17; type += 8) {
      condition.type = type;
      for(int16_t status = -1; status <= 3; ++status) {
        w->native_tech_states[player][22].status = status;
        assert(ps2_triggers_init(w) == 0);
        assert(ps2_triggers_tick(w, 250) == (status == (type == 9 ? 3 : 2)));
        ps2_triggers_release(w);
      }
      w->native_tech_states[player][22].status = type == 9 ? 3 : 2;
      condition.param[6] = 0x10016;
      assert(ps2_triggers_init(w) == 0);
      assert(ps2_triggers_tick(w, 250) == 1);
      ps2_triggers_release(w);
      condition.param[6] = 0x8000;
      assert(ps2_triggers_init(w) == 0);
      assert(ps2_triggers_tick(w, 250) == 0);
      ps2_triggers_release(w);
      condition.param[6] = w->native_tech_count;
      assert(ps2_triggers_init(w) == 0);
      assert(ps2_triggers_tick(w, 250) == 0);
      ps2_triggers_release(w);
      condition.param[6] = 22;
    }
    assert(w->native_tech_states[2][22].status == other_status);
    w->native_tech_states[player][22].status = old_status;
    condition.type = 9;
    condition.param[5] = 2;
    assert(ps2_triggers_init(w) == 0);
    assert(ps2_triggers_tick(w, 250) == (other_status == 3));
    ps2_triggers_release(w);
    condition.param[5] = PS2_SCN_MAX_PLAYERS;
    assert(ps2_triggers_init(w) == 0);
    assert(ps2_triggers_tick(w, 250) == -1);
    assert(w->trig_enabled[0] == PS2_TRIGGER_ACTIVE);
    condition.param[5] = player;
    const int16_t *count = w->native_tech_views[player].count;
    w->native_tech_views[player].count = NULL;
    assert(ps2_triggers_tick(w, 250) == -1);
    assert(w->trig_enabled[0] == PS2_TRIGGER_ACTIVE);
    w->native_tech_views[player].count = count;
    assert(ps2_triggers_tick(w, 250) == (old_status == 3));
    ps2_triggers_release(w);
    puts("research triggers: native states, player ownership, signed low16 IDs and diagnosed binding recovery OK");
  }
  w->session->world->triggers = original;
  assert(ps2_triggers_init(w) == 0);
}

static void check_native_count_lists(void) {
  ps2_live_world_t *w = calloc(1, sizeof *w);
  ps2_scn_world_t *scenario = calloc(1, sizeof *scenario);
  ps2_campaign_session_t session = {.world = scenario};
  ps2_object_master_t master = {.id = 32767, .type = GENIE_UNIT_COMBAT};
  ps2_object_t object = {.master = &master, .state = 2,
                         .x = -0.25f, .y = 0.25f};
  ps2_object_t *items[] = {&object};
  ps2_scn_condition_t condition = {.type = 3};
  ps2_scn_effect_t effect = {.type = 0};
  ps2_scn_trigger_t trigger = {.enabled = 1, .condition_count = 1,
                               .conditions = &condition, .effect_count = 1,
                               .effects = &effect};
  assert(w != NULL && scenario != NULL);
  w->session = &session;
  w->registry.player_count = 2;
  w->registry.players = w->player_ptrs;
  w->player_ptrs[1] = &w->players[1];
  w->players[1].number = 1;
  w->players[1].flag1_objects.items = items;
  w->players[1].flag1_objects.count = 1;
  object.owner = &w->players[1];
  scenario->triggers = (ps2_scn_triggers_t){.count = 1, .triggers = &trigger};
  for (int i = 0; i < PS2_SCN_COND_PARAMS; ++i)
    condition.param[i] = -1;
  condition.param[0] = 1;
  condition.param[4] = master.id;
  condition.param[5] = 1;
  assert(ps2_triggers_init(w) == 0);
  assert(ps2_triggers_tick(w, 250) == 1);
  ps2_triggers_release(w);
  w->players[1].flag1_objects.count = 0;
  w->players[1].objects.items = items;
  w->players[1].objects.count = 1;
  object.state = 1;
  assert(ps2_triggers_init(w) == 0);
  assert(ps2_triggers_tick(w, 250) == 0);
  ps2_triggers_release(w);
  object.state = 2;
  condition.type = 5;
  condition.param[9] = 0;
  condition.param[10] = 0;
  condition.param[11] = 1;
  condition.param[12] = 1;
  assert(ps2_triggers_init(w) == 0);
  assert(ps2_triggers_tick(w, 250) == 1);
  ps2_triggers_release(w);
  condition.type = 3;
  condition.param[4] = -1;
  master.type = GENIE_UNIT_EYECANDY;
  assert(ps2_triggers_init(w) == 0);
  assert(ps2_triggers_tick(w, 250) == 1);
  ps2_triggers_release(w);
  free(scenario);
  free(w);
}

static void check_native_effect_area(void) {
  ps2_live_world_t *w = calloc(1, sizeof *w);
  ps2_scn_world_t *scenario = calloc(1, sizeof *scenario);
  ps2_campaign_session_t session = {.world = scenario};
  ps2_object_master_t master = {.id = 0, .type = GENIE_UNIT_COMBAT};
  const ps2_object_vtable_t object_methods = {.state3 = trigger_kill,
                                              .state7 = trigger_remove};
  ps2_object_t object = {.master = &master, .vtable = &object_methods, .state = 2,
                         .hitpoints = 100.0f, .x = -0.25f, .y = 0.25f};
  ps2_object_t *items[] = {&object};
  ps2_scn_effect_t effect = {.type = 14};
  ps2_scn_trigger_t trigger = {.enabled = 1, .effect_count = 1,
                               .effects = &effect};
  assert(w != NULL && scenario != NULL);
  w->session = &session;
  w->registry.player_count = 2;
  w->registry.players = w->player_ptrs;
  w->player_ptrs[1] = &w->players[1];
  w->players[1].number = 1;
  w->players[1].flag1_objects.items = items;
  w->players[1].flag1_objects.count = 1;
  object.owner = &w->players[1];
  scenario->triggers = (ps2_scn_triggers_t){.count = 1, .triggers = &trigger};
  for (int i = 0; i < PS2_SCN_EFFECT_PARAMS; ++i)
    effect.param[i] = -1;
  effect.param[6] = 0;
  effect.param[7] = 1;
  effect.param[16] = 0;
  effect.param[17] = 0;
  effect.param[18] = 1;
  effect.param[19] = 1;
  assert(ps2_triggers_init(w) == 0);
  assert(ps2_triggers_tick(w, 250) == 1);
  assert(object.state == 3 && object.hitpoints == 0.0f);
  ps2_triggers_release(w);
  object.state = 2;
  object.hitpoints = 100.0f;
  object.x = 0.25f;
  master.unit_class = 4;
  effect.param[6] = -1;
  effect.param[20] = 4;
  effect.param[21] = 2;
  assert(ps2_triggers_init(w) == 0);
  assert(ps2_triggers_tick(w, 250) == 1);
  assert(object.state == 3);
  ps2_triggers_release(w);
  object.state = 2;
  object.hitpoints = 100.0f;
  effect.param[6] = 0;
  effect.param[20] = -1;
  effect.param[21] = -1;
  object.x = 1.5f;
  effect.param[16] = 2;
  assert(ps2_triggers_init(w) == 0);
  assert(ps2_triggers_tick(w, 250) == 1);
  assert(object.state == 2 && object.hitpoints == 100.0f);
  ps2_triggers_release(w);
  free(scenario);
  free(w);
}

static void check_trigger_timer_pause(void) {
  ps2_live_world_t *w = calloc(1, sizeof *w);
  ps2_scn_world_t *scenario = calloc(1, sizeof *scenario);
  ps2_campaign_session_t session = {.world = scenario};
  ps2_scn_condition_t timer = {.type = 10};
  ps2_scn_effect_t effects[2] = {{.type = 0}, {.type = 9}};
  ps2_scn_trigger_t triggers[2] = {
      {.enabled = 1, .condition_count = 1, .conditions = &timer,
       .effect_count = 1, .effects = &effects[0]},
      {.enabled = 1, .looping = 1, .effect_count = 1, .effects = &effects[1]}};
  assert(w != NULL && scenario != NULL);
  w->session = &session;
  timer.param[7] = 2;
  effects[1].param[13] = 0;
  scenario->triggers = (ps2_scn_triggers_t){.count = 2, .triggers = triggers};
  assert(ps2_triggers_init(w) == 0);
  w->world_time_ms = 1000;
  assert(ps2_triggers_tick(w, 250) == 1);
  assert(w->trig_enabled[0] == 0);
  effects[1].type = 8;
  w->world_time_ms = 5000;
  assert(ps2_triggers_tick(w, 250) == 1);
  assert(w->trig_enabled[0] == 1);
  w->world_time_ms = 5500;
  assert(ps2_triggers_tick(w, 250) == 1);
  w->trig_enabled[1] = 0;
  w->world_time_ms = 6000;
  assert(ps2_triggers_tick(w, 250) == 1);
  assert(w->trig_enabled[0] == PS2_TRIGGER_COMPLETED);
  ps2_triggers_release(w);
  triggers[0].condition_count = 0;
  effects[0].type = 8;
  effects[0].param[13] = 0;
  scenario->triggers.count = 1;
  assert(ps2_triggers_init(w) == 0);
  assert(ps2_triggers_tick(w, 250) == 1);
  assert(w->trig_enabled[0] == PS2_TRIGGER_COMPLETED);
  ps2_triggers_release(w);
  triggers[0].looping = 1;
  triggers[0].condition_count = 1;
  effects[0].type = 9;
  triggers[1].enabled = 0;
  triggers[1].looping = 0;
  effects[1].type = 8;
  scenario->triggers.count = 2;
  assert(ps2_triggers_init(w) == 0);
  w->world_time_ms = 8000;
  assert(ps2_triggers_tick(w, 250) == 1);
  assert(w->trig_enabled[0] == 0);
  w->trig_enabled[1] = 1;
  w->world_time_ms = 10000;
  assert(ps2_triggers_tick(w, 250) == 1);
  assert(w->trig_enabled[0] == 1);
  w->world_time_ms = 11000;
  assert(ps2_triggers_tick(w, 250) == 0);
  w->world_time_ms = 12000;
  assert(ps2_triggers_tick(w, 250) == 1);
  assert(w->trig_enabled[0] == 0);
  ps2_triggers_release(w);
  free(scenario);
  free(w);
}

static void check_trigger_save_resume(void) {
  ps2_live_world_t *w = calloc(1, sizeof *w);
  ps2_scn_world_t *scenario = calloc(1, sizeof *scenario);
  ps2_campaign_session_t session = {.world = scenario};
  ps2_scn_condition_t timer = {.type = 10};
  ps2_scn_effect_t activate = {.type = 8};
  ps2_scn_trigger_t triggers[5] = {
      {.enabled = PS2_TRIGGER_ACTIVE, .f38 = 2,
       .condition_count = 1, .conditions = &timer},
      {.enabled = PS2_TRIGGER_DISABLED, .f38 = 6,
       .condition_count = 1, .conditions = &timer},
      {.enabled = PS2_TRIGGER_COMPLETED},
      {.enabled = PS2_TRIGGER_ERROR, .f38 = 11},
      {.enabled = PS2_TRIGGER_DISABLED, .effect_count = 1, .effects = &activate}
  };
  ps2_scn_triggers_t captured = {0};
  uint8_t *saved = NULL, *disk, *states;
  uint32_t *starts;
  int32_t *seconds;
  size_t size, consumed;
  FILE *file;
  assert(w != NULL && scenario != NULL);
  w->session = &session;
  w->world_time_ms = 1000;
  scenario->triggers = (ps2_scn_triggers_t){.version = 1.6, .count = 5, .triggers = triggers};
  timer.param[7] = 10;
  activate.param[13] = 1;
  assert(ps2_triggers_init(w) == 0);
  w->world_time_ms = 4500;
  assert(ps2_triggers_tick(w, 250) == 0);
  assert(ps2_triggers_save(w, &saved, &size) == 0);
  assert(ps2_scn_triggers_decode(saved, size, &captured, &consumed) == 0);
  assert(consumed == size && captured.triggers[0].f38 == 5);
  assert(captured.triggers[1].f38 == 6 && captured.triggers[1].enabled == 0);
  assert(captured.triggers[2].enabled == 2 && captured.triggers[3].enabled == 3);
  assert(captured.triggers[3].f38 == 11);
  assert(triggers[0].enabled == 1 && triggers[0].f38 == 2);
  assert(triggers[1].enabled == 0 && triggers[1].f38 == 6);
  ps2_scn_triggers_release(&captured);
  file = tmpfile();
  assert(file != NULL && fwrite(saved, 1, size, file) == size);
  assert(fflush(file) == 0 && fseek(file, 0, SEEK_SET) == 0);
  disk = malloc(size + 1);
  assert(disk != NULL && fread(disk, 1, size, file) == size);
  assert(fgetc(file) == EOF && fclose(file) == 0);
  assert(memcmp(saved, disk, size) == 0);
  ps2_triggers_release(w);
  w->world_time_ms = 100000;
  assert(ps2_triggers_restore(w, disk, size) == 0);
  assert(w->trigger_accum_ms == 0 && w->trig_elapsed_s[0] == 5);
  assert(w->trig_enabled[2] == 2 && w->trig_enabled[3] == 3);
  {
    uint8_t *again = NULL;
    size_t again_size;
    assert(ps2_triggers_save(w, &again, &again_size) == 0);
    assert(again_size == size && memcmp(again, saved, size) == 0);
    free(again);
  }
  states = w->trig_enabled;
  starts = w->trig_start_ms;
  seconds = w->trig_elapsed_s;
  w->trigger_accum_ms = 123;
  for(int bad = 0; bad < 6; ++bad) {
    size_t input_size = size;
    memcpy(disk, saved, size);
    if(bad == 0)
      input_size--;
    else if(bad == 1) {
      disk[size] = 0;
      input_size++;
    } else if(bad == 2)
      disk[13] = 4;
    else if(bad == 3)
      memset(disk + 27, 0xff, 4);
    else if(bad == 4)
      timer.param[7]++;
    else
      activate.param[13] = 2;
    assert(ps2_triggers_restore(w, disk, input_size) == -1);
    assert(w->trig_enabled == states && w->trig_start_ms == starts &&
           w->trig_elapsed_s == seconds && w->trigger_accum_ms == 123);
    assert(w->trig_enabled[0] == 1 && w->trig_elapsed_s[0] == 5);
    timer.param[7] = 10;
    activate.param[13] = 1;
  }
  triggers[0].f38 = -1;
  assert(ps2_triggers_init(w) == -1 && w->trig_enabled == states);
  assert(w->trig_start_ms == starts && w->trig_elapsed_s == seconds);
  triggers[0].f38 = 2;
  w->world_time_ms = 104999;
  assert(ps2_triggers_tick(w, 250) == 0);
  w->world_time_ms = 105000;
  assert(ps2_triggers_tick(w, 250) == 1);
  assert(w->trig_enabled[0] == PS2_TRIGGER_COMPLETED);
  assert(w->trig_elapsed_s[0] == 0 && w->trig_start_ms[0] == 0);
  w->world_time_ms = 110000;
  w->trig_enabled[4] = PS2_TRIGGER_ACTIVE;
  assert(ps2_triggers_tick(w, 250) == 1);
  assert(w->trig_enabled[1] == PS2_TRIGGER_ACTIVE && w->trig_elapsed_s[1] == 6);
  w->world_time_ms = 113999;
  assert(ps2_triggers_tick(w, 250) == 0);
  w->world_time_ms = 114000;
  assert(ps2_triggers_tick(w, 250) == 1);
  assert(w->trig_enabled[1] == PS2_TRIGGER_COMPLETED);
  assert(w->trig_enabled[2] == PS2_TRIGGER_COMPLETED && w->trig_enabled[3] == PS2_TRIGGER_ERROR);
  assert(ps2_triggers_tick(w, 250) == 0);
  /* Full native int32 seconds must not overflow a 32-bit ms conversion. */
  scenario->triggers.count = 1;
  triggers[0].f38 = INT32_MAX - 1;
  timer.param[7] = INT32_MAX;
  w->world_time_ms = 0;
  assert(ps2_triggers_init(w) == 0);
  w->world_time_ms = 999;
  assert(ps2_triggers_tick(w, 250) == 0);
  w->world_time_ms = 1000;
  assert(ps2_triggers_tick(w, 250) == 1);
  /* Preserve the existing unsigned world-clock wrap behavior. */
  triggers[0].f38 = 8;
  timer.param[7] = 10;
  w->world_time_ms = UINT32_MAX - 500u;
  assert(ps2_triggers_init(w) == 0);
  w->world_time_ms = 1498;
  assert(ps2_triggers_tick(w, 250) == 0);
  w->world_time_ms = 1499;
  assert(ps2_triggers_tick(w, 250) == 1);
  ps2_triggers_release(w);
  free(saved);
  free(disk);
  free(scenario);
  free(w);
}

static const char *archive_path; /* ALL_DATA.BIN */

static void check_message_history(ps2_live_world_t *w, const char *data_path,
                                  const char *elf_path) {
  ps2_scn_triggers_t original = w->session->world->triggers;
  ps2_scn_effect_t chat = {.type = 3, .text = "A retained chat message"};
  ps2_scn_trigger_t trigger = {
      .enabled = 1, .effect_count = 1, .effects = &chat};
  dc_live_menu_t menu = {.dialog = DC_LIVE_DIALOG_MESSAGES};
  uint16_t *empty = calloc(640u * 448u, sizeof *empty);
  uint16_t *filled = calloc(640u * 448u, sizeof *filled);
  char message[32], long_message[4096];
  unsigned changed = 0;
  unsigned before = w->message_count;
  const char *slash = strrchr(elf_path, '/');
  char directory[512];

  assert(original.triggers[0].effects[0].type == 20 &&
         original.triggers[0].effects[0].param[10] == 44002);
  assert(original.triggers[0].effects[0].param[12] == 0 &&
         original.triggers[0].effects[0].param[22] == 0);
  assert(snprintf(directory, sizeof directory, "%.*sLANG",
                  slash != NULL ? (int)(slash - elf_path + 1) : 0,
                  elf_path) < (int)sizeof directory);
  assert(empty != NULL && filled != NULL);
  chat.param[7] = w->active_player;
  ps2_triggers_release(w);
  w->session->world->triggers =
      (ps2_scn_triggers_t){.count = 1, .triggers = &trigger};
  assert(ps2_triggers_init(w) == 0);
  assert(ps2_triggers_tick(w, 250) == 1);
  assert(strcmp(ps2_live_world_message(w, w->message_count - 1),
                 chat.text) == 0);
  assert(w->message_count == before + 1);
  assert(strcmp(w->chat_text, chat.text) == 0);
  assert(ps2_triggers_tick(w, 13000) == 0);
  ps2_live_world_age_texts(w, 13000);
  assert(w->chat_text[0] == '\0');
  assert(strcmp(ps2_live_world_message(w, w->message_count - 1),
                 chat.text) == 0);
  {
    unsigned messages = w->message_count;
    uint32_t audio = w->audio_events;
    chat.param[7] = w->active_player == 1 ? 2 : 1;
    assert((size_t)chat.param[7] < w->registry.player_count);
    ps2_triggers_release(w);
    assert(ps2_triggers_init(w) == 0);
    assert(ps2_triggers_tick(w, 250) == 1);
    assert(w->message_count == messages);
    assert(w->chat_text[0] == '\0');
    assert(w->audio_events == audio);
    chat.param[7] = w->active_player;
  }
  {
    static const char *const starts[] = {
        "But if we're", "Si nous voulons", "Aber wenn wir",
        "Se vogliamo", "Si queremos"
    };
    chat.param[10] = 44002;
    for (int language = 0; language < PS2_LANGUAGE_COUNT; ++language) {
      assert(ps2_ui_select_language(directory, language) == 0);
      ps2_triggers_release(w);
      assert(ps2_triggers_init(w) == 0);
      assert(ps2_triggers_tick(w, 250) == 1);
      assert(strncmp(w->chat_text, starts[language],
                     strlen(starts[language])) == 0);
      assert(strcmp(ps2_live_world_message(w, w->message_count - 1),
                    w->chat_text) == 0);
      if (language == 1)
        assert(strchr(w->chat_text, '\xE0') != NULL);
    }
    chat.param[10] = 65535;
    ps2_triggers_release(w);
    assert(ps2_triggers_init(w) == 0);
    assert(ps2_triggers_tick(w, 250) == 1);
    assert(strcmp(w->chat_text, chat.text) == 0);
    chat.param[10] = 44808;
    assert(ps2_ui_select_language(directory, 1) == 0);
    ps2_triggers_release(w);
    assert(ps2_triggers_init(w) == 0);
    assert(ps2_triggers_tick(w, 250) == 1);
    assert(strlen(w->chat_text) > 255);
    assert(strcmp(ps2_live_world_message(w, w->message_count - 1),
                  w->chat_text) == 0);
    chat.type = 20;
    chat.param[10] = 44002;
    assert(ps2_ui_select_language(directory, 4) == 0);
    ps2_triggers_release(w);
    assert(ps2_triggers_init(w) == 0);
    unsigned messages = w->message_count;
    assert(ps2_triggers_tick(w, 250) == 1);
    assert(strncmp(w->instruction_text, "Si queremos", 11) == 0);
    assert(w->message_count == messages);
    assert(ps2_triggers_tick(w, 13000) == 0);
    ps2_live_world_age_texts(w, 13000);
    assert(strncmp(w->instruction_text, "Si queremos", 11) == 0);
    chat.type = 3;
    chat.param[7] = w->active_player;
    chat.param[10] = 65535;
    ps2_triggers_release(w);
    assert(ps2_triggers_init(w) == 0);
    assert(ps2_triggers_tick(w, 250) == 1);
    assert(strcmp(w->chat_text, chat.text) == 0);
    assert(strncmp(w->instruction_text, "Si queremos", 11) == 0);
    assert(ps2_triggers_tick(w, 13000) == 0);
    ps2_live_world_age_texts(w, 13000);
    assert(w->chat_text[0] == '\0');
    assert(strncmp(w->instruction_text, "Si queremos", 11) == 0);
    chat.type = 20;
    chat.param[10] = 44002;
    chat.param[22] = 1;
    ps2_triggers_release(w);
    assert(ps2_triggers_init(w) == 0);
    assert(ps2_triggers_tick(w, 250) == 1);
    assert(strncmp(w->instruction_text, "Si queremos", 11) == 0);
    chat.param[22] = 0;
    assert(ps2_ui_select_language(directory, 0) == 0);
    chat.param[10] = 44403;
    ps2_triggers_release(w);
    assert(ps2_triggers_init(w) == 0);
    assert(ps2_triggers_tick(w, 250) == 1);
    assert(strstr(w->instruction_text, "\n\nKeep exploring!") != NULL);
    chat.param[10] = 44019;
    ps2_triggers_release(w);
    assert(ps2_triggers_init(w) == 0);
    assert(ps2_triggers_tick(w, 250) == 1);
    assert(strstr(w->instruction_text, "\x11\x03\x11") != NULL);
    chat.param[10] = 65535;
    chat.text = "Line 1\r\nLine 2";
    ps2_triggers_release(w);
    assert(ps2_triggers_init(w) == 0);
    assert(ps2_triggers_tick(w, 250) == 1);
    assert(strcmp(w->instruction_text, "Line 1\nLine 2") == 0);
    memset(long_message, 'A', 600);
    long_message[510] = '\r';
    long_message[511] = '\n';
    long_message[512] = 'B';
    long_message[600] = '\0';
    chat.text = long_message;
    ps2_triggers_release(w);
    assert(ps2_triggers_init(w) == 0);
    assert(ps2_triggers_tick(w, 250) == 1);
    assert(strlen(w->instruction_text) == 511);
    assert(w->instruction_text[510] == '\n');
    chat.text = "One  two ";
    ps2_triggers_release(w);
    assert(ps2_triggers_init(w) == 0);
    assert(ps2_triggers_tick(w, 250) == 1);
    assert(strcmp(w->instruction_text, chat.text) == 0);
    chat.type = 21;
    chat.param[22] = 1;
    ps2_triggers_release(w);
    assert(ps2_triggers_init(w) == 0);
    assert(ps2_triggers_tick(w, 250) == 1);
    assert(strcmp(w->instruction_text, chat.text) == 0);
    chat.param[22] = 0;
    ps2_triggers_release(w);
    assert(ps2_triggers_init(w) == 0);
    assert(ps2_triggers_tick(w, 250) == 1);
    assert(w->instruction_text[0] == '\0');
    chat.type = 20;
    chat.text = "Default instruction slot";
    chat.param[22] = -1;
    ps2_triggers_release(w);
    assert(ps2_triggers_init(w) == 0);
    assert(ps2_triggers_tick(w, 250) == 1);
    assert(strcmp(w->instruction_text, chat.text) == 0);
    chat.type = 21;
    chat.param[22] = 3;
    ps2_triggers_release(w);
    assert(ps2_triggers_init(w) == 0);
    assert(ps2_triggers_tick(w, 250) == 1);
    assert(w->instruction_text[0] == '\0');
  }
  {
    unsigned changed_slots = 0;
    chat.type = 20;
    chat.param[10] = 65535;
    chat.param[22] = 1;
    chat.text = "Second instruction slot";
    assert(w->instruction_extra[0][0] == '\0');
    assert(dc_live_play_render_host(w, data_path, 0, 0, empty, 640, 448,
                                    640) == 0);
    ps2_triggers_release(w);
    assert(ps2_triggers_init(w) == 0);
    assert(ps2_triggers_tick(w, 250) == 1);
    assert(strcmp(w->instruction_extra[0], chat.text) == 0);
    assert(w->instruction_text[0] == '\0');
    assert(dc_live_play_render_host(w, data_path, 0, 0, filled, 640, 448,
                                    640) == 0);
    for (int y = 0; y < 448; ++y)
      for (int x = 0; x < 640; ++x) {
        if (x >= 24 && x < 444 && y >= 90 && y < 210)
          changed_slots += empty[y * 640 + x] != filled[y * 640 + x];
        else
          assert(empty[y * 640 + x] == filled[y * 640 + x]);
      }
    assert(changed_slots > 20);
    chat.param[22] = 2;
    chat.text = "Third instruction slot";
    ps2_triggers_release(w);
    assert(ps2_triggers_init(w) == 0);
    assert(ps2_triggers_tick(w, 250) == 1);
    assert(strcmp(w->instruction_extra[0], "Second instruction slot") == 0);
    assert(strcmp(w->instruction_extra[1], chat.text) == 0);
    chat.type = 21;
    chat.param[22] = 1;
    ps2_triggers_release(w);
    assert(ps2_triggers_init(w) == 0);
    assert(ps2_triggers_tick(w, 250) == 1);
    assert(w->instruction_extra[0][0] == '\0');
    assert(strcmp(w->instruction_extra[1], "Third instruction slot") == 0);
    chat.param[22] = 2;
    ps2_triggers_release(w);
    assert(ps2_triggers_init(w) == 0);
    assert(ps2_triggers_tick(w, 250) == 1);
    assert(w->instruction_extra[1][0] == '\0');
  }
  {
    ps2_scn_effect_t tribute = {.type = 5};
    int donor = w->active_player, recipient = donor == 1 ? 2 : 1;
    float donor_resources[PS2_LIVE_PLAYER_RESOURCE_COUNT];
    float recipient_resources[PS2_LIVE_PLAYER_RESOURCE_COUNT];
    assert(donor != recipient && (size_t)recipient < w->registry.player_count);
    memcpy(donor_resources, w->players[donor].resources, sizeof donor_resources);
    memcpy(recipient_resources, w->players[recipient].resources,
           sizeof recipient_resources);
    tribute.param[0] = 1000;
    tribute.param[1] = 10;
    tribute.param[2] = 4;
    tribute.param[7] = donor;
    tribute.param[8] = recipient;
    w->players[donor].resources[4] = 5.0f;
    w->players[recipient].resources[4] = 3.0f;
    trigger.effects = &tribute;
    ps2_triggers_release(w);
    assert(ps2_triggers_init(w) == 0);
    assert(ps2_triggers_tick(w, 250) == 1);
    assert(w->players[donor].resources[4] == 0.0f);
    assert(w->players[recipient].resources[4] == 8.0f);
    assert(w->players[donor].resources[0x35] ==
           donor_resources[0x35] + 5.0f);
    assert(w->players[donor].resources[0xaf] ==
           donor_resources[0xaf] + 5.0f);
    assert(w->players[donor].resources[0x65 + recipient] ==
           donor_resources[0x65 + recipient] + 5.0f);
    assert(w->players[recipient].resources[0xab] ==
           recipient_resources[0xab] + 5.0f);
    assert(w->players[recipient].resources[0x9b + donor] ==
           recipient_resources[0x9b + donor] + 5.0f);
    memcpy(w->players[donor].resources, donor_resources, sizeof donor_resources);
    memcpy(w->players[recipient].resources, recipient_resources,
           sizeof recipient_resources);
    tribute.param[2] = PS2_LIVE_PLAYER_RESOURCE_COUNT;
    w->trig_enabled[0] = 1;
    assert(ps2_triggers_tick(w, 250) == -1);
    assert(memcmp(w->players[donor].resources, donor_resources,
                  sizeof donor_resources) == 0);
  }
  {
    ps2_scn_effect_t create = {.type = 11};
    int32_t next = w->object_pool.next;
    int32_t recycled = w->object_pool.recycled;
    int32_t remaining = w->object_pool.remaining;
    int spawned = w->spawn_count;
    int fired = w->triggers_fired;
    create.param[7] = w->active_player;
    create.param[6] = 83;
    create.param[14] = (int32_t)w->players[w->active_player].objects.items[0]->x;
    create.param[15] = (int32_t)w->players[w->active_player].objects.items[0]->y;
    trigger.effects = &create;
    w->trig_enabled[0] = 1;
    w->object_pool.next = PS2_POOL_NORMAL_COUNT;
    w->object_pool.recycled = w->object_pool.remaining = 0;
    assert(ps2_triggers_tick(w, 250) == -1);
    assert(w->spawn_count == spawned && w->triggers_fired == fired);
    w->trig_enabled[0] = 1;
    w->trigger_accum_ms = 250;
    assert(ps2_live_world_tick(w, 50) == -1);
    assert(w->spawn_count == spawned && w->triggers_fired == fired);
    w->object_pool.next = next;
    w->object_pool.recycled = recycled;
    w->object_pool.remaining = remaining;
  }
  ps2_triggers_release(w);
  w->session->world->triggers = original;

  for (int i = 0; i < 60; ++i) {
    snprintf(message, sizeof message, "Message %d", i);
    assert(ps2_live_world_record_message(w, message) == 0);
  }
  assert(w->message_count == 51);
  assert(strcmp(ps2_live_world_message(w, 0), "Message 9") == 0);
  assert(strcmp(ps2_live_world_message(w, 50), "Message 59") == 0);
  assert(ps2_live_world_message(w, 51) == NULL);

  before = w->message_count;
  w->message_count = 0;
  assert(dc_live_play_render_menu_host(w, data_path, 0, 0, empty, 640, 448,
                                       640, &menu) == 0);
  w->message_count = before;
  memset(long_message, 'M', sizeof long_message - 1);
  long_message[sizeof long_message - 1] = '\0';
  assert(ps2_live_world_record_message(w, long_message) == 0);
  assert(dc_live_play_render_menu_host(w, data_path, 0, 0, filled, 640, 448,
                                       640, &menu) == 0);
  for (int y = 0; y < 448; ++y)
    for (int x = 0; x < 640; ++x) {
      if (x >= 109 && x < 531 && y >= 54 && y < 352)
        changed += empty[y * 640 + x] != filled[y * 640 + x];
      else
        assert(empty[y * 640 + x] == filled[y * 640 + x]);
    }
  assert(changed > 1000);
  free(empty);
  free(filled);
}

static void check_native_selection_geometry(void) {
  /* Captured by executing 264AD0/1F1800 from SLES-50282, not the port. */
  static const int16_t rectangle[4][2] = {
      {350, 127}, {410, 157}, {290, 217}, {230, 187}};
  static const int16_t half_health[8] = {338, 58, 361, 59, 350, 1, 351, 1};
  static const int16_t full_health[8] = {338, 58, 361, 59, 361, 1, -1, 0};
  static const int16_t octagon[8][2] = {
      {315, 169}, {320, 169}, {324, 169}, {325, 172},
      {324, 174}, {320, 174}, {315, 174}, {314, 172}};
  static const int16_t dodecagon[12][2] = {
      {314, 169}, {318, 168}, {321, 168}, {325, 169},
      {327, 171}, {327, 172}, {325, 174}, {321, 175},
      {318, 175}, {314, 174}, {312, 172}, {312, 171}};
  static const int16_t large_circle[12][2] = {
      {299, 161}, {312, 157}, {327, 157}, {340, 161},
      {348, 168}, {348, 175}, {340, 182}, {327, 186},
      {312, 186}, {299, 182}, {291, 175}, {291, 168}};
  ps2_object_master_t master = {0};
  ps2_object_t object = {0};
  ps2_obstruction_record_t obstruction = {0};
  ps2_scn_map_t map = {0};
  ps2_object_selection_geometry_t geometry;
  master.f94 = 2.0f;
  master.f98 = 1.0f;
  master.f9C = 3.0f;
  master.size_x = 9.0f;
  master.size_y = 8.0f;
  master.size_z = 7.0f;
  master.hitpoints = 100;
  object.master = &master;
  object.hitpoints = 50.0f;
  object.x = object.y = 8.0f;
  assert(ps2_object_selection_geometry(&object, NULL, 1, 320, 172, &geometry) == 1);
  assert(geometry.count == 4 && geometry.color == 0xFF && geometry.has_health);
  assert(memcmp(geometry.points, rectangle, sizeof rectangle) == 0);
  assert(memcmp(geometry.health, half_health, sizeof half_health) == 0);
  object.hitpoints = 100.0f;
  assert(ps2_object_selection_geometry(&object, NULL, 1, 320, 172, &geometry) == 1);
  assert(memcmp(geometry.health, full_health, sizeof full_health) == 0);
  object.hitpoints = 50.0f;
  assert(ps2_object_selection_geometry(&object, NULL, 3, 320, 172, &geometry) == 1);
  assert(geometry.color == 0xF1 && geometry.has_health);
  assert(memcmp(geometry.points, rectangle, sizeof rectangle) == 0);
  assert(ps2_object_selection_geometry(&object, NULL, 9, 320, 172, &geometry) == 1);
  assert(geometry.color == 0xF3 && !geometry.has_health);
  object.hitpoints = 0.9f;
  assert(ps2_object_selection_geometry(&object, NULL, 1, 320, 172, &geometry) == 1);
  assert(!geometry.has_health);

  map.width = map.height = 24;
  map.tiles = calloc(24u * 24u, sizeof *map.tiles);
  assert(map.tiles != NULL);
  ps2_scn_map_rebuild_geometry(&map);
  obstruction.kind = 5;
  obstruction.geometry[0] = obstruction.geometry[1] = 8.0f;
  obstruction.geometry[2] = 0.5f;
  object.obstruction = &obstruction;
  master.f94 = 0.1f;
  assert(ps2_object_selection_geometry(&object, &map, 1, 320, 172, &geometry) == 1);
  assert(geometry.count == 8 && !geometry.has_health);
  assert(memcmp(geometry.points, octagon, sizeof octagon) == 0);
  master.f94 = 0.125f;
  assert(ps2_object_selection_geometry(&object, &map, 1, 320, 172, &geometry) == 1);
  assert(geometry.count == 12);
  assert(memcmp(geometry.points, dodecagon, sizeof dodecagon) == 0);
  master.f94 = 0.0f;
  assert(ps2_object_selection_geometry(&object, &map, 1, 320, 172, &geometry) == 1);
  assert(geometry.count == 12);
  assert(memcmp(geometry.points, large_circle, sizeof large_circle) == 0);
  assert(obstruction.geometry[2] == 0.5f);
  free(map.tiles);
}

static int capture_cue(void *ctx, uint16_t sample) {
  (void)ctx;
  emitted_sample = sample;
  return 0;
}

static int file_reader(void *ctx, uint32_t lba, uint32_t count, void *dst) {
  FILE *f = ctx;
  size_t want = (size_t)count * 2048u, got;
  if (fseek(f, (long)lba * 2048L, SEEK_SET) != 0)
    return -1;
  got = fread(dst, 1, want, f);
  if (got == 0 && want != 0)
    return -1;
  memset((uint8_t *)dst + got, 0, want - got);
  return 0;
}

static uint32_t read_u32_le(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
         ((uint32_t)p[3] << 24);
}

static void check_menu_background(const char *data_path, const uint16_t *fb,
                                   int id, int x, int y) {
  FILE *f = fopen(data_path, "rb");
  drs_archive_t archive;
  uint8_t *blob = NULL, palette[256][3];
  uint32_t offset, size, pixels;
  unsigned matched = 0, visible = 0;
  int width, height, pitch;
  assert(f != NULL);
  assert(drs_open_archive(f, DRS_ARCHIVE_INTERFACE, &archive) == 0);
  assert(drs_load_palette(f, &archive, 50500, palette) == 0);
  assert(drs_find(&archive, "slp", id, &offset, &size) == 0);
  assert(drs_read_blob(f, offset, size, &blob) == 0 && size >= 24);
  assert(blob[6] == 1 && blob[7] == 0);
  pixels = read_u32_le(blob + 8);
  width = blob[16] | blob[17] << 8;
  height = blob[18] | blob[19] << 8;
  pitch = (width + 7) & ~7;
  assert(pixels + (unsigned)(pitch * height) <= size);
  for (int row = 0; row < height; ++row) {
    if (y + row < 0 || y + row >= 448)
      continue;
    ++visible;
    for (int col = 0; col < 16; ++col) {
      uint8_t v = blob[pixels + row * pitch + col];
      if (v != 255) {
        uint16_t want = (uint16_t)(((palette[v][0] & 0xF8u) << 8) |
                                   ((palette[v][1] & 0xFCu) << 3) |
                                   (palette[v][2] >> 3));
        assert(fb[(y + row) * 640 + x + col] == want);
        ++matched;
      }
    }
  }
  assert(matched > visible * 8u);
  free(blob);
  drs_close_archive(&archive);
  fclose(f);
}

static void dump_live_frame(const char *name, const uint16_t *fb) {
  const char *directory = getenv("AOE2DC_DUMP_MENUS");
  char path[1024];
  FILE *f;
  if (directory == NULL)
    return;
  assert(snprintf(path, sizeof path, "%s/%s.ppm",
                   directory, name) < (int)sizeof path);
  f = fopen(path, "wb");
  assert(f != NULL && fprintf(f, "P6\n640 448\n255\n") > 0);
  for (int i = 0; i < 640 * 448; ++i) {
    uint16_t p = fb[i];
    unsigned char rgb[3] = {(unsigned char)((p >> 11) << 3),
                            (unsigned char)(((p >> 5) & 63) << 2),
                            (unsigned char)((p & 31) << 3)};
    assert(fwrite(rgb, 1, sizeof rgb, f) == sizeof rgb);
  }
  assert(fclose(f) == 0);
}

static void dump_live_menu(const dc_live_menu_t *menu, const uint16_t *fb) {
  char name[32];
  assert(snprintf(name, sizeof name, "live-menu-%d", menu->dialog) <
         (int)sizeof name);
  dump_live_frame(name, fb);
}

static void check_control_groups(ps2_live_world_t *world, const char *data_path) {
  ps2_object_list_t *list = &world->players[world->active_player].objects;
  ps2_object_t *a = NULL, *b = NULL;
  uint8_t *groups = malloc((size_t)list->count);
  int16_t selection[PS2_LIVE_MAX_SELECTION];
  int selected_count = world->selected_count;
  float old_x = world->pending_cam_x, old_y = world->pending_cam_y;
  uint8_t old_pending = world->has_pending_cam;
  const dc_options_t options = {40, 40, 1, DC_OPTIONS_SCROLL_INITIAL, 1, 0, 0, 0, 0, 0, 0};
  dc_live_menu_t menu;
  uint16_t *before = calloc(640u * 448u, sizeof *before);
  uint16_t *after = calloc(640u * 448u, sizeof *after);
  assert(groups != NULL && before != NULL && after != NULL);
  memcpy(selection, world->selected_ids, sizeof selection);
  for (int i = 0; i < list->count; ++i) {
    ps2_object_t *o = list->items[i];
    groups[i] = o != NULL ? o->f37 : 0;
    if (o == NULL)
      continue;
    o->f37 = 0;
    if (o->master == NULL || o->state > 2 || (o->f36 & 8) ||
        o->master->type != GENIE_UNIT_CREATABLE)
      continue;
    if (a == NULL)
      a = o;
    else if (o->master->f75 == a->master->f75 && b == NULL)
      b = o;
  }
  assert(a != NULL && b != NULL);
  dc_live_menu_open_grouping(&menu, world, &options);
  assert(menu.selected == 14 && menu.group_mode == PS2_LIVE_GROUP_CREATE);
  assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_CONTINUE);
  assert(menu.dialog == DC_LIVE_DIALOG_NONE);
  dc_live_menu_open_grouping(&menu, world, &options);
  assert(dc_live_play_render_menu_host(world, data_path, 0, 0, before,
                                       640, 448, 640, &menu) == 0);
  check_menu_background(data_path, before, 56240, 162, 106);
  dump_live_menu(&menu, before);
  assert(dc_live_menu_hit(&menu, 327, 217) == 1);
  assert(dc_live_menu_hit(&menu, 357, 187) == 5);
  assert(dc_live_menu_hit(&menu, 387, 157) == 9);
  assert(dc_live_menu_hit(&menu, 240, 160) == 10);
  assert(dc_live_menu_hit(&menu, 327, 247) == 0);
  assert(dc_live_menu_hit(&menu, 350, 290) == 14);
  assert(dc_live_menu_hit(&menu, 326, 276) == -1);
  menu.selected = 1;
  dc_live_menu_move(&menu, -1, 0);
  assert(menu.selected == 12);
  dc_live_menu_move(&menu, 1, 0);
  assert(menu.selected == 1);
  dc_live_menu_move(&menu, 0, -1);
  assert(menu.selected == 4);
  dc_live_menu_move(&menu, 0, -1);
  assert(menu.selected == 7);
  dc_live_menu_move(&menu, 0, -1);
  assert(menu.selected == 14);
  dc_live_menu_back(&menu);
  assert(menu.dialog == DC_LIVE_DIALOG_NONE);

  assert(ps2_live_world_select(world, a, 0) == 1);
  assert(ps2_live_world_control_group(world, 5, PS2_LIVE_GROUP_CREATE) == 0);
  assert(a->f37 == 5 && b->f37 == 0);
  dc_live_menu_open_grouping(&menu, world, &options);
  assert(menu.group_mode == PS2_LIVE_GROUP_CENTER && menu.group_present[4]);
  menu.group_mode = PS2_LIVE_GROUP_CREATE;
  assert(dc_live_play_render_menu_host(world, data_path, 0, 0, after,
                                       640, 448, 640, &menu) == 0);
  unsigned color_changes = 0;
  for (int y = 186; y < 216; ++y)
    for (int x = 356; x < 386; ++x)
      color_changes += before[y * 640 + x] != after[y * 640 + x];
  assert(color_changes > 10);
  menu.selected = 11;
  assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_CONTINUE);
  assert(menu.dialog == DC_LIVE_DIALOG_GROUPING &&
         menu.group_mode == PS2_LIVE_GROUP_ADD);
  assert(ps2_live_world_select(world, b, 0) == 1);
  menu.selected = 5;
  assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_CONTROL_GROUP);
  assert(menu.dialog == DC_LIVE_DIALOG_NONE && menu.group_number == 5);
  assert(ps2_live_world_control_group(world, menu.group_number,
                                      menu.group_mode) == 0);
  assert(a->f37 == 5 && b->f37 == 5 && world->selected_count == 2);
  uint8_t secondary_flags = b->f36;
  b->f36 |= 8;
  assert(ps2_live_world_select(world, a, 0) == 1);
  assert(ps2_live_world_control_group(world, 5, PS2_LIVE_GROUP_ADD) == 0);
  assert(a->f37 == 5 && b->f37 == 5 && !(b->f36 & 8));
  b->f36 = secondary_flags;
  ps2_live_world_clear_selection(world);
  assert(ps2_live_world_control_group(world, 5, PS2_LIVE_GROUP_CREATE) == 0);
  assert(a->f37 == 5 && b->f37 == 5);
  assert(ps2_live_world_control_group(world, 5, PS2_LIVE_GROUP_SELECT) == 0);
  assert(world->selected_count == 2);
  assert(ps2_live_world_control_group(world, 5, PS2_LIVE_GROUP_CENTER) == 0);
  assert(world->selected_count == 2 && world->has_pending_cam);
  ps2_object_t *last = ps2_func_332E60(
      &world->registry, world->selected_ids[world->selected_count - 1]);
  assert(last != NULL && world->pending_cam_x == last->x &&
         world->pending_cam_y == last->y);
  assert(ps2_live_world_select(world, b, 0) == 1);
  assert(ps2_live_world_control_group(world, 5, PS2_LIVE_GROUP_CREATE) == 0);
  assert(a->f37 == 0 && b->f37 == 5 && world->selected_count == 1);
  uint8_t flags = b->f36;
  b->f36 |= 8;
  assert(ps2_live_world_control_group(world, 6, PS2_LIVE_GROUP_CREATE) == 0);
  assert(b->f37 == 5);
  b->f36 = flags;
  assert(ps2_live_world_control_group(world, 0, PS2_LIVE_GROUP_CREATE) == -1);
  assert(b->f37 == 5);
  dc_live_menu_open_grouping(&menu, world, &options);
  menu.selected = 0;
  assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_CONTROL_GROUP);
  assert(menu.group_mode == PS2_LIVE_GROUP_DISSOLVE);
  assert(ps2_live_world_control_group(world, 0, menu.group_mode) == 0);
  assert(b->f37 == 0);
  assert(ps2_live_world_control_group(world, 5, PS2_LIVE_GROUP_SELECT) == 0);
  assert(world->selected_count == 0);
  for (int i = 0; i < list->count; ++i)
    if (list->items[i] != NULL)
      list->items[i]->f37 = groups[i];
  memcpy(world->selected_ids, selection, sizeof selection);
  world->selected_count = selected_count;
  world->pending_cam_x = old_x;
  world->pending_cam_y = old_y;
  world->has_pending_cam = old_pending;
  free(groups);
  free(before);
  free(after);
  puts("control groups: create/add/select/center/delete, keypad, cancel and "
       "original artwork OK");
}

static void check_shortcuts(ps2_live_world_t *world, const char *data_path) {
  const dc_options_t options = {40, 40, 1, DC_OPTIONS_SCROLL_INITIAL, 1, 0, 0, 0, 0, 0, 0};
  dc_live_menu_t menu;
  ps2_object_list_t *list = &world->players[world->active_player].objects;
  ps2_object_t *first = ps2_live_world_find_building(world, 109, NULL);
  ps2_object_t *last = first;
  int16_t selection[PS2_LIVE_MAX_SELECTION];
  int selected_count = world->selected_count;
  float old_x = world->pending_cam_x, old_y = world->pending_cam_y;
  uint8_t old_pending = world->has_pending_cam;
  uint16_t *before = calloc(640u * 448u, sizeof *before);
  uint16_t *after = calloc(640u * 448u, sizeof *after);
  assert(first != NULL && before != NULL && after != NULL);
  memcpy(selection, world->selected_ids, sizeof selection);
  for (int i = 0; i < list->count; ++i)
    if (list->items[i] != NULL && list->items[i]->master != NULL &&
        list->items[i]->master->id == 109 && list->items[i]->state < 3)
      last = list->items[i];
  ps2_object_t *building = ps2_live_world_spawn_unit(
      world, world->active_player, 109, 12.0f, 12.0f, 0.0f, 1);
  assert(building != NULL);
  assert(ps2_live_world_find_building(world, 109, NULL) == first);
  assert(ps2_live_world_find_building(world, 109, last) == building);
  assert(ps2_live_world_find_building(world, 109, building) == first);
  assert(ps2_live_world_select(world, last, 0) == 1);
  assert(ps2_live_world_goto_building(world, 109) == 0);
  assert(world->selected_count == 1 && world->selected_ids[0] == building->id);
  assert(world->has_pending_cam && world->pending_cam_x == building->x &&
         world->pending_cam_y == building->y);
  building->state = 3;
  assert(ps2_live_world_find_building(world, 109, last) == first);
  building->state = 1;

  dc_live_menu_open_shortcuts(&menu, world, &options);
  assert(menu.dialog == DC_LIVE_DIALOG_SHORTCUTS && menu.selected == 23);
  assert(menu.shortcut_enabled[0] && menu.shortcut_enabled[14]);
  assert(dc_live_menu_hit(&menu, 177, 136) == 0);
  assert(dc_live_menu_hit(&menu, 417, 212) == 14);
  assert(dc_live_menu_hit(&menu, 257, 288) == 20);
  assert(dc_live_menu_hit(&menu, 297, 288) == 21);
  assert(dc_live_menu_hit(&menu, 337, 288) == 22);
  assert(dc_live_menu_hit(&menu, 261, 376) == 23);
  assert(dc_live_menu_hit(&menu, 216, 135) == -1);
  dc_live_menu_move(&menu, 0, 1);
  assert(menu.selected == 2);
  menu.selected = 19;
  dc_live_menu_move(&menu, 0, 1);
  assert(menu.selected == 22);
  dc_live_menu_move(&menu, -1, 0);
  assert(menu.selected == 21);
  dc_live_menu_move(&menu, 0, -1);
  assert(menu.selected == 17);
  menu.selected = 23;
  assert(dc_live_play_render_menu_host(world, data_path, 0, 0, before,
                                       640, 448, 640, &menu) == 0);
  check_menu_background(data_path, before, 56232, 160, 89);
  dump_live_menu(&menu, before);
  menu.shortcut_enabled[0] = 0;
  assert(dc_live_play_render_menu_host(world, data_path, 0, 0, after,
                                       640, 448, 640, &menu) == 0);
  unsigned changes = 0;
  for (int y = 135; y < 168; ++y)
    for (int x = 176; x < 216; ++x)
      changes += before[y * 640 + x] != after[y * 640 + x];
  assert(changes > 100);
  menu.shortcut_enabled[0] = 1;
  menu.selected = 17;
  assert(menu.shortcut_enabled[15] && menu.shortcut_enabled[16] && menu.shortcut_enabled[17]);
  menu.shortcut_enabled[17] = 0; /* one that is off does nothing */
  assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_CONTINUE);
  assert(menu.dialog == DC_LIVE_DIALOG_SHORTCUTS);
  menu.shortcut_enabled[17] = 1;
  for (menu.selected = 15; menu.selected < 18; ++menu.selected) {
    assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_SHORTCUT);
    assert(menu.dialog == DC_LIVE_DIALOG_NONE);
    menu.dialog = DC_LIVE_DIALOG_SHORTCUTS;
  }
  menu.selected = 0;
  assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_SHORTCUT);
  assert(menu.dialog == DC_LIVE_DIALOG_NONE);
  assert(dc_live_menu_apply_shortcut(&menu, world) == 0);
  assert(world->selected_count == 1 && world->selected_ids[0] == first->id);
  assert(world->pending_cam_x == first->x && world->pending_cam_y == first->y);
  dc_live_menu_open_shortcuts(&menu, world, &options);
  menu.selected = 14;
  assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_SHORTCUT);
  assert(dc_live_menu_apply_shortcut(&menu, world) == 0);
  assert(world->pending_cam_x == (float)ps2_func_123350(first->x) &&
         world->pending_cam_y == (float)ps2_func_123350(first->y));
  dc_live_menu_open_shortcuts(&menu, world, &options);
  dc_live_menu_back(&menu);
  assert(menu.dialog == DC_LIVE_DIALOG_NONE);
  ps2_live_world_clear_selection(world);
  dc_live_menu_open_shortcuts(&menu, world, &options);
  assert(!menu.shortcut_enabled[14]);
  assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_CONTINUE);
  assert(menu.dialog == DC_LIVE_DIALOG_NONE);
  memcpy(world->selected_ids, selection, sizeof selection);
  world->selected_count = selected_count;
  world->pending_cam_x = old_x;
  world->pending_cam_y = old_y;
  world->has_pending_cam = old_pending;
  free(before);
  free(after);
  puts("shortcuts: original icon grid/disabled art, building cycling, "
       "state gates, center-selection and cancel OK");
}

static void check_building_counts(ps2_live_world_t *world, const char *data_path) {
  ps2_object_player_t *player = &world->players[world->active_player];
  ps2_object_counts_t old_counts = player->counts_a;
  int selected_count = world->selected_count;
  const dc_options_t options = {40, 40, 1, DC_OPTIONS_SCROLL_INITIAL, 1, 0, 0, 0, 0, 0, 0};
  dc_live_menu_t menu;
  uint16_t *before = calloc(640u * 448u, sizeof *before);
  uint16_t *after = calloc(640u * 448u, sizeof *after);
  uint16_t *expected = calloc(640u * 448u, sizeof *expected);
  char text[64];
  assert(before != NULL && after != NULL && expected != NULL);
  world->selected_count = 0;
  player->counts_a.by_class[3] = 500;
  player->counts_a.by_class[27] = 0;
  player->counts_a.by_class[49] = 0;
  player->counts_a.by_class[52] = 0;
  player->counts_a.by_class[39] = 20;
  player->counts_a.by_id[109] = 99;
  memset(&menu, 0, sizeof menu);
  assert(dc_live_play_render_menu_host(world, data_path, 0, 0, before,
                                       640, 448, 640, &menu) == 0);
  dc_live_menu_open_shortcuts(&menu, world, &options);
  assert(menu.shortcut_enabled[18]);
  menu.selected = 18;
  assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_BUILDING_COUNTS);
  assert(menu.dialog == DC_LIVE_DIALOG_NONE && menu.show_building_counts);
  assert(dc_live_play_render_menu_host(world, data_path, 0, 0, after,
                                       640, 448, 640, &menu) == 0);
  assert(snprintf(text, sizeof text, ps2_ui_string(0xDAC3), 200, 5, 10) > 0);
  memcpy(expected, before, 640u * 448u * sizeof *expected);
  ps2_surface_t surf = {expected + 41 * 640 + 24, 640, 400, 24};
  ps2_ui_draw_native_text_box(&surf, 0, 0, 0, 400, 24, text,
                              PS2_ALIGN_LEFT, 0xFFFFFFu);
  assert(memcmp(expected, after, 640u * 448u * sizeof *expected) == 0);
  unsigned changes = 0;
  for (int y = 0; y < 448; ++y)
    for (int x = 0; x < 640; ++x)
      if (before[y * 640 + x] != after[y * 640 + x]) {
        assert(x >= 24 && x < 424 && y >= 41 && y < 65);
        ++changes;
      }
  assert(changes > 100);
  player->counts_a.by_class[3] = 190;
  player->counts_a.by_class[39] = 10;
  player->counts_a.by_id[109] = 5;
  assert(dc_live_play_render_menu_host(world, data_path, 0, 0, expected,
                                       640, 448, 640, &menu) == 0);
  assert(memcmp(expected, after, 640u * 448u * sizeof *expected) == 0);
  dc_live_menu_open_shortcuts(&menu, world, &options);
  menu.show_building_counts = 1;
  menu.selected = 18;
  assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_BUILDING_COUNTS);
  assert(menu.dialog == DC_LIVE_DIALOG_NONE && !menu.show_building_counts);
  assert(dc_live_play_render_menu_host(world, data_path, 0, 0, expected,
                                       640, 448, 640, &menu) == 0);
  assert(memcmp(expected, before, 640u * 448u * sizeof *expected) == 0);
  player->counts_a = old_counts;
  world->selected_count = selected_count;
  free(before);
  free(after);
  free(expected);
  puts("building counts: original toggle, exact 200/5/10 caps, font 0, "
       "single-player rectangle and on/off framebuffer OK");
}

static void check_live_menus(ps2_live_world_t *world, const char *data_path) {
  static const struct {
    int row;
    dc_live_dialog_t dialog;
    int background, x, y;
  } screens[] = {
      {0, DC_LIVE_DIALOG_MESSAGES, 50224, 0, 0},
      {1, DC_LIVE_DIALOG_DIPLOMACY, 50224, 0, 0},
      {3, DC_LIVE_DIALOG_OPTIONS, 50224, 0, 0},
      {4, DC_LIVE_DIALOG_TIME, 56240, 162, 106},
      {5, DC_LIVE_DIALOG_MEMORY, 56240, 162, 106}};
  const dc_options_t options = {40, 40, 1, DC_OPTIONS_SCROLL_INITIAL, 1, 0, 0, 0, 0, 0, 0};
  dc_live_menu_t menu;
  uint16_t *before = calloc(640u * 448u, sizeof *before);
  uint16_t *after = calloc(640u * 448u, sizeof *after);
  unsigned changed = 0;
  assert(before != NULL && after != NULL);
  dc_live_menu_open(&menu, world, &options);
  assert(menu.player_count > 0 && menu.player_count <= 4);
  assert(memcmp(&menu.options, &options, sizeof options) == 0);
  assert(dc_live_play_render_menu_host(world, data_path, 0, 0, before,
                                       640, 448, 640, &menu) == 0);
  check_menu_background(data_path, before, 56232, 160, 89);
  dump_live_menu(&menu, before);
  for (unsigned i = 0; i < sizeof screens / sizeof screens[0]; ++i) {
    menu.selected = screens[i].row;
    assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_CONTINUE);
    assert(menu.dialog == screens[i].dialog);
    if (menu.dialog == DC_LIVE_DIALOG_TIME)
      menu.played_ms = (12u * 3600u + 34u * 60u + 56u) * 1000u;
    assert(dc_live_play_render_menu_host(world, data_path, 0, 0, before,
                                         640, 448, 640, &menu) == 0);
    check_menu_background(data_path, before, screens[i].background,
                            screens[i].x, screens[i].y);
    if (menu.dialog == DC_LIVE_DIALOG_TIME) {
      FILE *file = fopen(data_path, "rb");
      drs_archive_t archive;
      uint8_t palette[256][3];
      static const uint8_t indices[6] = {132, 130, 131, 131, 132, 130};
      uint32_t world_time = world->world_time_ms;
      unsigned time_changes = 0;
      assert(file != NULL &&
             drs_open_archive(file, DRS_ARCHIVE_INTERFACE, &archive) == 0 &&
             drs_load_palette(file, &archive, 50500, palette) == 0);
      for (int layer = 0; layer < 3; ++layer) {
        const uint8_t *top = palette[indices[layer]];
        const uint8_t *bottom = palette[indices[5 - layer]];
        uint16_t top_color = (uint16_t)(((top[0] & 0xF8u) << 8) |
                                       ((top[1] & 0xFCu) << 3) | (top[2] >> 3));
        uint16_t bottom_color = (uint16_t)(((bottom[0] & 0xF8u) << 8) |
                                          ((bottom[1] & 0xFCu) << 3) |
                                          (bottom[2] >> 3));
        for (int x = 343; x < 457; ++x) {
          assert(before[(197 + layer) * 640 + x] == top_color);
          assert(before[(224 - layer) * 640 + x] == bottom_color);
        }
        assert(before[210 * 640 + 459 - layer] == top_color);
        assert(before[210 * 640 + 340 + layer] == bottom_color);
      }
      drs_close_archive(&archive);
      fclose(file);
      world->world_time_ms += 1000u;
      assert(dc_live_play_render_menu_host(world, data_path, 0, 0, after,
                                           640, 448, 640, &menu) == 0);
      world->world_time_ms = world_time;
      for (int y = 197; y < 225; ++y)
        assert(memcmp(&before[y * 640 + 340], &after[y * 640 + 340],
                       120u * sizeof *before) == 0);
      menu.played_ms += 1000u;
      assert(dc_live_play_render_menu_host(world, data_path, 0, 0, after,
                                           640, 448, 640, &menu) == 0);
      for (int y = 197; y < 225; ++y)
        for (int x = 340; x < 460; ++x)
          time_changes += before[y * 640 + x] != after[y * 640 + x];
      assert(time_changes > 0);
    }
    if (menu.dialog == DC_LIVE_DIALOG_DIPLOMACY) {
      char *raw_name = world->session->world->player[1].name;
      ps2_scenario_t *scenario = &world->session->world->scenario;
      char scenario_name[sizeof scenario->player_name[0]];
      assert(scenario->player_name_id[0] >= 0);
      assert(ps2_ui_string((unsigned)scenario->player_name_id[0])[0] != '\0');
      memcpy(scenario_name, scenario->player_name[0], sizeof scenario_name);
      strcpy(scenario->player_name[0], "Internal scenario name");
      world->session->world->player[1].name = "Internal player name";
      assert(dc_live_play_render_menu_host(world, data_path, 0, 0, after,
                                           640, 448, 640, &menu) == 0);
      world->session->world->player[1].name = raw_name;
      memcpy(scenario->player_name[0], scenario_name, sizeof scenario_name);
      assert(memcmp(before, after, 640u * 448u * sizeof *before) == 0);
      {
        int32_t name_id = scenario->player_name_id[0];
        char default_name[32];
        scenario->player_name_id[0] = -1;
        scenario->player_name[0][0] = '\0';
        world->session->world->player[1].name = NULL;
        assert(dc_live_play_render_menu_host(world, data_path, 0, 0, after,
                                             640, 448, 640, &menu) == 0);
        snprintf(default_name, sizeof default_name, ps2_ui_string(9652), 1);
        world->session->world->player[1].name = default_name;
        assert(dc_live_play_render_menu_host(world, data_path, 0, 0, before,
                                             640, 448, 640, &menu) == 0);
        assert(memcmp(before, after, 640u * 448u * sizeof *before) == 0);
        world->session->world->player[1].name = raw_name;
        scenario->player_name_id[0] = name_id;
        memcpy(scenario->player_name[0], scenario_name, sizeof scenario_name);
        assert(dc_live_play_render_menu_host(world, data_path, 0, 0, before,
                                             640, 448, 640, &menu) == 0);
      }
    }
    dump_live_menu(&menu, before);
    dc_live_menu_back(&menu);
    assert(menu.dialog == DC_LIVE_DIALOG_MENU &&
           menu.selected == screens[i].row);
  }
  menu.selected = 3;
  assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_CONTINUE);
  menu.selected = 4;
  assert(dc_live_play_render_menu_host(world, data_path, 0, 0, before,
                                       640, 448, 640, &menu) == 0);
  dc_live_menu_adjust(&menu, -1);
  assert(menu.options.music_volume == 35);
  assert(dc_live_play_render_menu_host(world, data_path, 0, 0, after,
                                       640, 448, 640, &menu) == 0);
  for (int y = 0; y < 448; ++y)
    for (int x = 0; x < 640; ++x) {
      if (x >= 436 && x < 499 && y >= 180 && y < 199)
        changed += before[y * 640 + x] != after[y * 640 + x];
      else
        assert(before[y * 640 + x] == after[y * 640 + x]);
    }
  assert(changed > 30);
  menu.selected = 11;
  assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_CONTINUE);
  assert(menu.dialog == DC_LIVE_DIALOG_MENU && menu.selected == 3);
  assert(menu.options.music_volume == options.music_volume);
  assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_CONTINUE);
  for (int row = 3; row <= 5; ++row) {
    menu.selected = row;
    for (int i = 0; i < 20; ++i)
      dc_live_menu_adjust(&menu, -1);
    assert((row == 3 ? menu.options.scroll_speed
             : row == 4 ? menu.options.music_volume
                        : menu.options.sound_volume) == 0);
    for (int i = 0; i < 20; ++i)
      dc_live_menu_adjust(&menu, 1);
  }
  assert(menu.options.scroll_speed == 99 && menu.options.music_volume == 49 &&
         menu.options.sound_volume == 49);
  menu.selected = 6;
  dc_live_menu_adjust(&menu, -1);
  assert(menu.options.stereo == !options.stereo);
  dc_live_menu_adjust(&menu, 1);
  assert(menu.options.stereo == options.stereo);
  assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_CONTINUE);
  assert(menu.options.stereo == !options.stereo &&
         menu.original_options.stereo == options.stereo);
  menu.selected = 10;
  assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_APPLY_OPTIONS);
  /* 1DA1350: "Save settings?" */
  assert(menu.dialog == DC_LIVE_DIALOG_SAVE_OPTIONS && menu.selected == 0);
  assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_SAVE_OPTIONS);
  assert(menu.dialog == DC_LIVE_DIALOG_MENU && menu.selected == 3);
  menu.dialog = DC_LIVE_DIALOG_SAVE_OPTIONS;
  menu.selected = 1;
  assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_CONTINUE);
  assert(menu.dialog == DC_LIVE_DIALOG_MENU && menu.selected == 3);
  assert(menu.options.music_volume == 49);
  assert(menu.original_options.stereo == !options.stereo);
  assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_CONTINUE);
  menu.selected = 4;
  dc_live_menu_adjust(&menu, -1);
  dc_live_menu_back(&menu);
  assert(menu.options.music_volume == 49);
  assert(menu.options.stereo == !options.stereo);
  dc_live_menu_open(&menu, world, &options);
  menu.selected = 3;
  assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_CONTINUE);
  /* Thumb drag (2146F0 part 3 / 214900): only pointer motion moves it. */
  assert(dc_live_menu_drag_slider(&menu, 200, 185, 1, 1, 0) == 0);
  assert(dc_live_menu_drag_slider(&menu, 485, 160, 1, 1, 0) == 1);
  assert(menu.options.scroll_speed == 100 && menu.slider_drag_row == 3 &&
         menu.slider_mode == 3);
  assert(dc_live_menu_drag_slider(&menu, 485, 160, 0, 1, 900) == 1);
  assert(menu.options.scroll_speed == 100);
  assert(dc_live_menu_drag_slider(&menu, 479, 190, 0, 1, 950) == 1);
  assert(menu.options.scroll_speed == 86 && menu.options.music_volume == 40);
  assert(dc_live_menu_drag_slider(&menu, INT32_MAX, 0, 0, 1, 960) == 1);
  assert(menu.options.scroll_speed == 99);
  assert(dc_live_menu_drag_slider(&menu, INT32_MIN, 0, 0, 1, 970) == 1);
  assert(menu.options.scroll_speed == 0);
  assert(memcmp(&menu.original_options, &options, sizeof options) == 0);
  assert(dc_live_menu_drag_slider(&menu, 200, 390, 0, 0, 980) == 1);
  assert(menu.dialog == DC_LIVE_DIALOG_OPTIONS && menu.slider_drag_row == -1);
  dc_live_menu_back(&menu);
  assert(memcmp(&menu.options, &options, sizeof options) == 0);
  assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_CONTINUE);
  /* Arrow (part 1): step on press, 250 ms delay, then every 100 ms. */
  assert(dc_live_menu_drag_slider(&menu, 425, 185, 1, 1, 1000) == 1);
  assert(menu.options.music_volume == 35 && menu.slider_repeat == 1);
  assert(dc_live_menu_drag_slider(&menu, 425, 185, 0, 1, 1249) == 1);
  assert(menu.options.music_volume == 35);
  assert(dc_live_menu_drag_slider(&menu, 425, 185, 0, 1, 1250) == 1);
  assert(menu.options.music_volume == 35 && menu.slider_repeat == 2);
  assert(dc_live_menu_drag_slider(&menu, 425, 185, 0, 1, 1250) == 1);
  assert(menu.options.music_volume == 30);
  assert(dc_live_menu_drag_slider(&menu, 425, 185, 0, 1, 1349) == 1);
  assert(menu.options.music_volume == 30);
  assert(dc_live_menu_drag_slider(&menu, 425, 185, 0, 1, 1350) == 1);
  assert(menu.options.music_volume == 25);
  /* Leaving stops; re-entering steps at once in the fast state. */
  assert(dc_live_menu_drag_slider(&menu, 200, 185, 0, 1, 1400) == 1);
  assert(dc_live_menu_drag_slider(&menu, 200, 185, 0, 1, 2000) == 1);
  assert(menu.options.music_volume == 25 && menu.slider_repeat == 0);
  assert(dc_live_menu_drag_slider(&menu, 425, 185, 0, 1, 2100) == 1);
  assert(menu.options.music_volume == 20 && menu.slider_repeat == 2);
  assert(dc_live_menu_drag_slider(&menu, 425, 185, 0, 1, 2199) == 1);
  assert(menu.options.music_volume == 20);
  assert(dc_live_menu_drag_slider(&menu, 425, 185, 0, 1, 2200) == 1);
  assert(menu.options.music_volume == 15);
  assert(dc_live_menu_drag_slider(&menu, 425, 185, 0, 0, 2210) == 1);
  assert(menu.slider_mode == 0 && menu.slider_repeat == 0);
  /* Page area (part 4): pages by 10 until the thumb reaches the pointer. */
  assert(dc_live_menu_drag_slider(&menu, 460, 212, 1, 1, 3000) == 1);
  assert(menu.slider_mode == 4 && menu.options.sound_volume == 30);
  assert(dc_live_menu_drag_slider(&menu, 460, 212, 0, 1, 3250) == 1);
  assert(dc_live_menu_drag_slider(&menu, 460, 212, 0, 1, 3250) == 1);
  assert(menu.options.sound_volume == 20);
  assert(dc_live_menu_drag_slider(&menu, 460, 212, 0, 1, 3350) == 1);
  assert(menu.options.sound_volume == 20 && menu.slider_repeat == 0);
  assert(dc_live_menu_drag_slider(&menu, 460, 212, 0, 1, 4000) == 1);
  assert(menu.options.sound_volume == 20);
  assert(dc_live_menu_drag_slider(&menu, 460, 212, 0, 0, 4010) == 1);
  dc_live_menu_back(&menu);
  assert(memcmp(&menu.options, &options, sizeof options) == 0 &&
         menu.slider_drag_row == -1);
  free(before);
  free(after);
}

static ps2_los_tables_t *load_los_tables(FILE *elf) {
  uint8_t header[52], program[32];
  uint8_t *region = malloc(PS2_LOS_REGION_SIZE);
  ps2_los_tables_t *tables;
  assert(region != NULL);
  assert(fseek(elf, 0, SEEK_SET) == 0 &&
         fread(header, 1, sizeof(header), elf) == sizeof(header));
  assert(fseek(elf, (long)read_u32_le(header + 28), SEEK_SET) == 0);
  assert(fread(program, 1, sizeof(program), elf) == sizeof(program) &&
         read_u32_le(program) == 1);
  assert(fseek(elf,
               (long)(read_u32_le(program + 4) + PS2_LOS_REGION_BASE -
                      read_u32_le(program + 8)),
               SEEK_SET) == 0);
  assert(fread(region, 1, PS2_LOS_REGION_SIZE, elf) == PS2_LOS_REGION_SIZE);
  tables = ps2_los_tables_load(region, PS2_LOS_REGION_SIZE);
  free(region);
  assert(tables != NULL);
  return tables;
}

/* Asserts that every opaque pixel of frame `frame` of the kind 2 interface
 * SLP `slp` (an atlas resource 194 cell) is drawn at (fx, fy). */
static void check_atlas_frame(const char *data_path, const uint16_t *fb,
                              int32_t slp, unsigned frame, int fx, int fy) {
  FILE *f = fopen(data_path, "rb");
  drs_archive_t ar;
  uint32_t off = 0, sz = 0;
  uint8_t *blob = NULL, pal[256][3], row[256];
  const ps2_resource_t *atlas = ps2_campaign_resource(194);
  unsigned matched = 0, opaque = 0;

  assert(f != NULL && atlas != NULL);
  assert(drs_open_archive(f, DRS_ARCHIVE_INTERFACE, &ar) == 0);
  assert(drs_load_palette(f, &ar, 50500, pal) == 0);
  assert(drs_find(&ar, "slp", slp, &off, &sz) == 0);
  assert(drs_read_blob(f, off, sz, &blob) == 0);
  assert(blob[6] == 2 && 8u + 16u * (frame + 1u) <= sz);
  const uint8_t *rec = blob + 8 + 16 * frame;
  uint32_t coord = read_u32_le(rec);
  unsigned w = (unsigned)(rec[8] | rec[9] << 8), h = (unsigned)(rec[10] | rec[11] << 8);
  assert(w <= sizeof row);
  for (unsigned y = 0; y < h; ++y) {
    long pos = (long)atlas->start_sector * 2048L +
               (long)((coord >> 16) + y) * 1024L + (long)(coord & 0xFFFFu);
    assert(fseek(f, pos, SEEK_SET) == 0 && fread(row, 1, w, f) == w);
    for (unsigned x = 0; x < w; ++x) {
      uint8_t v = row[x];
      if (v == 255 || (slp == 56260 && !DC_LABEL_PS2_L2 && y >= 11 && y < 29))
        continue; /* the letters of "L2" are covered */
      ++opaque;
      matched += fb[(fy + (int)y) * 640 + fx + (int)x] ==
                 (uint16_t)(((pal[v][0] & 0xF8u) << 8) |
                            ((pal[v][1] & 0xFCu) << 3) | (pal[v][2] >> 3));
    }
  }
  assert(opaque > 0u && matched == opaque);
  free(blob);
  drs_close_archive(&ar);
  fclose(f);
}

/* The Town Center's first TRAIN command must show the Villager cell of
 * ico_unit.shp (SLP 50730, kind 2) copied from the atlas resource 194. */
static void check_train_icon(ps2_live_world_t *w, const char *data_path,
                             const genie_unit_t *def) {
  FILE *f = fopen(data_path, "rb");
  drs_archive_t ar;
  uint32_t off = 0, sz = 0;
  uint8_t *blob = NULL, pal[256][3], row[36];
  const ps2_resource_t *atlas = ps2_campaign_resource(194);
  uint16_t *fb = calloc(640u * 448u, sizeof *fb);
  unsigned matched = 0, opaque = 0;

  assert(f != NULL && fb != NULL && atlas != NULL && def->icon == 15);
  assert(drs_open_archive(f, DRS_ARCHIVE_INTERFACE, &ar) == 0);
  assert(drs_load_palette(f, &ar, 50500, pal) == 0);
  assert(drs_find(&ar, "slp", 50730, &off, &sz) == 0);
  assert(drs_read_blob(f, off, sz, &blob) == 0);
  assert(blob[6] == 2 && 8u + 16u * 16u <= sz);
  uint32_t coord = read_u32_le(blob + 8 + 16 * def->icon);
  assert(dc_live_play_render_host(w, data_path, 0.0f, 0.0f, fb, 640, 448,
                                  640) == 0);
  for (int y = 2; y < 34; ++y) {
    long pos = (long)atlas->start_sector * 2048L +
               (long)((coord >> 16) + (uint32_t)y) * 1024L +
               (long)(coord & 0xFFFFu);
    assert(fseek(f, pos, SEEK_SET) == 0 && fread(row, 1, 36, f) == 36);
    for (int x = 2; x < 34; ++x) {
      uint8_t v = row[x];
      if (v == 255 || (v >= 16 && v < 24))
        continue;
      uint16_t want = (uint16_t)(((pal[v][0] & 0xF8u) << 8) |
                                 ((pal[v][1] & 0xFCu) << 3) | (pal[v][2] >> 3));
      ++opaque;
      /* 2432C0 command grid: (0x17 + col * 0x28, 0x137 + row * 0x28);
       * 2E7800 draws the picture at +2 inside the button. */
      if (fb[(0x137 + 2 + y) * 640 + 0x17 + 2 + x] == want)
        ++matched;
    }
  }
  assert(opaque > 300u && matched == opaque);
  /* Button background: 0xC63F frame 0x24 clipped to its first 0x26
   * pixels; no focus outline over it. */
  free(blob);
  blob = NULL;
  assert(drs_find(&ar, "slp", 0xC63F, &off, &sz) == 0);
  assert(drs_read_blob(f, off, sz, &blob) == 0);
  assert(blob[6] == 2 && 8u + 16u * 0x25u <= sz);
  coord = read_u32_le(blob + 8 + 16 * 0x24);
  matched = opaque = 0;
  for (int y = 0; y < 2; ++y) {
    long pos = (long)atlas->start_sector * 2048L +
               (long)((coord >> 16) + (uint32_t)y) * 1024L +
               (long)(coord & 0xFFFFu);
    assert(fseek(f, pos, SEEK_SET) == 0 && fread(row, 1, 36, f) == 36);
    for (int x = 0; x < 36; ++x) {
      uint8_t v = row[x];
      if (v == 255)
        continue;
      ++opaque;
      if (fb[(0x137 + y) * 640 + 0x17 + x] ==
          (uint16_t)(((pal[v][0] & 0xF8u) << 8) | ((pal[v][1] & 0xFCu) << 3) |
                     (pal[v][2] >> 3)))
        ++matched;
    }
  }
  assert(opaque > 40u && matched == opaque);
  free(blob);
  free(fb);
  drs_close_archive(&ar);
  fclose(f);
}

static ps2_object_t *find_mobile_player_unit(ps2_live_world_t *w, int player) {
  const ps2_object_list_t *lst = &w->players[player].objects;
  for (int i = 0; i < lst->count; ++i) {
    ps2_object_t *o = lst->items[i];
    if (o != NULL && o->state == 2 && o->master != NULL &&
        o->master->type >= GENIE_UNIT_BIRD &&
        o->master->type != GENIE_UNIT_BUILDING && o->master->speed > 0.0f &&
        o->hitpoints > 5.0f)
      return o;
  }
  return NULL;
}

static void check_minimap_pulses(ps2_live_world_t *w) {
  static const struct { uint32_t age; int radius, index; } phases[] = {
    {0,16,0x47}, {699,16,0x47}, {700,11,0x46}, {999,11,0x46},
    {1000,8,0x45}, {1299,8,0x45}, {1300,6,0x44}, {1599,6,0x44},
    {1600,4,0x43}, {1899,4,0x43}, {1900,2,0x42}, {2399,2,0x42},
    {2400,0,0}, {UINT32_MAX,0,0}
  };
  ps2_live_event_ring_t old_events = w->events;
  uint32_t old_clock = w->panel_time_ms;
  uint16_t palette[256];
  uint16_t *frame = calloc(640 * 448, sizeof *frame);
  ps2_object_t event = {0};
  assert(frame != NULL);
  for (int i = 0; i < 256; ++i)
    palette[i] = (uint16_t)(i + 1);
  memset(&w->events, 0, sizeof w->events);
  w->events.last = -1;
  event.id = 7;
  event.x = (float)w->map_copy.width / 2.0f;
  event.y = (float)w->map_copy.height / 2.0f;
  w->panel_time_ms = 1000;
  ps2_live_world_record_event(w, &event);
  for (size_t phase = 0; phase < sizeof phases / sizeof phases[0]; ++phase) {
    int radius = phases[phase].radius;
    w->panel_time_ms = 1000u + phases[phase].age;
    memset(frame, 0, 640 * 448 * sizeof *frame);
    assert(dc_live_play_draw_minimap_events(w, palette, frame, 640, 640, 448) == 0);
    for (int y = 0; y < 448; ++y)
      for (int x = 0; x < 640; ++x) {
        int distance = abs(x - 509) > abs(y - 367)
                           ? abs(x - 509) : abs(y - 367);
        uint16_t expected = radius &&
            (distance == radius || distance == radius - 1)
                ? palette[phases[phase].index] : 0;
        assert(frame[y * 640 + x] == expected);
      }
  }
  w->panel_time_ms = 4000;
  uint8_t old_write = w->events.write;
  ps2_live_world_record_event(w, &event);
  assert(w->events.write == old_write);
  memset(frame, 0, 640 * 448 * sizeof *frame);
  assert(dc_live_play_draw_minimap_events(w, palette, frame, 640, 640, 448) == 0);
  assert(frame[367 * 640 + 525] == palette[0x47]);
  w->events.timestamp[w->events.last] = UINT32_MAX - 299u;
  w->panel_time_ms = 100;
  memset(frame, 0, 640 * 448 * sizeof *frame);
  assert(dc_live_play_draw_minimap_events(w, palette, frame, 640, 640, 448) == 0);
  assert(frame[367 * 640 + 525] == palette[0x47]);
  event.x = event.y = 0.0f;
  ps2_live_world_record_event(w, &event);
  memset(frame, 0, 640 * 448 * sizeof *frame);
  assert(dc_live_play_draw_minimap_events(w, palette, frame, 640, 640, 448) == 0);
  for (int y = 0; y < 448; ++y)
    for (int x = 0; x < 640; ++x) {
      int outer = (x == 427 && y >= 351 && y <= 383) ||
                  ((y == 351 || y == 383) && x >= 412 && x <= 427);
      int inner = (x == 426 && y >= 352 && y <= 382) ||
                  ((y == 352 || y == 382) && x >= 413 && x <= 426);
      assert(frame[y * 640 + x] == ((outer || inner) ? palette[0x47] : 0));
    }
  w->events.x[w->events.last] = NAN;
  assert(dc_live_play_draw_minimap_events(w, palette, frame, 640, 640, 448) < 0);
  w->events = old_events;
  w->panel_time_ms = old_clock;
  free(frame);
  puts("minimap events: exact pulse phases, double-outline pixels, clipped "
       "edges, expiry, refresh and unsigned clock wrap OK");
}

/* 266D20 leaves what it creates on the ground, whatever height is asked for. */
static float ground_at(const ps2_live_world_t *w, float x, float y) {
  const ps2_scn_tile_t *tile =
      &w->map_copy.tiles[(int)y * w->map_copy.width + (int)x];
  return (float)tile->elevation +
         ps2_scn_tile_slope(tile->f04, x - floorf(x), y - floorf(y)).height;
}

static void check_signal_receiver(ps2_live_world_t *w) {
  uint8_t recipients[PS2_SCN_MAX_PLAYERS] = {0};
  ps2_live_event_ring_t old_events = w->events, received;
  ps2_object_t *signal, *context = find_mobile_player_unit(w, w->active_player);
  int other = w->active_player == 1 ? 2 : 1;
  int32_t first = w->registry.cursor;
  int32_t local_id = first + (other < w->active_player);
  int count = w->spawn_count;
  assert(context != NULL && other < (int)w->registry.player_count);
  recipients[0] = 255;
  recipients[w->active_player] = 1;
  recipients[other] = 255;
  assert(ps2_live_world_receive_signal(w, (uint8_t)other, recipients,
                                        10.5f, 11.5f, -1, 0) == 2);
  assert(w->spawn_count == count + 2);
  signal = ps2_func_332E60(&w->registry, local_id);
  assert(signal != NULL && signal->master->id == 0x112 &&
         signal->owner == &w->players[w->active_player] &&
         signal->x == 10.5f && signal->y == 11.5f && signal->z == ground_at(w, signal->x, signal->y));
  assert(signal->master->hitpoints == 0 && signal->hitpoints == 0.0f &&
         signal->pool_type == 0x0A && signal->state == 2 &&
         signal->carried_resource == 12 && signal->carried_amount == 10.0f);
  assert(w->events.last >= 0 &&
         w->events.object_id[w->events.last] == signal->id &&
         w->events.x[w->events.last] == 10.5f &&
         w->events.y[w->events.last] == 11.5f);
  signal = ps2_func_332E60(&w->registry, first + (other > w->active_player));
  assert(signal != NULL && signal->master->id == 0x112 &&
         signal->owner == &w->players[other]);
  received = w->events;
  recipients[other] = 0;
  assert(ps2_live_world_receive_signal(w, (uint8_t)other, recipients,
                                        12.5f, 13.5f, -1, 1) == 1);
  assert(memcmp(&received, &w->events, sizeof received) == 0);
  first = w->registry.cursor;
  assert(ps2_live_world_receive_signal(w, (uint8_t)other, recipients,
                                        1.5f, 2.5f, context->id, 0) == 1);
  signal = ps2_func_332E60(&w->registry, first);
  assert(signal != NULL && signal->x == context->x &&
         signal->y == context->y && signal->z == context->z);
  first = w->registry.cursor;
  assert(ps2_live_world_receive_signal(w, (uint8_t)other, recipients,
                                        14.5f, 15.5f, w->registry.capacity, 0) == 1);
  signal = ps2_func_332E60(&w->registry, first);
  assert(signal != NULL && signal->x == 14.5f && signal->y == 15.5f &&
         signal->z == ground_at(w, signal->x, signal->y));
  received = w->events;
  recipients[w->active_player] = 0;
  recipients[other] = 1;
  assert(ps2_live_world_receive_signal(w, (uint8_t)other, recipients,
                                        16.5f, 17.5f, -1, 0) == 1);
  assert(memcmp(&received, &w->events, sizeof received) == 0);
  recipients[other] = 0;
  first = w->registry.cursor;
  assert(ps2_live_world_receive_signal(w, (uint8_t)other, recipients,
                                        10.5f, 11.5f, -1, 0) == 0);
  assert(w->registry.cursor == first);
  assert(ps2_live_world_receive_signal(w, (uint8_t)other, recipients,
                                        NAN, 11.5f, -1, 0) < 0);
  assert(ps2_live_world_receive_signal(w, (uint8_t)other, NULL,
                                        10.5f, 11.5f, -1, 0) < 0);
  assert(w->registry.cursor == first);
  {
    ps2_live_signal_routes_t routes = {0};
    uint8_t command[32], expected[32] = {
        0x73, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF,
        0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0x28, 0x41,
        0, 0, 0x38, 0x41, 0, 4, 0, 0
    };
    routes.slot_players[0] = routes.slot_players[1] = other;
    routes.slot_players[2] = routes.slot_players[3] = w->active_player;
    routes.recipients[0] = routes.recipients[9] = 255;
    routes.muted[4] = 7;
    assert(ps2_live_signal_mark_local(&routes, w->active_player) == 1);
    assert(routes.recipients[0] == 255 && routes.recipients[1] == 0 &&
           routes.recipients[2] == 1 && routes.recipients[3] == 1 &&
           routes.recipients[9] == 255 && routes.muted[4] == 7);
    expected[8 + w->active_player] = 1;
    expected[0x1C] = (uint8_t)other;
    assert(ps2_live_signal_build_command(
        &routes, command, 10.5f, 11.5f, -1, (uint8_t)other, 4) == 1);
    assert(memcmp(command, expected, sizeof command) == 0);
    first = w->registry.cursor;
    received = w->events;
    {
      ps2_command_buffer_t *buffer = malloc(sizeof *buffer);
      ps2_command_arena_t *arena = malloc(sizeof *arena);
      const uint8_t *queued;
      int32_t size = 1;
      assert(buffer != NULL && arena != NULL);
      assert(ps2_func_197FF0(buffer, arena) == 1);
      ps2_command_comms_t comms = {
          .buffer = buffer, .current_turn = 100, .origin = 1,
          .delivery_delay = 2, .state = 4, .poll_timestamp = w->registry.timestamp
      };
      ps2_command_manager_t *manager = malloc(sizeof *manager);
      ps2_command_flush_guard_t guard = {0};
      command_test_clock_t clock = {.time = 1250};
      assert(manager != NULL);
      assert(ps2_command_manager_init(manager, &comms, &guard,
                                      command_test_clock, &clock) == 1);
      assert(ps2_func_19E680(manager, command_owned_copy(command, 32),
                            32, other) == 1);
      assert(w->registry.cursor == first &&
             buffer->records[0].context_owner == 0 &&
             buffer->history[other - 1][0] == 1);
      assert(ps2_func_18A780(&comms, &queued, &size) == 1 && size == 32);
      assert(memcmp(queued, command, 32) == 0);
      assert(ps2_live_world_receive_signal_command(w, &routes, queued) == 1);
      assert(ps2_func_198620(buffer, &queued, &size) == 0);
      ps2_command_manager_release(manager);
      free(manager);
      free(arena);
      free(buffer);
    }
    signal = ps2_func_332E60(&w->registry, first);
    assert(signal != NULL && signal->owner == &w->players[w->active_player] &&
           signal->x == 10.5f && signal->y == 11.5f);
    assert(memcmp(&received, &w->events, sizeof received) == 0);
    routes.recipients[1] = -3;
    assert(ps2_live_signal_mark_local(&routes, w->active_player) == 1 &&
           routes.recipients[1] == -3);
    assert(ps2_live_signal_build_command(
        &routes, command, 10.5f, 11.5f, context->id, (uint8_t)other, 4) == 1);
    assert(command[8 + other] == 1);
    first = w->registry.cursor;
    assert(ps2_live_world_receive_signal_command(w, &routes, command) == 2);
    signal = ps2_func_332E60(&w->registry, first);
    assert(signal != NULL && signal->x == context->x &&
           signal->y == context->y && signal->z == context->z);
    first = w->registry.cursor;
    command[0x1D] = 10;
    assert(ps2_live_world_receive_signal_command(w, &routes, command) == -1);
    assert(w->registry.cursor == first);
    routes.slot_players[8] = 9;
    assert(ps2_live_signal_build_command(
        &routes, command, 10.5f, 11.5f, -1, (uint8_t)other, 4) == -1);
    puts("signal command: exact32 native bytes, permuted/repeated slots, "
         "persistent recipients/mute and live packet receiver OK");
  }
  signal = ps2_func_332E60(&w->registry, local_id);
  assert(signal != NULL);
  assert(ps2_live_world_tick(w, 16) == 1);
  assert(signal->state == 3 && signal->carried_amount == 10.0f &&
         signal->graphic == signal->master->dying_graphic);
  for (int i = 0; i < 78; ++i) {
    assert(ps2_live_world_tick(w, 16) == 1);
    assert(signal->state == 3 && signal->carried_amount > 0.0f);
  }
  assert(fabsf(signal->carried_amount - 0.016f) < 0.0001f);
  assert(ps2_live_world_tick(w, 16) == 1);
  assert(signal->state == 3 && signal->carried_amount == 0.0f);
  assert(ps2_live_world_tick(w, 16) == 1 && signal->state == 7);
  assert(ps2_live_world_tick(w, 16) == 1 && signal->state == 8);
  assert(ps2_func_332E60(&w->registry, local_id) == signal);
  assert(ps2_live_world_tick(w, 16) == 1);
  assert(ps2_func_332E60(&w->registry, local_id) == NULL &&
         signal->pool_type == 0);
  for (int i = 0; i < w->players[w->active_player].objects.count; ++i)
    assert(w->players[w->active_player].objects.items[i] != signal);
  {
    int32_t free_id = 0;
    uint8_t local[PS2_SCN_MAX_PLAYERS] = {0};
    while (free_id < w->registry.capacity &&
           w->registry.objects[free_id] != NULL)
      ++free_id;
    assert(free_id < w->registry.capacity);
    w->registry.cursor = w->registry.capacity;
    local[w->active_player] = 1;
    assert(ps2_live_world_receive_signal(w, (uint8_t)other, local,
                                          10.5f, 11.5f, -1, 1) == 1);
    signal = ps2_func_332E60(&w->registry, free_id);
    assert(signal != NULL && signal->master->id == 0x112 &&
           signal->hitpoints == 0.0f && w->registry.cursor == free_id + 1);
    {
      uint8_t pool_types[PS2_POOL_TYPE10_COUNT];
      int32_t id = w->registry.cursor, cursor, objects;
      int32_t remaining_before = w->object_pool.remaining;
      int32_t next, recycled, remaining;
      ps2_object_t *fallback;
      int result;
      /* Retired objects leave registry holes; the next id is the next free one. */
      while (id < w->registry.capacity && w->registry.objects[id] != NULL)
        ++id;
      for (size_t i = 0; i < PS2_POOL_TYPE10_COUNT; ++i) {
        pool_types[i] = ps2_object_pool_type10_slot(&w->object_pool, i)->pool_type;
        ps2_object_pool_type10_slot(&w->object_pool, i)->pool_type = 0x0A;
      }
      assert(ps2_live_world_receive_signal(w, (uint8_t)other, local,
                                            10.5f, 11.5f, -1, 1) == 1);
      fallback = ps2_func_332E60(&w->registry, id);
      assert(fallback != NULL && fallback->master->id == 0x112 &&
             w->object_pool.remaining == remaining_before - 1);
      cursor = w->registry.cursor;
      objects = w->registry.count;
      next = w->object_pool.next;
      recycled = w->object_pool.recycled;
      remaining = w->object_pool.remaining;
      w->object_pool.next = PS2_POOL_NORMAL_COUNT;
      w->object_pool.recycled = 0;
      w->object_pool.remaining = 0;
      result = ps2_live_world_receive_signal(w, (uint8_t)other, local,
                                              10.5f, 11.5f, -1, 1);
      w->object_pool.next = next;
      w->object_pool.recycled = recycled;
      w->object_pool.remaining = remaining;
      for (size_t i = 0; i < PS2_POOL_TYPE10_COUNT; ++i)
        ps2_object_pool_type10_slot(&w->object_pool, i)->pool_type = pool_types[i];
      assert(result == -1 && w->registry.cursor == cursor &&
             w->registry.count == objects);
      fallback->state = 8;
      assert(w->update_view.retire_object(fallback) == 1);
      assert(ps2_func_332E60(&w->registry, id) == NULL &&
             fallback->pool_type == 0 &&
             w->object_pool.remaining == remaining_before &&
             w->object_pool.recycled == recycled + 1);
    }
  }
  w->events = old_events;
  puts("signal receiver: native master-274 objects, recipient flags, Gaia "
       "exclusion, context/stale-context positions, mute, local events and "
       "original resource-driven expiry, pool retirement and free-ID wrap "
       "on real world ticks OK");
}

static ps2_object_t *find_other_target(ps2_live_world_t *w,
                                       ps2_object_t *attacker) {
  for (size_t p = 0; p < w->registry.player_count; ++p) {
    const ps2_object_list_t *lst;
    if ((int)p == attacker->owner->number)
      continue;
    lst = &w->players[p].objects;
    for (int i = 0; i < lst->count; ++i) {
      ps2_object_t *o = lst->items[i];
      if (o != NULL && o != attacker && o->state == 2 && o->master != NULL &&
          o->master->type >= GENIE_UNIT_BIRD && o->master->unit_class != 0x2A &&
          o->master->unit_class != 0x3A && o->master->hitpoints > 10 &&
          o->hitpoints > 10.0f)
        return o;
    }
  }
  return NULL;
}

/* 2E2050 attack alerts, their 2DD3F0 second, 3074B0/307A00 event ring and
 * the 252D40 attack picture request. */
/* 2F5E10 draws 0xDBA6 cells at (0x1B3 + 0x1E i, 0x0C) with the tint
 * player's colour. */
static void check_alert_window(const ps2_live_world_t *w, const char *data_path,
                               float cam_x, float cam_y) {
  static const ps2_live_alert_icon_t blue = {-1, 0, 1}, red = {-1, 0, 2};
  const ps2_live_alert_icon_t two[2] = {blue, {-1, 5, -1}};
  uint16_t *base = calloc(640u * 448u, sizeof(uint16_t));
  uint16_t *a = calloc(640u * 448u, sizeof(uint16_t));
  uint16_t *b = calloc(640u * 448u, sizeof(uint16_t));
  unsigned changed = 0, tint = 0, second = 0, name = 0;
  assert(base != NULL && a != NULL && b != NULL);
  assert(dc_live_play_render_alerts_host(w, data_path, cam_x, cam_y, base, 640,
                                         448, 640, NULL, 0) == 0);
  assert(dc_live_play_render_alerts_host(w, data_path, cam_x, cam_y, a, 640, 448,
                                         640, &blue, 1) == 0);
  assert(dc_live_play_render_alerts_host(w, data_path, cam_x, cam_y, b, 640, 448,
                                         640, &red, 1) == 0);
  for (int y = 0; y < 448; ++y)
    for (int x = 0; x < 640; ++x) {
      size_t i = (size_t)y * 640u + (size_t)x;
      int inside = x >= 0x1B3 && x < 0x1B3 + 0x1D && y >= 0x0C && y < 0x0C + 0x1D;
      if (!inside) {
        /* 252D40 hides the name of the age while there are alerts. */
        int age = x >= 0x1B0 && x < 0x24A && y >= 0x12 && y < 0x26;
        assert(a[i] == b[i] && (age || a[i] == base[i]));
        name += a[i] != base[i];
        continue;
      }
      changed += a[i] != base[i];
      tint += a[i] != b[i];
    }
  assert(changed > 100u && tint > 10u && name > 100u);
  assert(dc_live_play_render_alerts_host(w, data_path, cam_x, cam_y, a, 640, 448,
                                         640, two, 2) == 0);
  for (int y = 0x0C; y < 0x0C + 0x1D; ++y)
    for (int x = 0x1B3 + 0x1E; x < 0x1B3 + 0x1E + 0x1D; ++x)
      second += a[(size_t)y * 640u + (size_t)x] != base[(size_t)y * 640u + (size_t)x];
  assert(second > 100u);
  free(base);
  free(a);
  free(b);
}

static ps2_object_t *find_alert_attacker(ps2_live_world_t *w,
                                         const ps2_object_t *victim) {
  for (size_t p = 0; p < w->registry.player_count; ++p) {
    const ps2_object_list_t *lst = &w->players[p].objects;
    if ((int)p == victim->owner->number)
      continue;
    for (int i = 0; i < lst->count; ++i) {
      ps2_object_t *o = lst->items[i];
      if (o != NULL && o->master != NULL && o->state == 2 &&
          o->master->type >= GENIE_UNIT_BIRD &&
          o->master->type < GENIE_UNIT_BUILDING &&
          o->master->unit_class != 0x12 && o->master->id != 0x30)
        return o;
    }
  }
  return NULL;
}

static void check_attack_alerts(ps2_live_world_t *w, ps2_object_t *victim) {
  ps2_object_t *attacker = find_alert_attacker(w, victim);
  ps2_behavior_state_t state;
  ps2_behavior_slot_t slot;
  ps2_behavior_slot_t *saved;
  ps2_live_alert_icon_t icon;
  uint32_t accum = w->status_accum_ms;
  uint8_t kind;
  float ex, ey;

  assert(attacker != NULL && victim->owner->number == w->active_player);
  assert(attacker->master->unit_class != 0x12 && attacker->master->id != 0x30);
  memset(&state, 0, sizeof state);
  memset(&slot, 0, sizeof slot);
  slot.state = &state;
  saved = attacker->fC8;
  attacker->fC8 = &slot;
  kind = attacker->master->unit_class == 0x0A ? 8
         : (victim->master->unit_class == 0x15 || victim->master->unit_class == 4 ||
            victim->master->unit_class == 0x34 || victim->master->unit_class == 0x1B ||
            victim->master->unit_class == 3) ? 1 : 2;

  /* Earlier Wallace simulation may already have raised real alerts. */
  w->attack_alert_count = 0;
  while (ps2_live_world_pop_alert_icon(w, &icon))
    ;
  memset(&w->events, 0, sizeof w->events);
  w->events.last = -1;
  /* The attacker's current target must be the victim. */
  state.f44[3] = victim->id + 1;
  assert(ps2_live_world_player_notify(w, victim->owner, victim->id, 0x212,
                                      attacker->id) == 1);
  assert(w->attack_alert_count == 0);
  state.f44[3] = victim->id;
  assert(ps2_live_world_player_notify(w, victim->owner, victim->id, 0x209,
                                      attacker->id) == 1);
  assert(ps2_live_world_player_notify(w, attacker->owner, victim->id, 0x212,
                                      attacker->id) == 1);
  assert(w->attack_alert_count == 0);
  assert(victim->owner->vtable->notify_event(victim->owner, victim->id,
                                             victim->id, 0x212, attacker->id,
                                             0, 0) == 1);
  assert(w->attack_alert_count == 1 && w->attack_alerts[0].flags == kind + 4 &&
         w->attack_alerts[0].ttl == 15 &&
         w->attack_alerts[0].player == attacker->owner->number);
  w->attack_alerts[0].ttl = 3;
  assert(ps2_live_world_player_notify(w, victim->owner, victim->id, 0x201,
                                      attacker->id) == 1);
  assert(w->attack_alert_count == 1 && w->attack_alerts[0].ttl == 15);
  attacker->fC8 = saved;

  w->status_accum_ms = 0;
  ps2_live_world_update_status(w, 1000);
  assert(w->attack_alert_count == 1 && w->attack_alerts[0].flags == kind &&
         w->attack_alerts[0].ttl == 14);
  assert(ps2_live_world_pop_alert_icon(w, &icon) == 1 && icon.picture == -1);
  assert(kind == 8 ? icon.frame == 5 && icon.player == -1
                   : icon.frame == 0 && icon.player == attacker->owner->number);
  assert(ps2_live_world_pop_alert_icon(w, &icon) == 0);
  assert(w->events.last == 0 && w->events.object_id[0] == victim->id);
  assert(ps2_live_world_next_event(w, &ex, &ey) == 1 && ex == victim->x &&
         ey == victim->y);
  /* Unwrapped ring: stepping below slot 0 returns to the latest event. */
  assert(w->events.cursor == 0 && ps2_live_world_next_event(w, &ex, &ey) == 1);
  /* 3074B0 refreshes the latest entry of the same object. */
  ps2_live_world_record_event(w, victim);
  assert(w->events.write == 1);
  for (int i = 0; i < 15; ++i)
    ps2_live_world_update_status(w, 1000);
  assert(w->attack_alert_count == 0);
  assert(ps2_live_world_pop_alert_icon(w, &icon) == 0);
  w->status_accum_ms = accum;
  memset(&w->events, 0, sizeof w->events);
  w->events.last = -1;
}

static void verify_delivery(ps2_live_world_t *w, ps2_object_t *worker,
                             ps2_object_t *source, int resource) {
  float *balance = &worker->owner->resources[resource];
  float before = *balance, supply = source->carried_amount, load = 0.0f;
  const int hunting = source->master->id == 65;
  int32_t first_spawn = w->registry.cursor, missile_id = -1;
  float launch_x = 0.0f, launch_y = 0.0f;
  int flew = 0;
  if (hunting)
    assert(source->hitpoints > 0.0f);
  for (int t = 0; t < 2400 && *balance == before; ++t) {
    load = worker->carried_amount;
    assert(ps2_live_world_tick(w, 50) >= 0);
    if (hunting && !flew) {
      for (int32_t i = first_spawn; i < w->registry.cursor; ++i) {
        const ps2_object_t *p = ps2_func_332E60(&w->registry, i);
        if (p == NULL || p->owner != worker->owner || p->state != 2 ||
            p->master->type != GENIE_UNIT_PROJECTILE)
          continue;
        const ps2_action_state_t *a = ps2_func_139860(p->fCC);
        if (a == NULL || a->target_id != source->id || a->secondary_id != worker->id)
          continue;
        if (missile_id == i) {
          if (hypotf(p->x - launch_x, p->y - launch_y) > 0.05f)
            flew = 1;
        } else {
          missile_id = i;
          launch_x = p->x;
          launch_y = p->y;
        }
        break;
      }
    }
  }
  if (*balance == before)
    fprintf(stderr, "gather: worker=%d at %.1f,%.1f load=%.2f source=%d at "
                    "%.1f,%.1f supply=%.2f (started %.2f)\n",
            worker->master->id, worker->x, worker->y, worker->carried_amount,
            source->master->id, source->x, source->y, source->carried_amount,
            supply);
  assert(load > 0.0f && worker->carried_amount == 0.0f);
  assert(fabsf(*balance - before - load) < 0.001f);
  if (hunting) {
    assert(flew && source->hitpoints <= 0.0f);
    assert(ps2_func_332E60(&w->registry, missile_id) == NULL);
  }
}

/* When a tree runs out the villager picks the next indexed tree by itself
 * (k6E -> head vt+168 -> state vt+4C) and keeps delivering. */
static void check_depleted_tree(ps2_live_world_t *w, ps2_object_t *vil) {
  ps2_object_t *tree = NULL;
  for (int r = 2; r <= 8 && tree == NULL; ++r)
    for (int dy = -r; dy <= r && tree == NULL; ++dy)
      for (int dx = -r; dx <= r && tree == NULL; ++dx) {
        float x = vil->x + dx, y = vil->y + dy;
        if ((dx > -r && dx < r && dy > -r && dy < r) ||
            empty_site(w, 70, x, y) != 1)
          continue;
        tree = ps2_live_world_spawn_unit(w, 0, 349, x, y, 0.0f, 2);
      }
  assert(tree != NULL);
  int32_t tree_id = tree->id;
  float *wood = &vil->owner->resources[1];
  assert(ps2_live_world_order(w, tree, tree->x, tree->y) == 1);
  /* Leave less than one load so the tree runs out mid-trip. */
  for (int t = 0; t < 2400 && tree->carried_amount >= 100.0f; ++t)
    assert(ps2_live_world_tick(w, 50) >= 0);
  if (tree->carried_amount > 4.0f)
    tree->carried_amount = 4.0f;
  float before = *wood;
  int deliveries = 0;
  for (int t = 0; t < 6000 && deliveries < 2; ++t) {
    float last = *wood;
    assert(ps2_live_world_tick(w, 50) >= 0);
    deliveries += *wood > last;
  }
  const ps2_action_state_t *a = vil->fCC != NULL ? ps2_func_139860(vil->fCC) : NULL;
  if (deliveries < 2)
    fprintf(stderr, "depleted tree: deliveries=%d villager=%.1f,%.1f load=%.2f\n",
            deliveries, vil->x, vil->y, vil->carried_amount);
  assert(deliveries == 2 && *wood > before);
  assert(a != NULL && a->target != NULL && a->target->id != tree_id &&
         a->target->master->f91 == 0);
}

/* A villager diagonal to its tree, with a tree and a villager on the two
 * shared sides, must still reach it. The collision search needs the 1ED9B0
 * terrain classes, otherwise every tile of the route becomes a temporary
 * obstruction and the villager waits forever. */
static void check_diagonal_tree(ps2_live_world_t *w, ps2_object_t *vil) {
  /* Tree at (1,-1) from the worker; trees close every other side. */
  static const int8_t blockers[][2] = {
    {0, -1}, {0, -2}, {1, -2}, {2, -2}, {2, -1}, {2, 0}
  };
  ps2_object_t *worker = NULL, *tree = NULL;
  for (int r = 3; r <= 12 && worker == NULL; ++r)
    for (int dy = -r; dy <= r && worker == NULL; ++dy)
      for (int dx = -r; dx <= r && worker == NULL; ++dx) {
        float x = floorf(vil->x) + dx + 0.5f;
        float y = floorf(vil->y) + dy + 0.5f;
        int clear = !(dx > -r && dx < r && dy > -r && dy < r) &&
                    empty_site(w, 70, x, y) == 1 &&
                    empty_site(w, 70, x + 1.0f, y - 1.0f) == 1 &&
                    empty_site(w, 70, x + 1.0f, y) == 1;
        for (size_t i = 0; clear && i < sizeof(blockers) / sizeof(*blockers); ++i)
          clear = empty_site(w, 70, x + blockers[i][0],
                                            y + blockers[i][1]) == 1;
        if (!clear)
          continue;
        tree = ps2_live_world_spawn_unit(w, 0, 349, x + 1.0f, y - 1.0f, 0.0f, 2);
        assert(tree != NULL);
        for (size_t i = 0; i < sizeof(blockers) / sizeof(*blockers); ++i)
          assert(ps2_live_world_spawn_unit(w, 0, 349, x + blockers[i][0],
                                           y + blockers[i][1], 0.0f, 2) != NULL);
        assert(ps2_live_world_spawn_unit(w, 1, 83, x + 1.0f, y, 0.0f, 2) != NULL);
        worker = ps2_live_world_spawn_unit(w, 1, 83, x, y, 0.0f, 2);
      }
  assert(worker != NULL);
  assert(ps2_live_world_select(w, worker, 0) == 1);
  assert(ps2_live_world_order(w, tree, tree->x, tree->y) == 1);
  float load = 0.0f, supply = tree->carried_amount;
  int delivered = 0;
  for (int t = 0; t < 2400 && !delivered; ++t) {
    float before = worker->carried_amount;
    assert(ps2_live_world_tick(w, 50) >= 0);
    if (before > 0.0f && worker->carried_amount == 0.0f) {
      load = before;
      delivered = 1;
    }
  }
  if (!delivered || load <= 0.0f || tree->carried_amount >= supply)
    fprintf(stderr, "diagonal tree: worker at %.2f,%.2f carried=%.2f delivered=%d last_load=%.2f tree at %.1f,%.1f supply=%.2f->%.2f\n",
            worker->x, worker->y, worker->carried_amount, delivered, load,
            tree->x, tree->y, supply, tree->carried_amount);
  assert(delivered && load > 0.0f && tree->carried_amount < supply);
  assert(ps2_live_world_select(w, vil, 0) == 1);
}

/* Villagers use terrain-effect bank 7: shallows/beach (terrains 4/26) emit
 * the 3584 splash and 3585 wake through the 260950 effect manager. */
static void check_shallows_wake(ps2_live_world_t *w, ps2_object_t *vil) {
  const ps2_scn_map_t *map = &w->map_copy;
  ps2_object_t *walker = NULL;
  float goal_x = 0.0f, goal_y = 0.0f;
  for (int32_t y = 1; y < map->height - 1 && walker == NULL; ++y)
    for (int32_t x = 1; x + 5 < map->width && walker == NULL; ++x) {
      int run = 1;
      for (int32_t i = 0; i < 5 && run; ++i) {
        uint8_t terrain = map->tiles[(size_t)y * (size_t)map->width + (size_t)(x + i)].terrain;
        run = terrain == 4 || terrain == 26;
      }
      if (!run)
        continue;
      walker = ps2_live_world_spawn_unit(w, 1, 83, x + 0.5f, y + 0.5f, 0.0f, 2);
      goal_x = x + 4.5f;
      goal_y = y + 0.5f;
    }
  assert(walker != NULL);
  assert(ps2_live_world_select(w, walker, 0) == 1);
  assert(ps2_live_world_order(w, NULL, goal_x, goal_y) == 1);
  int emitted = 0;
  for (int t = 0; t < 400 && !emitted; ++t) {
    assert(ps2_live_world_tick(w, 50) >= 0);
    emitted = w->effect_manager.active != NULL;
  }
  assert(emitted);
  assert(ps2_live_world_select(w, vil, 0) == 1);
}

static void check_visibility_retention(ps2_live_world_t *world) {
  ps2_visibility_t *visibility = world->visibility[world->active_player];
  int index, x, y;
  for (index = 0; index < visibility->width * visibility->height; ++index)
    if (visibility->counts[index] == 0xFF)
      break;
  assert(index < visibility->width * visibility->height);
  x = index % visibility->width;
  y = index / visibility->width;
  assert(ps2_func_1378C0(visibility, x, y) == 0);
  assert(ps2_func_1384C0(visibility, x, y, x, y, 0) == 1);
  assert(ps2_func_1378C0(visibility, x, y) == 0x80);
  assert(ps2_func_138040(visibility, x, y, x, y, 0) == 0);
  assert(ps2_func_1378C0(visibility, x, y) == 0x0F);
  assert(ps2_func_138320(visibility, x, y, x, y, 0) == 1);
  assert(ps2_func_1378C0(visibility, x, y) == 0x80);
}

/* 331110 and the minimap 1A3640 empty both batches of explored tiles; one
 * that nobody empties grows by the whole map in a long game. */
static void check_exploration_batches(ps2_live_world_t *world) {
  ps2_object_player_t *player = &world->players[world->active_player];
  for (int i = 0; i < 1000; ++i) {
    assert(ps2_func_2082B0(&player->explored_tiles, 0, 0) == 1);
    assert(ps2_func_2082B0(&player->allied_explored_tiles, 0, 0) == 1);
  }
  assert(ps2_live_world_tick(world, 50) >= 0);
  assert(player->explored_tiles.count < 1000);
  assert(player->allied_explored_tiles.count < 1000);
}

static int effect_render_clock(void *context, int32_t *timestamp) {
  *timestamp = *(const int32_t *)context;
  return 0;
}

static void check_effect_render(ps2_live_world_t *world, const char *data_path) {
  ps2_live_world_t *view = malloc(sizeof *view);
  ps2_scn_tile_t *tiles = calloc(64u * 64u, sizeof *tiles);
  ps2_effect_t **heads = calloc(64u * 64u, sizeof *heads);
  uint16_t *base = calloc(640u * 448u, sizeof *base);
  uint16_t *visible = calloc(640u * 448u, sizeof *visible);
  uint16_t *check = calloc(640u * 448u, sizeof *check);
  assert(view != NULL && tiles != NULL && heads != NULL &&
         base != NULL && visible != NULL && check != NULL);
  *view = *world;
  view->registry.count = view->registry.capacity = 0;
  view->selected_count = 0;
  view->instruction_text[0] = '\0';
  view->visibility[view->active_player] = NULL;
  view->map_copy = (ps2_scn_map_t){64, 64, tiles};
  for (unsigned i = 0; i < 64u * 64u; ++i)
    tiles[i].terrain = 4;
  ps2_scn_map_rebuild_geometry(&view->map_copy);
  view->effect_tile_heads = heads;
  view->effect_world_view = (ps2_effect_world_view_t){
      .map = &view->map_copy, .tile_heads = heads, .tile_count = 64u * 64u,
      .scale_x = PS2_SCN_SCALE_X, .scale_y = PS2_SCN_SCALE_Y
  };
  assert(ps2_func_260950(&view->effect_manager, &view->effect_world_view) == 1);
  assert(dc_live_play_render_host(view, data_path, 32, 32, base, 640, 448, 640) == 0);
  for (int id = 3584; id <= 3585; ++id) {
    const ps2_graphic_t *graphic = ps2_graphic_table_find(view->session->graphics, id);
    assert(graphic != NULL && graphic->frames > 0);
    ps2_effect_t *effect = ps2_func_260AB0(
        &view->effect_manager, graphic, 0, 0, 1, 32.25f, 32.75f, 0,
        &view->effect_emission_view);
    assert(effect != NULL && effect->frame_interval > 0);
    effect->timestamp = 0;
    int32_t frame_time = effect->frame_interval * (graphic->frames / 2);
    view->effect_world_view.timestamp = frame_time;
    assert(effect->screen_x == 30 && effect->screen_y == 22);
    assert(dc_live_play_render_host(view, data_path, 32, 32, visible, 640, 448, 640) == 0);
    unsigned changed = 0;
    for (int y = 0; y < 448; ++y)
      for (int x = 0; x < 640; ++x)
        if (base[y * 640 + x] != visible[y * 640 + x]) {
          assert(y >= 41 && y < 0x12F);
          ++changed;
        }
    if (changed == 0)
      fprintf(stderr, "effect %d did not change the framebuffer\n", id);
    assert(changed > 0);
    assert(ps2_func_261000(effect, 0) == 1);
    assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
    assert(memcmp(base, check, 640u * 448u * sizeof *base) == 0);
    assert(ps2_func_261000(effect, 1) == 1);
    view->effect_world_view.timestamp = effect->frame_interval * graphic->frames;
    assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
    assert(memcmp(base, check, 640u * 448u * sizeof *base) == 0);
    effect->flags |= 1;
    view->effect_world_view.timestamp += frame_time;
    assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
    assert(memcmp(visible, check, 640u * 448u * sizeof *base) == 0);
    effect->flags |= 0x20;
    view->effect_emission_view.clock = NULL;
    assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == -1);
    view->effect_emission_view.clock = effect_render_clock;
    view->effect_emission_view.clock_context = &frame_time;
    assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
    assert(memcmp(visible, check, 640u * 448u * sizeof *base) == 0);
    assert(ps2_func_260ED0(&view->effect_manager, effect) == 1);
    printf("terrain effect %d: %u changed pixels, hide/end/loop and clip OK\n",
           id, changed);
  }
  {
    int32_t marker_time = 10000;
    view->effect_emission_view.clock = effect_render_clock;
    view->effect_emission_view.clock_context = &marker_time;
    view->effect_emission_view.game_world_random = 0;
    view->effect_world_view.timestamp = 0;
    assert(ps2_live_world_emit_command_marker(
        view, 0xB91, 0, -1, 32.25f, 32.75f, 1) == 1);
    ps2_effect_t *marker = view->command_markers[0];
    assert(marker != NULL && marker->graphic ==
           ps2_graphic_table_find(view->session->graphics, 0xB91));
    assert(marker->flags == 0x26 && marker->direction == 0 &&
           marker->bucket == -1 && marker->timestamp > 0);
    marker_time = marker->timestamp + marker->frame_interval;
    assert(dc_live_play_render_host(view, data_path, 32, 32, visible, 640, 448, 640) == 0);
    assert(memcmp(base, visible, 640u * 448u * sizeof *base) != 0);
    marker_time = marker->timestamp + marker->frame_interval * marker->graphic->frames;
    assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
    assert(memcmp(base, check, 640u * 448u * sizeof *base) == 0);
    for (int i = 1; i < 11; ++i)
      assert(ps2_live_world_emit_command_marker(
          view, 0xB91, 0, -1, 32.25f, 32.75f, 0) == 1);
    assert(view->command_marker_write == 1 && view->command_markers[0] == marker);
    unsigned active = 0;
    for (ps2_effect_t *p = view->effect_manager.active; p != NULL; p = p->next)
      ++active;
    assert(active == 10);
    assert(ps2_live_world_clear_command_markers(view) == 1);
    assert(view->command_marker_write == 0 && view->effect_manager.active == NULL);
    assert(ps2_live_world_emit_command_marker(
        view, 0xB91, 0, -1, 32.25f, 32.75f, 0) == 1);
    marker = view->command_markers[0];
    assert(ps2_func_260ED0(&view->effect_manager, marker) == 1);
    const ps2_graphic_t *loop_graphic =
        ps2_graphic_table_find(view->session->graphics, 0xB92);
    assert(loop_graphic != NULL);
    ps2_effect_t *recycled = ps2_func_260AB0(
        &view->effect_manager, loop_graphic, 0, 0x23, -1,
        32.25f, 32.75f, 0, &view->effect_emission_view);
    assert(recycled == marker);
    assert(ps2_live_world_clear_command_markers(view) == 1);
    assert(recycled->flags == 0x27 && view->effect_manager.active == recycled &&
           view->command_markers[0] == recycled);
    ps2_graphic_t same_id = *loop_graphic;
    same_id.id = 0xB91;
    recycled->graphic = &same_id;
    assert(ps2_live_world_clear_command_markers(view) == 1);
    assert(recycled->flags == 0 && view->command_markers[0] == NULL &&
           view->effect_manager.active == NULL);
    assert(ps2_live_world_emit_command_marker(
        view, 0xB92, 0x10010, -1, -1.0f, 70.0f, 1) == 1);
    marker = view->command_markers[0];
    assert(marker->graphic == loop_graphic && marker->flags == 0x37 &&
           marker->x == 0.0f && marker->y == 63.0f);
    assert(ps2_live_world_clear_command_markers(view) == 1);
    assert(ps2_live_world_emit_command_marker(
        view, -1, 0, -1, 32, 32, 0) == -1);
    assert(view->effect_manager.active == NULL);
    puts("command markers: original B91 raster/real-clock expiry, ten-slot wrap, "
         "recycled graphic identity, B92 loop flags and native coordinate clamp OK");
  }
  ps2_effect_chunk_t *chunk = view->effect_manager.chunks;
  while (chunk != NULL) {
    ps2_effect_chunk_t *next = chunk->next;
    free(chunk);
    chunk = next;
  }
  free(base);
  free(visible);
  free(check);
  free(heads);
  free(tiles);
  free(view);
}

static void check_object_draw_routing(void) {
  const ps2_object_color_t color = {.id = 2}, ghost_color = {.id = 4};
  ps2_object_player_t owner = {.number = 2, .color = &color};
  ps2_object_player_t current = {.fog_visible_mask = 2, .fog_explored_mask = 4};
  ps2_object_master_t master = {0};
  ps2_object_t object = {.master = &master, .owner = &owner, .ghost_color = &ghost_color};
  const struct {
    uint8_t vis, type, f57, unit_class, fC6, fF4, flags, relation;
    uint8_t sprite, selection, color, clear_mask;
  } cases[] = {
      {15, 10, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0},
      {15, 25, 3, 0, 0, 0, 0, 1, 0, 0, 0, 0},
      {128, 80, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0},
      {128, 50, 0, 0, 0, 0, 1, 1, 0, 1, 0, 0},
      {128, 10, 1, 0, 0, 0, 0, 1, 1, 1, 1, 0},
      {128, 50, 2, 0, 0, 0, 0, 1, 1, 1, 1, 0},
      {128, 25, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0},
      {128, 25, 3, 0, 0, 0, 0, 3, 1, 1, 2, 0},
      {0, 50, 1, 0, 1, 2, 0, 1, 1, 1, 1, 1},
      {0, 50, 1, 0, 1, 4, 0, 1, 1, 1, 1, 0},
      {0, 10, 1, 0, 1, 2, 0, 1, 0, 0, 0, 0},
      {0, 10, 1, 0, 1, 4, 0, 1, 0, 0, 0, 0},
      {0, 50, 1, 0, 0, 2, 0, 1, 0, 0, 0, 0},
      {0, 50, 3, 0, 1, 6, 0, 1, 0, 0, 0, 0},
      {128, 50, 3, 0, 1, 2, 0, 1, 1, 1, 2, 0},
      {0, 50, 0, 34, 0, 0, 0, 1, 1, 1, 1, 1},
      {0, 25, 3, 34, 0, 0, 0, 1, 0, 0, 0, 0},
      {128, 25, 3, 34, 0, 0, 0, 1, 1, 1, 2, 0},
      {1, 50, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0},
      {128, 50, 0, 0, 1, 2, 0, 1, 1, 1, 1, 1}
  };
  for (size_t i = 0; i < sizeof cases / sizeof *cases; ++i) {
    master.type = cases[i].type;
    master.f57 = cases[i].f57;
    master.unit_class = cases[i].unit_class;
    object.fC6 = cases[i].fC6;
    object.fF4 = cases[i].fF4;
    object.f36 = cases[i].flags;
    current.relations[2] = cases[i].relation;
    ps2_object_draw_plan_t plan;
    assert(ps2_object_draw_plan(&object, &current, cases[i].vis, &plan) == 1);
    assert(plan.sprite == cases[i].sprite && plan.selection == cases[i].selection);
    assert(plan.clear_queue_mask == cases[i].clear_mask);
    assert(plan.color == (cases[i].color == 1 ? &color :
                           cases[i].color == 2 ? &ghost_color : NULL));
  }
  master.f57 = 3;
  master.unit_class = 0;
  object.fC6 = 0;
  owner.number = PS2_PLAYER_RELATION_COUNT;
  ps2_object_draw_plan_t untouched = {.visibility = 0x5A};
  assert(ps2_object_draw_plan(&object, &current, 0x80, &untouched) == -1);
  assert(untouched.visibility == 0x5A && untouched.color == NULL && !untouched.sprite);
}

static void check_building_vision(ps2_object_t *building) {
  ps2_visibility_t *vis = building->owner->visibility;
  uint8_t *counts = malloc((size_t)vis->area);
  assert(counts != NULL);
  memcpy(counts, vis->counts, (size_t)vis->area);
  int x = (int)floorf(building->x + building->master->size_x - 0.01f) + 1;
  int y = (int)building->y;
  assert(x < vis->width && x - building->x < building->master->los);
  size_t tile = (size_t)y * vis->width + (size_t)x;
  size_t center = (size_t)y * vis->width + (size_t)(int)building->x;
  assert(counts[center] > 0 && counts[center] != 255);
  assert(building->vtable->remove_vision(building, building->owner, 0, -1, 0) == 1);
  assert(vis->counts[center] == counts[center] - 1);
  if (building->state == 2 &&
      building->master->los > building->master->size_x + 2.0f) {
    assert(counts[tile] > 0 && counts[tile] != 255);
    assert(vis->counts[tile] == counts[tile] - 1);
  } else if (building->state == 0) {
    assert(vis->counts[tile] == counts[tile]);
  }
  assert(building->vtable->reveal(building, building->owner, 0, -1, 0) >= 0);
  assert(memcmp(counts, vis->counts, (size_t)vis->area) == 0);
  free(counts);
}

static void put_in_slot(ps2_object_registry_t *registry, int32_t id, ps2_object_t *object) {
  registry->objects[id] = object;
  if (object != NULL)
    registry->used[id >> 5] |= UINT32_C(1) << (id & 31);
  else
    registry->used[id >> 5] &= ~(UINT32_C(1) << (id & 31));
}

static void check_town_center(ps2_live_world_t *world, ps2_object_t *tc,
                               const char *data_path) {
  ps2_live_world_t *view = malloc(sizeof *view);
  uint16_t *base = calloc(640u * 448u, sizeof *base);
  uint16_t *full = calloc(640u * 448u, sizeof *full);
  assert(view != NULL && base != NULL && full != NULL);
  check_building_vision(tc);
  *view = *world;
  memset(view->registry.objects, 0, sizeof view->registry.objects);
  memset(view->registry.used, 0, sizeof view->registry.used);
  view->registry.count = 1;
  put_in_slot(&view->registry, tc->id, tc);
  view->selected_count = 0;
  view->effect_manager = (ps2_effect_manager_t){0};
  view->instruction_text[0] = '\0';
  assert(dc_live_play_render_host(view, data_path, tc->x, tc->y,
                                  base, 640, 448, 640) == 0);
  unsigned annexes = 0;
  for (unsigned i = 0; i < 4; ++i) {
    const ps2_object_t *child = tc->child[i];
    if (tc->master->f178[i] == -1) {
      assert(child == NULL);
      continue;
    }
    assert(child != NULL && child->f130 == tc &&
           child->master->id == tc->master->f178[i]);
    assert(child->owner == tc->owner && child->state == tc->state);
    assert(child->x == tc->x + tc->master->f180[i] &&
           child->y == tc->y + tc->master->f190[i]);
    put_in_slot(&view->registry, child->id, world->registry.objects[child->id]);
    ++view->registry.count;
    ++annexes;
  }
  assert(annexes == 3);
  assert(dc_live_play_render_host(view, data_path, tc->x, tc->y,
                                  full, 640, 448, 640) == 0);
  unsigned pixels = 0;
  int hit_x = -1, hit_y = -1;
  for (int sy = 41; sy < 0x12F; ++sy)
    for (int sx = 0; sx < 640; ++sx)
      if (base[sy * 640 + sx] != full[sy * 640 + sx]) {
        ++pixels;
        if (hit_x < 0 && sy < 140) {
          hit_x = sx;
          hit_y = sy;
        }
      }
  assert(pixels > 1000 && hit_x >= 0);
  ps2_object_t *picked = NULL;
  assert(dc_live_play_pick_object_host(view, data_path, tc->x, tc->y,
                                       hit_x, hit_y, &picked) == 1);
  assert(picked == tc);
  printf("town center: %u annexes, %u rendered pixels, roof selection and external LOS OK\n",
         annexes, pixels);
  free(full);
  free(base);
  free(view);
}

static void check_native_minimap_matrix(void) {
  const ps2_scn_map_t square = {120, 120, NULL};
  const ps2_scn_map_t rectangle = {120, 80, NULL};
  const ps2_scn_map_t single = {1, 1, NULL};
  const ps2_scn_map_t tall = {80, 120, NULL};
  int px = -1, py = -1;
  float x = -1, y = -1;
  assert(dc_live_play_native_minimap_project(&square, 60, 60, &px, &py) == 0);
  assert(px == 509 && py == 367);
  assert(dc_live_play_native_minimap_pick(&square, px, py, &x, &y) == 1);
  assert(x == 59.5f && y == 59.5f);
  assert(dc_live_play_native_minimap_project(&square, 119, 0, &px, &py) == 0);
  assert(px == 509 && py == 318);
  assert(dc_live_play_native_minimap_pick(&square, px, py, &x, &y) == 1);
  assert(x == 119.5f && y == 1.5f);
  assert(dc_live_play_native_minimap_project(&square, 0, 119, &px, &py) == 0);
  assert(px == 509 && py == 416);
  assert(dc_live_play_native_minimap_pick(&square, px, py, &x, &y) == 1);
  assert(x == 1.5f && y == 119.5f);
  assert(dc_live_play_native_minimap_project(&square, 0, 0, &px, &py) == 0);
  assert(px == 411 && py == 367);
  assert(dc_live_play_native_minimap_pick(&square, 607, 367, &x, &y) == 1);
  assert(x == 119.5f && y == 119.5f);
  assert(dc_live_play_native_minimap_project(&rectangle, 60, 40, &px, &py) == 0);
  assert(px == 509 && py == 367);
  assert(dc_live_play_native_minimap_pick(&rectangle, px, py, &x, &y) == 1);
  assert(x == 59.5f && y == 39.5f);
  assert(dc_live_play_native_minimap_project(&single, 0, 0, &px, &py) == 0);
  assert(px == 509 && py == 416);
  assert(dc_live_play_native_minimap_pick(&single, 509, 318, &x, &y) == 1);
  assert(x == 0.5f && y == 0.5f);
  assert(dc_live_play_native_minimap_pick(&square, 407, 367, &x, &y) == 0);
  assert(dc_live_play_native_minimap_pick(&square, 609, 367, &x, &y) == 0);
  assert(dc_live_play_native_minimap_pick(&square, 509, 317, &x, &y) == 0);
  assert(dc_live_play_native_minimap_pick(&square, 509, 417, &x, &y) == 0);
  assert(dc_live_play_native_minimap_pick(&tall, 607, 367, &x, &y) < 0);
  assert(dc_live_play_native_minimap_project(&square, NAN, 0, &px, &py) < 0);
  assert(dc_live_play_native_minimap_project(&square, 120, 0, &px, &py) < 0);
  puts("native minimap matrix: exact selected/missing diagonals, rectangular "
       "sampling, repeated rows, native borders and tile-centre picks OK");
}

static void check_minimap(ps2_live_world_t *w, ps2_object_t *tc) {
  const ps2_scn_map_t map = {120, 80, NULL};
  const ps2_scn_map_t square = {120, 120, NULL};
  float x = -1, y = -1;
  assert(dc_live_play_pick_minimap(&map, 509, 367, &x, &y) == 1);
  assert(x == 59.5f && y == 39.5f);
  assert(dc_live_play_pick_minimap(&square, 411, 367, &x, &y) == 1);
  assert(x == 0.5f && y == 0.5f);
  assert(dc_live_play_pick_minimap(&square, 607, 367, &x, &y) == 1);
  assert(x == 119.5f && y == 119.5f);
  assert(dc_live_play_pick_minimap(&square, 509, 318, &x, &y) == 1);
  assert(x == 119.5f && y == 1.5f);
  assert(dc_live_play_pick_minimap(&square, 509, 416, &x, &y) == 1);
  assert(x == 1.5f && y == 119.5f);
  assert(dc_live_play_pick_minimap(&square, 407, 367, &x, &y) == 0);
  assert(dc_live_play_pick_minimap(&square, 609, 367, &x, &y) == 0);
  assert(dc_live_play_pick_minimap(&square, 509, 317, &x, &y) == 0);
  assert(dc_live_play_pick_minimap(&square, 509, 417, &x, &y) == 0);
  assert(dc_live_play_pick_minimap(&map, 407, 317, &x, &y) == 0);
  ps2_live_world_clear_selection(w);
  assert(dc_live_play_order_minimap(w, 509, 367) == 1);
  assert(ps2_live_world_select(w, tc, 0) == 1);
  assert(dc_live_play_order_minimap(w, 509, 367) == 1);
  assert(tc->f15B == 1 && tc->f168 == -1);
  assert(tc->f15C == w->map_copy.width * 0.5f - 0.5f &&
         tc->f160 == w->map_copy.height * 0.5f - 0.5f);
  assert(dc_live_play_order_minimap(w, 407, 317) == 0);
  assert(tc->f15C == w->map_copy.width * 0.5f - 0.5f);
  tc->f15B = 0;
}

static void check_minimap_raster(ps2_live_world_t *w, const char *data_path) {
  ps2_live_world_t *view = malloc(sizeof *view);
  size_t count = (size_t)w->map_copy.width * w->map_copy.height;
  ps2_scn_tile_t *tiles = malloc(count * sizeof *tiles);
  uint16_t *a = calloc(640 * 448, sizeof *a);
  uint16_t *b = calloc(640 * 448, sizeof *b);
  assert(view != NULL && tiles != NULL && a != NULL && b != NULL);
  *view = *w;
  memcpy(tiles, w->map_copy.tiles, count * sizeof *tiles);
  view->map_copy.tiles = tiles;
  view->registry.map = &view->map_copy;
  view->registry.count = view->registry.capacity = 0;
  view->selected_count = 0;
  view->visibility[view->active_player] = NULL;
  memset(&view->events, 0, sizeof view->events);
  view->effect_manager = (ps2_effect_manager_t){0};
  for (size_t i = 0; i < count; ++i) {
    tiles[i].terrain = 4;
    tiles[i].elevation = 0;
  }
  ps2_scn_map_rebuild_geometry(&view->map_copy);
  assert(dc_live_play_render_host(view, data_path, 0, 0, a, 640, 448, 640) == 0);
  for (size_t i = 0; i < count; ++i)
    tiles[i].terrain = 1;
  ps2_scn_map_rebuild_geometry(&view->map_copy);
  assert(dc_live_play_render_host(view, data_path, 0, 0, b, 640, 448, 640) == 0);
  for (int y = 318; y < 417; ++y) {
    int row = y - 318, half = row <= 49 ? row : 98 - row;
    int width = half * 4 + 1, left = 411 + (197 - width) / 2;
    for (int x = 411; x < 608; ++x) {
      if (a[y * 640 + x] == 0xFFFF || b[y * 640 + x] == 0xFFFF)
        assert(a[y * 640 + x] == b[y * 640 + x]);
      else
        assert((a[y * 640 + x] != b[y * 640 + x]) ==
               (x >= left && x < left + width));
    }
  }
  free(b);
  free(a);
  free(tiles);
  free(view);
  puts("minimap raster: every native scanline pixel changes inside the "
       "99-row diamond, outside pixels and viewport overlay preserved");
}

static void check_sprite_render(ps2_live_world_t *world, const char *data_path) {
  check_object_draw_routing();
  ps2_live_world_t *view = malloc(sizeof *view);
  ps2_scn_tile_t *tiles = calloc(64u * 64u, sizeof *tiles);
  ps2_visibility_t *visibility = calloc(1, sizeof *visibility);
  uint32_t *visibility_words = calloc(64u * 64u, sizeof *visibility_words);
  ps2_static_sprite_pool_t *statics = calloc(1, sizeof *statics);
  ps2_animated_sprite_pool_t *animated = calloc(1, sizeof *animated);
  ps2_sprite_node_pool_t *nodes = calloc(1, sizeof *nodes);
  uint16_t *base = calloc(640u * 448u, sizeof *base);
  uint16_t *visible = calloc(640u * 448u, sizeof *visible);
  uint16_t *check = calloc(640u * 448u, sizeof *check);
  uint16_t *shifted = calloc(640u * 448u, sizeof *shifted);
  assert(view != NULL && tiles != NULL && visibility != NULL &&
         visibility_words != NULL && statics != NULL && animated != NULL &&
         nodes != NULL && base != NULL && visible != NULL && check != NULL && shifted != NULL);
  *view = *world;
  view->selected_count = 0;
  view->instruction_text[0] = '\0';
  view->effect_manager = (ps2_effect_manager_t){0};
  view->map_copy = (ps2_scn_map_t){64, 64, tiles};
  for (unsigned i = 0; i < 64u * 64u; ++i)
    tiles[i].terrain = 4;
  ps2_scn_map_rebuild_geometry(&view->map_copy);
  view->registry.map = &view->map_copy;
  view->registry.visibility_tiles = visibility_words;
  view->players[view->active_player].registry = &view->registry;
  view->players[view->active_player].visibility = visibility;
  view->visibility[view->active_player] = visibility;
  assert(ps2_func_1374E0(visibility, &view->map_copy,
                         &view->players[view->active_player]) == 1);
  for (unsigned i = 0; i < 64u * 64u; ++i)
    visibility_words[i] = view->players[view->active_player].fog_visible_mask;
  view->sprite_creation_view = (ps2_sprite_creation_view_t){
      .statics = statics, .animated = animated, .nodes = nodes
  };
  assert(ps2_func_184070(statics) == 1 && ps2_func_1841B0(animated) == 1 &&
         ps2_func_183150(nodes) == 1);
  const ps2_graphic_t *resource = ps2_graphic_table_find(view->session->graphics, 3584);
  assert(resource != NULL && resource->frames > 1);
  ps2_graphic_t graphic = *resource, second = *resource;
  graphic.layer = second.layer = 20;
  graphic.flags = 0;
  second.flags = 1;
  graphic.sound_id = second.sound_id = -1;
  graphic.angle_sounds = second.angle_sounds = 0;
  ps2_graphic_t wrong = {.slp_id = -1, .angles = 8, .frames = 8, .layer = 20};
  ps2_object_master_t master = {
      .type = GENIE_UNIT_EYECANDY, .standing_graphic = &wrong, .walking_graphic = &wrong
  };
  ps2_sprite_list_t list;
  ps2_object_t object = {
      .master = &master, .owner = &view->players[view->active_player],
      .graphic = &wrong, .sprites = &list, .state = 2, .f68 = 1,
      .x = 32, .y = 32
  };
  put_in_slot(&view->registry, 0, &object);
  view->registry.count = view->registry.capacity = 1;
  assert(ps2_func_1820D0(&list, &object) == &list);
  assert(dc_live_play_render_host(view, data_path, 32, 32, base, 640, 448, 640) == 0);
  assert(ps2_func_182610(&list, &view->sprite_creation_view, &graphic, 60, 0, 0, 0) == 1);
  ps2_sprite_node_t *first = list.head;
  assert(first != NULL && first->sprite != NULL && first->animated == 0);
  assert(ps2_func_183600(first->sprite, graphic.frames / 2) == 1);
  assert(dc_live_play_render_host(view, data_path, 32, 32, visible, 640, 448, 640) == 0);
  unsigned changed = 0;
  for (int y = 0; y < 448; ++y)
    for (int x = 0; x < 640; ++x)
      if (base[y * 640 + x] != visible[y * 640 + x]) {
        assert(y >= 41 && y < 0x12F);
        ++changed;
      }
  assert(changed > 10);
  int hit_x = -1, hit_y = -1;
  for (int y = 41; y < 0x12F && hit_x < 0; ++y)
    for (int x = 0; x < 640 && hit_x < 0; ++x)
      if (base[y * 640 + x] != visible[y * 640 + x]) {
        hit_x = x;
        hit_y = y;
      }
  ps2_object_t *picked = NULL;
  assert(dc_live_play_pick_object_host(view, data_path, 32, 32,
                                       hit_x, hit_y, &picked) == 1);
  assert(picked == &object);
  assert(dc_live_play_pick_object_host(view, data_path, 32, 32,
                                       0, 100, &picked) == 0 && picked == NULL);
  assert(dc_live_play_pick_object_host(view, data_path, 32, 32,
                                       hit_x, 320, &picked) == 0);
  {
    ps2_object_t parent = object, front = object;
    object.pool_type = 80;
    object.f130 = &parent;
    assert(dc_live_play_pick_object_host(view, data_path, 32, 32,
                                         hit_x, hit_y, &picked) == 1);
    assert(picked == &parent);
    object.pool_type = 0;
    object.f130 = NULL;
    front.id = 1;
    put_in_slot(&view->registry, 1, &front);
    view->registry.count = view->registry.capacity = 2;
    assert(dc_live_play_pick_object_host(view, data_path, 32, 32,
                                         hit_x, hit_y, &picked) == 1);
    assert(picked == &front);
    put_in_slot(&view->registry, 1, NULL);
    put_in_slot(&view->registry, 0, NULL);
    put_in_slot(&view->registry, 7, &object);
    object.id = 7;
    view->registry.capacity = 8;
    view->registry.count = 1;
    assert(dc_live_play_pick_object_host(view, data_path, 32, 32,
                                         hit_x, hit_y, &picked) == 1);
    assert(picked == &object);
    put_in_slot(&view->registry, 7, NULL);
    put_in_slot(&view->registry, 0, &object);
    object.id = 0;
    view->registry.capacity = 1;
  }
  view->players[view->active_player].visibility = NULL;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == -1);
  assert(strcmp(dc_live_play_last_render_error(),
                "missing original draw visibility") == 0);
  view->players[view->active_player].visibility = visibility;
  master.f57 = 3;
  assert(dc_live_play_pick_object_host(view, data_path, 32, 32,
                                       hit_x, hit_y, &picked) == 0 && picked == NULL);
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
  assert(dc_live_play_last_render_error()[0] == '\0');
  assert(memcmp(base, check, 640u * 448u * sizeof *base) == 0);
  for (unsigned i = 0; i < 64u * 64u; ++i)
    visibility_words[i] = view->players[view->active_player].fog_explored_mask;
  object.state = 7;
  assert(dc_live_play_render_host(view, data_path, 32, 32, shifted, 640, 448, 640) == 0);
  object.state = 2;
  object.ghost_color = object.owner->color;
  int32_t relation = object.owner->relations[object.owner->number];
  object.owner->relations[object.owner->number] = 0;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
  assert(memcmp(shifted + 41u * 640u, check + 41u * 640u,
                (0x12Fu - 41u) * 640u * sizeof *check) == 0);
  object.owner->relations[object.owner->number] = 3;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
  assert(memcmp(shifted + 41u * 640u, check + 41u * 640u,
                (0x12Fu - 41u) * 640u * sizeof *check) != 0);
  object.owner->relations[object.owner->number] = relation;
  master.f57 = 1;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
  assert(memcmp(shifted + 41u * 640u, check + 41u * 640u,
                (0x12Fu - 41u) * 640u * sizeof *check) != 0);
  master.f57 = 0;
  master.type = GENIE_UNIT_BUILDING;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
  assert(memcmp(shifted + 41u * 640u, check + 41u * 640u,
                (0x12Fu - 41u) * 640u * sizeof *check) == 0);
  object.f36 = 1;
  master.f94 = master.f98 = 0.5f;
  object.sprites = NULL;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
  assert(memcmp(shifted + 41u * 640u, check + 41u * 640u,
                (0x12Fu - 41u) * 640u * sizeof *check) != 0);
  object.pool_type = 0x19;
  object.ghost_f84 = UINT32_C(1) << view->registry.current_player;
  assert(dc_live_play_render_host(view, data_path, 32, 32, base, 640, 448, 640) == 0);
  assert(memcmp(check + 41u * 640u, base + 41u * 640u,
                (0x12Fu - 41u) * 640u * sizeof *base) == 0);
  object.pool_type = 0;
  object.ghost_f84 = 0;
  object.state = 7;
  assert(dc_live_play_render_host(view, data_path, 32, 32, base, 640, 448, 640) == 0);
  assert(memcmp(check + 41u * 640u, base + 41u * 640u,
                (0x12Fu - 41u) * 640u * sizeof *base) == 0);
  object.state = 0;
  const ps2_object_player_vtable_t *draw_methods = object.owner->vtable;
  object.owner->vtable = NULL;
  assert(dc_live_play_render_host(view, data_path, 32, 32, base, 640, 448, 640) == 0);
  assert(memcmp(check + 41u * 640u, base + 41u * 640u,
                (0x12Fu - 41u) * 640u * sizeof *base) == 0);
  object.owner->vtable = draw_methods;
  object.state = 2;
  object.sprites = &list;
  object.f36 = 0;
  master.f94 = master.f98 = 0;
  master.type = GENIE_UNIT_EYECANDY;
  for (unsigned i = 0; i < 64u * 64u; ++i)
    visibility_words[i] = 0;
  object.state = 7;
  assert(dc_live_play_render_host(view, data_path, 32, 32, shifted, 640, 448, 640) == 0);
  object.state = 2;
  master.type = GENIE_UNIT_COMBAT;
  master.f57 = 1;
  object.fC6 = 1;
  object.fF4 = object.owner->fog_explored_mask;
  assert(dc_live_play_render_host(view, data_path, 32, 32, base, 640, 448, 640) == 0);
  assert(memcmp(shifted + 41u * 640u, base + 41u * 640u,
                (0x12Fu - 41u) * 640u * sizeof *base) != 0);
  object.fF4 = object.owner->fog_visible_mask;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
  assert(memcmp(shifted + 41u * 640u, check + 41u * 640u,
                (0x12Fu - 41u) * 640u * sizeof *check) != 0);
  assert(memcmp(base + 41u * 640u, check + 41u * 640u,
                (0x12Fu - 41u) * 640u * sizeof *check) != 0);
  master.type = GENIE_UNIT_EYECANDY;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
  assert(memcmp(shifted + 41u * 640u, check + 41u * 640u,
                (0x12Fu - 41u) * 640u * sizeof *check) == 0);
  master.unit_class = 34;
  object.fC6 = 0;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
  assert(memcmp(shifted + 41u * 640u, check + 41u * 640u,
                (0x12Fu - 41u) * 640u * sizeof *check) != 0);
  master.unit_class = 0;
  master.f57 = 0;
  object.fF4 = 0;
  for (unsigned i = 0; i < 64u * 64u; ++i)
    visibility_words[i] = view->players[view->active_player].fog_visible_mask;
  master.f57 = 3;
  assert(dc_live_play_render_host(view, data_path, 32, 32, base, 640, 448, 640) == 0);
  master.f57 = 0;
  object.pool_type = 0x19;
  object.ghost_f84 = UINT32_C(1) << view->registry.current_player;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
  assert(memcmp(base, check, 640u * 448u * sizeof *base) == 0);
  object.ghost_f84 = UINT32_C(1) << (view->registry.current_player + 1);
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
  assert(memcmp(visible, check, 640u * 448u * sizeof *visible) == 0);
  object.pool_type = 0;
  object.ghost_f84 = 0;
  ps2_object_player_t *current = object.owner;
  ps2_object_player_t *other = &view->players[2];
  uint8_t owner_stance = other->diplomacy[current->number];
  uint8_t current_stance = current->diplomacy[other->number];
  master.type = GENIE_UNIT_BUILDING;
  object.state = 0;
  assert(ps2_object_building_draw_visible(&object, current) == 1);
  object.owner = other;
  other->diplomacy[current->number] = 3;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
  assert(memcmp(base + 41u * 640u, check + 41u * 640u,
                (0x12Fu - 41u) * 640u * sizeof *base) == 0);
  other->diplomacy[current->number] = 0;
  current->diplomacy[other->number] = 3;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
  assert(memcmp(base + 41u * 640u, check + 41u * 640u,
                (0x12Fu - 41u) * 640u * sizeof *base) == 0);
  current->diplomacy[other->number] = 0;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
  assert(memcmp(visible + 41u * 640u, check + 41u * 640u,
                (0x12Fu - 41u) * 640u * sizeof *visible) == 0);
  object.state = 0;
  const ps2_object_player_vtable_t *other_methods = other->vtable;
  other->vtable = NULL;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == -1);
  other->vtable = other_methods;
  other->diplomacy[current->number] = 3;
  object.construction = 1;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
  assert(memcmp(visible + 41u * 640u, check + 41u * 640u,
                (0x12Fu - 41u) * 640u * sizeof *visible) == 0);
  object.construction = 0;
  object.state = 2;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
  assert(memcmp(visible + 41u * 640u, check + 41u * 640u,
                (0x12Fu - 41u) * 640u * sizeof *visible) == 0);
  other->diplomacy[current->number] = owner_stance;
  current->diplomacy[other->number] = current_stance;
  object.owner = current;
  master.type = GENIE_UNIT_EYECANDY;
  object.state = 6;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
  assert(memcmp(visible, check, 640u * 448u * sizeof *visible) == 0);
  object.state = 7;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
  assert(memcmp(base, check, 640u * 448u * sizeof *base) == 0);
  object.state = 2;
  master.walking_graphic = master.standing_graphic = NULL;
  object.graphic = NULL;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
  assert(memcmp(visible, check, 640u * 448u * sizeof *visible) == 0);
  object.z = 2;
  assert(dc_live_play_render_host(view, data_path, 32, 32, shifted, 640, 448, 640) == 0);
  assert(memcmp(visible, shifted, 640u * 448u * sizeof *visible) != 0);
  graphic.layer = 10;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
  assert(memcmp(visible, check, 640u * 448u * sizeof *visible) == 0);
  object.z = 20;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
  assert(memcmp(visible, check, 640u * 448u * sizeof *visible) == 0);
  graphic.layer = 20;
  object.z = 0;
  assert(ps2_func_183390(first->sprite, 7, 11) == 1);
  assert(dc_live_play_render_host(view, data_path, 32.125f, 32.25f,
                                  shifted, 640, 448, 640) == 0);
  assert(ps2_func_183390(first->sprite, 0, 0) == 1);
  object.x = 31.75f;
  object.y = 32.5f;
  assert(dc_live_play_render_host(view, data_path, 32.125f, 32.25f,
                                  check, 640, 448, 640) == 0);
  assert(memcmp(shifted + 41u * 640u, check + 41u * 640u,
                (0x12Fu - 41u) * 640u * sizeof *check) == 0);
  object.x = object.y = 32;
  object.x = NAN;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == -1);
  object.x = 32;
  object.z = INFINITY;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == -1);
  object.z = 0;
  assert(ps2_func_183390(first->sprite, 30, 15) == 1);
  assert(dc_live_play_render_host(view, data_path, 32, 32, shifted, 640, 448, 640) == 0);
  assert(memcmp(visible, shifted, 640u * 448u * sizeof *visible) != 0);
  assert(ps2_func_183390(first->sprite, 0, 0) == 1);
  object.y += 1;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
  assert(memcmp(shifted + 41u * 640u, check + 41u * 640u,
                (0x12Fu - 41u) * 640u * sizeof *check) == 0);
  object.y -= 1;
  assert(ps2_func_182610(&list, &view->sprite_creation_view, &second,
                          60, -30, -15, 0) == 1);
  ps2_sprite_node_t *extra = list.head;
  assert(extra != first && extra->animated != 0);
  assert(ps2_func_183F10((ps2_animated_sprite_t *)extra->sprite, second.frames / 2) == 1);
  ((ps2_animated_sprite_t *)extra->sprite)->f19 = 1;
  assert(dc_live_play_pick_object_host(view, data_path, 32, 32,
                                       hit_x, hit_y, &picked) >= 0);
  assert(((ps2_animated_sprite_t *)extra->sprite)->f19 == 1);
  assert(ps2_func_183600(first->sprite, 0) == 1);
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
  extra->next = NULL;
  assert(dc_live_play_render_host(view, data_path, 32, 32, shifted, 640, 448, 640) == 0);
  unsigned extra_pixels = 0;
  for (int i = 41 * 640; i < 0x12F * 640; ++i)
    extra_pixels += shifted[i] != check[i];
  assert(extra_pixels > 0);
  extra->next = first;
  extra->flags |= 2;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
  assert(memcmp(shifted, check, 640u * 448u * sizeof *check) == 0);
  list.head = NULL;
  object.graphic = master.walking_graphic = master.standing_graphic = &graphic;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
  assert(memcmp(base, check, 640u * 448u * sizeof *base) == 0);
  list.head = extra;
  extra->sprite->f0A = 1;
  view->registry.current_player = (int16_t)object.owner->number;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
  assert(memcmp(shifted, check, 640u * 448u * sizeof *check) == 0);
  view->registry.current_player = -1;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
  assert(memcmp(base, check, 640u * 448u * sizeof *base) == 0);
  ps2_object_t invalid_owner = {0};
  list.owner = &invalid_owner;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == -1);
  list.owner = &object;
  extra->sprite->f0A = 0;
  assert(ps2_func_1824A0(&list, nodes) == 1);
  assert(current->master[83] != NULL && current->master[83]->standing_graphic != NULL);
  ps2_graphic_t colored = *current->master[83]->standing_graphic;
  colored.flags = 0;
  colored.layer = 20;
  colored.sound_id = -1;
  colored.angle_sounds = 0;
  assert(ps2_func_182610(&list, &view->sprite_creation_view, &colored,
                          60, 0, 0, 0) == 1);
  const ps2_object_color_t *original_color = current->color;
  view->registry.current_player = (int16_t)current->number;
  assert(dc_live_play_render_host(view, data_path, 32, 32, visible, 640, 448, 640) == 0);
  current->color = other->color;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
  assert(memcmp(visible + 41u * 640u, check + 41u * 640u,
                (0x12Fu - 41u) * 640u * sizeof *check) != 0);
  for (unsigned i = 0; i < 64u * 64u; ++i)
    visibility_words[i] = current->fog_explored_mask;
  master.f57 = 1;
  assert(dc_live_play_render_host(view, data_path, 32, 32, base, 640, 448, 640) == 0);
  master.f57 = 3;
  object.pool_type = 0x19;
  object.ghost_color = original_color;
  current->relations[current->number] = 3;
  assert(dc_live_play_render_host(view, data_path, 32, 32, check, 640, 448, 640) == 0);
  assert(memcmp(base + 41u * 640u, check + 41u * 640u,
                (0x12Fu - 41u) * 640u * sizeof *check) != 0);
  current->color = original_color;
  current->relations[current->number] = relation;
  master.f57 = 1;
  object.pool_type = 0;
  assert(dc_live_play_render_host(view, data_path, 32, 32, shifted, 640, 448, 640) == 0);
  assert(memcmp(check + 41u * 640u, shifted + 41u * 640u,
                (0x12Fu - 41u) * 640u * sizeof *check) == 0);
  assert(ps2_func_1824A0(&list, nodes) == 1);
  printf("native sprite drawing: %u pixels, offsets, multiple frames, order suppression, owner gate and empty list OK\n",
         changed);
  free(base);
  free(visible);
  free(check);
  free(shifted);
  free(statics);
  free(animated);
  free(nodes);
  free(visibility);
  free(visibility_words);
  free(tiles);
  free(view);
}

static void check_terrain_coverage(ps2_live_world_t *world, const char *data_path) {
  ps2_live_world_t *view = malloc(sizeof *view);
  ps2_scn_tile_t *tiles = calloc(64u * 64u, sizeof *tiles);
  uint16_t *fb = calloc(640u * 448u, sizeof *fb);
  assert(view != NULL && tiles != NULL && fb != NULL);
  *view = *world;
  view->effect_manager = (ps2_effect_manager_t){0};
  view->selected_count = 0;
  view->instruction_text[0] = '\0';
  view->map_copy = (ps2_scn_map_t){64, 64, tiles};
  view->visibility[view->active_player] = NULL;
  for (int y = 0; y < 64; ++y)
    for (int x = 0; x < 64; ++x) {
      tiles[y * 64 + x].terrain = 0;
      tiles[y * 64 + x].elevation = x >= 30 && x <= 34 && y >= 30 && y <= 34;
    }
  ps2_scn_map_rebuild_geometry(&view->map_copy);
  assert(dc_live_play_render_host(view, data_path, 32, 32, fb, 640, 448, 640) == 0);
  dump_live_menu(&(dc_live_menu_t){0}, fb);
  {
    int civ = 1;
    for (int c = 1; c < (int)GENIE_CIV_COUNT; ++c)
      if (view->session->civilizations[c] ==
          view->session->player_civ[view->active_player])
        civ = c;
    /* 24AED0 / 2432C0: bar at y = -16, bottom panel at y = 0x12F. */
    check_menu_background(data_path, fb, 56200 + civ, 0, -16);
    check_menu_background(data_path, fb, 56213 + civ, 0, 0x12F);
  }
  for (int y = 80; y < 260; ++y)
    for (int x = 100; x < 540; ++x)
      if (fb[y * 640 + x] == 0) {
        fprintf(stderr, "terrain hole at %d,%d\n", x, y);
        assert(fb[y * 640 + x] != 0);
      }
  free(fb);
  free(tiles);
  free(view);
}

static void check_build_preview(ps2_live_world_t *world, const char *data_path) {
  ps2_live_world_t *view = malloc(sizeof *view);
  ps2_scn_tile_t *tiles = calloc(64u * 64u, sizeof *tiles);
  uint16_t *base = calloc(640u * 448u, sizeof *base);
  uint16_t *preview_fb = calloc(640u * 448u, sizeof *preview_fb);
  dc_live_build_preview_t preview;
  unsigned buildings = 0;
  assert(view != NULL && tiles != NULL && base != NULL && preview_fb != NULL);
  *view = *world;
  view->effect_manager = (ps2_effect_manager_t){0};
  view->selected_count = 0;
  view->registry.count = 0;
  view->registry.capacity = 0;
  view->instruction_text[0] = '\0';
  view->visibility[view->active_player] = NULL;
  view->map_copy = (ps2_scn_map_t){64, 64, tiles};
  ps2_scn_map_rebuild_geometry(&view->map_copy);
  ps2_object_player_t *player = &view->players[view->active_player];
  for (size_t id = 0; id < player->master_count; ++id) {
    const ps2_object_master_t *m = player->master[id];
    if (m == NULL || m->type != GENIE_UNIT_BUILDING ||
        m->size_x <= 0.0f || m->size_y <= 0.0f ||
        m->size_x >= 32.0f || m->size_y >= 32.0f)
      continue;
    assert(dc_live_play_build_preview(view, (int16_t)id, 32.25f, 32.25f,
                                      320, 172, &preview) == 1);
    assert(preview.world_x == (m->size_x == floorf(m->size_x) ? 32.0f : 32.5f));
    assert(preview.world_y == (m->size_y == floorf(m->size_y) ? 32.0f : 32.5f));
    /* Each opposite corner spans twice the collision half-size, regardless
     * of the building's selection box or art dimensions. */
    assert(abs(preview.points[0][0] - preview.points[3][0] -
                (int)(60.0f * m->size_x)) <= 1);
    assert(abs(preview.points[1][1] - preview.points[0][1] -
                (int)(30.0f * m->size_y)) <= 1);
    ++buildings;
  }
  assert(buildings > 20);
  {
    dc_live_build_preview_t flat, hill;
    float wx, wy;
    assert(dc_live_play_pick_terrain(&view->map_copy, 32.5f, 32.5f,
                                     320, 172, &wx, &wy) == 1);
    assert(wx == 32.5f && wy == 32.5f);
    assert(dc_live_play_build_preview(view, 70, 32.5f, 32.5f,
                                      320, 172, &flat) == 1);
    for (int y = 28; y < 38; ++y)
      for (int x = 28; x < 38; ++x)
        tiles[y * 64 + x].elevation = 2;
    ps2_scn_map_rebuild_geometry(&view->map_copy);
    assert(dc_live_play_pick_terrain(&view->map_copy, 32.5f, 32.5f,
                                     320, 142, &wx, &wy) == 1);
    assert(fabsf(wx - 32.5f) < 0.01f && fabsf(wy - 32.5f) < 0.01f);
    assert(dc_live_play_build_preview(view, 70, 32.5f, 32.5f,
                                      320, 142, &hill) == 1);
    assert(hill.world_x == flat.world_x && hill.world_y == flat.world_y);
    for (int i = 0; i < 4; ++i) {
      assert(hill.points[i][0] == flat.points[i][0]);
      assert(hill.points[i][1] == flat.points[i][1] - 30);
    }
    for (int y = 28; y < 38; ++y)
      for (int x = 28; x < 38; ++x)
        tiles[y * 64 + x].elevation = 0;
    ps2_scn_map_rebuild_geometry(&view->map_copy);
  }
  {
    const struct { uint8_t slope; float x, y; int sx, sy; } cases[] = {
      {8, 32.4f, 32.4f, 344, 166},
      {8, 32.2f, 32.6f, 344, 175},
      {8, 32.6f, 32.2f, 344, 157},
      {13, 32.4f, 32.2f, 338, 160},
      {13, 32.8f, 32.6f, 362, 160}
    };
    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
      memset(tiles, 0, 64u * 64u * sizeof *tiles);
      if (cases[i].slope == 8) {
        for (int y = 0; y < 64; ++y) {
          tiles[y * 64 + 32].f04 = 8;
          for (int x = 33; x < 64; ++x)
            tiles[y * 64 + x].elevation = 1;
        }
      } else {
        tiles[32 * 64 + 32].f04 = cases[i].slope;
      }
      for (int fractional = 0; fractional < 2; ++fractional) {
        float wx, wy, cam_x = 32.0f, cam_y = 32.0f;
        int sx = cases[i].sx, sy = cases[i].sy;
        if (fractional) {
          cam_x += 0.125f;
          cam_y += 0.375f;
          sx -= 15;
          sy -= 4;
        }
        assert(dc_live_play_pick_terrain(&view->map_copy, cam_x, cam_y,
                                         sx, sy, &wx, &wy) == 1);
        if (fabsf(wx - cases[i].x) >= 0.0001f ||
            fabsf(wy - cases[i].y) >= 0.0001f)
          fprintf(stderr, "slope %u camera %.4f,%.4f: got %.6f,%.6f expected %.6f,%.6f\n",
                  cases[i].slope, cam_x, cam_y, wx, wy, cases[i].x, cases[i].y);
        assert(fabsf(wx - cases[i].x) < 0.0001f &&
               fabsf(wy - cases[i].y) < 0.0001f);
      }
    }
    memset(tiles, 0, 64u * 64u * sizeof *tiles);
    for (int y = 33; y < 64; ++y)
      for (int x = 0; x < 64; ++x)
        tiles[y * 64 + x].elevation = 3;
    {
      float wx, wy;
      assert(dc_live_play_pick_terrain(&view->map_copy, 32, 32, 350, 150,
                                       &wx, &wy) == 1);
      /* Three projected surfaces overlap: the frontmost rendered one wins. */
      assert(fabsf(wx - (31.0f + 11.0f / 15.0f)) < 0.0001f &&
             fabsf(wy - (33.0f + 4.0f / 15.0f)) < 0.0001f);
    }
    memset(tiles, 0, 64u * 64u * sizeof *tiles);
    ps2_scn_map_rebuild_geometry(&view->map_copy);
    {
      float wx = -7.0f, wy = -8.0f;
      assert(dc_live_play_pick_terrain(&view->map_copy, 0, 0, 320, 142,
                                       &wx, &wy) == 0);
      assert(wx == -7.0f && wy == -8.0f);
      assert(dc_live_play_pick_terrain(&view->map_copy, 0.125f, 0.25f,
                                       308, 170, &wx, &wy) == 1);
      assert(wx == 0.0f && wy == 0.0f);
      for (int edge = 0; edge < 2; ++edge) {
        float c = edge ? 63.5f : 0.5f;
        assert(dc_live_play_pick_terrain(&view->map_copy, c, c, 320, 172,
                                         &wx, &wy) == 1);
        assert(wx == c && wy == c);
      }
    }
  }
  {
    const ps2_object_master_t **masters =
        malloc(player->master_count * sizeof *masters);
    ps2_object_master_t master = *player->master[70];
    assert(masters != NULL);
    memcpy(masters, player->master, player->master_count * sizeof *masters);
    player->master = masters;
    masters[70] = &master;
    master.size_x = 1.0f;
    master.size_y = 1.5f;
    master.f94 = master.f98 = 9.0f;
    assert(dc_live_play_build_preview(view, 70, 32.5f, 32.5f,
                                      320, 172, &preview) == 1);
    assert(preview.world_x == 32.0f && preview.world_y == 32.5f);
    assert(dc_live_play_build_preview(view, 70, 0, 0,
                                      320, 172, &preview) == 1);
    assert(preview.world_x == 1.0f && preview.world_y == 1.5f);
    assert(ps2_live_world_site_clear(view, 70, 0.5f, 32) == 0);
    assert(ps2_live_world_site_clear(view, 70, 32, 63) == 0);
    assert(dc_live_play_build_preview(view, 70, 64, 64,
                                      320, 172, &preview) == 1);
    assert(preview.world_x == 63.0f && preview.world_y == 62.5f);
    assert(dc_live_play_build_preview(view, 70, 32, 32,
                                      320, 20, &preview) == 0);
    assert(dc_live_play_build_preview(view, 70, 32, 32,
                                      500, 370, &preview) == 0);
    free(masters);
    player->master = world->players[world->active_player].master;
  }
  {
    const int16_t ids[] = {70, 50, 109}; /* house, farm, town center */
    FILE *f = fopen(data_path, "rb");
    drs_archive_t archive;
    uint8_t palette[256][3];
    assert(f != NULL);
    assert(drs_open_archive(f, DRS_ARCHIVE_INTERFACE, &archive) == 0);
    assert(drs_load_palette(f, &archive, 50500, palette) == 0);
    uint16_t white = (uint16_t)(((palette[255][0] & 0xF8u) << 8) |
                                ((palette[255][1] & 0xFCu) << 3) |
                                (palette[255][2] >> 3));
    drs_close_archive(&archive);
    fclose(f);
    for (unsigned i = 0; i < sizeof ids / sizeof ids[0]; ++i) {
      assert(dc_live_play_render_build_host(view, data_path, 32, 32, base,
                                            640, 448, 640, -1, 320, 172) == 0);
      assert(dc_live_play_render_build_host(view, data_path, 32, 32, preview_fb,
                                            640, 448, 640, ids[i], 320, 172) == 0);
      assert(dc_live_play_build_preview(view, ids[i], 32, 32, 320, 172,
                                        &preview) == 1);
      unsigned changed = 0, outline = 0;
      for (int y = 0; y < 448; ++y)
        for (int x = 0; x < 640; ++x)
          if (base[y * 640 + x] != preview_fb[y * 640 + x]) {
            assert(y >= 41 && y < 303);
            outline += preview_fb[y * 640 + x] == white;
            ++changed;
          }
      printf("building %d: %u pixels, %u of its outline\n", ids[i], changed, outline);
      if (ids[i] == 50) { /* a farm is ground, and the only one with a square (master+92) */
        assert(outline >= 100);
        for (int p = 0; p < 4; ++p)
          assert(preview_fb[preview.points[p][1] * 640 + preview.points[p][0]] == white);
      } else
        assert(outline < 100 && changed >= 500);
      if (i == 2)
        dump_live_frame("live-build-109", preview_fb);
    }
    assert(dc_live_play_render_build_host(view, data_path, 32, 32, base,
                                          640, 448, 640, -1, 320, 303) == 0);
    assert(dc_live_play_render_build_host(view, data_path, 32, 32, preview_fb,
                                          640, 448, 640, 109, 320, 303) == 0);
    /* Only what is asked for, in the first line of the view. */
    assert(memcmp(base + 70 * 640, preview_fb + 70 * 640,
                  640u * 378u * sizeof *base) == 0);
    assert(memcmp(base, preview_fb, 41u * 640u * sizeof *base) == 0);
    assert(dc_live_play_render_build_host(view, data_path, 32, 32, preview_fb,
                                          640, 448, 640, 109, 320, 172) == 0);
    assert(dc_live_play_build_preview(view, 109, 32, 32, 380, 172, &preview) == 1);
    assert(preview.world_x == 33.0f && preview.world_y == 33.0f);
    assert(dc_live_play_render_build_host(view, data_path, 32, 32, base,
                                          640, 448, 640, 109, 380, 172) == 0);
    assert(memcmp(base, preview_fb, 640u * 448u * sizeof *base) != 0);
    /* A large footprint at the viewport edge must never overwrite the HUD. */
    assert(dc_live_play_render_build_host(view, data_path, 32, 32, base,
                                          640, 448, 640, -1, 320, 302) == 0);
    assert(dc_live_play_render_build_host(view, data_path, 32, 32, preview_fb,
                                          640, 448, 640, 109, 320, 302) == 0);
    assert(memcmp(base, preview_fb, 41u * 640u * sizeof *base) == 0);
    assert(memcmp(base + 303 * 640, preview_fb + 303 * 640,
                   145u * 640u * sizeof *base) == 0);
  }
  printf("construction preview: %u building masters, grid/footprint/HUD OK\n",
          buildings);
  free(preview_fb);
  free(base);
  free(tiles);
  free(view);
}

static void check_build_preview_placement(ps2_live_world_t *w) {
  dc_live_build_preview_t preview;
  int found = 0;
  for (int y = 2; y < w->map_copy.height - 2 && !found; ++y)
    for (int x = 2; x < w->map_copy.width - 2 && !found; ++x) {
      assert(dc_live_play_build_preview(w, 70, (float)x + 0.2f,
                                        (float)y + 0.2f, 320, 172, &preview) == 1);
      found = ps2_live_world_site_clear(w, 70, preview.world_x, preview.world_y) == 1;
    }
  assert(found);
  {
    ps2_object_point_query_view_t saved = w->point_query_view;
    float wood = w->players[w->active_player].resources[1];
    int objects = w->registry.count;
    w->point_query_view.obstructions = NULL;
    assert(ps2_live_world_place_building(w, 70, preview.world_x,
                                        preview.world_y) == -1);
    assert(w->registry.count == objects &&
           w->players[w->active_player].resources[1] == wood);
    w->point_query_view = saved;
  }
  w->players[w->active_player].resources[1] += 500.0f;
  {
    int32_t next = w->object_pool.next, recycled = w->object_pool.recycled;
    int32_t remaining = w->object_pool.remaining;
    float wood = w->players[w->active_player].resources[1];
    int objects = w->registry.count, spawn_id = w->registry.cursor;
    w->object_pool.next = PS2_POOL_NORMAL_COUNT;
    w->object_pool.recycled = w->object_pool.remaining = 0;
    assert(ps2_live_world_place_building(w, 70, preview.world_x,
                                        preview.world_y) == -1);
    assert(w->registry.count == objects && w->registry.cursor == spawn_id &&
           w->players[w->active_player].resources[1] == wood);
    w->object_pool.next = next;
    w->object_pool.recycled = recycled;
    w->object_pool.remaining = remaining;
  }
  int id = ps2_live_world_place_building(w, 70, preview.world_x, preview.world_y);
  assert(id > 0);
  ps2_object_t *house = ps2_func_332E60(&w->registry, id);
  assert(house != NULL && house->state == 0);
  assert(house->x == preview.world_x && house->y == preview.world_y);
}

static void check_economy_save(ps2_live_world_t *w, ps2_campaign_session_t *session) {
  uint8_t *baseline = NULL, *saved = NULL, *disk;
  size_t baseline_size, size, unchanged_size;
  float *food = &w->players[1].resources[0];
  float *wood = &w->players[2].resources[1];
  int scenario = session->scenario_index;
  int width = w->map_copy.width;
  FILE *file;

  assert(ps2_live_economy_save(w, &baseline, &baseline_size) == 0);
  *food = 1234.5f;
  *wood = -0.0f;
  assert(ps2_live_economy_save(w, &saved, &size) == 0);
  assert(size == baseline_size && size == 24 + w->registry.player_count * 1024 + 4);
  assert(memcmp(saved, "A2ER", 4) == 0 && saved[4] == 1 && saved[8] == (uint8_t)w->registry.player_count);
  assert(memcmp(saved + 24 + 1024, food, sizeof *food) == 0);
  file = tmpfile();
  assert(file != NULL && fwrite(saved, 1, size, file) == size);
  assert(fflush(file) == 0 && fseek(file, 0, SEEK_SET) == 0);
  disk = malloc(size + 1);
  assert(disk != NULL && fread(disk, 1, size, file) == size);
  assert(fgetc(file) == EOF && fclose(file) == 0);

  *food = 10.0f;
  *wood = 10.0f;
  assert(ps2_live_economy_restore(w, disk, size) == 0);
  assert(*food == 1234.5f && memcmp(wood, saved + 24 + 2 * 1024 + 4, 4) == 0);
  {
    const size_t damaged[] = {0, 4, 8, 12, 16, 20, 24 + 1024, size - 5, size - 1};
    for(size_t i = 0; i < sizeof damaged / sizeof damaged[0]; ++i) {
      size_t n = damaged[i];
      uint8_t old = disk[n];
      disk[n] ^= 0x80;
      assert(ps2_live_economy_restore(w, disk, size) == -1);
      assert(*food == 1234.5f);
      disk[n] = old;
    }
  }
  assert(ps2_live_economy_restore(w, disk, size - 1) == -1);
  assert(ps2_live_economy_restore(w, disk, size + 1) == -1);
  w->map_copy.width = width + 1;
  assert(ps2_live_economy_restore(w, disk, size) == -1);
  w->map_copy.width = width;
  session->scenario_index = scenario + 1;
  assert(ps2_live_economy_restore(w, disk, size) == -1);
  session->scenario_index = scenario;
  disk[24 + 1024] = 0;
  disk[24 + 1024 + 1] = 0;
  disk[24 + 1024 + 2] = 0x80;
  disk[24 + 1024 + 3] = 0x7f; /* IEEE +infinity, even with valid checksum */
  {
    uint32_t crc = ps2_save_crc32(disk, size - 4);
    for(unsigned b = 0; b < 4; ++b)
      disk[size - 4 + b] = (uint8_t)(crc >> (b * 8));
  }
  assert(ps2_live_economy_restore(w, disk, size) == -1);
  assert(*food == 1234.5f);
  *food = INFINITY;
  unchanged_size = 987;
  {
    uint8_t *unchanged = saved;
    assert(ps2_live_economy_save(w, &saved, &unchanged_size) == -1);
    assert(saved == unchanged && unchanged_size == 987);
  }
  *food = 1234.5f;
  assert(ps2_live_economy_restore(w, baseline, baseline_size) == 0);
  free(baseline);
  free(saved);
  free(disk);
}

static void check_terrain_save(ps2_live_world_t *w, ps2_campaign_session_t *session) {
  uint8_t *baseline = NULL, *modified = NULL, *disk;
  size_t baseline_size, modified_size;
  uint8_t terrain = w->map_copy.tiles[0].terrain;
  uint32_t obstruction = w->obs_grid.tiles[0];
  int scenario = session->scenario_index;
  int width = w->map_copy.width;
  ps2_object_t *unit = find_mobile_player_unit(w, 1);
  FILE *file;

  assert(unit != NULL);
  unit->f60 = -1;
  assert(ps2_func_269FF0(unit, &w->region_view) >= 0);
  assert(w->region_cache.count > 0 && unit->f60 >= 0);
  assert(ps2_live_terrain_save(w, &baseline, &baseline_size) == 0);
  assert(baseline_size == 24 + (size_t)w->map_copy.width * w->map_copy.height + 4);
  assert(memcmp(baseline, "A2TM", 4) == 0);
  w->map_copy.tiles[0].terrain = (obstruction & 0xffu) == 4u ? 1 : 0;
  assert(ps2_func_1ED9B0(&w->obs_grid, &w->map_copy) == 1);
  assert(ps2_path_cache_changed(w->path_cache, 0, 0, 0, 0) == 1);
  assert((w->obs_grid.tiles[0] & 0xffu) != (obstruction & 0xffu));
  assert(ps2_live_terrain_save(w, &modified, &modified_size) == 0);
  assert(modified_size == baseline_size);
  file = tmpfile();
  assert(file != NULL && fwrite(modified, 1, modified_size, file) == modified_size);
  assert(fflush(file) == 0 && fseek(file, 0, SEEK_SET) == 0);
  disk = malloc(modified_size + 1);
  assert(disk != NULL && fread(disk, 1, modified_size, file) == modified_size);
  assert(fgetc(file) == EOF && fclose(file) == 0);
  assert(ps2_live_terrain_restore(w, baseline, baseline_size) == 0);
  assert(w->map_copy.tiles[0].terrain == terrain && w->obs_grid.tiles[0] == obstruction);
  assert(w->region_cache.count == 0 && unit->f60 == -1);
  assert(ps2_func_269FF0(unit, &w->region_view) >= 0);
  assert(w->region_cache.count > 0 && unit->f60 >= 0);
  assert(ps2_live_terrain_restore(w, disk, modified_size) == 0);
  assert(w->map_copy.tiles[0].terrain != terrain);
  assert((w->obs_grid.tiles[0] & 0xffu) != (obstruction & 0xffu));
  disk[24] ^= 0x80;
  assert(ps2_live_terrain_restore(w, disk, modified_size) == -1);
  assert(w->map_copy.tiles[0].terrain != terrain);
  disk[24] ^= 0x80;
  disk[24] = 255;
  {
    uint32_t crc = ps2_save_crc32(disk, modified_size - 4);
    for(unsigned b = 0; b < 4; ++b)
      disk[modified_size - 4 + b] = (uint8_t)(crc >> (b * 8));
  }
  assert(ps2_live_terrain_restore(w, disk, modified_size) == -1);
  assert(w->map_copy.tiles[0].terrain != terrain);
  memcpy(disk, modified, modified_size);
  assert(ps2_live_terrain_restore(w, disk, modified_size - 1) == -1);
  disk[modified_size] = 0;
  assert(ps2_live_terrain_restore(w, disk, modified_size + 1) == -1);
  session->scenario_index = scenario + 1;
  assert(ps2_live_terrain_restore(w, disk, modified_size) == -1);
  session->scenario_index = scenario;
  w->map_copy.width = width - 1;
  assert(ps2_live_terrain_restore(w, disk, modified_size) == -1);
  w->map_copy.width = width;
  {
    uint8_t current = w->map_copy.tiles[0].terrain;
    uint8_t *unchanged = modified;
    size_t unchanged_size = modified_size;
    w->map_copy.tiles[0].terrain = 255;
    assert(ps2_live_terrain_save(w, &modified, &modified_size) == -1);
    assert(modified == unchanged && modified_size == unchanged_size);
    w->map_copy.tiles[0].terrain = current;
  }
  assert(ps2_live_terrain_restore(w, baseline, baseline_size) == 0);
  assert(w->map_copy.tiles[0].terrain == terrain && w->obs_grid.tiles[0] == obstruction);
  free(baseline);
  free(modified);
  free(disk);
}

static void check_object_manifest(ps2_live_world_t *w, ps2_campaign_session_t *session) {
  uint8_t *saved = NULL, *disk;
  size_t size;
  size_t slots = (size_t)w->registry.capacity;
  ps2_object_t *unit = find_mobile_player_unit(w, 1);
  int scenario = session->scenario_index;
  float x;
  uint8_t state;
  FILE *file;

  assert(unit != NULL);
  while(slots > 0 && w->registry.objects[slots - 1] == NULL)
    --slots;
  {
    uint8_t recipients[PS2_SCN_MAX_PLAYERS] = {0};
    int32_t cursor = w->registry.cursor;
    int32_t forced_id = w->registry.forced_id;
    uint8_t forced = w->registry.forced;
    assert(slots + 1 < (size_t)w->registry.capacity);
    w->registry.forced = 1;
    w->registry.forced_id = (int32_t)slots + 1;
    recipients[w->active_player] = 1;
    assert(ps2_live_world_receive_signal(w, (uint8_t)w->active_player,
                                          recipients, 10.5f, 11.5f, -1, 1) == 1);
    assert(w->registry.objects[slots] == NULL &&
           w->registry.objects[slots + 1] != NULL &&
           w->registry.cursor == cursor);
    w->registry.forced = forced;
    w->registry.forced_id = forced_id;
    slots += 2;
  }
  assert(slots > (size_t)w->registry.count);
  assert(ps2_live_object_manifest_save(w, &saved, &size) == 0);
  assert(size == 32 + slots * 32 + 4);
  assert(memcmp(saved, "A2OM", 4) == 0);
  file = tmpfile();
  assert(file != NULL && fwrite(saved, 1, size, file) == size);
  assert(fflush(file) == 0 && fseek(file, 0, SEEK_SET) == 0);
  disk = malloc(size + 1);
  assert(disk != NULL && fread(disk, 1, size, file) == size);
  assert(fgetc(file) == EOF && fclose(file) == 0);
  assert(ps2_live_object_manifest_verify(w, disk, size) == 0);
  disk[4] = 1;
  {
    uint32_t crc = ps2_save_crc32(disk, size - 4);
    for(unsigned b = 0; b < 4; ++b)
      disk[size - 4 + b] = (uint8_t)(crc >> (b * 8));
  }
  assert(ps2_live_object_manifest_verify(w, disk, size) == -1);
  memcpy(disk, saved, size);

  x = unit->x;
  unit->x = x + 0.25f;
  assert(ps2_live_object_manifest_verify(w, disk, size) == -1);
  unit->x = x;
  state = unit->state;
  unit->state ^= 1u;
  assert(ps2_live_object_manifest_verify(w, disk, size) == -1);
  unit->state = state;
  ps2_object_t *last = w->registry.objects[slots - 1];
  assert(last != NULL);
  float last_x = last->x;
  last->x += 0.125f;
  assert(ps2_live_object_manifest_verify(w, disk, size) == -1);
  last->x = last_x;
  assert(ps2_live_object_manifest_verify(w, disk, size) == 0);
  session->scenario_index = scenario + 1;
  assert(ps2_live_object_manifest_verify(w, disk, size) == -1);
  session->scenario_index = scenario;
  disk[32] ^= 0x80;
  assert(ps2_live_object_manifest_verify(w, disk, size) == -1);
  disk[32] ^= 0x80;
  disk[32 + 16] ^= 1u;
  {
    uint32_t crc = ps2_save_crc32(disk, size - 4);
    for(unsigned b = 0; b < 4; ++b)
      disk[size - 4 + b] = (uint8_t)(crc >> (b * 8));
  }
  assert(ps2_live_object_manifest_verify(w, disk, size) == -1);
  memcpy(disk, saved, size);
  assert(ps2_live_object_manifest_verify(w, disk, size - 1) == -1);
  disk[size] = 0;
  assert(ps2_live_object_manifest_verify(w, disk, size + 1) == -1);
  unit->x = INFINITY;
  {
    uint8_t *unchanged = saved;
    size_t unchanged_size = size;
    assert(ps2_live_object_manifest_save(w, &saved, &size) == -1);
    assert(saved == unchanged && size == unchanged_size);
  }
  unit->x = x;
  assert(ps2_live_object_manifest_verify(w, disk, size) == 0);
  free(saved);
  free(disk);
}

static void check_vitals_save(ps2_live_world_t *w, ps2_campaign_session_t *session) {
  uint8_t *baseline = NULL, *saved = NULL, *disk;
  size_t baseline_size, size;
  ps2_object_t *unit = NULL, *building = NULL;
  int scenario = session->scenario_index;
  float hp, construction;
  FILE *file;

  for(int32_t i = 0; i < w->registry.count; ++i) {
    ps2_object_t *obj = w->registry.objects[i];
    if(obj == NULL || obj->master == NULL)
      continue;
    if(unit == NULL && obj->pool_type != 0x50 &&
       obj->master->damage_count == 0 &&
       obj->state < 3 && obj->hitpoints > 2.0f)
      unit = obj;
    if(building == NULL && obj->pool_type == 0x50 && obj->state == 2 &&
       obj->master->build_time > 2)
      building = obj;
  }
  assert(unit != NULL && building != NULL && unit != building);
  hp = unit->hitpoints;
  construction = building->construction;
  assert(ps2_live_vitals_save(w, &baseline, &baseline_size) == 0);
  size_t slots = (baseline_size - 16 - 32 - 8) / 36;
  assert(slots > (size_t)w->registry.count);
  ps2_object_t *last = w->registry.objects[slots - 1];
  assert(last != NULL);
  float last_construction = last->construction;
  last->construction = NAN;
  uint8_t *invalid = NULL;
  size_t invalid_size = 0;
  assert(ps2_live_vitals_save(w, &invalid, &invalid_size) == -1);
  assert(invalid == NULL);
  last->construction = last_construction;

  building->state = 0;
  building->construction = (float)building->master->build_time / 2.0f;
  unit->hitpoints = hp - 1.0f;
  assert(ps2_live_vitals_save(w, &saved, &size) == 0);
  assert(size == baseline_size && memcmp(saved, "A2HP", 4) == 0);
  file = tmpfile();
  assert(file != NULL && fwrite(saved, 1, size, file) == size);
  assert(fflush(file) == 0 && fseek(file, 0, SEEK_SET) == 0);
  disk = malloc(size + 1);
  assert(disk != NULL && fread(disk, 1, size, file) == size);
  assert(fgetc(file) == EOF && fclose(file) == 0);
  disk[4] = 1;
  {
    uint32_t crc = ps2_save_crc32(disk, size - 4);
    for(unsigned b = 0; b < 4; ++b)
      disk[size - 4 + b] = (uint8_t)(crc >> (b * 8));
  }
  assert(ps2_live_vitals_restore(w, disk, size) == -1);
  memcpy(disk, saved, size);
  unit->hitpoints = hp;
  building->construction = 0.0f;
  assert(ps2_live_vitals_restore(w, disk, size) == 0);
  assert(unit->hitpoints == hp - 1.0f &&
         building->construction == (float)building->master->build_time / 2.0f);
  if(building->master->damage_count != 0 && building->hitpoints > 2.0f) {
    uint8_t *damaged = NULL;
    size_t damaged_size;
    float building_hp = building->hitpoints;
    building->hitpoints = building_hp - 1.0f;
    assert(ps2_live_vitals_save(w, &damaged, &damaged_size) == 0);
    building->hitpoints = building_hp;
    assert(ps2_live_vitals_restore(w, damaged, damaged_size) == -1);
    assert(building->hitpoints == building_hp && unit->hitpoints == hp - 1.0f);
    free(damaged);
  }

  disk[size - 5] ^= 1u;
  assert(ps2_live_vitals_restore(w, disk, size) == -1);
  assert(unit->hitpoints == hp - 1.0f);
  disk[size - 5] ^= 1u;
  {
    uint8_t state = unit->state;
    unit->state = 4;
    assert(ps2_live_vitals_restore(w, disk, size) == -1);
    unit->state = state;
  }
  session->scenario_index = scenario + 1;
  assert(ps2_live_vitals_restore(w, disk, size) == -1);
  session->scenario_index = scenario;
  assert(ps2_live_vitals_restore(w, disk, size - 1) == -1);
  disk[size] = 0;
  assert(ps2_live_vitals_restore(w, disk, size + 1) == -1);
  building->construction = NAN;
  {
    uint8_t *unchanged = saved;
    size_t unchanged_size = size;
    assert(ps2_live_vitals_save(w, &saved, &size) == -1);
    assert(saved == unchanged && size == unchanged_size);
  }
  building->state = 2;
  building->construction = construction;
  unit->hitpoints = hp;
  assert(ps2_live_vitals_restore(w, baseline, baseline_size) == 0);
  free(baseline);
  free(saved);
  free(disk);
}

static void check_rally_save(ps2_live_world_t *w) {
  uint8_t *baseline = NULL, *saved = NULL, *disk, *invalid = NULL;
  size_t baseline_size, size, invalid_size;
  ps2_object_t *building = NULL, *unit = find_mobile_player_unit(w, 1);
  FILE *file;
  assert(unit != NULL);
  for(int32_t id = 0; id < w->registry.capacity; ++id) {
    ps2_object_t *obj = w->registry.objects[id];
    if(obj != NULL && obj->pool_type == 0x50 && obj->state == 2) {
      building = obj;
      break;
    }
  }
  assert(building != NULL);
  assert(ps2_live_rally_save(w, &baseline, &baseline_size) == 0);
  uint8_t original_gate = building->f15B;
  float original_x = building->f15C, original_y = building->f160;
  int16_t original_target = building->f168, original_master = building->f16A;
  building->f15B = 1;
  building->f15C = unit->x;
  building->f160 = unit->y;
  building->f168 = unit->id;
  building->f16A = unit->master->id;
  assert(ps2_live_rally_save(w, &saved, &size) == 0);
  assert(size == baseline_size);
  file = tmpfile();
  assert(file != NULL && fwrite(saved, 1, size, file) == size);
  assert(fflush(file) == 0 && fseek(file, 0, SEEK_SET) == 0);
  disk = malloc(size + 1);
  assert(disk != NULL && fread(disk, 1, size, file) == size);
  assert(fgetc(file) == EOF && fclose(file) == 0);
  building->f15B = original_gate;
  building->f15C = original_x;
  building->f160 = original_y;
  building->f168 = original_target;
  building->f16A = original_master;
  assert(ps2_live_rally_restore(w, disk, size) == 0);
  assert(building->f15B == 1 && building->f15C == unit->x &&
         building->f160 == unit->y && building->f168 == unit->id &&
         building->f16A == unit->master->id);

  size_t manifest_size = (size_t)disk[8] | (size_t)disk[9] << 8 |
                         (size_t)disk[10] << 16 | (size_t)disk[11] << 24;
  size_t first_record = 16 + manifest_size;
  assert(first_record + 20 <= size - 4);
  memset(disk + first_record + 12, 0x7f, 4);
  uint32_t crc = ps2_save_crc32(disk, size - 4);
  for(unsigned b = 0; b < 4; ++b)
    disk[size - 4 + b] = (uint8_t)(crc >> (b * 8));
  assert(ps2_live_rally_restore(w, disk, size) == -1);
  assert(building->f15B == 1 && building->f168 == unit->id);
  memcpy(disk, saved, size);
  building->f15C = NAN;
  assert(ps2_live_rally_save(w, &invalid, &invalid_size) == -1);
  assert(invalid == NULL);
  building->f15C = unit->x;
  unit->x += 0.125f;
  assert(ps2_live_rally_restore(w, disk, size) == -1);
  unit->x -= 0.125f;
  assert(ps2_live_rally_restore(w, disk, size - 1) == -1);
  disk[size] = 0;
  assert(ps2_live_rally_restore(w, disk, size + 1) == -1);
  assert(ps2_live_rally_restore(w, baseline, baseline_size) == 0);
  assert(building->f15B == original_gate && building->f15C == original_x &&
         building->f160 == original_y && building->f168 == original_target &&
         building->f16A == original_master);
  free(baseline);
  free(saved);
  free(disk);
}

static void check_selection_save(ps2_live_world_t *w) {
  uint8_t *baseline = NULL, *saved = NULL, *disk, *invalid = NULL;
  size_t baseline_size, size, invalid_size;
  ps2_object_t *first = find_mobile_player_unit(w, 1), *second = NULL;
  FILE *file;
  assert(first != NULL);
  for(int16_t i = 0; i < w->players[1].objects.count; ++i)
    if(w->players[1].objects.items[i] != first) {
      second = w->players[1].objects.items[i];
      break;
    }
  assert(second != NULL);
  assert(ps2_live_selection_save(w, &baseline, &baseline_size) == 0);
  w->active_player = 1;
  w->selected_count = 2;
  w->selected_ids[0] = first->id;
  w->selected_ids[1] = second->id;
  w->has_last_order = 1;
  w->last_order_x = 12.5f;
  w->last_order_y = 21.25f;
  assert(ps2_live_selection_save(w, &saved, &size) == 0);
  file = tmpfile();
  assert(file != NULL && fwrite(saved, 1, size, file) == size);
  assert(fflush(file) == 0 && fseek(file, 0, SEEK_SET) == 0);
  disk = malloc(size + 1);
  assert(disk != NULL && fread(disk, 1, size, file) == size);
  assert(fgetc(file) == EOF && fclose(file) == 0);
  w->selected_count = 0;
  w->has_last_order = 0;
  w->last_order_x = 0.0f;
  w->last_order_y = 0.0f;
  assert(ps2_live_selection_restore(w, disk, size) == 0);
  assert(w->active_player == 1 && w->selected_count == 2 &&
         w->selected_ids[0] == first->id && w->selected_ids[1] == second->id &&
         w->has_last_order == 1 && w->last_order_x == 12.5f &&
         w->last_order_y == 21.25f);
  w->registry.current_player = 0;
  assert(ps2_live_selection_save(w, &invalid, &invalid_size) == -1);
  assert(invalid == NULL);
  assert(ps2_live_selection_restore(w, disk, size) == 0);
  assert(w->registry.current_player == w->active_player);

  size_t manifest_size = (size_t)disk[8] | (size_t)disk[9] << 8 |
                         (size_t)disk[10] << 16 | (size_t)disk[11] << 24;
  size_t ids = 16 + manifest_size + 16;
  assert(ids + 8 == size - 4);
  memcpy(disk + ids + 4, disk + ids, 4);
  uint32_t crc = ps2_save_crc32(disk, size - 4);
  for(unsigned b = 0; b < 4; ++b)
    disk[size - 4 + b] = (uint8_t)(crc >> (b * 8));
  assert(ps2_live_selection_restore(w, disk, size) == -1);
  assert(w->selected_count == 2 && w->selected_ids[1] == second->id);
  memcpy(disk, saved, size);
  memset(disk + ids, 0xff, 4);
  crc = ps2_save_crc32(disk, size - 4);
  for(unsigned b = 0; b < 4; ++b)
    disk[size - 4 + b] = (uint8_t)(crc >> (b * 8));
  assert(ps2_live_selection_restore(w, disk, size) == -1);
  assert(w->selected_count == 2 && w->selected_ids[0] == first->id);
  memcpy(disk, saved, size);
  w->selected_ids[1] = first->id;
  assert(ps2_live_selection_save(w, &invalid, &invalid_size) == -1);
  assert(invalid == NULL);
  w->selected_ids[1] = second->id;
  first->x += 0.125f;
  assert(ps2_live_selection_restore(w, disk, size) == -1);
  first->x -= 0.125f;
  assert(ps2_live_selection_restore(w, disk, size - 1) == -1);
  disk[size] = 0;
  assert(ps2_live_selection_restore(w, disk, size + 1) == -1);
  assert(ps2_live_selection_restore(w, baseline, baseline_size) == 0);
  free(baseline);
  free(saved);
  free(disk);
}

static void check_visibility_save(ps2_live_world_t *w) {
  uint8_t *saved = NULL, *disk, *packed = NULL;
  size_t size, packed_size;
  ps2_object_t *unit = find_mobile_player_unit(w, 1);
  ps2_visibility_t *v = w->visibility[1];
  ps2_exploration_queue_t *queue = &w->players[1].explored_tiles;
  uint8_t count = v->buffer[0];
  uint32_t plane = w->visibility_tiles[0];
  int32_t explored = v->explored, queued = queue->count;
  ps2_explored_tile_t first = queue->tiles[0];
  FILE *file;

  assert(unit != NULL && queued > 0);
  assert(ps2_live_visibility_save(w, &saved, &size) == 0);
  assert(ps2_live_visibility_save_compact(w, &packed, &packed_size) == 0);
  assert(packed_size < size && memcmp(packed, "A2VZ", 4) == 0);
  printf("visibility section: %zu raw, %zu compact bytes (%zu tiles, %zu players)\n",
         size, packed_size, w->visibility_tile_count, w->registry.player_count);
  assert(memcmp(saved, "A2VS", 4) == 0);
  file = tmpfile();
  assert(file != NULL && fwrite(saved, 1, size, file) == size);
  assert(fflush(file) == 0 && fseek(file, 0, SEEK_SET) == 0);
  disk = malloc(size + 1);
  assert(disk != NULL && fread(disk, 1, size, file) == size);
  assert(fgetc(file) == EOF && fclose(file) == 0);

  {
    uint8_t *explored_save = NULL, *rejected = NULL;
    size_t explored_size, rejected_size, tile = 1;
    while(tile < w->visibility_tile_count && v->buffer[tile] != 0xff)
      ++tile;
    assert(tile < w->visibility_tile_count);
    assert(ps2_func_1384C0(v, (int)(tile % (size_t)v->width),
                            (int)(tile / (size_t)v->width),
                            (int)(tile % (size_t)v->width),
                            (int)(tile / (size_t)v->width), 0) == 1);
    assert(v->buffer[tile] == 0 &&
           (w->visibility_tiles[tile] & v->explored_bit) != 0 &&
           (w->visibility_tiles[tile] & v->visible_bit) == 0);
    assert(ps2_live_visibility_save(w, &explored_save, &explored_size) == 0);
    assert(ps2_live_visibility_restore(w, disk, size) == 0);
    assert(ps2_live_visibility_restore(w, explored_save, explored_size) == 0);
    assert(v->buffer[tile] == 0 && v->explored == explored + 1);
    assert(ps2_live_visibility_restore(w, disk, size) == 0);
    free(explored_save);

    v->buffer[0] ^= 0x40;
    assert(ps2_live_visibility_save(w, &rejected, &rejected_size) == -1);
    v->buffer[0] ^= 0x40;
    assert(rejected == NULL);
    ++v->explored;
    assert(ps2_live_visibility_save(w, &rejected, &rejected_size) == -1);
    --v->explored;
    assert(rejected == NULL);
  }

  v->buffer[0] ^= 0x40;
  w->visibility_tiles[0] ^= 0x4000;
  v->explored = 0;
  queue->tiles[0].x ^= 1;
  assert(ps2_live_visibility_restore(w, disk, size) == 0);
  assert(v->buffer[0] == count && w->visibility_tiles[0] == plane);
  assert(v->explored == explored && queue->count == queued);
  assert(queue->tiles[0].x == first.x && queue->tiles[0].y == first.y);
  v->buffer[0] ^= 0x40;
  assert(ps2_live_visibility_restore_compact(w, packed, packed_size) == 0);
  assert(v->buffer[0] == count && queue->tiles[0].x == first.x);
  packed[packed_size - 5] ^= 1u;
  assert(ps2_live_visibility_restore_compact(w, packed, packed_size) == -1);
  assert(v->buffer[0] == count && queue->count == queued);
  packed[packed_size - 5] ^= 1u;
  {
    uint8_t raw_size_byte = packed[8];
    packed[8] ^= 1u;
    {
      uint32_t crc = ps2_save_crc32(packed, packed_size - 4);
      for(unsigned b = 0; b < 4; ++b)
        packed[packed_size - 4 + b] = (uint8_t)(crc >> (b * 8));
    }
    assert(ps2_live_visibility_restore_compact(w, packed, packed_size) == -1);
    assert(v->buffer[0] == count && queue->count == queued);
    packed[8] = raw_size_byte;
    {
      uint32_t crc = ps2_save_crc32(packed, packed_size - 4);
      for(unsigned b = 0; b < 4; ++b)
        packed[packed_size - 4 + b] = (uint8_t)(crc >> (b * 8));
    }
  }
  assert(ps2_live_visibility_restore_compact(w, packed, packed_size - 1) == -1);
  assert(ps2_live_visibility_restore_compact(w, packed, packed_size) == 0);

  disk[size - 5] ^= 1u;
  assert(ps2_live_visibility_restore(w, disk, size) == -1);
  assert(v->buffer[0] == count && queue->count == queued);
  disk[size - 5] ^= 1u;
  {
    size_t manifest_size = (size_t)disk[28] | (size_t)disk[29] << 8 |
                           (size_t)disk[30] << 16 | (size_t)disk[31] << 24;
    size_t player_meta = 32 + manifest_size + w->visibility_tile_count * 4;
    size_t player_counts = player_meta + 88;
    uint8_t original = disk[player_counts];
    disk[player_counts] = original == 0xff ? 1 : 0xff;
    uint32_t crc = ps2_save_crc32(disk, size - 4);
    for(unsigned b = 0; b < 4; ++b)
      disk[size - 4 + b] = (uint8_t)(crc >> (b * 8));
    assert(ps2_live_visibility_restore(w, disk, size) == -1);
    assert(v->buffer[0] == count && w->visibility_tiles[0] == plane);
    assert(v->explored == explored && queue->count == queued);
    memcpy(disk, saved, size);
    disk[32 + manifest_size + 2] ^= 1u;
    crc = ps2_save_crc32(disk, size - 4);
    for(unsigned b = 0; b < 4; ++b)
      disk[size - 4 + b] = (uint8_t)(crc >> (b * 8));
    assert(ps2_live_visibility_restore(w, disk, size) == -1);
    assert(v->buffer[0] == count && w->visibility_tiles[0] == plane);
    assert(v->explored == explored && queue->count == queued);
    memcpy(disk, saved, size);
    disk[player_meta] ^= 1u;
    crc = ps2_save_crc32(disk, size - 4);
    for(unsigned b = 0; b < 4; ++b)
      disk[size - 4 + b] = (uint8_t)(crc >> (b * 8));
    assert(ps2_live_visibility_restore(w, disk, size) == -1);
    assert(v->buffer[0] == count && w->visibility_tiles[0] == plane);
    assert(v->explored == explored && queue->count == queued);
    memcpy(disk, saved, size);
  }
  {
    size_t manifest_size = (size_t)disk[28] | (size_t)disk[29] << 8 |
                           (size_t)disk[30] << 16 | (size_t)disk[31] << 24;
    size_t player_meta = 32 + manifest_size + w->visibility_tile_count * 4;
    disk[player_meta + 12] = 0xff;
    disk[player_meta + 13] = 0xff;
    disk[player_meta + 14] = 0xff;
    disk[player_meta + 15] = 0x7f;
    {
      uint32_t crc = ps2_save_crc32(disk, size - 4);
      for(unsigned b = 0; b < 4; ++b)
        disk[size - 4 + b] = (uint8_t)(crc >> (b * 8));
    }
    assert(ps2_live_visibility_restore(w, disk, size) == -1);
    assert(v->buffer[0] == count && queue->count == queued);
    memcpy(disk, saved, size);
  }
  w->diplomacy[1][2] ^= 1u;
  assert(ps2_live_visibility_restore(w, disk, size) == -1);
  w->diplomacy[1][2] ^= 1u;
  unit->x += 0.125f;
  assert(ps2_live_visibility_restore(w, disk, size) == -1);
  unit->x -= 0.125f;
  assert(ps2_live_visibility_restore(w, disk, size - 1) == -1);
  disk[size] = 0;
  assert(ps2_live_visibility_restore(w, disk, size + 1) == -1);
  assert(ps2_live_visibility_restore(w, disk, size) == 0);
  free(saved);
  free(disk);
  free(packed);
}

static void check_index_save(ps2_live_world_t *w) {
  uint8_t *saved = NULL, *disk;
  size_t size, p = 0, c = 0, rec_offset;
  ps2_object_index_record_t *record;
  int32_t count, id;
  uint32_t data;
  FILE *file;
  for(; p < w->registry.player_count; ++p) {
    for(c = 0; c < PS2_LIVE_INDEX_CATEGORIES; ++c)
      if(w->player_index_counts[p][c] > 0 &&
         w->player_index_counts[p][c] < PS2_LIVE_INDEX_CAPACITY)
        break;
    if(c < PS2_LIVE_INDEX_CATEGORIES)
      break;
  }
  assert(p < w->registry.player_count);
  record = w->player_index_records[p][c];
  assert(record != NULL);
  count = w->player_index_counts[p][c];
  assert(w->player_index_capacities[p][c] >= (size_t)count &&
         w->player_index_capacities[p][c] < PS2_LIVE_INDEX_CAPACITY);
  id = record[0].id;
  data = record[0].data;
  assert(ps2_live_index_save(w, &saved, &size) == 0);
  file = tmpfile();
  assert(file != NULL && fwrite(saved, 1, size, file) == size);
  assert(fflush(file) == 0 && fseek(file, 0, SEEK_SET) == 0);
  disk = malloc(size + 1);
  assert(disk != NULL && fread(disk, 1, size, file) == size);
  assert(fgetc(file) == EOF && fclose(file) == 0);

  record[0].data ^= 0x7fu;
  w->player_index_counts[p][c] = 0;
  assert(ps2_live_index_restore(w, disk, size) == 0);
  assert(w->player_index_counts[p][c] == count &&
         record[0].id == id && record[0].data == data);
  {
    int32_t enabled = w->player_index[p].enabled;
    size_t capacity = w->player_index_capacities[p][c];
    w->player_index_records[p][c] = NULL;
    w->player_index_capacities[p][c] = 0;
    w->player_index_counts[p][c] = 0;
    w->player_index[p].enabled = 0;
    assert(ps2_live_index_restore(w, disk, size) == 0);
    assert(w->player_index_records[p][c] != NULL &&
           w->player_index_records[p][c] != record &&
           w->player_index_capacities[p][c] >= (size_t)count &&
           w->player_index_capacities[p][c] < PS2_LIVE_INDEX_CAPACITY &&
           w->player_index_records[p][c][0].id == id &&
           w->player_index_counts[p][c] == count &&
           w->player_index[p].enabled == enabled);
    free(w->player_index_records[p][c]);
    w->player_index_records[p][c] = record;
    w->player_index_capacities[p][c] = capacity;
  }
  ps2_object_t *unit = find_mobile_player_unit(w, 1);
  assert(unit != NULL);
  if((size_t)count >= w->player_index_capacities[p][c]) {
    size_t capacity = (size_t)count + 1;
    record = realloc(record, capacity * sizeof(*record));
    assert(record != NULL);
    w->player_index_records[p][c] = record;
    w->player_index_capacities[p][c] = capacity;
  }
  assert(ps2_func_328230(&w->player_index[p], &w->registry,
                         unit->id, (int32_t)c) == 1);
  assert(w->player_index_counts[p][c] == count + 1);
  assert(ps2_live_index_restore(w, disk, size) == 0);
  assert(w->player_index_counts[p][c] == count);

  rec_offset = 16 + ((size_t)saved[8] | (size_t)saved[9] << 8 |
                     (size_t)saved[10] << 16 | (size_t)saved[11] << 24);
  for(size_t player = 0; player <= p; ++player) {
    rec_offset += 4;
    for(size_t category = 0;
        category < (player == p ? c : PS2_LIVE_INDEX_CATEGORIES); ++category)
      rec_offset += 4 + (size_t)w->player_index_counts[player][category] * 8;
  }
  rec_offset += 4;
  assert(rec_offset + 8 < size);
  disk[rec_offset] = 0xff;
  disk[rec_offset + 1] = 0xff;
  disk[rec_offset + 2] = 0xff;
  disk[rec_offset + 3] = 0x7f;
  uint32_t crc = ps2_save_crc32(disk, size - 4);
  for(unsigned b = 0; b < 4; ++b)
    disk[size - 4 + b] = (uint8_t)(crc >> (b * 8));
  assert(ps2_live_index_restore(w, disk, size) == -1);
  assert(w->player_index_counts[p][c] == count &&
         record[0].id == id && record[0].data == data);
  memcpy(disk, saved, size);
  disk[rec_offset - 4] = 0xff;
  disk[rec_offset - 3] = 0xff;
  crc = ps2_save_crc32(disk, size - 4);
  for(unsigned b = 0; b < 4; ++b)
    disk[size - 4 + b] = (uint8_t)(crc >> (b * 8));
  assert(ps2_live_index_restore(w, disk, size) == -1);
  assert(w->player_index_counts[p][c] == count &&
         record[0].id == id && record[0].data == data);
  memcpy(disk, saved, size);
  unit->x += 0.125f;
  assert(ps2_live_index_restore(w, disk, size) == -1);
  unit->x -= 0.125f;
  assert(w->player_index_counts[p][c] == count);
  assert(ps2_live_index_restore(w, disk, size - 1) == -1);
  disk[size] = 0;
  assert(ps2_live_index_restore(w, disk, size + 1) == -1);
  assert(ps2_live_index_restore(w, disk, size) == 0);
  free(disk);
  free(saved);
}

static void check_player_lists_save(ps2_live_world_t *w) {
  uint8_t *saved = NULL, *disk, *rejected = NULL;
  size_t size, rejected_size, p = 0, kind = 0;
  ps2_object_list_t *list = NULL;
  FILE *file;
  for(; p < w->registry.player_count && list == NULL; ++p) {
    ps2_object_list_t *choices[] = {&w->players[p].objects,
                                   &w->players[p].flag1_objects,
                                   &w->players[p].flag4_objects};
    for(kind = 0; kind < 3; ++kind)
      if(choices[kind]->count >= 2) {
        list = choices[kind];
        break;
      }
  }
  assert(list != NULL);
  --p;
  assert(ps2_live_player_lists_save(w, &saved, &size) == 0);
  file = tmpfile();
  assert(file != NULL && fwrite(saved, 1, size, file) == size);
  assert(fflush(file) == 0 && fseek(file, 0, SEEK_SET) == 0);
  disk = malloc(size + 1);
  assert(disk != NULL && fread(disk, 1, size, file) == size);
  assert(fgetc(file) == EOF && fclose(file) == 0);

  ps2_object_t *first = list->items[0], *second = list->items[1];
  uint8_t frozen = list->frozen;
  list->items[0] = second;
  list->items[1] = first;
  first->player_index = 1;
  second->player_index = 0;
  list->frozen = 1;
  assert(ps2_live_player_lists_restore(w, disk, size) == 0);
  assert(list->items[0] == first && list->items[1] == second &&
         first->player_index == 0 && second->player_index == 1 &&
         list->frozen == frozen);

  size_t offset = 16 + ((size_t)saved[8] | (size_t)saved[9] << 8 |
                        (size_t)saved[10] << 16 | (size_t)saved[11] << 24);
  for(size_t player = 0; player <= p; ++player) {
    const ps2_object_list_t *choices[] = {&w->players[player].objects,
                                         &w->players[player].flag1_objects,
                                         &w->players[player].flag4_objects};
    for(size_t k = 0; k < (player == p ? kind : 3); ++k)
      offset += 8 + (size_t)choices[k]->count * 4;
  }
  offset += 8;
  assert(offset + 8 < size);
  memcpy(disk + offset + 4, disk + offset, 4);
  uint32_t crc = ps2_save_crc32(disk, size - 4);
  for(unsigned b = 0; b < 4; ++b)
    disk[size - 4 + b] = (uint8_t)(crc >> (b * 8));
  assert(ps2_live_player_lists_restore(w, disk, size) == -1);
  assert(list->items[0] == first && list->items[1] == second &&
         first->player_index == 0 && second->player_index == 1);
  memcpy(disk, saved, size);
  memset(disk + offset, 0xff, 4);
  crc = ps2_save_crc32(disk, size - 4);
  for(unsigned b = 0; b < 4; ++b)
    disk[size - 4 + b] = (uint8_t)(crc >> (b * 8));
  assert(ps2_live_player_lists_restore(w, disk, size) == -1);
  assert(list->items[0] == first && list->items[1] == second);
  memcpy(disk, saved, size);
  disk[offset - 8] = 0xff;
  disk[offset - 7] = 0xff;
  crc = ps2_save_crc32(disk, size - 4);
  for(unsigned b = 0; b < 4; ++b)
    disk[size - 4 + b] = (uint8_t)(crc >> (b * 8));
  assert(ps2_live_player_lists_restore(w, disk, size) == -1);
  assert(list->items[0] == first && list->items[1] == second);
  memcpy(disk, saved, size);
  --list->count;
  assert(ps2_live_player_lists_save(w, &rejected, &rejected_size) == -1);
  assert(rejected == NULL);
  ++list->count;
  list->items[0] = NULL;
  assert(ps2_live_player_lists_save(w, &rejected, &rejected_size) == -1);
  assert(rejected == NULL);
  list->items[0] = first;
  first->x += 0.125f;
  assert(ps2_live_player_lists_restore(w, disk, size) == -1);
  first->x -= 0.125f;
  assert(ps2_live_player_lists_restore(w, disk, size - 1) == -1);
  disk[size] = 0;
  assert(ps2_live_player_lists_restore(w, disk, size + 1) == -1);
  assert(ps2_live_player_lists_restore(w, disk, size) == 0);
  free(disk);
  free(saved);
}

static void check_clock_save(ps2_live_world_t *w, ps2_campaign_session_t *session) {
  uint8_t *baseline = NULL, *saved = NULL, *disk;
  size_t baseline_size, size;
  int scenario = session->scenario_index;
  FILE *file;

  assert(ps2_live_clock_save(w, &baseline, &baseline_size) == 0);
  w->world_time_ms = 123456u;
  w->tick_count = 234u;
  w->trigger_accum_ms = 99u;
  w->ai_scan_accum_ms = 499u;
  w->instruction_timer_ms = 345u;
  w->sound_view.world_random = 100u;
  w->registry.ai_active_player = 2;
  w->registry.step_ms = 16;
  w->registry.ai_player_time[1] = 4321u;
  ps2_func_119858(0xdeadbeefu);
  assert(ps2_live_clock_save(w, &saved, &size) == 0);
  assert(size == baseline_size && size == 28 + (9 + w->registry.player_count) * 4 + 4);
  assert(memcmp(saved, "A2CK", 4) == 0);
  file = tmpfile();
  assert(file != NULL && fwrite(saved, 1, size, file) == size);
  assert(fflush(file) == 0 && fseek(file, 0, SEEK_SET) == 0);
  disk = malloc(size + 1);
  assert(disk != NULL && fread(disk, 1, size, file) == size);
  assert(fgetc(file) == EOF && fclose(file) == 0);

  w->world_time_ms = 3u;
  w->registry.ai_player_time[1] = 0u;
  w->ai_scan_accum_ms = 0u;
  ps2_func_119858(7u);
  assert(ps2_live_clock_restore(w, disk, size) == 0);
  assert(w->world_time_ms == 123456u && w->tick_count == 234u);
  assert(w->registry.timestamp == 123456u &&
         w->derived_motion_view.world_timestamp == 123456u &&
         w->effect_world_view.timestamp == 123456u);
  assert(w->registry.ai_player_time[1] == 4321u && w->ai_scan_accum_ms == 499u);
  assert(w->effect_emission_view.game_world_random == 100 &&
         ps2_random_get_state() == 0xdeadbeefu);

  disk[28] ^= 1u;
  assert(ps2_live_clock_restore(w, disk, size) == -1);
  assert(w->world_time_ms == 123456u && ps2_random_get_state() == 0xdeadbeefu);
  disk[28] ^= 1u;
  disk[56] = 255u;
  {
    uint32_t crc = ps2_save_crc32(disk, size - 4);
    for(unsigned b = 0; b < 4; ++b)
      disk[size - 4 + b] = (uint8_t)(crc >> (b * 8));
  }
  assert(ps2_live_clock_restore(w, disk, size) == -1);
  assert(w->world_time_ms == 123456u && ps2_random_get_state() == 0xdeadbeefu);
  memcpy(disk, saved, size);
  session->scenario_index = scenario + 1;
  assert(ps2_live_clock_restore(w, disk, size) == -1);
  session->scenario_index = scenario;
  assert(ps2_live_clock_restore(w, disk, size - 1) == -1);
  disk[size] = 0;
  assert(ps2_live_clock_restore(w, disk, size + 1) == -1);
  w->ai_scan_accum_ms = 500u;
  {
    uint8_t *unchanged = saved;
    size_t unchanged_size = size;
    assert(ps2_live_clock_save(w, &saved, &size) == -1);
    assert(saved == unchanged && size == unchanged_size);
  }
  w->ai_scan_accum_ms = 499u;
  assert(ps2_live_clock_restore(w, baseline, baseline_size) == 0);
  free(baseline);
  free(saved);
  free(disk);
}

static void check_ui_save(ps2_live_world_t *w, ps2_campaign_session_t *session) {
  uint8_t *baseline = NULL, *saved = NULL, *disk;
  size_t baseline_size, size;
  int scenario = session->scenario_index;
  FILE *file;

  assert(ps2_live_ui_save(w, &baseline, &baseline_size) == 0);
  strcpy(w->instruction_text, "William Wallace: mission");
  strcpy(w->instruction_extra[0], "Objective 2");
  strcpy(w->instruction_extra[1], "Objective 3");
  strcpy(w->chat_text, "Mensaje \xe0 prueba");
  w->outcome = 1;
  w->has_pending_cam = 1;
  w->pending_cam_x = 15.5f;
  w->pending_cam_y = 32.25f;
  for(int i = 0; i < PS2_LIVE_MESSAGE_CAPACITY + 4; ++i) {
    char text[32];
    snprintf(text, sizeof text, "History %d", i);
    assert(ps2_live_world_record_message(w, text) == 0);
  }
  assert(w->message_count == PS2_LIVE_MESSAGE_CAPACITY);
  assert(strcmp(ps2_live_world_message(w, 0), "History 4") == 0);
  assert(ps2_live_ui_save(w, &saved, &size) == 0);
  assert(size > baseline_size && memcmp(saved, "A2UI", 4) == 0);
  file = tmpfile();
  assert(file != NULL && fwrite(saved, 1, size, file) == size);
  assert(fflush(file) == 0 && fseek(file, 0, SEEK_SET) == 0);
  disk = malloc(size + 1);
  assert(disk != NULL && fread(disk, 1, size, file) == size);
  assert(fgetc(file) == EOF && fclose(file) == 0);

  strcpy(w->instruction_text, "Changed");
  w->message_count = 0;
  w->outcome = 0;
  w->pending_cam_x = 0.0f;
  assert(ps2_live_ui_restore(w, disk, size) == 0);
  assert(strcmp(w->instruction_text, "William Wallace: mission") == 0);
  assert(strcmp(w->chat_text, "Mensaje \xe0 prueba") == 0);
  assert(strcmp(w->instruction_extra[1], "Objective 3") == 0);
  assert(w->message_start == 0 && w->message_count == PS2_LIVE_MESSAGE_CAPACITY);
  assert(strcmp(ps2_live_world_message(w, 0), "History 4") == 0);
  assert(strcmp(ps2_live_world_message(w, 50), "History 54") == 0);
  assert(w->outcome == 1 && w->has_pending_cam == 1 &&
         w->pending_cam_x == 15.5f && w->pending_cam_y == 32.25f);

  disk[size - 5] ^= 1u;
  assert(ps2_live_ui_restore(w, disk, size) == -1);
  assert(w->message_count == 51 && w->outcome == 1);
  disk[size - 5] ^= 1u;
  {
    uint32_t first_length = (uint32_t)disk[44] | (uint32_t)disk[45] << 8 |
                            (uint32_t)disk[46] << 16 | (uint32_t)disk[47] << 24;
    disk[48 + first_length - 1] = '!';
    uint32_t crc = ps2_save_crc32(disk, size - 4);
    for(unsigned b = 0; b < 4; ++b)
      disk[size - 4 + b] = (uint8_t)(crc >> (8 * b));
    assert(ps2_live_ui_restore(w, disk, size) == -1);
    assert(strcmp(w->instruction_text, "William Wallace: mission") == 0);
    memcpy(disk, saved, size);
  }
  session->scenario_index = scenario + 1;
  assert(ps2_live_ui_restore(w, disk, size) == -1);
  session->scenario_index = scenario;
  assert(ps2_live_ui_restore(w, disk, size - 1) == -1);
  disk[size] = 0;
  assert(ps2_live_ui_restore(w, disk, size + 1) == -1);
  memset(w->chat_text, 'x', sizeof w->chat_text);
  {
    uint8_t *unchanged = saved;
    size_t unchanged_size = size;
    assert(ps2_live_ui_save(w, &saved, &size) == -1);
    assert(saved == unchanged && size == unchanged_size);
  }
  assert(ps2_live_ui_restore(w, baseline, baseline_size) == 0);
  free(baseline);
  free(saved);
  free(disk);
}

static void check_score_table(void) {
  static float a1[200], a2[200];
  ps2_score_t score;
  ps2_score_attrs_t attrs;
  int keyed = 0;

  ps2_score_init(&score);
  for (int i = 0; i < PS2_SCORE_ENTRY_COUNT; ++i)
    keyed += score.entries[i].key >= 0;
  assert(keyed == PS2_SCORE_ENTRY_COUNT && score.entries[55].key == 7 &&
         score.entries[55].points_per == 10 && score.entries[34].type == 7);
  memset(&attrs, 0, sizeof attrs);
  attrs.rows[1] = a1;
  attrs.rows[2] = a2;
  attrs.counts[1] = attrs.counts[2] = 200;
  attrs.player_count = 3;
  a1[170] = 52.0f;  /* military: 52 / 5 */
  a1[0] = 105.0f;   /* food: 105 / 10 */
  a1[175] = 95.0f;  /* key 9: (95 - 30) / 10 */
  a1[171] = 30.0f;
  a1[22] = 40.0f;   /* exploration: 40% * 10 */
  a1[40] = 3.0f;
  a2[40] = 5.0f;
  a1[37] = 7.0f;
  ps2_score_update(&score, &attrs, 1);
  assert(ps2_score_category(&score, 0) == 10);
  assert(ps2_score_category(&score, 1) == 16);
  assert(ps2_score_category(&score, 3) == 400);
  assert(ps2_score_total(&score) == 426 &&
         ps2_score_category(&score, PS2_SCORE_ALL_CATEGORIES) == 426);
  assert(ps2_score_value(&score, 9) == 95 && ps2_score_value(&score, 32) == 30 &&
         ps2_score_value(&score, 3) == 3 && ps2_score_military(&score) == 52);
  assert(score.entries[22].type == 3 && score.entries[22].div == 5); /* best other player's value */
  a1[37] = 4.0f;
  a1[170] = -10.0f;
  ps2_score_update(&score, &attrs, 1);
  assert(ps2_score_value(&score, 5) == 7); /* type 4 keeps the maximum */
  assert(ps2_score_category(&score, 0) == 0 && ps2_score_total(&score) == 416);
}

/* The first of a team wins a tie: only the strictly better comes after. */
static void check_score_team_tie(void) {
  ps2_score_summary_t *s = calloc(1, sizeof *s);
  assert(s != NULL);
  s->player_count = 4;
  for (int p = 1; p < 4; ++p) {
    ps2_score_init(&s->score[p]);
    s->present[p] = 1;
    s->team[p] = p == 1 ? 3 : 2;
    for (int i = 0; i < PS2_SCORE_ENTRY_COUNT; ++i)
      if (s->score[p].entries[i].key == 31)
        s->score[p].entries[i].value_a = 50.0f;
  }
  assert(ps2_score_military(&s->score[2]) == 50);
  assert(ps2_score_team_best(s, 1) && ps2_score_team_best(s, 2) && !ps2_score_team_best(s, 3));
  for (int i = 0; i < PS2_SCORE_ENTRY_COUNT; ++i)
    if (s->score[3].entries[i].key == 31)
      s->score[3].entries[i].value_a = 51.0f;
  assert(!ps2_score_team_best(s, 2) && ps2_score_team_best(s, 3));
  free(s);
}

static void check_score_history(void) {
  ps2_score_history_t history = {0};
  ps2_event_t *head = NULL;
  uint32_t time = 3600000;
  ps2_event_view_t events = {&head, history.events, PS2_EVENT_POOL_COUNT,
                              &history.count, &time};
  ps2_score_summary_t sm = {0};
  int bands[PS2_SCORE_MAX_PLAYERS][2];
  for (int s = 0; s < 29; ++s)
    ps2_score_history_second(&history, head, 12.9f, 7.1f);
  assert(history.count == 0);
  ps2_score_history_second(&history, head, 12.9f, 7.1f);
  assert(history.count == 1 && history.samples[0].civilian == 12 &&
         history.samples[0].military == 7);
  for (int i = 1; i < 120; ++i)
    for (int s = 0; s < 30; ++s)
      ps2_score_history_second(&history, head, (float)i, (float)(i + 1));
  assert(history.count == 120 && history.interval == 30);
  assert(ps2_func_27B700(&events, 1, 0, 0, 0) == 1 && head->gate == 120);
  for (int s = 0; s < 30; ++s)
    ps2_score_history_second(&history, head, 200, 201);
  assert(history.count == 61 && history.interval == 60 &&
         history.samples[0].civilian == 12 && history.samples[1].civilian == 2 &&
         history.samples[59].civilian == 118 && history.samples[60].civilian == 200);
  assert(head->gate == 60 && head->timestamp == time);
  for (int s = 0; s < 59; ++s)
    ps2_score_history_second(&history, head, -10, 2);
  assert(history.count == 61);
  ps2_score_history_second(&history, head, -10, 2);
  assert(history.count == 62 && history.samples[61].civilian == 0 &&
         history.samples[61].military == 0);
  sm.player_count = 3;
  sm.history[1].count = sm.history[2].count = 2;
  sm.history[1].samples[0] = (ps2_score_sample_t){10, 10};
  sm.history[2].samples[0] = (ps2_score_sample_t){30, 50};
  sm.history[2].samples[1] = (ps2_score_sample_t){100, 0};
  ps2_score_timeline_heights(&sm, 0, 253, bands);
  assert(bands[1][0] == 50 && bands[1][1] == 25 &&
         bands[2][0] == 203 && bands[2][1] == 76);
  ps2_score_timeline_heights(&sm, 1, 253, bands);
  assert(bands[1][0] == 0 && bands[2][0] == 253 && bands[2][1] == 253);
  sm.history[1].samples[1] = (ps2_score_sample_t){1, 0};
  ps2_score_timeline_heights(&sm, 1, 253, bands);
  assert(bands[1][0] == 2 && bands[2][0] == 251);
  assert(ps2_score_timeline_interpolate(0, 100, 10, 5) == 0);
  assert(ps2_score_timeline_interpolate(50, 0, 10, 5) == 26);
  assert(ps2_score_timeline_interpolate(1, 1, 1, 0) == 2);
  assert(ps2_score_timeline_interpolate(50, 100, 10, 10) == 100);
}

static void check_game_status(ps2_live_world_t *w, ps2_campaign_session_t *session) {
  const int n = (int)w->registry.player_count, active = w->active_player;
  const uint8_t saved_f0008 = session->world->scenario.f0008;
  ps2_score_summary_t summary;
  uint8_t saved_c58[PS2_SCN_MAX_PLAYERS];
  int p, partner = -1;

  for (int i = 0; i < 60; ++i)
    assert(ps2_live_world_tick(w, 50) >= 0);
  assert(w->players[active].fBA6 == 0 && w->outcome == 0 && !w->game_over);
  {
    float civilian = w->players[active].resources[37];
    float military = w->players[active].resources[40];
    ps2_score_history_t *h = &w->score_history[active];
    memset(h, 0, sizeof *h);
    w->score_event_head[active] = NULL;
    h->seconds = 29;
    w->players[active].resources[37] = 7.75f;
    w->players[active].resources[40] = 4.5f;
    ps2_live_world_update_status(w, 1000);
    assert(h->count == 1 && h->samples[0].civilian == 7 &&
           h->samples[0].military == 4);
    w->players[active].resources[37] = civilian;
    w->players[active].resources[40] = military;
    ps2_event_view_t events = {&w->score_event_head[active], h->events,
        PS2_EVENT_POOL_COUNT, &h->count, &w->world_time_ms};
    assert(ps2_func_27B700(&events, 0, 0, 0, 0) == 1);
    assert(ps2_func_27B700(&events, 1, 0, 0, 0) == 1);
  }

  /* 301A90 effect 13: scenarios award several allies in one trigger, and also
   * slots that have no player. Later awards must not undo earlier ones. */
  {
    ps2_scn_triggers_t saved = session->world->triggers;
    ps2_scn_effect_t awards[3] = {{.type = 13}, {.type = 13}, {.type = 13}};
    ps2_scn_trigger_t victory = {.enabled = 1, .effect_count = 3, .effects = awards};
    assert(n >= 3 && n < PS2_SCN_MAX_PLAYERS);
    awards[0].param[7] = active;
    awards[1].param[7] = active == 1 ? 2 : 1;
    awards[2].param[7] = n;
    session->world->triggers = (ps2_scn_triggers_t){.count = 1, .triggers = &victory};
    assert(ps2_triggers_init(w) == 0 && ps2_triggers_tick(w, 250) >= 0);
    ps2_live_world_update_status(w, 0);
    assert(w->outcome == 1 && w->players[active].fBA6 == 1 &&
           w->players[awards[1].param[7]].fBA6 == 1);
    for (p = 1; p < n; ++p)
      if (p != active && p != awards[1].param[7])
        assert(w->players[p].fBA6 == 2);
    session->world->triggers = saved;
    assert(ps2_triggers_init(w) == 0);
    for (p = 0; p < PS2_SCN_MAX_PLAYERS; ++p)
      w->players[p].fBA6 = 0;
    w->game_over = 0;
    w->outcome = 0;
  }

  /* 204AF0: allied-victory partners win with the declarer. */
  for (p = 1; p < n; ++p)
    if (p != active && w->players[p].resources != NULL) {
      partner = p;
      break;
    }
  assert(partner > 0);
  for (p = 0; p < PS2_SCN_MAX_PLAYERS; ++p) {
    saved_c58[p] = session->world->player[p].fC58;
    session->world->player[p].fC58 = 0;
  }
  session->world->player[active].fC58 = 1;
  session->world->player[partner].fC58 = 1;
  w->diplomacy[active][partner] = w->diplomacy[partner][active] = 0;
  ps2_live_world_declare_victory(w, active);
  assert(w->players[active].fBA6 == 1 && w->players[partner].fBA6 == 1 &&
         w->outcome == 1);
  for (p = 1; p < n; ++p)
    if (p != active && p != partner)
      assert(w->players[p].fBA6 == 2);
  ps2_live_world_update_status(w, 0);
  assert(w->game_over == 1);
  ps2_live_world_score_summary(w, &summary);
  assert(summary.valid && summary.player_count == n &&
         summary.status[active] == 1 && summary.elapsed_ms == w->world_time_ms);
  assert(summary.history[active].count == 1 &&
         summary.history[active].samples[0].civilian == 7 &&
         summary.history[active].events[0].kind == 1 &&
         summary.history[active].events[1].kind == 0 &&
         summary.history[active].events[1].next == NULL);
  w->score_history[active].samples[0].civilian = 100;
  assert(summary.history[active].samples[0].civilian == 7);
  for (p = 0; p < PS2_SCN_MAX_PLAYERS; ++p)
    session->world->player[p].fC58 = saved_c58[p];

  /* 2DD3F0 defeat + 3319E0 conquest: the last player standing wins. */
  for (p = 0; p < PS2_SCN_MAX_PLAYERS; ++p)
    w->players[p].fBA6 = 0;
  w->game_over = 0;
  w->outcome = 0;
  for (p = 1; p < n; ++p) {
    if (p == active)
      continue;
    for (int16_t i = 0; i < w->players[p].objects.count; ++i)
      if (w->players[p].objects.items[i] != NULL)
        w->players[p].objects.items[i]->state = 3;
  }
  session->world->scenario.f0008 = 1;
  ps2_live_world_update_status(w, 1000);
  for (p = 1; p < n; ++p)
    if (p != active && w->players[p].resources != NULL)
      assert(w->players[p].fBA6 == 2);
  assert(w->players[active].fBA6 == 1 && w->outcome == 1 && w->game_over);
  session->world->scenario.f0008 = saved_f0008;

  /* The active player losing every unit ends the game in defeat. */
  for (p = 0; p < PS2_SCN_MAX_PLAYERS; ++p)
    w->players[p].fBA6 = 0;
  w->game_over = 0;
  w->outcome = 0;
  for (int16_t i = 0; i < w->players[active].objects.count; ++i)
    if (w->players[active].objects.items[i] != NULL)
      w->players[active].objects.items[i]->state = 3;
  ps2_live_world_update_status(w, 1000);
  assert(w->players[active].fBA6 == 2 && w->outcome == -1);
}

/* Missions with a single player have nobody to defeat: only their triggers may
 * end them, not a conquest over slots that have no player. */
static void check_single_player_missions(ps2_campaign_record_t *wallace,
                                         const ps2_los_tables_t *los,
                                         const char *elf_path) {
  for (int index = 1; index <= 2; ++index) {
    char msg[128];
    ps2_campaign_session_t *session =
        ps2_campaign_session_load(wallace, index, los, msg, sizeof msg);
    ps2_live_world_t *w;
    assert(session != NULL && session->world->player_count == 2);
    w = ps2_live_world_create_consuming(session, elf_path);
    assert(w != NULL && w->registry.player_count == 2);
    for (int i = 0; i < 300; ++i)
      assert(ps2_live_world_tick(w, 100) >= 0);
    assert(w->outcome == 0 && !w->game_over && w->players[1].fBA6 == 0);
    ps2_live_world_release(w);
    ps2_campaign_session_release(session);
  }
}

static void run_ticks(ps2_live_world_t *w, int count) {
  for (int i = 0; i < count; ++i)
    assert(ps2_live_world_tick(w, 100) >= 0);
}

/* Walks a scout across the gate from south to north. Returns 1 when it used
 * the gate itself, 0 when it arrived by another way or stayed outside. */
static int cross_gate(ps2_live_world_t *w, const ps2_object_t *gate) {
  float x = gate->x, y = gate->y;
  int through = 0;
  ps2_object_t *scout =
      ps2_live_world_spawn_unit(w, w->active_player, 83, x, y - 3.0f, 0.0f, 2);
  assert(scout != NULL);
  ps2_live_world_select(w, scout, 0);
  (void)ps2_live_world_order(w, NULL, x, y + 3.0f);
  for (int i = 0; i < 1500 && scout->y < y + 2.0f; ++i) {
    /* The battle at the gate would make a villager run from it. */
    for (int k = 0; k < w->registry.capacity; ++k) {
      ps2_object_t *o = w->registry.objects[k];
      if (o != NULL && o->master != NULL && o->master->type == 70 && o->state == 2 &&
          w->diplomacy[w->active_player][o->owner->number] == 3 &&
          hypotf(o->x - x, o->y - y) < 16.0f) {
        o->hitpoints = 0.0f;
        o->state = 3;
      }
    }
    assert(ps2_live_world_tick(w, 50) >= 0);
    through |= fabsf(scout->x - x) < 1.5f && fabsf(scout->y - y) < 0.4f;
  }
  scout->vtable->move(scout, &w->derived_motion_view, x + 20.0f, y - 12.0f,
                      0.0f, &(float){0.0f});
  return through;
}

/* Barbarossa 4 has the player's own gate in a wall and four Gaia transports
 * whose twenty passengers join the player with the ship. */
static void check_gate_and_gaia_ships(const char *data_path,
                                      ps2_campaign_record_t *barbarossa,
                                      const ps2_los_tables_t *los,
                                      const char *elf_path) {
  char msg[128];
  ps2_campaign_session_t *session =
      ps2_campaign_session_load(barbarossa, 3, los, msg, sizeof msg);
  ps2_live_world_t *w;
  ps2_object_t *gate = NULL, *ship = NULL, *cargo, *tower = NULL, *foe = NULL;
  int inside = 0, enemy = 0, aimed = 0, arrows = 0;
  assert(session != NULL);
  /* The knights that the triggers send to one exact place stop in the gate. */
  session->rules = PS2_RULES_WALLS;
  w = ps2_live_world_create_consuming(session, elf_path);
  assert(w != NULL);
  for (int i = 0; i < w->registry.capacity; ++i) {
    ps2_object_t *o = w->registry.objects[i];
    if (o == NULL || o->master == NULL)
      continue;
    if (o->owner->number == w->active_player && o->master->type == 80 &&
        o->master->unit_class == 0x27 && gate == NULL &&
        ps2_func_1DBE50(o) == o && fabsf(o->x - 24.0f) < 1.0f &&
        fabsf(o->y - 92.5f) < 1.0f)
      gate = o;
    if (o->f1C != NULL && o->f1C->master->unit_class == 20) {
      assert(o->owner->number == 0 && o->tile == NULL);
      ship = o->f1C;
      ++inside;
    }
  }
  assert(gate != NULL && ship != NULL && inside == 20 &&
         ps2_func_268530(ship) == 5 && ps2_func_26AD20(ship, 0x80));
  for (int p = 2; p < PS2_SCN_MAX_PLAYERS; ++p)
    if ((size_t)p < w->registry.player_count) {
      assert(w->players[p].resource_f00 == 1);
      if (enemy == 0 && w->diplomacy[w->active_player][p] == 3)
        enemy = p;
    }
  assert(w->players[0].resource_f00 == 0 && w->players[1].resource_f00 == 0);

  /* The gate opens for its owner, and not once it is locked. */
  run_ticks(w, 60);
  assert(cross_gate(w, gate) == 1);
  run_ticks(w, 50);
  assert(ps2_live_world_toggle_gate(w, gate) == 2);
  assert(cross_gate(w, gate) == 0);

  /* Seeing a Gaia ship makes it the player's; so do its troops ashore. */
  cargo = ps2_func_268590(ship, 0);
  assert(ps2_live_world_spawn_unit(w, 1, 83, 43.5f, 126.5f, 0.0f, 2) != NULL);
  run_ticks(w, 5);
  assert(ship->owner->number == 1 && !ps2_func_26AD20(ship, 0x80) &&
         ship->master == w->players[1].master[545] && cargo->f1C == ship);

  /* Passengers are not on the map: nothing draws or picks them. */
  {
    static uint16_t with[640 * 448], without[640 * 448];
    float x = ship->x, y = ship->y;
    assert(ps2_live_world_pick(w, x, y, 1.0f) != ps2_func_268590(ship, 0));
    assert(dc_live_play_render_host(w, data_path, x, y, with, 640, 448, 640) == 0);
    for (ps2_object_t *o = ship->f20; o != NULL; o = o->f20)
      o->x += 60.0f;
    assert(dc_live_play_render_host(w, data_path, x, y, without, 640, 448, 640) == 0);
    for (ps2_object_t *o = ship->f20; o != NULL; o = o->f20)
      o->x -= 60.0f;
    assert(memcmp(with, without, sizeof with) == 0);
  }

  /* 2CFC20 mode 3: at sea there may be no place for one of them. */
  assert(ps2_live_world_unload_one(w, gate, cargo) == 0 && cargo->f1C == ship);
  {
    ps2_object_t *one = ps2_func_268590(ship, 1);
    int left = ps2_live_world_unload_one(w, ship, one);
    assert(left == 0 ? one->f1C == ship : left == 1 && one->f1C == NULL &&
           fabsf(one->x - ship->x) < 6.0f && fabsf(one->y - ship->y) < 6.0f);
    printf("one unit of the ship: %d\n", left);
  }
  ps2_live_world_select(w, ship, 0);
  assert(ps2_live_world_unload_selected(w, 40.5f, 129.5f) == 1);
  run_ticks(w, 200);
  assert(ps2_func_268530(ship) == 0 && cargo->f1C == NULL &&
         cargo->state == 2 && cargo->owner->number == 1);
  /* Back in, and out again alone at the shore. The others stand around it, so
   * the one that walks up to the ship may find them in the way. */
  {
    const float x = ship->x, y = ship->y;
    ps2_object_t *landed[8];
    int count = 0;
    for (int i = 0; i < w->registry.capacity && count < 8; ++i) {
      ps2_object_t *o = w->registry.objects[i];
      if (o != NULL && o->owner == cargo->owner && o->master->id == cargo->master->id &&
          o->state == 2 && o->f1C == NULL && hypotf(o->x - x, o->y - y) < 6.0f)
        landed[count++] = o;
    }
    for (int k = 0; k < count && ps2_func_268530(ship) == 0; ++k) {
      cargo = landed[k];
      assert(ps2_live_world_select(w, cargo, 0) == 1 && ps2_live_world_garrison(w, ship) == 1);
      for (int i = 0; i < 60 && cargo->f1C == NULL; ++i)
        run_ticks(w, 5);
      if (cargo->f1C == NULL)
        assert(ps2_live_world_stop_selected(w) >= 0);
    }
    printf("one of %d goes back in: %d\n", count, cargo->f1C == ship);
  }
  assert(cargo->f1C == ship);
  assert(ps2_live_world_unload_one(w, ship, cargo) == 1 && cargo->f1C == NULL &&
         ps2_func_268530(ship) == 0);

  /* 14F7D0: a soldier sent by a computer against a building turns to the
   * enemy that comes near; one sent by the player does not. */
  for (int own = 0; own < 2; ++own) {
    ps2_object_t *house = NULL, *man = NULL, *near = NULL;
    const ps2_behavior_state_t *mind;
    int32_t id;
    const int side = own ? 1 : enemy, other = own ? enemy : 1;
    int turned = 0;
    w->diplomacy[side][other] = 3;
    for (int y = 70; y < 160 && house == NULL && enemy != 0; y += 3)
      for (int x = 10; x < 60 && house == NULL; x += 3)
        if (empty_site(w, 70, x + 0.5f, y + 0.5f) == 1 &&
            empty_site(w, 70, x + 4.5f, y + 0.5f) == 1) {
          house = ps2_live_world_spawn_unit(w, other, 70, x + 0.5f, y + 0.5f, 0.0f, 2);
          man = ps2_live_world_spawn_unit(w, side, 75, x + 4.5f, y + 0.5f, 0.0f, 2);
        }
    assert(house != NULL && man != NULL);
    id = man->id;
    assert(ps2_live_world_order_units(w, house, house->x, house->y, &id, 1) > 0);
    mind = ((ps2_behavior_slot_t *)man->fC8)->state;
    run_ticks(w, 20);
    if (mind->f44[3] != house->id) { /* the computer took him to explore */
      assert(ps2_live_world_order_units(w, house, house->x, house->y, &id, 1) > 0);
      run_ticks(w, 20);
    }
    assert(mind->f44[0] == 700 && (!own || mind->f44[3] == house->id));
    near = ps2_live_world_spawn_unit(w, other, 83, man->x + 1.0f, man->y + 1.0f, 0.0f, 2);
    assert(near != NULL);
    for (int i = 0; i < 60 && !turned; ++i) {
      const ps2_object_t *t;
      run_ticks(w, 1);
      t = ps2_func_332E60(&w->registry, mind->f44[3]);
      turned = t != NULL && t->master->type == GENIE_UNIT_CREATABLE;
    }
    assert(turned == !own);
  }

  /* A tower shoots without orders. */
  for (int y = 70; y < 160 && tower == NULL && enemy != 0; y += 3)
    for (int x = 10; x < 60 && tower == NULL; x += 3)
      if (empty_site(w, 79, x + 0.5f, y + 0.5f) == 1 &&
          empty_site(w, 70, x + 4.5f, y + 0.5f) == 1) {
        tower = ps2_live_world_spawn_unit(w, 1, 79, x + 0.5f, y + 0.5f, 0.0f, 2);
        foe = ps2_live_world_spawn_unit(w, enemy, 38, x + 4.5f, y + 0.5f, 0.0f, 2);
      }
  assert(tower != NULL && foe != NULL);
  for (int i = 0; i < 100; ++i) {
    const ps2_action_state_t *action = ps2_func_139860(tower->fCC);
    run_ticks(w, 1);
    aimed |= action != NULL && action->kind == 9 && action->target != NULL &&
             w->diplomacy[1][action->target->owner->number] == 3;
    for (int k = 0; k < w->registry.capacity; ++k) {
      ps2_object_t *o = w->registry.objects[k];
      if (arrows == 0 && o != NULL && o->master != NULL &&
          o->master->type == 60 && o->owner == tower->owner) {
        /* Arrow bitmaps have no frames for one of their directions. */
        static uint16_t frame[640 * 448];
        uint8_t heading = o->heading;
        for (int h = 0; h < 32; ++h) {
          o->heading = (uint8_t)h;
          assert(dc_live_play_render_host(w, data_path, o->x, o->y, frame, 640,
                                          448, 640) == 0);
        }
        o->heading = heading;
      }
      arrows += o != NULL && o->master != NULL && o->master->type == 60 &&
                o->owner == tower->owner;
    }
  }
  assert(aimed && arrows > 0);
  ps2_live_world_release(w);
  ps2_campaign_session_release(session);
  puts("gates, Gaia ships with troops, computer kind and tower fire OK");
}

/* Player 3 of Genghis 2 attacks on (event-detected trigger 1), which only the
 * scenario's effect 10 raises. Without it Kushluk walked to the player's town
 * and died there, and an idle player won after a minute and a half. */
static void check_ai_script_events(ps2_campaign_record_t *genghis,
                                   const ps2_los_tables_t *los,
                                   const char *elf_path) {
  char msg[128];
  ps2_campaign_session_t *session =
      ps2_campaign_session_load(genghis, 1, los, msg, sizeof msg);
  ps2_live_world_t *w;
  ps2_scn_triggers_t original;
  ps2_scn_effect_t effect = {.type = 10};
  ps2_scn_condition_t condition = {.type = 12};
  ps2_scn_trigger_t trigger = {.enabled = 1, .condition_count = 1,
                               .conditions = &condition, .effect_count = 1,
                               .effects = &effect};
  float x, y;
  ps2_object_t *kushluk;
  assert(session != NULL && session->world->player_count == 5);
  w = ps2_live_world_create_consuming(session, elf_path);
  assert(w != NULL && w->ai_players[3] != NULL && w->ai_events[1] == 0);
  kushluk = ps2_live_world_find_scn_id(w, 2496);
  assert(kushluk != NULL && kushluk->owner->number == 3);
  x = kushluk->x;
  y = kushluk->y;
  for (int i = 0; i < 1000; ++i)
    assert(ps2_live_world_tick(w, 100) >= 0);
  assert(w->outcome == 0 && w->ai_events[1] == 0 &&
         ps2_live_world_find_scn_id(w, 2496) == kushluk &&
         fabsf(kushluk->x - x) < 1.0f && fabsf(kushluk->y - y) < 1.0f);

  /* Condition 12 waits for a script's set-signal; effect 10 then reaches the
   * scripts, but naming the human player does nothing (2E1700). */
  original = session->world->triggers;
  for (int i = 0; i < PS2_SCN_COND_PARAMS; ++i) condition.param[i] = -1;
  for (int i = 0; i < PS2_SCN_EFFECT_PARAMS; ++i) effect.param[i] = -1;
  condition.param[15] = 11;
  effect.param[0] = 1;
  effect.param[7] = 1;
  session->world->triggers = (ps2_scn_triggers_t){
      .count = 1, .triggers = &trigger};
  ps2_triggers_release(w);
  assert(ps2_triggers_init(w) == 0);
  for (int i = 0; i < 20; ++i)
    assert(ps2_live_world_tick(w, 100) >= 0);
  assert(w->trig_enabled[0] == PS2_TRIGGER_ACTIVE && w->ai_events[1] == 0);
  w->ai_signals[11] = 1;
  for (int i = 0; i < 20; ++i)
    assert(ps2_live_world_tick(w, 100) >= 0);
  assert(w->trig_enabled[0] == PS2_TRIGGER_COMPLETED && w->ai_events[1] == 0);
  ps2_triggers_release(w);
  assert(ps2_triggers_init(w) == 0);
  effect.param[7] = 3;
  /* The groups gather, look at their targets one after another and, as walls
   * and woods leave no way to any, go to look around. */
  for (int i = 0; i < 600; ++i)
    assert(ps2_live_world_tick(w, 100) >= 0);
  assert(w->trig_enabled[0] == PS2_TRIGGER_COMPLETED && w->ai_events[1] == 1 &&
         (fabsf(kushluk->x - x) > 1.0f || fabsf(kushluk->y - y) > 1.0f));
  ps2_triggers_release(w);
  session->world->triggers = original;
  ps2_live_world_release(w);
  ps2_campaign_session_release(session);
}

static void verify_scenario(const char *label, const char *data_path,
                            const char *elf_path, ps2_campaign_record_t *rec,
                            const ps2_los_tables_t *los, int test_combat) {
  char msg[128];
  ps2_campaign_session_t *session;
  ps2_live_world_t *w;
  ps2_object_t *u, *cycled, *picked;
  ps2_scn_tile_t *template_tiles;
  size_t template_bytes;
  float start_x, start_y, dist;
  uint16_t *fb16;
  size_t nonzero = 0;
  int cursor = 0;

  session = ps2_campaign_session_load(rec, 0, los, msg, sizeof(msg));
  assert(session != NULL && session->world != NULL);
  {
    const int32_t slots[PS2_SCN_MAX_PLAYERS] = {0, 2, 1, 3, 4, 5, 6, 7, 8};
    ps2_campaign_session_t *mapped =
        ps2_campaign_session_load_mapped(rec, 0, los, slots, msg, sizeof msg);
    assert(mapped != NULL && mapped->world->player_map[1] == 2);
    assert(ps2_live_world_create(mapped, elf_path) == NULL &&
           strstr(ps2_live_world_last_error(), "player setup") != NULL);
    ps2_campaign_session_release(mapped);
  }
  template_bytes = (size_t)session->world->map.width *
                   (size_t)session->world->map.height * sizeof(ps2_scn_tile_t);
  template_tiles = malloc(template_bytes);
  assert(template_tiles != NULL);
  memcpy(template_tiles, session->world->map.tiles, template_bytes);

  /* The scenes below train and build what the mission itself forbids. */
  session->rules = PS2_RULES_MISSIONS - 1;
  w = ps2_live_world_create(session, elf_path);
  assert(w != NULL);
  check_native_civ_research_fixture(w);
  /* Wallace 1 has one player per civilization; Joan 1 repeats some. */
  assert(check_native_master_isolation(w) == test_combat);
  assert(w->map_copy.tiles != session->world->map.tiles);
  assert(memcmp(template_tiles, session->world->map.tiles, template_bytes) == 0);
  {
    uint8_t terrain = w->map_copy.tiles[0].terrain;
    w->map_copy.tiles[0].terrain ^= 1;
    assert(w->map_copy.tiles[0].terrain != session->world->map.tiles[0].terrain);
    w->map_copy.tiles[0].terrain = terrain;
  }
  assert(w->grid_enabled == 1 && w->path_cache != NULL);
  assert(w->motion_tick_view.cache == ps2_path_cache_view(w->path_cache));
  assert(w->motion_tick_view.cache->count > 0);
  assert(w->spawn_count > 100);
  assert(w->players[1].objects.count > 0);
  assert(w->visibility[1] != NULL);
  assert(w->graphic_sound_view.sound_count == 512u);
  check_economy_save(w, session);
  check_terrain_save(w, session);
  check_object_manifest(w, session);
  check_vitals_save(w, session);
  check_rally_save(w);
  check_index_save(w);
  check_player_lists_save(w);
  check_selection_save(w);
  check_visibility_save(w);
  check_clock_save(w, session);
  check_ui_save(w, session);
  check_visibility_retention(w);
  check_exploration_batches(w);
  check_terrain_coverage(w, data_path);
  check_effect_render(w, data_path);
  check_sprite_render(w, data_path);

  cycled = ps2_live_world_next_player_unit(w, &cursor);
  assert(cycled != NULL && cycled->owner == &w->players[1]);

  u = find_mobile_player_unit(w, 1);
  assert(u != NULL);
  {
    uint16_t *error_frame = calloc(640u * 448u, sizeof *error_frame);
    dc_live_menu_t error_menu;
    uint32_t time = w->world_time_ms;
    int outcome = w->outcome, body_pixels = 0, button_pixels = 0;
    assert(error_frame != NULL);
    /* A missing graphic binding reproduces the negative render result that
     * previously went straight through cleanup and back to the menu. */
    assert(dc_live_play_render_host(w, NULL, u->x, u->y, error_frame,
                                    640, 448, 640) < 0);
    assert(strstr(dc_live_play_last_render_error(),
                  "invalid graphic archive/palette binding (SLP ") != NULL);
    char message[384];
    snprintf(message, sizeof message,
              "live frame rendering failed\n%s\nt=123456 ms; tick=2469\n"
              "cam=32.0,32.0; player=1", dc_live_play_last_render_error());
    assert(dc_live_play_render_error(error_frame, 640, 640, 448,
                                     message) == 0);
    dc_live_menu_error(&error_menu);
    for (int y = 0; y < 448; ++y)
      for (int x = 0; x < 640; ++x)
        if (error_frame[y * 640 + x] != 0) {
          if (y >= 110 && y < 330)
            ++body_pixels;
          if (dc_live_menu_hit(&error_menu, x, y) == 0)
            ++button_pixels;
        }
    assert(body_pixels > 0 && button_pixels > 0);
    int diagnostic_pixels = 0;
    for (int y = 145; y < 330; ++y)
      for (int x = 32; x < 608; ++x)
        diagnostic_pixels += error_frame[y * 640 + x] != 0;
    assert(diagnostic_pixels > 0);
    dc_live_menu_t missing_art_menu = {.dialog = DC_LIVE_DIALOG_MENU};
    assert(dc_live_play_render_menu_host(w, NULL, u->x, u->y, error_frame,
                                         640, 448, 640, &missing_art_menu) < 0);
    assert(strstr(dc_live_play_last_render_error(),
                  "background SLP 56232 frame 0") != NULL);
    assert(w->world_time_ms == time && w->outcome == outcome && u->state == 2);
    free(error_frame);
    puts("live failure: negative renderer, visible diagnostic/OK and no false result OK");
  }
  assert(ps2_func_1378C0(w->visibility[1], (int32_t)u->x, (int32_t)u->y) ==
         0x0F);

  start_x = u->x;
  start_y = u->y;
  picked = ps2_live_world_pick(w, start_x, start_y, 1.5f);
  assert(picked != NULL);
  assert(ps2_live_world_select(w, u, 0) == 1);
  assert(w->selected_count == 1 && w->selected_ids[0] == u->id);

  /* Issue a real move order and tick 70x50ms = 3.5s (also lets the Intro
   * trigger fire at t=3s). */
  if (strcmp(label, "joan_scn1") == 0) {
    float tx = start_x + 3.0f, ty = start_y + 1.0f;
    int mx = 508 + (int)((tx / w->map_copy.width + ty / w->map_copy.height - 1) * 101);
    int my = 367 + (int)((ty / w->map_copy.height - tx / w->map_copy.width) * 50);
    assert(dc_live_play_order_minimap(w, mx, my) == 1);
  } else {
    assert(ps2_live_world_order(w, NULL, start_x + 3.0f, start_y + 1.0f) == 1);
  }
  for (int t = 0; t < 70; ++t)
    assert(ps2_live_world_tick(w, 50) >= 0);

  dist = hypotf(u->x - start_x, u->y - start_y);
  assert(dist > 0.5f);
  assert(w->triggers_fired > 0);
  if (strcmp(label, "wallace_scn1") == 0) {
    check_build_preview(w, data_path);
    assert(w->instruction_text[0] != '\0');
    assert(ps2_live_world_find_scn_id(w, 1645) != NULL);

    /* C2: Spawn player Town Center (109) + Villager (83), train a Villager and
     * build a House (70). */
    w->players[1].resources[0] = 500.0f;
    w->players[1].resources[1] = 500.0f;
    w->players[1].resources[4] = 75.0f;
    w->players[1].resources[32] = 75.0f;
    ps2_object_t *tc =
        ps2_live_world_spawn_unit(w, 1, 109, u->x + 5.0f, u->y + 5.0f, 0.0f, 2);
    ps2_object_t *vil =
        ps2_live_world_spawn_unit(w, 1, 83, u->x + 2.0f, u->y + 5.0f, 0.0f, 2);
    assert(tc != NULL && vil != NULL);
    check_town_center(w, tc, data_path);
    check_minimap(w, tc);
    /* Original data: villagers use circular obstruction kind 5. */
    assert(vil->obstruction != NULL && vil->obstruction->kind == 5);

    ps2_live_cmd_t cmds[6];
    assert(ps2_live_world_select(w, tc, 0) == 1);
    int ncmds = ps2_live_world_list_commands(w, cmds, 6);
    assert(ncmds >= 1 && cmds[0].kind == PS2_LIVE_CMD_TRAIN &&
           cmds[0].master_id == 83);
    for (int i = 0; i < ncmds; ++i) {
      if (cmds[i].kind == PS2_LIVE_CMD_TECH)
        continue;
      const ps2_object_master_t *m =
          w->players[1].master[cmds[i].master_id];
      assert(m != NULL && m->genie_def != NULL);
    }
    check_train_icon(w, data_path,
                     w->players[1].master[cmds[0].master_id]->genie_def);
    assert(ps2_live_world_tick(w, 50) >= 0);
    {
      uint16_t *selected_fb = calloc(640u * 448u, sizeof *selected_fb);
      uint16_t *resized_fb = calloc(640u * 448u, sizeof *resized_fb);
      const ps2_object_master_t *saved_master = tc->master;
      ps2_object_master_t selection_master = *saved_master;
      float saved_hp = tc->hitpoints, saved_z = tc->z;
      assert(selected_fb != NULL && resized_fb != NULL);
      const char instruction = w->instruction_text[0];
      w->instruction_text[0] = '\0'; /* it would be over the building */
      selection_master.f94 = 2.0f;
      selection_master.f98 = 1.0f;
      selection_master.f9C = 3.0f;
      selection_master.f92 &= (uint8_t)~2u;
      selection_master.hitpoints = 100;
      tc->master = &selection_master;
      tc->hitpoints = 50.0f;
      tc->z = 0.0f;
      assert(dc_live_play_render_host(w, data_path, tc->x, tc->y, selected_fb,
                                      640, 448, 640) == 0);
      ps2_object_screen_anchors_t anchor;
      assert(ps2_object_screen_anchors(tc, &w->map_copy,
          320 + (int32_t)floorf(-(tc->x + tc->y) * 30.0f),
          172 + (int32_t)floorf((tc->x - tc->y) * 15.0f), &anchor) == 1);
      for (int y = anchor.sprite_y - 114; y <= anchor.sprite_y - 113; ++y)
        for (int x = anchor.sprite_x + 18; x <= anchor.sprite_x + 41; ++x)
          assert(selected_fb[y * 640 + x] ==
                 (x <= anchor.sprite_x + 30 ? 0x07E0u : 0xF800u));
      selection_master.size_x = 19.0f;
      selection_master.size_y = 17.0f;
      selection_master.size_z = 23.0f;
      assert(dc_live_play_render_host(w, data_path, tc->x, tc->y, resized_fb,
                                      640, 448, 640) == 0);
      assert(memcmp(selected_fb + 57 * 640, resized_fb + 57 * 640,
                     230u * 640u * sizeof *selected_fb) == 0);
      tc->master = saved_master;
      tc->hitpoints = saved_hp;
      tc->z = saved_z;
      w->instruction_text[0] = instruction;
      free(selected_fb);
      free(resized_fb);
    }
    int before_units = w->players[1].objects.count;
    {
      ps2_object_production_t full_queue[16] = {{0}};
      ps2_object_production_t *saved_queue = tc->f150;
      uint8_t capacity = tc->f156, entries = tc->f157, queued = tc->f158;
      float food = tc->owner->resources[0];
      uint32_t audio = w->audio_events;
      tc->f150 = full_queue;
      tc->f156 = tc->f157 = 16;
      tc->f158 = 16;
      full_queue[15] = (ps2_object_production_t){74, 1};
      assert(ps2_live_world_train_unit(w, tc, 83) == 0);
      assert(tc->owner->resources[0] == food && tc->f158 == 16 &&
             tc->f157 == 16 && full_queue[15].count == 1 &&
             w->audio_events == audio);
      full_queue[15] = (ps2_object_production_t){83, 1};
      assert(ps2_live_world_train_unit(w, tc, 83) == 1);
      assert(full_queue[15].count == 2 && tc->f158 == 17);
      tc->owner->resources[0] = food;
      tc->f158 = UINT8_MAX;
      assert(ps2_live_world_train_unit(w, tc, 83) == 0);
      assert(tc->owner->resources[0] == food && full_queue[15].count == 2);
      tc->f150 = saved_queue;
      tc->f156 = capacity;
      tc->f157 = entries;
      tc->f158 = queued;
      w->audio_events = audio;
      const ps2_object_master_t *master = tc->owner->master[83];
      ps2_object_master_t disabled = *master;
      disabled.f42 = 0;
      tc->owner->master[83] = &disabled;
      assert(ps2_live_world_train_unit(w, tc, 83) == 0);
      assert(tc->owner->resources[0] == food && tc->f158 == queued &&
             w->audio_events == audio);
      tc->owner->master[83] = master;
    }
    assert(ps2_live_world_train_unit(w, tc, cmds[0].master_id) == 1);
    assert(ps2_live_world_tick(w, 50) >= 0);
    uint16_t wide_icon[14 * 28];
    {
      /* 2E9630/2ECC90 narrow panel at (0xE3, 0x133): the queued unit's icon
       * cell at +0x89,+0x19 shows the same ico_unit.shp picture as the TRAIN
       * button (drawn at 0x17+2, 0x137+2), the full hit point bar is colour
       * 0xF1 and no invented yellow focus or text remains in the HUD. */
      uint16_t *queue_fb = calloc(640u * 448u, sizeof *queue_fb);
      unsigned same = 0, total = 0, yellow = 0;
      assert(queue_fb != NULL && tc->f157 > 0);
      assert(dc_live_play_render_host(w, data_path, tc->x, tc->y, queue_fb,
                                      640, 448, 640) == 0);
      dump_live_frame("live-queue", queue_fb);
      for (int y = 4; y < 18; ++y)
        for (int x = 4; x < 32; ++x) {
          ++total;
          if (queue_fb[(0x133 + 0x19 + y) * 640 + 0xE3 + 0x89 + x] ==
              queue_fb[(0x137 + 2 + y) * 640 + 0x17 + 2 + x])
            ++same;
        }
      assert(same == total);
      assert(queue_fb[(0x133 + 0x21) * 640 + 0xE3 + 0x36] ==
             queue_fb[(0x133 + 0x24) * 640 + 0xE3 + 0x5F]);
      for (int y = 0x137; y < 448; ++y)
        for (int x = 0; x < 0x200; ++x)
          yellow += queue_fb[y * 640 + x] == 0xFFE0u;
      assert(yellow == 0);
      /* Wide state (0xAD, panel at 0x10): 2EC320 draws slot 0 as a 2EEDE0
       * cell at +0x89,+0x2E with the picture at +1, and the command grid
       * is off screen. */
      uint16_t *wide_fb = calloc(640u * 448u, sizeof *wide_fb);
      unsigned moved = 0;
      assert(wide_fb != NULL);
      assert(dc_live_play_render_panel_host(w, data_path, tc->x, tc->y,
                                            wide_fb, 640, 448, 640, 1, -1) == 0);
      dump_live_frame("live-queue-wide", wide_fb);
      check_atlas_frame(data_path, queue_fb, 56260, 2, 0x196, 0x140);
      check_atlas_frame(data_path, wide_fb, 56260, 0, 0x196, 0x140);
      same = total = 0;
      for (int y = 4; y < 18; ++y)
        for (int x = 4; x < 32; ++x) {
          uint16_t icon = queue_fb[(0x137 + 2 + y) * 640 + 0x17 + 2 + x];
          uint16_t px = wide_fb[(0x133 + 0x2E + 1 + y) * 640 + 0x10 + 0x89 +
                                1 + x];
          wide_icon[(y - 4) * 28 + x - 4] = px;
          ++total;
          same += px == icon;
          moved += wide_fb[(0x137 + 2 + y) * 640 + 0x17 + 2 + x] != icon;
        }
      assert(same == total && moved > total / 2);
      /* 0% progress: only the full 0xC64C frame 0 at +0xB8,+0x50. */
      check_atlas_frame(data_path, wide_fb, 0xC64C, 0, 0x10 + 0xB8,
                        0x133 + 0x50);
      free(wide_fb);
      free(queue_fb);
    }
    for (int t = 0; t < 560; ++t)
      assert(ps2_live_world_tick(w, 50) >= 0);
    assert(w->players[1].objects.count == before_units + 1);
    {
      /* 2ECFC0: with several units selected the panel only shows the grid;
       * cell 0 at +8,+4 holds the same villager picture at +1 and the full
       * 0xF1 hit point line at +2,+0x24. */
      ps2_object_t *pair[2] = {NULL, NULL};
      int found = 0;
      for (int i = 0; i < w->players[1].objects.count && found < 2; ++i) {
        ps2_object_t *o = w->players[1].objects.items[i];
        if (o != NULL && o->master != NULL && o->master->id == 83 &&
            o->hitpoints == (float)o->master->hitpoints)
          pair[found++] = o;
      }
      if (found == 1) /* the new villager is a man half of the time */
        pair[found++] = ps2_live_world_spawn_unit(w, 1, 83, pair[0]->x + 1.0f,
                                                  pair[0]->y + 1.0f, 0.0f, 2);
      assert(found == 2 && pair[1] != NULL);
      assert(ps2_live_world_select(w, pair[0], 0) == 1);
      assert(ps2_live_world_select(w, pair[1], 1) == 2);
      assert(w->selected_count == 2);
      ps2_object_t *hit = NULL;
      assert(dc_live_play_pick_panel_host(w, 0, 0xE3 + 8 + 3,
                                          0x133 + 4 + 3, &hit) == 1 &&
             hit == pair[0]);
      assert(dc_live_play_pick_panel_host(w, 0, 0xE3 + 8 + 41 + 3,
                                          0x133 + 4 + 3, &hit) == 1 &&
             hit == pair[1]);
      assert(dc_live_play_pick_panel_host(w, 1, 0x10 + 8 + 41 + 3,
                                          0x133 + 4 + 3, &hit) == 1 &&
             hit == pair[1]);
      assert(dc_live_play_pick_panel_host(w, 0, 0xE3 + 8 + 40,
                                          0x133 + 4 + 3, &hit) == 0 &&
             hit == NULL);
      assert(dc_live_play_pick_panel_host(w, 1, 0xE3 + 8 + 3,
                                          0x133 + 4 + 3, &hit) == 0 &&
             hit == NULL);
      assert(dc_live_play_pick_panel_host(w, 2, 0, 0, &hit) == -1);
      for (int k = 2; k < 13; ++k)
        w->selected_ids[k] = pair[0]->id;
      w->selected_count = 13;
      /* 13 narrow cells compress five columns to 30.75 px: cell 1 covers
       * cell 0's right edge and must win the reverse-order hit-test. */
      assert(dc_live_play_pick_panel_host(w, 0, 0xE3 + 8 + 32,
                                          0x133 + 4 + 3, &hit) == 1 &&
             hit == pair[1]);
      w->selected_count = 2;
      uint16_t *grid_fb = calloc(640u * 448u, sizeof *grid_fb);
      unsigned same = 0;
      assert(grid_fb != NULL);
      assert(dc_live_play_render_host(w, data_path, tc->x, tc->y, grid_fb, 640,
                                      448, 640) == 0);
      dump_live_frame("live-selection-grid", grid_fb);
      for (int y = 4; y < 18; ++y)
        for (int x = 4; x < 32; ++x)
          for (int k = 0; k < 2; ++k)
            same += grid_fb[(0x133 + 4 + 1 + y) * 640 + 0xE3 + 8 + k * 41 + 1 +
                            x] == wide_icon[(y - 4) * 28 + x - 4];
      assert(same == 2u * 14u * 28u);
      for (int k = 0; k < 2; ++k)
        assert(grid_fb[(0x133 + 4 + 0x24) * 640 + 0xE3 + 8 + k * 41 + 2] ==
               grid_fb[(0x133 + 4 + 0x25) * 640 + 0xE3 + 8 + k * 41 + 0x25]);
      assert(grid_fb[(0x133 + 4 + 0x24) * 640 + 0xE3 + 8 + 2] !=
             grid_fb[(0x133 + 4 + 0x26) * 640 + 0xE3 + 8 + 2]);
      uint16_t *pressed_fb = calloc(640u * 448u, sizeof *pressed_fb);
      unsigned changed = 0;
      assert(pressed_fb != NULL);
      assert(dc_live_play_render_panel_host(w, data_path, tc->x, tc->y,
                                            pressed_fb, 640, 448, 640, 0,
                                            1) == 0);
      for (int y = 4; y < 18; ++y)
        for (int x = 4; x < 32; ++x)
          assert(pressed_fb[(0x133 + 4 + 2 + y) * 640 +
                            0xE3 + 8 + 41 + 2 + x] ==
                 wide_icon[(y - 4) * 28 + x - 4]);
      for (int y = 0; y < 40; ++y)
        for (int x = 0; x < 40; ++x)
          changed += pressed_fb[(0x133 + 4 + y) * 640 +
                                0xE3 + 8 + 41 + x] !=
                     grid_fb[(0x133 + 4 + y) * 640 + 0xE3 + 8 + 41 + x];
      assert(changed > 30);
      free(pressed_fb);
      free(grid_fb);
      assert(dc_live_play_select_panel(w, 1, 0x10 + 8 + 41 + 3,
                                        0x133 + 4 + 3, 0) == 1);
      assert(w->selected_count == 1 && w->selected_ids[0] == pair[1]->id);
      assert(dc_live_play_pick_panel_host(w, 1, 0x10 + 8 + 3,
                                          0x133 + 4 + 3, &hit) == 0);
    }

    /* The starting area is full of obstructions; build on a free patch. */
    assert(ps2_live_world_site_clear(w, 70, vil->x + 1.5f, vil->y) == 0);
    assert(ps2_live_world_place_building(w, 70, vil->x + 1.5f, vil->y) == -2);
    float site_x = 0.0f, site_y = 0.0f;
    int found_site = 0;
    for (int r = 3; r <= 20 && !found_site; ++r) {
      for (int dy = -r; dy <= r && !found_site; ++dy) {
        for (int dx = -r; dx <= r && !found_site; ++dx) {
          float px = u->x + (float)dx, py = u->y + (float)dy;
          if (dx > -r && dx < r && dy > -r && dy < r)
            continue;
          if (ps2_live_world_site_clear(w, 70, px, py) == 1 &&
              ps2_live_world_site_clear(w, 70, px + 1.5f, py) == 1 &&
              ps2_live_world_site_clear(w, 70, px + 3.0f, py) == 1) {
            found_site = 1;
            site_x = px + 3.0f;
            site_y = py;
            vil = ps2_live_world_spawn_unit(w, 1, 83, px, py, 0.0f, 2);
          }
        }
      }
    }
    assert(found_site && vil != NULL);
    assert(ps2_live_world_population(w, 1) > 0);
    assert(ps2_live_world_select(w, vil, 0) == 1);
    ps2_object_master_t *house_master = ps2_object_master_table_entry(w->player_master_tables[1], 70);
    assert(w->players[1].master[70] == house_master &&
           house_master->f42 != 0 && house_master->f43 == 0);
    ncmds = ps2_live_world_list_commands(w, cmds, 6);
    assert(ncmds > 0 && cmds[0].kind == PS2_LIVE_CMD_BUILD);
    for (int i = 0; i < ncmds; ++i)
      assert(cmds[i].kind == PS2_LIVE_CMD_BUILD &&
             w->players[1].master[cmds[i].master_id]->f42 != 0);
    {
      int count_before = w->players[1].objects.count;
      int total_before = 0, total_after = 0;
      float wood_before = w->players[1].resources[1];
      assert(ps2_live_world_list_commands_page(w, 0, NULL, 0,
                                               &total_before) == 0);
      assert(ps2_func_204290(&w->native_tech_players[1], 70, 0) == 1 &&
             house_master->f42 == 0);
      assert(ps2_live_world_list_commands_page(w, 0, NULL, 0,
                                               &total_after) == 0 &&
             total_after == total_before - 1);
      for (int offset = 0; offset < total_after; offset += 6) {
        int count = ps2_live_world_list_commands_page(w, offset, cmds, 6, NULL);
        for (int i = 0; i < count; ++i)
          assert(cmds[i].master_id != 70);
      }
      assert(ps2_live_world_place_building(w, 70, site_x, site_y) == 0 &&
             w->players[1].objects.count == count_before &&
             w->players[1].resources[1] == wood_before);
      assert(ps2_func_204290(&w->native_tech_players[1], 70, 1) == 1 &&
             house_master->f42 != 0 &&
             ps2_live_world_list_commands(w, cmds, 6) == ncmds);
      assert(ps2_live_world_list_commands_page(w, 0, NULL, 0,
                                               &total_after) == 0 &&
             total_after == total_before);
    }
    int bld_id = ps2_live_world_place_building(w, 70, site_x, site_y);
    assert(bld_id > 0);
    ps2_object_t *house = ps2_func_332E60(&w->registry, bld_id);
    assert(house != NULL && house->state == 0);
    check_building_vision(house);
    assert(house->master->construction_graphic_id >= 0);
    assert(house->graphic ==
           w->graphic_view.graphics[house->master->construction_graphic_id]);
    assert(house->graphic != house->master->standing_graphic &&
           house->hitpoints == 1.0f);
    for (int t = 0; t < 600 &&
         house->construction < (float)house->master->build_time / 2.0f; ++t)
      assert(ps2_live_world_tick(w, 50) >= 0);
    assert(house->state == 0 &&
           house->construction >= (float)house->master->build_time / 2.0f);
    assert(ps2_live_world_order(w, NULL, site_x - 3.0f, site_y) == 1);
    float interrupted_progress = house->construction;
    for (int t = 0; t < 40; ++t)
      assert(ps2_live_world_tick(w, 50) >= 0);
    assert(house->state == 0 && house->construction == interrupted_progress);
    {
      uint16_t *with_site = calloc(640u * 448u, sizeof *with_site);
      uint16_t *without_site = calloc(640u * 448u, sizeof *without_site);
      assert(with_site != NULL && without_site != NULL);
      assert(house->graphic != NULL);
      int native_sprite = 0;
      assert(house->sprites != NULL);
      for (ps2_sprite_node_t *node = house->sprites->head; node; node = node->next)
        native_sprite |= node->sprite != NULL &&
                         node->sprite->graphic == house->graphic;
      assert(native_sprite);
      assert(dc_live_play_render_host(w, data_path, house->x, house->y,
                                      with_site, 640, 448, 640) == 0);
      house->state = 7;
      assert(dc_live_play_render_host(w, data_path, house->x, house->y,
                                      without_site, 640, 448, 640) == 0);
      house->state = 0;
      int different = 0, hit_x = -1, hit_y = -1, brightest = -1;
      for (int y = 70; y < 230; ++y)
        for (int x = 220; x < 420; ++x)
          if (with_site[y * 640 + x] != without_site[y * 640 + x]) {
            ++different;
            /* Avoid the black translucent shadow at the sprite's first pixel. */
            uint16_t pixel = with_site[y * 640 + x];
            int brightness = ((pixel >> 11) & 31) + ((pixel >> 6) & 31) +
                             (pixel & 31);
            if (brightness > brightest) {
              brightest = brightness;
              hit_x = x;
              hit_y = y;
            }
          }
      assert(different > 0);
      ps2_object_t *picked = NULL;
      assert(dc_live_play_pick_object_host(w, data_path, house->x, house->y,
                                           hit_x, hit_y, &picked) == 1 &&
             picked == house);
      assert(ps2_live_world_select(w, picked, 0) == 1 &&
             w->selected_ids[0] == house->id);
      free(with_site);
      free(without_site);
    }
    assert(ps2_live_world_select(w, vil, 0) == 1);
    float wood_before_resume = vil->owner->resources[1];
    assert(ps2_live_world_order(w, house, house->x, house->y) == 1);
    for (int t = 0; t < 600 && house->state == 0; ++t)
      assert(ps2_live_world_tick(w, 50) >= 0);
    if (house->state != 2)
      fprintf(stderr,
              "build: state=%u construction=%.2f hp=%.2f worker_actions=%p\n",
              (unsigned)house->state, house->construction, house->hitpoints,
              vil->f14C != NULL ? (void *)vil->f14C->head : NULL);
    assert(house->state == 2);
    assert(vil->owner->resources[1] == wood_before_resume);
    puts("construction: interrupted halfway, mouse selects layer10 site, resume preserves progress/cost and completes OK");
    check_building_vision(house);
    assert(house->graphic == house->master->standing_graphic &&
           house->hitpoints == house->master->hitpoints);
    {
      int native_sprite = 0;
      for (ps2_sprite_node_t *node = house->sprites->head; node; node = node->next)
        native_sprite |= node->sprite != NULL &&
                         node->sprite->graphic == house->graphic;
      assert(native_sprite);
    }

    /* Right-click a real Genie resource and wait for a delivery. */
    ps2_object_t *berries = ps2_live_world_spawn_unit(
        w, 0, 59, site_x - 1.5f, site_y, 0.0f, 2);
    assert(berries != NULL);
    int (*play)(void *, uint16_t) = w->sound_view.play;
    w->sound_view.play = capture_cue;
    emitted_sample = UINT16_MAX;
    assert(ps2_live_world_select(w, vil, 0) == 1);
    assert(emitted_sample >= 5755 && emitted_sample <= 5758);
    emitted_sample = UINT16_MAX;
    assert(ps2_live_world_order(w, berries, berries->x, berries->y) == 1);
    assert(emitted_sample != UINT16_MAX);
    w->sound_view.play = play;
    verify_delivery(w, vil, berries, 0);
    verify_delivery(w, vil, berries, 0);

    const struct { int16_t master; int owner, resource; } sources[] = {
      {349, 0, 1}, {102, 0, 2}, {66, 0, 3}, {65, 0, 0}, {50, 1, 0}
    }; /* Oak, stone, gold, deer and farm. */
    for (size_t i = 0; i < sizeof(sources) / sizeof(*sources); ++i) {
      ps2_object_t *source = NULL;
      for (int r = 2; r <= 6 && source == NULL; ++r) {
        for (int dy = -r; dy <= r && source == NULL; ++dy) {
          for (int dx = -r; dx <= r && source == NULL; ++dx) {
            if (dx > -r && dx < r && dy > -r && dy < r)
              continue;
            float x = vil->x + dx, y = vil->y + dy;
            if (empty_site(w, 70, x, y) == 1)
              source = ps2_live_world_spawn_unit(w, sources[i].owner, sources[i].master,
                                                 x, y, 0.0f, 2);
          }
        }
      }
      assert(source != NULL);
      assert(ps2_live_world_order(w, source, source->x, source->y) == 1);
      verify_delivery(w, vil, source, sources[i].resource);
      if (sources[i].resource != 0)
        verify_delivery(w, vil, source, sources[i].resource);
    }
    check_depleted_tree(w, vil);
    check_diagonal_tree(w, vil);
    check_shallows_wake(w, vil);

    ps2_object_t *sheep = NULL;
    for (int dy = -6; dy <= 6 && sheep == NULL; ++dy) {
      for (int dx = -6; dx <= 6 && sheep == NULL; ++dx) {
        float x = vil->x + dx, y = vil->y + dy, distance;
        ps2_object_t *dropoff = NULL;
        if (empty_site(w, 70, x, y) != 1)
          continue;
        assert(ps2_func_1EC080(&vil->owner->objects, 109, 68, 1, 2, NULL,
                               x, y, &dropoff) == 1 && dropoff != NULL);
        assert(ps2_func_269190(dropoff, x, y, 0.0f, &distance) == 1);
        if (distance > 4.0f && distance < 8.0f)
          sheep = ps2_live_world_spawn_unit(w, 1, 594, x, y, 0.0f, 2);
      }
    }
    assert(sheep != NULL);
    float sheep_x = sheep->x, sheep_y = sheep->y;
    assert(ps2_live_world_order(w, sheep, sheep_x, sheep_y) == 1);
    verify_delivery(w, vil, sheep, 0);
    assert(hypotf(sheep->x - sheep_x, sheep->y - sheep_y) > 1.0f);

    /* A narrow, reversed screen rectangle includes elevated units, not the
     * units that would have been included by an inverse world-space box. */
    ps2_object_t *upper = ps2_live_world_spawn_unit(w, 1, 83, 10.0f, 10.0f, 0.0f, 2);
    ps2_object_t *lower = ps2_live_world_spawn_unit(w, 1, 83, 9.5f, 10.5f, 0.0f, 2);
    ps2_object_t *outside = ps2_live_world_spawn_unit(w, 1, 83, 10.5f, 10.5f, 0.0f, 2);
    assert(upper != NULL && lower != NULL && outside != NULL);
    ps2_object_t *selection_units[] = {upper, lower, outside};
    for (unsigned i = 0; i < 3; ++i) {
      const ps2_object_t *o = selection_units[i];
      size_t tile = (size_t)(int)o->y * (size_t)w->map_copy.width + (size_t)(int)o->x;
      w->registry.visibility_tiles[tile] |= o->owner->fog_visible_mask;
    }
    upper->z = 1.0f;
    ps2_object_screen_anchors_t upper_screen, lower_screen, outside_screen;
    assert(ps2_object_screen_anchors(upper, &w->map_copy, -280, 172, &upper_screen) == 1);
    assert(ps2_object_screen_anchors(lower, &w->map_copy, -280, 172, &lower_screen) == 1);
    assert(ps2_object_screen_anchors(outside, &w->map_copy, -280, 172, &outside_screen) == 1);
    assert(upper_screen.sprite_x == 320 && lower_screen.sprite_x == 320 &&
           outside_screen.sprite_x == 350);
    int top = upper_screen.sprite_y < lower_screen.sprite_y ?
        upper_screen.sprite_y : lower_screen.sprite_y;
    int bottom = upper_screen.sprite_y > lower_screen.sprite_y ?
        upper_screen.sprite_y : lower_screen.sprite_y;
    ps2_live_world_clear_selection(w);
    assert(dc_live_play_select_drag_host(w, archive_path, 10, 10, 323, bottom + 5, 317, top - 5) == 1);
    assert(w->selected_count == 2 && w->selected_ids[0] == upper->id &&
           w->selected_ids[1] == lower->id);
    ps2_live_world_clear_selection(w);
    assert(dc_live_play_select_drag_host(w, archive_path, 10, 10, 317, 75, 323, 95) == 1);
    assert(w->selected_count == 0);

    /* 30C000: double click selects every on-screen owned villager
     * (interface kind 3), not an off-screen one. */
    ps2_object_t *far_vil =
        ps2_live_world_spawn_unit(w, 1, 83, 30.0f, 10.0f, 0.0f, 2);
    assert(far_vil != NULL && upper->master->f77 == 3);
    lower->z = 15.0f;
    assert(ps2_object_screen_anchors(lower, &w->map_copy, -280, 172,
                                     &lower_screen) == 1);
    assert(lower_screen.sprite_y < -7 && lower_screen.ground_y >= 41);
    assert(dc_live_play_select_same_type(w, 10, 10, upper, 0) >= 3);
    {
      int seen = 0;
      for (int i = 0; i < w->selected_count; ++i) {
        ps2_object_t *s = ps2_func_332E60(&w->registry, w->selected_ids[i]);
        assert(s != NULL && s != far_vil && s->owner == &w->players[1] &&
               (s->master->id == 83 || s->master->f77 == 3));
        seen += s == upper || s == lower || s == outside;
      }
      assert(w->selected_ids[0] == upper->id && seen == 3);
    }
    lower->z = 0.0f;
    {
      const ps2_object_master_t *original = upper->master;
      ps2_object_master_t hidden = *original;
      hidden.f57 = 3;
      upper->master = &hidden;
      ps2_live_world_clear_selection(w);
      assert(dc_live_play_select_drag_host(w, archive_path, 10, 10, 317, top - 5, 323, bottom + 5) == 1);
      assert(w->selected_count == 1 && w->selected_ids[0] == lower->id);
      assert(dc_live_play_select_same_type(w, 10, 10, lower, 0) >= 2);
      for (int i = 0; i < w->selected_count; ++i)
        assert(w->selected_ids[i] != upper->id);
      upper->master = original;
      ps2_visibility_t *saved = w->players[w->active_player].visibility;
      w->players[w->active_player].visibility = NULL;
      ps2_live_world_clear_selection(w);
      assert(dc_live_play_select_drag_host(w, archive_path, 10, 10, 317, top - 5, 323, bottom + 5) == -1);
      assert(dc_live_play_select_same_type(w, 10, 10, lower, 0) == -1);
      w->players[w->active_player].visibility = saved;
    }
      upper->x = NAN;
      ps2_live_world_clear_selection(w);
      assert(dc_live_play_select_drag_host(w, archive_path, 10, 10, 317, top - 5, 323, bottom + 5) == -1);
      assert(dc_live_play_select_same_type(w, 10, 10, lower, 0) == -1);
      upper->x = 10;
      upper->x = INFINITY;
      assert(dc_live_play_select_same_type(w, 10, 10, lower, 0) == -1);
      upper->x = 10;
      assert(dc_live_play_select_same_type(w, INFINITY, 10, lower, 0) == -1);
    ps2_live_world_clear_selection(w);

    /* C3: Auto-combat engagement between idle military units within LOS. */
    ps2_object_t *enemy =
        ps2_live_world_spawn_unit(w, 2, 74, u->x + 1.5f, u->y, 0.0f, 2);
    assert(enemy != NULL);
    w->diplomacy[1][2] = 3;
    w->players[1].relations[2] = 0;
    w->diplomacy[2][1] = 3;
    w->players[2].relations[1] = 0;
    if (u->fCC != NULL)
      (void)ps2_func_139580(u->fCC, &w->action_queue_view);
    float hp_enemy0 = enemy->hitpoints;
    for (int t = 0; t < 80; ++t)
      assert(ps2_live_world_tick(w, 50) >= 0);
    assert(enemy->hitpoints < hp_enemy0);

    /* A separate, clear production site lets the trained unit actually walk
     * to the destination rather than spawning inside a scenario obstacle. */
    ps2_object_t *rally_tc = NULL;
    for (int r = 4; r <= 20 && rally_tc == NULL; ++r) {
      for (int dy = -r; dy <= r && rally_tc == NULL; ++dy) {
        for (int dx = -r; dx <= r && rally_tc == NULL; ++dx) {
          float x = floorf(vil->x) + (float)dx + 0.5f;
          float y = floorf(vil->y) + (float)dy + 0.5f;
          if (dx > -r && dx < r && dy > -r && dy < r)
            continue;
          if (empty_site(w, 109, x, y) == 1 &&
              empty_site(w, 70, x + 3.0f, y) == 1 &&
              empty_site(w, 70, x + 6.0f, y) == 1 &&
              empty_site(w, 70, x + 6.0f, y + 4.0f) == 1)
            rally_tc = ps2_live_world_spawn_unit(w, 1, 109, x, y, 0.0f, 2);
        }
      }
    }
    assert(rally_tc != NULL);
    float rally_x = rally_tc->x + 6.0f, rally_y = rally_tc->y;
    assert(ps2_live_world_select(w, rally_tc, 0) == 1);
    assert(ps2_live_world_order(w, NULL, rally_x, rally_y) == 1);
    assert(rally_tc->f15B && rally_tc->f168 == -1 && rally_tc->f16A == -1 &&
           rally_tc->f15C == rally_x && rally_tc->f160 == rally_y);
    /* Rallying on itself keeps new units inside until they are let out. */
    assert(ps2_live_world_order(w, rally_tc, rally_tc->x, rally_tc->y) == 1);
    assert(rally_tc->f168 == rally_tc->id && ps2_func_268530(rally_tc) == 0);
    w->players[1].resources[0] += 50.0f;
    assert(ps2_live_world_train_unit(w, rally_tc, 83) == 1);
    for (int t = 0; t < 1200 && ps2_func_268530(rally_tc) == 0; ++t)
      assert(ps2_live_world_tick(w, 50) >= 0);
    assert(ps2_func_268530(rally_tc) == 1);
    {
      ps2_object_t *inside = ps2_func_268590(rally_tc, 0);
      ps2_live_cmd_t orders[40];
      int n = ps2_live_world_list_commands(w, orders, 40);
      /* a woman or a man */
      assert(inside != NULL && (inside->master->id == 83 || inside->master->id == 293) &&
             inside->f1C == rally_tc);
      assert(n > 2 && orders[n - 3].kind == PS2_LIVE_CMD_UNLOAD &&
             orders[n - 3].icon == 2 && orders[n - 2].kind == PS2_LIVE_CMD_BELL &&
             orders[n - 2].icon == 0x31 && orders[n - 1].kind == PS2_LIVE_CMD_KILL);
      assert(ps2_live_world_unload_selected(w, -1.0f, -1.0f) == 1 &&
             ps2_func_268530(rally_tc) == 0 && inside->f1C == NULL &&
             inside->state == 2);
      /* Back in with the Garrison order, and out again. */
      assert(ps2_live_world_select(w, inside, 0) == 1);
      n = ps2_live_world_list_commands(w, orders, 40);
      assert(n > 0 && orders[n - 1].kind == PS2_LIVE_CMD_GARRISON);
      assert(ps2_live_world_garrison(w, rally_tc) == 1);
      for (int t = 0; t < 600 && ps2_func_268530(rally_tc) == 0; ++t)
        assert(ps2_live_world_tick(w, 50) >= 0);
      assert(ps2_func_268530(rally_tc) == 1);
      assert(ps2_live_world_unload_one(w, rally_tc, inside) == 1 &&
             inside->f1C == NULL && ps2_func_268530(rally_tc) == 0);
      assert(ps2_live_world_unload_one(w, rally_tc, inside) == 0);
      assert(ps2_live_world_select(w, rally_tc, 0) == 1);
    }
    assert(ps2_live_world_order(w, NULL, rally_x, rally_y) == 1);
    assert(rally_tc->f168 == -1 && rally_tc->f15C == rally_x);
    assert(ps2_live_world_select(w, house, 0) == 1);
    assert(ps2_live_world_order(w, NULL, rally_x, rally_y) == 0);
    assert(ps2_live_world_select(w, rally_tc, 0) == 1);
    int32_t first_new_id = w->registry.cursor;
    assert(ps2_live_world_train_unit(w, rally_tc, 83) == 1);
    ps2_object_t *trained = NULL;
    for (int t = 0; t < 1200; ++t) {
      assert(ps2_live_world_tick(w, 50) >= 0);
      if (trained == NULL) {
        for (int32_t id = first_new_id; id < w->registry.cursor; ++id) {
          ps2_object_t *candidate = ps2_func_332E60(&w->registry, id);
          if (candidate != NULL && candidate->owner == &w->players[1] &&
              candidate->master != NULL && candidate->master->unit_class == 4) {
            trained = candidate;
            break;
          }
        }
      }
      if (trained != NULL && hypotf(trained->x - rally_x,
                                    trained->y - rally_y) < 2.0f)
        break;
    }
    assert(trained != NULL && trained->master->unit_class == 4);
    assert(hypotf(trained->x - rally_x, trained->y - rally_y) < 2.0f);

    ps2_object_t *rally_berries = NULL;
    for (int dy = 3; dy <= 6 && rally_berries == NULL; ++dy)
      for (int dx = 0; dx <= 4 && rally_berries == NULL; dx = dx > 0 ? -dx : 1 - dx)
        if (empty_site(w, 70, rally_x + dx, rally_y + dy) == 1)
          rally_berries = ps2_live_world_spawn_unit(w, 0, 59, rally_x + dx,
                                                   rally_y + dy, 0.0f, 2);
    assert(rally_berries != NULL);
    assert(ps2_live_world_order(w, rally_berries, rally_berries->x,
                                rally_berries->y) == 1);
    assert(rally_tc->f168 == rally_berries->id &&
           rally_tc->f16A == rally_berries->master->id &&
           rally_tc->f15C == rally_berries->x &&
           rally_tc->f160 == rally_berries->y);
    assert(ps2_live_world_order(w, NULL, rally_x, rally_y) == 1);
    assert(rally_tc->f168 == -1 && rally_tc->f16A == -1);
    assert(ps2_live_world_order(w, rally_berries, rally_berries->x,
                                rally_berries->y) == 1);
    float initial_supply = rally_berries->carried_amount;
    assert(ps2_live_world_train_unit(w, rally_tc, 83) == 1);
    for (int t = 0; t < 2400 && rally_berries->carried_amount == initial_supply;
         ++t)
      assert(ps2_live_world_tick(w, 50) >= 0);
    assert(rally_berries->carried_amount < initial_supply);
    {
      /* Town bell: into the nearest place with room, and back to the berries. */
      ps2_object_t *workers[8];
      int count = 0, audible, inside = 0;
      ps2_live_cmd_t orders[40];
      for (int i = 0; i < w->players[1].objects.count && count < 8; ++i) {
        ps2_object_t *o = w->players[1].objects.items[i];
        ps2_action_state_t *a = o != NULL && o->fCC != NULL ? ps2_func_139860(o->fCC) : NULL;
        if (o != NULL && o->master != NULL && o->master->unit_class == 4 && o->state == 2 &&
            o->f1C == NULL && a != NULL && a->target == rally_berries)
          workers[count++] = o;
      }
      assert(count > 0);
      assert(ps2_live_world_select(w, rally_tc, 0) == 1);
      assert(ps2_live_world_ring_bell(w, &audible) == 2 && ps2_live_world_bell_rung(rally_tc));
      assert(orders[ps2_live_world_list_commands(w, orders, 40) - 2].icon == 0x3D);
      for (int i = 0; i < count; ++i)
        assert(workers[i]->f10E == rally_berries->id && ps2_func_26AD20(workers[i], 0x400) > 0);
      for (int t = 0; t < 600 && inside < count; ++t) {
        assert(ps2_live_world_tick(w, 50) >= 0);
        inside = 0;
        for (int i = 0; i < count; ++i)
          inside += workers[i]->f1C != NULL;
      }
      assert(inside == count);
      float before_bell = rally_berries->carried_amount;
      assert(ps2_live_world_ring_bell(w, &audible) == 1 && !ps2_live_world_bell_rung(rally_tc));
      for (int i = 0; i < count; ++i)
        assert(workers[i]->f1C == NULL && ps2_func_26AD20(workers[i], 0x400) == 0);
      for (int t = 0; t < 1200 && rally_berries->carried_amount == before_bell; ++t)
        assert(ps2_live_world_tick(w, 50) >= 0);
      assert(rally_berries->carried_amount < before_bell);
      /* The other button: only those of this building, and they go on too. */
      assert(ps2_live_world_back_to_work(w) == 0);
      assert(ps2_live_world_ring_bell(w, &audible) == 2);
      for (int t = 0, seen; t < 600; ++t) {
        assert(ps2_live_world_tick(w, 50) >= 0);
        for (seen = 0; seen < count && workers[seen]->f1C != NULL; ++seen) {}
        if (seen == count)
          break;
      }
      {
        const int listed = ps2_live_world_list_commands(w, orders, 40);
        int button = 0, own = 0;
        for (int i = 0; i < listed; ++i)
          button += orders[i].kind == PS2_LIVE_CMD_BACK_TO_WORK && orders[i].icon == 0x40;
        for (int i = 0; i < count; ++i)
          own += workers[i]->f1C == rally_tc;
        assert(own > 0 && button == 1);
        before_bell = rally_berries->carried_amount;
        assert(ps2_live_world_back_to_work(w) == 1);
        for (int i = 0; i < count; ++i)
          assert(workers[i]->f1C != rally_tc);
        for (int t = 0; t < 1200 && rally_berries->carried_amount == before_bell; ++t)
          assert(ps2_live_world_tick(w, 50) >= 0);
        assert(rally_berries->carried_amount < before_bell);
        assert(ps2_live_world_ring_bell(w, &audible) == 1); /* the bell was still on */
      }
      /* Another order while going to shelter: the bell no longer matters. */
      assert(ps2_live_world_ring_bell(w, &audible) == 2);
      assert(ps2_live_world_select(w, workers[0], 0) == 1);
      assert(ps2_live_world_order(w, NULL, workers[0]->x + 1.0f, workers[0]->y) == 1);
      assert(ps2_func_26AD20(workers[0], 0x400) == 0);
      assert(ps2_live_world_select(w, rally_tc, 0) == 1);
      assert(ps2_live_world_ring_bell(w, &audible) == 1);
      assert(ps2_live_world_order(w, rally_berries, rally_berries->x, rally_berries->y) == 1);
    }
    {
      /* Patrol: there and back more than once; a later order ends it. */
      ps2_object_t *guard = NULL;
      ps2_live_cmd_t orders[40];
      ps2_live_patrol_t route;
      float home, away, target;
      int turns = 0, n;
      for (int r = 1; r <= 12 && guard == NULL; ++r)
        for (int dy = -r; dy <= r && guard == NULL; ++dy)
          for (int dx = -r; dx <= r && guard == NULL; ++dx) {
            int clear = abs(dx) == r || abs(dy) == r;
            for (int k = 0; k <= 5 && clear; ++k)
              clear = empty_site(w, 70, rally_x + dx - k, rally_y + dy) == 1;
            if (clear)
              guard = ps2_live_world_spawn_unit(w, 1, 74, rally_x + dx, rally_y + dy, 0.0f, 2);
          }
      assert(guard != NULL);
      home = guard->x;
      away = home - 4.0f;
      assert(ps2_live_world_select(w, guard, 0) == 1);
      n = ps2_live_world_list_commands(w, orders, 40);
      {
        static const int kinds[] = {PS2_LIVE_CMD_GARRISON, PS2_LIVE_CMD_PATROL,
                                    PS2_LIVE_CMD_STANCE, PS2_LIVE_CMD_STANCE,
                                    PS2_LIVE_CMD_STANCE, PS2_LIVE_CMD_STANCE,
                                    PS2_LIVE_CMD_GUARD, PS2_LIVE_CMD_FOLLOW,
                                    PS2_LIVE_CMD_KILL};
        assert(n == 9 && orders[1].icon == 6);
        for (int i = 0; i < n; ++i)
          assert(orders[i].kind == kinds[i]);
        for (int i = 0; i < 4; ++i)
          assert(orders[2 + i].master_id == i);
      }
      assert(ps2_live_world_patrol_selected(w, guard->x + 0.5f, guard->y) == 0);
      assert(ps2_live_world_patrol_selected(w, away, guard->y) == 1);
      target = away;
      for (int t = 0; t < 2400 && turns < 5; ++t) {
        assert(ps2_live_world_tick(w, 50) >= 0);
        if (fabsf(guard->x - target) < 0.8f) {
          target = target == away ? home : away;
          ++turns;
        }
      }
      assert(turns == 5);
      assert(ps2_live_world_patrol_route(w, guard, &route) == 1 && route.count == 2 &&
             route.walking && route.flags & 2u);
      /* It leaves the route to fight and goes back to it afterwards. */
      {
        ps2_object_t *enemy = NULL;
        ps2_object_player_t *foe = &w->players[2];
        int8_t mine = w->players[1].relations[2], his = foe->relations[1];
        int fought = 0;
        w->players[1].relations[2] = foe->relations[1] = 3;
        w->diplomacy[1][2] = w->diplomacy[2][1] = 3;
        for (int dy = -3; dy <= 3 && enemy == NULL; ++dy)
          if (empty_site(w, 70, home - 2.0f, guard->y + dy) == 1)
            enemy = ps2_live_world_spawn_unit(w, 2, 83, home - 2.0f, guard->y + dy, 0.0f, 2);
        assert(enemy != NULL);
        int32_t enemy_id = enemy->id;
        for (int t = 0; t < 1200; ++t) {
          assert(ps2_live_world_tick(w, 50) >= 0);
          ps2_action_state_t *a = ps2_func_139860(guard->fCC);
          fought |= a != NULL && a->kind == 9;
          enemy = ps2_func_332E60(&w->registry, enemy_id);
          if (enemy == NULL || enemy->state > 2)
            break;
        }
        assert(fought);
        turns = 0;
        for (int t = 0; t < 2400 && turns < 3; ++t) {
          assert(ps2_live_world_tick(w, 50) >= 0);
          if (fabsf(guard->x - target) < 0.8f) {
            target = target == away ? home : away;
            ++turns;
          }
        }
        assert(turns == 3);
        w->players[1].relations[2] = mine;
        foe->relations[1] = his;
      }
      assert(ps2_live_world_order(w, NULL, home, guard->y) == 1);
      assert(ps2_live_world_patrol_route(w, guard, &route) == 0);
      /* Stop, stances, guard, follow and kill. */
      {
        ps2_behavior_state_t *mind = ((ps2_behavior_slot_t *)guard->fC8)->state;
        ps2_object_player_t *foe = &w->players[2];
        int8_t mine = w->players[1].relations[2], his = foe->relations[1];
        dc_live_commands_t view = {0};
        ps2_live_cmd_t page[DC_LIVE_COMMAND_PAGE_SIZE];
        ps2_object_t *enemy, *kept = NULL;
        ps2_ai_player_t *thinker;
        int32_t enemy_id, kept_id;
        float far, ey = guard->y;
        int16_t preview = -1;
        for (int t = 0; t < 400 && guard->fCC->head != NULL; ++t)
          assert(ps2_live_world_tick(w, 50) >= 0);
        n = ps2_live_world_list_commands(w, orders, 40);
        assert(orders[n - 1].kind == PS2_LIVE_CMD_KILL); /* nothing to stop */
        assert(ps2_live_world_order(w, NULL, away, guard->y) == 1);
        for (int t = 0; t < 20; ++t)
          assert(ps2_live_world_tick(w, 50) >= 0);
        n = ps2_live_world_list_commands(w, orders, 40);
        assert(orders[n - 1].kind == PS2_LIVE_CMD_STOP && orders[n - 1].icon == 3);
        assert(ps2_live_world_stop_selected(w) == 1);
        assert(guard->fCC->head == NULL);
        far = guard->x;
        for (int t = 0; t < 40; ++t)
          assert(ps2_live_world_tick(w, 50) >= 0);
        assert(fabsf(guard->x - far) < 0.2f && guard->x > away + 0.5f);

        /* No attack and stand ground do not go after an enemy in sight,
         * defensive and aggressive do; defensive comes back. */
        w->players[1].relations[2] = foe->relations[1] = 3;
        w->diplomacy[1][2] = w->diplomacy[2][1] = 3;
        assert(ps2_live_world_order(w, NULL, home, ey) == 1);
        for (int t = 0; t < 400 && guard->fCC->head != NULL; ++t)
          assert(ps2_live_world_tick(w, 50) >= 0);
        thinker = w->ai_players[2]; /* it would send a lone villager exploring */
        w->ai_players[2] = NULL;
        enemy = ps2_live_world_spawn_unit(w, 2, 83, home - 3.0f, ey, 0.0f, 2);
        assert(enemy != NULL);
        enemy_id = enemy->id;
        for (int stance = 3; stance >= 2; --stance) {
          assert(ps2_live_world_stance_selected(w, stance) == 1 && mind->f2E == stance);
          ps2_live_world_list_commands(w, orders, 40);
          assert(orders[2 + stance].icon == (stance == 3 ? 0x36 : 0x33));
          far = guard->x;
          for (int t = 0; t < 60; ++t)
            assert(ps2_live_world_tick(w, 50) >= 0);
          assert(fabsf(guard->x - far) < 0.7f && guard->x > home - 1.0f);
        }
        assert(ps2_live_world_stance_selected(w, 1) == 1);
        enemy->hitpoints = 1000.0f;
        for (int t = 0; t < 200 && enemy->hitpoints >= 1000.0f; ++t)
          assert(ps2_live_world_tick(w, 50) >= 0);
        assert(enemy->hitpoints < 1000.0f && mind->f44[0] == -1);
        enemy = ps2_func_332E60(&w->registry, enemy_id);
        assert(enemy != NULL && ps2_func_2742C0(enemy) == 1);
        for (int t = 0; t < 300; ++t)
          assert(ps2_live_world_tick(w, 50) >= 0);
        assert(fabsf(guard->x - mind->f154) <= 1.1f && fabsf(guard->x - home) <= 1.6f);
        w->players[1].relations[2] = mine;
        foe->relations[1] = his;
        w->diplomacy[1][2] = w->diplomacy[2][1] = mine == 3 ? 3 : w->diplomacy[1][2];
        w->ai_players[2] = thinker;

        /* It goes after whom it guards, and stops when told to. */
        kept = ps2_live_world_spawn_unit(w, 1, 83, away, ey, 0.0f, 2);
        assert(kept != NULL);
        kept_id = kept->id;
        assert(ps2_live_world_guard_selected(w, guard) == 0);
        assert(ps2_live_world_guard_selected(w, kept) == 1);
        assert(mind->f44[0] == 0x2BD && mind->f44[5] == kept_id);
        for (int t = 0; t < 200; ++t)
          assert(ps2_live_world_tick(w, 50) >= 0);
        assert(fabsf(guard->x - kept->x) < 4.2f && mind->f44[0] == 0x2BD);
        assert(ps2_live_world_stop_selected(w) == 1 && mind->f44[0] == -1);
        assert(ps2_live_world_follow_selected(w, kept) == 1 && mind->f44[0] == 0x2C8);
        assert(ps2_live_world_guard_selected(w, kept) == 1);

        /* Kill asks first; the order to guard ends with the unit. */
        int kill = 0;
        n = dc_live_commands_list(w, &view, page);
        while (kill < n && page[kill].kind != PS2_LIVE_CMD_KILL)
          ++kill;
        assert(kill < n && page[kill].icon == 0x3B);
        assert(dc_live_commands_activate(w, &view, kill, &preview) == 1);
        assert(dc_live_commands_list(w, &view, page) == 2 && view.cursor == 1 &&
               page[0].kind == PS2_LIVE_CMD_KILL_YES && page[1].kind == PS2_LIVE_CMD_KILL_NO);
        assert(dc_live_commands_activate(w, &view, 1, &preview) == 1);
        assert(guard->state == 2 && dc_live_commands_list(w, &view, page) > 2);
        assert(ps2_live_world_select(w, kept, 0) == 1);
        assert(ps2_live_world_kill_selected(w) == 1);
        for (int t = 0; t < 4; ++t)
          assert(ps2_live_world_tick(w, 50) >= 0);
        kept = ps2_func_332E60(&w->registry, kept_id);
        assert(kept == NULL || kept->state > 2);
        assert(mind->f44[0] == -1 && mind->f44[5] == -1);
        assert(ps2_live_world_select(w, guard, 0) == 1);
        assert(ps2_live_world_stance_selected(w, 0) == 1);
      }
      /* The market: a fee both ways, dearer when bought and cheaper when sold. */
      {
        ps2_object_player_t *me = &w->players[1];
        float *r = me->resources, kept[4], fee = r[78];
        ps2_object_t *market = NULL;
        dc_live_commands_t view = {0};
        ps2_live_cmd_t page[DC_LIVE_COMMAND_PAGE_SIZE];
        int16_t preview = -1;
        memcpy(kept, r, sizeof kept);
        assert(fabsf(fee - 0.3f) < 0.001f);
        r[0] = r[1] = r[2] = 150.0f;
        r[3] = 200.0f;
        assert(ps2_live_world_market_price(w, 1, 1, 0) == 70 &&
               ps2_live_world_market_price(w, 1, 0, 1) == 130 &&
               ps2_live_world_market_price(w, 1, 2, 1) == 169);
        assert(ps2_live_world_market_trade(w, 1, 1, 0) == 1 && r[1] == 50.0f && r[3] == 270.0f);
        assert(ps2_live_world_market_trade(w, 1, 1, 0) == 0);
        assert(ps2_live_world_market_price(w, 1, 1, 0) == 68);
        assert(ps2_live_world_market_trade(w, 1, 0, 1) == 1 && r[0] == 250.0f && r[3] == 140.0f);
        assert(ps2_live_world_market_price(w, 1, 0, 1) == 134);
        assert(ps2_live_world_market_trade(w, 1, 2, 1) == 0 && r[2] == 150.0f);
        for (int d = 4; d < 20 && market == NULL; ++d)
          for (int side = -d; side <= d && market == NULL; ++side)
            if (empty_site(w, 84, rally_x + d, rally_y + side) == 1)
              market = ps2_live_world_spawn_unit(w, 1, 84, rally_x + d, rally_y + side, 0.0f, 2);
        assert(market != NULL && ps2_live_world_select(w, market, 0) == 1);
        n = ps2_live_world_list_commands(w, orders, 40);
        assert(n >= 7 && orders[n - 1].kind == PS2_LIVE_CMD_KILL);
        for (int i = 0; i < 6; ++i)
          assert(orders[n - 7 + i].kind == PS2_LIVE_CMD_MARKET &&
                 orders[n - 7 + i].gold > 0 && orders[n - 7 + i].label[0] != '\0');
        assert(orders[n - 7].master_id == 1 && orders[n - 7].gold == 68 &&
               orders[n - 3].master_id == 4 && orders[n - 3].gold == 134 &&
               strstr(orders[n - 7].label, "68") != NULL);
        for (view.page = 0; view.page <= PS2_LIVE_PANEL_MORE; view.page += PS2_LIVE_PANEL_MORE) {
          int count = dc_live_commands_list(w, &view, page), hit = -1;
          for (int i = 0; i < count; ++i)
            if (page[i].kind == PS2_LIVE_CMD_MARKET && page[i].master_id == 0)
              hit = i;
          if (hit >= 0) { /* sells food, back to its first price */
            assert(dc_live_commands_activate(w, &view, hit, &preview) == 1);
            break;
          }
        }
        assert(r[0] == 150.0f && w->market_trades[0] == 0 && w->market_price[0] == 1.0f);
        assert(ps2_live_world_kill_selected(w) == 1);
        memcpy(r, kept, sizeof kept);
        assert(ps2_live_world_select(w, guard, 0) == 1);
      }
      /* Stances and tributes, through the panel. */
      {
        static const dc_options_t options = {40, 40, 1, DC_OPTIONS_SCROLL_INITIAL, 1, 0, 0, 0, 0, 0, 0};
        dc_live_menu_t menu;
        float *mine = w->players[1].resources, *theirs = w->players[2].resources;
        float kept_mine[4], kept_theirs[4];
        const float rate = mine[46];
        const uint8_t before = w->diplomacy[1][2];
        const uint8_t allied = w->session->world->player[1].fC58;
        int row = -1;
        memcpy(kept_mine, mine, sizeof kept_mine);
        memcpy(kept_theirs, theirs, sizeof kept_theirs);
        mine[0] = 1000.0f;
        mine[1] = 130.0f;
        dc_live_menu_open(&menu, w, &options);
        for (int i = 0; i < menu.player_count; ++i)
          if (menu.players[i] == 2)
            row = i;
        assert(row >= 0 && menu.diplomacy.popup == -1 && menu.diplomacy.rate == rate);
        menu.diplomacy.market = 1;
        menu.dialog = DC_LIVE_DIALOG_DIPLOMACY;
        menu.selected = row * 5; /* the list, and Ally in it */
        assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_CONTINUE);
        assert(menu.diplomacy.popup == row);
        menu.selected = DC_LIVE_DIPLOMACY_LIST + 2;
        assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_CONTINUE);
        assert(menu.diplomacy.popup == -1 && menu.diplomacy.stance[row] == 0 &&
               menu.selected == row * 5);
        menu.selected = row * 5 + 2; /* food, twice */
        (void)dc_live_menu_activate(&menu);
        (void)dc_live_menu_activate(&menu);
        menu.selected = row * 5 + 1; /* wood, more than there is */
        (void)dc_live_menu_activate(&menu);
        (void)dc_live_menu_activate(&menu);
        menu.selected = DC_LIVE_DIPLOMACY_ALLIED;
        (void)dc_live_menu_activate(&menu);
        {
          uint16_t *fb = calloc(640u * 448u, sizeof *fb);
          assert(fb != NULL);
          assert(dc_live_play_render_menu_host(w, data_path, 0, 0, fb, 640, 448, 640, &menu) == 0);
          dump_live_frame("diplomacy-tributes", fb);
          menu.selected = row * 5;
          (void)dc_live_menu_activate(&menu);
          assert(dc_live_play_render_menu_host(w, data_path, 0, 0, fb, 640, 448, 640, &menu) == 0);
          dump_live_frame("diplomacy-stances", fb);
          dc_live_menu_back(&menu);
          assert(menu.dialog == DC_LIVE_DIALOG_DIPLOMACY && menu.diplomacy.popup == -1);
          free(fb);
        }
        assert(w->diplomacy[1][2] == before && mine[0] == 1000.0f); /* not yet */
        menu.selected = DC_LIVE_DIPLOMACY_OK;
        assert(dc_live_menu_activate(&menu) == DC_LIVE_MENU_DIPLOMACY);
        assert(menu.dialog == DC_LIVE_DIALOG_NONE);
        assert(dc_live_menu_apply_diplomacy(&menu, w) == 1);
        assert(w->diplomacy[1][2] == 0 && w->players[1].diplomacy_stances[2] == 2);
        assert((w->session->world->player[1].fC58 != 0) == !allied);
        assert(fabsf(mine[0] - (1000.0f - 200.0f * (1.0f + rate))) < 0.01f &&
               fabsf(theirs[0] - kept_theirs[0] - 200.0f) < 0.01f);
        assert(fabsf(theirs[1] - kept_theirs[1] -
                     (rate > 0.3f ? 130.0f / (1.0f + rate) : 100.0f)) < 0.01f || mine[1] < 0.01f);
        assert(mine[1] >= -0.01f);
        /* The other way there is a message. */
        w->diplomacy[2][1] = 3;
        assert(ps2_live_world_set_stance(w, 2, 1, 1) == 1 && w->diplomacy[2][1] == 1);
        assert(strstr(w->chat_text, "Neutral") != NULL);
        assert(ps2_live_world_set_stance(w, 2, 1, 1) == 0);
        assert(ps2_live_world_tribute(w, 2, 1, 0, 50.0f, 0.0f) == 1);
        assert(strstr(w->chat_text, "50 food") != NULL);
        assert(ps2_live_world_set_stance(w, 2, 1, 3) == 1);
        assert(ps2_live_world_set_stance(w, 1, 2, before) == (before != 0));
        w->session->world->player[1].fC58 = allied;
        memcpy(mine, kept_mine, sizeof kept_mine);
        memcpy(theirs, kept_theirs, sizeof kept_theirs);
      }
    }
    {
      /* Units whose attack covers an area (2777A0) hurt what they attack. */
      static const int16_t area_units[] = {36, 280, 422, 548, 550, 558, 588};
      ps2_object_player_t *foe = &w->players[2];
      int8_t mine = w->players[1].relations[2], his = foe->relations[1];
      ps2_object_t *house = NULL;
      w->players[1].relations[2] = foe->relations[1] = 3;
      w->diplomacy[1][2] = w->diplomacy[2][1] = 3;
      float house_x = 0.0f, house_y = 0.0f;
      for (int r = 2; r <= 14 && house == NULL; ++r)
        for (int dy = -r; dy <= r && house == NULL; ++dy)
          for (int dx = -r; dx <= r && house == NULL; ++dx) {
            int clear = 1;
            for (int k = 0; k <= 6 && clear; k += 2)
              clear = empty_site(w, 70, rally_x + dx - k, rally_y + dy) == 1;
            if (clear) {
              house_x = rally_x + dx;
              house_y = rally_y + dy;
              house = ps2_live_world_spawn_unit(w, 2, 70, house_x, house_y, 0.0f, 2);
            }
          }
      assert(house != NULL);
      int32_t house_id = house->id;
      for (size_t k = 0; k < sizeof area_units / sizeof *area_units; ++k) {
        ps2_object_t *unit = ps2_live_world_spawn_unit(w, 1, area_units[k], house_x - 5.0f,
                                                       house_y, 0.0f, 2);
        assert(unit != NULL && unit->master->fFC > 0.0f);
        house = ps2_func_332E60(&w->registry, house_id);
        assert(house != NULL && house->state == 2);
        house->hitpoints = (float)house->master->hitpoints;
        assert(ps2_live_world_select(w, unit, 0) == 1);
        assert(ps2_live_world_order(w, house, house->x, house->y) == 1);
        for (int t = 0; t < 1200 && house->hitpoints >= (float)house->master->hitpoints; ++t)
          assert(ps2_live_world_tick(w, 50) >= 0);
        if (!(house->hitpoints < (float)house->master->hitpoints))
          printf("unit %d does no damage\n", area_units[k]);
        assert(house->hitpoints < (float)house->master->hitpoints);
        assert(unit->vtable->state3(unit) >= 0);
        for (int t = 0; t < 100; ++t)
          assert(ps2_live_world_tick(w, 50) >= 0);
      }
      house = ps2_func_332E60(&w->registry, house_id);
      if (house != NULL && house->state == 2)
        assert(house->vtable->state3(house) >= 0);
      w->players[1].relations[2] = mine;
      foe->relations[1] = his;
    }
    {
      /* Attack ground: a mangonel hurts whoever is there without a target. */
      ps2_object_t *mangonel = NULL, *victim = NULL;
      ps2_live_cmd_t orders[40];
      float hitpoints;
      int n;
      for (int r = 1; r <= 12 && mangonel == NULL; ++r)
        for (int dy = -r; dy <= r && mangonel == NULL; ++dy)
          for (int dx = -r; dx <= r && mangonel == NULL; ++dx)
            if (empty_site(w, 70, rally_x + dx, rally_y + dy) == 1 &&
                empty_site(w, 70, rally_x + dx + 5.0f, rally_y + dy) == 1)
              mangonel = ps2_live_world_spawn_unit(w, 1, 280, rally_x + dx, rally_y + dy, 0.0f, 2);
      assert(mangonel != NULL);
      victim = ps2_live_world_spawn_unit(w, 1, 83, mangonel->x + 5.0f, mangonel->y, 0.0f, 2);
      assert(victim != NULL);
      hitpoints = victim->hitpoints;
      assert(ps2_live_world_select(w, mangonel, 0) == 1);
      n = ps2_live_world_list_commands(w, orders, 40);
      /* All the stances, and neither guard nor follow. */
      assert(n == 6 && orders[0].kind == PS2_LIVE_CMD_ATTACK_GROUND &&
             orders[0].icon == 0x3C && orders[1].kind == PS2_LIVE_CMD_STANCE &&
             orders[4].kind == PS2_LIVE_CMD_STANCE && orders[4].master_id == 3 &&
             orders[5].kind == PS2_LIVE_CMD_KILL);
      assert(ps2_live_world_attack_ground(w, victim->x, victim->y) == 1);
      for (int t = 0; t < 1200 && victim->hitpoints == hitpoints; ++t)
        assert(ps2_live_world_tick(w, 50) >= 0);
      assert(victim->hitpoints < hitpoints);
      assert(ps2_live_world_order(w, NULL, mangonel->x + 1.0f, mangonel->y) == 1);
    }
    int32_t retired_ids[4] = {tc->id, -1, -1, -1};
    assert(tc->vtable->set_state(tc, 7) == 1);
    for (unsigned i = 0; i < 4; ++i)
      if (tc->child[i] != NULL) {
        assert(tc->child[i]->state == 7);
        assert(i < 3);
        retired_ids[i + 1] = tc->child[i]->id;
      }
    for (unsigned t = 0; t < 2; ++t)
      assert(ps2_live_world_tick(w, 50) >= 0);
    for (unsigned i = 0; i < 4; ++i) {
      assert(retired_ids[i] >= 0);
      const ps2_object_t *retired = ps2_func_332E60(&w->registry, retired_ids[i]);
      if (retired != NULL) {
        assert(retired->state >= 7 && retired->f130 == NULL);
        for (unsigned j = 0; j < 4; ++j)
          assert(retired->child[j] == NULL);
      }
    }
  }

  if (test_combat) {
    ps2_object_t *target = find_other_target(w, u);
    ps2_technology_attack_t atk = {.kind = 4, .amount = 8};
    float hp0;
    assert(target != NULL);
    hp0 = target->hitpoints;
    assert(ps2_func_195F40(target, 1.0f, 1, &atk, u->owner, u,
                           &w->combat_damage_view) == 1);
    assert(target->hitpoints < hp0);

    atk.amount = 5000;
    assert(ps2_func_195F40(target, 1.0f, 1, &atk, u->owner, u,
                           &w->combat_damage_view) == 1);
    assert(target->hitpoints <= 0.0f);
    assert(ps2_live_world_tick(w, 50) >= 0);
    assert(target->state >= 3);
  }

  fb16 = calloc(640u * 448u, sizeof(uint16_t));
  assert(fb16 != NULL);
  assert(dc_live_play_render_host(w, data_path, u->x, u->y, fb16, 640, 448,
                                  640) == 0);
  for (size_t i = 0; i < 640u * 448u; ++i) {
    if (fb16[i] != 0)
      ++nonzero;
  }
  assert(nonzero > 50000u);
  free(fb16);
  if (strcmp(label, "wallace_scn1") == 0) {
    check_menu_transitions();
    check_live_menus(w, data_path);
    check_control_groups(w, data_path);
    check_shortcuts(w, data_path);
    check_building_counts(w, data_path);
    check_native_trigger_conditions(w);
    check_message_history(w, data_path, elf_path);
    check_build_preview_placement(w);
    check_attack_alerts(w, u);
    check_alert_window(w, data_path, u->x, u->y);
  }

  assert(u->master->create != NULL);
  ps2_object_t *created = u->master->create(u->master, u->owner,
                                             10.0f, 12.0f, 2.5f);
  assert(created != NULL && created->z == ground_at(w, 10.0f, 12.0f) &&
         created->owner == u->owner &&
         ps2_func_332E60(&w->registry, created->id) == created);
  float terrain_height;
  assert(created->vtable->move(created, &w->derived_motion_view,
                                10.25f, 12.5f, created->z, &terrain_height) == 1);
  ps2_scn_slope_t slope = ps2_scn_tile_slope(created->tile->f04, 0.25f, 0.5f);
  float projected = ((1.0f + slope.bias) + 0.5f) - 0.25f;
  assert(created->x == 10.25f && created->y == 12.5f);
  assert(created->screen_x == 22 && created->ground_x == 22);
  assert(created->screen_y == ps2_func_123350(15.0f * (projected - created->z)));
  assert(created->ground_y == ps2_func_123350(15.0f * (projected - terrain_height)));

  const ps2_object_master_t *created_master = created->master;
  const ps2_graphic_t *damage_graphic =
      ps2_graphic_table_find(session->graphics, 3584);
  assert(damage_graphic != NULL && created->sprites != NULL);
  ps2_object_damage_graphic_t damage_entry = {
      .graphic = damage_graphic, .f04 = 25, .f05 = 1
  };
  ps2_object_master_t damage_master = *created_master;
  damage_master.hitpoints = 100;
  damage_master.size_x = damage_master.size_y = 0;
  damage_master.damage_graphics = &damage_entry;
  damage_master.damage_count = damage_master.damage_capacity = 1;
  float created_hp = created->hitpoints;
  created->master = &damage_master;
  created->hitpoints = 70;
  created->f34 = 0;
  assert(ps2_func_266430(created, &w->damage_view) == 1);
  ps2_sprite_node_t *damage_node = created->sprites->head;
  while (damage_node != NULL && damage_node->order != 0x5A)
    damage_node = damage_node->next;
  int16_t damage_x, damage_y;
  ps2_func_1D0350(30, 15, 0.25f, 0.5f, created->z,
                   &damage_x, &damage_y, 0, 0);
  assert(damage_node != NULL && damage_node->sprite != NULL);
  assert(damage_node->sprite->f04 == damage_x &&
         damage_node->sprite->f06 == damage_y);
  created->hitpoints = 100;
  assert(ps2_func_266430(created, &w->damage_view) == 1);
  created->master = created_master;
  created->hitpoints = created_hp;

  printf("ps2 live world (%s): spawned=%d skipped_eyecandy=%d moved=%.2f tiles "
         "pixels=%zu\n",
         label, w->spawn_count, w->skipped_eyecandy, dist, nonzero);
  check_signal_receiver(w);
  check_minimap_pulses(w);
  check_minimap_raster(w, data_path);

  assert(memcmp(template_tiles, session->world->map.tiles, template_bytes) == 0);
  ps2_live_world_release(w);
  w = ps2_live_world_create(session, elf_path);
  assert(w != NULL && w->map_copy.tiles != session->world->map.tiles);
  check_native_research_catalog(w);
  assert(memcmp(template_tiles, session->world->map.tiles, template_bytes) == 0);
  assert(w->map_copy.tiles[0].terrain == template_tiles[0].terrain);
  check_native_research_catalog(w);
  check_native_civ_research_fixture(w);
  check_live_native_technology_effect(w);
  check_live_native_resource_effects(w);
  check_live_native_upgrade(w);
  check_game_status(w, session);
  ps2_live_world_release(w);
  free(template_tiles);
  ps2_campaign_session_release(session);
}

static void verify_research_catalog(void) {
  size_t definitions_size = 0, effects_size = 0;
  uint8_t *definitions_data = ps2_campaign_load_resource(165, &definitions_size);
  uint8_t *effects_data = ps2_campaign_load_resource(166, &effects_size);
  ps2_technology_definition_t defs[428];
  ps2_technology_effect_record_t effects[438];
  int16_t definitions_count;
  int32_t effects_count;
  size_t command_capacity = effects_size / 11;
  ps2_technology_command_t *commands = calloc(command_capacity, sizeof(*commands));
  assert(definitions_data != NULL && effects_data != NULL && commands != NULL);
  assert(ps2_technology_parse_definitions(definitions_data, definitions_size, defs,
                                           428, &definitions_count) == 1);
  assert(definitions_count == 426);
  assert(defs[22].bytes[4] == 104 && defs[22].bytes[0x14] == 3 &&
         defs[22].bytes[0x1A] == 50 && defs[22].bytes[0x3C] == 1 &&
         defs[22].bytes[0x20] == 25 && defs[22].bytes[0x22] == 22 &&
         defs[22].bytes[0x36] == 109);
  assert(defs[381].bytes[4] == 102 && defs[381].bytes[0x10] == 1);
  assert(ps2_technology_parse_effects(effects_data, effects_size, effects, 438,
                                      commands, command_capacity, &effects_count) == 1);
  assert(effects_count == 438 && effects[22].count == 3);
  assert(effects[22].commands[0].opcode == 4 && effects[22].commands[0].unit == -1 &&
         effects[22].commands[0].unit_class == 4 && effects[22].commands[0].value == 15.0f);
  assert(effects[379].count == 4 && effects[379].commands[0].attribute == 104);
  assert(effects[335].count == 16 && effects[335].commands[0].attribute == 12 &&
         effects[335].commands[0].value == 0.0f);
  assert(ps2_technology_parse_definitions(definitions_data, definitions_size - 1, defs,
                                           428, &definitions_count) < 0);
  assert(ps2_technology_parse_effects(effects_data, effects_size - 1, effects, 438,
                                      commands, command_capacity, &effects_count) < 0);
  free(commands);
  free(effects_data);
  free(definitions_data);
}

/* Edge scrolling follows the clamped cursor (4..636, 4..444) at the screen
 * borders, including over the resource bar and the bottom panel. */
static void check_edge_scroll(void) {
  int dx, dy;
  dc_live_play_edge_scroll(4, 200, &dx, &dy);
  assert(dx == -1 && dy == 0);
  dc_live_play_edge_scroll(636, 200, &dx, &dy);
  assert(dx == 1 && dy == 0);
  dc_live_play_edge_scroll(320, 4, &dx, &dy);
  assert(dx == 0 && dy == -1);
  dc_live_play_edge_scroll(320, 444, &dx, &dy);
  assert(dx == 0 && dy == 1);
  dc_live_play_edge_scroll(4, 444, &dx, &dy);
  assert(dx == -1 && dy == 1);
  dc_live_play_edge_scroll(320, 200, &dx, &dy);
  assert(dx == 0 && dy == 0);
  dc_live_play_edge_scroll(320, 0x12F + 20, &dx, &dy);
  assert(dx == 0 && dy == 0);
}

/* Bytes the process holds, or 0 where the allocator cannot tell. */
static size_t heap_in_use(void) {
#if defined(__has_feature)
#if __has_feature(address_sanitizer)
  return 0;
#endif
#endif
#if defined(__APPLE__)
  malloc_statistics_t stats = {0};
  malloc_zone_statistics(NULL, &stats);
  return stats.size_in_use;
#else
  return 0;
#endif
}

static void compare_worlds(const ps2_live_world_t *a, const ps2_live_world_t *b) {
  assert(a->registry.count == b->registry.count &&
         a->registry.capacity == b->registry.capacity &&
         a->spawn_count == b->spawn_count &&
         a->triggers_fired == b->triggers_fired && a->outcome == b->outcome);
  for (int i = 0; i < a->registry.capacity; ++i) {
    const ps2_object_t *x = a->registry.objects[i], *y = b->registry.objects[i];
    assert((x == NULL) == (y == NULL));
    if (x != NULL)
      assert(x->id == y->id && x->master->id == y->master->id &&
             x->x == y->x && x->y == y->y && x->z == y->z &&
             x->hitpoints == y->hitpoints && x->state == y->state &&
             x->owner->number == y->owner->number);
  }
  for (int p = 0; p < (int)a->registry.player_count; ++p) {
    assert(memcmp(a->player_resources[p], b->player_resources[p],
                  PS2_LIVE_PLAYER_RESOURCE_COUNT * sizeof(float)) == 0);
    for (int m = 0; m < PS2_OBJECT_MASTER_LIMIT; ++m) {
      const ps2_object_master_t *x = a->players[p].master[m];
      const ps2_object_master_t *y = b->players[p].master[m];
      assert((x == NULL) == (y == NULL));
      if (x == NULL)
        continue;
      assert(x->id == y->id && x->hitpoints == y->hitpoints &&
             x->speed == y->speed && x->build_time == y->build_time &&
             x->attack_count == y->attack_count &&
             x->armor_count == y->armor_count &&
             (x->attack_count == 0 ||
              memcmp(x->attacks, y->attacks,
                     (size_t)x->attack_count * sizeof(*x->attacks)) == 0) &&
             (x->armor_count == 0 ||
              memcmp(x->armor, y->armor,
                     (size_t)x->armor_count * sizeof(*x->armor)) == 0));
    }
  }
  assert(memcmp(a->obs_grid_tiles, b->obs_grid_tiles,
                a->obs_grid.tile_count * sizeof(*a->obs_grid_tiles)) == 0);
  assert(memcmp(a->visibility_tiles, b->visibility_tiles,
                a->visibility_tile_count * sizeof(*a->visibility_tiles)) == 0);
}

/* A grid built now equals one that followed every obstruction change, so
 * building it on the first lookup cannot alter a route. */
static void check_lazy_path_grids(ps2_live_world_t *w) {
  const ps2_path_cache_view_t *live = ps2_path_cache_view(w->path_cache);
  ps2_path_cache_owned_t *fresh_cache =
      ps2_path_cache_create(&w->map_copy, &w->obs_grid, &w->region_view);
  const ps2_path_cache_view_t *fresh = ps2_path_cache_view(fresh_cache);
  assert(live != NULL && live->count > 0 && fresh != NULL && fresh->count == 0);
  for (int i = 0; i < live->count; ++i) {
    const ps2_path_grid_view_t *old = live->items[i];
    ps2_path_grid_view_t *built = NULL;
    assert(ps2_func_1D7BF0(fresh, old->costs, old->cost_count, &built) == 1 &&
           built != NULL && built != old);
    for (int l = 0; l < 4; ++l) {
      const ps2_path_grid_level_t *a = &old->levels[l], *b = &built->levels[l];
      assert(a->column_count == b->column_count && a->row_count == b->row_count);
      for (size_t x = 0; x < a->column_count; ++x)
        for (size_t y = 0; y < a->row_count; ++y)
          assert(a->columns[x][y * 2] == b->columns[x][y * 2]);
    }
  }
  assert(fresh->count == live->count);
  ps2_path_cache_release(fresh_cache);
}

static void check_small_graphic_cache(ps2_live_world_t *w, const char *data_path) {
  static uint16_t full[640 * 448], limited[640 * 448];
  int cursor = 0;
  ps2_object_t *unit = ps2_live_world_next_player_unit(w, &cursor);
  assert(unit != NULL);
  assert(dc_live_play_render_host(w, data_path, unit->x, unit->y, full,
                                  640, 448, 640) == 0);
  dc_live_play_set_cache_limit_host(64u * 1024u);
  assert(dc_live_play_render_host(w, data_path, unit->x, unit->y, limited,
                                  640, 448, 640) == 0);
  dc_live_play_set_cache_limit_host(0);
  assert(memcmp(full, limited, sizeof full) == 0);
  for (int segments = 1; segments <= 9; segments += 4) {
    dc_live_play_set_cache_pool_host(segments);
    dc_live_play_set_cache_limit_host(segments == 1 ? 64u * 1024u : 0);
    memset(limited, 0, sizeof limited);
    assert(dc_live_play_render_host(w, data_path, unit->x, unit->y, limited,
                                    640, 448, 640) == 0);
    assert(memcmp(full, limited, sizeof full) == 0);
  }
  dc_live_play_set_cache_limit_host(0);
  dc_live_play_set_cache_pool_host(0);
}

/* The world that the console plays: it takes the session's map and drops the
 * definitions it no longer needs, yet must play like the ordinary one. */
static void check_consuming_world(const char *data_path, const char *elf_path,
                                  ps2_campaign_record_t *rec,
                                  const ps2_los_tables_t *los) {
  char msg[128];
  size_t in_use[4];
  ps2_campaign_session_t *plain_session, *session;
  ps2_live_world_t *plain, *w;
  plain_session = ps2_campaign_session_load(rec, 0, los, msg, sizeof msg);
  session = ps2_campaign_session_load(rec, 0, los, msg, sizeof msg);
  assert(plain_session != NULL && session != NULL);
  ps2_func_119858(1);
  plain = ps2_live_world_create(plain_session, elf_path);
  ps2_func_119858(1);
  w = ps2_live_world_create_consuming(session, elf_path);
  assert(plain != NULL && w != NULL && plain_session->world->map.tiles != NULL);
  compare_worlds(plain, w);
  ps2_func_119858(1);
  for (int i = 0; i < 300; ++i)
    assert(ps2_live_world_tick(plain, 33) >= 0);
  ps2_func_119858(1);
  for (int i = 0; i < 300; ++i)
    assert(ps2_live_world_tick(w, 33) >= 0);
  compare_worlds(plain, w);
  check_lazy_path_grids(w);
  check_small_graphic_cache(w, data_path);
  ps2_live_world_release(plain);
  ps2_campaign_session_release(plain_session);
  ps2_live_world_release(w);
  ps2_campaign_session_release(session);

  /* Loading, playing and leaving again must return every byte: on the console
   * a few lost route points per game split the heap until nothing loaded. */
  for (int round = 0; round < 4; ++round) {
    int cursor = 0, moved = 0;
    ps2_object_t *unit;
    session = ps2_campaign_session_load(rec, 0, los, msg, sizeof msg);
    assert(session != NULL);
    w = ps2_live_world_create_consuming(session, elf_path);
    assert(w != NULL);
    unit = ps2_live_world_next_player_unit(w, &cursor);
    assert(unit != NULL);
    assert(ps2_live_world_select(w, unit, 0) == 1);
    assert(ps2_live_world_order(w, NULL, unit->x + 3.0f, unit->y + 1.0f) == 1);
    for (int i = 0; i < 60 && moved == 0; ++i) {
      assert(ps2_live_world_tick(w, 33) >= 0);
      for (int n = 0; n < PS2_PATH_NODE_COUNT; ++n)
        moved += w->path_pools.nodes[n].vectors != NULL;
    }
    assert(moved > 0); /* released while units still own routes */
    ps2_live_world_release(w);
    ps2_campaign_session_release(session);
    in_use[round] = heap_in_use();
  }
  assert(in_use[3] <= in_use[1]);
}

/* 2C4A80/14B320: a villager under attack runs and then goes back to work, but
 * fights a wolf; a unit that cannot fight runs too. */
static void check_villager_flight(ps2_campaign_record_t *barbarossa,
                                  const ps2_los_tables_t *los,
                                  const char *elf_path) {
  char msg[128];
  ps2_campaign_session_t *session =
      ps2_campaign_session_load(barbarossa, 3, los, msg, sizeof msg);
  ps2_live_world_t *w = ps2_live_world_create_consuming(session, elf_path);
  ps2_object_t *worker = NULL, *tree = NULL, *foe, *wolf;
  const ps2_behavior_slot_t *mind;
  float x = 0.0f, y = 0.0f, far_away = 0.0f, hitpoints;
  int enemy = 0, queued = 0, i, attacked = 0;
  assert(w != NULL);
  for (int p = 2; (size_t)p < w->registry.player_count; ++p)
    if (enemy == 0 && w->diplomacy[w->active_player][p] == 3)
      enemy = p;
  for (int ty = 70; ty < 160 && worker == NULL; ty += 3)
    for (int tx = 10; tx < 60 && worker == NULL; tx += 3)
      if (empty_site(w, 70, tx + 0.5f, ty + 0.5f) == 1 &&
          empty_site(w, 70, tx + 4.5f, ty + 0.5f) == 1 &&
          empty_site(w, 70, tx + 8.5f, ty + 0.5f) == 1) {
        x = tx + 4.5f; y = ty + 0.5f;
        tree = ps2_live_world_spawn_unit(w, 0, 349, x - 1.0f, y, 0.0f, 2);
        worker = ps2_live_world_spawn_unit(w, 1, 83, x, y, 0.0f, 2);
      }
  assert(worker != NULL && tree != NULL && enemy != 0);
  mind = worker->fC8;
  worker->hitpoints = 1000.0f;
  ps2_live_world_select(w, worker, 0);
  assert(ps2_live_world_order(w, tree, tree->x, tree->y) == 1);
  run_ticks(w, 200);
  assert(worker->carried_amount > 0.0f && mind->state->f44[2] == 0x265);
  /* 2BC490 makes an explorer of any soldier without a group, even one that is
   * fighting, but takes a scout first. */
  assert(ps2_live_world_spawn_unit(w, enemy, 448, x + 3.0f, y + 12.0f, 0.0f, 2) != NULL);
  foe = ps2_live_world_spawn_unit(w, enemy, 4, x + 3.0f, y, 0.0f, 2);
  ps2_func_119858(3); /* one of five arrows misses */
  hitpoints = worker->hitpoints;
  for (i = 0; i < 400 && far_away < 1.5f; ++i) {
    run_ticks(w, 1);
    queued |= mind->state->f31 != 0;
    if (i % 40 == 39 && worker->hitpoints == hitpoints) { /* its computer called it home first */
      assert(ps2_live_world_destroy_object(w, foe) >= 0);
      foe = ps2_live_world_spawn_unit(w, enemy, 4, x + 3.0f, y, 0.0f, 2);
    }
    if (hypotf(worker->x - x, worker->y - y) > far_away)
      far_away = hypotf(worker->x - x, worker->y - y);
  }
  printf("villager flight: hp %.0f->%.0f, %d ticks, %.2f tiles, queued %d\n", hitpoints,
         worker->hitpoints, i, far_away, queued);
  assert(worker->hitpoints < hitpoints && far_away >= 1.5f && queued);
  foe->hitpoints = 0.0f;
  foe->state = 3;
  for (i = 0; i < 1200; ++i) {
    const ps2_action_state_t *action = ps2_func_139860(worker->fCC);
    run_ticks(w, 1);
    if (action != NULL && action->kind == 0x6E && mind->state->f44[2] == 0x265 &&
        hypotf(worker->x - tree->x, worker->y - tree->y) < 1.5f)
      break;
  }
  printf("back at the tree after %d ticks\n", i);
  assert(i < 1200);
  wolf = ps2_live_world_spawn_unit(w, 0, 126, x + 1.0f, y + 1.0f, 0.0f, 2);
  assert(wolf != NULL);
  assert(ps2_func_13A280(wolf, worker, -1, worker->x, worker->y, worker->z,
                         &w->action_queue_view) >= 0);
  for (i = 0; i < 1500 && wolf->state <= 2; ++i) {
    run_ticks(w, 1);
    attacked |= wolf->hitpoints < 25.0f;
  }
  printf("wolf: state %d hp %.0f after %d ticks\n", wolf->state, wolf->hitpoints, i);
  assert(attacked && wolf->state > 2);
  ps2_live_world_release(w);
  ps2_campaign_session_release(session);
}

/* The Shift-JIS glyphs are not resident; no language may ask for them. */
static void check_unloaded_font_range(void) {
  static uint16_t pixels[64 * 64];
  ps2_surface_t surface = {pixels, 64, 64, 64};
  FILE *capture = tmpfile();
  char line[256];
  int languages = 0, saved = dup(STDERR_FILENO), selected = ps2_ui_language();
  assert(capture != NULL && saved >= 0);
  fflush(stderr);
  assert(dup2(fileno(capture), STDERR_FILENO) >= 0);
  for (int language = 0; language < PS2_LANGUAGE_COUNT; ++language) {
    if (ps2_ui_select_language("build/disc/LANG", language) < 0)
      break;
    for (int font = 0; font <= 5; ++font)
      for (int c = 1; c < 256; ++c) {
        const char text[2] = {(char)c, 0};
        (void)ps2_ui_text_width(font, text);
        ps2_ui_draw_text(&surface, font, 8, 8, text, 0xFFFF, 0);
      }
    for (int id = 0; id < 0x10000; ++id)
      (void)ps2_ui_text_width(1, ps2_ui_string(id));
    ++languages;
  }
  fflush(stderr);
  assert(dup2(saved, STDERR_FILENO) >= 0);
  close(saved);
  assert(languages == PS2_LANGUAGE_COUNT);
  assert(ps2_ui_ptr(0x3A9F40u, 1) == NULL && ps2_ui_ptr(0x47BDDFu, 1) == NULL &&
         ps2_ui_ptr(0x3A9F3Fu, 1) != NULL && ps2_ui_ptr(0x47BDE0u, 1) != NULL);
  rewind(capture);
  while (fgets(line, sizeof line, capture) != NULL)
    assert(strstr(line, "Shift-JIS") == NULL);
  fclose(capture);
  assert(ps2_ui_select_language("build/disc/LANG", selected) == 0);
}

/* The error notice's button frame must be closed at its four corners. */
static void check_error_button_frame(void) {
  static uint16_t fb[640 * 448];
  const dc_live_menu_t menu = {.dialog = DC_LIVE_DIALOG_ERROR};
  int left = 640, right = -1, top = 448, bottom = -1;
  assert(dc_live_play_render_error(fb, 640, 640, 448, "x") == 0);
  for (int y = 0; y < 448; ++y)
    for (int x = 0; x < 640; ++x)
      if (dc_live_menu_hit(&menu, x, y) == 0) {
        if (x < left) left = x;
        if (x > right) right = x;
        if (y < top) top = y;
        if (y > bottom) bottom = y;
      }
  assert(right > left && bottom > top);
  assert(left + right + 1 == 640 && top >= 330); /* clear of the message */
  for (int x = left; x <= right; ++x)
    assert(fb[top * 640 + x] == 0xFFFF && fb[bottom * 640 + x] == 0xFFFF);
  for (int y = top; y <= bottom; ++y)
    assert(fb[y * 640 + left] == 0xFFFF && fb[y * 640 + right] == 0xFFFF);
}

int main(int argc, char **argv) {
  static genie_entry_t table[GENIE_ENTRY_COUNT];
  static ps2_resource_t res[GENIE_ENTRY_COUNT];
  ps2_math_tables_t math;
  ps2_campaign_info_t info_joan, info_wallace, info_genghis;
  ps2_campaign_record_t rec_joan, rec_wallace, rec_genghis;
  ps2_los_tables_t *los;
  FILE *alldata, *elf;
  long sz;

  check_edge_scroll();
  check_command_buffer();
  check_command_submission();
  check_command_slot_setup();
  check_command_session_reset();
  check_tutorial_player_setup();
  check_signal_slot_setup();
  check_native_minimap_matrix();
  check_trigger_target_sets();
  check_native_count_lists();
  check_native_effect_area();
  check_trigger_timer_pause();
  check_trigger_save_resume();
  check_score_table();
  check_score_team_tie();
  check_score_history();

  if (argc < 3) {
    fprintf(stderr, "usage: %s ALL_DATA.BIN AGE2.ELF\n", argv[0]);
    return 1;
  }

  check_native_selection_geometry();
  assert(ps2_math_tables_load(&math, argv[2]) == 0);
  assert(math.atan_table[512] != 0.0f && math.half_sine[512] != 0.0f);
  assert(math.diagonal_costs[1] == 22 && math.diagonal_costs[2] == 45);

  archive_path = argv[1];
  alldata = fopen(argv[1], "rb");
  elf = fopen(argv[2], "rb");
  assert(alldata != NULL && elf != NULL);
  assert(fseek(alldata, 0, SEEK_END) == 0 && (sz = ftell(alldata)) > 0);
  assert(genie_load_table(elf, (uint64_t)sz, table) == 0);
  los = load_los_tables(elf);
  assert(ps2_ui_load(argv[2]) == 0);

  for (unsigned i = 0; i < GENIE_ENTRY_COUNT; ++i) {
    res[i].size = table[i].size;
    res[i].start_sector = table[i].start_sector;
    res[i].sector_count = table[i].sector_count;
  }
  assert(ps2_campaign_runtime_init(res, GENIE_ENTRY_COUNT, file_reader,
                                   alldata) == 0);
  verify_research_catalog();

  /* cam8 = index 4 (wallace_scn1), cam1 = index 0 (joan_scn1). */
  assert(ps2_func_188C20(&info_wallace, 4) == 1);
  assert(ps2_func_188C20(&info_joan, 0) == 1);
  ps2_func_342820(&rec_wallace);
  ps2_func_342900(&rec_wallace, &info_wallace);
  ps2_func_342820(&rec_joan);
  ps2_func_342900(&rec_joan, &info_joan);

  verify_scenario("wallace_scn1", argv[1], argv[2], &rec_wallace, los, 0);
  verify_scenario("joan_scn1", argv[1], argv[2], &rec_joan, los, 1);
  assert(ps2_func_188C20(&info_genghis, 2) == 1);
  ps2_func_342820(&rec_genghis);
  ps2_func_342900(&rec_genghis, &info_genghis);
  rec_wallace.unlocked = 2;
  memset(rec_wallace.status, 1, sizeof rec_wallace.status);
  check_single_player_missions(&rec_wallace, los, argv[2]);
  rec_genghis.unlocked = 1;
  memset(rec_genghis.status, 1, sizeof rec_genghis.status);
  check_ai_script_events(&rec_genghis, los, argv[2]);
  assert(ps2_func_188C20(&info_genghis, 3) == 1);
  ps2_func_342820(&rec_genghis);
  ps2_func_342900(&rec_genghis, &info_genghis);
  rec_genghis.unlocked = 3;
  memset(rec_genghis.status, 1, sizeof rec_genghis.status);
  check_gate_and_gaia_ships(argv[1], &rec_genghis, los, argv[2]);
  check_villager_flight(&rec_genghis, los, argv[2]);
  check_consuming_world(argv[1], argv[2], &rec_joan, los);
  check_consuming_world(argv[1], argv[2], &rec_wallace, los);
  check_unloaded_font_range();
  check_error_button_frame();

  ps2_campaign_runtime_shutdown();
  ps2_los_tables_release(los);
  fclose(elf);
  fclose(alldata);
  puts("ps2 live world: OK (research catalog, scenario spawn, LOS, move/order, "
       "gather, audio cues, drag, combat, render)");
  return 0;
}
