#include "dc_hotkeys.h"

#include <stdio.h>
#include <string.h>

enum {
    LISTS_Y = 0x81, LISTS_H = 0xB4, BAR_W = 0x10, CORNER = BAR_W - 5,
    BORDER = 2,                          /* 210500 for its bevel of two lines */
    INDENT = 5,                          /* 219040 */
    BOX_X = 0xF6, BOX_Y = 0x13A, BOX_W = 0x172, BOX_H = 0x1E,
    DIALOG_W = 0x1C2, DIALOG_H = 0x96, MESSAGE_H = 100, DIALOG_BUTTON_W = 0x78,
    BUTTON_H = 0x1E,
    CURSOR_MS = 0x32,
    DELAY_MS = 250, REPEAT_MS = 100,     /* 2138D0 */
    DOUBLE_MS = 500
};
enum { PART_NONE, PART_UP, PART_DOWN, PART_THUMB, PART_PAGE_UP, PART_PAGE_DOWN };
enum { VK_ENTER = 0x0D, VK_ESCAPE = 0x1B, VK_SPACE = 0x20, VK_PAGE_UP = 0x21, VK_PAGE_DOWN,
       VK_END, VK_HOME, VK_LEFT, VK_UP, VK_RIGHT, VK_DOWN };

typedef struct { int x0, y0, x1, y1; } rect_t;  /* both ends inside */

static const struct { int x, w, font; } list_at[2] = {{0x1E, 0xCC, 2}, {0xF6, 0x172, 4}};
static const struct { int x, y, w; unsigned label; } buttons[DC_HOTKEYS_FOCUS_COUNT] = {
    [DC_HOTKEYS_CHANGE] = {0x114, 0x15C, 0x85, 0x2457},
    [DC_HOTKEYS_RESET] = {0x1A3, 0x15C, 0x85, 0x4D03},
    [DC_HOTKEYS_RESET_ALL] = {0x1E, 0x13A, 0xD2, 0x4D04},
    [DC_HOTKEYS_BACK] = {0xEA, 0x188, 0xB0, 0x4D06}};
/* Up, down, left and right of each; -1: nothing there. */
static const int8_t neighbours[DC_HOTKEYS_FOCUS_COUNT][4] = {
    [DC_HOTKEYS_GROUPS] = {DC_HOTKEYS_BACK, DC_HOTKEYS_RESET_ALL, DC_HOTKEYS_ITEMS, DC_HOTKEYS_ITEMS},
    [DC_HOTKEYS_ITEMS] = {DC_HOTKEYS_BACK, DC_HOTKEYS_CHANGE, DC_HOTKEYS_GROUPS, DC_HOTKEYS_GROUPS},
    [DC_HOTKEYS_CHANGE] = {DC_HOTKEYS_ITEMS, DC_HOTKEYS_BACK, DC_HOTKEYS_RESET_ALL, DC_HOTKEYS_RESET},
    [DC_HOTKEYS_RESET] = {DC_HOTKEYS_ITEMS, DC_HOTKEYS_BACK, DC_HOTKEYS_CHANGE, DC_HOTKEYS_RESET_ALL},
    [DC_HOTKEYS_RESET_ALL] = {DC_HOTKEYS_GROUPS, DC_HOTKEYS_BACK, DC_HOTKEYS_RESET, DC_HOTKEYS_CHANGE},
    [DC_HOTKEYS_BACK] = {DC_HOTKEYS_CHANGE, DC_HOTKEYS_ITEMS, DC_HOTKEYS_RESET_ALL, DC_HOTKEYS_GROUPS}};

static int clamp(int v, int low, int high) {
    return v < low ? low : v > high ? high : v;
}

static int within(const rect_t *r, int x, int y) {
    return x >= r->x0 && x <= r->x1 && y >= r->y0 && y <= r->y1;
}

/* --- what is where ---------------------------------------------------------- */

static int row_step(int list) { /* 217B50 */
    return ps2_ui_font_height(list_at[list].font) + 2 + 2 * BORDER - 1;
}

static int visible(int list) {
    return (LISTS_H - 2 * BORDER) / row_step(list);
}

