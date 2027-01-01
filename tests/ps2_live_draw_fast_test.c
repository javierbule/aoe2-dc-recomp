/* Drawing shortcuts against the long way round: the same order and the same
 * pixels. Needs no data of the game. */
#undef NDEBUG
#include <assert.h>
#include "../src/dc_live_play.c"

enum { W = 97, H = 448, EDGE = 8 };

static uint32_t seed = 7;
static unsigned rnd(unsigned n) {
    seed = seed * 1664525u + 1013904223u;
    return (seed >> 12) % n;
}

/* Blocks of the pool keep what is theirs, and empty segments are whole again. */
static void check_pool(void) {
    enum { N = 400 };
    static struct { uint8_t *at; uint32_t size; uint8_t mark; } have[N];
    dc_pool_t pool = {.limit = 6};
    for(int turn = 0; turn < 200000; ++turn) {
        const unsigned i = rnd(N);
        if(have[i].at != NULL) {
            for(uint32_t k = 0; k < have[i].size; k += 1 + have[i].size / 16)
                assert(have[i].at[k] == have[i].mark);
            assert(have[i].at[have[i].size - 1] == have[i].mark);
            assert(dc_pool_free(&pool, have[i].at));
            have[i].at = NULL;
            dc_pool_release(&pool, (int)rnd(6));
            continue;
        }
        have[i].size = 1 + rnd(rnd(8) == 0 ? DC_POOL_LARGEST - 8 : 1500);
        have[i].mark = (uint8_t)turn;
        while((have[i].at = dc_pool_get(&pool, have[i].size)) == NULL && dc_pool_grow(&pool, rnd(2) ? DC_POOL_SEGMENT : DC_POOL_SMALL))
            ;
        if(have[i].at != NULL) {
            assert(((uintptr_t)have[i].at & 7u) == 0 && dc_pool_bytes(have[i].at) >= have[i].size);
            memset(have[i].at, have[i].mark, have[i].size);
        }
    }
    assert(pool.count > 1 && dc_pool_get(&pool, DC_POOL_LARGEST + 1) == NULL);
    assert(dc_pool_free(&pool, &pool) == 0);
    for(int i = 0; i < N; ++i)
        if(have[i].at != NULL)
            assert(dc_pool_free(&pool, have[i].at));
    while(pool.count > 0) {
        assert(pool.room[0] == pool.size[0]);
        assert(dc_pool_release(&pool, 0));
    }
}

static void check_order(void) {
    static const size_t counts[] = {0, 1, 2, 3, 31, 700, 4096, 5000};
    lp_cache_t *cache = calloc(1, sizeof *cache);
    assert(cache != NULL);
    for(size_t c = 0; c < sizeof counts / sizeof *counts; ++c)
        for(int wide = 0; wide < 2; ++wide) {
            lp_graphic_item_t *sorted = malloc((counts[c] + 1u) * sizeof *sorted);
            assert(sorted != NULL);
            cache->graphic_items_count = 0;
            for(size_t i = 0; i < counts[c]; ++i)
                assert(append_graphic_item(cache, (lp_graphic_item_t){
                           .depth = (int)rnd(wide ? 40000u : 300u) - 100, .sx = (int)i,
                           .layer = (uint8_t)rnd(wide ? 256u : 41u)}) == 0);
            if(counts[c] > 0)
                memcpy(sorted, cache->graphic_items, counts[c] * sizeof *sorted);
            qsort(sorted, counts[c], sizeof *sorted, compare_graphic_items);
            sort_graphic_items(cache);
            for(size_t i = 0; i < counts[c]; ++i)
                assert(sorted[i].sequence == cache->graphic_items[i].sequence &&
                       sorted[i].sx == cache->graphic_items[i].sx &&
                       sorted[i].layer == cache->graphic_items[i].layer &&
                       sorted[i].depth == cache->graphic_items[i].depth);
            free(sorted);
        }
    free(cache->graphic_items);
    free(cache);
}

