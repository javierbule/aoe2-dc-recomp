#include "dc_tech_tree.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    SLP_FRAMES = 50339, SLP_BACK = 50341, SLP_AGES = 50342, SLP_EDGE = 56007, SLP_LEGEND = 56012,
    SLP_BUILDINGS = 50706, SLP_TECHS = 50729, SLP_UNITS = 50730,
    SLP_WINDOW = 50212, SLP_BUTTON = 53009,     /* .sin 50007 and 50090 */
    ATLAS_W = 1024, CELL = PS2_TECH_TREE_CELL,
    CIV_X = 0xCC, CIV_Y = 0x16, CIV_H = 0x12, CIV_LIST_W = 0xCC,
    BUTTON_Y = 0x12, BUTTON_W = 0x62, BUTTON_H = 26,
    BORDER = 3, INSIDE = 8, NEED_STEP = 0x68, NEED_H = 0x4C,
    NEED_ROW = (500 - (BORDER + 0x1E) * 2) / 0x4A,
    EDGE = 8, STILL_MS = 500, TEXT_MAX = 2048
};
#define WHITE 0xFFFFFFu

static int clamp(int v, int low, int high) {
    return v < low ? low : v > high ? high : v;
}

static const char *words(unsigned id) {
    return ps2_ui_string(id);
}

/* --- what is where ---------------------------------------------------------- */

static const char *civ_name(int civ) {
    return ps2_ui_string(0x27F6u + (unsigned)civ);
}

/* 1F68080 has a second, wider place for the names; they never fit in the first
 * one in every language. */
static int civ_width(void) {
    for(int civ = 1; civ <= PS2_TECH_TREE_CIVS; ++civ)
        if(ps2_ui_text_width(2, civ_name(civ)) > 0x3A - 6)
            return 0x6E; /* 0x66 there: 8 short for "Britanniques" */
    return 0x3A;
}

static int button_x(void) {
    return civ_width() == 0x3A ? 0x128 : 0x13E;
}

static int inside(int x, int y, int left, int top, int w, int h) {
    return x >= left && x < left + w && y >= top && y < top + h;
}

static int list_row(const dc_tech_tree_t *t) {
    return inside(t->pointer_x, t->pointer_y, CIV_X, CIV_Y + CIV_H, CIV_LIST_W,
                  CIV_H * PS2_TECH_TREE_CIVS)
        ? (t->pointer_y - CIV_Y - CIV_H) / CIV_H : -1;
}

static int over_bar(const dc_tech_tree_t *t) {
    return inside(t->pointer_x, t->pointer_y, CIV_X, CIV_Y, civ_width(), CIV_H) ||
           inside(t->pointer_x, t->pointer_y, button_x(), BUTTON_Y, BUTTON_W, BUTTON_H);
}

static int node_under(const dc_tech_tree_t *t) {
    return over_bar(t) ? -1
        : ps2_tech_tree_hit(&t->tree, t->pointer_x - t->scroll_x, t->pointer_y - t->scroll_y);
}

/* --- state ------------------------------------------------------------------ */

static void close_window(dc_tech_tree_t *t) {
    t->window = DC_TREE_NO_WINDOW;
    t->node = t->row = -1;
    t->still_ms = t->now_ms;
}

static void scroll_to(dc_tech_tree_t *t, int x, int y) {
    t->scroll_x = clamp(x, DC_TREE_W - t->tree.width, 0);
    t->scroll_y = clamp(y, DC_TREE_H - PS2_TECH_TREE_HEIGHT, 0);
}

void dc_tech_tree_open(dc_tech_tree_t *t, ps2_tech_tree_t *tree, uint8_t *atlas,
                       size_t atlas_size, uint32_t now_ms) {
    int center;
    memset(t, 0, sizeof(*t));
    t->tree = *tree;
    memset(tree, 0, sizeof(*tree));
    t->atlas = atlas;
    t->atlas_size = atlas_size;
    t->now_ms = now_ms;
    t->pointer_x = DC_TREE_W / 2;
    t->pointer_y = DC_TREE_H / 2;
    t->press_x = t->pointer_x;
    t->press_y = t->pointer_y;
    close_window(t);
    center = ps2_tech_tree_find(&t->tree, PS2_TREE_BUILDING, 0x6D);
    if(center >= 0)
        scroll_to(t, DC_TREE_W / 2 - t->tree.nodes[center].x - CELL / 2,
                  DC_TREE_H / 2 - t->tree.nodes[center].y - CELL / 2);
}