static int has_bar(const dc_hotkeys_t *h, int list) {
    return h->lists[list].count > visible(list);
}

static int last_first(const dc_hotkeys_t *h, int list) {
    return has_bar(h, list) ? h->lists[list].count - visible(list) : 0;
}

static rect_t list_box(const dc_hotkeys_t *h, int list) {
    const int w = list_at[list].w - (has_bar(h, list) ? BAR_W : 0);
    return (rect_t){list_at[list].x, LISTS_Y, list_at[list].x + w - 1, LISTS_Y + LISTS_H - 1};
}

static rect_t bar_box(int list) {
    const int x1 = list_at[list].x + list_at[list].w - 1;
    return (rect_t){x1 - BAR_W + 1, LISTS_Y, x1, LISTS_Y + LISTS_H - 1};
}

static rect_t part_box(const dc_hotkeys_t *h, int list, int part) { /* 213E40 and 213D80 */
    const rect_t b = bar_box(list);
    rect_t r = {b.x0 + 2, b.y0 + 2, b.x0 + 2 + CORNER, b.y0 + 2 + CORNER};
    const int up = r.y1, down = b.y1 + 1 - BAR_W + 2, low = up + 1, high = down - (BAR_W - 4);
    const int steps = last_first(h, list) + 1, first = h->lists[list].first;
    const int thumb = first >= steps - 1 ? high
        : clamp(low + first * (high - low) / steps, low, high);
    switch(part) {
        case PART_DOWN: r.y0 = down; r.y1 = down + CORNER; break;
        case PART_THUMB: r.y0 = thumb; r.y1 = thumb + CORNER; break;
        case PART_PAGE_UP: r.y0 = low; r.y1 = thumb - 1; break;
        case PART_PAGE_DOWN: r.y0 = thumb + CORNER + 1; r.y1 = down - 1; break;
        default: break;
    }
    return r;
}

static rect_t dialog_box(const dc_hotkeys_t *h) {
    const int height = h->dialog == DC_HOTKEYS_NO_KEYBOARD ? MESSAGE_H : DIALOG_H;
    const int x = 320 - DIALOG_W / 2, y = 224 - height / 2;
    return (rect_t){x, y, x + DIALOG_W - 1, y + height - 1};
}

static int dialog_buttons(const dc_hotkeys_t *h) {
    return h->dialog == DC_HOTKEYS_NO_KEYBOARD ? 1 : 2;
}

static rect_t dialog_button(const dc_hotkeys_t *h, int i) { /* 1A7C60 */
    const rect_t box = dialog_box(h);
    const int n = dialog_buttons(h), gap = (DIALOG_W - DIALOG_BUTTON_W * n) / (n + 1);
    const int x = box.x0 + gap + i * (gap + DIALOG_BUTTON_W), y = box.y1 + 1 - BUTTON_H - 7;
    return (rect_t){x, y, x + DIALOG_BUTTON_W - 1, y + BUTTON_H - 1};
}

/* --- state ------------------------------------------------------------------ */

static int selected_item(const dc_hotkeys_t *h) {
    const dc_hotkeys_list_t *l = &h->lists[1];
    return l->selected < l->count ? h->items[l->selected] : -1;
}

static void show_selected(dc_hotkeys_t *h, int list) {
    dc_hotkeys_list_t *l = &h->lists[list];
    l->selected = clamp(l->selected, 0, l->count - 1);
    if(l->selected < l->first)
        l->first = l->selected;
    else if(l->selected >= l->first + visible(list))
        l->first = l->selected - visible(list) + 1;
    l->first = clamp(l->first, 0, last_first(h, list));
}

/* 25BEC0: the items with a name, in its order (+198 of the list). */
static void fill_items(dc_hotkeys_t *h) {
    dc_hotkeys_list_t *l = &h->lists[1];
    l->count = 0;
    for(int i = 0; i < PS2_HOTKEY_COUNT; ++i) {
        const char *name = ps2_ui_string(ps2_hotkey_name(i));
        int at = l->count;
        if(ps2_hotkey_group(i) != h->lists[0].selected || name[0] == '\0' ||
           l->count == DC_HOTKEYS_ROW_LIMIT)
            continue;
        while(at > 0 && strcmp(name, ps2_ui_string(ps2_hotkey_name(h->items[at - 1]))) < 0) {
            h->items[at] = h->items[at - 1];
            --at;
        }
        h->items[at] = (uint8_t)i;
        ++l->count;
    }
    l->first = 0;
    show_selected(h, 1);
}

