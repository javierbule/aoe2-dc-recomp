/* The random maps drawn as the original does: beaches, where things stand,
 * docks, and the maps of older saved games. */
#include "ps2_live_test_game.h"

#include "ps2_ai.h"
#include "ps2_ai_units.h"

enum { TYPES = 14, DOCK = 45, TOWN = 109, RELIC = 285, KING = 434, WALL = 117 };

static const int sizes[4] = {72, 96, 120, 144};

static ps2_campaign_session_t *draw_map(ps2_rms_config_t map) {
    char message[256] = "";
    ps2_campaign_session_t *s;
    if(map.population == 0)
        map.population = 75;
    s = ps2_rms_generate_session(&map, los_tables, message, sizeof message);
    if(s == NULL)
        fprintf(stderr, "map %d of %d: %s\n", map.map_index, map.map_size, message);
    assert(s != NULL);
    return s;
}

static int wet(int terrain) {
    return terrain == 1 || terrain == 4 || terrain == 22 || terrain == 23;
}

static uint32_t mix(uint32_t sum, uint32_t value) {
    return (sum ^ value) * UINT32_C(16777619);
}

static uint32_t sum_of(const ps2_campaign_session_t *s) {
    const ps2_scn_map_t *map = &s->world->map;
    uint32_t sum = UINT32_C(2166136261);
    for(int i = 0; i < map->width * map->height; ++i)
        sum = mix(sum, map->tiles[i].terrain | (uint32_t)map->tiles[i].elevation << 8 |
                       (uint32_t)map->tiles[i].f04 << 16);
    for(int p = 0; p < s->world->player_count; ++p) {
        const ps2_scn_player_t *player = &s->world->player[p];
        sum = mix(sum, (uint32_t)player->unit_count);
        sum = mix(sum, (uint32_t)(int32_t)(player->view_x * 256.0f));
        sum = mix(sum, (uint32_t)(int32_t)(player->view_y * 256.0f));
        for(int i = 0; i < player->unit_count; ++i) {
            const ps2_scn_unit_t *u = &player->units[i];
            sum = mix(sum, (uint32_t)u->type | (uint32_t)u->id << 16);
            sum = mix(sum, (uint32_t)(int32_t)(u->x * 256.0f));
            sum = mix(sum, (uint32_t)(int32_t)(u->y * 256.0f));
        }
    }
    return mix(sum, ps2_random_get_state());
}

/* Land beside water is always a beach, and there is no beach without water. */
static int check_beaches(const ps2_scn_map_t *map) {
    int beaches = 0;
    for(int y = 0; y < map->height; ++y)
        for(int x = 0; x < map->width; ++x) {
            const int terrain = map->tiles[y * map->width + x].terrain;
            int water = 0;
            if(wet(terrain))
                continue;
            for(int dy = -1; dy <= 1; ++dy)
                for(int dx = -1; dx <= 1; ++dx)
                    if(x + dx >= 0 && y + dy >= 0 && x + dx < map->width && y + dy < map->height)
                        water |= wet(map->tiles[(y + dy) * map->width + x + dx].terrain);
            assert(water == (terrain == 2));
            beaches += terrain == 2;
        }
    return beaches;
}

/* Everything stands inside the map and on a terrain of its own. */
static void check_objects(const ps2_campaign_session_t *s, const ps2_rms_config_t *cfg,
                          int *relics) {
    const ps2_scn_map_t *map = &s->world->map;
    const int regicide = cfg->game_mode == PS2_RMS_MODE_REGICIDE;
    unsigned total = 0;
    *relics = 0;
    for(int p = 0; p < s->world->player_count; ++p) {
        const ps2_scn_player_t *player = &s->world->player[p];
        int towns = 0, villagers = 0, scouts = 0, kings = 0;
        total += (unsigned)player->unit_count;
        for(int i = 0; i < player->unit_count; ++i) {
            const ps2_scn_unit_t *u = &player->units[i];
            const ps2_object_master_t *m = s->player_civ[p]->masters.master[u->type];
            const float *costs;
            int terrain;
            assert(m != NULL && u->x >= 0.0f && u->y >= 0.0f && u->x < (float)map->width &&
                   u->y < (float)map->height);
            costs = s->terrain_tables->costs[m->terrain_effect_id];
            terrain = map->tiles[(int)u->y * map->width + (int)u->x].terrain;
            if(!(costs[terrain] > 0.0f)) {
                fprintf(stderr, "map %d of %d, seed %u: %d of player %d on terrain %d\n",
                        cfg->map_index, cfg->map_size, cfg->seed, u->type, p, terrain);
                assert(0);
            }
            towns += u->type == TOWN;
            villagers += u->type == VILLAGER || u->type == 293;
            scouts += u->type == SCOUT;
            kings += u->type == KING;
            *relics += u->type == RELIC;
        }
        if(p > 0) {
            assert(towns == 1 && scouts == 1);
            assert(kings == regicide && villagers == (regicide ? 10 : 3));
        }
    }
    assert(total == s->unit_count);
}

