#include "../src/drs.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned count_nonzero(const drs_bitmap_t *bm, uint16_t *out_shadow) {
    unsigned n = 0, sh = 0, y, x;
    for(y = 0; y < bm->h; ++y) {
        for(x = 0; x < bm->w; ++x) {
            uint16_t px = bm->pixels[(size_t)y * bm->tex_w + x];
            if(px != 0)
                ++n;
            if(px == 0x7000u)
                ++sh;
        }
    }
    if(out_shadow != NULL)
        *out_shadow = (uint16_t)sh;
    return n;
}

static unsigned diff_pixels(const drs_bitmap_t *a, const drs_bitmap_t *b) {
    unsigned d = 0, y, x;
    assert(a->w == b->w && a->h == b->h);
    for(y = 0; y < a->h; ++y)
        for(x = 0; x < a->w; ++x)
            if(a->pixels[(size_t)y * a->tex_w + x] != b->pixels[(size_t)y * b->tex_w + x])
                ++d;
    return d;
}

static void check_kind4(void) {
    uint8_t blob[40] = {
        0, 0, 0, 0, 1, 0, 4, 0,
        1, 0, 1, 0, 24, 0, 1, 0,
        5, 0, 2, 0, 254, 255, 253, 255
    };
    uint8_t atlas[1027] = {0}, pal[256][3] = {{0}};
    const uint8_t *bands[32] = {atlas};
    unsigned y = 0, h = 0;
    drs_bitmap_t bm;
    pal[16][2] = 255;
    pal[32][0] = 255;
    pal[33][1] = 255;
    blob[24] = blob[32] = 16;
    blob[33] = blob[38] = blob[39] = 33;
    atlas[512] = 0x80;
    atlas[513] = 0xE0;
    atlas[514] = 0xF9;
    atlas[1024] = 0xE0;
    atlas[1025] = 0x98;
    assert(drs_decode_k4(blob, sizeof blob, 0, bands, sizeof atlas,
                          pal, DRS_TEAM_RED, &bm) == 0);
    assert(bm.w == 5 && bm.h == 2 && bm.hx == -2 && bm.hy == -3);
    const uint16_t expected[10] = {
        0xFF00, 0xF00F, 0, 0xF0F0, 0,
        0, 0xFF00, 0xF0F0, 0xF00F, 0xF00F
    };
    assert(bm.tex_w == 5 && bm.tex_h == 2 &&
           memcmp(bm.pixels, expected, sizeof expected) == 0);
    drs_bitmap_free(&bm);
    assert(drs_decode_k4(blob, sizeof blob, 0, bands, sizeof atlas,
                          pal, 0, &bm) == 0);
    assert(bm.pixels[0] == 0xF00F && bm.pixels[1] == 0xF00F);
    drs_bitmap_free(&bm);
    assert(drs_decode_k4(blob, sizeof blob, 0, bands, sizeof atlas - 1,
                          pal, DRS_TEAM_RED, &bm) == -1);
    assert(drs_decode_k4(blob, sizeof blob - 1, 0, bands, sizeof atlas,
                          pal, DRS_TEAM_RED, &bm) == -1);
    assert(drs_decode_k4(blob, sizeof blob, 1, bands, sizeof atlas,
                          pal, DRS_TEAM_RED, &bm) == -1);
    /* Rows 31 and 32 come from two separate bands; the others are not read. */
    static uint8_t split[2][DRS_ATLAS_BAND_ROWS * 512u];
    assert(drs_k4_rows(blob, sizeof blob, 0, &y, &h) == 0 && y == 1 && h == 2);
    assert(drs_k4_rows(blob, sizeof blob, 1, &y, &h) == -1);
    memcpy(split[0] + 31u * 512u, atlas + 512, 512);
    memcpy(split[1], atlas + 1024, 3);
    blob[10] = 31 + 64;
    bands[0] = NULL;
    bands[2] = split[0];
    assert(drs_decode_k4(blob, sizeof blob, 0, bands, 128u * 512u,
                          pal, DRS_TEAM_RED, &bm) == -1);
    bands[3] = split[1];
    assert(drs_decode_k4(blob, sizeof blob, 0, bands, 128u * 512u,
                          pal, DRS_TEAM_RED, &bm) == 0);
    assert(memcmp(bm.pixels, expected, sizeof expected) == 0);
    drs_bitmap_free(&bm);
    blob[10] = 1;
    bands[0] = atlas;
    blob[8] = 255;
    blob[9] = 3;
    assert(drs_decode_k4(blob, sizeof blob, 0, bands, sizeof atlas,
                          pal, DRS_TEAM_RED, &bm) == -1);
}

