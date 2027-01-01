#include "ps2_terrain.h"
#include "ps2_math.h"
#include "ps2_random.h"
#include "ps2_spatial.h"
#include "ps2_visibility.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int terrain_error(const char *message) {
    fprintf(stderr, "ps2 terrain: %s\n", message);
    return -1;
}

static int16_t terrain_half(int32_t value) {
    uint32_t bits = (uint32_t)value & 65535u;
    return (int16_t)(bits < 32768u ? (int32_t)bits : (int32_t)bits - 65536);
}

static int terrain_storage(const ps2_terrain_update_view_t *self) {
    if(self == NULL || self->terrain == NULL || self->terrain->map == NULL ||
       self->terrain->map->tiles == NULL || self->terrain->map->width < 1 ||
       self->terrain->map->height < 1 || self->terrain->map->width > 200 ||
       self->terrain->map->height > 200)
        return terrain_error("invalid original map view");
    return 1;
}

static ps2_scn_tile_t *terrain_tile(const ps2_terrain_update_view_t *self,
                                    int32_t x, int32_t y) {
    ps2_scn_map_t *map = self->terrain->map;
    int64_t index = (int64_t)y * map->width + x;
    if(y < 0 || y >= map->height || index < 0 || index >= map->width * map->height) {
        terrain_error("original tile access outside native backing");
        return NULL;
    }
    return &map->tiles[index];
}

static const ps2_terrain_population_t *terrain_population(
    const ps2_terrain_update_view_t *self, int32_t terrain) {
    if(terrain < 0 || self->population == NULL ||
       (size_t)terrain >= self->population_count) {
        terrain_error("missing original terrain population metadata");
        return NULL;
    }
    if(self->population[terrain].count > PS2_TERRAIN_POPULATION_CAPACITY) {
        terrain_error("original terrain population count exceeds native backing");
        return NULL;
    }
    return &self->population[terrain];
}

static ps2_object_t **terrain_objects(const ps2_terrain_update_view_t *self,
                                      const ps2_scn_tile_t *tile) {
    size_t index = (size_t)(tile - self->terrain->map->tiles);
    if(tile->f0D > 250) {
        terrain_error("original occupied tile exceeds object bucket table");
        return NULL;
    }
    if(self->objects == NULL || self->objects->map != self->terrain->map ||
       self->objects->items == NULL || self->objects->items[index] == NULL) {
        terrain_error("missing original occupied tile object plane");
        return NULL;
    }
    return self->objects->items[index];
}

static int terrain_adjacent(const ps2_terrain_update_view_t *view,
                             int32_t x, int32_t y, int32_t terrain,
                             int *found) {
    ps2_scn_tile_t *tile = terrain_tile(view, x, y);
    if(tile == NULL)
        return -1;
    if(tile->terrain == terrain)
        *found = 1;
    return 1;
}

