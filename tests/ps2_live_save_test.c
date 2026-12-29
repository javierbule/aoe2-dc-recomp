/* Saved games: what they keep, damaged files and the memory card. */
#include "dc_saves.h"
#include "genie_data.h"
#include "ps2_campaign.h"
#include "ps2_campaign_progress.h"
#include "ps2_live_save.h"
#include "ps2_live_world.h"
#include "ps2_random.h"
#include "ps2_rms.h"
#include "ps2_ui.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *elf_path;
static ps2_los_tables_t *los_tables;
static ps2_campaign_info_t infos[PS2_CAMPAIGN_COUNT];
static ps2_campaign_record_t records[PS2_CAMPAIGN_COUNT];

static int read_sectors(void *context, uint32_t start, uint32_t count, void *out) {
    FILE *f = context;
    return fseek(f, (long)start * 2048, SEEK_SET) == 0 &&
           fread(out, 1, (size_t)count * 2048, f) > 0 ? 0 : -1;
}

/* A campaign mission, or a random map when campaign is -1. */
typedef struct {
    int campaign, scenario;
    ps2_rms_config_t rms;
} place_t;

static ps2_live_world_t *start(const place_t *place, ps2_campaign_session_t **session,
                               const ps2_live_save_info_t *loading) {
    char message[256] = "";
    ps2_rms_config_t map = place->rms;
    ps2_live_world_t *w;
    if(loading != NULL)
        map.rules = loading->rms.rules;
    *session = place->campaign >= 0
        ? ps2_campaign_session_load(&records[place->campaign], place->scenario, los_tables,
                                    message, sizeof message)
        : ps2_rms_generate_session(&map, los_tables, message, sizeof message);
    if(*session == NULL)
        fprintf(stderr, "session: %s\n", message);
    assert(*session != NULL);
    if(loading != NULL) {
        (*session)->rules = loading->rms.rules;
        ps2_func_119858(loading->start_random);
    }
    w = ps2_live_world_create_consuming(*session, elf_path);
    if(w == NULL)
        fprintf(stderr, "world: %s\n", ps2_live_world_last_error());
    assert(w != NULL);
    return w;
}

static void stop(ps2_live_world_t *w, ps2_campaign_session_t *session) {
    ps2_live_world_release(w);
    ps2_campaign_session_release(session);
}

static void ticks(ps2_live_world_t *w, int count) {
    while(count-- > 0)
        assert(ps2_live_world_tick(w, 100) >= 0);
}

static void save(const ps2_live_world_t *w, const place_t *place, uint8_t **data, size_t *size) {
    ps2_live_save_info_t info = {.campaign = place->campaign, .scenario = place->scenario,
                                 .rms = place->rms};
    uint32_t random = ps2_random_get_state();
    if(ps2_live_save_write(w, &info, data, size) < 0) {
        fprintf(stderr, "save: %s\n", ps2_live_save_last_error());
        assert(0);
    }
    assert(ps2_random_get_state() == random);
}

/* Plays, saves, loads and saves again: the same bytes. Three times over. */
static uint8_t *round_trip(const place_t *place, int minutes, size_t *size) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(place, &session, NULL);
    uint8_t *data = NULL, *again;
    size_t again_size;
    ticks(w, minutes * 600 + 7);
    if(w->outcome != 0) {
        ps2_live_save_info_t info = {.campaign = place->campaign};
        assert(ps2_live_save_write(w, &info, &data, size) < 0);
        stop(w, session);
        return NULL;
    }
    save(w, place, &data, size);
    stop(w, session);
    for(int turn = 0; turn < 3; ++turn) {
        ps2_live_save_info_t info;
        uint32_t time;
        assert(ps2_live_save_check(data, *size, &info) == 0);
        w = start(place, &session, &info);
        if(ps2_live_save_load(w, data, *size) < 0) {
            fprintf(stderr, "load: %s\n", ps2_live_save_last_error());
            assert(0);
        }
        assert(w->world_time_ms == info.world_time_ms);
        save(w, place, &again, &again_size);
        assert(again_size == *size && memcmp(again, data, again_size) == 0);
        free(again);
        time = w->world_time_ms;
        ticks(w, 300);
        assert(w->world_time_ms > time);
        if(w->outcome == 0 && turn < 2) { /* and from where it went on */
            free(data);
            save(w, place, &data, size);
        }
        stop(w, session);
    }
    printf("save: campaign %d mission %d, %d min: %lu bytes\n", place->campaign,
           place->scenario + 1, minutes, (unsigned long)*size);
    return data;
}

