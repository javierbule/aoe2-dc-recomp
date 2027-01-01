#include "ps2_path.h"
#include "ps2_object.h"
#include "ps2_math.h"
#include "ps2_tribe.h"
#include "ps2_group.h"

#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if UINTPTR_MAX == UINT32_MAX
_Static_assert(sizeof(ps2_path_search_node_t) == 44, "path search node size mismatch");
_Static_assert(sizeof(ps2_path_node_t) == 36, "path node size mismatch");
_Static_assert(sizeof(ps2_path_chain_t) == 40, "path chain size mismatch");
#endif
_Static_assert(sizeof(ps2_path_pair_t) == 24, "path pair size mismatch");

static int path_error(const char *message) {
    fprintf(stderr, "ps2 path: %s\n", message);
    return -1;
}

enum { PATH_CACHE_KNOWN = 1024 };

struct ps2_path_cache_owned {
    ps2_path_cache_view_t view;
    ps2_path_grid_view_t **items;
    const ps2_obstruction_grid_t *obstructions;
    const ps2_scn_map_t *map;
    /* Per tile, the terrain and obstruction bit that every grid cell depending
     * on it was last rebuilt from; 0xFF is unknown. */
    uint8_t *built;
    /* Rectangles found current, and the source version at the time: buildings
     * report the same ones in every update. */
    struct { uint32_t rectangle, version; } known[PATH_CACHE_KNOWN];
};

static void path_free_nodes(ps2_path_search_node_t *node) {
    while(node != NULL) {
        ps2_path_search_node_t *next = node->next;
        free(node);
        node = next;
    }
}

static void path_grid_release(ps2_path_grid_view_t *grid) {
    if(grid == NULL)
        return;
    path_free_nodes(grid->free_nodes);
    path_free_nodes(grid->open_nodes);
    path_free_nodes(grid->closed_nodes);
    for(unsigned level = 0; level < 4; ++level) {
        if(grid->levels[level].columns != NULL) {
            free(grid->levels[level].columns[0]);
            free((void *)grid->levels[level].columns);
        }
    }
    free(grid);
}

void ps2_path_cache_release(ps2_path_cache_owned_t *cache) {
    if(cache == NULL)
        return;
    for(int32_t i = 0; i < cache->view.count; ++i)
        path_grid_release(cache->items[i]);
    free(cache->built);
    free(cache->items);
    free(cache);
}

const ps2_path_cache_view_t *ps2_path_cache_view(const ps2_path_cache_owned_t *cache) {
    return cache == NULL ? NULL : &cache->view;
}

static ps2_path_grid_view_t *path_grid_create(const ps2_scn_map_t *map,
            const ps2_obstruction_grid_t *obstructions, const float *costs,
            int32_t cost_count) {
    ps2_path_grid_view_t *grid = ps2_memory_calloc(1, sizeof(*grid));
    int32_t columns = (map->width + 7) & ~7;
    int32_t rows = (map->height + 7) & ~7;
    if(grid == NULL) {
        path_error("OOM allocating navigation hierarchy");
        return NULL;
    }
    grid->costs = costs;
    grid->cost_count = cost_count;
    grid->cost_storage_count = (size_t)cost_count;
    grid->source_map = map;
    grid->width = map->width;
    grid->height = map->height;
    grid->last_x = map->width - 1;
    grid->last_y = map->height - 1;
    grid->initialization_last[0] = columns / 8 - 1;
    grid->initialization_last[1] = rows / 8 - 1;
    for(unsigned level = 0; level < 4; ++level) {
        ps2_path_grid_level_t *part = &grid->levels[level];
        size_t width = (size_t)columns >> level, height = (size_t)rows >> level;
        uint8_t **pointers = ps2_memory_calloc(width, sizeof(*pointers));
        uint8_t *cells = ps2_memory_calloc(width * height, 2);
        if(pointers == NULL || cells == NULL) {
            free(pointers);
            free(cells);
            path_error("OOM allocating navigation hierarchy cells");
            path_grid_release(grid);
            return NULL;
        }
        for(size_t x = 0; x < width; ++x)
            pointers[x] = cells + x * height * 2;
        part->columns = pointers;
        part->column_count = width;
        part->row_count = height;
    }
    if(ps2_func_1D2140(grid) < 0 ||
       ps2_func_1D2320(grid, obstructions, 0, 0,
                       map->width - 1, map->height - 1) < 0) {
        path_grid_release(grid);
        return NULL;
    }
    return grid;
}

static uint8_t path_cache_source(const ps2_path_cache_owned_t *cache, size_t tile) {
    uint8_t terrain = cache->map->tiles[tile].terrain;
    if(terrain >= 0x7F)
        return 0xFF;
    return (uint8_t)(terrain | ((cache->obstructions->tiles[tile] >> 7) & 0x80));
}

static int path_cache_build(void *context, const float *costs,
                            int32_t cost_count, ps2_path_grid_view_t **out) {
    ps2_path_cache_owned_t *cache = context;
    const ps2_object_region_view_t *terrain = cache->view.terrain;
    for(size_t bank = 0; bank < terrain->cost_bank_count; ++bank) {
        ps2_path_grid_view_t *grid;
        int match = ps2_func_1D20D0(terrain->costs[bank], terrain->cost_count,
                                     costs, cost_count);
        if(match < 0)
            return -1;
        if(match == 0)
            continue;
        if((size_t)cache->view.count >= cache->view.item_count)
            return path_error("navigation cache slots exhausted");
        grid = path_grid_create(cache->map, cache->obstructions,
                                terrain->costs[bank], terrain->cost_count);
        if(grid == NULL)
            return -1;
        cache->items[cache->view.count++] = grid;
        ++ps2_navigation_source_version;
        /* The new grid is current everywhere; the older ones may not be. */
        for(size_t tile = 0; tile < (size_t)cache->map->width *
                                    (size_t)cache->map->height; ++tile) {
            uint8_t source = path_cache_source(cache, tile);
            if(cache->view.count == 1 || cache->built[tile] == source)
                cache->built[tile] = source;
            else
                cache->built[tile] = 0xFF;
        }
        *out = grid;
        return 1;
    }
    return 0;
}

ps2_path_cache_owned_t *ps2_path_cache_create(
            const ps2_scn_map_t *map, ps2_obstruction_grid_t *obstructions,
            const ps2_object_region_view_t *terrain) {
    ps2_path_cache_owned_t *cache;
    if(map == NULL || map->tiles == NULL || map->width < 1 || map->height < 1 ||
       map->width > 200 || map->height > 200 || obstructions == NULL ||
       obstructions->tiles == NULL || obstructions->width != map->width ||
       obstructions->height != map->height ||
       obstructions->tile_count < (size_t)map->width * (size_t)map->height ||
       terrain == NULL || terrain->costs == NULL || terrain->cost_count <= 0 ||
       terrain->cost_bank_count == 0 || terrain->cost_bank_count > INT32_MAX) {
        path_error("invalid navigation cache inputs");
        return NULL;
    }
    cache = calloc(1, sizeof(*cache));
    if(cache == NULL) {
        path_error("OOM allocating navigation cache");
        return NULL;
    }
    cache->items = calloc(terrain->cost_bank_count, sizeof(*cache->items));
    cache->built = malloc((size_t)map->width * (size_t)map->height);
    if(cache->built != NULL)
        memset(cache->built, 0xFF, (size_t)map->width * (size_t)map->height);
    if(cache->items == NULL || cache->built == NULL) {
        path_error("OOM allocating navigation cache slots");
        ps2_path_cache_release(cache);
        return NULL;
    }
    cache->view.items = cache->items;
    cache->view.item_count = terrain->cost_bank_count;
    cache->view.terrain = terrain;
    cache->obstructions = obstructions;
    cache->view.build = path_cache_build;
    cache->view.build_context = cache;
    cache->map = map;
    for(size_t bank = 0; bank < terrain->cost_bank_count; ++bank) {
        if(terrain->costs[bank] == NULL) {
            path_error("missing navigation terrain cost bank");
            ps2_path_cache_release(cache);
            return NULL;
        }
    }
    return cache;
}

/* The original rebuilds the 8x8 blocks around every obstruction change, even
 * when a walking unit rewrites the words with the same bit 4000. A rebuild
 * reads nothing but terrain and that bit, up to two tiles beyond the change
 * (one by 1D2320, one by 1D29F0), so it can be left out when none of them
 * differs from what the cells were built from. Only the cells off a map whose
 * sides are not multiples of 8 would tell: the original adds bit 20 to them
 * again on every rebuild, but no search or marking reaches them. */
/* Goes up with every change up to two tiles beyond the rectangle; 0 when it
 * is too large to ask. */
static uint32_t path_cache_version(int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    const int32_t left = (x0 < 2 ? 0 : x0 - 2) >> 4, right = (x1 + 2) >> 4;
    const int32_t top = (y0 < 2 ? 0 : y0 - 2) >> 4, bottom = (y1 + 2) >> 4;
    if(right > left + 1 || bottom > top + 1)
        return 0;
    /* No counter goes down: the sum is the same when none of them moved. */
    uint32_t version = ps2_navigation_source_version + ps2_navigation_part_version[top][left];
    if(right != left)
        version += ps2_navigation_part_version[top][right];
    if(bottom != top) {
        version += ps2_navigation_part_version[bottom][left];
        if(right != left)
            version += ps2_navigation_part_version[bottom][right];
    }
    return version;
}

static int path_cache_current(ps2_path_cache_owned_t *cache, int32_t x0, int32_t y0,
                              int32_t x1, int32_t y1) {
    int32_t width = cache->map->width, height = cache->map->height;
    uint32_t rectangle, slot, version;
    int current = 1;
    if(x0 > x1 || y0 > y1 || x0 < 0 || y0 < 0 || x1 >= width || y1 >= height)
        return 0;
    rectangle = (uint32_t)x0 | (uint32_t)y0 << 8 | (uint32_t)x1 << 16 | (uint32_t)y1 << 24;
    slot = rectangle * UINT32_C(2654435761) >> 22;
    version = path_cache_version(x0, y0, x1, y1);
    if(version != 0 && cache->known[slot].rectangle == rectangle &&
       cache->known[slot].version == version)
        return 1;
    const int32_t first = x0 < 2 ? 0 : x0 - 2;
    const int32_t count = (x1 + 2 < width ? x1 + 2 : width - 1) - first + 1;
    for(int32_t y = y0 < 2 ? 0 : y0 - 2; y <= y1 + 2 && y < height; ++y) {
        const size_t row = (size_t)y * (size_t)width + (size_t)first;
        const ps2_scn_tile_t *tile = &cache->map->tiles[row];
        const uint32_t *word = &cache->obstructions->tiles[row];
        uint8_t *built = &cache->built[row];
        for(int32_t x = 0; x < count; ++x) {
            const uint8_t terrain = tile[x].terrain;
            if(terrain < 0x7F && built[x] == (uint8_t)(terrain | ((word[x] >> 7) & 0x80)))
                continue;
            /* The rebuild below reaches only some of the cells around it. */
            built[x] = 0xFF;
            current = 0;
        }
    }
    if(current) {
        cache->known[slot].rectangle = rectangle;
        cache->known[slot].version = version;
        return 1;
    }
    for(int32_t y = (y0 < 2 ? 0 : y0 - 2) >> 4; y <= (y1 + 2) >> 4; ++y)
        for(int32_t x = first >> 4; x <= (x1 + 2) >> 4; ++x)
            ++ps2_navigation_part_version[y][x];
    /* The caller now rebuilds every cell that depends on the changed tiles. */
    for(int32_t y = y0; y <= y1; ++y)
        for(int32_t x = x0; x <= x1; ++x) {
            size_t tile = (size_t)y * (size_t)width + (size_t)x;
            cache->built[tile] = path_cache_source(cache, tile);
        }
    return 0;
}

int ps2_path_cache_changed(void *context, int32_t x0, int32_t y0,
                            int32_t x1, int32_t y1) {
    ps2_path_cache_owned_t *cache = context;
    if(cache == NULL)
        return path_error("missing navigation cache update context");
    if(cache->view.count == 0)
        return 1;
    if(path_cache_current(cache, x0, y0, x1, y1))
        return 1;
    for(int32_t i = 0; i < cache->view.count; ++i)
        if(ps2_func_1D2320(cache->items[i], cache->obstructions,
                            x0, y0, x1, y1) < 0)
            return -1;
    return 1;
}

static int32_t path_grid_shift(int32_t value, int32_t level) {
    uint32_t shift = (uint32_t)level & 31;
    return value >= 0 ? (int32_t)((uint32_t)value >> shift) :
                       -1 - (int32_t)(~(uint32_t)value >> shift);
}

static int path_grid_bounds(const ps2_path_grid_view_t *self, int32_t level,
                             int32_t x, int32_t y) {
    if(self == NULL)
        return path_error("missing original navigation query bounds");
    if(x < path_grid_shift(self->bounds[0], level) ||
       y < path_grid_shift(self->bounds[1], level) ||
       x > path_grid_shift(self->bounds[2], level) ||
       y > path_grid_shift(self->bounds[3], level))
        return 0;
    return 1;
}

static int path_grid_cell(const ps2_path_grid_view_t *self, int32_t level,
                           int32_t x, int32_t y, uint8_t **out) {
    const ps2_path_grid_level_t *grid;
    if(self == NULL || level < 0 || level >= 4)
        return path_error("missing/outside original navigation hierarchy level");
    grid = &self->levels[level];
    if(x < 0 || y < 0 || (size_t)x >= grid->column_count || (size_t)y >= grid->row_count ||
       grid->columns == NULL || grid->columns[x] == NULL)
        return path_error("original navigation cell outside borrowed column backing");
    *out = grid->columns[x] + (size_t)y * 2;
    return 1;
}

static void path_grid_query_bounds(ps2_path_grid_view_t *self,
                                    int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    self->bounds[0] = x0 < 0 ? 0 : x0;
    self->bounds[1] = y0 < 0 ? 0 : y0;
    self->bounds[2] = x1 >= self->width ? self->last_x : x1;
    self->bounds[3] = y1 >= self->height ? self->last_y : y1;
}

int ps2_func_1D21B0(ps2_path_grid_view_t *self, int32_t level, int32_t x, int32_t y) {
    uint8_t *cell;
    level = (uint8_t)level;
    if(path_grid_cell(self, level, x, y, &cell) < 0)
        return -1;
    cell[1] = 0;
    cell[0] = 0;
    if(level > 0) {
        x = (int32_t)((uint32_t)x << 1);
        y = (int32_t)((uint32_t)y << 1);
        for(unsigned child = 0; child < 4; ++child) {
            int outside = ps2_func_1D21B0(self, level - 1,
                            (int32_t)((uint32_t)x + (child & 1)),
                            (int32_t)((uint32_t)y + (child >> 1)));
            if(outside < 0)
                return -1;
            if(outside != 0)
                cell[1] = (uint8_t)(cell[1] + (1u << child));
        }
    } else if(x >= self->width || y >= self->height)
        cell[1] = (uint8_t)(cell[1] + 15);
    return (cell[1] & 15) == 15;
}

int ps2_func_1D2140(ps2_path_grid_view_t *self) {
    if(self == NULL)
        return path_error("missing original navigation initialization grid");
    for(int32_t x = self->initialization_last[0]; x >= 0; --x)
        for(int32_t y = self->initialization_last[1]; y >= 0; --y)
            if(ps2_func_1D21B0(self, 3, x, y) < 0)
                return -1;
    return 1;
}

static int path_grid_source_open(const ps2_path_grid_view_t *self,
                                  const ps2_obstruction_grid_t *world, int32_t x, int32_t y) {
    const ps2_scn_map_t *map;
    size_t index;
    if(self == NULL || (map = self->source_map) == NULL || map->tiles == NULL ||
       map->width <= 0 || map->height <= 0 || x < 0 || y < 0 ||
       x >= map->width || y >= map->height ||
       (size_t)map->width > SIZE_MAX / (size_t)map->height / sizeof(*map->tiles))
        return path_error("missing/outside original navigation terrain tile backing");
    index = map->tiles[(size_t)y * (size_t)map->width + (size_t)x].terrain;
    if(self->costs == NULL || index >= self->cost_storage_count)
        return path_error("original navigation terrain cost outside physical backing");
    if(self->costs[index] <= 0.0f)
        return 0;
    if(world == NULL || world->tiles == NULL || world->width <= 0 || world->height <= 0 ||
       x >= world->width || y >= world->height ||
       (size_t)world->width > SIZE_MAX / (size_t)world->height)
        return path_error("missing/outside original navigation world obstruction backing");
    index = (size_t)y * (size_t)world->width + (size_t)x;
    if(index >= world->tile_count)
        return path_error("original navigation obstruction word outside physical backing");
    return (world->tiles[index] & UINT32_C(0x4000)) == 0;
}

int ps2_func_1D29F0(ps2_path_grid_view_t *self, const ps2_obstruction_grid_t *world,
                    int32_t x, int32_t y, uint8_t *byte0) {
    int open;
    if(byte0 == NULL)
        return path_error("missing original navigation direction output");
    open = path_grid_source_open(self, world, x, y);
    if(open < 0)
        return -1;
    *byte0 = 0;
    if(open == 0)
        return 1;
    for(unsigned direction = 0; direction < 4; ++direction) {
        int32_t nx = x, ny = y;
        uint8_t bit;
        if(direction == 0) {
            if(x <= 0) continue;
            --nx;
            bit = 2;
        } else if(direction == 1) {
            if(y <= 0) continue;
            --ny;
            bit = 1;
        } else if(direction == 2) {
            if(x >= self->last_x) continue;
            ++nx;
            bit = 4;
        } else {
            if(y >= self->last_y) continue;
            ++ny;
            bit = 8;
        }
        open = path_grid_source_open(self, world, nx, ny);
        if(open < 0)
            return -1;
        if(open != 0)
            *byte0 = (uint8_t)(*byte0 + bit);
    }
    return 1;
}

int ps2_func_1D2460(ps2_path_grid_view_t *self, const ps2_obstruction_grid_t *world,
                    int32_t level, int32_t x, int32_t y, uint8_t *byte0, uint8_t *byte1) {
    uint8_t *cell;
    level = (uint8_t)level;
    if(byte0 == NULL || byte1 == NULL)
        return path_error("missing original navigation reconstruction outputs");
    if(path_grid_cell(self, level, x, y, &cell) < 0)
        return -1;
    if(level == 0) {
        cell[1] &= 15;
        if(path_grid_bounds(self, 0, x, y) != 0 &&
           ps2_func_1D29F0(self, world, x, y, cell) < 0)
            return -1;
    } else {
        uint8_t directions[4] = {0}, flags[4] = {0}, labels[4];
        uint8_t value, mask;
        int has_outside = (cell[1] & 15) != 0, split = 0;
        unsigned links = 0;
        x = (int32_t)((uint32_t)x << 1);
        y = (int32_t)((uint32_t)y << 1);
        for(unsigned child = 0; child < 4; ++child) {
            if(has_outside && (cell[1] & (1u << child)) != 0)
                continue;
            if(ps2_func_1D2460(self, world, level - 1,
                    (int32_t)((uint32_t)x + (child & 1)),
                    (int32_t)((uint32_t)y + (child >> 1)),
                    directions + child, flags + child) < 0)
                return -1;
        }
        value = ((directions[0] | directions[1]) & 1) +
                ((directions[0] | directions[2]) & 2) +
                ((directions[1] | directions[3]) & 4) +
                ((directions[2] | directions[3]) & 8);
        mask = cell[1] & 15;
        for(unsigned child = 0; child < 4; ++child)
            split |= (flags[child] & 0x40) != 0;
        if(!split) {
            for(unsigned child = 0; child < 4; ++child)
                labels[child] = directions[child] != 0 ? child + 1 : 0;
            if(directions[0] & 4) { labels[1] = labels[0]; ++links; }
            if(directions[1] & 8) { labels[3] = labels[1]; ++links; }
            if(directions[3] & 2) { labels[2] = labels[3]; ++links; }
            if(directions[2] & 1) { labels[0] = labels[2]; ++links; }
            if(directions[0] & 4) labels[1] = labels[0];
            if(directions[1] & 8) labels[3] = labels[1];
            /* The original splits a three-link cycle even when labels agree. */
            split = links == 3;
            if(!split) {
                uint8_t previous = 0;
                for(unsigned child = 0; child < 4; ++child) {
                    if(labels[child] == 0) continue;
                    if(previous != 0 && previous != labels[child])
                        split = 1;
                    previous = labels[child];
                }
            }
        }
        if(split) mask = (uint8_t)(mask + 0x40);
        else if(level == 3) mask = (uint8_t)(mask + 0x20);
        if(mask & 0x40) {
            for(unsigned child = 0; child < 4; ++child) {
                uint8_t *child_cell;
                if((flags[child] & 0x60) != 0)
                    continue;
                if(path_grid_cell(self, level - 1,
                        (int32_t)((uint32_t)x + (child & 1)),
                        (int32_t)((uint32_t)y + (child >> 1)), &child_cell) < 0)
                    return -1;
                child_cell[1] = (uint8_t)(child_cell[1] + 0x20);
            }
        }
        cell[1] = mask;
        cell[0] = value;
    }
    *byte0 = cell[0];
    *byte1 = cell[1];
    return 1;
}

int ps2_func_1D2320(ps2_path_grid_view_t *self, const ps2_obstruction_grid_t *world,
                    int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    uint8_t byte0 = 0, byte1 = 0;
    int32_t first_y, last_x, last_y;
    if(self == NULL)
        return path_error("missing original navigation reconstruction grid");
    if(x1 < x0) { int32_t swap = x0; x0 = x1; x1 = swap; }
    if(y1 < y0) { int32_t swap = y0; y0 = y1; y1 = swap; }
    x0 = (int32_t)((uint32_t)x0 - 1);
    y0 = (int32_t)((uint32_t)y0 - 1);
    x1 = (int32_t)((uint32_t)x1 + 1);
    y1 = (int32_t)((uint32_t)y1 + 1);
    path_grid_query_bounds(self, x0, y0, x1, y1);
    first_y = path_grid_shift(self->bounds[1], 3);
    last_x = path_grid_shift(self->bounds[2], 3);
    last_y = path_grid_shift(self->bounds[3], 3);
    for(int32_t x = path_grid_shift(self->bounds[0], 3); x <= last_x;
        x = (int32_t)((uint32_t)x + 1))
        for(int32_t y = first_y; y <= last_y; y = (int32_t)((uint32_t)y + 1))
            if(ps2_func_1D2460(self, world, 3, x, y, &byte0, &byte1) < 0)
                return -1;
    return 1;
}

int ps2_func_1D3440(ps2_path_grid_view_t *self, int32_t level,
                    int32_t x, int32_t y, int32_t enable) {
    uint8_t *cell;
    if(path_grid_cell(self, level, x, y, &cell) < 0)
        return -1;
    if((cell[1] & 0x20) != 0) {
        int inside = path_grid_bounds(self, level, x, y);
        if(inside <= 0)
            return inside < 0 ? -1 : 1;
        if(enable != 0)
            cell[0] |= 0x20;
        else
            cell[0] &= 0xDF;
        return 1;
    }
    if(level <= 0)
        return 1;
    x = (int32_t)((uint32_t)x << 1);
    y = (int32_t)((uint32_t)y << 1);
    if(ps2_func_1D3440(self, level - 1, x, y, enable) < 0 ||
       ps2_func_1D3440(self, level - 1, (int32_t)((uint32_t)x + 1), y, enable) < 0 ||
       ps2_func_1D3440(self, level - 1, (int32_t)((uint32_t)x + 1),
                       (int32_t)((uint32_t)y + 1), enable) < 0 ||
       ps2_func_1D3440(self, level - 1, x, (int32_t)((uint32_t)y + 1), enable) < 0)
        return -1;
    return 1;
}

int ps2_func_1D3310(ps2_path_grid_view_t *self, int32_t x0, int32_t y0,
                    int32_t x1, int32_t y1, int32_t enable) {
    int32_t low_x, low_y, high_x, high_y;
    if(self == NULL)
        return path_error("missing original navigation rectangle view");
    if(x1 < x0) {
        int32_t temporary = x0;
        x0 = x1;
        x1 = temporary;
    }
    if(y1 < y0) {
        int32_t temporary = y0;
        y0 = y1;
        y1 = temporary;
    }
    path_grid_query_bounds(self, x0, y0, x1, y1);
    low_y = path_grid_shift(self->bounds[1], 3);
    high_x = path_grid_shift(self->bounds[2], 3);
    high_y = path_grid_shift(self->bounds[3], 3);
    low_x = path_grid_shift(self->bounds[0], 3);
    for(int32_t x = low_x; x <= high_x; ++x) {
        for(int32_t y = low_y; y <= high_y; ++y) {
            if(ps2_func_1D3440(self, 3, x, y, enable) < 0)
                return -1;
        }
    }
    return 1;
}

int ps2_func_1D40E0(const ps2_path_grid_view_t *self, int32_t level,
                    int32_t x, int32_t y, float center_x, float center_y,
                    float extent, float radius) {
    int inside = path_grid_bounds(self, level, x, y);
    uint32_t shift = (uint32_t)level & 31;
    int32_t min_x, min_y, max_x, max_y;
    if(inside <= 0)
        return inside;
    min_x = (int32_t)((uint32_t)x << shift);
    min_y = (int32_t)((uint32_t)y << shift);
    max_x = (int32_t)((((uint32_t)x + 1) << shift) - 1);
    max_y = (int32_t)((((uint32_t)y + 1) << shift) - 1);
    radius = radius + 0.5f;
    center_x = center_x - 0.5f;
    center_y = center_y - 0.5f;
    for(int32_t tx = min_x; tx <= max_x; tx = (int32_t)((uint32_t)tx + 1)) {
        float tile_x = (float)tx;
        for(int32_t ty = min_y; ty <= max_y; ty = (int32_t)((uint32_t)ty + 1)) {
            uint8_t *cell;
            float dx, dy;
            if(path_grid_cell(self, 0, tx, ty, &cell) < 0)
                return -1;
            if(cell[0] == 0)
                continue;
            dx = tile_x - center_x;
            if(dx < 0.0f)
                dx = -dx;
            dx = dx <= extent ? 0.0f : dx - extent;
            if(!(dx <= radius))
                continue;
            dy = (float)ty - center_y;
            if(dy < 0.0f)
                dy = -dy;
            dy = dy <= extent ? 0.0f : dy - extent;
            if(!(dy <= radius))
                continue;
            volatile float xx = dx * dx;
            volatile float yy = dy * dy;
            if(sqrtf(xx + yy) <= radius)
                return 1;
        }
    }
    return 0;
}

int32_t ps2_func_1D3EB0(ps2_path_grid_view_t *self, int32_t level,
                        int32_t x, int32_t y, float center_x, float center_y,
                        float extent, float radius, int32_t enable) {
    uint8_t *cell;
    int inside = path_grid_bounds(self, level, x, y);
    int32_t changed = 0;
    if(inside <= 0)
        return inside;
    if(path_grid_cell(self, level, x, y, &cell) < 0)
        return -1;
    if((cell[1] & 0x20) != 0) {
        int eligible = ps2_func_1D40E0(self, level, x, y, center_x, center_y, extent, radius);
        if(eligible <= 0)
            return eligible;
        if((enable != 0) == ((cell[1] & 0x10) != 0))
            return 0;
        cell[1] ^= 0x10;
        return 1;
    }
    if(level <= 0)
        return 0;
    x = (int32_t)((uint32_t)x << 1);
    y = (int32_t)((uint32_t)y << 1);
    for(unsigned corner = 0; corner < 4; ++corner) {
        int32_t count = ps2_func_1D3EB0(self, level - 1,
                         (int32_t)((uint32_t)x + (corner & 1)),
                         (int32_t)((uint32_t)y + (corner >> 1)),
                         center_x, center_y, extent, radius, enable);
        if(count < 0)
            return -1;
        changed += count;
    }
    return changed;
}

int ps2_func_1D3C70(ps2_path_grid_view_t *self, int32_t enable,
                    float x, float y, float extent, float radius) {
    float span = radius + extent;
    uint32_t changed = 0;
    int32_t x0 = ps2_func_123350(x - span), y0 = ps2_func_123350(y - span);
    int32_t x1 = ps2_func_123350(x + span), y1 = ps2_func_123350(y + span);
    int32_t low_x, low_y, high_x, high_y;
    if(self == NULL)
        return path_error("missing original navigation radius view");
    path_grid_query_bounds(self, x0, y0, x1, y1);
    low_y = path_grid_shift(self->bounds[1], 3);
    high_x = path_grid_shift(self->bounds[2], 3);
    high_y = path_grid_shift(self->bounds[3], 3);
    self->center[0] = ps2_func_123350(x);
    self->center[1] = ps2_func_123350(y);
    low_x = path_grid_shift(self->bounds[0], 3);
    for(int32_t tx = low_x; tx <= high_x; ++tx) {
        for(int32_t ty = low_y; ty <= high_y; ++ty) {
            int32_t count = ps2_func_1D3EB0(self, 3, tx, ty, x, y, extent, radius, enable);
            if(count < 0)
                return -1;
            changed += (uint32_t)count;
        }
    }
    if(changed != 0)
        return 1;
    for(int32_t level = 3; level >= 0; --level) {
        uint8_t *cell;
        if(path_grid_cell(self, level, path_grid_shift(self->center[0], level),
                           path_grid_shift(self->center[1], level), &cell) < 0)
            return -1;
        if((cell[1] & 0x20) != 0) {
            if(enable != 0)
                cell[1] |= 0x10;
            else
                cell[1] &= 0xEF;
            break;
        }
    }
    return 1;
}

int ps2_func_1D42A0(ps2_path_search_node_t **head,
                    ps2_path_search_node_t *node, int32_t flag) {
    ps2_path_search_node_t **link;
    if(node == NULL)
        return 1;
    if(head == NULL)
        return path_error("missing original navigation list head");
    if(flag != 0) {
        node->next = *head;
        *head = node;
        return 1;
    }
    link = head;
    if(*link != NULL) {
        float total = node->total;
        do {
            ps2_path_search_node_t *current = *link;
            if(current->total < total)
                link = &current->next;
            else {
                node->next = current;
                *link = node;
                return 1;
            }
        } while(*link != NULL);
    }
    if(*link == NULL)
        *link = node;
    return 1;
}

int ps2_func_1D4330(ps2_path_grid_view_t *self, int32_t x, int32_t y, int32_t level,
                    float cost, float estimate, ps2_path_search_node_t *parent,
                    int32_t direction, int32_t start_x, int32_t start_y,
                    ps2_path_search_node_t **out) {
    ps2_path_search_node_t *node;
    uint8_t *cell;
    if(out == NULL)
        return path_error("missing original navigation constructor output");
    *out = NULL;
    if(self == NULL)
        return path_error("missing original navigation free-node owner");
    node = self->free_nodes;
    if(node != NULL)
        self->free_nodes = node->next;
    else {
        node = malloc(sizeof(*node));
        if(node == NULL)
            return path_error("original navigation node allocation failed");
    }
    *out = node;
    node->x = x;
    node->y = y;
    node->level = level;
    node->cost = cost;
    node->total = estimate + cost;
    node->parent = parent;
    node->direction = (uint8_t)direction;
    if(path_grid_cell(self, level, x, y, &cell) < 0)
        return -1;
    node->cell = cell;
    node->start_x = start_x;
    node->start_y = start_y;
    node->next = NULL;
    return 1;
}

