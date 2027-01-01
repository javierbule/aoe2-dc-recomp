/* How the sprites are drawn (31E110): the outline of who is behind a building,
 * the fog, the picture of a building to place and the number of a group. */
#include "ps2_live_test_game.h"
#include "dc_live_play.h"

enum { W = 640, H = 448, BARRACKS = 12, TOWN_CENTRE = 109, CLIFF = 270 };

static const char *data;
static uint16_t before[W * H], after[W * H];

static void dump(const char *name, const uint16_t *picture) {
    char path[512];
    FILE *f;
    if(getenv("AOE_DUMP") == NULL)
        return;
    snprintf(path, sizeof path, "%s/%s.ppm", getenv("AOE_DUMP"), name);
    f = fopen(path, "wb");
    assert(f != NULL);
    fprintf(f, "P6 %d %d 255\n", W, H);
    for(int i = 0; i < W * H; ++i) {
        const uint16_t p = picture[i];
        fputc((p >> 11) << 3, f), fputc((p >> 5 & 63) << 2, f), fputc((p & 31) << 3, f);
    }
    fclose(f);
}

static void draw(const ps2_live_world_t *w, float x, float y, uint16_t *out) {
    assert(dc_live_play_render_host(w, data, x, y, out, W, H, W) >= 0);
}

static ps2_live_world_t *field(ps2_campaign_session_t **session, float at[2]) {
    ps2_live_world_t *w = start(77, PS2_RULES_CURRENT, session, NULL);
    ticks(w, 20);
    at[0] = 0.0f;
    for(int y = 16; y < w->map_copy.height - 16 && at[0] == 0.0f; ++y)
        for(int x = 16; x < w->map_copy.width - 16 && at[0] == 0.0f; ++x)
            if(clear_area(w, (float)x + 0.5f, (float)y + 0.5f, 10)) {
                at[0] = (float)x + 0.5f;
                at[1] = (float)y + 0.5f;
            }
    assert(at[0] != 0.0f);
    for(int i = 0; i < w->map_copy.width * w->map_copy.height; ++i)
        w->visibility_tiles[i] |= w->players[1].fog_explored_mask;
    return w;
}

/* Player 1 sees the whole map, until its next turn. */
static void show_map(ps2_live_world_t *w) {
    for(int i = 0; i < w->map_copy.width * w->map_copy.height; ++i)
        w->visibility_tiles[i] |= w->players[1].fog_visible_mask;
}

/* Pixels of a color that are not of the unit itself, seen without the building:
 * its clothes can have the same one. */
static int outlined(const uint16_t *picture, const uint16_t *alone, uint16_t color) {
    int n = 0;
    for(int y = 48; y < 330; ++y)
        for(int x = 0; x < W; ++x)
            n += picture[y * W + x] == color && before[y * W + x] != color && alone[y * W + x] != color;
    return n;
}

static void check_outline(void) {
    /* The colours that a militia of each player has behind a town centre. */
    static const uint16_t colors[3] = {0, 0x001F, 0xF800};
    static uint16_t alone[W * H];
    for(int front = 0; front < 2; ++front) {
        const float side = front ? 3.0f : -2.7f; /* x + y the same: straight below or above it */
        ps2_campaign_session_t *session;
        float at[2];
        ps2_live_world_t *w = field(&session, at);
        assert(ps2_live_world_spawn_unit(w, 1, TOWN_CENTRE, at[0], at[1], 0.0f, 2) != NULL);
        draw(w, at[0], at[1], before);
        stop(w, session);
        w = field(&session, at);
        for(int p = 1 + front; p <= 2; ++p) {
            const float along = front ? 0.0f : (float)p * 0.4f;
            assert(ps2_live_world_spawn_unit(w, p, MILITIA, at[0] - side + along, at[1] + side + along, 0.0f, 2) !=
                   NULL);
        }
        show_map(w);
        draw(w, at[0], at[1], alone);
        dump(front ? "alone-in-front" : "alone", alone);
        assert(ps2_live_world_spawn_unit(w, 1, TOWN_CENTRE, at[0], at[1], 0.0f, 2) != NULL);
        draw(w, at[0], at[1], after); /* no time goes by: they look the same */
        stop(w, session);
        dump(front ? "in-front" : "outline", after);
        for(int p = 1; p <= 2; ++p) {
            const int n = outlined(after, alone, colors[p]);
            printf("player %d %s: %d outline pixels\n", p, front ? "in front" : "behind", n);
            assert(front ? n == 0 : n > 12);
        }
    }
}

