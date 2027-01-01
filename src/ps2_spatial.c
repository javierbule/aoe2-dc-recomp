#include "ps2_spatial.h"
#include "ps2_object.h"
#include "ps2_math.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if UINTPTR_MAX == UINT32_MAX
_Static_assert(sizeof(ps2_obstruction_record_t) == 64, "obstruction record size mismatch");
_Static_assert(sizeof(ps2_obstruction_hit_t) == 16, "obstruction hit size mismatch");
#endif

static int spatial_error(const char *message) {
    fprintf(stderr, "ps2 spatial: %s\n", message);
    return -1;
}

static int terrain_map_storage(const ps2_terrain_map_view_t *self) {
    if(self == NULL || self->map == NULL || self->map->tiles == NULL ||
       self->map->width < 1 || self->map->width > 200 ||
       self->map->height < 1 || self->map->height > 200)
        return spatial_error("invalid original terrain map storage");
    return 1;
}

static int terrain_storage(const ps2_terrain_map_view_t *self) {
    if(terrain_map_storage(self) < 0)
        return -1;
    if(self->items == NULL ||
       self->item_count < (size_t)self->map->width * (size_t)self->map->height)
        return spatial_error("invalid original terrain sidecar storage");
    return 1;
}

int ps2_func_1CF350(const ps2_terrain_map_view_t *self, int32_t x, int32_t y) {
    int32_t index;
    uint8_t terrain;
    if(terrain_map_storage(self) < 0)
        return -1;
    x = (int16_t)x;
    y = (int16_t)y;
    index = y * self->map->width + x;
    if(y < 0 || y >= self->map->height || index < 0 ||
       index >= self->map->width * self->map->height)
        return spatial_error("func_1CF350 terrain access outside native backing");
    terrain = self->map->tiles[index].terrain;
    if(terrain >= 33)
        return 0;
    if(self->definitions == NULL || terrain >= self->definition_count)
        return spatial_error("func_1CF350 terrain outside definition table");
    if(self->definitions[terrain].enabled == 0 &&
       self->definitions[terrain].alternate < 0)
        return 0;
    return terrain;
}

int ps2_func_1D1CC0(ps2_terrain_map_view_t *self, ps2_scn_tile_t *tile) {
    ps2_terrain_overlay_node_t *node, *previous = NULL;
    uintptr_t base, address;
    size_t offset, index, visited = 0;
    uint8_t kind;
    if(terrain_storage(self) < 0)
        return -1;
    base = (uintptr_t)self->map->tiles;
    address = (uintptr_t)tile;
    offset = address - base;
    if(tile == NULL || address < base || offset % sizeof(*tile) != 0 ||
       offset / sizeof(*tile) >= (size_t)self->map->width * (size_t)self->map->height)
        return spatial_error("func_1D1CC0 tile outside original native map");
    index = offset / sizeof(*tile);
    if(self->items[index] == NULL)
        return 1;
    kind = tile->f04;
    if(kind >= PS2_TERRAIN_OVERLAY_KINDS)
        return spatial_error("func_1D1CC0 overlay kind outside original lists");
    node = self->heads[kind];
    while(node != NULL) {
        if(visited++ >= self->node_count[kind])
            return spatial_error("func_1D1CC0 overlay list exceeds its pool");
        if(node->item.tile == tile)
            break;
        previous = node;
        node = node->next;
    }
    if(node == NULL)
        return spatial_error("func_1D1CC0 overlay tile missing from active list");
    node->item.data = self->items[index];
    self->items[index] = NULL;
    if(previous == NULL)
        self->heads[kind] = node->next;
    else
        previous->next = node->next;
    if(self->tails[kind] == node)
        self->tails[kind] = previous;
    node->next = self->free_heads[kind];
    self->free_heads[kind] = node;
    return 1;
}

static int terrain_definition(const ps2_terrain_map_view_t *self, uint8_t terrain,
                               int32_t *resolved) {
    int32_t kind;
    if(self->definitions == NULL || terrain >= self->definition_count)
        return spatial_error("original tile terrain outside definition table");
    kind = self->definitions[terrain].alternate;
    if(kind == -1)
        kind = terrain;
    if(kind < 0 || (size_t)kind >= self->definition_count)
        return spatial_error("original terrain alternate outside definition table");
    *resolved = kind;
    return 1;
}

int ps2_func_1D00C0(ps2_terrain_map_view_t *self, int32_t x, int32_t y) {
    ps2_scn_tile_t *center;
    int32_t center_kind, priority;
    int higher = 0;
    size_t index;
    if(x < 0)
        return 1;
    if(self == NULL || self->map == NULL)
        return spatial_error("missing func_1D00C0 original terrain map");
    if(x >= self->map->width || y < 0 || y >= self->map->height)
        return 1;
    if(terrain_storage(self) < 0)
        return -1;
    index = (size_t)y * (size_t)self->map->width + (size_t)x;
    center = &self->map->tiles[index];
    if(terrain_definition(self, center->terrain, &center_kind) < 0)
        return -1;
    priority = self->definitions[center_kind].priority;
    if(self->items[index] != NULL && ps2_func_1D1CC0(self, center) < 0)
        return -1;
    for(int32_t row = y - 1; row <= y + 1; ++row) {
        for(int32_t column = x - 1; column <= x + 1; ++column) {
            ps2_scn_tile_t *neighbor;
            int32_t kind;
            size_t neighbor_index;
            if(row < 0 || column < 0 ||
               row >= self->map->height || column >= self->map->width)
                continue;
            neighbor_index = (size_t)row * (size_t)self->map->width + (size_t)column;
            neighbor = &self->map->tiles[neighbor_index];
            if(terrain_definition(self, neighbor->terrain, &kind) < 0)
                return -1;
            if(self->items[neighbor_index] != NULL && ps2_func_1D1CC0(self, center) < 0)
                return -1;
            if(kind != center_kind) {
                if(priority < self->definitions[kind].priority) {
                    higher = 1;
                    break;
                } else if(self->definitions[kind].priority < priority)
                    neighbor->f0B |= 1;
            }
        }
        if(higher)
            break;
    }
    center->f0B = (center->f0B & 0xFE) | higher;
    return 1;
}

uint32_t ps2_navigation_source_version = 1;
uint32_t ps2_navigation_part_version[PS2_NAVIGATION_PARTS][PS2_NAVIGATION_PARTS];

static int obstruction_rectangle(const ps2_obstruction_grid_t *self,
                                  int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                                  uint32_t bits) {
    if(self == NULL)
        return spatial_error("missing original obstruction grid");
    /* Empty columns still run the original row loop, which wraps forever here. */
    if(x0 > x1 && y1 == INT32_MAX)
        return spatial_error("original obstruction row loop would not terminate");
    if(x0 <= x1 && y0 <= y1) {
        if(self->width < 1 || self->width > 200 ||
           self->height < 1 || self->height > 200 || self->tiles == NULL ||
           self->tile_count < (size_t)self->width * (size_t)self->height)
            return spatial_error("invalid original obstruction grid storage");
        if(x0 < 0 || y0 < 0 || x1 >= self->width || y1 >= self->height)
            return spatial_error("original obstruction rectangle outside native grid");
        for(int32_t y = y0; y <= y1; ++y) {
            for(int32_t x = x0; x <= x1; ++x) {
                uint32_t *tile = &self->tiles[(size_t)y * (size_t)self->width + (size_t)x];
                const uint32_t word = (*tile & UINT32_C(0xFF)) | bits;
                if(((*tile ^ word) & UINT32_C(0x4000)) != 0)
                    ++ps2_navigation_part_version[y >> 4][x >> 4];
                *tile = word;
            }
        }
    }
    if(self->changed != NULL && self->changed(self->context, x0, y0, x1, y1) < 0)
        return spatial_error("original obstruction change callback failed");
    return 1;
}

/* Original byte table at 392070; bytes 32..255 are zero in the ELF. */
static const uint8_t obstruction_terrain_classes[32] = {
    4, 1, 2, 4, 2, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 1,
    4, 0, 4, 4, 4, 4, 1, 1, 4, 4, 2, 4, 4, 4, 4, 4
};

int ps2_func_1ED9B0(ps2_obstruction_grid_t *self, const ps2_scn_map_t *map) {
    if(self == NULL || map == NULL || map->tiles == NULL)
        return spatial_error("missing func_1ED9B0 original obstruction grid/map");
    if(self->width != map->width || self->height != map->height ||
       self->width < 0 || self->height < 0 ||
       (size_t)self->width * (size_t)self->height > self->tile_count ||
       self->tiles == NULL)
        return spatial_error("func_1ED9B0 obstruction grid does not match map");
    for(int32_t y = 0; y < self->height; ++y) {
        for(int32_t x = 0; x < self->width; ++x) {
            size_t index = (size_t)y * (size_t)self->width + (size_t)x;
            uint8_t terrain = map->tiles[index].terrain;
            uint32_t terrain_class = terrain < 32 ? obstruction_terrain_classes[terrain] : 0;
            self->tiles[index] = (self->tiles[index] & UINT32_C(0xFFFFFF00)) | terrain_class;
        }
    }
    return 1;
}

int ps2_func_1EE540(const float *costs, size_t cost_count) {
    const uint8_t *masks = obstruction_terrain_classes;
    int result = 0;
    if(costs == NULL || cost_count < 32)
        return spatial_error("missing func_1EE540 original terrain cost storage");
    for(unsigned i = 0; i < 32; ++i) {
        if(!(costs[i] <= 0.0f))
            result |= masks[i];
    }
    return result;
}

int ps2_func_1EE5A0(const ps2_obstruction_grid_t *self,
                    int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                    int32_t category, int32_t player) {
    uint32_t bits = (((uint32_t)category << 8) & UINT32_C(0x3F00)) |
        UINT32_C(0x4000) | ((uint32_t)player << 16);
    if(category == 5)
        bits |= UINT32_C(0x8000);
    return obstruction_rectangle(self, x0, y0, x1, y1, bits);
}

int ps2_func_1EE660(const ps2_obstruction_grid_t *self,
                    int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    return obstruction_rectangle(self, x0, y0, x1, y1, 0);
}

int ps2_func_1EE700(ps2_obstruction_grid_t *self,
                    ps2_obstruction_changed_t changed, void *context) {
    if(self == NULL)
        return spatial_error("missing func_1EE700 original obstruction grid");
    self->changed = changed;
    self->context = context;
    return 1;
}

int ps2_func_1EE850(ps2_obstruction_view_t *self, int32_t enabled,
                    const int32_t *ids, int32_t count) {
    if(self == NULL)
        return spatial_error("missing func_1EE850 original obstruction query state");
    if(ids == NULL || count <= 0)
        enabled = 0;
    self->query_enabled = (uint8_t)enabled;
    self->query_ids = enabled != 0 ? ids : NULL;
    self->query_id_count = enabled != 0 ? count : 0;
    return 1;
}

int ps2_func_1EE8C0(ps2_obstruction_view_t *self,
                    ps2_obstruction_hit_t *hits, int32_t *count, int32_t capacity) {
    if(self == NULL)
        return spatial_error("missing func_1EE8C0 original obstruction query state");
    self->query_hits = hits;
    self->query_hit_count = count;
    self->query_hit_capacity = capacity;
    return 1;
}

int ps2_func_1EE8F0(ps2_obstruction_view_t *self, int32_t mode, float radius) {
    if(self == NULL)
        return spatial_error("missing func_1EE8F0 original obstruction query state");
    self->query_radius_mode = (uint8_t)mode;
    self->query_radius = radius;
    return 1;
}