int ps2_func_1C7860(const ps2_terrain_update_view_t *view,
                    const ps2_terrain_placement_t *self,
                    ps2_object_player_t *owner, float x, float y,
                    int32_t *blocking_id, uint8_t fog, uint8_t check_slope,
                    int32_t unused, int32_t terrain_size, uint8_t ignore_height,
                    uint8_t check_objects, const ps2_object_t *ignore,
                    uint8_t collision_filter, const ps2_object_t *height_object) {
    ps2_object_master_t *master;
    ps2_scn_map_t *map;
    ps2_scn_tile_t *tile;
    float sx, sy, left, right, top, bottom, height;
    int32_t x0, y0, x1, y1, ax0, ay0, ax1, ay1, baseline;
    int seen = 0, adjacent = 0;
    (void)unused;
    (void)collision_filter;
    if(terrain_storage(view) < 0 || self == NULL || self->master == NULL)
        return terrain_error("missing original placement master");
    master = self->master;
    map = view->terrain->map;
    sx = terrain_size != 0 ? master->f4C : master->size_x;
    sy = terrain_size != 0 ? master->f50 : master->size_y;
    left = x - sx; right = (x + sx) - 0.001f;
    top = y - sy; bottom = (y + sy) - 0.001f;
    if(!isfinite(left) || !isfinite(right) || !isfinite(top) || !isfinite(bottom))
        return terrain_error("nonfinite original placement geometry");
    if(left < 0.0f || !(right < (float)map->width) ||
       top < 0.0f || !(bottom < (float)map->height))
        return 7;
    x0 = terrain_half(ps2_func_123350(left));
    x1 = terrain_half(ps2_func_123350(right));
    y0 = terrain_half(ps2_func_123350(top));
    y1 = terrain_half(ps2_func_123350(bottom));
    if(self->terrain_a >= 0 || self->terrain_b >= 0) {
        tile = terrain_tile(view, terrain_half(ps2_func_123350(x)),
                                  terrain_half(ps2_func_123350(y)));
        if(tile == NULL)
            return -1;
        if(tile->terrain != self->terrain_a && tile->terrain != self->terrain_b)
            return 1;
    }
    if(self->terrain_a >= 0 || self->terrain_b >= 0) {
        ax0 = terrain_half(ps2_func_123350(x)); ax1 = ax0;
        ay0 = terrain_half(ps2_func_123350(y)); ay1 = ay0;
    } else {
        ax0 = x0; ax1 = x1; ay0 = y0; ay1 = y1;
    }
    if(self->adjacent >= 0) {
        if(ay0 - 1 >= 0)
            for(int32_t col = ax0; col <= ax1; ++col)
                if(terrain_adjacent(view, col, ay0 - 1, self->adjacent,
                                     &adjacent) < 0)
                    return -1;
        if(ax1 + 1 < map->width)
            for(int32_t row = ay0; row <= ay1; ++row)
                if(terrain_adjacent(view, ax1 + 1, row, self->adjacent,
                                     &adjacent) < 0)
                    return -1;
        if(ay1 + 1 < map->height)
            for(int32_t col = ax1; col >= ax0; --col)
                if(terrain_adjacent(view, col, ay1 + 1, self->adjacent,
                                     &adjacent) < 0)
                    return -1;
        if(ax0 - 1 >= 0)
            for(int32_t row = ay1; row >= ay0; --row)
                if(terrain_adjacent(view, ax0 - 1, row, self->adjacent,
                                     &adjacent) < 0)
                    return -1;
        if(!adjacent)
            return 1;
    }
    tile = terrain_tile(view, x0, y1);
    if(tile == NULL)
        return -1;
    baseline = tile->elevation;
    for(int32_t col = x0; col <= x1; ++col) {
        for(int32_t row = y0; row <= y1; ++row) {
            if((master->id == 665 || master->id == 666) && col - x0 != row - y0)
                continue;
            if((master->id == 673 || master->id == 674) && x1 - col != row - y0)
                continue;
            tile = terrain_tile(view, col, row);
            if(tile == NULL)
                return -1;
            if(self->costs == NULL || tile->terrain >= self->cost_count)
                return terrain_error("missing original placement terrain cost");
            if(self->costs[tile->terrain] <= 0.0f)
                return 2;
            if(fog != 0) {
                if(view->game_mode == 7)
                    seen = 1;
                else {
                    int visible;
                    if(owner == NULL)
                        return terrain_error("missing original placement fog owner");
                    visible = ps2_func_1378C0(owner->visibility, col, row);
                    if(visible < 0)
                        return -1;
                    if((uint8_t)visible != 0)
                        seen = 1;
                }
            }
            if(check_slope != 0) {
                if(self->slope == 1) {
                    uint8_t kind = tile->f04;
                    if(kind != 0 && kind != 5 && kind != 7 && kind != 6 && kind != 8)
                        return 3;
                } else if(self->slope == 2) {
                    if(tile->f04 != 0)
                        return 3;
                } else if(self->slope == 3 && (col == x0 || row == y1)) {
                    if(tile->elevation < baseline - 1 || tile->elevation > baseline + 1)
                        return 3;
                }
            }
        }
    }
    if(fog == 1 && !seen)
        return 5;
    if(sx <= 0.0f && sy <= 0.0f)
        return 0;
    if(!isfinite(x - 8.0f) || !isfinite(x + 8.0f) ||
       !isfinite(y - 8.0f) || !isfinite(y + 8.0f))
        return terrain_error("nonfinite original placement collision extent");
    ax0 = terrain_half(ps2_func_123350(x - 8.0f));
    ay0 = terrain_half(ps2_func_123350(y - 8.0f));
    ax1 = terrain_half(ps2_func_123350(x + 8.0f));
    ay1 = terrain_half(ps2_func_123350(y + 8.0f));
    if(ax0 < 0) ax0 = 0;
    if(!(ax1 < map->width)) ax1 = map->width - 1;
    if(ay0 < 0) ay0 = 0;
    if(!(ay1 < map->height)) ay1 = map->height - 1;
    if(master->id == 59)
        master->size_z = 1.0f;
    if(height_object != NULL) {
        if(ps2_func_3675D0(height_object, &height) < 0)
            return -1;
    } else
        height = master->size_z;
    if(check_objects == 0 || (ignore_height == 0 && height <= 0.0f))
        return 0;
    for(int32_t row = ay0; row <= ay1; ++row) {
        for(int32_t col = ax0; col <= ax1; ++col) {
            tile = terrain_tile(view, col, row);
            if(tile == NULL)
                return -1;
            for(int32_t i = 0; i < tile->f0D; ++i) {
                ps2_object_t **items = terrain_objects(view, tile);
                ps2_object_t *object;
                const ps2_object_master_t *other;
                float other_height, dx, dy;
                if(items == NULL)
                    return -1;
                object = items[i];
                if(object == ignore)
                    continue;
                if(object == NULL || object->master == NULL)
                    return terrain_error("invalid original placement tile object");
                if(object->state >= 7)
                    continue;
                other = object->master;
                if(other->f40 == 1)
                    continue;
                if(ps2_func_3675D0(object, &other_height) < 0)
                    return -1;
                if(other->id == 59 || (master->unit_class == 15 && other->unit_class == 49))
                    other_height = 1.0f;
                else if(other_height == 0.0f && other->type == 80 && other->id != 50)
                    other_height = 1.0f;
                if(other->size_x <= 0.0f || other->size_y <= 0.0f ||
                   other_height <= 0.0f || height <= 0.0f)
                    continue;
                dy = object->y - y;
                if(dy < 0.0f) dy = -dy;
                dx = object->x - x;
                if(dx < 0.0f) dx = -dx;
                if(dx < other->size_x + sx && dy < other->size_y + sy) {
                    if(blocking_id != NULL)
                        *blocking_id = object->id;
                    return 6;
                }
            }
        }
    }
    return 0;
}

