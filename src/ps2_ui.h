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

enum { PS2_LANGUAGE_COUNT = 5, PS2_LANGUAGE_ROWS = 6 };
/* Bootstrap 148C50/149510 labels, kept in their original single-byte encoding.
 * The engine/layout/font image remains English; only string lookup changes.
 * Failed loads preserve the previous language. Returned strings are borrowed
 * until a successful switch or unload. */
int ps2_ui_load_language_menu(const char *boot_elf);
const char *ps2_ui_language_label(int language, int row);
/* Bootstrap ID 60000 is Start Game, not the engine's unrelated ID 60000. */
const char *ps2_ui_title_label(void);
const char *ps2_ui_language_code(int language);
int ps2_ui_language(void);
int ps2_ui_select_language(const char *directory, int language);

/* Bytes at a PS2 virtual address, or NULL outside the loaded range. */
const uint8_t *ps2_ui_ptr(uint32_t vaddr, size_t len);

/* 33ACE0/33A9A0 keyboard data: page 0 lower case, 1 upper case, 2 symbols.
 * accent is zero normally or the original letter's byte for its accent page.
 * Returns the native key code (zero for a blank cell), -1 on invalid data. */
int ps2_ui_keyboard_key(int page, unsigned accent, int column, int row);
/* Original raw resource index selected by 33C670/33C6A0/33C6D0/33C710. */
int ps2_ui_keyboard_resource(int page, unsigned accent);

/* func_00225660: sorted u16 id table at 0x47BF80 with string pointers at
 * 0x47E7C0. Missing ids yield "" like the original's empty buffer. */
const char *ps2_ui_string(unsigned id);

/* Panel font number (create_text/create_button) to FontEntry index in
 * D_0047BDE0, through func_00185810's handle map and the table at 0x3A9EE8. */
int ps2_ui_font_entry(int font_num);
int ps2_ui_font_height(int font_num);
int ps2_ui_font_width(int font_num);
int ps2_ui_text_width(int font_num, const char *text);

typedef struct {
    uint16_t *pixels; /* RGB565 */
    int stride;       /* in pixels */
    int width;
    int height;
} ps2_surface_t;

/* Draws one line at (x, y) with func_00222E40's advance (w + xadv - overlap)
 * and per-glyph y offset. Glyph value 1 is fg, 3 is shade and 2 blends both;
 * this legacy two-colour path does not emulate GS CLUT modulation. */
void ps2_ui_draw_text(ps2_surface_t *surface, int font_num, int x, int y,
                      const char *text, uint16_t fg, uint16_t shade);

/* 225820's zero-RGB mode selects the original black CLUT, including its
 * transparent outline and 96/128 edge coverage, instead of a black shade. */
void ps2_ui_draw_black_text(ps2_surface_t *surface, int font_num, int x, int y,
                            const char *text);

/* 223190 text record +0x2C: 1 centres, 2 right-aligns inside the box width. */
enum { PS2_ALIGN_LEFT = 0, PS2_ALIGN_CENTER = 1, PS2_ALIGN_RIGHT = 2 };
/* Text panel: horizontal alignment, optional bottom alignment and word wrap.
 * Returns the number of lines drawn. */
int ps2_ui_draw_text_box(ps2_surface_t *surface, int font_num, int x, int y,
                         int w, int h, const char *text, int align, int bottom,
                         int wrap, uint16_t fg, uint16_t shade);
int ps2_ui_draw_black_text_box(ps2_surface_t *surface, int font_num, int x, int y,
                               int w, int h, const char *text, int align,
                               int bottom, int wrap);
/* 225820/225BE0 BGR modulation with the original CLUT; top aligned, no wrap. */
int ps2_ui_draw_native_text_box(ps2_surface_t *surface, int font_num, int x, int y,
                                int w, int h, const char *text, int align,
                                uint32_t color);
int ps2_ui_draw_native_wrapped_text_box(ps2_surface_t *surface, int font_num,
                                        int x, int y, int w, int h,
                                        const char *text, int align,
                                        uint32_t color);

/* True when a wrapped text fits the box without clipping its last line. */
int ps2_ui_text_box_fits(int font_num, int w, int h, const char *text);

/* Campaign scenario flag rects {x,y,w,h, label x,y,w,h} from the tables at
 * 0x484D20 (+192 per campaign 1..4) and 0x485020 (Learning Campaign). */
int ps2_ui_flag_rect(int campaign_number, int index, int out[8]);
int ps2_ui_flag_capacity(int campaign_number);

#endif
