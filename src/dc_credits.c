#include "dc_credits.h"

#include <stdio.h>
#include <string.h>

#include "dc_credits_qr.h"
#include "dc_credits_text.h"
#include "dc_version.h"

enum { ITEM_TITLE, ITEM_TEXT, ITEM_POINT, ITEM_RULE, ITEM_LINE, ITEM_BOX, ITEM_QR };
enum { PART_NONE, PART_UP, PART_DOWN, PART_THUMB, PART_PAGE_UP, PART_PAGE_DOWN };
enum {
    W = DC_CREDITS_VIEW_W, VIEW = DC_CREDITS_VIEW_H,
    TITLE_FONT = 0, TEXT_FONT = 2, SMALL_FONT = 4,
    ADDRESS_FONT = 1,                       /* in one line, and its s is not like an S */
    LINE = 2,                               /* between the lines of a text */
    BOX = 14,                               /* from the frame to the text */
    QR_DOT = 4, QR_CLEAR = 3 * QR_DOT, QR_W = DC_CREDITS_QR_SIDE * QR_DOT + 2 * QR_CLEAR,
    FADE = 16,                              /* the edges of the view */
    ARROW = 15, THUMB_H = 20,
    NOTCH = 36, PAGE = VIEW - 40,
    DELAY_MS = 250, REPEAT_MS = 300
};
/* Also what tells of which version a program is (tests/test_version.py). */
#define MARK "AoE2DC version "
static const char program_version[] = MARK AOE2DC_VERSION;
static const float STEP_SPEED = 0.30f, STICK_SPEED = 0.55f, EASE_MS = 70.0f; /* px in a ms */

static const char *own_text(int key) {
    const int language = ps2_ui_language();
    return dc_credits_text[key][language >= 0 && language < PS2_LANGUAGE_COUNT ? language : 0];
}

/* --- what is where ---------------------------------------------------------- */

static dc_credits_item_t *add(dc_credits_t *c, int kind, int x, int y, int w, int h) {
    dc_credits_item_t *item;
    if(c->count >= DC_CREDITS_ITEMS)
        return NULL;
    item = &c->items[c->count++];
    *item = (dc_credits_item_t){.kind = (uint8_t)kind, .x = (int16_t)x, .y = (int16_t)y,
                                .w = (int16_t)w, .h = (int16_t)h};
    return item;
}

static int text_height(int font, int w, const char *text) {
    return ps2_ui_text_lines(font, w, text) * (ps2_ui_font_height(font) + LINE);
}

/* A text under the last one, whole: returns where the next goes. */
static int put(dc_credits_t *c, int kind, int font, int align, int x, int y, int w,
               const char *text) {
    static const uint8_t smaller[4] = {2, 4, 3, 4};
    dc_credits_item_t *item;
    int h;
    while(kind == ITEM_TITLE && font < SMALL_FONT && ps2_ui_text_width(font, text) > w)
        font = smaller[font];
    h = text_height(font, w, text);
    item = add(c, kind, x, y, w, h);
    if(item != NULL) {
        item->font = (uint8_t)font;
        item->align = (uint8_t)align;
        item->text = text;
    }
    return y + h;
}

static int put_notice(dc_credits_t *c, int y, int title, int why, int how) {
    const int box = c->count, x = BOX, beside = W - 3 * BOX - QR_W;
    int below, top = y;
    (void)add(c, ITEM_BOX, 0, y, W, 0);
    y = put(c, ITEM_TITLE, TITLE_FONT, PS2_ALIGN_CENTER, x, y + BOX - 2, W - 2 * BOX,
            own_text(title)) + 6;
    (void)add(c, ITEM_QR, W - BOX - QR_W, y + 2, QR_W, QR_W);
    below = y + QR_W + 10;
    y = put(c, ITEM_TEXT, TEXT_FONT, PS2_ALIGN_LEFT, x, y, beside,
            own_text(why)) + 6;
    y = put(c, ITEM_TEXT, TEXT_FONT, PS2_ALIGN_LEFT, x, y, beside,
            own_text(how)) + 6;
    y = put(c, ITEM_TEXT, ADDRESS_FONT, PS2_ALIGN_CENTER, x, y > below ? y : below, W - 2 * BOX,
            DC_CREDITS_ADDRESS) + BOX - 4;
    if(box < DC_CREDITS_ITEMS)
        c->items[box].h = (int16_t)(y - top);
    return y;
}