int ps2_func_2D7F90(const ps2_terrain_update_view_t *view,
                    const ps2_terrain_placement_t *self,
                    ps2_object_player_t *owner, float x, float y,
                    int32_t *blocking_id, uint8_t fog, uint8_t check_slope,
                    int32_t unused, int32_t terrain_size, uint8_t ignore_height,
                    uint8_t check_objects, const ps2_object_t *ignore,
                    uint8_t collision_filter, const ps2_object_t *height_object) {
    ps2_object_master_t *master;
    ps2_scn_map_t *map;
    float sx, sy, height;
    int32_t x0, y0, x1, y1;
    int result = ps2_func_1C7860(view, self, owner, x, y, blocking_id, fog,
                                  check_slope, unused, terrain_size, ignore_height,
                                  view->open_docks ? 0 : check_objects, /* 2D8000 */
                                  ignore, collision_filter, height_object);
    if(result < 0 || check_objects == 0)
        return result;
    master = self->master;
    map = view->terrain->map;
    sx = terrain_size != 0 ? master->f4C : master->size_x;
    sy = terrain_size != 0 ? master->f50 : master->size_y;
    if(sx <= 0.0f && sy <= 0.0f)
        return 0;
    if(!isfinite(x - 8.0f) || !isfinite(x + 8.0f) ||
       !isfinite(y - 8.0f) || !isfinite(y + 8.0f))
        return terrain_error("nonfinite original type70 collision extent");
    x0 = terrain_half(ps2_func_123350(x - 8.0f));
    y0 = terrain_half(ps2_func_123350(y - 8.0f));
    x1 = terrain_half(ps2_func_123350(x + 8.0f));
    y1 = terrain_half(ps2_func_123350(y + 8.0f));
    if(x0 < 0) x0 = 0;
    if(y0 < 0) y0 = 0;
    if(x1 >= map->width) x1 = map->width - 1;
    if(y1 >= map->height) y1 = map->height - 1;
    if(master->id == 59)
        master->size_z = 1.0f;
    if(height_object != NULL) {
        if(ps2_func_3675D0(height_object, &height) < 0)
            return -1;
    } else
        height = master->size_z;
    if(ignore_height == 0 && !(height > 0.0f))
        return result;
    for(int32_t row = y0; row <= y1; ++row) {
        for(int32_t col = x0; col <= x1; ++col) {
            ps2_scn_tile_t *tile = terrain_tile(view, col, row);
            ps2_object_t **items;
            if(tile == NULL)
                return -1;
            if(tile->f0D == 0)
                continue;
            items = terrain_objects(view, tile);
            if(items == NULL)
                return -1;
            for(int32_t i = 0; i < tile->f0D; ++i) {
                ps2_object_t *object = items[i];
                const ps2_object_master_t *other;
                float other_height, dx, dy, f68;
                int flag;
                if(object == ignore)
                    continue;
                if(object == NULL || (other = object->master) == NULL)
                    return terrain_error("invalid original type70 tile object");
                if(object->state >= 7 || other->f40 == 1)
                    continue;
                if(other->type == 80 && (view->open_docks ?
                       other->unit_class != 51 && other->unit_class != 54 :
                       other->id != 51 && other->id != 54)) {
                    flag = ps2_func_26AD20(object, 0x800);
                    if(flag < 0)
                        return -1;
                    if(flag != 0)
                        continue;
                }
                if(collision_filter == 1 && other->type == 70)
                    continue;
                memcpy(&f68, &object->f68, sizeof(f68));
                if(collision_filter == 2 && other->type == 70 && !(f68 <= 0.0f))
                    continue;
                if(ps2_func_3675D0(object, &other_height) < 0)
                    return -1;
                if(other->id == 59 || (other_height == 0.0f &&
                    other->type == 80 && other->id != 50))
                    other_height = 1.0f;
                if(!(other->size_x > 0.0f && other->size_y > 0.0f &&
                     other_height > 0.0f && height > 0.0f))
                    continue;
                dx = fabsf(object->x - x);
                dy = fabsf(object->y - y);
                if(!(dx < other->size_x + sx && dy < other->size_y + sy))
                    continue;
                if(blocking_id != NULL)
                    *blocking_id = object->id;
                if(view->game_mode == 7) {
                    ps2_object_t *blocker;
                    ps2_object_player_t *current;
                    if(owner == NULL || owner->registry == NULL ||
                       view->mode7_master_id == NULL)
                        return terrain_error("missing original type70 mode7 player/world");
                    blocker = ps2_func_332E60(owner->registry, object->id);
                    if(blocker == NULL || blocker->master == NULL)
                        return terrain_error("missing original type70 mode7 blocker");
                    if(*view->mode7_master_id != -1 && blocker->master->type >= 70) {
                        if(view->mode7_can_garrison == NULL ||
                           ps2_func_186010(owner->registry, &current) < 0)
                            return terrain_error("unbound original type70 mode7 garrison query");
                        flag = view->mode7_can_garrison(blocker, current,
                                                          *view->mode7_master_id, 0);
                        if(flag < 0)
                            return -1;
                        if(flag == 1)
                            return 9;
                    }
                }
                return 6;
            }
        }
    }
    return result;
}