int ps2_func_1F0290(ps2_obstruction_view_t *self,
                    ps2_obstruction_record_t *record, const float point[2]) {
    if(self == NULL || self->query_hit_count == NULL)
        return spatial_error("missing func_1F0290 original hit counter");
    int32_t count = *self->query_hit_count;
    if(count >= self->query_hit_capacity)
        return 0;
    if(count < 0 || self->query_hits == NULL || record == NULL || point == NULL)
        return spatial_error("invalid func_1F0290 original hit storage/payload");
    ps2_obstruction_hit_t *hit = &self->query_hits[count];
    hit->record = record;
    hit->id = record->id;
    float x = point[0], y = point[1];
    hit->point[0] = x;
    hit->point[1] = y;
    *self->query_hit_count = count + 1;
    return 1;
}

static float obstruction_add(float a, float b) {
    volatile float result = a + b;
    return result;
}

static float obstruction_sub(float a, float b) {
    volatile float result = a - b;
    return result;
}

static float obstruction_mul(float a, float b) {
    volatile float result = a * b;
    return result;
}

int ps2_func_1EF400(float *x, float *y, float x0, float y0, float x1, float y1,
                    float x2, float y2, float x3, float y3) {
    float dx2, dy2, dx1, dy1, numerator, denominator;
    volatile float ratio;
    if(x == NULL || y == NULL)
        return spatial_error("missing func_1EF400 intersection outputs");
    dx2 = obstruction_sub(x3, x2);
    dy2 = obstruction_sub(y3, y2);
    dx1 = obstruction_sub(x1, x0);
    dy1 = obstruction_sub(y1, y0);
    numerator = obstruction_sub(obstruction_mul(obstruction_sub(y0, y2), dx2),
                                 obstruction_mul(obstruction_sub(x0, x2), dy2));
    denominator = obstruction_sub(obstruction_mul(dx1, dy2), obstruction_mul(dy1, dx2));
    ratio = numerator / denominator;
    *x = obstruction_add(x0, obstruction_mul(ratio, dx1));
    *y = obstruction_add(y0, obstruction_mul(ratio, dy1));
    return 1;
}

static int obstruction_append(int32_t *count, ps2_obstruction_record_t **records,
                                size_t slots, ps2_obstruction_record_t *record) {
    uint32_t next;
    if(count == NULL || *count < 0 || (size_t)*count >= slots || records == NULL)
        return spatial_error("original obstruction result outside native backing");
    records[*count] = record;
    next = (uint32_t)*count + 1u;
    memcpy(count, &next, sizeof(next));
    return 1;
}

int ps2_func_1EF450(ps2_obstruction_view_t *self, int32_t *count,
                    ps2_obstruction_record_t **records, int32_t capacity,
                    size_t record_slots, float x0, float y0, float x1, float y1) {
    if(self == NULL || count == NULL)
        return spatial_error("missing func_1EF450 original boundary view/count");
    for(unsigned edge = 0; edge < 4; ++edge) {
        float bx0, by0, bx1, by1, x, y;
        int32_t ix, iy;
        uint32_t id;
        ps2_obstruction_record_t *record;
        if(edge == 0 ? !(x0 < 0.0f) :
           edge == 1 ? !(y0 < 0.0f) :
           edge == 2 ? x1 <= self->query_extent[0] : y1 <= self->query_extent[1])
            continue;
        record = self->query_boundaries[edge];
        if(record == NULL)
            return spatial_error("missing func_1EF450 reserved boundary record");
        bx0 = edge == 2 ? self->query_extent[0] : 0.0f;
        by0 = edge == 3 ? self->query_extent[1] : 0.0f;
        bx1 = edge == 1 || edge == 3 ? self->query_extent[0] : bx0;
        by1 = edge == 0 || edge == 2 ? self->query_extent[1] : by0;
        if(ps2_func_1EF400(&x, &y, x0, y0, x1, y1, bx0, by0, bx1, by1) < 0)
            return -1;
        ix = ps2_func_123350(x);
        iy = ps2_func_123350(y);
        id = ((uint32_t)ix << 8) | (uint32_t)iy | UINT32_C(0xFCFF0000);
        record->active = 1;
        record->object = NULL;
        record->f05 = 0;
        record->f07 = 0xED;
        record->next = NULL;
        memcpy(&record->id, &id, sizeof(id));
        record->kind = 3;
        record->directions[0] = 0;
        record->directions[1] = 1;
        record->directions[2] = 2;
        record->directions[3] = 3;
        record->shape = 2;
        record->geometry[0] = (float)ix;
        record->geometry[1] = (float)iy;
        record->geometry[2] = obstruction_add(1.0f, record->geometry[0]);
        record->geometry[3] = obstruction_add(1.0f, record->geometry[1]);
        if(obstruction_append(count, records, record_slots, record) < 0)
            return -1;
        if(*count >= capacity)
            break;
    }
    return 1;
}

int ps2_func_1F0530(float ax, float ay, float bx, float by, float cx, float cy) {
    float dx = obstruction_sub(bx, ax), dy = obstruction_sub(by, ay);
    float px = obstruction_sub(cx, ax), py = obstruction_sub(cy, ay);
    float left = obstruction_mul(dx, py), right = obstruction_mul(dy, px);
    if(!(left <= right))
        return 1;
    if(left < right)
        return -1;
    if(obstruction_mul(dx, px) < 0.0f || obstruction_mul(dy, py) < 0.0f)
        return -1;
    return obstruction_add(obstruction_mul(dx, dx), obstruction_mul(dy, dy)) <
           obstruction_add(obstruction_mul(px, px), obstruction_mul(py, py)) ? 1 : 0;
}

int ps2_func_1F0330(ps2_obstruction_view_t *self, ps2_obstruction_record_t *record,
                    float x0, float y0, float x1, float y1) {
    const float *s;
    int first, second;
    if(self == NULL || self->query_geometry == NULL)
        return spatial_error("missing func_1F0330 shared query geometry");
    s = self->query_geometry->segment;
    first = ps2_func_1F0530(s[0], s[1], s[2], s[3], x0, y0);
    second = ps2_func_1F0530(s[0], s[1], s[2], s[3], x1, y1);
    if(first * second > 0)
        return 0;
    first = ps2_func_1F0530(x0, y0, x1, y1, s[0], s[1]);
    second = ps2_func_1F0530(x0, y0, x1, y1, s[2], s[3]);
    if(first * second > 0)
        return 0;
    if(self->query_collect) {
        float point[2];
        if(record == NULL)
            return spatial_error("missing func_1F0330 original record geometry");
        if(ps2_func_1EF400(&point[0], &point[1], s[0], s[1], s[2], s[3],
                           record->geometry[0], record->geometry[1],
                           record->geometry[2], record->geometry[3]) < 0 ||
           ps2_func_1F0290(self, record, point) < 0)
            return -1;
    }
    return 1;
}

static int obstruction_contains(float x, float y, float x0, float y0, float x1, float y1) {
    return !(x < x0) && x <= x1 && !(y < y0) && y <= y1;
}

static int obstruction_segment_rectangle(ps2_obstruction_view_t *self,
                                            ps2_obstruction_record_t *record,
                                            unsigned base, int sort_bounds, int first_only) {
    float x0, y0, x1, y1, low_x, low_y, high_x, high_y, radius;
    float edges[4][4];
    int hit = 0;
    const float *segment;
    if(self == NULL || self->query_geometry == NULL || record == NULL)
        return spatial_error("missing original rectangle query geometry/record");
    x0 = record->geometry[base];
    y0 = record->geometry[base + 1];
    x1 = record->geometry[base + 2];
    y1 = record->geometry[base + 3];
    low_x = sort_bounds && x0 < x1 ? x0 : x1;
    low_y = sort_bounds && y0 < y1 ? y0 : y1;
    high_x = sort_bounds && !(x0 <= x1) ? x0 : x1;
    high_y = sort_bounds && !(y0 <= y1) ? y0 : y1;
    if(!sort_bounds) {
        low_x = x0;
        low_y = y0;
    }
    radius = self->query_radius_mode ? self->query_radius : 0.0f;
    if(self->query_radius_mode) {
        x0 = obstruction_sub(x0, radius);
        y0 = obstruction_sub(y0, radius);
        x1 = obstruction_add(x1, radius);
        y1 = obstruction_add(y1, radius);
        low_x = obstruction_sub(low_x, radius);
        low_y = obstruction_sub(low_y, radius);
        high_x = obstruction_add(high_x, radius);
        high_y = obstruction_add(high_y, radius);
    }
    edges[0][0] = x0; edges[0][1] = y0; edges[0][2] = x1; edges[0][3] = y0;
    edges[1][0] = x1; edges[1][1] = y0; edges[1][2] = x1; edges[1][3] = y1;
    edges[2][0] = x1; edges[2][1] = y1; edges[2][2] = x0; edges[2][3] = y1;
    edges[3][0] = x0; edges[3][1] = y1; edges[3][2] = x0; edges[3][3] = y0;
    for(unsigned i = 0; i < 4; ++i) {
        int result = ps2_func_1F0330(self, record, edges[i][0], edges[i][1],
                                     edges[i][2], edges[i][3]);
        if(result < 0)
            return -1;
        if(result) {
            if(first_only)
                return 1;
            hit = 1;
        }
    }
    if(hit)
        return 1;
    segment = self->query_geometry->segment;
    return obstruction_contains(segment[0], segment[1], low_x, low_y, high_x, high_y) ||
           obstruction_contains(segment[2], segment[3], low_x, low_y, high_x, high_y);
}

int ps2_func_1F0620(ps2_obstruction_view_t *self, ps2_obstruction_record_t *record) {
    return obstruction_segment_rectangle(self, record, 0, 1, 0);
}

int ps2_func_1F0E00(ps2_obstruction_view_t *self, ps2_obstruction_record_t *record) {
    return obstruction_segment_rectangle(self, record, 4, 0, 0);
}

int ps2_func_1F0A10(ps2_obstruction_view_t *self, ps2_obstruction_record_t *record) {
    return obstruction_segment_rectangle(self, record, 0, 1, 1);
}

int ps2_func_1F1190(ps2_obstruction_view_t *self, ps2_obstruction_record_t *record) {
    return obstruction_segment_rectangle(self, record, 4, 0, 1);
}

/* DC: behind the records of a cell, the tiles that each one is on: x0, y0, x1
 * and y1 in the bytes from the lowest. Most are left out of a query without
 * going to their record. OBSTRUCTION_ANYWHERE leaves nothing out. */
#define OBSTRUCTION_ANYWHERE UINT32_C(0xFFFF0000)

static uint32_t *obstruction_tiles(const ps2_obstruction_cell_t *cell) {
    return (uint32_t *)(void *)(cell->records + cell->capacity);
}

