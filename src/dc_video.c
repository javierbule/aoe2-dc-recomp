#include "dc_video.h"

#include <stdio.h>
#ifdef _arch_dreamcast
#include <dc/pvr.h>
#include <dc/video.h>
#endif

static int video_mode, video_x, video_y;

int dc_video_allowed(int mode, int vga) {
    return mode == DC_VIDEO_NORMAL || mode == DC_VIDEO_FULL ||
           (!vga && (mode == DC_VIDEO_SHARP || mode == DC_VIDEO_PAL));
}

int dc_video_usable(int mode, int vga) {
    return dc_video_allowed(mode, vga) ? mode : DC_VIDEO_NORMAL;
}

int dc_video_step(int mode, int step, int vga) {
    mode = dc_video_usable(mode, vga);
    do
        mode = (mode + (step < 0 ? DC_VIDEO_COUNT - 1 : 1)) % DC_VIDEO_COUNT;
    while(!dc_video_allowed(mode, vga));
    return mode;
}

int dc_video_lines(int mode) {
    return mode == DC_VIDEO_PAL ? DC_VIDEO_PAL_LINES : 480;
}

const char *dc_video_text(int text, int language) {
    /* EN, FR, GR, IT, SP, as ps2_ui_language(). */
    static const char *const texts[DC_VIDEO_TEXT_MODES + DC_VIDEO_COUNT][5] = {
        {"Resolution", "R\351solution", "Aufl\366sung", "Risoluzione", "Resoluci\363n"},
        {"How the picture goes to the television. The map seen is always the same.",
         "Mani\350re d'envoyer l'image au t\351l\351viseur. La partie visible de la carte ne change pas.",
         "Wie das Bild zum Fernseher geht. Der sichtbare Teil der Karte bleibt gleich.",
         "Come l'immagine arriva al televisore. La parte visibile della mappa non cambia.",
         "C\363mo sale la imagen por la tele. Se ve siempre el mismo trozo de mapa."},
        {"%s\n\nKeep this picture?\n\nIt goes back in %d s.",
         "%s\n\nGarder cette image ?\n\nRetour dans %d s.",
         "%s\n\nDieses Bild behalten?\n\nZur\374ck in %d s.",
         "%s\n\nTenere questa immagine?\n\nRitorno tra %d s.",
         "%s\n\n\277Conservar esta imagen?\n\nVuelve en %d s."},
        {"Normal", "Normale", "Normal", "Normale", "Normal"},
        {"Full screen", "Plein \351cran", "Vollbild", "Schermo intero", "Pantalla completa"},
        {"Sharp", "Nette", "Scharf", "Nitida", "N\355tida"},
        {"PAL", "PAL", "PAL", "PAL", "PAL"}};
    if(text < 0 || text >= DC_VIDEO_TEXT_MODES + DC_VIDEO_COUNT)
        return "";
    return texts[text][language < 0 || language > 4 ? 0 : language];
}

const char *dc_video_size(int mode, int vga) {
    return mode == DC_VIDEO_PAL ? "640x512i 50 Hz" : vga ? "640x480p 60 Hz" : "640x480i 60 Hz";
}

void dc_video_ask_open(dc_video_ask_t *ask, int before, uint32_t now_ms) {
    ask->active = 1;
    ask->before = before;
    ask->selected = 1; /* a button pressed blindly does not keep it */
    ask->started = now_ms;
}

int dc_video_ask_left(const dc_video_ask_t *ask, uint32_t now_ms) {
    const uint32_t passed = now_ms - ask->started;
    return passed >= DC_VIDEO_ASK_MS ? 0 : (int)((DC_VIDEO_ASK_MS - passed + 999u) / 1000u);
}

int dc_video_mode(void) { return video_mode; }

#ifdef _arch_dreamcast
int dc_video_vga(void) { return vid_check_cable() == CT_VGA; }

static void video_place(void) {
    int x = vid_mode->bitmapx + video_x;
    int y = vid_mode->bitmapy + ((vid_mode->flags & VID_INTERLACE) ? video_y / 2 : video_y);
    x = x < 0 ? 0 : x;
    y = y < 0 ? 0 : y;
    PVR_SET(PVR_BITMAP_X, (uint32_t)x);
    PVR_SET(PVR_BITMAP_Y, (uint32_t)(y + ((vid_mode->flags & VID_PAL) ? 1 : 0)) << 16 | (uint32_t)y);
}

