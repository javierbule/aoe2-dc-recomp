/* Long games of random orders with every class of unit and building, looking
 * for anything that ends in the error box: maps, civilizations, ages and
 * missions change with the seed.
 * ps2_live_chaos_test ALL_DATA.BIN AGE2.ELF [first seed] [seeds] [turns] */
#include "dc_live_play.h"
#include "ps2_live_test_game.h"

enum { W = 640, H = 448, MISSIONS = 31 };

static uint32_t dice;
static uint32_t roll(uint32_t limit) {
    dice = dice * 1664525u + 1013904223u;
    return (dice >> 12) % limit;
}

typedef struct {
    int seed, turn;
    const char *doing;
    int mission, campaign, number; /* mission < 0: a random map */
    ps2_rms_config_t map;
    ps2_campaign_session_t *session;
    ps2_live_world_t *w;
} game_t;

static unsigned long kinds[256]; /* actions seen, by kind */

static int bad(const game_t *g, const char *what) {
    char error[256];
    snprintf(error, sizeof error, "%s", ps2_live_world_last_error());
    fprintf(stderr, "CHAOS FAILURE seed %d turn %d (%s): %s, %s\n", g->seed, g->turn, g->doing,
            what, error);
    return -1;
}
#define TRY(call) do { if((call) < 0) return bad(g, #call); } while(0)

static int open_world(game_t *g, const ps2_live_save_info_t *loading) {
    static ps2_campaign_record_t record;
    char message[256] = "";
    if(g->mission >= 0) {
        ps2_campaign_info_t info;
        assert(ps2_func_188C20(&info, g->campaign) == 1);
        ps2_func_342820(&record);
        ps2_func_342900(&record, &info);
        record.unlocked = info.count - 1;
        memset(record.status, 1, sizeof record.status);
        g->session = ps2_campaign_session_load(&record, g->number, los_tables, message,
                                               sizeof message);
        if(g->session != NULL)
            g->session->rules = PS2_RULES_CURRENT;
    } else {
        g->session = ps2_rms_generate_session(&g->map, los_tables, message, sizeof message);
    }
    if(g->session == NULL)
        return bad(g, message);
    if(loading != NULL)
        ps2_func_119858(loading->start_random);
    g->w = ps2_live_world_create_consuming(g->session, elf_path);
    return g->w == NULL ? bad(g, "the world could not be made") : 0;
}

static void close_world(game_t *g) {
    ps2_live_world_release(g->w);
    ps2_campaign_session_release(g->session);
    g->w = NULL;
    g->session = NULL;
}

static int save_and_load(game_t *g) {
    ps2_live_save_info_t info = {.campaign = -1, .rms = {.rules = PS2_RULES_CURRENT}}, read;
    uint8_t *data = NULL, *again = NULL;
    size_t size, again_size;
    int same;
    if(ps2_live_save_write(g->w, &info, &data, &size) < 0)
        return bad(g, ps2_live_save_last_error());
    close_world(g);
    if(ps2_live_save_check(data, size, &read) != 0)
        return bad(g, ps2_live_save_last_error());
    if(open_world(g, &read) < 0)
        return -1;
    if(ps2_live_save_load(g->w, data, size) < 0 ||
       ps2_live_save_write(g->w, &info, &again, &again_size) < 0)
        return bad(g, ps2_live_save_last_error());
    same = again_size == size && memcmp(again, data, size) == 0;
    if(!same) {
        size_t at = 0;
        while(at < size && at < again_size && again[at] == data[at])
            ++at;
        fprintf(stderr, "saved %u and %u bytes, first different at %u\n", (unsigned)size,
                (unsigned)again_size, (unsigned)at);
    }
    free(data);
    free(again);
    return same ? 0 : bad(g, "the saved game changed when loaded");
}

/* Any object of the world that a click can reach. */
static ps2_object_t *any_object(ps2_live_world_t *w, int owner, int least_type) {
    for(int tries = 0; tries < 400; ++tries) {
        ps2_object_t *o = w->registry.objects[roll((uint32_t)w->registry.capacity)];
        if(o != NULL && o->master != NULL && o->owner != NULL && o->state <= 2 &&
           o->f1C == NULL && o->master->type >= least_type &&
           (owner < 0 || o->owner->number == owner))
            return ps2_func_1DBE50(o);
    }
    return NULL;
}

