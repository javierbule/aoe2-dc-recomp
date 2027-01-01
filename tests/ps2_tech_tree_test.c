/* The technology tree: its nodes for the 13 civilizations, its pointer, and its
 * texts in the five languages. AOE2DC_TEXT_SHOTS=folder writes some screens. */
#include "dc_tech_tree.h"
#include "drs.h"
#include "genie_data.h"
#include "ps2_campaign.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH = DC_TREE_W, HEIGHT = DC_TREE_H, LINES = 512, PICTURES = 16 };

static FILE *archive;
static drs_archive_t interface;
static uint16_t frame[WIDTH * HEIGHT], colors[256];
static ps2_ui_text_probe_t lines[LINES];
static char texts[LINES][96];
static int line_count, problems, scenes;

static const uint8_t *picture(void *context, unsigned slp, size_t *size) {
    static struct { unsigned slp; size_t size; uint8_t *data; } kept[PICTURES];
    (void)context;
    for(int i = 0; i < PICTURES; ++i) {
        uint32_t at, n;
        if(kept[i].data == NULL) {
            if(drs_find(&interface, "slp", (int32_t)slp, &at, &n) != 0 ||
               drs_read_blob(archive, at, n, &kept[i].data) != 0)
                return NULL;
            kept[i].slp = slp;
            kept[i].size = n;
        }
        if(kept[i].slp == slp) {
            *size = kept[i].size;
            return kept[i].data;
        }
    }
    return NULL;
}

static void keep_line(const ps2_ui_text_probe_t *line) {
    size_t n = line->length;
    if(n == 0)
        return;
    assert(line_count < LINES);
    lines[line_count] = *line;
    if(line->font == 5) /* the letters of font 4, 10 apart */
        lines[line_count].h = ps2_ui_font_height(4);
    n = n >= sizeof texts[0] ? sizeof texts[0] - 1 : n;
    memcpy(texts[line_count], line->text, n);
    texts[line_count][n] = '\0';
    ++line_count;
}

static void draw(const dc_tech_tree_t *t) {
    const dc_tech_tree_draw_t d = {NULL, {frame, WIDTH, WIDTH, HEIGHT}, colors, picture};
    line_count = 0;
    ps2_ui_text_probe = keep_line;
    assert(dc_tech_tree_draw(t, &d) == 0);
    ps2_ui_text_probe = NULL;
}

static void problem(const char *scene, const char *what, int a, int b) {
    ++problems;
    printf("%s, %s: %s: \"%s\" (%d,%d %dx%d in %d %dx%d)", ps2_ui_language_code(ps2_ui_language()),
           scene, what, texts[a], lines[a].x, lines[a].y, lines[a].w, lines[a].h, lines[a].box_x,
           lines[a].box_w, lines[a].box_h);
    if(b >= 0)
        printf(" and \"%s\" (%d,%d %dx%d)", texts[b], lines[b].x, lines[b].y, lines[b].w, lines[b].h);
    putchar('\n');
}

/* tree: the names go out of the screen and under the bar as it scrolls. */
static void check(const char *scene, int first, int last, int tree) {
    const char *folder = getenv("AOE2DC_TEXT_SHOTS");
    ++scenes;
    for(int i = first; i < last; ++i) {
        const ps2_ui_text_probe_t *a = &lines[i];
        if(!tree && (a->x < 0 || a->y < 0 || a->x + a->w > WIDTH || a->y + a->h > HEIGHT))
            problem(scene, "out of the screen", i, -1);
        if(a->box_w > 0 && a->w > a->box_w)
            problem(scene, "wider than its place", i, -1);
        if(a->cut)
            problem(scene, "cut", i, -1);
        for(int j = first; j < i; ++j) {
            const ps2_ui_text_probe_t *b = &lines[j];
            if(a->x < b->x + b->w && b->x < a->x + a->w && a->y + 3 < b->y + b->h &&
               b->y + 3 < a->y + a->h)
                problem(scene, "over another", i, j);
        }
    }
    if(folder != NULL) {
        char path[512];
        FILE *f;
        snprintf(path, sizeof path, "%s/%s-%s.ppm", folder, scene,
                 ps2_ui_language_code(ps2_ui_language()));
        f = fopen(path, "wb");
        assert(f != NULL);
        fprintf(f, "P6\n%d %d\n255\n", WIDTH, HEIGHT);
        for(int i = 0; i < WIDTH * HEIGHT; ++i) {
            const uint16_t p = frame[i];
            const uint8_t rgb[3] = {(uint8_t)((p >> 11) * 255 / 31),
                                    (uint8_t)(((p >> 5) & 63) * 255 / 63),
                                    (uint8_t)((p & 31) * 255 / 31)};
            fwrite(rgb, 1, 3, f);
        }
        fclose(f);
    }
}