static int put_history(dc_credits_t *c, int y) {
    const int language = ps2_ui_language();
    y = put(c, ITEM_TITLE, TITLE_FONT, PS2_ALIGN_CENTER, 0, y, W, own_text(DC_CREDITS_HISTORY)) + 8;
    for(size_t i = 0; i < sizeof dc_credits_history / sizeof *dc_credits_history; ++i) {
        const char *text = dc_credits_history[i].text[language];
        if(dc_credits_history[i].version != NULL) { /* the date on its right */
            y += i == 0 ? 0 : 10;
            (void)put(c, ITEM_TEXT, TEXT_FONT, PS2_ALIGN_RIGHT, W / 4, y + 2, W * 3 / 4, text);
            y = put(c, ITEM_TITLE, TITLE_FONT, PS2_ALIGN_LEFT, 0, y, W / 4,
                    dc_credits_history[i].version);
            (void)add(c, ITEM_LINE, 0, y, W, 1);
            y += 6;
        } else
            y = put(c, ITEM_POINT, TEXT_FONT, PS2_ALIGN_LEFT, 18, y, W - 18, text) + 3;
    }
    return y;
}

static void start(dc_credits_t *c, uint32_t now_ms) {
    memset(c, 0, sizeof *c);
    c->now_ms = now_ms;
    snprintf(c->version, sizeof c->version, "%s %s", own_text(DC_CREDITS_VERSION),
             program_version + sizeof MARK - 1);
}

int dc_credits_open(dc_credits_t *c, uint32_t now_ms) {
    int y = 10;
    start(c, now_ms);
    y = put(c, ITEM_TITLE, TITLE_FONT, PS2_ALIGN_CENTER, 0, y, W, own_text(DC_CREDITS_GAME)) + 2;
    y = put(c, ITEM_TEXT, TEXT_FONT, PS2_ALIGN_CENTER, 0, y, W, c->version) + 10;
    (void)add(c, ITEM_RULE, W / 6, y, W * 2 / 3, 11);
    y = put(c, ITEM_TEXT, TEXT_FONT, PS2_ALIGN_CENTER, 0, y + 24, W, own_text(DC_CREDITS_BY)) + 4;
    y = put(c, ITEM_TITLE, TITLE_FONT, PS2_ALIGN_CENTER, 0, y, W, DC_CREDITS_AUTHOR) + 4;
    y = put(c, ITEM_TEXT, TEXT_FONT, PS2_ALIGN_CENTER, 0, y, W, DC_CREDITS_MAIL);
    y = put(c, ITEM_TEXT, TEXT_FONT, PS2_ALIGN_CENTER, 0, y, W, DC_CREDITS_COUNTRY) + 20;
    y = put_notice(c, y, DC_CREDITS_NOTICE, DC_CREDITS_NOTICE_WHY, DC_CREDITS_NOTICE_HOW) + 22;
    y = put_history(c, y) + 12;
    (void)add(c, ITEM_RULE, W / 6, y, W * 2 / 3, 11);
    c->height = y + 11 + FADE;
    if(c->count >= DC_CREDITS_ITEMS) {
        fprintf(stderr, "credits: more than %d pieces\n", DC_CREDITS_ITEMS);
        return -1;
    }
    return 0;
}