static int obstruction_query_cell(ps2_obstruction_view_t *self, int32_t index,
                                    int32_t *count, ps2_obstruction_record_t **records,
                                    int32_t capacity, size_t slots,
                                    const int32_t *allow_ids, int32_t allow_count,
                                    int point_query, int first_only) {
    float bounds[4], radius;
    ps2_obstruction_cell_t *cell;
    if(self == NULL || self->query_geometry == NULL || (!first_only && count == NULL))
        return spatial_error("missing original cell query geometry/count");
    memcpy(bounds, self->query_geometry->bounds, sizeof(bounds));
    radius = self->query_radius_mode ? self->query_radius : 0.0f;
    if(!first_only && *count >= capacity)
        return 0;
    if(self->cells == NULL || index < 0 || index >= self->cell_count)
        return spatial_error("original query cell outside native backing");
    cell = &self->cells[index];
    /* Further than a sixteenth of a tile: what the exact comparison below
     * would leave out too, whichever way it rounds. */
    const float reach = radius + 0.0625f;
    const int sorted = bounds[0] <= bounds[2] && bounds[1] <= bounds[3];
    const int32_t near_x = sorted ? ps2_func_123350(bounds[0] - reach) : 0;
    const int32_t near_y = sorted ? ps2_func_123350(bounds[1] - reach) : 0;
    const int32_t far_x = sorted ? ps2_func_123350(bounds[2] + reach) : 255;
    const int32_t far_y = sorted ? ps2_func_123350(bounds[3] + reach) : 255;
    /* Only the lists made by obstruction_cell_append have them. */
    const uint32_t *tiles = self->storage != NULL && cell->records == self->storage[index] &&
        cell->records != NULL ? obstruction_tiles(cell) : NULL;
    for(int32_t i = 0; i < cell->count; ++i) {
        ps2_obstruction_record_t *record;
        unsigned direction;
        float low_x, low_y, high_x, high_y;
        int32_t j;
        if(cell->records == NULL || i >= cell->capacity)
            return spatial_error("original cell query outside record backing");
        const uint32_t on = tiles != NULL ? tiles[i] : OBSTRUCTION_ANYWHERE;
        if((int32_t)(on & 255u) > far_x || (int32_t)(on >> 8 & 255u) > far_y ||
           (int32_t)(on >> 16 & 255u) < near_x || (int32_t)(on >> 24) < near_y)
            continue;
        record = cell->records[i];
        if(record == NULL)
            return spatial_error("missing original dense obstruction record");
        if(!(record->active & 1))
            continue;
        if(self->query_filter_active && (record->active & 0x10)) {
            if(allow_count > 0 && allow_ids == NULL)
                return spatial_error("missing original obstruction allow-list");
            for(j = 0; j < allow_count; ++j) {
                if(record->id == allow_ids[j])
                    break;
            }
            if(j >= allow_count)
                continue;
        }
        direction = record->directions[0];
        if(direction > 4)
            return spatial_error("original query rectangle outside record geometry");
        high_x = obstruction_add(record->geometry[direction + 2], radius);
        low_x = obstruction_sub(record->geometry[direction], radius);
        high_y = obstruction_add(record->geometry[direction + 3], radius);
        low_y = obstruction_sub(record->geometry[direction + 1], radius);
        if(!(bounds[0] <= high_x) || bounds[2] < low_x ||
           !(bounds[1] <= high_y) || bounds[3] < low_y)
            continue;
        if(self->query_enabled) {
            int32_t length = self->query_id_count;
            if(length > 0 && self->query_ids == NULL)
                return spatial_error("missing original obstruction exclusion list");
            for(j = 0; j < length; ++j) {
                if(record->id == self->query_ids[j])
                    break;
            }
            if(j < length)
                continue;
        }
        if(self->query_player != -2 && record->object != NULL) {
            const ps2_object_t *object = record->object;
            int ignore;
            if(object->vtable == NULL || object->vtable->ignore_obstruction == NULL)
                return spatial_error("unbound original object vt+2C0 obstruction filter");
            ignore = object->vtable->ignore_obstruction(object, self->query_player);
            if(ignore < 0)
                return -1;
            if(ignore)
                continue;
        }
        if(!point_query) {
            int hit = 0;
            if(record->kind == 2 || record->kind == 3)
                hit = first_only ? ps2_func_1F0A10(self, record) : ps2_func_1F0620(self, record);
            else if(record->kind == 5)
                hit = first_only ? ps2_func_1F1190(self, record) : ps2_func_1F0E00(self, record);
            if(hit < 0)
                return -1;
            if(!hit)
                continue;
        }
        if(first_only)
            return 1;
        if(obstruction_append(count, records, slots, record) < 0)
            return -1;
        if(*count >= capacity)
            return 1;
    }
    return first_only ? 0 : 1;
}

int ps2_func_1F1520(ps2_obstruction_view_t *self, int32_t cell, int32_t *count,
                    ps2_obstruction_record_t **records, int32_t capacity,
                    size_t record_slots, const int32_t *allow_ids, int32_t allow_count) {
    return obstruction_query_cell(self, cell, count, records, capacity, record_slots,
                                   allow_ids, allow_count, 1, 0);
}

int ps2_func_1EFF50(ps2_obstruction_view_t *self, int32_t cell, int32_t *count,
                    ps2_obstruction_record_t **records, int32_t capacity,
                    size_t record_slots, const int32_t *allow_ids, int32_t allow_count) {
    return obstruction_query_cell(self, cell, count, records, capacity, record_slots,
                                   allow_ids, allow_count, 0, 0);
}

int ps2_func_1EEEA0(ps2_obstruction_view_t *self, int32_t cell,
                    const int32_t *allow_ids, int32_t allow_count) {
    return obstruction_query_cell(self, cell, NULL, NULL, 0, 0,
                                   allow_ids, allow_count, 0, 1);
}

int ps2_func_1EF180(ps2_obstruction_view_t *self, int32_t cell,
                    const int32_t *allow_ids, int32_t allow_count) {
    return obstruction_query_cell(self, cell, NULL, NULL, 0, 0,
                                   allow_ids, allow_count, 1, 1);
}

static int32_t obstruction_shift(int32_t value, int32_t shift) {
    uint32_t bits = (uint32_t)value, amount = (uint32_t)shift & 31u;
    int32_t result;
    if(amount)
        bits = (bits >> amount) | (value < 0 ? UINT32_MAX << (32u - amount) : 0u);
    memcpy(&result, &bits, sizeof(result));
    return result;
}

static int obstruction_query_index(const ps2_obstruction_view_t *self,
                                    int32_t level, int32_t x, int32_t y) {
    const ps2_obstruction_level_t *entry = &self->levels[level];
    uint32_t word = ((uint32_t)y << ((uint32_t)entry->grid_shift & 31u)) +
                    (uint32_t)x + (uint32_t)entry->first_cell;
    int32_t index;
    memcpy(&index, &word, sizeof(index));
    if(index < 0 || index >= self->cell_count || self->cells == NULL)
        return spatial_error("original hierarchical query outside cell backing");
    return index;
}

static int obstruction_query(ps2_obstruction_view_t *self, uint32_t flags, int32_t *count,
                    ps2_obstruction_record_t **records, int32_t capacity,
                    size_t record_slots, int32_t player,
                    const int32_t *allow_ids, int32_t allow_count,
                    float x0, float y0, float x1, float y1, int first_only) {
    ps2_obstruction_query_geometry_t *geometry;
    float bounds[4];
    int32_t low_x, low_y, high_x, high_y, level, initial, x, y;
    int32_t x_lookup, y_lookup;
    int point_query = (flags & 0x20) != 0;
    if(self == NULL || (!first_only && count == NULL))
        return spatial_error("missing original hierarchical query/count");
    self->query_player = player;
    self->query_collect = (flags & 0x10) != 0 && self->query_hits != NULL &&
                          self->query_hit_capacity > 0;
    self->query_filter_active = (flags & 0x40) != 0;
    if(!first_only)
        *count = 0;
    if(self->query_collect) {
        if(self->query_hit_count == NULL)
            return spatial_error("missing original detailed hit counter");
        *self->query_hit_count = 0;
    }
    geometry = self->query_geometry;
    if(geometry == NULL)
        return spatial_error("missing original shared query globals");
    geometry->segment[0] = x0;
    geometry->segment[1] = y0;
    geometry->segment[2] = point_query ? x0 : x1;
    geometry->segment[3] = point_query ? y0 : y1;
    geometry->bounds[0] = point_query ? x0 : (x0 < x1 ? x0 : x1);
    geometry->bounds[2] = point_query ? x0 : (x0 <= x1 ? x1 : x0);
    geometry->bounds[1] = point_query ? y0 : (y0 < y1 ? y0 : y1);
    geometry->bounds[3] = point_query ? y0 : (y0 <= y1 ? y1 : y0);
    memcpy(bounds, geometry->bounds, sizeof(bounds));
    if(self->query_radius_mode) {
        bounds[0] = obstruction_sub(bounds[0], self->query_radius);
        bounds[1] = obstruction_sub(bounds[1], self->query_radius);
        bounds[2] = obstruction_add(bounds[2], self->query_radius);
        bounds[3] = obstruction_add(bounds[3], self->query_radius);
    }
    low_x = ps2_func_123350(bounds[0]);
    low_y = ps2_func_123350(bounds[1]);
    high_x = ps2_func_123350(bounds[2]);
    high_y = ps2_func_123350(bounds[3]);
    if(first_only && (bounds[0] < 0.0f || bounds[1] < 0.0f))
        return 1;
    if(self->grid == NULL || self->grid->width < 1 || self->grid->width > 200 ||
       self->grid->height < 1 || self->grid->height > 200)
        return spatial_error("missing func_1EF900 original map bounds");
    if(bounds[0] < 0.0f || bounds[1] < 0.0f ||
       !(bounds[2] <= (float)self->grid->width) ||
       !(bounds[3] <= (float)self->grid->height)) {
        if(first_only)
            return 1;
        if(ps2_func_1EF450(self, count, records, capacity, record_slots,
                           bounds[0], bounds[1], bounds[2], bounds[3]) < 0)
            return -1;
        if(*count >= capacity)
            return 1;
    }
    if(low_x < 0)
        low_x = 0;
    if(low_y < 0)
        low_y = 0;
    if(high_x > self->grid->width)
        high_x = self->grid->width;
    if(high_y > self->grid->height)
        high_y = self->grid->height;
    x_lookup = obstruction_shift((int32_t)((uint32_t)low_x ^ (uint32_t)high_x), 3);
    y_lookup = obstruction_shift((int32_t)((uint32_t)low_y ^ (uint32_t)high_y), 3);
    if(x_lookup < 0 || x_lookup >= 32 || y_lookup < 0 || y_lookup >= 32 ||
       self->level_count < 1 || self->level_count > 8)
        return spatial_error("invalid func_1EF900 original hierarchy lookup");
    initial = self->lookup[x_lookup] < self->lookup[y_lookup] ?
              self->lookup[x_lookup] : self->lookup[y_lookup];
    if(initial < 0 || initial >= self->level_count)
        return spatial_error("invalid func_1EF900 original start level");
    x = obstruction_shift(low_x, self->levels[initial].tile_shift);
    y = obstruction_shift(low_y, self->levels[initial].tile_shift);
    for(level = initial; level >= 0; --level) {
        int index = obstruction_query_index(self, level, x, y);
        if(index < 0)
            return -1;
        if(self->cells[index].count != 0) {
            int result = obstruction_query_cell(self, index, count, records, capacity,
                                                 record_slots, allow_ids, allow_count,
                                                 point_query, first_only);
            if(result < 0)
                return -1;
            if(first_only ? result != 0 : *count >= capacity)
                return 1;
        }
        x = obstruction_shift(x, 1);
        y = obstruction_shift(y, 1);
    }
    for(level = initial + 1; level < self->level_count; ++level) {
        int32_t shift = self->levels[level].tile_shift;
        int32_t first_x = obstruction_shift(low_x, shift);
        int32_t first_y = obstruction_shift(low_y, shift);
        int32_t last_x = obstruction_shift(high_x, shift);
        int32_t last_y = obstruction_shift(high_y, shift);
        for(y = first_y; y <= last_y; ++y) {
            for(x = first_x; x <= last_x; ++x) {
                int index = obstruction_query_index(self, level, x, y);
                if(index < 0)
                    return -1;
                if(self->cells[index].count != 0) {
                    int result = obstruction_query_cell(self, index, count, records, capacity,
                                                         record_slots, allow_ids, allow_count,
                                                         point_query, first_only);
                    if(result < 0)
                        return -1;
                    if(first_only ? result != 0 : *count >= capacity)
                        return 1;
                }
            }
        }
    }
    return 0;
}

int ps2_func_1EF900(ps2_obstruction_view_t *self, uint32_t flags, int32_t *count,
                    ps2_obstruction_record_t **records, int32_t capacity,
                    size_t record_slots, int32_t player,
                    const int32_t *allow_ids, int32_t allow_count,
                    float x0, float y0, float x1, float y1) {
    return obstruction_query(self, flags, count, records, capacity, record_slots,
                               player, allow_ids, allow_count, x0, y0, x1, y1, 0);
}

int ps2_func_1EE910(ps2_obstruction_view_t *self, uint32_t flags, int32_t player,
                    const int32_t *allow_ids, int32_t allow_count,
                    float x0, float y0, float x1, float y1) {
    return obstruction_query(self, flags, NULL, NULL, 0, 0, player, allow_ids, allow_count,
                               x0, y0, x1, y1, 1);
}