/* Every sprite read alone is the one of the whole file. */
static void check_single_frames(FILE *f, const drs_archive_t *ar,
                                const uint8_t pal[256][3]) {
    unsigned alone = 0, whole = 0, files = 0;
    size_t most = 0, most_part = 0;
    for(unsigned i = 0; i < ar->count; ++i) {
        const drs_entry_t *e = &ar->entries[i];
        uint8_t *blob, *one;
        unsigned count;
        int kind;
        size_t size;
        if(e->size < 24u || drs_read_blob(f, e->off, e->size, &blob) != 0)
            continue;
        count = drs_frame_count(blob, e->size);
        kind = memcmp(blob, "4.1k", 4) == 0 ? 1 : memcmp(blob, "4.2k", 4) == 0 ? 2 :
               count != 0 && blob[6] == 3 ? 3 : 0;
        files += kind != 0;
        for(unsigned k = 0; k < count; ++k) {
            drs_bitmap_t a, b;
            int rc[2] = {-1, -1};
            if(drs_read_frame(f, e->off, e->size, k, &one, &size) != 0) {
                whole += kind != 0;
                continue;
            }
            assert(kind != 0 && drs_frame_count(one, size) == count);
            for(int n = 0; n < 2; ++n) {
                const uint8_t *from = n == 0 ? blob : one;
                size_t bytes = n == 0 ? e->size : size;
                drs_bitmap_t *to = n == 0 ? &a : &b;
                rc[n] = kind == 1 ? drs_decode_41k(from, bytes, k, pal, to) :
                        kind == 2 ? drs_decode_42k(from, bytes, k, pal, DRS_TEAM_RED, to) :
                                    drs_decode_k3(from, bytes, k, pal, DRS_TEAM_RED, to);
            }
            assert(rc[0] == rc[1]);
            for(unsigned y = 0; kind == 2 && rc[0] == 0 && y < a.h; y += 32u) { /* and by parts */
                uint8_t *part = NULL;
                size_t bytes = 0;
                drs_bitmap_t rows;
                assert(drs_read_frame_part(f, e->off, e->size, k, y, 32u, &part, &bytes) == a.h);
                assert(drs_decode_42k(part, bytes, 0, pal, DRS_TEAM_RED, &rows) == 0);
                assert(rows.w == a.w && rows.h == (a.h - y < 32u ? a.h - y : 32u));
                assert(rows.hx == a.hx && rows.hy == a.hy);
                assert(memcmp(rows.pixels, a.pixels + (size_t)y * a.tex_w,
                              (size_t)rows.w * rows.h * 2u) == 0);
                if(bytes > most_part)
                    most_part = bytes;
                drs_bitmap_free(&rows);
                free(part);
            }
            if(rc[0] == 0) {
                assert(a.hx == b.hx && a.hy == b.hy && diff_pixels(&a, &b) == 0);
                drs_bitmap_free(&a);
                drs_bitmap_free(&b);
                ++alone;
                if(size > most)
                    most = size;
            }
            free(one);
        }
        assert(drs_read_frame(f, e->off, e->size, count, &one, &size) != 0 && one == NULL);
        free(blob);
    }
    printf("single frames: %u of %u files, %u need the file, largest %lu bytes, by parts %lu\n",
           alone, files, whole, (unsigned long)most, (unsigned long)most_part);
    assert(files > 0 && alone > 0 && whole == 0);
}

/* The decoder of the game against the one of the menus: the same shape, colours of
 * five bits and the outline apart, only in the frames that have it. */