static void check_site(void) {
    ps2_campaign_session_t *session;
    float at[2];
    long red[2] = {0, 0}, blue[2] = {0, 0};
    ps2_live_world_t *w = field(&session, at);
    for(int i = 0; i < 4; ++i)
        w->players[1].resources[i] = 5000.0f;
    at[0] = 0.0f; /* flat enough: elsewhere it is refused */
    for(int y = 16; y < w->map_copy.height - 16 && at[0] == 0.0f; ++y)
        for(int x = 16; x < w->map_copy.width - 16 && at[0] == 0.0f; ++x)
            if(ps2_live_world_site_clear(w, BARRACKS, (float)x + 0.5f, (float)y + 0.5f) == 1) {
                at[0] = (float)x + 0.5f;
                at[1] = (float)y + 0.5f;
            }
    assert(at[0] != 0.0f);
    int px = 0, py = 0;
    for(int y = 60; y < 300 && px == 0; y += 4)
        for(int x = 200; x < 440 && px == 0; x += 4) {
            dc_live_build_preview_t p;
            assert(dc_live_play_build_preview(w, BARRACKS, at[0], at[1], x, y, &p) >= 0);
            if(p.world_x == at[0] && p.world_y == at[1])
                px = x, py = y;
        }
    assert(px != 0);
    for(int taken = 0; taken < 2; ++taken) {
        if(taken)
            assert(ps2_live_world_spawn_unit(w, 1, HOUSE, at[0], at[1], 0.0f, 2) != NULL);
        assert(dc_live_play_render_build_host(w, data, at[0], at[1], before, W, H, W, -1, 320, 190) >= 0);
        assert(dc_live_play_render_build_host(w, data, at[0], at[1], after, W, H, W, BARRACKS, px, py) >= 0);
        dump(taken ? "site-taken" : "site-free", after);
        for(int i = 0; i < W * H; ++i)
            if(before[i] != after[i]) {
                red[taken] += after[i] >> 11;
                blue[taken] += after[i] & 31;
            }
        printf("site %s: red %ld blue %ld\n", taken ? "taken" : "free", red[taken], blue[taken]);
    }
    assert(red[1] * blue[0] > red[0] * blue[1] * 3 / 2); /* red only where it does not fit */
    stop(w, session);
}

static void check_digit(void) {
    ps2_campaign_session_t *session;
    float at[2];
    int changed = 0;
    ps2_live_world_t *w = field(&session, at);
    ps2_object_t *man = ps2_live_world_spawn_unit(w, 1, SCOUT, at[0], at[1], 0.0f, 2);
    assert(man != NULL);
    choose(w, &man, 1);
    draw(w, at[0], at[1], before);
    assert(ps2_live_world_control_group(w, 3, PS2_LIVE_GROUP_CREATE) >= 0 && man->f37 == 3);
    draw(w, at[0], at[1], after);
    dump("digit", after);
    for(int y = 48; y < 330; ++y)
        for(int x = 0; x < W; ++x)
            changed += before[y * W + x] != after[y * W + x];
    printf("the number takes %d pixels\n", changed);
    assert(changed > 20 && changed <= 12 * 13);
    stop(w, session);
}

/* What is right of a column in sight (0), in the fog (1) or not seen yet (2). */
static void see(ps2_live_world_t *w, int column, int how) {
    const ps2_object_player_t *pl = &w->players[1];
    for(int y = 0; y < w->map_copy.height; ++y)
        for(int x = 0; x < w->map_copy.width; ++x) {
            uint32_t *v = &w->visibility_tiles[y * w->map_copy.width + x];
            *v |= pl->fog_visible_mask | pl->fog_explored_mask;
            if(how > 0 && x > column)
                *v &= ~(pl->fog_visible_mask | (how == 2 ? pl->fog_explored_mask : 0));
        }
}

