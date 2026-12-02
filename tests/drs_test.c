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

int main(int argc, char **argv) {
    FILE *f;
    drs_archive_t ar0, ar1, ar2;
    uint8_t pal[256][3];
    static const int32_t terr_ids[] = { 15001, 15000, 15011, 15017, 15002, 15018 };
    static const int32_t bld_ids[] = { 305, 133, 2235, 1251, 1254, 2560, 2561, 1034 };
    static const int32_t unit_ids[] = { 1484, 1473, 1048, 1038, 12, 2, 2089, 2079, 3634 };
    unsigned i;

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
        assert(bm.w == 61u && bm.h == 31u && bm.tex_w == 64u && bm.tex_h == 32u);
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
    puts("drs_test: OK (terrains 4.1k, buildings 4.2k, units kind=3 decoded & verified)");
    return 0;
}