int dc_notice_open(dc_credits_t *c, uint32_t now_ms) {
    int y = 8;
    start(c, now_ms);
    y = put(c, ITEM_TITLE, TITLE_FONT, PS2_ALIGN_CENTER, 0, y, W, own_text(DC_CREDITS_PORTED)) + 2;
    y = put(c, ITEM_TEXT, TEXT_FONT, PS2_ALIGN_CENTER, 0, y, W, c->version) + 6;
    (void)add(c, ITEM_RULE, W / 6, y, W * 2 / 3, 11);
    y = put_notice(c, y + 19, DC_CREDITS_DISC, DC_CREDITS_DISC_WHY, DC_CREDITS_DISC_HOW);
    c->height = y;
    if(y > VIEW) {
        fprintf(stderr, "notice: %d lines of pixels, and there are %d\n", y, VIEW);
        return -1;
    }
    return 0;
}

int dc_notice_update(dc_credits_t *c, uint32_t now_ms, int button) {
    const uint32_t passed = now_ms - c->now_ms;
    const int before = c->page;
    c->page = passed >= DC_NOTICE_BUTTONS_MS;
    c->closed |= passed >= DC_NOTICE_MS || (button && before);
    return c->page != before;
}

int dc_credits_last(const dc_credits_t *c) {
    return c->height > VIEW ? c->height - VIEW : 0;
}

/* --- moving ----------------------------------------------------------------- */

typedef struct { int y, h; } span_t;

static int thumb_room(void) { return VIEW - 2 * ARROW - THUMB_H; }

static span_t part_span(const dc_credits_t *c, int part) {
    const int low = DC_CREDITS_VIEW_Y + ARROW, end = DC_CREDITS_VIEW_Y + VIEW - ARROW;
    const int last = dc_credits_last(c);
    const int thumb = low + (last > 0 ? (int)(c->at * (float)thumb_room() / (float)last + 0.5f) : 0);
    switch(part) {
    case PART_UP: return (span_t){DC_CREDITS_VIEW_Y, ARROW};
    case PART_DOWN: return (span_t){end, ARROW};
    case PART_THUMB: return (span_t){thumb, THUMB_H};
    case PART_PAGE_UP: return (span_t){low, thumb - low};
    default: return (span_t){thumb + THUMB_H, end - thumb - THUMB_H};
    }
}

static int part_at(const dc_credits_t *c, int x, int y) {
    if(x < DC_CREDITS_BAR_X || x >= DC_CREDITS_BAR_X + DC_CREDITS_BAR_W)
        return PART_NONE;
    for(int part = PART_UP; part <= PART_PAGE_DOWN; ++part) {
        const span_t s = part_span(c, part);
        if(y >= s.y && y < s.y + s.h)
            return part;
    }
    return PART_NONE;
}

static void aim(dc_credits_t *c, float at) {
    const float last = (float)dc_credits_last(c);
    c->target = at < 0.0f ? 0.0f : at > last ? last : at;
}

/* Something held: at once, and after a while again and again. */
static int repeats(int now, int before, uint32_t now_ms, uint32_t *next_ms) {
    if(now == 0)
        return 0;
    if(now != before) {
        *next_ms = now_ms + DELAY_MS + REPEAT_MS / 2;
        return 1;
    }
    if((int32_t)(now_ms - *next_ms) < 0)
        return 0;
    *next_ms = now_ms + REPEAT_MS;
    return 1;
}

static void hold_bar(dc_credits_t *c, const dc_credits_input_t *in, int *step, int *page) {
    if(!in->held)
        c->part = PART_NONE;
    if(in->pressed) {
        c->part = part_at(c, in->x, in->y);
        c->grab = in->y - part_span(c, PART_THUMB).y;
        if(in->x >= DC_CREDITS_BUTTON_X && in->x < DC_CREDITS_BUTTON_X + DC_CREDITS_BUTTON_W &&
           in->y >= DC_CREDITS_BUTTON_Y && in->y < DC_CREDITS_BUTTON_Y + DC_CREDITS_BUTTON_H)
            c->closed = 1;
    }
    c->over = c->part != PART_NONE && part_at(c, in->x, in->y) == c->part;
    if(c->part == PART_THUMB) {
        const int y = in->y - c->grab - DC_CREDITS_VIEW_Y - ARROW;
        aim(c, (float)y * (float)dc_credits_last(c) / (float)thumb_room());
        c->at = c->target; /* it goes with the hand */
    } else if(c->over && (c->part == PART_UP || c->part == PART_DOWN))
        *step = c->part == PART_UP ? -1 : 1;
    else if(c->over)
        *page = c->part == PART_PAGE_UP ? -1 : 1;
}