/* A cliff on the edge of the fog and of the unknown is cut by the tiles. */
static void check_ground(void) {
    static uint16_t empty[3][W * H], cliff[3][W * H];
    static const char *const names[] = {"cliff-seen", "cliff-fog", "cliff-edge"};
    ps2_campaign_session_t *session;
    float at[2];
    int drawn[3] = {0}, same = 0, dimmed = 0, beyond = 0;
    ps2_live_world_t *w = field(&session, at);
    for(int i = 0; i < w->map_copy.width * w->map_copy.height; ++i)
        w->map_copy.tiles[i].elevation = w->map_copy.tiles[i].f04 = 0;
    ps2_scn_map_rebuild_geometry(&w->map_copy);
    for(int k = 0; k < 3; ++k) {
        see(w, (int)at[0], k);
        draw(w, at[0], at[1], empty[k]);
    }
    assert(ps2_live_world_spawn_unit(w, 0, CLIFF, at[0], at[1], 0.0f, 2) != NULL);
    for(int k = 0; k < 3; ++k) {
        see(w, (int)at[0], k);
        draw(w, at[0], at[1], cliff[k]);
        dump(names[k], cliff[k]);
    }
    for(int i = 48 * W; i < 300 * W; ++i) {
        for(int k = 0; k < 3; ++k)
            drawn[k] += cliff[k][i] != empty[k][i];
        beyond += empty[2][i] == 0 && cliff[2][i] != 0;
        if(cliff[0][i] != empty[0][i]) {
            same += cliff[1][i] == cliff[0][i];
            dimmed += cliff[1][i] == (uint16_t)((cliff[0][i] & 0xF7DEu) >> 1);
        }
    }
    printf("cliff: %d pixels, %d and %d in the fog, %d by the unknown and %d in it\n", drawn[0], same, dimmed, drawn[2],
           beyond);
    assert(drawn[0] > 2000 && same > drawn[0] / 3 && dimmed > drawn[0] / 5);
    assert(beyond < 150); /* the dark strip that the last tile seen has on its edge */
    assert(drawn[2] > drawn[0] / 3 && drawn[2] < drawn[0] * 4 / 5);
    stop(w, session);
}

/* Drawing, with a building to place too, leaves the game as it was. */
static void check_untouched(void) {
    uint8_t *saved[2];
    size_t size[2];
    for(int drawn = 0; drawn < 2; ++drawn) {
        ps2_campaign_session_t *session;
        ps2_live_world_t *w = start(78, PS2_RULES_CURRENT, &session, NULL);
        for(int i = 0; i < 40; ++i) {
            const ps2_object_t *o = w->players[1].objects.items[0];
            ticks(w, 150);
            if(drawn && o != NULL)
                assert(dc_live_play_render_build_host(w, data, o->x, o->y, after, W, H, W, i % 2 ? BARRACKS : 0x1E7,
                                                      320, 172) >= 0);
        }
        write_save(w, &saved[drawn], &size[drawn]);
        stop(w, session);
    }
    assert(size[0] == size[1] && memcmp(saved[0], saved[1], size[0]) == 0);
    printf("five minutes, drawn or not: the same %lu bytes\n", (unsigned long)size[0]);
    free(saved[0]);
    free(saved[1]);
}

/* 3088A0 and 1A4960: the marks of the minimap. */
static void check_minimap(void) {
    static const struct { int player, id, state; const char *mark; } things[6] = {
        {2, MILITIA, 2, "......ooo..ooo..ooo......"}, {2, HOUSE, 2, "......ooo..ooo..ooo......"},
        {2, 0x114, 2, "wwwwwwooowwooowwooowwwwww"}, {2, HOUSE, 0, "........................."},
        {1, HOUSE, 0, "......ooo..ooo..ooo......"}, {1, MILITIA, 2, "......ooo..ooo..ooo......"}};
    ps2_campaign_session_t *session;
    float at[2];
    ps2_live_world_t *w = field(&session, at);
    ps2_object_t *own = NULL;
    int spot[6][2], placed = 0;
    for(int i = 0; i < w->map_copy.width * w->map_copy.height; ++i)
        w->visibility_tiles[i] |= w->players[1].fog_visible_mask | w->players[1].fog_explored_mask;
    draw(w, at[0], at[1], before);
    for(int y = 8; y < w->map_copy.height - 8 && placed < 6; y += 9)
        for(int x = 8; x < w->map_copy.width - 8 && placed < 6; x += 9) {
            int px, py;
            assert(dc_live_play_native_minimap_project(&w->map_copy, (float)x, (float)y, &px, &py) == 0);
            if(!clear_area(w, (float)x + 0.5f, (float)y + 0.5f, 5))
                continue;
            own = ps2_live_world_spawn_unit(w, things[placed].player, (int16_t)things[placed].id, (float)x + 0.5f,
                                            (float)y + 0.5f, 0.0f, things[placed].state);
            assert(own != NULL);
            spot[placed][0] = px;
            spot[placed++][1] = py;
        }
    assert(placed == 6);
    for(int blink = 0; blink < 3; ++blink) {
        uint16_t color = 0;
        if(blink > 0)
            assert(ps2_func_26AD30(own, 0x10, 1) >= 0); /* under attack */
        w->panel_time_ms = 0x14Cu * (uint32_t)(10 + blink);
        draw(w, at[0], at[1], after);
        dump(blink == 0 ? "minimap" : blink == 1 ? "minimap-own" : "minimap-white", after);
        for(int k = 0; k < 6; ++k) {
            char seen[26] = "";
            color = after[spot[k][1] * W + spot[k][0]];
            for(int i = 0; i < 25; ++i) {
                const int j = (spot[k][1] + i / 5 - 2) * W + spot[k][0] + i % 5 - 2;
                seen[i] = after[j] == before[j] ? '.' : after[j] == color ? 'o' : 'w';
            }
            if(blink == 0)
                printf("minimap %d of player %d: %s\n", things[k].id, things[k].player, seen);
            assert(strcmp(seen, things[k].mark) == 0);
        }
        /* The last one is ours: its colour, its colour again and white. */
        assert((color == 0xFFFF) == (blink == 2));
    }
    stop(w, session);
}

