#include "dc_live_play.h"
#include "dc_kcet_hal.h"
#include "drs.h"
#include "genie_data.h"
#include "ps2_campaign.h"
#include "ps2_audio.h"
#include "ps2_ui.h"

#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char lp_render_diagnostic[256];

const char *dc_live_play_last_render_error(void) {
  return lp_render_diagnostic;
}

static void lp_render_error(const char *format, ...) {
  va_list args;
  va_start(args, format);
  if (lp_render_diagnostic[0] == '\0') {
    vsnprintf(lp_render_diagnostic, sizeof lp_render_diagnostic, format, args);
    lp_render_diagnostic[strcspn(lp_render_diagnostic, "\r\n")] = '\0';
  }
  va_end(args);
  va_start(args, format);
  fputs("live play: ", stderr);
  vfprintf(stderr, format, args);
  va_end(args);
}

#ifdef _arch_dreamcast
#include <dc/maple.h>
#include <dc/maple/controller.h>
#include <dc/maple/mouse.h>
#include <dc/pvr.h>
#include <dc/video.h>
#include <kos/mutex.h>
#include <kos/thread.h>
#include <kos/timer.h>

#include "player.h"
#endif

/* Original in-game HUD art in interfac.drs: a 640x57 resource bar
 * (56200 + civ) and a 161 line bottom panel (56213 + civ, frame 0 = info and
 * command area, frame 1 = minimap diamond). Both pictures carry black
 * overscan bands that the game keeps off the 640x448 screen: 24AED0 draws the
 * bar at y = -16 and 2432C0 places the bottom panels at y = 0x12F with the
 * minimap panel at x = 0x194, which hides frame 0 from column 404 on. The
 * world view is the remaining 0x29..0x12F band. */
enum {
  LP_HUD_TOP_Y = -16,
  LP_HUD_TOP_H = 57,
  LP_HUD_BOT_Y = 0x12F,
  LP_CLIP_TOP = LP_HUD_TOP_Y + LP_HUD_TOP_H,
  LP_CLIP_BOTTOM = LP_HUD_BOT_Y,
  LP_VIEW_CY = (LP_CLIP_TOP + LP_CLIP_BOTTOM) / 2,
  LP_TILE_HALF_W = PS2_SCN_SCALE_X,
  LP_TILE_HALF_H = PS2_SCN_SCALE_Y,
  LP_ELEV_STEP = PS2_SCN_SCALE_Y,
  LP_MAX_BLOBS = 48,
  LP_MAX_FRAMES = 64,
  LP_MM_PANEL_X = 0x194,
  LP_MM_X = 0x19B,
  LP_MM_Y = 0x13E,
  LP_MM_W = 0xC5,
  LP_MM_H = 99,
  /* 2432C0 window; 1A2DC0 generates its 99 native scanlines. */
  LP_MAX_CMDS = DC_LIVE_COMMAND_PAGE_SIZE,
  LP_CMD_X = 0x17,
  LP_CMD_Y = LP_CLIP_BOTTOM + 8,
  LP_CMD_W = 190,
  LP_CMD_H = 19,
  LP_CMD_STEP = 19,
  /* Info window 0x106C: (0xE3, 0x133) 0xAF x 0x9D; text kept inside the
   * parchment border and above the overscan rows. */
  LP_INFO_X = 0xE3 + 8,
  LP_INFO_Y = 0x133 + 8,
  LP_INFO_W = 0xAF - 16,
  LP_INFO_H = 112,
  DC_LIVE_DIALOG_W = 336,
  DC_LIVE_DIALOG_H = 338,
  /* Menu Dialog (1D99D20) places its 336x338 background at (0xA0, 0x59). */
  DC_LIVE_DIALOG_X = 160,
  DC_LIVE_DIALOG_Y = 89,
  DC_LIVE_DIALOG_BTN_W = 240,
  DC_LIVE_DIALOG_BTN_H = 34,
  DC_LIVE_DIALOG_BTN_STEP = 46,
  LP_MAX_CURSORS = 24,
  LP_CUR_ARROW = 0,
  LP_CUR_ATTACK = 4,
  LP_CUR_BUILD = 7
};

/* interfac.drs resources: dialog "Menu" (bina 50015 -> 56232), Objectives
 * (bina 50016 -> 56238) and the btn6_2 button tile named by those sins. */
enum {
  LP_SLP_HUD_TOP = 56200,
  LP_SLP_HUD_BOTTOM = 56213,
  LP_SLP_DLG_MENU = 56232,
  LP_SLP_DLG_OBJECTIVES = 56238,
  LP_SLP_DLG_TIME = 56240,
  LP_SLP_DLG_CHAT = 50224,
  LP_SLP_BUTTON = 50606,
  LP_SLP_ICONS = 50705,
  LP_ICON_COUNT = 52,
  LP_ICON_CELL = 0x28,
  LP_ICON_COLS = 5,
  /* ico_unit.shp: kind 2 SLP whose records place each unit icon inside the
   * raw 8bpp interface atlas (ALL_DATA.BIN table entry 194, 1024 wide). */
  LP_SLP_UNIT_ICONS = 50730,
  LP_UNIT_ICON_COUNT = 103,
  LP_ICON_ATLAS_RESOURCE = 194,
  LP_ICON_ATLAS_W = 1024,
  LP_ICON_TRAIN = 1000,
  LP_ICON_TECH = 2000,
  LP_SLP_RESEARCH_ICONS = 0xC629,
  /* Game screen buttons (23FF80): Menu (56227, 33x33) and the six minimap
   * buttons (56260, 35x35); Menu Dialog row icons btngame2.slp (50726) and
   * its help3_ps.slp picture (56243). */
  LP_SLP_HUD_MENU_BTN = 56227,
  LP_SLP_HUD_MM_BTNS = 56260,
  LP_SLP_MENU_ICONS = 50726,
  LP_SLP_MENU_HELP = 56243,
  LP_SLP_DIPLOMACY_STANCE = 56236,
  LP_SLP_DIPLOMACY_RECIPROCAL = 56237,
  LP_SLP_CONFIG_BUTTON = 53009,
  /* Object info panel 2E8F90/2E9630 and its command buttons 2E7800 (kind 2
   * atlas cells): 0xC63F button background (frame 0x24 up, 0x25 down),
   * 0xCF0B portrait frame and 0xC612 building portraits. */
  LP_SLP_CMD_BUTTON = 0xC63F,
  LP_CMD_BUTTON_FRAME = 0x24,
  LP_SLP_PORTRAIT_FRAME = 0xCF0B,
  LP_SLP_BUILDING_ICONS = 0xC612,
  LP_PANEL_X = 0xE3,
  LP_PANEL_Y = 0x133,
  /* 243060: game+0x17A6 is -0xD3 in the wide state (game+0x17A4 == 0), so
   * the info window grows to 0x182 and the command grid leaves the screen. */
  LP_PANEL_W = 0xAF,
  LP_PANEL_WIDE_SHIFT = 0xD3,
  /* 2E9630 helpers: 0xC621 command pictures (construction 0x1E/0x1F),
   * 0xC62B stat row icons and 0xC64C progress bar (frame 0 back, 1 fill). */
  LP_SLP_COMMAND_ICONS = 0xC621,
  LP_SLP_STAT_ICONS = 0xC62B,
  LP_SLP_PROGRESS = 0xC64C,
  LP_SLP_ALERTS = 0xDBA6,
  LP_SLP_SHORTCUTS = 0xDBC5,
  LP_ALERT_X = 0x1B3,
  LP_ALERT_Y = 0x0C,
  LP_AIMG_SLOTS = 64
};

/* Game screen button ids handled by 247190. */
enum {
  LP_HB_MENU = 0x0F,
  LP_HB_IDLE_VILLAGER = 0xA1,
  LP_HB_IDLE_MILITARY = 0xAC,
  LP_HB_SWITCH_PANEL = 0xAD,
  LP_HB_LAST_EVENT = 0xAF,
  LP_HB_SHORTCUT = 0xB0,
  LP_HB_GROUPING = 0xB1,
  LP_HUD_BTN_COUNT = 7
};

/* Layout 2432C0: button id, rect, picture frame and the original rollover
 * string. */
static const struct {
  int id, x, y, w, h, frame, text;
} lp_hud_btn[LP_HUD_BTN_COUNT] = {
    {LP_HB_MENU, 0x24E, 0x07, 33, 33, 0, 4115},
    {LP_HB_SWITCH_PANEL, 0x196, 0x140, 35, 35, 2, 40115},
    {LP_HB_SHORTCUT, 0x243, 0x140, 35, 35, 6, 40114},
    {LP_HB_IDLE_VILLAGER, 0x196, 0x180, 35, 35, 4, 40108},
    {LP_HB_GROUPING, 0x243, 0x180, 35, 35, 10, 40118},
    {LP_HB_IDLE_MILITARY, 0x1BA, 0x18E, 35, 35, 12, 40116},
    {LP_HB_LAST_EVENT, 0x21F, 0x18E, 35, 35, 8, 40117},
};

/* Single player Menu Dialog rows (SMENU tables 1DAE200/230/260/290): label,
 * help string, action id and btngame2.slp frame. */
enum {
  LP_MENU_MESSAGE_LOG,
  LP_MENU_DIPLOMACY,
  LP_MENU_OBJECTIVES,
  LP_MENU_OPTIONS,
  LP_MENU_TIME,
  LP_MENU_MEMORY_CARD,
  LP_MENU_RESTART,
  LP_MENU_QUIT,
  LP_MENU_RETURN,
  LP_MENU_ITEMS
};
static const struct {
  int label, help, action, frame;
} lp_menu_rows[LP_MENU_ITEMS] = {
    {9687, 4913, 14, 2},  {9851, 4914, 15, 6},  {10910, 4945, 16, 8},
    {9274, 4950, 5, 0},   {13519, 4951, 18, 13}, {9293, 4952, 19, 15},
    {9279, 4953, 11, 17}, {9273, 4954, 4, 19},  {9275, 9413, 6, 21},
};
enum {
  LP_MENU_ROW_X = 34,
  LP_MENU_ROW_Y = 46,
  LP_MENU_ROW_W = 262,
  LP_MENU_ROW_H = 26,
  LP_MENU_HELP_X = 183,
  LP_MENU_HELP_Y = 284
};

enum {
  LP_XIMG_HUD = 0,
  LP_XIMG_MENU = LP_XIMG_HUD + LP_HUD_BTN_COUNT,
  LP_XIMG_MENU_HELP = LP_XIMG_MENU + LP_MENU_ITEMS,
  LP_XIMG_DIPLOMACY = LP_XIMG_MENU_HELP + 1,
  LP_XIMG_DIPLOMACY_RECIPROCAL = LP_XIMG_DIPLOMACY + 3,
  LP_XIMG_CONFIG = LP_XIMG_DIPLOMACY_RECIPROCAL + 3,
  LP_XIMG_CONFIG_LEFT = LP_XIMG_CONFIG + 1,
  LP_XIMG_CONFIG_RIGHT = LP_XIMG_CONFIG + 2,
  LP_XIMG_CONFIG_THUMB = LP_XIMG_CONFIG + 3,
  LP_XIMG_GROUP_HELP = LP_XIMG_CONFIG + 4,
  LP_XIMG_SHORTCUTS = LP_XIMG_GROUP_HELP + 1,
  LP_XIMG_COUNT = LP_XIMG_SHORTCUTS + 48
};

enum {
  LP_IMG_TOP,
  LP_IMG_BOTTOM,
  LP_IMG_MINIMAP,
  LP_IMG_DLG_MENU,
  LP_IMG_DLG_OBJECTIVES,
  LP_IMG_DLG_TIME,
  LP_IMG_DLG_CHAT,
  LP_IMG_BUTTON,
  LP_IMG_COUNT
};

static const int lp_config_labels[10] = {
    9543, 9529, 9544, 9518, 9515, 9514, 9516, 13517, 9527, 9530};

static const int16_t lp_shortcut_master[14] = {
    109, 68, 562, 584, 45, 84, 103, 104, 209, 82, 12, 87, 101, 49};
static const unsigned lp_shortcut_help[23] = {
    0x4A52, 0x4B4C, 0x4B5C, 0x4B5B, 0x4B49, 0x4A53, 0x4B4B, 0x4B4A,
    0x4B4D, 0x4B5A, 0x4B45, 0x4B46, 0x4B47, 0x4B48, 0x4A51, 0x4A55,
    0x4A54, 0x1014, 0xDAC1, 0x102C, 0x4B5F, 0x4B5D, 0x4B5E};

/* Bevel palette indexes of the dialog sins (bevel_colors). */
static const uint8_t lp_bevel[6] = {123, 91, 73, 73, 72, 58};

typedef struct {
  int32_t slp;
  uint8_t *blob;
  uint32_t size;
  unsigned frames;
  uint8_t missed;
} lp_blob_t;

typedef struct {
  int32_t slp;
  uint16_t frame;
  uint8_t team;
  uint8_t valid;
  int is1555;
  unsigned opaque;
  drs_bitmap_t bm;
} lp_frame_t;

#define LP_MAX_TERRAINS 42

typedef struct {
  int w, h, hx, hy;
  uint16_t *px;
} lp_cursor_t;

/* Palette-indexed interface SLP frame; index 255 is transparent. */
typedef struct {
  uint8_t *px;
  int w, h;
} lp_img_t;

/* Atlas cell keyed by SLP, frame and player colour base. */
typedef struct {
  lp_img_t im;
  int32_t slp;
  uint16_t frame;
  uint8_t team;
  uint8_t state; /* 0 empty, 1 loaded, 2 unavailable */
} lp_aimg_t;

typedef struct lp_draw_item lp_draw_item_t;

/* Views of 1A2EF0's scanlines (+0x150) and selected diagonals (+0x154). */
typedef struct {
  int16_t row, x0, y0, pixel_width;
  uint8_t selected;
  float step, inverse, forward, bias;
} lp_minimap_diagonal_t;

typedef struct {
  int width, height, pixel_height;
  struct { int16_t diagonal, left, width; } rows[LP_MM_H];
  lp_minimap_diagonal_t diagonals[399];
} lp_minimap_geometry_t;

typedef struct {
  FILE *fa;
  lp_minimap_geometry_t minimap;
  drs_archive_t ar0, ar1, ar2;
  int ar_ready, ar2_ready;
  lp_img_t img[LP_IMG_COUNT];
  uint8_t img_tried[LP_IMG_COUNT];
  lp_img_t icon[LP_ICON_COUNT];
  uint8_t icon_tried[LP_ICON_COUNT];
  lp_img_t uicon[LP_UNIT_ICON_COUNT];
  uint8_t uicon_tried[LP_UNIT_ICON_COUNT];
  lp_img_t ximg[LP_XIMG_COUNT];
  uint8_t ximg_tried[LP_XIMG_COUNT];
  lp_aimg_t aimg[LP_AIMG_SLOTS];
  unsigned next_aimg;
  uint16_t lut[256];
  drs_bitmap_t *ter_tex[LP_MAX_TERRAINS];
  uint8_t ter_frames[LP_MAX_TERRAINS];
  uint8_t ter_tried[LP_MAX_TERRAINS];
  lp_cursor_t cursors[LP_MAX_CURSORS];
  unsigned ncursors;
  uint8_t pal[256][3];
  int pal_ready;
  uint8_t *atlas4;
  size_t atlas4_size;
  lp_blob_t blobs[LP_MAX_BLOBS];
  unsigned nblobs;
  lp_frame_t frames[LP_MAX_FRAMES];
  unsigned next_frame;
  lp_draw_item_t *draw_items;
  size_t draw_items_capacity;
  struct lp_graphic_item *graphic_items;
  size_t graphic_items_count, graphic_items_capacity;
} lp_cache_t;

struct lp_draw_item {
  const ps2_object_t *obj;
  int sx, sy, ground_x, ground_y;
  ps2_object_draw_plan_t plan;
};

typedef struct lp_graphic_item {
  const ps2_graphic_t *graphic;
  int32_t direction, frame, sx, sy, depth;
  size_t sequence, object_index;
  uint8_t layer, team, vis, geometry;
} lp_graphic_item_t;

typedef struct {
  lp_cache_t *cache;
  size_t object_index;
  int32_t depth;
  uint8_t team, vis;
  unsigned maximum_layer;
} lp_graphic_context_t;

typedef struct {
  int cur_x, cur_y;
  int cur_kind;
  dc_live_menu_t menu;
  dc_live_commands_t commands;
  /* Command button held under the pointer (2E7800 +0x228), or -1. */
  int cmd_pressed;
  /* The Y/X pad shortcut has no pointer, so its slot shows the down frame. */
  int cmd_focus_visible;
  int16_t build_master_id;
  int warn_frames;
  int drag_active;
  int drag_x0, drag_y0, drag_x1, drag_y1;
  uint64_t click_ms;
  int click_x, click_y;
  int32_t idle_ids[2];
  int show_building_counts; /* game+0x17C8 */
  /* game+0x17A4: 0 wide, 2 narrow (button 0xAD toggles). */
  int panel_wide;
  int panel_pressed;
  /* game+0x17B4 notification window (2F57F0): five slots of picture,
   * frame, real-time expiry and tint player, plus the visible count. */
  struct {
    int used, picture, frame, player;
    uint64_t expire_ms;
  } alert[5];
  int alert_count;
} lp_ui_state_t;

static uint16_t rgb_to_565(uint8_t r, uint8_t g, uint8_t b) {
  return (uint16_t)(((uint16_t)(r & 0xF8u) << 8) |
                    ((uint16_t)(g & 0xFCu) << 3) | ((uint16_t)b >> 3));
}

static uint16_t argb1555_to_565(uint16_t p) {
  unsigned r = ((p >> 10) & 0x1Fu) << 3;
  unsigned g = ((p >> 5) & 0x1Fu) << 3;
  unsigned b = (p & 0x1Fu) << 3;
  return rgb_to_565((uint8_t)r, (uint8_t)g, (uint8_t)b);
}

static uint16_t argb4444_to_565(uint16_t p) {
  unsigned r = ((p >> 8) & 0xFu) * 17u;
  unsigned g = ((p >> 4) & 0xFu) * 17u;
  unsigned b = (p & 0xFu) * 17u;
  return rgb_to_565((uint8_t)r, (uint8_t)g, (uint8_t)b);
}

static uint32_t rd_le32(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
         ((uint32_t)p[3] << 24);
}