static void check_sprites(FILE *f, const drs_archive_t *ar, const uint8_t pal[256][3]) {
    unsigned long frames = 0, outlined = 0, marks = 0, shadows = 0;
    for(unsigned i = 0; i < ar->count; i += 7) {
        const drs_entry_t *e = &ar->entries[i];
        uint8_t *blob;
        int kind;
        if(e->size < 24u || drs_read_blob(f, e->off, e->size, &blob) != 0)
            continue;
        kind = memcmp(blob, "4.2k", 4) == 0 ? 2 : drs_frame_count(blob, e->size) != 0 && blob[6] == 3 ? 3 : 0;
        for(unsigned k = 0; kind != 0 && k < drs_frame_count(blob, e->size); ++k) {
            const uint8_t *rec = blob + 8u + k * 16u;
            drs_bitmap_t a, b;
            unsigned long here = 0;
            const int rc = kind == 2 ? drs_decode_42k(blob, e->size, k, pal, DRS_TEAM_RED, &a) :
                                       drs_decode_k3(blob, e->size, k, pal, DRS_TEAM_RED, &a);
            assert(drs_decode_sprite(blob, e->size, k, NULL, 0, pal, DRS_TEAM_RED, &b) == rc);
            if(rc != 0)
                continue;
            assert(a.w == b.w && a.h == b.h && a.hx == b.hx && a.hy == b.hy);
            assert(drs_frame_rows(blob, e->size, k) == b.h);
            for(unsigned y = 0; y < b.h; y += 32u) { /* and by parts */
                drs_bitmap_t part;
                assert(drs_decode_sprite_rows(blob, e->size, k, NULL, 0, pal, DRS_TEAM_RED, y, 32u,
                                              &part) == 0);
                assert(part.w == b.w && part.h == (b.h - y < 32u ? b.h - y : 32u));
                assert(part.hx == b.hx && part.hy == b.hy);
                assert(memcmp(part.pixels, b.pixels + (size_t)y * b.tex_w,
                              (size_t)part.w * part.h * 2u) == 0);
                drs_bitmap_free(&part);
            }
            {
                drs_bitmap_t none;
                assert(drs_decode_sprite_rows(blob, e->size, k, NULL, 0, pal, DRS_TEAM_RED, b.h,
                                              32u, &none) != 0 && none.pixels == NULL);
            }
            for(size_t n = 0; n < (size_t)b.tex_w * b.tex_h; ++n) {
                const uint16_t p = b.pixels[n];
                if(p & DRS_SPRITE_COLOR) {
                    assert(a.pixels[n] >> 12 == 15 &&
                           (a.pixels[n] >> 8 & 15) == p >> 12 && (a.pixels[n] >> 4 & 15) == (p >> 7 & 15) &&
                           (a.pixels[n] & 15) == (p >> 1 & 15));
                } else {
                    assert(p == DRS_SPRITE_CLEAR || p == DRS_SPRITE_SHADOW || p == DRS_SPRITE_OUTLINE);
                    assert(a.pixels[n] == 0 || a.pixels[n] == 0x7000u || kind == 3);
                    here += p == DRS_SPRITE_OUTLINE;
                    shadows += p == DRS_SPRITE_SHADOW;
                }
            }
            assert(here == 0 || (rec[6] & 8));
            marks += here;
            outlined += here != 0;
            ++frames;
            drs_bitmap_free(&a);
            drs_bitmap_free(&b);
        }
        free(blob);
    }
    printf("sprites: %lu frames, %lu with an outline of %lu pixels, %lu of shadow\n", frames, outlined, marks,
           shadows);
    assert(outlined > 0 && outlined < frames && shadows > 0);
}