/* 1A4C00: a frame of straight sides around the camera, cut by the diamond. */
static void check_view_frame(void) {
    ps2_campaign_session_t *session;
    float at[2];
    ps2_live_world_t *w = field(&session, at);
    const float middle = (float)w->map_copy.width / 2.0f + 0.5f;
    int px, py, left = W, right = 0, top = H, bottom = 0, all = 0, edge = 0;
    memset(w->visibility_tiles, 0,
           (size_t)(w->map_copy.width * w->map_copy.height) * sizeof *w->visibility_tiles);
    assert(dc_live_play_native_minimap_project(&w->map_copy, middle, middle, &px, &py) == 0);
    draw(w, middle, middle, before);
    draw(w, 1.0f, middle, after);
    dump("frame", before);
    dump("frame-edge", after);
    for(int y = 0x13E; y < 0x13E + 99; ++y)
        for(int x = 0x19B; x < 0x19B + 0xC5; ++x) {
            const int there = before[y * W + x] == 0xFFFF;
            const int other = after[y * W + x] == 0xFFFF;
            if(there == other) /* relics are white too */
                continue;
            if(other) {
                ++edge;
                continue;
            }
            ++all;
            left = x < left ? x : left;
            right = x > right ? x : right;
            top = y < top ? y : top;
            bottom = y > bottom ? y : bottom;
        }
    printf("frame of the view: %d..%d, %d..%d around %d,%d, %d pixels; %d at the edge\n",
           left, right, top, bottom, px, py, all, edge);
    assert(left < px && px < right && top < py && py < bottom);
    assert(all == 2 * (right - left + 1) + 2 * (bottom - top - 1));
    assert(edge > 0 && edge < all);
    stop(w, session);
}

/* 322910, 32D400 and 32DA90: the pointer does not have to be exactly on it. */
static void check_near(void) {
    ps2_campaign_session_t *session;
    float at[2];
    ps2_live_world_t *w = field(&session, at);
    ps2_object_t *own, *enemy, *got = NULL, *exact = NULL;
    int px = 0, py = 0, reach = 0;
    war(w);
    own = ps2_live_world_spawn_unit(w, 1, MILITIA, at[0] - 4.0f, at[1] - 4.0f, 0.0f, 2);
    enemy = ps2_live_world_spawn_unit(w, 2, MILITIA, at[0], at[1], 0.0f, 2);
    assert(own != NULL && enemy != NULL);
    ticks(w, 2);
    show_map(w); /* it is farther than the militia sees */
    for(int y = 120; y < 260 && px == 0; y += 2)
        for(int x = 260; x < 380 && px == 0; x += 2) {
            assert(dc_live_play_pick_object_host(w, data, at[0], at[1], x, y, &exact) >= 0);
            if(exact == enemy)
                px = x, py = y;
        }
    assert(px != 0);
    for(int away = 0; away < 80; away += 2) {
        assert(dc_live_play_pick_unit_host(w, data, at[0], at[1], px + away, py, NULL, &got) >= 0);
        if(got != enemy)
            break;
        reach = away;
        assert(dc_live_play_pick_object_host(w, data, at[0], at[1], px + away, py, &exact) >= 0);
    }
    printf("the pointer reaches a militia from %d pixels away\n", reach);
    assert(reach >= 16 && reach < 70 && exact == NULL);
    /* Who can fight has it as a target; with nobody chosen there is none. */
    assert(dc_live_play_pick_order_host(w, data, at[0], at[1], px + reach, py, &got) >= 0 && got == NULL);
    choose(w, &own, 1);
    assert(dc_live_play_pick_order_host(w, data, at[0], at[1], px + reach, py, &got) == 1 && got == enemy);
    assert(ps2_live_world_acting_units(w, enemy, -1, 1) == 1 && ps2_live_world_acting_units(w, own, -1, 0) == 0);
    stop(w, session);
}

static int in_sight(const ps2_live_world_t *w, const ps2_object_t *o) {
    return (w->visibility_tiles[(int)o->y * w->map_copy.width + (int)o->x] & w->players[1].fog_visible_mask) != 0;
}