void dc_tech_tree_replace(dc_tech_tree_t *t, ps2_tech_tree_t *tree) {
    ps2_tech_tree_free(&t->tree);
    t->tree = *tree;
    memset(tree, 0, sizeof(*tree));
    t->want_civ = 0;
    close_window(t);
    scroll_to(t, t->scroll_x, t->scroll_y);
}

void dc_tech_tree_close(dc_tech_tree_t *t) {
    ps2_tech_tree_free(&t->tree);
    free(t->atlas);
    t->atlas = NULL;
}

int dc_tech_tree_update(dc_tech_tree_t *t, uint32_t now_ms, int x, int y, int move_x, int move_y) {
    const int moved = x != t->pointer_x || y != t->pointer_y;
    const uint32_t passed = now_ms - t->now_ms;
    int changed = 0;
    t->pointer_x = x;
    t->pointer_y = y;
    if(moved)
        t->still_ms = now_ms;
    if(t->window == DC_TREE_LIST) {
        const int row = list_row(t);
        t->now_ms = now_ms;
        changed = row != t->row;
        t->row = row;
        return changed;
    }
    if(t->window != DC_TREE_NO_WINDOW) { /* the help and the civilization stay until a press */
        t->now_ms = now_ms;
        return 0;
    }
    if(passed >= 27) { /* 1F73000: 32 points each 27 ms, never more than 128 */
        const int step = passed > 108 ? 128 : (int)(passed * 32 / 27);
        const int old_x = t->scroll_x, old_y = t->scroll_y;
        t->now_ms = now_ms;
        if(move_x == 0)
            move_x = x < EDGE ? -1 : x > DC_TREE_W - EDGE - 12 ? 1 : 0;
        if(move_y == 0)
            move_y = y < EDGE ? -1 : y > DC_TREE_H - EDGE - 17 ? 1 : 0;
        scroll_to(t, old_x - move_x * step, old_y - move_y * step);
        if(t->scroll_x != old_x || t->scroll_y != old_y) {
            close_window(t);
            return 1;
        }
    }
    /* 1F69900 and 1F69AA0: the way to a node is lit after half a second on it,
     * without its help, and goes with the next movement. */
    if(moved && t->node >= 0) {
        t->node = -1;
        changed = 1;
    }
    if(t->node < 0 && now_ms - t->still_ms >= STILL_MS) {
        t->node = node_under(t);
        changed |= t->node >= 0;
    }
    return changed;
}

int dc_tech_tree_press(dc_tech_tree_t *t) {
    const dc_tree_window_t window = t->window;
    const int row = list_row(t), node = node_under(t);
    close_window(t);
    if(window == DC_TREE_LIST) {
        if(row >= 0 && row + 1 != t->tree.civ)
            t->want_civ = row + 1;
        return 1;
    }
    if(window != DC_TREE_NO_WINDOW) /* 1F748A0 and 1F75640: any press closes them */
        return 1;
    t->press_x = t->pointer_x;
    t->press_y = t->pointer_y;
    if(inside(t->pointer_x, t->pointer_y, button_x(), BUTTON_Y, BUTTON_W, BUTTON_H))
        t->closed = 1;
    else if(over_bar(t))
        t->window = DC_TREE_LIST;
    else if(node >= 0) {
        t->window = DC_TREE_HELP;
        t->node = node;
    } else
        t->window = DC_TREE_CIV;
    return 1;
}

int dc_tech_tree_back(dc_tech_tree_t *t) {
    if(t->window == DC_TREE_NO_WINDOW)
        t->closed = 1;
    close_window(t);
    return 1;
}

/* --- pictures --------------------------------------------------------------- */

typedef struct {
    const dc_tech_tree_t *t;
    const dc_tech_tree_draw_t *d;
    int bad;
} view_t;
typedef struct { const uint8_t *px; int w, h, stride; } frame_t;

static unsigned le16(const uint8_t *p) { return p[0] | (unsigned)p[1] << 8; }

