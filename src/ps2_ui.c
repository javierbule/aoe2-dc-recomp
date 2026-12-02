#include "ps2_ui.h"
#include "disc_read.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define UI_BASE 0x38CEE0u
#define UI_END 0x4CB000u

#define STRING_IDS 0x47BF80u
#define STRING_PTRS 0x47E7C0u
#define STRING_COUNT 0x1419u /* func_00225660 searches [0, 0x1418] */
#define FONT_ENTRIES 0x47BDE0u
#define FONT_HANDLES 0x3A9EE8u
#define FLAG_TABLE 0x484D20u
#define FLAG_TABLE_TUTORIAL 0x485020u

static uint8_t *ui_data;

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint16_t rd16(const uint8_t *p) {
    return (uint16_t)(p[0] | (p[1] << 8));
}

int ps2_ui_loaded(void) {
    return ui_data != NULL;
}

int ps2_ui_load(const char *elf_path) {
    uint8_t ehdr[52], phdr[32];
    FILE *f;
    uint32_t phoff, offset, vaddr, filesz;
    uint8_t *data;

    if(ui_data != NULL)
        return 0;
    f = fopen(elf_path, "rb");
    if(f == NULL)
        return -1;
    if(setvbuf(f, NULL, _IONBF, 0) != 0)
        goto fail;
    if(fread(ehdr, 1, sizeof(ehdr), f) != sizeof(ehdr) || memcmp(ehdr, "\177ELF", 4) != 0)
        goto fail;
    phoff = rd32(ehdr + 0x1C);
    if(fseek(f, (long)phoff, SEEK_SET) != 0 || fread(phdr, 1, sizeof(phdr), f) != sizeof(phdr))
        goto fail;
    offset = rd32(phdr + 4);
    vaddr = rd32(phdr + 8);
    filesz = rd32(phdr + 16);
    if(rd32(phdr) != 1u || vaddr > UI_BASE || UI_END - vaddr > filesz)
        goto fail;
    data = malloc(UI_END - UI_BASE);
    if(data == NULL)
        goto fail;
    if(disc_read_exact(f, offset + (UI_BASE - vaddr), data, UI_END - UI_BASE) != 0) {
        free(data);
        goto fail;
    }
    fclose(f);
    ui_data = data;
    return 0;
fail:
    fclose(f);
    return -1;
}

void ps2_ui_unload(void) {
    free(ui_data);
    ui_data = NULL;
}

const uint8_t *ps2_ui_ptr(uint32_t vaddr, size_t len) {
    if(ui_data == NULL || vaddr < UI_BASE || vaddr >= UI_END || len > UI_END - vaddr)
        return NULL;
    return ui_data + (vaddr - UI_BASE);
}

static const char *c_string(uint32_t vaddr) {
    const uint8_t *p = ps2_ui_ptr(vaddr, 1);
    size_t room;
    if(p == NULL)
        return "";
    room = UI_END - vaddr;
    return memchr(p, 0, room) != NULL ? (const char *)p : "";
}

const char *ps2_ui_string(unsigned id) {
    const uint8_t *ids = ps2_ui_ptr(STRING_IDS, STRING_COUNT * 2u);
    const uint8_t *ptrs = ps2_ui_ptr(STRING_PTRS, STRING_COUNT * 4u);
    int lo = 0, hi = (int)STRING_COUNT - 1;
    if(ids == NULL || ptrs == NULL)
        return "";
    while(lo <= hi) {
        int mid = (lo + hi) >> 1;
        unsigned v = rd16(ids + mid * 2);
        if(v < id)
            lo = mid + 1;
        else if(v > id)
            hi = mid - 1;
        else
            return c_string(rd32(ptrs + mid * 4));
    }
    return "";
}

typedef struct {
    uint32_t glyph_table, glyph_data, metrics, offsets;
    int w, h, overlap;
} font_t;

