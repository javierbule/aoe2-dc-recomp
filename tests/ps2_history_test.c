/* The History of the main menu: its 49 texts line by line in the five
 * languages, the keys, the bars and the pointer, and what it takes.
 * AOE2DC_TEXT_SHOTS=folder writes the first and last lines of each text. */
#include "dc_history.h"
#include "disc_read.h"
#include "drs.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH = 640, HEIGHT = 448, LINES = 64 };

static FILE *archive;
static drs_archive_t interface;
static uint8_t *back, *bars;
static uint32_t bars_size;
static uint16_t frame[WIDTH * HEIGHT], colors[256];
static ps2_ui_text_probe_t lines[LINES];
static int line_count, problems, scenes, text_lines;
static size_t most;
static ps2_history_t history;
static FILE *overlay;

static int read_file(void *context, uint32_t offset, void *out, size_t size) {
    return disc_read_exact(context, offset, out, size);
}

static const ps2_history_file_t *file(FILE *f) {
    static ps2_history_file_t files[2];
    const int i = f == archive;
    files[i] = (ps2_history_file_t){read_file, f};
    return &files[i];
}

static void keep_line(const ps2_ui_text_probe_t *line) {
    if(line->length != 0) {
        assert(line_count < LINES);
        lines[line_count++] = *line;
    }
}

static void show(dc_history_t *h, int row) {
    static const int slps[2] = {PS2_HISTORY_LARGE, PS2_HISTORY_SMALL};
    ps2_history_picture_t p[2];
    char *text = ps2_history_text(&history, file(overlay), row);
    size_t bytes;
    assert(text != NULL);
    for(int i = 0; i < 2; ++i) {
        uint32_t at, size;
        assert(drs_find(&interface, "slp", slps[i], &at, &size) == 0);
        assert(ps2_history_picture(&p[i], file(archive), at, size, row) == 0);
    }
    /* the drawings stay in their places: 17F x B9 and D8 x A1 */
    assert(p[0].w <= 0x17F && p[0].h <= 0xB9 && p[1].w <= 0xD8 && 300 + p[1].h <= HEIGHT);
    bytes = history.size[row] + (size_t)p[0].stride * p[0].h + (size_t)p[1].stride * p[1].h;
    assert(dc_history_show(h, row, text, &p[0], &p[1]) == 0);
    bytes += (size_t)(h->views[1].count + 1) * sizeof *h->lines + sizeof *h;
    if(bytes > most)
        most = bytes;
    h->want = -1;
}

static void draw(const dc_history_t *h) {
    const dc_history_draw_t d = {{frame, WIDTH, WIDTH, HEIGHT}, colors, bars, bars_size};
    const uint32_t at = back[8] | back[9] << 8 | back[10] << 16;
    for(int i = 0; i < WIDTH * HEIGHT; ++i)
        frame[i] = colors[back[at + (uint32_t)i]];
    line_count = 0;
    ps2_ui_text_probe = keep_line;
    assert(dc_history_draw(h, &d) == 0);
    ps2_ui_text_probe = NULL;
}

static void problem(const char *scene, const char *what, int a) {
    ++problems;
    printf("%s, %s: %s: \"%.*s\" (%d,%d %dx%d in %d %dx%d)\n",
           ps2_ui_language_code(ps2_ui_language()), scene, what, (int)lines[a].length,
           lines[a].text, lines[a].x, lines[a].y, lines[a].w, lines[a].h, lines[a].box_x,
           lines[a].box_w, lines[a].box_h);
}

static void check(const char *scene) {
    ++scenes;
    for(int i = 0; i < line_count; ++i) {
        const ps2_ui_text_probe_t *a = &lines[i];
        if(a->x < 0 || a->y < 0 || a->x + a->w > WIDTH || a->y + a->h > HEIGHT)
            problem(scene, "out of the screen", i);
        if(a->w > a->box_w)
            problem(scene, "wider than its place", i);
        if(a->cut)
            problem(scene, "cut", i);
        for(int j = 0; j < i; ++j)
            if(a->x < lines[j].x + lines[j].w && lines[j].x < a->x + a->w &&
               a->y + 3 < lines[j].y + lines[j].h && lines[j].y + 3 < a->y + a->h)
                problem(scene, "over another", i);
    }
}

