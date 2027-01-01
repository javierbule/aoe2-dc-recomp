#include "dc_instructions.h"
#include "dc_labels.h"
#include "dc_pad_art.h"
#define DC_INSTRUCTIONS_TEXT_KEYS_ONLY
#include "dc_instructions_text.h"

#include <string.h>

/* The Dreamcast controls in the order of 1DA2FF0's DualShock ones. */
static const int8_t pad_control[PS2_INSTR_PAD_CONTROLS] = {1, 2, 3, 4, 0, 8, 7, 6, 5};
static const int8_t pad_text[PS2_INSTR_PAD_CONTROLS] = {
    DC_INSTR_DESC_A, DC_INSTR_DESC_B, DC_INSTR_DESC_X,
    DC_INSTR_DESC_Y, DC_INSTR_DESC_TRIGGER, DC_INSTR_DESC_START,
    DC_INSTR_DESC_DPAD, DC_INSTR_DESC_STICK, DC_INSTR_DESC_PANEL};
static const int8_t mouse_control[PS2_INSTR_MOUSE_TABS] = {6, 1, 2};
static const int8_t mouse_text[PS2_INSTR_MOUSE_TABS] = {
    DC_INSTR_MOUSE_STICK, DC_INSTR_MOUSE_A, DC_INSTR_MOUSE_B};

int dc_instructions_is_page(dc_screen_t screen) {
    return screen >= DC_SCREEN_INSTRUCTIONS && screen <= DC_SCREEN_INSTR_DRAG;
}

static int fit(int font, int w, const char *text) { /* a smaller font if needed */
    static const uint8_t smaller[4] = {2, 4, 3, 4};
    while(font < 4 && ps2_ui_text_width(font, text) > w)
        font = smaller[font];
    return font;
}

static const char *item_text(const ps2_item_t *item) {
    return item->label_text != NULL ? item->label_text
         : item->label_id != 0 ? ps2_ui_string(item->label_id) : "";
}