static void check_maps(void) {
    int maps = 0, worst = 99;
    unsigned most = 0;
    for(int type = 0; type < TYPES; ++type) {
        int beaches = 0, walls = 0;
        for(int k = 0; k < 4 * 9; ++k) {
            const ps2_rms_config_t cfg = {
                .map_index = type, .map_size = sizes[k % 4], .player_count = 2 + k / 4 % 3,
                .player_civ = 1 + k % 13, .ai_civ = 1 + (k * 5 + 3) % 13,
                .game_mode = k % 3, .team_together = k & 1, .player_team = {1, 2, 1, 2},
                .seed = 1u + (uint32_t)(k * 7919 + type * 104729), .rules = PS2_RULES_CURRENT};
            ps2_campaign_session_t *s = draw_map(cfg);
            int relics;
            beaches += check_beaches(&s->world->map);
            check_objects(s, &cfg, &relics);
            if(cfg.map_size >= 120 && type != 11 && relics < worst)
                worst = relics;
            if(s->unit_count > most)
                most = s->unit_count;
            for(int p = 1; p < s->world->player_count; ++p)
                for(int i = 0; i < s->world->player[p].unit_count; ++i)
                    walls += s->world->player[p].units[i].type == WALL;
            if(k == 5) { /* the same seed, the same map */
                const uint32_t sum = sum_of(s);
                ps2_campaign_session_t *again = draw_map(cfg);
                assert(sum_of(again) == sum);
                ps2_campaign_session_release(again);
            }
            ps2_campaign_session_release(s);
            ++maps;
        }
        /* Water in Arabia (0) is rare; Fortress (6) alone has walls. */
        assert((beaches > 0 || type == 0) && (walls > 0) == (type == 6));
    }
    assert(worst == 5);
    printf("%d maps with their beaches, nothing out of place, at most %u objects\n", maps, most);
}

/* Maps of games saved before PS2_RULES_BEACHES, as they were drawn then. */
static void check_old_maps(void) {
    static const uint32_t known[TYPES] = {
        0xddd3f7c5, 0xa5b4d0a9, 0x04446c12, 0x9f3bb757, 0x1eb1f191,
        0x94acc4fd, 0x60f64b66, 0xb9336299, 0xc14b6d2d, 0x4d4a69d5,
        0xabc26ab0, 0xb54a79ce, 0xa18bb44f, 0x70995579};
    static const int rules[3] = {PS2_RULES_FIRST, PS2_RULES_START, PS2_RULES_COUNTS};
    int wrong = 0;
    for(int type = 0; type < TYPES; ++type) {
        ps2_campaign_session_t *s = draw_map((ps2_rms_config_t){
            .map_index = type, .map_size = sizes[type % 4], .player_count = 2 + type % 3,
            .player_civ = 3, .ai_civ = 7, .seed = 1234u + (uint32_t)type,
            .game_mode = type % 3, .rules = (int16_t)rules[type % 3]});
        const uint32_t sum = sum_of(s);
        if(sum != known[type]) {
            fprintf(stderr, "old map %d: 0x%08x\n", type, sum);
            ++wrong;
        }
        ps2_campaign_session_release(s);
    }
    assert(wrong == 0);
}

static ps2_live_world_t *start_type(int type, int rules, ps2_campaign_session_t **session) {
    ps2_live_world_t *w;
    *session = draw_map((ps2_rms_config_t){.map_index = type, .map_size = 96, .player_count = 3,
                                           .player_civ = 1, .ai_civ = 13, .difficulty = 2,
                                           .reveal_map = 1, .seed = 31u + (uint32_t)type,
                                           .rules = (int16_t)rules});
    w = ps2_live_world_create(*session, elf_path);
    assert(w != NULL);
    return w;
}

static int beside_beach(const ps2_live_world_t *w, float x, float y) {
    const ps2_scn_map_t *map = &w->map_copy;
    const int tx = (int)x, ty = (int)y;
    return wet(map->tiles[ty * map->width + tx].terrain) &&
           (map->tiles[(ty - 1) * map->width + tx].terrain == 2 ||
            map->tiles[(ty + 1) * map->width + tx].terrain == 2 ||
            map->tiles[ty * map->width + tx - 1].terrain == 2 ||
            map->tiles[ty * map->width + tx + 1].terrain == 2);
}

/* The nearest place to the town where the person can put a dock. */
static int person_dock(ps2_live_world_t *w, float at[2]) {
    const ps2_scn_player_t *me = &w->session->world->player[1];
    float best = INFINITY;
    for(int y = 2; y < w->map_copy.height - 2; ++y)
        for(int x = 2; x < w->map_copy.width - 2; ++x) {
            const float px = (float)x + 0.5f, py = (float)y + 0.5f;
            const float far = hypotf(px - me->view_x, py - me->view_y);
            const int clear = ps2_live_world_site_clear(w, DOCK, px, py);
            assert(clear >= 0 && (clear == 0 || beside_beach(w, px, py)));
            if(clear == 0 || far >= best)
                continue;
            best = far;
            at[0] = px;
            at[1] = py;
        }
    return best < INFINITY;
}