static void select_row(dc_hotkeys_t *h, int list, int row) {
    const int before = h->lists[list].selected;
    h->lists[list].selected = row;
    show_selected(h, list);
    if(list == 0 && h->lists[0].selected != before) {
        h->warning = 0;
        fill_items(h);
    }
}

void dc_hotkeys_open(dc_hotkeys_t *h, ps2_hotkeys_t *keys, int keyboard) {
    memset(h, 0, sizeof(*h));
    h->keys = keys;
    h->lists[0].count = PS2_HOTKEY_GROUPS;
    h->click_row = h->direction = -1;
    fill_items(h);
    if(!keyboard)
        h->dialog = DC_HOTKEYS_NO_KEYBOARD;
}

static void leave(dc_hotkeys_t *h) {
    h->warning = 0;
    h->closed = 1;
}

static void capture(dc_hotkeys_t *h) {
    h->warning = 0;
    if(selected_item(h) >= 0)
        h->capture = 1;
}

static void press_button(dc_hotkeys_t *h) { /* 25B8B0 */
    h->warning = 0;
    h->no = 0;
    switch(h->focus) {
        case DC_HOTKEYS_CHANGE: capture(h); break;
        case DC_HOTKEYS_RESET:
            if(selected_item(h) >= 0)
                h->dialog = DC_HOTKEYS_ASK_RESET;
            break;
        case DC_HOTKEYS_RESET_ALL: h->dialog = DC_HOTKEYS_ASK_ALL; break;
        case DC_HOTKEYS_BACK: leave(h); break;
        default: break;
    }
}

static void answer(dc_hotkeys_t *h, int no) {
    const dc_hotkeys_dialog_t dialog = h->dialog;
    h->dialog = DC_HOTKEYS_NO_DIALOG;
    if(dialog == DC_HOTKEYS_NO_KEYBOARD) {
        h->closed = 1;
    } else if(!no) {
        h->changed = 1;
        if(dialog == DC_HOTKEYS_ASK_ALL)
            ps2_hotkeys_defaults(h->keys);
        else if(ps2_hotkeys_reset(h->keys, selected_item(h)) >= 0)
            h->warning = 1;
    }
}

static int move_focus(dc_hotkeys_t *h, int direction) {
    const int to = neighbours[h->focus][direction];
    /* 25C530: from a list to the other the arrows go on there */
    if(h->focus > DC_HOTKEYS_ITEMS || direction < 2)
        h->entered = 0;
    h->focus = (dc_hotkeys_focus_t)to;
    h->sound = DC_HOTKEYS_MOVE;
    return 1;
}

static int move_row(dc_hotkeys_t *h, int key) { /* 217EC0 and 217DD0 */
    const int list = h->focus, page = visible(list) - 1;
    const dc_hotkeys_list_t *l = &h->lists[list];
    const int row = key == VK_UP ? l->selected - 1 : key == VK_DOWN ? l->selected + 1
        : key == VK_PAGE_UP ? l->selected - page : key == VK_PAGE_DOWN ? l->selected + page
        : key == VK_HOME ? 0 : l->count - 1;
    select_row(h, list, clamp(row, 0, l->count - 1));
    return 1;
}

static int dialog_input(dc_hotkeys_t *h, int direction, int accept, int back) {
    if(back || accept)
        answer(h, back || h->no);
    else if(direction >= 0 && dialog_buttons(h) > 1)
        h->no = !h->no;
    else
        return 0;
    return 1;
}

