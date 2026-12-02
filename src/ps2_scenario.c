#include "ps2_scenario.h"

#include "ps2_campaign.h"
#include "ps2_math.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Port of AGE2.ELF (SLES-50282). Deviations from the PS2 code are marked
 * "DC:"; everything else follows the disassembly. Version thresholds are
 * the gp-relative floats the PS2 compares against. */

#define V(x) ((float)(x))

/* 0x4CAAF8 */
static const char g_default_personality[] = "RandomGame";

static void read_n(int fd, void *dst, uint32_t n) {
    ps2_func_226D90(fd, dst, n);
}

static int16_t read_len(int fd) {
    int16_t len = 0; /* DC: the PS2 reuses the stale stack halfword on a failed read. */
    read_n(fd, &len, 2);
    return len;
}

/* DC: the PS2 reads len bytes into fixed 0xE0 buffers without a bound. */
static void read_text(int fd, char *dst, int16_t len) {
    if(len > 0) {
        if(len >= PS2_SCN_TEXT) {
            read_n(fd, dst, PS2_SCN_TEXT - 1);
            {
                char skip[64];
                int left = len - (PS2_SCN_TEXT - 1);
                while(left > 0) {
                    int n = left > (int)sizeof(skip) ? (int)sizeof(skip) : left;
                    read_n(fd, skip, (uint32_t)n);
                    left -= n;
                }
            }
            len = PS2_SCN_TEXT - 1;
        } else {
            read_n(fd, dst, (uint32_t)len);
        }
    }
    if(len >= 0)
        dst[len] = '\0';
}

/* func_001143F8(len, 1) buffer whose last byte is cleared. */
static char *read_message(int fd) {
    int16_t len = read_len(fd);
    char *p;
    if(len <= 0)
        return NULL;
    p = calloc((size_t)len, 1);
    if(p == NULL)
        return NULL;
    read_n(fd, p, (uint32_t)len);
    p[len - 1] = '\0';
    return p;
}

/* gp-0x7640 vt+0x28(id, buf, size): DC: an unknown id leaves an empty string. */
static void lookup_string(ps2_string_lookup_t lookup, int32_t id, char *buf, size_t size) {
    const char *s = lookup != NULL ? lookup(id) : NULL;
    buf[0] = '\0';
    if(s != NULL && size != 0) {
        strncpy(buf, s, size - 1);
        buf[size - 1] = '\0';
    }
}

static char *alloc_text(const char *init) {
    char *p = malloc(PS2_SCN_TEXT);
    if(p != NULL) {
        memset(p, 0, PS2_SCN_TEXT);
        strncpy(p, init, PS2_SCN_TEXT - 1);
    }
    return p;
}

/* func_00239E90 */
static void ps2_func_239E90(ps2_scenario_t *self, ps2_string_lookup_t lookup) {
    char none[0x20], ai[0x20];
    int i, k;
    lookup_string(lookup, 0xFAE, none, 0x1E);
    lookup_string(lookup, 0xFAF, ai, 0x1E);
    for(k = 0; k < 5; ++k)
        self->message[k] = NULL;
    self->instructions = alloc_text("");
    for(k = 0; k < 4; ++k)
        strcpy(self->cinematic[k], none);
    for(i = 0; i < PS2_SCN_PLAYERS; ++i) {
        self->f1970[i] = 0;
        self->f18F0[i] = 0;
        self->f1930[i] = 0;
        self->f19B0[i] = 0;
        self->player_name[i][0] = '\0';
        self->ai_name[i] = alloc_text(ai);
        self->city_plan_name[i] = alloc_text(none);
        self->personality_name[i] = alloc_text(g_default_personality);
        self->ai_type[i] = 1;
        for(k = 0; k < 6; ++k)
            self->f13EC[k][i] = 0;
    }
}

/* func_0023ABA0 */
static void ps2_func_23ABA0(ps2_scenario_t *self, const char *text, int which) {
    size_t n = text != NULL ? strlen(text) + 1 : 0;
    char *p = NULL;
    if(n != 0) {
        p = malloc(n);
        if(p != NULL)
            memcpy(p, text, n);
    }
    if(which < 0 || which > 4) {
        free(p);
        return;
    }
    /* DC: for slot 2 the PS2 only frees a NULL pointer (bnez), leaking the
     * old text; it is freed here. */
    free(self->message[which]);
    self->message[which] = p;
}

/* func_002D4B80 */
static ps2_timeline_t *ps2_func_2D4B80(ps2_timeline_t *t, int fd, void *world) {
    ps2_timeline_entry_t **link;
    int i;
    read_n(fd, &t->count, 2);
    read_n(fd, &t->f0A, 2);
    read_n(fd, &t->f0C, 4);
    t->world = world;
    t->first = NULL;
    link = &t->first;
    for(i = 0; i < t->count; ++i) {
        ps2_timeline_entry_t *e = calloc(1, sizeof(*e));
        if(e == NULL)
            break; /* DC: allocation failure is not checked on PS2. */
        read_n(fd, &e->f00, 4);
        read_n(fd, &e->f04, 1);
        read_n(fd, &e->f06, 2);
        read_n(fd, &e->f08, 1);
        read_n(fd, &e->f0C, 4);
        read_n(fd, &e->f10, 4);
        read_n(fd, &e->f14, 4);
        read_n(fd, &e->f18, 2);
        read_n(fd, &e->f20, 2);
        read_n(fd, &e->player_a, 2);
        read_n(fd, &e->f28, 2);
        read_n(fd, &e->player_b, 2);
        /* func_001EC550 looks f20/f28 up in world->players[player_a]+0x74
         * (both use player_a). DC: the world object list is not ported. */
        e->object_a = NULL;
        e->object_b = NULL;
        e->next = NULL;
        *link = e;
        link = &e->next;
    }
    return t;
}

/* func_00201300 with a2 == 0 */
static ps2_scn_bitmap_t *ps2_func_201300(ps2_scn_bitmap_t *b, int fd) {
    memset(b, 0, sizeof(*b));
    b->orientation = 1;
    read_n(fd, &b->exists, 4);
    read_n(fd, &b->width, 4);
    read_n(fd, &b->height, 4);
    read_n(fd, &b->orientation, 2);
    if(b->exists != 0)
        b->exists = 2;
    if(b->width > 0 && b->height > 0) {
        /* func_00201810: 4-byte aligned row */
        uint32_t bytes = (uint32_t)((b->width + 3) & ~3) * (uint32_t)b->height + 0x428u;
        b->data = calloc(bytes, 1);
        if(b->data != NULL)
            read_n(fd, b->data, bytes);
        b->header = b->data;
        b->pixels = b->data != NULL ? b->data + 0x428 : NULL;
    }
    b->surface = NULL;
    return b;
}

