#include "ps2_visibility.h"
#include "ps2_math.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

_Static_assert(sizeof(ps2_explored_tile_t) == 8, "exploration coordinate pair size mismatch");

static int visibility_error(const char *message) {
    fprintf(stderr, "ps2 visibility: %s\n", message);
    return -1;
}

static void increment_word(int32_t *value) {
    uint32_t word = (uint32_t)*value + 1u;
    memcpy(value, &word, sizeof(word));
}

static uint32_t read_word(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
        ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int32_t read_signed_word(const uint8_t *p) {
    uint32_t word = read_word(p);
    int32_t value;
    memcpy(&value, &word, sizeof(value));
    return value;
}

static int32_t subtract_word(int32_t value, int32_t origin) {
    uint32_t word = (uint32_t)value - (uint32_t)origin;
    int32_t result;
    memcpy(&result, &word, sizeof(result));
    return result;
}

static int byte_grid_position(const ps2_byte_grid_t *self, int32_t x, int32_t y,
                               size_t *index) {
    if(self == NULL)
        return visibility_error("missing original byte-grid view");
    x = subtract_word(x, self->x);
    y = subtract_word(y, self->y);
    if(x < 0 || y < 0 || x >= self->width || y >= self->height)
        return 0;
    if(self->tiles == NULL || (size_t)self->width > SIZE_MAX / (size_t)self->height ||
       self->size < (size_t)self->width * (size_t)self->height)
        return visibility_error("invalid original byte-grid storage");
    *index = (size_t)y * (size_t)self->width + (size_t)x;
    return 1;
}

int ps2_func_1C1A50(const ps2_byte_grid_t *self, int32_t x, int32_t y) {
    size_t index;
    int status = byte_grid_position(self, x, y, &index);
    if(status < 0) return -1;
    if(status == 0)
        return visibility_error("original byte-grid read outside native storage");
    return self->tiles[index];
}

int ps2_func_1C1A40(const ps2_byte_grid_t *self, int32_t x, int32_t y) {
    return ps2_func_1C1A50(self, x, y);
}

int ps2_func_1C1A80(const ps2_byte_grid_t *self, int32_t x, int32_t y, int32_t value) {
    size_t index;
    int status = byte_grid_position(self, x, y, &index);
    if(status <= 0) return status;
    self->tiles[index] = (uint8_t)value;
    return 1;
}

int ps2_func_295980(const ps2_ai_exploration_t *self, int32_t x, int32_t y) {
    int value;
    if(self == NULL)
        return visibility_error("missing original AI exploration section");
    if(x < 0 || y < 0 || x >= self->width || y >= self->height)
        return 0;
    value = ps2_func_1C1A40(&self->grid, x, y);
    return value < 0 ? -1 : value != 0xFF;
}

int ps2_func_2959F0(const ps2_ai_exploration_t *self, int32_t x, int32_t y) {
    if(self == NULL)
        return visibility_error("missing original AI exploration section");
    if(x < 0 || y < 0 || x >= self->width || y >= self->height)
        return 0;
    return ps2_func_1C1A80(&self->grid, x, y, 0);
}

int ps2_func_2E6EA0(const ps2_object_player_t *self, int32_t x, int32_t y) {
    if(self == NULL)
        return visibility_error("missing func_2E6EA0 native player");
    if(self->ai_exploration == NULL)
        return 0;
    return ps2_func_2959F0(self->ai_exploration, x, y);
}

ps2_los_tables_t *ps2_los_tables_load(const uint8_t *region, size_t size) {
    ps2_los_tables_t *tables;
    if(region == NULL || size != PS2_LOS_REGION_SIZE) {
        visibility_error("invalid original LOS data region");
        return NULL;
    }
    tables = calloc(1, sizeof(*tables));
    if(tables == NULL) {
        visibility_error("original LOS tables allocation failed");
        return NULL;
    }
    for(int mode = 0; mode < 2; ++mode) {
        uint32_t index = mode == 0 ? 0x38FA40u : 0x38FAA0u;
        for(int radius = 0; radius < PS2_LOS_RADIUS_COUNT; ++radius) {
            uint32_t address = read_word(region + index - PS2_LOS_REGION_BASE + radius * 4);
            int terminated = 0;
            for(int i = 0; i < PS2_LOS_SPAN_CAPACITY; ++i, address += 12) {
                ps2_los_span_t *span = &tables->rows[mode][radius][i];
                const uint8_t *p;
                if(address < PS2_LOS_REGION_BASE || address > 0x38FA40u - 12u ||
                   (address & 3u) != 0)
                    goto malformed;
                p = region + address - PS2_LOS_REGION_BASE;
                span->y = read_signed_word(p);
                span->x0 = read_signed_word(p + 4);
                span->x1 = read_signed_word(p + 8);
                if(span->y == 999) {
                    if(i == 0)
                        goto malformed;
                    tables->count[mode][radius] = (uint8_t)i;
                    terminated = 1;
                    break;
                }
                if(span->y < -20 || span->y > 20 || span->x0 < -20 ||
                   span->x1 > 20 || span->x0 > span->x1)
                    goto malformed;
            }
            if(!terminated)
                goto malformed;
        }
    }
    return tables;
malformed:
    visibility_error("malformed original LOS table pointer/span/sentinel");
    free(tables);
    return NULL;
}

void ps2_los_tables_release(ps2_los_tables_t *tables) {
    free(tables);
}

const ps2_los_span_t *ps2_func_137A40(const ps2_los_tables_t *tables,
                                    int32_t radius, int32_t mode) {
    if(radius > 20) radius = 20;
    if(radius < 0) radius = 0;
    if(tables == NULL || tables->count[mode != 0][radius] == 0 ||
       tables->count[mode != 0][radius] >= PS2_LOS_SPAN_CAPACITY) {
        visibility_error("invalid func_137A40 native tables");
        return NULL;
    }
    return tables->rows[mode != 0][radius];
}

static inline int valid_map(const ps2_scn_map_t *map) {
    return map != NULL && map->tiles != NULL &&
        map->width > 0 && map->width <= 200 && map->height > 0 && map->height <= 200;
}

static inline int valid_view(const ps2_visibility_t *self) {
    return self != NULL && self->owner != NULL && self->registry != NULL &&
        valid_map(self->map) && self->counts == self->buffer &&
        self->registry->map == self->map && self->registry->visibility_tiles != NULL &&
        self->width == self->map->width && self->height == self->map->height;
}

int ps2_func_1374E0(ps2_visibility_t *self, ps2_scn_map_t *map,
                   ps2_object_player_t *owner) {
    if(self == NULL || !valid_map(map) || owner == NULL || owner->registry == NULL ||
       owner->registry->map != map || owner->registry->visibility_tiles == NULL)
        return visibility_error("invalid func_1374E0 view/map/player/shared plane");
    self->registry = owner->registry;
    self->owner = owner;
    self->map = map;
    self->width = map->width;
    self->height = map->height;
    self->explored = 0;
    self->area = map->width * map->height;
    memset(self->buffer, 0xFF, sizeof(self->buffer));
    self->counts = self->buffer;
    self->visible_bit = UINT32_C(1) << ((uint32_t)owner->number & 31u);
    self->visible_inverse = ~self->visible_bit;
    self->explored_bit = self->visible_bit << 16;
    self->explored_inverse = ~self->explored_bit;
    return 1;
}

int ps2_func_1377A0(ps2_visibility_t *self) {
    if(self == NULL)
        return visibility_error("invalid func_1377A0 view");
    if(self->counts != NULL)
        memset(self->buffer, 0, sizeof(self->buffer));
    self->counts = NULL;
    self->owner = NULL;
    self->map = NULL;
    return 1;
}

int ps2_func_1378C0(const ps2_visibility_t *self, int32_t x, int32_t y) {
    uint32_t flags;
    if(!valid_view(self) || x < 0 || y < 0 || x >= self->width || y >= self->height)
        return visibility_error("invalid func_1378C0 view/coordinates");
    flags = self->registry->visibility_tiles[y * self->width + x];
    if((flags & self->owner->fog_visible_mask) != 0)
        return 0x0F;
    return (flags & self->owner->fog_explored_mask) != 0 ? 0x80 : 0;
}

static void remove_tile(ps2_visibility_t *self, int32_t index, int32_t mark_current) {
    uint8_t count = (uint8_t)(self->counts[index] - 1);
    if(count == 0xFF)
        count = 0;
    if(count == 0xFE)
        count = 0xFF;
    if(count == 0) {
        if(mark_current != 0)
            self->map->tiles[index].f09 = 0x80;
        self->registry->visibility_tiles[index] &= self->visible_inverse;
    }
    self->counts[index] = count;
}

int ps2_func_138320(ps2_visibility_t *self, int32_t x0, int32_t y0,
                   int32_t x1, int32_t y1, int32_t mark_current) {
    if(!valid_view(self))
        return visibility_error("invalid func_138320 view");
    if(self->registry->visibility_disabled != 0 ||
       x0 >= self->width || x1 < 0 || y0 >= self->height || y1 < 0)
        return 1;
    if(x0 < 0) x0 = 0;
    if(y0 < 0) y0 = 0;
    if(x1 >= self->width) x1 = self->width - 1;
    if(y1 >= self->height) y1 = self->height - 1;
    for(int32_t y = y0; y <= y1; ++y) {
        for(int32_t x = x0; x <= x1; ++x)
            remove_tile(self, y * self->width + x, mark_current);
    }
    return 1;
}

int ps2_func_137EA0(ps2_visibility_t *self, const ps2_los_tables_t *tables,
                   int32_t x, int32_t y, int32_t radius, int32_t mode,
                   int32_t mark_current) {
    const ps2_los_span_t *rows;
    unsigned count;
    if(!valid_view(self) || radius < 0)
        return visibility_error("invalid func_137EA0 view/radius");
    rows = ps2_func_137A40(tables, radius, mode);
    if(rows == NULL)
        return -1;
    if(self->registry->visibility_disabled != 0)
        return 1;
    if(radius > 20) radius = 20;
    count = tables->count[mode != 0][radius];
    for(unsigned i = 0; i < count; ++i) {
        int64_t row = (int64_t)y + rows[i].y;
        int64_t x0 = (int64_t)x + rows[i].x0;
        int64_t x1 = (int64_t)x + rows[i].x1;
        if(row < 0 || row >= self->height)
            continue;
        if(x0 < 0) x0 = 0;
        if(x1 >= self->width) x1 = self->width - 1;
        for(int64_t column = x0; column <= x1; ++column)
            remove_tile(self, (int32_t)row * self->width + (int32_t)column, mark_current);
    }
    return 1;
}

static int object_vision(const ps2_object_t *self, ps2_object_player_t *player,
                          int32_t rectangle, int32_t range, int32_t mode, int reveal) {
    const ps2_object_master_t *master;
    ps2_object_registry_t *registry;
    ps2_visibility_t *view;
    int32_t mark_current;
    int32_t x0, y0, x_end, y_end;
    int skipped = reveal ? 0 : 1;
    float x1, y1;
    if(player == NULL)
        return skipped;
    if(self == NULL || self->master == NULL)
        return visibility_error("invalid original object vision object/master");
    master = self->master;
    if(master->id == 112)
        rectangle = 0;
    if(range == -1)
        range = ps2_func_123350(master->los);
    if(range <= 0)
        return skipped;
    registry = player->registry;
    if(registry == NULL)
        return visibility_error("missing original object vision world view");
    mark_current = player->number == registry->current_player;
    if(((uint32_t)rectangle & 0xFFu) != 0 &&
       (master->size_x <= 0.0f || master->size_y <= 0.0f))
        return skipped;
    view = player->visibility;
    if(!valid_view(view) || view->owner != player || view->registry != registry)
        return visibility_error("invalid original object vision player visibility");
    if(((uint32_t)rectangle & 0xFFu) == 0) {
        int32_t x = ps2_func_123350(self->x), y = ps2_func_123350(self->y);
        return reveal ? ps2_func_137AA0(view, registry->los_tables, x, y, range, mode, mark_current)
                      : ps2_func_137EA0(view, registry->los_tables, x, y, range, mode, mark_current);
    }
    x1 = self->x + master->size_x;
    y1 = self->y + master->size_y;
    /* Original gp-0x7FAC is float32 word 0x3C23D70A (0.01f). */
    x0 = ps2_func_123350(self->x - master->size_x);
    y0 = ps2_func_123350(self->y - master->size_y);
    x_end = ps2_func_123350(x1 - 0.01f);
    y_end = ps2_func_123350(y1 - 0.01f);
    return reveal ? ps2_func_138040(view, x0, y0, x_end, y_end, mark_current)
                  : ps2_func_138320(view, x0, y0, x_end, y_end, mark_current);
}

int ps2_func_268A60(const ps2_object_t *self, ps2_object_player_t *player,
                   int32_t rectangle, int32_t range, int32_t mode) {
    return object_vision(self, player, rectangle, range, mode, 1);
}

int ps2_func_268C30(const ps2_object_t *self, ps2_object_player_t *player,
                   int32_t rectangle, int32_t range, int32_t mode) {
    return object_vision(self, player, rectangle, range, mode, 0);
}

static int building_vision(const ps2_object_t *self, ps2_object_player_t *player,
                            int32_t rectangle, int32_t range, int32_t mode, int reveal) {
    if(self == NULL)
        return visibility_error("invalid original building vision object");
    if(ps2_func_26AD20(self, 0x4000) != 0) {
        if(self->master == NULL)
            return visibility_error("invalid original building vision master");
        if(((uint32_t)ps2_func_123350(self->master->size_x + self->master->size_y) & 1u) == 0)
            mode = 1;
    } else if(reveal) {
        rectangle = 1;
    }
    return object_vision(self, player, rectangle, range, mode, reveal);
}

int ps2_func_26D960(const ps2_object_t *self, ps2_object_player_t *player,
                   int32_t rectangle, int32_t range, int32_t mode) {
    return building_vision(self, player, rectangle, range, mode, 1);
}

int ps2_func_26DA20(const ps2_object_t *self, ps2_object_player_t *player,
                   int32_t rectangle, int32_t range, int32_t mode) {
    return building_vision(self, player, rectangle, range, mode, 0);
}

int ps2_func_368A70(const ps2_object_t *self, ps2_object_player_t *player,
                   int32_t rectangle, int32_t range, int32_t mode) {
    if(self == NULL)
        return visibility_error("invalid func_368A70 object");
    return self->pool_type < 80 ? ps2_func_268A60(self, player, rectangle, range, mode)
                                : ps2_func_26D960(self, player, rectangle, range, mode);
}

int ps2_func_368AB0(const ps2_object_t *self, ps2_object_player_t *player,
                   int32_t rectangle, int32_t range, int32_t mode) {
    if(self == NULL)
        return visibility_error("invalid func_368AB0 object");
    return self->pool_type < 80 ? ps2_func_268C30(self, player, rectangle, range, mode)
                                : ps2_func_26DA20(self, player, rectangle, range, mode);
}

static int valid_queue(const ps2_exploration_queue_t *self) {
    return self != NULL && self->capacity > 0 && self->count >= 0 &&
        self->count <= self->capacity && self->tiles != NULL &&
        (size_t)self->capacity <= SIZE_MAX / sizeof(*self->tiles);
}

int ps2_func_2083D0(ps2_exploration_queue_t *self, int32_t capacity) {
    ps2_explored_tile_t *tiles;
    if(self == NULL || capacity <= 0 ||
       (size_t)capacity > SIZE_MAX / sizeof(*tiles))
        return visibility_error("invalid func_2083D0 queue/capacity");
    tiles = calloc((size_t)capacity, sizeof(*tiles));
    if(tiles == NULL)
        return visibility_error("func_2083D0 allocation failed");
    self->tiles = tiles;
    self->capacity = capacity;
    self->count = self->added = self->f0C = 0;
    return 1;
}

int ps2_func_2082B0(ps2_exploration_queue_t *self, int32_t x, int32_t y) {
    if(!valid_queue(self))
        return visibility_error("invalid func_2082B0 queue");
    if(self->count >= self->capacity) {
        int32_t capacity;
        ps2_explored_tile_t *tiles;
        if(self->capacity > INT32_MAX / 2 ||
           (size_t)self->capacity > SIZE_MAX / (2 * sizeof(*tiles)))
            return visibility_error("func_2082B0 capacity overflow");
        capacity = self->capacity * 2;
        tiles = ps2_memory_calloc((size_t)capacity, sizeof(*tiles));
        if(tiles == NULL)
            return visibility_error("func_2082B0 allocation failed");
        memcpy(tiles, self->tiles, (size_t)self->capacity * sizeof(*tiles));
        free(self->tiles);
        self->tiles = tiles;
        self->capacity = capacity;
    }
    self->tiles[self->count].x = x;
    self->tiles[self->count].y = y;
    ++self->count;
    increment_word(&self->added);
    return 1;
}

int ps2_func_208380(ps2_exploration_queue_t *self) {
    if(!valid_queue(self))
        return visibility_error("invalid func_208380 queue");
    if(self->f0C != 0) {
        ps2_explored_tile_t *tiles = calloc(8, sizeof(*tiles));
        if(tiles == NULL)
            return visibility_error("func_208380 allocation failed");
        free(self->tiles);
        self->tiles = tiles;
        self->capacity = 8;
        self->f0C = 0;
    }
    self->count = self->added = 0;
    return 1;
}

int ps2_func_208480(const ps2_exploration_queue_t *self,
                    const ps2_explored_tile_t **tiles, int32_t *count) {
    if(!valid_queue(self) || tiles == NULL || count == NULL)
        return visibility_error("invalid func_208480 queue/output");
    *tiles = self->tiles;
    *count = self->count;
    return 1;
}

int ps2_func_2084A0(ps2_exploration_queue_t *self, int32_t *added) {
    if(!valid_queue(self) || added == NULL)
        return visibility_error("invalid func_2084A0 queue/output");
    *added = self->added;
    self->added = 0;
    return 1;
}

void ps2_exploration_queue_release(ps2_exploration_queue_t *self) {
    if(self == NULL)
        return;
    free(self->tiles);
    memset(self, 0, sizeof(*self));
}

static int discovery_ally(ps2_visibility_t *self, int allow_null,
                           ps2_exploration_queue_t **queue) {
    ps2_object_registry_t *registry = self->registry;
    *queue = NULL;
    if(registry->current_player != -1) {
        int32_t number = self->owner->number;
        ps2_object_player_t *current;
        if(registry->current_player < 0 || registry->players == NULL ||
           (size_t)registry->current_player >= registry->player_count)
            return visibility_error("invalid original exploration current player array");
        current = registry->players[registry->current_player];
        if(current == NULL) {
            if(allow_null) return 1;
            return visibility_error("missing original exploration current player");
        }
        if(number < 0 || number >= PS2_PLAYER_RELATION_COUNT)
            return visibility_error("invalid original exploration player relation index");
        if(current->relations[number] == 1)
            *queue = &current->allied_explored_tiles;
    }
    return 1;
}

static int explore_rectangle(ps2_visibility_t *self, int32_t x0, int32_t y0,
                              int32_t x1, int32_t y1, int32_t mark_current,
                              int make_visible) {
    ps2_exploration_queue_t *owner_queue, *ally_queue;
    ps2_object_registry_t *registry;
    int32_t changed = 0;
    int queues_ready = 0;
    if(!valid_view(self))
        return visibility_error("invalid original exploration rectangle view");
    registry = self->registry;
    if(registry->visibility_disabled != 0)
        return 0;
    if(discovery_ally(self, 0, &ally_queue) < 0)
        return -1;
    if(x0 >= self->width || x1 < 0 || y0 >= self->height || y1 < 0)
        return 0;
    if(x0 < 0) x0 = 0;
    if(y0 < 0) y0 = 0;
    if(x1 >= self->width) x1 = self->width - 1;
    if(y1 >= self->height) y1 = self->height - 1;
    owner_queue = &self->owner->explored_tiles;
    for(int32_t y = y0; y <= y1; ++y) {
        for(int32_t x = x0; x <= x1; ++x) {
            int32_t index = y * self->width + x;
            uint8_t count = make_visible ? (uint8_t)(self->counts[index] + 1) :
                self->counts[index];
            if(make_visible ? count == 0 : count == 0xFF) {
                if(!queues_ready) {
                    if(!valid_queue(owner_queue) || (ally_queue != NULL && !valid_queue(ally_queue)))
                        return visibility_error("invalid original exploration discovery queues");
                    queues_ready = 1;
                }
                if(ps2_func_2082B0(owner_queue, x, y) < 0 ||
                   (ally_queue != NULL && ps2_func_2082B0(ally_queue, x, y) < 0))
                    return -1;
                increment_word(&self->explored);
                ++changed;
                if(!make_visible && mark_current != 0)
                    self->map->tiles[index].f09 = 0x80;
                registry->visibility_tiles[index] |= self->explored_bit;
                count = make_visible ? 1 : 0;
            } else if(!make_visible) {
                continue;
            }
            if(make_visible) {
                if(count == 1) {
                    if(mark_current != 0)
                        self->map->tiles[index].f09 = 0x0F;
                    registry->visibility_tiles[index] |= self->visible_bit;
                }
                if(count == 250)
                    count = 249;
            }
            self->counts[index] = count;
        }
    }
    return changed;
}

int ps2_func_1384C0(ps2_visibility_t *self, int32_t x0, int32_t y0,
                   int32_t x1, int32_t y1, int32_t mark_current) {
    return explore_rectangle(self, x0, y0, x1, y1, mark_current, 0);
}

int ps2_func_138040(ps2_visibility_t *self, int32_t x0, int32_t y0,
                   int32_t x1, int32_t y1, int32_t mark_current) {
    return explore_rectangle(self, x0, y0, x1, y1, mark_current, 1);
}

static int notify_tile(ps2_visibility_t *self, int32_t x, int32_t y) {
    const ps2_object_player_t *owner = self->owner;
    if(owner->resource_f00 == 0)
        return 1;
    if(owner->vtable == NULL || owner->vtable->notify_tile == NULL)
        return visibility_error("original player vt+58 exploration method not ported");
    return owner->vtable->notify_tile(owner, x, y) < 0 ? -1 : 1;
}

static int reveal_circle_tile(ps2_visibility_t *self, int32_t x, int32_t y,
                               int32_t mark_current, ps2_exploration_queue_t *ally_queue,
                               int32_t *changed) {
    int32_t index = y * self->width + x;
    uint8_t count = (uint8_t)(self->counts[index] + 1);
    if(count == 0) {
        ps2_exploration_queue_t *owner_queue = &self->owner->explored_tiles;
        if(!valid_queue(owner_queue) || (ally_queue != NULL && !valid_queue(ally_queue)))
            return visibility_error("invalid original circle discovery queues");
        ++*changed;
        increment_word(&self->explored);
        if(ps2_func_2082B0(owner_queue, x, y) < 0 || notify_tile(self, x, y) < 0 ||
           (ally_queue != NULL && ps2_func_2082B0(ally_queue, x, y) < 0))
            return -1;
        if((self->map->tiles[index].f0B & 0x60) != 0) {
            int32_t ax, ay, x0, y0, x1, y1;
            int found = ps2_func_1CA560(self->map, x, y, &ax, &ay);
            if(found < 0) return -1;
            if(found && self->counts[ay * self->width + ax] == 0xFF) {
                const ps2_scn_region_table_t *table = self->registry->region_table;
                if(table != NULL && (table->count < 0 || table->count > PS2_SCN_REGION_CAPACITY))
                    return visibility_error("invalid original circle terrain region count");
                found = ps2_func_1CA670(self->map, table != NULL ? table->regions : NULL,
                    table != NULL ? (uint32_t)table->count : 0, x, y, &x0, &y0, &x1, &y1);
                if(found < 0) return -1;
                if(found) {
                    self->counts[index] = 1;
                    if(ps2_func_1384C0(self, x0, y0, x1, y1, mark_current) < 0)
                        return -1;
                }
            }
        }
        self->registry->visibility_tiles[index] |= self->explored_bit;
        count = 1;
    }
    if(count == 1) {
        if(mark_current != 0)
            self->map->tiles[index].f09 = 0x0F;
        self->registry->visibility_tiles[index] |= self->visible_bit;
        if(notify_tile(self, x, y) < 0)
            return -1;
    }
    if(count == 250)
        count = 249;
    self->counts[index] = count;
    return 1;
}

int ps2_func_137AA0(ps2_visibility_t *self, const ps2_los_tables_t *tables,
                   int32_t x, int32_t y, int32_t radius, int32_t mode,
                   int32_t mark_current) {
    const ps2_los_span_t *rows;
    ps2_exploration_queue_t *ally_queue;
    int32_t changed = 0;
    unsigned count;
    if(!valid_view(self))
        return visibility_error("invalid func_137AA0 native view");
    if(self->registry->visibility_disabled != 0)
        return 0;
    if(radius < 0)
        return visibility_error("negative func_137AA0 radius");
    if(discovery_ally(self, 1, &ally_queue) < 0)
        return -1;
    rows = ps2_func_137A40(tables, radius, mode);
    if(rows == NULL) return -1;
    if(radius > 20) radius = 20;
    count = tables->count[mode != 0][radius];
    for(unsigned i = 0; i < count; ++i) {
        int64_t row = (int64_t)y + rows[i].y;
        int64_t x0 = (int64_t)x + rows[i].x0;
        int64_t x1 = (int64_t)x + rows[i].x1;
        if(row < 0 || row >= self->height)
            continue;
        if(x0 < 0) x0 = 0;
        if(x1 >= self->width) x1 = self->width - 1;
        for(int64_t column = x0; column <= x1; ++column) {
            if(reveal_circle_tile(self, (int32_t)column, (int32_t)row,
                                  mark_current, ally_queue, &changed) < 0)
                return -1;
        }
    }
    return changed;
}
