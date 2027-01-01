/* The credits of this port in the five languages: each text in its place and
 * whole, how it moves and stops, and what is drawn at each height.
 * AOE2DC_TEXT_SHOTS=folder writes the whole text of each language. */
#include "dc_credits.h"
#include "dc_credits_text.h"
#include "dc_version.h"
#include "drs.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH = 640, HEIGHT = 448, LINES = 256, GUARD = 0x1234 };

static ps2_ui_text_probe_t lines[LINES];
static int line_count;
static uint16_t frame[WIDTH * HEIGHT], shown[WIDTH * HEIGHT], back[WIDTH * HEIGHT], colors[256];
static uint8_t bars[8 + 16 * 8 + 24 * 256];

static void keep_line(const ps2_ui_text_probe_t *line) {
    assert(line_count < LINES);
    if(line->length != 0)
        lines[line_count++] = *line;
}

/* A bar like that of the disc: the same sizes, one colour in each picture. */
static void make_bars(void) {
    static const int sizes[8][2] = {{20, 255}, {13, 12}, {13, 12}, {13, 12}, {13, 12},
                                    {20, 187}, {16, 20}, {16, 20}};
    const uint32_t at = 8 + 16 * 8;
    bars[4] = 8;
    for(int i = 0; i < 8; ++i) {
        uint8_t *r = bars + 8 + 16 * i;
        r[0] = (uint8_t)at;
        r[1] = (uint8_t)(at >> 8);
        r[8] = (uint8_t)sizes[i][0];
        r[10] = (uint8_t)sizes[i][1];
    }
    memset(bars + at, 7, 24 * 256);
    colors[7] = 0xF81F;
}

static dc_credits_draw_t target(uint16_t *pixels) {
    return (dc_credits_draw_t){.surface = {pixels, WIDTH, WIDTH, HEIGHT}, .back = back,
                               .back_stride = WIDTH, .bevel = {1, 2, 3, 4, 5, 6},
                               .text = {0xFFFF, 0x2104}, .bar_colors = colors, .bars = bars,
                               .bars_size = sizeof bars};
}

static void draw(const dc_credits_t *c, uint16_t *pixels) {
    const dc_credits_draw_t d = target(pixels);
    memcpy(pixels, back, sizeof back);
    assert(dc_credits_draw(c, &d) == 0);
}

static int moved(dc_credits_t *c, uint32_t *now, int ms, dc_credits_input_t in) {
    int changed = 0;
    for(; ms > 0; ms -= 16) {
        changed |= dc_credits_update(c, *now += 16, &in);
        in.pressed = 0;
        assert(c->at >= 0.0f && c->at <= (float)dc_credits_last(c));
    }
    return changed;
}

static const dc_credits_item_t *find(const dc_credits_t *c, const char *text) {
    for(int i = 0; i < c->count; ++i)
        if(c->items[i].text != NULL && strcmp(c->items[i].text, text) == 0)
            return &c->items[i];
    fprintf(stderr, "credits: \"%s\" is missing\n", text);
    abort();
}

