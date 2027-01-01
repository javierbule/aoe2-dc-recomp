#include "dc_live_help.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* 2432C0: 10C8, the line at the foot of the view, and 10CC, the panel; 1144,
 * the rows of the statistics. */
enum {
    BRIEF_X = 0x18, BRIEF_W = 0x1B0, BRIEF_LINES = 3, AGE_LINES = 6, BRIEF_FONT = 1,
    WHOLE_X = 0xF0, WHOLE_W = 400, WHOLE_EDGE = 8, WHOLE_FONT = 1, WHOLE_SMALL = 4,
    STAT_STEP = 0x16, STAT_W = 0xFB, STAT_RIGHT = 0x18, STAT_FOOT = 4,
    MORE_HELP = 49000, WHITE = 0xFFFF, TEXT_MAX = 1536
};

void dc_live_help_update(dc_live_help_t *help, const dc_live_help_item_t *item, int x, int y,
                         int held, uint64_t now_ms) {
    held = held != 0;
    if(item == NULL || item->key == 0) {
        if(help->shown)
            help->last_ms = now_ms;
        memset(&help->item, 0, sizeof help->item);
        help->shown = 0;
        help->held = held;
        return;
    }
    if(item->key != help->item.key) {
        const int again = help->shown ||
            (help->last_ms != 0 && now_ms - help->last_ms <= DC_LIVE_HELP_WAIT_MS);
        help->shown = again;
        help->since = now_ms;
        help->x = x;
        help->y = y;
    } else if(!help->shown) {
        if(abs(x - help->x) >= DC_LIVE_HELP_STILL || abs(y - help->y) >= DC_LIVE_HELP_STILL) {
            help->since = now_ms;
            help->x = x;
            help->y = y;
        }
        help->shown = held != help->held || now_ms - help->since >= DC_LIVE_HELP_WAIT_MS;
    }
    help->item = *item;
    help->held = held;
    if(help->shown)
        help->last_ms = now_ms;
}

/* The strings with a %s get the name; the rest go as they are. */
static void named(char *out, size_t size, const char *format, const char *name) {
    const char *at = strstr(format, "%s");
    if(at == NULL)
        snprintf(out, size, "%s", format);
    else
        snprintf(out, size, "%.*s%s%s", (int)(at - format), format, name != NULL ? name : "",
                 at + 2);
}

static void item_text(const dc_live_help_item_t *item, const ps2_live_world_t *w, int whole,
                      char *out, size_t size) {
    const unsigned id = whole ? item->whole : item->brief;
    out[0] = '\0';
    if(item->command.kind != PS2_LIVE_CMD_NONE)
        ps2_live_help_command(w, &item->command, whole, out, size);
    else if(id != 0)
        named(out, size, ps2_ui_string(id), item->name);
}

static void whole_panel(const char *text, ps2_surface_t *surface, const dc_live_help_view_t *view,
                        const uint8_t *paper, int paper_w, int paper_h, const uint16_t *palette) {
    const int h = view->bottom - view->top;
    const int w = WHOLE_W - 2 * WHOLE_EDGE;
    int font = WHOLE_FONT;
    for(int y = view->top; y < view->bottom && y < surface->height; ++y) {
        uint16_t *out = surface->pixels + (size_t)y * (size_t)surface->stride;
        const uint8_t *row = paper != NULL
            ? paper + (size_t)((y - view->top) % paper_h) * (size_t)paper_w : NULL;
        const int edge_y = y < view->top + 2 || y >= view->bottom - 2;
        for(int x = WHOLE_X, k = 0; x < WHOLE_X + WHOLE_W && x < surface->width; ++x) {
            const int edge = edge_y || x < WHOLE_X + 2 || x >= WHOLE_X + WHOLE_W - 2;
            out[x] = edge ? 0 : row != NULL ? palette[row[k]] : 0x2104;
            if(++k == paper_w)
                k = 0;
        }
    }
    if(ps2_ui_text_lines(font, w, text) * ps2_ui_font_height(font) > h - 2 * WHOLE_EDGE)
        font = WHOLE_SMALL;
    ps2_ui_draw_text_box(surface, font, WHOLE_X + WHOLE_EDGE, view->top + WHOLE_EDGE, w,
                         h - 2 * WHOLE_EDGE, text, PS2_ALIGN_LEFT, 0, 1, WHITE, 0);
}

void dc_live_help_draw(const dc_live_help_t *help, const ps2_live_world_t *w,
                       ps2_surface_t *surface, const dc_live_help_view_t *view,
                       const uint8_t *paper, int paper_w, int paper_h, const uint16_t *palette,
                       int stats_w) {
    char text[TEXT_MAX];
    int width = BRIEF_W, lines, height;
    if(!help->shown)
        return;
    if(help->held) {
        item_text(&help->item, w, 1, text, sizeof text);
        if(text[0] != '\0') {
            whole_panel(text, surface, view, paper, paper_w, paper_h, palette);
            return;
        }
    }
    item_text(&help->item, w, 0, text, sizeof text);
    if(text[0] == '\0')
        return;
    if(stats_w > 0 && width > view->right - STAT_RIGHT - stats_w - 12 - BRIEF_X)
        width = view->right - STAT_RIGHT - stats_w - 12 - BRIEF_X;
    lines = ps2_ui_text_lines(BRIEF_FONT, width, text);
    if(lines > (ps2_live_help_age_waits(&help->item.command) ? AGE_LINES : BRIEF_LINES)) {
        /* 24B2B0: too long for the foot of the view */
        snprintf(text, sizeof text, "%s", ps2_ui_string(MORE_HELP));
        lines = ps2_ui_text_lines(BRIEF_FONT, width, text);
    }
    height = lines * ps2_ui_font_height(BRIEF_FONT);
    if(view->bottom - 2 - height < view->free_y) /* a long message reaches here */
        return;
    ps2_ui_draw_text_box(surface, BRIEF_FONT, BRIEF_X, view->bottom - 2 - height, width, height,
                         text, PS2_ALIGN_LEFT, 0, 1, WHITE, 0);
}

static int stat_font(int mode) {
    return mode == PS2_LIVE_STATS_SCORES ? 2 : 4;
}

int dc_live_stats_width(const ps2_live_stat_t *rows, int count, int mode) {
    int widest = 0;
    for(int i = 0; i < count; ++i) {
        const int w = ps2_ui_text_width(stat_font(mode), rows[i].text);
        if(w > widest)
            widest = w;
    }
    return widest < STAT_W ? widest : STAT_W;
}

void dc_live_stats_draw(const ps2_live_stat_t *rows, int count, int mode,
                        ps2_surface_t *surface, const dc_live_help_view_t *view,
                        const uint16_t color[PS2_SCN_MAX_PLAYERS]) {
    const int font = stat_font(mode), fh = ps2_ui_font_height(font);
    const int room = view->bottom - STAT_FOOT - view->top;
    int step = STAT_STEP;
    if(count <= 0)
        return;
    if(step * count > room) /* thirteen lines are more than the view has */
        step = room / count;
    if(step < fh) {
        step = fh;
        count = room / fh;
    }
    for(int i = 0; i < count; ++i) {
        const int player = rows[i].player;
        ps2_ui_draw_text_box(surface, font, view->right - STAT_RIGHT - STAT_W,
                             view->bottom - STAT_FOOT - (i + 1) * step + (step - fh) / 2, STAT_W, fh,
                             rows[i].text, PS2_ALIGN_RIGHT, 0, 0,
                             player >= 0 && player < PS2_SCN_MAX_PLAYERS
                                 ? color[player] : 0xEA40 /* 249CF0: 004AEF */, 0);
    }
}
