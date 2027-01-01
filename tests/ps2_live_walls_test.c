/* Walls drawn by the player from one tile to another, the gates that turn with
 * them and replace them, and the picture of a building before it is placed. */
#include "ps2_live_test_game.h"
#include "dc_live_play.h"

enum { PALISADE = 72, STONE = 117, GATE = 0x1E7, W = 640, H = 448 };

static ps2_object_t *at_tile(ps2_live_world_t *w, int x, int y, int class) {
    ps2_object_t *o = NULL;
    assert(ps2_func_1D1100(w->map_objects, x, y, class, &o) >= 0);
    return o;
}

static int pieces(const ps2_live_world_t *w, int class) {
    int n = 0;
    for(int i = 0; i < w->players[1].objects.count; ++i) {
        const ps2_object_t *o = w->players[1].objects.items[i];
        n += o != NULL && o->master != NULL && o->state <= 2 && o->master->unit_class == class && o->f130 == NULL;
    }
    return n;
}

static void check_line(void) {
    static const int lines[][4] = {{5, 5, 5, 5}, {5, 5, 9, 5}, {5, 9, 5, 4}, {5, 5, 9, 9}, {9, 5, 5, 9},
                                   {5, 5, 11, 7}, {5, 5, 3, 12}};
    static const char *const shapes[] = {"2", "20002", "211112", "23332", "24442", "200000212", "2111111202"};
    for(size_t i = 0; i < sizeof lines / sizeof *lines; ++i) {
        const int *l = lines[i];
        int x, y, shape, n = 0;
        char drawn[64];
        for(; ps2_live_world_wall_line(l[0], l[1], l[2], l[3], n, &x, &y, &shape); ++n) {
            assert(n > 0 || (x == l[0] && y == l[1]));
            drawn[n] = (char)('0' + shape);
        }
        drawn[n] = 0;
        ps2_live_world_wall_line(l[0], l[1], l[2], l[3], n - 1, &x, &y, &shape);
        assert(x == l[2] && y == l[3]);
        if(strcmp(drawn, shapes[i]) != 0) {
            fprintf(stderr, "line %d: %s, not %s\n", (int)i, drawn, shapes[i]);
            assert(0);
        }
    }
}

static void enable(ps2_live_world_t *w, int id) {
    ((ps2_object_master_t *)(uintptr_t)w->players[1].master[id])->f42 = 1;
}

static ps2_live_world_t *game(ps2_campaign_session_t **session, int at[2], ps2_object_t *men[3]) {
    float from[2] = {0};
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, session, NULL);
    ticks(w, 20);
    for(int y = 16; y < w->map_copy.height - 16 && from[0] == 0.0f; ++y)
        for(int x = 16; x < w->map_copy.width - 16 && from[0] == 0.0f; ++x)
            if(clear_area(w, (float)x + 0.5f, (float)y + 0.5f, 10)) {
                from[0] = (float)x - 6.5f;
                from[1] = (float)y - 0.5f;
            }
    assert(from[0] != 0.0f);
    for(int i = 0; i < w->map_copy.width * w->map_copy.height; ++i)
        w->visibility_tiles[i] |= w->players[1].fog_explored_mask;
    at[0] = (int)from[0];
    at[1] = (int)from[1];
    for(int i = 0; i < 4; ++i)
        w->players[1].resources[i] = 5000.0f;
    enable(w, PALISADE);
    enable(w, STONE);
    enable(w, GATE);
    for(int i = 0; i < 3; ++i) {
        men[i] = ps2_live_world_spawn_unit(w, 1, VILLAGER, from[0] + 3.0f + (float)i, from[1] + 5.0f, 0.0f, 2);
        assert(men[i] != NULL);
    }
    return w;
}

/* Places a wall and says how many pieces it took. */
static int wall(ps2_live_world_t *w, int id, int x0, int y0, int x1, int y1) {
    const int n = ps2_live_world_build_walls(w, (int16_t)id, x0, y0, x1, y1);
    printf("wall %d from %d,%d to %d,%d: %d pieces\n", id, x0, y0, x1, y1, n);
    return n;
}