int dc_hotkeys_input(dc_hotkeys_t *h, int direction, int accept, int back) {
    static const uint8_t row_key[2] = {VK_UP, VK_DOWN};
    if(direction < 0 && !accept && !back)
        return 0;
    if(h->dialog != DC_HOTKEYS_NO_DIALOG)
        return dialog_input(h, direction, accept, back);
    if(h->capture) { /* the pad has no keys to give: it only leaves */
        if(!back)
            return 0;
        h->capture = 0;
        h->sound = DC_HOTKEYS_WARN;
        return 1;
    }
    if(back) {
        if(h->entered)
            h->entered = 0;
        else
            leave(h);
        return 1;
    }
    if(accept) {
        if(h->focus > DC_HOTKEYS_ITEMS)
            press_button(h);
        else if(!h->entered)
            h->entered = 1;
        else if(h->focus == DC_HOTKEYS_ITEMS)
            capture(h);
        else
            return 0;
        return 1;
    }
    if(h->entered && direction < 2)
        return move_row(h, row_key[direction]);
    return move_focus(h, direction);
}

static int assign(dc_hotkeys_t *h, int key, int mods) { /* 25C530 */
    if(key >= 0x10 && key <= 0x12)
        return 0;
    h->capture = 0;
    if(!ps2_hotkey_allowed(key)) {
        h->sound = DC_HOTKEYS_WARN;
        return 1;
    }
    if(ps2_hotkeys_assign(h->keys, selected_item(h), key, mods) >= 0) {
        h->warning = 1;
        h->sound = DC_HOTKEYS_WARN;
    }
    h->changed = 1;
    return 1;
}

int dc_hotkeys_key(dc_hotkeys_t *h, int key, int mods, int repeat) {
    const int accept = !repeat && (key == VK_ENTER || (key == VK_SPACE && !h->capture));
    const int direction = key == VK_UP ? 0 : key == VK_DOWN ? 1 : key == VK_LEFT ? 2
        : key == VK_RIGHT ? 3 : -1;
    if(h->dialog != DC_HOTKEYS_NO_DIALOG)
        return dialog_input(h, direction, accept, !repeat && key == VK_ESCAPE);
    if(h->capture && key != VK_ESCAPE)
        return repeat ? 0 : assign(h, key, mods);
    if(h->entered && key >= VK_PAGE_UP && key <= VK_HOME)
        return move_row(h, key);
    return dc_hotkeys_input(h, direction, accept, !repeat && key == VK_ESCAPE);
}

/* --- the mouse -------------------------------------------------------------- */

static int scroll_to(dc_hotkeys_t *h, int list, int first) {
    const int old = h->lists[list].first;
    h->lists[list].first = clamp(first, 0, last_first(h, list));
    return h->lists[list].first != old;
}

static int scroll_part(dc_hotkeys_t *h) { /* 214F90 */
    const int page = visible(h->bar) - 1;
    const int by = h->part == PART_UP ? -1 : h->part == PART_DOWN ? 1
        : h->part == PART_PAGE_UP ? -page : h->part == PART_PAGE_DOWN ? page : 0;
    return scroll_to(h, h->bar, h->lists[h->bar].first + by);
}

static int press_list(dc_hotkeys_t *h, int list, int x, int y, uint32_t now_ms) {
    const rect_t box = list_box(h, list);
    const int row = h->lists[list].first + (y - LISTS_Y - BORDER) / row_step(list);
    const int again = h->click_list == list && h->click_row == row &&
                      now_ms - h->click_ms <= DOUBLE_MS;
    if(!within(&box, x, y))
        return 0;
    h->focus = (dc_hotkeys_focus_t)list;
    h->entered = 1;
    h->capture = 0;
    if(row < h->lists[list].first + visible(list) && row < h->lists[list].count) {
        select_row(h, list, row);
        h->click_list = list;
        h->click_row = row;
        h->click_ms = now_ms;
        if(again && list == 1) { /* notification 3 */
            h->click_row = -1;
            capture(h);
        }
    }
    return 1;
}