/* The terrain bears a unit and nothing else is on the tile. */
static int open_tile(const ps2_live_world_t *w, const ps2_object_master_t *m, float x, float y) {
    const ps2_scn_tile_t *t = &w->map_copy.tiles[(int)y * w->map_copy.width + (int)x];
    const float *costs = w->session->terrain_tables->costs[m->terrain_effect_id];
    if(costs == NULL || costs[t->terrain] <= 0.0f)
        return 0;
    for(int32_t i = 0; i < w->registry.capacity; ++i) {
        const ps2_object_t *o = w->registry.objects[i];
        if(o != NULL && o->master->obstruction_kind != 0 &&
           fabsf(o->x - x) < o->master->size_x + m->size_x + 0.1f &&
           fabsf(o->y - y) < o->master->size_y + m->size_y + 0.1f)
            return 0;
    }
    return 1;
}

/* The original has 4201 lists of tasks, up to four for each building, and no way
 * to go on without them. No game that people play gets near. */
static int room_left(const ps2_live_world_t *w) {
    int used = 0;
    for(int i = 0; i < PS2_OBJECT_ACTION_LIST_COUNT; ++i)
        used += w->action_lists.lists[i].kind != 0;
    return used < PS2_OBJECT_ACTION_LIST_COUNT * 3 / 5 &&
           w->registry.count < w->registry.capacity - 400;
}

/* One of every master of the player, wherever its terrain lets it be. */
static void add_some(game_t *g, int player, int count) {
    ps2_live_world_t *w = g->w;
    const ps2_object_player_t *p = &w->players[player];
    while(count-- > 0) {
        const ps2_object_master_t *m = p->master[roll((uint32_t)p->master_count)];
        const ps2_object_t *near = any_object(w, player, 70);
        /* 0, 1, 119, 127, 251 have no size, and 479 unpacks into something that
         * packs into 0: nothing makes them or places them. */
        if(m == NULL || (m->type != 70 && m->type != 80) || m->terrain_effect_id < 0 ||
           m->size_x <= 0.0f || m->id == 479)
            continue;
        for(int tries = 0; tries < 60; ++tries) {
            float x = near != NULL && tries < 40 ? near->x + (float)roll(24) - 12.0f
                                                 : (float)roll((uint32_t)w->map_copy.width);
            float y = near != NULL && tries < 40 ? near->y + (float)roll(24) - 12.0f
                                                 : (float)roll((uint32_t)w->map_copy.height);
            if(x < 4.0f || y < 4.0f || x > (float)w->map_copy.width - 4.0f ||
               y > (float)w->map_copy.height - 4.0f || !open_tile(w, m, x, y))
                continue;
            (void)ps2_live_world_spawn_unit(w, player, m->id, x, y, 0.0f, 2);
            break;
        }
    }
}

static int alike(const ps2_object_t *o, const void *context) {
    const ps2_object_t *first = context;
    return fabsf(o->x - first->x) < 12.0f && fabsf(o->y - first->y) < 12.0f &&
           (first->master->id == o->master->id || (first->id & 3) == 0);
}

static int select_some(game_t *g) {
    ps2_live_world_t *w = g->w;
    ps2_object_t *o = any_object(w, roll(12) == 0 ? -1 : 1, 10), *box[64];
    int found;
    if(o == NULL)
        return 0;
    ps2_live_world_clear_selection(w);
    switch(roll(5)) {
    case 0:
        found = 0;
        for(int i = 0; i < w->players[1].objects.count && found < 64; ++i)
            if(w->players[1].objects.items[i] != NULL && alike(w->players[1].objects.items[i], o))
                box[found++] = w->players[1].objects.items[i];
        TRY(found = ps2_live_world_select_box(w, box, found));
        return found;
    case 1:
        TRY(found = ps2_live_world_select_same_type(w, o, 0, alike, o));
        return found;
    case 2:
        for(int i = 0; i < 8; ++i) {
            ps2_object_t *other = any_object(w, 1, 70);
            if(other != NULL)
                TRY(ps2_live_world_select(w, other, i > 0));
        }
        return w->selected_count;
    default:
        TRY(ps2_live_world_select(w, o, 0));
        return 1;
    }
}