int dc_credits_update(dc_credits_t *c, uint32_t now_ms, const dc_credits_input_t *in) {
    const int before = (int)(c->at + 0.5f), part = c->over ? c->part : PART_NONE;
    const uint32_t passed = now_ms - c->now_ms;
    const float ms = passed > 100 ? 100.0f : (float)passed; /* after a stop, no jump */
    int step = in->step, page = in->page;
    c->now_ms = now_ms;
    c->x = in->x;
    c->y = in->y;
    hold_bar(c, in, &step, &page);
    if(step != 0 && step != c->step) {
        aim(c, c->target + (float)(step * NOTCH));
        c->step_ms = now_ms + DELAY_MS;
    } else if(step != 0 && (int32_t)(now_ms - c->step_ms) >= 0)
        aim(c, c->target + (float)step * STEP_SPEED * ms);
    c->step = step;
    if(in->stick < -24 || in->stick > 24)
        aim(c, c->target + (float)in->stick / 128.0f * STICK_SPEED * ms);
    if(repeats(page, c->page, now_ms, &c->page_ms))
        aim(c, c->target + (float)(page * PAGE));
    c->page = page;
    if(in->wheel != 0)
        aim(c, c->target + (float)(in->wheel * NOTCH));
    if(in->end != 0)
        aim(c, in->end < 0 ? 0.0f : (float)dc_credits_last(c));
    c->at += (c->target - c->at) * ms / (ms + EASE_MS);
    if(c->target - c->at < 0.5f && c->at - c->target < 0.5f)
        c->at = c->target;
    return (int)(c->at + 0.5f) != before || (c->over ? c->part : PART_NONE) != part || c->closed;
}

/* --- drawing ---------------------------------------------------------------- */

/* b over a, 0..16. */
static uint16_t mix(uint16_t a, uint16_t b, unsigned much) {
    const uint32_t rb = ((a & 0xF81Fu) * (16 - much) + (b & 0xF81Fu) * much) >> 4;
    const uint32_t g = ((a & 0x07E0u) * (16 - much) + (b & 0x07E0u) * much) >> 4;
    return (uint16_t)((rb & 0xF81Fu) | (g & 0x07E0u));
}

static void fill(const ps2_surface_t *s, int x, int y, int w, int h, uint16_t color) {
    for(int row = y < 0 ? 0 : y; row < y + h && row < s->height; ++row)
        for(int i = x < 0 ? 0 : x; i < x + w && i < s->width; ++i)
            s->pixels[row * s->stride + i] = color;
}

/* Ink over what is there, 0..16. */
static void ink(const ps2_surface_t *s, int x, int y, int w, int h, unsigned much) {
    for(int row = y < 0 ? 0 : y; row < y + h && row < s->height; ++row)
        for(int i = x < 0 ? 0 : x; i < x + w && i < s->width; ++i) {
            uint16_t *to = s->pixels + row * s->stride + i;
            *to = mix(*to, 0, much);
        }
}

static void diamond(const ps2_surface_t *s, int x, int y, int half, unsigned much) {
    for(int row = -half; row <= half; ++row) {
        const int w = half - (row < 0 ? -row : row);
        ink(s, x - w, y + row, 2 * w + 1, 1, much);
    }
}

/* A line that is lost at both ends, with three points in the middle. */
static void rule(const ps2_surface_t *s, const dc_credits_item_t *item, int y) {
    const int middle = item->x + item->w / 2, half = item->w / 2, at = y + item->h / 2;
    for(int i = 22; i < half; ++i) {
        const unsigned much = (unsigned)(12 * (half - i) / (half - 22));
        ink(s, middle - i, at, 1, 1, much);
        ink(s, middle + i, at, 1, 1, much);
    }
    diamond(s, middle, at, 5, 12);
    diamond(s, middle - 14, at, 2, 12);
    diamond(s, middle + 14, at, 2, 12);
}