ps2_scenario_t *ps2_func_239410(ps2_scenario_t *self, int fd, void *world,
                                ps2_string_lookup_t lookup) {
    char buf[0x1001];
    int32_t sep = 0;
    int i, k;

    self->world = world;
    ps2_func_239E90(self, lookup);
    read_n(fd, &self->version, 4);
    if(!(self->version <= V(1.13f)))
        for(i = 0; i < PS2_SCN_PLAYERS; ++i)
            read_n(fd, self->player_name[i], 256);
    if(!(self->version < V(1.16f)))
        for(i = 0; i < PS2_SCN_PLAYERS; ++i)
            read_n(fd, &self->player_name_id[i], 4);
    if(!(self->version <= V(1.13f))) {
        for(i = 0; i < PS2_SCN_PLAYERS; ++i) {
            read_n(fd, &self->f19B0[i], 4);
            read_n(fd, &self->f1930[i], 4);
            read_n(fd, &self->f1970[i], 4);
            read_n(fd, &self->f18F0[i], 4);
        }
    }
    if(!(self->version < V(1.07f)))
        read_n(fd, &self->f0008, 1);
    self->timeline = calloc(1, sizeof(*self->timeline));
    if(self->timeline != NULL)
        ps2_func_2D4B80(self->timeline, fd, self->world);

    if(self->instructions != NULL)
        read_text(fd, self->instructions, read_len(fd));
    if(!(self->version < V(1.16f)))
        for(k = 0; k < 5; ++k)
            read_n(fd, &self->message_id[k], 4);
    self->message[0] = read_message(fd);
    if(!(self->version < V(1.11f)))
        for(k = 1; k < 5; ++k)
            self->message[k] = read_message(fd);
    for(k = 0; k < 3; ++k)
        read_text(fd, self->cinematic[k], read_len(fd));
    if(!(self->version < V(1.09f)))
        read_text(fd, self->cinematic[3], read_len(fd));
    if(!(self->version < V(1.10f))) {
        self->bitmap = calloc(1, sizeof(*self->bitmap));
        if(self->bitmap != NULL)
            ps2_func_201300(self->bitmap, fd);
    }
    for(i = 0; i < PS2_SCN_PLAYERS; ++i)
        read_text(fd, self->ai_name[i], read_len(fd));
    for(i = 0; i < PS2_SCN_PLAYERS; ++i)
        read_text(fd, self->city_plan_name[i], read_len(fd));
    if(!(self->version < V(1.08f)))
        for(i = 0; i < PS2_SCN_PLAYERS; ++i)
            read_text(fd, self->personality_name[i], read_len(fd));
    if(!(self->version < V(1.20f)))
        for(i = 0; i < PS2_SCN_PLAYERS; ++i)
            read_n(fd, &self->ai_type[i], 1);
    if(!(self->version <= V(1.02f)))
        read_n(fd, &sep, 4);

    if(!(self->version < V(1.16f))) {
        for(i = 0; i < PS2_SCN_PLAYERS; ++i) {
            if(self->player_name_id[i] < 0)
                continue;
            lookup_string(lookup, self->player_name_id[i], buf, 0xFF);
            if(buf[0] != '\0')
                strcpy(self->player_name[i], buf);
        }
        for(k = 0; k < 5; ++k) {
            if(self->message_id[k] < 0)
                continue;
            lookup_string(lookup, self->message_id[k], buf, 0x1000);
            if(buf[0] != '\0')
                ps2_func_23ABA0(self, buf, k);
        }
    }
    return self;
}

/* func_00304F50 */
static void ps2_func_304F50(ps2_scenario_t *self) {
    self->f1B74[0] = 1;
    self->f1B74[1] = 0;
    self->f1B74[2] = 0;
    self->f1B74[3] = 0;
    self->f1B74[4] = 0;
    self->f1B74[5] = 0;
    memset(self->f1B8C, 0, sizeof(self->f1B8C));
}

/* func_00305010 */
static void ps2_func_305010(ps2_scenario_t *self) {
    int i, j;
    for(i = 0; i < PS2_SCN_PLAYERS; ++i)
        for(j = 0; j < PS2_SCN_PLAYERS; ++j)
            self->f488C[i][j] = 3;
}

/* func_00304E20 */
static void ps2_func_304E20(ps2_scenario_t *self) {
    int i, j;
    for(i = 0; i < PS2_SCN_PLAYERS; ++i) {
        self->f5230[i] = 0;
        self->f59F0[i] = 0;
        self->f61B0[i] = 0;
        for(j = 0; j < 30; ++j) {
            self->f5270[i][j] = -1;
            self->f5A30[i][j] = -1;
        }
        for(j = 0; j < 20; ++j)
            self->f4CD8[i][j] = -1;
    }
}

ps2_scenario_t *ps2_func_304460(ps2_scenario_t *self, int fd, void *world,
                                ps2_string_lookup_t lookup) {
    int32_t sep = 0;
    int i;

    ps2_func_239410(self, fd, world, lookup);
    ps2_func_304F50(self);
    ps2_func_305010(self);
    ps2_func_304E20(self);
    self->f5224 = 0;
    self->f5228 = 900;
    self->f522C = 9000;
    self->f4CCC = 0;
    self->f4CD4 = 0;

    if(self->version <= V(1.13f))
        for(i = 0; i < PS2_SCN_PLAYERS; ++i)
            read_n(fd, self->player_name[i], 256);
    if(!(self->version <= V(1.13f))) {
        for(i = 0; i < PS2_SCN_PLAYERS; ++i) {
            read_n(fd, &self->resources[i][0], 4);
            read_n(fd, &self->resources[i][1], 4);
            read_n(fd, &self->resources[i][2], 4);
            read_n(fd, &self->resources[i][3], 4);
            if(self->version < V(1.17f)) {
                self->resources[i][4] = 100;
                self->resources[i][5] = 0;
            } else {
                read_n(fd, &self->resources[i][4], 4);
                read_n(fd, &self->resources[i][5], 4);
            }
        }
    } else {
        for(i = 0; i < PS2_SCN_PLAYERS; ++i) {
            read_n(fd, &self->f19B0[i], 4);
            read_n(fd, &self->resources[i][0], 4);
            read_n(fd, &self->resources[i][1], 4);
            read_n(fd, &self->resources[i][2], 4);
            read_n(fd, &self->resources[i][3], 4);
            read_n(fd, &self->f1930[i], 4);
            read_n(fd, &self->f1970[i], 4);
            read_n(fd, &self->f18F0[i], 4);
        }
    }
    if(!(self->version <= V(1.02f)))
        read_n(fd, &sep, 4);
    read_n(fd, self->f1B74, 0x18);
    read_n(fd, &self->f4CCC, 4);
    if(self->version < V(1.13f)) {
        self->f5224 = 4;
        self->f5228 = 900;
        self->f522C = 9000;
    } else {
        read_n(fd, &self->f5224, 4);
        read_n(fd, &self->f5228, 4);
        read_n(fd, &self->f522C, 4);
    }
    read_n(fd, self->f488C, 0x400);
    for(i = 0; i < PS2_SCN_PLAYERS; ++i)
        read_n(fd, self->f1B8C[i], 0x2D0);
    if(!(self->version <= V(1.02f)))
        read_n(fd, &sep, 4);
    if(V(1.01f) == self->version)
        for(i = 0; i < PS2_SCN_PLAYERS; ++i)
            read_n(fd, self->f4C8C, 0x40);
    if(!(self->version < V(1.02f)))
        read_n(fd, self->f4C8C, 0x40);
    if(!(self->version < V(1.18f))) {
        read_n(fd, self->f5230, 0x40);
        read_n(fd, self->f5270, 0x780);
        read_n(fd, self->f59F0, 0x40);
        read_n(fd, self->f5A30, 0x780);
        read_n(fd, self->f61B0, 0x40);
        read_n(fd, self->f4CD8, 0x500);
    } else if(!(self->version <= V(1.03f))) {
        read_n(fd, self->f5270, 0x500);
    }
    if(!(self->version <= V(1.04f))) {
        if(self->version < V(1.12f)) {
            read_n(fd, &self->f51D8[0], 4);
            self->f51D8[1] = 0;
            self->f51D8[2] = 0;
        } else {
            read_n(fd, self->f51D8, 0xC);
        }
    }
    if(!(self->version <= V(1.05f)))
        read_n(fd, self->f51E4, 0x40);
    if(!(self->version <= V(1.02f)))
        read_n(fd, &sep, 4);
    if(!(self->version < V(1.19f))) {
        read_n(fd, &self->f61F0, 4);
        read_n(fd, &self->f61F4, 4);
    } else {
        self->f61F0 = -1;
        self->f61F4 = -1;
    }
    self->f1B74[0] = self->f0008;
    return self;
}