int ps2_func_1CDF30(const ps2_terrain_update_view_t *self,
                    ps2_object_player_t *owner, int32_t y, int32_t x,
                    int32_t old_terrain, int32_t remove,
                    int32_t exclude_first, int32_t exclude_last) {
    const ps2_terrain_population_t *current;
    int32_t kind, count;
    float px = 0.0f, py = 0.0f;
    if(terrain_storage(self) < 0)
        return -1;
    kind = ps2_func_1CF350(self->terrain, x, y);
    if(kind < 0)
        return -1;
    current = terrain_population(self, kind);
    if(current == NULL)
        return -1;
    count = current->count;
    if(count > 0) {
        ps2_scn_tile_t *tile = terrain_tile(self, terrain_half(x), terrain_half(y));
        ps2_object_t **items;
        const ps2_terrain_population_t *previous = NULL;
        int32_t occupied;
        if(tile == NULL)
            return -1;
        occupied = tile->f0D;
        items = occupied > 0 ? terrain_objects(self, tile) : NULL;
        if(occupied > 0 && items == NULL)
            return -1;
        old_terrain = terrain_half(old_terrain);
        for(int32_t i = 0; i < occupied; ++i) {
            ps2_object_t *object = items[i];
            int matches = old_terrain < 0;
            if(object == NULL || object->master == NULL)
                return terrain_error("invalid original population tile object");
            if(object->owner != owner)
                continue;
            if(object->master->id >= exclude_first && object->master->id <= exclude_last)
                continue;
            if(!matches) {
                if(previous == NULL) {
                    previous = terrain_population(self, old_terrain);
                    if(previous == NULL)
                        return -1;
                }
                for(int32_t j = previous->count - 1; j >= 0; --j)
                    if(previous->ids[j] == object->master->id) {
                        matches = 1;
                        break;
                    }
            }
            if(!matches)
                continue;
            if(remove != 0) {
                if(ps2_func_1D09C0(self->objects, terrain_half(x), terrain_half(y), i,
                                   self->destruction) < 0)
                    return -1;
                --i;
                --occupied;
            } else {
                if(object->vtable == NULL || object->vtable->state7 == NULL)
                    return terrain_error("missing original population object vt7C");
                if(object->vtable->state7(object) < 0)
                    return -1;
            }
        }
    }
    for(int32_t i = 0; i < count; ++i) {
        const ps2_object_master_t *master;
        int16_t remaining = current->density[i];
        uint8_t mode = current->mode[i];
        int32_t id = current->ids[i];
        if(id == -1)
            continue;
        if(owner == NULL || owner->master == NULL || id < 0 || (size_t)id >= owner->master_count)
            return terrain_error("missing original population owner master table");
        master = owner->master[id];
        if(master == NULL)
            continue;
        while(remaining > 0) {
            int place;
            if(mode == 0) {
                px = (float)x + (float)ps2_func_1AAB30() / 32767.0f;
                py = (float)y + (float)ps2_func_1AAB30() / 32767.0f;
            } else if(mode == 1) {
                px = 0.5f + (float)x;
                py = 0.5f + (float)y;
            }
            place = remaining >= 1000;
            if(!place)
                place = ps2_func_1AAB30() * 1000 / 32767 < remaining;
            if(place) {
                const ps2_terrain_placement_t *placement = NULL;
                int result;
                if(self->placements != NULL)
                    for(size_t j = 0; j < self->placement_count; ++j)
                        if(self->placements[j].master == master) {
                            placement = &self->placements[j];
                            break;
                        }
                if(placement == NULL || placement->check == NULL)
                    return terrain_error("missing original population master vt3C metadata");
                result = placement->check(self, placement, owner, px, py, NULL,
                                           0, 1, 0, 1, 0, 1, NULL, 0, NULL);
                if(result < 0)
                    return -1;
                if((uint8_t)result == 0) {
                    if(master->create == NULL)
                        return terrain_error("missing original population master vt34");
                    if(master->create(master, owner, px, py, 0.0f) == NULL)
                        return terrain_error("original population master creation failed");
                }
            }
            remaining = terrain_half((int32_t)remaining - 1000);
        }
    }
    return 1;
}