static uint8_t *files[4];
static void load(ps2_tech_tree_t *tree, int civ) {
    static const int entries[3] = {PS2_TECH_TREE_ENTRY, 165, 166};
    static ps2_tech_tree_data_t data;
    if(files[0] == NULL) {
        size_t *sizes[3] = {&data.tree_size, &data.tech_size, &data.effect_size};
        for(int i = 0; i < 3; ++i)
            assert((files[i] = ps2_campaign_load_resource(entries[i], sizes[i])) != NULL);
        data.tree = files[0];
        data.techs = files[1];
        data.effects = files[2];
    }
    free(files[3]);
    assert((files[3] = ps2_campaign_load_resource(172 + civ, &data.civ_size)) != NULL);
    data.civ = files[3];
    assert(ps2_tech_tree_build(tree, &data, civ) == 0);
    { /* a damaged entry is refused */
        ps2_tech_tree_t bad;
        ps2_tech_tree_data_t cut = data;
        cut.tree_size -= 9;
        assert(civ > 1 || ps2_tech_tree_build(&bad, &cut, civ) < 0);
    }
}

static int state(const ps2_tech_tree_t *t, int kind, int id) {
    const int n = ps2_tech_tree_find(t, kind, id);
    assert(n >= 0);
    return t->nodes[n].state;
}

static void check_model(void) {
    static const int unique[PS2_TECH_TREE_CIVS] = {8, 281, 41, 25, 291, 73, 40, 239, 282, 46, 692, 11, 232};
    for(int civ = 1; civ <= PS2_TECH_TREE_CIVS; ++civ) {
        ps2_tech_tree_t t;
        ps2_tree_rect_t path[PS2_TECH_TREE_PATH_RECTS];
        int castle = 0;
        load(&t, civ);
        assert(t.node_count == (civ == 11 ? 145 : 143) && t.width == (civ == 11 ? 6582 : 6482));
        for(int i = 0; i < t.node_count; ++i) {
            const ps2_tree_node_t *n = &t.nodes[i];
            assert(n->x >= 0x1F && n->x + PS2_TECH_TREE_CELL <= t.width - 0x1F && n->y >= 0x26 &&
                   n->y + PS2_TECH_TREE_CELL <= PS2_TECH_TREE_HEIGHT);
            assert(n->state == 3 || n->state == 5);
            assert(n->icon >= 0 && n->name > 0);
            assert(ps2_tech_tree_hit(&t, n->x + 30, n->y + 30) == i);
            assert(ps2_tech_tree_path(&t, i, path) >= 4);
            for(int j = 0; j < i; ++j)
                assert(abs(n->x - t.nodes[j].x) >= PS2_TECH_TREE_CELL ||
                       abs(n->y - t.nodes[j].y) >= PS2_TECH_TREE_CELL);
            castle += n->kind == PS2_TREE_UNIT && n->building == 0x52 && n->id == unique[civ - 1];
        }
        assert(castle == 1);
        ps2_tech_tree_free(&t);
        assert(t.nodes == NULL && t.lines == NULL);
    }
    { /* what the Britons lack, and the way to the Champion */
        ps2_tech_tree_t t;
        ps2_tree_rect_t path[PS2_TECH_TREE_PATH_RECTS];
        load(&t, 1);
        assert(state(&t, PS2_TREE_UNIT, 569) == 3 && state(&t, PS2_TREE_UNIT, 5) == 3 &&
               state(&t, PS2_TREE_UNIT, 329) == 3 && state(&t, PS2_TREE_TECH, 12) == 3);
        assert(state(&t, PS2_TREE_UNIT, 567) == 5 && state(&t, PS2_TREE_UNIT, 492) == 5 &&
               state(&t, PS2_TREE_BUILDING, 109) == 5);
        /* five units, the Barracks and the Town Center: 7 boxes, 4 straight lines
         * and 2 with a bend */
        assert(ps2_tech_tree_path(&t, ps2_tech_tree_find(&t, PS2_TREE_UNIT, 567), path) >= 6 * 4 + 5);
        ps2_tech_tree_free(&t);
    }
}

static uint8_t *atlas(size_t *size) {
    uint8_t *data = ps2_campaign_load_resource(194, size);
    assert(data != NULL);
    return data;
}

