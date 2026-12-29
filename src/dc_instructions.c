#include "dc_instructions.h"
#include "dc_pad_art.h"
#define DC_INSTRUCTIONS_TEXT_KEYS_ONLY
#include "dc_instructions_text.h"

/* The Dreamcast controls in the order of 1DA2FF0's DualShock ones. */
static const int8_t pad_control[PS2_INSTR_PAD_CONTROLS] = {1, 2, 3, 4, 0, 8, 7, 6, 5};
static const int8_t pad_text[PS2_INSTR_PAD_CONTROLS] = {
    DC_INSTR_DESC_A, DC_INSTR_DESC_B, DC_INSTR_DESC_X,
    DC_INSTR_DESC_Y, DC_INSTR_DESC_TRIGGER, DC_INSTR_DESC_START,
    DC_INSTR_DESC_DPAD, DC_INSTR_DESC_STICK, DC_INSTR_DESC_TRIGGER};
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
static void panel(const dc_instructions_draw_t *d, int x, int y, int w, int h, int key,
                  int shaded) {
    ps2_surface_t s = d->surface;
    const char *text = ps2_menu_instruction_text(key);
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
            panel(d, 61, 227, 526, 160, pad_text[selected], 0);
    } else if(screen == DC_SCREEN_INSTR_MOUSE) {
        static const struct { unsigned slp; int x, y; } hands[PS2_INSTR_MOUSE_TABS] = {
            {56270, 356, 109}, {56266, 431, 172}, {56267, 477, 172}};
        const int shown = selected >= 0 && selected < PS2_INSTR_MOUSE_TABS;
        title(d, 55000, 187, 19, 260, 28);
        pad(d, 121, 85, shown ? mouse_control[selected] : -1);
        if(shown) {
            (void)d->picture(d->context, hands[selected].slp, hands[selected].x,
                             hands[selected].y);
            panel(d, 70, 248, 300, 110, mouse_text[selected], 0);
        }
    } else { /* centred as in the original, in all the width up to the button */
        static const struct { unsigned id; int x, w, text; } pages[3] = {
            {55003, 97, 391, DC_INSTR_PAGE_COMMAND}, {55004, 148, 344, DC_INSTR_PAGE_SYSTEM},
            {55005, 148, 344, DC_INSTR_PAGE_DRAG}};
        const int k = (int)screen - (int)DC_SCREEN_INSTR_COMMAND;
        title(d, pages[k].id, pages[k].x, 38, pages[k].w, 20);
        panel(d, 20, 96, 600, 150, pages[k].text, 1);
    }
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