int ps2_ui_font_entry(int font_num) {
    /* func_00185810 jump table 0x491A00: panel font number -> font handle. */
    static const int handle_of_num[6] = {1, 2, 0, 5, 4, 3};
    const uint8_t *rec;
    if(font_num < 0 || font_num > 5)
        font_num = 0;
    rec = ps2_ui_ptr(FONT_HANDLES + 12u * (uint32_t)handle_of_num[font_num], 12);
    return rec != NULL ? (int)rd32(rec) : -1;
}

static int get_font(int font_num, font_t *out) {
    int entry = ps2_ui_font_entry(font_num);
    const uint8_t *e;
    if(entry < 4 || entry > 8) /* entries 0..3 are Shift-JIS */
        return -1;
    e = ps2_ui_ptr(FONT_ENTRIES + 32u * (uint32_t)entry, 32);
    if(e == NULL)
        return -1;
    out->glyph_table = rd32(e + 8);
    out->glyph_data = rd32(e + 0xC);
    out->w = e[0x10];
    out->h = e[0x11];
    out->overlap = e[0x12];
    out->metrics = rd32(e + 0x14);
    out->offsets = rd32(e + 0x18);
    return 0;
}

/* func_0021FEE0: ranges {first, last, glyph_base, pad} ending at first 0xFFFF. */
static int glyph_index(const font_t *font, unsigned c) {
    uint32_t a = font->glyph_table;
    for(;;) {
        const uint8_t *r = ps2_ui_ptr(a, 8);
        unsigned first, last;
        if(r == NULL)
            return -1;
        first = rd16(r);
        last = rd16(r + 2);
        if(first == 0xFFFFu)
            return -1;
        if(c >= first && c <= last)
            return (int)(rd16(r + 4) + (c - first));
        a += 8;
    }
}

static const uint8_t *glyph_metrics(const font_t *font, unsigned c) {
    int g = glyph_index(font, c);
    return g < 0 ? NULL : ps2_ui_ptr(font->metrics + 4u * (uint32_t)g, 4);
}

int ps2_ui_font_height(int font_num) {
    font_t font;
    return get_font(font_num, &font) == 0 ? font.h : 0;
}

static int advance(const font_t *font, unsigned c) {
    const uint8_t *m = glyph_metrics(font, c);
    return m == NULL ? 0 : m[0] + m[2] - font->overlap;
}

static int width_n(const font_t *font, const char *text, size_t n) {
    int w = 0;
    size_t i;
    for(i = 0; i < n && text[i] != '\0'; ++i)
        w += advance(font, (unsigned char)text[i]);
    return w;
}

int ps2_ui_text_width(int font_num, const char *text) {
    font_t font;
    if(text == NULL || get_font(font_num, &font) != 0)
        return 0;
    return width_n(&font, text, strlen(text));
}

static uint16_t blend565(uint16_t a, uint16_t b) {
    return (uint16_t)(((a & 0xF7DEu) >> 1) + ((b & 0xF7DEu) >> 1));
}

static void draw_glyph(ps2_surface_t *s, const font_t *font, int g, int x, int y,
                       uint16_t fg, uint16_t shade) {
    const uint8_t *m = ps2_ui_ptr(font->metrics + 4u * (uint32_t)g, 4);
    const uint8_t *o = ps2_ui_ptr(font->offsets + 4u * (uint32_t)g, 4);
    const uint8_t *px;
    int w, h, row_w, gx, gy;
    if(m == NULL || o == NULL)
        return;
    w = m[0];
    h = m[1];
    row_w = (w + 1) & ~1;
    px = ps2_ui_ptr(font->glyph_data + rd32(o), (size_t)(row_w * h) / 2u);
    if(px == NULL)
        return;
    y += m[3];
    for(gy = 0; gy < h; ++gy) {
        int dy = y + gy;
        if(dy < 0 || dy >= s->height)
            continue;
        for(gx = 0; gx < w; ++gx) {
            int dx = x + gx, k = gy * row_w + gx;
            unsigned v = (px[k >> 1] >> ((k & 1) ? 4 : 0)) & 15u;
            uint16_t *dst;
            if(v == 0 || dx < 0 || dx >= s->width)
                continue;
            dst = &s->pixels[dy * s->stride + dx];
            *dst = v == 1 ? fg : v == 3 ? shade : blend565(fg, shade);
        }
    }
}

