#include "dc_history.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    BAR_W = 20, CORNER = BAR_W - 5,             /* 213B90 */
    LIST_X = 0x1A, LIST_Y = 0x20, LIST_W = 0xD2, LIST_H = 0xFF, LIST_FONT = 4,
    TEXT_X = 0x113, TEXT_Y = 0xC2, TEXT_W = 0x14C, TEXT_H = 0xBB, TEXT_FONT = 2,
    INDENT = 5,                                 /* 219040, texts to the left */
    WRAP_W = TEXT_W - BAR_W - 10,               /* 2166C0 */
    SPACING = -1,                               /* +1CC of the list: -16 sixteenths */
    /* (140, 21, F0, 18) there, too narrow for some names, which go over both
     * sides: the same centre */
    TITLE_X = 0x140 - 24, TITLE_Y = 0x21, TITLE_W = 0xF0 + 48,
    LARGE_X = 0x136, LARGE_Y = 0x39, SMALL_X = 0x25, SMALL_Y = 300,
    DELAY_MS = 250, REPEAT_MS = 100             /* 2138D0 */
};
enum { PART_NONE, PART_UP, PART_DOWN, PART_THUMB, PART_PAGE_UP, PART_PAGE_DOWN };

typedef struct { int x0, y0, x1, y1; } rect_t;  /* both ends inside */

static const rect_t list_box = {LIST_X, LIST_Y, LIST_X + LIST_W - BAR_W - 1, LIST_Y + LIST_H - 1};
static const rect_t text_box = {TEXT_X, TEXT_Y, TEXT_X + TEXT_W - BAR_W - 1, TEXT_Y + TEXT_H - 1};
static const rect_t button_box = {
    DC_HISTORY_BUTTON_X, DC_HISTORY_BUTTON_Y, DC_HISTORY_BUTTON_X + DC_HISTORY_BUTTON_W - 1,
    DC_HISTORY_BUTTON_Y + DC_HISTORY_BUTTON_H - 1};
static const rect_t bar_box[2] = {
    {LIST_X + LIST_W - BAR_W, LIST_Y, LIST_X + LIST_W - 1, LIST_Y + LIST_H - 1},
    {TEXT_X + TEXT_W - BAR_W, TEXT_Y, TEXT_X + TEXT_W - 1, TEXT_Y + TEXT_H - 1}};

static int clamp(int v, int low, int high) {
    return v < low ? low : v > high ? high : v;
}

static int within(const rect_t *r, int x, int y) {
    return x >= r->x0 && x <= r->x1 && y >= r->y0 && y <= r->y1;
}

/* --- what is where ---------------------------------------------------------- */

static int row_step(void) { /* 217B50: a line, two more, and the frame of the row */
    return ps2_ui_font_height(LIST_FONT) + 3;
}

static int line_step(void) {
    return ps2_ui_font_height(TEXT_FONT) + 2;
}

static int last_first(const dc_history_view_t *v) {
    return v->count > v->visible ? v->count - v->visible : 0;
}

static int row_at(const dc_history_t *h, int x, int y) {
    const dc_history_view_t *v = &h->views[0];
    int row;
    if(!within(&list_box, x, y) || y <= LIST_Y)
        return -1;
    row = (y - LIST_Y - 1) / row_step();
    return row < v->visible && ps2_history_has_text(v->first + row) ? v->first + row : -1;
}