/* 30DD40: docks and markets can be chosen through the fog, the rest cannot. */
static void check_fog(void) {
    static const int16_t kinds[2] = {HOUSE, 0x54};
    for(int k = 0; k < 2; ++k)
        for(int fog = 0; fog < 2; ++fog) {
            ps2_campaign_session_t *session;
            float at[2];
            ps2_live_world_t *w = field(&session, at);
            ps2_object_t *building, *scout, *got = NULL;
            int found = 0;
            building = ps2_live_world_spawn_unit(w, 2, kinds[k], at[0], at[1], 0.0f, 2);
            scout = ps2_live_world_spawn_unit(w, 1, SCOUT, at[0] + 3.0f, at[1] + 3.0f, 0.0f, 2);
            assert(building != NULL && scout != NULL);
            ticks(w, 4);
            if(fog) { /* it stays remembered when nobody sees it */
                assert(ps2_live_world_destroy_object(w, scout) >= 0);
                for(int i = 0; i < 100 && in_sight(w, building); ++i)
                    ticks(w, 10);
            }
            assert(in_sight(w, building) == !fog);
            for(int y = 120; y < 300 && !found; y += 8)
                for(int x = 240; x < 400 && !found; x += 8) {
                    assert(dc_live_play_pick_unit_host(w, data, at[0], at[1], x, y, NULL, &got) >= 0);
                    found = got == building;
                }
            printf("building %d %s the fog: %s\n", kinds[k], fog ? "in" : "out of", found ? "chosen" : "not chosen");
            assert(found == (!fog || kinds[k] == 0x54));
            stop(w, session);
        }
}

static int level_of(const ps2_live_world_t *w, const float at[2], int x, int y, const ps2_object_t *o) {
    ps2_object_t *near[64];
    int levels[64];
    const int count = dc_live_play_near_host(w, data, at[0], at[1], x, y, near, levels);
    assert(count >= 0);
    for(int i = 0; i < count; ++i)
        if(near[i] == o)
            return levels[i];
    return 0;
}

/* 25E120: along each row, on the drawing, in its holes and outline, beside it. */
static void check_levels(void) {
    ps2_campaign_session_t *session;
    float at[2];
    ps2_live_world_t *w = field(&session, at);
    ps2_object_t *man = ps2_live_world_spawn_unit(w, 1, MILITIA, at[0], at[1], 0.0f, 2);
    int edges = 0, holes = 0, level[128];
    assert(man != NULL);
    ticks(w, 2);
    for(int y = 130; y < 220; y += 2) {
        int first = -1, last = -1;
        for(int x = 0; x < 128; ++x) {
            ps2_object_t *exact = NULL;
            level[x] = level_of(w, at, 256 + x, y, man);
            assert(dc_live_play_pick_object_host(w, data, at[0], at[1], 256 + x, y, &exact) >= 0);
            assert((level[x] == 1) == (exact == man)); /* 1 is the exact pixel */
            if(exact == man)
                first = first < 0 ? x : first, last = x;
        }
        if(first < 1 || last > 126)
            continue;
        edges += level[first - 1] == 2 && level[last + 1] == 2;
        for(int x = first; x <= last; ++x) {
            assert(level[x] <= 2 || level[x] == 3); /* 3 is only a shadow there */
            holes += level[x] == 2;
        }
    }
    printf("militia: %d rows with outline at both sides, %d pixels of holes\n", edges, holes);
    assert(edges > 5 && holes > 0);
    stop(w, session);
}

/* 262570: a fish is pressed in the box of its graphic, 129 by 75. */
static void check_fish(void) {
    ps2_campaign_session_t *session;
    float at[2];
    ps2_live_world_t *w = field(&session, at);
    ps2_object_t *fish;
    int id = -1, wide = 0, tall = 0, exact = 0, drawn = 0;
    for(int i = 0; i < (int)w->players[0].master_count && id < 0; ++i)
        if(w->players[0].master[i] != NULL && w->players[0].master[i]->standing_graphic != NULL &&
           w->players[0].master[i]->standing_graphic->layer == 11)
            id = i;
    assert(id >= 0);
    fish = ps2_live_world_spawn_unit(w, 0, id, at[0], at[1], 0.0f, 2);
    assert(fish != NULL);
    show_map(w);
    for(int x = 200; x < 440; ++x) {
        ps2_object_t *got = NULL;
        const int level = level_of(w, at, x, 190, fish);
        wide += level >= 1 && level <= 3;
        assert(dc_live_play_pick_object_host(w, data, at[0], at[1], x, 190, &got) >= 0);
        exact += got == fish;
        for(int y = 80; y < 300 && x % 4 == 0; y += 4) {
            assert(dc_live_play_pick_object_host(w, data, at[0], at[1], x, y, &got) >= 0);
            drawn += got == fish;
        }
    }
    for(int y = 80; y < 300; ++y) {
        const int level = level_of(w, at, 320, y, fish);
        tall += level >= 1 && level <= 3;
    }
    printf("fish %d: a box of %d by %d, %d drawn in a row, %d of the grid\n", id, wide, tall, exact, drawn);
    assert(wide == 129 && tall == 75 && exact < 100 && drawn > 0);
    stop(w, session);
}