static int order_some(game_t *g) {
    ps2_live_world_t *w = g->w;
    const uint32_t owner = roll(5);
    ps2_object_t *target = any_object(w, owner == 0 ? -1 : owner == 1 ? 1 : owner == 2 ? 0 : 2,
                                      roll(3) ? 70 : 10);
    float x = (float)roll((uint32_t)w->map_copy.width * 16) / 16.0f;
    float y = (float)roll((uint32_t)w->map_copy.height * 16) / 16.0f;
    dc_live_commands_t view = {0};
    ps2_live_cmd_t list[DC_LIVE_COMMAND_PAGE_SIZE];
    int count, hit;
    int16_t waits = -1;
    if(target != NULL && roll(2)) {
        x = target->x;
        y = target->y;
    }
    if(roll(5) < 2) {
        if(roll(3) == 0)
            target = NULL;
        g->doing = "order";
        TRY(ps2_live_world_would_attack(w, target));
        TRY(ps2_live_world_order(w, target, x, y));
        return 0;
    }
    g->doing = "command";
    TRY(count = dc_live_commands_list(w, &view, list));
    if(count > 0)
        view.page = (int)roll(PS2_LIVE_PANELS);
    TRY(count = dc_live_commands_list(w, &view, list));
    if(count == 0)
        return 0;
    hit = (int)roll((uint32_t)count);
    if(list[hit].kind == PS2_LIVE_CMD_TRAIN && roll(4) == 0) {
        TRY(dc_live_commands_queue(w, &view, hit, (int)roll(11) - 5));
        return 0;
    }
    TRY(dc_live_commands_activate(w, &view, hit, &waits));
    if(view.confirm) {
        TRY(dc_live_commands_activate(w, &view, roll(4) ? 1 : 0, &waits));
    } else if(waits >= 0) {
        g->doing = "building";
        for(int tries = 0; tries < 12; ++tries) {
            const int done = ps2_live_world_place_building(w, waits, floorf(x), floorf(y));
            if(done == -1)
                return bad(g, "place_building");
            if(done > 0)
                break;
            x = fminf(fmaxf(x + (float)roll(9) - 4.0f, 0.0f), (float)w->map_copy.width - 1.0f);
            y = fminf(fmaxf(y + (float)roll(9) - 4.0f, 0.0f), (float)w->map_copy.height - 1.0f);
        }
    } else if(waits < -1) {
        g->doing = "target";
        TRY(dc_live_play_order_target(w, waits, roll(6) ? target : NULL, x, y));
    }
    return 0;
}

/* What needs no selection, or comes from a computer or from a mission. */
static int something_else(game_t *g) {
    ps2_live_world_t *w = g->w;
    const int others = (int)w->registry.player_count - 1;
    const int other = 1 + (int)roll((uint32_t)others);
    ps2_object_t *o, *target;
    int32_t last = -1, ids[40];
    float x = (float)roll((uint32_t)w->map_copy.width), y = (float)roll((uint32_t)w->map_copy.height);
    int n = 0;
    g->doing = "something else";
    switch(roll(16)) {
    case 0:
        if(other != 1)
            TRY(ps2_live_world_set_stance(w, 1, other, (int[]){0, 1, 3}[roll(3)]));
        break;
    case 1:
        TRY(ps2_live_world_tribute(w, 1, other, (int)roll(4), 100.0f, 0.2f));
        break;
    case 2:
        TRY(ps2_live_world_control_group(w, 1 + (int)roll(9), (int)roll(5)));
        break;
    case 3:
        TRY(ps2_live_world_send_signal(w, x, y));
        break;
    case 4:
        TRY(ps2_live_world_goto_building(w, (int16_t[]){109, 12, 84, 621}[roll(4)]));
        TRY(ps2_live_world_center_selection(w));
        break;
    case 5:
        if((o = ps2_live_world_next_idle_unit(w, (int)roll(2), &last)) != NULL)
            TRY(ps2_live_world_select(w, o, 0));
        break;
    case 6: /* a conversion, or a trigger */
        if((o = any_object(w, -1, 70)) != NULL)
            TRY(ps2_live_world_change_owner(w, o, (int)roll((uint32_t)others + 1)));
        break;
    case 7:
        if((o = any_object(w, -1, 70)) != NULL)
            TRY(ps2_live_world_unload_effect(w, o, x, y));
        break;
    case 8:
        if((o = any_object(w, -1, 70)) != NULL)
            TRY(ps2_live_world_destroy_object(w, o));
        break;
    case 9:
        for(int32_t i = 0; i < w->registry.capacity; ++i)
            if((o = w->registry.objects[i]) != NULL && o->f1C != NULL && o->owner == &w->players[1] &&
               roll(3) == 0) {
                TRY(ps2_live_world_unload_one(w, o->f1C, o));
                break;
            }
        break;
    case 10:
        TRY(ps2_live_world_set_allied_victory(w, 1, (int)roll(2)));
        break;
    default: /* what a computer orders */
        if(other == 1 || (o = any_object(w, other, 70)) == NULL)
            break;
        for(int i = 0; i < w->players[other].objects.count && n < 40; ++i) {
            const ps2_object_t *u = w->players[other].objects.items[i];
            if(u != NULL && u->state == 2 && u->f1C == NULL && u->master->type >= 70 &&
               ps2_live_world_is_mobile(u) && hypotf(u->x - o->x, u->y - o->y) < 10.0f)
                ids[n++] = u->id;
        }
        target = roll(3) ? any_object(w, roll(3) ? 1 : -1, 70) : NULL;
        if(n > 0)
            TRY(ps2_live_world_order_units(w, target, target ? target->x : x,
                                           target ? target->y : y, ids, n));
        break;
    }
    return 0;
}