static void put32(uint8_t *p, uint32_t v) {
    for(int i = 0; i < 4; ++i)
        p[i] = (uint8_t)(v >> (8 * i));
}

static void check_damage(const place_t *place, const place_t *other, const uint8_t *data,
                         size_t size) {
    ps2_live_save_info_t info, good;
    uint8_t *copy = malloc(size + 1);
    size_t header = data[6] | (size_t)data[7] << 8;
    ps2_campaign_session_t *session;
    ps2_live_world_t *w;
    unsigned accepted = 0;
    assert(copy != NULL && header < DC_SAVES_HEAD);
    assert(ps2_live_save_check(data, size, &good) == 0);
    assert(ps2_live_save_peek(data, header, &info) == 0 && memcmp(&info, &good, sizeof info) == 0);
    for(size_t n = 0; n < size; n += n < 400 || n + 40 > size ? 1 : 37)
        assert(ps2_live_save_check(data, n, &info) < 0);
    for(size_t i = 0; i < size; i += i < 400 ? 1 : 7) {
        memcpy(copy, data, size);
        copy[i] ^= (uint8_t)(1u << (i % 8));
        assert(ps2_live_save_check(copy, size, &info) < 0);
    }
    memcpy(copy, data, size);
    copy[size] = 0;
    assert(ps2_live_save_check(copy, size + 1, &info) < 0);
    memcpy(copy, data, size);
    copy[4] = PS2_LIVE_SAVE_VERSION + 1;
    put32(copy + header - 4, ps2_save_crc32(copy, header - 4));
    assert(ps2_live_save_peek(copy, size, &info) < 0);
    /* Nonsense with good checksums must be found too, without a crash. */
    srand(7);
    for(int n = 0; n < 400; ++n) {
        memcpy(copy, data, size);
        for(int k = 0; k <= n % 4; ++k)
            copy[header + (size_t)rand() % (size - header)] = (uint8_t)rand();
        put32(copy + header - 8, ps2_save_crc32(copy + header, size - header));
        put32(copy + header - 4, ps2_save_crc32(copy, header - 4));
        accepted += ps2_live_save_check(copy, size, &info) == 0;
    }
    printf("save: %u of 400 damaged games with good checksums still decode\n", accepted);
    /* Another mission, and the right one after some time. */
    w = start(other, &session, &good);
    assert(ps2_live_save_load(w, data, size) < 0);
    stop(w, session);
    w = start(place, &session, &good);
    ticks(w, 1);
    assert(ps2_live_save_load(w, data, size) < 0);
    stop(w, session);
    /* The same mission with another start of the random numbers. */
    ps2_func_119858(good.start_random + 1);
    free(copy);
}

/* ------------------------------------------------------------------------
 * A card in memory that can fail in every operation.
 * ------------------------------------------------------------------------ */

enum { CARD_FILES = 120, CARD_BLOCKS = 200 };
typedef struct {
    char name[DC_SAVES_NAME];
    uint8_t *data;
    size_t size;
} card_file_t;
typedef struct {
    card_file_t files[CARD_FILES];
    int present, operations, pull_at; /* taken out before this operation */
    int bad_write;                    /* 1 short, 2 a wrong byte, 3 half and refused */
    int unreadable;
} card_t;

static int blocks_of(size_t size) {
    return (int)((size + 128 + 511) / 512);
}

static int used(const card_t *card) {
    int n = 0;
    for(int i = 0; i < CARD_FILES; ++i)
        n += card->files[i].name[0] != '\0' ? blocks_of(card->files[i].size) : 0;
    return n;
}