/* 32D400: with a tree in front the last one of the list is tried first. */
static void check_trees(void) {
    ps2_campaign_session_t *session;
    float at[2];
    ps2_object_t *tree = NULL, *man, *near[64], *exact;
    int levels[64], count = 0, tried = 0;
    ps2_live_world_t *w = field(&session, at);
    for(int i = 0; i < (int)w->players[0].master_count && tree == NULL; ++i)
        if(w->players[0].master[i] != NULL && w->players[0].master[i]->unit_class == 0xF)
            tree = ps2_live_world_spawn_unit(w, 0, i, at[0], at[1], 0.0f, 2);
    man = ps2_live_world_spawn_unit(w, 1, MILITIA, at[0] + 0.7f, at[1] + 0.7f, 0.0f, 2);
    assert(tree != NULL && man != NULL);
    show_map(w);
    for(int y = 120; y < 220; y += 2)
        for(int x = 270; x < 370; x += 2) {
            assert(dc_live_play_pick_object_host(w, data, at[0], at[1], x, y, &exact) >= 0);
            count = dc_live_play_near_host(w, data, at[0], at[1], x, y, near, levels);
            if(exact != tree || count != 2)
                continue;
            ++tried;
            /* On the tree and near the unit: by level the tree would go first. */
            assert(levels[0] == 1 ? near[0] == man : near[0] == man && near[1] == tree);
        }
    printf("tree in front: %d places\n", tried);
    assert(tried > 0);
    stop(w, session);
}

static ps2_object_t *mode_pick(ps2_live_world_t *w, const float at[2], int mode, float place[2]) {
    ps2_object_t *got = NULL;
    for(int y = 150; y < 200; y += 4)
        for(int x = 290; x < 350; x += 4) {
            assert(dc_live_play_pick_mode_host(w, data, at[0], at[1], x, y, mode, &got, place) >= 0);
            if(got != NULL)
                return got;
        }
    return NULL;
}

/* 30A7F0: each button takes only what the selection has its task for. */
static void check_modes(void) {
    enum { MONK = 125, GOLD = 66, RAM = 35 };
    static const struct {
        int16_t who, owner, target;
        uint8_t hurt;
        int mode, found;
    } cases[] = {
        {VILLAGER, 1, HOUSE, 1, DC_LIVE_TARGET_REPAIR, 1}, {MILITIA, 1, HOUSE, 1, DC_LIVE_TARGET_REPAIR, 0},
        {MONK, 1, MILITIA, 1, DC_LIVE_TARGET_HEAL, 1},     {MONK, 2, MILITIA, 0, DC_LIVE_TARGET_HEAL, 0},
        {MONK, 2, MILITIA, 0, DC_LIVE_TARGET_CONVERT, 1},  {MONK, 1, MILITIA, 0, DC_LIVE_TARGET_CONVERT, 0},
        {MILITIA, 1, VILLAGER, 0, DC_LIVE_TARGET_FOLLOW, 1}, {MILITIA, 2, VILLAGER, 0, DC_LIVE_TARGET_FOLLOW, 1},
        {MILITIA, 1, VILLAGER, 0, DC_LIVE_TARGET_GUARD, 1}, {MILITIA, 0, GOLD, 0, DC_LIVE_TARGET_GUARD, 0},
        {MILITIA, 1, TOWN_CENTRE, 0, DC_LIVE_TARGET_GARRISON, 1}, {MILITIA, 2, TOWN_CENTRE, 0, DC_LIVE_TARGET_GARRISON, 0},
        {TOWN_CENTRE, 0, GOLD, 0, DC_LIVE_TARGET_GATHER, 1}, {BARRACKS, 0, GOLD, 0, DC_LIVE_TARGET_GATHER, 0},
        {BARRACKS, 2, HOUSE, 0, DC_LIVE_TARGET_GATHER, 1}, {BARRACKS, 2, MILITIA, 0, DC_LIVE_TARGET_GATHER, 0}};
    int wrong = 0;
    for(size_t i = 0; i < sizeof cases / sizeof *cases; ++i) {
        ps2_campaign_session_t *session;
        float at[2], place[2] = {0, 0};
        ps2_live_world_t *w = field(&session, at);
        ps2_object_t *who, *target, *got;
        war(w);
        who = ps2_live_world_spawn_unit(w, 1, cases[i].who, at[0] - 6.0f, at[1] + 6.0f, 0.0f, 2);
        target = ps2_live_world_spawn_unit(w, cases[i].owner, cases[i].target, at[0], at[1], 0.0f, 2);
        assert(who != NULL && target != NULL);
        ticks(w, 2);
        if(cases[i].hurt)
            target->hitpoints -= 5.0f;
        if(cases[i].who == MONK)
            who->carried_amount = 100.0f;
        show_map(w);
        choose(w, &who, 1);
        got = mode_pick(w, at, cases[i].mode, place);
        printf("mode %d, %d on %d of player %d: %s\n", cases[i].mode, cases[i].who, cases[i].target,
               cases[i].owner, got == target ? "taken" : got == NULL ? "not taken" : "another");
        if(got != (cases[i].found ? target : NULL))
            ++wrong;
        if(cases[i].who == BARRACKS && cases[i].target == MILITIA && place[0] != target->x)
            ++wrong, puts("without its place");
        stop(w, session);
    }
    assert(wrong == 0);
}