static void draw_n(ps2_surface_t *s, const font_t *font, int x, int y, const char *text,
                   size_t n, uint16_t fg, uint16_t shade) {
    size_t i;
    for(i = 0; i < n && text[i] != '\0'; ++i) {
        unsigned c = (unsigned char)text[i];
        int g = glyph_index(font, c);
        if(g >= 0)
            draw_glyph(s, font, g, x, y, fg, shade);
        x += advance(font, c);
    }
}

void ps2_ui_draw_text(ps2_surface_t *surface, int font_num, int x, int y, const char *text,
                      uint16_t fg, uint16_t shade) {
    font_t font;
    if(text == NULL || get_font(font_num, &font) != 0)
        return;
    draw_n(surface, &font, x, y, text, strlen(text), fg, shade);
}

/* Length of the next line: up to a newline, or the last space that fits. */
static size_t line_length(const font_t *font, const char *text, int w, int wrap) {
    size_t n = 0, cut = 0;
    int width = 0;
    while(text[n] != '\0' && text[n] != '\n') {
        width += advance(font, (unsigned char)text[n]);
        if(wrap && width > w && n > 0)
            return cut > 0 ? cut : n;
        ++n;
        if(text[n] == ' ')
            cut = n;
    }
    return n;
}

int ps2_ui_text_box_fits(int font_num, int w, int h, const char *text) {
    font_t font;
    const char *p;
    int total = 0;
    if(text == NULL || get_font(font_num, &font) != 0)
        return 0;
    for(p = text; *p != '\0';) {
        p += line_length(&font, p, w, 1);
        ++total;
        while(*p == ' ' || *p == '\n')
            ++p;
    }
    return total * font.h <= h + font.h / 2;
}

int ps2_ui_draw_text_box(ps2_surface_t *surface, int font_num, int x, int y, int w, int h,
                         const char *text, int align, int bottom, int wrap, uint16_t fg,
                         uint16_t shade) {
    font_t font;
    const char *p;
    int lines = 0, total = 0, line_y;
    if(text == NULL || get_font(font_num, &font) != 0)
        return 0;
    for(p = text; *p != '\0';) {
        size_t n = line_length(&font, p, w, wrap);
        ++total;
        p += n;
        while(*p == ' ' || *p == '\n')
            ++p;
    }
    line_y = bottom ? y + h - total * font.h : y;
    for(p = text; *p != '\0' && line_y + font.h <= y + h + font.h / 2;) {
        size_t n = line_length(&font, p, w, wrap);
        int lw = width_n(&font, p, n);
        int lx = align == PS2_ALIGN_CENTER ? x + (w - lw) / 2 : x;
        draw_n(surface, &font, lx, line_y, p, n, fg, shade);
        ++lines;
        line_y += font.h;
        p += n;
        while(*p == ' ' || *p == '\n')
            ++p;
    }
    return lines;
}

int ps2_ui_flag_capacity(int campaign_number) {
    if(campaign_number >= 1 && campaign_number <= 4)
        return 6;
    return campaign_number == 8 ? 7 : 0;
}

int ps2_ui_flag_rect(int campaign_number, int index, int out[8]) {
    uint32_t base;
    const uint8_t *p;
    int i;
    if(index < 0 || index >= ps2_ui_flag_capacity(campaign_number))
        return -1;
    base = campaign_number == 8 ? FLAG_TABLE_TUTORIAL
                                : FLAG_TABLE + 192u * (uint32_t)(campaign_number - 1);
    p = ps2_ui_ptr(base + 32u * (uint32_t)index, 32);
    if(p == NULL)
        return -1;
    for(i = 0; i < 8; ++i)
        out[i] = (int32_t)rd32(p + 4 * i);
    return 0;
}
