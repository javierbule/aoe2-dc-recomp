#include "dc_live_play.h"
#include "dc_labels.h"
#include "dc_kcet_hal.h"
#include "dc_live_help.h"
#include "dc_saves.h"
#include "dc_instructions.h"
#include "drs.h"
#include "genie_data.h"
#include "ps2_campaign.h"
#include "ps2_audio.h"
#include "ps2_random.h"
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
  LP_MAX_FRAMES = 256,
  LP_FRAME_HASH = 64,
  /* Contiguous heap the graphic caches leave to the game itself (paths,
   * production queues, index growth, music). */
  LP_HEAP_RESERVE = 256 * 1024,
  LP_PLAY_RESERVE = 384 * 1024,
  LP_ATLAS4_BANDS = 32,
  LP_MM_MARK_BITS = 8192,
  LP_TILE_ROWS = 32,
  LP_TILE_MASKS = 4,
  LP_TILE_SHAPES = 64,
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
  LP_SLP_HELP = 50212, /* dlg_woo.slp, behind the long help */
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
  LP_ICON_ORDER = 4000, /* command sheet 0xC621 */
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
  LP_XIMG_TRIBUTE = LP_XIMG_SHORTCUTS + 48, /* wood, stone, food, gold; lit */
  LP_XIMG_SCREEN_UP = LP_XIMG_TRIBUTE + 8,
  LP_XIMG_SCREEN_DOWN,
  LP_XIMG_COUNT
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
  LP_IMG_HELP,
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
  uint32_t used; /* lp_cache_t.clock of the last lookup */
} lp_blob_t;

typedef struct {
  int32_t slp;
  uint16_t frame;
  uint8_t team;
  uint8_t valid;
  int16_t next; /* slot + 1 of the next frame with the same hash */
  unsigned opaque;
  uint32_t used;
  drs_bitmap_t bm;
} lp_frame_t;

#define LP_MAX_TERRAINS 42
#define LP_MIX_SIDE 32
#define LP_MIX_W 61
#define LP_MIX_H 31
#define LP_MIX_TEXELS 931u
#define LP_MIX_MASKS 31u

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

/* The opaque part of a terrain tile, the same for nearly all of them. */
typedef struct {
  uint32_t hash;
  uint8_t rows, width; /* rows 0: a free slot */
  uint8_t first[LP_TILE_ROWS], end[LP_TILE_ROWS];
} lp_tile_mask_t;

/* 3189B0: the borders of what is seen and of what is explored inside a tile,
 * by its slope and by which of its neighbours lie beyond. Resource 90 has the
 * runs of pixels under the fog, and 91 the ones that stay black. A code is a
 * first and a last column of 6 bits and the rows since the run before. The
 * whole tile, a run for each row, is the first list of 90. */
enum { LP_EDGE_SLOPES = 17, LP_EDGE_CASES = 47, LP_EDGE_ROWS = 46, LP_EDGE_END = 0xFFFF };

typedef struct {
  uint8_t index[256]; /* +1D8 */
  uint16_t at[LP_EDGE_SLOPES][LP_EDGE_CASES][2];
  uint8_t first[LP_EDGE_SLOPES][LP_EDGE_ROWS], end[LP_EDGE_SLOPES][LP_EDGE_ROWS];
  uint32_t count;
  uint16_t codes[];
} lp_edges_t;

/* A sloped tile shape: which texel each of its pixels takes. */
typedef struct {
  uint32_t key, used, bytes;
  int16_t x, y, width, rows; /* box, from the centre of the tile */
  uint8_t solid;             /* no holes inside the rows */
  uint16_t *cells; /* a start and a length for each row, then the texels */
} lp_tile_shape_t;

/* A tile whose neighbours of a higher priority run into it (3213B0). Its
 * place in the table is its position modulo the side of the table, larger
 * than the part of the map on the screen. */
typedef struct {
  uint32_t used;
  uint16_t *px;      /* NULL: a free slot */
  int16_t x, y;
  uint8_t around[9]; /* the 3 x 3 terrains it was made from */
} lp_mix_t;

/* A tile drawn on the minimap: its place along the row's diagonal and its
 * first pixel. */
typedef struct {
  uint8_t step, x;
} lp_minimap_tile_t;

typedef struct {
  FILE *fa;
  lp_minimap_geometry_t minimap;
  lp_minimap_tile_t *minimap_tiles;
  int32_t minimap_first[LP_MM_H + 1];
  int minimap_marked;
  uint32_t minimap_marks[4][LP_MM_MARK_BITS / 32]; /* Gaia, the others, ours, cliffs */
  int minimap_mode;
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
  uint32_t ter_used[LP_MAX_TERRAINS];
  uint8_t ter_mask[LP_MAX_TERRAINS]; /* mask of all its tiles + 1, or 0 */
  lp_tile_mask_t tile_masks[LP_TILE_MASKS];
  lp_tile_shape_t tile_shapes[LP_TILE_SHAPES];
  uint8_t *mix_masks; /* resource 97, without its bit masks */
  lp_edges_t *edges;
  lp_mix_t mixes[LP_MIX_SIDE * LP_MIX_SIDE];
  const lp_mix_t *mix_keep; /* being drawn */
  drs_bitmap_t mix_bm;      /* view of mix_keep */
  uint32_t clock;
  unsigned evictions;
  lp_cursor_t cursors[LP_MAX_CURSORS];
  unsigned ncursors;
  uint8_t pal[256][3];
  int pal_ready;
  /* Shared bitmap of the kind 4 graphics (resource 195), read in bands of
   * DRS_ATLAS_BAND_ROWS rows when a frame needs them. */
  uint8_t *atlas4[LP_ATLAS4_BANDS];
  uint32_t atlas4_used[LP_ATLAS4_BANDS];
  unsigned atlas4_first, atlas4_end; /* bands of the frame being decoded */
  size_t atlas4_size;
  lp_blob_t blobs[LP_MAX_BLOBS];
  unsigned nblobs;
  lp_frame_t frames[LP_MAX_FRAMES];
  int16_t frame_hash[LP_FRAME_HASH]; /* slot + 1 of the first frame */
  lp_draw_item_t *draw_items;
  size_t draw_items_capacity;
  struct lp_graphic_item *graphic_items;
  size_t graphic_items_count, graphic_items_capacity;
  /* What has help in the object panel, as it was last drawn (2EF440). */
  struct { int16_t x, y, w, h; uint16_t text; } panel_help[8];
  int panel_helps;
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
  int warn_frames, warn_text;
  int drag_active;
  int drag_x0, drag_y0, drag_x1, drag_y1;
  uint64_t click_ms;
  int click_x, click_y;
  int32_t idle_ids[2];
  int show_building_counts; /* game+0x17C8 */
  int minimap_mode;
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
  dc_live_help_t help;
  ps2_live_hover_t hover; /* 2E2EF0: what the pointer is on */
  uint64_t hover_ms, rest_ms;
  int rest_x, rest_y;
  float rest_cam_x, rest_cam_y;
  int help_cursor, help_x, help_y; /* command chosen with the pad, and where */
  int show_stats; /* world+9DB4 */
  int stats_mode, stats_count, stats_width;
  uint64_t stats_ms;
  ps2_live_stat_t stats[PS2_LIVE_STAT_ROWS];
  int review; /* 252980: first message shown + 1, or 0 */
  uint32_t review_left;
  int menu_lit; /* 250030, app+1748 */
  uint64_t menu_lit_ms;
} lp_ui_state_t;

static uint16_t rgb_to_565(uint8_t r, uint8_t g, uint8_t b) {
  return (uint16_t)(((uint16_t)(r & 0xF8u) << 8) |
                    ((uint16_t)(g & 0xFCu) << 3) | ((uint16_t)b >> 3));
}

static inline uint16_t argb1555_to_565(uint16_t p) {
  return (uint16_t)(((p & 0x7FE0u) << 1) | (p & 0x1Fu));
}

/* Each nibble n stands for the byte n * 17, cut to 5, 6 and 5 bits. */
static inline uint16_t argb4444_to_565(uint16_t p) {
  return (uint16_t)(((p & 0xF00u) << 4) | (p & 0x800u) |
                    ((p & 0xF0u) << 3) | ((p & 0xC0u) >> 1) |
                    ((p & 0xFu) << 1) | ((p & 8u) >> 3));
}

static uint32_t rd_le32(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
         ((uint32_t)p[3] << 24);
}