void ps2_scenario_release(ps2_scenario_t *self) {
    int i;
    if(self->timeline != NULL) {
        ps2_timeline_entry_t *e = self->timeline->first;
        while(e != NULL) {
            ps2_timeline_entry_t *n = e->next;
            free(e);
            e = n;
        }
        free(self->timeline);
    }
    if(self->bitmap != NULL) {
        free(self->bitmap->data);
        free(self->bitmap);
    }
    free(self->instructions);
    for(i = 0; i < 5; ++i)
        free(self->message[i]);
    for(i = 0; i < PS2_SCN_PLAYERS; ++i) {
        free(self->ai_name[i]);
        free(self->city_plan_name[i]);
        free(self->personality_name[i]);
    }
    memset(self, 0, sizeof(*self));
}

/* ---- func_00332450 and the readers it reaches ---- */

/* 0x4D1E20 / 0x4D1E28 / 0x4D1E30 */
static const char g_word_114[4] = {'1', '.', '1', '4'};
static const char g_word_115[4] = {'1', '.', '1', '5'};
static const char g_word_116[4] = {'1', '.', '1', '6'};

static int32_t read_i32(int fd) {
    int32_t v = 0; /* DC: zero instead of the stale stack word. */
    read_n(fd, &v, 4);
    return v;
}

static uint8_t read_u8(int fd) {
    uint8_t v = 0;
    read_n(fd, &v, 1);
    return v;
}

static float read_f32(int fd) {
    float v = 0.0f;
    read_n(fd, &v, 4);
    return v;
}

/* func_1143F8(len, 1) + func_226D90. DC: one extra NUL byte. */
static char *read_blob(int fd, int32_t len) {
    char *p;
    if(len <= 0)
        return NULL;
    p = calloc((size_t)len + 1u, 1);
    if(p != NULL)
        read_n(fd, p, (uint32_t)len);
    return p;
}

static void skip_n(int fd, uint32_t n) {
    uint8_t tmp[64];
    while(n > 0) {
        uint32_t k = n > sizeof(tmp) ? (uint32_t)sizeof(tmp) : n;
        read_n(fd, tmp, k);
        n -= k;
    }
}

/* func_001CFCD0. DC: native row-major storage, not PS2 pointer words.
 * A missing neighbour has the center elevation, not the nearest edge. */
static uint8_t ps2_func_1CFCD0(const ps2_scn_map_t *map, int x, int y) {
    const ps2_scn_tile_t *t = &map->tiles[(size_t)y * (size_t)map->width + (size_t)x];
    int e = t->elevation, hi = e + 1, lo = e - 1;
    int n = y > 0 ? t[-map->width].elevation : e;
    int s = y + 1 < map->height ? t[map->width].elevation : e;
    int w = x > 0 ? t[-1].elevation : e;
    int east = x + 1 < map->width ? t[1].elevation : e;
    int ne = y > 0 && x + 1 < map->width ? t[1 - map->width].elevation : e;
    int sw = y + 1 < map->height && x > 0 ? t[map->width - 1].elevation : e;
    int nw = y > 0 && x > 0 ? t[-map->width - 1].elevation : e;
    int se = y + 1 < map->height && x + 1 < map->width ?
             t[map->width + 1].elevation : e;

    if(n == hi && east == hi) return 14;
    if(w == hi && s == hi) return 13;
    if(n == hi && w == hi) return 16;
    if(east == hi && s == hi) return 15;
    if(n == hi) return 6;
    if(east == hi) return 8;
    if(w == hi) return 5;
    if(s == hi) return 7;
    if(ne == hi) return w == lo && s == lo ? 2 : 10;
    if(sw == hi) return n == lo && east == lo ? 1 : 9;
    if(nw == hi) return east == lo && s == lo ? 3 : 11;
    if(se == hi) return n == lo && w == lo ? 4 : 12;
    return 0;
}

/* func_001C9FA0, full-map rectangle. Scales from func_001C93C0. */
static void ps2_func_1C9FA0(ps2_scn_map_t *map) {
    int x, y;
    for(y = 0; y < map->height; ++y) {
        for(x = 0; x < map->width; ++x) {
            ps2_scn_tile_t *t = &map->tiles[(size_t)y * (size_t)map->width + (size_t)x];
            t->screen_x = (int16_t)((x + y) * 30);
            t->screen_y = (int16_t)((y - x) * 15 - t->elevation * 15);
            switch(t->f04) {
            case 2: case 6: case 8: case 10: case 14: case 15: case 16:
                t->screen_y -= 15;
                break;
            default:
                break;
            }
        }
    }
}

static int map_update_valid(const ps2_scn_map_t *map) {
    return map != NULL && map->tiles != NULL && map->width > 0 && map->height > 0 &&
           map->width <= 200 && map->height <= 200;
}

int ps2_func_1C9E00(ps2_scn_map_t *map, int32_t x0, int32_t y0,
                   int32_t x1, int32_t y1, uint32_t flag) {
    if(!map_update_valid(map)) {
        fprintf(stderr, "ps2 scenario: invalid func_1C9E00 map\n");
        return -1;
    }
    if(x1 < x0) {
        int32_t tmp = x0;
        x0 = x1;
        x1 = tmp;
    }
    if(y1 < y0) {
        int32_t tmp = y0;
        y0 = y1;
        y1 = tmp;
    }
    if(x1 < 0 || y1 < 0 || x0 >= map->width || y0 >= map->height)
        return 1;
    if(x0 < 0) x0 = 0;
    if(y0 < 0) y0 = 0;
    if(x1 >= map->width) x1 = map->width - 1;
    if(y1 >= map->height) y1 = map->height - 1;
    for(int32_t y = y0; y <= y1; ++y) {
        for(int32_t x = x0; x <= x1; ++x) {
            ps2_scn_tile_t *tile = &map->tiles[(size_t)y * (size_t)map->width + (size_t)x];
            tile->f07 = 0xCC;
            tile->f0A = (uint8_t)flag;
        }
    }
    return 1;
}

