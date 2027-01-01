#ifdef __clang__
#pragma STDC FP_CONTRACT OFF
#endif
#include "ps2_ai_script.h"
#include "ps2_ai_walls.h"
#include "ps2_live_world.h"
#include "ps2_math.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Where the computers put their walls (1D4E70 and 290160). For each player,
 * four paths between two squares around its town centre; those of water and
 * cliffs are cheap and need no wall. */

typedef struct {
    int16_t x, y, parent, next;
    int32_t cost, total;
} step_t;

typedef struct {
    ps2_walls_view_t v;
    uint8_t *reached, *path; /* +11C and +120, one bit for each player */
    uint8_t *seen;
    int16_t *queue;
    step_t *step;
    int width, height, steps;
    int x0, y0, x1, y1;
} finder_t;

/* The widest strip has 13 by 73 tiles. */
enum { MAX_STEPS = 1024 };

static int walls_error(const char *what) {
    fprintf(stderr, "ps2 ai walls: %s\n", what);
    return -1;
}

static int open_edges(const finder_t *f, int x, int y) {
    return f->v.edges(f->v.context, x, y);
}

static int terrain(const finder_t *f, int x, int y) {
    return f->v.map->tiles[y * f->width + x].terrain;
}

/* 1D5E50 */
static int walkable(const finder_t *f, int x, int y) {
    const int t = terrain(f, x, y);
    return t < f->v.cost_count && f->v.costs[t] > 0.0f;
}

/* 1D5A30: gold or stone on the tile. */
static int has_mine(const finder_t *f, int x, int y) {
    return x >= 0 && y >= 0 && x < f->width && y < f->height && f->v.mine(f->v.context, x, y);
}

typedef struct {
    const ps2_live_world_t *w;
    const ps2_path_grid_view_t *grid; /* of a villager */
} live_view_t;

static int live_edges(const void *context, int x, int y) {
    return ((const live_view_t *)context)->grid->levels[0].columns[x][y * 2];
}

static int live_mine(const void *context, int x, int y) {
    const ps2_live_world_t *w = ((const live_view_t *)context)->w;
    const int at = y * w->map_copy.width + x;
    const ps2_scn_tile_t *tile = &w->map_copy.tiles[at];
    for(int i = 0; i < tile->f0D; ++i) {
        const ps2_object_t *o = w->map_objects->items[at][i];
        if(o != NULL && o->master != NULL &&
           (o->master->unit_class == 8 || o->master->unit_class == 0x20))
            return 1;
    }
    return 0;
}

static void town(const ps2_live_world_t *w, int player, int *x, int *y) { /* 2E6CD0 */
    const ps2_object_list_t *own = &w->players[player].objects;
    const ps2_object_t *at = own->count > 0 ? own->items[0] : NULL;
    for(int16_t i = 0; i < own->count; ++i)
        if(own->items[i] != NULL && own->items[i]->master != NULL && own->items[i]->state == 2 &&
           own->items[i]->master->id == 109) {
            at = own->items[i];
            break;
        }
    *x = at != NULL ? ps2_func_123350(at->x) : 0;
    *y = at != NULL ? ps2_func_123350(at->y) : 0;
}

/* 1D42A0: before the first that is not cheaper. */
static void add_step(finder_t *f, int16_t *head, int x, int y, int parent, int cost, int left) {
    step_t *s;
    int16_t *at = head;
    if(f->steps >= MAX_STEPS)
        return;
    s = &f->step[f->steps];
    *s = (step_t){(int16_t)x, (int16_t)y, (int16_t)parent, -1, cost, cost + left};
    while(*at >= 0 && f->step[*at].total < s->total)
        at = &f->step[*at].next;
    s->next = *at;
    *at = (int16_t)f->steps++;
    f->seen[y * f->width + x] = 1;
}

