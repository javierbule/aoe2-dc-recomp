#include "dc_kcet_hal.h"
#include "decomp_manifest_info.h"
#include "disc_read.h"

#include "../third_party/age-of-empires-2-decomp/include/drs.h"
#include "game_window.h"
#include "hud_command_bar.h"
#include "hud_panel_layout.h"
#include "hud_panel_renderer.h"
#include "hud_resource_bar.h"
#include "matrix_mul_vec3.h"
#include "overlay_loader.h"
#include "ps2_keyboard.h"
#include "ps2_mouse.h"
#include "render_blit_converter.h"
#include "render_clip_math.h"
#include "render_font_context.h"
#include "render_font_lookup.h"
#include "resfile_stream.h"
#include "screen_manager.h"
#include "sight_table.h"
#include "slp.h"
#include "slp_rasterizer.h"
#include "tactical_ai_action_waypoints.h"
#include "trade_action_market_ops.h"
#include "tribe_app.h"
#include "unit_action_build_4c90.h"
#include "unit_action_build_5940.h"
#include "visible_map.h"
#include "zone_calc_tile_slope.h"

#include "drs.h"
#include "dc_live_play.h"
#include "genie_data.h"
#include "menu_layout.h"
#include "ps2_audio.h"
#include "ps2_campaign.h"
#include "ps2_campaign_progress.h"
#include "ps2_random.h"
#include "ps2_rms.h"
#include "ps2_ui.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

extern int dc_verify_abi_bridge(void);
extern int g_mock_mouse_buttons;
extern int D_004E8F20;

#ifdef _arch_dreamcast
#include "aica_fw.h"
#include "player.h"
#include <dc/biosfont.h>
#include <dc/maple.h>
#include <dc/maple/controller.h>
#include <dc/maple/keyboard.h>
#include <dc/maple/mouse.h>
#include <dc/pvr.h>
#include <dc/video.h>
#include <dc/fs_vmu.h>
#include <kos/thread.h>
#include <kos/timer.h>
#include <malloc.h>
#endif

#define ARCHIVE1_BASE 0x1405800u
#define SCREEN_W DC_LIVE_SCREEN_W
#define SCREEN_H DC_LIVE_SCREEN_H
#define TEX_W 1024
#define TEX_H 512
#define WM_TIMER 0x0113u
#define WM_QUIT 0x0012u

/* Globals required by migrated upstream units (render_font_*, sight_table,
 * trade_action_market_ops, visible_map). */
void *D_004E32FC = NULL;
struct FontEntry D_0047BDE0[4];
void *D_0038FA40[21];
void *D_0038FAA0[21];
float D_004E2824 = 1e-5f;
extern int *D_50A5A0[];


static unsigned hal_frames_pumped;
static unsigned hal_max_frames;
static int hal_quit_requested;
static int hal_runtime_error;
static int hal_audio_ready;
#ifdef _arch_dreamcast
static int hal_prog_saved;
static int hal_saved_unlocked[PS2_CAMPAIGN_COUNT];
static int8_t hal_saved_status[PS2_CAMPAIGN_COUNT][PS2_CAMPAIGN_MAX_STATUS];
static char hal_vmu_save_dir[8];
static uint32_t hal_vmu_generation;
static int hal_vmu_active_slot = -1;

static const char *hal_vmu_save_names[] = {"AOE2DCSAVE0", "AOE2DCSAVE1"};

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
    fprintf(stderr, "decomp_hal: invalid VMU campaign save: %s\n", path);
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
            "decomp_hal: no VMU available; campaign progress remains in RAM\n");
    return -1;
  }

  slot = hal_vmu_active_slot == 0 ? 1 : 0;
  save.generation = hal_vmu_generation + 1;
  if (ps2_campaign_progress_encode(&save, data, sizeof(data)) != 0) {
    fprintf(stderr, "decomp_hal: refusing invalid campaign progress save\n");
    return -1;
  }
  snprintf(path, sizeof(path), "%s/%s", hal_vmu_save_dir,
           hal_vmu_save_names[slot]);
  file = fs_open(path, O_WRONLY | O_TRUNC);
  if (file == FILEHND_INVALID) {
    fprintf(stderr, "decomp_hal: cannot open VMU save for writing: %s\n", path);
    return -1;
  }
  memset(&package, 0, sizeof(package));
  snprintf(package.desc_short, sizeof(package.desc_short), "AOE2DC Save");
  snprintf(package.desc_long, sizeof(package.desc_long),
           "Age of Empires II Campaign");
  snprintf(package.app_id, sizeof(package.app_id), "AOE2DC");
  if (fs_vmu_set_header(file, &package) < 0) {
    fs_close(file);
    fprintf(stderr, "decomp_hal: cannot prepare VMU save package: %s\n", path);
    return -1;
  }
  written = fs_write(file, data, sizeof(data));
  close_result = fs_close(file);
  if (written != (ssize_t)sizeof(data) || close_result < 0) {
    fprintf(stderr, "decomp_hal: VMU save write failed: %s\n", path);
    return -1;
  }
  hal_vmu_generation = save.generation;
  hal_vmu_active_slot = slot;
  printf("decomp_hal: campaign progress saved to VMU (%u)\n",
         (unsigned)save.generation);
  return 0;
}
#endif
#ifndef _arch_dreamcast
static int hal_tick_counter;
#endif

/* ---- Genuine KCET / Win32 runtime symbols used by migrated upstream units
 * ---- */

void *func_100850(int size) { return size > 0 ? malloc((size_t)size) : NULL; }

void *func_00100850(int size) { return func_100850(size); }

void func_100670(void *p) { free(p); }

void func_00100670(void *p) { free(p); }

void func_100630(void *p) { free(p); }
void func_00100630(void *p) { free(p); }

int func_114378(const char *s) { return atoi(s); }
int func_00114378(const char *s) { return atoi(s); }

long func_1143A0(const char *s) { return atol(s); }
long func_001143A0(const char *s) { return atol(s); }

void func_118E30(void *base, size_t n, size_t sz,
                 int (*cmp)(const void *, const void *)) {
  qsort(base, n, sz, cmp);
}
void func_00118E30(void *base, size_t n, size_t sz,
                   int (*cmp)(const void *, const void *)) {
  qsort(base, n, sz, cmp);
}

void func_119858(unsigned int seed) { ps2_func_119858((uint32_t)seed); }
void func_00119858(unsigned int seed) { func_119858(seed); }

int func_119868(void) { return ps2_func_119868(); }
int func_00119868(void) { return func_119868(); }

int func_1AAB30(void) { return ps2_func_1AAB30(); }
int func_001AAB30(void) { return func_1AAB30(); }
void func_1AAB70(unsigned int seed) { func_119858(seed); }
void func_001AAB70(unsigned int seed) { func_1AAB70(seed); }

char *func_11A7BC(char *dst, const char *src) { return strcat(dst, src); }
char *func_0011A7BC(char *dst, const char *src) { return strcat(dst, src); }

int func_11AA78(const char *a, const char *b) { return strcmp(a, b); }
int func_0011AA78(const char *a, const char *b) { return strcmp(a, b); }

char *func_11ABBC(char *dst, const char *src) { return strcpy(dst, src); }
char *func_0011ABBC(char *dst, const char *src) { return strcpy(dst, src); }

extern void func_226d90(void *stream, void *dst, int size);
extern void func_226f70(void *stream, void *src, int size);
void func_226D90(void *stream, void *dst, int size) { func_226d90(stream, dst, size); }
void func_00226D90(void *stream, void *dst, int size) { func_226d90(stream, dst, size); }
void func_226F70(void *stream, void *src, int size) { func_226f70(stream, src, size); }
void func_00226F70(void *stream, void *src, int size) { func_226f70(stream, src, size); }

void *func_117CAC(void *dst, int c, size_t n) { return memset(dst, c, n); }

void *func_00117CAC(void *dst, int c, size_t n) { return memset(dst, c, n); }

static int hal_unavailable(const char *service) {
  fprintf(stderr, "decomp_hal: original service not ported: %s\n", service);
  hal_runtime_error = 1;
  return 0;
}

void *func_184340(void *self, void *cfg, int arg) {
  (void)self;
  (void)cfg;
  (void)arg;
  hal_unavailable("RGE_App constructor 0x00184340");
  return NULL;
}

int func_188140(void *app) {
  if (app == NULL)
    return hal_unavailable("0x00188140 called with a null app");
  return ((const unsigned char *)app)[0x9B8];
}

int func_3000B0(void *app, int mode) {
  (void)app;
  (void)mode;
  return hal_unavailable("screen registration 0x003000B0");
}

int func_00300C90(void) {
  return hal_unavailable("SMENU MIPS overlay 0x00300C90");
}
int func_00300C60(void) {
  return hal_unavailable("MULTIM MIPS overlay 0x00300C60");
}

int func_00226620(const MSG *msg) {
  (void)msg;
  return 0;
}

void func_388010(void *app) {
  (void)app;
  if (D_004E8F20 > 0)
    hal_unavailable("GS notification rendering 0x00388010");
}

static int hal_msg_count = 0;
static int hal_mock_mouse_pending = 0;
static int hal_mock_kbd_pending = 0;

int func_2261c0(void) {
#ifdef _arch_dreamcast
  return (int)timer_ms_gettime64();
#else
  return ++hal_tick_counter;
#endif
}

unsigned int func_2261C0(void) { return (unsigned int)func_2261c0(); }

int func_2263F0(int msg, int wParam, int lParam) {
  (void)lParam;
  ++hal_msg_count;
  if ((msg == 0x0100 || msg == 0x0104) && wParam == VK_ESCAPE)
    hal_quit_requested = 1;
  return 1;
}

int func_00135118(int port, int *out) {
  static int snapshot_sent = 0;
  if (port != 0 || out == NULL)
    return 0;
  /* Maple exposes state, not a queue: end each PS2 drain after one snapshot. */
  if (snapshot_sent) {
    snapshot_sent = 0;
    return 0;
  }
  if (hal_mock_mouse_pending) {
    --hal_mock_mouse_pending;
    memset(out, 0, sizeof(int) * 8u);
    out[0] = MK_LBUTTON;
    out[1] = 12;
    out[2] = -8;
    snapshot_sent = 1;
    return 1;
  }
#ifdef _arch_dreamcast
  {
    int dx = 0, dy = 0;
    uint32_t btns = 0;
    if (mouse_read(&dx, &dy, &btns, NULL)) {
      memset(out, 0, sizeof(int) * 8u);
      if (btns & MOUSE_LEFTBUTTON)
        out[0] |= 1;
      if (btns & MOUSE_RIGHTBUTTON)
        out[0] |= 2;
      if (btns & MOUSE_SIDEBUTTON)
        out[0] |= 4;
      out[1] = dx;
      out[2] = dy;
      snapshot_sent = 1;
      return 1;
    }
  }
#endif
  return 0;
}

int func_136230(int port) {
  if (port != 0)
    return 0;
  if (hal_mock_kbd_pending)
    return 1;
#ifdef _arch_dreamcast
  if (maple_enum_type(0, MAPLE_FUNC_KEYBOARD) != NULL)
    return 1;
#endif
  return 0;
}