static void check_places(const dc_credits_t *c) {
    const int language = ps2_ui_language();
    const dc_credits_item_t *a;
    char version[64];
    assert(find(c, DC_CREDITS_AUTHOR)->y < find(c, DC_CREDITS_MAIL)->y);
    assert(find(c, DC_CREDITS_MAIL)->y < find(c, DC_CREDITS_COUNTRY)->y);
    a = find(c, DC_CREDITS_ADDRESS); /* in one line, to be copied */
    assert(ps2_ui_text_width(a->font, a->text) <= a->w);
    snprintf(version, sizeof version, "%s " AOE2DC_VERSION, dc_credits_text[DC_CREDITS_VERSION][language]);
    assert(strcmp(c->version, version) == 0);
    assert(strcmp(dc_credits_history[0].version, AOE2DC_VERSION) == 0);
    for(int i = 0; i < DC_CREDITS_TEXTS; ++i)
        if(i != DC_CREDITS_TITLE && i != DC_CREDITS_VERSION &&
           (i < DC_CREDITS_PORTED || i > DC_CREDITS_GO_ON)) /* those of the notice */
            (void)find(c, dc_credits_text[i][language]);
    for(size_t i = 0; i < sizeof dc_credits_history / sizeof *dc_credits_history; ++i)
        (void)find(c, dc_credits_history[i].text[language]);
    for(int i = 0; i < c->count; ++i) {
        a = &c->items[i];
        assert(a->x >= 0 && a->y >= 0 && a->x + a->w <= DC_CREDITS_VIEW_W && a->y + a->h <= c->height);
        for(int j = 0; j < i; ++j) { /* a frame has things inside; a date is beside its version */
            const dc_credits_item_t *b = &c->items[j];
            const int in = a->x >= b->x && a->y >= b->y && a->x + a->w <= b->x + b->w &&
                           a->y + a->h <= b->y + b->h;
            const int w = a->text == NULL ? a->w : ps2_ui_text_width(a->font, a->text);
            if(b->text == NULL && in)
                continue;
            if(a->x < b->x + b->w && b->x < a->x + (w < a->w ? w : a->w) &&
               a->y < b->y + b->h && b->y < a->y + a->h) {
                fprintf(stderr, "%s: \"%s\" over \"%s\"\n", ps2_ui_language_code(language),
                        a->text ? a->text : "-", b->text ? b->text : "-");
                abort();
            }
        }
    }
}

/* Every height: nothing out of its place, and the same text one line higher. */
static void check_heights(dc_credits_t *c) {
    const int last = dc_credits_last(c), x1 = DC_CREDITS_VIEW_X + DC_CREDITS_VIEW_W;
    int seen = 0;
    for(int at = 0; at <= last; ++at) {
        c->at = c->target = (float)at;
        line_count = 0;
        ps2_ui_text_probe = keep_line;
        draw(c, frame);
        ps2_ui_text_probe = NULL;
        for(int i = 1; i < line_count; ++i) { /* 0 is the title */
            assert(!lines[i].cut && lines[i].x >= 0 && lines[i].x + lines[i].w <= DC_CREDITS_VIEW_W);
            seen += lines[i].y == 0;
        }
        for(int y = 0; y < HEIGHT; ++y)
            for(int x = 0; x < WIDTH; ++x) {
                const int view = y >= DC_CREDITS_VIEW_Y && y < DC_CREDITS_VIEW_Y + DC_CREDITS_VIEW_H;
                if((view && ((x >= DC_CREDITS_VIEW_X && x < x1) ||
                             (x >= DC_CREDITS_BAR_X && x < DC_CREDITS_BAR_X + DC_CREDITS_BAR_W))) ||
                   (y >= 19 && y < 47 && x >= 187 && x < 447))
                    continue;
                assert(frame[y * WIDTH + x] == GUARD);
            }
        if(at > 0)
            for(int y = DC_CREDITS_VIEW_Y + 20; y < DC_CREDITS_VIEW_Y + DC_CREDITS_VIEW_H - 20; ++y)
                assert(memcmp(frame + y * WIDTH + DC_CREDITS_VIEW_X,
                              shown + (y + 1) * WIDTH + DC_CREDITS_VIEW_X,
                              DC_CREDITS_VIEW_W * sizeof *frame) == 0);
        memcpy(shown, frame, sizeof shown);
    }
    assert(seen > 20);
}