/* 213E40 and 213D80 */
static rect_t part_box(const dc_history_t *h, int bar, int part) {
    const dc_history_view_t *v = &h->views[bar];
    const rect_t *b = &bar_box[bar];
    rect_t r = {b->x0 + 2, b->y0 + 2, b->x0 + 2 + CORNER, b->y0 + 2 + CORNER};
    const int up = r.y1, down = b->y1 + 1 - BAR_W + 2, low = up + 1, high = down - (BAR_W - 4);
    const int steps = last_first(v) + 1;
    const int thumb = v->first >= steps - 1 ? high
        : clamp(low + v->first * (high - low) / steps, low, high);
    switch(part) {
        case PART_DOWN: r.y0 = down; r.y1 = down + CORNER; break;
        case PART_THUMB: r.y0 = thumb; r.y1 = thumb + CORNER; break;
        case PART_PAGE_UP: r.y0 = low; r.y1 = thumb - 1; break;
        case PART_PAGE_DOWN: r.y0 = thumb + CORNER + 1; r.y1 = down - 1; break;
        default: break;
    }
    return r;
}

static int has_bar(const dc_history_t *h, int bar) { /* +170: only when it is needed */
    return h->views[bar].count > h->views[bar].visible;
}

/* --- state ------------------------------------------------------------------ */

static int scroll_to(dc_history_view_t *v, int first) {
    const int old = v->first;
    v->first = clamp(first, 0, last_first(v));
    return v->first != old;
}

static int scroll_part(dc_history_t *h) { /* 214F90 */
    dc_history_view_t *v = &h->views[h->bar];
    const int page = v->visible - 1;
    const int by = h->part == PART_UP ? -1 : h->part == PART_DOWN ? 1
        : h->part == PART_PAGE_UP ? -page : h->part == PART_PAGE_DOWN ? page : 0;
    return scroll_to(v, v->first + by);
}

static void pointer_to(dc_history_t *h, const rect_t *r) { /* 2257C0 */
    h->pointer_x = r->x1 - 5;
    h->pointer_y = r->y1 - 5;
}

static void pointer_to_row(dc_history_t *h) {
    const int y = LIST_Y + 1 + (h->selected - h->views[0].first) * row_step();
    const rect_t r = {list_box.x0, y, list_box.x1, y + row_step() - 1};
    pointer_to(h, &r);
}

void dc_history_open(dc_history_t *h, uint32_t now_ms) {
    memset(h, 0, sizeof(*h));
    h->views[0].count = PS2_HISTORY_ROWS;
    h->views[0].visible = (LIST_H - 2) / row_step();
    h->views[1].visible = TEXT_H / line_step();
    h->shown = -1;
    h->now_ms = now_ms;
    pointer_to_row(h);
}

int dc_history_show(dc_history_t *h, int row, char *text, ps2_history_picture_t *large,
                    ps2_history_picture_t *small) {
    int count = 0;
    uint16_t *lines;
    const char *p;
    for(p = text; *p != '\0'; p += ps2_ui_next_line(TEXT_FONT, WRAP_W, p))
        ++count;
    lines = malloc((size_t)(count + 1) * sizeof *lines);
    if(lines == NULL || p - text > UINT16_MAX) {
        fprintf(stderr, "history: no memory for the lines\n");
        free(lines);
        return -1;
    }
    count = 0;
    for(p = text; *p != '\0'; p += ps2_ui_next_line(TEXT_FONT, WRAP_W, p))
        lines[count++] = (uint16_t)(p - text);
    dc_history_close(h);
    h->text = text;
    h->lines = lines;
    h->large = *large;
    h->small = *small;
    memset(large, 0, sizeof(*large));
    memset(small, 0, sizeof(*small));
    h->shown = row;
    h->views[1].count = count;
    h->views[1].first = 0;
    return 0;
}

void dc_history_close(dc_history_t *h) {
    free(h->text);
    free(h->lines);
    free(h->large.px);
    free(h->small.px);
    h->text = NULL;
    h->lines = NULL;
    memset(&h->large, 0, sizeof(h->large));
    memset(&h->small, 0, sizeof(h->small));
    h->shown = h->want = -1;
}