/* Kind 1 pictures carry their pixels; those of kind 2 are in the atlas. */
static int frame_of(view_t *v, unsigned slp, int frame, frame_t *f) {
    size_t size = 0, base, limit;
    const uint8_t *data = v->d->picture(v->d->context, slp, &size), *r;
    int atlas;
    if(data == NULL || size < 8 || frame < 0 || (unsigned)frame >= le16(data + 4) ||
       8u + 16u * ((unsigned)frame + 1) > size) {
        v->bad = 1;
        return -1;
    }
    atlas = le16(data + 6) == 2;
    r = data + 8 + 16 * frame;
    f->w = (int)le16(r + 8);
    f->h = (int)le16(r + 10);
    f->stride = atlas ? ATLAS_W : (f->w + 7) & ~7;
    base = atlas ? le16(r + 2) * (size_t)ATLAS_W + le16(r) : le16(r) | (size_t)le16(r + 2) << 16;
    limit = atlas ? v->t->atlas_size : size;
    if(f->w <= 0 || f->h <= 0 ||
       base + (size_t)f->stride * (size_t)(f->h - 1) + (size_t)f->w > limit) {
        v->bad = 1;
        return -1;
    }
    f->px = (atlas ? v->t->atlas : data) + base;
    return 0;
}

static void sprite(view_t *v, unsigned slp, int frame, int x, int y) {
    const ps2_surface_t *s = &v->d->surface;
    frame_t f;
    if(x >= DC_TREE_W || y >= DC_TREE_H || frame_of(v, slp, frame, &f) < 0)
        return;
    for(int row = y < 0 ? -y : 0; row < f.h && y + row < DC_TREE_H; ++row) {
        const uint8_t *from = f.px + row * f.stride;
        uint16_t *to = s->pixels + (y + row) * s->stride;
        for(int i = x < 0 ? -x : 0; i < f.w && x + i < DC_TREE_W; ++i)
            if(from[i] != 255)
                to[x + i] = v->d->colors[from[i]];
    }
}

static void fill(view_t *v, int x0, int y0, int x1, int y1, uint16_t color) {
    const ps2_surface_t *s = &v->d->surface;
    x0 = x0 < 0 ? 0 : x0;
    y0 = y0 < 0 ? 0 : y0;
    x1 = x1 >= DC_TREE_W ? DC_TREE_W - 1 : x1;
    y1 = y1 >= DC_TREE_H ? DC_TREE_H - 1 : y1;
    for(int y = y0; y <= y1; ++y)
        for(int x = x0; x <= x1; ++x)
            s->pixels[y * s->stride + x] = color;
}

/* A box with the texture and the edges of a .sin. */
static void box(view_t *v, unsigned slp, const uint8_t bevel[6], int x, int y, int w, int h) {
    const ps2_surface_t *s = &v->d->surface;
    frame_t f;
    if(frame_of(v, slp, 0, &f) < 0)
        return;
    for(int row = y; row < y + h && row < DC_TREE_H; ++row)
        for(int i = x; i < x + w && i < DC_TREE_W; ++i)
            s->pixels[row * s->stride + i] =
                v->d->colors[f.px[(row - y) % f.h * f.stride + (i - x) % f.w]];
    for(int k = 0; k < BORDER; ++k) {
        const uint16_t light = v->d->colors[bevel[k]], dark = v->d->colors[bevel[5 - k]];
        fill(v, x + k, y + k, x + w - 1 - k, y + k, light);
        fill(v, x + k, y + k, x + k, y + h - 1 - k, light);
        fill(v, x + k, y + h - 1 - k, x + w - 1 - k, y + h - 1 - k, dark);
        fill(v, x + w - 1 - k, y + k, x + w - 1 - k, y + h - 1 - k, dark);
    }
}
static const uint8_t window_bevel[6] = {158, 155, 151, 151, 148, 144};
static const uint8_t button_bevel[6] = {123, 91, 73, 73, 72, 58};

static void text(view_t *v, int font, int x, int y, int w, int h, const char *s, int align) {
    ps2_surface_t surface = v->d->surface;
    if(x < DC_TREE_W && x + w > 0 && y < DC_TREE_H && y + h > 0)
        ps2_ui_draw_native_text_box(&surface, font, x, y, w, h, s, align, WHITE);
}