static void check_pointer(void) {
    dc_tech_tree_t t;
    ps2_tech_tree_t tree;
    size_t size;
    uint8_t *cells = atlas(&size);
    uint32_t now = 1000;
    int center, x, y, old;
    load(&tree, 1);
    dc_tech_tree_open(&t, &tree, cells, size, now);
    center = ps2_tech_tree_find(&t.tree, PS2_TREE_BUILDING, 109);
    x = t.tree.nodes[center].x + t.scroll_x + 20;
    y = t.tree.nodes[center].y + t.scroll_y + 60;
    assert(x > 0 && x < WIDTH && y > 0 && y < HEIGHT);
    assert(dc_tech_tree_update(&t, now += 20, x, y, 0, 0) == 0);
    assert(dc_tech_tree_update(&t, now += 400, x, y, 0, 0) == 0 && t.window == DC_TREE_NO_WINDOW);
    /* half a second lights the way, which goes with the next movement */
    assert(dc_tech_tree_update(&t, now += 100, x, y, 0, 0) == 1 &&
           t.window == DC_TREE_NO_WINDOW && t.node == center);
    assert(dc_tech_tree_update(&t, now += 20, x + 1, y, 0, 0) == 1 && t.node == -1);
    /* the help is asked for, and stays until another press */
    assert(dc_tech_tree_press(&t) == 1 && t.window == DC_TREE_HELP && t.node == center);
    assert(dc_tech_tree_update(&t, now += 600, x + 200, y + 150, 1, 1) == 0 &&
           t.window == DC_TREE_HELP && t.node == center);
    assert(dc_tech_tree_press(&t) == 1 && t.window == DC_TREE_NO_WINDOW && t.node == -1);
    (void)dc_tech_tree_update(&t, now += 20, x + 1, y, 0, 0);
    (void)dc_tech_tree_update(&t, now += 100, x, y, 0, 0);
    old = t.scroll_x;
    assert(dc_tech_tree_update(&t, now += 27, x, y, 1, 0) == 1 && t.scroll_x == old - 32);
    assert(dc_tech_tree_update(&t, now += 54, 0, y, 0, 0) == 1 && t.scroll_x == old + 32);
    for(int i = 0; i < 300; ++i)
        (void)dc_tech_tree_update(&t, now += 100, WIDTH - 1, HEIGHT - 1, 0, 0);
    assert(t.scroll_x == WIDTH - t.tree.width && t.scroll_y == HEIGHT - PS2_TECH_TREE_HEIGHT);
    /* nothing under the pointer: the text of the civilization */
    (void)dc_tech_tree_update(&t, now += 10, WIDTH - 60, 200, 0, 0);
    assert(dc_tech_tree_press(&t) == 1 && t.window == DC_TREE_CIV);
    assert(dc_tech_tree_back(&t) == 1 && t.window == DC_TREE_NO_WINDOW && !t.closed);
    (void)dc_tech_tree_update(&t, now += 10, 0xCC + 5, 0x16 + 5, 0, 0);
    assert(dc_tech_tree_press(&t) == 1 && t.window == DC_TREE_LIST);
    assert(dc_tech_tree_update(&t, now += 10, 0xCC + 5, 0x16 + 0x12 * 11 + 5, 0, 0) == 1 && t.row == 10);
    assert(dc_tech_tree_press(&t) == 1 && t.want_civ == 11);
    load(&tree, 11);
    dc_tech_tree_replace(&t, &tree);
    assert(t.tree.civ == 11 && t.want_civ == 0 && t.scroll_x <= 0);
    assert(dc_tech_tree_back(&t) == 1 && t.closed);
    t.closed = 0;
    (void)dc_tech_tree_update(&t, now += 10, 0x13E + 20, 0x12 + 10, 0, 0);
    assert(dc_tech_tree_press(&t) == 1 && t.closed);
    dc_tech_tree_close(&t);
}