static int hover(dc_history_t *h) { /* 210700 and 1D98FD0 */
    const int x = h->pointer_x, y = h->pointer_y, row = row_at(h, x, y);
    const dc_history_focus_t focus = h->focus;
    const int selected = h->selected;
    if(row >= 0)
        h->selected = row;
    if(within(&list_box, x, y) || within(&bar_box[0], x, y))
        h->focus = DC_HISTORY_LIST;
    else if(within(&text_box, x, y) || within(&bar_box[1], x, y))
        h->focus = DC_HISTORY_TEXT;
    else if(within(&button_box, x, y))
        h->focus = DC_HISTORY_BUTTON;
    return h->focus != focus || h->selected != selected;
}

static int drag(dc_history_t *h) { /* 214900 */
    dc_history_view_t *v = &h->views[h->bar];
    const int low = part_box(h, h->bar, PART_UP).y1 + 1;
    const int high = part_box(h, h->bar, PART_DOWN).y0 - (BAR_W - 4);
    const int at = clamp(h->pointer_y - h->grab, low, high);
    return scroll_to(v, (last_first(v) + 1) * (at - low) / (high - low));
}

static int hold(dc_history_t *h) { /* 213FF0: the arrows and the pages repeat */
    const rect_t r = part_box(h, h->bar, h->part);
    const int over = within(&r, h->pointer_x, h->pointer_y);
    int changed = over != h->over;
    h->over = over;
    if((int32_t)(h->now_ms - h->part_ms) >= 0) {
        h->part_ms = h->now_ms + REPEAT_MS;
        if(over)
            changed |= scroll_part(h);
    }
    return changed;
}

int dc_history_update(dc_history_t *h, uint32_t now_ms, int x, int y, dc_history_key_t key,
                      int pressed) {
    const int moved = x != h->pointer_x || y != h->pointer_y;
    int changed = 0;
    h->now_ms = now_ms;
    h->pointer_x = x;
    h->pointer_y = y;
    if(!pressed && h->part != PART_NONE) {
        h->part = PART_NONE;
        changed = 1;
    }
    if(h->part == PART_THUMB)
        changed |= moved && drag(h);
    else if(h->part != PART_NONE)
        changed |= hold(h);
    else if(moved)
        changed |= hover(h);
    if(key != h->key) {
        h->key = key;
        h->key_ms = now_ms + DELAY_MS;
        changed |= dc_history_key(h, key);
    } else if(key != DC_HISTORY_NO_KEY && key != DC_HISTORY_LEFT && key != DC_HISTORY_RIGHT &&
              (int32_t)(now_ms - h->key_ms) >= 0) {
        changed |= dc_history_key(h, key);
        h->key_ms = now_ms + REPEAT_MS;
    }
    return changed;
}

static void step_row(dc_history_t *h, int down) { /* 211190, 2 and 3 */
    dc_history_view_t *v = &h->views[0];
    const int last = v->first + v->visible - 1;
    if(h->selected < v->first || h->selected > last)
        h->selected = down ? last : v->first;
    h->selected = clamp(h->selected + (down ? 1 : -1), 0, v->count - 1);
    if(h->selected > last)
        (void)scroll_to(v, v->first + 1);
    else if(h->selected < v->first)
        (void)scroll_to(v, v->first - 1);
}

static void page_rows(dc_history_t *h, int down) { /* 211190, 4 and 5 */
    dc_history_view_t *v = &h->views[0];
    const int edge = down ? v->first + v->visible - 1 : v->first;
    if(h->selected == edge || h->selected < v->first || h->selected >= v->first + v->visible)
        (void)scroll_to(v, v->first + (down ? v->visible - 1 : 1 - v->visible));
    h->selected = down ? v->first + v->visible - 1 : v->first;
}

static int list_key(dc_history_t *h, dc_history_key_t key) { /* 210B60 */
    const int selected = h->selected, first = h->views[0].first;
    const int down = key == DC_HISTORY_DOWN || key == DC_HISTORY_PAGE_DOWN;
    if(key == DC_HISTORY_UP || key == DC_HISTORY_DOWN)
        step_row(h, down);
    else
        page_rows(h, down);
    if(!ps2_history_has_text(h->selected))
        step_row(h, down);
    pointer_to_row(h);
    return h->selected != selected || h->views[0].first != first;
}