int dc_hotkeys_press(dc_hotkeys_t *h, int x, int y, uint32_t now_ms) {
    if(h->dialog != DC_HOTKEYS_NO_DIALOG) {
        for(int i = 0; i < dialog_buttons(h); ++i) {
            const rect_t r = dialog_button(h, i);
            if(within(&r, x, y)) {
                answer(h, i);
                return 1;
            }
        }
        return 0;
    }
    for(int list = 0; list < 2; ++list) {
        for(int part = PART_UP; has_bar(h, list) && part <= PART_PAGE_DOWN; ++part) {
            const rect_t r = part_box(h, list, part);
            if(!within(&r, x, y))
                continue;
            h->bar = list;
            h->part = part;
            h->over = 1;
            h->grab = y - r.y0;
            h->part_ms = now_ms + DELAY_MS;
            (void)scroll_part(h);
            return 1;
        }
        if(press_list(h, list, x, y, now_ms))
            return 1;
    }
    h->entered = h->capture = 0; /* 25C1A0 */
    for(int i = DC_HOTKEYS_CHANGE; i < DC_HOTKEYS_FOCUS_COUNT; ++i) {
        const rect_t r = {buttons[i].x, buttons[i].y, buttons[i].x + buttons[i].w - 1,
                          buttons[i].y + BUTTON_H - 1};
        if(within(&r, x, y)) {
            h->focus = (dc_hotkeys_focus_t)i;
            press_button(h);
        }
    }
    return 1;
}

static int hold(dc_hotkeys_t *h, uint32_t now_ms, int x, int y) { /* 213FF0 and 214900 */
    const rect_t r = part_box(h, h->bar, h->part);
    const int over = within(&r, x, y);
    int changed = over != h->over;
    if(h->part == PART_THUMB) {
        const int low = part_box(h, h->bar, PART_UP).y1 + 1;
        const int high = part_box(h, h->bar, PART_DOWN).y0 - (BAR_W - 4);
        const int at = clamp(y - h->grab, low, high);
        return scroll_to(h, h->bar, (last_first(h, h->bar) + 1) * (at - low) / (high - low));
    }
    h->over = over;
    if((int32_t)(now_ms - h->part_ms) >= 0) {
        h->part_ms = now_ms + REPEAT_MS;
        if(over)
            changed |= scroll_part(h);
    }
    return changed;
}

int dc_hotkeys_update(dc_hotkeys_t *h, uint32_t now_ms, int x, int y, int pressed, int direction) {
    int changed = 0;
    if(direction != h->direction) {
        h->direction = direction;
        h->direction_ms = now_ms + DELAY_MS;
        changed = dc_hotkeys_input(h, direction, 0, 0);
    } else if(direction >= 0 && h->entered && (int32_t)(now_ms - h->direction_ms) >= 0) {
        h->direction_ms = now_ms + REPEAT_MS;
        changed = dc_hotkeys_input(h, direction, 0, 0);
    }
    if(h->part != PART_NONE && !pressed) {
        h->part = PART_NONE;
        changed = 1;
    } else if(h->part != PART_NONE) {
        changed = hold(h, now_ms, x, y);
    }
    if(!h->capture) {
        changed |= h->cursor;
        h->cursor = 0;
    } else if(now_ms - h->cursor_ms >= CURSOR_MS) { /* 25B670 */
        h->cursor = !h->cursor;
        h->cursor_ms = now_ms;
        changed = 1;
    }
    return changed;
}

/* --- drawing ---------------------------------------------------------------- */

typedef struct { const uint8_t *px; int w, h, stride; } picture_t;

static int frame(const uint8_t *file, size_t size, unsigned index, picture_t *p) {
    const uint8_t *r = file + 8 + 16 * index;
    uint32_t at;
    if(file == NULL || size < 8 + 16 * (index + 1) || (unsigned)(file[4] | file[5] << 8) <= index)
        return -1;
    at = r[0] | (uint32_t)r[1] << 8 | (uint32_t)r[2] << 16 | (uint32_t)r[3] << 24;
    p->w = r[8] | r[9] << 8;
    p->h = r[10] | r[11] << 8;
    p->stride = (p->w + 7) & ~7;
    p->px = file + at;
    return p->w > 0 && p->h > 0 && at <= size && (size_t)p->stride * (size_t)p->h <= size - at
               ? 0 : -1;
}

