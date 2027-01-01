#ifndef AOE2DC_DC_VIDEO_H
#define AOE2DC_DC_VIDEO_H

#include <stdint.h>

/* The picture is always composed in 640x448 and every mode is 640 wide: they
 * change how it goes to the television, never what is seen of the map. */
typedef enum {
    DC_VIDEO_NORMAL, /* 640x480 at 60 Hz, the picture at its own size */
    DC_VIDEO_FULL,   /* the same, with the picture over the 480 lines */
    DC_VIDEO_SHARP,  /* normal without the filter against flicker; not in VGA */
    DC_VIDEO_PAL,    /* 640x512 at 50 Hz, as the PlayStation 2 (221110); not in VGA */
    DC_VIDEO_COUNT
} dc_video_mode_t;

enum { DC_VIDEO_WIDTH = 640, DC_VIDEO_PAL_LINES = 512, DC_VIDEO_ASK_MS = 10000 };

enum { DC_VIDEO_TEXT_LABEL, DC_VIDEO_TEXT_HELP, DC_VIDEO_TEXT_ASK, DC_VIDEO_TEXT_MODES };

/* vga: the cable. An unknown or unsuitable mode is the normal one. */
int dc_video_allowed(int mode, int vga);
int dc_video_usable(int mode, int vga);
/* The next (step 1) or the previous (-1) one for the cable, going round. */
int dc_video_step(int mode, int step, int vga);
int dc_video_lines(int mode);
/* DC_VIDEO_TEXT_...; the names are from DC_VIDEO_TEXT_MODES on, the
 * question takes the size and the seconds. Latin-1. */
const char *dc_video_text(int text, int language);

/* Its lines and frequency with that cable. */
const char *dc_video_size(int mode, int vga);

/* "Keep this picture?", which goes back by itself. */
typedef struct {
    int active, before, selected; /* 0 yes, 1 no */
    uint32_t started;
} dc_video_ask_t;
void dc_video_ask_open(dc_video_ask_t *ask, int before, uint32_t now_ms);
/* Seconds left, 0 when the time is over. */
int dc_video_ask_left(const dc_video_ask_t *ask, uint32_t now_ms);

int dc_video_vga(void);
int dc_video_mode(void); /* the one in use */
/* Changes it at once, also with the PVR running; 0, or -1 if it is not one. */
int dc_video_set(int mode);
/* Moves the picture, -32..32 (223FD0). */
void dc_video_position(int x, int y);
/* Instead of vid_set_mode and vid_clear: the output in use, black. */
void dc_video_start(void);
/* Instead of pvr_init_defaults: the frames have room for any mode, so that
 * changing it neither allocates nor frees. */
int dc_video_pvr_init(void);
/* In the opaque list, before the picture: black over the 512 lines. The background
 * of the PVR was only seen to clear 480 in Flycast. */
void dc_video_backdrop(void);
/* The filter in the header of a texture (pvr_poly_hdr_t): bilinear or
 * none. Needed wherever the picture changes size, the normal mode in 16:9 too:
 * without it the shrunken letters lose lines. */
void dc_video_smooth(void *header, int smooth);

#endif