/* 1D5B00 */
static void try_step(finder_t *f, int16_t *head, int x, int y, int from, int side, int diagonal) {
    const int upright = side == 2 || side == 4;
    const int along = upright ? y : x, first = upright ? f->y0 : f->x0;
    const int last = upright ? f->y1 : f->x1;
    int cost;
    if(x < f->x0 || x > f->x1 || y < f->y0 || y > f->y1 || f->seen[y * f->width + x])
        return;
    if(along == last)
        cost = -100;
    else if(along == first)
        cost = 0;
    else {
        if(x == 0 || y == 0 || x == f->width - 1 || y == f->height - 1)
            cost = 10;
        else if(open_edges(f, x, y) == 0) {
            if(has_mine(f, x, y) || has_mine(f, x + 1, y) || has_mine(f, x, y + 1) ||
               has_mine(f, x - 1, y) || has_mine(f, x, y - 1))
                cost = 300;
            else
                cost = 10 + (side == 8 ? f->y1 - y : side == 1 ? y - f->y0 :
                             side == 4 ? f->x1 - x : x - f->x0);
        } else
            cost = (terrain(f, x, y) == 4 ? 300 : 100) + (diagonal ? 10 : 0);
        if(f->path[y * f->width + x] != 0)
            cost = 2000;
    }
    add_step(f, head, x, y, from, f->step[from].cost + cost, last - along);
}