static int gone(card_t *card) {
    if(card->operations++ == card->pull_at)
        card->present = 0;
    return !card->present;
}

static card_file_t *find(card_t *card, const char *name) {
    for(int i = 0; i < CARD_FILES; ++i)
        if(card->files[i].name[0] != '\0' && strcmp(card->files[i].name, name) == 0)
            return &card->files[i];
    return NULL;
}

static int card_free(void *context, char place[3]) {
    card_t *card = context;
    if(gone(card))
        return -1;
    strcpy(place, "A1");
    return CARD_BLOCKS - used(card);
}

static int card_list(void *context, char (*names)[DC_SAVES_NAME], int *blocks, int limit) {
    card_t *card = context;
    int n = 0;
    if(gone(card) || card->unreadable)
        return -1;
    for(int i = 0; i < CARD_FILES && n < limit; ++i)
        if(strncmp(card->files[i].name, "AOE2SAVE_", 9) == 0) {
            strcpy(names[n], card->files[i].name);
            blocks[n++] = blocks_of(card->files[i].size);
        }
    return n;
}

static int card_head(void *context, const char *name, uint8_t *out, size_t *size) {
    card_t *card = context;
    card_file_t *file = gone(card) ? NULL : find(card, name);
    if(file == NULL)
        return -1;
    *size = file->size < DC_SAVES_HEAD ? file->size : DC_SAVES_HEAD;
    memcpy(out, file->data, *size);
    return 0;
}

static int card_read(void *context, const char *name, uint8_t **data, size_t *size) {
    card_t *card = context;
    card_file_t *file = gone(card) ? NULL : find(card, name);
    if(file == NULL)
        return -1;
    *data = malloc(file->size + 1);
    assert(*data != NULL);
    memcpy(*data, file->data, file->size);
    *size = file->size;
    return 0;
}

static void put(card_t *card, const char *name, const uint8_t *data, size_t size) {
    for(int i = 0; i < CARD_FILES; ++i)
        if(card->files[i].name[0] == '\0') {
            strcpy(card->files[i].name, name);
            card->files[i].data = malloc(size + 1);
            assert(card->files[i].data != NULL);
            memcpy(card->files[i].data, data, size);
            card->files[i].size = size;
            return;
        }
    assert(0);
}

static int card_write(void *context, const char *name, const char *title, const uint8_t *data,
                      size_t size) {
    card_t *card = context;
    if(gone(card))
        return -1;
    assert(strncmp(name, "AOE2SAVE_", 9) == 0 && title[0] != '\0');
    assert(find(card, name) == NULL && blocks_of(size) <= CARD_BLOCKS - used(card));
    put(card, name, data, card->bad_write == 1 || card->bad_write == 3 ? size / 2 : size);
    if(card->bad_write == 2)
        find(card, name)->data[size / 2] ^= 1;
    return card->bad_write == 3 ? -1 : 0;
}

static int card_remove(void *context, const char *name) {
    card_t *card = context;
    card_file_t *file = gone(card) ? NULL : find(card, name);
    if(file == NULL)
        return -1;
    assert(strncmp(name, "AOE2SAVE_", 9) == 0);
    free(file->data);
    memset(file, 0, sizeof *file);
    return 0;
}

static const uint8_t foreign[700] = {1, 2, 3};

static card_t *card_new(void) {
    card_t *card = calloc(1, sizeof *card);
    assert(card != NULL);
    card->present = 1;
    card->pull_at = -1;
    put(card, "AOE2DCPROF0", foreign, sizeof foreign);
    put(card, "AOE2DCSAVE1", foreign, sizeof foreign);
    put(card, "OTHER_GAME", foreign, sizeof foreign);
    return card;
}

static int games(card_t *card, int *valid) {
    int n = 0;
    *valid = 0;
    for(int i = 0; i < CARD_FILES; ++i)
        if(strncmp(card->files[i].name, "AOE2SAVE_", 9) == 0) {
            ps2_live_save_info_t info;
            ++n;
            *valid += ps2_live_save_check(card->files[i].data, card->files[i].size, &info) == 0;
        }
    return n;
}