static void check_moving(dc_credits_t *c) {
    const dc_credits_input_t none = {0};
    const int last = dc_credits_last(c), bar = DC_CREDITS_BAR_X + 10;
    uint32_t now = 1000;
    float at;
    assert(dc_credits_open(c, now) == 0 && c->at == 0.0f);
    assert(!moved(c, &now, 200, none));                                        /* at rest */
    assert(!moved(c, &now, 500, (dc_credits_input_t){.step = -1}) && c->at == 0.0f);
    assert(moved(c, &now, 16, (dc_credits_input_t){.step = 1}));               /* one press */
    (void)moved(c, &now, 1000, none);
    assert(c->at > 20.0f && c->at < 60.0f);
    at = c->at;
    (void)moved(c, &now, 1000, (dc_credits_input_t){.step = 1});               /* held */
    assert(c->at > at + 150.0f && c->at < at + 400.0f);
    (void)moved(c, &now, 60000, (dc_credits_input_t){.step = 1});
    assert(c->at == (float)last && !moved(c, &now, 100, (dc_credits_input_t){.step = 1}));
    (void)moved(c, &now, 60000, (dc_credits_input_t){.stick = -128});
    assert(c->at == 0.0f && !moved(c, &now, 500, (dc_credits_input_t){.stick = 20}));
    (void)moved(c, &now, 100, (dc_credits_input_t){.page = 1});                /* a page */
    (void)moved(c, &now, 1000, none);
    assert(c->at > DC_CREDITS_VIEW_H / 2 && c->at < DC_CREDITS_VIEW_H);
    (void)moved(c, &now, 16, (dc_credits_input_t){.end = 1});
    (void)moved(c, &now, 2000, none);
    assert(c->at == (float)last);
    (void)moved(c, &now, 16, (dc_credits_input_t){.end = -1});
    (void)moved(c, &now, 2000, none);
    assert(c->at == 0.0f);
    (void)moved(c, &now, 16, (dc_credits_input_t){.wheel = 2});
    (void)moved(c, &now, 2000, none);
    assert(c->at > 40.0f && c->at < 120.0f);

    (void)moved(c, &now, 16, (dc_credits_input_t){.end = -1});                 /* the bar */
    (void)moved(c, &now, 2000, none);
    (void)moved(c, &now, 16, (dc_credits_input_t){.x = bar, .y = DC_CREDITS_VIEW_Y + 20,
                                                  .held = 1, .pressed = 1});
    (void)moved(c, &now, 16, (dc_credits_input_t){.x = 5, .y = 447, .held = 1});
    assert(c->at == (float)last);                                 /* the hand may go away */
    (void)moved(c, &now, 16, (dc_credits_input_t){.x = 5, .y = 0, .held = 1});
    assert(c->at == 0.0f);
    (void)moved(c, &now, 16, none);
    assert(!moved(c, &now, 100, (dc_credits_input_t){.x = bar, .y = 200, .held = 1}));
    (void)moved(c, &now, 16, (dc_credits_input_t){.x = bar, .y = DC_CREDITS_VIEW_Y + DC_CREDITS_VIEW_H - 4,
                                                  .held = 1, .pressed = 1});
    (void)moved(c, &now, 1000, none);
    assert(c->at > 20.0f && c->at < 60.0f);
    (void)moved(c, &now, 16, (dc_credits_input_t){.x = bar, .y = DC_CREDITS_VIEW_Y + DC_CREDITS_VIEW_H - 40,
                                                  .held = 1, .pressed = 1});
    (void)moved(c, &now, 1000, none);
    assert(c->at > DC_CREDITS_VIEW_H / 2);
    assert(!c->closed);
    (void)moved(c, &now, 16, (dc_credits_input_t){.x = DC_CREDITS_BUTTON_X + 5, .y = DC_CREDITS_BUTTON_Y + 5,
                                                  .held = 1, .pressed = 1});
    assert(c->closed);
}

