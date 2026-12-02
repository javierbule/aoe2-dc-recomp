#include "../src/dc_live_play.h"
#include "../src/drs.h"
#include "../src/genie_data.h"
#include "../src/ps2_campaign.h"
#include "../src/ps2_combat.h"
#include "../src/ps2_live_world.h"
#include "../src/ps2_technology.h"
#include "../src/ps2_triggers.h"
#include "../src/ps2_ui.h"

#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint16_t emitted_sample;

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
}

static void check_message_history(ps2_live_world_t *w, const char *data_path) {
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

  assert(empty != NULL && filled != NULL);
  ps2_triggers_release(w);
  w->session->world->triggers =
      (ps2_scn_triggers_t){.count = 1, .triggers = &trigger};
  assert(ps2_triggers_init(w) == 0);
  assert(ps2_triggers_tick(w, 250) == 1);
  assert(strcmp(ps2_live_world_message(w, w->message_count - 1),
                 chat.text) == 0);
  assert(w->message_count == before + 1);
  assert(ps2_triggers_tick(w, 13000) == 0);
  assert(w->instruction_text[0] == '\0');
  assert(strcmp(ps2_live_world_message(w, w->message_count - 1),
                 chat.text) == 0);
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
  const dc_options_t options = {40, 40, 1, DC_OPTIONS_SCROLL_INITIAL, 1};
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
      menu.playtime_ms = (12u * 3600u + 34u * 60u + 56u) * 1000u;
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
      menu.playtime_ms += 1000u;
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
      /* 2432C0 command grid: (0x17 + col * 0x28, 0x137 + row * 0x28). */
      if (fb[(0x137 + 1 + y) * 640 + 0x17 + 1 + x] == want)
        ++matched;
    }
  }
  assert(opaque > 300u && matched == opaque);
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