int ps2_func_1CF9B0(const ps2_terrain_update_view_t *self,
                    ps2_object_player_t *owner,
                    int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                    int32_t terrain, uint8_t paint, int32_t remove) {
    ps2_terrain_map_view_t *overlays;
    ps2_scn_map_t *map;
    int16_t left = terrain_half(x0), top = terrain_half(y0);
    int16_t right = terrain_half(x1), bottom = terrain_half(y1);
    uint8_t kind = (uint8_t)terrain;
    const ps2_terrain_definition_t *definition;
    if(self == NULL)
        return terrain_error("missing original terrain update view");
    if(kind >= self->terrain_count)
        return 1;
    if(terrain_storage(self) < 0)
        return -1;
    overlays = self->terrain;
    map = overlays->map;
    if(overlays->definitions == NULL || kind >= overlays->definition_count)
        return terrain_error("missing original terrain update definition");
    definition = &overlays->definitions[kind];
    if(definition->enabled == 0) {
        int32_t alternate = definition->alternate;
        if(alternate < 0)
            return 1;
        if((size_t)alternate >= overlays->definition_count)
            return terrain_error("missing original terrain update alias");
        if(overlays->definitions[alternate].enabled != 1)
            return 1;
    }
    if(ps2_func_314EA0(&left, &top, &right, &bottom,
                       0, 0, map->width - 1, map->height - 1) < 0)
        return -1;
    if(paint != 0 || owner != NULL) {
        for(int32_t row = top; row <= bottom; ++row) {
            for(int32_t col = left; col <= right; ++col) {
                ps2_scn_tile_t *tile = terrain_tile(self, col, row);
                uint8_t previous;
                if(tile == NULL)
                    return -1;
                previous = tile->terrain;
                if(previous != kind && paint != 0) {
                    tile->terrain = kind;
                    ++ps2_navigation_source_version;
                    tile->f18[3] = 1; /* DC: saved games store this tile */
                }
                if(owner != NULL &&
                   ps2_func_1CDF30(self, owner, row, col, previous, remove, -1, -1) < 0)
                    return -1;
            }
        }
    }
    if(top > 0) --top;
    if(bottom < map->height - 1) ++bottom;
    if(left > 0) --left;
    if(right < map->width - 1) ++right;
    for(int32_t row = top; row <= bottom; ++row) {
        for(int32_t col = left; col <= right; ++col) {
            ps2_scn_tile_t *tile = terrain_tile(self, col, row);
            size_t index;
            if(tile == NULL)
                return -1;
            index = (size_t)(tile - map->tiles);
            if(overlays->items == NULL || index >= overlays->item_count)
                return terrain_error("missing original terrain overlay plane");
            if(overlays->items[index] != NULL && ps2_func_1D1CC0(overlays, tile) < 0)
                return -1;
            if(ps2_func_1D00C0(overlays, col, row) < 0)
                return -1;
        }
    }
    return ps2_func_1C9E00(map, left, top, right, bottom, 0);
}