static int obstruction_add_chunk(ps2_obstruction_pool_t *self, int32_t count) {
    int32_t slot = self->block_count;
    ps2_obstruction_record_t *block;
    if(slot < 0 || slot >= PS2_OBSTRUCTION_BLOCK_SLOTS || count < 1 ||
       self->total < 0 || count > PS2_OBSTRUCTION_RECORD_CAPACITY - self->total ||
       self->available < 0 || self->available > self->total)
        return spatial_error("no obstruction records left");
    block = ps2_memory_calloc((size_t)count, sizeof(*block));
    if(block == NULL)
        return spatial_error("original obstruction record storage allocation failed");
    self->block_count = slot + 1;
    self->block_sizes[slot] = count;
    self->blocks[slot] = block;
    self->total += count;
    self->available += count;
    if(self->current_block == -1) {
        self->current_block = slot;
        self->offset = 0;
    }
    return 1;
}

ps2_obstruction_pool_t *ps2_obstruction_pool_create(int32_t initial, int32_t grow) {
    ps2_obstruction_pool_t *self;
    if(initial < 1 || initial > PS2_OBSTRUCTION_RECORD_CAPACITY ||
       grow < 1 || grow > PS2_OBSTRUCTION_RECORD_CAPACITY) {
        spatial_error("invalid original obstruction pool dimensions");
        return NULL;
    }
    self = calloc(1, sizeof(*self));
    if(self == NULL) {
        spatial_error("original obstruction pool allocation failed");
        return NULL;
    }
    self->current_block = self->offset = -1;
    self->grow_count = grow;
    if(obstruction_add_chunk(self, initial) < 0) {
        ps2_obstruction_pool_release(self);
        return NULL;
    }
    self->records = self->blocks[0];
    return self;
}

static int obstruction_record_belongs(const ps2_obstruction_pool_t *self,
                                       const ps2_obstruction_record_t *record) {
    uintptr_t address = (uintptr_t)record;
    for(int32_t i = 0; i < self->block_count; ++i) {
        uintptr_t base = (uintptr_t)self->blocks[i];
        if(address >= base &&
           address - base < (size_t)self->block_sizes[i] * sizeof(*record))
            return (address - base) % sizeof(*record) == 0;
    }
    return 0;
}

ps2_obstruction_record_t *ps2_func_1F2320(ps2_obstruction_pool_t *self) {
    ps2_obstruction_record_t *record;
    if(self == NULL || self->records == NULL || self->available < 0 ||
       self->available > self->total) {
        spatial_error("invalid func_1F2320 obstruction pool");
        return NULL;
    }
    if(self->available == 0 && obstruction_add_chunk(self, self->grow_count) < 0)
        return NULL;
    if(self->free_head != NULL) {
        record = self->free_head;
        if(!obstruction_record_belongs(self, record)) {
            spatial_error("func_1F2320 obstruction free link outside pool");
            return NULL;
        }
        self->free_head = record->next;
        --self->available;
        return record;
    }
    if(self->current_block < 0 || self->current_block >= self->block_count ||
       self->current_block >= PS2_OBSTRUCTION_BLOCK_SLOTS || self->offset < 0 ||
       self->offset >= self->block_sizes[self->current_block]) {
        spatial_error("invalid func_1F2320 obstruction cursor/block");
        return NULL;
    }
    record = &self->blocks[self->current_block][self->offset];
    --self->available;
    if(++self->offset == self->block_sizes[self->current_block]) {
        ++self->current_block;
        self->offset = 0;
        if(self->current_block == self->block_count)
            self->current_block = -1;
    }
    return record;
}

int ps2_func_1F24A0(ps2_obstruction_pool_t *self, ps2_obstruction_record_t *record) {
    if(self == NULL || self->records == NULL ||
       !obstruction_record_belongs(self, record) || self->available < 0 ||
       self->available >= self->total)
        return spatial_error("invalid func_1F24A0 obstruction record/count");
    record->next = self->free_head;
    self->free_head = record;
    ++self->available;
    return 1;
}

void ps2_obstruction_pool_release(ps2_obstruction_pool_t *self) {
    if(self == NULL)
        return;
    for(int32_t i = 0; i < self->block_count; ++i)
        free(self->blocks[i]);
    free(self);
}

ps2_obstruction_view_t *ps2_obstruction_view_create(ps2_obstruction_grid_t *grid,
                                                   ps2_obstruction_pool_t *pool) {
    ps2_obstruction_view_t *self;
    int32_t maximum, power = 4096, width = 1, remaining;
    if(grid == NULL || grid->width < 1 || grid->width > 200 ||
       grid->height < 1 || grid->height > 200 || grid->tiles == NULL ||
       grid->tile_count < (size_t)grid->width * (size_t)grid->height ||
       pool == NULL || pool->records == NULL) {
        spatial_error("invalid original obstruction hierarchy grid/pool");
        return NULL;
    }
    maximum = grid->width > grid->height ? grid->width : grid->height;
    if(maximum < 4) {
        spatial_error("original obstruction map has no hierarchy level");
        return NULL;
    }
    while(power > maximum * 2)
        power >>= 1;
    self = calloc(1, sizeof(*self));
    if(self == NULL) {
        spatial_error("original obstruction hierarchy view allocation failed");
        return NULL;
    }
    self->grid = grid;
    self->pool = pool;
    self->query_extent[0] = (float)grid->width;
    self->query_extent[1] = (float)grid->height;
    self->span = power;
    for(remaining = power; remaining >= 8; remaining >>= 1) {
        self->cell_count += width;
        width <<= 2;
        ++self->level_count;
    }
    self->cells = calloc(PS2_OBSTRUCTION_CELL_COUNT, sizeof(*self->cells));
    self->storage = calloc(PS2_OBSTRUCTION_CELL_COUNT, sizeof(*self->storage));
    if(self->cells == NULL || self->storage == NULL) {
        spatial_error("original obstruction hierarchy storage allocation failed");
        ps2_obstruction_view_release(self);
        return NULL;
    }
    for(int32_t i = 0, first = 0, count = 1; i < 8; ++i) {
        ps2_obstruction_level_t *level = &self->levels[i];
        level->grid_shift = level->tile_shift = level->first_cell = -1;
        if(i < self->level_count) {
            level->grid_shift = i;
            level->tile_shift = self->level_count + 2 - i;
            level->span = power >> i;
            level->first_cell = first;
            level->cells = &self->cells[first];
            first += count;
            count <<= 2;
        }
    }
    for(int32_t i = 0; i < 32; ++i) {
        int32_t level = self->level_count - 1;
        for(int32_t bits = i; bits > 0; bits >>= 1)
            --level;
        self->lookup[i] = level < 0 ? -1 : level;
    }
    return self;
}

void ps2_obstruction_view_release(ps2_obstruction_view_t *self) {
    if(self == NULL)
        return;
    if(self->storage != NULL)
        for(int32_t i = 0; i < PS2_OBSTRUCTION_CELL_COUNT; ++i)
            free(self->storage[i]);
    free(self->cells);
    free(self->storage);
    free(self);
}

static int obstruction_cell_index(const ps2_obstruction_view_t *self,
                                    int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    int32_t level, other, index;
    const ps2_obstruction_level_t *entry;
    if(x0 < 0 || y0 < 0 || x1 < 0 || y1 < 0 ||
       x0 >= self->span || y0 >= self->span ||
       x1 >= self->span || y1 >= self->span)
        return spatial_error("original obstruction geometry outside hierarchy");
    level = self->lookup[((uint32_t)x0 ^ (uint32_t)x1) >> 3];
    other = self->lookup[((uint32_t)y0 ^ (uint32_t)y1) >> 3];
    if(other < level)
        level = other;
    if(level < 0 || level >= self->level_count)
        return spatial_error("invalid original obstruction hierarchy level");
    entry = &self->levels[level];
    index = (x0 >> entry->tile_shift) +
        ((y0 >> entry->tile_shift) << entry->grid_shift) + entry->first_cell;
    if(index < 0 || index >= self->cell_count)
        return spatial_error("original obstruction cell outside hierarchy");
    return index;
}

static int obstruction_detach(ps2_obstruction_view_t *self,
                                ps2_obstruction_record_t *record, int32_t index, int32_t slot) {
    ps2_obstruction_cell_t *cell;
    if(index < 0 || index >= self->cell_count)
        return spatial_error("original obstruction prior cell outside hierarchy");
    cell = &self->cells[index];
    if(cell->records != self->storage[index] ||
       cell->count < 0 || cell->count > cell->capacity ||
       slot < 0 || slot >= cell->count || cell->records[slot] != record)
        return spatial_error("invalid original obstruction prior cell membership");
    if(slot + 1 < cell->count) {
        ps2_obstruction_record_t *last = cell->records[cell->count - 1];
        if(!obstruction_record_belongs(self->pool, last))
            return spatial_error("invalid original obstruction swapped record");
        cell->records[slot] = last;
        obstruction_tiles(cell)[slot] = obstruction_tiles(cell)[cell->count - 1];
        last->slot = slot;
    }
    --cell->count;
    return 1;
}

static int obstruction_cell_append(ps2_obstruction_view_t *self,
                                ps2_obstruction_record_t *record, int32_t index, int32_t *slot) {
    ps2_obstruction_cell_t *cell = &self->cells[index];
    if(cell->count < 0 || cell->capacity < 0 || cell->count > cell->capacity ||
       cell->capacity > PS2_OBSTRUCTION_RECORD_CAPACITY * 2)
        return spatial_error("original obstruction append outside cell backing");
    if(cell->records != self->storage[index])
        return spatial_error("invalid original obstruction cell backing pointer");
    if(cell->count >= cell->capacity) {
        int32_t capacity = cell->capacity > 0 ? cell->capacity * 2 : PS2_OBSTRUCTION_CELL_CHUNK;
        ps2_obstruction_record_t **records =
            ps2_memory_calloc((size_t)capacity, sizeof(*records) + sizeof(uint32_t));
        if(records == NULL)
            return spatial_error("obstruction cell list allocation failed");
        if(cell->count > 0) {
            memcpy(records, cell->records, (size_t)cell->count * sizeof(*records));
            memcpy(records + capacity, obstruction_tiles(cell),
                   (size_t)cell->count * sizeof(uint32_t));
        }
        free(self->storage[index]);
        self->storage[index] = cell->records = records;
        cell->capacity = capacity;
    }
    *slot = cell->count++;
    cell->records[*slot] = record;
    obstruction_tiles(cell)[*slot] = OBSTRUCTION_ANYWHERE;
    return 1;
}

static int obstruction_tile_word(const ps2_obstruction_view_t *self,
                                   int32_t x, int32_t y, uint32_t **word) {
    const ps2_obstruction_grid_t *grid;
    size_t index;
    if(self == NULL || self->grid == NULL)
        return spatial_error("missing original temporary obstruction grid");
    grid = self->grid;
    if(grid->width < 1 || grid->width > 200 || grid->height < 1 || grid->height > 200 ||
       x < 0 || y < 0 || x >= grid->width || y >= grid->height)
        return spatial_error("temporary obstruction tile outside native grid");
    index = (size_t)y * (size_t)grid->width + (size_t)x;
    if(grid->tiles == NULL || index >= grid->tile_count)
        return spatial_error("missing original temporary obstruction tile backing");
    *word = &grid->tiles[index];
    return 1;
}