/* 32CBA0: the target lasts 300 ms and 20 pixels after leaving it. */
static void check_keep(void) {
    ps2_campaign_session_t *session;
    float at[2];
    dc_live_target_t last = {0};
    ps2_live_world_t *w = field(&session, at);
    ps2_object_t *own = ps2_live_world_spawn_unit(w, 1, MILITIA, at[0], at[1], 0.0f, 2);
    ps2_object_t *foe = ps2_live_world_spawn_unit(w, 2, MILITIA, at[0] + 3.0f, at[1], 0.0f, 2);
    assert(own != NULL && foe != NULL);
    choose(w, &own, 1);
    dc_live_play_keep_target(&last, w, foe->id, 1, 100, 100, 1000);
    dc_live_play_keep_target(&last, w, foe->id, 1, 104, 100, 1100);
    assert(dc_live_play_last_target(&last, w, 104, 100, 1100) == NULL); /* still on it */
    dc_live_play_keep_target(&last, w, -1, 0, 110, 100, 1200);
    dc_live_play_keep_target(&last, w, -1, 0, 115, 100, 1300);
    assert(dc_live_play_last_target(&last, w, 129, 81, 1500) == foe);
    assert(dc_live_play_last_target(&last, w, 129, 100, 1501) == NULL);
    assert(dc_live_play_last_target(&last, w, 130, 100, 1300) == NULL);
    choose(w, &foe, 1);
    assert(dc_live_play_last_target(&last, w, 110, 100, 1300) == NULL);
    stop(w, session);
}

static int chosen(const ps2_live_world_t *w, const ps2_object_t *o) {
    for(int i = 0; i < w->selected_count; ++i)
        if(w->selected_ids[i] == o->id)
            return i + 1;
    return 0;
}

/* Where an object is drawn: left, top, right and bottom of its own pixels. */
static void drawn_box(const ps2_live_world_t *w, const float at[2], const ps2_object_t *o, int box[4]) {
    box[0] = W, box[1] = H, box[2] = box[3] = -1;
    for(int y = 60; y < 300; y += 2)
        for(int x = 160; x < 480; x += 2)
            if(level_of(w, at, x, y, o) == 1) {
                box[0] = x < box[0] ? x : box[0], box[2] = x > box[2] ? x : box[2];
                box[1] = y < box[1] ? y : box[1], box[3] = y > box[3] ? y : box[3];
            }
    assert(box[2] > box[0] && box[3] > box[1]);
}

static void drag(ps2_live_world_t *w, const float at[2], int x0, int y0, int x1, int y1) {
    assert(dc_live_play_select_drag_host(w, data, at[0], at[1], x0, y0, x1, y1) == 1);
}