/* A picture from (x, y), repeated, only inside a rectangle. */
static void tiles(const dc_hotkeys_draw_t *d, const picture_t *p, const rect_t *r, int x, int y) {
    for(int row = r->y0; row <= r->y1; ++row) {
        const uint8_t *from = p->px + (row - y) % p->h * p->stride;
        uint16_t *to = d->surface.pixels + row * d->surface.stride;
        for(int i = r->x0; i <= r->x1; ++i)
            to[i] = d->colors[from[(i - x) % p->w]];
    }
}

static void across(const dc_hotkeys_draw_t *d, int x0, int x1, int y, uint8_t color) {
    for(int x = x0; x <= x1; ++x)
        d->surface.pixels[y * d->surface.stride + x] = d->colors[color];
}

static void down(const dc_hotkeys_draw_t *d, int x, int y0, int y1, uint8_t color) {
    for(int y = y0; y <= y1; ++y)
        d->surface.pixels[y * d->surface.stride + x] = d->colors[color];
}

static const uint8_t bevel[6] = {227, 181, 145, 37, 35, 14};

/* 1ADC00 with three lines and 1ADA70 with the two of each end. */
static void frame_lines(const dc_hotkeys_draw_t *d, const rect_t *r, int lines, int pressed) {
    static const uint8_t from[2][3] = {{0, 1, 1}, {0, 1, 2}};
    for(int i = 0; i < lines; ++i) {
        const int k = from[lines == 3][i];
        const uint8_t high = bevel[pressed ? 5 - k : k], low = bevel[pressed ? k : 5 - k];
        across(d, r->x0 + i, r->x1 - i, r->y1 - i, low);
        down(d, r->x0 + i, r->y0 + i, r->y1 - i, low);
        across(d, r->x0 + i + 1, r->x1 - i, r->y0 + i, high);
        down(d, r->x1 - i, r->y0 + i, r->y1 - i - 1, high);
    }
}

static uint16_t rgb(int r, int g, int b) {
    return (uint16_t)((r & 0xF8) << 8 | (g & 0xFC) << 3 | b >> 3);
}

static void seen(const dc_hotkeys_draw_t *d, int font, int x, int w, const char *text) {
#ifndef _arch_dreamcast
    if(d->text != NULL)
        d->text(d->context, font, x, w, text);
#else
    (void)d; (void)font; (void)x; (void)w; (void)text;
#endif
}

/* The smaller letters for a translation that has no room, and without its
 * middle if they are not enough: there it goes over the key. */
static int fitting(int font, int w, const char *text) {
    return ps2_ui_text_width(font, text) > w ? 4 : font;
}

static void shorten(int font, int w, char *text) {
    const size_t length = strlen(text);
    char whole[128];
    memcpy(whole, text, length + 1);
    for(size_t cut = 3; cut < length && ps2_ui_text_width(font, text) > w; ++cut) {
        const size_t head = (length - cut) / 2;
        snprintf(text, length + 1, "%.*s..%s", (int)head, whole, whole + head + cut);
    }
}

static void text_at(const dc_hotkeys_draw_t *d, int font, int x, int y, int w, const char *text,
                    uint16_t color) {
    const int smaller = fitting(font, w, text);
    ps2_surface_t surface = d->surface;
    char line[128];
    snprintf(line, sizeof line, "%s", text);
    shorten(smaller, w, line);
    y += (ps2_ui_font_height(font) - ps2_ui_font_height(smaller)) / 2;
    seen(d, smaller, x, w, line);
    ps2_ui_draw_text(&surface, smaller, x, y, line, color, 0);
}

static void centered(const dc_hotkeys_draw_t *d, int font, const rect_t *r, const char *text,
                     uint16_t color) {
    const int w = r->x1 - r->x0 + 1;
    font = fitting(font, w, text);
    text_at(d, font, r->x0 + (w - ps2_ui_text_width(font, text)) / 2,
            r->y0 + (r->y1 - r->y0 + 1 - ps2_ui_font_height(font)) / 2, w, text, color);
}

static int draw_button(const dc_hotkeys_draw_t *d, const rect_t *r, unsigned label, int focused) {
    const rect_t inner = {r->x0 + 3, r->y0 + 3, r->x1 - 3, r->y1 - 3};
    picture_t p;
    if(frame(d->tile, d->tile_size, 0, &p) < 0)
        return -1;
    tiles(d, &p, r, r->x0, r->y0);
    frame_lines(d, r, 3, 0);
    centered(d, 2, &inner, ps2_ui_string(label),
             focused ? rgb(202, 207, 1) : rgb(217, 208, 176));
    return 0;
}

