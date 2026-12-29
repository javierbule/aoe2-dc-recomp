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