int ps2_func_1D4E00(const ps2_path_grid_view_t *self, int32_t target_x, int32_t target_y,
                    int32_t level, int32_t child_x, int32_t child_y, int32_t *out) {
    int32_t dx = (int32_t)((uint32_t)target_x - (uint32_t)child_x);
    int32_t dy = (int32_t)((uint32_t)target_y - (uint32_t)child_y);
    uint8_t *cell;
    if(out == NULL)
        return path_error("missing original navigation child-cost output");
    if(dx < 0)
        dx = 0;
    if(dy < 0)
        dy = 0;
    if(path_grid_cell(self, level, child_x, child_y, &cell) < 0)
        return -1;
    *out = (cell[1] & 0x0F) == 0x0F || cell[0] == 0 ? -1 :
             (int32_t)((uint32_t)dx + (uint32_t)dy);
    return 1;
}

int ps2_func_1D4C20(const ps2_path_grid_view_t *self, const ps2_path_search_node_t *node,
                    int32_t *out_x, int32_t *out_y, int32_t target_x, int32_t target_y) {
    int32_t level, x, y;
    if(node == NULL)
        return path_error("missing original navigation target node");
    level = node->level;
    if(level == 0) {
        if(out_x == NULL)
            return path_error("missing original navigation target x output");
        *out_x = node->x;
        if(out_y == NULL)
            return path_error("missing original navigation target y output");
        *out_y = node->y;
        return 1;
    }
    x = node->x;
    y = node->y;
    while(level > 0) {
        int32_t costs[4], best = 99999, chosen = -1;
        int32_t tx = path_grid_shift(target_x, level - 1);
        int32_t ty = path_grid_shift(target_y, level - 1);
        x = (int32_t)((uint32_t)x << 1);
        y = (int32_t)((uint32_t)y << 1);
        for(unsigned child = 0; child < 4; ++child) {
            if(ps2_func_1D4E00(self, tx, ty, level - 1,
                              (int32_t)((uint32_t)x + (child >> 1)),
                              (int32_t)((uint32_t)y + (child & 1)), &costs[child]) < 0)
                return -1;
        }
        for(int32_t child = 0; child < 4; ++child) {
            if(costs[child] >= 0 && costs[child] < best) {
                best = costs[child];
                chosen = child;
            }
        }
        if(chosen >= 0) {
            x = (int32_t)((uint32_t)x + ((uint32_t)chosen >> 1));
            y = (int32_t)((uint32_t)y + ((uint32_t)chosen & 1));
        }
        --level;
    }
    if(out_x == NULL)
        return path_error("missing original navigation target x output");
    *out_x = x;
    if(out_y == NULL)
        return path_error("missing original navigation target y output");
    *out_y = y;
    return 1;
}

static int32_t path_grid_left(int32_t value, int32_t level) {
    return (int32_t)((uint32_t)value << ((uint32_t)level & 31));
}

static int32_t path_grid_project(int32_t origin, int32_t delta,
                                  int32_t margin, int32_t denominator) {
    int32_t product, quotient;
    if(margin == 0 || denominator == 0)
        return origin;
    product = (int32_t)((uint32_t)delta * (uint32_t)margin);
    quotient = product == INT32_MIN && denominator == -1 ? INT32_MIN : product / denominator;
    return (int32_t)((uint32_t)origin + (uint32_t)quotient);
}

static int path_grid_scan_edge(const ps2_path_grid_view_t *self, int horizontal,
                                int32_t first, int32_t last, int32_t step,
                                int32_t fixed, uint8_t direction, int32_t *chosen) {
    for(int32_t pos = first; step > 0 ? pos <= last : pos >= last;
        pos = (int32_t)((uint32_t)pos + (uint32_t)step)) {
        uint8_t *cell;
        if(path_grid_cell(self, 0, horizontal ? pos : fixed,
                           horizontal ? fixed : pos, &cell) < 0)
            return -1;
        if((cell[0] & direction) != 0) {
            *chosen = pos;
            return 1;
        }
    }
    return 0;
}

static int path_grid_nearest_edge(const ps2_path_grid_view_t *self, int horizontal,
                                   int32_t pos, int32_t low, int32_t high, int32_t fixed,
                                   int32_t reverse_fixed, uint8_t direction, int32_t *chosen) {
    int32_t forward = pos, budget = 99999;
    int found = path_grid_scan_edge(self, horizontal, pos, high, 1, fixed, direction, &forward);
    if(found < 0)
        return -1;
    if(found != 0) {
        *chosen = forward;
        budget = (int32_t)((uint32_t)forward - (uint32_t)pos);
    }
    while(pos >= low && budget > 0) {
        uint8_t *cell;
        if(path_grid_cell(self, 0, horizontal ? pos : reverse_fixed,
                           horizontal ? reverse_fixed : pos, &cell) < 0)
            return -1;
        if((cell[0] & direction) != 0) {
            *chosen = pos;
            break;
        }
        pos = (int32_t)((uint32_t)pos - 1);
        --budget;
    }
    return 1;
}

int ps2_func_1D4440(const ps2_path_grid_view_t *self, const ps2_path_search_node_t *node,
                    int32_t *out_x, int32_t *out_y, int32_t previous_x, int32_t previous_y,
                    int32_t target_x, int32_t target_y) {
    const ps2_path_search_node_t *finer;
    int32_t level, own_level, low, high, fixed, projected, margin, chosen = -1;
    int32_t dx = (int32_t)((uint32_t)previous_x - (uint32_t)target_x);
    int32_t dy = (int32_t)((uint32_t)previous_y - (uint32_t)target_y);
    uint8_t direction;
    int horizontal, result;
    if(node == NULL)
        return path_error("missing original navigation edge node");
    if(node->parent == NULL)
        return 0;
    finer = node->parent->level < node->level ? node->parent : node;
    level = finer->level;
    own_level = node->level;
    direction = node->direction;
    horizontal = direction == 1 || direction == 8;
    if(horizontal) {
        int32_t bottom = (int32_t)((uint32_t)path_grid_left(
                                    (int32_t)((uint32_t)node->y + 1), own_level) - 1);
        if(self == NULL)
            return path_error("missing original navigation edge stored limits");
        low = path_grid_left(finer->x, level);
        high = (int32_t)((uint32_t)path_grid_left(
                          (int32_t)((uint32_t)finer->x + 1), level) - 1);
        if(high > self->last_x)
            high = self->last_x;
        if(bottom > self->last_y)
            bottom = self->last_y;
        fixed = direction == 1 ? path_grid_left(node->y, own_level) : bottom;
        margin = (int32_t)((uint32_t)fixed - (uint32_t)target_y);
        if(direction == 1 ? target_y < fixed : fixed < target_y)
            margin = 0;
        projected = path_grid_project(target_x, dx, margin, dy);
    } else {
        int32_t right = (int32_t)((uint32_t)path_grid_left(
                                   (int32_t)((uint32_t)node->x + 1), own_level) - 1);
        low = path_grid_left(finer->y, level);
        high = (int32_t)((uint32_t)path_grid_left(
                          (int32_t)((uint32_t)finer->y + 1), level) - 1);
        fixed = direction == 2 ? path_grid_left(node->x, own_level) : right;
        margin = (int32_t)((uint32_t)fixed - (uint32_t)target_x);
        if(direction == 2 ? target_x < fixed : fixed < target_x)
            margin = 0;
        projected = path_grid_project(target_y, dy, margin, dx);
    }
    if(projected <= low)
        result = path_grid_scan_edge(self, horizontal, low, high, 1, fixed, direction, &chosen);
    else if(projected >= high)
        result = path_grid_scan_edge(self, horizontal, high, low, -1, fixed, direction, &chosen);
    else
        result = path_grid_nearest_edge(self, horizontal, projected, low, high,
                                         fixed, fixed, direction, &chosen);
    if(result < 0)
        return -1;
    if(out_x == NULL)
        return path_error("missing original navigation edge x output");
    *out_x = horizontal ? chosen : fixed;
    if(out_y == NULL)
        return path_error("missing original navigation edge y output");
    *out_y = horizontal ? fixed : chosen;
    return 1;
}

int ps2_func_1D48B0(const ps2_path_grid_view_t *self, const ps2_path_search_node_t *node,
                    int32_t *out_x, int32_t *out_y) {
    const ps2_path_search_node_t *finer;
    int32_t level, base_x, base_y, low = 0, high = 0;
    uint8_t direction;
    int horizontal;
    if(node == NULL)
        return path_error("missing original navigation portal node");
    if(node->parent == NULL)
        return 0;
    finer = node->parent->level < node->level ? node->parent : node;
    level = finer->level;
    base_x = finer->x;
    base_y = finer->y;
    direction = node->direction;
    horizontal = direction == 1 || direction == 8;
    if(horizontal) {
        if(out_x == NULL)
            return path_error("missing original navigation portal x output");
        *out_x = path_grid_left(base_x, level);
        if(level > 0) {
            low = *out_x;
            high = (int32_t)((uint32_t)low + (uint32_t)path_grid_left(1, level) - 1);
            *out_x = (int32_t)((uint32_t)low + (uint32_t)path_grid_left(1, level - 1));
        }
        int32_t y = node->y, own_level = node->level;
        int32_t fixed = direction == 1 ? path_grid_left(y, own_level) :
                            (int32_t)((uint32_t)path_grid_left(
                              (int32_t)((uint32_t)y + 1), own_level) - 1);
        if(out_y == NULL)
            return path_error("missing original navigation portal y output");
        *out_y = fixed;
    } else if(direction == 2 || direction == 4) {
        if(out_y == NULL)
            return path_error("missing original navigation portal y output");
        *out_y = path_grid_left(base_y, level);
        if(level > 0) {
            low = *out_y;
            high = (int32_t)((uint32_t)low + (uint32_t)path_grid_left(1, level) - 1);
            *out_y = (int32_t)((uint32_t)low + (uint32_t)path_grid_left(1, level - 1));
        }
        int32_t x = node->x, own_level = node->level;
        int32_t fixed = direction == 2 ? path_grid_left(x, own_level) :
                            (int32_t)((uint32_t)path_grid_left(
                              (int32_t)((uint32_t)x + 1), own_level) - 1);
        if(out_x == NULL)
            return path_error("missing original navigation portal x output");
        *out_x = fixed;
    }
    if(level > 0) {
        int32_t pos, fixed, chosen, reverse_fixed;
        if(out_x == NULL || out_y == NULL)
            return path_error("missing original navigation portal search outputs");
        pos = horizontal ? *out_x : *out_y;
        fixed = horizontal ? *out_y : *out_x;
        chosen = pos;
        /* 1D4B90 pins the reverse vertical column to initial y, not fixed x. */
        reverse_fixed = horizontal ? fixed : pos;
        if(path_grid_nearest_edge(self, horizontal, pos, low, high,
                                    fixed, reverse_fixed, direction, &chosen) < 0)
            return -1;
        if(horizontal)
            *out_x = chosen;
        else
            *out_y = chosen;
    }
    if(out_x == NULL)
        return path_error("missing original navigation portal x clamp output");
    int32_t x = *out_x;
    if(self == NULL)
        return path_error("missing original navigation portal stored limits");
    if(x > self->last_x)
        *out_x = self->last_x;
    int32_t last_y = self->last_y;
    if(out_y == NULL)
        return path_error("missing original navigation portal y clamp output");
    if(*out_y > last_y)
        *out_y = last_y;
    return 1;
}

static float path_grid_distance(int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    uint32_t dx = (uint32_t)x0 - (uint32_t)x1;
    uint32_t dy = (uint32_t)y0 - (uint32_t)y1;
    return sqrtf((float)(int32_t)(dx * dx + dy * dy));
}

int ps2_func_1D3880(ps2_path_grid_view_t *self, int32_t level, int32_t x, int32_t y,
                    float cost, ps2_path_search_node_t *parent, int32_t direction,
                    ps2_path_search_node_t **out) {
    uint8_t *cell, mask = (uint8_t)direction;
    if(out == NULL)
        return path_error("missing original navigation expansion output");
    *out = NULL;
    if(path_grid_cell(self, level, x, y, &cell) < 0)
        return -1;
    if((cell[0] & mask) == 0)
        return 0;
    if((cell[1] & 0x20) != 0) {
        ps2_path_search_node_t *created;
        int32_t point_x = x, point_y = y, from_x, from_y;
        int shortcut = 0;
        float estimate;
        if((cell[0] & 0x20) != 0)
            return 0;
        if(level > 0) {
            int32_t half = path_grid_left(1, level - 1);
            point_x = (int32_t)((uint32_t)path_grid_left(x, level) + (uint32_t)half);
            point_y = (int32_t)((uint32_t)path_grid_left(y, level) + (uint32_t)half);
        }
        if(parent == NULL)
            return path_error("missing original navigation expansion predecessor");
        if(parent->parent != NULL && parent->f29 == 0)
            shortcut = mask == 2 || mask == 4 ?
                         parent->direction == 1 || parent->direction == 8 :
                         parent->direction == 2 || parent->direction == 4;
        if(shortcut) {
            volatile float scaled = parent->parent->cost * 1.1f;
            cost = scaled;
            from_x = parent->parent->start_x;
            from_y = parent->parent->start_y;
        } else {
            from_x = parent->start_x;
            from_y = parent->start_y;
        }
        cost = cost + path_grid_distance(from_x, from_y, point_x, point_y);
        estimate = path_grid_distance(self->center[0], self->center[1], point_x, point_y);
        if(ps2_func_1D4330(self, x, y, level, cost, estimate, parent, direction,
                           point_x, point_y, &created) < 0) {
            *out = created;
            return -1;
        }
        if(ps2_func_1D42A0(&self->open_nodes, created, 0) < 0) {
            *out = created;
            return -1;
        }
        created->f29 = (uint8_t)shortcut;
        if((cell[0] & 0x10) == 0)
            cell[0] = (uint8_t)(cell[0] + 0x10);
        if((cell[1] & 0x10) != 0) {
            *out = created;
            return 1;
        }
        return 0;
    }
    if((cell[1] & 0x40) != 0) {
        x = (int32_t)((uint32_t)x << 1);
        y = (int32_t)((uint32_t)y << 1);
        for(unsigned child = 0; child < 4; ++child) {
            uint8_t edge = (child & 1 ? 4 : 2) | (child & 2 ? 8 : 1);
            if((mask & edge) != 0) {
                int status = ps2_func_1D3880(self, level - 1,
                               (int32_t)((uint32_t)x + (child & 1)),
                               (int32_t)((uint32_t)y + (child >> 1)),
                               cost, parent, direction, out);
                if(status != 0)
                    return status;
            }
        }
        return 0;
    }
    return ps2_func_1D3880(self, level + 1, path_grid_shift(x, 1),
                           path_grid_shift(y, 1), cost, parent, direction, out);
}

int ps2_func_1D35C0(ps2_path_grid_view_t *self, int32_t level, int32_t x, int32_t y,
                    int32_t start_x, int32_t start_y, ps2_path_search_node_t **out) {
    static const uint8_t edges[4] = {2, 4, 1, 8}, directions[4] = {4, 2, 8, 1};
    static const int8_t dx[4] = {-1, 1, 0, 0}, dy[4] = {0, 0, -1, 1};
    ps2_path_search_node_t *start;
    uint8_t *cell;
    float estimate;
    if(out == NULL)
        return path_error("missing original navigation search output");
    *out = NULL;
    if(path_grid_cell(self, level, x, y, &cell) < 0)
        return -1;
    if(cell[0] == 0)
        return 0;
    estimate = path_grid_distance(self->center[0], self->center[1], start_x, start_y);
    if(ps2_func_1D4330(self, x, y, level, 0.0f, estimate, NULL, 0, start_x, start_y, &start) < 0) {
        *out = start;
        return -1;
    }
    if(ps2_func_1D42A0(&self->open_nodes, start, 0) < 0) {
        *out = start;
        return -1;
    }
    cell = start->cell;
    if((cell[1] & 0x10) != 0) {
        *out = start;
        return 1;
    }
    cell[0] = (uint8_t)(cell[0] + 0x10);
    self->best_distance = 999999.0f;
    self->best_node = NULL;
    while(self->open_nodes != NULL) {
        ps2_path_search_node_t *current = self->open_nodes;
        uint8_t flags;
        float remaining;
        cell = current->cell;
        if(cell == NULL)
            return path_error("missing original navigation queued cell");
        flags = cell[0];
        self->open_nodes = current->next;
        if(ps2_func_1D42A0(&self->closed_nodes, current, 1) < 0)
            return -1;
        if((flags & 0x20) != 0)
            continue;
        cell[0] = (uint8_t)(cell[0] + 0x20);
        remaining = current->total - current->cost;
        if(remaining < self->best_distance) {
            self->best_node = current;
            self->best_distance = remaining;
        }
        for(unsigned edge = 0; edge < 4; ++edge) {
            if((flags & edges[edge]) != 0) {
                int status = ps2_func_1D3880(self, current->level,
                                (int32_t)((uint32_t)current->x + (uint32_t)dx[edge]),
                                (int32_t)((uint32_t)current->y + (uint32_t)dy[edge]),
                                current->cost, current, directions[edge], out);
                if(status != 0)
                    return status;
            }
        }
    }
    return 0;
}

int ps2_func_1D2DE0(ps2_path_grid_view_t *self, ps2_path_node_t *node,
                    int32_t rectangle_count, const int32_t (*rectangles)[4], size_t backing_count,
                    float start_x, float start_y, float target_x, float target_y,
                    float extent, float radius, ps2_path_search_node_t **detached) {
    int32_t sx = ps2_func_123350(start_x), sy = ps2_func_123350(start_y);
    int32_t tx = ps2_func_123350(target_x), ty = ps2_func_123350(target_y);
    ps2_path_search_node_t *selected = NULL;
    uint8_t *cell;
    float point[3] = {0, 0, 0};
    int32_t cx = 0, cy = 0;
    int result;
    if(detached == NULL)
        return path_error("missing original navigation route recovery output");
    *detached = NULL;
    for(int32_t i = 0; i < rectangle_count; ++i) {
        if(rectangles == NULL || (size_t)i >= backing_count)
            return path_error("original navigation rectangle outside borrowed backing");
        if(ps2_func_1D3310(self, rectangles[i][0], rectangles[i][1], rectangles[i][2],
                           rectangles[i][3], 1) < 0)
            return -1;
    }
    if(sx < 0) {
        path_error("original navigation route start outside grid");
        return 0;
    }
    if(self == NULL)
        return path_error("missing original navigation route grid");
    if(sx >= self->width || sy < 0 || sy >= self->height) {
        path_error("original navigation route start outside grid");
        return 0;
    }
    if(tx < 0 || tx >= self->width || ty < 0 || ty >= self->height) {
        path_error("original navigation route target outside grid");
        return 0;
    }
    if(ps2_func_1D3C70(self, 1, target_x, target_y, extent, radius) < 0)
        return -1;
    self->best_node = NULL;
    for(int32_t level = 3; level >= 0; --level) {
        int32_t x = path_grid_shift(sx, level), y = path_grid_shift(sy, level);
        if(level != 0) {
            if(path_grid_cell(self, level, x, y, &cell) < 0)
                return -1;
            if((cell[1] & 0x20) == 0)
                continue;
        }
        if(ps2_func_1D35C0(self, level, x, y, sx, sy, &selected) < 0) {
            *detached = selected;
            return -1;
        }
        break;
    }
    result = selected != NULL ? 1 : 2;
    if(selected == NULL)
        selected = self->best_node;
    if(node == NULL)
        return path_error("missing original navigation route polyline");
    node->f20 = 0;
    if(selected != NULL) {
        self->target[0] = tx;
        self->target[1] = ty;
        if(result == 1) {
            if(path_grid_cell(self, 0, tx, ty, &cell) < 0)
                return -1;
        }
        if(result == 1 && cell[0] != 0) {
            point[0] = target_x;
            point[2] = target_y;
        } else {
            if(ps2_func_1D4C20(self, selected, &cx, &cy, tx, ty) < 0)
                return -1;
            point[0] = (float)cx + 0.5f;
            point[2] = (float)cy + 0.5f;
        }
        if(ps2_func_1FD540(node, point) < 0 ||
           ps2_func_1D48B0(self, selected, &cx, &cy) < 0)
            return -1;
        while(selected != NULL) {
            int32_t previous_x = sx, previous_y = sy;
            int projected;
            if(selected->parent != NULL && selected->parent->parent != NULL) {
                int connected = ps2_func_1D48B0(self, selected->parent->parent,
                                                &previous_x, &previous_y);
                if(connected < 0)
                    return -1;
                if(connected == 0) {
                    previous_x = sx;
                    previous_y = sy;
                }
            }
            projected = ps2_func_1D4440(self, selected, &cx, &cy, previous_x, previous_y,
                                       self->target[0], self->target[1]);
            if(projected < 0)
                return -1;
            if(projected != 0) {
                point[0] = (float)cx + 0.5f;
                point[2] = (float)cy + 0.5f;
                if(ps2_func_1FD540(node, point) < 0)
                    return -1;
                self->target[0] = cx;
                self->target[1] = cy;
            }
            selected = selected->parent;
        }
        point[0] = start_x;
        point[2] = start_y;
        if(ps2_func_1FD540(node, point) < 0)
            return -1;
    } else
        result = 3;
    if(ps2_func_1D3C70(self, 0, target_x, target_y, extent, radius) < 0)
        return -1;
    for(unsigned list = 0; list < 2; ++list) {
        ps2_path_search_node_t **head = list ? &self->closed_nodes : &self->open_nodes;
        while(*head != NULL) {
            ps2_path_search_node_t *current = *head, *next = current->next;
            if(current->cell == NULL)
                return path_error("missing original navigation recycled cell");
            current->cell[0] &= 0x0F;
            if(ps2_func_1D42A0(&self->free_nodes, current, 1) < 0)
                return -1;
            *head = next;
        }
    }
    for(int32_t i = 0; i < rectangle_count; ++i) {
        if(rectangles == NULL || (size_t)i >= backing_count)
            return path_error("original navigation rectangle outside borrowed backing");
        if(ps2_func_1D3310(self, rectangles[i][0], rectangles[i][1], rectangles[i][2],
                           rectangles[i][3], 0) < 0)
            return -1;
    }
    return result;
}

int ps2_func_1D20D0(const float *stored, int32_t stored_count,
                    const float *query, int32_t query_count) {
    if(stored_count != query_count)
        return 1;
    if(stored_count <= 0)
        return 1;
    if(stored == NULL || query == NULL)
        return path_error("missing func_1D20D0 positive-length cost storage");
    for(int32_t i = 0; i < stored_count; ++i) {
        if(!(stored[i] == query[i]))
            return 0;
    }
    return 1;
}

int ps2_func_1D7BF0(const ps2_path_cache_view_t *self,
                    const float *costs, int32_t cost_count, ps2_path_grid_view_t **out) {
    if(out == NULL)
        return path_error("missing func_1D7BF0 output");
    *out = NULL;
    if(costs == NULL || cost_count <= 0)
        return 0;
    if(self == NULL)
        return path_error("missing func_1D7BF0 cache");
    for(int32_t i = 0; i < self->count; ++i) {
        ps2_path_grid_view_t *grid;
        int match;
        if(self->items == NULL || (size_t)i >= self->item_count)
            return path_error("func_1D7BF0 slot outside native cache backing");
        grid = self->items[i];
        if(grid == NULL)
            return path_error("missing func_1D7BF0 cached grid");
        match = ps2_func_1D20D0(grid->costs, grid->cost_count, costs, cost_count);
        if(match < 0)
            return -1;
        if(match == 1) {
            *out = grid;
            return 1;
        }
    }
    return self->build != NULL ?
        self->build(self->build_context, costs, cost_count, out) : 0;
}

int ps2_func_1D7BB0(const ps2_path_cache_view_t *self,
                    const ps2_object_master_t *master, ps2_path_grid_view_t **out) {
    int32_t bank;
    if(out == NULL)
        return path_error("missing func_1D7BB0 output");
    *out = NULL;
    if(master == NULL)
        return 0;
    if(self == NULL || self->terrain == NULL)
        return path_error("missing func_1D7BB0 actual terrain view");
    bank = master->terrain_effect_id;
    if(bank < 0 || (size_t)bank >= self->terrain->cost_bank_count ||
       self->terrain->costs == NULL)
        return path_error("func_1D7BB0 terrain bank outside native world");
    return ps2_func_1D7BF0(self, self->terrain->costs[bank],
                           self->terrain->cost_count, out);
}

static int path_index(const void *base, size_t count, size_t stride, const void *entry) {
    uintptr_t begin = (uintptr_t)base, address = (uintptr_t)entry;
    if(address < begin || address - begin >= count * stride || (address - begin) % stride != 0)
        return -1;
    return (int)((address - begin) / stride);
}

/* A full pool is an answer: in long games 1DF530 asks for more than the 960
 * chains and the unit stays. No message, each is 7 ms of serial port. */
int32_t ps2_func_1FC8C0(uint8_t *used, int32_t bytes, int32_t count) {
    int32_t byte = 0, start, capacity;
    if(used == NULL || bytes <= 0 || bytes > INT32_MAX / 8) {
        path_error("invalid func_1FC8C0 bitmap storage");
        return -2;
    }
    while(byte < bytes && used[byte] == 255)
        ++byte;
    if(byte == bytes) {
        return -2;
    }
    start = byte * 8;
    while((used[start / 8] & (1u << (start % 8))) != 0)
        ++start;
    if(count < 2) {
        used[start / 8] |= (uint8_t)(1u << (start % 8));
        return start;
    }
    capacity = bytes * 8;
    for(;;) {
        int32_t last_occupied = -1;
        if(count > capacity - start) {
            return -2;
        }
        for(int32_t i = 0; i < count; ++i) {
            int32_t bit = start + i;
            if((used[bit / 8] & (1u << (bit % 8))) != 0)
                last_occupied = bit;
        }
        if(last_occupied < 0) {
            for(int32_t i = 0; i < count; ++i) {
                int32_t bit = start + i;
                used[bit / 8] |= (uint8_t)(1u << (bit % 8));
            }
            return start;
        }
        start = last_occupied;
        while(start < capacity && (used[start / 8] & (1u << (start % 8))) != 0)
            ++start;
        if(start == capacity)
            return -1;
    }
}