int ps2_func_1EE130(ps2_obstruction_view_t *self, int32_t x, int32_t y) {
    ps2_obstruction_record_t *record;
    uint32_t *word, id;
    int32_t index, slot;
    if(obstruction_tile_word(self, x, y, &word) < 0)
        return -1;
    *word ^= UINT32_C(0x80);
    record = ps2_func_1F2320(self->pool);
    if(record == NULL)
        return -1;
    self->temporary_count = self->temporary_count == INT32_MAX
        ? INT32_MIN : self->temporary_count + 1;
    record->active = 1;
    record->object = NULL;
    record->f05 = record->f07 = 0;
    record->next = self->temporary_head;
    id = UINT32_C(0xFC000000) | ((uint32_t)x << 8) | (uint32_t)y;
    memcpy(&record->id, &id, sizeof(id));
    record->kind = 3;
    for(int i = 0; i < 4; ++i)
        record->directions[i] = (uint8_t)i;
    record->shape = 2;
    record->geometry[0] = (float)x;
    record->geometry[1] = (float)y;
    record->geometry[2] = 1.0f + (float)x;
    record->geometry[3] = 1.0f + (float)y;
    if(self->cells == NULL || self->storage == NULL)
        return spatial_error("missing original temporary obstruction hierarchy");
    index = obstruction_cell_index(self, x, y, x, y);
    if(index < 0 || obstruction_cell_append(self, record, index, &slot) < 0)
        return -1;
    record->cell = index;
    record->slot = slot;
    self->temporary_head = record;
    return 1;
}

int ps2_func_1EE350(ps2_obstruction_view_t *self, int32_t flags,
                    float x0, float y0, float x1, float y1) {
    float left = x0 < x1 ? x0 : x1, top = y0 < y1 ? y0 : y1;
    float right = x0 <= x1 ? x1 : x0, bottom = y0 <= y1 ? y1 : y0;
    int32_t first_x, first_y, last_x, last_y;
    uint32_t mask = ((uint32_t)flags & 255u) | UINT32_C(0x80);
    if(self == NULL || self->grid == NULL ||
       self->grid->width < 1 || self->grid->width > 200 ||
       self->grid->height < 1 || self->grid->height > 200)
        return spatial_error("invalid original temporary obstruction map extent");
    if(self->query_radius_mode != 0) {
        left = left - self->query_radius;
        top = top - self->query_radius;
        right = right + self->query_radius;
        bottom = bottom + self->query_radius;
    }
    first_x = ps2_func_123350(left);
    if(first_x < 0)
        first_x = 0;
    last_x = ps2_func_123350(right);
    if(last_x >= self->grid->width)
        last_x = self->grid->width - 1;
    first_y = ps2_func_123350(top);
    if(first_y < 0)
        first_y = 0;
    last_y = ps2_func_123350(bottom);
    if(last_y >= self->grid->height)
        last_y = self->grid->height - 1;
    for(int32_t y = first_y; y <= last_y; ++y) {
        for(int32_t x = first_x; x <= last_x; ++x) {
            uint32_t *word;
            if(obstruction_tile_word(self, x, y, &word) < 0)
                return -1;
            if((*word & mask) == 0 && ps2_func_1EE130(self, x, y) < 0)
                return -1;
        }
    }
    return 1;
}

int ps2_func_1EE070(ps2_obstruction_view_t *self) {
    ps2_obstruction_record_t *record;
    if(self == NULL)
        return spatial_error("missing func_1EE070 temporary obstruction manager");
    record = self->temporary_head;
    while(record != NULL) {
        ps2_obstruction_record_t *next;
        uint32_t *word, id;
        if(!obstruction_record_belongs(self->pool, record))
            return spatial_error("invalid original temporary obstruction chain record");
        id = (uint32_t)record->id;
        if(obstruction_tile_word(self, (int32_t)((id >> 8) & 255u),
                                  (int32_t)(id & 255u), &word) < 0)
            return -1;
        *word ^= UINT32_C(0x80);
        next = record->next;
        if(ps2_func_1EE780(self, record) < 0)
            return -1;
        self->temporary_count = self->temporary_count == INT32_MIN
            ? INT32_MAX : self->temporary_count - 1;
        record = next;
    }
    self->temporary_head = NULL;
    return 1;
}

static void obstruction_tile_bounds(const ps2_object_t *object,
                                       const ps2_object_master_t *master, int32_t bounds[4]) {
    bounds[0] = ps2_func_123350(object->x - master->size_x);
    bounds[1] = ps2_func_123350(object->y - master->size_y);
    bounds[2] = ps2_func_123350(object->x + master->size_x);
    bounds[3] = ps2_func_123350(object->y + master->size_y);
    /* SDK returns signed limits; the original addiu -1 wraps. */
    for(int i = 2; i < 4; ++i)
        bounds[i] = bounds[i] == INT32_MIN ? INT32_MAX : bounds[i] - 1;
}

void ps2_obstruction_tile_bounds(const ps2_object_t *object, int32_t bounds[4]) {
    obstruction_tile_bounds(object, object->master, bounds);
}

int ps2_func_1EDA80(ps2_obstruction_view_t *self, ps2_object_t *object) {
    const ps2_object_master_t *master;
    ps2_obstruction_record_t *record;
    int32_t kind, category, previous_cell = -1, slot = -1, index;
    int32_t x0, y0, x1, y1;
    float left, top, right, bottom;
    if(object == NULL || object->master == NULL)
        return spatial_error("missing func_1EDA80 object/master");
    master = object->master;
    record = object->obstruction;
    kind = master->obstruction_kind;
    category = master->obstruction_category;
    if(kind == 0 || category == 0)
        return 0;
    if(self == NULL || self->grid == NULL || self->pool == NULL || self->pool->records == NULL ||
       self->cells == NULL || self->storage == NULL)
        return spatial_error("missing func_1EDA80 original hierarchy");
    if(kind < 3) {
        int32_t bounds[4];
        obstruction_tile_bounds(object, master, bounds);
        if(object->owner == NULL)
            return spatial_error("missing original obstruction grid owner");
        if(ps2_func_1EE5A0(self->grid, bounds[0], bounds[1], bounds[2], bounds[3],
                           category, object->owner->number) < 0)
            return -1;
        if(kind == 1)
            return 1;
    }
    if(record == NULL) {
        record = ps2_func_1F2320(self->pool);
        if(record == NULL)
            return -1;
        object->obstruction = record;
        record->active = 1;
        record->object = object;
        record->f05 = record->f07 = record->kind = 0;
        record->next = NULL;
        record->id = object->id;
    } else {
        if(!obstruction_record_belongs(self->pool, record))
            return spatial_error("func_1EDA80 record outside original pool");
        previous_cell = record->cell;
        slot = record->slot;
    }
    master = object->master;
    if(master == NULL)
        return spatial_error("func_1EDA80 callback removed original master");
    left = object->x - master->size_x;
    top = object->y - master->size_y;
    right = object->x + master->size_x;
    bottom = object->y + master->size_y;
    x0 = ps2_func_123350(left);
    y0 = ps2_func_123350(top);
    x1 = ps2_func_123350(right - 1.0e-6f); /* original word 0x358637BD */
    y1 = ps2_func_123350(bottom - 1.0e-6f);
    index = obstruction_cell_index(self, x0, y0, x1, y1);
    if(index < 0)
        return -1;
    if(index != previous_cell) {
        if(previous_cell >= 0 && obstruction_detach(self, record, previous_cell, slot) < 0)
            return -1;
        if(obstruction_cell_append(self, record, index, &slot) < 0)
            return -1;
    }
    if(record->kind != kind) {
        if(kind == 2 || kind == 3) {
            for(int i = 0; i < 4; ++i)
                record->directions[i] = (uint8_t)i;
        } else if(kind == 5) {
            for(int i = 0; i < 4; ++i)
                record->directions[i] = (uint8_t)(i + 4);
        }
    }
    record->kind = (uint8_t)kind;
    record->cell = index;
    record->slot = slot;
    obstruction_tiles(&self->cells[index])[slot] =
        ((kind == 2 || kind == 3) && record->directions[0] == 0) ||
        (kind == 5 && record->directions[0] == 4)
            ? (uint32_t)x0 | (uint32_t)y0 << 8 | (uint32_t)x1 << 16 | (uint32_t)y1 << 24
            : OBSTRUCTION_ANYWHERE;
    if(kind == 2 || kind == 3) {
        record->shape = kind == 2 ? 3 : 2;
        record->geometry[0] = left;
        record->geometry[1] = top;
        record->geometry[2] = right;
        record->geometry[3] = bottom;
        return 1;
    }
    if(kind == 5) {
        record->shape = 2;
        record->geometry[0] = object->x;
        record->geometry[1] = object->y;
        record->geometry[2] = master->size_x;
        record->geometry[3] = master->size_x * master->size_x;
        record->geometry[4] = left;
        record->geometry[5] = top;
        record->geometry[6] = right;
        record->geometry[7] = bottom;
        return 1;
    }
    return 0;
}

int ps2_func_1EE780(ps2_obstruction_view_t *self, ps2_obstruction_record_t *record) {
    if(record == NULL)
        return 1;
    if(self == NULL || self->pool == NULL || self->pool->records == NULL ||
       self->cells == NULL || self->storage == NULL ||
       !obstruction_record_belongs(self->pool, record))
        return spatial_error("invalid func_1EE780 original hierarchy/record");
    if(obstruction_detach(self, record, record->cell, record->slot) < 0)
        return -1;
    if(record->f07 == 0xED)
        self->special_count = self->special_count == INT32_MIN ? INT32_MAX : self->special_count - 1;
    return ps2_func_1F24A0(self->pool, record);
}

int ps2_func_1EE720(ps2_obstruction_view_t *self, ps2_object_t *object) {
    ps2_obstruction_record_t *record;
    if(object == NULL)
        return spatial_error("invalid func_1EE720 object");
    record = object->f54;
    while(record != NULL) {
        ps2_obstruction_record_t *next;
        if(self == NULL || self->pool == NULL || self->pool->records == NULL ||
           !obstruction_record_belongs(self->pool, record))
            return spatial_error("invalid func_1EE720 original chain record");
        next = record->next;
        if(ps2_func_1EE780(self, record) < 0)
            return -1;
        record = next;
    }
    object->f54 = NULL;
    return 1;
}

int ps2_func_1EDF20(ps2_obstruction_view_t *self, ps2_object_t *object) {
    int32_t kind;
    if(object == NULL || object->master == NULL)
        return spatial_error("missing func_1EDF20 object/master");
    kind = object->master->obstruction_kind;
    if(kind == 0)
        return 0;
    if(kind < 3) {
        int32_t bounds[4];
        if(self == NULL || self->grid == NULL)
            return spatial_error("missing func_1EDF20 original grid");
        obstruction_tile_bounds(object, object->master, bounds);
        if(ps2_func_1EE660(self->grid, bounds[0], bounds[1], bounds[2], bounds[3]) < 0)
            return -1;
        if(kind == 1)
            return 1;
    }
    if(object->obstruction == NULL)
        return 0;
    if(ps2_func_1EE780(self, object->obstruction) < 0)
        return -1;
    object->obstruction = NULL;
    return 1;
}

static int grow_arrays(ps2_spatial_pool_t *pool, int32_t capacity) {
    struct ps2_object ***blocks;
    int32_t *sizes;
    if(capacity < pool->capacity)
        return 1;
    if(capacity <= 0 || (size_t)capacity > SIZE_MAX / sizeof(*blocks))
        return spatial_error("invalid func_1D07D0 capacity");
    blocks = calloc((size_t)capacity, sizeof(*blocks));
    sizes = calloc((size_t)capacity, sizeof(*sizes));
    if(blocks == NULL || sizes == NULL) {
        free(blocks);
        free(sizes);
        return spatial_error("func_1D07D0 allocation failed");
    }
    if(pool->blocks != NULL) {
        memcpy(blocks, pool->blocks, (size_t)pool->block_count * sizeof(*blocks));
        memcpy(sizes, pool->block_sizes, (size_t)pool->block_count * sizeof(*sizes));
    }
    free(pool->blocks);
    free(pool->block_sizes);
    pool->blocks = blocks;
    pool->block_sizes = sizes;
    pool->capacity = capacity;
    return 1;
}