static int fit(int font, int w, const char *s) {
    static const uint8_t smaller[4] = {2, 4, 3, 4};
    while(font < 4 && ps2_ui_text_width(font, s) > w)
        font = smaller[font];
    return font;
}

/* --- the tree --------------------------------------------------------------- */

static void node_picture(view_t *v, const ps2_tree_node_t *n, int x, int y) {
    const int shape = n->mode == 4 ? 2 : n->mode == 3 || n->mode == 2 ? 1 : 0; /* 1F72BD0 */
    const unsigned sheet = n->kind == PS2_TREE_UNIT ? SLP_UNITS
        : n->kind == PS2_TREE_TECH || n->id == 0x9B || n->id == 0xEA || n->id == 0xEB
        ? SLP_TECHS : SLP_BUILDINGS;
    sprite(v, SLP_FRAMES, (n->state != 5) + 2 * shape, x, y);
    if(n->icon >= 0)
        sprite(v, sheet, n->icon, x + 0x13, y + 1);
}

/* 1F72E90. The lines go 12 apart, as in the panel of the game: their letters
 * are those of font 4, higher than font 5. */
static void node_name(view_t *v, const ps2_tree_node_t *n, int x, int y) {
    const char *s = n->name <= 0 ? ""
        : ps2_ui_string((unsigned)n->name + (n->kind == PS2_TREE_TECH ? 10000u : 9000u));
    y += 0x20;
    while(*s != '\0') {
        char line[64];
        size_t length = strcspn(s, "\n");
        const size_t skip = length + (s[length] != '\0');
        while(length > 0 && s[length - 1] == ' ')
            --length;
        snprintf(line, sizeof line, "%.*s", (int)length, s);
        text(v, 5, x - 0x32, y, CELL + 100, 10, line, PS2_ALIGN_CENTER);
        s += skip;
        y += 12;
    }
}

static void rects(view_t *v, const ps2_tree_rect_t *r, int count, unsigned color) {
    const int x = v->t->scroll_x, y = v->t->scroll_y;
    for(int i = 0; i < count; ++i)
        if(r[i].x1 + x >= 0 && r[i].x0 + x < DC_TREE_W)
            fill(v, r[i].x0 + x, r[i].y0 + y, r[i].x1 + x, r[i].y1 + y, v->d->colors[color]);
}

static void legend_line(view_t *v, int x, int y, int w, const char *s) {
    ps2_surface_t surface = v->d->surface;
    char line[64];
    size_t length = strcspn(s, "\n");
    while(length > 0 && s[length - 1] == ' ')
        --length;
    snprintf(line, sizeof line, "%.*s", (int)length, s);
    ps2_ui_draw_black_text_box(&surface, fit(3, w, line), x, y, w, 16, line, PS2_ALIGN_LEFT, 0, 0);
}

static void legend(view_t *v) {
    static const unsigned kinds[3] = {0x4E99, 0x4E9A, 0x4E98}, states[2] = {0x4E9C, 0x4EA0};
    const int x = v->t->scroll_x, y = v->t->scroll_y;
    if(x + 0x4B + 247 <= 0)
        return;
    sprite(v, SLP_LEGEND, 0, x + 0x4B, y + 0x3B);
    for(int i = 0; i < 2; ++i) {
        const char *s = ps2_ui_string(states[i]), *second = strchr(s, '\n');
        legend_line(v, x + (i == 0 ? 0x56 : 0xB8), y + 0x3C, i == 0 ? 94 : 126, s);
        if(second != NULL)
            legend_line(v, x + (i == 0 ? 0x56 : 0xB8), y + 0x3C + 16, i == 0 ? 94 : 126,
                        second + 1);
    }
    for(int i = 0; i < 3; ++i)
        legend_line(v, x + 0xB7, y + 99 + 16 * i, 130, ps2_ui_string(kinds[i]));
}

/* --- windows ---------------------------------------------------------------- */