/* All of it in one screen, from the first moment, and when it goes away. */
static void check_notice(dc_credits_t *c) {
    const int language = ps2_ui_language();
    const dc_credits_draw_t d = target(frame);
    const dc_credits_item_t *address;
    char version[64];
    assert(dc_notice_open(c, 500) == 0 && !c->closed && c->height <= DC_CREDITS_VIEW_H);
    snprintf(version, sizeof version, "%s " AOE2DC_VERSION, dc_credits_text[DC_CREDITS_VERSION][language]);
    (void)find(c, version);
    (void)find(c, dc_credits_text[DC_CREDITS_DISC][language]);
    (void)find(c, dc_credits_text[DC_CREDITS_DISC_WHY][language]);
    (void)find(c, dc_credits_text[DC_CREDITS_DISC_HOW][language]);
    assert(strstr(find(c, dc_credits_text[DC_CREDITS_PORTED][language])->text, DC_CREDITS_AUTHOR) != NULL);
    address = find(c, DC_CREDITS_ADDRESS);
    assert(ps2_ui_text_width(address->font, address->text) <= address->w);
    for(int pass = 0; pass < 2; ++pass) {
        memcpy(frame, back, sizeof frame);
        line_count = 0;
        ps2_ui_text_probe = keep_line;
        dc_notice_draw(c, &d);
        ps2_ui_text_probe = NULL;
        for(int i = 0; i < line_count; ++i) /* 0 is the title; the last one, the button */
            assert(!lines[i].cut && lines[i].x >= 0 && lines[i].y >= 0 &&
                   lines[i].x + lines[i].w <= (i == 0 || (pass && i == line_count - 1)
                                               ? WIDTH : DC_CREDITS_VIEW_W));
        for(int y = 0; y < HEIGHT; ++y) /* a margin for the televisions */
            for(int x = 0; x < WIDTH; ++x)
                if(x < 48 || x >= WIDTH - 48 || y < 19 || y >= (pass ? 412 : 372))
                    assert(frame[y * WIDTH + x] == GUARD);
        if(pass == 0) {
            assert(!dc_notice_update(c, 500 + DC_NOTICE_BUTTONS_MS - 1, 1) && !c->closed);
            assert(dc_notice_update(c, 500 + DC_NOTICE_BUTTONS_MS, 0) && !c->closed);
        }
    }
    assert(!dc_notice_update(c, 500 + DC_NOTICE_MS - 1, 0) && !c->closed);
    (void)dc_notice_update(c, 500 + DC_NOTICE_MS, 0);
    assert(c->closed);
    assert(dc_notice_open(c, 0xFFFFFF00u) == 0);  /* the clock may turn over */
    (void)dc_notice_update(c, 2000, 0);
    assert(!c->closed);
    (void)dc_notice_update(c, 2016, 1);
    assert(c->closed);
}

static void write_whole(dc_credits_t *c, const char *folder) {
    char path[512];
    FILE *f;
    snprintf(path, sizeof path, "%s/credits-%s.ppm", folder, ps2_ui_language_code(ps2_ui_language()));
    f = fopen(path, "wb");
    assert(f != NULL);
    fprintf(f, "P6\n%d %d\n255\n", DC_CREDITS_VIEW_W, c->height);
    for(int y = 0; y < c->height; ++y) {
        const int last = dc_credits_last(c), at = y - DC_CREDITS_VIEW_H / 2;
        const int top = at < 0 ? 0 : at > last ? last : at;
        if(y == 0 || c->at != (float)top) {
            c->at = (float)top;
            draw(c, frame);
        }
        for(int x = 0; x < DC_CREDITS_VIEW_W; ++x) {
            const uint16_t p = frame[(DC_CREDITS_VIEW_Y + y - top) * WIDTH + DC_CREDITS_VIEW_X + x];
            const unsigned char rgb[3] = {(unsigned char)(p >> 11 << 3), (unsigned char)((p >> 5 & 63) << 2),
                                          (unsigned char)((p & 31) << 3)};
            fwrite(rgb, 1, 3, f);
        }
    }
    fclose(f);
}

int main(int argc, char **argv) {
    static dc_credits_t c;
    assert(argc == 3);
    assert(ps2_ui_load(argv[1]) == 0);
    make_bars();
    for(int language = 0; language < PS2_LANGUAGE_COUNT; ++language) {
        assert(ps2_ui_select_language(argv[2], language) == 0);
        for(int i = 0; i < WIDTH * HEIGHT; ++i)
            back[i] = GUARD;
        assert(dc_credits_open(&c, 0) == 0);
        assert(dc_credits_last(&c) > 2 * DC_CREDITS_VIEW_H);
        check_places(&c);
        check_heights(&c);
        check_moving(&c);
        check_notice(&c);
        assert(dc_credits_open(&c, 0) == 0);
        if(getenv("AOE2DC_TEXT_SHOTS") != NULL)
            write_whole(&c, getenv("AOE2DC_TEXT_SHOTS"));
        printf("credits %s: %d pieces, %d lines of pixels\n", ps2_ui_language_code(language), c.count,
               c.height);
    }
    { /* a wrong picture is an error, not a wild read */
        dc_credits_draw_t d = target(frame);
        d.bars_size = 100;
        assert(dc_credits_draw(&c, &d) < 0);
        d.bars = NULL;
        assert(dc_credits_draw(&c, &d) < 0);
    }
    printf("credits: five languages, every height, keys, stick, bar and button; %zu bytes OK\n", sizeof c);
    return 0;
}