int ps2_func_1C9F00(ps2_scn_map_t *map) {
    if(!map_update_valid(map)) {
        fprintf(stderr, "ps2 scenario: invalid func_1C9F00 map\n");
        return -1;
    }
    for(int i = 0; i < map->width * map->height; ++i) {
        ps2_scn_tile_t *tile = &map->tiles[i];
        tile->f07 = tile->f09 = tile->f0A = 0;
        tile->f08 = tile->f0E = 255;
    }
    return 1;
}

static int find_region_anchor(const ps2_scn_map_t *map, int32_t x, int32_t y,
                               int32_t *anchor_x, int32_t *anchor_y) {
    /* Original 16-word table at 392020. */
    static const int32_t offsets[16] = {
        0, 1, 2, 3, 4, 5, 6, 7, -8, -7, -6, -5, -4, -3, -2, -1};
    int32_t visited = 0;
    for(;;) {
        const ps2_scn_tile_t *tile;
        uint8_t tag;
        if(x < 0 || y < 0 || x >= map->width || y >= map->height)
            return 0;
        if(visited++ >= map->width * map->height) {
            fprintf(stderr, "ps2 scenario: cyclic terrain region links\n");
            return -1;
        }
        tile = &map->tiles[y * map->width + x];
        tag = tile->f0B & 0x60;
        if(tag == 0 || tag == 0x40) {
            *anchor_x = x;
            *anchor_y = y;
            return 1;
        }
        if(tag != 0x20 || tile->f0C == 0)
            return 0;
        x -= offsets[tile->f0C & 0x0F];
        y -= offsets[tile->f0C >> 4];
    }
}

int ps2_func_1CA560(const ps2_scn_map_t *map, int32_t x, int32_t y,
                   int32_t *anchor_x, int32_t *anchor_y) {
    if(!map_update_valid(map) || anchor_x == NULL || anchor_y == NULL) {
        fprintf(stderr, "ps2 scenario: invalid func_1CA560 map/output\n");
        return -1;
    }
    *anchor_x = x;
    *anchor_y = y;
    return find_region_anchor(map, x, y, anchor_x, anchor_y);
}

int ps2_func_1CA670(const ps2_scn_map_t *map, const ps2_scn_region_t *regions,
                   uint32_t region_count, int32_t x, int32_t y,
                   int32_t *x0, int32_t *y0, int32_t *x1, int32_t *y1) {
    int32_t anchor_x, anchor_y;
    int found;
    uint8_t entry;
    const ps2_scn_region_t *region;
    if(!map_update_valid(map) || x0 == NULL || y0 == NULL || x1 == NULL || y1 == NULL) {
        fprintf(stderr, "ps2 scenario: invalid func_1CA670 map/output\n");
        return -1;
    }
    *x0 = x;
    *y0 = y;
    *x1 = x;
    *y1 = y;
    found = find_region_anchor(map, x, y, &anchor_x, &anchor_y);
    if(found <= 0)
        return found;
    if((map->tiles[anchor_y * map->width + anchor_x].f0B & 0x60) != 0x40)
        return 0;
    entry = map->tiles[anchor_y * map->width + anchor_x].f0C;
    if(entry == 0)
        return 0;
    if(regions == NULL || entry > region_count) {
        fprintf(stderr, "ps2 scenario: invalid func_1CA670 region table/entry\n");
        return -1;
    }
    region = &regions[entry - 1];
    *x0 = anchor_x - region->x0;
    *y0 = anchor_y - region->y0;
    *x1 = anchor_x + region->x1;
    *y1 = anchor_y + region->y1;
    return 1;
}

_Static_assert(sizeof(ps2_scn_region_t) == 4, "region metadata size mismatch");
_Static_assert(sizeof(ps2_scn_region_point_t) == 4, "region point size mismatch");
_Static_assert(sizeof(ps2_scn_region_points_t) == 4, "region point header size mismatch");

int ps2_scn_region_table_init(ps2_scn_region_table_t *self) {
    if(self == NULL) {
        fprintf(stderr, "ps2 scenario: missing native region table\n");
        return -1;
    }
    memset(self, 0, sizeof(*self));
    self->capacity = PS2_SCN_REGION_CAPACITY;
    return 1;
}

void ps2_scn_region_table_release(ps2_scn_region_table_t *self) {
    if(self == NULL) return;
    for(int i = 0; i < PS2_SCN_REGION_CAPACITY; ++i)
        free(self->points[i]);
    memset(self, 0, sizeof(*self));
}

int ps2_func_1CAC00(ps2_scn_region_points_t *self, int32_t x, int32_t y) {
    uint16_t pair[2] = {(uint16_t)x, (uint16_t)y};
    if((x == 0 && y == 0) || self == NULL)
        return 0;
    if(self->count < 0 || self->capacity < 0) {
        fprintf(stderr, "ps2 scenario: invalid func_1CAC00 point record\n");
        return -1;
    }
    if(self->count >= self->capacity)
        return 0;
    for(int i = 0; i < self->count; ++i) {
        if(self->points[i].x == x && self->points[i].y == y)
            return 0;
    }
    memcpy(&self->points[self->count++], pair, sizeof(pair));
    return 1;
}

static int32_t region_word(uint32_t word) {
    int32_t result;
    memcpy(&result, &word, sizeof(result));
    return result;
}

static int32_t region_segments(int32_t length) {
    if(length < 1) return 0;
    if(length < 3) return length;
    return region_word((uint32_t)length + 1u) / 2;
}