/* 1D5610 */
static void one_side(finder_t *f, int x0, int y0, int x1, int y1, int side, uint8_t player) {
    static const int8_t go[8][2] = {{1, 1}, {-1, 1}, {1, -1}, {-1, -1},
                                    {1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    int16_t head = -1;
    if(x0 >= f->width || x1 < 0 || y0 >= f->height || y1 <= 0)
        return;
    f->x0 = x0 < 0 ? 0 : x0;
    f->y0 = y0 < 0 ? 0 : y0;
    f->x1 = x1 > f->width - 1 ? f->width - 1 : x1;
    f->y1 = y1 > f->height - 1 ? f->height - 1 : y1;
    f->steps = 0;
    memset(f->seen, 0, (size_t)f->width * (size_t)f->height);
    add_step(f, &head, side == 2 ? f->x1 : f->x0, side == 1 ? f->y1 : f->y0, -1, 0, 0);
    while(head >= 0) {
        const int at = head;
        const int x = f->step[at].x, y = f->step[at].y;
        if(side == 8 || side == 1 ? x == f->x1 : y == f->y1) {
            for(int i = at; i >= 0; i = f->step[i].parent)
                f->path[f->step[i].y * f->width + f->step[i].x] |= player;
            return;
        }
        head = f->step[at].next;
        for(int i = 0; i < 8; ++i)
            try_step(f, &head, x + go[i][0], y + go[i][1], at, side, i < 4);
    }
}

/* 1D5EB0 and 1D66E0: only the path that `from` reaches from its town, with
 * nobody else's in between, counts. */
static void keep_reached(finder_t *f, int others) {
    static const int8_t go[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    const int players = f->v.players;
    const size_t tiles = (size_t)f->width * (size_t)f->height;
    memset(f->reached, 0, tiles);
    for(int p = 1; p < players && p <= 8; ++p) {
        uint8_t mask = 0;
        int x, y, first = 0, last = 0;
        if(!others)
            mask = (uint8_t)(1u << (p - 1));
        else
            mask = f->v.enemies[p];
        x = f->v.town[p][0];
        y = f->v.town[p][1];
        if((f->reached[y * f->width + x] & mask) == mask)
            continue;
        f->reached[y * f->width + x] |= mask;
        /* Each tile enters once: the order does not change what is reached. */
        f->queue[last++] = (int16_t)x;
        f->queue[last++] = (int16_t)y;
        while(first < last) {
            x = f->queue[first++];
            y = f->queue[first++];
            for(int i = 0; i < 4; ++i) {
                const int nx = x + go[i][0], ny = y + go[i][1], at = ny * f->width + nx;
                if(nx < 0 || ny < 0 || nx >= f->width || ny >= f->height ||
                   (f->reached[at] & mask) == mask || !walkable(f, nx, ny))
                    continue;
                f->reached[at] |= mask;
                if((f->path[at] & mask) == 0) {
                    f->queue[last++] = (int16_t)nx;
                    f->queue[last++] = (int16_t)ny;
                }
            }
        }
    }
    for(size_t i = 0; i < tiles; ++i)
        f->path[i] &= f->reached[i];
}

/* 1D6F10: what remains of a path is what can be walked up to, and the tiles
 * of water or cliff behind it that go on closing it. */
static void keep_closed(finder_t *f) {
    static const int8_t edge[4][2] = {{0, -1}, {-1, 0}, {1, 0}, {0, 1}}; /* bits 1, 2, 4, 8 */
    static const uint8_t order[4] = {1, 2, 0, 3};
    static const int8_t round[8][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1},
                                       {-1, -1}, {-1, 1}, {1, -1}, {1, 1}};
    const int players = f->v.players;
    const size_t tiles = (size_t)f->width * (size_t)f->height;
    memset(f->reached, 0, tiles);
    for(int p = 1; p < players && p <= 8; ++p) {
        const uint8_t bit = (uint8_t)(1u << (p - 1));
        int x, y, top = 0;
        x = f->v.town[p][0];
        y = f->v.town[p][1];
        f->reached[y * f->width + x] |= bit;
        f->queue[0] = (int16_t)x; /* the last to enter is the first out */
        f->queue[1] = (int16_t)y;
        f->seen[0] = 0;
        top = 1;
        while(top > 0) {
            int open, value;
            --top;
            x = f->queue[top * 2];
            y = f->queue[top * 2 + 1];
            open = open_edges(f, x, y);
            value = f->seen[top] + (open == 0);
            if(value <= 0 || value >= 3) {
                for(int i = 0; i < 4; ++i) {
                    const int k = order[i], nx = x + edge[k][0], ny = y + edge[k][1];
                    const int at = ny * f->width + nx;
                    if(nx < 0 || ny < 0 || nx >= f->width || ny >= f->height ||
                       (open >> k & 1) == 0 || (f->reached[at] & bit) != 0)
                        continue;
                    f->reached[at] |= bit;
                    f->queue[top * 2] = (int16_t)nx;
                    f->queue[top * 2 + 1] = (int16_t)ny;
                    f->seen[top++] = (f->path[at] & bit) != 0;
                }
            } else if(open == 0 || value == 1) {
                for(int i = 0; i < 8; ++i) {
                    const int nx = x + round[i][0], ny = y + round[i][1];
                    const int at = ny * f->width + nx;
                    if(nx < 0 || ny < 0 || nx >= f->width || ny >= f->height ||
                       (f->reached[at] & bit) != 0 || (f->path[at] & bit) == 0)
                        continue;
                    f->reached[at] |= bit;
                    f->queue[top * 2] = (int16_t)nx;
                    f->queue[top * 2 + 1] = (int16_t)ny;
                    f->seen[top++] = (uint8_t)value;
                }
            }
        }
    }
    for(size_t i = 0; i < tiles; ++i)
        f->path[i] &= f->reached[i];
}

/* 1D51B0: the paths of one player as straight pieces, all of land or all of
 * something else. Without `out` it only counts them. */
static int pieces(finder_t *f, int player, ps2_ai_wall_segment_t *out, int room, int *long_land) {
    const uint8_t bit = (uint8_t)(1u << (player - 1));
    int count = 0;
    *long_land = 0;
    /* The original goes through every player at once, and a tile that one
     * piece used starts no other, of anybody. */
    memset(f->seen, 0, (size_t)f->width * (size_t)f->height);
    for(int x = 0; x < f->width; ++x)
        for(int y = 0; y < f->height; ++y) {
            const uint8_t here = f->seen[y * f->width + x] ? 0 : f->path[y * f->width + x];
            for(int p = 0; p < 8; ++p) {
                const uint8_t one = (uint8_t)(1u << p);
                const int land = open_edges(f, x, y) != 0;
                int dx = 0, dy = 0, cx = x, cy = y, length = 0, ex = x, ey = y;
                if((here & one) == 0)
                    continue;
#define SAME(a, b) (f->path[(b) * f->width + (a)] == one && (open_edges(f, (a), (b)) != 0) == land)
                if(x < f->width - 1 && SAME(x + 1, y))
                    dx = 1;
                else if(x < f->width - 1 && y < f->height - 1 && SAME(x + 1, y + 1))
                    dx = dy = 1;
                else if(y < f->height - 1 && SAME(x, y + 1))
                    dy = 1;
                else if(y > 0 && x < f->width - 1 && SAME(x + 1, y - 1)) {
                    dx = 1;
                    dy = -1;
                }
#undef SAME
                while((f->path[cy * f->width + cx] & one) != 0 &&
                      (open_edges(f, cx, cy) != 0) == land) {
                    int nx = cx, ny = cy;
                    f->seen[cy * f->width + cx] = 1;
                    ex = cx;
                    ey = cy;
                    ++length;
                    if(dx > 0 && cx < f->width - 1)
                        ++nx;
                    if((dy > 0 && cy < f->height - 1) || (dy < 0 && cy > 0))
                        ny += dy;
                    if(nx == cx && ny == cy)
                        break;
                    cx = nx;
                    cy = ny;
                }
                if(one != bit)
                    continue;
                *long_land |= length > 3 && land;
                if(out != NULL && count < room)
                    out[count] = (ps2_ai_wall_segment_t){
                        (int16_t)x, (int16_t)y, (int16_t)ex, (int16_t)ey, (int16_t)length,
                        (int16_t)length, 0, -1, (uint8_t)!land, 0};
                ++count;
            }
        }
    return count;
}

static void turn_round(ps2_ai_wall_segment_t *s, int count) {
    for(int i = 0; i < count / 2; ++i) {
        const ps2_ai_wall_segment_t other = s[i];
        s[i] = s[count - 1 - i];
        s[count - 1 - i] = other;
    }
}

static void progress(ps2_ai_wall_t *wall) {
    wall->done = 100 - (wall->unseen + wall->missing) * 100 / wall->length;
}

/* 299F00. The last piece found is the first of the list. */
static int keep_wall(finder_t *f, ps2_ai_player_t *ai, int perimeter, int count) {
    ps2_ai_wall_t *wall = &ai->script->state.wall[perimeter];
    ps2_ai_wall_segment_t *s;
    int unused;
    if(count > PS2_AI_WALL_SEGMENTS) { /* the game goes on without it */
        (void)walls_error("a perimeter has too many pieces");
        return 1;
    }
    if((s = malloc((size_t)count * sizeof *s)) == NULL)
        return walls_error("no memory for a perimeter");
    (void)pieces(f, ai->player_index, s, count, &unused);
    turn_round(s, count);
    *wall = (ps2_ai_wall_t){.count = count};
    for(int i = 0; i < count; ++i) {
        wall->length += s[i].length;
        wall->wide += s[i].length > 3 && !s[i].natural;
    }
    wall->unseen = wall->length;
    progress(wall);
    free(ai->script->segments[perimeter]);
    ai->script->segments[perimeter] = s;
    return 1;
}

/* 1D4E70 up to its list of pieces. */
static void find_paths(finder_t *f, int in, int out) {
    memset(f->path, 0, (size_t)f->width * (size_t)f->height);
    for(int p = 1; p < f->v.players && p <= 8; ++p) {
        const uint8_t bit = (uint8_t)(1u << (p - 1));
        const int x = f->v.town[p][0], y = f->v.town[p][1];
        one_side(f, x - out, y - out, x - in, y + out, 2, bit);
        one_side(f, x + in, y - out, x + out, y + out, 4, bit);
        one_side(f, x - out, y - out, x + out, y - in, 1, bit);
        one_side(f, x - out, y + in, x + out, y + out, 8, bit);
    }
    keep_reached(f, 0);
    keep_reached(f, 1);
    keep_closed(f);
}

static void finder_release(finder_t *f) {
    free(f->reached);
    free(f->path);
    free(f->seen);
    free(f->queue);
    free(f->step);
}

static int finder_init(finder_t *f, const ps2_walls_view_t *view) {
    const size_t tiles = (size_t)view->map->width * (size_t)view->map->height;
    *f = (finder_t){.v = *view, .width = view->map->width, .height = view->map->height};
    f->reached = malloc(tiles);
    f->path = malloc(tiles);
    f->seen = malloc(tiles + 1);
    f->queue = malloc((tiles + 1) * 2 * sizeof *f->queue);
    f->step = malloc(MAX_STEPS * sizeof *f->step);
    if(f->reached != NULL && f->path != NULL && f->seen != NULL && f->queue != NULL &&
       f->step != NULL)
        return 1;
    finder_release(f);
    return walls_error("no memory for the perimeters");
}

int ps2_walls_find(const ps2_walls_view_t *view, int in, int out, int player,
                   ps2_ai_wall_segment_t *found, int room) {
    finder_t f;
    int count, unused;
    if(finder_init(&f, view) < 0)
        return -1;
    find_paths(&f, in, out);
    count = pieces(&f, player, found, room, &unused);
    finder_release(&f);
    turn_round(found, count < room ? count : room);
    return count;
}

/* 28FE30: up to six tries, until every computer has a piece worth a wall. */
static int find_perimeter(finder_t *f, const ps2_live_world_t *w, int perimeter, int in, int out, int step, int shift) {
    const int try_in[6] = {in, in + step, in + step * 2, in + shift, in + shift + step,
                           in + step * 2 + shift};
    const int try_out[6] = {out, out + step, out + step * 2, out - shift, out + step - shift,
                            out + step * 2 - shift};
    const int players = f->v.players;
    uint8_t ready[PS2_SCN_MAX_PLAYERS] = {0};
    for(int i = 0; i < 6; ++i) {
        const int a = try_in[i], b = try_out[i];
        int waiting = 0;
        find_paths(f, a, b);
        for(int p = 1; p < players && p <= 8; ++p) {
            ps2_ai_player_t *ai = w->ai_players[p];
            int worth, count;
            if(ready[p] || ai == NULL || ai->script == NULL)
                continue;
            count = pieces(f, p, NULL, 0, &worth);
            if(!worth) {
                ++waiting;
                continue;
            }
            if(keep_wall(f, ai, perimeter, count) < 0)
                return -1;
            ready[p] = 1;
        }
        if(waiting == 0)
            break;
    }
    return 1;
}

/* 290160 */
int ps2_ai_walls_start(ps2_live_world_t *w) {
    finder_t f;
    const ps2_object_master_t *villager = NULL;
    ps2_path_grid_view_t *grid = NULL;
    ps2_walls_view_t view = {.map = &w->map_copy, .players = (int)w->registry.player_count,
                             .edges = live_edges, .mine = live_mine};
    live_view_t live = {.w = w};
    int computers = 0, result = -1;
    for(int p = 1; p < (int)w->registry.player_count && p < PS2_SCN_MAX_PLAYERS; ++p)
        if(w->ai_players[p] != NULL && w->ai_players[p]->script != NULL) {
            ++computers;
            if(villager == NULL && w->players[p].master_count > 83)
                villager = w->players[p].master[83];
        }
    if(computers == 0 || villager == NULL)
        return 1;
    if(ps2_func_1D7BB0(ps2_path_cache_view(w->path_cache), villager, &grid) < 0 || grid == NULL)
        return walls_error("no navigation grid");
    live.grid = grid;
    view.costs = grid->costs;
    view.cost_count = grid->cost_count;
    view.context = &live;
    for(int p = 1; p < view.players && p < PS2_SCN_MAX_PLAYERS; ++p) {
        int x, y;
        town(w, p, &x, &y);
        view.town[p][0] = (int16_t)x;
        view.town[p][1] = (int16_t)y;
        for(int q = 1; q < view.players && q <= 8; ++q)
            if(q != p && w->diplomacy[p][q] != 0)
                view.enemies[p] |= (uint8_t)(1u << (q - 1));
    }
    if(finder_init(&f, &view) < 0)
        return -1;
    if(find_perimeter(&f, w, 0, 10, 20, 2, 2) > 0 && find_perimeter(&f, w, 1, 18, 30, 3, 3) > 0)
        result = 1;
    finder_release(&f);
    return result;
}

static int sign(int v) {
    return v > 0 ? 1 : v < 0 ? -1 : 0;
}

/* A slanting piece that meets the edge of the map goes on along it (1D51B0).
 * 284AB0 would walk out of the map there and never end. */
static void next_tile(const ps2_ai_wall_segment_t *piece, int *x, int *y) {
    *x += sign(piece->x2 - *x);
    *y += sign(piece->y2 - *y);
}

/* 29A170 with 284AB0: how one piece stands, another each time. */
int ps2_ai_walls_turn(ps2_live_world_t *w, ps2_ai_player_t *ai) {
    ps2_ai_script_state_t *s = &ai->script->state;
    ps2_ai_wall_t *wall = &s->wall[s->wall_turn];
    ps2_ai_wall_segment_t *piece;
    int unseen = 0, missing = 0, x, y;
    if(!wall->enabled || wall->count < 1) {
        s->wall_turn = (s->wall_turn + 1) % PS2_AI_WALLS;
        return 1;
    }
    piece = &ai->script->segments[s->wall_turn][wall->cursor];
    x = piece->x1;
    y = piece->y1;
    for(;;) {
        const int site = ps2_live_world_tile_site(w, ai->player_index, 72, x, y);
        if(site < 0)
            return -1;
        unseen += site == 2;
        missing += site == 1;
        if(x == piece->x2 && y == piece->y2)
            break;
        next_tile(piece, &x, &y);
    }
    if(missing > 0 && piece->gates > 0) {
        --piece->gates;
        --wall->gates;
    }
    wall->unseen += unseen - piece->unseen;
    wall->missing += missing - piece->missing;
    piece->unseen = (int16_t)unseen;
    piece->missing = (int16_t)missing;
    progress(wall);
    if(++wall->cursor >= wall->count) {
        wall->cursor = 0;
        s->wall_turn = (s->wall_turn + 1) % PS2_AI_WALLS;
    }
    return 1;
}

/* 2886D0: the wall that an order means, or -1. */
static int32_t wall_master(const ps2_live_world_t *w, const ps2_ai_player_t *ai, int32_t id) {
    return id == 72 || id == 117 || id == 155 || id == -399 ?
        ps2_ai_best_unit(&w->players[ai->player_index], id) : -1;
}

/* 29A340 */
static ps2_ai_wall_segment_t *next_piece(const ps2_ai_player_t *ai, int perimeter) {
    const ps2_ai_wall_t *wall;
    if(perimeter < 0 || perimeter >= PS2_AI_WALLS)
        return NULL;
    wall = &ai->script->state.wall[perimeter];
    for(int i = 0; wall->enabled && i < wall->count; ++i) {
        ps2_ai_wall_segment_t *piece = &ai->script->segments[perimeter][i];
        if(piece->unseen < 1 && piece->missing > 0)
            return piece;
    }
    return NULL;
}

/* 29A400: the gate a piece needs and its middle; -1 none. */
static int gate_place(const ps2_ai_player_t *ai, int perimeter, ps2_ai_wall_segment_t **out,
                      float *x, float *y) {
    const ps2_ai_wall_t *wall;
    if(perimeter < 0 || perimeter >= PS2_AI_WALLS)
        return -1;
    wall = &ai->script->state.wall[perimeter];
    for(int i = 0; wall->enabled && i < wall->count; ++i) {
        ps2_ai_wall_segment_t *s = &ai->script->segments[perimeter][i];
        const int odd = s->length & 1;
        if(s->master == -1 || s->gates > 0 || s->length < 3 || (s->length == 3 && wall->wide >= 4))
            continue;
        *out = s;
        *x = (float)(s->x1 + s->x2) / 2.0f;
        *y = (float)(s->y1 + s->y2) / 2.0f;
        if(s->x1 == s->x2) {
            *x += 0.5f;
            *y += odd ? 0.0f : 0.5f;
            return 0x1EA;
        }
        if(s->y1 == s->y2) {
            *x += odd ? 0.0f : 0.5f;
            *y += 0.5f;
            return 0x1E7;
        }
        if(s->y1 <= s->y2) {
            *x += odd ? 0.0f : 0.5f;
            *y += odd ? 0.0f : 0.5f;
            return 0x299;
        }
        *x += odd ? 1.0f : 0.5f;
        *y += odd ? 0.0f : 0.5f;
        return 0x2A1;
    }
    return -1;
}

int32_t ps2_ai_walls_value(const ps2_live_world_t *w, const ps2_ai_player_t *ai, int fact,
                           int perimeter, int32_t id, int spare) {
    const ps2_object_player_t *pl = &w->players[ai->player_index];
    const ps2_ai_wall_t *wall;
    int32_t master;
    if(perimeter < 0 || perimeter >= PS2_AI_WALLS)
        return 0;
    wall = &ai->script->state.wall[perimeter];
    switch(fact) {
    case PS2_AI_FACT_WALL_DONE: /* 299DB0 */
        return !wall->enabled || wall->count < 1 ? 100 : wall->done;
    case PS2_AI_FACT_WALL_UNSEEN:
        return !wall->enabled || wall->count < 1 ? 0 : wall->unseen * 100 / wall->length;
    case PS2_AI_FACT_AFFORD_WALL: /* 288270 */
        master = wall_master(w, ai, id);
        return wall->enabled && master >= 0 &&
               ps2_func_2E01E0(pl, (int16_t)master, (float)(wall->unseen + wall->missing), NULL, 1,
                               1, 1) > 0;
    case PS2_AI_FACT_CAN_WALL: { /* 2887E0; 2886D0 with `spare` */
        const ps2_ai_wall_segment_t *piece = next_piece(ai, perimeter);
        master = wall_master(w, ai, id);
        return master >= 0 && piece != NULL &&
               ps2_func_2E01E0(pl, (int16_t)master, (float)piece->missing, NULL, 1, 1,
                               spare) > 0;
    }
    case PS2_AI_FACT_CAN_GATE: { /* 288600; 288530 with `spare` */
        ps2_ai_wall_segment_t *piece;
        float x, y;
        return ps2_ai_best_unit(pl, 0x1E7) >= 0 &&
               ps2_func_2E01E0(pl, 0x1E7, 1.0f, NULL, 1, 1, spare) > 0 &&
               gate_place(ai, perimeter, &piece, &x, &y) >= 0;
    }
    default: return 0;
    }
}

/* 281DD0 and 2CDA10: one tile after another while they can be paid. */
int ps2_ai_walls_build(ps2_live_world_t *w, ps2_ai_player_t *ai, int perimeter, int32_t id) {
    ps2_ai_wall_segment_t *piece = next_piece(ai, perimeter);
    int32_t master = wall_master(w, ai, id);
    int x, y;
    if(piece == NULL || master < 0)
        return 0;
    master = ps2_ai_base_unit(master);
    piece->master = (int16_t)master;
    x = piece->x1;
    y = piece->y1;
    for(;;) {
        int site = ps2_live_world_tile_site(w, ai->player_index, (int16_t)master, x, y);
        if(site == 1 && (site = ps2_live_world_place_wall(w, ai->player_index, (int16_t)master,
                                                          (float)x + 0.5f, (float)y + 0.5f)) == 0)
            return 1; /* no more to pay with */
        if(site < 0)
            return -1;
        if(x == piece->x2 && y == piece->y2)
            return 1;
        next_tile(piece, &x, &y);
    }
}

/* 281CF0 and 2CD150: the walls under a gate go. */
int ps2_ai_walls_gate(ps2_live_world_t *w, ps2_ai_player_t *ai, int perimeter) {
    const ps2_object_player_t *pl = &w->players[ai->player_index];
    ps2_ai_wall_segment_t *piece;
    float x, y;
    int gate;
    if(ps2_ai_best_unit(pl, 0x1E7) < 0 ||
       ps2_func_2E01E0(pl, 0x1E7, 1.0f, NULL, 1, 1, 1) <= 0 ||
       (gate = gate_place(ai, perimeter, &piece, &x, &y)) < 0)
        return 0;
    ++piece->gates;
    ++ai->script->state.wall[perimeter].gates;
    return ps2_live_world_place_wall(w, ai->player_index, (int16_t)gate, x, y) < 0 ? -1 : 1;
}