int main(int argc, char **argv) {
    FILE *f;
    drs_archive_t ar0, ar1, ar2;
    uint8_t pal[256][3];
    static const int32_t terr_ids[] = { 15001, 15000, 15011, 15017, 15002, 15018 };
    static const int32_t bld_ids[] = { 305, 133, 2235, 1251, 1254, 2560, 2561, 1034 };
    static const int32_t unit_ids[] = { 1484, 1473, 1048, 1038, 12, 2, 2089, 2079, 3634 };
    unsigned i;

    check_kind4();
    if(argc < 2) {
        puts("drs_test: skipped (no ALL_DATA.BIN arg)");
        return 0;
    }
    f = fopen(argv[1], "rb");
    assert(f != NULL);
    assert(drs_open_archive(f, DRS_ARCHIVE_GRAPHICS, &ar0) == 0 && ar0.count == 1347u);
    assert(drs_open_archive(f, DRS_ARCHIVE_INTERFACE, &ar1) == 0 && ar1.count == 321u);
    assert(drs_open_archive(f, DRS_ARCHIVE_TERRAIN, &ar2) == 0 && ar2.count == 21u);
    assert(drs_load_palette(f, &ar1, 50500, pal) == 0);
    assert(pal[17][2] > pal[17][0]); /* Blue player color */
    assert(pal[33][0] > pal[33][2]); /* Red player color */

    check_single_frames(f, &ar0, pal);
    check_sprites(f, &ar0, pal);
    for(i = 0; i < sizeof(terr_ids) / sizeof(terr_ids[0]); ++i) {
        uint32_t off, sz;
        uint8_t *blob;
        drs_bitmap_t bm;
        assert(drs_find(&ar2, "slp", terr_ids[i], &off, &sz) == 0);
        assert(drs_read_blob(f, off, sz, &blob) == 0);
        assert(drs_frame_count(blob, sz) > 0);
        assert(drs_decode_41k(blob, sz, 0, pal, &bm) == 0);
        assert(bm.w == 61u && bm.h == 31u && bm.tex_w == 61u && bm.tex_h == 31u);
        assert(count_nonzero(&bm, NULL) >= 900u);
        drs_bitmap_free(&bm);
        free(blob);
    }

    for(i = 0; i < sizeof(bld_ids) / sizeof(bld_ids[0]); ++i) {
        uint32_t off, sz;
        uint8_t *blob;
        drs_bitmap_t blue, red;
        assert(drs_find(&ar0, "slp", bld_ids[i], &off, &sz) == 0);
        assert(drs_read_blob(f, off, sz, &blob) == 0);
        assert(drs_decode_42k(blob, sz, 0, pal, DRS_TEAM_BLUE, &blue) == 0);
        assert(drs_decode_42k(blob, sz, 0, pal, DRS_TEAM_RED, &red) == 0);
        assert(count_nonzero(&blue, NULL) > 50u);
        if(i < 3u)
            assert(diff_pixels(&blue, &red) > 0u);
        drs_bitmap_free(&blue);
        drs_bitmap_free(&red);
        free(blob);
    }

    for(i = 0; i < sizeof(unit_ids) / sizeof(unit_ids[0]); ++i) {
        uint32_t off, sz;
        uint8_t *blob;
        drs_bitmap_t blue, red;
        uint16_t shadows = 0;
        assert(drs_find(&ar0, "slp", unit_ids[i], &off, &sz) == 0);
        assert(drs_read_blob(f, off, sz, &blob) == 0);
        assert(drs_frame_count(blob, sz) >= 10u);
        assert(drs_decode_k3(blob, sz, 0, pal, DRS_TEAM_BLUE, &blue) == 0);
        assert(drs_decode_k3(blob, sz, 0, pal, DRS_TEAM_RED, &red) == 0);
        assert(count_nonzero(&blue, &shadows) > 50u);
        assert(shadows > 0u);
        if(i < 8u)
            assert(diff_pixels(&blue, &red) > 0u);
        drs_bitmap_free(&blue);
        drs_bitmap_free(&red);
        free(blob);
    }

    drs_close_archive(&ar0);
    drs_close_archive(&ar1);
    drs_close_archive(&ar2);
    fclose(f);
    puts("drs_test: OK (terrains 4.1k, buildings 4.2k, units kind3; "
         "kind4 odd atlas columns, native LUT/team gates, transparency and bounds)");
    return 0;
}