int ps2_func_1CA7F0(const ps2_scn_map_t *map, ps2_scn_region_table_t *table,
                   int32_t x, int32_t y, int32_t x0, int32_t y0,
                   int32_t x1, int32_t y1) {
    ps2_scn_region_t region;
    ps2_scn_region_points_t *points;
    int32_t sx, sy, perimeter, capacity, dx0, dy0, dx1, dy1;
    uint8_t packed[4];
    if(map == NULL || map->width <= 0 || map->width > 200 ||
       map->height <= 0 || map->height > 200 || table == NULL ||
       table->capacity != PS2_SCN_REGION_CAPACITY ||
       table->count < 0 || table->count > PS2_SCN_REGION_CAPACITY) {
        fprintf(stderr, "ps2 scenario: invalid func_1CA7F0 map/region table\n");
        return -1;
    }
    if(x1 < x0) { int32_t t = x0; x0 = x1; x1 = t; }
    if(y1 < y0) { int32_t t = y0; y0 = y1; y1 = t; }
    if(x0 >= map->width || y0 >= map->height || x1 < 0 || y1 < 0 ||
       (x0 == x1 && y0 == y1))
        return 0;
    packed[0] = (uint8_t)((uint32_t)x - (uint32_t)x0);
    packed[1] = (uint8_t)((uint32_t)y - (uint32_t)y0);
    packed[2] = (uint8_t)((uint32_t)x1 - (uint32_t)x);
    packed[3] = (uint8_t)((uint32_t)y1 - (uint32_t)y);
    memcpy(&region, packed, sizeof(region));
    for(int32_t i = 0; i < table->count; ++i) {
        if(memcmp(&table->regions[i], &region, sizeof(region)) == 0)
            return i + 1;
    }
    if(table->count == PS2_SCN_REGION_CAPACITY) {
        fprintf(stderr, "ps2 scenario: func_1CA7F0 region table exhausted\n");
        return -1;
    }
    sx = region_segments(region_word((uint32_t)x1 - (uint32_t)x0 + 1u));
    sy = region_segments(region_word((uint32_t)y1 - (uint32_t)y0 + 1u));
    perimeter = sy == 1 ? sx : sy == 2 ? region_word((uint32_t)sx * 2u) :
        sy >= 3 ? region_word(((uint32_t)sy - 2u + (uint32_t)sx) * 2u) : 0;
    capacity = region_word((uint32_t)perimeter + 1u);
    if(sx < 0 || sx > INT16_MAX || sy < 0 || sy > INT16_MAX ||
       capacity <= 0 || capacity > INT16_MAX) {
        fprintf(stderr, "ps2 scenario: func_1CA7F0 point capacity outside native bounds\n");
        return -1;
    }
    points = malloc(sizeof(*points) + (size_t)capacity * sizeof(points->points[0]));
    if(points == NULL) {
        fprintf(stderr, "ps2 scenario: func_1CA7F0 point allocation failed\n");
        return -1;
    }
    points->count = 0;
    points->capacity = (int16_t)capacity;
    dx0 = region_word((uint32_t)x0 - (uint32_t)x);
    dy0 = region_word((uint32_t)y0 - (uint32_t)y);
    dx1 = region_word((uint32_t)x1 - (uint32_t)x);
    dy1 = region_word((uint32_t)y1 - (uint32_t)y);
    {
        const int32_t corners[4][2] = {{dx0, dy0}, {dx1, dy0}, {dx0, dy1}, {dx1, dy1}};
        for(int i = 0; i < 4; ++i) {
            if(ps2_func_1CAC00(points, corners[i][0], corners[i][1]) < 0)
                goto invalid_points;
        }
    }
    for(int32_t i = 1; i <= sx - 2; ++i) {
        if(ps2_func_1CAC00(points, region_word((uint32_t)dx0 + (uint32_t)i * 2u), dy0) < 0 ||
           (sy >= 2 && ps2_func_1CAC00(points,
               region_word((uint32_t)dx1 - (uint32_t)i * 2u), dy1) < 0))
            goto invalid_points;
    }
    for(int32_t i = 1; i <= sy - 2; ++i) {
        if(ps2_func_1CAC00(points, dx0, region_word((uint32_t)dy0 + (uint32_t)i * 2u)) < 0 ||
           (sx >= 2 && ps2_func_1CAC00(points, dx1,
               region_word((uint32_t)dy1 - (uint32_t)i * 2u)) < 0))
            goto invalid_points;
    }
    table->regions[table->count] = region;
    table->points[table->count++] = points;
    return table->count;
invalid_points:
    free(points);
    return -1;
}

static int region_clip(const ps2_scn_map_t *map, int32_t *x0, int32_t *y0,
                         int32_t *x1, int32_t *y1) {
    if(!map_update_valid(map)) {
        fprintf(stderr, "ps2 scenario: invalid footprint region map\n");
        return -1;
    }
    return ps2_func_314DC0(x0, y0, x1, y1, 0, 0,
                           map->width - 1, map->height - 1);
}

int ps2_func_1CA430(ps2_scn_map_t *map, int32_t x0, int32_t y0,
                   int32_t x1, int32_t y1) {
    int clipped;
    if(x0 == x1 && y0 == y1)
        return 1;
    if(x1 < x0) { int32_t t = x0; x0 = x1; x1 = t; }
    if(y1 < y0) { int32_t t = y0; y0 = y1; y1 = t; }
    clipped = region_clip(map, &x0, &y0, &x1, &y1);
    if(clipped <= 0)
        return clipped;
    /* 1CA520..1CA53C never advances the inner-loop tile pointer. */
    for(int32_t y = y0; y <= y1; ++y) {
        ps2_scn_tile_t *tile = &map->tiles[y * map->width + x0];
        tile->f0C = 0;
        tile->f0B &= 0x9F;
    }
    return 1;
}

int ps2_func_1CA180(ps2_scn_map_t *map, ps2_scn_region_table_t *table,
                   int32_t x, int32_t y, int32_t x0, int32_t y0,
                   int32_t x1, int32_t y1) {
    int clipped;
    if(x0 == x1 && y0 == y1)
        return 1;
    if(x1 < x0) { int32_t t = x0; x0 = x1; x1 = t; }
    if(y1 < y0) { int32_t t = y0; y0 = y1; y1 = t; }
    if(x < x0 || x > x1 || y < y0 || y > y1)
        return 0;
    clipped = region_clip(map, &x0, &y0, &x1, &y1);
    if(clipped <= 0)
        return clipped;
    for(int32_t row = y0; row <= y1; ++row) {
        int32_t dy = region_word((uint32_t)row - (uint32_t)y);
        if(dy < -8) dy = -8;
        if(dy > 7) dy = 7;
        for(int32_t col = x0; col <= x1; ++col) {
            ps2_scn_tile_t *tile = &map->tiles[row * map->width + col];
            if(col == x && row == y) {
                int region = ps2_func_1CA7F0(map, table, x, y, x0, y0, x1, y1);
                if(region < 0)
                    return -1;
                tile->f0B = (tile->f0B & 0x9F) | 0x40;
                tile->f0C = (uint8_t)region;
            } else {
                int32_t dx = region_word((uint32_t)col - (uint32_t)x);
                if(dx < -8) dx = -8;
                if(dx > 7) dx = 7;
                /* Original nibble table392060: 8..15,0..7 for -8..7. */
                tile->f0B = (tile->f0B & 0x9F) | 0x20;
                tile->f0C = (uint8_t)((((uint32_t)dy & 15u) << 4) |
                                     ((uint32_t)dx & 15u));
            }
        }
    }
    return 1;
}

void ps2_scn_map_rebuild_geometry(ps2_scn_map_t *map) {
    int i, count = map->width * map->height;
    /* func_1CF3E0's zero-flags load path never changes the read elevations.
     * There are no tile objects yet: vt+0x44 and func_1D1CC0 cannot run. */
    for(i = 0; i < count; ++i)
        map->tiles[i].f04 = ps2_func_1CFCD0(map, i % map->width, i / map->width);
    ps2_func_1C9FA0(map);
    if(ps2_func_1C9E00(map, 0, 0, map->width - 1, map->height - 1, 0) < 0)
        return;
}