static uint16_t rd_le16(const uint8_t *p) {
  return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint8_t team_base_for_player(int p) {
  static const uint8_t bases[9] = {128, 16, 32, 48, 64, 80, 96, 112, 128};
  if (p < 0 || p >= 9)
    return DRS_TEAM_BLUE;
  return bases[p];
}

static uint16_t player_color_565(int p) {
  static const uint8_t cols[9][3] = {
      {180, 180, 180}, {48, 112, 240}, {224, 52, 48},
      {64, 200, 72},   {236, 208, 48}, {64, 212, 224},
      {204, 68, 212},  {236, 132, 36}, {172, 172, 172}};
  if (p < 0 || p >= 9)
    p = 0;
  return rgb_to_565(cols[p][0], cols[p][1], cols[p][2]);
}

static void lp_load_cursors(lp_cache_t *c, const char *data_path) {
  char path[512];
  uint8_t hdr[8];
  const char *slash = strrchr(data_path, '/');
  size_t dir = slash != NULL ? (size_t)(slash - data_path) + 1u : 0u;
  unsigned i, count;
  FILE *f;

  if (dir + sizeof "UI/CURSORS.BIN" > sizeof path)
    return;
  memcpy(path, data_path, dir);
  memcpy(path + dir, "UI/CURSORS.BIN", sizeof "UI/CURSORS.BIN");
  f = fopen(path, "rb");
  if (f == NULL)
    return;
  if (fread(hdr, 1, 6, f) != 6 || memcmp(hdr, "AOEK", 4) != 0) {
    fclose(f);
    return;
  }
  count = rd_le16(hdr + 4);
  if (count > LP_MAX_CURSORS)
    count = LP_MAX_CURSORS;
  for (i = 0; i < count; ++i) {
    lp_cursor_t *cur = &c->cursors[i];
    int w, h;
    if (fread(hdr, 1, 8, f) != 8)
      break;
    w = (int16_t)rd_le16(hdr);
    h = (int16_t)rd_le16(hdr + 2);
    if (w <= 0 || h <= 0 || w > 48 || h > 48)
      break;
    cur->px = malloc((size_t)w * (size_t)h * sizeof *cur->px);
    if (cur->px == NULL || fread(cur->px, 2, (size_t)w * (size_t)h, f) !=
                               (size_t)w * (size_t)h) {
      free(cur->px);
      cur->px = NULL;
      break;
    }
    cur->w = w;
    cur->h = h;
    cur->hx = (int16_t)rd_le16(hdr + 4);
    cur->hy = (int16_t)rd_le16(hdr + 6);
    c->ncursors = i + 1u;
  }
  fclose(f);
}

static void lp_cache_init(lp_cache_t *c, const char *data_path) {
  memset(c, 0, sizeof *c);
  if (data_path == NULL)
    return;
  lp_load_cursors(c, data_path);
  c->fa = fopen(data_path, "rb");
  if (c->fa == NULL)
    return;
  /* Unbuffered: drs_read_at then reaches KOS with sector offsets and aligned
   * buffers (multi-sector DMA) instead of one CD sector per stdio refill. */
  if (setvbuf(c->fa, NULL, _IONBF, 0) != 0) {
    fclose(c->fa);
    c->fa = NULL;
    return;
  }
  if (drs_open_archive(c->fa, DRS_ARCHIVE_GRAPHICS, &c->ar0) != 0 ||
      drs_open_archive(c->fa, DRS_ARCHIVE_INTERFACE, &c->ar1) != 0) {
    drs_close_archive(&c->ar0);
    drs_close_archive(&c->ar1);
    fclose(c->fa);
    c->fa = NULL;
    return;
  }
  c->ar_ready = 1;
  c->ar2_ready = drs_open_archive(c->fa, DRS_ARCHIVE_TERRAIN, &c->ar2) == 0;
  if (drs_load_palette(c->fa, &c->ar1, 50500, c->pal) == 0 ||
      drs_load_palette(c->fa, &c->ar1, 50532, c->pal) == 0) {
    unsigned k;
    c->pal_ready = 1;
    for (k = 0; k < 256u; ++k)
      c->lut[k] = rgb_to_565(c->pal[k][0], c->pal[k][1], c->pal[k][2]);
  }
}

static void lp_cache_free(lp_cache_t *c) {
  unsigned i;
  free(c->draw_items);
  free(c->graphic_items);
  free(c->atlas4);
  for (i = 0; i < LP_IMG_COUNT; ++i)
    free(c->img[i].px);
  for (i = 0; i < LP_ICON_COUNT; ++i)
    free(c->icon[i].px);
  for (i = 0; i < LP_UNIT_ICON_COUNT; ++i)
    free(c->uicon[i].px);
  for (i = 0; i < LP_XIMG_COUNT; ++i)
    free(c->ximg[i].px);
  for (i = 0; i < LP_AIMG_SLOTS; ++i)
    free(c->aimg[i].im.px);
  for (i = 0; i < c->ncursors; ++i)
    free(c->cursors[i].px);
  for (i = 0; i < c->nblobs; ++i)
    free(c->blobs[i].blob);
  for (i = 0; i < LP_MAX_FRAMES; ++i) {
    if (c->frames[i].valid)
      drs_bitmap_free(&c->frames[i].bm);
  }
  for (i = 0; i < LP_MAX_TERRAINS; ++i) {
    unsigned k;
    for (k = 0; c->ter_tex[i] != NULL && k < c->ter_frames[i]; ++k)
      drs_bitmap_free(&c->ter_tex[i][k]);
    free(c->ter_tex[i]);
  }
  if (c->ar2_ready)
    drs_close_archive(&c->ar2);
  if (c->ar_ready) {
    drs_close_archive(&c->ar0);
    drs_close_archive(&c->ar1);
  }
  if (c->fa != NULL)
    fclose(c->fa);
  memset(c, 0, sizeof *c);
}

static const lp_blob_t *lp_get_blob(lp_cache_t *c, int32_t slp, int *error) {
  unsigned i;
  uint32_t off = 0, sz = 0;
  lp_blob_t *b;
  size_t retained = 0;
  const size_t budget = LP_MAX_BLOBS * 192u * 1024u;
  *error = 0;
  if (!c->ar_ready || !c->pal_ready || slp < 0) {
    lp_render_error("invalid graphic archive/palette binding (SLP %ld)\n", (long)slp);
    *error = -1;
    return NULL;
  }
  for (i = 0; i < c->nblobs; ++i) {
    if (c->blobs[i].slp == slp) {
      *error = c->blobs[i].missed > 1 ? -1 : 0;
      return c->blobs[i].missed ? NULL : &c->blobs[i];
    }
  }
  b = &c->blobs[c->nblobs < LP_MAX_BLOBS ? c->nblobs++
                                         : (slp & 0x3FFFFFFFu) % LP_MAX_BLOBS];
  if (b->blob != NULL) {
    free(b->blob);
    b->blob = NULL;
  }
  memset(b, 0, sizeof *b);
  b->slp = slp;
  if (drs_find(&c->ar0, "slp", slp, &off, &sz) != 0) {
    fprintf(stderr, "live play: graphic SLP %ld absent from archive\n", (long)slp);
    b->missed = 1;
    return NULL;
  }
  if (sz > budget) {
    lp_render_error("graphic SLP %ld exceeds raw cache budget (%lu bytes)\n",
            (long)slp, (unsigned long)sz);
    b->missed = 2;
    *error = -1;
    return NULL;
  }
  for (i = 0; i < c->nblobs; ++i)
    if (c->blobs[i].blob != NULL)
      retained += c->blobs[i].size;
  /* Retain the old aggregate ceiling, without rejecting valid larger SLPs. */
  for (i = 0; retained > budget - sz && i < c->nblobs; ++i) {
    lp_blob_t *old = &c->blobs[i];
    if (old->blob == NULL)
      continue;
    retained -= old->size;
    free(old->blob);
    memset(old, 0, sizeof *old);
    old->slp = -1;
  }
  if (drs_read_blob(c->fa, off, sz, &b->blob) != 0) {
    lp_render_error("could not read graphic SLP %ld (%lu bytes)\n", (long)slp,
                     (unsigned long)sz);
    b->missed = 2;
    *error = -1;
    return NULL;
  }
  b->size = sz;
  b->frames = drs_frame_count(b->blob, sz);
  if (b->frames == 0u) {
    lp_render_error("invalid graphic SLP %ld frame table\n", (long)slp);
    free(b->blob);
    b->blob = NULL;
    b->missed = 2;
    *error = -1;
    return NULL;
  }
  return b;
}

/* Decodes every frame of one terrain SLP once; returns NULL if unavailable. */
/* Follows the definition's replacement terrain until one owns an SLP. */
static int lp_terrain_resolve(const ps2_live_world_t *w, int terrain) {
  int hops;
  for (hops = 0; hops < 3 && terrain >= 0 && terrain < LP_MAX_TERRAINS;
       ++hops) {
    uint16_t alt;
    if (w->terrain_slp[terrain] >= 0)
      return terrain;
    alt = (uint16_t)w->terrain_defs[terrain].alternate;
    if (alt >= LP_MAX_TERRAINS)
      break;
    terrain = alt;
  }
  return -1;
}

static drs_bitmap_t *lp_get_terrain(lp_cache_t *c, int terrain, int32_t slp) {
  uint32_t off = 0, sz = 0;
  uint8_t *blob = NULL;
  unsigned n, k;
  if (terrain < 0 || terrain >= LP_MAX_TERRAINS)
    return NULL;
  if (c->ter_tried[terrain])
    return c->ter_tex[terrain];
  c->ter_tried[terrain] = 1;
  if (!c->ar2_ready || !c->pal_ready || slp < 0 ||
      drs_find(&c->ar2, "slp", slp, &off, &sz) != 0 || sz > 192u * 1024u ||
      drs_read_blob(c->fa, off, sz, &blob) != 0)
    return NULL;
  n = drs_frame_count(blob, sz);
  if (n == 0u || n > 25u || memcmp(blob, "4.1k", 4u) != 0) {
    free(blob);
    return NULL;
  }
  c->ter_tex[terrain] = calloc(n, sizeof(drs_bitmap_t));
  if (c->ter_tex[terrain] == NULL) {
    free(blob);
    return NULL;
  }
  for (k = 0; k < n; ++k) {
    if (drs_decode_41k(blob, sz, k, c->pal, &c->ter_tex[terrain][k]) != 0)
      break;
    c->ter_frames[terrain] = (uint8_t)(k + 1u);
  }
  free(blob);
  if (c->ter_frames[terrain] != n) {
    for (k = 0; k < c->ter_frames[terrain]; ++k)
      drs_bitmap_free(&c->ter_tex[terrain][k]);
    free(c->ter_tex[terrain]);
    c->ter_tex[terrain] = NULL;
    c->ter_frames[terrain] = 0;
  }
  return c->ter_tex[terrain];
}

static const lp_frame_t *lp_get_frame(lp_cache_t *c, const lp_blob_t *b,
                                      unsigned frame, uint8_t team) {
  unsigned i;
  lp_frame_t *f;
  int is_1555 = 0;
  int rc = -1;

  for (i = 0; i < LP_MAX_FRAMES; ++i) {
    f = &c->frames[i];
    if (f->valid && f->slp == b->slp && f->frame == frame && f->team == team)
      return f;
  }
  f = &c->frames[c->next_frame];
  c->next_frame = (c->next_frame + 1u) % LP_MAX_FRAMES;
  if (f->valid)
    drs_bitmap_free(&f->bm);
  memset(f, 0, sizeof *f);
  if (b->size >= 8u && memcmp(b->blob, "4.1k", 4u) == 0) {
    is_1555 = 1;
    rc = drs_decode_41k(b->blob, b->size, frame, c->pal, &f->bm);
  } else if (b->size >= 8u && memcmp(b->blob, "4.2k", 4u) == 0) {
    is_1555 = 0;
    rc = drs_decode_42k(b->blob, b->size, frame, c->pal, team, &f->bm);
  } else if (b->size >= 8u && rd_le32(b->blob) == 0u &&
             rd_le16(b->blob + 6u) == 3u) {
    is_1555 = 0;
    rc = drs_decode_k3(b->blob, b->size, frame, c->pal, team, &f->bm);
  } else if (b->size >= 8u && rd_le32(b->blob) == 0u &&
             rd_le16(b->blob + 6u) == 4u) {
    if (c->atlas4 == NULL) {
      const ps2_resource_t *res = ps2_campaign_resource(195);
      if (res == NULL || res->size == 0 || res->size > 512u * 1024u ||
          drs_read_blob(c->fa, res->start_sector * 2048u, res->size,
                        &c->atlas4) != 0) {
        fprintf(stderr, "live play: could not load original kind4 atlas\n");
        return NULL;
      }
      c->atlas4_size = res->size;
    }
    rc = drs_decode_k4(b->blob, b->size, frame, c->atlas4, c->atlas4_size,
                       c->pal, team, &f->bm);
  }
  if (rc != 0 || f->bm.pixels == NULL)
    return NULL;
  f->slp = b->slp;
  f->frame = (uint16_t)frame;
  f->team = team;
  f->is1555 = is_1555;
  for (size_t p = 0; p < (size_t)f->bm.tex_w * f->bm.h; ++p)
    f->opaque += is_1555 ? (f->bm.pixels[p] & 0x8000u) != 0u
                         : ((f->bm.pixels[p] >> 12) & 0xFu) >= 12u;
  f->valid = 1;
  return f;
}

/* Loads frame `frame` of an interface SLP (kind 1: raw 8-bit rows padded to a
 * multiple of 8) once per slot; returns NULL when the data is unavailable. */
static const lp_img_t *lp_img_load(lp_cache_t *c, lp_img_t *im, int32_t slp,
                                   unsigned frame) {
  uint32_t off = 0, sz = 0, pix_off;
  uint8_t *blob = NULL;
  const uint8_t *rec;
  int w, h, stride, y;

  if (!c->ar_ready || !c->pal_ready ||
      drs_find(&c->ar1, "slp", slp, &off, &sz) != 0 || sz < 8u ||
      drs_read_blob(c->fa, off, sz, &blob) != 0)
    return NULL;
  if (frame >= rd_le16(blob + 4) || 8u + 16u * (frame + 1u) > sz)
    goto fail;
  rec = blob + 8u + 16u * frame;
  pix_off = rd_le32(rec);
  w = rd_le16(rec + 8);
  h = rd_le16(rec + 10);
  stride = (w + 7) & ~7;
  if (w <= 0 || h <= 0 || (uint64_t)pix_off + (uint64_t)stride * (uint64_t)h > sz)
    goto fail;
  im->px = malloc((size_t)w * (size_t)h);
  if (im->px == NULL)
    goto fail;
  for (y = 0; y < h; ++y)
    memcpy(im->px + (size_t)y * (size_t)w, blob + pix_off + (size_t)y * stride,
           (size_t)w);
  im->w = w;
  im->h = h;
  free(blob);
  return im;
fail:
  free(blob);
  return NULL;
}

static const lp_img_t *lp_img_get(lp_cache_t *c, int slot, int32_t slp,
                                  unsigned frame) {
  if (c->img_tried[slot])
    return c->img[slot].px != NULL ? &c->img[slot] : NULL;
  c->img_tried[slot] = 1;
  return lp_img_load(c, &c->img[slot], slp, frame);
}

/* Frame `frame` of a kind 2 interface SLP (ico_unit.shp, the game screen
 * buttons): a record {u32 x | y << 16, u16 0, u16 flags, u16 w, u16 h, ...}
 * locating a cell of the 8bpp atlas resource. Flag bit 0x10 marks
 * player-colour cells (indexes 16..23 -> team base). */
static const lp_img_t *lp_atlas_load(lp_cache_t *c, lp_img_t *im, int32_t slp,
                                     unsigned frame, uint8_t team) {
  const ps2_resource_t *res = ps2_campaign_resource(LP_ICON_ATLAS_RESOURCE);
  uint32_t off = 0, sz = 0, coord;
  uint8_t *blob = NULL, *rows;
  const uint8_t *rec;
  unsigned flags, x0, y0, w, h, y, i;

  if (!c->ar_ready || !c->pal_ready || res == NULL ||
      drs_find(&c->ar1, "slp", slp, &off, &sz) != 0 || sz < 8u ||
      drs_read_blob(c->fa, off, sz, &blob) != 0)
    return NULL;
  if (rd_le16(blob + 6) != 2u || frame >= rd_le16(blob + 4) ||
      8u + 16u * (frame + 1u) > sz)
    goto fail;
  rec = blob + 8u + 16u * frame;
  coord = rd_le32(rec);
  flags = rd_le16(rec + 6);
  w = rd_le16(rec + 8);
  h = rd_le16(rec + 10);
  x0 = coord & 0xFFFFu;
  y0 = coord >> 16;
  if (w < 8u || h < 8u || w > 256u || h > 64u || x0 + w > LP_ICON_ATLAS_W ||
      (uint64_t)(y0 + h) * LP_ICON_ATLAS_W > res->size)
    goto fail;
  im->px = malloc((size_t)w * h);
  rows = malloc((size_t)(h - 1u) * LP_ICON_ATLAS_W + w);
  if (im->px == NULL || rows == NULL ||
      drs_read_at(c->fa,
                  res->start_sector * 2048u + y0 * LP_ICON_ATLAS_W + x0, rows,
                  (size_t)(h - 1u) * LP_ICON_ATLAS_W + w) != 0) {
    free(rows);
    free(im->px);
    im->px = NULL;
    goto fail;
  }
  for (y = 0; y < h; ++y)
    memcpy(im->px + (size_t)y * w, rows + (size_t)y * LP_ICON_ATLAS_W, w);
  free(rows);
  if (flags & 0x10u) {
    for (i = 0; i < w * h; ++i)
      if (im->px[i] >= 16u && im->px[i] < 24u)
        im->px[i] = (uint8_t)(team + (im->px[i] - 16u));
  }
  im->w = (int)w;
  im->h = (int)h;
  free(blob);
  return im;
fail:
  free(blob);
  return NULL;
}

/* Command icon: BUILD uses one 36x36 frame of SLP 50705, TRAIN codes
 * LP_ICON_TRAIN + frame of ico_unit.shp; the frame is the unit definition's
 * `icon` field. */
static const lp_img_t *lp_icon_get(lp_cache_t *c, int frame, uint8_t team) {
  if (frame >= LP_ICON_TRAIN && frame < LP_ICON_TRAIN + LP_UNIT_ICON_COUNT) {
    int k = frame - LP_ICON_TRAIN;
    if (c->uicon_tried[k])
      return c->uicon[k].px != NULL ? &c->uicon[k] : NULL;
    c->uicon_tried[k] = 1;
    return lp_atlas_load(c, &c->uicon[k], LP_SLP_UNIT_ICONS, (unsigned)k,
                         team);
  }
  if (frame < 0 || frame >= LP_ICON_COUNT)
    return NULL;
  if (c->icon_tried[frame])
    return c->icon[frame].px != NULL ? &c->icon[frame] : NULL;
  c->icon_tried[frame] = 1;
  return lp_img_load(c, &c->icon[frame], LP_SLP_ICONS, (unsigned)frame);
}

/* Game screen button pictures (kind 2 atlas cells) and Menu Dialog art. */
static const lp_img_t *lp_ximg_get(lp_cache_t *c, int slot) {
  lp_img_t *im = &c->ximg[slot];
  if (c->ximg_tried[slot])
    return im->px != NULL ? im : NULL;
  c->ximg_tried[slot] = 1;
  if (slot < LP_XIMG_MENU)
    return lp_atlas_load(c, im,
                         slot == LP_XIMG_HUD ? LP_SLP_HUD_MENU_BTN
                                             : LP_SLP_HUD_MM_BTNS,
                         (unsigned)lp_hud_btn[slot - LP_XIMG_HUD].frame, 0);
  if (slot < LP_XIMG_MENU_HELP)
    return lp_img_load(c, im, LP_SLP_MENU_ICONS,
                       (unsigned)lp_menu_rows[slot - LP_XIMG_MENU].frame);
  if (slot == LP_XIMG_MENU_HELP)
    return lp_img_load(c, im, LP_SLP_MENU_HELP, 0);
  if (slot < LP_XIMG_DIPLOMACY_RECIPROCAL) {
    static const unsigned frames[3] = {0, 4, 2}; /* ally, neutral, enemy */
    return lp_img_load(c, im, LP_SLP_DIPLOMACY_STANCE,
                       frames[slot - LP_XIMG_DIPLOMACY]);
  }
  if (slot < LP_XIMG_CONFIG) {
    static const unsigned frames[3] = {0, 2, 1};
    return lp_img_load(c, im, LP_SLP_DIPLOMACY_RECIPROCAL,
                       frames[slot - LP_XIMG_DIPLOMACY_RECIPROCAL]);
  }
  if (slot == LP_XIMG_GROUP_HELP)
    return lp_img_load(c, im, 0xDBB3, 0);
  if (slot >= LP_XIMG_SHORTCUTS)
    return lp_img_load(c, im, LP_SLP_SHORTCUTS,
                       (unsigned)(slot - LP_XIMG_SHORTCUTS));
  {
    static const unsigned frames[4] = {0, 19, 17, 12};
    return lp_atlas_load(c, im, LP_SLP_CONFIG_BUTTON,
                         frames[slot - LP_XIMG_CONFIG], 0);
  }
}

static void fill_rect_565(uint16_t *fb, int stride, int w, int h, int x, int y,
                          int rw, int rh, uint16_t col) {
  int r, c;
  int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
  int x1 = x + rw > w ? w : x + rw;
  int y1 = y + rh > h ? h : y + rh;
  for (r = y0; r < y1; ++r) {
    uint16_t *row = fb + r * stride;
    for (c = x0; c < x1; ++c)
      row[c] = col;
  }
}

static void draw_rect_outline(uint16_t *fb, int stride, int w, int h, int x,
                              int y, int rw, int rh, uint16_t col) {
  fill_rect_565(fb, stride, w, h, x, y, rw, 1, col);
  fill_rect_565(fb, stride, w, h, x, y + rh - 1, rw, 1, col);
  fill_rect_565(fb, stride, w, h, x, y, 1, rh, col);
  fill_rect_565(fb, stride, w, h, x + rw - 1, y, 1, rh, col);
}

/* Copies a rectangle of an indexed interface image through the palette. */
static void lp_blit_img(const lp_cache_t *c, const lp_img_t *im, uint16_t *fb,
                        int stride, int fb_w, int fb_h, int sx, int sy, int sw,
                        int sh, int dx, int dy) {
  int y, x;
  for (y = 0; y < sh; ++y) {
    const uint8_t *row;
    int ty = dy + y;
    if (sy + y >= im->h || ty < 0 || ty >= fb_h)
      continue;
    row = im->px + (size_t)(sy + y) * (size_t)im->w;
    for (x = 0; x < sw; ++x) {
      int tx = dx + x;
      uint8_t v;
      if (sx + x >= im->w || tx < 0 || tx >= fb_w)
        continue;
      v = row[sx + x];
      if (v != 255u)
        fb[(size_t)ty * (size_t)stride + (size_t)tx] = c->lut[v];
    }
  }
}

/* Draws `im` at (dx, dy) inside the inclusive clip rectangle (x0,y0)-(x1,y1),
 * like the original panel's set-clip + draw-frame pairs. */
static void lp_blit_clipped(const lp_cache_t *c, const lp_img_t *im,
                            uint16_t *fb, int stride, int fb_w, int fb_h,
                            int dx, int dy, int x0, int y0, int x1, int y1) {
  int sx = x0 > dx ? x0 - dx : 0, sy = y0 > dy ? y0 - dy : 0;
  int ex = x1 - dx + 1, ey = y1 - dy + 1;
  if (im == NULL || im->px == NULL)
    return;
  if (ex > im->w)
    ex = im->w;
  if (ey > im->h)
    ey = im->h;
  if (ex <= sx || ey <= sy)
    return;
  lp_blit_img(c, im, fb, stride, fb_w, fb_h, sx, sy, ex - sx, ey - sy, dx + sx,
              dy + sy);
}

/* Kind 2 atlas frame cached by (slp, frame, colour base). */
static const lp_img_t *lp_aimg_get(lp_cache_t *c, int32_t slp, int frame,
                                   uint8_t team) {
  unsigned i;
  lp_aimg_t *a;
  if (frame < 0 || frame > 0xFFFF)
    return NULL;
  for (i = 0; i < LP_AIMG_SLOTS; ++i) {
    a = &c->aimg[i];
    if (a->state != 0 && a->slp == slp && a->frame == (uint16_t)frame &&
        a->team == team)
      return a->state == 1 ? &a->im : NULL;
  }
  a = &c->aimg[c->next_aimg++ % LP_AIMG_SLOTS];
  free(a->im.px);
  memset(a, 0, sizeof(*a));
  a->slp = slp;
  a->frame = (uint16_t)frame;
  a->team = team;
  a->state = lp_atlas_load(c, &a->im, slp, (unsigned)frame, team) ? 1 : 2;
  return a->state == 1 ? &a->im : NULL;
}

static void lp_draw_text_centered(uint16_t *fb, int stride, int fb_w, int fb_h,
                                  int font, int cx, int y, const char *text,
                                  int focused) {
  ps2_surface_t surf = {fb, stride, fb_w, fb_h};
  ps2_ui_draw_text(&surf, font, cx - ps2_ui_text_width(font, text) / 2, y, text,
                   focused ? rgb_to_565(255, 255, 0) : rgb_to_565(255, 255, 255),
                   rgb_to_565(0, 0, 0));
}

static void lp_dlg_button_rect(int dialog, int row, int *x, int *y, int *w,
                               int *h);

int dc_live_play_render_error(uint16_t *fb, int stride, int width, int height,
                              const char *error) {
  static const char *const titles[PS2_LANGUAGE_COUNT] = {
      "Error", "Erreur", "Fehler", "Errore", "Error"};
  ps2_surface_t surf = {fb, stride, width, height};
  int x, y, w, h;
  if (fb == NULL || width < DC_LIVE_SCREEN_W || height < DC_LIVE_SCREEN_H ||
      stride < width ||
      error == NULL || *error == '\0' || !ps2_ui_loaded()) {
    fprintf(stderr, "live play: cannot draw fatal error notice\n");
    return -1;
  }
  fill_rect_565(fb, stride, width, height, 0, 0, width, height, 0);
  lp_draw_text_centered(fb, stride, width, height, 2, width / 2, 65,
                        titles[ps2_ui_language()], 0);
  ps2_ui_draw_text_box(&surf, 1, 32, 110, width - 64, 220, error,
                       PS2_ALIGN_CENTER, 0, 1, rgb_to_565(255, 255, 255), 0);
  lp_dlg_button_rect(DC_LIVE_DIALOG_ERROR, 0, &x, &y, &w, &h);
  draw_rect_outline(fb, stride, width, height, x, y, w, h,
                    rgb_to_565(255, 255, 255));
  lp_draw_text_centered(fb, stride, width, height, 2, width / 2,
                        y + (h - ps2_ui_font_height(2)) / 2,
                        ps2_ui_string(4001), 1);
  return 0;
}

/* Dialog button as the PS2 sins describe it: btn6_2 tile (frame 0), the
 * bevel_colors frame and a centred font 2 label (focus_color when selected). */
static void lp_draw_button_image(const lp_cache_t *c, const lp_img_t *tile,
                                 uint16_t *fb, int stride, int fb_w, int fb_h,
                                 int x, int y, int w, int h,
                                 const char *text, int focused) {
  int px, py, k;

  if (tile->px != NULL) {
    for (py = 0; py < h; ++py) {
      if (y + py < 0 || y + py >= fb_h)
        continue;
      for (px = 0; px < w; ++px) {
        if (x + px < 0 || x + px >= fb_w)
          continue;
        fb[(size_t)(y + py) * (size_t)stride + (size_t)(x + px)] =
            c->lut[tile->px[(size_t)(py % tile->h) * (size_t)tile->w +
                            (size_t)(px % tile->w)]];
      }
    }
  }
  for (k = 0; k < 3; ++k) {
    draw_rect_outline(fb, stride, fb_w, fb_h, x + k, y + k, w - 2 * k,
                      h - 2 * k, c->lut[lp_bevel[5 - k]]);
    fill_rect_565(fb, stride, fb_w, fb_h, x + k, y + k, w - 2 * k, 1,
                  c->lut[lp_bevel[k]]);
    fill_rect_565(fb, stride, fb_w, fb_h, x + k, y + k, 1, h - 2 * k,
                  c->lut[lp_bevel[k]]);
  }
  if (focused < 0) {
    ps2_surface_t surf = {fb, stride, fb_w, fb_h};
    ps2_ui_draw_text(&surf, 2, x + (w - ps2_ui_text_width(2, text)) / 2,
                     y + (h - ps2_ui_font_height(2)) / 2, text,
                     rgb_to_565(80, 80, 80), rgb_to_565(0, 0, 0));
  } else
    lp_draw_text_centered(fb, stride, fb_w, fb_h, 2, x + w / 2,
                          y + (h - ps2_ui_font_height(2)) / 2, text, focused);
}

static void lp_draw_button(const lp_cache_t *c, uint16_t *fb, int stride,
                           int fb_w, int fb_h, int x, int y, int w, int h,
                           const char *text, int focused) {
  lp_draw_button_image(c, &c->img[LP_IMG_BUTTON], fb, stride, fb_w, fb_h,
                        x, y, w, h, text, focused);
}

static void world_to_screen(float wx, float wy, float elev, float cam_x,
                            float cam_y, int fb_w, int fb_h, int *out_sx,
                            int *out_sy) {
  /* func_1D0350: sx = 30 * (x + y), sy = 15 * (y - x - z). The sprite
   * facets are authored for this orientation. */
  float dx = wx - cam_x;
  float dy = wy - cam_y;
  /* floorf, not truncation: tiles left/above the camera must keep the same
   * 30/15 px spacing as the rest, or terrain seams open at the centre. */
  int sx = (fb_w / 2) + (int)floorf((dx + dy) * (float)LP_TILE_HALF_W);
  int sy = LP_VIEW_CY + (int)floorf((dy - dx) * (float)LP_TILE_HALF_H -
                                    elev * (float)LP_ELEV_STEP);
  (void)fb_h;
  *out_sx = sx;
  *out_sy = sy;
}

static int object_to_screen(const ps2_object_t *o, const ps2_scn_map_t *map,
                             float cam_x, float cam_y, int fb_w, int fb_h,
                             ps2_object_screen_anchors_t *out) {
  int origin_x, origin_y;
  if (!isfinite(cam_x) || !isfinite(cam_y)) {
    lp_render_error("invalid object projection camera\n");
    return -1;
  }
  world_to_screen(0, 0, 0, cam_x, cam_y, fb_w, fb_h, &origin_x, &origin_y);
  return ps2_object_screen_anchors(o, map, origin_x, origin_y, out);
}

static int object_draw_plan(const ps2_live_world_t *w, const ps2_object_t *o,
                             ps2_object_draw_plan_t *plan) {
  const ps2_object_player_t *active = &w->players[w->active_player];
  if (active->visibility == NULL) {
    lp_render_error("missing original draw visibility\n");
    return -1;
  }
  int vis = ps2_func_1378C0(active->visibility, ps2_func_123350(o->x),
                            ps2_func_123350(o->y));
  if (vis < 0 || ps2_object_draw_plan(o, active, (uint8_t)vis, plan) < 0)
    return -1;
  /* 1D1150's selection-only path bypasses both virtual draw bodies. */
  if (!plan->sprite)
    return plan->selection;
  if (o->state >= 7)
    return 0;
  if (o->pool_type == 0x19) {
    if (o->owner == NULL || o->owner->registry == NULL) {
      lp_render_error("missing ghost draw owner/world\n");
      return -1;
    }
    uint32_t player = (uint32_t)o->owner->registry->current_player & 31u;
    if ((o->ghost_f84 & (UINT32_C(1) << player)) != 0)
      return 0;
  }
  if (o->master->type == GENIE_UNIT_BUILDING) {
    int drawable = ps2_object_building_draw_visible(o, active);
    if (drawable <= 0)
      return drawable;
  }
  return 1;
}

typedef struct lp_selection_box {
  const ps2_live_world_t *w;
  float cam_x, cam_y;
  int left, top, right, bottom;
} lp_selection_box_t;

static int lp_inside_selection(const ps2_object_t *o, const void *context) {
  const lp_selection_box_t *box = context;
  ps2_object_screen_anchors_t screen;
  ps2_object_draw_plan_t plan;
  if (object_to_screen(o, &box->w->map_copy, box->cam_x, box->cam_y, DC_LIVE_SCREEN_W,
                        DC_LIVE_SCREEN_H, &screen) < 0)
    return -1;
  if (screen.sprite_x < box->left || screen.sprite_x > box->right ||
      screen.sprite_y < box->top || screen.sprite_y > box->bottom)
    return 0;
  int drawable = object_draw_plan(box->w, o, &plan);
  return drawable > 0 ? plan.sprite : drawable;
}

int dc_live_play_select_drag(ps2_live_world_t *w, float cam_x, float cam_y,
                             int x0, int y0, int x1, int y1) {
  if (w == NULL) {
    fprintf(stderr, "live play: missing drag selection world\n");
    return -1;
  }
  if (y0 < LP_CLIP_TOP || y0 >= LP_CLIP_BOTTOM ||
      (abs(x1 - x0) <= 10 && abs(y1 - y0) <= 10))
    return 0;
  if (y1 < LP_CLIP_TOP)
    y1 = LP_CLIP_TOP;
  if (y1 >= LP_CLIP_BOTTOM)
    y1 = LP_CLIP_BOTTOM - 1;
  const lp_selection_box_t box = {
      w, cam_x, cam_y, x0 < x1 ? x0 : x1, y0 < y1 ? y0 : y1,
      x0 > x1 ? x0 : x1, y0 > y1 ? y0 : y1};
  return ps2_live_world_select_units(w, lp_inside_selection, &box) < 0 ? -1 : 1;
}

typedef struct lp_view_filter {
  const ps2_live_world_t *w;
  float cam_x, cam_y;
} lp_view_filter_t;

static int object_anchor_in_draw_view(int x, int y, int width) {
  return x >= -48 && x < width + 48 &&
         y >= LP_CLIP_TOP - 48 && y < LP_CLIP_BOTTOM + 48;
}

/* 324910 asks whether the object is in the view's drawn list; mirror the
 * render_objects_layer visibility rules for both sprite and ground anchors. */
static int lp_on_screen(const ps2_object_t *o, const void *context) {
  const lp_view_filter_t *view = context;
  ps2_object_screen_anchors_t screen;
  ps2_object_draw_plan_t plan;
  if (!isfinite(o->x) || !isfinite(o->y) || !isfinite(o->z)) {
    fprintf(stderr, "live play: invalid same-type selection position\n");
    return -1;
  }
  if (fabsf(o->x - view->cam_x) > 18.0f ||
      fabsf(o->y - view->cam_y) > 18.0f)
    return 0;
  if (object_to_screen(o, &view->w->map_copy, view->cam_x, view->cam_y,
                        DC_LIVE_SCREEN_W, DC_LIVE_SCREEN_H, &screen) < 0)
    return -1;
  int drawable = object_draw_plan(view->w, o, &plan);
  if (drawable <= 0)
    return drawable;
  if (!plan.sprite)
    return 0;
  return object_anchor_in_draw_view(screen.sprite_x, screen.sprite_y,
                                    DC_LIVE_SCREEN_W) ||
         object_anchor_in_draw_view(screen.ground_x, screen.ground_y,
                                    DC_LIVE_SCREEN_W);
}

int dc_live_play_select_same_type(ps2_live_world_t *w, float cam_x,
                                  float cam_y, ps2_object_t *clicked,
                                  int append) {
  if (!isfinite(cam_x) || !isfinite(cam_y)) {
    fprintf(stderr, "live play: invalid same-type selection camera\n");
    return -1;
  }
  const lp_view_filter_t view = {w, cam_x, cam_y};
  return ps2_live_world_select_same_type(w, clicked, append, lp_on_screen,
                                         &view);
}

static void screen_to_world(int sx, int sy, float cam_x, float cam_y, int fb_w,
                            int fb_h, float *out_wx, float *out_wy) {
  float fx = (float)(sx - fb_w / 2) / (float)LP_TILE_HALF_W;
  float fy = (float)(sy - LP_VIEW_CY) / (float)LP_TILE_HALF_H;
  (void)fb_h;
  *out_wx = cam_x + 0.5f * (fx - fy);
  *out_wy = cam_y + 0.5f * (fx + fy);
}

static int lp_pick_terrain(const ps2_scn_map_t *map, float cam_x, float cam_y,
                           int sx, int sy, float *wx, float *wy);
static float lp_surface_height(const ps2_scn_map_t *map, float x, float y);

static float lp_build_align(float value, float radius, int extent) {
  /* 1C84B0 clamps before snapping; integral half-sizes use integer anchors
   * (ties down), other half-sizes use half-tile anchors. */
  if (value < radius)
    value = radius;
  if (value + radius >= (float)extent - 0.00001f)
    value = (float)extent - 0.00001f - radius;
  if (radius == floorf(radius))
    return floorf(value) + (value - floorf(value) > 0.5f ? 1.0f : 0.0f);
  return floorf(value) + 0.5f;
}

int dc_live_play_build_preview(const ps2_live_world_t *w, int16_t master_id,
                               float cam_x, float cam_y, int cursor_x,
                               int cursor_y, dc_live_build_preview_t *out) {
  const ps2_object_player_t *player;
  const ps2_object_master_t *master;
  float wx, wy;
  int sx, sy;
  if (w == NULL || out == NULL || !isfinite(cam_x) || !isfinite(cam_y) ||
      w->active_player < 0 || w->active_player >= PS2_SCN_MAX_PLAYERS) {
    fprintf(stderr, "live play: invalid construction preview input\n");
    return -1;
  }
  player = &w->players[w->active_player];
  if (master_id < 0 || (size_t)master_id >= player->master_count ||
      player->master == NULL || (master = player->master[master_id]) == NULL ||
      master->type != GENIE_UNIT_BUILDING ||
      !isfinite(master->size_x) || !isfinite(master->size_y) ||
      master->size_x <= 0.0f || master->size_y <= 0.0f ||
      master->size_x * 2.0f >= (float)w->map_copy.width ||
      master->size_y * 2.0f >= (float)w->map_copy.height) {
    fprintf(stderr, "live play: invalid construction preview master %d\n",
            master_id);
    return -1;
  }
  if (cursor_x < 0 || cursor_x >= DC_LIVE_SCREEN_W ||
      cursor_y < LP_CLIP_TOP || cursor_y >= LP_CLIP_BOTTOM)
    return 0;
  if (lp_pick_terrain(&w->map_copy, cam_x, cam_y, cursor_x, cursor_y,
                      &wx, &wy) < 0)
    return -1;
  out->world_x = lp_build_align(wx, master->size_x, w->map_copy.width);
  out->world_y = lp_build_align(wy, master->size_y, w->map_copy.height);
  {
    float elevation = lp_surface_height(&w->map_copy, out->world_x,
                                        out->world_y);
    world_to_screen(out->world_x, out->world_y, elevation, cam_x, cam_y,
                   DC_LIVE_SCREEN_W, DC_LIVE_SCREEN_H, &sx, &sy);
  }
  /* Building preview 2D5F70 uses size_x/y, NOT the selection f94/f98. */
  for (int i = 0; i < 4; ++i) {
    float dx = i < 2 ? master->size_x : -master->size_x;
    float dy = i == 0 || i == 3 ? -master->size_y : master->size_y;
    ps2_func_1D0350(30, 15, dx, dy, 0.0f,
                     &out->points[i][0], &out->points[i][1], sx, sy);
  }
  return 1;
}

static uint16_t terrain_color_565(uint8_t terrain, uint8_t elev, uint8_t vis,
                                  int checker) {
  uint8_t r = 74, g = 128, b = 52;
  switch (terrain) {
  case 1:
  case 22:
  case 23:
  case 28:
    r = 36;
    g = 88;
    b = 152;
    break; /* Water */
  case 2:
  case 4:
    r = 196;
    g = 180;
    b = 122;
    break; /* Beach / shallows */
  case 3:
  case 6:
  case 11:
  case 27:
    r = 124;
    g = 100;
    b = 68;
    break; /* Dirt */
  case 5:
  case 10:
  case 18:
  case 19:
  case 20:
  case 21:
    r = 58;
    g = 92;
    b = 40;
    break; /* Forest floor */
  case 13:
  case 14:
    r = 178;
    g = 166;
    b = 104;
    break; /* Desert */
  case 7:
  case 8:
  case 29:
  case 30:
  case 31:
    r = 190;
    g = 160;
    b = 60;
    break; /* Farm */
  case 24:
  case 25:
    r = 140;
    g = 144;
    b = 152;
    break; /* Road */
  case 26:
    r = 216;
    g = 224;
    b = 232;
    break; /* Ice */
  default:
    r = 82;
    g = 134;
    b = 56;
    break; /* Grass */
  }
  {
    int shade = (int)elev * 7 + (checker ? 4 : -4);
    int ri = (int)r + shade, gi = (int)g + shade, bi = (int)b + shade;
    if (ri < 8)
      ri = 8;
    else if (ri > 255)
      ri = 255;
    if (gi < 8)
      gi = 8;
    else if (gi > 255)
      gi = 255;
    if (bi < 8)
      bi = 8;
    else if (bi > 255)
      bi = 255;
    if (vis == 0x80) {
      ri >>= 1;
      gi >>= 1;
      bi >>= 1;
    }
    return rgb_to_565((uint8_t)ri, (uint8_t)gi, (uint8_t)bi);
  }
}

static void draw_iso_diamond(uint16_t *fb, int stride, int w, int h, int cx,
                             int cy, uint16_t col) {
  int dy;
  for (dy = -LP_TILE_HALF_H; dy <= LP_TILE_HALF_H; ++dy) {
    int py = cy + dy;
    int span, x0, x1, px;
    uint16_t *row;
    if (py < LP_CLIP_TOP || py >= LP_CLIP_BOTTOM)
      continue;
    span = ((LP_TILE_HALF_H - abs(dy)) * LP_TILE_HALF_W) / LP_TILE_HALF_H;
    x0 = cx - span;
    x1 = cx + span;
    if (x0 < 0)
      x0 = 0;
    if (x1 >= w)
      x1 = w - 1;
    row = fb + py * stride;
    for (px = x0; px <= x1; ++px)
      row[px] = col;
  }
  (void)h;
}

/* Blits a terrain diamond at native size, centred on the tile. */
static void draw_iso_texture(uint16_t *fb, int stride, int w, int cx, int cy,
                             const drs_bitmap_t *bm, int dim) {
  int sy, x0 = cx - (int)bm->w / 2, y0 = cy - (int)bm->h / 2;
  for (sy = 0; sy < (int)bm->h; ++sy) {
    int py = y0 + sy, sx;
    uint16_t *row;
    if (py < LP_CLIP_TOP || py >= LP_CLIP_BOTTOM)
      continue;
    row = fb + py * stride;
    for (sx = 0; sx < (int)bm->w; ++sx) {
      int px = x0 + sx;
      uint16_t spx;
      if (px < 0 || px >= w)
        continue;
      spx = bm->pixels[(unsigned)sy * bm->tex_w + (unsigned)sx];
      if ((spx & 0x8000u) == 0u)
        continue;
      spx = argb1555_to_565(spx);
      row[px] = dim ? (uint16_t)((spx & 0xF7DEu) >> 1) : spx;
    }
  }
}

/* Height of tile corner (cx, cy) from the 1CAFB0/266D20 slope shapes. */
static float lp_corner_height(const ps2_scn_map_t *map, int tx, int ty,
                              int cx, int cy) {
  const ps2_scn_tile_t *t = &map->tiles[ty * map->width + tx];
  return (float)t->elevation +
         ps2_scn_tile_slope(t->f04, (float)cx, (float)cy).height;
}

/* A map vertex is shared by up to four tiles. Generated maps can classify
 * neighbours inconsistently, so take the highest corner: every tile then
 * meets its neighbours and no black gap opens between elevations. */
static float lp_vertex_height(const ps2_scn_map_t *map, int vx, int vy) {
  float h = -1.0f;
  for (int dy = 0; dy <= 1; ++dy)
    for (int dx = 0; dx <= 1; ++dx) {
      int tx = vx - 1 + dx, ty = vy - 1 + dy;
      if (tx < 0 || ty < 0 || tx >= map->width || ty >= map->height)
        continue;
      float c = lp_corner_height(map, tx, ty, 1 - dx, 1 - dy);
      if (c > h)
        h = c;
    }
  return h;
}

static float lp_surface_height(const ps2_scn_map_t *map, float x, float y) {
  int tx = (int)floorf(x), ty = (int)floorf(y);
  float fx = x - (float)tx, fy = y - (float)ty;
  const ps2_scn_tile_t *t = &map->tiles[ty * map->width + tx];
  float h0 = lp_vertex_height(map, tx, ty);
  float h1 = lp_vertex_height(map, tx + 1, ty);
  float h2 = lp_vertex_height(map, tx, ty + 1);
  float h3 = lp_vertex_height(map, tx + 1, ty + 1);
  switch (t->f04) {
  case 1: case 2: case 11: case 12: case 13: case 14:
    if (fx + fy <= 1.0f)
      return h0 + (h1 - h0) * fx + (h2 - h0) * fy;
    return h3 + (h2 - h3) * (1.0f - fx) + (h1 - h3) * (1.0f - fy);
  default:
    if (fy <= fx)
      return h0 + (h1 - h0) * (fx - fy) + (h3 - h0) * fy;
    return h0 + (h3 - h0) * fx + (h2 - h0) * (fy - fx);
  }
}

static int lp_pick_tile(const ps2_scn_map_t *map, int tx, int ty,
                        float cam_x, float cam_y, int sx, int sy,
                        float *out_x, float *out_y);

int dc_live_play_pick_terrain(const ps2_scn_map_t *map, float cam_x,
                              float cam_y, int sx, int sy,
                              float *out_x, float *out_y) {
  float sum;
  int found = 0, best_depth = INT_MIN, best_tx = -1;
  if (map == NULL || map->tiles == NULL || map->width <= 0 ||
      map->height <= 0 || !isfinite(cam_x) || !isfinite(cam_y) ||
      out_x == NULL || out_y == NULL) {
    fprintf(stderr, "live play: invalid terrain picking input\n");
    return -1;
  }
  if (cam_x < -18.0f || cam_y < -18.0f ||
      cam_x > (float)map->width + 18.0f ||
      cam_y > (float)map->height + 18.0f)
    return 0;
  sum = cam_x + cam_y +
        ((float)sx - (float)DC_LIVE_SCREEN_W * 0.5f) / (float)LP_TILE_HALF_W;
  if (sum < -1.0f || sum > (float)map->width + (float)map->height + 1.0f)
    return 0;
  for (int tx = 0; tx < map->width; ++tx) {
    int base = (int)floorf(sum) - tx;
    if (tx < (int)cam_x - 18 || tx > (int)cam_x + 18)
      continue;
    /* Only these diagonals can cover the cursor's x after pixel snapping. */
    for (int ty = base - 2; ty <= base + 1; ++ty) {
      float x, y;
      if (ty < 0 || ty >= map->height ||
          ty < (int)cam_y - 18 || ty > (int)cam_y + 18)
        continue;
      if (lp_pick_tile(map, tx, ty, cam_x, cam_y, sx, sy, &x, &y) &&
          (ty - tx > best_depth ||
           (ty - tx == best_depth && tx >= best_tx))) {
        best_depth = ty - tx;
        best_tx = tx;
        *out_x = x;
        *out_y = y;
        found = 1;
      }
    }
  }
  return found;
}

static int lp_pick_terrain(const ps2_scn_map_t *map, float cam_x, float cam_y,
                           int sx, int sy, float *wx, float *wy) {
  int rc = dc_live_play_pick_terrain(map, cam_x, cam_y, sx, sy, wx, wy);
  if (rc == 0)
    screen_to_world(sx, sy, cam_x, cam_y, DC_LIVE_SCREEN_W,
                    DC_LIVE_SCREEN_H, wx, wy);
  return rc;
}

typedef struct {
  float x, y, fx, fy;
} lp_mesh_vertex_t;

static const uint8_t *lp_tile_triangles(uint8_t slope) {
  static const uint8_t cross[] = {0, 1, 2, 1, 3, 2};
  static const uint8_t diagonal[] = {0, 1, 3, 0, 3, 2};
  switch (slope) {
  case 1: case 2: case 11: case 12: case 13: case 14:
    return cross;
  default:
    return diagonal;
  }
}

static void lp_tile_vertices(const ps2_scn_tile_t *t, const float h[4],
                              int sx, int sy, lp_mesh_vertex_t v[4]) {
  for (int i = 0; i < 4; ++i) {
    int cx = i & 1, cy = i >> 1;
    v[i].x = (float)(sx + (cx + cy - 1) * LP_TILE_HALF_W);
    v[i].y = (float)(sy + (cy - cx) * LP_TILE_HALF_H) -
             (h[i] - (float)t->elevation) * (float)LP_ELEV_STEP;
    v[i].fx = (float)cx;
    v[i].fy = (float)cy;
  }
}

static int lp_pick_tile(const ps2_scn_map_t *map, int tx, int ty,
                        float cam_x, float cam_y, int sx, int sy,
                        float *out_x, float *out_y) {
  const ps2_scn_tile_t *t = &map->tiles[ty * map->width + tx];
  const uint8_t *triangles = lp_tile_triangles(t->f04);
  lp_mesh_vertex_t v[4];
  float h[4];
  int tile_x, tile_y, found = 0;
  world_to_screen((float)tx + 0.5f, (float)ty + 0.5f, (float)t->elevation,
                   cam_x, cam_y, DC_LIVE_SCREEN_W, DC_LIVE_SCREEN_H,
                   &tile_x, &tile_y);
  if (tile_x < -LP_TILE_HALF_W || tile_x >= DC_LIVE_SCREEN_W + LP_TILE_HALF_W ||
      tile_y < LP_CLIP_TOP - LP_TILE_HALF_H - 2 * LP_ELEV_STEP ||
      tile_y >= LP_CLIP_BOTTOM + LP_TILE_HALF_H + 2 * LP_ELEV_STEP)
    return 0;
  for (int i = 0; i < 4; ++i)
    h[i] = lp_vertex_height(map, tx + (i & 1), ty + (i >> 1));
  lp_tile_vertices(t, h, tile_x, tile_y, v);
  for (int i = 0; i < 6; i += 3) {
    const lp_mesh_vertex_t *a = &v[triangles[i]];
    const lp_mesh_vertex_t *b = &v[triangles[i + 1]];
    const lp_mesh_vertex_t *c = &v[triangles[i + 2]];
    float area = (b->x - a->x) * (c->y - a->y) -
                 (b->y - a->y) * (c->x - a->x);
    float w0, w1, w2, x, y;
    if (area == 0.0f)
      continue;
    w0 = ((b->x - (float)sx) * (c->y - (float)sy) -
          (b->y - (float)sy) * (c->x - (float)sx)) / area;
    w1 = ((c->x - (float)sx) * (a->y - (float)sy) -
          (c->y - (float)sy) * (a->x - (float)sx)) / area;
    w2 = 1.0f - w0 - w1;
    if (w0 < -0.00001f || w1 < -0.00001f || w2 < -0.00001f)
      continue;
    x = (float)tx + fminf(1.0f, fmaxf(0.0f,
         w0 * a->fx + w1 * b->fx + w2 * c->fx));
    y = (float)ty + fminf(1.0f, fmaxf(0.0f,
         w0 * a->fy + w1 * b->fy + w2 * c->fy));
    if (x >= (float)map->width || y >= (float)map->height)
      continue;
    *out_x = x;
    *out_y = y;
    found = 1;
  }
  return found;
}

static uint16_t lp_sample_tile(const drs_bitmap_t *bm, float fx, float fy) {
  /* Inverse of the flat blit: sx - w/2 = 30(fx+fy-1), sy - h/2 = 15(fy-fx). */
  float cu = (float)bm->w * 0.5f, cv = (float)bm->h * 0.5f;
  float u = cu + 30.0f * (fx + fy - 1.0f), v = cv + 15.0f * (fy - fx);
  for (int step = 0; step < 8; ++step) {
    int iu = (int)u, iv = (int)v;
    if (iu < 0) iu = 0;
    if (iv < 0) iv = 0;
    if (iu >= (int)bm->w) iu = (int)bm->w - 1;
    if (iv >= (int)bm->h) iv = (int)bm->h - 1;
    uint16_t spx = bm->pixels[(unsigned)iv * bm->tex_w + (unsigned)iu];
    if ((spx & 0x8000u) != 0u)
      return spx;
    /* Diamond edge: step toward the opaque centre of the texture. */
    u += (cu - u) * 0.25f;
    v += (cv - v) * 0.25f;
  }
  return 0;
}

static void lp_mesh_triangle(uint16_t *fb, int stride, int fb_w,
                             const drs_bitmap_t *bm, uint16_t flat, int dim,
                             const lp_mesh_vertex_t *a,
                             const lp_mesh_vertex_t *b,
                             const lp_mesh_vertex_t *c) {
  float area = (b->x - a->x) * (c->y - a->y) - (b->y - a->y) * (c->x - a->x);
  float la, lb, lc;
  int x0, x1, y0, y1;
  if (area == 0.0f)
    return;
  /* Barycentric slack of 0.75 px per edge: the flat blit's 2:1 stair edge
   * and the triangle edge would otherwise both skip the same pixels. */
  la = 0.75f * hypotf(c->x - b->x, c->y - b->y) / fabsf(area);
  lb = 0.75f * hypotf(a->x - c->x, a->y - c->y) / fabsf(area);
  lc = 0.75f * hypotf(b->x - a->x, b->y - a->y) / fabsf(area);
  x0 = (int)floorf(fminf(a->x, fminf(b->x, c->x))) - 1;
  x1 = (int)ceilf(fmaxf(a->x, fmaxf(b->x, c->x))) + 1;
  y0 = (int)floorf(fminf(a->y, fminf(b->y, c->y))) - 1;
  y1 = (int)ceilf(fmaxf(a->y, fmaxf(b->y, c->y))) + 1;
  if (x0 < 0) x0 = 0;
  if (x1 > fb_w - 1) x1 = fb_w - 1;
  if (y0 < LP_CLIP_TOP) y0 = LP_CLIP_TOP;
  if (y1 > LP_CLIP_BOTTOM - 1) y1 = LP_CLIP_BOTTOM - 1;
  for (int y = y0; y <= y1; ++y) {
    float py = (float)y + 0.5f;
    uint16_t *row = fb + y * stride;
    for (int x = x0; x <= x1; ++x) {
      float px = (float)x + 0.5f;
      float w0 = ((b->x - px) * (c->y - py) - (b->y - py) * (c->x - px)) / area;
      float w1 = ((c->x - px) * (a->y - py) - (c->y - py) * (a->x - px)) / area;
      float w2 = 1.0f - w0 - w1;
      uint16_t spx;
      if (w0 < -la || w1 < -lb || w2 < -lc)
        continue;
      if (bm != NULL) {
        spx = lp_sample_tile(bm, w0 * a->fx + w1 * b->fx + w2 * c->fx,
                             w0 * a->fy + w1 * b->fy + w2 * c->fy);
        if ((spx & 0x8000u) == 0u)
          continue;
        spx = argb1555_to_565(spx);
      } else {
        spx = flat;
      }
      row[x] = dim ? (uint16_t)((spx & 0xF7DEu) >> 1) : spx;
    }
  }
}

/* Draws a tile whose corners are not all at its own elevation as two
 * triangles split on the slope crease used by ps2_scn_tile_slope. */
static void lp_draw_tile_mesh(uint16_t *fb, int stride, int fb_w,
                              const ps2_scn_tile_t *t, const float h[4],
                              int sx, int sy, const drs_bitmap_t *bm,
                              uint16_t flat, int dim) {
  lp_mesh_vertex_t v[4];
  const uint8_t *triangles = lp_tile_triangles(t->f04);
  /* Corners hang off the same pixel-snapped centre as the flat blit. */
  lp_tile_vertices(t, h, sx, sy, v);
  for (int i = 0; i < 6; i += 3)
    lp_mesh_triangle(fb, stride, fb_w, bm, flat, dim,
                      &v[triangles[i]], &v[triangles[i + 1]],
                      &v[triangles[i + 2]]);
}

static void render_terrain_layer(const ps2_live_world_t *w, lp_cache_t *cache,
                                 float cam_x,
                                 float cam_y, uint16_t *fb, int stride,
                                 int fb_w, int fb_h) {
  const ps2_scn_map_t *map = &w->map_copy;
  const ps2_visibility_t *vis = w->visibility[w->active_player];
  int cx_i = (int)cam_x, cy_i = (int)cam_y;
  int min_x = cx_i - 18, max_x = cx_i + 18;
  int min_y = cy_i - 18, max_y = cy_i + 18;
  int sum;

  fill_rect_565(fb, stride, fb_w, fb_h, 0, 0, fb_w, fb_h, 0);

  if (min_x < 0)
    min_x = 0;
  if (min_y < 0)
    min_y = 0;
  if (max_x >= map->width)
    max_x = map->width - 1;
  if (max_y >= map->height)
    max_y = map->height - 1;

  /* Back to front along screen y, i.e. increasing (y - x). */
  for (sum = min_y - max_x; sum <= max_y - min_x; ++sum) {
    int tx;
    for (tx = min_x; tx <= max_x; ++tx) {
      int ty = sum + tx;
      int sx, sy;
      int32_t v;
      const ps2_scn_tile_t *t;
      uint16_t col;
      if (ty < min_y || ty > max_y)
        continue;
      v = vis != NULL ? ps2_func_1378C0(vis, tx, ty) : 0x0F;
      if (v <= 0)
        continue;
      t = &map->tiles[ty * map->width + tx];
      world_to_screen((float)tx + 0.5f, (float)ty + 0.5f, (float)t->elevation,
                      cam_x, cam_y, fb_w, fb_h, &sx, &sy);
      if (sx < -LP_TILE_HALF_W || sx >= fb_w + LP_TILE_HALF_W ||
          sy < LP_CLIP_TOP - LP_TILE_HALF_H - 2 * LP_ELEV_STEP ||
          sy >= LP_CLIP_BOTTOM + LP_TILE_HALF_H + 2 * LP_ELEV_STEP)
        continue;
      {
        const drs_bitmap_t *tex = NULL;
        float h[4];
        int sloped = 0;
        int rt = lp_terrain_resolve(w, t->terrain);
        if (cache != NULL && rt >= 0)
          tex = lp_get_terrain(cache, rt, w->terrain_slp[rt]);
        for (int i = 0; i < 4; ++i) {
          h[i] = lp_vertex_height(map, tx + (i & 1), ty + (i >> 1));
          sloped |= h[i] != (float)t->elevation;
        }
        if (tex != NULL) {
          unsigned n = cache->ter_frames[rt];
          unsigned side = n >= 25u ? 5u : n >= 16u ? 4u : n >= 9u ? 3u
                          : n >= 4u ? 2u : 1u;
          unsigned fr = ((unsigned)tx % side) + ((unsigned)ty % side) * side;
          if (sloped)
            lp_draw_tile_mesh(fb, stride, fb_w, t, h, sx, sy, &tex[fr % n], 0,
                              v == 0x80);
          else
            draw_iso_texture(fb, stride, fb_w, sx, sy, &tex[fr % n],
                             v == 0x80);
          continue;
        }
        col = terrain_color_565(t->terrain, t->elevation, (uint8_t)v,
                                (tx + ty) & 1);
        if (sloped) {
          lp_draw_tile_mesh(fb, stride, fb_w, t, h, sx, sy, NULL, col, 0);
          continue;
        }
      }
      draw_iso_diamond(fb, stride, fb_w, fb_h, sx, sy, col);
    }
  }
}

static void blit_lp_bitmap(uint16_t *fb, int stride, int fb_w, int ox, int oy,
                           const drs_bitmap_t *bm, int is_1555, int dim,
                           int flip) {
  int x0 = flip ? ox - ((int)bm->w - 1 - bm->hx) : ox - bm->hx;
  int y0 = oy - bm->hy;
  int sy, sx;
  for (sy = 0; sy < (int)bm->h; ++sy) {
    int dy = y0 + sy;
    uint16_t *dst_row;
    if (dy < LP_CLIP_TOP || dy >= LP_CLIP_BOTTOM)
      continue;
    dst_row = fb + dy * stride;
    for (sx = 0; sx < (int)bm->w; ++sx) {
      int dx = x0 + (flip ? (int)bm->w - 1 - sx : sx);
      uint16_t spx, c565;
      if (dx < 0 || dx >= fb_w)
        continue;
      spx = bm->pixels[(unsigned)sy * bm->tex_w + (unsigned)sx];
      if (is_1555) {
        if ((spx & 0x8000u) == 0u)
          continue;
        c565 = argb1555_to_565(spx);
      } else {
        unsigned a4 = (unsigned)(spx >> 12) & 0xFu;
        if (a4 == 0u)
          continue;
        if (a4 < 12u) {
          dst_row[dx] = (uint16_t)((dst_row[dx] & 0xF7DEu) >> 1);
          continue;
        }
        c565 = argb4444_to_565(spx);
      }
      if (dim)
        c565 = (uint16_t)((c565 & 0xF7DEu) >> 1);
      dst_row[dx] = c565;
    }
  }
}

static int is_object_selected(const ps2_live_world_t *w, int16_t id) {
  int i;
  for (i = 0; i < w->selected_count; ++i) {
    if (w->selected_ids[i] == id)
      return 1;
  }
  return 0;
}

static int graphic_frame(lp_cache_t *cache, const ps2_graphic_t *g,
                          int32_t heading, int32_t frame, uint8_t team,
                          const lp_frame_t **out, int *flip) {
  const lp_blob_t *b;
  const lp_frame_t *f;
  unsigned idx;
  ps2_graphic_frame_t mapped;
  int load_error;

  *out = NULL;
  if (g->slp_id < 0)
    return 0;
  /* As in 2622D0, an absent bitmap is a no-op; failed reads/decodes are not. */
  if ((b = lp_get_blob(cache, g->slp_id, &load_error)) == NULL)
    return load_error;
  /* 2622D0 resets an out-of-range frame, rather than taking its remainder. */
  if (frame >= g->frames)
    frame = 0;
  if (ps2_func_2621E0(g, heading, frame, &mapped) < 0) {
    lp_render_error("graphic mapping failed: SLP %ld heading %ld frame %ld\n",
                     (long)g->slp_id, (long)heading, (long)frame);
    return -1;
  }
  if (mapped.index < 0 || (uint32_t)mapped.index >= b->frames) {
    lp_render_error("graphic %ld frame %ld outside SLP (%u frames)\n",
            (long)g->slp_id, (long)mapped.index, (unsigned)b->frames);
    return -1;
  }
  idx = (unsigned)mapped.index;
  *flip = mapped.mirror != 0;
  f = lp_get_frame(cache, b, idx, team);
  if (f == NULL) {
    lp_render_error("could not decode graphic SLP %ld frame %u\n",
            (long)g->slp_id, idx);
    return -1;
  }
  *out = f;
  return 1;
}

static int draw_graphic_frame(lp_cache_t *cache, const ps2_graphic_t *g,
                               int32_t heading, int32_t frame,
                               uint8_t team, uint16_t *fb, int stride,
                               int fb_w, int sx, int sy, uint8_t vis,
                               int paint) {
  const lp_frame_t *f;
  int flip = 0;
  int found = graphic_frame(cache, g, heading, frame, team, &f, &flip);
  if (found <= 0)
    return found;
  if (paint)
    blit_lp_bitmap(fb, stride, fb_w, sx, sy, &f->bm, f->is1555, vis == 0x80,
                   flip);
  return (int)f->opaque;
}

static int append_graphic_item(lp_cache_t *cache, lp_graphic_item_t item) {
  if (cache->graphic_items_count == cache->graphic_items_capacity) {
    size_t capacity = cache->graphic_items_capacity * 2u + 64u;
    lp_graphic_item_t *items;
    if (capacity < cache->graphic_items_capacity ||
        capacity > SIZE_MAX / sizeof(*items)) {
      lp_render_error("graphic draw list size overflow\n");
      return -1;
    }
    items = realloc(cache->graphic_items, capacity * sizeof(*items));
    if (items == NULL) {
      lp_render_error("could not allocate graphic draw list\n");
      return -1;
    }
    cache->graphic_items = items;
    cache->graphic_items_capacity = capacity;
  }
  item.sequence = cache->graphic_items_count;
  cache->graphic_items[cache->graphic_items_count++] = item;
  return 0;
}

static int submit_graphic_frame(void *context, const ps2_graphic_t *graphic,
                                int32_t direction, int32_t frame, int32_t x,
                                int32_t y, uintptr_t render_argument,
                                uint32_t draw_argument, uint8_t minimum_layer) {
  lp_graphic_context_t *view = context;
  unsigned layer = graphic->layer > minimum_layer ? graphic->layer : minimum_layer;
  (void)render_argument;
  (void)draw_argument;
  if (layer > view->maximum_layer)
    return 0;
  return append_graphic_item(view->cache, (lp_graphic_item_t){
      .graphic = graphic, .direction = direction, .frame = frame,
      .sx = x, .sy = y, .depth = view->depth, .layer = (uint8_t)layer,
      .team = view->team, .vis = view->vis, .object_index = view->object_index
  });
}

static int compare_graphic_items(const void *a, const void *b) {
  const lp_graphic_item_t *da = a;
  const lp_graphic_item_t *db = b;
  if (da->layer != db->layer)
    return da->layer < db->layer ? -1 : 1;
  if (da->depth < db->depth)
    return -1;
  if (da->depth > db->depth)
    return 1;
  return da->sequence < db->sequence ? -1 : da->sequence != db->sequence;
}

static int sprite_owner_view(void *context, const ps2_object_t *owner,
                              int16_t *world_player, int32_t *owner_player) {
  (void)context;
  if (owner == NULL || owner->owner == NULL || owner->owner->registry == NULL) {
    lp_render_error("missing sprite owner player/world\n");
    return -1;
  }
  *world_player = owner->owner->registry->current_player;
  *owner_player = owner->owner->number;
  return 0;
}

static int draw_object_sprite(const ps2_live_world_t *w, const ps2_object_t *o,
                              lp_graphic_context_t *context,
                              const lp_draw_item_t *item,
                              uint8_t vis, int picking) {
  if (item->plan.color == NULL) {
    lp_render_error("missing original object draw color\n");
    return -1;
  }
  context->team = team_base_for_player(item->plan.color->id);
  context->vis = vis;
  context->depth = item->ground_y;
  ps2_graphic_draw_view_t view = {
      .draw_frame = submit_graphic_frame, .context = context
  };
  if (o->sprites != NULL) {
    ps2_sprite_draw_view_t sprites = {
        .graphics = &view, .sounds = w->sprite_creation_view.sounds,
        .queue_mask = item->plan.clear_queue_mask || vis == 0x0F ? 0 : 1,
        .preserve_pending_sound = picking,
        .owner_view = sprite_owner_view
    };
    return ps2_func_1829F0(o->sprites, w->sprite_creation_view.nodes,
                           o->heading, item->sx, item->sy,
                           item->ground_x, item->ground_y, 0, 0, &sprites);
  }
  if (o->graphic == NULL)
    return 0;
  return ps2_func_262570(o->graphic, o->heading, 0, item->sx, item->sy,
                         item->ground_x, item->ground_y,
                         0, 0, 0, &view);
}

static void lp_draw_line_565(uint16_t *fb, int stride, int w, int h, int x0,
                             int y0, int x1, int y1, uint16_t col);

static int draw_selection_geometry(const ps2_live_world_t *w,
                                   const lp_draw_item_t *item,
                                   const lp_cache_t *cache, int health,
                                   uint16_t *fb, int stride, int fb_w, int fb_h) {
  const ps2_object_t *o = item->obj;
  ps2_object_selection_geometry_t geometry;
  uint8_t flags = o->f36;
  int bottom = fb_h < LP_CLIP_BOTTOM ? fb_h : LP_CLIP_BOTTOM;
  if (is_object_selected(w, o->id))
    flags |= 1;
  if (flags == 0 || !cache->pal_ready ||
      bottom <= LP_CLIP_TOP)
    return 0;
  if (ps2_object_selection_geometry(o, &w->map_copy, flags, item->sx, item->sy,
                                    &geometry) < 0)
    return -1;
  fb += LP_CLIP_TOP * stride;
  if (!health) {
    for (unsigned i = 0; i < geometry.count; ++i) {
      unsigned next = (i + 1u) % geometry.count;
      lp_draw_line_565(fb, stride, fb_w, bottom - LP_CLIP_TOP,
                       geometry.points[i][0], geometry.points[i][1] - LP_CLIP_TOP,
                       geometry.points[next][0],
                       geometry.points[next][1] - LP_CLIP_TOP,
                       cache->lut[geometry.color]);
    }
  } else if (geometry.has_health) {
    const int16_t *h = geometry.health;
    if (h[5])
      fill_rect_565(fb, stride, fb_w, bottom - LP_CLIP_TOP, h[0],
                     h[1] - LP_CLIP_TOP, h[4] + 1 - h[0], h[3] + 1 - h[1],
                     cache->lut[0xF1]);
    if (h[7])
      fill_rect_565(fb, stride, fb_w, bottom - LP_CLIP_TOP, h[6],
                     h[1] - LP_CLIP_TOP, h[2] + 1 - h[6], h[3] + 1 - h[1],
                     cache->lut[0x24]);
  }
  return 0;
}

static int begin_effect_draw(void *context, int32_t mode) {
  (void)context;
  if (mode != 0x10) {
    lp_render_error("unsupported effect draw mode %ld\n", (long)mode);
    return -1;
  }
  return 0;
}

static int submit_effect_graphic(void *context, const ps2_graphic_t *graphic,
                                 int32_t direction, int32_t frame, int32_t x,
                                 int32_t y, uint32_t draw_argument) {
  ps2_graphic_draw_view_t view = {
      .draw_frame = submit_graphic_frame, .context = context
  };
  return ps2_func_262570(graphic, direction, frame, x, y, x, y, 0,
                         draw_argument, 0, &view);
}

static int submit_terrain_effects(const ps2_live_world_t *w, lp_cache_t *cache,
                                  float cam_x, float cam_y, int fb_w, int fb_h) {
  const ps2_scn_map_t *map = &w->map_copy;
  const ps2_effect_world_view_t *world = w->effect_manager.world;
  const ps2_visibility_t *visibility = w->visibility[w->active_player];
  lp_graphic_context_t context = {
      .cache = cache, .team = team_base_for_player(0),
      .vis = 0x0F, .maximum_layer = 40
  };
  ps2_effect_draw_view_t view = {
      .begin = begin_effect_draw, .screen_y_state = &context.depth,
      .draw_graphic = submit_effect_graphic, .context = &context,
      .clock = w->effect_emission_view.clock,
      .clock_context = w->effect_emission_view.clock_context
  };
  int min_x = (int)cam_x - 18, max_x = (int)cam_x + 18;
  int min_y = (int)cam_y - 18, max_y = (int)cam_y + 18;
  int origin_x, origin_y;
  if (w->effect_manager.chunks == NULL)
    return 0;
  if (world == NULL || world->map != map || world->tile_heads == NULL ||
      world->tile_count < (size_t)map->width * (size_t)map->height ||
      world->scale_x != LP_TILE_HALF_W || world->scale_y != LP_TILE_HALF_H) {
    lp_render_error("invalid effect map/projection binding\n");
    return -1;
  }
  if (min_x < 0) min_x = 0;
  if (min_y < 0) min_y = 0;
  if (max_x >= map->width) max_x = map->width - 1;
  if (max_y >= map->height) max_y = map->height - 1;
  world_to_screen(0, 0, 0, cam_x, cam_y, fb_w, fb_h, &origin_x, &origin_y);
  /* 31F934 restores tile elevation before adding 261340's local offsets.
   * Fog's queue mask is explicitly cleared for effects at 31F908. */
  for (int depth = min_y - max_x; depth <= max_y - min_x; ++depth)
    for (int x = min_x; x <= max_x; ++x) {
      int y = depth + x, vis;
      size_t index;
      const ps2_scn_tile_t *tile;
      if (y < min_y || y > max_y)
        continue;
      index = (size_t)y * (size_t)map->width + (size_t)x;
      if (world->tile_heads[index] == NULL)
        continue;
      tile = &map->tiles[index];
      vis = visibility != NULL ? ps2_func_1378C0(visibility, x, y) : 0x0F;
      if (vis < 0 ||
          ps2_func_261040(&w->effect_manager, world->tile_heads[index],
                           origin_x + tile->screen_x,
                           origin_y + tile->screen_y + tile->elevation * LP_ELEV_STEP,
                           0, (uint32_t)vis, &view) < 0) {
        lp_render_error("terrain effect submission failed at tile %d,%d\n", x, y);
        return -1;
      }
    }
  return 0;
}

static int collect_object_graphics(const ps2_live_world_t *w, lp_cache_t *cache,
                                   float cam_x, float cam_y, int fb_w, int fb_h,
                                   int picking) {
  lp_draw_item_t *items;
  int count = 0;
  int32_t i;
  lp_graphic_context_t context = {.cache = cache, .maximum_layer = 40};

  if (w->registry.count < 0 || w->registry.capacity < w->registry.count) {
    lp_render_error("invalid object registry bounds\n");
    return -1;
  }
  if ((size_t)w->registry.count > cache->draw_items_capacity) {
    lp_draw_item_t *new_items =
        realloc(cache->draw_items,
                (size_t)w->registry.count * sizeof(*new_items));
    if (new_items == NULL) {
      lp_render_error("unable to allocate object draw list (%ld objects)\n",
                       (long)w->registry.count);
      return -1;
    }
    cache->draw_items = new_items;
    cache->draw_items_capacity = (size_t)w->registry.count;
  }
  items = cache->draw_items;
  cache->graphic_items_count = 0;
  if (!picking && submit_terrain_effects(w, cache, cam_x, cam_y, fb_w, fb_h) < 0)
    return -1;

  for (i = 0; i < w->registry.capacity; ++i) {
    const ps2_object_t *o = w->registry.objects[i];
    ps2_object_screen_anchors_t screen;
    ps2_object_draw_plan_t plan;
    int sx, sy;
    if (o == NULL || o->master == NULL)
      continue;
    if (fabsf(o->x - cam_x) > 18.0f || fabsf(o->y - cam_y) > 18.0f)
      continue;
    if (object_to_screen(o, &w->map_copy, cam_x, cam_y, fb_w, fb_h, &screen) < 0) {
      lp_render_error("object projection failed: object %ld master %d\n",
                       (long)o->id, o->master->id);
      return -1;
    }
    int drawable = object_draw_plan(w, o, &plan);
    if (drawable < 0)
      return -1;
    if (!drawable)
      continue;
    sx = screen.sprite_x;
    sy = screen.sprite_y;
    if (o->master->type != GENIE_UNIT_BUILDING &&
        !object_anchor_in_draw_view(sx, sy, fb_w) &&
        !object_anchor_in_draw_view(screen.ground_x, screen.ground_y, fb_w))
      continue;
    items[count].obj = o;
    items[count].sx = sx;
    items[count].sy = sy;
    items[count].ground_x = screen.ground_x;
    items[count].ground_y = screen.ground_y;
    items[count].plan = plan;
    ++count;
  }

  for (i = 0; i < count; ++i) {
    if (!picking && items[i].plan.sprite && items[i].plan.visibility == 15 &&
        items[i].obj->master->type == GENIE_UNIT_BUILDING &&
        items[i].obj->f15A != 0xFF) {
      ps2_object_t *building = w->registry.objects[items[i].obj->id];
      if (ps2_func_270E30(building, &w->building_terrain_view) < 0)
        return -1;
    }
    /* 326F60 precedes each object's sprite submission, at layers 11/30. */
    for (unsigned health = 0; !picking && items[i].plan.selection && health < 2; ++health)
      if (append_graphic_item(cache, (lp_graphic_item_t){
          .depth = items[i].ground_y, .layer = health ? 30 : 11,
          .geometry = (uint8_t)(health + 1u), .object_index = (size_t)i
      }) < 0)
        return -1;
    context.object_index = (size_t)i;
    if (items[i].plan.sprite &&
        draw_object_sprite(w, items[i].obj, &context, &items[i],
                             items[i].plan.visibility, picking) < 0) {
      lp_render_error("sprite submission failed: object %ld master %d\n",
                       (long)items[i].obj->id, items[i].obj->master->id);
      return -1;
    }
  }

  /* 326B80 appends to Y buckets; 31FC94 regroups them by layer, stably. */
  if (cache->graphic_items_count > 1)
    qsort(cache->graphic_items, cache->graphic_items_count,
          sizeof(*cache->graphic_items), compare_graphic_items);
  return 0;
}

static int render_objects_layer(const ps2_live_world_t *w, lp_cache_t *cache,
                                float cam_x, float cam_y, uint16_t *fb,
                                int stride, int fb_w, int fb_h) {
  if (collect_object_graphics(w, cache, cam_x, cam_y, fb_w, fb_h, 0) < 0)
    return -1;
  for (size_t n = 0; n < cache->graphic_items_count; ++n) {
    const lp_graphic_item_t *item = &cache->graphic_items[n];
    if (item->geometry != 0) {
      if (draw_selection_geometry(w, &cache->draw_items[item->object_index], cache,
                                   item->geometry == 2, fb, stride, fb_w, fb_h) < 0)
        return -1;
    } else if (draw_graphic_frame(cache, item->graphic, item->direction,
                                  item->frame, item->team, fb, stride, fb_w,
                                  item->sx, item->sy, item->vis, 1) < 0) {
      return -1;
    }
  }

  return 0;
}

static int lp_pick_object(const ps2_live_world_t *w, lp_cache_t *cache,
                           float cam_x, float cam_y, int x, int y,
                           ps2_object_t **out) {
  *out = NULL;
  if (x < 0 || x >= DC_LIVE_SCREEN_W || y < LP_CLIP_TOP || y >= LP_CLIP_BOTTOM)
    return 0;
  if (collect_object_graphics(w, cache, cam_x, cam_y,
                              DC_LIVE_SCREEN_W, DC_LIVE_SCREEN_H, 1) < 0)
    return -1;
  for (size_t n = cache->graphic_items_count; n > 0; --n) {
    const lp_graphic_item_t *item = &cache->graphic_items[n - 1];
    const ps2_object_t *object = cache->draw_items[item->object_index].obj;
    const lp_frame_t *f;
    int flip = 0, sx, sy;
    /* Construction sprites can be below layer11, but remain command targets. */
    int construction = object->state == 0 &&
                       object->master->type == GENIE_UNIT_BUILDING;
    if ((!construction && item->layer < 11) || object->state > 2)
      continue;
    int found = graphic_frame(cache, item->graphic, item->direction,
                               item->frame, item->team, &f, &flip);
    if (found < 0)
      return -1;
    if (!found)
      continue;
    sx = x - (flip ? item->sx - ((int)f->bm.w - 1 - f->bm.hx)
                  : item->sx - f->bm.hx);
    sy = y - (item->sy - f->bm.hy);
    if (sx < 0 || sy < 0 || sx >= (int)f->bm.w || sy >= (int)f->bm.h)
      continue;
    if (flip)
      sx = (int)f->bm.w - 1 - sx;
    uint16_t pixel = f->bm.pixels[(size_t)sy * f->bm.tex_w + (size_t)sx];
    if (f->is1555 ? (pixel & 0x8000u) != 0 : (pixel >> 12) >= 12u) {
      *out = ps2_func_1DBE50(w->registry.objects[object->id]);
      return *out != NULL;
    }
  }
  return 0;
}

int dc_live_play_pick_object_host(const ps2_live_world_t *w, const char *data_path,
                                  float cam_x, float cam_y, int x, int y,
                                  ps2_object_t **out) {
  if (w == NULL || data_path == NULL || out == NULL ||
      !isfinite(cam_x) || !isfinite(cam_y)) {
    fprintf(stderr, "live play: invalid object picking input\n");
    return -1;
  }
  *out = NULL;
  lp_cache_t *cache = calloc(1, sizeof *cache);
  if (cache == NULL) {
    fprintf(stderr, "live play: could not allocate object picking cache\n");
    return -1;
  }
  lp_cache_init(cache, data_path);
  int result = lp_pick_object(w, cache, cam_x, cam_y, x, y, out);
  lp_cache_free(cache);
  free(cache);
  return result;
}

static void lp_draw_line_565(uint16_t *fb, int stride, int w, int h, int x0,
                             int y0, int x1, int y1, uint16_t col) {
  int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
  int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
  int err = dx + dy;
  for (;;) {
    int twice_err;
    if (x0 >= 0 && x0 < w && y0 >= 0 && y0 < h)
      fb[(size_t)y0 * (size_t)stride + (size_t)x0] = col;
    if (x0 == x1 && y0 == y1)
      break;
    twice_err = 2 * err;
    if (twice_err >= dy) {
      err += dy;
      x0 += sx;
    }
    if (twice_err <= dx) {
      err += dx;
      y0 += sy;
    }
  }
}

static int lp_minimap_geometry_build(lp_minimap_geometry_t *g,
                                     const ps2_scn_map_t *map) {
  float stride, cursor;
  int previous = 0, count;
  if (map == NULL || map->width <= 0 || map->height <= 0 ||
      map->width > 200 || map->height > 200) {
    lp_render_error("invalid native minimap dimensions\n");
    return -1;
  }
  memset(g, 0, sizeof *g);
  g->width = map->width;
  g->height = map->height;
  count = g->width + g->height - 1;
  /* Native +0x164 is stored with SWC1, despite Ghidra's integer field cast. */
  stride = (float)count / (float)LP_MM_H;
  g->pixel_height = ps2_func_123350(1.0f / stride);
  if ((float)g->pixel_height != 1.0f / stride)
    ++g->pixel_height;
  cursor = count > LP_MM_H ? stride / 2.0f : 0.0f;
  for (int row = 0; row < LP_MM_H; ++row) {
    int half = row <= 49 ? row : 98 - row;
    int pixels = half * 4 + 1;
    int diagonal = ps2_func_123350(cursor), span;
    lp_minimap_diagonal_t *d;
    if (diagonal >= count)
      diagonal = count - 1;
    g->rows[row].diagonal = (int16_t)diagonal;
    g->rows[row].left = (int16_t)((LP_MM_W - pixels) >> 1);
    g->rows[row].width = (int16_t)pixels;
    if (diagonal < g->width)
      span = diagonal < g->height ? diagonal + 1 : g->height;
    else
      span = g->height - (diagonal - g->width) - 1;
    d = &g->diagonals[diagonal];
    d->selected = 1;
    d->row = (int16_t)row;
    d->step = (float)span / (float)pixels;
    d->inverse = 1.0f / d->step;
    d->forward = (float)pixels / (float)span;
    d->bias = d->forward < 1.0f ? d->step / 2.0f : 0.0f;
    d->pixel_width = (int16_t)ps2_func_123350(d->inverse);
    if ((float)d->pixel_width != d->inverse)
      ++d->pixel_width;
    if (diagonal < g->width) {
      d->x0 = (int16_t)(g->width - diagonal - 1);
      d->y0 = 0;
    } else {
      d->x0 = 0;
      d->y0 = (int16_t)(diagonal - g->width + 1);
    }
    cursor = cursor + stride;
  }
  for (int i = 0; i < count; ++i) {
    lp_minimap_diagonal_t *d = &g->diagonals[i];
    const lp_minimap_diagonal_t *p = &g->diagonals[previous];
    if (d->selected)
      previous = i;
    else {
      d->row = p->row;
      d->step = p->step;
      d->inverse = p->inverse;
      d->forward = p->forward;
      d->bias = p->bias;
      d->pixel_width = p->pixel_width;
    }
  }
  return 0;
}

static void lp_native_minimap_project(const lp_minimap_geometry_t *g,
                                      int x, int y, int *px, int *py) {
  const lp_minimap_diagonal_t *d = &g->diagonals[y + g->width - 1 - x];
  int minimum = x < y ? x : y;
  float scale = d->forward < 1.0f ? d->forward : d->inverse;
  *px = LP_MM_X + g->rows[d->row].left +
        ps2_func_123350(scale * (float)minimum);
  *py = LP_MM_Y + d->row;
}

int dc_live_play_native_minimap_project(const ps2_scn_map_t *map,
                                         float x, float y, int *px, int *py) {
  lp_minimap_geometry_t g;
  if (px == NULL || py == NULL || !isfinite(x) || !isfinite(y)) {
    lp_render_error("invalid native minimap projection\n");
    return -1;
  }
  if (lp_minimap_geometry_build(&g, map) < 0)
    return -1;
  if (x < 0.0f || y < 0.0f || x >= g.width || y >= g.height) {
    fprintf(stderr, "live play: native minimap position outside map\n");
    return -1;
  }
  lp_native_minimap_project(&g, ps2_func_123350(x), ps2_func_123350(y), px, py);
  return 0;
}

int dc_live_play_native_minimap_pick(const ps2_scn_map_t *map,
                                      int px, int py, float *x, float *y) {
  lp_minimap_geometry_t g;
  const lp_minimap_diagonal_t *d;
  int row, column, minimum, tx, ty;
  volatile float product;
  if (x == NULL || y == NULL) {
    fprintf(stderr, "live play: invalid native minimap picking outputs\n");
    return -1;
  }
  if (lp_minimap_geometry_build(&g, map) < 0)
    return -1;
  if (py < LP_MM_Y || py >= LP_MM_Y + LP_MM_H)
    return 0;
  row = py - LP_MM_Y;
  if (px < LP_MM_X + g.rows[row].left ||
      px >= LP_MM_X + g.rows[row].left + g.rows[row].width)
    return 0;
  column = px - LP_MM_X - g.rows[row].left;
  d = &g.diagonals[g.rows[row].diagonal];
  product = (float)column * d->step;
  minimum = ps2_func_123350(d->bias + product);
  tx = d->x0 + minimum;
  ty = d->y0 + minimum;
  if (tx < 0 || ty < 0 || tx >= g.width || ty >= g.height) {
    fprintf(stderr, "live play: native minimap sample outside map\n");
    return -1;
  }
  *x = (float)tx + 0.5f;
  *y = (float)ty + 0.5f;
  return 1;
}

int dc_live_play_pick_minimap(const ps2_scn_map_t *map, int x, int y,
                              float *out_x, float *out_y) {
  return dc_live_play_native_minimap_pick(map, x, y, out_x, out_y);
}

int dc_live_play_order_minimap(ps2_live_world_t *w, int x, int y) {
  float wx, wy;
  if (w == NULL) {
    fprintf(stderr, "live play: missing minimap order world\n");
    return -1;
  }
  int inside = dc_live_play_pick_minimap(&w->map_copy, x, y, &wx, &wy);
  if (inside <= 0)
    return inside;
  if (w->selected_count > 0 && ps2_live_world_order(w, NULL, wx, wy) < 0) {
    fprintf(stderr, "live play: minimap order failed\n");
    return -1;
  }
  return 1;
}

static void lp_minimap_rect(uint16_t *fb, int stride, int fb_w, int fb_h,
                            int x, int y, int width, int height, uint16_t color) {
  int left = x < LP_MM_X + 1 ? LP_MM_X + 1 : x;
  int top = y < LP_MM_Y + 1 ? LP_MM_Y + 1 : y;
  int right = x + width > LP_MM_X + LP_MM_W
                  ? LP_MM_X + LP_MM_W : x + width;
  int bottom = y + height > LP_MM_Y + LP_MM_H
                   ? LP_MM_Y + LP_MM_H : y + height;
  if (right > left && bottom > top)
    fill_rect_565(fb, stride, fb_w, fb_h, left, top, right - left,
                   bottom - top, color);
}

static int lp_draw_minimap_events(const ps2_live_world_t *w,
                                      const lp_minimap_geometry_t *g,
                                      const uint16_t *palette, uint16_t *fb,
                                      int stride, int fb_w, int fb_h) {
  if (w == NULL || palette == NULL || fb == NULL || fb_w <= 0 || fb_h <= 0 ||
      stride < fb_w || w->map_copy.width <= 0 || w->map_copy.height <= 0) {
    lp_render_error("invalid minimap event surface\n");
    return -1;
  }
  for (int i = 0; i < PS2_LIVE_EVENT_RING; ++i) {
    uint32_t age;
    int radius, index, x, y, left, right, top, bottom, l, r, t, b;
    uint16_t color;
    if (!w->events.valid[i])
      continue;
    if (!isfinite(w->events.x[i]) || !isfinite(w->events.y[i]) ||
        w->events.x[i] < 0.0f || w->events.y[i] < 0.0f ||
        w->events.x[i] >= w->map_copy.width ||
        w->events.y[i] >= w->map_copy.height) {
      lp_render_error("invalid minimap event position\n");
      return -1;
    }
    age = w->panel_time_ms - w->events.timestamp[i];
    if (age < 700) { radius = 16; index = 0x47; }
    else if (age < 1000) { radius = 11; index = 0x46; }
    else if (age < 1300) { radius = 8; index = 0x45; }
    else if (age < 1600) { radius = 6; index = 0x44; }
    else if (age < 1900) { radius = 4; index = 0x43; }
    else if (age < 2400) { radius = 2; index = 0x42; }
    else continue;
    lp_native_minimap_project(g, ps2_func_123350(w->events.x[i]),
                               ps2_func_123350(w->events.y[i]), &x, &y);
    left = x - radius; right = x + radius;
    top = y - radius; bottom = y + radius;
    l = left < LP_MM_X + 1 ? LP_MM_X + 1 : left;
    r = right > LP_MM_X + LP_MM_W - 1 ? LP_MM_X + LP_MM_W - 1 : right;
    t = top < LP_MM_Y + 1 ? LP_MM_Y + 1 : top;
    b = bottom > LP_MM_Y + LP_MM_H - 1 ? LP_MM_Y + LP_MM_H - 1 : bottom;
    color = palette[index];
    if (left >= LP_MM_X + 1) {
      lp_minimap_rect(fb, stride, fb_w, fb_h, l, t, 1, b - t + 1, color);
      lp_minimap_rect(fb, stride, fb_w, fb_h, l + 1, t + 1, 1, b - t - 1, color);
    }
    if (right <= LP_MM_X + LP_MM_W - 1) {
      lp_minimap_rect(fb, stride, fb_w, fb_h, r, t, 1, b - t + 1, color);
      lp_minimap_rect(fb, stride, fb_w, fb_h, r - 1, t + 1, 1, b - t - 1, color);
    }
    if (top >= LP_MM_Y + 1) {
      lp_minimap_rect(fb, stride, fb_w, fb_h, l, t, r - l + 1, 1, color);
      lp_minimap_rect(fb, stride, fb_w, fb_h, l + 1, t + 1, r - l - 1, 1, color);
    }
    if (bottom <= LP_MM_Y + LP_MM_H - 1) {
      lp_minimap_rect(fb, stride, fb_w, fb_h, l, b, r - l + 1, 1, color);
      lp_minimap_rect(fb, stride, fb_w, fb_h, l + 1, b - 1, r - l - 1, 1, color);
    }
  }
  return 0;
}

int dc_live_play_draw_minimap_events(const ps2_live_world_t *w,
                                      const uint16_t *palette, uint16_t *fb,
                                      int stride, int fb_w, int fb_h) {
  lp_minimap_geometry_t g;
  if (w == NULL) {
    fprintf(stderr, "live play: missing minimap event world\n");
    return -1;
  }
  if (lp_minimap_geometry_build(&g, &w->map_copy) < 0)
    return -1;
  return lp_draw_minimap_events(w, &g, palette, fb, stride, fb_w, fb_h);
}

static int render_minimap(const ps2_live_world_t *w, lp_cache_t *cache,
                           float cam_x, float cam_y,
                           uint16_t *fb, int stride, int fb_w, int fb_h) {
  const ps2_scn_map_t *map = &w->map_copy;
  const ps2_visibility_t *vis = w->visibility[w->active_player];
  const ps2_object_player_t *active = &w->players[w->active_player];
  lp_minimap_geometry_t *g = &cache->minimap;
  int mw = map->width, mh = map->height;
  int clip_w = fb_w - LP_MM_X, clip_h = fb_h - LP_MM_Y;
  int32_t i;
  float cx[4], cy[4];
  static const int corner_x[4] = {0, DC_LIVE_SCREEN_W, DC_LIVE_SCREEN_W, 0};
  static const int corner_y[4] = {LP_CLIP_TOP, LP_CLIP_TOP, LP_CLIP_BOTTOM,
                                  LP_CLIP_BOTTOM};

  uint16_t *mini;
  if (clip_w <= 0 || clip_h <= 0) {
    lp_render_error("framebuffer missing minimap window\n");
    return -1;
  }
  if ((g->width != mw || g->height != mh || mw <= 0 || mh <= 0) &&
      lp_minimap_geometry_build(g, map) < 0)
    return -1;
  if (map->tiles == NULL) {
    lp_render_error("missing minimap terrain tiles\n");
    return -1;
  }
  if (clip_w > LP_MM_W) clip_w = LP_MM_W;
  if (clip_h > LP_MM_H) clip_h = LP_MM_H;
  mini = fb + LP_MM_Y * stride + LP_MM_X;
  for (int row = 0; row < LP_MM_H; ++row)
    fill_rect_565(mini, stride, clip_w, clip_h, g->rows[row].left,
                    row, g->rows[row].width, 1, 0);
  for (int ty = 0; ty < mh; ++ty) {
    for (int tx = 0; tx < mw; ++tx) {
      const lp_minimap_diagonal_t *d = &g->diagonals[ty + mw - 1 - tx];
      int minimum = tx < ty ? tx : ty, px, py;
      int32_t v;
      float mapped;
      if (!d->selected)
        continue;
      mapped = d->forward * (float)minimum;
      if (d->forward < 1.0f &&
          mapped - (float)ps2_func_123350(mapped) >= d->forward)
        continue;
      v = vis != NULL ? ps2_func_1378C0(vis, tx, ty) : 0x0F;
      if (v < 0) {
        lp_render_error("invalid minimap visibility tile\n");
        return -1;
      }
      if (v > 0) {
        const ps2_scn_tile_t *t = &map->tiles[ty * mw + tx];
        lp_native_minimap_project(g, tx, ty, &px, &py);
        fill_rect_565(mini, stride, clip_w, clip_h, px - LP_MM_X, py - LP_MM_Y,
                         d->pixel_width, g->pixel_height,
                         terrain_color_565(t->terrain, t->elevation, (uint8_t)v, 0));
      }
    }
  }

  for (int pass = 0; pass < 2; ++pass) {
    if (pass == 1 &&
        lp_draw_minimap_events(w, g, cache->lut, fb, stride, fb_w, fb_h) < 0)
      return -1;
    for (i = 0; i < w->registry.capacity; ++i) {
      const ps2_object_t *o = w->registry.objects[i];
      int px, py, p, sz, tx, ty;
      if (o == NULL || o->master == NULL || o->state > 2 ||
          o->master->type < GENIE_UNIT_BIRD)
        continue;
      p = o->owner != NULL ? o->owner->number : 0;
      if ((p == 0) != (pass == 0))
        continue;
      if (ps2_func_197F40(o, active) <= 0)
        continue;
      tx = ps2_func_123350(o->x);
      ty = ps2_func_123350(o->y);
      if (tx < 0 || ty < 0 || tx >= mw || ty >= mh)
        continue;
      lp_native_minimap_project(g, tx, ty, &px, &py);
      sz = o->master->type == GENIE_UNIT_BUILDING ? 3 : 2;
      fill_rect_565(mini, stride, clip_w, clip_h,
                    px - LP_MM_X - sz / 2, py - LP_MM_Y - sz / 2, sz, sz,
                    player_color_565(p));
    }
  }

  for (i = 0; i < 4; ++i)
    screen_to_world(corner_x[i], corner_y[i], cam_x, cam_y, DC_LIVE_SCREEN_W,
                    DC_LIVE_SCREEN_H, &cx[i], &cy[i]);
  for (i = 0; i < 4; ++i) {
    int x0, y0, x1, y1;
    int tx[2], ty[2];
    for (int corner = 0; corner < 2; ++corner) {
      int k = (i + corner) % 4;
      tx[corner] = ps2_func_123350(cx[k]);
      ty[corner] = ps2_func_123350(cy[k]);
      if (tx[corner] < 0) tx[corner] = 0;
      if (ty[corner] < 0) ty[corner] = 0;
      if (tx[corner] >= mw) tx[corner] = mw - 1;
      if (ty[corner] >= mh) ty[corner] = mh - 1;
    }
    lp_native_minimap_project(g, tx[0], ty[0], &x0, &y0);
    lp_native_minimap_project(g, tx[1], ty[1], &x1, &y1);
    /* Clipped to the minimap window 0x1064 (0x19B, 0x13E, 0xC5 x 99). */
    lp_draw_line_565(mini, stride, clip_w, clip_h,
                     x0 - LP_MM_X, y0 - LP_MM_Y,
                     x1 - LP_MM_X, y1 - LP_MM_Y, 0xFFFFu);
  }
  return 0;
}

/* Button geometry of each popup variant: the Menu dialog lists its items from
 * y+46, the confirmation/outcome popups put their buttons from y+190 and the
 * Objectives parchment has a single OK button near the bottom of the screen. */
enum { LP_OBJ_BTN_Y = 346 };

static void lp_dlg_button_rect(int dialog, int row, int *x, int *y, int *w,
                               int *h) {
  if (dialog == DC_LIVE_DIALOG_MENU) {
    *x = DC_LIVE_DIALOG_X + LP_MENU_ROW_X;
    *y = DC_LIVE_DIALOG_Y + LP_MENU_ROW_Y + row * LP_MENU_ROW_H;
    *w = LP_MENU_ROW_W;
    *h = LP_MENU_ROW_H;
    return;
  }
  if (dialog == DC_LIVE_DIALOG_OBJECTIVES) {
    *x = (DC_LIVE_SCREEN_W - DC_LIVE_DIALOG_BTN_W) / 2;
    *y = LP_OBJ_BTN_Y;
  } else if (dialog == DC_LIVE_DIALOG_TIME) {
    *x = (DC_LIVE_SCREEN_W - 348) / 2 + 16 + 108;
    *y = (DC_LIVE_SCREEN_H - 236) / 2 + 171;
    *w = 114;
    *h = 24;
    return;
  } else if (dialog == DC_LIVE_DIALOG_MESSAGES) {
    *x = 228;
    *y = 374;
    *w = 184;
    *h = 24;
    return;
  } else if (dialog == DC_LIVE_DIALOG_MEMORY) {
    *x = (DC_LIVE_SCREEN_W - 348) / 2 + 16 + 94;
    *y = (DC_LIVE_SCREEN_H - 236) / 2 + 50 + row * 40;
    *w = 140;
    *h = 24;
    return;
  } else if (dialog == DC_LIVE_DIALOG_OPTIONS) {
    if (row < 10) {
      *x = 109;
      *y = 69 + row * 27;
      *w = 420;
      *h = 22;
    } else {
      *x = row == 10 ? 185 : 372;
      *y = 383;
      *w = 144;
      *h = 24;
    }
    return;
  } else if (dialog == DC_LIVE_DIALOG_DIPLOMACY) {
    *x = 422;
    *y = 394;
    *w = 148;
    *h = 24;
    return;
  } else if (dialog == DC_LIVE_DIALOG_GROUPING) {
    const int left = 162, top = 106;
    if (row == 14) {
      *x = left + 180; *y = top + 180;
      *w = 120; *h = 24;
    } else if (row == 0) {
      *x = left + 164; *y = top + 140;
      *w = 90; *h = 30;
    } else if (row <= 9) {
      *x = left + 164 + ((row - 1) % 3) * 30;
      *y = top + 110 - ((row - 1) / 3) * 30;
      *w = *h = 30;
    } else {
      *x = left + 74; *y = top + 50 + (row - 10) * 30;
      *w = 90; *h = 30;
    }
    return;
  } else if (dialog == DC_LIVE_DIALOG_SHORTCUTS) {
    if (row == 23) {
      *x = 260; *y = 375; *w = 120; *h = 24;
    } else {
      *x = 176 + (row % 5) * 60;
      *y = 135 + (row / 5) * 38;
      if (row >= 20) {
        *x = 256 + (row - 20) * 40;
        *y = 287;
      }
      *w = 40; *h = 33;
    }
    return;
  } else {
    *x = DC_LIVE_DIALOG_X + (DC_LIVE_DIALOG_W - DC_LIVE_DIALOG_BTN_W) / 2;
    *y = DC_LIVE_DIALOG_Y + 190 + row * DC_LIVE_DIALOG_BTN_STEP;
  }
  *w = DC_LIVE_DIALOG_BTN_W;
  *h = DC_LIVE_DIALOG_BTN_H;
}

static int lp_dlg_item_count(int dialog) {
  switch (dialog) {
  case DC_LIVE_DIALOG_MENU:
    return LP_MENU_ITEMS;
  case DC_LIVE_DIALOG_QUIT:
  case DC_LIVE_DIALOG_RESTART:
    return 2;
  case DC_LIVE_DIALOG_OPTIONS:
    return 12;
  case DC_LIVE_DIALOG_MEMORY:
    return 4;
  case DC_LIVE_DIALOG_GROUPING:
    return 15;
  case DC_LIVE_DIALOG_SHORTCUTS:
    return 24;
  default:
    return 1;
  }
}

int dc_live_menu_hit(const dc_live_menu_t *menu, int x, int y) {
  int i;
  for (i = 0; i < lp_dlg_item_count(menu->dialog); ++i) {
    int bx, by, bw, bh;
    lp_dlg_button_rect(menu->dialog, i, &bx, &by, &bw, &bh);
    if (x >= bx && x < bx + bw && y >= by && y < by + bh)
      return i;
  }
  return -1;
}

static void lp_keep_dialog_background(lp_cache_t *cache, int keep) {
  int i;
  for (i = LP_IMG_DLG_MENU; i <= LP_IMG_DLG_CHAT; ++i)
    if (i != keep) {
      free(cache->img[i].px);
      memset(&cache->img[i], 0, sizeof cache->img[i]);
      cache->img_tried[i] = 0;
    }
}

static int lp_prepare_dialog_art(lp_cache_t *cache, int dialog) {
  int i, slot, slp;
  if (dialog == DC_LIVE_DIALOG_OBJECTIVES)
    slot = LP_IMG_DLG_OBJECTIVES, slp = LP_SLP_DLG_OBJECTIVES;
  else if (dialog == DC_LIVE_DIALOG_TIME || dialog == DC_LIVE_DIALOG_MEMORY ||
           dialog == DC_LIVE_DIALOG_GROUPING)
    slot = LP_IMG_DLG_TIME, slp = LP_SLP_DLG_TIME;
  else if (dialog == DC_LIVE_DIALOG_MESSAGES || dialog == DC_LIVE_DIALOG_OPTIONS ||
           dialog == DC_LIVE_DIALOG_DIPLOMACY)
    slot = LP_IMG_DLG_CHAT, slp = LP_SLP_DLG_CHAT;
  else
    slot = LP_IMG_DLG_MENU, slp = LP_SLP_DLG_MENU;
  lp_keep_dialog_background(cache, slot);
  if (lp_img_get(cache, slot, slp, 0) == NULL) {
    lp_render_error("original artwork unavailable for dialog %d "
                    "(background SLP %d frame 0)\n", dialog, slp);
    return -1;
  }
  if (lp_img_get(cache, LP_IMG_BUTTON, LP_SLP_BUTTON, 0) == NULL) {
    lp_render_error("original artwork unavailable for dialog %d "
                    "(button SLP %d frame 0)\n", dialog, LP_SLP_BUTTON);
    return -1;
  }
  if (dialog == DC_LIVE_DIALOG_MENU) {
    for (i = LP_XIMG_MENU; i < LP_XIMG_MENU_HELP; ++i)
      if (lp_ximg_get(cache, i) == NULL) {
        int frame = lp_menu_rows[i - LP_XIMG_MENU].frame;
        lp_render_error("original artwork unavailable for dialog %d "
                        "(menu icon SLP %d frame %d)\n",
                        dialog, LP_SLP_MENU_ICONS, frame);
        return -1;
      }
    if (lp_ximg_get(cache, LP_XIMG_MENU_HELP) == NULL) {
      lp_render_error("original artwork unavailable for dialog %d "
                      "(help SLP %d frame 0)\n",
                      dialog, LP_SLP_MENU_HELP);
      return -1;
    }
  }
  if (dialog == DC_LIVE_DIALOG_DIPLOMACY)
    for (i = LP_XIMG_DIPLOMACY; i < LP_XIMG_CONFIG; ++i)
      if (lp_ximg_get(cache, i) == NULL)
        goto missing;
  if (dialog == DC_LIVE_DIALOG_OPTIONS) {
    for (i = LP_XIMG_CONFIG; i < LP_XIMG_GROUP_HELP; ++i)
      if (lp_ximg_get(cache, i) == NULL)
        goto missing;
    if (lp_ximg_get(cache, LP_XIMG_MENU_HELP) == NULL)
      goto missing;
  }
  if (dialog == DC_LIVE_DIALOG_GROUPING &&
      lp_ximg_get(cache, LP_XIMG_GROUP_HELP) == NULL)
    goto missing;
  if (dialog == DC_LIVE_DIALOG_SHORTCUTS)
    for (i = 0; i < 48; ++i)
      if (lp_ximg_get(cache, LP_XIMG_SHORTCUTS + i) == NULL)
        goto missing;
  return 0;
missing:
  lp_render_error("original artwork unavailable for dialog %d\n",
          dialog);
  return -1;
}

/* Menu Dialog (1D99D20): title 19299, one picture button per row with its
 * btngame2.slp icon at (2,2) and the label at (66,2); the selected row gets
 * the custom 1D9B290 border. help3_ps.slp sits at (183,284). */
static void render_menu_dialog(const lp_cache_t *cache, uint16_t *fb,
                               int stride, int fb_w, int fb_h, int sel) {
  ps2_surface_t surf = {fb, stride, fb_w, fb_h};
  const lp_img_t *help = &cache->ximg[LP_XIMG_MENU_HELP];
  int i, fh = ps2_ui_font_height(1);

  lp_draw_text_centered(fb, stride, fb_w, fb_h, 2, DC_LIVE_DIALOG_X + 321 / 2,
                        DC_LIVE_DIALOG_Y + 12, ps2_ui_string(19299), 0);
  for (i = 0; i < LP_MENU_ITEMS; ++i) {
    const lp_img_t *ic = &cache->ximg[LP_XIMG_MENU + i];
    int bx, by, bw, bh;
    lp_dlg_button_rect(DC_LIVE_DIALOG_MENU, i, &bx, &by, &bw, &bh);
    if (ic->px != NULL)
      lp_blit_img(cache, ic, fb, stride, fb_w, fb_h, 0, 0, ic->w, ic->h,
                  bx + 2, by + 2);
    ps2_ui_draw_text(&surf, 1, bx + 66, by + 2 + (20 - fh) / 2,
                     ps2_ui_string(lp_menu_rows[i].label),
                     rgb_to_565(255, 255, 255),
                     rgb_to_565(0, 0, 0));
    if (i == sel)
      draw_rect_outline(fb, stride, fb_w, fb_h, bx, by, bw, bh,
                        cache->lut[0x81]);
  }
  if (help->px != NULL)
    lp_blit_img(cache, help, fb, stride, fb_w, fb_h, 0, 0, help->w, help->h,
                DC_LIVE_DIALOG_X + LP_MENU_HELP_X, DC_LIVE_DIALOG_Y + LP_MENU_HELP_Y);
}

/* Popup on the original "Menu" parchment (dlg_men_): menu list, quit
 * confirmation and the victory/defeat notice. */
static void render_popup(const lp_cache_t *cache, uint16_t *fb, int stride,
                         int fb_w, int fb_h, int dialog, int sel,
                         const char *title, const char *body) {
  const lp_img_t *bg = &cache->img[LP_IMG_DLG_MENU];
  ps2_surface_t surf = {fb, stride, fb_w, fb_h};
  int i, n = lp_dlg_item_count(dialog);

  if (bg->px != NULL)
    lp_blit_img(cache, bg, fb, stride, fb_w, fb_h, 0, 0, bg->w, bg->h, DC_LIVE_DIALOG_X,
                DC_LIVE_DIALOG_Y);
  if (dialog == DC_LIVE_DIALOG_MENU) {
    render_menu_dialog(cache, fb, stride, fb_w, fb_h, sel);
    return;
  }
  lp_draw_text_centered(fb, stride, fb_w, fb_h, 2, DC_LIVE_DIALOG_X + DC_LIVE_DIALOG_W / 2,
                        DC_LIVE_DIALOG_Y + 12, title, 0);
  if (body != NULL)
    ps2_ui_draw_text_box(&surf, 1, DC_LIVE_DIALOG_X + 30, DC_LIVE_DIALOG_Y + 66,
                         DC_LIVE_DIALOG_W - 60, 110, body, PS2_ALIGN_CENTER, 0, 1,
                         rgb_to_565(255, 255, 255), rgb_to_565(0, 0, 0));
  for (i = 0; i < n; ++i) {
    int bx, by, bw, bh;
    const char *label;
    lp_dlg_button_rect(dialog, i, &bx, &by, &bw, &bh);
    if (dialog == DC_LIVE_DIALOG_QUIT || dialog == DC_LIVE_DIALOG_RESTART)
      label = ps2_ui_string(i == 0 ? 4003 : 4004);
    else
      label = ps2_ui_string(4001);
    lp_draw_button(cache, fb, stride, fb_w, fb_h, bx, by, bw, bh, label,
                   i == sel);
  }
}

static void render_message_log(const lp_cache_t *cache,
                               const ps2_live_world_t *w, uint16_t *fb,
                               int stride, int fb_w, int fb_h, int scroll) {
  const lp_img_t *bg = &cache->img[LP_IMG_DLG_CHAT];
  /* 1D9DE40 hides the multiplayer recipients and expands the log to y=54.
   * Draw newest entries at the bottom, as 1D9D1D0's scroll-to-end does. */
  const int left = 109, top = 54, width = 422, bottom = 352;
  const int line_h = ps2_ui_font_height(3);
  int y = bottom;
  int index = (int)w->message_count - 1 - scroll;
  uint16_t *pixels;
  ps2_surface_t panel;

  if (bg->px != NULL)
    lp_blit_img(cache, bg, fb, stride, fb_w, fb_h, 0, 0, bg->w, bg->h, 0, 0);
  lp_draw_text_centered(fb, stride, fb_w, fb_h, 2, 320, 23,
                        ps2_ui_string(9832), 0);
  /* A clipped surface keeps wrapped history from drawing over the title and
   * Close button, including one message taller than the viewport. */
  if (fb_w <= left || fb_h <= top)
    return;
  pixels = fb + top * stride + left;
  panel = (ps2_surface_t){pixels, stride,
                          fb_w - left < width ? fb_w - left : width,
                          fb_h < bottom ? fb_h - top : bottom - top};
  while (index >= 0 && y > top && line_h > 0) {
    const char *entry = ps2_live_world_message(w, (unsigned)index--);
    int lines;
    if (entry == NULL)
      break;
    lines = ps2_ui_draw_text_box(&panel, 3, 0, 0, width, y - top, entry,
                                 PS2_ALIGN_LEFT, 1, 1,
                                 rgb_to_565(255, 255, 255),
                                 rgb_to_565(0, 0, 0));
    y -= lines * line_h;
  }
  lp_draw_button(cache, fb, stride, fb_w, fb_h, 228, 374, 184, 24,
                 ps2_ui_string(9249), 1);
}

/* 1ADA70/1ADC00 use the same six bevel colors for two/three layers. */
static void lp_draw_bevel(const lp_cache_t *cache, uint16_t *fb, int stride,
                           int fb_w, int fb_h, int x, int y, int w, int h,
                           const uint8_t colors[6], int layers) {
  for (int i = 0; i < layers; ++i) {
    uint16_t a = cache->lut[colors[i]], b = cache->lut[colors[5 - i]];
    fill_rect_565(fb, stride, fb_w, fb_h, x + i + 1, y + i,
                   w - 2 * i - 1, 1, a);
    fill_rect_565(fb, stride, fb_w, fb_h, x + w - i - 1, y + i + 1,
                   1, h - 2 * i - 2, a);
    fill_rect_565(fb, stride, fb_w, fb_h, x + i, y + h - i - 1,
                   w - 2 * i, 1, b);
    fill_rect_565(fb, stride, fb_w, fb_h, x + i, y + i,
                   1, h - 2 * i - 1, b);
  }
}

/* PlayTime Dialog (1D9E310): dlg_time (bina 55200) selects dlg_tim_2.slp.
 * The original displays three two-digit values, with hours modulo 100. */
static void render_time_dialog(const lp_cache_t *cache, uint16_t *fb, int stride,
                               int fb_w, int fb_h, uint32_t elapsed_ms) {
  const lp_img_t *bg = &cache->img[LP_IMG_DLG_TIME];
  ps2_surface_t surf = {fb, stride, fb_w, fb_h};
  const int x = (fb_w - 348) / 2 + 16, y = (fb_h - 236) / 2;
  const unsigned seconds = elapsed_ms / 1000u;
  const unsigned digits[3] = {seconds / 3600u % 100u,
                              seconds / 60u % 60u, seconds % 60u};
  const uint16_t white = rgb_to_565(255, 255, 255);
  const uint16_t black = rgb_to_565(0, 0, 0);
  const uint8_t bevel[6] = {0x84, 0x82, 0x83, 0x83, 0x84, 0x82};
  const int text_y = y + 105 - (ps2_ui_font_height(2) + 2) / 2;
  char value[3];
  int i;

  if (bg->px != NULL)
    lp_blit_img(cache, bg, fb, stride, fb_w, fb_h, 0, 0, bg->w, bg->h, x, y);
  lp_draw_text_centered(fb, stride, fb_w, fb_h, 0, x + 164,
                        y + 25 - (ps2_ui_font_height(0) + 2) / 2,
                        ps2_ui_string(13519), 0);
  ps2_ui_draw_text(&surf, 2, x + 25, text_y, ps2_ui_string(50060), white, black);
  lp_draw_bevel(cache, fb, stride, fb_w, fb_h, x + 178, y + 91, 120, 28,
                 bevel, 3);
  for (i = 0; i < 3; ++i) {
    snprintf(value, sizeof value, "%02u", digits[i]);
    lp_draw_text_centered(fb, stride, fb_w, fb_h, 2, x + 198 + i * 40,
                          text_y, value, 0);
    if (i < 2)
      lp_draw_text_centered(fb, stride, fb_w, fb_h, 2, x + 218 + i * 40,
                            text_y, ":", 0);
  }
  lp_draw_button(cache, fb, stride, fb_w, fb_h, x + 108, y + 171, 114, 24,
                 ps2_ui_string(4001), 1);
}

static int lp_option_slider(int row) {
  return row == 3 || row == 4 || row == 5;
}

static int lp_option_editable(int row) {
  return lp_option_slider(row) || row == 6;
}

static int *lp_option_setting(dc_live_menu_t *menu, int row) {
  switch (row) {
  case 3: return &menu->options.scroll_speed;
  case 4: return &menu->options.music_volume;
  case 5: return &menu->options.sound_volume;
  default: return NULL;
  }
}

static int lp_slider_count(int row) {
  return row == 3 ? DC_OPTIONS_SCROLL_POSITIONS : DC_OPTIONS_VOLUME_POSITIONS;
}

/* 213E40, horizontal: min + position * (thumb/2 + travel) / range, clamped. */
static int lp_slider_thumb(int value, int count) {
  int x = 436 + value * 51 / count;
  return x < 436 ? 436 : x > 482 ? 482 : x;
}

static void lp_scroll_bevel(const lp_cache_t *cache, uint16_t *fb, int stride,
                            int fb_w, int fb_h, int x, int y, int w, int h,
                            int recessed) {
  uint8_t colors[6];
  for (int i = 0; i < 6; ++i)
    colors[i] = lp_bevel[recessed ? 5 - i : i];
  lp_draw_bevel(cache, fb, stride, fb_w, fb_h, x, y, w, h, colors, 2);
}

/* 1DA09F0 creates 101x21 horizontal sliders. 213B90/215E60 lay out the
 * end buttons and the 17x19 thumb; 213E40 clamps its native position. */
static void render_config_slider(const lp_cache_t *cache, uint16_t *fb,
                                  int stride, int fb_w, int fb_h, int y,
                                  int value, int count) {
  const int left = 419, right = 499, thumb = lp_slider_thumb(value, count);
  int i;
  const int centers[3] = {left + 8, right + 8, thumb + 8};
  lp_scroll_bevel(cache, fb, stride, fb_w, fb_h, 417, y, 101, 21, 1);
  for (i = 0; i < 3; ++i) {
    const lp_img_t *image = &cache->ximg[LP_XIMG_CONFIG_LEFT + i];
    if (image->px != NULL)
      lp_blit_img(cache, image, fb, stride, fb_w, fb_h,
                   image->w / 2 - 8, image->h / 2 - 9,
                   17, 19, centers[i] - 8, y + 2);
    lp_scroll_bevel(cache, fb, stride, fb_w, fb_h, centers[i] - 8,
                     y + 2, 17, 19, 0);
  }
}

static void render_config_dialog(const lp_cache_t *cache,
                                 const dc_live_menu_t *menu, uint16_t *fb,
                                 int stride, int fb_w, int fb_h) {
  const lp_img_t *bg = &cache->img[LP_IMG_DLG_CHAT];
  ps2_surface_t surf = {fb, stride, fb_w, fb_h};
  int i;
  if (bg->px != NULL)
    lp_blit_img(cache, bg, fb, stride, fb_w, fb_h, 0, 0, bg->w, bg->h, 0, 0);
  lp_draw_text_centered(fb, stride, fb_w, fb_h, 2, 320, 20,
                        ps2_ui_string(9506), 0);
  for (i = 0; i < 10; ++i) {
    int x, y, width, height;
    uint16_t color = rgb_to_565(80, 80, 80);
    char value[24];
    lp_dlg_button_rect(DC_LIVE_DIALOG_OPTIONS, i, &x, &y, &width, &height);
    if (lp_option_editable(i))
      color = i == menu->selected ? rgb_to_565(255, 255, 0)
                                  : rgb_to_565(255, 255, 255);
    ps2_ui_draw_text(&surf, 2, x, y, ps2_ui_string(lp_config_labels[i]),
                     color, rgb_to_565(0, 0, 0));
    value[0] = '\0';
    if (lp_option_slider(i)) {
      int setting = i == 3 ? menu->options.scroll_speed
                    : i == 4 ? menu->options.music_volume
                             : menu->options.sound_volume;
      render_config_slider(cache, fb, stride, fb_w, fb_h, 151 + (i - 3) * 27,
                            setting, lp_slider_count(i));
      ps2_ui_draw_text(&surf, 2, 397, 151 + (i - 3) * 27,
                       ps2_ui_string(9520), color, rgb_to_565(0, 0, 0));
      ps2_ui_draw_text(&surf, 2, 519, 151 + (i - 3) * 27,
                       ps2_ui_string(9519), color, rgb_to_565(0, 0, 0));
    } else if (i == 6)
      snprintf(value, sizeof value, "%s",
               ps2_ui_string(menu->options.stereo ? 9522 : 9521));
    ps2_ui_draw_text(&surf, 2, 417, y, value, color, rgb_to_565(0, 0, 0));
  }
  for (i = 10; i < 12; ++i) {
    int x, y, width, height;
    lp_dlg_button_rect(DC_LIVE_DIALOG_OPTIONS, i, &x, &y, &width, &height);
    lp_draw_button_image(cache, &cache->ximg[LP_XIMG_CONFIG], fb, stride,
                          fb_w, fb_h, x, y, width, height,
                          ps2_ui_string(i == 10 ? 4001 : 4002),
                          i == menu->selected);
  }
  {
    const lp_img_t *help = &cache->ximg[LP_XIMG_MENU_HELP];
    if (help->px != NULL)
      lp_blit_img(cache, help, fb, stride, fb_w, fb_h, 0, 0, help->w, help->h,
                   34, 383);
  }
}

static void render_memory_dialog(const lp_cache_t *cache,
                                 const dc_live_menu_t *menu, uint16_t *fb,
                                 int stride, int fb_w, int fb_h) {
  const lp_img_t *bg = &cache->img[LP_IMG_DLG_TIME];
  static const int labels[4] = {9290, 9276, 9216, 9275};
  const int x = (fb_w - 348) / 2 + 16, y = (fb_h - 236) / 2;
  int i;
  if (bg->px != NULL)
    lp_blit_img(cache, bg, fb, stride, fb_w, fb_h, 0, 0, bg->w, bg->h, x, y);
  lp_draw_text_centered(fb, stride, fb_w, fb_h, 2, x + 164, y + 14,
                        ps2_ui_string(9293), 0);
  for (i = 0; i < 4; ++i) {
    int bx, by, width, height;
    lp_dlg_button_rect(DC_LIVE_DIALOG_MEMORY, i, &bx, &by, &width, &height);
    lp_draw_button(cache, fb, stride, fb_w, fb_h, bx, by, width, height,
                   ps2_ui_string(labels[i]), i < 3 ? -1 : i == menu->selected);
  }
}

static void lp_player_name(const ps2_live_world_t *world, int player,
                           char *out, size_t size) {
  const ps2_scn_player_t *p = &world->session->world->player[player];
  const ps2_scenario_t *scenario = &world->session->world->scenario;
  const int32_t name_id = scenario->player_name_id[player - 1];
  const char *name = name_id >= 0 ? ps2_ui_string((unsigned)name_id) : "";
  if (name[0] == '\0')
    name = scenario->player_name[player - 1];
  if (name[0] == '\0')
    name = p->name;
  if (name == NULL || name[0] == '\0')
    snprintf(out, size, ps2_ui_string(9652), player);
  else
    snprintf(out, size, "%s", name);
}

static ps2_score_summary_t lp_last_summary;

void dc_live_play_capture_summary(const ps2_live_world_t *w,
                                  ps2_score_summary_t *out) {
  ps2_live_world_score_summary(w, out);
  if (w == NULL || out == NULL || w->session == NULL || w->session->world == NULL)
    return;
  for (int p = 1; p < out->player_count && p < PS2_SCORE_MAX_PLAYERS; ++p)
    if (out->present[p])
      lp_player_name(w, p, out->name[p], sizeof out->name[p]);
}

const ps2_score_summary_t *dc_live_play_summary(void) {
  return lp_last_summary.valid ? &lp_last_summary : NULL;
}

void dc_live_play_clear_summary(void) {
  memset(&lp_last_summary, 0, sizeof lp_last_summary);
}

static void render_diplomacy_dialog(const lp_cache_t *cache,
                                    const ps2_live_world_t *world,
                                    const dc_live_menu_t *menu, uint16_t *fb,
                                    int stride, int fb_w, int fb_h) {
  const lp_img_t *bg = &cache->img[LP_IMG_DLG_CHAT];
  ps2_surface_t surf = {fb, stride, fb_w, fb_h};
  const uint16_t fg = rgb_to_565(255, 255, 255), shade = rgb_to_565(0, 0, 0);
  static const struct { int id, x, width; } headers[] = {
      {9862, 32, 140}, {9852, 170, 108},
      {9865, 278, 72}, {9864, 372, 72}};
  int i;
  if (bg->px != NULL)
    lp_blit_img(cache, bg, fb, stride, fb_w, fb_h, 0, 0, bg->w, bg->h, 0, 0);
  lp_draw_text_centered(fb, stride, fb_w, fb_h, 2, 320, 24,
                        ps2_ui_string(9851), 0);
  for (i = 0; i < 4; ++i)
    ps2_ui_draw_text_box(&surf, 1, headers[i].x, 56, headers[i].width, 50,
                         ps2_ui_string(headers[i].id), PS2_ALIGN_LEFT, 0, 1,
                         fg, shade);
  for (i = 0; i < menu->player_count; ++i) {
    const int player = menu->players[i], y = 104 + i * 30;
    const ps2_object_civ_t *civ = world->session->player_civ[player];
    char name[PS2_SCORE_NAME_SIZE];
    int direction;
    lp_player_name(world, player, name, sizeof name);
    ps2_ui_draw_text_box(&surf, 1, 32, y, 140, 30, name,
                         PS2_ALIGN_LEFT, 0, 0, player_color_565(player), shade);
    if (civ != NULL)
      ps2_ui_draw_text_box(&surf, 1, 174, y, 120, 20, civ->info.name,
                           PS2_ALIGN_LEFT, 0, 0, fg, shade);
    if (player == world->active_player)
      continue;
    for (direction = 0; direction < 2; ++direction) {
      const unsigned relation = direction == 0
          ? world->diplomacy[player][world->active_player]
          : world->diplomacy[world->active_player][player];
      const lp_img_t *icon = &cache->ximg[(direction == 0
                                           ? LP_XIMG_DIPLOMACY_RECIPROCAL
                                           : LP_XIMG_DIPLOMACY) +
                                           (relation == 0 ? 0
                                            : relation == 1 ? 1 : 2)];
      if (icon->px != NULL)
        lp_blit_img(cache, icon, fb, stride, fb_w, fb_h, 0, 0, icon->w, icon->h,
                     direction == 0 ? 308 : 376, y);
    }
  }
  lp_draw_button(cache, fb, stride, fb_w, fb_h, 64, 394, 148, 24,
                 ps2_ui_string(4001), -1);
  lp_draw_button(cache, fb, stride, fb_w, fb_h, 246, 394, 148, 24,
                 ps2_ui_string(9859), -1);
  lp_draw_button(cache, fb, stride, fb_w, fb_h, 422, 394, 148, 24,
                 ps2_ui_string(4002), 1);
}

/* SMENU 1D98D10: keypad, four mutually exclusive actions and grp_help.slp. */
static void render_grouping_dialog(const lp_cache_t *cache,
                                   const dc_live_menu_t *menu, uint16_t *fb,
                                   int stride, int fb_w, int fb_h) {
  const lp_img_t *bg = &cache->img[LP_IMG_DLG_TIME];
  const lp_img_t *help = &cache->ximg[LP_XIMG_GROUP_HELP];
  ps2_surface_t surf = {fb, stride, fb_w, fb_h};
  int row;
  lp_blit_img(cache, bg, fb, stride, fb_w, fb_h, 0, 0, bg->w, bg->h, 162, 106);
  lp_draw_text_centered(fb, stride, fb_w, fb_h, 2, 162 + 332 / 2, 120,
                        ps2_ui_string(0xC382), 0);
  lp_blit_img(cache, help, fb, stride, fb_w, fb_h, 0, 0, help->w, help->h,
              194, 286);
  for (row = 0; row < 15; ++row) {
    char number[2] = {(char)('0' + row), '\0'};
    const char *label = row == 0 ? ps2_ui_string(0xC387)
        : row < 10 ? number
        : row == 14 ? ps2_ui_string(4002)
        : ps2_ui_string((unsigned)(0xC383 + row - 10));
    int x, y, w, h, selected_mode = row == 10 + menu->group_mode;
    lp_dlg_button_rect(DC_LIVE_DIALOG_GROUPING, row, &x, &y, &w, &h);
    lp_draw_button(cache, fb, stride, fb_w, fb_h, x, y, w, h, "",
                    row == menu->selected);
    if (row >= 10 && row < 14 && selected_mode)
      for (int k = 0; k < 3; ++k) {
        draw_rect_outline(fb, stride, fb_w, fb_h, x + k, y + k, w - 2 * k,
                           h - 2 * k, cache->lut[lp_bevel[k]]);
        fill_rect_565(fb, stride, fb_w, fb_h, x + k, y + k, w - 2 * k, 1,
                      cache->lut[lp_bevel[5 - k]]);
        fill_rect_565(fb, stride, fb_w, fb_h, x + k, y + k, 1, h - 2 * k,
                      cache->lut[lp_bevel[5 - k]]);
      }
    ps2_ui_draw_native_text_box(
        &surf, 2, x, y + (h - ps2_ui_font_height(2)) / 2, w, h, label,
        PS2_ALIGN_CENTER,
        row > 0 && row < 10 && menu->group_present[row - 1]
            ? 0x8000u : row == menu->selected ? 0xFFFFu : 0xFFFFFFu);
  }
}

static void render_shortcut_dialog(const lp_cache_t *cache,
                                   const dc_live_menu_t *menu, uint16_t *fb,
                                   int stride, int fb_w, int fb_h) {
  static const unsigned last_frames[6] = {36, 46, 44, 38, 40, 42};
  const lp_img_t *bg = &cache->img[LP_IMG_DLG_MENU];
  ps2_surface_t surf = {fb, stride, fb_w, fb_h};
  lp_blit_img(cache, bg, fb, stride, fb_w, fb_h, 0, 0, bg->w, bg->h, 160, 89);
  lp_draw_text_centered(fb, stride, fb_w, fb_h, 2, 322, 103,
                        ps2_ui_string(0xC418), 0);
  for (int row = 0; row < 24; ++row) {
    int x, y, w, h;
    lp_dlg_button_rect(DC_LIVE_DIALOG_SHORTCUTS, row, &x, &y, &w, &h);
    if (row == 23)
      lp_draw_button(cache, fb, stride, fb_w, fb_h, x, y, w, h,
                      ps2_ui_string(4002), row == menu->selected);
    else {
      unsigned frame = row < 17 ? (unsigned)(2 * row) : last_frames[row - 17];
      const lp_img_t *icon = &cache->ximg[
          LP_XIMG_SHORTCUTS + frame + !menu->shortcut_enabled[row]];
      lp_blit_img(cache, icon, fb, stride, fb_w, fb_h, 0, 0, w, h, x, y);
      if (row == menu->selected)
        draw_rect_outline(fb, stride, fb_w, fb_h, x - 1, y - 1, w + 2, h + 2,
                           cache->lut[0xF1]);
    }
  }
  /* 1D9D120 removes the leading colon/whitespace from localized rollover help. */
  if (menu->selected >= 0 && menu->selected < 23) {
    unsigned help = menu->selected == 18 && menu->show_building_counts
        ? 0xDAC2 : lp_shortcut_help[menu->selected];
    const char *text = ps2_ui_string(help);
    while (*text == ':' || *text == ' ' || *text == '\t' ||
           *text == '\r' || *text == '\n')
      ++text;
    ps2_ui_draw_text_box(&surf, 2, 176, 325, 284, 46, text, PS2_ALIGN_LEFT,
                         0, 1, 0xFFFFu, 0);
  }
  draw_rect_outline(fb, stride, fb_w, fb_h, 254, 285, 44, 37, 0);
  draw_rect_outline(fb, stride, fb_w, fb_h, 255, 286, 42, 35,
                     cache->lut[0xF1]);
}

/* Scenario instructions on the original Objectives parchment (dlg_obj_). */
static void render_objectives(const lp_cache_t *cache,
                              const ps2_live_world_t *w, uint16_t *fb,
                              int stride, int fb_w, int fb_h) {
  const lp_img_t *bg = &cache->img[LP_IMG_DLG_OBJECTIVES];
  ps2_surface_t surf = {fb, stride, fb_w, fb_h};

  if (bg->px != NULL)
    lp_blit_img(cache, bg, fb, stride, fb_w, fb_h, 0, 0, bg->w, bg->h, 0, 0);
  lp_draw_text_centered(fb, stride, fb_w, fb_h, 2, fb_w / 2, 33,
                        ps2_ui_string(9728), 0);
  ps2_ui_draw_text_box(&surf, 1, 64, 84, fb_w - 128, 250, w->instruction_text,
                       PS2_ALIGN_LEFT, 0, 1, rgb_to_565(255, 255, 255),
                       rgb_to_565(0, 0, 0));
  {
    int bx, by, bw, bh;
    lp_dlg_button_rect(DC_LIVE_DIALOG_OBJECTIVES, 0, &bx, &by, &bw, &bh);
    lp_draw_button(cache, fb, stride, fb_w, fb_h, bx, by, bw, bh,
                   ps2_ui_string(4001), 1);
  }
}

static void render_instruction_slots(const ps2_live_world_t *w, uint16_t *fb,
                                     int stride, int fb_w, int fb_h) {
  ps2_surface_t surf = {fb, stride, fb_w, fb_h};
  for (int slot = 0; slot < 3; ++slot) {
    const char *text = slot == 0 ? w->instruction_text
                                 : w->instruction_extra[slot - 1];
    if (text[0] != '\0')
      ps2_ui_draw_text_box(&surf, 1, 24, 20 + slot * 80, 420, 100, text,
                           PS2_ALIGN_LEFT, 0, 1, 0xffff, 0);
  }
}

static void render_cursor(const lp_cache_t *cache, const lp_ui_state_t *ui,
                          uint16_t *fb, int stride, int fb_w, int fb_h) {
  const lp_cursor_t *cur;
  int kind, x0, y0, x, y;

  if (ui == NULL || ui->cur_x < 0 || ui->cur_y < 0)
    return;
  kind = ui->cur_kind;
  if (cache == NULL || kind < 0 || (unsigned)kind >= cache->ncursors)
    kind = LP_CUR_ARROW;
  if (cache != NULL && (unsigned)kind < cache->ncursors &&
      cache->cursors[kind].px != NULL) {
    cur = &cache->cursors[kind];
    x0 = ui->cur_x - cur->hx;
    y0 = ui->cur_y - cur->hy;
    for (y = 0; y < cur->h; ++y) {
      if (y0 + y < 0 || y0 + y >= fb_h)
        continue;
      for (x = 0; x < cur->w; ++x) {
        uint16_t p = cur->px[y * cur->w + x];
        if (!(p & 0x8000u) || x0 + x < 0 || x0 + x >= fb_w)
          continue;
        fb[(size_t)(y0 + y) * (size_t)stride + (size_t)(x0 + x)] =
            argb1555_to_565(p);
      }
    }
    return;
  }
  fill_rect_565(fb, stride, fb_w, fb_h, ui->cur_x - 6, ui->cur_y, 13, 1,
                rgb_to_565(255, 240, 120));
  fill_rect_565(fb, stride, fb_w, fb_h, ui->cur_x, ui->cur_y - 6, 1, 13,
                rgb_to_565(255, 240, 120));
}

/* The unit name string id is the second serialized field of the Genie unit
 * (stored here as f04); it indexes the PS2 string table. */
static const char *lp_unit_name(const genie_unit_t *def) {
  const char *s = def->f04 > 0 ? ps2_ui_string((unsigned)def->f04) : "";
  return s[0] != '\0' ? s : def->name;
}

/* Icon frame of a command, or -1 when it has none. */
static int lp_command_icon(const ps2_live_world_t *w, const ps2_live_cmd_t *c) {
  (void)w;
  if (c->icon < 0)
    return -1;
  if (c->kind == PS2_LIVE_CMD_BUILD && c->icon < LP_ICON_COUNT)
    return c->icon;
  if (c->kind == PS2_LIVE_CMD_TRAIN && c->icon < LP_UNIT_ICON_COUNT)
    return LP_ICON_TRAIN + c->icon;
  if (c->kind == PS2_LIVE_CMD_TECH)
    return LP_ICON_TECH + c->icon;
  return -1;
}

/* Icon grid when every command has an icon, otherwise text rows. */
static int lp_commands_use_icons(const ps2_live_world_t *w,
                                 const ps2_live_cmd_t *cmds, int n) {
  int i;
  for (i = 0; i < n; ++i)
    if (lp_command_icon(w, &cmds[i]) < 0)
      return 0;
  return n > 0;
}

static void lp_command_rect(int i, int icons, int *x, int *y, int *w, int *h) {
  if (icons) {
    *x = LP_CMD_X + (i % LP_ICON_COLS) * LP_ICON_CELL;
    *y = LP_CMD_Y + (i / LP_ICON_COLS) * LP_ICON_CELL;
    *w = *h = LP_ICON_CELL;
  } else {
    *x = LP_CMD_X;
    *y = LP_CMD_Y + i * LP_CMD_STEP;
    *w = LP_CMD_W;
    *h = LP_CMD_H;
  }
}

static void lp_command_page_rect(int next, int icons,
                                  int *x, int *y, int *w, int *h) {
  if (icons)
    lp_command_rect(next ? 9 : 8, 1, x, y, w, h);
  else {
    *x = LP_CMD_X + (next ? LP_CMD_W - LP_ICON_CELL : 0);
    *y = LP_CMD_Y + LP_MAX_CMDS * LP_CMD_STEP;
    *w = LP_ICON_CELL;
    *h = 22;
  }
}

int dc_live_commands_list(const ps2_live_world_t *w, dc_live_commands_t *view,
                          ps2_live_cmd_t *out) {
  int32_t selected;
  int count, pages;
  if (w == NULL || view == NULL || out == NULL) {
    fprintf(stderr, "live play: invalid command navigation\n");
    return -1;
  }
  selected = w->selected_count > 0 ? w->selected_ids[0] : -1;
  if (view->selected_id != selected || view->player != w->active_player) {
    view->page = view->cursor = 0;
    view->selected_id = selected;
    view->player = w->active_player;
  }
  if (view->page < 0)
    view->page = 0;
  /* Bound a stale page before multiplying its offset. */
  if (view->page > (PS2_OBJECT_MASTER_LIMIT + PS2_TECHNOLOGY_STATE_CAPACITY) /
                       LP_MAX_CMDS)
    view->page = 0;
  count = ps2_live_world_list_commands_page(w, view->page * LP_MAX_CMDS,
                                            out, LP_MAX_CMDS, &view->total);
  if (count < 0)
    return -1;
  pages = (view->total + LP_MAX_CMDS - 1) / LP_MAX_CMDS;
  if (pages == 0) {
    view->page = view->cursor = 0;
    return 0;
  }
  if (view->page >= pages) {
    view->page = pages - 1;
    count = ps2_live_world_list_commands_page(w, view->page * LP_MAX_CMDS,
                                              out, LP_MAX_CMDS, &view->total);
    if (count < 0)
      return -1;
  }
  if (view->cursor < 0 || view->cursor >= count)
    view->cursor = 0;
  return count;
}

int dc_live_commands_move(const ps2_live_world_t *w, dc_live_commands_t *view,
                          int delta) {
  ps2_live_cmd_t commands[LP_MAX_CMDS];
  int count, index;
  if (delta != -1 && delta != 1) {
    fprintf(stderr, "live play: invalid command navigation step\n");
    return -1;
  }
  count = dc_live_commands_list(w, view, commands);
  if (count <= 0)
    return count;
  index = (view->page * LP_MAX_CMDS + view->cursor + delta + view->total) %
          view->total;
  view->page = index / LP_MAX_CMDS;
  view->cursor = index % LP_MAX_CMDS;
  return 1;
}

int dc_live_commands_hit(const dc_live_commands_t *view, int icons, int x, int y) {
  int i, count;
  if (view == NULL || view->page < 0 || view->total < 0 ||
      view->total > PS2_OBJECT_MASTER_LIMIT + PS2_TECHNOLOGY_STATE_CAPACITY ||
      view->page > (PS2_OBJECT_MASTER_LIMIT + PS2_TECHNOLOGY_STATE_CAPACITY) /
                       LP_MAX_CMDS) {
    fprintf(stderr, "live play: invalid command pointer view\n");
    return -1;
  }
  count = view->total - view->page * LP_MAX_CMDS;
  if (count > LP_MAX_CMDS)
    count = LP_MAX_CMDS;
  for (i = 0; i < count; ++i) {
    int rx, ry, rw, rh;
    lp_command_rect(i, icons, &rx, &ry, &rw, &rh);
    if (x >= rx && x < rx + rw && y >= ry && y < ry + rh)
      return i;
  }
  if (view->total > LP_MAX_CMDS) {
    for (i = 0; i < 2; ++i) {
      int rx, ry, rw, rh;
      if (i ? (view->page + 1) * LP_MAX_CMDS >= view->total : view->page == 0)
        continue;
      lp_command_page_rect(i, icons, &rx, &ry, &rw, &rh);
      if (x >= rx && x < rx + rw && y >= ry && y < ry + rh)
        return i ? DC_LIVE_COMMAND_NEXT : DC_LIVE_COMMAND_PREVIOUS;
    }
  }
  return -1;
}

int dc_live_commands_activate(ps2_live_world_t *w, dc_live_commands_t *view,
                              int hit, int16_t *build_master_id) {
  ps2_live_cmd_t commands[LP_MAX_CMDS];
  ps2_object_t *building;
  int result;
  int count = dc_live_commands_list(w, view, commands);
  if (count <= 0)
    return count;
  if (hit == DC_LIVE_COMMAND_PREVIOUS || hit == DC_LIVE_COMMAND_NEXT) {
    int next = hit == DC_LIVE_COMMAND_NEXT;
    if (next ? (view->page + 1) * LP_MAX_CMDS >= view->total : view->page == 0)
      return 0;
    view->page += next ? 1 : -1;
    view->cursor = 0;
    return 1;
  }
  if (hit < 0 || hit >= count)
    return 0;
  view->cursor = hit;
  if (commands[hit].kind == PS2_LIVE_CMD_BUILD) {
    if (build_master_id == NULL) {
      fprintf(stderr, "live play: missing construction preview output\n");
      return -1;
    }
    *build_master_id = commands[hit].master_id;
    return 1;
  }
  building = ps2_func_332E60(&w->registry, w->selected_ids[0]);
  if (commands[hit].kind == PS2_LIVE_CMD_TRAIN)
    result = ps2_live_world_train_unit(w, building, commands[hit].master_id);
  else if (commands[hit].kind == PS2_LIVE_CMD_TECH)
    result = ps2_live_world_research_tech(w, building, commands[hit].master_id);
  else {
    fprintf(stderr, "live play: invalid production command\n");
    return -1;
  }
  if (result == 0)
    fprintf(stderr, "live play: command %d/%d refused by native admission\n",
            commands[hit].kind, commands[hit].master_id);
  return result;
}

static const char *lp_command_name(const ps2_live_world_t *w,
                                   const ps2_live_cmd_t *c) {
  const ps2_object_master_t *m = NULL;
  if (c->kind == PS2_LIVE_CMD_TECH)
    return c->label;
  if (c->master_id >= 0 && c->master_id < PS2_OBJECT_MASTER_LIMIT)
    m = w->players[w->active_player].master[c->master_id];
  return m != NULL && m->genie_def != NULL ? lp_unit_name(m->genie_def)
                                           : c->label;
}

/* Index (1..13) of the active player's civilization; selects the per-civ HUD
 * art (SLP 56200+civ and 56213+civ). */
static int lp_player_civ_of(const ps2_live_world_t *w, int player) {
  int c;
  if (w->session != NULL && player >= 0 && player < PS2_SCN_MAX_PLAYERS &&
      w->session->player_civ[player] != NULL) {
    for (c = 1; c < (int)GENIE_CIV_COUNT; ++c) {
      if (w->session->civilizations[c] == w->session->player_civ[player])
        return c;
    }
  }
  return 1;
}

static int lp_player_civ(const ps2_live_world_t *w) {
  return lp_player_civ_of(w, w->active_player);
}

static int lp_command_pressed(const lp_ui_state_t *ui, int i, int ncmds) {
  if (ui == NULL || ncmds <= 0)
    return 0;
  if (ui->cmd_pressed >= 0)
    return ui->cmd_pressed == i;
  return ui->cmd_focus_visible && ui->commands.cursor >= 0 &&
         ui->commands.cursor % ncmds == i;
}

static int lp_owner_index(const ps2_live_world_t *w, const ps2_object_t *o) {
  int p;
  for (p = 0; p < PS2_SCN_MAX_PLAYERS; ++p)
    if (o->owner == &w->players[p])
      return p;
  return w->active_player;
}

/* 2EF720/2EF090 picture cell: black fill of the clip rect, then the frame. */
static void lp_draw_cell(lp_cache_t *cache, const lp_img_t *im, uint16_t *fb,
                         int stride, int fb_w, int fb_h, int x, int y, int cw,
                         int ch, int fill) {
  if (fill)
    fill_rect_565(fb, stride, fb_w, fb_h, x, y, cw, ch, cache->lut[0]);
  lp_blit_clipped(cache, im, fb, stride, fb_w, fb_h, x, y, x, y, x + cw - 1,
                  y + ch - 1);
}

/* Info window 2E9630 context: panel rect (+0xC/+0x10/+0x14) and surface. */
typedef struct {
  const ps2_live_world_t *w;
  lp_cache_t *cache;
  uint16_t *fb;
  int stride, fb_w, fb_h;
  int px, py, pw;
  int narrow;
  int pressed_cell;
} lp_panel_t;

static void lp_panel_text(const lp_panel_t *p, int font, int x, int y, int w,
                          int h, const char *text, int align, uint32_t color) {
  ps2_surface_t surf = {p->fb, p->stride, p->fb_w, p->fb_h};
  ps2_ui_draw_native_text_box(&surf, font, x, y, w,
                              h > 0 ? h : ps2_ui_font_height(font), text,
                              align, color);
}

/* 2EEDE0 cell: 0xC63F frame 0x24 at -(0x2B-size) clipped to the cell, again
 * at +0 clipped to size-3, then the picture at +d (2 for the building atlas
 * +0x130, 1 otherwise) clipped to +2..size-3. */
static void lp_panel_cell(const lp_panel_t *p, int x, int y, int cw, int ch,
                          const lp_img_t *icon, int d, int index) {
  int pressed = index >= 0 && p->pressed_cell == index;
  const lp_img_t *bg =
      lp_aimg_get(p->cache, LP_SLP_CMD_BUTTON, LP_CMD_BUTTON_FRAME + pressed, 0);
  int ax = p->px + x, ay = p->py + y;
  lp_blit_clipped(p->cache, bg, p->fb, p->stride, p->fb_w, p->fb_h,
                  ax - (0x2B - cw), ay - (0x2B - ch), ax, ay, ax + cw - 1,
                  ay + ch - 1);
  lp_blit_clipped(p->cache, bg, p->fb, p->stride, p->fb_w, p->fb_h, ax, ay, ax,
                  ay, ax + cw - 3, ay + ch - 3);
  lp_blit_clipped(p->cache, icon, p->fb, p->stride, p->fb_w, p->fb_h,
                  ax + d + pressed, ay + d + pressed, ax + 2 + pressed,
                  ay + 2 + pressed, ax + cw - 3, ay + ch - 3);
}

/* 2EF090 picture: filled 0xC63F frame 0x25, the picture and the 0xCF0B
 * frame two rows higher. */
static void lp_panel_picture(const lp_panel_t *p, int x, int y,
                             const lp_img_t *icon) {
  int ax = p->px + x, ay = p->py + y;
  lp_draw_cell(p->cache,
               lp_aimg_get(p->cache, LP_SLP_CMD_BUTTON,
                           LP_CMD_BUTTON_FRAME + 1, 0),
               p->fb, p->stride, p->fb_w, p->fb_h, ax, ay, 0x24, 0x24, 1);
  lp_draw_cell(p->cache, icon, p->fb, p->stride, p->fb_w, p->fb_h, ax, ay,
               0x24, 0x24, 0);
  lp_blit_clipped(p->cache,
                  lp_aimg_get(p->cache, LP_SLP_PORTRAIT_FRAME, 0, 0), p->fb,
                  p->stride, p->fb_w, p->fb_h, ax, ay - 2, 0, 0, p->fb_w - 1,
                  p->fb_h - 1);
}

/* 2ECFC0/2ED470 hit point line under a 0x28 cell. */
static void lp_panel_hp_line(const lp_panel_t *p, int x, int y,
                             const ps2_object_t *o) {
  const ps2_object_master_t *m = o->master;
  int hp = (int)o->hitpoints, max = m->hitpoints;
  int ax = p->px + x, ay = p->py + y;
  if ((m->f92 & 2) || hp <= 0 || max <= 0)
    return;
  fill_rect_565(p->fb, p->stride, p->fb_w, p->fb_h, ax + 2, ay + 0x24, 0x24,
                2, p->cache->lut[hp == max ? 0xF1 : 0x24]);
  if (hp != max)
    fill_rect_565(p->fb, p->stride, p->fb_w, p->fb_h, ax + 2, ay + 0x24,
                  hp * 0x24 / max, 2, p->cache->lut[0xF1]);
}

static const lp_img_t *lp_object_icon(lp_cache_t *cache,
                                      const ps2_object_master_t *m,
                                      uint8_t team, int *d) {
  if (m->f77 == 2 || m->f77 == 10) {
    *d = 2;
    return lp_aimg_get(cache, LP_SLP_BUILDING_ICONS, m->f44, team);
  }
  *d = 1;
  return lp_aimg_get(cache, LP_SLP_UNIT_ICONS, m->f44, team);
}

/* 2EF720 progress bar 0xC64C: frame 0, then frame 1 cut to pct% of the
 * frame 0 width, both over a black fill, at (+0xB8, +0x50). */
static void lp_panel_progress(const lp_panel_t *p, int pct) {
  const lp_img_t *bar = lp_aimg_get(p->cache, LP_SLP_PROGRESS, 0, 0);
  int x = p->px + 0xB8, y = p->py + 0x50, bw, bh;
  if (bar == NULL)
    return;
  bw = bar->w;
  bh = bar->h;
  lp_draw_cell(p->cache, bar, p->fb, p->stride, p->fb_w, p->fb_h, x, y, bw, bh,
               1);
  bar = lp_aimg_get(p->cache, LP_SLP_PROGRESS, 1, 0);
  if (bar != NULL && (int16_t)pct * bw / 100 > 0)
    lp_draw_cell(p->cache, bar, p->fb, p->stride, p->fb_w, p->fb_h, x, y,
                 (int16_t)pct * bw / 100, bh, 1);
}

/* vt+0x340 attack: best class 4/3 amount, else the best of any class. */
static int lp_stat_attack(const ps2_object_master_t *m) {
  const genie_unit_t *d = m->genie_def;
  int i, n, v = 0;
  if (d == NULL && !m->native_attributes)
    return 0;
  n = m->native_attributes ? m->attack_count : (d->attack_count < 4 ? d->attack_count : 4);
  for (i = 0; i < n; ++i) {
    int kind = m->native_attributes ? m->attacks[i].kind : d->attacks[i].type;
    int amount = m->native_attributes ? m->attacks[i].amount : d->attacks[i].amount;
    if ((kind == 4 || kind == 3) && amount > v)
      v = amount;
  }
  if (v == 0)
    for (i = 0; i < n; ++i) {
      int amount = m->native_attributes ? m->attacks[i].amount : d->attacks[i].amount;
      if (amount > v) v = amount;
    }
  return v;
}

/* vt+0x33C melee armour (type 50/60 best class 4 else base/best, type 70+
 * base overridden by the last class 4 entry). */
static int lp_stat_melee(const ps2_object_master_t *m) {
  const genie_unit_t *d = m->genie_def;
  int i, n, v;
  if (d == NULL && !m->native_attributes)
    return m->fE8;
  n = m->native_attributes ? m->armor_count : (d->armour_count < 4 ? d->armour_count : 4);
  if (m->type < GENIE_UNIT_CREATABLE) {
    v = -1;
    for (i = 0; i < n; ++i) {
      int kind = m->native_attributes ? m->armor[i].kind : d->armours[i].type;
      int amount = m->native_attributes ? m->armor[i].amount : d->armours[i].amount;
      if (kind == 4 && amount > v) v = amount;
    }
    if (v == -1) {
      v = m->fE8;
      for (i = 0; i < n; ++i) {
        int amount = m->native_attributes ? m->armor[i].amount : d->armours[i].amount;
        if (amount > v) v = amount;
      }
    }
    return v;
  }
  v = m->fE8;
  for (i = 0; i < n; ++i) {
    int kind = m->native_attributes ? m->armor[i].kind : d->armours[i].type;
    if (kind == 4)
      v = m->native_attributes ? m->armor[i].amount : d->armours[i].amount;
  }
  return v;
}

/* vt+0x35C pierce armour: last class 3 entry, else the base armour. */
static int lp_stat_pierce(const ps2_object_master_t *m) {
  const genie_unit_t *d = m->genie_def;
  int i, n, v = -1;
  if (d != NULL || m->native_attributes) {
    n = m->native_attributes ? m->armor_count : (d->armour_count < 4 ? d->armour_count : 4);
    for (i = 0; i < n; ++i) {
      int kind = m->native_attributes ? m->armor[i].kind : d->armours[i].type;
      if (kind == 3)
        v = m->native_attributes ? m->armor[i].amount : d->armours[i].amount;
    }
  }
  return v == -1 ? m->fE8 : v;
}

/* vt+0x20C: garrisoned units. */
static int lp_garrison_count(const ps2_object_t *o) {
  int n;
  if (ps2_func_268500(o) <= 0)
    return 0;
  n = ps2_func_268530(o);
  return n > 0 ? n - o->f16E : 0;
}

/* 2E9630 resource icon (0x39 only appears in the generic unit branch). */
static int lp_resource_icon(int res, int with_39) {
  switch (res) {
  case 0x39:
    return with_39 ? 4 : -1;
  case 9:
    return 5;
  case 0x38:
  case 3:
    return 3;
  case 2:
    return 1;
  case 1:
    return 0;
  case 0:
  case 0x11:
  case 0x10:
  case 0xF:
    return 2;
  default:
    return -1;
  }
}

static void lp_fmt_plus(char *out, size_t size, int a, int b) {
  if (a < b)
    snprintf(out, size, "%d+%d", a, b - a);
  else
    snprintf(out, size, "%d", a);
}

/* vt+0x104 stat row: 0xC62B icon at (+0xB, +0x3F + 0x14 row), black font 5
 * text at (+0x32, +0x40 + 0x14 row); only three rows fit. */
static void lp_panel_row(const lp_panel_t *p, int row, int icon, int fmt,
                         int a, int b, int c, int d) {
  char text[64], tail[24];
  if (row < 0 || row >= 3 || icon < 0)
    return;
  lp_blit_clipped(p->cache, lp_aimg_get(p->cache, LP_SLP_STAT_ICONS, icon, 0),
                  p->fb, p->stride, p->fb_w, p->fb_h, p->px + 0xB,
                  p->py + 0x3F + row * 0x14, 0, 0, p->fb_w - 1, p->fb_h - 1);
  switch (fmt) {
  case 0:
    snprintf(text, sizeof text, "%d", a);
    break;
  case 1:
    lp_fmt_plus(text, sizeof text, a, b);
    break;
  case 2:
    snprintf(text, sizeof text, "%d/%d", a, b);
    break;
  case 3:
    snprintf(text, sizeof text, "%d%%", a);
    break;
  case 4:
    lp_fmt_plus(text, sizeof text, a, b);
    lp_fmt_plus(tail, sizeof tail, c, d);
    strncat(text, "/", sizeof text - strlen(text) - 1);
    strncat(text, tail, sizeof text - strlen(text) - 1);
    break;
  default:
    lp_fmt_plus(text, sizeof text, a, b);
    if (c >= 1) {
      snprintf(tail, sizeof tail, " (%d)", c);
      strncat(text, tail, sizeof text - strlen(text) - 1);
    }
    break;
  }
  lp_panel_text(p, 3, p->px + 0x32, p->py + 0x40 + row * 0x14,
                p->pw - 0x32, 0, text, PS2_ALIGN_LEFT, 0);
}

/* 2E55B0: trade value to the nearest own copy of a market/dock. */
static int lp_trade_value(const ps2_live_world_t *w, const ps2_object_t *o) {
  const ps2_object_player_t *me = &w->players[w->active_player];
  ps2_object_t *res = NULL;
  float dx, dy, d;
  if (ps2_func_1EC350(&me->objects, o->master->id, 1, 2, (ps2_object_t *)o,
                      &w->region_view, o->x, o->y, &res) <= 0 ||
      res == NULL || w->map_copy.width <= 0)
    return 100;
  dx = fabsf(o->x - res->x) - o->master->size_x * 2.0f - 1.0f;
  dy = fabsf(o->y - res->y) - o->master->size_y * 2.0f - 1.0f;
  if (dx < 0.0f)
    dx = 0.0f;
  if (dy < 0.0f)
    dy = 0.0f;
  d = sqrtf(dy * dy + dx * dx);
  return (int)(0.23f * d * 2.0f * (0.3f + d / (float)w->map_copy.width) +
               0.5f);
}

/* 2702C0 slot lookup over the f150 {id, count} runs. */
static int16_t lp_queue_slot(const ps2_object_t *o, int slot) {
  int run = 0, k = 0, i;
  if (o->f157 == 0 || o->f150 == NULL)
    return -1;
  for (i = 0; i < slot; ++i) {
    if (o->f150[run].count <= ++k) {
      if (++run >= (int)o->f157)
        return -1;
      k = 0;
    }
  }
  return o->f150[run].id;
}

static const ps2_object_master_t *lp_owner_master(const ps2_object_t *o,
                                                  int id) {
  if (o->owner == NULL || id < 0 || (size_t)id >= o->owner->master_count)
    return NULL;
  return o->owner->master[id];
}

/* 2ECC90 narrow training queue. */
static void lp_panel_queue_narrow(const lp_panel_t *p, const ps2_object_t *o,
                                  uint8_t team, int pct) {
  const ps2_object_master_t *qm = lp_owner_master(o, lp_queue_slot(o, 0));
  char text[32];
  if (lp_queue_slot(o, 0) == -1)
    return;
  if (qm != NULL)
    lp_panel_picture(p, 0x89, 0x19,
                     lp_aimg_get(p->cache, LP_SLP_UNIT_ICONS, qm->f44, team));
  if (o->f154 != -1)
    snprintf(text, sizeof text, "0%%");
  else
    snprintf(text, sizeof text, "%d%%", pct);
  lp_panel_text(p, 3, p->px + 0x82, p->py + 0x2D, 0x2B, 0x17, text,
                PS2_ALIGN_RIGHT,
                o->f154 != -1 || pct == 100 ? 0x5050FFu : 0xFFFFFFu);
  snprintf(text, sizeof text, "x%d", (int)o->f158);
  lp_panel_text(p, 3, p->px + 0x82, p->py + 0x41, 0x2B, 0x0F, text,
                PS2_ALIGN_RIGHT, 0);
}

static int lp_queue_slot_x(int i, float spacing) {
  return (int)((i < 2 ? 0.0f : (float)(i - 1) * spacing) + 137.0f);
}

static void lp_panel_queue_number(const lp_panel_t *p, int i, float spacing) {
  char text[16];
  snprintf(text, sizeof text, "%d", i + 1);
  lp_panel_text(p, 3, p->px + lp_queue_slot_x(i, spacing),
                p->py + 0x46 + (i != 0 ? 0x2A : 0), 0x25, 0x1C, text,
                PS2_ALIGN_RIGHT, 0xFFFFFFu);
}

/* 2EC320 wide training queue: every slot as a 0x28 cell with its number,
 * the "Creating/Building - pct%" label, the unit name and the progress bar,
 * or the red housing/population message. */
static void lp_panel_queue_wide(const lp_panel_t *p, const ps2_object_t *o,
                                uint8_t team, int pct, int garrisoned) {
  int slots = p->pw < 0x136 ? 4 : 6, cap = garrisoned ? 0x13 : 0x28, i, d;
  int last = (int)o->f158 - 1;
  float spacing = 41.0f;
  int crowded, blocked = o->f154 == 4 || o->f154 == 0x20;
  char label[96], name[96] = "", text[160];
  snprintf(label, sizeof label, "%s", ps2_ui_string(0x507C));
  if (slots + 1 <= (int)o->f158)
    spacing = (float)(slots - 1) * 41.0f / (float)((int)o->f158 - 2);
  crowded = spacing < 16.4f;
  if (last > cap - 1)
    last = cap - 1;
  for (i = last; i >= 0; --i) {
    const ps2_object_master_t *qm = lp_owner_master(o, lp_queue_slot(o, i));
    const lp_img_t *icon;
    if (qm == NULL)
      continue;
    if (i == 0) {
      int cl = qm->unit_class;
      unsigned id = 0x507C;
      if (cl == 0x35 || cl == 2 || cl == 0x16 || cl == 0x15 || cl == 0x14)
        id = 0x507E;
      else if (cl == 0x37 || cl == 0xD || cl == 0x36 || cl == 0x33 || cl == 4)
        id = 0x507D;
      snprintf(label, sizeof label, "%s", ps2_ui_string(id));
      snprintf(name, sizeof name, "%s", lp_unit_name(qm->genie_def));
    }
    icon = lp_object_icon(p->cache, qm, team, &d);
    lp_panel_cell(p, lp_queue_slot_x(i, spacing), 0x2E + (i != 0 ? 0x2A : 0),
                  0x28, 0x28, icon, d, i);
    if (crowded)
      lp_panel_queue_number(p, i, spacing);
  }
  if (!blocked)
    lp_panel_progress(p, pct);
  if (blocked) {
    const char *msg = ps2_ui_string(o->f154 == 4 ? 0x507F : 0x5080);
    ps2_surface_t surface = {p->fb, p->stride, p->fb_w, p->fb_h};
    ps2_ui_draw_native_wrapped_text_box(
        &surface, 1, p->px + 0xB8, p->py + 0x2C, 0xB4, 0x1E, msg,
        PS2_ALIGN_LEFT, 0x5050FFu);
  } else {
    if (o->f154 == -1)
      snprintf(text, sizeof text, "%s - %d%%", label, pct);
    else
      snprintf(text, sizeof text, "%s - 0%%", label);
    lp_panel_text(p, 4, p->px + 0xB8, p->py + 0x2A, p->pw - 0xB8, 0, text,
                  PS2_ALIGN_LEFT, 0);
    if (name[0] != '\0')
      lp_panel_text(p, 4, p->px + 0xB8, p->py + 0x3C, p->pw - 0xB8, 0, name,
                    PS2_ALIGN_LEFT, 0);
  }
  if (!crowded)
    for (i = last; i >= 0; --i)
      lp_panel_queue_number(p, i, spacing);
}

/* 2EC0D0 (narrow) / 2EBC20 (wide) construction variant, kind 0x65. */
static void lp_panel_construction(const lp_panel_t *p, const ps2_object_t *o,
                                  int pct) {
  const ps2_object_master_t *m = o->master;
  const lp_img_t *icon = lp_aimg_get(p->cache, LP_SLP_COMMAND_ICONS,
                                     m->f77 == 2 ? 0x1E : 0x1F, 0);
  char text[160];
  if (p->narrow) {
    if (icon != NULL)
      lp_panel_picture(p, 0x89, 0x19, icon);
    snprintf(text, sizeof text, "%d%%", pct);
    lp_panel_text(p, 3, p->px + 0x82, p->py + 0x2D, 0x2B, 0x17, text,
                  PS2_ALIGN_RIGHT, 0xFFFFFFu);
    return;
  }
  if (icon != NULL)
    lp_panel_cell(p, 0x89, 0x2E, 0x28, 0x28, icon, 1, 0);
  lp_panel_progress(p, pct);
  snprintf(text, sizeof text, "%s - %d%%", ps2_ui_string(0x507B), pct);
  lp_panel_text(p, 4, p->px + 0xB8, p->py + 0x2A, p->pw - 0xB8, 0, text,
                PS2_ALIGN_LEFT, 0);
  lp_panel_text(p, 4, p->px + 0xB8, p->py + 0x3C, p->pw - 0xB8, 0,
                lp_unit_name(m->genie_def), PS2_ALIGN_LEFT, 0);
}

/* 2ECFC0/2ED470 cell layout: columns = (w-8)/0x28 (or 4/6), compressed to
 * ceil(n/3) columns at 41*(cols-1)/(n-1) spacing when they overflow. */
static void lp_grid_layout(int count, int rows, int *cols, float *spacing) {
  *spacing = 41.0f;
  if (count > *cols * rows) {
    int n = (int)((float)count / (float)rows + 0.5f);
    if (n * 3 < count)
      ++n;
    *spacing = (float)(*cols - 1) * 41.0f / (float)(n - 1);
    *cols = n;
  }
}

static int lp_panel_index_hit(const ps2_live_world_t *w, int wide, int x,
                              int y) {
  int count, cols, px;
  float spacing;
  if (w->selected_count <= 1)
    return -1;
  px = wide ? LP_PANEL_X - LP_PANEL_WIDE_SHIFT : LP_PANEL_X;
  count = w->selected_count < PS2_LIVE_MAX_SELECTION
              ? w->selected_count
              : PS2_LIVE_MAX_SELECTION;
  cols = ((wide ? LP_PANEL_W + LP_PANEL_WIDE_SHIFT : LP_PANEL_W) - 8) / 0x28;
  lp_grid_layout(count, 3, &cols, &spacing);
  for (int k = count - 1; k >= 0; --k) {
    int cx = px + (int)((float)(k % cols) * spacing + 8.0f);
    int cy = LP_PANEL_Y + (k / cols) * 0x2A + 4;
    if (x >= cx && x < cx + 0x28 && y >= cy && y < cy + 0x28)
      return k;
  }
  return -1;
}

int dc_live_play_pick_panel_host(const ps2_live_world_t *w, int wide, int x,
                                  int y, ps2_object_t **out) {
  int index;
  if (w == NULL || out == NULL || (wide != 0 && wide != 1))
    return -1;
  *out = NULL;
  index = lp_panel_index_hit(w, wide, x, y);
  if (index < 0)
    return 0;
  *out = ps2_func_332E60(&w->registry, w->selected_ids[index]);
  return *out != NULL ? 1 : 0;
}

int dc_live_play_select_panel(ps2_live_world_t *w, int wide, int x, int y,
                               int append) {
  ps2_object_t *object;
  int hit = dc_live_play_pick_panel_host(w, wide, x, y, &object);
  if (hit <= 0)
    return hit;
  ps2_live_world_select(w, object, append);
  return 1;
}

/* 2ECFC0 multi-selection grid. */
static void lp_panel_selection_grid(const lp_panel_t *p) {
  const ps2_live_world_t *w = p->w;
  int count = w->selected_count < 40 ? w->selected_count : 40;
  int cols = (p->pw - 8) / 0x28, k, d;
  float spacing;
  lp_grid_layout(count, 3, &cols, &spacing);
  for (k = 0; k < count; ++k) {
    const ps2_object_t *o = ps2_func_332E60(&w->registry, w->selected_ids[k]);
    const lp_img_t *icon;
    int x = (int)((float)(k % cols) * spacing + 8.0f), y = (k / cols) * 0x2A + 4;
    if (o == NULL || o->master == NULL)
      continue;
    icon = lp_object_icon(p->cache, o->master,
                          team_base_for_player(lp_owner_index(w, o)), &d);
    lp_panel_cell(p, x, y, 0x28, 0x28,
                  icon, d, k);
    lp_panel_hp_line(p, x, y, o);
  }
}

/* 2ED470 garrison grid (wide only): own garrisoned units placed from the
 * last cell backwards from x 0x89; one row while the building produces. */
static int lp_panel_garrison_grid(const lp_panel_t *p, const ps2_object_t *o,
                                  int producing) {
  const ps2_live_world_t *w = p->w;
  const ps2_object_player_t *me = &w->players[w->active_player];
  int count = lp_garrison_count(o), cols = p->pw < 0x136 ? 4 : 6;
  int rows = 3, cap = 0x28, skip = 0, n = ps2_func_268530(o), i, col, row;
  int drawn = 0, d;
  float spacing;
  if (o->owner != me) {
    count = 0;
    for (i = 0; i < n; ++i) {
      const ps2_object_t *c = ps2_func_268590(o, i);
      if (c != NULL && c->owner == me)
        ++count;
    }
  }
  if (count < 1)
    return 0;
  if (producing) {
    rows = 1;
    cap = 0x13;
  }
  if (count > cap) {
    skip = count - cap;
    count = cap;
  }
  lp_grid_layout(count, rows, &cols, &spacing);
  if (cols < count) {
    row = (count - 1) / cols;
    col = (count - 1) % cols;
  } else {
    row = 0;
    col = count - 1;
  }
  for (i = 0; i < n && drawn < cap; ++i) {
    const ps2_object_t *c;
    const lp_img_t *icon;
    int x, y;
    if (skip > 0) {
      --skip;
      continue;
    }
    c = ps2_func_268590(o, i);
    if (c == NULL || c->master == NULL ||
        (o->owner != me && c->owner != me) ||
        (c->master->type == GENIE_UNIT_CREATABLE && c->f118 != 0))
      continue;
    x = (int)((float)col * spacing + 137.0f);
    y = row * 0x2A + 4;
    icon = lp_object_icon(p->cache, c->master,
                          team_base_for_player(lp_owner_index(w, c)), &d);
    lp_panel_cell(p, x, y, 0x28, 0x28, icon, d, drawn);
    lp_panel_hp_line(p, x, y, c);
    if (col == 0) {
      --row;
      col = cols;
    }
    --col;
    ++drawn;
  }
  return 1;
}

/* Owner block of 2E9630: civilization (TRIBE string 10230 + civ), player
 * name and, for other players, Ally / red Neutral / red Enemy. */
static void lp_panel_owner(const lp_panel_t *p, const ps2_object_t *o) {
  const ps2_live_world_t *w = p->w;
  const ps2_object_player_t *me = &w->players[w->active_player];
  int owner = lp_owner_index(w, o);
  char text[96];
  lp_panel_text(p, 1, p->px + 0xC1, p->py + 0x22, p->pw - 0xC1, 0,
                ps2_ui_string(0x27F6u + (unsigned)lp_player_civ_of(w, owner)),
                PS2_ALIGN_LEFT, 0);
  lp_player_name(w, owner, text, sizeof text);
  lp_panel_text(p, 1, p->px + 0xC1, p->py + 0x36, p->pw - 0xC1, 0, text,
                PS2_ALIGN_LEFT, 0);
  if (o->owner == me)
    return;
  if (ps2_func_202B90(me, o->owner->number) > 0) {
    lp_panel_text(p, 1, p->px + 0xC1, p->py + 0x4A, p->pw - 0xC1, 0,
                  ps2_ui_string(0x267D), PS2_ALIGN_LEFT, 0);
    return;
  }
  snprintf(text, sizeof text, "%s",
           ps2_ui_string(ps2_func_205920(me, o->owner->number) == 1 ? 0x267E
                                                                     : 0x267F));
  lp_panel_text(p, 1, p->px + 0xC0, p->py + 0x4B, p->pw - 0xC0, 0, text,
                PS2_ALIGN_LEFT, 0);
  lp_panel_text(p, 1, p->px + 0xC1, p->py + 0x4A, p->pw - 0xC1, 0, text,
                PS2_ALIGN_LEFT, 0x5050FFu);
}

/* 2E9630 unit rows (kinds 3, 9 and 4..7). */
static int lp_panel_unit_rows(const lp_panel_t *p, const ps2_object_t *o) {
  const ps2_object_master_t *m = o->master;
  const genie_unit_t *gd = m->genie_def;
  int row = 0, kind = m->f77, icon, melee, pierce;
  if (kind == 3 || kind == 4 || kind == 7) {
    lp_panel_row(p, row++, 7, 1, m->native_attributes ? m->f11E : (gd != NULL ? gd->displayed_attack : 0),
                 lp_stat_attack(m), 0, 0);
  }
  melee = lp_stat_melee(m);
  pierce = lp_stat_pierce(m);
  if (melee > 0 || pierce > 0 || kind == 4 || kind == 6 || kind == 7)
    lp_panel_row(p, row++, 8, 4, m->native_attributes ? m->f11C : (gd != NULL ? gd->displayed_melee_armour : 0),
                 melee, m->native_attributes ? m->f142 : (gd != NULL ? gd->displayed_pierce_armour : 0), pierce);
  if ((kind == 4 || kind == 6 || kind == 7) && m->unit_class != 0x35 &&
      m->fF8 > 0.99f)
    lp_panel_row(p, row++, 6, 1,
                 m->native_attributes ? (int)m->f120 : (gd != NULL ? (int)gd->displayed_range : 0), (int)m->fF8, 0, 0);
  if (kind == 6 || m->unit_class == 0x35)
    lp_panel_row(p, row++, 9, 3, (int)(o->carried_amount + 0.5f), 0, 0, 0);
  if (o->owner != &p->w->players[p->w->active_player])
    return row;
  if (kind == 7) {
    lp_panel_row(p, row, 4, 2, lp_garrison_count(o), m->f01, 0, 0);
    return row;
  }
  if (kind == 9) {
    lp_panel_row(p, row, 2, 0,
                 o->carried_resource == 0x11 || o->carried_resource == 0
                     ? (int)(o->carried_amount + 0.5f)
                     : 0,
                 0, 0, 0);
  } else if (kind == 5) {
    icon = o->carried_amount > 0.0f ? 3
                                    : lp_resource_icon(o->carried_resource, 0);
    lp_panel_row(p, row, icon, 0, (int)(o->carried_amount + 0.5f), 0, 0, 0);
  } else if ((int)(o->carried_amount + 0.5f) > 0) {
    lp_panel_row(p, row, lp_resource_icon(o->carried_resource, 1), 0,
                 (int)(o->carried_amount + 0.5f), 0, 0, 0);
  }
  return row;
}

/* 2E9630 resource object rows (kind 1); class 0x28 lists obj+0x100. */
static void lp_panel_resource_rows(const lp_panel_t *p,
                                   const ps2_object_t *o) {
  static const int icons[5] = {1, 0, 1, 3, 2};
  int row = 0, i, icon = -1;
  if (o->master->unit_class == 0x28) {
    for (i = 0; i < 6; ++i) {
      if (o->f100[i] <= 0)
        continue;
      if (i < 5)
        icon = icons[i];
      lp_panel_row(p, row++, icon, 0, o->f100[i], 0, 0, 0);
    }
    return;
  }
  lp_panel_row(p, 0, lp_resource_icon(o->carried_resource, 0), 0,
               (int)(o->carried_amount + 0.5f), 0, 0, 0);
}

/* 2E9630 building rows (kinds 2, 10, 8), including the construction
 * variant of an own unfinished building. */
static void lp_panel_building_rows(const lp_panel_t *p, const ps2_object_t *o,
                                   int producing) {
  const ps2_live_world_t *w = p->w;
  const ps2_object_master_t *m = o->master;
  const genie_unit_t *gd = m->genie_def;
  int own = o->owner == &w->players[w->active_player];
  int row = 0, id = m->id;
  if (m->type == GENIE_UNIT_BUILDING) {
    if (own && !producing && o->state == 0)
      lp_panel_construction(
          p, o,
          m->build_time != 0
              ? (int)(o->construction / (float)m->build_time * 100.0f)
              : 100);
    if (own && o->state != 0 && m->f01 != 0)
      lp_panel_row(p, row++, 4, 2, lp_garrison_count(o), m->f01, 0, 0);
    if (o->state != 0) {
      int attack = lp_stat_attack(m);
      if (attack > 0) {
        float f = m->f148 < o->f120 ? o->f120 : m->f148;
        int arrows = (int)f;
        if (m->native_attributes && arrows > m->f145)
          arrows = m->f145;
        else if (!m->native_attributes && gd != NULL && arrows > gd->max_projectiles)
          arrows = gd->max_projectiles;
        if (arrows > 0)
          --arrows;
        lp_panel_row(p, row++, 7, 5, m->native_attributes ? m->f11E : (gd != NULL ? gd->displayed_attack : 0),
                     attack, arrows, 0);
      }
      if ((int)m->fF8 > 0)
        lp_panel_row(p, row++, 6, 1,
                     m->native_attributes ? (int)m->f120 : (gd != NULL ? (int)gd->displayed_range : 0), (int)m->fF8, 0,
                     0);
      if (id == 0x32 || id == 199) {
        const ps2_action_state_t *act = ps2_func_139860(o->fCC);
        if (act != NULL) {
          float timer;
          memcpy(&timer, &act->f2C, sizeof timer);
          lp_panel_row(p, row++, 2, 0,
                       (int)(o->carried_amount + timer + 0.5f), 0, 0, 0);
        }
      }
    }
  }
  if (o->state != 2)
    return;
  if (own && !producing && id != 0x2D && id != 0x32 && id != 199 &&
      o->carried_resource != -1 && (int)o->carried_amount > 0) {
    int icon = lp_resource_icon(o->carried_resource, 0);
    if (icon != -1)
      lp_panel_row(p, row++, icon, 0, (int)(o->carried_amount + 0.5f), 0, 0,
                   0);
  }
  if (!own && (id == 0x2D || id == 0x54))
    lp_panel_row(p, row, 3, 0, lp_trade_value(w, o), 0, 0, 0);
}

/* 2E9630 object info window: portrait, hit points, name, production or
 * construction, owner block (wide), garrison grid (wide) and stat rows; a
 * multiple selection only draws the 2ECFC0 grid. */
static int lp_draw_object_panel(const ps2_live_world_t *w, lp_cache_t *cache,
                                 const ps2_object_t *o, uint16_t *fb,
                                 int stride, int fb_w, int fb_h, int wide,
                                 int pressed_cell) {
  lp_panel_t p = {w,        cache,     fb,
                  stride,   fb_w,      fb_h,
                  wide ? LP_PANEL_X - LP_PANEL_WIDE_SHIFT : LP_PANEL_X,
                  LP_PANEL_Y,
                  wide ? LP_PANEL_W + LP_PANEL_WIDE_SHIFT : LP_PANEL_W,
                  !wide,    pressed_cell};
  const ps2_object_master_t *m = o->master;
  const ps2_object_player_t *me = &w->players[w->active_player];
  const int px = p.px, py = p.py;
  uint8_t team = team_base_for_player(lp_owner_index(w, o));
  const lp_img_t *frame;
  int hp = (int)o->hitpoints, max = m->hitpoints;
  int producing = 0, pct = 0, garrison = 0, unbuilt, researching = 0;
  int16_t tech = -1;
  char text[32];

  if (w->selected_count > 1) {
    lp_panel_selection_grid(&p);
    return 0;
  }
  if (m->type == GENIE_UNIT_BUILDING && o->owner == me) {
    if (o->f12C != NULL) {
      researching = ps2_live_world_research_progress(w, o, &tech, &pct);
      if (researching < 0) {
        lp_render_error("research panel failed: object %ld master %d\n",
                         (long)o->id, m->id);
        return -1;
      }
    }
    producing = researching ||
                (ps2_live_world_building_progress(o, NULL, &pct, NULL) > 0 &&
                 lp_queue_slot(o, 0) != -1);
  }
  unbuilt = m->type == GENIE_UNIT_BUILDING && !producing && o->state == 0;
  if (researching) {
    ps2_live_cmd_t command;
    const lp_img_t *icon;
    if (ps2_live_world_technology_command(w, o->owner->number, tech,
                                         &command) < 0)
      return -1;
    icon = lp_aimg_get(cache, LP_SLP_RESEARCH_ICONS, command.icon, 0);
    if (command.icon >= 0 && icon == NULL) {
      lp_render_error("native research icon unavailable: tech %d icon %d\n",
                       tech, command.icon);
      return -1;
    }
    if (wide) {
      char label[128];
      lp_panel_cell(&p, 0x89, 0x2E, 0x28, 0x28, icon, 1, -1);
      lp_panel_progress(&p, pct);
      snprintf(label, sizeof label, "%s - %d%%", ps2_ui_string(0x5078), pct);
      lp_panel_text(&p, 4, px + 0xB8, py + 0x2A, p.pw - 0xB8, 0,
                    label, PS2_ALIGN_LEFT, 0);
      lp_panel_text(&p, 4, px + 0xB8, py + 0x3C, p.pw - 0xB8, 0,
                    command.label, PS2_ALIGN_LEFT, 0);
    } else {
      lp_panel_picture(&p, 0x89, 0x19, icon);
      snprintf(text, sizeof text, "%d%%", pct);
      lp_panel_text(&p, 3, px + 0x82, py + 0x2D, 0x2B, 0x17,
                    text, PS2_ALIGN_RIGHT, 0xFFFFFFu);
    }
  } else if (producing) {
    if (wide)
      lp_panel_queue_wide(&p, o, team, pct, lp_garrison_count(o) > 0);
    else
      lp_panel_queue_narrow(&p, o, team, pct);
  }
  if (lp_garrison_count(o) > 0 && m->id != 0x1C0 && m->id != 0x222)
    garrison = wide ? lp_panel_garrison_grid(&p, o, producing) : 1;

  if (m->f44 == -1) {
    fill_rect_565(fb, stride, fb_w, fb_h, px + 0xC, py + 0x1A, 0x24, 0x24,
                  cache->lut[0]);
  } else {
    int k = m->f77 == 2 || m->f77 == 10;
    const lp_img_t *im =
        k ? lp_aimg_get(cache, LP_SLP_BUILDING_ICONS, m->f44 + m->f170, team)
          : lp_aimg_get(cache, LP_SLP_UNIT_ICONS, m->f44, team);
    lp_draw_cell(cache, im, fb, stride, fb_w, fb_h, px + 0xB + k,
                 py + 0x19 + k, 0x24, 0x24, 1);
  }
  frame = lp_aimg_get(cache, LP_SLP_PORTRAIT_FRAME, 0, 0);
  lp_blit_clipped(cache, frame, fb, stride, fb_w, fb_h, px + 9, py + 0x17, 0,
                  0, fb_w - 1, fb_h - 1);
  if (!(m->f92 & 2) && hp >= 1 && max >= 1) {
    int full = hp == max;
    fill_rect_565(fb, stride, fb_w, fb_h, px + 0x36, py + 0x21, 0x2A, 4,
                  cache->lut[full ? 0xF1 : 0x24]);
    if (!full)
      fill_rect_565(fb, stride, fb_w, fb_h, px + 0x36, py + 0x21,
                    2 + hp * 40 / max, 4, cache->lut[0xF1]);
  }
  if (garrison && wide)
    lp_panel_text(&p, 1, px + 8, py + 4, 0x88 - (px + 8), 0x14,
                  lp_unit_name(m->genie_def), PS2_ALIGN_LEFT, 0);
  else
    lp_panel_text(&p, 1, px + 8, py + 4, 0x100, 0, lp_unit_name(m->genie_def),
                  PS2_ALIGN_LEFT, 0);
  if (wide && o->owner != NULL && o->owner->number != 0 && !garrison &&
      !(o->owner == me && (producing || unbuilt)))
    lp_panel_owner(&p, o);
  if (hp > 0) {
    snprintf(text, sizeof text, "%d/%d", hp, (int)m->hitpoints);
    lp_panel_text(&p, 3, px + 0x32, py + 0x2A, 0x80, 0, text, PS2_ALIGN_LEFT,
                  0);
  }
  if (m->f77 == 3 || m->f77 == 9 || (m->f77 >= 4 && m->f77 <= 7))
    lp_panel_unit_rows(&p, o);
  else if (m->f77 == 1)
    lp_panel_resource_rows(&p, o);
  else if (m->f77 == 2 || m->f77 == 10 || m->f77 == 8)
    lp_panel_building_rows(&p, o, producing);
  return 0;
}

#ifdef _arch_dreamcast
/* 2F5F60: shifts the slots right and puts the new picture first for 40 s. */
static void lp_alert_push(lp_ui_state_t *ui, int picture, int frame,
                          int player, uint64_t now_ms) {
  int i;
  if (ui->alert_count < 5)
    ++ui->alert_count;
  for (i = 4; i > 0; --i)
    ui->alert[i] = ui->alert[i - 1];
  ui->alert[0].used = 1;
  ui->alert[0].picture = picture;
  ui->alert[0].frame = frame;
  ui->alert[0].player = player;
  ui->alert[0].expire_ms = now_ms + 40000u;
}

/* 2F60F0: clears expired slots; the window hides once none remain. */
static void lp_alert_expire(lp_ui_state_t *ui, uint64_t now_ms) {
  int i;
  if (ui->alert_count == 0)
    return;
  for (i = 0; i < 5; ++i) {
    if (ui->alert[i].used && ui->alert[i].expire_ms <= now_ms) {
      memset(&ui->alert[i], 0, sizeof ui->alert[i]);
      ui->alert[i].player = -1;
      if (ui->alert_count != 0)
        --ui->alert_count;
    }
  }
}

#endif

/* 2F5E10 at window (0x1B3, 0x0C): 0x1D square cells every 0x1E pixels.
 * Only the 252D40 attack picture (0xDBA6, the 2F57F0 slot +0x12C) has a
 * producer in the port; it is drawn with the tint player's colour. */
static void render_alert_window(lp_cache_t *cache, const lp_ui_state_t *ui,
                                uint16_t *fb, int stride, int fb_w, int fb_h) {
  int i;
  if (ui == NULL || ui->alert_count == 0)
    return;
  for (i = 0; i < 5; ++i) {
    const lp_img_t *im;
    if (!ui->alert[i].used || ui->alert[i].picture != -1)
      continue;
    im = lp_aimg_get(cache, LP_SLP_ALERTS, ui->alert[i].frame,
                     ui->alert[i].player >= 0
                         ? team_base_for_player(ui->alert[i].player)
                         : DRS_TEAM_BLUE);
    if (im != NULL)
      lp_blit_img(cache, im, fb, stride, fb_w, fb_h, 0, 0,
                  im->w < 0x1D ? im->w : 0x1D, im->h < 0x1D ? im->h : 0x1D,
                  LP_ALERT_X + i * 0x1E, LP_ALERT_Y);
  }
}

static int render_hud_layer(const ps2_live_world_t *w, lp_cache_t *cache,
                             float cam_x, float cam_y, uint16_t *fb,
                             int stride, int fb_w, int fb_h,
                             const lp_ui_state_t *ui) {
  ps2_surface_t surf = {fb, stride, fb_w, fb_h};
  const ps2_object_player_t *pl = &w->players[w->active_player];
  ps2_live_cmd_t cmds[LP_MAX_CMDS];
  const ps2_object_t *selected = NULL;
  const lp_img_t *top, *bottom, *panel;
  const int wide = ui != NULL && ui->panel_wide;
  dc_live_commands_t navigation = {0};
  if (ui != NULL)
    navigation = ui->commands;
  /* Wide state: the command grid at -0xD3 + 0x17 is off screen. */
  int ncmds = wide ? 0 : dc_live_commands_list(w, &navigation, cmds);
  if (ncmds < 0) {
    lp_render_error("HUD command list failed\n");
    return -1;
  }
  int icons = lp_commands_use_icons(w, cmds, ncmds);
  int civ = lp_player_civ(w);
  int i, fh = ps2_ui_font_height(1);
  uint16_t fg = rgb_to_565(255, 255, 255);
  uint16_t focus = rgb_to_565(255, 255, 0);
  uint16_t shade = rgb_to_565(0, 0, 0);
  /* Text slots of the resource bar art: wood, food, gold, stone, population. */
  static const int slot_x[5] = {45, 125, 204, 284, 358};
  char text[96];

  top = lp_img_get(cache, LP_IMG_TOP, LP_SLP_HUD_TOP + civ, 0);
  bottom = lp_img_get(cache, LP_IMG_BOTTOM, LP_SLP_HUD_BOTTOM + civ, 0);
  panel = lp_img_get(cache, LP_IMG_MINIMAP, LP_SLP_HUD_BOTTOM + civ, 1);
  if (top != NULL)
    lp_blit_img(cache, top, fb, stride, fb_w, fb_h, 0, 0, top->w, top->h, 0,
                LP_HUD_TOP_Y);
  /* Widget 0x17A8 draws frame 0 at x = game+0x17A6 (0 or -0xD3); in the
   * narrow state 0x17AC (253DC0) covers 0x134..0x194 with its source
   * columns 0x207..0x267; 0x17B0 (frame 1) starts at 0x194. */
  if (bottom != NULL && wide) {
    lp_blit_img(cache, bottom, fb, stride, fb_w, fb_h, LP_PANEL_WIDE_SHIFT, 0,
                LP_MM_PANEL_X, bottom->h, 0, LP_CLIP_BOTTOM);
  } else if (bottom != NULL) {
    lp_blit_img(cache, bottom, fb, stride, fb_w, fb_h, 0, 0, 0x134, bottom->h,
                0, LP_CLIP_BOTTOM);
    lp_blit_img(cache, bottom, fb, stride, fb_w, fb_h, 0x207, 0,
                LP_MM_PANEL_X - 0x134, bottom->h, 0x134, LP_CLIP_BOTTOM);
  }
  if (panel != NULL)
    lp_blit_img(cache, panel, fb, stride, fb_w, fb_h, 0, 0, panel->w, panel->h,
                LP_MM_PANEL_X, LP_CLIP_BOTTOM);
  if (render_minimap(w, cache, cam_x, cam_y, fb, stride, fb_w, fb_h) < 0) {
    lp_render_error("minimap rendering failed\n");
    return -1;
  }
  render_alert_window(cache, ui, fb, stride, fb_w, fb_h);
  for (i = 0; i < LP_HUD_BTN_COUNT; ++i) {
    const lp_img_t *b =
        lp_hud_btn[i].id == LP_HB_SWITCH_PANEL
            ? lp_aimg_get(cache, LP_SLP_HUD_MM_BTNS, wide ? 0 : 2, 0)
            : lp_ximg_get(cache, LP_XIMG_HUD + i);
    if (b != NULL)
      lp_blit_img(cache, b, fb, stride, fb_w, fb_h, 0, 0, b->w, b->h,
                  lp_hud_btn[i].x, lp_hud_btn[i].y);
  }

  for (i = 0; i < 5; ++i) {
    int value;
    switch (i) {
    case 0:
      value = (int)pl->resources[1];
      break;
    case 1:
      value = (int)pl->resources[0];
      break;
    case 2:
      value = (int)pl->resources[3];
      break;
    case 3:
      value = (int)pl->resources[2];
      break;
    default:
      value = (int)pl->resources[11];
      break;
    }
    if (i == 4)
      snprintf(text, sizeof text, "%d/%d",
               ps2_live_world_population(w, w->active_player),
               (int)pl->resources[32]);
    else
      snprintf(text, sizeof text, "%d", value);
    ps2_ui_draw_text(&surf, 1, slot_x[i] + 5,
                     LP_HUD_TOP_Y + 33 + (17 - fh) / 2, text, fg,
                     shade);
  }
  /* 248740: current age (resource 6) as string 0x1069..0x106C in the label
   * 0x113C at (0x1BC, 0x12) 0x80 x 0x14, colour 0xFFFFFF (2486xx). */
  {
    int age = (int)pl->resources[6];
    if (age >= 0 && age <= 3)
      ps2_ui_draw_text_box(&surf, 1, 0x1BC, 0x12 + (0x14 - fh) / 2, 0x80, fh,
                           ps2_ui_string(0x1069u + (unsigned)age),
                           PS2_ALIGN_CENTER, 0, 0, fg, shade);
  }

  if (w->selected_count > 0)
    selected = ps2_func_332E60(&w->registry, w->selected_ids[0]);

  for (i = 0; i < ncmds; ++i) {
    const ps2_live_cmd_t *c = &cmds[i];
    int x, y, cw, ch;
    int pressed = lp_command_pressed(ui, i, ncmds);
    uint16_t col = pressed ? focus : fg;
    char name[48];
    lp_command_rect(i, icons, &x, &y, &cw, &ch);
    if (icons) {
      /* 2E7800: background 0xC63F frame 0x24 (+1 while held) drawn at -0xE
       * clipped to the button, then at +0 clipped to its first 0x26 pixels;
       * the picture at +2 (+3 held) inside the bevel. No focus outline. */
      const lp_img_t *bg = lp_aimg_get(cache, LP_SLP_CMD_BUTTON,
                                       LP_CMD_BUTTON_FRAME + pressed, 0);
      const lp_img_t *ic = c->kind == PS2_LIVE_CMD_TECH
          ? lp_aimg_get(cache, LP_SLP_RESEARCH_ICONS, c->icon, 0)
          : lp_icon_get(cache, lp_command_icon(w, c),
                         team_base_for_player(w->active_player));
      if (bg == NULL || ic == NULL) {
        lp_render_error("native command artwork unavailable\n");
        return -1;
      }
      int d = pressed ? 3 : 2;
      lp_blit_clipped(cache, bg, fb, stride, fb_w, fb_h, x - 0xE, y - 0xE, x,
                      y, x + cw - 1, y + ch - 1);
      lp_blit_clipped(cache, bg, fb, stride, fb_w, fb_h, x, y, x, y, x + 0x25,
                      y + 0x25);
      lp_blit_clipped(cache, ic, fb, stride, fb_w, fb_h, x + d, y + d, x + d,
                      y + d, x + 0x25, y + (pressed ? 0x24 : 0x25));
      continue;
    }
    snprintf(name, sizeof name, "%s", lp_command_name(w, c));
    while (name[0] != '\0' && ps2_ui_text_width(1, name) > LP_CMD_W - 10)
      name[strlen(name) - 1] = '\0';
    ps2_ui_draw_text(&surf, 1, x + 5, y + (ch - fh) / 2, name, col, shade);
  }

  if (!wide && navigation.total > LP_MAX_CMDS) {
    int pages = (navigation.total + LP_MAX_CMDS - 1) / LP_MAX_CMDS;
    int label_x, label_y, label_w, label_h;
    for (i = 0; i < 2; ++i) {
      int x, y, cw, ch;
      int enabled = i ? navigation.page + 1 < pages : navigation.page > 0;
      int hit = i ? DC_LIVE_COMMAND_NEXT : DC_LIVE_COMMAND_PREVIOUS;
      int pressed = enabled && ui != NULL && ui->cmd_pressed == hit;
      const lp_img_t *bg = lp_aimg_get(cache, LP_SLP_CMD_BUTTON,
                                       LP_CMD_BUTTON_FRAME + pressed, 0);
      lp_command_page_rect(i, icons, &x, &y, &cw, &ch);
      if (bg == NULL) {
        lp_render_error("command navigation artwork unavailable\n");
        return -1;
      }
      lp_blit_clipped(cache, bg, fb, stride, fb_w, fb_h, x, y,
                      x, y, x + cw - 1, y + ch - 1);
      ps2_ui_draw_text_box(&surf, 1, x, y + (ch - fh) / 2, cw, fh,
                           i ? ">" : "<", PS2_ALIGN_CENTER, 0, 0,
                           enabled ? fg : rgb_to_565(128, 128, 128), shade);
    }
    if (icons) {
      label_x = LP_CMD_X + LP_ICON_CELL;
      label_y = LP_CMD_Y + LP_ICON_CELL;
      label_w = LP_ICON_CELL * 2;
      label_h = LP_ICON_CELL;
    } else {
      label_x = LP_CMD_X + LP_ICON_CELL;
      label_y = LP_CMD_Y + LP_MAX_CMDS * LP_CMD_STEP;
      label_w = LP_CMD_W - LP_ICON_CELL * 2;
      label_h = 22;
    }
    snprintf(text, sizeof text, "%d/%d", navigation.page + 1, pages);
    ps2_ui_draw_text_box(&surf, 1, label_x, label_y + (label_h - fh) / 2,
                         label_w, fh, text, PS2_ALIGN_CENTER, 0, 0, fg, shade);
  }

  if (ui != NULL && ui->warn_frames > 0) {
    ps2_ui_draw_text_box(&surf, 1, LP_INFO_X, LP_INFO_Y, LP_INFO_W, LP_INFO_H,
                         ps2_ui_string(3094), PS2_ALIGN_LEFT, 0, 1, fg, shade);
  } else if (selected != NULL && selected->master != NULL &&
             selected->master->genie_def != NULL) {
    if (lp_draw_object_panel(w, cache, selected, fb, stride, fb_w, fb_h, wide,
                             ui != NULL ? ui->panel_pressed : -1) < 0)
      return -1;
  } else if (w->chat_text[0] != '\0') {
    ps2_ui_draw_text_box(&surf, 1, LP_INFO_X, LP_INFO_Y, LP_INFO_W, LP_INFO_H,
                         w->chat_text, PS2_ALIGN_LEFT, 0, 1, fg, shade);
  }

  if (ui != NULL && ui->drag_active) {
    int x0 = ui->drag_x0 < ui->drag_x1 ? ui->drag_x0 : ui->drag_x1;
    int y0 = ui->drag_y0 < ui->drag_y1 ? ui->drag_y0 : ui->drag_y1;
    int rw = abs(ui->drag_x1 - ui->drag_x0);
    int rh = abs(ui->drag_y1 - ui->drag_y0);
    if (rw > 10 || rh > 10)
      draw_rect_outline(fb, stride, fb_w, fb_h, x0, y0, rw + 1, rh + 1, 0xFFFFu);
  }

  if (ui != NULL && ui->show_building_counts) {
    /* 207DB0/207DE0/207E40, formatted by the game update at 2444E0.
     * 253A40 + 219040: single-player rect (24,0,250,24), font 0, top/left. */
    int total = ps2_func_207DB0(pl);
    int towns = pl->counts_a.by_id[109], gates = pl->counts_a.by_class[39];
    const char *format = ps2_ui_string(0xDAC3);
    char counts[64];
    int length;
    if (*format == '\0' || ps2_ui_font_height(0) <= 0) {
      lp_render_error("original building count label/font unavailable\n");
      return -1;
    }
    length = snprintf(counts, sizeof counts, format, total > 200 ? 200 : total,
                       towns > 5 ? 5 : towns, gates > 10 ? 10 : gates);
    if (length < 0 || (size_t)length >= sizeof counts) {
      lp_render_error("original building count label exceeds its buffer\n");
      return -1;
    }
    if (fb_w > 24) {
      ps2_surface_t label = {fb + 24, stride,
          fb_w - 24 < 250 ? fb_w - 24 : 250, fb_h < 24 ? fb_h : 24};
      ps2_ui_draw_native_text_box(&label, 0, 0, 0, 250, 24, counts,
                                  PS2_ALIGN_LEFT, 0xFFFFFFu);
    }
  }
  if (w->outcome != 0) {
    /* 2FC780 message panel at (0xB9,0x74,0x1C7,0x74), no buttons. */
    ps2_surface_t surf = {fb, stride, fb_w, fb_h};
    ps2_ui_draw_text_box(&surf, 2, 0xB9, 0x74, 0x1C7, 0x74,
                         ps2_ui_string(w->outcome > 0 ? 9004 : 9005),
                         PS2_ALIGN_CENTER, 0, 1, rgb_to_565(255, 255, 255),
                         rgb_to_565(0, 0, 0));
  } else if (ui != NULL && ui->menu.dialog == DC_LIVE_DIALOG_MENU) {
    render_popup(cache, fb, stride, fb_w, fb_h, DC_LIVE_DIALOG_MENU, ui->menu.selected,
                 NULL, NULL);
  } else if (ui != NULL && ui->menu.dialog == DC_LIVE_DIALOG_QUIT) {
    render_popup(cache, fb, stride, fb_w, fb_h, DC_LIVE_DIALOG_QUIT, ui->menu.selected,
                 ps2_ui_string(4115), ps2_ui_string(3101));
  } else if (ui != NULL && ui->menu.dialog == DC_LIVE_DIALOG_RESTART) {
    render_popup(cache, fb, stride, fb_w, fb_h, DC_LIVE_DIALOG_RESTART,
                 ui->menu.selected, ps2_ui_string(9279), ps2_ui_string(3102));
  } else if (ui != NULL && ui->menu.dialog == DC_LIVE_DIALOG_MESSAGES) {
    render_message_log(cache, w, fb, stride, fb_w, fb_h,
                        ui->menu.message_scroll);
  } else if (ui != NULL && ui->menu.dialog == DC_LIVE_DIALOG_OPTIONS) {
    render_config_dialog(cache, &ui->menu, fb, stride, fb_w, fb_h);
  } else if (ui != NULL && ui->menu.dialog == DC_LIVE_DIALOG_MEMORY) {
    render_memory_dialog(cache, &ui->menu, fb, stride, fb_w, fb_h);
  } else if (ui != NULL && ui->menu.dialog == DC_LIVE_DIALOG_DIPLOMACY) {
    render_diplomacy_dialog(cache, w, &ui->menu, fb, stride, fb_w, fb_h);
  } else if (ui != NULL && ui->menu.dialog == DC_LIVE_DIALOG_TIME) {
    render_time_dialog(cache, fb, stride, fb_w, fb_h, ui->menu.playtime_ms);
  } else if (ui != NULL && ui->menu.dialog == DC_LIVE_DIALOG_GROUPING) {
    render_grouping_dialog(cache, &ui->menu, fb, stride, fb_w, fb_h);
  } else if (ui != NULL && ui->menu.dialog == DC_LIVE_DIALOG_SHORTCUTS) {
    render_shortcut_dialog(cache, &ui->menu, fb, stride, fb_w, fb_h);
  } else if (ui != NULL && ui->menu.dialog == DC_LIVE_DIALOG_OBJECTIVES) {
    render_objectives(cache, w, fb, stride, fb_w, fb_h);
  }
  return 0;
}

static int compose_frame(const ps2_live_world_t *w, lp_cache_t *cache,
                         float cam_x, float cam_y, uint16_t *fb, int stride,
                         int fb_w, int fb_h, const lp_ui_state_t *ui) {
  lp_render_diagnostic[0] = '\0';
  if (w->outcome == 0 && ui != NULL && ui->menu.dialog != DC_LIVE_DIALOG_NONE) {
    if (lp_prepare_dialog_art(cache, (int)ui->menu.dialog) < 0)
      return -1;
  } else
    lp_keep_dialog_background(cache, -1);
  render_terrain_layer(w, cache, cam_x, cam_y, fb, stride, fb_w, fb_h);
  if (render_objects_layer(w, cache, cam_x, cam_y, fb, stride, fb_w, fb_h) < 0) {
    lp_render_error("object/effect rendering failed\n");
    return -1;
  }
  if (ui != NULL && ui->build_master_id >= 0 && w->outcome == 0 &&
      ui->menu.dialog == DC_LIVE_DIALOG_NONE) {
    dc_live_build_preview_t preview;
    int rc = dc_live_play_build_preview(w, ui->build_master_id, cam_x, cam_y,
                                         ui->cur_x, ui->cur_y, &preview);
    if (rc < 0) {
      lp_render_error("construction preview failed: master %d\n", ui->build_master_id);
      return -1;
    }
    if (rc > 0 && cache->pal_ready) {
      int bottom = fb_h < LP_CLIP_BOTTOM ? fb_h : LP_CLIP_BOTTOM;
      for (int i = 0; i < 4 && bottom > LP_CLIP_TOP; ++i) {
        int next = (i + 1) % 4;
        lp_draw_line_565(fb + LP_CLIP_TOP * stride, stride, fb_w,
                         bottom - LP_CLIP_TOP, preview.points[i][0],
                         preview.points[i][1] - LP_CLIP_TOP,
                         preview.points[next][0],
                         preview.points[next][1] - LP_CLIP_TOP,
                         cache->lut[0xFF]);
      }
    }
  }
  if (render_hud_layer(w, cache, cam_x, cam_y, fb, stride, fb_w, fb_h, ui) < 0) {
    lp_render_error("HUD rendering failed\n");
    return -1;
  }
  if (w->outcome == 0 && (ui == NULL || ui->menu.dialog == DC_LIVE_DIALOG_NONE))
    render_instruction_slots(w, fb, stride, fb_w, fb_h);
  render_cursor(cache, ui, fb, stride, fb_w, fb_h);
  return 0;
}

int dc_live_play_render_host(const ps2_live_world_t *w, const char *data_path,
                             float cam_x, float cam_y, uint16_t *fb16,
                             int fb_w, int fb_h, int stride) {
  return dc_live_play_render_menu_host(w, data_path, cam_x, cam_y, fb16,
                                       fb_w, fb_h, stride, NULL);
}

static int lp_render_host(const ps2_live_world_t *w, const char *data_path,
                           float cam_x, float cam_y, uint16_t *fb16,
                           int fb_w, int fb_h, int stride,
                           const dc_live_menu_t *menu, int16_t master_id,
                           int cursor_x, int cursor_y, int panel_wide,
                           int pressed_cell,
                           const ps2_live_alert_icon_t *alerts,
                           int alert_count, const dc_live_commands_t *commands) {
  lp_cache_t *cache;
  lp_ui_state_t ui;
  if (w == NULL || fb16 == NULL || fb_w <= 0 || fb_h <= 0 || stride < fb_w)
    return -1;
  cache = calloc(1, sizeof *cache);
  if (cache == NULL)
    return -1;
  memset(&ui, 0, sizeof ui);
  ui.cmd_pressed = -1;
  ui.panel_pressed = pressed_cell;
  ui.cur_x = cursor_x;
  ui.cur_y = cursor_y;
  ui.build_master_id = master_id;
  ui.panel_wide = panel_wide != 0;
  if (commands != NULL) {
    ui.commands = *commands;
    ui.cmd_focus_visible = 1;
  }
  if (menu != NULL) {
    ui.menu = *menu;
    ui.show_building_counts = menu->show_building_counts;
  }
  for (int i = 0; i < alert_count && i < 5; ++i) {
    ui.alert[i].used = 1;
    ui.alert[i].picture = alerts[i].picture;
    ui.alert[i].frame = alerts[i].frame;
    ui.alert[i].player = alerts[i].player;
    ++ui.alert_count;
  }
  lp_cache_init(cache, data_path);
  if (compose_frame(w, cache, cam_x, cam_y, fb16, stride, fb_w, fb_h, &ui) < 0) {
    lp_cache_free(cache);
    free(cache);
    return -1;
  }
  lp_cache_free(cache);
  free(cache);
  return 0;
}

int dc_live_play_render_menu_host(const ps2_live_world_t *w,
                                  const char *data_path, float cam_x,
                                  float cam_y, uint16_t *fb16,
                                  int fb_w, int fb_h, int stride,
                                  const dc_live_menu_t *menu) {
  return lp_render_host(w, data_path, cam_x, cam_y, fb16, fb_w, fb_h, stride,
                         menu, -1, -1, -1, 0, -1, NULL, 0, NULL);
}

int dc_live_play_render_alerts_host(const ps2_live_world_t *w,
                                    const char *data_path, float cam_x,
                                    float cam_y, uint16_t *fb16, int fb_w,
                                    int fb_h, int stride,
                                    const ps2_live_alert_icon_t *alerts,
                                    int count) {
  return lp_render_host(w, data_path, cam_x, cam_y, fb16, fb_w, fb_h, stride,
                         NULL, -1, -1, -1, 0, -1, alerts, count, NULL);
}

int dc_live_play_render_panel_host(const ps2_live_world_t *w,
                                   const char *data_path, float cam_x,
                                   float cam_y, uint16_t *fb16, int fb_w,
                                   int fb_h, int stride, int wide,
                                   int pressed_cell) {
  return lp_render_host(w, data_path, cam_x, cam_y, fb16, fb_w, fb_h, stride,
                         NULL, -1, -1, -1, wide, pressed_cell, NULL, 0, NULL);
}

int dc_live_play_render_commands_host(const ps2_live_world_t *w,
                                      const char *data_path, float cam_x,
                                      float cam_y, uint16_t *fb16, int fb_w,
                                      int fb_h, int stride,
                                      const dc_live_commands_t *view) {
  return lp_render_host(w, data_path, cam_x, cam_y, fb16, fb_w, fb_h, stride,
                         NULL, -1, -1, -1, 0, -1, NULL, 0, view);
}

int dc_live_play_render_build_host(const ps2_live_world_t *w,
                                   const char *data_path, float cam_x,
                                   float cam_y, uint16_t *fb16,
                                   int fb_w, int fb_h, int stride,
                                   int16_t master_id, int cursor_x, int cursor_y) {
  return lp_render_host(w, data_path, cam_x, cam_y, fb16, fb_w, fb_h, stride,
                         NULL, master_id, cursor_x, cursor_y, 0, -1, NULL,
                         0, NULL);
}

static void lp_slider_release(dc_live_menu_t *menu) {
  menu->slider_drag_row = -1;
  menu->slider_mode = 0;
  menu->slider_inside = 0;
  menu->slider_repeat = 0;
}

void dc_live_menu_open(dc_live_menu_t *menu, const ps2_live_world_t *world,
                       const dc_options_t *options) {
  int player;
  memset(menu, 0, sizeof *menu);
  menu->dialog = DC_LIVE_DIALOG_MENU;
  menu->options = menu->original_options = *options;
  lp_slider_release(menu);
  for (player = 1; player < (int)world->registry.player_count &&
                   menu->player_count < 4; ++player)
    if (world->session->player_civ[player] != NULL)
      menu->players[menu->player_count++] = player;
}

void dc_live_menu_open_grouping(dc_live_menu_t *menu,
                                const ps2_live_world_t *world,
                                const dc_options_t *options) {
  const ps2_object_list_t *list = &world->players[world->active_player].objects;
  dc_live_menu_open(menu, world, options);
  menu->dialog = DC_LIVE_DIALOG_GROUPING;
  menu->selected = 14;
  menu->group_mode = PS2_LIVE_GROUP_CREATE;
  for (int i = 0; i < list->count; ++i) {
    const ps2_object_t *o = list->items[i];
    if (o != NULL && o->f37 > 0 && o->f37 < 10) {
      menu->group_present[o->f37 - 1] = 1;
      menu->group_mode = PS2_LIVE_GROUP_CENTER;
    }
  }
}

void dc_live_menu_move(dc_live_menu_t *menu, int dx, int dy) {
  int row = menu->selected, count = lp_dlg_item_count(menu->dialog);
  if (row < 0 || row >= count)
    return;
  if (menu->dialog == DC_LIVE_DIALOG_GROUPING) {
    static const int up[15] = {13, 4, 5, 6, 7, 8, 9, 14, 14, 14,
                               0, 10, 11, 12, 13};
    static const int down[15] = {10, 14, 14, 14, 1, 2, 3, 4, 5, 6,
                                 11, 12, 13, 14, 10};
    static const int horizontal[4][4] = {
        {1, 2, 3, 12}, {4, 5, 6, 11}, {7, 8, 9, 10}, {13, 0, -1, -1}};
    if (dy != 0)
      menu->selected = dy < 0 ? up[row] : down[row];
    else if (dx != 0)
      for (int i = 0; i < 4; ++i)
        for (int j = 0; j < (i == 3 ? 2 : 4); ++j)
          if (horizontal[i][j] == row)
            menu->selected = horizontal[i][
                (j + (dx > 0 ? 1 : (i == 3 ? 1 : 3))) % (i == 3 ? 2 : 4)];
  } else if (menu->dialog == DC_LIVE_DIALOG_SHORTCUTS) {
    static const int up[24] = {23, 23, 23, 23, 23, 0, 1, 2, 3, 4, 5, 6,
                               7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 18, 21};
    static const int down[24] = {5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15,
                                 16, 17, 18, 19, 20, 20, 21, 22, 22,
                                 23, 23, 23, 2};
    if (dy != 0)
      menu->selected = dy < 0 ? up[row] : down[row];
    else if (dx != 0 && row < 23) {
      int start = (row / 5) * 5, n = row < 20 ? 5 : 3;
      menu->selected = start + (row - start + n + (dx > 0 ? 1 : -1)) % n;
    }
  } else if (dy != 0 && count > 1)
    menu->selected = (row + count + (dy > 0 ? 1 : -1)) % count;
}

void dc_live_menu_open_shortcuts(dc_live_menu_t *menu,
                                 const ps2_live_world_t *world,
                                 const dc_options_t *options) {
  dc_live_menu_open(menu, world, options);
  menu->dialog = DC_LIVE_DIALOG_SHORTCUTS;
  menu->selected = 23;
  for (int row = 0; row < 14; ++row)
    menu->shortcut_enabled[row] =
        ps2_live_world_find_building(world, lp_shortcut_master[row], NULL) != NULL;
  menu->shortcut_enabled[14] = world->selected_count > 0;
  menu->shortcut_enabled[18] = 1;
  fprintf(stderr, "live play: shortcut handlers 15..17 and 19..22 remain unavailable "
                  "(message review, statistics, signal, "
                  "minimap modes)\n");
}

int dc_live_menu_apply_shortcut(const dc_live_menu_t *menu,
                                ps2_live_world_t *world) {
  if (menu->selected < 0 || menu->selected > 14 ||
      !menu->shortcut_enabled[menu->selected]) {
    fprintf(stderr, "live play: unavailable shortcut %d\n", menu->selected);
    return -1;
  }
  return menu->selected == 14 ? ps2_live_world_center_selection(world)
      : ps2_live_world_goto_building(world, lp_shortcut_master[menu->selected]);
}

/* 214F90 modes 0..3: subtract/add the line (5) or page (10) step, clamp to
 * the native range and notify only when the position changes. */
static void lp_slider_step(dc_live_menu_t *menu, int row, int delta) {
  int *value = lp_option_setting(menu, row);
  int next, count = lp_slider_count(row);
  if (value == NULL)
    return;
  next = *value + delta;
  if (next < 0)
    next = 0;
  else if (next > count - 1)
    next = count - 1;
  *value = next;
}

void dc_live_menu_adjust(dc_live_menu_t *menu, int delta) {
  if (menu->dialog != DC_LIVE_DIALOG_OPTIONS ||
      !lp_option_editable(menu->selected))
    return;
  if (menu->selected == 6) {
    if (delta != 0)
      menu->options.stereo = !menu->options.stereo;
    return;
  }
  if (delta != 0)
    lp_slider_step(menu, menu->selected,
                   delta > 0 ? DC_OPTIONS_SLIDER_LINE : -DC_OPTIONS_SLIDER_LINE);
}

/* 1F6660 point tests against the 213B90/215E60 parts of a slider row. */
static int lp_slider_part_hit(const dc_live_menu_t *menu, int row, int part,
                              int x, int y) {
  int top = 153 + (row - 3) * 27, left, right;
  int thumb = lp_slider_thumb(*lp_option_setting((dc_live_menu_t *)menu, row),
                              lp_slider_count(row));
  switch (part) {
  case 1: left = 419; right = 436; break;
  case 2: left = 499; right = 516; break;
  case 3: left = thumb; right = thumb + 17; break;
  case 4: left = 436; right = thumb; break;
  case 5: left = thumb + 17; right = 499; break;
  default: return 0;
  }
  return x >= left && x < right && y >= top && y < top + 19;
}

static void lp_slider_part_step(dc_live_menu_t *menu) {
  static const int steps[6] = {0, -DC_OPTIONS_SLIDER_LINE,
                               DC_OPTIONS_SLIDER_LINE, 0,
                               -DC_OPTIONS_SLIDER_PAGE, DC_OPTIONS_SLIDER_PAGE};
  lp_slider_step(menu, menu->slider_drag_row, steps[menu->slider_mode]);
}

/* The cursor is clamped 4 px inside the screen; scroll from the screen border
 * rather than the world view edges so the bars do not block it. */
void dc_live_play_edge_scroll(int x, int y, int *dx, int *dy) {
  enum { LP_EDGE_MARGIN = 8 };
  *dx = x <= LP_EDGE_MARGIN ? -1
        : x >= DC_LIVE_SCREEN_W - 1 - LP_EDGE_MARGIN ? 1 : 0;
  *dy = y <= LP_EDGE_MARGIN ? -1
        : y >= DC_LIVE_SCREEN_H - 1 - LP_EDGE_MARGIN ? 1 : 0;
}

int dc_live_menu_drag_slider(dc_live_menu_t *menu, int x, int y,
                             int pressed, int held, uint32_t now_ms) {
  int *setting, value;
  int64_t thumb;
  if (menu->dialog != DC_LIVE_DIALOG_OPTIONS) {
    lp_slider_release(menu);
    return 0;
  }
  if (pressed) {
    lp_slider_release(menu);
    /* 2146F0 tests the arrows, thumb, then the page areas in this order. */
    static const int order[5] = {1, 2, 3, 4, 5};
    for (int row = 3; row <= 5 && menu->slider_mode == 0; ++row)
      for (int i = 0; i < 5; ++i)
        if (lp_slider_part_hit(menu, row, order[i], x, y)) {
          menu->selected = menu->slider_drag_row = row;
          menu->slider_mode = order[i];
          break;
        }
    if (menu->slider_mode == 0)
      return 0;
    if (menu->slider_mode == 3) {
      menu->slider_drag_x = x;
      menu->slider_drag_thumb = lp_slider_thumb(
          *lp_option_setting(menu, menu->slider_drag_row),
          lp_slider_count(menu->slider_drag_row));
    } else {
      menu->slider_inside = 1;
      lp_slider_part_step(menu);
    }
    menu->slider_mouse_x = x;
    menu->slider_mouse_y = y;
    menu->slider_repeat = 1;
    menu->slider_repeat_ms = now_ms;
    return 1;
  }
  setting = lp_option_setting(menu, menu->slider_drag_row);
  if (setting == NULL || menu->slider_mode == 0)
    return 0;
  if (!held) {
    /* 214EB0 also clears the pressed part and repeat state on release. */
    lp_slider_release(menu);
    return 1;
  }
  menu->selected = menu->slider_drag_row;
  if (menu->slider_mode == 3) {
    int count = lp_slider_count(menu->slider_drag_row);
    if (x == menu->slider_mouse_x)
      return 1;
    menu->slider_mouse_x = x;
    menu->slider_mouse_y = y;
    thumb = (int64_t)menu->slider_drag_thumb + x - menu->slider_drag_x;
    if (thumb < 436)
      thumb = 436;
    else if (thumb > 482)
      thumb = 482;
    /* 214900: range * (thumb - min) / travel, clamped to range - 1. */
    value = (int)((int64_t)count * (thumb - 436) / 46);
    if (value > count - 1)
      value = count - 1;
    if (value != *setting)
      *setting = value;
    return 1;
  }
  if (x != menu->slider_mouse_x || y != menu->slider_mouse_y) {
    /* 214900: leaving the pressed part stops it; re-entering steps at once
     * and resumes in the fast repeat state. */
    int inside = lp_slider_part_hit(menu, menu->slider_drag_row,
                                    menu->slider_mode, x, y);
    if (!inside && menu->slider_inside) {
      menu->slider_inside = 0;
      menu->slider_repeat = 0;
    } else if (inside && !menu->slider_inside) {
      menu->slider_inside = 1;
      menu->slider_repeat = 2;
      menu->slider_repeat_ms = now_ms;
      lp_slider_part_step(menu);
    }
    menu->slider_mouse_x = x;
    menu->slider_mouse_y = y;
  }
  /* 213FF0: 250 ms before the first repeat, then one step every 100 ms. */
  if (menu->slider_repeat == 2) {
    if (menu->slider_inside && now_ms - menu->slider_repeat_ms >= 100u) {
      menu->slider_repeat_ms = now_ms;
      if (menu->slider_mode >= 4 &&
          !lp_slider_part_hit(menu, menu->slider_drag_row, menu->slider_mode,
                              menu->slider_mouse_x, menu->slider_mouse_y)) {
        menu->slider_inside = 0;
        menu->slider_repeat = 0;
      } else
        lp_slider_part_step(menu);
    }
  } else if (menu->slider_repeat == 1 &&
             now_ms - menu->slider_repeat_ms >= 250u) {
    menu->slider_repeat = 2;
    menu->slider_repeat_ms = now_ms - 100u;
  }
  return 1;
}

void dc_live_menu_back(dc_live_menu_t *menu) {
  int row;
  lp_slider_release(menu);
  switch (menu->dialog) {
  case DC_LIVE_DIALOG_ERROR: return;
  case DC_LIVE_DIALOG_OBJECTIVES: row = LP_MENU_OBJECTIVES; break;
  case DC_LIVE_DIALOG_QUIT: row = LP_MENU_QUIT; break;
  case DC_LIVE_DIALOG_TIME: row = LP_MENU_TIME; break;
  case DC_LIVE_DIALOG_MESSAGES: row = LP_MENU_MESSAGE_LOG; break;
  case DC_LIVE_DIALOG_RESTART: row = LP_MENU_RESTART; break;
  case DC_LIVE_DIALOG_MEMORY: row = LP_MENU_MEMORY_CARD; break;
  case DC_LIVE_DIALOG_DIPLOMACY: row = LP_MENU_DIPLOMACY; break;
  case DC_LIVE_DIALOG_OPTIONS:
    menu->options = menu->original_options;
    row = LP_MENU_OPTIONS;
    break;
  default:
    menu->dialog = DC_LIVE_DIALOG_NONE;
    return;
  }
  menu->dialog = DC_LIVE_DIALOG_MENU;
  menu->selected = row;
}

int dc_live_menu_activate(dc_live_menu_t *menu) {
  lp_slider_release(menu);
  if (menu->selected < 0 ||
      menu->selected >= lp_dlg_item_count(menu->dialog)) {
    fprintf(stderr, "live play: invalid menu selection %d in dialog %d\n",
            menu->selected, menu->dialog);
    return DC_LIVE_MENU_CONTINUE;
  }
  switch (menu->dialog) {
  case DC_LIVE_DIALOG_ERROR: return DC_LIVE_MENU_ERROR_EXIT;
  case DC_LIVE_DIALOG_SHORTCUTS:
    if (menu->selected == 23)
      menu->dialog = DC_LIVE_DIALOG_NONE;
    else if (menu->selected == 18) {
      menu->show_building_counts = !menu->show_building_counts;
      menu->dialog = DC_LIVE_DIALOG_NONE;
      return DC_LIVE_MENU_BUILDING_COUNTS;
    }
    else if (!menu->shortcut_enabled[menu->selected])
      fprintf(stderr, "live play: shortcut %d is unavailable\n", menu->selected);
    else {
      menu->dialog = DC_LIVE_DIALOG_NONE;
      return DC_LIVE_MENU_SHORTCUT;
    }
    break;
  case DC_LIVE_DIALOG_GROUPING:
    if (menu->selected == 14)
      menu->dialog = DC_LIVE_DIALOG_NONE;
    else if (menu->selected >= 10)
      menu->group_mode = menu->selected - 10;
    else {
      menu->group_number = menu->selected;
      if (menu->selected == 0)
        menu->group_mode = PS2_LIVE_GROUP_DISSOLVE;
      menu->dialog = DC_LIVE_DIALOG_NONE;
      return DC_LIVE_MENU_CONTROL_GROUP;
    }
    break;
  case DC_LIVE_DIALOG_MENU:
    switch (lp_menu_rows[menu->selected].action) {
    case 14:
      menu->dialog = DC_LIVE_DIALOG_MESSAGES;
      menu->message_scroll = 0;
      break;
    case 16: menu->dialog = DC_LIVE_DIALOG_OBJECTIVES; break;
    case 18: menu->dialog = DC_LIVE_DIALOG_TIME; break;
    case 5: menu->dialog = DC_LIVE_DIALOG_OPTIONS; break;
    case 15:
      menu->dialog = DC_LIVE_DIALOG_DIPLOMACY;
      fprintf(stderr, "live play: diplomacy commands/tribute not yet ported; "
                      "showing original player data read-only\n");
      break;
    case 19:
      menu->dialog = DC_LIVE_DIALOG_MEMORY;
      menu->selected = 3;
      fprintf(stderr, "live play: full game save/load/delete not yet ported; "
                      "VMU campaign progress is a separate service\n");
      return DC_LIVE_MENU_CONTINUE;
    case 11:
      menu->dialog = DC_LIVE_DIALOG_RESTART;
      menu->selected = 1;
      return DC_LIVE_MENU_CONTINUE;
    case 4:
      menu->dialog = DC_LIVE_DIALOG_QUIT;
      menu->selected = 1;
      return DC_LIVE_MENU_CONTINUE;
    case 6: menu->dialog = DC_LIVE_DIALOG_NONE; break;
    default:
      fprintf(stderr, "live play: menu action %d is not yet ported\n",
              lp_menu_rows[menu->selected].action);
      return DC_LIVE_MENU_CONTINUE;
    }
    menu->selected = 0;
    break;
  case DC_LIVE_DIALOG_QUIT:
  case DC_LIVE_DIALOG_RESTART:
    if (menu->selected == 0)
      return menu->dialog == DC_LIVE_DIALOG_RESTART ? DC_LIVE_MENU_RESTART
                                                    : DC_LIVE_MENU_EXIT;
    dc_live_menu_back(menu);
    break;
  case DC_LIVE_DIALOG_NONE: break;
  case DC_LIVE_DIALOG_OPTIONS:
    if (menu->selected == 10) {
      menu->original_options = menu->options;
      dc_live_menu_back(menu);
      return DC_LIVE_MENU_APPLY_OPTIONS;
    }
    if (menu->selected == 11)
      dc_live_menu_back(menu);
    else if (lp_option_editable(menu->selected))
      dc_live_menu_adjust(menu, 1);
    else
      fprintf(stderr, "live play: original configuration control %d "
                      "is not yet ported\n", lp_config_labels[menu->selected]);
    break;
  case DC_LIVE_DIALOG_MEMORY:
    if (menu->selected == 3)
      dc_live_menu_back(menu);
    else
      fprintf(stderr, "live play: full game save/load/delete unavailable\n");
    break;
  default: dc_live_menu_back(menu); break;
  }
  return DC_LIVE_MENU_CONTINUE;
}

#ifdef _arch_dreamcast
/* Start of the scenario load; logs the first composed frame once. */
static uint64_t lp_load_t0;
                          static void pvr_emit_screen(pvr_poly_hdr_t * hdr) {
                            pvr_vertex_t v;
                            dc_display_viewport_t viewport = dc_display_viewport();
                            float u1 =
                                (float)DC_LIVE_SCREEN_W / (float)DC_LIVE_TEX_W;
                            float v1 = (float)DC_LIVE_SCREEN_H / 512.0f;

                            pvr_wait_ready();
                            pvr_scene_begin();
                            pvr_list_begin(PVR_LIST_OP_POLY);
                            pvr_prim(hdr, sizeof *hdr);
                            memset(&v, 0, sizeof v);
                            v.argb = 0xFFFFFFFFu;
                            v.z = 1.0f;
                            v.flags = PVR_CMD_VERTEX;
                            v.x = (float)viewport.x;
                            v.y = (float)viewport.y;
                            v.u = 0.0f;
                            v.v = 0.0f;
                            pvr_prim(&v, sizeof v);
                            v.x = (float)(viewport.x + viewport.width);
                            v.y = (float)viewport.y;
                            v.u = u1;
                            v.v = 0.0f;
                            pvr_prim(&v, sizeof v);
                            v.x = (float)viewport.x;
                            v.y = (float)(viewport.y + viewport.height);
                            v.u = 0.0f;
                            v.v = v1;
                            pvr_prim(&v, sizeof v);
                            v.flags = PVR_CMD_VERTEX_EOL;
                            v.x = (float)(viewport.x + viewport.width);
                            v.y = (float)(viewport.y + viewport.height);
                            v.u = u1;
                            v.v = v1;
                            pvr_prim(&v, sizeof v);
                            pvr_list_finish();
                            pvr_scene_finish();
                            if (lp_load_t0 != 0) {
                              printf("live play: first frame %lu ms after start\n",
                                     (unsigned long)(timer_ms_gettime64() - lp_load_t0));
                              lp_load_t0 = 0;
                            }
                          }
#endif

#ifdef _arch_dreamcast
                          /* Original "Loading scenario ..." (string 1103) drawn
                           * with the PS2 font straight into the video RAM. */
                          static void lp_show_status(void) {
                            ps2_surface_t surf = {vram_s, DC_LIVE_SCREEN_W,
                                                  DC_LIVE_SCREEN_W,
                                                  DC_LIVE_OUTPUT_H};
                            vid_set_mode(DM_640x480, PM_RGB565);
                            vid_clear(0, 0, 0);
                            if (ps2_ui_loaded())
                              ps2_ui_draw_text(&surf, 2, 48, 200,
                                               ps2_ui_string(1103),
                                               rgb_to_565(255, 255, 255),
                                               rgb_to_565(0, 0, 0));
                          }

                          static int lp_hud_button_hit(int x, int y) {
                            int i;
                            for (i = 0; i < LP_HUD_BTN_COUNT; ++i) {
                              if (x >= lp_hud_btn[i].x &&
                                  x < lp_hud_btn[i].x + lp_hud_btn[i].w &&
                                  y >= lp_hud_btn[i].y &&
                                  y < lp_hud_btn[i].y + lp_hud_btn[i].h)
                                return lp_hud_btn[i].id;
                            }
                            return -1;
                          }

#endif

#ifdef _arch_dreamcast
static maple_device_t *lp_controller_device(void) {
  for (int port = 0; port < MAPLE_PORT_COUNT; ++port) {
    maple_device_t *controller = maple_enum_type(port, MAPLE_FUNC_CONTROLLER);
    if (controller != NULL)
      return controller;
  }
  return NULL;
}

static void lp_show_error(const lp_cache_t *cache, const char *error) {
  lp_ui_state_t ui = {.cur_x = DC_LIVE_SCREEN_W / 2,
                      .cur_y = DC_LIVE_SCREEN_H / 2};
  uint16_t *fb;
  dc_live_menu_error(&ui.menu);
  vid_set_mode(DM_640x480, PM_RGB565);
  vid_clear(0, 0, 0);
  fb = vram_s + DC_LIVE_PRESENT_Y * DC_LIVE_SCREEN_W;
  if (dc_live_play_render_error(fb,
                                DC_LIVE_SCREEN_W, DC_LIVE_SCREEN_W,
                                DC_LIVE_SCREEN_H, error) < 0)
    fprintf(stderr, "live play: fatal error notice unavailable: %s\n", error);
  for (;;) {
    maple_device_t *controller = lp_controller_device();
    cont_state_t *pad = controller != NULL ? maple_dev_status(controller) : NULL;
    int mdx, mdy;
    uint32_t mouse_held = 0;
    int pointer = mouse_read(&mdx, &mdy, &mouse_held, NULL);
    uint32_t held = pad != NULL ? pad->buttons : 0;
    if (pointer) {
      ui.cur_x += mdx;
      ui.cur_y += mdy;
      if (ui.cur_x < 0) ui.cur_x = 0;
      if (ui.cur_x >= DC_LIVE_SCREEN_W) ui.cur_x = DC_LIVE_SCREEN_W - 1;
      if (ui.cur_y < 0) ui.cur_y = 0;
      if (ui.cur_y >= DC_LIVE_SCREEN_H) ui.cur_y = DC_LIVE_SCREEN_H - 1;
    }
    if (dc_live_menu_error_input(&ui.menu, (held & CONT_A) != 0,
                                 (mouse_held & MOUSE_LEFTBUTTON) != 0,
                                 dc_live_menu_hit(&ui.menu, ui.cur_x,
                                                   ui.cur_y)) ==
        DC_LIVE_MENU_ERROR_EXIT)
      break;
    if (pointer) {
      (void)dc_live_play_render_error(fb, DC_LIVE_SCREEN_W, DC_LIVE_SCREEN_W,
                                      DC_LIVE_SCREEN_H, error);
      render_cursor(cache, &ui, fb, DC_LIVE_SCREEN_W, DC_LIVE_SCREEN_W,
                     DC_LIVE_SCREEN_H);
    }
    thd_sleep(16);
  }
}

void dc_live_play_show_error(const char *error) { lp_show_error(NULL, error); }
#else
void dc_live_play_show_error(const char *error) {
  fprintf(stderr, "live play: %s\n", error);
}
#endif

void dc_live_menu_error(dc_live_menu_t *menu) {
  memset(menu, 0, sizeof *menu);
  menu->dialog = DC_LIVE_DIALOG_ERROR;
  lp_slider_release(menu);
}

int dc_live_menu_error_input(dc_live_menu_t *menu, int confirm_held,
                             int mouse_held, int pointer_hit) {
  uint8_t buttons = (confirm_held ? 1u : 0u) | (mouse_held ? 2u : 0u);
  uint8_t pressed = buttons & (uint8_t)~menu->error_buttons;
  menu->error_buttons = buttons;
  if (!menu->error_input_ready) {
    menu->error_input_ready = 1;
    return DC_LIVE_MENU_CONTINUE;
  }
  if ((pressed & 1u) || ((pressed & 2u) && pointer_hit == 0))
    return dc_live_menu_activate(menu);
  return DC_LIVE_MENU_CONTINUE;
}

#ifdef _arch_dreamcast
static int lp_effect_clock(void *context, int32_t *timestamp) {
  uint32_t value = (uint32_t)timer_ms_gettime64();
  (void)context;
  memcpy(timestamp, &value, sizeof(value));
  return 0;
}

typedef struct {
  mutex_t lock;
  kthread_t *thread;
  int quit, paused, volume;
} lp_music_clock_t;

static void *lp_music_worker(void *arg) {
  lp_music_clock_t *clock = arg;
  uint64_t last = timer_ms_gettime64();
  for (;;) {
    uint64_t now = timer_ms_gettime64();
    int quit, paused, volume;
    mutex_lock(&clock->lock);
    quit = clock->quit;
    paused = clock->paused;
    volume = clock->volume;
    mutex_unlock(&clock->lock);
    if (quit)
      break;
    if (!paused)
      ps2_audio_music_tick((uint32_t)(now - last), volume);
    last = now;
    thd_sleep(1);
  }
  return NULL;
}
#endif

int dc_live_play_run(const ps2_campaign_session_t *session,
                     const char *data_path, const char *elf_path) {
#ifndef _arch_dreamcast
  (void)session;
  (void)data_path;
  (void)elf_path;
  return 0;
#else
  ps2_live_world_t *world = NULL;
  lp_cache_t *cache = NULL;
  uint16_t *fb16 = NULL;
  pvr_ptr_t texture = NULL;
  pvr_poly_cxt_t context;
  pvr_poly_hdr_t header;
  lp_ui_state_t ui;
  float cam_x, cam_y;
  uint32_t prev_buttons = 0;
  int prev_ltrigger = 0, prev_rtrigger = 0;
  int prev_cur_x = -1, prev_cur_y = -1;
  float joy_accum_x = 0.0f, joy_accum_y = 0.0f;
  int unit_cursor = 0;
  int pvr_ready = 0;
  int audio_open = 0;
  int music_started = 0, outcome_stream = 0, quit_game = 0;
  uint64_t outcome_ms = 0;
  lp_music_clock_t music_clock = {.lock = MUTEX_INITIALIZER};
  int rc = -1;
  const char *error = NULL;
  char error_message[384];
  uint64_t last_ms;
#ifdef AOE2DC_LIVE_AUTOTEST
  unsigned autotest_frames = 0;
  uint64_t autotest_start;
#endif

  if (session == NULL || session->world == NULL || data_path == NULL ||
      elf_path == NULL) {
    snprintf(error_message, sizeof error_message, "invalid live scenario request");
    fprintf(stderr, "live play: %s\n", error_message);
    dc_live_play_show_error(error_message);
    return -1;
  }
  dc_live_play_clear_summary();
  error_message[0] = '\0';
  memset(&ui, 0, sizeof ui);
  ui.panel_pressed = -1;
  ui.cmd_pressed = -1;
  ui.cur_x = DC_LIVE_SCREEN_W / 2;
  ui.cur_y = DC_LIVE_SCREEN_H / 2;
  ui.build_master_id = -1;
  ui.idle_ids[0] = ui.idle_ids[1] = -1;
  for (int i = 0; i < 5; ++i)
    ui.alert[i].player = -1;

  if (!ps2_ui_loaded())
    (void)ps2_ui_load(elf_path);
  lp_load_t0 = timer_ms_gettime64();
  lp_show_status();
  if (ps2_audio_open("/cd/DATA.CAT", elf_path) == 0) {
    audio_open = 1;
  } else {
    fprintf(stderr, "live play: original DATA.CAT audio unavailable\n");
  }
  world = ps2_live_world_create(session, elf_path);
  if (world == NULL) {
    error = ps2_live_world_last_error();
    goto cleanup;
  }
  world->sound_view.disabled = !audio_open;
  world->effect_emission_view.clock = lp_effect_clock;
  if (audio_open) {
    /* SOUNDCD replaces every cue >= 0x5000 (campaigns included) with its
     * rotating candidate; 2FDA00's 0x5000 is never played literally. */
    int started = ps2_audio_music_start_game(
        (uint32_t)(timer_ms_gettime64() * 60u / 1000u));
    if (started < 0)
      fprintf(stderr, "live play: could not start original KDT music\n");
    else
      music_started = 1;
  }
  cache = calloc(1, sizeof *cache);
  fb16 = calloc((size_t)DC_LIVE_TEX_W * DC_LIVE_SCREEN_H, sizeof *fb16);
  if (cache == NULL || fb16 == NULL) {
    error = "out of memory (SLP cache / 1024x448 framebuffer)";
    goto cleanup;
  }
  lp_cache_init(cache, data_path);

  cam_x = session->world->player[1].view_x;
  cam_y = session->world->player[1].view_y;
  if (cam_x <= 0.1f && cam_y <= 0.1f) {
    ps2_object_t *unit = ps2_live_world_next_player_unit(world, &unit_cursor);
    if (unit != NULL) {
      cam_x = unit->x;
      cam_y = unit->y;
    } else {
      cam_x = (float)world->map_copy.width * 0.5f;
      cam_y = (float)world->map_copy.height * 0.5f;
    }
  }

  if (pvr_init_defaults() != 0) {
    error = "pvr_init_defaults failed";
    goto cleanup;
  }
  pvr_ready = 1;
  texture = pvr_mem_malloc((size_t)DC_LIVE_TEX_W * 512u * sizeof *fb16);
  if (texture == NULL) {
    error = "out of video RAM for the 1024x512 framebuffer texture";
    goto cleanup;
  }
  pvr_poly_cxt_txr(&context, PVR_LIST_OP_POLY,
                   PVR_TXRFMT_RGB565 | PVR_TXRFMT_NONTWIDDLED,
                   DC_LIVE_TEX_W, 512, texture, PVR_FILTER_NONE);
  pvr_poly_compile(&header, &context);
  pvr_set_bg_color(0.0f, 0.0f, 0.0f);
  last_ms = timer_ms_gettime64();
  if (music_started) {
    music_clock.volume = dc_options_get()->music_volume;
    {
      kthread_attr_t attr;
      memset(&attr, 0, sizeof attr);
      attr.label = "live-music";
      attr.prio = PRIO_DEFAULT - 1;
      music_clock.thread = thd_create_ex(&attr, lp_music_worker, &music_clock);
    }
    if (music_clock.thread == NULL)
      fprintf(stderr, "live play: music clock thread unavailable; using frame clock\n");
  }
#ifdef AOE2DC_LIVE_AUTOTEST
  autotest_start = last_ms;
#endif

  for (;;) {
    maple_device_t *controller = lp_controller_device();
    uint64_t now_ms = timer_ms_gettime64();
    uint32_t dt_ms = (uint32_t)(now_ms - last_ms);
    uint32_t audio_dt_ms = dt_ms;
    uint32_t held = 0, pressed = 0, released = 0;
    uint32_t mouse_held = 0, mouse_pressed = 0, mouse_released = 0;
    ps2_live_cmd_t commands[LP_MAX_CMDS];
    int command_count;
    int ltrigger = 0, rtrigger = 0, drag_released = 0, edge_x, edge_y;
    float dt, scroll;

    last_ms = now_ms;
    world->panel_time_ms = (uint32_t)now_ms;
    if (dt_ms < 16u)
      dt_ms = 16u;
    if (dt_ms > 100u)
      dt_ms = 100u;
    dt = (float)dt_ms / 1000.0f;
    if (controller != NULL) {
      cont_state_t *state = (cont_state_t *)maple_dev_status(controller);
      if (state != NULL) {
        held = state->buttons;
        pressed = held & ~prev_buttons;
        released = prev_buttons & ~held;
        prev_buttons = held;
        /* Time-based analog cursor: ~420 px/s at full deflection, matching
         * the 1:1 mouse counts used by the menus. */
        if (abs(state->joyx) > 16) {
          float aspect_scale =
              dc_display_get_aspect() == DC_ASPECT_16_9
                  ? (float)DC_LIVE_SCREEN_W /
                        dc_display_viewport().width
                  : 1.0f;
          joy_accum_x += (float)state->joyx * 3.3f * dt * aspect_scale;
          ui.cur_x += (int)joy_accum_x;
          joy_accum_x -= (float)(int)joy_accum_x;
        }
        if (abs(state->joyy) > 16) {
          float aspect_scale =
              dc_display_get_aspect() == DC_ASPECT_16_9
                  ? (float)DC_LIVE_SCREEN_H / 360.0f : 1.0f;
          joy_accum_y += (float)state->joyy * 3.3f * dt * aspect_scale;
          ui.cur_y += (int)joy_accum_y;
          joy_accum_y -= (float)(int)joy_accum_y;
        }
        ltrigger = state->ltrig > 64;
        rtrigger = state->rtrig > 64;
      }
    }
    {
      int mdx, mdy;
      if (mouse_read_edges(&mdx, &mdy, &mouse_held, &mouse_pressed,
                           &mouse_released)) {
        if (dc_display_get_aspect() == DC_ASPECT_16_9) {
          mdx = mdx * DC_LIVE_SCREEN_W / dc_display_viewport().width;
          mdy = mdy * DC_LIVE_SCREEN_H / 360;
        }
        ui.cur_x += mdx;
        ui.cur_y += mdy;
      }
    }
    if (ui.cur_x < 4)
      ui.cur_x = 4;
    if (ui.cur_x >= DC_LIVE_SCREEN_W - 4)
      ui.cur_x = DC_LIVE_SCREEN_W - 4;
    /* The cursor may enter the resource bar to reach the Menu button. */
    if (ui.cur_y < 4)
      ui.cur_y = 4;
    if (ui.cur_y >= DC_LIVE_SCREEN_H - 4)
      ui.cur_y = DC_LIVE_SCREEN_H - 4;
    if (ui.warn_frames > 0)
      --ui.warn_frames;

    {
      ps2_live_alert_icon_t icon;
      while (ps2_live_world_pop_alert_icon(world, &icon))
        lp_alert_push(&ui, icon.picture, icon.frame, icon.player, now_ms);
      lp_alert_expire(&ui, now_ms);
    }
    if (world->outcome != 0) {
      /* 2FC780: the game pauses, swaps the game music for the 0x3201 /
       * 0x3007 result stream and leaves after 5001 ms without input. */
      if (outcome_ms == 0) {
        outcome_ms = now_ms;
        if (music_clock.thread != NULL) {
          mutex_lock(&music_clock.lock);
          music_clock.quit = 1;
          mutex_unlock(&music_clock.lock);
          thd_join(music_clock.thread, NULL);
          music_clock.thread = NULL;
        }
        if (audio_open) {
          ps2_audio_music_stop();
          music_started = 0;
          (void)ps2_audio_play(0x2008, 64, 127, dc_options_get()->sound_volume);
          outcome_stream = ps2_audio_stream_start(
              world->outcome > 0 ? 0x3201 : 0x3007,
              dc_options_get()->music_volume) >= 0;
        }
        ui.menu.dialog = DC_LIVE_DIALOG_NONE;
        ui.drag_active = 0;
        ui.build_master_id = -1;
      }
      if (now_ms - outcome_ms >= DC_LIVE_OUTCOME_DELAY_MS)
        break;
      ui.cur_kind = LP_CUR_ARROW;
      goto render;
    } else if (pressed & CONT_START) {
      if (ui.menu.dialog == DC_LIVE_DIALOG_NONE)
        dc_live_menu_open(&ui.menu, world, dc_options_get());
      else
        ui.menu.dialog = DC_LIVE_DIALOG_NONE;
      ui.drag_active = 0;
      prev_cur_x = ui.cur_x;
      prev_cur_y = ui.cur_y;
    }
    if (ui.menu.dialog != DC_LIVE_DIALOG_NONE && world->outcome == 0) {
      if (ui.menu.dialog != DC_LIVE_DIALOG_TIME)
        ui.menu.playtime_ms = (uint32_t)now_ms;
      int count = lp_dlg_item_count(ui.menu.dialog);
      int hover = dc_live_menu_hit(&ui.menu, ui.cur_x, ui.cur_y);
      int slider_mouse = dc_live_menu_drag_slider(
          &ui.menu, ui.cur_x, ui.cur_y, (mouse_pressed & MOUSE_LEFTBUTTON) != 0,
          (mouse_held & MOUSE_LEFTBUTTON) != 0, (uint32_t)now_ms);
      int activate = 0;
      if (pressed & CONT_DPAD_LEFT) {
        dc_live_menu_adjust(&ui.menu, -1);
        dc_live_menu_move(&ui.menu, -1, 0);
      }
      if (pressed & CONT_DPAD_RIGHT) {
        dc_live_menu_adjust(&ui.menu, 1);
        dc_live_menu_move(&ui.menu, 1, 0);
      }
      if (ui.menu.dialog == DC_LIVE_DIALOG_MESSAGES) {
        int max_scroll = world->message_count > 0
                             ? (int)world->message_count - 1 : 0;
        if ((pressed & CONT_DPAD_UP) && ui.menu.message_scroll < max_scroll)
          ++ui.menu.message_scroll;
        if ((pressed & CONT_DPAD_DOWN) && ui.menu.message_scroll > 0)
          --ui.menu.message_scroll;
      }
      if ((pressed & CONT_DPAD_UP) && count > 1)
        dc_live_menu_move(&ui.menu, 0, -1);
      if ((pressed & CONT_DPAD_DOWN) && count > 1)
        dc_live_menu_move(&ui.menu, 0, 1);
      if (!slider_mouse && hover >= 0 && hover != ui.menu.selected &&
          (ui.cur_x != prev_cur_x || ui.cur_y != prev_cur_y))
        ui.menu.selected = hover;
      if (pressed & CONT_A)
        activate = 1;
      if (!slider_mouse && (mouse_released & MOUSE_LEFTBUTTON) && hover >= 0) {
        ui.menu.selected = hover;
        if (ui.menu.dialog != DC_LIVE_DIALOG_OPTIONS || !lp_option_slider(hover))
          activate = 1;
      }
      if ((pressed & CONT_B) || (mouse_pressed & MOUSE_RIGHTBUTTON))
        dc_live_menu_back(&ui.menu);
      else if (activate) {
        int request = dc_live_menu_activate(&ui.menu);
        if (request == DC_LIVE_MENU_BUILDING_COUNTS)
          ui.show_building_counts = ui.menu.show_building_counts;
        if (request == DC_LIVE_MENU_CONTROL_GROUP) {
          if (ps2_live_world_control_group(world, ui.menu.group_number,
                                           ui.menu.group_mode) < 0) {
            error = "control group command failed";
            rc = -1;
            goto cleanup;
          }
          ui.build_master_id = -1;
        }
        if (request == DC_LIVE_MENU_SHORTCUT) {
          if (dc_live_menu_apply_shortcut(&ui.menu, world) < 0) {
            error = "shortcut command failed";
            rc = -1;
            goto cleanup;
          }
          ui.build_master_id = -1;
        }
        if (request == DC_LIVE_MENU_EXIT) {
          /* 246BE0 QuitGameDialog OK: sound 0x2008 then
           * 2FC780 directly, without the 9005 defeat text or 5 s wait. */
          if (audio_open)
            (void)ps2_audio_play(0x2008, 64, 127,
                                 dc_options_get()->sound_volume);
          quit_game = 1;
          break;
        }
        if (request == DC_LIVE_MENU_RESTART) {
          rc = 2;
          goto cleanup;
        }
        if (request == DC_LIVE_MENU_APPLY_OPTIONS &&
            dc_options_apply(&ui.menu.options) < 0) {
          error = "could not apply game options";
          goto cleanup;
        }
      }
      /* SMENU commits slider notifications (code 4) immediately; Cancel
       * restores the snapshot taken when the dialog opened. */
      if ((ui.menu.dialog == DC_LIVE_DIALOG_OPTIONS ||
           ui.menu.dialog == DC_LIVE_DIALOG_MENU) &&
          memcmp(&ui.menu.options, dc_options_get(), sizeof ui.menu.options) &&
          dc_options_apply(&ui.menu.options) < 0) {
        error = "could not apply game options";
        goto cleanup;
      }
      ui.cur_kind = LP_CUR_ARROW;
      prev_cur_x = ui.cur_x;
      prev_cur_y = ui.cur_y;
      goto render;
    }

    /* prefs+0x8C = 110 - position; its view consumer is not traced yet, so
     * the port keeps its former 1..10 linear rate across the native range. */
    scroll = 12.0f *
             ((1.0f + 9.0f * (float)dc_options_get()->scroll_speed /
                          (float)DC_OPTIONS_SCROLL_INITIAL) / 5.0f) * dt;
    dc_live_play_edge_scroll(ui.cur_x, ui.cur_y, &edge_x, &edge_y);
    if ((held & CONT_DPAD_LEFT) || edge_x < 0) {
      cam_x -= scroll;
      cam_y -= scroll;
    }
    if ((held & CONT_DPAD_RIGHT) || edge_x > 0) {
      cam_x += scroll;
      cam_y += scroll;
    }
    if ((held & CONT_DPAD_UP) || edge_y < 0) {
      cam_x += scroll;
      cam_y -= scroll;
    }
    if ((held & CONT_DPAD_DOWN) || edge_y > 0) {
      cam_x -= scroll;
      cam_y += scroll;
    }
    if (world->has_pending_cam) {
      cam_x = world->pending_cam_x;
      cam_y = world->pending_cam_y;
      world->has_pending_cam = 0u;
    }
    if (cam_x < 2.0f)
      cam_x = 2.0f;
    if (cam_y < 2.0f)
      cam_y = 2.0f;
    if (cam_x > (float)world->map_copy.width - 2.0f)
      cam_x = (float)world->map_copy.width - 2.0f;
    if (cam_y > (float)world->map_copy.height - 2.0f)
      cam_y = (float)world->map_copy.height - 2.0f;

    world->sound_master = dc_options_get()->sound_volume;
    ps2_live_world_set_camera(world, cam_x, cam_y, LP_CLIP_BOTTOM - LP_CLIP_TOP,
                               (2000.0f * LP_TILE_HALF_W) / DC_LIVE_SCREEN_W);

    if ((ltrigger && !prev_ltrigger) || (rtrigger && !prev_rtrigger)) {
      ps2_object_t *unit = ps2_live_world_next_player_unit(world, &unit_cursor);
      if (unit != NULL) {
        cam_x = unit->x;
        cam_y = unit->y;
        ui.build_master_id = -1;
        ps2_live_world_select(world, unit, 0);
      }
    }
    prev_ltrigger = ltrigger;
    prev_rtrigger = rtrigger;
    command_count = ui.panel_wide ? 0
                                  : dc_live_commands_list(world, &ui.commands,
                                                           commands);
    if (command_count < 0) {
      error = "command catalogue failed";
      rc = -1;
      goto cleanup;
    }
    if ((pressed & CONT_Y) && command_count > 0) {
      if (dc_live_commands_move(world, &ui.commands, 1) < 0) {
        error = "command navigation failed";
        rc = -1;
        goto cleanup;
      }
      command_count = dc_live_commands_list(world, &ui.commands, commands);
      if (command_count < 0) {
        error = "command catalogue failed";
        rc = -1;
        goto cleanup;
      }
      ui.cmd_focus_visible = 1;
    }
    if (command_count == 0 || (mouse_pressed & MOUSE_LEFTBUTTON))
      ui.cmd_focus_visible = 0;
    /* 2E7800 draws the down frame while the button is held under the
     * pointer; the release over it runs the command. */
    ui.cmd_pressed = -1;
    if ((held & CONT_A) || (mouse_held & MOUSE_LEFTBUTTON))
      ui.cmd_pressed = ui.panel_wide ? -1 : dc_live_commands_hit(
          &ui.commands, lp_commands_use_icons(world, commands, command_count),
          ui.cur_x, ui.cur_y);
    if ((pressed & CONT_X) && command_count > 0 &&
        dc_live_commands_activate(world, &ui.commands, ui.commands.cursor,
                                   &ui.build_master_id) < 0) {
      error = "production command failed";
      rc = -1;
      goto cleanup;
    }

    const int in_view = ui.cur_x >= 0 && ui.cur_x < DC_LIVE_SCREEN_W &&
                        ui.cur_y >= LP_CLIP_TOP && ui.cur_y < LP_CLIP_BOTTOM;
    if ((mouse_pressed & MOUSE_LEFTBUTTON) && ui.build_master_id < 0 &&
        in_view) {
      ui.drag_active = 1;
      ui.drag_x0 = ui.drag_x1 = ui.cur_x;
      ui.drag_y0 = ui.drag_y1 = ui.cur_y;
    }
    if (ui.drag_active && (mouse_held & MOUSE_LEFTBUTTON)) {
      ui.drag_x1 = ui.cur_x;
      ui.drag_y1 = ui.cur_y < LP_CLIP_TOP      ? LP_CLIP_TOP
                   : ui.cur_y < LP_CLIP_BOTTOM ? ui.cur_y
                                               : LP_CLIP_BOTTOM - 1;
    }
    if (ui.drag_active && (mouse_released & MOUSE_LEFTBUTTON)) {
      drag_released = dc_live_play_select_drag(world, cam_x, cam_y, ui.drag_x0,
                                               ui.drag_y0, ui.cur_x, ui.cur_y);
      ui.drag_active = 0;
    }

    if ((pressed & CONT_A) ||
        (!drag_released && (mouse_released & MOUSE_LEFTBUTTON))) {
      int hud_btn = lp_hud_button_hit(ui.cur_x, ui.cur_y);
      if (ui.build_master_id >= 0 && in_view) {
        dc_live_build_preview_t preview;
        if (dc_live_play_build_preview(world, ui.build_master_id, cam_x, cam_y,
                                        ui.cur_x, ui.cur_y, &preview) < 0) {
          rc = -1;
          goto cleanup;
        }
        int placed = ps2_live_world_place_building(world, ui.build_master_id,
                                                   preview.world_x,
                                                   preview.world_y);
        if (placed > 0) {
          ui.build_master_id = -1;
        } else if (placed == -2) {
          ui.warn_frames = 120;
        } else if (placed < 0) {
          error = ps2_live_world_last_error();
          rc = -1;
          goto cleanup;
        }
      } else if (hud_btn == LP_HB_MENU) {
        dc_live_menu_open(&ui.menu, world, dc_options_get());
        ui.drag_active = 0;
        prev_cur_x = ui.cur_x;
        prev_cur_y = ui.cur_y;
      } else if (hud_btn == LP_HB_IDLE_VILLAGER ||
                 hud_btn == LP_HB_IDLE_MILITARY) {
        /* 251B70/251CD0: select the next idle unit and centre on it. The
         * "none left" cue (sound 0x4028) has no port counterpart. */
        int military = hud_btn == LP_HB_IDLE_MILITARY;
        ps2_object_t *unit = ps2_live_world_next_idle_unit(
            world, military, &ui.idle_ids[military]);
        if (unit != NULL) {
          ui.build_master_id = -1;
          ps2_live_world_clear_selection(world);
          ps2_live_world_select(world, unit, 0);
          cam_x = unit->x;
          cam_y = unit->y;
        }
      } else if (hud_btn == LP_HB_SWITCH_PANEL) {
        /* 247190 0xAD: game+0x17A4 steps 2 -> 3 -> 0 (wide) and 0 -> 1 -> 2
         * (narrow); the one tick transitional states are folded. 2091A0
         * changes the button icon from frame 2 to frame 0 or vice versa. */
        ui.panel_wide = !ui.panel_wide;
        ui.cmd_pressed = -1;
        ui.cmd_focus_visible = 0;
      } else if (hud_btn == LP_HB_LAST_EVENT) {
        /* 0xAF -> 307A00: centre the view on the previous recorded event. */
        float ex, ey;
        if (ps2_live_world_next_event(world, &ex, &ey)) {
          cam_x = ex;
          cam_y = ey;
        }
      } else if (hud_btn == LP_HB_GROUPING) {
        dc_live_menu_open_grouping(&ui.menu, world, dc_options_get());
        ui.drag_active = 0;
      } else if (hud_btn == LP_HB_SHORTCUT) {
        dc_live_menu_open_shortcuts(&ui.menu, world, dc_options_get());
        ui.menu.show_building_counts = ui.show_building_counts;
        ui.drag_active = 0;
      } else if (hud_btn >= 0) {
        fprintf(stderr, "live play: unknown HUD button %d\n", hud_btn);
      } else if (world->selected_count > 1 &&
                 (ui.panel_wide
                      ? ui.cur_x >= LP_PANEL_X - LP_PANEL_WIDE_SHIFT &&
                            ui.cur_x < LP_PANEL_X + LP_PANEL_W
                      : ui.cur_x >= LP_PANEL_X &&
                            ui.cur_x < LP_PANEL_X + LP_PANEL_W) &&
                 ui.cur_y >= LP_PANEL_Y && ui.cur_y < LP_CLIP_BOTTOM) {
        int hit = dc_live_play_select_panel(world, ui.panel_wide, ui.cur_x,
                                            ui.cur_y, (held & CONT_Y) != 0);
        if (hit < 0) {
          error = "panel cell picking failed";
          rc = -1;
          goto cleanup;
        }
      } else if (dc_live_play_pick_minimap(&world->map_copy, ui.cur_x, ui.cur_y,
                                           &cam_x, &cam_y) > 0) {
        /* Click inside the minimap diamond recentres the camera. */
      } else if (!ui.panel_wide &&
                 dc_live_commands_hit(&ui.commands,
                   lp_commands_use_icons(world, commands, command_count),
                   ui.cur_x, ui.cur_y) >= 0) {
        int slot = dc_live_commands_hit(&ui.commands,
                   lp_commands_use_icons(world, commands, command_count),
                   ui.cur_x, ui.cur_y);
        if (dc_live_commands_activate(world, &ui.commands, slot,
                                       &ui.build_master_id) < 0) {
          error = "production command failed";
          rc = -1;
          goto cleanup;
        }
      } else if (in_view) {
        ps2_object_t *picked;
        if (lp_pick_object(world, cache, cam_x, cam_y, ui.cur_x, ui.cur_y,
                            &picked) < 0) {
          error = "object picking failed";
          rc = -1;
          goto cleanup;
        }
        int same_type = 0;
        if (mouse_released & MOUSE_LEFTBUTTON) {
          /* Mouse double click (30C000). The PS2 input layer's interval is
           * not recovered; 500 ms / 4 px matches the host OS default. */
          uint64_t now = timer_ms_gettime64();
          int dbl = ui.click_ms != 0 && now - ui.click_ms <= 500u &&
                    abs(ui.cur_x - ui.click_x) <= 4 &&
                    abs(ui.cur_y - ui.click_y) <= 4;
          ui.click_ms = dbl ? 0 : now;
          ui.click_x = ui.cur_x;
          ui.click_y = ui.cur_y;
          if (dbl && picked != NULL)
            same_type = dc_live_play_select_same_type(
                world, cam_x, cam_y, picked, (held & CONT_Y) != 0);
        }
        if (same_type > 0) {
          /* Already selected by the double click. */
        } else if (picked != NULL)
          ps2_live_world_select(world, picked, (held & CONT_Y) != 0);
        else if (!(held & CONT_Y))
          ps2_live_world_clear_selection(world);
      }
    }
    if ((pressed & CONT_B) || (mouse_pressed & MOUSE_RIGHTBUTTON)) {
      if (ui.build_master_id >= 0) {
        ui.build_master_id = -1;
      } else {
        int minimap = dc_live_play_order_minimap(world, ui.cur_x, ui.cur_y);
        if (minimap < 0) {
          error = "minimap order failed";
          rc = -1;
          goto cleanup;
        }
        if (!minimap && world->selected_count > 0 && in_view) {
          float wx, wy;
          ps2_object_t *target;
          if (lp_pick_terrain(&world->map_copy, cam_x, cam_y, ui.cur_x, ui.cur_y,
                              &wx, &wy) < 0) {
            error = "terrain picking failed";
            rc = -1;
            goto cleanup;
          }
          if (lp_pick_object(world, cache, cam_x, cam_y, ui.cur_x, ui.cur_y,
                              &target) < 0) {
            error = "object picking failed";
            rc = -1;
            goto cleanup;
          }
          if (ps2_live_world_order(world, target, wx, wy) < 0) {
            error = "world order failed";
            rc = -1;
            goto cleanup;
          }
        }
      }
    }

    ui.cur_kind = LP_CUR_ARROW;
    if (ui.build_master_id >= 0) {
      ui.cur_kind = LP_CUR_BUILD;
    } else if (world->selected_count > 0 && in_view) {
      ps2_object_t *hot;
      if (lp_pick_object(world, cache, cam_x, cam_y, ui.cur_x, ui.cur_y,
                          &hot) < 0) {
        error = "object picking failed";
        rc = -1;
        goto cleanup;
      }
      if (hot != NULL && hot->owner != NULL &&
          ps2_func_202B20(&world->players[world->active_player],
                          hot->owner->number) > 0)
        ui.cur_kind = LP_CUR_ATTACK;
    }

    (void)released;
    if (ps2_live_world_tick(world, dt_ms) < 0) {
      error = "live world update failed";
      rc = -1;
      goto cleanup;
    }
  render:
    ui.panel_pressed =
        ((held & CONT_A) || (mouse_held & MOUSE_LEFTBUTTON)) &&
                ui.menu.dialog == DC_LIVE_DIALOG_NONE
            ? lp_panel_index_hit(world, ui.panel_wide, ui.cur_x, ui.cur_y)
            : -1;
    if (music_clock.thread != NULL) {
      mutex_lock(&music_clock.lock);
      music_clock.volume = dc_options_get()->music_volume;
      music_clock.paused = ui.menu.dialog != DC_LIVE_DIALOG_NONE && world->outcome == 0;
      mutex_unlock(&music_clock.lock);
    } else if (music_started && ui.menu.dialog == DC_LIVE_DIALOG_NONE) {
      ps2_audio_music_tick(audio_dt_ms, dc_options_get()->music_volume);
    }
    if (outcome_stream)
      (void)ps2_audio_stream_tick(dc_options_get()->music_volume);
    if (compose_frame(world, cache, cam_x, cam_y, fb16, DC_LIVE_TEX_W,
                      DC_LIVE_SCREEN_W, DC_LIVE_SCREEN_H, &ui) < 0) {
      error = "live frame rendering failed";
      rc = -1;
      goto cleanup;
    }
    pvr_txr_load(fb16, texture,
                 (size_t)DC_LIVE_TEX_W * DC_LIVE_SCREEN_H * sizeof *fb16);
    pvr_emit_screen(&header);
#ifdef AOE2DC_LIVE_AUTOTEST
    ++autotest_frames;
    if (autotest_frames == 5u) {
      ps2_object_t *unit = ps2_live_world_next_player_unit(world, &unit_cursor);
      if (unit != NULL)
        (void)ps2_live_world_order(world, NULL, unit->x + 3.0f, unit->y + 1.0f);
    }
    if (autotest_frames >= 240u) {
      uint64_t elapsed = timer_ms_gettime64() - autotest_start;
      uint64_t fps_x100 =
          elapsed == 0 ? 0 : (uint64_t)autotest_frames * 100000u / elapsed;
      printf("LIVE_AUTOTEST: ok=1 spawned=%d skipped=%d triggers=%d "
             "elapsed_ms=%llu fps=%lu.%02lu blobs=%u\n",
             world->spawn_count, world->skipped_eyecandy, world->triggers_fired,
             (unsigned long long)elapsed, (unsigned long)(fps_x100 / 100u),
             (unsigned long)(fps_x100 % 100u), cache->nblobs);
      break;
    }
#endif
  }
  rc = world->outcome > 0 ? 1 : 0;
  /* Both game over and Quit reach 2FC780; the HAL applies its campaign-8
   * cinematic exception before showing Achievements. */
  if (world->outcome != 0 || quit_game)
    dc_live_play_capture_summary(world, &lp_last_summary);

cleanup:
  if (rc < 0) {
    const char *native_error = ps2_live_world_last_error();
    if (error == NULL || *error == '\0')
      error = "live scenario failed without a diagnostic";
    if (strcmp(error, "live frame rendering failed") == 0)
      snprintf(error_message, sizeof error_message,
                "%s\n%s\nt=%lu ms; tick=%lu\ncam=%.1f,%.1f; player=%d",
                error, dc_live_play_last_render_error(),
                (unsigned long)world->world_time_ms,
                (unsigned long)world->tick_count,
                (double)cam_x, (double)cam_y, world->active_player);
    else if (world != NULL && strcmp(native_error, "sin error") != 0 &&
        strcmp(native_error, error) != 0)
      snprintf(error_message, sizeof error_message,
                "%s\nLast native diagnostic: %s\nt=%lu ms; tick=%lu", error,
                native_error, (unsigned long)world->world_time_ms,
                (unsigned long)world->tick_count);
    else
      snprintf(error_message, sizeof error_message, "%s", error);
    fprintf(stderr, "live play: %s (time_ms=%lu, ticks=%lu)\n", error_message,
            world != NULL ? (unsigned long)world->world_time_ms : 0,
            world != NULL ? (unsigned long)world->tick_count : 0);
  }
  if (music_clock.thread != NULL) {
    mutex_lock(&music_clock.lock);
    music_clock.quit = 1;
    mutex_unlock(&music_clock.lock);
    thd_join(music_clock.thread, NULL);
  }
  if (texture != NULL)
    pvr_mem_free(texture);
  if (pvr_ready)
    pvr_shutdown();
  if (rc < 0) {
    if (audio_open) {
      ps2_audio_music_stop();
      ps2_audio_stream_stop();
    }
    lp_show_error(cache, error_message);
  }
  if (cache != NULL) {
    lp_cache_free(cache);
    free(cache);
  }
  free(fb16);
  ps2_live_world_release(world);
  if (audio_open)
    ps2_audio_close();
  return rc;
#endif
}