int func_136190(int port, void *packet) {
  unsigned char *pkt = (unsigned char *)packet;
  if (port != 0 || pkt == NULL)
    return 0;
  if (hal_mock_kbd_pending) {
    hal_mock_kbd_pending = 0;
    memset(pkt, 0, 8u);
    pkt[2] = 0x04u; /* USB HID 'A' */
    return 1;
  }
#ifdef _arch_dreamcast
  {
    static int dc_kbd_sent = 0;
    maple_device_t *dev = maple_enum_type(0, MAPLE_FUNC_KEYBOARD);
    kbd_state_t *st_k =
        dev == NULL ? NULL : (kbd_state_t *)maple_dev_status(dev);
    int slot = 2;
    unsigned k;
    if (dc_kbd_sent || st_k == NULL) {
      dc_kbd_sent = 0;
      return 0;
    }
    memset(pkt, 0, 8u);
    for (k = 4u; k < 256u && slot < 8; ++k) {
      if (st_k->key_states[k].is_down)
        pkt[slot++] = (unsigned char)k;
    }
    dc_kbd_sent = 1;
    return 1;
  }
#else
  return 0;
#endif
}

int func_002265D0(MSG *msg, void *hwnd, int min, int max, int remove) {
  (void)hwnd;
  (void)min;
  (void)max;
  (void)remove;
  if (msg == NULL)
    return 0;

  if (hal_quit_requested ||
      (hal_max_frames > 0 && hal_frames_pumped >= hal_max_frames)) {
    msg->message = WM_QUIT;
    return 1;
  }

  msg->hwnd = 1;
  msg->message = WM_TIMER;
  msg->wParam = 1;
  msg->lParam = 0;
  ++hal_frames_pumped;
  return 1;
}

static int read_le16(const uint8_t *p) { return (int)p[0] | ((int)p[1] << 8); }

static unsigned read_le32(const uint8_t *p) {
  return (unsigned)p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16) |
         ((unsigned)p[3] << 24);
}

static int parse_jasc_pal(const uint8_t *blob, size_t size,
                          RenderPaletteColor out[256]) {
  const char *p = (const char *)blob;
  const char *end = p + size;
  int line = 0, idx = 0;

  if (size < 16 || memcmp(p, "JASC-PAL", 8) != 0)
    return -1;
  while (p < end && line < 3) {
    if (line == 2) {
      char *next;
      if (strtol(p, &next, 10) != 256 || next == p)
        return -1;
    }
    while (p < end && *p != '\n')
      ++p;
    if (p < end && *p == '\n')
      ++p;
    ++line;
  }
  while (p < end && idx < 256) {
    char *next;
    long r = strtol(p, &next, 10);
    long g = strtol(next, &next, 10);
    long b = strtol(next, &next, 10);
    if (next == p || r < 0 || r > 255 || g < 0 || g > 255 || b < 0 || b > 255)
      return -1;
    out[idx].r = (unsigned char)r;
    out[idx].g = (unsigned char)g;
    out[idx].b = (unsigned char)b;
    out[idx].a = 255;
    ++idx;
    p = next;
    while (p < end && (*p == '\r' || *p == '\n' || *p == ' '))
      ++p;
  }
  return idx == 256 ? 0 : -1;
}

static int load_via_resfile(FILE *f, const DrsResourceRecord *rec, void *dst,
                            unsigned max_bytes) {
  uint8_t *tmp = malloc(rec->size);
  ResfileContext ctx;
  DrsResourceRecord local_rec;
  int loaded;

  if (tmp == NULL)
    return -1;
  if (disc_read_exact(f, ARCHIVE1_BASE + rec->offset, tmp, rec->size) != 0) {
    free(tmp);
    return -1;
  }
  resfile_context_init(&ctx);
  if (resfile_register_stream(&ctx, 1, 0, 0, rec->size, tmp) < 0) {
    free(tmp);
    return -1;
  }
  local_rec.id = rec->id;
  local_rec.offset = 0;
  local_rec.size = rec->size;
  loaded = resfile_load_resource(&ctx, 1, rec->id, &local_rec, dst, max_bytes);
  free(tmp);
  return loaded > 0 ? 0 : -1;
}

static int open_archive1(const char *path, FILE **out_f,
                         DrsResourceRecord **out_bina, unsigned *out_bina_cnt,
                         DrsResourceRecord **out_slp, unsigned *out_slp_cnt) {
  FILE *f = fopen(path, "rb");
  DrsHeader hdr;
  DrsTableRecord *tables = NULL;
  const DrsTableRecord *bina_tbl, *slp_tbl;
  DrsResourceRecord *bina_recs = NULL, *slp_recs = NULL;

  if (f == NULL)
    return -1;
  if (setvbuf(f, NULL, _IONBF, 0) != 0) {
    fclose(f);
    return -1;
  }
  if (fseek(f, (long)ARCHIVE1_BASE, SEEK_SET) != 0 ||
      fread(&hdr, sizeof(hdr), 1, f) != 1 || !drs_validate_header(&hdr) ||
      hdr.table_count == 0 || hdr.table_count > 16u) {
    fclose(f);
    return -1;
  }
  tables = calloc(hdr.table_count, sizeof(*tables));
  if (tables == NULL ||
      fread(tables, sizeof(*tables), hdr.table_count, f) != hdr.table_count) {
    free(tables);
    fclose(f);
    return -1;
  }
  bina_tbl = drs_find_table(&hdr, tables, 0x62696e61u); /* 'anib' on disk */
  slp_tbl = drs_find_table(&hdr, tables, 0x736c7020u);  /* ' pls' on disk */
  if (bina_tbl == NULL || slp_tbl == NULL) {
    free(tables);
    fclose(f);
    return -1;
  }
  bina_recs = calloc(bina_tbl->count, sizeof(*bina_recs));
  slp_recs = calloc(slp_tbl->count, sizeof(*slp_recs));
  if (bina_recs == NULL || slp_recs == NULL ||
      fseek(f, (long)(ARCHIVE1_BASE + bina_tbl->offset), SEEK_SET) != 0 ||
      fread(bina_recs, sizeof(*bina_recs), bina_tbl->count, f) !=
          bina_tbl->count ||
      fseek(f, (long)(ARCHIVE1_BASE + slp_tbl->offset), SEEK_SET) != 0 ||
      fread(slp_recs, sizeof(*slp_recs), slp_tbl->count, f) != slp_tbl->count) {
    free(bina_recs);
    free(slp_recs);
    free(tables);
    fclose(f);
    return -1;
  }
  *out_f = f;
  *out_bina = bina_recs;
  *out_bina_cnt = bina_tbl->count;
  *out_slp = slp_recs;
  *out_slp_cnt = slp_tbl->count;
  free(tables);
  return 0;
}

static int blit_ps2_screen(FILE *f, const DrsResourceRecord *bina_recs,
                           unsigned bina_cnt, const DrsResourceRecord *slp_recs,
                           unsigned slp_cnt, unsigned slp_id, unsigned pal_id,
                           uint16_t *dst16, size_t stride_px) {
  const DrsResourceRecord *pal_rec =
      drs_find_resource(bina_recs, bina_cnt, pal_id);
  const DrsResourceRecord *scr_rec =
      drs_find_resource(slp_recs, slp_cnt, slp_id);
  uint8_t *pal_buf = NULL, *scr_buf = NULL;
  RenderPaletteColor pal_rgba[256];
  unsigned short lut565[256];
  int rc = -1;

  if (pal_rec == NULL || scr_rec == NULL) {
    fprintf(stderr, "hal: missing slp=%u or pal=%u\n", slp_id, pal_id);
    return -1;
  }
  pal_buf = calloc(pal_rec->size + 1u, 1u);
  scr_buf = malloc(scr_rec->size);
  if (pal_buf == NULL || scr_buf == NULL)
    goto done;
  if (load_via_resfile(f, pal_rec, pal_buf, pal_rec->size) != 0 ||
      load_via_resfile(f, scr_rec, scr_buf, scr_rec->size) != 0 ||
      parse_jasc_pal(pal_buf, pal_rec->size, pal_rgba) != 0)
    goto done;

  render_palette_to_rgb565(pal_rgba, lut565, 256);
  {
    unsigned pix_off = read_le32(scr_buf + 8);
    int w = read_le16(scr_buf + 16);
    int h = read_le16(scr_buf + 18);
    int stride = (w + 7) & ~7;
    RenderSurface8 s8;
    RenderSurface16 s16;

    if (w <= 0 || h <= 0 ||
        pix_off + (unsigned)stride * (unsigned)h > scr_rec->size)
      goto done;
    s8.pixels = scr_buf + pix_off;
    s8.width = w > SCREEN_W ? SCREEN_W : w;
    s8.height = h > SCREEN_H ? SCREEN_H : h;
    s8.stride = stride;
    s16.pixels = dst16;
    s16.width = SCREEN_W;
    s16.height = SCREEN_H;
    s16.stride = (int)(stride_px * sizeof(uint16_t));
    if (render_blit_8_to_16(&s8, &s16, 0, 0, lut565, -1, NULL) != 0)
      goto done;
  }
  rc = 0;
done:
  free(scr_buf);
  free(pal_buf);
  return rc;
}

/* ---- Original PS2 menu screens (main1, cam, cam1..cam8, scr_hist) ----
 * Each screen is described by its .sin resource, parsed at runtime like the
 * original panel loader; buttons, texts and flags follow the constructors
 * cited in menu_layout.c. All decoded data stays resident between calls so
 * navigation never touches the disc again. */

#define HAL_MAX_BLOBS 48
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
  FILE *file;
  DrsResourceRecord *bina_recs;
  unsigned bina_count;
  DrsResourceRecord *slp_recs;
  unsigned slp_count;
  hal_blob_t blobs[HAL_MAX_BLOBS];
  unsigned blob_loads;
  unsigned pal_id;
  uint16_t lut[256];
  unsigned bg_sin;
  uint16_t *bg;   /* 640x448 background of bg_sin */
  uint16_t *fb16; /* TEX_W stride */
  dc_screen_t screen;
  int selected;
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
} hal_ui_t;

#ifdef _arch_dreamcast
static hal_ui_t *hal_ui;
static hal_ui_t *hal_menu_state; /* persistent across dc_decomp_screen() */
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
    55004u                          /* scr3_2 Civilization Setting (class 0x900) */
};

/* Volumes keep the port's former 8/10 default (attenuation 10, not yet traced
 * to the PS2 profile); scroll starts at the game-init raw value 10. */
static dc_options_t hal_options = {40, 40, 1, DC_OPTIONS_SCROLL_INITIAL, 1};

const dc_options_t *dc_options_get(void) { return &hal_options; }