static void check_docks(void) {
    static const int types[] = {1, 2, 3, 4, 5, 9, 10, 11, 12, 13};
    int built = 0;
    for(size_t t = 0; t < sizeof types / sizeof *types; ++t) {
        ps2_campaign_session_t *session;
        ps2_live_world_t *w = start_type(types[t], PS2_RULES_CURRENT, &session);
        ps2_object_t *workers[3];
        float at[2];
        int ids[4] = {0}, count = 0, done = 0;
        assert(person_dock(w, at));
        for(int i = 0; i < w->players[1].objects.count && count < 3; ++i)
            if(w->players[1].objects.items[i]->master->unit_class == 4)
                workers[count++] = w->players[1].objects.items[i];
        choose(w, workers, count);
        ids[1] = ps2_live_world_place_building(w, DOCK, at[0], at[1]);
        assert(ids[1] > 0);
        for(int p = 2; p <= 3; ++p) {
            /* The computer has been everywhere. */
            assert(ps2_func_1384C0(w->visibility[p], 0, 0, w->map_copy.width - 1,
                                   w->map_copy.height - 1, 0) >= 0);
            for(int i = 0; i < w->ai_players[p]->rule_count; ++i)
                w->ai_players[p]->rules[i].disabled = 1;
            if(ps2_ai_units_dock_site(w, w->ai_players[p], DOCK, &at[0], &at[1]) != 1) {
                fprintf(stderr, "map %d: no dock for the computer %d\n", types[t], p);
                assert(0);
            }
            assert(beside_beach(w, at[0], at[1]));
            ids[p] = ps2_live_world_place_building_for(w, p, DOCK, at[0], at[1]);
            assert(ids[p] > 0);
        }
        for(int turn = 0; turn < 400 && done != 7; ++turn) {
            ticks(w, 20);
            for(int p = 1; p <= 3; ++p) {
                const ps2_object_t *o = ps2_func_332E60(&w->registry, ids[p]);
                assert(o != NULL);
                done |= (o->state == 2) << (p - 1);
            }
        }
        printf("map %d: docks finished %d%d%d\n", types[t], done & 1, done >> 1 & 1, done >> 2);
        assert((done & 1) != 0);
        built += (done & 1) + (done >> 1 & 1) + (done >> 2);
        stop(w, session);
    }
    printf("%d docks built beside a beach\n", built);
}

/* A game saved with the rules of before still has docks on any shore. */
static void check_old_dock(void) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w = start_type(1, PS2_RULES_COUNTS, &session);
    int sites = 0;
    for(int y = 2; y < w->map_copy.height - 2; ++y)
        for(int x = 2; x < w->map_copy.width - 2; ++x)
            sites += ps2_live_world_site_clear(w, DOCK, (float)x + 0.5f, (float)y + 0.5f) == 1;
    assert(sites > 0);
    stop(w, session);
}

/* Seven minutes, a save, and the same map and game after loading it. */
static void check_saves(void) {
    static const int types[] = {4, 6, 11, 12};
    for(size_t t = 0; t < sizeof types / sizeof *types; ++t) {
        ps2_live_save_info_t info = {.campaign = -1, .rms = {
            .map_index = types[t], .map_size = 120, .player_count = 4, .player_civ = 6,
            .ai_civ = 9, .ai_civ_extra = {2, 5}, .difficulty = 1, .population = 100,
            .seed = 900u + (uint32_t)t, .rules = PS2_RULES_CURRENT}};
        ps2_campaign_session_t *session = draw_map(info.rms);
        ps2_live_world_t *w = ps2_live_world_create_consuming(session, elf_path);
        uint8_t *data, *again;
        size_t size, again_size;
        assert(w != NULL);
        ticks(w, 8400);
        assert(ps2_live_save_write(w, &info, &data, &size) >= 0);
        stop(w, session);
        assert(ps2_live_save_check(data, size, &info) == 0);
        session = draw_map(info.rms);
        ps2_func_119858(info.start_random);
        w = ps2_live_world_create_consuming(session, elf_path);
        assert(w != NULL);
        if(ps2_live_save_load(w, data, size) < 0) {
            fprintf(stderr, "map %d: %s\n", types[t], ps2_live_save_last_error());
            assert(0);
        }
        assert(ps2_live_save_write(w, &info, &again, &again_size) >= 0);
        assert(again_size == size && memcmp(again, data, size) == 0);
        ticks(w, 200);
        printf("map %d: a game of %zu bytes goes on\n", types[t], size);
        free(again);
        free(data);
        stop(w, session);
    }
}

int main(int argc, char **argv) {
    FILE *archive = open_game(argc, argv);
    check_old_maps();
    check_maps();
    check_old_dock();
    check_docks();
    check_saves();
    fclose(archive);
    printf("PS2 random map drawing test passed\n");
    return 0;
}