static void box(const ps2_surface_t *s, const dc_credits_draw_t *d, const dc_credits_item_t *item,
                int y) {
    ink(s, item->x, y, item->w, item->h, 2);
    for(int k = 0; k < 3; ++k) {
        const int x = item->x + k, w = item->w - 2 * k, h = item->h - 2 * k;
        fill(s, x, y + k, w, 1, d->bevel[k]);
        fill(s, x, y + k, 1, h, d->bevel[k]);
        fill(s, x, y + k + h - 1, w, 1, d->bevel[5 - k]);
        fill(s, x + w - 1, y + k, 1, h, d->bevel[5 - k]);
    }
}

static void qr(const ps2_surface_t *s, const dc_credits_item_t *item, int y) {
    fill(s, item->x, y, item->w, item->h, 0xFFFF);
    for(int row = 0; row < DC_CREDITS_QR_SIDE; ++row)
        for(int i = 0; i < DC_CREDITS_QR_SIDE; ++i)
            if(dc_credits_qr[row] >> i & 1u)
                fill(s, item->x + QR_CLEAR + i * QR_DOT, y + QR_CLEAR + row * QR_DOT, QR_DOT,
                     QR_DOT, 0);
}

/* Line by line, because they are further apart than in the boxes of the menus. */
static void lines(ps2_surface_t *s, const dc_credits_draw_t *d, const dc_credits_item_t *item,
                  int y) {
    const int step = ps2_ui_font_height(item->font) + LINE;
    const char *p = item->text;
    for(; *p != '\0' && y < s->height; y += step) {
        const size_t n = ps2_ui_next_line(item->font, item->w, p);
        if(y + step > 0) {
            char line[128];
            size_t length = n < sizeof line ? n : sizeof line - 1;
            int x = item->x;
            while(length > 0 && (p[length - 1] == ' ' || p[length - 1] == '\n'))
                --length;
            memcpy(line, p, length);
            line[length] = '\0';
            if(item->align != PS2_ALIGN_LEFT)
                x += (item->w - ps2_ui_text_width(item->font, line)) /
                     (item->align == PS2_ALIGN_CENTER ? 2 : 1);
            if(item->kind == ITEM_TITLE)
                ps2_ui_draw_text(s, item->font, x, y, line, d->text[0], d->text[1]);
            else
                ps2_ui_draw_black_text(s, item->font, x, y, line);
        }
        p += n;
    }
}

/* The text comes out of the parchment little by little, unless it is the end. */
static void fade(const ps2_surface_t *s, const dc_credits_draw_t *d, int row, unsigned much) {
    uint16_t *to = s->pixels + row * s->stride;
    const uint16_t *from = d->back + (DC_CREDITS_VIEW_Y + row) * d->back_stride + DC_CREDITS_VIEW_X;
    for(int i = 0; i < s->width; ++i)
        if(to[i] != from[i])
            to[i] = mix(to[i], from[i], much);
}

typedef struct { const uint8_t *px; int w, h, stride; } frame_t;

static int bar_frame(const dc_credits_draw_t *d, unsigned frame, frame_t *f) {
    const uint8_t *r;
    uint32_t at;
    if(d->bars == NULL || d->bars_size < 8 + 16 * (frame + 1) || d->bars[4] <= frame)
        return -1;
    r = d->bars + 8 + 16 * frame;
    at = r[0] | (uint32_t)r[1] << 8 | (uint32_t)r[2] << 16 | (uint32_t)r[3] << 24;
    f->w = r[8] | r[9] << 8;
    f->h = r[10] | r[11] << 8;
    f->stride = (f->w + 7) & ~7;
    if(at > d->bars_size || (size_t)f->stride * (size_t)f->h > d->bars_size - at)
        return -1;
    f->px = d->bars + at;
    return 0;
}

static void bar_row(const dc_credits_draw_t *d, const frame_t *f, int row, int x, int y) {
    for(int i = 0; i < f->w; ++i)
        if(f->px[row * f->stride + i] != 255)
            d->surface.pixels[y * d->surface.stride + x + i] =
                d->bar_colors[f->px[row * f->stride + i]];
}

