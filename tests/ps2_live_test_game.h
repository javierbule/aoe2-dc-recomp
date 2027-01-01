/* Games for the host tests of a running world, included by each of them. */
#ifndef AOE2DC_PS2_LIVE_TEST_GAME_H
#define AOE2DC_PS2_LIVE_TEST_GAME_H

#include "genie_data.h"
#include "ps2_campaign.h"
#include "ps2_live_save.h"
#include "ps2_live_world.h"
#include "ps2_random.h"
#include "ps2_rms.h"
#include "ps2_ui.h"

#include <assert.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MILITIA = 74, ARCHER = 4, SCOUT = 448, VILLAGER = 83, RAM = 0x23, MONK = 125, HOUSE = 70 };

static const char *elf_path;
static ps2_los_tables_t *los_tables;
static int start_map; /* which random map start() makes, 0 the first */
static void (*start_change)(ps2_campaign_session_t *); /* and what is done to it */

static int read_sectors(void *context, uint32_t start, uint32_t count, void *out) {
    FILE *f = context;
    return fseek(f, (long)start * 2048, SEEK_SET) == 0 &&
           fread(out, 1, (size_t)count * 2048, f) > 0 ? 0 : -1;
}

static ps2_live_world_t *start(int seed, int rules, ps2_campaign_session_t **session,
                               const ps2_live_save_info_t *loading) {
    ps2_rms_config_t map = {.map_index = start_map, .map_size = 96, .player_count = 2, .player_civ = 1, .ai_civ = 13,
                            .difficulty = 4, .population = 75, .rules = (int16_t)rules,
                            .seed = (uint32_t)seed};
    char message[256] = "";
    ps2_live_world_t *w;
    if(loading != NULL)
        map.rules = loading->rms.rules;
    rules = map.rules;
    if(map.rules >= PS2_RULES_BEACHES) /* the open maps of before leave room for the scenes */
        map.rules = PS2_RULES_COUNTS;
    *session = ps2_rms_generate_session(&map, los_tables, message, sizeof message);
    assert(*session != NULL);
    (*session)->rules = rules;
    if(start_change != NULL)
        start_change(*session);
    if(loading != NULL)
        ps2_func_119858(loading->start_random);
    w = ps2_live_world_create_consuming(*session, elf_path);
    assert(w != NULL);
    /* Loading a game of older rules puts its heights right: compare with that. */
    if(loading == NULL && rules < PS2_RULES_GROUND)
        assert(ps2_live_world_restore_heights(w) == 1);
    return w;
}

static void stop(ps2_live_world_t *w, ps2_campaign_session_t *session) {
    ps2_live_world_release(w);
    ps2_campaign_session_release(session);
}

static void ticks(ps2_live_world_t *w, int count) {
    while(count-- > 0)
        assert(ps2_live_world_tick(w, 50) >= 0);
}

/* Saves, loads into a new game and saves again: the same bytes. */
static int used_groups(const ps2_live_world_t *w) {
    int n = 0;
    for(const ps2_group_t *g = w->group_sentinel.next; g != &w->group_sentinel; g = g->next)
        n += g->count > 0;
    return n;
}

/* Nothing stands there, whoever has seen it and however steep it is. */
static inline int empty_site(ps2_live_world_t *w, int16_t id, float x, float y) {
    ps2_campaign_session_t *session = (ps2_campaign_session_t *)(uintptr_t)w->session;
    const int rules = session->rules;
    int clear;
    session->rules = rules < PS2_RULES_SITES ? rules : PS2_RULES_SITES - 1;
    clear = ps2_live_world_site_clear(w, id, x, y);
    session->rules = rules;
    return clear;
}

static int clear_area(ps2_live_world_t *w, float x, float y, int radius) {
    for(int dy = -radius; dy <= radius; ++dy)
        for(int dx = -radius; dx <= radius; ++dx)
            if(x + (float)dx < 3.0f || y + (float)dy < 3.0f ||
               x + (float)dx > (float)w->map_copy.width - 3.0f ||
               y + (float)dy > (float)w->map_copy.height - 3.0f ||
               empty_site(w, HOUSE, x + (float)dx, y + (float)dy) != 1)
                return 0;
    return 1;
}

/* Two clear places with a clear way between them. */
static inline void find_field(ps2_live_world_t *w, float length, float from[2], float to[2]) {
    for(int y = 6; y < w->map_copy.height - 6; ++y)
        for(int x = 6; x + (int)length < w->map_copy.width - 6; ++x) {
            int good = 1;
            for(int k = 0; k <= (int)length && good; k += 3)
                good = clear_area(w, (float)(x + k) + 0.5f, (float)y + 0.5f, 4);
            if(good) {
                from[0] = (float)x + 0.5f;
                from[1] = to[1] = (float)y + 0.5f;
                to[0] = from[0] + length;
                return;
            }
        }
    assert(!"no clear field in this map");
}

static inline void choose(ps2_live_world_t *w, ps2_object_t **units, int count) {
    for(int i = 0; i < count; ++i)
        assert(ps2_live_world_select(w, units[i], i > 0) >= 0);
    assert(w->selected_count == count);
}

static inline void war(ps2_live_world_t *w) {
    w->players[1].relations[2] = w->players[2].relations[1] = 3;
    w->diplomacy[1][2] = w->diplomacy[2][1] = 3;
}

static void write_save(ps2_live_world_t *w, uint8_t **data, size_t *size) {
    ps2_live_save_info_t info = {.campaign = -1, .rms = {.rules = (int16_t)w->session->rules}};
    if(ps2_live_save_write(w, &info, data, size) < 0) {
        fprintf(stderr, "save: %s\n", ps2_live_save_last_error());
        assert(0);
    }
}

static inline void reload(ps2_live_world_t **w, ps2_campaign_session_t **session, int seed) {
    ps2_live_save_info_t info;
    uint8_t *data, *again;
    size_t size, again_size;
    const int before = used_groups(*w); /* the empty ones go in their next turn */
    write_save(*w, &data, &size);
    stop(*w, *session);
    assert(ps2_live_save_check(data, size, &info) == 0);
    *w = start(seed, PS2_RULES_CURRENT, session, &info);
    if(ps2_live_save_load(*w, data, size) < 0) {
        fprintf(stderr, "load: %s\n", ps2_live_save_last_error());
        assert(0);
    }
    assert(used_groups(*w) == before);
    write_save(*w, &again, &again_size);
    assert(again_size == size && memcmp(again, data, size) == 0);
    free(data);
    free(again);
}

/* Opens the game data named in the command line. */
static FILE *open_game(int argc, char **argv) {
    static genie_entry_t table[GENIE_ENTRY_COUNT];
    static ps2_resource_t resources[GENIE_ENTRY_COUNT];
    FILE *archive, *elf;
    if(argc < 3) {
        fprintf(stderr, "usage: %s ALL_DATA.BIN AGE2.ELF\n", argv[0]);
        exit(2);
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
    assert(los_tables != NULL);
    return archive;
}

#endif