static int add_chunk(ps2_spatial_pool_t *pool, int32_t count) {
    struct ps2_object **block;
    int32_t slot = pool->block_count;
    if(count <= 0 || pool->width <= 0 || count > INT32_MAX - pool->total ||
       count > INT32_MAX - pool->available || pool->capacity > INT32_MAX - 4 ||
       (size_t)count > SIZE_MAX / sizeof(*block) / (size_t)pool->width)
        return spatial_error("invalid func_1D08E0 chunk dimensions");
    if(slot == pool->capacity && grow_arrays(pool, slot + 4) < 0)
        return -1;
    block = malloc((size_t)count * (size_t)pool->width * sizeof(*block));
    if(block == NULL)
        return spatial_error("func_1D08E0 allocation failed");
    pool->block_count = slot + 1;
    pool->block_sizes[slot] = count;
    pool->blocks[slot] = block;
    ++pool->f3C;
    pool->total += count;
    pool->available += count;
    if(pool->current_block == -1) {
        pool->current_block = slot;
        pool->offset = 0;
    }
    return 1;
}

static int buffer_belongs(const ps2_spatial_pool_t *pool, struct ps2_object **buffer) {
    uintptr_t address = (uintptr_t)buffer;
    size_t stride = (size_t)pool->width * sizeof(*buffer);
    for(int32_t i = 0; i < pool->block_count; ++i) {
        uintptr_t base = (uintptr_t)pool->blocks[i];
        size_t bytes = (size_t)pool->block_sizes[i] * stride;
        if(address >= base && address - base < bytes && (address - base) % stride == 0)
            return 1;
    }
    return 0;
}

struct ps2_object **ps2_func_1D0DC0(ps2_map_objects_t *self, int32_t bucket) {
    ps2_spatial_pool_t *pool;
    struct ps2_object **buffer;
    if(self == NULL || bucket < 0 || bucket >= 4) {
        spatial_error("invalid func_1D0DC0 pool/bucket");
        return NULL;
    }
    pool = &self->pools[bucket];
    if(pool->available == 0 && add_chunk(pool, pool->grow_count) < 0)
        return NULL;
    if(pool->free_head != NULL) {
        buffer = pool->free_head;
        if(!buffer_belongs(pool, buffer)) {
            spatial_error("func_1D0DC0 free buffer outside pool");
            return NULL;
        }
        memcpy(&pool->free_head, buffer, sizeof(pool->free_head));
        --pool->available;
        return buffer;
    }
    if(pool->current_block < 0 || pool->current_block >= pool->block_count ||
       pool->offset < 0 || pool->offset >= pool->block_sizes[pool->current_block]) {
        spatial_error("invalid func_1D0DC0 block cursor");
        return NULL;
    }
    buffer = pool->blocks[pool->current_block] + (size_t)pool->offset * (size_t)pool->width;
    --pool->available;
    ++pool->offset;
    if(pool->offset == pool->block_sizes[pool->current_block]) {
        ++pool->current_block;
        pool->offset = 0;
        if(pool->current_block == pool->block_count)
            pool->current_block = -1;
    }
    return buffer;
}

int ps2_func_1D0EC0(ps2_map_objects_t *self, int32_t bucket, struct ps2_object **buffer) {
    ps2_spatial_pool_t *pool;
    if(self == NULL || bucket < 0 || bucket >= 4 || buffer == NULL)
        return spatial_error("invalid func_1D0EC0 pool/bucket/buffer");
    pool = &self->pools[bucket];
    if(!buffer_belongs(pool, buffer) || pool->available >= pool->total)
        return spatial_error("invalid func_1D0EC0 buffer membership/count");
    memcpy(buffer, &pool->free_head, sizeof(pool->free_head));
    pool->free_head = buffer;
    ++pool->available;
    return 1;
}

ps2_map_objects_t *ps2_map_objects_create(ps2_scn_map_t *map) {
    static const int32_t widths[4] = {2, 4, 12, 250};
    ps2_map_objects_t *self;
    int32_t area, bucket = 0;
    if(map == NULL || map->tiles == NULL || map->width < 1 || map->width > 200 ||
       map->height < 1 || map->height > 200 || map->width * map->height < 32) {
        spatial_error("invalid func_1D0430 map/zero-size initial chunks");
        return NULL;
    }
    area = map->width * map->height;
    for(int32_t i = 0; i < area; ++i) {
        if(map->tiles[i].f0D != 0) {
            spatial_error("func_1D0430 native map already occupied");
            return NULL;
        }
    }
    self = calloc(1, sizeof(*self));
    if(self == NULL) {
        spatial_error("func_1D0430 native view allocation failed");
        return NULL;
    }
    self->map = map;
    self->items = calloc((size_t)area, sizeof(*self->items));
    if(self->items == NULL) {
        spatial_error("func_1D0430 native tile sidecar allocation failed");
        ps2_map_objects_release(self);
        return NULL;
    }
    for(int i = 0; i <= 250; ++i) {
        if(widths[bucket] < i)
            ++bucket;
        self->bucket[i] = (uint8_t)bucket;
    }
    for(int32_t i = 0; i < 4; ++i) {
        ps2_spatial_pool_t *pool = &self->pools[i];
        pool->index = i;
        pool->capacity = 8;
        pool->current_block = pool->offset = -1;
        pool->width = widths[i];
        pool->grow_count = i == 0 ? area >> 3 : i == 1 ? area >> 5 : i == 2 ? 32 : 16;
        if(grow_arrays(pool, 8) < 0 || add_chunk(pool, pool->grow_count) < 0) {
            ps2_map_objects_release(self);
            return NULL;
        }
    }
    return self;
}

void ps2_map_objects_release(ps2_map_objects_t *self) {
    if(self == NULL)
        return;
    for(int i = 0; i < 4; ++i) {
        ps2_spatial_pool_t *pool = &self->pools[i];
        for(int32_t j = 0; j < pool->block_count; ++j)
            free(pool->blocks[j]);
        free(pool->blocks);
        free(pool->block_sizes);
    }
    if(self->items != NULL) {
        for(int32_t i = 0; i < self->map->width * self->map->height; ++i)
            self->map->tiles[i].f0D = 0;
    }
    free(self->items);
    free(self);
}

static int tile_index(const ps2_map_objects_t *self, int32_t x, int32_t y) {
    if(self == NULL || self->map == NULL || self->items == NULL ||
       x < 0 || y < 0 || x >= self->map->width || y >= self->map->height)
        return spatial_error("invalid spatial tile/view");
    return y * self->map->width + x;
}

int ps2_func_1D0CB0(ps2_map_objects_t *self, int32_t x, int32_t y, struct ps2_object *object) {
    int index = tile_index(self, x, y);
    unsigned count, bucket;
    struct ps2_object **buffer;
    if(index < 0)
        return -1;
    count = self->map->tiles[index].f0D;
    if(count > 250)
        return spatial_error("invalid func_1D0CB0 tile count");
    if(count == 250)
        return 0;
    bucket = self->bucket[count];
    if(count == 0 || bucket != self->bucket[count + 1]) {
        buffer = ps2_func_1D0DC0(self, count == 0 ? 0 : (int32_t)bucket + 1);
        if(buffer == NULL)
            return -1;
        if(count != 0) {
            memcpy(buffer, self->items[index], count * sizeof(*buffer));
            if(ps2_func_1D0EC0(self, (int32_t)bucket, self->items[index]) < 0)
                return -1;
        }
        self->items[index] = buffer;
    }
    self->items[index][count] = object;
    self->map->tiles[index].f0D = (uint8_t)(count + 1);
    return 1;
}

int ps2_func_1D0B40(ps2_map_objects_t *self, int32_t x, int32_t y, struct ps2_object *object) {
    int index = tile_index(self, x, y);
    unsigned count, bucket;
    struct ps2_object **items, **buffer;
    if(index < 0)
        return -1;
    count = self->map->tiles[index].f0D;
    if(count > 250)
        return spatial_error("invalid func_1D0B40 tile count");
    bucket = self->bucket[count];
    items = self->items[index];
    for(unsigned i = 0; i < count; ++i) {
        if(items[i] != object)
            continue;
        --count;
        if(i < count)
            items[i] = items[count];
        if(count == 0) {
            if(ps2_func_1D0EC0(self, (int32_t)bucket, items) < 0)
                return -1;
        } else if(self->bucket[count] != self->bucket[count + 1]) {
            buffer = ps2_func_1D0DC0(self, (int32_t)bucket - 1);
            if(buffer == NULL)
                return -1;
            memcpy(buffer, items, count * sizeof(*buffer));
            if(ps2_func_1D0EC0(self, (int32_t)bucket, items) < 0)
                return -1;
            self->items[index] = buffer;
        }
        self->map->tiles[index].f0D = (uint8_t)count;
        return 1;
    }
    return 0;
}

int ps2_func_1D09C0(ps2_map_objects_t *self, int32_t x, int32_t y, int32_t index,
                    const struct ps2_object_destruction_view *destruction) {
    int tile;
    unsigned count, bucket;
    ps2_scn_tile_t *entry;
    struct ps2_object **items, **buffer, *object;
    if(self == NULL || self->map == NULL || self->map->tiles == NULL)
        return spatial_error("missing func_1D09C0 original map tiles");
    tile = tile_index(self, x, y);
    if(tile < 0)
        return -1;
    entry = &self->map->tiles[tile];
    count = entry->f0D;
    if(count > 250)
        return spatial_error("invalid func_1D09C0 tile count");
    bucket = self->bucket[count];
    items = self->items[tile];
    if(count == 0 || index >= (int32_t)count)
        return 0;
    if(index < 0)
        return spatial_error("negative func_1D09C0 original array index");
    if(bucket >= 4 || self->pools[bucket].width < (int32_t)count ||
       items == NULL || !buffer_belongs(&self->pools[bucket], items))
        return spatial_error("invalid func_1D09C0 original tile buffer");
    entry->f0F = 1;
    object = items[index];
    if(object != NULL) {
        if(object->vtable == NULL || object->vtable->delete_object == NULL)
            return spatial_error("func_1D09C0 vt+08 not ported");
        if(object->vtable->delete_object(object, destruction, 1) < 0)
            return -1;
    }
    --count;
    entry->f0F = 0;
    if((unsigned)index < count)
        items[index] = items[count];
    if(count == 0) {
        if(ps2_func_1D0EC0(self, (int32_t)bucket, items) < 0)
            return -1;
    } else if(self->bucket[count] != self->bucket[count + 1]) {
        buffer = ps2_func_1D0DC0(self, (int32_t)bucket - 1);
        if(buffer == NULL)
            return -1;
        memcpy(buffer, items, count * sizeof(*buffer));
        if(ps2_func_1D0EC0(self, (int32_t)bucket, items) < 0)
            return -1;
        self->items[tile] = buffer;
    }
    entry->f0D = (uint8_t)count;
    return 1;
}

int ps2_func_1D1100(const ps2_map_objects_t *self, int32_t x, int32_t y,
                    int32_t unit_class, struct ps2_object **result) {
    int index;
    unsigned count;
    if(result == NULL)
        return spatial_error("missing func_1D1100 output");
    *result = NULL;
    index = tile_index(self, x, y);
    if(index < 0)
        return -1;
    if(self->map->tiles == NULL)
        return spatial_error("missing func_1D1100 tiles");
    count = self->map->tiles[index].f0D;
    if(count > 250 || (count != 0 && self->items[index] == NULL))
        return spatial_error("invalid func_1D1100 tile array");
    for(unsigned i = 0; i < count; ++i) {
        struct ps2_object *object = self->items[index][i];
        if(object == NULL || object->master == NULL)
            return spatial_error("missing func_1D1100 object/master");
        if(object->master->unit_class == unit_class) {
            *result = object;
            return 1;
        }
    }
    return 0;
}