static void note_ground(ps2_hidden_ground_t *h, size_t tile, uint8_t before, uint8_t now) {
    unsigned i = 0;
    while(i < h->count && h->items[i].tile != tile)
        ++i;
    if(i == sizeof h->items / sizeof h->items[0] || tile > UINT16_MAX)
        return;
    if(i == h->count) {
        ++h->count;
        h->items[i].tile = (uint16_t)tile;
        h->items[i].before = before; /* else it has not seen the last one either */
    }
    h->items[i].now = now;
}

void ps2_ground_hide(const ps2_object_registry_t *world, int everything_seen) {
    ps2_hidden_ground_t *h = world->hidden_ground;
    const ps2_object_player_t *me;
    unsigned kept = 0;
    if(h == NULL || h->drawn || h->count == 0)
        return;
    me = world->players[world->current_player];
    for(unsigned i = 0; i < h->count; ++i) {
        const unsigned at = h->items[i].tile;
        ps2_scn_tile_t *tile = &world->map->tiles[at];
        if(everything_seen || (world->visibility_tiles[at] & me->fog_visible_mask) != 0 ||
           tile->terrain != h->items[i].now) /* seen, or something else has changed it */
            continue;
        tile->terrain = h->items[i].before;
        h->items[kept++] = h->items[i];
    }
    h->count = (uint16_t)kept;
    h->drawn = 1;
}

void ps2_ground_show(const ps2_object_registry_t *world) {
    ps2_hidden_ground_t *h = world->hidden_ground;
    if(h == NULL || !h->drawn)
        return;
    for(unsigned i = 0; i < h->count; ++i)
        world->map->tiles[h->items[i].tile].terrain = h->items[i].now;
    h->drawn = 0;
}