int dc_history_key(dc_history_t *h, dc_history_key_t key) {
    dc_history_view_t *v = &h->views[1];
    rect_t r;
    if(key == DC_HISTORY_NO_KEY || h->part != PART_NONE)
        return 0;
    if(key == DC_HISTORY_LEFT || key == DC_HISTORY_RIGHT) { /* 1D98570: a ring of three */
        h->focus = (dc_history_focus_t)((h->focus + (key == DC_HISTORY_RIGHT ? 1 : 2)) % 3);
        if(h->focus == DC_HISTORY_BUTTON) {
            h->pointer_x = DC_HISTORY_BUTTON_X + DC_HISTORY_BUTTON_W * 3 / 4;
            h->pointer_y = DC_HISTORY_BUTTON_Y + DC_HISTORY_BUTTON_H * 3 / 4;
        } else if(h->focus == DC_HISTORY_LIST && h->selected >= h->views[0].first &&
                  h->selected < h->views[0].first + h->views[0].visible) {
            pointer_to_row(h); /* so that A opens it, like Enter there */
        } else {
            r = part_box(h, h->focus == DC_HISTORY_TEXT, PART_THUMB);
            pointer_to(h, &r);
        }
        return 1;
    }
    if(h->focus == DC_HISTORY_LIST)
        return list_key(h, key);
    if(h->focus != DC_HISTORY_TEXT)
        return 0;
    return scroll_to(v, v->first + (key == DC_HISTORY_UP ? -1 : key == DC_HISTORY_DOWN ? 1
                                    : key == DC_HISTORY_PAGE_UP ? 1 - v->visible
                                                                : v->visible - 1));
}

int dc_history_press(dc_history_t *h) {
    const int x = h->pointer_x, y = h->pointer_y, row = row_at(h, x, y);
    if(within(&button_box, x, y)) {
        h->focus = DC_HISTORY_BUTTON;
        h->closed = 1;
        return 1;
    }
    if(row >= 0) { /* 1D990D0 */
        h->focus = DC_HISTORY_LIST;
        h->selected = row;
        h->want = row == h->shown ? -1 : row;
        return 1;
    }
    for(int bar = 0; bar < 2; ++bar) /* 2146F0 */
        for(int part = PART_UP; has_bar(h, bar) && part <= PART_PAGE_DOWN; ++part) {
            const rect_t r = part_box(h, bar, part);
            if(!within(&r, x, y))
                continue;
            h->bar = bar;
            h->part = part;
            h->over = 1;
            h->grab = y - r.y0;
            h->part_ms = h->now_ms + DELAY_MS;
            h->focus = bar == 0 ? DC_HISTORY_LIST : DC_HISTORY_TEXT;
            (void)scroll_part(h);
            return 1;
        }
    return 0;
}

/* --- drawing ---------------------------------------------------------------- */

static void picture(const dc_history_draw_t *d, const ps2_history_picture_t *p, int x, int y) {
    const ps2_surface_t *s = &d->surface;
    for(int row = 0; row < p->h && y + row < s->height; ++row) {
        const uint8_t *from = p->px + row * p->stride;
        uint16_t *to = s->pixels + (y + row) * s->stride + x;
        for(int i = 0; i < p->w && x + i < s->width; ++i)
            if(from[i] != 255)
                to[i] = d->colors[from[i]];
    }
}

static int bar_frame(const dc_history_draw_t *d, unsigned frame, ps2_history_picture_t *p) {
    const uint8_t *r = d->bars + 8 + 16 * frame;
    uint32_t at;
    if(d->bars == NULL || d->bars_size < 8 + 16 * (frame + 1) || d->bars[4] <= frame)
        return -1;
    at = r[0] | (uint32_t)r[1] << 8 | (uint32_t)r[2] << 16 | (uint32_t)r[3] << 24;
    p->w = r[8] | r[9] << 8;
    p->h = r[10] | r[11] << 8;
    p->stride = (p->w + 7) & ~7;
    p->px = (uint8_t *)d->bars + at;
    return at <= d->bars_size && (size_t)p->stride * (size_t)p->h <= d->bars_size - at ? 0 : -1;
}