int ps2_func_1D0F00(const ps2_map_objects_t *self, int32_t x, int32_t y,
                    int32_t master_id, int32_t filter_state, uint32_t state,
                    struct ps2_object *reference, const ps2_object_region_view_t *regions,
                    float target_x, float target_y, struct ps2_object **result) {
    struct ps2_object *nearest = NULL;
    float best = -1.0f;
    int32_t region = -1;
    int index;
    unsigned count;
    if(result == NULL)
        return spatial_error("missing func_1D0F00 output");
    *result = NULL;
    if(!(target_x <= -1.0f) && !(target_y <= -1.0f) && reference != NULL) {
        int32_t rx = ps2_func_123350(target_x), ry = ps2_func_123350(target_y);
        region = ps2_func_269E50(reference, regions, rx, ry);
        if(region < 0)
            return -1;
        region = (uint8_t)region;
    }
    index = tile_index(self, x, y);
    if(index < 0)
        return -1;
    if(self->map->tiles == NULL)
        return spatial_error("missing func_1D0F00 tiles");
    count = self->map->tiles[index].f0D;
    if(count > 250 || (count != 0 && self->items[index] == NULL))
        return spatial_error("invalid func_1D0F00 tile array");
    for(unsigned i = 0; i < count; ++i) {
        struct ps2_object *object = self->items[index][i];
        float dx, dy, distance;
        if(object == NULL || object->master == NULL)
            return spatial_error("missing func_1D0F00 object/master");
        if(object->master->id != master_id ||
           (filter_state != 0 && object->state != (uint8_t)state))
            continue;
        if(target_x == -1.0f || target_y == -1.0f) {
            *result = object;
            return 1;
        }
        if(region >= 0) {
            int32_t rx = ps2_func_123350(object->x), ry = ps2_func_123350(object->y);
            int actual = ps2_func_269E50(reference, regions, rx, ry);
            if(actual < 0)
                return -1;
            if(region != (uint8_t)actual)
                continue;
        }
        dx = target_x - object->x;
        dy = target_y - object->y;
        {
            volatile float squared_x = dx * dx, squared_y = dy * dy;
            distance = squared_x + squared_y;
        }
        if(best == -1.0f || !(best <= distance)) {
            best = distance;
            nearest = object;
        }
    }
    *result = nearest;
    return nearest != NULL;
}

int ps2_func_334F00(const float *stored, int32_t stored_count,
                    const float *query, int32_t query_count) {
    if(stored_count != query_count)
        return 0;
    if(stored_count <= 0)
        return 1;
    if(stored == NULL || query == NULL)
        return spatial_error("missing func_334F00 terrain costs");
    for(int32_t i = 0; i < stored_count; ++i) {
        if((query[i] <= 0.0f) != (stored[i] <= 0.0f))
            return 0;
    }
    return 1;
}

int ps2_func_1D81C0(ps2_spatial_work_pool_t *self,
                    uint32_t element_size, uint32_t chunk_count, uint32_t clear) {
    if(self == NULL)
        return spatial_error("missing func_1D81C0 pool");
    self->element_size = element_size;
    self->chunk_count = chunk_count;
    self->clear = (uint8_t)clear;
    return 1;
}

void *ps2_func_1D81E0(ps2_spatial_work_pool_t *self) {
    void *record;
    if(self == NULL || self->available > self->capacity ||
       (self->capacity != 0 && self->items == NULL)) {
        spatial_error("invalid func_1D81E0 pool");
        return NULL;
    }
    if(self->available == 0) {
        ps2_spatial_work_chunk_t *chunk, **link;
        size_t bytes;
        if(self->element_size == 0 || self->chunk_count == 0 ||
           self->chunk_count > UINT32_MAX / 4u / self->element_size) {
            spatial_error("invalid func_1D81E0 chunk size");
            return NULL;
        }
        bytes = (size_t)self->element_size * self->chunk_count * 4u;
        if(self->chunk_count >= self->capacity) {
            uint32_t capacity;
            void **items;
            if(self->chunk_count > (UINT32_MAX - self->capacity) / 2u) {
                spatial_error("func_1D81E0 pointer capacity overflow");
                return NULL;
            }
            capacity = self->capacity + self->chunk_count * 2u;
            if(capacity > UINT32_MAX / sizeof(*items)) {
                spatial_error("func_1D81E0 pointer allocation overflow");
                return NULL;
            }
            items = malloc((size_t)capacity * sizeof(*items));
            if(items == NULL) {
                spatial_error("cannot allocate func_1D81E0 pointer stack");
                return NULL;
            }
            /* The original copies available entries; this path has zero. */
            free(self->items);
            self->items = items;
            self->capacity = capacity;
        }
        chunk = malloc(sizeof(*chunk));
        if(chunk == NULL) {
            spatial_error("cannot allocate func_1D81E0 chunk descriptor");
            return NULL;
        }
        chunk->data = malloc(bytes);
        if(chunk->data == NULL) {
            free(chunk);
            spatial_error("cannot allocate func_1D81E0 chunk payload");
            return NULL;
        }
        chunk->next = NULL;
        for(link = &self->chunks; *link != NULL; link = &(*link)->next) {}
        *link = chunk;
        for(uint32_t i = 0; i < self->chunk_count; ++i)
            self->items[self->available++] = chunk->data + (size_t)i * self->element_size;
    }
    record = self->items[--self->available];
    if(record == NULL) {
        spatial_error("missing func_1D81E0 free record");
        return NULL;
    }
    if(self->clear != 0)
        memset(record, 0, self->element_size);
    return record;
}

int ps2_func_1D8340(ps2_spatial_work_pool_t *self, void *record) {
    uintptr_t address = (uintptr_t)record;
    if(self == NULL || self->items == NULL || self->element_size == 0 ||
       self->available >= self->capacity || record == NULL)
        return spatial_error("invalid func_1D8340 pool/return");
    for(ps2_spatial_work_chunk_t *chunk = self->chunks; chunk != NULL; chunk = chunk->next) {
        uintptr_t base = (uintptr_t)chunk->data;
        uint64_t bytes = (uint64_t)self->element_size * self->chunk_count;
        if(address >= base && (uint64_t)(address - base) < bytes &&
           (address - base) % self->element_size == 0) {
            self->items[self->available++] = record;
            return 1;
        }
    }
    return spatial_error("foreign func_1D8340 record");
}

static void work_chunks_release(ps2_spatial_work_chunk_t *chunk) {
    if(chunk == NULL)
        return;
    free(chunk->data);
    work_chunks_release(chunk->next);
    free(chunk);
}

int ps2_func_1D8160(ps2_spatial_work_pool_t *self, uint32_t mode) {
    if(self == NULL)
        return 1;
    free(self->items);
    work_chunks_release(self->chunks);
    if((mode & UINT32_C(0xFFFF)) != 0 && (mode & UINT32_C(0x8000)) == 0)
        free(self);
    return 1;
}

int ps2_func_333F40(ps2_spatial_work_pool_t *pool,
                    ps2_region_work_node_t **head, ps2_region_work_node_t **tail,
                    int32_t x, int32_t y) {
    ps2_region_work_node_t *node;
    if(pool == NULL || pool->element_size < sizeof(*node) ||
       head == NULL || tail == NULL)
        return spatial_error("invalid func_333F40 queue/pool");
    node = ps2_func_1D81E0(pool);
    if(node == NULL)
        return -1;
    if(*tail != NULL)
        (*tail)->next = node;
    node->x = x;
    node->y = y;
    *tail = node;
    if(*head == NULL)
        *head = *tail;
    return 1;
}

int ps2_func_333EC0(ps2_spatial_work_pool_t *pool,
                    ps2_region_work_node_t **head, ps2_region_work_node_t **tail,
                    int32_t *x, int32_t *y) {
    ps2_region_work_node_t *node;
    if(head == NULL)
        return spatial_error("missing func_333EC0 head");
    node = *head;
    if(node == NULL)
        return 0;
    if(tail == NULL || x == NULL || y == NULL)
        return spatial_error("missing func_333EC0 outputs");
    *x = node->x;
    *y = node->y;
    *head = node->next;
    if(ps2_func_1D8340(pool, node) < 0)
        return -1;
    if(*head == NULL)
        *tail = NULL;
    return 1;
}

static int region_tiles_valid(const ps2_region_tiles_t *self) {
    if(self == NULL || self->map == NULL || self->tiles == NULL ||
       self->map->width < 1 || self->map->width > 200 ||
       self->map->height < 1 || self->map->height > 200 ||
       self->tile_count < (size_t)self->map->width * (size_t)self->map->height)
        return spatial_error("invalid original regional map/label storage");
    return 1;
}

static int region_tile_index(const ps2_region_tiles_t *self,
                               int32_t x, int32_t y, size_t *index) {
    if(x < 0 || y < 0 || y >= self->map->height)
        return spatial_error("original regional walk outside native rows");
    *index = (size_t)y * (size_t)self->map->width + (size_t)x;
    if(*index >= self->tile_count)
        return spatial_error("original regional walk outside native label backing");
    return 1;
}

static int region_classification(const ps2_region_tiles_t *self, size_t index) {
    uint8_t terrain;
    if(self->map->tiles == NULL ||
       index >= (size_t)self->map->width * (size_t)self->map->height)
        return spatial_error("original regional walk outside native terrain backing");
    terrain = self->map->tiles[index].terrain;
    if(self->costs == NULL || self->cost_count <= terrain)
        return spatial_error("missing original regional terrain cost");
    return !(self->costs[terrain] <= 0.0f);
}

static int region_visit(ps2_region_tiles_t *self,
                          ps2_region_work_node_t **head, ps2_region_work_node_t **tail,
                          int32_t x, int32_t y, uint8_t classification, uint8_t label) {
    size_t index;
    int actual;
    if(region_tile_index(self, x, y, &index) < 0)
        return -1;
    if(self->tiles[index] != UINT8_MAX)
        return 1;
    actual = region_classification(self, index);
    if(actual < 0)
        return -1;
    if(actual != classification)
        return 1;
    self->tiles[index] = label;
    if(self->pool == NULL || self->pool->clear == 0)
        return spatial_error("original regional flood requires a clearing work pool");
    return ps2_func_333F40(self->pool, head, tail, x, y);
}

int ps2_func_334B30(ps2_region_tiles_t *self, int32_t x, int32_t y,
                    uint32_t classification, uint32_t label) {
    ps2_region_work_node_t *head = NULL, *tail = NULL;
    int32_t width, height;
    int result;
    if(region_tiles_valid(self) < 0)
        return -1;
    if((uint8_t)label == UINT8_MAX)
        return spatial_error("original regional flood label is the unvisited marker");
    width = self->map->width;
    height = self->map->height;
    do {
        if(x > 0 && region_visit(self, &head, &tail, x - 1, y,
                                 (uint8_t)classification, (uint8_t)label) < 0)
            return -1;
        if(y > 0 && region_visit(self, &head, &tail, x, y - 1,
                                 (uint8_t)classification, (uint8_t)label) < 0)
            return -1;
        if(x < width - 1 && region_visit(self, &head, &tail, x + 1, y,
                                         (uint8_t)classification, (uint8_t)label) < 0)
            return -1;
        if(y < height - 1 && region_visit(self, &head, &tail, x, y + 1,
                                          (uint8_t)classification, (uint8_t)label) < 0)
            return -1;
        result = ps2_func_333EC0(self->pool, &head, &tail, &x, &y);
    } while(result > 0);
    return result < 0 ? -1 : 1;
}