static void verify_delivery(ps2_live_world_t *w, ps2_object_t *worker,
                             ps2_object_t *source, int resource) {
  float *balance = &worker->owner->resources[resource];
  float before = *balance, supply = source->carried_amount, load = 0.0f;
  const int hunting = source->master->id == 65;
  int32_t first_spawn = w->next_spawn_id, missile_id = -1;
  float launch_x = 0.0f, launch_y = 0.0f;
  int flew = 0;
  if (hunting)
    assert(source->hitpoints > 0.0f);
  for (int t = 0; t < 2400 && *balance == before; ++t) {
    load = worker->carried_amount;
    assert(ps2_live_world_tick(w, 50) >= 0);
    if (hunting && !flew) {
      for (int32_t i = first_spawn; i < w->next_spawn_id; ++i) {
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
            ps2_live_world_site_clear(w, 70, x, y) != 1)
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

static void check_terrain_coverage(ps2_live_world_t *world, const char *data_path) {
  ps2_live_world_t *view = malloc(sizeof *view);
  ps2_scn_tile_t *tiles = calloc(64u * 64u, sizeof *tiles);
  uint16_t *fb = calloc(640u * 448u, sizeof *fb);
  assert(view != NULL && tiles != NULL && fb != NULL);
  *view = *world;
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
      unsigned changed = 0;
      for (int y = 0; y < 448; ++y)
        for (int x = 0; x < 640; ++x)
          if (base[y * 640 + x] != preview_fb[y * 640 + x]) {
            assert(y >= 41 && y < 303);
            assert(preview_fb[y * 640 + x] == white);
            ++changed;
          }
      assert(changed >= 100);
      for (int p = 0; p < 4; ++p)
        assert(preview_fb[preview.points[p][1] * 640 + preview.points[p][0]] == white);
      if (i == 2)
        dump_live_frame("live-build-109", preview_fb);
    }
    assert(dc_live_play_render_build_host(view, data_path, 32, 32, base,
                                          640, 448, 640, -1, 320, 303) == 0);
    assert(dc_live_play_render_build_host(view, data_path, 32, 32, preview_fb,
                                          640, 448, 640, 109, 320, 303) == 0);
    assert(memcmp(base, preview_fb, 640u * 448u * sizeof *base) == 0);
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
    int objects = w->registry.count, spawn_id = w->next_spawn_id;
    w->object_pool.next = PS2_POOL_NORMAL_COUNT;
    w->object_pool.recycled = w->object_pool.remaining = 0;
    assert(ps2_live_world_place_building(w, 70, preview.world_x,
                                        preview.world_y) == -1);
    assert(w->registry.count == objects && w->next_spawn_id == spawn_id &&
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

static void verify_scenario(const char *label, const char *data_path,
                            const char *elf_path, ps2_campaign_record_t *rec,
                            const ps2_los_tables_t *los, int test_combat) {
  char msg[128];
  ps2_campaign_session_t *session;
  ps2_live_world_t *w;
  ps2_object_t *u, *cycled, *picked;
  float start_x, start_y, dist;
  uint16_t *fb16;
  size_t nonzero = 0;
  int cursor = 0;

  session = ps2_campaign_session_load(rec, 0, los, msg, sizeof(msg));
  assert(session != NULL && session->world != NULL);

  w = ps2_live_world_create(session, elf_path);
  assert(w != NULL);
  assert(w->spawn_count > 100);
  assert(w->players[1].objects.count > 0);
  assert(w->visibility[1] != NULL);
  assert(w->graphic_sound_view.sound_count == 512u);
  check_visibility_retention(w);
  check_terrain_coverage(w, data_path);

  cycled = ps2_live_world_next_player_unit(w, &cursor);
  assert(cycled != NULL && cycled->owner == &w->players[1]);

  u = find_mobile_player_unit(w, 1);
  assert(u != NULL);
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
  assert(ps2_live_world_order(w, NULL, start_x + 3.0f, start_y + 1.0f) == 1);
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
    /* Original data: villagers use circular obstruction kind 5. */
    assert(vil->obstruction != NULL && vil->obstruction->kind == 5);

    ps2_live_cmd_t cmds[6];
    assert(ps2_live_world_select(w, tc, 0) == 1);
    int ncmds = ps2_live_world_list_commands(w, cmds, 6);
    assert(ncmds == 1 && cmds[0].kind == PS2_LIVE_CMD_TRAIN &&
           cmds[0].master_id == 83);
    for (int i = 0; i < ncmds; ++i) {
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
      for (int y = 58; y <= 59; ++y)
        for (int x = 338; x <= 361; ++x)
          assert(selected_fb[y * 640 + x] == (x <= 350 ? 0x07E0u : 0xF800u));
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
    for (int t = 0; t < 560; ++t)
      assert(ps2_live_world_tick(w, 50) >= 0);
    assert(w->players[1].objects.count == before_units + 1);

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
    ncmds = ps2_live_world_list_commands(w, cmds, 6);
    assert(ncmds == 6 && cmds[0].kind == PS2_LIVE_CMD_BUILD &&
           cmds[5].kind == PS2_LIVE_CMD_BUILD);
    int bld_id = ps2_live_world_place_building(w, 70, site_x, site_y);
    assert(bld_id > 0);
    ps2_object_t *house = ps2_func_332E60(&w->registry, bld_id);
    assert(house != NULL && house->state == 0);
    assert(house->master->construction_graphic_id >= 0);
    assert(house->graphic ==
           w->graphic_view.graphics[house->master->construction_graphic_id]);
    assert(house->graphic != house->master->standing_graphic &&
           house->hitpoints == 1.0f);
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
      house->state = 5;
      assert(dc_live_play_render_host(w, data_path, house->x, house->y,
                                      without_site, 640, 448, 640) == 0);
      house->state = 0;
      int different = 0;
      for (int y = 70; y < 230; ++y)
        for (int x = 220; x < 420; ++x)
          different += with_site[y * 640 + x] != without_site[y * 640 + x];
      assert(different > 0);
      free(with_site);
      free(without_site);
    }
    for (int t = 0; t < 600 && house->state == 0; ++t)
      assert(ps2_live_world_tick(w, 50) >= 0);
    if (house->state != 2)
      fprintf(stderr,
              "build: state=%u construction=%.2f hp=%.2f worker_actions=%p\n",
              (unsigned)house->state, house->construction, house->hitpoints,
              vil->f14C != NULL ? (void *)vil->f14C->head : NULL);
    assert(house->state == 2);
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
            if (ps2_live_world_site_clear(w, 70, x, y) == 1)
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

    ps2_object_t *sheep = NULL;
    for (int dy = -6; dy <= 6 && sheep == NULL; ++dy) {
      for (int dx = -6; dx <= 6 && sheep == NULL; ++dx) {
        float x = vil->x + dx, y = vil->y + dy, distance;
        ps2_object_t *dropoff = NULL;
        if (ps2_live_world_site_clear(w, 70, x, y) != 1)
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
    upper->z = 1.0f;
    /* func_1D0350 orientation: upper -> (320, 157), lower -> (320, 187),
     * outside -> (350, 172). */
    assert(dc_live_play_select_drag(w, 10, 10, 323, 192, 317, 150) == 1);
    assert(w->selected_count == 2 && w->selected_ids[0] == upper->id &&
           w->selected_ids[1] == lower->id);
    assert(dc_live_play_select_drag(w, 10, 10, 320, 175, 321, 177) == 0);
    assert(w->selected_count == 2);
    assert(dc_live_play_select_drag(w, 10, 10, 317, 75, 323, 95) == 1);
    assert(w->selected_count == 0);

    /* 30C000: double click selects every on-screen owned villager
     * (interface kind 3), not an off-screen one. */
    ps2_object_t *far_vil =
        ps2_live_world_spawn_unit(w, 1, 83, 30.0f, 10.0f, 0.0f, 2);
    assert(far_vil != NULL && upper->master->f77 == 3);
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
          float x = vil->x + (float)dx, y = vil->y + (float)dy;
          if (dx > -r && dx < r && dy > -r && dy < r)
            continue;
          if (ps2_live_world_site_clear(w, 109, x, y) == 1 &&
              ps2_live_world_site_clear(w, 70, x + 3.0f, y) == 1 &&
              ps2_live_world_site_clear(w, 70, x + 6.0f, y) == 1)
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
    assert(ps2_live_world_order(w, rally_tc, rally_tc->x, rally_tc->y) == 0);
    assert(rally_tc->f168 == -1 && rally_tc->f15C == rally_x);
    assert(ps2_live_world_select(w, house, 0) == 1);
    assert(ps2_live_world_order(w, NULL, rally_x, rally_y) == 0);
    assert(ps2_live_world_select(w, rally_tc, 0) == 1);
    int32_t first_new_id = w->next_spawn_id;
    assert(ps2_live_world_train_unit(w, rally_tc, 83) == 1);
    ps2_object_t *trained = NULL;
    for (int t = 0; t < 1200; ++t) {
      assert(ps2_live_world_tick(w, 50) >= 0);
      if (trained == NULL) {
        for (int32_t id = first_new_id; id < w->next_spawn_id; ++id) {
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
        if (ps2_live_world_site_clear(w, 70, rally_x + dx, rally_y + dy) == 1)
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
    check_message_history(w, data_path);
    check_build_preview_placement(w);
  }

  printf("ps2 live world (%s): spawned=%d skipped_eyecandy=%d moved=%.2f tiles "
         "pixels=%zu\n",
         label, w->spawn_count, w->skipped_eyecandy, dist, nonzero);

  ps2_live_world_release(w);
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

int main(int argc, char **argv) {
  static genie_entry_t table[GENIE_ENTRY_COUNT];
  static ps2_resource_t res[GENIE_ENTRY_COUNT];
  ps2_math_tables_t math;
  ps2_campaign_info_t info_joan, info_wallace;
  ps2_campaign_record_t rec_joan, rec_wallace;
  ps2_los_tables_t *los;
  FILE *alldata, *elf;
  long sz;

  check_edge_scroll();

  if (argc < 3) {
    fprintf(stderr, "usage: %s ALL_DATA.BIN AGE2.ELF\n", argv[0]);
    return 1;
  }

  check_native_selection_geometry();
  assert(ps2_math_tables_load(&math, argv[2]) == 0);
  assert(math.atan_table[512] != 0.0f && math.half_sine[512] != 0.0f);
  assert(math.diagonal_costs[1] == 22 && math.diagonal_costs[2] == 45);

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

  ps2_campaign_runtime_shutdown();
  ps2_los_tables_release(los);
  fclose(elf);
  fclose(alldata);
  puts("ps2 live world: OK (research catalog, scenario spawn, LOS, move/order, "
       "gather, audio cues, drag, combat, render)");
  return 0;
}
