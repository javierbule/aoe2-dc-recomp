#ifndef AOE2DC_PS2_UI_H
#define AOE2DC_PS2_UI_H

#include <stddef.h>
#include <stdint.h>

/* Read-only data of the PS2 executable (SLES-50282) used by the original
 * menus: string table, bitmap fonts and screen layout tables. */

/* Loads ELF vaddr 0x38CEE0..0x4CB000 once, including the original LOS
 * region adjacent to the UI data; returns 0 on success. */
int ps2_ui_load(const char *elf_path);
void ps2_ui_unload(void);
int ps2_ui_loaded(void);

/* Bytes at a PS2 virtual address, or NULL outside the loaded range. */
const uint8_t *ps2_ui_ptr(uint32_t vaddr, size_t len);

/* func_00225660: sorted u16 id table at 0x47BF80 with string pointers at
 * 0x47E7C0. Missing ids yield "" like the original's empty buffer. */
const char *ps2_ui_string(unsigned id);

/* Panel font number (create_text/create_button) to FontEntry index in
 * D_0047BDE0, through func_00185810's handle map and the table at 0x3A9EE8. */
int ps2_ui_font_entry(int font_num);
int ps2_ui_font_height(int font_num);
int ps2_ui_text_width(int font_num, const char *text);

typedef struct {
    uint16_t *pixels; /* RGB565 */
    int stride;       /* in pixels */
    int width;
    int height;
} ps2_surface_t;

/* Draws one line at (x, y) with func_00222E40's advance (w + xadv - overlap)
 * and per-glyph y offset. Glyph value 1 is fg, 3 is shade and 2 blends both;
 * the GS CLUT that the PS2 uploads for 2 and 3 is not traced. */
void ps2_ui_draw_text(ps2_surface_t *surface, int font_num, int x, int y,
                      const char *text, uint16_t fg, uint16_t shade);

enum { PS2_ALIGN_LEFT = 0, PS2_ALIGN_CENTER = 1 };
/* Text panel: horizontal alignment, optional bottom alignment and word wrap.
 * Returns the number of lines drawn. */
int ps2_ui_draw_text_box(ps2_surface_t *surface, int font_num, int x, int y,
                         int w, int h, const char *text, int align, int bottom,
                         int wrap, uint16_t fg, uint16_t shade);

/* True when a wrapped text fits the box without clipping its last line. */
int ps2_ui_text_box_fits(int font_num, int w, int h, const char *text);

/* Campaign scenario flag rects {x,y,w,h, label x,y,w,h} from the tables at
 * 0x484D20 (+192 per campaign 1..4) and 0x485020 (Learning Campaign). */
int ps2_ui_flag_rect(int campaign_number, int index, int out[8]);
int ps2_ui_flag_capacity(int campaign_number);

#endif