static void shot(const char *scene) {
    const char *folder = getenv("AOE2DC_TEXT_SHOTS");
    char path[512];
    FILE *f;
    if(folder == NULL)
        return;
    snprintf(path, sizeof path, "%s/%s-%s.ppm", folder, scene,
             ps2_ui_language_code(ps2_ui_language()));
    f = fopen(path, "wb");
    assert(f != NULL);
    fprintf(f, "P6\n%d %d\n255\n", WIDTH, HEIGHT);
    for(int i = 0; i < WIDTH * HEIGHT; ++i) {
        const uint16_t p = frame[i];
        const uint8_t rgb[3] = {(uint8_t)((p >> 11) * 255 / 31), (uint8_t)(((p >> 5) & 63) * 255 / 63),
                                (uint8_t)((p & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

/* Every letter of the text is in a line, no word is split and no letter is
 * missing in the font. */
static void check_lines(const dc_history_t *h, const char *scene) {
    const int count = h->views[1].count;
    for(const char *p = h->text; *p != '\0'; ++p)
        if((unsigned char)*p > ' ' && (unsigned char)*p != 0xA0) {
            const char one[2] = {*p, '\0'};
            if(ps2_ui_text_width(2, one) <= 0) {
                printf("%s: letter %d without a drawing\n", scene, (unsigned char)*p);
                ++problems;
            }
        }
    for(int i = 1; i < count; ++i) {
        const char *p = h->text + h->lines[i];
        assert(h->lines[i] > h->lines[i - 1]);
        if(p[-1] != ' ' && p[-1] != '\n' && p[-1] != '-') {
            printf("%s: line %d splits a word: %.12s\n", scene, i, p - 6);
            ++problems;
        }
    }
    text_lines += count;
}

static void check_texts(void) {
    dc_history_t h;
    char scene[60];
    dc_history_open(&h, 0);
    for(int row = 0; row < PS2_HISTORY_ROWS; ++row) {
        const char *name = ps2_ui_string(PS2_HISTORY_TITLES + (unsigned)row);
        const dc_history_view_t *v = &h.views[1];
        assert((name[strspn(name, " ")] != '\0') == ps2_history_has_text(row));
        if(!ps2_history_has_text(row))
            continue;
        show(&h, row);
        assert(v->first == 0 && h.shown == row);
        h.selected = row;
        h.focus = DC_HISTORY_TEXT;
        h.views[0].first = row > 13 ? row - 13 : 0;
        snprintf(scene, sizeof scene, "history %d", row);
        check_lines(&h, scene);
        for(int step = 0;; ++step) { /* the triggers, to the end */
            const int first = v->first;
            int body = 0;
            draw(&h);
            snprintf(scene, sizeof scene, "history %d page %d", row, step);
            check(scene);
            for(int i = 0; i < line_count; ++i)
                body += lines[i].text >= h.text && lines[i].text < h.text + history.size[row];
            assert(body > 0 || v->count == 0);
            if(step == 0)
                shot(scene);
            if(!dc_history_key(&h, DC_HISTORY_PAGE_DOWN)) {
                assert(v->first == (v->count > v->visible ? v->count - v->visible : 0));
                snprintf(scene, sizeof scene, "history %d end", row);
                shot(scene);
                break;
            }
            assert(v->first > first && v->first <= first + v->visible);
        }
    }
    dc_history_close(&h);
}

static int press_at(dc_history_t *h, uint32_t now, int x, int y) {
    (void)dc_history_update(h, now, x, y, DC_HISTORY_NO_KEY, 0);
    return dc_history_press(h);
}

static void check_keys(void) {
    dc_history_t h;
    uint32_t now = 1000;
    int seen = 0, y;
    dc_history_open(&h, now);
    assert(h.focus == DC_HISTORY_LIST && h.selected == 0 && h.shown == -1);
    assert(h.views[0].visible == 14 && h.views[1].visible == 9);
    show(&h, 0);
    /* down to the end: the two empty rows are skipped, and nothing opens */
    for(int i = 0; i < 80; ++i) {
        const int old = h.selected;
        (void)dc_history_key(&h, DC_HISTORY_DOWN);
        assert(ps2_history_has_text(h.selected) && h.selected >= old && h.selected <= old + 2);
        assert(h.selected >= h.views[0].first && h.selected < h.views[0].first + 14);
        seen += h.selected != old;
    }
    assert(seen == 48 && h.selected == 50 && h.views[0].first == 37 && h.want == -1);
    /* the pointer is on the row, so A opens it */
    assert(dc_history_press(&h) == 1 && h.want == 50);
    show(&h, 50);
    assert(dc_history_press(&h) == 1 && h.want == -1); /* already open */
    for(int i = 0; i < 80; ++i) {
        (void)dc_history_key(&h, i < 10 ? DC_HISTORY_PAGE_UP : DC_HISTORY_UP);
        assert(ps2_history_has_text(h.selected));
        assert(h.selected >= h.views[0].first && h.selected < h.views[0].first + 14);
    }
    assert(h.selected == 0 && h.views[0].first == 0);
    for(int i = 0; i < 10; ++i) {
        (void)dc_history_key(&h, DC_HISTORY_PAGE_DOWN);
        assert(ps2_history_has_text(h.selected));
        assert(h.selected >= h.views[0].first && h.selected < h.views[0].first + 14);
    }
    assert(h.selected == 50);
    /* list, button, text and list again */
    (void)dc_history_key(&h, DC_HISTORY_RIGHT);
    assert(h.focus == DC_HISTORY_BUTTON);
    (void)dc_history_key(&h, DC_HISTORY_RIGHT);
    assert(h.focus == DC_HISTORY_TEXT);
    (void)dc_history_key(&h, DC_HISTORY_RIGHT);
    assert(h.focus == DC_HISTORY_LIST && dc_history_press(&h) == 1 && h.part == 0);
    (void)dc_history_key(&h, DC_HISTORY_LEFT);
    (void)dc_history_key(&h, DC_HISTORY_LEFT);
    assert(h.focus == DC_HISTORY_BUTTON && !h.closed);
    assert(dc_history_press(&h) == 1 && h.closed);
    h.closed = 0;
    /* a held key waits 250 ms and repeats every 100 */
    show(&h, 0);
    (void)dc_history_key(&h, DC_HISTORY_LEFT);
    (void)dc_history_key(&h, DC_HISTORY_LEFT);
    assert(h.focus == DC_HISTORY_TEXT && h.views[1].first == 0 && h.views[1].count > 30);
    assert(dc_history_update(&h, now, h.pointer_x, h.pointer_y, DC_HISTORY_DOWN, 0) == 1);
    assert(h.views[1].first == 1);
    assert(dc_history_update(&h, now += 249, h.pointer_x, h.pointer_y, DC_HISTORY_DOWN, 0) == 0);
    assert(dc_history_update(&h, now += 1, h.pointer_x, h.pointer_y, DC_HISTORY_DOWN, 0) == 1);
    assert(dc_history_update(&h, now += 99, h.pointer_x, h.pointer_y, DC_HISTORY_DOWN, 0) == 0);
    assert(dc_history_update(&h, now += 1, h.pointer_x, h.pointer_y, DC_HISTORY_DOWN, 0) == 1);
    assert(h.views[1].first == 3);
    /* the arrow of the text, held, and out of it */
    (void)press_at(&h, now, 595, 194 + 187 - 8);
    assert(h.part != 0 && h.views[1].first == 4);
    (void)dc_history_update(&h, now += 250, 595, 373, DC_HISTORY_NO_KEY, 1);
    assert(h.views[1].first == 5);
    (void)dc_history_update(&h, now += 100, 300, 373, DC_HISTORY_NO_KEY, 1);
    assert(h.views[1].first == 5 && !h.over);
    (void)dc_history_update(&h, now += 10, 300, 373, DC_HISTORY_NO_KEY, 0);
    assert(h.part == 0);
    /* the thumb goes to both ends */
    (void)dc_history_key(&h, DC_HISTORY_NO_KEY);
    h.views[1].first = 0;
    (void)press_at(&h, now, 595, 194 + 2 + 15 + 6);
    assert(h.part != 0 && h.views[1].first == 0);
    (void)dc_history_update(&h, now += 10, 595, 447, DC_HISTORY_NO_KEY, 1);
    assert(h.views[1].first == h.views[1].count - 9);
    (void)dc_history_update(&h, now += 10, 595, 0, DC_HISTORY_NO_KEY, 1);
    assert(h.views[1].first == 0);
    /* its page, below the thumb */
    (void)dc_history_update(&h, now += 10, 595, 194 + 187 - 30, DC_HISTORY_NO_KEY, 0);
    assert(dc_history_press(&h) == 1 && h.views[1].first == 8);
    /* the pointer lights a row but only the button opens it; not an empty one */
    h.views[0].first = 0;
    y = 32 + 1 + 17 * 5 + 6;
    (void)dc_history_update(&h, now += 10, 100, y, DC_HISTORY_NO_KEY, 0);
    assert(h.selected == 5 && h.focus == DC_HISTORY_LIST && h.want == -1);
    assert(dc_history_press(&h) == 1 && h.want == 5);
    h.want = -1;
    (void)dc_history_update(&h, now += 10, 100, 32 + 1 + 17 * 13 + 6, DC_HISTORY_NO_KEY, 0);
    assert(h.selected == 5 && dc_history_press(&h) == 0 && h.want == -1);
    dc_history_close(&h);
}

static uint8_t damaged[0x1720];
static int read_damaged(void *context, uint32_t offset, void *out, size_t size) {
    (void)context;
    if(offset > sizeof damaged || size > sizeof damaged - offset)
        return -1;
    memcpy(out, damaged + offset, size);
    return 0;
}

static void check_damaged(void) {
    const ps2_history_file_t f = {read_damaged, NULL};
    ps2_history_t h;
    ps2_history_picture_t p;
    uint32_t at, size;
    assert(read_file(overlay, 0, damaged, sizeof damaged) == 0);
    assert(ps2_history_open(&h, &f) == 0);
    assert(ps2_history_text(&h, &f, 0) == NULL); /* cut before the texts */
    assert(ps2_history_text(&h, &f, 13) == NULL && ps2_history_text(&h, &f, 51) == NULL);
    damaged[0x1580 + 8 * 7 + 2] ^= 0x40;
    assert(ps2_history_open(&h, &f) < 0);
    damaged[0x1580 + 8 * 7 + 2] ^= 0x40;
    damaged[0] ^= 1;
    assert(ps2_history_open(&h, &f) < 0);
    assert(ps2_history_picture(&p, &f, 0, 4000, 0) < 0 && p.px == NULL);
    assert(drs_find(&interface, "slp", PS2_HISTORY_LARGE, &at, &size) == 0);
    assert(ps2_history_picture(&p, file(archive), at, 2000, 0) < 0 && p.px == NULL);
}

int main(int argc, char **argv) {
    uint8_t palette[256][3];
    uint32_t at, size;
    if(argc < 4) {
        fprintf(stderr, "usage: %s ALL_DATA.BIN AGE2.ELF LANG\n", argv[0]);
        return 2;
    }
    archive = fopen(argv[1], "rb");
    assert(archive != NULL && ps2_ui_load(argv[2]) == 0);
    assert(drs_open_archive(archive, DRS_ARCHIVE_INTERFACE, &interface) == 0);
    assert(drs_load_palette(archive, &interface, 50530, palette) == 0);
    for(int i = 0; i < 256; ++i)
        colors[i] = (uint16_t)((palette[i][0] >> 3) << 11 | (palette[i][1] >> 2) << 5 | palette[i][2] >> 3);
    assert(drs_find(&interface, "slp", 50161, &at, &size) == 0 &&
           drs_read_blob(archive, at, size, &back) == 0);
    assert(drs_find(&interface, "slp", DC_HISTORY_BARS, &at, &bars_size) == 0 &&
           drs_read_blob(archive, at, bars_size, &bars) == 0);
    for(int language = 0; language < PS2_LANGUAGE_COUNT; ++language) {
        char path[512];
        assert(ps2_ui_select_language(argv[3], language) == 0);
        snprintf(path, sizeof path, "%s/%s-HIST.BIN", argv[3], ps2_ui_language_code(language));
        overlay = fopen(path, "rb");
        assert(overlay != NULL && ps2_history_open(&history, file(overlay)) == 0);
        check_texts();
        check_keys();
        if(language == 0)
            check_damaged();
        fclose(overlay);
    }
    free(back);
    free(bars);
    drs_close_archive(&interface);
    fclose(archive);
    printf("history: %d screens, %d lines in five languages, %d problems; at most %zu bytes open\n",
           scenes, text_lines, problems, most);
    return problems != 0;
}