static void outline(const dc_history_draw_t *d, const rect_t *r, uint16_t color) { /* 1ACDF0 */
    const ps2_surface_t *s = &d->surface;
    for(int x = r->x0; x <= r->x1; ++x)
        s->pixels[r->y0 * s->stride + x] = s->pixels[r->y1 * s->stride + x] = color;
    for(int y = r->y0; y <= r->y1; ++y)
        s->pixels[y * s->stride + r->x0] = s->pixels[y * s->stride + r->x1] = color;
}

static int draw_bar(const dc_history_t *h, const dc_history_draw_t *d, int bar) { /* 1D980C0 */
    static const uint8_t frames[4] = {0, 1, 3, 6};
    ps2_history_picture_t p;
    if(!has_bar(h, bar))
        return 0;
    if(h->focus == (bar == 0 ? DC_HISTORY_LIST : DC_HISTORY_TEXT))
        outline(d, &bar_box[bar], d->colors[254]);
    if(bar_frame(d, bar == 0 ? 0 : 5, &p) < 0)
        return -1;
    picture(d, &p, bar_box[bar].x0, bar_box[bar].y0);
    for(int part = PART_UP; part <= PART_THUMB; ++part) { /* 2155F0 */
        const rect_t r = part_box(h, bar, part);
        const int down = part != PART_THUMB && h->part == part && h->bar == bar && h->over;
        if(bar_frame(d, frames[part] + (down ? 1u : 0u), &p) < 0)
            return -1;
        picture(d, &p, r.x0 + (r.x1 - r.x0 + 1) / 2 - p.w / 2 + down,
                r.y0 + (r.y1 - r.y0 + 1) / 2 - p.h / 2 - down);
    }
    return 0;
}

int dc_history_draw(const dc_history_t *h, const dc_history_draw_t *draw) {
    ps2_surface_t surface = draw->surface;
    const dc_history_view_t *list = &h->views[0], *text = &h->views[1];
    if(h->text == NULL)
        return -1;
    picture(draw, &h->large, LARGE_X, LARGE_Y);
    picture(draw, &h->small, SMALL_X, SMALL_Y);
    ps2_ui_draw_black_text_box(&surface, 0, TITLE_X, TITLE_Y, TITLE_W, 0x18,
                               ps2_ui_string(PS2_HISTORY_TITLES + (unsigned)h->shown),
                               PS2_ALIGN_CENTER, 0, 0);
    for(int i = 0; i < list->visible && list->first + i < list->count; ++i) {
        const int row = list->first + i, y = LIST_Y + 1 + i * row_step();
        const char *name = ps2_ui_string(PS2_HISTORY_TITLES + (unsigned)row);
        ps2_ui_draw_black_text_spaced(&surface, LIST_FONT, LIST_X + 1 + INDENT, y,
                                      LIST_W - BAR_W - 2 - INDENT, name, SPACING);
        if(row == h->selected) { /* 2117A0 */
            const rect_t r = {list_box.x0 + 1, y - 1, list_box.x1 - 1, y + row_step()};
            outline(draw, &r, draw->colors[255]);
        }
    }
    for(int i = 0; i < text->visible && text->first + i < text->count; ++i)
        ps2_ui_draw_black_line(&surface, TEXT_FONT, TEXT_X + INDENT, TEXT_Y + i * line_step(),
                               WRAP_W, h->text + h->lines[text->first + i]);
    return draw_bar(h, draw, 0) < 0 || draw_bar(h, draw, 1) < 0 ? -1 : 0;
}