static void card_release(card_t *card) {
    static const char *const names[] = {"AOE2DCPROF0", "AOE2DCSAVE1", "OTHER_GAME"};
    for(int i = 0; i < 3; ++i) {
        card_file_t *file = find(card, names[i]);
        assert(file != NULL && file->size == sizeof foreign &&
               memcmp(file->data, foreign, sizeof foreign) == 0);
    }
    for(int i = 0; i < CARD_FILES; ++i)
        free(card->files[i].data);
    free(card);
}

static dc_saves_io_t io_of(card_t *card) {
    return (dc_saves_io_t){card, card_free, card_list, card_head, card_read, card_write,
                           card_remove};
}

/* Draws every screen that appears, with its texts in the current language. */
static uint16_t *canvas;
static int nothing(void *context) {
    (void)context;
    return 0;
}

static int button(void *context, int x, int y, int w, int h, unsigned label, int focused) {
    (void)context;
    (void)focused;
    assert(x >= 0 && y >= 0 && x + w <= 640 && y + h <= 448 && ps2_ui_string(label)[0] != '\0');
    return 0;
}

static uint32_t now_ms;
static void settle(dc_saves_t *s) {
    const dc_saves_draw_t draw = {NULL, {canvas, 640, 640, 448}, nothing, nothing, button};
    for(int i = 0; i < 200 && s->result == DC_SAVES_OPEN; ++i) {
        dc_saves_step_t before = s->step;
        assert(dc_saves_draw(s, &draw) == 0);
        /* The working message must have been shown before the work starts. */
        int changed = dc_saves_update(s, now_ms += 100);
        if(!changed && s->step == before && before != DC_SAVES_DONE &&
           !(before >= DC_SAVES_CHECKING && before <= DC_SAVES_DELETING))
            return;
    }
}

static uint8_t *copy_of(const uint8_t *data, size_t size) {
    uint8_t *copy = malloc(size);
    assert(copy != NULL);
    memcpy(copy, data, size);
    return copy;
}

static void open_save(dc_saves_t *s, const dc_saves_io_t *io, const uint8_t *data, size_t size) {
    dc_saves_open(s, DC_SAVES_SAVE, io, copy_of(data, size), size);
    settle(s);
}