static int draw_bar(const dc_credits_t *c, const dc_credits_draw_t *d) {
    enum { TOP = 12, REPEAT = 192 }; /* the chain of the tall one, without its ends */
    static const uint8_t frames[4] = {0, 1, 3, 6};
    frame_t f;
    if(dc_credits_last(c) == 0)
        return 0;
    if(bar_frame(d, 0, &f) < 0 || f.h < TOP + REPEAT || f.w > DC_CREDITS_BAR_W)
        return -1;
    for(int i = ARROW; i < VIEW - ARROW; ++i)
        bar_row(d, &f, TOP + (i - ARROW) % REPEAT, DC_CREDITS_BAR_X, DC_CREDITS_VIEW_Y + i);
    for(int part = PART_UP; part <= PART_THUMB; ++part) {
        const span_t s = part_span(c, part);
        const int down = part != PART_THUMB && c->over && c->part == part;
        if(bar_frame(d, frames[part] + (down ? 1u : 0u), &f) < 0 || f.w > DC_CREDITS_BAR_W ||
           f.h > s.h)
            return -1;
        for(int row = 0; row < f.h; ++row)
            bar_row(d, &f, row, DC_CREDITS_BAR_X + (DC_CREDITS_BAR_W - f.w) / 2,
                    s.y + (s.h - f.h) / 2 + row);
    }
    return 0;
}

/* The title on its plate and what there is from the line `at`, in the column x. */
static ps2_surface_t pieces(const dc_credits_t *c, const dc_credits_draw_t *d, int x, int at,
                            const char *title) {
    ps2_surface_t s = d->surface, whole = d->surface;
    s.pixels += DC_CREDITS_VIEW_Y * s.stride + x;
    s.width = W;
    s.height = VIEW;
    ps2_ui_draw_text_box(&whole, TITLE_FONT, 187, 19, 260, 28, title, PS2_ALIGN_CENTER, 0, 0,
                         d->text[0], d->text[1]);
    for(int i = 0; i < c->count; ++i) {
        const dc_credits_item_t *item = &c->items[i];
        const int y = item->y - at;
        if(y >= VIEW || y + item->h <= 0)
            continue;
        switch(item->kind) {
        case ITEM_RULE: rule(&s, item, y); break;
        case ITEM_LINE: ink(&s, item->x, y, item->w, 1, 8); break;
        case ITEM_BOX: box(&s, d, item, y); break;
        case ITEM_QR: qr(&s, item, y); break;
        case ITEM_POINT:
            diamond(&s, item->x - 11, y + ps2_ui_font_height(item->font) / 2, 3, 13);
            /* fall through */
        default: lines(&s, d, item, y); break;
        }
    }
    return s;
}

void dc_notice_draw(const dc_credits_t *c, const dc_credits_draw_t *d) {
    const char *hint = own_text(DC_CREDITS_GO_ON);
    ps2_surface_t whole = d->surface;
    (void)pieces(c, d, DC_NOTICE_X, 0, "Age of Empires II");
    if(c->page)
        ps2_ui_draw_black_text(&whole, TEXT_FONT,
                               DC_NOTICE_X + (W - ps2_ui_text_width(TEXT_FONT, hint)) / 2,
                               DC_NOTICE_HINT_Y, hint);
}

int dc_credits_draw(const dc_credits_t *c, const dc_credits_draw_t *d) {
    const int at = (int)(c->at + 0.5f), last = dc_credits_last(c);
    const ps2_surface_t s = pieces(c, d, DC_CREDITS_VIEW_X, at, own_text(DC_CREDITS_TITLE));
    for(int i = 0; i < FADE; ++i) {
        if(at > i)
            fade(&s, d, i, (unsigned)(FADE - i));
        if(last - at > i)
            fade(&s, d, VIEW - 1 - i, (unsigned)(FADE - i));
    }
    return draw_bar(c, d);
}