static int32_t path_wrap(int32_t value, uint32_t delta) {
    uint32_t bits = (uint32_t)value + delta;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

float ps2_func_2008B0(int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    uint32_t dx = (uint32_t)x1 - (uint32_t)x0;
    uint32_t dy = (uint32_t)y1 - (uint32_t)y0;
    int32_t squared = path_wrap(0, dx * dx + dy * dy);
    return sqrtf(fabsf((float)squared));
}

float ps2_func_2008E0(int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    return ps2_func_2008B0(x0, y0, x1, y1);
}

int ps2_func_200910(int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                    const int32_t *diagonal_costs, size_t diagonal_slots, int32_t *out) {
    if(out == NULL)
        return path_error("missing original movement-route estimate output");
    int32_t dx = x1 < x0 ? path_wrap(x0, 0u - (uint32_t)x1) :
                          path_wrap(x1, 0u - (uint32_t)x0);
    int32_t dy = y1 < y0 ? path_wrap(y0, 0u - (uint32_t)y1) :
                          path_wrap(y1, 0u - (uint32_t)y0);
    int32_t diagonal = dx < dy ? dx : dy;
    int32_t straight = dx < dy ? path_wrap(dy, 0u - (uint32_t)dx) :
                                path_wrap(dx, 0u - (uint32_t)dy);
    size_t slot = (uint32_t)diagonal & 255u;
    if(diagonal_costs == NULL || slot >= diagonal_slots)
        return path_error("original movement-route estimate outside diagonal backing");
    *out = path_wrap(diagonal_costs[slot], (uint32_t)straight << 4);
    return 1;
}

int ps2_func_2009A0(int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                    const int32_t *diagonal_costs, size_t diagonal_slots, int32_t *out) {
    return ps2_func_200910(x0, y0, x1, y1, diagonal_costs, diagonal_slots, out);
}

static int path_route_heap_slot(const ps2_path_route_heap_view_t *self, int32_t index,
                                ps2_path_route_heap_record_t **out) {
    if(self == NULL || self->records == NULL || index < 0 ||
       (size_t)index >= self->record_slots)
        return path_error("original movement-route heap outside borrowed backing");
    *out = &self->records[index];
    return 1;
}

int ps2_func_2010C0(ps2_path_route_heap_view_t *self, int32_t index) {
    ps2_path_route_heap_record_t *destination, *parent;
    if(index <= 0)
        return 1;
    if(path_route_heap_slot(self, index, &destination) < 0)
        return -1;
    uint8_t x = destination->x, y = destination->y;
    int32_t cost = destination->cost;
    int32_t cursor = index;
    /* The slots above this one are below it in the table: backed as well. */
    if(self->records[0].cost < cost) {
        ps2_path_route_heap_record_t *const records = self->records;
        for(int32_t above = cursor >> 1; !(records[above].cost < cost); above >>= 1) {
            records[cursor] = records[above];
            cursor = above;
        }
        if(cursor != index) {
            records[cursor].x = x;
            records[cursor].y = y;
            records[cursor].cost = cost;
        }
        return 1;
    }
    for(;;) {
        int32_t parent_index = cursor / 2;
        if(path_route_heap_slot(self, parent_index, &parent) < 0)
            return -1;
        if(parent->cost < cost)
            break;
        *destination = *parent;
        destination = parent;
        cursor = parent_index;
        if(cursor == 0)
            return path_error("original movement-route insertion crossed root sentinel");
    }
    if(cursor != index) {
        destination->x = x;
        destination->y = y;
        destination->cost = cost;
    }
    return 1;
}

int ps2_func_201190(ps2_path_route_heap_view_t *self, int32_t index) {
    ps2_path_route_heap_record_t *destination, *child, *right;
    if(path_route_heap_slot(self, index, &destination) < 0)
        return -1;
    uint8_t x = destination->x, y = destination->y;
    int32_t cost = destination->cost;
    int32_t cursor = index;
    if(cursor > 0 && self->count >= 0 && (size_t)self->count < self->record_slots) {
        /* Every slot up to the count is backed: the same repair, unchecked. */
        const int32_t count = self->count, half = count >> 1;
        ps2_path_route_heap_record_t *records = self->records;
        while(cursor < half) {
            int32_t next = cursor << 1;
            if(records[next + 1].cost < records[next].cost)
                ++next;
            if(cost < records[next].cost)
                break;
            records[cursor] = records[next];
            cursor = next;
        }
        destination = &records[cursor];
    } else while(cursor < path_grid_shift(self->count, 1)) {
        int32_t child_index = path_wrap(0, (uint32_t)cursor << 1);
        if(path_route_heap_slot(self, child_index, &child) < 0)
            return -1;
        if(child_index < self->count) {
            if(path_route_heap_slot(self, path_wrap(child_index, 1), &right) < 0)
                return -1;
            if(right->cost < child->cost) {
                child_index = path_wrap(child_index, 1);
                child = right;
            }
        }
        if(cost < child->cost)
            break;
        *destination = *child;
        destination = child;
        if(child_index == cursor)
            return path_error("original movement-route repair cannot advance");
        cursor = child_index;
    }
    if(cursor != index) {
        destination->x = x;
        destination->y = y;
        destination->cost = cost;
    }
    return 1;
}

int ps2_func_1DAA60(const int32_t *flags, int32_t bit) {
    if(bit < 0 || bit >= 32)
        return 0;
    if(flags == NULL)
        return path_error("missing func_1DAA60 flags word");
    return ((uint32_t)*flags & (UINT32_C(1) << bit)) != 0;
}

int ps2_func_1FCB60(ps2_path_pools_t *pools) {
    if(pools == NULL)
        return path_error("missing func_1FCB60 pools");
    memset(pools->pair_used, 0, sizeof(pools->pair_used));
    memset(pools->chain_used, 0, sizeof(pools->chain_used));
    memset(pools->node_used, 0, sizeof(pools->node_used));
    for(int32_t i = 0; i < PS2_PATH_CHAIN_COUNT; ++i)
        pools->chains[i].id = i;
    pools->f32B4 = 0;
    return 1;
}

ps2_path_pair_t *ps2_func_1FC3B0(ps2_path_pools_t *pools) {
    int index;
    if(pools == NULL) {
        path_error("missing func_1FC3B0 pools");
        return NULL;
    }
    index = ps2_func_1FC8C0(pools->pair_used, sizeof(pools->pair_used), 1);
    if(index < 0)
        return NULL;
    pools->pairs[index] = (ps2_path_pair_t){{{0, 0, 0}, {0, 0, 0}}};
    return &pools->pairs[index];
}

int ps2_func_1FC460(ps2_path_pools_t *pools, ps2_path_pair_t *pair) {
    int index;
    if(pair == NULL)
        return 1;
    if(pools == NULL || (index = path_index(pools->pairs, PS2_PATH_PAIR_COUNT,
                                           sizeof(*pair), pair)) < 0)
        return path_error("foreign/missing func_1FC460 pool pair");
    pools->pair_used[index / 8] &= (uint8_t)~(1u << (index % 8));
    return 1;
}

ps2_path_chain_t *ps2_func_1FC4F0(ps2_path_pools_t *pools) {
    ps2_path_chain_t *chain;
    int index;
    if(pools == NULL) {
        path_error("missing func_1FC4F0 pools");
        return NULL;
    }
    index = ps2_func_1FC8C0(pools->chain_used, sizeof(pools->chain_used), 1);
    if(index < 0)
        return NULL;
    chain = &pools->chains[index];
    chain->child = NULL;
    chain->node = NULL;
    chain->f0C = -1;
    chain->f10 = 0;
    chain->f14 = 0.0f;
    chain->f18 = -1;
    chain->f1C = chain->f20 = 0;
    chain->f24 = chain->f25 = chain->f26 = 0;
    chain->f27 = 10;
    return chain;
}

ps2_path_node_t *ps2_func_1FD400(ps2_path_node_t *node, int32_t id) {
    if(node == NULL) {
        path_error("missing func_1FD400 node");
        return NULL;
    }
    node->f08 = id;
    node->vectors = NULL;
    node->f10 = 0.0f;
    node->f14 = 0;
    node->f18 = 6; /* original masks at492920/24/28: clear1, set2 and4 */
    node->f1C = NULL;
    node->f20 = node->f21 = node->f22 = node->f23 = 0;
    node->next = node->prev = node;
    return node;
}

ps2_path_node_t *ps2_func_1FC6C0(ps2_path_pools_t *pools, int32_t id) {
    int index;
    if(pools == NULL) {
        path_error("missing func_1FC6C0 pools");
        return NULL;
    }
    index = ps2_func_1FC8C0(pools->node_used, sizeof(pools->node_used), 1);
    if(index < 0)
        return NULL;
    return ps2_func_1FD400(&pools->nodes[index], id);
}

int ps2_func_1FDE40(ps2_path_node_t *node, int32_t count) {
    float (*vectors)[3];
    int32_t copied = 0;
    if(node == NULL)
        return path_error("missing func_1FDE40 node");
    if(count <= 0 || count <= (int8_t)node->f21)
        return 0;
    if(node->vectors != NULL && (int8_t)node->f20 > 0)
        copied = (int8_t)node->f20;
    if(count > (INT32_MAX - 16) / (int32_t)sizeof(*vectors) || copied > count)
        return path_error("invalid func_1FDE40 vector count/capacity");
    vectors = malloc((size_t)count * sizeof(*vectors));
    if(vectors == NULL)
        return path_error("func_1FDE40 vector allocation failed");
    for(int32_t i = 0; i < count; ++i) {
        vectors[i][0] = 0.0f;
        vectors[i][1] = 0.0f;
        vectors[i][2] = 0.0f;
    }
    if(node->vectors != NULL) {
        memcpy(vectors, node->vectors, (size_t)copied * sizeof(*vectors));
        free(node->vectors);
    }
    node->f21 = (uint8_t)count;
    node->vectors = vectors;
    return 1;
}

int ps2_func_1FDFC0(ps2_path_node_t *node) {
    if(node == NULL)
        return path_error("missing func_1FDFC0 node");
    free(node->vectors);
    node->vectors = NULL;
    node->f20 = node->f21 = 0;
    free(node->f1C);
    node->f1C = NULL;
    node->f23 = node->f22 = 0;
    return 1;
}

int ps2_func_1FD480(ps2_path_node_t *node, int32_t flags) {
    if(node == NULL)
        return 1;
    if(ps2_func_1FDFC0(node) < 0)
        return -1;
    if((int16_t)flags > 0)
        free(node);
    return 1;
}

int ps2_func_1FD4E0(float result[3], const ps2_path_node_t *node, int32_t index) {
    if(result == NULL || node == NULL)
        return path_error("missing func_1FD4E0 output/node");
    if(index < 0 || index >= (int8_t)node->f20) {
        result[0] = result[1] = result[2] = 0.0f;
        return 1;
    }
    if(node->vectors == NULL)
        return path_error("missing func_1FD4E0 vector storage");
    result[0] = node->vectors[index][0];
    result[1] = node->vectors[index][1];
    result[2] = node->vectors[index][2];
    return 1;
}

int ps2_func_1FD6F0(ps2_path_node_t *node, int32_t index) {
    int32_t count;
    if(index < 0)
        return 0;
    if(node == NULL)
        return path_error("missing func_1FD6F0 node");
    count = (int8_t)node->f20;
    if(index >= count)
        return 0;
    --count;
    node->f20 = (uint8_t)count;
    if(index < count) {
        if(node->vectors == NULL)
            return path_error("missing func_1FD6F0 vector storage");
        memmove(node->vectors + index, node->vectors + index + 1,
                  (size_t)(count - index) * sizeof(*node->vectors));
    }
    return 1;
}

ps2_path_chain_t *ps2_func_1FCE60(const ps2_path_chain_t *chain) {
    ps2_path_chain_t *child;
    if(chain == NULL) {
        path_error("missing func_1FCE60 chain");
        return NULL;
    }
    child = chain->child;
    if(child != NULL) {
        while(child->child != NULL)
            child = child->child;
    }
    return child;
}

int32_t ps2_func_1FCE00(const ps2_path_chain_t *chain) {
    ps2_path_chain_t *child = ps2_func_1FCE60(chain);
    return child != NULL ? child->f0C : -1;
}

ps2_path_node_t *ps2_func_1FCE30(const ps2_path_chain_t *chain) {
    ps2_path_chain_t *child;
    if(chain == NULL) {
        path_error("missing func_1FCE30 chain");
        return NULL;
    }
    child = ps2_func_1FCE60(chain);
    return child != NULL ? child->node : chain->node;
}

int ps2_func_1FCE90(const ps2_path_world_view_t *world, const ps2_path_chain_t *chain) {
    ps2_path_node_t *node;
    ps2_path_chain_t *child;
    if(chain == NULL)
        return path_error("missing func_1FCE90 chain");
    child = ps2_func_1FCE60(chain);
    if(child != NULL)
        chain = child;
    node = chain->node;
    if(node == NULL) {
        int found = ps2_func_3334A0(world, chain->f0C, &node);
        if(found <= 0)
            return found;
    }
    return chain->f10 < (int8_t)node->f20 - 1;
}

int32_t ps2_func_1FCF10(ps2_path_chain_t *chain, int32_t commit) {
    int32_t prior;
    if(chain == NULL)
        return path_error("missing func_1FCF10 chain");
    (void)ps2_func_1FCE60(chain);
    prior = (int8_t)chain->f27;
    if(commit == 1)
        chain->f27 = (uint8_t)(prior - 1);
    return prior;
}

static int path_reserve_next(ps2_path_node_t *node) {
    int result;
    if((int8_t)node->f20 < (int8_t)node->f21)
        return 1;
    if(node->f21 == 0) {
        result = ps2_func_1FDE40(node, 4);
        if(result <= 0)
            return result;
    }
    return ps2_func_1FDE40(node, (int8_t)node->f21 * 2);
}

int ps2_func_1FD540(ps2_path_node_t *node, const float point[3]) {
    int result;
    float x, y, z;
    if(node == NULL || point == NULL)
        return path_error("missing func_1FD540 node/point");
    result = path_reserve_next(node);
    if(result <= 0)
        return result;
    if(node->vectors == NULL)
        return path_error("missing func_1FD540 vector storage");
    for(int32_t i = (int8_t)node->f20; i > 0; --i) {
        x = node->vectors[i - 1][0];
        y = node->vectors[i - 1][1];
        z = node->vectors[i - 1][2];
        node->vectors[i][0] = x;
        node->vectors[i][1] = y;
        node->vectors[i][2] = z;
    }
    x = point[0];
    y = point[1];
    z = point[2];
    node->vectors[0][0] = x;
    node->vectors[0][1] = y;
    node->vectors[0][2] = z;
    node->f20 = (uint8_t)(node->f20 + 1u);
    return 1;
}

int ps2_func_1FD630(ps2_path_node_t *node, const float point[3]) {
    int result;
    int32_t index;
    float x, y, z;
    if(node == NULL || point == NULL)
        return path_error("missing func_1FD630 node/point");
    result = path_reserve_next(node);
    if(result <= 0)
        return result;
    index = (int8_t)node->f20;
    if(index < 0 || node->vectors == NULL)
        return path_error("invalid func_1FD630 signed index/vector storage");
    x = point[0];
    y = point[1];
    z = point[2];
    node->vectors[index][0] = x;
    node->vectors[index][1] = y;
    node->vectors[index][2] = z;
    node->f20 = (uint8_t)(node->f20 + 1u);
    return 1;
}

int ps2_func_1FCF40(ps2_path_world_view_t *world, ps2_path_chain_t *chain,
                    ps2_path_node_t *node, float range, int32_t target_id) {
    if(chain == NULL)
        return path_error("missing func_1FCF40 chain");
    if(node == NULL)
        return 1;
    if(ps2_func_1FD370(world, chain) < 0)
        return -1;
    node->f22 = (uint8_t)(node->f22 + 1u);
    chain->node = node;
    chain->f0C = node->f08;
    chain->f10 = 1;
    chain->f26 = 2;
    chain->f14 = range;
    chain->f18 = target_id;
    chain->f27 = 10;
    return 1;
}

int ps2_func_1FCFD0(ps2_path_world_view_t *world, ps2_path_chain_t *chain,
                    ps2_path_node_t *node) {
    if(chain == NULL)
        return path_error("missing func_1FCFD0 chain");
    if(node == NULL)
        return 1;
    if(ps2_func_1FD370(world, chain) < 0)
        return -1;
    node->f22 = (uint8_t)(node->f22 + 1u);
    chain->node = node;
    chain->f0C = node->f08;
    chain->f10 = 1;
    chain->f26 = 3;
    return 1;
}

int ps2_func_1FD030(ps2_path_chain_t *chain, ps2_path_chain_t *child, int32_t mode) {
    if(chain == NULL)
        return path_error("missing func_1FD030 chain");
    chain->child = child;
    chain->f24 = (uint8_t)mode;
    return 1;
}

int ps2_func_1FD040(ps2_path_world_view_t *world, ps2_path_chain_t *chain) {
    if(ps2_func_1FCD90(world, chain) < 0)
        return -1;
    chain->f26 = 6;
    return 1;
}

int ps2_func_1FD070(ps2_path_chain_t *chain, int32_t bit, int32_t enable) {
    if(chain == NULL)
        return path_error("missing func_1FD070 chain");
    if(bit >= 0 && bit < 32) {
        uint32_t flags = (uint32_t)chain->f20, mask = UINT32_C(1) << bit;
        if(enable == 1)
            flags |= mask;
        else
            flags &= ~mask;
        memcpy(&chain->f20, &flags, sizeof(flags));
    }
    if(chain->child != NULL && bit == 2)
        return ps2_func_1FD070(chain->child, 2, 1);
    return 1;
}

int ps2_func_1FD770(ps2_path_node_t *node, float scratch[3]) {
    if(node == NULL)
        return path_error("missing func_1FD770 node");
    node->f10 = 0.0f;
    for(int32_t i = 0; i < (int8_t)node->f20 - 1; ++i) {
        float delta[3], squared;
        volatile float xx, yy, zz;
        if(node->vectors == NULL)
            return path_error("missing func_1FD770 vector storage");
        if(ps2_func_315110(delta, node->vectors[i + 1], node->vectors[i], scratch) < 0)
            return -1;
        xx = delta[0] * delta[0];
        yy = delta[1] * delta[1];
        zz = delta[2] * delta[2];
        squared = xx + yy;
        squared += zz;
        node->f10 += sqrtf(squared);
    }
    return 1;
}

int32_t ps2_func_1FD830(ps2_path_node_t *node, int32_t index, int32_t commit) {
    int32_t next;
    if(node == NULL)
        return path_error("missing func_1FD830 node");
    if((node->f18 & 1u) == 0)
        return -1;
    if((node->f18 & 2u) != 0) {
        if((node->f18 & 4u) != 0) {
            next = path_wrap(index, 1);
            if(next < (int8_t)node->f20)
                return next;
            if(commit == 1)
                node->f18 &= ~UINT32_C(4);
            return (int8_t)node->f20 - 2;
        }
        next = path_wrap(index, UINT32_MAX);
        if(next >= 0)
            return next;
        if(commit == 1)
            node->f18 |= 4u;
        return 1;
    }
    next = path_wrap(index, 1);
    return next < (int8_t)node->f20 ? next : 0;
}

int ps2_func_1FD9D0(const ps2_path_node_t *node, int32_t id) {
    if(node == NULL)
        return path_error("missing func_1FD9D0 node");
    if(node->f23 == 0)
        return 0;
    if(node->f1C == NULL)
        return path_error("missing func_1FD9D0 auxiliary ID backing");
    const int32_t *ids = node->f1C;
    for(int32_t index = 0; index < node->f23; ++index)
        if(ids[index] == id)
            return 1;
    return 0;
}

int ps2_func_1FDA20(ps2_path_node_t *node, const void *source, int32_t count) {
    size_t bytes;
    if(node == NULL)
        return path_error("missing func_1FDA20 node");
    if(source == NULL || count <= 0)
        return 0;
    if((uint32_t)count > UINT32_MAX / sizeof(uint32_t) ||
       (size_t)count > SIZE_MAX / sizeof(uint32_t))
        return path_error("invalid func_1FDA20 word count");
    bytes = (size_t)count * sizeof(uint32_t);
    free(node->f1C);
    node->f1C = NULL;
    node->f23 = 0;
    node->f1C = malloc(bytes);
    if(node->f1C == NULL)
        return path_error("func_1FDA20 payload allocation failed");
    memcpy(node->f1C, source, bytes);
    node->f23 = (uint8_t)count;
    return 1;
}

int ps2_func_315110(float result[3], const float a[3], const float b[3],
                    float scratch[3]) {
    if(result == NULL || a == NULL || b == NULL || scratch == NULL)
        return path_error("missing func_315110 vectors/shared scratch");
    scratch[0] = a[0] - b[0];
    scratch[1] = a[1] - b[1];
    scratch[2] = a[2] - b[2];
    result[0] = scratch[0];
    result[1] = scratch[1];
    result[2] = scratch[2];
    return 1;
}

int ps2_func_1FC810(ps2_path_pools_t *pools, ps2_path_node_t *node) {
    int index;
    uint8_t mask;
    if(node == NULL)
        return 1;
    if(pools == NULL || (index = path_index(pools->nodes, PS2_PATH_NODE_COUNT,
                                           sizeof(*node), node)) < 0)
        return path_error("foreign/missing func_1FC810 pool node");
    mask = (uint8_t)(1u << (index % 8));
    if((pools->node_used[index / 8] & mask) == 0)
        return 1;
    pools->node_used[index / 8] &= (uint8_t)~mask;
    return ps2_func_1FDFC0(node);
}

static int path_link(const ps2_path_world_view_t *world, const ps2_path_node_t *node) {
    return node != NULL && (node == world->root ||
        path_index(world->pools->nodes, PS2_PATH_NODE_COUNT, sizeof(*node), node) >= 0);
}

int ps2_func_3334A0(const ps2_path_world_view_t *world, int32_t id, ps2_path_node_t **out) {
    ps2_path_node_t *node;
    if(out == NULL)
        return path_error("missing func_3334A0 output");
    *out = NULL;
    if(id == -1)
        return 0;
    if(world == NULL || world->root == NULL)
        return path_error("missing func_3334A0 actual world list");
    node = world->root->next;
    while(node != world->root) {
        if(node == NULL)
            return path_error("corrupt func_3334A0 world-list link");
        if(node->f08 == id) {
            *out = node;
            return 1;
        }
        node = node->next;
    }
    return 0;
}

int ps2_func_333EB0(const ps2_path_world_view_t *world, float *out) {
    uint32_t bits;
    if(world == NULL || out == NULL)
        return path_error("missing func_333EB0 actual world/output");
    memcpy(&bits, &world->step, sizeof(bits));
    memcpy(out, &bits, sizeof(bits));
    return 1;
}

ps2_path_node_t *ps2_func_333500(ps2_path_world_view_t *world) {
    ps2_path_node_t *node;
    if(world == NULL || world->pools == NULL || world->root == NULL ||
       !path_link(world, world->root->prev)) {
        path_error("missing/corrupt func_333500 actual world list");
        return NULL;
    }
    node = ps2_func_1FC6C0(world->pools, world->next_id);
    if(node == NULL)
        return NULL;
    node->next = world->root;
    node->prev = world->root->prev;
    node->prev->next = node;
    world->root->prev = node;
    world->count = path_wrap(world->count, 1);
    world->next_id = path_wrap(world->next_id, 1);
    node->f14 = world->timestamp;
    return node;
}

int ps2_func_333660(ps2_path_world_view_t *world, ps2_path_node_t *node) {
    if(node == NULL)
        return 0;
    if(world == NULL || world->pools == NULL || world->root == NULL ||
       !path_link(world, node) || !path_link(world, node->next) || !path_link(world, node->prev))
        return path_error("missing/corrupt func_333660 actual world list");
    world->count = path_wrap(world->count, UINT32_MAX);
    node->next->prev = node->prev;
    node->prev->next = node->next;
    return ps2_func_1FC810(world->pools, node);
}

int ps2_func_3335C0(ps2_path_world_view_t *world, int32_t id) {
    ps2_path_node_t *node;
    int result;
    if(id <= 0)
        return 0;
    result = ps2_func_3334A0(world, id, &node);
    if(result <= 0)
        return result;
    return ps2_func_333660(world, node);
}

int ps2_func_1E6EC0(ps2_path_ignored_ids_view_t *self, int32_t id) {
    uint32_t index;
    if(self == NULL)
        return path_error("missing original ignored-ID append state");
    if(self->count == self->capacity) {
        self->capacity = path_wrap(self->capacity, 64);
        if(self->capacity == 64) {
            if(self->initial_storage == NULL || self->initial_storage_count < 64)
                return path_error("original ignored-ID initial storage outside borrowed backing");
            memset(self->initial_storage, 0, 64 * sizeof(*self->initial_storage));
            self->ids = self->initial_storage;
            self->storage_count = self->initial_storage_count;
        }
    }
    index = ((uint32_t)self->count << 2) >> 2;
    if(self->ids == NULL || (size_t)index >= self->storage_count)
        return path_error("original ignored-ID append outside borrowed backing");
    self->ids[index] = id;
    self->count = path_wrap(self->count, 1);
    return 1;
}

static int path_positive_half_fraction(float value) {
    return isfinite(value) && value >= 0.0f && value < 0x1p23f &&
           fmod((double)value, 1.0) == 0.5;
}

int ps2_func_1E6CB0(ps2_path_ignored_ids_view_t *self,
                    const ps2_object_registry_t *registry,
                    const ps2_obstruction_grid_t *obstructions,
                    int32_t enabled, const int32_t *ids, int32_t count, uint32_t mask) {
    if(self == NULL)
        return path_error("missing original exclusion state");
    if(ids == NULL || count <= 0)
        enabled = 0;
    self->enabled = (uint8_t)enabled;
    self->count = 0;
    if(enabled == 0)
        return 1;
    for(int32_t i = 0; i < count; ++i)
        if(ps2_func_1E6EC0(self, ids[i]) < 0)
            return -1;
    if(registry == NULL || registry->capacity <= 0 ||
       registry->capacity > PS2_OBJECT_REGISTRY_CAPACITY)
        return path_error("missing/invalid original exclusion registry");
    for(int32_t i = 0; i < count; ++i) {
        ps2_object_t *object = ps2_func_332E60(registry, ids[i]);
        int32_t x, y;
        size_t index;
        if(object == NULL || object->master == NULL ||
           object->master->size_x != 0.5f || object->master->size_y != 0.5f ||
           !path_positive_half_fraction(object->x) ||
           !path_positive_half_fraction(object->y))
            continue;
        x = ps2_func_123350(floorf(object->x));
        y = ps2_func_123350(floorf(object->y));
        if(obstructions == NULL || obstructions->tiles == NULL ||
           obstructions->width <= 0 || obstructions->height <= 0 ||
           x < 0 || y < 0 || x >= obstructions->width ||
           y >= obstructions->height ||
           (size_t)obstructions->width > SIZE_MAX / (size_t)obstructions->height)
            return path_error("missing/outside original exclusion obstruction grid");
        index = (size_t)y * (size_t)obstructions->width + (size_t)x;
        if(index >= obstructions->tile_count)
            return path_error("original exclusion obstruction outside physical backing");
        if((obstructions->tiles[index] & (mask ^ UINT32_C(0xff))) != 0 &&
           ps2_func_1E6EC0(self, (int32_t)(UINT32_C(0xfc000000) |
                                            ((uint32_t)x << 8) | (uint32_t)y)) < 0)
            return -1;
    }
    return 1;
}

int ps2_func_1E6FC0(ps2_path_collision_query_view_t *self, int32_t capacity,
                    ps2_obstruction_record_t **incoming_v0, size_t incoming_slots) {
    if(self == NULL)
        return path_error("missing original collision-path workspace state");
    if(self->capacity >= capacity)
        return 1;
    if(capacity == 256) {
        if(self->initial_records == NULL || self->initial_record_slots < 256)
            return path_error("original collision-path initial workspace outside borrowed backing");
        memset(self->initial_records, 0, 256 * sizeof(*self->initial_records));
        incoming_v0 = self->initial_records;
        incoming_slots = self->initial_record_slots;
    }
    self->records = incoming_v0;
    self->record_slots = incoming_slots;
    self->capacity = capacity;
    return 1;
}

static float path_float_add(float a, float b) {
    volatile float result = a + b;
    return result;
}

static float path_float_sub(float a, float b) {
    volatile float result = a - b;
    return result;
}

static float path_float_mul(float a, float b) {
    volatile float result = a * b;
    return result;
}

static float path_float_square_sum(float x, float y) {
    return path_float_add(path_float_mul(x, x), path_float_mul(y, y));
}

int ps2_func_314FE0(float result[3], const float a[3], float scale, float scratch[3]) {
    if(result == NULL || a == NULL || scratch == NULL)
        return path_error("missing func_314FE0 vectors/shared scratch");
    scratch[0] = path_float_mul(a[0], scale);
    scratch[1] = path_float_mul(a[1], scale);
    scratch[2] = path_float_mul(a[2], scale);
    result[0] = scratch[0];
    result[1] = scratch[1];
    result[2] = scratch[2];
    return 1;
}

int ps2_func_3150A0(float result[3], const float a[3], const float b[3], float scratch[3]) {
    if(result == NULL || a == NULL || b == NULL || scratch == NULL)
        return path_error("missing func_3150A0 vectors/shared scratch");
    scratch[0] = path_float_add(a[0], b[0]);
    scratch[1] = path_float_add(a[1], b[1]);
    scratch[2] = path_float_add(a[2], b[2]);
    result[0] = scratch[0];
    result[1] = scratch[1];
    result[2] = scratch[2];
    return 1;
}

int ps2_func_315180(float result[3], const float a[3], float scratch[3]) {
    if(result == NULL || a == NULL || scratch == NULL)
        return path_error("missing func_315180 vectors/shared scratch");
    scratch[0] = -a[0];
    scratch[1] = -a[1];
    scratch[2] = -a[2];
    result[0] = scratch[0];
    result[1] = scratch[1];
    result[2] = scratch[2];
    return 1;
}

int ps2_func_3151E0(float result[3], const float a[3], const float b[3], float scratch[3]) {
    if(result == NULL || a == NULL || b == NULL || scratch == NULL)
        return path_error("missing func_3151E0 vectors/shared scratch");
    scratch[0] = path_float_sub(path_float_mul(a[1], b[2]), path_float_mul(a[2], b[1]));
    scratch[1] = path_float_sub(path_float_mul(a[2], b[0]), path_float_mul(a[0], b[2]));
    scratch[2] = path_float_sub(path_float_mul(a[0], b[1]), path_float_mul(a[1], b[0]));
    result[0] = scratch[0];
    result[1] = scratch[1];
    result[2] = scratch[2];
    return 1;
}

int ps2_func_3154A0(const float a[3], const float b[3], float *angle) {
    if(a == NULL || b == NULL || angle == NULL)
        return path_error("missing func_3154A0 vectors/angle output");
    float y = path_float_mul(a[1], b[1]);
    float x = path_float_mul(a[0], b[0]);
    float dot = path_float_add(path_float_add(x, y), path_float_mul(a[2], b[2]));
    if(fabsf(dot) < 0x1.ad7f2ap-24f)
        *angle = 0x1.921fb6p+0f;
    else if(!(dot < 1.0f))
        *angle = 0.0f;
    else if(dot <= -1.0f)
        *angle = 0x1.921fb6p+1f;
    else
        *angle = acosf(dot);
    return 1;
}

static int path_points_match(const float first[2], const float second[2]) {
    return fabsf(path_float_sub(first[0], second[0])) < 0x1.ad7f2ap-24f &&
           fabsf(path_float_sub(first[1], second[1])) < 0x1.ad7f2ap-24f;
}

int ps2_func_1E3F90(ps2_path_polygon_view_t *polygon, ps2_path_polygon_shared_view_t *shared) {
    if(polygon == NULL || shared == NULL)
        return path_error("missing original polygon constructor state");
    if(polygon->points != NULL || polygon->edge_ids != NULL || polygon->records != NULL)
        return path_error("original polygon constructor requires a fresh view");
    polygon->count = 0;
    polygon->capacity = 32;
    polygon->record_count = 0;
    polygon->record_capacity = 200;
    polygon->points = malloc(32 * sizeof(*polygon->points));
    polygon->point_count = polygon->points == NULL ? 0 : 32;
    polygon->points_owned = polygon->points != NULL;
    polygon->edge_ids = malloc(32 * sizeof(*polygon->edge_ids));
    polygon->edge_count = polygon->edge_ids == NULL ? 0 : 32;
    polygon->edges_owned = polygon->edge_ids != NULL;
    polygon->records = malloc(200 * sizeof(*polygon->records));
    polygon->record_slots = polygon->records == NULL ? 0 : 200;
    polygon->records_owned = polygon->records != NULL;
    for(unsigned i = 0; i < 4; ++i)
        polygon->bounds[3 - i] = 0.0f;
    shared->instances = path_wrap(shared->instances, 1);
    if(polygon->points == NULL || polygon->edge_ids == NULL || polygon->records == NULL) {
        free(polygon->points);
        free(polygon->edge_ids);
        free(polygon->records);
        memset(polygon, 0, sizeof(*polygon));
        shared->instances = path_wrap(shared->instances, -1);
        return path_error("original polygon constructor payload allocation failed");
    }
    return 1;
}

int ps2_func_1E4090(ps2_path_polygon_view_t *polygon, ps2_path_polygon_shared_view_t *shared) {
    int released = 0;
    if(polygon == NULL || shared == NULL)
        return path_error("missing original polygon cleanup state");
    if(polygon->records != NULL) {
        if(!polygon->records_owned)
            return path_error("original polygon cannot release borrowed records");
        free(polygon->records);
        polygon->records = NULL;
        polygon->record_slots = 0;
        polygon->records_owned = 0;
        ++released;
    }
    if(polygon->points != NULL) {
        if(!polygon->points_owned)
            return path_error("original polygon cannot release borrowed vertices");
        free(polygon->points);
        polygon->points = NULL;
        polygon->point_count = 0;
        polygon->points_owned = 0;
        ++released;
    }
    if(polygon->edge_ids != NULL) {
        if(!polygon->edges_owned)
            return path_error("original polygon cannot release borrowed metadata");
        free(polygon->edge_ids);
        polygon->edge_ids = NULL;
        polygon->edge_count = 0;
        polygon->edges_owned = 0;
        ++released;
    }
    if(released)
        shared->instances = path_wrap(shared->instances, -1);
    if(shared->instances == 0) {
        if(shared->scratch != NULL) {
            if(!shared->owned)
                return path_error("original polygon cannot release borrowed shared scratch");
            free(shared->scratch);
            shared->scratch = NULL;
            shared->scratch_count = 0;
            shared->owned = 0;
        }
        shared->capacity = 0;
    }
    return 1;
}

int ps2_func_1E46E0(ps2_path_polygon_view_t *polygon,
                    const ps2_path_polygon_record_t *record, int32_t deduplicate) {
    ps2_path_polygon_record_t *records;
    if(polygon == NULL || record == NULL)
        return path_error("missing original polygon record append input");
    if((uint8_t)deduplicate == 1 && polygon->records != NULL) {
        for(int32_t i = 0; i < polygon->record_count; ++i) {
            if((size_t)i >= polygon->record_slots)
                return path_error("original polygon record duplicate scan outside backing");
            if(record->id == polygon->records[i].id)
                return 0;
        }
    }
    if(polygon->record_count >= polygon->record_capacity) {
        const int32_t capacity = path_wrap(polygon->record_capacity, 200);
        if(capacity <= 0 || polygon->record_count < 0 ||
           polygon->record_count >= capacity ||
           (size_t)capacity > SIZE_MAX / sizeof(*records))
            return path_error("original polygon record growth outside allocation capacity");
        records = malloc((size_t)capacity * sizeof(*records));
        if(records == NULL)
            return path_error("original polygon record growth allocation failed");
        if(polygon->records != NULL) {
            uintptr_t source = (uintptr_t)record, base = (uintptr_t)polygon->records;
            if(!polygon->records_owned ||
               (size_t)polygon->record_count > polygon->record_slots ||
               polygon->record_slots > SIZE_MAX / sizeof(*records) ||
               (source >= base && source - base < polygon->record_slots * sizeof(*records))) {
                free(records);
                return path_error("original polygon cannot release/copy record backing");
            }
            memcpy(records, polygon->records, (size_t)polygon->record_count * sizeof(*records));
            free(polygon->records);
        } else if(polygon->record_count > 0) {
            free(records);
            return path_error("missing original polygon record copy backing");
        }
        polygon->records = records;
        polygon->record_capacity = capacity;
        polygon->record_slots = (size_t)capacity;
        polygon->records_owned = 1;
    }
    if(polygon->records == NULL || polygon->record_count < 0 ||
       (size_t)polygon->record_count >= polygon->record_slots)
        return path_error("original polygon record append outside backing");
    memmove(&polygon->records[polygon->record_count], record, sizeof(*record));
    polygon->record_count = path_wrap(polygon->record_count, 1);
    return 1;
}

static float path_polygon_heading(const float from[2], const float to[2]) {
    float dx = path_float_sub(to[0], from[0]), dy = path_float_sub(to[1], from[1]);
    float sum = path_float_add(fabsf(dx), fabsf(dy));
    float ratio = sum == 0.0f ? 0.0f : dy / sum;
    if(dx < 0.0f)
        ratio = path_float_sub(2.0f, ratio);
    else if(dy < 0.0f)
        ratio = path_float_add(4.0f, ratio);
    return path_float_mul(ratio, 90.0f);
}

static float path_polygon_turn(float heading, float offset) {
    float turn = path_float_add(heading, offset);
    return turn <= 360.0f ? turn : path_float_sub(turn, 360.0f);
}

static float path_polygon_distance_squared(const float from[2], const float to[2]) {
    return path_float_square_sum(path_float_sub(from[0], to[0]), path_float_sub(from[1], to[1]));
}

int ps2_func_1E4820(ps2_path_polygon_view_t *polygon, const float (*points)[2],
                    int32_t count, size_t point_slots, ps2_path_polygon_shared_view_t *shared) {
    int32_t required, remaining, selected = 0;
    float start[2], offset = 0.0f;
    if(polygon == NULL || shared == NULL || points == NULL || count < 0 ||
       (size_t)count > point_slots || polygon->count < 0)
        return path_error("missing/outside original polygon merge input backing");
    required = path_wrap(polygon->count, count);
    if(required <= 0 || required < polygon->count)
        return path_error("original polygon merge count empty/wrapped");
    if(shared->capacity < required) {
        int32_t capacity = path_wrap(required, 16);
        if(capacity <= 0 || (size_t)capacity > SIZE_MAX / sizeof(*shared->scratch))
            return path_error("original polygon merge scratch size overflow");
        if(shared->scratch != NULL) {
            if(!shared->owned)
                return path_error("original polygon cannot release borrowed merge scratch");
            free(shared->scratch);
            shared->scratch = NULL;
            shared->scratch_count = 0;
            shared->owned = 0;
        }
        shared->scratch = malloc((size_t)capacity * sizeof(*shared->scratch));
        shared->capacity = shared->scratch == NULL ? 0 : capacity;
        shared->scratch_count = shared->scratch == NULL ? 0 : (size_t)capacity;
        shared->owned = shared->scratch != NULL;
        if(shared->scratch == NULL)
            return path_error("original polygon merge scratch allocation failed");
    }
    if(shared->scratch == NULL || (size_t)polygon->count > shared->scratch_count ||
       (polygon->count > 0 && (polygon->points == NULL ||
        (size_t)polygon->count > polygon->point_count)))
        return path_error("original polygon merge copy outside vertex/scratch backing");
    if(polygon->count > 0)
        memcpy(shared->scratch, polygon->points, (size_t)polygon->count * sizeof(*polygon->points));
    remaining = polygon->count;
    for(int32_t i = 0; i < count; ++i) {
        int32_t j = 0;
        while(j < polygon->count && !path_points_match(points[i], shared->scratch[j]))
            ++j;
        if(j == polygon->count) {
            if((size_t)remaining >= shared->scratch_count)
                return path_error("original polygon merge append outside scratch backing");
            float x = points[i][0], y = points[i][1];
            shared->scratch[remaining][0] = x;
            shared->scratch[remaining][1] = y;
            ++remaining;
        }
    }
    if(remaining <= 0)
        return path_error("original polygon merge has no initialized vertices");
    if(polygon->capacity < remaining) {
        int32_t capacity = path_wrap(remaining, 16);
        if(capacity <= 0 || (size_t)capacity > SIZE_MAX / sizeof(*polygon->points))
            return path_error("original polygon merge allocation size overflow");
        if(polygon->points != NULL) {
            if(!polygon->points_owned)
                return path_error("original polygon cannot release borrowed merge vertices");
            free(polygon->points);
            polygon->points = NULL;
            polygon->point_count = 0;
            polygon->points_owned = 0;
        }
        if(polygon->edge_ids != NULL) {
            if(!polygon->edges_owned)
                return path_error("original polygon cannot release borrowed merge metadata");
            free(polygon->edge_ids);
            polygon->edge_ids = NULL;
            polygon->edge_count = 0;
            polygon->edges_owned = 0;
        }
        polygon->points = malloc((size_t)capacity * sizeof(*polygon->points));
        polygon->point_count = polygon->points == NULL ? 0 : (size_t)capacity;
        polygon->points_owned = polygon->points != NULL;
        polygon->edge_ids = malloc((size_t)capacity * sizeof(*polygon->edge_ids));
        polygon->edge_count = polygon->edge_ids == NULL ? 0 : (size_t)capacity;
        polygon->edges_owned = polygon->edge_ids != NULL;
        polygon->capacity = capacity;
        if(polygon->points == NULL || polygon->edge_ids == NULL) {
            polygon->capacity = polygon->count = 0; /* DC: the next one makes them */
            return path_error("original polygon merge payload allocation failed");
        }
    }
    start[0] = shared->scratch[0][0];
    start[1] = shared->scratch[0][1];
    for(int32_t i = 0; i < remaining; ++i) {
        float y = shared->scratch[i][1];
        if(y < start[1])
            continue;
        if(!(y <= start[1]) || !(shared->scratch[i][0] <= start[0])) {
            start[0] = shared->scratch[i][0];
            start[1] = y;
            selected = i;
        }
    }
    polygon->bounds[0] = polygon->bounds[2] = shared->scratch[selected][0];
    polygon->bounds[1] = polygon->bounds[3] = shared->scratch[selected][1];
    polygon->count = 0;
    for(;;) {
        int32_t emitted = polygon->count;
        if(polygon->points == NULL || (size_t)emitted >= polygon->point_count)
            return path_error("original polygon merge emission outside vertex backing");
        polygon->points[emitted][0] = shared->scratch[selected][0];
        polygon->points[emitted][1] = shared->scratch[selected][1];
        for(unsigned axis = 0; axis < 2; ++axis) {
            float coordinate = polygon->points[emitted][axis];
            if(!(polygon->bounds[axis] < coordinate))
                polygon->bounds[axis] = coordinate;
        }
        for(unsigned axis = 0; axis < 2; ++axis) {
            float coordinate = polygon->points[emitted][axis];
            if(polygon->bounds[axis + 2] <= coordinate)
                polygon->bounds[axis + 2] = coordinate;
        }
        polygon->count = path_wrap(polygon->count, 1);
        if(selected < remaining - 1) {
            float x = shared->scratch[remaining - 1][0], y = shared->scratch[remaining - 1][1];
            shared->scratch[selected][0] = x;
            shared->scratch[selected][1] = y;
        }
        --remaining;
        if(remaining == 0)
            break;
        int32_t best = -1;
        float best_turn = -1.0f, best_distance = -1.0f, best_heading = 0.0f;
        const float *current = polygon->points[emitted];
        for(int32_t i = 0; i < remaining; ++i) {
            float heading = path_polygon_heading(current, shared->scratch[i]);
            float turn = path_polygon_turn(heading, offset);
            if(turn < best_turn)
                continue;
            float distance = path_polygon_distance_squared(current, shared->scratch[i]);
            if(!(turn <= best_turn) || !(distance <= best_distance)) {
                best = i;
                best_turn = turn;
                best_heading = heading;
                best_distance = distance;
            }
        }
        if(best < 0)
            break;
        if(polygon->count >= 2) {
            float turn = path_polygon_turn(path_polygon_heading(current, start), offset);
            if(!(turn <= best_turn) ||
               (turn == best_turn &&
                !(path_polygon_distance_squared(current, start) <= best_distance)))
                break;
        }
        selected = best;
        offset = path_float_sub(360.0f, best_heading);
    }
    return 1;
}

int ps2_func_1E4EB0(ps2_path_polygon_view_t *polygon,
                    const ps2_path_polygon_view_t *other, ps2_path_polygon_shared_view_t *shared) {
    if(polygon == NULL || other == NULL || shared == NULL)
        return path_error("missing original polygon record/point merge state");
    for(int32_t i = 0; i < other->record_count; ++i) {
        if(other->records == NULL || (size_t)i >= other->record_slots)
            return path_error("original polygon merge outside source record backing");
        if(ps2_func_1E46E0(polygon, &other->records[i], 1) < 0)
            return -1;
    }
    return ps2_func_1E4820(polygon, other->points, other->count, other->point_count, shared);
}

int ps2_func_1E6F50(ps2_path_polygon_bank_view_t *self, int32_t request,
                    ps2_path_polygon_view_t **incoming_v0, size_t incoming_slots) {
    int32_t capacity;
    if(self == NULL)
        return path_error("missing original polygon bank reserve state");
    if(request < self->capacity)
        return 1;
    capacity = path_wrap(self->capacity, 256);
    if(capacity < request)
        capacity = request;
    if(capacity == 256) {
        if(self->initial_polygons == NULL || self->initial_polygon_slots < 256)
            return path_error("original polygon initial bank outside borrowed backing");
        memset(self->initial_polygons, 0, 256 * sizeof(*self->initial_polygons));
        incoming_v0 = self->initial_polygons;
        incoming_slots = self->initial_polygon_slots;
    }
    self->polygons = incoming_v0;
    self->polygon_slots = incoming_slots;
    self->capacity = capacity;
    return 1;
}

static int path_polygon_bank_slot(const ps2_path_polygon_bank_view_t *self,
                                  int32_t index, ps2_path_polygon_view_t ***slot) {
    uint32_t offset = ((uint32_t)index << 2) >> 2;
    if(self->polygons == NULL || (size_t)offset >= self->polygon_slots)
        return path_error("original polygon bank lookup outside borrowed backing");
    *slot = &self->polygons[offset];
    return 1;
}

int ps2_func_1E8200(ps2_path_polygon_bank_view_t *self, int32_t *index,
                    ps2_path_polygon_view_t **out) {
    ps2_path_polygon_view_t **slot, *polygon;
    if(self == NULL)
        return path_error("missing original polygon factory state");
    if(ps2_func_1E6F50(self, path_wrap(self->count, 1), NULL, 0) < 0)
        return -1;
    if(index == NULL)
        return path_error("missing original polygon factory index output");
    *index = self->count;
    if(path_polygon_bank_slot(self, *index, &slot) < 0)
        return -1;
    if(*slot == NULL) {
        if(self->pool == NULL || *index < 0 || (size_t)*index >= self->pool_count ||
           (uint32_t)*index > UINT32_MAX / 44)
            return path_error("original polygon factory outside global pool backing");
        polygon = &self->pool[*index];
        if(polygon->points != NULL || polygon->edge_ids != NULL || polygon->records != NULL)
            return path_error("original polygon factory cannot clear live pool payload");
        memset(polygon, 0, sizeof(*polygon));
        if(path_polygon_bank_slot(self, *index, &slot) < 0)
            return -1;
        *slot = polygon;
        if(ps2_func_1E3F90(*slot, self->shared) < 0) {
            *slot = NULL;
            return -1;
        }
    }
    self->count = path_wrap(self->count, 1);
    if(path_polygon_bank_slot(self, *index, &slot) < 0)
        return -1;
    if(out == NULL)
        return path_error("missing original polygon factory pointer output");
    *out = *slot;
    return 1;
}

int ps2_func_1E7EC0(ps2_path_polygon_bank_view_t *self,
                    const float lower[2], const float upper[2], int32_t *out) {
    ps2_path_polygon_view_t *selected = NULL, **slot;
    int32_t index = -1;
    int found = 0;
    if(self == NULL)
        return path_error("missing original polygon rectangle builder state");
    for(int32_t i = 0; i < self->count; ++i) {
        uint8_t outside[4];
        int overlap;
        if(path_polygon_bank_slot(self, i, &slot) < 0)
            return -1;
        overlap = ps2_func_1E4200(*slot, lower, upper, outside);
        if(overlap < 0)
            return -1;
        if(overlap == 1 || overlap == 2) {
            float corners[4][2];
            int32_t count = 0;
            if(path_polygon_bank_slot(self, i, &slot) < 0)
                return -1;
            selected = *slot;
            for(unsigned corner = 0; corner < 4; ++corner) {
                if(overlap == 2 && outside[corner] == 0)
                    continue;
                corners[count][0] = (corner == 0 || corner == 3) ? lower[0] : upper[0];
                corners[count][1] = corner < 2 ? lower[1] : upper[1];
                ++count;
            }
            if(ps2_func_1E4820(selected, corners, count, 4, self->shared) < 0)
                return -1;
        }
        if(overlap != 0) {
            index = i;
            found = 1;
            break;
        }
    }
    while(selected != NULL) {
        int merged = 0;
        for(int32_t i = 0; i < self->count; ++i) {
            ps2_path_polygon_view_t *other, **last;
            int overlap;
            if(path_polygon_bank_slot(self, i, &slot) < 0)
                return -1;
            other = *slot;
            if(other == selected || other == NULL)
                continue;
            overlap = ps2_func_1E4520(other, selected);
            if(overlap < 0)
                return -1;
            if((uint8_t)overlap == 0)
                continue;
            if(ps2_func_1E4EB0(selected, other, self->shared) < 0)
                return -1;
            if(path_polygon_bank_slot(self, path_wrap(self->count, -1), &last) < 0 ||
               path_polygon_bank_slot(self, i, &slot) < 0)
                return -1;
            *slot = *last;
            *last = other;
            if(index == path_wrap(self->count, -1))
                index = i;
            self->count = path_wrap(self->count, -1);
            merged = 1;
            break;
        }
        if(!merged)
            selected = NULL;
    }
    if(!found) {
        if(ps2_func_1E8200(self, &index, &selected) < 0 ||
           ps2_func_1E4140(selected, lower, upper) < 0)
            return -1;
    }
    if(out == NULL)
        return path_error("missing original polygon rectangle builder index output");
    *out = index;
    return 1;
}

static int path_polygon_input_word(const ps2_path_polygon_input_view_t *self,
                                    int32_t x, int32_t y, uint32_t *word) {
    const ps2_obstruction_grid_t *grid;
    size_t index;
    if(self == NULL || (grid = self->grid) == NULL || grid->tiles == NULL ||
       grid->width <= 0 || grid->height <= 0 || grid->width > 200 || grid->height > 200 ||
       x < 0 || y < 0 || x >= grid->width || y >= grid->height)
        return path_error("original polygon input outside obstruction word plane");
    index = (size_t)y * (size_t)grid->width + (size_t)x;
    if(index >= grid->tile_count)
        return path_error("original polygon input word outside physical backing");
    *word = grid->tiles[index];
    return 1;
}

static const ps2_scn_map_t *path_polygon_input_map(const ps2_path_polygon_input_view_t *self) {
    const ps2_scn_map_t *map;
    if(self == NULL || self->map_objects == NULL ||
       (map = self->map_objects->map) == NULL || map->tiles == NULL ||
       map->width <= 0 || map->height <= 0 || map->width > 200 || map->height > 200) {
        path_error("missing original polygon input map");
        return NULL;
    }
    return map;
}

static const ps2_scn_tile_t *path_polygon_input_tile(const ps2_path_polygon_input_view_t *self,
                                                    int32_t x, int32_t y) {
    const ps2_scn_map_t *map = path_polygon_input_map(self);
    if(map == NULL)
        return NULL;
    if(x < 0 || y < 0 || x >= map->width || y >= map->height) {
        path_error("original polygon input tile outside map backing");
        return NULL;
    }
    return &map->tiles[(size_t)y * (size_t)map->width + (size_t)x];
}

static int path_polygon_input_contains(const int32_t *ids, int32_t count,
                                        size_t slots, int32_t id, int *found) {
    *found = 0;
    for(int32_t i = 0; i < count; ++i) {
        if(ids == NULL || (size_t)i >= slots)
            return path_error("original polygon input ID scan outside borrowed backing");
        if(ids[i] == id) {
            *found = 1;
            break;
        }
    }
    return 1;
}

static int path_tile_object(const ps2_map_objects_t *map_objects,
                            const ps2_scn_tile_t *tile, size_t tile_index,
                            int32_t index, ps2_object_t **out) {
    if(map_objects == NULL || tile->f0D > 250 || map_objects->items == NULL ||
       map_objects->items[tile_index] == NULL)
        return path_error("original path tile object array outside sidecar backing");
    unsigned bucket = map_objects->bucket[tile->f0D];
    if(bucket >= 4 || index < 0 || index >= map_objects->pools[bucket].width)
        return path_error("original path tile object slot outside sidecar backing");
    *out = map_objects->items[tile_index][index];
    return 1;
}

int ps2_func_200A30(const ps2_map_objects_t *map_objects, int32_t x, int32_t y,
                    const int32_t *allow_ids, int32_t allow_count, size_t allow_slots) {
    const ps2_scn_map_t *map;
    if(map_objects == NULL || (map = map_objects->map) == NULL || map->tiles == NULL ||
       map->width <= 0 || map->height <= 0 || map->width > 200 || map->height > 200 ||
       x < 0 || y < 0 || x >= map->width || y >= map->height)
        return path_error("original movement-route obstacle tile outside map backing");
    size_t tile_index = (size_t)y * (size_t)map->width + (size_t)x;
    const ps2_scn_tile_t *tile = &map->tiles[tile_index];
    for(int32_t i = 0; i < tile->f0D; ++i) {
        ps2_object_t *object;
        float height;
        int found;
        if(path_tile_object(map_objects, tile, tile_index, i, &object) < 0 ||
           ps2_func_3675D0(object, &height) < 0)
            return -1;
        if(height <= 0.0f)
            continue;
        if(path_polygon_input_contains(allow_ids, allow_count, allow_slots,
                                        object->id, &found) < 0)
            return -1;
        if(!found)
            return 1;
    }
    return 0;
}

int ps2_func_200FF0(const int32_t *ids, int32_t count, size_t slots,
                    ps2_path_ignored_ids_view_t *output) {
    if(output == NULL)
        return path_error("missing original movement-route collected-ID output");
    output->count = 0;
    if(count <= 0)
        return 1;
    for(int32_t i = count; i >= 0; --i) {
        int found;
        if(ids == NULL || (size_t)i >= slots)
            return path_error("original movement-route collected IDs outside source backing");
        int32_t id = ids[i];
        int32_t scan_count = output->count < output->capacity ?
                             output->count : output->capacity;
        if(path_polygon_input_contains(output->ids, scan_count,
                                        output->storage_count, id, &found) < 0)
            return -1;
        if(found || path_wrap(output->capacity, UINT32_MAX) < output->count)
            continue;
        if(output->ids == NULL || output->count < 0 ||
           (size_t)output->count >= output->storage_count)
            return path_error("original movement-route collected IDs outside output backing");
        output->ids[output->count] = id;
        output->count = path_wrap(output->count, 1);
    }
    return 1;
}

int ps2_func_332C90(const struct ps2_object_registry *world,
                    int32_t player, int32_t unit_class, int32_t x, int32_t y,
                    int32_t *count, int32_t invert, int32_t *id) {
    const ps2_scn_map_t *map;
    if(count == NULL || id == NULL)
        return path_error("missing original tile owner/class query outputs");
    *id = -1;
    if(x < 0 || y < 0) {
        *count = 0;
        return 1;
    }
    if(world == NULL || (map = world->map) == NULL)
        return path_error("missing original tile owner/class query map");
    if(x >= map->width || y >= map->height) {
        *count = 0;
        return 1;
    }
    if(map->tiles == NULL || map->width <= 0 || map->height <= 0 ||
       map->width > 200 || map->height > 200)
        return path_error("original tile owner/class query outside map backing");
    size_t tile_index = (size_t)y * (size_t)map->width + (size_t)x;
    const ps2_scn_tile_t *tile = &map->tiles[tile_index];
    *count = tile->f0D;
    for(int32_t i = 0; i < tile->f0D; ++i) {
        ps2_object_t *object;
        if(world->map_objects == NULL || world->map_objects->map != map)
            return path_error("missing/mismatched original tile object sidecar");
        if(path_tile_object(world->map_objects, tile, tile_index, i, &object) < 0)
            return -1;
        if(object == NULL)
            return 1;
        if(player != -1) {
            if(object->owner == NULL)
                return path_error("missing original tile query object owner");
            int matching = object->owner->number == player;
            if((matching && invert != 0) || (!matching && invert == 0))
                continue;
        }
        if(object->master == NULL)
            return path_error("missing original tile query object master");
        if(object->master->unit_class == unit_class) {
            *id = object->id;
            return 1;
        }
    }
    return 1;
}

static int path_tile_route_direction(const ps2_path_tile_route_view_t *self,
                                     uint8_t x, uint8_t y, uint8_t *direction) {
    size_t index = (size_t)x * 255 + y;
    if(self->directions == NULL || index >= self->direction_slots)
        return path_error("original tile route direction outside borrowed backing");
    uint8_t word = self->directions[index];
    *direction = (word & 0xF8) == self->generation ? word & 7 : 255;
    return 1;
}

int ps2_func_200B50(ps2_path_tile_route_view_t *self, const struct ps2_object *object,
                    int32_t start_x, int32_t start_y, ps2_path_node_t *output,
                    int32_t player, int32_t unit_class) {
    static const int8_t delta[8][2] = {
        {1, 1}, {0, 1}, {-1, 1}, {-1, 0},
        {-1, -1}, {0, -1}, {1, -1}, {1, 0}
    };
    ps2_path_route_heap_record_t *current;
    uint8_t direction;
    if(output == NULL)
        return 0;
    output->f20 = 0;
    if(self == NULL || self->world == NULL)
        return path_error("missing original tile route controller/world");
    output->f14 = self->world->timestamp;
    if(path_route_heap_slot(self->heap, 1, &current) < 0)
        return -1;
    uint8_t x = current->x, y = current->y;
    if(path_tile_route_direction(self, x, y, &direction) < 0)
        return -1;
    if(object == NULL)
        return path_error("missing original tile route object height");
    float height = object->z;
    self->collected_count = 0;
    uint8_t previous = 255;
    for(uint32_t steps = 0; steps < 65536; ++steps) {
        float point[3] = {(float)x + 0.5f, height, (float)y + 0.5f};
        if(x == start_x && y == start_y)
            return ps2_func_1FD540(output, point);
        if(direction != previous) {
            int result = ps2_func_1FD540(output, point);
            if(result <= 0)
                return result;
        }
        if(unit_class != -1) {
            if(self->width <= 0 || self->height <= 0 ||
               self->width > 255 || self->height > 255)
                return path_error("original tile route neighborhood outside controller bounds");
            int32_t x0 = (int32_t)x - 1, x1 = (int32_t)x + 1;
            int32_t y0 = (int32_t)y - 1, y1 = (int32_t)y + 1;
            if(x0 < 0) {
                x0 = 0;
                ++x1;
            } else if(x1 >= self->width) {
                x1 = path_wrap(self->width, UINT32_MAX);
                --x0;
            }
            if(y0 < 0) {
                y0 = 0;
                ++y1;
            } else if(y1 >= self->height) {
                y1 = path_wrap(self->height, UINT32_MAX);
                --y0;
            }
            for(int32_t xx = x0; xx <= x1 && self->collected_count < 128; ++xx) {
                for(int32_t yy = y0; yy <= y1 && self->collected_count < 128; ++yy) {
                    int32_t count = 0, id;
                    if(ps2_func_332C90(self->world, player, unit_class, xx, yy,
                                       &count, 0, &id) < 0)
                        return -1;
                    if(id == -1)
                        continue;
                    if(self->collected_ids == NULL || self->collected_count < 0 ||
                       (size_t)self->collected_count >= self->collected_slots)
                        return path_error("original tile route collection outside backing");
                    self->collected_ids[self->collected_count] = id;
                    self->collected_count = path_wrap(self->collected_count, 1);
                }
            }
        }
        if(direction >= 8)
            return path_error("original tile route has no advancing direction");
        previous = direction;
        x = (uint8_t)((int32_t)x + delta[direction][0]);
        y = (uint8_t)((int32_t)y + delta[direction][1]);
        if(path_tile_route_direction(self, x, y, &direction) < 0)
            return -1;
    }
    return path_error("original byte-coordinate tile route contains a cycle");
}

static inline int path_tile_search_index(int32_t x, int32_t y, size_t *index) {
    if(x < 0 || y < 0 || x > 255 || y > 255)
        return path_error("original tile-search coordinate outside byte backing");
    *index = (size_t)x * 255 + (size_t)y;
    return 1;
}

static inline int path_tile_search_direction(const ps2_path_tile_search_view_t *self,
                                       int32_t x, int32_t y, uint8_t *direction) {
    size_t index;
    if(path_tile_search_index(x, y, &index) < 0)
        return -1;
    if(self->directions == NULL || index >= self->direction_slots)
        return path_error("original tile-search direction outside backing");
    uint8_t word = self->directions[index];
    *direction = (word & 0xF8) == self->generation ? word & 7 : 255;
    return 1;
}

static inline int path_tile_search_score(const ps2_path_tile_search_view_t *self,
                                   int32_t x, int32_t y, int32_t **score) {
    size_t index;
    if(path_tile_search_index(x, y, &index) < 0)
        return -1;
    if(self->scores == NULL || index >= self->score_slots)
        return path_error("original tile-search score outside backing");
    *score = &self->scores[index];
    return 1;
}

static int path_tile_search_word(const ps2_path_tile_search_view_t *self,
                                  int32_t x, int32_t y, uint32_t *word) {
    const ps2_obstruction_grid_t *grid = self->obstructions;
    if(grid == NULL || grid->tiles == NULL || grid->width <= 0 || grid->height <= 0 ||
       grid->width > 200 || grid->height > 200 || x < 0 || y < 0 ||
       x >= grid->width || y >= grid->height)
        return path_error("original tile-search obstruction word outside grid");
    size_t index = (size_t)y * (size_t)grid->width + (size_t)x;
    if(index >= grid->tile_count)
        return path_error("original tile-search obstruction word outside backing");
    *word = grid->tiles[index];
    return 1;
}

static const ps2_scn_tile_t *path_tile_search_tile(const ps2_path_tile_search_view_t *self,
                                                  int32_t x, int32_t y, size_t *index) {
    const ps2_scn_map_t *map = self->map_objects != NULL ? self->map_objects->map : NULL;
    if(map == NULL || map->tiles == NULL || map->width <= 0 || map->height <= 0 ||
       map->width > 200 || map->height > 200 || x < 0 || y < 0 ||
       x >= map->width || y >= map->height) {
        path_error("original tile-search terrain tile outside map backing");
        return NULL;
    }
    *index = (size_t)y * (size_t)map->width + (size_t)x;
    return &map->tiles[*index];
}

static int path_tile_search_override(const ps2_path_tile_search_view_t *self,
                                      size_t which, int32_t *value) {
    size_t index = 128 + which;
    if(self->collected_ids == NULL || index >= self->collected_slots)
        return path_error("original tile-search overlapping terrain override outside backing");
    *value = self->collected_ids[index];
    return 1;
}

static int path_tile_search_push(ps2_path_tile_search_view_t *self,
                                  int32_t x, int32_t y, int32_t score) {
    ps2_path_route_heap_record_t *slot;
    self->heap.count = path_wrap(self->heap.count, 1);
    if(path_route_heap_slot(&self->heap, self->heap.count, &slot) < 0)
        return -1;
    slot->x = (uint8_t)x;
    slot->y = (uint8_t)y;
    slot->cost = score;
    return ps2_func_2010C0(&self->heap, self->heap.count);
}

static int path_tile_search_finish(ps2_path_tile_search_view_t *self,
                                    const ps2_object_t *object, int32_t start_x,
                                    int32_t start_y, int32_t player, int32_t unit_class,
                                    ps2_path_node_t *output) {
    if(output == NULL)
        return 1;
    ps2_path_tile_route_view_t route = {
        .world = self->world, .heap = &self->heap, .directions = self->directions,
        .direction_slots = self->direction_slots, .width = self->width, .height = self->height,
        .generation = self->generation, .collected_count = self->collected_count,
        .collected_ids = self->collected_ids, .collected_slots = self->collected_slots
    };
    int result = ps2_func_200B50(&route, object, start_x, start_y, output, player, unit_class);
    self->collected_count = route.collected_count;
    if(result == 0)
        output->f20 = 0;
    return result;
}

static int path_tile_search_wall(const ps2_path_tile_search_view_t *self,
                                  const ps2_object_t *object, int32_t x, int32_t y,
                                  uint32_t word) {
    const ps2_object_player_t *owner = object->owner;
    if(owner == NULL || owner->vtable == NULL || owner->vtable->is_ally == NULL)
        return path_error("unbound original tile-search owner ally vt+24");
    int allied = owner->vtable->is_ally(owner, (int32_t)(word >> 16));
    if(allied <= 0)
        return allied;
    size_t index;
    const ps2_scn_tile_t *tile = path_tile_search_tile(self, x, y, &index);
    if(tile == NULL)
        return -1;
    if((tile->f0B & 0x60) == 0)
        return 0;
    int32_t anchor_x, anchor_y;
    int result = ps2_func_1CA560(self->map_objects->map, x, y, &anchor_x, &anchor_y);
    if(result <= 0)
        return result;
    tile = path_tile_search_tile(self, anchor_x, anchor_y, &index);
    if(tile == NULL)
        return -1;
    uint8_t count = tile->f0D;
    for(int32_t i = 0; i < count; ++i) {
        ps2_object_t *member;
        if(path_tile_object(self->map_objects, tile, index, i, &member) < 0)
            return -1;
        if(member == NULL || member->master == NULL)
            return path_error("missing original tile-search wall member/master");
        if(member->master->unit_class != 39)
            continue;
        if(member->vtable == NULL || member->vtable->ignore_obstruction == NULL)
            return path_error("unbound original tile-search wall vt+2C0");
        result = member->vtable->ignore_obstruction(member, owner->number);
        return result < 0 ? -1 : result == 1;
    }
    return 0;
}

/* The search visits thousands of tiles per order. When every backing covers the
 * whole byte-coordinate plane and the map, the checks of the helpers above are
 * made once here; otherwise the helpers run and diagnose the access. */
static int path_tile_search_ready(const ps2_path_tile_search_view_t *self) {
    const ps2_obstruction_grid_t *grid = self->obstructions;
    const ps2_map_objects_t *objects = self->map_objects;
    const ps2_scn_map_t *map = objects != NULL ? objects->map : NULL;
    return self->directions != NULL && self->direction_slots >= 65025 &&
           self->scores != NULL && self->score_slots >= 65025 &&
           self->diagonal_costs != NULL && self->diagonal_slots >= 256 &&
           self->width > 0 && self->height > 0 && self->width <= 200 && self->height <= 200 &&
           grid != NULL && grid->tiles != NULL &&
           grid->width == self->width && grid->height == self->height &&
           grid->tile_count >= (size_t)grid->width * (size_t)grid->height &&
           map != NULL && map->tiles != NULL &&
           map->width == self->width && map->height == self->height;
}

static inline int32_t path_tile_search_estimate(const int32_t *diagonal_costs,
                                                int32_t x0, int32_t y0,
                                                int32_t x1, int32_t y1) {
    int32_t dx = x1 < x0 ? x0 - x1 : x1 - x0, dy = y1 < y0 ? y0 - y1 : y1 - y0;
    return dx < dy ? diagonal_costs[dx & 255] + (dy - dx) * 16
                   : diagonal_costs[dy & 255] + (dx - dy) * 16;
}

static inline int path_tile_search_occupied(const ps2_path_tile_search_view_t *self,
                                            int ready, int32_t x, int32_t y,
                                            const int32_t *allow_ids, int32_t allow_count) {
    if(ready && x >= 0 && y >= 0 && x < self->width && y < self->height &&
       self->map_objects->map->tiles[(size_t)y * (size_t)self->width + (size_t)x].f0D == 0)
        return 0;
    return ps2_func_200A30(self->map_objects, x, y, allow_ids, allow_count, 255);
}

static inline int path_tile_search_obstruction(const ps2_path_tile_search_view_t *self,
                                               int ready, int32_t x, int32_t y,
                                               uint32_t *word) {
    if(ready && x >= 0 && y >= 0 && x < self->width && y < self->height) {
        *word = self->obstructions->tiles[(size_t)y * (size_t)self->width + (size_t)x];
        return 1;
    }
    return path_tile_search_word(self, x, y, word);
}

/* 1FF060 lets a route start on the far edge, one tile past the last row, and
 * then reads beside it past the table. Nothing is open there. */
static inline int path_tile_search_beside(const ps2_path_tile_search_view_t *self,
                                          int ready, int32_t x, int32_t y, uint32_t *word) {
    const ps2_obstruction_grid_t *grid = self->obstructions;
    if(grid != NULL && (x == grid->width || y == grid->height)) {
        *word = UINT32_MAX;
        return 1;
    }
    return path_tile_search_obstruction(self, ready, x, y, word);
}

/* What a search without an end reads from the map, one byte for each tile. */
enum { TILE_MEMO_ENTRIES = 24, TILE_MEMO_POINTS = 64, TILE_MEMO_BYTES = 48 * 1024 };
enum { TILE_MEMO_CLOSED = 1, TILE_MEMO_OBSTACLE = 2, TILE_MEMO_GATE = 4,
       TILE_MEMO_OCCUPIED = 8, TILE_MEMO_READ = 0xFE, TILE_MEMO_UNREAD = 0xFF };

/* All that the search takes from outside the map, compared as a whole. */
typedef struct {
    int32_t object, start_x, start_y, goal_x, goal_y, target_x, target_y;
    int32_t min_x, min_y, max_x, max_y, has_target, budget, limit, alternate;
    int32_t allow_count, output;
    uint32_t terrain_mask, obstacle_mask;
    float margin, object_distance;
} path_tile_memo_key_t;

typedef struct {
    path_tile_memo_key_t key;
    int32_t *allow_ids;
    uint8_t *cells;              /* NULL: seen once, or not worth keeping */
    size_t size;
    int32_t x, y, width, height; /* the part of the map in cells */
    int32_t best, expanded;
    uint32_t used, count;
    uint8_t seen, wait, failed;
    uint8_t points[TILE_MEMO_POINTS][2];
} path_tile_memo_entry_t;

struct ps2_path_tile_memo {
    path_tile_memo_entry_t entries[TILE_MEMO_ENTRIES];
    size_t bytes;
    uint32_t clock, answers;
};

struct ps2_path_tile_memo *ps2_path_tile_memo_create(void) {
    return ps2_memory_calloc(1, sizeof(struct ps2_path_tile_memo));
}

uint32_t ps2_path_tile_memo_answers(const struct ps2_path_tile_memo *memo) {
    return memo != NULL ? memo->answers : 0;
}

static void path_tile_memo_forget(struct ps2_path_tile_memo *memo,
                                  path_tile_memo_entry_t *entry) {
    free(entry->cells);
    entry->cells = NULL;
    memo->bytes -= entry->size;
    entry->size = 0;
}

void ps2_path_tile_memo_release(struct ps2_path_tile_memo *memo) {
    if(memo == NULL)
        return;
    for(int i = 0; i < TILE_MEMO_ENTRIES; ++i) {
        path_tile_memo_forget(memo, &memo->entries[i]);
        free(memo->entries[i].allow_ids);
    }
    free(memo);
}

/* The entry of this search, or the oldest one made ready for it. */
static path_tile_memo_entry_t *path_tile_memo_entry(struct ps2_path_tile_memo *memo,
                                                    const path_tile_memo_key_t *key,
                                                    const int32_t *allow_ids) {
    const size_t size = (size_t)key->allow_count * sizeof(*allow_ids);
    path_tile_memo_entry_t *oldest = &memo->entries[0];
    ++memo->clock;
    for(int i = 0; i < TILE_MEMO_ENTRIES; ++i) {
        path_tile_memo_entry_t *entry = &memo->entries[i];
        if(entry->allow_ids != NULL && memcmp(&entry->key, key, sizeof(*key)) == 0 &&
           memcmp(entry->allow_ids, allow_ids, size) == 0) {
            entry->used = memo->clock;
            return entry;
        }
        if(entry->used < oldest->used)
            oldest = entry;
    }
    path_tile_memo_forget(memo, oldest);
    free(oldest->allow_ids);
    memset(oldest, 0, sizeof(*oldest));
    oldest->allow_ids = malloc(size);
    if(oldest->allow_ids == NULL)
        return NULL;
    memcpy(oldest->allow_ids, allow_ids, size);
    oldest->key = *key;
    oldest->used = memo->clock;
    return oldest;
}

/* The answers that 1FF060 gets about one tile, for any of its neighbours. */
static int path_tile_memo_read(const ps2_path_tile_search_view_t *self,
                               const ps2_object_t *object, const path_tile_memo_key_t *key,
                               const int32_t *allow_ids, int32_t x, int32_t y) {
    const size_t tile = (size_t)y * (size_t)self->width + (size_t)x;
    const uint32_t word = self->obstructions->tiles[tile];
    int cell = 0;
    if((word & key->terrain_mask) != 0)
        return TILE_MEMO_CLOSED;
    if((word & key->obstacle_mask) != 0) {
        cell = TILE_MEMO_OBSTACLE;
        if(((word & 0x3F00) >> 8) == 5) {
            int allowed = path_tile_search_wall(self, object, x, y, word);
            if(allowed < 0)
                return -1;
            if(allowed)
                cell |= TILE_MEMO_GATE;
        }
    }
    if(cell == TILE_MEMO_OBSTACLE &&
       !(key->has_target && ((x == key->target_x && y == key->target_y) ||
                             (x >= key->min_x && x <= key->max_x &&
                              y >= key->min_y && y <= key->max_y))))
        return cell;
    if(self->map_objects->map->tiles[tile].f0D != 0) {
        int occupied = ps2_func_200A30(self->map_objects, x, y, allow_ids,
                                       key->allow_count, 255);
        if(occupied < 0)
            return -1;
        if(occupied == 1)
            cell |= TILE_MEMO_OCCUPIED;
    }
    return cell;
}

static int path_tile_memo_valid(const ps2_path_tile_search_view_t *self,
                                const ps2_object_t *object,
                                const path_tile_memo_entry_t *entry) {
    const uint8_t *cell = entry->cells;
    for(int32_t y = entry->y; y < entry->y + entry->height; ++y)
        for(int32_t x = entry->x; x < entry->x + entry->width; ++x, ++cell)
            if(*cell != TILE_MEMO_UNREAD &&
               path_tile_memo_read(self, object, &entry->key, entry->allow_ids, x, y) != *cell)
                return 0;
    return 1;
}

/* Keeps a search that has just ended without a way. It read the tiles it went
 * into and those beside them, and no others. box: the ones it went into. */
static void path_tile_memo_keep(const ps2_path_tile_search_view_t *self,
                                const ps2_object_t *object, path_tile_memo_entry_t *entry,
                                const int32_t box[4], int32_t best) {
    static const int8_t delta[8][2] = {
        {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}, {1, 0}
    };
    struct ps2_path_tile_memo *memo = self->memo;
    const int32_t x0 = box[0] > 0 ? box[0] - 1 : 0, y0 = box[1] > 0 ? box[1] - 1 : 0;
    const int32_t x1 = box[2] < self->width - 1 ? box[2] + 1 : self->width - 1;
    const int32_t y1 = box[3] < self->height - 1 ? box[3] + 1 : self->height - 1;
    const size_t size = (size_t)(x1 - x0 + 1) * (size_t)(y1 - y0 + 1);
    int32_t x = self->heap.records[1].x, y = self->heap.records[1].y;
    uint8_t previous = 255;
    path_tile_memo_forget(memo, entry);
    entry->count = 0;
    for(;;) { /* 200B50: a point at every turn */
        const uint8_t stored = self->directions[(size_t)x * 255 + (size_t)y];
        const uint8_t direction = (stored & 0xF8) == self->generation ? stored & 7 : 255;
        const int last = x == entry->key.start_x && y == entry->key.start_y;
        if(last || direction != previous) {
            if(entry->count == TILE_MEMO_POINTS)
                return;
            entry->points[entry->count][0] = (uint8_t)x;
            entry->points[entry->count++][1] = (uint8_t)y;
        }
        if(last)
            break;
        if(direction == 255)
            return;
        previous = direction;
        x += delta[direction][0];
        y += delta[direction][1];
    }
    if(memo->bytes + size > TILE_MEMO_BYTES || (entry->cells = malloc(size)) == NULL)
        return;
    entry->size = size;
    memo->bytes += size;
    entry->x = x0;
    entry->y = y0;
    entry->width = x1 - x0 + 1;
    entry->height = y1 - y0 + 1;
    entry->best = best;
    entry->expanded = self->expanded;
    memset(entry->cells, TILE_MEMO_UNREAD, size);
    for(x = box[0]; x <= box[2]; ++x)
        for(y = box[1]; y <= box[3]; ++y) {
            if((self->directions[(size_t)x * 255 + (size_t)y] & 0xF8) != self->generation &&
               (x != entry->key.start_x || y != entry->key.start_y))
                continue;
            for(int32_t yy = y > 0 ? y - 1 : 0; yy <= y + 1 && yy <= y1; ++yy)
                for(int32_t xx = x > 0 ? x - 1 : 0; xx <= x + 1 && xx <= x1; ++xx)
                    entry->cells[(yy - y0) * entry->width + (xx - x0)] = TILE_MEMO_READ;
        }
    uint8_t *cell = entry->cells;
    for(y = y0; y <= y1; ++y)
        for(x = x0; x <= x1; ++x, ++cell) {
            if(*cell != TILE_MEMO_READ)
                continue;
            int value = path_tile_memo_read(self, object, &entry->key, entry->allow_ids, x, y);
            if(value < 0) {
                path_tile_memo_forget(memo, entry);
                return;
            }
            *cell = (uint8_t)value;
        }
}

/* The end of 1FF060 with the route of 200B50, from the memo. */
static int path_tile_memo_answer(ps2_path_tile_search_view_t *self,
                                 const ps2_object_t *object,
                                 const path_tile_memo_entry_t *entry,
                                 float *cost, ps2_path_node_t *output) {
    ++self->memo->answers;
    self->expanded = entry->expanded;
    if(output != NULL) {
        output->f20 = 0;
        output->f14 = self->world->timestamp;
        for(uint32_t i = 0; i < entry->count; ++i) {
            float point[3] = {(float)entry->points[i][0] + 0.5f, object->z,
                              (float)entry->points[i][1] + 0.5f};
            int result = ps2_func_1FD540(output, point);
            if(result == 0)
                output->f20 = 0;
            if(result <= 0)
                return result;
        }
    }
    if(cost != NULL)
        *cost = (float)entry->best;
    return 0;
}

int ps2_func_1FF060(ps2_path_tile_search_view_t *self,
                    int32_t start_x, int32_t start_y, int32_t goal_x, int32_t goal_y,
                    const struct ps2_object *object, int32_t target_id,
                    float *cost, float margin, int32_t player, int32_t unit_class,
                    ps2_path_node_t *output, uint8_t alternate_proximity) {
    static const uint32_t excluded[9] = {0x38, 0x70, 0xE0, 0xC1, 0x83, 7, 0xE, 0x1C, 0};
    static const int8_t step[8][2] = {
        {-1, -1}, {1, 0}, {1, 0}, {0, 1}, {0, 1}, {-1, 0}, {-1, 0}, {0, -1}
    };
    static const int8_t adjacent[4][4] = {
        {1, 0, 0, 1}, {0, 1, -1, 0}, {-1, 0, 0, -1}, {0, -1, 1, 0}
    };
    int32_t target_x = goal_x, target_y = goal_y;
    int32_t min_x = goal_x, max_x = goal_x, min_y = goal_y, max_y = goal_y;
    ps2_object_t *target = NULL;
    if(object == NULL) {
        if(output != NULL)
            output->f20 = 0;
        if(cost != NULL)
            *cost = 0.0f;
        return 0;
    }
    if(start_x < 0 || start_y < 0) {
        if(cost != NULL)
            *cost = 0.0f;
        if(output != NULL)
            output->f20 = 0;
        return 0;
    }
    if(self == NULL)
        return path_error("missing original tile-search controller");
    if(self->width < start_x || self->width < start_y || goal_x < 0 || goal_y < 0 ||
       self->width < goal_x || self->width < goal_y) {
        if(cost != NULL)
            *cost = 0.0f;
        if(output != NULL)
            output->f20 = 0;
        return 0;
    }
    if(target_id != -1) {
        if(self->world == NULL && target_id >= 0)
            return path_error("missing original tile-search target registry");
        target = ps2_func_332E60(self->world, target_id);
    }
    if(target != NULL) {
        float distance;
        if(ps2_func_2690D0(object, target, &distance) < 0)
            return -1;
        if(distance <= margin) {
            if(cost != NULL)
                *cost = 0.0f;
            if(output != NULL)
                output->f20 = 0;
            return 1;
        }
        target_x = ps2_func_123350(target->x);
        target_y = ps2_func_123350(target->y);
        if(target->master == NULL)
            return path_error("missing original tile-search target footprint master");
        min_x = ps2_func_123350(target->x - target->master->size_x);
        min_y = ps2_func_123350(target->y - target->master->size_y);
        max_x = ps2_func_123350((target->x + target->master->size_x) - 0.01f);
        max_y = ps2_func_123350((target->y + target->master->size_y) - 0.01f);
    }
    if(!(margin <= 1.0f) && target == NULL &&
       ps2_func_2008B0(start_x, start_y, goal_x, goal_y) < margin) {
        if(cost != NULL)
            *cost = 0.0f;
        if(output != NULL)
            output->f20 = 0;
        return 1;
    }
    if(object->vtable == NULL || object->vtable->speed == NULL)
        return path_error("unbound original tile-search speed vt+114");
    float speed;
    if(object->vtable->speed(object, &speed) < 0)
        return -1;
    if(speed == 0.0f) {
        if(object->master == NULL)
            return path_error("missing original zero-speed tile-search master");
        if(object->master->id != 42) {
            if(cost != NULL)
                *cost = 0.0f;
            if(output != NULL)
                output->f20 = 0;
            return 0;
        }
    }
    if(self->world == NULL || object->master == NULL || self->terrain == NULL ||
       self->terrain->costs == NULL || object->master->terrain_effect_id < 0 ||
       (size_t)object->master->terrain_effect_id >= self->terrain->cost_bank_count)
        return path_error("missing original tile-search world terrain-cost bank");
    int bank = object->master->terrain_effect_id;
    int mask = ps2_func_1EE540(self->terrain->costs[bank], self->terrain->cost_count);
    if(mask < 0)
        return -1;
    uint32_t terrain_mask = (uint32_t)mask ^ 0xFF;
    bank = object->master->terrain_effect_id;
    mask = ps2_func_1EE540(self->terrain->costs[bank], self->terrain->cost_count);
    if(mask < 0)
        return -1;
    uint32_t obstacle_mask = ((uint32_t)mask ^ 0xFF) | 0x4000;
    self->collected_count = 0;
    int32_t allow_ids[255], allow_count = 1;
    allow_ids[0] = object->id;
    if(target != NULL)
        allow_ids[allow_count++] = target->id;
    if(object->f64 == -1) {
        for(int32_t i = 0; i < object->f5C && allow_count < 255; ++i) {
            const int32_t *ids = object->f58;
            if(ids == NULL || (size_t)i >= self->member_id_slots)
                return path_error("original tile-search member IDs outside object+58 backing");
            ps2_object_t *member = ps2_func_332E60(self->world, ids[i]);
            if(member == NULL || member->id == object->id)
                continue;
            if(member->vtable == NULL || member->vtable->is_path_ignored == NULL)
                return path_error("unbound original tile-search whitelist vt+148");
            int ignored = member->vtable->is_path_ignored(member);
            if(ignored < 0)
                return -1;
            if(((uint32_t)ignored & 0xFF) != 1) {
                if(member->vtable->is_moving == NULL)
                    return path_error("unbound original tile-search whitelist vt+270");
                int moving = member->vtable->is_moving(member);
                if(moving < 0)
                    return -1;
                if(moving != 1)
                    continue;
            }
            allow_ids[allow_count++] = member->id;
        }
    } else {
        ps2_group_t *group;
        if(ps2_func_333B30(self->world->groups, object->f64, &group) < 0)
            return -1;
        if(group != NULL) {
            for(int32_t i = 0; i < group->count && allow_count < 255; ++i) {
                if(group->ids == NULL || (size_t)i >= group->capacity)
                    return path_error("original tile-search group IDs outside backing");
                int32_t id = group->ids[i];
                if(id != object->id)
                    allow_ids[allow_count++] = id;
            }
        }
    }
    if(self->generation >= 0xF0) {
        self->generation = 0;
        if(self->directions == NULL || self->direction_slots < 65025)
            return path_error("original tile-search generation reset outside backing");
        memset(self->directions, 0xFF, 65025);
    } else {
        self->generation = (uint8_t)(self->generation + 8);
    }
    self->heap.count = 1;
    self->expanded = 0;
    int32_t best;
    if(ps2_func_200910(start_x, start_y, goal_x, goal_y, self->diagonal_costs,
                        self->diagonal_slots, &best) < 0)
        return -1;
    int32_t *score;
    if(path_tile_search_score(self, start_x, start_y, &score) < 0)
        return -1;
    *score = best;
    ps2_path_route_heap_record_t *current, *sentinel;
    if(path_route_heap_slot(&self->heap, 1, &current) < 0)
        return -1;
    current->x = (uint8_t)start_x;
    current->y = (uint8_t)start_y;
    current->cost = best;
    if(path_route_heap_slot(&self->heap, 0, &sentinel) < 0)
        return -1;
    sentinel->cost = -2000000000;
    uint8_t best_x = current->x, best_y = current->y;
    int32_t distance = ps2_func_123350(ps2_func_2008E0(start_x, start_y, goal_x, goal_y));
    int32_t limit = path_wrap(0, (uint32_t)self->budget * (uint32_t)distance) / 100;
    if(object->owner == NULL)
        return path_error("missing original tile-search player+00 budget owner");
    if(object->owner->resource_f00 == 1)
        limit = path_wrap(0, (uint32_t)distance * 2500) / 100;
    int32_t iterations = 0;
    const int ready = path_tile_search_ready(self) &&
                      goal_x < 200 && goal_y < 200;
    /* The same eight steps, as distances in the tables, for a tile whose
     * neighbours are all inside the map. */
    const int32_t width = self->width;
    const int32_t near_tile[8] = {-width - 1, -width, -width + 1, 1,
                                  width + 1, width, width - 1, -1};
    const ps2_scn_tile_t *const tiles = ready ? self->map_objects->map->tiles : NULL;
    const uint32_t *const words = ready ? self->obstructions->tiles : NULL;
    const uint32_t closed_mask = terrain_mask | obstacle_mask;
    /* Neither of them moves during the search. */
    float object_distance = 0.0f;
    if(target != NULL && ps2_func_2690D0(object, target, &object_distance) < 0)
        return -1;
    path_tile_memo_entry_t *entry = NULL;
    if(self->memo != NULL && ready && unit_class == -1 &&
       start_x < width && start_y < self->height &&
       self->collected_ids != NULL && self->collected_slots >= 131 &&
       self->collected_ids[128] == -1 && self->collected_ids[129] == -1 &&
       self->collected_ids[130] == -1) {
        const path_tile_memo_key_t key = {
            .object = object->id, .start_x = start_x, .start_y = start_y,
            .goal_x = goal_x, .goal_y = goal_y, .target_x = target_x, .target_y = target_y,
            .min_x = min_x, .min_y = min_y, .max_x = max_x, .max_y = max_y,
            .has_target = target != NULL, .budget = self->budget, .limit = limit,
            .alternate = alternate_proximity, .allow_count = allow_count,
            .output = output != NULL, .terrain_mask = terrain_mask,
            .obstacle_mask = obstacle_mask, .margin = margin,
            .object_distance = object_distance
        };
        entry = path_tile_memo_entry(self->memo, &key, allow_ids);
        if(entry != NULL && entry->cells != NULL) {
            if(path_tile_memo_valid(self, object, entry)) {
                entry->failed = 0;
                return path_tile_memo_answer(self, object, entry, cost, output);
            }
            /* The map changes there: longer each time before keeping it again. */
            path_tile_memo_forget(self->memo, entry);
            if(entry->failed < 4)
                ++entry->failed;
            entry->wait = (uint8_t)((1 << entry->failed) - 2);
        }
    }
    int32_t box[4] = {start_x, start_y, start_x, start_y};
    const int32_t height = self->height;
    const int32_t *const diagonal_costs = self->diagonal_costs;
    const int32_t straight_step = ready ? diagonal_costs[0] + 16 : 0;
    const int32_t diagonal_step = ready ? diagonal_costs[1] : 0;
    uint8_t *const directions = self->directions;
    int32_t *const scores = self->scores;
    const uint8_t generation = self->generation;
    while(self->heap.count > 0) {
        if((self->budget != -1 && limit < iterations) || iterations >= 20001)
            break;
        if(path_route_heap_slot(&self->heap, 1, &current) < 0)
            return -1;
        int32_t current_x = current->x, current_y = current->y, heuristic;
        if(ready)
            heuristic = path_tile_search_estimate(self->diagonal_costs, current_x, current_y,
                                                  goal_x, goal_y);
        else if(ps2_func_2009A0(current_x, current_y, goal_x, goal_y, self->diagonal_costs,
                                 self->diagonal_slots, &heuristic) < 0)
            return -1;
        /* Whole coordinates are less than 1 apart (2008E0) only when equal. */
        int arrived = current_x == goal_x && current_y == goal_y;
        if(target != NULL)
            arrived |= object_distance - margin < 1.0e-7f;
        else if(alternate_proximity)
            arrived = ps2_func_2008E0(current_x, current_y, goal_x, goal_y) - margin < 1.0e-7f;
        if(arrived || (current_x >= min_x && current_x <= max_x &&
                       current_y >= min_y && current_y <= max_y)) {
            int result = path_tile_search_finish(self, object, start_x, start_y,
                                                 player, unit_class, output);
            if(result <= 0)
                return result;
            if(cost != NULL) {
                if(path_tile_search_score(self, current_x, current_y, &score) < 0)
                    return -1;
                *cost = (float)*score;
            }
            return 1;
        }
        if(heuristic < best) {
            best = heuristic;
            best_x = current->x;
            best_y = current->y;
        }
        self->expanded = path_wrap(self->expanded, 1);
        ps2_path_route_heap_record_t *last;
        if(path_route_heap_slot(&self->heap, self->heap.count, &last) < 0)
            return -1;
        current->x = last->x;
        current->y = last->y;
        current->cost = last->cost;
        self->heap.count = path_wrap(self->heap.count, UINT32_MAX);
        if(ps2_func_201190(&self->heap, 1) < 0)
            return -1;
        int32_t x = current_x, y = current_y;
        /* No neighbour writes the direction or score of the current tile. */
        uint8_t previous;
        if(path_tile_search_direction(self, current_x, current_y, &previous) < 0 ||
           path_tile_search_score(self, current_x, current_y, &score) < 0)
            return -1;
        const int32_t current_score = *score, current_h = heuristic;
        const int inside = ready && current_x > 0 && current_y > 0 &&
                           current_x < width - 1 && current_y < self->height - 1;
        const int32_t current_tile = current_y * width + current_x;
        const uint32_t left_out = excluded[previous < 8 ? previous : 8];
        for(unsigned direction = 0; direction < 8; ++direction) {
            x += step[direction][0];
            y += step[direction][1];
            if((left_out >> direction & 1u) != 0)
                continue;
            if(x < 0 || y < 0 || x >= width || y >= height ||
               (x == start_x && y == start_y))
                continue;
            int32_t movement, candidate_h, candidate_score;
            if(ready) {
                movement = (direction & 1) != 0 ? straight_step : diagonal_step;
                candidate_h = path_tile_search_estimate(diagonal_costs, x, y, goal_x, goal_y);
            } else if(ps2_func_2009A0(current_x, current_y, x, y, self->diagonal_costs,
                                      self->diagonal_slots, &movement) < 0 ||
                      ps2_func_200910(x, y, goal_x, goal_y, self->diagonal_costs,
                                      self->diagonal_slots, &candidate_h) < 0)
                return -1;
            candidate_score = path_wrap(current_score, 0u - (uint32_t)current_h);
            candidate_score = path_wrap(candidate_score, (uint32_t)movement + (uint32_t)candidate_h);
            uint8_t visited;
            if(ready) {
                uint8_t stored = directions[(size_t)x * 255 + (size_t)y];
                visited = (stored & 0xF8) == generation ? stored & 7 : 255;
            } else if(path_tile_search_direction(self, x, y, &visited) < 0)
                return -1;
            if(visited < 8) {
                if(ready)
                    score = &scores[(size_t)x * 255 + (size_t)y];
                else if(path_tile_search_score(self, x, y, &score) < 0)
                    return -1;
                if(candidate_score >= *score)
                    continue;
            }
            const int target_tile = (x == target_x && y == target_y) ||
                                    (x >= min_x && x <= max_x && y >= min_y && y <= max_y);
            if(inside) {
                /* Nothing on the tile, nor beside a diagonal step: not blocked. */
                const int32_t tile = current_tile + near_tile[direction];
                uint32_t closed = words[tile] & closed_mask;
                closed |= tiles[tile].f0D;
                if((direction & 1) == 0 && closed == 0) {
                    const int32_t before = current_tile + near_tile[(direction + 7) & 7];
                    const int32_t after = current_tile + near_tile[direction + 1];
                    closed = ((words[before] | words[after]) & closed_mask) |
                             tiles[before].f0D | tiles[after].f0D;
                }
                if(closed == 0)
                    goto open;
            }
            uint32_t word;
            if(path_tile_search_obstruction(self, ready, x, y, &word) < 0)
                return -1;
            int blocked = (terrain_mask & word) != 0;
            if(!blocked && (direction & 1) == 0) {
                const int8_t *offsets = adjacent[direction / 2];
                for(unsigned side = 0; side < 2; ++side) {
                    uint32_t neighbor;
                    if(path_tile_search_beside(self, ready, x + offsets[side * 2],
                                               y + offsets[side * 2 + 1], &neighbor) < 0)
                        return -1;
                    if((terrain_mask & neighbor) != 0) {
                        blocked = 1;
                        break;
                    }
                }
            }
            if(blocked) {
                int32_t override;
                if(path_tile_search_override(self, 0, &override) < 0)
                    return -1;
                int enabled = override != -1;
                if(!enabled) {
                    if(path_tile_search_override(self, 1, &override) < 0)
                        return -1;
                    enabled = override != -1;
                }
                if(!enabled) {
                    if(path_tile_search_override(self, 2, &override) < 0)
                        return -1;
                    enabled = override != -1;
                }
                if(enabled) {
                    size_t tile_index;
                    const ps2_scn_tile_t *tile = path_tile_search_tile(self, x, y, &tile_index);
                    if(tile == NULL)
                        return -1;
                    for(unsigned i = 0; i < 3; ++i) {
                        if(path_tile_search_override(self, i, &override) < 0)
                            return -1;
                        if(tile->terrain == override) {
                            blocked = 0;
                            break;
                        }
                    }
                }
            }
            if(blocked)
                continue;
            blocked = 0;
            if((obstacle_mask & word) != 0) {
                if(((word & 0x3F00) >> 8) == 5) {
                    int allowed = path_tile_search_wall(self, object, x, y, word);
                    if(allowed < 0)
                        return -1;
                    blocked = !allowed;
                } else {
                    blocked = !target_tile || target == NULL;
                }
            }
            if(!blocked && (direction & 1) == 0) {
                const int8_t *offsets = adjacent[direction / 2];
                for(unsigned side = 0; side < 2; ++side) {
                    uint32_t neighbor;
                    if(path_tile_search_beside(self, ready, x + offsets[side * 2],
                                               y + offsets[side * 2 + 1], &neighbor) < 0)
                        return -1;
                    if((obstacle_mask & neighbor) != 0) {
                        blocked = 1;
                        break;
                    }
                }
            }
            if(!blocked) {
                int result = path_tile_search_occupied(self, ready, x, y, allow_ids, allow_count);
                if(result < 0)
                    return -1;
                blocked = result == 1;
            }
            if(!blocked && (direction & 1) == 0) {
                const int8_t *offsets = adjacent[direction / 2];
                for(unsigned side = 0; side < 2; ++side) {
                    int result = path_tile_search_occupied(self, ready, x + offsets[side * 2],
                                                           y + offsets[side * 2 + 1],
                                                           allow_ids, allow_count);
                    if(result < 0)
                        return -1;
                    if(result == 1) {
                        blocked = 1;
                        break;
                    }
                }
            }
            int32_t override;
            if(path_tile_search_override(self, 0, &override) < 0)
                return -1;
            if(override != -1 && blocked) {
                size_t tile_index;
                const ps2_scn_tile_t *tile = path_tile_search_tile(self, x, y, &tile_index);
                if(tile == NULL)
                    return -1;
                if(tile->f0D == 0)
                    blocked = 0;
            }
            if(blocked) {
                if(unit_class == -1)
                    continue;
                int rejected = 0;
                int32_t begin_x = x > 0 ? x - 1 : 0;
                int32_t begin_y = y > 0 ? y - 1 : 0;
                for(int32_t xx = begin_x; xx <= x + 1 && xx < self->width && !rejected; ++xx) {
                    for(int32_t yy = begin_y; yy <= y + 1 && yy < self->height && !rejected; ++yy) {
                        int32_t count, id;
                        if(ps2_func_332C90(self->world, player, unit_class,
                                            xx, yy, &count, 0, &id) < 0)
                            return -1;
                        rejected = count > 0 && id == -1;
                    }
                }
                if(rejected)
                    continue;
            }
open:
            if(direction != previous)
                candidate_score = path_wrap(candidate_score, 1);
            if(target_tile)
                candidate_score = 0;
            size_t index = (size_t)x * 255 + (size_t)y;
            if(ready)
                score = &scores[index];
            else if(path_tile_search_score(self, x, y, &score) < 0)
                return -1;
            if(visited < 8 && candidate_score >= *score)
                continue;
            *score = candidate_score;
            if(!ready && path_tile_search_index(x, y, &index) < 0)
                return -1;
            directions[index] = generation | (uint8_t)direction;
            if(x < box[0]) box[0] = x;
            if(y < box[1]) box[1] = y;
            if(x > box[2]) box[2] = x;
            if(y > box[3]) box[3] = y;
            if(path_tile_search_push(self, x, y, candidate_score) < 0)
                return -1;
            if(target_tile) {
                int result = path_tile_search_finish(self, object, start_x, start_y,
                                                     player, unit_class, output);
                if(result <= 0)
                    return result;
                if(cost != NULL) {
                    if(path_tile_search_score(self, current_x, current_y, &score) < 0)
                        return -1;
                    *cost = (float)*score;
                }
                return 1;
            }
        }
        iterations = path_wrap(iterations, 1);
    }
    if(path_tile_search_push(self, best_x, best_y, 0) < 0)
        return -1;
    int result = path_tile_search_finish(self, object, start_x, start_y, player, unit_class, output);
    if(result <= 0)
        return result;
    if(cost != NULL)
        *cost = (float)best;
    if(entry != NULL) {
        if(entry->seen && entry->wait == 0)
            path_tile_memo_keep(self, object, entry, box, best);
        else if(entry->wait > 0)
            --entry->wait;
        entry->seen = 1;
    }
    return 0;
}

int ps2_func_1E7C60(ps2_path_polygon_input_view_t *self, const ps2_scn_tile_t *tile,
                    const int32_t *hint, int32_t player, const int32_t *ids,
                    int32_t count, size_t id_slots, float padding) {
    const ps2_scn_map_t *map;
    size_t tile_index;
    if(tile == NULL)
        return path_error("missing original polygon input tile");
    if(tile->f0D == 0)
        return 1;
    map = path_polygon_input_map(self);
    if(map == NULL)
        return -1;
    uintptr_t address = (uintptr_t)tile, base = (uintptr_t)map->tiles;
    size_t bytes = (size_t)map->width * (size_t)map->height * sizeof(*tile);
    if(address < base || address - base >= bytes ||
       (address - base) % sizeof(*tile) != 0 || tile->f0D > 250)
        return path_error("original polygon input tile/object count outside backing");
    tile_index = (address - base) / sizeof(*tile);
    for(int32_t i = 0; i < tile->f0D; ++i) {
        ps2_object_t *object;
        ps2_path_polygon_record_t record;
        ps2_path_polygon_view_t **slot;
        int ignored, listed, result;
        int32_t index;
        float height;
        if(path_tile_object(self->map_objects, tile, tile_index, i, &object) < 0 ||
           ps2_func_3675D0(object, &height) < 0)
            return -1;
        if(height <= 0.0f)
            continue;
        if(object->vtable == NULL || object->vtable->ignore_obstruction == NULL)
            return path_error("unbound original polygon object vt+2C0");
        result = object->vtable->ignore_obstruction(object, player);
        if(result < 0)
            return -1;
        if(result != 0)
            continue;
        if(self->ignored == NULL)
            return path_error("missing original polygon ignored-ID state");
        if(path_polygon_input_contains(self->ignored->ids, self->ignored->count,
                                        self->ignored->storage_count, object->id, &ignored) < 0 ||
           path_polygon_input_contains(ids, count, id_slots, object->id, &listed) < 0)
            return -1;
        if(!ignored) {
            if(object->vtable->is_moving == NULL)
                return path_error("unbound original polygon object vt+270");
            result = object->vtable->is_moving(object);
            if(result < 0)
                return -1;
            if(result != 0 && !listed)
                continue;
        } else if(!listed)
            continue;
        if(object->master == NULL)
            return path_error("missing original polygon object master");
        record.id = object->id;
        record.bounds[0] = path_float_sub(path_float_sub(object->x, object->master->size_x), padding);
        record.bounds[1] = path_float_sub(path_float_sub(object->y, object->master->size_y), padding);
        record.bounds[2] = path_float_add(padding, path_float_add(object->x, object->master->size_x));
        record.bounds[3] = path_float_add(padding, path_float_add(object->y, object->master->size_y));
        if(hint != NULL && object->master->size_x <= 0.5f && object->master->size_y <= 0.5f)
            index = *hint;
        else {
            if(ps2_func_1E7EC0(self->bank, record.bounds, record.bounds + 2, &index) < 0)
                return -1;
        }
        if(self->bank == NULL)
            return path_error("missing original object polygon bank");
        if(path_polygon_bank_slot(self->bank, index, &slot) < 0 ||
           ps2_func_1E46E0(*slot, &record, 1) < 0)
            return -1;
    }
    return 1;
}

int ps2_func_1E7BC0(ps2_path_polygon_input_view_t *self, int32_t x, int32_t y,
                    float padding) {
    uint32_t word;
    const ps2_scn_tile_t *tile;
    if(path_polygon_input_word(self, x, y, &word) < 0)
        return -1;
    if(((word & UINT32_C(0x3f00)) >> 8) != 6)
        return 1;
    tile = path_polygon_input_tile(self, x, y);
    if(tile == NULL)
        return -1;
    return ps2_func_1E7C60(self, tile, NULL, -1, NULL, 0, 0, padding);
}

int ps2_func_1E7910(ps2_path_polygon_input_view_t *self, int32_t x, int32_t y,
                    const int32_t bounds[4], uint32_t mask, const int32_t *hint,
                    int32_t player, const int32_t *ids, int32_t count,
                    size_t id_slots, float padding) {
    uint32_t word;
    const ps2_scn_tile_t *tile;
    int32_t clip[4];
    if(bounds != NULL)
        memcpy(clip, bounds, sizeof(clip));
    if(path_polygon_input_word(self, x, y, &word) < 0)
        return -1;
    if((word & mask) != 0) {
        int ignored;
        ps2_path_polygon_record_t record;
        ps2_path_polygon_view_t **slot;
        int32_t index;
        uint32_t id = UINT32_C(0xfc000000) | (uint32_t)y | ((uint32_t)x << 8);
        if(self->ignored == NULL)
            return path_error("missing original tile polygon ignored-ID state");
        memcpy(&record.id, &id, sizeof(id));
        if(path_polygon_input_contains(self->ignored->ids, self->ignored->count,
                                        self->ignored->storage_count, record.id, &ignored) < 0)
            return -1;
        if(!ignored && self->ignored->count >= 0) {
            record.bounds[0] = path_float_sub((float)x, padding);
            record.bounds[1] = path_float_sub((float)y, padding);
            record.bounds[2] = path_float_add((float)path_wrap(x, 1), padding);
            record.bounds[3] = path_float_add((float)path_wrap(y, 1), padding);
            if(hint != NULL)
                index = *hint;
            else if(ps2_func_1E7EC0(self->bank, record.bounds, record.bounds + 2, &index) < 0)
                return -1;
            if(self->bank == NULL)
                return path_error("missing original tile polygon bank");
            if(path_polygon_bank_slot(self->bank, index, &slot) < 0 ||
               ps2_func_1E46E0(*slot, &record, 1) < 0)
                return -1;
        }
    }
    tile = path_polygon_input_tile(self, x, y);
    if(tile == NULL || ps2_func_1E7C60(self, tile, hint, player, ids, count, id_slots, padding) < 0)
        return -1;
    if((tile->f0B & 0x60) != 0) {
        const ps2_scn_map_t *map = path_polygon_input_map(self);
        int32_t anchor_x, anchor_y;
        int result = ps2_func_1CA560(map, x, y, &anchor_x, &anchor_y);
        if(result < 0)
            return -1;
        if(result != 0) {
            if(bounds == NULL)
                return path_error("missing original tile polygon anchor bounds");
            if(anchor_x < clip[0] || anchor_x > clip[2] ||
               anchor_y < clip[1] || anchor_y > clip[3]) {
                tile = path_polygon_input_tile(self, anchor_x, anchor_y);
                if(tile == NULL ||
                   ps2_func_1E7C60(self, tile, hint, player, ids, count, id_slots, padding) < 0)
                    return -1;
            }
        }
    }
    return 1;
}

int ps2_func_1E7450(ps2_path_polygon_input_view_t *self, float padding) {
    int32_t x0, y0, x1, y1;
    const ps2_scn_map_t *map;
    if(self == NULL)
        return path_error("missing original polygon perimeter state");
    x0 = path_wrap(self->bounds[0], -2);
    x1 = path_wrap(self->bounds[2], 2);
    y0 = path_wrap(self->bounds[1], -2);
    y1 = path_wrap(self->bounds[3], 2);
    if(x0 < 0) x0 = 0;
    if(y0 < 0) y0 = 0;
    map = path_polygon_input_map(self);
    if(map == NULL)
        return -1;
    if(x1 > map->width - 1) x1 = map->width - 1;
    if(y1 > map->height - 1) y1 = map->height - 1;
    for(int32_t y = y0; y <= y1; ++y) {
        for(int32_t x = x0; x < self->bounds[0]; ++x)
            if(ps2_func_1E7BC0(self, x, y, padding) < 0)
                return -1;
        for(int32_t x = path_wrap(self->bounds[2], 1); x <= x1; ++x)
            if(ps2_func_1E7BC0(self, x, y, padding) < 0)
                return -1;
    }
    for(int32_t y = y0; y < self->bounds[1]; ++y)
        for(int32_t x = self->bounds[0]; x <= self->bounds[2]; ++x)
            if(ps2_func_1E7BC0(self, x, y, padding) < 0)
                return -1;
    for(int32_t y = path_wrap(self->bounds[3], 1); y <= y1; ++y)
        for(int32_t x = self->bounds[0]; x <= self->bounds[2]; ++x)
            if(ps2_func_1E7BC0(self, x, y, padding) < 0)
                return -1;
    return 1;
}

static int path_polygon_input_run(ps2_path_polygon_input_view_t *self,
                                  int32_t start, int32_t end, int32_t y,
                                  uint32_t mask, int32_t player, const int32_t *ids,
                                  int32_t count, size_t id_slots, float padding) {
    float lower[2] = {path_float_sub((float)start, padding),
                      path_float_sub((float)y, padding)};
    float upper[2] = {path_float_add((float)end, padding),
                      path_float_add((float)path_wrap(y, 1), padding)};
    int32_t index;
    if(ps2_func_1E7EC0(self->bank, lower, upper, &index) < 0)
        return -1;
    for(int32_t x = start; x < end; ++x)
        if(ps2_func_1E7910(self, x, y, self->bounds, mask, &index,
                            player, ids, count, id_slots, padding) < 0)
            return -1;
    return 1;
}

int ps2_func_1E7100(ps2_path_polygon_input_view_t *self, uint32_t mask,
                    int32_t player, const int32_t *ids, int32_t count,
                    size_t id_slots, float padding) {
    const ps2_scn_map_t *map;
    if(self == NULL || self->bank == NULL)
        return path_error("missing original polygon grid builder state");
    self->bank->count = 0;
    if(self->bounds[0] < 0) self->bounds[0] = 0;
    if(self->bounds[1] < 0) self->bounds[1] = 0;
    map = path_polygon_input_map(self);
    if(map == NULL)
        return -1;
    if(self->bounds[2] > map->width - 1) self->bounds[2] = map->width - 1;
    if(self->bounds[3] > map->height - 1) self->bounds[3] = map->height - 1;
    mask ^= UINT32_C(0xff);
    for(int32_t y = self->bounds[1]; y <= self->bounds[3]; ++y) {
        int32_t start = -1, x = self->bounds[0];
        for(; x <= self->bounds[2]; ++x) {
            uint32_t word;
            if(path_polygon_input_word(self, x, y, &word) < 0)
                return -1;
            if((word & mask) != 0 ||
               ((word & UINT32_C(0x4000)) != 0 && ((word >> 8) & 0x3f) != 5)) {
                if(start < 0)
                    start = x;
                continue;
            }
            if(start >= 0) {
                if(path_polygon_input_run(self, start, x, y, mask,
                                            player, ids, count, id_slots, padding) < 0)
                    return -1;
                start = -1;
            }
            if(ps2_func_1E7910(self, x, y, self->bounds, mask, NULL,
                                player, ids, count, id_slots, padding) < 0)
                return -1;
        }
        if(start >= 0 &&
           path_polygon_input_run(self, start, x, y, mask,
                                    player, ids, count, id_slots, padding) < 0)
            return -1;
    }
    return ps2_func_1E7450(self, padding);
}

int ps2_func_1E7620(ps2_path_polygon_input_view_t *self, uint32_t mask,
                    int32_t player, const int32_t *ids, int32_t count,
                    size_t id_slots, float padding) {
    const ps2_scn_map_t *map;
    int32_t bounds[4], area;
    uint32_t word;
    if(self == NULL)
        return path_error("missing original polygon expansion state");
    bounds[0] = path_wrap(self->bounds[0], -2);
    bounds[1] = path_wrap(self->bounds[1], -2);
    bounds[2] = path_wrap(self->bounds[2], 2);
    bounds[3] = path_wrap(self->bounds[3], 2);
    if(bounds[0] < 0) bounds[0] = 0;
    if(bounds[1] < 0) bounds[1] = 0;
    map = path_polygon_input_map(self);
    if(map == NULL)
        return -1;
    if(bounds[2] > map->width - 1) bounds[2] = map->width - 1;
    if(bounds[3] > map->height - 1) bounds[3] = map->height - 1;
    word = ((uint32_t)bounds[2] - (uint32_t)bounds[0]) *
           ((uint32_t)bounds[3] - (uint32_t)bounds[1]);
    memcpy(&area, &word, sizeof(area));
    if(area >= 101)
        return 0;
    mask ^= UINT32_C(0xff);
    for(int32_t y = bounds[1]; y <= bounds[3]; ++y) {
        for(int32_t x = bounds[0]; x < self->bounds[0]; ++x)
            if(ps2_func_1E7910(self, x, y, bounds, mask, NULL,
                                player, ids, count, id_slots, padding) < 0)
                return -1;
        for(int32_t x = path_wrap(self->bounds[2], 1); x <= bounds[2]; ++x)
            if(ps2_func_1E7910(self, x, y, bounds, mask, NULL,
                                player, ids, count, id_slots, padding) < 0)
                return -1;
    }
    for(int32_t y = bounds[1]; y < self->bounds[1]; ++y)
        for(int32_t x = self->bounds[0]; x <= self->bounds[2]; ++x)
            if(ps2_func_1E7910(self, x, y, bounds, mask, NULL,
                                player, ids, count, id_slots, padding) < 0)
                return -1;
    for(int32_t y = path_wrap(self->bounds[3], 1); y <= bounds[3]; ++y)
        for(int32_t x = self->bounds[0]; x <= self->bounds[2]; ++x)
            if(ps2_func_1E7910(self, x, y, bounds, mask, NULL,
                                player, ids, count, id_slots, padding) < 0)
                return -1;
    self->bounds[0] = bounds[0];
    self->bounds[2] = bounds[2];
    self->bounds[1] = bounds[1];
    self->bounds[3] = bounds[3];
    return ps2_func_1E7450(self, padding);
}

int ps2_func_1E5380(ps2_path_polygon_view_t *polygon, int32_t count) {
    float (*points)[2];
    int32_t *ids, before, capacity;
    if(polygon == NULL)
        return path_error("missing original polygon resize state");
    before = polygon->count;
    polygon->count = count;
    if(polygon->capacity >= count)
        return 1;
    capacity = path_wrap(polygon->capacity, 32);
    if(capacity <= 0 || count < 0 || count > capacity ||
       (size_t)capacity > SIZE_MAX / sizeof(*points))
        return path_error("original polygon resize outside allocation capacity");
    polygon->count = before;
    points = malloc((size_t)capacity * sizeof(*points));
    if(points == NULL)
        return path_error("original polygon vertex allocation failed");
    ids = malloc((size_t)capacity * sizeof(*ids));
    if(ids == NULL) {
        free(points);
        return path_error("original polygon edge allocation failed");
    }
    if(polygon->points != NULL) {
        if(!polygon->points_owned || (size_t)count > polygon->point_count) {
            free(points);
            free(ids);
            return path_error("original polygon cannot release/copy borrowed vertices");
        }
        memcpy(points, polygon->points, (size_t)count * sizeof(*points));
        free(polygon->points);
    }
    polygon->points = points;
    polygon->count = count;
    polygon->capacity = capacity;
    polygon->point_count = (size_t)capacity;
    polygon->points_owned = 1;
    if(polygon->edge_ids != NULL) {
        if(!polygon->edges_owned || (size_t)count > polygon->edge_count) {
            free(ids);
            return path_error("original polygon cannot release/copy borrowed edge metadata");
        }
        memcpy(ids, polygon->edge_ids, (size_t)count * sizeof(*ids));
        free(polygon->edge_ids);
    }
    polygon->edge_ids = ids;
    polygon->edge_count = (size_t)polygon->capacity;
    polygon->edges_owned = 1;
    return 1;
}

int ps2_func_1E5220(ps2_path_polygon_view_t *polygon, const float point[2],
                    int32_t index, int32_t id) {
    if(polygon == NULL)
        return path_error("missing original polygon insertion state");
    if(ps2_func_1E5380(polygon, path_wrap(polygon->count, 1)) < 0)
        return -1;
    if(index == 0)
        index = path_wrap(polygon->count, -1);
    for(int32_t i = path_wrap(polygon->count, -1); index < i; --i) {
        if(polygon->points == NULL || i <= 0 || (size_t)i >= polygon->point_count)
            return path_error("original polygon vertex shift outside backing");
        float x = polygon->points[i - 1][0], y = polygon->points[i - 1][1];
        polygon->points[i][0] = x;
        polygon->points[i][1] = y;
        if(polygon->edge_ids == NULL || (size_t)i >= polygon->edge_count)
            return path_error("original polygon edge shift outside backing");
        polygon->edge_ids[i] = polygon->edge_ids[i - 1];
    }
    if(point == NULL || polygon->points == NULL || index < 0 ||
       (size_t)index >= polygon->point_count)
        return path_error("original polygon insertion point outside backing");
    float x = point[0], y = point[1];
    polygon->points[index][0] = x;
    polygon->points[index][1] = y;
    if(polygon->edge_ids == NULL || (size_t)index >= polygon->edge_count)
        return path_error("original polygon insertion metadata outside backing");
    polygon->edge_ids[index] = id;
    return 1;
}

static int path_polygon_record_at(const ps2_path_polygon_view_t *polygon, int32_t index,
                                    const ps2_path_polygon_record_t **record) {
    if(polygon->records == NULL || index < 0 || (size_t)index >= polygon->record_slots)
        return path_error("original polygon query outside record backing");
    *record = &polygon->records[index];
    return 1;
}

static int path_polygon_record_ray(const ps2_path_polygon_view_t *polygon,
                                    const float point[2], unsigned direction,
                                    int32_t excluded, float hit[2],
                                    int32_t *record_index, int32_t *face) {
    unsigned transverse = direction < 2 ? 0 : 1, axis = transverse ^ 1;
    int increasing = (direction & 1) != 0, found = 0;
    float nearest = 0x1.fffffep127f;
    if(point == NULL || hit == NULL)
        return path_error("missing original polygon record-ray coordinates");
    hit[transverse] = point[transverse];
    if(polygon == NULL)
        return path_error("missing original polygon record-ray state");
    for(int32_t i = 0; i < polygon->record_count; ++i) {
        const ps2_path_polygon_record_t *record;
        float boundary, distance;
        int32_t tag;
        if(path_polygon_record_at(polygon, i, &record) < 0)
            return -1;
        if(point[transverse] < record->bounds[transverse] ||
           !(point[transverse] <= record->bounds[transverse + 2]))
            continue;
        if(increasing) {
            int lower = i == excluded ? point[axis] < record->bounds[axis] :
                                         point[axis] <= record->bounds[axis];
            if(lower) {
                boundary = record->bounds[axis];
                tag = axis == 1 ? 2 : 3;
            } else {
                boundary = record->bounds[axis + 2];
                if(!(point[axis] < boundary))
                    continue;
                tag = axis == 1 ? 0 : 1;
            }
            distance = path_float_sub(boundary, point[axis]);
        } else {
            int upper = i == excluded ? !(point[axis] <= record->bounds[axis + 2]) :
                                         !(point[axis] < record->bounds[axis + 2]);
            if(upper) {
                boundary = record->bounds[axis + 2];
                tag = axis == 1 ? 0 : 1;
            } else {
                boundary = record->bounds[axis];
                if(point[axis] <= boundary)
                    continue;
                tag = axis == 1 ? 2 : 3;
            }
            distance = path_float_sub(point[axis], boundary);
        }
        if(distance < nearest) {
            if(record_index == NULL)
                return path_error("missing original polygon record-ray index output");
            *record_index = i;
            if(face == NULL)
                return path_error("missing original polygon record-ray face output");
            *face = tag;
            hit[axis] = boundary;
            nearest = distance;
            found = 1;
        }
    }
    return found;
}

int ps2_func_1E5510(const ps2_path_polygon_view_t *polygon, const float point[2],
                    int32_t excluded, float hit[2], int32_t *record, int32_t *face) {
    return path_polygon_record_ray(polygon, point, 0, excluded, hit, record, face);
}

int ps2_func_1E5620(const ps2_path_polygon_view_t *polygon, const float point[2],
                    int32_t excluded, float hit[2], int32_t *record, int32_t *face) {
    return path_polygon_record_ray(polygon, point, 1, excluded, hit, record, face);
}

int ps2_func_1E5730(const ps2_path_polygon_view_t *polygon, const float point[2],
                    int32_t excluded, float hit[2], int32_t *record, int32_t *face) {
    return path_polygon_record_ray(polygon, point, 2, excluded, hit, record, face);
}

int ps2_func_1E5840(const ps2_path_polygon_view_t *polygon, const float point[2],
                    int32_t excluded, float hit[2], int32_t *record, int32_t *face) {
    return path_polygon_record_ray(polygon, point, 3, excluded, hit, record, face);
}

int ps2_func_1E5450(const ps2_path_polygon_view_t *polygon, const float point[2],
                    int32_t direction, int32_t excluded, float hit[2],
                    int32_t *record, int32_t *face) {
    switch(direction) {
        case 0: return ps2_func_1E5510(polygon, point, excluded, hit, record, face);
        case 1: return ps2_func_1E5620(polygon, point, excluded, hit, record, face);
        case 2: return ps2_func_1E5730(polygon, point, excluded, hit, record, face);
        case 3: return ps2_func_1E5840(polygon, point, excluded, hit, record, face);
        default: return 0;
    }
}

static int path_polygon_edge_ray(const ps2_path_polygon_view_t *polygon,
                                    const float point[2], unsigned direction,
                                    float hit[2], int32_t *edge) {
    unsigned transverse = direction < 2 ? 0 : 1, axis = transverse ^ 1;
    int increasing = (direction & 1) != 0, found = 0;
    int32_t previous;
    float nearest = 0x1.fffffep127f;
    if(point == NULL || hit == NULL)
        return path_error("missing original polygon edge-ray coordinates");
    /* 1E5D90 copies X initially, unlike its increasing-X counterpart. */
    hit[direction == 2 ? 0 : transverse] = point[direction == 2 ? 0 : transverse];
    if(polygon == NULL)
        return path_error("missing original polygon edge-ray state");
    previous = path_wrap(polygon->count, -1);
    for(int32_t i = 0; i < polygon->count; previous = i++) {
        const float *current, *last;
        float lower, upper, sample, delta, distance;
        int accepted = 0;
        if(polygon->points == NULL || previous < 0 ||
           (size_t)previous >= polygon->point_count || (size_t)i >= polygon->point_count)
            return path_error("original polygon edge-ray outside vertex backing");
        current = polygon->points[i];
        last = polygon->points[previous];
        lower = current[transverse] < last[transverse] ? current[transverse] : last[transverse];
        upper = current[transverse] < last[transverse] ? last[transverse] : current[transverse];
        if(point[transverse] < lower || !(point[transverse] <= upper))
            continue;
        lower = current[axis] < last[axis] ? current[axis] : last[axis];
        upper = current[axis] < last[axis] ? last[axis] : current[axis];
        if(increasing ? !(point[axis] <= upper) : point[axis] < lower)
            continue;
        delta = path_float_sub(last[transverse], current[transverse]);
        if(fabsf(delta) < 0x1.ad7f2ap-24f) {
            if(increasing) {
                if(point[axis] <= lower) {
                    sample = lower;
                    accepted = 1;
                } else if(point[axis] <= upper) {
                    sample = point[axis];
                    accepted = 1;
                }
            } else {
                if(!(point[axis] < upper)) {
                    sample = upper;
                    accepted = 1;
                } else if(!(point[axis] < lower)) {
                    sample = point[axis];
                    accepted = 1;
                }
            }
        } else {
            float fraction = path_float_sub(point[transverse], current[transverse]) / delta;
            float offset = path_float_mul(path_float_sub(last[axis], current[axis]), fraction);
            sample = path_float_add(current[axis], offset);
            accepted = increasing ? !(sample < point[axis]) : sample <= point[axis];
        }
        if(!accepted)
            continue;
        distance = increasing ? path_float_sub(sample, point[axis]) :
                                path_float_sub(point[axis], sample);
        if(distance < nearest) {
            if(edge == NULL)
                return path_error("missing original polygon edge-ray index output");
            *edge = i;
            hit[axis] = sample;
            nearest = distance;
            found = 1;
        }
    }
    return found;
}

int ps2_func_1E59F0(const ps2_path_polygon_view_t *polygon, const float point[2],
                    float hit[2], int32_t *edge) {
    return path_polygon_edge_ray(polygon, point, 0, hit, edge);
}

int ps2_func_1E5BC0(const ps2_path_polygon_view_t *polygon, const float point[2],
                    float hit[2], int32_t *edge) {
    return path_polygon_edge_ray(polygon, point, 1, hit, edge);
}

int ps2_func_1E5D90(const ps2_path_polygon_view_t *polygon, const float point[2],
                    float hit[2], int32_t *edge) {
    return path_polygon_edge_ray(polygon, point, 2, hit, edge);
}

int ps2_func_1E5F60(const ps2_path_polygon_view_t *polygon, const float point[2],
                    float hit[2], int32_t *edge) {
    return path_polygon_edge_ray(polygon, point, 3, hit, edge);
}

int ps2_func_1E5950(const ps2_path_polygon_view_t *polygon, const float point[2],
                    int32_t direction, float hit[2], int32_t *edge) {
    switch(direction) {
        case 0: return ps2_func_1E59F0(polygon, point, hit, edge);
        case 1: return ps2_func_1E5BC0(polygon, point, hit, edge);
        case 2: return ps2_func_1E5D90(polygon, point, hit, edge);
        case 3: return ps2_func_1E5F60(polygon, point, hit, edge);
        default: return 0;
    }
}

int ps2_func_1E6130(const ps2_path_polygon_view_t *polygon, const float point[2]) {
    if(polygon == NULL)
        return path_error("missing original polygon record-interior state");
    int32_t count = polygon->record_count;
    for(int32_t i = 0; i < count; ++i) {
        const ps2_path_polygon_record_t *record;
        if(path_polygon_record_at(polygon, i, &record) < 0)
            return -1;
        if(point == NULL)
            return path_error("missing original polygon record-interior coordinates");
        if(point[0] <= record->bounds[0] || !(point[0] < record->bounds[2]) ||
           point[1] <= record->bounds[1] || !(point[1] < record->bounds[3]))
            continue;
        return 1;
    }
    return 0;
}

int ps2_func_1E4140(ps2_path_polygon_view_t *polygon,
                    const float lower[2], const float upper[2]) {
    static const unsigned corners[4][2] = {{2, 3}, {2, 1}, {0, 1}, {0, 3}};
    if(polygon == NULL)
        return path_error("missing original polygon rectangle state");
    polygon->count = 0;
    polygon->record_count = 0;
    if(lower == NULL)
        return path_error("missing original polygon rectangle lower bounds");
    polygon->bounds[0] = lower[0];
    polygon->bounds[1] = lower[1];
    if(upper == NULL)
        return path_error("missing original polygon rectangle upper bounds");
    polygon->bounds[2] = upper[0];
    polygon->bounds[3] = upper[1];
    if(ps2_func_1E5380(polygon, 4) < 0)
        return -1;
    for(unsigned i = 0; i < 4; ++i) {
        if(polygon->points == NULL || i >= polygon->point_count)
            return path_error("original polygon rectangle outside vertex backing");
        polygon->points[i][0] = polygon->bounds[corners[i][0]];
        polygon->points[i][1] = polygon->bounds[corners[i][1]];
    }
    return 1;
}

static int path_polygon_bounds_overlap(const float bounds[4],
                                        const float lower[2], const float upper[2]) {
    return lower[0] <= bounds[2] && lower[1] <= bounds[3] &&
           !(upper[0] < bounds[0]) && !(upper[1] < bounds[1]);
}

int ps2_func_1E4200(const ps2_path_polygon_view_t *polygon,
                    const float lower[2], const float upper[2], uint8_t outside[4]) {
    static const unsigned segments[4][2] = {{0, 1}, {2, 1}, {2, 3}, {0, 3}};
    float corners[4][2], hit[2];
    int inside_count = 0;
    int32_t edge;
    if(outside == NULL)
        return 0;
    if(polygon == NULL || lower == NULL || upper == NULL)
        return path_error("missing original polygon rectangle overlap inputs");
    float x0 = lower[0], y0 = lower[1], x1 = upper[0], y1 = upper[1];
    float bounds[4] = {x0, y0, x1, y1};
    if(!path_polygon_bounds_overlap(polygon->bounds, bounds, bounds + 2))
        return 0;
    corners[0][0] = corners[3][0] = x0;
    corners[1][0] = corners[2][0] = x1;
    corners[0][1] = corners[1][1] = y0;
    corners[2][1] = corners[3][1] = y1;
    for(unsigned i = 0; i < 4; ++i)
        outside[i] = 1;
    for(unsigned i = 0; i < 4; ++i) {
        int inside = ps2_func_1E4F40(polygon, corners[i][0], corners[i][1]);
        if(inside < 0)
            return -1;
        if(inside) {
            ++inside_count;
            outside[i] = 0;
        }
    }
    if(inside_count == 4)
        return 3;
    if(inside_count > 0)
        return 2;
    for(int32_t i = 0; i < polygon->count; ++i) {
        if(polygon->points == NULL || (size_t)i >= polygon->point_count)
            return path_error("original rectangle overlap outside polygon vertices");
        if(!(polygon->points[i][0] < x0) && polygon->points[i][0] <= x1 &&
           !(polygon->points[i][1] < y0) && polygon->points[i][1] <= y1)
            return 1;
    }
    for(unsigned i = 0; i < 4; ++i) {
        int intersects = ps2_func_1E5010(polygon, 1, corners[segments[i][0]],
                                         corners[segments[i][1]], hit, &edge);
        if(intersects < 0)
            return -1;
        if(intersects)
            return 1;
    }
    return 0;
}

int ps2_func_1E4520(const ps2_path_polygon_view_t *first,
                    const ps2_path_polygon_view_t *second) {
    float hit[2];
    int32_t edge, previous;
    if(first == NULL || second == NULL)
        return path_error("missing original polygon pair overlap inputs");
    if(!path_polygon_bounds_overlap(first->bounds, second->bounds, second->bounds + 2))
        return 0;
    for(unsigned pass = 0; pass < 2; ++pass) {
        const ps2_path_polygon_view_t *from = pass == 0 ? second : first;
        const ps2_path_polygon_view_t *to = pass == 0 ? first : second;
        for(int32_t i = 0; i < from->count; ++i) {
            if(from->points == NULL || (size_t)i >= from->point_count)
                return path_error("original polygon pair overlap outside vertex backing");
            int inside = ps2_func_1E4F40(to, from->points[i][0], from->points[i][1]);
            if(inside < 0)
                return -1;
            if(inside)
                return 1;
        }
    }
    previous = path_wrap(first->count, -1);
    for(int32_t i = 0; i < path_wrap(first->count, -1); ++i) {
        if(first->points == NULL || previous < 0 ||
           (size_t)previous >= first->point_count || (size_t)i >= first->point_count)
            return path_error("original polygon pair edge outside vertex backing");
        int intersects = ps2_func_1E5010(second, 1, first->points[i],
                                         first->points[previous], hit, &edge);
        if(intersects < 0)
            return -1;
        if(intersects)
            return 1;
        previous = i;
    }
    return 0;
}

int ps2_func_1E4F40(const ps2_path_polygon_view_t *polygon, float x, float y) {
    int inside = 0;
    int32_t previous;
    if(polygon == NULL)
        return path_error("missing original polygon containment input");
    previous = path_wrap(polygon->count, -1);
    for(int32_t i = 0; i < polygon->count; ++i) {
        float current_x, current_y, previous_x, previous_y, crossing;
        if(polygon->points == NULL || previous < 0 ||
           (size_t)previous >= polygon->point_count || (size_t)i >= polygon->point_count)
            return path_error("original polygon containment outside borrowed vertices");
        current_y = polygon->points[i][1];
        previous_x = polygon->points[previous][0];
        previous_y = polygon->points[previous][1];
        current_x = polygon->points[i][0];
        if((current_y <= y && y < previous_y) || (previous_y <= y && y < current_y)) {
            crossing = path_float_add(current_x,
                path_float_mul(path_float_sub(previous_x, current_x),
                               path_float_sub(y, current_y)) /
                path_float_sub(previous_y, current_y));
            if(x < crossing)
                inside = !inside;
        }
        previous = i;
    }
    return inside;
}

int ps2_func_1E5300(ps2_path_polygon_view_t *polygon) {
    if(polygon == NULL)
        return path_error("missing original polygon metadata reset");
    for(int32_t i = 0; i < polygon->count; ++i) {
        if(polygon->edge_ids == NULL || (size_t)i >= polygon->edge_count)
            return path_error("original polygon metadata outside borrowed backing");
        polygon->edge_ids[i] = -1;
    }
    return 1;
}

int ps2_func_1E5340(const ps2_path_polygon_view_t *polygon, int32_t index, int32_t *out) {
    if(out == NULL)
        return path_error("missing original polygon metadata result");
    if(index < 0) {
        *out = -1;
        return 1;
    }
    if(polygon == NULL)
        return path_error("missing original polygon metadata input");
    if(index >= polygon->count) {
        *out = -1;
        return 1;
    }
    if(polygon->edge_ids == NULL || (size_t)index >= polygon->edge_count)
        return path_error("original polygon metadata index outside borrowed backing");
    *out = polygon->edge_ids[index];
    return 1;
}

int ps2_func_1E3E60(const float first[4], const float second[4], float intersection[2]) {
    float dy_a, dx_a, dy_b, dx_b, relative_y, relative_x, determinant;
    float numerator, other_numerator, inverse, along_a, along_b;
    if(first == NULL || second == NULL)
        return path_error("missing original polygon intersection segments");
    dy_a = path_float_sub(first[3], first[1]);
    dx_a = path_float_sub(first[2], first[0]);
    dy_b = path_float_sub(second[3], second[1]);
    dx_b = path_float_sub(second[2], second[0]);
    relative_y = path_float_sub(first[1], second[1]);
    determinant = path_float_sub(path_float_mul(dx_a, dy_b), path_float_mul(dy_a, dx_b));
    relative_x = path_float_sub(first[0], second[0]);
    numerator = path_float_sub(path_float_mul(relative_y, dx_b),
                               path_float_mul(relative_x, dy_b));
    if(fabsf(determinant) < 0x1.ad7f2ap-24f)
        return 0;
    other_numerator = path_float_sub(path_float_mul(relative_y, dx_a),
                                     path_float_mul(relative_x, dy_a));
    inverse = 1.0f / determinant;
    along_a = path_float_mul(numerator, inverse);
    along_b = path_float_mul(other_numerator, inverse);
    if(along_a < -0x1.ad7f2ap-24f || !(along_a <= 0x1.000002p0f) ||
       along_b < -0x1.ad7f2ap-24f || !(along_b <= 0x1.000002p0f))
        return 0;
    if(intersection == NULL)
        return path_error("missing original polygon intersection output");
    intersection[0] = path_float_add(first[0], path_float_mul(along_a, dx_a));
    intersection[1] = path_float_add(first[1],
                                    path_float_mul(along_a, path_float_sub(first[3], first[1])));
    return 1;
}

int ps2_func_1E5010(const ps2_path_polygon_view_t *polygon, int32_t include_start,
                    const float from[2], const float to[2], float hit[2], int32_t *edge) {
    float segment[4], best = 0x1.74876ep36f;
    if(edge == NULL)
        return path_error("missing original closest-intersection index");
    *edge = -1;
    if(polygon == NULL || from == NULL || to == NULL)
        return path_error("missing original polygon/segment");
    segment[0] = from[0];
    segment[1] = from[1];
    segment[2] = to[0];
    segment[3] = to[1];
    if(polygon->count == INT32_MAX)
        return path_error("original polygon edge loop would wrap");
    for(int32_t i = 1; i <= polygon->count; ++i) {
        float side[4], crossing[2], dx, dy, distance;
        size_t last = (size_t)(i - 1), next = i == polygon->count ? 0u : (size_t)i;
        if(polygon->points == NULL || last >= polygon->point_count ||
           next >= polygon->point_count)
            return path_error("original polygon vertex outside borrowed backing");
        side[0] = polygon->points[last][0];
        side[1] = polygon->points[last][1];
        side[2] = polygon->points[next][0];
        side[3] = polygon->points[next][1];
        int crosses = ps2_func_1E3E60(segment, side, crossing);
        if(crosses < 0)
            return -1;
        if(crosses == 0)
            continue;
        dx = path_float_sub(crossing[0], from[0]);
        dy = path_float_sub(crossing[1], from[1]);
        if(include_start == 0 && fabsf(dx) < 0x1.ad7f2ap-24f &&
           fabsf(dy) < 0x1.ad7f2ap-24f)
            continue;
        distance = path_float_square_sum(dx, dy);
        if(*edge < 0 || distance < best) {
            if(hit == NULL)
                return path_error("missing original closest-intersection output");
            best = distance;
            *edge = i;
            hit[0] = crossing[0];
            hit[1] = crossing[1];
        }
    }
    if(*edge == polygon->count)
        *edge = 0;
    return *edge >= 0;
}

int ps2_func_1E8BA0(const ps2_path_polygon_set_view_t *set, int32_t include_start,
                    const float from[2], const float to[2], float hit[2],
                    int32_t *polygon_index, int32_t *edge) {
    float best = 0x1.fffffep127f;
    int found = 0;
    if(set == NULL || from == NULL || to == NULL)
        return path_error("missing original polygon-set search input");
    for(int32_t i = 0; i < set->count; ++i) {
        float crossing[2], dx, dy, distance;
        int32_t inner_edge;
        int intersects;
        if(set->items == NULL || (size_t)i >= set->item_count || set->items[i] == NULL)
            return path_error("original polygon-set item outside borrowed backing");
        intersects = ps2_func_1E5010(set->items[i], include_start, from, to,
                                     crossing, &inner_edge);
        if(intersects < 0)
            return -1;
        if(intersects == 0)
            continue;
        dx = path_float_sub(crossing[0], from[0]);
        dy = path_float_sub(crossing[1], from[1]);
        distance = path_float_square_sum(dx, dy);
        if(!(distance < best))
            continue;
        if(hit == NULL || polygon_index == NULL || edge == NULL)
            return path_error("missing original polygon-set search output");
        found = 1;
        best = distance;
        hit[0] = crossing[0];
        hit[1] = crossing[1];
        *polygon_index = i;
        *edge = inner_edge;
    }
    return found;
}

static ps2_path_candidate_bank_t *path_candidate_bank(ps2_path_candidate_state_t *self,
                                                      int32_t bank) {
    if(self == NULL || bank < 0 || bank >= 2) {
        path_error("missing/outside original candidate bank");
        return NULL;
    }
    return &self->banks[bank];
}

static int path_candidate_reserve(ps2_path_candidate_array_t *array, int32_t required) {
    ps2_path_collision_candidate_t **items;
    int32_t copy, capacity = array->capacity;
    if(capacity >= required)
        return 1;
    if(capacity <= 0)
        capacity = 1;
    while(capacity < required) {
        if(capacity > INT32_MAX / 2)
            return path_error("original candidate array capacity would wrap");
        capacity *= 2;
    }
    if((size_t)capacity > SIZE_MAX / sizeof(*items))
        return path_error("original candidate array size overflow");
    items = malloc((size_t)capacity * sizeof(*items));
    if(items == NULL)
        return path_error("original candidate array allocation failed");
    copy = array->count < required ? array->count : required;
    if(copy > 0 && array->items == NULL) {
        free(items);
        return path_error("missing original candidate array copy backing");
    }
    if(array->items != NULL) {
        if(!array->owned || (copy > 0 && (size_t)copy > array->item_count)) {
            free(items);
            return path_error("original candidate array cannot release/copy borrowed backing");
        }
        for(int32_t i = 0; i < copy; ++i)
            items[i] = array->items[i];
        free(array->items);
    }
    array->items = items;
    array->capacity = capacity;
    array->item_count = (size_t)capacity;
    array->owned = 1;
    return 1;
}

static int path_candidate_append(ps2_path_candidate_array_t *array,
                                  ps2_path_collision_candidate_t *node) {
    int32_t index = array->count;
    int32_t next = path_wrap(index, 1);
    if(path_candidate_reserve(array, next) < 0)
        return -1;
    array->count = next;
    if(array->items == NULL || index < 0 || (size_t)index >= array->item_count)
        return path_error("original candidate array append outside physical backing");
    array->items[index] = node;
    return 1;
}

/* DC: room for all the ones of a list before the first, not to leave it half
 * done without memory. */
static int path_candidate_reserve_list(ps2_path_candidate_array_t *array,
                                       const ps2_path_collision_candidate_t *node, int32_t more) {
    for(; node != NULL; node = node->next)
        more = path_wrap(more, 1);
    return path_candidate_reserve(array, path_wrap(array->count, more));
}

int ps2_func_1E67A0(ps2_path_candidate_state_t *self, int32_t bank) {
    ps2_path_candidate_bank_t *selected = path_candidate_bank(self, bank);
    ps2_path_collision_candidate_t *node;
    int32_t count, start;
    if(selected == NULL)
        return -1;
    if(selected->sentinel == NULL)
        return path_error("missing original candidate list sentinel");
    node = selected->sentinel->next;
    if(path_candidate_reserve_list(&self->recycled, node, selected->closed.count) < 0)
        return -1;
    while(node != NULL) {
        if(path_candidate_append(&self->recycled, node) < 0)
            return -1;
        node = node->next;
    }
    selected->sentinel->next = NULL;
    count = selected->closed.count;
    if(count == 0)
        return 1;
    start = self->recycled.count;
    int32_t next = path_wrap(start, count);
    if(path_candidate_reserve(&self->recycled, next) < 0)
        return -1;
    self->recycled.count = next;
    for(int32_t i = 0; i < count; ++i) {
        int32_t destination = path_wrap(start, i);
        if(selected->closed.items == NULL || (size_t)i >= selected->closed.item_count ||
           self->recycled.items == NULL || destination < 0 ||
           (size_t)destination >= self->recycled.item_count)
            return path_error("original candidate recycling outside borrowed backing");
        self->recycled.items[destination] = selected->closed.items[i];
    }
    if(path_candidate_reserve(&selected->closed, 0) < 0)
        return -1;
    selected->closed.count = 0;
    return 1;
}

int ps2_func_1E6B00(ps2_path_candidate_state_t *self, int32_t bank) {
    ps2_path_candidate_bank_t *selected = path_candidate_bank(self, bank);
    ps2_path_collision_candidate_t *node;
    if(selected == NULL)
        return -1;
    if(selected->sentinel == NULL)
        return path_error("missing original candidate reset sentinel");
    node = selected->sentinel->next;
    if(path_candidate_reserve_list(&selected->closed, node, 0) < 0)
        return -1;
    while(node != NULL) {
        if(path_candidate_append(&selected->closed, node) < 0)
            return -1;
        node = node->next;
    }
    selected->sentinel->next = NULL;
    for(int32_t i = 0; i < selected->closed.count; ++i) {
        if(selected->closed.items == NULL || (size_t)i >= selected->closed.item_count ||
           selected->closed.items[i] == NULL)
            return path_error("original candidate reset outside borrowed backing");
        selected->closed.items[i]->polygon = -1;
        selected->closed.items[i]->edge = -1;
    }
    return 1;
}

int ps2_func_1E8A10(ps2_path_candidate_state_t *self, int32_t bank,
                    ps2_path_collision_candidate_t *node) {
    ps2_path_candidate_bank_t *selected;
    ps2_path_collision_candidate_t *previous;
    if(node == NULL || node->prev == NULL)
        return path_error("missing original candidate unlink predecessor");
    previous = node->prev;
    previous->next = node->next;
    if(node->next != NULL)
        node->next->prev = previous;
    selected = path_candidate_bank(self, bank);
    if(selected == NULL)
        return -1;
    return path_candidate_append(&selected->closed, node);
}

int ps2_func_1EB0D0(ps2_path_collision_query_view_t *self, ps2_path_node_t *output,
                    ps2_path_collision_candidate_t *head, int32_t mask,
                    int32_t player, const int32_t *allow_ids, int32_t allow_count) {
    ps2_path_collision_candidate_t *current = head;
    while(current != NULL && current->parent != NULL && current->parent->parent != NULL) {
        int blocked;
        ps2_path_collision_candidate_t *grandparent = current->parent->parent;
        if(self == NULL || self->obstructions == NULL)
            return path_error("missing original parent-chain obstruction manager");
        if(ps2_func_1EE350(self->obstructions, mask, current->point[0], current->point[1],
                            grandparent->point[0], grandparent->point[1]) < 0)
            return -1;
        if(current->parent == NULL || (grandparent = current->parent->parent) == NULL)
            return path_error("original parent chain changed during obstacle setup");
        blocked = ps2_func_1EE910(self->obstructions, 0x40, player, allow_ids, allow_count,
                                  current->point[0], current->point[1],
                                  grandparent->point[0], grandparent->point[1]);
        if(blocked < 0)
            return -1;
        if((uint8_t)blocked == 0) {
            if(current->parent == NULL)
                return path_error("original parent chain changed during obstruction query");
            current->parent = current->parent->parent;
        } else
            current = current->parent;
    }
    for(current = head; current != NULL; current = current->parent) {
        float point[3] = {current->point[0], 0.0f, current->point[1]};
        if(ps2_func_1FD540(output, point) < 0)
            return -1;
    }
    return 1;
}

static float path_candidate_distance(const float first[2], const float second[2]) {
    float dx = path_float_sub(first[0], second[0]);
    float dy = path_float_sub(first[1], second[1]);
    return sqrtf(path_float_square_sum(dx, dy));
}

static int path_candidate_matches(const ps2_path_collision_candidate_t *node,
                                  const float point[2], int32_t polygon, int32_t edge,
                                  uint8_t coordinates) {
    if(coordinates == 0)
        return node->polygon == polygon && node->edge == edge;
    return path_points_match(point, node->point);
}

int ps2_func_1E82D0(ps2_path_candidate_state_t *self, int32_t bank, int32_t open,
                    ps2_path_collision_candidate_t *parent, const float point[2],
                    const float target[2], int32_t polygon, int32_t edge,
                    int32_t tag, int32_t compare_coordinates,
                    ps2_path_collision_candidate_t **out) {
    ps2_path_candidate_bank_t *selected;
    ps2_path_collision_candidate_t *node, *hint = NULL;
    float cost, estimate;
    uint8_t coordinates = (uint8_t)compare_coordinates;
    if(out == NULL)
        return path_error("missing original candidate construction result");
    *out = NULL;
    if(point == NULL)
        return path_error("missing original candidate construction point");
    cost = parent == NULL ? 0.0f :
           path_float_add(parent->cost, path_candidate_distance(parent->point, point));
    estimate = target == NULL ? 0.0f : path_candidate_distance(point, target);
    selected = path_candidate_bank(self, bank);
    if(selected == NULL)
        return -1;
    open = (uint8_t)open;
    if(open != 0 && ((polygon >= 0 && edge >= 0) || coordinates != 0)) {
        float total = path_float_add(cost, estimate);
        if(selected->sentinel == NULL)
            return path_error("missing original candidate construction sentinel");
        node = selected->sentinel->next;
        while(node != NULL) {
            if(path_candidate_matches(node, point, polygon, edge, coordinates)) {
                if(node->cost <= cost)
                    return 0;
                if(ps2_func_1E8A10(self, bank, node) < 0)
                    return -1;
                break;
            }
            if(hint == NULL && total < path_float_add(node->cost, node->estimate))
                hint = node->prev;
            node = node->next;
        }
        if(node == NULL) {
            int32_t limit = coordinates == 0 ? selected->closed.count :
                            path_wrap(selected->closed.count, -1);
            for(int32_t i = 0; i < limit; ++i) {
                if(selected->closed.items == NULL ||
                   (size_t)i >= selected->closed.item_count ||
                   selected->closed.items[i] == NULL)
                    return path_error("original candidate duplicate scan outside backing");
                node = selected->closed.items[i];
                if(path_candidate_matches(node, point, polygon, edge, coordinates) &&
                   node->cost <= cost)
                    return 0;
            }
        }
    }
    if(self->recycled.count > 0) {
        int32_t index = self->recycled.count - 1;
        if(self->recycled.items == NULL || (size_t)index >= self->recycled.item_count)
            return path_error("original candidate free-list pop outside backing");
        node = self->recycled.items[index];
        if(path_candidate_reserve(&self->recycled, index) < 0)
            return -1;
        self->recycled.count = index;
    } else {
        uint8_t index;
        if(self->pool_used == NULL || self->pool == NULL)
            return path_error("missing original candidate pool globals");
        index = *self->pool_used;
        if((size_t)index >= self->pool_count)
            return path_error("original candidate pool slot outside borrowed backing");
        node = &self->pool[index];
        memset(node, 0, sizeof(*node));
        *self->pool_used = (uint8_t)(index + 1);
    }
    if(node == NULL)
        return path_error("missing original recycled candidate");
    *out = node;
    node->estimate = estimate;
    node->cost = cost;
    node->parent = parent;
    float x = point[0], y = point[1];
    node->point[0] = x;
    node->point[1] = y;
    node->polygon = polygon;
    node->edge = edge;
    node->tag = tag;
    node->next = NULL;
    node->prev = NULL;
    if(open != 0) {
        float total = path_float_add(node->cost, node->estimate);
        if(hint == NULL) {
            hint = selected->sentinel;
            if(hint == NULL)
                return path_error("missing original candidate insertion sentinel");
            while(hint->next != NULL &&
                  !(total <= path_float_add(hint->next->cost, hint->next->estimate)))
                hint = hint->next;
        }
        node->next = hint->next;
        hint->next = node;
        node->prev = hint;
        if(node->next != NULL)
            node->next->prev = node;
    } else if(path_candidate_append(&selected->closed, node) < 0) {
        return -1;
    }
    return 1;
}

static int path_route_workspace_reset(ps2_path_node_t *nodes, size_t node_slots) {
    for(unsigned i = 0; i < 4; ++i) {
        if(nodes == NULL || i >= node_slots)
            return path_error("original route workspace reset outside borrowed backing");
        nodes[i].f20 = 0;
    }
    return 1;
}

int ps2_func_1EB210(ps2_path_node_t *nodes, size_t node_slots) {
    return path_route_workspace_reset(nodes, node_slots);
}

int ps2_func_1EB250(ps2_path_node_t *nodes, size_t node_slots) {
    return path_route_workspace_reset(nodes, node_slots);
}

int ps2_func_1EA7E0(ps2_path_collision_frontier_view_t *self,
                    const ps2_path_polygon_view_t *polygon,
                    const float start[2], const float target[2],
                    const ps2_object_t *target_object, float radius, float margin,
                    int32_t mask, int32_t iterations, uint8_t offset, int32_t player,
                    ps2_path_node_t *nodes, size_t node_slots, int32_t *faces,
                    size_t face_slots, int32_t max_results, int32_t *count,
                    const int32_t *allow_ids, int32_t allow_count, uint8_t *changed) {
    static const float offsets[16][2] = {
        {0, 1}, {1, 0}, {0, -1}, {-1, 0},
        {0x1.6a09e6p-1f, 0x1.6a09e6p-1f}, {0x1.6a09e6p-1f, -0x1.6a09e6p-1f},
        {-0x1.6a09e6p-1f, -0x1.6a09e6p-1f}, {-0x1.6a09e6p-1f, 0x1.6a09e6p-1f},
        {0x1.87de2ap-2f, 0x1.d906bcp-1f}, {0x1.d906bcp-1f, 0x1.87de2ap-2f},
        {0x1.d906bcp-1f, -0x1.87de2ap-2f}, {0x1.d906bcp-1f, -0x1.87de2ap-2f},
        {-0x1.87de2ap-2f, -0x1.d906bcp-1f}, {-0x1.d906bcp-1f, -0x1.87de2ap-2f},
        {-0x1.d906bcp-1f, 0x1.87de2ap-2f}, {-0x1.87de2ap-2f, 0x1.d906bcp-1f}
    };
    static const float directions[4][2] = {{0, -1}, {0, 1}, {-1, 0}, {1, 0}};
    ps2_path_collision_candidate_t *initial, *current, *goal = NULL, *closest = NULL;
    ps2_path_candidate_state_t *candidates;
    float closest_distance;
    int inside, visits = 0;
    if(count == NULL)
        return path_error("missing original frontier count output");
    *count = 0;
    if(changed == NULL)
        return path_error("missing original frontier changed output");
    *changed = 0;
    if(polygon == NULL || start == NULL || nodes == NULL) {
        path_error("original frontier invalid polygon/start/output");
        return 6;
    }
    if(self == NULL || (candidates = self->candidates) == NULL)
        return path_error("missing original frontier candidate state");
    if(ps2_func_1E67A0(candidates, 1) < 0)
        return -1;
    closest_distance = target == NULL ? 0.0f : path_candidate_distance(start, target);
    if(ps2_func_1E82D0(candidates, 1, 1, NULL, start, target, -1, -1, -1, 0,
                        &initial) < 0)
        return -1;
    if(initial == NULL)
        return 6;
    inside = ps2_func_1E6130(polygon, start);
    if(inside < 0)
        return -1;
    if(inside) {
        int exit = 0;
        if(ps2_func_1E8A10(candidates, 1, initial) < 0)
            return -1;
        for(unsigned i = 0; i < 16; ++i) {
            float point[2], scale = path_float_mul(2.0f, radius);
            point[0] = path_float_add(start[0], path_float_mul(scale, offsets[i][0]));
            point[1] = path_float_add(start[1], path_float_mul(scale, offsets[i][1]));
            int blocked = ps2_func_1E6130(polygon, point);
            if(blocked < 0)
                return -1;
            if(blocked)
                continue;
            ps2_path_collision_candidate_t *created;
            if(ps2_func_1E82D0(candidates, 1, 1, initial, point, target, -1, -1, -1, 0,
                                &created) < 0)
                return -1;
            exit = 1;
        }
        if(!exit)
            return 3;
    }
    while(goal == NULL && visits < iterations && *count < max_results) {
        const ps2_obstruction_grid_t *grid;
        const int32_t *bounds;
        ps2_path_candidate_bank_t *bank = path_candidate_bank(candidates, 1);
        ++visits;
        if(bank == NULL || bank->sentinel == NULL)
            return path_error("missing original frontier open sentinel");
        current = bank->sentinel->next;
        if(current == NULL)
            break;
        if(ps2_func_1E8A10(candidates, 1, current) < 0)
            return -1;
        if(current->point[0] < radius)
            continue;
        if(self->query == NULL || self->query->obstructions == NULL ||
           (grid = self->query->obstructions->grid) == NULL)
            return path_error("missing original frontier obstruction dimensions");
        if(!(current->point[0] <= path_float_sub((float)grid->width, radius)) ||
           current->point[1] < radius ||
           !(current->point[1] <= path_float_sub((float)grid->height, radius)))
            continue;
        if(self->input == NULL)
            return path_error("missing original frontier polygon input bounds");
        bounds = self->input->bounds;
        if(current->point[0] < path_float_add((float)bounds[0], radius) ||
           !(current->point[0] <= path_float_sub((float)path_wrap(bounds[2], 1), radius)) ||
           current->point[1] < path_float_add((float)bounds[1], radius) ||
           !(current->point[1] <= path_float_sub((float)path_wrap(bounds[3], 1), radius)))
            break;
        if(target_object != NULL) {
            float distance;
            if(ps2_func_269190(target_object, current->point[0], current->point[1],
                                0.0f, &distance) < 0)
                return -1;
            if(path_float_sub(distance, radius) <= path_float_add(0x1.a36e2ep-14f, margin)) {
                goal = current;
                break;
            }
        } else if(target != NULL) {
            float limit = path_float_add(margin, radius);
            float distance = path_float_square_sum(path_float_sub(current->point[0], target[0]),
                                                    path_float_sub(current->point[1], target[1]));
            if(distance <= path_float_add(0x1.a36e2ep-14f, path_float_mul(limit, limit))) {
                goal = current;
                break;
            }
        }
        if(target != NULL && current->estimate < closest_distance) {
            closest_distance = current->estimate;
            closest = current;
        }
        if(target != NULL) {
            if(ps2_func_1EE350(self->query->obstructions, mask,
                                current->point[0], current->point[1], target[0], target[1]) < 0)
                return -1;
            int blocked = ps2_func_1EE910(self->query->obstructions, 0x40, player,
                                          allow_ids, allow_count, current->point[0],
                                          current->point[1], target[0], target[1]);
            if(blocked < 0)
                return -1;
            if((uint8_t)blocked == 0) {
                if(ps2_func_1E82D0(candidates, 1, 0, current, target, target, -1, -1, 1, 0,
                                    &goal) < 0)
                    return -1;
                break;
            }
        }
        for(int32_t direction = 0; direction < 4; ++direction) {
            float point[2];
            int32_t record, face;
            ps2_path_collision_candidate_t *created;
            if(current == NULL)
                continue;
            if(current->tag == direction ||
               (current->tag >= 0 && current->tag < 4 &&
                (current->tag ^ 1) == direction) ||
               (current->edge == 0 && direction == 0) ||
               (current->edge == 1 && direction == 2) ||
               (current->edge == 2 && direction == 1) ||
               (current->edge == 3 && direction == 3))
                continue;
            int hit = ps2_func_1E5450(polygon, current->point, direction, current->polygon,
                                       point, &record, &face);
            if(hit < 0)
                return -1;
            if(hit) {
                if(ps2_func_1E82D0(candidates, 1, 1, current, point, target, record, face,
                                    direction, 1, &created) < 0)
                    return -1;
                continue;
            }
            *changed = 1;
            hit = ps2_func_1E5950(polygon, current->point, direction, point, &face);
            if(hit < 0)
                return -1;
            if(!hit)
                continue;
            if(target != NULL) {
                if(ps2_func_1E82D0(candidates, 1, 1, current, point, target, -1, face,
                                    direction, 1, &created) < 0)
                    return -1;
                continue;
            }
            if(*count >= max_results)
                continue;
            if(offset) {
                point[0] = path_float_add(point[0],
                                          path_float_mul(0x1.0624dep-10f, directions[direction][0]));
                point[1] = path_float_add(point[1],
                                          path_float_mul(0x1.0624dep-10f, directions[direction][1]));
            }
            if(ps2_func_1E82D0(candidates, 1, 0, current, point, NULL, -1, -1, -1, 0,
                                &current) < 0)
                return -1;
            if(current == NULL)
                break;
            int keep = 1;
            for(int32_t i = 0; i < *count; ++i) {
                if(i < 0 || (size_t)i >= node_slots || nodes[i].vectors == NULL ||
                   (int8_t)nodes[i].f20 <= 0)
                    return path_error("original frontier duplicate scan outside route backing");
                const float *last = nodes[i].vectors[(int8_t)nodes[i].f20 - 1];
                if(!(fabsf(path_float_sub(current->point[0], last[0])) < 0x1.47ae14p-7f) ||
                   !(fabsf(path_float_sub(current->point[1], last[2])) < 0x1.47ae14p-7f))
                    continue;
                keep = current->cost <= nodes[i].f10;
                break;
            }
            if(!keep)
                continue;
            if((size_t)direction >= node_slots)
                return path_error("original frontier direction slot outside route backing");
            /* A slot that is counted now may hold an earlier way out. The original
             * puts the new one after it, and the route went through a wall. */
            if(direction != *count || self->any_exit)
                nodes[direction].f20 = 0;
            if(direction == *count)
                *count = path_wrap(*count, 1);
            if(ps2_func_1EB0D0(self->query, &nodes[direction], current, mask, player,
                                allow_ids, allow_count) < 0)
                return -1;
            nodes[direction].f10 = current->cost;
            if(faces != NULL) {
                if((size_t)direction >= face_slots)
                    return path_error("original frontier direction slot outside face backing");
                faces[direction] = face;
            }
        }
    }
    if(target != NULL) {
        if(goal != NULL)
            closest = goal;
        if(closest == NULL)
            return 2;
        if(node_slots == 0)
            return path_error("original frontier final route outside backing");
        if(ps2_func_1EB0D0(self->query, nodes, closest, mask, player, allow_ids, allow_count) < 0)
            return -1;
        return goal == NULL ? 1 : 0;
    }
    return *count > 0 ? (inside ? 5 : 4) : 2;
}

int ps2_func_1E7020(ps2_path_collision_query_view_t *self, float radius) {
    if(self == NULL)
        return path_error("missing original collision-path bounds state");
    self->bounds[0] = radius;
    if(self->obstructions == NULL || self->obstructions->grid == NULL)
        return path_error("missing original collision-path manager dimensions");
    self->bounds[2] = (float)self->obstructions->grid->width - radius;
    self->bounds[1] = radius;
    self->bounds[3] = (float)self->obstructions->grid->height - radius;
    return 1;
}

int ps2_func_1E7070(const ps2_path_collision_query_view_t *self, float x, float y) {
    if(self == NULL)
        return path_error("missing original collision-path bounds");
    return !(x < self->bounds[0]) && x <= self->bounds[2] &&
           !(y < self->bounds[1]) && y <= self->bounds[3];
}

static int path_collision_record(const ps2_path_collision_query_view_t *self,
                                  size_t index, ps2_obstruction_record_t **record) {
    if(self->records == NULL || index >= self->record_slots ||
       (*record = self->records[index]) == NULL)
        return path_error("original collision-path record outside borrowed backing");
    return 1;
}

static int path_collision_scan(ps2_path_collision_query_view_t *self, int32_t mask,
                                int32_t player, const int32_t *allow_ids, int32_t allow_count,
                                const float start[2], const float target[2]) {
    if(ps2_func_1EE350(self->obstructions, mask, start[0], start[1],
                       target[0], target[1]) < 0)
        return -1;
    return ps2_func_1EF900(self->obstructions, 0x40, &self->count, self->records,
                           self->capacity, self->record_slots, player,
                           allow_ids, allow_count, start[0], start[1], target[0], target[1]);
}

static int path_collision_clear(const ps2_path_collision_query_view_t *self,
                                 int32_t target_id) {
    ps2_obstruction_record_t *record;
    if(self->count == 0)
        return 1;
    if(self->count != 1 || target_id < 0)
        return 0;
    if(path_collision_record(self, 0, &record) < 0)
        return -1;
    return record->id == target_id;
}

static int path_append_flat(ps2_path_node_t *node, const float point[2]) {
    float vector[3] = {point[0], 0.0f, point[1]};
    return ps2_func_1FD630(node, vector);
}

int ps2_func_1E8CD0(ps2_path_collision_query_view_t *self,
                    const float start[2], const float target[2], float radius,
                    int32_t mask, int32_t target_id, ps2_path_node_t *node,
                    int32_t player, const int32_t *allow_ids, int32_t allow_count) {
    ps2_obstruction_record_t *record;
    float center[2], candidate[2], perpendicular[2], offset, inverse;
    volatile float delta, half, squared_x, squared_y, product;
    int selected, result;
    if(self == NULL || start == NULL || target == NULL)
        return path_error("missing original local collision-path state/endpoints");
    if(path_collision_scan(self, mask, player, allow_ids, allow_count, start, target) < 0)
        return -1;
    result = path_collision_clear(self, target_id);
    if(result < 0)
        return -1;
    if(result != 0) {
        if(path_append_flat(node, start) < 0 || path_append_flat(node, target) < 0)
            return -1;
        return 1;
    }
    selected = self->count == 1 ? 0 : -1;
    if(self->count == 2 && target_id == -1) {
        if(path_collision_record(self, 0, &record) < 0)
            return -1;
        if(record->id == -1)
            selected = 1;
        else {
            if(path_collision_record(self, 1, &record) < 0)
                return -1;
            if(record->id == -1)
                selected = 0;
        }
    }
    if(selected < 0)
        return 0;
    if(path_collision_record(self, (size_t)selected, &record) < 0)
        return -1;
    for(unsigned i = 0; i < 4; ++i)
        if(record->directions[i] >= 8)
            return path_error("original collision-path direction outside record geometry");
    center[0] = 0.5f * (record->geometry[record->directions[0]] +
                        record->geometry[record->directions[2]]);
    center[1] = 0.5f * (record->geometry[record->directions[1]] +
                        record->geometry[record->directions[3]]);
    delta = record->geometry[record->directions[2]] -
              record->geometry[record->directions[0]];
    half = 0.5f * delta;
    offset = half + radius;
    offset = 0x1.6a09e6p0f * offset;
    perpendicular[0] = start[0] - target[0];
    perpendicular[1] = start[1] - target[1];
    squared_x = perpendicular[0] * perpendicular[0];
    squared_y = perpendicular[1] * perpendicular[1];
    inverse = 1.0f / sqrtf(squared_x + squared_y);
    perpendicular[0] = perpendicular[0] * inverse;
    perpendicular[1] = perpendicular[1] * inverse;
    delta = perpendicular[0];
    perpendicular[0] = -perpendicular[1];
    perpendicular[1] = delta;
    for(unsigned side = 0; side < 2; ++side) {
        for(unsigned axis = 0; axis < 2; ++axis) {
            product = perpendicular[axis] * offset;
            candidate[axis] = side == 0 ? center[axis] + product : center[axis] - product;
        }
        result = ps2_func_1E7070(self, candidate[0], candidate[1]);
        if(result < 0)
            return -1;
        if(result == 0)
            continue;
        if(path_collision_scan(self, mask, player, allow_ids, allow_count, start, candidate) < 0)
            return -1;
        if(self->count != 0)
            continue;
        if(path_collision_scan(self, mask, player, allow_ids, allow_count, candidate, target) < 0)
            return -1;
        result = path_collision_clear(self, target_id);
        if(result < 0)
            return -1;
        if(result == 0)
            continue;
        if(path_append_flat(node, start) < 0 || path_append_flat(node, candidate) < 0 ||
           path_append_flat(node, target) < 0)
            return -1;
        return 1;
    }
    return 0;
}

static int path_collision_search_cleanup(ps2_path_collision_query_view_t *query,
                                          int status) {
    if(ps2_func_1EE070(query->obstructions) < 0 ||
       ps2_func_1EE8F0(query->obstructions, 0, 0.0f) < 0)
        return -1;
    return status;
}

static int path_collision_search_polygon(const ps2_path_collision_search_view_t *self,
                                          int32_t index, ps2_path_polygon_view_t **out) {
    ps2_path_polygon_view_t **slot;
    if(self->input == NULL || self->input->bank == NULL)
        return path_error("missing original collision-search polygon bank");
    if(path_polygon_bank_slot(self->input->bank, index, &slot) < 0)
        return -1;
    if(*slot == NULL)
        return path_error("missing original collision-search polygon");
    *out = *slot;
    return 1;
}

static int path_collision_search_vector(const ps2_path_node_t *node, int32_t index,
                                         const float **out) {
    if(node == NULL || node->vectors == NULL || index < 0 || index >= node->f21)
        return path_error("original collision-search route outside retained backing");
    *out = node->vectors[index];
    return 1;
}

static int path_collision_search_vertex(const ps2_path_polygon_view_t *polygon,
                                         int32_t index, const float **out) {
    if(polygon->points == NULL || index < 0 || (size_t)index >= polygon->point_count)
        return path_error("original collision-search vertex outside polygon backing");
    *out = polygon->points[index];
    return 1;
}

int ps2_func_1E9150(ps2_path_collision_search_view_t *self,
                    int32_t target_id, int32_t mask, ps2_path_node_t *output,
                    uint8_t reuse_bounds, int32_t player,
                    const int32_t *allow_ids, int32_t allow_count, size_t allow_slots,
                    float start_x, float start_y, float radius,
                    float target_x, float target_y, float margin, int32_t mode) {
    ps2_path_collision_query_view_t *query;
    ps2_path_candidate_state_t *state;
    ps2_path_polygon_input_view_t *input;
    ps2_path_polygon_view_t *polygon;
    ps2_path_collision_candidate_t *closest = NULL, *start_node, *current, *node;
    const ps2_object_t *object = NULL;
    float start[2] = {start_x, start_y}, target[2] = {target_x, target_y}, distance;
    int32_t visited = 0, expansions = 0, selected_route = -1;
    int stop = 0, found = 0, partial = 0, escaped = 0, result;
    if(self == NULL)
        return path_error("missing original collision-search controller");
    input = self->input;
    if(!reuse_bounds) {
        if(input == NULL)
            return path_error("missing original collision-search bounds storage");
        for(unsigned i = 0; i < 4; ++i)
            input->bounds[i] = -1;
    }
    if(output == NULL)
        return 4;
    query = self->query;
    if(ps2_func_1E7020(query, radius) < 0)
        return -1;
    result = ps2_func_1E7070(query, start_x, start_y);
    if(result <= 0)
        return result < 0 ? -1 : 4;
    result = ps2_func_1E7070(query, target_x, target_y);
    if(result <= 0)
        return result < 0 ? -1 : 4;
    if(target_id >= 0) {
        if(self->registry == NULL || self->registry->capacity <= 0 ||
           self->registry->capacity > PS2_OBJECT_REGISTRY_CAPACITY)
            return path_error("missing/invalid original collision-search object registry");
        object = ps2_func_332E60(self->registry, target_id);
    }
    if(object != NULL) {
        if(ps2_func_269220(object, start_x, start_y, 0.0f, &distance) < 0)
            return -1;
    } else
        distance = path_polygon_distance_squared(start, target);
    float threshold = path_float_add(margin, radius);
    if(distance <= path_float_mul(threshold, threshold))
        return 0;
    if(ps2_func_1E6FC0(query, 256, NULL, 0) < 0 ||
       ps2_func_1EE8F0(query->obstructions, !(radius <= 0.0f),
                        radius <= 0.0f ? 0.0f : path_float_mul(0.5f, radius)) < 0 ||
       ps2_func_1EE070(query->obstructions) < 0)
        return -1;
    if(input == NULL || input->ignored == NULL)
        return path_error("missing original collision-search exclusion state");
    if(ps2_func_1EE850(query->obstructions, input->ignored->enabled,
                       input->ignored->ids, input->ignored->count) < 0)
        return -1;
    if(mode == 0 || mode == 1) {
        result = ps2_func_1E8CD0(query, start, target, radius, mask, target_id,
                                 output, player, allow_ids, allow_count);
        if(result < 0)
            return -1;
        if((uint8_t)result != 0)
            return path_collision_search_cleanup(query, 1);
    }
    if(mode == 1)
        return 3;
    if(input->bank == NULL)
        return path_error("missing original collision-search input bank");
    if(!reuse_bounds || input->bounds[0] == -1) {
        for(unsigned axis = 0; axis < 2; ++axis) {
            float low = start[axis] < target[axis] ? start[axis] : target[axis];
            float high = start[axis] < target[axis] ? target[axis] : start[axis];
            input->bounds[axis] = path_wrap(ps2_func_123350(low), -2);
            input->bounds[axis + 2] = path_wrap(ps2_func_123350(high), 2);
        }
        if(input->bounds[0] < 0)
            input->bounds[0] = 0;
        if(input->bounds[2] >= query->obstructions->grid->width)
            input->bounds[2] = path_wrap(query->obstructions->grid->width, -1);
        if(input->bounds[1] < 0)
            input->bounds[1] = 0;
        if(input->bounds[3] >= query->obstructions->grid->height)
            input->bounds[3] = path_wrap(query->obstructions->grid->height, -1);
        reuse_bounds = 0;
    }
    if(object == NULL) {
        if(ps2_func_1EF900(query->obstructions, 0x20, &query->count, query->records,
                            query->capacity, query->record_slots, player, allow_ids,
                            allow_count, target_x, target_y, 0.0f, 0.0f) < 0)
            return -1;
        for(int32_t i = 0; i < query->count; ++i) {
            ps2_obstruction_record_t *record;
            if(path_collision_record(query, (size_t)i, &record) < 0)
                return -1;
            if(record->object != NULL) {
                object = record->object;
                break;
            }
        }
    }
    state = self->candidates;
    if(ps2_func_1E67A0(state, 0) < 0)
        return -1;
    distance = path_candidate_distance(start, target);
    ps2_path_collision_frontier_view_t frontier = {
        .candidates = state, .query = query, .input = input, .any_exit = self->any_exit
    };
    while(!stop && visited < self->limit && expansions < 2) {
        int32_t start_polygon = -1, target_polygon = -1;
        uint8_t changed;
        int32_t count;
        if(ps2_func_1E6B00(state, 0) < 0)
            return -1;
        if(!reuse_bounds && expansions == 0 &&
           ps2_func_1E7100(input, (uint32_t)mask, player, allow_ids, allow_count,
                            allow_slots, radius) < 0)
            return -1;
        if(ps2_func_1E82D0(state, 0, 1, NULL, start, target, -1, -1, -1, 0,
                            &start_node) < 0)
            return -1;
        if(start_node == NULL)
            return path_collision_search_cleanup(query, 4);
        for(unsigned endpoint = 0; endpoint < 2; ++endpoint) {
            const float *point = endpoint == 0 ? start : target;
            for(int32_t i = 0; i < input->bank->count; ++i) {
                if(path_collision_search_polygon(self, i, &polygon) < 0)
                    return -1;
                result = ps2_func_1E4F40(polygon, point[0], point[1]);
                if(result < 0)
                    return -1;
                if(result != 0) {
                    if(endpoint == 0)
                        start_polygon = i;
                    else
                        target_polygon = i;
                    break;
                }
            }
        }
        partial = 0;
        if(start_polygon >= 0 && start_polygon == target_polygon) {
            output->f20 = 0;
            if(path_collision_search_polygon(self, start_polygon, &polygon) < 0)
                return -1;
            result = ps2_func_1EA7E0(&frontier, polygon, start, target, object,
                                      radius, margin, mask, 64, 0, player, output, 1,
                                      NULL, 0, 1, &count, allow_ids, allow_count, &changed);
            if(result < 0)
                return -1;
            if(result == 0)
                return path_collision_search_cleanup(query, object != NULL && target_id <= 0 ? 2 : 1);
            if(result == 3 || changed == 0)
                return path_collision_search_cleanup(query, 3);
            if(result == 1)
                partial = 1;
        }
        if(start_polygon >= 0) {
            count = 0;
            if(ps2_func_1EB210(self->routes[0], self->route_slots[0]) < 0 ||
               path_collision_search_polygon(self, start_polygon, &polygon) < 0)
                return -1;
            result = ps2_func_1EA7E0(&frontier, polygon, start, NULL, NULL,
                                      radius, margin, mask, 64, 1, player,
                                      self->routes[0], self->route_slots[0], NULL, 0, 4,
                                      &count, allow_ids, allow_count, &changed);
            if(result < 0)
                return -1;
            /* 1EA7E0 keeps each way out in the slot of its direction but counts
             * none until it finds the first direction, so a villager that touched
             * a carcass by the town centre stood there with a full load. Since
             * PS2_RULES_EXITS those that it kept are looked at too. */
            if(count <= 0 && self->any_exit)
                for(int32_t i = 0; i < 4 && (size_t)i < self->route_slots[0]; ++i)
                    if((int8_t)self->routes[0][i].f20 >= 2)
                        count = i + 1;
            if(count <= 0)
                return path_collision_search_cleanup(query, 3);
            if(ps2_func_1E8A10(state, 0, start_node) < 0)
                return -1;
            for(int32_t i = 0; i < count; ++i) {
                if((size_t)i >= self->route_slots[0])
                    return path_error("original start exits outside route workspace");
                ps2_path_node_t *route = &self->routes[0][i];
                int32_t length = (int8_t)route->f20, j = 1;
                if(length < 2)
                    continue;
                current = start_node;
                while(j < length - 1) {
                    const float *vector;
                    float point[2];
                    if(path_collision_search_vector(route, j, &vector) < 0)
                        return -1;
                    point[0] = vector[0];
                    point[1] = vector[2];
                    if(ps2_func_1E82D0(state, 0, 0, current, point, target,
                                        start_polygon, -1, -1, 0, &current) < 0)
                        return -1;
                    if(current == NULL)
                        break;
                    ++j;
                }
                if(current != NULL) {
                    const float *vector;
                    float point[2];
                    if(path_collision_search_vector(route, j, &vector) < 0)
                        return -1;
                    point[0] = vector[0];
                    point[1] = vector[2];
                    if(ps2_func_1E82D0(state, 0, 1, current, point, target,
                                        start_polygon, -1, -1, 0, &node) < 0)
                        return -1;
                }
            }
        }
        escaped = 0;
        if(target_polygon >= 0) {
            int32_t faces[4], order[4];
            float distances[4];
            if(ps2_func_1EB250(self->routes[1], self->route_slots[1]) < 0 ||
               path_collision_search_polygon(self, target_polygon, &polygon) < 0 ||
               ps2_func_1E5300(polygon) < 0)
                return -1;
            result = ps2_func_1EA7E0(&frontier, polygon, target, NULL, NULL,
                                      radius, margin, mask, 64, 0, player,
                                      self->routes[1], self->route_slots[1], faces, 4, 4,
                                      &count, allow_ids, allow_count, &changed);
            if(result < 0)
                return -1;
            escaped = result == 5;
            if(count > 4)
                return path_error("original target exits outside four-slot workspace");
            for(int32_t i = 0; i < count; ++i) {
                const float *vertex, *vector;
                if((size_t)i >= self->route_slots[1] || self->routes[1] == NULL)
                    return path_error("original target exit outside route workspace");
                ps2_path_node_t *route = &self->routes[1][i];
                int32_t edge = faces[i] == 0 ? path_wrap(polygon->count, -1) :
                                              path_wrap(faces[i], -1);
                if(path_collision_search_vertex(polygon, edge, &vertex) < 0 ||
                   path_collision_search_vector(route, (int8_t)route->f20 - 1, &vector) < 0)
                    return -1;
                order[i] = i;
                distances[i] = path_float_square_sum(path_float_sub(vector[0], vertex[0]),
                                                      path_float_sub(vector[2], vertex[1]));
            }
            for(int32_t i = 0; i < count; ++i)
                for(int32_t j = i + 1; j < count; ++j)
                    if(faces[j] < faces[i] ||
                       (faces[j] == faces[i] && !(distances[i] <= distances[j]))) {
                        int32_t word = faces[i];
                        float value = distances[i];
                        faces[i] = faces[j];
                        faces[j] = word;
                        distances[i] = distances[j];
                        distances[j] = value;
                        word = order[i];
                        order[i] = order[j];
                        order[j] = word;
                    }
            int32_t inserted = 0;
            for(int32_t i = 0; i < count; ++i) {
                const float *vector;
                float point[2];
                ps2_path_node_t *route = &self->routes[1][order[i]];
                if(path_collision_search_vector(route, (int8_t)route->f20 - 1, &vector) < 0)
                    return -1;
                point[0] = vector[0];
                point[1] = vector[2];
                if(ps2_func_1E5220(polygon, point, path_wrap(inserted, faces[i]), order[i]) < 0)
                    return -1;
                if(faces[i] != 0)
                    inserted = path_wrap(inserted, 1);
            }
        }
        while(!found && visited < self->limit) {
            ++visited;
            current = state->banks[0].sentinel->next;
            if(current == NULL) {
                stop = 1;
                break;
            }
            node = current;
            while(node != NULL) {
                if(node->point[0] < radius ||
                   !(node->point[0] <= path_float_sub((float)query->obstructions->grid->width, radius)) ||
                   node->point[1] < radius ||
                   !(node->point[1] <= path_float_sub((float)query->obstructions->grid->height, radius))) {
                    if(ps2_func_1E8A10(state, 0, current) < 0)
                        return -1;
                    break;
                }
                /* 1E9E4C goes back to where it came from. Games from before
                 * PS2_RULES_ROUTES looked at the other candidates instead. */
                node = self->whole_way ? node->parent : node->next;
            }
            if(node != NULL)
                continue;
            if(current->point[0] < path_float_add((float)input->bounds[0], radius) ||
               !(current->point[0] <= path_float_sub((float)path_wrap(input->bounds[2], 1), radius)) ||
               current->point[1] < path_float_add((float)input->bounds[1], radius) ||
               !(current->point[1] <= path_float_sub((float)path_wrap(input->bounds[3], 1), radius))) {
                result = ps2_func_1E7620(input, (uint32_t)mask, player, allow_ids,
                                         allow_count, allow_slots, radius);
                if(result < 0)
                    return -1;
                if((uint8_t)result == 0)
                    stop = 1;
                else
                    expansions = path_wrap(expansions, 1);
                break;
            }
            if(ps2_func_1E8A10(state, 0, current) < 0)
                return -1;
            if(object != NULL) {
                float remaining;
                if(ps2_func_269190(object, current->point[0], current->point[1], 0.0f,
                                    &remaining) < 0)
                    return -1;
                if(path_float_sub(remaining, radius) <= path_float_add(0x1.a36e2ep-14f, margin)) {
                    closest = current;
                    if(target_id >= 0)
                        found = 1;
                    stop = 1;
                    break;
                }
            } else {
                float range = path_float_add(margin, radius);
                if(path_polygon_distance_squared(current->point, target) <=
                   path_float_add(0x1.a36e2ep-14f, path_float_mul(range, range))) {
                    found = stop = 1;
                    closest = current;
                    break;
                }
            }
            if(current->estimate < distance) {
                distance = current->estimate;
                closest = current;
            }
            float hit[2];
            int32_t crossing = -1, edge;
            int eligible = current->edge >= 0;
            ps2_path_polygon_set_view_t set = {
                .count = input->bank->count,
                .items = (const ps2_path_polygon_view_t *const *)input->bank->polygons,
                .item_count = input->bank->polygon_slots
            };
            result = ps2_func_1E8BA0(&set, !eligible, current->point, target,
                                     hit, &crossing, &edge);
            if(result < 0)
                return -1;
            if((uint8_t)result == 0) {
                if(ps2_func_1EE350(query->obstructions, mask, current->point[0],
                                   current->point[1], target_x, target_y) < 0)
                    return -1;
                result = ps2_func_1EE910(query->obstructions, 0x40, player, allow_ids,
                                         allow_count, current->point[0], current->point[1],
                                         target_x, target_y);
                if(result < 0)
                    return -1;
                if((uint8_t)result != 0 && target_polygon >= 0 &&
                   target_polygon == current->polygon && eligible) {
                    int32_t id;
                    if(path_collision_search_polygon(self, target_polygon, &polygon) < 0 ||
                       ps2_func_1E5340(polygon, current->edge, &id) < 0)
                        return -1;
                    if(id >= 0) {
                        if(ps2_func_1E5340(polygon, current->edge, &selected_route) < 0)
                            return -1;
                        result = 0;
                    }
                }
                if((uint8_t)result == 0) {
                    closest = current;
                    if(selected_route < 0 &&
                       ps2_func_1E82D0(state, 0, 0, current, target, target,
                                        -1, -1, -1, 0, &closest) < 0)
                        return -1;
                    stop = found = 1;
                    break;
                }
            }
            if(crossing < 0 || (crossing == current->polygon && current->edge >= 0))
                continue;
            if(ps2_func_1E82D0(state, 0, 0, current, hit, target, crossing, -1, -1, 0,
                                &node) < 0)
                return -1;
            if(node == NULL)
                continue;
            if(node->estimate < distance) {
                distance = node->estimate;
                closest = node;
            }
            if(path_collision_search_polygon(self, crossing, &polygon) < 0)
                return -1;
            int32_t length = polygon->count, left = edge - 1, right = edge;
            ps2_path_collision_candidate_t *ends[2] = {node, node};
            if(left < 0)
                left = path_wrap(length, -1);
            for(int32_t i = 0; i < path_grid_shift(length, 1); ++i) {
                for(unsigned side = 0; side < 2; ++side) {
                    const float *vertex;
                    int32_t index = side == 0 ? left : right;
                    if(ends[side] == NULL)
                        continue;
                    if(path_collision_search_vertex(polygon, index, &vertex) < 0 ||
                       ps2_func_1E82D0(state, 0, 1, ends[side], vertex, target,
                                        crossing, index, -1, 0, &ends[side]) < 0)
                        return -1;
                }
                left = path_wrap(left, -1);
                if(left < 0)
                    left = path_wrap(length, -1);
                right = path_wrap(right, 1);
                if(right >= length)
                    right = 0;
            }
            if(length > 0 && (length & 1)) {
                unsigned side = ends[0] != NULL &&
                                (ends[1] == NULL || ends[0]->cost < ends[1]->cost) ? 0 : 1;
                if(ends[side] != NULL) {
                    const float *vertex;
                    int32_t index = side == 0 ? left : right;
                    if(path_collision_search_vertex(polygon, index, &vertex) < 0 ||
                       ps2_func_1E82D0(state, 0, 1, ends[side], vertex, target,
                                        crossing, index, -1, 0, &node) < 0)
                        return -1;
                }
            }
        }
    }
    int status = 3;
    if(closest != NULL || partial) {
        int retain = 0;
        if(!found && partial) {
            retain = closest == NULL;
            if(closest != NULL) {
                const float *vector;
                float point[2];
                if(path_collision_search_vector(output, (int8_t)output->f20 - 1, &vector) < 0)
                    return -1;
                point[0] = vector[0];
                point[1] = vector[2];
                retain = path_polygon_distance_squared(point, target) <=
                         path_polygon_distance_squared(closest->point, target);
            }
        }
        if(!retain) {
            output->f20 = 0;
            if(ps2_func_1EB0D0(query, output, closest, mask, player, allow_ids, allow_count) < 0)
                return -1;
        }
        if(found) {
            status = 1;
            if(selected_route >= 0) {
                if(self->routes[1] == NULL || (size_t)selected_route >= self->route_slots[1])
                    return path_error("original selected target route outside workspace");
                ps2_path_node_t *route = &self->routes[1][selected_route];
                for(int32_t i = (int8_t)route->f20 - 2; i >= 0; --i) {
                    const float *vector;
                    if(path_collision_search_vector(route, i, &vector) < 0 ||
                       ps2_func_1FD630(output, vector) < 0)
                        return -1;
                }
                if(escaped) {
                    const float *last, *previous;
                    int32_t index = (int8_t)output->f20 - 1;
                    if(path_collision_search_vector(output, index, &last) < 0 ||
                       path_collision_search_vector(output, index - 1, &previous) < 0 ||
                       ps2_func_1EE350(query->obstructions, mask, last[0], last[2],
                                        previous[0], previous[2]) < 0)
                        return -1;
                    if(path_collision_search_vector(output, index, &last) < 0 ||
                       path_collision_search_vector(output, index - 1, &previous) < 0 ||
                       ps2_func_1EF900(query->obstructions, 0x40, &query->count,
                                        query->records, query->capacity, query->record_slots,
                                        player, allow_ids, allow_count, last[0], last[2],
                                        previous[0], previous[2]) < 0)
                        return -1;
                    int remove = query->count >= 2;
                    if(query->count == 1) {
                        ps2_obstruction_record_t *record;
                        if(path_collision_record(query, 0, &record) < 0)
                            return -1;
                        remove = record->id != target_id;
                    }
                    if(remove) {
                        if(ps2_func_1FD6F0(output, index) < 0)
                            return -1;
                        status = 2;
                    }
                }
            }
        } else
            status = 2;
    }
    if(status == 2) {
        const float *vector;
        float point[2];
        int32_t index = (int8_t)output->f20 - 1;
        if(path_collision_search_vector(output, index, &vector) < 0)
            return -1;
        point[0] = vector[0];
        point[1] = vector[2];
        if(path_points_match(point, start)) {
            status = 3;
            output->f20 = 0;
        }
        if(path_collision_search_vector(output, index, &vector) < 0)
            return -1;
        point[0] = vector[0];
        point[1] = vector[2];
        if(!(path_polygon_distance_squared(point, target) <
             path_polygon_distance_squared(start, target))) {
            status = 3;
            output->f20 = 0;
        }
    }
    return path_collision_search_cleanup(query, status);
}

int ps2_func_1FE0A0(ps2_path_collision_search_view_t *self,
                    const float start[3], const float target[3], int32_t target_id,
                    const int32_t *ignored_ids, int32_t ignored_count,
                    const int32_t *allow_ids, int32_t allow_count, size_t allow_slots,
                    ps2_path_node_t *output, float radius, float margin,
                    const float *costs, size_t cost_slots, uint8_t reuse_bounds,
                    int32_t player) {
    if(target_id != -1) {
        const ps2_object_t *object;
        if(self == NULL || self->registry == NULL)
            return path_error("missing original route-wrapper object registry");
        if(target_id >= 0 && (self->registry->capacity <= 0 ||
                              self->registry->capacity > PS2_OBJECT_REGISTRY_CAPACITY))
            return path_error("invalid original route-wrapper object registry");
        object = ps2_func_332E60(self->registry, target_id);
        if(object != NULL) {
            float distance;
            if(start == NULL)
                return path_error("missing original route-wrapper proximity start");
            if(ps2_func_269190(object, start[0], start[2], start[1], &distance) < 0)
                return -1;
            if(path_float_sub(distance, radius) <= margin) {
                if(output != NULL)
                    output->f20 = 0;
                return 0;
            }
        }
    }
    if(output == NULL)
        return 4;
    output->f20 = 0;
    if((ignored_count > 0 && ignored_ids == NULL) ||
       (allow_count > 0 && allow_ids == NULL))
        return 4;
    if(self == NULL || self->registry == NULL)
        return path_error("missing original route-wrapper world");
    const ps2_scn_map_t *map = self->registry->map;
    if(map == NULL)
        return 4;
    if(start == NULL || target == NULL)
        return path_error("missing original route-wrapper positions");
    if(start[0] < 0.0f || start[2] < 0.0f ||
       !(start[0] < (float)map->width) || !(start[2] < (float)map->height) ||
       target[0] < 0.0f || target[2] < 0.0f ||
       !(target[0] < (float)map->width) || !(target[2] < (float)map->height))
        return 4;
    output->f14 = self->registry->timestamp;
    int mask = ps2_func_1EE540(costs, cost_slots);
    if(mask < 0)
        return -1;
    if(self->query == NULL || self->query->obstructions == NULL)
        return path_error("missing original route-wrapper obstruction manager");
    if(ps2_func_1E6CB0(self->ignored, self->registry, self->query->obstructions->grid,
                       1, ignored_ids, ignored_count, (uint32_t)mask) < 0)
        return -1;
    return ps2_func_1E9150(self, target_id, mask, output, reuse_bounds, player,
                           allow_ids, allow_count, allow_slots, start[0], start[2],
                           radius, target[0], target[2], margin, 0);
}

int ps2_func_1D2C70(ps2_path_grid_view_t *self, ps2_path_world_view_t *world,
                    float start_x, float start_y, float target_x, float target_y,
                    float *out_x, float *out_y, ps2_path_search_node_t **detached) {
    ps2_path_node_t *node;
    int result, found = 0;
    if(detached == NULL)
        return path_error("missing original reachable-point recovery output");
    *detached = NULL;
    node = ps2_func_333500(world);
    if(node == NULL)
        return -1;
    result = ps2_func_1D2DE0(self, node, 0, NULL, 0, start_x, start_y,
                             target_x, target_y, 0, 0, detached);
    if(result < 0)
        return -1;
    if((uint8_t)result != 0) {
        for(int32_t count = (int8_t)node->f20; count > 0; --count) {
            float point[3];
            uint8_t *cell;
            int32_t x, y;
            if(ps2_func_1FD4E0(point, node, count - 1) < 0)
                return -1;
            x = ps2_func_123350(point[0]);
            y = ps2_func_123350(point[2]);
            if(path_grid_cell(self, 0, x, y, &cell) < 0)
                return -1;
            if(cell[0] == 0)
                continue;
            if(out_x == NULL)
                return path_error("missing original reachable-point X output");
            *out_x = point[0];
            if(out_y == NULL)
                return path_error("missing original reachable-point Y output");
            *out_y = point[2];
            found = 1;
            break;
        }
    }
    if(ps2_func_3335C0(world, node->f08) < 0)
        return -1;
    return found;
}

int ps2_func_1FD370(ps2_path_world_view_t *world, ps2_path_chain_t *chain) {
    ps2_path_node_t *node;
    if(chain == NULL)
        return path_error("missing func_1FD370 chain");
    if(chain->f0C == -1 || chain->node == NULL)
        return 1;
    if(world == NULL || world->pools == NULL)
        return path_error("missing func_1FD370 actual game world");
    if(world->f31 != 0)
        return 1;
    node = chain->node;
    if(path_index(world->pools->nodes, PS2_PATH_NODE_COUNT, sizeof(*node), node) < 0)
        return path_error("foreign func_1FD370 counted node");
    node->f22 = (uint8_t)(node->f22 - 1u);
    if(node->f22 > 0 && node->f22 < 128)
        return 1;
    if(ps2_func_333660(world, chain->node) < 0)
        return -1;
    chain->node = NULL;
    chain->f0C = -1;
    return 1;
}

int ps2_func_1FCD90(ps2_path_world_view_t *world, ps2_path_chain_t *chain) {
    if(ps2_func_1FD370(world, chain) < 0)
        return -1;
    if(chain->child != NULL) {
        if(ps2_func_1FC610(world, chain->child) < 0)
            return -1;
        chain->child = NULL;
    }
    chain->f24 = chain->f25 = 0;
    chain->node = NULL;
    chain->f0C = -1;
    chain->f10 = 0;
    chain->f26 = 0;
    chain->f14 = 0.0f;
    chain->f18 = -1;
    chain->f1C = 0;
    chain->f27 = 10;
    chain->f20 = 0;
    return 1;
}

int ps2_func_1FC610(ps2_path_world_view_t *world, ps2_path_chain_t *chain) {
    int index;
    uint8_t mask;
    if(chain == NULL)
        return 1;
    if(world == NULL || world->pools == NULL ||
       (index = path_index(world->pools->chains, PS2_PATH_CHAIN_COUNT,
                           sizeof(*chain), chain)) < 0)
        return path_error("foreign/missing func_1FC610 pool chain");
    mask = (uint8_t)(1u << (index % 8));
    if((world->pools->chain_used[index / 8] & mask) == 0)
        return 1;
    world->pools->chain_used[index / 8] &= (uint8_t)~mask;
    return ps2_func_1FCD90(world, chain);
}