static void check_card(const uint8_t *data, size_t size) {
    dc_saves_t s;
    card_t *card = card_new();
    dc_saves_io_t io = io_of(card);
    int valid, count, operations;

    /* A new file: "New", then OK. */
    open_save(&s, &io, data, size);
    assert(s.step == DC_SAVES_LIST && s.count == 0 && s.selected == 0);
    assert(dc_saves_input(&s, -1, 1, 0) && s.step == DC_SAVES_ASK_NEW && s.selected == 0);
    settle(&s);
    dc_saves_input(&s, -1, 1, 0);
    assert(s.step == DC_SAVES_WRITING);
    settle(&s);
    assert(s.result == DC_SAVES_CLOSED && games(card, &valid) == 1 && valid == 1);
    dc_saves_close(&s);

    /* Over the first one: Cancel has the focus. */
    open_save(&s, &io, data, size);
    assert(s.count == 1 && s.entries[0].valid);
    dc_saves_input(&s, -1, 1, 0);
    assert(s.step == DC_SAVES_ASK_OVER && s.selected == 1);
    settle(&s);
    dc_saves_input(&s, -1, 1, 0);
    assert(s.step == DC_SAVES_LIST);
    dc_saves_input(&s, -1, 1, 0);
    dc_saves_input(&s, 2, 0, 0);
    operations = card->operations;
    dc_saves_input(&s, -1, 1, 0);
    settle(&s);
    operations = card->operations - operations;
    assert(s.result == DC_SAVES_CLOSED && games(card, &valid) == 1 && valid == 1);
    dc_saves_close(&s);

    /* The card is taken out before each operation of the same. */
    for(int k = 0; k <= operations; ++k) {
        open_save(&s, &io, data, size);
        dc_saves_input(&s, -1, 1, 0);
        dc_saves_input(&s, 2, 0, 0);
        card->pull_at = card->operations + k;
        dc_saves_input(&s, -1, 1, 0);
        settle(&s);
        assert(s.result == DC_SAVES_CLOSED ||
               (s.step == DC_SAVES_MESSAGE && s.message == 50112));
        dc_saves_close(&s);
        count = games(card, &valid);
        assert(valid >= 1 && count == valid);
        card->present = 1;
        card->pull_at = -1;
        while(games(card, &valid) > 1) { /* what a person would do next */
            dc_saves_open(&s, DC_SAVES_DELETE, &io, NULL, 0);
            settle(&s);
            dc_saves_input(&s, -1, 1, 0);
            assert(s.step == DC_SAVES_ASK_DELETE && s.selected == 1);
            settle(&s);
            dc_saves_input(&s, 3, 0, 0);
            dc_saves_input(&s, -1, 1, 0);
            settle(&s);
            dc_saves_close(&s);
        }
    }

    /* A write that goes wrong leaves the old game and no rest of the new. */
    for(int bad = 1; bad <= 3; ++bad) {
        card->bad_write = bad;
        open_save(&s, &io, data, size);
        dc_saves_input(&s, -1, 1, 0);
        dc_saves_input(&s, 2, 0, 0);
        dc_saves_input(&s, -1, 1, 0);
        settle(&s);
        assert(s.step == DC_SAVES_MESSAGE && s.message == 50125);
        dc_saves_input(&s, -1, 1, 0);
        settle(&s);
        assert(s.step == DC_SAVES_LIST && s.count == 1);
        dc_saves_close(&s);
        assert(games(card, &valid) == 1 && valid == 1);
    }
    card->bad_write = 0;

    /* Until it is full. */
    for(count = 1;; ++count) {
        open_save(&s, &io, data, size);
        assert(s.count == count);
        dc_saves_input(&s, 0, 0, 0); /* up to Cancel, up to New */
        dc_saves_input(&s, 0, 0, 0);
        dc_saves_input(&s, -1, 1, 0);
        assert(s.step == DC_SAVES_ASK_NEW);
        dc_saves_input(&s, -1, 1, 0);
        settle(&s);
        if(s.result != DC_SAVES_CLOSED)
            break;
        dc_saves_close(&s);
    }
    assert(s.step == DC_SAVES_MESSAGE && s.message == 50127 && games(card, &valid) == count &&
           valid == count && CARD_BLOCKS - used(card) < blocks_of(size));
    printf("save: %d games of %lu bytes fit\n", count, (unsigned long)size);
    dc_saves_close(&s);

    /* Load: the first, and one that was damaged afterwards. */
    dc_saves_open(&s, DC_SAVES_LOAD, &io, NULL, 0);
    settle(&s);
    dc_saves_input(&s, -1, 1, 0);
    assert(s.step == DC_SAVES_ASK_LOAD);
    settle(&s);
    dc_saves_input(&s, -1, 1, 0);
    settle(&s);
    assert(s.result == DC_SAVES_LOADED && s.size == size && memcmp(s.data, data, size) == 0);
    dc_saves_close(&s);
    for(int i = 0; i < CARD_FILES; ++i)
        if(strncmp(card->files[i].name, "AOE2SAVE_", 9) == 0)
            card->files[i].data[size - 9] ^= 0x10;
    dc_saves_open(&s, DC_SAVES_LOAD, &io, NULL, 0);
    settle(&s);
    dc_saves_input(&s, -1, 1, 0);
    dc_saves_input(&s, -1, 1, 0);
    settle(&s);
    assert(s.step == DC_SAVES_MESSAGE && s.message == 50132 && s.data == NULL);
    dc_saves_close(&s);
    for(int i = 0; i < CARD_FILES; ++i)
        if(strncmp(card->files[i].name, "AOE2SAVE_", 9) == 0)
            card->files[i].data[20] ^= 0x10;
    dc_saves_open(&s, DC_SAVES_LOAD, &io, NULL, 0);
    settle(&s);
    assert(s.step == DC_SAVES_LIST && s.count == count && !s.entries[0].valid);
    dc_saves_input(&s, -1, 1, 0);
    assert(s.step == DC_SAVES_MESSAGE && s.message == 50132);
    dc_saves_close(&s);

    /* Delete all: with the last one the screen closes. */
    dc_saves_open(&s, DC_SAVES_DELETE, &io, NULL, 0);
    for(settle(&s); s.result == DC_SAVES_OPEN; settle(&s)) {
        assert(s.step == DC_SAVES_LIST && s.count == count--);
        dc_saves_input(&s, -1, 1, 0);
        dc_saves_input(&s, 2, 0, 0);
        dc_saves_input(&s, -1, 1, 0);
    }
    assert(count == 0 && games(card, &valid) == 0);
    dc_saves_close(&s);

    /* No games, no card, no list and nothing to save. */
    dc_saves_open(&s, DC_SAVES_LOAD, &io, NULL, 0);
    settle(&s);
    assert(s.step == DC_SAVES_MESSAGE && s.message == 50137);
    dc_saves_input(&s, -1, 1, 0);
    assert(s.result == DC_SAVES_CLOSED);
    dc_saves_close(&s);
    card->unreadable = 1;
    open_save(&s, &io, data, size);
    assert(s.step == DC_SAVES_MESSAGE && s.message == 50118);
    dc_saves_close(&s);
    card->present = 0;
    open_save(&s, &io, data, size);
    assert(s.step == DC_SAVES_MESSAGE && s.message == 50112);
    dc_saves_close(&s);
    dc_saves_open(&s, DC_SAVES_SAVE, &io, NULL, 0);
    settle(&s);
    assert(s.step == DC_SAVES_MESSAGE && s.message == 50143);
    dc_saves_input(&s, -1, 0, 1);
    assert(s.result == DC_SAVES_CLOSED);
    dc_saves_close(&s);
    card_release(card);
}