ps2_scn_slope_t ps2_scn_tile_slope(uint8_t slope, float fx, float fy) {
    float h = 0.0f, bias = 0.0f;
    switch(slope) {
    case 0: break;
    case 1: h = fx + fy < 1.0f ? fy : 1.0f - fx; break;
    case 2: h = fx + fy < 1.0f ? fx : 1.0f - fy; bias = 1.0f; break;
    case 3: h = fx <= fy ? 1.0f - fy : 1.0f - fx; break;
    case 4: h = fx <= fy ? fx : fy; break;
    case 5: h = 1.0f - fx; break;
    case 6: h = 1.0f - fy; bias = 1.0f; break;
    case 7: h = fy; break;
    case 8: h = fx; bias = 1.0f; break;
    case 9: h = fx - fy < 0.0f ? -(fx - fy) : 0.0f; break;
    case 10: h = fx - fy <= 0.0f ? 0.0f : fx - fy; bias = 1.0f; break;
    case 11: h = fx + fy < 1.0f ? 1.0f - (fx + fy) : 0.0f; break;
    case 12: h = fx + fy <= 1.0f ? 0.0f : (fx + fy) - 1.0f; break;
    case 13: h = fx + fy < 1.0f ? 1.0f - fx : fy; break;
    case 14: h = fx + fy < 1.0f ? 1.0f - fy : fx; bias = 1.0f; break;
    case 15: h = fx <= fy ? fy : fx; bias = 1.0f; break;
    case 16: h = fx <= fy ? 1.0f - fx : 1.0f - fy; bias = 1.0f; break;
    default: break;
    }
    return (ps2_scn_slope_t){h, bias};
}

int ps2_scn_map_to_screen(const ps2_scn_map_t *map, float x, float y,
                          int32_t *screen_x, int32_t *screen_y) {
    const ps2_scn_tile_t *t;
    ps2_scn_slope_t slope;
    float fx, fy, elevation, dy;
    int tx, ty;
    if(map == NULL || map->tiles == NULL || map->width <= 0 || map->height <= 0 ||
       map->width > 200 || map->height > 200 || screen_x == NULL || screen_y == NULL ||
       !isfinite(x) || !isfinite(y)) {
        fprintf(stderr, "ps2 scenario: invalid map projection input\n");
        return 0;
    }
    if(x < 0.0f) x = 0.0f;
    if(y < 0.0f) y = 0.0f;
    if(x >= (float)map->width) x = (float)map->width - 0.005f; /* D_4E28C0 */
    if(y >= (float)map->height) y = (float)map->height - 0.005f;
    tx = (int)x;
    ty = (int)y;
    fx = x - (float)tx;
    fy = y - (float)ty;
    t = &map->tiles[(size_t)ty * (size_t)map->width + (size_t)tx];
    if(t->f04 > 16) {
        fprintf(stderr, "ps2 scenario: invalid slope %u at %d,%d\n", t->f04, tx, ty);
        return 0;
    }
    /* Keep the original addition order: collapsing the elevation terms
     * changes rounding compared with the object's projection. */
    slope = ps2_scn_tile_slope(t->f04, fx, fy);
    elevation = (float)t->elevation + slope.height;
    *screen_x = t->screen_x + (int32_t)(30.0f * (fx + fy));
    dy = (float)t->elevation + (((1.0f + slope.bias) + fy) - fx);
    *screen_y = t->screen_y + (int32_t)(15.0f * (dy - elevation));
    return 1;
}

/* func_001C98A0 initializes each tile at elevation 1 and calls
 * func_001C9FA0 to project the initial grid. Manager setup is pending. */
static int ps2_func_1C98A0(ps2_scn_map_t *map, int32_t width, int32_t height) {
    int32_t i;
    if(width <= 0 || height <= 0 || width > 200 || height > 200)
        return 0; /* DC: reject rather than silently clamp an invalid file. */
    map->tiles = calloc((size_t)width * (size_t)height, sizeof(*map->tiles));
    if(map->tiles == NULL)
        return 0;
    map->width = width;
    map->height = height;
    for(i = 0; i < width * height; ++i)
        map->tiles[i].elevation = 1;
    ps2_func_1C9FA0(map);
    return 1;
}

/* func_001CB4D0 reads the three bytes per tile, discarding the third. */
static int ps2_func_1CB4D0(ps2_scn_map_t *map, int fd) {
    int32_t x, y, width = read_i32(fd), height = read_i32(fd);
    if(!ps2_func_1C98A0(map, width, height))
        return 0;
    for(y = 0; y < map->height; ++y) {
        for(x = 0; x < map->width; ++x) {
            ps2_scn_tile_t *t = &map->tiles[(size_t)y * (size_t)map->width + (size_t)x];
            t->terrain = read_u8(fd);   /* sp+0x8D -> tile+5 */
            t->elevation = read_u8(fd); /* sp+0x8E -> tile+6 */
            (void)read_u8(fd);          /* sp+0x8F, unused */
        }
    }
    ps2_scn_map_rebuild_geometry(map);
    return 1;
}

/* TRIBE player vt+0x68 (0x2DDA20). Its RGE part func_203210 only reads for
 * version <= 1.05 (DC: not ported); func_2D3380 and the AI object built
 * with func_2D3310 are not ported. */
static void ps2_func_2DDA20(ps2_scn_player_t *p, int fd, float version) {
    p->present = 1;
    if(!(version <= V(1.06f))) {
        read_n(fd, &p->attr[0], 4);
        read_n(fd, &p->attr[1], 4);
        read_n(fd, &p->attr[3], 4);
        read_n(fd, &p->attr[2], 4);
        p->attr_mask |= UINT64_C(0xF);
        if(!(version < V(1.12f))) {
            read_n(fd, &p->attr[0x38], 4);
            read_n(fd, &p->attr[9], 4);
            p->attr_mask |= (UINT64_C(1) << 0x38) | (UINT64_C(1) << 9);
        }
    }
    p->attr[0x1E] = 0.0f;
    p->attr[0x15] = 0.0f;
    p->attr_mask |= (UINT64_C(1) << 0x1E) | (UINT64_C(1) << 0x15);
}

static void victory_release(ps2_scn_victory_t *v) {
    free(v->entries);
    free(v->points);
    memset(v, 0, sizeof(*v));
}

/* func_00315560 with flag 1 (TRIBE vt+0x124 -> func_3071A0). func_1EC550
 * object lookups are not ported: object ids stay unresolved and +0x2E is
 * not forced to 3. */
static void ps2_func_315560(ps2_scn_victory_t *v, int fd, const int32_t *map, int flag) {
    int32_t i;
    victory_release(v);
    v->version = flag == 1 ? read_f32(fd) : 0.0f;
    v->count = read_i32(fd);
    v->f0C = read_u8(fd);
    if(v->count > 0)
        v->entries = calloc((size_t)v->count, sizeof(*v->entries));
    for(i = 0; i < v->count; ++i) {
        ps2_scn_victory_entry_t tmp, *e = v->entries != NULL ? &v->entries[i] : &tmp;
        e->type = read_u8(fd);
        e->f04 = read_i32(fd);
        e->player = read_i32(fd);
        e->f0C = read_i32(fd);
        e->f10 = read_i32(fd);
        e->f14 = read_i32(fd);
        e->f18 = read_i32(fd);
        e->f1C = read_i32(fd);
        e->f20 = read_i32(fd);
        e->object_a = read_i32(fd);
        e->object_b = read_i32(fd);
        e->f2C = read_u8(fd);
        e->f2D = read_u8(fd);
        e->f2E = read_u8(fd);
        if(e->player >= 0 && map != NULL)
            e->player = e->player < PS2_SCN_MAX_PLAYERS ? map[e->player] : -1; /* DC: bound */
    }
    if(!(v->version < 1.0f)) {
        v->f18 = read_i32(fd);
        v->point_count = read_i32(fd);
        if(!(v->version < 2.0f)) {
            v->f1C = read_i32(fd);
            v->f20 = read_i32(fd);
        }
        if(v->point_count > 0)
            v->points = calloc((size_t)v->point_count, sizeof(*v->points));
        for(i = 0; i < v->point_count; ++i) {
            ps2_scn_victory_point_t tmp, *q = v->points != NULL ? &v->points[i] : &tmp;
            q->f00 = read_u8(fd);
            q->f01 = read_u8(fd);
            q->f08 = read_i32(fd);
            q->f10 = read_i32(fd);
            q->f14 = read_i32(fd);
            q->f18 = read_i32(fd);
            q->f02 = read_u8(fd);
            q->f04 = read_u8(fd);
            q->f1C = read_i32(fd);
            if(v->f18 < 0)
                q->f14 = 0;
            if(!(v->version < 2.0f)) {
                q->f0C = read_i32(fd);
                q->f20 = read_i32(fd);
            } else {
                q->f0C = 0;
                q->f20 = 0;
            }
        }
    }
    v->f18 = 0; /* both branches at 0x315A04 store zero */
}