/* What 31E110 leaves at a pixel, worked out one by one. */
static uint16_t plain_pixel(uint16_t p, uint16_t under, int ground, lp_tone_t tone, unsigned level) {
    if(p == DRS_SPRITE_SHADOW)
        return ground ? lp_shade(under) : 0;
    if(!(p & DRS_SPRITE_COLOR))
        return under;
    return lp_tone_565((uint16_t)(p & ~DRS_SPRITE_COLOR), tone, level);
}

/* A sprite packed and drawn, against its pixels one by one. */
static void check_sprites(void) {
    static uint16_t fast[(W + 2 * EDGE) * H], slow[(W + 2 * EDGE) * H];
    lp_cache_t *cache = calloc(1, sizeof *cache);
    assert(cache != NULL);
    for(int n = 0; n < 600; ++n) {
        cache->pool.limit = n < 300 ? 0 : 4; /* first in the heap, then in the pool */
        const int w = 1 + (int)rnd(n % 50 == 0 ? 1500 : 90);
        const int h = 1 + (int)rnd(n % 10 == 3 ? 100 : 12), tex_w = w + (int)rnd(5);
        const unsigned longest = n % 3 == 0 ? 4 : n % 3 == 1 ? 40 : 1400;
        lp_frame_t f = {.bm = {.w = (uint16_t)w, .h = (uint16_t)h, .tex_w = (uint16_t)tex_w,
                               .tex_h = (uint16_t)h}};
        uint16_t *plain = malloc((size_t)(tex_w * h) * sizeof *plain);
        unsigned opaque = 0, outline = 0;
        assert(plain != NULL &&
               (f.rows = calloc((size_t)(h + (h - 1) / LP_STRIP_ROWS + 1), sizeof *f.rows)) != NULL);
        for(int i = 0, left = 0, kind = 0; i < tex_w * h; ++i) {
            if(left-- <= 0) {
                left = (int)rnd(longest);
                kind = (int)rnd(5);
            }
            plain[i] = kind == 0 ? DRS_SPRITE_CLEAR : kind == 1 ? DRS_SPRITE_SHADOW :
                       kind == 2 ? DRS_SPRITE_OUTLINE : (uint16_t)(rnd(65536) | DRS_SPRITE_COLOR);
            if(i % tex_w < w) {
                opaque += kind > 2;
                outline += kind == 2;
            }
        }
        f.bm.hx = (int16_t)rnd((unsigned)w);
        f.bm.hy = (int16_t)rnd((unsigned)h);
        for(int y = 0; y < h; y += LP_STRIP_ROWS) {
            const int n_rows = h - y < LP_STRIP_ROWS ? h - y : LP_STRIP_ROWS;
            const size_t bytes = (size_t)(tex_w * n_rows) * 2u;
            drs_bitmap_t strip = {.w = (uint16_t)w, .h = (uint16_t)n_rows,
                                  .tex_w = (uint16_t)tex_w, .tex_h = (uint16_t)n_rows,
                                  .pixels = malloc(bytes)};
            assert(strip.pixels != NULL);
            memcpy(strip.pixels, plain + y * tex_w, bytes);
            lp_encode_strip(cache, NULL, &f, (unsigned)y, &strip);
            assert(strip.pixels == NULL);
        }
        assert(f.opaque == opaque && f.outline == outline);
        assert(f.cells <= (uint32_t)(tex_w * h));
        for(int y = 0; y < h; ++y)
            for(int flip = 0; flip < 2; ++flip) {
                lp_cover_t cover = {.f = &f, .flip = flip, .row = -1};
                for(int x = 0; x < w; x += 1 + (int)rnd(3)) {
                    const uint16_t p = plain[y * tex_w + (flip ? w - 1 - x : x)];
                    const uint16_t got = lp_cover_pixel(&cover, x, y);
                    const uint16_t hit = lp_sprite_pixel(&f, flip ? w - 1 - x : x, y);
                    const unsigned green = got & LP_PX_GREEN, touched = hit & LP_PX_GREEN;
                    if(p & DRS_SPRITE_COLOR)
                        assert(got == (p & ~DRS_SPRITE_COLOR) && hit == got);
                    else
                        assert(green == (p == DRS_SPRITE_SHADOW ? LP_PX_SHADOW : LP_PX_CLEAR) &&
                               (touched == LP_PX_CLEAR || touched == LP_PX_SHADOW));
                    if(green == LP_PX_CLEAR)
                        assert(((got & LP_PX_OUTLINE) != 0) == (p == DRS_SPRITE_OUTLINE));
                }
            }
        for(int k = 0; k < 24; ++k) {
            const lp_tone_t tone = (lp_tone_t)(k & 3);
            const unsigned level = 20u + rnd(141);
            const int flip = k >> 2 & 1, ground = k >> 3 & 1;
            const int ox = (int)rnd(W + 2 * (unsigned)w) - w;
            const int oy = k % 5 == 0 ? LP_CLIP_TOP + (int)rnd(6) - 3
                         : k % 5 == 1 ? LP_CLIP_BOTTOM + (int)rnd(6) - 3 : 200;
            for(size_t i = 0; i < sizeof fast / sizeof *fast; ++i)
                fast[i] = slow[i] = (uint16_t)rnd(65536);
            blit_lp_bitmap(fast + EDGE, W + 2 * EDGE, W, ox, oy, &f, ground, tone, level, flip);
            for(int y = 0; y < h; ++y)
                for(int x = 0; x < w; ++x) {
                    const int px = ox + (flip ? f.bm.hx - x : x - f.bm.hx);
                    const int py = oy + y - f.bm.hy;
                    uint16_t *at;
                    if(px < 0 || px >= W || py < LP_CLIP_TOP || py >= LP_CLIP_BOTTOM)
                        continue;
                    at = &slow[py * (W + 2 * EDGE) + EDGE + px];
                    *at = plain_pixel(plain[y * tex_w + x], *at, ground, tone, level);
                }
            assert(memcmp(fast, slow, sizeof fast) == 0);
        }
        free(plain);
        lp_free_sprite(cache, &f);
    }
    assert(cache->pool.count > 0);
    while(cache->pool.count > 0)
        assert(dc_pool_release(&cache->pool, 0));
    free(cache);
}