static int draw_bar(const dc_hotkeys_t *h, const dc_hotkeys_draw_t *d, int list) { /* 2150D0 */
    static const uint8_t pictures[4] = {0, 8, 10, 12};
    const rect_t bar = bar_box(list);
    if(!has_bar(h, list))
        return 0;
    frame_lines(d, &bar, 2, 1);
    for(int part = PART_UP; part <= PART_THUMB; ++part) {
        const rect_t r = part_box(h, list, part);
        const int held = part != PART_THUMB && h->part == part && h->bar == list && h->over;
        picture_t p;
        if(frame(d->tile, d->tile_size, pictures[part] + (held ? 1u : 0u), &p) < 0)
            return -1;
        tiles(d, &p, &r, r.x0 + (r.x1 - r.x0 + 1) / 2 - p.w / 2 + held,
              r.y0 + (r.y1 - r.y0 + 1) / 2 - p.h / 2 - held);
        frame_lines(d, &r, 2, held);
    }
    return 0;
}

static void key_text(const dc_hotkeys_t *h, int index, char *out, size_t size) {
    if(index < 0 || (h->keys->key[index] == 0 && h->keys->mods[index] == 0))
        snprintf(out, size, "???"); /* 4CB484 */
    else
        ps2_hotkey_text(h->keys->key[index], h->keys->mods[index], out, size);
}

static int draw_list(const dc_hotkeys_t *h, const dc_hotkeys_draw_t *d, int list) { /* 2114D0 */
    const dc_hotkeys_list_t *l = &h->lists[list];
    const rect_t box = list_box(h, list);
    const int font = list_at[list].font, focused = (int)h->focus == list;
    if(focused) { /* 25A410 */
        const int x1 = list_at[list].x + list_at[list].w + 1, color = h->entered ? 0xFB : 0xFF;
        for(int i = 1; i <= 2; ++i) {
            across(d, box.x0 - i, x1 - 2 + i, box.y0 - i, (uint8_t)color);
            across(d, box.x0 - i, x1 - 2 + i, box.y1 + i, (uint8_t)color);
            down(d, box.x0 - i, box.y0 - i, box.y1 + i, (uint8_t)color);
            down(d, x1 - 2 + i, box.y0 - i, box.y1 + i, (uint8_t)color);
        }
    }
    for(int i = 0; i < visible(list) && l->first + i < l->count; ++i) {
        const int row = l->first + i, y = box.y0 + BORDER + i * row_step(list);
        const int x = box.x0 + BORDER + INDENT;
        const uint16_t color = focused && row == l->selected ? rgb(202, 207, 1)
                                                             : rgb(217, 208, 176);
        int end = box.x1 - BORDER;
        if(list == 1) {
            char text[48];
            int w;
            key_text(h, h->items[row], text, sizeof text);
            w = ps2_ui_text_width(font, text);
            end = box.x1 + 1 - 7 - w - BORDER + INDENT; /* 219040, texts to the right */
            text_at(d, font, end, y, w, text, color);
            end -= 4;
        }
        text_at(d, font, x, y, end - x, ps2_ui_string(list == 0
                    ? ps2_hotkey_group_name(row) : ps2_hotkey_name(h->items[row])), color);
        if(row == l->selected) { /* 2117A0 */
            const rect_t r = {box.x0 + BORDER, y - BORDER, box.x1 - BORDER,
                              y + ps2_ui_font_height(font) + 2 + BORDER};
            frame_lines(d, &r, 2, 0);
        }
    }
    frame_lines(d, &box, 2, 0); /* 218820 */
    return draw_bar(h, d, list);
}