/* RGE player vt+0x70 (func_002036A0). self is the world index (+0xBA0).
 * DC: the game-setup scan (func_188870/func_190EB0/func_1881E0) that may set
 * s4 is not ported; s4 = 0 as in a single-player campaign. func_204A50,
 * func_315A90 and the TRIBE tail (0x2DDBD0 bytes at +0x21C0) are not
 * ported. */
static void ps2_func_2036A0(ps2_scn_player_t *p, int fd, const int32_t *map,
                            float version, int self, int world_players) {
    const int s4 = 0;
    int16_t len, count, k;
    char *buf;

    p->present = 1;
    len = read_len(fd);
    if(len > 0) {
        buf = calloc((size_t)len + 1u, 1);
        if(buf != NULL) {
            read_n(fd, buf, (uint32_t)len);
            if(p->name == NULL)
                p->name = buf;
            else
                free(buf);
        } else {
            skip_n(fd, (uint32_t)len);
        }
    }
    p->view_x = read_f32(fd);
    p->view_y = read_f32(fd);
    read_n(fd, &p->fC74, 2);
    read_n(fd, &p->fC76, 2);
    if(!(version <= 1.0f)) {
        uint8_t fC58 = read_u8(fd);
        if(!s4)
            p->fC58 = fC58;
    }
    if(version <= V(1.06f))
        read_n(fd, p->attr, 0x74); /* DC: assumes +0xBA8 attribute count > 0 */
    count = read_len(fd);
    for(k = 0; k < count; ++k) {
        uint8_t d = read_u8(fd);
        int idx;
        if(s4)
            continue;
        idx = map != NULL ? (k < PS2_SCN_MAX_PLAYERS ? (int16_t)map[k] : -1) : k;
        if(idx < 0 || idx >= world_players || idx >= PS2_SCN_MAX_PLAYERS)
            continue;
        p->relation[idx] = d;
        if(idx == 0)
            p->stance[idx] = 0;
        else if(idx == self)
            p->stance[idx] = 1;
        else if(d == 0)
            p->stance[idx] = 2;
        else if(d == 1)
            p->stance[idx] = 3;
        else
            p->stance[idx] = 4;
    }
    if(!(version < V(1.08f))) {
        int32_t vals[9];
        read_n(fd, vals, sizeof(vals));
        if(!s4) {
            for(k = 0; k < count && k < 9; ++k) { /* DC: bound to vals */
                int a3 = map != NULL ? (int16_t)map[k] : k;
                if(a3 == -1)
                    a3 = k;
                if(a3 >= 0 && a3 < PS2_SCN_MAX_PLAYERS)
                    p->stance[a3] = vals[k];
            }
        }
    }
    if(!(version < V(1.13f))) {
        int32_t v = read_i32(fd);
        if(self != 0)
            p->f204A50 = v;
    }
    ps2_func_315560(&p->victory, fd, map, !(version < V(1.09f)) ? 1 : 0);
}

/* func_00300CC0 (func_304170 metadata pointer not ported). */
static void ps2_func_300CC0(ps2_scn_condition_t *c, int fd, int index) {
    int32_t n, i;
    c->index = index;
    for(i = 0; i < PS2_SCN_COND_PARAMS; ++i)
        c->param[i] = -1;
    c->type = read_i32(fd);
    n = read_i32(fd);
    if(n < 0)
        n = 0;
    /* DC: the PS2 reads n*4 bytes without a bound. */
    read_n(fd, c->param, (uint32_t)(n < PS2_SCN_COND_PARAMS ? n : PS2_SCN_COND_PARAMS) * 4u);
    if(n > PS2_SCN_COND_PARAMS)
        skip_n(fd, (uint32_t)(n - PS2_SCN_COND_PARAMS) * 4u);
}

/* func_00301760 (func_304180 metadata pointer not ported). */
static void ps2_func_301760(ps2_scn_effect_t *e, int fd, int index) {
    int32_t n, i;
    e->index = index;
    for(i = 0; i < PS2_SCN_EFFECT_PARAMS; ++i)
        e->param[i] = -1;
    e->type = read_i32(fd);
    n = read_i32(fd);
    if(n < 0)
        n = 0;
    /* DC: the PS2 reads n*4 bytes without a bound. */
    read_n(fd, e->param, (uint32_t)(n < PS2_SCN_EFFECT_PARAMS ? n : PS2_SCN_EFFECT_PARAMS) * 4u);
    if(n > PS2_SCN_EFFECT_PARAMS)
        skip_n(fd, (uint32_t)(n - PS2_SCN_EFFECT_PARAMS) * 4u);
    e->text = read_blob(fd, read_i32(fd));
    e->sound = read_blob(fd, read_i32(fd));
    if(e->param[4] > 0) {
        e->selected = calloc((size_t)e->param[4], 4);
        if(e->selected != NULL)
            read_n(fd, e->selected, (uint32_t)e->param[4] * 4u);
        else
            skip_n(fd, (uint32_t)e->param[4] * 4u);
    }
}

static int32_t *read_order(int fd, int32_t count) {
    int32_t i, *order = count > 0 ? calloc((size_t)count, 4) : NULL;
    for(i = 0; i < count; ++i) {
        int32_t v = read_i32(fd);
        if(order != NULL)
            order[i] = v;
    }
    return order;
}

/* func_003027D0 */
static void ps2_func_3027D0(ps2_scn_trigger_t *t, int fd) {
    int32_t i;
    memset(t, 0, sizeof(*t));
    t->enabled = 1;
    t->f10 = -1;
    t->enabled = read_i32(fd);
    t->looping = read_u8(fd);
    t->f10 = read_i32(fd);
    t->f05 = read_u8(fd);
    t->f08 = read_i32(fd);
    t->f38 = read_i32(fd);
    t->description = read_blob(fd, read_i32(fd));
    t->name = read_blob(fd, read_i32(fd));
    t->effect_count = read_i32(fd);
    if(t->effect_count > 0)
        t->effects = calloc((size_t)t->effect_count, sizeof(*t->effects));
    for(i = 0; i < t->effect_count; ++i) {
        ps2_scn_effect_t tmp = {0}, *e = t->effects != NULL ? &t->effects[i] : &tmp;
        ps2_func_301760(e, fd, i);
        if(e == &tmp) {
            free(tmp.selected);
            free(tmp.text);
            free(tmp.sound);
        }
    }
    t->effect_order = read_order(fd, t->effect_count);
    t->condition_count = read_i32(fd);
    if(t->condition_count > 0)
        t->conditions = calloc((size_t)t->condition_count, sizeof(*t->conditions));
    for(i = 0; i < t->condition_count; ++i) {
        ps2_scn_condition_t tmp, *c = t->conditions != NULL ? &t->conditions[i] : &tmp;
        ps2_func_300CC0(c, fd, i);
    }
    t->condition_order = read_order(fd, t->condition_count);
}