/* 1F73780 and 1F74A10: below the node and to its left, inside the screen. */
static void help_window(view_t *v) {
    const ps2_tree_node_t *n = &v->t->tree.nodes[v->t->node];
    ps2_surface_t surface = v->d->surface;
    char *raw = malloc(TEXT_MAX), *shown = malloc(TEXT_MAX);
    const char *source = ps2_ui_string((unsigned)n->name + 21000u), *cost;
    const int w = 0x204 + 2 * BORDER, text_w = w - 2 * (BORDER + INSIDE);
    const int needs = n->need_count > 0 ? NEED_H + 4 : 0;
    int font = 2, x, y, h, lines, step;
    if(raw == NULL || shown == NULL || n->name <= 0) {
        v->bad = raw == NULL || shown == NULL;
        goto done;
    }
    cost = strstr(source, "(<cost>");
    if(cost != NULL)
        snprintf(raw, TEXT_MAX, "%.*s\n%s", (int)(cost - source), source, cost);
    else
        snprintf(raw, TEXT_MAX, "%s", source);
    ps2_tech_tree_text(n, raw, words, shown, TEXT_MAX);
    for(size_t i = strlen(shown); i > 0 && strchr(" \r\n", shown[i - 1]) != NULL; --i)
        shown[i - 1] = '\0';
    if(n->need_count > 0) { /* "Requires:", above the pictures */
        const char *requires = ps2_ui_string(27003);
        const size_t used = strlen(shown);
        snprintf(shown + used, TEXT_MAX - used, "\n%s", requires + strspn(requires, "\r\n"));
    }
    for(;; font = font == 2 ? 3 : 4) {
        lines = ps2_ui_text_lines(font, text_w, shown);
        h = lines * ps2_ui_font_height(font) + 2 * (BORDER + INSIDE) + needs;
        if(h <= DC_TREE_H - 0x30 || font == 4)
            break;
    }
    /* 1F74CF0, with the font's height and one more (1F743E0); never less than
     * the text takes. */
    step = ps2_ui_font_height(font) + 1 + 2;
    y = 2 * (BORDER + INSIDE) + step * lines;
    if(n->need_count > 0)
        y += step * 2 + (n->need_count + NEED_ROW - 1) / NEED_ROW * 0x26 - 8;
    h = y > h ? y : h;
    h = clamp(h, 0x32, DC_TREE_H - 0x30);
    x = clamp(n->x + v->t->scroll_x - w - 2, 0x18, DC_TREE_W - 0x18 - w);
    y = clamp(n->y + v->t->scroll_y + CELL + 2, 0x18, DC_TREE_H - 0x18 - h);
    box(v, SLP_WINDOW, window_bevel, x, y, w, h);
    ps2_ui_draw_native_wrapped_text_box(&surface, font, x + BORDER + INSIDE, y + BORDER + INSIDE,
                                        text_w, h - 2 * (BORDER + INSIDE) - needs, shown,
                                        PS2_ALIGN_LEFT, WHITE);
    for(int pass = 0; pass < 2; ++pass)
        for(int i = 0; i < n->need_count; ++i) {
            const int nx = x + BORDER + 0x1E + i * NEED_STEP, ny = y + h - BORDER - INSIDE - NEED_H;
            if(n->needs[i] < 0)
                continue;
            if(pass == 0)
                node_picture(v, &v->t->tree.nodes[n->needs[i]], nx, ny);
            else
                node_name(v, &v->t->tree.nodes[n->needs[i]], nx, ny);
        }
done:
    free(raw);
    free(shown);
}

/* 1F75420: the text about the civilization, to a side of the pointer or in the
 * middle, and above it, below it or in the middle. */
static void civ_window(view_t *v) {
    ps2_surface_t surface = v->d->surface;
    const char *s = ps2_ui_string(0x4EB5u + (unsigned)v->t->tree.civ);
    const int px = v->t->press_x, py = v->t->press_y;
    int font = 2, x, y, h;
    for(;; font = font == 2 ? 3 : 4) {
        h = ps2_ui_text_lines(font, 0x1CB, s) * ps2_ui_font_height(font) + 0x10;
        if(h <= DC_TREE_H - 0x30 || font == 4)
            break;
    }
    h = clamp(h, 0x32, DC_TREE_H - 0x30);
    x = px + 0x1F8 <= DC_TREE_W ? px + 5 : px - 0x1E0 < 0x18 ? DC_TREE_W / 2 - 0xED : px - 0x1E0;
    y = py - 0x25 - h >= 0 ? py - 5 - h : py + 0x25 + h > DC_TREE_H ? (DC_TREE_H - h) / 2 : py + 5;
    box(v, SLP_WINDOW, window_bevel, x, y, 0x1DB, h);
    ps2_ui_draw_native_wrapped_text_box(&surface, font, x + 8, y + 8, 0x1CB, h - 0x10, s,
                                        PS2_ALIGN_LEFT, WHITE);
}