static uint16_t rd_le16(const uint8_t *p) {
  return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

/* The colours of the data: blue, red, green, yellow, cyan, purple, grey, orange. */
static uint8_t team_base_for_player(int p) {
  static const uint8_t bases[9] = {128, 16, 32, 48, 64, 96, 112, 128, 80};
  if (p < 0 || p >= 9)
    return DRS_TEAM_BLUE;
  return bases[p];
}

/* A player's colour + 1, which the menu can change; 0 is Gaia. */
static int lp_player_color(const ps2_live_world_t *w, int p) {
  return p > 0 && p < PS2_SCN_MAX_PLAYERS ? w->player_colors[p].id : p;
}

static uint16_t player_color_565(int p) {
  static const uint8_t cols[9][3] = {
      {180, 180, 180}, {48, 112, 240}, {224, 52, 48},
      {64, 200, 72},   {236, 208, 48}, {64, 212, 224},
      {204, 68, 212},  {172, 172, 172}, {236, 132, 36}};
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

/* 318E60: four sets of 31 masks of one byte for each pixel of a tile, 128
 * where the tile itself stays. Each set comes after its size, the masks it
 * has and the same masks as bits, which 3213B0 only uses for missing ones.
 * The first two sets are the same and share their copy. */
static uint8_t *lp_load_mix_masks(void) {
  enum { SET = LP_MIX_MASKS * LP_MIX_TEXELS, HEAD = 4 + LP_MIX_MASKS + 4 * LP_MIX_TEXELS };
  size_t size = 0;
  uint8_t *raw = ps2_campaign_load_resource(97, &size), *masks = NULL;
  int good = raw != NULL && size == 8u + 4u * (HEAD + SET);
  for (unsigned set = 0; good && set < 4; ++set) {
    const uint8_t *head = raw + 8u + set * (size_t)(HEAD + SET);
    good = rd_le32(head) == LP_MIX_TEXELS;
    for (unsigned i = 0; i < LP_MIX_MASKS; ++i)
      good &= head[4 + i] != 0;
  }
  good = good && memcmp(raw + 8 + HEAD, raw + 8 + HEAD + SET + HEAD, SET) == 0;
  if (good && (masks = malloc(3u * SET)) != NULL)
    for (unsigned set = 0; set < 3; ++set)
      memcpy(masks + set * SET, raw + 8 + (set + 1) * (HEAD + SET) + HEAD, SET);
  if (masks == NULL)
    lp_render_error("terrain edge masks unavailable\n");
  free(raw);
  return masks;
}

/* Each side of the tile hides the two corners it touches. */
static void lp_edge_index(uint8_t index[256]) {
  static const uint8_t corners[4] = {1 | 2, 2 | 4, 4 | 8, 1 | 8}; /* 10 20 40 80 */
  unsigned next = 0;
  for (unsigned i = 0; i < 256; ++i) {
    unsigned hidden = 0;
    for (unsigned side = 0; side < 4; ++side)
      if (i & (0x10u << side))
        hidden |= corners[side];
    /* The case without its hidden corners is a smaller number, already set. */
    index[i] = (i & hidden) == 0 ? (uint8_t)next++ : index[i & ~hidden];
  }
}

/* The codes of a list of runs {row, first, last, 0}, which 0xFF ends. */
static int lp_edge_codes(const uint8_t *raw, size_t size, uint32_t at, uint16_t *out) {
  int n = 0, row = 0;
  if (at != 0)
    for (;; at += 4) {
      int skip;
      if (at >= size)
        return -1;
      if (raw[at] == 0xFF)
        break;
      if (at + 4 > size || raw[at] < row || raw[at + 1] > raw[at + 2] || raw[at + 2] > 60)
        return -1;
      for (skip = raw[at] - row; skip > 15; skip -= 15, ++n)
        if (out != NULL)
          out[n] = 15u << 12 | 1u; /* an empty run */
      if (out != NULL)
        out[n] = (uint16_t)(skip << 12 | raw[at + 2] << 6 | raw[at + 1]);
      ++n;
      row = raw[at];
    }
  if (out != NULL)
    out[n] = LP_EDGE_END;
  return n + 1;
}

static lp_edges_t *lp_load_edges(void) {
  size_t size[2] = {0, 0};
  uint8_t *raw[2] = {ps2_campaign_load_resource(90, &size[0]),
                     ps2_campaign_load_resource(91, &size[1])};
  lp_edges_t *e = NULL;
  int good = raw[0] != NULL && raw[1] != NULL;
  for (int pass = 0; pass < 2 && good; ++pass) {
    uint32_t n = 0;
    for (unsigned i = 0; i < LP_EDGE_SLOPES * LP_EDGE_CASES * 2u && good; ++i) {
      const unsigned slope = i / (LP_EDGE_CASES * 2u), which = i & 1u;
      const unsigned k = i / 2u % LP_EDGE_CASES;
      const uint8_t *r = raw[which];
      const size_t entry = which == 0 ? k * 8u + 4u : k * 4u;
      const uint32_t table = size[which] >= 68u ? rd_le32(r + slope * 4u) : UINT32_MAX;
      int got = -1;
      if (table <= size[which] && size[which] - table >= entry + 4u)
        got = lp_edge_codes(r, size[which], rd_le32(r + table + entry),
                            pass != 0 ? e->codes + n : NULL);
      good = got > 0;
      if (pass != 0 && good) {
        /* Slopes 9 to 12 have the runs of 1 to 4. */
        if (slope >= 9 && slope <= 12) {
          const uint16_t same = e->at[slope - 8][k][which];
          if (memcmp(e->codes + same, e->codes + n, (size_t)got * 2u) == 0) {
            e->at[slope][k][which] = same;
            continue;
          }
        }
        e->at[slope][k][which] = (uint16_t)n;
      }
      n += good ? (uint32_t)got : 0u;
    }
    good &= n <= UINT16_MAX;
    if (pass == 0 && good)
      good = (e = malloc(sizeof *e + n * sizeof *e->codes)) != NULL;
    else if (good)
      e->count = n;
  }
  if (good) {
    memset(e->first, 0, sizeof e->first);
    memset(e->end, 0, sizeof e->end);
  }
  for (unsigned slope = 0; slope < LP_EDGE_SLOPES && good; ++slope) {
    const uint32_t at = rd_le32(raw[0] + rd_le32(raw[0] + slope * 4u));
    good = lp_edge_codes(raw[0], size[0], at, NULL) > 1;
    for (const uint8_t *run = raw[0] + at; good && *run != 0xFF; run += 4) {
      good = run[0] < LP_EDGE_ROWS && e->end[slope][run[0]] == 0;
      if (good) {
        e->first[slope][run[0]] = run[1];
        e->end[slope][run[0]] = run[2] + 1;
      }
    }
  }
  free(raw[0]);
  free(raw[1]);
  if (!good) {
    lp_render_error("borders of the fog unavailable\n");
    free(e);
    return NULL;
  }
  lp_edge_index(e->index);
  {
    lp_edges_t *fit = realloc(e, sizeof *e + e->count * sizeof *e->codes);
    return fit != NULL ? fit : e;
  }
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
  c->mix_masks = lp_load_mix_masks();
  c->edges = lp_load_edges();
}

static void lp_cache_free(lp_cache_t *c) {
  unsigned i;
  free(c->mix_masks);
  free(c->edges);
  for (i = 0; i < LP_MIX_SIDE * LP_MIX_SIDE; ++i)
    free(c->mixes[i].px);
  free(c->draw_items);
  free(c->graphic_items);
  free(c->minimap_tiles);
  for (i = 0; i < LP_TILE_SHAPES; ++i)
    free(c->tile_shapes[i].cells);
  for (i = 0; i < LP_ATLAS4_BANDS; ++i)
    free(c->atlas4[i]);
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

static size_t lp_test_limit; /* host tests only: emulated cache memory */

void dc_live_play_set_cache_limit_host(size_t bytes) { lp_test_limit = bytes; }

static void lp_drop_terrain(lp_cache_t *c, unsigned terrain) {
  for (unsigned k = 0; k < c->ter_frames[terrain]; ++k)
    drs_bitmap_free(&c->ter_tex[terrain][k]);
  free(c->ter_tex[terrain]);
  c->ter_tex[terrain] = NULL;
  c->ter_frames[terrain] = 0;
  c->ter_tried[terrain] = 0;
}

static int16_t *lp_frame_bucket(lp_cache_t *c, int32_t slp, unsigned frame,
                                uint8_t team) {
  return &c->frame_hash[((uint32_t)slp * 31u + frame * 7u + team) %
                        LP_FRAME_HASH];
}

static void lp_drop_frame(lp_cache_t *c, lp_frame_t *f) {
  int16_t slot = (int16_t)(f - c->frames + 1);
  int16_t *link = lp_frame_bucket(c, f->slp, f->frame, f->team);
  while (*link != slot)
    link = &c->frames[*link - 1].next;
  *link = f->next;
  drs_bitmap_free(&f->bm);
  memset(f, 0, sizeof *f);
}

/* Frees the least recently used raw SLP, decoded frame or terrain texture;
 * all of them can be read again from the disc. `keep` is in use by the
 * caller. Returns 0 when nothing is left to free. */
static int lp_evict(lp_cache_t *c, const lp_blob_t *keep, int keep_terrain) {
  lp_blob_t *blob = NULL;
  lp_frame_t *frame = NULL;
  lp_tile_shape_t *shape = NULL;
  lp_mix_t *mix = NULL;
  int terrain = -1, band = -1;
  uint32_t oldest = UINT32_MAX;
  for (unsigned i = 0; i < c->nblobs; ++i)
    if (c->blobs[i].blob != NULL && &c->blobs[i] != keep &&
        c->blobs[i].used < oldest) {
      blob = &c->blobs[i];
      oldest = blob->used;
    }
  for (unsigned i = 0; i < LP_MAX_FRAMES; ++i)
    if (c->frames[i].valid && c->frames[i].used < oldest) {
      frame = &c->frames[i];
      oldest = frame->used;
    }
  for (int i = 0; i < LP_MAX_TERRAINS; ++i)
    if (c->ter_tex[i] != NULL && i != keep_terrain && c->ter_used[i] < oldest) {
      terrain = i;
      oldest = c->ter_used[i];
    }
  for (unsigned i = 0; i < LP_ATLAS4_BANDS; ++i)
    if (c->atlas4[i] != NULL && (i < c->atlas4_first || i >= c->atlas4_end) &&
        c->atlas4_used[i] < oldest) {
      band = (int)i;
      oldest = c->atlas4_used[i];
    }
  for (unsigned i = 0; i < LP_TILE_SHAPES; ++i)
    if (c->tile_shapes[i].cells != NULL && c->tile_shapes[i].used < oldest) {
      shape = &c->tile_shapes[i];
      oldest = shape->used;
    }
  for (unsigned i = 0; i < LP_MIX_SIDE * LP_MIX_SIDE; ++i)
    if (c->mixes[i].px != NULL && &c->mixes[i] != c->mix_keep &&
        c->mixes[i].used < oldest) {
      mix = &c->mixes[i];
      oldest = mix->used;
    }
  if (mix != NULL) {
    free(mix->px);
    mix->px = NULL;
  } else if (shape != NULL) {
    free(shape->cells);
    memset(shape, 0, sizeof *shape);
  } else if (band >= 0) {
    free(c->atlas4[band]);
    c->atlas4[band] = NULL;
  } else if (terrain >= 0) {
    lp_drop_terrain(c, (unsigned)terrain);
  } else if (frame != NULL) {
    lp_drop_frame(c, frame);
  } else if (blob != NULL) {
    free(blob->blob);
    memset(blob, 0, sizeof *blob);
    blob->slp = -1;
  } else {
    return 0;
  }
  ++c->evictions;
  return 1;
}

#ifdef _arch_dreamcast
static int lp_reclaim(void *context) {
  return lp_evict(context, NULL, -1);
}
#endif

static size_t lp_cache_bytes(const lp_cache_t *c) {
  size_t bytes = 0;
  for (unsigned i = 0; i < c->nblobs; ++i)
    if (c->blobs[i].blob != NULL)
      bytes += c->blobs[i].size;
  for (unsigned i = 0; i < LP_MAX_FRAMES; ++i)
    if (c->frames[i].valid)
      bytes += (size_t)c->frames[i].bm.tex_w * c->frames[i].bm.h * 2u;
  for (unsigned i = 0; i < LP_MAX_TERRAINS; ++i)
    for (unsigned k = 0; k < c->ter_frames[i]; ++k)
      bytes += (size_t)c->ter_tex[i][k].tex_w * c->ter_tex[i][k].h * 2u;
  for (unsigned i = 0; i < LP_ATLAS4_BANDS; ++i)
    if (c->atlas4[i] != NULL)
      bytes += DRS_ATLAS_BAND_ROWS * 512u;
  for (unsigned i = 0; i < LP_TILE_SHAPES; ++i)
    bytes += c->tile_shapes[i].bytes;
  for (unsigned i = 0; i < LP_MIX_SIDE * LP_MIX_SIDE; ++i)
    if (c->mixes[i].px != NULL)
      bytes += LP_MIX_W * LP_MIX_H * 2u;
  return bytes;
}

/* The compiler may drop a malloc whose only use is a NULL test and assume that
 * it succeeded; the volatile pointer keeps the real call. */
static int lp_block_fits(size_t bytes) {
  void *volatile probe = malloc(bytes);
  const int fits = probe != NULL;
  free(probe);
  return fits;
}

/* Evicts until `bytes` plus the reserve fit in one block, or until plenty is
 * free in smaller ones (a split heap must not empty the cache every time).
 * Without anything left to evict the caller still tries its own allocation. */
static void lp_make_room(lp_cache_t *c, size_t bytes, const lp_blob_t *keep,
                         int keep_terrain) {
  for (;;) {
    int fits = lp_block_fits(bytes + LP_HEAP_RESERVE) &&
               (lp_test_limit == 0 ||
                lp_cache_bytes(c) + bytes <= lp_test_limit);
    if (!fits && lp_test_limit == 0 &&
        ps2_memory_free_bytes() >= bytes + 4u * LP_HEAP_RESERVE)
      fits = lp_block_fits(bytes);
    if (fits || !lp_evict(c, keep, keep_terrain))
      return;
  }
}

#ifdef _arch_dreamcast
/* The simulation, routes and music also allocate while playing: return
 * graphics that were not drawn lately before they run out of space. */
static void lp_keep_reserve(lp_cache_t *c) {
  while (ps2_memory_free_bytes() < LP_PLAY_RESERVE &&
         lp_evict(c, NULL, -1))
    ;
}
#endif

static const lp_blob_t *lp_get_blob(lp_cache_t *c, int32_t slp, int *error) {
  unsigned i;
  uint32_t off = 0, sz = 0;
  lp_blob_t *b;
  const size_t budget = LP_MAX_BLOBS * 192u * 1024u;
  *error = 0;
  if (!c->ar_ready || !c->pal_ready || slp < 0) {
    lp_render_error("invalid graphic archive/palette binding (SLP %ld)\n", (long)slp);
    *error = -1;
    return NULL;
  }
  for (i = 0; i < c->nblobs; ++i) {
    if (c->blobs[i].slp == slp) {
      c->blobs[i].used = ++c->clock;
      *error = c->blobs[i].missed > 1 ? -1 : 0;
      return c->blobs[i].missed ? NULL : &c->blobs[i];
    }
  }
  if (c->nblobs < LP_MAX_BLOBS) {
    b = &c->blobs[c->nblobs++];
  } else {
    b = &c->blobs[0]; /* evicted slots have used == 0 */
    for (i = 1; i < c->nblobs; ++i)
      if (c->blobs[i].used < b->used)
        b = &c->blobs[i];
  }
  if (b->blob != NULL) {
    free(b->blob);
    b->blob = NULL;
  }
  memset(b, 0, sizeof *b);
  b->slp = slp;
  b->used = ++c->clock;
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
  lp_make_room(c, sz, b, -1);
  if (drs_read_blob(c->fa, off, sz, &b->blob) != 0) {
    lp_render_error("could not read graphic SLP %ld (%lu bytes needed, %lu free)\n",
                    (long)slp, (unsigned long)sz,
                    (unsigned long)ps2_memory_free_bytes());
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

/* Screen pixels, as for the sprites: transparent ones have an odd green. */
#define LP_PX_CLEAR 0x0020u

/* Turns a decoded tile into screen pixels. Returns the slot + 1 of its mask, 0
 * when its opaque pixels are not one run per row or no slot is left. */
static uint8_t lp_encode_tile(lp_cache_t *c, drs_bitmap_t *bm) {
  lp_tile_mask_t mask = {.hash = 2166136261u, .rows = (uint8_t)bm->h,
                         .width = (uint8_t)bm->w};
  int runs = bm->h > 0 && bm->h <= LP_TILE_ROWS && bm->w > 0 && bm->w <= 255 &&
             bm->tex_w == bm->w;
  for (unsigned y = 0; y < bm->h; ++y) {
    uint16_t *row = bm->pixels + (size_t)y * bm->tex_w;
    unsigned first = 0, end = 0, opaque = 0;
    for (unsigned x = 0; x < bm->tex_w; ++x) {
      if ((row[x] & 0x8000u) == 0u) {
        row[x] = LP_PX_CLEAR;
        continue;
      }
      row[x] = argb1555_to_565(row[x]);
      if (opaque++ == 0)
        first = x;
      end = x + 1u;
    }
    if (opaque != end - first)
      runs = 0;
    if (runs) {
      mask.first[y] = (uint8_t)first;
      mask.end[y] = (uint8_t)end;
      mask.hash = (mask.hash ^ (first << 8 | end)) * 16777619u;
    }
  }
  if (!runs)
    return 0;
  for (unsigned i = 0; i < LP_TILE_MASKS; ++i) {
    lp_tile_mask_t *m = &c->tile_masks[i];
    if (m->rows == 0)
      *m = mask;
    if (memcmp(m, &mask, sizeof mask) == 0)
      return (uint8_t)(i + 1u);
  }
  return 0;
}

static drs_bitmap_t *lp_get_terrain(lp_cache_t *c, int terrain, int32_t slp) {
  uint32_t off = 0, sz = 0;
  uint8_t *blob = NULL;
  unsigned n, k;
  if (terrain < 0 || terrain >= LP_MAX_TERRAINS)
    return NULL;
  c->ter_used[terrain] = ++c->clock;
  if (c->ter_tried[terrain])
    return c->ter_tex[terrain];
  c->ter_tried[terrain] = 1;
  if (!c->ar2_ready || !c->pal_ready || slp < 0 ||
      drs_find(&c->ar2, "slp", slp, &off, &sz) != 0 || sz > 192u * 1024u)
    return NULL;
  /* The decoded tiles take about twice the file, besides the file itself. */
  lp_make_room(c, (size_t)sz * 3u, NULL, terrain);
  if (drs_read_blob(c->fa, off, sz, &blob) != 0)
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
    {
      uint8_t mask = lp_encode_tile(c, &c->ter_tex[terrain][k]);
      c->ter_mask[terrain] = k == 0 || c->ter_mask[terrain] == mask ? mask : 0;
    }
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

/* 323330: the frame of a terrain at a place of the map. */
static const drs_bitmap_t *lp_terrain_tile(const lp_cache_t *c, int terrain,
                                           int tx, int ty) {
  const unsigned n = c->ter_frames[terrain];
  const unsigned side = n >= 25u ? 5u : n >= 16u ? 4u : n >= 9u ? 3u : n >= 4u ? 2u : 1u;
  return &c->ter_tex[terrain][((unsigned)tx % side + (unsigned)ty % side * side) % n];
}

/* 319410: the masks for the sides and corners where a terrain lies around a
 * tile. A corner counts only without the terrain on the sides next to it.
 * Returns how many there are, at most four corners or one shape of sides. */
static unsigned lp_mix_shapes(unsigned around, unsigned variant, uint8_t out[5]) {
  static const uint8_t sides[16] = {0xFF, 0x0C, 0x04, 0x17, 0x00, 0x15, 0x19, 0x1D,
                                    0x08, 0x16, 0x14, 0x1C, 0x18, 0x1B, 0x1A, 0x1E};
  static const struct { uint8_t corner, next, mask; } corners[4] = {
      {0x01, 0x90, 0x13}, {0x02, 0x30, 0x12}, {0x04, 0x60, 0x10}, {0x08, 0xC0, 0x11}};
  unsigned count = 0;
  for (unsigned i = 0; i < 4; ++i)
    if ((around & corners[i].corner) != 0 && (around & corners[i].next) == 0)
      out[count++] = corners[i].mask;
  if ((around >> 4) != 0) {
    const uint8_t mask = sides[around >> 4];
    out[count++] = (uint8_t)(mask < 0x10 ? mask + variant : mask);
  }
  return count;
}

/* 319A60: `over` runs into the tile where the masks let it. */
static void lp_mix_texels(uint16_t *px, const uint16_t *over,
                          const uint8_t *const *masks, unsigned count) {
  unsigned at = 0;
  for (int y = 0; y < LP_MIX_H; ++y) {
    const int width = 1 + 4 * (y <= LP_MIX_H / 2 ? y : LP_MIX_H - 1 - y);
    uint16_t *row = px + y * LP_MIX_W + (LP_MIX_W - width) / 2;
    const uint16_t *from = over + (row - px);
    for (int x = 0; x < width; ++x, ++at) {
      uint32_t keep = 128;
      for (unsigned i = 0; i < count; ++i)
        if (masks[i][at] < keep)
          keep = masks[i][at];
      if (keep == 0) {
        row[x] = from[x];
      } else if (keep < 128) {
        const uint32_t a = row[x], b = from[x], other = 128 - keep;
        row[x] = (uint16_t)((((a & 0xF81Fu) * keep + (b & 0xF81Fu) * other) >> 7 & 0xF81Fu) |
                            (((a & 0x07C0u) * keep + (b & 0x07C0u) * other) >> 7 & 0x07C0u));
      }
    }
  }
}

/* 1D00C0 and 3213B0: a tile next to a terrain of a higher priority shows it
 * running in from its sides and corners, the lowest priority first. Returns
 * NULL for a tile that stays as it is. */
static const drs_bitmap_t *lp_mixed_tile(lp_cache_t *c, const ps2_live_world_t *w,
                                         int tx, int ty, int terrain) {
  /* 489B00, the set of masks for two kinds of terrain, with sets 0 and 1
   * joined; 489B70, the bit of each neighbour, by row and column. */
  static const uint8_t sets[5][5] = {{1, 2, 1, 0, 0}, {2, 2, 2, 0, 0}, {1, 2, 1, 0, 0},
                                     {0, 0, 0, 0, 0}, {0, 0, 0, 0, 0}};
  static const uint8_t bits[9] = {0x01, 0x10, 0x02, 0x80, 0x00, 0x20, 0x08, 0x40, 0x04};
  const ps2_scn_map_t *map = &w->map_copy;
  const ps2_scn_tile_t *tile = &map->tiles[ty * map->width + tx];
  const int32_t priority = w->terrain_defs[terrain].priority;
  uint8_t around[9], order[8];
  unsigned count = 0;
  int higher = 0;
  lp_mix_t *mix;
  uint16_t *px;
  if (tx > 0 && ty > 0 && tx + 1 < map->width && ty + 1 < map->height) {
    const ps2_scn_tile_t *up = tile - map->width, *down = tile + map->width;
    const uint8_t t = tile->terrain;
    if (up[-1].terrain == t && up[0].terrain == t && up[1].terrain == t &&
        tile[-1].terrain == t && tile[1].terrain == t && down[-1].terrain == t &&
        down[0].terrain == t && down[1].terrain == t)
      return NULL;
  }
  for (int i = 0; i < 9; ++i) {
    const int x = tx + i % 3 - 1, y = ty + i / 3 - 1;
    int t = terrain;
    if (x >= 0 && y >= 0 && x < map->width && y < map->height && i != 4)
      t = lp_terrain_resolve(w, map->tiles[y * map->width + x].terrain);
    if (t < 0)
      t = terrain;
    around[i] = (uint8_t)t;
    higher |= w->terrain_defs[t].priority > priority;
  }
  if (!higher || c->mix_masks == NULL)
    return NULL;
  mix = &c->mixes[(ty % LP_MIX_SIDE) * LP_MIX_SIDE + tx % LP_MIX_SIDE];
  c->mix_bm = (drs_bitmap_t){.w = LP_MIX_W, .h = LP_MIX_H, .tex_w = LP_MIX_W, .tex_h = LP_MIX_H};
  if (mix->px != NULL && mix->x == tx && mix->y == ty &&
      memcmp(mix->around, around, sizeof around) == 0) {
    mix->used = ++c->clock;
    c->mix_keep = mix;
    c->mix_bm.pixels = mix->px;
    return &c->mix_bm;
  }
  /* The first layer is the tile; the texels are copied, as reading another
   * terrain may drop this one. */
  px = mix->px;
  mix->px = NULL;
  if (px == NULL) {
    lp_make_room(c, LP_MIX_W * LP_MIX_H * sizeof *px, NULL, terrain);
    if ((px = malloc(LP_MIX_W * LP_MIX_H * sizeof *px)) == NULL)
      return NULL;
  }
  for (int i = 0; i < 9; ++i) {
    const int32_t p = w->terrain_defs[around[i]].priority;
    unsigned at = 0;
    if (around[i] == terrain || p < priority || memchr(order, around[i], count) != NULL)
      continue;
    while (at < count && (w->terrain_defs[order[at]].priority < p ||
                          (w->terrain_defs[order[at]].priority == p && order[at] < around[i])))
      ++at;
    memmove(order + at + 1, order + at, count - at);
    order[at] = around[i];
    ++count;
  }
  for (unsigned layer = 0; layer <= count; ++layer) {
    const int t = layer == 0 ? terrain : order[layer - 1];
    const drs_bitmap_t *from;
    if (lp_get_terrain(c, t, w->terrain_slp[t]) == NULL ||
        (from = lp_terrain_tile(c, t, tx, ty))->w != LP_MIX_W || from->h != LP_MIX_H ||
        from->tex_w != LP_MIX_W) {
      free(px);
      return NULL;
    }
    if (layer == 0) {
      memcpy(px, from->pixels, LP_MIX_W * LP_MIX_H * sizeof *px);
    } else {
      const uint8_t *masks[5];
      uint8_t shapes[5];
      unsigned found = 0, n;
      for (int i = 0; i < 9; ++i)
        if (around[i] == t)
          found |= bits[i];
      n = lp_mix_shapes(found, (unsigned)(tx + ty) & 3u, shapes);
      for (unsigned i = 0; i < n; ++i)
        masks[i] = c->mix_masks +
                   (sets[w->terrain_defs[terrain].blend % 5u][w->terrain_defs[t].blend % 5u] *
                        LP_MIX_MASKS + shapes[i]) * LP_MIX_TEXELS;
      lp_mix_texels(px, from->pixels, masks, n);
    }
  }
  mix->px = px;
  mix->x = (int16_t)tx;
  mix->y = (int16_t)ty;
  memcpy(mix->around, around, sizeof around);
  mix->used = ++c->clock;
  c->mix_keep = mix;
  c->mix_bm.pixels = px;
  return &c->mix_bm;
}

/* Decodes a frame of the shared bitmap after reading the bands it covers. */
static int lp_decode_k4(lp_cache_t *c, const lp_blob_t *b, unsigned frame,
                        uint8_t team, drs_bitmap_t *out) {
  const ps2_resource_t *res = ps2_campaign_resource(195);
  unsigned y, h;
  int rc = -1;
  if (res == NULL || res->size == 0 ||
      res->size > LP_ATLAS4_BANDS * DRS_ATLAS_BAND_ROWS * 512u ||
      drs_k4_rows(b->blob, b->size, frame, &y, &h) != 0 ||
      (size_t)(y + h - 1u) * 512u >= res->size) {
    fprintf(stderr, "live play: could not load original kind4 atlas\n");
    return -1;
  }
  c->atlas4_first = y / DRS_ATLAS_BAND_ROWS;
  c->atlas4_end = (y + h - 1u) / DRS_ATLAS_BAND_ROWS + 1u;
  for (unsigned i = c->atlas4_first; i < c->atlas4_end; ++i) {
    const uint32_t band = DRS_ATLAS_BAND_ROWS * 512u;
    uint32_t left = res->size - i * band;
    c->atlas4_used[i] = ++c->clock;
    if (c->atlas4[i] != NULL)
      continue;
    lp_make_room(c, band, b, -1);
    if ((c->atlas4[i] = calloc(1, band)) == NULL)
      goto done;
    if (drs_read_at(c->fa, res->start_sector * 2048u + i * band, c->atlas4[i],
                    left < band ? left : band) != 0) {
      free(c->atlas4[i]);
      c->atlas4[i] = NULL;
      goto done;
    }
  }
  rc = drs_decode_k4(b->blob, b->size, frame,
                     (const uint8_t *const *)c->atlas4, res->size, c->pal, team,
                     out);
done:
  if (rc == 0)
    c->atlas4_first = c->atlas4_end = 0;
  return rc;
}

/* Decoded sprites are kept as screen pixels. No opaque one can have a green of
 * 1 or 3: the 5 bit sources give even greens and the 4 bit ones 0 or 4 and up.
 * Green 1 marks transparent pixels; the first and last of each run in a row
 * carry its length in the red and blue bits. Green 3 marks a shadow. */
#define LP_PX_GREEN 0x07E0u
#define LP_PX_SHADOW 0x0060u

static inline uint16_t lp_px_run(unsigned n) {
  return (uint16_t)((n >> 5) << 11 | LP_PX_CLEAR | (n & 31u));
}

static inline unsigned lp_px_run_length(uint16_t p) {
  return (unsigned)(p >> 11) << 5 | (p & 31u);
}

/* Returns the number of opaque pixels. */
static unsigned lp_encode_sprite(drs_bitmap_t *bm, int is_1555) {
  unsigned opaque = 0;
  for (unsigned y = 0; y < bm->h; ++y) {
    uint16_t *row = bm->pixels + (size_t)y * bm->tex_w;
    unsigned run = 0;
    for (unsigned x = 0; x <= bm->w; ++x) {
      if (x < bm->w) {
        const uint16_t p = row[x];
        const unsigned alpha = is_1555 ? (p & 0x8000u ? 15u : 0u) : p >> 12;
        if (alpha == 0u) {
          row[x] = lp_px_run(1);
          if (++run < 1023u)
            continue;
          ++x; /* longest run that the marks can hold */
        } else if (alpha < 12u) {
          row[x] = LP_PX_SHADOW;
        } else {
          row[x] = is_1555 ? argb1555_to_565(p) : argb4444_to_565(p);
          ++opaque;
        }
      }
      if (run > 0) {
        row[x - run] = row[x - 1u] = lp_px_run(run);
        if (run == 1023u)
          --x;
        run = 0;
      }
    }
  }
  return opaque;
}

static const lp_frame_t *lp_get_frame(lp_cache_t *c, const lp_blob_t *b,
                                      unsigned frame, uint8_t team) {
  unsigned i;
  lp_frame_t *f;
  int is_1555 = 0;
  int rc = -1;

  int16_t *bucket = lp_frame_bucket(c, b->slp, frame, team);
  for (int16_t slot = *bucket; slot != 0; slot = f->next) {
    f = &c->frames[slot - 1];
    if (f->slp == b->slp && f->frame == frame && f->team == team) {
      f->used = ++c->clock;
      return f;
    }
  }
  /* A free slot, or the one drawn longest ago. */
  f = &c->frames[0];
  for (i = 0; i < LP_MAX_FRAMES && f->valid; ++i)
    if (!c->frames[i].valid || c->frames[i].used < f->used)
      f = &c->frames[i];
  if (f->valid)
    lp_drop_frame(c, f);
retry:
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
    rc = lp_decode_k4(c, b, frame, team, &f->bm);
  }
  if (rc != 0 || f->bm.pixels == NULL) {
    /* The decoders do not tell a full heap from bad data. */
    if (lp_evict(c, b, -1)) {
      memset(&f->bm, 0, sizeof f->bm);
      goto retry;
    }
    c->atlas4_first = c->atlas4_end = 0;
    return NULL;
  }
  f->used = ++c->clock;
  f->slp = b->slp;
  f->frame = (uint16_t)frame;
  f->team = team;
  f->opaque = lp_encode_sprite(&f->bm, is_1555);
  f->next = *bucket;
  *bucket = (int16_t)(f - c->frames + 1);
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
      drs_find(&c->ar1, "slp", slp, &off, &sz) != 0 || sz < 8u)
    return NULL;
  /* A picture that fails to load stays missing, so make sure it fits. */
  lp_make_room(c, (size_t)sz * 2u, NULL, -1);
  if (drs_read_blob(c->fa, off, sz, &blob) != 0)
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
      drs_find(&c->ar1, "slp", slp, &off, &sz) != 0 || sz < 8u)
    return NULL;
  /* A picture that fails to load stays missing, so make sure it fits. */
  lp_make_room(c, (size_t)sz * 2u, NULL, -1);
  if (drs_read_blob(c->fa, off, sz, &blob) != 0)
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
  if (slot >= LP_XIMG_SCREEN_UP)
    return lp_atlas_load(c, im, LP_SLP_CONFIG_BUTTON, slot == LP_XIMG_SCREEN_UP ? 8 : 10, 0);
  if (slot >= LP_XIMG_TRIBUTE)
    return lp_img_load(c, im, 0xC62C, (unsigned)(slot - LP_XIMG_TRIBUTE));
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
  int y, x, first = dx < 0 ? -dx : 0, end = sw;
  if (end > im->w - sx)
    end = im->w - sx;
  if (end > fb_w - dx)
    end = fb_w - dx;
  for (y = 0; y < sh; ++y) {
    const uint8_t *row;
    uint16_t *out;
    int ty = dy + y;
    if (sy + y >= im->h || ty < 0 || ty >= fb_h)
      continue;
    row = im->px + (size_t)(sy + y) * (size_t)im->w + sx;
    out = fb + (ptrdiff_t)ty * stride + dx;
    x = first;
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    /* Four at a time: these pictures cover a third of the screen. */
    for (; x < end && ((uintptr_t)(row + x) & 3u) != 0; ++x)
      if (row[x] != 255u)
        out[x] = c->lut[row[x]];
    for (; x + 4 <= end; x += 4) {
      uint32_t four;
      memcpy(&four, __builtin_assume_aligned(row + x, 4), sizeof four);
      if (((~four - 0x01010101u) & four & 0x80808080u) != 0) {
        for (int k = 0; k < 4; ++k, four >>= 8)
          if ((four & 255u) != 255u)
            out[x + k] = c->lut[four & 255u];
        continue;
      }
      out[x] = c->lut[four & 255u];
      out[x + 1] = c->lut[four >> 8 & 255u];
      out[x + 2] = c->lut[four >> 16 & 255u];
      out[x + 3] = c->lut[four >> 24];
    }
#endif
    for (; x < end; ++x) {
      uint8_t v = row[x];
      if (v != 255u)
        out[x] = c->lut[v];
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
  vis = ps2_live_world_seen(w, vis);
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

static inline uint16_t lp_dim_565(uint16_t p) {
  return (uint16_t)((p & 0xF7DEu) >> 1);
}

/* Blits a terrain diamond at native size, centred on the tile. */
static void draw_iso_texture(uint16_t *fb, int stride, int w, int cx, int cy,
                             const drs_bitmap_t *bm, const lp_tile_mask_t *mask,
                             int dim) {
  int x0 = cx - (int)bm->w / 2, y0 = cy - (int)bm->h / 2;
  int left = x0 < 0 ? -x0 : 0, right = (int)bm->w < w - x0 ? (int)bm->w : w - x0;
  int sy = y0 < LP_CLIP_TOP ? LP_CLIP_TOP - y0 : 0;
  int last = (int)bm->h < LP_CLIP_BOTTOM - y0 ? (int)bm->h : LP_CLIP_BOTTOM - y0;
  for (; sy < last; ++sy) {
    uint16_t *row = fb + (ptrdiff_t)(y0 + sy) * stride + x0;
    const uint16_t *src = bm->pixels + (size_t)sy * bm->tex_w;
    int first = left, end = right;
    if (mask != NULL) {
      if (first < mask->first[sy]) first = mask->first[sy];
      if (end > mask->end[sy]) end = mask->end[sy];
      if (!dim) {
        if (first < end)
          memcpy(row + first, src + first, (size_t)(end - first) * sizeof *row);
        continue;
      }
    }
    for (int sx = first; sx < end; ++sx)
      if (src[sx] != LP_PX_CLEAR)
        row[sx] = dim ? lp_dim_565(src[sx]) : src[sx];
  }
}

/* Bit cx + 2 * cy: whether that corner of the slope is raised. */
static unsigned lp_slope_raised(unsigned slope) {
  static uint8_t raised[LP_EDGE_SLOPES], ready;
  if (!ready) {
    for (unsigned i = 0; i < 4u * sizeof raised; ++i)
      if (ps2_scn_tile_slope((uint8_t)(i >> 2), (float)(i & 1u),
                             (float)(i >> 1 & 1u)).height != 0.0f)
        raised[i >> 2] |= (uint8_t)(1u << (i & 3u));
    ready = 1;
  }
  return slope < sizeof raised ? raised[slope] : 0u;
}

/* Height of tile corner (cx, cy) from the 1CAFB0/266D20 slope shapes. */
static float lp_corner_height(const ps2_scn_map_t *map, int tx, int ty,
                              int cx, int cy) {
  const ps2_scn_tile_t *t = &map->tiles[ty * map->width + tx];
  return (float)(t->elevation + (lp_slope_raised(t->f04) >> (cx + 2 * cy) & 1));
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

/* The slope a tile has on the screen, from its corners where the map says
 * another one, and its first row from the centre. -1: none of the 17. */
static int lp_screen_slope(const ps2_scn_tile_t *t, const float h[4], int *top) {
  unsigned raised = 0, slope = t->f04;
  float low = h[0];
  *top = INT_MAX;
  for (int i = 1; i < 4; ++i)
    if (h[i] < low) low = h[i];
  for (int i = 0; i < 4; ++i) {
    const int y = ((i >> 1) - (i & 1)) * LP_TILE_HALF_H -
                  (int)(h[i] - (float)t->elevation) * LP_ELEV_STEP;
    if (y < *top) *top = y;
    raised |= h[i] > low ? 1u << i : 0u;
    if (h[i] > low + 1.0f)
      return -1;
  }
  if (lp_slope_raised(slope) != raised)
    for (slope = 0; slope < LP_EDGE_SLOPES && lp_slope_raised(slope) != raised; ++slope)
      ;
  return slope < LP_EDGE_SLOPES ? (int)slope : -1;
}

/* The texel for a point of a sloped tile, -1 outside the diamond. */
static int lp_sample_tile(const drs_bitmap_t *bm, float fx, float fy) {
  /* Inverse of the flat blit: sx - w/2 = 30(fx+fy-1), sy - h/2 = 15(fy-fx). */
  float cu = (float)bm->w * 0.5f, cv = (float)bm->h * 0.5f;
  float u = cu + 30.0f * (fx + fy - 1.0f), v = cv + 15.0f * (fy - fx);
  for (int step = 0; step < 8; ++step) {
    int iu = (int)u, iv = (int)v, texel;
    if (iu < 0) iu = 0;
    if (iv < 0) iv = 0;
    if (iu >= (int)bm->w) iu = (int)bm->w - 1;
    if (iv >= (int)bm->h) iv = (int)bm->h - 1;
    texel = iv * bm->tex_w + iu;
    if (bm->pixels[texel] != LP_PX_CLEAR)
      return texel;
    /* Diamond edge: step toward the opaque centre of the texture. */
    u += (cu - u) * 0.25f;
    v += (cv - v) * 0.25f;
  }
  return -1;
}

enum { LP_MESH_FLAT, LP_MESH_TILE, LP_MESH_TEXELS };

typedef struct {
  uint16_t *fb;
  int stride, x0, y0, x1, y1; /* inclusive clip */
  int mode, dim;
  uint16_t flat;
  const drs_bitmap_t *bm;
} lp_mesh_target_t;

static void lp_mesh_triangle(const lp_mesh_target_t *out,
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
  if (x0 < out->x0) x0 = out->x0;
  if (x1 > out->x1) x1 = out->x1;
  if (y0 < out->y0) y0 = out->y0;
  if (y1 > out->y1) y1 = out->y1;
  for (int y = y0; y <= y1; ++y) {
    float py = (float)y + 0.5f;
    const float ay = a->y - py, by = b->y - py, cy = c->y - py;
    uint16_t *row = out->fb + (ptrdiff_t)(y - out->y0) * out->stride;
    int inside = 0;
    for (int x = x0; x <= x1; ++x) {
      float px = (float)x + 0.5f;
      const float cx = c->x - px;
      float w0 = ((b->x - px) * cy - by * cx) / area;
      float w1 = (cx * ay - cy * (a->x - px)) / area;
      float w2 = 1.0f - w0 - w1;
      uint16_t spx = out->flat;
      if (w0 < -la || w1 < -lb || w2 < -lc) {
        if (inside)
          break; /* a row meets the triangle in a single run */
        continue;
      }
      inside = 1;
      if (out->mode != LP_MESH_FLAT) {
        int texel = lp_sample_tile(out->bm, w0 * a->fx + w1 * b->fx + w2 * c->fx,
                                   w0 * a->fy + w1 * b->fy + w2 * c->fy);
        if (texel < 0)
          continue;
        spx = out->mode == LP_MESH_TEXELS ? (uint16_t)texel : out->bm->pixels[texel];
      }
      row[x - out->x0] = out->dim ? lp_dim_565(spx) : spx;
    }
  }
}

/* Two triangles split on the slope crease used by ps2_scn_tile_slope. */
static void lp_mesh_tile(const lp_mesh_target_t *out, const ps2_scn_tile_t *t,
                         const float h[4], int sx, int sy) {
  lp_mesh_vertex_t v[4];
  const uint8_t *triangles = lp_tile_triangles(t->f04);
  /* Corners hang off the same pixel-snapped centre as the flat blit. */
  lp_tile_vertices(t, h, sx, sy, v);
  for (int i = 0; i < 6; i += 3)
    lp_mesh_triangle(out, &v[triangles[i]], &v[triangles[i + 1]],
                     &v[triangles[i + 2]]);
}

/* The corners are whole steps apart and the pixels are at .5, so every
 * coordinate difference and product in lp_mesh_triangle is exact: a tile
 * shape takes the same texels wherever it is drawn. Returns NULL when the
 * shape cannot be kept; the caller then works it out on the screen. */
static const lp_tile_shape_t *lp_tile_shape(lp_cache_t *c, const ps2_scn_tile_t *t,
                                            const float h[4], uint8_t mask,
                                            const drs_bitmap_t *bm, int terrain) {
  uint32_t key = 0x80000000u | (uint32_t)mask << 17;
  int low = 0, high = 0, width, rows, start;
  lp_tile_shape_t *s = NULL;
  uint16_t *box;
  size_t size;
  if (mask == 0)
    return NULL;
  for (int i = 0; i < 4; ++i) {
    int rise = (int)(h[i] - (float)t->elevation);
    if (rise < -4 || rise > 4 || (float)rise != h[i] - (float)t->elevation)
      return NULL;
    key |= (uint32_t)(rise + 4) << (4 * i);
    if (rise < low) low = rise;
    if (rise > high) high = rise;
  }
  if (lp_tile_triangles(t->f04)[2] == 2)
    key |= 1u << 16;
  for (unsigned i = 0; i < LP_TILE_SHAPES; ++i) {
    lp_tile_shape_t *slot = &c->tile_shapes[((key * 2654435761u >> 26) + i) &
                                            (LP_TILE_SHAPES - 1)];
    if (slot->key == key) {
      slot->used = ++c->clock;
      return slot;
    }
    if (s == NULL || (s->cells != NULL &&
                      (slot->cells == NULL || slot->used < s->used)))
      s = slot;
  }
  width = 2 * LP_TILE_HALF_W + 5;
  rows = 2 * LP_TILE_HALF_H + 5 + (high - low) * LP_ELEV_STEP;
  size = (size_t)width * (size_t)rows * sizeof *box;
  lp_make_room(c, size * 2u, NULL, terrain);
  if ((box = malloc(size)) == NULL)
    return NULL;
  memset(box, 0xFF, size);
  {
    const lp_mesh_target_t target = {
        .fb = box, .stride = width, .mode = LP_MESH_TEXELS, .bm = bm,
        .x0 = -(width / 2), .x1 = width - 1 - width / 2,
        .y0 = -LP_TILE_HALF_H - 2 - high * LP_ELEV_STEP,
        .y1 = -LP_TILE_HALF_H - 3 - high * LP_ELEV_STEP + rows};
    lp_tile_shape_t made = {.key = key, .x = (int16_t)target.x0,
                            .y = (int16_t)target.y0, .width = (int16_t)width,
                            .rows = (int16_t)rows, .solid = 1};
    size_t count = (size_t)rows * 2u;
    int top;
    const int slope = c->edges != NULL ? lp_screen_slope(t, h, &top) : -1;
    lp_mesh_tile(&target, t, h, 0, 0);
    /* The triangles go over their edges: keep the pixels of the tile. */
    for (int y = 0; y < rows && slope >= 0; ++y) {
      const int row = y + target.y0 - top;
      const int in = row >= 0 && row < LP_EDGE_ROWS;
      const int first = in ? c->edges->first[slope][row] - LP_TILE_HALF_W - target.x0 : width;
      const int end = in ? c->edges->end[slope][row] - LP_TILE_HALF_W - target.x0 : width;
      for (int x = 0; x < width; ++x)
        if (x < first || x >= end)
          box[y * width + x] = 0xFFFFu;
    }
    for (int pass = 0; pass < 2; ++pass) {
      size_t at = (size_t)rows * 2u;
      for (int y = 0; y < rows; ++y) {
        const uint16_t *row = box + (size_t)y * (size_t)width;
        int end = width;
        for (start = 0; start < width && row[start] == 0xFFFFu; ++start)
          ;
        while (end > start && row[end - 1] == 0xFFFFu)
          --end;
        if (pass == 0) {
          count += (size_t)(end - start);
          continue;
        }
        made.cells[y * 2] = (uint16_t)start;
        made.cells[y * 2 + 1] = (uint16_t)(end - start);
        for (int x = start; x < end; ++x) {
          made.solid &= row[x] != 0xFFFFu;
          made.cells[at++] = row[x];
        }
      }
      if (pass == 0) {
        made.bytes = (uint32_t)(count * sizeof *made.cells);
        if ((made.cells = malloc(made.bytes)) == NULL) {
          free(box);
          return NULL;
        }
      }
    }
    free(box);
    free(s->cells);
    *s = made;
  }
  s->used = ++c->clock;
  return s;
}

static void lp_draw_tile_shape(uint16_t *fb, int stride, int fb_w,
                               const lp_tile_shape_t *s, int sx, int sy,
                               const uint16_t *pixels, int dim) {
  const uint16_t *texels = s->cells + (size_t)s->rows * 2u;
  for (int y = 0; y < s->rows; ++y) {
    const int count = s->cells[y * 2 + 1], py = sy + s->y + y;
    int x = sx + s->x + s->cells[y * 2], first = 0, end = count;
    const uint16_t *from = texels, *stop;
    uint16_t *dst;
    texels += count;
    if (py < LP_CLIP_TOP || py >= LP_CLIP_BOTTOM)
      continue;
    if (x < 0) first = -x;
    if (end > fb_w - x) end = fb_w - x;
    if (first >= end)
      continue;
    dst = fb + (ptrdiff_t)py * stride + x + first;
    stop = from + end;
    from += first;
    if (s->solid && !dim) {
      do
        *dst++ = pixels[*from++];
      while (from < stop);
    } else {
      for (; from < stop; ++from, ++dst)
        if (*from != 0xFFFFu)
          *dst = dim ? lp_dim_565(pixels[*from]) : pixels[*from];
    }
  }
}

/* Draws a tile whose corners are not all at its own elevation. */
static void lp_draw_tile_mesh(lp_cache_t *cache, uint16_t *fb, int stride,
                              int fb_w, const ps2_scn_tile_t *t, const float h[4],
                              int sx, int sy, const drs_bitmap_t *bm,
                              int terrain, uint16_t flat, int dim) {
  const lp_mesh_target_t target = {
      .fb = fb + LP_CLIP_TOP * stride, .stride = stride, .x1 = fb_w - 1,
      .y0 = LP_CLIP_TOP, .y1 = LP_CLIP_BOTTOM - 1, .bm = bm, .flat = flat,
      .dim = dim, .mode = bm != NULL ? LP_MESH_TILE : LP_MESH_FLAT};
  const lp_tile_shape_t *shape =
      bm != NULL ? lp_tile_shape(cache, t, h, cache->ter_mask[terrain], bm, terrain)
                 : NULL;
  if (shape != NULL)
    lp_draw_tile_shape(fb, stride, fb_w, shape, sx, sy, bm->pixels, dim);
  else
    lp_mesh_tile(&target, t, h, sx, sy);
}

/* A flat tile whose neighbours are flat at its elevation has four corners at
 * that elevation, without working out every slope around it. */
static int lp_tile_level(const ps2_scn_map_t *map, int tx, int ty) {
  const uint8_t elevation = map->tiles[ty * map->width + tx].elevation;
  int x0 = tx > 0 ? tx - 1 : 0, x1 = tx + 1 < map->width ? tx + 1 : tx;
  int y0 = ty > 0 ? ty - 1 : 0, y1 = ty + 1 < map->height ? ty + 1 : ty;
  for (int y = y0; y <= y1; ++y)
    for (int x = x0; x <= x1; ++x) {
      const ps2_scn_tile_t *t = &map->tiles[y * map->width + x];
      if (t->f04 != 0 || t->elevation != elevation)
        return 0;
    }
  return 1;
}

/* 1378C0 and ps2_live_world_seen for many tiles inside the map: whether the
 * player has a valid view does not depend on the tile. */
typedef struct {
  const uint32_t *tiles; /* NULL: `value` everywhere */
  uint32_t visible, explored;
  int32_t width, height, value, fogged, revealed;
} lp_sight_t;

static lp_sight_t lp_sight(const ps2_live_world_t *w) {
  const ps2_visibility_t *vis = w->visibility[w->active_player];
  lp_sight_t s = {.value = 0x0F, .fogged = ps2_live_world_seen(w, 0x80)};
  if (vis == NULL)
    return s;
  if (ps2_func_1378C0(vis, 0, 0) < 0) {
    s.value = -1;
    return s;
  }
  s.tiles = vis->registry->visibility_tiles;
  s.width = vis->width;
  s.height = vis->height;
  s.revealed = w->object_audio_view.map_f8ECD != 0;
  s.visible = vis->owner->fog_visible_mask;
  s.explored = vis->owner->fog_explored_mask;
  return s;
}

static inline int32_t lp_sight_tile(const lp_sight_t *s, int x, int y) {
  uint32_t flags;
  if (s->tiles == NULL)
    return s->value;
  flags = s->tiles[y * s->width + x];
  return (flags & s->visible) != 0 ? 0x0F : (flags & s->explored) != 0 ? s->fogged : 0;
}

/* 321020: the neighbours of a tile that lie outside what `mask` marks. */
static unsigned lp_sight_beyond(const lp_sight_t *s, int x, int y, uint32_t mask,
                                int map_edge) {
  static const struct { int8_t x, y; uint8_t bit; } around[8] = {
      {-1, 0, 0x10}, {0, 1, 0x20}, {1, 0, 0x40}, {0, -1, 0x80},
      {-1, -1, 1},   {-1, 1, 2},   {1, 1, 4},    {1, -1, 8}};
  unsigned bits = 0;
  for (int i = 0; i < 8; ++i) {
    const int nx = x + around[i].x, ny = y + around[i].y;
    if (nx < 0 || ny < 0 || nx >= s->width || ny >= s->height) {
      if (map_edge && i < 4)
        bits |= around[i].bit;
    } else if ((s->tiles[ny * s->width + nx] & mask) == 0)
      bits |= around[i].bit;
  }
  return bits;
}

static void lp_edge_draw(const uint16_t *code, uint16_t *fb, int stride, int fb_w,
                         int x0, int y, int dim) {
  for (; *code != LP_EDGE_END; ++code) {
    int first = x0 + (*code & 63), last = x0 + (*code >> 6 & 63);
    uint16_t *row;
    y += *code >> 12;
    if (y >= LP_CLIP_BOTTOM)
      return;
    if (y < LP_CLIP_TOP)
      continue;
    if (first < 0) first = 0;
    if (last >= fb_w) last = fb_w - 1;
    row = fb + (ptrdiff_t)y * stride;
    if (dim)
      for (; first <= last; ++first)
        row[first] = lp_dim_565(row[first]);
    else
      for (; first <= last; ++first)
        row[first] = 0;
  }
}

/* 31EEC0: over a tile just drawn, the fog that comes in from the tiles that
 * are not seen and the black from the ones not explored. */
static void lp_tile_edges(const lp_cache_t *cache, const lp_sight_t *s, uint16_t *fb,
                          int stride, int fb_w, const ps2_scn_tile_t *t, int tx, int ty,
                          int32_t v, const float h[4], int sx, int sy) {
  const lp_edges_t *e = cache->edges;
  const int foggy = v == 0x0F && s->fogged == 0x80;
  unsigned fog = 0, black = 0;
  int slope, top;
  if (e == NULL || s->tiles == NULL)
    return;
  if (tx > 0 && ty > 0 && tx + 1 < s->width && ty + 1 < s->height) {
    /* Nearly every tile is inside both. */
    const uint32_t *p = s->tiles + ty * s->width + tx;
    const int down = s->width;
    const uint32_t all = p[-1] & p[1] & p[-down - 1] & p[-down] & p[-down + 1] &
                         p[down - 1] & p[down] & p[down + 1];
    if (((all & s->visible) != 0 || !foggy) && ((all & s->explored) != 0 || s->revealed))
      return;
  }
  if (foggy)
    fog = e->index[lp_sight_beyond(s, tx, ty, s->visible, 0)];
  if (!s->revealed)
    black = e->index[lp_sight_beyond(s, tx, ty, s->explored, 1)];
  if (fog == 0 && black == 0)
    return;
  if ((slope = lp_screen_slope(t, h, &top)) < 0)
    return;
  if (fog != 0)
    lp_edge_draw(e->codes + e->at[slope][fog][0], fb, stride, fb_w,
                 sx - LP_TILE_HALF_W, sy + top, 1);
  if (black != 0)
    lp_edge_draw(e->codes + e->at[slope][black][1], fb, stride, fb_w,
                 sx - LP_TILE_HALF_W, sy + top, 0);
}

static void render_terrain_layer(const ps2_live_world_t *w, lp_cache_t *cache,
                                 float cam_x,
                                 float cam_y, uint16_t *fb, int stride,
                                 int fb_w, int fb_h) {
  const ps2_scn_map_t *map = &w->map_copy;
  const lp_sight_t sight = lp_sight(w);
  int cx_i = (int)cam_x, cy_i = (int)cam_y;
  int min_x = cx_i - 18, max_x = cx_i + 18;
  int min_y = cy_i - 18, max_y = cy_i + 18;
  int sum;

  for (int y = 0; y < fb_h; ++y)
    memset(fb + (ptrdiff_t)y * stride, 0, (size_t)fb_w * sizeof *fb);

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
    int tx = min_x > min_y - sum ? min_x : min_y - sum;
    int tx_end = max_x < max_y - sum ? max_x : max_y - sum;
    for (; tx <= tx_end; ++tx) {
      int ty = sum + tx;
      int sx, sy;
      int32_t v;
      const ps2_scn_tile_t *t;
      uint16_t col;
      v = lp_sight_tile(&sight, tx, ty);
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
        if (cache != NULL && rt >= 0 &&
            (tex = lp_mixed_tile(cache, w, tx, ty, rt)) == NULL &&
            lp_get_terrain(cache, rt, w->terrain_slp[rt]) != NULL)
          tex = lp_terrain_tile(cache, rt, tx, ty);
        if (lp_tile_level(map, tx, ty)) {
          h[0] = h[1] = h[2] = h[3] = (float)t->elevation;
        } else for (int i = 0; i < 4; ++i) {
          h[i] = lp_vertex_height(map, tx + (i & 1), ty + (i >> 1));
          sloped |= h[i] != (float)t->elevation;
        }
        if (tex != NULL) {
          if (sloped)
            lp_draw_tile_mesh(cache, fb, stride, fb_w, t, h, sx, sy,
                              tex, rt, 0, v == 0x80);
          else
            draw_iso_texture(fb, stride, fb_w, sx, sy, tex,
                             cache->ter_mask[rt] != 0
                                 ? &cache->tile_masks[cache->ter_mask[rt] - 1]
                                 : NULL,
                             v == 0x80);
          lp_tile_edges(cache, &sight, fb, stride, fb_w, t, tx, ty, v, h, sx, sy);
          continue;
        }
        col = terrain_color_565(t->terrain, t->elevation, (uint8_t)v,
                                (tx + ty) & 1);
        if (sloped) {
          lp_draw_tile_mesh(cache, fb, stride, fb_w, t, h, sx, sy, NULL, -1, col,
                            0);
          continue;
        }
      }
      draw_iso_diamond(fb, stride, fb_w, fb_h, sx, sy, col);
    }
  }
  if (cache != NULL)
    cache->mix_keep = NULL;
}

static void blit_lp_bitmap(uint16_t *fb, int stride, int fb_w, int ox, int oy,
                           const drs_bitmap_t *bm, int dim, int flip) {
  const int w = (int)bm->w, step = flip ? -1 : 1;
  int x0 = flip ? ox - (w - 1 - bm->hx) : ox - bm->hx;
  int y0 = oy - bm->hy;
  int first = x0 < 0 ? -x0 : 0, end = w < fb_w - x0 ? w : fb_w - x0;
  int sy = y0 < LP_CLIP_TOP ? LP_CLIP_TOP - y0 : 0;
  int last = (int)bm->h < LP_CLIP_BOTTOM - y0 ? (int)bm->h : LP_CLIP_BOTTOM - y0;
  if (first >= end)
    return;
  for (; sy < last; ++sy) {
    int marks = first == 0;
    const uint16_t *src = bm->pixels + (size_t)sy * bm->tex_w +
                          (flip ? w - 1 - first : first);
    uint16_t *dst = fb + (ptrdiff_t)(y0 + sy) * stride + x0 + first;
    uint16_t *const stop = dst + (end - first);
    while (dst < stop) {
      uint16_t p = *src;
      /* Both marks have green bit 0 set and bits 2 and up clear. */
      if ((p & (LP_PX_GREEN & ~0x0040u)) != LP_PX_CLEAR) {
        marks = 1;
        do {
          *dst++ = dim ? lp_dim_565(p) : p;
          src += step;
        } while (dst < stop &&
                 ((p = *src) & (LP_PX_GREEN & ~0x0040u)) != LP_PX_CLEAR);
      } else if ((p & LP_PX_GREEN) == LP_PX_CLEAR) {
        /* A clipped row may start inside a run, whose marks do not apply. */
        const int n = marks ? (int)lp_px_run_length(p) : 1;
        src += flip ? -n : n;
        dst += n;
      } else {
        marks = 1;
        *dst = lp_dim_565(*dst);
        ++dst;
        src += step;
      }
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
  /* 25E640/25EB10 draw nothing for a frame the bitmap does not have; some
   * graphics declare more frames than they ship. */
  if (mapped.index < 0 || (uint32_t)mapped.index >= b->frames)
    return 0;
  idx = (unsigned)mapped.index;
  *flip = mapped.mirror != 0;
  f = lp_get_frame(cache, b, idx, team);
  if (f == NULL) {
    lp_render_error("could not decode graphic SLP %ld frame %u (%lu bytes free)\n",
            (long)g->slp_id, idx, (unsigned long)ps2_memory_free_bytes());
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
    blit_lp_bitmap(fb, stride, fb_w, sx, sy, &f->bm, vis == 0x80, flip);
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
    for (int x = min_x > min_y - depth ? min_x : min_y - depth,
             end = max_x < max_y - depth ? max_x : max_y - depth;
         x <= end; ++x) {
      int y = depth + x, vis;
      size_t index;
      const ps2_scn_tile_t *tile;
      index = (size_t)y * (size_t)map->width + (size_t)x;
      if (world->tile_heads[index] == NULL)
        continue;
      tile = &map->tiles[index];
      vis = visibility != NULL ? ps2_func_1378C0(visibility, x, y) : 0x0F;
      vis = ps2_live_world_seen(w, vis);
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

enum { LP_MM_CLIFFS = 3 };

/* 309500: farms and the places of the resources, only in the economy view. */
static int lp_minimap_economy(int id) {
  return id == 0x32 || id == 0x3B || id == 0x30 || id == 0x41 || id == 0x7E;
}

/* When 307B80 draws an object: 0 Gaia, 1 the others, 2 ours, LP_MM_CLIFFS, or
 * -1. No look at the state, as 309500: a gold mine spends it in 3. */
static int lp_minimap_turn(const ps2_live_world_t *w, const ps2_object_t *o) {
  int p;
  if (o == NULL || o->master == NULL || o->f1C != NULL || o->state >= 7)
    return -1;
  if (o->master->f76 == 4)
    return LP_MM_CLIFFS;
  if (o->master->f76 == 0 && !lp_minimap_economy(o->master->id))
    return -1;
  p = o->owner != NULL ? o->owner->number : 0;
  return p == 0 ? 0 : p == w->active_player ? 2 : 1;
}

/* Objects are far apart in memory: the visit that makes the draw list also
 * marks those of the minimap, which then need not look for them. */
static inline void lp_minimap_mark_object(const ps2_live_world_t *w, lp_cache_t *cache,
                                          int32_t i, const ps2_object_t *o) {
  const int turn = i < LP_MM_MARK_BITS ? lp_minimap_turn(w, o) : -1;
  if (turn >= 0)
    cache->minimap_marks[turn][i / 32] |= UINT32_C(1) << (i % 32);
}

static void lp_minimap_clear_marks(lp_cache_t *cache) {
  memset(cache->minimap_marks, 0, sizeof cache->minimap_marks);
}

static void lp_minimap_mark(const ps2_live_world_t *w, lp_cache_t *cache) {
  lp_minimap_clear_marks(cache);
  for (int32_t i = 0; i < w->registry.capacity && i < LP_MM_MARK_BITS; ++i)
    lp_minimap_mark_object(w, cache, i, w->registry.objects[i]);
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

  if (!picking) {
    lp_minimap_clear_marks(cache);
    cache->minimap_marked = 1;
  }
  for (i = 0; i < w->registry.capacity; ++i) {
    const ps2_object_t *o = w->registry.objects[i];
    ps2_object_screen_anchors_t screen;
    ps2_object_draw_plan_t plan;
    int sx, sy;
    /* The original draws through the map tiles; whoever is inside a building
     * or a ship is on none. */
    if (o == NULL || o->master == NULL || o->f1C != NULL)
      continue;
    if (!picking)
      lp_minimap_mark_object(w, cache, i, o);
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
    if (ps2_live_world_is_mobile(o) &&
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
    if ((pixel & LP_PX_GREEN) != LP_PX_CLEAR &&
        (pixel & LP_PX_GREEN) != LP_PX_SHADOW) {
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

/* The tiles that a map whose rows are one pixel high shows, row by row. */
static int lp_minimap_tiles_build(lp_cache_t *cache) {
  const lp_minimap_geometry_t *g = &cache->minimap;
  int32_t count = 0;
  free(cache->minimap_tiles);
  cache->minimap_tiles = NULL;
  if (g->pixel_height != 1)
    return 0;
  for (int pass = 0; pass < 2; ++pass) {
    count = 0;
    for (int row = 0; row < LP_MM_H; ++row) {
      const lp_minimap_diagonal_t *d = &g->diagonals[g->rows[row].diagonal];
      const float scale = d->forward < 1.0f ? d->forward : d->inverse;
      cache->minimap_first[row] = count;
      if (d->row != row)
        continue; /* the same diagonal belongs to a later row */
      for (int n = 0; d->x0 + n < g->width && d->y0 + n < g->height; ++n) {
        if (d->forward < 1.0f) {
          float mapped = d->forward * (float)n;
          if (mapped - (float)ps2_func_123350(mapped) >= d->forward)
            continue;
        }
        if (pass == 1)
          cache->minimap_tiles[count] = (lp_minimap_tile_t){
              (uint8_t)n, (uint8_t)(g->rows[row].left +
                                    ps2_func_123350(scale * (float)n))};
        ++count;
      }
    }
    cache->minimap_first[LP_MM_H] = count;
    if (pass == 0 &&
        (cache->minimap_tiles =
             malloc((size_t)count * sizeof *cache->minimap_tiles)) == NULL) {
      lp_render_error("could not allocate the minimap tiles\n");
      return -1;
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

/* 308A70: two crossed lines of 2 * radius + 1. */
static void lp_minimap_cross(uint16_t *fb, int stride, int fb_w, int fb_h,
                            const lp_minimap_geometry_t *g, int tx, int ty,
                            int radius, uint16_t color) {
  const int right = fb_w < LP_MM_X + LP_MM_W ? fb_w : LP_MM_X + LP_MM_W;
  const int bottom = fb_h < LP_MM_Y + LP_MM_H ? fb_h : LP_MM_Y + LP_MM_H;
  int px, py;
  lp_native_minimap_project(g, tx, ty, &px, &py);
  for (int k = -radius; k <= radius; ++k) {
    const int y = py + k;
    if (y < LP_MM_Y || y >= bottom)
      continue;
    if (px + k >= LP_MM_X && px + k < right)
      fb[y * stride + px + k] = color;
    if (px - k >= LP_MM_X && px - k < right)
      fb[y * stride + px - k] = color;
  }
}

/* The byte +0x18 of each colour of the data (0 is Gaia), and what the combat
 * view 489A70 puts in its place while the unit attacks. */
static const uint8_t lp_minimap_color[9] = {0xFF, 0xF2, 0x24, 0xF1, 0xF3,
                                            0xFB, 0xFC, 0x85, 0x54};
static const uint8_t lp_minimap_combat[9] = {0xFF, 0x11, 0x22, 0x33, 0x40,
                                             0x61, 0x71, 0x80, 0x50};

/* 307B80 and 309500: how the minimap shows an object. Colour, or -1 when it
 * does not; its radius goes to *radius. */
static int lp_minimap_object(const ps2_live_world_t *w, const ps2_object_t *o,
                             int mode, int flash, int *radius) {
  const ps2_object_master_t *m = o->master;
  const int p = o->owner != NULL ? o->owner->number : 0;
  const int own = p == w->active_player;
  int color, kind = m->f76;
  if (p == 0) {
    static const uint8_t resources[] = {5, 0x1F, 0x21}, animals[] = {7, 9, 0x3A, 10};
    color = -1;
    if (m->unit_class == 0x20)
      color = 0x43; /* gold */
    else if (m->unit_class == 0x2A)
      color = 0xFF; /* relics */
    else if (m->unit_class == 8)
      color = 0x83; /* stone */
    for (unsigned k = 0; k < sizeof resources; ++k)
      if (m->unit_class == resources[k])
        color = 0xA9;
    for (unsigned k = 0; k < sizeof animals; ++k)
      if (m->unit_class == animals[k] && (animals[k] != 10 || mode == 0))
        color = 0xA9;
    if (mode == DC_LIVE_MINIMAP_COMBAT || (color < 0 && mode != 0))
      return -1;
    if (color < 0)
      color = 0xFF;
  } else {
    const int id = lp_player_color(w, p);
    color = lp_minimap_color[id >= 0 && id < 9 ? id : 0];
    if (m->id == 0x112 && !own)
      return -1;
    if (mode == DC_LIVE_MINIMAP_ECONOMY) {
      if (m->id == 0x32) {
        color = 0x4E;
      } else if (m->id != 0x54 && m->id != 0x2D) {
        const int c = m->unit_class;
        if (!own || (m->id != 0x80 && m->id != 0xCC && c != 4 && c != 0x15 && c != 2) ||
            !flash || !ps2_live_world_unit_idle(o))
          return -1;
      }
    } else if (mode == DC_LIVE_MINIMAP_COMBAT) {
      const int ally = own || w->players[w->active_player].relations[p] == 1;
      const int war = m->f77 == 4;
      if (m->id == 0xFA || m->id == 0x215 || (ally && m->id == 0x7D) ||
          (own && (war || m->unit_class == 0x14 ||
                   (m->type == GENIE_UNIT_BUILDING && (m->f1A8 & 1) != 0 &&
                    ps2_live_world_troops_inside(o) > 0)))) {
        if (flash && ps2_live_world_unit_fighting(o))
          color = lp_minimap_combat[id >= 0 && id < 9 ? id : 0];
      } else if (!own && war) {
        uint8_t state = 0;
        if (ally && ps2_func_13AF70(o, &state) >= 0 && state == 0xC)
          color = (color + 3) & 0xFF;
      } else {
        return -1;
      }
    }
  }
  if (kind == 0 && mode == DC_LIVE_MINIMAP_ECONOMY && lp_minimap_economy(m->id))
    kind = 2;
  if (kind < 1 || kind > 3)
    return -1;
  *radius = kind == 1 ? 1 : 2;
  return color;
}

/* 1A3C60: the ground around a cliff has the colour of the cliff. */
static int lp_minimap_cliff(const ps2_live_world_t *w, const lp_minimap_geometry_t *g,
                            const ps2_object_t *o, uint16_t color, uint16_t *mini,
                            int stride, int clip_w, int clip_h) {
  const ps2_visibility_t *vis = w->visibility[w->active_player];
  const int x = ps2_func_123350(o->x), y = ps2_func_123350(o->y);
  for (int ty = y - 1; ty <= y + 1; ++ty)
    for (int tx = x - 1; tx <= x + 1; ++tx) {
      const lp_minimap_diagonal_t *d;
      float mapped;
      int px, py, v;
      if (tx < 0 || ty < 0 || tx >= g->width || ty >= g->height)
        continue;
      d = &g->diagonals[ty + g->width - 1 - tx];
      mapped = d->forward * (float)(tx < ty ? tx : ty);
      if (!d->selected || (d->forward < 1.0f &&
                           mapped - (float)ps2_func_123350(mapped) >= d->forward))
        continue;
      v = ps2_live_world_seen(w, vis != NULL ? ps2_func_1378C0(vis, tx, ty) : 0x0F);
      if (v < 0)
        return -1;
      if (v == 0)
        continue;
      lp_native_minimap_project(g, tx, ty, &px, &py);
      fill_rect_565(mini, stride, clip_w, clip_h, px - LP_MM_X, py - LP_MM_Y,
                    d->pixel_width, g->pixel_height, color);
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
  const lp_sight_t sight = lp_sight(w);
  const ps2_object_player_t *active = &w->players[w->active_player];
  lp_minimap_geometry_t *g = &cache->minimap;
  int mw = map->width, mh = map->height;
  int clip_w = fb_w - LP_MM_X, clip_h = fb_h - LP_MM_Y;
  int32_t i;
  float cx[4], cy[4];
  static const int corner_x[4] = {0, DC_LIVE_SCREEN_W, DC_LIVE_SCREEN_W, 0};
  static const int corner_y[4] = {LP_CLIP_TOP, LP_CLIP_TOP, LP_CLIP_BOTTOM,
                                  LP_CLIP_BOTTOM};

  const int mode = cache->minimap_mode;
  const int flash = w->panel_time_ms / 0x14C % 2 != 0;
  uint16_t *mini;
  if (clip_w <= 0 || clip_h <= 0) {
    lp_render_error("framebuffer missing minimap window\n");
    return -1;
  }
  if (g->width != mw || g->height != mh || mw <= 0 || mh <= 0) {
    if (lp_minimap_geometry_build(g, map) < 0)
      return -1;
    if (lp_minimap_tiles_build(cache) < 0) {
      memset(g, 0, sizeof *g);
      return -1;
    }
  }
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
  /* Only one diagonal of tiles is drawn per row. When rows are one pixel high
   * they never overlap, so each diagonal can be walked on its own. */
  for (int row = 0; g->pixel_height == 1 && row < clip_h; ++row) {
    const lp_minimap_diagonal_t *d = &g->diagonals[g->rows[row].diagonal];
    const lp_minimap_tile_t *m = cache->minimap_tiles + cache->minimap_first[row];
    const lp_minimap_tile_t *end = cache->minimap_tiles + cache->minimap_first[row + 1];
    uint16_t *line = mini + (ptrdiff_t)row * stride;
    int same = -1;
    uint16_t color = 0;
    for (; m < end; ++m) {
      const ps2_scn_tile_t *t;
      const int32_t v = lp_sight_tile(&sight, d->x0 + m->step, d->y0 + m->step);
      int kind, x = m->x, stop = m->x + d->pixel_width;
      if (v < 0) {
        lp_render_error("invalid minimap visibility tile\n");
        return -1;
      }
      if (v == 0)
        continue;
      t = &map->tiles[(d->y0 + m->step) * mw + d->x0 + m->step];
      kind = t->terrain | t->elevation << 8 | v << 16;
      if (kind != same) {
        same = kind;
        color = terrain_color_565(t->terrain, t->elevation, (uint8_t)v, 0);
      }
      if (stop > clip_w)
        stop = clip_w;
      do {
        if (x < stop)
          line[x] = color;
      } while (++x < stop);
    }
  }
  for (int ty = 0; g->pixel_height != 1 && ty < mh; ++ty) {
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
      v = lp_sight_tile(&sight, tx, ty);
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

  if (!cache->minimap_marked)
    lp_minimap_mark(w, cache);
  cache->minimap_marked = 0;
  /* The order of 307B80: cliffs, Gaia, events, the others, ours. */
  for (int pass = -1; pass < 3; ++pass) {
    const uint32_t *marks = cache->minimap_marks[pass < 0 ? LP_MM_CLIFFS : pass];
    if (pass == 1 &&
        lp_draw_minimap_events(w, g, cache->lut, fb, stride, fb_w, fb_h) < 0)
      return -1;
    for (i = 0; i < w->registry.capacity; ++i) {
      const ps2_object_t *o;
      int p, v, color, radius, tx, ty;
      if (i < LP_MM_MARK_BITS) {
        if (marks[i / 32] == 0) {
          i |= 31;
          continue;
        }
        if ((marks[i / 32] & (UINT32_C(1) << (i % 32))) == 0)
          continue;
      }
      o = w->registry.objects[i];
      p = lp_minimap_turn(w, o);
      if (p != (pass < 0 ? LP_MM_CLIFFS : pass))
        continue;
      if (pass < 0) {
        if (lp_minimap_cliff(w, g, o, cache->lut[o->master->f78], mini, stride,
                             clip_w, clip_h) < 0)
          return -1;
        continue;
      }
      /* 309500: under the fog only what stays drawn on the map. */
      v = ps2_live_world_seen(w, ps2_func_197F40(o, active));
      if (v != 0x0F && (v <= 0 || o->master->f57 == 0))
        continue;
      tx = ps2_func_123350(o->x);
      ty = ps2_func_123350(o->y);
      if (tx < 0 || ty < 0 || tx >= mw || ty >= mh)
        continue;
      color = lp_minimap_object(w, o, mode, flash, &radius);
      /* 307B80 leaves our units that fight in the colour of their master. */
      if (color >= 0 && pass == 2 && mode != DC_LIVE_MINIMAP_ECONOMY &&
          ps2_func_26AD20(o, 0x10))
        color = o->master->f78;
      if (color >= 0)
        lp_minimap_cross(fb, stride, fb_w, fb_h, g, tx, ty, radius, cache->lut[color]);
      /* 307B80 ends with the own flares, blinking. */
      if (pass == 2 && o->master->id == 0x112)
        lp_minimap_cross(fb, stride, fb_w, fb_h, g, tx, ty, 4,
                        cache->lut[flash ? 0xFF : 0x45]);
    }
  }
  for (i = 0; i < w->selected_count; ++i) {
    const ps2_object_t *o = ps2_func_332E60(&w->registry, w->selected_ids[i]);
    int tx, ty;
    if (o == NULL || o->master == NULL || o->f1C != NULL)
      continue;
    tx = ps2_func_123350(o->x);
    ty = ps2_func_123350(o->y);
    if (o->master->f76 != 0 && !(o->owner == active && ps2_func_26AD20(o, 0x10)) && tx >= 0 && ty >= 0 && tx < mw && ty < mh)
      lp_minimap_cross(fb, stride, fb_w, fb_h, g, tx, ty, o->master->f76 == 1 ? 1 : 2,
                      cache->lut[0xFF]);
    if ((o->master->f77 == 2 || o->master->f77 == 10) && o->f15B != 0) {
      tx = ps2_func_123350(o->f15C);
      ty = ps2_func_123350(o->f160);
      if (tx >= 0 && ty >= 0 && tx < mw && ty < mh)
        lp_minimap_cross(fb, stride, fb_w, fb_h, g, tx, ty, 2, cache->lut[0xFF]);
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
  } else if (dialog == DC_LIVE_DIALOG_ERROR) {
    /* Centred under the notice, below its 110..330 text box. */
    *x = (DC_LIVE_SCREEN_W - DC_LIVE_DIALOG_BTN_W) / 2;
    *y = 340;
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
  } else if (dialog == DC_LIVE_DIALOG_SCREEN) {
    static const int places[7][4] = { /* 1D9EEC0 */
        {0x104, 0x7C, 0x78, 24}, {0x130, 0xA0, 32, 32}, {0x130, 0x100, 32, 32},
        {0x100, 0xD0, 32, 32}, {0x160, 0xD0, 32, 32}, {0xB4, 0x130, 0x78, 24},
        {0x154, 0x130, 0x78, 24}};
    *x = places[row][0];
    *y = places[row][1];
    *w = places[row][2];
    *h = places[row][3];
    if (row == 0) { /* wider for a label that needs it */
      const int need = ps2_ui_text_width(2, ps2_ui_string(0x260E)) + 16;
      if (need > *w) {
        *x -= (need - *w) / 2;
        *w = need;
      }
    }
    return;
  } else if (dialog == DC_LIVE_DIALOG_DIPLOMACY) {
    static const int buttons[4][4] = { /* as 1DA9510 places them */
        {0x1D4, 0x16B, 0x19, 0x19}, {0x40, 0x18A, 0x94, 24},
        {0xF6, 0x18A, 0x94, 24}, {0x1A6, 0x18A, 0x94, 24}};
    if (row < DC_LIVE_DIPLOMACY_ALLIED) {
      *x = row % 5 == 0 ? 0x176 : 0x1A2 + (row % 5 - 1) * 0x30;
      *y = 0x66 + row / 5 * 0x1E;
      *w = row % 5 == 0 ? 0x1E : 0x2E;
      *h = 0x18;
    } else if (row < DC_LIVE_DIPLOMACY_LIST) {
      *x = buttons[row - DC_LIVE_DIPLOMACY_ALLIED][0];
      *y = buttons[row - DC_LIVE_DIPLOMACY_ALLIED][1];
      *w = buttons[row - DC_LIVE_DIPLOMACY_ALLIED][2];
      *h = buttons[row - DC_LIVE_DIPLOMACY_ALLIED][3];
    } else { /* below the header; the open row moves it down */
      *x = 0x114 + 4 + (row - DC_LIVE_DIPLOMACY_LIST) * 0x20;
      *y = 100 + 4;
      *w = 0x1A;
      *h = 0x14;
    }
    return;
  } else if (dialog == DC_LIVE_DIALOG_GROUPING) {
    const int left = 162, top = 106;
    if (row == 14) {
      *x = left + 180; *y = top + 180;
      *w = 120; *h = 24;
    } else if (row == 0) { /* wider for a label that needs it */
      const int need = ps2_ui_text_width(2, ps2_ui_string(0xC387)) + 8;
      *x = left + 164; *y = top + 140;
      *w = need > 90 ? need : 90; *h = 30;
    } else if (row <= 9) {
      *x = left + 164 + ((row - 1) % 3) * 30;
      *y = top + 110 - ((row - 1) / 3) * 30;
      *w = *h = 30;
    } else {
      *w = 90; *h = 30;
      for (unsigned id = 0xC383; id <= 0xC386; ++id) {
        const int need = ps2_ui_text_width(2, ps2_ui_string(id)) + 8;
        if (need > *w)
          *w = need;
      }
      *x = left + 164 - *w; *y = top + 50 + (row - 10) * 30;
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
  case DC_LIVE_DIALOG_SCREEN:
    return 7;
  case DC_LIVE_DIALOG_MEMORY:
    return 4;
  case DC_LIVE_DIALOG_GROUPING:
    return 15;
  case DC_LIVE_DIALOG_SHORTCUTS:
    return 24;
  case DC_LIVE_DIALOG_DIPLOMACY:
    return DC_LIVE_DIPLOMACY_ITEMS;
  default:
    return 1;
  }
}

/* Whether an item of the diplomacy panel is there and can be used. */
static int lp_diplomacy_item(const dc_live_menu_t *menu, int item) {
  const int row = item / 5, column = item % 5 - 1;
  if (menu->diplomacy.popup >= 0)
    return item >= DC_LIVE_DIPLOMACY_LIST && item < DC_LIVE_DIPLOMACY_ITEMS;
  if (item >= DC_LIVE_DIPLOMACY_ALLIED)
    return item > DC_LIVE_DIPLOMACY_ALLIED ? item < DC_LIVE_DIPLOMACY_LIST
                                           : !menu->diplomacy.locked;
  if (item < 0 || row >= menu->player_count || menu->diplomacy.self[row])
    return 0;
  if (column < 0)
    return !menu->diplomacy.locked;
  /* 1DAD410 and its three sisters */
  return menu->diplomacy.market && menu->diplomacy.playing[row] &&
         menu->diplomacy.have[column] - menu->diplomacy.spent[column] > 0.0f;
}

static void lp_diplomacy_rect(const dc_live_menu_t *menu, int item, int *x, int *y,
                              int *w, int *h) {
  lp_dlg_button_rect(DC_LIVE_DIALOG_DIPLOMACY, item, x, y, w, h);
  if (item >= DC_LIVE_DIPLOMACY_LIST && menu->diplomacy.popup > 0)
    *y += menu->diplomacy.popup * 0x1E;
}

int dc_live_menu_hit(const dc_live_menu_t *menu, int x, int y) {
  int i;
  for (i = 0; i < lp_dlg_item_count(menu->dialog); ++i) {
    int bx, by, bw, bh;
    lp_dlg_button_rect(menu->dialog, i, &bx, &by, &bw, &bh);
    if (menu->dialog == DC_LIVE_DIALOG_DIPLOMACY) {
      if (!lp_diplomacy_item(menu, i))
        continue;
      lp_diplomacy_rect(menu, i, &bx, &by, &bw, &bh);
    }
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
           dialog == DC_LIVE_DIALOG_DIPLOMACY || dialog == DC_LIVE_DIALOG_SCREEN)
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
  if (dialog == DC_LIVE_DIALOG_DIPLOMACY) {
    for (i = LP_XIMG_DIPLOMACY; i < LP_XIMG_CONFIG; ++i)
      if (lp_ximg_get(cache, i) == NULL)
        goto missing;
    for (i = LP_XIMG_TRIBUTE; i < LP_XIMG_SCREEN_UP; ++i)
      if (lp_ximg_get(cache, i) == NULL)
        goto missing;
  }
  if (dialog == DC_LIVE_DIALOG_OPTIONS) {
    for (i = LP_XIMG_CONFIG; i < LP_XIMG_GROUP_HELP; ++i)
      if (lp_ximg_get(cache, i) == NULL)
        goto missing;
    if (lp_ximg_get(cache, LP_XIMG_MENU_HELP) == NULL)
      goto missing;
  }
  if (dialog == DC_LIVE_DIALOG_SCREEN)
    for (i = 0; i < 5; ++i) {
      static const int images[5] = {LP_XIMG_CONFIG, LP_XIMG_CONFIG_LEFT, LP_XIMG_CONFIG_RIGHT,
                                    LP_XIMG_SCREEN_UP, LP_XIMG_SCREEN_DOWN};
      if (lp_ximg_get(cache, images[i]) == NULL)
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
  if (DC_LABEL_PS2_HELP && help->px != NULL)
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
  const int left = 109, width = 422, bottom = 352;
  const int line_h = ps2_ui_font_height(3);
  /* Only whole lines: the first one was cut across the middle. */
  const int top = line_h > 0 ? bottom - (352 - 54) / line_h * line_h : 54;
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
  return lp_option_slider(row) || row == 0 || row == 2 || row == 6 || row == 7;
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
    else if (i == 7) /* 24D8: slow, normal, fast */
      snprintf(value, sizeof value, "%s",
               ps2_ui_string((unsigned)(0x24D9 + menu->options.game_speed)));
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
    if (DC_LABEL_PS2_HELP && help->px != NULL)
      lp_blit_img(cache, help, fb, stride, fb_w, fb_h, 0, 0, help->w, help->h,
                   34, 383);
  }
}

/* 1D9EEC0 Adjust Screen, with the guide lines of 1D9FA80. */
static void render_screen_dialog(const lp_cache_t *cache, const dc_live_menu_t *menu,
                                 uint16_t *fb, int stride, int fb_w, int fb_h) {
  static const int images[4] = {LP_XIMG_SCREEN_UP, LP_XIMG_SCREEN_DOWN, LP_XIMG_CONFIG_LEFT,
                                LP_XIMG_CONFIG_RIGHT};
  static const unsigned labels[3] = {0x260E, 4001, 4002};
  static const int lines[6] = {0x13F, 0xF, 0x26F, 0xDF, 0xF, 0x1AF};
  const lp_img_t *bg = &cache->img[LP_IMG_DLG_CHAT];
  if (bg->px != NULL)
    lp_blit_img(cache, bg, fb, stride, fb_w, fb_h, 0, 0, bg->w, bg->h, 0, 0);
  for (int i = 0; i < 6; ++i) {
    const uint16_t color = cache->lut[i % 3 == 0 ? 0xFF : 0x24];
    if (i < 3)
      fill_rect_565(fb, stride, fb_w, fb_h, lines[i], 0, 2, fb_h, color);
    else
      fill_rect_565(fb, stride, fb_w, fb_h, 0, lines[i], fb_w, 2, color);
  }
  lp_draw_text_centered(fb, stride, fb_w, fb_h, 2, 320, 0x40, ps2_ui_string(56000), 0);
  for (int i = 0; i < 7; ++i) {
    int x, y, w, h;
    lp_dlg_button_rect(DC_LIVE_DIALOG_SCREEN, i, &x, &y, &w, &h);
    lp_draw_button_image(cache, &cache->ximg[LP_XIMG_CONFIG], fb, stride, fb_w, fb_h, x, y, w, h,
                         i > 0 && i < 5 ? "" : ps2_ui_string(labels[i == 0 ? 0 : i - 4]),
                         i == menu->selected);
    if (i > 0 && i < 5) {
      const lp_img_t *image = &cache->ximg[images[i - 1]];
      if (image->px != NULL)
        lp_blit_img(cache, image, fb, stride, fb_w, fb_h, 0, 0, image->w, image->h,
                    x + (w - image->w) / 2, y + (h - image->h) / 2);
      if (i == menu->selected)
        draw_rect_outline(fb, stride, fb_w, fb_h, x + 3, y + 3, w - 6, h - 6, cache->lut[0x81]);
    }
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
                   ps2_ui_string(labels[i]), i == menu->selected);
  }
}

static ps2_score_summary_t lp_last_summary;

void dc_live_play_capture_summary(const ps2_live_world_t *w,
                                  ps2_score_summary_t *out) {
  ps2_live_world_score_summary(w, out);
  if (w == NULL || out == NULL || w->session == NULL || w->session->world == NULL)
    return;
  for (int p = 1; p < out->player_count && p < PS2_SCORE_MAX_PLAYERS; ++p)
    if (out->present[p])
      ps2_live_world_player_name(w, p, out->name[p], sizeof out->name[p]);
}

const ps2_score_summary_t *dc_live_play_summary(void) {
  return lp_last_summary.valid ? &lp_last_summary : NULL;
}

void dc_live_play_clear_summary(void) {
  memset(&lp_last_summary, 0, sizeof lp_last_summary);
}

/* Index (1..13) of a player's civilization, and its name (TRIBE string
 * 10230 + civ): the ones of the data are in English. */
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

static const char *lp_civ_text(const ps2_live_world_t *w, int player) {
  return ps2_ui_string(0x27F6u + (unsigned)lp_player_civ_of(w, player));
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
      {9865, 278, 84}, {9864, 366, 78}};
  int i;
  if (bg->px != NULL)
    lp_blit_img(cache, bg, fb, stride, fb_w, fb_h, 0, 0, bg->w, bg->h, 0, 0);
  lp_draw_text_centered(fb, stride, fb_w, fb_h, 2, 320, 24,
                        ps2_ui_string(9851), 0);
  for (i = 0; i < 4; ++i) {
    char header[96]; /* "diplomatica" in Spanish is wider than its column */
    ps2_ui_hyphenate(1, headers[i].width, ps2_ui_string(headers[i].id), header, sizeof header);
    ps2_ui_draw_text_box(&surf, 1, headers[i].x, 53, headers[i].width,
                         ps2_ui_text_lines(1, headers[i].width, header) * ps2_ui_font_height(1),
                         header, PS2_ALIGN_LEFT, 0, 1, fg, shade);
  }
  for (i = 0; i < menu->player_count; ++i) {
    const int player = menu->players[i], y = 104 + i * 30;
    const ps2_object_civ_t *civ = world->session->player_civ[player];
    char name[PS2_SCORE_NAME_SIZE];
    ps2_live_world_player_name(world, player, name, sizeof name);
    ps2_ui_draw_text_box(&surf, 1, 32, y, 140, 30, name,
                         PS2_ALIGN_LEFT, 0, 0,
                         player_color_565(lp_player_color(world, player)), shade);
    if (civ != NULL)
      ps2_ui_draw_text_box(&surf, 1, 174, y, 120, 20, lp_civ_text(world, player),
                           PS2_ALIGN_LEFT, 0, 0, fg, shade);
    if (player == world->active_player)
      continue;
    {
      const unsigned relation = world->diplomacy[player][world->active_player];
      const lp_img_t *icon = &cache->ximg[LP_XIMG_DIPLOMACY_RECIPROCAL +
                                          (relation == 0 ? 0 : relation == 1 ? 1 : 2)];
      lp_blit_img(cache, icon, fb, stride, fb_w, fb_h, 0, 0, icon->w, icon->h, 308, y);
    }
    for (int column = 0; column < 5; ++column) {
      static const int resource[4] = {0, 2, 3, 1}; /* frames of 0xC62C */
      const int item = i * 5 + column, usable = lp_diplomacy_item(menu, item);
      const float amount = column > 0 ? menu->diplomacy.tribute[i][column - 1] : 0.0f;
      const lp_img_t *icon;
      int bx, by, bw, bh;
      if (column > 0 && (!menu->diplomacy.market || !menu->diplomacy.playing[i]))
        break;
      lp_diplomacy_rect(menu, item, &bx, &by, &bw, &bh);
      lp_draw_button(cache, fb, stride, fb_w, fb_h, bx, by, bw, bh, "",
                     item == menu->selected);
      icon = &cache->ximg[column == 0 ? LP_XIMG_DIPLOMACY +
                          (menu->diplomacy.stance[i] == 0 ? 0 :
                           menu->diplomacy.stance[i] == 1 ? 1 : 2)
                          : LP_XIMG_TRIBUTE + resource[column - 1] + (amount > 0.0f ? 4 : 0)];
      lp_blit_img(cache, icon, fb, stride, fb_w, fb_h, 0, 0, icon->w, icon->h,
                  column == 0 ? bx + (bw - icon->w) / 2 : bx + 2, by + (bh - icon->h) / 2);
      if (amount > 0.0f) {
        snprintf(name, sizeof name, "%d", (int)ps2_func_123350(amount));
        ps2_ui_draw_text_box(&surf, 1, bx, by + 5, bw - 3, 16, name, PS2_ALIGN_RIGHT,
                             0, 0, fg, shade);
      }
      if (item == menu->selected)
        draw_rect_outline(fb, stride, fb_w, fb_h, bx, by, bw, bh,
                          rgb_to_565(255, 255, 0));
      if (!usable && column == 0) /* the teams are locked */
        draw_rect_outline(fb, stride, fb_w, fb_h, bx, by, bw, bh, shade);
    }
  }
  if (menu->diplomacy.market) {
    char text[64];
    snprintf(text, sizeof text, ps2_ui_string(9856),
             (int)ps2_func_123350(menu->diplomacy.rate * 100.0f));
    if (menu->diplomacy.rate > 0.0f)
      ps2_ui_draw_text_box(&surf, 1, 0x1B6, 0x40, 0xB4, 0x20, text, PS2_ALIGN_LEFT, 0, 1,
                           fg, shade);
    for (i = 0; i < menu->player_count; ++i)
      for (int k = 0; menu->diplomacy.self[i] && k < 4; ++k) {
        const float left = menu->diplomacy.have[k] - menu->diplomacy.spent[k];
        snprintf(text, sizeof text, "%d", (int)ps2_func_123350(left < 0.0f ? 0.0f : left));
        ps2_ui_draw_text_box(&surf, 1, 0x1A0 + k * 0x30, 0x6E + i * 0x1E, 0x30, 16, text,
                             PS2_ALIGN_LEFT, 0, 0, fg, shade);
      }
  } else
    ps2_ui_draw_text_box(&surf, 1, 0x1A4, 0x69, 200, 0x32, ps2_ui_string(9863),
                         PS2_ALIGN_LEFT, 0, 1, fg, shade);
  for (i = DC_LIVE_DIPLOMACY_ALLIED; i <= DC_LIVE_DIPLOMACY_CANCEL; ++i) {
    static const uint16_t labels[4] = {0, 4001, 9859, 4002};
    int bx, by, bw, bh;
    lp_diplomacy_rect(menu, i, &bx, &by, &bw, &bh);
    lp_draw_button(cache, fb, stride, fb_w, fb_h, bx, by, bw, bh,
                   labels[i - DC_LIVE_DIPLOMACY_ALLIED] != 0
                       ? ps2_ui_string(labels[i - DC_LIVE_DIPLOMACY_ALLIED])
                       : menu->diplomacy.allied ? "X" : "",
                   i == menu->selected);
  }
  ps2_ui_draw_text_box(&surf, 1, 0x1EC, 0x164, 0x6C, 0x28, ps2_ui_string(0x2681),
                       PS2_ALIGN_LEFT, 0, 1, fg, shade);
  if (menu->diplomacy.popup >= 0) {
    static const int stances[3] = {2, 1, 0};
    const int y = 100 + menu->diplomacy.popup * 0x1E;
    fill_rect_565(fb, stride, fb_w, fb_h, 0x114, y, 0x62, 0x1C, shade);
    for (i = 0; i < 3; ++i) {
      const lp_img_t *icon = &cache->ximg[LP_XIMG_DIPLOMACY + stances[i]];
      int bx, by, bw, bh;
      lp_diplomacy_rect(menu, DC_LIVE_DIPLOMACY_LIST + i, &bx, &by, &bw, &bh);
      lp_blit_img(cache, icon, fb, stride, fb_w, fb_h, 0, 0, icon->w, icon->h,
                  bx + (bw - icon->w) / 2, by + (bh - icon->h) / 2);
      if (menu->selected == DC_LIVE_DIPLOMACY_LIST + i)
        draw_rect_outline(fb, stride, fb_w, fb_h, bx - 1, by - 1, bw + 2, bh + 2,
                          rgb_to_565(255, 255, 0));
    }
  }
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
  if (DC_LABEL_PS2_HELP)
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
  draw_rect_outline(fb, stride, fb_w, fb_h, 254 + 40 * menu->minimap_mode, 285, 44, 37, 0);
  draw_rect_outline(fb, stride, fb_w, fb_h, 255 + 40 * menu->minimap_mode, 286, 42, 35,
                     cache->lut[0xF1]);
}

/* 2432C0: the texts over the map belong to the view of the world, so they are
 * placed from its top (0x29) and never on the resource bar. */
enum { LP_TEXT_X = 0x18, LP_CHAT_W = 0x1B0, LP_CHAT_STEP = 0x14 };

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

/* Returns the first free line below them. */
static int render_instruction_slots(const ps2_live_world_t *w, uint16_t *fb,
                                     int stride, int fb_w, int fb_h, int width) {
  ps2_surface_t surf = {fb, stride, fb_w, fb_h};
  const int fh = ps2_ui_font_height(1);
  int free_y = 0;
  if (width > 0x1A4)
    width = 0x1A4;
  /* 1180: (0x18, 0x14 + 0x50 * slot), 0x1A4 wide. The original gives each 100
   * lines 80 apart, so a text of six lines or more ran over the next slot or
   * lost its end; here it pushes the next one down. */
  for (int slot = 0; slot < 3; ++slot) {
    const char *text = slot == 0 ? w->instruction_text
                                 : w->instruction_extra[slot - 1];
    int y = LP_CLIP_TOP + 0x14 + slot * 0x50, height;
    if (text[0] == '\0' || w->instruction_left_ms[slot] < 0)
      continue;
    if (y < free_y)
      y = free_y;
    height = ps2_ui_text_lines(1, width, text) * fh;
    if (height > LP_CLIP_BOTTOM - y)
      height = LP_CLIP_BOTTOM - y;
    ps2_ui_draw_text_box(&surf, 1, LP_TEXT_X, y, width, height, text,
                         PS2_ALIGN_LEFT, 0, 1, 0xffff, 0);
    free_y = y + height;
  }
  return free_y;
}

/* 245C70: the messages, 0x14 apart from 0x14 (0x50 lower in a mission, whose
 * instructions go first), the newest at the bottom, one line in each row.
 * With review the old ones from review - 1 on, from the top (252980). Returns
 * the first free line below. */
static int render_chat(const ps2_live_world_t *w, uint16_t *fb, int stride,
                       int fb_w, int fb_h, int free_y, int width, int review) {
  ps2_surface_t surf = {fb, stride, fb_w, fb_h};
  int top = LP_CLIP_TOP + 0x14 + (w->session->campaign_resource != 0 ? 0x50 : 0);
  int rows = (LP_CLIP_BOTTOM - 0x5C + 0x14 - top) / LP_CHAT_STEP, row;
  if (rows > PS2_LIVE_CHAT_LINES)
    rows = PS2_LIVE_CHAT_LINES;
  if (free_y > top) { /* long instructions push them down, over the help */
    top = free_y;
    if (rows > (LP_CLIP_BOTTOM - LP_CHAT_STEP - top) / LP_CHAT_STEP)
      rows = (LP_CLIP_BOTTOM - LP_CHAT_STEP - top) / LP_CHAT_STEP;
  }
  if (review > 0) {
    row = 0;
    for (unsigned i = (unsigned)review - 1u; i < w->message_count && row < rows; ++i) {
      const char *text = ps2_live_world_message(w, i);
      const int lines = text != NULL ? ps2_ui_text_lines(1, width, text) : 0;
      for (int line = 0; line < lines && row < rows; ++line)
        ps2_ui_draw_text_line(&surf, 1, LP_TEXT_X, top + row++ * LP_CHAT_STEP, width,
                              text, line, 0xffff, 0);
    }
    return row > 0 ? top + row * LP_CHAT_STEP : free_y;
  }
  row = rows;
  for (int i = 0; i < PS2_LIVE_CHAT_LINES && row > 0; ++i) {
    const char *text = w->message_count > (unsigned)i
        ? ps2_live_world_message(w, w->message_count - 1u - (unsigned)i) : NULL;
    if (text == NULL || w->chat_left_ms[i] == 0)
      break;
    for (int line = ps2_ui_text_lines(1, width, text); line > 0 && row > 0;)
      ps2_ui_draw_text_line(&surf, 1, LP_TEXT_X, top + --row * LP_CHAT_STEP, width,
                            text, --line, 0xffff, 0);
  }
  return row < rows ? top + rows * LP_CHAT_STEP : free_y;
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
  if (c->kind >= PS2_LIVE_CMD_GARRISON)
    return LP_ICON_ORDER + c->icon;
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
    view->page = view->cursor = view->confirm = 0;
    view->selected_id = selected;
    view->player = w->active_player;
  }
  if (view->confirm) { /* 250940: destroy it, yes or no */
    memset(out, 0, 2 * sizeof *out);
    out[0].kind = PS2_LIVE_CMD_KILL_YES;
    out[0].icon = 0x3B;
    ps2_live_button_label(out[0].label, sizeof out[0].label, 4930);
    out[1].kind = PS2_LIVE_CMD_KILL_NO;
    ps2_live_button_label(out[1].label, sizeof out[1].label, 4911);
    view->page = 0;
    if (view->cursor < 0 || view->cursor > 1)
      view->cursor = 1;
    return view->total = 2;
  }
  if (view->gather) {
    memset(out, 0, 2 * sizeof *out);
    out[0].kind = PS2_LIVE_CMD_GATHER_OFF;
    out[0].icon = 0x2E;
    ps2_live_button_label(out[0].label, sizeof out[0].label, 4949);
    out[1].kind = PS2_LIVE_CMD_GATHER_CANCEL;
    ps2_live_button_label(out[1].label, sizeof out[1].label, 4911);
    view->page = 0;
    if (view->cursor < 0 || view->cursor > 1)
      view->cursor = 1;
    return view->total = 2;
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

int dc_live_play_order_target(ps2_live_world_t *w, int mode, ps2_object_t *target,
                              float x, float y) {
  int result;
  if (mode == DC_LIVE_TARGET_GARRISON)
    result = target != NULL ? ps2_live_world_garrison(w, target) : 0;
  else if (mode == DC_LIVE_TARGET_UNLOAD)
    result = ps2_live_world_unload_selected(w, x, y);
  else if (mode == DC_LIVE_TARGET_PATROL)
    result = ps2_live_world_patrol_selected(w, x, y);
  else if (mode == DC_LIVE_TARGET_GROUND)
    result = ps2_live_world_attack_ground(w, x, y);
  else if (mode == DC_LIVE_TARGET_GUARD)
    result = ps2_live_world_guard_selected(w, target);
  else if (mode == DC_LIVE_TARGET_FOLLOW)
    result = ps2_live_world_follow_selected(w, target);
  else if (mode == DC_LIVE_TARGET_HEAL)
    result = ps2_live_world_heal_selected(w, target);
  else if (mode == DC_LIVE_TARGET_CONVERT)
    result = ps2_live_world_convert_selected(w, target);
  else if (mode == DC_LIVE_TARGET_GATHER)
    result = ps2_live_world_gather_selected(w, target, x, y);
  else if (mode == DC_LIVE_TARGET_SIGNAL)
    result = ps2_live_world_send_signal(w, x, y);
  else {
    fprintf(stderr, "live play: invalid order target mode %d\n", mode);
    return -1;
  }
  return result < 0 ? -1 : result > 0;
}

int dc_live_play_target_prompt(int mode) {
  switch (mode) {
  case DC_LIVE_TARGET_GARRISON: return 3092;
  case DC_LIVE_TARGET_PATROL: return 0xC01;
  case DC_LIVE_TARGET_GROUND: return 0xBE5;
  case DC_LIVE_TARGET_GUARD: return 0xBFF;
  case DC_LIVE_TARGET_FOLLOW: return 0xC00;
  case DC_LIVE_TARGET_HEAL: return 0xBE3;
  case DC_LIVE_TARGET_CONVERT: return 0xBE4;
  case DC_LIVE_TARGET_GATHER: return 0xC0C;
  case DC_LIVE_TARGET_SIGNAL: return 0xC19;
  default: return 3053;
  }
}

int dc_live_play_target_minimap(ps2_live_world_t *w, int mode, int x, int y) {
  float wx, wy;
  int inside;
  if (mode != DC_LIVE_TARGET_GATHER && mode != DC_LIVE_TARGET_SIGNAL)
    return 0;
  if (w == NULL) {
    fprintf(stderr, "live play: missing minimap target world\n");
    return -1;
  }
  inside = dc_live_play_pick_minimap(&w->map_copy, x, y, &wx, &wy);
  if (inside <= 0)
    return inside;
  if (mode == DC_LIVE_TARGET_GATHER) { /* the corner of the tile */
    wx = floorf(wx);
    wy = floorf(wy);
  }
  return dc_live_play_order_target(w, mode, NULL, wx, wy) < 0 ? -1 : 1;
}

int dc_live_commands_queue(ps2_live_world_t *w, dc_live_commands_t *view,
                           int hit, int quantity) {
  ps2_live_cmd_t commands[LP_MAX_CMDS];
  int count = dc_live_commands_list(w, view, commands);
  if (count < 0)
    return -1;
  view->notice = 0;
  if (hit < 0 || hit >= count || commands[hit].kind != PS2_LIVE_CMD_TRAIN)
    return 0;
  view->cursor = hit;
  return ps2_live_world_train_units(w, ps2_func_332E60(&w->registry, w->selected_ids[0]),
                                    commands[hit].master_id, quantity, &view->notice);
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
  if (commands[hit].kind == PS2_LIVE_CMD_GARRISON ||
      commands[hit].kind == PS2_LIVE_CMD_UNLOAD_SHIP ||
      commands[hit].kind == PS2_LIVE_CMD_PATROL ||
      commands[hit].kind == PS2_LIVE_CMD_GUARD ||
      commands[hit].kind == PS2_LIVE_CMD_FOLLOW ||
      commands[hit].kind == PS2_LIVE_CMD_HEAL ||
      commands[hit].kind == PS2_LIVE_CMD_CONVERT ||
      commands[hit].kind == PS2_LIVE_CMD_GATHER ||
      commands[hit].kind == PS2_LIVE_CMD_ATTACK_GROUND) {
    if (build_master_id == NULL) {
      fprintf(stderr, "live play: missing order target output\n");
      return -1;
    }
    *build_master_id =
        commands[hit].kind == PS2_LIVE_CMD_GARRISON ? DC_LIVE_TARGET_GARRISON
        : commands[hit].kind == PS2_LIVE_CMD_PATROL ? DC_LIVE_TARGET_PATROL
        : commands[hit].kind == PS2_LIVE_CMD_GUARD ? DC_LIVE_TARGET_GUARD
        : commands[hit].kind == PS2_LIVE_CMD_FOLLOW ? DC_LIVE_TARGET_FOLLOW
        : commands[hit].kind == PS2_LIVE_CMD_HEAL ? DC_LIVE_TARGET_HEAL
        : commands[hit].kind == PS2_LIVE_CMD_CONVERT ? DC_LIVE_TARGET_CONVERT
        : commands[hit].kind == PS2_LIVE_CMD_GATHER ? DC_LIVE_TARGET_GATHER
        : commands[hit].kind == PS2_LIVE_CMD_ATTACK_GROUND ? DC_LIVE_TARGET_GROUND
                                                           : DC_LIVE_TARGET_UNLOAD;
    if (commands[hit].kind == PS2_LIVE_CMD_GATHER) {
      view->gather = view->cursor = 1; /* on "Cancel" */
      view->page = 0;
    }
    return 1;
  }
  if (commands[hit].kind == PS2_LIVE_CMD_GATHER_OFF ||
      commands[hit].kind == PS2_LIVE_CMD_GATHER_CANCEL) {
    if (build_master_id == NULL) {
      fprintf(stderr, "live play: missing order target output\n");
      return -1;
    }
    *build_master_id = -1;
    view->gather = view->cursor = 0;
    result = commands[hit].kind == PS2_LIVE_CMD_GATHER_OFF ? ps2_live_world_gather_off(w) : 1;
    return result < 0 ? -1 : result > 0;
  }
  if (commands[hit].kind == PS2_LIVE_CMD_DROP_RELIC) {
    result = ps2_live_world_drop_relic(w);
    return result < 0 ? -1 : result > 0;
  }
  if (commands[hit].kind == PS2_LIVE_CMD_KILL || commands[hit].kind == PS2_LIVE_CMD_KILL_NO) {
    view->confirm = commands[hit].kind == PS2_LIVE_CMD_KILL;
    view->page = 0;
    view->cursor = view->confirm; /* on "Cancel" */
    return 1;
  }
  if (commands[hit].kind == PS2_LIVE_CMD_KILL_YES) {
    view->confirm = view->cursor = 0;
    result = ps2_live_world_kill_selected(w);
    return result < 0 ? -1 : result > 0;
  }
  if (commands[hit].kind == PS2_LIVE_CMD_MARKET) {
    const int buy = commands[hit].master_id >= 4;
    result = ps2_live_world_market_trade(w, w->active_player, commands[hit].master_id & 3, buy);
#ifdef _arch_dreamcast
    (void)ps2_audio_play(result > 0 ? (buy ? 0x401E : 0x40C1) : 0x4028, 64, 127,
                         dc_options_get()->sound_volume); /* 20BA60 */
#endif
    return result < 0 ? -1 : result > 0;
  }
  if (commands[hit].kind == PS2_LIVE_CMD_STANCE || commands[hit].kind == PS2_LIVE_CMD_STOP ||
      commands[hit].kind == PS2_LIVE_CMD_FORMATION || commands[hit].kind == PS2_LIVE_CMD_PACK ||
      commands[hit].kind == PS2_LIVE_CMD_UNPACK) {
    result = commands[hit].kind == PS2_LIVE_CMD_STOP
                 ? ps2_live_world_stop_selected(w)
             : commands[hit].kind == PS2_LIVE_CMD_PACK || commands[hit].kind == PS2_LIVE_CMD_UNPACK
                 ? ps2_live_world_pack_selected(w, commands[hit].kind == PS2_LIVE_CMD_PACK)
             : commands[hit].kind == PS2_LIVE_CMD_FORMATION
                 ? ps2_live_world_formation_selected(w, commands[hit].master_id)
                 : ps2_live_world_stance_selected(w, commands[hit].master_id);
    return result < 0 ? -1 : result > 0;
  }
  if (commands[hit].kind == PS2_LIVE_CMD_UNLOAD) {
    result = ps2_live_world_unload_selected(w, -1.0f, -1.0f);
    return result < 0 ? -1 : result > 0;
  }
  building = ps2_func_332E60(&w->registry, w->selected_ids[0]);
  if (commands[hit].kind == PS2_LIVE_CMD_GATE) {
    result = ps2_live_world_toggle_gate(w, building);
#ifdef _arch_dreamcast
    if (result > 0) /* 2D0160 */
      (void)ps2_audio_play(result == 2 ? 0x4070 : 0x4072, 64, 127,
                           dc_options_get()->sound_volume);
#endif
    return result < 0 ? -1 : result > 0;
  }
  if (commands[hit].kind == PS2_LIVE_CMD_BELL) {
    int audible;
    result = ps2_live_world_ring_bell(w, &audible);
#ifdef _arch_dreamcast
    if (result > 0 && audible) /* 2E4640 and 2E4A90 */
      (void)ps2_audio_play(result == 2 ? 0x40e0 : 0x40e1, 64, 127,
                           dc_options_get()->sound_volume);
#endif
    return result < 0 ? -1 : result > 0;
  }
  if (commands[hit].kind == PS2_LIVE_CMD_TRAIN)
    result = dc_live_commands_queue(w, view, hit, 1);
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
  if (c->kind == PS2_LIVE_CMD_TECH || c->kind >= PS2_LIVE_CMD_GARRISON)
    return c->label;
  if (c->master_id >= 0 && c->master_id < PS2_OBJECT_MASTER_LIMIT)
    m = w->players[w->active_player].master[c->master_id];
  return m != NULL && m->genie_def != NULL ? lp_unit_name(m->genie_def)
                                           : c->label;
}

/* Index (1..13) of the active player's civilization; selects the per-civ HUD
 * art (SLP 56200+civ and 56213+civ). */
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

static void lp_panel_note(const lp_panel_t *p, int x, int y, int w, int h,
                          int text) {
  lp_cache_t *c = p->cache;
  if (text <= 0 ||
      c->panel_helps >= (int)(sizeof c->panel_help / sizeof c->panel_help[0]))
    return;
  c->panel_help[c->panel_helps].x = (int16_t)(p->px + x);
  c->panel_help[c->panel_helps].y = (int16_t)(p->py + y);
  c->panel_help[c->panel_helps].w = (int16_t)w;
  c->panel_help[c->panel_helps].h = (int16_t)h;
  c->panel_help[c->panel_helps++].text = (uint16_t)text;
}

static void lp_panel_text(const lp_panel_t *p, int font, int x, int y, int w,
                          int h, const char *text, int align, uint32_t color) {
  ps2_surface_t surf = {p->fb, p->stride, p->fb_w, p->fb_h};
  ps2_ui_draw_native_text_box(&surf, font, x, y, w,
                              h > 0 ? h : ps2_ui_font_height(font), text,
                              align, color);
}

/* The name of what is chosen. The original leaves it 0x100, past the end of the
 * narrow panel and onto the minimap; a long one takes two lines of the small
 * font over the portrait instead. */
static void lp_panel_name(const lp_panel_t *p, int w, const char *name) {
  char first[96];
  size_t n = 0, next;
  if (ps2_ui_text_width(1, name) <= w) {
    lp_panel_text(p, 1, p->px + 8, p->py + 4, w, 0, name, PS2_ALIGN_LEFT, 0);
    return;
  }
  for (;;) { /* the words that fit in the first line */
    next = n + strspn(name + n, " ");
    next += strcspn(name + next, " ");
    if (next == n || next >= sizeof first - 1)
      break;
    memcpy(first, name, next);
    first[next] = '\0';
    if (ps2_ui_text_width(5, first) > w)
      break;
    n = next;
  }
  if (ps2_ui_text_width(5, name + n + strspn(name + n, " ")) > w)
    n = ps2_ui_split_text(5, w, name); /* the rest is too long: split a word */
  if (n > sizeof first - 2)
    n = sizeof first - 2;
  memcpy(first, name, n);
  first[n] = n > 0 && first[n - 1] != ' ' && name[n] != ' ' && name[n] != '\0' ? '-' : '\0';
  first[n + 1] = '\0';
  lp_panel_text(p, 5, p->px + 8, p->py + 1, w, 0, first, PS2_ALIGN_LEFT, 0);
  lp_panel_text(p, 5, p->px + 8, p->py + 13, w, 0, name + n + strspn(name + n, " "),
                PS2_ALIGN_LEFT, 0);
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
/* Which help each picture of the rows has (2EF440); the resources are those
 * a villager carries, a ship or a cart brings, or a mine still holds. */
static int lp_panel_row_help(const lp_panel_t *p, int icon) {
  static const uint8_t held[4] = {33, 35, 32, 34}, in_place[4] = {37, 39, 36, 38};
  const ps2_object_t *o = ps2_func_332E60(&p->w->registry, p->w->selected_ids[0]);
  int kind;
  if (o == NULL || o->master == NULL)
    return 0;
  kind = o->master->f77;
  switch (icon) {
  case 4: return 42028;
  case 6: return 42026;
  case 7: return ps2_live_world_is_mobile(o) ? 42024 : 42041;
  case 8: return 42025;
  case 9: return 42027;
  default: break;
  }
  if (icon < 0 || icon > 3)
    return 0;
  if (kind == 9)
    return 42029;
  if (kind == 5)
    return 42030;
  if (!ps2_live_world_is_mobile(o) &&
      (o->master->id == 0x2D || o->master->id == 0x54))
    return 42040;
  return 42000 + (kind == 3 || kind == 4 ? held[icon] : in_place[icon]);
}

static void lp_panel_row(const lp_panel_t *p, int row, int icon, int fmt,
                         int a, int b, int c, int d) {
  char text[64], tail[24];
  if (row < 0 || row >= 3 || icon < 0)
    return;
  lp_panel_note(p, 8, 0x3F + row * 0x14, 0x64, 0x12, lp_panel_row_help(p, icon));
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
  lp_panel_note(p, 0x82, 0x19, 0x2B, 0x37, 42138);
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
  lp_panel_note(p, 0x89, 0x28, p->pw - 0x89, 0x58, 42138);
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
  lp_panel_note(p, 0x82, p->narrow ? 0x19 : 0x28, p->narrow ? 0x2B : p->pw - 0x82,
                0x30, 42139);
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
                          team_base_for_player(lp_player_color(w, lp_owner_index(w, o))), &d);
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
                          team_base_for_player(lp_player_color(w, lp_owner_index(w, c))), &d);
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
                lp_civ_text(w, owner),
                PS2_ALIGN_LEFT, 0);
  ps2_live_world_player_name(w, owner, text, sizeof text);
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
  if (!ps2_live_world_is_mobile(o)) {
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
  uint8_t team = team_base_for_player(lp_player_color(w, lp_owner_index(w, o)));
  const lp_img_t *frame;
  int hp = (int)o->hitpoints, max = m->hitpoints;
  int producing = 0, pct = 0, garrison = 0, unbuilt, researching = 0;
  int16_t tech = -1;
  char text[32];

  cache->panel_helps = 0;
  if (w->selected_count > 1) {
    lp_panel_selection_grid(&p);
    return 0;
  }
  if (!ps2_live_world_is_mobile(o) && o->owner == me) {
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
    lp_panel_note(&p, 0x82, wide ? 0x28 : 0x19, wide ? p.pw - 0x82 : 0x2B, 0x30,
                  42140);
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
  lp_panel_note(&p, 0xB, 0x17, 0x28, 0x28, 42020);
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
    lp_panel_note(&p, 0x89, 4, p.pw - 0x89, producing ? 0x28 : 0x7C, 42028);
  if (garrison && wide)
    lp_panel_name(&p, 0x88 - (px + 8), lp_unit_name(m->genie_def));
  else
    lp_panel_name(&p, p.pw - 16, lp_unit_name(m->genie_def));
  if (wide && o->owner != NULL && o->owner->number != 0 && !garrison &&
      !(o->owner == me && (producing || unbuilt)))
    lp_panel_owner(&p, o);
  if (hp > 0) {
    lp_panel_note(&p, 0x36, 0x21, 0x37, 0x17, 42021);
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
 * The picture is a sheet, or -1 for the one of the notices (0xDBA6). */
static void render_alert_window(const ps2_live_world_t *w, lp_cache_t *cache, const lp_ui_state_t *ui,
                                uint16_t *fb, int stride, int fb_w, int fb_h) {
  int i;
  if (ui == NULL || ui->alert_count == 0)
    return;
  for (i = 0; i < 5; ++i) {
    const lp_img_t *im;
    const int sheet = ui->alert[i].picture;
    if (!ui->alert[i].used)
      continue;
    im = lp_aimg_get(cache, sheet == -1 ? LP_SLP_ALERTS : sheet, ui->alert[i].frame,
                     sheet == LP_SLP_RESEARCH_ICONS ? 0
                     : ui->alert[i].player >= 0 || sheet == LP_SLP_BUILDING_ICONS
                         ? team_base_for_player(lp_player_color(
                               w, ui->alert[i].player >= 0 ? ui->alert[i].player
                                                           : w->active_player))
                         : DRS_TEAM_BLUE);
    if (im != NULL)
      lp_blit_img(cache, im, fb, stride, fb_w, fb_h, 0, 0,
                  im->w < 0x1D ? im->w : 0x1D, im->h < 0x1D ? im->h : 0x1D,
                  LP_ALERT_X + i * 0x1E, LP_ALERT_Y);
  }
}

/* The picture of this button says L2; its letters get the grey of the button. */
static void lp_cover_switch_letters(uint16_t *fb, int stride, int fb_w, int fb_h, int x, int y) {
  for (int row = 11; row < 29; ++row)
    for (int col = 4; col < 31; ++col) {
      const int grey = 46 - (row + col - 15) / 2;
      if ((row - 17) * (row - 17) + (col - 17) * (col - 17) <= 190)
        fill_rect_565(fb, stride, fb_w, fb_h, x + col, y + row, 1, 1,
                      rgb_to_565((uint8_t)grey, (uint8_t)grey, (uint8_t)grey));
    }
}

/* 23FEA0: the colour of a player's texts; white for nobody's. */
static uint16_t lp_player_text_color(const ps2_live_world_t *w, int player) {
  static const uint8_t colors[8][3] = {
      {0x6E, 0xA6, 0xEB}, {0xFF, 0x64, 0x64}, {0x83, 0xF5, 0x78}, {0xFF, 0xFF, 0x00},
      {0x26, 0xE9, 0xAA}, {0xFF, 0x00, 0xFF}, {0xDF, 0xDF, 0xDF}, {0xFF, 0xB4, 0x15}};
  const ps2_object_color_t *c = player > 0 && player < PS2_SCN_MAX_PLAYERS
                                    ? w->players[player].color : NULL;
  if (c == NULL || c->id < 1 || c->id > 8)
    return 0xFFFFu;
  return rgb_to_565(colors[c->id - 1][0], colors[c->id - 1][1], colors[c->id - 1][2]);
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
  if (ui != NULL) {
    navigation = ui->commands;
    navigation.gather = ui->build_master_id == DC_LIVE_TARGET_GATHER;
  }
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
  cache->minimap_mode = ui != NULL ? ui->minimap_mode : 0;
  if (render_minimap(w, cache, cam_x, cam_y, fb, stride, fb_w, fb_h) < 0) {
    lp_render_error("minimap rendering failed\n");
    return -1;
  }
  render_alert_window(w, cache, ui, fb, stride, fb_w, fb_h);
  for (i = 0; i < LP_HUD_BTN_COUNT; ++i) {
    const lp_img_t *b =
        lp_hud_btn[i].id == LP_HB_MENU && ui != NULL && ui->menu_lit
            ? lp_aimg_get(cache, LP_SLP_HUD_MENU_BTN, 2, 0)
        : lp_hud_btn[i].id == LP_HB_SWITCH_PANEL
            ? lp_aimg_get(cache, LP_SLP_HUD_MM_BTNS, wide ? 0 : 2, 0)
            : lp_ximg_get(cache, LP_XIMG_HUD + i);
    if (b != NULL)
      lp_blit_img(cache, b, fb, stride, fb_w, fb_h, 0, 0, b->w, b->h,
                  lp_hud_btn[i].x, lp_hud_btn[i].y);
    if (b != NULL && !DC_LABEL_PS2_L2 && lp_hud_btn[i].id == LP_HB_SWITCH_PANEL)
      lp_cover_switch_letters(fb, stride, fb_w, fb_h, lp_hud_btn[i].x, lp_hud_btn[i].y);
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
   * 0x113C at (0x1BC, 0x12) 0x80 x 0x14, colour 0xFFFFFF (2486xx). The alert
   * pictures take the same place: 252D40 hides it until 2441A0 sees them go. */
  if (ui == NULL || ui->alert_count == 0) {
    int age = (int)pl->resources[6];
    if (age >= 0 && age <= 3)
      ps2_ui_draw_text_box(&surf, 1, 0x1BC, 0x12 + (0x14 - fh) / 2, 0x80, fh,
                           ps2_ui_string(0x1069u + (unsigned)age),
                           PS2_ALIGN_CENTER, 0, 0, fg, shade);
  }

  { /* 2F0360: years left, right-aligned 20 lines apart below the bar. */
    ps2_live_clock_t clocks[PS2_LIVE_CLOCKS];
    int count = ps2_live_world_clocks(w, clocks);
    for (i = 0; i < count; ++i) {
      snprintf(text, sizeof text,
               ps2_ui_string(clocks[i].kind == PS2_LIVE_CLOCK_WONDER   ? 11301
                             : clocks[i].kind == PS2_LIVE_CLOCK_RELICS ? 11302
                                                                       : 11300),
               clocks[i].years);
      ps2_ui_draw_text_box(&surf, 1, 417, LP_CLIP_TOP + 1 + i * 20, 198, fh, text,
                           PS2_ALIGN_RIGHT, 0, 0,
                           lp_player_text_color(w, clocks[i].player), shade);
    }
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
          : c->kind >= PS2_LIVE_CMD_GARRISON
          ? lp_aimg_get(cache, LP_SLP_COMMAND_ICONS, c->icon, 0)
          : lp_icon_get(cache, lp_command_icon(w, c),
                         team_base_for_player(lp_player_color(w, w->active_player)));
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
      if (c->kind == PS2_LIVE_CMD_MARKET) { /* gold: + got, - paid */
        snprintf(name, sizeof name, "%c%d", c->master_id >= 4 ? '-' : '+', c->gold);
        ps2_ui_draw_text_box(&surf, 1, x, y + ch - fh - 1, cw - 3, fh, name,
                             PS2_ALIGN_RIGHT, 0, 0, fg, shade);
      }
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

  /* 1100: warnings (colour 0x25) and what a button waits for (0xF3), centred
   * on the first line of the view. */
  if (ui != NULL && ui->warn_frames > 0) {
    ps2_ui_draw_text_box(&surf, 1, 8, LP_CLIP_TOP + 1, fb_w - 16, fh,
                         ps2_ui_string((unsigned)ui->warn_text), PS2_ALIGN_CENTER, 0, 0,
                         cache->lut[0x25], shade);
  } else if (ui != NULL && ui->build_master_id < -1) {
    ps2_ui_draw_text_box(&surf, 1, 8, LP_CLIP_TOP + 1, fb_w - 16, fh,
                         ps2_ui_string((unsigned)dc_live_play_target_prompt(ui->build_master_id)),
                         PS2_ALIGN_CENTER, 0, 0, cache->lut[0xF3], shade);
  }
  if (selected != NULL && selected->master != NULL &&
             selected->master->genie_def != NULL) {
    if (lp_draw_object_panel(w, cache, selected, fb, stride, fb_w, fb_h, wide,
                             ui != NULL ? ui->panel_pressed : -1) < 0)
      return -1;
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
     * 253A40 + 219040: single-player rect (24,0,250,24) of the view of the
     * world, font 0, top/left. 250 cuts it in every language but one digit
     * short, so it gets the room there is. */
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
    if (fb_w > 24 && fb_h > LP_CLIP_TOP) {
      ps2_surface_t label = {fb + LP_CLIP_TOP * stride + 24, stride,
          fb_w - 24 < 400 ? fb_w - 24 : 400,
          fb_h - LP_CLIP_TOP < 24 ? fb_h - LP_CLIP_TOP : 24};
      ps2_ui_draw_native_text_box(&label, 0, 0, 0, 400, 24, counts,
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
  } else if (ui != NULL && ui->menu.dialog == DC_LIVE_DIALOG_SCREEN) {
    render_screen_dialog(cache, &ui->menu, fb, stride, fb_w, fb_h);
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

static int lp_hud_button_hit(int x, int y) {
  int i;
  for (i = 0; i < LP_HUD_BTN_COUNT; ++i) {
    if (x >= lp_hud_btn[i].x && x < lp_hud_btn[i].x + lp_hud_btn[i].w &&
        y >= lp_hud_btn[i].y && y < lp_hud_btn[i].y + lp_hud_btn[i].h)
      return lp_hud_btn[i].id;
  }
  return -1;
}

static dc_live_help_item_t lp_help_text(unsigned brief, unsigned whole) {
  dc_live_help_item_t item = {0};
  item.key = brief != 0 ? 1u << 24 | brief : 0;
  item.brief = brief;
  item.whole = whole;
  return item;
}

static dc_live_help_item_t lp_help_command(const ps2_live_cmd_t *command) {
  dc_live_help_item_t item = {0};
  item.key = 2u << 24 | (uint32_t)command->kind << 16 | (uint16_t)command->master_id;
  item.command = *command;
  return item;
}

/* 24B800: what is under the pointer that has help. */
static dc_live_help_item_t lp_help_item(const ps2_live_world_t *w, const lp_cache_t *cache,
                                        const lp_ui_state_t *ui,
                                        const ps2_live_cmd_t *commands, int count) {
  static const struct { int16_t x; uint16_t text; } stock[5] = { /* 2E8EE0 */
      {12, 42202}, {92, 42201}, {172, 42203}, {252, 42204}, {326, 42205}};
  const int x = ui->cur_x, y = ui->cur_y;
  const int hud = lp_hud_button_hit(x, y);
  float wx, wy;
  int i;
  if (ui->cmd_focus_visible && ui->commands.cursor < count &&
      abs(x - ui->help_x) < 4 && abs(y - ui->help_y) < 4)
    return lp_help_command(&commands[ui->commands.cursor]);
  if (hud >= 0) {
    for (i = 0; lp_hud_btn[i].id != hud; ++i)
      ;
    return lp_help_text((unsigned)lp_hud_btn[i].text,
                        (unsigned)lp_hud_btn[i].text + (hud == LP_HB_MENU ? 800 : 1000));
  }
  if (y >= LP_CLIP_TOP && y < LP_CLIP_BOTTOM && ui->hover.text != 0)
    return lp_help_text(ui->hover.text, 0);
  if (y < LP_CLIP_TOP)
    for (i = 0; i < 5; ++i)
      if (x >= stock[i].x && x < stock[i].x + 74)
        return lp_help_text(stock[i].text, stock[i].text + 1000u);
  if (y >= LP_CLIP_BOTTOM) {
    i = ui->panel_wide || count <= 0 ? -1
        : dc_live_commands_hit(&ui->commands, lp_commands_use_icons(w, commands, count), x, y);
    if (i >= 0 && i < count)
      return lp_help_command(&commands[i]);
    if (w->selected_count > 1 && (i = lp_panel_index_hit(w, ui->panel_wide, x, y)) >= 0) {
      const ps2_object_t *o = ps2_func_332E60(&w->registry, w->selected_ids[i]);
      dc_live_help_item_t item = lp_help_text(42122, 43122);
      if (o != NULL && o->master != NULL && o->master->genie_def != NULL) {
        item.key = 3u << 24 | (uint16_t)o->id;
        item.name = lp_unit_name(o->master->genie_def);
        return item;
      }
    }
    for (i = 0; w->selected_count == 1 && i < cache->panel_helps; ++i)
      if (x >= cache->panel_help[i].x && x < cache->panel_help[i].x + cache->panel_help[i].w &&
          y >= cache->panel_help[i].y && y < cache->panel_help[i].y + cache->panel_help[i].h)
        return lp_help_text(cache->panel_help[i].text, cache->panel_help[i].text + 1000u);
    if (dc_live_play_pick_minimap(&w->map_copy, x, y, &wx, &wy) > 0)
      return lp_help_text(42000, 43000);
  }
  if (ui->cmd_focus_visible && ui->commands.cursor < count)
    return lp_help_command(&commands[ui->commands.cursor]);
  return lp_help_text(0, 0);
}

/* The original pointer mode of what the next click is for. */
static int lp_pointer_mode(int build_master_id) {
  switch (build_master_id) {
  case -1: return PS2_LIVE_POINTER_NORMAL;
  case DC_LIVE_TARGET_GARRISON: return PS2_LIVE_POINTER_GARRISON;
  case DC_LIVE_TARGET_UNLOAD: return PS2_LIVE_POINTER_UNLOAD;
  case DC_LIVE_TARGET_PATROL: return PS2_LIVE_POINTER_PATROL;
  case DC_LIVE_TARGET_GROUND: return PS2_LIVE_POINTER_GROUND;
  case DC_LIVE_TARGET_GUARD: return PS2_LIVE_POINTER_GUARD;
  case DC_LIVE_TARGET_FOLLOW: return PS2_LIVE_POINTER_FOLLOW;
  case DC_LIVE_TARGET_HEAL: return PS2_LIVE_POINTER_HEAL;
  case DC_LIVE_TARGET_CONVERT: return PS2_LIVE_POINTER_CONVERT;
  case DC_LIVE_TARGET_GATHER: return PS2_LIVE_POINTER_GATHER;
  case DC_LIVE_TARGET_SIGNAL: return PS2_LIVE_POINTER_SIGNAL;
  default: return PS2_LIVE_POINTER_BUILD;
  }
}

/* The counts change slowly: they are taken again each second. */
static void lp_update_stats(const ps2_live_world_t *w, lp_ui_state_t *ui, uint64_t now_ms) {
  if (!ui->show_stats ||
      (ui->stats_ms != 0 && ui->stats_mode == ui->minimap_mode && now_ms - ui->stats_ms < 1000))
    return;
  ui->stats_ms = now_ms;
  ui->stats_mode = ui->minimap_mode;
  ui->stats_count = ps2_live_help_stats(w, ui->stats_mode, ui->stats);
  ui->stats_width = dc_live_stats_width(ui->stats, ui->stats_count, ui->stats_mode);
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
  if (w->outcome == 0 && (ui == NULL || ui->menu.dialog == DC_LIVE_DIALOG_NONE)) {
    ps2_live_clock_t clocks[PS2_LIVE_CLOCKS];
    ps2_surface_t surf = {fb, stride, fb_w, fb_h};
    dc_live_help_view_t view = {0, LP_CLIP_TOP, fb_w, LP_CLIP_BOTTOM, 0};
    const int stats = ui != NULL && ui->show_stats ? ui->stats_count : 0;
    int width = LP_CHAT_W;
    if (stats > 0) { /* the messages leave them their place */
      uint16_t color[PS2_SCN_MAX_PLAYERS];
      if (width > fb_w - 0x18 - ui->stats_width - 12 - LP_TEXT_X)
        width = fb_w - 0x18 - ui->stats_width - 12 - LP_TEXT_X;
      for (int p = 0; p < PS2_SCN_MAX_PLAYERS; ++p)
        color[p] = lp_player_text_color(w, p);
      view.top += ps2_live_world_clocks(w, clocks) * 20;
      dc_live_stats_draw(ui->stats, stats, ui->stats_mode, &surf, &view, color);
      view.top = LP_CLIP_TOP;
    }
    view.free_y = render_chat(w, fb, stride, fb_w, fb_h,
                              render_instruction_slots(w, fb, stride, fb_w, fb_h, width),
                              width, ui != NULL ? ui->review : 0);
    if (ui != NULL && ui->help.shown) {
      const lp_img_t *paper = ui->help.held
          ? lp_img_get(cache, LP_IMG_HELP, LP_SLP_HELP, 0) : NULL;
      dc_live_help_draw(&ui->help, w, &surf, &view, paper != NULL ? paper->px : NULL,
                        paper != NULL ? paper->w : 1, paper != NULL ? paper->h : 1,
                        cache->lut, stats > 0 ? ui->stats_width : 0);
    }
  }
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
    ui.minimap_mode = menu->minimap_mode;
  }
  for (int i = 0; i < alert_count && i < 5; ++i) {
    ui.alert[i].used = 1;
    ui.alert[i].picture = alerts[i].picture;
    ui.alert[i].frame = alerts[i].frame;
    ui.alert[i].player = alerts[i].player;
    ++ui.alert_count;
  }
  lp_cache_init(cache, data_path);
  if (commands != NULL) {
    ps2_live_cmd_t list[LP_MAX_CMDS];
    const int count = dc_live_commands_list(w, &ui.commands, list);
    if (ui.commands.cursor < count) {
      ui.help.item = lp_help_command(&list[ui.commands.cursor]);
      ui.help.shown = 1;
    }
  }
  if (compose_frame(w, cache, cam_x, cam_y, fb16, stride, fb_w, fb_h, &ui) < 0) {
    lp_cache_free(cache);
    free(cache);
    return -1;
  }
  lp_cache_free(cache);
  free(cache);
  return 0;
}

int dc_live_play_render_view_host(const ps2_live_world_t *w, const char *data_path,
                                  float cam_x, float cam_y, uint16_t *fb16, int fb_w,
                                  int fb_h, int stride, const dc_live_view_host_t *view) {
  ps2_live_cmd_t commands[LP_MAX_CMDS];
  dc_live_help_item_t item;
  lp_cache_t *cache;
  lp_ui_state_t ui;
  int count, rc = -1;
  if (w == NULL || view == NULL || fb16 == NULL || fb_w <= 0 || fb_h <= 0 || stride < fb_w ||
      (cache = calloc(1, sizeof *cache)) == NULL)
    return -1;
  memset(&ui, 0, sizeof ui);
  ui.cmd_pressed = ui.panel_pressed = -1;
  ui.cur_x = view->cursor_x;
  ui.cur_y = view->cursor_y;
  ui.build_master_id = (int16_t)(view->order != 0 ? view->order : -1);
  ui.panel_wide = view->wide;
  ui.minimap_mode = view->minimap_mode;
  ui.show_stats = view->stats;
  ui.review = view->review;
  ui.menu_lit = view->menu_lit;
  if (view->commands != NULL) {
    ui.commands = *view->commands;
    ui.cmd_focus_visible = 1;
    ui.help_x = ui.cur_x;
    ui.help_y = ui.cur_y;
  }
  ui.commands.gather = ui.build_master_id == DC_LIVE_TARGET_GATHER;
  lp_cache_init(cache, data_path);
  count = view->wide ? 0 : dc_live_commands_list(w, &ui.commands, commands);
  lp_update_stats(w, &ui, 1);
  /* The first time finds out what the panel shows. */
  if (count >= 0 &&
      ps2_live_help_hover(w, view->target, lp_pointer_mode(ui.build_master_id), &ui.hover) == 0 &&
      compose_frame(w, cache, cam_x, cam_y, fb16, stride, fb_w, fb_h, &ui) == 0) {
    ui.cur_kind = ui.hover.cursor;
    item = lp_help_item(w, cache, &ui, commands, count);
    dc_live_help_update(&ui.help, &item, ui.cur_x, ui.cur_y, view->whole, 1);
    dc_live_help_update(&ui.help, &item, ui.cur_x, ui.cur_y, view->whole, 1000);
    rc = compose_frame(w, cache, cam_x, cam_y, fb16, stride, fb_w, fb_h, &ui);
  }
  lp_cache_free(cache);
  free(cache);
  return rc;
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

static const int8_t lp_tribute_resource[4] = {1, 0, 3, 2};

static void lp_diplomacy_open(dc_live_menu_t *menu, const ps2_live_world_t *world) {
  const int me = world->active_player;
  const ps2_object_player_t *mine = &world->players[me];
  memset(&menu->diplomacy, 0, sizeof menu->diplomacy);
  menu->diplomacy.popup = -1;
  menu->diplomacy.market = ps2_live_world_has_market(world, me);
  menu->diplomacy.locked = world->session->lock_teams != 0;
  menu->diplomacy.allied = world->session->world->player[me].fC58 != 0;
  if (mine->resources != NULL && mine->resource_count > 46) {
    menu->diplomacy.rate = mine->resources[46];
    for (int k = 0; k < 4; ++k)
      menu->diplomacy.have[k] = mine->resources[lp_tribute_resource[k]];
  }
  for (int i = 0; i < menu->player_count; ++i) {
    const int player = menu->players[i];
    menu->diplomacy.stance[i] = world->diplomacy[me][player];
    menu->diplomacy.self[i] = player == me;
    menu->diplomacy.playing[i] = world->players[player].fBA6 == 0;
  }
}

/* 1DAC350: 100 more, or what is left after the fee. */
static void lp_diplomacy_add(dc_live_menu_t *menu, int row, int column) {
  const float rate = menu->diplomacy.rate > 0.0f ? menu->diplomacy.rate : 0.0f;
  const float left = menu->diplomacy.have[column] - menu->diplomacy.spent[column];
  float amount = 100.0f, cost = rate * 100.0f + 100.0f;
  if (left < cost) {
    amount = left / (rate + 1.0f);
    cost = amount + amount * rate;
  }
  menu->diplomacy.tribute[row][column] += amount;
  menu->diplomacy.spent[column] += cost;
}

int dc_live_menu_apply_diplomacy(const dc_live_menu_t *menu, ps2_live_world_t *world) {
  static const int8_t order[4] = {2, 0, 1, 3}; /* gold, wood, food, stone */
  const int me = world->active_player;
  if (!menu->diplomacy.locked &&
      ps2_live_world_set_allied_victory(world, me, menu->diplomacy.allied) < 0)
    return -1;
  for (int i = 0; i < menu->player_count; ++i) {
    const int player = menu->players[i];
    if (player == me)
      continue;
    if (!menu->diplomacy.locked &&
        ps2_live_world_set_stance(world, me, player, menu->diplomacy.stance[i]) < 0)
      return -1;
    for (int k = 0; k < 4; ++k)
      if (menu->diplomacy.tribute[i][order[k]] > 0.0f &&
          ps2_live_world_tribute(world, me, player, lp_tribute_resource[order[k]],
                                 menu->diplomacy.tribute[i][order[k]],
                                 menu->diplomacy.rate) < 0)
        return -1;
  }
  return 1;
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
  lp_diplomacy_open(menu, world);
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
  } else if (menu->dialog == DC_LIVE_DIALOG_SCREEN) {
    static const int8_t next[7][4] = { /* up, down, left, right */
        {5, 1, 0, 0}, {0, 3, 3, 4}, {3, 5, 3, 4}, {1, 2, 4, 4}, {1, 2, 3, 3}, {2, 0, 6, 6},
        {2, 0, 5, 5}};
    if (dx != 0 || dy != 0)
      menu->selected = next[row][dy < 0 ? 0 : dy > 0 ? 1 : dx < 0 ? 2 : 3];
  } else if (menu->dialog == DC_LIVE_DIALOG_DIPLOMACY) {
    /* The nearest usable item that way, as the pad moves in the original. */
    int x, y, w, h, best = -1, found = 0;
    lp_diplomacy_rect(menu, row, &x, &y, &w, &h);
    x += w / 2;
    y += h / 2;
    for (int i = 0; i < count; ++i) {
      int bx, by, bw, bh, along, across, score;
      if (i == row || !lp_diplomacy_item(menu, i))
        continue;
      lp_diplomacy_rect(menu, i, &bx, &by, &bw, &bh);
      along = dx != 0 ? (bx + bw / 2 - x) * dx : (by + bh / 2 - y) * dy;
      across = abs(dx != 0 ? by + bh / 2 - y : bx + bw / 2 - x);
      score = along + across * (dx != 0 ? 20 : 1);
      if (along > 0 && (dx == 0 || across < 13) && (best < 0 || score < best))
        best = score, found = i;
    }
    if (best >= 0)
      menu->selected = found;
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
  for (int row = 15; row < 19; ++row)
    menu->shortcut_enabled[row] = 1;
  menu->shortcut_enabled[19] = world->active_player > 0;
  for (int row = 20; row < 23; ++row)
    menu->shortcut_enabled[row] = 1;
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

/* 331270: the time of the world is the real one by 1.5, 2 or 3 (+BCC). The
 * port has always taken its normal speed as 1, so DC_LIVE_SPEED_NORMAL is 1
 * and not 2, and slow and fast keep their proportion to it. */
uint32_t dc_live_play_step_ms(uint32_t dt_ms, int speed, uint32_t *rest) {
  static const uint32_t quarters[3] = {3, 4, 6};
  const uint32_t total =
      dt_ms * DC_LIVE_SPEED_NORMAL * quarters[speed - DC_GAME_SPEED_SLOW] + *rest;
  *rest = total % 4;
  return total / 4;
}

int dc_live_play_tap(int *waiting, int held, int pressed, int released, int used,
                      int now) {
  const int was = *waiting || pressed;
  *waiting = was && held && !used && !now;
  return was && !used && (now || released);
}

void dc_live_menu_adjust(dc_live_menu_t *menu, int delta) {
  if (menu->dialog != DC_LIVE_DIALOG_OPTIONS ||
      !lp_option_editable(menu->selected))
    return;
  if (menu->selected == 7) { /* its list goes round, as the one of the sound */
    if (delta != 0)
      menu->options.game_speed = (menu->options.game_speed + 1 + (delta > 0 ? 1 : 2)) % 3 - 1;
    return;
  }
  if (menu->selected == 6) {
    if (delta != 0)
      menu->options.stereo = !menu->options.stereo;
    return;
  }
  if (delta != 0)
    lp_slider_step(menu, menu->selected,
                   delta > 0 ? DC_OPTIONS_SLIDER_LINE : -DC_OPTIONS_SLIDER_LINE);
}

/* 1D9F860: one step of the picture for each press on an arrow. */
static void lp_screen_step(dc_live_menu_t *menu) {
  const int row = menu->selected, step = row == 1 || row == 3 ? -1 : 1;
  int *value = row < 3 ? &menu->options.screen_y : &menu->options.screen_x;
  if (row >= 1 && row <= 4 && abs(*value + step) <= DC_OPTIONS_SCREEN_LIMIT)
    *value += step;
}

/* 1D9F6F0: and another one each 250 ms while it is held. */
void dc_live_menu_hold(dc_live_menu_t *menu, int held, uint32_t now_ms) {
  if (menu->dialog != DC_LIVE_DIALOG_SCREEN || !held)
    menu->screen_hold_ms = 0;
  else if (menu->screen_hold_ms == 0)
    menu->screen_hold_ms = now_ms != 0 ? now_ms : 1;
  else if (now_ms - menu->screen_hold_ms >= 250u) {
    menu->screen_hold_ms = now_ms;
    lp_screen_step(menu);
  }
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
  case DC_LIVE_DIALOG_DIPLOMACY:
    if (menu->diplomacy.popup >= 0) { /* only the list of stances */
      menu->selected = menu->diplomacy.popup * 5;
      menu->diplomacy.popup = -1;
      return;
    }
    row = LP_MENU_DIPLOMACY;
    break;
  case DC_LIVE_DIALOG_SCREEN: /* 1D9F860 builds the options again */
    menu->options.screen_x = menu->screen_x;
    menu->options.screen_y = menu->screen_y;
    menu->dialog = DC_LIVE_DIALOG_OPTIONS;
    menu->selected = 2;
    return;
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
    else if (menu->selected >= 20 && menu->selected < 23) {
      menu->minimap_mode = menu->selected - 20;
      menu->dialog = DC_LIVE_DIALOG_NONE;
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
      menu->selected = DC_LIVE_DIPLOMACY_OK;
      memset(menu->diplomacy.tribute, 0, sizeof menu->diplomacy.tribute);
      memset(menu->diplomacy.spent, 0, sizeof menu->diplomacy.spent);
      return DC_LIVE_MENU_CONTINUE;
    case 19:
      menu->dialog = DC_LIVE_DIALOG_MEMORY;
      break;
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
  case DC_LIVE_DIALOG_SCREEN:
    if (menu->selected == 0)
      menu->options.screen_x = menu->options.screen_y = 0;
    else if (menu->selected < 5)
      lp_screen_step(menu);
    else {
      if (menu->selected == 5) { /* kept even if the options are cancelled */
        menu->screen_x = menu->original_options.screen_x = menu->options.screen_x;
        menu->screen_y = menu->original_options.screen_y = menu->options.screen_y;
      }
      dc_live_menu_back(menu);
    }
    break;
  case DC_LIVE_DIALOG_OPTIONS:
    if (menu->selected == 10) {
      menu->original_options = menu->options;
      dc_live_menu_back(menu);
      return DC_LIVE_MENU_APPLY_OPTIONS;
    }
    if (menu->selected == 11)
      dc_live_menu_back(menu);
    else if (menu->selected == 0)
      return DC_LIVE_MENU_INSTRUCTIONS;
    else if (menu->selected == 2) {
      menu->screen_x = menu->options.screen_x;
      menu->screen_y = menu->options.screen_y;
      menu->screen_hold_ms = 0;
      menu->dialog = DC_LIVE_DIALOG_SCREEN;
      menu->selected = 0;
    } else if (lp_option_editable(menu->selected))
      dc_live_menu_adjust(menu, 1);
    else
      fprintf(stderr, "live play: original configuration control %d "
                      "is not yet ported\n", lp_config_labels[menu->selected]);
    break;
  case DC_LIVE_DIALOG_DIPLOMACY: {
    const int item = menu->selected;
    static const uint8_t stances[3] = {3, 1, 0};
    if (!lp_diplomacy_item(menu, item))
      break;
    if (item >= DC_LIVE_DIPLOMACY_LIST) {
      menu->diplomacy.stance[menu->diplomacy.popup] = stances[item - DC_LIVE_DIPLOMACY_LIST];
      dc_live_menu_back(menu);
    } else if (item == DC_LIVE_DIPLOMACY_CANCEL)
      dc_live_menu_back(menu);
    else if (item == DC_LIVE_DIPLOMACY_OK) {
      menu->dialog = DC_LIVE_DIALOG_NONE;
      return DC_LIVE_MENU_DIPLOMACY;
    } else if (item == DC_LIVE_DIPLOMACY_CLEAR) {
      memset(menu->diplomacy.tribute, 0, sizeof menu->diplomacy.tribute);
      memset(menu->diplomacy.spent, 0, sizeof menu->diplomacy.spent);
    } else if (item == DC_LIVE_DIPLOMACY_ALLIED)
      menu->diplomacy.allied = !menu->diplomacy.allied;
    else if (item % 5 == 0) {
      menu->diplomacy.popup = item / 5;
      menu->selected = DC_LIVE_DIPLOMACY_LIST +
          (menu->diplomacy.stance[item / 5] == 0 ? 2 :
           menu->diplomacy.stance[item / 5] == 1 ? 1 : 0);
    } else
      lp_diplomacy_add(menu, item / 5, item % 5 - 1);
    break;
  }
  case DC_LIVE_DIALOG_MEMORY:
    if (menu->selected < 3)
      return DC_LIVE_MENU_SAVE_GAME + menu->selected;
    dc_live_menu_back(menu);
    break;
  default: dc_live_menu_back(menu); break;
  }
  return DC_LIVE_MENU_CONTINUE;
}

#ifdef _arch_dreamcast
/* The texture has the power of two width, the frame only the visible one. */
static void lp_upload_frame(const uint16_t *fb, pvr_ptr_t texture) {
  for (unsigned y = 0; y < DC_LIVE_SCREEN_H; ++y)
    pvr_txr_load(fb + y * DC_LIVE_SCREEN_W,
                 (uint16_t *)texture + y * DC_LIVE_TEX_W,
                 DC_LIVE_SCREEN_W * sizeof *fb);
}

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
/* 32E6B0: the mark where an order to the ground was given; one at a time. */
static int lp_mark_order(ps2_live_world_t *w, float x, float y) {
  return ps2_live_world_emit_command_marker(w, 0xB91, 0, -1, x, y, 1);
}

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

/* ------------------------------------------------------------------------
 * Saved games (33DAF0 and 341040). The two backgrounds stay in video memory,
 * because during a game there is no room for them in main memory.
 * ------------------------------------------------------------------------ */

enum { LP_SLP_SAVES = 56110, LP_SLP_SAVES_LIST = 56258, LP_SLP_SAVES_PANEL = 56100 };

typedef struct {
  lp_cache_t *cache;
  uint16_t *fb;
  uint32_t *screen, *panel; /* video memory, 32 bit access */
  int panel_w, panel_h;
} lp_saves_art_t;

/* Draws a frame of a kind 1 SLP over fb, a few rows at a time. */
static int lp_saves_picture(lp_cache_t *c, const uint16_t *lut, int32_t slp, unsigned frame,
                            uint16_t *fb, int left, int top, int *width, int *height) {
  uint8_t record[16], *rows = NULL;
  uint32_t off = 0, sz = 0, pixels;
  int w, h, stride, rc = -1;
  enum { ROWS = 16 };
  if (!c->ar_ready || !c->pal_ready ||
      drs_find(&c->ar1, "slp", slp, &off, &sz) != 0 || sz < 8u + 16u * (frame + 1u) ||
      drs_read_at(c->fa, off + 8u + 16u * frame, record, sizeof record) != 0)
    return -1;
  pixels = rd_le32(record);
  w = rd_le16(record + 8);
  h = rd_le16(record + 10);
  stride = (w + 7) & ~7;
  if (w <= 0 || h <= 0 || left + w > DC_LIVE_SCREEN_W || top + h > DC_LIVE_SCREEN_H ||
      (uint64_t)pixels + (uint64_t)stride * (uint64_t)h > sz ||
      (rows = malloc((size_t)stride * ROWS)) == NULL)
    return -1;
  for (int y = 0; y < h; y += ROWS) {
    int count = h - y < ROWS ? h - y : ROWS;
    if (drs_read_at(c->fa, off + pixels + (uint32_t)(y * stride), rows,
                    (size_t)(count * stride)) != 0)
      goto done;
    for (int k = 0; k < count; ++k) {
      uint16_t *out = fb + (top + y + k) * DC_LIVE_SCREEN_W + left;
      for (int x = 0; x < w; ++x)
        if (rows[k * stride + x] != 255u)
          out[x] = lut[rows[k * stride + x]];
    }
  }
  if (width != NULL)
    *width = w;
  if (height != NULL)
    *height = h;
  rc = 0;
done:
  free(rows);
  return rc;
}

static void lp_saves_copy(uint32_t *vram, uint16_t *fb, int left, int top, int w, int h,
                          int store) {
  for (int y = 0; y < h; ++y) {
    uint32_t *row = (uint32_t *)(void *)(fb + (top + y) * DC_LIVE_SCREEN_W + left);
    for (int x = 0; x < w / 2; ++x, ++vram)
      if (store)
        *vram = row[x];
      else
        row[x] = *vram;
  }
}

/* The panel goes at 157,129; one pixel to the left keeps 32 bit copies. */
static int lp_saves_load_art(lp_saves_art_t *art) {
  memset(art->fb, 0, (size_t)DC_LIVE_SCREEN_W * DC_LIVE_SCREEN_H * sizeof *art->fb);
  art->screen = pvr_mem_malloc((size_t)DC_LIVE_SCREEN_W * DC_LIVE_SCREEN_H * 2u);
  if (art->screen == NULL ||
      lp_saves_picture(art->cache, art->cache->lut, LP_SLP_SAVES, 0, art->fb, 0, 0, NULL, NULL) < 0 ||
      lp_saves_picture(art->cache, art->cache->lut, LP_SLP_SAVES_LIST, 1, art->fb, 57, 79,
                       NULL, NULL) < 0)
    return -1;
  lp_saves_copy(art->screen, art->fb, 0, 0, DC_LIVE_SCREEN_W, DC_LIVE_SCREEN_H, 1);
  if (lp_saves_picture(art->cache, art->cache->lut, LP_SLP_SAVES_PANEL, 0, art->fb, 157, 129,
                       &art->panel_w, &art->panel_h) < 0)
    return -1;
  art->panel_w = (art->panel_w + 2) & ~1;
  art->panel = pvr_mem_malloc((size_t)art->panel_w * (size_t)art->panel_h * 2u);
  if (art->panel == NULL ||
      lp_img_get(art->cache, LP_IMG_BUTTON, LP_SLP_BUTTON, 0) == NULL)
    return -1;
  lp_saves_copy(art->panel, art->fb, 156, 129, art->panel_w, art->panel_h, 1);
  return 0;
}

static int lp_saves_screen(void *context) {
  lp_saves_art_t *art = context;
  lp_saves_copy(art->screen, art->fb, 0, 0, DC_LIVE_SCREEN_W, DC_LIVE_SCREEN_H, 0);
  return 0;
}

static int lp_saves_panel(void *context) {
  lp_saves_art_t *art = context;
  lp_saves_copy(art->panel, art->fb, 156, 129, art->panel_w, art->panel_h, 0);
  return 0;
}

static int lp_saves_button(void *context, int x, int y, int w, int h, unsigned label,
                           int focused) {
  lp_saves_art_t *art = context;
  lp_draw_button(art->cache, art->fb, DC_LIVE_SCREEN_W, DC_LIVE_SCREEN_W, DC_LIVE_SCREEN_H, x, y,
                 w, h, ps2_ui_string(label), focused);
  return 0;
}

/* What the pad and the mouse did on a whole screen since the last call. */
typedef struct {
  uint64_t last;
  float rest_x, rest_y;
  int moved, click, direction, accept, back; /* direction 0..3: up, down, left, right */
} lp_screen_input_t;

static void lp_screen_input(lp_screen_input_t *in, lp_ui_state_t *ui, uint32_t *prev_buttons) {
  maple_device_t *controller = lp_controller_device();
  cont_state_t *pad = controller != NULL ? maple_dev_status(controller) : NULL;
  const dc_display_viewport_t viewport = dc_display_viewport();
  const uint32_t held = pad != NULL ? pad->buttons : 0, pressed = held & ~*prev_buttons;
  uint32_t mouse_held = 0, mouse_pressed = 0, mouse_released = 0;
  uint64_t now = timer_ms_gettime64();
  const float dt = (float)(now - in->last > 100u ? 100u : now - in->last) / 1000.0f;
  const int old_x = ui->cur_x, old_y = ui->cur_y;
  int mdx, mdy;
  in->last = now;
  *prev_buttons = held;
  if (pad != NULL) {
    in->rest_x += abs(pad->joyx) > 16 ? (float)pad->joyx * 3.3f * dt : 0.0f;
    in->rest_y += abs(pad->joyy) > 16 ? (float)pad->joyy * 3.3f * dt : 0.0f;
  }
  if (mouse_read_edges(&mdx, &mdy, &mouse_held, &mouse_pressed, &mouse_released)) {
    in->rest_x += (float)mdx * DC_LIVE_SCREEN_W / (float)viewport.width;
    in->rest_y += (float)mdy * DC_LIVE_SCREEN_H / (float)viewport.height;
  }
  ui->cur_x += (int)in->rest_x;
  ui->cur_y += (int)in->rest_y;
  in->rest_x -= (float)(int)in->rest_x;
  in->rest_y -= (float)(int)in->rest_y;
  ui->cur_x = ui->cur_x < 4 ? 4 : ui->cur_x > DC_LIVE_SCREEN_W - 5 ? DC_LIVE_SCREEN_W - 5 : ui->cur_x;
  ui->cur_y = ui->cur_y < 4 ? 4 : ui->cur_y > DC_LIVE_SCREEN_H - 5 ? DC_LIVE_SCREEN_H - 5 : ui->cur_y;
  in->moved = ui->cur_x != old_x || ui->cur_y != old_y;
  in->click = (mouse_released & MOUSE_LEFTBUTTON) != 0;
  in->accept = (pressed & CONT_A) != 0;
  in->back = (pressed & CONT_B) || (mouse_pressed & MOUSE_RIGHTBUTTON);
  in->direction = -1;
  if (pressed & CONT_DPAD_UP) in->direction = 0;
  if (pressed & CONT_DPAD_DOWN) in->direction = 1;
  if (pressed & CONT_DPAD_LEFT) in->direction = 2;
  if (pressed & CONT_DPAD_RIGHT) in->direction = 3;
}

/* Runs the screen until the player leaves it; saves->result says how. -1 if
 * it cannot be drawn. */
static int lp_saves_run(dc_saves_t *saves, lp_cache_t *cache, lp_ui_state_t *ui, uint16_t *fb,
                        pvr_ptr_t texture, pvr_poly_hdr_t *header, uint32_t *prev_buttons) {
  lp_saves_art_t art = {.cache = cache, .fb = fb};
  const dc_saves_draw_t draw = {&art, {fb, DC_LIVE_SCREEN_W, DC_LIVE_SCREEN_W, DC_LIVE_SCREEN_H},
                                lp_saves_screen, lp_saves_panel, lp_saves_button};
  lp_screen_input_t in = {.last = timer_ms_gettime64()};
  int dirty = 1, rc = lp_saves_load_art(&art);
  ui->cur_kind = LP_CUR_ARROW;
  while (rc == 0 && saves->result == DC_SAVES_OPEN) {
    int hover;
    lp_screen_input(&in, ui, prev_buttons);
    hover = dc_saves_hit(saves, ui->cur_x, ui->cur_y);
    dirty |= in.moved;
    if ((in.moved || in.click) && hover >= 0)
      saves->selected = hover;
    dirty |= dc_saves_input(saves, in.direction, in.accept || (in.click && hover >= 0), in.back);
    if (dirty && saves->result == DC_SAVES_OPEN) {
      rc = dc_saves_draw(saves, &draw);
      render_cursor(cache, ui, fb, DC_LIVE_SCREEN_W, DC_LIVE_SCREEN_W, DC_LIVE_SCREEN_H);
      lp_upload_frame(fb, texture);
    }
    dirty = 0;
    pvr_emit_screen(header);
    dirty |= dc_saves_update(saves, (uint32_t)timer_ms_gettime64());
  }
  if (rc < 0)
    fprintf(stderr, "live play: the saved games screen cannot be drawn\n");
  if (art.screen != NULL || art.panel != NULL)
    pvr_wait_render_done();
  if (art.screen != NULL)
    pvr_mem_free(art.screen);
  if (art.panel != NULL)
    pvr_mem_free(art.panel);
  return rc;
}

/* A page of the instructions: its background in video memory, and the picture
 * of the mouse it shows, up to 62 KB. */
typedef struct {
  lp_cache_t *cache;
  uint16_t *fb, lut[256];
  uint32_t *vram;
  uint8_t *picture;
  uint32_t picture_size;
  unsigned picture_slp;
} lp_instr_art_t;

/* The backgrounds of the .sin 55210, 55208, 55209 and 55211, and their colours. */
static int lp_instr_load_page(lp_instr_art_t *art, dc_screen_t screen) {
  const int parchment = screen == DC_SCREEN_INSTRUCTIONS || screen == DC_SCREEN_INSTR_MOUSE ||
                        screen == DC_SCREEN_INSTR_PAD;
  const int32_t slp = screen == DC_SCREEN_INSTRUCTIONS ? 56271
                      : screen == DC_SCREEN_INSTR_MOUSE ? 56268
                      : screen == DC_SCREEN_INSTR_PAD ? 56278 : 56272;
  enum { PATCH_BYTES = DC_INSTR_PATCH_W * DC_INSTR_PATCH_H * 2 };
  uint8_t rgb[256][3];
  uint16_t *patch;
  int rc;
  if (drs_load_palette(art->cache->fa, &art->cache->ar1, parchment ? 55207 : 50500, rgb) != 0)
    return -1;
  for (int i = 0; i < 256; ++i)
    art->lut[i] = rgb_to_565(rgb[i][0], rgb[i][1], rgb[i][2]);
  memset(art->fb, 0, (size_t)DC_LIVE_SCREEN_W * DC_LIVE_SCREEN_H * sizeof *art->fb);
  if (screen == DC_SCREEN_INSTR_MOUSE) { /* the piece of the other page over it */
    if ((patch = malloc(PATCH_BYTES)) == NULL)
      return -1;
    rc = lp_saves_picture(art->cache, art->lut, DC_INSTR_PATCH_SLP, 0, art->fb, 0, 0, NULL, NULL);
    for (int y = 0; y < DC_INSTR_PATCH_H; ++y)
      memcpy(patch + y * DC_INSTR_PATCH_W,
             art->fb + (DC_INSTR_PATCH_Y + y) * DC_LIVE_SCREEN_W + DC_INSTR_PATCH_X,
             DC_INSTR_PATCH_W * 2);
    if (rc == 0)
      rc = lp_saves_picture(art->cache, art->lut, slp, 0, art->fb, 0, 0, NULL, NULL);
    for (int y = 0; y < DC_INSTR_PATCH_H; ++y)
      memcpy(art->fb + (DC_INSTR_PATCH_Y + y) * DC_LIVE_SCREEN_W + DC_INSTR_PATCH_X,
             patch + y * DC_INSTR_PATCH_W, DC_INSTR_PATCH_W * 2);
    free(patch);
  } else
    rc = lp_saves_picture(art->cache, art->lut, slp, 0, art->fb, 0, 0, NULL, NULL);
  if (rc == 0)
    lp_saves_copy(art->vram, art->fb, 0, 0, DC_LIVE_SCREEN_W, DC_LIVE_SCREEN_H, 1);
  return rc;
}

static int lp_instr_picture(void *context, unsigned slp, int x, int y) {
  lp_instr_art_t *art = context;
  const uint8_t *r;
  uint32_t at, size;
  int w, h, stride;
  if (art->picture == NULL || art->picture_slp != slp) {
    free(art->picture);
    art->picture = NULL;
    if (drs_find(&art->cache->ar1, "slp", (int32_t)slp, &at, &size) != 0 || size < 24u)
      return -1;
    lp_make_room(art->cache, size, NULL, -1);
    if (drs_read_blob(art->cache->fa, at, size, &art->picture) != 0) {
      art->picture = NULL;
      return -1;
    }
    art->picture_slp = slp;
    art->picture_size = size;
  }
  r = art->picture + 8;
  at = rd_le32(r);
  w = rd_le16(r + 8);
  h = rd_le16(r + 10);
  stride = (w + 7) & ~7;
  x -= (int16_t)rd_le16(r + 12);
  y -= (int16_t)rd_le16(r + 14);
  if ((uint64_t)at + (uint64_t)stride * (uint64_t)h > art->picture_size)
    return -1;
  for (int k = 0; k < h; ++k)
    for (int i = 0; i < w; ++i) {
      const uint8_t c = art->picture[at + (uint32_t)(k * stride + i)];
      if (c != 255u && x + i >= 0 && x + i < DC_LIVE_SCREEN_W && y + k >= 0 &&
          y + k < DC_LIVE_SCREEN_H)
        art->fb[(y + k) * DC_LIVE_SCREEN_W + x + i] = art->lut[c];
    }
  return 0;
}

/* 1DA1350 opens 1DA4F40 over the game: the pages of the main menu, until the
 * player goes back to the options. */
static void lp_instructions_run(lp_cache_t *cache, lp_ui_state_t *ui, uint16_t *fb,
                                pvr_ptr_t texture, pvr_poly_hdr_t *header,
                                uint32_t *prev_buttons, int audio) {
  static const uint8_t parchment[6] = {122, 94, 73, 73, 72, 58},
                       first[6] = {227, 181, 145, 57, 72, 56};
  static const menu_direction_t directions[4] = {MENU_UP, MENU_DOWN, MENU_LEFT, MENU_RIGHT};
  lp_instr_art_t art = {.cache = cache, .fb = fb};
  lp_screen_input_t in = {.last = timer_ms_gettime64()};
  dc_screen_t screen = DC_SCREEN_INSTRUCTIONS, loaded = DC_SCREEN_COUNT;
  int selected = 0, lit = -1, rc = 0;
  lp_make_room(cache, 128u * 1024u, NULL, -1);
  art.vram = pvr_mem_malloc((size_t)DC_LIVE_SCREEN_W * DC_LIVE_SCREEN_H * 2u);
  if (art.vram == NULL)
    rc = -1;
  ui->cur_kind = LP_CUR_ARROW;
  while (rc == 0 && dc_instructions_is_page(screen)) {
    const int bright = ((timer_ms_gettime64() / 500u) & 1u) == 0;
    const int before = selected;
    int dirty = screen != loaded || bright != lit, hover, accept;
    if (screen != loaded) {
      rc = lp_instr_load_page(&art, screen);
      loaded = screen;
      in.last = timer_ms_gettime64();
    }
    lit = bright;
    lp_screen_input(&in, ui, prev_buttons);
    hover = ps2_menu_hit(screen, ui->cur_x, ui->cur_y);
    if ((in.moved || in.click) && hover >= 0)
      selected = hover;
    if (in.direction >= 0)
      selected = ps2_menu_move(screen, selected, directions[in.direction]);
    accept = in.accept || (in.click && hover >= 0);
    dirty |= in.moved || selected != before;
    if (audio && (in.back || accept || in.direction >= 0))
      (void)ps2_audio_play(0x40ff, 64, 127, dc_options_get()->sound_volume);
    if (in.back)
      selected = ps2_menu_back(&screen);
    else if (accept) {
      const dc_screen_t from = screen;
      if (selected == ps2_menu_count(screen) - 1)
        selected = ps2_menu_back(&screen); /* its Cancel is always the last */
      else {
        (void)ps2_menu_activate(&screen, selected, NULL);
        if (screen != from)
          selected = 0;
      }
    }
    if (rc == 0 && dirty && screen == loaded) {
      const uint8_t *bevel = screen == DC_SCREEN_INSTRUCTIONS ? first
                             : screen <= DC_SCREEN_INSTR_PAD ? parchment : lp_bevel;
      dc_instructions_draw_t draw = {
          .context = &art,
          .surface = {fb, DC_LIVE_SCREEN_W, DC_LIVE_SCREEN_W, DC_LIVE_SCREEN_H},
          .text = {0xFFFF, 0},
          .focus = {rgb_to_565(255, 255, 0), 0},
          .lit = lit,
          .picture = lp_instr_picture};
      for (int i = 0; i < 6; ++i)
        draw.bevel[i] = art.lut[bevel[i]];
      lp_saves_copy(art.vram, fb, 0, 0, DC_LIVE_SCREEN_W, DC_LIVE_SCREEN_H, 0);
      dc_instructions_draw(&draw, screen, selected);
      render_cursor(cache, ui, fb, DC_LIVE_SCREEN_W, DC_LIVE_SCREEN_W, DC_LIVE_SCREEN_H);
      lp_upload_frame(fb, texture);
    }
    pvr_emit_screen(header);
  }
  if (rc < 0)
    fprintf(stderr, "live play: the instructions cannot be drawn\n");
  free(art.picture);
  if (art.vram != NULL) {
    pvr_wait_render_done();
    pvr_mem_free(art.vram);
  }
}

/* The game being played, ready for the card or to come back to it. */
static int lp_saves_encode(const ps2_live_world_t *world, lp_cache_t *cache,
                           const dc_live_game_t *game, float cam_x, float cam_y,
                           uint8_t **data, size_t *size) {
  ps2_live_save_info_t info = game->info;
  uint64_t start = timer_ms_gettime64();
  lp_make_room(cache, 512u * 1024u, NULL, -1);
  dc_saves_set_view(&info, cam_x, cam_y);
  if (ps2_live_save_write(world, &info, data, size) < 0) {
    fprintf(stderr, "live play: cannot save: %s\n", ps2_live_save_last_error());
    return -1;
  }
  printf("live play: game of %lu bytes ready in %lu ms\n", (unsigned long)*size,
         (unsigned long)(timer_ms_gettime64() - start));
  return 0;
}
#endif

int dc_live_play_run(ps2_campaign_session_t *session, const char *data_path,
                     const char *elf_path, dc_live_game_t *game) {
#ifndef _arch_dreamcast
  (void)session;
  (void)data_path;
  (void)elf_path;
  (void)game;
  return 0;
#else
  ps2_live_save_info_t loading;
  ps2_live_world_t *world = NULL;
  lp_cache_t *cache = NULL;
  uint16_t *fb16 = NULL;
  pvr_ptr_t texture = NULL;
  pvr_poly_cxt_t context;
  pvr_poly_hdr_t header;
  lp_ui_state_t ui;
  float cam_x, cam_y;
  uint32_t prev_buttons = 0;
  int y_tap = 0; /* Y went down and no click has used it yet */
  int prev_ltrigger = 0, prev_rtrigger = 0;
  int prev_cur_x = -1, prev_cur_y = -1;
  float joy_accum_x = 0.0f, joy_accum_y = 0.0f;
  int mouse_rest_x = 0, mouse_rest_y = 0;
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
  uint32_t speed_rest = 0;
#ifdef AOE2DC_LIVE_AUTOTEST
  unsigned autotest_frames = 0;
  uint64_t autotest_start;
#endif

  if (session == NULL || session->world == NULL || data_path == NULL ||
      elf_path == NULL || game == NULL) {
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
  if (game->load != NULL) {
    if (ps2_live_save_peek(game->load, game->load_size, &loading) < 0) {
      rc = DC_LIVE_LOAD_FAILED;
      goto cleanup;
    }
    /* 119858 as when the game was started, for the same units and trees. */
    ps2_func_119858(loading.start_random);
  }
  world = ps2_live_world_create_consuming(session, elf_path);
  if (world == NULL) {
    error = ps2_live_world_last_error();
    if (game->load != NULL)
      rc = DC_LIVE_LOAD_FAILED;
    goto cleanup;
  }
  if (game->load != NULL) {
    uint64_t start = timer_ms_gettime64();
    if (ps2_live_save_load(world, game->load, game->load_size) < 0) {
      rc = DC_LIVE_LOAD_FAILED;
      goto cleanup;
    }
    printf("live play: saved game loaded in %lu ms, %lu bytes, t=%lu ms\n",
           (unsigned long)(timer_ms_gettime64() - start),
           (unsigned long)game->load_size, (unsigned long)world->world_time_ms);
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
  fb16 = calloc((size_t)DC_LIVE_SCREEN_W * DC_LIVE_SCREEN_H, sizeof *fb16);
  if (cache == NULL || fb16 == NULL) {
    snprintf(error_message, sizeof error_message,
             "out of memory (graphic cache and framebuffer: %lu bytes needed, "
             "%lu free)",
             (unsigned long)(sizeof *cache +
                             (size_t)DC_LIVE_SCREEN_W * DC_LIVE_SCREEN_H * sizeof *fb16),
             (unsigned long)ps2_memory_free_bytes());
    error = error_message;
    goto cleanup;
  }
  lp_cache_init(cache, data_path);
  ps2_memory_set_reclaim(lp_reclaim, cache);

  if (!ps2_live_world_start_view(world, session->random_map ? NULL : &session->world->scenario,
                                 &cam_x, &cam_y)) {
    cam_x = (float)world->map_copy.width * 0.5f;
    cam_y = (float)world->map_copy.height * 0.5f;
  }

  if (game->load != NULL) {
    const dc_saves_view_t view = dc_saves_view(&loading);
    if (view.camera_x >= 0.0f && view.camera_x < (float)world->map_copy.width &&
        view.camera_y >= 0.0f && view.camera_y < (float)world->map_copy.height) {
      cam_x = view.camera_x;
      cam_y = view.camera_y;
    }
    free(game->load);
    free(game->previous);
    game->load = game->previous = NULL;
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
  if (game->load_failed) {
    dc_saves_t saves;
    game->load_failed = 0;
    dc_saves_open_message(&saves, DC_SAVES_LOAD, dc_saves_vmu(), 50126);
    (void)lp_saves_run(&saves, cache, &ui, fb16, texture, &header, &prev_buttons);
    dc_saves_close(&saves);
    last_ms = timer_ms_gettime64();
  }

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
          /* Keep the fractions, or slow movement loses up to a fifth. */
          dc_display_viewport_t viewport = dc_display_viewport();
          mouse_rest_x += mdx * DC_LIVE_SCREEN_W;
          mouse_rest_y += mdy * DC_LIVE_SCREEN_H;
          mdx = mouse_rest_x / viewport.width;
          mdy = mouse_rest_y / viewport.height;
          mouse_rest_x -= mdx * viewport.width;
          mouse_rest_y -= mdy * viewport.height;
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
      dc_live_menu_hold(&ui.menu, (held & CONT_A) != 0 ||
                                      ((mouse_held & MOUSE_LEFTBUTTON) && hover == ui.menu.selected),
                        (uint32_t)now_ms);
      if ((pressed & CONT_B) || (mouse_pressed & MOUSE_RIGHTBUTTON))
        dc_live_menu_back(&ui.menu);
      else if (activate) {
        const int shortcuts = ui.menu.dialog == DC_LIVE_DIALOG_SHORTCUTS;
        int request = dc_live_menu_activate(&ui.menu);
        if (shortcuts)
          ui.minimap_mode = ui.menu.minimap_mode;
        if (request == DC_LIVE_MENU_BUILDING_COUNTS)
          ui.show_building_counts = ui.menu.show_building_counts;
        if (ui.menu.dialog == DC_LIVE_DIALOG_OBJECTIVES)
          world->objectives_changed = 0; /* 1D988E0 */
        if (request == DC_LIVE_MENU_CONTROL_GROUP) {
          if (ps2_live_world_control_group(world, ui.menu.group_number,
                                           ui.menu.group_mode) < 0) {
            error = "control group command failed";
            rc = -1;
            goto cleanup;
          }
          ui.build_master_id = -1;
        }
        if (request == DC_LIVE_MENU_DIPLOMACY &&
            dc_live_menu_apply_diplomacy(&ui.menu, world) < 0) {
          error = "diplomacy order failed";
          rc = -1;
          goto cleanup;
        }
        if (request == DC_LIVE_MENU_SHORTCUT && ui.menu.selected == 19)
          ui.build_master_id = DC_LIVE_TARGET_SIGNAL; /* 24DCF0 */
        else if (request == DC_LIVE_MENU_SHORTCUT &&
                 (ui.menu.selected == 15 || ui.menu.selected == 16)) {
          ui.review = ps2_live_help_review(world, ui.review - 1,
                                           ui.menu.selected == 15 ? 1 : -1) + 1;
          ui.review_left = world->chat_left_ms[0];
        } else if (request == DC_LIVE_MENU_SHORTCUT && ui.menu.selected == 17) {
          ui.show_stats = !ui.show_stats; /* 24CAE0 */
          ui.stats_ms = 0;
        } else if (request == DC_LIVE_MENU_SHORTCUT) {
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
          rc = DC_LIVE_RESTART;
          goto cleanup;
        }
        if (request >= DC_LIVE_MENU_SAVE_GAME && request <= DC_LIVE_MENU_DELETE_GAME) {
          const dc_saves_mode_t mode = (dc_saves_mode_t)(request - DC_LIVE_MENU_SAVE_GAME);
          dc_saves_t saves;
          uint8_t *now_playing = NULL;
          size_t now_size = 0;
          if (audio_open)
            (void)ps2_audio_play(0x40ff, 64, 127, dc_options_get()->sound_volume);
          if (mode != DC_SAVES_DELETE)
            (void)lp_saves_encode(world, cache, game, cam_x, cam_y, &now_playing, &now_size);
          if (mode == DC_SAVES_LOAD && now_playing == NULL)
            /* Without it a bad file would end the game being played. */
            dc_saves_open_message(&saves, mode, dc_saves_vmu(), 50126);
          else
            dc_saves_open(&saves, mode, dc_saves_vmu(),
                          mode == DC_SAVES_SAVE ? now_playing : NULL, now_size);
          lp_keep_dialog_background(cache, -1);
          (void)lp_saves_run(&saves, cache, &ui, fb16, texture, &header, &prev_buttons);
          if (saves.result == DC_SAVES_LOADED) {
            free(game->previous);
            game->previous = now_playing;
            game->previous_size = now_size;
            game->load = saves.data;
            game->load_size = saves.size;
            saves.data = NULL;
            dc_saves_close(&saves);
            rc = DC_LIVE_LOAD;
            goto cleanup;
          }
          if (mode == DC_SAVES_LOAD)
            free(now_playing);
          dc_saves_close(&saves);
          last_ms = timer_ms_gettime64();
        }
        if (request == DC_LIVE_MENU_INSTRUCTIONS) {
          lp_keep_dialog_background(cache, -1);
          lp_instructions_run(cache, &ui, fb16, texture, &header, &prev_buttons, audio_open);
          last_ms = timer_ms_gettime64();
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
           ui.menu.dialog == DC_LIVE_DIALOG_SCREEN ||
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
    ui.commands.gather = ui.build_master_id == DC_LIVE_TARGET_GATHER;
    command_count = ui.panel_wide ? 0
                                  : dc_live_commands_list(world, &ui.commands,
                                                           commands);
    if (command_count < 0) {
      error = "command catalogue failed";
      rc = -1;
      goto cleanup;
    }
    if (dc_live_play_tap(&y_tap, held & CONT_Y, pressed & CONT_Y, released & CONT_Y,
                         (pressed & (CONT_A | CONT_B)) || mouse_pressed || mouse_released,
                         pressed & CONT_X) &&
        command_count > 0) {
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
    if ((mouse_pressed & MOUSE_LEFTBUTTON) && ui.build_master_id == -1 &&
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
      int hud_btn = lp_hud_button_hit(ui.cur_x, ui.cur_y), minimap_target = 0;
      if (ui.build_master_id < -1 && in_view) {
        /* 30A7F0 modes 0x71 and 0x69: one click, then back to normal. */
        int done;
        float wx, wy;
        ps2_object_t *target;
        if (lp_pick_terrain(&world->map_copy, cam_x, cam_y, ui.cur_x, ui.cur_y,
                            &wx, &wy) < 0 ||
            lp_pick_object(world, cache, cam_x, cam_y, ui.cur_x, ui.cur_y,
                            &target) < 0 ||
            (done = dc_live_play_order_target(world, ui.build_master_id, target,
                                              wx, wy)) < 0) {
          error = "garrison order failed";
          rc = -1;
          goto cleanup;
        }
        if (done > 0 && (ui.build_master_id == DC_LIVE_TARGET_PATROL ||
                         ui.build_master_id == DC_LIVE_TARGET_GROUND ||
                         ui.build_master_id == DC_LIVE_TARGET_UNLOAD ||
                         ui.build_master_id == DC_LIVE_TARGET_SIGNAL) &&
            lp_mark_order(world, wx, wy) < 0) {
          error = "order mark failed";
          rc = -1;
          goto cleanup;
        }
        if (audio_open && (done == 0 || ui.build_master_id == DC_LIVE_TARGET_GATHER))
          (void)ps2_audio_play(done == 0 ? 0x4028 : 0x4073, 64, 127,
                               dc_options_get()->sound_volume);
        ui.build_master_id = -1;
      } else if ((minimap_target = dc_live_play_target_minimap(
                      world, ui.build_master_id, ui.cur_x, ui.cur_y)) != 0) {
        if (minimap_target < 0) {
          error = "minimap order failed";
          rc = -1;
          goto cleanup;
        }
        if (ui.build_master_id == DC_LIVE_TARGET_SIGNAL)
          ui.build_master_id = -1; /* the gather point can be tried again */
        else if (audio_open)
          (void)ps2_audio_play(0x4073, 64, 127, dc_options_get()->sound_volume);
      } else if (ui.build_master_id >= 0 && in_view) {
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
          if (lp_mark_order(world, preview.world_x, preview.world_y) < 0) {
            error = "order mark failed";
            rc = -1;
            goto cleanup;
          }
        } else if (placed == -2) {
          ui.warn_text = 3094;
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
        ui.menu.minimap_mode = ui.minimap_mode;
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
        /* 247190: with Shift, here Y, five units at once. */
        if ((held & CONT_Y) != 0 && commands[slot < LP_MAX_CMDS ? slot : 0].kind ==
                                        PS2_LIVE_CMD_TRAIN && slot < LP_MAX_CMDS
                ? dc_live_commands_queue(world, &ui.commands, slot, 5) < 0
                : dc_live_commands_activate(world, &ui.commands, slot,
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
      const int slot = ui.panel_wide ? -1 : dc_live_commands_hit(
          &ui.commands, lp_commands_use_icons(world, commands, command_count),
          ui.cur_x, ui.cur_y);
      if (ui.build_master_id != -1) {
        ui.build_master_id = -1;
      } else if (slot >= 0) { /* one unit less, or five */
        if (dc_live_commands_queue(world, &ui.commands, slot,
                                   (held & CONT_Y) != 0 ? -5 : -1) < 0) {
          error = "production command failed";
          rc = -1;
          goto cleanup;
        }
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
          const int ordered = ps2_live_world_order(world, target, wx, wy);
          const ps2_object_t *first =
              ps2_func_332E60(&world->registry, world->selected_ids[0]);
          if (ordered < 0 || /* a building moves its flag instead */
              (ordered > 0 && target == NULL && first != NULL &&
               ps2_live_world_is_mobile(first) && lp_mark_order(world, wx, wy) < 0)) {
            error = "world order failed";
            rc = -1;
            goto cleanup;
          }
        }
      }
    }

    if (ui.build_master_id < -1 && ui.build_master_id != DC_LIVE_TARGET_SIGNAL &&
        world->selected_count == 0)
      ui.build_master_id = -1;
    if (ui.commands.notice != 0) { /* 24D550 */
      ui.warn_text = ui.commands.notice;
      ui.warn_frames = 120;
      ui.commands.notice = 0;
      if (audio_open)
        (void)ps2_audio_play(0x4028, 64, 127, dc_options_get()->sound_volume);
    }
    {
      const int mode = lp_pointer_mode(ui.build_master_id);
      const int looks = in_view && (mode == PS2_LIVE_POINTER_NORMAL ||
                                    mode == PS2_LIVE_POINTER_HEAL ||
                                    mode == PS2_LIVE_POINTER_CONVERT);
      ps2_object_t *hot = NULL;
      if (ui.cur_x != ui.rest_x || ui.cur_y != ui.rest_y || cam_x != ui.rest_cam_x ||
          cam_y != ui.rest_cam_y) {
        ui.rest_x = ui.cur_x;
        ui.rest_y = ui.cur_y;
        ui.rest_cam_x = cam_x;
        ui.rest_cam_y = cam_y;
        ui.rest_ms = now_ms;
        ui.hover_ms = 0;
      }
      if (!looks || world->selected_count > 0 || now_ms - ui.rest_ms < DC_LIVE_HELP_WAIT_MS ||
          ui.hover_ms == 0 || now_ms - ui.hover_ms >= 500) {
        /* Without a selection the pointer does not change: only a pointer at
         * rest is worth looking for what is under it, twice a second. */
        if (looks && (world->selected_count > 0 ||
                      now_ms - ui.rest_ms >= DC_LIVE_HELP_WAIT_MS)) {
          ui.hover_ms = now_ms;
          if (lp_pick_object(world, cache, cam_x, cam_y, ui.cur_x, ui.cur_y, &hot) < 0) {
            error = "object picking failed";
            rc = -1;
            goto cleanup;
          }
        }
        if (ps2_live_help_hover(world, hot, mode, &ui.hover) < 0) {
          error = "pointer help failed";
          rc = -1;
          goto cleanup;
        }
      }
      ui.cur_kind = ui.hover.cursor;
    }
    {
      dc_live_help_item_t item;
      /* The list is only worth making with a button chosen or pointed at. */
      command_count = ui.panel_wide || (!ui.cmd_focus_visible && ui.cur_y < LP_CLIP_BOTTOM)
                          ? 0 : dc_live_commands_list(world, &ui.commands, commands);
      if (command_count < 0) {
        error = "command catalogue failed";
        rc = -1;
        goto cleanup;
      }
      if (!ui.cmd_focus_visible)
        ui.help_cursor = -1;
      else if (ui.help_cursor != ui.commands.page * LP_MAX_CMDS + ui.commands.cursor) {
        ui.help_cursor = ui.commands.page * LP_MAX_CMDS + ui.commands.cursor;
        ui.help_x = ui.cur_x;
        ui.help_y = ui.cur_y;
      }
      item = lp_help_item(world, cache, &ui, commands, command_count);
      dc_live_help_update(&ui.help, &item, ui.cur_x, ui.cur_y, (held & CONT_Y) != 0, now_ms);
    }
    if (world->objectives_changed == 0)
      ui.menu_lit = 0;
    else if (now_ms - ui.menu_lit_ms > 999) { /* 250030 */
      ui.menu_lit = !ui.menu_lit;
      ui.menu_lit_ms = now_ms;
    }
    if (ps2_live_world_update_gather_flag(world) < 0) {
      error = "gather flag failed";
      rc = -1;
      goto cleanup;
    }

    lp_keep_reserve(cache);
    if (ps2_live_world_tick(world, dc_live_play_step_ms(dt_ms, dc_options_get()->game_speed,
                                                        &speed_rest)) < 0) {
      error = "live world update failed";
      rc = -1;
      goto cleanup;
    }
    if (world->chat_left_ms[0] > ui.review_left)
      ui.review = 0; /* a new message brings the live ones back */
    ui.review_left = world->chat_left_ms[0];
  render:
    lp_update_stats(world, &ui, now_ms);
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
    if (compose_frame(world, cache, cam_x, cam_y, fb16, DC_LIVE_SCREEN_W,
                      DC_LIVE_SCREEN_W, DC_LIVE_SCREEN_H, &ui) < 0) {
      error = "live frame rendering failed";
      rc = -1;
      goto cleanup;
    }
    lp_upload_frame(fb16, texture);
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
  if (rc == DC_LIVE_LOAD_FAILED)
    fprintf(stderr, "live play: could not load the game: %s\n",
            error != NULL ? error : ps2_live_save_last_error());
  if (rc == -1) {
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
    else if (error != error_message)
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
  if (rc == -1) {
    if (audio_open) {
      ps2_audio_music_stop();
      ps2_audio_stream_stop();
    }
    lp_show_error(cache, error_message);
  }
  ps2_memory_set_reclaim(NULL, NULL);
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