static void trigger_release(ps2_scn_trigger_t *t) {
    int32_t i;
    for(i = 0; t->effects != NULL && i < t->effect_count; ++i) {
        free(t->effects[i].selected);
        free(t->effects[i].text);
        free(t->effects[i].sound);
    }
    free(t->effects);
    free(t->effect_order);
    free(t->conditions);
    free(t->condition_order);
    free(t->description);
    free(t->name);
}

/* func_003033E0. func_3037D0 (parameter metadata tables) is not ported. */
static void ps2_func_3033E0(ps2_scn_triggers_t *s, int fd) {
    int32_t i;
    memset(s, 0, sizeof(*s));
    read_n(fd, &s->version, 8);
    s->f04 = read_u8(fd);
    s->count = read_i32(fd);
    if(s->count > 0)
        s->triggers = calloc((size_t)s->count, sizeof(*s->triggers));
    for(i = 0; i < s->count; ++i) {
        ps2_scn_trigger_t tmp, *t = s->triggers != NULL ? &s->triggers[i] : &tmp;
        ps2_func_3027D0(t, fd);
        if(t == &tmp)
            trigger_release(&tmp);
    }
    s->order = read_order(fd, s->count);
}

/* func_00332450 */
static int ps2_func_332450(ps2_scn_world_t *w, int fd, const int32_t *player_slot,
                           int world_players, const char version_word[4],
                           ps2_string_lookup_t lookup) {
    int32_t hdrlen = 0, i, s2;
    float f20;

    if(world_players > PS2_SCN_MAX_PLAYERS)
        world_players = PS2_SCN_MAX_PLAYERS; /* DC: tmp table holds 9 */
    ps2_func_226D40(fd, &hdrlen, 4);
    if(hdrlen > 0) {
        void *hdr = malloc((size_t)hdrlen);
        if(hdr == NULL) {
            ps2_func_226BF0(fd);
            return 0;
        }
        ps2_func_226D40(fd, hdr, (uint32_t)hdrlen);
        free(hdr);
    }
    w->next_object_id = read_i32(fd);
    ps2_func_304460(&w->scenario, fd, w, lookup); /* vt+0x90 */
    if(!ps2_func_1CB4D0(&w->map, fd))             /* vt+0x48 */
        return 0;

    for(i = 0; i < PS2_SCN_MAX_PLAYERS; ++i)
        w->player_map[i] = -1;
    for(i = 0; i < world_players; ++i) {
        int32_t slot = player_slot != NULL ? player_slot[i] : i;
        if(slot >= 0 && slot < PS2_SCN_MAX_PLAYERS)
            w->player_map[slot] = i;
    }
    /* func_207970 per player: not ported. */

    w->player_count = read_i32(fd);
    for(i = 1; i < w->player_count; ++i) {
        int target = 0;
        if(i < world_players && i < PS2_SCN_MAX_PLAYERS && w->player_map[i] >= 0)
            target = w->player_map[i];
        ps2_func_2DDA20(&w->player[target], fd, V(1.12f));
    }

    for(s2 = 0; s2 < w->player_count; ++s2) {
        int32_t n = read_i32(fd), k;
        int target = s2 < PS2_SCN_MAX_PLAYERS ? w->player_map[s2] : -1;
        ps2_scn_player_t *p = target >= 0 ? &w->player[target] : NULL;
        if(p != NULL && n > 0) {
            ps2_scn_unit_t *grown = realloc(p->units, sizeof(*grown) * (size_t)(p->unit_count + n));
            if(grown != NULL)
                p->units = grown;
            else
                p = NULL;
        }
        for(k = 0; k < n; ++k) {
            ps2_scn_unit_t u;
            u.x = read_f32(fd);
            u.y = read_f32(fd);
            u.z = read_f32(fd);
            u.id = read_i32(fd);
            read_n(fd, &u.type, 2);
            u.state = read_u8(fd);
            u.angle = read_f32(fd);
            if(u.type == 0x66 || u.type == 0x42 || u.type == 0x3B) {
                u.x = (float)(int32_t)u.x + 0.5f; /* func_123350 */
                u.y = (float)(int32_t)u.y + 0.5f;
            }
            u.frame = -1;
            if(memcmp(version_word, g_word_114, 4) != 0)
                read_n(fd, &u.frame, 2);
            u.garrison = read_i32(fd);
            /* player vt+0x64 creates the object; DC keeps the record. */
            if(p != NULL)
                p->units[p->unit_count++] = u;
        }
    }

    f20 = V(1.13f);
    if(memcmp(version_word, g_word_114, 4) == 0 || memcmp(version_word, g_word_115, 4) == 0 ||
       memcmp(version_word, g_word_116, 4) == 0)
        f20 = V(1.12f);
    w->player_count = read_i32(fd);
    for(i = 1; i < w->player_count; ++i) {
        int target = 0;
        if(i < world_players && i < PS2_SCN_MAX_PLAYERS && w->player_map[i] >= 0)
            target = w->player_map[i];
        ps2_func_2036A0(&w->player[target], fd, w->player_map, f20, target, world_players);
    }
    /* Object vt+0x38 passes, func_23A090/180/280/370 and player vt+0x34: not ported. */
    return 1;
}

int ps2_func_314710(ps2_scn_world_t *w, int fd, const int32_t *player_slot,
                    int world_players, const char version_word[4],
                    ps2_string_lookup_t lookup) {
    memset(w, 0, sizeof(*w));
    if(!ps2_func_332450(w, fd, player_slot, world_players, version_word, lookup)) {
        ps2_func_226BF0(fd);
        return 0;
    }
    ps2_func_3033E0(&w->triggers, fd);
    w->end_pos = ps2_memfile_tell(fd);
    ps2_func_226BF0(fd);
    /* gp-0x7400 = 1; func_188A90(player[1]+0xC59); gp-0x7400 = 0: not ported. */
    return 1;
}

void ps2_scn_world_release(ps2_scn_world_t *w) {
    int i;
    ps2_scenario_release(&w->scenario);
    free(w->map.tiles);
    for(i = 0; i < PS2_SCN_MAX_PLAYERS; ++i) {
        free(w->player[i].name);
        free(w->player[i].units);
        victory_release(&w->player[i].victory);
    }
    for(i = 0; w->triggers.triggers != NULL && i < w->triggers.count; ++i)
        trigger_release(&w->triggers.triggers[i]);
    free(w->triggers.triggers);
    free(w->triggers.order);
    memset(w, 0, sizeof(*w));
}