static int draw_dialog(const dc_hotkeys_t *h, const dc_hotkeys_draw_t *d) { /* 1A7C60 */
    static const unsigned texts[4] = {0, 0x4D17, 0x4D16, 3110};
    const rect_t box = dialog_box(h);
    const char *text = ps2_ui_string(texts[h->dialog]);
    const int room = box.y1 - box.y0 + 1 - BUTTON_H - 7 - 3, step = ps2_ui_font_height(2) + 2;
    const int lines = ps2_ui_text_lines(2, DIALOG_W - 12, text);
    ps2_surface_t surface = d->surface;
    picture_t p;
    if(frame(d->dialog, d->dialog_size, 0, &p) < 0)
        return -1;
    tiles(d, &p, &box, box.x0, box.y0);
    frame_lines(d, &box, 3, 0);
    ps2_ui_draw_text_box(&surface, 2, box.x0 + 6, box.y0 + 3 + (room - lines * step) / 2,
                         DIALOG_W - 12, room, text, PS2_ALIGN_CENTER, 0, 1, 0xFFFF, 0);
    for(int i = 0; i < dialog_buttons(h); ++i) {
        const rect_t r = dialog_button(h, i);
        const unsigned label = h->dialog == DC_HOTKEYS_NO_KEYBOARD ? 4001 : 4003 + (unsigned)i;
        if(draw_button(d, &r, label, h->no == i) < 0)
            return -1;
    }
    return 0;
}

int dc_hotkeys_draw(const dc_hotkeys_t *h, const dc_hotkeys_draw_t *draw) {
    static const rect_t all = {0, 0, 639, 447}, title = {0, 0x16, 0x27F, 0x16 + 0x2B - 1};
    static const rect_t warning = {0, 0x54, 0x27F, 0x54 + 0x20 - 1};
    static const rect_t box = {BOX_X, BOX_Y, BOX_X + BOX_W - 1, BOX_Y + BOX_H - 1};
    char text[64];
    picture_t p;
    if(h->dialog == DC_HOTKEYS_NO_KEYBOARD) /* over the options */
        return draw_dialog(h, draw);
    if(draw->screen != NULL) {
        if(frame(draw->screen, draw->screen_size, 0, &p) < 0 || p.w < 640 || p.h < 448)
            return -1;
        tiles(draw, &p, &all, 0, 0);
    }
    centered(draw, 0, &title, ps2_ui_string(0x2454), 0xFFFF);
    snprintf(text, sizeof text, "%s", ps2_ui_string(0x2455));
    for(char *c = text; *c != '\0'; ++c)
        if(*c == '\n') /* the second line does not fit there */
            *c = ' ';
    text_at(draw, 2, 0x31, 0x69, 0x106 - 0x31 - 4, text, 0xFFFF);
    text_at(draw, 2, 0x106, 0x69, 0x160, ps2_ui_string(0x2454), 0xFFFF);
    if(h->warning) {
        const rect_t r = {warning.x0, warning.y0, warning.x1,
                          warning.y0 + ps2_ui_font_height(2) - 1};
        centered(draw, 2, &r, ps2_ui_string(0x4D15), rgb(255, 0, 0));
    }
    if(draw_list(h, draw, 0) < 0 || draw_list(h, draw, 1) < 0)
        return -1;
    key_text(h, selected_item(h), text, sizeof text);
    text_at(draw, 2, BOX_X + BORDER + INDENT, BOX_Y + BORDER, BOX_W, text, 0xFFFF);
    frame_lines(draw, &box, 2, 0);
    if(h->cursor) { /* 25A300 */
        across(draw, BOX_X + 8, BOX_X + 8 + 14, BOX_Y + BOX_H - 6, 0xFF);
        across(draw, BOX_X + 8, BOX_X + 8 + 14, BOX_Y + BOX_H - 5, 0xFF);
    }
    for(int i = DC_HOTKEYS_CHANGE; i < DC_HOTKEYS_FOCUS_COUNT; ++i) {
        const rect_t r = {buttons[i].x, buttons[i].y, buttons[i].x + buttons[i].w - 1,
                          buttons[i].y + BUTTON_H - 1};
        if(draw_button(draw, &r, buttons[i].label, (int)h->focus == i) < 0)
            return -1;
    }
    return h->dialog == DC_HOTKEYS_NO_DIALOG ? 0 : draw_dialog(h, draw);
}