static void video_output(void) {
    if(video_mode == DC_VIDEO_PAL) {
        /* DM_640x480_PAL_IL with 256 lines in each field, centred in the same
         * place, and the interrupt after the last of them. */
        vid_mode_t mode = vid_builtin[DM_640x480_PAL_IL];
        mode.height = DC_VIDEO_PAL_LINES;
        mode.bitmapy -= (DC_VIDEO_PAL_LINES - 480) / 4;
        mode.scanint2 = 300;
        mode.pm = PM_RGB565;
        mode.cable_type = vid_check_cable();
        mode.fb_size = DC_VIDEO_WIDTH * DC_VIDEO_PAL_LINES * 2u;
        vid_set_mode_ex(&mode);
    } else
        vid_set_mode(DM_640x480, PM_RGB565);
    video_place();
}

/* pvr_init writes 1025 (a little of the next line) in an interlaced mode. */
static void video_filter(void) {
    const uint32_t scale = !(vid_mode->flags & VID_INTERLACE) || video_mode == DC_VIDEO_SHARP
                               ? 1024u : 1025u;
    PVR_SET(PVR_SCALER_CFG, (PVR_GET(PVR_SCALER_CFG) & ~PVR_SCALER_CFG_VSCALE_FACTOR) | scale);
}

static int video_pvr_ready(void) {
    pvr_stats_t stats;
    return pvr_get_stats(&stats) == 0;
}

int dc_video_set(int mode) {
    const int before = video_mode;
    if(mode < 0 || mode >= DC_VIDEO_COUNT)
        return -1;
    video_mode = dc_video_usable(mode, dc_video_vga());
    if(video_mode == before || vid_mode == NULL)
        return 0;
    const int running = video_pvr_ready();
    uint32_t shown = 0;
    if(running) {
        pvr_wait_render_done();
        vid_waitvbl(); /* the frame that was ready is on the screen */
        shown = PVR_GET(PVR_FB_ADDR);
    }
    if(dc_video_lines(video_mode) != dc_video_lines(before)) {
        video_output();
        if(running)
            vid_set_start(shown);
    }
    if(running)
        video_filter();
    printf("video: mode %d, %ux%u, cable %d\n", video_mode, vid_mode->width, vid_mode->height,
           vid_mode->cable_type);
    return 0;
}

void dc_video_position(int x, int y) {
    video_x = x;
    video_y = y;
    if(vid_mode != NULL)
        video_place();
}

void dc_video_start(void) {
    video_mode = dc_video_usable(video_mode, dc_video_vga());
    video_output();
    vid_clear(0, 0, 0);
}

int dc_video_pvr_init(void) {
    const uint16_t lines = vid_mode->height;
    int rc;
    if(vid_mode->cable_type != CT_VGA)
        vid_mode->height = DC_VIDEO_PAL_LINES; /* pvr_init only sizes the frames with it */
    rc = pvr_init_defaults();
    vid_mode->height = lines;
    if(rc == 0)
        video_filter();
    return rc;
}

void dc_video_backdrop(void) {
    static const float at[4][2] = {{0.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}};
    pvr_poly_cxt_t context;
    pvr_poly_hdr_t header;
    pvr_vertex_t v = {0};
    if(video_mode != DC_VIDEO_PAL)
        return;
    pvr_poly_cxt_col(&context, PVR_LIST_OP_POLY);
    pvr_poly_compile(&header, &context);
    pvr_prim(&header, sizeof header);
    v.argb = 0xFF000000u;
    v.z = 0.5f; /* the pictures are at 1 */
    for(int i = 0; i < 4; ++i) {
        v.flags = i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
        v.x = at[i][0] * DC_VIDEO_WIDTH;
        v.y = at[i][1] * DC_VIDEO_PAL_LINES;
        pvr_prim(&v, sizeof v);
    }
}

void dc_video_smooth(void *header, int smooth) {
    pvr_poly_hdr_t *h = header;
    h->mode2 = (h->mode2 & ~PVR_TA_PM2_FILTER) |
               (smooth ? PVR_FILTER_BILINEAR : PVR_FILTER_NONE) << 13;
}
#else
/* On a computer there is no output: only which mode is chosen. */
int dc_video_vga(void) { return 0; }

int dc_video_set(int mode) {
    if(mode < 0 || mode >= DC_VIDEO_COUNT)
        return -1;
    video_mode = dc_video_usable(mode, dc_video_vga());
    return 0;
}

void dc_video_position(int x, int y) {
    video_x = x;
    video_y = y;
}

void dc_video_start(void) {}
int dc_video_pvr_init(void) { return 0; }
#endif