/* ARGB4444 art (dc_pad_art.h) over the RGB565 frame. */
static void blend(const ps2_surface_t *s, const uint16_t *px, int w, int h, int x, int y) {
    for(int row = 0; row < h; ++row)
        for(int i = 0; i < w; ++i) {
            const unsigned p = px[row * w + i], a = (p >> 12) * 17u, keep = 255u - a;
            uint16_t *to = s->pixels + (y + row) * s->stride + x + i;
            unsigned r, g, b;
            if(a == 0 || x + i < 0 || x + i >= s->width || y + row < 0 || y + row >= s->height)
                continue;
            r = (((p >> 8) & 15u) * 17u * a + ((*to >> 11) << 3) * keep) / 255u;
            g = (((p >> 4) & 15u) * 17u * a + (((*to >> 5) & 63u) << 2) * keep) / 255u;
            b = ((p & 15u) * 17u * a + ((*to & 31u) << 3) * keep) / 255u;
            *to = (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
        }
}

static void pad(const dc_instructions_draw_t *d, int x, int y, int control) {
    blend(&d->surface, dc_pad_art_body, DC_PAD_ART_W, DC_PAD_ART_H, x, y);
    if(control >= 0 && d->lit) {
        const dc_pad_art_sprite_t *hl = &dc_pad_art_highlight[control];
        blend(&d->surface, hl->px, hl->w, hl->h, x + hl->x, y + hl->y);
    }
}

static void bevel(const dc_instructions_draw_t *d, int x, int y, int w, int h) {
    const ps2_surface_t *s = &d->surface;
    for(int k = 0; k < 3; ++k) {
        const int x0 = x + k, y0 = y + k, x1 = x + w - 1 - k, y1 = y + h - 1 - k;
        for(int i = x0; i <= x1; ++i) {
            s->pixels[y0 * s->stride + i] = d->bevel[k];
            s->pixels[y1 * s->stride + i] = d->bevel[5 - k];
        }
        for(int i = y0; i <= y1; ++i) {
            s->pixels[i * s->stride + x0] = d->bevel[k];
            s->pixels[i * s->stride + x1] = d->bevel[5 - k];
        }
    }
}

/* Text panel of 1DA2FF0, 1DA1F30 and 1DA5AD0: a smaller font when it is long. */
static void panel(const dc_instructions_draw_t *d, int x, int y, int w, int h, const char *text,
                  int shaded) {
    ps2_surface_t s = d->surface;
    int font = 2;
    if(shaded) /* the to_base1 pages lay the panel over the game screen */
        for(int row = y; row < y + h; ++row)
            for(int i = x; i < x + w; ++i)
                s.pixels[row * s.stride + i] = (s.pixels[row * s.stride + i] >> 1) & 0x7BEF;
    bevel(d, x, y, w, h);
    while(font < 4 && !ps2_ui_text_box_fits(font, w - 24, h - 16, text))
        ++font;
    ps2_ui_draw_text_box(&s, font, x + 12, y + 8, w - 24, h - 16, text, PS2_ALIGN_LEFT, 0, 1,
                         d->text[0], d->text[1]);
}

static void title(const dc_instructions_draw_t *d, unsigned id, int x, int y, int w, int h) {
    ps2_surface_t s = d->surface;
    const char *text = ps2_ui_string(id);
    ps2_ui_draw_text_box(&s, fit(0, w, text), x, y, w, h, text, PS2_ALIGN_CENTER, 0, 0,
                         d->text[0], d->text[1]);
}

static void button(const dc_instructions_draw_t *d, const ps2_item_t *item, int focused) {
    ps2_surface_t s = d->surface;
    const char *text = item_text(item);
    const int font = fit(2, item->w - 6, text);
    const uint16_t *color = focused ? d->focus : d->text;
    if(d->button != NULL) {
        d->button(d->context, item, focused);
        return;
    }
    bevel(d, item->x, item->y, item->w, item->h);
    ps2_ui_draw_text(&s, font, item->x + (item->w - ps2_ui_text_width(font, text)) / 2,
                     item->y + (item->h - ps2_ui_font_height(font)) / 2, text, color[0], color[1]);
}

/* --- the pages that try it, 1DA5D40, 1DA61D0 and 1DA6690 ------------------- */

enum {
    BLINK_MS = 500, SHOW_MS = 5000,
    PAD_X = 52, PAD_Y = 160,              /* in the place of 56283, 0x1C and 0x90 */
    PAD_A = 1, PAD_L = 5, PAD_STICK = 6, PAD_START = 8,
    FIELD_X = 0x14A, FIELD_Y = 0x5E, FIELD_END = 300,
    SLP_PANEL = 56273, SLP_MENU = 56274, SLP_UNITS = 56276, SLP_ICONS = 56277, SLP_UNIT = 50730
};
typedef struct { int x, y, w, h; } demo_rect_t;

static const demo_rect_t demo_icon[2] = {{0x192, 0x13C, 0x2A, 0x29}, {0x24C, 4, 0x26, 0x28}};
static const demo_rect_t demo_unit[3] = {
    {0x1B9, 0xC5, 0x37, 0x3D}, {0x220, 0xD3, 0x2C, 0x36}, {0x1EA, 0x87, 0x2B, 0x36}};

static int in_rect(const demo_rect_t *r, int x, int y) {
    return x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h;
}

int dc_instructions_is_demo(dc_screen_t screen) {
    return screen >= DC_SCREEN_INSTR_COMMAND && screen <= DC_SCREEN_INSTR_DRAG;
}

void dc_instructions_demo_open(dc_instr_demo_t *demo, dc_screen_t screen, uint32_t now) {
    memset(demo, 0, sizeof *demo);
    demo->mode = (int)screen - (int)DC_SCREEN_INSTR_COMMAND;
    demo->at = now;
}

int dc_instructions_demo_move(const dc_instr_demo_t *demo, int *x, int *y) {
    static const demo_rect_t back = {492, 58, 122, 30};
    const demo_rect_t *to;
    if(demo->mode == 2)
        return 0;
    to = &demo_icon[demo->mode];
    if(in_rect(to, *x, *y))
        to = &back;
    *x = to->x + to->w / 2;
    *y = to->y + to->h / 2;
    return 1;
}

static void demo_state(dc_instr_demo_t *demo, int state, uint32_t now) {
    demo->state = state;
    demo->at = now;
    demo->bright = 0;
}

static int clamp(int v, int low, int high) {
    return v < low ? low : v > high ? high : v;
}

static void demo_frame(const dc_instr_demo_t *demo, demo_rect_t *r) { /* 1DA78E0 */
    const int x = clamp(demo->x, FIELD_X, 639), y = clamp(demo->y, FIELD_Y, FIELD_END);
    r->x = x < demo->from_x ? x : demo->from_x;
    r->y = y < demo->from_y ? y : demo->from_y;
    r->w = x < demo->from_x ? demo->from_x - x : x - demo->from_x;
    r->h = y < demo->from_y ? demo->from_y - y : y - demo->from_y;
    r->w += r->w == 0;
    r->h += r->h == 0;
}

static int demo_chosen(const dc_instr_demo_t *demo) { /* 1DA7DB0, half and half */
    demo_rect_t r;
    int chosen = 0;
    demo_frame(demo, &r);
    r.w = r.w / 2 + (r.w < 2);
    r.h = r.h / 2 + (r.h < 2);
    for(int i = 0; i < 3; ++i) {
        const int w = demo_unit[i].w / 2, h = demo_unit[i].h / 2;
        const int dx = r.x + r.w - (demo_unit[i].x + w), dy = r.y + r.h - (demo_unit[i].y + h);
        if((dx < 0 ? -dx : dx) < r.w + w && (dy < 0 ? -dy : dy) < r.h + h)
            chosen |= 1 << i;
    }
    return chosen;
}

int dc_instructions_demo_update(dc_instr_demo_t *demo, const dc_instr_demo_input_t *in) {
    const uint32_t passed = in->now - demo->at;
    if(demo->mode == 2 && demo->state == 1) {
        const int moved = in->x != demo->x || in->y != demo->y;
        demo->x = in->x;
        demo->y = in->y;
        if(!in->held) {
            demo->chosen = demo_chosen(demo);
            demo_state(demo, 2, in->now);
            return 1;
        }
        if(moved)
            return 1;
    } else if(demo->state == (demo->mode == 2 ? 2 : 1)) { /* a press ends it at once */
        const int again = in->key || (in->pressed &&
            (demo->mode != 0 || in_rect(&demo_icon[0], in->x, in->y)));
        if(passed < SHOW_MS && !again)
            return 0;
        if(again && demo->mode == 0)
            demo->sound = 0x4016;
        demo_state(demo, 0, in->now);
        demo->chosen = 0;
        return 1;
    } else if(demo->mode == 2) {
        if(in->pressed && in->x > FIELD_X && in->y > FIELD_Y && in->y < FIELD_END) {
            demo_state(demo, 1, in->now);
            demo->from_x = demo->x = in->x;
            demo->from_y = demo->y = in->y;
            return 1;
        }
    } else if(in->key || (in->pressed && in_rect(&demo_icon[demo->mode], in->x, in->y))) {
        demo->sound = 0x4016;
        demo_state(demo, 1, in->now);
        return 1;
    }
    if(passed < BLINK_MS)
        return 0;
    demo->at = in->now;
    demo->bright = !demo->bright;
    return 1;
}

/* 1DA8730 puts there the pictures of the buttons: here their names. */
static const char *demo_text(unsigned id, char *out, size_t size) {
    const char *from = ps2_ui_string(id);
    size_t n = 0;
    for(; *from != '\0' && n + 1 < size; ++from) {
        if((from[0] == 'L' || from[0] == '#') && from[1] == '2')
            out[n++] = *from++ == 'L' ? 'L' : 'A';
        else
            out[n++] = *from == '\n' ? ' ' : *from;
    }
    out[n] = '\0';
    return out;
}

static void demo_label(const dc_instructions_draw_t *d, unsigned id, int x, int y, int w) {
    ps2_surface_t s = d->surface;
    const char *text = ps2_ui_string(id);
    ps2_ui_draw_black_text(&s, fit(2, w, text), x, y, text);
}

/* The panels have an "L2" painted on the button beside the map: the letters go,
 * as in a game (dc_labels.h). */
static void demo_cover_letters(const dc_instructions_draw_t *d, int x, int y) {
    const ps2_surface_t *s = &d->surface;
    for(int row = 11; row < 29; ++row)
        for(int col = 4; col < 31; ++col)
            if((row - 17) * (row - 17) + (col - 17) * (col - 17) <= 190) {
                const unsigned grey = (unsigned)(46 - (row + col - 15) / 2);
                s->pixels[(y + row) * s->stride + x + col] =
                    (uint16_t)((grey >> 3) << 11 | (grey >> 2) << 5 | grey >> 3);
            }
}

static void demo_dashes(const dc_instructions_draw_t *d) { /* 1DA4900, 0x1E */
    const ps2_surface_t *s = &d->surface;
    for(int k = 0; k < 2; ++k) {
        for(int i = 0; i < 10; ++i)
            for(int x = 0x14A + i * 32; x <= 0x15A + i * 32 && x < s->width; ++x)
                s->pixels[(0x5D + k) * s->stride + x] = 0xFFFF;
        for(int i = 0; i < 7; ++i)
            for(int y = 0x5E + i * 32; y <= 0x6E + i * 32; ++y)
                s->pixels[y * s->stride + 0x149 + k] = 0xFFFF;
    }
}

static void demo_draw(const dc_instructions_draw_t *d) {
    static const struct { unsigned id; int x, w; } titles[3] = {
        {55003, 90, 400}, {55004, 148, 344}, {55005, 148, 344}};
    const dc_instr_demo_t *m = d->demo;
    const ps2_surface_t *s = &d->surface;
    unsigned text = 0;
    int light = -1, open = 0;
    char words[256];
    if(m->mode == 0) {
        const int shown = m->state != 0;
        (void)d->picture(d->context, SLP_UNITS, 2, demo_unit[2].x, demo_unit[2].y);
        (void)d->picture(d->context, SLP_PANEL, shown ? 0 : 1, 0, 0x12E + shown);
        demo_label(d, 0x1401, shown ? 0xE3 : 0x10, 0x136, shown ? 0xAA : 0x154);
        open = !shown;
        light = !shown && m->bright ? PAD_L : -1;
        text = shown ? 55033 : 55032;
    } else if(m->mode == 1) {
        light = m->state == 0 && m->bright ? PAD_START : -1;
        text = m->state == 0 ? 55034 : 0;
    } else {
        int count = 0, only = 0;
        for(int i = 0; i < 3; ++i)
            if((m->chosen >> i) & 1) {
                (void)d->picture(d->context, SLP_UNITS, (unsigned)i, demo_unit[i].x, demo_unit[i].y);
                only = i;
                ++count;
            }
        if(count == 1) {
            (void)d->picture(d->context, SLP_PANEL, 1, 0, 0x12E);
            if(only == 1) /* the woman */
                (void)d->picture(d->context, SLP_UNIT, 0x10, 0x19, 0x14C);
            demo_label(d, 0x1401, 0x10, 0x136, 200);
            open = 1;
        } else
            for(int i = 0, at = 0; count > 1 && i < 3; ++i)
                if((m->chosen >> i) & 1)
                    (void)d->picture(d->context, SLP_ICONS, i == 1 ? 7 : 6, 0x1A + at++ * 0x28, 0x13B);
        if(m->state != 2 && m->bright) {
            demo_dashes(d);
            light = m->state == 0 ? PAD_A : PAD_STICK;
        }
        if(m->state == 1) { /* 1DA8F50 */
            demo_rect_t r;
            demo_frame(m, &r);
            for(int x = r.x; x < r.x + r.w && x < s->width; ++x)
                s->pixels[r.y * s->stride + x] = s->pixels[(r.y + r.h - 1) * s->stride + x] = 0xFFFF;
            for(int y = r.y; y < r.y + r.h; ++y)
                s->pixels[y * s->stride + r.x] = s->pixels[y * s->stride + r.x + r.w - 1] = 0xFFFF;
        }
        text = 55035u + (unsigned)m->state;
    }
    if(open) {
        demo_label(d, 0x27F7, 0xC1, 0x151, 200);
        demo_label(d, 0xC356, 0xC1, 0x165, 200);
    }
    blend(s, dc_pad_art_body, DC_PAD_ART_W, DC_PAD_ART_H, PAD_X, PAD_Y);
    if(light >= 0) {
        const dc_pad_art_sprite_t *hl = &dc_pad_art_highlight[light];
        blend(s, hl->px, hl->w, hl->h, PAD_X + hl->x, PAD_Y + hl->y);
    }
    if(m->mode < 2 && m->state == 0 && m->bright)
        (void)d->picture(d->context, SLP_ICONS, m->mode == 0 ? 5 : 4, demo_icon[m->mode].x,
                         demo_icon[m->mode].y);
    if(!DC_LABEL_PS2_L2)
        demo_cover_letters(d, demo_icon[0].x + 4, demo_icon[0].y + 1);
    if(m->mode == 1 && m->state != 0) {
        static const uint16_t rows[9] = {0x25D7, 0x267B, 0x2A9E, 0x243A, 0x34CF,
                                         0x244D, 0x243F, 0x2439, 0x243B};
        ps2_surface_t out = d->surface;
        (void)d->picture(d->context, SLP_MENU, 0, 0xA1, 0x59);
        ps2_ui_draw_text_box(&out, 2, 0xA1, 0x59 + 0xC, 0x141, 0x16, ps2_ui_string(0x4B63),
                             PS2_ALIGN_CENTER, 0, 0, d->text[0], d->text[1]);
        for(int i = 0; i < 9; ++i)
            if(i == 0) /* the chosen one */
                ps2_ui_draw_text(&out, fit(2, 0xA2, ps2_ui_string(rows[i])), 0xA1 + 100, 0x59 + 0x30,
                                 ps2_ui_string(rows[i]), d->text[0], d->text[1]);
            else
                demo_label(d, rows[i], 0xA1 + 100, 0x59 + 0x30 + i * 0x1A, 0xA2);
    }
    title(d, titles[m->mode].id, titles[m->mode].x, 0x28, titles[m->mode].w, 0x18);
    if(text != 0)
        panel(d, 0x14, 0x40, 0x122, 0x54, demo_text(text, words, sizeof words), 1);
}

void dc_instructions_draw(const dc_instructions_draw_t *d, dc_screen_t screen, int selected) {
    ps2_surface_t s = d->surface;
    ps2_item_t item;
    if(screen == DC_SCREEN_INSTRUCTIONS)
        title(d, 9543, 187, 19, 260, 28);
    else if(screen == DC_SCREEN_INSTR_PAD) {
        const int shown = selected >= 0 && selected < PS2_INSTR_PAD_CONTROLS;
        title(d, 55001, 187, 19, 260, 28);
        pad(d, 256, 54, shown ? pad_control[selected] : -1);
        if(shown)
            panel(d, 61, 227, 526, 160, ps2_menu_instruction_text(pad_text[selected]), 0);
    } else if(screen == DC_SCREEN_INSTR_MOUSE) {
        static const struct { unsigned slp; int x, y; } hands[PS2_INSTR_MOUSE_TABS] = {
            {56270, 356, 109}, {56266, 431, 172}, {56267, 477, 172}};
        const int shown = selected >= 0 && selected < PS2_INSTR_MOUSE_TABS;
        title(d, 55000, 187, 19, 260, 28);
        pad(d, 121, 85, shown ? mouse_control[selected] : -1);
        if(shown) {
            (void)d->picture(d->context, hands[selected].slp, 0, hands[selected].x,
                             hands[selected].y);
            panel(d, 70, 248, 300, 110, ps2_menu_instruction_text(mouse_text[selected]), 0);
        }
    } else if(d->demo != NULL)
        demo_draw(d);
    for(int i = 0; i < ps2_menu_count(screen); ++i) {
        const uint16_t *color = i == selected ? d->focus : d->text;
        if(ps2_menu_item(screen, i, &item) != 0)
            continue;
        if(item.kind == PS2_ITEM_BUTTON) {
            button(d, &item, i == selected);
            continue;
        }
        if(screen == DC_SCREEN_INSTRUCTIONS) { /* centred, with nothing beside */
            item.x = 40;
            item.w = 560;
        }
        ps2_ui_draw_text_box(&s, fit(2, item.w, item_text(&item)), item.x, item.y, item.w, item.h,
                             item_text(&item),
                             screen == DC_SCREEN_INSTRUCTIONS ? PS2_ALIGN_CENTER
                             : item.x < s.width / 2           ? PS2_ALIGN_RIGHT
                                                              : PS2_ALIGN_LEFT,
                             0, 0, color[0], color[1]);
    }
}