int dc_options_apply(const dc_options_t *options) {
  if (options == NULL || options->sound_volume < 0 ||
      options->sound_volume >= DC_OPTIONS_VOLUME_POSITIONS ||
      options->music_volume < 0 ||
      options->music_volume >= DC_OPTIONS_VOLUME_POSITIONS ||
      options->scroll_speed < 0 ||
      options->scroll_speed > DC_OPTIONS_SCROLL_INITIAL ||
      (options->stereo != 0 && options->stereo != 1) ||
      (options->audio_taunts != 0 && options->audio_taunts != 1)) {
    fprintf(stderr, "decomp_hal: invalid live options\n");
    return -1;
  }
  hal_options = *options;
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

static void hal_options_adjust(hal_ui_t *u, int item, int delta, int wrap) {
  /* Slider arrows step by the 214F90 line size (5 positions). */
  int line = delta * DC_OPTIONS_SLIDER_LINE;
  switch (item) {
  case 0:
    hal_options.sound_volume =
        hal_clamp_step(hal_options.sound_volume, line, 0,
                       DC_OPTIONS_VOLUME_POSITIONS - 1, wrap);
    break;
  case 1:
    hal_options.music_volume =
        hal_clamp_step(hal_options.music_volume, line, 0,
                       DC_OPTIONS_VOLUME_POSITIONS - 1, wrap);
    break;
  case 2:
    hal_options.stereo = !hal_options.stereo;
#ifdef _arch_dreamcast
    aica_fw_set_stereo(hal_options.stereo);
#endif
    break;
  case 3:
    hal_options.scroll_speed =
        hal_clamp_step(hal_options.scroll_speed, line, 0,
                       DC_OPTIONS_SCROLL_POSITIONS - 1, wrap);
    break;
  case 4:
    hal_options.audio_taunts = !hal_options.audio_taunts;
    break;
  default:
    return;
  }
  u->status[0] = '\0';
}

static void hal_options_text(int item, char *out, size_t out_size) {
  switch (item) {
  case 0:
    snprintf(out, out_size, "%s: %d/%d", ps2_ui_string(9514),
             hal_options.sound_volume, DC_OPTIONS_VOLUME_POSITIONS - 1);
    break;
  case 1:
    snprintf(out, out_size, "%s: %d/%d", ps2_ui_string(9515),
             hal_options.music_volume, DC_OPTIONS_VOLUME_POSITIONS - 1);
    break;
  case 2:
    snprintf(out, out_size, "%s: %s", ps2_ui_string(9516),
             ps2_ui_string(hal_options.stereo ? 9522 : 9521));
    break;
  case 3:
    snprintf(out, out_size, "%s: %d/%d", ps2_ui_string(9518),
             hal_options.scroll_speed > DC_OPTIONS_SCROLL_POSITIONS - 1
                 ? DC_OPTIONS_SCROLL_POSITIONS - 1 : hal_options.scroll_speed,
             DC_OPTIONS_SCROLL_POSITIONS - 1);
    break;
  case 4:
    snprintf(out, out_size, "%s: %s", ps2_ui_string(9526),
             ps2_ui_string(hal_options.audio_taunts ? 10751 : 9517));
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
  const DrsResourceRecord *rec =
      slp ? drs_find_resource(u->slp_recs, u->slp_count, id)
          : drs_find_resource(u->bina_recs, u->bina_count, id);
  hal_blob_t *b = NULL;
  for (i = 0; i < HAL_MAX_BLOBS; ++i) {
    if (u->blobs[i].data != NULL && u->blobs[i].key == key)
      return &u->blobs[i];
    if (b == NULL && u->blobs[i].data == NULL)
      b = &u->blobs[i];
  }
  if (rec == NULL || b == NULL)
    return NULL;
  b->data = malloc(rec->size + 1u);
  if (b->data == NULL)
    return NULL;
  if (load_via_resfile(u->file, rec, b->data, rec->size) != 0) {
    free(b->data);
    b->data = NULL;
    return NULL;
  }
  b->data[rec->size] = 0;
  b->size = rec->size;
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
  RenderPaletteColor pal[256];
  const hal_blob_t *b;
  if (u->pal_id == pal_id)
    return 0;
  b = hal_blob(u, 0, pal_id);
  if (b == NULL || parse_jasc_pal(b->data, b->size, pal) != 0)
    return -1;
  render_palette_to_rgb565(pal, u->lut, 256);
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

static const int hal_map_sizes[] = {72, 96, 120, 144};
static const unsigned hal_map_size_labels[] = {0x29b0, 0x29b1, 0x29b2, 0x29b3};
static const int hal_game_modes[] = {PS2_RMS_MODE_RANDOM_MAP,
                                     PS2_RMS_MODE_REGICIDE,
                                     PS2_RMS_MODE_DEATHMATCH};

static void hal_game_settings_init(hal_ui_t *u, int mode) {
  memset(&u->settings, 0, sizeof(u->settings));
  u->settings.map_index = 0;
  u->settings.map_size = 120;
  u->settings.player_count = 2;
  u->settings.player_civ = 0;
  u->settings.ai_civ = 0;
  u->settings.game_mode = mode;
  u->settings.difficulty = 2;
  u->settings.resources = 0;
  u->settings.population = 100;
  u->settings.starting_age = 0;
  u->settings.reveal_map = 0;
  u->settings.victory = 0;
  u->settings.victory_time = 11000;
  u->settings.victory_score = 10000;
  u->settings.fixed_positions = 1;
  for (int i = 0; i < 4; ++i)
    u->settings.player_color[i] = i;
  u->dialog_settings_snapshot = u->settings;
  ps2_menu_set_dialog_victory(u->settings.victory);
}

static void hal_game_settings_adjust(hal_ui_t *u, int item, int delta) {
  int i;
  if (delta == 0 || item <= 0)
    return;
  switch (item) {
  case 1:
    i = u->settings.map_index;
    do {
      i = (i + delta + ps2_rms_map_count()) % ps2_rms_map_count();
    } while (i == 5 || i == 11);
    u->settings.map_index = i;
    break;
  case 2:
    for (i = 0; i < (int)(sizeof(hal_map_sizes) / sizeof(hal_map_sizes[0])); ++i)
      if (u->settings.map_size == hal_map_sizes[i])
        break;
    i = (i + delta + (int)(sizeof(hal_map_sizes) / sizeof(hal_map_sizes[0]))) %
        (int)(sizeof(hal_map_sizes) / sizeof(hal_map_sizes[0]));
    u->settings.map_size = hal_map_sizes[i];
    break;
  case 3:
    if (u->settings.player_count < 2 || u->settings.player_count > 4)
      u->settings.player_count = 2;
    u->settings.player_count =
        2 + (u->settings.player_count - 2 + delta + 3) % 3;
    break;
  default:
    return;
  }
  u->status[0] = '\0';
}

static int *hal_slot_civ(hal_ui_t *u, int slot) {
  if (slot == 0)
    return &u->settings.player_civ;
  return slot == 1 ? &u->settings.ai_civ : &u->settings.ai_civ_extra[slot - 2];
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

static void hal_settings_dialog_adjust(hal_ui_t *u, int item, int delta) {
  static const int map_sizes[] = {96, 120, 144};
  static const int ages[] = {0, 2, 3, 4, 5, 6};
  static const int victories[] = {0, 1, 7, 8};
  static const int times[] = {15000, 13000, 11000, 9000, 7000, 5000, 3000};
  int i;
  if (delta == 0)
    return;
  switch (item) {
  case 0:
    u->settings.difficulty =
        hal_settings_step(u->settings.difficulty, delta, 5);
    break;
  case 1:
    u->settings.player_count = hal_clamp_step(
        u->settings.player_count, delta, 2, 4, 1);
    break;
  case 2:
    hal_game_settings_adjust(u, 1, delta);
    return;
  case 3:
    for (i = 0; i < (int)(sizeof(map_sizes) / sizeof(map_sizes[0])); ++i)
      if (u->settings.map_size == map_sizes[i])
        break;
    i = hal_settings_step(i < 3 ? i : 1, delta, 3);
    u->settings.map_size = map_sizes[i];
    break;
  case 4:
    u->settings.resources = hal_settings_step(u->settings.resources, delta, 4);
    break;
  case 5:
    u->settings.population = hal_clamp_step(
        u->settings.population, delta * 25, 25, 100, 1);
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
    ps2_menu_set_dialog_victory(u->settings.victory);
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
        u->settings.victory_score, delta * 1000, 4000, 14000, 1);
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
    snprintf(out, out_size, "%d", u->settings.player_count - 1);
    break;
  case 2:
    snprintf(out, out_size, "%s", ps2_rms_map_name(u->settings.map_index));
    break;
  case 3:
    snprintf(out, out_size, "%s",
             ps2_ui_string(u->settings.map_size <= 96 ? 0x2973 :
                           u->settings.map_size <= 120 ? 0x2974 : 0x2975));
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
  case 11:
    snprintf(out, out_size, "%s", u->settings.team_together ? "[X]" : "[ ]");
    break;
  case 12:
    snprintf(out, out_size, "%s", u->settings.all_techs ? "[X]" : "[ ]");
    break;
  case 13:
    snprintf(out, out_size, "%s", u->settings.lock_teams ? "[X]" : "[ ]");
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

/* Player-table row: name cell and civilization cell of slot 0..3. */
static void hal_game_settings_slot(const hal_ui_t *u, int slot, char *name,
                                   size_t name_size, char *civ,
                                   size_t civ_size) {
  int civ_id;
  if (slot == 0) {
    snprintf(name, name_size, "%s", ps2_ui_string(0x25b3));
    civ_id = u->settings.player_civ;
  } else {
    snprintf(name, name_size, ps2_ui_string(0x25b4), slot + 1);
    civ_id = slot == 1 ? u->settings.ai_civ : u->settings.ai_civ_extra[slot - 2];
    if (slot + 1 > u->settings.player_count) {
      snprintf(civ, civ_size, "%s", ps2_ui_string(0x25d4));
      return;
    }
  }
  snprintf(civ, civ_size, "%s", hal_civ_text(civ_id));
}

static void hal_game_settings_text(const hal_ui_t *u, int item, char *out,
                                   size_t out_size) {
  switch (item) {
  case 0:
    snprintf(out, out_size, "%s", hal_game_mode_text(u->settings.game_mode));
    break;
  case 1:
    snprintf(out, out_size, ps2_ui_string(0x25b6),
             ps2_rms_map_name(u->settings.map_index));
    break;
  case 2: {
    int i;
    const char *size = ps2_ui_string(hal_map_size_labels[0]);
    for (i = 0; i < (int)(sizeof(hal_map_sizes) / sizeof(hal_map_sizes[0])); ++i)
      if (u->settings.map_size == hal_map_sizes[i]) {
        size = ps2_ui_string(hal_map_size_labels[i]);
        break;
      }
    snprintf(out, out_size, ps2_ui_string(0x25da), size);
    break;
  }
  case 3:
    snprintf(out, out_size, "%s %d", ps2_ui_string(0x25b7),
             u->settings.player_count);
    break;
  default:
    out[0] = '\0';
    break;
  }
}

static void hal_game_settings_summary(const hal_ui_t *u, char *out,
                                      size_t out_size) {
  int i, used = 0;
  unsigned victory_id = 0x265c;
  const char *map_size = ps2_ui_string(0x2973);
  const char *age = ps2_ui_string(0x10e7);
  const char *resources = ps2_ui_string(0x10e7);
  const char *reveal = ps2_ui_string(0x261b);
  const char *difficulty = ps2_ui_string(0x2bd2);
  const char *yes = ps2_ui_string(0x0fa3);
  const char *no = ps2_ui_string(0x0fa4);
  static const unsigned map_size_ids[] = {
      0x2973, 0x2974, 0x2975, 0x2976, 0x2977, 0x2978};
  if (u->settings.victory == 1)
    victory_id = 0x265f;
  else if (u->settings.victory == 7)
    victory_id = 0x265d;
  else if (u->settings.victory == 8)
    victory_id = 0x265e;
  if (u->settings.game_mode == PS2_RMS_MODE_REGICIDE) {
    if (u->settings.victory == 1)
      victory_id = 0x2679;
    else if (u->settings.victory == 7)
      victory_id = 0x2677;
    else if (u->settings.victory == 8)
      victory_id = 0x2678;
    else
      victory_id = 0x2676;
  }
  for (i = 0; i < 4; ++i)
    if (u->settings.map_size == hal_map_sizes[i])
      break;
  map_size = ps2_ui_string(map_size_ids[i < 4 ? i : 0]);
  if (u->settings.starting_age >= 2 && u->settings.starting_age <= 6)
    age = ps2_ui_string(0x1067u + (unsigned)u->settings.starting_age);
  if (u->settings.resources >= 1 && u->settings.resources <= 3)
    resources = ps2_ui_string(0x25e5u + (unsigned)u->settings.resources);
  if (u->settings.reveal_map == 1)
    reveal = ps2_ui_string(0x261c);
  else if (u->settings.reveal_map == 2)
    reveal = ps2_ui_string(0x261d);
  if (u->settings.difficulty >= 0 && u->settings.difficulty <= 4)
    difficulty = ps2_ui_string(0x2bd0u + (unsigned)u->settings.difficulty);
  used += snprintf(out + used, out_size - (size_t)used, "%s",
                   ps2_ui_string(victory_id));
#define SUMMARY_LINE(format_id, value)                                           \
  do {                                                                           \
    if ((size_t)used < out_size)                                                  \
      used += snprintf(out + used, out_size - (size_t)used, "\n");              \
    if ((size_t)used < out_size)                                                  \
      used += snprintf(out + used, out_size - (size_t)used,                     \
                       ps2_ui_string(format_id), value);                          \
  } while (0)
  SUMMARY_LINE(0x25da, map_size);
  SUMMARY_LINE(0x25b6, ps2_rms_map_name(u->settings.map_index));
  SUMMARY_LINE(0x25e4, age);
  SUMMARY_LINE(0x25e5, resources);
  SUMMARY_LINE(0x25e0, difficulty);
  SUMMARY_LINE(0x25e9, u->settings.fixed_positions ? yes : no);
  SUMMARY_LINE(0x25b8, reveal);
  SUMMARY_LINE(0x25ec, u->settings.all_techs ? yes : no);
  if ((size_t)used < out_size)
    (void)snprintf(out + used, out_size - (size_t)used, "\n%s %d",
                   ps2_ui_string(0x25f0), u->settings.population);
#undef SUMMARY_LINE
}

static void hal_start_game_settings(hal_ui_t *u) {
  ps2_rms_config_t cfg = u->settings;
  uint32_t seed = (uint32_t)time(NULL) ^ ((uint32_t)hal_frames_pumped << 16);
  cfg.seed = seed;
  if (cfg.player_civ == 0)
    cfg.player_civ = 1 + (int)(seed % 13u);
  if (cfg.ai_civ == 0)
    cfg.ai_civ = 1 + (int)((seed >> 8) % 13u);
  if (cfg.ai_civ_extra[0] == 0)
    cfg.ai_civ_extra[0] = 1 + (int)((seed >> 16) % 13u);
  if (cfg.ai_civ_extra[1] == 0)
    cfg.ai_civ_extra[1] = 1 + (int)((seed >> 24) % 13u);
  ps2_campaign_session_release(u->session);
  u->session = NULL;
  u->session_status[0] = '\0';
  {
    uint64_t t0 = hal_now_ms();
    u->session = ps2_rms_generate_session(&cfg, u->los_tables,
                                          u->session_status,
                                          sizeof(u->session_status));
    printf("decomp_hal: random map generated in %lu ms (at %lu ms)\n",
           (unsigned long)(hal_now_ms() - t0), (unsigned long)hal_now_ms());
  }
  if (u->session == NULL || u->session->world == NULL) {
    ps2_campaign_session_release(u->session);
    u->session = NULL;
    u->status[0] = '\0'; /* the original shows no diagnostic text */
    fprintf(stderr, "decomp_hal: game settings launch failed: %s\n",
            u->session_status);
    return;
  }
  u->session_settings = cfg;
  u->request = DC_REQUEST_PLAY_SCENARIO;
  u->status[0] = '\0';
#if defined(_arch_dreamcast) && !defined(AOE2DC_AUTOTEST)
  hal_quit_requested = 1;
#endif
}

static int hal_restart_session(hal_ui_t *u, ps2_campaign_session_t **session,
                                int campaign) {
  int scenario;
  if (*session == NULL || campaign < -1 || campaign >= PS2_CAMPAIGN_COUNT ||
      ((*session)->campaign_resource != 0 &&
       (campaign < 0 || u->records[campaign].info == NULL ||
        u->records[campaign].info->resource != (*session)->campaign_resource))) {
    fprintf(stderr, "decomp_hal: invalid session source for restart\n");
    return -1;
  }
  scenario = (*session)->scenario_index;
  /* Research and conversions mutate session-owned masters. Reload the entire
   * session, releasing it first so Dreamcast never holds two copies. */
  ps2_campaign_session_release(*session);
  *session = NULL;
  if (campaign >= 0)
    *session = ps2_campaign_session_load(&u->records[campaign], scenario,
                                          u->los_tables, u->session_status,
                                          sizeof u->session_status);
  else
    *session = ps2_rms_generate_session(&u->session_settings, u->los_tables,
                                         u->session_status,
                                         sizeof u->session_status);
  if (*session == NULL) {
    fprintf(stderr, "decomp_hal: could not restart game: %s\n", u->session_status);
    return -1;
  }
  return 0;
}

/* Text button: button_file tile (frame 0), bevel_colors and centred font 2
 * text in text_color or focus_color. The GS fill path of the PS2 button class
 * is not traced; this follows the .sin data it consumes. */
static void hal_draw_button(hal_ui_t *u, const hal_sin_t *s,
                            const ps2_item_t *it, int focused) {
  ps2_surface_t surf = {u->fb16, TEX_W, SCREEN_W, SCREEN_H};
  hal_frame_t tile;
  const char *text = hal_item_text(it);
  int fh = ps2_ui_font_height(2), tw = ps2_ui_text_width(2, text);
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
  ps2_ui_draw_text(&surf, 2, it->x + (it->w - tw) / 2,
                   it->y + (it->h - fh) / 2, text,
                   rgb565(focused ? s->focus1 : s->text1),
                   rgb565(focused ? s->focus2 : s->text2));
}

static void hal_compose(hal_ui_t *u) {
  hal_sin_t s;
  ps2_surface_t surf;
  ps2_item_t it;
  unsigned sin_id = screen_sin[u->screen];
  int i, count = ps2_menu_count(u->screen);
  int c = ps2_menu_campaign_number(u->screen);
  uint16_t fg, shade;
  if (hal_parse_sin(u, sin_id, &s) != 0 || hal_use_palette(u, s.pal_id) != 0 ||
      hal_ensure_background(u, sin_id, &s) != 0) {
    fprintf(stderr, "decomp_hal: cannot load .sin %u\n", sin_id);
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

  if (ps2_menu_is_main(u->screen)) {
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
    if (help[0] == '\0' && ps2_menu_item(u->screen, u->selected, &it) == 0 &&
        it.help_id != 0)
      help = ps2_ui_string(it.help_id);
    ps2_ui_draw_text_box(&surf, 2, 83, 358, 518, 76, help, PS2_ALIGN_LEFT, 0, 1,
                         fg, shade);
  } else if (u->screen == DC_SCREEN_GAME_SETTINGS) {
    static const unsigned help_ids[] = {
        0x7641, 0x762b, 0x762a, 0x7600, 0x75fa, 0x75fa, 0x75fa, 0x75fa,
        0x75ff, 0x7596};
    /* Layout of the three scr3_1 panes created by func_003752D0: title tab
     * (188,10), player table (24,40,366,149) and settings pane (390,40). */
    ps2_item_t cell;
    for (i = 0; i < count; ++i) {
      char text[128], civ[64];
      if (ps2_menu_item(u->screen, i, &it) != 0)
        continue;
      if (i == 0) {
        hal_game_settings_text(u, 0, text, sizeof(text));
        ps2_ui_draw_text_box(&surf, 0, it.x, it.y, it.w, it.h, text,
                             PS2_ALIGN_CENTER, 0, 0,
                             i == u->selected ? rgb565(s.focus1) : fg,
                             i == u->selected ? rgb565(s.focus2) : shade);
      } else if (i == 1) {
        char summary[768];
        int font = 2;
        hal_game_settings_summary(u, summary, sizeof(summary));
        if (!ps2_ui_text_box_fits(font, 209, 340, summary))
          font = 4;
        if (!ps2_ui_text_box_fits(font, 209, 340, summary))
          font = 5;
        ps2_ui_draw_text_box(&surf, font, 400, 48, 209, 340, summary,
                             PS2_ALIGN_LEFT, 0, 1, fg, shade);
      } else if (i == 2 || i == 3) {
        continue;
      } else if (i >= 4 && i < 8) {
        hal_game_settings_slot(u, i - 4, text, sizeof(text), civ, sizeof(civ));
        if (i == 4) {
          ps2_ui_draw_text_box(&surf, 2, 28, 46, 126, 20,
                               ps2_ui_string(0x25d0), PS2_ALIGN_LEFT, 0, 0, fg,
                               shade);
          ps2_ui_draw_text_box(&surf, 2, 161, 46, 120, 20,
                               ps2_ui_string(0x25d1), PS2_ALIGN_LEFT, 0, 0, fg,
                               shade);
        }
        ps2_ui_draw_text_box(&surf, 2, it.x, it.y, 126, it.h, text,
                             PS2_ALIGN_LEFT, 0, 0,
                             i == u->selected ? rgb565(s.focus1) : fg,
                             i == u->selected ? rgb565(s.focus2) : shade);
        cell = it;
        cell.x = 161;
        cell.w = 120;
        cell.label_id = 0;
        cell.label_text = civ;
        hal_draw_button(u, &s, &cell, i == u->selected);
      } else {
        if (i < 4) {
          hal_game_settings_text(u, i, text, sizeof(text));
          it.label_id = 0;
          it.label_text = text;
        }
        hal_draw_button(u, &s, &it, i == u->selected);
      }
    }
    if (u->status[0] != '\0') {
      ps2_ui_draw_text_box(&surf, 2, 38, 202, 340, 176, u->status,
                           PS2_ALIGN_LEFT, 0, 1, fg, shade);
    } else if (u->selected >= 0 && u->selected < count) {
      ps2_ui_draw_text_box(&surf, 2, 38, 202, 340, 176,
                           ps2_ui_string(help_ids[u->selected]),
                           PS2_ALIGN_LEFT, 0, 1, fg, shade);
    }
  } else if (u->screen == DC_SCREEN_SETTINGS_DIALOG) {
    ps2_ui_draw_text_box(&surf, 0, 230, 14, 180, 32, ps2_ui_string(0x25b1),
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
          fprintf(stderr, "decomp_hal: cannot draw settings icon %d\n", i);
          hal_runtime_error = 1;
          hal_quit_requested = 1;
          return;
        }
        ps2_ui_draw_text_box(&surf, 2, 175, it.y + 2, 140, 22,
                             ps2_ui_string(it.label_id), PS2_ALIGN_LEFT, 0, 0,
                             fg, shade);
        it.label_id = 0;
        it.label_text = value;
        hal_draw_button(u, &s, &it, i == u->selected);
      }
    }
  } else if (u->screen == DC_SCREEN_CIV_DIALOG) {
    static const uint8_t colors[8][3] = {
        {48, 112, 240}, {224, 52, 48},  {64, 200, 72},  {236, 208, 48},
        {64, 212, 224}, {204, 68, 212}, {236, 132, 36}, {172, 172, 172}};
    static const struct {
      unsigned id;
      int x, w;
    } headers[] = {{0x25d0, 90, 126}, {0x25d1, 245, 121},
                   {0x25ae, 391, 90}, {0x25af, 488, 62}};
    ps2_item_t cell;
    ps2_ui_draw_text_box(&surf, 0, 230, 14, 180, 32, ps2_ui_string(0x25b2),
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
        int x, y, f = i == u->selected, slot = i - 4;
        const uint8_t *rgb = colors[u->settings.player_color[slot] & 7];
        uint16_t px = rgb565(rgb);
        cell.label_id = 0;
        cell.label_text = "";
        hal_draw_button(u, &s, &cell, f);
        for (y = it.y + 3; y < it.y + it.h - 3; ++y)
          for (x = it.x + 3; x < it.x + it.w - 3; ++x)
            u->fb16[y * TEX_W + x] = px;
        if (f)
          for (x = it.x; x < it.x + it.w; ++x)
            u->fb16[(it.y + 1) * TEX_W + x] =
                u->fb16[(it.y + it.h - 2) * TEX_W + x] = rgb565(s.focus1);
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
          fprintf(stderr, "decomp_hal: cannot draw technology tree icon\n");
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
  } else if (u->screen == DC_SCREEN_OPTIONS) {
    ps2_ui_draw_text_box(&surf, 0, 170, 40, 300, 24, ps2_ui_string(9274),
                         PS2_ALIGN_CENTER, 0, 0, fg, shade);
    for (i = 0; i < count; ++i) {
      char text[96];
      if (ps2_menu_item(u->screen, i, &it) != 0)
        continue;
      if (i < count - 1) {
        hal_options_text(i, text, sizeof(text));
        it.label_id = 0;
        it.label_text = text;
      }
      hal_draw_button(u, &s, &it, i == u->selected);
    }
    if (u->selected >= 0 && u->selected < count &&
        ps2_menu_item(u->screen, u->selected, &it) == 0 && it.help_id != 0)
      ps2_ui_draw_text_box(&surf, 2, 84, 262, 472, 60, ps2_ui_string(it.help_id),
                           PS2_ALIGN_CENTER, 0, 1, fg, shade);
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
      ps2_ui_draw_text_box(&surf, 2, it.label[0], it.label[1], it.label[2],
                           it.label[3], hal_item_text(&it), PS2_ALIGN_LEFT, 0,
                           it.label[3] >= 2 * ps2_ui_font_height(2), fg, shade);
      if (i == u->selected && desc[0] == '\0')
        desc = ps2_ui_string(it.help_id);
    }
    if (desc[0] == '\0')
      desc = ps2_ui_string(36170);
    hal_bevel(u, &s, 44, 232, 336, 151);
    /* Long mission briefings step down to the next smaller panel font. */
    {
      int font = 2;
      if (!ps2_ui_text_box_fits(font, 324, 139, desc))
        font = 4;
      if (!ps2_ui_text_box_fits(font, 324, 139, desc))
        font = 5;
      ps2_ui_draw_text_box(&surf, font, 50, 238, 324, 139, desc,
                           PS2_ALIGN_LEFT, 0, 1, fg, shade);
    }
  } else if (c != 0) {
    uint16_t white = 0xffffu;
    /* Flag labels: white with a dark or light shade depending on the map. */
    uint16_t label_shade = (c == 1 || c == 3) ? 0xE6B6u : 0x0000u;
    if (c == 8) {
      ps2_ui_draw_text_box(&surf, 0, 199, 20, 242, 22, ps2_ui_string(35146),
                           PS2_ALIGN_CENTER, 0, 0, white, 0);
      ps2_ui_draw_text_box(&surf, 0, 199, 48, 242, 18, ps2_ui_string(35147),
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
      ps2_ui_draw_text_box(&surf, 2, it.label[0], it.label[1], it.label[2],
                           it.label[3], hal_item_text(&it), PS2_ALIGN_CENTER, 0,
                           1, i == u->selected ? rgb565(s.focus1) : white,
                           label_shade);
    }
    if (u->status[0] != '\0')
      ps2_ui_draw_text_box(&surf, 2, 150, 352, 340, 30, u->status,
                           PS2_ALIGN_CENTER, 1, 1, fg, shade);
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
  if (ok && !hal_prog_saved)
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
    if (hal_prog_saved) {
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
    fprintf(stderr, "decomp_hal: campaign data unavailable\n");
    hal_unload_campaigns(u);
    ps2_los_tables_release(u->los_tables);
    u->los_tables = NULL;
    return;
  }
  hal_publish_scenarios(u);
  printf("decomp_hal: 5 original campaigns loaded (tutorial=cam8 #%d)\n",
         u->tutorial_index);
}

static void hal_menu_free(hal_ui_t *u) {
  int i;
  if (u == NULL)
    return;
  hal_unload_campaigns(u);
  ps2_los_tables_release(u->los_tables);
  u->los_tables = NULL;
  for (i = 0; i < HAL_MAX_BLOBS; ++i)
    free(u->blobs[i].data);
  free(u->bg);
  free(u->fb16);
  free(u->slp_recs);
  free(u->bina_recs);
  if (u->file != NULL)
    fclose(u->file);
  free(u);
}

static hal_ui_t *hal_menu_open(const char *alldata_path, const char *elf_path) {
  hal_ui_t *u = calloc(1, sizeof(*u));
  if (u == NULL)
    return NULL;
  u->cur_x = 320;
  u->cur_y = 240;
  u->tutorial_index = -1;
  if (open_archive1(alldata_path, &u->file, &u->bina_recs, &u->bina_count,
                    &u->slp_recs, &u->slp_count) != 0) {
    free(u);
    return NULL;
  }
  if (!ps2_ui_loaded() && ps2_ui_load(elf_path) != 0) {
    fprintf(stderr, "decomp_hal: cannot read PS2 UI tables from %s\n", elf_path);
    hal_menu_free(u);
    return NULL;
  }
  u->los_tables = ps2_los_tables_load(
      ps2_ui_ptr(PS2_LOS_REGION_BASE, PS2_LOS_REGION_SIZE), PS2_LOS_REGION_SIZE);
  if (u->los_tables == NULL) {
    fprintf(stderr, "decomp_hal: cannot load original LOS tables\n");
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

static void hal_set_status_not_ported(hal_ui_t *u) {
  ps2_item_t it;
  const char *what = "";
  /* The original screen would open here; that feature is not ported yet. */
  u->status[0] = '\0';
  if (ps2_menu_item(u->screen, u->selected, &it) == 0)
    what = hal_item_text(&it);
  printf("decomp_hal: not ported: %s\n", what);
}

/* Applies one input event; returns 1 if the screen must be redrawn. */
static int hal_menu_input(hal_ui_t *u, int dir, int accept, int back) {
  ps2_menu_set_dialog_players(u->settings.player_count);
  if (back) {
    dc_screen_t before = u->screen;
    int focus = ps2_menu_back(&u->screen);
    if (before == DC_SCREEN_SETTINGS_DIALOG || before == DC_SCREEN_CIV_DIALOG) {
      u->settings = u->dialog_settings_snapshot;
      ps2_menu_set_dialog_victory(u->settings.victory);
    }
    if (before == DC_SCREEN_GAME_SETTINGS)
      focus = u->settings.game_mode + 1;
    u->status[0] = '\0';
    if (u->screen == before)
      return 0;
    ps2_campaign_session_release(u->session);
    u->session = NULL;
    u->selected = focus;
    printf("decomp_hal: back to screen %d\n", (int)u->screen);
    return 1;
  }
  if (dir >= 0) {
    if (u->screen == DC_SCREEN_GAME_SETTINGS &&
        (dir == MENU_LEFT || dir == MENU_RIGHT)) {
      hal_game_settings_adjust(u, u->selected,
                               dir == MENU_RIGHT ? 1 : -1);
      return u->selected > 0;
    }
    if (u->screen == DC_SCREEN_SETTINGS_DIALOG &&
        (dir == MENU_LEFT || dir == MENU_RIGHT)) {
      hal_settings_dialog_adjust(u, u->selected,
                                 dir == MENU_RIGHT ? 1 : -1);
      return 1;
    }
    if (u->screen == DC_SCREEN_CIV_DIALOG &&
        (dir == MENU_LEFT || dir == MENU_RIGHT)) {
      hal_civ_dialog_adjust(u, u->selected, dir == MENU_RIGHT ? 1 : -1);
      return 1;
    }
    if (u->screen == DC_SCREEN_OPTIONS &&
        (dir == MENU_LEFT || dir == MENU_RIGHT)) {
      hal_options_adjust(u, u->selected, dir == MENU_RIGHT ? 1 : -1, 0);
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
    dc_screen_t before = u->screen;
    int request = DC_REQUEST_NONE;
    ps2_menu_action_t action =
        ps2_menu_activate(&u->screen, u->selected, &request);
    if (action != PS2_MENU_INVALID && hal_audio_ready)
      (void)ps2_audio_play(0x40ff, 64, 127, hal_options.sound_volume);
    switch (action) {
    case PS2_MENU_NAVIGATE:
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
      printf("decomp_hal: screen %d -> %d\n", (int)before, (int)u->screen);
      return 1;
    case PS2_MENU_SCENARIO: {
      int c = hal_campaign_record(u, u->screen);
      if (c >= 0 && c < PS2_CAMPAIGN_COUNT && u->records[c].info != NULL) {
        int already_loaded = (u->session != NULL &&
            u->session->campaign_resource == u->records[c].info->resource &&
            u->session->scenario_index == u->selected);
        if (!already_loaded) {
          uint64_t load_t0 = hal_now_ms();
          ps2_campaign_session_release(u->session);
          u->session = ps2_campaign_session_load(
              &u->records[c], u->selected, u->los_tables, u->session_status,
              sizeof(u->session_status));
          printf("decomp_hal: session load %lu ms\n",
                 (unsigned long)(hal_now_ms() - load_t0));
        }
        if (u->session != NULL && u->session->world != NULL) {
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
          fprintf(stderr, "decomp_hal: scenario load failed: %s\n",
                  u->session_status);
        }
      } else {
        u->status[0] = '\0';
        fprintf(stderr, "decomp_hal: campaign not loaded\n");
      }
      printf("decomp_hal: scenario %d loaded=%d\n", u->selected,
             u->session != NULL);
      return 1;
    }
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
      u->selected = before == DC_SCREEN_CIV_DIALOG ? 4 : 1;
      u->status[0] = '\0';
      return 1;
    case PS2_MENU_CANCEL_SETTINGS:
      u->settings = u->dialog_settings_snapshot;
      ps2_menu_set_dialog_victory(u->settings.victory);
      u->selected = before == DC_SCREEN_CIV_DIALOG ? 4 : 1;
      u->status[0] = '\0';
      return 1;
    case PS2_MENU_SETTING:
      if (u->screen == DC_SCREEN_OPTIONS)
        hal_options_adjust(u, u->selected, 1, 1);
      else if (u->screen == DC_SCREEN_SETTINGS_DIALOG)
        hal_settings_dialog_adjust(u, u->selected, 1);
      else if (u->screen == DC_SCREEN_CIV_DIALOG)
        hal_civ_dialog_adjust(u, u->selected, 1);
      else
        hal_game_settings_adjust(u, u->selected, 1);
      return 1;
    case PS2_MENU_START_GAME:
      hal_start_game_settings(u);
      return 1;
    case PS2_MENU_NOT_PORTED:
      hal_set_status_not_ported(u);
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

static int hal_verify_restart(hal_ui_t *u, int campaign) {
  ps2_campaign_session_t *session = u->session;
  size_t tiles = (size_t)session->world->map.width * session->world->map.height;
  uint8_t *map = malloc(tiles * 2u);
  const int width = session->world->map.width, height = session->world->map.height;
  const int units = session->world->player[1].unit_count;
  const int hp = session->player_civ[1]->masters.entries[83].hitpoints;
  const float resources = session->world->player[1].attr[0];
  const int scenario = session->scenario_index;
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
  if (hal_restart_session(u, &u->session, campaign) != 0) {
    free(map);
    return -1;
  }
  session = u->session;
  ok = session->world->map.width == width && session->world->map.height == height &&
       session->world->player[1].unit_count == units &&
       session->world->player[1].units[0].x == x &&
       session->world->player[1].attr[0] == resources &&
       session->player_civ[1]->masters.entries[83].hitpoints == hp &&
       session->scenario_index == scenario;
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

int dc_decomp_verify_screens(const char *alldata_path, const char *elf_path) {
  hal_ui_t *u = hal_menu_open(alldata_path, elf_path);
  dc_screen_t screen;
  int rc = 0;
  unsigned loads;
  if (u == NULL)
    return -1;
  hal_runtime_error = 0;
  hal_quit_requested = 0;
  if (!u->campaigns_ok) {
    fprintf(stderr, "hal: campaigns not loaded\n");
    rc = -1;
    goto done;
  }
  hal_game_settings_init(u, PS2_RMS_MODE_RANDOM_MAP);
  for (screen = DC_SCREEN_MAIN; screen < DC_SCREEN_COUNT && rc == 0; ++screen) {
    int choice, count = ps2_menu_count(screen);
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
      if (nz < 150000u || (choice > 0 && sum == prev)) {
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
    u->screen = screen;
    u->selected = 0;
    hal_compose(u);
  }
  if (rc == 0 && u->blob_loads != loads) {
    fprintf(stderr, "hal: resources reloaded during navigation\n");
    rc = -1;
  }
  for (int i = 0; i < 2 && rc == 0; ++i) {
    static const dc_screen_t screens[] = {DC_SCREEN_CAM_JOAN, DC_SCREEN_TUTORIAL};
    static const char *const civilizations[] = {"French", "Celts"};
    ps2_campaign_session_t *session;
    uint32_t size = u->resources[GENIE_GRAPHICS_ENTRY].size;
    u->screen = screens[i];
    u->selected = 0;
    if (!hal_menu_input(u, -1, 1, 0) || u->session == NULL ||
        strcmp(u->session->player_civ[1]->info.name, civilizations[i]) != 0 ||
        u->request != DC_REQUEST_PLAY_SCENARIO) {
      fprintf(stderr, "hal: scenario selection did not prepare native session\n");
      rc = -1;
      break;
    }
    session = u->session;
    u->resources[GENIE_GRAPHICS_ENTRY].size = 0;
    hal_menu_input(u, -1, 1, 0);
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
    hal_compose(u);
    if (hal_runtime_error || !hal_menu_input(u, -1, 0, 1) || u->session != NULL) {
      fprintf(stderr, "hal: leaving campaign retained native session\n");
      rc = -1;
      break;
    }
    u->screen = screens[i];
    u->selected = 0;
    u->resources[GENIE_GRAPHICS_ENTRY].size = 0;
    hal_menu_input(u, -1, 1, 0);
    u->resources[GENIE_GRAPHICS_ENTRY].size = size;
    if (u->session != NULL || strstr(u->session_status, "graficos") == NULL) {
      fprintf(stderr, "hal: scenario asset error not surfaced\n");
      rc = -1;
      break;
    }
    hal_menu_input(u, -1, 1, 0);
    if (u->session == NULL) {
      fprintf(stderr, "hal: scenario asset retry failed\n");
      rc = -1;
      break;
    }
    hal_menu_input(u, -1, 0, 1);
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
      if (!hal_menu_input(u, -1, 1, 0) ||
          u->screen != DC_SCREEN_GAME_SETTINGS ||
          u->settings.difficulty != 2) {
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
      if (!hal_menu_input(u, -1, 0, 1) ||
          u->screen != DC_SCREEN_GAME_SETTINGS ||
          u->settings.difficulty != 2) {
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
      u->selected = 4;
      hal_menu_input(u, MENU_RIGHT, 0, 0);
      u->selected = 6;
      hal_menu_input(u, MENU_RIGHT, 0, 0);
      u->selected = 8;
      hal_menu_input(u, MENU_RIGHT, 0, 0);
      u->selected = 14;
      if (!hal_menu_input(u, -1, 1, 0) ||
          u->screen != DC_SCREEN_GAME_SETTINGS ||
          u->settings.difficulty != 3) {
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
      hal_menu_input(u, MENU_RIGHT, 0, 0);
      u->selected = 5;
      hal_menu_input(u, MENU_RIGHT, 0, 0);
      u->selected = 9;
      hal_menu_input(u, MENU_RIGHT, 0, 0);
      if (!hal_menu_input(u, -1, 0, 1) ||
          u->screen != DC_SCREEN_GAME_SETTINGS || u->selected != 4 ||
          u->settings.player_civ != 0 || u->settings.player_color[1] != 1 ||
          u->settings.player_team[1] != 0) {
        fprintf(stderr, "hal: Civilization Setting Back did not restore\n");
        rc = -1;
      }
      u->selected = 4;
      hal_menu_input(u, -1, 1, 0);
      u->selected = 0;
      hal_menu_input(u, MENU_RIGHT, 0, 0);
      u->selected = 1;
      hal_menu_input(u, MENU_RIGHT, 0, 0);
      u->selected = 2;
      hal_menu_input(u, MENU_RIGHT, 0, 0);
      u->selected = 5;
      hal_menu_input(u, MENU_RIGHT, 0, 0);
      u->selected = 9;
      hal_menu_input(u, MENU_RIGHT, 0, 0);
      u->selected = 13;
      if (!hal_menu_input(u, -1, 1, 0) ||
          u->screen != DC_SCREEN_GAME_SETTINGS || u->selected != 4 ||
          u->settings.player_civ != 1 || u->settings.ai_civ != 1 ||
          u->settings.ai_civ_extra[0] != 1 || u->settings.player_color[1] != 2 ||
          u->settings.player_team[1] != 1) {
        fprintf(stderr, "hal: Civilization Setting OK did not apply\n");
        rc = -1;
      }
      u->selected = 8;
      if (!hal_menu_input(u, -1, 1, 0) || u->session == NULL ||
          u->request != DC_REQUEST_PLAY_SCENARIO ||
          u->session->world->map.width != 96 ||
          u->session->world->player_count != 4 ||
          u->session->world->scenario.f1970[0] != 1 ||
          u->session->world->scenario.f1970[1] != 1 ||
          u->session->world->scenario.f1970[2] != 1) {
        fprintf(stderr, "hal: game settings were not applied to RMS session\n");
        rc = -1;
      }
      if (rc == 0) {
        ps2_rms_config_t settings = u->settings;
        u->settings.seed ^= 0xFFFFFFFFu;
        u->settings.player_civ = 2;
        u->settings.map_index = (u->settings.map_index + 1) % ps2_rms_map_count();
        if (hal_verify_restart(u, -1) != 0)
          rc = -1;
        u->settings = settings;
      }
      ps2_campaign_session_release(u->session);
      u->session = NULL;
      u->request = DC_REQUEST_NONE;
    }
  }
  if (rc == 0) {
    dc_options_t saved = hal_options;
    u->screen = DC_SCREEN_OPTIONS;
    u->selected = 0;
    hal_options.sound_volume = DC_OPTIONS_VOLUME_POSITIONS - 1;
    hal_menu_input(u, -1, 1, 0);
    hal_menu_input(u, MENU_LEFT, 0, 0);
    u->selected = 2;
    hal_menu_input(u, -1, 1, 0);
    if (hal_options.sound_volume != 0 || hal_options.stereo == saved.stereo) {
      fprintf(stderr, "hal: options were not applied\n");
      rc = -1;
    }
    hal_options = saved;
  }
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
  printf("decomp_hal: screen=%d focus=%d redraw=%llu ms\n", (int)u->screen,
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
  pvr_wait_ready();
  pvr_scene_begin();
  pvr_list_begin(PVR_LIST_OP_POLY);
  pvr_prim(&hal_hdr, sizeof(hal_hdr));
  emit_hal_quad(0.0f, (float)DC_LIVE_PRESENT_Y, (float)SCREEN_W,
                (float)SCREEN_H, 1.0f, (float)SCREEN_W / TEX_W,
                (float)SCREEN_H / TEX_H);
  pvr_list_finish();
  if (hal_ui != NULL && hal_ui->mouse_attached && hal_cur_ready) {
    pvr_list_begin(PVR_LIST_TR_POLY);
    pvr_prim(&hal_cur_hdr, sizeof(hal_cur_hdr));
    emit_hal_quad((float)(hal_ui->cur_x - hal_cur_hx),
                  (float)(hal_ui->cur_y - hal_cur_hy), 32.0f, 32.0f, 10.0f,
                  1.0f, 1.0f);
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

static void poll_interactive_ui(hal_ui_t *u) {
  int mdx = 0, mdy = 0, dir = -1, dirty = 0;
  uint32_t mpress = 0;
  uint32_t pressed = hal_next_input();
  int back = (pressed & CONT_B) != 0;
  int accept = (pressed & (CONT_A | CONT_START)) != 0;

  if (mouse_poll(&mdx, &mdy, &mpress)) {
    int hovered;
    u->mouse_attached = 1;
    u->cur_x += mdx;
    u->cur_y += mdy;
    u->cur_x = u->cur_x < 0 ? 0 : u->cur_x > 639 ? 639 : u->cur_x;
    u->cur_y = u->cur_y < 0 ? 0 : u->cur_y > 479 ? 479 : u->cur_y;
    if (mpress & MOUSE_RIGHTBUTTON)
      back = 1;
    hovered = ps2_menu_hit(u->screen, u->cur_x, u->cur_y - 16);
    if (hovered >= 0 && hovered != u->selected &&
        (mdx != 0 || mdy != 0 || (mpress & MOUSE_LEFTBUTTON))) {
      u->selected = hovered;
      u->status[0] = '\0';
      dirty = 1;
    }
    if ((mpress & MOUSE_LEFTBUTTON) && hovered >= 0)
      accept = 1;
  }
  if (pressed & CONT_DPAD_UP)
    dir = MENU_UP;
  else if (pressed & CONT_DPAD_DOWN)
    dir = MENU_DOWN;
  else if (pressed & CONT_DPAD_LEFT)
    dir = MENU_LEFT;
  else if (pressed & CONT_DPAD_RIGHT)
    dir = MENU_RIGHT;
  if (hal_menu_input(u, back ? -1 : dir, accept && !back, back))
    dirty = 1;
  if (dirty && !hal_quit_requested)
    show_current_ps2_screen(u);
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

static int dc_wndproc(int hwnd, unsigned int uMsg, unsigned int wParam,
                      long lParam) {
  (void)hwnd;
  (void)wParam;
  (void)lParam;
#ifdef _arch_dreamcast
  if (uMsg == WM_TIMER && hal_tex != NULL) {
    (void)ps2_audio_stream_tick(hal_options.music_volume);
    if (hal_ui != NULL)
      poll_interactive_ui(hal_ui);
    present_pvr_frame();
  }
#else
  (void)uMsg;
#endif
  return 0;
}

static int dc_ui_pretranslate(void *app, MSG *msg) {
  (void)app;
  (void)msg;
  return 1;
}

static void dc_ui_idle(void *app) {
  (void)app; /* This native UI draws on WM_TIMER; no original game is running. */
}

static void *dc_create_ui_app(void) {
  static void *ui_vtable[64];
  void *app = calloc(1, TRIBE_APP_SIZE);
  if (app == NULL) {
    fprintf(stderr, "decomp_hal: cannot allocate native UI adapter\n");
    return NULL;
  }
  ui_vtable[0xA8 / 4] = (void *)dc_ui_pretranslate;
  ui_vtable[0xAC / 4] = (void *)dc_ui_idle;
  *(void ***)app = ui_vtable;
  return app;
}

int dc_decomp_screen(const char *alldata_path, const char *elf_path,
                     dc_screen_t initial_screen) {
#ifndef _arch_dreamcast
  (void)alldata_path;
  (void)elf_path;
  (void)initial_screen;
  return 0;
#else
  static int entered;
  hal_ui_t *u;
  void *app = NULL;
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
    printf("decomp_hal: menu data resident in %llu ms\n",
           (unsigned long long)(timer_ms_gettime64() - t0));
  }
  u = hal_menu_state;
  if (!entered || u->screen != initial_screen) {
    u->screen = initial_screen;
    u->selected = ps2_menu_default_focus(initial_screen);
  }
  entered = 1;
  u->status[0] = '\0';
  u->request = DC_REQUEST_NONE;
  hal_audio_ready = 0;

  if (ps2_audio_open("/cd/DATA.CAT", "/cd/AGE2.ELF") == 0) {
    audio_open = 1;
    hal_audio_ready = 1;
    if (ps2_audio_stream_start(0x3004, hal_options.music_volume) < 0)
      fprintf(stderr, "decomp_hal: original menu BGM unavailable\n");
  } else {
    fprintf(stderr, "decomp_hal: original DATA.CAT unavailable for menu BGM\n");
  }
  if (pvr_init_defaults() != 0) {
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
  hal_frames_pumped = 0;
  hal_max_frames = 0;
  hal_quit_requested = 0;
  hal_runtime_error = 0;

  app = dc_create_ui_app();
  if (app == NULL)
    goto pvr_cleanup;
  RegisterWndProc((void *)dc_wndproc);

  show_current_ps2_screen(u);
  printf("decomp_hal: menu ready in %llu ms\n",
         (unsigned long long)(timer_ms_gettime64() - menu_started));
  printf("decomp_hal: original PS2 menus, screen %d, original event pump\n",
         (int)u->screen);
  if (func_00185230(app) != 0 || hal_runtime_error)
    goto pvr_cleanup;
  printf("decomp_hal: menu loop left at %lu ms\n", (unsigned long)hal_now_ms());
  rc = u->request;

pvr_cleanup:
  if (audio_open)
    ps2_audio_close();
  hal_audio_ready = 0;
  hal_ui = NULL;
  free(app);
  if (hal_cur_tex != NULL) {
    pvr_mem_free(hal_cur_tex);
    hal_cur_tex = NULL;
  }
  if (hal_tex != NULL) {
    pvr_mem_free(hal_tex);
    hal_tex = NULL;
  }
  pvr_shutdown();
  vid_set_mode(DM_640x480, PM_RGB565);
  vid_clear(0, 0, 0);
  return rc;
#endif
}

static int verify_matrix_and_fonts(void) {
  float mat[12] = {0.0f, -1.0f, 0.0f, 0.0f, 1.0f, 0.0f,
                   0.0f, 0.0f,  0.0f, 0.0f, 1.0f, 0.0f};
  float vin[3] = {1.0f, 0.0f, 2.0f};
  float vout[3] = {0.0f, 0.0f, 0.0f};
  static const struct GlyphRange ranges[2] = {{'A', 'Z', 10u, 0u},
                                              {0xFFFFu, 0u, 0u, 0u}};
  int dummy_ctx = 42;

  func_001D8000(vout, mat, vin);
  if (fabsf(vout[0]) > 1e-4f || fabsf(vout[1] - 1.0f) > 1e-4f ||
      fabsf(vout[2] - 2.0f) > 1e-4f)
    return -1;

  func_0021FEC0(&dummy_ctx);
  if (func_0021FED0() != &dummy_ctx)
    return -1;
  D_0047BDE0[0].glyph_table = ranges;
  if (func_0021FF40(0, 'C') != 12 || func_0021FF40(0, '!') != -1)
    return -1;
  return 0;
}

static int verify_zone_units(void) {
  VisibleMap *vm = calloc(1, sizeof(VisibleMap));
  unsigned i;
  int sentinel_a[21], sentinel_b[21];

  if (vm == NULL)
    return -1;
  func_001387C0(vm, 64, 64);
  if (D_50A5A0[0] != vm->m_buffer || D_50A5A0[63] != vm->m_buffer + 63 * 64 ||
      D_50A5A0[64] != NULL) {
    free(vm);
    return -1;
  }
  func_001389F0(vm);
  free(vm);

  for (i = 0; i < 21u; ++i) {
    D_0038FA40[i] = &sentinel_a[i];
    D_0038FAA0[i] = &sentinel_b[i];
  }
  if (func_00137A40(NULL, -5, 0) != &sentinel_a[0] ||
      func_00137A40(NULL, 99, 1) != &sentinel_b[20] ||
      func_00137A40(NULL, 7, 0) != &sentinel_a[7])
    return -1;

#if UINTPTR_MAX == 0xffffffffu
  {
    /* 32-bit ILP32 layout matches PS2 EE: ZoneMap +0x8/+0xC width/height,
     * +0x8E8C row ptrs. */
    uint8_t *zm = calloc(1, 0x8EA0u);
    uint8_t *cells = calloc(3u * 3u, 28u);
    char *rows[3];
    unsigned char slope;
    if (zm == NULL || cells == NULL) {
      free(zm);
      free(cells);
      return -1;
    }
    rows[0] = (char *)(cells + 0 * 3 * 28);
    rows[1] = (char *)(cells + 1 * 3 * 28);
    rows[2] = (char *)(cells + 2 * 3 * 28);
    for (i = 0; i < 9u; ++i)
      cells[i * 28u + 6u] = 1u;
    cells[(0u * 3u + 1u) * 28u + 6u] = 2u; /* North neighbor elevated */
    *(int *)(zm + 0x8) = 3;
    *(int *)(zm + 0xC) = 3;
    *(char ***)(zm + 0x8E8C) = rows;
    slope = func_001CFCD0(zm, 1, 1);
    free(zm);
    free(cells);
    if (slope != 6u)
      return -1;
  }
#endif
  return 0;
}

static int unit_v218_on_hill(void *self) {
  (void)self;
  return 1;
}
static int unit_v218_flat(void *self) {
  (void)self;
  return 0;
}

static int verify_unit_ai_trade_units(void) {
  /* 1. unit_action_build_4c90 & unit_action_build_5940 */
  {
    void *vtbl_hill[220];
    void *vtbl_flat[220];
    uint8_t unit_a[0x60], unit_b[0x60];
    uint8_t proto_raw[0x140] __attribute__((aligned(8)));
    uint8_t *proto = proto_raw + (sizeof(void *) == 8 ? 4 : 0);
    uint8_t u5940[0x10] __attribute__((aligned(8)));
    int16_t entries[4] = {2, 9, 4, 17};
    void *entries_ptr = entries;
    void *proto_ptr = proto;
    short rate = 0, range = 0;

    memset(vtbl_hill, 0, sizeof(vtbl_hill));
    memset(vtbl_flat, 0, sizeof(vtbl_flat));
    memset(unit_a, 0, sizeof(unit_a));
    memset(unit_b, 0, sizeof(unit_b));
    vtbl_hill[218] = (void *)(uintptr_t)unit_v218_on_hill;
    vtbl_flat[218] = (void *)(uintptr_t)unit_v218_flat;

    *(void ***)unit_a = vtbl_hill;
    *(float *)(unit_a + 0x4C) = 2.0f;
    *(float *)(unit_b + 0x4C) = 3.0f;
    if (fabsf(func_274C90(unit_a, unit_b) - 1.25f) > 1e-5f)
      return -1;
    *(void ***)unit_a = vtbl_flat;
    if (fabsf(func_274C90(unit_a, unit_b) - 0.75f) > 1e-5f)
      return -1;
    *(float *)(unit_a + 0x4C) = 3.0f;
    if (fabsf(func_274C90(unit_a, unit_b) - 1.0f) > 1e-5f)
      return -1;

    memset(proto_raw, 0, sizeof(proto_raw));
    memset(u5940, 0, sizeof(u5940));
    proto[0xE8] = 5u;
    *(short *)(proto + 0xEA) = 2;
    memcpy(proto + 0xEC, &entries_ptr, sizeof(entries_ptr));
    *(short *)(proto + 0x11C) = 6;
    memcpy(u5940 + (sizeof(void *) == 8 ? 0x8 : 0x4), &proto_ptr,
           sizeof(proto_ptr));
    func_275940(u5940, &rate, &range);
    if (rate != 17 || range != 6)
      return -1;
  }

  /* 2. tactical_ai_action_waypoints */
  {
    WaypointActionManager *mgr = calloc(1, sizeof(WaypointActionManager));
    Waypoint wp;
    int i;
    if (mgr == NULL)
      return -1;
    mgr->m_field1D0 = -1;
    for (i = 0; i < 5; ++i) {
      memset(&wp, 0, sizeof(wp));
      wp.m_id = (short)(100 + i);
      wp.x = 10.0f + (float)i;
      wp.y = 20.0f + (float)i;
      wp.z = 1.0f;
      func_003074B0(mgr, &wp);
    }
    if (mgr->m_field1B3 != 1 || mgr->m_field1B1 != 0 ||
        fabsf(mgr->m_floatX - 14.0f) > 1e-4f) {
      free(mgr);
      return -1;
    }
    free(mgr);
  }

  /* 3. trade_action_market_ops */
  {
    size_t sz = sizeof(MarketScoring) + sizeof(MarketRouteItem);
    MarketScoring *ms = calloc(1, sz);
    float weights[4] = {1.0f, 3.0f, 0.5f, 0.5f};
    int cmp;
    if (ms == NULL)
      return -1;
    ms->m_bounds[0].min = 10.0f;
    ms->m_bounds[0].max = 20.0f;
    ms->m_bounds[1].min = 10.0f;
    ms->m_bounds[1].max = 20.0f;
    ms->m_count = 2u;
    ms->m_items[0].m_mode = 0u;
    ms->m_items[0].m_res_idx = 0u;
    ms->m_items[0].m_val1 = 20.0f;
    ms->m_items[0].m_val2 = 20.0f;
    ms->m_items[0].m_score4 = 1.0f;
    ms->m_items[1].m_mode = 0u;
    ms->m_items[1].m_res_idx = 1u;
    ms->m_items[1].m_val1 = 10.0f;
    ms->m_items[1].m_val2 = 10.0f;
    ms->m_items[1].m_score4 = 5.0f;
    func_00149450(ms, weights);
    cmp = func_00149600(&ms->m_items[1], &ms->m_items[0]);
    if (!(ms->m_items[1].m_total_score > ms->m_items[0].m_total_score) ||
        cmp != -1) {
      free(ms);
      return -1;
    }
    free(ms);
  }
  return 0;
}

static int verify_slp_and_input(dc_decomp_stats_t *st) {
  SlpHeader hdr;
  SlpFrameHeader fh;
  SlpSubImageEntry ent;
  unsigned int row_offs[2] = {0u, 6u};
  static const unsigned char cmd_bytes[12] = {
      0x10u, 7u, 8u, 9u, 10u, 0x0Fu, 0x10u, 7u, 8u, 9u, 10u, 0x0Fu};
  static const unsigned short outlines[4] = {2u, 2u, 2u, 2u};
  unsigned char slp_out[16];
  SlpRasterContext rctx;
  POINT pt;

  if (dc_verify_abi_bridge() != 0)
    return -1;
  st->abi_ok = 1;

  memset(&hdr, 0, sizeof(hdr));
  memcpy(hdr.version, "2.0N", 4u);
  hdr.num_frames = 1;
  if (slp_validate_header(&hdr) != 1)
    return -1;
  hdr.num_frames = 0;
  if (slp_validate_header(&hdr) != 0)
    return -1;

  memset(&fh, 0, sizeof(fh));
  fh.width = 8;
  fh.height = 2;
  if (slp_validate_frame_bounds(&fh, 64, 64) != 1 ||
      slp_validate_frame_bounds(&fh, 4, 64) != 0)
    return -1;

  memset(&ent, 0, sizeof(ent));
  ent.offset = 100u;
  slp_relocate_subimage_offsets(&ent, 1, 0x1000u);
  if (ent.offset != 100u)
    return -1;
  ent.flags = 1u;
  slp_relocate_subimage_offsets(&ent, 1, 0x1000u);
  if (ent.offset != 0x1064u || ent.size != 0x106Cu)
    return -1;

  slp_relocate_row_edges(row_offs, 2, 0u);
  memset(slp_out, 0, sizeof(slp_out));
  memset(&rctx, 0, sizeof(rctx));
  rctx.dest_buffer = slp_out;
  rctx.dest_stride = 8;
  rctx.dest_width = 8;
  rctx.dest_height = 2;
  if (slp_rasterize_frame(cmd_bytes, sizeof(cmd_bytes), row_offs, outlines, 8,
                          2, &rctx) != 0)
    return -1;
  if (slp_out[2] != 7u || slp_out[5] != 10u || slp_out[10] != 7u ||
      slp_out[13] != 10u)
    return -1;
  st->slp_ok = 1;

  Mouse_SetAbsolutePosition(100, 120, 0);
  pt.x = 0;
  pt.y = 0;
  if (func_00225580(&pt) != 1 || pt.x != 100 || pt.y != 120)
    return -1;

  Mouse_SetMode(MOUSE_MODE_RELATIVE);
  /* A connected Maple mouse supplies a fresh snapshot on every read. */
  hal_mock_mouse_pending = 2;
  hal_msg_count = 0;
  if (func_0036D700() != 1 || g_cursor_x != 112 || g_cursor_y != 112 ||
      hal_msg_count < 1 || hal_mock_mouse_pending != 1)
    return -1;
  if (func_0036D700() != 1 || g_cursor_x != 124 || g_cursor_y != 104 ||
      hal_mock_mouse_pending != 0 || hal_msg_count != 3 ||
      g_mock_mouse_buttons != MK_LBUTTON)
    return -1;

  hal_mock_kbd_pending = 1;
  if (func_0036E5E0() != 1 || func_0036E010(0x04) != 'A' ||
      g_key_pressed_state['A'] != 0x80u)
    return -1;
  hal_mock_kbd_pending = 0;
  if (func_0036E5E0() != 0 || g_key_pressed_state['A'] != 0u)
    return -1;

  hal_quit_requested = 0;
  Mouse_SetAbsolutePosition(320, 240, 0);
  st->input_ok = 1;
  return 0;
}

static void hal_release_menu_gfx(hal_ui_t *u) {
  int i;
  for (i = 0; i < HAL_MAX_BLOBS; ++i) {
    free(u->blobs[i].data);
    memset(&u->blobs[i], 0, sizeof(u->blobs[i]));
  }
  free(u->bg);
  u->bg = NULL;
  free(u->fb16);
  u->fb16 = NULL;
  free(u->slp_recs);
  u->slp_recs = NULL;
  u->slp_count = 0;
  free(u->bina_recs);
  u->bina_recs = NULL;
  u->bina_count = 0;
  ps2_campaign_release_staging();
}

int dc_decomp_play_scenario(const char *alldata_path, const char *elf_path) {
#ifndef _arch_dreamcast
  (void)alldata_path;
  (void)elf_path;
  return -1;
#else
  hal_ui_t *u = hal_menu_state;
  ps2_campaign_session_t *session;
  int rc, campaign;

  if (u == NULL || u->session == NULL)
    return -1;

  /* The live renderer needs the menu's RAM budget. Keep the loaded session,
   * then drop menu-only buffers before it creates its world and PVR texture. */
  session = u->session;
  campaign = session->campaign_resource == 0 ? -1
                                              : hal_campaign_record(u, u->screen);
  if (session->campaign_resource != 0 && campaign < 0) {
    fprintf(stderr, "decomp_hal: campaign record missing for resource %u\n",
            (unsigned)session->campaign_resource);
    return -1;
  }
  u->session = NULL;
  hal_release_menu_gfx(u);
  for (;;) {
    rc = dc_live_play_run(session, alldata_path, elf_path);
    if (rc != 2)
      break;
    if (hal_restart_session(u, &session, campaign) != 0) {
      rc = -1;
      break;
    }
  }
  if (rc == 1) {
    if (campaign >= 0) {
      ps2_campaign_progress_t saved_progress = {0};
      int i;
      ps2_func_342C30(&u->records[campaign]);
      hal_saved_unlocked[campaign] = u->records[campaign].unlocked;
      memcpy(hal_saved_status[campaign], u->records[campaign].status,
             sizeof(hal_saved_status[campaign]));
      for (i = 0; i < PS2_CAMPAIGN_COUNT; ++i) {
        saved_progress.unlocked[i] = (uint8_t)hal_saved_unlocked[i];
        memcpy(saved_progress.status[i], hal_saved_status[i],
               sizeof(saved_progress.status[i]));
      }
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

int dc_decomp_run(const char *alldata_path, unsigned max_frames,
                  dc_decomp_stats_t *out_stats) {
  FILE *f = NULL;
  DrsResourceRecord *bina_recs = NULL, *slp_recs = NULL;
  unsigned bina_cnt = 0, slp_cnt = 0, i;
  uint16_t *fb16 = NULL;
  HudLayoutConfig layout;
  HudCommandState cmd_state;
  HudPlayerData pdata;
  HudFormattedStrings fstr;
  HudPaletteTheme theme;
  uint8_t *hud_8bit = NULL;
  RenderPaletteColor pal_rgba[256];
  unsigned short lut565[256];
  const DrsResourceRecord *pal_rec;
  uint8_t *pal_buf = NULL;
  void *app = NULL;
  dc_decomp_stats_t st;
  int rc = -1;

  memset(&st, 0, sizeof(st));
  hal_frames_pumped = 0;
  hal_max_frames = max_frames;
  hal_quit_requested = 0;
  hal_runtime_error = 0;
#ifdef _arch_dreamcast
  hal_ui = NULL;
#endif

  if (alldata_path == NULL)
    return -1;
  if (open_archive1(alldata_path, &f, &bina_recs, &bina_cnt, &slp_recs,
                    &slp_cnt) != 0)
    return -1;
  st.drs_valid = 1;

  fb16 = calloc((size_t)TEX_W * SCREEN_H, sizeof(uint16_t));
  if (fb16 == NULL)
    goto cleanup;
  if (blit_ps2_screen(f, bina_recs, bina_cnt, slp_recs, slp_cnt, 50100u, 50532u,
                      fb16, TEX_W) != 0)
    goto cleanup;

  pal_rec = drs_find_resource(bina_recs, bina_cnt, 50532u);
  if (pal_rec == NULL)
    goto cleanup;
  pal_buf = calloc(pal_rec->size + 1u, 1u);
  if (pal_buf == NULL ||
      load_via_resfile(f, pal_rec, pal_buf, pal_rec->size) != 0 ||
      parse_jasc_pal(pal_buf, pal_rec->size, pal_rgba) != 0)
    goto cleanup;
  render_palette_to_rgb565(pal_rgba, lut565, 256);
  st.resources_loaded = 1;

  if (hud_layout_init(&layout, HUD_PRESET_PS2_640x448, SCREEN_W, SCREEN_H) !=
          0 ||
      hud_command_bar_init(&cmd_state) != 0)
    goto cleanup;
  cmd_state.selected_unit.max_hp = 45;
  cmd_state.selected_unit.current_hp = 45;

  pdata.wood = 200;
  pdata.food = 200;
  pdata.gold = 100;
  pdata.stone = 200;
  pdata.current_pop = 4;
  pdata.max_pop = 5;
  pdata.age = HUD_AGE_DARK;
  if (hud_resource_format_strings(&pdata, &fstr) != 0)
    goto cleanup;
  snprintf(st.age_str, sizeof(st.age_str), "%s", fstr.age_str);
  snprintf(st.pop_str, sizeof(st.pop_str), "%s", fstr.pop_str);

  hud_8bit = malloc(SCREEN_W * SCREEN_H);
  if (hud_8bit == NULL)
    goto cleanup;
  memset(hud_8bit, 255, SCREEN_W * SCREEN_H);
  memset(&theme, 0, sizeof(theme));
  theme.border_light = 250;
  theme.border_dark = 1;
  theme.fill_normal = 130;
  theme.hp_green = 50;
  theme.hp_yellow = 67;
  theme.hp_red = 35;

  {
    HudDrawSurface hsurf = {hud_8bit, SCREEN_W, SCREEN_H, SCREEN_W};
    RenderSurface8 s8 = {hud_8bit, SCREEN_W, SCREEN_H, SCREEN_W};
    RenderSurface16 s16 = {fb16, SCREEN_W, SCREEN_H,
                           (int)(TEX_W * sizeof(uint16_t))};
    RenderSpriteClip clip;
    int hp_pct = 0, hp_cls = 0;

    hud_render_fill_rect(&hsurf, &layout.resource_bar.bar_rect, 129);
    hud_render_outline_rect(&hsurf, &layout.resource_bar.bar_rect, 250);
    hud_unit_calc_hp_ratio(&cmd_state.selected_unit, &hp_pct, &hp_cls);
    hud_render_hp_bar(&hsurf, &layout.command_panel.hp_bar_rect, hp_pct, hp_cls,
                      &theme);
    render_clip_sprite(0, 0, SCREEN_W, SCREEN_H, &layout.resource_bar.bar_rect,
                       &clip);
    render_blit_8_to_16(&s8, &s16, 0, 0, lut565, 255, NULL);
    st.hud_rendered = 1;
  }

  for (i = 0; i < (unsigned)SCREEN_H; ++i) {
    unsigned x;
    for (x = 0; x < (unsigned)SCREEN_W; ++x)
      if (fb16[i * TEX_W + x] != 0)
        ++st.nonzero_pixels;
  }

  if (verify_matrix_and_fonts() != 0)
    goto cleanup;
  st.math_ok = 1;
  st.font_ok = 1;

  if (verify_zone_units() != 0)
    goto cleanup;
  st.zone_ok = 1;

  if (verify_unit_ai_trade_units() != 0)
    goto cleanup;
  st.unit_ok = 1;
  st.ai_ok = 1;
  st.trade_ok = 1;

  if (verify_slp_and_input(&st) != 0)
    goto cleanup;
  st.units_linked = AOE2DC_DECOMP_UNIT_COUNT;

  app = dc_create_ui_app();
  if (app == NULL)
    goto cleanup;
  RegisterWndProc((void *)dc_wndproc);
  if (func_00185230(app) != 0 || hal_runtime_error)
    goto cleanup;
  st.frames_pumped = hal_frames_pumped;
  rc = 0;

cleanup:
  free(app);
  free(hud_8bit);
  free(pal_buf);
  free(fb16);
  free(slp_recs);
  free(bina_recs);
  if (f != NULL)
    fclose(f);
  if (out_stats != NULL)
    *out_stats = st;
  return rc;
}