static void check_floor(void) {
    static const float edges[] = {0.0f, -0.0f, 0.99999994f, -0.99999994f, 1.0f, -1.0f,
                                  -1.0000001f, 8388607.5f, -8388607.5f, 1e9f, -1e9f};
    for(size_t i = 0; i < sizeof edges / sizeof *edges; ++i)
        assert(lp_floor(edges[i]) == (int)floorf(edges[i]));
    for(int i = 0; i < 200000; ++i) {
        const float v = ((float)rnd(1000000) - 500000.0f) / (float)(1u + rnd(4096));
        assert(lp_floor(v) == (int)floorf(v));
    }
}

/* 308A70 around every place of the map, also half out of its rectangle. */
static void check_crosses(void) {
    static uint16_t fast[640 * 448], slow[640 * 448];
    const ps2_scn_map_t map = {.width = 144, .height = 144};
    lp_minimap_geometry_t g;
    assert(lp_minimap_geometry_build(&g, &map) == 0);
    for(int n = 0; n < 4000; ++n) {
        const int radius = (int)rnd(5), fb_w = rnd(3) ? 640 : 560, fb_h = rnd(3) ? 448 : 390;
        const int tx = (int)rnd(144), ty = (int)rnd(144);
        const uint16_t color = (uint16_t)(1 + rnd(65535));
        int px, py;
        lp_native_minimap_project(&g, tx, ty, &px, &py);
        lp_minimap_cross(fast, 640, fb_w, fb_h, &g, tx, ty, radius, color);
        for(int k = -radius; k <= radius; ++k)
            for(int side = -1; side <= 1; side += 2) {
                const int x = px + side * k, y = py + k;
                if(x >= LP_MM_X && x < LP_MM_X + LP_MM_W && x < fb_w &&
                   y >= LP_MM_Y && y < LP_MM_Y + LP_MM_H && y < fb_h)
                    slow[y * 640 + x] = color;
            }
        if(n % 50 == 49)
            assert(memcmp(fast, slow, sizeof fast) == 0);
    }
}

int main(void) {
    check_pool();
    check_order();
    check_sprites();
    check_floor();
    check_crosses();
    puts("live_draw_fast_test: ok");
    return 0;
}