/* 31C8D0 and 322ED0: whom a box chooses. */
static void check_box(void) {
    ps2_campaign_session_t *session;
    float at[2];
    ps2_live_world_t *w = field(&session, at);
    ps2_object_t *men[2], *enemy, *house;
    ps2_object_screen_anchors_t feet[2];
    int box[4], home[4], foe[4];
    men[0] = ps2_live_world_spawn_unit(w, 1, MILITIA, at[0] - 0.7f, at[1] - 0.3f, 0.0f, 2);
    men[1] = ps2_live_world_spawn_unit(w, 1, MILITIA, at[0] + 0.7f, at[1] + 0.3f, 0.0f, 2);
    enemy = ps2_live_world_spawn_unit(w, 2, MILITIA, at[0] + 1.7f, at[1] + 1.7f, 0.0f, 2);
    house = ps2_live_world_spawn_unit(w, 1, HOUSE, at[0] - 2.0f, at[1] - 2.0f, 0.0f, 2);
    assert(men[0] != NULL && men[1] != NULL && enemy != NULL && house != NULL);
    show_map(w);
    ps2_live_world_clear_selection(w);
    drawn_box(w, at, men[0], box);
    for(int i = 0; i < 2; ++i)
        assert(ps2_object_screen_anchors(men[i], &w->map_copy, 0, 0, &feet[i]) == 1);
    printf("feet %d and %d\n", feet[0].ground_y, feet[1].ground_y);
    assert(feet[0].ground_y != feet[1].ground_y); /* one is drawn before the other */
    drawn_box(w, at, house, home);
    drawn_box(w, at, enemy, foe);
    printf("box: a militia %d,%d-%d,%d, a house %d,%d-%d,%d, an enemy %d,%d-%d,%d\n", box[0], box[1], box[2],
           box[3], home[0], home[1], home[2], home[3], foe[0], foe[1], foe[2], foe[3]);

    /* All of it, drawn in any direction: neither the house nor the enemy, and
     * who is drawn first is the first. */
    drag(w, at, 639, 300, 0, 50);
    assert(w->selected_count == 2 && chosen(w, men[feet[1].ground_y < feet[0].ground_y]) == 1);
    /* A corner of the picture is enough. */
    ps2_live_world_clear_selection(w);
    drag(w, at, box[0] - 40, box[1] - 40, box[0] + 1, box[3]);
    assert(w->selected_count == 1 && chosen(w, men[0]));

    /* Nobody in it: the house or the enemy near the middle. */
    ps2_live_world_clear_selection(w);
    drag(w, at, home[0], home[1], home[2], home[3]);
    assert(w->selected_count == 1 && chosen(w, house));
    ps2_live_world_clear_selection(w);
    drag(w, at, foe[0], foe[1], foe[2], foe[3]);
    assert(w->selected_count == 1 && chosen(w, enemy));
    /* The smaller side is the reach, and 50 at most. */
    ps2_live_world_clear_selection(w);
    drag(w, at, foe[2] + 40, foe[1] - 5, foe[2] + 52, foe[3] + 5);
    assert(w->selected_count == 0);
    drag(w, at, foe[2] + 14, foe[1] - 20, foe[2] + 74, foe[3] + 20);
    assert(w->selected_count == 1 && chosen(w, enemy));
    ps2_live_world_clear_selection(w);
    drag(w, at, foe[2] - 4, foe[1], foe[2] + 160, foe[1] + 160);
    assert(w->selected_count == 0);

    /* With Shift: units with units; those of another kind take their place. */
    choose(w, &men[1], 1);
    drag(w, at, box[0], box[1], box[0] + 3, box[3]);
    assert(w->selected_count == 2 && chosen(w, men[1]) == 1 && chosen(w, men[0]) == 2);
    drag(w, at, box[0], box[1], box[0] + 3, box[3]);
    assert(w->selected_count == 2);
    drag(w, at, home[0], home[1], home[2], home[3]);
    assert(w->selected_count == 1 && chosen(w, house));
    drag(w, at, 0, 50, 639, 300);
    assert(w->selected_count == 2 && !chosen(w, house));
    /* 32AAD0: the same with a click, which also takes out. */
    assert(ps2_live_world_select_toggle(w, men[0]) == 1 && chosen(w, men[1]) == 1);
    assert(ps2_live_world_select_toggle(w, men[0]) == 2);
    assert(ps2_live_world_select_toggle(w, enemy) == 3);
    assert(ps2_live_world_select_toggle(w, men[1]) == 2);
    assert(ps2_live_world_select_toggle(w, men[1]) == 1 && chosen(w, men[1]));
    assert(ps2_live_world_select_toggle(w, house) == 1 && chosen(w, house));

    /* 205CA0: 40 at most; the rest stay out. */
    for(int i = 0; i < 48; ++i)
        assert(ps2_live_world_spawn_unit(w, 1, MILITIA, at[0] + (float)(i % 8) * 0.4f - 1.4f,
                                         at[1] + (float)(i / 8) * 0.4f - 1.0f, 0.0f, 2) != NULL);
    ps2_live_world_clear_selection(w);
    drag(w, at, 0, 50, 639, 300);
    assert(w->selected_count == PS2_LIVE_MAX_SELECTION);
    stop(w, session);
}

int main(int argc, char **argv) {
    FILE *archive = open_game(argc, argv);
    data = argv[1];
    check_view_frame();
    check_outline();
    check_site();
    check_digit();
    check_ground();
    check_minimap();
    check_near();
    check_fog();
    check_levels();
    check_fish();
    check_trees();
    check_keep();
    check_modes();
    check_box();
    check_untouched();
    ps2_los_tables_release(los_tables);
    fclose(archive);
    puts("live drawing tests passed");
    return 0;
}