static void check_texts(void) {
    char scene[80];
    for(int civ = 1; civ <= PS2_TECH_TREE_CIVS; ++civ) {
        dc_tech_tree_t t;
        ps2_tech_tree_t tree;
        size_t size;
        uint8_t *cells = atlas(&size);
        const int whole = civ == 1 || civ == 11; /* the others only change the castle */
        load(&tree, civ);
        dc_tech_tree_open(&t, &tree, cells, size, 0);
        for(int x = 0; whole && x > WIDTH - t.tree.width - 400; x -= 400)
            for(int low = 0; low < 2; ++low) {
                t.scroll_x = x < WIDTH - t.tree.width ? WIDTH - t.tree.width : x;
                t.scroll_y = low ? HEIGHT - PS2_TECH_TREE_HEIGHT : 0;
                draw(&t);
                snprintf(scene, sizeof scene, "tree %d at %d-%d", civ, -t.scroll_x, low);
                check(scene, 0, line_count - 2, 1);
                check(scene, line_count - 2, line_count, 0);
            }
        for(int i = 0; i < t.tree.node_count; ++i) {
            const ps2_tree_node_t *n = &t.tree.nodes[i];
            int first;
            if(!whole && n->building != 0x52)
                continue;
            t.scroll_x = WIDTH / 2 - n->x;
            t.scroll_x = t.scroll_x > 0 ? 0 : t.scroll_x < WIDTH - t.tree.width ? WIDTH - t.tree.width
                                                                                 : t.scroll_x;
            t.scroll_y = n->y > HEIGHT / 2 ? HEIGHT - PS2_TECH_TREE_HEIGHT : 0;
            t.window = DC_TREE_NO_WINDOW;
            t.node = -1;
            draw(&t);
            first = line_count;
            t.window = DC_TREE_HELP;
            t.node = i;
            draw(&t);
            assert(line_count > first);
            if(t.tree.nodes[i].need_count > 0) { /* 27003, "Requires:" */
                const char *word = ps2_ui_string(27003);
                int found = 0;
                word += strspn(word, " \r\n");
                for(int k = first; k < line_count; ++k)
                    found |= strstr(texts[k], word) != NULL;
                assert(found);
            }
            snprintf(scene, sizeof scene, "tree %d help %d", civ, i);
            check(scene, first, line_count, 0);
        }
        for(int window = DC_TREE_CIV; window <= DC_TREE_LIST; ++window) {
            int first;
            t.node = -1;
            t.window = DC_TREE_NO_WINDOW;
            draw(&t);
            first = line_count;
            t.window = (dc_tree_window_t)window;
            t.row = 3;
            draw(&t);
            snprintf(scene, sizeof scene, "tree %d window %d", civ, window);
            check(scene, first, line_count, 0);
            for(int k = 0; window == DC_TREE_CIV && k < 9; ++k) { /* wherever it is asked for */
                static const int xs[3] = {4, 320, 635}, ys[3] = {60, 224, 444};
                t.press_x = xs[k % 3];
                t.press_y = ys[k / 3];
                draw(&t);
                snprintf(scene, sizeof scene, "tree %d civilization at %d", civ, k);
                check(scene, first, line_count, 0);
            }
        }
        dc_tech_tree_close(&t);
    }
}

static int read_sectors(void *context, uint32_t start, uint32_t count, void *out) {
    FILE *f = context;
    return fseek(f, (long)start * 2048, SEEK_SET) == 0 &&
           fread(out, 1, (size_t)count * 2048, f) > 0 ? 0 : -1;
}

static void open_game(int argc, char **argv) {
    static genie_entry_t table[GENIE_ENTRY_COUNT];
    static ps2_resource_t resources[GENIE_ENTRY_COUNT];
    FILE *elf;
    if(argc < 3) {
        fprintf(stderr, "usage: %s ALL_DATA.BIN AGE2.ELF\n", argv[0]);
        exit(2);
    }
    archive = fopen(argv[1], "rb");
    elf = fopen(argv[2], "rb");
    assert(archive != NULL && elf != NULL && fseek(archive, 0, SEEK_END) == 0);
    assert(genie_load_table(elf, (uint32_t)ftell(archive), table) == 0);
    fclose(elf);
    for(unsigned i = 0; i < GENIE_ENTRY_COUNT; ++i) {
        resources[i].size = table[i].size;
        resources[i].start_sector = table[i].start_sector;
        resources[i].sector_count = table[i].sector_count;
    }
    assert(ps2_campaign_runtime_init(resources, GENIE_ENTRY_COUNT, read_sectors, archive) >= 0);
    assert(ps2_ui_load(argv[2]) == 0);
}

int main(int argc, char **argv) {
    uint8_t palette[256][3];
    char folder[512], *slash;
    open_game(argc, argv);
    assert(drs_open_archive(archive, DRS_ARCHIVE_INTERFACE, &interface) == 0);
    assert(drs_load_palette(archive, &interface, 50500, palette) == 0);
    for(int i = 0; i < 256; ++i)
        colors[i] = (uint16_t)((palette[i][0] >> 3) << 11 | (palette[i][1] >> 2) << 5 | palette[i][2] >> 3);
    snprintf(folder, sizeof folder, "%s", argv[2]);
    slash = strrchr(folder, '/');
    snprintf(slash == NULL ? folder : slash + 1, sizeof folder - (slash == NULL ? 0 : (size_t)(slash + 1 - folder)),
             "LANG");
    check_model();
    check_pointer();
    for(int language = 0; language < PS2_LANGUAGE_COUNT; ++language) {
        assert(ps2_ui_select_language(folder, language) == 0);
        check_texts();
    }
    printf("technology tree: %d screens with their texts, %d problems\n", scenes, problems);
    return problems != 0;
}