int ps2_func_334520(ps2_region_tiles_t *self) {
    int32_t width, height, count = 0;
    if(region_tiles_valid(self) < 0)
        return -1;
    if(self->flags == NULL)
        return spatial_error("missing original regional flags");
    width = self->map->width;
    height = self->map->height;
    memset(self->flags, UINT8_MAX, 255);
    for(int32_t y = 0; y < width; ++y) {
        for(int32_t x = 0; x < height; ++x) {
            size_t index;
            if(region_tile_index(self, x, y, &index) < 0)
                return -1;
            self->tiles[index] = UINT8_MAX;
        }
    }
    for(int32_t y = 0; y < width; ++y) {
        for(int32_t x = 0; x < height; ++x) {
            size_t index;
            int classification;
            if(region_tile_index(self, x, y, &index) < 0)
                return -1;
            if(self->tiles[index] != UINT8_MAX)
                continue;
            if(count >= 255)
                count = 0;
            classification = region_classification(self, index);
            if(classification < 0)
                return -1;
            self->tiles[index] = (uint8_t)count;
            if(ps2_func_334B30(self, x, y, (uint32_t)classification, (uint32_t)count) < 0)
                return -1;
            ++count;
        }
    }
    self->region_count = count;
    return 1;
}

int ps2_func_334710(const ps2_region_graph_t *self, uint32_t first, uint32_t second) {
    uint32_t index;
    if(self == NULL || self->count == NULL)
        return spatial_error("missing original regional graph/count");
    first = (uint8_t)first;
    second = (uint8_t)second;
    if(*self->count < (int32_t)first || *self->count < (int32_t)second)
        return 0;
    index = (uint32_t)*self->count * first + second;
    if(self->adjacent == NULL || index >= self->adjacent_size)
        return spatial_error("original adjacency query outside native backing");
    return self->adjacent[index];
}

int ps2_func_334A30(ps2_region_graph_t *self, uint32_t first, uint32_t second) {
    if(self == NULL || self->count == NULL)
        return spatial_error("missing original regional bridge graph/count");
    first = (uint8_t)first;
    second = (uint8_t)second;
    if(*self->count < (int32_t)first || *self->count < (int32_t)second)
        return 1;
    for(int32_t i = 0; i < *self->count; ++i) {
        int adjacent = ps2_func_334710(self, first, (uint32_t)i);
        uint32_t index;
        if(adjacent < 0)
            return -1;
        if(adjacent == 0)
            continue;
        adjacent = ps2_func_334710(self, second, (uint32_t)i);
        if(adjacent < 0)
            return -1;
        if(adjacent == 0)
            continue;
        index = (uint32_t)*self->count * first + second;
        if(self->bridges == NULL || index >= self->bridges_size)
            return spatial_error("original bridge assignment outside native backing");
        self->bridges[index] = (uint8_t)i;
        break;
    }
    return 1;
}

int ps2_func_334990(const ps2_region_tiles_t *tiles, const ps2_region_graph_t *graph,
                    uint32_t region, int32_t x, int32_t y) {
    size_t tile;
    uint32_t index;
    if(tiles == NULL || tiles->map == NULL)
        return spatial_error("missing original adjacency map");
    if(x < 0 || y < 0 || x >= tiles->map->width || y >= tiles->map->width)
        return 1;
    if(graph == NULL || graph->count == NULL)
        return spatial_error("missing original adjacency graph/count");
    region = (uint8_t)region;
    if(*graph->count < (int32_t)region)
        return 1;
    if(region_tiles_valid(tiles) < 0 || region_tile_index(tiles, x, y, &tile) < 0)
        return -1;
    index = (uint32_t)*graph->count * region + tiles->tiles[tile];
    if(graph->adjacent == NULL || index >= graph->adjacent_size)
        return spatial_error("original adjacency mark outside native backing");
    graph->adjacent[index] = 1;
    return 1;
}

int ps2_func_334770(ps2_region_tiles_t *tiles, ps2_region_graph_t *graph,
                    uint8_t *storage, size_t storage_size) {
    if(tiles == NULL || graph == NULL || storage == NULL ||
       storage_size < PS2_REGION_GRAPH_BYTES ||
       tiles->flags != storage + PS2_REGION_MATRIX_BYTES * 2 ||
       graph->count != &tiles->region_count)
        return spatial_error("invalid original shared regional graph/flags storage");
    memset(storage, 0, PS2_REGION_MATRIX_BYTES);
    graph->adjacent = storage;
    graph->adjacent_size = PS2_REGION_GRAPH_BYTES;
    memset(storage + PS2_REGION_MATRIX_BYTES, UINT8_MAX, PS2_REGION_MATRIX_BYTES);
    graph->bridges = storage + PS2_REGION_MATRIX_BYTES;
    graph->bridges_size = PS2_REGION_GRAPH_BYTES - PS2_REGION_MATRIX_BYTES;
    if(region_tiles_valid(tiles) < 0)
        return -1;
    for(int32_t y = 0; y < tiles->map->height; ++y) {
        for(int32_t x = 0; x < tiles->map->width; ++x) {
            size_t index;
            uint8_t region;
            if(region_tile_index(tiles, x, y, &index) < 0)
                return -1;
            region = tiles->tiles[index];
            for(int32_t dy = -1; dy <= 1; ++dy) {
                for(int32_t dx = -1; dx <= 1; ++dx) {
                    if(ps2_func_334990(tiles, graph, region, x + dx, y + dy) < 0)
                        return -1;
                }
            }
        }
    }
    for(int32_t first = 0; first < *graph->count; ++first) {
        for(int32_t second = 0; second < *graph->count; ++second) {
            int adjacent = ps2_func_334710(graph, (uint32_t)first, (uint32_t)second);
            if(adjacent < 0)
                return -1;
            if(adjacent == 0 &&
               ps2_func_334A30(graph, (uint32_t)first, (uint32_t)second) < 0)
                return -1;
        }
    }
    return 1;
}

void ps2_region_state_release(ps2_region_state_t *self) {
    free(self);
}

static int region_generation_inputs(const ps2_scn_map_t *map,
                                      const float *costs, int32_t cost_count) {
    if(map == NULL || map->width < 1 || map->width > 200 ||
       map->height < 1 || map->height > 200 || map->tiles == NULL ||
       costs == NULL || cost_count < 1 || cost_count > 32) {
        return spatial_error("invalid original regional generation map/costs");
    }
    return 1;
}

static int region_state_generate(ps2_region_state_t *self, const ps2_scn_map_t *map,
                                   const float *costs, int32_t cost_count) {
    ps2_spatial_work_pool_t *pool;
    int result;
    self->tiles.map = map;
    self->tiles.tiles = self->labels;
    self->tiles.tile_count = sizeof(self->labels);
    self->tiles.costs = self->costs;
    self->tiles.cost_count = cost_count;
    self->tiles.flags = self->graph_storage + PS2_REGION_MATRIX_BYTES * 2;
    self->graph.count = &self->tiles.region_count;
    memset(self->labels, UINT8_MAX, sizeof(self->labels));
    memset(self->tiles.flags, UINT8_MAX, 255);
    memcpy(self->costs, costs, (size_t)cost_count * sizeof(*costs));
    pool = malloc(sizeof(*pool));
    if(pool == NULL)
        return spatial_error("cannot allocate original regional generation pool");
    pool->chunks = NULL;
    pool->element_size = pool->chunk_count = pool->available = pool->capacity = 0;
    pool->items = NULL;
    pool->clear = 0;
    self->tiles.pool = pool;
    result = ps2_func_1D81C0(pool, sizeof(ps2_region_work_node_t), 256, 1);
    if(result >= 0)
        result = ps2_func_334520(&self->tiles);
    if(result >= 0)
        result = ps2_func_334770(&self->tiles, &self->graph,
                                 self->graph_storage, sizeof(self->graph_storage));
    ps2_func_1D8160(pool, 1);
    self->tiles.pool = NULL;
    return result;
}

ps2_region_state_t *ps2_region_state_create(const ps2_scn_map_t *map,
                                            const float *costs, int32_t cost_count) {
    ps2_region_state_t *self;
    if(region_generation_inputs(map, costs, cost_count) < 0)
        return NULL;
    self = calloc(1, sizeof(*self));
    if(self == NULL) {
        spatial_error("cannot allocate native regional record");
        return NULL;
    }
    if(region_state_generate(self, map, costs, cost_count) < 0) {
        ps2_region_state_release(self);
        return NULL;
    }
    return self;
}

ps2_region_bank_t *ps2_region_bank_create(void) {
    ps2_region_bank_t *self = calloc(1, sizeof(*self));
    if(self == NULL)
        spatial_error("cannot allocate original shared regional bank");
    return self;
}

void ps2_region_bank_release(ps2_region_bank_t *self) {
    free(self);
}

ps2_region_state_t *ps2_func_3357B0(ps2_region_cache_t *self,
                                    const float *costs, int32_t cost_count, int16_t *index) {
    ps2_region_state_t *record;
    uint16_t bits;
    if(self == NULL || self->bank == NULL || index == NULL ||
       self->count < 0 || self->count > PS2_REGION_CACHE_SLOTS ||
       (self->count > 0 && self->items == NULL)) {
        spatial_error("invalid original regional cache/index");
        return NULL;
    }
    if(((uintptr_t)index >= (uintptr_t)self &&
        (uintptr_t)index - (uintptr_t)self < sizeof(*self)) ||
       ((uintptr_t)index >= (uintptr_t)self->bank &&
        (uintptr_t)index - (uintptr_t)self->bank < sizeof(*self->bank))) {
        spatial_error("native regional index aliases cache/bank storage");
        return NULL;
    }
    for(int32_t i = 0; i < self->count; ++i) {
        int compatible;
        record = self->items[i];
        if(record == NULL) {
            spatial_error("missing original cached regional record");
            return NULL;
        }
        compatible = ps2_func_334F00(record->tiles.costs, record->tiles.cost_count,
                                     costs, cost_count);
        if(compatible < 0)
            return NULL;
        if(compatible != 0) {
            bits = (uint16_t)i;
            memcpy(index, &bits, sizeof(bits));
            return self->items[i];
        }
    }
    if(self->items == NULL) {
        memset(self->slots, 0, sizeof(self->slots));
        self->items = self->slots;
    }
    if(self->count == PS2_REGION_CACHE_SLOTS) {
        spatial_error("original regional cache exceeds its16 shared slots");
        return NULL;
    }
    record = &self->bank->slots[self->count];
    memset(record, 0, sizeof(*record));
    if(region_generation_inputs(self->map, costs, cost_count) < 0 ||
       region_state_generate(record, self->map, costs, cost_count) < 0)
        return NULL;
    self->items[self->count] = record;
    ++self->count;
    bits = (uint16_t)(self->count - 1);
    memcpy(index, &bits, sizeof(bits));
    return self->items[self->count - 1];
}

ps2_region_state_t *ps2_func_335920(const ps2_region_cache_t *self, int32_t index) {
    if(self == NULL) {
        spatial_error("missing original regional cache");
        return NULL;
    }
    if(index < 0 || index >= self->count)
        return NULL;
    if(self->items == NULL || self->count > PS2_REGION_CACHE_SLOTS) {
        spatial_error("invalid original regional cache table/count");
        return NULL;
    }
    return self->items[index];
}

int ps2_func_335960(ps2_region_cache_t *self) {
    if(self == NULL)
        return spatial_error("missing original regional cache to clear");
    if(self->items == NULL || self->count <= 0)
        return 1;
    if(self->bank == NULL || self->count > PS2_REGION_CACHE_SLOTS)
        return spatial_error("invalid original shared regional cache to clear");
    for(int32_t i = 0; i < self->count; ++i)
        memset(&self->bank->slots[i], 0, sizeof(self->bank->slots[i]));
    memset(self->slots, 0, sizeof(self->slots));
    self->items = NULL;
    self->count = 0;
    return 1;
}

int ps2_func_334FC0(const ps2_region_tiles_t *self, int32_t x, int32_t y) {
    int64_t index;
    if(region_tiles_valid(self) < 0)
        return -1;
    if(y < 0 || y >= self->map->height)
        return spatial_error("original regional lookup outside native rows");
    index = (int64_t)y * self->map->width + x;
    if(index < 0 || (uint64_t)index >= self->tile_count)
        return spatial_error("original regional lookup outside native label backing");
    return self->tiles[(size_t)index];
}
