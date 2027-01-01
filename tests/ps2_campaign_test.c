#include "../src/genie_data.h"
#include "../src/ps2_campaign.h"
#include "../src/ps2_ui.h"
#include "../src/ps2_object.h"
#include "../src/ps2_action.h"
#include "../src/ps2_scenario.h"
#include "../src/ps2_random.h"
#include "../src/ps2_math.h"
#include "../src/ps2_sprite.h"
#include "../src/ps2_spatial.h"
#include "../src/ps2_path.h"
#include "../src/ps2_behavior.h"
#include "../src/ps2_visibility.h"
#include "../src/ps2_sound.h"
#include "../src/ps2_group.h"
#include "../src/ps2_combat.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int file_reader(void *ctx, uint32_t lba, uint32_t count, void *dst) {
    FILE *f = ctx;
    size_t want = (size_t)count * 2048u, got;
    if(fseek(f, (long)lba * 2048L, SEEK_SET) != 0)
        return -1;
    got = fread(dst, 1, want, f);
    if(got == 0 && want != 0)
        return -1;
    memset((uint8_t *)dst + got, 0, want - got);
    return 0;
}

static void check_trigger_save_codec(void) {
    /* 303640 -> 302BE0 -> 301970/300DE0, hand-encoded, not writer output. */
    static const uint8_t fixture[252] = {
        [0] = 0x9a, [1] = 0x99, [2] = 0x99, [3] = 0x99,
        [4] = 0x99, [5] = 0x99, [6] = 0xf9, [7] = 0x3f,
        [8] = 1, [9] = 1, [13] = 3, [17] = 1,
        [18] = 0xff, [19] = 0xff, [20] = 0xff, [21] = 0xff,
        [22] = 1, [23] = 0x12, [24] = 0x34, [25] = 0x56, [26] = 0x78,
        [27] = 7, [31] = 1, [36] = 2, [40] = 'T',
        [42] = 1, [46] = 3, [50] = 23, [70] = 2,
        [146] = 2, [150] = 'M',
        [156] = 0x78, [157] = 0x56, [158] = 0x34, [159] = 0x12,
        [160] = 0xff, [161] = 0xff, [162] = 0xff, [163] = 0xff,
        [168] = 1, [172] = 10, [176] = 16, [208] = 2
    };
    static const size_t truncated[] = {
        0, 8, 12, 17, 31, 34, 41, 46, 54, 145, 150, 155,
        163, 168, 176, 243, 248, 251
    };
    static const size_t bad_counts[] = {9, 31, 36, 42, 50, 70, 146, 152, 168, 176};
    ps2_scn_triggers_t parsed = {0}, compatible = {0};
    ps2_scn_trigger_t *t, *retained;
    uint8_t damaged[sizeof fixture + 4], *encoded = NULL;
    size_t used = 0, encoded_size = 0;
    assert(ps2_scn_triggers_decode(fixture, sizeof fixture, &parsed, &used) == 0);
    assert(used == sizeof fixture && parsed.version == 1.6);
    assert(parsed.count == 1 && parsed.f04 == 1 && parsed.order[0] == 0);
    t = &parsed.triggers[0];
    assert(t->enabled == 3 && t->looping == 1 && t->f05 == 1);
    assert(t->f10 == -1 && t->f08 == 0x78563412 && t->f38 == 7);
    assert(t->description != NULL && t->description[0] == '\0');
    assert(strcmp(t->name, "T") == 0);
    assert(t->effect_count == 1 && t->effects[0].index == 0);
    assert(t->effects[0].type == 3 && t->effects[0].param[4] == 2);
    assert(strcmp(t->effects[0].text, "M") == 0 && t->effects[0].sound == NULL);
    assert(t->effects[0].selected[0] == 0x12345678 && t->effects[0].selected[1] == -1);
    assert(t->condition_count == 1 && t->conditions[0].type == 10);
    assert(t->conditions[0].index == 0 && t->conditions[0].param[7] == 2);
    assert(ps2_scn_triggers_encode(&parsed, &encoded, &encoded_size) == 0);
    assert(encoded_size == sizeof fixture && memcmp(encoded, fixture, sizeof fixture) == 0);
    retained = parsed.triggers;
    for(size_t i = 0; i < sizeof truncated / sizeof truncated[0]; ++i) {
        used = 12345;
        assert(ps2_scn_triggers_decode(fixture, truncated[i], &parsed, &used) == -1);
        assert(parsed.triggers == retained && used == 12345);
        assert(strcmp(parsed.triggers[0].effects[0].text, "M") == 0);
    }
    for(size_t i = 0; i < sizeof bad_counts / sizeof bad_counts[0]; ++i) {
        memcpy(damaged, fixture, sizeof fixture);
        damaged[bad_counts[i]] = 0xff;
        damaged[bad_counts[i] + 1] = 0xff;
        damaged[bad_counts[i] + 2] = 0xff;
        damaged[bad_counts[i] + 3] = 0x7f;
        assert(ps2_scn_triggers_decode(damaged, sizeof fixture, &parsed, &used) == -1);
        assert(parsed.triggers == retained);
        memset(damaged + bad_counts[i], 0xff, 4);
        /* Negative selected counts denote implicit targets, not a byte count. */
        if(bad_counts[i] != 70) {
            assert(ps2_scn_triggers_decode(damaged, sizeof fixture, &parsed, &used) == -1);
            assert(parsed.triggers == retained);
        }
    }
    for(size_t i = 0; i < 5; ++i) {
        static const size_t bad_byte[] = {35, 41, 151, 164, 244};
        memcpy(damaged, fixture, sizeof fixture);
        damaged[bad_byte[i]] = 1;
        assert(ps2_scn_triggers_decode(damaged, sizeof fixture, &parsed, &used) == -1);
        assert(parsed.triggers == retained);
    }
    {
        uint8_t *unchanged = encoded;
        size_t unchanged_size = encoded_size;
        int32_t *selected = t->effects[0].selected;
        t->effects[0].selected = NULL;
        assert(ps2_scn_triggers_encode(&parsed, &encoded, &encoded_size) == -1);
        assert(encoded == unchanged && encoded_size == unchanged_size);
        t->effects[0].selected = selected;
    }
    /* Reader retains original compatibility with extra/missing parameters. */
    memcpy(damaged, fixture, 146);
    damaged[50] = 24;
    memset(damaged + 146, 0xab, 4);
    memcpy(damaged + 150, fixture + 146, sizeof fixture - 146);
    assert(ps2_scn_triggers_decode(damaged, sizeof damaged, &compatible, &used) == 0);
    assert(used == sizeof damaged && compatible.triggers[0].effects[0].param[4] == 2);
    free(encoded);
    assert(ps2_scn_triggers_encode(&compatible, &encoded, &encoded_size) == 0);
    assert(encoded_size == sizeof fixture && memcmp(encoded, fixture, sizeof fixture) == 0);
    {
        const uint8_t short_params[63] = {
            [9] = 1, [13] = 1, [43] = 1, [47] = 10
        };
        assert(ps2_scn_triggers_decode(short_params, sizeof short_params, &compatible, &used) == 0);
        assert(compatible.triggers[0].conditions[0].type == 10);
        for(int i = 0; i < PS2_SCN_COND_PARAMS; ++i)
            assert(compatible.triggers[0].conditions[0].param[i] == -1);
    }
    {
        ps2_scn_trigger_t empty[2] = {{0}, {0}};
        int32_t order[2] = {0, 1};
        ps2_scn_triggers_t two = {.count = 2, .triggers = empty, .order = order};
        free(encoded);
        assert(ps2_scn_triggers_encode(&two, &encoded, &encoded_size) == 0);
        memset(encoded + encoded_size - 4, 0, 4);
        assert(ps2_scn_triggers_decode(encoded, encoded_size, &parsed, &used) == -1);
        assert(parsed.triggers == retained);
    }
    free(encoded);
    ps2_scn_triggers_release(&parsed);
    ps2_scn_triggers_release(&compatible);
}

static void check_memfiles(void) {
    static const uint8_t data[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    uint8_t out[8];
    int a = ps2_func_219FB0(data, sizeof(data), 0, 3);
    int b = ps2_func_219FB0(data, 4, 0, 0);
    assert(a == 0 && b == 1);
    assert(ps2_func_219FB0(data, 4, 0, 0) == -1);
    assert(ps2_func_21A100(b, out, 5) == -1);
    assert(ps2_func_21A100(b, out, 4) == 4 && out[3] == 4);
    assert(ps2_func_21A100(b, out, 1) == -1);
    assert(ps2_func_21A4E0(a) == 3);
    assert(ps2_func_226BF0(a) == a);
    assert(ps2_func_219FB0(data, 8, 0, 0) == 0);
    ps2_func_21A0F0(0);
    ps2_func_21A0F0(1);
}

static void check_record_rules(void) {
    ps2_campaign_info_t info;
    ps2_campaign_record_t rec;
    memset(&info, 0, sizeof(info));
    strcpy(info.name, "cam1");
    info.count = 3;

    ps2_func_342820(&rec);
    assert(rec.name[0] == '\0' && rec.info == NULL && ps2_func_342D20(&rec) == -1);
    ps2_func_342900(&rec, &info);
    assert(strcmp(rec.name, "cam1") == 0 && rec.count == 3 && rec.status[0] == 2);
    /* Locked scenarios refuse selection unless forced. */
    assert(ps2_func_342AB0(&rec, 1, 0) == 0 && rec.current == 0);
    assert(ps2_func_342AB0(&rec, 2, 1) == 1 && rec.current == 2);
    assert(ps2_func_342AB0(&rec, 3, 1) == 0);
    rec.current = 0;
    ps2_func_342C30(&rec);
    assert(rec.status[0] == 1 && rec.unlocked == 1 && rec.status[1] == 2);
    assert(ps2_func_342CD0(&rec, 0) == 1 && ps2_func_342CD0(&rec, 1) == 0);
    /* Selection is clamped to the unlocked scenario. */
    assert(ps2_func_342AB0(&rec, 1, 0) == 1 && rec.current == 1);
    ps2_func_342C30(&rec);
    rec.current = 2;
    ps2_func_342C30(&rec);
    assert(rec.unlocked == 2 && rec.status[2] == 1);
    /* Relink clamps against a shorter campaign. */
    info.count = 2;
    ps2_func_3429E0(&rec, &info, 1);
    assert(rec.info == &info && rec.unlocked == 1 && rec.current == 1);
    strcpy(rec.name, "other");
    ps2_func_3429E0(&rec, &info, 1);
    assert(rec.info == NULL);
}

static void check_numeric_conversions(void) {
    static const struct {
        uint32_t bits;
        int32_t signed_word;
        uint32_t unsigned_word;
    } cases[] = {
        {0x00000001, 0, 0}, {0x80000000, 0, 0},
        {0x3FE00000, 1, 1}, {0xBFE00000, -1, 0},
        {0x4F000000, INT32_MAX, 0x80000000}, {0xCF000000, INT32_MIN, 0},
        {0x4F800000, INT32_MAX, UINT32_MAX},
        {0x7F800000, INT32_MAX, UINT32_MAX}, {0xFF800000, INT32_MIN, 0},
        {0x7FC00001, 0, 0}
    };
    for(unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        float value;
        memcpy(&value, &cases[i].bits, sizeof(value));
        assert(ps2_func_123350(value) == cases[i].signed_word);
        assert(ps2_func_1233E0(value) == cases[i].unsigned_word);
    }
}

static void check_rectangle_clipping(void) {
    int32_t word[] = {7, 9, 3, 8};
    int32_t alias[] = {8, -3, 2};
    int16_t half[] = {INT16_MIN, INT16_MAX, INT16_MAX, INT16_MIN};
    assert(ps2_func_314DC0(&word[0], &word[1], &word[2], &word[3],
                           0, 0, 2, 2) == 0);
    assert(word[0] == 3 && word[1] == 8 && word[2] == 7 && word[3] == 9);
    assert(ps2_func_314DC0(&alias[0], &alias[1], &alias[1], &alias[2],
                           0, 0, 5, 5) == 1);
    assert(alias[0] == 0 && alias[1] == 2 && alias[2] == 5);
    assert(ps2_func_314EA0(&half[0], &half[1], &half[2], &half[3],
                           -7, -8, 9, 10) == 1);
    assert(half[0] == -7 && half[1] == -8 && half[2] == 9 && half[3] == 10);
    assert(ps2_func_314DC0(NULL, &word[1], &word[2], &word[3],
                           0, 0, 2, 2) == -1);
}

static void check_map_dirty(void) {
    ps2_scn_tile_t tiles[12], expected[12];
    ps2_scn_map_t map = {4, 3, tiles};
    memset(tiles, 0x31, sizeof(tiles));
    memcpy(expected, tiles, sizeof(tiles));
    for(int y = 1; y < 3; ++y) {
        for(int x = 0; x < 3; ++x) {
            expected[y * 4 + x].f07 = 0xCC;
            expected[y * 4 + x].f0A = 1;
        }
    }
    assert(ps2_func_1C9E00(&map, 2, 1, -1, 20, 0x101) == 1);
    assert(memcmp(tiles, expected, sizeof(tiles)) == 0);
    assert(ps2_func_1C9E00(&map, -8, -1, -2, 99, 0) == 1);
    assert(memcmp(tiles, expected, sizeof(tiles)) == 0);
    for(int i = 0; i < 12; ++i) {
        expected[i].f07 = 0xCC;
        expected[i].f0A = 0;
    }
    assert(ps2_func_1C9E00(&map, INT32_MIN, INT32_MAX, INT32_MAX, INT32_MIN, 0x100) == 1);
    assert(memcmp(tiles, expected, sizeof(tiles)) == 0);
    for(int i = 0; i < 12; ++i) {
        expected[i].f07 = expected[i].f09 = expected[i].f0A = 0;
        expected[i].f08 = expected[i].f0E = 255;
    }
    assert(ps2_func_1C9F00(&map) == 1);
    assert(memcmp(tiles, expected, sizeof(tiles)) == 0);
    map.tiles = NULL;
    assert(ps2_func_1C9E00(&map, 0, 0, 0, 0, 0) == -1);
    assert(ps2_func_1C9F00(&map) == -1);
}

static void check_object_dirty(void) {
    ps2_scn_tile_t tiles[25], expected[25];
    ps2_scn_map_t map = {5, 5, tiles};
    ps2_object_registry_t *registry = calloc(1, sizeof(*registry));
    ps2_object_player_t player = {.registry = registry};
    ps2_object_master_t master = {.size_x = 0.5f, .size_y = 0.75f, .size_z = 1.75f};
    ps2_object_t object = {.master = &master, .owner = &player, .pool_type = 20,
                           .flags = 0x800, .x = 2.25f, .y = 3.5f, .z = 200.0f};
    float height = 99.0f;
    assert(registry != NULL);
    registry->map = &map;
    assert(ps2_func_3675D0(NULL, &height) == -1 && height == 99.0f);
    assert(ps2_func_3675D0(&object, &height) == 1 && height == 1.75f);
    for(int building = 0; building < 2; ++building) {
        object.pool_type = building ? 80 : 20;
        assert(ps2_func_3675D0(&object, &height) == 1);
        assert(height == (building ? 0.0f : 1.75f));
        memset(tiles, 0x31, sizeof(tiles));
        memcpy(expected, tiles, sizeof(tiles));
        for(int y = building; y < 5; ++y) {
            for(int x = 0; x < 3; ++x) {
                expected[y * 5 + x].f07 = 0xCC;
                expected[y * 5 + x].f0A = 0;
            }
        }
        assert(ps2_func_26A460(&object) == 1);
        assert(memcmp(tiles, expected, sizeof(tiles)) == 0);
    }
    object.pool_type = 20;
    object.x = -2147483648.0f;
    memset(tiles, 0x31, sizeof(tiles));
    memcpy(expected, tiles, sizeof(tiles));
    for(int i = 0; i < 25; ++i) {
        expected[i].f07 = 0xCC;
        expected[i].f0A = 0;
    }
    assert(ps2_func_26A460(&object) == 1);
    assert(memcmp(tiles, expected, sizeof(tiles)) == 0);
    object.master = NULL;
    assert(ps2_func_3675D0(&object, &height) == 1 && height == 0.0f);
    assert(ps2_func_26A460(&object) == -1);
    object.master = &master;
    registry->map = NULL;
    assert(ps2_func_26A460(&object) == -1);
    assert(memcmp(tiles, expected, sizeof(tiles)) == 0);
    free(registry);
}

typedef struct {
    uint32_t *tiles;
    uint32_t expected[6];
    int32_t bounds[4];
    int calls, result;
} obstruction_observer_t;

static int obstruction_changed(void *context, int32_t x0, int32_t y0,
                                 int32_t x1, int32_t y1) {
    obstruction_observer_t *observer = context;
    int32_t bounds[4] = {x0, y0, x1, y1};
    assert(memcmp(bounds, observer->bounds, sizeof(bounds)) == 0);
    assert(memcmp(observer->tiles, observer->expected, sizeof(observer->expected)) == 0);
    ++observer->calls;
    return observer->result;
}

static void check_obstruction_grid(void) {
    uint32_t tiles[6] = {0x12345600, 0xAABBCC01, 0x0F1E2D02,
                         0xFF00FF03, 0xFFFFFFFF, 0x11223305};
    uint32_t before[6];
    obstruction_observer_t observer = {.tiles = tiles, .bounds = {1, 0, 2, 1}};
    ps2_obstruction_grid_t grid = {3, 2, tiles, 6, NULL, NULL};
    memcpy(observer.expected, tiles, sizeof(tiles));
    observer.expected[1] = UINT32_C(0xFFFFC501);
    observer.expected[2] = UINT32_C(0xFFFFC502);
    observer.expected[4] = UINT32_C(0xFFFFC5FF);
    observer.expected[5] = UINT32_C(0xFFFFC505);
    assert(ps2_func_1EE700(&grid, obstruction_changed, &observer) == 1);
    assert(ps2_func_1EE5A0(&grid, 1, 0, 2, 1, 5, -1) == 1 && observer.calls == 1);
    for(int i = 0; i < 6; ++i)
        observer.expected[i] = (i == 0 || i == 3) ? tiles[i] : (tiles[i] & 255) | 0x24500u;
    assert(ps2_func_1EE5A0(&grid, 1, 0, 2, 1, 0x105, 2) == 1 && observer.calls == 2);
    for(int i = 0; i < 6; ++i)
        observer.expected[i] &= 255;
    observer.bounds[0] = 0;
    observer.result = -1;
    assert(ps2_func_1EE660(&grid, 0, 0, 2, 1) == -1 && observer.calls == 3);
    assert(memcmp(tiles, observer.expected, sizeof(tiles)) == 0);
    observer.result = 1;
    observer.bounds[0] = INT32_MAX;
    observer.bounds[1] = INT32_MIN;
    observer.bounds[2] = INT32_MIN;
    observer.bounds[3] = INT32_MIN + 1;
    grid.tiles = NULL;
    assert(ps2_func_1EE660(&grid, INT32_MAX, INT32_MIN, INT32_MIN, INT32_MIN + 1) == 1);
    assert(observer.calls == 4);
    assert(ps2_func_1EE660(&grid, INT32_MAX, INT32_MIN, INT32_MIN, INT32_MAX) == -1);
    assert(observer.calls == 4);
    grid.tiles = tiles;
    memcpy(before, tiles, sizeof(tiles));
    assert(ps2_func_1EE5A0(&grid, -1, 0, 1, 1, 5, 1) == -1 && observer.calls == 4);
    grid.tile_count = 5;
    assert(ps2_func_1EE660(&grid, 0, 0, 0, 0) == -1 && observer.calls == 4);
    assert(memcmp(tiles, before, sizeof(tiles)) == 0);
    grid.tile_count = 6;
    assert(ps2_func_1EE700(&grid, NULL, &observer) == 1);
    assert(grid.context == &observer);
    assert(ps2_func_1EE5A0(&grid, 0, 0, 0, 0, 0x10005, 0x10000) == 1);
    assert(tiles[0] == UINT32_C(0x4500) && observer.calls == 4);
    assert(ps2_func_1EE700(NULL, NULL, NULL) == -1);
}

static void check_obstruction_pool(void) {
    ps2_obstruction_pool_t *pool = ps2_obstruction_pool_create(2, 1);
    ps2_obstruction_record_t *a, *b, *c;
    ps2_obstruction_record_t foreign = {0};
    ps2_object_t object = {0};
    assert(pool != NULL);
    a = ps2_func_1F2320(pool);
    b = ps2_func_1F2320(pool);
    assert(a != NULL && b != NULL && a != b);
    a->object = &object;
    a->geometry[7] = 3.5f;
    b->kind = 5;
    b->directions[3] = 7;
    assert(ps2_func_1F24A0(pool, a) == 1);
    assert(ps2_func_1F24A0(pool, b) == 1);
    assert(ps2_func_1F2320(pool) == b && b->next == a);
    assert(b->kind == 5 && b->directions[3] == 7);
    assert(ps2_func_1F2320(pool) == a);
    assert(a->object == &object && a->geometry[7] == 3.5f);
    /* A new block leaves the records in use as they were. */
    c = ps2_func_1F2320(pool);
    assert(c != NULL && c != a && c != b && pool->blocks[0] != pool->blocks[1]);
    assert(a->object == &object && a->geometry[7] == 3.5f);
    assert(b->kind == 5 && b->directions[3] == 7);
    assert(ps2_func_1F24A0(pool, c) == 1 && ps2_func_1F2320(pool) == c);
    assert(ps2_func_1F24A0(pool, &foreign) == -1);
    ps2_obstruction_pool_release(pool);
    assert(ps2_obstruction_pool_create(0, 1) == NULL);
    assert(ps2_obstruction_pool_create(1, 20001) == NULL);
}

typedef struct {
    ps2_object_t *object;
    ps2_obstruction_record_t *record;
    uint32_t *tile;
    int calls;
} obstruction_record_observer_t;

static int obstruction_record_changed(void *context, int32_t x0, int32_t y0,
                                        int32_t x1, int32_t y1) {
    obstruction_record_observer_t *observer = context;
    assert(x0 == 1 && y0 == 1 && x1 == 1 && y1 == 1);
    assert(*observer->tile == UINT32_C(0x0002C511));
    assert(observer->object->obstruction == observer->record && observer->record->kind == 4);
    observer->object->obstruction = NULL;
    ++observer->calls;
    return 1;
}

static void check_object_obstruction(void) {
    uint32_t words[256] = {0};
    ps2_obstruction_grid_t grid = {16, 16, words, 256, NULL, NULL};
    ps2_obstruction_pool_t *pool = ps2_obstruction_pool_create(256, 8);
    ps2_obstruction_view_t *view = ps2_obstruction_view_create(&grid, pool);
    ps2_object_master_t master = {.size_x = 0.5f, .size_y = 0.5f,
                                   .obstruction_kind = 3, .obstruction_category = 1};
    ps2_object_player_t owner = {.number = 0x10002};
    ps2_object_t a = {.master = &master, .id = -3, .x = 2.0f, .y = 2.0f};
    ps2_object_t b = {.master = &master, .id = 7, .x = 2.0f, .y = 2.0f};
    ps2_obstruction_record_t *record;
    ps2_obstruction_record_t before;
    obstruction_record_observer_t observer;
    int32_t old_cell, slot, count;
    assert(view != NULL);
    assert(ps2_func_1EDA80(view, &a) == 1 && ps2_func_1EDA80(view, &b) == 1);
    record = a.obstruction;
    old_cell = record->cell;
    assert(record->id == -3 && record->object == &a);
    assert(record->shape == 2 && b.obstruction->slot == 1);
    a.x = 10.0f;
    assert(ps2_func_1EDA80(view, &a) == 1);
    assert(record->cell != old_cell && view->cells[old_cell].count == 1);
    assert(view->cells[old_cell].records[0] == b.obstruction && b.obstruction->slot == 0);
    slot = record->slot;
    count = view->cells[record->cell].count;
    record->directions[0] = 9;
    a.x = 10.25f;
    assert(ps2_func_1EDA80(view, &a) == 1 && record->slot == slot);
    assert(view->cells[record->cell].count == count && record->directions[0] == 9);
    master.obstruction_kind = 5;
    assert(ps2_func_1EDA80(view, &a) == 1 && record->directions[0] == 4);
    assert(record->geometry[0] == 10.25f && record->geometry[2] == 0.5f);
    assert(record->geometry[3] == 0.25f && record->geometry[4] == 9.75f);
    memcpy(&before, record, sizeof(before));
    master.obstruction_kind = 4;
    a.x = 18.0f;
    assert(ps2_func_1EDA80(view, &a) == 0 && record->kind == 4);
    assert(memcmp(record->geometry, before.geometry, sizeof(before.geometry)) == 0);
    assert(memcmp(record->directions, before.directions, sizeof(before.directions)) == 0);
    memcpy(&before, record, sizeof(before));
    master.obstruction_kind = 1;
    master.obstruction_category = 5;
    a.owner = &owner;
    a.x = 2.0f;
    words[17] = UINT32_C(0xAABBCC11);
    assert(ps2_func_1EDA80(view, &a) == 1 && words[17] == UINT32_C(0x0002C511));
    assert(memcmp(record, &before, sizeof(before)) == 0);
    master.obstruction_kind = 2;
    observer = (obstruction_record_observer_t){&a, record, &words[17], 0};
    assert(ps2_func_1EE700(&grid, obstruction_record_changed, &observer) == 1);
    assert(ps2_func_1EDA80(view, &a) == 1 && observer.calls == 1);
    assert(a.obstruction == NULL && record->kind == 2 && record->shape == 3);
    assert(record->directions[0] == 0 && record->geometry[0] == 1.5f);
    assert(ps2_func_1EDA80(view, &b) == -1 && observer.calls == 1);
    master.obstruction_category = 0;
    assert(ps2_func_1EDA80(NULL, &b) == 0);
    ps2_obstruction_view_release(view);
    ps2_obstruction_pool_release(pool);

    pool = ps2_obstruction_pool_create(256, 1);
    view = ps2_obstruction_view_create(&grid, pool);
    assert(view != NULL);
    assert(ps2_func_1EE700(&grid, NULL, NULL) == 1);
    master.obstruction_kind = 3;
    master.obstruction_category = 1;
    {
        ps2_object_t objects[195] = {{0}};
        for(int i = 0; i < 195; ++i) {
            objects[i].master = &master;
            objects[i].x = i == 194 ? 10.0f : 2.0f;
            objects[i].y = 2.0f;
            assert(ps2_func_1EDA80(view, &objects[i]) == 1);
        }
        old_cell = objects[0].obstruction->cell;
        assert(view->cells[old_cell].count == 194 && view->cells[old_cell].capacity == 256);
        assert(objects[194].obstruction->cell == old_cell + 1);
        /* The original's 193rd record spilled into the next cell's slice; each
         * native cell owns its list, so neither cell is damaged. */
        assert(view->cells[old_cell + 1].count == 1 &&
               view->cells[old_cell + 1].records[0] == objects[194].obstruction);
        for(int i = 0; i < 194; ++i)
            assert(view->cells[old_cell].records[i] == objects[i].obstruction);
        objects[0].x = 18.0f;
        assert(ps2_func_1EDA80(view, &objects[0]) == 1);
        assert(view->cells[old_cell].count == 193 &&
               view->cells[old_cell].records[0] == objects[193].obstruction &&
               objects[193].obstruction->slot == 0);
    }
    ps2_obstruction_view_release(view);
    ps2_obstruction_pool_release(pool);
}

static int obstruction_removal_changed(void *context, int32_t x0, int32_t y0,
                                         int32_t x1, int32_t y1) {
    obstruction_record_observer_t *observer = context;
    assert(x0 == 1 && y0 == 1 && x1 == 1 && y1 == 1);
    assert(*observer->tile == 0x11);
    assert(observer->object->obstruction == observer->record && observer->record->kind == 3);
    observer->object->obstruction = NULL;
    ++observer->calls;
    return 1;
}

static void check_obstruction_removal(void) {
    uint32_t words[256] = {0};
    ps2_obstruction_grid_t grid = {16, 16, words, 256, NULL, NULL};
    ps2_obstruction_pool_t *pool = ps2_obstruction_pool_create(8, 8);
    ps2_obstruction_view_t *view = ps2_obstruction_view_create(&grid, pool);
    ps2_object_master_t master = {.size_x = 0.5f, .size_y = 0.5f,
                                   .obstruction_kind = 3, .obstruction_category = 1};
    ps2_object_t a = {.master = &master, .id = -3, .x = 2.0f, .y = 2.0f};
    ps2_object_t b = {.master = &master, .id = 7, .x = 2.0f, .y = 2.0f};
    ps2_object_t c = {.master = &master, .id = 9, .x = 2.0f, .y = 2.0f};
    ps2_obstruction_record_t *record;
    ps2_obstruction_record_t before;
    obstruction_record_observer_t observer;
    int32_t cell, available;
    assert(view != NULL);
    assert(ps2_func_1EDA80(view, &a) == 1);
    assert(ps2_func_1EDA80(view, &b) == 1);
    assert(ps2_func_1EDA80(view, &c) == 1);
    record = a.obstruction;
    cell = record->cell;
    record->f07 = 0xED;
    record->geometry[7] = 3.5f;
    view->special_count = INT32_MIN;
    memcpy(&before, record, sizeof(before));
    assert(ps2_func_1EE780(view, record) == 1);
    assert(a.obstruction == record && memcmp(record, &before, sizeof(before)) == 0);
    assert(view->special_count == INT32_MAX && view->cells[cell].count == 2);
    assert(view->cells[cell].records[0] == c.obstruction && c.obstruction->slot == 0);
    assert(view->cells[cell].records[2] == c.obstruction && pool->free_head == record);
    a.obstruction = NULL;
    a.x = 10.0f;
    assert(ps2_func_1EDA80(view, &a) == 1 && a.obstruction == record);
    assert(record->f07 == 0 && record->active == 1 && record->geometry[7] == 3.5f);
    master.obstruction_kind = 2;
    master.obstruction_category = 0;
    a.x = 2.0f;
    words[17] = UINT32_C(0xAABBCC11);
    assert(ps2_func_1EDF20(view, &a) == 1 && a.obstruction == NULL);
    assert(words[17] == 0x11 && pool->free_head == record);
    master.obstruction_kind = 1;
    words[17] = UINT32_C(0xDDEEFF11);
    available = pool->available;
    assert(ps2_func_1EDF20(view, &b) == 1 && b.obstruction != NULL);
    assert(words[17] == 0x11 && pool->available == available);
    master.obstruction_kind = 2;
    record = b.obstruction;
    observer = (obstruction_record_observer_t){&b, record, &words[17], 0};
    assert(ps2_func_1EE700(&grid, obstruction_removal_changed, &observer) == 1);
    assert(ps2_func_1EDF20(view, &b) == 0 && observer.calls == 1);
    assert(b.obstruction == NULL && pool->available == available && view->cells[cell].count == 2);
    master.obstruction_kind = 3;
    assert(ps2_func_1EDF20(NULL, &b) == 0);
    b.obstruction = record;
    master.obstruction_kind = 0;
    assert(ps2_func_1EDF20(NULL, &b) == 0 && b.obstruction == record);
    master.obstruction_kind = 3;
    assert(ps2_func_1EE700(&grid, NULL, NULL) == 1);
    assert(ps2_func_1EDF20(view, &b) == 1 && b.obstruction == NULL);
    assert(pool->free_head == record && view->cells[cell].count == 1);
    record = c.obstruction;
    record->slot = 1;
    available = pool->available;
    assert(ps2_func_1EDF20(view, &c) == -1 && c.obstruction == record);
    assert(view->cells[cell].count == 1 && pool->available == available);
    record->slot = 0;
    pool->available = pool->total;
    assert(ps2_func_1EDF20(view, &c) == -1 && c.obstruction == record);
    assert(view->cells[cell].count == 0 && pool->free_head != NULL);
    assert(pool->free_head->object == &b);
    assert(ps2_func_1EE780(NULL, NULL) == 1);
    assert(ps2_func_1EDF20(NULL, NULL) == -1);
    ps2_obstruction_view_release(view);
    ps2_obstruction_pool_release(pool);
}

static void check_obstruction_chain_removal(void) {
    uint32_t words[256] = {0};
    ps2_obstruction_grid_t grid = {16, 16, words, 256, NULL, NULL};
    ps2_obstruction_pool_t *pool = ps2_obstruction_pool_create(8, 8);
    ps2_obstruction_view_t *view = ps2_obstruction_view_create(&grid, pool);
    ps2_object_master_t master = {.size_x = 0.5f, .size_y = 0.5f,
                                   .obstruction_kind = 3, .obstruction_category = 1};
    ps2_object_t objects[3] = {{.master = &master, .x = 2, .y = 2},
                              {.master = &master, .x = 2, .y = 2},
                              {.master = &master, .x = 2, .y = 2}};
    ps2_object_t owner = {0};
    ps2_obstruction_record_t *records[3];
    int32_t cell;
    assert(view != NULL);
    assert(ps2_func_1EE720(NULL, &owner) == 1);
    for(unsigned i = 0; i < 3; ++i) {
        assert(ps2_func_1EDA80(view, &objects[i]) == 1);
        records[i] = objects[i].obstruction;
        if(i > 0)
            records[i - 1]->next = records[i];
    }
    records[2]->next = NULL;
    cell = records[0]->cell;
    records[1]->f07 = 0xED;
    view->special_count = 1;
    owner.f54 = records[0];
    owner.obstruction = records[0];
    assert(ps2_func_1EE720(view, &owner) == 1 && owner.f54 == NULL);
    assert(owner.obstruction == records[0] && view->cells[cell].count == 0 &&
           view->special_count == 0 && pool->available == pool->total);
    assert(pool->free_head == records[2] && records[2]->next == records[1] &&
           records[1]->next == records[0] && records[0]->next == NULL);
    for(unsigned i = 0; i < 3; ++i)
        assert(objects[i].obstruction == records[i]);
    for(unsigned i = 0; i < 2; ++i) {
        objects[i].obstruction = NULL;
        assert(ps2_func_1EDA80(view, &objects[i]) == 1);
        records[i] = objects[i].obstruction;
    }
    records[0]->next = records[1];
    records[1]->next = NULL;
    cell = records[1]->cell;
    records[1]->cell = INT32_MAX;
    owner.f54 = records[0];
    assert(ps2_func_1EE720(view, &owner) == -1 && owner.f54 == records[0] &&
           pool->free_head == records[0] && pool->available == pool->total - 1 &&
           view->cells[cell].count == 1);
    records[1]->cell = cell;
    assert(ps2_func_1EE780(view, records[1]) == 1);

    words[50] = UINT32_C(0xAABBCC05);
    view->temporary_count = INT32_MAX;
    pool->free_head->geometry[7] = 17.0f;
    assert(ps2_func_1EE130(view, 2, 3) == 1 &&
           words[50] == UINT32_C(0xAABBCC85) && view->temporary_count == INT32_MIN);
    records[0] = view->temporary_head;
    assert((uint32_t)records[0]->id == UINT32_C(0xFC000203) &&
           records[0]->kind == 3 && records[0]->shape == 2 && records[0]->object == NULL);
    assert(records[0]->geometry[0] == 2.0f && records[0]->geometry[1] == 3.0f &&
           records[0]->geometry[2] == 3.0f && records[0]->geometry[3] == 4.0f &&
           records[0]->geometry[7] == 17.0f);
    assert(ps2_func_1EE070(view) == 1 && words[50] == UINT32_C(0xAABBCC05) &&
           view->temporary_head == NULL && view->temporary_count == INT32_MAX &&
           pool->available == pool->total);
    view->temporary_count = 0;
    words[0] = 1;
    words[1] = 0x80;
    words[16] = 4;
    words[17] = 0;
    assert(ps2_func_1EE8F0(view, 1, 0.5f) == 1);
    assert(ps2_func_1EE350(view, 0x101, 1.25f, 1.25f, -0.25f, -0.25f) == 1 &&
           view->temporary_count == 2 && words[16] == 0x84 && words[17] == 0x80 &&
           words[0] == 1 && words[1] == 0x80);
    assert(ps2_func_1EE070(view) == 1 && view->temporary_count == 0 &&
           words[16] == 4 && words[17] == 0);
    assert(ps2_func_1EE8F0(view, 0, 0.0f) == 1);
    grid.tiles = NULL;
    assert(ps2_func_1EE350(view, 0, 20.0f, 20.0f, 21.0f, 21.0f) == 1);
    grid.tiles = words;
    view->pool = NULL;
    assert(ps2_func_1EE130(view, 2, 3) == -1 && words[50] == UINT32_C(0xAABBCC85) &&
           view->temporary_count == 0 && view->temporary_head == NULL);
    view->pool = pool;
    ps2_obstruction_view_release(view);
    ps2_obstruction_pool_release(pool);
}

static void check_object_audio(void) {
    ps2_object_registry_t registry;
    ps2_scn_tile_t tiles[16] = {{0}};
    uint32_t words[16] = {0};
    ps2_scn_map_t map = {4, 4, tiles};
    ps2_visibility_t visibility;
    ps2_object_player_t camera = {.registry = &registry, .number = 1,
                                   .fog_explored_mask = 2, .fog_visible_mask = 1};
    ps2_object_player_t owner = {.registry = &registry};
    ps2_object_player_t *players[2] = {&owner, &camera};
    ps2_object_t object = {.owner = &owner, .x = 1.0f, .y = 1.0f};
    ps2_object_audio_view_t view = {.world_fA4 = 1.0f, .viewport_height = 2000,
                                    .camera_x = 1.0f, .camera_y = 1.0f};
    int32_t pan = 23, attenuation = 45;
    ps2_object_registry_init(&registry);
    registry.map = &map;
    registry.visibility_tiles = words;
    assert(ps2_func_26A700(&object, &view, &pan, &attenuation) == 0);
    assert(pan == 23 && attenuation == 45);
    view.game_world = &registry;
    registry.current_player = 1;
    registry.player_count = 2;
    registry.players = players;
    assert(ps2_func_26A700(&object, &view, &pan, &attenuation) == 0);
    assert(pan == 23 && attenuation == 45);
    registry.players = NULL;
    assert(ps2_func_26A700(&object, &view, &pan, &attenuation) == -1);
    assert(pan == 23 && attenuation == 45);
    registry.players = players;
    assert(ps2_func_1374E0(&visibility, &map, &camera) == 1);
    camera.visibility = &visibility;
    words[5] = 1;
    object.screen_y = 2666;
    assert(ps2_func_26A700(&object, &view, &pan, &attenuation) == 1);
    assert(pan == 0 && attenuation == -4998);
    object.screen_y = 2667;
    assert(ps2_func_26A700(&object, &view, &pan, &attenuation) == 0);
    assert(pan == 0 && attenuation == -5001);
    assert(ps2_func_26A700(&object, &view, &pan, &pan) == 1 && pan == -1000);
    object.screen_y = 0;
    view.camera_x = view.camera_y = -499.5f;
    assert(ps2_func_26A700(&object, &view, &pan, &attenuation) == 1);
    assert(pan == 1000 && attenuation == -6);
    view.camera_x = view.camera_y = 1.0f;
    words[5] = 2;
    view.map_f8ECE = 1;
    assert(ps2_func_26A700(&object, &view, &pan, &attenuation) == 0);
    assert(pan == 0 && attenuation == -5000);
    view.map_f8ECE = 0;
    assert(ps2_func_26A700(&object, &view, &pan, &attenuation) == 1);
    words[5] = 0;
    assert(ps2_func_26A700(&object, &view, &pan, &attenuation) == 0);
    view.map_f8ECD = 1;
    assert(ps2_func_26A700(&object, &view, &pan, &attenuation) == 1);
    view.viewport_height = 0;
    pan = 23;
    attenuation = 45;
    assert(ps2_func_26A700(&object, &view, &pan, &attenuation) == -1);
    assert(pan == 23 && attenuation == 45);
    object.x = -1.0f;
    object.owner = NULL;
    assert(ps2_func_26A700(&object, &view, &pan, &attenuation) == 0);
    assert(pan == 0 && attenuation == -5000);
}

static void check_terrain_table_data(void) {
    uint8_t raw[801] = {0};
    genie_terrain_tables_t *parsed = malloc(sizeof(*parsed));
    ps2_object_terrain_tables_t *tables;
    uint32_t word;
    size_t used = 991;
    assert(parsed != NULL);
    raw[12] = 1;
    raw[160] = 1; raw[162] = 0x80; raw[163] = 0x7F;
    memset(raw + 288, 0xFF, 4);
    raw[295] = 0x80;
    tables = ps2_object_terrain_tables_load(raw, 800);
    assert(tables != NULL && tables->costs[0] == NULL && tables->effects[0].records == NULL);
    assert(tables->costs[3] == tables->data.costs[3] &&
           tables->effects[3].records == tables->data.effects[3]);
    memcpy(&word, &tables->costs[3][0], sizeof(word));
    assert(word == 0x7F800001 && tables->effects[3].records[0].f00 == -1 &&
           tables->effects[3].records[0].f04 == INT32_MIN);
    ps2_object_terrain_tables_release(tables);
    memset(parsed, 0xA5, sizeof(*parsed));
    assert(genie_parse_terrain_tables(raw, 799, parsed, &used) == -1 && used == 991);
    for(size_t i = 0; i < sizeof(*parsed); ++i)
        assert(((uint8_t *)parsed)[i] == 0xA5);
    assert(ps2_object_terrain_tables_load(raw, 799) == NULL);
    assert(ps2_object_terrain_tables_load(raw, 801) == NULL);
    raw[12] = 0;
    raw[92] = 1;
    assert(ps2_object_terrain_tables_load(raw, 160) == NULL);
    raw[92] = 0;
    tables = ps2_object_terrain_tables_load(raw, 160);
    assert(tables != NULL && tables->costs[3] == NULL && tables->effects[3].count == 0);
    ps2_object_terrain_tables_release(tables);
    free(parsed);
}

static void check_region_cost_compatibility(void) {
    float stored[] = {-0.0f, -INFINITY, 0.125f, NAN};
    float query[] = {-1.0f, 0.0f, INFINITY, 7.0f};
    assert(ps2_func_334F00(stored, 4, query, 4) == 1);
    query[3] = 0.0f;
    assert(ps2_func_334F00(stored, 4, query, 4) == 0);
    query[0] = NAN;
    assert(ps2_func_334F00(stored, 4, query, 4) == 0);
    assert(ps2_func_334F00(NULL, 4, NULL, 65540) == 0);
    assert(ps2_func_334F00(NULL, -1, NULL, -1) == 1);
    assert(ps2_func_334F00(stored, 4, NULL, 4) == -1);

    assert(ps2_func_1D20D0(stored, 4, stored, 4) == 0);
    query[0] = 0.0f;
    query[1] = -INFINITY;
    query[2] = 0.125f;
    query[3] = 7.0f;
    stored[3] = 7.0f;
    assert(ps2_func_1D20D0(stored, 4, query, 4) == 1);
    query[2] = 0.5f;
    assert(ps2_func_334F00(stored, 4, query, 4) == 1);
    assert(ps2_func_1D20D0(stored, 4, query, 4) == 0);
    assert(ps2_func_1D20D0(NULL, 4, NULL, 65540) == 1);
    assert(ps2_func_1D20D0(NULL, -1, NULL, -1) == 1);
    assert(ps2_func_1D20D0(stored, 4, NULL, 4) == -1);

    ps2_path_grid_view_t grids[3] = {
        {.costs = query, .cost_count = 4},
        {.costs = stored, .cost_count = 4},
        {.costs = stored, .cost_count = 4}
    }, *result;
    ps2_path_grid_view_t *items[] = {&grids[0], &grids[1], &grids[2]};
    const float *banks[] = {query, stored};
    ps2_object_region_view_t terrain = {.costs = banks, .cost_bank_count = 2, .cost_count = 4};
    ps2_path_cache_view_t cache = {
        .items = items, .count = 3, .terrain = &terrain, .item_count = 3
    };
    ps2_object_master_t master = {.terrain_effect_id = 1};
    assert(ps2_func_1D7BF0(&cache, stored, 4, &result) == 1 && result == &grids[1]);
    assert(ps2_func_1D7BB0(&cache, &master, &result) == 1 && result == &grids[1]);
    grids[0].cost_count = 3;
    assert(ps2_func_1D7BF0(&cache, stored, 4, &result) == 1 && result == &grids[0]);
    grids[0].cost_count = 4;
    cache.item_count = 2;
    cache.count = INT32_MAX;
    assert(ps2_func_1D7BF0(&cache, stored, 4, &result) == 1 && result == &grids[1]);
    master.terrain_effect_id = -1;
    assert(ps2_func_1D7BB0(&cache, &master, &result) == -1 && result == NULL);
    assert(ps2_func_1D7BB0(NULL, NULL, &result) == 0 && result == NULL);
    assert(ps2_func_1D7BF0(NULL, NULL, 4, &result) == 0 && result == NULL);
    assert(ps2_func_1D7BF0(NULL, stored, 0, &result) == 0 && result == NULL);
    grids[1].costs = query;
    assert(ps2_func_1D7BF0(&cache, stored, 4, &result) == -1 && result == NULL);
}

static void check_path_cache_lifecycle(void) {
    ps2_scn_tile_t tiles[90] = {{0}};
    ps2_scn_map_t map = {.width = 9, .height = 10, .tiles = tiles};
    uint32_t words[90] = {0};
    ps2_obstruction_grid_t obstructions = {
        .width = 9, .height = 10, .tiles = words, .tile_count = 90
    };
    float land[2] = {1.0f, 0.0f}, duplicate[2] = {1.0f, 0.0f};
    float amphibious[2] = {1.0f, 1.0f};
    const float *banks[] = {land, duplicate, amphibious};
    ps2_object_region_view_t terrain = {
        .costs = banks, .cost_bank_count = 3, .cost_count = 2
    };
    ps2_path_cache_owned_t *cache;
    const ps2_path_cache_view_t *view;
    ps2_path_grid_view_t *dry, *wet, *found;
    ps2_object_master_t master = {.terrain_effect_id = 2};
    tiles[4 * 9 + 4].terrain = 1;
    assert(ps2_path_cache_create(NULL, &obstructions, &terrain) == NULL);
    cache = ps2_path_cache_create(&map, &obstructions, &terrain);
    assert(cache != NULL);
    view = ps2_path_cache_view(cache);
    /* Grids are built by the first lookup that needs them. */
    assert(view != NULL && view->count == 0);
    assert(ps2_func_1D7BF0(view, land, 2, &dry) == 1 && dry != NULL);
    assert(ps2_func_1D7BF0(view, duplicate, 2, &found) == 1 && found == dry);
    assert(ps2_func_1D7BB0(view, &master, &wet) == 1 && wet != dry);
    assert(dry->levels[0].column_count == 16 && dry->levels[0].row_count == 16);
    assert(dry->levels[3].column_count == 2 && dry->levels[3].row_count == 2);
    assert(dry->levels[0].columns[4][4 * 2] == 0);
    assert(wet->levels[0].columns[4][4 * 2] != 0);
    assert(ps2_func_1EE700(&obstructions, ps2_path_cache_changed, cache) == 1);
    words[4 * 9 + 5] |= 0x4000;
    assert(obstructions.changed(obstructions.context, 5, 4, 5, 4) == 1);
    assert(dry->levels[0].columns[5][4 * 2] == 0);
    assert(wet->levels[0].columns[5][4 * 2] == 0);
    words[4 * 9 + 5] &= ~UINT32_C(0x4000);
    assert(obstructions.changed(obstructions.context, 5, 4, 5, 4) == 1);
    assert(wet->levels[0].columns[5][4 * 2] != 0);
    {
        ps2_path_node_t route = {0};
        ps2_path_search_node_t *detached = NULL;
        int status;
        for(int y = 0; y < 8; ++y)
            words[y * 9 + 4] |= 0x4000;
        assert(obstructions.changed(obstructions.context, 4, 0, 4, 7) == 1);
        assert(ps2_func_1FD400(&route, -1) != NULL);
        status = ps2_func_1D2DE0(wet, &route, 0, NULL, 0,
                                  2.5f, 2.5f, 7.5f, 2.5f, 0.0f, 0.0f,
                                  &detached);
        assert(status == 1 && route.f20 >= 3 && detached == NULL);
        {
            int crosses_at_gap = 0;
            for(int i = 1; i < (int8_t)route.f20; ++i) {
                float a[3], b[3];
                assert(ps2_func_1FD4E0(a, &route, i - 1) == 1);
                assert(ps2_func_1FD4E0(b, &route, i) == 1);
                if((a[0] - 4.5f) * (b[0] - 4.5f) <= 0.0f &&
                   a[0] != b[0]) {
                    float y = a[2] + (b[2] - a[2]) *
                                        ((4.5f - a[0]) / (b[0] - a[0]));
                    assert(y >= 7.5f);
                    crosses_at_gap = 1;
                }
            }
            assert(crosses_at_gap);
        }
        assert(ps2_func_1FDFC0(&route) == 1);
    }
    assert(ps2_func_1EE700(&obstructions, NULL, NULL) == 1);
    ps2_path_cache_release(cache);
    ps2_path_cache_release(NULL);
}

static int32_t path_cache_random(uint32_t *seed, int32_t count) {
    *seed = *seed * 1103515245u + 12345u;
    return (int32_t)(*seed >> 16) % count;
}

/* Leaving out the rebuilds that cannot change a cell gives the grids that the
 * original gets by rebuilding after every single change. */
static void check_path_cache_skips(void) {
    enum { WIDTH = 37, HEIGHT = 29, BANKS = 2 };
    static ps2_scn_tile_t tiles[WIDTH * HEIGHT];
    static uint32_t words[WIDTH * HEIGHT];
    ps2_scn_map_t map = {.width = WIDTH, .height = HEIGHT, .tiles = tiles};
    ps2_obstruction_grid_t obstructions = {
        .width = WIDTH, .height = HEIGHT, .tiles = words, .tile_count = WIDTH * HEIGHT
    };
    float land[3] = {1.0f, 0.0f, 1.0f}, amphibious[3] = {1.0f, 1.0f, 0.0f};
    const float *banks[BANKS] = {land, amphibious};
    ps2_object_region_view_t terrain = {
        .costs = banks, .cost_bank_count = BANKS, .cost_count = 3
    };
    ps2_path_cache_owned_t *cache[2];
    ps2_path_grid_view_t *grids[2][BANKS] = {{0}};
    uint32_t seed = 1;
    for(size_t i = 0; i < WIDTH * HEIGHT; ++i)
        tiles[i].terrain = (uint8_t)path_cache_random(&seed, 3);
    for(int c = 0; c < 2; ++c) {
        cache[c] = ps2_path_cache_create(&map, &obstructions, &terrain);
        assert(cache[c] != NULL);
    }
    for(int step = 0; step < 4000; ++step) {
        int32_t x0 = path_cache_random(&seed, WIDTH), y0 = path_cache_random(&seed, HEIGHT);
        int32_t x1 = x0 + path_cache_random(&seed, 3), y1 = y0 + path_cache_random(&seed, 3), what = path_cache_random(&seed, 8);
        /* The second kind of grid is built in the middle of the game. */
        int kinds = step < 500 ? 1 : BANKS;
        if(x1 >= WIDTH) x1 = WIDTH - 1;
        if(y1 >= HEIGHT) y1 = HEIGHT - 1;
        for(int c = 0; c < 2; ++c)
            for(int bank = 0; bank < kinds; ++bank)
                if(grids[c][bank] == NULL)
                    assert(ps2_func_1D7BF0(ps2_path_cache_view(cache[c]), banks[bank], 3,
                                           &grids[c][bank]) == 1);
        /* Terrain may change some time before the grids hear of it. */
        if(path_cache_random(&seed, 40) == 0) {
            tiles[path_cache_random(&seed, WIDTH * HEIGHT)].terrain = (uint8_t)path_cache_random(&seed, 3);
            ++ps2_navigation_source_version;
        }
        for(int32_t y = y0; y <= y1; ++y)
            for(int32_t x = x0; x <= x1; ++x) {
                uint32_t *word = &words[y * WIDTH + x];
                if(what < 2) {
                    *word ^= UINT32_C(0x4000);
                    ++ps2_navigation_part_version[y >> 4][x >> 4];
                } else if(what < 4) /* another owner on the same tiles */
                    *word = (*word & UINT32_C(0x4000)) | ((uint32_t)what << 16);
            }
        assert(ps2_path_cache_changed(cache[0], x0, y0, x1, y1) == 1);
        for(int bank = 0; bank < kinds; ++bank) {
            assert(ps2_func_1D2320(grids[1][bank], &obstructions, x0, y0, x1, y1) == 1);
            for(int l = 0; l < 4; ++l) {
                const ps2_path_grid_level_t *a = &grids[0][bank]->levels[l];
                const ps2_path_grid_level_t *b = &grids[1][bank]->levels[l];
                /* Every original rebuild also adds bit 20 again to the cells off
                 * the map, which no search or marking reaches. */
                for(int32_t x = 0; x << l < WIDTH; ++x)
                    assert(memcmp(a->columns[x], b->columns[x],
                                  (size_t)((HEIGHT + (1 << l) - 1) >> l) * 2) == 0);
            }
        }
    }
    for(int c = 0; c < 2; ++c)
        ps2_path_cache_release(cache[c]);
}

static void check_region_work_pool(void) {
    ps2_spatial_work_pool_t pool = {0}, queue_pool = {0};
    ps2_spatial_work_pool_t *owned = calloc(1, sizeof(*owned));
    ps2_region_work_node_t *head = NULL, *tail = NULL, marker = {0}, *node;
    void *records[4], *record;
    int32_t x = 71, y = 73;
    assert(ps2_func_1D81C0(&pool, 12, 3, 0) == 1);
    for(int i = 0; i < 4; ++i) {
        records[i] = ps2_func_1D81E0(&pool);
        assert(records[i] != NULL);
    }
    memset(records[0], 0x5A, 12);
    assert(ps2_func_1D8340(&pool, records[0]) == 1);
    record = ps2_func_1D81E0(&pool);
    assert(record == records[0] && ((uint8_t *)record)[11] == 0x5A);
    assert(ps2_func_1D8340(&pool, record) == 1);
    assert(ps2_func_1D81C0(&pool, 12, 3, 257) == 1);
    record = ps2_func_1D81E0(&pool);
    assert(record == records[0]);
    for(int i = 0; i < 12; ++i)
        assert(((uint8_t *)record)[i] == 0);
    for(int i = 0; i < 4; ++i)
        assert(ps2_func_1D8340(&pool, records[i]) == 1);
    assert(ps2_func_1D8340(&pool, records[0]) == -1);
    assert(ps2_func_1D81E0(&pool) == records[3]);
    assert(ps2_func_1D8340(&pool, records[0]) == 1);
    assert(ps2_func_1D81E0(&pool) == records[0]);
    assert(ps2_func_1D8340(&pool, &marker) == -1);
    assert(ps2_func_1D8160(&pool, 0x10000) == 1);

    assert(ps2_func_333EC0(NULL, &head, NULL, NULL, NULL) == 0 && x == 71 && y == 73);
    assert(ps2_func_1D81C0(&queue_pool, sizeof(*head), 3, 1) == 1);
    for(int i = 0; i < 5; ++i)
        assert(ps2_func_333F40(&queue_pool, &head, &tail, i, -i) == 1);
    for(int i = 0; i < 5; ++i)
        assert(ps2_func_333EC0(&queue_pool, &head, &tail, &x, &y) == 1 && x == i && y == -i);
    assert(head == NULL && tail == NULL);
    assert(ps2_func_333F40(&queue_pool, &head, &tail, INT32_MIN, INT32_MAX) == 1);
    assert(ps2_func_333EC0(&queue_pool, &head, &tail, &x, &y) == 1 &&
           x == INT32_MIN && y == INT32_MAX && head == NULL && tail == NULL);
    node = ps2_func_1D81E0(&queue_pool);
    assert(node != NULL);
    node->next = &marker;
    assert(ps2_func_1D8340(&queue_pool, node) == 1);
    assert(ps2_func_1D81C0(&queue_pool, sizeof(*head), 3, 256) == 1);
    assert(ps2_func_333F40(&queue_pool, &head, &tail, 5, 6) == 1 &&
           head == node && tail->next == &marker);
    assert(ps2_func_1D8160(&queue_pool, 0xFFFF) == 1);
    assert(ps2_func_1D8160(NULL, 1) == 1);
    assert(owned != NULL && ps2_func_1D81C0(owned, 4, 1, 1) == 1);
    assert(ps2_func_1D81E0(owned) != NULL);
    assert(ps2_func_1D8160(owned, 0x10001) == 1);
}

static void check_region_generation(void) {
    ps2_scn_tile_t tiles[400] = {{0}};
    ps2_scn_map_t map = {1, 1, tiles};
    uint8_t labels[400];
    uint8_t flags[255];
    float costs[] = {-0.0f, NAN};
    ps2_spatial_work_pool_t pool = {0};
    ps2_region_tiles_t regions = {.map = &map, .tiles = labels,
        .tile_count = sizeof(labels), .costs = costs, .cost_count = 2,
        .flags = flags, .pool = &pool};
    memset(labels, 0xFF, sizeof(labels));
    assert(ps2_func_1D81C0(&pool, sizeof(ps2_region_work_node_t), 256, 1) == 1);
    assert(ps2_func_334B30(&regions, 0, 0, 0, 7) == 1 &&
           labels[0] == 255 && pool.chunks == NULL);
    assert(ps2_func_334520(&regions) == 1 && labels[0] == 0 && regions.region_count == 1);
    map.width = map.height = 3;
    memset(labels, 0xFF, sizeof(labels));
    tiles[4].terrain = 1;
    assert(ps2_func_334B30(&regions, 1, 1, 0x100, 0x107) == 1);
    for(int i = 0; i < 9; ++i)
        assert(labels[i] == (i == 4 ? 255 : 7));
    assert(pool.chunks != NULL && pool.available <= pool.capacity);
    assert(ps2_func_334520(&regions) == 1 && regions.region_count == 2);
    for(int i = 0; i < 9; ++i)
        assert(labels[i] == (i == 4 ? 1 : 0));
    map.width = map.height = 20;
    for(int i = 0; i < 400; ++i)
        tiles[i].terrain = (uint8_t)((i % 20 + i / 20) & 1);
    assert(ps2_func_334520(&regions) == 1 && regions.region_count == 145);
    for(int i = 0; i < 400; ++i)
        assert(labels[i] == i % 255);
    map.width = 2;
    map.height = 3;
    memset(tiles, 0, sizeof(tiles));
    memset(labels, 0xA5, sizeof(labels));
    assert(ps2_func_334520(&regions) == 1 && regions.region_count == 1);
    assert(labels[4] == 0 && labels[5] == 0xA5);
    map.width = 3;
    map.height = 2;
    memset(labels, 0xA5, sizeof(labels));
    assert(ps2_func_334520(&regions) == -1 && regions.region_count == 1);
    assert(labels[0] == 255 && labels[1] == 255 && labels[2] == 0xA5 &&
           labels[3] == 255 && labels[4] == 255 && labels[5] == 0xA5);
    map.width = map.height = 3;
    memset(labels, 0xA5, sizeof(labels));
    labels[3] = 255;
    regions.cost_count = 0;
    assert(ps2_func_334B30(&regions, 1, 1, 0, 7) == -1 && labels[3] == 255);
    regions.cost_count = 2;
    regions.pool = NULL;
    assert(ps2_func_334B30(&regions, 1, 1, 0, 7) == -1 && labels[3] == 7);
    assert(ps2_func_334B30(&regions, 1, 1, 0, 255) == -1);
    assert(ps2_func_1D8160(&pool, 0) == 1);
    {
        ps2_region_state_t *owned;
        costs[0] = 0.0f;
        costs[1] = NAN;
        map.width = map.height = 3;
        for(int i = 0; i < 9; ++i)
            tiles[i].terrain = (uint8_t)(i % 3 == 1);
        owned = ps2_region_state_create(&map, costs, 2);
        assert(owned != NULL && owned->tiles.region_count == 3 && owned->tiles.pool == NULL);
        assert(owned->labels[0] == 0 && owned->labels[1] == 1 && owned->labels[2] == 2);
        assert(owned->graph.bridges[2] == 1 && owned->graph.bridges[6] == 1);
        assert(owned->tiles.flags == owned->graph_storage + PS2_REGION_MATRIX_BYTES * 2);
        assert(owned->tiles.costs == owned->costs && owned->costs[0] == 0.0f);
        costs[0] = 9.0f;
        assert(owned->costs[0] == 0.0f);
        ps2_region_state_release(owned);
        assert(ps2_region_state_create(&map, costs, 0) == NULL);
        map.width = 3;
        map.height = 2;
        assert(ps2_region_state_create(&map, costs, 2) == NULL);
    }
}

static void check_region_graph(void) {
    uint8_t storage[32] = {0};
    int32_t count = 3;
    ps2_region_graph_t graph = {&count, storage, sizeof(storage),
                                 storage + 9, sizeof(storage) - 9};
    memset(storage + 9, 255, sizeof(storage) - 9);
    storage[2] = 0xA5;
    storage[5] = 1;
    assert(ps2_func_334A30(&graph, 0x100, 0x101) == 1 && storage[10] == 2);
    assert(storage[12] == 255);
    assert(ps2_func_334710(&graph, 3, 0) == 255);
    graph.bridges = storage;
    graph.bridges_size = sizeof(storage);
    assert(ps2_func_334A30(&graph, 0, 1) == 1 && storage[1] == 2);
    storage[0] = 1;
    assert(ps2_func_334A30(&graph, 0, 0) == 1 && storage[0] == 0);
    count = 0;
    storage[0] = 0xA5;
    assert(ps2_func_334710(&graph, 0, 0) == 0xA5);
    assert(ps2_func_334A30(&graph, 0, 0) == 1 && storage[0] == 0xA5);
    count = 0x40000000;
    assert(ps2_func_334710(&graph, 4, 0) == 0xA5);
    graph.adjacent_size = 0;
    assert(ps2_func_334710(&graph, 4, 0) == -1);
    count = -1;
    assert(ps2_func_334710(&graph, 0, 0) == 0);
    assert(ps2_func_334A30(&graph, 0, 0) == 1);
    count = 3;
    graph.adjacent_size = sizeof(storage);
    graph.bridges = (uint8_t *)&count;
    graph.bridges_size = sizeof(count);
    memset(storage, 0, sizeof(storage));
    storage[2] = 1;
    assert(ps2_func_334A30(&graph, 0, 0) == 1 && count == 2);
    count = 3;
    graph.bridges_size = 0;
    assert(ps2_func_334A30(&graph, 0, 0) == -1 && count == 3);
    {
        uint8_t labels[15] = {0};
        ps2_scn_map_t map = {3, 5, NULL};
        ps2_region_tiles_t regions = {.map = &map, .tiles = labels,
            .tile_count = sizeof(labels), .region_count = 2};
        graph.count = &regions.region_count;
        graph.adjacent = storage;
        memset(storage, 0, sizeof(storage));
        labels[4] = 5;
        assert(ps2_func_334990(&regions, &graph, 0x101, 1, 1) == 1 &&
               storage[7] == 1 && storage[11] == 0);
        assert(ps2_func_334990(&regions, NULL, 0, 1, 3) == 1);
        graph.adjacent_size = 0;
        assert(ps2_func_334990(&regions, &graph, 3, 1, 1) == 1);
        assert(ps2_func_334990(&regions, &graph, 1, 1, 1) == -1);
        graph.adjacent = (uint8_t *)&regions.region_count;
        graph.adjacent_size = sizeof(regions.region_count);
        labels[4] = 0;
        assert(ps2_func_334990(&regions, &graph, 0, 1, 1) == 1 &&
               regions.region_count == 1);
        map.width = 5;
        map.height = 3;
        assert(ps2_func_334990(&regions, &graph, 0, 1, 3) == -1);
    }
    {
        uint8_t labels[9] = {0, 1, 2, 0, 1, 2, 0, 1, 2};
        uint8_t *shared = malloc(PS2_REGION_GRAPH_BYTES);
        ps2_scn_map_t map = {3, 3, NULL};
        ps2_region_tiles_t regions = {.map = &map, .tiles = labels,
            .tile_count = sizeof(labels), .region_count = 3};
        assert(shared != NULL);
        memset(shared, 0xA5, PS2_REGION_GRAPH_BYTES);
        regions.flags = shared + PS2_REGION_MATRIX_BYTES * 2;
        graph.count = &regions.region_count;
        assert(ps2_func_334770(&regions, &graph, shared, PS2_REGION_GRAPH_BYTES) == 1);
        assert(graph.adjacent[2] == 0 && graph.adjacent[6] == 0);
        assert(graph.bridges[2] == 1 && graph.bridges[6] == 1);
        assert(graph.bridges[0] == 255 && regions.flags[0] == 0xA5);
        {
            uint8_t *large_labels = calloc(40000, 1);
            int block = 0;
            assert(large_labels != NULL);
            for(int first = 1; first < 96; ++first) {
                for(int second = first; second < 96; ++second) {
                    int x = block % 66 * 3, y = block / 66 * 2;
                    large_labels[y * 200 + x] = (uint8_t)first;
                    large_labels[y * 200 + x + 1] = (uint8_t)second;
                    ++block;
                }
            }
            for(int region = 1; region < 96; ++region) {
                int x = (region - 1) % 40 * 5, y = 145 + (region - 1) / 40 * 5;
                for(int row = y + 1; row < y + 4; ++row)
                    memset(large_labels + row * 200 + x + 1, 1, 3);
                large_labels[(y + 2) * 200 + x + 2] = 96;
                large_labels[(y + 2) * 200 + x + 3] = (uint8_t)region;
            }
            map.width = map.height = 200;
            regions.tiles = large_labels;
            regions.tile_count = 40000;
            regions.region_count = 97;
            assert(ps2_func_334770(&regions, &graph, shared, PS2_REGION_GRAPH_BYTES) == 1);
            assert(graph.bridges[96] == 0 && graph.adjacent[96 * 97] == 0 &&
                   graph.bridges[96 * 97] == 1 && regions.flags[96] == 1);
            free(large_labels);
        }
        regions.flags = NULL;
        assert(ps2_func_334770(&regions, &graph, shared, PS2_REGION_GRAPH_BYTES) == -1);
        free(shared);
    }
}

static void check_region_cache(void) {
    ps2_region_bank_t *bank = ps2_region_bank_create();
    ps2_scn_tile_t tiles[25] = {{0}};
    ps2_scn_map_t map = {5, 5, tiles};
    ps2_region_cache_t a = {.map = &map, .bank = bank};
    ps2_region_cache_t b = {.map = &map, .bank = bank};
    float costs[5];
    int16_t index = -7;
    assert(bank != NULL);
    for(int i = 0; i < 25; ++i)
        tiles[i].terrain = (uint8_t)(i % 5);
    {
        float bank_costs[5] = {0, 1, 0, 0, 0};
        const float *cost_banks[] = {bank_costs};
        ps2_object_region_view_t view = {&a, cost_banks, 1, 5};
        ps2_object_master_t master = {.terrain_effect_id = 0};
        ps2_object_t object = {.master = &master, .f60 = -1, .x = 2.9f, .y = 1.9f};
        assert(ps2_func_269E50(NULL, NULL, -1, 0) == 0);
        assert(ps2_func_269E50(&object, &view, 2, 1) == 2 && object.f60 == 0 && a.count == 1);
        assert(ps2_func_269F30(&object, &view, 0, 2) == 0);
        object.master = NULL;
        view.costs = NULL;
        assert(ps2_func_269FF0(&object, &view) == 2 && a.count == 1);
        object.x = -1.1f;
        assert(ps2_func_269FF0(&object, &view) == 2);
        assert(ps2_func_269E50(&object, &view, -1, 1) == 0);
        object.f60 = -2;
        assert(ps2_func_269E50(&object, &view, 2, 1) == 0);
        object.f60 = 16;
        assert(ps2_func_269F30(&object, &view, 0, 0) == 0);
        assert(ps2_func_335960(&a) == 1);
        object.f60 = 0;
        assert(ps2_func_269FF0(&object, &view) == 0);
        object.f60 = -1;
        object.master = &master;
        view.costs = cost_banks;
        master.terrain_effect_id = -1;
        assert(ps2_func_269E50(&object, &view, 0, 0) == -1 && object.f60 == -1 && a.count == 0);
    }
    for(int pattern = 0; pattern < 16; ++pattern) {
        ps2_region_state_t *record;
        for(int i = 0; i < 5; ++i)
            costs[i] = pattern & (1 << i) ? 1.0f : -0.0f;
        record = ps2_func_3357B0(&a, costs, 5, &index);
        assert(record == &bank->slots[pattern] && index == pattern && a.count == pattern + 1);
        assert(ps2_func_335920(&a, pattern) == record);
    }
    for(int i = 0; i < 5; ++i)
        costs[i] = 5 & (1 << i) ? 9.0f : -1.0f;
    assert(ps2_func_3357B0(&a, costs, 5, &index) == &bank->slots[5] &&
           index == 5 && a.count == 16 && bank->slots[5].costs[0] == 1.0f);
    costs[0] = costs[1] = costs[2] = costs[3] = 0.0f;
    costs[4] = NAN;
    index = -7;
    assert(ps2_func_3357B0(&a, costs, 5, &index) == NULL && index == -7 && a.count == 16);
    assert(ps2_func_335920(&a, -1) == NULL && ps2_func_335920(&a, 65536) == NULL);
    assert(ps2_func_3357B0(&b, costs, 5, &index) == &bank->slots[0] && index == 0);
    assert(a.items[0] == b.items[0] && isnan(a.items[0]->costs[4]));
    assert(ps2_func_335960(&b) == 1 && b.items == NULL && b.count == 0);
    assert(a.items[0] == &bank->slots[0] && a.items[0]->tiles.map == NULL);
    assert(ps2_func_3357B0(&a, NULL, 0, &index) == &bank->slots[0] && index == 0);
    assert(ps2_func_3357B0(&a, NULL, 0, (int16_t *)&a.count) == NULL && a.count == 16);
    assert(ps2_func_335960(&a) == 1 && a.items == NULL && a.count == 0);
    assert(a.map == &map && a.bank == bank);
    assert(ps2_func_335960(&a) == 1);
    ps2_region_bank_release(bank);
}

static int redirect_neighbor_world(ps2_object_t *self, const ps2_sprite_creation_view_t *sprites) {
    self->owner = self->child[3]->owner;
    self->child[0]->owner = self->owner;
    return ps2_func_26EE70(self, sprites);
}

static void check_terrain_bitmap_constructor(void) {
    const uint32_t bounds[3] = {0xA1B2C3D4, 0x00FF0012, 0x12345678};
    const uint32_t offsets[3] = {0xABCD0020, 0x1234FFFF, 0};
    const uint8_t header[16] = {
        36, 0, 0, 0, 24, 0, 0, 0, 0x34, 0x12, 3, 0, 0xF9, 0xFF, 0, 0x80
    };
    const uint8_t packed[6] = {0xD4, 0xB2, 0x12, 0xFF, 0x78, 0x34};
    const uint8_t relative[6] = {0xFC, 0xFF, 0xDB, 0xFF, 0xDC, 0xFF};
    ps2_bitmap_template_t source = {
        .f00 = 0x1234, .f04 = 3, .f08 = -7, .f0C = -32768, .f10 = 64,
        .f14 = bounds, .f18 = offsets, .f14_count = 3, .f18_count = 3
    };
    ps2_bitmap_t bitmap = {.flags = 0xFF};
    assert(ps2_func_25DBF0(&bitmap, &source) == 1);
    assert(bitmap.size == 104 && bitmap.auxiliary == NULL && bitmap.f10 == 0);
    assert(bitmap.flags == 0xE3 && bitmap.f12 == 1 && bitmap.header == bitmap.data + 8);
    assert(memcmp(bitmap.header, header, sizeof(header)) == 0);
    assert(memcmp(bitmap.data + 24, packed, sizeof(packed)) == 0);
    assert(memcmp(bitmap.data + 36, relative, sizeof(relative)) == 0);
    bitmap.flags ^= 8;
    assert(ps2_bitmap_owned_release(&bitmap) == -1 && bitmap.data != NULL);
    bitmap.flags ^= 8;
    assert(ps2_bitmap_owned_release(&bitmap) == 1 && bitmap.data == NULL);
    source.f04 = -1;
    source.f10 = 0;
    source.f14 = source.f18 = NULL;
    source.f14_count = source.f18_count = 0;
    assert(ps2_func_25DBF0(&bitmap, &source) == 1 && bitmap.size == 24);
    assert(bitmap.header[10] == 0xFF && bitmap.header[11] == 0xFF);
    assert(ps2_bitmap_owned_release(&bitmap) == 1);
    source.f04 = 0;
    source.f10 = UINT32_MAX;
    assert(ps2_func_25DBF0(&bitmap, &source) == 1 && bitmap.size == 27);
    assert(ps2_bitmap_owned_release(&bitmap) == 1);
    source.f04 = 1;
    source.f14 = bounds;
    source.f18 = offsets;
    source.f14_count = source.f18_count = 3;
    source.f10 = 0;
    assert(ps2_func_25DBF0(&bitmap, &source) == -1 && bitmap.data == NULL);
}

static void check_terrain_overlay_priority(void) {
    ps2_scn_tile_t tiles[9] = {{0}};
    ps2_scn_map_t map = {3, 3, tiles};
    int payloads[4] = {10, 11, 12, 13};
    void *items[9] = {0};
    ps2_terrain_overlay_node_t nodes[4] = {0};
    ps2_terrain_definition_t definitions[5] = {
        {-1, 10, 0, 0, {0}}, {-1, 5, 0, 0, {0}}, {-1, 20, 0, 0, {0}}, {0, -100, 0, 0, {0}}, {1, 100, 0, 0, {0}}
    };
    ps2_terrain_map_view_t view = {
        .map = &map, .definitions = definitions, .definition_count = 5,
        .items = items, .item_count = 9
    };
    view.heads[0] = &nodes[0];
    view.tails[0] = &nodes[2];
    view.free_heads[0] = &nodes[3];
    view.node_count[0] = 4;
    for(int i = 0; i < 3; ++i) {
        nodes[i].item.tile = &tiles[i * 4];
        nodes[i].next = i < 2 ? &nodes[i + 1] : NULL;
        items[i * 4] = &payloads[i];
    }
    nodes[3].item.data = &payloads[3];
    assert(ps2_func_1D1CC0(&view, &tiles[4]) == 1);
    assert(view.heads[0] == &nodes[0] && nodes[0].next == &nodes[2]);
    assert(view.tails[0] == &nodes[2] && view.free_heads[0] == &nodes[1]);
    assert(nodes[1].item.data == &payloads[1] && nodes[1].next == &nodes[3]);
    assert(items[4] == NULL && items[0] == &payloads[0] && items[8] == &payloads[2]);
    assert(ps2_func_1D1CC0(&view, &tiles[8]) == 1);
    assert(view.tails[0] == &nodes[0] && nodes[0].next == NULL);
    assert(ps2_func_1D1CC0(&view, &tiles[0]) == 1);
    assert(view.heads[0] == NULL && view.tails[0] == NULL);
    assert(view.free_heads[0] == &nodes[0] && nodes[0].next == &nodes[2]);
    tiles[1].f04 = 255;
    assert(ps2_func_1D1CC0(&view, &tiles[1]) == 1);
    items[4] = &payloads[1];
    assert(ps2_func_1D1CC0(&view, &tiles[4]) == -1);
    view.heads[0] = &nodes[0];
    nodes[0].item.tile = &tiles[0];
    nodes[0].next = &nodes[0];
    assert(ps2_func_1D1CC0(&view, &tiles[4]) == -1 && items[4] == &payloads[1]);

    memset(tiles, 0, sizeof(tiles));
    memset(nodes, 0, sizeof(nodes));
    memset(items, 0, sizeof(items));
    view.heads[0] = &nodes[0];
    view.tails[0] = &nodes[1];
    view.free_heads[0] = NULL;
    view.node_count[0] = 2;
    nodes[0].item.tile = &tiles[0];
    nodes[0].next = &nodes[1];
    nodes[1].item.tile = &tiles[4];
    items[0] = &payloads[0];
    items[4] = &payloads[1];
    for(int i = 0; i < 9; ++i)
        tiles[i].f0B = 0xA0;
    tiles[0].terrain = 1;
    tiles[1].terrain = 2;
    tiles[2].terrain = 4;
    tiles[6].terrain = 1;
    assert(ps2_func_1D00C0(&view, 1, 1) == 1);
    assert(tiles[4].f0B == 0xA1 && tiles[0].f0B == 0xA1);
    assert(tiles[1].f0B == 0xA0 && tiles[2].f0B == 0xA0 && tiles[6].f0B == 0xA0);
    assert(items[4] == NULL && items[0] == &payloads[0]);
    assert(view.heads[0] == &nodes[0] && view.tails[0] == &nodes[0]);
    assert(nodes[0].next == NULL && view.free_heads[0] == &nodes[1]);
    assert(nodes[1].item.data == &payloads[1]);
    tiles[0].terrain = 0;
    tiles[1].terrain = 1;
    tiles[4].terrain = 3;
    assert(ps2_func_1D00C0(&view, 1, 1) == 1);
    assert(tiles[4].f0B == 0xA0 && tiles[6].f0B == 0xA1);
    assert(items[0] == &payloads[0] && view.heads[0] == &nodes[0]);
    assert(ps2_func_1D00C0(NULL, -1, 0) == 1);
    assert(ps2_func_1D00C0(&view, 3, 0) == 1);
    definitions[3].alternate = -2;
    assert(ps2_func_1D00C0(&view, 1, 1) == -1);
    view.items = NULL;
    definitions[1].alternate = 32767;
    assert(ps2_func_1CF350(&view, 65537, 65536) == 1);
    definitions[1].alternate = -2;
    assert(ps2_func_1CF350(&view, 1, 0) == 0);
    definitions[1].enabled = 0x80;
    assert(ps2_func_1CF350(&view, -65535, 0) == 1);
    tiles[2].terrain = 33;
    view.definitions = NULL;
    assert(ps2_func_1CF350(&view, -1, 1) == 0);
}

static void check_spatial_search(void) {
    ps2_scn_tile_t tiles[64] = {{0}};
    ps2_scn_map_t map = {8, 8, tiles};
    ps2_object_master_t masters[2] = {{.id = 117}, {.id = -3}};
    ps2_object_t objects[4] = {
        {.master = &masters[0], .x = 0.5f, .y = 0.5f, .state = 1},
        {.master = &masters[0], .x = 2.5f, .y = 0.5f, .state = 2},
        {.master = &masters[0], .x = 4.5f, .y = 0.5f, .state = 2},
        {.master = &masters[1], .x = 0.5f, .y = 0.5f}
    };
    ps2_object_t reference = {.master = &masters[0], .f60 = -1}, *found;
    float costs[2] = {0, 1};
    const float *cost_banks[1] = {costs};
    ps2_region_bank_t *bank = ps2_region_bank_create();
    ps2_region_cache_t cache = {.map = &map, .bank = bank};
    ps2_object_region_view_t regions = {&cache, cost_banks, 1, 2};
    ps2_map_objects_t *view = ps2_map_objects_create(&map);
    assert(bank != NULL && view != NULL);
    for(int i = 0; i < 64; ++i)
        tiles[i].terrain = i % 8 == 1;
    for(int i = 0; i < 4; ++i)
        assert(ps2_func_1D0CB0(view, 0, 0, &objects[i]) == 1);
    assert(ps2_func_1D0F00(view, 0, 0, 117, 0, 0, NULL, NULL, -1, NAN, &found) == 1 &&
           found == &objects[0]);
    assert(ps2_func_1D0F00(view, 0, 0, -3, 0, 0, NULL, NULL, -1, -1, &found) == 1 &&
           found == &objects[3]);
    assert(ps2_func_1D0F00(view, 0, 0, 65533, 0, 0, NULL, NULL, -1, -1, &found) == 0 &&
           found == NULL);
    assert(ps2_func_1D0F00(view, 0, 0, 117, 256, 258, NULL, NULL, -1, -1, &found) == 1 &&
           found == &objects[1]);
    assert(ps2_func_1D0F00(view, 0, 0, 117, 0, 0, NULL, NULL, 4.5f, 0.5f, &found) == 1 &&
           found == &objects[2]);
    assert(ps2_func_1D0F00(view, 0, 0, 117, 0, 0, NULL, NULL, 3.5f, 0.5f, &found) == 1 &&
           found == &objects[1]);
    assert(ps2_func_1D0F00(view, 0, 0, 117, 0, 0, NULL, NULL, NAN, 0.5f, &found) == 1 &&
           found == &objects[2]);
    assert(ps2_func_1D0F00(view, 0, 0, 117, 0, 0, &reference, NULL, -2, 0.5f, &found) == 1 &&
           found == &objects[0] && reference.f60 == -1);
    assert(ps2_func_1D0F00(view, 1, 1, 117, 0, 0, &reference, &regions, 2.5f, 0.5f, &found) == 0 &&
           found == NULL && reference.f60 == 0 && cache.count == 1);
    assert(ps2_func_1D0F00(view, 0, 0, 117, 0, 0, &reference, &regions, 2.5f, 0.5f, &found) == 1 &&
           found == &objects[1]);
    {
        ps2_object_t *items[4] = {&objects[0], &objects[1], &objects[2], &objects[3]};
        ps2_object_list_t list = {.items = items, .count = 4, .capacity = 4, .frozen = 1};
        assert(ps2_func_1EC350(&list, 117, 256, 258, NULL, NULL, -1, NAN, &found) == 1 &&
               found == &objects[1]);
        assert(ps2_func_1EC350(&list, -3, 0, 0, NULL, NULL, -1, -1, &found) == 1 &&
               found == &objects[3]);
        assert(ps2_func_1EC350(&list, 65533, 0, 0, NULL, NULL, -1, -1, &found) == 0 &&
               found == NULL);
        assert(ps2_func_1EC350(&list, 117, 0, 0, NULL, NULL, 3.5f, 0.5f, &found) == 1 &&
               found == &objects[1]);
        assert(ps2_func_1EC350(&list, 117, 0, 0, NULL, NULL, NAN, 0.5f, &found) == 1 &&
               found == &objects[2]);
        objects[0].y = 7.5f;
        assert(ps2_func_1EC350(&list, 117, 0, 0, &reference, &regions, 0.5f, 0.5f, &found) == 1 &&
               found == &objects[0]);
        objects[0].y = 0.5f;
        items[1] = NULL;
        assert(ps2_func_1EC350(&list, 117, 0, 0, NULL, NULL, -1, -1, &found) == 1 &&
               found == &objects[0]);
        assert(ps2_func_1EC350(&list, 117, 0, 0, NULL, NULL, 0, 0, &found) == -1 &&
               found == NULL);
    }
    assert(ps2_func_335960(&cache) == 1);
    masters[0].terrain_effect_id = -1;
    reference.f60 = -1;
    assert(ps2_func_1D0F00(view, 0, 0, 117, 0, 0, &reference, &regions, 2, 0, &found) == -1 &&
           found == NULL && reference.f60 == -1 && cache.count == 0);
    {
        ps2_object_registry_t registry = {.map = &map};
        ps2_object_player_t owners[2] = {{.registry = &registry}, {.registry = &registry}};
        const ps2_map_objects_t *maps[1] = {view};
        ps2_object_neighbor_view_t neighbors_view = {maps, 1, NULL};
        ps2_object_vtable_t methods = {.refresh_heading = ps2_func_26EE70};
        ps2_graphic_t graphic = {.angles = 1};
        ps2_object_t center = {.master = &masters[0], .owner = &owners[0], .x = 3.5f, .y = 3.5f,
                               .graphic = &graphic, .vtable = &methods, .heading = 5};
        ps2_object_t bare = {0}, *neighbors[8];
        ps2_object_master_t ordinary = {.id = 117};
        assert(ps2_func_26E560(&bare, NULL, 256) == 1);
        assert(ps2_func_26E230(&center, &neighbors_view, neighbors) == 0);
        objects[0].owner = objects[2].owner = &owners[0];
        objects[1].owner = &owners[1];
        assert(ps2_func_1D0CB0(view, 3, 2, &objects[1]) == 1);
        assert(ps2_func_1D0CB0(view, 3, 2, &objects[0]) == 1);
        assert(ps2_func_1D0CB0(view, 3, 4, &objects[2]) == 1);
        assert(ps2_func_26E230(&center, &neighbors_view, neighbors) == 1 &&
               neighbors[0] == NULL && neighbors[1] == &objects[2]);
        assert(ps2_func_1D0B40(view, 3, 2, &objects[1]) == 1);
        assert(ps2_func_26E230(&center, &neighbors_view, neighbors) == 2 &&
               neighbors[0] == &objects[0] && neighbors[1] == &objects[2]);
        assert(ps2_func_26E560(&center, &neighbors_view, 0) == 1 && center.heading == 1);
        masters[1].unit_class = 39;
        objects[2].master = &masters[1];
        assert(ps2_func_26E230(&center, &neighbors_view, neighbors) == 2 &&
               neighbors[1] == &objects[2]);
        masters[0].id = 500;
        masters[0].unit_class = 39;
        objects[0].master = &ordinary;
        objects[0].graphic = &graphic;
        objects[0].vtable = &methods;
        objects[0].heading = 9;
        center.heading = 5;
        center.vtable = NULL;
        assert(ps2_func_26E230(&center, &neighbors_view, neighbors) == 1 &&
               neighbors[0] == &objects[0] && neighbors[1] == NULL);
        assert(ps2_func_26E560(&center, &neighbors_view, 256) == 1 &&
               center.heading == 5 && objects[0].heading == 2);
        masters[0].unit_class = 0;
        assert(ps2_func_26E560(&center, &neighbors_view, 0) == -1);
        {
            ps2_scn_tile_t next_tiles[64] = {{0}};
            ps2_scn_map_t next_map = {8, 8, next_tiles};
            ps2_object_registry_t next_registry = {.map = &next_map};
            ps2_object_player_t next_owner = {.registry = &next_registry};
            ps2_map_objects_t *next_view = ps2_map_objects_create(&next_map);
            const ps2_map_objects_t *both_maps[2] = {view, next_view};
            ps2_object_neighbor_view_t moving_view = {both_maps, 2, NULL};
            ps2_object_vtable_t redirect = {.refresh_heading = redirect_neighbor_world};
            ps2_object_t carrier = {.owner = &next_owner};
            assert(next_view != NULL);
            masters[0].id = 117;
            center.vtable = &redirect;
            center.child[0] = &objects[0];
            center.child[3] = &carrier;
            objects[0].x = 3.5f;
            objects[0].y = 2.5f;
            objects[0].heading = 9;
            objects[3].master = &ordinary;
            objects[3].owner = &next_owner;
            assert(ps2_func_1D0CB0(view, 3, 3, &center) == 1);
            assert(ps2_func_1D0CB0(view, 3, 1, &objects[3]) == 1);
            assert(ps2_func_26E560(&center, &moving_view, 256) == 1 &&
                   center.owner == &next_owner && center.heading == 1 &&
                   objects[0].owner == &next_owner && objects[0].heading == 2);
            ps2_map_objects_release(next_view);
        }
    }
    ps2_map_objects_release(view);
    ps2_region_bank_release(bank);
}

static void check_spatial_arrays(void) {
    ps2_scn_tile_t tiles[32] = {{0}};
    ps2_scn_map_t map = {8, 4, tiles};
    ps2_object_t objects[4] = {{0}};
    ps2_object_master_t masters[2] = {{.unit_class = -3}, {.unit_class = 39}};
    ps2_object_t *found = &objects[0];
    ps2_object_t **buffers[15], **stale;
    ps2_map_objects_t *view = ps2_map_objects_create(&map);
    assert(view != NULL);
    objects[0].master = &masters[0];
    objects[1].master = objects[2].master = &masters[1];
    assert(ps2_func_1D1100(view, 0, 0, 39, &found) == 0 && found == NULL);
    tiles[0].overlay = UINT32_C(0xAABBCCDD);
    assert(ps2_func_1D0CB0(view, 0, 0, &objects[0]) == 1);
    assert(ps2_func_1D0CB0(view, 0, 0, &objects[1]) == 1);
    assert(ps2_func_1D0CB0(view, 0, 0, &objects[0]) == 1);
    assert(ps2_func_1D1100(view, 0, 0, 39, &found) == 1 && found == &objects[1]);
    assert(ps2_func_1D1100(view, 0, 0, -3, &found) == 1 && found == &objects[0]);
    assert(ps2_func_1D1100(view, 0, 0, 65533, &found) == 0 && found == NULL);
    assert(ps2_func_1D0CB0(view, 0, 0, NULL) == 1);
    assert(ps2_func_1D1100(view, 0, 0, 0, &found) == -1 && found == NULL);
    assert(tiles[0].f0D == 4 && tiles[0].overlay == UINT32_C(0xAABBCCDD));
    assert(ps2_func_1D0B40(view, 0, 0, &objects[0]) == 1);
    assert(tiles[0].f0D == 3 && view->items[0][0] == NULL && view->items[0][2] == &objects[0]);
    assert(ps2_func_1D0B40(view, 0, 0, &objects[0]) == 1);
    assert(tiles[0].f0D == 2 && view->items[0][1] == &objects[1]);
    assert(ps2_func_1D0B40(view, 0, 0, NULL) == 1);
    stale = view->items[0];
    assert(ps2_func_1D0B40(view, 0, 0, &objects[1]) == 1);
    assert(tiles[0].f0D == 0 && view->items[0] == stale && view->pools[0].free_head == stale);
    assert(ps2_func_1D1100(view, 0, 0, 39, &found) == 0 && found == NULL);
    assert(ps2_func_1D0CB0(view, 0, 0, &objects[2]) == 1 && view->items[0] == stale);
    for(int i = 1; i < 250; ++i)
        assert(ps2_func_1D0CB0(view, 0, 0, &objects[0]) == 1);
    assert(ps2_func_1D0CB0(view, 0, 0, &objects[3]) == 0 && tiles[0].f0D == 250);
    assert(ps2_func_1D0B40(view, 0, 0, &objects[3]) == 0 && tiles[0].f0D == 250);
    while(tiles[0].f0D != 0)
        assert(ps2_func_1D0B40(view, 0, 0, view->items[0][0]) == 1);
    for(int i = 0; i < 15; ++i) {
        buffers[i] = ps2_func_1D0DC0(view, 1);
        assert(buffers[i] != NULL);
        buffers[i][1] = &objects[3];
    }
    assert(view->pools[1].block_count == 15 && view->pools[1].capacity == 16);
    for(int i = 0; i < 15; ++i)
        assert(ps2_func_1D0EC0(view, 1, buffers[i]) == 1);
    assert(ps2_func_1D0DC0(view, 1) == buffers[14] && buffers[14][1] == &objects[3]);
    assert(ps2_func_1D0DC0(view, 1) == buffers[13]);
    assert(ps2_func_1D0CB0(view, -1, 0, NULL) == -1);
    assert(ps2_func_1D1100(view, -1, 0, 39, &found) == -1 && found == NULL);
    assert(ps2_func_1D0EC0(view, 0, buffers[0]) == -1);
    tiles[1].f0D = 251;
    assert(ps2_func_1D0CB0(view, 1, 0, NULL) == -1 && tiles[1].f0D == 251);
    assert(ps2_func_1D0B40(view, 1, 0, NULL) == -1 && tiles[1].f0D == 251);
    tiles[1].f0D = 0;
    assert(ps2_func_1D0CB0(view, 1, 0, &objects[2]) == 1);
    objects[2].hitpoints = 123;
    ps2_map_objects_release(view);
    assert(tiles[1].f0D == 0 && objects[2].hitpoints == 123);
    map.width = map.height = 1;
    assert(ps2_map_objects_create(&map) == NULL);
    map.width = 8;
    map.height = 4;
    tiles[0].f0D = 1;
    assert(ps2_map_objects_create(&map) == NULL && tiles[0].f0D == 1);
}

static void check_visibility_grid(void) {
    ps2_scn_tile_t tiles[6] = {{0}};
    ps2_scn_map_t map = {3, 2, tiles};
    uint32_t words[6];
    static const uint8_t before[6] = {0, 1, 2, 254, 255, 1};
    static const uint8_t after[6] = {0, 0, 1, 253, 255, 0};
    ps2_object_registry_t *registry = calloc(1, sizeof(*registry));
    ps2_visibility_t *view = malloc(sizeof(*view));
    ps2_object_player_t player = {.registry = registry, .number = 1,
        .fog_explored_mask = UINT32_C(0x20000), .fog_visible_mask = 2};
    assert(registry != NULL && view != NULL);
    registry->map = &map;
    registry->visibility_tiles = words;
    for(int i = 0; i < 6; ++i) {
        words[i] = UINT32_MAX;
        tiles[i].f09 = 0x33;
    }
    assert(ps2_func_1374E0(view, &map, &player) == 1);
    assert(view->counts[0] == 255 && view->buffer[39999] == 255);
    memcpy(view->counts, before, sizeof(before));
    assert(ps2_func_138320(view, -1, -3, 5, 6, 0x100) == 1);
    assert(memcmp(view->counts, after, sizeof(after)) == 0);
    for(int i = 0; i < 6; ++i) {
        assert(words[i] == (after[i] == 0 ? UINT32_C(0xFFFFFFFD) : UINT32_MAX));
        assert(tiles[i].f09 == (after[i] == 0 ? 0x80 : 0x33));
    }
    assert(ps2_func_1378C0(view, 0, 0) == 0x80);
    assert(ps2_func_1378C0(view, 2, 0) == 0x0F);
    player.fog_visible_mask = 0;
    assert(ps2_func_1378C0(view, 2, 0) == 0x80);
    player.fog_explored_mask = 0;
    assert(ps2_func_1378C0(view, 2, 0) == 0);
    assert(ps2_func_138320(view, 2, 0, 0, 1, 1) == 1);
    assert(memcmp(view->counts, after, sizeof(after)) == 0);
    registry->visibility_disabled = 1;
    assert(ps2_func_138320(view, 0, 0, 2, 1, 1) == 1);
    assert(memcmp(view->counts, after, sizeof(after)) == 0);
    view->explored = 77;
    assert(ps2_func_1377A0(view) == 1);
    assert(view->counts == NULL && view->owner == NULL && view->map == NULL);
    assert(view->registry == registry && view->explored == 77 && view->area == 6);
    assert(view->buffer[0] == 0 && view->buffer[39999] == 0 && words[2] == UINT32_MAX);
    view->buffer[39999] = 99;
    assert(ps2_func_1377A0(view) == 1 && view->buffer[39999] == 99);
    assert(ps2_func_1378C0(view, 0, 0) == -1);
    assert(ps2_func_138320(view, 0, 0, 2, 1, 1) == -1);
    registry->visibility_tiles = NULL;
    assert(ps2_func_1374E0(view, &map, &player) == -1 && view->counts == NULL);
    free(view);
    free(registry);
}

static void check_map_geometry(void) {
    /* 1CFCD0 branch results checked against AGE2.ELF 0x1CFEDC..0x1D00AC.
     * Slots are row-major: NW,N,NE,W,center,E,SW,S,SE. */
    static const struct {
        uint8_t heights[9], slope;
    } cases[] = {
        {{1,1,1,1,1,1,1,1,1}, 0},
        {{1,1,1,1,1,0,2,1,1}, 9},
        {{1,0,1,1,1,0,2,1,1}, 1},
        {{1,1,2,0,1,1,1,0,1}, 2},
        {{2,1,1,1,1,0,1,0,1}, 3},
        {{1,0,1,0,1,1,1,1,2}, 4},
        {{1,1,1,2,1,1,1,1,1}, 5},
        {{1,2,1,1,1,1,1,1,1}, 6},
        {{1,1,1,1,1,1,1,2,1}, 7},
        {{1,1,1,1,1,2,1,1,1}, 8},
        {{1,1,2,1,1,1,1,1,1}, 10},
        {{2,1,1,1,1,1,1,1,1}, 11},
        {{1,1,1,1,1,1,1,1,2}, 12},
        {{1,1,1,2,1,1,1,2,1}, 13},
        {{1,2,1,1,1,2,1,1,1}, 14},
        {{1,1,1,1,1,2,1,2,1}, 15},
        {{1,2,1,2,1,1,1,1,1}, 16},
        {{2,2,2,2,1,2,2,2,2}, 14}, /* branch priority */
        {{1,3,1,1,1,1,1,1,1}, 0}, /* exact +1, not any higher tile */
    };
    ps2_scn_tile_t tiles[9];
    ps2_scn_map_t map = {3, 3, tiles};
    /* func_1CAFB0 at local (.25,.5) and (.75,.5), by slope id. */
    static const int expected_y_a[17] =
        {3, -4, 0, -4, 0, -8, -4, -4, 0, 0, 3, 0, 3, -8, -4, -4, -8};
    static const int expected_y_b[17] =
        {-4, -8, -12, -8, -12, -8, -12, -12, -15, -4, -8, -4, -8, -12, -15, -15, -12};
    int32_t sx, sy;
    size_t i;
    int j;
    for(i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        memset(tiles, 0, sizeof(tiles));
        for(j = 0; j < 9; ++j)
            tiles[j].elevation = cases[i].heights[j];
        ps2_scn_map_rebuild_geometry(&map);
        assert(tiles[4].f04 == cases[i].slope);
        assert(tiles[4].elevation == 1); /* loader must not flatten hills */
        assert(ps2_scn_map_to_screen(&map, 1.25f, 1.5f, &sx, &sy));
        assert(sx == 82 && sy == expected_y_a[cases[i].slope]);
        assert(ps2_scn_map_to_screen(&map, 1.75f, 1.5f, &sx, &sy));
        assert(sx == 97 && sy == expected_y_b[cases[i].slope]);
    }
    memset(tiles, 0, sizeof(tiles));
    tiles[0].elevation = 1;
    tiles[1].elevation = 2;
    tiles[3].elevation = 2;
    ps2_scn_map_rebuild_geometry(&map);
    assert(tiles[0].f04 == 15 && tiles[0].screen_y == -30);
    map.width = map.height = 1;
    ps2_scn_map_rebuild_geometry(&map);
    assert(tiles[0].f04 == 0 && tiles[0].screen_y == -15);
    assert(ps2_scn_map_to_screen(&map, -5.0f, -3.0f, &sx, &sy));
    assert(sx == 0 && sy == 0);
    assert(ps2_scn_map_to_screen(&map, 1.0f, -3.0f, &sx, &sy));
    assert(sx == 29 && sy == -15);
    assert(!ps2_scn_map_to_screen(&map, NAN, 0.0f, &sx, &sy));
    assert(sx == 29 && sy == -15);
    tiles[0].elevation = 0;
    ps2_scn_map_rebuild_geometry(&map);
    ps2_object_t elevated = {.x = 0.25f, .y = 0.5f, .z = 2.0f};
    ps2_object_screen_anchors_t anchors;
    assert(ps2_object_screen_anchors(&elevated, &map, 32767, -32768, &anchors) == 1);
    assert(anchors.sprite_x == 32789 && anchors.sprite_y == -32779 &&
           anchors.ground_x == 32789 && anchors.ground_y == -32750);
    elevated.x = -0.25f;
    assert(ps2_object_screen_anchors(&elevated, &map, 0, 0, &anchors) == -1);
    assert(anchors.sprite_x == 32789 && anchors.ground_y == -32750);
    int16_t projected_x, projected_y;
    ps2_func_1D0350(30, 15, 0.25f, 0.5f, 2.0f, &projected_x, &projected_y,
                     INT32_MAX, INT32_MIN);
    assert(projected_x == 21 && projected_y == -26);
    ps2_func_1D0350(-32768, -32768, 0.25f, 0.5f, 2.0f,
                     &projected_x, &projected_y, INT32_MAX, INT32_MIN);
    assert(projected_x == -24577 && projected_y == -8192);
}

/* Test doubles only: verify the original dispatch, not native factories. */
static struct {
    ps2_object_t object;
    float x, y, z, angle;
    int calls, rotated, state3, state7;
} object_fixture;

static int object_set_state(ps2_object_t *self, int32_t state) {
    self->state = (uint8_t)state;
    return 1;
}

static int object_state3(ps2_object_t *self) {
    (void)self;
    ++object_fixture.state3;
    return 1;
}

static int object_state7(ps2_object_t *self) {
    (void)self;
    ++object_fixture.state7;
    return 1;
}

static void object_angle(ps2_object_t *self, float angle) {
    (void)self;
    object_fixture.angle = angle;
    ++object_fixture.rotated;
}

static const ps2_object_vtable_t object_vtable = {
    .set_state = object_set_state, .state7 = object_state7,
    .state3 = object_state3, .set_angle = object_angle
};

static ps2_object_t *object_create(const ps2_object_master_t *master,
                                    ps2_object_player_t *owner, float x, float y, float z) {
    memset(&object_fixture, 0, sizeof(object_fixture));
    object_fixture.x = x;
    object_fixture.y = y;
    object_fixture.z = z;
    object_fixture.calls = 1;
    object_fixture.object.vtable = &object_vtable;
    object_fixture.object.master = master;
    object_fixture.object.owner = owner;
    object_fixture.object.hitpoints = 1.0f;
    return &object_fixture.object;
}

static void check_object_dispatch(void) {
    const ps2_object_master_t *masters[GENIE_MAX_UNITS] = {0};
    ps2_object_player_t player = {.master_count = GENIE_MAX_UNITS, .master = masters};
    ps2_object_master_t master = {
        .type = 30, .hitpoints = 100, .build_time = 20, .create = object_create
    };
    ps2_object_t *object;
    static const uint8_t states[] = {0, 2, 3, 6, 7, 255};
    size_t i;
    masters[83] = &master;
    object = ps2_func_2DCC30(&player, 83, 0, 1.25f, 4.5f, 2.0f, 300.75f);
    assert(object == &object_fixture.object && object->owner == &player);
    assert(object_fixture.x == 1.25f && object_fixture.y == 4.5f && object_fixture.z == 2.0f);
    assert(object->heading == 44 && !object_fixture.rotated);
    object = ps2_func_2DCC30(&player, 83, 0, 0, 0, 0, -1.0f);
    assert(object != NULL && object->heading == 0);
    object = ps2_func_2DCC30(&player, 83, 0, 0, 0, 0, INFINITY);
    assert(object != NULL && object->heading == 255);
    master.type = 31;
    for(i = 0; i < sizeof(states); ++i) {
        uint8_t state = states[i];
        object = ps2_func_2DCC30(&player, 83, state, 0, 0, 0, 1.25f);
        assert(object != NULL && object_fixture.calls == 1);
        assert(object_fixture.rotated == (state < 3));
        assert(object_fixture.state3 == (state >= 3 && state < 7));
        assert(object_fixture.state7 == (state >= 7));
        if(state < 3)
            assert(object_fixture.angle == 1.25f);
    }
    object_fixture.calls = 0;
    assert(ps2_func_2DCC30(&player, 0x2A0, 0, 0, 0, 0, 0) == NULL);
    assert(ps2_func_2DCC30(&player, 0x50, 0, 0, 0, 0, 0) == NULL);
    assert(ps2_func_2DCC30(&player, 84, 0, 0, 0, 0, 0) == NULL);
    assert(object_fixture.calls == 0);
    master.create = NULL;
    assert(ps2_func_2DCC30(&player, 83, 0, 0, 0, 0, 0) == NULL);
    master.create = object_create;
    master.type = 80;
    object = ps2_func_2DCC30(&player, 83, 2, 0, 0, 0, 0);
    assert(object != NULL && object->construction == 20.0f);
    assert(object->hitpoints == 100.0f && object->state == 2);
}

static void check_construction(void) {
    ps2_object_master_t master = {.type = 80, .hitpoints = 100, .build_time = 20};
    ps2_object_t parent = {0}, child = {0};
    parent.master = child.master = &master;
    parent.vtable = child.vtable = &object_vtable;
    parent.hitpoints = child.hitpoints = 1.0f;
    parent.state = 2;
    parent.child[0] = &child;
    assert(ps2_func_26EAB0(&parent, 5.0f) == 1);
    assert(child.construction == 5.0f && child.hitpoints == 26.0f && child.state == 0);
    assert(parent.construction == 0.0f && parent.hitpoints == 1.0f);
    child.hitpoints = 10.0f; /* Damage is preserved during construction. */
    assert(ps2_func_26EAB0(&child, 5.0f) == 0);
    assert(child.construction == 10.0f && child.hitpoints == 35.0f);
    assert(ps2_func_26EAB0(&child, 10000.0f) == 1);
    assert(child.construction == 20.0f && child.hitpoints == 85.0f && child.state == 2);
    child.state = 0;
    child.hitpoints = 0.0f;
    assert(ps2_func_26EAB0(&child, 1.0f) == 1 && child.hitpoints == 0.0f);
    child.hitpoints = 1.0f;
    child.flags = 0x800;
    assert(ps2_func_26EAB0(&child, 1.0f) == -1);
    assert(child.construction == 20.0f && child.state == 0);
    child.flags = 0;
    child.construction = 0.0f;
    master.build_time = 0;
    assert(ps2_func_26EAB0(&child, 1.0f) == 1);
    assert(child.construction == 0.0f && child.hitpoints == 100.0f && child.state == 2);
}

static void check_constructor_flags(void) {
    ps2_object_t object = {0};
    object.flags = 0xFFFF;
    assert(ps2_func_26AD30(&object, 1, 0) == 1 && object.flags == 0xFFFE);
    assert(ps2_func_26AD30(&object, 4, 0) == 1 && object.flags == 0xFFFA);
    assert(ps2_func_26AD30(&object, 1, 0x100) == 1 && object.flags == 0xFFFB);
    assert(ps2_func_26AD20(&object, 4) == 0 && ps2_func_26AD20(&object, 3) == 1);
    assert(ps2_func_26AD60(&object, UINT32_C(0x80000003)) == 1 && object.flags == 0xFFF8);
    object.f58 = malloc(16);
    assert(object.f58 != NULL);
    object.f5C = 3;
    object.f5E = 7;
    assert(ps2_func_26A420(&object) == 1);
    assert(object.f58 == NULL && object.f5C == 0 && object.f5E == 0);
    assert(ps2_func_26A420(&object) == 1 && object.flags == 0xFFF8);
    assert(ps2_func_26A540(&object, 0x100) == 1 && object.flags == 0xFFF8);
    assert(ps2_func_26A540(&object, 0x101) == 1 && object.flags == 0xFFFB);
    assert(ps2_func_26A540(&object, 0x100) == 1 && object.flags == 0xFFFB);
    assert(ps2_func_26A540(&object, 0) == 1 && object.flags == 0xFFF8);
    object.flags |= 1;
    assert(ps2_func_26A540(&object, 0) == -1 && object.flags == 0xFFF9);
}

static void check_object_elevation(void) {
    ps2_object_master_t master = {0};
    ps2_scn_tile_t tile = {0};
    ps2_object_t object = {.master = &master, .z = 9, .flags = 0xAAAA, .pool_type = 29};
    float result = -1;
    assert(ps2_func_367F60(&object, 3, &result) == 1);
    assert(object.z == 3 && result == 3 && object.flags == 0xAAAA);
    object.pool_type = 30;
    object.tile = &tile;
    assert(ps2_func_367F60(&object, 2, &result) == 1);
    assert(object.z == 2 && result == 2 && object.flags == 0xAAAA);
    master.elevation_mode = 1;
    assert(ps2_func_367F60(&object, 1, &result) == 1);
    assert(object.z == 2 && result == 2 && object.flags == 0xAA8A);
    assert(ps2_func_367F60(&object, 5, &result) == 1);
    assert(object.z == 5 && result == 5 && object.flags == 0xAAAA);
    object.tile = NULL;
    assert(ps2_func_367F60(&object, 5, &result) == 1 && object.flags == 0xAA8A);
    master.elevation_mode = 2;
    object.tile = &tile;
    assert(ps2_func_367F60(&object, 6, &result) == 1);
    assert(object.z == 5 && result == 5 && object.flags == 0xAA8A);
    assert(ps2_func_367F60(&object, 5, &result) == 1 && object.flags == 0xAAAA);
    master.elevation_mode = 0;
    assert(ps2_func_367F60(&object, NAN, &result) == 1);
    assert(isnan(object.z) && isnan(result) && object.flags == 0xAA8A);
    object.master = NULL;
    result = -1;
    assert(ps2_func_367F60(&object, 2, &result) == -1 && result == -1);
    assert(isnan(object.z) && object.flags == 0xAA8A);
}

static void check_object_speed(void) {
    ps2_object_master_t master = {.speed = 1.5f};
    ps2_graphic_t graphic = {.speed_multiplier = 2};
    const ps2_object_vtable_t methods = {.speed = ps2_func_2796A0};
    ps2_object_t object = {.master = &master, .graphic = &graphic, .vtable = &methods};
    float speed = -1;
    assert(ps2_func_1DEA80(&object, &speed) == 1 && speed == 3);
    graphic.speed_multiplier = -2;
    assert(ps2_func_1DEA80(&object, &speed) == 1 && speed == 1.5f);
    graphic.speed_multiplier = NAN;
    assert(ps2_func_1DEA80(&object, &speed) == 1 && isnan(speed));
    object.graphic = NULL;
    assert(ps2_func_2796A0(&object, &speed) == 1 && speed == 1.5f);
    object.f124 = 1;
    object.master = NULL;
    assert(ps2_func_2796A0(&object, &speed) == 1 && speed == 0);
    object.f124 = -1;
    speed = -123;
    assert(ps2_func_2796A0(&object, &speed) == -1 && speed == -123);
    assert(ps2_func_26AC40(&object, 1) == 0);
    object.master = &master;
    assert(ps2_func_26AC40(&object, 2) == 0);
    object.f124 = 1;
    assert(ps2_func_26AC40(&object, 2) == 1);
    object.f124 = 0;
    master.speed = NAN;
    assert(ps2_func_26AC40(&object, 2) == 0);
    master.size_z = master.size_x = master.size_y = NAN;
    assert(ps2_func_26AC40(&object, 1) == 1);
    master.size_y = 0.0f;
    assert(ps2_func_26AC40(&object, 1) == 0);
    master.size_y = 2.0f;
    master.size_z = 0.0f;
    assert(ps2_func_26AC40(&object, 1) == 0);
    master.size_z = 3.0f;
    object.pool_type = 80;
    object.flags = 0x800;
    assert(ps2_func_26AC40(&object, 1) == 0);
    object.vtable = NULL;
    assert(ps2_func_26AC40(&object, 2) == -1);
    assert(ps2_func_26AC40(&object, 3) == 1 && ps2_func_26AC40(&object, 4) == 1);
    assert(ps2_func_26AC40(&object, INT32_MIN) == 0 &&
           ps2_func_26AC40(&object, INT32_MAX) == 0);
}

static void check_graphic_frames(void) {
    ps2_graphic_t graphic = {.frames = 5, .angles = 8};
    ps2_graphic_frame_t frame = {0};
    const int32_t indices[] = {12, 7, 2, 7, 12, 17, 22, 17};
    const int32_t mirrors[] = {1, 1, 0, 0, 0, 0, 1, 1};
    assert(ps2_func_2621E0(&graphic, 3, 2, &frame) == 1);
    assert(frame.index == 17 && frame.mirror == 0);
    graphic.mirror = 5;
    for(int32_t direction = 0; direction < 8; ++direction) {
        assert(ps2_func_2621E0(&graphic, direction, 2, &frame) == 1);
        assert(frame.index == indices[direction] && frame.mirror == mirrors[direction]);
    }
    graphic.angles = 2;
    assert(ps2_func_2621E0(&graphic, -7, 123, &frame) == 1);
    assert(frame.index == 123 && frame.mirror == -7);
    graphic.mirror = 0;
    graphic.frames = 255;
    assert(ps2_func_2621E0(&graphic, INT32_MAX, INT32_MAX, &frame) == 1);
    assert(frame.index == -256 && frame.mirror == 0);
    assert(ps2_func_2621E0(NULL, 0, 0, &frame) == -1 && frame.index == -256);
}

static void check_effect_projection(void) {
    ps2_scn_tile_t tiles[8] = {{0}}, before[8], foreign_tile = {0};
    ps2_scn_map_t map = {4, 2, tiles};
    ps2_effect_t *heads[8] = {0}, *first, *second, *missing, *cursor, *old_free;
    ps2_effect_world_view_t world = {
        .map = &map, .timestamp = -123, .tile_heads = heads, .tile_count = 8,
        .scale_x = 30, .scale_y = 15
    };
    ps2_effect_manager_t manager;
    memset(&manager, 0xA5, sizeof(manager));
    assert(ps2_func_260950(&manager, &world) == 1);
    assert(manager.world == &world && manager.timestamp == -123 && manager.counter == 0);
    assert(manager.free_head == NULL && manager.active == NULL && manager.cursor == 0);
    for(unsigned i = 0; i < PS2_EFFECT_BUCKET_COUNT; ++i)
        assert(manager.buckets[i] == NULL);
    assert(ps2_func_260A20(&manager) == 1);
    cursor = manager.free_head;
    for(int i = PS2_EFFECT_CHUNK_COUNT - 1; i >= 0; --i) {
        assert(cursor == &manager.chunks->effects[i]);
        cursor = cursor->next;
    }
    assert(cursor == NULL);
    first = manager.free_head;
    second = first->next;
    missing = second->next;
    old_free = manager.free_head;
    first->flags = 0xA5;
    assert(ps2_func_260A20(&manager) == 1);
    cursor = manager.free_head;
    for(int i = PS2_EFFECT_CHUNK_COUNT - 1; i >= 0; --i) {
        assert(cursor == &manager.chunks->effects[i]);
        cursor = cursor->next;
    }
    assert(cursor == old_free && first->flags == 0xA5);
    tiles[1].f04 = 7;
    tiles[1].elevation = 3;
    tiles[6].f04 = 255;
    tiles[6].elevation = 4;
    memcpy(before, tiles, sizeof(before));
    first->x = second->x = 1.25f;
    first->y = second->y = 0.5f;
    first->z = -1.0f;
    second->z = 10.0f;
    assert(ps2_func_261340(&manager, first) == 1);
    assert(first->z == 3.5f && first->screen_x == 22 && first->screen_y == -33);
    assert(ps2_func_261340(&manager, second) == 1 && second->z == 10.0f);
    assert(heads[1] == second && second->tile_next == first && first->tile_next == NULL);
    assert(ps2_func_261340(&manager, first) == 1);
    assert(heads[1] == first && first->tile_next == second && second->tile_next == NULL);
    missing->tile = &tiles[1];
    missing->x = first->x = 2.75f;
    missing->y = first->y = 1.25f;
    missing->z = 0.0f;
    assert(ps2_func_261340(&manager, missing) == 1 && heads[1] == first);
    assert(missing->z == 4.0f && missing->screen_x == 30 && missing->screen_y == -52);
    assert(ps2_func_261340(&manager, first) == 1);
    assert(heads[1] == second && heads[6] == first && first->tile_next == missing);
    assert(first->tile == &tiles[6] && memcmp(before, tiles, sizeof(tiles)) == 0);
    first->z = NAN;
    assert(ps2_func_261340(&manager, first) == 1 && isnan(first->z) && first->screen_y == 0);
    first->tile = &foreign_tile;
    assert(ps2_func_261340(&manager, first) == -1);
    first->tile = &tiles[6];
    world.tile_count = 7;
    assert(ps2_func_261340(&manager, first) == -1);
    world.tile_count = 8;
    first->x = INFINITY;
    assert(ps2_func_261340(&manager, first) == -1 && heads[6] == first);
    first->x = 1.0f;
    first->tile = &tiles[1];
    second->tile_next = second;
    assert(ps2_func_261340(&manager, first) == -1);
    memset(heads, 0, sizeof(heads));
    ps2_effect_manager_release(&manager);
    assert(manager.chunks == NULL && manager.world == NULL);
}

static void check_effect_lifetime(void) {
    ps2_scn_tile_t tile = {0};
    ps2_scn_map_t map = {1, 1, &tile};
    ps2_effect_t *head = NULL, *a, *b, *c;
    ps2_effect_world_view_t world = {
        .map = &map, .tile_heads = &head, .tile_count = 1, .timestamp = 0
    };
    ps2_effect_manager_t manager;
    assert(ps2_func_260950(&manager, &world) == 1 && ps2_func_260A20(&manager) == 1);
    a = &manager.chunks->effects[99];
    b = &manager.chunks->effects[98];
    c = &manager.chunks->effects[97];
    manager.free_head = &manager.chunks->effects[96];
    manager.active = head = a;
    a->next = a->tile_next = b;
    b->next = b->tile_next = c;
    c->next = c->tile_next = NULL;
    b->prev = a;
    c->prev = b;
    a->flags = b->flags = c->flags = 0xA5;
    a->tile = b->tile = c->tile = &tile;
    a->bucket = b->bucket = 0;
    c->bucket = 1;
    a->bucket_next = b;
    b->f10 = 1;
    manager.buckets[0] = a;
    manager.buckets[1] = c;
    world.timestamp = 1000;
    assert(ps2_func_2611E0(&manager) == 1 && manager.timestamp == 0 && a->flags == 0xA5);
    world.timestamp = 2000;
    assert(ps2_func_2611E0(&manager) == 1);
    assert(manager.timestamp == 1000 && manager.cursor == 1 && b->f10 == 0);
    assert(manager.active == b && head == b && b->prev == NULL && b->tile_next == c);
    assert(a->flags == 0 && a->tile == NULL && a->bucket == -1 && a->bucket_next == b);
    assert(manager.buckets[0] == b && manager.free_head == a && a->next->prev == a);
    world.timestamp = 2001;
    assert(ps2_func_2611E0(&manager) == 1 && manager.cursor == 2);
    assert(manager.active == b && head == b && b->tile_next == NULL && b->next == NULL);
    assert(c->flags == 0 && c->bucket == -1 && c->tile == NULL && manager.free_head == c);
    manager.cursor = 59;
    manager.counter = 37;
    world.timestamp = 5000;
    assert(ps2_func_2612C0(&manager) == 1);
    assert(manager.timestamp == 5000 && manager.cursor == 59 && manager.counter == 37);
    assert(head == NULL && manager.active == NULL && manager.free_head == b);
    assert(b->bucket == 0 && b->tile == NULL && b->flags == 0);
    assert(ps2_func_260ED0(&manager, b) == 1 && manager.free_head == b && b->next == c);
    assert(ps2_func_260ED0(NULL, b) == 1 && ps2_func_260FD0(NULL, NULL, 0, 0, 0) == 1);
    b->flags = 4;
    assert(ps2_func_260ED0(&manager, b) == -1 && b->flags == 0);
    manager.active = b;
    assert(ps2_func_2612C0(&manager) == -1);
    manager.active = NULL;
    ps2_effect_manager_release(&manager);
}

typedef struct {
    int calls, fail_levels, fail_play;
    int32_t pan, volume;
    uint16_t sample;
} sound_probe_t;

static int observe_sound_levels(void *context, int32_t pan, int32_t volume) {
    sound_probe_t *probe = context;
    assert((probe->calls++ & 1) == 0);
    probe->pan = pan;
    probe->volume = volume;
    return probe->fail_levels ? -1 : 0;
}

static int observe_sound_play(void *context, uint16_t sample) {
    sound_probe_t *probe = context;
    assert((probe->calls++ & 1) == 1);
    probe->sample = sample;
    return probe->fail_play ? -1 : 0;
}

static void check_sound_selection(void) {
    ps2_sound_entry_t entries[3] = {
        {.sample = 3, .weight = 40, .filter_a = -1, .filter_b = -1},
        {.sample = 7, .weight = 60, .filter_a = 1, .filter_b = -1},
        {.sample = UINT16_MAX, .weight = 25, .filter_a = -1, .filter_b = 2}
    };
    ps2_sound_t sound = {.count = 3, .entries = entries, .capacity = 3};
    sound_probe_t probe = {0};
    ps2_sound_view_t view = {
        .set_levels = observe_sound_levels, .play = observe_sound_play, .context = &probe
    };
    assert(ps2_func_25F6E0(&sound, &view, -1, -1, 1, 2) == 1);
    assert(probe.calls == 2 && probe.sample == UINT16_MAX && probe.pan == 63 && probe.volume == 126);
    probe = (sound_probe_t){0};
    view.world_random = 32767;
    assert(ps2_func_25F6E0(&sound, &view, 1000, -5000, 1, 2) == 1);
    assert(probe.calls == 2 && probe.sample == 3 && probe.pan == 126 && probe.volume == 48);
    probe = (sound_probe_t){0};
    view.world_random = 16384;
    assert(ps2_func_25F6E0(&sound, &view, 0, 0, 65537, 65539) == 1 && probe.sample == 7);
    probe = (sound_probe_t){0};
    view.world_random = 32767;
    view.play = NULL;
    assert(ps2_func_25F6E0(&sound, &view, 0, 0, 2, 3) == 0 && probe.calls == 0);
    assert(ps2_func_25F6E0(&sound, &view, 0, 0, 1, 2) == -1 && probe.calls == 0);
    view.disabled = 255;
    assert(ps2_func_25F6E0(NULL, &view, 0, 0, 0, 0) == 0);
    view.disabled = 0;
    sound.count = -1;
    sound.entries = NULL;
    assert(ps2_func_25F6E0(&sound, &view, 0, 0, 0, 0) == 0);
    sound.count = 3;
    assert(ps2_func_25F6E0(&sound, &view, 0, 0, 0, 0) == -1);
    sound.entries = entries;
    view.play = observe_sound_play;
    probe = (sound_probe_t){.fail_levels = 1};
    assert(ps2_func_25F6E0(&sound, &view, 0, 0, 1, 2) == -1 && probe.calls == 1);
    probe = (sound_probe_t){.fail_play = 1};
    assert(ps2_func_25F6E0(&sound, &view, 0, 0, 1, 2) == -1 && probe.calls == 2);
}

static void check_graphic_sound_dispatch(void) {
    const ps2_sound_entry_t entries[2] = {
        {.sample = 10, .weight = 100, .filter_a = -1, .filter_b = -1},
        {.sample = 20, .weight = 100, .filter_a = -1, .filter_b = -1}
    };
    const ps2_sound_t sounds[2] = {{1, &entries[0], 1}, {1, &entries[1], 1}};
    const ps2_sound_t *bank[2] = {&sounds[0], &sounds[1]};
    ps2_graphic_angle_sound_t events = {.events = {{0, 0}, {2, 1}, {6, 1}}};
    ps2_graphic_t graphic = {
        .angles = 1, .sound_id = 0, .angle_sounds = 1, .sounds = &events, .sound_capacity = 1
    };
    sound_probe_t probe = {0};
    ps2_sound_view_t playback = {
        .set_levels = observe_sound_levels, .play = observe_sound_play, .context = &probe
    };
    ps2_graphic_sound_view_t view = {.sounds = bank, .sound_count = 2, .playback = &playback};
    assert(ps2_func_261ED0(&graphic, &view, 0, 3, 0, NULL, 1000, -5000) == 1);
    assert(probe.calls == 6 && probe.sample == 20 && probe.pan == 64 && probe.volume == 127);
    probe = (sound_probe_t){0};
    assert(ps2_func_261ED0(&graphic, &view, 5, 1, 0, NULL, 1000, -5000) == 1);
    assert(probe.calls == 6 && probe.sample == 20 && probe.pan == 126 && probe.volume == 48);
    probe = (sound_probe_t){0};
    assert(ps2_func_261ED0(&graphic, &view, 5, 0, 9, NULL, 1000, -5000) == 1);
    assert(probe.calls == 2 && probe.sample == 20);
    assert(ps2_func_261ED0(&graphic, NULL, 3, 3, -1, NULL, 0, 0) == 1);
    graphic.sound_id = -1;
    events.events[0].frame = -1;
    probe = (sound_probe_t){0};
    assert(ps2_func_261ED0(&graphic, NULL, 0, 7, 0, NULL, 0, 0) == 1 && probe.calls == 0);
    events.events[0].frame = 2;
    assert(ps2_func_261ED0(&graphic, NULL, 1, 3, 0, NULL, 0, 0) == -1);
    assert(ps2_func_261ED0(&graphic, &view, 1, 3, -1, NULL, 0, 0) == -1);
    {
        ps2_object_t object = {0};
        events.events[0].sound_id = -1;
        assert(ps2_func_261ED0(&graphic, &view, 1, 3, 0, &object, 0, 0) == -1);
    }
    {
        ps2_effect_t effect = {.flags = 0};
        ps2_effect_audio_view_t audio = {.world_fA4 = 1, .viewport_height = 1000, .graphics = &view};
        assert(ps2_func_2617B0(&effect, NULL) == 1);
        effect.flags = 8;
        assert(ps2_func_2617B0(&effect, NULL) == -1);
        effect.screen_y = 65536;
        assert(ps2_func_2617B0(&effect, &audio) == 1 && probe.calls == 0);
        effect.screen_y = 0;
        effect.x = effect.y = 916.5f;
        effect.graphic = &graphic;
        graphic.sound_id = 0;
        graphic.angle_sounds = 0;
        assert(ps2_func_2617B0(&effect, &audio) == 1);
        assert(probe.calls == 2 && probe.pan == 126 && probe.volume == 48);
        effect.x = effect.y = 917;
        assert(ps2_func_2617B0(&effect, &audio) == 1 && probe.calls == 2);
        audio.viewport_height = 0;
        assert(ps2_func_2617B0(&effect, &audio) == -1);
    }
}

typedef struct {
    int32_t timestamp;
    int calls, fail;
} effect_clock_probe_t;

static int observe_effect_clock(void *context, int32_t *timestamp) {
    effect_clock_probe_t *probe = context;
    ++probe->calls;
    if(probe->fail)
        return -1;
    *timestamp = probe->timestamp;
    return 0;
}

typedef struct {
    int begins, draws, fail_begin, fail_draw;
    int32_t depth, direction[4], frame[4], x[4], y[4];
    const ps2_graphic_t *graphic[4];
    uint32_t draw_argument;
} effect_draw_probe_t;

static int observe_effect_draw_begin(void *context, int32_t mode) {
    effect_draw_probe_t *probe = context;
    assert(mode == 0x10 && probe->begins == probe->draws);
    ++probe->begins;
    return probe->fail_begin ? -1 : 0;
}

static int observe_effect_draw(void *context, const ps2_graphic_t *graphic,
                                int32_t direction, int32_t frame,
                                int32_t x, int32_t y, uint32_t draw_argument) {
    effect_draw_probe_t *probe = context;
    assert(probe->draws < 4 && probe->begins == probe->draws + 1);
    assert(probe->depth == y && draw_argument == probe->draw_argument);
    unsigned i = (unsigned)probe->draws++;
    probe->graphic[i] = graphic;
    probe->direction[i] = direction;
    probe->frame[i] = frame;
    probe->x[i] = x;
    probe->y[i] = y;
    return probe->fail_draw ? -1 : 0;
}

static void check_effect_draw_submission(void) {
    ps2_graphic_t graphic = {.frames = 4};
    ps2_effect_world_view_t world = {.timestamp = 350};
    ps2_effect_manager_t manager;
    effect_draw_probe_t probe = {0};
    effect_clock_probe_t clock = {.timestamp = 125};
    ps2_effect_draw_view_t view = {
        .begin = observe_effect_draw_begin, .screen_y_state = &probe.depth,
        .draw_graphic = observe_effect_draw, .context = &probe,
        .clock = observe_effect_clock, .clock_context = &clock
    };
    assert(ps2_func_260950(&manager, &world) == 1);
    assert(ps2_func_260A20(&manager) == 1);
    ps2_effect_t *first = &manager.chunks->effects[0];
    ps2_effect_t *second = &manager.chunks->effects[1];
    *first = (ps2_effect_t){
        .screen_x = -3, .screen_y = 7, .timestamp = 50, .direction = 9,
        .frame_interval = 100, .graphic = &graphic, .tile_next = second
    };
    *second = (ps2_effect_t){
        .screen_x = 13, .screen_y = -7, .graphic = &graphic
    };
    probe.draw_argument = 0x10005000u;
    /* Baseline original capture: frames 3/0, anchors (97,207)/(113,193).
     * The active/free link is deliberately unrelated to the tile chain. */
    first->next = first;
    assert(ps2_func_261040(&manager, first, 100, 200, probe.draw_argument, 0x10Fu, &view) == 1);
    assert(probe.draws == 2 && probe.frame[0] == 3 && probe.frame[1] == 0);
    assert(probe.direction[0] == 9 && probe.graphic[0] == &graphic);
    assert(probe.x[0] == 97 && probe.y[0] == 207);
    assert(probe.x[1] == 113 && probe.y[1] == 193 && clock.calls == 0);

    probe.begins = probe.draws = 0;
    first->flags = 2;
    second->flags = 0xA5;
    second->timestamp = 12345;
    assert(ps2_func_261000(second, 0) == 1 && second->flags == 0xB5);
    assert(ps2_func_261040(&manager, first, 100, 200, probe.draw_argument, 0x80, &view) == 1);
    assert(probe.draws == 1 && probe.frame[0] == 3);
    assert(ps2_func_261000(second, -1) == 1 && second->flags == 0xA5 &&
           second->timestamp == 12345);
    first->flags = 0;
    assert(ps2_func_261040(&manager, first, 0, 0, 0, 0, NULL) == 1);
    assert(ps2_func_261000(NULL, 0) == 1);

    probe.begins = probe.draws = 0;
    first->tile_next = NULL;
    world.timestamp = 650;
    assert(ps2_func_261040(&manager, first, 100, 200, probe.draw_argument, 15, &view) == 1);
    assert(probe.draws == 0);
    first->flags = 1;
    assert(ps2_func_261040(&manager, first, 100, 200, probe.draw_argument, 15, &view) == 1);
    assert(probe.draws == 1 && probe.frame[0] == 2);

    probe.begins = probe.draws = 0;
    first->flags = 0x20;
    assert(ps2_func_261040(&manager, first, 100, 200, probe.draw_argument, 15, &view) == 1);
    assert(probe.draws == 1 && probe.frame[0] == 0 && clock.calls == 1);
    assert(ps2_func_261040(&manager, first, 0, 0, 0, 15, NULL) == -1);
    clock.fail = 1;
    assert(ps2_func_261040(&manager, first, 0, 0, 0, 15, &view) == -1);
    assert(probe.draws == 1 && clock.calls == 2);

    probe.begins = probe.draws = 0;
    first->flags = 0;
    first->timestamp = -50;
    world.timestamp = 50;
    assert(ps2_func_261040(&manager, first, INT32_MAX, INT32_MIN,
                           probe.draw_argument, 15, &view) == 1);
    assert(probe.frame[0] == 1 && probe.x[0] == INT32_MAX - 3 &&
           probe.y[0] == INT32_MIN + 7);
    first->screen_x = 1;
    first->screen_y = -1;
    first->timestamp = 1;
    first->frame_interval = 1;
    world.timestamp = 0;
    first->flags = 1;
    assert(ps2_func_261040(&manager, first, INT32_MAX, INT32_MIN,
                           probe.draw_argument, 15, &view) == 1);
    assert(probe.frame[1] == -1 && probe.x[1] == INT32_MIN &&
           probe.y[1] == INT32_MAX);
    first->frame_interval = -1;
    manager.world = NULL;
    assert(ps2_func_261040(&manager, first, 100, 200, probe.draw_argument, 15, &view) == 1);
    assert(probe.frame[2] == 0 && clock.calls == 2);

    probe.begins = probe.draws = 0;
    probe.fail_begin = 1;
    probe.depth = 99;
    assert(ps2_func_261040(&manager, first, 100, 200, probe.draw_argument, 15, &view) == -1);
    assert(probe.begins == 1 && probe.draws == 0 && probe.depth == 99);
    probe.begins = probe.draws = 0;
    probe.fail_begin = 0;
    probe.fail_draw = 1;
    assert(ps2_func_261040(&manager, first, 100, 200, probe.draw_argument, 15, &view) == -1);
    assert(probe.draws == 1 && probe.depth == 199);
    probe.fail_draw = 0;
    first->flags = 0;
    first->frame_interval = 100;
    assert(ps2_func_261040(&manager, first, 0, 0, 0, 15, &view) == -1);
    graphic.frames = 0;
    first->flags = 1;
    first->frame_interval = 1;
    manager.world = &world;
    assert(ps2_func_261040(&manager, first, 0, 0, 0, 15, &view) == -1);
    first->flags = 0x10;
    first->graphic = NULL;
    first->tile_next = first;
    assert(ps2_func_261040(&manager, first, 0, 0, 0, 15, NULL) == -1);
    first->tile_next = NULL;
    assert(ps2_func_261040(&manager, first, 0, 0, 0, 15, NULL) == 1);
    assert(ps2_func_261040(NULL, NULL, 0, 0, 0, 15, NULL) == 1);
    free(manager.chunks);
}

static void check_effect_emission(void) {
    ps2_scn_tile_t tiles[1] = {0};
    ps2_scn_map_t map = {1, 1, tiles};
    ps2_effect_t *heads[1] = {0}, *effect;
    ps2_effect_world_view_t world = {
        .map = &map, .timestamp = 100, .tile_heads = heads, .tile_count = 1, .scale_x = 30, .scale_y = 15
    };
    ps2_effect_manager_t manager;
    ps2_graphic_t graphic = {.frame_duration = 0.5f, .frames = 10, .sound_id = -1};
    effect_clock_probe_t clock = {.timestamp = 123456};
    ps2_effect_emission_view_t view = {
        .clock = observe_effect_clock, .clock_context = &clock, .game_world_random = 32767
    };
    assert(ps2_func_260950(&manager, &world) == 1);
    effect = ps2_func_260AB0(&manager, &graphic, 65537, 0, -1, NAN, -1, -2, NULL);
    assert(effect != NULL && manager.active == effect && heads[0] == effect);
    assert(effect->x == 0 && effect->y == 0 && effect->z == 0);
    assert(effect->flags == 4 && effect->direction == 65537 && effect->timestamp == 100);
    assert(effect->frame_interval == 500 && effect->bucket == 6 && effect->f10 == 0);
    manager.cursor = 59;
    effect = ps2_func_260AB0(&manager, &graphic, 0, 0, 60, 0, 0, 0, NULL);
    assert(effect != NULL && effect->bucket == 59 && effect->f10 == 0);
    manager.cursor = 0;
    effect = ps2_func_260AB0(&manager, &graphic, 0, 0, 61, 0, 0, 0, NULL);
    assert(effect != NULL && effect->bucket == 1 && effect->f10 == 1);
    graphic.flags = 4;
    graphic.frame_duration = 1;
    manager.counter = 100;
    effect = ps2_func_260AB0(&manager, &graphic, 0, 0, -1, 0, 0, 0, &view);
    assert(effect != NULL && manager.counter == 0 && effect->timestamp == -9900 && effect->bucket == 1);
    graphic.flags = 0;
    assert(ps2_func_260AB0(&manager, &graphic, 0, 0x20, 60, 0, 0, 0, NULL) == NULL);
    clock.fail = 1;
    assert(ps2_func_260AB0(&manager, &graphic, 0, 0x20, 60, 0, 0, 0, &view) == NULL);
    clock.fail = 0;
    effect = ps2_func_260AB0(&manager, &graphic, 0, 0x20, 60, 0, 0, 0, &view);
    assert(effect != NULL && effect->timestamp == 123456 && effect->bucket == -1 && clock.calls == 2);
    assert(ps2_func_260AB0(&manager, &graphic, 0, 0, 121, 0, 0, 0, NULL) == NULL);
    assert(ps2_func_2612C0(&manager) == 1);
    ps2_effect_manager_release(&manager);
}

typedef struct {
    unsigned count;
    const ps2_graphic_t *graphic[4];
    int32_t direction[4], frame[4], x[4], y[4];
    int fail;
    uint8_t minimum_layer;
} graphic_group_probe_t;

static int observe_graphic_group(void *context, const ps2_graphic_t *graphic,
                                 int32_t direction, int32_t frame, int32_t x,
                                 int32_t y, uintptr_t render_argument,
                                 uint32_t draw_argument, uint8_t minimum_layer) {
    graphic_group_probe_t *probe = context;
    unsigned i = probe->count++;
    assert(i < 4 && render_argument == 123 && draw_argument == 456 &&
           minimum_layer == probe->minimum_layer);
    probe->graphic[i] = graphic;
    probe->direction[i] = direction;
    probe->frame[i] = frame;
    probe->x[i] = x;
    probe->y[i] = y;
    return probe->fail ? -1 : 0;
}

static void check_graphic_group_submission(void) {
    ps2_graphic_t parent = {.angles = 8, .layer = 11};
    ps2_graphic_t high = {.angles = 16, .layer = 20};
    ps2_graphic_t low = {.angles = 4, .layer = 10};
    const ps2_graphic_t *deltas[] = {&high, &low, &parent};
    ps2_graphic_delta_offset_t offsets[] = {
        {.x = -2, .y = 3, .direction = -1},
        {.x = 5, .y = -6, .direction = 3},
        {.x = 50, .y = 50, .direction = 4}
    };
    graphic_group_probe_t probe = {.minimum_layer = 15};
    ps2_graphic_draw_view_t view = {
        .draw_frame = observe_graphic_group, .context = &probe
    };
    assert(ps2_func_262570(&parent, 9, 7, 100, 200, 10, 20,
                           123, 456, 0x10F, &view) == 1);
    assert(probe.count == 1 && probe.direction[0] == 0 &&
           probe.frame[0] == 7 && probe.x[0] == 100 && probe.y[0] == 200);
    parent.layer = 10;
    assert(ps2_func_262570(&parent, 3, 7, 100, 200, 10, 20,
                           123, 456, 15, &view) == 1);
    assert(probe.x[1] == 10 && probe.y[1] == 20);
    parent.layer = 11;
    parent.deltas = deltas;
    parent.delta_offsets = offsets;
    parent.delta_count = parent.delta_capacity = 3;
    probe.count = 0;
    /* Original table order is high then low, with no implicit parent. */
    assert(ps2_func_262570(&parent, 3, 7, 100, 200, 10, 20,
                           123, 456, 15, &view) == 3);
    assert(probe.count == 2 && probe.graphic[0] == &high && probe.graphic[1] == &low);
    assert(probe.direction[0] == 6 && probe.direction[1] == 1);
    assert(probe.x[0] == 98 && probe.y[0] == 203 &&
           probe.x[1] == 15 && probe.y[1] == 14);
    assert(probe.frame[0] == 7 && probe.frame[1] == 7);
    probe.count = 0;
    assert(ps2_func_262570(&parent, -1, 7, 100, 200, 10, 20,
                           123, 456, 15, &view) == 3);
    assert(probe.count == 1 && probe.direction[0] == -2);
    probe.count = 0;
    offsets[0].x = 1;
    offsets[0].y = -1;
    assert(ps2_func_262570(&parent, 9, 7, INT32_MAX, INT32_MIN, 10, 20,
                           123, 456, 15, &view) == 3);
    assert(probe.count == 1 && probe.x[0] == INT32_MIN && probe.y[0] == INT32_MAX);
    offsets[0].direction = 2;
    assert(ps2_func_262570(&parent, 0, 7, 100, 200, 10, 20,
                           123, 456, 15, NULL) == 3);
    parent.delta_capacity = 2;
    assert(ps2_func_262570(&parent, 0, 7, 100, 200, 10, 20,
                           123, 456, 15, &view) == -1);
    parent.delta_capacity = 3;
    parent.angles = 0;
    offsets[0].direction = -1;
    assert(ps2_func_262570(&parent, 0, 7, 100, 200, 10, 20,
                           123, 456, 15, &view) == -1);
    parent.angles = 8;
    probe.count = 0;
    probe.fail = 1;
    assert(ps2_func_262570(&parent, 3, 7, 100, 200, 10, 20,
                           123, 456, 15, &view) == -1 && probe.count == 1);
    parent.deltas = NULL;
    assert(ps2_func_262570(&parent, 0, 0, 0, 0, 0, 0,
                           0, 0, 0, NULL) == -1);
}

typedef struct {
    int16_t world_player;
    int32_t view_player;
    const ps2_object_t *owner;
    int fail;
} sprite_owner_probe_t;

static int observe_sprite_owner(void *context, const ps2_object_t *owner,
                                 int16_t *world_player, int32_t *view_player) {
    sprite_owner_probe_t *probe = context;
    probe->owner = owner;
    if(probe->fail)
        return -1;
    *world_player = probe->world_player;
    *view_player = probe->view_player;
    return 0;
}

static void check_sprite_drawing(void) {
    ps2_graphic_t graphic = {.angles = 8, .frames = 8, .layer = 20, .sound_id = -1};
    ps2_sprite_t sprite = {.graphic = &graphic, .f04 = -3, .f06 = 7, .frame = 5};
    ps2_animated_sprite_t animated = {.base = sprite, .f18 = 2, .f19 = 1};
    ps2_object_t owner = {0};
    sprite_owner_probe_t perspective = {.world_player = 1, .view_player = 1};
    graphic_group_probe_t probe = {0};
    ps2_graphic_draw_view_t graphics = {
        .draw_frame = observe_graphic_group, .context = &probe
    };
    ps2_sprite_draw_view_t view = {
        .graphics = &graphics, .owner_view = observe_sprite_owner, .context = &perspective
    };
    assert(ps2_func_183460(&sprite, 0x10003, 100, 200, 10, 20,
                           123, 456, &owner, &view) == 1);
    assert(probe.count == 1 && probe.direction[0] == 3 && probe.frame[0] == 5 &&
           probe.x[0] == 97 && probe.y[0] == 207);
    graphic.layer = 10;
    assert(ps2_func_183460(&sprite, 3, 100, 200, 10, 20,
                           123, 456, &owner, &view) == 1);
    assert(probe.x[1] == 10 && probe.y[1] == 20);
    graphic.layer = 20;
    sprite.f04 = 1;
    sprite.f06 = -1;
    assert(ps2_func_183460(&sprite, 3, INT32_MAX, INT32_MIN, 10, 20,
                           123, 456, &owner, &view) == 1);
    assert(probe.x[2] == INT32_MIN && probe.y[2] == INT32_MAX);
    probe.count = 0;
    sprite.f0A = 1;
    perspective.view_player = 2;
    assert(ps2_func_183460(&sprite, 3, 100, 200, 10, 20,
                           123, 456, &owner, &view) == 1 && probe.count == 0);
    assert(perspective.owner == &owner);
    perspective.view_player = 1;
    assert(ps2_func_183460(&sprite, 3, 100, 200, 10, 20,
                           123, 456, &owner, &view) == 1 && probe.count == 1);
    assert(ps2_func_183460(&sprite, 3, 100, 200, 10, 20,
                           123, 456, NULL, NULL) == 1);
    assert(ps2_func_183460(&sprite, 3, 100, 200, 10, 20,
                           123, 456, &owner, NULL) == -1);
    perspective.fail = 1;
    assert(ps2_func_183460(&sprite, 3, 100, 200, 10, 20,
                           123, 456, &owner, &view) == -1);
    perspective.fail = 0;
    probe.count = 0;
    assert(ps2_func_183CC0(&animated, 0x10003, 100, 200, 10, 20,
                           123, 456, NULL, &view) == 1);
    assert(probe.count == 1 && probe.direction[0] == 3 && animated.f19 == 0);
    animated.base.f0A = 1;
    animated.f19 = 1;
    view.queue_mask = 1;
    assert(ps2_func_183CC0(&animated, 3, 100, 200, 10, 20,
                           123, 456, NULL, &view) == 1);
    assert(probe.count == 1 && animated.f19 == 0);
    animated.base.graphic = NULL;
    animated.f19 = 1;
    assert(ps2_func_183CC0(&animated, 3, 100, 200, 10, 20,
                           123, 456, NULL, NULL) == 1 && animated.f19 == 1);
}

static void check_sprite_draw_sound(void) {
    const ps2_sound_entry_t entry = {
        .sample = 20, .weight = 100, .filter_a = -1, .filter_b = -1
    };
    const ps2_sound_t sound = {1, &entry, 1};
    const ps2_sound_t *bank[] = {&sound};
    ps2_graphic_angle_sound_t events = {.events = {{2, 0}, {5, 0}, {-1, -1}}};
    ps2_graphic_t graphic = {
        .angles = 1, .frames = 8, .layer = 20, .sound_id = -1,
        .angle_sounds = 1, .sounds = &events, .sound_capacity = 1
    };
    ps2_animated_sprite_t animated = {
        .base = {.graphic = &graphic, .frame = 5}, .f18 = 2, .f19 = 3
    };
    sound_probe_t audio = {0};
    ps2_sound_view_t playback = {
        .set_levels = observe_sound_levels, .play = observe_sound_play, .context = &audio
    };
    ps2_graphic_sound_view_t sounds = {.sounds = bank, .sound_count = 1, .playback = &playback};
    graphic_group_probe_t probe = {0};
    ps2_graphic_draw_view_t graphics = {
        .draw_frame = observe_graphic_group, .context = &probe
    };
    ps2_sprite_draw_view_t view = {.graphics = &graphics, .sounds = &sounds};
    assert(ps2_func_183CC0(&animated, 0x10000, 100, 200, 10, 20,
                           123, 456, NULL, &view) == 1);
    assert(audio.calls == 2 && audio.sample == 20 && animated.f19 == 0);
    assert(ps2_func_183CC0(&animated, 0x10000, 100, 200, 10, 20,
                           123, 456, NULL, &view) == 1 && audio.calls == 2);
    animated.f19 = 1;
    view.queue_mask = 1;
    assert(ps2_func_183CC0(&animated, 0, 100, 200, 10, 20,
                           123, 456, NULL, &view) == 1 && audio.calls == 2 && animated.f19 == 0);
    animated.f19 = 1;
    view.queue_mask = 0;
    audio.fail_play = 1;
    assert(ps2_func_183CC0(&animated, 0, 100, 200, 10, 20,
                           123, 456, NULL, &view) == -1 && animated.f19 == 1);
}

static void check_sprite_list_drawing(void) {
    ps2_sprite_node_pool_t *pool = calloc(1, sizeof(*pool));
    ps2_graphic_t graphic = {.angles = 8, .frames = 8, .layer = 20, .sound_id = -1};
    ps2_sprite_t first = {.graphic = &graphic, .f04 = -3, .f06 = 7, .frame = 5};
    ps2_sprite_t last = {.graphic = &graphic, .frame = 2};
    ps2_animated_sprite_t second = {
        .base = {.graphic = &graphic, .frame = 6}, .f18 = 2, .f19 = 1
    };
    graphic_group_probe_t probe = {0};
    ps2_graphic_draw_view_t graphics = {
        .draw_frame = observe_graphic_group, .context = &probe
    };
    ps2_sprite_draw_view_t view = {.graphics = &graphics};
    ps2_sprite_list_t list = {0};
    assert(ps2_func_1829F0(&list, NULL, 0, 0, 0, 0, 0, 0, 0, NULL) == 1);
    assert(pool != NULL && ps2_func_183150(pool) == 1);
    ps2_sprite_node_t *a = ps2_func_1831B0(pool);
    ps2_sprite_node_t *b = ps2_func_1831B0(pool);
    ps2_sprite_node_t *c = ps2_func_1831B0(pool);
    assert(a != NULL && b != NULL && c != NULL);
    list.head = a;
    *a = (ps2_sprite_node_t){.sprite = &first, .next = b, .order = 60, .flags = 2};
    *b = (ps2_sprite_node_t){.sprite = &second.base, .next = c, .order = 60, .animated = 1};
    *c = (ps2_sprite_node_t){.sprite = &last, .order = 80};
    assert(ps2_func_1829F0(&list, pool, 0x10003, 0x10064, 0x100c8, 0x1000a, 0x10014,
                           123, 456, &view) == 1);
    assert(probe.count == 2 && probe.frame[0] == 5 && probe.frame[1] == 2 &&
           probe.direction[0] == 3 && probe.x[0] == 97 && probe.y[0] == 207 &&
           second.f19 == 1);
    probe.count = 0;
    graphic.layer = 10;
    assert(ps2_func_1829F0(&list, pool, 3, 100, 200, 0x1000a, 0x10014,
                           123, 456, &view) == 1);
    assert(probe.x[0] == 10 && probe.y[0] == 20);
    graphic.layer = 20;
    first.f0A = 1;
    probe.count = 0;
    assert(ps2_func_1829F0(&list, pool, 3, 100, 200, 10, 20,
                           123, 456, &view) == 1);
    assert(probe.count == 1 && probe.frame[0] == 2 && second.f19 == 1);
    a->flags = 0;
    probe.count = 0;
    assert(ps2_func_1829F0(&list, pool, 3, 100, 200, 10, 20,
                           123, 456, &view) == 1);
    assert(probe.count == 2 && probe.frame[0] == 6 && probe.frame[1] == 2 && second.f19 == 0);
    c->next = c;
    c->flags = 2;
    probe.count = 0;
    assert(ps2_func_1829F0(&list, pool, 3, 100, 200, 10, 20,
                           123, 456, &view) == -1);
    c->next = NULL;
    assert(ps2_func_1829F0(&list, NULL, 3, 100, 200, 10, 20,
                           123, 456, &view) == -1);
    free(pool);
}

static void check_sprites(void) {
    ps2_graphic_t low = {.layer = 5}, high = {.layer = 6};
    const ps2_graphic_t *children[] = {&high, &low, NULL};
    ps2_graphic_t composite = {.layer = 5, .delta_count = 1, .deltas = children,
                               .delta_capacity = 3};
    const ps2_graphic_t *nested[] = {&composite};
    ps2_graphic_t outer = {.layer = 6, .delta_count = 1, .deltas = nested,
                           .delta_capacity = 1};
    ps2_animated_sprite_t sprite = {0};
    ps2_animated_sprite_pool_t *pool = malloc(sizeof(*pool));
    ps2_graphic_t animation = {.frames = 31, .flags = 4, .frame_duration = -1};
    assert(pool != NULL);
    assert(ps2_func_2634A0(&composite) == 0); /* Ignore own layer with deltas. */
    composite.delta_count = 2;
    assert(ps2_func_2634A0(&composite) == 1 && ps2_func_2634A0(&outer) == 1);
    composite.layer = 6;
    assert(ps2_func_2634A0(&outer) == 0); /* Do not recurse into composite. */
    composite.delta_count = 3;
    assert(ps2_func_2634A0(&composite) == 1); /* Short circuit before NULL. */
    children[1] = &high;
    assert(ps2_func_2634A0(&composite) == -1);
    composite.delta_count = 1;
    composite.delta_capacity = 0;
    assert(ps2_func_2634A0(&composite) == -1);
    composite.deltas = NULL;
    composite.layer = 5;
    assert(ps2_func_2634A0(&composite) == 1);
    assert(ps2_func_183740(&sprite.base) == 0);
    sprite.base.active = 7;
    ps2_func_119858(15134);
    assert(ps2_func_183780(&sprite, &animation) == 1);
    assert(sprite.base.frame == 31 && sprite.f18 == 31); /* Original count edge. */
    assert(sprite.base.kind == 2 && sprite.base.active == 7);
    assert(sprite.frame_duration == 0.001f && sprite.f1B == 1);
    animation.frame_duration = 0.0001f;
    ps2_func_119858(1);
    assert(ps2_func_183780(&sprite, &animation) == 1 && sprite.base.frame == 0);
    assert(ps2_func_119868() == 1103527590); /* Positive duration consumes no RNG. */
    memset(pool, 0xA5, sizeof(*pool));
    assert(ps2_func_1841B0(pool) == 1);
    assert(pool->sprites[0].f14 == UINT32_C(0xA5A5A5A5));
    assert(ps2_func_184210(pool, &animation) == &pool->sprites[0]);
    for(unsigned i = 0; i < PS2_ANIMATED_SPRITE_COUNT; ++i)
        pool->sprites[i].base.active = 1;
    assert(ps2_func_184210(pool, &animation) == NULL);
    assert(ps2_func_183920(&pool->sprites[5999]) == 1);
    assert(ps2_func_184210(pool, &animation) == &pool->sprites[5999]);
    assert(ps2_func_183920(&pool->sprites[17]) == 1);
    assert(ps2_func_184210(pool, &animation) == &pool->sprites[17]);
    assert(ps2_func_184210(pool, NULL) == NULL);
    free(pool);
}

static void check_sprite_animation(void) {
    ps2_graphic_t graphic = {.frames = 4, .flags = 1, .frame_duration = 0.25f};
    ps2_animated_sprite_t sprite = {0};
    assert(ps2_func_183780(&sprite, &graphic) == 1);
    assert(ps2_func_1839D0(&sprite, 0.125f, 0) == 1 && sprite.base.frame == 0);
    assert(sprite.f19 == 0 && sprite.f10 == 0.125f);
    assert(ps2_func_1839D0(&sprite, 0.125f, 0) == 1 && sprite.base.frame == 1);
    assert(sprite.f19 == 1 && sprite.f18 == 0 && sprite.f10 == 0);
    assert(ps2_func_1839D0(&sprite, 1, 0) == 1 && sprite.base.frame == 1);
    assert(sprite.f1A == 1 && sprite.f1B == 1);
    graphic.flags = 9;
    assert(ps2_func_1839D0(&sprite, 1, 0) == 1 && sprite.base.frame == 3);
    assert(sprite.f1A == 1 && sprite.f1B == 0);
    assert(ps2_func_1839D0(&sprite, 3, 0) == 1 && sprite.base.frame == 3);
    assert(sprite.f19 == 0 && sprite.f1A == 0 && sprite.f10 == 0);

    graphic.flags = 1;
    graphic.frames = 3;
    graphic.frame_duration = 0.5f;
    graphic.replay_delay = 1.25f;
    assert(ps2_func_183780(&sprite, &graphic) == 1);
    assert(ps2_func_1839D0(&sprite, 1.5f, 0) == 1);
    assert(sprite.base.frame == 2 && sprite.f1B == 2 && sprite.f1A == 0);
    assert(sprite.frame_duration == 1.25f);
    assert(ps2_func_1839D0(&sprite, 1.25f, 0) == 1);
    assert(sprite.base.frame == 0 && sprite.f1B == 1 && sprite.f1A == 1);
    assert(sprite.frame_duration == 0.5f);

    graphic.frames = 4;
    graphic.replay_delay = 0;
    graphic.frame_duration = 0.25f;
    graphic.speed_multiplier = 2;
    assert(ps2_func_183780(&sprite, &graphic) == 1);
    assert(ps2_func_1839D0(&sprite, 0.25f, 1) == 1 && sprite.base.frame == 0);
    assert(sprite.frame_duration == 0.5f);
    assert(ps2_func_1839D0(&sprite, 0.25f, 1) == 1 && sprite.base.frame == 1);
    assert(ps2_func_1839D0(&sprite, 1, 0) == 1 && sprite.base.frame == 1);
    assert(sprite.f19 == 1 && sprite.f1A == 0 && sprite.f10 == 0);

    graphic.speed_multiplier = 0;
    graphic.frames = 0;
    assert(ps2_func_183780(&sprite, &graphic) == 1);
    assert(ps2_func_1839D0(&sprite, 0.25f, 0) == -1);
    graphic.frames = 2;
    graphic.frame_duration = 1;
    assert(ps2_func_183780(&sprite, &graphic) == 1);
    assert(ps2_func_1839D0(&sprite, 2147483648.0f, 0) == -1);
    assert(ps2_func_183780(&sprite, &graphic) == 1);
    sprite.frame_duration = 0;
    assert(ps2_func_1839D0(&sprite, 1, 0) == -1);
    sprite.base.graphic = NULL;
    sprite.base.frame = 99;
    sprite.f10 = 3;
    assert(ps2_func_1839D0(&sprite, 1, 0) == 1);
    assert(sprite.base.frame == 99 && sprite.f10 == 3 && sprite.f19 == 0 && sprite.f1A == 0);
}

static void check_sprite_lists(void) {
    ps2_sprite_node_pool_t *pool = malloc(sizeof(*pool));
    ps2_object_registry_t *registry = calloc(1, sizeof(*registry));
    ps2_scn_tile_t tiles[9], expected[9];
    ps2_scn_map_t map = {3, 3, tiles};
    ps2_object_player_t player = {.registry = registry};
    ps2_object_master_t master = {.size_x = 0.5f, .size_y = 0.5f, .size_z = 1};
    ps2_object_t owner = {.master = &master, .owner = &player, .pool_type = 20,
                          .x = 1.25f, .y = 1.5f};
    ps2_graphic_t low = {.layer = 2, .frames = 3, .flags = 1, .frame_duration = 0.25f};
    ps2_graphic_t high = {.layer = 7};
    ps2_sprite_t first = {.graphic = &low, .active = 1}, last = {.graphic = &high, .active = 1};
    ps2_animated_sprite_t animated = {0};
    ps2_sprite_node_t *a, *b, *c;
    ps2_sprite_list_t list = {.owner = &owner};
    assert(pool != NULL && registry != NULL);
    assert(ps2_func_183150(pool) == 1);
    a = ps2_func_1831B0(pool);
    b = ps2_func_1831B0(pool);
    c = ps2_func_1831B0(pool);
    assert(a != NULL && b != NULL && c != NULL);
    assert(ps2_func_183780(&animated, &low) == 1);
    animated.base.active = 1;
    a->sprite = &first;
    a->next = b;
    a->extra_refs = 1;
    b->sprite = &animated.base;
    b->animated = b->flags = 1;
    b->next = c;
    c->sprite = &last;
    c->next = NULL;
    list.head = a;
    memset(tiles, 0x31, sizeof(tiles));
    memcpy(expected, tiles, sizeof(tiles));
    assert(ps2_func_1827B0(&list, pool, &low) == 1);
    assert(list.head == a && a->extra_refs == 0 && first.active == 1);
    assert(memcmp(tiles, expected, sizeof(tiles)) == 0);
    registry->map = &map;
    for(int y = 0; y < 3; ++y) {
        for(int x = 0; x < 2; ++x) {
            expected[y * 3 + x].f07 = 0xCC;
            expected[y * 3 + x].f0A = 0;
        }
    }
    assert(ps2_func_1827B0(&list, pool, &low) == 1);
    assert(list.head == b && first.active == 0 && animated.base.active == 1);
    assert(pool->free_head == a && memcmp(tiles, expected, sizeof(tiles)) == 0);
    b->extra_refs = 255;
    assert(ps2_func_182890(&list, pool, 0.75f, 0) == 1);
    assert(list.head == c && animated.base.active == 0 && b->extra_refs == 255);
    assert(pool->free_head == b && b->next == a);
    registry->map = NULL;
    assert(ps2_func_1827B0(&list, pool, &high) == 1);
    assert(list.head == NULL && last.active == 0 && pool->free_head == c);
    assert(ps2_func_182890(&list, pool, 1, 0) == 1);
    assert(ps2_func_1824A0(&list, pool) == 1 && pool->free_head == c);

    a = ps2_func_1831B0(pool);
    b = ps2_func_1831B0(pool);
    c = ps2_func_1831B0(pool);
    assert(a != NULL && b != NULL && c != NULL);
    first.active = last.active = 1;
    assert(ps2_func_183780(&animated, &low) == 1);
    animated.base.active = 1;
    *a = (ps2_sprite_node_t){.sprite = &first, .next = b, .flags = 1};
    *b = (ps2_sprite_node_t){.sprite = &animated.base, .next = c, .animated = 1, .flags = 1};
    *c = (ps2_sprite_node_t){.sprite = &last};
    list.head = a;
    registry->map = &map;
    assert(ps2_func_182890(&list, pool, 0.75f, 0) == 1);
    /* Original flag-1 cursor skips the static survivor without releasing it. */
    assert(list.head == c && first.active == 1 && a->next == b);
    assert(animated.base.active == 0 && pool->free_head == b);
    a->next = NULL;
    c->extra_refs = 255;
    assert(ps2_func_1825D0(&list, pool, a) == 1);
    assert(list.head == a && list.owner == &owner && last.active == 0 && first.active == 1);
    assert(pool->free_head == c && c->extra_refs == 255);
    assert(ps2_func_1824A0(&list, pool) == 1);
    assert(list.head == NULL && list.owner == &owner && first.active == 0);
    c = ps2_func_1831B0(pool);
    assert(c == a);
    b = pool->free_head;
    list.head = c;
    c->sprite = &animated.base;
    c->animated = 1;
    animated.frame_duration = 0;
    animated.f1B = 1;
    assert(ps2_func_182890(&list, pool, 1, 0) == -1);
    assert(list.head == c && pool->free_head == b);
    {
        ps2_sprite_node_t foreign = {.sprite = &first};
        list.head = &foreign;
        assert(ps2_func_1827B0(&list, pool, &low) == -1 && list.head == &foreign);
        assert(ps2_func_182890(&list, pool, 1, 0) == -1 && list.head == &foreign);
        assert(ps2_func_1824A0(&list, pool) == -1 && list.head == &foreign);
        list.head = NULL;
        assert(ps2_func_1825D0(&list, pool, &foreign) == -1 && list.head == NULL);
    }
    {
        ps2_static_sprite_pool_t *statics = calloc(1, sizeof(*statics));
        ps2_animated_sprite_pool_t *animated_pool = calloc(1, sizeof(*animated_pool));
        const ps2_sprite_creation_view_t creation = {statics, animated_pool, pool, NULL};
        const ps2_graphic_t middle = {.layer = 7, .sound_id = -1};
        const ps2_graphic_t missing_sound = {.layer = 7, .sound_id = 0};
        assert(statics != NULL && animated_pool != NULL);
        assert(ps2_func_183150(pool) == 1);
        list.owner = NULL;
        high.sound_id = -1;
        pool->nodes[0].extra_refs = 254;
        assert(ps2_func_182610(&list, &creation, &high, 316, 65535, -32769, 0) == 1);
        a = list.head;
        assert(a->order == 60 && a->sprite->f04 == -1 && a->sprite->f06 == 32767);
        assert(a->extra_refs == 254 && a->animated == 0);
        assert(ps2_func_182610(&list, &creation, &low, -1, 3, 4, 0) == 1);
        assert(a->next != NULL && a->next->order == 255 && a->next->animated == 1);
        assert(ps2_func_182610(&list, &creation, &middle, 60, 5, 6, 0) == 1);
        assert(list.head != a && list.head->next == a);
        assert(ps2_func_182610(&list, &creation, &high, 0, 0, 0, 0) == 1 && a->extra_refs == 255);
        assert(ps2_func_182610(&list, &creation, &high, 0, 0, 0, 0) == 1 && a->extra_refs == 0);
        assert(a->order == 60 && a->sprite->f04 == -1 && a->sprite->f06 == 32767);
        assert(ps2_func_1827B0(&list, pool, &high) == 1);
        a->extra_refs = 13;
        assert(ps2_func_182610(&list, &creation, &high, 20, 7, 8, 0) == 1);
        assert(list.head == a && a->extra_refs == 13 && a->sprite->f04 == 7);
        assert(ps2_func_1824A0(&list, pool) == 1 && list.head == NULL);
        a = pool->free_head;
        assert(ps2_func_182610(&list, &creation, &missing_sound, 0, 0, 0, 0) == -1);
        assert(list.head == NULL && pool->free_head == a);
        assert(statics->sprites[0].active == 1 && statics->sprites[0].graphic == &missing_sound);
        statics->sprites[0].f04 = -7;
        assert(ps2_func_184070(statics) == 1);
        assert(statics->sprites[0].active == 0 && statics->sprites[0].f04 == -7);
        assert(ps2_func_182610(NULL, NULL, NULL, 0, 0, 0, 0) == 1);
        {
            const ps2_object_vtable_t graphics_methods = {.refresh_heading = ps2_func_1DCF10};
            const ps2_graphic_t *graphics[2] = {&high, &low};
            const ps2_object_graphic_view_t change = {&creation, graphics, 2};
            owner.vtable = &graphics_methods;
            owner.sprites = &list;
            owner.heading = 4;
            high.angles = 8;
            master.standing_graphic_id = 0;
            assert(ps2_func_2673D0(&owner, &change, &low) == 1);
            assert(owner.graphic == &low && owner.previous_graphic == NULL && owner.heading == 0);
            assert(ps2_func_1DC9D0(&owner, &change, NULL) == 1);
            assert(owner.graphic == &high && owner.previous_graphic == &low && owner.heading == 7);
            owner.heading = 4;
            assert(ps2_func_1DC9D0(&owner, &change, &high) == 1 && owner.heading == 4);
            master.unit_class = 27;
            assert(ps2_func_26EE70(&owner, &creation) == 1 && owner.heading == 4);
            master.unit_class = 0;
            assert(ps2_func_26EE70(&owner, &creation) == 1 && owner.heading == 7);
            owner.flags |= 0x100;
            master.f15C = -1;
            assert(ps2_func_279060(&owner, NULL, &high) == 1);
            assert((owner.flags & 0x100) && owner.heading == 7);
            assert(ps2_func_279060(&owner, &change, &low) == -1);
            assert(owner.graphic == &high && (owner.flags & 0x100));
            master.f15C = 0;
            assert(ps2_func_279060(&owner, &change, &low) == 1);
            assert(!(owner.flags & 0x100) && owner.heading == 7);
            assert(owner.graphic == &low && owner.previous_graphic == &high);
            assert(ps2_func_279060(&owner, &change, NULL) == 1);
            assert(owner.graphic == &high && owner.heading == 7);
            assert(ps2_func_1824A0(&list, pool) == 1);
            owner.sprites = NULL;
            owner.vtable = NULL;
        }
        free(animated_pool);
        free(statics);
    }
    free(pool);
    free(registry);
}

static void check_sprite_clone_and_destruction(void) {
    ps2_sprite_node_pool_t *nodes = calloc(1, sizeof(*nodes));
    ps2_static_sprite_pool_t *statics = calloc(1, sizeof(*statics));
    ps2_animated_sprite_pool_t *animated = calloc(1, sizeof(*animated));
    ps2_sprite_creation_view_t view = {statics, animated, nodes, NULL};
    ps2_graphic_t moving = {.flags = 1, .frames = 4, .frame_duration = 0.25f, .sound_id = -1};
    ps2_graphic_t still = {.sound_id = -1};
    ps2_sprite_list_t source = {0}, destination = {0};
    ps2_sprite_node_t *copy, *head, *duplicate;
    ps2_object_t object = {.graphic = &moving, .sprites = &source};
    assert(nodes != NULL && statics != NULL && animated != NULL);
    assert(ps2_func_183150(nodes) == 1);
    assert(ps2_func_182610(&source, &view, &moving, 9, -7, 23, 0) == 1);
    assert(ps2_func_182610(&source, &view, &still, 3, 5, -6, 0) == 1);
    duplicate = ps2_func_1831B0(nodes);
    assert(duplicate != NULL);
    duplicate->sprite = &ps2_func_184210(animated, &moving)->base;
    duplicate->animated = 1;
    duplicate->order = 9;
    duplicate->next = NULL;
    source.head->next->next = duplicate;
    assert(ps2_func_183F10((ps2_animated_sprite_t *)duplicate->sprite, 42) == 1);
    assert(ps2_func_2684B0(&object, &view) == 0);
    assert(ps2_func_268470(&object, &view, 0x123) == 1);
    assert(ps2_func_2684B0(&object, &view) == 0x23 && source.head->sprite->frame == 0);
    assert(source.head->next->sprite->frame == 0x23 && duplicate->sprite->frame == 0x23);
    assert(((ps2_animated_sprite_t *)source.head->next->sprite)->f18 == 0x23 &&
           ((ps2_animated_sprite_t *)duplicate->sprite)->f18 == 0x23);
    assert(ps2_func_182D20(&source, nodes, NULL) == 0);
    head = source.head;
    assert(ps2_func_182550(&source, &view, &source.head) == -1 && source.head == head);
    nodes->free_head->next->extra_refs = 254;
    assert(ps2_func_182550(&source, &view, &copy) == 1);
    assert(source.head == head && copy != head && copy->sprite->graphic == &still);
    assert(copy->sprite->f04 == 5 && copy->sprite->f06 == -6);
    assert(copy->next->sprite->graphic == &moving && copy->next->next == NULL);
    assert(copy->next->extra_refs == 255 && copy->next->sprite->frame == 0);
    assert(copy->next->sprite->f04 == -7 && copy->next->sprite->f06 == 23);
    assert(ps2_func_1825D0(&destination, nodes, copy) == 1);
    assert(ps2_func_1820F0(&destination, nodes, 65536) == 1 &&
           destination.head == NULL && destination.owner == NULL);
    {
        ps2_sprite_node_t foreign = {0}, *saved = head->next;
        head->next = &foreign;
        assert(ps2_func_182550(&source, &view, &copy) == -1);
        assert(source.head == head && copy != NULL && copy->next == NULL);
        destination.head = copy;
        assert(ps2_func_1820F0(&destination, nodes, -1) == 1);
        source.head = &foreign;
        source.owner = &object;
        assert(ps2_func_1820F0(&source, nodes, 0) == -1 &&
               source.head == &foreign && source.owner == &object);
        source.head = head;
        source.owner = NULL;
        head->next = saved;
    }
    assert(ps2_func_1820F0(&source, nodes, 0x8000) == 1);
    assert(source.head == NULL && source.owner == NULL);
    {
        ps2_sprite_list_t *owned = ps2_func_2641D0(NULL);
        assert(owned != NULL);
        assert(ps2_func_182610(owned, &view, &moving, 1, 0, 0, 0) == 1);
        assert(ps2_func_1820F0(owned, nodes, 65537) == 1);
    }
    assert(ps2_func_1820F0(NULL, NULL, 1) == 1);
    copy = duplicate;
    assert(ps2_func_182550(&source, NULL, &copy) == 1 && copy == NULL);
    object.graphic = NULL;
    assert(ps2_func_268470(&object, NULL, -1) == 1 &&
           ps2_func_2684B0(&object, NULL) == 0);
    object.graphic = &moving;
    object.sprites = NULL;
    assert(ps2_func_268470(&object, NULL, -1) == 1 &&
           ps2_func_2684B0(&object, NULL) == 0);
    free(animated);
    free(statics);
    free(nodes);
}

static void check_sprite_nodes(void) {
    ps2_sprite_node_pool_t *pool = malloc(sizeof(*pool));
    ps2_sprite_node_t foreign = {0};
    ps2_sprite_t sprite = {0};
    assert(pool != NULL);
    memset(pool, 0xA5, sizeof(*pool));
    assert(ps2_func_183150(pool) == 1);
    assert(pool->nodes[0].sprite == NULL && pool->nodes[0].flags == 0);
    for(unsigned i = 0; i < PS2_SPRITE_NODE_COUNT; ++i)
        assert(ps2_func_1831B0(pool) == &pool->nodes[i]);
    assert(ps2_func_1831B0(pool) == NULL);
    pool->nodes[17].sprite = &sprite;
    pool->nodes[17].extra_refs = 123;
    assert(ps2_func_183210(pool, &pool->nodes[17]) == 1);
    assert(ps2_func_183210(pool, &pool->nodes[9999]) == 1);
    assert(ps2_func_1831B0(pool) == &pool->nodes[9999]);
    assert(ps2_func_1831B0(pool) == &pool->nodes[17]);
    assert(pool->nodes[17].sprite == &sprite && pool->nodes[17].extra_refs == 123);
    assert(ps2_func_183210(pool, &foreign) == -1 && pool->free_head == NULL);
    assert(ps2_func_183210(NULL, NULL) == 1);
    assert(ps2_func_183150(pool) == 1);
    assert(pool->nodes[17].sprite == NULL && pool->nodes[17].extra_refs == 0);
    assert(pool->nodes[9999].next == NULL);
    free(pool);
}

static int pool_destroyed, pool_recycled;
static ps2_object_t *pool_last_object;

static void pool_destroy(ps2_object_t *self, int mode) {
    assert(mode == 1 && self->pool_type != 0);
    pool_last_object = self;
    ++pool_destroyed;
}

static void pool_recycle(ps2_object_t *self) {
    assert(self->pool_type != 0);
    pool_last_object = self;
    ++pool_recycled;
}

static void pool_initialize(ps2_object_t *self, const ps2_object_master_t *master,
                            ps2_object_player_t *owner, int mode,
                            float x, float y, float z) {
    assert(mode == 1 && (self->pool_type == 20 || self->pool_type == 80));
    pool_last_object = self;
    self->master = master;
    self->owner = owner;
    self->hitpoints = 1.0f;
    self->state = 0;
    self->construction = 0.0f;
    object_fixture.x = x;
    object_fixture.y = y;
    object_fixture.z = z;
    ++object_fixture.calls;
}

static const ps2_object_vtable_t pool_vtable = {
    .set_state = object_set_state, .set_angle = object_angle,
    .destroy = pool_destroy, .recycle = pool_recycle, .initialize = pool_initialize
};

static void check_pooled_factories(ps2_object_pool_t *pool) {
    ps2_object_master_t master = {
        .type = 20, .hitpoints = 100, .build_time = 20, .create = ps2_func_1C2DC0
    };
    const ps2_object_master_t *masters[84] = {0};
    ps2_object_player_t player = {
        .master_count = 84, .master = masters, .objects = {.capacity = 1}, .pool = pool
    };
    ps2_object_t *a, *b;
    ps2_func_366F90(pool);
    memset(&object_fixture, 0, sizeof(object_fixture));
    ps2_object_pool_normal_slot(pool, (size_t)(0))->vtable = ps2_object_pool_normal_slot(pool, (size_t)(1))->vtable = &pool_vtable;
    a = ps2_func_1C2DC0(&master, &player, 1.25f, 2.5f, 0.75f);
    assert(a == ps2_object_pool_normal_slot(pool, (size_t)(0)) && pool_last_object == a && a->pool_type == 20);
    assert(a->master == &master && a->owner == &player && object_fixture.calls == 1);
    assert(object_fixture.x == 1.25f && object_fixture.y == 2.5f && object_fixture.z == 0.75f);
    master.type = 80;
    b = ps2_func_2D5E60(&master, &player, 4.0f, 5.0f, 0.0f);
    assert(b == ps2_object_pool_normal_slot(pool, (size_t)(1)) && pool_last_object == b && b->pool_type == 80);
    assert(object_fixture.calls == 2 && pool->next == 2 && pool->remaining == 3798);
    player.objects.count = 1;
    assert(ps2_func_2D5E60(&master, &player, 0, 0, 0) == NULL);
    player.objects.count = 2;
    assert(ps2_func_1C2DC0(&master, &player, 0, 0, 0) == NULL);
    assert(pool->next == 2 && object_fixture.calls == 2);
    player.objects.count = 0;
    ps2_object_pool_normal_slot(pool, (size_t)(2))->vtable = NULL;
    assert(ps2_func_2D5E60(&master, &player, 0, 0, 0) == NULL);
    assert(pool->next == 2 && pool->remaining == 3798 && ps2_object_pool_normal_slot(pool, (size_t)(2))->pool_type == 0);
    ps2_object_pool_normal_slot(pool, (size_t)(2))->vtable = &pool_vtable;
    masters[83] = &master;
    master.create = ps2_func_2D5E60;
    b = ps2_func_2DCC30(&player, 83, 2, 1, 2, 0, 1.25f);
    assert(b == ps2_object_pool_normal_slot(pool, (size_t)(2)) && object_fixture.calls == 3);
    assert(b->hitpoints == 100.0f && b->construction == 20.0f && b->state == 2);
    assert(object_fixture.angle == 1.25f);
    assert(ps2_func_367470(pool, a) == 0);
    a->vtable = NULL;
    assert(ps2_func_1C2DC0(&master, &player, 0, 0, 0) == NULL);
    assert(a->pool_type == 0 && pool->next == 3 && pool->recycled == 1);
    assert(pool->remaining == 3798 && object_fixture.calls == 3);
}

static void check_object_pools(void) {
    ps2_object_pool_t *pool = calloc(1, sizeof(*pool));
    ps2_object_t *a, *b;
    ps2_object_t foreign = {.vtable = &pool_vtable, .pool_type = 80};
    int i, destroyed, recycled;
    assert(pool != NULL);
    ps2_object_pool_normal_slot(pool, (size_t)(0))->hitpoints = 123.0f;
    ps2_object_pool_normal_slot(pool, (size_t)(0))->vtable = &pool_vtable;
    ps2_func_366F90(pool);
    a = ps2_func_367230(pool, 80);
    b = ps2_func_367230(pool, 20);
    assert(a == ps2_object_pool_normal_slot(pool, (size_t)(0)) && b == ps2_object_pool_normal_slot(pool, (size_t)(1)));
    assert(a->hitpoints == 123.0f && a->vtable == &pool_vtable);
    assert(a->pool_type == 80 && b->pool_type == 20);
    b->vtable = &pool_vtable;
    assert(pool->next == 2 && pool->remaining == 3798 && pool->recycled == 0);
    assert(ps2_func_367470(pool, b) == 0 && pool_last_object == b);
    assert(ps2_func_367470(pool, a) == 0 && pool_last_object == a);
    assert(pool_recycled == 2 && pool_destroyed == 0);
    assert(pool->next == 2 && pool->remaining == 3800 && pool->recycled == 2);
    assert(ps2_func_367230(pool, 30) == a); /* lowest free slot, not release order */
    assert(ps2_func_367230(pool, 40) == b);
    assert(pool->next == 2 && pool->remaining == 3798 && pool->recycled == 0);

    ps2_func_366F90(pool);
    assert(a->hitpoints == 123.0f && a->vtable == &pool_vtable);
    assert(pool_recycled == 2); /* reset is not shutdown/destruction */
    for(i = 0; i < PS2_POOL_NORMAL_COUNT; ++i)
        assert(ps2_func_367230(pool, 80) == ps2_object_pool_normal_slot(pool, (size_t)(i)));
    assert(ps2_func_367230(pool, 80) == NULL && pool->remaining == 0);
    a = ps2_object_pool_normal_slot(pool, (size_t)(PS2_POOL_NORMAL_COUNT - 1));
    a->vtable = &pool_vtable;
    assert(ps2_func_367470(pool, a) == 0);
    assert(pool->next == 3800 && pool->remaining == 1 && pool->recycled == 1);
    assert(ps2_func_367230(pool, 20) == a && a->pool_type == 20);
    assert(ps2_func_367230(pool, 20) == NULL && pool->remaining == 0);

    ps2_func_366F90(pool);
    for(i = 0; i < PS2_POOL_TYPE10_COUNT; ++i)
        assert(ps2_func_367230(pool, 10) == ps2_object_pool_type10_slot(pool, (size_t)(i)));
    assert(pool->next == 0 && pool->remaining == 3800);
    a = ps2_func_367230(pool, 10);
    assert(a == ps2_object_pool_normal_slot(pool, (size_t)(0)) && a->pool_type == 10);
    a->vtable = &pool_vtable;
    destroyed = pool_destroyed;
    recycled = pool_recycled;
    assert(ps2_func_367470(pool, a) == 0 && pool_recycled == recycled + 1);
    assert(pool_destroyed == destroyed); /* overflow type 10 uses vt+0x398 */
    b = ps2_object_pool_type10_slot(pool, (size_t)(123));
    b->vtable = &pool_vtable;
    assert(ps2_func_367470(pool, b) == 0 && pool_destroyed == destroyed + 1);
    assert(ps2_func_367230(pool, 10) == b && pool->recycled == 1);

    for(i = 0; i < PS2_POOL_TYPE60_COUNT; ++i)
        assert(ps2_func_367230(pool, 60) == &pool->type60[i]);
    assert(ps2_func_367230(pool, 60) == NULL);
    for(i = 0; i < PS2_POOL_TYPE25_COUNT; ++i)
        assert(ps2_func_367230(pool, 25) == ps2_object_pool_type25_slot(pool, i));
    assert(ps2_func_367230(pool, 25) == NULL);
    assert(pool->next == 1 && pool->remaining == 3800 && pool->recycled == 1);
    a = &pool->type60[42];
    b = ps2_object_pool_type25_slot(pool, 17);
    a->vtable = b->vtable = &pool_vtable;
    assert(ps2_func_367470(pool, a) == 0 && ps2_func_367230(pool, 60) == a);
    assert(ps2_func_367470(pool, b) == 0 && ps2_func_367230(pool, 25) == b);
    assert(ps2_func_367470(pool, b) == 0);
    destroyed = pool_destroyed;
    recycled = pool_recycled;
    assert(ps2_func_367470(pool, b) == -1);
    assert(ps2_func_367470(pool, &foreign) == -1);
    assert(ps2_func_367470(pool, NULL) == 0);
    assert(pool_destroyed == destroyed && pool_recycled == recycled);

    ps2_func_366F90(pool);
    a = ps2_func_367230(pool, 80);
    a->vtable = NULL;
    assert(ps2_func_367470(pool, a) == -1);
    assert(a->pool_type == 80 && pool->next == 1 && pool->remaining == 3799);
    assert(pool->recycled == 0);
    check_pooled_factories(pool);
    ps2_object_pool_release(pool);
    free(pool);
}

static void check_object_registry(void) {
    ps2_object_registry_t *registry = malloc(sizeof(*registry));
    ps2_object_t a = {0}, b = {0};
    int i;
    assert(registry != NULL);
    ps2_object_registry_init(registry);
    assert(ps2_func_332EA0(registry) == 0);
    assert(registry->objects[0] == NULL); /* selection is not registration */
    assert(ps2_func_332EA0(registry) == 1);
    registry->objects[2] = &a;
    registry->objects[3] = &b;
    assert(ps2_func_332EA0(registry) == 4 && registry->cursor == 5);
    assert(ps2_func_332E60(registry, 2) == &a);
    assert(ps2_func_332E60(registry, 3) == &b);
    assert(ps2_func_332E60(registry, 4) == NULL);
    assert(ps2_func_332E60(registry, -1) == NULL);
    assert(ps2_func_332E60(registry, 10000) == NULL);
    registry->forced = 1;
    registry->forced_id = 2; /* forcing an occupied ID is intentional */
    assert(ps2_func_332EA0(registry) == 2 && registry->cursor == 5);
    assert(registry->objects[2] == &a && registry->forced == 1);
    registry->forced_id = 10000;
    assert(ps2_func_332EA0(registry) == -1 && registry->cursor == 5);
    registry->forced = 0;
    registry->cursor = PS2_OBJECT_REGISTRY_CAPACITY - 1;
    assert(ps2_func_332EA0(registry) == 9999 && registry->cursor == 10000);
    assert(ps2_func_332EA0(registry) == 0 && registry->cursor == 1);
    for(i = 0; i < PS2_OBJECT_REGISTRY_CAPACITY; ++i)
        registry->objects[i] = &a;
    registry->objects[123] = NULL;
    registry->cursor = 9999;
    assert(ps2_func_332EA0(registry) == 123 && registry->cursor == 124);
    registry->objects[123] = &b;
    assert(ps2_func_332EA0(registry) == -1 && registry->cursor == 10001);
    registry->objects[0] = NULL;
    assert(ps2_func_332EA0(registry) == 0 && registry->cursor == 1);
    free(registry);
}

static void check_player_object_list(void) {
    ps2_object_t a = {.player_index = 91}, b = {.player_index = 92};
    ps2_object_t c = {.player_index = 93}, missing = {0};
    ps2_object_t *items[3] = {0};
    ps2_object_list_t list = {.items = items, .capacity = 3};
    assert(ps2_func_1EBAA0(&list, &a) == 0 && a.player_index == 91);
    assert(ps2_func_1EBAA0(&list, &b) == 1 && b.player_index == 92);
    assert(ps2_func_1EBAA0(&list, &c) == 2 && ps2_func_1EBA00(&list));
    assert(ps2_func_1EBAA0(&list, &missing) == -1 && list.count == 3);
    /* A valid index takes precedence over the supplied object pointer. */
    assert(ps2_func_1EBB10(&list, &missing, 0) == 1);
    assert(list.count == 2 && items[0] == &c && c.player_index == 0 && items[2] == NULL);
    /* Indexed removal of the last item still writes its index. */
    assert(ps2_func_1EBB10(&list, &missing, 1) == 1 && b.player_index == 1);
    assert(list.count == 1 && items[1] == NULL);
    assert(ps2_func_1EBAA0(&list, &b) == 1);
    b.player_index = 92;
    /* Search removal of the last item does not rewrite its index. */
    assert(ps2_func_1EBB10(&list, &b, -1) == 1 && b.player_index == 92);
    assert(ps2_func_1EBAA0(&list, &a) == 1);
    assert(ps2_func_1EBB10(&list, &c, 99) == 1);
    assert(list.count == 1 && items[0] == &a && a.player_index == 0);
    list.frozen = 1;
    assert(ps2_func_1EBB10(&list, &a, 0) == 0 && list.count == 1);
    assert(ps2_func_1EBAA0(&list, &c) == 1); /* only removal is frozen */
    list.frozen = 0;
    assert(ps2_func_1EBB10(&list, &missing, -1) == 0 && list.count == 2);
}

static void check_player_counts(void) {
    ps2_object_master_t unit = {.type = 70, .base_id = 84, .unit_class = 0,
                                .train_location = 118, .f77 = 2};
    ps2_object_master_t base = {.type = 80, .f172 = 85,
                               .f178 = {-1, 86, 87, 88}, .f1A0 = -1};
    ps2_object_master_t alternate = {.type = 70, .unit_class = 99, .train_location = 0};
    const ps2_object_master_t *masters[PS2_OBJECT_MASTER_LIMIT] = {0};
    ps2_object_player_t player = {.master_count = PS2_OBJECT_MASTER_LIMIT, .master = masters};
    masters[83] = &unit;
    masters[84] = &base;
    masters[85] = &alternate;
    assert(ps2_func_207AB0(&player, 83, 1) == 1);
    assert(player.counts_a.by_id[83] == 1 && player.counts_a.by_class[0] == 1);
    assert(player.counts_a.train_118 == 1 && player.counts_b.by_id[83] == 0);
    assert(ps2_func_207C30(&player, 83, -1) == 1);
    assert(player.counts_b.by_id[83] == -1 && player.counts_b.train_118 == -1);
    unit.f77 = 0; /* Resolve the base definition, then its building alternate. */
    assert(ps2_func_207AB0(&player, 83, 2) == 1);
    assert(player.counts_a.by_id[85] == 2 && player.counts_a.by_class[99] == 2);
    assert(player.counts_a.train_other == 2 && player.counts_a.by_id[83] == 1);
    base.f1A0 = 0;
    assert(ps2_func_207AB0(&player, 83, 3) == 1);
    assert(player.counts_a.by_id[85] == 5 && player.counts_a.by_class[99] == 2);
    assert(player.counts_a.train_other == 2); /* Group counts suppressed. */
    base.f178[0] = 86;
    assert(ps2_func_207AB0(&player, 83, 1) == 1);
    assert(player.counts_a.by_class[99] == 3 && player.counts_a.train_other == 3);
    masters[85] = NULL;
    assert(ps2_func_207AB0(&player, 83, 1) == 0 && player.counts_a.by_id[85] == 6);
    masters[85] = &alternate;
    alternate.unit_class = 100; /* Per-id count still changes. */
    assert(ps2_func_207AB0(&player, 83, 1) == 1 && player.counts_a.by_id[85] == 7);
    assert(player.counts_a.train_other == 3);
    unit.f77 = 10;
    unit.unit_class = 27;
    assert(ps2_func_207AB0(&player, 83, 1) == 1 && player.counts_a.by_class[27] == 1);
    assert(player.counts_a.train_118 == 1);
    unit.unit_class = 0;
    player.counts_a.by_id[83] = player.counts_a.by_class[0] = player.counts_a.train_118 = 32767;
    assert(ps2_func_207AB0(&player, 83, 1) == 1);
    assert(player.counts_a.by_id[83] == -32768 && player.counts_a.by_class[0] == -32768);
    assert(player.counts_a.train_118 == -32768);
    assert(ps2_func_207AB0(&player, 83, -1) == 1 && player.counts_a.train_118 == 32767);
}

static ps2_object_t dead_unit_object;
static int dead_unit_creates;

static ps2_object_t *dead_unit_create(const ps2_object_master_t *self,
                                      ps2_object_player_t *owner,
                                      float x, float y, float z) {
    (void)self; (void)owner; (void)x; (void)y; (void)z;
    ++dead_unit_creates;
    memset(&dead_unit_object, 0, sizeof(dead_unit_object));
    dead_unit_object.f60 = -1;
    return &dead_unit_object;
}

static void check_dead_unit_reservation(void) {
    ps2_object_master_t trail = {.f3C = -1, .create = dead_unit_create};
    ps2_object_master_t corpse = {.f3C = 0};
    const ps2_object_master_t *table[1] = {&trail};
    ps2_object_player_t player = {.number = 2, .master = table, .master_count = 1,
                                  .f1B2E = 49};
    ps2_object_t object = {.master = &corpse, .owner = &player};
    ps2_object_t *out = NULL;
    /* 208260: the 50th non-gaia dead unit is reserved and marked at +0x62. */
    assert(ps2_func_266780(&object, NULL, &out) == 1 && out == &dead_unit_object);
    assert(player.f1B2E == 50 && out->f62 == 1 && out->f60 == -1);
    assert(ps2_func_266780(&object, NULL, &out) == 1 && out == NULL);
    assert(player.f1B2E == 50 && dead_unit_creates == 1);
    player.number = 0;
    assert(ps2_func_266780(&object, NULL, &out) == 1 && out != NULL);
    assert(player.f1B2E == 51 && dead_unit_creates == 2);
}

static void check_class_statistics(void) {
    /* 272A90 for every class there is, and for some there are not. */
    static const int8_t to_40[] = {0, 6, 12, 13, 22, 23, 24, 26, 28, 35, 36, 44, 45, 46, 47,
                                   50, 51, 53, 54, 55, 56, 57};
    static const int8_t to_37[] = {2, 4, 19, 20, 21};
    for(int n = -1; n < 70; ++n) {
        float resources[41] = {0};
        ps2_object_player_t player = {.resources = resources, .resource_count = 41};
        ps2_object_master_t master = {.unit_class = (int16_t)n};
        ps2_object_t object = {.owner = &player, .master = &master};
        int in_40 = 0, in_37 = 0;
        for(size_t i = 0; i < sizeof to_40; ++i)
            in_40 |= to_40[i] == n;
        for(size_t i = 0; i < sizeof to_37; ++i)
            in_37 |= to_37[i] == n;
        assert(ps2_func_272A90(&object, 2) == 1);
        assert(resources[40] == 2 * in_40 && resources[37] == 2 * in_37);
    }
}

static void check_object_resources(void) {
    float resources[200] = {0};
    ps2_object_player_t player = {
        .resource_count = 200, .resources = resources, .resource_f00 = 1,
        .resource_f4C = {8}, .resource_f5C = {0.5f},
        .vtable = &ps2_rge_object_player_vtable
    };
    ps2_object_master_t master = {.storage = {{1, 7.5f, 0}, {2, 2.5f, 0}, {-1, 99, 0}}};
    ps2_object_t object = {.master = &master, .owner = &player};
    assert(ps2_func_2082A0(&player) == 1 && player.f1B2E == -1);
    player.f1B2E = INT16_MIN;
    assert(ps2_func_2082A0(&player) == 1 && player.f1B2E == INT16_MAX);
    assert(ps2_func_268500(&object) == 0);
    object.f20 = &object;
    assert(ps2_func_268500(&object) == 1);
    object.f1C = &object;
    assert(ps2_func_268500(&object) == 0);
    object.f20 = NULL;
    assert(ps2_func_268500(&object) == 0);
    object.f1C = NULL;
    resources[0] = 10;
    assert(ps2_func_204160(&player, 0, 4, 1) == 1);
    assert(resources[0] == 14 && player.resource_f4C[0] == 10);
    assert(ps2_func_204160(&player, 0, -10, 0) == 1);
    assert(resources[0] == 4 && player.resource_f4C[0] == 4);
    assert(ps2_func_204160(&player, 0, -9, 0) == 1);
    assert(resources[0] == -5 && player.resource_f4C[0] == 0);
    assert(ps2_func_204160(&player, -1, 5, 0) == 0);
    assert(ps2_func_204160(&player, 200, 5, 0) == 0);
    assert(ps2_func_264220(&object) == 1);
    assert(object.carried_resource == 2 && object.carried_amount == 2.5f);
    master.storage[2].id = -2; /* Only -1 is skipped in mode 0. */
    assert(ps2_func_264220(&object) == 1);
    assert(object.carried_resource == -2 && object.carried_amount == 99);
    master.storage[0] = (ps2_object_storage_t){0, 3, 1};
    master.storage[1] = (ps2_object_storage_t){5, -2, 2};
    master.storage[2] = (ps2_object_storage_t){1, 999, 3};
    assert(ps2_func_264290(&object) == 1);
    assert(resources[0] == -2 && resources[5] == -2 && resources[1] == 0);
    assert(ps2_func_2643C0(&object) == 1);
    assert(resources[0] == -2 && resources[5] == 0 && resources[1] == 0);
    master.storage[1].amount = -0.0f;
    assert(ps2_func_2643C0(&object) == 1 && !signbit(resources[5]));
    master.storage[1].amount = -2;
    assert(ps2_func_264220(&object) == 1);
    assert(object.carried_resource == -1 && object.carried_amount == 0);
    player.vtable = NULL;
    assert(ps2_func_264290(&object) == -1 && resources[0] == -2);
    object.owner = NULL;
    master.storage[0].mode = 3;
    master.storage[1].id = -1;
    assert(ps2_func_264290(&object) == 1); /* No eligible slot needs an owner. */
    assert(ps2_func_2643C0(&object) == 1);
    master.storage[1].id = 5;
    assert(ps2_func_2643C0(&object) == -1);
    master.storage[1].id = -1;
    master.unit_class = 1;
    assert(ps2_func_272A90(&object, 1) == 1);
    master.unit_class = 4;
    assert(ps2_func_272A90(&object, 1) == -1);
    object.owner = &player;
    assert(ps2_func_272A90(&object, 2.5f) == 1 && resources[37] == 2.5f);
    master.unit_class = 57;
    assert(ps2_func_272A90(&object, -1.5f) == 1 && resources[40] == -1.5f);
    player.resource_count = 40;
    assert(ps2_func_272A90(&object, 5) == -1 && resources[40] == -1.5f);
    {
        const ps2_object_vtable_t methods = {.set_resource = ps2_func_268F40};
        player.resource_count = 200;
        player.vtable = &ps2_rge_object_player_vtable;
        object.vtable = &methods;
        master.storage[0] = (ps2_object_storage_t){6, 3, 4};
        master.storage[1] = (ps2_object_storage_t){7, -2, 255};
        master.storage[2] = (ps2_object_storage_t){8, 9, 3};
        object.carried_resource = 4;
        object.carried_amount = 5;
        assert(ps2_func_26C2D0(&object) == 1);
        assert(resources[6] == 3 && resources[7] == -2 && resources[8] == 0);
        assert(ps2_func_26C1F0(&object) == 1);
        assert(resources[6] == 0 && resources[7] == 0 && resources[4] == -5);
        assert(object.carried_resource == -1 && object.carried_amount == 0);
        object.vtable = NULL;
        object.carried_resource = 4;
        object.carried_amount = 2;
        assert(ps2_func_26C1F0(&object) == -1);
        assert(resources[6] == -3 && resources[7] == 2 && resources[4] == -7);
        assert(object.carried_resource == 4 && object.carried_amount == 2);
    }
}

static ps2_object_t *detached_child, *detached_parent;
static int detach_vision_calls, detach_vision_mode;

static int check_detach_vision(const ps2_object_t *self, ps2_object_player_t *owner,
                                int32_t rectangle, int32_t range, int32_t mode) {
    assert(self == detached_parent && detached_child->f1C == NULL && owner == detached_child->owner &&
           rectangle == 0 && range == 5 && mode == 0);
    ++detach_vision_calls;
    if(detach_vision_mode == 1)
        detached_child->f1C = detached_parent;
    return detach_vision_mode == 2 ? -1 : 1;
}

static void check_object_attachments(void) {
    const ps2_object_vtable_t methods = {
        .detach = ps2_func_268940, .remove_attachment = ps2_func_2689C0
    };
    ps2_object_t parent = {.vtable = &methods, .x = -0.0f, .y = 12.5f, .z = 99},
                 child[3] = {{.vtable = &methods, .z = 42},
                             {.vtable = &methods}, {.vtable = &methods}},
                 missing = {0};
    assert(ps2_func_2689C0(NULL, NULL) == 1);
    assert(ps2_func_268530(NULL) == -1 && ps2_func_268590(NULL, 0) == NULL);
    assert(ps2_func_268530(&parent) == 0 && ps2_func_268590(&parent, 0) == NULL);
    assert(ps2_func_268940(&parent) == 1);
    assert(ps2_func_2685C0(&parent) == 1);
    for(unsigned i = 0; i < 3; ++i) {
        assert(ps2_func_268980(&parent, &child[i]) == 1);
        assert(child[i].f1C == &parent && signbit(child[i].x) &&
               child[i].y == 12.5f);
    }
    assert(child[0].z == 42 && parent.f20 == &child[0] &&
           child[0].f20 == &child[1] && child[1].f20 == &child[2]);
    assert(ps2_func_268530(&parent) == 3 && ps2_func_268530(&child[0]) == 0);
    assert(ps2_func_268590(&parent, 0) == &child[0] &&
           ps2_func_268590(&parent, 2) == &child[2] &&
           ps2_func_268590(&child[0], 0) == &child[1]);
    assert(ps2_func_268590(&parent, -1) == NULL &&
           ps2_func_268590(&parent, INT32_MIN) == NULL &&
           ps2_func_268590(&parent, 0x10000) == NULL &&
           ps2_func_268590(&parent, 3) == NULL);
    assert(ps2_func_2689C0(&parent, &missing) == 1 && parent.f20 == &child[0]);
    assert(ps2_func_268940(&child[1]) == 1 && child[0].f20 == &child[2] &&
           child[1].f1C == NULL && child[1].f20 == NULL);
    assert(ps2_func_268530(&parent) == 2 &&
           ps2_func_268590(&parent, 1) == &child[2]);
    assert(ps2_func_2685C0(&child[0]) == 1 && child[0].f20 == &child[2]);
    parent.vtable = NULL;
    assert(ps2_func_268940(&child[0]) == -1 && parent.f20 == &child[0]);
    parent.vtable = &methods;
    child[0].vtable = NULL;
    assert(ps2_func_2685C0(&parent) == -1 && parent.f20 == &child[0]);
    child[0].vtable = &methods;
    assert(ps2_func_2685C0(&parent) == 1 && parent.f20 == NULL);
    for(unsigned i = 0; i < 3; ++i)
        assert(child[i].f1C == NULL && child[i].f20 == NULL);
    {
        ps2_object_vtable_t tribe_methods = {
            .remove_attachment = ps2_func_2689C0, .remove_vision = check_detach_vision
        };
        ps2_object_master_t master = {.type = 80};
        parent.master = &master;
        parent.vtable = &tribe_methods;
        detached_child = &child[0];
        detached_parent = &parent;
        child[0].f118 = 7;
        assert(ps2_func_276080(&child[0]) == 1 && child[0].f118 == 7);
        child[0].f1C = &parent;
        assert(ps2_func_276080(&child[0]) == 1 && child[0].f118 == 7 &&
               detach_vision_calls == 0);
        parent.f20 = &child[0];
        assert(ps2_func_276080(&child[0]) == 1 && child[0].f1C == NULL &&
               child[0].f118 == 0 && detach_vision_calls == 1);
        parent.f20 = &child[0];
        child[0].f1C = &parent;
        child[0].f118 = 7;
        detach_vision_mode = 1;
        assert(ps2_func_276080(&child[0]) == 1 && child[0].f1C == &parent &&
               child[0].f118 == 7 && detach_vision_calls == 2);
        parent.f20 = &child[0];
        detach_vision_mode = 2;
        assert(ps2_func_276080(&child[0]) == -1 && child[0].f1C == NULL &&
               child[0].f118 == 7 && detach_vision_calls == 3);
        tribe_methods.remove_vision = NULL;
        parent.f20 = &child[0];
        child[0].f1C = &parent;
        assert(ps2_func_276080(&child[0]) == -1 && child[0].f1C == NULL &&
               child[0].f118 == 7);
        parent.f20 = &child[0];
        child[0].f1C = &parent;
        master.type = 70;
        assert(ps2_func_276080(&child[0]) == 1 && child[0].f118 == 0 &&
               detach_vision_calls == 3);
    }
}

static void check_object_selection_removal(void) {
    int32_t cache = 42;
    ps2_object_t objects[4] = {{.f36 = 0xFF}, {.f36 = 0xA5},
                              {.f36 = 3}, {.f36 = 1}};
    ps2_object_selection_t selection = {
        .primary = &objects[1],
        .items = {&objects[0], &objects[1], &objects[2], &objects[3]},
        .count = 4, .cache = &cache
    };
    assert(ps2_func_206010(&selection, 0x10001) == 1);
    assert(cache == 0 && objects[1].f36 == 0 && objects[0].f36 == 0xFF &&
           selection.count == 3 && selection.primary == &objects[2] &&
           selection.items[1] == &objects[2] && selection.items[2] == &objects[3] &&
           selection.items[3] == NULL);
    assert(ps2_func_205F70(&selection, &objects[2]) == 1 &&
           selection.primary == &objects[3] && selection.count == 2);
    assert(ps2_func_205F70(&selection, NULL) == 1 && selection.count == 2);
    selection = (ps2_object_selection_t){
        .primary = &objects[3], .items = {&objects[0], NULL, NULL, &objects[3]},
        .count = 2, .cache = &cache
    };
    assert(ps2_func_205F70(&selection, &objects[3]) == 1 &&
           selection.count == 1 && selection.primary == &objects[0] &&
           selection.items[0] == &objects[0] && selection.items[3] == NULL);
    selection.cache = NULL;
    assert(ps2_func_206010(&selection, 1) == 1);
    assert(ps2_func_206010(&selection, 0) == -1 &&
           selection.items[0] == &objects[0] && selection.count == 1);
    assert(ps2_func_206010(&selection, -1) == -1);
}

static void check_object_reference_removal(void) {
    ps2_object_t first = {0}, second = {0};
    ps2_object_reference_node_t *nodes[5];
    ps2_object_reference_list_t list = {.count = 5};
    for(unsigned i = 0; i < 5; ++i) {
        nodes[i] = malloc(sizeof(*nodes[i]));
        assert(nodes[i] != NULL);
        memset(nodes[i], 0xA5, sizeof(*nodes[i]));
        nodes[i]->first = i % 2 == 0 ? &first : &second;
        nodes[i]->second = i == 3 ? &first : &second;
        nodes[i]->next = NULL;
        if(i > 0)
            nodes[i - 1]->next = nodes[i];
    }
    list.head = nodes[0];
    assert(ps2_func_317410(&list, NULL) == 1 && list.count == 5);
    assert(ps2_func_316010(&list, &first) == 1 && list.count == 1 &&
           list.head == nodes[1] && nodes[1]->next == NULL);
    assert(nodes[1]->payload[0] == 0xA5 && nodes[1]->f2C == UINT32_C(0xA5A5A5A5));
    assert(ps2_func_316010(&list, NULL) == 1 && list.count == 1);
    nodes[1]->second = NULL;
    list.count = INT32_MIN;
    assert(ps2_func_316010(&list, NULL) == 1 &&
           list.count == INT32_MAX && list.head == NULL);
    {
        const ps2_object_vtable_t methods = {.notify_event = ps2_func_196AD0};
        const ps2_object_player_vtable_t player_methods = {.notify_event = ps2_func_147FC0};
        ps2_object_master_t source_master = {.unit_class = -1};
        ps2_object_player_t player = {.vtable = &player_methods};
        ps2_behavior_state_t state = {.owner = &first};
        ps2_behavior_slot_t slot = {.state = &state};
        int16_t source_id = 9, fields[2];
        uint32_t words[3];
        first.vtable = &methods;
        first.owner = &player;
        first.state = 2;
        first.f3A = 1;
        first.flags = 0;
        first.fC8 = &slot;
        first.id = 7;
        assert(ps2_func_1460C0(&state) == 1);
        state.fA8 = 1;
        memcpy(state.f90, &source_id, sizeof(source_id));
        second.id = source_id;
        second.master = &source_master;
        assert(ps2_func_196500(&first, &second) == 1 && first.f3A == 0 &&
               first.flags == 0 && state.f32 == 1 && state.f40[0].id == source_id);
        memcpy(fields, state.f40[0].payload, sizeof(fields));
        memcpy(words, state.f40[0].payload + 6, sizeof(words));
        assert(fields[0] == first.id && fields[1] == 699 &&
               words[0] == UINT32_MAX && words[1] == 0 && words[2] == 0);
        assert(ps2_func_196AD0(&first, 9, 7, 507, 1, 2, 3) == 1 && state.f32 == 1);
        assert(ps2_func_196AD0(&first, 9, 7, 0x101F4, 1, 2, 3) == 1 &&
               state.f32 == 2);
        first.state = 1;
        assert(ps2_func_196AD0(&first, 9, 7, 500, 0, 0, 0) == 1 && state.f32 == 2);
        first.state = 0;
        assert(ps2_func_196AD0(&first, 9, 7, 0x101F4, 0, 0, 0) == 1 && state.f32 == 2);
        assert(ps2_func_196AD0(&first, 9, 7, 500, 0, 0, 0) == 1 && state.f32 == 2);
        first.state = 2;
        first.vtable = NULL;
        first.f3A = 255;
        assert(ps2_func_196500(&first, &second) == -1 && first.f3A == 254);
        second.id = -1;
        assert(ps2_func_196500(&first, &second) == 1 && first.f3A == 253);
        assert(ps2_func_196500(&first, NULL) == -1 && first.f3A == 252);
        first.fC8 = NULL;
        first.owner = NULL;
        assert(ps2_func_196AD0(&first, 9, 7, 699, 0, 0, 0) == 1);
        assert(ps2_func_196AD0(&first, 9, 7, 500, 0, 0, 0) == -1);
        assert(ps2_func_146320(&state, NULL, NULL) == 1);
    }
}

static void check_object_index_removal(void) {
    ps2_object_index_record_t records[3] = {
        {4, UINT32_C(0x80000000)}, {4, UINT32_C(0x7F800123)},
        {-32768, UINT32_C(0xFFA51234)}
    };
    ps2_object_index_record_t *banks[1] = {records};
    int32_t counts[1] = {3};
    const size_t capacities[1] = {3};
    ps2_object_index_t index = {banks, counts, 0x100, 1, capacities};
    assert(ps2_func_328300(&index, 0x10004, 0) == -1 && counts[0] == 3);
    assert(ps2_func_328300(&index, 4, 0) == 0 && counts[0] == 2 &&
           records[0].id == -32768 && records[0].data == UINT32_C(0xFFA51234) &&
           records[2].id == -32768 && records[2].data == UINT32_C(0xFFA51234));
    assert(ps2_func_328300(&index, 4, 0) == 1 && counts[0] == 1);
    assert(ps2_func_328300(&index, -32768, 0) == 0 && counts[0] == 0);
    index.records = NULL;
    assert(ps2_func_328300(&index, 999, 0) == 0);
    index.enabled = 0;
    index.counts = NULL;
    assert(ps2_func_328300(&index, 4, -1) == -1);
    index.enabled = 1;
    assert(ps2_func_328300(&index, 4, 0) == -1);
    {
        ps2_object_registry_t *registry = calloc(1, sizeof(*registry));
        ps2_object_t object = {.x = -1.0f, .y = 257.0f};
        assert(registry != NULL);
        ps2_object_registry_init(registry);
        registry->objects[4] = &object;
        index.records = banks;
        index.counts = counts;
        assert(ps2_func_328230(&index, registry, 5, -1) == 1 && counts[0] == 0);
        for(unsigned i = 0; i < 3; ++i)
            assert(ps2_func_328230(&index, registry, 4, 0) == 1);
        assert(counts[0] == 3 && records[0].id == 4 &&
               records[0].data == UINT32_C(0x01FF0000));
        assert(ps2_func_328230(&index, registry, 4, 0) == -1 && counts[0] == 3);
        assert(ps2_func_328300(&index, 4, 0) == 0 && counts[0] == 2);
        index.counts = &records[2].id;
        records[2].id = 2;
        assert(ps2_func_328230(&index, registry, 4, 0) == 1 && records[2].id == 5);
        index.counts = &records[0].id;
        records[0].id = 3;
        records[2].id = INT32_MIN;
        assert(ps2_func_328300(&index, 3, 0) == 0 && records[0].id == INT32_MAX);
        index.enabled = 0;
        assert(ps2_func_328230(&index, NULL, -1, -1) == 1);
        free(registry);
    }
}

static void check_object_member_lists(void) {
    ps2_object_linked_list_t list = {0}, other = {0};
    ps2_object_t a = {0}, b = {0}, missing = {0};
    ps2_object_node_t *first, *middle, *last, *foreign;
    first = ps2_func_1ECAE0(&list, &a);
    middle = ps2_func_1ECAE0(&list, &b);
    last = ps2_func_1ECAE0(&list, &a);
    assert(first != NULL && middle != NULL && last != NULL);
    assert(list.head == last && list.count == 3 && last->prev == NULL);
    assert(last->next == middle && middle->prev == last && middle->next == first);
    assert(first->prev == middle && first->next == NULL);
    assert(ps2_func_1ECA30(&list, &missing, middle) == 1);
    assert(list.count == 2 && last->next == first && first->prev == last);
    assert(ps2_func_1ECA30(&list, &a, NULL) == 1);
    assert(list.head == first && first->prev == NULL && list.count == 1);
    assert(ps2_func_1ECA30(&list, &missing, NULL) == 0 && list.count == 1);
    foreign = ps2_func_1ECAE0(&other, NULL);
    assert(foreign != NULL);
    assert(ps2_func_1ECA30(&list, &a, foreign) == -1);
    assert(list.head == first && other.head == foreign && other.count == 1);
    assert(ps2_func_1ECA30(&other, NULL, NULL) == 1 && other.head == NULL);
    assert(ps2_func_1ECA30(&list, &a, NULL) == 1 && list.head == NULL);
    assert(ps2_func_1ECA30(&list, &missing, NULL) == 0 && list.count == 0);
    list.count = INT16_MAX;
    first = ps2_func_1ECAE0(&list, NULL);
    assert(first != NULL && list.count == INT16_MIN);
    assert(ps2_func_1ECA30(&list, NULL, first) == 1 && list.count == INT16_MAX);
    assert(list.head == NULL);
    list.count = -1;
    assert(ps2_func_1EC970(&list) == 1 && list.head == NULL && list.count == 0);
    assert(ps2_func_1ECAE0(&list, &a) != NULL);
    assert(ps2_func_1ECAE0(&list, NULL) != NULL);
    assert(ps2_func_1ECAE0(&list, &b) != NULL);
    assert(ps2_func_1EC9E0(&list) == 1 && list.head == NULL && list.count == 0);
    assert(ps2_func_1EC9E0(&list) == 1 && list.head == NULL && list.count == 0);
}

static void check_object_registration(void) {
    ps2_object_registry_t *registry = malloc(sizeof(*registry));
    ps2_object_master_t unit = {.id = 83, .type = 70, .f77 = 2,
                                .unit_class = 0, .train_location = 118};
    const ps2_object_master_t *masters[PS2_OBJECT_MASTER_LIMIT] = {0};
    int flags;
    assert(registry != NULL);
    masters[83] = &unit;
    for(flags = 0; flags <= 5; ++flags) {
        ps2_object_t *items[3][4] = {{0}};
        ps2_object_player_t player = {
            .master_count = PS2_OBJECT_MASTER_LIMIT, .master = masters,
            .objects = {.items = items[0], .capacity = 4},
            .flag1_objects = {.items = items[1], .capacity = 4},
            .flag4_objects = {.items = items[2], .capacity = 4},
            .registry = registry, .vtable = &ps2_rge_object_player_vtable
        };
        ps2_object_t a = {.master = &unit, .owner = &player, .id = 2,
                          .player_index = -1, .flags = flags};
        ps2_object_t b = {.master = &unit, .owner = &player, .id = 3,
                          .player_index = -1, .flags = flags};
        ps2_object_t c = {.master = &unit, .owner = &player, .id = 0,
                          .player_index = -1, .flags = flags};
        ps2_object_list_t *list = flags & 1 ? &player.flag1_objects :
            flags & 4 ? &player.flag4_objects : &player.objects;
        if(flags == 2 || flags == 3)
            continue;
        ps2_object_registry_init(registry);
        registry->capacity = 8;
        assert(ps2_func_2077B0(&player, &a, flags & 1, flags & 4) == 0);
        assert(a.player_index == -1 && list->items[0] == &a);
        a.player_index = 0;
        assert(ps2_func_2077B0(&player, &b, flags & 1, flags & 4) == 1);
        b.player_index = 1;
        assert(registry->objects[2] == &a && registry->objects[3] == &b);
        assert(registry->count == 2 && player.counts_a.by_id[83] == 2);
        assert(player.counts_b.train_118 == 2);
        {
            /* 1EBAA0 full: index -1, but 2077B0 still registers the world id. */
            ps2_object_t full = {.master = &unit, .owner = &player, .id = 5,
                                 .player_index = -1, .flags = flags};
            int16_t capacity = list->capacity;
            list->capacity = 2;
            assert(ps2_func_2077B0(&player, &full, flags & 1, flags & 4) == -1);
            assert(ps2_object_player_add_skipped(&player, -1, flags & 1, flags & 4));
            assert(list->count == 2 && registry->objects[5] == &full);
            assert(ps2_func_333000(registry, 5) == 1 && registry->count == 2);
            assert(ps2_func_207AB0(&player, 83, -1) >= 0 &&
                   ps2_func_207C30(&player, 83, -1) >= 0);
            list->capacity = capacity;
            assert(!ps2_object_player_add_skipped(&player, -1, flags & 1, flags & 4));
        }
        assert(ps2_func_264120(&a) == 1);
        assert(a.id == 0 && a.player_index == 1 && b.player_index == 0);
        assert(list->items[0] == &b && list->items[1] == &a);
        assert(registry->objects[2] == NULL && registry->objects[0] == &a);
        assert(registry->cursor == 1 && registry->count == 2);
        assert(player.counts_a.by_id[83] == 2 && player.counts_b.train_118 == 2);
        list->frozen = 1;
        assert(ps2_func_207890(&player, &b, flags & 1, flags & 4, 0) == 1);
        assert(list->count == 2 && list->items[0] == &b);
        assert(registry->objects[3] == NULL && registry->count == 1);
        assert(player.counts_a.by_id[83] == 1 && player.counts_b.train_118 == 1);
        list->frozen = 0;
        registry->forced = 1;
        registry->forced_id = 0;
        assert(ps2_func_2077B0(&player, &c, flags & 1, flags & 4) == 2);
        /* Preserve the original reentrant removal, including its world slot. */
        assert(registry->objects[0] == NULL && registry->objects[1] == &a);
        assert(registry->forced == 0 && registry->count == 2);
        assert(a.id == 1 && a.player_index == 2 && c.player_index == 1);
        assert(list->items[1] == &c && list->items[2] == &a);
        assert(ps2_func_333000(registry, -1) == 0);
        assert(ps2_func_333000(registry, 8) == 0 && registry->count == 2);
        assert(ps2_func_333000(registry, 7) == 1 && registry->count == 1);
        registry->count = INT32_MAX;
        assert(ps2_func_332F60(registry, &a) == 1 && registry->count == INT32_MIN);
        assert(ps2_func_333000(registry, a.id) == 1 && registry->count == INT32_MAX);
        player.vtable = NULL;
        assert(ps2_func_264120(&a) == -1 && a.id == 1);
        c.id = -1;
        assert(ps2_func_332F60(registry, &c) == -1 && registry->count == INT32_MAX);
    }
    free(registry);
}

static void check_registration_flags(void) {
    ps2_object_registry_t *registry = malloc(sizeof(*registry));
    ps2_object_master_t unit = {.id = 83, .type = 70, .f77 = 2,
                                .unit_class = 0, .train_location = 118};
    const ps2_object_master_t *masters[PS2_OBJECT_MASTER_LIMIT] = {0};
    assert(registry != NULL);
    masters[83] = &unit;
    for(unsigned flags = 1; flags <= 5; flags += 4) {
        ps2_object_t *items[3][4] = {{0}};
        ps2_object_player_t player = {
            .master_count = PS2_OBJECT_MASTER_LIMIT, .master = masters,
            .objects = {.items = items[0], .capacity = 4},
            .flag1_objects = {.items = items[1], .capacity = 4},
            .flag4_objects = {.items = items[2], .capacity = 4},
            .registry = registry, .vtable = &ps2_rge_object_player_vtable
        };
        ps2_object_player_vtable_t remove_only = {.remove = ps2_func_207890};
        ps2_object_t a = {.master = &unit, .owner = &player, .id = 2, .flags = flags};
        ps2_object_t b = {.master = &unit, .owner = &player, .id = 3, .flags = flags};
        ps2_object_list_t *target = flags & 4 ? &player.flag4_objects : &player.objects;
        ps2_object_registry_init(registry);
        a.player_index = ps2_func_2077B0(&player, &a, 1, flags & 4);
        b.player_index = ps2_func_2077B0(&player, &b, 1, flags & 4);
        assert(a.player_index == 0 && b.player_index == 1);
        assert(ps2_func_26A540(&a, 0) == 1);
        assert(a.flags == (flags & ~1u) && a.id == 2 && a.player_index == 0);
        assert(target->count == 1 && target->items[0] == &a);
        assert(player.flag1_objects.count == 1 && player.flag1_objects.items[0] == &b);
        assert(b.player_index == 0 && registry->cursor == 0);
        assert(registry->count == 2 && registry->objects[2] == &a);
        assert(player.counts_a.by_id[83] == 2 && player.counts_b.train_118 == 2);
        assert(ps2_func_26A540(&a, 1) == 1 && a.flags == (flags | 2u));
        assert(target->count == 1 && player.flag1_objects.count == 1);
        assert(ps2_func_26A540(&a, 0) == 1 && a.flags == (flags & ~1u));
        assert(target->count == 1 && target->items[0] == &a);
        player.vtable = &remove_only;
        assert(ps2_func_26A540(&b, 0) == -1);
        assert(b.flags == (flags & ~1u) && b.player_index == 0);
        assert(player.flag1_objects.count == 0 && registry->objects[3] == NULL);
        assert(registry->count == 1 && player.counts_a.by_id[83] == 1);
    }
    free(registry);
}

typedef struct {
    ps2_scn_world_t *world;
    const char *version;
    int loaded;
} load_ctx_t;

static int load_body(void *self, int fd, int arg) {
    load_ctx_t *ctx = self;
    const uint8_t *original;
    uint8_t *copy, *encoded = NULL, *reencoded = NULL;
    ps2_scn_triggers_t restored = {0};
    size_t size, encoded_size, reencoded_size, consumed;
    (void)arg;
    assert(ps2_memfile_view(fd, &original, &size) == 0);
    copy = malloc(size);
    assert(copy != NULL);
    memcpy(copy, original, size);
    ctx->loaded = ps2_func_314710(ctx->world, fd, NULL, ctx->version, NULL);
    if(ctx->loaded) {
        assert(ps2_scn_triggers_encode(&ctx->world->triggers, &encoded, &encoded_size) == 0);
        assert(encoded_size <= size);
        assert(memcmp(encoded, copy + size - encoded_size, encoded_size) == 0);
        assert(ps2_scn_triggers_decode(encoded, encoded_size, &restored, &consumed) == 0);
        assert(consumed == encoded_size);
        assert(ps2_scn_triggers_encode(&restored, &reencoded, &reencoded_size) == 0);
        assert(reencoded_size == encoded_size && memcmp(encoded, reencoded, encoded_size) == 0);
        {
            ps2_scn_world_t *rejected = calloc(1, sizeof *rejected);
            int truncated_fd = ps2_func_219FB0(copy, (uint32_t)(size - 1), 0, 0);
            assert(rejected != NULL && truncated_fd >= 0);
            assert(ps2_func_314710(rejected, truncated_fd, NULL,
                                   ctx->version, NULL) == 0);
            assert(rejected->triggers.triggers == NULL && rejected->map.tiles == NULL);
            ps2_scn_world_release(rejected);
            free(rejected);
        }
    }
    ps2_scn_triggers_release(&restored);
    free(encoded);
    free(reencoded);
    free(copy);
    return ctx->loaded;
}

/* func_314710 must consume each scenario exactly to its end. */
static void check_master_tables(FILE *alldata, const genie_entry_t *entries) {
    static ps2_object_master_table_t table;
    static uint8_t before[sizeof(table)];
    static const uint8_t storage[21] = {
        42, 0, 0, 0, 0x50, 0x40, 0,
        123, 0, 0, 0, 0x20, 0xC0, 2,
        0xFE, 0xFF, 0, 0, 0xE8, 0x40, 1
    };
    unsigned civ;
    uint8_t *buf;
    size_t size, offset, alias, count_offset;
    float resources[200] = {0};
    ps2_object_player_t player = {0};
    ps2_object_t object = {0};

    for(civ = 0; civ < GENIE_CIV_COUNT; ++civ) {
        unsigned missing = GENIE_MAX_UNITS, id;
        assert(genie_read_blob(alldata, &entries[GENIE_CIV_FIRST_ENTRY + civ], &buf) == 0);
        if(civ == 1) {
            count_offset = 28u + ((size_t)buf[21] | ((size_t)buf[22] << 8)) * 4u;
            for(id = 0; id < GENIE_MAX_UNITS; ++id) {
                const uint8_t *mask = buf + count_offset + 2u + id * 4u;
                if((mask[0] | mask[1] | mask[2] | mask[3]) == 0 && table.master[id] != NULL) {
                    missing = id;
                    break;
                }
            }
            assert(missing < GENIE_MAX_UNITS);
        }
        assert(ps2_object_master_table_load(&table, buf,
                   entries[GENIE_CIV_FIRST_ENTRY + civ].size) == 0);
        assert(table.master[4] == &table.entries[4]);
        assert(table.master[4]->train_location == 87);
        assert(table.master[109]->hitpoints == 2400);
        assert(table.master[109]->build_time == 164);
        assert(table.master[109]->costs[1].id == 2 && table.master[109]->costs[1].amount == 100 &&
               table.master[109]->costs[1].mode == 1);
        assert(table.master[109]->create == ps2_func_2D5E60);
        assert(table.master[4]->create == NULL);
        {
            size_t damage_count = 0;
            for(unsigned k = 0; k < PS2_OBJECT_MASTER_LIMIT; ++k)
                if(table.master[k] != NULL) {
                    const ps2_object_master_t *master = table.master[k];
                    damage_count += master->damage_count;
                    assert(master->standing_graphic == NULL && master->creation_sound == NULL &&
                           master->base_methods == NULL);
                    assert(master->walking_graphic == NULL &&
                           master->secondary_walking_graphic == NULL);
                    assert(master->damage_count == master->damage_capacity);
                    if(master->damage_count != 0)
                        assert(master->damage_graphics >= table.damage_storage &&
                               master->damage_graphics + master->damage_count <=
                               table.damage_storage + table.damage_storage_count);
                }
            assert(damage_count == table.damage_storage_count);
        }
        if(civ == 1)
            assert(table.master[missing] == NULL);
        free(buf);
    }

    size = entries[GENIE_CIV_FIRST_ENTRY + 1].size;
    assert(genie_read_blob(alldata, &entries[GENIE_CIV_FIRST_ENTRY + 1], &buf) == 0);
    {
        genie_civ_t info, saved;
        float resource = -123.0f;
        size_t used = 999;
        assert(genie_parse_civ_info(buf, size, &info, NULL, 0, NULL) == 0);
        saved = info;
        assert(genie_parse_civ_info(buf, size, &info, &resource, 1, &used) == -1);
        assert(memcmp(&info, &saved, sizeof(info)) == 0 && resource == -123.0f && used == 999);
    }
    memcpy(before, &table, sizeof(table));
    assert(ps2_object_master_table_load(&table, buf, size - 1) == -1);
    assert(memcmp(before, &table, sizeof(table)) == 0);
    assert(ps2_object_master_table_load(&table, NULL, size) == -1);
    assert(memcmp(before, &table, sizeof(table)) == 0);
    {
        uint8_t *extended = realloc(buf, size + 1);
        assert(extended != NULL);
        buf = extended;
        buf[size] = 0;
        assert(ps2_object_master_table_load(&table, buf, size + 1) == -1);
        assert(memcmp(before, &table, sizeof(table)) == 0);
    }

    count_offset = 28u + ((size_t)buf[21] | ((size_t)buf[22] << 8)) * 4u;
    assert((buf[count_offset] | ((unsigned)buf[count_offset + 1] << 8)) == GENIE_MAX_UNITS);
    offset = count_offset + 2u + GENIE_MAX_UNITS * 4u;
    assert(buf[offset] == GENIE_UNIT_BUILDING);
    buf[offset + 85] = 0xA7;
    buf[offset + 84] = 0x83;
    buf[offset + 90] = 0xFE;
    buf[offset + 46] = 0xA5;
    buf[offset + 104] = 0xA6;
    buf[offset + 105] = 0x80;
    buf[offset + 106] = 0xFF;
    {
        static const uint8_t terrain_extents[8] = {1, 0, 0x80, 0x7F, 0, 0, 0, 0x80};
        memcpy(buf + offset + 62, terrain_extents, sizeof(terrain_extents));
    }
    memcpy(buf + offset + 124, storage, sizeof(storage));
    alias = offset + 152u + (size_t)buf[offset + 145] * 5u +
            ((size_t)buf[offset + 1] | ((size_t)buf[offset + 2] << 8));
    buf[alias] = 0x2C;
    buf[alias + 1] = 1;
    assert(ps2_object_master_table_load(&table, buf, size) == 0);
    assert(table.master[0]->base_id == 300 && table.master[0]->f77 == 0xA7);
    assert(table.master[0]->f76 == 0x83 && table.master[0]->f78 == 0xFE);
    assert(table.master[0]->f03 == 0xA6 && table.master[0]->f90 == 0x80 &&
           table.master[0]->f91 == 0xFF);
    {
        uint32_t first, second;
        memcpy(&first, &table.master[0]->f4C, sizeof(first));
        memcpy(&second, &table.master[0]->f50, sizeof(second));
        assert(table.master[0]->f40 == 0xA5 &&
               first == UINT32_C(0x7F800001) && second == UINT32_C(0x80000000));
    }
    {
        uint8_t original_class[2];
        memcpy(original_class, buf + offset + 9, sizeof(original_class));
        buf[offset + 9] = 33;
        buf[offset + 10] = 0;
        assert(ps2_object_master_table_load(&table, buf, size) == 0 &&
               table.master[0]->f40 == 0 && table.master[0]->size_z == 0.01f);
        assert(table.master[0]->f76 == 0x83 && table.master[0]->f78 == 0xFE);
        buf[offset + 9] = 5;
        assert(ps2_object_master_table_load(&table, buf, size) == 0 &&
               table.master[0]->f76 == 1 && table.master[0]->f78 == 20);
        memcpy(buf + offset + 9, original_class, sizeof(original_class));
        assert(ps2_object_master_table_load(&table, buf, size) == 0);
    }
    free(buf);
    player.master = table.master;
    player.master_count = PS2_OBJECT_MASTER_LIMIT;
    player.vtable = &ps2_rge_object_player_vtable;
    player.resources = resources;
    player.resource_count = 200;
    object.master = player.master[0];
    object.owner = &player;
    resources[123] = 10.0f;
    assert(ps2_func_264220(&object) == 1);
    assert(object.carried_resource == 42 && object.carried_amount == 3.25f);
    assert(ps2_func_264290(&object) == 1);
    assert(resources[42] == 0.0f && resources[123] == 7.5f);
    ps2_object_master_table_release(&table);
}

static void check_scenario_load(ps2_campaign_record_t *rec, const char *name, uint32_t size) {
    static ps2_scn_world_t world;
    char version[5];
    load_ctx_t ctx = {&world, version, 0};
    int i, units = 0, seen[64] = {0};
    assert(ps2_func_003322F0(&ctx, rec, 0, NULL, load_body, version) == 1 && ctx.loaded);
    assert((uint32_t)world.end_pos == size);
    assert(world.scenario.version == 1.2f && world.scenario.timeline->count == 0);
    assert(strncmp(world.scenario.instructions, name, strlen(name)) == 0);
    assert(world.map.width == world.map.height);
    assert(world.map.width == 120 || world.map.width == 144 || world.map.width == 168 ||
           world.map.width == 200);
    assert(sizeof(ps2_scn_tile_t) == 0x1C);
    for(i = 0; i < world.map.width * world.map.height; ++i) {
        const ps2_scn_tile_t *t = &world.map.tiles[i];
        int x = i % world.map.width, y = i / world.map.width;
        int raised = t->f04 == 2 || t->f04 == 6 || t->f04 == 8 || t->f04 == 10 ||
                     t->f04 == 14 || t->f04 == 15 || t->f04 == 16;
        assert(t->screen_x == (x + y) * 30);
        assert(t->screen_y == (y - x) * 15 - (t->elevation + raised) * 15);
    }
    /* Every shipped mission packs its players into the first slots. */
    for(i = 1; i < PS2_SCN_MAX_PLAYERS; ++i)
        assert((world.scenario.f19B0[i - 1] != 0) == (i < world.player_count));
    assert(world.player_count >= 2 && world.player_count <= 5);
    for(i = world.player_count; i < PS2_SCN_MAX_PLAYERS; ++i)
        assert(!world.player[i].present && world.player[i].unit_count == 0);
    for(i = 0; i < PS2_SCN_MAX_PLAYERS; ++i)
        units += world.player[i].unit_count;
    assert(units > 0);
    assert(world.triggers.version == 1.6 && world.triggers.count < 64);
    for(i = 0; i < world.triggers.count; ++i) {
        assert(world.triggers.order[i] >= 0 && world.triggers.order[i] < world.triggers.count);
        assert(!seen[world.triggers.order[i]]);
        seen[world.triggers.order[i]] = 1;
    }
    if(strcmp(name, "joan_scn1") == 0) {
        assert(world.map.width == 144 && units == 2199 && world.triggers.count == 33);
        assert(world.player[1].victory.version == 2.0f);
    }
    ps2_scn_world_release(&world);
}

static void check_graphic_tables(FILE *alldata, const genie_entry_t *entries) {
    uint8_t fixture[6 + 78 + 5 * 16 + 1] = {1, 0, 1};
    uint8_t sound_fixture[6 + 78 + 8 * 12];
    uint8_t *buf;
    ps2_graphic_table_t *table;
    const ps2_graphic_t *graphic;
    ps2_animated_sprite_t sprite = {0};
    genie_graphic_t *parsed = malloc(GENIE_MAX_GRAPHICS * sizeof(*parsed));
    size_t used;
    unsigned present, found = 0;
    assert(parsed != NULL);
    fixture[6 + 40] = 5;
    fixture[6 + 52] = 5;
    fixture[6 + 57] = 1;
    fixture[6 + 58] = 1; /* Serialized 257 becomes the original byte value 1. */
    fixture[6 + 59] = 8;
    fixture[6 + 73] = 5;
    fixture[6 + 76] = 5;
    for(unsigned i = 0; i < 5; ++i)
        fixture[6 + 78 + i * 16] = fixture[6 + 79 + i * 16] = 255;
    fixture[6 + 78 + 4 * 16 + 12] = 254;
    fixture[6 + 78 + 4 * 16 + 13] = 255;
    table = ps2_graphic_table_load(fixture, sizeof(fixture) - 1);
    assert(table != NULL);
    graphic = ps2_graphic_table_find(table, 0);
    assert(graphic != NULL && graphic->delta_count == 5 && graphic->delta_capacity == 5);
    assert(graphic->deltas[4] == graphic && graphic->frames == 1 && graphic->flags == 5);
    assert(graphic->angles == 8 && graphic->mirror == 5);
    assert(graphic->delta_offsets[4].direction == -2);
    assert(ps2_func_2634A0(graphic) == 1);
    assert(ps2_graphic_table_find(table, -1) == NULL);
    assert(ps2_graphic_table_find(table, 1) == NULL);
    ps2_graphic_table_release(table);
    assert(ps2_graphic_table_load(fixture, sizeof(fixture)) == NULL);
    assert(ps2_graphic_table_load(fixture, sizeof(fixture) - 2) == NULL);
    fixture[6 + 78] = 254;
    assert(ps2_graphic_table_load(fixture, sizeof(fixture) - 1) == NULL);
    memcpy(sound_fixture, fixture, 6 + 78);
    sound_fixture[6 + 52] = 0;
    sound_fixture[6 + 54] = 123;
    sound_fixture[6 + 56] = 2;
    for(unsigned i = 0; i < 8; ++i) {
        const uint16_t events[6] = {UINT16_MAX, UINT16_MAX, (uint16_t)(i * 3 + 1),
                                    (uint16_t)(123 + i), INT16_MAX, UINT16_MAX - 1};
        for(unsigned j = 0; j < 6; ++j) {
            sound_fixture[6 + 78 + i * 12 + j * 2] = (uint8_t)events[j];
            sound_fixture[6 + 79 + i * 12 + j * 2] = (uint8_t)(events[j] >> 8);
        }
    }
    table = ps2_graphic_table_load(sound_fixture, sizeof(sound_fixture));
    assert(table != NULL);
    graphic = ps2_graphic_table_find(table, 0);
    memset(sound_fixture + 6 + 78, 0, 8 * 12);
    assert(graphic != NULL && graphic->sound_id == 123 && graphic->angle_sounds == 2);
    assert(graphic->sound_capacity == 8 && graphic->sounds[7].events[1].frame == 22);
    assert(graphic->sounds[7].events[1].sound_id == 130);
    assert(graphic->sounds[7].events[0].frame == -1 &&
           graphic->sounds[7].events[0].sound_id == -1);
    assert(graphic->sounds[7].events[2].frame == INT16_MAX &&
           graphic->sounds[7].events[2].sound_id == -2);
    ps2_graphic_table_release(table);
    assert(ps2_graphic_table_load(sound_fixture, sizeof(sound_fixture) - 1) == NULL);
    assert(genie_read_blob(alldata, &entries[GENIE_GRAPHICS_ENTRY], &buf) == 0);
    assert(genie_parse_graphics(buf, entries[GENIE_GRAPHICS_ENTRY].size,
                                parsed, &present, &used) == 0);
    assert(used == entries[GENIE_GRAPHICS_ENTRY].size);
    table = ps2_graphic_table_load(buf, entries[GENIE_GRAPHICS_ENTRY].size);
    assert(table != NULL);
    free(buf);
    for(unsigned i = 0; i < GENIE_MAX_GRAPHICS; ++i) {
        graphic = ps2_graphic_table_find(table, (int)i);
        assert((graphic != NULL) == (parsed[i].present != 0));
        if(graphic == NULL)
            continue;
        assert(graphic->frames == (uint8_t)parsed[i].frames);
        assert(graphic->angles == (uint8_t)parsed[i].angles && graphic->mirror == parsed[i].mirror);
        assert(memcmp(&graphic->speed_multiplier, &parsed[i].speed_multiplier, sizeof(float)) == 0);
        assert(memcmp(&graphic->replay_delay, &parsed[i].replay_delay, sizeof(float)) == 0);
        assert(graphic->delta_count == parsed[i].serialized_delta_count);
        assert(graphic->sound_id == parsed[i].sound_id && graphic->angle_sounds == parsed[i].angle_sounds);
        if((graphic->flags & 1u) != 0) {
            assert(ps2_func_183780(&sprite, graphic) == 1);
            assert(sprite.base.graphic == graphic && sprite.base.kind == 2);
        }
        ++found;
    }
    assert(found == present && found > 0);
    ps2_graphic_table_release(table);
    ps2_graphic_table_release(NULL);
    free(parsed);
}

static void check_civilizations(const ps2_resource_t *entries) {
    uint8_t before[16], after[16];
    ps2_object_civ_t *civ;
    int fd;
    unsigned i;
    genie_civ_t info = {0}, saved;
    float resource = -123.0f;
    size_t used = 999;
    assert(ps2_object_civ_load_archive(-1) == NULL);
    assert(ps2_object_civ_load_archive(GENIE_CIV_COUNT) == NULL);
    fd = ps2_func_21A0A0(&entries[GENIE_CIV_FIRST_ENTRY], 0, sizeof(before));
    assert(fd >= 0);
    memcpy(before, ps2_campaign_staging(), sizeof(before));
    for(i = 0; i < GENIE_CIV_COUNT; ++i) {
        civ = ps2_object_civ_load_archive((int)i);
        assert(civ != NULL && civ->info.resource_count > 1);
        assert(civ->masters.present == civ->info.present_units);
        assert(civ->masters.master[109]->build_time == 164);
        if(i == 0)
            assert(strcmp(civ->info.name, "Gaia") == 0);
        if(i == 1)
            assert(strcmp(civ->info.name, "British") == 0);
        assert(ps2_memfile_tell(fd) == 0);
        assert(memcmp(before, ps2_campaign_staging(), sizeof(before)) == 0);

        info = civ->info;
        ps2_object_civ_release(civ);
    }
    saved = info;
    {
        ps2_graphic_table_t *graphics = ps2_graphic_table_load_archive();
        assert(graphics != NULL && ps2_graphic_table_find(graphics, 0) != NULL);
        assert(ps2_memfile_tell(fd) == 0);
        assert(memcmp(before, ps2_campaign_staging(), sizeof(before)) == 0);
        ps2_graphic_table_release(graphics);
    }
    assert(genie_parse_civ_info(before, sizeof(before), &info, &resource, 1, &used) == -1);
    assert(memcmp(&info, &saved, sizeof(info)) == 0 && resource == -123.0f && used == 999);
    assert(ps2_func_21A100(fd, after, sizeof(after)) == (int)sizeof(after));
    assert(memcmp(before, after, sizeof(before)) == 0);
    ps2_func_226BF0(fd);
    ps2_object_civ_release(NULL);
}

static void check_exploration_queue(void) {
    ps2_exploration_queue_t queue = {0};
    const ps2_explored_tile_t *batch;
    int32_t count, added;
    uintptr_t storage;
    assert(ps2_func_2083D0(&queue, 0) == -1 && queue.tiles == NULL);
    assert(ps2_func_2083D0(&queue, 1) == 1);
    assert(ps2_func_2082B0(&queue, INT32_MIN, INT32_MAX) == 1);
    assert(ps2_func_2082B0(&queue, INT32_MIN, INT32_MAX) == 1);
    assert(ps2_func_2082B0(&queue, 3, -7) == 1);
    assert(ps2_func_208480(&queue, &batch, &count) == 1 && count == 3);
    assert(batch == queue.tiles && batch[0].x == INT32_MIN && batch[1].y == INT32_MAX);
    assert(batch[2].x == 3 && batch[2].y == -7);
    assert(ps2_func_2084A0(&queue, &added) == 1 && added == 3);
    assert(queue.count == 3 && batch[2].x == 3);
    storage = (uintptr_t)batch;
    assert(ps2_func_208380(&queue) == 1 && queue.count == 0 && queue.added == 0);
    assert((uintptr_t)queue.tiles == storage && queue.tiles[2].y == -7);
    queue.added = INT32_MAX;
    assert(ps2_func_2082B0(&queue, 4, 5) == 1);
    assert(ps2_func_2084A0(&queue, &added) == 1 && added == INT32_MIN);
    queue.f0C = 256;
    assert(ps2_func_208380(&queue) == 1 && queue.capacity == 8 && queue.f0C == 0);
    for(int i = 0; i < queue.capacity; ++i)
        assert(queue.tiles[i].x == 0 && queue.tiles[i].y == 0);
    queue.capacity = queue.count = INT32_MAX;
    assert(ps2_func_2082B0(&queue, 1, 2) == -1 && queue.count == INT32_MAX);
    queue.capacity = 8;
    queue.count = 0;
    ps2_exploration_queue_release(&queue);
    assert(ps2_func_2082B0(&queue, 1, 2) == -1);
}

static void check_terrain_regions(void) {
    ps2_scn_tile_t tiles[4] = {{0}};
    ps2_scn_map_t map = {2, 2, tiles};
    ps2_scn_region_t regions[1] = {{-2, 3, 4, -5}};
    int32_t x0, y0, x1, y1;
    tiles[0].f0B = 0x20;
    tiles[0].f0C = 0x0F;
    tiles[1].f0B = 0x40;
    tiles[1].f0C = 1;
    assert(ps2_func_1CA560(&map, 0, 0, &x0, &y0) == 1 && x0 == 1 && y0 == 0);
    assert(ps2_func_1CA670(&map, regions, 1, 0, 0, &x0, &y0, &x1, &y1) == 1);
    assert(x0 == 3 && y0 == -3 && x1 == 5 && y1 == -5);
    assert(ps2_func_1CA670(&map, NULL, 0, 0, 0, &x0, &y0, &x1, &y1) == -1);
    tiles[0].f0C = 1;
    assert(ps2_func_1CA560(&map, 0, 0, &x0, &y0) == 0 && x0 == 0 && y0 == 0);
    assert(ps2_func_1CA670(&map, regions, 1, -7, 9, &x0, &y0, &y0, &y1) == 0);
    assert(x0 == -7 && y0 == -7 && y1 == 9);
    tiles[0].f0C = 0x0F;
    tiles[1].f0B = 0x20;
    assert(ps2_func_1CA560(&map, 0, 0, &x0, &y0) == -1);
    assert(ps2_func_1CA670(&map, regions, 1, 0, 0, &x0, &y0, &x1, &y1) == -1);
}

static void check_region_overlay(void) {
    ps2_scn_tile_t tiles[100], marked[100];
    ps2_scn_map_t map = {20, 5, tiles};
    ps2_scn_region_table_t table;
    int32_t x0, y0, x1, y1;
    memset(tiles, 0xFF, sizeof(tiles));
    assert(ps2_scn_region_table_init(&table) == 1);
    assert(ps2_func_1CA180(&map, &table, 10, 2, 0, 0, 19, 4) == 1);
    assert(table.count == 1 && tiles[50].f0B == 0xDF && tiles[50].f0C == 1);
    assert(tiles[0].f0B == 0xBF && tiles[0].f0C == 0xE8);
    assert(ps2_func_1CA670(&map, table.regions, table.count, 0, 0,
                          &x0, &y0, &x1, &y1) == 1);
    assert(x0 == 0 && y0 == 0 && x1 == 19 && y1 == 4);
    assert(ps2_func_1CA430(&map, 10, 2, 10, 2) == 1 && tiles[50].f0C == 1);
    assert(ps2_func_1CA180(&map, &table, 10, 2, 19, 4, 0, 0) == 1 && table.count == 1);
    memcpy(marked, tiles, sizeof(marked));
    assert(ps2_func_1CA430(&map, 19, 4, 0, 0) == 1 && table.count == 1);
    for(int i = 0; i < 100; ++i) {
        if(i % 20 == 0) {
            marked[i].f0B = 0x9F;
            marked[i].f0C = 0;
        }
        assert(memcmp(&tiles[i], &marked[i], sizeof(tiles[i])) == 0);
    }
    assert(ps2_func_1CA180(&map, &table, 10, 2, 0, 0, 19, 4) == 1 && table.count == 1);
    assert(ps2_func_1CA430(&map, 20, -1, 22, 6) == 0 && tiles[50].f0C == 1);
    assert(ps2_func_1CA180(NULL, NULL, 0, 0, 9, 9, 9, 9) == 1);
    assert(ps2_func_1CA430(NULL, 9, 9, 9, 9) == 1);
    assert(ps2_func_1CA180(NULL, NULL, 9, 9, 0, 0, 2, 2) == 0);
    assert(ps2_func_1CA180(&map, NULL, -1, -1, -2, -2, 2, 2) == 1);
    assert(ps2_func_1CA180(&map, &table, 0, 0, -10, -10, 0, 0) == 1);
    assert((tiles[0].f0B & 0x60) == 0x40 && tiles[0].f0C == 0);
    ps2_scn_region_table_release(&table);
}

static void check_permanent_exploration(void) {
    ps2_object_registry_t *registry = calloc(1, sizeof(*registry));
    ps2_visibility_t *view = malloc(sizeof(*view));
    ps2_object_player_t owner = {.registry = registry, .number = 1}, ally = {0};
    ps2_object_player_t *players[2] = {&ally, &owner};
    ps2_scn_tile_t tiles[6] = {{0}};
    ps2_scn_map_t map = {3, 2, tiles};
    uint32_t words[6];
    assert(registry != NULL && view != NULL);
    registry->map = &map;
    registry->visibility_tiles = words;
    registry->players = players;
    registry->player_count = 2;
    ally.relations[1] = 1;
    assert(ps2_func_2083D0(&owner.explored_tiles, 1) == 1);
    assert(ps2_func_2083D0(&ally.allied_explored_tiles, 1) == 1);
    assert(ps2_func_1374E0(view, &map, &owner) == 1);
    for(int i = 0; i < 6; ++i) {
        words[i] = UINT32_C(0x80000010);
        tiles[i].f09 = 0x33;
    }
    assert(ps2_func_1384C0(view, -1, 0, 1, 1, 256) == 4 && view->explored == 4);
    assert(owner.explored_tiles.count == 4 && ally.allied_explored_tiles.count == 4);
    for(int i = 0; i < 6; ++i) {
        int visited = i != 2 && i != 5;
        assert(view->counts[i] == (visited ? 0 : 0xFF));
        assert(tiles[i].f09 == (visited ? 0x80 : 0x33));
        assert(words[i] == (visited ? UINT32_C(0x80020010) : UINT32_C(0x80000010)));
    }
    assert(owner.explored_tiles.tiles[2].x == 0 && owner.explored_tiles.tiles[2].y == 1);
    assert(ps2_func_1384C0(view, -1, 0, 1, 1, 1) == 0 && owner.explored_tiles.count == 4);
    ally.relations[1] = 256;
    assert(ps2_func_1384C0(view, 0, 0, 2, 1, 0) == 2);
    assert(owner.explored_tiles.count == 6 && ally.allied_explored_tiles.count == 4);
    assert(tiles[2].f09 == 0x33 && tiles[5].f09 == 0x33);
    registry->current_player = -1;
    registry->players = NULL;
    view->counts[0] = 0xFF;
    registry->visibility_disabled = 256;
    assert(ps2_func_1384C0(view, 0, 0, 0, 0, 1) == 0 && view->counts[0] == 0xFF);
    registry->visibility_disabled = 0;
    assert(ps2_func_1384C0(view, 1, 0, 0, 0, 1) == 0 && view->counts[0] == 0xFF);
    ps2_exploration_queue_release(&owner.explored_tiles);
    assert(ps2_func_1384C0(view, 0, 0, 0, 0, 1) == -1);
    assert(view->counts[0] == 0xFF && view->explored == 6);
    ps2_exploration_queue_release(&ally.allied_explored_tiles);
    free(view);
    free(registry);
}

static uint32_t fixture_word(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
        ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int circle_notifications;

static int observe_real_ai(const ps2_object_player_t *self, int32_t x, int32_t y) {
    ++circle_notifications;
    return ps2_func_2E6EA0(self, x, y);
}

static void check_visible_circle(const ps2_los_tables_t *tables) {
    ps2_scn_tile_t tiles[25] = {{0}};
    ps2_scn_map_t map = {5, 5, tiles};
    uint32_t words[25] = {0};
    uint8_t ai_tiles[25];
    ps2_ai_exploration_t ai = {
        .width = 5, .height = 5,
        .grid = {.width = 5, .height = 5, .tiles = ai_tiles, .size = sizeof(ai_tiles)}
    };
    ps2_object_player_vtable_t methods = {.notify_tile = observe_real_ai};
    ps2_object_registry_t *registry = calloc(1, sizeof(*registry));
    ps2_visibility_t *view = calloc(1, sizeof(*view));
    ps2_object_player_t player = {
        .registry = registry, .number = 1, .resource_f00 = 1,
        .ai_exploration = &ai, .vtable = &methods
    };
    ps2_scn_region_table_t regions;
    assert(registry != NULL && view != NULL);
    registry->map = &map;
    registry->visibility_tiles = words;
    registry->current_player = -1;
    registry->region_table = &regions;
    assert(ps2_scn_region_table_init(&regions) == 1);
    assert(ps2_func_1CA7F0(&map, &regions, 2, 2, 1, 1, 3, 3) == 1);
    assert(ps2_func_1374E0(view, &map, &player) == 1);
    assert(ps2_func_2083D0(&player.explored_tiles, 1) == 1);
    memset(ai_tiles, 255, sizeof(ai_tiles));
    tiles[12].f0B = 0x40;
    tiles[12].f0C = 1;
    circle_notifications = 0;
    assert(ps2_func_137AA0(view, tables, 2, 2, 0, 0, 256) == 1);
    assert(view->explored == 9 && player.explored_tiles.count == 9);
    assert(circle_notifications == 2 && ai_tiles[12] == 0);
    assert(player.explored_tiles.tiles[0].x == 2 && player.explored_tiles.tiles[0].y == 2);
    for(int y = 0; y < 5; ++y) {
        for(int x = 0; x < 5; ++x) {
            int i = y * 5 + x, explored = x >= 1 && x <= 3 && y >= 1 && y <= 3;
            assert(view->counts[i] == (i == 12 ? 1 : explored ? 0 : 255));
            assert(words[i] == (i == 12 ? UINT32_C(0x20002) : explored ? UINT32_C(0x20000) : 0));
            assert(tiles[i].f09 == (i == 12 ? 0x0F : explored ? 0x80 : 0));
            assert(ai_tiles[i] == (i == 12 ? 0 : 255));
        }
    }
    assert(ps2_func_137AA0(view, tables, 1, 1, 0, 0, 0) == 0);
    assert(circle_notifications == 3 && ai_tiles[6] == 0);
    assert(view->explored == 9 && player.explored_tiles.count == 9);
    assert(ps2_func_137AA0(view, tables, 2, 2, 0, 0, 0) == 0);
    assert(circle_notifications == 3 && view->counts[12] == 2);
    tiles[7].f0B = 0x20;
    tiles[7].f0C = 0xF0;
    view->counts[7] = 255;
    registry->region_table = NULL;
    assert(ps2_func_137AA0(view, tables, 2, 1, 0, 0, 0) == 1);
    assert(circle_notifications == 5 && ai_tiles[7] == 0);
    player.vtable = &ps2_rge_object_player_vtable;
    assert(ps2_func_137AA0(view, tables, 0, 0, 0, 0, 0) == 1);
    assert(circle_notifications == 5 && ai_tiles[0] == 255);
    player.vtable = &methods;
    view->counts[12] = 255;
    assert(ps2_func_137AA0(view, tables, 2, 2, 0, 0, 0) == -1);
    assert(circle_notifications == 6 && view->counts[12] == 255);
    methods.notify_tile = NULL;
    view->counts[0] = 0;
    assert(ps2_func_137AA0(view, tables, 0, 0, 0, 0, 0) == -1);
    assert(ps2_func_137AA0(view, tables, 0, 0, -1, 0, 0) == -1);
    registry->visibility_disabled = 256;
    assert(ps2_func_137AA0(view, NULL, 0, 0, 0, 0, 0) == 0);
    ps2_exploration_queue_release(&player.explored_tiles);
    ps2_scn_region_table_release(&regions);
    free(view);
    free(registry);
}

static void check_object_reveal(const ps2_los_tables_t *tables) {
    ps2_scn_tile_t tiles[25] = {{0}};
    ps2_scn_map_t map = {5, 5, tiles};
    uint32_t words[25] = {0};
    uint8_t ai_tiles[25];
    ps2_ai_exploration_t ai = {
        .width = 5, .height = 5,
        .grid = {.width = 5, .height = 5, .tiles = ai_tiles, .size = sizeof(ai_tiles)}
    };
    const ps2_object_player_vtable_t methods = {.notify_tile = observe_real_ai};
    ps2_object_registry_t *registry = calloc(1, sizeof(*registry));
    ps2_visibility_t *view = calloc(1, sizeof(*view));
    ps2_object_player_t player = {
        .registry = registry, .number = 1, .resource_f00 = 1,
        .ai_exploration = &ai, .vtable = &methods, .visibility = view
    };
    ps2_object_master_t master = {.id = 83, .los = 1.0f};
    ps2_object_t object = {.master = &master, .pool_type = 80, .x = 2.0f, .y = 2.0f};
    assert(registry != NULL && view != NULL);
    registry->map = &map;
    registry->visibility_tiles = words;
    registry->current_player = -1;
    registry->los_tables = tables;
    assert(ps2_func_2083D0(&player.explored_tiles, 1) == 1);
    for(int test = 0; test < 5; ++test) {
        int circle = test != 0;
        int expected = test == 0 || test == 2 ? 4 : 9;
        assert(ps2_func_1374E0(view, &map, &player) == 1);
        assert(ps2_func_208380(&player.explored_tiles) == 1);
        memset(words, 0, sizeof(words));
        memset(ai_tiles, 255, sizeof(ai_tiles));
        circle_notifications = 0;
        master.id = test == 3 ? 112 : 83;
        master.size_x = master.size_y = test == 2 ? 1.0f : 0.5f;
        object.flags = test == 1 || test == 2 ? 0x4000 : 0;
        object.pool_type = test == 4 ? 79 : 80;
        assert(ps2_func_368A70(&object, &player, 0, -1, 0) == expected);
        assert(view->explored == expected && player.explored_tiles.count == expected);
        assert(circle_notifications == (circle ? expected * 2 : 0));
        for(int i = 0; i < 25; ++i)
            assert((ai_tiles[i] == 0) == (circle && view->counts[i] == 1));
    }
    player.visibility = NULL;
    assert(ps2_func_268A60(&object, &player, 0, 0, 0) == 0);
    assert(ps2_func_268A60(NULL, NULL, 0, 1, 0) == 0);
    assert(ps2_func_268A60(&object, &player, 0, 1, 0) == -1);
    ps2_exploration_queue_release(&player.explored_tiles);
    free(view);
    free(registry);
}

static void check_path_pools(void) {
    ps2_path_pools_t *pools = calloc(1, sizeof(*pools));
    ps2_path_node_t root = {.next = &root, .prev = &root};
    ps2_path_world_view_t world = {.pools = pools, .root = &root, .next_id = 7, .timestamp = 123};
    ps2_path_pair_t *pair;
    ps2_path_chain_t *parent, *child;
    ps2_path_node_t *node;
    assert(pools != NULL && ps2_func_1FCB60(pools) == 1);
    pair = ps2_func_1FC3B0(pools);
    assert(pair != NULL);
    pair->vectors[1][2] = 9;
    assert(ps2_func_1FC460(pools, pair) == 1 && pair->vectors[1][2] == 9);
    assert(ps2_func_1FC3B0(pools) == pair && pair->vectors[1][2] == 0);
    assert(ps2_func_1FC460(pools, pair) == 1);
    parent = ps2_func_1FC4F0(pools);
    child = ps2_func_1FC4F0(pools);
    node = ps2_func_333500(&world);
    assert(parent != NULL && child != NULL && node != NULL && world.count == 1);
    assert(node->next == &root && node->prev == &root && root.next == node && root.prev == node);
    assert(node->f08 == 7 && node->f14 == 123 && world.next_id == 8);
    node->vectors = malloc(2 * sizeof(*node->vectors));
    node->f1C = malloc(4);
    assert(node->vectors != NULL && node->f1C != NULL);
    node->f20 = node->f21 = node->f22 = 2;
    parent->child = child;
    parent->node = child->node = node;
    parent->f0C = child->f0C = 7;
    assert(ps2_func_1FC610(&world, parent) == 1);
    assert(parent->child == NULL && parent->node == NULL && child->node == NULL);
    assert(parent->f27 == 10 && child->f27 == 10 && pools->chain_used[0] == 0);
    assert(node->vectors == NULL && node->f1C == NULL && node->f22 == 0 &&
           pools->node_used[0] == 0 && world.count == 0 && root.next == &root && root.prev == &root);
    child->f27 = 77;
    assert(ps2_func_1FC610(&world, child) == 1 && child->f27 == 77);
    for(int gate = 0; gate < 2; ++gate) {
        parent = ps2_func_1FC4F0(pools);
        node = ps2_func_333500(&world);
        assert(parent != NULL && node != NULL);
        parent->node = node;
        parent->f0C = node->f08;
        node->f22 = 1;
        world.f31 = (uint8_t)gate;
        assert(ps2_func_1FD370(&world, parent) == 1);
        assert((parent->node == node) == (gate != 0));
        assert(world.count == gate && node->f22 == gate);
        assert(ps2_func_1FC610(&world, parent) == 1 && parent->node == NULL);
        if(gate)
            assert(ps2_func_333660(&world, node) == 1);
        assert(world.count == 0);
    }
    world.f31 = 0;
    parent = ps2_func_1FC4F0(pools);
    node = ps2_func_333500(&world);
    assert(parent != NULL && node != NULL);
    parent->node = node;
    parent->f0C = node->f08;
    node->f22 = 2;
    assert(ps2_func_1FD370(&world, parent) == 1 && parent->node == node &&
           parent->f0C == node->f08 && node->f22 == 1 && world.count == 1);
    assert(ps2_func_1FC610(&world, parent) == 1 && parent->node == NULL && world.count == 0);
    memset(pools->pair_used, 255, sizeof(pools->pair_used));
    memset(pools->chain_used, 255, sizeof(pools->chain_used));
    memset(pools->node_used, 255, sizeof(pools->node_used));
    assert(ps2_func_1FC3B0(pools) == NULL && ps2_func_1FC4F0(pools) == NULL &&
           ps2_func_1FC6C0(pools, 7) == NULL);
    pools->pair_used[sizeof(pools->pair_used) - 1] = 127;
    pools->chain_used[sizeof(pools->chain_used) - 1] = 127;
    pools->node_used[sizeof(pools->node_used) - 1] = 127;
    assert(ps2_func_1FC3B0(pools) == &pools->pairs[PS2_PATH_PAIR_COUNT - 1]);
    assert(ps2_func_1FC4F0(pools) == &pools->chains[PS2_PATH_CHAIN_COUNT - 1]);
    assert(ps2_func_1FC6C0(pools, -1) == &pools->nodes[PS2_PATH_NODE_COUNT - 1]);
    assert(ps2_func_1FC460(NULL, NULL) == 1 && ps2_func_1FC610(NULL, NULL) == 1 &&
           ps2_func_1FC810(NULL, NULL) == 1 && ps2_func_333660(NULL, NULL) == 0);
    free(pools);
}

static void check_polyline_helpers(void) {
    ps2_path_pools_t *pools = calloc(1, sizeof(*pools));
    ps2_path_node_t root = {.next = &root, .prev = &root}, overflow = {0};
    ps2_path_world_view_t world = {.pools = pools, .root = &root, .next_id = 7};
    ps2_path_node_t *first, *second;
    int32_t flags = INT32_MIN;
    assert(ps2_func_1DAA60(&flags, 31) == 1 && ps2_func_1DAA60(&flags, 0) == 0);
    assert(ps2_func_1DAA60(NULL, -1) == 0 && ps2_func_1DAA60(NULL, 32) == 0);
    assert(ps2_func_1DAA60(NULL, 0) == -1);
    ps2_path_chain_t *parent, *child;
    float point[3] = {1, 2, 3}, out[3] = {-1, -1, -1};
    float overlapping[6] = {1, 2, 3, 4, 5, 6}, subtract[3] = {1, 1, 1};
    uint32_t words[2] = {UINT32_C(0x80000001), UINT32_MAX};
    void *payload;
    assert(pools != NULL && ps2_func_1FCB60(pools) == 1);
    assert(ps2_func_315110(overlapping + 3, overlapping, subtract, overlapping + 1) == 1 &&
           overlapping[0] == 1 && overlapping[1] == 0 && overlapping[2] == -1 &&
           overlapping[3] == 0 && overlapping[4] == -1 && overlapping[5] == 0);
    parent = ps2_func_1FC4F0(pools);
    child = ps2_func_1FC4F0(pools);
    first = ps2_func_333500(&world);
    second = ps2_func_333500(&world);
    assert(parent != NULL && child != NULL && first != NULL && second != NULL);
    {
        ps2_path_node_t *found = NULL;
        parent->node = first;
        parent->f0C = first->f08;
        assert(ps2_func_1FCE00(parent) == -1 && ps2_func_1FCE60(parent) == NULL);
        parent->child = child;
        child->f0C = second->f08;
        child->f10 = 1;
        second->f20 = 3;
        assert(ps2_func_1FCE30(parent) == NULL && ps2_func_1FCE60(parent) == child &&
               ps2_func_1FCE00(parent) == second->f08);
        assert(ps2_func_1FCE90(&world, parent) == 1 && child->node == NULL &&
               second->f22 == 0);
        child->f10 = 2;
        assert(ps2_func_1FCE90(&world, parent) == 0);
        second->f20 = 128;
        child->f10 = -129;
        assert(ps2_func_1FCE90(&world, parent) == 0);
        child->f10 = INT32_MIN;
        child->node = second;
        assert(ps2_func_1FCE90(NULL, parent) == 1);
        child->node = NULL;
        child->f0C = -1;
        assert(ps2_func_1FCE90(NULL, parent) == 0);
        child->f0C = 99;
        assert(ps2_func_1FCE90(&world, parent) == 0 && child->node == NULL);
        assert(ps2_func_1FCE90(NULL, parent) == -1 && child->node == NULL);
        second->f08 = first->f08;
        assert(ps2_func_3334A0(&world, first->f08, &found) == 1 && found == first);
        assert(ps2_func_3334A0(NULL, -1, &found) == 0 && found == NULL);
        second->f08 = 8;
        parent->f27 = 128;
        child->f27 = 7;
        assert(ps2_func_1FCF10(parent, 257) == -128 && parent->f27 == 128);
        assert(ps2_func_1FCF10(parent, 1) == -128 && parent->f27 == 127 && child->f27 == 7);
        parent->child = NULL;
        parent->node = NULL;
        parent->f0C = child->f0C = -1;
        second->f20 = 0;
    }
    assert(ps2_func_1FD630(first, point) == 1 && first->f20 == 1 && first->f21 == 8);
    assert(ps2_func_1FD540(first, first->vectors[1]) == 1 &&
           first->f20 == 2 && first->vectors[0][0] == 1 &&
           first->vectors[0][1] == 2 && first->vectors[0][2] == 3);
    assert(ps2_func_1FD4E0(&first->vectors[0][1], first, 0) == 1 &&
           first->vectors[0][1] == 1 && first->vectors[0][2] == 1 &&
           first->vectors[1][0] == 1);
    assert(ps2_func_1FD4E0(out, first, -1) == 1 &&
           out[0] == 0 && out[1] == 0 && out[2] == 0);
    assert(ps2_func_1FDE40(&overflow, 127) == 1);
    overflow.f20 = 127;
    assert(ps2_func_1FD630(&overflow, point) == 1 &&
           overflow.f20 == 128 && overflow.f21 == 254 &&
           overflow.vectors[127][2] == 3);
    assert(ps2_func_1FDFC0(&overflow) == 1);
    assert(ps2_func_1FDE40(&overflow, 128) == 1);
    assert(ps2_func_1FD630(&overflow, point) == 0 &&
           overflow.f20 == 0 && overflow.f21 == 128);
    assert(ps2_func_1FDFC0(&overflow) == 1);
    assert(ps2_func_1FDA20(first, words, 2) == 1 && first->f23 == 2 &&
           memcmp(first->f1C, words, sizeof(words)) == 0);
    payload = first->f1C;
    assert(ps2_func_1FDA20(first, NULL, 2) == 0 && first->f1C == payload);
    assert(ps2_func_1FDA20(first, words, 0) == 0 &&
           first->f1C == payload && first->f23 == 2);
    assert(ps2_func_1FCF40(&world, parent, first, 1.25f, 33) == 1 &&
           first->f22 == 1 && parent->f0C == 7 && parent->f10 == 1 &&
           parent->f26 == 2 && parent->f14 == 1.25f && parent->f18 == 33);
    assert(ps2_func_1FCFD0(&world, parent, second) == 1 &&
           parent->node == second && second->f22 == 1 && parent->f26 == 3 &&
           parent->f14 == 1.25f && parent->f18 == 33 &&
           first->vectors == NULL && first->f1C == NULL && world.count == 1);
    assert(ps2_func_1FCF40(&world, parent, NULL, 9, 99) == 1 &&
           parent->node == second && parent->f14 == 1.25f && parent->f18 == 33);
    assert(ps2_func_1FD030(parent, child, 0x181) == 1 &&
           parent->child == child && parent->f24 == 0x81);
    parent->f20 = INT32_MIN;
    child->f20 = 2;
    assert(ps2_func_1FD070(parent, 2, 1) == 1 &&
           (uint32_t)parent->f20 == UINT32_C(0x80000004) && child->f20 == 6);
    child->f20 = 2;
    assert(ps2_func_1FD070(parent, 2, 2) == 1 &&
           parent->f20 == INT32_MIN && child->f20 == 6);
    assert(ps2_func_1FD070(parent, 32, 1) == 1 && parent->f20 == INT32_MIN);
    assert(ps2_func_1FD040(&world, parent) == 1 &&
           parent->f26 == 6 && parent->child == NULL && parent->node == NULL &&
           world.count == 0 && root.next == &root && root.prev == &root &&
           pools->chain_used[0] == 1);
    assert(ps2_func_1FC610(&world, parent) == 1 && pools->chain_used[0] == 0);
    {
        float vertices[3][3] = {{0, 3, 4}, {0, 6, 8}, {0, 9, 12}};
        float scratch[3] = {9, 10, 11};
        ps2_path_node_t route = {.vectors = vertices, .f20 = 3, .f21 = 3};
        assert(ps2_func_1FD770(&route, scratch) == 1 && route.f10 == 10 &&
               scratch[0] == 0 && scratch[1] == 3 && scratch[2] == 4);
        route.f20 = 128;
        assert(ps2_func_1FD770(&route, NULL) == 1 && route.f10 == 0);
        route.f20 = 3;
        assert(ps2_func_1FD770(&route, vertices[1]) == 1 && route.f10 == 15);
        route.f18 = 7;
        assert(ps2_func_1FD830(&route, 1, 1) == 2 && route.f18 == 7);
        assert(ps2_func_1FD830(&route, 2, 0) == 1 && route.f18 == 7);
        assert(ps2_func_1FD830(&route, 2, 1) == 1 && route.f18 == 3);
        assert(ps2_func_1FD830(&route, 0, 2) == 1 && route.f18 == 3);
        assert(ps2_func_1FD830(&route, 0, 1) == 1 && route.f18 == 7);
        assert(ps2_func_1FD830(&route, INT32_MAX, 0) == INT32_MIN);
        route.f18 = 1;
        assert(ps2_func_1FD830(&route, 2, 1) == 0 && route.f18 == 1);
        route.f18 = 0;
        assert(ps2_func_1FD830(&route, 0, 1) == -1 && route.f18 == 0);
    }
    {
        float vertices[4][3] = {{1, 2, 3}, {4, 5, 6}, {7, 8, 9}, {10, 11, 12}};
        ps2_path_node_t route = {.vectors = vertices, .f20 = 3, .f21 = 4};
        uint32_t payload = UINT32_C(0x7FA011FF);
        memcpy(&vertices[2][1], &payload, sizeof(payload));
        assert(ps2_func_1FD6F0(&route, 1) == 1 && route.f20 == 2 && route.f21 == 4 &&
               vertices[0][0] == 1 && memcmp(vertices[1], vertices[2], sizeof(vertices[1])) == 0 &&
               vertices[3][0] == 10);
        assert(ps2_func_1FD6F0(&route, -1) == 0 && route.f20 == 2 &&
               ps2_func_1FD6F0(NULL, -1) == 0);
        route.vectors = NULL;
        assert(ps2_func_1FD6F0(&route, 1) == 1 && route.f20 == 1);
        route.f20 = 3;
        assert(ps2_func_1FD6F0(&route, 0) == -1 && route.f20 == 2);
        route.f20 = 128;
        assert(ps2_func_1FD6F0(&route, 0) == 0 && route.f20 == 128);
        assert(ps2_func_1FD6F0(NULL, 0) == -1);
    }
    {
        ps2_path_node_t temporary;
        ps2_path_node_t *owned = malloc(sizeof(*owned));
        assert(owned != NULL);
        assert(ps2_func_1FD400(&temporary, -7) == &temporary);
        assert(ps2_func_1FD630(&temporary, point) == 1 &&
               ps2_func_1FDA20(&temporary, words, 2) == 1);
        assert(ps2_func_1FD480(&temporary, 32768) == 1 &&
               temporary.vectors == NULL && temporary.f1C == NULL &&
               temporary.f20 == 0 && temporary.f21 == 0);
        assert(ps2_func_1FD400(owned, -8) == owned &&
               ps2_func_1FD630(owned, point) == 1 &&
               ps2_func_1FDA20(owned, words, 2) == 1);
        assert(ps2_func_1FD480(owned, 65537) == 1);
        assert(ps2_func_1FD480(NULL, 1) == 1);
    }
    free(pools);
}

static void check_motion_request(void) {
    static const ps2_object_vtable_t methods = {.clear_vectors = ps2_func_1DED60};
    ps2_path_pools_t *pools = calloc(1, sizeof(*pools));
    ps2_path_node_t root = {.next = &root, .prev = &root}, *old, *node;
    ps2_path_world_view_t world = {.pools = pools, .root = &root, .next_id = 7, .timestamp = 42};
    float scratch[3] = {0};
    ps2_object_motion_request_view_t view = {&world, scratch, ps2_func_1DEDA0};
    ps2_object_t self = {.vtable = &methods, .f90 = 1, .f94 = 4, .f98 = 2};
    ps2_path_chain_t *child;
    float first[3] = {1, 4, 2}, last[3] = {5, 9, 6};
    uint32_t words[2] = {UINT32_C(0x80000001), UINT32_MAX};
    assert(pools != NULL && ps2_func_1FCB60(pools) == 1);
    assert(ps2_func_1DEDB0(&self, 1) == 1);
    self.f88[0] = (ps2_object_vector_t){5, 9, 6};
    self.f8C = 1;
    assert(ps2_func_1DF530(&self, &view, 33, 0, 0, -1, 10, 20, 30, 1.25f) == 1);
    node = self.fB4->node;
    assert(node != NULL && node->f20 == 3 && node->f18 == 4 && node->f14 == 42 &&
           node->vectors[0][0] == 1 && node->vectors[0][1] == 4 &&
           node->vectors[0][2] == 2 && node->vectors[1][0] == 5 &&
           node->vectors[1][1] == 9 && node->vectors[1][2] == 6 &&
           node->vectors[2][0] == 10 && node->vectors[2][1] == 30 &&
           node->vectors[2][2] == 20 && self.f88 == NULL && self.f8C == 0 &&
           self.fB4->f25 == 2 && self.fB4->f18 == 33 && world.count == 1);
    assert(ps2_func_1DEDB0(&self, 1) == 1);
    self.f88[0] = (ps2_object_vector_t){5, 9, 6};
    self.f8C = 1;
    assert(ps2_func_1DF530(&self, &view, -7, INT32_MIN, 2, 123, 10, 20, 30, 2) == 1);
    node = self.fB4->node;
    assert(node->f20 == 1 && node->f18 == 7 && node->vectors[0][0] == 5 &&
           node->vectors[0][1] == 9 && node->vectors[0][2] == 6 &&
           self.fB4->f10 == 123 && world.count == 1);
    self.fB8 = ps2_func_1FC4F0(pools);
    child = ps2_func_1FC4F0(pools);
    old = ps2_func_333500(&world);
    assert(self.fB8 != NULL && child != NULL && old != NULL);
    assert(ps2_func_1FD630(old, first) == 1 && ps2_func_1FD630(old, last) == 1);
    assert(ps2_func_1FDA20(old, words, 2) == 1);
    assert(ps2_func_1FCF40(&world, self.fB8, old, 9, 99) == 1);
    self.fB8->f25 = 3;
    assert(ps2_func_1FD030(self.fB8, child, 0x82) == 1);
    assert(ps2_func_1DF530(&self, &view, -7, 0, 1, 123, 10, 20, 30, 3) == 1);
    node = self.fB4->node;
    assert(node->f20 == 2 && node->vectors[0][0] == 1 &&
           node->vectors[1][2] == 6 && node->f23 == 2 &&
           memcmp(node->f1C, words, sizeof(words)) == 0 &&
           self.fB4->f25 == 3 && self.fB4->f26 == 3 && self.fB4->f10 == 1 &&
           self.fB4->f14 == 3 && self.fB4->f18 == -7 &&
           self.fB4->child == child && self.fB4->f24 == 0x82 &&
           self.fB8->child == NULL && self.fB8->node == NULL &&
           old->vectors == NULL && old->f1C == NULL && world.count == 1);
    assert(ps2_func_1FC610(&world, self.fB4) == 1 &&
           ps2_func_1FC610(&world, self.fB8) == 1 && world.count == 0);
    free(pools);
}

static void check_behavior_state(void) {
    ps2_behavior_point_pool_t *points = malloc(sizeof(*points));
    ps2_path_pools_t *paths = calloc(1, sizeof(*paths));
    ps2_behavior_state_t state;
    ps2_object_t owner = {.x = 1.25f, .y = -9.5f};
    ps2_path_node_t *node;
    uint32_t timer;
    assert(points != NULL && paths != NULL);
    assert(ps2_func_145DE0(points) == 1 && ps2_func_1FCB60(paths) == 1);
    {
        ps2_behavior_state_t target = {.f44 = {21, 0, 0, 7, 26, 0}};
        ps2_func_14BD90(&target, -2, 15, 1, 2, 3);
        ps2_func_14BCE0(&target);
        assert(target.f44[0] == 21 && target.f44[3] == -1 && target.f44[4] == -1 &&
               target.f60[2] == -2 && target.f60[3] == 15 &&
               target.f50[0] == -1 && target.f50[1] == -1 && target.f50[2] == -1);
        target.f50[0] = 5;
        ps2_func_14BCE0(&target);
        assert(target.f60[2] == -2 && target.f60[3] == 15 && target.f50[0] == 5);
    }
    {
        uint8_t crossing[2] = {0x7F, 0xFE}, fragment = 0xAA;
        assert(ps2_func_1FC8C0(crossing, 2, 2) == 7 &&
               crossing[0] == 255 && crossing[1] == 255);
        assert(ps2_func_1FC8C0(&fragment, 1, 2) == -1 && fragment == 0xAA);
        fragment = 0x55;
        assert(ps2_func_1FC8C0(&fragment, 1, 2) == -2 && fragment == 0x55);
        assert(ps2_func_1FC8C0(&fragment, 1, 0) == 1 && fragment == 0x57);
        assert(ps2_func_1FC8C0(&fragment, 0, 1) == -2 && fragment == 0x57);
        memset(points->points, 0x5C, sizeof(points->points));
        assert(ps2_func_145D00(points, 800) == &points->points[0] &&
               points->used[99] == 255 && points->points[799].bytes[7] == 0x5C);
        assert(ps2_func_145D00(points, 1) == NULL);
        assert(ps2_func_145D50(points, &points->points[799]) == 1);
        assert(ps2_func_145D00(points, 2) == NULL && points->used[99] == 0x7F);
        assert(ps2_func_145D00(points, -1) == &points->points[799]);
        assert(ps2_func_145DE0(points) == 1);
    }
    {
        /* A full pool answers NULL and writes nothing. */
        FILE *said = tmpfile();
        int kept = dup(STDERR_FILENO);
        assert(said != NULL && kept >= 0 && fflush(stderr) == 0 &&
               dup2(fileno(said), STDERR_FILENO) >= 0);
        for(int i = 0; i < PS2_PATH_CHAIN_COUNT; ++i)
            assert(ps2_func_1FC4F0(paths) == &paths->chains[i]);
        assert(ps2_func_1FC4F0(paths) == NULL && ps2_func_1FC4F0(paths) == NULL);
        assert(fflush(stderr) == 0 && dup2(kept, STDERR_FILENO) >= 0 && close(kept) == 0);
        assert(fseek(said, 0, SEEK_END) == 0 && ftell(said) == 0 && fclose(said) == 0);
        assert(ps2_func_1FCB60(paths) == 1);
    }
    memset(&state, 0xA5, sizeof(state));
    assert(ps2_func_1460C0(&state) == 1 && state.fA4 == state.f90 && state.fB0 == 10);
    ps2_func_119858(1234);
    assert(ps2_func_146140(&state, &owner, 258) == 1);
    assert(state.owner == &owner && state.f2B == 0xA5 && state.f04[38] == 0 &&
           state.f33 == 2 && state.f34 == 2 && state.f35 == 2 &&
           state.f3C != NULL && state.f40 != NULL && state.f40[1].id == -1 &&
           state.f40[1].payload[17] == 0 && state.f154 == owner.x && state.f158 == owner.y &&
           state.f8C < 500 && state.f140 >= 2250 && state.f140 < 3750 &&
           state.f16C >= 750 && state.f16C < 1250);
    node = ps2_func_1FC6C0(paths, 27);
    assert(node != NULL);
    assert(ps2_func_1FDE40(node, 1) == 1);
    node->vectors[0][0] = -0.0f;
    node->vectors[0][1] = INFINITY;
    node->vectors[0][2] = -7.5f;
    node->f20 = 1;
    {
        float (*old)[3] = node->vectors;
        assert(ps2_func_1FDE40(node, 1) == 0 && node->vectors == old);
        assert(ps2_func_1FDE40(node, 2) == 1 && node->f20 == 1 && node->f21 == 2 &&
               signbit(node->vectors[0][0]) && isinf(node->vectors[0][1]) &&
               node->vectors[0][2] == -7.5f && node->vectors[1][0] == 0 &&
               !signbit(node->vectors[1][0]));
        assert(ps2_func_1FDE40(node, 128) == 1 && node->f21 == 128);
        old = node->vectors;
        node->f20 = 3;
        assert(ps2_func_1FDE40(node, 2) == -1 && node->vectors == old && node->f21 == 128);
        node->f20 = 1;
        assert(ps2_func_1FDE40(node, INT32_MAX) == -1 && node->vectors == old);
        assert(ps2_func_1FDE40(node, 1) == 1 && node->f21 == 1 &&
               node->vectors[0][2] == -7.5f);
    }
    node->f1C = malloc(4);
    assert(node->vectors != NULL && node->f1C != NULL);
    state.f164 = node;
    state.f174 = &points->points[6];
    state.f173 = 4;
    memset(points->points, 0x5C, sizeof(points->points));
    points->used[0] = points->used[1] = 255;
    timer = state.f140;
    assert(ps2_func_146320(&state, NULL, points) == -1 && state.f164 == node &&
           state.f3C == NULL && state.f40 == NULL && points->used[0] == 255);
    assert(ps2_func_146320(&state, paths, points) == 1 &&
           state.f164 == NULL && state.f174 == NULL && state.f173 == 0 &&
           state.owner == NULL && node->vectors == NULL && node->f1C == NULL &&
           points->used[0] == 0x3F && points->used[1] == 0xFC &&
           points->points[6].bytes[0] == 0x5C && state.f140 == timer && state.fA4 == state.f90);
    assert(ps2_func_146320(&state, NULL, NULL) == 1);
    node = ps2_func_1FC6C0(paths, 77);
    assert(node != NULL && ps2_func_1FDE40(node, 1) == 1);
    node->f1C = malloc(4);
    assert(node->f1C != NULL);
    node->f18 = 2;
    state.f164 = node;
    state.f168 = UINT32_C(0x80000001);
    assert(ps2_func_151220(&state) == 1 && ps2_func_151410(&state) == 1);
    assert(ps2_func_151450(&state, NULL) == -1 &&
           state.f164 == node && state.f168 == UINT32_C(0x80000001) &&
           node->vectors != NULL && node->f1C != NULL);
    assert(ps2_func_151450(&state, paths) == 1 &&
           state.f164 == NULL && state.f168 == 0 &&
           node->vectors == NULL && node->f1C == NULL &&
           ps2_func_151220(&state) == 0 && ps2_func_151410(&state) == 0);
    state.f168 = UINT32_MAX;
    assert(ps2_func_151450(&state, NULL) == 1 && state.f168 == 0);
    assert(ps2_func_146140(&state, &owner, -256) == 1 && state.f33 == 0);
    assert(ps2_func_146320(&state, NULL, NULL) == 1);
    state.f144 = 1;
    timer = state.f140;
    assert(ps2_func_14BE20(&state) == -1 && state.f140 == timer);
    assert(ps2_func_146140(&state, NULL, 2) == -1 && state.f2E == 3 && state.f174 == NULL);
    {
        ps2_behavior_interface_t interface = {.state = &state};
        ps2_object_master_t master = {.unit_class = 59};
        ps2_object_player_t player = {0};
        int random_state;
        const uint8_t zero[4] = {0};
        owner.master = &master;
        owner.owner = &player;
        owner.x = -0.0f;
        owner.y = INFINITY;
        owner.z = NAN;
        ps2_func_119858(1234);
        assert(ps2_func_146140(&state, &owner, 1) == 1);
        timer = state.f140;
        random_state = ps2_func_119868();
        assert(ps2_func_146320(&state, NULL, NULL) == 1);
        state.f2B = 5;
        ps2_func_119858(1234);
        assert(ps2_func_2C3040(&interface, &owner, 1) == 1 &&
               state.f2B == 5 && state.f2E == 1 && state.f144 == 500 &&
               state.f140 == timer && ps2_func_119868() == random_state);
        assert(ps2_func_146320(&state, NULL, NULL) == 1);
        assert(ps2_func_2C3800(&interface, &owner, -256) == 1 &&
               state.f2B == 5 && state.f2E == 0 && state.f144 == 4000 &&
               memcmp(interface.payload, &owner.x, 4) == 0 &&
               memcmp(interface.payload + 4, &owner.y, 4) == 0 &&
               memcmp(interface.payload + 8, &owner.z, 4) == 0);
        assert(ps2_func_146320(&state, NULL, NULL) == 1);
        memset(interface.payload, 0xA5, sizeof(interface.payload));
        assert(ps2_func_2C3FD0(&interface, &owner, 1) == 1 &&
               memcmp(interface.payload, zero, 4) == 0 && interface.payload[4] == 0xA5 &&
               interface.payload[11] == 0xA5 && state.f144 == 6000 &&
               state.f140 >= 4500 && state.f140 < 7500);
        assert(ps2_func_146320(&state, NULL, NULL) == 1);
        {
            static const struct {
                int32_t player;
                int16_t unit_class, base_id, id;
                uint8_t flag, mode;
            } cases[] = {
                {0, 47, 545, 527, 255, 2}, {0, 47, 546, 527, 255, 3},
                {0, 47, 546, 0, 0, 0}, {0, 0, 0, 528, 0, 3},
                {1, 47, 545, 527, 0, 0}, {1, 0, 0, 0, 255, 1},
                {-1, 47, 545, 527, 0, 0}
            };
            for(size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
                player.resource_f00 = cases[i].player;
                master.unit_class = cases[i].unit_class;
                master.base_id = cases[i].base_id;
                master.id = cases[i].id;
                master.f160 = cases[i].flag;
                assert(ps2_func_2C8610(&interface, &owner, 1) == 1 &&
                       state.f2E == cases[i].mode &&
                       state.f2C == (player.resource_f00 == 1 ? 39 : 38));
                assert(ps2_func_146320(&state, NULL, NULL) == 1);
            }
        }
        master.id = 0;
        master.unit_class = 0;
        player.resource_f00 = 1;
        assert(ps2_func_2C9DF0(&interface, &owner, 1) == 1 && state.f2E == 0);
        assert(ps2_func_146320(&state, NULL, NULL) == 1);
        player.resource_f00 = 0;
        assert(ps2_func_2C9DF0(&interface, &owner, 1) == 1 && state.f2E == 1);
        assert(ps2_func_146320(&state, NULL, NULL) == 1);
        master.unit_class = 54;
        assert(ps2_func_2C9DF0(&interface, &owner, 1) == 1 && state.f2E == 0);
        assert(ps2_func_146320(&state, NULL, NULL) == 1);
        state.f2B = 255;
        ps2_func_119858(1234);
        random_state = ps2_func_119868();
        ps2_func_119858(1234);
        assert(ps2_func_2C3040(&interface, NULL, 1) == 1 &&
               state.f2B == 255 && state.owner == NULL && ps2_func_119868() == random_state);
    }
    {
        ps2_behavior_state_t notification = {.owner = &owner};
        ps2_behavior_record_t saved;
        int16_t ids[2] = {3, -1}, fields[2];
        uint32_t words[3];
        owner.state = 2;
        assert(ps2_func_1460C0(&notification) == 1);
        notification.f40 = malloc(sizeof(*notification.f40));
        assert(notification.f40 != NULL);
        memset(notification.f40, 0xA5, sizeof(*notification.f40));
        saved = notification.f40[0];
        notification.f32 = notification.f34 = 1;
        assert(ps2_func_150CE0(&notification, 0x18000, 0x1FFFF, 0x102BB,
                               INT32_MIN, -1, 0x12345678) == 1 &&
               notification.f32 == 2 && notification.f34 == 2 &&
               notification.f40[1].id == INT16_MIN);
        assert(memcmp(&notification.f40[0], &saved, 6) == 0 &&
               memcmp(notification.f40[0].payload + 6, saved.payload + 6, 12) == 0 &&
               notification.f40[0].payload[4] == 0 && notification.f40[0].payload[5] == 0);
        memcpy(fields, notification.f40[1].payload, sizeof(fields));
        memcpy(words, notification.f40[1].payload + 6, sizeof(words));
        assert(fields[0] == -1 && fields[1] == 699 &&
               words[0] == UINT32_C(0x80000000) && words[1] == UINT32_MAX &&
               words[2] == UINT32_C(0x12345678));
        assert(ps2_func_146320(&notification, NULL, NULL) == 1);
        notification.f40 = malloc(255 * sizeof(*notification.f40));
        assert(notification.f40 != NULL);
        memset(notification.f40, 0x5A, 255 * sizeof(*notification.f40));
        notification.f32 = notification.f34 = 255;
        assert(ps2_func_150CE0(&notification, 83, 1, 500, 0, 0, 0) == 1 &&
               notification.f32 == 0 && notification.f34 == 0 &&
               notification.f40[255].id == 83 && notification.f40[0].payload[4] == 0);
        assert(ps2_func_150CE0(&notification, 73, 2, 501, 0, 0, 0) == 1 &&
               notification.f32 == 1 && notification.f34 == 1 && notification.f40[0].id == 73);
        assert(ps2_func_146320(&notification, NULL, NULL) == 1);
        notification.owner = &owner;
        notification.f32 = notification.f34 = 0;
        notification.fA8 = 2;
        notification.fB0 = 1;
        memcpy(notification.f90, ids, sizeof(ids));
        assert(ps2_func_147BD0(&notification, 0x1FFFF, 1, 0x102BB, 0, 0, 0) == 0);
        notification.fB0 = 10;
        assert(ps2_func_147BD0(&notification, 0x1FFFF, 1, 0x102BB, 0, 0, 0) == 1 &&
               notification.f32 == 1 && notification.f40[0].id == -1);
        owner.state = 0;
        assert(ps2_func_147BD0(&notification, 3, 1, 500, 0, 0, 0) == 0 &&
               notification.f32 == 1);
        owner.state = 2;
        notification.f44[2] = 10;
        assert(ps2_func_147BD0(&notification, 3, 1, 507, 11, 0, 0) == 0);
        assert(ps2_func_147BD0(&notification, 3, 1, 506, 610, 0, 0) == 1 &&
               notification.f32 == 1);
        notification.f44[2] = 616;
        assert(ps2_func_147BD0(&notification, 3, 1, 506, 610, 0, 0) == 1 &&
               notification.f32 == 2);
        notification.fA8 = UINT32_MAX;
        notification.fA4 = NULL;
        assert(ps2_func_147BD0(&notification, 3, 1, 699, 0, 0, 0) == 0);
        notification.fA8 = 1;
        assert(ps2_func_147BD0(&notification, 3, 1, 699, 0, 0, 0) == -1 &&
               notification.f32 == 2);
        assert(ps2_func_146320(&notification, NULL, NULL) == 1);
        assert(ps2_func_150CE0(&notification, 3, 1, 500, 0, 0, 0) == -1);
    }
    free(points);
    free(paths);
}

static void check_behavior_pool(void) {
    ps2_behavior_pool_t *pool = malloc(sizeof(*pool));
    ps2_behavior_state_t *states = calloc(PS2_BEHAVIOR_SLOT_COUNT, sizeof(*states));
    ps2_behavior_point_pool_t points = {0};
    ps2_behavior_slot_t *first, *second;
    assert(pool != NULL && states != NULL);
    for(size_t i = 0; i < PS2_BEHAVIOR_SLOT_COUNT; ++i) {
        pool->slots[i].state = &states[i];
        pool->slots[i].next = &pool->slots[0];
        assert(ps2_func_1460C0(&states[i]) == 1);
    }
    states[0].f138 = 123;
    assert(ps2_func_2C2C20(pool, &points) == 1 && states[0].f138 == 123 &&
           pool->slots[1].next == &pool->slots[0]);
    first = ps2_func_2C2D20(pool, 258);
    second = ps2_func_2C2D20(pool, -1);
    assert(first == &pool->slots[0] && second == &pool->slots[1] &&
           first->state->f2B == 2 && second->state->f2B == 255 &&
           pool->next == 2 && pool->available == PS2_BEHAVIOR_SLOT_COUNT - 2);
    assert(ps2_func_2C2DC0(pool, first, NULL, NULL) == 1 &&
           pool->free_head == first && first->state->f2B == 0);
    assert(ps2_func_2C2D20(pool, 6) == first && pool->free_head == NULL && pool->next == 2);
    pool->next = PS2_BEHAVIOR_SLOT_COUNT;
    assert(ps2_func_2C2D20(pool, 1) == NULL);
    second->state->f3C = malloc(24);
    assert(second->state->f3C != NULL);
    assert(ps2_func_2C2C80(pool, NULL, NULL) == 1 && second->state->f3C == NULL &&
           pool->available == PS2_BEHAVIOR_SLOT_COUNT && pool->slots[2].next == NULL);
    pool->available = 0;
    first = ps2_func_2C2D20(pool, 0);
    assert(first == &pool->slots[0] && first->state->f2B == 0 && pool->available == UINT32_MAX);
    first->state->f3C = malloc(24);
    assert(first->state->f3C != NULL);
    assert(ps2_func_2C2C80(pool, NULL, NULL) == 1 && first->state->f3C != NULL);
    assert(ps2_func_146320(first->state, NULL, NULL) == 1);
    {
        ps2_object_master_t master = {.unit_class = 9};
        ps2_object_player_t player = {0};
        ps2_object_t owner = {
            .master = &master, .owner = &player, .x = -0.0f, .y = INFINITY, .z = 1.25f
        };
        assert(ps2_func_2C2C20(pool, &points) == 1);
        first->f34 = 0x5C5C5C5C;
        assert(ps2_func_276D50(&owner, pool, NULL, &points) == 1 &&
               owner.fC8 == first && first->state->f2B == 3 && first->state->owner == &owner &&
               first->state->f33 == 2 && signbit(first->f20[0]) &&
               isinf(first->f20[1]) && first->f20[2] == owner.z && first->f34 == 0);
        master.unit_class = 10;
        assert(ps2_func_276D50(&owner, pool, NULL, &points) == 1 &&
               owner.fC8 == first && first->state->f2B == 4 && first->f34 == 0 &&
               !signbit(first->f20[0]) && first->f20[0] == 0.0f && first->f20[1] == 0.0f &&
               first->f20[2] == 0.0f);
        master.unit_class = 1;
        assert(ps2_func_276D50(&owner, pool, NULL, &points) == 1 &&
               owner.fC8 == NULL && pool->free_head == first && first->state->f3C == NULL);
        master.unit_class = 3;
        master.f158 = -1;
        assert(ps2_func_276D50(&owner, pool, NULL, &points) == 1 &&
               owner.fC8 == first && first->state->f2B == 0);
        master.f158 = 0;
        assert(ps2_func_276D50(&owner, pool, NULL, &points) == 1 &&
               owner.fC8 == first && first->state->f2B == 8);
        pool->next = PS2_BEHAVIOR_SLOT_COUNT;
        pool->available = 0;
        master.unit_class = 9;
        assert(ps2_func_276D50(&owner, pool, NULL, &points) == 1 &&
               owner.fC8 == first && pool->next == PS2_BEHAVIOR_SLOT_COUNT &&
               pool->available == 0 && first->state->f2B == 3);
        master.unit_class = 1;
        assert(ps2_func_276D50(&owner, pool, NULL, &points) == 1 && owner.fC8 == NULL);
        pool->free_head = NULL;
        master.unit_class = 9;
        assert(ps2_func_276D50(&owner, pool, NULL, &points) == -1 && owner.fC8 == NULL);
    }
    free(pool);
    free(states);
}

static void check_action_lists(void) {
    ps2_object_action_pool_t *pool = malloc(sizeof(*pool));
    ps2_object_t owner = {.pool_type = 69};
    ps2_action_node_t node = {0};
    ps2_object_action_list_t *list;
    assert(pool != NULL);
    memset(pool, 0xA5, sizeof(*pool));
    pool->lists[0].owner = &owner;
    pool->lists[0].head = &node;
    assert(ps2_func_366760(pool) == 1 && pool->lists[0].owner == &owner &&
           pool->lists[0].head == &node);
    list = ps2_func_36A840(&owner, pool);
    assert(list == &pool->lists[0] && list->kind == 1 &&
           list->owner == &owner && list->head == NULL);
    owner.pool_type = 70;
    list = ps2_func_36A840(&owner, pool);
    assert(list == &pool->lists[1] && list->kind == 2 && list->owner == &owner);
    list->head = &node;
    list->kind = 255;
    assert(ps2_func_366930(list, NULL) == 1 && list->owner == &owner && list->head == &node);
    list->kind = 2;
    assert(ps2_func_366930(list, NULL) == 1 && list->owner == NULL && list->head == NULL);
    for(size_t i = 0; i < PS2_OBJECT_ACTION_LIST_COUNT; ++i)
        pool->lists[i].kind = 255;
    pool->lists[PS2_OBJECT_ACTION_LIST_COUNT - 1].kind = 0;
    list = ps2_func_139D40(&owner, pool);
    assert(list == &pool->lists[PS2_OBJECT_ACTION_LIST_COUNT - 1] && list->kind == 1);
    assert(ps2_func_366880(pool) == -1 && ps2_func_273320(&owner, pool) == NULL);
    assert(ps2_func_366850(&pool->lists[7]) == 1 &&
           ps2_func_3668C0(pool, NULL) == &pool->lists[7] &&
           pool->lists[7].owner == NULL && pool->lists[7].head == NULL);
    free(pool);
}

static void check_building_footprint_list(void) {
    ps2_object_footprint_list_t list;
    ps2_object_player_t owner = {.number = 3}, same_number = {.number = 3};
    ps2_object_player_t other = {.number = 4};
    ps2_object_master_t master = {.type = 80};
    uint32_t cells[3] = {0xDEADBEEF, 0x12345678, 0x87654321};
    ps2_object_t objects[3] = {
        {.master = &master, .owner = &owner, .id = 51},
        {.master = &master, .owner = &same_number, .id = -1, .fC6 = 1, .fF4 = 7},
        {.master = &master, .owner = &other, .id = 53}
    };
    memset(&list, 0x5A, sizeof(list));
    assert(ps2_func_1ECBD0(&list, &owner) == 1);
    assert(list.capacity == 200 && list.count == 0 &&
           list.owner == &owner && list.objects[0] != NULL);
    assert(ps2_func_1ECBF0(&list, &objects[2], &cells[2]) == 0 &&
           list.count == 0);
    assert(ps2_func_1ECBF0(&list, &objects[0], &cells[0]) == 1);
    assert(ps2_func_1ECBF0(&list, &objects[0], &cells[1]) == 0 &&
           list.count == 1 && list.cells[0] == &cells[0]);
    assert(ps2_func_1ECBF0(&list, &objects[1], &cells[1]) == 1 &&
           list.objects[1] == &objects[1] && list.cells[1] == &objects[1].fF4 &&
           list.cell_words[1] == cells[1] && list.ids[1] == -1);
    assert(ps2_func_1ECD00(&list, &objects[0]) == 1 &&
           list.count == 1 && list.objects[0] == &objects[1] &&
           list.cells[0] == &objects[1].fF4 &&
           list.cell_words[0] == cells[1] && list.ids[0] == -1 &&
           list.objects[1] == NULL && list.cells[1] == NULL &&
           list.cell_words[1] == 0 && list.ids[1] == 0);
    assert(ps2_func_1ECD00(&list, &objects[0]) == 0);
    assert(ps2_func_1ECD00(&list, &objects[1]) == 1 && list.count == 0 &&
           list.objects[0] == NULL && list.cells[0] == NULL);
    master.type = 49;
    assert(ps2_func_1ECBF0(&list, &objects[1], &cells[1]) == 1 &&
           list.cells[0] == &cells[1]);
    assert(ps2_func_1ECD00(&list, &objects[1]) == 1);
    list.capacity = 1;
    assert(ps2_func_1ECBF0(&list, &objects[0], &cells[0]) == 1);
    assert(ps2_func_1ECBF0(&list, &objects[1], &cells[1]) == 0 &&
           list.count == 1);
    assert(ps2_func_1ECD00(&list, &objects[0]) == 1);
    list.count = -1;
    assert(ps2_func_1ECBF0(&list, &objects[0], &cells[0]) == -1);
}

static int building_clock_changed(void *context, int32_t x0, int32_t y0,
                                    int32_t x1, int32_t y1) {
    (void)x0; (void)y0; (void)x1; (void)y1;
    ((ps2_object_registry_t *)context)->timestamp = 0;
    return 1;
}

typedef struct {
    ps2_object_t *object;
    ps2_object_player_t *owner;
} building_owner_change_t;

static int building_owner_changed(void *context, int32_t x0, int32_t y0,
                                    int32_t x1, int32_t y1) {
    building_owner_change_t *change = context;
    (void)x0; (void)y0; (void)x1; (void)y1;
    change->object->owner = change->owner;
    return 1;
}

static void check_building_obstruction_transitions(void) {
    uint32_t obstruction_words[32] = {0}, visibility_words[32];
    ps2_scn_map_t map = {.width = 8, .height = 4};
    ps2_object_registry_t *registry = malloc(sizeof(*registry));
    ps2_object_registry_t *other_registry = malloc(sizeof(*other_registry));
    ps2_obstruction_grid_t grid = {8, 4, obstruction_words, 32, NULL, NULL};
    ps2_obstruction_pool_t *pool = ps2_obstruction_pool_create(16, 16);
    ps2_obstruction_view_t *obstructions = ps2_obstruction_view_create(&grid, pool);
    ps2_object_footprint_list_t footprints, other_footprints;
    ps2_object_player_t player = {.number = 3, .registry = registry,
                                  .footprints = &footprints};
    ps2_object_player_t other_player = {.number = 3, .registry = other_registry,
                                         .footprints = &other_footprints};
    ps2_object_master_t master = {.type = 80, .obstruction_kind = 1,
        .obstruction_category = 2, .size_x = 0.5f, .size_y = 0.5f};
    ps2_object_t object = {.master = &master, .owner = &player,
        .x = 1.5f, .y = 1.5f, .id = 8, .flags = 0x800, .fC0 = 7};
    building_owner_change_t owner_change = {&object, &other_player};
    assert(registry != NULL && other_registry != NULL && pool != NULL && obstructions != NULL);
    ps2_object_registry_init(registry);
    ps2_object_registry_init(other_registry);
    registry->map = &map;
    registry->visibility_tiles = visibility_words;
    registry->timestamp = 19;
    for(size_t i = 0; i < 32; ++i)
        visibility_words[i] = 0x12340000u + (uint32_t)i;
    assert(ps2_func_1ECBD0(&footprints, &player) == 1);
    assert(ps2_func_1ECBD0(&other_footprints, &other_player) == 1);
    other_registry->map = &map;
    other_registry->visibility_tiles = visibility_words;
    other_registry->timestamp = 101;
    assert(ps2_func_26E9C0(&object, obstructions) == 1 &&
           object.flags == 0x8000 && object.fC0 == 19 && footprints.count == 1);
    assert(footprints.cells[0] == &visibility_words[9] &&
           footprints.cell_words[0] == 0x12340009 && obstruction_words[9] != 0);
    object.construction = NAN;
    assert(ps2_func_26E940(&object, NULL) == 1 && footprints.count == 1);
    object.construction = -0.0f;
    assert(ps2_func_26E940(&object, obstructions) == 1 &&
           object.flags == 0x800 && footprints.count == 0 && obstruction_words[9] == 0);
    object.fC6 = 1;
    object.fF4 = 123;
    assert(ps2_func_26E9C0(&object, obstructions) == 1 &&
           footprints.cells[0] == &object.fF4 && footprints.cell_words[0] == 0x12340009);
    assert(ps2_func_26E940(&object, obstructions) == 1);
    master.unit_class = 51;
    object.f130 = &object;
    assert(ps2_func_26E9C0(&object, obstructions) == 1 &&
           footprints.count == 0 && object.flags == 0 && object.fC0 == 19);
    assert(ps2_func_26E940(&object, obstructions) == 1);
    master.unit_class = 39;
    assert(ps2_func_26E9C0(&object, obstructions) == 1 && footprints.count == 1);
    assert(ps2_func_26E940(&object, obstructions) == 1);
    object.x = INFINITY;
    assert(ps2_func_26E9C0(&object, obstructions) == -1 &&
           object.flags == 0 && footprints.count == 0);
    object.x = 1.5f;
    object.flags = 0x8000;
    assert(ps2_func_26E9C0(&object, NULL) == 1 && object.flags == 0x8000);
    assert(ps2_func_26E940(&object, NULL) == -1 &&
           object.flags == 0x8000 && footprints.count == 0);
    grid.changed = building_clock_changed;
    grid.context = registry;
    registry->timestamp = 73;
    object.flags = 0x800;
    object.fC0 = -9;
    object.f130 = NULL;
    master.unit_class = 0;
    assert(ps2_func_26E9C0(&object, obstructions) == 1 &&
           registry->timestamp == 0 && object.fC0 == 0);
    assert(ps2_func_26E940(&object, obstructions) == 1 && footprints.count == 0);
    grid.changed = NULL;
    registry->timestamp = 73;
    assert(ps2_func_26E9C0(&object, obstructions) == 1 && object.fC0 == 73);
    assert(ps2_func_1ECBF0(&other_footprints, &object, &visibility_words[9]) == 1);
    grid.changed = building_owner_changed;
    grid.context = &owner_change;
    assert(ps2_func_26E940(&object, obstructions) == 1 &&
           object.owner == &other_player &&
           footprints.count == 1 && other_footprints.count == 0);
    owner_change.owner = &player;
    assert(ps2_func_26E9C0(&object, obstructions) == 1 &&
           object.owner == &player && object.fC0 == 73 &&
           footprints.count == 1 && other_footprints.count == 1);
    grid.changed = NULL;
    assert(ps2_func_26E940(&object, obstructions) == 1 && footprints.count == 0);
    assert(ps2_func_1ECD00(&other_footprints, &object) == 1);
    ps2_obstruction_view_release(obstructions);
    ps2_obstruction_pool_release(pool);
    free(registry);
    free(other_registry);
}

static void check_building_overlaps(void) {
    static const struct {
        int16_t building_class, other_class;
        uint8_t f40;
        float hp, dx, dy;
        int affected;
    } cases[] = {
        {13, 27, 0, 3, 0, 0, 0},
        {39, 27, 0, 3, 0, 0, 1},
        {52, 27, 0, 3, 0, 0, 1},
        {13, 15, 0, 1, 0, 0, 1},
        {13, 15, 0, 1.01f, 0, 0, 0},
        {39, 15, 0, NAN, 0, 0, 0},
        {13, 13, 1, NAN, 0, 0, 1},
        {13, 13, 1, 3, 0.75f, 0, 0},
        {13, 13, 1, 3, 0, -0.75f, 0},
        {13, 13, 1, 3, -0.5f, 0.5f, 1},
        {13, 13, 1, 3, NAN, 0, 0}
    };
    ps2_scn_tile_t tiles[32] = {{0}};
    ps2_scn_map_t map = {8, 4, tiles};
    ps2_map_objects_t *spatial = ps2_map_objects_create(&map);
    ps2_object_registry_t *world = calloc(1, sizeof(*world));
    const ps2_object_vtable_t methods = {
        .set_state = ps2_func_268200, .state7 = ps2_func_267DD0,
        .visibility_teardown = ps2_func_267EB0, .delete_object = ps2_func_2639D0
    };
    ps2_object_master_t building = {.id = 1, .size_x = 0.5f, .size_y = 0.5f};
    ps2_object_master_t other_master = {
        .type = 10, .id = 0, .size_x = 0.25f, .size_y = 0.25f, .f40 = 1
    };
    const ps2_object_master_t *masters[] = {NULL, &building};
    ps2_object_player_t player = {.master = masters, .master_count = 2};
    ps2_object_player_t *players[] = {&player};
    int32_t mode = 0;
    const int32_t *current_mode = &mode;
    ps2_object_destruction_view_t destruction = {.base_vtable = &methods};
    ps2_object_overlap_view_t view = {&current_mode, &destruction};
    ps2_object_t object = {
        .vtable = &methods, .master = &other_master, .id = -1, .f64 = -1
    };
    assert(spatial != NULL && world != NULL);
    world->players = players;
    world->player_count = 1;
    world->map = &map;
    world->map_objects = spatial;
    assert(ps2_func_1D0CB0(spatial, 1, 1, &object) == 1);
    for(size_t i = 0; i < sizeof(cases) / sizeof(*cases); ++i) {
        building.unit_class = cases[i].building_class;
        other_master.unit_class = cases[i].other_class;
        other_master.f40 = cases[i].f40;
        object.state = 4;
        object.hitpoints = cases[i].hp;
        object.x = 1.5f + cases[i].dx;
        object.y = 1.5f + cases[i].dy;
        assert(ps2_func_30FF80(world, &view, 65536, 65537, 0, 1.5f, 1.5f) == 1);
        assert(object.state == (cases[i].affected ? 7 : 4) && tiles[9].f0D == 1);
        assert(cases[i].affected ? object.hitpoints == 0 :
               isnan(cases[i].hp) ? isnan(object.hitpoints) : object.hitpoints == cases[i].hp);
    }
    other_master.f40 = 1;
    object.x = object.y = 1.5f;
    object.state = 4;
    assert(ps2_func_30FF80(world, NULL, 0, 1, 0, 1.5f, 1.5f) == -1);
    assert(object.state == 4 && tiles[9].f0D == 1);
    tiles[9].f0D = 251;
    assert(ps2_func_30FF80(world, &view, 0, 1, 0, 1.5f, 1.5f) == -1);
    tiles[9].f0D = 1;
    other_master.id = 1;
    assert(ps2_func_30FF80(world, NULL, 0, 1, 0, 1.5f, 1.5f) == 1);
    other_master.id = 0;
    assert(ps2_func_30FF80(world, NULL, 0, 0, 0, 1.5f, 1.5f) == 1);
    assert(ps2_func_1D0B40(spatial, 1, 1, &object) == 1);
    for(int pass = 0; pass < 2; ++pass) {
        mode = pass == 0 ? 0 : 7;
        for(int i = 0; i < 2; ++i) {
            ps2_object_t *heap = malloc(sizeof(*heap));
            assert(heap != NULL);
            *heap = object;
            heap->tile = &tiles[9];
            assert(ps2_func_1D0CB0(spatial, 1, 1, heap) == 1);
        }
        assert(ps2_func_30FF80(world, &view, 0, 1, pass == 0 ? 65536 : 0,
                               1.5f, 1.5f) == 1);
        assert(tiles[9].f0D == 0 && tiles[9].f0F == 0);
    }
    ps2_map_objects_release(spatial);
    free(world);
}

static void check_ghost_lifecycle(void) {
    ps2_scn_tile_t tiles[32] = {{0}};
    ps2_scn_map_t map = {8, 4, tiles};
    ps2_map_objects_t *occupancy = ps2_map_objects_create(&map);
    ps2_object_pool_t *pool = calloc(1, sizeof(*pool));
    ps2_object_registry_t *world = malloc(sizeof(*world));
    ps2_sprite_node_pool_t *nodes = calloc(1, sizeof(*nodes));
    ps2_static_sprite_pool_t *statics = calloc(1, sizeof(*statics));
    ps2_animated_sprite_pool_t *animated = calloc(1, sizeof(*animated));
    ps2_sprite_creation_view_t sprites = {statics, animated, nodes, NULL};
    ps2_visibility_t *visibility = malloc(sizeof(*visibility));
    sound_probe_t probe = {0};
    ps2_sound_entry_t sound_entry = {.sample = 11, .weight = 1, .filter_a = -1, .filter_b = -1};
    ps2_sound_t sound = {1, &sound_entry, 1};
    const ps2_sound_t *sound_bank[] = {&sound};
    ps2_sound_view_t playback = {
        .set_levels = observe_sound_levels, .play = observe_sound_play, .context = &probe
    };
    ps2_object_audio_view_t audio = {
        .game_world = world, .camera_x = 1.5f, .camera_y = 1.5f,
        .world_fA4 = 1, .viewport_height = 480
    };
    ps2_graphic_sound_view_t sounds = {sound_bank, 1, &playback, &audio};
    ps2_graphic_t moving = {.flags = 1, .frames = 4, .frame_duration = 0.25f, .sound_id = -1};
    ps2_graphic_t standing = {.sound_id = -1};
    const ps2_graphic_t *graphics[] = {&moving, &standing};
    ps2_object_graphic_view_t change = {&sprites, graphics, 2};
    ps2_object_motion_view_t motion = {occupancy, NULL, 8.0f, 4.0f, 30, 15};
    ps2_object_derived_motion_view_t derived = {.base = &motion};
    ps2_object_initialization_view_t initialization = {.graphics = &change, .motion = &derived};
    ps2_object_vtable_t methods = {
        .set_state = ps2_func_268200, .state7 = ps2_func_267DD0, .state3 = ps2_func_267E60,
        .set_elevation = ps2_func_367F60, .reveal = ps2_func_368A70,
        .remove_vision = ps2_func_368AB0, .set_graphic = ps2_func_367FA0,
        .move = ps2_func_367EE0, .create_sprites = ps2_func_2641D0,
        .detach = ps2_func_268940, .remove_attachment = ps2_func_2689C0,
        .visibility_teardown = ps2_func_267EB0, .cache_footprint = ps2_func_268070,
        .initialize_ghost = ps2_func_1A9F40, .refresh_ghosts = ps2_func_1AA8A0,
        .leave_group = ps2_func_1520A0, .delete_object = ps2_func_2639D0
    };
    ps2_object_master_t ghost_master = {
        .type = 25, .id = 243, .base_id = 243, .unit_class = 39,
        .standing_graphic_id = -1, .creation_sound_id = -1, .create_ghost = ps2_func_1C48C0
    };
    ps2_object_master_t source_master = {
        .type = 50, .id = 83, .unit_class = 4, .f1A0 = -1,
        .f03 = 1, .f90 = 1, .f76 = 3, .f78 = 0xFF
    };
    ps2_object_master_t alternate_master = {.standing_graphic_id = 1};
    const ps2_object_master_t *masters[244] = {[4] = &alternate_master, [243] = &ghost_master};
    ps2_object_t *items[3][3][8] = {{{0}}};
    ps2_object_player_t players[3] = {{0}}, *player_ptrs[] = {&players[0], &players[1], &players[2]};
    ps2_object_color_t color = {.id = 9};
    ps2_object_index_record_t records[3][2] = {{{0}}}, *record_banks[3][1];
    int32_t counts[3][1] = {{1}, {1}, {1}}, cache = 0x55;
    const size_t capacity[] = {2};
    ps2_object_index_t indices[3];
    ps2_object_footprint_list_t footprints[3] = {{0}};
    ps2_object_selection_t selection = {.cache = &cache};
    ps2_object_reference_list_t pending[3] = {{0}};
    ps2_group_t group = {.id = 42}, sentinel = {0};
    ps2_group_workspace_t scratch = {0};
    ps2_group_member_t member = {0};
    int32_t group_id;
    ps2_group_view_t groups = {.registry = world, .sentinel = &sentinel, .workspace = &scratch,
                               .leave_group = ps2_group_leave_object};
    ps2_object_destruction_view_t destruction = {&world, NULL, &sprites, &methods};
    uint32_t words[32] = {0};
    ps2_sprite_list_t source_sprites = {0};
    ps2_object_t source = {
        .vtable = &methods, .master = &source_master, .owner = &players[0],
        .id = 700, .pool_type = 50, .state = 2, .heading = 5, .fC6 = 0xA7,
        .x = 1.5f, .y = 1.5f, .graphic = &moving, .sprites = &source_sprites
    };
    ps2_object_t *first, *second, *created;
    assert(occupancy && pool && world && nodes && statics && animated && visibility);
    ps2_object_registry_init(world);
    world->map = &map;
    world->map_objects = occupancy;
    world->visibility_tiles = words;
    world->initialization = &initialization;
    world->groups = &groups;
    world->players = player_ptrs;
    world->player_count = 3;
    assert(ps2_func_183150(nodes) == 1);
    ps2_func_366F90(pool);
    for(unsigned i = 0; i < PS2_POOL_TYPE25_COUNT; ++i)
        ps2_object_pool_type25_slot(pool, i)->vtable = &methods;
    for(unsigned i = 0; i < 3; ++i) {
        players[i] = (ps2_object_player_t){
            .master = masters, .master_count = 244, .pool = pool, .registry = world,
            .number = (int32_t)i, .vtable = &ps2_rge_object_player_vtable, .color = &color,
            .objects = {items[i][0], 0, 8, 0}, .flag1_objects = {items[i][1], 0, 8, 0},
            .flag4_objects = {items[i][2], 0, 8, 0}, .object_index = &indices[i],
            .footprints = &footprints[i], .selection = &selection,
            .pending_references = &pending[i]
        };
        assert(ps2_func_1ECBD0(&footprints[i], &players[i]) == 1);
        records[i][0] = (ps2_object_index_record_t){source.id, UINT32_C(0x81234567)};
        record_banks[i][0] = records[i];
        indices[i] = (ps2_object_index_t){record_banks[i], counts[i], 1, 1, capacity};
    }
    source_sprites.owner = &source;
    assert(ps2_func_182610(&source_sprites, &sprites, &moving, 9, -7, 23, 0) == 1);
    assert(ps2_func_268470(&source, &sprites, 37) == 1);
    words[9] = UINT32_C(0x00060000);
    assert(ps2_func_267EB0(&source) == 1);
    first = ps2_object_pool_type25_slot(pool, 0);
    second = ps2_object_pool_type25_slot(pool, 1);
    assert(first->ghost_source == &source && second->ghost_source == &source);
    assert(first->ghost_id == 700 && first->ghost_master == &source_master && first->ghost_owner == 0);
    assert(first->ghost_cell == &words[9] && first->ghost_f80 == 0 &&
           first->ghost_f84 == 4 && second->ghost_f84 == 2);
    assert(first->ghost_color == &color && first->ghost_f88 == 3 &&
           first->ghost_f89 == 255 && first->ghost_f8A == 0xA7);
    assert(first->heading == 5 && ps2_func_2684B0(first, &sprites) == 37);
    assert(first->sprites != &source_sprites && first->sprites->head != source_sprites.head &&
           first->sprites->head->sprite->f04 == -7 && first->sprites->head->sprite->f06 == 23);
    assert(counts[0][0] == 1 && counts[1][0] == 0 && counts[2][0] == 0);
    selection.primary = selection.items[0] = first;
    selection.count = 1;
    first->f36 = 0xA5;
    first->hitpoints = 123;
    assert(ps2_func_267DD0(first) == 1 && first->state == 7 && first->hitpoints == 0);
    assert(first->f36 == 0 && selection.count == 0 && selection.primary == NULL && cache == 0);
    source_master.type = 80;
    source_master.f1A0 = 4;
    source_master.f76 = 2;
    players[0].fog_visible_mask = 1;
    players[0].visibility = visibility;
    assert(ps2_func_1374E0(visibility, &map, &players[0]) == 1);
    words[9] |= 1;
    standing.sound_id = 0;
    sprites.sounds = &sounds;
    assert(ps2_func_1C48C0(&ghost_master, &players[1], &source, 1.5f, 1.5f, 0, &created) == 1);
    assert(created == ps2_object_pool_type25_slot(pool, 2) && created->graphic == &standing &&
           created->sprites->head->next == NULL && created->ghost_f89 == 9);
    assert(created->sprites->head->sprite->frame == 37 &&
           created->sprites->head->sprite->f04 == 0);
    assert(probe.calls == 0 && playback.disabled == 0 && sprites.sounds == &sounds);
    assert(ps2_func_25F6E0(&sound, &playback, 0, 0, -1, -1) == 1 && probe.calls == 2);
    source.state = 7;
    assert(ps2_func_1C48C0(&ghost_master, &players[2], &source, 1.5f, 1.5f, 0, &created) == 1);
    assert(created->ghost_source == NULL && created->ghost_id == -1 &&
           created->ghost_master == &source_master);
    assert(ps2_func_268200(created, 258) == 1 && created->state == 2);
    assert(ps2_func_267E60(created) == 1 && created->state == 2 && created->hitpoints == 0);
    assert(ps2_func_1C48C0(&ghost_master, &players[1], NULL, 1.5f, 1.5f, 0, &created) == 1);
    assert(created->state == 7 && created->ghost_source == NULL && created->ghost_master == NULL);
    assert(ps2_func_268200(created, 3) == 1 && created->state == 7);
    assert(ps2_func_268200(created, 256) == 1 && created->state == 0);
    {
        int16_t saved_count = players[1].flag4_objects.count;
        players[1].flag4_objects.count = players[1].flag4_objects.capacity;
        assert(ps2_func_1C48C0(NULL, &players[1], NULL, NAN, NAN, NAN, &created) == 1 &&
               created == NULL);
        players[1].flag4_objects.count = saved_count;
        ps2_object_pool_type25_slot(pool, 5)->vtable = NULL;
        assert(ps2_func_1C48C0(&ghost_master, &players[1], &source, 1, 1, 0, &created) == -1 &&
               created == NULL && ps2_object_pool_type25_slot(pool, 5)->pool_type == 0);
        ps2_object_pool_type25_slot(pool, 5)->vtable = &methods;
    }
    first->f64 = 42;
    first->f62 = 1;
    first->f58 = malloc(16);
    first->f5C = first->f5E = 2;
    players[1].f1B2E = INT16_MIN;
    group_id = first->id;
    group.ids = &group_id;
    group.members = &member;
    group.count = group.capacity = 1;
    sentinel.next = sentinel.prev = &group;
    group.next = group.prev = &sentinel;
    group.buckets.sentinel.next = group.buckets.sentinel.prev = &group.buckets.sentinel;
    assert(first->f58 != NULL);
    for(unsigned i = 0; i < PS2_POOL_TYPE25_COUNT; ++i) {
        ps2_object_t *object = ps2_object_pool_type25_slot(pool, i);
        if(object->pool_type != 0) {
            assert(ps2_func_2637C0(object, &destruction) == 1);
            assert(object->sprites == NULL && object->owner == NULL && object->tile == NULL);
        }
    }
    assert(group.count == 0 && group_id == -1 && group.flags == 2 && first->f64 == 42);
    assert(first->f58 == NULL && first->f5C == 0 && first->f5E == 0);
    assert(players[1].f1B2E == INT16_MAX && world->count == 0 && tiles[9].f0D == 0);
    {
        ps2_object_t *owned = calloc(1, sizeof(*owned));
        ps2_object_t indexed = {.vtable = &methods, .id = -1, .state = 7, .f64 = -1, .tile = tiles};
        assert(owned != NULL);
        owned->id = -1;
        owned->f64 = -1;
        owned->f58 = malloc(8);
        assert(owned->f58 != NULL);
        assert(ps2_func_2639D0(owned, &destruction, 65536) == 1 &&
               owned->vtable == &methods && owned->f58 == NULL);
        assert(ps2_func_2639D0(owned, &destruction, 65537) == 1);
        assert(ps2_func_2639D0(NULL, NULL, 1) == 1);
        tiles[0].f0F = 1;
        assert(ps2_func_2637C0(&indexed, NULL) == 1 &&
               indexed.tile == &tiles[0] && tiles[0].f0F == 1);
    }
    assert(ps2_func_1820F0(&source_sprites, nodes, 0) == 1);
    ps2_map_objects_release(occupancy);
    free(animated);
    free(statics);
    free(nodes);
    free(visibility);
    free(world);
    ps2_object_pool_release(pool);
    free(pool);
}

static const ps2_object_master_t *building_replacement_master;
static ps2_object_player_t *building_replacement_owner;

static const ps2_graphic_t *damage_seen[8];
static int damage_seen_count;
static int damage_record_graphic(ps2_object_t *self, const ps2_object_graphic_view_t *view,
                                 const ps2_graphic_t *graphic) {
    (void)self; (void)view;
    if(damage_seen_count < 8)
        damage_seen[damage_seen_count] = graphic;
    damage_seen_count++;
    return 1;
}

static void check_damage_graphics(void) {
    static ps2_graphic_t standing, light, heavy;
    ps2_object_damage_graphic_t entries[2] = {
        {.graphic = &light, .f04 = 25, .f05 = 2},
        {.graphic = &heavy, .f04 = 50, .f05 = 2}};
    ps2_object_master_t master = {.hitpoints = 100, .standing_graphic = &standing,
        .damage_graphics = entries, .damage_capacity = 2, .damage_count = 2};
    ps2_object_vtable_t vtable = {.set_graphic = damage_record_graphic};
    ps2_object_graphic_view_t graphics = {0};
    ps2_object_damage_view_t view = {.graphics = &graphics, .scale_x = 30, .scale_y = 15};
    ps2_object_t object = {.vtable = &vtable, .master = &master, .hitpoints = 100.0f};
    int16_t sx = 0, sy = 0;

    damage_seen_count = 0;
    assert(ps2_func_266430(&object, &view) == 1 && object.f34 == 0 && damage_seen_count == 0);
    object.hitpoints = 70.0f; /* 30% -> light */
    assert(ps2_func_266430(&object, &view) == 1 && object.f34 == 30);
    assert(damage_seen_count == 1 && damage_seen[0] == &light);
    object.hitpoints = 40.0f; /* 60% -> heavy; mode2 replacement keeps no standing restore */
    assert(ps2_func_266430(&object, &view) == 1 && object.f34 == 60);
    assert(damage_seen_count == 2 && damage_seen[1] == &heavy);
    object.hitpoints = 45.0f; /* same entry: only f34 changes */
    assert(ps2_func_266430(&object, &view) == 1 && object.f34 == 55 && damage_seen_count == 2);
    object.hitpoints = 100.0f; /* repaired: mode2 removal restores standing */
    assert(ps2_func_266430(&object, &view) == 1 && object.f34 == 0);
    assert(damage_seen_count == 3 && damage_seen[2] == &standing);
    master.hitpoints = 0; object.hitpoints = 10.0f; object.f34 = 7;
    assert(ps2_func_266430(&object, &view) == 1 && object.f34 == 7 && damage_seen_count == 3);
    master.hitpoints = 100; master.damage_count = 0;
    assert(ps2_func_266430(&object, &view) == 1 && object.f34 == 7);

    ps2_func_1D0350(30, 15, 1.5f, 0.5f, 0.0f, &sx, &sy, 4, -2);
    assert(sx == 64 && sy == -17);
}

static int owner_helper_vt5C_calls;
static int owner_helper_vt5C(ps2_behavior_state_t *self, int32_t value) {
    (void)self;
    assert(value == 1);
    owner_helper_vt5C_calls++;
    return 1;
}
static int owner_helper_state3_calls;
static int owner_helper_state3(ps2_object_t *self) {
    (void)self;
    owner_helper_state3_calls++;
    return 1;
}

static int owner_b8_keep, owner_b8_vt5C_value = 99;
static int owner_b8_query_34(ps2_action_state_t *action) { (void)action; return owner_b8_keep; }
static int owner_b8_vt5C(ps2_behavior_state_t *state, int32_t value) {
    (void)state; owner_b8_vt5C_value = value; return 1;
}

static void check_owner_change_helpers(void) {
    ps2_object_player_t *player = calloc(1, sizeof(*player));
    float resources[40] = {0};
    int32_t app = 0;
    ps2_object_master_t master = {.type = 0x46, .unit_class = 3};
    ps2_object_vtable_t vtable = {.state3 = owner_helper_state3};
    ps2_object_t object = {.vtable = &vtable, .master = &master};
    ps2_behavior_state_t state;
    int16_t event = 0x1FA;
    int32_t target = 0x262;

    assert(player != NULL);
    player->resources = resources;
    player->counts_a.by_class[3] = 100;
    player->counts_a.by_class[27] = 50;
    player->counts_a.by_class[39] = 30;
    player->counts_a.by_class[52] = 10;
    player->counts_a.by_class[49] = 9;
    assert(ps2_func_207DB0(player) == 199 && ps2_func_2E00D0(player, &object, &app) == 0);
    player->counts_a.by_class[49] = 10;
    assert(ps2_func_2E00D0(player, &object, &app) == 1);
    master.unit_class = 4; /* attribute11 against trunc(attribute32) */
    resources[11] = 7.0f; resources[32] = 7.9f;
    assert(ps2_func_2E00D0(player, &object, &app) == 0);
    resources[11] = 8.0f;
    assert(ps2_func_2E00D0(player, &object, &app) == 1);
    app = 1; /* live application field caps at100 */
    assert(ps2_func_2E00D0(player, &object, &app) == 0);
    resources[11] = 100.5f;
    assert(ps2_func_2E00D0(player, &object, &app) == 1);
    master.type = 0x45;
    assert(ps2_func_2E00D0(player, &object, &app) == 0);

    /* 150F50: 0x262 only matches when f44[2] is0x262/0x268; queue shrinks. */
    memset(&state, 0, sizeof(state));
    state.f32 = 3; state.f34 = 4; state.f35 = 2;
    state.f40 = calloc(4, sizeof(*state.f40));
    assert(state.f40 != NULL);
    memcpy(state.f40[1].payload + 2, &event, sizeof(event));
    memcpy(state.f40[1].payload + 6, &target, sizeof(target));
    state.f44[0] = -1; state.f44[2] = 0x262; state.f44[3] = 9; state.f44[4] = 5;
    owner_helper_vt5C_calls = 0;
    assert(ps2_func_150F50(&state, 0xABCDu, owner_helper_vt5C) == 1);
    assert(owner_helper_vt5C_calls == 1 && state.f44[3] == -1 && state.f60[2] == 9);
    assert(state.f138 == 0xABCDu && state.f32 == 0 && state.f34 == 2);
    assert(state.f40[0].id == -1 && state.f40[1].id == -1 && state.f40[1].payload[2] == 0);
    state.f32 = 1; state.f44[2] = 0x263; state.f44[3] = 4;
    memcpy(state.f40[0].payload + 2, &event, sizeof(event));
    memcpy(state.f40[0].payload + 6, &target, sizeof(target));
    assert(ps2_func_150F50(&state, 1, NULL) == 1 && state.f44[3] == 4 && state.f34 == 2);
    free(state.f40);

    /* 2742C0/2796E0 class no-ops; otherwise flag0x200 and live vt+80. */
    owner_helper_state3_calls = 0;
    master.unit_class = 0x2A;
    assert(ps2_func_2742C0(&object) == 1 && ps2_func_2796E0(&object) == 1);
    master.unit_class = 0x3A; object.carried_amount = 0.5f;
    assert(ps2_func_2742C0(&object) == 1 && ps2_func_2796E0(&object) == 1);
    assert(object.flags == 0 && owner_helper_state3_calls == 0);
    master.unit_class = 4;
    assert(ps2_func_2742C0(&object) == 1 && (object.flags & 0x200) && owner_helper_state3_calls == 1);
    player->ai_exploration = NULL;
    assert(ps2_func_2E1870(player, 6, -1, 0, 10001, -1, 1.0f, 2.0f) == 1);

    /* 274970 recolors fD0 records before the missing-destination-master no-op. */
    {
        const ps2_object_master_t *bank[1] = {NULL};
        uint8_t record[8] = {0};
        ps2_object_owner_change_view_t change = {0};
        master.id = 0; master.unit_class = 4;
        player->master = bank; player->master_count = 1; player->number = 6;
        object.id = 3; object.fD0[2] = record; object.flags = 0;
        assert(ps2_func_274970(&object, player, &change) == 1);
        assert(record[5] == 6 && object.master == &master && object.flags == 0);
        object.id = -1; record[5] = 0;
        assert(ps2_func_274970(&object, player, &change) == 1 && record[5] == 0);
    }

    /* 1950D0/13AA40: vt+34 keeps the head action; then vt+5C(0) and 14BCE0. */
    {
        static const ps2_action_methods_t methods = {.query_34 = owner_b8_query_34};
        ps2_action_state_t action = {.methods = &methods};
        ps2_action_node_t node = {.action = &action};
        ps2_object_action_list_t list = {.head = NULL};
        ps2_behavior_state_t state = {0};
        ps2_behavior_slot_t slot = {.state = &state};
        ps2_object_owner_change_view_t change = {.behavior_vt5C = owner_b8_vt5C};
        ps2_object_t unit = {0};
        assert(ps2_func_1397A0(&list) == 0);
        list.head = &node;
        owner_b8_keep = 2;
        assert(ps2_func_1397A0(&list) == 2);
        unit.fCC = &list;
        state.f44[3] = 5; state.f44[4] = 7; state.f50[0] = 3.0f;
        assert(ps2_func_1950D0(&unit, player, &change) == 1);
        assert(list.head == &node && owner_b8_vt5C_value == 99);
        unit.fC8 = &slot;
        assert(ps2_func_1950D0(&unit, player, &change) == 1);
        assert(owner_b8_vt5C_value == 0 && state.f44[3] == -1 && state.f44[4] == -1);
        assert(state.f60[2] == 5 && state.f60[3] == 7 && state.f50[0] == -1.0f);
        list.head = NULL;
        assert(ps2_func_13AA40(&unit, NULL) == 1);
    }
    free(player);
}

static void check_base_owner_change(const ps2_los_tables_t *tables) {
    ps2_object_registry_t *world = malloc(sizeof(*world));
    ps2_visibility_t *visibility = malloc(2 * sizeof(*visibility));
    ps2_scn_tile_t tiles[9] = {{0}};
    ps2_scn_map_t map = {3, 3, tiles};
    uint32_t plane[9];
    ps2_graphic_t old_graphics[2] = {{.layer = 7}, {.layer = 7}};
    ps2_graphic_t new_graphics[2] = {{.layer = 7}, {.layer = 7}};
    ps2_object_master_t old_master = {
        .type = 10, .id = 0, .hitpoints = 20, .f77 = 2,
        .standing_graphic = &old_graphics[0], .dying_graphic = &old_graphics[1],
        .storage = {{0, 5, 2}, {-1, 0, 0}, {-1, 0, 0}}
    };
    ps2_object_master_t new_master = {
        .type = 10, .id = 0, .hitpoints = 80, .f77 = 2,
        .standing_graphic = &new_graphics[0], .dying_graphic = &new_graphics[1],
        .storage = {{0, 7, 2}, {-1, 0, 0}, {-1, 0, 0}}
    };
    const ps2_object_master_t *old_masters[] = {&old_master};
    const ps2_object_master_t *new_masters[] = {&new_master};
    const ps2_object_vtable_t methods = {
        .set_graphic = ps2_func_2673D0, .notify_event = ps2_func_196AD0,
        .reveal = ps2_func_368A70, .remove_vision = ps2_func_368AB0
    };
    assert(world != NULL && visibility != NULL);
    for(int mode = 0; mode < 5; ++mode) {
        ps2_object_t *old_items[3][4] = {{0}}, *new_items[3][4] = {{0}};
        float old_resources[200] = {10}, new_resources[200] = {20};
        int32_t selection_cache = 27;
        ps2_object_selection_t selection = {.cache = &selection_cache};
        ps2_object_registry_init(world);
        world->map = &map;
        world->visibility_tiles = plane;
        world->current_player = -1;
        world->los_tables = tables;
        old_master.los = mode == 4 ? 1 : 0;
        new_master.los = mode == 4 ? 2 : 0;
        for(int i = 0; i < 9; ++i)
            plane[i] = 0x30001;
        ps2_object_player_t old_owner = {
            .master_count = 1, .master = old_masters, .registry = world,
            .number = 0, .vtable = &ps2_rge_object_player_vtable,
            .selection = &selection,
            .visibility = &visibility[0],
            .resources = old_resources, .resource_count = 200,
            .objects = {old_items[0], 0, 4, 0}, .flag1_objects = {old_items[1], 0, 4, 0},
            .flag4_objects = {old_items[2], 0, 4, 0}
        };
        ps2_object_player_t new_owner = {
            .master_count = 1, .master = new_masters, .registry = world,
            .number = 1, .vtable = &ps2_rge_object_player_vtable,
            .visibility = &visibility[1],
            .resources = new_resources, .resource_count = 200,
            .objects = {new_items[0], 0, 4, 0}, .flag1_objects = {new_items[1], 0, 4, 0},
            .flag4_objects = {new_items[2], 0, 4, 0}
        };
        assert(ps2_func_1374E0(&visibility[0], &map, &old_owner) == 1);
        assert(ps2_func_1374E0(&visibility[1], &map, &new_owner) == 1);
        memset(visibility[0].buffer, 1, 9);
        memset(visibility[1].buffer, 0, 9);
        ps2_object_t object = {
            .vtable = &methods, .master = &old_master, .owner = &old_owner,
            .graphic = &old_graphics[mode & 1], .id = 9, .hitpoints = 12,
            .pool_type = 10, .flags = (mode & 1) == 0 ? 0 : 5,
            .f36 = mode >= 2 ? 1 : 0, .state = mode >= 3 ? 2 : 0,
            .x = 1.25f, .y = 1.25f
        };
        if(mode >= 2) {
            selection.primary = &object;
            selection.items[0] = &object;
            selection.count = 1;
        }
        object.player_index = (int16_t)ps2_func_2077B0(
            &old_owner, &object, (uint8_t)(object.flags & 1), (uint8_t)(object.flags & 4));
        assert(object.player_index == 0 && world->count == 1);
        new_masters[0] = NULL;
        assert(ps2_func_267530(&object, &new_owner, NULL) == 1);
        assert(object.owner == &old_owner && object.master == &old_master &&
               object.hitpoints == 12 && old_resources[0] == 10 && new_resources[0] == 20 &&
               world->count == 1);
        assert(mode < 2 || (selection.primary == &object && selection.count == 1 &&
               object.f36 == 1 && selection_cache == 27));
        new_masters[0] = &new_master;
        assert(ps2_func_267530(&object, &new_owner, NULL) == 1);
        assert(object.owner == &new_owner && object.master == &new_master &&
               object.hitpoints == 48 && object.graphic == &new_graphics[mode & 1] &&
               object.previous_graphic == &old_graphics[mode & 1] &&
               old_resources[0] == 5 && new_resources[0] == 27 &&
               world->count == 1 && world->objects[9] == &object);
        assert(((mode & 1) == 0 ? old_owner.objects.count : old_owner.flag1_objects.count) == 0);
        assert(((mode & 1) == 0 ? new_owner.objects.count : new_owner.flag1_objects.count) == 1);
        assert(mode < 2 || (selection.primary == NULL && selection.items[0] == NULL &&
               selection.count == 0 && object.f36 == 0 && selection_cache == 0));
        if(mode == 4) {
            for(int i = 0; i < 9; ++i)
                assert(visibility[0].counts[i] == 0 && visibility[1].counts[i] == 1 &&
                       plane[i] == 0x30002 && tiles[i].f09 == 0);
        }
    }
    free(visibility);
    free(world);
}

static int building_replace_state(ps2_object_t *self, int32_t state) {
    self->state = (uint8_t)state;
    self->master = building_replacement_master;
    self->owner = building_replacement_owner;
    return 1;
}

static void check_object_initializers(void) {
    ps2_scn_tile_t tiles[32] = {{0}};
    ps2_scn_map_t map = {8, 4, tiles};
    ps2_map_objects_t *occupancy = ps2_map_objects_create(&map);
    ps2_object_registry_t *registry = malloc(sizeof(*registry));
    ps2_object_master_t master = {
        .type = 10, .hitpoints = 5, .f77 = 2,
        .creation_sound_id = -1,
        .storage = {{2, 12.5f, 0}, {1, 2.5f, 1}, {-1, 0, 0}}
    };
    const ps2_object_master_t *masters[] = {&master};
    ps2_graphic_t graphic = {.layer = 7, .angles = 8, .flags = 4, .sound_id = -1};
    const ps2_graphic_t *graphics[] = {&graphic};
    ps2_object_t *items[3][16] = {{0}};
    float resources[200] = {0};
    const ps2_object_vtable_t methods = {
        .set_elevation = ps2_func_367F60,
        .reveal = ps2_func_368A70, .remove_vision = ps2_func_368AB0,
        .set_graphic = ps2_func_367FA0, .move = ps2_func_367EE0,
        .create_sprites = ps2_func_2641D0, .clear_vectors = ps2_func_1DED60,
        .refresh_heading = ps2_func_1DCF10, .speed = ps2_func_1DEA80,
        .create_actions = ps2_func_36A840, .create_behavior = ps2_func_276D50
    };
    const ps2_object_vtable_t missing = {0};
    ps2_object_motion_view_t motion = {occupancy, NULL, 8.0f, 4.0f, 30, 15};
    const ps2_object_derived_motion_view_t derived = {.base = &motion};
    const ps2_object_graphic_view_t change = {.graphics = graphics, .graphic_count = 1};
    const ps2_object_initialization_view_t initialization = {.graphics = &change, .motion = &derived};
    ps2_object_player_t player = {
        .registry = registry, .master = masters, .master_count = 1,
        .objects = {items[0], 0, 16, 0}, .flag1_objects = {items[1], 0, 16, 0},
        .flag4_objects = {items[2], 0, 16, 0},
        .vtable = &ps2_rge_object_player_vtable,
        .resources = resources, .resource_count = sizeof(resources) / sizeof(*resources)
    };
    ps2_object_t objects[3] = {{0}}, failed = {.vtable = &missing, .pool_type = 10};
    ps2_object_t reset = {
        .flags = 0xFFFF, .id = 123, .x = -17, .pool_type = 25,
        .graphic = &graphic, .previous_graphic = &graphic,
        .f20 = &failed, .f54 = &failed, .f60 = 42, .f62 = 9, .f64 = 9,
        .f5C = 7, .f5E = 8, .player_index = 5, .f34 = 13
    };
    assert(occupancy != NULL && registry != NULL);
    {
        ps2_object_t buffer = {.pool_type = 29, .f7C = 1.25f, .f68 = 123};
        ps2_object_vector_t *old;
        assert(ps2_func_1DEDB0(&buffer, 0) == 0 && buffer.f88 == NULL);
        assert(ps2_func_1DEDB0(&buffer, 2) == 1 && buffer.f8E == 2);
        buffer.f88[0] = (ps2_object_vector_t){-0.0f, INFINITY, -7.5f};
        buffer.f8C = 1;
        old = buffer.f88;
        assert(ps2_func_1DEDB0(&buffer, 1) == 0 && buffer.f88 == old);
        assert(ps2_func_1DEDB0(&buffer, 4) == 1 && buffer.f8C == 1 && buffer.f8E == 4);
        assert(signbit(buffer.f88[0].x) && isinf(buffer.f88[0].y) && buffer.f88[0].z == -7.5f);
        for(int i = 1; i < 4; ++i)
            assert(buffer.f88[i].x == 0 && !signbit(buffer.f88[i].x) &&
                   buffer.f88[i].y == 0 && buffer.f88[i].z == 0);
        old = buffer.f88;
        assert(ps2_func_1DEDB0(&buffer, -1) == 0 && buffer.f88 == old);
        assert(ps2_func_1DEDB0(&buffer, 32768) == -1 && buffer.f88 == old);
        assert(ps2_func_1DEDB0(&buffer, 0) == 0 && buffer.f88 == old);
        assert(ps2_func_369AA0(&buffer) == 1 && buffer.f88 == old && buffer.f8C == 1);
        buffer.pool_type = 30;
        assert(ps2_func_369AA0(&buffer) == 1 && buffer.f88 == NULL &&
               buffer.f8C == 0 && buffer.f8E == 0 && buffer.f7C == 1.25f && buffer.f68 == 123);
        assert(ps2_func_1DED60(&buffer) == 1);
    }
    ps2_object_registry_init(registry);
    registry->map = &map;
    assert(ps2_func_263700(&reset, NULL, NULL, NULL, 0, NAN, NAN, NAN) == 1);
    assert(reset.flags == 0 && reset.graphic == NULL && reset.previous_graphic == NULL);
    assert(reset.f60 == -1 && reset.f62 == 0 && reset.f54 == NULL && reset.f64 == -1);
    assert(reset.f5C == 0 && reset.f5E == 0 && reset.player_index == -1);
    assert(reset.f20 == &failed && reset.id == 123 && reset.x == -17 && reset.f34 == 13);
    for(int i = 0; i < 3; ++i) {
        ps2_object_t *object = &objects[i];
        object->vtable = &methods;
        object->pool_type = i == 2 ? 25 : 10;
        object->f20 = &failed;
        object->f34 = object->f36 = object->f37 = object->f3A = object->f3B = 255;
        master.type = i == 2 ? 25 : 10;
        master.hitpoints = i == 1 ? 0 : 5;
        assert(ps2_func_263700(object, &initialization, &master, &player,
                               i == 1 ? 256 : -1, 1.25f, 1.5f, 7.0f) == 1);
        assert(object->master == &master && object->owner == &player && object->id == i);
        assert(object->hitpoints == master.hitpoints && object->state == 2);
        assert(object->flags == (i == 0 ? 1 : i == 1 ? 0 : 4));
        assert(object->player_index == 0 && object->carried_resource == 2 &&
               object->carried_amount == 12.5f);
        assert(object->tile == &tiles[9] && object->x == 1.25f && object->y == 1.5f &&
               object->z == 0 && object->graphic == &graphic && object->previous_graphic == NULL);
        assert(object->heading < 8 && object->sprites == NULL && object->f20 == NULL);
        assert((object->f34 | object->f36 | object->f37 | object->f3A | object->f3B) == 0);
        assert(registry->objects[i] == object && registry->count == i + 1);
        assert(resources[1] == (float)(i + 1) * 2.5f && tiles[9].f0D == i + 1);
    }
    assert(player.objects.items[0] == &objects[1] &&
           player.flag1_objects.items[0] == &objects[0] &&
           player.flag4_objects.items[0] == &objects[2]);
    assert(ps2_func_263700(&failed, &initialization, &master, &player,
                           1, 1, 1, 0) == -1);
    assert(failed.id == 3 && failed.tile == NULL && resources[1] == 10.0f && registry->count == 3);
    {
        ps2_static_sprite_pool_t *statics = calloc(1, sizeof(*statics));
        ps2_animated_sprite_pool_t *animated = calloc(1, sizeof(*animated));
        ps2_sprite_node_pool_t *nodes = malloc(sizeof(*nodes));
        ps2_object_action_pool_t *actions = malloc(sizeof(*actions));
        const ps2_sprite_creation_view_t sprites = {statics, animated, nodes, NULL};
        const ps2_object_graphic_view_t list_change = {&sprites, graphics, 1};
        const ps2_object_initialization_view_t list_initialization = {
            .graphics = &list_change, .motion = &derived, .actions = actions
        };
        ps2_object_t with_list = {.vtable = &methods, .pool_type = 20, .f68 = 99};
        assert(statics != NULL && animated != NULL && nodes != NULL && actions != NULL);
        assert(ps2_func_183150(nodes) == 1);
        assert(ps2_func_366760(actions) == 1);
        assert(ps2_func_151A80(&with_list, NULL, NULL, NULL, 0, 0, 0, 0) == 1);
        assert(with_list.f68 == 99);
        assert(ps2_func_151A80(&with_list, &list_initialization, &master, &player,
                               256, 1.5f, 1.5f, 0) == 1);
        assert(with_list.f68 == 0 && with_list.sprites != NULL && with_list.heading == 0);
        assert(with_list.sprites->owner == &with_list && with_list.sprites->head != NULL);
        assert(with_list.sprites->head->sprite->graphic == &graphic &&
               with_list.sprites->head->sprite->active == 1);
        assert(ps2_func_1824A0(with_list.sprites, nodes) == 1);
        free(with_list.sprites);
        {
            ps2_object_t derived_object = {.vtable = &methods, .pool_type = 30, .f68 = 99};
            master.terrain_effect_id = -1;
            graphic.flags = 6;
            assert(ps2_func_1DBEA0(&derived_object, NULL, NULL, NULL, 0, 0, 0, 0) == 1);
            assert(derived_object.f68 == 99 && derived_object.f88 == NULL &&
                   derived_object.f8C == 0 && derived_object.f8E == 0 &&
                   derived_object.f9C.x == 1 && derived_object.fA8.z == -1);
            assert(ps2_func_1DBEA0(&derived_object, &list_initialization, &master, &player,
                                   -256, 1.5f, 1.5f, 0) == 1);
            assert(derived_object.f68 == 0 && derived_object.sprites != NULL &&
                   derived_object.sprites->head != NULL && derived_object.heading < 8 &&
                   derived_object.f7C >= 0 && derived_object.f7C <= 0x1.921fb6p+2f);
            assert(ps2_func_1824A0(derived_object.sprites, nodes) == 1);
            free(derived_object.sprites);
        }
        for(int i = 0; i < 2; ++i) {
            ps2_object_t action_object = {
                .vtable = &methods, .pool_type = i == 0 ? 40 : 50, .fC5 = 9,
                .fF4 = 11, .fF8 = 12, .fFC = 13, .fC8 = &with_list
            };
            assert((i == 0 ? ps2_func_139A10 : ps2_func_194C60)(
                &action_object, NULL, NULL, NULL, 0, 0, 0, 0) == 1);
            assert(action_object.fC8 == NULL && action_object.fC5 == 9 &&
                   action_object.fF4 == 11 && action_object.fFC == 13);
            assert((i == 0 ? ps2_func_139A10 : ps2_func_194C60)(
                &action_object, &list_initialization, &master, &player, 256, 1.5f, 1.5f, 0) == 1);
            assert(action_object.fC5 == 0 && action_object.fCC == &actions->lists[i] &&
                   action_object.fCC->kind == 1 && action_object.fCC->owner == &action_object);
            assert(action_object.fF4 == (i == 0 ? 11u : 0u) &&
                   action_object.fF8 == (i == 0 ? 12u : 0u) &&
                   action_object.fFC == (i == 0 ? 13u : 0u));
            assert(ps2_func_1824A0(action_object.sprites, nodes) == 1);
            free(action_object.sprites);
        }
        {
            ps2_behavior_pool_t *behaviors = calloc(1, sizeof(*behaviors));
            ps2_behavior_state_t *states = calloc(PS2_BEHAVIOR_SLOT_COUNT, sizeof(*states));
            ps2_behavior_point_pool_t points = {0};
            ps2_object_initialization_view_t creatable = list_initialization;
            ps2_object_t unit = {
                .vtable = &methods, .pool_type = 70, .f11C = 7, .f119 = 9,
                .f10C = 5, .f10E = 6, .f110 = 7, .f114 = 8, .f120 = 9, .f124 = 10
            };
            const uint8_t zero[sizeof(unit.f100)] = {0};
            assert(behaviors != NULL && states != NULL);
            for(size_t i = 0; i < PS2_BEHAVIOR_SLOT_COUNT; ++i) {
                assert(ps2_func_1460C0(&states[i]) == 1);
                behaviors->slots[i].state = &states[i];
            }
            assert(ps2_func_2C2C20(behaviors, &points) == 1);
            creatable.behaviors = behaviors;
            creatable.behavior_points = &points;
            memset(unit.f100, 0x5A, sizeof(unit.f100));
            assert(ps2_func_272C20(&unit, NULL, NULL, NULL, 0, 0, 0, 0) == 1);
            assert(unit.f11C == 7 && unit.f119 == 0 && unit.f10C == 0 &&
                   unit.f10E == -1 && unit.f110 == -1 && unit.f114 == -1 &&
                   unit.f120 == 0 && unit.f124 == 0 && memcmp(unit.f100, zero, sizeof(zero)) == 0);
            master.type = 70;
            master.unit_class = 18;
            master.f148 = -0.0f;
            master.costs[0] = (ps2_object_cost_t){0, 17, 1};
            master.costs[1] = (ps2_object_cost_t){-1, 200, 1};
            master.costs[2] = (ps2_object_cost_t){7, -5, 1};
            resources[65] = 32.768f;
            assert(ps2_func_272C20(&unit, &creatable, &master, &player, 1, 1.5f, 1.5f, 0) == 1);
            assert(unit.fC8 == &behaviors->slots[0] && states[0].f2B == 5 &&
                   states[0].owner == &unit && unit.fCC->kind == 2 && unit.f11C == 0 &&
                   unit.f10C == -32768 && signbit(unit.f120) &&
                   unit.carried_resource == 34 && unit.carried_amount == 100 &&
                   (unit.flags & 0x80) != 0 && resources[98] == 12 && resources[164] == 12);
            assert(ps2_func_2C2DC0(behaviors, unit.fC8, NULL, &points) == 1);
            assert(ps2_func_1824A0(unit.sprites, nodes) == 1);
            free(unit.sprites);
            for(int limit = 0; limit < 3; ++limit) {
                ps2_object_t cost_unit = {.vtable = &methods, .pool_type = 70};
                master.type = limit == 1 ? 80 : 70;
                player.resource_count = limit == 0 ? 100 : limit == 1 ? 66 : 65;
                assert(ps2_func_272C20(&cost_unit, &creatable, &master, &player,
                                       1, 1.5f, 1.5f, 0) == (limit == 2 ? -1 : 1));
                assert(cost_unit.fC8 == &behaviors->slots[0] &&
                       resources[98] == 24 && resources[164] == 12);
                assert(ps2_func_2C2DC0(behaviors, cost_unit.fC8, NULL, &points) == 1);
                assert(ps2_func_1824A0(cost_unit.sprites, nodes) == 1);
                free(cost_unit.sprites);
            }
            {
                ps2_object_vtable_t building_methods = methods;
                ps2_object_initialization_view_t building_view = creatable;
                ps2_object_derived_motion_view_t building_motion = derived;
                ps2_scn_region_table_t regions;
                const ps2_object_overlap_view_t overlap = {0};
                ps2_object_player_t *players[] = {&player};
                ps2_object_t building = {
                    .pool_type = 80, .f178 = 19, .f154 = 42,
                    .f168 = 7, .f16A = 8, .f15A = 3,
                    .f150 = (ps2_object_production_t *)(uintptr_t)9
                };
                assert(ps2_scn_region_table_init(&regions) == 1);
                building_motion.regions = &regions;
                building_view.motion = &building_motion;
                building_methods.set_state = ps2_func_268200;
                building.vtable = &building_methods;
                building_view.overlap = &overlap;
                registry->players = players;
                registry->player_count = 1;
                registry->map_objects = occupancy;
                master.type = 80;
                master.unit_class = 51;
                master.build_time = 12;
                master.f1A0 = -1;
                player.resource_count = sizeof(resources) / sizeof(*resources);
                for(size_t i = 0; i < 4; ++i)
                    master.f178[i] = -1;
                assert(ps2_func_26B360(&building, &building_view, &master, &player,
                                       1, 1.5f, 1.5f, 0) == 1);
                assert(building.pool_type == 80 && building.state == 0 &&
                       building.construction == 12 && building.f174 == 0 &&
                       building.f178 == -1 && building.f154 == -1 &&
                       building.f168 == -1 && building.f16A == -1 &&
                       building.f15A == 0xFF && building.f150 == NULL &&
                       building.f128 != NULL && building.f12C != NULL && building.f14C != NULL &&
                       building.f128 != building.f12C && building.f12C != building.f14C);
                for(size_t i = 0; i < 4; ++i)
                    assert(building.child[i] == NULL);
                {
                    ps2_object_master_t live_master = {
                        .type = 80, .unit_class = 39, .f170 = 43, .f1A0 = -1,
                        .f178 = {-1, -1, -1, -1}
                    };
                    const ps2_object_master_t *live_masters[] = {&live_master};
                    ps2_object_player_t replacement = player;
                    ps2_object_player_t *live_players[] = {&player, &replacement};
                    ps2_object_vtable_t switching_methods = building_methods;
                    ps2_object_t switching = {.pool_type = 80, .vtable = &switching_methods};
                    replacement.number = 1;
                    replacement.master = live_masters;
                    building_replacement_master = &live_master;
                    building_replacement_owner = &replacement;
                    switching_methods.set_state = building_replace_state;
                    registry->players = live_players;
                    registry->player_count = 2;
                    master.create = object_create;
                    master.f178[0] = 0;
                    master.f180[0] = 0.25f;
                    master.f190[0] = -0.25f;
                    memset(&object_fixture, 0, sizeof(object_fixture));
                    assert(ps2_func_26BA70(&switching, &building_view, &master, &player,
                                           1.5f, 1.5f, 0) == 1);
                    assert(switching.master == &live_master && switching.owner == &replacement &&
                           switching.heading == 43 && object_fixture.calls == 1 &&
                           object_fixture.object.master == &master &&
                           object_fixture.object.owner == &player &&
                           object_fixture.x == 1.75f && object_fixture.y == 1.25f &&
                           object_fixture.z == 0 && switching.child[0] == &object_fixture.object &&
                           object_fixture.object.f130 == &switching);
                    assert(ps2_func_2C2DC0(behaviors, switching.fC8, NULL, &points) == 1);
                    assert(ps2_func_1824A0(switching.sprites, nodes) == 1);
                    free(switching.sprites);
                    switching = (ps2_object_t){.pool_type = 80, .vtable = &switching_methods};
                    master.f178[0] = -2;
                    object_fixture.calls = 0;
                    assert(ps2_func_26BA70(&switching, &building_view, &master, &player,
                                           1.5f, 1.5f, 0) == -1);
                    assert(switching.heading == 43 && object_fixture.calls == 0 &&
                           switching.child[0] == NULL && switching.f128 == NULL);
                    assert(ps2_func_2C2DC0(behaviors, switching.fC8, NULL, &points) == 1);
                    assert(ps2_func_1824A0(switching.sprites, nodes) == 1);
                    free(switching.sprites);
                    master.create = NULL;
                    master.f178[0] = -1;
                    registry->players = players;
                    registry->player_count = 1;
                    building_replacement_master = NULL;
                    building_replacement_owner = NULL;
                }
                {
                    uint32_t visibility[32] = {[9] = 0x1234};
                    ps2_object_footprint_list_t *footprints = calloc(1, sizeof(*footprints));
                    ps2_object_t base_only = {
                        .vtable = &building_methods, .master = &master, .owner = &player,
                        .pool_type = 80, .id = 77, .x = 1.5f, .y = 1.5f,
                        .f15A = 7, .f178 = 19
                    };
                    assert(footprints != NULL);
                    assert(ps2_func_1ECBD0(footprints, &player) == 1);
                    master.unit_class = 39;
                    player.footprints = footprints;
                    registry->visibility_tiles = visibility;
                    assert(ps2_func_26B360(&base_only, NULL, NULL, NULL,
                                           0, 0, 0, 0) == 1);
                    assert(footprints->count == 1 && footprints->objects[0] == &base_only &&
                           footprints->cells[0] == &visibility[9] &&
                           footprints->cell_words[0] == 0x1234 &&
                           (base_only.flags & 0x8000) != 0 &&
                           base_only.f15A == 0xFF && base_only.f178 == -1);
                    assert(ps2_func_26B360(&base_only, NULL, NULL, NULL,
                                           0, 0, 0, 0) == 1);
                    assert(footprints->count == 1 && (base_only.flags & 0x8000) == 0);
                    registry->visibility_tiles = NULL;
                    player.footprints = NULL;
                    free(footprints);
                }
                assert(ps2_func_2C2DC0(behaviors, building.fC8, NULL, &points) == 1);
                assert(ps2_func_1824A0(building.sprites, nodes) == 1);
                free(building.sprites);
                ps2_scn_region_table_release(&regions);
                registry->players = NULL;
                registry->player_count = 0;
                registry->map_objects = NULL;
            }
            player.resource_count = sizeof(resources) / sizeof(*resources);
            free(states);
            free(behaviors);
        }
        {
            ps2_object_t exhausted = {.vtable = &methods, .pool_type = 40, .fC5 = 9};
            for(size_t i = 0; i < PS2_OBJECT_ACTION_LIST_COUNT; ++i)
                actions->lists[i].kind = 1;
            assert(ps2_func_139A10(&exhausted, &list_initialization, &master, &player,
                                   1, 1.5f, 1.5f, 0) == -1);
            assert(exhausted.fCC == NULL && exhausted.fC5 == 0 && exhausted.sprites != NULL);
            assert(ps2_func_1824A0(exhausted.sprites, nodes) == 1);
            free(exhausted.sprites);
        }
        free(actions);
        free(nodes);
        free(animated);
        free(statics);
    }
    ps2_map_objects_release(occupancy);
    free(registry);
    {
        ps2_path_pools_t *paths = calloc(1, sizeof(*paths));
        ps2_path_node_t root = {.next = &root, .prev = &root};
        ps2_path_world_view_t world = {.pools = paths, .root = &root};
        ps2_object_t object = {.vtable = &methods, .pool_type = 30, .flags = 0x60, .fC0 = 91};
        ps2_path_node_t *node;
        assert(paths != NULL && ps2_func_1FCB60(paths) == 1);
        object.fB4 = ps2_func_1FC4F0(paths);
        object.fB8 = object.fB4;
        object.fBC = ps2_func_1FC3B0(paths);
        node = ps2_func_333500(&world);
        assert(object.fB4 != NULL && object.fBC != NULL && node != NULL);
        node->f22 = 1;
        object.fB4->node = node;
        object.fB4->f0C = 0;
        assert(ps2_func_1DEDB0(&object, 4) == 1);
        assert(ps2_func_1E3710(&object, &world) == 1);
        assert(object.fB4 == NULL && object.fB8 == NULL && object.fBC == NULL &&
               object.f88 == NULL && object.flags == 0x20 && object.fC0 == 0 && world.count == 0);
        object.vtable = &missing;
        object.f70 = 5;
        object.fC4 = 7;
        object.f90 = 9;
        object.fC0 = 91;
        assert(ps2_func_1E3710(&object, &world) == -1 && object.f70 == 0 &&
               object.fC4 == 0 && object.f90 == 9 && object.fC0 == 91);
        free(paths);
    }
}

static void check_object_movement(const ps2_los_tables_t *tables) {
    ps2_scn_tile_t tiles[32] = {{0}};
    ps2_scn_map_t map = {8, 4, tiles};
    uint32_t words[32] = {0}, obstruction_words[32] = {0};
    ps2_obstruction_grid_t grid = {8, 4, obstruction_words, 32, NULL, NULL};
    ps2_obstruction_pool_t *pool = ps2_obstruction_pool_create(32, 8);
    ps2_obstruction_view_t *obstructions = ps2_obstruction_view_create(&grid, pool);
    ps2_map_objects_t *occupancy = ps2_map_objects_create(&map);
    ps2_object_registry_t *registry = calloc(1, sizeof(*registry));
    ps2_visibility_t *visibility = malloc(sizeof(*visibility));
    const ps2_object_vtable_t methods = {
        .set_elevation = ps2_func_367F60,
        .reveal = ps2_func_368A70, .remove_vision = ps2_func_368AB0,
        .speed = ps2_func_1DEA80
    };
    const ps2_object_vtable_t missing_methods = {0};
    ps2_object_player_t player = {
        .registry = registry, .number = 1, .visibility = visibility,
        .resource_f00 = 1, .vtable = &ps2_rge_object_player_vtable
    };
    ps2_object_master_t master = {
        .id = 83, .size_x = 0.25f, .size_y = 0.25f, .size_z = 1.0f,
        .los = 1.0f, .obstruction_kind = 3, .obstruction_category = 1
    };
    ps2_object_t object = {
        .master = &master, .owner = &player, .vtable = &methods, .pool_type = 20,
        .state = 2, .x = -999.0f, .y = -999.0f
    };
    ps2_object_motion_view_t motion = {occupancy, obstructions, 8.0f, 4.0f, 30, 15};
    ps2_object_player_t *players[2] = {NULL, &player};
    ps2_obstruction_record_t *record;
    uint8_t counts[32];
    float result = -1;
    assert(pool != NULL && obstructions != NULL && occupancy != NULL &&
           registry != NULL && visibility != NULL);
    registry->map = &map;
    registry->visibility_tiles = words;
    registry->los_tables = tables;
    registry->current_player = 1;
    registry->players = players;
    registry->player_count = 2;
    assert(ps2_func_2083D0(&player.explored_tiles, 1) == 1);
    assert(ps2_func_1374E0(visibility, &map, &player) == 1);
    player.fog_visible_mask = visibility->visible_bit;
    player.fog_explored_mask = visibility->explored_bit;
    tiles[11].f04 = 1;
    tiles[11].elevation = 2;
    assert(ps2_func_266D20(&object, &motion, 3.25f, 1.5f, 19.0f, &result) == 1);
    assert(object.tile == &tiles[11] && tiles[11].f0D == 1 &&
           occupancy->items[11][0] == &object);
    assert(result == 2.5f && object.z == 2.5f);
    assert(object.screen_x == 22 && object.screen_y == -18 &&
           object.ground_x == 22 && object.ground_y == -18);
    record = object.obstruction;
    assert(record != NULL && record->object == &object && record->geometry[0] == 3.0f);
    assert(ps2_func_1378C0(visibility, 3, 1) == 0x0F);
    memcpy(counts, visibility->counts, sizeof(counts));
    assert(ps2_func_266D20(&object, &motion, 3.75f, 1.5f, 19.0f, &result) == 1);
    assert(result == 2.25f && object.z == 2.25f && tiles[11].f0D == 1);
    assert(object.obstruction == record && record->geometry[0] == 3.5f);
    assert(memcmp(counts, visibility->counts, sizeof(counts)) == 0);
    tiles[14].elevation = 4;
    assert(ps2_func_266D20(&object, &motion, 6.25f, 1.5f, 19.0f, &result) == 1);
    assert(object.tile == &tiles[14] && tiles[11].f0D == 0 && tiles[14].f0D == 1);
    assert(ps2_func_1378C0(visibility, 3, 1) == 0x80);
    assert(ps2_func_1378C0(visibility, 6, 1) == 0x0F);
    object.state = 0;
    master.elevation_mode = 2;
    assert(ps2_func_266D20(&object, &motion, 3.25f, 1.5f, 19.0f, &result) == 1);
    assert(result == 2.5f && object.z == 19.0f && object.screen_y != object.ground_y);
    for(int i = 0; i < 32; ++i)
        assert((words[i] & visibility->visible_bit) == 0);
    tiles[31].elevation = 7;
    tiles[31].f04 = 255;
    assert(ps2_func_266D20(&object, &motion, NAN, INFINITY, 19.0f, &result) == 1);
    assert(object.x == 8.0f - 0.001f && object.y == 4.0f - 0.001f &&
           object.tile == &tiles[31] && result == 7.0f && object.z == 19.0f);
    object.f1C = &object;
    assert(ps2_func_266D20(&object, NULL, NAN, NAN, NAN, &result) == 1);
    assert(result == 0.0f && object.tile == &tiles[31] && object.z == 19.0f);
    object.f1C = NULL;
    {
        ps2_effect_t *heads[32] = {0};
        ps2_effect_world_view_t effect_world = {
            .map = &map, .timestamp = 500, .tile_heads = heads, .tile_count = 32, .scale_x = 30, .scale_y = 15
        };
        ps2_effect_manager_t effects;
        const ps2_graphic_t graphic = {.frame_duration = 0.125f, .frames = 8, .sound_id = -1};
        const ps2_graphic_t *graphics[1] = {&graphic};
        const ps2_object_master_t trail = {.standing_graphic_id = 0};
        const ps2_object_master_t *masters[1] = {&trail};
        ps2_object_derived_motion_view_t derived = {
            .base = &motion, .effects = &effects, .graphics = graphics, .graphic_count = 1, .world_timestamp = 500
        };
        master.elevation_mode = 0;
        master.speed = 1;
        master.terrain_effect_id = -1;
        object.pool_type = 30;
        assert(ps2_func_266D20(&object, &motion, 1, 1, 0, &result) == 1);
        assert(ps2_func_260950(&effects, &effect_world) == 1);
        player.master = masters;
        player.master_count = 1;
        master.trail_master_id = 0;
        master.trail_mode = 2;
        master.trail_spacing = 4;
        object.trail_accumulator = 0.25f;
        assert(ps2_func_1DCFE0(&object, &derived, 2, 1, 0, &result) == 1);
        assert(object.trail_accumulator == 1.5f && effects.active == NULL);
        assert(object.f90 == 2 && object.f94 == 0 && object.f98 == 1 && object.fC0 == 500);
        assert(ps2_func_1DCFE0(&object, &derived, 1, 1, 0, &result) == 1);
        assert(object.trail_accumulator == 4 && effects.active == NULL);
        assert(ps2_func_1DCFE0(&object, &derived, 2, 1, 0, &result) == 1);
        assert(object.trail_accumulator == 1 && effects.active != NULL);
        assert(effects.active->x == 1 && effects.active->y == 1 && effects.active->next == NULL);
        master.trail_mode = 0;
        derived.world_timestamp = 900;
        assert(ps2_func_1DCFE0(&object, &derived, 3, 5, 0, &result) == 1);
        assert(object.y == 4.0f - 0.001f && object.fC0 == 900);
        {
            uint32_t accumulator;
            assert(ps2_func_266D20(&object, &motion, 0.76f, 0.76f, 0, &result) == 1);
            master.trail_mode = 2;
            master.trail_spacing = 0.5f;
            object.trail_accumulator = 0.25f;
            assert(ps2_func_1DCFE0(&object, &derived, -1, -2, 0, &result) == 1);
            memcpy(&accumulator, &object.trail_accumulator, sizeof(accumulator));
            assert(accumulator == UINT32_C(0x3CBFC280));
            master.trail_mode = 0;
        }
        {
            uint8_t records[9][12], expected[9][12];
            memset(records, 0xA5, sizeof(records));
            for(size_t i = 0; i < 9; ++i)
                object.fD0[i] = i == 4 ? NULL : records[i == 8 ? 0 : i];
            object.id = -1;
            assert(ps2_func_197E40(&object, &derived, 2, 1, 0, &result) == 1);
            memset(expected, 0xA5, sizeof(expected));
            assert(memcmp(records, expected, sizeof(records)) == 0);
            object.id = 0;
            assert(ps2_func_197E40(&object, &derived, 2.5f, 1.5f, 0, &result) == 1);
            assert(memcmp(records, expected, sizeof(records)) == 0);
            assert(ps2_func_197E40(&object, &derived, 4, 2, 0, &result) == 1);
            for(size_t i = 0; i < 8; ++i) {
                if(i != 4) {
                    expected[i][6] = 4;
                    expected[i][7] = 2;
                }
            }
            assert(memcmp(records, expected, sizeof(records)) == 0);
            memset(object.fD0, 0, sizeof(object.fD0));
        }
        {
            ps2_scn_region_table_t regions;
            assert(ps2_scn_region_table_init(&regions) == 1);
            derived.regions = &regions;
            master.size_x = master.size_y = 0.75f;
            object.pool_type = 80;
            assert(ps2_func_26F9E0(&object, &derived, 2.5f, 1.5f, 0, &result) == 1);
            assert(object.fC6 == 1 && object.fC7 == 1 && regions.count == 1);
            assert((tiles[10].f0B & 0x60) == 0x40 && tiles[10].f0C == 1);
            object.f130 = &object;
            object.fC6 = 77;
            object.fC7 = 88;
            assert(ps2_func_367EE0(&object, &derived, 4.5f, 2.5f, 0, &result) == 1);
            assert((tiles[10].f0B & 0x60) == 0x40 && object.fC6 == 77 && object.fC7 == 88);
            object.f130 = NULL;
            assert(ps2_func_367EE0(&object, &derived, 3.5f, 1.5f, 0, &result) == 1);
            assert(object.fC6 != 0 && object.fC7 == 1 && (tiles[11].f0B & 0x60) == 0x40);
            ps2_scn_region_table_release(&regions);
            derived.regions = NULL;
            master.size_x = master.size_y = 0.25f;
        }
        assert(ps2_func_2612C0(&effects) == 1);
        ps2_effect_manager_release(&effects);
        player.master = NULL;
        player.master_count = 0;
        master.elevation_mode = 2;
        object.pool_type = 20;
        assert(ps2_func_266D20(&object, &motion, NAN, INFINITY, 19.0f, &result) == 1);
    }
    result = -1;
    assert(ps2_func_266D20(&object, NULL, 0, 0, 0, &result) == -1 && result == -1);
    object.vtable = &missing_methods;
    assert(ps2_func_266D20(&object, &motion, 7.5f, 3.5f, 17.0f, &result) == -1);
    assert(object.x == 7.5f && object.z == 17.0f && result == -1);
    ps2_map_objects_release(occupancy);
    ps2_obstruction_view_release(obstructions);
    ps2_obstruction_pool_release(pool);
    ps2_exploration_queue_release(&player.explored_tiles);
    free(visibility);
    free(registry);
}

static ps2_los_tables_t *check_los_tables(FILE *elf) {
    uint8_t header[52], program[32];
    uint8_t *region = malloc(PS2_LOS_REGION_SIZE);
    ps2_los_tables_t *tables;
    ps2_scn_tile_t tiles[9] = {{0}};
    ps2_scn_map_t map = {3, 3, tiles};
    uint32_t words[9];
    ps2_object_registry_t *registry = calloc(1, sizeof(*registry));
    ps2_visibility_t *view = malloc(sizeof(*view));
    ps2_object_player_t player = {.registry = registry, .number = 1};
    ps2_object_master_t master = {.id = 83, .los = 1.0f, .size_x = 1.0f, .size_y = 1.0f};
    ps2_object_t object = {.master = &master, .pool_type = 80, .x = 1.0f, .y = 1.0f};
    assert(region != NULL && registry != NULL && view != NULL);
    assert(fseek(elf, 0, SEEK_SET) == 0 && fread(header, 1, sizeof(header), elf) == sizeof(header));
    assert(fseek(elf, (long)fixture_word(header + 28), SEEK_SET) == 0);
    assert(fread(program, 1, sizeof(program), elf) == sizeof(program) && fixture_word(program) == 1);
    assert(fseek(elf, (long)(fixture_word(program + 4) + PS2_LOS_REGION_BASE -
                            fixture_word(program + 8)), SEEK_SET) == 0);
    assert(fread(region, 1, PS2_LOS_REGION_SIZE, elf) == PS2_LOS_REGION_SIZE);
    tables = ps2_los_tables_load(region, PS2_LOS_REGION_SIZE);
    assert(tables != NULL);
    assert(ps2_los_tables_load(region, PS2_LOS_REGION_SIZE - 1) == NULL);
    memset(region, 0, 0x38FA40 - PS2_LOS_REGION_BASE);
    assert(ps2_los_tables_load(region, PS2_LOS_REGION_SIZE) == NULL);
    memset(region, 0, PS2_LOS_REGION_SIZE);
    assert(ps2_los_tables_load(region, PS2_LOS_REGION_SIZE) == NULL);
    free(region);
    registry->map = &map;
    registry->visibility_tiles = words;
    assert(ps2_func_1374E0(view, &map, &player) == 1);
    memset(view->counts, 1, 9);
    for(int i = 0; i < 9; ++i) {
        words[i] = UINT32_C(0x20002);
        tiles[i].f09 = 0x33;
    }
    assert(ps2_func_137EA0(view, tables, 1, 1, 0, 0, 0x100) == 1);
    for(int i = 0; i < 9; ++i) {
        assert(view->counts[i] == (i == 4 ? 0 : 1));
        assert(words[i] == (i == 4 ? UINT32_C(0x20000) : UINT32_C(0x20002)));
        assert(tiles[i].f09 == (i == 4 ? 0x80 : 0x33));
    }
    assert(ps2_func_137EA0(view, tables, 0, 0, 0, 0x100, 0) == 1);
    assert(view->counts[0] == 0 && tiles[0].f09 == 0x33);
    assert(ps2_func_137EA0(view, tables, 1, 1, -1, 0, 1) == -1 && view->counts[1] == 1);
    assert(ps2_func_137EA0(view, tables, 1, 1, 21, 0, 1) == 1);
    for(int i = 0; i < 9; ++i)
        assert(view->counts[i] == 0 && words[i] == UINT32_C(0x20000) && tiles[i].f09 == 0x80);
    player.visibility = view;
    registry->los_tables = tables;
    registry->current_player = 1;
    memset(view->counts, 1, 9);
    assert(ps2_func_268C30(&object, &player, 1, -1, 0) == 1);
    for(int i = 0; i < 9; ++i)
        assert(view->counts[i] == (i == 0 || i == 1 || i == 3 || i == 4 ? 0 : 1));
    memset(view->counts, 1, 9);
    assert(ps2_func_268C30(&object, &player, 0x100, -1, 0) == 1);
    for(int i = 0; i < 9; ++i)
        assert(view->counts[i] == 0);
    memset(view->counts, 1, 9);
    master.id = 112;
    assert(ps2_func_268C30(&object, &player, 1, -1, 0) == 1);
    for(int i = 0; i < 9; ++i)
        assert(view->counts[i] == 0);
    master.id = 83;
    object.flags = 0x4000;
    memset(view->counts, 1, 9);
    assert(ps2_func_368AB0(&object, &player, 0, -1, 0) == 1);
    for(int i = 0; i < 9; ++i)
        assert(view->counts[i] == (i == 0 || i == 1 || i == 3 || i == 4 ? 0 : 1));
    object.pool_type = 79;
    assert(ps2_func_368AB0(&object, &player, 0, -1, 0) == 1);
    for(int i = 0; i < 9; ++i)
        assert(view->counts[i] == 0);
    player.visibility = NULL;
    assert(ps2_func_268C30(&object, &player, 0, 0, 0) == 1);
    assert(ps2_func_268C30(NULL, NULL, 0, 1, 0) == 1);
    assert(ps2_func_268C30(&object, &player, 0, 1, 0) == -1);
    registry->los_tables = NULL;
    check_visible_circle(tables);
    check_object_reveal(tables);
    check_building_footprint_list();
    check_building_obstruction_transitions();
    check_ghost_lifecycle();
    check_building_overlaps();
    check_object_initializers();
    check_base_owner_change(tables);
    check_damage_graphics();
    check_owner_change_helpers();
    check_object_movement(tables);
    free(view);
    free(registry);
    return tables;
}

static void check_visible_rectangle(void) {
    const uint8_t before[9] = {255, 0, 1, 248, 249, 250, 253, 254, 255};
    const uint8_t after[9] = {1, 1, 2, 249, 249, 251, 254, 255, 1};
    uint8_t ai_tiles[9];
    ps2_ai_exploration_t ai = {
        .width = 3, .height = 3,
        .grid = {.width = 3, .height = 3, .tiles = ai_tiles, .size = sizeof(ai_tiles)}
    };
    ps2_scn_tile_t tiles[9] = {{0}};
    ps2_scn_map_t map = {3, 3, tiles};
    uint32_t words[9] = {0};
    ps2_object_registry_t *registry = calloc(1, sizeof(*registry));
    ps2_visibility_t *view = calloc(1, sizeof(*view));
    ps2_object_player_t player = {
        .registry = registry, .number = 1, .resource_f00 = 1, .ai_exploration = &ai
    };
    assert(registry != NULL && view != NULL);
    registry->map = &map;
    registry->visibility_tiles = words;
    registry->current_player = -1;
    memset(ai_tiles, 0xFF, sizeof(ai_tiles));
    assert(ps2_func_1374E0(view, &map, &player) == 1);
    assert(ps2_func_2083D0(&player.explored_tiles, 1) == 1);
    memcpy(view->counts, before, sizeof(before));
    for(int i = 0; i < 9; ++i) {
        tiles[i].f09 = 0x33;
        tiles[i].f0B = 0x40;
        tiles[i].f0C = 255;
    }
    assert(ps2_func_138040(view, -1, -1, 3, 3, 256) == 2);
    assert(memcmp(view->counts, after, sizeof(after)) == 0);
    assert(view->explored == 2 && player.explored_tiles.count == 2);
    assert(player.explored_tiles.tiles[0].x == 0 && player.explored_tiles.tiles[0].y == 0);
    assert(player.explored_tiles.tiles[1].x == 2 && player.explored_tiles.tiles[1].y == 2);
    for(int i = 0; i < 9; ++i) {
        assert(words[i] == (i == 0 || i == 8 ? UINT32_C(0x20002) : i == 1 ? 2u : 0u));
        assert(tiles[i].f09 == (i == 0 || i == 1 || i == 8 ? 0x0F : 0x33));
        assert(ai_tiles[i] == 0xFF);
    }
    assert(ps2_func_138040(view, 0, 0, 2, 2, 0) == 1);
    assert(view->explored == 3 && player.explored_tiles.count == 3);
    assert(player.explored_tiles.tiles[2].x == 1 && player.explored_tiles.tiles[2].y == 2);
    assert(ps2_func_138040(view, 2, 2, 0, 0, 1) == 0);
    registry->visibility_disabled = 256;
    assert(ps2_func_138040(view, 0, 0, 2, 2, 1) == 0);
    registry->visibility_disabled = 0;
    ps2_exploration_queue_release(&player.explored_tiles);
    view->counts[0] = 255;
    assert(ps2_func_138040(view, 0, 0, 0, 0, 1) == -1);
    free(view);
    free(registry);
}

static void check_region_producer(void) {
    ps2_scn_tile_t tiles[63] = {{0}};
    ps2_scn_map_t map = {9, 7, tiles};
    ps2_scn_region_table_t table;
    ps2_scn_region_points_t *points;
    const ps2_scn_region_point_t expected[] = {
        {-3, -2}, {3, -2}, {-3, 2}, {3, 2}, {-1, -2},
        {1, 2}, {1, -2}, {-1, 2}, {-3, 0}, {3, 0}
    };
    int32_t x0, y0, x1, y1;
    assert(ps2_scn_region_table_init(&table) == 1);
    assert(ps2_func_1CA7F0(&map, &table, 4, 3, 1, 1, 7, 5) == 1);
    points = table.points[0];
    assert(points->count == 10 && points->capacity == 11);
    assert(memcmp(points->points, expected, sizeof(expected)) == 0);
    assert(ps2_func_1CA7F0(&map, &table, 4, 3, 7, 5, 1, 1) == 1);
    assert(ps2_func_1CA7F0(&map, &table, 260, 3, 1, 1, 7, 5) == 1);
    assert(table.count == 1 && table.points[0] == points);
    tiles[3 * 9 + 4].f0B = 0x40;
    tiles[3 * 9 + 4].f0C = 1;
    assert(ps2_func_1CA670(&map, table.regions, (uint32_t)table.count,
                           4, 3, &x0, &y0, &x1, &y1) == 1);
    assert(x0 == 1 && y0 == 1 && x1 == 7 && y1 == 5);
    assert(ps2_func_1CA7F0(&map, &table, 0, 0, 0, 0, 0, 0) == 0);
    assert(ps2_func_1CA7F0(&map, &table, 0, 0, -2, 0, -1, 2) == 0);
    ps2_scn_region_table_release(&table);
    assert(ps2_scn_region_table_init(&table) == 1);
    map.tiles = NULL;
    for(int i = 0; i < PS2_SCN_REGION_CAPACITY; ++i)
        assert(ps2_func_1CA7F0(&map, &table, i, 0, 0, 0, 1, 1) == i + 1);
    assert(ps2_func_1CA7F0(&map, &table, 0, 0, 0, 0, 1, 1) == 1);
    assert(ps2_func_1CA7F0(&map, &table, 128, 0, 0, 0, 1, 1) == -1);
    assert(table.count == PS2_SCN_REGION_CAPACITY);
    ps2_scn_region_table_release(&table);
    assert(ps2_scn_region_table_init(&table) == 1);
    assert(ps2_func_1CA7F0(&map, &table, 0, 0, -100000, 0, 0, 1) == -1);
    assert(table.count == 0);
    ps2_scn_region_table_release(&table);
    points = malloc(sizeof(*points) + 3 * sizeof(points->points[0]));
    assert(points != NULL);
    points->count = 0;
    points->capacity = 3;
    assert(ps2_func_1CAC00(points, 0, 0) == 0);
    assert(ps2_func_1CAC00(points, 65536, 0) == 1);
    assert(ps2_func_1CAC00(points, 65536, 0) == 1);
    assert(points->points[0].x == 0 && points->points[1].x == 0);
    assert(ps2_func_1CAC00(points, -32769, 32768) == 1);
    assert(points->points[2].x == 32767 && points->points[2].y == -32768);
    assert(ps2_func_1CAC00(points, 32767, -32768) == 0);
    assert(ps2_func_1CAC00(points, 4, 5) == 0 && points->count == 3);
    points->count = -1;
    assert(ps2_func_1CAC00(points, 4, 5) == -1);
    free(points);
}

static void check_ai_exploration(void) {
    uint8_t tiles[12];
    ps2_ai_exploration_t ai = {
        .width = 4, .height = 3,
        .grid = {.width = 4, .height = 3, .tiles = tiles, .size = sizeof(tiles)}
    };
    ps2_object_player_t player = {.ai_exploration = &ai};
    memset(tiles, 0xFF, sizeof(tiles));
    assert(ps2_func_295980(&ai, 2, 1) == 0);
    assert(ps2_func_2E6EA0(&player, 2, 1) == 1);
    assert(ps2_func_295980(&ai, 2, 1) == 1 && tiles[6] == 0);
    for(unsigned i = 0; i < sizeof(tiles); ++i)
        assert(tiles[i] == (i == 6 ? 0 : 0xFF));
    assert(ps2_func_1C1A80(&ai.grid, 2, 1, 0x1FF) == 1);
    assert(ps2_func_295980(&ai, 2, 1) == 0);
    assert(ps2_func_1C1A80(&ai.grid, 2, 1, -256) == 1);
    assert(ps2_func_1C1A40(&ai.grid, 2, 1) == 0);
    ai.grid.x = INT32_MAX;
    ai.grid.y = INT32_MIN;
    assert(ps2_func_1C1A80(&ai.grid, INT32_MIN, INT32_MIN + 2, 0x1234) == 1);
    assert(tiles[9] == 0x34);
    assert(ps2_func_1C1A50(&ai.grid, INT32_MIN, INT32_MIN + 2) == 0x34);
    assert(ps2_func_2959F0(&ai, 0, 0) == 0 && tiles[9] == 0x34);
    assert(ps2_func_1C1A50(&ai.grid, 0, 0) == -1);
    ai.grid.x = ai.grid.y = 0;
    ai.grid.size--;
    assert(ps2_func_2E6EA0(&player, 2, 1) == -1);
    assert(ps2_func_295980(&ai, 2, 1) == -1);
    ai.grid.tiles = NULL;
    ai.grid.size++;
    assert(ps2_func_2959F0(&ai, 2, 1) == -1);
    assert(ps2_func_295980(&ai, -1, 1) == 0);
    assert(ps2_func_2959F0(&ai, INT32_MAX, 1) == 0);
    player.ai_exploration = NULL;
    assert(ps2_func_2E6EA0(&player, 2, 1) == 0);
}

static ps2_campaign_session_t *check_native_session(ps2_campaign_record_t *rec,
                                                    const ps2_los_tables_t *los) {
    char msg[96];
    ps2_campaign_session_t *session =
        ps2_campaign_session_load(rec, 0, los, msg, sizeof(msg));
    ps2_scn_world_t *world;
    unsigned civs = 0, units = 0;
    int seen[GENIE_CIV_COUNT] = {0};
    assert(session != NULL && strstr(msg, "Partida pendiente") != NULL);
    world = session->world;
    assert(world->scenario.f1970[0] >= 0 &&
           world->scenario.f1970[0] < (int32_t)GENIE_CIV_COUNT);
    assert(session->player_civ[1] ==
           session->civilizations[world->scenario.f1970[0]]);
    assert(world != NULL && world->scenario.world == world);
    assert(world->scenario.timeline->world == world);
    assert(session->los_tables == los && strcmp(session->version, "1.18") == 0);
    assert(session->campaign_resource == rec->info->resource && session->scenario_index == 0);
    for(int i = 0; i < PS2_SCN_MAX_PLAYERS; ++i) {
        const ps2_scn_player_t *p = &world->player[i];
        int32_t civ = i == 0 ? 0 : world->scenario.f1970[i - 1];
        units += (unsigned)p->unit_count;
        if(i != 0 && (!p->present || world->scenario.f19B0[i - 1] == 0)) {
            assert(session->player_civ[i] == NULL);
            assert(session->player_unit_definitions[i] == NULL);
            continue;
        }
        assert(civ >= 0 && (uint32_t)civ < GENIE_CIV_COUNT);
        assert(session->player_civ[i] == session->civilizations[civ]);
        assert(session->player_civ[i]->masters.present > 0);
        assert(session->player_civ[i]->resources != NULL);
        assert(session->player_unit_definitions[i] ==
               session->player_civ[i]->unit_definitions);
        assert(session->player_civ[i]->unit_definition_count > 0);
        for(unsigned id = 0; id < GENIE_MAX_UNITS; ++id) {
            const genie_unit_t *def = &session->player_unit_definitions[i][id];
            assert((def->present != 0) ==
                   (session->player_civ[i]->masters.master[id] != NULL));
            if(def->present)
                assert(def->id == (int16_t)id);
        }
        if(!seen[civ]) {
            ++civs;
            seen[civ] = 1;
        }
    }
    assert(session->unit_count == units && units > 0);
    assert(session->civilization_count == civs && civs > 0);
    assert(strcmp(session->player_civ[0]->info.name, "Gaia") == 0);
    assert(ps2_graphic_table_find(session->graphics, 7) != NULL);
    assert(session->commands != NULL);
    unsigned commands = 0, bound_graphics = 0;
    for(unsigned i = 0; i < PS2_OBJECT_MASTER_LIMIT; ++i) {
        const ps2_object_task_list_t *list = session->commands->lists[i];
        if(list == NULL)
            continue;
        for(int32_t j = 0; j < list->count; ++j) {
            const ps2_object_task_t *task = list->tasks[j];
            ++commands;
            assert(task != NULL);
            for(unsigned k = 0; k < 4; ++k) {
                assert(task->graphics[k] ==
                       ps2_graphic_table_find(session->graphics, task->data.graphic_ids[k]));
                bound_graphics += task->graphics[k] != NULL;
            }
        }
    }
    assert(commands > 0 && bound_graphics > 0);
    for(unsigned civ = 0; civ < GENIE_CIV_COUNT; ++civ) {
        if(session->civilizations[civ] == NULL)
            continue;
        for(unsigned slot = 0; slot < PS2_OBJECT_MASTER_LIMIT; ++slot) {
            const ps2_object_master_t *master = session->civilizations[civ]->masters.master[slot];
            if(master == NULL)
                continue;
            assert(master->standing_graphic ==
                   ps2_graphic_table_find(session->graphics, master->standing_graphic_id));
            if(master->type >= GENIE_UNIT_BIRD) {
                assert(master->id >= 0 && master->id < PS2_OBJECT_MASTER_LIMIT &&
                       master->tasks == session->commands->lists[master->id]);
            }
        }
    }
    assert(session->terrain_tables != NULL);
    for(unsigned i = 0; i < GENIE_TERRAIN_TABLE_COUNT; ++i) {
        assert(session->terrain_tables->costs[i] == session->terrain_tables->data.costs[i]);
        assert(session->terrain_tables->effects[i].records ==
               session->terrain_tables->data.effects[i]);
    }
    printf("ps2 campaign: native session %s %dx%d units=%u civs=%u player1=%s\n",
           ps2_func_188DD0(rec->info, 0), (int)world->map.width,
           (int)world->map.height, units, civs, session->player_civ[1]->info.name);
    {
        int32_t slots[PS2_SCN_MAX_PLAYERS];
        int current = rec->current;
        ps2_campaign_session_t *mapped;
        for(int i = 0; i < PS2_SCN_MAX_PLAYERS; ++i)
            slots[i] = i;
        slots[2] = 1;
        assert(ps2_campaign_session_load_mapped(rec, 0, los, slots, msg, sizeof msg) == NULL &&
               rec->current == current && msg[0] != '\0');
        slots[2] = PS2_SCN_MAX_PLAYERS;
        assert(ps2_campaign_session_load_mapped(rec, 0, los, slots, msg, sizeof msg) == NULL);
        slots[2] = -1;
        assert(ps2_campaign_session_load_mapped(rec, 0, los, slots, msg, sizeof msg) == NULL);
        slots[2] = 2;
        slots[0] = 1;
        slots[1] = 0;
        assert(ps2_campaign_session_load_mapped(rec, 0, los, slots, msg, sizeof msg) == NULL);
        slots[0] = 0;
        slots[1] = 2;
        slots[2] = 1;
        mapped = ps2_campaign_session_load_mapped(rec, 0, los, slots, msg, sizeof msg);
        assert(mapped != NULL && mapped->unit_count == session->unit_count &&
               mapped->civilization_count == session->civilization_count &&
               mapped->world->end_pos == world->end_pos);
        for(int target = 0; target < PS2_SCN_MAX_PLAYERS; ++target) {
            int source = slots[target];
            const ps2_scn_player_t *original = &world->player[source];
            const ps2_scn_player_t *remapped = &mapped->world->player[target];
            assert(mapped->world->player_map[source] ==
                       (target < world->player_count ? target : -1) &&
                   remapped->present == original->present &&
                   remapped->unit_count == original->unit_count &&
                   remapped->view_x == original->view_x &&
                   remapped->view_y == original->view_y &&
                   remapped->fC58 == original->fC58 &&
                   memcmp(remapped->attr, original->attr, sizeof original->attr) == 0);
            assert((remapped->name == NULL) == (original->name == NULL));
            if(original->name != NULL)
                assert(strcmp(remapped->name, original->name) == 0);
            for(int peer = 0; peer < PS2_SCN_MAX_PLAYERS; ++peer)
                assert(remapped->relation[peer] == original->relation[slots[peer]] &&
                       remapped->stance[peer] == original->stance[slots[peer]]);
            for(int j = 0; j < original->unit_count; ++j) {
                const ps2_scn_unit_t *a = &original->units[j], *b = &remapped->units[j];
                assert(a->id == b->id && a->type == b->type && a->state == b->state &&
                       a->x == b->x && a->y == b->y && a->z == b->z &&
                       a->angle == b->angle && a->frame == b->frame &&
                       a->garrison == b->garrison);
            }
            if(session->player_civ[source] == NULL) {
                assert(mapped->player_civ[target] == NULL &&
                       mapped->player_unit_definitions[target] == NULL);
            } else {
                int32_t civ = source == 0 ? 0 : world->scenario.f1970[source - 1];
                assert(mapped->player_civ[target] == mapped->civilizations[civ] &&
                       mapped->player_unit_definitions[target] ==
                           mapped->player_civ[target]->unit_definitions);
            }
        }
        ps2_campaign_session_release(mapped);
        assert(session->player_civ[1]->masters.present > 0);
        puts("native campaign mapping: source-player units, metadata, diplomacy "
             "and civilization resources follow a real non-identity permutation");
    }
    return session;
}

static void check_disc(FILE *elf, FILE *alldata, const char *elf_path) {
    static genie_entry_t table[GENIE_ENTRY_COUNT];
    static ps2_resource_t res[GENIE_ENTRY_COUNT];
    static const char *const names[PS2_CAMPAIGN_COUNT] = {"cam1", "cam2", "cam3", "cam4", "cam8"};
    static const char *const first[PS2_CAMPAIGN_COUNT] = {
        "joan_scn1", "saladin_scn1", "mongols_scn1", "barbarossa_scn1", "wallace_scn1"};
    static const uint32_t counts[PS2_CAMPAIGN_COUNT] = {6, 6, 6, 6, 7};
    ps2_campaign_info_t infos[PS2_CAMPAIGN_COUNT];
    ps2_los_tables_t *los;
    ps2_campaign_session_t *retained = NULL;
    const ps2_object_task_t *retained_command = NULL;
    ps2_object_task_t command_sample;
    ps2_object_terrain_effect_t terrain_sample = {0};
    unsigned i;
    long sz;

    assert(fseek(alldata, 0, SEEK_END) == 0 && (sz = ftell(alldata)) > 0);
    assert(genie_load_table(elf, (uint64_t)sz, table) == 0);
    los = check_los_tables(elf);
    check_master_tables(alldata, table);
    check_graphic_tables(alldata, table);
    for(i = 0; i < GENIE_ENTRY_COUNT; ++i) {
        res[i].size = table[i].size;
        res[i].start_sector = table[i].start_sector;
        res[i].sector_count = table[i].sector_count;
    }
    assert(ps2_campaign_runtime_init(res, GENIE_ENTRY_COUNT, file_reader, alldata) == 0);
    check_memfiles();
    check_civilizations(res);
    {
        uint32_t size = res[GENIE_CIV_FIRST_ENTRY].size;
        uint32_t sectors = res[GENIE_CIV_FIRST_ENTRY].sector_count;
        res[GENIE_CIV_FIRST_ENTRY].size = UINT32_MAX;
        assert(ps2_object_civ_load_archive(0) == NULL);
        res[GENIE_CIV_FIRST_ENTRY].size = size;
        res[GENIE_CIV_FIRST_ENTRY].sector_count = 0;
        assert(ps2_object_civ_load_archive(0) == NULL);
        res[GENIE_CIV_FIRST_ENTRY].sector_count = sectors;
    }

    for(i = 0; i < PS2_CAMPAIGN_COUNT; ++i) {
        ps2_campaign_record_t rec;
        char version[5];
        char **list = NULL;
        int cur, n, s;
        assert(ps2_func_188C20(&infos[i], (int)i) == 1);
        assert(memcmp(infos[i].version, "1.00", 4) == 0);
        assert(strcmp(ps2_func_188DB0(&infos[i]), names[i]) == 0);
        assert(ps2_func_188DC0(&infos[i]) == counts[i]);
        assert(strcmp(ps2_func_188DD0(&infos[i], 0), first[i]) == 0);
        assert(ps2_func_188CF0(&infos[i], (int)counts[i]) == -1);

        ps2_func_342820(&rec);
        ps2_func_342900(&rec, &infos[i]);
        n = ps2_func_342B60(&rec, &list, &cur);
        assert(n == 1 && cur == 0 && strcmp(list[0], first[i]) == 0);
        ps2_campaign_free_list(list, n);

        /* Any mission of the campaign can be loaded, and none past its end. */
        {
            char msg[96];
            assert(ps2_campaign_try_scenario(&rec, (int)counts[i], msg, sizeof(msg)) == 0);
            assert(strstr(msg, "bloqueado") != NULL);
            assert(ps2_campaign_try_scenario(&rec, 0, msg, sizeof(msg)) == 1);
            assert(strncmp(msg, first[i], strlen(first[i])) == 0 && strstr(msg, "v1.18 OK") != NULL);
            assert(strstr(msg, "u ") != NULL);
            assert(ps2_func_219FB0((const uint8_t *)msg, 1, 0, 0) == 0);
            ps2_func_21A0F0(0);
            assert(ps2_campaign_session_load(&rec, (int)counts[i], los, msg, sizeof(msg)) == NULL);
            assert(strstr(msg, "bloqueado") != NULL);
            assert(ps2_campaign_session_load(&rec, 0, NULL, msg, sizeof(msg)) == NULL);
            assert(strstr(msg, "LOS") != NULL);
            {
                ps2_campaign_session_t *session = check_native_session(&rec, los);
                uint32_t size = res[GENIE_GRAPHICS_ENTRY].size;
                uint32_t terrain_size = res[GENIE_TERRAIN_TABLE_ENTRY].size;
                uint32_t command_size = res[GENIE_COMMANDS_ENTRY].size;
                uint32_t civ_size = res[GENIE_CIV_FIRST_ENTRY +
                                         session->world->scenario.f1970[0]].size;
                ps2_scn_world_t *world = session->world;
                if(i == 4) {
                    char directory[512], status[96];
                    const char *slash = strrchr(elf_path, '/');
                    assert(snprintf(directory, sizeof directory, "%.*sLANG",
                                    slash != NULL ? (int)(slash - elf_path + 1) : 0,
                                    elf_path) < (int)sizeof directory);
                    assert(world->scenario.message_id[1] == 47022);
                    assert(strcmp(world->scenario.message[1],
                                  ps2_ui_string(47022)) == 0);
                    assert(strncmp(world->scenario.message[1],
                                   "You can scroll", 14) == 0);
                    for(int language = 1; language < PS2_LANGUAGE_COUNT; ++language) {
                        assert(ps2_ui_select_language(directory, language) == 0);
                        ps2_campaign_session_t *localized =
                            ps2_campaign_session_load(&rec, 0, los, status,
                                                      sizeof status);
                        assert(localized != NULL);
                        assert(localized->world->scenario.message_id[1] == 47022);
                        assert(strcmp(localized->world->scenario.message[1],
                                      ps2_ui_string(47022)) == 0);
                        assert(strcmp(localized->world->scenario.message[1],
                                      world->scenario.message[1]) != 0);
                        ps2_campaign_session_release(localized);
                    }
                    assert(ps2_ui_select_language(directory, 0) == 0);
                }
                const ps2_object_civ_t *civ = session->player_civ[1];
                res[GENIE_GRAPHICS_ENTRY].size = 0;
                assert(ps2_campaign_session_load(&rec, 0, los, msg, sizeof(msg)) == NULL);
                assert(strstr(msg, "graficos") != NULL);
                res[GENIE_GRAPHICS_ENTRY].size = size;
                res[GENIE_COMMANDS_ENTRY].size = 0;
                assert(ps2_campaign_session_load(&rec, 0, los, msg, sizeof(msg)) == NULL);
                assert(strstr(msg, "comandos") != NULL);
                res[GENIE_COMMANDS_ENTRY].size = command_size;
                res[GENIE_TERRAIN_TABLE_ENTRY].size = 0;
                assert(ps2_campaign_session_load(&rec, 0, los, msg, sizeof(msg)) == NULL);
                assert(strstr(msg, "terreno") != NULL);
                res[GENIE_TERRAIN_TABLE_ENTRY].size = terrain_size;
                res[GENIE_CIV_FIRST_ENTRY + world->scenario.f1970[0]].size = 0;
                assert(ps2_campaign_session_load(&rec, 0, los, msg, sizeof(msg)) == NULL);
                assert(strstr(msg, "civilizacion") != NULL);
                res[GENIE_CIV_FIRST_ENTRY + world->scenario.f1970[0]].size = civ_size;
                assert(session->world == world && world->scenario.world == world);
                assert(session->player_civ[1] == civ && civ->masters.present > 0);
                if(i == 0) {
                    retained = session;
                    terrain_sample = session->terrain_tables->effects[0].records[31];
                    for(unsigned slot = 0; slot < PS2_OBJECT_MASTER_LIMIT; ++slot) {
                        const ps2_object_task_list_t *list = retained->commands->lists[slot];
                        if(list != NULL && list->count > 0) {
                            retained_command = list->tasks[0];
                            memcpy(&command_sample, retained_command, sizeof(command_sample));
                            break;
                        }
                    }
                } else {
                    assert(session->commands != retained->commands);
                    if(i == 4)
                        assert(strcmp(retained->player_civ[1]->info.name,
                                      session->player_civ[1]->info.name) != 0);
                    ps2_campaign_session_release(session);
                }
            }
        }

        /* Every scenario passes the original version gate. */
        for(s = 0; s < (int)counts[i]; ++s) {
            assert(ps2_func_342AB0(&rec, s, 1) == 1);
            assert(ps2_func_003322F0(NULL, &rec, 0, NULL, NULL, version) == 1);
            assert(strcmp(version, "1.18") == 0);
            ps2_func_226BF0(0);
            {
                uint32_t size;
                memcpy(&size, infos[i].entries + (size_t)s * PS2_CAMPAIGN_ENTRY_SIZE, 4);
                assert(ps2_func_342AB0(&rec, s, 1) == 1);
                check_scenario_load(&rec, ps2_func_188DD0(&infos[i], s), size);
            }
        }
    }
    /* Wallace's 7th entry lives past its 0x1B0 slot. */
    assert(strcmp(ps2_func_188DD0(&infos[4], 6), "wallace_scn7") == 0);
    assert(ps2_campaign_find_tutorial(infos, PS2_CAMPAIGN_COUNT) == 4);
    ps2_campaign_runtime_shutdown();
    assert(retained != NULL && retained->world->map.width == 144);
    assert(retained->world->scenario.world == retained->world);
    assert(retained->world->player[1].units != NULL);
    assert(ps2_graphic_table_find(retained->graphics, 7) != NULL);
    assert(retained_command != NULL &&
           memcmp(retained_command, &command_sample, sizeof(command_sample)) == 0);
    for(unsigned k = 0; k < 4; ++k)
        assert(retained_command->graphics[k] ==
               ps2_graphic_table_find(retained->graphics, retained_command->data.graphic_ids[k]));
    assert(memcmp(&terrain_sample, &retained->terrain_tables->effects[0].records[31],
                   sizeof(terrain_sample)) == 0);
    assert(ps2_func_137A40(retained->los_tables, 20, 1) != NULL);
    ps2_campaign_session_release(retained);
    ps2_campaign_session_release(NULL);
    ps2_los_tables_release(los);
    assert(ps2_object_civ_load_archive(0) == NULL);
    assert(ps2_object_terrain_tables_load_archive() == NULL);
    assert(ps2_object_task_bank_load_archive(NULL, 0, NULL, 0) == NULL);
}

int main(int argc, char **argv) {
    check_trigger_save_codec();
    FILE *elf, *alldata;
    check_record_rules();
    check_class_statistics();
    check_numeric_conversions();
    check_rectangle_clipping();
    check_map_dirty();
    check_object_dirty();
    check_terrain_table_data();
    check_region_cost_compatibility();
    check_path_cache_lifecycle();
    check_path_cache_skips();
    check_region_work_pool();
    check_region_generation();
    check_region_graph();
    check_region_cache();
    check_terrain_bitmap_constructor();
    check_terrain_overlay_priority();
    check_spatial_arrays();
    check_spatial_search();
    check_path_pools();
    check_polyline_helpers();
    check_motion_request();
    check_action_lists();
    check_behavior_state();
    check_behavior_pool();
    check_obstruction_grid();
    check_obstruction_pool();
    check_object_obstruction();
    check_obstruction_removal();
    check_obstruction_chain_removal();
    check_object_audio();
    check_visibility_grid();
    check_exploration_queue();
    check_permanent_exploration();
    check_terrain_regions();
    check_ai_exploration();
    check_region_producer();
    check_region_overlay();
    check_visible_rectangle();
    check_map_geometry();
    check_object_dispatch();
    check_construction();
    check_constructor_flags();
    check_object_elevation();
    check_object_speed();
    check_graphic_frames();
    check_effect_projection();
    check_effect_lifetime();
    check_sound_selection();
    check_graphic_sound_dispatch();
    check_effect_draw_submission();
    check_graphic_group_submission();
    check_sprite_drawing();
    check_sprite_draw_sound();
    check_sprite_list_drawing();
    check_effect_emission();
    check_sprites();
    check_sprite_animation();
    check_sprite_nodes();
    check_sprite_lists();
    check_sprite_clone_and_destruction();
    check_registration_flags();
    check_object_pools();
    check_object_registry();
    check_player_object_list();
    check_player_counts();
    check_object_registration();
    check_object_member_lists();
    check_object_resources();
    check_dead_unit_reservation();
    check_object_attachments();
    check_object_selection_removal();
    check_object_reference_removal();
    check_object_index_removal();
    if(argc < 3) {
        fprintf(stderr, "usage: %s ALL_DATA.BIN AGE2.ELF\n", argv[0]);
        return 1;
    }
    alldata = fopen(argv[1], "rb");
    elf = fopen(argv[2], "rb");
    assert(alldata != NULL && elf != NULL);
    assert(ps2_ui_load(argv[2]) == 0);
    check_disc(elf, alldata, argv[2]);
    ps2_ui_unload();
    fclose(elf);
    fclose(alldata);
    puts("ps2 campaign: OK (terrain, object dispatch/construction/pools/factories/ids/"
         "lists/counts/registration/resources/master data/graphics/sprite initialization, "
         "31 scenarios read to EOF)");
    return 0;
}