/* A unit on patrol goes on between its two points after loading. */
static void check_patrol(const place_t *place) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start(place, &session, NULL);
    ps2_live_patrol_t route, loaded;
    ps2_live_save_info_t info;
    ps2_object_t *unit = NULL;
    uint8_t *data, *again;
    size_t size, again_size;
    float home, away = 0.0f, y;
    int32_t id;
    int seen = 0;
    ticks(w, 20);
    for(int32_t i = 0; i < w->registry.capacity && unit == NULL; ++i) {
        ps2_object_t *o = w->registry.objects[i];
        if(o != NULL && o->master != NULL && o->owner == &w->players[1] && o->state == 2 &&
           o->master->id == 448)
            unit = o;
    }
    assert(unit != NULL);
    id = unit->id;
    home = unit->x;
    y = unit->y;
    for(int dx = 8; dx >= 4 && !seen; --dx)
        for(int side = -1; side <= 1 && !seen; side += 2)
            if(ps2_live_world_site_clear(w, 70, home + (float)(dx * side), y) == 1) {
                away = home + (float)(dx * side);
                seen = ps2_live_world_patrol(w, unit, away, y);
            }
    assert(seen == 1);
    ticks(w, 12);
    assert(ps2_live_world_patrol_route(w, unit, &route) == 1);
    save(w, place, &data, &size);
    stop(w, session);
    assert(ps2_live_save_check(data, size, &info) == 0);
    w = start(place, &session, &info);
    assert(ps2_live_save_load(w, data, size) == 0);
    unit = w->registry.objects[id];
    assert(ps2_live_world_patrol_route(w, unit, &loaded) == 1);
    assert(loaded.count == route.count && loaded.index == route.index &&
           loaded.flags == route.flags &&
           memcmp(loaded.points, route.points, sizeof route.points) == 0);
    save(w, place, &again, &again_size);
    assert(again_size == size && memcmp(again, data, size) == 0);
    free(again);
    free(data);
    seen = 0;
    for(int t = 0; t < 900 && seen < 4; ++t) {
        ticks(w, 1);
        if(fabsf(unit->x - (seen & 1 ? home : away)) < 1.0f)
            ++seen;
    }
    assert(seen == 4);
    /* So do its stance, whom it guards and the place it holds. */
    {
        ps2_behavior_state_t *mind = ((ps2_behavior_slot_t *)unit->fC8)->state, before;
        ps2_object_t *kept = NULL;
        for(int32_t i = 0; i < w->registry.capacity && kept == NULL; ++i) {
            ps2_object_t *o = w->registry.objects[i];
            if(o != NULL && o->master != NULL && o->owner == &w->players[1] && o->state == 2 &&
               o->master->id == 83)
                kept = o;
        }
        assert(kept != NULL && ps2_live_world_select(w, unit, 0) == 1);
        assert(ps2_live_world_stance_selected(w, 1) == 1);
        assert(ps2_live_world_guard_selected(w, kept) == 1);
        assert(ps2_live_world_market_trade(w, 1, 1, 0) == 1);
        ticks(w, 9);
        before = *mind;
        assert(before.f44[0] == 0x2BD && before.f44[5] == kept->id);
        save(w, place, &data, &size);
        stop(w, session);
        assert(ps2_live_save_check(data, size, &info) == 0);
        w = start(place, &session, &info);
        assert(ps2_live_save_load(w, data, size) == 0);
        mind = ((ps2_behavior_slot_t *)w->registry.objects[id]->fC8)->state;
        assert(mind->f2E == 1 && mind->f5C == before.f5C && mind->f154 == before.f154 &&
               mind->f158 == before.f158 &&
               memcmp(mind->f44, before.f44, sizeof before.f44) == 0);
        assert(w->market_trades[1] == -1 && w->market_price[1] < 0.98f &&
               w->market_price[0] == 1.0f);
        save(w, place, &again, &again_size);
        assert(again_size == size && memcmp(again, data, size) == 0);
        free(again);
        free(data);
    }
    stop(w, session);
}

