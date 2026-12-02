#include "dc_live_play.h"
#include "dc_kcet_hal.h"
#include "drs.h"
#include "genie_data.h"
#include "ps2_campaign.h"
#include "ps2_audio.h"
#include "ps2_ui.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _arch_dreamcast
#include <dc/maple.h>
#include <dc/maple/controller.h>
#include <dc/maple/mouse.h>
#include <dc/pvr.h>
#include <dc/video.h>
#include <kos/mutex.h>
#include <kos/thread.h>
#include <kos/timer.h>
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
  LP_TILE_HALF_W = 30,
  LP_TILE_HALF_H = 15,
  LP_ELEV_STEP = 15,
  LP_MAX_BLOBS = 48,
  LP_MAX_FRAMES = 64,
  LP_MM_PANEL_X = 0x194,
  /* Minimap window 2432C0 (0x19B, 0x13E, 0xC5 x 99) over the black diamond
   * of frame 1, centred at (104, 64) of the panel, 202 x 101. */
  LP_MM_CX = 0x19B + 0xC5 / 2 - 1,
  LP_MM_CY = 0x13E + 99 / 2,
  LP_MM_HW = 101,
  LP_MM_HH = 50,
  LP_MAX_CMDS = 6,
  LP_CMD_X = 0x17,
  LP_CMD_Y = LP_CLIP_BOTTOM + 8,
  LP_CMD_W = 190,
  LP_CMD_H = 22,
  LP_CMD_STEP = 22,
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
  /* Game screen buttons (23FF80): Menu (56227, 33x33) and the six minimap
   * buttons (56260, 35x35); Menu Dialog row icons btngame2.slp (50726) and
   * its help3_ps.slp picture (56243). */
  LP_SLP_HUD_MENU_BTN = 56227,
  LP_SLP_HUD_MM_BTNS = 56260,
  LP_SLP_MENU_ICONS = 50726,
  LP_SLP_MENU_HELP = 56243,
  LP_SLP_DIPLOMACY_STANCE = 56236,
  LP_SLP_DIPLOMACY_RECIPROCAL = 56237,
  LP_SLP_CONFIG_BUTTON = 53009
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
  LP_XIMG_COUNT = LP_XIMG_CONFIG + 4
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

typedef struct lp_draw_item lp_draw_item_t;

typedef struct {
  FILE *fa;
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
  uint16_t lut[256];
  drs_bitmap_t *ter_tex[LP_MAX_TERRAINS];
  uint8_t ter_frames[LP_MAX_TERRAINS];
  uint8_t ter_tried[LP_MAX_TERRAINS];
  lp_cursor_t cursors[LP_MAX_CURSORS];
  unsigned ncursors;
  uint8_t pal[256][3];
  int pal_ready;
  lp_blob_t blobs[LP_MAX_BLOBS];
  unsigned nblobs;
  lp_frame_t frames[LP_MAX_FRAMES];
  unsigned next_frame;
  const ps2_graphic_t *building_graphic_keys[256];
  const ps2_graphic_t *building_graphic_values[256];
  unsigned building_graphic_count;
  lp_draw_item_t *draw_items;
  size_t draw_items_capacity;
} lp_cache_t;

struct lp_draw_item {
  const ps2_object_t *obj;
  int sx, sy;
  unsigned opaque;
  uint8_t vis;
  float depth;
};

