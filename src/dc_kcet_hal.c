#include "dc_kcet_hal.h"
#include "disc_read.h"

#include "drs.h"
#include "dc_live_net.h"
#include "dc_live_play.h"
#include "dc_saves.h"
#include "dc_tech_tree.h"
#include "dc_boot_card.h"
#include "dc_credits.h"
#include "dc_history.h"
#include "dc_hotkeys.h"
#include "dc_instructions.h"
#define DC_INSTRUCTIONS_TEXT_KEYS_ONLY
#include "dc_instructions_text.h"
#include "dc_labels.h"
#include "dc_video.h"
#include "dc_net_menu.h"
#include "genie_data.h"
#include "menu_layout.h"
#include "ps2_audio.h"
#include "ps2_campaign.h"
#include "ps2_multimedia.h"
#include "ps2_campaign_progress.h"
#include "ps2_player_profile.h"
#include "ps2_random.h"
#include "ps2_rms.h"
#include "ps2_ui.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _arch_dreamcast
#include "aica_fw.h"
#include "dc_net_cable.h"
#include "dc_net_lan.h"
#include "dc_net_modem.h"
#include "player.h"
#include <arch/arch.h>
#include <dc/biosfont.h>
#include <dc/maple.h>
#include <dc/maple/controller.h>
#include <dc/maple/keyboard.h>
#include <dc/maple/mouse.h>
#include <dc/pvr.h>
#include <dc/video.h>
#include <dc/fs_vmu.h>
#include <dc/vmufs.h>
#include <kos/thread.h>
#include <kos/timer.h>
#include <malloc.h>
#else
enum { CONT_A = 1 << 2, CONT_START = 1 << 3, CONT_Y = 1 << 9, CONT_X = 1 << 10 };
#endif

#define HAL_PAD_L (1u << 30) /* the triggers, among the buttons */
#define HAL_PAD_R (1u << 31)

#define SCREEN_W DC_LIVE_SCREEN_W
#define SCREEN_H DC_LIVE_SCREEN_H
#define TEX_W 1024
#define TEX_H 512

static unsigned hal_turns; /* of the menu loop */
static int hal_quit_requested;
static int hal_runtime_error;
static int hal_audio_ready;
static ps2_player_profiles_t hal_profiles;
static ps2_player_profile_t hal_player;
static int hal_player_ready, hal_player_index = -1;
static int hal_profiles_slot = -1, hal_profiles_state;
static int hal_profile_free_kb = -1;
static ps2_player_profiles_io_t hal_profiles_io;
static char hal_profile_directory[8];
static char hal_player_saved_name[PS2_PLAYER_NAME_CAPACITY];
#ifdef _arch_dreamcast
static int hal_prog_saved;
static int hal_saved_unlocked[PS2_CAMPAIGN_COUNT];
static int8_t hal_saved_status[PS2_CAMPAIGN_COUNT][PS2_CAMPAIGN_MAX_STATUS];
static char hal_vmu_save_dir[8];
static uint32_t hal_vmu_generation;
static int hal_vmu_active_slot = -1;

static const char *hal_vmu_save_names[] = {"AOE2DCSAVE0", "AOE2DCSAVE1"};
static const char *hal_profile_names[] = {"AOE2DCPROF0", "AOE2DCPROF1"};

static maple_device_t *hal_profile_device(void) {
  maple_device_t *dev = hal_profile_directory[0] == '\0' ? NULL
      : maple_enum_dev(hal_profile_directory[5] - 'a',
                       hal_profile_directory[6] - '0');
  return dev != NULL && (dev->info.functions & MAPLE_FUNC_MEMCARD) ? dev : NULL;
}

static int hal_profile_read(void *context, int slot, uint8_t *out,
                             size_t capacity, size_t *size) {
  maple_device_t *dev = hal_profile_device();
  vmu_pkg_t package;
  void *raw = NULL;
  int length = 0, result;
  (void)context;
  if (dev == NULL)
    return -1;
  result = vmufs_read(dev, hal_profile_names[slot], &raw, &length);
  if (result == -2)
    return 0;
  if (result != 0 || raw == NULL || length < (int)sizeof(vmu_hdr_t) ||
      vmu_pkg_parse(raw, (size_t)length, &package) < 0 ||
      strncmp(package.app_id, "AOE2DC", sizeof package.app_id) != 0 ||
      package.data_len < 0 || (size_t)package.data_len > capacity) {
    fprintf(stderr, "hal: unreadable VMU player copy %d (%d)\n",
            slot, result);
    free(raw);
    return -1;
  }
  *size = (size_t)package.data_len;
  memcpy(out, package.data, *size);
  free(raw);
  return 1;
}

static int hal_profile_write(void *context, int slot, const uint8_t *data,
                              size_t size) {
  maple_device_t *dev = hal_profile_device();
  vmu_pkg_t package = {0};
  uint8_t *raw = NULL;
  int length, result;
  (void)context;
  if (dev == NULL)
    return -1;
  snprintf(package.desc_short, sizeof package.desc_short, "AOE2DC Players");
  snprintf(package.desc_long, sizeof package.desc_long, "Age II Player Profiles");
  snprintf(package.app_id, sizeof package.app_id, "AOE2DC");
  package.data = data;
  package.data_len = (int)size;
  if (vmu_pkg_build(&package, &raw, &length) < 0) {
    fprintf(stderr, "hal: cannot build VMU player package\n");
    return -1;
  }
  result = vmufs_write(dev, hal_profile_names[slot], raw, length, VMUFS_OVERWRITE);
  free(raw);
  if (result != 0)
    fprintf(stderr, "hal: VMU player write failed (%d)\n", result);
  return result == 0 ? 0 : -1;
}

static int hal_vmu_get_dir(char *out, size_t out_size, int port, int unit) {
  char path[8];
  file_t dir;
  snprintf(path, sizeof(path), "/vmu/%c%d", 'a' + port, unit);
  dir = fs_open(path, O_RDONLY | O_DIR);
  if (dir == FILEHND_INVALID)
    return 0;
  fs_close(dir);
  if (snprintf(out, out_size, "%s", path) >= (int)out_size)
    return 0;
  return 1;
}
static int hal_vmu_read_save(const char *path,
                             ps2_campaign_progress_t *progress) {
  uint8_t data[PS2_CAMPAIGN_PROGRESS_SIZE];
  file_t file = fs_open(path, O_RDONLY);
  ssize_t size, count;
  int close_result;
  if (file == FILEHND_INVALID)
    return 0;
  size = fs_total(file);
  count = size >= (ssize_t)sizeof(data) ? fs_read(file, data, sizeof(data)) : -1;
  close_result = fs_close(file);
  if (size < (ssize_t)sizeof(data) || count != (ssize_t)sizeof(data) ||
      close_result < 0 ||
      ps2_campaign_progress_decode(data, sizeof(data), progress) != 0) {
    fprintf(stderr, "hal: invalid VMU campaign save: %s\n", path);
    return -1;
  }
  return 1;
}

static int hal_vmu_load_campaign_progress(
    ps2_campaign_progress_t *progress) {
  ps2_campaign_progress_t candidate;
  char directory[8], path[32], selected_directory[8] = "";
  int selected_slot = -1, found = 0, port, unit, slot;
  for (port = 0; port < 4; ++port) {
    for (unit = 1; unit <= 6; ++unit) {
      if (!hal_vmu_get_dir(directory, sizeof(directory), port, unit))
        continue;
      for (slot = 0; slot < 2; ++slot) {
        int result;
        snprintf(path, sizeof(path), "%s/%s", directory,
                 hal_vmu_save_names[slot]);
        result = hal_vmu_read_save(path, &candidate);
        if (result != 1)
          continue;
        if (!found || ps2_campaign_progress_generation_is_newer(
                          candidate.generation, progress->generation)) {
          *progress = candidate;
          snprintf(selected_directory, sizeof(selected_directory), "%s",
                   directory);
          selected_slot = slot;
          found = 1;
        }
      }
    }
  }
  if (found) {
    snprintf(hal_vmu_save_dir, sizeof(hal_vmu_save_dir), "%s",
             selected_directory);
    hal_vmu_active_slot = selected_slot;
    hal_vmu_generation = progress->generation;
  }
  return found;
}

static int hal_vmu_store_campaign_progress(
    const ps2_campaign_progress_t *progress) {
  ps2_campaign_progress_t save = *progress;
  uint8_t data[PS2_CAMPAIGN_PROGRESS_SIZE];
  vmu_pkg_t package;
  char path[32];
  int port, unit, slot;
  file_t file;
  ssize_t written;
  int close_result;

  if (hal_vmu_save_dir[0] == '\0') {
    for (port = 0; port < 4 && hal_vmu_save_dir[0] == '\0'; ++port)
      for (unit = 1; unit <= 6 && hal_vmu_save_dir[0] == '\0'; ++unit)
        hal_vmu_get_dir(hal_vmu_save_dir, sizeof(hal_vmu_save_dir), port, unit);
  }
  if (hal_vmu_save_dir[0] == '\0') {
    fprintf(stderr,
            "hal: no VMU available; campaign progress remains in RAM\n");
    return -1;
  }

  slot = hal_vmu_active_slot == 0 ? 1 : 0;
  save.generation = hal_vmu_generation + 1;
  if (ps2_campaign_progress_encode(&save, data, sizeof(data)) != 0) {
    fprintf(stderr, "hal: refusing invalid campaign progress save\n");
    return -1;
  }
  snprintf(path, sizeof(path), "%s/%s", hal_vmu_save_dir,
           hal_vmu_save_names[slot]);
  file = fs_open(path, O_WRONLY | O_TRUNC);
  if (file == FILEHND_INVALID) {
    fprintf(stderr, "hal: cannot open VMU save for writing: %s\n", path);
    return -1;
  }
  memset(&package, 0, sizeof(package));
  snprintf(package.desc_short, sizeof(package.desc_short), "AOE2DC Save");
  snprintf(package.desc_long, sizeof(package.desc_long),
           "Age of Empires II Campaign");
  snprintf(package.app_id, sizeof(package.app_id), "AOE2DC");
  if (fs_vmu_set_header(file, &package) < 0) {
    fs_close(file);
    fprintf(stderr, "hal: cannot prepare VMU save package: %s\n", path);
    return -1;
  }
  written = fs_write(file, data, sizeof(data));
  close_result = fs_close(file);
  if (written != (ssize_t)sizeof(data) || close_result < 0) {
    fprintf(stderr, "hal: VMU save write failed: %s\n", path);
    return -1;
  }
  hal_vmu_generation = save.generation;
  hal_vmu_active_slot = slot;
  printf("hal: campaign progress saved to VMU (%u)\n",
         (unsigned)save.generation);
  return 0;
}
#endif
static int read_le16(const uint8_t *p) { return (int)p[0] | ((int)p[1] << 8); }

static unsigned read_le32(const uint8_t *p) {
  return (unsigned)p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16) |
         ((unsigned)p[3] << 24);
}

/* The 256 colours of a palette file, in text, as the screen wants them. */
static int hal_palette(const uint8_t *blob, size_t size, uint16_t out[256]) {
  char line[32];
  size_t at = 0;
  for (int row = 0; row < 3 + 256; ++row) {
    unsigned c[3];
    size_t n = 0;
    if (at >= size)
      return -1;
    for (; at < size && blob[at] != '\n'; ++at)
      if (n + 1 < sizeof line)
        line[n++] = (char)blob[at];
    ++at;
    line[n] = '\0';
    if (row == 0 ? strncmp(line, "JASC-PAL", 8) != 0 : row == 2 && atoi(line) != 256)
      return -1;
    if (row < 3)
      continue;
    if (sscanf(line, "%u %u %u", &c[0], &c[1], &c[2]) != 3 ||
        c[0] > 255 || c[1] > 255 || c[2] > 255)
      return -1;
    out[row - 3] = (uint16_t)(c[0] >> 3 << 11 | c[1] >> 2 << 5 | c[2] >> 3);
  }
  return 0;
}

/* ---- Original PS2 menu screens (main1, cam, cam1..cam8, scr_hist) ----
 * Each screen is described by its .sin resource, parsed at runtime like the
 * original panel loader; buttons, texts and flags follow the constructors
 * cited in menu_layout.c. All decoded data stays resident between calls so
 * navigation never touches the disc again. */

#define HAL_MAX_BLOBS 80
#define HAL_MAIN_PICTURE_SLP 56282u /* func_002569A0 (func_002E72D0) */

typedef struct {
  unsigned key; /* resource id, bit 31 set for SLP */
  uint8_t *data;
  size_t size;
} hal_blob_t;

typedef struct {
  unsigned bg_slp, pal_id, button_slp;
  uint8_t bevel[6];
  uint8_t text1[3], text2[3], focus1[3], focus2[3];
} hal_sin_t;

typedef struct {
  char *data, *next, *end;
  uint32_t color, background_slp, background_time, steps, music_ms;
  uint64_t started;
  unsigned frame, background;
  int last, background_finished;
  struct {
    char *text;
    uint32_t color;
    int y;
  } rows[24];
} hal_credits_t;

typedef struct {
  dc_credits_t page;
  uint16_t bar_colors[256];
} hal_port_credits_t;

enum {
  HAL_PLAYER_NONE, HAL_PLAYER_NAME, HAL_PLAYER_CONFIRM_NAME,
  HAL_PLAYER_CONFIRM_LOAD, HAL_PLAYER_CONFIRM_SAVE,
  HAL_PLAYER_CONFIRM_DELETE, HAL_PLAYER_CONFIRM_RESET, HAL_PLAYER_CONFIRM_OPTIONS,
  HAL_PLAYER_ERROR
};

typedef struct {
  FILE *file;
  drs_archive_t archive; /* where each resource of the interface is */
  hal_blob_t blobs[HAL_MAX_BLOBS];
  unsigned blob_loads;
  unsigned pal_id;
  uint16_t lut[256];
  unsigned bg_sin;
  uint16_t *bg;   /* 640x448 background of bg_sin */
  uint16_t *fb16; /* TEX_W stride */
  uint8_t *language_art;
  uint8_t *title_art;
  unsigned title_phase, title_alpha;
  uint64_t title_tick;
  uint8_t *logo_art;
  unsigned logo_phase, logo_hold, logo_alpha;
  uint64_t logo_tick;
  dc_instr_demo_t demo; /* the last three of them try what they tell */
  dc_screen_t demo_screen;
  unsigned instr_blink; /* 500 ms highlight blink of the controller pages */
  uint64_t player_poll_tick;
  uint8_t *keyboard_art;
  int keyboard_resource, keyboard_open, keyboard_page, keyboard_case, keyboard_accents;
  unsigned keyboard_accent;
  int keyboard_column, keyboard_row;
  char player_name[PS2_PLAYER_NAME_CAPACITY];
  unsigned player_cursor, player_modal;
  int player_from_settings; /* 377F70: Save and Reset come back to that screen */
  int player_from_options;  /* 1DA1350: the question when the options close */
  int menu_music;           /* 1 in the main menu, 2 in its multiplayer part, 0 elsewhere */
  dc_options_t options_before; /* what Cancel puts back, 1DA1CF0 */
  dc_video_ask_t video_ask;
  int video_left; /* seconds shown in it */
  struct {
    int active, selected, x, y; /* where the picture was */
    uint32_t held;
    int loaded;
    struct { int w, h; uint8_t px[32 * 32]; } arrow[4];
  } place; /* 1D9EEC0, Adjust Screen */
  int player_from_menu, player_rename, player_delete, player_first, player_target;
  int player_returns;          /* the player's screen was opened by the missions */
  dc_screen_t player_return;   /* of this campaign */
  unsigned player_error;
  char language_directory[512];
  dc_screen_t screen;
  int selected;
  int ach_tab; /* Achievements page 1..5 (23C660) */
  int ach_help; /* its help is open */
  const char *popup; /* the help of a right click */
  int popup_x, popup_y;
  dc_saves_t *saves; /* list of saved games over the Single Player menu */
  dc_tech_tree_t *tree; /* technology tree over Civilization Setting */
  dc_history_t *history; /* only in DC_SCREEN_HISTORY */
  hal_port_credits_t *port_credits; /* only in DC_SCREEN_PORT_CREDITS */
  dc_credits_t *notice; /* only in DC_SCREEN_NOTICE */
  dc_hotkeys_t *hotkeys; /* over Options */
  /* 1A6B20, over a campaign: the easiest is row 0. level_open is 1, or the
   * string of what 1FBA90 asks before leaving a set-up screen. */
  int level_open, level_row, level_focus, leaving;
  dc_boot_card_t *card;  /* after DC_SCREEN_ASPECT, before the intros */
  ps2_keyboard_t keyboard; /* only for them */
  uint32_t triggers_held;
  uint64_t keyboard_flash; /* until when the key is lit, 0 none */
  int keyboard_flash_column, keyboard_flash_row;
  int keyboard_old; /* what is held now was pressed before they opened */
  ps2_multimedia_t ending;
  hal_blob_t ending_pictures;
  uint16_t ending_lut[256];
  uint64_t ending_started;
  uint32_t ending_time;
  int ending_sound;
  hal_credits_t credits;
  int request;
  int cur_x;
  int cur_y;
  int mouse_attached;
  /* Original campaign data, loaded through the ported func_188C20 chain. */
  int campaigns_ok;
  ps2_resource_t resources[GENIE_ENTRY_COUNT];
  ps2_campaign_info_t infos[PS2_CAMPAIGN_COUNT];
  ps2_campaign_record_t records[PS2_CAMPAIGN_COUNT];
  char **scenario_lists[PS2_CAMPAIGN_COUNT];
  int scenario_counts[PS2_CAMPAIGN_COUNT];
  int tutorial_index;
  ps2_los_tables_t *los_tables;
  ps2_campaign_session_t *session;
  ps2_rms_config_t settings;
  ps2_rms_config_t session_settings;
  ps2_rms_config_t dialog_settings_snapshot;
  char session_status[96];
  char status[96];
  int briefing, briefing_page; /* the campaign whose text is shown, and where */
} hal_ui_t;

static void hal_publish_scenarios(hal_ui_t *u);

#ifdef _arch_dreamcast
static hal_ui_t *hal_ui;
static hal_ui_t *hal_menu_state; /* persistent across dc_menu_screen() */
#endif

static const unsigned screen_sin[DC_SCREEN_COUNT] = {
    50081u, 50081u, 50081u,         /* main1 */
    50267u,                         /* cam */
    50251u, 50252u, 50253u, 50254u, /* cam1 Joan .. cam4 Barbarossa */
    50258u,                         /* cam8 William Wallace */
    50062u,                         /* scr_hist */
    50053u,                         /* scr3_1, loaded by func_003752D0 at 0x3753B8 */
    55004u,                         /* scr3_2 Game Settings dialog */
    50051u,                         /* options: opaque scr2 parchment */
    55004u,                         /* scr3_2 Civilization Setting (class 0x900) */
    0u,                             /* bootstrap uses raw resources 102/106 */
    50061u,                         /* Achievements (23ADC0) */
    0u,                             /* MULTIMCD private campaign resources */
    50059u,                         /* credits, 23F410 */
    0u,                             /* bootstrap title, raw resources 187/190 */
    0u,                             /* bootstrap Konami, raw resources 197/193 */
    55110u,                         /* scr_sl, original player selector */
    55210u,                         /* t_sousa_base, Control Instructions Menu */
    55208u,                         /* s_menu_base, mouse page */
    55209u,                         /* ctrl2_base, controller page */
    55211u, 55211u, 55211u,         /* to_base1, Command/System/Drag pages */
    0u,                             /* Dreamcast aspect selector */
    55210u,                         /* credits of this port: the parchment above */
    55210u                          /* its notice, the same */
};

/* 344120: effects at the top and music 15 below it; scroll starts at the
 * game-init raw value 10. */
static dc_options_t hal_options = {50, 35, 1, DC_OPTIONS_SCROLL_INITIAL, 1, 0, 0, 0, 0, 0, 0};
static dc_display_aspect_t hal_display_aspect = DC_ASPECT_4_3;

int dc_display_set_aspect(dc_display_aspect_t aspect) {
  if (aspect != DC_ASPECT_4_3 && aspect != DC_ASPECT_16_9) {
    fprintf(stderr, "video: invalid display aspect %d\n", (int)aspect);
    return -1;
  }
  hal_display_aspect = aspect;
  return 0;
}

dc_display_aspect_t dc_display_get_aspect(void) {
  return hal_display_aspect;
}

dc_display_viewport_t dc_display_viewport(void) {
  dc_display_viewport_t viewport;
  const int mode = dc_video_mode(), lines = dc_video_lines(mode);
  if (hal_display_aspect == DC_ASPECT_16_9) {
    viewport.height = lines * 3 / 4;
    viewport.y = (lines - viewport.height) / 2;
    viewport.width = mode == DC_VIDEO_FULL ? SCREEN_W : SCREEN_W * 360 / SCREEN_H;
    viewport.x = (DC_LIVE_SCREEN_W - viewport.width) / 2;
  } else {
    viewport.x = 0;
    viewport.width = SCREEN_W;
    /* 221110: 448 lines over the 512 of the output */
    viewport.height = mode == DC_VIDEO_FULL || mode == DC_VIDEO_PAL ? lines : DC_LIVE_SCREEN_H;
    viewport.y = (lines - viewport.height) / 2;
  }
  return viewport;
}

int dc_display_scaled(void) {
  const dc_display_viewport_t viewport = dc_display_viewport();
  return viewport.width != SCREEN_W || viewport.height != SCREEN_H;
}

const dc_options_t *dc_options_get(void) { return &hal_options; }

static ps2_hotkeys_t hal_hotkeys;
static int hal_hotkeys_ready;

ps2_hotkeys_t *dc_hotkeys_current(void) {
  if (!hal_hotkeys_ready)
    ps2_hotkeys_defaults(&hal_hotkeys);
  hal_hotkeys_ready = 1;
  return &hal_hotkeys;
}

int dc_options_apply(const dc_options_t *options) {
  if (options == NULL || options->sound_volume < 0 ||
      options->sound_volume > DC_OPTIONS_VOLUME_POSITIONS ||
      options->music_volume < 0 ||
      options->music_volume > DC_OPTIONS_VOLUME_POSITIONS ||
      options->scroll_speed < 0 ||
      options->scroll_speed > DC_OPTIONS_SCROLL_INITIAL ||
      (options->stereo != 0 && options->stereo != 1) ||
      (options->audio_taunts != 0 && options->audio_taunts != 1) ||
      options->game_speed < DC_GAME_SPEED_SLOW || options->game_speed > DC_GAME_SPEED_FAST ||
      abs(options->screen_x) > DC_OPTIONS_SCREEN_LIMIT ||
      abs(options->screen_y) > DC_OPTIONS_SCREEN_LIMIT ||
      (options->garrison_button != 0 && options->garrison_button != 1) ||
      (options->trigger_clicks != 0 && options->trigger_clicks != 1) ||
      dc_video_set(options->video) < 0) {
    fprintf(stderr, "hal: invalid live options\n");
    return -1;
  }
  hal_options = *options;
  hal_options.video = dc_video_mode(); /* the normal one if the cable has not that */
  dc_video_position(options->screen_x, options->screen_y);
#ifdef _arch_dreamcast
  aica_fw_set_stereo(hal_options.stereo);
#endif
  return 0;
}

static int hal_clamp_step(int value, int delta, int lo, int hi, int wrap) {
  value += delta;
  if (value > hi)
    return wrap ? lo : hi;
  if (value < lo)
    return wrap ? hi : lo;
  return value;
}

static uint64_t hal_now_ms(void);

static void hal_video_change(hal_ui_t *u, int step) {
  dc_options_t options = hal_options;
  options.video = dc_video_step(hal_options.video, step, dc_video_vga());
  if (options.video != hal_options.video) {
    dc_video_ask_open(&u->video_ask, hal_options.video, (uint32_t)hal_now_ms());
    (void)dc_options_apply(&options);
  }
}

static void hal_video_finish(hal_ui_t *u, int keep) {
  dc_options_t options = hal_options;
  u->video_ask.active = 0;
  options.video = u->video_ask.before;
  if (keep)
    u->options_before.video = hal_options.video; /* leaving the options does not lose it */
  else
    (void)dc_options_apply(&options);
}

enum { HAL_OPTION_SOUND, HAL_OPTION_MUSIC, HAL_OPTION_STEREO, HAL_OPTION_SCROLL,
       HAL_OPTION_TAUNTS, HAL_OPTION_VIDEO, HAL_OPTION_SPEED, HAL_OPTION_GARRISON,
       HAL_OPTION_TRIGGERS, HAL_OPTION_PLACE };

/* What each row of the Options changes, -1 for the others. */
static int hal_option_of(int row) {
  static const int8_t rows[] = {-1, -1, HAL_OPTION_PLACE, HAL_OPTION_SCROLL, HAL_OPTION_MUSIC,
                                HAL_OPTION_SOUND, HAL_OPTION_STEREO, HAL_OPTION_SPEED,
                                HAL_OPTION_GARRISON, HAL_OPTION_TRIGGERS, HAL_OPTION_TAUNTS,
                                HAL_OPTION_VIDEO};
  return row >= 0 && row < (int)sizeof rows ? rows[row] : -1;
}

/* 1D9EEC0: the middle, four arrows, OK and Cancel. */
enum { HAL_PLACE_ITEMS = 7 };
static const int hal_place_rects[HAL_PLACE_ITEMS][4] = {
    {0x104, 0x7C, 0x78, 24}, {0x130, 0xA0, 32, 32}, {0x130, 0x100, 32, 32},
    {0x100, 0xD0, 32, 32}, {0x160, 0xD0, 32, 32}, {0xB4, 0x130, 0x78, 24},
    {0x154, 0x130, 0x78, 24}};

/* Wider where the label needs it. */
static void hal_place_rect(int i, int *x, int *y, int *w, int *h) {
  *x = hal_place_rects[i][0];
  *y = hal_place_rects[i][1];
  *w = hal_place_rects[i][2];
  *h = hal_place_rects[i][3];
  if (i == 0) {
    const int need = ps2_ui_text_width(2, ps2_ui_string(9742)) + 16;
    if (need > *w) {
      *x -= (need - *w) / 2;
      *w = need;
    }
  }
}

static int hal_place_hit(int px, int py) {
  for (int i = 0; i < HAL_PLACE_ITEMS; ++i) {
    int x, y, w, h;
    hal_place_rect(i, &x, &y, &w, &h);
    if (px >= x && px < x + w && py >= y && py < y + h)
      return i;
  }
  return -1;
}

static void hal_place_open(hal_ui_t *u) {
  memset(&u->place, 0, sizeof u->place);
  u->place.active = 1;
  u->place.x = hal_options.screen_x;
  u->place.y = hal_options.screen_y;
}

/* 1D9F860: a point for each press on an arrow. */
static void hal_place_step(int item) {
  dc_options_t options = hal_options;
  if (item == 0)
    options.screen_x = options.screen_y = 0;
  else if (item == 1 || item == 2)
    options.screen_y += item == 1 ? -1 : 1;
  else
    options.screen_x += item == 3 ? -1 : 1;
  if (abs(options.screen_x) <= DC_OPTIONS_SCREEN_LIMIT &&
      abs(options.screen_y) <= DC_OPTIONS_SCREEN_LIMIT)
    (void)dc_options_apply(&options);
}

static void hal_place_close(hal_ui_t *u, int keep) {
  dc_options_t options = hal_options;
  u->place.active = 0;
  if (keep) { /* leaving the options does not lose it */
    u->options_before.screen_x = options.screen_x;
    u->options_before.screen_y = options.screen_y;
    return;
  }
  options.screen_x = u->place.x;
  options.screen_y = u->place.y;
  (void)dc_options_apply(&options);
}

/* 1D9F6F0: and another one each 250 ms while it is held. 1 if it moved. */
static int hal_place_hold(hal_ui_t *u, int held, uint32_t now_ms) {
  if (!u->place.active || !held || u->place.selected < 1 || u->place.selected > 4)
    u->place.held = 0;
  else if (u->place.held == 0)
    u->place.held = now_ms != 0 ? now_ms : 1;
  else if (now_ms - u->place.held >= 250u) {
    u->place.held = now_ms;
    hal_place_step(u->place.selected);
    return 1;
  }
  return 0;
}

static void hal_options_adjust(hal_ui_t *u, int item, int delta, int wrap) {
  /* Slider arrows step by the 214F90 line size (5 positions). */
  int line = delta * DC_OPTIONS_SLIDER_LINE;
  switch (item) {
  case HAL_OPTION_SOUND:
    hal_options.sound_volume =
        hal_clamp_step(hal_options.sound_volume < DC_OPTIONS_VOLUME_POSITIONS
                           ? hal_options.sound_volume : DC_OPTIONS_VOLUME_POSITIONS - 1,
                       line, 0,
                       DC_OPTIONS_VOLUME_POSITIONS - 1, wrap);
    break;
  case HAL_OPTION_MUSIC:
    hal_options.music_volume =
        hal_clamp_step(hal_options.music_volume < DC_OPTIONS_VOLUME_POSITIONS
                           ? hal_options.music_volume : DC_OPTIONS_VOLUME_POSITIONS - 1,
                       line, 0,
                       DC_OPTIONS_VOLUME_POSITIONS - 1, wrap);
    break;
  case HAL_OPTION_STEREO:
    hal_options.stereo = !hal_options.stereo;
#ifdef _arch_dreamcast
    aica_fw_set_stereo(hal_options.stereo);
#endif
    break;
  case HAL_OPTION_SCROLL:
    hal_options.scroll_speed =
        hal_clamp_step(hal_options.scroll_speed, line, 0,
                       DC_OPTIONS_SCROLL_POSITIONS - 1, wrap);
    break;
  case HAL_OPTION_TAUNTS:
    hal_options.audio_taunts = !hal_options.audio_taunts;
    break;
  case HAL_OPTION_VIDEO:
    hal_video_change(u, delta);
    break;
  case HAL_OPTION_SPEED: /* goes round, as its list in a game */
    hal_options.game_speed = (hal_options.game_speed + 1 + (delta > 0 ? 1 : 2)) % 3 - 1;
    break;
  case HAL_OPTION_GARRISON:
    hal_options.garrison_button = !hal_options.garrison_button;
    break;
  case HAL_OPTION_TRIGGERS:
    hal_options.trigger_clicks = !hal_options.trigger_clicks;
    break;
  case HAL_OPTION_PLACE:
    hal_place_open(u);
    break;
  default:
    return;
  }
  u->status[0] = '\0';
}

static void hal_options_text(int item, char *out, size_t out_size) {
  switch (item) {
  case HAL_OPTION_SOUND:
    snprintf(out, out_size, "%s: %d/%d", ps2_ui_string(9514),
             hal_options.sound_volume < DC_OPTIONS_VOLUME_POSITIONS
                 ? hal_options.sound_volume : DC_OPTIONS_VOLUME_POSITIONS - 1,
             DC_OPTIONS_VOLUME_POSITIONS - 1);
    break;
  case HAL_OPTION_MUSIC:
    snprintf(out, out_size, "%s: %d/%d", ps2_ui_string(9515),
             hal_options.music_volume < DC_OPTIONS_VOLUME_POSITIONS
                 ? hal_options.music_volume : DC_OPTIONS_VOLUME_POSITIONS - 1,
             DC_OPTIONS_VOLUME_POSITIONS - 1);
    break;
  case HAL_OPTION_STEREO:
    snprintf(out, out_size, "%s: %s", ps2_ui_string(9516),
             ps2_ui_string(hal_options.stereo ? 9522 : 9521));
    break;
  case HAL_OPTION_SCROLL:
    snprintf(out, out_size, "%s: %d/%d", ps2_ui_string(9518),
             hal_options.scroll_speed > DC_OPTIONS_SCROLL_POSITIONS - 1
                 ? DC_OPTIONS_SCROLL_POSITIONS - 1 : hal_options.scroll_speed,
             DC_OPTIONS_SCROLL_POSITIONS - 1);
    break;
  case HAL_OPTION_TAUNTS:
    snprintf(out, out_size, "%s: %s", ps2_ui_string(9526),
             ps2_ui_string(hal_options.audio_taunts ? 10751 : 10752));
    break;
  case HAL_OPTION_VIDEO:
    snprintf(out, out_size, "%s: %s %s", dc_video_text(DC_VIDEO_TEXT_LABEL, ps2_ui_language()),
             dc_video_text(DC_VIDEO_TEXT_MODES + hal_options.video, ps2_ui_language()),
             dc_video_size(hal_options.video, dc_video_vga()));
    break;
  case HAL_OPTION_SPEED: /* 24D8: slow, normal, fast */
    snprintf(out, out_size, "%s: %s", ps2_ui_string(13517),
             ps2_ui_string((unsigned)(0x24D9 + hal_options.game_speed)));
    break;
  case HAL_OPTION_GARRISON:
  case HAL_OPTION_TRIGGERS:
    snprintf(out, out_size, "%s: %s", ps2_ui_string(item == HAL_OPTION_GARRISON ? 9527 : 9530),
             ps2_ui_string((item == HAL_OPTION_GARRISON ? hal_options.garrison_button
                                                        : hal_options.trigger_clicks) ? 10751 : 10752));
    break;
  case HAL_OPTION_PLACE:
    snprintf(out, out_size, "%s", ps2_ui_string(9544));
    break;
  default:
    out[0] = '\0';
    break;
  }
}

static uint64_t hal_now_ms(void) {
#ifdef _arch_dreamcast
  return timer_ms_gettime64();
#else
  return (uint64_t)clock() * 1000u / CLOCKS_PER_SEC;
#endif
}

static uint16_t rgb565(const uint8_t c[3]) {
  return (uint16_t)(((c[0] >> 3) << 11) | ((c[1] >> 2) << 5) | (c[2] >> 3));
}

static const hal_blob_t *hal_blob(hal_ui_t *u, int slp, unsigned id) {
  unsigned key = id | (slp ? 0x80000000u : 0u), i;
  uint32_t offset, size;
  hal_blob_t *b = NULL;
  for (i = 0; i < HAL_MAX_BLOBS; ++i) {
    if (u->blobs[i].data != NULL && u->blobs[i].key == key)
      return &u->blobs[i];
    if (b == NULL && u->blobs[i].data == NULL)
      b = &u->blobs[i];
  }
  if (b == NULL || drs_find(&u->archive, slp ? "slp" : "bina", (int32_t)id, &offset, &size) != 0)
    return NULL;
  b->data = malloc(size + 1u);
  if (b->data == NULL)
    return NULL;
  if (drs_read_at(u->file, offset, b->data, size) != 0) {
    free(b->data);
    b->data = NULL;
    return NULL;
  }
  b->data[size] = 0;
  b->size = size;
  b->key = key;
  ++u->blob_loads;
  return b;
}

static int hal_parse_sin(hal_ui_t *u, unsigned sin_id, hal_sin_t *s) {
  const hal_blob_t *b = hal_blob(u, 0, sin_id);
  const char *p;
  memset(s, 0, sizeof(*s));
  if (b == NULL)
    return -1;
  for (p = (const char *)b->data; *p != '\0';) {
    unsigned v[6];
    if (sscanf(p, "background1_files %*s %*s %u", &v[0]) == 1)
      s->bg_slp = v[0];
    else if (sscanf(p, "palette_file %*s %u", &v[0]) == 1)
      s->pal_id = v[0];
    else if (sscanf(p, "button_file %*s %u", &v[0]) == 1)
      s->button_slp = v[0];
    else if (sscanf(p, "bevel_colors %u %u %u %u %u %u", &v[0], &v[1], &v[2],
                    &v[3], &v[4], &v[5]) == 6) {
      int i;
      for (i = 0; i < 6; ++i)
        s->bevel[i] = (uint8_t)v[i];
    } else {
      static const char *const keys[4] = {"text_color1 %u %u %u",
                                          "text_color2 %u %u %u",
                                          "focus_color1 %u %u %u",
                                          "focus_color2 %u %u %u"};
      uint8_t *dst[4] = {s->text1, s->text2, s->focus1, s->focus2};
      int k;
      for (k = 0; k < 4; ++k)
        if (sscanf(p, keys[k], &v[0], &v[1], &v[2]) == 3) {
          dst[k][0] = (uint8_t)v[0];
          dst[k][1] = (uint8_t)v[1];
          dst[k][2] = (uint8_t)v[2];
        }
    }
    while (*p != '\0' && *p != '\n')
      ++p;
    if (*p == '\n')
      ++p;
  }
  return s->bg_slp != 0 && s->pal_id != 0 ? 0 : -1;
}

static int hal_use_palette(hal_ui_t *u, unsigned pal_id) {
  const hal_blob_t *b;
  if (u->pal_id == pal_id)
    return 0;
  b = hal_blob(u, 0, pal_id);
  if (b == NULL || hal_palette(b->data, b->size, u->lut) != 0)
    return -1;
  u->pal_id = pal_id;
  return 0;
}

typedef struct {
  const uint8_t *px;
  int w, h, hx, hy, stride;
} hal_frame_t;

static int hal_frame(const hal_blob_t *b, int frame, hal_frame_t *f) {
  const uint8_t *r;
  unsigned off;
  if (b == NULL || b->size < 8 || frame < 0 || frame >= read_le16(b->data + 4) ||
      8u + 16u * (unsigned)(frame + 1) > b->size)
    return -1;
  r = b->data + 8 + 16 * frame;
  off = read_le32(r);
  f->w = read_le16(r + 8);
  f->h = read_le16(r + 10);
  f->hx = (int16_t)read_le16(r + 12);
  f->hy = (int16_t)read_le16(r + 14);
  f->stride = (f->w + 7) & ~7;
  if ((size_t)off + (size_t)f->stride * (size_t)f->h > b->size)
    return -1;
  f->px = b->data + off;
  return 0;
}

/* Sprite frames use palette index 255 as the transparent colour. */
static void hal_draw_frame(uint16_t *dst, int stride, const hal_frame_t *f,
                           const uint16_t *lut, int x, int y, int transparent) {
  int sy, sx, x0 = x - f->hx, y0 = y - f->hy;
  for (sy = 0; sy < f->h; ++sy) {
    int dy = y0 + sy;
    const uint8_t *row = f->px + sy * f->stride;
    if (dy < 0 || dy >= SCREEN_H)
      continue;
    for (sx = 0; sx < f->w; ++sx) {
      int dx = x0 + sx;
      if (dx < 0 || dx >= SCREEN_W || (transparent && row[sx] == 255u))
        continue;
      dst[dy * stride + dx] = lut[row[sx]];
    }
  }
}

/* 25F140 rectangle copy: coordinates do not include the frame's hotspot.
 * The native stack colour is 0xAA808080, alpha 0..128. */
static void hal_draw_frame_alpha(hal_ui_t *u, const hal_frame_t *f,
                                  const uint16_t *lut, int x, int y,
                                  unsigned alpha, int transparent) {
  for (int sy = 0; sy < f->h; ++sy) {
    int dy = y + sy;
    if (dy < 0 || dy >= SCREEN_H)
      continue;
    for (int sx = 0; sx < f->w; ++sx) {
      int dx = x + sx;
      unsigned index = f->px[sy * f->stride + sx];
      unsigned keep = 128 - alpha, r, g, b;
      uint16_t src, *dst;
      if (dx < 0 || dx >= SCREEN_W || (transparent && index == 255) || alpha == 0)
        continue;
      dst = u->fb16 + dy * TEX_W + dx;
      src = lut[index];
      r = ((src >> 11) * alpha + (*dst >> 11) * keep) >> 7;
      g = (((src >> 5) & 63u) * alpha + ((*dst >> 5) & 63u) * keep) >> 7;
      b = ((src & 31u) * alpha + (*dst & 31u) * keep) >> 7;
      *dst = (uint16_t)(r << 11 | g << 5 | b);
    }
  }
}

static int hal_draw_sprite(hal_ui_t *u, unsigned slp, int frame, int x,
                           int y) {
  hal_frame_t f;
  if (hal_frame(hal_blob(u, 1, slp), frame, &f) != 0)
    return -1;
  hal_draw_frame(u->fb16, TEX_W, &f, u->lut, x, y, 1);
  return 0;
}

static int hal_ensure_background(hal_ui_t *u, unsigned sin_id,
                                 const hal_sin_t *s) {
  hal_frame_t f;
  if (u->bg_sin == sin_id)
    return 0;
  if (hal_frame(hal_blob(u, 1, s->bg_slp), 0, &f) != 0)
    return -1;
  memset(u->bg, 0, (size_t)SCREEN_W * SCREEN_H * sizeof(uint16_t));
  hal_draw_frame(u->bg, SCREEN_W, &f, u->lut, 0, 0, 0);
  u->bg_sin = sin_id;
  return 0;
}

static void hal_bevel(hal_ui_t *u, const hal_sin_t *s, int x, int y, int w,
                      int h) {
  int k, i;
  for (k = 0; k < 3; ++k) {
    uint16_t hi = u->lut[s->bevel[k]], lo = u->lut[s->bevel[5 - k]];
    int x0 = x + k, y0 = y + k, x1 = x + w - 1 - k, y1 = y + h - 1 - k;
    if (x0 < 0 || y0 < 0 || x1 >= SCREEN_W || y1 >= SCREEN_H || x1 <= x0 ||
        y1 <= y0)
      return;
    for (i = x0; i <= x1; ++i) {
      u->fb16[y0 * TEX_W + i] = hi;
      u->fb16[y1 * TEX_W + i] = lo;
    }
    for (i = y0; i <= y1; ++i) {
      u->fb16[i * TEX_W + x0] = hi;
      u->fb16[i * TEX_W + x1] = lo;
    }
  }
}

static const char *hal_item_text(const ps2_item_t *it) {
  if (it->label_text != NULL)
    return it->label_text;
  return it->label_id != 0 ? ps2_ui_string(it->label_id) : "";
}

/* 37E050 offers the first three sizes of 2FEAB0. */
static const int hal_map_sizes[] = {120, 144, 168};
static const unsigned hal_map_size_labels[] = {0x2973, 0x2974, 0x2975};
enum { HAL_ICON_MODE = 11 }; /* of 56015, after those of the rows of the dialog */
static const int hal_game_modes[] = {PS2_RMS_MODE_RANDOM_MAP,
                                     PS2_RMS_MODE_REGICIDE,
                                     PS2_RMS_MODE_DEATHMATCH};

static int *hal_slot_civ(hal_ui_t *u, int slot) {
  if (slot == 0)
    return &u->settings.player_civ;
  return slot == 1 ? &u->settings.ai_civ : &u->settings.ai_civ_extra[slot - 2];
}

static void hal_game_settings_from(hal_ui_t *u, const ps2_player_setup_t *s, int mode) {
  u->settings = (ps2_rms_config_t){
      .map_index = s->map,
      .map_size = s->size < 120 ? 120 : s->size, /* a record of before 1.0 may have 72 or 96 */
      .player_count = s->players,
      .game_mode = mode, .difficulty = s->difficulty, .resources = s->resources,
      .population = s->population, .starting_age = s->age, .reveal_map = s->reveal,
      .victory = s->victory, .victory_time = s->time, .victory_score = s->score,
      .fixed_positions = 1, .team_together = s->together, .all_techs = s->all_techs,
      .lock_teams = s->lock_teams};
  for (int i = 0; i < 4; ++i) {
    *hal_slot_civ(u, i) = s->civ[i];
    u->settings.player_color[i] = s->color[i];
    u->settings.player_team[i] = s->team[i];
  }
  ps2_rms_fix_mode(&u->settings);
  u->dialog_settings_snapshot = u->settings;
  ps2_menu_set_dialog(u->settings.victory, u->settings.game_mode);
}

/* 343E40 and 343F90 */
static void hal_game_settings_keep(const ps2_rms_config_t *g, ps2_player_setup_t *s) {
  const int civs[4] = {g->player_civ, g->ai_civ, g->ai_civ_extra[0], g->ai_civ_extra[1]};
  *s = (ps2_player_setup_t){
      .map = (uint8_t)g->map_index, .size = (uint8_t)g->map_size,
      .players = (uint8_t)g->player_count, .difficulty = (uint8_t)g->difficulty,
      .resources = (uint8_t)g->resources, .population = (uint8_t)g->population,
      .age = (uint8_t)g->starting_age, .reveal = (uint8_t)g->reveal_map,
      .victory = (uint8_t)g->victory, .together = g->team_together != 0,
      .all_techs = g->all_techs != 0, .lock_teams = g->lock_teams != 0,
      .time = (uint16_t)g->victory_time, .score = (uint16_t)g->victory_score};
  for (int i = 0; i < 4; ++i) {
    s->civ[i] = (uint8_t)civs[i];
    s->color[i] = (uint8_t)g->player_color[i];
    s->team[i] = (uint8_t)g->player_team[i];
  }
}

enum { HAL_MAP_ANY = 14 }; /* 0x2A8A, value 0x18 in 37E050 */

static const char *hal_map_text(int map) {
  return ps2_ui_string(ps2_rms_map_text(map));
}

/* 379AE0, with computer players */
static int hal_map_any(uint32_t seed) {
  static const int maps[10] = {1, 2, 3, 4, 8, 0, 10, 12, 9, 13};
  return maps[seed % 100u / 10u];
}

static void hal_game_settings_init(hal_ui_t *u, int mode) {
  ps2_player_setup_t setup = hal_player.setup; /* 343ED0 */
  if (!hal_player_ready || setup.players == 0)
    ps2_player_setup_default(&setup);
  hal_game_settings_from(u, &setup, mode);
}

/* 3768F0 and 343FE0: two people, each as new, with the rest as it was saved. */
static void hal_net_settings_init(hal_ui_t *u) {
  ps2_player_setup_t setup, saved = hal_player.net;
  ps2_player_setup_default(&setup);
  setup.size = 144; /* 342DF0: a new record has the second size for two, 1, which is 144 wide */
  if (hal_player_ready && saved.players != 0) {
    memcpy(saved.civ, setup.civ, sizeof saved.civ);
    memcpy(saved.color, setup.color, sizeof saved.color);
    memcpy(saved.team, setup.team, sizeof saved.team);
    saved.players = 2;
    setup = saved;
  }
  hal_game_settings_from(u, &setup, PS2_RMS_MODE_RANDOM_MAP);
}

/* 37EA10, for two: the first settings. How many play, and with which people,
 * colour and team, stays. */
static ps2_rms_config_t hal_net_settings_reset(hal_ui_t *u, const ps2_rms_config_t *now) {
  const ps2_rms_config_t kept = u->settings, snapshot = u->dialog_settings_snapshot;
  ps2_player_setup_t setup;
  ps2_rms_config_t first;
  ps2_player_setup_default(&setup);
  hal_game_settings_from(u, &setup, PS2_RMS_MODE_RANDOM_MAP);
  first = u->settings;
  u->settings = kept;
  u->dialog_settings_snapshot = snapshot;
  ps2_menu_set_dialog(snapshot.victory, snapshot.game_mode);
  first.player_count = now->player_count;
  first.player_civ = now->player_civ;
  first.ai_civ = now->ai_civ;
  memcpy(first.ai_civ_extra, now->ai_civ_extra, sizeof first.ai_civ_extra);
  memcpy(first.player_color, now->player_color, sizeof first.player_color);
  memcpy(first.player_team, now->player_team, sizeof first.player_team);
  return first;
}

/* 344A50: what the host had chosen, when it leaves, starts or saves it. */
static void hal_net_settings_keep(const dc_net_menu_t *m) {
  if (hal_player_ready && m->made)
    hal_game_settings_keep(&m->setup, &hal_player.net);
}

static void hal_map_adjust(hal_ui_t *u, int delta) {
  int i = u->settings.map_index;
  do {
    i = (i + delta + HAL_MAP_ANY + 1) % (HAL_MAP_ANY + 1);
    /* 2511: not with computer players, which only a game of two can be without. */
  } while ((i == 5 || i == 11) &&
           (u->settings.people == 0 || u->settings.player_count > 2));
  u->settings.map_index = i;
}

/* Civilization Setting: items 0..3 civ, 4..7 colour, 8..11 team (class 0x900). */
static void hal_civ_dialog_adjust(hal_ui_t *u, int item, int delta) {
  int slot = item % 4;
  if (delta == 0 || item >= 12 || slot >= u->settings.player_count)
    return;
  if (item < 4) {
    int *civ = hal_slot_civ(u, slot);
    if (*civ < 0 || *civ > 13)
      *civ = 0;
    *civ = (*civ + delta + 14) % 14;
  } else if (item < 8) {
    int *color = &u->settings.player_color[slot];
    *color = (*color + delta + 8) % 8;
  } else {
    int *team = &u->settings.player_team[slot];
    *team = (*team + delta + 5) % 5;
  }
}

static const char *hal_game_mode_text(int mode) {
  switch (mode) {
  case PS2_RMS_MODE_REGICIDE:
    return ps2_ui_string(0x2619);
  case PS2_RMS_MODE_DEATHMATCH:
    return ps2_ui_string(0x2617);
  default:
    return ps2_ui_string(0x25b5);
  }
}

static int hal_settings_step(int value, int delta, int count) {
  return (value + delta + count) % count;
}

/* 37E050: four players can have 75 each. */
static int hal_population_limit(const hal_ui_t *u) {
  return u->settings.player_count >= 4 ? 75 : 100;
}

static void hal_settings_dialog_adjust(hal_ui_t *u, int item, int delta) {
  static const int ages[] = {0, 2, 3, 4, 5, 6};
  static const int victories[] = {0, 1, 7, 8};
  static const int times[] = {15000, 13000, 11000, 9000, 7000, 5000, 3000};
  int i;
  if (delta == 0)
    return;
  switch (item) {
  case 0:
    u->settings.difficulty = /* 37E050 lists 4, the easiest, first */
        hal_settings_step(u->settings.difficulty, -delta, 5);
    break;
  case 1:
    u->settings.player_count = hal_clamp_step(
        u->settings.player_count, delta, 2, 4, 1);
    u->settings.population = hal_clamp_step(u->settings.population, 0, 25,
                                            hal_population_limit(u), 0);
    break;
  case 2:
    hal_map_adjust(u, delta);
    break;
  case 3:
    for (i = 0; i < (int)(sizeof(hal_map_sizes) / sizeof(hal_map_sizes[0])); ++i)
      if (u->settings.map_size == hal_map_sizes[i])
        break;
    i = hal_settings_step(i < 3 ? i : 0, delta, 3);
    u->settings.map_size = hal_map_sizes[i];
    break;
  case 4:
    u->settings.resources = hal_settings_step(u->settings.resources, delta, 4);
    break;
  case 5:
    u->settings.population = hal_clamp_step(
        u->settings.population, delta * 25, 25, hal_population_limit(u), 1);
    break;
  case 6:
    u->settings.reveal_map = hal_settings_step(u->settings.reveal_map, delta, 3);
    break;
  case 7:
    for (i = 0; i < (int)(sizeof(ages) / sizeof(ages[0])); ++i)
      if (u->settings.starting_age == ages[i])
        break;
    i = hal_settings_step(i < 6 ? i : 0, delta, 6);
    u->settings.starting_age = ages[i];
    break;
  case 8:
    for (i = 0; i < (int)(sizeof(victories) / sizeof(victories[0])); ++i)
      if (u->settings.victory == victories[i])
        break;
    i = hal_settings_step(i < 4 ? i : 0, delta, 4);
    u->settings.victory = victories[i];
    ps2_menu_set_dialog(u->settings.victory, u->settings.game_mode);
    break;
  case 9:
    for (i = 0; i < (int)(sizeof(times) / sizeof(times[0])); ++i)
      if (u->settings.victory_time == times[i])
        break;
    i = hal_settings_step(i < 7 ? i : 2, delta, 7);
    u->settings.victory_time = times[i];
    break;
  case 10:
    u->settings.victory_score = hal_clamp_step(
        u->settings.victory_score, delta * 1000,
        u->settings.game_mode == PS2_RMS_MODE_DEATHMATCH ? 8000 : 4000, 14000, 1); /* 37E050 */
    break;
  case 11:
    u->settings.team_together = !u->settings.team_together;
    break;
  case 12:
    u->settings.all_techs = !u->settings.all_techs;
    break;
  case 13:
    u->settings.lock_teams = !u->settings.lock_teams;
    break;
  default:
    return;
  }
  u->status[0] = '\0';
}

static void hal_settings_dialog_text(const hal_ui_t *u, int item, char *out,
                                     size_t out_size) {
  static const unsigned difficulty_ids[] = {
      0x2bd0, 0x2bd1, 0x2bd2, 0x2bd3, 0x2bd4};
  static const unsigned resource_ids[] = {0x10e7, 0x2608, 0x2609, 0x260a};
  static const unsigned age_ids[] = {0x10e7, 0x1069, 0x106a, 0x106b, 0x106c,
                                     0x106d};
  static const unsigned reveal_ids[] = {0x261b, 0x261c, 0x261d};
  static const unsigned victory_ids[] = {0x10e7, 0x10e1, 0x10e9, 0x10ea};
  static const int victory_values[] = {0, 1, 7, 8};
  int i;
  switch (item) {
  case 0:
    snprintf(out, out_size, "%s", ps2_ui_string(
        difficulty_ids[hal_clamp_step(u->settings.difficulty, 0, 0, 4, 0)]));
    break;
  case 1:
    snprintf(out, out_size, "%d", u->settings.player_count - (u->settings.people != 0 ? 2 : 1));
    break;
  case 2:
    snprintf(out, out_size, "%s", hal_map_text(u->settings.map_index));
    break;
  case 3:
    snprintf(out, out_size, "%s",
             ps2_ui_string(u->settings.map_size <= 120 ? 0x2973 :
                           u->settings.map_size <= 144 ? 0x2974 : 0x2975));
    break;
  case 4:
    snprintf(out, out_size, "%s", ps2_ui_string(
        resource_ids[hal_clamp_step(u->settings.resources, 0, 0, 3, 0)]));
    break;
  case 5:
    snprintf(out, out_size, "%d", u->settings.population);
    break;
  case 6:
    snprintf(out, out_size, "%s", ps2_ui_string(
        reveal_ids[hal_clamp_step(u->settings.reveal_map, 0, 0, 2, 0)]));
    break;
  case 7:
    for (i = 0; i < 6; ++i)
      if (u->settings.starting_age == (i == 0 ? 0 : i + 1))
        break;
    snprintf(out, out_size, "%s", ps2_ui_string(age_ids[i < 6 ? i : 0]));
    break;
  case 8:
    for (i = 0; i < 4; ++i)
      if (u->settings.victory == victory_values[i])
        break;
    snprintf(out, out_size, "%s", ps2_ui_string(victory_ids[i < 4 ? i : 0]));
    break;
  case 9:
    {
      static const int times[] = {15000, 13000, 11000, 9000, 7000, 5000,
                                  3000};
      for (i = 0; i < 7; ++i)
        if (u->settings.victory_time == times[i])
          break;
      snprintf(out, out_size, "%s", ps2_ui_string(0x2634u + (unsigned)(i < 7 ? i : 2)));
    }
    break;
  case 10:
    snprintf(out, out_size, "%d", u->settings.victory_score);
    break;
  default:
    out[0] = '\0';
    break;
  }
}

static const char *hal_civ_text(int civ) {
  unsigned id = civ >= 0 && civ <= 13 ? 0x27f6u + (unsigned)civ : 0x27f6u;
  const char *text = ps2_ui_string(id);
  return text[0] != '\0' ? text : ps2_rms_civ_name(civ);
}

/* 23AB50: what 310960 writes for the window of the objectives of a random game. */
static void hal_game_summary(const ps2_rms_config_t *g, char *out, size_t out_size) {
  const char *yes = ps2_ui_string(0x0fa3), *no = ps2_ui_string(0x0fa4);
  size_t used;
  snprintf(out, out_size, "%s", ps2_ui_string(
      g->game_mode == PS2_RMS_MODE_REGICIDE ? 0x2679 : g->victory == 1 ? 0x265f :
      g->victory == 7 ? 0x265d : g->victory == 8 ? 0x265e : 0x265c));
#define SUMMARY_LINE(format_id, value)                                           \
  do {                                                                           \
    used = strlen(out);                                                          \
    snprintf(out + used, out_size - used, "\n");                                 \
    used = strlen(out);                                                          \
    snprintf(out + used, out_size - used, ps2_ui_string(format_id), value);      \
  } while (0)
  SUMMARY_LINE(0x25da, ps2_ui_string(hal_map_size_labels[g->map_size <= 120 ? 0 : g->map_size <= 144 ? 1 : 2]));
  SUMMARY_LINE(0x25b6, hal_map_text(g->map_index));
  SUMMARY_LINE(0x25e4, ps2_ui_string(g->starting_age >= 2 && g->starting_age <= 6
                                         ? 0x1067u + (unsigned)g->starting_age : 0x10e7));
  SUMMARY_LINE(0x25e5, ps2_ui_string(g->resources >= 1 && g->resources <= 3
                                         ? 0x25e5u + (unsigned)g->resources : 0x10e7));
  if (g->people == 0)
    SUMMARY_LINE(0x25e0, ps2_ui_string(g->difficulty >= 0 && g->difficulty <= 4
                                           ? 0x2bd0u + (unsigned)g->difficulty : 0x2bd2));
  SUMMARY_LINE(0x25e9, g->team_together ? yes : no);
  SUMMARY_LINE(0x25b8, g->reveal_map != 0 ? yes : no);
  SUMMARY_LINE(0x25ec, g->all_techs ? yes : no);
  SUMMARY_LINE(0x25f0, g->population);
#undef SUMMARY_LINE
}

static void hal_describe_game(ps2_campaign_session_t *session, const ps2_rms_config_t *g) {
  char text[1024];
  ps2_scenario_t *scenario;
  char *copy;
  if (session == NULL || session->world == NULL)
    return;
  hal_game_summary(g, text, sizeof text);
  copy = malloc(strlen(text) + 1);
  if (copy == NULL)
    return; /* the window says nothing, as before */
  strcpy(copy, text);
  scenario = &session->world->scenario;
  free(scenario->message[0]);
  scenario->message[0] = copy;
  scenario->message_id[0] = -1;
}

static void hal_multimedia_release(hal_ui_t *u);
static void hal_credits_release(hal_ui_t *u);

/* Frees every menu resource that its own loader reads again on demand. A
 * scenario needs this space while it loads. */
static void hal_drop_menu_cache(hal_ui_t *u) {
  int i;
  for (i = 0; i < HAL_MAX_BLOBS; ++i) {
    free(u->blobs[i].data);
    memset(&u->blobs[i], 0, sizeof(u->blobs[i]));
  }
  free(u->keyboard_art);
  u->keyboard_art = NULL;
  free(u->language_art);
  u->language_art = NULL;
  free(u->title_art);
  u->title_art = NULL;
  free(u->logo_art);
  u->logo_art = NULL;
  hal_multimedia_release(u);
  hal_credits_release(u);
}

/* 377340: the civilizations left to chance are all different. */
static void hal_civs_any(ps2_rms_config_t *cfg, uint32_t seed) {
  int *slot[4] = {&cfg->player_civ, &cfg->ai_civ, &cfg->ai_civ_extra[0], &cfg->ai_civ_extra[1]};
  int rolled[4];
  for (int i = 0; i < 4; ++i) {
    int again;
    rolled[i] = 1 + (int)((seed >> (8 * i)) % 13u);
    do {
      again = 0;
      for (int k = 0; k < i; ++k)
        again |= rolled[k] == rolled[i];
      if (again)
        rolled[i] = rolled[i] % 13 + 1;
    } while (again);
    if (*slot[i] == 0)
      *slot[i] = rolled[i];
  }
}

/* 377340: the fanfare of the chosen civilization, 0 for a random one. */
static uint16_t hal_civ_fanfare(int civ) {
  static const uint16_t cue[14] = {0x300f, 0x3014, 0x300a, 0x300b, 0x3011, 0x300c, 0x3009,
                                   0x3015, 0x300e, 0x3010, 0x3012, 0x3013, 0x300d, 0x3008};
  return cue[civ < 0 || civ > 13 ? 0 : civ];
}

/* Returns when it ends, in ms, or 0 if there is no sound. */
static uint64_t hal_fanfare(int civ) {
  ps2_audio_stream_t music;
  const uint16_t cue = hal_civ_fanfare(civ);
  if (!hal_audio_ready)
    return 0;
  (void)ps2_audio_play(0x4015, 64, 127, hal_options.sound_volume);
  if (ps2_audio_stream_resolve(cue, &music) != 1 || music.rate == 0 || music.channels == 0 ||
      ps2_audio_stream_start_once(cue, hal_options.music_volume) < 0)
    return 0;
  return hal_now_ms() + (uint64_t)(music.lead_bytes + music.bytes) / 16u * 28u * 1000u /
                            (music.channels * music.rate);
}

/* 2FC950: the person goes by the name of the player's profile. */
static void hal_name_player(ps2_campaign_session_t *session) {
  if (session != NULL && session->world != NULL && session->people == 0 &&
      hal_player.name[0] != '\0') {
    snprintf(session->world->scenario.player_name[0],
             sizeof session->world->scenario.player_name[0], "%s", hal_player.name);
    session->world->scenario.player_name_id[0] = -1;
  }
}

static void hal_start_game_settings(hal_ui_t *u) {
  const uint64_t fanfare_end = hal_fanfare(u->settings.player_civ);
  ps2_rms_config_t cfg = u->settings;
  uint32_t seed = (uint32_t)time(NULL) ^ ((uint32_t)hal_turns << 16);
  cfg.seed = seed;
  cfg.rules = PS2_RULES_CURRENT;
  if (cfg.map_index == HAL_MAP_ANY)
    cfg.map_index = hal_map_any(seed >> 4);
  hal_civs_any(&cfg, seed);
  ps2_campaign_session_release(u->session);
  u->session = NULL;
  u->session_status[0] = '\0';
  hal_drop_menu_cache(u);
  {
    uint64_t t0 = hal_now_ms();
    u->session = ps2_rms_generate_session(&cfg, u->los_tables,
                                          u->session_status,
                                          sizeof(u->session_status));
    hal_name_player(u->session);
    hal_describe_game(u->session, &cfg);
    printf("hal: random map generated in %lu ms (at %lu ms)\n",
           (unsigned long)(hal_now_ms() - t0), (unsigned long)hal_now_ms());
  }
  if (u->session == NULL || u->session->world == NULL) {
    ps2_campaign_session_release(u->session);
    u->session = NULL;
    u->status[0] = '\0'; /* the original shows no diagnostic text */
    fprintf(stderr, "hal: game settings launch failed: %s\n",
            u->session_status);
    return;
  }
  u->session_settings = cfg;
  u->request = DC_REQUEST_PLAY_SCENARIO;
  u->status[0] = '\0';
#ifdef _arch_dreamcast
  while (hal_now_ms() < fanfare_end) /* 25D330: the game waits for it */
    thd_sleep(10);
#else
  (void)fanfare_end;
#endif
#if defined(_arch_dreamcast) && !defined(AOE2DC_AUTOTEST)
  hal_quit_requested = 1;
#endif
}

/* A saved game may be of a mission that this player has not reached, because
 * its profile is not loaded: it opens anyway, and the profile stays as it is. */
static ps2_campaign_session_t *hal_mission_session(hal_ui_t *u, int campaign, int scenario) {
  ps2_campaign_record_t *rec = &u->records[campaign];
  const ps2_campaign_record_t before = *rec;
  ps2_campaign_session_t *session;
  int staging;
  if (scenario < 0 || scenario >= rec->count || scenario >= PS2_CAMPAIGN_MAX_STATUS)
    return NULL;
  /* A game in play has dropped the buffer: take it only for this read. */
  if ((staging = ps2_campaign_acquire_staging()) < 0)
    return NULL;
  if (rec->status[scenario] == 0)
    rec->status[scenario] = 2;
  if (rec->unlocked < scenario)
    rec->unlocked = scenario;
  session = ps2_campaign_session_load(rec, scenario, u->los_tables, u->session_status,
                                      sizeof u->session_status);
  rec->unlocked = before.unlocked;
  rec->status[scenario] = before.status[scenario];
  if (staging > 0)
    ps2_campaign_release_staging();
  return session;
}

/* The game chosen in the menu, for dc_menu_play_scenario. */
static uint8_t *hal_load_data;
static size_t hal_load_size;
static int hal_load_failed; /* say it when the menu is back */

/* Prepares the mission or random map of a saved game. The screen is the one
 * of its campaign, as if the mission had been chosen there. */
static ps2_campaign_session_t *hal_saved_session(hal_ui_t *u,
                                                 const ps2_live_save_info_t *info,
                                                 dc_screen_t *screen) {
  static const dc_screen_t screens[] = {DC_SCREEN_CAM_JOAN, DC_SCREEN_CAM_SALADIN,
      DC_SCREEN_CAM_GENGHIS, DC_SCREEN_CAM_BARBAROSSA, DC_SCREEN_TUTORIAL};
  ps2_campaign_session_t *session = NULL;
  u->session_status[0] = '\0';
  if (info->campaign < 0) {
    *screen = DC_SCREEN_MAIN_SINGLE;
    session = ps2_rms_generate_session(&info->rms, u->los_tables, u->session_status,
                                       sizeof u->session_status);
    hal_name_player(session);
    hal_describe_game(session, &info->rms);
    if (session != NULL)
      u->session_settings = info->rms;
  } else if (info->campaign < (int)(sizeof screens / sizeof *screens)) {
    const int c = info->campaign == 4 ? u->tutorial_index : info->campaign;
    *screen = screens[info->campaign];
    if (c >= 0 && c < PS2_CAMPAIGN_COUNT && u->records[c].info != NULL &&
        (int32_t)u->records[c].info->resource == info->campaign_resource &&
        info->scenario < u->records[c].count)
      session = hal_mission_session(u, c, info->scenario);
    if (session != NULL) {
      session->rules = info->rms.rules;
      session->difficulty = info->difficulty;
    }
  }
  if (session == NULL || session->world == NULL) {
    fprintf(stderr, "hal: no mission for the saved game: %s\n", u->session_status);
    ps2_campaign_session_release(session);
    return NULL;
  }
  return session;
}

static void hal_saves_close(hal_ui_t *u) {
  if (u->saves != NULL) {
    dc_saves_close(u->saves);
    free(u->saves);
    u->saves = NULL;
  }
}

static const dc_saves_io_t *hal_saves_io(void) {
#ifdef _arch_dreamcast
  return dc_saves_vmu();
#else
  return NULL;
#endif
}

static int hal_saves_open(hal_ui_t *u, const dc_saves_io_t *io, unsigned message) {
  if (io == NULL || (u->saves == NULL && (u->saves = malloc(sizeof *u->saves)) == NULL))
    return 0;
  if (message != 0)
    dc_saves_open_message(u->saves, DC_SAVES_LOAD, io, message);
  else
    dc_saves_open(u->saves, DC_SAVES_LOAD, io, NULL, 0);
  return 1;
}

/* The game of two consoles, from its first screen until its world is gone. */
typedef struct {
  dc_net_menu_t menu;
  ps2_net_game_t game;
  int settings; /* their screen is in front */
  int writing;  /* so is the keyboard of the screen, for the message */
#ifdef _arch_dreamcast
  dc_net_lan_t lan;
  dc_net_cable_t cable;
  dc_net_modem_t modem;
#endif
} hal_net_t;
static hal_net_t *hal_net;
static char hal_net_number[PS2_NET_MODEM_NUMBER]; /* the last one that was called */
static uint64_t hal_ach_leave; /* 23ED50: after a game of two they do not stay */

static int hal_keyboard_connected(void);
static void hal_net_saved(hal_ui_t *u);
static void hal_net_release(void) {
  if (hal_net != NULL) {
    ps2_net_game_close(&hal_net->game);
    free(hal_load_data); /* it was for that match only */
    hal_load_data = NULL;
  }
  free(hal_net);
  hal_net = NULL;
}

static void hal_achievements_leave(hal_ui_t *u);

/* After an input or some work on the card. 1 when the screen changed. */
static int hal_saves_finish(hal_ui_t *u) {
  dc_saves_t *saves = u->saves;
  dc_screen_t screen;
  if (saves->result == DC_SAVES_CLOSED) {
    hal_saves_close(u);
    return 1;
  }
  if (saves->result != DC_SAVES_LOADED)
    return 0;
  if (hal_net != NULL) {
    hal_net_saved(u);
    return 1;
  }
  ps2_campaign_session_release(u->session);
  hal_drop_menu_cache(u);
  u->session = hal_saved_session(u, &saves->info, &screen);
  if (u->session == NULL)
    return hal_saves_open(u, saves->io, 50126);
  if (u->screen == DC_SCREEN_ACHIEVEMENTS) /* from "Play Again" */
    hal_achievements_leave(u);
  u->screen = screen;
  u->selected = saves->info.campaign < 0 ? 4 : saves->info.scenario;
  free(hal_load_data);
  hal_load_data = saves->data;
  hal_load_size = saves->size;
  saves->data = NULL;
  hal_saves_close(u);
  u->request = DC_REQUEST_PLAY_SCENARIO;
  hal_quit_requested = 1;
  return 0;
}

static void hal_tree_close(hal_ui_t *u) {
  if (u->tree != NULL) {
    dc_tech_tree_close(u->tree);
    free(u->tree);
    u->tree = NULL;
    hal_drop_menu_cache(u); /* its pictures take 640 KB */
  }
}

static int hal_tree_load(ps2_tech_tree_t *tree, int civ) {
  ps2_tech_tree_data_t data;
  uint8_t *trees = ps2_campaign_load_resource(PS2_TECH_TREE_ENTRY, &data.tree_size);
  uint8_t *techs = ps2_campaign_load_resource(165, &data.tech_size);
  uint8_t *effects = ps2_campaign_load_resource(166, &data.effect_size);
  uint8_t *units = ps2_campaign_load_resource(172 + civ, &data.civ_size);
  int rc = -1;
  data.tree = trees;
  data.techs = techs;
  data.effects = effects;
  data.civ = units;
  if (trees != NULL && techs != NULL && effects != NULL && units != NULL)
    rc = ps2_tech_tree_build(tree, &data, civ);
  free(trees);
  free(techs);
  free(effects);
  free(units);
  return rc;
}

/* 381280: the tree of the first player's civilization, or of the first one
 * when it is random. 0, or -1 with the menu as it was. */
static int hal_tree_open(hal_ui_t *u, int civ) {
  ps2_tech_tree_t tree;
  size_t size = 0;
  uint8_t *atlas;
  hal_tree_close(u);
  hal_drop_menu_cache(u);
  if (hal_tree_load(&tree, civ < 1 ? 1 : civ) < 0)
    return -1;
  atlas = ps2_campaign_load_resource(194, &size);
  u->tree = malloc(sizeof *u->tree);
  if (atlas == NULL || u->tree == NULL) {
    free(atlas);
    free(u->tree);
    u->tree = NULL;
    ps2_tech_tree_free(&tree);
    return -1;
  }
  dc_tech_tree_open(u->tree, &tree, atlas, size, (uint32_t)hal_now_ms());
  return 0;
}

/* After an input. 1 when the screen changed. */
static int hal_tree_finish(hal_ui_t *u) {
  if (u->tree->closed) {
    hal_tree_close(u);
    return 1;
  }
  if (u->tree->want_civ != 0) {
    ps2_tech_tree_t tree;
    if (hal_tree_load(&tree, u->tree->want_civ) < 0) {
      fprintf(stderr, "hal: technology tree unavailable\n");
      hal_tree_close(u);
      return 1;
    }
    dc_tech_tree_replace(u->tree, &tree);
    return 1;
  }
  return 0;
}

static const uint8_t *hal_tree_picture(void *context, unsigned slp, size_t *size) {
  const hal_blob_t *b = hal_blob(context, 1, slp);
  *size = b == NULL ? 0 : b->size;
  return b == NULL ? NULL : b->data;
}

static int hal_compose_tree(hal_ui_t *u) {
  const dc_tech_tree_draw_t draw = {u, {u->fb16, TEX_W, SCREEN_W, SCREEN_H}, u->lut,
                                    hal_tree_picture};
  return hal_use_palette(u, 50500) < 0 ? -1 : dc_tech_tree_draw(u->tree, &draw);
}

static int hal_history_read(void *context, uint32_t offset, void *out, size_t size) {
  return disc_read_exact(context, offset, out, size);
}

static void hal_history_close(hal_ui_t *u) {
  if (u->history != NULL) {
    dc_history_close(u->history);
    free(u->history);
    u->history = NULL;
    hal_drop_menu_cache(u);
  }
}

/* 1D990D0. The three pieces of a row are read when it opens. */
static int hal_history_show(hal_ui_t *u, int row) {
  static const unsigned slps[2] = {PS2_HISTORY_LARGE, PS2_HISTORY_SMALL};
  const ps2_history_file_t pictures = {hal_history_read, u->file};
  ps2_history_picture_t picture[2] = {{0}, {0}};
  ps2_history_file_t texts = {hal_history_read, NULL};
  ps2_history_t history;
  char path[sizeof u->language_directory + 32], *text = NULL;
  FILE *f;
  int rc = -1;
  snprintf(path, sizeof path, "%s/%s-HIST.BIN", u->language_directory,
           ps2_ui_language_code(ps2_ui_language()));
  f = fopen(path, "rb");
  if (f == NULL) {
    fprintf(stderr, "hal: %s is not in this disc\n", path);
    return -1;
  }
  texts.context = f;
  if (setvbuf(f, NULL, _IONBF, 0) == 0 && ps2_history_open(&history, &texts) == 0)
    text = ps2_history_text(&history, &texts, row);
  fclose(f);
  for (int i = 0; i < 2 && text != NULL; ++i) {
    uint32_t offset, size;
    if (drs_find(&u->archive, "slp", (int32_t)slps[i], &offset, &size) != 0 ||
        ps2_history_picture(&picture[i], &pictures, offset, size, row) < 0)
      break;
    if (i == 1)
      rc = dc_history_show(u->history, row, text, &picture[0], &picture[1]);
  }
  if (rc < 0) {
    free(text);
    free(picture[0].px);
    free(picture[1].px);
  }
  return rc;
}

/* 257E40, choice 3. 0, or -1 with the menu as it was. */
static int hal_history_open(hal_ui_t *u) {
  hal_sin_t s;
  hal_history_close(u);
  hal_drop_menu_cache(u);
  u->history = malloc(sizeof *u->history);
  if (u->history == NULL)
    return -1;
  dc_history_open(u->history, (uint32_t)hal_now_ms());
  if (hal_history_show(u, 0) < 0 || hal_parse_sin(u, 50062, &s) < 0 ||
      hal_use_palette(u, s.pal_id) < 0 || hal_ensure_background(u, 50062, &s) < 0) {
    hal_history_close(u);
    return -1;
  }
  hal_drop_menu_cache(u); /* the background is already in its own place */
  return 0;
}

/* After an input. 1 when the screen changed. */
static int hal_history_finish(hal_ui_t *u) {
  const int row = u->history->want;
  u->history->want = -1;
  if (row >= 0 && hal_history_show(u, row) < 0)
    u->history->closed = 1;
  if (u->history->closed) {
    hal_history_close(u);
    u->selected = ps2_menu_back(&u->screen);
    u->status[0] = '\0';
  }
  return row >= 0 || u->history == NULL;
}

/* Frees one resource, to be read again on demand. */
static void hal_blob_free(hal_ui_t *u, int slp, unsigned id) {
  for (int i = 0; i < HAL_MAX_BLOBS; ++i)
    if (u->blobs[i].data != NULL && u->blobs[i].key == (id | (slp ? 0x80000000u : 0u))) {
      free(u->blobs[i].data);
      memset(&u->blobs[i], 0, sizeof u->blobs[i]);
    }
}

static void hal_port_credits_close(hal_ui_t *u) {
  if (u->port_credits == NULL)
    return;
  free(u->port_credits);
  u->port_credits = NULL;
  hal_blob_free(u, 1, DC_CREDITS_BARS);
  hal_blob_free(u, 0, DC_CREDITS_BARS_PALETTE);
}

/* The last row of the main menu. 0, or -1 with the menu as it was. */
static int hal_port_credits_open(hal_ui_t *u) {
  const unsigned sin = screen_sin[DC_SCREEN_PORT_CREDITS];
  const hal_blob_t *b;
  hal_sin_t s;
  hal_port_credits_close(u);
  u->port_credits = malloc(sizeof *u->port_credits);
  b = hal_blob(u, 0, DC_CREDITS_BARS_PALETTE);
  if (u->port_credits == NULL || b == NULL || hal_palette(b->data, b->size, u->port_credits->bar_colors) != 0 ||
      dc_credits_open(&u->port_credits->page, (uint32_t)hal_now_ms()) < 0 ||
      hal_parse_sin(u, sin, &s) < 0 || hal_use_palette(u, s.pal_id) < 0 ||
      hal_ensure_background(u, sin, &s) < 0) {
    fprintf(stderr, "hal: cannot open the credits of the port\n");
    hal_port_credits_close(u);
    return -1;
  }
#ifdef _arch_dreamcast
  (void)mouse_wheel(); /* what it turned in the menu does not count */
#endif
  hal_blob_free(u, 1, s.bg_slp); /* it is already in its own place */
  return 0;
}

/* After the aspect and the card, before the intros. Without it the game goes on. */
static void hal_notice_open(hal_ui_t *u) {
  const unsigned sin = screen_sin[DC_SCREEN_NOTICE];
  hal_sin_t s;
  u->request = DC_REQUEST_ASPECT_SELECTED;
  u->notice = malloc(sizeof *u->notice);
  if (u->notice == NULL || hal_parse_sin(u, sin, &s) < 0 || hal_use_palette(u, s.pal_id) < 0 ||
      hal_ensure_background(u, sin, &s) < 0 ||
      dc_notice_open(u->notice, (uint32_t)hal_now_ms()) < 0) {
    fprintf(stderr, "hal: cannot show the notice of the port\n");
    free(u->notice);
    u->notice = NULL;
    hal_quit_requested = 1;
    return;
  }
  hal_blob_free(u, 1, s.bg_slp);
  u->screen = DC_SCREEN_NOTICE;
  u->selected = 0;
  u->mouse_attached = 0; /* there is nothing to point at */
}

/* 1 when the screen changed. */
static int hal_notice_update(hal_ui_t *u, uint32_t now, int button) {
  int changed;
  if (u->notice == NULL)
    return 0;
  changed = dc_notice_update(u->notice, now, button);
  if (!u->notice->closed)
    return changed;
  free(u->notice);
  u->notice = NULL;
  hal_quit_requested = 1;
  return 0;
}

static void hal_port_credits_leave(hal_ui_t *u) {
  hal_port_credits_close(u);
  u->selected = ps2_menu_back(&u->screen);
  u->status[0] = '\0';
}

static int hal_restart_session(hal_ui_t *u, ps2_campaign_session_t **session,
                                int campaign) {
  int scenario, difficulty;
  if (*session == NULL || campaign < -1 || campaign >= PS2_CAMPAIGN_COUNT ||
      ((*session)->campaign_resource != 0 &&
       (campaign < 0 || u->records[campaign].info == NULL ||
        u->records[campaign].info->resource != (*session)->campaign_resource))) {
    fprintf(stderr, "hal: invalid session source for restart\n");
    return -1;
  }
  scenario = (*session)->scenario_index;
  difficulty = (*session)->difficulty;
  /* Reload the scenario and its owned resources before constructing a new
   * live world, so Dreamcast never holds two sessions at once. */
  ps2_campaign_session_release(*session);
  *session = NULL;
  if (campaign >= 0)
    *session = hal_mission_session(u, campaign, scenario);
  else
    *session = ps2_rms_generate_session(&u->session_settings, u->los_tables,
                                         u->session_status,
                                         sizeof u->session_status);
  if (*session == NULL) {
    fprintf(stderr, "hal: could not restart game: %s\n", u->session_status);
    return -1;
  }
  if (campaign < 0) {
    hal_name_player(*session);
    hal_describe_game(*session, &u->session_settings);
  }
  (*session)->difficulty = difficulty;
  return 0;
}

/* Text button: button_file tile (frame 0), bevel_colors and centred font 2
 * text in text_color or focus_color. The GS fill path of the PS2 button class
 * is not traced; this follows the .sin data it consumes. */
/* Font 5 is font 4 with its lines 10 apart, one over another: it is no use for
 * more than a line. The first of the panel fonts, from the given one down, with room for a line
 * of w pixels: some translations are wider than the place of the original. */
static int hal_fit(int font, int w, const char *text) {
  static const uint8_t smaller[4] = {2, 4, 3, 4};
  while (font < 4 && ps2_ui_text_width(font, text) > w)
    font = smaller[font];
  return font;
}

/* The same for wrapped text, without splitting a word. */
static int hal_fit_box(int font, int w, int h, const char *text) {
  static const uint8_t smaller[4] = {2, 4, 3, 4};
  for (; font < 4; font = smaller[font]) {
    const char *p = text;
    int fits = ps2_ui_text_lines(font, w, text) * ps2_ui_font_height(font) <= h;
    while (fits && *p != '\0') {
      char word[64];
      const size_t length = strcspn(p, " \n");
      snprintf(word, sizeof word, "%.*s", (int)length, p);
      fits = ps2_ui_text_width(font, word) <= w;
      p += length;
      p += strspn(p, " \n");
    }
    if (fits)
      break;
  }
  return font;
}

static void hal_one_line(char *text) {
  for (; *text != '\0'; ++text)
    if (*text == '\n' || *text == '\r')
      *text = ' ';
}

#ifndef _arch_dreamcast
static void hal_texts_button(const ps2_item_t *it); /* hal_verify_texts */
#endif

static void hal_draw_button(hal_ui_t *u, const hal_sin_t *s,
                            const ps2_item_t *it, int focused) {
  ps2_surface_t surf = {u->fb16, TEX_W, SCREEN_W, SCREEN_H};
  hal_frame_t tile;
  const char *text = hal_item_text(it);
  const int font = hal_fit(2, it->w - 6, text);
  int fh = ps2_ui_font_height(font), tw = ps2_ui_text_width(font, text);
  if (hal_frame(hal_blob(u, 1, s->button_slp), 0, &tile) == 0 && tile.w > 0 &&
      tile.h > 0) {
    int y, x;
    for (y = it->y; y < it->y + it->h && y < SCREEN_H; ++y)
      for (x = it->x; x < it->x + it->w && x < SCREEN_W; ++x) {
        uint8_t c = tile.px[((y - it->y) % tile.h) * tile.stride +
                            (x - it->x) % tile.w];
        if (x >= 0 && y >= 0)
          u->fb16[y * TEX_W + x] = u->lut[c];
      }
  }
  hal_bevel(u, s, it->x, it->y, it->w, it->h);
#ifndef _arch_dreamcast
  hal_texts_button(it);
#endif
  ps2_ui_draw_text(&surf, font, it->x + (it->w - tw) / 2,
                   it->y + (it->h - fh) / 2, text,
                   rgb565(focused ? s->focus1 : s->text1),
                   rgb565(focused ? s->focus2 : s->text2));
}

static int hal_profiles_reload(void) {
  ps2_player_profiles_t *loaded;
  int slot = -1, recovered = 0, result;
#ifdef _arch_dreamcast
  maple_device_t *dev = maple_enum_type(0, MAPLE_FUNC_MEMCARD);
  char directory[8];
  if (dev == NULL) {
    hal_profiles_state = 0;
    hal_profile_free_kb = -1;
    hal_profiles.count = 0;
    return 0;
  }
  snprintf(directory, sizeof directory, "/vmu/%c%d", 'a' + dev->port, dev->unit);
  if (strcmp(directory, hal_profile_directory) != 0) {
    snprintf(hal_profile_directory, sizeof hal_profile_directory, "%s", directory);
    hal_player_index = -1;
  }
  hal_profiles_io.read = hal_profile_read;
  hal_profiles_io.write = hal_profile_write;
  int blocks = vmufs_free_blocks(dev);
  hal_profile_free_kb = blocks >= 0 ? blocks / 2 : -1;
  if (blocks < 0)
    fprintf(stderr, "hal: cannot read VMU free space\n");
#endif
  if (hal_profiles_io.read == NULL) {
    hal_profiles_state = 0;
    return 0;
  }
  loaded = calloc(1, sizeof(*loaded));
  if (loaded == NULL) {
    fprintf(stderr, "hal: cannot allocate VMU profile list\n");
    hal_profiles_state = -1;
    return -1;
  }
  result = ps2_player_profiles_load(loaded, &slot, &recovered, &hal_profiles_io);
  if (result >= 0) {
    hal_profiles = *loaded;
    hal_profiles_slot = slot;
    hal_profiles_state = recovered ? 2 : 1;
    if (hal_player_index >= 0 &&
        ((unsigned)hal_player_index >= hal_profiles.count ||
         strcmp(hal_profiles.profiles[hal_player_index].name,
                 hal_player_saved_name) != 0))
      hal_player_index = -1;
  } else {
    hal_profiles_state = -1;
    hal_profiles.count = 0;
  }
  free(loaded);
  return result;
}

static void hal_player_options(void) {
  hal_player.sound_attenuation = (uint8_t)(50 - hal_options.sound_volume);
  hal_player.music_attenuation = (uint8_t)(50 - hal_options.music_volume);
  hal_player.stereo = (uint8_t)hal_options.stereo;
  hal_player.scroll_delay = (uint8_t)(110 - hal_options.scroll_speed);
  hal_player.taunts = (uint8_t)hal_options.audio_taunts;
  hal_player.speed = (int8_t)hal_options.game_speed;
  hal_player.screen_x = (int8_t)hal_options.screen_x;
  hal_player.screen_y = (int8_t)hal_options.screen_y;
  hal_player.garrison_button = (uint8_t)hal_options.garrison_button;
  hal_player.trigger_clicks = (uint8_t)hal_options.trigger_clicks;
  ps2_hotkeys_save(dc_hotkeys_current(), hal_player.hotkeys);
}

static int hal_player_store(void) {
  ps2_player_profiles_t *save;
  int index, slot;
  if (!hal_player_ready || hal_profiles_reload() < 0 ||
      hal_profiles_state <= 0 || hal_profiles_io.write == NULL) {
    fprintf(stderr, "hal: player not saved; VMU unavailable/unreadable\n");
    return -1;
  }
  index = hal_player_index < 0 ? (int)hal_profiles.count : hal_player_index;
  if (index >= PS2_PLAYER_PROFILE_LIMIT) {
    fprintf(stderr, "hal: maximum VMU player count reached\n");
    return -1;
  }
  save = malloc(sizeof(*save));
  if (save == NULL) {
    fprintf(stderr, "hal: cannot allocate player save\n");
    return -1;
  }
  hal_player_options();
  *save = hal_profiles;
  save->video = (uint8_t)hal_options.video;
  save->profiles[index] = hal_player;
  if ((unsigned)index == save->count)
    ++save->count;
  slot = hal_profiles_slot;
  if (ps2_player_profiles_commit(save, &slot, &hal_profiles_io) < 0) {
    free(save);
    return -1;
  }
  hal_profiles = *save;
  hal_profiles_slot = slot;
  hal_player_index = index;
  snprintf(hal_player_saved_name, sizeof hal_player_saved_name, "%s", hal_player.name);
  free(save);
  printf("hal: player saved and read-back verified: %s\n", hal_player.name);
  return 0;
}

int dc_player_save(void) {
  return hal_player_store() >= 0 ? 0 : hal_profiles_state == 0 ? 50112 : 50118;
}

static void hal_player_record_progress(hal_ui_t *u, int i) {
    int count = u->records[i].count;
    int maximum = count > 0 ? count - 1 : 0;
    if (maximum >= PS2_CAMPAIGN_MAX_STATUS)
      maximum = PS2_CAMPAIGN_MAX_STATUS - 1;
    u->records[i].unlocked = hal_player.progress.unlocked[i] < maximum
        ? hal_player.progress.unlocked[i] : maximum;
    memset(u->records[i].status, 0, sizeof u->records[i].status);
    if (count > PS2_CAMPAIGN_MAX_STATUS)
      count = PS2_CAMPAIGN_MAX_STATUS;
    if (count > 0)
      memcpy(u->records[i].status, hal_player.progress.status[i], (size_t)count);
}

static int hal_player_apply_progress(hal_ui_t *u) {
  for (int i = 0; i < PS2_CAMPAIGN_COUNT; ++i) {
    int current;
    hal_player_record_progress(u, i);
    ps2_campaign_free_list(u->scenario_lists[i], u->scenario_counts[i]);
    u->scenario_lists[i] = NULL;
    u->scenario_counts[i] =
        ps2_func_342B60(&u->records[i], &u->scenario_lists[i], &current);
    if (u->scenario_counts[i] < 0) {
      u->scenario_counts[i] = 0;
      fprintf(stderr, "hal: cannot update player's campaign list\n");
      hal_runtime_error = hal_quit_requested = 1;
      return -1;
    }
  }
  hal_publish_scenarios(u);
  return 0;
}

static void hal_player_close(hal_ui_t *u, int enter_main) {
  u->keyboard_open = 0;
  free(u->keyboard_art);
  u->keyboard_art = NULL;
  u->player_modal = HAL_PLAYER_NONE;
  if (u->player_from_options && !enter_main) {
    dc_screen_t from = DC_SCREEN_OPTIONS;
    u->selected = ps2_menu_back(&from);
    u->screen = from;
    u->player_from_options = 0;
    return;
  }
  u->player_from_options = 0;
  if (u->player_from_settings && !enter_main) {
    u->screen = DC_SCREEN_GAME_SETTINGS;
    u->selected = u->player_from_settings;
    u->player_from_settings = 0;
    return;
  }
  u->player_from_settings = 0;
  u->screen = enter_main ? DC_SCREEN_MAIN : DC_SCREEN_MAIN_PLAYER;
  u->selected = enter_main ? ps2_menu_default_focus(u->screen) : 1;
  if (u->player_returns && !enter_main) { /* saved from the missions of a campaign */
    u->screen = u->player_return;
    u->selected = ps2_menu_scenario_count(u->screen) + 1;
  }
  u->player_returns = 0;
}

static int hal_player_activate(hal_ui_t *u,
                                const ps2_player_profile_t *profile, int index) {
  dc_options_t options = {50 - profile->sound_attenuation,
                          50 - profile->music_attenuation, profile->stereo,
                          110 - profile->scroll_delay, profile->taunts,
                          profile->speed, profile->screen_x, profile->screen_y,
                          profile->garrison_button, profile->trigger_clicks,
                          hal_options.video};
  if (dc_options_apply(&options) < 0)
    return -1;
  hal_player = *profile;
  ps2_hotkeys_load(dc_hotkeys_current(), profile->hotkeys);
  hal_player_ready = 1;
  hal_player_index = index;
  snprintf(hal_player_saved_name, sizeof hal_player_saved_name, "%s",
            index < 0 ? "" : profile->name);
  if (hal_player_apply_progress(u) < 0)
    return -1;
  hal_player_close(u, 1);
  return 0;
}

static void hal_player_error(hal_ui_t *u, unsigned id) {
  u->player_modal = HAL_PLAYER_ERROR;
  u->player_error = id;
  u->keyboard_open = 0;
  u->selected = 0;
}

static void hal_player_select(hal_ui_t *u, int from_menu, int deleting) {
  if (u->screen == DC_SCREEN_TITLE) {
    free(u->title_art);
    u->title_art = NULL;
  }
  u->screen = DC_SCREEN_PLAYER_SELECT;
  u->player_poll_tick = hal_now_ms();
  u->player_from_menu = from_menu;
  u->player_from_settings = u->player_from_options = 0;
  u->player_delete = deleting;
  u->player_rename = 0;
  u->player_modal = HAL_PLAYER_NONE;
  u->player_first = 0;
  u->keyboard_open = 0;
  (void)hal_profiles_reload();
  u->selected = hal_profiles.count > 0 ? 0 : (int)hal_profiles.count;
  if (hal_profiles_state < 0)
    hal_player_error(u, 50121);
  else if (hal_profiles_state == 2)
    hal_player_error(u, 50121); /* Recovery is visible, not a silent success. */
}

static void hal_player_edit(hal_ui_t *u, int rename) {
  memset(u->player_name, 0, sizeof u->player_name);
  if (rename)
    snprintf(u->player_name, sizeof u->player_name, "%s", hal_player.name);
  u->player_cursor = (unsigned)strlen(u->player_name);
  u->player_rename = rename;
  u->player_modal = HAL_PLAYER_NAME;
  u->keyboard_open = 0;
  u->keyboard_page = 0;
  u->keyboard_case = 0;
  u->keyboard_accent = 0;
  u->keyboard_accents = 0;
  u->keyboard_column = 2;
  u->keyboard_row = 1;
  u->selected = 2;
}

static void hal_player_confirm_name(hal_ui_t *u) {
  if (u->player_name[0] == '\0')
    snprintf(u->player_name, sizeof u->player_name, "%s", ps2_ui_string(50006));
  u->keyboard_open = 0;
  u->player_modal = HAL_PLAYER_CONFIRM_NAME;
  u->selected = 0;
}

/* 33A5D0: what the keys do to the text. The sound of it, or 0 when nothing. */
static unsigned hal_text_key(hal_ui_t *u, char *text, unsigned *cursor, unsigned limit, int code,
                             int virtual_key) {
  size_t length = strlen(text);
  unsigned cue = 0x40fe;
  if (*cursor > length)
    *cursor = (unsigned)length;
  switch (code) {
  case 0x11:
    if (u->keyboard_page == 2)
      return 0;
    u->keyboard_page = u->keyboard_page == 1 ? 0 : 1;
    u->keyboard_case = u->keyboard_page;
    u->keyboard_accent = 0;
    break;
  case 0x13:
    u->keyboard_page = 2;
    u->keyboard_accents = 0;
    u->keyboard_accent = 0;
    u->keyboard_column = u->keyboard_row = 0;
    break;
  case 0x12:
    if (u->keyboard_page == 2 || u->keyboard_accent != 0)
      return 0;
    u->keyboard_accents = !u->keyboard_accents;
    break;
  case 0x81a9:
    if (*cursor > 0)
      --*cursor;
    break;
  case 0x81a8:
    if (*cursor < length)
      ++*cursor;
    break;
  case 0x81aa:
  case 0x81ab:
    break;
  case 8:
    cue = 0x401e;
    if (*cursor == 0)
      return 0;
    --*cursor;
    memmove(text + *cursor, text + *cursor + 1, length - *cursor);
    break;
  case 0x7f:
    cue = 0x401e;
    if (*cursor >= length)
      return 0;
    memmove(text + *cursor, text + *cursor + 1, length - *cursor);
    break;
  default:
    {
      unsigned char ch = (unsigned char)code;
      if (ch < 0x20 || ch == 0x7f)
        return 0;
      unsigned lower = ch >= 'A' && ch <= 'Z' ? ch + 32 : ch;
      if (virtual_key && u->keyboard_accents && u->keyboard_accent == 0 &&
          strchr("acdeinopsuy", (int)lower) != NULL) {
        u->keyboard_accent = ch;
        u->keyboard_column = 2;
        u->keyboard_row = 0;
        break;
      }
      if (length >= limit)
        return 0;
      memmove(text + *cursor + 1, text + *cursor, length - *cursor + 1);
      text[(*cursor)++] = (char)ch;
      if (u->keyboard_accent != 0) {
        u->keyboard_accent = 0;
        u->keyboard_column = 2;
        u->keyboard_row = 1;
      }
      if (ch == ' ')
        cue = 0x40bb;
    }
    break;
  }
  return cue;
}

static int hal_player_key(hal_ui_t *u, int code, int virtual_key) {
  unsigned cue = 0x40fe;
  if (u->player_modal != HAL_PLAYER_NAME || code <= 0)
    return 0;
  if (code == 0x10) {
    u->keyboard_open = 0;
    u->selected = 2;
    cue = 0x401e;
  } else if (code == 0x0d) {
    if (u->keyboard_open) {
      u->keyboard_open = 0;
      u->selected = 0;
    } else
      hal_player_confirm_name(u);
  } else
    cue = hal_text_key(u, u->player_name, &u->player_cursor,
                       virtual_key ? PS2_PLAYER_KEYBOARD_LIMIT : PS2_PLAYER_NAME_LIMIT, code,
                       virtual_key);
  if (cue != 0 && hal_audio_ready)
    (void)ps2_audio_play(cue, 64, 127, hal_options.sound_volume);
  return cue != 0;
}

/* 339C90 with 21F280: the buttons of the pad over the keyboard of the screen.
 * Square is X, L1 and R1 are L and R, and L2 is Y; Start is only here. */
static int hal_keyboard_button(uint32_t pressed) {
  return pressed & CONT_START ? 13 : pressed & CONT_Y ? 0x10 : pressed & CONT_X ? ' '
         : pressed & HAL_PAD_L ? 0x11 : pressed & HAL_PAD_R ? 0x12 : 0;
}

static int hal_net_key(hal_ui_t *u, int code, int virtual_key);

static int hal_keyboard_press(hal_ui_t *u, int code) {
  if (code == 0x11 && u->keyboard_accent != 0)
    return 0; /* 33D0F0 */
  return u->screen == DC_SCREEN_PLAYER_SELECT ? hal_player_key(u, code, 1)
                                              : hal_net_key(u, code, 1);
}

/* 33CC40: the key under the mark. */
static int hal_keyboard_type(hal_ui_t *u) {
  const int column = u->keyboard_column, row = u->keyboard_row;
  const int code = ps2_ui_keyboard_key(u->keyboard_page, u->keyboard_accent, column, row);
  if (code > 0) {
    u->keyboard_flash = hal_now_ms() + 5 * 1000 / 30;
    u->keyboard_flash_column = column;
    u->keyboard_flash_row = row;
  }
  return u->screen == DC_SCREEN_PLAYER_SELECT ? hal_player_key(u, code, 1)
                                              : hal_net_key(u, code, 1);
}

static int hal_keyboard_move(hal_ui_t *u, int dir) {
  int column = u->keyboard_column, row = u->keyboard_row;
  int code = ps2_ui_keyboard_key(u->keyboard_page, u->keyboard_accent, column, row);
  for (int step = 0; step < 15; ++step) {
    if (dir == MENU_LEFT || dir == MENU_RIGHT)
      column = (column + (dir == MENU_LEFT ? 14 : 1)) % 15;
    else
      row = (row + (dir == MENU_UP ? 4 : 1)) % 5;
    int next = ps2_ui_keyboard_key(u->keyboard_page, u->keyboard_accent, column, row);
    if (next > 0 && next != code) {
      u->keyboard_column = column;
      u->keyboard_row = row;
      return 1;
    }
  }
  return 0;
}

/* 1 when B only leaves the page of the accents or the signs. */
static int hal_keyboard_back(hal_ui_t *u) {
  if (u->keyboard_accent == 0 && u->keyboard_page != 2)
    return 0;
  u->keyboard_accent = 0;
  u->keyboard_page = u->keyboard_case;
  u->keyboard_column = 2;
  u->keyboard_row = 1;
  return 1;
}

static int hal_player_input(hal_ui_t *u, int dir, int accept, int back) {
  if (u->keyboard_open) {
    if (back) {
      if (hal_keyboard_back(u))
        return 1;
      return hal_player_key(u, 8, 1);
    }
    if (dir >= 0)
      return hal_keyboard_move(u, dir);
    return accept ? hal_keyboard_type(u) : 0;
  }
  if (u->player_modal != HAL_PLAYER_NONE) {
    if (back || (accept && u->selected == 1)) {
      if (u->player_modal == HAL_PLAYER_CONFIRM_NAME) {
        u->player_modal = HAL_PLAYER_NAME;
        u->selected = 2;
      } else if (u->player_rename || u->player_modal == HAL_PLAYER_CONFIRM_SAVE ||
                 u->player_modal == HAL_PLAYER_CONFIRM_RESET ||
                 u->player_modal == HAL_PLAYER_CONFIRM_OPTIONS)
        hal_player_close(u, 0);
      else {
        u->player_modal = HAL_PLAYER_NONE;
        u->selected = (int)hal_profiles.count;
      }
      return 1;
    }
    if (dir >= 0) {
      if (u->player_modal == HAL_PLAYER_ERROR)
        return 0;
      if (u->player_modal == HAL_PLAYER_NAME) {
        u->selected = u->selected == 2 ? 0 : dir == MENU_UP ? 2 : 1 - u->selected;
      } else
        u->selected = 1 - u->selected;
      return 1;
    }
    if (!accept)
      return 0;
    switch (u->player_modal) {
    case HAL_PLAYER_ERROR:
      u->player_modal = HAL_PLAYER_NONE;
      u->selected = (int)hal_profiles.count;
      return 1;
    case HAL_PLAYER_NAME:
      if (u->selected == 2)
        u->keyboard_open = 1;
      else
        hal_player_confirm_name(u);
      return 1;
    case HAL_PLAYER_CONFIRM_NAME: {
      ps2_player_profile_t profile;
      if (u->player_rename) {
        snprintf(hal_player.name, sizeof hal_player.name, "%s", u->player_name);
        hal_player_close(u, 0);
      } else if (ps2_player_profile_init(&profile, u->player_name) < 0 ||
                 hal_player_activate(u, &profile, -1) < 0)
        hal_player_error(u, 50118);
      return 1;
    }
    case HAL_PLAYER_CONFIRM_LOAD:
      if (hal_profiles_reload() < 0 || hal_profiles_state <= 0 ||
          u->player_target < 0 || (unsigned)u->player_target >= hal_profiles.count ||
          strcmp(hal_profiles.profiles[u->player_target].name, u->player_name) != 0 ||
          hal_player_activate(u, &hal_profiles.profiles[u->player_target],
                              u->player_target) < 0)
        hal_player_error(u, 50121);
      return 1;
    case HAL_PLAYER_CONFIRM_RESET: { /* 37EA10 */
      ps2_player_setup_t setup;
      ps2_player_setup_default(&setup);
      hal_game_settings_from(u, &setup, u->settings.game_mode);
      hal_player_close(u, 0);
      return 1;
    }
    case HAL_PLAYER_CONFIRM_OPTIONS:
    case HAL_PLAYER_CONFIRM_SAVE:
      if (hal_player_store() < 0)
        hal_player_error(u, hal_profiles_state == 0 ? 50112 : 50118);
      else
        hal_player_close(u, 0);
      return 1;
    case HAL_PLAYER_CONFIRM_DELETE: {
      ps2_player_profiles_t *save;
      int slot = hal_profiles_slot, target = u->player_target;
      if (hal_profiles_reload() < 0 || hal_profiles_state <= 0 ||
          target < 0 || (unsigned)target >= hal_profiles.count ||
          strcmp(hal_profiles.profiles[target].name, u->player_name) != 0) {
        hal_player_error(u, 50121);
        return 1;
      }
      save = malloc(sizeof(*save));
      if (save == NULL) {
        fprintf(stderr, "hal: cannot allocate player deletion\n");
        hal_player_error(u, 50118);
        return 1;
      }
      *save = hal_profiles;
      memmove(save->profiles + target, save->profiles + target + 1,
               (--save->count - (unsigned)target) * sizeof save->profiles[0]);
      slot = hal_profiles_slot;
      if (ps2_player_profiles_commit(save, &slot, &hal_profiles_io) < 0)
        hal_player_error(u, 50118);
      else {
        hal_profiles = *save;
        hal_profiles_slot = slot;
        if (hal_player_index == target)
          hal_player_index = -1;
        else if (hal_player_index > target)
          --hal_player_index;
        u->player_modal = HAL_PLAYER_NONE;
        u->selected = 0;
      }
      free(save);
      return 1;
    }
    default:
      return 0;
    }
  }
  int count = (int)hal_profiles.count;
  int last = count + (u->player_delete ? 0 : 1);
  if (back || (accept && u->selected == last)) {
    if (!u->player_from_menu)
      return 0;
    hal_player_close(u, 0);
    return 1;
  }
  if (dir >= 0) {
    int maximum = u->player_from_menu ? last : last - 1;
    u->selected = hal_clamp_step(u->selected,
        dir == MENU_UP || dir == MENU_LEFT ? -1 : 1, 0, maximum, 1);
    if (u->selected < count) {
      if (u->selected < u->player_first)
        u->player_first = u->selected;
      if (u->selected >= u->player_first + 13)
        u->player_first = u->selected - 12;
    }
    return 1;
  }
  if (!accept)
    return 0;
  if (u->selected < count) {
    u->player_target = u->selected;
    snprintf(u->player_name, sizeof u->player_name, "%s",
              hal_profiles.profiles[u->selected].name);
    u->player_modal = u->player_delete ? HAL_PLAYER_CONFIRM_DELETE
                                      : HAL_PLAYER_CONFIRM_LOAD;
    u->selected = 0;
  } else if (!u->player_delete)
    hal_player_edit(u, 0);
  return 1;
}

static int hal_keyboard_hit(hal_ui_t *u, int x, int y) {
  if (x < 6 || x >= 441 || y < 6 || y >= 151)
    return -1;
  int column = (x - 6) / 29, row = (y - 6) / 29;
  if (ps2_ui_keyboard_key(u->keyboard_page, u->keyboard_accent, column, row) <= 0)
    return -1;
  u->keyboard_column = column;
  u->keyboard_row = row;
  return u->selected;
}

static int hal_player_hit(hal_ui_t *u, int x, int y) {
  if (u->keyboard_open)
    return hal_keyboard_hit(u, x, y);
  if (u->player_modal != HAL_PLAYER_NONE) {
    if (u->player_modal == HAL_PLAYER_NAME &&
        x >= 257 && x < 425 && y >= 226 && y < 248)
      return 2;
    if (y >= 301 && y < 327) {
      if (x >= 186 && x < 300)
        return 0;
      if (u->player_modal != HAL_PLAYER_ERROR && x >= 340 && x < 454)
        return 1;
    }
    return -1;
  }
  if (x >= 72 && x < 572 && y >= 94 && y < 328) {
    int row = (y - 94) / 18 + u->player_first;
    return (unsigned)row < hal_profiles.count ? row : -1;
  }
  if (!u->player_delete && x >= 74 &&
      x < 76 + ps2_ui_text_width(2, ps2_ui_string(9231)) && y >= 340 && y < 362)
    return (int)hal_profiles.count;
  return u->player_from_menu && x >= 56 && x < 184 && y >= 384 && y < 410
      ? (int)hal_profiles.count + (u->player_delete ? 0 : 1) : -1;
}

/* 33BB00: red and green alike over the cells of a key, 0x80 covers it all. */
static void hal_keyboard_shade(hal_ui_t *u, int column, int row, unsigned alpha, unsigned light) {
  const int code = ps2_ui_keyboard_key(u->keyboard_page, u->keyboard_accent, column, row);
  int first = column, last = column;
  if (code <= 0)
    return;
  while (first > 0 &&
         ps2_ui_keyboard_key(u->keyboard_page, u->keyboard_accent, first - 1, row) == code)
    --first;
  while (last < 14 &&
         ps2_ui_keyboard_key(u->keyboard_page, u->keyboard_accent, last + 1, row) == code)
    ++last;
  for (int y = 6 + row * 29; y < 35 + row * 29; ++y)
    for (int x = 6 + first * 29; x < 35 + last * 29; ++x) {
      const uint16_t p = u->fb16[y * TEX_W + x];
      const unsigned r = ((p >> 11) * (128 - alpha) + (light >> 3) * alpha) >> 7;
      const unsigned g = ((p >> 5 & 63) * (128 - alpha) + (light >> 2) * alpha) >> 7;
      const unsigned b = ((p & 31) * (128 - alpha)) >> 7;
      u->fb16[y * TEX_W + x] = (uint16_t)(r << 11 | g << 5 | b);
    }
}

static int hal_compose_keyboard(hal_ui_t *u) {
  int resource = ps2_ui_keyboard_resource(u->keyboard_page, u->keyboard_accent);
  const ps2_resource_t *palette = &u->resources[109];
  if (resource < 0 || palette->size != 4096 ||
      u->resources[resource].size != 65536)
    return -1;
  if (u->keyboard_art == NULL) {
    u->keyboard_art = malloc(65536 + 4096);
    if (u->keyboard_art == NULL ||
        disc_read_exact(u->file, palette->start_sector * 2048u,
                          u->keyboard_art + 65536, 4096) != 0)
      return -1;
    u->keyboard_resource = -1;
  }
  if (u->keyboard_resource != resource) {
    if (disc_read_exact(u->file, u->resources[resource].start_sector * 2048u,
                         u->keyboard_art, 65536) != 0)
      return -1;
    u->keyboard_resource = resource;
  }
  /* 21DD10, resource 109 at CLUT slot 0x1E0: two rows of eight
   * RGBA colours, separated by 0x80 bytes (not the font's slot 31). */
  for (int y = 0; y < 157; ++y)
    for (int x = 0; x < 447; ++x) {
      unsigned index = (u->keyboard_art[y * 256 + x / 2] >> ((x & 1) * 4)) & 15;
      unsigned color = index < 8 ? index : index + 24;
      u->fb16[y * TEX_W + x] = rgb565(u->keyboard_art + 65536 + color * 4);
    }
  if (!u->keyboard_accents) /* 33BAA0: the accents and the capitals are off */
    hal_keyboard_shade(u, 12, 1, 0x30, 0);
  if (u->keyboard_case == 0 && u->keyboard_page != 2)
    hal_keyboard_shade(u, 12, 2, 0x30, 0);
  hal_keyboard_shade(u, u->keyboard_column, u->keyboard_row, 0x40, 0x60);
  if (u->keyboard_flash != 0) /* 33AE40: the key just pressed */
    hal_keyboard_shade(u, u->keyboard_flash_column, u->keyboard_flash_row, 0x40, 0xA0);
  return 0;
}

static int hal_compose_player(hal_ui_t *u) {
  hal_sin_t s;
  ps2_surface_t surf = {u->fb16, TEX_W, SCREEN_W, SCREEN_H};
  ps2_item_t button = {0};
  char message[256];
  if (hal_parse_sin(u, 55110, &s) < 0 || hal_use_palette(u, s.pal_id) < 0 ||
      hal_ensure_background(u, 55110, &s) < 0)
    return -1;
  for (int y = 0; y < SCREEN_H; ++y)
    memcpy(u->fb16 + y * TEX_W, u->bg + y * SCREEN_W, SCREEN_W * 2);
  if (hal_draw_sprite(u, 56258, 1, 57, 79) < 0)
    return -1;
  const char *heading =
      ps2_ui_string(u->player_delete ? 9216 : u->player_from_menu ? 9276 : 9838);
  ps2_ui_draw_native_text_box(&surf, hal_fit(2, 196, heading), 221, 26, 196, 22,
                               heading, PS2_ALIGN_CENTER, 0xffffff);
  char card_text[128];
  if (hal_profiles_state > 0 && hal_profile_free_kb >= 0) {
    snprintf(card_text, sizeof card_text, ps2_ui_string(50146), hal_profile_free_kb);
  } else
    snprintf(card_text, sizeof card_text, "%s",
        ps2_ui_string(hal_profiles_state > 0 ? 50147
                      : hal_profiles_state == 0 ? 50112 : 50121));
  hal_one_line(card_text);
  if (strlen(hal_profile_directory) >= 7) /* "/vmu/a1" */
    snprintf(message, sizeof message, "VMU %c%c: %s", hal_profile_directory[5] - 'a' + 'A',
             hal_profile_directory[6], card_text);
  else
    snprintf(message, sizeof message, "VMU: %s", card_text);
  ps2_ui_draw_native_wrapped_text_box(&surf, hal_fit_box(2, 500, 22, message), 72, 56,
                                       500, 22, message, PS2_ALIGN_LEFT, 0xffffff);
  for (int row = 0; row < 13 && (unsigned)(row + u->player_first) < hal_profiles.count; ++row) {
    int index = row + u->player_first;
    ps2_ui_draw_native_text_box(&surf, 2, 72, 94 + row * 18, 500, 18,
        hal_profiles.profiles[index].name, PS2_ALIGN_LEFT,
        u->player_modal == HAL_PLAYER_NONE && u->selected == index ? 0x15cad7 : 0xffffff);
  }
  if (!u->player_delete)
    ps2_ui_draw_native_text_box(&surf, 2, 74, 340, 400, 22, ps2_ui_string(9231),
        PS2_ALIGN_LEFT, u->player_modal == HAL_PLAYER_NONE &&
        u->selected == (int)hal_profiles.count ? 0x01cfca : 0xb0d0d9);
  ps2_ui_draw_native_wrapped_text_box(&surf, 2, 200, 384, 360, 50,
      ps2_ui_string(u->player_delete ? 50135 : 50105), PS2_ALIGN_LEFT, 0xb0d0d9);
  if (u->player_from_menu) {
    button.x = 56; button.y = 384; button.w = 128; button.h = 26;
    button.label_id = 4002;
    hal_draw_button(u, &s, &button, u->player_modal == HAL_PLAYER_NONE &&
        u->selected == (int)hal_profiles.count + (u->player_delete ? 0 : 1));
  }
  if (u->player_modal == HAL_PLAYER_NONE)
    return 0;
  if (hal_parse_sin(u, 55105, &s) < 0 || hal_use_palette(u, s.pal_id) < 0 ||
      hal_draw_sprite(u, s.bg_slp, 0, 157, 129) < 0)
    return -1;
  unsigned title = u->player_modal == HAL_PLAYER_CONFIRM_DELETE ? 9216
      : u->player_modal == HAL_PLAYER_CONFIRM_LOAD ? 9276
      : u->player_modal == HAL_PLAYER_ERROR ? 50110
      : u->player_modal == HAL_PLAYER_CONFIRM_RESET ? 9824
      : u->player_modal == HAL_PLAYER_CONFIRM_OPTIONS ? 9274
      : u->player_modal == HAL_PLAYER_CONFIRM_SAVE ? 9411 : 9231;
  snprintf(message, sizeof message, "%s", ps2_ui_string(title));
  hal_one_line(message);
  ps2_ui_draw_native_wrapped_text_box(&surf, hal_fit_box(2, 300, 36, message),
      168, 144, 300, 36, message, PS2_ALIGN_CENTER, 0xffffff);
  if (u->player_modal == HAL_PLAYER_NAME) {
    ps2_ui_draw_native_text_box(&surf, 2, 172, 226, 82, 18, ps2_ui_string(50004),
                                 PS2_ALIGN_LEFT, 0xffffff);
    hal_bevel(u, &s, 257, 226, 168, 22);
    const int name_font = hal_fit(2, 164, u->player_name);
    ps2_ui_draw_native_text_box(&surf, name_font, 259, 228, 164, 18, u->player_name,
                                 PS2_ALIGN_LEFT, 0xffffff);
    char prefix[PS2_PLAYER_NAME_CAPACITY];
    memcpy(prefix, u->player_name, u->player_cursor);
    prefix[u->player_cursor] = '\0';
    int x = 259 + ps2_ui_text_width(name_font, prefix);
    if (u->selected == 2 || u->keyboard_open)
      for (int y = 229; y < 244; ++y)
        u->fb16[y * TEX_W + (x < 424 ? x : 424)] = 0xffff;
  } else {
    if (u->player_modal == HAL_PLAYER_CONFIRM_NAME)
      snprintf(message, sizeof message, ps2_ui_string(50005), u->player_name);
    else if (u->player_modal == HAL_PLAYER_CONFIRM_RESET)
      snprintf(message, sizeof message, "%s", ps2_ui_string(3112));
    else if (u->player_modal == HAL_PLAYER_CONFIRM_OPTIONS)
      snprintf(message, sizeof message, "%s", ps2_ui_string(50011));
    else if (u->player_modal == HAL_PLAYER_ERROR)
      snprintf(message, sizeof message, "VMU\n%s", ps2_ui_string(u->player_error));
    else if (u->player_modal == HAL_PLAYER_CONFIRM_LOAD)
      snprintf(message, sizeof message, ps2_ui_string(50102), u->player_name);
    else if (u->player_modal == HAL_PLAYER_CONFIRM_DELETE)
      snprintf(message, sizeof message, ps2_ui_string(50104), u->player_name,
                (int)((ps2_player_profiles_save_size(&hal_profiles) + 128 + 1023) / 1024));
    else
      snprintf(message, sizeof message, ps2_ui_string(50103), hal_player.name,
                hal_player_index < 0 ? "VMU" : hal_player_saved_name);
    ps2_ui_draw_native_wrapped_text_box(&surf, hal_fit_box(2, 300, 108, message),
        168, 180, 300, 108,
        message, PS2_ALIGN_CENTER, 0xffffff);
  }
  button.x = 186; button.y = 301; button.w = 114; button.h = 26;
  button.label_id = u->player_modal == HAL_PLAYER_CONFIRM_OPTIONS ? 4003 : 4001;
  hal_draw_button(u, &s, &button, u->selected == 0 && !u->keyboard_open);
  if (u->player_modal != HAL_PLAYER_ERROR) {
    button.x = 340; ++button.label_id;
    hal_draw_button(u, &s, &button, u->selected == 1 && !u->keyboard_open);
  }
  return u->keyboard_open ? hal_compose_keyboard(u) : 0;
}

static int hal_compose_level(hal_ui_t *u) { /* 1A6B20 */
  hal_sin_t s;
  ps2_surface_t surf = {u->fb16, TEX_W, SCREEN_W, SCREEN_H};
  ps2_item_t button = {0};
  if (hal_parse_sin(u, 55105, &s) < 0 || hal_use_palette(u, s.pal_id) < 0 ||
      hal_draw_sprite(u, s.bg_slp, 0, 0x9D, 0x81) < 0)
    return -1;
  const char *title = ps2_ui_string(u->level_open > 1 ? (unsigned)u->level_open : 0x2BCF);
  if (u->level_open > 1)
    ps2_ui_draw_native_wrapped_text_box(&surf, hal_fit_box(2, 0x10E, 108, title), 0x9D + 0x1C, 180,
                                        0x10E, 108, title, PS2_ALIGN_CENTER, 0xffffff);
  else
    ps2_ui_draw_native_text_box(&surf, hal_fit(2, 0x10E, title), 0x9D + 0x1C, 0x81 + 10,
                                0x10E, 0x12, title, PS2_ALIGN_CENTER, 0xffffff);
  const int step = ps2_ui_font_height(2) + 5, x = 0x9D + 0x57, y = 0x81 + 0x27;
  if (u->level_open == 1)
    hal_bevel(u, &s, x, y, 0x98, 0x78);
  for (int row = 0; row < 5 && u->level_open == 1; ++row) {
    const int chosen = row == u->level_row;
    if (chosen)
      hal_bevel(u, &s, x + 2, y + row * step, 0x98 - 4, step + 1);
    ps2_ui_draw_native_text_box(&surf, 2, x + 7, y + 3 + row * step, 0x98 - 14, step - 3,
                                ps2_ui_string(0x2A1Eu + (unsigned)row), PS2_ALIGN_LEFT,
                                chosen && u->level_focus == 2 ? 0x01cfca : 0xb0d0d9);
  }
  button.x = 0x9D + 0x1D; button.y = 0x81 + 0xAC; button.w = 0x72; button.h = 26;
  button.label_id = 0xFA1;
  hal_draw_button(u, &s, &button, u->level_focus == 0);
  button.x = 0x9D + 0xB7; button.label_id = 0xFA2;
  hal_draw_button(u, &s, &button, u->level_focus == 1);
  return 0;
}

/* Its two buttons, on the panel of the player's questions. */
static int hal_video_hit(int x, int y) {
  if (y < 301 || y >= 327)
    return -1;
  return x >= 186 && x < 300 ? 0 : x >= 340 && x < 454 ? 1 : -1;
}

static int hal_compose_video(hal_ui_t *u) {
  ps2_surface_t surf = {u->fb16, TEX_W, SCREEN_W, SCREEN_H};
  ps2_item_t button = {.kind = PS2_ITEM_BUTTON, .y = 301, .w = 114, .h = 26};
  const int language = ps2_ui_language();
  hal_sin_t s;
  char message[128];
  u->video_left = dc_video_ask_left(&u->video_ask, (uint32_t)hal_now_ms());
  if (hal_parse_sin(u, 55105, &s) < 0 || hal_use_palette(u, s.pal_id) < 0 ||
      hal_draw_sprite(u, s.bg_slp, 0, 157, 129) < 0)
    return -1;
  ps2_ui_draw_native_wrapped_text_box(
      &surf, 2, 168, 144, 300, 36,
      dc_video_text(DC_VIDEO_TEXT_MODES + hal_options.video, language), PS2_ALIGN_CENTER,
      0xffffff);
  snprintf(message, sizeof message, dc_video_text(DC_VIDEO_TEXT_ASK, language),
           dc_video_size(hal_options.video, dc_video_vga()), u->video_left);
  ps2_ui_draw_native_wrapped_text_box(&surf, hal_fit_box(2, 300, 108, message), 168, 190, 300,
                                      108, message, PS2_ALIGN_CENTER, 0xffffff);
  for (int i = 0; i < 2; ++i) {
    button.x = i == 0 ? 186 : 340;
    button.label_id = 4003u + (unsigned)i;
    hal_draw_button(u, &s, &button, u->video_ask.selected == i);
  }
  return 0;
}

/* The arrows of 53009, whose pixels are in resource 194, 1024 wide. */
static void hal_place_load(hal_ui_t *u) {
  static const int images[4] = {8, 10, 19, 17};
  const hal_blob_t *b = hal_blob(u, 1, 53009);
  const ps2_resource_t *atlas = &u->resources[194];
  uint8_t *rows = malloc(32u * 1024u);
  u->place.loaded = 1;
  for (int i = 0; i < 4 && b != NULL && rows != NULL; ++i) {
    const uint8_t *r = b->data + 8 + 16 * images[i];
    size_t at, size;
    unsigned w, h;
    if (b->size < 8u + 16u * (unsigned)(images[i] + 1))
      break;
    w = read_le16(r + 8);
    h = read_le16(r + 10);
    at = read_le16(r + 2) * (size_t)1024 + read_le16(r);
    size = (h - 1u) * (size_t)1024 + w;
    if (w == 0 || h == 0 || w > 32 || h > 32 || at + size > atlas->size ||
        disc_read_exact(u->file, atlas->start_sector * 2048u + at, rows, size) != 0) {
      fprintf(stderr, "hal: no arrows for Adjust Screen\n");
      break;
    }
    u->place.arrow[i].w = (int)w;
    u->place.arrow[i].h = (int)h;
    for (unsigned y = 0; y < h; ++y)
      memcpy(u->place.arrow[i].px + y * w, rows + y * 1024u, w);
  }
  free(rows);
}

static void hal_place_focus(hal_ui_t *u, const ps2_item_t *b) {
  for (int k = 3; k < b->w - 3; ++k) {
    u->fb16[(b->y + 3) * TEX_W + b->x + k] = u->fb16[(b->y + b->h - 4) * TEX_W + b->x + k] =
        u->fb16[(b->y + k) * TEX_W + b->x + 3] = u->fb16[(b->y + k) * TEX_W + b->x + b->w - 4] =
            u->lut[0x81];
  }
}

/* 1D9EEC0, with the guide lines of 1D9FA80. */
static void hal_compose_place(hal_ui_t *u, const hal_sin_t *s) {
  static const int lines[6] = {0x13F, 0xF, 0x26F, 0xDF, 0xF, 0x1AF};
  static const unsigned labels[HAL_PLACE_ITEMS] = {9742, 0, 0, 0, 0, 4001, 4002};
  ps2_surface_t surf = {u->fb16, TEX_W, SCREEN_W, SCREEN_H};
  if (!u->place.loaded)
    hal_place_load(u);
  for (int i = 0; i < 6; ++i)
    for (int k = 0; k < 2 * (i < 3 ? SCREEN_H : SCREEN_W); ++k) {
      const int along = k / 2, across = lines[i] + k % 2;
      u->fb16[(i < 3 ? along : across) * TEX_W + (i < 3 ? across : along)] =
          i % 3 == 0 ? 0xFFFF : 0xF800; /* 0xFF and 0x24 of the game's palette */
    }
  ps2_ui_draw_text_box(&surf, 2, 0, 0x40, 640, 0x32, ps2_ui_string(56000), PS2_ALIGN_CENTER, 0, 0,
                       rgb565(s->text1), rgb565(s->text2));
  for (int i = 0; i < HAL_PLACE_ITEMS; ++i) {
    ps2_item_t button = {.kind = PS2_ITEM_BUTTON, .label_id = labels[i]};
    hal_place_rect(i, &button.x, &button.y, &button.w, &button.h);
    if (labels[i] == 0)
      button.label_text = "";
    hal_draw_button(u, s, &button, i == u->place.selected);
  }
  if (hal_use_palette(u, 50500) < 0) /* theirs, that of the game */
    return;
  for (int i = 1; i <= 4; ++i) {
    ps2_item_t button = {.kind = PS2_ITEM_BUTTON};
    hal_frame_t f;
    hal_place_rect(i, &button.x, &button.y, &button.w, &button.h);
    f = (hal_frame_t){.w = u->place.arrow[i - 1].w, .h = u->place.arrow[i - 1].h,
                      .stride = u->place.arrow[i - 1].w, .px = u->place.arrow[i - 1].px};
    hal_draw_frame(u->fb16, TEX_W, &f, u->lut, button.x + (32 - f.w) / 2,
                   button.y + (32 - f.h) / 2, 1);
    if (i == u->place.selected)
      hal_place_focus(u, &button);
  }
  hal_use_palette(u, s->pal_id);
}

static int hal_language_art(hal_ui_t *u) {
  const ps2_resource_t *image = &u->resources[102];
  const ps2_resource_t *palette = &u->resources[106];
  if (u->language_art != NULL)
    return 0;
  if (image->size != 0x40000 || palette->size != 0x400) {
    fprintf(stderr, "hal: invalid bootstrap language artwork descriptors\n");
    return -1;
  }
  u->language_art = malloc(0x40400);
  if (u->language_art == NULL)
    return -1;
  if (disc_read_exact(u->file, image->start_sector * 2048u,
                      u->language_art, 0x40000) != 0 ||
      disc_read_exact(u->file, palette->start_sector * 2048u,
                      u->language_art + 0x40000, 0x400) != 0) {
    fprintf(stderr, "hal: cannot read bootstrap language artwork\n");
    free(u->language_art);
    u->language_art = NULL;
    return -1;
  }
  return 0;
}

static const uint8_t *hal_bootstrap_color(const uint8_t *palette, unsigned index) {
  index = (index & 0xE7u) | ((index & 8u) << 1) | ((index & 16u) >> 1);
  return palette + index * 4u;
}

/* Bootstrap 143D00/144370: 640x512 PSMT8, UV (0,16)..(640,464). */
static int hal_bootstrap_background(hal_ui_t *u, uint8_t **art,
                                    unsigned image_id, unsigned palette_id) {
  if (*art == NULL) {
    const ps2_resource_t *image = &u->resources[image_id];
    const ps2_resource_t *palette = &u->resources[palette_id];
    if (image->size != 0x50000 || palette->size != 0x400) {
      fprintf(stderr, "hal: invalid bootstrap artwork %u/%u\n",
              image_id, palette_id);
      return -1;
    }
    *art = malloc(0x50400);
    if (*art == NULL)
      return -1;
    if (disc_read_exact(u->file, image->start_sector * 2048u,
                        *art, 0x50000) != 0 ||
        disc_read_exact(u->file, palette->start_sector * 2048u,
                        *art + 0x50000, 0x400) != 0) {
      fprintf(stderr, "hal: cannot read bootstrap artwork %u/%u\n",
              image_id, palette_id);
      free(*art);
      *art = NULL;
      return -1;
    }
  }
  memset(u->fb16, 0, (size_t)TEX_W * SCREEN_H * sizeof *u->fb16);
  for (int y = 0; y < SCREEN_H; ++y)
    for (int x = 0; x < SCREEN_W; ++x) {
      unsigned index = (*art)[(y + 16) * SCREEN_W + x];
      const uint8_t *color = hal_bootstrap_color(*art + 0x50000, index);
      if (color[3] != 0)
        u->fb16[y * TEX_W + x] = rgb565(color);
    }
  return 0;
}

static void hal_dim_bootstrap(hal_ui_t *u, unsigned alpha) {
  unsigned light = 128 - alpha;
  if (alpha == 0)
    return;
  for (int y = 0; y < SCREEN_H; ++y)
    for (int x = 0; x < SCREEN_W; ++x) {
      uint16_t p = u->fb16[y * TEX_W + x];
      unsigned r = (p >> 11) * light / 128;
      unsigned g = ((p >> 5) & 63) * light / 128;
      unsigned b = (p & 31) * light / 128;
      u->fb16[y * TEX_W + x] = (uint16_t)(r << 11 | g << 5 | b);
    }
}

static int hal_compose_title(hal_ui_t *u) {
  ps2_item_t item;
  ps2_surface_t surface = {u->fb16, TEX_W, SCREEN_W, SCREEN_H};
  if (ps2_menu_item(DC_SCREEN_TITLE, 0, &item) < 0 ||
      hal_bootstrap_background(u, &u->title_art, 187, 190) < 0)
    return -1;
  /* 1439A0 modulates the bootstrap white font with RGBA (0,128,128,128). */
  if (ps2_ui_draw_native_text_box(&surface, 2, item.label[0], item.label[1],
                                 item.label[2], item.label[3], item.label_text,
                                 PS2_ALIGN_LEFT, 0x00F2F200u) != 1)
    return -1;
  hal_dim_bootstrap(u, u->title_alpha);
  return 0;
}

/* 1439A0: the global bootstrap fade steps four units toward 0 or 128. */
static int hal_title_step(hal_ui_t *u) {
  if (u->title_phase == 0) {
    u->title_alpha -= 4;
    if (u->title_alpha == 0)
      u->title_phase = 1;
  } else if (u->title_phase == 2) {
    u->title_alpha += 4;
    if (u->title_alpha >= 128) {
      u->title_alpha = 128;
      return 1;
    }
  }
  return 0;
}

/* 144030: fade step 4/128, hold until the counter exceeds 0xB4. */
static int hal_logo_step(hal_ui_t *u) {
  if (u->logo_phase == 0) {
    u->logo_alpha -= 4;
    if (u->logo_alpha == 0)
      u->logo_phase = 1;
  } else if (u->logo_phase == 1) {
    if (++u->logo_hold > 180)
      u->logo_phase = 2;
  } else if (u->logo_phase == 2) {
    u->logo_alpha += 4;
    if (u->logo_alpha >= 128) {
      u->logo_alpha = 128;
      u->logo_phase = 3;
      u->request = DC_REQUEST_INTRO_FINISHED;
      return 1;
    }
  }
  return u->logo_phase == 3;
}

static int hal_compose_logo(hal_ui_t *u) {
  if (hal_bootstrap_background(u, &u->logo_art, 197, 193) < 0)
    return -1;
  hal_dim_bootstrap(u, u->logo_alpha);
  return 0;
}

static void hal_language_patch(hal_ui_t *u, int x, int y, int w, int h,
                                int sx, int sy, int sw, int sh) {
  for (int dy = 0; dy < h; ++dy) {
    if (y + dy < 0 || y + dy >= SCREEN_H)
      continue;
    for (int dx = 0; dx < w; ++dx) {
      if (x + dx < 0 || x + dx >= SCREEN_W)
        continue;
      unsigned index = u->language_art[(sy + dy * sh / h) * 512 +
                                        sx + dx * sw / w];
      const uint8_t *color = hal_bootstrap_color(u->language_art + 0x40000, index);
      if (color[3] != 0)
        u->fb16[(y + dy) * TEX_W + x + dx] = rgb565(color);
    }
  }
}

static int hal_bootstrap_panel(hal_ui_t *u, int x, int y, int w, int h) {
  if (hal_language_art(u) < 0)
    return -1;
  for (int dy = 0; dy < h; dy += 88)
    for (int dx = 0; dx < w; dx += 88) {
      int pw = w - dx < 88 ? w - dx : 88;
      int ph = h - dy < 88 ? h - dy : 88;
      hal_language_patch(u, x + dx, y + dy, pw, ph, 0, 0, pw, ph);
    }
  hal_language_patch(u, x, y, w, 8, 216, 0, 8, 8);
  hal_language_patch(u, x, y + h - 8, w, 8, 216, 32, 8, 8);
  hal_language_patch(u, x, y, 8, h, 200, 16, 8, 8);
  hal_language_patch(u, x + w - 8, y, 8, h, 232, 16, 8, 8);
  hal_language_patch(u, x, y, 16, 16, 200, 0, 16, 16);
  hal_language_patch(u, x + w - 16, y, 16, 16, 224, 0, 16, 16);
  hal_language_patch(u, x, y + h - 16, 16, 16, 200, 24, 16, 16);
  hal_language_patch(u, x + w - 16, y + h - 16, 16, 16, 224, 24, 16, 16);
  return 0;
}

/* Bootstrap 148D60 layout and 143200's stone fill/nine-slice frame. */
static int hal_compose_language(hal_ui_t *u) {
  const char *title = ps2_ui_language_label(ps2_ui_language(), 0);
  ps2_surface_t surface = {u->fb16, TEX_W, SCREEN_W, SCREEN_H};
  ps2_item_t item;
  int height = ps2_ui_font_height(2), width;
  if (title == NULL || height <= 0 || hal_language_art(u) < 0)
    return -1;
  width = ps2_ui_text_width(2, title);
  for (int i = 0; i < PS2_LANGUAGE_COUNT; ++i) {
    if (ps2_menu_item(DC_SCREEN_LANGUAGE, i, &item) < 0)
      return -1;
    if (item.w > width)
      width = item.w;
  }
  int w = width + 32, h = 13 * height + 32, x = 320 - w / 2, y = 44;
  memset(u->fb16, 0, (size_t)TEX_W * SCREEN_H * sizeof *u->fb16);
  if (hal_bootstrap_panel(u, x, y, w, h) < 0)
    return -1;
  ps2_ui_draw_text(&surface, 2, 320 - ps2_ui_text_width(2, title) / 2, 60,
                    title, 0xFFFF, 0);
  for (int i = 0; i < PS2_LANGUAGE_COUNT; ++i) {
    if (ps2_menu_item(DC_SCREEN_LANGUAGE, i, &item) < 0)
      return -1;
    ps2_ui_draw_text(&surface, 2, item.x, item.y, item.label_text,
                      i == u->selected ? 0xFFE0 : 0xFFFF, 0);
  }
  return 0;
}

static int hal_compose_aspect(hal_ui_t *u) {
  static const char *const titles[PS2_LANGUAGE_COUNT] = {
      "Select display aspect", "Choisir le format d'image",
      "Bildformat ausw\344hlen", "Scegli formato schermo",
      "Elegir formato de pantalla"};
  static const char *const labels[PS2_LANGUAGE_COUNT][2] = {
      {"4:3 (Original)", "16:9 (Widescreen)"},
      {"4:3 (Original)", "16:9 (Panoramique)"},
      {"4:3 (Original)", "16:9 (Breitbild)"},
      {"4:3 (Originale)", "16:9 (Panoramico)"},
      {"4:3 (Original)", "16:9 (Panor\341mico)"}};
  static const char *const instructions[PS2_LANGUAGE_COUNT] = {
      "UP/DOWN - A", "HAUT/BAS - A", "HOCH/RUNTER - A", "SU/GI\331 - A",
      "ARRIBA/ABAJO - A"};
  int language = ps2_ui_language();
  const char *title, *instruction;
  ps2_surface_t surface = {u->fb16, TEX_W, SCREEN_W, SCREEN_H};
  int x = 144, y = 142, w = 352, h = 160;
  if (language < 0 || language >= PS2_LANGUAGE_COUNT)
    language = 0;
  title = titles[language];
  instruction = instructions[language];
  if (ps2_ui_font_height(2) <= 0 || hal_language_art(u) < 0)
    return -1;
  memset(u->fb16, 0, (size_t)TEX_W * SCREEN_H * sizeof *u->fb16);
  if (hal_bootstrap_panel(u, x, y, w, h) < 0)
    return -1;
  ps2_ui_draw_text(&surface, 2, 320 - ps2_ui_text_width(2, title) / 2, 160,
                   title, 0xFFFF, 0);
  for (int i = 0; i < 2; ++i)
    ps2_ui_draw_text(&surface, 2,
                     320 - ps2_ui_text_width(2, labels[language][i]) / 2,
                     204 + i * 34, labels[language][i],
                     i == u->selected ? 0xFFE0 : 0xFFFF, 0);
  ps2_ui_draw_text(&surface, 2,
                   320 - ps2_ui_text_width(2, instruction) / 2, 274,
                   instruction, 0xFFFF, 0);
  return 0;
}

/* BOOT 142020, after the choice of the aspect: the card, before the intros. */
static const dc_boot_card_io_t *hal_card_io;

static int hal_card_width(const char *text) { return ps2_ui_text_width(2, text); }

static int hal_compose_card(hal_ui_t *u) {
  ps2_surface_t surface = {u->fb16, TEX_W, SCREEN_W, SCREEN_H};
  dc_boot_card_layout_t l;
  char line[160];
  memset(u->fb16, 0, (size_t)TEX_W * SCREEN_H * sizeof *u->fb16);
  if (u->card->step != DC_BOOT_CARD_ASK && u->card->step != DC_BOOT_CARD_INSERT)
    return 0;
  if (ps2_ui_font_height(2) <= 0 || hal_language_art(u) < 0)
    return -1;
  dc_boot_card_layout(u->card, ps2_ui_font_height(2), hal_card_width, &l);
  if (hal_bootstrap_panel(u, l.box.x, l.box.y, l.box.w, l.box.h) < 0)
    return -1;
  for (int i = 0; dc_boot_card_line(u->card, i, line, sizeof line); ++i)
    ps2_ui_draw_text(&surface, 2, 320 - ps2_ui_text_width(2, line) / 2,
                     60 + i * l.line_height, line, 0xFFFF, 0);
  if (u->card->step == DC_BOOT_CARD_INSERT) {
    ps2_ui_draw_text(&surface, 2, l.ok.x, l.ok.y, ps2_ui_string(4001), 0xFFE0, 0);
    return 0;
  }
  ps2_ui_draw_text(&surface, 2, l.yes.x, l.yes.y, ps2_ui_string(4003),
                   u->selected == 0 ? 0xFFE0 : 0xFFFF, 0);
  ps2_ui_draw_text(&surface, 2, l.no.x, l.no.y, ps2_ui_string(4004),
                   u->selected == 1 ? 0xFFE0 : 0xFFFF, 0);
  return 0;
}

/* What a card needs for the players: both copies with one of them. */
static int hal_card_system_blocks(void) {
  return 2 * ((DC_SAVES_PACKAGE + 16 + PS2_PLAYER_PROFILE_RECORD_SIZE + 4 +
               DC_BOOT_CARD_BLOCK - 1) / DC_BOOT_CARD_BLOCK);
}

static void hal_card_close(hal_ui_t *u) {
  free(u->card);
  u->card = NULL;
}

/* 1 when the screen changed. */
static int hal_card_update(hal_ui_t *u) {
  if (u->card == NULL || !dc_boot_card_update(u->card))
    return 0;
  u->selected = u->card->selected;
  if (u->card->step == DC_BOOT_CARD_DONE) {
    hal_card_close(u);
    hal_notice_open(u);
    return !hal_quit_requested;
  }
  return 1;
}

static int hal_card_input(hal_ui_t *u, int dir, int accept, int back) {
  unsigned sound;
  int changed;
  u->card->selected = u->selected & 1;
  changed = dc_boot_card_input(u->card, dir == MENU_LEFT || dir == MENU_RIGHT, accept, back,
                               &sound);
  u->selected = u->card->selected;
  if (sound != 0 && hal_audio_ready)
    (void)ps2_audio_play(sound, 64, 127, hal_options.sound_volume);
  return changed;
}

static int hal_card_hit(const hal_ui_t *u, int x, int y) {
  dc_boot_card_layout_t l;
  dc_boot_card_layout(u->card, ps2_ui_font_height(2), hal_card_width, &l);
  return dc_boot_card_hit(u->card, &l, x, y);
}

static int hal_aspect_hit(int x, int y) {
  if (x < 168 || x >= 472)
    return -1;
  if (y >= 198 && y < 230)
    return 0;
  if (y >= 232 && y < 264)
    return 1;
  return -1;
}

static int hal_cursor_logical_y(int output_y) {
  dc_display_viewport_t viewport = dc_display_viewport();
  return (output_y - viewport.y) * SCREEN_H / viewport.height;
}

static int hal_cursor_logical_x(int output_x) {
  dc_display_viewport_t viewport = dc_display_viewport();
  return (output_x - viewport.x) * SCREEN_W / viewport.width;
}

#ifdef _arch_dreamcast
/* The keys of the History screen move the pointer (2257C0). */
static void hal_history_pointer(hal_ui_t *u) {
  dc_display_viewport_t viewport = dc_display_viewport();
  u->cur_x = viewport.x + (u->history->pointer_x * viewport.width + SCREEN_W - 1) / SCREEN_W;
  u->cur_y = viewport.y + (u->history->pointer_y * viewport.height + SCREEN_H - 1) / SCREEN_H;
}

/* The page keys of the original (0x21 and 0x22) are the triggers. */
static int hal_history_update(hal_ui_t *u, uint32_t now, uint32_t held, int mouse) {
  dc_history_t *h = u->history;
  const dc_history_key_t before = h->key;
  const int x = hal_cursor_logical_x(u->cur_x), y = hal_cursor_logical_y(u->cur_y);
  maple_device_t *pad = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
  const cont_state_t *state = pad == NULL ? NULL : maple_dev_status(pad);
  const dc_history_key_t key =
      held & CONT_DPAD_UP ? DC_HISTORY_UP : held & CONT_DPAD_DOWN ? DC_HISTORY_DOWN
      : held & CONT_DPAD_LEFT ? DC_HISTORY_LEFT : held & CONT_DPAD_RIGHT ? DC_HISTORY_RIGHT
      : state != NULL && state->ltrig > 64 ? DC_HISTORY_PAGE_UP
      : state != NULL && state->rtrig > 64 ? DC_HISTORY_PAGE_DOWN : DC_HISTORY_NO_KEY;
  const int changed = dc_history_update(h, now, x, y, key,
                                        mouse || (held & (CONT_A | CONT_START)) != 0);
  if (key != before && key != DC_HISTORY_NO_KEY && hal_audio_ready)
    (void)ps2_audio_play(0x40ff, 64, 127, hal_options.sound_volume);
  if (h->pointer_x != x || h->pointer_y != y)
    hal_history_pointer(u);
  return changed;
}
#endif

#ifdef _arch_dreamcast
/* A and the left button try the page, except over Back; START and L are the keys
 * of the first two. */
static int hal_demo_poll(hal_ui_t *u, uint32_t now, uint32_t pressed, uint32_t held,
                         int mouse_pressed, int mouse_held, int *accept) {
  static int left_before;
  maple_device_t *pad = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
  const cont_state_t *state = pad == NULL ? NULL : maple_dev_status(pad);
  const int left = state != NULL && state->ltrig > 64;
  int x = hal_cursor_logical_x(u->cur_x), y = hal_cursor_logical_y(u->cur_y), changed;
  if ((pressed & (CONT_DPAD_UP | CONT_DPAD_DOWN)) &&
      dc_instructions_demo_move(&u->demo, &x, &y)) {
    dc_display_viewport_t viewport = dc_display_viewport();
    u->cur_x = viewport.x + (x * viewport.width + SCREEN_W - 1) / SCREEN_W;
    u->cur_y = viewport.y + (y * viewport.height + SCREEN_H - 1) / SCREEN_H;
  }
  const int back = ps2_menu_hit(u->screen, x, y) >= 0;
  const int press = (pressed & CONT_A) != 0 || mouse_pressed;
  const dc_instr_demo_input_t in = {
      .now = now, .x = x, .y = y, .pressed = press && !back,
      .held = (held & CONT_A) != 0 || mouse_held,
      .key = u->demo.mode == 0 ? left && !left_before
             : u->demo.mode == 1 && (pressed & CONT_START) != 0};
  left_before = left;
  *accept = press && back;
  changed = dc_instructions_demo_update(&u->demo, &in);
  if (u->demo.sound != 0 && hal_audio_ready)
    (void)ps2_audio_play((uint16_t)u->demo.sound, 64, 127, hal_options.sound_volume);
  u->demo.sound = 0;
  return changed;
}

/* The cross and the stick move the text, the triggers turn pages; the pointer
 * is only for the mouse. */
static int hal_port_credits_update(hal_ui_t *u, uint32_t now, uint32_t held, uint32_t mheld,
                                   uint32_t mpress) {
  dc_credits_input_t in = {0};
  int jx = 0, jy = 0, changed;
  maple_device_t *pad = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
  const cont_state_t *state = pad == NULL ? NULL : maple_dev_status(pad);
  keyboard_pages(&in.page, &in.end);
  if (state != NULL && in.page == 0)
    in.page = (state->rtrig > 64) - (state->ltrig > 64);
  in.step = !!(held & CONT_DPAD_DOWN) - !!(held & CONT_DPAD_UP);
  if (input_analog(&jx, &jy))
    in.stick = jy;
  in.wheel = mouse_wheel();
  in.x = hal_cursor_logical_x(u->cur_x);
  in.y = hal_cursor_logical_y(u->cur_y);
  in.held = (mheld & MOUSE_LEFTBUTTON) != 0;
  in.pressed = (mpress & MOUSE_LEFTBUTTON) != 0;
  changed = dc_credits_update(&u->port_credits->page, now, &in);
  return changed;
}
#endif

/* Achievements (23ADC0 builds, 23C660 switches pages, 23E100 draws). Focus
 * 0..4 are the tab buttons and 5 the main button. */
enum {
  HAL_ACH_FLAG_SLP = 0xC64A,
  HAL_ACH_TAB_SLP = 0xC64D,
  HAL_ACH_MARK_SLP = 0xC64E,
  HAL_ACH_BUTTON_SLP = 0xC650,
  HAL_ACH_TEAM_SLP = 0xC651,
  HAL_ACH_TIMELINE_SLP = 0xDBAF,
  HAL_ACH_HELP_SLP = 0xDBB1,
  HAL_ACH_TABS = 5,
  HAL_ACH_QUIT = 5,
  HAL_ACH_AGAIN = 6, /* only after a game of one's own */
  HAL_ACH_ROW = 0x46,
  HAL_ACH_ROWS = 4
};
static const int hal_ach_tab_x[HAL_ACH_TABS] = {0x38, 0x93, 0xEE, 0x149, 0x1A4};
static const unsigned hal_ach_tab_label[HAL_ACH_TABS] = {0x268F, 0x2690, 0x2691,
                                                         0x2693, 0x2694};
static const unsigned hal_ach_subtitle[HAL_ACH_TABS] = {0x26D2, 0x26D3, 0x26D4,
                                                        0x26D6, 0x26D7};
/* 23ADC0: the help of each tab and of the main button. */
static const unsigned hal_ach_help_text[HAL_ACH_TABS + 2] = {0xA4EC, 0xA4ED, 0xA4EE, 0xA4F0,
                                                             0xA4F1, 0xA4F5, 0xA4F2};
static ps2_score_summary_t hal_ach_summary;
static dc_screen_t hal_result_menu = DC_SCREEN_MAIN;
static int hal_result_campaign, hal_result_scenario, hal_result_won;
/* The game that has just ended, for "Play Again" (2F98C0). */
static ps2_live_save_info_t hal_replay;
static int hal_replay_ready;
static int hal_replay_loaded; /* world+9D90: it came from a saved game */

/* `rms` is only of a random map; a mission starts with today's rules. */
static void hal_replay_keep(const ps2_campaign_session_t *session, int campaign,
                            const ps2_rms_config_t *rms) {
  memset(&hal_replay, 0, sizeof hal_replay);
  hal_replay.campaign = campaign;
  hal_replay.scenario = session->scenario_index;
  hal_replay.campaign_resource = (int32_t)session->campaign_resource;
  hal_replay.difficulty = session->difficulty;
  if (campaign < 0)
    hal_replay.rms = *rms;
  else
    hal_replay.rms.rules = PS2_RULES_CURRENT;
  hal_replay_ready = 1;
  hal_replay_loaded = 0;
}

static void hal_result_origin(dc_screen_t screen, int scenario, int won) {
  hal_result_campaign = ps2_menu_campaign_number(screen);
  hal_result_scenario = scenario;
  hal_result_won = won;
  hal_result_menu = hal_result_campaign != 0 ? screen : DC_SCREEN_MAIN;
}

dc_screen_t dc_menu_return_screen(void) {
  if (dc_menu_achievements_ready())
    return DC_SCREEN_ACHIEVEMENTS;
  if (hal_result_campaign != 0 && hal_result_won)
    return DC_SCREEN_CAMPAIGN_END;
  return hal_result_menu;
}

static void hal_multimedia_release(hal_ui_t *u) {
  ps2_multimedia_release(&u->ending);
  free(u->ending_pictures.data);
  memset(&u->ending_pictures, 0, sizeof u->ending_pictures);
}

static int hal_multimedia_begin(hal_ui_t *u, int campaign, int scenario,
                                int language) {
  char path[sizeof u->language_directory + 32];
  hal_blob_t background = {0};
  hal_frame_t frame;
  uint8_t *palette = NULL;
  size_t palette_size;
  hal_multimedia_release(u);
  snprintf(path, sizeof path, "%s/%s-MULT.BIN", u->language_directory,
            ps2_ui_language_code(language));
  if (ps2_multimedia_load(&u->ending, path, campaign, scenario) < 0)
    goto fail;
  palette = ps2_campaign_load_resource(u->ending.palette_resource, &palette_size);
  background.data = ps2_campaign_load_resource(u->ending.background_resource,
                                               &background.size);
  u->ending_pictures.data = ps2_campaign_load_resource(u->ending.pictures_resource,
                                                       &u->ending_pictures.size);
  if (palette == NULL || background.data == NULL ||
      u->ending_pictures.data == NULL ||
      hal_palette(palette, palette_size, u->ending_lut) != 0 ||
      hal_frame(&background, 0, &frame) < 0 ||
      frame.w != SCREEN_W || frame.h != SCREEN_H)
    goto fail;
  frame.hx = frame.hy = 0;
  hal_draw_frame(u->bg, SCREEN_W, &frame, u->ending_lut, 0, 0, 0);
  u->bg_sin = 0;
  u->ending_time = 0;
  u->ending_sound = 0;
  u->ending_started = hal_now_ms();
  (void)ps2_multimedia_update(&u->ending, 0);
  if (hal_audio_ready)
    ps2_audio_stream_stop();
  free(palette);
  free(background.data);
  return 0;
fail:
  fprintf(stderr, "hal: cannot load original campaign epilogue %d/%d\n",
          campaign, scenario);
  free(palette);
  free(background.data);
  hal_multimedia_release(u);
  hal_runtime_error = hal_quit_requested = 1;
  return -1;
}

static int hal_multimedia_compose(hal_ui_t *u) {
  ps2_surface_t surface = {u->fb16, TEX_W, SCREEN_W, SCREEN_H};
  if (u->ending.events == NULL)
    return -1;
  for (int y = 0; y < SCREEN_H; ++y)
    memcpy(u->fb16 + y * TEX_W, u->bg + y * SCREEN_W,
            SCREEN_W * sizeof(uint16_t));
  /* 1D98E20 draws all pictures before any text, regardless of record order.
   * MIPS 1D98FCC passes frame/alpha on the stack; 1D990CC forces text RGB=0. */
  for (int pass = 0; pass < 2; ++pass)
    for (size_t i = 0; i < u->ending.count; ++i) {
      ps2_multimedia_event_t *e = &u->ending.events[i];
      if (!ps2_multimedia_visible(e) ||
          e->kind != (pass == 0 ? PS2_MULT_PICTURE : PS2_MULT_TEXT))
        continue;
      if (e->kind == PS2_MULT_TEXT) {
        ps2_ui_draw_black_text_box(&surface, 2, e->x, e->y, e->width, e->height,
                                   e->text, PS2_ALIGN_LEFT, 0, 1);
      } else {
        hal_frame_t frame;
        unsigned alpha = (unsigned)(e->fade < 0 ? 0 : e->fade > 100 ? 100 : e->fade)
                          * 128 / 100;
        if (hal_frame(&u->ending_pictures, e->frame, &frame) < 0)
          return -1;
        hal_draw_frame_alpha(u, &frame, u->ending_lut, e->x, e->y, alpha, 1);
      }
      ps2_multimedia_presented(e);
    }
  return 0;
}

/* 257DD0: 0x3004 the first time that the main menu opens and 0x3005 from then on
 * (app+8), also in its multiplayer list (258A80, 0x11). 257E40 silences it when the
 * menu closes: the campaigns, the settings, the players... have no music. Returns
 * the cue that starts now, 1 to stop it or 0 for no change. */
static int hal_menu_heard;

static uint16_t hal_menu_music_next(hal_ui_t *u) {
  const int was = u->menu_music;
  const int now = hal_net != NULL ? 2 :
      (u->screen <= DC_SCREEN_MAIN_PLAYER || u->screen == DC_SCREEN_PORT_CREDITS) &&
      u->saves == NULL && u->hotkeys == NULL;
  u->menu_music = now;
  if (now == was || (now == 1 && was == 2))
    return 0;
  if (now == 0)
    return 1;
  if (now == 1 && !hal_menu_heard) {
    hal_menu_heard = 1;
    return 0x3004;
  }
  return 0x3005;
}

static void hal_credits_release(hal_ui_t *u) {
  free(u->credits.data);
  memset(&u->credits, 0, sizeof u->credits);
  u->credits.last = -1;
}

/* 23FC80 consumes one optional colour command and one text line per row. */
static int hal_credits_next(hal_ui_t *u, int row) {
  hal_credits_t *c = &u->credits;
  char *line, *next;
  if (c->next >= c->end)
    return 0;
  if (*c->next == '#') {
    unsigned r, g, b;
    next = memchr(c->next, '\n', (size_t)(c->end - c->next));
    if (next == NULL || sscanf(c->next + 1, "%u,%u,%u", &r, &g, &b) != 3 ||
        r > 255 || g > 255 || b > 255) {
      fprintf(stderr, "hal: invalid original credits colour command\n");
      return -1;
    }
    c->color = r | g << 8 | b << 16;
    c->next = next + 1;
  }
  line = c->next;
  next = memchr(line, '\n', (size_t)(c->end - line));
  if (next != NULL) {
    *next = 0;
    c->next = next + 1;
  } else
    c->next = c->end;
  c->rows[row].text = line;
  c->rows[row].color = c->color;
  if (c->next >= c->end)
    c->last = row;
  return 1;
}

static int hal_credits_begin(hal_ui_t *u) {
  hal_sin_t sin;
  uint8_t *raw;
  size_t size;
  hal_credits_t *c = &u->credits;
  hal_credits_release(u);
  if (hal_parse_sin(u, 50059, &sin) < 0 || hal_use_palette(u, sin.pal_id) < 0)
    goto fail;
  c->background_slp = sin.bg_slp;
  for (unsigned i = 0; i < 5; ++i) {
    hal_frame_t frame;
    if (hal_frame(hal_blob(u, 1, i == 0 ? c->background_slp : 50155 + i),
                   0, &frame) < 0 || frame.w != SCREEN_W || frame.h != SCREEN_H)
      goto fail;
  }
  raw = ps2_campaign_load_resource(6, &size); /* 392218, original credits text */
  if (raw == NULL)
    goto fail;
  c->data = malloc(size + 1);
  if (c->data != NULL) {
    memcpy(c->data, raw, size);
    c->data[size] = 0;
  }
  free(raw);
  if (c->data == NULL)
    goto fail;
  c->next = c->data;
  c->end = c->data + size;
  c->color = 0xFFFFFF;
  for (int i = 0; i < 24; ++i) {
    c->rows[i].y = 480 + i * 20;
    if (hal_credits_next(u, i) != 1)
      goto fail;
  }
  if (hal_audio_ready) {
    ps2_audio_stream_t music;
    if (ps2_audio_stream_resolve(0x3006, &music) != 1 || music.rate == 0 ||
        music.channels == 0 ||
        ps2_audio_stream_start_once(0x3006, hal_options.music_volume) < 0)
      goto fail;
    c->music_ms = (uint32_t)((((uint64_t)music.lead_bytes + music.bytes) /
                  (16u * music.channels) * 28u * 1000u + music.rate - 1) / music.rate);
  }
  c->started = hal_now_ms();
  u->ending_time = 0;
  u->bg_sin = 0;
  return 0;
fail:
  fprintf(stderr, "hal: cannot load original final-campaign credits\n");
  hal_credits_release(u);
  hal_runtime_error = hal_quit_requested = 1;
  return -1;
}

static int hal_credits_compose(hal_ui_t *u, uint32_t time) {
  hal_credits_t *c = &u->credits;
  hal_frame_t frame;
  ps2_surface_t surface = {u->fb16, TEX_W, SCREEN_W, SCREEN_H};
  uint32_t since = c->background_time != 0 ? time - c->background_time : 0;
  unsigned fade = since > 11000 ? (since < 12000 ? 12000 - since : 0)
                                 : since < 1000 ? since : 1000;
  if (c->last >= 0 && fade == 0)
    c->background_finished = 1;
  if (c->background_finished)
    fade = 0;
  if (c->data == NULL ||
      hal_frame(hal_blob(u, 1, c->background == 0 ? c->background_slp
                                                : 50155 + c->background), 0, &frame) < 0)
    return -1;
  memset(u->fb16, 0, (size_t)TEX_W * SCREEN_H * sizeof(uint16_t));
  hal_draw_frame_alpha(u, &frame, u->lut, 0, 0, fade * 128 / 1000, 0);
  for (int i = 0; i < 24; ++i)
    ps2_ui_draw_native_text_box(&surface, 2, 0,
          c->rows[i].y + (20 - ps2_ui_font_height(2)) / 2, SCREEN_W, 20,
          c->rows[i].text, PS2_ALIGN_CENTER, c->rows[i].color);
  return 0;
}

static void hal_credits_finish(hal_ui_t *u) {
  if (hal_audio_ready) {
    ps2_audio_stream_stop();
    (void)ps2_audio_play(0x2009, 64, 127, hal_options.sound_volume);
  }
  hal_credits_release(u);
  hal_result_menu = DC_SCREEN_CAMPAIGNS;
  u->screen = DC_SCREEN_CAMPAIGNS; /* 23FC40 -> 2F92D0(app, 3) */
  u->selected = ps2_menu_default_focus(u->screen);
}

/* 23F7F0: 24 rows, one pixel every second PAL (20 ms) update. The last
 * row stops at y=199; completion also waits for the one-shot 3006 stream. */
static int hal_credits_update(hal_ui_t *u, uint32_t time) {
  hal_credits_t *c = &u->credits;
  while (c->steps < time / 20) {
    uint32_t now = ++c->steps * 20;
    if (c->background_time == 0)
      c->background_time = now;
    else if (now - c->background_time >= 12000) {
      c->background = (c->background + 1) % 5;
      c->background_time = now;
    }
    c->frame = (c->frame + 1) % 2;
    for (int i = 0; i < 24; ++i) {
      int y = c->rows[i].y;
      if (c->frame == 0 && (i != c->last || y > 199))
        --y;
      if (y < -20) {
        int next = hal_credits_next(u, i);
        if (next < 0)
          return -1;
        y = next ? c->rows[(i + 23) % 24].y + 20 : -20;
      }
      c->rows[i].y = y;
    }
  }
  return c->last >= 0 && c->rows[c->last].y < 200 && time >= c->music_ms;
}

static void hal_multimedia_finish(hal_ui_t *u) {
  int final = hal_result_won &&
              hal_result_scenario == (hal_result_campaign == 8 ? 7 : 6);
  if (hal_audio_ready) {
    ps2_audio_stream_stop();
    (void)ps2_audio_play(0x2009, 64, 127, hal_options.sound_volume);
  }
  hal_multimedia_release(u);
  hal_result_won = 0;
  u->screen = hal_result_menu;
  u->selected = ps2_menu_default_focus(u->screen);
  if (final) {
    u->screen = DC_SCREEN_CREDITS;
    (void)hal_credits_begin(u);
  }
}

static int hal_multimedia_input(hal_ui_t *u, int accept, int back) {
  if (back) {
    hal_multimedia_finish(u);
    return 1;
  }
  if (accept) {
    uint32_t next = ps2_multimedia_advance(&u->ending, u->ending_time);
    if (next != u->ending_time) {
      u->ending_started -= next - u->ending_time;
      u->ending_time = next;
      (void)ps2_multimedia_update(&u->ending, next);
      if (hal_audio_ready) {
        ps2_audio_stream_stop();
        (void)ps2_audio_play(0x2009, 64, 127, hal_options.sound_volume);
      }
      return 1;
    }
  }
  return 0;
}

int dc_menu_set_achievements(const ps2_score_summary_t *summary) {
  if (summary == NULL || !summary->valid || summary->player_count < 2 ||
      summary->player_count > PS2_SCORE_MAX_PLAYERS) {
    memset(&hal_ach_summary, 0, sizeof hal_ach_summary);
    return -1;
  }
  for (int p = 1; p < summary->player_count; ++p)
    if (summary->history[p].count < 0 ||
        summary->history[p].count > PS2_SCORE_HISTORY_SAMPLES) {
      fprintf(stderr, "hal: invalid achievements history for player %d\n", p);
      memset(&hal_ach_summary, 0, sizeof hal_ach_summary);
      return -1;
    }
  hal_ach_summary = *summary;
  return 0;
}

int dc_menu_achievements_ready(void) { return hal_ach_summary.valid; }

static int hal_ach_columns(int tab) { return tab == 1 ? 5 : tab == 5 ? 0 : 6; }

/* Cell value of 23E100 for page tab (1..4), column col; *yes marks the
 * "1 Survivor" flag drawn as text instead of a number. */
static int32_t hal_ach_value(const ps2_score_t *sc, int tab, int col, int *yes) {
  static const int military[6] = {0, 0x58, 1, 0x59, 10, 3};
  static const int economy[7] = {0x54, 0x55, 0x56, 0x57, 0x1C, 0x5B, 0x20};
  static const int society[5] = {0x53, 0x51, 0x0D, 0x1B, 5};
  static const int categories[4] = {0, 1, 3, 5};
  *yes = 0;
  switch (tab) {
  case 1:
    return col < 4 ? ps2_score_category(sc, categories[col])
                   : ps2_score_total(sc);
  case 2:
    return ps2_score_value(sc, military[col]);
  case 3:
    return ps2_score_value(sc, economy[col]);
  case 4:
    if (col < 5)
      return ps2_score_value(sc, society[col]);
    *yes = 1;
    return ps2_score_value(sc, 0x16) > 0;
  default:
    return 0;
  }
}

static uint16_t hal_bgr565(uint32_t color) {
  const uint8_t c[3] = {(uint8_t)color, (uint8_t)(color >> 8),
                         (uint8_t)(color >> 16)};
  return rgb565(c);
}

static uint32_t hal_ach_color(int color) {
  /* 23F2D0, including its out-of-range white. */
  static const uint32_t cols[8] = {0x6B2D0C, 0x06096B, 0x093406, 0x00313B,
                                   0x35330B, 0x30112A, 0x010204, 0x071828};
  return (unsigned)color < 8u ? cols[color] : 0xFFFFFF;
}

static void hal_ach_rect(ps2_surface_t *surf, int x, int y, int w, int h,
                          uint16_t color) {
  int x1 = x + w, y1 = y + h;
  if (x < 0) x = 0;
  if (y < 0) y = 0;
  if (x1 > surf->width) x1 = surf->width;
  if (y1 > surf->height) y1 = surf->height;
  for (int dy = y; dy < y1; ++dy)
    for (int dx = x; dx < x1; ++dx)
      surf->pixels[dy * surf->stride + dx] = color;
}

/* 2F4790 uses nominal font width and the immediately preceding event,
 * including hidden markers, not the preceding successfully drawn tick. */
static int hal_timeline_tick_x(int x, size_t length, int offset, unsigned ordinal,
                                int previous_x, size_t previous_length) {
  int width = ps2_ui_font_width(4);
  int current = x + offset - width * (int)(length >> 1);
  int previous = previous_x + offset - width * (int)(previous_length >> 1);
  return current > 0xB0 && (!(ordinal & 1u) || current - previous > 0x27)
             ? current : -1;
}

/* Original 2F12B0 widget at (18,E,24F,15F), mode 1 (civilian/military).
 * 27B4B0 caps the recorder at 120, so its 530-pixel plot never needs the
 * alternate, sub-pixel sample-selection path of 2F2ED0. */
static int hal_compose_timeline(hal_ui_t *u, const hal_sin_t *s,
                                ps2_surface_t *surf) {
  enum { X = 0x18, Y = 0xE, W = 0x24F, H = 0x15F,
         PX = X + 0x28, PY = Y + 0x15, PW = W - 0x3D, PH = H - 0x62 };
  static const uint32_t colors[8][2] = {
      {0xCB9467, 0x771F0D}, {0x5055F5, 0x1318A9},
      {0x85AA7C, 0x205011}, {0x94EDFC, 0x2CD5FF},
      {0xAAA88C, 0x848439}, {0x986678, 0x511C25},
      {0xCFD0D0, 0x808080}, {0x81B6E8, 0x1F9FFB}};
  static const int legend_x[6] = {0xC, 0x53, 0x9C, 0xF5, 0x17E, 0x1FA};
  static const int legend_frame[6] = {0, 1, 2, 7, 8, 3};
  static const unsigned legend_label[6] = {0x2C60, 0x2C61, 0x2C62,
                                           0x2C58, 0x2C58, 0x2C59};
  static const unsigned legend_sub[6] = {0x2C63, 0x2C63, 0x2C63,
                                         0x2C5B, 0x2C5C, 0x2C5D};
  /* As wide as there is room to the next one: the original's own widths
   * (39, 4A, 55, 37) cut several translations. */
  static const int label_x[6] = {0x14, 0x5F, 0xA4, 0x101, 0x18A, 0x203};
  static const int label_w[6] = {0x3E, 0x3C, 0x50, 0x7A, 0x6F, 0x4C};
  const ps2_score_summary_t *sm = &hal_ach_summary;
  hal_frame_t bg;
  int heights[PS2_SCORE_HISTORY_SAMPLES][PS2_SCORE_MAX_PLAYERS][2];
  int xs[PS2_SCORE_HISTORY_SAMPLES], count = 0;
  char text[64];
  float x_carry = 0.0f;
  int plot_x = PX;
  if (hal_frame(hal_blob(u, 1, HAL_ACH_TIMELINE_SLP), 0, &bg) != 0 ||
      bg.w <= 0 || bg.h <= 0)
    return -1;
  for (int y = Y; y < Y + H; ++y)
    for (int x = X; x < X + W; ++x)
      surf->pixels[y * surf->stride + x] =
          u->lut[bg.px[((y - Y) % bg.h) * bg.stride + (x - X) % bg.w]];
  /* 1ADA70: double inset bevel. */
  hal_ach_rect(surf, X + 1, Y, W - 1, 1, u->lut[s->bevel[5]]);
  hal_ach_rect(surf, X + W - 1, Y + 1, 1, H - 2, u->lut[s->bevel[5]]);
  hal_ach_rect(surf, X + 2, Y + 1, W - 3, 1, u->lut[s->bevel[4]]);
  hal_ach_rect(surf, X + W - 2, Y + 2, 1, H - 4, u->lut[s->bevel[4]]);
  hal_ach_rect(surf, X, Y + H - 1, W, 1, u->lut[s->bevel[0]]);
  hal_ach_rect(surf, X, Y, 1, H - 1, u->lut[s->bevel[0]]);
  hal_ach_rect(surf, X + 1, Y + H - 2, W - 2, 1, u->lut[s->bevel[1]]);
  hal_ach_rect(surf, X + 1, Y + 1, 1, H - 3, u->lut[s->bevel[1]]);
  hal_ach_rect(surf, X + 0x23, Y + 0x14, W - 0x37, 1, u->lut[0]);
  hal_ach_rect(surf, X + W - 0x15, Y + 0x14, 1, H - 0x5C, u->lut[0]);
  hal_ach_rect(surf, X + 0x23, PY + PH, W - 0x37, 5, u->lut[255]);
  hal_ach_rect(surf, X + 0x23, Y + 0x14, 5, H - 0x5C, u->lut[255]);
  hal_ach_rect(surf, X + 10, Y + 0x14, 0x1A, 2, u->lut[255]);
  ps2_ui_draw_black_text(surf, 4, X + 10, Y + 1, ps2_ui_string(0x2C64));
  ps2_ui_draw_black_text(surf, 4, X + 8, Y + H - 0x49, ps2_ui_string(0x2C57));
  ps2_ui_draw_black_text(surf, 4, X + 8, Y + H - 0x3A, ps2_ui_string(0x2C56));
  {
    unsigned long sec = sm->elapsed_ms / 1000u;
    snprintf(text, sizeof text, "%02lu:%02lu:%02lu", sec / 3600u,
             sec / 60u % 60u, sec % 60u);
    ps2_ui_draw_black_text(surf, 4, X + 0x1D4, Y, text);
  }
  for (int p = 1; p < sm->player_count; ++p)
    if (count < sm->history[p].count)
      count = sm->history[p].count;
  for (int i = 0; i < count; ++i) {
    float step = (float)PW / (float)count;
    int whole = (int)step;
    xs[i] = plot_x;
    plot_x += whole;
    x_carry += step - (float)whole;
    if (x_carry >= 1.0f) {
      x_carry -= 1.0f;
      ++plot_x;
    }
    ps2_score_timeline_heights(sm, i, PH, heights[i]);
  }
  for (int i = 0; i < count; ++i) {
    int next = i + 1 < count ? i + 1 : i;
    int span = (next != i ? xs[next] : PX + PW) - xs[i];
    for (int dx = 0; dx < span; ++dx) {
      float carry = 0.0f;
      int y = PY;
      for (int p = 1; p < sm->player_count; ++p) {
        float h = ps2_score_timeline_interpolate(heights[i][p][0],
                                                 heights[next][p][0], span, dx);
        int pixels = (int)h, split, color = sm->color[p];
        carry += h - (float)pixels;
        if (carry >= 1.0f) {
          carry -= 1.0f;
          ++pixels;
        }
        if (pixels > PY + PH - y || p == sm->player_count - 1)
          pixels = PY + PH - y;
        split = (int)ps2_score_timeline_interpolate(heights[i][p][1],
                                                    heights[next][p][1], span, dx);
        if (split < 1 && heights[next][p][1] > 0)
          split = 1;
        hal_ach_rect(surf, xs[i] + dx, y, 1, split,
                      hal_bgr565(color < 8 ? colors[color][0] : 0xFFFFFF));
        hal_ach_rect(surf, xs[i] + dx, y + split, 1, pixels - split,
                      hal_bgr565(color < 8 ? colors[color][1] : 0xFFFFFF));
        y += pixels;
      }
    }
  }
  /* 2F5510 places names against each player's first recorded band. */
  if (count > 0) {
    int y = PY;
    int tick_step = count < 11 ? 1 : (count - 1) / 11;
    int previous_x = 0;
    size_t previous_length = 0;
    unsigned ordinal = 0;
    for (int p = 1; p < sm->player_count; ++p) {
      int h = heights[0][p][0];
      if (h > 0) {
        ps2_ui_draw_black_text(surf, 2, X + 6, y + ((h - 0x20) >> 1),
                                sm->name[p]);
        ps2_ui_draw_black_text(surf, 2, X + 6, y + ((h - 0x20) >> 1) + 0x10,
                                hal_civ_text(sm->civilization[p]));
      }
      y += h;
    }
    /* 2F31B0/2F3770 combine sample -> player -> event-list order; the
     * synthetic time/population tick follows player 1's own events. */
    for (int index = 0; index < count; ++index)
      for (int p = 1; p < sm->player_count; ++p)
       for (int e = 0; e <= PS2_EVENT_POOL_COUNT; ++e) {
        const ps2_event_t *event = e < PS2_EVENT_POOL_COUNT
                                    ? &sm->history[p].events[e] : NULL;
        static const int frames[21] = {0, 1, 2, -1, 7, 8, -1, -1, 13, 0, 1,
                                        3, -1, 0, 10, 11, 0, 0, 0, 12, 9};
        int top = PY, frame, h, kind = event != NULL ? event->kind : 3;
        size_t length = 0;
        const hal_blob_t *markers;
        hal_frame_t icon;
        if (event != NULL &&
            (event->timestamp == 0 || event->gate != index ||
             ((kind == 11 || kind == 12) && event->value != 1.0f)))
          continue;
        if (event == NULL && (p != 1 || index % tick_step != 0))
          continue;
        if (kind == 3) {
          int total = 0, x;
          unsigned long sec = (unsigned long)index * sm->history[1].interval;
          for (int q = 1; q < sm->player_count; ++q)
            if (index < sm->history[q].count)
              total += sm->history[q].samples[index].civilian +
                       sm->history[q].samples[index].military;
          snprintf(text, sizeof text, "%d", total);
          length = strlen(text);
          x = hal_timeline_tick_x(xs[index], length,
                  event != NULL && event->timestamp != 0 ? -2 : 5,
                  ordinal, previous_x, previous_length);
          if (x >= 0) {
            ps2_ui_draw_black_text(surf, 4, x, Y + H - 0x49, text);
            snprintf(text, sizeof text, "%lu:%02lu", sec / 3600u, sec / 60u % 60u);
            ps2_ui_draw_black_text(surf, 4, x, Y + H - 0x3A, text);
          }
        } else if (kind < 3)
          length = strlen(ps2_ui_string(0x106A + (unsigned)kind));
        previous_x = xs[index];
        previous_length = length;
        ++ordinal;
        frame = (unsigned)kind < 21 ? frames[kind] : 0;
        if (frame < 0)
          continue;
        for (int q = 1; q < p; ++q)
          top += heights[index][q][0];
        h = heights[index][p][0];
        if (kind < 3)
          hal_ach_rect(surf, xs[index], top, 1, h, u->lut[0]);
        markers = hal_blob(u, 1, HAL_ACH_MARK_SLP);
        if (markers == NULL || markers->size < 8)
          return -1;
        /* 2F3C80 hides event icons absent from this original SLP. */
        if (frame >= read_le16(markers->data + 4))
          continue;
        if (hal_frame(markers, frame, &icon) != 0)
          return -1;
        if (h + 2 >= icon.h && xs[index] - icon.w / 2 >= PX &&
            xs[index] + icon.w / 2 <= PX + PW &&
            hal_draw_sprite(u, HAL_ACH_MARK_SLP, frame,
                              xs[index] - icon.w / 2,
                              top + h / 2 - icon.h / 2) != 0)
          return -1;
      }
  }
  for (int i = 0; i < 6; ++i) {
    if (hal_draw_sprite(u, HAL_ACH_MARK_SLP, legend_frame[i],
                        X + legend_x[i], Y + 0x146) != 0)
      return -1;
    /* Three languages leave the second text empty and the first in two lines. */
    ps2_ui_draw_black_text_box(surf, 4, X + label_x[i], Y + 0x138, label_w[i],
                               strchr(ps2_ui_string(legend_label[i]), '\n') != NULL
                                   ? 0x1C : 0x12,
                               ps2_ui_string(legend_label[i]), PS2_ALIGN_LEFT, 0, 1);
    if (strspn(ps2_ui_string(legend_sub[i]), " ") == strlen(ps2_ui_string(legend_sub[i])))
      continue;
    ps2_ui_draw_black_text_box(surf, 4, X + label_x[i], Y + 0x14A, label_w[i], 0x12,
                               ps2_ui_string(legend_sub[i]), PS2_ALIGN_LEFT, 0, 0);
  }
  return 0;
}

static int hal_ach_hit(int x, int y) {
  int i;
  if (x >= 0x1E0 && x < 0x1E0 + 0x7C && y >= 0x171 && y < 0x171 + 24)
    return HAL_ACH_QUIT;
  if (hal_replay_ready && x >= 0x163 && x < 0x163 + 0x78 && y >= 0x171 && y < 0x171 + 24)
    return HAL_ACH_AGAIN;
  for (i = 0; i < HAL_ACH_TABS; ++i)
    if (x >= hal_ach_tab_x[i] && x < hal_ach_tab_x[i] + 0x5A &&
        y >= 0x186 && y < 0x186 + 0x31)
      return i;
  return -1;
}

static int hal_compose_achievements(hal_ui_t *u, const hal_sin_t *s,
                                    ps2_surface_t *surf) {
  uint16_t fg = rgb565(s->text1), shade = rgb565(s->text2);
  const ps2_score_summary_t *sm = &hal_ach_summary;
  int tab = u->ach_tab < 1 || u->ach_tab > HAL_ACH_TABS ? 1 : u->ach_tab;
  int cols = hal_ach_columns(tab);
  int32_t best[7] = {0};
  char text[64];
  int i, j, yes;

  for (i = 0; i < HAL_ACH_TABS; ++i)
    if (hal_draw_sprite(u, HAL_ACH_TAB_SLP,
                        2 * i + (i == tab - 1 ? 0 : 1), hal_ach_tab_x[i],
                        0x180) != 0)
      return -1;
  if (DC_LABEL_PS2_HELP && /* 23E100 */
      hal_draw_sprite(u, HAL_ACH_HELP_SLP, 0, 0xA0, 0x171) != 0)
    return -1;
  if (hal_draw_sprite(u, HAL_ACH_BUTTON_SLP, u->selected == HAL_ACH_QUIT, 0x1E0,
                      0x171) != 0 ||
      (hal_replay_ready && hal_draw_sprite(u, HAL_ACH_BUTTON_SLP, u->selected == HAL_ACH_AGAIN,
                                           0x163, 0x171) != 0))
    return -1;
  for (i = 0; i < HAL_ACH_TABS; ++i) {
    char label[96];
    ps2_ui_hyphenate(3, 83, ps2_ui_string(hal_ach_tab_label[i]), label, sizeof label);
    ps2_ui_draw_text_box(surf, hal_fit_box(3, 83, 36, label),
                         hal_ach_tab_x[i] + 4, 0x180 + 8, 83, 36, label, PS2_ALIGN_CENTER,
                         0, 1, rgb565(u->selected == i ? s->focus1 : s->text1),
                         rgb565(u->selected == i ? s->focus2 : s->text2));
  }
  ps2_ui_draw_text_box(surf, 2, 0x1E0, 0x171 + 4, 0x7C, 20,
                       ps2_ui_string(0x269C), PS2_ALIGN_CENTER, 0, 0,
                       rgb565(u->selected == HAL_ACH_QUIT ? s->focus1 : s->text1),
                       rgb565(u->selected == HAL_ACH_QUIT ? s->focus2 : s->text2));
  if (hal_replay_ready)
    ps2_ui_draw_text_box(surf, hal_fit_box(2, 0x70, 20, ps2_ui_string(9946)), 0x163, 0x171 + 4,
                         0x78, 20, ps2_ui_string(9946), PS2_ALIGN_CENTER, 0, 0,
                         rgb565(u->selected == HAL_ACH_AGAIN ? s->focus1 : s->text1),
                         rgb565(u->selected == HAL_ACH_AGAIN ? s->focus2 : s->text2));
  if (tab == 5)
    return hal_compose_timeline(u, s, surf);
  ps2_ui_draw_text_box(surf, 0, 0xD0, 0x10, 0xE0, 0x15, ps2_ui_string(0x26D0),
                       PS2_ALIGN_CENTER, 0, 0, fg, shade);
  if (tab != 5)
    ps2_ui_draw_text_box(surf, 2, 0x101, 0x25, 0x7C, 0x0F,
                         ps2_ui_string(hal_ach_subtitle[tab - 1]),
                         PS2_ALIGN_CENTER, 0, 0, fg, shade);
  {
    unsigned long sec = sm->elapsed_ms / 1000u;
    snprintf(text, sizeof text, "%02lu:%02lu:%02lu", sec / 3600u,
             sec / 60u % 60u, sec % 60u);
    ps2_ui_draw_text_box(surf, 2, 0x1EC, 0x12, 0x4D, 0x11, text,
                         PS2_ALIGN_CENTER, 0, 0, fg, shade);
  }
  if (tab != 5) {
    ps2_ui_draw_text_box(surf, hal_fit_box(2, 0x5B, 0x32, ps2_ui_string(0x26D1)),
                         0x24, 0x32, 0x5B, 0x32, ps2_ui_string(0x26D1),
                         PS2_ALIGN_CENTER, 0, 1, fg, shade);
    ps2_ui_draw_text_box(surf, 4, 0x22E, 0x29, 0x46, 0x0D, ps2_ui_string(0x26D9),
                         PS2_ALIGN_CENTER, 0, 0, fg, shade);
  }
  for (j = 0, i = 0; j < cols; ++j) {
    static const unsigned headers[4] = {0x269E, 0x26A8, 0x26B2, 0x26C6};
    char header[96];
    ps2_ui_hyphenate(3, 86, ps2_ui_string(headers[tab - 1] + (unsigned)j), header,
                     sizeof header);
    int x = j * 0x48 + 0x7A, w = 0;
    /* The places of two headers overlap and some translations touch: the
     * second one moves a little to the right. i is where the last one ended. */
    for (const char *p = header; *p != '\0'; p += strcspn(p, "\n"), p += *p != '\0') {
      char line[64];
      int length = (int)strcspn(p, "\n");
      while (length > 0 && p[length - 1] == ' ')
        --length;
      snprintf(line, sizeof line, "%.*s", length, p);
      if (ps2_ui_text_width(3, line) > w)
        w = ps2_ui_text_width(3, line);
    }
    if (w < 0x5E && x + (0x5E - w) / 2 < i + 2)
      x = i + 2 - (0x5E - w) / 2;
    i = x + (0x5E + w) / 2;
    ps2_ui_draw_text_box(surf, 3, x, 0x36, 0x5E, 0x45, header,
                         PS2_ALIGN_CENTER, 0, 1, fg, shade);
  }
  /* 23E100 marks every player that reaches a column's non-zero maximum;
   * the Score page only marks the total. */
  for (i = 0; i < HAL_ACH_ROWS; ++i) {
    int p = i + 1;
    if (p >= sm->player_count || !sm->present[p])
      continue;
    for (j = 0; j < cols + (tab == 3); ++j) {
      int32_t v = hal_ach_value(&sm->score[p], tab, j, &yes);
      if (!yes && v > best[j])
        best[j] = v;
    }
  }
  if (tab != 5) {
    for (i = 0; i < HAL_ACH_ROWS; ++i) {
      int p = i + 1, y = p * HAL_ACH_ROW;
      if (p >= sm->player_count || !sm->present[p])
        continue;
      /* 23ADC0: the names and the teams are white, and the figures in the ink of the player. */
      const uint32_t color = hal_ach_color(sm->color[p]);
      int won = sm->status[p] == 1, team_best = ps2_score_team_best(sm, p);
      if (hal_draw_sprite(u, HAL_ACH_FLAG_SLP, sm->color[p] % 8, 0, y + 0x1A) != 0 ||
          hal_draw_sprite(u, HAL_ACH_TEAM_SLP,
                          sm->team[p] >= 2 && sm->team[p] <= 5 ? sm->team[p] - 2 : 4, 0x237,
                          y + 0x20) != 0)
        return -1;
      if (won && hal_draw_sprite(u, HAL_ACH_MARK_SLP, 5, 7, y + 0x1A) != 0)
        return -1;
      if (team_best &&
          hal_draw_sprite(u, HAL_ACH_MARK_SLP, 4, 7, y + (won ? 0x29 : 0x1A)) != 0)
        return -1;
      ps2_ui_draw_text_box(surf, 2, 0x10, i * HAL_ACH_ROW + 0x57, 0x7C, 0x36,
                           sm->name[p], PS2_ALIGN_CENTER, 0, 1, 0xFFFF, 0);
      if (sm->team[p] >= 2) {
        snprintf(text, sizeof text, "%d", sm->team[p] - 1);
        ps2_ui_draw_text_box(surf, 2, 0x23F, i * HAL_ACH_ROW + 0x6A, 0x0D, 0x0D,
                             text, PS2_ALIGN_CENTER, 0, 0, 0xFFFF, 0);
      }
      for (j = 0; j < cols + (tab == 3); ++j) {
        int32_t v = hal_ach_value(&sm->score[p], tab, j, &yes);
        int cx = j * 0x48 + 0x86, cy = i * HAL_ACH_ROW + 0x6E;
        if (j == 6) {
          cx = 0x1EE;
          cy = i * HAL_ACH_ROW + 0x7B;
        }
        if (yes)
          snprintf(text, sizeof text, "%s", v ? ps2_ui_string(0xFA3) : "");
        else
          snprintf(text, sizeof text, "%ld", (long)v);
        if (!yes && v != 0 && v == best[j] && (tab != 1 || j == 4) &&
            hal_draw_sprite(u, HAL_ACH_MARK_SLP, 6, cx,
                            j == 6 ? cy + 0x0D : cy - 0x10) != 0)
          return -1;
        ps2_ui_draw_ink_text_box(surf, 2, cx, cy, 0x43, 0x0D, text, PS2_ALIGN_CENTER, color);
      }
    }
  }
  return 0;
}

/* 3752D0, 385090, 3802E0, 1DA0230 and 23ADC0: what a right click explains. */
static const char *hal_popup_text(const hal_ui_t *u, int row) {
  static const uint16_t setup[] = {0, 0x7598, 0, 0, 0x7597, 0, 0, 0,
                                   0x75FF, 0x7596, 0x7647, 0x7648};
  static const uint16_t settings[] = {
      0x763D, 0x7600, 0x762B, 0x762A, 0x7632, 0x763F, 0x7634, 0x7631,
      0x762C, 0x763B, 0x763C, 0x7633, 0x7637, 0x7644, 0, 0x7596};
  unsigned id = 0;
  ps2_item_t it;
  if (row < 0)
    return NULL;
  if (u->screen == DC_SCREEN_GAME_SETTINGS && row < (int)(sizeof setup / sizeof *setup))
    id = setup[row];
  else if (u->screen == DC_SCREEN_SETTINGS_DIALOG &&
           row < (int)(sizeof settings / sizeof *settings))
    id = settings[row];
  else if (u->screen == DC_SCREEN_OPTIONS && row == 0)
    return ps2_menu_instruction_text(DC_INSTR_OPTIONS_HELP);
  else if (u->screen == DC_SCREEN_OPTIONS && row == ps2_menu_count(u->screen) - 2)
    return dc_video_text(DC_VIDEO_TEXT_HELP, ps2_ui_language());
  else if ((u->screen == DC_SCREEN_CIV_DIALOG || u->screen == DC_SCREEN_OPTIONS) &&
           ps2_menu_item(u->screen, row, &it) == 0)
    id = it.help_id;
  else if (u->screen == DC_SCREEN_ACHIEVEMENTS && row <= HAL_ACH_AGAIN)
    id = row == HAL_ACH_QUIT && dc_menu_return_screen() == DC_SCREEN_CAMPAIGN_END
             ? 0xA4F4 : hal_ach_help_text[row];
  return id != 0 ? ps2_ui_string(id) : NULL;
}

/* Y, held, shows the help of what has the focus, as in a game. */
static void hal_ach_draw_help(hal_ui_t *u, const hal_sin_t *s, ps2_surface_t *surf) {
  enum { X = 140, Y = 288, W = 360, H = 76, EDGE = 8 };
  const int focus = u->selected >= 0 && u->selected <= HAL_ACH_AGAIN ? u->selected : HAL_ACH_QUIT;
  const char *text = ps2_ui_string(focus == HAL_ACH_QUIT &&
                                       dc_menu_return_screen() == DC_SCREEN_CAMPAIGN_END
                                   ? 0xA4F4 : hal_ach_help_text[focus]);
  const uint16_t fill = 0x20C2; /* a dark brown */
  for (int y = Y; y < Y + H; ++y)
    for (int x = X; x < X + W; ++x)
      surf->pixels[y * surf->stride + x] = fill;
  hal_bevel(u, s, X, Y, W, H);
  ps2_ui_draw_text_box(surf, hal_fit_box(2, W - 2 * EDGE, H - 2 * EDGE, text), X + EDGE, Y + EDGE,
                       W - 2 * EDGE, H - 2 * EDGE, text, PS2_ALIGN_LEFT, 0, 1,
                       0xFFFF, 0);
}

static void hal_achievements_leave(hal_ui_t *u) {
  memset(&hal_ach_summary, 0, sizeof hal_ach_summary);
  hal_replay_ready = 0;
  u->ach_help = 0;
  u->ach_tab = 1;
}

/* 23EB90 with +9A8: the same game from its start (2F98C0). */
static int hal_achievements_again(hal_ui_t *u) {
  dc_screen_t screen;
  if (hal_audio_ready)
    (void)ps2_audio_play(0x2009, 64, 127, hal_options.sound_volume);
  if (hal_replay_loaded) { /* 23EB90: the saved games instead, over this screen */
    if (hal_audio_ready)
      ps2_audio_stream_stop();
    return hal_saves_open(u, hal_saves_io(), 0);
  }
  ps2_campaign_session_release(u->session);
  hal_drop_menu_cache(u);
  u->session = hal_saved_session(u, &hal_replay, &screen);
  if (u->session == NULL) {
    fprintf(stderr, "hal: the game cannot be played again: %s\n", u->session_status);
    hal_replay_ready = 0;
    u->selected = HAL_ACH_QUIT;
    return 1;
  }
  hal_achievements_leave(u);
  u->screen = screen;
  u->selected = hal_replay.campaign < 0 ? 4 : hal_replay.scenario;
  u->request = DC_REQUEST_PLAY_SCENARIO;
  hal_quit_requested = 1;
  return 0;
}

/* 23E6D0 wraps left/right among tabs; up/down move to the main button. */
static int hal_achievements_input(hal_ui_t *u, int dir, int accept, int back) {
  if (!back && accept && u->selected == HAL_ACH_AGAIN)
    return hal_replay_ready ? hal_achievements_again(u) : 0;
  if (back || (accept && u->selected == HAL_ACH_QUIT)) {
    if (hal_audio_ready)
      (void)ps2_audio_play(0x2009, 64, 127, hal_options.sound_volume);
    memset(&hal_ach_summary, 0, sizeof hal_ach_summary);
    hal_replay_ready = 0;
    u->ach_help = 0;
    u->screen = dc_menu_return_screen();
    u->selected = ps2_menu_default_focus(u->screen);
    u->ach_tab = 1;
    if (u->screen == DC_SCREEN_CAMPAIGN_END)
      (void)hal_multimedia_begin(u, hal_result_campaign, hal_result_scenario,
                                 ps2_ui_language());
    else if (hal_audio_ready)
      ps2_audio_stream_stop(); /* 23F290 */
    return 1;
  }
  if (accept && u->selected >= 0 && u->selected < HAL_ACH_TABS) {
    if (u->ach_tab == u->selected + 1)
      return 0;
    u->ach_tab = u->selected + 1;
    if (hal_audio_ready)
      (void)ps2_audio_play(0x40FE, 64, 127, hal_options.sound_volume);
    return 1;
  }
  if (dir == MENU_LEFT || dir == MENU_RIGHT) {
    if (u->selected >= HAL_ACH_QUIT && !hal_replay_ready)
      return 0;
    if (u->selected >= HAL_ACH_QUIT)
      u->selected = u->selected == HAL_ACH_QUIT ? HAL_ACH_AGAIN : HAL_ACH_QUIT;
    else
      u->selected = (u->selected + (dir == MENU_RIGHT ? 1 : 4)) % HAL_ACH_TABS;
    if (hal_audio_ready)
      (void)ps2_audio_play(0x40FF, 64, 127, hal_options.sound_volume);
    return 1;
  }
  if (dir == MENU_UP || dir == MENU_DOWN) {
    int next = u->selected >= HAL_ACH_QUIT
                   ? (dir == MENU_DOWN ? 0 : HAL_ACH_TABS - 1)
                   : HAL_ACH_QUIT;
    if (next == u->selected)
      return 0;
    u->selected = next;
    if (hal_audio_ready)
      (void)ps2_audio_play(0x40FF, 64, 127, hal_options.sound_volume);
    return 1;
  }
  return 0;
}

/* Copies part of frame 0 of a full-screen SLP over the composed frame. */
static int hal_copy_background_rect(hal_ui_t *u, unsigned slp, int x, int y,
                                    int w, int h) {
  hal_frame_t f;
  if (hal_frame(hal_blob(u, 1, slp), 0, &f) != 0)
    return -1;
  for (int dy = y; dy < y + h && dy < f.h && dy < SCREEN_H; ++dy)
    for (int dx = x; dx < x + w && dx < f.w && dx < SCREEN_W; ++dx)
      u->fb16[dy * TEX_W + dx] = u->lut[f.px[dy * f.stride + dx]];
  return 0;
}

static int hal_instruction_picture(void *context, unsigned slp, unsigned frame, int x, int y) {
  return hal_draw_sprite(context, slp, (int)frame, x, y);
}

static void hal_demo_open(hal_ui_t *u) {
  if (u->demo_screen != u->screen && dc_instructions_is_demo(u->screen))
    dc_instructions_demo_open(&u->demo, u->screen, (uint32_t)hal_now_ms());
  u->demo_screen = u->screen;
}

static void hal_instruction_button(void *context, const ps2_item_t *item, int focused) {
  hal_ui_t *u = context;
  hal_sin_t s;
  if (hal_parse_sin(u, screen_sin[u->screen], &s) == 0)
    hal_draw_button(u, &s, item, focused);
}

static void hal_compose_instructions(hal_ui_t *u, const hal_sin_t *s) {
  dc_instructions_draw_t draw = {
      .context = u,
      .demo = &u->demo,
      .surface = {u->fb16, TEX_W, SCREEN_W, SCREEN_H},
      .text = {rgb565(s->text1), rgb565(s->text2)},
      .focus = {rgb565(s->focus1), rgb565(s->focus2)},
      .lit = u->instr_blink == 0,
      .picture = hal_instruction_picture,
      .button = hal_instruction_button};
  hal_demo_open(u);
  for (int i = 0; i < 6; ++i)
    draw.bevel[i] = u->lut[s->bevel[i]];
  if (u->screen == DC_SCREEN_INSTR_MOUSE)
    (void)hal_copy_background_rect(u, DC_INSTR_PATCH_SLP, DC_INSTR_PATCH_X, DC_INSTR_PATCH_Y,
                                   DC_INSTR_PATCH_W, DC_INSTR_PATCH_H);
  dc_instructions_draw(&draw, u->screen, u->selected);
}

/* Map labels drawn beside campaign portraits and scenario flags. Their text
 * turns to the focus colour with the flag, so a click on the drawn lines
 * activates the same entry as a click on the flag. */
#define HAL_LABEL_SLOTS 16
static struct {
  dc_screen_t screen;
  int x, y, w, h;
} hal_labels[HAL_LABEL_SLOTS];

static void hal_note_label(const hal_ui_t *u, int index, const ps2_item_t *it,
                           int lines) {
  if (index < 0 || index >= HAL_LABEL_SLOTS)
    return;
  hal_labels[index].screen = u->screen;
  hal_labels[index].x = it->label[0];
  hal_labels[index].y = it->label[1];
  hal_labels[index].w = it->label[2];
  hal_labels[index].h = lines > 0 ? lines * ps2_ui_font_height(2) : 0;
}

static int hal_label_hit(dc_screen_t screen, int x, int y) {
  int i, count = ps2_menu_count(screen);
  if (screen != DC_SCREEN_CAMPAIGNS && ps2_menu_campaign_index(screen) < 0)
    return -1;
  for (i = 0; i < count && i < HAL_LABEL_SLOTS; ++i)
    if (hal_labels[i].screen == screen && hal_labels[i].h > 0 &&
        x >= hal_labels[i].x && x < hal_labels[i].x + hal_labels[i].w &&
        y >= hal_labels[i].y && y < hal_labels[i].y + hal_labels[i].h)
      return i;
  return -1;
}

/* The screens 55110 and 55105 of the saved games. */
typedef struct {
  hal_ui_t *u;
  hal_sin_t s;
} hal_saves_draw_t;

static int hal_saves_use(hal_saves_draw_t *d, unsigned sin_id) {
  return hal_parse_sin(d->u, sin_id, &d->s) < 0 || hal_use_palette(d->u, d->s.pal_id) < 0
      ? -1 : 0;
}

static int hal_saves_screen(void *context) {
  hal_saves_draw_t *d = context;
  if (hal_saves_use(d, 55110) < 0 || hal_ensure_background(d->u, 55110, &d->s) < 0)
    return -1;
  for (int y = 0; y < SCREEN_H; ++y)
    memcpy(d->u->fb16 + y * TEX_W, d->u->bg + y * SCREEN_W, SCREEN_W * 2);
  return hal_draw_sprite(d->u, 56258, 1, 57, 79);
}

static int hal_saves_panel(void *context) {
  hal_saves_draw_t *d = context;
  return hal_saves_use(d, 55105) < 0 ||
         hal_draw_sprite(d->u, d->s.bg_slp, 0, 157, 129) < 0 ? -1 : 0;
}

static int hal_saves_button(void *context, int x, int y, int w, int h, unsigned label,
                            int focused) {
  hal_saves_draw_t *d = context;
  ps2_item_t button = {0};
  button.x = (int16_t)x;
  button.y = (int16_t)y;
  button.w = (int16_t)w;
  button.h = (int16_t)h;
  button.label_id = (uint16_t)label;
  hal_draw_button(d->u, &d->s, &button, focused);
  return 0;
}

/* 37D100, 3830D0 and 23FEA0: a colour is its number written in it. */
static void hal_draw_color_number(hal_ui_t *u, const ps2_item_t *it, int color) {
  static const uint8_t colors[8][3] = {
      {0, 0, 255}, {255, 0, 0}, {0, 255, 0}, {255, 255, 0},
      {0, 255, 255}, {255, 0, 255}, {223, 223, 223}, {255, 130, 1}};
  ps2_surface_t surf = {u->fb16, TEX_W, SCREEN_W, SCREEN_H};
  const char number[2] = {(char)('1' + (color & 7)), '\0'};
  ps2_ui_draw_text_box(&surf, 2, it->x, it->y + (it->h - ps2_ui_font_height(2)) / 2, it->w,
                       ps2_ui_font_height(2), number, PS2_ALIGN_CENTER, 0, 0,
                       rgb565(colors[color & 7]), 0);
}

static void hal_draw_color(hal_ui_t *u, const hal_sin_t *s, const ps2_item_t *it, int color,
                           int focused) {
  ps2_item_t cell = *it;
  cell.label_id = 0;
  cell.label_text = "";
  hal_draw_button(u, s, &cell, focused);
  hal_draw_color_number(u, it, color);
  if (focused)
    for (int x = it->x; x < it->x + it->w; ++x)
      u->fb16[(it->y + 1) * TEX_W + x] =
          u->fb16[(it->y + it->h - 2) * TEX_W + x] = rgb565(s->focus1);
}

/* The screens of dc_net_menu.c. */
static int hal_net_setup_screen(void *context) {
  hal_saves_draw_t *d = context;
  const unsigned sin = screen_sin[DC_SCREEN_GAME_SETTINGS];
  if (hal_saves_use(d, sin) < 0 || hal_ensure_background(d->u, sin, &d->s) < 0)
    return -1;
  for (int y = 0; y < SCREEN_H; ++y)
    memcpy(d->u->fb16 + y * TEX_W, d->u->bg + y * SCREEN_W, SCREEN_W * 2);
  return 0;
}

static int hal_net_button(void *context, int x, int y, int w, int h, const char *text,
                          int focused) {
  hal_saves_draw_t *d = context;
  ps2_item_t button = {0};
  button.x = (int16_t)x;
  button.y = (int16_t)y;
  button.w = (int16_t)w;
  button.h = (int16_t)h;
  button.label_text = text;
  hal_draw_button(d->u, &d->s, &button, focused);
  return 0;
}

static void hal_net_text(void *context, int x, int y, int w, int h, const char *text,
                         int align) {
  hal_saves_draw_t *d = context;
  ps2_surface_t surf = {d->u->fb16, TEX_W, SCREEN_W, SCREEN_H};
  const int wrap = h > 40, title = align == PS2_ALIGN_CENTER;
  ps2_ui_draw_text_box(&surf, wrap ? hal_fit_box(2, w, h, text) : hal_fit(title ? 0 : 2, w, text),
                       x, y, w, h, text, align, 0, wrap, rgb565(d->s.text1),
                       rgb565(d->s.text2));
}

static void hal_net_line(void *context, int font, int x, int y, int w, const char *text,
                         int row) {
  hal_saves_draw_t *d = context;
  ps2_surface_t surf = {d->u->fb16, TEX_W, SCREEN_W, SCREEN_H};
  ps2_ui_draw_text_line(&surf, font, x, y, w, text, row, rgb565(d->s.text1), rgb565(d->s.text2));
}

/* The end of the text up to the cursor, and what fits after it. */
static void hal_net_edit(void *context, int x, int y, int w, int h, const char *text,
                         unsigned cursor, int focused) {
  hal_saves_draw_t *d = context;
  ps2_surface_t surf = {d->u->fb16, TEX_W, SCREEN_W, SCREEN_H};
  char shown[PS2_NET_ORDER_TEXT + 1], before[PS2_NET_ORDER_TEXT + 1];
  const unsigned length = (unsigned)strlen(text);
  unsigned first = 0;
  hal_bevel(d->u, &d->s, x, y, w, h);
  if (length == 0 && !focused) {
    hal_net_text(d, x + 5, y + 2, w - 10, h - 4, ps2_ui_string(10553), PS2_ALIGN_LEFT);
    return;
  }
  if (cursor > length)
    cursor = length;
  for (;; ++first) {
    snprintf(before, sizeof before, "%.*s", (int)(cursor - first), text + first);
    if (first == cursor || ps2_ui_text_width(4, before) <= w - 14)
      break;
  }
  snprintf(shown, sizeof shown, "%s", text + first);
  while (shown[0] != '\0' && ps2_ui_text_width(4, shown) > w - 10)
    shown[strlen(shown) - 1] = '\0';
  ps2_ui_draw_text_box(&surf, 4, x + 5, y + 2, w - 10, h - 4, shown, PS2_ALIGN_LEFT, 0, 0,
                       rgb565(d->s.text1), rgb565(d->s.text2));
  if (focused)
    for (int i = y + 4; i < y + h - 4; ++i)
      d->u->fb16[i * TEX_W + x + 5 + ps2_ui_text_width(4, before)] = rgb565(d->s.focus1);
}

static void hal_net_color(void *context, int x, int y, int w, int h, int color, int focused) {
  hal_saves_draw_t *d = context;
  ps2_item_t cell = {0};
  cell.x = (int16_t)x;
  cell.y = (int16_t)y;
  cell.w = (int16_t)w;
  cell.h = (int16_t)h;
  hal_draw_color(d->u, &d->s, &cell, color, focused);
}

/* 1F9390: the picture of the buttons, 2 with the mark and 0 without. */
static void hal_draw_check(hal_ui_t *u, const hal_sin_t *s, int x, int y, int on) {
  hal_frame_t tile;
  if (hal_frame(hal_blob(u, 1, s->button_slp), on ? 2 : 0, &tile) == 0 && tile.w >= 20 &&
      tile.h >= 20)
    for (int j = 0; j < 20; ++j)
      for (int i = 0; i < 20; ++i)
        u->fb16[(y + j) * TEX_W + x + i] =
            u->lut[tile.px[(j + (tile.h - 20) / 2) * tile.stride + i + (tile.w - 20) / 2]];
  hal_bevel(u, s, x, y, 20, 20);
}

/* 208690: the pane that has the focus is framed. */
static void hal_draw_focus(hal_ui_t *u, const ps2_item_t *it) {
  for (int y = it->y; y < it->y + it->h; ++y)
    for (int x = it->x; x < it->x + it->w; ++x)
      if (y < it->y + 3 || y >= it->y + it->h - 3 || x < it->x + 3 || x >= it->x + it->w - 3)
        u->fb16[y * TEX_W + x] = u->lut[0xfb];
}

static int hal_setting_checked(const hal_ui_t *u, int item) {
  return item == 11 ? u->settings.team_together : item == 12 ? u->settings.all_techs
                                                             : u->settings.lock_teams;
}

/* 37D3F0 and 37ECC0: the settings as they are, each beside its icon. For two
 * the first row is the kind of game; the row of the speed, which here is
 * chosen in the game, has the difficulty, which the original does not say. */
static void hal_draw_settings_pane(hal_ui_t *u, const hal_sin_t *s) {
  static const uint8_t alone[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
  static const uint8_t two[] = {HAL_ICON_MODE, 2, 3, 4, 5, 0, 6, 7, 8, 9, 10};
  static const uint16_t checks[3] = {0x34d1, 0x34d4, 0x34d3};
  const uint8_t *rows = u->settings.people != 0 ? two : alone;
  const uint16_t fg = rgb565(s->text1), shade = rgb565(s->text2);
  ps2_surface_t surf = {u->fb16, TEX_W, SCREEN_W, SCREEN_H};
  for (int i = 0; i < 11; ++i) {
    const int y = 42 + 26 * (i < 9 ? i : 9);
    char text[96];
    int font;
    if (!ps2_menu_setting_shown(u->settings.victory, u->settings.game_mode, rows[i]))
      continue;
    if (rows[i] == HAL_ICON_MODE)
      snprintf(text, sizeof text, "%s", hal_game_mode_text(u->settings.game_mode));
    else
      hal_settings_dialog_text(u, rows[i], text, sizeof text);
    if (hal_draw_sprite(u, 56015, rows[i], 392, y) != 0) {
      fprintf(stderr, "hal: cannot draw settings icon %d\n", rows[i]);
      hal_runtime_error = hal_quit_requested = 1;
      return;
    }
    hal_bevel(u, s, 449, y, 165, 24);
    font = hal_fit(2, 155, text);
    ps2_ui_draw_text_box(&surf, font, 454, y + (24 - ps2_ui_font_height(font)) / 2, 155,
                         ps2_ui_font_height(font), text, PS2_ALIGN_LEFT, 0, 0, fg, shade);
  }
  for (int i = 0; i < 3; ++i) {
    const char *text = ps2_ui_string(checks[i]);
    const int font = hal_fit(2, 167, text), y = 330 + 20 * i;
    ps2_ui_draw_text_box(&surf, font, 405, y + (20 - ps2_ui_font_height(font)) / 2, 182,
                         ps2_ui_font_height(font), text, PS2_ALIGN_LEFT, 0, 0, fg, shade);
    hal_draw_check(u, s, 592, y, hal_setting_checked(u, 11 + i));
  }
}

static void hal_net_summary(void *context, const ps2_rms_config_t *setup) {
  hal_saves_draw_t *d = context;
  const ps2_rms_config_t kept = d->u->settings;
  d->u->settings = *setup;
  hal_draw_settings_pane(d->u, &d->s);
  d->u->settings = kept;
}

static int hal_compose_net(hal_ui_t *u) {
  hal_saves_draw_t d = {.u = u};
  const dc_net_menu_draw_t draw = {
      &d, {u->fb16, TEX_W, SCREEN_W, SCREEN_H}, hal_saves_screen, hal_net_setup_screen,
      hal_saves_panel, hal_net_button, hal_net_text, hal_net_line, hal_net_edit, hal_net_color,
      hal_net_summary, hal_civ_text, hal_game_mode_text, hal_map_text};
  if (dc_net_menu_draw(&hal_net->menu, &draw) < 0)
    return -1;
  if (hal_net->writing && hal_compose_keyboard(u) < 0)
    hal_net->writing = 0;
  return 0;
}

#ifdef _arch_dreamcast
static unsigned hal_net_reason(void *context, int way) {
  hal_net_t *net = context;
  if (way == DC_NET_WAY_CABLE)
    return net->cable.no_memory ? DC_NET_MENU_NO_MEMORY : 9617;
  if (way == DC_NET_WAY_MODEM) {
    const unsigned status = dc_net_modem_status(&net->modem);
    return DC_NET_MENU_MODEM + (status < PS2_NET_MODEM_NO_MODEM ? PS2_NET_MODEM_DROPPED : status);
  }
  switch (dc_net_lan_status(&net->lan, NULL)) {
  case DC_NET_LAN_NO_ADAPTER: return 9618;
  case DC_NET_LAN_NO_MEMORY: return DC_NET_MENU_NO_MEMORY;
  default: return 9617;
  }
}

static void hal_net_dial(void *context, const char *number) {
  hal_net_t *net = context;
  snprintf(net->modem.number, sizeof net->modem.number, "%s", number);
  if (number[0] != '\0')
    snprintf(hal_net_number, sizeof hal_net_number, "%s", number);
}

static ps2_net_modem_status_t hal_net_doing(void *context) {
  return dc_net_modem_status(&((hal_net_t *)context)->modem);
}

extern int main(void);
extern void arch_main(void);
extern const uint8_t irq_save_regs[];
extern const char _tdata_start;

/* The same disc and the same program, or the two worlds would part. */
static ps2_net_prints_t hal_net_prints(hal_ui_t *u) {
  ps2_net_prints_t prints = {0};
  FILE *elf = fopen("/cd/AGE2.ELF", "rb");
  uint8_t *start = malloc(65536);
  prints.data = ps2_net_crc(0, (const uint8_t *)u->resources, sizeof u->resources);
  if (elf != NULL && start != NULL)
    prints.elf = ps2_net_crc(0, start, fread(start, 1, 65536, elf));
  if (elf != NULL)
    fclose(elf);
  free(start);
  /* This program and its constants. Not all of .text: KOS writes the stack and
   * the context of the interrupts in its own part, before main and after
   * arch_main or the 4 KB before irq_save_regs, whichever the linker puts
   * first, and those are not the same in two consoles. */
  uintptr_t end = (uintptr_t)irq_save_regs - 4096;
  if ((uintptr_t)irq_save_regs < (uintptr_t)main || end > (uintptr_t)arch_main)
    end = (uintptr_t)arch_main;
  if ((uintptr_t)main < end)
    prints.program = ps2_net_crc(0, (const uint8_t *)(uintptr_t)main,
                                 end - (uintptr_t)main);
  if (&_etext < &_tdata_start)
    prints.program = ps2_net_crc(prints.program, (const uint8_t *)&_etext,
                                 (size_t)(&_tdata_start - &_etext));
  return prints;
}
#endif

/* The second row of the first menu (2587C0). */
static void hal_net_open(hal_ui_t *u) {
#ifdef _arch_dreamcast
  dc_net_menu_links_t links = {.reason = hal_net_reason, .dial = hal_net_dial,
                               .doing = hal_net_doing, .number = hal_net_number,
                               .card = !hal_player_ready ? NULL :
                                       hal_player_index < 0 ? "VMU" : hal_player_saved_name};
  const uint32_t seed = (uint32_t)time(NULL) * 2654435761u ^ (uint32_t)timer_us_gettime64();
  const ps2_rms_config_t kept = u->settings;
  const ps2_net_prints_t prints = hal_net_prints(u);
  hal_net_release();
  if (prints.elf == 0 || (hal_net = calloc(1, sizeof *hal_net)) == NULL) {
    fprintf(stderr, "hal: no memory for the game of two\n");
    u->popup = dc_net_menu_text(DC_NET_MENU_NO_MEMORY);
    u->popup_x = SCREEN_W / 3;
    u->popup_y = SCREEN_H / 2;
    return;
  }
  links.context = hal_net;
  links.link[DC_NET_WAY_LAN] = dc_net_lan_link(&hal_net->lan);
  links.link[DC_NET_WAY_CABLE] = dc_net_cable_link(&hal_net->cable);
  links.link[DC_NET_WAY_MODEM] = dc_net_modem_link(&hal_net->modem);
  hal_net_settings_init(u);
  dc_net_menu_fix_setup(&u->settings);
  dc_net_menu_open(&hal_net->menu, &hal_net->game, &links, &prints,
                   hal_player_ready ? hal_player.name : "", &u->settings, seed,
                   (uint32_t)hal_now_ms());
  u->settings = kept;
#else
  (void)u;
#endif
}

/* The other half of the game that the host goes on with. */
static int hal_net_find_half(const ps2_net_saved_t *saved) {
  const dc_saves_io_t *io = hal_saves_io();
  char (*names)[DC_SAVES_NAME] = malloc(DC_SAVES_LIMIT * sizeof *names);
  int *blocks = malloc(DC_SAVES_LIMIT * sizeof *blocks), count = 0, found = 0;
  uint8_t head[DC_SAVES_HEAD];
  if (io != NULL && names != NULL && blocks != NULL)
    count = io->list(io->context, names, blocks, DC_SAVES_LIMIT);
  for (int i = 0; i < count && !found; ++i) {
    ps2_live_save_info_t info;
    dc_saves_net_t net;
    size_t size;
    if (io->head(io->context, names[i], head, &size) < 0 ||
        ps2_live_save_peek(head, size, &info) < 0)
      continue;
    net = dc_saves_net(&info);
    if (net.id != saved->id || net.turn != saved->turn || net.sum != saved->sum ||
        net.player != PS2_NET_GUEST)
      continue;
    free(hal_load_data);
    hal_load_data = NULL;
    found = io->read(io->context, names[i], &hal_load_data, &hal_load_size) == 0 &&
            ps2_live_save_check(hal_load_data, hal_load_size, NULL) == 0;
    if (!found) {
      free(hal_load_data);
      hal_load_data = NULL;
    }
  }
  free(names);
  free(blocks);
  return found;
}

/* The saved game that the host chose for the two. */
static void hal_net_saved(hal_ui_t *u) {
  dc_saves_t *saves = u->saves;
  const dc_saves_net_t net = dc_saves_net(&saves->info);
  const ps2_net_saved_t mark = {net.id, net.turn, net.sum};
  const int good = net.id != 0 && net.player == PS2_NET_HOST && saves->info.campaign < 0;
  free(hal_load_data);
  hal_load_data = NULL;
  if (good) {
    hal_load_data = saves->data;
    hal_load_size = saves->size;
    saves->data = NULL;
  }
  dc_net_menu_restore(&hal_net->menu, good ? &saves->info.rms : NULL, good ? &mark : NULL);
  hal_saves_close(u);
}

/* The settings go back to the setup that both see. */
static void hal_net_settings_done(hal_ui_t *u, int take) {
  hal_net->settings = 0;
  u->screen = DC_SCREEN_MAIN;
  u->selected = 1;
  if (take) {
    dc_net_menu_fix_setup(&u->settings);
    dc_net_menu_set_setup(&hal_net->menu, &u->settings);
  }
}

static void hal_net_play(hal_ui_t *u) {
  if (hal_net->game.saved.id == 0) {
    free(hal_load_data);
    hal_load_data = NULL;
  }
  if (u->saves != NULL)
    hal_saves_close(u);
  ps2_campaign_session_release(u->session);
  hal_drop_menu_cache(u);
  u->session = ps2_net_game_session(&hal_net->game, u->los_tables, u->session_status,
                                    sizeof u->session_status);
  if (u->session == NULL || u->session->world == NULL) {
    fprintf(stderr, "hal: the map for two could not be made: %s\n", u->session_status);
    ps2_campaign_session_release(u->session);
    u->session = NULL;
    dc_net_menu_fail(&hal_net->menu, DC_NET_MENU_NO_MEMORY);
    return;
  }
  u->session_settings = hal_net->game.setup;
  hal_describe_game(u->session, &u->session_settings);
  u->screen = DC_SCREEN_MAIN;
  u->selected = 1;
  u->request = DC_REQUEST_PLAY_SCENARIO;
  hal_quit_requested = 1;
}

/* What the screens of the game of two ask for. 1 when there is another. */
static int hal_net_answer(hal_ui_t *u) {
  const dc_net_menu_result_t result = hal_net->menu.result;
  hal_net->menu.result = DC_NET_MENU_STAY;
  if (hal_net->settings && hal_net->menu.step != DC_NET_MENU_SETUP)
    hal_net_settings_done(u, 0); /* it ended meanwhile */
  switch (result) {
  case DC_NET_MENU_CLOSED:
    hal_net_settings_keep(&hal_net->menu);
    hal_net_release();
    return 1;
  case DC_NET_MENU_SETTINGS:
    u->settings = u->dialog_settings_snapshot = hal_net->game.setup;
    ps2_menu_set_dialog(u->settings.victory, u->settings.game_mode);
    hal_net->settings = 1;
    u->screen = DC_SCREEN_SETTINGS_DIALOG;
    u->selected = ps2_menu_default_focus(u->screen);
    return 1;
  case DC_NET_MENU_WRITE:
    if (hal_keyboard_connected())
      return 1; /* its keys write already */
    hal_net->writing = 1;
    u->keyboard_page = u->keyboard_case = u->keyboard_accents = 0;
    u->keyboard_accent = 0;
    u->keyboard_column = 2;
    u->keyboard_row = 1;
    return 1;
  case DC_NET_MENU_SAVED:
    if (!hal_saves_open(u, hal_saves_io(), 0))
      dc_net_menu_restore(&hal_net->menu, NULL, NULL);
    return 1;
  case DC_NET_MENU_HALF:
    dc_net_menu_half(&hal_net->menu, hal_net_find_half(&hal_net->game.saved));
    return 1;
  case DC_NET_MENU_RESET: {
    ps2_rms_config_t first = hal_net_settings_reset(u, &hal_net->game.setup);
    dc_net_menu_fix_setup(&first);
    dc_net_menu_set_setup(&hal_net->menu, &first);
    return 1;
  }
  case DC_NET_MENU_SAVE:
    hal_net_settings_keep(&hal_net->menu);
    if (hal_player_store() < 0)
      dc_net_menu_tell(&hal_net->menu, hal_profiles_state == 0 ? 50112 : 50118);
    return 1;
  case DC_NET_MENU_PLAY:
    hal_net_settings_keep(&hal_net->menu);
    hal_net_play(u);
    return 1;
  default:
    return 0;
  }
}

static int hal_net_update(hal_ui_t *u) {
  const int changed = dc_net_menu_update(&hal_net->menu, (uint32_t)hal_now_ms());
  if (!dc_net_menu_writes(&hal_net->menu))
    hal_net->writing = 0;
  return hal_net_answer(u) | changed;
}

/* 377F70 with 33A5D0: one more key of the message, of the screen or of a real
 * keyboard. */
static int hal_net_key(hal_ui_t *u, int code, int virtual_key) {
  dc_net_menu_t *m = &hal_net->menu;
  unsigned cue = 0x40fe;
  if (code <= 0 || !dc_net_menu_writes(m))
    return 0;
  if (code == 0x10) {
    if (!hal_net->writing)
      dc_net_menu_stop_writing(m);
    hal_net->writing = 0;
    cue = 0x401e;
  } else if (code == 0x0d) {
    dc_net_menu_send(m);
    hal_net->writing = 0;
  } else
    cue = hal_text_key(u, m->text, &m->cursor, PS2_NET_ORDER_TEXT, code, virtual_key);
  if (cue != 0 && hal_audio_ready)
    (void)ps2_audio_play(cue, 64, 127, hal_options.sound_volume);
  return cue != 0;
}

static int hal_net_keyboard_input(hal_ui_t *u, int dir, int accept, int back) {
  if (back)
    return hal_keyboard_back(u) || hal_net_key(u, 8, 1);
  if (dir >= 0)
    return hal_keyboard_move(u, dir);
  return accept ? hal_keyboard_type(u) : 0;
}

static int hal_compose_saves(hal_ui_t *u) {
  hal_saves_draw_t d = {.u = u};
  const dc_saves_draw_t draw = {&d, {u->fb16, TEX_W, SCREEN_W, SCREEN_H}, hal_saves_screen,
                                hal_saves_panel, hal_saves_button};
  return dc_saves_draw(u->saves, &draw);
}

static void hal_hotkeys_open(hal_ui_t *u, int keyboard) { /* 1DA1350 */
  u->hotkeys = malloc(sizeof *u->hotkeys);
  if (u->hotkeys == NULL) {
    fprintf(stderr, "hal: no memory for the hotkeys\n");
    return;
  }
  dc_hotkeys_open(u->hotkeys, dc_hotkeys_current(), keyboard);
  u->keyboard_old = 1;
}

static void hal_hotkeys_close(hal_ui_t *u) {
  static const unsigned pictures[] = {DC_HOTKEYS_SCREEN, DC_HOTKEYS_DIALOG, DC_HOTKEYS_TILE};
  free(u->hotkeys);
  u->hotkeys = NULL;
  for (int i = 0; i < HAL_MAX_BLOBS; ++i)
    for (int k = 0; k < 3; ++k)
      if (u->blobs[i].data != NULL && u->blobs[i].key == (pictures[k] | 0x80000000u)) {
        free(u->blobs[i].data);
        memset(&u->blobs[i], 0, sizeof u->blobs[i]);
      }
}

static int hal_compose_hotkeys(hal_ui_t *u) {
  static const unsigned pictures[] = {DC_HOTKEYS_SCREEN, DC_HOTKEYS_DIALOG, DC_HOTKEYS_TILE};
  uint16_t colors[256];
  const hal_blob_t *b = hal_blob(u, 0, DC_HOTKEYS_PALETTE), *p[3];
  dc_hotkeys_draw_t draw = {.surface = {u->fb16, TEX_W, SCREEN_W, SCREEN_H}, .colors = colors};
  if (b == NULL || hal_palette(b->data, b->size, colors) != 0)
    return -1;
  for (int i = 0; i < 3; ++i)
    if ((p[i] = hal_blob(u, 1, pictures[i])) == NULL)
      return -1;
  draw.screen = p[0]->data;
  draw.screen_size = p[0]->size;
  draw.dialog = p[1]->data;
  draw.dialog_size = p[1]->size;
  draw.tile = p[2]->data;
  draw.tile_size = p[2]->size;
  return dc_hotkeys_draw(u->hotkeys, &draw);
}

enum { HAL_BRIEFING_ROWS = 9 };

static int hal_briefing_pages(const char *text) {
  const int font = hal_fit_box(2, 324, 143, text);
  const int lines = ps2_ui_text_lines(font, 324, text);
  return lines * ps2_ui_font_height(font) <= 143
             ? 1 : (lines + HAL_BRIEFING_ROWS - 1) / HAL_BRIEFING_ROWS;
}

/* 1 when there was another page of the selected campaign's text to turn to. */
static int hal_briefing_turn(hal_ui_t *u) {
  ps2_item_t it;
  int pages;
  if (u->screen != DC_SCREEN_CAMPAIGNS || u->status[0] != '\0' ||
      ps2_menu_item(u->screen, u->selected, &it) != 0 || it.kind == PS2_ITEM_BUTTON)
    return 0;
  pages = hal_briefing_pages(ps2_ui_string(it.help_id));
  if (pages < 2)
    return 0;
  u->briefing_page = (u->briefing_page + 1) % pages;
  return 1;
}

static void hal_compose(hal_ui_t *u) {
  hal_sin_t s;
  ps2_surface_t surf;
  ps2_item_t it;
  unsigned sin_id = screen_sin[u->screen];
  int i, count = ps2_menu_count(u->screen);
  int c = ps2_menu_campaign_number(u->screen);
  uint16_t fg, shade;
  if (u->saves != NULL) {
    if (hal_compose_saves(u) < 0) {
      fprintf(stderr, "hal: cannot compose the saved games screen\n");
      hal_runtime_error = hal_quit_requested = 1;
    }
    return;
  }
  if (hal_net != NULL && !hal_net->settings) {
    if (hal_compose_net(u) < 0) {
      fprintf(stderr, "hal: cannot compose the multiplayer screens\n");
      hal_runtime_error = hal_quit_requested = 1;
    }
    return;
  }
  if (u->tree != NULL) {
    if (hal_compose_tree(u) < 0) {
      fprintf(stderr, "hal: cannot compose the technology tree\n");
      hal_runtime_error = hal_quit_requested = 1;
    }
    return;
  }
  if (u->screen == DC_SCREEN_PLAYER_SELECT) {
    if (hal_compose_player(u) < 0) {
      fprintf(stderr, "hal: cannot compose original player selector\n");
      hal_runtime_error = hal_quit_requested = 1;
    }
    return;
  }
  if (u->hotkeys != NULL && u->hotkeys->dialog != DC_HOTKEYS_NO_KEYBOARD) {
    if (hal_compose_hotkeys(u) < 0) {
      fprintf(stderr, "hal: cannot compose the Hotkeys screen\n");
      hal_runtime_error = hal_quit_requested = 1;
    }
    return;
  }
  if (u->screen == DC_SCREEN_ASPECT) {
    if ((u->card != NULL ? hal_compose_card(u) : hal_compose_aspect(u)) < 0) {
      fprintf(stderr, "hal: cannot compose display aspect menu\n");
      hal_runtime_error = hal_quit_requested = 1;
    }
    return;
  }
  if (u->screen == DC_SCREEN_KONAMI) {
    if (hal_compose_logo(u) < 0) {
      fprintf(stderr, "hal: cannot compose original Konami screen\n");
      hal_runtime_error = hal_quit_requested = 1;
    }
    return;
  }
  if (u->screen == DC_SCREEN_CREDITS) {
    if (hal_credits_compose(u, u->ending_time) < 0) {
      fprintf(stderr, "hal: cannot compose original credits\n");
      hal_runtime_error = hal_quit_requested = 1;
    }
    return;
  }
  if (u->screen == DC_SCREEN_CAMPAIGN_END) {
    if (hal_multimedia_compose(u) < 0) {
      fprintf(stderr, "hal: cannot compose original campaign epilogue\n");
      hal_runtime_error = hal_quit_requested = 1;
    }
    return;
  }
  if (u->screen == DC_SCREEN_LANGUAGE) {
    if (hal_compose_language(u) < 0) {
      fprintf(stderr, "hal: cannot compose original language menu\n");
      hal_runtime_error = 1;
      hal_quit_requested = 1;
    }
    return;
  }
  if (u->screen == DC_SCREEN_TITLE) {
    if (hal_compose_title(u) < 0) {
      fprintf(stderr, "hal: cannot compose original title screen\n");
      hal_runtime_error = hal_quit_requested = 1;
    }
    return;
  }
  if (hal_parse_sin(u, sin_id, &s) != 0 || hal_use_palette(u, s.pal_id) != 0 ||
      hal_ensure_background(u, sin_id, &s) != 0) {
    fprintf(stderr, "hal: cannot load .sin %u\n", sin_id);
    hal_runtime_error = 1;
    hal_quit_requested = 1;
    return;
  }
  for (i = 0; i < SCREEN_H; ++i)
    memcpy(u->fb16 + i * TEX_W, u->bg + i * SCREEN_W,
           SCREEN_W * sizeof(uint16_t));
  surf.pixels = u->fb16;
  surf.stride = TEX_W;
  surf.width = SCREEN_W;
  surf.height = SCREEN_H;
  fg = rgb565(s.text1);
  shade = rgb565(s.text2);

  if (u->history != NULL) {
    const hal_blob_t *bars = hal_blob(u, 1, DC_HISTORY_BARS);
    const dc_history_draw_t draw = {surf, u->lut, bars == NULL ? NULL : bars->data,
                                    bars == NULL ? 0 : bars->size};
    if (dc_history_draw(u->history, &draw) < 0) {
      fprintf(stderr, "hal: cannot compose the History screen\n");
      hal_runtime_error = hal_quit_requested = 1;
      return;
    }
    memset(&it, 0, sizeof it);
    it.x = DC_HISTORY_BUTTON_X;
    it.y = DC_HISTORY_BUTTON_Y;
    it.w = DC_HISTORY_BUTTON_W;
    it.h = DC_HISTORY_BUTTON_H;
    it.label_id = DC_HISTORY_BUTTON_TEXT;
    hal_draw_button(u, &s, &it, u->history->focus == DC_HISTORY_BUTTON);
  } else if (u->port_credits != NULL) {
    const hal_blob_t *bars = hal_blob(u, 1, DC_CREDITS_BARS);
    dc_credits_draw_t draw = {.surface = surf, .back = u->bg, .back_stride = SCREEN_W,
                              .text = {fg, shade}, .bar_colors = u->port_credits->bar_colors,
                              .bars = bars == NULL ? NULL : bars->data,
                              .bars_size = bars == NULL ? 0 : bars->size};
    for (i = 0; i < 6; ++i)
      draw.bevel[i] = u->lut[s.bevel[i]];
    if (dc_credits_draw(&u->port_credits->page, &draw) < 0) {
      fprintf(stderr, "hal: cannot compose the credits of the port\n");
      hal_runtime_error = hal_quit_requested = 1;
      return;
    }
    memset(&it, 0, sizeof it);
    it.x = DC_CREDITS_BUTTON_X;
    it.y = DC_CREDITS_BUTTON_Y;
    it.w = DC_CREDITS_BUTTON_W;
    it.h = DC_CREDITS_BUTTON_H;
    it.label_id = DC_CREDITS_BUTTON_TEXT;
    hal_draw_button(u, &s, &it, 1);
  } else if (u->notice != NULL) {
    dc_credits_draw_t draw = {.surface = surf, .back = u->bg, .back_stride = SCREEN_W,
                              .text = {fg, shade}};
    for (i = 0; i < 6; ++i)
      draw.bevel[i] = u->lut[s.bevel[i]];
    dc_notice_draw(u->notice, &draw);
  } else if (ps2_menu_is_main(u->screen)) {
    const char *help = u->status;
    unsigned title = ps2_menu_list_title(u->screen);
    /* Pictures highlight with the root list row they are linked to (+0x2F8). */
    for (i = 0; i < PS2_MAIN_PICTURES; ++i) {
      const ps2_picture_t *p = &ps2_main_pictures[i];
      int focus = u->screen == DC_SCREEN_MAIN && u->selected == i;
      hal_draw_sprite(u, HAL_MAIN_PICTURE_SLP, focus ? p->focus_frame : p->frame,
                      p->x, p->y);
    }
    for (i = 0; i < count; ++i)
      if (ps2_menu_item(u->screen, i, &it) == 0)
        hal_draw_button(u, &s, &it, i == u->selected);
    if (title != 0)
      ps2_ui_draw_text_box(&surf, 2, 382, 16, 193, 24, ps2_ui_string(title),
                           PS2_ALIGN_CENTER, 0, 0, fg, shade);
    /* 00256800 field +0x8B4: active player name (00185000), refreshed by
     * 002580B0, with the same 001FC160 style as the list title. */
    if (hal_player_ready)
      ps2_ui_draw_text_box(&surf, hal_fit(2, 193, hal_player.name), 382, 38, 193, 24, hal_player.name,
                           PS2_ALIGN_CENTER, 0, 0, fg, shade);
    if (help[0] == '\0' && ps2_menu_item(u->screen, u->selected, &it) == 0 &&
        it.help_id != 0)
      help = it.help_id == 31001 ? dc_net_menu_help() : ps2_ui_string(it.help_id);
    ps2_ui_draw_text_box(&surf, 2, 83, 358, 518, 76, help, PS2_ALIGN_LEFT, 0, 1,
                         fg, shade);
  } else if (u->screen == DC_SCREEN_GAME_SETTINGS) {
    const char *help = u->status[0] != '\0' ? u->status : hal_popup_text(u, u->selected);
    ps2_ui_draw_text_box(&surf, 0, 188, 10, 264, 30, hal_game_mode_text(u->settings.game_mode),
                         PS2_ALIGN_CENTER, 0, 0, fg, shade);
    { /* 3752D0 sets the letters of the last two closer: here each makes room for the next */
      const char *player = ps2_ui_language() == 4 ? "Jug." : ps2_ui_string(0x25ae);
      const char *civ = ps2_ui_string(0x25d1);
      /* centred over its colours; the Spanish word leaves no room for the one before */
      const int w = ps2_ui_text_width(4, player), left = 301 - w / 2;
      const int font = hal_fit(2, left - 170, civ);
      ps2_ui_draw_text_box(&surf, 2, 33, 47, 125, 20, ps2_ui_string(0x25d0), PS2_ALIGN_LEFT, 0, 0,
                           fg, shade);
      ps2_ui_draw_text_box(&surf, font, 163, font == 2 ? 47 : 49, left - 164, 20, civ,
                           PS2_ALIGN_LEFT, 0, 0, fg, shade);
      ps2_ui_draw_text_box(&surf, 4, left, 49, w + 2, 16, player, PS2_ALIGN_LEFT, 0, 0, fg,
                           shade);
      ps2_ui_draw_text_box(&surf, 4, 331, 49, 55, 16, ps2_ui_string(0x25af), PS2_ALIGN_CENTER, 0,
                           0, fg, shade);
    }
    for (i = 0; i < u->settings.player_count && i < 4; ++i) { /* 37BAE0 */
      const int y = 72 + 27 * i + (i > 0 ? 5 : 0), team = u->settings.player_team[i];
      const char *name = i > 0 ? ps2_ui_string(0x25d3)
                         : hal_player.name[0] != '\0' ? hal_player.name : ps2_ui_string(0x25b3);
      const char *civ = hal_civ_text(*hal_slot_civ(u, i));
      const char number[2] = {(char)(team == 0 ? '-' : '0' + team), '\0'};
      const ps2_item_t color = {.x = 291, .y = (int16_t)(y + 2), .w = 20, .h = 20};
      char shown[64]; /* a wide name in two lines, or cut by its place as in the original */
      const int wide = ps2_ui_text_width(4, name) > 121;
      char *rest = NULL;
      snprintf(shown, sizeof shown, "%s", name);
      if (wide && (rest = strchr(shown, ' ')) != NULL) {
        *rest = '\0';
        if (ps2_ui_text_width(4, shown) > 121 || ps2_ui_text_width(4, rest + 1) > 121)
          *rest = ' ', rest = NULL;
        else
          *rest = '\n';
      }
      while (wide && rest == NULL && ps2_ui_text_width(4, shown) > 121)
        shown[strlen(shown) - 1] = '\0';
      ps2_ui_draw_text_box(&surf, wide ? 4 : hal_fit(2, 121, shown), 33,
                           rest != NULL ? y - 1 : y + 2, 121, rest != NULL ? 30 : 22, shown,
                           PS2_ALIGN_LEFT, 0, rest != NULL, fg, shade);
      ps2_ui_draw_text_box(&surf, hal_fit(2, 115, civ), 166, y + 2, 115, 22, civ,
                           PS2_ALIGN_LEFT, 0, 0, fg, shade);
      if (i == 0)
        hal_draw_color_number(u, &color, u->settings.player_color[0]);
      ps2_ui_draw_text_box(&surf, 2, 349, y + 2, 20, 20, number, PS2_ALIGN_CENTER, 0, 0, fg,
                           shade);
    }
    hal_draw_settings_pane(u, &s);
    if (help != NULL)
      ps2_ui_draw_text_box(&surf, hal_fit_box(2, 338, 158, help), 33, 211, 338, 158,
                           help, PS2_ALIGN_LEFT, 0, 1, fg, shade);
    for (i = 8; i < count; ++i)
      if (ps2_menu_item(u->screen, i, &it) == 0)
        hal_draw_button(u, &s, &it, i == u->selected);
    if ((u->selected == 1 || u->selected == 4) &&
        ps2_menu_item(u->screen, u->selected, &it) == 0)
      hal_draw_focus(u, &it);
  } else if (u->screen == DC_SCREEN_SETTINGS_DIALOG) {
    ps2_ui_draw_text_box(&surf, hal_fit(0, 212, ps2_ui_string(0x25b1)), 214,
                         14 + (20 - ps2_ui_font_height(hal_fit(0, 212, ps2_ui_string(0x25b1)))) / 2,
                         212, 32,
                         ps2_ui_string(0x25b1),
                         PS2_ALIGN_CENTER, 0, 0, fg, shade);
    for (i = 0; i < count; ++i) {
      char value[96];
      if (ps2_menu_item(u->screen, i, &it) != 0)
        continue;
      if (i >= 14) {
        hal_draw_button(u, &s, &it, i == u->selected);
        continue;
      }
      if (it.w == 0 || it.h == 0)
        continue;
      if (i < 11) {
        hal_settings_dialog_text(u, i, value, sizeof(value));
        if (hal_draw_sprite(u, 56015, i, 80, it.y + 1) != 0) {
          fprintf(stderr, "hal: cannot draw settings icon %d\n", i);
          hal_runtime_error = 1;
          hal_quit_requested = 1;
          return;
        }
        const char *label = ps2_ui_string(it.label_id);
        const int label_w = ps2_ui_text_width(2, label);
        ps2_ui_draw_text_box(&surf, hal_fit(2, 178, label),
                             label_w <= 178 ? 313 - label_w : 137, /* 384DE0: to the right */
                             it.y + 2, 178, 22,
                             label, PS2_ALIGN_LEFT, 0, 0,
                             fg, shade);
        it.label_id = 0;
        it.label_text = value;
        hal_draw_button(u, &s, &it, i == u->selected);
      } else { /* 384F60 */
        const char *label = ps2_ui_string(it.label_id);
        const int font = hal_fit(2, 183, label);
        ps2_ui_draw_text_box(&surf, font, it.x + 5,
                             it.y + (it.h - ps2_ui_font_height(font)) / 2, 183,
                             ps2_ui_font_height(font), label, PS2_ALIGN_LEFT, 0, 0,
                             i == u->selected ? rgb565(s.focus1) : fg,
                             i == u->selected ? rgb565(s.focus2) : shade);
        hal_draw_check(u, &s, it.x + 0xC0, it.y + 1, hal_setting_checked(u, i));
      }
    }
  } else if (u->screen == DC_SCREEN_CIV_DIALOG) {
    static const struct {
      unsigned id;
      int x, w;
    } headers[] = {{0x25d0, 90, 126}, {0x25d1, 245, 121},
                   {0x25ae, 391, 90}, {0x25af, 488, 72}};
    ps2_item_t cell;
    ps2_ui_draw_text_box(&surf, hal_fit(0, 212, ps2_ui_string(0x25b2)), 214,
                         14 + (20 - ps2_ui_font_height(hal_fit(0, 212, ps2_ui_string(0x25b2)))) / 2,
                         212, 32,
                         ps2_ui_string(0x25b2),
                         PS2_ALIGN_CENTER, 0, 0, fg, shade);
    for (i = 0; i < 4; ++i)
      ps2_ui_draw_text_box(&surf, 2, headers[i].x, 94, headers[i].w, 18,
                           ps2_ui_string(headers[i].id), PS2_ALIGN_LEFT, 0, 0,
                           fg, shade);
    for (i = 0; i < 4; ++i) {
      int y = 139 + 33 * i;
      const char *name = i == 0   ? ps2_ui_string(0x25b3)
                         : i < u->settings.player_count
                             ? ps2_ui_string(0x25d3)
                             : ps2_ui_string(0x25d4);
      ps2_ui_draw_text_box(&surf, 2, 90, y + 2, 145, 22, name, PS2_ALIGN_LEFT,
                           0, 0, fg, shade);
    }
    for (i = 0; i < count; ++i) {
      char value[24];
      if (ps2_menu_item(u->screen, i, &it) != 0 || it.w == 0 || it.h == 0)
        continue;
      cell = it;
      if (i < 4) {
        cell.label_id = 0;
        cell.label_text = hal_civ_text(*hal_slot_civ(u, i));
      } else if (i < 8) {
        hal_draw_color(u, &s, &it, u->settings.player_color[i - 4], i == u->selected);
        continue;
      } else if (i < 12) {
        int team = u->settings.player_team[i - 8];
        if (team == 0)
          snprintf(value, sizeof(value), "-");
        else
          snprintf(value, sizeof(value), "%d", team);
        cell.label_id = 0;
        cell.label_text = value;
      } else if (i == 12) {
        if (hal_draw_sprite(u, 56005, 0, it.x, it.y) != 0) {
          fprintf(stderr, "hal: cannot draw technology tree icon\n");
          hal_runtime_error = 1;
          hal_quit_requested = 1;
          return;
        }
        if (i == u->selected)
          hal_bevel(u, &s, it.x, it.y, it.w, it.h);
        continue;
      }
      hal_draw_button(u, &s, &cell, i == u->selected);
    }
  } else if (u->screen == DC_SCREEN_ACHIEVEMENTS) {
    if (hal_compose_achievements(u, &s, &surf) != 0) {
      fprintf(stderr, "hal: cannot draw original Achievements sprites\n");
      hal_runtime_error = 1;
      hal_quit_requested = 1;
    } else if (u->ach_help)
      hal_ach_draw_help(u, &s, &surf);
  } else if (dc_instructions_is_page(u->screen)) {
    hal_compose_instructions(u, &s);
  } else if (u->screen == DC_SCREEN_OPTIONS && u->place.active) {
    hal_compose_place(u, &s);
  } else if (u->screen == DC_SCREEN_OPTIONS) {
    ps2_ui_draw_text_box(&surf, 0, 170, 34, 300, 24, ps2_ui_string(9274),
                         PS2_ALIGN_CENTER, 0, 0, fg, shade);
    for (i = 0; i < count; ++i) {
      char text[96];
      if (ps2_menu_item(u->screen, i, &it) != 0)
        continue;
      if (i > 1 && i < count - 1) { /* after Instructions (9543) and Hotkeys */
        hal_options_text(hal_option_of(i), text, sizeof(text));
        it.label_id = 0;
        it.label_text = text;
      }
      hal_draw_button(u, &s, &it, i == u->selected);
    }
    if (u->selected >= 0 && u->selected < count &&
        ps2_menu_item(u->screen, u->selected, &it) == 0 &&
        (it.help_id != 0 || u->selected == count - 2))
    {
      const char *help = u->selected == count - 2
                             ? dc_video_text(DC_VIDEO_TEXT_HELP, ps2_ui_language())
                             : u->selected == 0
                             /* 31154 names the DUALSHOCK 2 */
                             ? ps2_menu_instruction_text(DC_INSTR_OPTIONS_HELP)
                             : ps2_ui_string(it.help_id);
      ps2_ui_draw_text_box(&surf, hal_fit_box(2, 472, 58, help), 84, 316, 472, 58,
                           help, PS2_ALIGN_CENTER, 0, 1, fg, shade);
    }
    if (u->hotkeys != NULL && hal_compose_hotkeys(u) < 0) {
      fprintf(stderr, "hal: cannot compose the message of the hotkeys\n");
      hal_runtime_error = hal_quit_requested = 1;
    }
  } else if (u->screen == DC_SCREEN_CAMPAIGNS) {
    const char *desc = u->status;
    ps2_ui_draw_text_box(&surf, 0, 199, 20, 242, 22, ps2_ui_string(11242),
                         PS2_ALIGN_CENTER, 1, 0, fg, shade);
    for (i = 0; i < count; ++i) {
      if (ps2_menu_item(u->screen, i, &it) != 0)
        continue;
      if (it.kind == PS2_ITEM_BUTTON) {
        hal_draw_button(u, &s, &it, i == u->selected);
        continue;
      }
      /* func_00255180 hover: frame 0x650 + 1 (func_002E8040). */
      hal_draw_sprite(u, s.bg_slp, i == u->selected ? it.focus_frame : it.frame, it.x, it.y);
      /* create_text(font 2, 0, 0, 0): single line unless the label rect
       * holds two lines (approximation of the text panel layout). */
      hal_note_label(u, i, &it,
          ps2_ui_draw_text_box(&surf, 2, it.label[0], it.label[1], it.label[2],
                               it.label[3], hal_item_text(&it), PS2_ALIGN_LEFT, 0,
                               it.label[3] >= 2 * ps2_ui_font_height(2), fg,
                               shade));
      if (i == u->selected && desc[0] == '\0')
        desc = ps2_ui_string(it.help_id);
    }
    if (desc[0] == '\0')
      desc = ps2_ui_string(36170);
    hal_bevel(u, &s, 44, 232, 336, 151);
    /* The original opens this text with its help button and scrolls it. Here
     * it is always open, in a smaller font if it does not fit, and Y or a
     * click on it turns the page. */
    {
      const int font = hal_fit_box(2, 324, 143, desc);
      const int lines = ps2_ui_text_lines(font, 324, desc);
      const int height = ps2_ui_font_height(font);
      const int pages = hal_briefing_pages(desc);
      const int rows = pages > 1 ? HAL_BRIEFING_ROWS : lines;
      if (u->briefing != u->selected || u->briefing_page >= pages)
        u->briefing_page = 0;
      u->briefing = u->selected;
      for (i = 0; i < rows && i + u->briefing_page * rows < lines; ++i)
        ps2_ui_draw_text_line(&surf, font, 50, 237 + i * height, 324, desc,
                              i + u->briefing_page * rows, fg, shade);
      if (pages > 1) {
        char page[32];
        snprintf(page, sizeof page, "Y: %d/%d", u->briefing_page + 1, pages);
        ps2_ui_draw_text_box(&surf, 4, 274, 366, 100, 14, page, PS2_ALIGN_RIGHT, 0, 0,
                             rgb565(s.focus1), rgb565(s.focus2));
      }
    }
  } else if (c != 0) {
    uint16_t white = 0xffffu;
    /* Flag labels: white with a dark or light shade depending on the map. */
    uint16_t label_shade = (c == 1 || c == 3) ? 0xE6B6u : 0x0000u;
    if (c == 8) {
      ps2_ui_draw_text_box(&surf, 0, 199, 20, 242, 22, ps2_ui_string(35146),
                           PS2_ALIGN_CENTER, 0, 0, white, 0);
      ps2_ui_draw_text_box(&surf, hal_fit(0, 242, ps2_ui_string(35147)), 199, 48, 242, 18,
                           ps2_ui_string(35147),
                           PS2_ALIGN_CENTER, 0, 0, white, 0);
    } else {
      ps2_ui_draw_text_box(&surf, 0, 199, 14, 242, 22,
                           ps2_ui_string(34935u + 30u * (unsigned)(c - 1)),
                           PS2_ALIGN_CENTER, 0, 0, fg, shade);
    }
    for (i = 0; i < count; ++i) {
      if (ps2_menu_item(u->screen, i, &it) != 0)
        continue;
      if (it.kind == PS2_ITEM_BUTTON) {
        hal_draw_button(u, &s, &it, i == u->selected);
        continue;
      }
      hal_draw_sprite(u, s.bg_slp, i == u->selected ? it.focus_frame : it.frame, it.x, it.y);
      hal_note_label(u, i, &it,
          ps2_ui_draw_text_box(&surf, 2, it.label[0], it.label[1], it.label[2],
                               it.label[3], hal_item_text(&it), PS2_ALIGN_CENTER,
                               0, 1, i == u->selected ? rgb565(s.focus1) : white,
                               label_shade));
    }
    if (u->status[0] != '\0')
      ps2_ui_draw_text_box(&surf, 2, 150, 352, 340, 30, u->status,
                           PS2_ALIGN_CENTER, 1, 1, fg, shade);
  }
  if (u->video_ask.active && hal_compose_video(u) < 0) {
    fprintf(stderr, "hal: cannot draw the question of the resolution\n");
    hal_runtime_error = hal_quit_requested = 1;
  }
  if (u->popup != NULL) {
    uint16_t bevel[6];
    for (i = 0; i < 6; ++i)
      bevel[i] = u->lut[s.bevel[i]];
    ps2_ui_draw_help_popup(&surf, u->popup_x, u->popup_y, u->popup, 0x20C2, bevel);
  }
  if (u->level_open && hal_compose_level(u) < 0) {
    fprintf(stderr, "hal: cannot compose the difficulty levels\n");
    hal_runtime_error = hal_quit_requested = 1;
  }
}

static int hal_sector_reader(void *ctx, uint32_t lba, uint32_t count,
                             void *dst) {
  FILE *f = ctx;
  size_t want = (size_t)count * 2048u, got;
  uint64_t offset = (uint64_t)lba * 2048u;
  long file_size;
  if (offset > UINT32_MAX || fseek(f, 0, SEEK_END) != 0 ||
      (file_size = ftell(f)) < 0 || offset > (uint64_t)file_size)
    return -1;
  got = (size_t)((uint64_t)file_size - offset);
  if (got > want)
    got = want;
  if (got == 0 && want != 0)
    return -1;
  if (disc_read_exact(f, (uint32_t)offset, dst, got) != 0)
    return -1;
  memset((uint8_t *)dst + got, 0, want - got);
  return 0;
}

/* Record backing a campaign screen; Tutorial resolves "cam8" like
 * func_00258A80. */
static int hal_campaign_record(const hal_ui_t *u, dc_screen_t screen) {
  if (screen == DC_SCREEN_TUTORIAL)
    return u->tutorial_index;
  return ps2_menu_campaign_index(screen);
}

static void hal_publish_scenarios(hal_ui_t *u) {
  static const dc_screen_t screens[] = {
      DC_SCREEN_CAM_JOAN, DC_SCREEN_CAM_SALADIN, DC_SCREEN_CAM_GENGHIS,
      DC_SCREEN_CAM_BARBAROSSA, DC_SCREEN_TUTORIAL};
  unsigned i;
  for (i = 0; i < sizeof(screens) / sizeof(screens[0]); ++i) {
    int c = u->campaigns_ok ? hal_campaign_record(u, screens[i]) : -1;
    if (c < 0)
      ps2_menu_set_scenarios(screens[i], NULL, 0);
    else
    {
      unsigned mask = 0;
      int k;
      ps2_menu_set_scenarios(screens[i],
                             (const char *const *)u->scenario_lists[c],
                             u->scenario_counts[c]);
      for (k = 0; k < PS2_MENU_MAX_SCENARIOS; ++k)
        if (ps2_func_342CD0(&u->records[c], k))
          mask |= 1u << k;
      ps2_menu_set_completed(screens[i], mask);
    }
  }
}

static void hal_unload_campaigns(hal_ui_t *u) {
  int i;
  ps2_campaign_session_release(u->session);
  u->session = NULL;
  u->campaigns_ok = 0;
  hal_publish_scenarios(u);
  for (i = 0; i < PS2_CAMPAIGN_COUNT; ++i) {
    ps2_campaign_free_list(u->scenario_lists[i], u->scenario_counts[i]);
    u->scenario_lists[i] = NULL;
    u->scenario_counts[i] = 0;
  }
  ps2_campaign_runtime_shutdown();
}

static void hal_load_campaigns(hal_ui_t *u, const char *elf_path) {
  static genie_entry_t table[GENIE_ENTRY_COUNT];
#ifdef _arch_dreamcast
  ps2_campaign_progress_t vmu_progress = {0};
  int vmu_progress_loaded = 0;
#endif
  FILE *fe = fopen(elf_path, "rb");
  long size;
  int i, ok;

  u->tutorial_index = -1;
  ok = fe != NULL && fseek(u->file, 0, SEEK_END) == 0 &&
       (size = ftell(u->file)) > 0 &&
       genie_load_table(fe, (uint64_t)size, table) == 0;
  if (fe != NULL)
    fclose(fe);
  if (ok) {
    for (i = 0; i < (int)GENIE_ENTRY_COUNT; ++i) {
      u->resources[i].size = table[i].size;
      u->resources[i].start_sector = table[i].start_sector;
      u->resources[i].sector_count = table[i].sector_count;
    }
    ok = ps2_campaign_runtime_init(u->resources, GENIE_ENTRY_COUNT,
                                   hal_sector_reader, u->file) == 0;
  }
#ifdef _arch_dreamcast
  if (ok && !hal_prog_saved && !hal_player_ready)
    vmu_progress_loaded = hal_vmu_load_campaign_progress(&vmu_progress);
#endif
  for (i = 0; ok && i < PS2_CAMPAIGN_COUNT; ++i) {
    int current;
    ps2_func_342820(&u->records[i]);
    if (ps2_func_188C20(&u->infos[i], i) != 1) {
      ok = 0;
      break;
    }
    ps2_func_342900(&u->records[i], &u->infos[i]);
#ifdef _arch_dreamcast
    if (hal_player_ready) {
      hal_player_record_progress(u, i);
    } else if (hal_prog_saved) {
      u->records[i].unlocked = hal_saved_unlocked[i];
      memcpy(u->records[i].status, hal_saved_status[i], sizeof(u->records[i].status));
    } else if (vmu_progress_loaded) {
      int max_unlocked = u->records[i].count - 1;
      int status_count = u->records[i].count;
      if (max_unlocked >= PS2_CAMPAIGN_MAX_STATUS)
        max_unlocked = PS2_CAMPAIGN_MAX_STATUS - 1;
      if (max_unlocked < 0)
        max_unlocked = 0;
      if (status_count > PS2_CAMPAIGN_MAX_STATUS)
        status_count = PS2_CAMPAIGN_MAX_STATUS;
      if (status_count < 0)
        status_count = 0;
      u->records[i].unlocked = vmu_progress.unlocked[i] < max_unlocked
                                   ? vmu_progress.unlocked[i]
                                   : max_unlocked;
      memset(u->records[i].status, 0, sizeof(u->records[i].status));
      memcpy(u->records[i].status, vmu_progress.status[i],
             (size_t)status_count);
      hal_saved_unlocked[i] = u->records[i].unlocked;
      memcpy(hal_saved_status[i], u->records[i].status,
             sizeof(hal_saved_status[i]));
    } else {
      hal_saved_unlocked[i] = u->records[i].unlocked;
      memcpy(hal_saved_status[i], u->records[i].status, sizeof(hal_saved_status[i]));
    }
#endif
    u->scenario_counts[i] =
        ps2_func_342B60(&u->records[i], &u->scenario_lists[i], &current);
    if (u->scenario_counts[i] < 0) {
      u->scenario_counts[i] = 0;
      ok = 0;
    }
  }
#ifdef _arch_dreamcast
  if (ok)
    hal_prog_saved = 1;
#endif
  if (ok)
    u->tutorial_index = ps2_campaign_find_tutorial(u->infos, PS2_CAMPAIGN_COUNT);
  u->campaigns_ok = ok;
  if (!ok) {
    fprintf(stderr, "hal: campaign data unavailable\n");
    hal_unload_campaigns(u);
    ps2_los_tables_release(u->los_tables);
    u->los_tables = NULL;
    return;
  }
  hal_publish_scenarios(u);
  printf("hal: 5 original campaigns loaded (tutorial=cam8 #%d)\n",
         u->tutorial_index);
}

static void hal_menu_free(hal_ui_t *u) {
  int i;
  if (u == NULL)
    return;
  hal_saves_close(u);
  hal_history_close(u);
  hal_port_credits_close(u);
  free(u->notice);
  hal_hotkeys_close(u);
  hal_card_close(u);
  hal_multimedia_release(u);
  hal_credits_release(u);
  hal_unload_campaigns(u);
  ps2_los_tables_release(u->los_tables);
  u->los_tables = NULL;
  for (i = 0; i < HAL_MAX_BLOBS; ++i)
    free(u->blobs[i].data);
  free(u->bg);
  free(u->language_art);
  free(u->title_art);
  free(u->logo_art);
  free(u->keyboard_art);
  free(u->fb16);
  drs_close_archive(&u->archive);
  if (u->file != NULL)
    fclose(u->file);
  free(u);
}

static hal_ui_t *hal_menu_open(const char *alldata_path, const char *elf_path) {
  hal_ui_t *u = calloc(1, sizeof(*u));
  const char *slash = strrchr(elf_path, '/');
  int length;
  if (u == NULL)
    return NULL;
  length = snprintf(u->language_directory, sizeof u->language_directory,
                      "%.*sLANG", slash != NULL ? (int)(slash - elf_path + 1) : 0,
                      elf_path);
  if (length < 0 || (size_t)length >= sizeof u->language_directory) {
    fprintf(stderr, "hal: language directory path too long\n");
    free(u);
    return NULL;
  }
  u->cur_x = 320;
  u->cur_y = 240;
  u->tutorial_index = -1;
  u->file = fopen(alldata_path, "rb");
  if (u->file == NULL || setvbuf(u->file, NULL, _IONBF, 0) != 0 ||
      drs_open_archive(u->file, DRS_ARCHIVE_INTERFACE, &u->archive) != 0) {
    if (u->file != NULL)
      fclose(u->file);
    free(u);
    return NULL;
  }
  if (!ps2_ui_loaded() && ps2_ui_load(elf_path) != 0) {
    fprintf(stderr, "hal: cannot read PS2 UI tables from %s\n", elf_path);
    hal_menu_free(u);
    return NULL;
  }
  u->los_tables = ps2_los_tables_load(
      ps2_ui_ptr(PS2_LOS_REGION_BASE, PS2_LOS_REGION_SIZE), PS2_LOS_REGION_SIZE);
  if (u->los_tables == NULL) {
    fprintf(stderr, "hal: cannot load original LOS tables\n");
    hal_menu_free(u);
    return NULL;
  }
  hal_load_campaigns(u, elf_path);
#ifdef _arch_dreamcast
  u->fb16 = memalign(32, (size_t)TEX_W * SCREEN_H * sizeof(uint16_t));
#else
  u->fb16 = calloc((size_t)TEX_W * SCREEN_H, sizeof(uint16_t));
#endif
  u->bg = malloc((size_t)SCREEN_W * SCREEN_H * sizeof(uint16_t));
  if (u->fb16 == NULL || u->bg == NULL) {
    hal_menu_free(u);
    return NULL;
  }
  return u;
}

/* application+105C: the last level chosen for one player, easy at first (184340).
 * The campaigns begin with it, and Game Settings leaves its own there (386350). */
static int hal_level = 3;

enum { LEVEL_OK, LEVEL_CANCEL, LEVEL_LIST };
enum { LEVEL_X = 0x9D, LEVEL_Y = 0x81, LEVEL_LIST_X = LEVEL_X + 0x57,
       LEVEL_LIST_Y = LEVEL_Y + 0x27, LEVEL_LIST_W = 0x98, LEVEL_LIST_H = 0x78 };

static int hal_level_step(void) { /* 217B50 */
  return ps2_ui_font_height(2) + 5;
}

static void hal_level_open(hal_ui_t *u) { /* 1A6B20 */
  u->level_open = 1;
  u->level_row = 4 - hal_level;
  u->level_focus = LEVEL_LIST;
}

static int hal_play_mission(hal_ui_t *u);
static int hal_menu_input(hal_ui_t *u, int dir, int accept, int back);

/* 377850, 386E80 and 383D00: leaving the set-up of a game asks, and so do its
 * two dialogs when something has changed (386EE0, 383D60). */
static int hal_asks_to_leave(hal_ui_t *u) {
  if (u->leaving)
    return 0;
  if (u->screen == DC_SCREEN_GAME_SETTINGS)
    u->level_open = 3109;
  else if ((u->screen == DC_SCREEN_SETTINGS_DIALOG || u->screen == DC_SCREEN_CIV_DIALOG) &&
           memcmp(&u->settings, &u->dialog_settings_snapshot, sizeof u->settings) != 0)
    u->level_open = 3111;
  else
    return 0;
  u->level_focus = LEVEL_OK;
  return 1;
}

static int hal_leave_input(hal_ui_t *u, int dir, int accept, int back) {
  const int leaves = accept && !back && u->level_focus == LEVEL_OK;
  if (dir < 0 && !accept && !back)
    return 0;
  if (hal_audio_ready)
    (void)ps2_audio_play(dir >= 0 ? 0x40fe : 0x40ff, 64, 127, hal_options.sound_volume);
  if (dir >= 0) {
    u->level_focus = 1 - u->level_focus;
    return 1;
  }
  u->level_open = 0;
  if (leaves) {
    u->leaving = 1;
    (void)hal_menu_input(u, -1, 0, 1);
    u->leaving = 0;
  }
  return 1;
}

static int hal_level_input(hal_ui_t *u, int dir, int accept, int back) { /* 1A7110 */
  const int focus = u->level_focus, row = u->level_row;
  if (dir >= 0) {
    if (dir == MENU_LEFT || dir == MENU_RIGHT)
      u->level_focus = focus == LEVEL_LIST ? LEVEL_LIST : 1 - focus;
    else if (focus != LEVEL_LIST)
      u->level_focus = LEVEL_LIST;
    else if (dir == MENU_DOWN && row == 4)
      u->level_focus = LEVEL_OK;
    else
      u->level_row = hal_clamp_step(row, dir == MENU_DOWN ? 1 : -1, 0, 4, 0);
    if (focus == u->level_focus && row == u->level_row)
      return 0;
    if (hal_audio_ready)
      (void)ps2_audio_play(0x40fe, 64, 127, hal_options.sound_volume);
    return 1;
  }
  if (!accept && !back)
    return 0;
  if (hal_audio_ready)
    (void)ps2_audio_play(0x40ff, 64, 127, hal_options.sound_volume);
  if (accept && focus == LEVEL_LIST) { /* the pointer goes to OK */
    u->level_focus = LEVEL_OK;
    return 1;
  }
  u->level_open = 0;
  if (back || focus == LEVEL_CANCEL)
    return 1;
  hal_level = 4 - u->level_row;
  return hal_play_mission(u);
}

/* The control under the pointer, or -1. */
static int hal_level_hit(int x, int y, int *row, int list) {
  if (y >= LEVEL_Y + 0xAC && y < LEVEL_Y + 0xAC + 26)
    return x >= LEVEL_X + 0x1D && x < LEVEL_X + 0x1D + 0x72 ? LEVEL_OK
           : x >= LEVEL_X + 0xB7 && x < LEVEL_X + 0xB7 + 0x72 ? LEVEL_CANCEL : -1;
  if (!list || x < LEVEL_LIST_X || x >= LEVEL_LIST_X + LEVEL_LIST_W || y < LEVEL_LIST_Y + 2 ||
      y >= LEVEL_LIST_Y + 2 + 5 * hal_level_step())
    return -1;
  *row = (y - LEVEL_LIST_Y - 2) / hal_level_step();
  return LEVEL_LIST;
}

static int hal_keyboard_connected(void) {
#ifdef _arch_dreamcast
  for (int port = 0; port < MAPLE_PORT_COUNT; ++port)
    if (maple_enum_type(port, MAPLE_FUNC_KEYBOARD) != NULL)
      return 1;
#endif
  return 0;
}

static int hal_hotkeys_finish(hal_ui_t *u) {
  if (u->hotkeys->sound != 0 && hal_audio_ready)
    (void)ps2_audio_play((uint16_t)u->hotkeys->sound, 64, 127, hal_options.sound_volume);
  u->hotkeys->sound = 0;
  if (!u->hotkeys->closed)
    return 0;
  if (hal_player_ready)
    hal_player_options();
  hal_hotkeys_close(u);
  return 1;
}

/* 255BF0 */
static int hal_play_mission(hal_ui_t *u) {
  int c = hal_campaign_record(u, u->screen);
  if (c >= 0 && c < PS2_CAMPAIGN_COUNT && u->records[c].info != NULL) {
    int already_loaded = (u->session != NULL &&
        u->session->campaign_resource == u->records[c].info->resource &&
        u->session->scenario_index == u->selected);
    if (!already_loaded) {
      uint64_t load_t0 = hal_now_ms();
      ps2_campaign_session_release(u->session);
      hal_drop_menu_cache(u);
      u->session = ps2_campaign_session_load(
          &u->records[c], u->selected, u->los_tables, u->session_status,
          sizeof(u->session_status));
      printf("hal: session load %lu ms\n",
             (unsigned long)(hal_now_ms() - load_t0));
    }
    if (u->session != NULL && u->session->world != NULL) {
      u->session->difficulty = hal_level;
      /* "Loading scenario ..." from the original string table. */
      snprintf(u->status, sizeof(u->status), "%s", ps2_ui_string(1103));
      u->request = DC_REQUEST_PLAY_SCENARIO;
#if defined(_arch_dreamcast) && !defined(AOE2DC_AUTOTEST)
      /* The selected session already owns its scenario, civilizations,
       * graphics and commands: main.c transfers it to dc_live_play_run(). */
      hal_quit_requested = 1;
#else
      u->status[0] = '\0';
#endif
    } else {
      /* Diagnostics only; the PS2 UI has no text for this failure. */
      u->status[0] = '\0';
      fprintf(stderr, "hal: scenario load failed: %s\n",
              u->session_status);
    }
  } else {
    u->status[0] = '\0';
    fprintf(stderr, "hal: campaign not loaded\n");
  }
  printf("hal: scenario %d loaded=%d\n", u->selected,
         u->session != NULL);
  return 1;
}

/* Applies one input event; returns 1 if the screen must be redrawn. */
static int hal_menu_input(hal_ui_t *u, int dir, int accept, int back) {
  ps2_menu_set_dialog_players(u->settings.player_count);
  if (u->video_ask.active) {
    if (dir < 0 && !accept && !back)
      return 0;
    if (hal_audio_ready)
      (void)ps2_audio_play(accept || back ? 0x40ff : 0x40fe, 64, 127, hal_options.sound_volume);
    if (accept || back)
      hal_video_finish(u, !back && u->video_ask.selected == 0);
    else
      u->video_ask.selected = !u->video_ask.selected;
    return 1;
  }
  if (u->place.active) {
    static const int8_t next[HAL_PLACE_ITEMS][4] = { /* up, down, left, right */
        {5, 1, 0, 0}, {0, 3, 3, 4}, {3, 5, 3, 4}, {1, 2, 4, 4},
        {1, 2, 3, 3}, {2, 0, 6, 6}, {2, 0, 5, 5}};
    if (dir < 0 && !accept && !back)
      return 0;
    if (hal_audio_ready)
      (void)ps2_audio_play(accept || back ? 0x40ff : 0x40fe, 64, 127, hal_options.sound_volume);
    if (back || (accept && u->place.selected > 4))
      hal_place_close(u, !back && u->place.selected == 5);
    else if (accept)
      hal_place_step(u->place.selected);
    else
      u->place.selected = next[u->place.selected][dir == MENU_UP ? 0 : dir == MENU_DOWN ? 1
                                                  : dir == MENU_LEFT ? 2 : 3];
    return 1;
  }
  if (u->saves != NULL) {
    static const int directions[4] = {MENU_UP, MENU_DOWN, MENU_LEFT, MENU_RIGHT};
    int direction = -1, changed;
    for (int i = 0; i < 4 && dir >= 0; ++i)
      if (directions[i] == dir)
        direction = i;
    changed = dc_saves_input(u->saves, direction, accept, back);
    if (changed && hal_audio_ready)
      (void)ps2_audio_play(accept || back ? 0x40ff : 0x40fe, 64, 127,
                           hal_options.sound_volume);
    return hal_saves_finish(u) | changed;
  }
  if (hal_net != NULL && !hal_net->settings) {
    static const int directions[4] = {MENU_UP, MENU_DOWN, MENU_LEFT, MENU_RIGHT};
    int direction = -1, changed;
    for (int i = 0; i < 4 && dir >= 0; ++i)
      if (directions[i] == dir)
        direction = i;
    if (hal_net->writing)
      return hal_net_keyboard_input(u, dir, accept, back);
    changed = dc_net_menu_input(&hal_net->menu, direction, accept, back);
    if (changed && hal_audio_ready)
      (void)ps2_audio_play(accept || back ? 0x40ff : 0x40fe, 64, 127,
                           hal_options.sound_volume);
    return hal_net_answer(u) | changed;
  }
  if (u->hotkeys != NULL) { /* with a keyboard they are polled apart */
    static const int directions[4] = {MENU_UP, MENU_DOWN, MENU_LEFT, MENU_RIGHT};
    int direction = -1, changed;
    for (int i = 0; i < 4 && dir >= 0; ++i)
      if (directions[i] == dir)
        direction = i;
    changed = dc_hotkeys_input(u->hotkeys, direction, accept, back);
    return hal_hotkeys_finish(u) | changed;
  }
  if (u->tree != NULL) { /* the directions move it in poll_interactive_ui */
    if (!accept && !back)
      return 0;
    if (hal_audio_ready)
      (void)ps2_audio_play(0x40ff, 64, 127, hal_options.sound_volume);
    (void)(back ? dc_tech_tree_back(u->tree) : dc_tech_tree_press(u->tree));
    (void)hal_tree_finish(u);
    return 1;
  }
  if (u->history != NULL) { /* the same */
    if (!accept && !back)
      return 0;
    if (hal_audio_ready)
      (void)ps2_audio_play(0x40ff, 64, 127, hal_options.sound_volume);
    if (back)
      u->history->closed = 1;
    else
      (void)dc_history_press(u->history);
    (void)hal_history_finish(u);
    return 1;
  }
  if (u->port_credits != NULL) { /* the same */
    if (!accept && !back)
      return 0;
    if (hal_audio_ready)
      (void)ps2_audio_play(0x40ff, 64, 127, hal_options.sound_volume);
    hal_port_credits_leave(u);
    return 1;
  }
  if (u->screen == DC_SCREEN_PLAYER_SELECT)
    return hal_player_input(u, dir, accept, back);
  if (u->level_open)
    return u->level_open == 1 ? hal_level_input(u, dir, accept, back)
                              : hal_leave_input(u, dir, accept, back);
  if (u->screen == DC_SCREEN_ASPECT) {
    if (u->card != NULL)
      return hal_card_input(u, dir, accept, back);
    if (dir >= 0) {
      int selected = u->selected;
      if (dir == MENU_UP || dir == MENU_DOWN || dir == MENU_LEFT ||
          dir == MENU_RIGHT)
        u->selected = 1 - u->selected;
      if (u->selected != selected && hal_audio_ready)
        (void)ps2_audio_play(0x40fe, 64, 127, hal_options.sound_volume);
      return u->selected != selected;
    }
    if (!accept || back)
      return 0;
    if (dc_display_set_aspect(u->selected == 0 ? DC_ASPECT_4_3
                                                : DC_ASPECT_16_9) < 0) {
      hal_runtime_error = hal_quit_requested = 1;
      return 0;
    }
    if (hal_audio_ready)
      (void)ps2_audio_play(0x4015, 64, 127, hal_options.sound_volume);
    if (hal_card_io != NULL && (u->card = calloc(1, sizeof *u->card)) != NULL) {
      dc_boot_card_open(u->card, hal_card_io, hal_card_system_blocks());
      u->selected = 0;
      return 1;
    }
    hal_notice_open(u);
    return !hal_quit_requested;
  }
  if (u->screen == DC_SCREEN_NOTICE)
    return 0; /* hal_notice_update */
  if (u->screen == DC_SCREEN_TITLE) {
    if (!accept || back || dir >= 0 || u->title_phase != 1)
      return 0;
    u->title_phase = 2;
    if (hal_audio_ready)
      (void)ps2_audio_play(0x4015, 64, 127, hal_options.sound_volume);
    return 1;
  }
  if (u->screen == DC_SCREEN_KONAMI) {
    if ((accept || back) && u->logo_phase < 2) {
      u->logo_phase = 2;
      return 1;
    }
    return 0;
  }
  if (u->screen == DC_SCREEN_CREDITS) {
    if (!accept && !back)
      return 0;
    hal_credits_finish(u);
    return 1;
  }
  if (u->screen == DC_SCREEN_CAMPAIGN_END)
    return hal_multimedia_input(u, accept, back);
  if (u->screen == DC_SCREEN_ACHIEVEMENTS)
    return hal_achievements_input(u, dir, accept, back);
  /* Cancel in the set-up of a game and in its two dialogs. */
  if (accept && dir < 0 && u->selected == (u->screen == DC_SCREEN_GAME_SETTINGS ? 9
                                           : u->screen == DC_SCREEN_SETTINGS_DIALOG ? 15
                                           : u->screen == DC_SCREEN_CIV_DIALOG ? 14 : -1)) {
    if (hal_asks_to_leave(u))
      return 1;
  }
  if (back) {
    dc_screen_t before = u->screen;
    int focus;
    if (hal_asks_to_leave(u))
      return 1;
    focus = ps2_menu_back(&u->screen);
    if (before == DC_SCREEN_SETTINGS_DIALOG || before == DC_SCREEN_CIV_DIALOG) {
      u->settings = u->dialog_settings_snapshot;
      ps2_menu_set_dialog(u->settings.victory, u->settings.game_mode);
    }
    if (before == DC_SCREEN_GAME_SETTINGS)
      focus = u->settings.game_mode + 1;
    u->status[0] = '\0';
    if (before == DC_SCREEN_OPTIONS && dc_options_apply(&u->options_before) == 0 && /* 1DA1CF0 */
        hal_player_ready)
      hal_player_options();
    if (u->screen == before)
      return 0;
    ps2_campaign_session_release(u->session);
    u->session = NULL;
    u->selected = focus;
    printf("hal: back to screen %d\n", (int)u->screen);
    return 1;
  }
  if (dir >= 0) {
    if ((dir == MENU_LEFT || dir == MENU_RIGHT) &&
        ps2_menu_steps(u->screen, u->selected)) {
      const int delta = dir == MENU_RIGHT ? 1 : -1;
      if (u->screen == DC_SCREEN_SETTINGS_DIALOG)
        hal_settings_dialog_adjust(u, u->selected, delta);
      else
        hal_options_adjust(u, hal_option_of(u->selected), delta, 0);
      return 1;
    }
    int moved = ps2_menu_move(u->screen, u->selected, (menu_direction_t)dir);
    if (moved == u->selected)
      return 0;
    u->selected = moved;
    u->status[0] = '\0';
    if (hal_audio_ready)
      (void)ps2_audio_play(0x40fe, 64, 127, hal_options.sound_volume);
    return 1;
  }
  if (accept) {
    if (u->screen == DC_SCREEN_LANGUAGE) {
      if (ps2_ui_select_language(u->language_directory, u->selected) < 0) {
        hal_runtime_error = 1;
        hal_quit_requested = 1;
        return 0;
      }
      if (hal_audio_ready)
        (void)ps2_audio_play(0x4015, 64, 127, hal_options.sound_volume);
      free(u->language_art);
      u->language_art = NULL;
      u->request = DC_REQUEST_LANGUAGE_SELECTED;
      hal_quit_requested = 1;
      return 0;
    }
    dc_screen_t before = u->screen;
    int request = DC_REQUEST_NONE;
    ps2_menu_action_t action =
        ps2_menu_activate(&u->screen, u->selected, &request);
    if (action != PS2_MENU_INVALID && hal_audio_ready) {
      (void)ps2_audio_play(before == DC_SCREEN_TITLE ? 0x4015 : 0x40ff,
                          64, 127, hal_options.sound_volume);
    }
    switch (action) {
    case PS2_MENU_PLAYER:
      u->player_returns = before != DC_SCREEN_MAIN_PLAYER;
      if (u->player_returns) {
        if (ps2_menu_campaign_index(before) < 0) {
          fprintf(stderr, "hal: unexpected player menu action\n");
          u->player_returns = 0;
          return 0;
        }
        u->player_return = before;
        hal_player_select(u, 1, 0);
        if (!hal_player_ready)
          hal_player_error(u, 50118);
        else {
          u->player_modal = HAL_PLAYER_CONFIRM_SAVE;
          u->selected = 0;
        }
        return 1;
      }
      if (u->selected == 1 || u->selected == 2) {
        hal_player_select(u, 1, u->selected == 2);
      } else {
        int choice = u->selected;
        hal_player_select(u, 1, 0);
        if (!hal_player_ready)
          hal_player_error(u, 50118);
        else if (choice == 3)
          hal_player_edit(u, 1);
        else {
          u->player_modal = HAL_PLAYER_CONFIRM_SAVE;
          u->selected = 0;
        }
      }
      return 1;
    case PS2_MENU_NAVIGATE:
      if (before == DC_SCREEN_OPTIONS && hal_player_ready)
        hal_player_options();
      if (before == DC_SCREEN_MAIN && u->screen == DC_SCREEN_OPTIONS)
        u->options_before = hal_options;
      if (before == DC_SCREEN_OPTIONS && u->screen == DC_SCREEN_MAIN && hal_player_ready) {
        hal_player_select(u, 1, 0);
        u->player_from_options = 1;
        u->player_modal = HAL_PLAYER_CONFIRM_OPTIONS;
        u->selected = 0;
        return 1;
      }
      ps2_campaign_session_release(u->session);
      u->session = NULL;
      u->status[0] = '\0';
      {
        /* Cancel/Main Menu buttons behave like ESC and keep its focus. */
        dc_screen_t back_to = before;
        int focus = ps2_menu_back(&back_to);
        if (before == DC_SCREEN_GAME_SETTINGS)
          focus = u->settings.game_mode + 1;
        u->selected = back_to == u->screen ? focus
                                           : ps2_menu_default_focus(u->screen);
      }
      printf("hal: screen %d -> %d\n", (int)before, (int)u->screen);
      return 1;
    case PS2_MENU_SCENARIO: /* 255990: the tutorial does not ask */
      if (u->screen == DC_SCREEN_TUTORIAL || hal_campaign_record(u, u->screen) < 0)
        return hal_play_mission(u);
      hal_level_open(u);
      return 1;
    case PS2_MENU_GAME_MODE:
      ps2_campaign_session_release(u->session);
      u->session = NULL;
      hal_game_settings_init(u, hal_game_modes[u->selected - 1]);
      u->selected = ps2_menu_default_focus(u->screen);
      u->status[0] = '\0';
      return 1;
    case PS2_MENU_OPEN_SETTINGS:
      u->dialog_settings_snapshot = u->settings;
      u->screen = DC_SCREEN_SETTINGS_DIALOG;
      u->selected = ps2_menu_default_focus(u->screen);
      u->status[0] = '\0';
      return 1;
    case PS2_MENU_OPEN_CIVS:
      u->dialog_settings_snapshot = u->settings;
      u->selected = ps2_menu_default_focus(u->screen);
      u->status[0] = '\0';
      return 1;
    case PS2_MENU_APPLY_SETTINGS:
      if (before == DC_SCREEN_SETTINGS_DIALOG && u->settings.people == 0)
        hal_level = u->settings.difficulty; /* 386350 */
      u->selected = before == DC_SCREEN_CIV_DIALOG ? 4 : 1;
      u->status[0] = '\0';
      return 1;
    case PS2_MENU_CANCEL_SETTINGS:
      u->settings = u->dialog_settings_snapshot;
      ps2_menu_set_dialog(u->settings.victory, u->settings.game_mode);
      u->selected = before == DC_SCREEN_CIV_DIALOG ? 4 : 1;
      u->status[0] = '\0';
      return 1;
    case PS2_MENU_SETTING:
      if (u->screen == DC_SCREEN_OPTIONS)
        hal_options_adjust(u, hal_option_of(u->selected), 1, 1);
      else if (u->screen == DC_SCREEN_SETTINGS_DIALOG)
        hal_settings_dialog_adjust(u, u->selected, 1);
      else if (u->screen == DC_SCREEN_CIV_DIALOG)
        hal_civ_dialog_adjust(u, u->selected, 1);
      return 1;
    case PS2_MENU_RESET_SETTINGS:
    case PS2_MENU_SAVE_SETTINGS: { /* 377F70 */
      const int row = u->selected;
      if (action == PS2_MENU_SAVE_SETTINGS && hal_player_ready)
        hal_game_settings_keep(&u->settings, &hal_player.setup);
      hal_player_select(u, 1, 0);
      u->player_from_settings = row;
      if (action == PS2_MENU_RESET_SETTINGS)
        u->player_modal = HAL_PLAYER_CONFIRM_RESET;
      else if (!hal_player_ready)
        hal_player_error(u, 50118);
      else
        u->player_modal = HAL_PLAYER_CONFIRM_SAVE;
      u->selected = 0;
      return 1;
    }
    case PS2_MENU_START_GAME:
      hal_start_game_settings(u);
      return 1;
    case PS2_MENU_SAVED_GAMES:
      if (!hal_saves_open(u, hal_saves_io(), 0))
        fprintf(stderr, "hal: saved games unavailable\n");
      return 1;
    case PS2_MENU_HOTKEYS:
      hal_hotkeys_open(u, hal_keyboard_connected());
      return 1;
    case PS2_MENU_TECH_TREE:
      if (hal_tree_open(u, *hal_slot_civ(u, 0)) < 0)
        fprintf(stderr, "hal: technology tree unavailable\n");
#ifdef _arch_dreamcast
      else if (!u->mouse_attached) {
        dc_display_viewport_t viewport = dc_display_viewport();
        u->cur_x = viewport.x + viewport.width / 2;
        u->cur_y = viewport.y + viewport.height / 2;
      }
#endif
      return 1;
    case PS2_MENU_HISTORY:
      if (hal_history_open(u) < 0) {
        fprintf(stderr, "hal: History unavailable\n");
        u->selected = ps2_menu_back(&u->screen);
      }
#ifdef _arch_dreamcast
      else
        hal_history_pointer(u);
#endif
      return 1;
    case PS2_MENU_PORT_CREDITS:
      if (hal_port_credits_open(u) < 0)
        u->selected = ps2_menu_back(&u->screen);
      return 1;
    case PS2_MENU_MULTIPLAYER:
      hal_net_open(u);
      return 1;
    case PS2_MENU_REQUEST:
      ps2_campaign_session_release(u->session);
      u->session = NULL;
      u->request = request;
      hal_quit_requested = 1;
      return 0;
    default:
      return 0;
    }
  }
  return 0;
}

/* Host debugging aid: writes the composed screen as a binary PPM. */
static void hal_dump_menu(const hal_ui_t *u, const char *dir, int screen) {
  char path[512];
  FILE *f;
  unsigned x, y;
  snprintf(path, sizeof(path), "%s/menu_%02d.ppm", dir, screen);
  f = fopen(path, "wb");
  if (f == NULL)
    return;
  fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
  for (y = 0; y < SCREEN_H; ++y)
    for (x = 0; x < SCREEN_W; ++x) {
      uint16_t p = u->fb16[y * TEX_W + x];
      unsigned char rgb[3] = {(unsigned char)((p >> 11) << 3),
                              (unsigned char)(((p >> 5) & 63) << 2),
                              (unsigned char)((p & 31) << 3)};
      fwrite(rgb, 1, 3, f);
    }
  fclose(f);
}

/* A mission, and OK twice in the question about the level if there is one. */
static void hal_verify_choose(hal_ui_t *u) {
  hal_menu_input(u, -1, 1, 0);
  for (int i = 0; i < 2 && u->level_open; ++i)
    hal_menu_input(u, -1, 1, 0);
}

static int hal_verify_civs(void) {
  for (uint32_t seed = 0; seed < 60000u; ++seed) {
    ps2_rms_config_t c = {0};
    c.ai_civ = seed & 1u ? 5 : 0;
    hal_civs_any(&c, seed * 71993u);
    if (c.player_civ < 1 || c.player_civ > 13 || c.ai_civ < 1 || c.ai_civ > 13 ||
        (seed & 1u ? c.ai_civ != 5 : c.ai_civ == c.player_civ || c.ai_civ == c.ai_civ_extra[1]) ||
        c.ai_civ_extra[0] == c.player_civ || c.ai_civ_extra[1] == c.ai_civ_extra[0])
      return -1;
  }
  for (int civ = 0; civ < 14; ++civ) {
    if (hal_civ_fanfare(civ) < 0x3008 || hal_civ_fanfare(civ) > 0x3015)
      return -1;
    for (int k = 0; k < civ; ++k)
      if (hal_civ_fanfare(k) == hal_civ_fanfare(civ))
        return -1;
  }
  return 0;
}

/* A set-up screen is left after a question, that Cancel closes. */
static int hal_verify_leave(hal_ui_t *u, int back, int question) {
  const dc_screen_t screen = u->screen;
  for (int stays = 1; stays >= 0; --stays) {
    if (!hal_menu_input(u, -1, !back, back) || u->level_open != question || u->screen != screen)
      return -1;
    hal_compose(u);
    if (hal_runtime_error || (stays && !hal_menu_input(u, MENU_RIGHT, 0, 0)) ||
        !hal_menu_input(u, -1, 1, 0) || u->level_open || (stays && u->screen != screen))
      return -1;
  }
  return u->screen == screen ? -1 : 0;
}

/* 1A6B20: Cancel and B change nothing, OK keeps the level; the tutorial does
 * not ask. */
static int hal_verify_level(hal_ui_t *u, int asks) {
  int row = -1;
  if (!asks) {
    hal_menu_input(u, -1, 1, 0);
    return !u->level_open;
  }
  hal_level = 3;
  if (!hal_menu_input(u, -1, 1, 0) || !u->level_open || u->session != NULL ||
      u->level_row != 1 || u->level_focus != LEVEL_LIST ||
      !hal_menu_input(u, MENU_DOWN, 0, 0) || u->level_row != 2)
    return 0;
  hal_compose(u);
  if (hal_runtime_error || !hal_menu_input(u, -1, 0, 1) || u->level_open || hal_level != 3 ||
      u->screen != DC_SCREEN_CAM_JOAN || u->session != NULL)
    return 0;
  if (hal_level_hit(LEVEL_LIST_X + 9, LEVEL_LIST_Y + 2 + 4 * hal_level_step(), &row, 1) !=
          LEVEL_LIST || row != 4 ||
      hal_level_hit(186, 301, &row, 1) != LEVEL_OK || hal_level_hit(340, 301, &row, 1) != LEVEL_CANCEL ||
      LEVEL_LIST_Y + 3 + 5 * hal_level_step() > LEVEL_LIST_Y + LEVEL_LIST_H)
    return 0;
  hal_menu_input(u, -1, 1, 0);
  for (int i = 0; i < 4; ++i) /* to the last row, and to OK */
    hal_menu_input(u, MENU_DOWN, 0, 0);
  if (u->level_row != 4 || u->level_focus != LEVEL_OK || !hal_menu_input(u, MENU_RIGHT, 0, 0) ||
      u->level_focus != LEVEL_CANCEL || !hal_menu_input(u, -1, 1, 0) || u->level_open ||
      hal_level != 3)
    return 0;
  hal_menu_input(u, -1, 1, 0);
  hal_menu_input(u, MENU_UP, 0, 0);
  if (u->level_row != 0 || hal_menu_input(u, MENU_UP, 0, 0))
    return 0;
  hal_menu_input(u, -1, 1, 0);
  return u->level_focus == LEVEL_OK && hal_menu_input(u, -1, 1, 0) && !u->level_open &&
         hal_level == 4;
}

static int hal_verify_restart(hal_ui_t *u, int campaign) {
  ps2_campaign_session_t *session = u->session;
  size_t tiles = (size_t)session->world->map.width * session->world->map.height;
  uint8_t *map = malloc(tiles * 2u);
  const int width = session->world->map.width, height = session->world->map.height;
  const int units = session->world->player[1].unit_count;
  const int hp = session->player_civ[1]->masters.entries[83].hitpoints;
  const float resources = session->world->player[1].attr[0];
  const int scenario = session->scenario_index, difficulty = session->difficulty;
  ps2_object_civ_t *civ = NULL;
  float x;
  int ok;
  for (int i = 0; i < GENIE_CIV_COUNT; ++i)
    if (session->civilizations[i] == session->player_civ[1])
      civ = session->civilizations[i];
  if (map == NULL || units == 0 || civ == NULL) {
    free(map);
    fprintf(stderr, "hal: restart verification setup failed\n");
    return -1;
  }
  x = session->world->player[1].units[0].x;
  for (size_t i = 0; i < tiles; ++i) {
    map[i * 2] = session->world->map.tiles[i].terrain;
    map[i * 2 + 1] = session->world->map.tiles[i].elevation;
  }
  civ->masters.entries[83].hitpoints = hp + 1;
  session->world->player[1].attr[0] += 100.0f;
  session->world->player[1].units[0].x += 10.0f;
  /* As during a game, when the menu has dropped its read buffer. */
  ps2_campaign_release_staging();
  if (hal_restart_session(u, &u->session, campaign) != 0 ||
      ps2_campaign_staging() != NULL || ps2_campaign_acquire_staging() < 0) {
    free(map);
    return -1;
  }
  session = u->session;
  ok = session->world->map.width == width && session->world->map.height == height &&
       session->world->player[1].unit_count == units &&
       session->world->player[1].units[0].x == x &&
       session->world->player[1].attr[0] == resources &&
       session->player_civ[1]->masters.entries[83].hitpoints == hp &&
       session->scenario_index == scenario && session->difficulty == difficulty;
  for (size_t i = 0; ok && i < tiles; ++i)
    ok = map[i * 2] == session->world->map.tiles[i].terrain &&
         map[i * 2 + 1] == session->world->map.tiles[i].elevation;
  free(map);
  if (!ok) {
    fprintf(stderr, "hal: restart did not restore the original session\n");
    return -1;
  }
  return 0;
}

/* Achievements: every page composes from a synthetic two-player summary,
 * tabs/button respond to input and Quit returns to the main menu. */
static int hal_verify_achievements(hal_ui_t *u) {
  if (hal_timeline_tick_x(171, 0, 5, 0, 0, 0) != -1 ||
      hal_timeline_tick_x(172, 0, 5, 0, 0, 0) != 177 ||
      hal_timeline_tick_x(195, 0, 5, 1, 156, 0) != -1 ||
      hal_timeline_tick_x(195, 0, 5, 1, 155, 0) != 200 ||
      hal_timeline_tick_x(195, 0, 5, 2, 195, 0) != 200 ||
      hal_timeline_tick_x(300, 3, 5, 0, 0, 0) != 305 - ps2_ui_font_width(4) ||
      hal_timeline_tick_x(300, 3, -2, 0, 0, 0) != 298 - ps2_ui_font_width(4)) {
    fprintf(stderr, "hal: original timeline tick parity/width/threshold failed\n");
    return -1;
  }
  ps2_score_summary_t sm;
  uint32_t sums[HAL_ACH_TABS];
  int p, i, k;
  memset(&sm, 0, sizeof sm);
  if (dc_menu_set_achievements(&sm) == 0 || dc_menu_achievements_ready())
    return -1;
  sm.valid = 1;
  sm.player_count = 3;
  sm.active_player = 1;
  sm.elapsed_ms = 3723000u;
  for (p = 1; p < 3; ++p) {
    sm.present[p] = 1;
    sm.status[p] = (uint8_t)p; /* player 1 won, player 2 lost */
    sm.color[p] = (uint8_t)(p - 1);
    sm.team[p] = 1;
    sm.civilization[p] = (uint8_t)p;
    sm.history[p].count = 2;
    sm.history[p].interval = 30;
    sm.history[p].samples[0] = p == 1 ? (ps2_score_sample_t){10, 10}
                                       : (ps2_score_sample_t){30, 50};
    sm.history[p].samples[1] = p == 1 ? (ps2_score_sample_t){30, 10}
                                       : (ps2_score_sample_t){30, 30};
    snprintf(sm.name[p], sizeof sm.name[p], "Player %d", p);
    ps2_score_init(&sm.score[p]);
    for (i = 0; i < PS2_SCORE_ENTRY_COUNT; ++i) {
      sm.score[p].entries[i].value_a = (float)(p * 3 + i);
      sm.score[p].entries[i].points = p * 10 + i;
    }
    sm.score[p].total = p * 100;
  }
  sm.history[1].events[0].kind = 8; /* Original mapping to absent marker 13. */
  sm.history[1].events[0].gate = 1;
  sm.history[1].events[0].timestamp = 30000;
  if (dc_menu_set_achievements(&sm) != 0 || !dc_menu_achievements_ready())
    return -1;
  u->screen = DC_SCREEN_ACHIEVEMENTS;
  u->selected = HAL_ACH_QUIT;
  u->ach_tab = 1;
  for (k = 0; k < HAL_ACH_TABS; ++k) {
    unsigned x, y;
    u->ach_tab = k + 1;
    hal_compose(u);
    if (hal_runtime_error)
      return -1;
    if (k == 4) {
      /* 2F34D0/2F42A0: first band is 50 px, split into 25/25;
       * the next sample starts at x=64+530/2. */
      if (u->fb16[40 * TEX_W + 200] != hal_bgr565(0xCB9467) ||
          u->fb16[80 * TEX_W + 64] != hal_bgr565(0x771F0D) ||
          u->fb16[100 * TEX_W + 64] != hal_bgr565(0x5055F5) ||
          u->fb16[250 * TEX_W + 64] != hal_bgr565(0x1318A9) ||
          u->fb16[110 * TEX_W + 329] != hal_bgr565(0xCB9467)) {
        fprintf(stderr, "hal: original timeline pixels: %04x %04x %04x %04x %04x\n",
                u->fb16[40 * TEX_W + 200], u->fb16[80 * TEX_W + 64],
                u->fb16[100 * TEX_W + 64], u->fb16[250 * TEX_W + 64],
                u->fb16[110 * TEX_W + 329]);
        return -1;
      }
    }
    sums[k] = 0;
    for (y = 0; y < SCREEN_H; ++y)
      for (x = 0; x < SCREEN_W; ++x)
        sums[k] = sums[k] * 31u + u->fb16[y * TEX_W + x];
    for (i = 0; i < k; ++i)
      if (sums[i] == sums[k]) {
        fprintf(stderr, "hal: achievements page %d equals page %d\n", k + 1, i + 1);
        return -1;
      }
    if (getenv("AOE2DC_DUMP_MENUS") != NULL)
      hal_dump_menu(u, getenv("AOE2DC_DUMP_MENUS"), 100 + k);
  }
  if (hal_ach_hit(0x1E0 + 5, 0x171 + 5) != HAL_ACH_QUIT ||
      hal_ach_hit(0x93 + 5, 0x186 + 30) != 1 ||
      hal_ach_hit(0x93 + 5, 0x180) != -1 || hal_ach_hit(5, 5) != -1)
    return -1;
  u->ach_help = 1;
  for (k = 0; k <= HAL_ACH_QUIT; k += HAL_ACH_QUIT) {
    u->selected = k;
    hal_compose(u);
    if (hal_runtime_error || u->fb16[300 * TEX_W + 480] == u->fb16[250 * TEX_W + 480])
      return -1;
    if (getenv("AOE2DC_DUMP_MENUS") != NULL)
      hal_dump_menu(u, getenv("AOE2DC_DUMP_MENUS"), 105 + (k != 0));
  }
  { /* "Play Again", between the tabs and "Main Menu" */
    ps2_campaign_session_t played = {.scenario_index = 0};
    ps2_rms_config_t cfg = u->session_settings;
    if (hal_ach_hit(0x163 + 5, 0x171 + 5) != -1)
      return -1;
    hal_replay_keep(&played, -1, &cfg);
    for (k = HAL_ACH_QUIT; k <= HAL_ACH_AGAIN; ++k) {
      u->selected = k;
      u->ach_tab = 1;
      u->ach_help = k == HAL_ACH_AGAIN;
      hal_compose(u);
      if (hal_runtime_error)
        return -1;
      if (getenv("AOE2DC_DUMP_MENUS") != NULL)
        hal_dump_menu(u, getenv("AOE2DC_DUMP_MENUS"), 107 + k - HAL_ACH_QUIT);
    }
    u->ach_help = 0;
    if (hal_ach_hit(0x163 + 5, 0x171 + 5) != HAL_ACH_AGAIN ||
        !hal_menu_input(u, MENU_RIGHT, 0, 0) || u->selected != HAL_ACH_QUIT ||
        !hal_menu_input(u, MENU_LEFT, 0, 0) || u->selected != HAL_ACH_AGAIN ||
        !hal_menu_input(u, MENU_UP, 0, 0) || u->selected != 4) {
      fprintf(stderr, "hal: play again navigation failed\n");
      return -1;
    }
    hal_replay_ready = 0;
  }
  u->selected = 0;
  u->ach_tab = 1;
  if (!hal_menu_input(u, MENU_LEFT, 0, 0) || u->selected != 4 ||
      !hal_menu_input(u, MENU_RIGHT, 0, 0) || u->selected != 0 ||
      !hal_menu_input(u, MENU_UP, 0, 0) || u->selected != HAL_ACH_QUIT ||
      hal_menu_input(u, MENU_LEFT, 0, 0) != 0 ||
      !hal_menu_input(u, MENU_DOWN, 0, 0) || u->selected != 0 ||
      !hal_menu_input(u, MENU_LEFT, 0, 0) || u->selected != 4 ||
      !hal_menu_input(u, -1, 1, 0) || u->ach_tab != 5 ||
      !hal_menu_input(u, MENU_UP, 0, 0) || !hal_menu_input(u, -1, 1, 0) ||
      u->screen != DC_SCREEN_MAIN || dc_menu_achievements_ready()) {
    fprintf(stderr, "hal: achievements navigation failed\n");
    return -1;
  }
  return 0;
}

#ifndef _arch_dreamcast
/* Every explained row has its text, and the box fits wherever the pointer is. */
static int hal_verify_popups(hal_ui_t *u) {
  static const struct { dc_screen_t screen; int rows; } pages[] = {
      {DC_SCREEN_GAME_SETTINGS, 6}, {DC_SCREEN_SETTINGS_DIALOG, 15},
      {DC_SCREEN_CIV_DIALOG, 14}, {DC_SCREEN_OPTIONS, 0}}; /* 0: every row */
  const dc_screen_t before = u->screen;
  const int selected = u->selected;
  static uint16_t plain[SCREEN_H * TEX_W];
  for (int language = 0; language < PS2_LANGUAGE_COUNT; ++language) {
    if (ps2_ui_select_language("build/disc/LANG", language) != 0)
      return -1;
    for (unsigned k = 0; k < sizeof pages / sizeof *pages; ++k) {
      int rows = 0;
      u->screen = pages[k].screen;
      u->selected = 0;
      u->popup = NULL;
      hal_compose(u);
      memcpy(plain, u->fb16, sizeof plain);
      for (int row = 0; row < ps2_menu_count(u->screen); ++row) {
        const char *text = hal_popup_text(u, row);
        if (text == NULL)
          continue;
        if (text[0] == '\0' ||
            (ps2_ui_text_lines(2, 0x12C, text) + 2) * ps2_ui_font_height(2) + 0x14 > SCREEN_H)
          return -1;
        ++rows;
        for (int corner = 0; corner < 4; ++corner) {
          int left = SCREEN_W, right = -1;
          u->popup = text;
          u->popup_x = corner & 1 ? SCREEN_W - 1 : 0;
          u->popup_y = corner & 2 ? SCREEN_H - 1 : 0;
          hal_compose(u);
          for (int i = 0; i < SCREEN_H * TEX_W; ++i)
            if (u->fb16[i] != plain[i]) {
              left = i % TEX_W < left ? i % TEX_W : left;
              right = i % TEX_W > right ? i % TEX_W : right;
            }
          if (right - left < 300 || right - left >= 320)
            return -1;
        }
        if (row == 3 + (int)k && language == 1 && getenv("AOE2DC_DUMP_MENUS") != NULL)
          hal_dump_menu(u, getenv("AOE2DC_DUMP_MENUS"), 120 + (int)k);
      }
      if (rows != (pages[k].rows != 0 ? pages[k].rows : ps2_menu_count(u->screen))) {
        fprintf(stderr, "hal: %d rows explained in screen %d\n", rows, u->screen);
        return -1;
      }
    }
  }
  u->popup = NULL;
  u->screen = before;
  u->selected = selected;
  return ps2_ui_select_language("build/disc/LANG", 0);
}
#endif

static int hal_verify_menu_music(hal_ui_t *u) {
  static const struct { uint8_t screen, net; uint16_t music; } steps[] = {
      {DC_SCREEN_TITLE, 0, 0}, {DC_SCREEN_PLAYER_SELECT, 0, 0},
      {DC_SCREEN_MAIN, 0, 0x3004}, {DC_SCREEN_MAIN, 0, 0}, {DC_SCREEN_MAIN_SINGLE, 0, 0},
      {DC_SCREEN_CAMPAIGNS, 0, 1}, {DC_SCREEN_CAM_JOAN, 0, 0},
      {DC_SCREEN_MAIN_SINGLE, 0, 0x3005}, {DC_SCREEN_MAIN, 0, 0}, {DC_SCREEN_MAIN, 1, 0x3005},
      {DC_SCREEN_MAIN, 0, 0}, {DC_SCREEN_OPTIONS, 0, 1}, {DC_SCREEN_MAIN, 0, 0x3005}};
  const dc_screen_t before = u->screen;
  hal_net_t *net = hal_net;
  hal_net_t none;
  int rc = 0;
  u->menu_music = hal_menu_heard = 0;
  for (size_t i = 0; i < sizeof steps / sizeof steps[0]; ++i) {
    u->screen = (dc_screen_t)steps[i].screen;
    hal_net = steps[i].net ? &none : NULL;
    if (hal_menu_music_next(u) != steps[i].music) {
      fprintf(stderr, "hal: menu music step %u failed\n", (unsigned)i);
      rc = -1;
    }
  }
  hal_net = net;
  u->screen = before;
  u->menu_music = hal_menu_heard = 0;
  return rc;
}

static int hal_verify_epilogues(hal_ui_t *u) {
  static const int campaigns[] = {1, 2, 3, 4, 8};
  ps2_score_summary_t summary = {.valid = 1, .player_count = 2, .active_player = 1};
  unsigned verified = 0;
  for (int language = 0; language < PS2_LANGUAGE_COUNT; ++language)
    for (unsigned c = 0; c < sizeof campaigns / sizeof campaigns[0]; ++c)
      for (int scenario = 1; scenario <= (campaigns[c] == 8 ? 7 : 6); ++scenario) {
        int sounds = 0, pictures = 0, texts = 0;
        if (hal_multimedia_begin(u, campaigns[c], scenario, language) < 0)
          return -1;
        for (size_t i = 0; i < u->ending.count; ++i) {
          const ps2_multimedia_event_t *e = &u->ending.events[i];
          if (e->kind == PS2_MULT_PICTURE) {
            hal_frame_t frame;
            if (hal_frame(&u->ending_pictures, e->frame, &frame) < 0)
              return -1;
            ++pictures;
          } else if (e->kind == PS2_MULT_SOUND) {
            if (e->cue < 0x3018 || e->cue > 0x3055)
              return -1;
            ++sounds;
          } else if (e->kind == PS2_MULT_TEXT) {
            if (e->text[0] == 0 || e->width <= 0 || e->height <= 0)
              return -1;
            ++texts;
          }
        }
        if (sounds != 1 || pictures == 0 || texts == 0 ||
            ps2_multimedia_update(&u->ending, u->ending.end) != 0 ||
            ps2_multimedia_update(&u->ending, u->ending.end + 1) != 1)
          return -1;
        ++verified;
      }
  printf("hal: %u original localized epilogues parsed, private frames/cues/deadlines verified\n",
          verified);
  for (int language = 0; language < PS2_LANGUAGE_COUNT; ++language) {
    if (hal_multimedia_begin(u, 8, 7, language) < 0 || hal_multimedia_compose(u) < 0)
      return -1;
    (void)ps2_multimedia_update(&u->ending, 400);
    if (hal_multimedia_compose(u) < 0)
      return -1;
    if (getenv("AOE2DC_DUMP_MENUS") != NULL)
      hal_dump_menu(u, getenv("AOE2DC_DUMP_MENUS"), 210 + language);
  }
  if (hal_multimedia_begin(u, 1, 1, 0) < 0)
    return -1;
  {
    const ps2_multimedia_event_t *text = &u->ending.events[0];
    ps2_multimedia_event_t *picture = NULL;
    hal_frame_t frame;
    int px = -1;
    uint16_t source = 0, background = 0;
    if (u->ending.end != 63274 || u->ending.pictures_resource != 29 ||
        u->ending.background_resource != 15 || u->ending.palette_resource != 13 ||
        text->kind != PS2_MULT_TEXT || text->x != 153 || text->y != 348 ||
        text->start != 0 || text->duration != 13913 ||
        ps2_multimedia_advance(&u->ending, 999) != 999 ||
        ps2_multimedia_advance(&u->ending, 1000) != 13913)
      return -1;
    for (size_t i = 0; i < u->ending.count; ++i)
      if (u->ending.events[i].kind == PS2_MULT_PICTURE) {
        picture = &u->ending.events[i];
        break;
      }
    if (picture == NULL || hal_frame(&u->ending_pictures, picture->frame, &frame) < 0 ||
        picture->start != 0 || picture->duration != text->duration)
      return -1;
    for (int y = 0; y < frame.h && px < 0; ++y)
      for (int x = 0; x < frame.w; ++x) {
        int dx = picture->x + x, dy = picture->y + y;
        unsigned index = frame.px[y * frame.stride + x];
        if (dx < 0 || dx >= SCREEN_W || dy < 0 || dy >= 330 || index == 255)
          continue;
        source = u->ending_lut[index];
        background = u->bg[dy * SCREEN_W + dx];
        if (abs((source >> 11) - (background >> 11)) >= 8) {
          px = dy * TEX_W + dx;
          break;
        }
      }
    if (px < 0 || hal_multimedia_compose(u) < 0 || u->fb16[px] != background)
      return -1;
    (void)ps2_multimedia_update(&u->ending, 200);
    if (hal_multimedia_compose(u) < 0 || u->fb16[px] == background ||
        u->fb16[px] == source)
      return -1;
    (void)ps2_multimedia_update(&u->ending, 400);
    if (hal_multimedia_compose(u) < 0 || u->fb16[px] != source)
      return -1;
    if (getenv("AOE2DC_DUMP_MENUS") != NULL)
      hal_dump_menu(u, getenv("AOE2DC_DUMP_MENUS"), 200);
    (void)ps2_multimedia_update(&u->ending, 13913);
    if (hal_multimedia_compose(u) < 0 || u->fb16[px] != source)
      return -1;
    (void)ps2_multimedia_update(&u->ending, 14313);
    if (hal_multimedia_compose(u) < 0 || u->fb16[px] != background ||
        ps2_multimedia_visible(picture))
      return -1;
  }
  hal_multimedia_release(u);
  hal_result_origin(DC_SCREEN_CAM_JOAN, 1, 1);
  if (dc_menu_set_achievements(&summary) < 0 ||
      dc_menu_return_screen() != DC_SCREEN_ACHIEVEMENTS)
    return -1;
  u->screen = DC_SCREEN_ACHIEVEMENTS;
  u->selected = HAL_ACH_QUIT;
  if (!hal_menu_input(u, -1, 1, 0) || u->screen != DC_SCREEN_CAMPAIGN_END ||
      dc_menu_achievements_ready() || u->ending.events == NULL ||
      !hal_menu_input(u, -1, 0, 1) || u->screen != DC_SCREEN_CAM_JOAN ||
      u->ending.events != NULL)
    return -1;
  hal_result_origin(DC_SCREEN_CAM_JOAN, 1, 0);
  if (dc_menu_set_achievements(&summary) < 0)
    return -1;
  u->screen = DC_SCREEN_ACHIEVEMENTS;
  if (!hal_menu_input(u, -1, 0, 1) || u->screen != DC_SCREEN_CAM_JOAN ||
      u->ending.events != NULL)
    return -1;
  hal_result_origin(DC_SCREEN_TUTORIAL, 7, 1);
  if (dc_menu_return_screen() != DC_SCREEN_CAMPAIGN_END)
    return -1;
  u->screen = DC_SCREEN_CAMPAIGN_END;
  if (hal_multimedia_begin(u, 8, 7, 0) < 0 ||
      !hal_menu_input(u, -1, 0, 1) || u->screen != DC_SCREEN_CREDITS ||
      u->credits.data == NULL || u->credits.rows[0].y != 480 ||
      hal_credits_update(u, 20) != 0 || u->credits.rows[0].y != 480 ||
      hal_credits_update(u, 40) != 0 || u->credits.rows[0].y != 479)
    return -1;
  for (unsigned background = 0; background < 5; ++background) {
    uint32_t time = background * 12000 + 5020;
    if ((background != 0 &&
         hal_credits_update(u, background * 12000 + 20) != 0) ||
        hal_credits_update(u, time) != 0 ||
        u->credits.background != background || hal_credits_compose(u, time) < 0)
      return -1;
    if (getenv("AOE2DC_DUMP_MENUS") != NULL)
      hal_dump_menu(u, getenv("AOE2DC_DUMP_MENUS"), 201 + (int)background);
  }
  u->credits.music_ms = 400000;
  if (hal_credits_update(u, 300020) != 0 || u->credits.last < 0 ||
      u->credits.rows[u->credits.last].y != 199 ||
      hal_credits_compose(u, 300020) < 0 || !u->credits.background_finished ||
      hal_credits_compose(u, 301020) < 0 || u->fb16[0] != 0 ||
      hal_credits_update(u, 399999) != 0 || hal_credits_update(u, 400000) != 1 ||
      !hal_menu_input(u, -1, 1, 0) || u->screen != DC_SCREEN_CAMPAIGNS ||
      u->credits.data != NULL)
    return -1;
  hal_result_origin(DC_SCREEN_CAM_JOAN, 6, 1);
  hal_multimedia_finish(u);
  if (u->screen != DC_SCREEN_CREDITS || !hal_menu_input(u, -1, 0, 1) ||
      u->screen != DC_SCREEN_CAMPAIGNS)
    return -1;
  hal_result_origin(DC_SCREEN_TUTORIAL, 7, 0);
  if (dc_menu_return_screen() != DC_SCREEN_TUTORIAL)
    return -1;
  hal_result_origin(DC_SCREEN_MAIN, 0, 0);
  if (dc_menu_set_achievements(&summary) < 0)
    return -1;
  u->screen = DC_SCREEN_ACHIEVEMENTS;
  if (!hal_menu_input(u, -1, 0, 1) || u->screen != DC_SCREEN_MAIN ||
      dc_menu_return_screen() != DC_SCREEN_MAIN)
    return -1;
  printf("hal: original epilogue fade/advance, result routing and final-mission credits verified\n");
  return 0;
}

#ifndef _arch_dreamcast
/* Every text of the menus in the five languages: inside the screen and its
 * place, whole, and not over another text or button. */
enum { HAL_TEXTS = 400 };
static struct {
  ps2_ui_text_probe_t line[HAL_TEXTS];
  char text[HAL_TEXTS][96];
  int button[HAL_TEXTS]; /* the line of a button, whose box is the button */
  int split[HAL_TEXTS];  /* the line ends inside a word */
  int count, next_button, problems, scenes, first;
  const uint16_t *screen;
  ps2_item_t item;
} hal_texts;

static void hal_texts_button(const ps2_item_t *it) {
  hal_texts.item = *it;
  hal_texts.next_button = 1;
}

/* The text of a window over the screen, where it is seen. */
static void hal_texts_place(ps2_ui_text_probe_t *line) {
  const ptrdiff_t at = line->surface->pixels - hal_texts.screen;
  const int height = line->surface->height, below = line->y + line->h - height;
  if (at <= 0 || at >= TEX_W * SCREEN_H)
    return;
  if (below > 0)
    line->h -= below;
  if (line->y < 0) {
    line->h += line->y;
    line->y = 0;
  }
  line->x += (int)(at % TEX_W);
  line->y += (int)(at / TEX_W);
  line->box_x += (int)(at % TEX_W);
  line->box_y += (int)(at / TEX_W);
}

static void hal_texts_line(const ps2_ui_text_probe_t *line) {
  int i = hal_texts.count;
  if (line->length == 0)
    return;
  if (i >= HAL_TEXTS) {
    fprintf(stderr, "hal: too many texts in a screen\n");
    ++hal_texts.problems;
    return;
  }
  hal_texts.line[i] = *line;
  hal_texts_place(&hal_texts.line[i]);
  snprintf(hal_texts.text[i], sizeof hal_texts.text[i], "%.*s", (int)line->length, line->text);
  hal_texts.button[i] = hal_texts.next_button;
  hal_texts.split[i] = line->box_w > 0 && line->text[line->length - 1] != ' ' &&
                       line->text[line->length - 1] != '-' &&
                       strchr(" \r\n", line->text[line->length]) == NULL;
  if (line->font == 5) /* its letters are those of font 4 */
    hal_texts.line[i].h = ps2_ui_font_height(4);
  if (hal_texts.next_button) {
    hal_texts.line[i].box_x = hal_texts.item.x;
    hal_texts.line[i].box_y = hal_texts.item.y;
    hal_texts.line[i].box_w = hal_texts.item.w;
    hal_texts.line[i].box_h = hal_texts.item.h;
    hal_texts.next_button = 0;
  }
  ++hal_texts.count;
}

static void hal_texts_problem(const char *scene, const char *what, int a, int b) {
  const ps2_ui_text_probe_t *t = &hal_texts.line[a];
  ++hal_texts.problems;
  printf("%s, %s: %s: \"%s\" (%d,%d %dx%d in %d,%d %dx%d)", ps2_ui_language_code(ps2_ui_language()),
         scene, what, hal_texts.text[a], t->x, t->y, t->w, t->h, t->box_x, t->box_y, t->box_w,
         t->box_h);
  if (b >= 0)
    printf(" and \"%s\" (%d,%d %dx%d)", hal_texts.text[b], hal_texts.line[b].x,
           hal_texts.line[b].y, hal_texts.line[b].w, hal_texts.line[b].h);
  putchar('\n');
}

static void hal_texts_count(hal_ui_t *u) {
  hal_texts.count = hal_texts.next_button = 0;
  hal_texts.screen = u->fb16;
  ps2_ui_text_probe = hal_texts_line;
  hal_compose(u);
  ps2_ui_text_probe = NULL;
}

/* modal: the lines before that of its title are of the screen under it.
 * hal_texts.first: the same, for a window whose first line is known. */
static void hal_texts_check(hal_ui_t *u, const char *scene, int modal) {
  int first = hal_texts.first;
  memset(hal_texts.line, 0, sizeof hal_texts.line);
  hal_texts.count = hal_texts.next_button = 0;
  hal_texts.screen = u->fb16;
  ps2_ui_text_probe = hal_texts_line;
  hal_compose(u);
  ps2_ui_text_probe = NULL;
  ++hal_texts.scenes;
  if (hal_runtime_error)
    ++hal_texts.problems;
  if (modal)
    while (first < hal_texts.count &&
           !((hal_texts.line[first].box_y == 144 || hal_texts.line[first].box_y == 176) && hal_texts.line[first].box_x >= 165 && hal_texts.line[first].box_x <= 175 &&
             hal_texts.line[first].box_w >= 290 && hal_texts.line[first].box_w <= 330))
      ++first;
  if (first == hal_texts.count) {
    printf("%s: no texts\n", scene);
    ++hal_texts.problems;
  }
  for (int i = first; i < hal_texts.count; ++i) {
    const ps2_ui_text_probe_t *a = &hal_texts.line[i];
    if (a->x < 0 || a->y < 0 || a->x + a->w > SCREEN_W || a->y + a->h > SCREEN_H)
      hal_texts_problem(scene, "out of the screen", i, -1);
    if (dc_label_foreign(hal_texts.text[i]))
      hal_texts_problem(scene, "names the PlayStation 2", i, -1);
    if (hal_texts.split[i])
      hal_texts_problem(scene, "a word split", i, -1);
    if (a->cut)
      hal_texts_problem(scene, "cut", i, -1);
    if (a->box_w > 0 && a->w > a->box_w)
      hal_texts_problem(scene, "wider than its place", i, -1);
    for (int j = first; j < hal_texts.count; ++j) {
      const ps2_ui_text_probe_t *b = &hal_texts.line[j];
      const int tails = strspn(hal_texts.text[i], "0123456789") == strlen(hal_texts.text[i])
                            ? 6 : 3; /* figures have none and are shorter */
      if (j < i && a->x < b->x + b->w && b->x < a->x + a->w && a->y + tails < b->y + b->h &&
          b->y + tails < a->y + a->h)
        hal_texts_problem(scene, "over another", i, j);
      else if (j != i && hal_texts.button[j] && a->x < b->box_x + b->box_w &&
               b->box_x < a->x + a->w && a->y + 3 < b->box_y + b->box_h &&
               b->box_y + 3 < a->y + a->h)
        hal_texts_problem(scene, "over the button", i, j);
    }
  }
  if (getenv("AOE2DC_TEXT_SHOTS") != NULL) {
    char path[512];
    FILE *f;
    snprintf(path, sizeof path, "%s/%s-%s.ppm", getenv("AOE2DC_TEXT_SHOTS"), scene,
             ps2_ui_language_code(ps2_ui_language()));
    f = fopen(path, "wb");
    if (f == NULL)
      return;
    fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int y = 0; y < SCREEN_H; ++y)
      for (int x = 0; x < SCREEN_W; ++x) {
        const uint16_t p = u->fb16[y * TEX_W + x];
        const unsigned char rgb[3] = {(unsigned char)((p >> 11) << 3),
                                      (unsigned char)(((p >> 5) & 63) << 2),
                                      (unsigned char)((p & 31) << 3)};
        fwrite(rgb, 1, 3, f);
      }
    fclose(f);
  }
}

/* The way the screen is opened and composed; every node, civilization and
 * place of the tree is in tests/ps2_tech_tree_test.c. */
static int hal_verify_tree_texts(hal_ui_t *u) {
  static const char *const names[] = {"tree", "tree help", "tree civilization", "tree list"};
  if (hal_tree_open(u, 1) < 0)
    return -1;
  for (int window = DC_TREE_NO_WINDOW; window <= DC_TREE_LIST; ++window) {
    dc_tech_tree_t *t = u->tree;
    t->window = DC_TREE_NO_WINDOW;
    t->node = -1;
    hal_texts_count(u);
    /* The names scroll under the bar, whose two texts are the last. */
    hal_texts.first = hal_texts.count - (window == DC_TREE_NO_WINDOW ? 2 : 0);
    t->window = (dc_tree_window_t)window;
    if (window == DC_TREE_HELP)
      t->node = ps2_tech_tree_find(&t->tree, PS2_TREE_BUILDING, 109);
    hal_texts_check(u, names[window], 0);
    hal_texts.first = 0;
  }
  hal_tree_close(u);
  return 0;
}

/* How it opens, composes and closes; every line of its 49 texts is in
 * tests/ps2_history_test.c. */
static int hal_verify_history(hal_ui_t *u) {
  u->screen = DC_SCREEN_MAIN;
  u->selected = 3;
  if (!hal_menu_input(u, -1, 1, 0) || u->history == NULL || u->screen != DC_SCREEN_HISTORY)
    return -1;
  for (int row = 0; row < PS2_HISTORY_ROWS; ++row) {
    dc_history_t *h = u->history;
    char scene[40];
    if (!ps2_history_has_text(row))
      continue;
    h->want = row;
    if (!hal_history_finish(u) || u->history != h || h->shown != row)
      return -1;
    h->selected = row;
    h->focus = (dc_history_focus_t)(row % 3);
    h->views[0].first = row > 13 ? row - 13 : 0;
    snprintf(scene, sizeof scene, "history %d", row);
    hal_texts_check(u, scene, 0);
  }
  if (ps2_ui_language() == 0) {
    size_t bytes = 0;
    for (int i = 0; i < HAL_MAX_BLOBS; ++i)
      bytes += u->blobs[i].data != NULL ? u->blobs[i].size : 0;
    printf("hal: History keeps %zu bytes of the menu's pictures\n", bytes);
  }
  /* the button, then once more and B */
  u->history->pointer_x = DC_HISTORY_BUTTON_X + 9;
  u->history->pointer_y = DC_HISTORY_BUTTON_Y + 9;
  for (int back = 0; back < 2; ++back) {
    if (!hal_menu_input(u, -1, !back, back) || u->history != NULL ||
        u->screen != DC_SCREEN_MAIN || u->selected != 3)
      return -1;
    if (back == 0 && (!hal_menu_input(u, -1, 1, 0) || u->history == NULL))
      return -1;
  }
  return 0;
}

/* The row of the menu, all the way down and the way out. What is written and
 * where is in tests/dc_credits_test.c. */
static int hal_verify_port_credits(hal_ui_t *u) {
  dc_credits_t *c;
  int last, stop = 0;
  u->screen = DC_SCREEN_MAIN;
  u->selected = 6;
  if (!hal_menu_input(u, -1, 1, 0) || u->port_credits == NULL ||
      u->screen != DC_SCREEN_PORT_CREDITS)
    return -1;
  c = &u->port_credits->page;
  last = dc_credits_last(c);
  if (last <= DC_CREDITS_VIEW_H) /* there is more than two pages */
    return -1;
  for (int at = 0; at < last + 100; at += 100, ++stop) {
    char scene[40];
    c->at = c->target = (float)(at < last ? at : last);
    snprintf(scene, sizeof scene, "port credits %d", stop);
    hal_texts_check(u, scene, 0);
  }
  if (hal_menu_input(u, MENU_DOWN, 0, 0)) /* the cross only moves the text */
    return -1;
  for (int back = 0; back < 2; ++back) {
    if (!hal_menu_input(u, -1, !back, back) || u->port_credits != NULL ||
        u->screen != DC_SCREEN_MAIN || u->selected != 6)
      return -1;
    if (back == 0 && (!hal_menu_input(u, -1, 1, 0) || u->port_credits == NULL))
      return -1;
  }
  for (int i = 0; i < HAL_MAX_BLOBS; ++i)
    if (u->blobs[i].data != NULL && u->blobs[i].key == (DC_CREDITS_BARS | 0x80000000u))
      return -1;
  return 0;
}

/* The choice of the aspect leads to the notice; no button passes it at once, any
 * does later, and it goes away alone. Where each thing is, in dc_credits_test.c. */
static int hal_verify_notice(hal_ui_t *u) {
  const dc_display_aspect_t aspect = dc_display_get_aspect();
  for (int button = 0; button < 2; ++button) {
    uint32_t from;
    u->screen = DC_SCREEN_ASPECT;
    u->selected = 0;
    u->request = DC_REQUEST_NONE;
    hal_quit_requested = 0;
    if (!hal_menu_input(u, -1, 1, 0) || u->screen != DC_SCREEN_NOTICE || u->notice == NULL ||
        hal_quit_requested || u->request != DC_REQUEST_ASPECT_SELECTED)
      return -1;
    from = u->notice->now_ms;
    hal_texts_check(u, "notice", 0);
    if (hal_menu_input(u, -1, 1, 0) || hal_menu_input(u, MENU_DOWN, 0, 0) ||
        hal_notice_update(u, from + DC_NOTICE_BUTTONS_MS - 1, 1) || u->notice == NULL ||
        !hal_notice_update(u, from + DC_NOTICE_BUTTONS_MS, 0))
      return -1;
    hal_texts_check(u, "notice button", 0);
    if (hal_notice_update(u, from + DC_NOTICE_MS - 1, 0) || u->notice == NULL ||
        hal_quit_requested)
      return -1;
    (void)hal_notice_update(u, from + DC_NOTICE_MS - (button ? 1 : 0), button);
    if (u->notice != NULL || !hal_quit_requested)
      return -1;
    hal_quit_requested = 0;
    u->request = DC_REQUEST_NONE;
  }
  return dc_display_set_aspect(aspect);
}

/* The screens of the game of two, with the longest names there can be. */
static int hal_verify_net_texts(hal_ui_t *u) {
  static const unsigned messages[] = {DC_NET_MENU_NO_MEMORY, 2511, 9617, 9618, 9699, 9719, 12116, 12117, 0x25C6, 0x25C9, 0x25CA,
                                      0xDF0C, 0x2649};
  dc_net_menu_t *m;
  ps2_net_game_t *g;
  const ps2_rms_config_t kept = u->settings;
  ps2_rms_config_t setup;
  char scene[80];
  if ((hal_net = calloc(1, sizeof *hal_net)) == NULL)
    return -1;
  u->screen = DC_SCREEN_MAIN;
  m = &hal_net->menu;
  g = m->game = &hal_net->game;
  hal_game_settings_init(u, PS2_RMS_MODE_RANDOM_MAP);
  setup = u->settings;
  u->settings = kept;
  setup.map_index = HAL_MAP_ANY;
  setup.player_count = 4;
  setup.population = 75;
  dc_net_menu_fix_setup(&setup);
  if (!ps2_net_setup_offered(&setup)) {
    fprintf(stderr, "hal: the settings for two are not valid\n");
    return -1;
  }
  g->setup = setup;
  snprintf(g->person.name, sizeof g->person.name, "WILLIAM WALLACE");
  snprintf(g->guest.name, sizeof g->guest.name, "MMMMMMMMMMMMMMM");
  snprintf(g->refused_name, sizeof g->refused_name, "MMMMMMMMMMMMMMM");
  hal_texts_check(u, "net way", 0);
  m->step = DC_NET_MENU_GAMES;
  m->asked = -1;
  m->now = 12000;
  hal_texts_check(u, "net address", 0);
  for (int doing = 0; doing < PS2_NET_MODEM_STATUSES; ++doing) {
    m->doing = (uint8_t)doing;
    m->step = DC_NET_MENU_CALL;
    snprintf(scene, sizeof scene, "net call %d", doing);
    if (doing < PS2_NET_MODEM_NO_MODEM)
      hal_texts_check(u, scene, 0);
    m->step = DC_NET_MENU_MESSAGE;
    m->after = DC_NET_MENU_PHONE;
    m->message = DC_NET_MENU_MODEM + (unsigned)doing;
    if (doing >= PS2_NET_MODEM_NO_MODEM)
      hal_texts_check(u, scene, 1);
  }
  m->step = DC_NET_MENU_PHONE;
  snprintf(m->number, sizeof m->number, "00000000000000000000000");
  hal_texts_check(u, "net phone", 0);
  m->step = DC_NET_MENU_GAMES;
  g->linked = 1;
  m->now = 0;
  hal_texts_check(u, "net looking", 0);
  m->now = 60000;
  hal_texts_check(u, "net none", 0);
  for (int map = 0; map < 14; ++map) {
    for (int i = 0; i < PS2_NET_FOUND; ++i) {
      g->found[i].nonce = 1;
      g->found[i].refused = i == 3 ? PS2_NET_REFUSED_DATA : PS2_NET_REFUSED_NONE;
      g->found[i].setup = setup;
      g->found[i].setup.map_index = map == 5 || map == 11 ? 0 : map;
      g->found[i].setup.game_mode = i % 3;
      snprintf(g->found[i].name, sizeof g->found[i].name, "MMMMMMMMMMMMMMM");
    }
    snprintf(scene, sizeof scene, "net games %d", map);
    hal_texts_check(u, scene, 0);
  }
  for (int self = PS2_NET_HOST; self <= PS2_NET_GUEST; ++self)
    for (int way = self == PS2_NET_HOST ? 0 : 1; way < 7; ++way) {
      g->self = (uint8_t)self;
      g->stage = way < 1 ? PS2_NET_MEETING : PS2_NET_LOBBY;
      g->count = way == 2 ? 10 : 0;
      g->agreed = 0;
      m->note = way == 3 ? 12109 : 0;
      g->saved.id = way == 4;
      g->setup.game_mode = way % 3;
      if (way == 5) {
        (void)ps2_net_game_set_ready(g, 1);
        if (self == PS2_NET_HOST) { /* as the guest says it */
          g->self = PS2_NET_GUEST;
          (void)ps2_net_game_set_ready(g, 1);
          g->self = PS2_NET_HOST;
        }
      } else if (way == 6 && self == PS2_NET_HOST) {
        g->stage = PS2_NET_MEETING;
        g->refused = PS2_NET_REFUSED_DATA;
      }
      m->step = DC_NET_MENU_SETUP;
      (void)dc_net_menu_input(m, 0, 0, 0); /* something is selected */
      g->linked = way != 0;
      if (way == 1) { /* 377F70 */
        m->line_count = 5;
        for (int i = 0; i < 5; ++i) {
          snprintf(m->line[i], sizeof *m->line,
                   i < 4 ? "%s" : "MMMMMMMMMMMMMMM: ... ;-) \xe1\xe9\xf1",
                   ps2_ui_string(i < 3 ? 12109 + (unsigned)i : 12118));
          m->rows[i] = (uint8_t)ps2_ui_text_lines(4, 312, m->line[i]);
        }
        m->line_count = 5;
        snprintf(m->text, sizeof m->text,
                 "0123456789 0123456789 0123456789 0123456789 0123456789 0123456789 ABC");
        m->cursor = (unsigned)strlen(m->text);
      } else if (way == 2)
        m->text[0] = '\0';
      snprintf(scene, sizeof scene, "net setup %d %d", self, way);
      hal_texts_check(u, scene, 0);
    }
  g->self = PS2_NET_HOST;
  g->stage = PS2_NET_LOBBY;
  g->saved.id = 0;
  /* The message is written with the keyboard of the screen. */
  m->step = DC_NET_MENU_SETUP;
  m->selected = dc_net_menu_hit(m, 60, 365);
  m->text[0] = '\0';
  if (!hal_menu_input(u, -1, 1, 0) || !hal_net->writing) {
    fprintf(stderr, "hal: the keyboard of the message does not open\n");
    return -1;
  }
  hal_compose(u);
  if (!hal_net->writing || !hal_menu_input(u, -1, 1, 0) || strcmp(m->text, "a") != 0 ||
      !hal_menu_input(u, -1, 0, 1) || m->text[0] != '\0' || !hal_net_key(u, 'h', 1) ||
      !hal_net_key(u, 13, 1) || hal_net->writing || m->text[0] != '\0' || g->line_count != 1 ||
      strcmp(g->line[0].text, "h") != 0) {
    fprintf(stderr, "hal: the message is not written\n");
    return -1;
  }
  hal_texts_check(u, "net written", 0);
  m->step = DC_NET_MENU_EJECT;
  hal_texts_check(u, "net eject", 1);
  m->links.card = "MMMMMMMMMMMMMMM";
  m->step = DC_NET_MENU_KEEP;
  hal_texts_check(u, "net keep", 1);
  m->step = DC_NET_MENU_ANEW;
  hal_texts_check(u, "net anew", 1);
  { /* 37EA10: asked, and then only what is not of a player is as at first */
    ps2_rms_config_t now = g->setup;
    now.map_index = 9;
    now.population = 200;
    now.game_mode = PS2_RMS_MODE_REGICIDE;
    now.player_count = 4;
    now.player_civ = 6;
    dc_net_menu_set_setup(m, &now);
    if (g->setup.map_index != 9 || g->setup.population != 200 || g->setup.player_civ != 6 ||
        !hal_menu_input(u, -1, 0, 1) || m->step != DC_NET_MENU_SETUP || g->setup.map_index != 9 ||
        !hal_menu_input(u, -1, 1, 0) || m->step != DC_NET_MENU_ANEW ||
        !hal_menu_input(u, -1, 1, 0) || m->step != DC_NET_MENU_SETUP || g->setup.map_index != 3 ||
        g->setup.population != 50 || g->setup.game_mode != PS2_RMS_MODE_RANDOM_MAP ||
        g->setup.player_count != 4 || g->setup.player_civ != 6) {
      fprintf(stderr, "hal: the first settings of a game of two do not come back\n");
      return -1;
    }
  }
  m->step = DC_NET_MENU_MESSAGE;
  for (int after = DC_NET_MENU_WAY; after <= DC_NET_MENU_SETUP; ++after)
    for (size_t i = 0; i < sizeof messages / sizeof *messages; ++i) {
      m->after = (dc_net_menu_step_t)after;
      m->message = messages[i];
      snprintf(scene, sizeof scene, "net message %d %u", after, messages[i]);
      hal_texts_check(u, scene, 1);
    }
  free(hal_net);
  hal_net = NULL;
  return 0;
}

static int hal_card_test[2];
static int hal_card_test_present(void *context) { (void)context; return hal_card_test[0]; }
static int hal_card_test_room(void *context) { (void)context; return hal_card_test[1]; }
static int hal_card_test_none(void *context) { (void)context; return 0; }

static int hal_verify_texts(hal_ui_t *u) {
  static const int sizes[] = {120, 144, 168}, victories[] = {0, 1, 7, 8};
  static const unsigned save_messages[] = {50112, 50118, 50121, 50126, 50127, 50130, 50132,
                                           50137, 50143, 50147, 50150, 50151};
  static const unsigned player_errors[] = {50112, 50118, 50121};
  const ps2_rms_config_t settings = u->settings;
  const dc_options_t options = hal_options;
  char scene[80];
  dc_saves_entry_t *entries = calloc(DC_SAVES_ROWS, sizeof *entries);
  ps2_player_profiles_t *profiles = malloc(sizeof *profiles);
  const ps2_player_profile_t player = hal_player;
  const int ready = hal_player_ready, state = hal_profiles_state, index = hal_player_index;
  const int free_kb = hal_profile_free_kb;
  ps2_score_summary_t *sm = calloc(1, sizeof *sm);
  int rc = -1;
  memset(&hal_texts, 0, sizeof hal_texts);
  if (entries == NULL || sm == NULL || profiles == NULL)
    goto done;
  *profiles = hal_profiles;
  for (int language = 0; language < PS2_LANGUAGE_COUNT; ++language) {
    if (ps2_ui_select_language(u->language_directory, language) < 0)
      goto done;
    hal_player_ready = 1;
    snprintf(hal_player.name, sizeof hal_player.name, "WILLIAM WALLACE");
    for (int screen = DC_SCREEN_CAM_JOAN; screen <= DC_SCREEN_TUTORIAL; ++screen) {
      static const char *const names[] = {"", "", "", "", "", ""};
      ps2_menu_set_scenarios((dc_screen_t)screen, names, 6); /* every mission in view */
    }
    for (int screen = DC_SCREEN_MAIN; screen < DC_SCREEN_COUNT; ++screen) {
      const int count = screen == DC_SCREEN_ASPECT ? 2 : ps2_menu_count((dc_screen_t)screen);
      if (screen == DC_SCREEN_CAMPAIGN_END || screen == DC_SCREEN_CREDITS ||
          screen == DC_SCREEN_KONAMI || screen == DC_SCREEN_ACHIEVEMENTS ||
          screen == DC_SCREEN_PLAYER_SELECT || screen == DC_SCREEN_HISTORY ||
          screen == DC_SCREEN_PORT_CREDITS || screen == DC_SCREEN_NOTICE)
        continue; /* below */
      u->screen = (dc_screen_t)screen;
      for (int i = 0; i < count || i == 0; ++i) {
        ps2_item_t item;
        if (count > 0 && ps2_menu_item(u->screen, i, &item) == 0 && (item.w == 0 || item.h == 0))
          continue;
        u->selected = i;
        u->status[0] = '\0';
        snprintf(scene, sizeof scene, "screen %d item %d", screen, i);
        hal_texts_check(u, scene, 0);
      }
    }
    u->screen = DC_SCREEN_CAMPAIGNS;
    for (int i = 0; i < 5; ++i) {
      u->selected = i;
      u->briefing_page = 0;
      while (hal_briefing_turn(u) && u->briefing_page > 0) {
        snprintf(scene, sizeof scene, "briefing %d page %d", i, u->briefing_page);
        hal_texts_check(u, scene, 0);
      }
    }
    u->screen = DC_SCREEN_OPTIONS;
    u->selected = ps2_menu_count(u->screen) - 2;
    for (int i = 0; i < DC_VIDEO_COUNT; ++i) {
      const int before = hal_options.video;
      hal_options.video = i;
      snprintf(scene, sizeof scene, "resolution %d", i);
      hal_texts_check(u, scene, 0);
      dc_video_ask_open(&u->video_ask, i, (uint32_t)hal_now_ms());
      snprintf(scene, sizeof scene, "keep resolution %d", i);
      hal_texts_check(u, scene, 1);
      u->video_ask.active = 0;
      hal_options.video = before;
    }
    hal_place_open(u);
    hal_texts_check(u, "adjust screen", 0);
    if (getenv("AOE2DC_DUMP_MENUS") != NULL)
      hal_dump_menu(u, getenv("AOE2DC_DUMP_MENUS"), 230 + ps2_ui_language());
    u->place.active = 0;
    u->selected = 0;
    { /* the card before the intros: without one, full, and "put one" */
      static const dc_boot_card_io_t io = {NULL, hal_card_test_present, hal_card_test_room,
                                           hal_card_test_none, hal_card_test_none};
      u->screen = DC_SCREEN_ASPECT;
      for (int state = 0; state < 4; ++state) {
        hal_card_test[0] = state > 0;
        hal_card_test[1] = state == 1 ? 0 : -1;
        if ((u->card = calloc(1, sizeof *u->card)) == NULL)
          goto done;
        dc_boot_card_open(u->card, &io, hal_card_system_blocks());
        (void)hal_card_update(u);
        if (state == 3)
          (void)hal_card_input(u, -1, 0, 1);
        snprintf(scene, sizeof scene, "boot card %d", state);
        hal_texts_check(u, scene, 0);
        hal_card_close(u);
      }
      u->selected = 0;
    }
    { /* the campaign that a disc without its data cannot start */
      u->screen = DC_SCREEN_CAMPAIGNS;
      snprintf(u->status, sizeof u->status, "%s", ps2_ui_string(1103));
      hal_texts_check(u, "campaign error", 0);
      u->status[0] = '\0';
    }
    for (int k = 0; k <= HAL_MAP_ANY; ++k) { /* each choice of the random map screens */
      static const dc_screen_t screens[3] = {DC_SCREEN_GAME_SETTINGS, DC_SCREEN_SETTINGS_DIALOG,
                                             DC_SCREEN_CIV_DIALOG};
      u->settings.map_index = k;
      u->settings.map_size = sizes[k % 3];
      u->settings.difficulty = k % 5;
      u->settings.resources = k % 4;
      u->settings.reveal_map = k % 3;
      u->settings.starting_age = k % 6 == 0 ? 0 : k % 6 + 1;
      u->settings.victory = victories[k % 4];
      u->settings.victory_time = 15000 - k % 7 * 2000;
      u->settings.victory_score = 14000;
      u->settings.population = 200;
      u->settings.game_mode = k % 3;
      u->settings.player_count = 4;
      u->settings.all_techs = k & 1;
      for (int slot = 0; slot < 4; ++slot) {
        *hal_slot_civ(u, slot) = (k + slot) % 14;
        u->settings.player_team[slot] = slot + 1;
      }
      ps2_menu_set_dialog(u->settings.victory, u->settings.game_mode);
      u->settings.team_together = k & 1;
      u->settings.lock_teams = k >> 1 & 1;
      for (int i = 0; i < 3; ++i) {
        u->screen = screens[i];
        snprintf(scene, sizeof scene, "settings %d of screen %d", k, (int)screens[i]);
        hal_texts_check(u, scene, 0);
      }
      { /* the objectives: nothing cut */
        char text[1024];
        hal_game_summary(&u->settings, text, sizeof text);
        if (strlen(text) + 1 >= sizeof text || strchr(text, '%') != NULL ||
            strstr(text, hal_map_text(k)) == NULL) {
          fprintf(stderr, "hal: wrong objectives of a random game: %s\n", text);
          ++hal_texts.problems;
        }
      }
    }
    u->settings = settings;
    ps2_menu_set_dialog(settings.victory, settings.game_mode);
    /* The score of a long game, with four players and with one. */
    memset(sm, 0, sizeof *sm);
    sm->valid = 1;
    sm->player_count = 5;
    sm->active_player = 1;
    sm->elapsed_ms = 359999000u;
    for (int p = 1; p < 5; ++p) {
      sm->present[p] = 1;
      sm->status[p] = p == 1 ? 1 : 2;
      sm->color[p] = (uint8_t)(p - 1);
      sm->team[p] = (uint8_t)(p + 1);
      sm->civilization[p] = (uint8_t)(p * 3 - 1);
      sm->history[p].count = 2;
      sm->history[p].interval = 30;
      sm->history[p].samples[0] = (ps2_score_sample_t){30, 30};
      sm->history[p].samples[1] = (ps2_score_sample_t){30, 30};
      snprintf(sm->name[p], sizeof sm->name[p], "%s",
               p == 1 ? "WILLIAM WALLACE" : "Friedrich Barbarossa");
      ps2_score_init(&sm->score[p]);
      for (int i = 0; i < PS2_SCORE_ENTRY_COUNT; ++i) {
        sm->score[p].entries[i].value_a = 99999.0f - (float)p;
        sm->score[p].entries[i].points = 4000 - p;
      }
      sm->score[p].total = 99999 - p;
    }
    if (dc_menu_set_achievements(sm) != 0)
      goto done;
    u->screen = DC_SCREEN_ACHIEVEMENTS;
    for (int tab = 1; tab <= HAL_ACH_TABS; ++tab) {
      u->ach_tab = tab;
      snprintf(scene, sizeof scene, "score page %d", tab);
      hal_texts_check(u, scene, 0);
    }
    u->ach_tab = 1;
    /* Choosing the player, with every question and message. */
    u->screen = DC_SCREEN_PLAYER_SELECT;
    memset(&hal_profiles, 0, sizeof hal_profiles);
    hal_profiles.count = 14;
    for (unsigned i = 0; i < hal_profiles.count; ++i)
      snprintf(hal_profiles.profiles[i].name, sizeof hal_profiles.profiles[i].name,
               "WILLIAM WALLACE");
    snprintf(u->player_name, sizeof u->player_name, "WILLIAM WALLACE");
    u->player_cursor = 15;
    u->keyboard_open = 0;
    hal_player_index = 0;
    for (int mode = 0; mode < 3; ++mode) {
      u->player_from_menu = mode > 0;
      u->player_delete = mode > 1;
      for (int card = -1; card < 2; ++card) {
        hal_profiles_state = card;
        hal_profile_free_kb = 100;
        u->player_modal = HAL_PLAYER_NONE;
        snprintf(scene, sizeof scene, "players %d card %d", mode, card);
        hal_texts_check(u, scene, 0);
      }
    }
    for (int modal = HAL_PLAYER_NAME; modal <= HAL_PLAYER_ERROR; ++modal)
      for (size_t i = 0; i < (modal == HAL_PLAYER_ERROR ? 3u : 1u); ++i) {
        u->player_modal = (unsigned)modal;
        u->player_error = player_errors[i];
        snprintf(scene, sizeof scene, "player question %d-%d", modal, (int)i);
        hal_texts_check(u, scene, 1);
      }
    u->player_modal = HAL_PLAYER_NONE;
    /* The saved games: the longest names of campaigns, modes and maps. */
    for (int i = 0; i < DC_SAVES_ROWS; ++i) {
      const dc_saves_view_t view = {88, 12, 28, 20, 48, 58, {0, 0}, 0.0f, 0.0f};
      entries[i].blocks = 200;
      entries[i].valid = i != 12;
      entries[i].info.campaign = i < 5 ? i : -1;
      entries[i].info.scenario = i == 4 ? 6 : 5;
      entries[i].info.rms.game_mode = i % 3;
      entries[i].info.rms.map_index = (i * 3) % ps2_rms_map_count();
      memcpy(entries[i].info.ui, &view, sizeof view);
    }
    {
      dc_saves_t saves;
      memset(&saves, 0, sizeof saves);
      saves.entries = entries;
      saves.count = DC_SAVES_ROWS;
      saves.free_blocks = 200;
      saves.need_blocks = 200;
      snprintf(saves.place, sizeof saves.place, "A1");
      u->screen = DC_SCREEN_MAIN_SINGLE;
      u->saves = &saves;
      for (int mode = DC_SAVES_SAVE; mode <= DC_SAVES_DELETE; ++mode) {
        saves.mode = (dc_saves_mode_t)mode;
        saves.step = DC_SAVES_LIST;
        saves.selected = 0;
        snprintf(scene, sizeof scene, "saves %d", mode);
        hal_texts_check(u, scene, 0);
        saves.free_blocks = -1;
        hal_texts_check(u, scene, 0);
        saves.free_blocks = 200;
        for (int step = DC_SAVES_ASK_LOAD; step <= DC_SAVES_DELETING; ++step)
          for (int i = 0; i < DC_SAVES_ROWS - 1; ++i) {
            saves.step = (dc_saves_step_t)step;
            saves.target = i;
            saves.info = entries[i].info;
            snprintf(scene, sizeof scene, "saves %d question %d of %d", mode, step, i);
            hal_texts_check(u, scene, 1);
          }
        saves.step = DC_SAVES_MESSAGE;
        for (size_t i = 0; i < sizeof save_messages / sizeof save_messages[0]; ++i) {
          saves.message = save_messages[i];
          snprintf(scene, sizeof scene, "saves %d message %u", mode, save_messages[i]);
          hal_texts_check(u, scene, 1);
        }
      }
      u->saves = NULL;
    }
    if (hal_verify_net_texts(u) < 0)
      goto done;
    if (hal_verify_notice(u) < 0) {
      fprintf(stderr, "hal: the notice of the port does not open, wait or close\n");
      goto done;
    }
    if (hal_verify_port_credits(u) < 0) {
      fprintf(stderr, "hal: the credits of the port do not open, move or close\n");
      goto done;
    }
    if (hal_verify_history(u) < 0) {
      fprintf(stderr, "hal: the History screen failed\n");
      goto done;
    }
    if (hal_verify_tree_texts(u) < 0)
      goto done;
  }
  printf("hal: %d screens with their texts, %d problems\n", hal_texts.scenes, hal_texts.problems);
  rc = hal_texts.problems == 0 ? 0 : -1;
done:
  if (profiles != NULL)
    hal_profiles = *profiles;
  hal_player = player;
  hal_player_ready = ready;
  hal_profiles_state = state;
  hal_player_index = index;
  hal_profile_free_kb = free_kb;
  hal_options = options;
  hal_publish_scenarios(u);
  u->settings = settings;
  u->screen = DC_SCREEN_MAIN;
  u->selected = 0;
  u->player_modal = HAL_PLAYER_NONE;
  u->player_from_menu = u->player_delete = 0;
  memset(&hal_ach_summary, 0, sizeof hal_ach_summary);
  free(entries);
  free(profiles);
  free(sm);
  if (ps2_ui_select_language(u->language_directory, 0) < 0)
    rc = -1;
  return rc;
}

typedef struct {
  uint8_t data[2][PS2_PLAYER_PROFILE_FILE_MAX];
  size_t size[2];
  int writes, fail_write;
} hal_profile_test_storage_t;

static int hal_profile_test_read(void *context, int slot, uint8_t *out,
                                  size_t capacity, size_t *size) {
  hal_profile_test_storage_t *storage = context;
  if (storage->size[slot] == 0)
    return 0;
  if (storage->size[slot] > capacity)
    return -1;
  *size = storage->size[slot];
  memcpy(out, storage->data[slot], *size);
  return 1;
}

static int hal_profile_test_write(void *context, int slot,
                                   const uint8_t *data, size_t size) {
  hal_profile_test_storage_t *storage = context;
  if (storage->fail_write || size > sizeof storage->data[slot])
    return -1;
  memcpy(storage->data[slot], data, size);
  storage->size[slot] = size;
  ++storage->writes;
  return 0;
}

/* Options opens it; without a keyboard only its message. */
static int hal_verify_hotkeys(hal_ui_t *u) {
  const ps2_hotkeys_t saved = *dc_hotkeys_current();
  const int row = ps2_hotkey_index(PS2_HOTKEY_UNIT, 5);
  int rc = -1;
  u->screen = DC_SCREEN_OPTIONS;
  u->selected = 1;
  if (!hal_menu_input(u, -1, 1, 0) || u->hotkeys == NULL ||
      u->hotkeys->dialog != DC_HOTKEYS_NO_KEYBOARD)
    return -1;
  hal_compose(u);
  if (hal_runtime_error || !hal_menu_input(u, -1, 0, 1) || u->hotkeys != NULL ||
      u->screen != DC_SCREEN_OPTIONS)
    return -1;
  hal_hotkeys_open(u, 1);
  if (u->hotkeys == NULL)
    return -1;
  hal_compose(u);
  hal_menu_input(u, MENU_RIGHT, 0, 0);
  hal_menu_input(u, -1, 1, 0);
  for (int i = 0; i < 40 && u->hotkeys->items[u->hotkeys->lists[1].selected] != row; ++i)
    hal_menu_input(u, MENU_DOWN, 0, 0);
  hal_menu_input(u, -1, 1, 0);
  if (!hal_runtime_error && u->hotkeys->capture && dc_hotkeys_key(u->hotkeys, 'J', 0, 0)) {
    hal_compose(u);
    hal_menu_input(u, -1, 0, 1);
    hal_menu_input(u, -1, 0, 1);
    rc = u->hotkeys == NULL && dc_hotkeys_current()->key[row] == 'J' ? 0 : -1;
  }
  hal_compose(u);
  *dc_hotkeys_current() = saved;
  return hal_runtime_error ? -1 : rc;
}

/* The resolution: No and B go back, Yes keeps it even if the options are left with B. */
static int hal_verify_video(hal_ui_t *u) {
  const dc_options_t saved = hal_options;
  const int row = ps2_menu_count(DC_SCREEN_OPTIONS) - 2;
  int rc = -1;
  hal_options.video = DC_VIDEO_NORMAL;
  u->options_before = hal_options;
  (void)dc_video_set(DC_VIDEO_NORMAL);
  for (int way = 0; way < 3; ++way) { /* the button that has the focus, B, Yes */
    u->screen = DC_SCREEN_OPTIONS;
    u->selected = row;
    if (!hal_menu_input(u, way == 0 ? MENU_RIGHT : -1, way != 0, 0) || !u->video_ask.active ||
        hal_options.video != DC_VIDEO_FULL || dc_video_mode() != DC_VIDEO_FULL)
      goto done;
    hal_compose(u);
    if (hal_runtime_error || u->video_left < 9)
      goto done;
    if (way == 2 && !hal_menu_input(u, MENU_LEFT, 0, 0))
      goto done;
    if (!hal_menu_input(u, -1, way != 1, way == 1) || u->video_ask.active ||
        u->screen != DC_SCREEN_OPTIONS || u->selected != row ||
        hal_options.video != (way == 2 ? DC_VIDEO_FULL : DC_VIDEO_NORMAL) ||
        dc_video_mode() != hal_options.video)
      goto done;
  }
  if (hal_menu_input(u, -1, 0, 1) && u->screen == DC_SCREEN_MAIN &&
      hal_options.video == DC_VIDEO_FULL)
    rc = 0;
done:
  u->video_ask.active = 0;
  (void)dc_options_apply(&saved);
  if (rc < 0)
    fprintf(stderr, "hal: the question of the resolution failed\n");
  return rc;
}

/* Adjust Screen, and the rows that the options of a game had alone. */
static int hal_verify_place(hal_ui_t *u) {
  const dc_options_t saved = hal_options;
  int rc = -1;
  hal_options.screen_x = hal_options.screen_y = hal_options.game_speed = 0;
  hal_options.garrison_button = hal_options.trigger_clicks = 0;
  u->options_before = hal_options;
  for (int way = 0; way < 3; ++way) { /* B, Cancel and OK */
    u->screen = DC_SCREEN_OPTIONS;
    u->selected = 2;
    if (!hal_menu_input(u, -1, 1, 0) || !u->place.active || !hal_menu_input(u, MENU_DOWN, 0, 0) ||
        !hal_menu_input(u, -1, 1, 0) || hal_options.screen_y != -1 ||
        !hal_menu_input(u, MENU_RIGHT, 0, 0) || !hal_menu_input(u, -1, 1, 0) ||
        hal_options.screen_x != 1)
      goto done;
    hal_compose(u);
    if (hal_runtime_error || hal_place_hold(u, 1, 1000) || hal_place_hold(u, 1, 1200) ||
        !hal_place_hold(u, 1, 1250) || hal_options.screen_x != 2 || hal_place_hold(u, 0, 1300))
      goto done;
    u->place.selected = way == 1 ? 6 : 5;
    if (!hal_menu_input(u, -1, way != 0, way == 0) || u->place.active ||
        u->screen != DC_SCREEN_OPTIONS || hal_options.screen_x != (way == 2 ? 2 : 0) ||
        hal_options.screen_y != (way == 2 ? -1 : 0))
      goto done;
  }
  u->selected = 7;
  if (!hal_menu_input(u, MENU_LEFT, 0, 0) || hal_options.game_speed != DC_GAME_SPEED_SLOW ||
      !hal_menu_input(u, -1, 1, 0) || !hal_menu_input(u, -1, 1, 0) ||
      hal_options.game_speed != DC_GAME_SPEED_FAST)
    goto done;
  u->selected = 8;
  hal_menu_input(u, -1, 1, 0);
  u->selected = 9;
  hal_menu_input(u, -1, 1, 0);
  if (hal_options.garrison_button && hal_options.trigger_clicks && /* B undoes them, not the place */
      hal_menu_input(u, -1, 0, 1) && !hal_options.garrison_button && !hal_options.trigger_clicks &&
      hal_options.game_speed == 0 && hal_options.screen_x == 2)
    rc = 0;
done:
  u->place.active = 0;
  (void)dc_options_apply(&saved);
  if (rc < 0)
    fprintf(stderr, "hal: Adjust Screen or the new rows of the options failed\n");
  return rc;
}

static int hal_verify_player_flow(hal_ui_t *u) {
  hal_profile_test_storage_t *storage = calloc(1, sizeof(*storage));
  ps2_player_profiles_t *previous = malloc(sizeof(*previous));
  ps2_player_profile_t previous_player = hal_player;
  ps2_player_profiles_io_t previous_io = hal_profiles_io;
  dc_options_t previous_options = hal_options;
  int previous_ready = hal_player_ready, previous_index = hal_player_index;
  int previous_slot = hal_profiles_slot, previous_state = hal_profiles_state;
  int previous_quit = hal_quit_requested;
  char previous_name[sizeof hal_player_saved_name];
  int rc = -1;
  memcpy(previous_name, hal_player_saved_name, sizeof previous_name);
  if (storage == NULL || previous == NULL)
    goto done;
  *previous = hal_profiles;
  memset(&hal_profiles, 0, sizeof hal_profiles);
  hal_profiles_io = (ps2_player_profiles_io_t){
      storage, hal_profile_test_read, hal_profile_test_write};
  hal_player_ready = 0;
  hal_player_index = -1;
  hal_quit_requested = 0;
  hal_player_select(u, 0, 0);
  if (hal_menu_input(u, -1, 0, 1) || u->screen != DC_SCREEN_PLAYER_SELECT ||
      !hal_menu_input(u, -1, 1, 0) || u->player_modal != HAL_PLAYER_NAME ||
      !hal_menu_input(u, -1, 0, 1) || u->player_modal != HAL_PLAYER_NONE)
    goto done;
  hal_menu_input(u, -1, 1, 0);
  hal_menu_input(u, -1, 1, 0);
  hal_compose(u);
  if (!u->keyboard_open || hal_runtime_error || u->keyboard_resource != 115)
    goto done;
  unsigned cyan = 0;
  for (int y = 0; y < 157; ++y)
    for (int x = 0; x < 447; ++x) {
      uint16_t pixel = u->fb16[y * TEX_W + x];
      cyan += (pixel & 0xf800) == 0 && ((pixel >> 5) & 63) > 10 &&
              (pixel & 31) > 7;
    }
  if (cyan > 10 || !hal_menu_input(u, -1, 1, 0) ||
      strcmp(u->player_name, "a") != 0)
    goto done;
  hal_player_key(u, 0x11, 1);
  hal_player_hit(u, 6 + 7 * 29 + 5, 6 + 3 * 29 + 5);
  hal_menu_input(u, -1, 1, 0);
  if (strcmp(u->player_name, "aZ") != 0)
    goto done;
  hal_player_key(u, 0x13, 1);
  hal_compose(u);
  if (u->keyboard_resource != 162)
    goto done;
  hal_player_input(u, -1, 0, 1);
  if (u->keyboard_page != 1)
    goto done;
  hal_player_key(u, 0x11, 1);
  hal_player_key(u, 0x12, 1);
  hal_menu_input(u, -1, 1, 0);
  if (u->keyboard_accent != 'a' || strcmp(u->player_name, "aZ") != 0)
    goto done;
  int accent_column = 2;
  while (accent_column < 15 &&
         (ps2_ui_keyboard_key(0, 'a', accent_column, 0) & 255) < 0xc0)
    ++accent_column;
  if (accent_column >= 15)
    goto done;
  u->keyboard_column = accent_column;
  hal_menu_input(u, -1, 1, 0);
  if (strlen(u->player_name) != 3 || u->keyboard_accent != 0 ||
      (uint8_t)u->player_name[2] < 0xc0)
    goto done;
  hal_player_key(u, 0x12, 1);
  { /* 339C90: L, R, X and Y do as the keys of the screen */
    const int page = u->keyboard_page, accents = u->keyboard_accents;
    const size_t length = strlen(u->player_name);
    if (!hal_keyboard_press(u, hal_keyboard_button(HAL_PAD_L)) || u->keyboard_page == page ||
        !hal_keyboard_press(u, hal_keyboard_button(HAL_PAD_L)) || u->keyboard_page != page ||
        !hal_keyboard_press(u, hal_keyboard_button(HAL_PAD_R)) || u->keyboard_accents == accents ||
        !hal_keyboard_press(u, hal_keyboard_button(HAL_PAD_R)) || u->keyboard_accents != accents ||
        !hal_keyboard_press(u, hal_keyboard_button(CONT_X)) ||
        strlen(u->player_name) != length + 1 || u->player_name[length] != ' ' ||
        !hal_player_key(u, 8, 1) || hal_keyboard_button(CONT_Y) != 0x10 ||
        hal_keyboard_button(CONT_A) != 0)
      goto done;
  }
  while (strlen(u->player_name) < PS2_PLAYER_KEYBOARD_LIMIT)
    if (!hal_player_key(u, 'z', 1))
      goto done;
  if (hal_player_key(u, 'x', 1))
    goto done;
  while (strlen(u->player_name) < PS2_PLAYER_NAME_LIMIT)
    if (!hal_player_key(u, 'x', 0))
      goto done;
  if (hal_player_key(u, 'z', 0) || !hal_player_key(u, 8, 0) ||
      !hal_player_key(u, 0x81a9, 0) || !hal_player_key(u, 0x7f, 0) ||
      !hal_player_key(u, 'z', 0) || strlen(u->player_name) != 11)
    goto done;
  if (getenv("AOE2DC_DUMP_MENUS") != NULL) {
    hal_compose(u);
    hal_dump_menu(u, getenv("AOE2DC_DUMP_MENUS"), 210);
  }
  hal_player_key(u, 0x10, 1);
  if (u->keyboard_open || hal_player_ready || storage->writes)
    goto done;
  hal_player_key(u, 13, 0);
  if (u->player_modal != HAL_PLAYER_CONFIRM_NAME || hal_player_ready)
    goto done;
  hal_menu_input(u, -1, 0, 1);
  if (u->player_modal != HAL_PLAYER_NAME)
    goto done;
  hal_player_key(u, 13, 0);
  hal_menu_input(u, -1, 1, 0);
  if (u->screen != DC_SCREEN_MAIN || !hal_player_ready || hal_player_index != -1 ||
      storage->writes != 0 || hal_options.sound_volume != 50 ||
      hal_options.music_volume != 35 || hal_options.scroll_speed != 50 ||
      u->records[0].status[0] != 2 || u->scenario_counts[0] != 1)
    goto done;
  hal_player.progress.unlocked[0] = 1;
  hal_player.progress.status[0][0] = 1;
  hal_player.progress.status[0][1] = 2;
  u->screen = DC_SCREEN_MAIN_PLAYER; u->selected = 0;
  hal_menu_input(u, -1, 1, 0);
  hal_menu_input(u, -1, 0, 1);
  if (storage->writes || u->screen != DC_SCREEN_MAIN_PLAYER)
    goto done;
  u->selected = 0;
  hal_menu_input(u, -1, 1, 0);
  hal_compose(u);
  hal_menu_input(u, -1, 1, 0);
  if (storage->writes != 1 || hal_profiles.count != 1 || hal_player_index != 0)
    goto done;
  /* The Save button beside the missions of a campaign, and back to them. */
  for (int answer = 0; answer < 2; ++answer) {
    u->screen = DC_SCREEN_TUTORIAL;
    u->selected = ps2_menu_scenario_count(u->screen) + 1;
    hal_menu_input(u, -1, 1, 0);
    if (u->player_modal != HAL_PLAYER_CONFIRM_SAVE)
      goto done;
    hal_compose(u);
    hal_menu_input(u, -1, answer, !answer);
    if (storage->writes != 1 + answer || u->screen != DC_SCREEN_TUTORIAL ||
        u->selected != ps2_menu_scenario_count(u->screen) + 1 || u->player_returns)
      goto done;
  }
  storage->fail_write = 1;
  u->screen = DC_SCREEN_MAIN_PLAYER; u->selected = 0;
  hal_menu_input(u, -1, 1, 0);
  hal_menu_input(u, -1, 1, 0);
  if (u->player_modal != HAL_PLAYER_ERROR || hal_profiles.count != 1 ||
      storage->writes != 2 || hal_profiles.generation != 2)
    goto done;
  storage->fail_write = 0;
  hal_player_select(u, 1, 0);
  u->selected = 1;
  hal_menu_input(u, -1, 1, 0);
  hal_player_key(u, 13, 0);
  if (strcmp(u->player_name, ps2_ui_string(50006)) != 0)
    goto done;
  hal_menu_input(u, -1, 1, 0);
  if (hal_player.progress.unlocked[0] != 0 || u->records[0].status[0] != 2 ||
      storage->writes != 2 || u->scenario_counts[0] != 1)
    goto done;
  if (hal_player_store() < 0 || hal_profiles.count != 2)
    goto done;
  hal_player_select(u, 1, 0);
  hal_menu_input(u, -1, 1, 0);
  hal_menu_input(u, -1, 0, 1);
  if (hal_player_index != 1)
    goto done;
  u->selected = 0;
  hal_menu_input(u, -1, 1, 0);
  hal_menu_input(u, -1, 1, 0);
  if (hal_player_index != 0 || hal_player.progress.unlocked[0] != 1 ||
      u->scenario_counts[0] != 2 || u->records[0].status[0] != 1)
    goto done;
  u->screen = DC_SCREEN_MAIN_PLAYER; u->selected = 3;
  hal_menu_input(u, -1, 1, 0);
  u->player_name[0] = '\0'; u->player_cursor = 0;
  for (const char *p = "Renamed"; *p != '\0'; ++p)
    hal_player_key(u, *p, 0);
  hal_player_key(u, 13, 0);
  hal_menu_input(u, -1, 1, 0);
  if (strcmp(hal_player.name, "Renamed") != 0 ||
      hal_player.progress.unlocked[0] != 1 || hal_player_store() < 0 ||
      hal_profiles.count != 2 || strcmp(hal_profiles.profiles[0].name, "Renamed") != 0)
    goto done;
  u->screen = DC_SCREEN_MAIN_PLAYER; u->selected = 2;
  hal_menu_input(u, -1, 1, 0);
  hal_menu_input(u, -1, 1, 0);
  hal_compose(u);
  hal_menu_input(u, -1, 0, 1);
  if (hal_profiles.count != 2)
    goto done;
  u->selected = 0;
  hal_menu_input(u, -1, 1, 0);
  hal_menu_input(u, -1, 1, 0);
  if (hal_profiles.count != 1 || hal_player_index != -1 ||
      strcmp(hal_player.name, "Renamed") != 0)
    goto done;
  { /* Save and Reset of the random game */
    storage->fail_write = 0;
    hal_game_settings_init(u, PS2_RMS_MODE_REGICIDE);
    if (u->settings.map_index != 3 || u->settings.map_size != 120 ||
        u->settings.difficulty != 3 || u->settings.population != 50)
      goto done;
    u->screen = DC_SCREEN_GAME_SETTINGS;
    u->settings.map_index = HAL_MAP_ANY;
    u->settings.ai_civ = 7;
    u->settings.victory_score = 12000;
    const int writes = storage->writes;
    u->selected = 11;
    if (!hal_menu_input(u, -1, 1, 0) || u->player_modal != HAL_PLAYER_CONFIRM_SAVE ||
        !hal_menu_input(u, -1, 1, 0) || storage->writes != writes + 1 ||
        u->screen != DC_SCREEN_GAME_SETTINGS || u->selected != 11)
      goto done;
    u->settings.ai_civ = 2; /* not saved */
    if (hal_profiles_reload() < 0 || hal_player_index < 0 ||
        hal_player_activate(u, &hal_profiles.profiles[hal_player_index], hal_player_index) < 0)
      goto done;
    hal_game_settings_init(u, PS2_RMS_MODE_REGICIDE);
    if (u->settings.map_index != HAL_MAP_ANY || u->settings.ai_civ != 7 ||
        u->settings.victory_score != 12000 || u->settings.game_mode != PS2_RMS_MODE_REGICIDE)
      goto done;
    u->screen = DC_SCREEN_GAME_SETTINGS;
    u->selected = 10;
    if (!hal_menu_input(u, -1, 1, 0) || u->player_modal != HAL_PLAYER_CONFIRM_RESET)
      goto done;
    hal_compose(u);
    if (hal_runtime_error || !hal_menu_input(u, -1, 0, 1) || u->settings.ai_civ != 7 ||
        u->screen != DC_SCREEN_GAME_SETTINGS || u->selected != 10)
      goto done;
    if (!hal_menu_input(u, -1, 1, 0) || !hal_menu_input(u, -1, 1, 0) ||
        u->settings.ai_civ != 0 || u->settings.map_index != 3 ||
        u->settings.game_mode != PS2_RMS_MODE_REGICIDE ||
        u->screen != DC_SCREEN_GAME_SETTINGS || storage->writes != writes + 1)
      goto done;
    { /* 343F90: those of the game of two are others, and nobody's colours */
      static dc_net_menu_t menu;
      const int before = storage->writes;
      hal_net_settings_init(u);
      if (u->settings.map_index != 3 || u->settings.map_size != 144 || u->settings.ai_civ != 0 ||
          u->settings.player_count != 2)
        goto done;
      menu.setup = u->settings;
      menu.setup.map_index = 5;
      menu.setup.map_size = 120;
      menu.setup.population = 125;
      menu.setup.player_count = 4;
      menu.setup.player_civ = 6;
      menu.setup.player_color[0] = 4;
      hal_net_settings_keep(&menu); /* it only looked for games */
      if (hal_player.net.players != 0)
        goto done;
      menu.made = 1;
      hal_net_settings_keep(&menu);
      if (hal_player_store() < 0 || storage->writes != before + 1)
        goto done;
      memset(&hal_player.net, 0, sizeof hal_player.net);
      if (hal_profiles_reload() < 0 || hal_player_index < 0 ||
          hal_player_activate(u, &hal_profiles.profiles[hal_player_index], hal_player_index) < 0)
        goto done;
      hal_net_settings_init(u);
      if (u->settings.map_index != 5 || u->settings.map_size != 120 || u->settings.population != 125 ||
          u->settings.player_count != 2 || u->settings.player_civ != 0 ||
          u->settings.player_color[0] != 0)
        goto done;
      hal_game_settings_init(u, PS2_RMS_MODE_REGICIDE);
      if (u->settings.map_index != HAL_MAP_ANY || u->settings.ai_civ != 7)
        goto done; /* those of one stay */
    }
    /* The options ask whether to save them; B puts back what there was. */
    for (int way = 0; way < 3; ++way) {
      const int stereo = hal_options.stereo, written = storage->writes;
      u->screen = DC_SCREEN_MAIN;
      u->selected = 5;
      if (!hal_menu_input(u, -1, 1, 0) || u->screen != DC_SCREEN_OPTIONS)
        goto done;
      const int last = ps2_menu_count(DC_SCREEN_OPTIONS) - 1;
      u->selected = 6; /* the sound */
      if (!hal_menu_input(u, -1, 1, 0) || hal_options.stereo == stereo)
        goto done;
      if (way == 0) {
        if (!hal_menu_input(u, -1, 0, 1) || hal_options.stereo != stereo)
          goto done;
      } else {
        u->selected = last;
        if (!hal_menu_input(u, -1, 1, 0) || u->player_modal != HAL_PLAYER_CONFIRM_OPTIONS)
          goto done;
        hal_compose(u);
        if (getenv("AOE2DC_DUMP_MENUS") != NULL)
          hal_dump_menu(u, getenv("AOE2DC_DUMP_MENUS"), 109);
        if (hal_runtime_error || !hal_menu_input(u, -1, way == 1, way == 2) ||
            hal_options.stereo == stereo)
          goto done;
      }
      if (u->screen != DC_SCREEN_MAIN || u->selected != 5 ||
          storage->writes != written + (way == 1))
        goto done;
    }
    for (uint32_t i = 0; i < 100; ++i)
      if (hal_map_any(i) == 5 || hal_map_any(i) == 11 || hal_map_any(i) >= HAL_MAP_ANY)
        goto done;
  }
  {
    /* The main menu shows the active player's name under the list title. */
    int ready = hal_player_ready;
    uint32_t sum[2] = {0, 0};
    u->screen = DC_SCREEN_MAIN;
    u->selected = 0;
    for (int pass = 0; pass < 2; ++pass) {
      hal_player_ready = pass == 0;
      hal_compose(u);
      for (int y = 38; y < 62; ++y)
        for (int x = 382; x < 575; ++x)
          sum[pass] = sum[pass] * 31u + u->fb16[y * TEX_W + x];
    }
    hal_player_ready = ready;
    if (sum[0] == sum[1])
      goto done;
  }
  rc = 0;
  printf("hal: player creation/keyboard/limits/cancel, verified save/error, isolation, load/rename/delete verified\n");
done:
  if (rc < 0)
    fprintf(stderr, "hal: original player flow verification failed (modal=%u screen=%d)\n",
            u->player_modal, u->screen);
  if (previous != NULL && storage != NULL)
    hal_profiles = *previous;
  hal_player = previous_player;
  hal_profiles_io = previous_io;
  hal_options = previous_options;
  hal_player_ready = previous_ready; hal_player_index = previous_index;
  hal_profiles_slot = previous_slot; hal_profiles_state = previous_state;
  hal_quit_requested = previous_quit;
  memcpy(hal_player_saved_name, previous_name, sizeof previous_name);
  u->keyboard_open = 0; u->player_modal = HAL_PLAYER_NONE;
  free(storage);
  free(previous);
  return rc;
}
#endif

int dc_menu_verify_screens(const char *alldata_path, const char *elf_path) {
  hal_ui_t *u = hal_menu_open(alldata_path, elf_path);
  dc_screen_t screen;
  int rc = 0;
  unsigned loads;
  if (u == NULL)
    return -1;
  char boot_path[sizeof u->language_directory + 16];
  snprintf(boot_path, sizeof boot_path, "%s/BOOT.ELF", u->language_directory);
  if (ps2_ui_load_language_menu(boot_path) < 0) {
    hal_menu_free(u);
    return -1;
  }
  hal_runtime_error = 0;
  hal_quit_requested = 0;
  if (!u->campaigns_ok) {
    fprintf(stderr, "hal: campaigns not loaded\n");
    rc = -1;
    goto done;
  }
  hal_game_settings_init(u, PS2_RMS_MODE_RANDOM_MAP);
  for (screen = DC_SCREEN_MAIN; screen < DC_SCREEN_COUNT && rc == 0; ++screen) {
    if (screen == DC_SCREEN_CAMPAIGN_END || screen == DC_SCREEN_CREDITS)
      continue; /* Timed private resources have their own verification below. */
    int choice, count = screen == DC_SCREEN_ASPECT ? 2 : ps2_menu_count(screen);
    uint64_t t0 = hal_now_ms();
    uint32_t prev = 0;
    u->screen = screen;
    for (choice = 0; choice < (count > 0 ? count : 1); ++choice) {
      uint32_t sum = 0;
      unsigned y, x, nz = 0;
      ps2_item_t item;
      if (count > 0 && ps2_menu_item(screen, choice, &item) == 0 &&
          (item.w == 0 || item.h == 0))
        continue;
      u->selected = choice;
      u->status[0] = '\0';
      hal_compose(u);
      if (hal_runtime_error) {
        rc = -1;
        break;
      }
      for (y = 0; y < SCREEN_H; ++y)
        for (x = 0; x < SCREEN_W; ++x) {
          uint16_t p = u->fb16[y * TEX_W + x];
          sum = sum * 31u + p;
          nz += p != 0;
        }
      unsigned minimum_pixels =
          screen == DC_SCREEN_LANGUAGE || screen == DC_SCREEN_TITLE ||
                  screen == DC_SCREEN_ASPECT
              ? 30000u : 150000u;
      if (nz < minimum_pixels || (choice > 0 && sum == prev)) {
        fprintf(stderr, "hal: screen %d choice %d nz=%u unchanged=%d\n",
                (int)screen, choice, nz, choice > 0 && sum == prev);
        rc = -1;
        break;
      }
      prev = sum;
      if (getenv("AOE2DC_DUMP_MENUS") != NULL && choice == 0)
        hal_dump_menu(u, getenv("AOE2DC_DUMP_MENUS"), (int)screen);
    }
    printf("hal: screen %d (.sin %u) %d items composed in %llu ms\n",
           (int)screen, screen_sin[screen], count,
           (unsigned long long)(hal_now_ms() - t0));
  }
  /* Navigation must reuse the resident resources. */
  loads = u->blob_loads;
  for (screen = DC_SCREEN_MAIN; screen < DC_SCREEN_COUNT && rc == 0; ++screen) {
    if (screen == DC_SCREEN_CAMPAIGN_END || screen == DC_SCREEN_CREDITS)
      continue;
    u->screen = screen;
    u->selected = 0;
    hal_compose(u);
  }
  if (rc == 0 && u->blob_loads != loads) {
    fprintf(stderr, "hal: resources reloaded during navigation\n");
    rc = -1;
  }
  if (rc == 0) {
    u->screen = DC_SCREEN_KONAMI;
    u->request = DC_REQUEST_NONE;
    u->logo_phase = u->logo_hold = 0;
    u->logo_alpha = 128;
    hal_compose(u);
    for (int y = 0; y < SCREEN_H; ++y)
      for (int x = 0; x < SCREEN_W; ++x)
        if (u->fb16[y * TEX_W + x] != 0)
          rc = -1;
    for (int i = 0; i < 32; ++i)
      if (hal_logo_step(u))
        rc = -1;
    if (u->logo_alpha != 0 || u->logo_phase != 1)
      rc = -1;
    hal_compose(u);
    if (hal_runtime_error || u->fb16[0] == 0)
      rc = -1;
    for (int i = 0; i < 180; ++i)
      if (hal_logo_step(u) || u->logo_phase != 1)
        rc = -1;
    if (hal_logo_step(u) || u->logo_phase != 2)
      rc = -1;
    for (int i = 0; i < 31; ++i)
      if (hal_logo_step(u))
        rc = -1;
    if (!hal_logo_step(u) || u->request != DC_REQUEST_INTRO_FINISHED)
      rc = -1;
    u->logo_phase = u->logo_hold = 0;
    u->logo_alpha = 128;
    u->request = DC_REQUEST_NONE;
    for (int i = 0; i < 16; ++i)
      hal_logo_step(u);
    if (!hal_menu_input(u, -1, 1, 0) || u->logo_phase != 2)
      rc = -1;
    for (int i = 0; i < 15; ++i)
      if (hal_logo_step(u))
        rc = -1;
    if (!hal_logo_step(u))
      rc = -1;
    u->logo_phase = 1;
    u->logo_alpha = 0;
    if (!hal_menu_input(u, -1, 0, 1) || u->logo_phase != 2)
      rc = -1;
    u->request = DC_REQUEST_NONE;
    if (rc != 0)
      fprintf(stderr, "hal: original Konami fade/hold/skip verification failed\n");
    else
      printf("hal: original Konami artwork, 32/181/32 ticks and skip verified\n");
  }
  if (rc == 0 && hal_verify_achievements(u) != 0) {
    fprintf(stderr, "hal: achievements screen failed\n");
    rc = -1;
  }
  if (rc == 0 && hal_verify_menu_music(u) != 0)
    rc = -1;
  if (rc == 0 && hal_verify_epilogues(u) != 0) {
    fprintf(stderr, "hal: original campaign epilogue verification failed\n");
    rc = -1;
  }
  for (int i = 0; i < 2 && rc == 0; ++i) {
    static const dc_screen_t screens[] = {DC_SCREEN_CAM_JOAN, DC_SCREEN_TUTORIAL};
    static const char *const civilizations[] = {"French", "Celts"};
    ps2_campaign_session_t *session;
    uint32_t size = u->resources[GENIE_GRAPHICS_ENTRY].size;
    u->screen = screens[i];
    u->selected = 0;
    if (!hal_verify_level(u, i == 0) || u->session == NULL ||
        u->session->difficulty != hal_level ||
        strcmp(u->session->player_civ[1]->info.name, civilizations[i]) != 0 ||
        u->request != DC_REQUEST_PLAY_SCENARIO) {
      fprintf(stderr, "hal: scenario selection did not prepare native session\n");
      rc = -1;
      break;
    }
    session = u->session;
    u->resources[GENIE_GRAPHICS_ENTRY].size = 0;
    hal_verify_choose(u);
    u->resources[GENIE_GRAPHICS_ENTRY].size = size;
    if (u->session != session) {
      fprintf(stderr, "hal: repeated scenario selection reloaded native assets\n");
      rc = -1;
      break;
    }
    if (hal_verify_restart(u, hal_campaign_record(u, u->screen)) != 0) {
      rc = -1;
      break;
    }
    /* "Play Again" after the mission. */
    hal_replay_keep(u->session, ps2_menu_campaign_index(u->screen), NULL);
    u->screen = DC_SCREEN_ACHIEVEMENTS;
    u->selected = HAL_ACH_AGAIN;
    u->request = DC_REQUEST_NONE;
    (void)hal_achievements_input(u, -1, 1, 0);
    if (u->session == NULL || u->screen != screens[i] || u->selected != 0 ||
        u->request != DC_REQUEST_PLAY_SCENARIO ||
        u->session->difficulty != hal_level ||
        strcmp(u->session->player_civ[1]->info.name, civilizations[i]) != 0) {
      fprintf(stderr, "hal: the mission was not prepared again\n");
      rc = -1;
      break;
    }
    hal_quit_requested = 0;
    hal_compose(u);
    if (hal_runtime_error || !hal_menu_input(u, -1, 0, 1) || u->session != NULL) {
      fprintf(stderr, "hal: leaving campaign retained native session\n");
      rc = -1;
      break;
    }
    u->screen = screens[i];
    u->selected = 0;
    u->resources[GENIE_GRAPHICS_ENTRY].size = 0;
    hal_verify_choose(u);
    u->resources[GENIE_GRAPHICS_ENTRY].size = size;
    if (u->session != NULL || strstr(u->session_status, "graficos") == NULL) {
      fprintf(stderr, "hal: scenario asset error not surfaced\n");
      rc = -1;
      break;
    }
    hal_verify_choose(u);
    if (u->session == NULL) {
      fprintf(stderr, "hal: scenario asset retry failed\n");
      rc = -1;
      break;
    }
    hal_menu_input(u, -1, 0, 1);
  }
  if (rc == 0 && hal_verify_civs() < 0) {
    fprintf(stderr, "hal: random civilizations or their music are wrong\n");
    rc = -1;
  }
  if (rc == 0) {
    u->screen = DC_SCREEN_MAIN_SINGLE;
    u->selected = 1;
    if (!hal_menu_input(u, -1, 1, 0) ||
        u->screen != DC_SCREEN_GAME_SETTINGS) {
      fprintf(stderr, "hal: Random Map did not open game settings\n");
      rc = -1;
    } else {
      u->selected = 1;
      if (!hal_menu_input(u, -1, 1, 0) ||
          u->screen != DC_SCREEN_SETTINGS_DIALOG) {
        fprintf(stderr, "hal: lobby settings pane did not open dialog\n");
        rc = -1;
      }
      u->selected = 0;
      hal_menu_input(u, MENU_RIGHT, 0, 0);
      u->selected = 15;
      if (hal_verify_leave(u, 0, 3111) < 0 ||
          u->screen != DC_SCREEN_GAME_SETTINGS ||
          u->settings.difficulty != 3) {
        fprintf(stderr, "hal: dialog Cancel did not restore settings\n");
        rc = -1;
      }
      u->selected = 1;
      if (!hal_menu_input(u, -1, 1, 0) ||
          u->screen != DC_SCREEN_SETTINGS_DIALOG) {
        fprintf(stderr, "hal: lobby could not reopen settings dialog\n");
        rc = -1;
      }
      u->selected = 0;
      hal_menu_input(u, MENU_RIGHT, 0, 0);
      if (hal_verify_leave(u, 1, 3111) < 0 ||
          u->screen != DC_SCREEN_GAME_SETTINGS ||
          u->settings.difficulty != 3) {
        fprintf(stderr, "hal: dialog Back did not restore settings\n");
        rc = -1;
      }
      u->selected = 1;
      if (!hal_menu_input(u, -1, 1, 0) ||
          u->screen != DC_SCREEN_SETTINGS_DIALOG) {
        fprintf(stderr, "hal: lobby could not reopen settings after Back\n");
        rc = -1;
      }
      u->selected = 0;
      hal_menu_input(u, MENU_RIGHT, 0, 0);
      u->selected = 3;
      hal_menu_input(u, MENU_LEFT, 0, 0);
      u->selected = 1;
      hal_menu_input(u, MENU_RIGHT, 0, 0);
      hal_menu_input(u, MENU_RIGHT, 0, 0);
      u->selected = 4;
      hal_menu_input(u, MENU_RIGHT, 0, 0);
      u->selected = 6;
      hal_menu_input(u, MENU_RIGHT, 0, 0);
      u->selected = 8;
      hal_menu_input(u, MENU_RIGHT, 0, 0);
      u->selected = 14;
      if (!hal_menu_input(u, -1, 1, 0) ||
          u->screen != DC_SCREEN_GAME_SETTINGS ||
          u->settings.difficulty != 2) {
        fprintf(stderr, "hal: dialog OK did not return to lobby\n");
        rc = -1;
      }
      u->selected = 4;
      if (!hal_menu_input(u, -1, 1, 0) ||
          u->screen != DC_SCREEN_CIV_DIALOG) {
        fprintf(stderr, "hal: player table did not open Civilization Setting\n");
        rc = -1;
      }
      u->selected = 0;
      hal_menu_input(u, -1, 1, 0);
      u->selected = 5;
      hal_menu_input(u, -1, 1, 0);
      u->selected = 9;
      hal_menu_input(u, -1, 1, 0);
      if (hal_verify_leave(u, 1, 3111) < 0 ||
          u->screen != DC_SCREEN_GAME_SETTINGS || u->selected != 4 ||
          u->settings.player_civ != 0 || u->settings.player_color[1] != 1 ||
          u->settings.player_team[1] != 0) {
        fprintf(stderr, "hal: Civilization Setting Back did not restore\n");
        rc = -1;
      }
      u->selected = 4;
      hal_menu_input(u, -1, 1, 0);
      u->selected = 0;
      hal_menu_input(u, -1, 1, 0);
      u->selected = 1;
      hal_menu_input(u, -1, 1, 0);
      u->selected = 2;
      hal_menu_input(u, -1, 1, 0);
      u->selected = 3;
      hal_menu_input(u, -1, 1, 0);
      u->selected = 5;
      hal_menu_input(u, -1, 1, 0);
      u->selected = 9;
      hal_menu_input(u, -1, 1, 0);
      u->selected = 13;
      if (!hal_menu_input(u, -1, 1, 0) ||
          u->screen != DC_SCREEN_GAME_SETTINGS || u->selected != 4 ||
          u->settings.player_civ != 1 || u->settings.ai_civ != 1 ||
          u->settings.ai_civ_extra[0] != 1 || u->settings.ai_civ_extra[1] != 1 ||
          u->settings.player_color[1] != 2 ||
          u->settings.player_team[1] != 1) {
        fprintf(stderr, "hal: Civilization Setting OK did not apply\n");
        rc = -1;
      }
      u->selected = 8;
      if (!hal_menu_input(u, -1, 1, 0) || u->session == NULL ||
          u->request != DC_REQUEST_PLAY_SCENARIO ||
          u->session->world->map.width != 168 ||
          u->session->world->player_count != 5 ||
          u->session->world->scenario.f1970[0] != 1 ||
          u->session->world->scenario.f1970[1] != 1 ||
          u->session->world->scenario.f1970[2] != 1 ||
          u->session->world->scenario.f1970[3] != 1) {
        fprintf(stderr, "hal: game settings were not applied to RMS session\n");
        rc = -1;
      }
      if (rc == 0) { /* 23AB50: the window of the objectives says how it is played */
        const char *text = u->session->world->scenario.message[0];
        if (text == NULL || u->session->world->scenario.message_id[0] > 0 ||
            strstr(text, hal_map_text(u->session_settings.map_index)) == NULL) {
          fprintf(stderr, "hal: the objectives of a random game are empty\n");
          rc = -1;
        }
      }
      if (rc == 0) {
        ps2_rms_config_t settings = u->settings;
        u->settings.seed ^= 0xFFFFFFFFu;
        u->settings.player_civ = 2;
        u->settings.map_index = (u->settings.map_index + 1) % ps2_rms_map_count();
        if (hal_verify_restart(u, -1) != 0)
          rc = -1;
        u->settings = settings;
        /* "Play Again" makes the same map once more. */
        hal_replay_keep(u->session, -1, &u->session_settings);
        u->request = DC_REQUEST_NONE;
        u->screen = DC_SCREEN_ACHIEVEMENTS;
        u->selected = HAL_ACH_AGAIN;
        hal_replay_loaded = 1; /* a loaded one goes to the saved games: none here */
        (void)hal_achievements_input(u, -1, 1, 0);
        if (u->request != DC_REQUEST_NONE || u->screen != DC_SCREEN_ACHIEVEMENTS) {
          fprintf(stderr, "hal: a loaded game was played again\n");
          rc = -1;
        }
        hal_replay_loaded = 0;
        (void)hal_achievements_input(u, -1, 1, 0);
        if (u->session == NULL || u->request != DC_REQUEST_PLAY_SCENARIO ||
            u->screen != DC_SCREEN_MAIN_SINGLE || hal_replay_ready ||
            u->session->world->map.width != 168 || u->session->world->player_count != 5) {
          fprintf(stderr, "hal: the random map was not made again\n");
          rc = -1;
        }
        hal_quit_requested = 0;
      }
      ps2_campaign_session_release(u->session);
      u->session = NULL;
      u->request = DC_REQUEST_NONE;
    }
  }
  if (rc == 0) {
    dc_options_t saved = hal_options;
    u->screen = DC_SCREEN_OPTIONS;
    u->selected = 5;
    hal_options.sound_volume = DC_OPTIONS_VOLUME_POSITIONS - 1;
    hal_menu_input(u, -1, 1, 0);
    hal_menu_input(u, MENU_LEFT, 0, 0);
    u->selected = 6;
    hal_menu_input(u, -1, 1, 0);
    if (hal_options.sound_volume != 0 || hal_options.stereo == saved.stereo) {
      fprintf(stderr, "hal: options were not applied\n");
      rc = -1;
    }
    hal_options = saved;
#ifndef _arch_dreamcast
    if (rc == 0 && hal_verify_video(u) < 0)
      rc = -1;
    if (rc == 0 && hal_verify_place(u) < 0)
      rc = -1;
    if (rc == 0 && hal_verify_hotkeys(u) < 0) {
      fprintf(stderr, "hal: the Hotkeys screen does not work\n");
      rc = -1;
    }
#endif
  }
  for (int language = 0; language < PS2_LANGUAGE_COUNT && rc == 0; ++language) {
    if (ps2_ui_select_language(u->language_directory, language) < 0) {
      rc = -1;
      break;
    }
    u->screen = DC_SCREEN_LANGUAGE;
    u->selected = language;
    u->request = DC_REQUEST_NONE;
    hal_compose(u);
    if (getenv("AOE2DC_DUMP_MENUS") != NULL)
      hal_dump_menu(u, getenv("AOE2DC_DUMP_MENUS"),
                      DC_SCREEN_LANGUAGE + language * DC_SCREEN_COUNT);
    if (hal_runtime_error || hal_menu_input(u, -1, 0, 1) != 0 ||
        u->screen != DC_SCREEN_LANGUAGE) {
      fprintf(stderr, "hal: language Cancel changed the screen\n");
      rc = -1;
      break;
    }
    u->selected = (language + 1) % PS2_LANGUAGE_COUNT;
    hal_menu_input(u, -1, 1, 0);
    if (hal_runtime_error || u->request != DC_REQUEST_LANGUAGE_SELECTED ||
        ps2_ui_language() != u->selected || u->language_art != NULL) {
      fprintf(stderr, "hal: language confirmation failed\n");
      rc = -1;
      break;
    }
    int selected = u->selected;
    hal_menu_free(u);
    u = hal_menu_open(alldata_path, elf_path);
    if (u == NULL) {
      rc = -1;
      break;
    }
    u->screen = DC_SCREEN_TITLE;
    u->selected = 0;
    u->title_phase = 0;
    u->title_alpha = 128;
    hal_compose(u);
    if (u->fb16[32 * TEX_W + 214] != 0 ||
        hal_menu_input(u, -1, 1, 0) != 0)
      rc = -1;
    for (int i = 0; i < 16; ++i)
      if (hal_title_step(u))
        rc = -1;
    hal_compose(u);
    if (u->title_alpha != 64 || u->fb16[32 * TEX_W + 214] == 0 ||
        u->fb16[32 * TEX_W + 214] == 0x9120)
      rc = -1;
    for (int i = 0; i < 16; ++i)
      if (hal_title_step(u))
        rc = -1;
    if (u->title_phase != 1 || u->title_alpha != 0)
      rc = -1;
    hal_compose(u);
    unsigned cyan = 0;
    for (int y = 360; y < 378; ++y)
      for (int x = 0; x < SCREEN_W; ++x) {
        uint16_t p = u->fb16[y * TEX_W + x];
        if ((p & 0xF800u) == 0 && (p & 0x07FFu) != 0)
          ++cyan;
      }
    if (hal_runtime_error || cyan < 100 ||
        u->fb16[32 * TEX_W + 214] != 0x9120 ||
        u->fb16[0] != 0 || u->fb16[447 * TEX_W + 639] != 0 ||
        hal_menu_input(u, -1, 0, 1) != 0 || u->screen != DC_SCREEN_TITLE) {
      fprintf(stderr, "hal: original title artwork/text or Cancel failed\n");
      rc = -1;
      break;
    }
    if (getenv("AOE2DC_DUMP_MENUS") != NULL)
      hal_dump_menu(u, getenv("AOE2DC_DUMP_MENUS"),
                      DC_SCREEN_TITLE + selected * DC_SCREEN_COUNT);
    if (!hal_menu_input(u, -1, 1, 0) ||
        u->title_phase != 2 || u->screen != DC_SCREEN_TITLE) {
      fprintf(stderr, "hal: title confirmation did not enter main1\n");
      rc = -1;
      break;
    }
    for (int i = 0; i < 31; ++i)
      if (hal_title_step(u))
        rc = -1;
    if (!hal_title_step(u) || u->title_alpha != 128)
      rc = -1;
    hal_player_select(u, 0, 0);
    hal_compose(u);
    if (getenv("AOE2DC_DUMP_MENUS") != NULL)
      hal_dump_menu(u, getenv("AOE2DC_DUMP_MENUS"),
                      DC_SCREEN_PLAYER_SELECT + selected * DC_SCREEN_COUNT);
    hal_menu_input(u, -1, 1, 0);
    hal_player_key(u, 13, 0);
    if (u->player_modal != HAL_PLAYER_CONFIRM_NAME ||
        strcmp(u->player_name, ps2_ui_string(50006)) != 0 ||
        !hal_menu_input(u, -1, 1, 0) || u->screen != DC_SCREEN_MAIN) {
      fprintf(stderr, "hal: title did not require player-name confirmation\n");
      rc = -1;
      break;
    }
    hal_compose(u);
    if (hal_runtime_error || ps2_ui_language() != selected ||
        ps2_ui_string(9500)[0] == '\0') {
      fprintf(stderr, "hal: language lost across menu lifetime\n");
      rc = -1;
      break;
    }
    if (getenv("AOE2DC_DUMP_MENUS") != NULL)
      hal_dump_menu(u, getenv("AOE2DC_DUMP_MENUS"),
                      DC_SCREEN_MAIN + selected * DC_SCREEN_COUNT);
    printf("hal: language %s, title artwork/Cancel/confirm and reopen verified\n",
            ps2_ui_language_code(selected));
  }
  if (u != NULL && ps2_ui_select_language(u->language_directory, 0) < 0)
    rc = -1;
#ifndef _arch_dreamcast
  if (rc == 0 && hal_verify_popups(u) < 0) {
    fprintf(stderr, "hal: the help of a right click failed\n");
    rc = -1;
  }
  if (rc == 0 && hal_verify_texts(u) < 0)
    rc = -1;
  if (rc == 0 && hal_verify_player_flow(u) < 0)
    rc = -1;
#endif
  hal_quit_requested = 0;
done:
  hal_menu_free(u);
  return rc;
}

#ifdef _arch_dreamcast
static pvr_ptr_t hal_tex;
static pvr_poly_hdr_t hal_hdr;
static pvr_ptr_t hal_cur_tex;
static pvr_poly_hdr_t hal_cur_hdr;
static int hal_cur_hx, hal_cur_hy, hal_cur_ready;

static void show_current_ps2_screen(hal_ui_t *u) {
  uint64_t started = timer_ms_gettime64();
  hal_compose(u);
  if (hal_runtime_error)
    return;
  pvr_txr_load(u->fb16, hal_tex, (size_t)TEX_W * SCREEN_H * sizeof(uint16_t));
  if (u->screen != DC_SCREEN_CAMPAIGN_END && u->screen != DC_SCREEN_CREDITS &&
      u->screen != DC_SCREEN_PORT_CREDITS)
    printf("hal: screen=%d focus=%d redraw=%llu ms\n", (int)u->screen,
           u->selected, (unsigned long long)(timer_ms_gettime64() - started));
}

static void emit_hal_quad(float x, float y, float w, float h, float z, float u1,
                          float v1) {
  pvr_vertex_t v;
  v.oargb = 0;
  v.argb = 0xffffffffu;
  v.z = z;
  v.flags = PVR_CMD_VERTEX;
  v.x = x;
  v.y = y;
  v.u = 0.0f;
  v.v = 0.0f;
  pvr_prim(&v, sizeof(v));
  v.x = x + w;
  v.y = y;
  v.u = u1;
  v.v = 0.0f;
  pvr_prim(&v, sizeof(v));
  v.x = x;
  v.y = y + h;
  v.u = 0.0f;
  v.v = v1;
  pvr_prim(&v, sizeof(v));
  v.flags = PVR_CMD_VERTEX_EOL;
  v.x = x + w;
  v.y = y + h;
  v.u = u1;
  v.v = v1;
  pvr_prim(&v, sizeof(v));
}

static void present_pvr_frame(void) {
  dc_display_viewport_t viewport = dc_display_viewport();
  pvr_wait_ready();
  pvr_scene_begin();
  pvr_list_begin(PVR_LIST_OP_POLY);
  dc_video_backdrop();
  dc_video_smooth(&hal_hdr, dc_display_scaled());
  pvr_prim(&hal_hdr, sizeof(hal_hdr));
  emit_hal_quad((float)viewport.x, (float)viewport.y,
                (float)viewport.width,
                (float)viewport.height, 1.0f, (float)SCREEN_W / TEX_W,
                (float)SCREEN_H / TEX_H);
  pvr_list_finish();
  if (hal_ui != NULL && hal_ui->screen != DC_SCREEN_KONAMI &&
      (hal_ui->mouse_attached || hal_ui->tree != NULL || hal_ui->history != NULL ||
       dc_instructions_is_demo(hal_ui->screen)) &&
      hal_cur_ready) {
    pvr_list_begin(PVR_LIST_TR_POLY);
    pvr_prim(&hal_cur_hdr, sizeof(hal_cur_hdr));
    {
      float scale_x = (float)viewport.width / SCREEN_W;
      float scale_y = (float)viewport.height / SCREEN_H;
      emit_hal_quad((float)hal_ui->cur_x - hal_cur_hx * scale_x,
                    (float)hal_ui->cur_y - hal_cur_hy * scale_y,
                    32.0f * scale_x, 32.0f * scale_y, 10.0f, 1.0f, 1.0f);
    }
    pvr_list_finish();
  }
  pvr_scene_finish();
}

#ifdef AOE2DC_AUTOTEST
/* Unattended Flycast run: walks main -> Single Player -> Campaigns -> a
 * campaign -> back -> Options, one input every 30 frames. */
static uint32_t hal_next_input(void) {
  static const uint32_t script[] = {
      CONT_A, CONT_A, CONT_DPAD_UP, CONT_A, CONT_A, CONT_B, CONT_B, CONT_B,
      CONT_DPAD_DOWN, CONT_DPAD_DOWN, CONT_DPAD_DOWN, CONT_DPAD_DOWN,
      CONT_DPAD_DOWN, CONT_A, CONT_B, CONT_B};
  static unsigned frame, step;
  (void)input_pressed();
  if (++frame % 30u != 0u)
    return 0;
  if (step < sizeof(script) / sizeof(script[0])) {
    printf("autotest: step %u input 0x%lx\n", step, (unsigned long)script[step]);
    return script[step++];
  }
  if (step++ == sizeof(script) / sizeof(script[0]))
    printf("autotest: done\n");
  return 0;
}
#elif defined(AOE2DC_LIVE_AUTOTEST)
static uint32_t hal_next_input(void) {
  static unsigned frame;
  (void)input_pressed();
  ++frame;
  if (frame == 5u || frame == 8u) {
    printf("live_autotest: menu A at frame=%u\n", frame);
    fflush(stdout);
    return CONT_A;
  }
  return 0;
}
#else
static uint32_t hal_next_input(void) { return input_pressed(); }
#endif

#define HAL_LAST_LINE (dc_video_lines(dc_video_mode()) - 1)

static uint32_t hal_tree_tick; /* last move of the pointer over the tree */

/* The Hotkeys screen wants the keys themselves, not as buttons. */
static void hal_hotkeys_poll(hal_ui_t *u) {
  dc_hotkeys_t *h = u->hotkeys;
  const uint32_t now = (uint32_t)hal_now_ms();
  uint32_t pressed, held, mpress = 0, mheld = 0;
  int mdx = 0, mdy = 0, dirty = 0, x, y;
  ps2_key_event_t event;
  keyboard_raw(1);
  pressed = input_pressed();
  held = input_held();
  (void)keyboard_poll(&u->keyboard, now);
  const int mouse = mouse_read(&mdx, &mdy, &mheld, &mpress);
  mouse_keys(&u->keyboard, NULL, mpress, NULL);
  while (ps2_keyboard_next(&u->keyboard, &event))
    if (event.down && !u->keyboard_old && !h->closed)
      dirty |= dc_hotkeys_key(h, event.key, event.mods, event.repeat);
  u->keyboard_old = 0;
  if (mouse) {
    u->mouse_attached = 1;
    u->cur_x += mdx;
    u->cur_y += mdy;
    u->cur_x = u->cur_x < 0 ? 0 : u->cur_x > 639 ? 639 : u->cur_x;
    u->cur_y = u->cur_y < 0 ? 0 : u->cur_y > HAL_LAST_LINE ? HAL_LAST_LINE : u->cur_y;
  }
  x = hal_cursor_logical_x(u->cur_x);
  y = hal_cursor_logical_y(u->cur_y);
  if (!h->closed && (mpress & MOUSE_LEFTBUTTON))
    dirty |= dc_hotkeys_press(h, x, y, now);
  if (!h->closed)
    dirty |= dc_hotkeys_input(h, -1, (pressed & (CONT_A | CONT_START)) != 0,
                              (pressed & CONT_B) || (mpress & MOUSE_RIGHTBUTTON));
  if (!h->closed)
    dirty |= dc_hotkeys_update(h, now, x, y, (mheld & MOUSE_LEFTBUTTON) != 0,
                               held & CONT_DPAD_UP ? 0 : held & CONT_DPAD_DOWN ? 1
                               : held & CONT_DPAD_LEFT ? 2 : held & CONT_DPAD_RIGHT ? 3 : -1);
  dirty |= hal_hotkeys_finish(u);
  if (u->hotkeys == NULL) {
    keyboard_raw(0);
    ps2_keyboard_gone(&u->keyboard);
    input_sync(); /* The Esc that left is not B in Options. */
  }
  if (dirty && !hal_quit_requested)
    show_current_ps2_screen(u);
}

static uint32_t hal_triggers_held(void) {
  maple_device_t *pad = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
  const cont_state_t *state = pad == NULL ? NULL : maple_dev_status(pad);
  return state == NULL ? 0u : (state->ltrig > 64 ? HAL_PAD_L : 0u) |
                              (state->rtrig > 64 ? HAL_PAD_R : 0u);
}

static void poll_interactive_ui(hal_ui_t *u) {
  if (u->hotkeys != NULL) {
    hal_hotkeys_poll(u);
    return;
  }
  int mdx = 0, mdy = 0, dir = -1, dirty = 0;
  uint32_t mpress = 0, mheld = 0;
  int editing = u->screen == DC_SCREEN_PLAYER_SELECT &&
                u->player_modal == HAL_PLAYER_NAME;
  const int writing = hal_net != NULL && !hal_net->settings && u->saves == NULL &&
                      dc_net_menu_writes(&hal_net->menu);
  uint32_t pressed = editing || writing ? input_controller_pressed() : hal_next_input();
  const char *const popup = u->popup;
  int back = (pressed & CONT_B) != 0;
  int accept = (pressed & (CONT_A | CONT_START)) != 0;
  int key;
#ifdef _arch_dreamcast
  for (int port = 0; port < MAPLE_PORT_COUNT; ++port) {
    maple_device_t *keyboard = maple_enum_type(port, MAPLE_FUNC_KEYBOARD);
    while (keyboard != NULL &&
           (key = kbd_queue_pop(keyboard, true)) != KBD_QUEUE_END) {
      if (writing) {
        dirty |= key == 27 ? hal_net_key(u, 0x10, 0)
                 : key == (KBD_KEY_LEFT << 8) ? hal_net_key(u, 0x81a9, 0)
                 : key == (KBD_KEY_RIGHT << 8) ? hal_net_key(u, 0x81a8, 0)
                 : key == (KBD_KEY_DEL << 8) ? hal_net_key(u, 0x7f, 0)
                 : key == (KBD_KEY_UP << 8) && !hal_net->writing ? hal_menu_input(u, MENU_UP, 0, 0)
                 : key == 8 || key == 13 || (key >= 0x20 && key < 256) ? hal_net_key(u, key, 0) : 0;
        continue;
      }
      if (hal_net != NULL && !hal_net->settings &&
          dc_net_menu_phone_key(&hal_net->menu, key)) {
        dirty = 1;
        continue;
      }
      if (!editing || u->player_modal != HAL_PLAYER_NAME)
        continue; /* Discard stale menu/movie keys before a later name field. */
      if (key == 27) {
        dirty |= u->keyboard_open ? hal_player_key(u, 0x10, 0)
                                  : hal_player_input(u, -1, 0, 1);
      } else if (key == (KBD_KEY_LEFT << 8))
        dirty |= hal_player_key(u, 0x81a9, 0);
      else if (key == (KBD_KEY_RIGHT << 8))
        dirty |= hal_player_key(u, 0x81a8, 0);
      else if (key == (KBD_KEY_DEL << 8))
        dirty |= hal_player_key(u, 0x7f, 0);
      else if (key == (KBD_KEY_HOME << 8)) {
        u->player_cursor = 0;
        dirty = 1;
      } else if (key == (KBD_KEY_END << 8)) {
        u->player_cursor = (unsigned)strlen(u->player_name);
        dirty = 1;
      } else if (key == 9 || key == (KBD_KEY_DOWN << 8))
        dirty |= hal_player_input(u, MENU_DOWN, 0, 0);
      else if (key == (KBD_KEY_UP << 8))
        dirty |= hal_player_input(u, MENU_UP, 0, 0);
      else if (key > 0 && key < 256)
        dirty |= key == 13 && u->selected != 2 && !u->keyboard_open
            ? hal_player_input(u, -1, 1, 0) : hal_player_key(u, key, 0);
    }
  }
#endif
  {
    const uint32_t held = hal_triggers_held();
    pressed |= held & ~u->triggers_held;
    u->triggers_held = held;
  }
  if (u->keyboard_flash != 0 && hal_now_ms() >= u->keyboard_flash) {
    u->keyboard_flash = 0;
    dirty = 1;
  }
  if ((editing && u->keyboard_open) || (writing && hal_net->writing)) {
    const int key = hal_keyboard_button(pressed);
    if (key != 0) {
      dirty |= hal_keyboard_press(u, key);
      accept = 0;
    }
  }
  if (u->screen == DC_SCREEN_PLAYER_SELECT &&
      u->player_modal == HAL_PLAYER_NONE &&
      hal_now_ms() - u->player_poll_tick >= 1000) {
    maple_device_t *card = maple_enum_type(0, MAPLE_FUNC_MEMCARD);
    int changed = card == NULL ? hal_profiles_state != 0
        : hal_profiles_state == 0 ||
          hal_profile_directory[5] != 'a' + card->port ||
          hal_profile_directory[6] != '0' + card->unit;
    u->player_poll_tick = hal_now_ms();
    if (changed) {
      int was_footer = u->selected >= (int)hal_profiles.count;
      (void)hal_profiles_reload();
      u->player_first = 0;
      u->selected = was_footer ? (int)hal_profiles.count : 0;
      if (hal_profiles_state < 0 || hal_profiles_state == 2)
        hal_player_error(u, 50121);
      dirty = 1;
    }
  }

  if (mouse_read(&mdx, &mdy, &mheld, &mpress)) {
    const int net = hal_net != NULL && !hal_net->settings && u->saves == NULL;
    int hovered;
    u->mouse_attached = 1;
    u->cur_x += mdx;
    u->cur_y += mdy;
    u->cur_x = u->cur_x < 0 ? 0 : u->cur_x > 639 ? 639 : u->cur_x;
    u->cur_y = u->cur_y < 0 ? 0 : u->cur_y > HAL_LAST_LINE ? HAL_LAST_LINE : u->cur_y;
    const int placing = u->place.active, asking = u->video_ask.active || placing;
    int *choice = placing ? &u->place.selected : &u->video_ask.selected;
    int level_row = u->level_row;
    hovered = placing ? hal_place_hit(hal_cursor_logical_x(u->cur_x),
                                      hal_cursor_logical_y(u->cur_y))
                  : asking ? hal_video_hit(hal_cursor_logical_x(u->cur_x),
                                           hal_cursor_logical_y(u->cur_y))
                  : u->tree != NULL ? -1
                  : u->level_open
                  ? hal_level_hit(hal_cursor_logical_x(u->cur_x),
                                  hal_cursor_logical_y(u->cur_y), &level_row,
                                  u->level_open == 1)
                  : u->saves != NULL
                  ? dc_saves_hit(u->saves, hal_cursor_logical_x(u->cur_x),
                                 hal_cursor_logical_y(u->cur_y))
                  : net && hal_net->writing
                  ? hal_keyboard_hit(u, hal_cursor_logical_x(u->cur_x),
                                     hal_cursor_logical_y(u->cur_y))
                  : net
                  ? dc_net_menu_hit(&hal_net->menu, hal_cursor_logical_x(u->cur_x),
                                    hal_cursor_logical_y(u->cur_y))
                  : u->screen == DC_SCREEN_ASPECT
                  ? (u->card != NULL
                         ? hal_card_hit(u, hal_cursor_logical_x(u->cur_x),
                                        hal_cursor_logical_y(u->cur_y))
                         : hal_aspect_hit(hal_cursor_logical_x(u->cur_x),
                                          hal_cursor_logical_y(u->cur_y)))
                  : u->screen == DC_SCREEN_PLAYER_SELECT
                  ? hal_player_hit(u, hal_cursor_logical_x(u->cur_x),
                                   hal_cursor_logical_y(u->cur_y))
                  : u->screen == DC_SCREEN_ACHIEVEMENTS
                  ? hal_ach_hit(hal_cursor_logical_x(u->cur_x),
                                hal_cursor_logical_y(u->cur_y))
                  : ps2_menu_hit(u->screen, hal_cursor_logical_x(u->cur_x),
                                 hal_cursor_logical_y(u->cur_y));
    if (hovered < 0 && !asking && u->saves == NULL && u->tree == NULL && u->history == NULL && !net &&
        !u->level_open)
      hovered = hal_label_hit(u->screen, hal_cursor_logical_x(u->cur_x),
                              hal_cursor_logical_y(u->cur_y));
    if ((mpress & MOUSE_RIGHTBUTTON) && popup == NULL) {
      u->popup = !asking && u->tree == NULL && !u->level_open && u->saves == NULL && u->history == NULL && !net
                     ? hal_popup_text(u, hovered) : NULL;
      u->popup_x = hal_cursor_logical_x(u->cur_x);
      u->popup_y = hal_cursor_logical_y(u->cur_y);
      back = u->popup == NULL;
      dirty = 1;
    }
    if (popup != NULL) {
      if (mpress != 0)
        back = 1;
    } else if (asking) {
      if (hovered >= 0 && hovered != *choice &&
          (mdx != 0 || mdy != 0 || (mpress & MOUSE_LEFTBUTTON))) {
        *choice = hovered;
        dirty = 1;
      }
    } else if (u->saves != NULL) {
      if (hovered >= 0 && hovered != u->saves->selected &&
          (mdx != 0 || mdy != 0 || (mpress & MOUSE_LEFTBUTTON))) {
        u->saves->selected = hovered;
        dirty = 1;
      }
    } else if (u->level_open) { /* a row is chosen by its click */
      const int click = (mpress & MOUSE_LEFTBUTTON) != 0;
      if (hovered >= 0 && (click || (hovered != LEVEL_LIST && (mdx != 0 || mdy != 0)))) {
        dirty |= hovered != u->level_focus || level_row != u->level_row;
        u->level_focus = hovered;
        u->level_row = level_row;
      }
    } else if (net && hal_net->writing) {
      dirty |= hovered >= 0 && (mdx != 0 || mdy != 0);
    } else if (net) {
      if (hovered >= 0 && hovered != hal_net->menu.selected &&
          (mdx != 0 || mdy != 0 || (mpress & MOUSE_LEFTBUTTON))) {
        hal_net->menu.selected = hovered;
        dirty = 1;
      }
    } else if (hovered >= 0 && hovered != u->selected &&
        (mdx != 0 || mdy != 0 || (mpress & MOUSE_LEFTBUTTON))) {
      u->selected = hovered;
      u->status[0] = '\0';
      dirty = 1;
      if (u->screen == DC_SCREEN_LANGUAGE && hal_audio_ready)
        (void)ps2_audio_play(0x40fe, 64, 127, hal_options.sound_volume);
    }
    if ((mpress & MOUSE_LEFTBUTTON) && hovered < 0 && !u->level_open &&
        hal_cursor_logical_x(u->cur_x) >= 44 && hal_cursor_logical_x(u->cur_x) < 380 &&
        hal_cursor_logical_y(u->cur_y) >= 232 && hal_cursor_logical_y(u->cur_y) < 383)
      dirty |= hal_briefing_turn(u);
    if ((mpress & MOUSE_LEFTBUTTON) &&
        (hovered >= 0 || u->tree != NULL || u->history != NULL ||
         u->screen == DC_SCREEN_CAMPAIGN_END ||
         u->screen == DC_SCREEN_KONAMI ||
         u->screen == DC_SCREEN_CREDITS))
      accept = 1;
    if (u->screen == DC_SCREEN_PLAYER_SELECT && u->keyboard_open &&
        hovered >= 0 && (mdx != 0 || mdy != 0))
      dirty = 1;
  }
  hal_demo_open(u);
  const int demo = dc_instructions_is_demo(u->screen);
  if (u->tree != NULL || u->history != NULL || demo) { /* the stick is the pointer */
    const uint32_t held = input_held(), now = (uint32_t)hal_now_ms();
    const int passed = now - hal_tree_tick > 100 ? 100 : (int)(now - hal_tree_tick);
    static float rest_x, rest_y;
    int jx = 0, jy = 0;
    hal_tree_tick = now;
    if (input_analog(&jx, &jy)) {
      rest_x += dc_live_play_stick(jx) * (float)passed / 1000.0f;
      rest_y += dc_live_play_stick(jy) * (float)passed / 1000.0f;
      u->cur_x += (int)rest_x;
      u->cur_y += (int)rest_y;
      rest_x -= (float)(int)rest_x;
      rest_y -= (float)(int)rest_y;
      u->cur_x = u->cur_x < 0 ? 0 : u->cur_x > 639 ? 639 : u->cur_x;
      u->cur_y = u->cur_y < 0 ? 0 : u->cur_y > HAL_LAST_LINE ? HAL_LAST_LINE : u->cur_y;
    }
    if (demo) {
      if (hal_demo_poll(u, now, pressed, held, (mpress & MOUSE_LEFTBUTTON) != 0,
                        (mheld & MOUSE_LEFTBUTTON) != 0, &accept))
        dirty = 1;
      pressed = 0;
    } else if (u->history != NULL)
      dirty |= hal_history_update(u, now, held, (mheld & MOUSE_LEFTBUTTON) != 0);
    else /* and the cross, the right stick */
      dirty |= dc_tech_tree_update(u->tree, now, hal_cursor_logical_x(u->cur_x),
                                 hal_cursor_logical_y(u->cur_y),
                                 !!(held & CONT_DPAD_RIGHT) - !!(held & CONT_DPAD_LEFT),
                                 !!(held & CONT_DPAD_DOWN) - !!(held & CONT_DPAD_UP));
  }
  if (u->port_credits != NULL) {
    dirty |= hal_port_credits_update(u, (uint32_t)hal_now_ms(), input_held(), mheld, mpress);
    accept |= u->port_credits->page.closed;
  }
  if (pressed & CONT_DPAD_UP)
    dir = MENU_UP;
  else if (pressed & CONT_DPAD_DOWN)
    dir = MENU_DOWN;
  else if (pressed & CONT_DPAD_LEFT)
    dir = MENU_LEFT;
  else if (pressed & CONT_DPAD_RIGHT)
    dir = MENU_RIGHT;
  if (popup != NULL) { /* any button closes it and does nothing else */
    if (pressed != 0 || back || accept) {
      u->popup = NULL;
      dirty = 1;
    }
    pressed = 0;
    accept = back = 0;
    dir = -1;
  }
  if (u->screen == DC_SCREEN_CAMPAIGN_END) {
    u->ending_time = (uint32_t)(hal_now_ms() - u->ending_started);
    if (ps2_multimedia_update(&u->ending, u->ending_time)) {
      hal_multimedia_finish(u);
      accept = back = 0;
    } else if (!u->ending_sound && hal_audio_ready) {
      for (size_t i = 0; i < u->ending.count; ++i) {
        const ps2_multimedia_event_t *e = &u->ending.events[i];
        if (e->kind != PS2_MULT_SOUND || u->ending_time < e->start)
          continue;
        if (ps2_audio_stream_start_once(e->cue, hal_options.music_volume) < 0) {
          fprintf(stderr, "hal: epilogue narration %04x unavailable\n", e->cue);
          hal_runtime_error = hal_quit_requested = 1;
        }
        u->ending_sound = 1;
        break;
      }
    }
    dirty = 1;
  } else if (u->screen == DC_SCREEN_CREDITS) {
    int ended;
    u->ending_time = (uint32_t)(hal_now_ms() - u->credits.started);
    ended = hal_credits_update(u, u->ending_time);
    if (ended < 0) {
      hal_runtime_error = hal_quit_requested = 1;
    } else if (ended) {
      hal_credits_finish(u);
      accept = back = 0;
    }
    dirty = 1;
  }
  if (u->screen == DC_SCREEN_ACHIEVEMENTS && hal_ach_leave != 0 &&
      hal_now_ms() >= hal_ach_leave)
    back = 1;
  if (hal_menu_input(u, back ? -1 : dir, accept && !back, back))
    dirty = 1;
  else if (u->saves == NULL && !u->level_open && (pressed & CONT_Y))
    dirty |= hal_briefing_turn(u);
  {
    const int help = u->screen == DC_SCREEN_ACHIEVEMENTS && (input_held() & CONT_Y) != 0;
    dirty |= help != u->ach_help;
    u->ach_help = help;
  }
  if (u->video_ask.active) {
    const int left = dc_video_ask_left(&u->video_ask, (uint32_t)hal_now_ms());
    if (left == 0)
      hal_video_finish(u, 0);
    dirty |= left != u->video_left;
  }
  dirty |= hal_place_hold(u, (input_held() & CONT_A) != 0 ||
                                 ((mheld & MOUSE_LEFTBUTTON) != 0 &&
                                  hal_place_hit(hal_cursor_logical_x(u->cur_x),
                                                hal_cursor_logical_y(u->cur_y)) ==
                                      u->place.selected),
                          (uint32_t)hal_now_ms());
  dirty |= hal_notice_update(u, (uint32_t)hal_now_ms(),
                             pressed != 0 || accept || back || mpress != 0);
  if (hal_card_update(u))
    dirty = 1;
  /* The first call after a change only notes that its message is drawn. */
  if (u->saves != NULL &&
      dc_saves_update(u->saves, (uint32_t)hal_now_ms())) {
    (void)hal_saves_finish(u);
    dirty = 1;
  }
  if (hal_net != NULL && hal_net->settings && u->screen != DC_SCREEN_SETTINGS_DIALOG)
    hal_net_settings_done(u, 1);
  if (hal_net != NULL)
    dirty |= hal_net_update(u);
#ifdef _arch_dreamcast
  if (u->screen == DC_SCREEN_KONAMI && (pressed & CONT_START) &&
      (input_controller_held() & CONT_START)) { /* BOOT 140910: not the Enter key */
    u->request = DC_REQUEST_INTRO_SKIPPED;
    hal_quit_requested = 1;
  }
#endif
  if (u->screen == DC_SCREEN_KONAMI && !hal_quit_requested) {
    uint64_t now = hal_now_ms();
    while (now - u->logo_tick >= 20 && !hal_quit_requested) {
      const unsigned alpha = u->logo_alpha;
      u->logo_tick += 20;
      if (hal_logo_step(u))
        hal_quit_requested = 1;
      dirty |= alpha != u->logo_alpha || hal_quit_requested;
    }
  }
  if (u->screen == DC_SCREEN_TITLE) {
    uint64_t now = hal_now_ms();
    while (now - u->title_tick >= 20 && u->screen == DC_SCREEN_TITLE) {
      const unsigned alpha = u->title_alpha;
      u->title_tick += 20;
      if (hal_title_step(u))
        hal_player_select(u, 0, 0);
      dirty |= alpha != u->title_alpha || u->screen != DC_SCREEN_TITLE;
    }
  }
  if (hal_audio_ready && !hal_quit_requested) {
    const uint16_t music = hal_menu_music_next(u);
    if (music == 1)
      ps2_audio_stream_stop();
    else if (music != 0 && ps2_audio_stream_start(music, hal_options.music_volume) < 0)
      fprintf(stderr, "hal: original menu BGM unavailable\n");
  }
  if (u->screen == DC_SCREEN_INSTR_PAD || u->screen == DC_SCREEN_INSTR_MOUSE) {
    unsigned blink = (unsigned)((hal_now_ms() / 500u) & 1u);
    if (blink != u->instr_blink) {
      u->instr_blink = blink;
      dirty = 1;
    }
  }
  if ((editing && !(u->screen == DC_SCREEN_PLAYER_SELECT &&
                    u->player_modal == HAL_PLAYER_NAME)) ||
      (writing && (hal_net == NULL || !dc_net_menu_writes(&hal_net->menu))))
    input_sync(); /* A held Enter must not also accept the name confirmation. */
  if (dirty && !hal_quit_requested)
    show_current_ps2_screen(u);
}

static int hal_card_present(void *context) {
  (void)context;
  return maple_enum_type(0, MAPLE_FUNC_MEMCARD) != NULL;
}

static int hal_card_free(void *context) {
  maple_device_t *card = maple_enum_type(0, MAPLE_FUNC_MEMCARD);
  (void)context;
  return card != NULL ? vmufs_free_blocks(card) : -1;
}

static int hal_card_players(void *context) {
  maple_device_t *card = maple_enum_type(0, MAPLE_FUNC_MEMCARD);
  vmu_dir_t *files = NULL;
  int count = 0, found = 0;
  (void)context;
  if (card == NULL || vmufs_readdir(card, &files, &count) < 0)
    return -1;
  for (int i = 0; i < count; ++i)
    for (int slot = 0; slot < 2; ++slot)
      found |= strncmp(files[i].filename, hal_profile_names[slot],
                       sizeof files[i].filename) == 0;
  free(files);
  return found;
}

static int hal_card_games(void *context) {
  char name[1][DC_SAVES_NAME];
  int blocks[1];
  const int count = dc_saves_vmu()->list(NULL, name, blocks, 1);
  (void)context;
  return count < 0 ? -1 : count > 0;
}

static void load_hal_cursor(void) {
  uint8_t hdr[12];
  uint16_t *px;
  FILE *f = fopen("/cd/UI/CURSOR.BIN", "rb");
  pvr_poly_cxt_t cxt;
  hal_cur_ready = 0;
  if (f == NULL)
    return;
  px = memalign(32, 32u * 32u * 2u);
  if (px != NULL && fread(hdr, 1, sizeof(hdr), f) == sizeof(hdr) &&
      memcmp(hdr, "AOEC", 4) == 0 && fread(px, 2, 32u * 32u, f) == 32u * 32u) {
    hal_cur_tex = pvr_mem_malloc(32u * 32u * 2u);
    if (hal_cur_tex != NULL) {
      pvr_txr_load(px, hal_cur_tex, 32u * 32u * 2u);
      pvr_poly_cxt_txr(&cxt, PVR_LIST_TR_POLY,
                       PVR_TXRFMT_ARGB1555 | PVR_TXRFMT_NONTWIDDLED, 32, 32,
                       hal_cur_tex, PVR_FILTER_NONE);
      pvr_poly_compile(&hal_cur_hdr, &cxt);
      hal_cur_hx = (int16_t)(hdr[8] | (hdr[9] << 8));
      hal_cur_hy = (int16_t)(hdr[10] | (hdr[11] << 8));
      hal_cur_ready = 1;
    }
  }
  free(px);
  fclose(f);
}
#endif

void dc_display_boot(void) {
#ifdef _arch_dreamcast
  const uint32_t safe = CONT_X | CONT_Y;
  int normal = 0;
  for (int wait = 0; wait < 6 && !normal; ++wait) { /* the pads answer once per frame */
    for (int port = 0; port < MAPLE_PORT_COUNT; ++port) {
      maple_device_t *pad = maple_enum_type(port, MAPLE_FUNC_CONTROLLER);
      const cont_state_t *state = pad == NULL ? NULL : maple_dev_status(pad);
      normal |= state != NULL && (state->buttons & safe) == safe;
    }
    thd_sleep(17);
  }
  if (normal) {
    printf("video: X and Y held, normal mode\n");
    return;
  }
  if (hal_profiles_reload() >= 0 && hal_profiles_state > 0)
    hal_options.video = dc_video_usable(hal_profiles.video, dc_video_vga());
  if (dc_video_set(hal_options.video) < 0)
    hal_options.video = DC_VIDEO_NORMAL;
#endif
}

int dc_menu_screen(const char *alldata_path, const char *elf_path,
                     dc_screen_t initial_screen) {
#ifndef _arch_dreamcast
  (void)alldata_path;
  (void)elf_path;
  (void)initial_screen;
  return 0;
#else
  static int entered;
  hal_ui_t *u;
  pvr_poly_cxt_t cxt;
  int audio_open = 0;
  int rc = -1;
  uint64_t menu_started = timer_ms_gettime64();

  if ((int)initial_screen < 0 || initial_screen >= DC_SCREEN_COUNT)
    initial_screen = DC_SCREEN_MAIN;
  if (hal_menu_state == NULL) {
    uint64_t t0 = timer_ms_gettime64();
    hal_menu_state = hal_menu_open(alldata_path, elf_path);
    if (hal_menu_state == NULL)
      return -1;
    printf("hal: menu data resident in %llu ms\n",
           (unsigned long long)(timer_ms_gettime64() - t0));
  }
  u = hal_menu_state;
  if (initial_screen == DC_SCREEN_ACHIEVEMENTS && !dc_menu_achievements_ready())
    initial_screen = DC_SCREEN_MAIN;
  if (!entered || u->screen != initial_screen) {
    u->screen = initial_screen;
    u->selected = ps2_menu_default_focus(initial_screen);
    if (initial_screen == DC_SCREEN_TITLE) {
      u->cur_x = 260 + (400 - 260) * 2 / 3;
      u->cur_y = 360 + (380 - 360) * 2 / 3 + dc_display_viewport().y;
    }
  }
  if (initial_screen == DC_SCREEN_ACHIEVEMENTS) {
    u->selected = HAL_ACH_QUIT;
    u->ach_tab = 1;
  }
  entered = 1;
  u->status[0] = '\0';
  u->request = DC_REQUEST_NONE;
  u->menu_music = 0;
  hal_audio_ready = 0;

  if (ps2_audio_open("/cd/DATA.CAT", "/cd/AGE2.ELF") == 0) {
    audio_open = 1;
    hal_audio_ready = 1;
    if (initial_screen == DC_SCREEN_ACHIEVEMENTS) {
      int p = hal_ach_summary.active_player;
      uint16_t music;
      if (p < 1 || p >= hal_ach_summary.player_count) {
        fprintf(stderr, "hal: achievements active player missing\n");
        ps2_audio_close();
        hal_audio_ready = 0;
        return -1;
      }
      /* 23F1B0: defeat, a wonder or relic victory, or any other. */
      music = hal_ach_summary.status[p] != 1 ? 0x3003 :
              hal_ach_summary.reason == 100 || hal_ach_summary.reason == 101 ? 0x3002 : 0x3001;
      if (ps2_audio_play(0x2008, 64, 127, hal_options.sound_volume) < 0)
        fprintf(stderr, "hal: achievements opening cue unavailable\n");
      if (ps2_audio_stream_start(music, hal_options.music_volume) < 0)
        fprintf(stderr, "hal: achievements music unavailable\n");
    }
  } else {
    fprintf(stderr, "hal: original DATA.CAT unavailable for menu BGM\n");
  }
  if (dc_video_pvr_init() != 0) {
    if (audio_open)
      ps2_audio_close();
    hal_audio_ready = 0;
    return -1;
  }
  hal_tex = pvr_mem_malloc((size_t)TEX_W * TEX_H * sizeof(uint16_t));
  if (hal_tex == NULL)
    goto pvr_cleanup;
  pvr_poly_cxt_txr(&cxt, PVR_LIST_OP_POLY,
                   PVR_TXRFMT_RGB565 | PVR_TXRFMT_NONTWIDDLED, TEX_W, TEX_H,
                   hal_tex, PVR_FILTER_NONE);
  pvr_poly_compile(&hal_hdr, &cxt);
  pvr_set_bg_color(0.0f, 0.0f, 0.0f);
  load_hal_cursor();

  hal_ui = u;
  hal_quit_requested = 0;
  hal_runtime_error = 0;
  {
    static const dc_boot_card_io_t io = {NULL, hal_card_present, hal_card_free,
                                         hal_card_players, hal_card_games};
    hal_card_io = &io;
  }
  if (initial_screen == DC_SCREEN_KONAMI) {
    u->logo_phase = u->logo_hold = 0;
    u->logo_alpha = 128;
    u->logo_tick = hal_now_ms();
    u->mouse_attached = 0;
  }
  if (initial_screen == DC_SCREEN_TITLE) {
    u->title_phase = 0;
    u->title_alpha = 128;
    u->title_tick = hal_now_ms();
  }

  if (initial_screen == DC_SCREEN_CAMPAIGN_END &&
      hal_multimedia_begin(u, hal_result_campaign, hal_result_scenario,
                           ps2_ui_language()) < 0)
    goto pvr_cleanup;
  if (initial_screen == DC_SCREEN_CREDITS && hal_credits_begin(u) < 0)
    goto pvr_cleanup;

  if (hal_load_failed && u->screen != DC_SCREEN_ACHIEVEMENTS) {
    hal_load_failed = 0;
    (void)hal_saves_open(u, hal_saves_io(), 50126);
  }
  show_current_ps2_screen(u);
  printf("hal: menu ready in %llu ms\n",
         (unsigned long long)(timer_ms_gettime64() - menu_started));
  printf("hal: original PS2 menus, screen %d\n",
         (int)u->screen);
  while (!hal_quit_requested) {
    ++hal_turns;
    (void)ps2_audio_stream_tick(hal_options.music_volume);
    poll_interactive_ui(u);
    present_pvr_frame();
  }
  if (hal_runtime_error)
    goto pvr_cleanup;
  printf("hal: menu loop left at %lu ms\n", (unsigned long)hal_now_ms());
  rc = u->request;

pvr_cleanup:
  if (audio_open)
    ps2_audio_close();
  hal_audio_ready = 0;
  hal_ui = NULL;
  if (hal_cur_tex != NULL) {
    pvr_mem_free(hal_cur_tex);
    hal_cur_tex = NULL;
  }
  if (hal_tex != NULL) {
    pvr_mem_free(hal_tex);
    hal_tex = NULL;
  }
  pvr_shutdown();
  dc_video_start();
  if (rc == DC_REQUEST_LANGUAGE_SELECTED || rc == DC_REQUEST_INTRO_FINISHED ||
      rc == DC_REQUEST_ASPECT_SELECTED) {
    hal_menu_free(hal_menu_state);
    hal_menu_state = NULL;
    entered = 0;
  }
  return rc;
#endif
}

static void hal_release_menu_gfx(hal_ui_t *u) {
  hal_drop_menu_cache(u);
  free(u->bg);
  u->bg = NULL;
  free(u->fb16);
  u->fb16 = NULL;
  drs_close_archive(&u->archive);
  ps2_campaign_release_staging();
}

int dc_menu_play_scenario(const char *alldata_path, const char *elf_path) {
#ifndef _arch_dreamcast
  (void)alldata_path;
  (void)elf_path;
  return -1;
#else
  hal_ui_t *u = hal_menu_state;
  ps2_campaign_session_t *session;
  dc_live_game_t game = {0};
  int rc, campaign;
  const char *play_error = NULL;

  if (u == NULL || u->session == NULL) {
    fprintf(stderr, "hal: missing live scenario session\n");
    dc_live_play_show_error("missing live scenario session");
    return -1;
  }

  /* The live renderer needs the menu's RAM budget. Keep the loaded session,
   * then drop menu-only buffers before it creates its world and PVR texture. */
  session = u->session;
  campaign = session->campaign_resource == 0 ? -1
                                              : hal_campaign_record(u, u->screen);
  if (session->campaign_resource != 0 && campaign < 0) {
    fprintf(stderr, "hal: campaign record missing for resource %u\n",
            (unsigned)session->campaign_resource);
    dc_live_play_show_error("campaign record missing for live scenario");
    return -1;
  }
  /* Preserve the played scenario before 342C30 advances the campaign record. */
  hal_result_origin(campaign >= 0 ? u->screen : DC_SCREEN_MAIN,
                     session->scenario_index + 1, 0);
  u->session = NULL;
  hal_release_menu_gfx(u);
  game.load = hal_load_data;
  game.load_size = hal_load_size;
  hal_load_data = NULL;
  game.net = hal_net != NULL ? &hal_net->game : NULL;
  for (;;) {
    ps2_live_save_info_t info;
    dc_screen_t screen;
    memset(&game.info, 0, sizeof game.info);
    game.info.campaign = campaign < 0 ? -1 : ps2_menu_campaign_index(u->screen);
    game.info.scenario = session->scenario_index;
    if (campaign < 0)
      game.info.rms = u->session_settings;
    rc = dc_live_play_run(session, alldata_path, elf_path, &game);
    if (rc == DC_LIVE_RESTART) {
      if (hal_restart_session(u, &session, campaign) == 0)
        continue;
      play_error = "scenario restart failed";
      rc = -1;
      break;
    }
    if (rc == DC_LIVE_LOAD_FAILED) {
      /* Back to the game that was being played, if there was one. */
      free(game.load);
      game.load = game.previous;
      game.load_size = game.previous_size;
      game.previous = NULL;
      game.load_failed = 1;
      if (game.load == NULL) {
        hal_load_failed = 1;
        rc = 0;
        break;
      }
    } else if (rc != DC_LIVE_LOAD)
      break;
    ps2_campaign_session_release(session);
    session = NULL;
    while (session == NULL && game.load != NULL) {
      if (ps2_live_save_peek(game.load, game.load_size, &info) == 0)
        session = hal_saved_session(u, &info, &screen);
      if (session == NULL) {
        free(game.load);
        game.load = game.previous;
        game.load_size = game.previous_size;
        game.previous = NULL;
        game.load_failed = 1;
      }
    }
    if (session == NULL) {
      play_error = "saved game could not be prepared";
      rc = -1;
      break;
    }
    u->screen = screen;
    campaign = info.campaign < 0 ? -1 : hal_campaign_record(u, screen);
    hal_result_origin(campaign >= 0 ? screen : DC_SCREEN_MAIN,
                      session->scenario_index + 1, 0);
  }
  free(game.load);
  free(game.previous);
  if (play_error != NULL)
    dc_live_play_show_error(play_error);
  /* 2FC780: only campaign 8 (Wallace) bypasses Achievements. */
  (void)dc_menu_set_achievements(
      campaign < 0 || ps2_menu_campaign_number(u->screen) != 8
          ? dc_live_play_summary() : NULL);
  dc_live_play_clear_summary();
  hal_replay_ready = 0;
  hal_ach_leave = hal_net != NULL ? hal_now_ms() + DC_LIVE_NET_SUMMARY_MS : 0;
  hal_net_release();
  if (session != NULL && hal_ach_leave == 0 && dc_menu_achievements_ready())
    hal_replay_keep(session, campaign < 0 ? -1 : ps2_menu_campaign_index(u->screen),
                    &u->session_settings);
  hal_replay_loaded = game.loaded;
  hal_result_won = rc == 1;
  if (rc == 1) {
    if (campaign >= 0) {
      ps2_campaign_progress_t saved_progress = {0};
      int i;
      ps2_func_342C30(&u->records[campaign]);
      /* After a saved game of a mission further on, no mission in between may
       * stay closed for ever. */
      for (i = 0; i < u->records[campaign].current && i < PS2_CAMPAIGN_MAX_STATUS; ++i)
        if (u->records[campaign].status[i] == 0)
          u->records[campaign].status[i] = 2;
      hal_saved_unlocked[campaign] = u->records[campaign].unlocked;
      memcpy(hal_saved_status[campaign], u->records[campaign].status,
             sizeof(hal_saved_status[campaign]));
      for (i = 0; i < PS2_CAMPAIGN_COUNT; ++i) {
        saved_progress.unlocked[i] = (uint8_t)hal_saved_unlocked[i];
        memcpy(saved_progress.status[i], hal_saved_status[i],
               sizeof(saved_progress.status[i]));
      }
      if (hal_player_ready) {
        for (i = 0; i < PS2_CAMPAIGN_COUNT; ++i) {
          hal_player.progress.unlocked[i] = (uint8_t)u->records[i].unlocked;
          memcpy(hal_player.progress.status[i], u->records[i].status,
                   sizeof hal_player.progress.status[i]);
        }
        /* Unsaved New Player remains RAM-only until explicit Save Player. */
        if (hal_player_index >= 0 && hal_player_store() < 0)
          fprintf(stderr, "hal: player's victory remains in RAM; save failed\n");
      } else
        hal_vmu_store_campaign_progress(&saved_progress);
    }
  }
  ps2_campaign_session_release(session);

  /* Reopen original menu assets if main.c returns to the menu afterwards. */
  hal_menu_free(u);
  hal_menu_state = NULL;
  return rc;
#endif
}