int main(int argc, char **argv) {
    static genie_entry_t table[GENIE_ENTRY_COUNT];
    static ps2_resource_t resources[GENIE_ENTRY_COUNT];
    static const place_t places[] = {
        {.campaign = 0, .scenario = 0}, {.campaign = 3, .scenario = 4},
        {.campaign = 4, .scenario = 5},
        {.campaign = -1, .rms = {.map_size = 96, .player_count = 4, .player_civ = 1, .ai_civ = 13,
         .ai_civ_extra = {2, 3}, .difficulty = 1, .population = 75, .seed = 77}},
        {.campaign = -1, .rms = {.map_index = 4, .map_size = 64, .player_count = 2,
         .player_civ = 5, .ai_civ = 6, .difficulty = 2, .population = 75, .game_mode = 1,
         .rules = PS2_RULES_CURRENT, .seed = 5}}};
    FILE *archive, *elf;
    if(argc != 3) {
        fprintf(stderr, "usage: %s ALL_DATA.BIN AGE2.ELF\n", argv[0]);
        return 2;
    }
    elf_path = argv[2];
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
    los_tables = ps2_los_tables_load(ps2_ui_ptr(PS2_LOS_REGION_BASE, PS2_LOS_REGION_SIZE),
                                     PS2_LOS_REGION_SIZE);
    canvas = malloc(640u * 448u * 2u);
    assert(los_tables != NULL && canvas != NULL);
    for(int c = 0; c < PS2_CAMPAIGN_COUNT; ++c) {
        ps2_func_188C20(&infos[c], c);
        ps2_func_342820(&records[c]);
        ps2_func_342900(&records[c], &infos[c]);
        records[c].unlocked = records[c].count - 1;
        memset(records[c].status, 1, sizeof records[c].status);
    }
    for(size_t i = 0; i < sizeof places / sizeof *places; ++i) {
        size_t size = 0;
        uint8_t *data = round_trip(&places[i], 6, &size);
        assert(data != NULL);
        if(i == 0 || i == 3)
            check_damage(&places[i], &places[i == 0 ? 2 : 4], data, size);
        if(i == 0 || i == 3)
            check_card(data, size);
        free(data);
    }
    check_patrol(&places[3]);
    free(canvas);
    ps2_los_tables_release(los_tables);
    fclose(archive);
    puts("live save tests passed");
    return 0;
}