/* Whoever has nothing to do goes to a piece that is not up yet. */
static void keep_building(ps2_live_world_t *w, ps2_object_t **men, const int at[2], int n) {
    for(int m = 0; m < 3; ++m)
        if(men[m]->fCC->head == NULL || men[m]->fCC->head->action->target == NULL)
            for(int i = 0; i < n; ++i) {
                ps2_object_t *piece = at_tile(w, at[0] + i, at[1], 0x1B);
                if(piece->state != 0)
                    continue;
                choose(w, men + m, 1);
                assert(ps2_live_world_order(w, piece, piece->x, piece->y) > 0);
                break;
            }
    choose(w, men, 3);
}

static void check_build(void) {
    ps2_campaign_session_t *session;
    ps2_object_t *men[3], *foe;
    int at[2], before, t, done;
    float wood;
    ps2_live_world_t *w = game(&session, at, men);
    before = pieces(w, 0x1B);
    assert(wall(w, PALISADE, at[0], at[1], at[0] + 8, at[1]) == 0); /* nobody chosen */
    choose(w, men, 3);
    wood = w->players[1].resources[1];
    assert(wall(w, PALISADE, at[0], at[1], at[0] + 8, at[1]) == 9);
    assert(pieces(w, 0x1B) == before + 9);
    printf("nine pieces cost %.0f of wood\n", wood - w->players[1].resources[1]);
    assert(wood - w->players[1].resources[1] == 9.0f * (float)w->players[1].master[PALISADE]->costs[0].amount);
    for(int i = 0; i < 9; ++i)
        assert(at_tile(w, at[0] + i, at[1], 0x1B) != NULL);
    /* One builder at each end and the third between them. */
    assert(men[0]->fCC->head->action->target == at_tile(w, at[0], at[1], 0x1B));
    assert(men[1]->fCC->head->action->target == at_tile(w, at[0] + 8, at[1], 0x1B));
    assert(men[2]->fCC->head->action->target == at_tile(w, at[0] + 4, at[1], 0x1B));
    for(t = 0, done = 0; t < 6000 && done < 9; ++t) {
        ticks(w, 1);
        keep_building(w, men, at, 9);
        for(done = 0; done < 9 && at_tile(w, at[0] + done, at[1], 0x1B)->state == 2;)
            ++done;
    }
    printf("three men build it in %d ticks\n", t);
    assert(done == 9);
    /* A second one that ends two tiles short of it joins it. */
    assert(wall(w, PALISADE, at[0] + 4, at[1] - 6, at[0] + 4, at[1] - 3) == 6);
    assert(at_tile(w, at[0] + 4, at[1] - 1, 0x1B) != NULL && at_tile(w, at[0] + 4, at[1] - 2, 0x1B) != NULL);
    /* What cannot be paid is not placed. */
    w->players[1].resources[1] = 2.0f * (float)w->players[1].master[PALISADE]->costs[0].amount + 1.0f;
    assert(wall(w, PALISADE, at[0], at[1] + 8, at[0] + 5, at[1] + 8) == 2);
    /* A soldier in the way leaves a hole. */
    w->players[1].resources[1] = 5000.0f;
    foe = ps2_live_world_spawn_unit(w, 1, MILITIA, (float)at[0] + 12.5f, (float)at[1] + 8.5f, 0.0f, 2);
    assert(foe != NULL);
    assert(wall(w, PALISADE, at[0] + 10, at[1] + 8, at[0] + 14, at[1] + 8) == 4);
    assert(at_tile(w, at[0] + 12, at[1] + 8, 0x1B) == NULL);
    stop(w, session);
}

static void check_gates(void) {
    ps2_campaign_session_t *session;
    ps2_object_t *men[3];
    int at[2], walls, gate;
    ps2_live_world_t *w = game(&session, at, men);
    choose(w, men, 3);
    assert(ps2_live_world_gate_facing(w, GATE, (float)at[0] + 20.0f, (float)at[1] + 8.0f) == GATE);
    assert(wall(w, STONE, at[0], at[1], at[0] + 8, at[1]) == 9);
    assert(wall(w, STONE, at[0] + 12, at[1] - 4, at[0] + 12, at[1] + 4) == 9);
    walls = pieces(w, 0x1B);
    for(int i = 0; i < 9; ++i) { /* 26E560 */
        assert(at_tile(w, at[0] + i, at[1], 0x1B)->heading == (i == 0 || i == 8 ? 2 : 0));
        assert(at_tile(w, at[0] + 12, at[1] - 4 + i, 0x1B)->heading == (i == 0 || i == 8 ? 2 : 1));
    }
    assert(ps2_live_world_gate_facing(w, 0x1EA, (float)at[0] + 4.5f, (float)at[1] + 0.5f) == 0x1E7);
    assert(ps2_live_world_gate_facing(w, 0x1E7, (float)at[0] + 12.5f, (float)at[1] + 0.5f) == 0x1EA);
    gate = ps2_live_world_place_building(w, 0x1E7, (float)at[0] + 4.0f, (float)at[1] + 0.5f);
    printf("gate %d, %d walls left of %d\n", gate, pieces(w, 0x1B), walls);
    assert(gate > 0 && pieces(w, 0x1B) < walls);
    stop(w, session);
}