typedef struct {
  int cur_x, cur_y;
  int cur_kind;
  dc_live_menu_t menu;
  int cmd_cursor;
  int16_t build_master_id;
  int warn_frames;
  int drag_active;
  int drag_x0, drag_y0, drag_x1, drag_y1;
  uint64_t click_ms;
  int click_x, click_y;
  int32_t idle_ids[2];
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
  for (i = 0; i < LP_IMG_COUNT; ++i)
    free(c->img[i].px);
  for (i = 0; i < LP_ICON_COUNT; ++i)
    free(c->icon[i].px);
  for (i = 0; i < LP_UNIT_ICON_COUNT; ++i)
    free(c->uicon[i].px);
  for (i = 0; i < LP_XIMG_COUNT; ++i)
    free(c->ximg[i].px);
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

static const lp_blob_t *lp_get_blob(lp_cache_t *c, int32_t slp) {
  unsigned i;
  uint32_t off = 0, sz = 0;
  lp_blob_t *b;
  if (!c->ar_ready || !c->pal_ready || slp < 0)
    return NULL;
  for (i = 0; i < c->nblobs; ++i) {
    if (c->blobs[i].slp == slp)
      return c->blobs[i].missed ? NULL : &c->blobs[i];
  }
  b = &c->blobs[c->nblobs < LP_MAX_BLOBS ? c->nblobs++
                                         : (slp & 0x3FFFFFFFu) % LP_MAX_BLOBS];
  if (b->blob != NULL) {
    free(b->blob);
    b->blob = NULL;
  }
  memset(b, 0, sizeof *b);
  b->slp = slp;
  if (drs_find(&c->ar0, "slp", slp, &off, &sz) != 0 || sz > 192u * 1024u ||
      drs_read_blob(c->fa, off, sz, &b->blob) != 0) {
    b->missed = 1;
    return NULL;
  }
  b->size = sz;
  b->frames = drs_frame_count(b->blob, sz);
  if (b->frames == 0u) {
    free(b->blob);
    b->blob = NULL;
    b->missed = 1;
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
  if (w < 8u || h < 8u || w > 64u || h > 64u || x0 + w > LP_ICON_ATLAS_W ||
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

static void lp_draw_text_centered(uint16_t *fb, int stride, int fb_w, int fb_h,
                                  int font, int cx, int y, const char *text,
                                  int focused) {
  ps2_surface_t surf = {fb, stride, fb_w, fb_h};
  ps2_ui_draw_text(&surf, font, cx - ps2_ui_text_width(font, text) / 2, y, text,
                   focused ? rgb_to_565(255, 255, 0) : rgb_to_565(255, 255, 255),
                   rgb_to_565(0, 0, 0));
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

typedef struct lp_selection_box {
  float cam_x, cam_y;
  int left, top, right, bottom;
} lp_selection_box_t;

static int lp_inside_selection(const ps2_object_t *o, const void *context) {
  const lp_selection_box_t *box = context;
  int x, y;
  world_to_screen(o->x, o->y, o->z, box->cam_x, box->cam_y, DC_LIVE_SCREEN_W,
                  DC_LIVE_SCREEN_H, &x, &y);
  return x >= box->left && x <= box->right &&
         y >= box->top && y <= box->bottom;
}

int dc_live_play_select_drag(ps2_live_world_t *w, float cam_x, float cam_y,
                             int x0, int y0, int x1, int y1) {
  if (y0 < LP_CLIP_TOP || y0 >= LP_CLIP_BOTTOM ||
      (abs(x1 - x0) <= 10 && abs(y1 - y0) <= 10))
    return 0;
  if (y1 < LP_CLIP_TOP)
    y1 = LP_CLIP_TOP;
  if (y1 >= LP_CLIP_BOTTOM)
    y1 = LP_CLIP_BOTTOM - 1;
  const lp_selection_box_t box = {
      cam_x, cam_y, x0 < x1 ? x0 : x1, y0 < y1 ? y0 : y1,
      x0 > x1 ? x0 : x1, y0 > y1 ? y0 : y1};
  (void)ps2_live_world_select_units(w, lp_inside_selection, &box);
  return 1;
}

typedef struct lp_view_filter {
  const ps2_live_world_t *w;
  float cam_x, cam_y;
} lp_view_filter_t;

/* 324910 asks whether the object is in the view's drawn list; mirror the
 * render_objects_layer visibility rules on the anchor within the playfield. */
static int lp_on_screen(const ps2_object_t *o, const void *context) {
  const lp_view_filter_t *view = context;
  int x, y, vis =
      ps2_func_197F40(o, &view->w->players[view->w->active_player]);
  if (vis <= 0 || (vis == 0x80 && o->master->type < GENIE_UNIT_BUILDING &&
                   o->master->type != GENIE_UNIT_EYECANDY))
    return 0;
  world_to_screen(o->x, o->y, o->z, view->cam_x, view->cam_y,
                  DC_LIVE_SCREEN_W, DC_LIVE_SCREEN_H, &x, &y);
  return x >= 0 && x < DC_LIVE_SCREEN_W && y >= LP_CLIP_TOP &&
         y < LP_CLIP_BOTTOM;
}

int dc_live_play_select_same_type(ps2_live_world_t *w, float cam_x,
                                  float cam_y, ps2_object_t *clicked,
                                  int append) {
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

static unsigned draw_graphic_frame(lp_cache_t *cache, const ps2_graphic_t *g,
                                   unsigned heading, unsigned frame,
                                   uint8_t team, uint16_t *fb, int stride,
                                   int fb_w, int sx, int sy, uint8_t vis,
                                   int paint) {
  const lp_blob_t *b;
  const lp_frame_t *f;
  unsigned angles, frames, idx;
  ps2_graphic_frame_t mapped;
  int flip = 0;

  if (g == NULL || g->slp_id < 0 ||
      (b = lp_get_blob(cache, g->slp_id)) == NULL)
    return 0;
  angles = g->angles ? g->angles : 1u;
  frames = g->frames ? g->frames : 1u;
  if (ps2_func_2621E0(g, (int32_t)(heading % angles),
                      (int32_t)(frame % frames), &mapped) < 0)
    return 0;
  if (mapped.index < 0 || (uint32_t)mapped.index >= b->frames) {
    fprintf(stderr, "live play: graphic %ld frame %ld outside SLP (%u frames)\n",
            (long)g->slp_id, (long)mapped.index, (unsigned)b->frames);
    return 0;
  }
  idx = (unsigned)mapped.index;
  flip = mapped.mirror != 0;
  f = lp_get_frame(cache, b, idx, team);
  if (f == NULL)
    return 0;
  if (paint)
    blit_lp_bitmap(fb, stride, fb_w, sx, sy, &f->bm, f->is1555, vis == 0x80,
                   flip);
  return f->opaque;
}

static unsigned draw_graphic_group(lp_cache_t *cache, const ps2_graphic_t *g,
                                   unsigned heading, unsigned frame,
                                   uint8_t team, uint16_t *fb, int stride,
                                   int fb_w, int sx, int sy, uint8_t vis,
                                   int paint, unsigned min_layer,
                                   unsigned max_layer) {
  unsigned i, j, count, opaque = 0;
  if (g->delta_count == 0 || g->deltas == NULL) {
    if (g->layer < min_layer || g->layer > max_layer)
      return 0;
    return draw_graphic_frame(cache, g, heading, frame, team, fb, stride,
                              fb_w, sx, sy, vis, paint);
  }

  count = g->delta_count;
  if (count > g->delta_capacity)
    count = (unsigned)g->delta_capacity;
  {
    unsigned order[UINT8_MAX];
    int root_drawn = 0;
    for (i = 0; i < count; ++i) {
      order[i] = i;
      for (j = i; j > 0; --j) {
        const ps2_graphic_t *prev = g->deltas[order[j - 1]];
        const ps2_graphic_t *current = g->deltas[order[j]];
        unsigned prev_layer = prev != NULL ? prev->layer : UINT8_MAX;
        unsigned current_layer =
            current != NULL ? current->layer : UINT8_MAX;
        unsigned swap;
        if (prev_layer <= current_layer)
          break;
        swap = order[j - 1];
        order[j - 1] = order[j];
        order[j] = swap;
      }
    }
    for (i = 0; i < count; ++i) {
      unsigned index = order[i];
      const ps2_graphic_t *delta = g->deltas[index];
      int dx = 0, dy = 0;
      if (delta == NULL)
        continue;
      if (delta == g)
        root_drawn = 1;
      if (delta->layer < min_layer || delta->layer > max_layer)
        continue;
      if (g->delta_offsets != NULL) {
        dx = g->delta_offsets[index].x;
        dy = g->delta_offsets[index].y;
      }
      opaque += draw_graphic_frame(cache, delta, heading, frame, team, fb,
                                   stride, fb_w, sx + dx, sy + dy, vis, paint);
    }
    if (!root_drawn && g->layer >= min_layer && g->layer <= max_layer)
      opaque += draw_graphic_frame(cache, g, heading, frame, team, fb, stride,
                                   fb_w, sx, sy, vis, paint);
  }
  return opaque;
}

static int compare_draw_items(const void *a, const void *b) {
  const lp_draw_item_t *da = (const lp_draw_item_t *)a;
  const lp_draw_item_t *db = (const lp_draw_item_t *)b;
  if (da->depth < db->depth)
    return -1;
  if (da->depth > db->depth)
    return 1;
  return 0;
}

/* Some building standing graphics are only a small overlay stage; the full
 * building is a headerless composite (slp -1) listing that stage as a delta.
 * The original selection rule is not ported, so this is a data heuristic. */
static const ps2_graphic_t *lp_building_composite(lp_cache_t *cache,
                                                  const ps2_graphic_table_t *t,
                                                  const ps2_graphic_t *g) {
  const ps2_graphic_t *const *bank;
  const ps2_graphic_t *res;
  int i;
  if (g->slp_id < 0)
    return g;
  for (i = 0; i < (int)cache->building_graphic_count; i++)
    if (cache->building_graphic_keys[i] == g)
      return cache->building_graphic_values[i];
  bank = ps2_graphic_table_references(t);
  if (bank == NULL)
    return g;
  res = g;
  for (i = 0; i < (int)GENIE_MAX_GRAPHICS && res == g; i++) {
    const ps2_graphic_t *c = bank[i];
    unsigned d;
    if (c == NULL || c->slp_id >= 0 || c->delta_count < 3 || c->deltas == NULL)
      continue;
    for (d = 0; d < c->delta_count; d++)
      if (c->deltas[d] == g) {
        res = c;
        break;
      }
  }
  if (cache->building_graphic_count <
      sizeof(cache->building_graphic_keys) /
          sizeof(cache->building_graphic_keys[0])) {
    unsigned slot = cache->building_graphic_count++;
    cache->building_graphic_keys[slot] = g;
    cache->building_graphic_values[slot] = res;
  }
  return res;
}

static int draw_object_sprite(const ps2_live_world_t *w, const ps2_object_t *o,
                              lp_cache_t *cache, uint16_t *fb, int stride,
                              int fb_w, int sx, int sy, uint8_t vis,
                              int paint, unsigned min_layer,
                              unsigned max_layer) {
  const ps2_graphic_t *g = NULL;
  unsigned frames, fr = 0;
  uint8_t team;

  if (cache == NULL || !cache->ar_ready || !cache->pal_ready ||
      o->master == NULL)
    return 0;
  if (o->master->type == GENIE_UNIT_BUILDING && o->state == 0)
    g = o->graphic;
  else if (o->f68 != 0 && o->master->walking_graphic != NULL)
    g = o->master->walking_graphic;
  else if (o->graphic != NULL)
    g = o->graphic;
  else if (o->master->standing_graphic != NULL)
    g = o->master->standing_graphic;
  else if (w->session != NULL && w->session->graphics != NULL &&
           o->master->standing_graphic_id >= 0)
    g = ps2_graphic_table_find(w->session->graphics,
                               o->master->standing_graphic_id);
  if (g != NULL && w->session != NULL && w->session->graphics != NULL &&
      o->master->type == GENIE_UNIT_BUILDING && o->state != 0)
    g = lp_building_composite(cache, w->session->graphics, g);
  if (g == NULL)
    return 0;

  frames = g->frames ? g->frames : 1u;
  if (o->sprites != NULL && o->sprites->head != NULL &&
      o->sprites->head->sprite != NULL)
    fr = (unsigned)o->sprites->head->sprite->frame % frames;
  team = team_base_for_player(o->owner != NULL ? o->owner->number : 0);
  return (int)draw_graphic_group(cache, g, o->heading, fr, team, fb, stride,
                                 fb_w, sx, sy, vis, paint, min_layer, max_layer);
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
  if (flags == 0 || o->sprites == NULL || !cache->pal_ready ||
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

static int render_objects_layer(const ps2_live_world_t *w, lp_cache_t *cache,
                                float cam_x, float cam_y, uint16_t *fb,
                                int stride, int fb_w, int fb_h) {
  lp_draw_item_t *items;
  int count = 0;
  int32_t i;
  const ps2_object_player_t *active = &w->players[w->active_player];

  if (w->registry.count < 0 || w->registry.capacity < w->registry.count) {
    fprintf(stderr, "live play: invalid object registry bounds\n");
    return -1;
  }
  if ((size_t)w->registry.count > cache->draw_items_capacity) {
    lp_draw_item_t *new_items =
        realloc(cache->draw_items,
                (size_t)w->registry.count * sizeof(*new_items));
    if (new_items == NULL) {
      fprintf(stderr, "live play: unable to allocate object draw list\n");
      return -1;
    }
    cache->draw_items = new_items;
    cache->draw_items_capacity = (size_t)w->registry.count;
  }
  items = cache->draw_items;

  for (i = 0; i < w->registry.capacity; ++i) {
    const ps2_object_t *o = w->registry.objects[i];
    int sx, sy, vis;
    if (o == NULL || o->master == NULL || o->state > 2)
      continue;
    if (fabsf(o->x - cam_x) > 18.0f || fabsf(o->y - cam_y) > 18.0f)
      continue;
    vis = ps2_func_197F40(o, active);
    if (vis <= 0)
      continue;
    if (vis == 0x80 && o->master->type < GENIE_UNIT_BUILDING &&
        o->master->type != GENIE_UNIT_EYECANDY)
      continue;
    world_to_screen(o->x, o->y, o->z, cam_x, cam_y, fb_w, fb_h, &sx, &sy);
    if (sx < -48 || sx >= fb_w + 48 || sy < LP_CLIP_TOP - 48 ||
        sy >= LP_CLIP_BOTTOM + 48)
      continue;
    items[count].obj = o;
    items[count].sx = sx;
    items[count].sy = sy;
    items[count].vis = (uint8_t)vis;
    items[count].depth = o->y - o->x;
    ++count;
  }

  if (count > 1)
    qsort(items, (size_t)count, sizeof(items[0]), compare_draw_items);

  for (i = 0; i < count; ++i) {
    const ps2_object_t *o = items[i].obj;
    items[i].opaque = (unsigned)draw_object_sprite(
        w, o, cache, fb, stride, fb_w, items[i].sx, items[i].sy, items[i].vis,
        0, 0, UINT8_MAX);
  }

  /* 326F60 submits selection at layer11 and health at30; 31EEC0 consumes
   * layers in order, interleaved with sprite/delta layers, not on top of all. */
  for (unsigned pass = 0; pass < 3; ++pass) {
    static const unsigned first_layer[3] = {0, 11, 30};
    static const unsigned last_layer[3] = {10, 29, UINT8_MAX};
    if (pass != 0)
      for (i = 0; i < count; ++i)
        if (draw_selection_geometry(w, &items[i], cache, pass == 2, fb,
                                     stride, fb_w, fb_h) < 0)
          return -1;
    for (i = 0; i < count; ++i) {
      const ps2_object_t *o = items[i].obj;
      int sx = items[i].sx, sy = items[i].sy;
      if (items[i].opaque > 0u) {
        (void)draw_object_sprite(w, o, cache, fb, stride, fb_w, sx, sy,
                                 items[i].vis, 1, first_layer[pass],
                                 last_layer[pass]);
      }
    }
  }

  return 0;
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

/* Isometric minimap inside the diamond of the original panel (frame 1 of the
 * HUD bottom SLP), oriented like func_1D0350: tile (tx, ty) maps to
 * (cx + ((tx + ty) / N - 1) * hw, cy + (ty - tx) / N * hh). */
static void lp_map_to_minimap(const ps2_scn_map_t *map, float tx, float ty,
                              int *px, int *py) {
  *px = LP_MM_CX + (int)((tx / (float)map->width + ty / (float)map->height -
                          1.0f) *
                         (float)LP_MM_HW);
  *py = LP_MM_CY + (int)((ty / (float)map->height - tx / (float)map->width) *
                         (float)LP_MM_HH);
}

static void render_minimap(const ps2_live_world_t *w, float cam_x, float cam_y,
                           uint16_t *fb, int stride, int fb_w, int fb_h) {
  const ps2_scn_map_t *map = &w->map_copy;
  const ps2_visibility_t *vis = w->visibility[w->active_player];
  const ps2_object_player_t *active = &w->players[w->active_player];
  int mx, my, mw = map->width, mh = map->height;
  int32_t i;
  float cx[4], cy[4];
  static const int corner_x[4] = {0, DC_LIVE_SCREEN_W, DC_LIVE_SCREEN_W, 0};
  static const int corner_y[4] = {LP_CLIP_TOP, LP_CLIP_TOP, LP_CLIP_BOTTOM,
                                  LP_CLIP_BOTTOM};

  if (mw <= 0 || mh <= 0)
    return;
  for (my = -LP_MM_HH; my <= LP_MM_HH; ++my) {
    int half = LP_MM_HW * (LP_MM_HH - abs(my)) / LP_MM_HH;
    uint16_t *row = fb + (size_t)(LP_MM_CY + my) * (size_t)stride;
    for (mx = -half; mx <= half; ++mx) {
      float s = (float)mx / (float)LP_MM_HW + 1.0f;
      float d = (float)my / (float)LP_MM_HH;
      int tx = (int)((float)mw * (s - d) * 0.5f);
      int ty = (int)((float)mh * (s + d) * 0.5f);
      int32_t v;
      if (tx < 0 || ty < 0 || tx >= mw || ty >= mh)
        continue;
      v = vis != NULL ? ps2_func_1378C0(vis, tx, ty) : 0x0F;
      if (v > 0) {
        const ps2_scn_tile_t *t = &map->tiles[ty * mw + tx];
        row[LP_MM_CX + mx] =
            terrain_color_565(t->terrain, t->elevation, (uint8_t)v, 0);
      } else {
        row[LP_MM_CX + mx] = 0;
      }
    }
  }

  for (i = 0; i < w->registry.count; ++i) {
    const ps2_object_t *o = w->registry.objects[i];
    int px, py, p, sz;
    if (o == NULL || o->master == NULL || o->state > 2 ||
        o->master->type < GENIE_UNIT_BIRD)
      continue;
    if (ps2_func_197F40(o, active) <= 0)
      continue;
    lp_map_to_minimap(map, o->x, o->y, &px, &py);
    sz = o->master->type == GENIE_UNIT_BUILDING ? 3 : 2;
    if (px < LP_MM_CX - LP_MM_HW || px >= LP_MM_CX + LP_MM_HW ||
        py < LP_MM_CY - LP_MM_HH || py >= LP_MM_CY + LP_MM_HH)
      continue;
    p = o->owner != NULL ? o->owner->number : 0;
    fill_rect_565(fb, stride, fb_w, fb_h, px - sz / 2, py - sz / 2, sz, sz,
                  player_color_565(p));
  }

  for (i = 0; i < 4; ++i)
    screen_to_world(corner_x[i], corner_y[i], cam_x, cam_y, DC_LIVE_SCREEN_W,
                    DC_LIVE_SCREEN_H, &cx[i], &cy[i]);
  for (i = 0; i < 4; ++i) {
    int x0, y0, x1, y1;
    lp_map_to_minimap(map, cx[i], cy[i], &x0, &y0);
    lp_map_to_minimap(map, cx[(i + 1) % 4], cy[(i + 1) % 4], &x1, &y1);
    /* Clipped to the minimap window 0x1064 (0x19B, 0x13E, 0xC5 x 99). */
    lp_draw_line_565(fb + 0x13E * stride + 0x19B, stride, 0xC5, 99,
                     x0 - 0x19B, y0 - 0x13E, x1 - 0x19B, y1 - 0x13E, 0xFFFFu);
  }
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
  default:
    return 1;
  }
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
  else if (dialog == DC_LIVE_DIALOG_TIME || dialog == DC_LIVE_DIALOG_MEMORY)
    slot = LP_IMG_DLG_TIME, slp = LP_SLP_DLG_TIME;
  else if (dialog == DC_LIVE_DIALOG_MESSAGES || dialog == DC_LIVE_DIALOG_OPTIONS ||
           dialog == DC_LIVE_DIALOG_DIPLOMACY)
    slot = LP_IMG_DLG_CHAT, slp = LP_SLP_DLG_CHAT;
  else
    slot = LP_IMG_DLG_MENU, slp = LP_SLP_DLG_MENU;
  lp_keep_dialog_background(cache, slot);
  if (lp_img_get(cache, slot, slp, 0) == NULL ||
      lp_img_get(cache, LP_IMG_BUTTON, LP_SLP_BUTTON, 0) == NULL)
    goto missing;
  if (dialog == DC_LIVE_DIALOG_MENU)
    for (i = LP_XIMG_MENU; i <= LP_XIMG_MENU_HELP; ++i)
      if (lp_ximg_get(cache, i) == NULL)
        goto missing;
  if (dialog == DC_LIVE_DIALOG_DIPLOMACY)
    for (i = LP_XIMG_DIPLOMACY; i < LP_XIMG_CONFIG; ++i)
      if (lp_ximg_get(cache, i) == NULL)
        goto missing;
  if (dialog == DC_LIVE_DIALOG_OPTIONS) {
    for (i = LP_XIMG_CONFIG; i < LP_XIMG_COUNT; ++i)
      if (lp_ximg_get(cache, i) == NULL)
        goto missing;
    if (lp_ximg_get(cache, LP_XIMG_MENU_HELP) == NULL)
      goto missing;
  }
  return 0;
missing:
  fprintf(stderr, "live play: original artwork unavailable for dialog %d\n",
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
    const ps2_scn_player_t *p = &world->session->world->player[player];
    const ps2_object_civ_t *civ = world->session->player_civ[player];
    const ps2_scenario_t *scenario = &world->session->world->scenario;
    const int32_t name_id = scenario->player_name_id[player - 1];
    const char *name = name_id >= 0 ? ps2_ui_string((unsigned)name_id) : "";
    char default_name[32];
    int direction;
    if (name[0] == '\0')
      name = scenario->player_name[player - 1];
    if (name[0] == '\0')
      name = p->name;
    if (name == NULL || name[0] == '\0') {
      snprintf(default_name, sizeof default_name, ps2_ui_string(9652), player);
      name = default_name;
    }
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

static void render_cursor(const lp_cache_t *cache, const lp_ui_state_t *ui,
                          uint16_t *fb, int stride, int fb_w, int fb_h) {
  const lp_cursor_t *cur;
  int kind, x0, y0, x, y;

  if (ui == NULL || ui->cur_x < 0 || ui->cur_y < 0)
    return;
  kind = ui->cur_kind;
  if (kind < 0 || (unsigned)kind >= cache->ncursors)
    kind = LP_CUR_ARROW;
  if ((unsigned)kind < cache->ncursors && cache->cursors[kind].px != NULL) {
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

static const genie_unit_t *lp_command_def(const ps2_live_world_t *w,
                                          const ps2_live_cmd_t *c) {
  const ps2_object_master_t *m = NULL;
  if (c->master_id >= 0 && c->master_id < PS2_OBJECT_MASTER_LIMIT)
    m = w->players[w->active_player].master[c->master_id];
  return m != NULL ? m->genie_def : NULL;
}

/* Icon frame of a command, or -1 when it has none. */
static int lp_command_icon(const ps2_live_world_t *w, const ps2_live_cmd_t *c) {
  const genie_unit_t *d = lp_command_def(w, c);
  if (d == NULL || d->icon < 0)
    return -1;
  if (c->kind == PS2_LIVE_CMD_BUILD && d->icon < LP_ICON_COUNT)
    return d->icon;
  if (c->kind == PS2_LIVE_CMD_TRAIN && d->icon < LP_UNIT_ICON_COUNT)
    return LP_ICON_TRAIN + d->icon;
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
    *w = *h = LP_ICON_CELL - 2;
  } else {
    *x = LP_CMD_X;
    *y = LP_CMD_Y + i * LP_CMD_STEP;
    *w = LP_CMD_W;
    *h = LP_CMD_H;
  }
}

static const char *lp_command_name(const ps2_live_world_t *w,
                                   const ps2_live_cmd_t *c) {
  const ps2_object_master_t *m = NULL;
  if (c->master_id >= 0 && c->master_id < PS2_OBJECT_MASTER_LIMIT)
    m = w->players[w->active_player].master[c->master_id];
  return m != NULL && m->genie_def != NULL ? lp_unit_name(m->genie_def)
                                           : c->label;
}

/* Index (1..13) of the active player's civilization; selects the per-civ HUD
 * art (SLP 56200+civ and 56213+civ). */
static int lp_player_civ(const ps2_live_world_t *w) {
  int c;
  if (w->session != NULL && w->active_player >= 0 &&
      w->active_player < PS2_SCN_MAX_PLAYERS &&
      w->session->player_civ[w->active_player] != NULL) {
    for (c = 1; c < (int)GENIE_CIV_COUNT; ++c) {
      if (w->session->civilizations[c] ==
          w->session->player_civ[w->active_player])
        return c;
    }
  }
  return 1;
}

static void render_hud_layer(const ps2_live_world_t *w, lp_cache_t *cache,
                             float cam_x, float cam_y, uint16_t *fb,
                             int stride, int fb_w, int fb_h,
                             const lp_ui_state_t *ui) {
  ps2_surface_t surf = {fb, stride, fb_w, fb_h};
  const ps2_object_player_t *pl = &w->players[w->active_player];
  ps2_live_cmd_t cmds[LP_MAX_CMDS];
  const ps2_object_t *selected = NULL;
  const lp_img_t *top, *bottom, *panel;
  int ncmds = ps2_live_world_list_commands(w, cmds, LP_MAX_CMDS);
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
  if (bottom != NULL)
    lp_blit_img(cache, bottom, fb, stride, fb_w, fb_h, 0, 0, LP_MM_PANEL_X,
                bottom->h, 0, LP_CLIP_BOTTOM);
  if (panel != NULL)
    lp_blit_img(cache, panel, fb, stride, fb_w, fb_h, 0, 0, panel->w, panel->h,
                LP_MM_PANEL_X, LP_CLIP_BOTTOM);
  render_minimap(w, cam_x, cam_y, fb, stride, fb_w, fb_h);
  for (i = 0; i < LP_HUD_BTN_COUNT; ++i) {
    const lp_img_t *b = lp_ximg_get(cache, LP_XIMG_HUD + i);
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
    int active = ui != NULL && ui->cmd_cursor >= 0 ? ui->cmd_cursor % ncmds : 0;
    uint16_t col = i == active ? focus : fg;
    char name[48];
    lp_command_rect(i, icons, &x, &y, &cw, &ch);
    if (icons) {
      const lp_img_t *ic =
          lp_icon_get(cache, lp_command_icon(w, c),
                      team_base_for_player(w->active_player));
      if (ic != NULL) {
        int iw = ic->w < cw ? ic->w : cw;
        int ih = ic->h < ch ? ic->h : ch;
        lp_blit_img(cache, ic, fb, stride, fb_w, fb_h, 0, 0, iw, ih, x + 1,
                    y + 1);
      }
      if (i == active)
        draw_rect_outline(fb, stride, fb_w, fb_h, x, y, cw, ch, focus);
      continue;
    }
    if (i == active)
      draw_rect_outline(fb, stride, fb_w, fb_h, x, y, cw, ch, focus);
    snprintf(name, sizeof name, "%s", lp_command_name(w, c));
    while (name[0] != '\0' && ps2_ui_text_width(1, name) > LP_CMD_W - 10)
      name[strlen(name) - 1] = '\0';
    ps2_ui_draw_text(&surf, 1, x + 5, y + (ch - fh) / 2, name, col, shade);
  }

  if (ui != NULL && ui->warn_frames > 0) {
    ps2_ui_draw_text_box(&surf, 1, LP_INFO_X, LP_INFO_Y, LP_INFO_W, LP_INFO_H,
                         ps2_ui_string(3094), PS2_ALIGN_LEFT, 0, 1, fg, shade);
  } else if (selected != NULL && selected->master != NULL &&
             selected->master->genie_def != NULL) {
    int16_t queued_id = -1;
    int queued_pct = 0, queued_count = 0, y = LP_INFO_Y;
    ps2_ui_draw_text(&surf, 2, LP_INFO_X, y,
                     lp_unit_name(selected->master->genie_def), fg, shade);
    y += ps2_ui_font_height(2) + 6;
    snprintf(text, sizeof text, "%d/%d", (int)selected->hitpoints,
             (int)selected->master->hitpoints);
    ps2_ui_draw_text(&surf, 1, LP_INFO_X, y, text, fg, shade);
    y += fh + 6;
    if (ps2_live_world_building_progress(selected, &queued_id, &queued_pct,
                                         &queued_count) > 0) {
      const ps2_object_master_t *qm =
          queued_id >= 0 && queued_id < PS2_OBJECT_MASTER_LIMIT
              ? pl->master[queued_id]
              : NULL;
      snprintf(text, sizeof text, "%s %d%%  x%d",
               qm != NULL && qm->genie_def != NULL
                   ? lp_unit_name(qm->genie_def)
                   : "",
               queued_pct, queued_count);
      ps2_ui_draw_text(&surf, 1, LP_INFO_X, y, text, fg, shade);
    }
    if (ncmds > 0) {
      const ps2_live_cmd_t *fc =
          &cmds[ui != NULL && ui->cmd_cursor >= 0 ? ui->cmd_cursor % ncmds : 0];
      size_t n = 0;
      text[0] = '\0';
      if (fc->food > 0)
        n += (size_t)snprintf(text + n, sizeof text - n, "%d %s  ", fc->food,
                              ps2_ui_string(4301));
      if (fc->wood > 0 && n < sizeof text)
        n += (size_t)snprintf(text + n, sizeof text - n, "%d %s  ", fc->wood,
                              ps2_ui_string(4302));
      if (fc->stone > 0 && n < sizeof text)
        n += (size_t)snprintf(text + n, sizeof text - n, "%d %s  ", fc->stone,
                              ps2_ui_string(4303));
      if (fc->gold > 0 && n < sizeof text)
        (void)snprintf(text + n, sizeof text - n, "%d %s", fc->gold,
                       ps2_ui_string(4304));
      if (icons)
        ps2_ui_draw_text(&surf, 1, LP_INFO_X,
                         LP_INFO_Y + LP_INFO_H - 3 * fh - 10,
                         lp_command_name(w, fc), focus, shade);
      ps2_ui_draw_text_box(&surf, 1, LP_INFO_X, LP_INFO_Y + LP_INFO_H - 2 * fh - 8,
                           LP_INFO_W, 2 * fh + 8, text, PS2_ALIGN_LEFT, 0, 1,
                           focus, shade);
    }
  } else if (w->instruction_text[0] != '\0') {
    ps2_ui_draw_text_box(&surf, 1, LP_INFO_X, LP_INFO_Y, LP_INFO_W, LP_INFO_H,
                         w->instruction_text, PS2_ALIGN_LEFT, 0, 1, fg, shade);
  }

  if (ui != NULL && ui->drag_active) {
    int x0 = ui->drag_x0 < ui->drag_x1 ? ui->drag_x0 : ui->drag_x1;
    int y0 = ui->drag_y0 < ui->drag_y1 ? ui->drag_y0 : ui->drag_y1;
    int rw = abs(ui->drag_x1 - ui->drag_x0);
    int rh = abs(ui->drag_y1 - ui->drag_y0);
    if (rw > 10 || rh > 10)
      draw_rect_outline(fb, stride, fb_w, fb_h, x0, y0, rw + 1, rh + 1, 0xFFFFu);
  }

  if (w->outcome != 0) {
    render_popup(cache, fb, stride, fb_w, fb_h, DC_LIVE_DIALOG_NONE, 0,
                 ps2_ui_string(w->outcome > 0 ? 1150 : 1151),
                 w->outcome > 0 ? NULL : ps2_ui_string(9005));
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
  } else if (ui != NULL && ui->menu.dialog == DC_LIVE_DIALOG_OBJECTIVES) {
    render_objectives(cache, w, fb, stride, fb_w, fb_h);
  }
}

static int compose_frame(const ps2_live_world_t *w, lp_cache_t *cache,
                         float cam_x, float cam_y, uint16_t *fb, int stride,
                         int fb_w, int fb_h, const lp_ui_state_t *ui) {
  if (w->outcome != 0 || (ui != NULL && ui->menu.dialog != DC_LIVE_DIALOG_NONE)) {
    if (lp_prepare_dialog_art(cache, w->outcome != 0 ? DC_LIVE_DIALOG_NONE
                                                     : (int)ui->menu.dialog) < 0)
      return -1;
  } else
    lp_keep_dialog_background(cache, -1);
  render_terrain_layer(w, cache, cam_x, cam_y, fb, stride, fb_w, fb_h);
  if (render_objects_layer(w, cache, cam_x, cam_y, fb, stride, fb_w, fb_h) < 0)
    return -1;
  if (ui != NULL && ui->build_master_id >= 0 && w->outcome == 0 &&
      ui->menu.dialog == DC_LIVE_DIALOG_NONE) {
    dc_live_build_preview_t preview;
    int rc = dc_live_play_build_preview(w, ui->build_master_id, cam_x, cam_y,
                                         ui->cur_x, ui->cur_y, &preview);
    if (rc < 0)
      return -1;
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
  render_hud_layer(w, cache, cam_x, cam_y, fb, stride, fb_w, fb_h, ui);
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
                           int cursor_x, int cursor_y) {
  lp_cache_t *cache;
  lp_ui_state_t ui;
  if (w == NULL || fb16 == NULL || fb_w <= 0 || fb_h <= 0 || stride < fb_w)
    return -1;
  cache = calloc(1, sizeof *cache);
  if (cache == NULL)
    return -1;
  memset(&ui, 0, sizeof ui);
  ui.cur_x = cursor_x;
  ui.cur_y = cursor_y;
  ui.build_master_id = master_id;
  if (menu != NULL)
    ui.menu = *menu;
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
                         menu, -1, -1, -1);
}

int dc_live_play_render_build_host(const ps2_live_world_t *w,
                                   const char *data_path, float cam_x,
                                   float cam_y, uint16_t *fb16,
                                   int fb_w, int fb_h, int stride,
                                   int16_t master_id, int cursor_x, int cursor_y) {
  return lp_render_host(w, data_path, cam_x, cam_y, fb16, fb_w, fb_h, stride,
                         NULL, master_id, cursor_x, cursor_y);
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
                            v.x = 0.0f;
                            v.y = (float)DC_LIVE_PRESENT_Y;
                            v.u = 0.0f;
                            v.v = 0.0f;
                            pvr_prim(&v, sizeof v);
                            v.x = (float)DC_LIVE_SCREEN_W;
                            v.y = (float)DC_LIVE_PRESENT_Y;
                            v.u = u1;
                            v.v = 0.0f;
                            pvr_prim(&v, sizeof v);
                            v.x = 0.0f;
                            v.y = (float)(DC_LIVE_PRESENT_Y + DC_LIVE_SCREEN_H);
                            v.u = 0.0f;
                            v.v = v1;
                            pvr_prim(&v, sizeof v);
                            v.flags = PVR_CMD_VERTEX_EOL;
                            v.x = (float)DC_LIVE_SCREEN_W;
                            v.y = (float)(DC_LIVE_PRESENT_Y + DC_LIVE_SCREEN_H);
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

                          static int lp_dialog_hit(int dialog, int x, int y) {
                            int i, n = lp_dlg_item_count(dialog);
                            for (i = 0; i < n; ++i) {
                              int bx, by, bw, bh;
                              lp_dlg_button_rect(dialog, i, &bx, &by, &bw,
                                                 &bh);
                              if (x >= bx && x < bx + bw && y >= by &&
                                  y < by + bh)
                                return i;
                            }
                            return -1;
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

                          /* Inverse of lp_map_to_minimap for a click inside the
                           * minimap diamond. */
                          static int lp_minimap_pick(const ps2_scn_map_t *map,
                                                     int x, int y, float *tx,
                                                     float *ty) {
                            float s =
                                (float)(x - LP_MM_CX) / (float)LP_MM_HW + 1.0f;
                            float d = (float)(y - LP_MM_CY) / (float)LP_MM_HH;
                            float a = (s - d) * 0.5f, b = (s + d) * 0.5f;
                            if (a < 0.0f || a > 1.0f || b < 0.0f || b > 1.0f)
                              return 0;
                            *tx = a * (float)map->width;
                            *ty = b * (float)map->height;
                            return 1;
                          }

                          static int lp_command_hit(int x, int y, int count,
                                                    int icons) {
                            int i;
                            for (i = 0; i < count; ++i) {
                              int rx, ry, rw, rh;
                              lp_command_rect(i, icons, &rx, &ry, &rw, &rh);
                              if (x >= rx && x < rx + rw && y >= ry &&
                                  y < ry + rh)
                                return i;
                            }
                            return -1;
                          }

                          static int exec_cmd_slot(ps2_live_world_t * w,
                                                    const ps2_live_cmd_t *cmd,
                                                    int16_t *build_master_id) {
                            if (cmd->kind == PS2_LIVE_CMD_TRAIN &&
                                w->selected_count > 0) {
                              ps2_object_t *b = ps2_func_332E60(
                                  &w->registry, w->selected_ids[0]);
                              if (b != NULL)
                                return ps2_live_world_train_unit(w, b,
                                                                 cmd->master_id);
                            } else if (cmd->kind == PS2_LIVE_CMD_BUILD) {
                              *build_master_id = cmd->master_id;
                              return 1;
                            }
                            fprintf(stderr, "live play: invalid production command/selection\n");
                            return -1;
                          }
#endif

#ifdef _arch_dreamcast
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
  uint32_t prev_buttons = 0, prev_mouse_buttons = 0;
  int prev_ltrigger = 0, prev_rtrigger = 0;
  int prev_cur_x = -1, prev_cur_y = -1;
  float joy_accum_x = 0.0f, joy_accum_y = 0.0f;
  int unit_cursor = 0;
  int pvr_ready = 0;
  int audio_open = 0;
  int music_started = 0;
  lp_music_clock_t music_clock = {.lock = MUTEX_INITIALIZER};
  int rc = -1;
  const char *error = NULL;
  uint64_t last_ms;
#ifdef AOE2DC_LIVE_AUTOTEST
  unsigned autotest_frames = 0;
  uint64_t autotest_start;
#endif

  if (session == NULL || session->world == NULL || data_path == NULL ||
      elf_path == NULL)
    return -1;
  memset(&ui, 0, sizeof ui);
  ui.cur_x = DC_LIVE_SCREEN_W / 2;
  ui.cur_y = DC_LIVE_SCREEN_H / 2;
  ui.build_master_id = -1;
  ui.idle_ids[0] = ui.idle_ids[1] = -1;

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
    maple_device_t *controller = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
    maple_device_t *mouse = maple_enum_type(0, MAPLE_FUNC_MOUSE);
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
          joy_accum_x += (float)state->joyx * 3.3f * dt;
          ui.cur_x += (int)joy_accum_x;
          joy_accum_x -= (float)(int)joy_accum_x;
        }
        if (abs(state->joyy) > 16) {
          joy_accum_y += (float)state->joyy * 3.3f * dt;
          ui.cur_y += (int)joy_accum_y;
          joy_accum_y -= (float)(int)joy_accum_y;
        }
        ltrigger = state->ltrig > 64;
        rtrigger = state->rtrig > 64;
      }
    }
    if (mouse != NULL) {
      mouse_state_t *state = (mouse_state_t *)maple_dev_status(mouse);
      if (state != NULL) {
        ui.cur_x += state->dx;
        ui.cur_y += state->dy;
        mouse_held = state->buttons;
        mouse_pressed = mouse_held & ~prev_mouse_buttons;
        mouse_released = prev_mouse_buttons & ~mouse_held;
        prev_mouse_buttons = mouse_held;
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

    if (world->outcome != 0) {
      if ((pressed & (CONT_START | CONT_A)) ||
          (mouse_pressed & MOUSE_LEFTBUTTON))
        break;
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
      int hover = lp_dialog_hit(ui.menu.dialog, ui.cur_x, ui.cur_y);
      int slider_mouse = dc_live_menu_drag_slider(
          &ui.menu, ui.cur_x, ui.cur_y, (mouse_pressed & MOUSE_LEFTBUTTON) != 0,
          (mouse_held & MOUSE_LEFTBUTTON) != 0, (uint32_t)now_ms);
      int activate = 0;
      if (pressed & CONT_DPAD_LEFT)
        dc_live_menu_adjust(&ui.menu, -1);
      if (pressed & CONT_DPAD_RIGHT)
        dc_live_menu_adjust(&ui.menu, 1);
      if (ui.menu.dialog == DC_LIVE_DIALOG_MESSAGES) {
        int max_scroll = world->message_count > 0
                             ? (int)world->message_count - 1 : 0;
        if ((pressed & CONT_DPAD_UP) && ui.menu.message_scroll < max_scroll)
          ++ui.menu.message_scroll;
        if ((pressed & CONT_DPAD_DOWN) && ui.menu.message_scroll > 0)
          --ui.menu.message_scroll;
      }
      if ((pressed & CONT_DPAD_UP) && count > 1)
        ui.menu.selected = (ui.menu.selected + count - 1) % count;
      if ((pressed & CONT_DPAD_DOWN) && count > 1)
        ui.menu.selected = (ui.menu.selected + 1) % count;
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
        if (request == DC_LIVE_MENU_EXIT)
          break;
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
    command_count = ps2_live_world_list_commands(world, commands, LP_MAX_CMDS);
    if (command_count > 0 && ui.cmd_cursor >= command_count)
      ui.cmd_cursor = 0;
    if ((pressed & CONT_Y) && command_count > 0)
      ui.cmd_cursor = (ui.cmd_cursor + 1) % command_count;
    if ((pressed & CONT_X) && command_count > 0 &&
        exec_cmd_slot(world, &commands[ui.cmd_cursor], &ui.build_master_id) < 0) {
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
      } else if (hud_btn >= 0) {
        /* Panel switch, last event, shortcut and grouping menus are not
         * ported. */
      } else if (lp_minimap_pick(&world->map_copy, ui.cur_x, ui.cur_y, &cam_x,
                                 &cam_y)) {
        /* Click inside the minimap diamond recentres the camera. */
      } else if (lp_command_hit(ui.cur_x, ui.cur_y, command_count,
                                lp_commands_use_icons(world, commands,
                                                      command_count)) >= 0) {
        int slot = lp_command_hit(ui.cur_x, ui.cur_y, command_count,
                                  lp_commands_use_icons(world, commands,
                                                        command_count));
        ui.cmd_cursor = slot;
        if (exec_cmd_slot(world, &commands[slot], &ui.build_master_id) < 0) {
          error = "production command failed";
          rc = -1;
          goto cleanup;
        }
      } else if (in_view) {
        float wx, wy;
        ps2_object_t *picked;
        if (lp_pick_terrain(&world->map_copy, cam_x, cam_y, ui.cur_x, ui.cur_y,
                            &wx, &wy) < 0) {
          error = "terrain picking failed";
          rc = -1;
          goto cleanup;
        }
        picked = ps2_live_world_pick(world, wx, wy, 1.4f);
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
      } else if (world->selected_count > 0 && in_view) {
        float wx, wy;
        ps2_object_t *target;
        if (lp_pick_terrain(&world->map_copy, cam_x, cam_y, ui.cur_x, ui.cur_y,
                            &wx, &wy) < 0) {
          error = "terrain picking failed";
          rc = -1;
          goto cleanup;
        }
        target = ps2_live_world_pick(world, wx, wy, 1.3f);
        (void)ps2_live_world_order(world, target, wx, wy);
      }
    }

    ui.cur_kind = LP_CUR_ARROW;
    if (ui.build_master_id >= 0) {
      ui.cur_kind = LP_CUR_BUILD;
    } else if (world->selected_count > 0 && in_view) {
      float wx, wy;
      const ps2_object_t *hot;
      if (lp_pick_terrain(&world->map_copy, cam_x, cam_y, ui.cur_x, ui.cur_y,
                          &wx, &wy) < 0) {
        error = "terrain picking failed";
        rc = -1;
        goto cleanup;
      }
      hot = ps2_live_world_pick(world, wx, wy, 1.3f);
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
    if (music_clock.thread != NULL) {
      mutex_lock(&music_clock.lock);
      music_clock.volume = dc_options_get()->music_volume;
      music_clock.paused = ui.menu.dialog != DC_LIVE_DIALOG_NONE && world->outcome == 0;
      mutex_unlock(&music_clock.lock);
    } else if (music_started && ui.menu.dialog == DC_LIVE_DIALOG_NONE) {
      ps2_audio_music_tick(audio_dt_ms, dc_options_get()->music_volume);
    }
    if (compose_frame(world, cache, cam_x, cam_y, fb16, DC_LIVE_TEX_W,
                      DC_LIVE_SCREEN_W, DC_LIVE_SCREEN_H, &ui) < 0) {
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
      printf("LIVE_AUTOTEST: ok=1 spawned=%d skipped=%d triggers=%d elapsed_ms=%llu blobs=%u\n",
             world->spawn_count, world->skipped_eyecandy, world->triggers_fired,
             (unsigned long long)elapsed, cache->nblobs);
      break;
    }
#endif
  }
  rc = world->outcome > 0 ? 1 : 0;

cleanup:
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
  if (cache != NULL) {
    lp_cache_free(cache);
    free(cache);
  }
  free(fb16);
  ps2_live_world_release(world);
  if (audio_open)
    ps2_audio_close();
  if (rc < 0 && error != NULL)
    fprintf(stderr, "live play: %s\n", error);
  return rc;
#endif
}