static int look(game_t *g, const char *data) {
    static uint16_t frame[W * H];
    const ps2_object_t *o = any_object(g->w, -1, 10);
    g->doing = "picture";
    if(o != NULL && dc_live_play_render_host(g->w, data, o->x, o->y, frame, W, H, W) < 0)
        return bad(g, dc_live_play_last_render_error());
    return 0;
}

static void setup(game_t *g) {
    static const int sizes[] = {72, 96, 120};
    g->mission = g->seed % 3 == 2 ? g->seed / 3 % MISSIONS : -1;
    for(g->campaign = 0, g->number = g->mission; g->mission >= 0; ++g->campaign) {
        ps2_campaign_info_t info;
        assert(ps2_func_188C20(&info, g->campaign) == 1);
        if(g->number < (int)info.count)
            break;
        g->number -= (int)info.count;
    }
    g->map = (ps2_rms_config_t){
        .map_index = (int)roll((uint32_t)ps2_rms_map_count()), .map_size = sizes[roll(3)],
        .player_count = 2 + (int)roll(3), .player_civ = 1 + g->seed % 13,
        .ai_civ = 1 + (int)roll(13), .ai_civ_extra = {1 + (int)roll(13), 1 + (int)roll(13)},
        .game_mode = (int)roll(3), .difficulty = (int)roll(5), .resources = (int)roll(4),
        .population = 75, .starting_age = (int)roll(6) + (roll(2) ? 1 : 0),
        .reveal_map = (int)roll(3), .victory = 1, .all_techs = (int)roll(2),
        .rules = PS2_RULES_CURRENT, .seed = (uint32_t)g->seed};
    if(g->map.starting_age == 1)
        g->map.starting_age = 0;
}

static int play(int seed, int turns, const char *data) {
    game_t game = {.seed = seed, .doing = "start"}, *g = &game;
    int n;
    dice = (uint32_t)seed * 2654435761u + 1u;
    setup(g);
    if(open_world(g, NULL) < 0)
        return -1;
    n = (int)g->w->registry.player_count;
    ticks(g->w, 1);
    for(g->turn = 0; g->turn < turns && g->w->outcome == 0; ++g->turn) {
        ps2_live_world_t *w = g->w;
        if(g->turn % 20 == 0)
            for(int p = 1; p < n; ++p) {
                for(int r = 0; r < 4; ++r)
                    w->players[p].resources[r] = 9000.0f;
                g->doing = "new units";
                if(room_left(w))
                    add_some(g, p, g->turn == 0 && p == 1 ? 160 : 40);
            }
        for(uint32_t k = 1 + roll(4); k > 0; --k) {
            g->doing = "selection";
            if(select_some(g) < 0 || order_some(g) < 0)
                return -1;
        }
        if(something_else(g) < 0)
            return -1;
        g->doing = "tick";
        for(uint32_t k = roll(40), dt = (uint32_t[]){33, 50, 100, 300}[roll(4)]; k > 0; --k) {
            TRY(ps2_live_world_update_gather_flag(w));
            TRY(ps2_live_world_tick(w, dt));
            for(int32_t i = k % 7; i < w->registry.capacity; i += 7) {
                const ps2_object_t *o = w->registry.objects[i];
                const ps2_action_state_t *a = o != NULL && o->fCC != NULL ? ps2_func_139860(o->fCC)
                                                                          : NULL;
                if(a != NULL)
                    ++kinds[a->kind & 0xFF];
            }
        }
        g->doing = "saved game";
        if(w->outcome == 0 && g->turn % 25 == 13 && save_and_load(g) < 0)
            return -1;
        if(g->turn % 10 == 4 && look(g, data) < 0)
            return -1;
    }
    printf("chaos %d: %s %d, %d players, %d turns, %u ms, %d objects, outcome %d\n", seed,
           g->mission >= 0 ? "mission" : ps2_rms_map_name(g->map.map_index), g->mission, n - 1,
           g->turn, g->w->world_time_ms, (int)g->w->registry.count, g->w->outcome);
    close_world(g);
    return 0;
}

int main(int argc, char **argv) {
    FILE *archive = open_game(argc, argv);
    const int first = argc > 3 ? atoi(argv[3]) : 0, count = argc > 4 ? atoi(argv[4]) : 6;
    const int turns = argc > 5 ? atoi(argv[5]) : 120;
    for(int seed = first; seed < first + count; ++seed)
        if(play(seed, turns, argv[1]) < 0)
            return 1;
    printf("actions:");
    for(int i = 0; i < 256; ++i)
        if(kinds[i] != 0)
            printf(" %X", (unsigned)i);
    puts("");
    ps2_los_tables_release(los_tables);
    fclose(archive);
    puts("live chaos tests passed");
    return 0;
}