/* The button goes down on a tile, moves and comes up on another. */
static void check_pointer(const char *data) {
    static uint16_t plain[W * H], picture[W * H];
    ps2_campaign_session_t *session;
    ps2_object_t *men[3];
    dc_live_wall_t wall = {0};
    int16_t master = PALISADE;
    int at[2], x[2], y[2], n = 0, changed = 0;
    ps2_live_world_t *w = game(&session, at, men);
    const float cam_x = (float)at[0] + 3.0f, cam_y = (float)at[1];
    choose(w, men, 3);
    for(int py = 44; py < 300 && n < 2; py += 4)
        for(int px = 4; px < W && n < 2; px += 4) {
            dc_live_build_preview_t p;
            assert(dc_live_play_build_preview(w, PALISADE, cam_x, cam_y, px, py, &p) == 1);
            if((int)p.world_x == at[0] + 4 * n && (int)p.world_y == at[1]) {
                x[n] = px;
                y[n++] = py;
                py = 40;
                break;
            }
        }
    assert(n == 2);
    assert(dc_live_play_wall_input(w, &wall, &master, cam_x, cam_y, x[0], y[0], 0, 0, 0) == 0);
    assert(dc_live_play_wall_input(w, &wall, &master, cam_x, cam_y, x[0], y[0], 1, 1, 0) == 1 && wall.active);
    assert(dc_live_play_wall_input(w, &wall, &master, cam_x, cam_y, x[1], y[1], 0, 1, 0) == 1);
    assert(pieces(w, 0x1B) == 0 && wall.x0 == at[0] && wall.x1 == at[0] + 4);
    assert(dc_live_play_wall_input(w, &wall, &master, cam_x, cam_y, x[1], y[1], 0, 0, 0) == 1);
    assert(!wall.active && master == -1 && pieces(w, 0x1B) == 5);
    master = HOUSE;
    assert(dc_live_play_wall_input(w, &wall, &master, cam_x, cam_y, x[1], y[1], 1, 1, 0) == 0 && master == HOUSE);
    /* The house is seen, darkened, where it would go. */
    assert(dc_live_play_render_build_host(w, data, cam_x, cam_y, plain, W, H, W, -1, 320, 120) >= 0);
    assert(dc_live_play_render_build_host(w, data, cam_x, cam_y, picture, W, H, W, HOUSE, 320, 120) >= 0);
    for(int i = 0; i < W * H; ++i)
        changed += plain[i] != picture[i];
    printf("the house changes %d pixels\n", changed);
    assert(changed > 2500);
    if(getenv("AOE_DUMP") != NULL) {
        FILE *f = fopen(getenv("AOE_DUMP"), "wb");
        assert(dc_live_play_render_build_host(w, data, cam_x, cam_y, picture, W, H, W, GATE, x[0], y[0]) >= 0);
        fprintf(f, "P6 %d %d 255\n", W, H);
        for(int i = 0; i < W * H; ++i) {
            const uint16_t p = picture[i];
            fputc((p >> 11) << 3, f), fputc((p >> 5 & 63) << 2, f), fputc((p & 31) << 3, f);
        }
        fclose(f);
    }
    stop(w, session);
}

int main(int argc, char **argv) {
    FILE *archive = open_game(argc, argv);
    check_line();
    check_build();
    check_gates();
    check_pointer(argv[1]);
    ps2_los_tables_release(los_tables);
    fclose(archive);
    puts("live walls tests passed");
    return 0;
}