int ps2_func_270BA0(ps2_object_t *self,
                    const ps2_building_terrain_view_t *view, int32_t terrain) {
    const ps2_terrain_update_view_t *updates;
    ps2_scn_map_t *map;
    int32_t x0, y0, x1, y1, changed = 0;
    uint8_t kind = (uint8_t)terrain;
    if(self == NULL || self->master == NULL || self->owner == NULL ||
       self->owner->registry == NULL || view == NULL ||
       terrain_storage(view->updates) < 0)
        return terrain_error("missing original building terrain services");
    updates = view->updates;
    map = updates->terrain->map;
    if(self->owner->registry->map != map)
        return terrain_error("building terrain view is not owner's original map");
    if(!isfinite(self->x) || !isfinite(self->y) ||
       !isfinite(self->master->f4C) || !isfinite(self->master->f50))
        return terrain_error("nonfinite original building terrain geometry");
    x0 = ps2_func_123350(self->x - self->master->f4C);
    y0 = ps2_func_123350(self->y - self->master->f50);
    x1 = ps2_func_123350((self->x + self->master->f4C) - 0.001f);
    y1 = ps2_func_123350((self->y + self->master->f50) - 0.001f);
    if(ps2_func_314DC0(&x0, &y0, &x1, &y1,
                       0, 0, map->width - 1, map->height - 1) < 0)
        return -1;
    for(int32_t row = y0; row <= y1; ++row) {
        for(int32_t col = x0; col <= x1; ++col) {
            ps2_scn_tile_t *tile = terrain_tile(updates, col, row);
            uint8_t previous;
            if(tile == NULL)
                return -1;
            previous = tile->terrain;
            if(kind != 27 && kind == previous)
                continue;
            if(kind == 27 && previous != 0 && previous != 12 && previous != 3 &&
               !(previous >= 7 && previous <= 9) && !(previous >= 29 && previous <= 31))
                continue;
            if(self->master->id == 109 && (col == x0 || col == x0 + 1) &&
               (row == y0 + 2 || row == y0 + 3))
                continue;
            tile->terrain = kind;
            if(self->owner->registry->hidden_ground != NULL &&
               self->owner->registry->hidden_ground->noting)
                note_ground(self->owner->registry->hidden_ground, (size_t)(tile - map->tiles),
                            previous, kind);
            ++ps2_navigation_source_version;
            tile->f18[3] = 1; /* DC: saved games store this tile */
            changed = 1;
        }
    }
    if(changed)
        return ps2_func_1CF9B0(updates, NULL, terrain_half(x0), terrain_half(y0),
                                terrain_half(x1), terrain_half(y1), terrain, 0, 0);
    return 1;
}

int ps2_func_270E30(ps2_object_t *self,
                    const ps2_building_terrain_view_t *view) {
    if(self == NULL)
        return terrain_error("missing original deferred terrain object");
    if(self->f15A == 0xFF)
        return 1;
    if(ps2_func_270BA0(self, view, self->f15A) < 0)
        return -1;
    self->f15A = 0xFF;
    return 1;
}

int ps2_func_270A20(ps2_object_t *self,
                    const ps2_building_terrain_view_t *view, int32_t terrain) {
    ps2_object_registry_t *world;
    ps2_object_player_t *current;
    int visible = 15;
    uint8_t kind = (uint8_t)terrain;
    if(self == NULL || self->master == NULL || view == NULL || view->updates == NULL)
        return terrain_error("missing original building terrain wrapper");
    if(view->updates->game_mode == 7 && self->master->id != 50)
        return 1;
    if(self->owner == NULL || self->owner->registry == NULL)
        return terrain_error("missing original building terrain owner world");
    world = self->owner->registry;
    if(world->players == NULL || world->current_player < 0 ||
       (size_t)world->current_player >= world->player_count ||
       world->players[world->current_player] == NULL)
        return terrain_error("missing original building terrain current player");
    /* The ground under a building changes for the player at the screen, when it
     * sees it. With one at each of two screens it would not be the same ground:
     * then it changes at once, as for its owner. */
    current = world->several_screens ? self->owner : world->players[world->current_player];
    if(kind == 8 && current != self->owner)
        terrain = 27;
    kind = (uint8_t)terrain;
    if(current != self->owner && kind != 1 && kind != 28 && kind != 14) {
        visible = ps2_func_1378C0(current->visibility,
                                  ps2_func_123350(self->x), ps2_func_123350(self->y));
        if(visible < 0)
            return -1;
        visible = (uint8_t)visible;
        if(visible != 15) {
            if((view->map_f8ECD != 0 && view->map_f8ECE == 0) ||
               (view->map_f8ECD == 0 && view->map_f8ECE == 0 && visible == 128))
                visible = 15;
        }
    }
    if(world->hidden_ground != NULL && world->several_screens) {
        const ps2_object_player_t *me = world->players[world->current_player];
        int result, seen = me == self->owner || kind == 1 || kind == 28 || kind == 14 ? 15 :
            ps2_func_1378C0(me->visibility, ps2_func_123350(self->x), ps2_func_123350(self->y));
        if(seen < 0)
            return -1;
        world->hidden_ground->noting = seen != 15; /* only what is drawn depends on it */
        result = ps2_func_270BA0(self, view, terrain);
        world->hidden_ground->noting = 0;
        return result;
    }
    if(visible == 15)
        return ps2_func_270BA0(self, view, terrain);
    if(view->deferred == NULL)
        return terrain_error("missing original object+15A deferred terrain byte");
    *view->deferred = (uint8_t)terrain;
    return 1;
}