static void civ_list(view_t *v) {
    box(v, SLP_WINDOW, window_bevel, CIV_X, CIV_Y + CIV_H, CIV_LIST_W,
        CIV_H * PS2_TECH_TREE_CIVS + BORDER);
    for(int i = 0; i < PS2_TECH_TREE_CIVS; ++i) {
        ps2_surface_t surface = v->d->surface;
        const char *name = civ_name(i + 1);
        ps2_ui_draw_native_text_box(&surface, fit(2, CIV_LIST_W - 12, name), CIV_X + 6,
                                    CIV_Y + CIV_H * (i + 1) + 2, CIV_LIST_W - 12, CIV_H, name,
                                    PS2_ALIGN_LEFT, i == v->t->row ? 0x00FFFFu : WHITE);
    }
}

int dc_tech_tree_draw(const dc_tech_tree_t *t, const dc_tech_tree_draw_t *draw) {
    view_t v = {t, draw, 0};
    ps2_surface_t surface = draw->surface;
    const int x = t->scroll_x, y = t->scroll_y, w = civ_width();
    const char *cancel = ps2_ui_string(0xFA2), *civ = civ_name(t->tree.civ);
    int font;
    for(int i = x % 150; i < DC_TREE_W; i += 150) /* 1F70FE0 */
        sprite(&v, SLP_BACK, 2, i, y - 16);
    sprite(&v, SLP_EDGE, 0, x, y - 16);
    sprite(&v, SLP_EDGE, 1, x + t->tree.width - 31, y - 16);
    legend(&v);
    rects(&v, t->tree.lines, t->tree.line_count, 10);
    for(int pass = 0; pass < 2; ++pass)
        for(int i = 0; i < t->tree.node_count; ++i) {
            const ps2_tree_node_t *n = &t->tree.nodes[i];
            if(n->x + x + CELL + 50 <= 0 || n->x + x - 50 >= DC_TREE_W)
                continue;
            if(pass == 0)
                node_picture(&v, n, n->x + x, n->y + y);
            else
                node_name(&v, n, n->x + x, n->y + y);
        }
    if(t->node >= 0) {
        ps2_tree_rect_t path[PS2_TECH_TREE_PATH_RECTS];
        rects(&v, path, ps2_tech_tree_path(&t->tree, t->node, path), 0x86);
    }
    { /* 1F6A3A0: the ages stay at the left, all without their halo here */
        const int hidden = -y > 0x3B ? -y - 0x3B : 0, top = -y > 0x3B ? 0 : 0x3B + y;
        sprite(&v, SLP_AGES, 4, 10, top - hidden);
    }
    box(&v, SLP_BUTTON, button_bevel, CIV_X, CIV_Y, w, CIV_H);
    font = fit(2, w - 6, civ);
    ps2_ui_draw_native_text_box(&surface, font, CIV_X + 3,
                                CIV_Y + (CIV_H - ps2_ui_font_height(font)) / 2, w - 6, CIV_H,
                                civ, PS2_ALIGN_LEFT, WHITE);
    box(&v, SLP_BUTTON, button_bevel, button_x(), BUTTON_Y, BUTTON_W, BUTTON_H);
    font = fit(2, BUTTON_W - 6, cancel);
    ps2_ui_draw_native_text_box(&surface, font, button_x() + 3,
                                BUTTON_Y + (BUTTON_H - ps2_ui_font_height(font)) / 2,
                                BUTTON_W - 6, BUTTON_H, cancel, PS2_ALIGN_CENTER, WHITE);
    if(t->window == DC_TREE_HELP && t->node >= 0)
        help_window(&v);
    else if(t->window == DC_TREE_CIV)
        civ_window(&v);
    else if(t->window == DC_TREE_LIST)
        civ_list(&v);
    return v.bad ? -1 : 0;
}
