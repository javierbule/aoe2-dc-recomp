#include "ps2_object.h"
#include "ps2_action.h"
#include "ps2_action_factory.h"
#include "ps2_math.h"
#include "ps2_visibility.h"
#include "ps2_sound.h"
#include "ps2_sprite.h"
#include "genie_data.h"
#include "ps2_campaign.h"
#include "ps2_random.h"
#include "ps2_group.h"
#include "ps2_terrain.h"
#include "ps2_tribe.h"
#include "ps2_technology.h"

#include <math.h>
#include <stdio.h>
#ifdef _arch_dreamcast
#include <arch/arch.h>
#include <malloc.h>
#endif
#include <stdlib.h>
#include <string.h>

_Static_assert(PS2_OBJECT_MASTER_LIMIT == GENIE_MAX_UNITS, "master table capacity mismatch");

static int object_error(const char *service) {
    fprintf(stderr, "ps2 object: %s\n", service);
    return -1;
}

static int object_visibility_cell(const ps2_object_t *self, float x, float y,
                                   uint32_t **cell);
static int valid_registry(const ps2_object_registry_t *registry);

static int object_region_record(ps2_object_t *self, const ps2_object_region_view_t *view,
                                  ps2_region_state_t **record) {
    if(self == NULL || view == NULL || view->cache == NULL)
        return object_error("missing original object regional world/cache view");
    if(self->f60 == -1) {
        int32_t bank;
        if(self->master == NULL)
            return object_error("missing original regional object master");
        bank = self->master->terrain_effect_id;
        if(bank < 0 || (size_t)bank >= view->cost_bank_count || view->costs == NULL)
            return object_error("original object terrain cost bank outside native world");
        *record = ps2_func_3357B0(view->cache, view->costs[bank], view->cost_count, &self->f60);
        return *record == NULL ? -1 : 1;
    }
    *record = ps2_func_335920(view->cache, self->f60);
    if(*record != NULL)
        return 1;
    if(self->f60 < 0 || self->f60 >= view->cache->count)
        return 0;
    if(view->cache->items == NULL || view->cache->count > PS2_REGION_CACHE_SLOTS)
        return -1;
    return 0;
}

int ps2_func_269E50(ps2_object_t *self, const ps2_object_region_view_t *view,
                    int32_t x, int32_t y) {
    ps2_region_state_t *record;
    int result;
    if(x < 0 || y < 0)
        return 0;
    result = object_region_record(self, view, &record);
    return result <= 0 ? result : ps2_func_334FC0(&record->tiles, x, y);
}

int ps2_func_269F30(ps2_object_t *self, const ps2_object_region_view_t *view,
                    uint32_t first, uint32_t second) {
    ps2_region_state_t *record;
    int result = object_region_record(self, view, &record);
    return result <= 0 ? result : ps2_func_334710(&record->graph, first, second);
}

int ps2_func_269FF0(ps2_object_t *self, const ps2_object_region_view_t *view) {
    ps2_region_state_t *record;
    int32_t x, y;
    int result = object_region_record(self, view, &record);
    if(result <= 0)
        return result;
    x = ps2_func_123350(self->x);
    y = ps2_func_123350(self->y);
    return ps2_func_334FC0(&record->tiles, x, y);
}

static int object_terrain_cost_mask(const ps2_object_t *self,
                                      const ps2_object_point_query_view_t *view) {
    int32_t bank;
    if(self == NULL || self->master == NULL || self->owner == NULL ||
       self->owner->registry == NULL || view == NULL || view->terrain_tables == NULL)
        return object_error("missing original motion owner/world/terrain costs");
    bank = self->master->terrain_effect_id;
    if(bank < 0 || (size_t)bank >= GENIE_TERRAIN_TABLE_COUNT)
        return object_error("original motion terrain cost bank outside native world");
    return ps2_func_1EE540(view->terrain_tables->costs[bank], GENIE_TERRAIN_COST_COUNT);
}

static int object_point_clearance(const ps2_object_t *self,
                    const ps2_object_point_query_view_t *view,
                    const int32_t *ids, int32_t id_count, int list_query, float x, float y) {
    int32_t ix = ps2_func_123350(x), iy = ps2_func_123350(y);
    ps2_obstruction_view_t *obstructions;
    const ps2_obstruction_grid_t *grid;
    ps2_object_point_workspace_t *workspace;
    size_t index;
    int mask;
    if(ix < 0 || iy < 0)
        return 0;
    if(view == NULL || view->obstructions == NULL || view->obstructions->grid == NULL)
        return object_error("missing original point-clearance obstruction manager/grid");
    obstructions = view->obstructions;
    grid = obstructions->grid;
    if(grid->width < 1 || grid->width > 200 || grid->height < 1 || grid->height > 200)
        return object_error("invalid original point-clearance map extent");
    if(ix >= grid->width || iy >= grid->height)
        return 0;
    mask = object_terrain_cost_mask(self, view);
    if(mask < 0)
        return -1;
    index = (size_t)iy * (size_t)grid->width + (size_t)ix;
    if(grid->tiles == NULL || index >= grid->tile_count)
        return object_error("missing original point-clearance obstruction tile word");
    if((((uint32_t)mask ^ 0xFFu) & grid->tiles[index]) != 0)
        return 0;
    if(ps2_func_1EE8F0(obstructions, 1, self->master->size_x) < 0)
        return -1;
    workspace = view->workspace;
    if(!list_query || ids == NULL || id_count <= 0) {
        int32_t *own_id;
        if(workspace == NULL)
            return object_error("missing shared point-clearance result workspace");
        own_id = list_query ? &workspace->list_excluded_id : &workspace->excluded_id;
        *own_id = self->id;
        ids = own_id;
        id_count = 1;
    }
    if(ps2_func_1EE850(obstructions, 1, ids, id_count) < 0)
        return -1;
    if(workspace == NULL)
        return object_error("missing shared point-clearance result workspace");
    if(ps2_func_1EF900(obstructions, 0x20, &workspace->count, workspace->records,
                        25, sizeof(workspace->records) / sizeof(*workspace->records),
                        -2, NULL, 0, x, y, 0.0f, 0.0f) < 0)
        return -1;
    if(ps2_func_1EE8F0(obstructions, 0, 0.0f) < 0)
        return -1;
    return workspace->count <= 0;
}

int ps2_func_1DD7E0(const ps2_object_t *self,
                    const ps2_object_point_query_view_t *view, float x, float y) {
    return object_point_clearance(self, view, NULL, 0, 0, x, y);
}

int ps2_func_1DD980(const ps2_object_t *self,
                    const ps2_object_point_query_view_t *view,
                    const int32_t *ids, int32_t id_count, float x, float y) {
    return object_point_clearance(self, view, ids, id_count, 1, x, y);
}

int ps2_func_14AEF0(const ps2_object_t *self,
                    const ps2_object_point_query_view_t *view, float x, float y) {
    (void)self;
    (void)view;
    (void)x;
    (void)y;
    return 0;
}

static float object_segment_coordinate(float value, int32_t extent) {
    if(value < 0.0f)
        return 0.0f;
    return value < (float)extent ? value : (float)extent - 0.1f;
}

int ps2_func_1DB890(const ps2_object_t *self,
                    const ps2_object_segment_query_view_t *view,
                    const float start[3], const float end[3],
                    const int32_t *ids, int32_t id_count,
                    float radius_factor, int32_t temporaries) {
    const ps2_object_point_query_view_t *point;
    ps2_object_point_workspace_t *workspace;
    ps2_obstruction_view_t *obstructions;
    float x0, y0, x1, y1;
    int mask;
    if(self == NULL)
        return 1;
    if(view == NULL || view->point == NULL || view->point->workspace == NULL)
        return object_error("missing shared original segment-query workspace");
    point = view->point;
    workspace = point->workspace;
    workspace->count = 0;
    workspace->hit_count = 0;
    obstructions = point->obstructions;
    if(ps2_func_1EE8C0(obstructions, workspace->hits, &workspace->hit_count, 25) < 0)
        return -1;
    if(ids == NULL || id_count <= 0) {
        workspace->segment_excluded_id = self->id;
        ids = &workspace->segment_excluded_id;
        id_count = 1;
    }
    if(ps2_func_1EE850(obstructions, 1, ids, id_count) < 0)
        return -1;
    if(self->master == NULL)
        return object_error("missing original segment-query master");
    if(ps2_func_1EE8F0(obstructions, 1, self->master->size_x * radius_factor) < 0)
        return -1;
    if(start == NULL || end == NULL || view->game_map == NULL)
        return object_error("missing original segment-query endpoints/game map");
    x0 = object_segment_coordinate(start[0], view->game_map->width);
    y0 = object_segment_coordinate(start[2], view->game_map->height);
    x1 = object_segment_coordinate(end[0], view->game_map->width);
    y1 = object_segment_coordinate(end[2], view->game_map->height);
    mask = object_terrain_cost_mask(self, point);
    if(mask < 0)
        return -1;
    if((uint8_t)temporaries == 1 &&
       ps2_func_1EE350(obstructions, mask, x0, y0, x1, y1) < 0)
        return -1;
    if(ps2_func_1EF900(obstructions, 0x10, &workspace->count, workspace->records,
                        25, sizeof(workspace->records) / sizeof(*workspace->records),
                        -2, NULL, 0, x0, y0, x1, y1) < 0)
        return -1;
    if(ps2_func_1EE8F0(obstructions, 0, 0.0f) < 0)
        return -1;
    if((uint8_t)temporaries == 1 && ps2_func_1EE070(obstructions) < 0)
        return -1;
    return 1;
}

int ps2_func_1DBB80(ps2_object_ignore_workspace_t *workspace) {
    if(workspace == NULL)
        return object_error("missing shared original ignored-ID workspace");
    workspace->count = 0;
    return 1;
}

static int object_ignore_append(ps2_object_ignore_workspace_t *workspace, int16_t id) {
    if(workspace->count < 0 || workspace->ids == NULL ||
       (size_t)workspace->count >= workspace->id_slots)
        return object_error("original ignored-ID append outside borrowed backing");
    workspace->ids[workspace->count++] = id;
    return 1;
}

int ps2_func_1DBB90(const ps2_object_t *self, ps2_object_ignore_workspace_t *workspace) {
    if(self == NULL)
        return 0;
    if(workspace == NULL)
        return object_error("missing shared original ignored-ID workspace");
    if(workspace->count >= 128)
        return 0;
    if(object_ignore_append(workspace, self->id) < 0)
        return -1;
    if(self->pool_type != 80)
        return 1;
    for(unsigned i = 0; i < 4; ++i) {
        if(self->child[i] == NULL)
            continue;
        if(object_ignore_append(workspace, self->child[i]->id) < 0)
            return -1;
        if(workspace->count >= 128)
            return 0;
    }
    return 1;
}

ps2_object_t *ps2_func_1DBE50(ps2_object_t *self) {
    return self != NULL && self->pool_type == 80 && self->f130 != NULL ? self->f130 : self;
}

static float object_vector_length(const float vector[3]) {
    volatile float xx = vector[0] * vector[0];
    volatile float yy = vector[1] * vector[1];
    volatile float zz = vector[2] * vector[2];
    volatile float xy = xx + yy;
    float squared = xy + zz;
    return sqrtf(squared);
}

static void object_normalize_vector(ps2_object_vector_t *vector) {
    float components[3] = {vector->x, vector->y, vector->z};
    float length = object_vector_length(components);
    vector->x /= length;
    vector->y /= length;
    vector->z /= length;
}

int ps2_func_13B5A0(const ps2_object_t *self) {
    (void)self;
    return 0;
}

int ps2_func_1E0270(const ps2_object_t *self) {
    if(self == NULL)
        return object_error("missing original moving obstruction gate object");
    return self->fBC != NULL && !(object_vector_length(self->fBC->vectors[0]) <= 0.0f);
}

int ps2_func_13AF70(const ps2_object_t *self, uint8_t *state) {
    if(self == NULL || state == NULL || self->fCC == NULL)
        return object_error("missing original action-state object/list/output");
    if(self->fCC->head == NULL) {
        *state = 0;
        return 1;
    }
    ps2_action_state_t *action = self->fCC->head->action;
    if(action == NULL)
        return object_error("missing original action-state head payload");
    *state = action->f0C;
    return 1;
}

int ps2_func_1DEAD0(const ps2_object_t *self) {
    uint8_t state;
    if(self == NULL || self->vtable == NULL || self->vtable->get_action_state == NULL)
        return object_error("unbound original path-ignore action-state vt+14C");
    int result = self->vtable->get_action_state(self, &state);
    if(result != 1)
        return result < 0 ? -1 : object_error("invalid original action-state getter status");
    if(state == 6 || state == 7)
        return 0;
    return ps2_func_26AD20(self, 0x40);
}

int ps2_func_151F80(const ps2_object_t *self) {
    (void)self;
    return 0;
}

int ps2_func_150420(const ps2_object_t *self, uint8_t *state) {
    (void)self;
    if(state == NULL)
        return object_error("missing original base action-state output");
    *state = 0;
    return 1;
}

int ps2_func_2030D0(const ps2_object_player_t *self, int32_t attempt) {
    if(self == NULL)
        return object_error("missing original movement search-attempt player");
    if(self->motion_f08 != -1 && self->motion_f08 < attempt)
        return 1;
    if(self->motion_f04 == -1)
        return 1;
    return self->motion_f0C < self->motion_f04;
}

int ps2_func_203120(ps2_object_player_t *self) {
    if(self == NULL)
        return object_error("missing original movement search-count player");
    uint32_t count = (uint32_t)self->motion_f0C + 1u;
    memcpy(&self->motion_f0C, &count, sizeof(count));
    return 1;
}

int32_t ps2_func_1E2790(const ps2_object_t *self,
                        const ps2_object_point_workspace_t *workspace,
                        float point[3], float vector_scratch[3]) {
    const float epsilon = 1.0e-7f;
    float current[3];
    int32_t adjusted = 0;
    if(point == NULL || workspace == NULL)
        return object_error("missing original candidate point/shared workspace");
    memcpy(current, point, sizeof(current));
    for(int32_t index = 0; index < workspace->count; ++index) {
        ps2_obstruction_record_t *record;
        ps2_object_t *object;
        float own_low[2], own_high[2], other_low[2], other_high[2];
        float origin[3], delta[3], length, speed;
        ps2_object_vector_t position_x, position_y;
        float separation_x, separation_y, weight_x = 0.0f, weight_y = 0.0f, fraction;
        if(self == NULL || self->master == NULL)
            return object_error("missing original candidate object/master");
        own_low[0] = current[0] - self->master->size_x;
        own_low[1] = current[2] - self->master->size_y;
        own_high[0] = current[0] + self->master->size_x;
        own_high[1] = current[2] + self->master->size_y;
        if((size_t)index >= sizeof(workspace->records) / sizeof(workspace->records[0]) ||
           workspace->records[index] == NULL)
            return object_error("missing original candidate record backing");
        record = workspace->records[index];
        if(record->object == NULL)
            continue;
        if(self->owner == NULL ||
           (record->object->id >= 0 && !valid_registry(self->owner->registry)))
            return object_error("missing original candidate owner/world registry");
        object = ps2_func_1DBE50(ps2_func_332E60(self->owner->registry, record->object->id));
        if(object == NULL)
            continue;
        if(object->vtable == NULL || object->vtable->speed == NULL)
            return object_error("unbound original candidate object vt+114");
        if(object->vtable->speed(object, &speed) < 0)
            return -1;
        if(!(speed <= 0.0f))
            continue;
        if(object->master == NULL)
            return object_error("missing original stationary candidate master");
        other_low[0] = object->x - object->master->size_x;
        other_low[1] = object->y - object->master->size_y;
        other_high[0] = object->x + object->master->size_x;
        other_high[1] = object->y + object->master->size_y;
        if(index > 0 && (own_high[0] < other_low[0] || own_high[1] < other_low[1] ||
                        !(own_low[0] <= other_high[0]) || !(own_low[1] <= other_high[1])))
            continue;
        origin[0] = self->f90;
        origin[1] = self->f94;
        origin[2] = self->f98;
        if(ps2_func_315110(delta, current, origin, vector_scratch) < 0)
            return -1;
        length = object_vector_length(delta);
        if(length < epsilon) {
            origin[0] = self->f90;
            origin[1] = self->f94;
            origin[2] = self->f98;
            memcpy(point, origin, sizeof(origin));
            return adjusted;
        }
        if(object->vtable == NULL || object->vtable->get_position == NULL)
            return object_error("unbound original candidate first vt+220");
        if(object->vtable->get_position(object, &position_x) < 0)
            return -1;
        separation_x = self->f90 < position_x.x ? own_high[0] - other_low[0] :
                                                other_high[0] - own_low[0];
        if(object->vtable == NULL || object->vtable->get_position == NULL)
            return object_error("unbound original candidate second vt+220");
        if(object->vtable->get_position(object, &position_y) < 0)
            return -1;
        separation_y = self->f98 < position_y.z ? own_high[1] - other_low[1] :
                                                other_high[1] - own_low[1];
        if(!(delta[0] <= 0.0f)) {
            volatile float product = length * separation_x;
            weight_x = product / fabsf(delta[0]);
        }
        if(!(delta[2] <= 0.0f)) {
            volatile float product = length * separation_y;
            weight_y = product / fabsf(delta[2]);
        }
        if(weight_x < epsilon && weight_y < epsilon)
            continue;
        /* Ordered epsilon comparisons preserve the distinct equality branch. */
        if(!(weight_x < weight_y && !(weight_x <= epsilon))) {
            if(!(weight_y < epsilon)) {
                if(weight_y <= epsilon)
                    continue;
                weight_x = weight_y;
            }
        }
        fraction = weight_x / length;
        ++adjusted;
        if(fraction <= 0.0f) {
            current[0] = self->f90;
            current[1] = self->f94;
            current[2] = self->f98;
        } else {
            volatile float x = delta[0] * fraction;
            volatile float y = delta[2] * fraction;
            current[0] = current[0] - x;
            current[2] = current[2] - y;
        }
        if(ps2_func_315110(delta, point, current, vector_scratch) < 0)
            return -1;
        if(object_vector_length(delta) < epsilon)
            break;
    }
    if(adjusted > 0)
        memcpy(point, current, sizeof(current));
    return adjusted;
}

static int object_path_segment(const ps2_path_node_t *node, int32_t first,
                                  int32_t last, float segment[4]) {
    float first_x[3], first_z[3], last_x[3], last_z[3];
    /* The original fetches each endpoint twice into distinct scratch vectors. */
    if(ps2_func_1FD4E0(first_x, node, first) < 0 ||
       ps2_func_1FD4E0(first_z, node, first) < 0 ||
       ps2_func_1FD4E0(last_x, node, last) < 0 ||
       ps2_func_1FD4E0(last_z, node, last) < 0)
        return -1;
    segment[0] = first_x[0];
    segment[1] = first_z[2];
    segment[2] = last_x[0];
    segment[3] = last_z[2];
    return 1;
}

int ps2_func_1DBC70(const ps2_object_t *self,
                    const ps2_object_point_query_view_t *view, ps2_path_node_t *node) {
    ps2_obstruction_view_t *obstructions;
    int32_t first = 0, last = 2;
    int mask;
    if(self == NULL || node == NULL || (int8_t)node->f20 < 3)
        return 1;
    if(view == NULL || view->workspace == NULL)
        return object_error("missing shared original smoothing workspace");
    view->workspace->smoothing_excluded_id = self->id;
    obstructions = view->obstructions;
    if(ps2_func_1EE850(obstructions, 1, &view->workspace->smoothing_excluded_id, 1) < 0)
        return -1;
    if(self->master == NULL)
        return object_error("missing original smoothing master");
    if(ps2_func_1EE8F0(obstructions, 1, self->master->size_x) < 0)
        return -1;
    mask = object_terrain_cost_mask(self, view);
    if(mask < 0)
        return -1;
    while(last < (int8_t)node->f20) {
        float segment[4];
        int blocked;
        if(object_path_segment(node, first, last, segment) < 0 ||
           ps2_func_1EE350(obstructions, mask, segment[0], segment[1], segment[2], segment[3]) < 0 ||
           object_path_segment(node, first, last, segment) < 0)
            return -1;
        blocked = ps2_func_1EE910(obstructions, 0x40, -2, NULL, 0,
                                   segment[0], segment[1], segment[2], segment[3]);
        if(blocked < 0)
            return -1;
        if((uint8_t)blocked == 1) {
            ++first;
            ++last;
        } else if(ps2_func_1FD6F0(node, first + 1) < 0) {
            return -1;
        }
    }
    if(ps2_func_1EE8F0(obstructions, 0, 0.0f) < 0)
        return -1;
    return ps2_func_1EE070(obstructions);
}

static float object_perimeter_random(float doubled, float radius, float center) {
    volatile float product = doubled * (float)ps2_func_1AAB30();
    float offset = product / 32767.0f;
    offset = offset - radius;
    return center + offset;
}

int ps2_func_2699A0(ps2_object_t *self, const ps2_object_perimeter_view_t *view,
                    int32_t region, float *x, float *y, const ps2_object_t *candidate,
                    float center_x, float center_y, float radius_x, float radius_y) {
    const ps2_terrain_placement_t *placement;
    float doubled_x, doubled_y, extent_x, extent_y, left, right, top, bottom;
    if(view == NULL || view->placement == NULL || view->placement->master == NULL ||
       x == NULL || y == NULL)
        return object_error("missing original perimeter master/output storage");
    placement = view->placement;
    doubled_x = 2.0f * radius_x;
    doubled_y = 2.0f * radius_y;
    extent_x = radius_x + (0.01f + placement->master->size_x);
    extent_y = radius_y + (0.01f + placement->master->size_y);
    left = -extent_x + center_x;
    right = extent_x + center_x;
    top = extent_y + center_y;
    bottom = -extent_y + center_y;
    for(int attempt = 0; attempt < 50; ++attempt) {
        float current_x, current_y;
        const ps2_scn_map_t *map;
        int result;
        switch((ps2_func_1AAB30() * 4) / 32767) {
        case 0:
            *x = right;
            *y = object_perimeter_random(doubled_y, radius_y, center_y);
            break;
        case 1:
            *x = left;
            *y = object_perimeter_random(doubled_y, radius_y, center_y);
            break;
        case 2:
            *y = top;
            *x = object_perimeter_random(doubled_x, radius_x, center_x);
            break;
        case 3:
            *y = bottom;
            *x = object_perimeter_random(doubled_x, radius_x, center_x);
            break;
        }
        current_x = *x;
        if(current_x < 0.0f)
            continue;
        current_y = *y;
        if(current_y < 0.0f)
            continue;
        if(self == NULL || self->owner == NULL || self->owner->registry == NULL ||
           self->owner->registry->map == NULL)
            return object_error("missing original perimeter owner/world/map");
        map = self->owner->registry->map;
        if(!(current_x < (float)map->width) || !(current_y < (float)map->height))
            continue;
        if(region != -1) {
            int32_t ix = ps2_func_123350(current_x), iy = ps2_func_123350(current_y);
            result = ps2_func_269E50(self, view->regions, ix, iy);
            if(result < 0)
                return -1;
            result = (uint8_t)result;
            if(result != region) {
                result = ps2_func_269F30(self, view->regions,
                                        (uint32_t)result, (uint8_t)region);
                if(result < 0)
                    return -1;
                if(result == 0)
                    continue;
            }
        }
        if(placement->check == NULL)
            return object_error("unbound original perimeter master vt+3C");
        result = placement->check(view->terrain, placement, self->owner, *x, *y,
                                   NULL, 1, 1, 1, 0, 1, 1, NULL, 0, self);
        if(result < 0)
            return -1;
        if((uint8_t)result != 0)
            continue;
        if(candidate == NULL || candidate->vtable == NULL || candidate->vtable->can_occupy == NULL)
            return object_error("unbound original perimeter object vt+12C");
        result = candidate->vtable->can_occupy(candidate, view->point, *x, *y);
        if(result < 0)
            return -1;
        if(result != 0)
            return 1;
    }
    return 0;
}

void ps2_func_2697B0(ps2_object_t *self, float x, float y, float z) {
    self->x = x;
    self->y = y;
    self->z = z;
}

int ps2_func_1392B0_behavior(const ps2_object_t *self, ps2_behavior_slot_t **slot) {
    if(self == NULL || slot == NULL)
        return object_error("invalid func_1392B0 object/behavior output");
    *slot = self->fC8;
    return 1;
}

int ps2_func_144D00_behavior(const ps2_object_t *self, ps2_behavior_slot_t **slot) {
    (void)self;
    if(slot == NULL)
        return object_error("missing func_144D00 behavior output");
    *slot = NULL;
    return 1;
}

static const ps2_terrain_placement_t *object_member_placement(
    const ps2_object_member_placement_view_t *view, const ps2_object_master_t *master) {
    for(size_t i = 0; i < view->placement_count; ++i)
        if(view->placements[i] != NULL && view->placements[i]->master == master)
            return view->placements[i];
    return NULL;
}

int ps2_func_2697C0(ps2_object_t *self, const ps2_object_member_placement_view_t *view,
                    int32_t region) {
    float center_x[32], center_y[32], radius_x[32], radius_y[32];
    int32_t depth = 1, remaining;
    uint8_t placed = 0;
    int result;
    if(self == NULL || view == NULL || self->master == NULL ||
       (view->placement_count != 0 && view->placements == NULL))
        return object_error("missing original member placement object/view");
    center_x[1] = self->x;
    center_y[1] = self->y;
    radius_x[1] = self->master->size_x;
    radius_y[1] = self->master->size_y;
    result = ps2_func_268500(self);
    if(result <= 0)
        return result;
    remaining = ps2_func_268530(self);
    if(remaining < 0)
        return -1;
    for(--remaining; remaining >= 0; --remaining) {
        ps2_object_t *member = ps2_func_268590(self, remaining);
        while(depth > 0) {
            ps2_object_perimeter_view_t perimeter = {
                .terrain = view->terrain, .regions = view->regions, .point = view->point
            };
            ps2_behavior_slot_t *slot;
            float height;
            if(member == NULL || member->master == NULL)
                return object_error("missing original member/master");
            perimeter.placement = object_member_placement(view, member->master);
            if(perimeter.placement == NULL)
                return object_error("unbound original member master vt+3C");
            if(view->search_x == NULL || view->search_y == NULL)
                return object_error("missing original member search scratch");
            result = ps2_func_2699A0(self, &perimeter, region, view->search_x, view->search_y, member,
                                     center_x[depth], center_y[depth],
                                     radius_x[depth], radius_y[depth]);
            if(result < 0)
                return -1;
            if(result == 0) {
                --depth;
                continue;
            }
            float x = *view->search_x, y = *view->search_y;
            ps2_func_2697B0(member, self->x, self->y, self->z);
            if(member->vtable == NULL || member->vtable->detach == NULL)
                return object_error("unbound original member vt+E8");
            if(member->vtable->detach(member) < 0)
                return -1;
            if(member->vtable == NULL || member->vtable->move == NULL)
                return object_error("unbound original member vt+44");
            if(member->vtable->move(member, view->motion, x, y, self->z, &height) < 0)
                return -1;
            if(member->vtable == NULL || member->vtable->get_behavior == NULL)
                return object_error("unbound original member vt+164");
            if(member->vtable->get_behavior(member, &slot) < 0)
                return -1;
            if(slot != NULL) {
                if(member->vtable == NULL || member->vtable->get_behavior == NULL)
                    return object_error("unbound original member second vt+164");
                if(member->vtable->get_behavior(member, &slot) < 0)
                    return -1;
                if(slot == NULL || slot->state == NULL)
                    return object_error("missing original member behavior state");
                slot->state->f154 = x;
                slot->state->f158 = y;
            }
            ++placed;
            if(depth < 29) {
                ++depth;
                center_x[depth] = x;
                center_y[depth] = y;
                if(member->master == NULL)
                    return object_error("missing original placed member master");
                radius_x[depth] = member->master->size_x;
                radius_y[depth] = member->master->size_y;
            }
            break;
        }
    }
    return placed;
}

int ps2_func_202B90(const ps2_object_player_t *self, int32_t player) {
    if(self == NULL)
        return object_error("missing func_202B90 original player");
    if(player == self->number)
        return 1;
    if(player <= 0)
        return 0;
    if(self->registry == NULL || self->registry->player_count > INT16_MAX)
        return object_error("missing/invalid func_202B90 original world player count");
    if((size_t)player >= self->registry->player_count)
        return 0;
    if(self->diplomacy == NULL || (size_t)player >= self->diplomacy_count)
        return object_error("missing func_202B90 original diplomacy byte");
    return self->diplomacy[player] == 0;
}

int ps2_func_202B20(const ps2_object_player_t *self, int32_t player) {
    if(self == NULL)
        return object_error("missing func_202B20 original player");
    if(player == self->number || player <= 0)
        return 0;
    if(self->registry == NULL || self->registry->player_count > INT16_MAX)
        return object_error("missing/invalid func_202B20 original world player count");
    if((size_t)player >= self->registry->player_count)
        return 0;
    if(self->diplomacy == NULL || (size_t)player >= self->diplomacy_count)
        return object_error("missing func_202B20 original diplomacy byte");
    return self->diplomacy[player] == 3;
}

int ps2_func_205920(const ps2_object_player_t *self, int32_t player) {
    if(self == NULL || self->diplomacy == NULL || player < 0 ||
       (size_t)player >= self->diplomacy_count)
        return object_error("missing func_205920 original diplomacy byte");
    return self->diplomacy[player];
}

int ps2_func_205930(ps2_object_player_t *self, int32_t player, uint32_t stance) {
    uint8_t relation = (uint8_t)stance;
    if(self == NULL || self->diplomacy == NULL || player < 0 ||
       player >= PS2_PLAYER_RELATION_COUNT || (size_t)player >= self->diplomacy_count)
        return object_error("invalid func_205930 diplomacy storage/index");
    self->diplomacy[player] = relation;
    self->diplomacy_stances[player] =
        player == 0 ? 0 : player == self->number ? 1 :
        relation == 0 ? 2 : relation == 1 ? 3 : 4;
    for(int32_t i = 0; i < self->objects.count; ++i) {
        ps2_object_t *object;
        if(self->objects.items == NULL || i >= self->objects.capacity)
            return object_error("invalid func_205930 live object list");
        object = self->objects.items[i];
        if(object == NULL || object->vtable == NULL ||
           object->vtable->diplomacy_changed == NULL)
            return object_error("missing func_205930 object vt+A4");
        if(object->vtable->diplomacy_changed(object, player, relation) < 0)
            return -1;
    }
    return 1;
}

static int diplomacy_eject(ps2_object_t *building, ps2_object_t *unit,
                            const ps2_object_diplomacy_view_t *view) {
    if(view == NULL || view->eject == NULL)
        return object_error("missing original diplomacy26F590 eject service");
    if(view->eject(building, unit, -1.0f, -1.0f) < 0)
        return -1;
    if(unit->f1C != NULL) {
        if(unit->vtable == NULL || unit->vtable->detach == NULL)
            return object_error("missing original diplomacy object vt+E8");
        if(unit->vtable->detach(unit) < 0)
            return -1;
        if(unit->vtable == NULL || unit->vtable->state7 == NULL)
            return object_error("missing original diplomacy object vt+7C");
        if(unit->vtable->state7(unit) < 0)
            return -1;
    }
    return 1;
}

int ps2_func_278590(ps2_object_t *self, const ps2_object_diplomacy_view_t *view,
                    int32_t player, uint8_t stance) {
    ps2_object_t *parent;
    if(self == NULL)
        return object_error("missing func_278590 object");
    parent = self->f1C;
    if(stance == 0 || parent == NULL)
        return 1;
    if(parent->owner == NULL)
        return object_error("missing func_278590 attached owner");
    if(parent->owner->number != player)
        return 1;
    if(parent->master == NULL)
        return object_error("missing func_278590 attached master");
    if(parent->master->type != 80)
        return 1;
    return diplomacy_eject(parent, self, view);
}

int ps2_func_26F910(ps2_object_t *self, const ps2_object_diplomacy_view_t *view,
                    int32_t player, uint8_t stance) {
    int count;
    if(ps2_func_278590(self, view, player, stance) < 0)
        return -1;
    if(stance == 0)
        return 1;
    count = ps2_func_268530(self);
    if(count < 0)
        return -1;
    for(int i = count - 1; i >= 0; --i) {
        ps2_object_t *unit = ps2_func_268590(self, i);
        if(unit == NULL || unit->owner == NULL)
            return object_error("missing func_26F910 contained unit/owner");
        if(unit->owner->number == player && diplomacy_eject(self, unit, view) < 0)
            return -1;
    }
    return 1;
}

static int garrison_capacity_query(ps2_object_t *self,
                                    const ps2_object_garrison_query_view_t *view) {
    int32_t result;
    if(view == NULL || view->capacity == NULL)
        return object_error("unbound func_278990 object vt+E0");
    if(view->capacity(self, &result) < 0)
        return -1;
    return (uint8_t)result == 1;
}

int ps2_func_278990(ps2_object_t *self, ps2_object_player_t *current,
                    int32_t master_id, int32_t allied,
                    const ps2_object_garrison_query_view_t *view) {
    ps2_object_t *building;
    const ps2_object_master_t *selected, *master;
    ps2_object_player_t *owner;
    uint8_t mask;
    int result;
    if(current == NULL)
        return 0;
    if(self == NULL || (owner = self->owner) == NULL)
        return object_error("missing func_278990 object/owner");
    if(current != owner) {
        if(allied != 1)
            return 0;
        if(owner->vtable == NULL || owner->vtable->is_ally == NULL ||
           current->vtable == NULL || current->vtable->is_ally == NULL)
            return object_error("unbound func_278990 reciprocal player vt+24");
        result = owner->vtable->is_ally(owner, current->number);
        if(result < 0)
            return -1;
        if(result != 1)
            return 0;
        result = current->vtable->is_ally(current, owner->number);
        if(result <= 0)
            return result;
    }
    if(self->state != 2)
        return 0;
    if(self->master == NULL || current->master == NULL || master_id < 0 ||
       (size_t)master_id >= current->master_count ||
       (selected = current->master[master_id]) == NULL)
        return object_error("missing func_278990 selected private master");
    if(selected->type != 70)
        return 0;
    if(self->master->unit_class == 20) {
        result = ps2_func_314550(owner->registry, current->number, master_id, 3, 20);
        return result == 1 ? garrison_capacity_query(self, view) : result;
    }
    if(self->master->type != 80)
        return 0;
    building = self->f130 != NULL ? self->f130 : self;
    if((master = building->master) == NULL || view == NULL ||
       view->minimum_health_fraction == NULL)
        return object_error("missing func_278990 building/health threshold");
    if(!(*view->minimum_health_fraction * (float)master->hitpoints <
         building->hitpoints) || master->f01 == 0)
        return 0;
    result = ps2_func_314550(owner->registry, current->number, master_id, 3, 3);
    if(result != 1)
        return result;
    switch(selected->unit_class) {
    case 43: case 42: case 18: mask = 8; break;
    case 19: case 4: mask = 1; break;
    case 36: case 57: case 47: case 12: mask = 4; break;
    case 44: case 0: case 56: case 46: case 45: case 6: case 50:
        mask = 2; break;
    default: return 0;
    }
    if((master->f1A8 & mask) == 0)
        return 0;
    return garrison_capacity_query(building, view);
}

int ps2_func_271500(const ps2_object_t *self, int32_t player) {
    const ps2_object_player_t *owner, *other;
    const ps2_object_registry_t *world;
    int32_t owner_number;
    int result;
    if(self == NULL || self->master == NULL)
        return object_error("missing func_271500 original building/master");
    if(self->master->unit_class != 39 || self->master->f1A2 == -1)
        return 0;
    result = ps2_func_26AD20(self, 0x2000);
    if(result < 0)
        return -1;
    if(result)
        return 0;
    owner = self->owner;
    if(owner == NULL || owner->vtable == NULL || owner->vtable->is_ally == NULL)
        return object_error("unbound func_271500 owner player vt+24");
    result = owner->vtable->is_ally(owner, player);
    if(result <= 0)
        return result;
    owner = self->owner;
    if(owner == NULL || owner->registry == NULL)
        return object_error("func_271500 player callback removed original owner/world");
    world = owner->registry;
    owner_number = owner->number;
    if(player < 0 || (size_t)player >= world->player_count || world->players == NULL)
        return object_error("func_271500 original player outside native world");
    other = world->players[player];
    if(other == NULL || other->vtable == NULL || other->vtable->is_ally == NULL)
        return object_error("unbound func_271500 reciprocal player vt+24");
    result = other->vtable->is_ally(other, owner_number);
    return result < 0 ? -1 : result != 0;
}

int ps2_object_building_draw_visible(const ps2_object_t *self,
                                     const ps2_object_player_t *current) {
    if(self == NULL)
        return object_error("missing original building draw object");
    if(self->state != 0 || self->construction != 0.0f)
        return 1;
    if(current == NULL || self->owner == NULL || self->owner->vtable == NULL ||
       self->owner->vtable->is_ally == NULL)
        return object_error("missing original building draw owner/current player");
    int allied = self->owner->vtable->is_ally(self->owner, current->number);
    if(allied <= 0)
        return allied;
    if(self->owner == NULL || current->vtable == NULL || current->vtable->is_ally == NULL)
        return object_error("missing original reciprocal building draw player");
    allied = current->vtable->is_ally(current, self->owner->number);
    return allied < 0 ? -1 : allied != 0;
}

int ps2_object_draw_plan(const ps2_object_t *self,
                          const ps2_object_player_t *current,
                          uint8_t tile_visibility, ps2_object_draw_plan_t *out) {
    if(self == NULL || self->master == NULL || current == NULL || out == NULL)
        return object_error("missing original object draw plan bindings");
    const ps2_object_master_t *master = self->master;
    ps2_object_draw_plan_t plan = {0};
    int force_visible = 0, force_explored = 0;
    if(tile_visibility != 0x0F && master->type >= 0x32 && self->fC6 != 0) {
        if((self->fF4 & current->fog_visible_mask) != 0)
            force_visible = 1;
        else if((self->fF4 & current->fog_explored_mask) != 0)
            force_explored = 1;
    }
    if(master->unit_class == 0x22)
        force_visible = 1;
    if((tile_visibility == 0x0F || force_visible) && master->f57 != 3) {
        if(self->owner == NULL)
            return object_error("missing original visible draw owner");
        plan.sprite = plan.selection = 1;
        plan.color = self->owner->color;
        plan.clear_queue_mask = tile_visibility != 0x0F;
        plan.visibility = 0x0F;
    } else if(tile_visibility == 0x80 || force_explored) {
        plan.visibility = 0x80;
        if(master->f57 == 3) {
            if(self->owner == NULL || self->owner->number < 0 ||
               self->owner->number >= PS2_PLAYER_RELATION_COUNT)
                return object_error("original ghost draw owner outside relation row");
            if(current->relations[self->owner->number] != 0) {
                plan.sprite = plan.selection = 1;
                plan.color = self->ghost_color;
            }
        } else if(master->f57 != 0) {
            if(self->owner == NULL)
                return object_error("missing original explored draw owner");
            plan.sprite = plan.selection = 1;
            plan.color = self->owner->color;
        } else {
            plan.selection = self->f36 != 0;
        }
    }
    *out = plan;
    return 1;
}

static const ps2_map_objects_t *object_neighbor_map(const ps2_object_t *self,
                                                     const ps2_object_neighbor_view_t *view) {
    if(self == NULL || self->owner == NULL || self->owner->registry == NULL ||
       self->owner->registry->map == NULL || view == NULL || view->maps == NULL) {
        object_error("missing original neighbor owner/world/map bindings");
        return NULL;
    }
    for(size_t i = 0; i < view->map_count; ++i) {
        const ps2_map_objects_t *map = view->maps[i];
        if(map != NULL && map->map == self->owner->registry->map) {
            if(map->map->width < 1 || map->map->width > 200 ||
               map->map->height < 1 || map->map->height > 200) {
                object_error("original neighbor map outside native extent");
                return NULL;
            }
            return map;
        }
    }
    object_error("original neighbor world map has no native spatial sidecar");
    return NULL;
}

int ps2_func_26E230(ps2_object_t *self, const ps2_object_neighbor_view_t *view,
                    ps2_object_t *neighbors[8]) {
    static const int8_t steps[8][2] = {
        {0, -1}, {0, 1}, {-1, 0}, {1, 0},
        {-1, -1}, {1, -1}, {-1, 1}, {1, 1}
    };
    const ps2_map_objects_t *map;
    int16_t cx, cy;
    int count = 0;
    if(neighbors == NULL)
        return object_error("missing func_26E230 output");
    map = object_neighbor_map(self, view);
    if(map == NULL)
        return -1;
    cx = (int16_t)ps2_func_123350(self->x);
    cy = (int16_t)ps2_func_123350(self->y);
    for(unsigned i = 0; i < 8; ++i) {
        int16_t x = (int16_t)(cx + steps[i][0]), y = (int16_t)(cy + steps[i][1]);
        ps2_object_t *object;
        int result;
        neighbors[i] = NULL;
        if(x < 0 || y < 0 || x >= map->map->width || y >= map->map->height)
            continue;
        if(self->master == NULL)
            return object_error("missing func_26E230 master");
        result = ps2_func_1D0F00(map, x, y, self->master->id, 0, 0, NULL, NULL, -1, -1, &object);
        if(result < 0)
            return -1;
        if(object == NULL) {
            if(self->master->id == 117)
                result = ps2_func_1D1100(map, x, y, 39, &object);
            else if(self->master->unit_class == 39)
                result = ps2_func_1D0F00(map, x, y, 117, 0, 0, NULL, NULL, -1, -1, &object);
            if(result < 0)
                return -1;
        }
        if(object != NULL && object->owner == self->owner) {
            neighbors[i] = object;
            ++count;
        }
    }
    return count;
}

int ps2_func_26E560(ps2_object_t *self, const ps2_object_neighbor_view_t *view,
                    int32_t propagate) {
    ps2_object_t *neighbors[8];
    if(self == NULL)
        return object_error("missing func_26E560 object");
    if(self->graphic == NULL)
        return 1;
    if(ps2_func_26E230(self, view, neighbors) < 0)
        return -1;
    if(self->master == NULL)
        return object_error("missing func_26E560 master");
    if(self->master->unit_class != 39) {
        uint32_t heading;
        if(self->vtable == NULL || self->vtable->refresh_heading == NULL)
            return object_error("func_26E560 vt+2E8 not ported");
        if(self->vtable->refresh_heading(self, view->sprites) < 0)
            return -1;
        if(neighbors[0] != NULL && neighbors[1] != NULL &&
           neighbors[2] == NULL && neighbors[3] == NULL)
            heading = 1;
        else if(neighbors[2] != NULL && neighbors[3] != NULL &&
                neighbors[0] == NULL && neighbors[1] == NULL)
            heading = 0;
        else if(neighbors[4] != NULL && neighbors[7] != NULL &&
                neighbors[5] == NULL && neighbors[6] == NULL)
            heading = 3;
        else if(neighbors[5] != NULL && neighbors[6] != NULL &&
                neighbors[4] == NULL && neighbors[7] == NULL)
            heading = 4;
        else
            heading = 2;
        if(ps2_func_26A680(self, heading, view->sprites) < 0)
            return -1;
    }
    if(propagate != 0) {
        for(unsigned i = 0; i < 8; ++i)
            if(neighbors[i] != NULL && ps2_func_26E560(neighbors[i], view, 0) < 0)
                return -1;
    }
    return 1;
}

int ps2_func_3675D0(const ps2_object_t *self, float *height) {
    if(self == NULL || height == NULL)
        return object_error("invalid func_3675D0 object/output");
    *height = self->master == NULL ||
              (self->pool_type == 80 && ps2_func_26AD20(self, 0x800) != 0)
                  ? 0.0f : self->master->size_z;
    return 1;
}

static int16_t object_signed_half(uint32_t word) {
    uint16_t half = (uint16_t)word;
    int16_t result;
    memcpy(&result, &half, sizeof(result));
    return result;
}

static int object_graphic(const ps2_object_t *self, const ps2_object_graphic_view_t *view,
                            const ps2_graphic_t *graphic, const ps2_graphic_t **resolved) {
    if(graphic == NULL) {
        int32_t id;
        if(self->master == NULL)
            return object_error("missing graphic-change master");
        id = self->master->standing_graphic_id;
        if(id >= 0) {
            if(view == NULL || view->graphics == NULL || (size_t)id >= view->graphic_count)
                return object_error("missing actual standing-graphic bank");
            graphic = view->graphics[id];
        }
    }
    *resolved = graphic;
    return 1;
}

int ps2_func_2673D0(ps2_object_t *self, const ps2_object_graphic_view_t *view,
                    const ps2_graphic_t *graphic) {
    const ps2_sprite_creation_view_t *sprites = view != NULL ? view->sprites : NULL;
    int dirty;
    if(self == NULL)
        return object_error("invalid func_2673D0 object");
    if(object_graphic(self, view, graphic, &graphic) < 0)
        return -1;
    if(self->graphic == graphic)
        return 1;
    self->previous_graphic = self->graphic;
    if(self->sprites != NULL) {
        if(sprites == NULL || sprites->nodes == NULL)
            return object_error("missing func_2673D0 actual sprite pools");
        if(ps2_func_1827B0(self->sprites, sprites->nodes, self->graphic) < 0)
            return -1;
    } else if(self->graphic != NULL) {
        dirty = ps2_func_2634A0(self->graphic);
        if(dirty < 0 || (dirty && ps2_func_26A460(self) < 0))
            return -1;
    }
    self->graphic = graphic;
    if(self->sprites != NULL) {
        if(ps2_func_182610(self->sprites, sprites, self->graphic, 60, 0, 0, self->heading) < 0)
            return -1;
    } else if(self->graphic != NULL) {
        dirty = ps2_func_2634A0(self->graphic);
        if(dirty < 0 || (dirty && ps2_func_26A460(self) < 0))
            return -1;
    }
    self->heading = 0;
    return 1;
}

int ps2_func_1DC9D0(ps2_object_t *self, const ps2_object_graphic_view_t *view,
                    const ps2_graphic_t *graphic) {
    if(self == NULL)
        return object_error("invalid func_1DC9D0 object");
    if(object_graphic(self, view, graphic, &graphic) < 0)
        return -1;
    if(self->graphic == graphic)
        return 1;
    self->previous_graphic = self->graphic;
    if(ps2_func_2673D0(self, view, graphic) < 0)
        return -1;
    if(self->vtable == NULL || self->vtable->refresh_heading == NULL)
        return object_error("func_1DC9D0 vt+2E8 not ported");
    return self->vtable->refresh_heading(self, view != NULL ? view->sprites : NULL);
}

int ps2_func_26A680(ps2_object_t *self, uint32_t heading,
                    const ps2_sprite_creation_view_t *sprites) {
    if(self == NULL)
        return object_error("invalid func_26A680 object");
    if(self->heading == (uint8_t)heading)
        return 1;
    self->heading = (uint8_t)heading;
    if(self->sprites == NULL)
        return 1;
    if(sprites == NULL)
        return object_error("missing func_26A680 actual sprite pools");
    return ps2_func_182E90(self->sprites, sprites->nodes, self->heading, sprites->sounds);
}

int ps2_func_26AA00(ps2_object_t *self, const ps2_object_vector_t *direction,
                    const ps2_sprite_creation_view_t *sprites, float scratch[3]) {
    if(self == NULL || direction == NULL)
        return object_error("missing func_26AA00 object/direction");
    float flat[3] = {direction->x, direction->y, direction->z};
    float reference[3] = {1.0f, 0.0f, 1.0f};
    flat[1] = 0.0f;
    float length = object_vector_length(flat);
    float reference_length = object_vector_length(reference);
    for(unsigned i = 0; i < 3; ++i) {
        flat[i] /= length;
        reference[i] /= reference_length;
    }
    volatile float p0 = flat[0] * reference[0];
    volatile float p1 = flat[1] * reference[1];
    volatile float sum = p0 + p1;
    volatile float p2 = flat[2] * reference[2];
    float dot = sum + p2;
    float angle = dot == 1.0f ? 0.0f :
        dot == -1.0f ? 0x1.921fb6p+1f : acosf(dot);
    float cross[3];
    if(ps2_func_3151E0(cross, flat, reference, scratch) < 0)
        return -1;
    int32_t count = self->graphic != NULL && self->graphic->angles > 8 ?
        self->graphic->angles : 8;
    volatile float increment = 0x1.921fb6p+2f / (float)count;
    volatile float position = angle / increment;
    int32_t rounded = ps2_func_123350(floorf(position));
    volatile float midpoint = (float)rounded + 0.5f;
    uint32_t heading = (uint32_t)rounded;
    if(!(position < midpoint))
        ++heading;
    if(cross[1] < 0.0f)
        heading = (uint32_t)count - heading;
    return ps2_func_26A680(self, heading & 0xFFu, sprites);
}

int ps2_func_1DFC50(ps2_object_t *self, const ps2_object_vector_t *direction, const float axis[3],
                    const ps2_sprite_creation_view_t *sprites, float scratch[3]) {
    if(ps2_func_26AA00(self, direction, sprites, scratch) < 0)
        return -1;
    self->f9C = *direction;
    float components[3] = {direction->x, direction->y, direction->z};
    float cross[3];
    if(ps2_func_3151E0(cross, axis, components, scratch) < 0)
        return -1;
    self->fA8 = (ps2_object_vector_t){cross[0], cross[1], cross[2]};
    object_normalize_vector(&self->fA8);
    return 1;
}

int ps2_func_1E00E0(ps2_object_t *self, float angle, const float axis[3],
                    const float half_sine[2048],
                    const ps2_sprite_creation_view_t *sprites, float scratch[3]) {
    if(self == NULL)
        return object_error("missing func_1E00E0 object");
    float matrix[12], rotated[3];
    if(ps2_func_1D7ED0(matrix, axis, angle, half_sine) < 0)
        return -1;
    float direction[3] = {self->f9C.x, self->f9C.y, self->f9C.z};
    if(ps2_func_1D8000(rotated, matrix, direction) < 0)
        return -1;
    self->f9C = (ps2_object_vector_t){rotated[0], rotated[1], rotated[2]};
    float orientation[3] = {self->fA8.x, self->fA8.y, self->fA8.z};
    if(ps2_func_1D8000(rotated, matrix, orientation) < 0)
        return -1;
    self->fA8 = (ps2_object_vector_t){rotated[0], rotated[1], rotated[2]};
    object_normalize_vector(&self->f9C);
    object_normalize_vector(&self->fA8);
    if(self->vtable == NULL || self->vtable->set_motion_orientation == NULL)
        return object_error("func_1E00E0 vt+240 not ported");
    if(self->vtable->set_motion_orientation(self, &self->f9C, axis, sprites, scratch) < 0)
        return -1;
    int32_t count = self->graphic != NULL && self->graphic->angles > 8 ?
        self->graphic->angles : 8;
    volatile float increment = 0x1.921fb6p+2f / (float)count;
    self->f7C = self->heading < count ? increment * (float)(self->heading + 1u) : 0.0f;
    return 1;
}

int ps2_func_1DCF10(ps2_object_t *self, const ps2_sprite_creation_view_t *sprites) {
    uint32_t heading = 0;
    if(self == NULL)
        return object_error("invalid func_1DCF10 object");
    if(self->graphic != NULL && self->graphic->angles > 0) {
        float count = self->graphic->angles < 8 ? 8.0f : (float)self->graphic->angles;
        float value = self->f7C - 0x1.921fb6p-1f; /* original 4E28B0 */
        value *= count;
        value /= 0x1.921fb6p+2f; /* original 4E27FC */
        value += 0.5f;
        if(value < 0.0f)
            value += count;
        heading = ps2_func_1233E0(value);
    }
    return ps2_func_26A680(self, heading, sprites);
}

int ps2_func_26EE70(ps2_object_t *self, const ps2_sprite_creation_view_t *sprites) {
    if(self == NULL || self->master == NULL)
        return object_error("invalid func_26EE70 object/master");
    return self->master->unit_class == 27 ? 1 : ps2_func_1DCF10(self, sprites);
}

int ps2_func_268470(ps2_object_t *self, const ps2_sprite_creation_view_t *sprites,
                    int32_t frame) {
    if(self == NULL)
        return object_error("missing func_268470 object");
    if(self->graphic == NULL || self->sprites == NULL)
        return 1;
    return ps2_func_182E00(self->sprites, sprites != NULL ? sprites->nodes : NULL,
                          self->graphic, frame);
}

int ps2_func_2684B0(const ps2_object_t *self, const ps2_sprite_creation_view_t *sprites) {
    if(self == NULL)
        return object_error("missing func_2684B0 object");
    if(self->graphic == NULL || self->sprites == NULL)
        return 0;
    return ps2_func_182D20(self->sprites, sprites != NULL ? sprites->nodes : NULL,
                          self->graphic);
}

int ps2_func_279060(ps2_object_t *self, const ps2_object_graphic_view_t *view,
                    const ps2_graphic_t *graphic) {
    uint8_t heading;
    if(self == NULL)
        return object_error("invalid func_279060 object");
    if(self->graphic == graphic)
        return 1;
    if(ps2_func_26AD20(self, 0x100)) {
        int32_t index;
        if(self->master == NULL || view == NULL || view->graphics == NULL ||
           view->sprites == NULL)
            return object_error("missing func_279060 actual master/graphics/pools");
        index = self->master->f15C;
        if(index < 0 || (size_t)index >= view->graphic_count)
            return object_error("func_279060 master+15C outside graphic bank");
        if(ps2_func_1827B0(self->sprites, view->sprites->nodes, view->graphics[index]) < 0)
            return -1;
        ps2_func_26AD60(self, 0x100);
    }
    heading = self->heading;
    if(ps2_func_1DC9D0(self, view, graphic) < 0)
        return -1;
    self->heading = heading;
    return 1;
}

void ps2_func_1D0350(int16_t scale_x, int16_t scale_y, float x, float y, float z,
                     int16_t *screen_x, int16_t *screen_y,
                     int32_t offset_x, int32_t offset_y) {
    volatile float projected = (float)scale_x * (x + y);
    *screen_x = object_signed_half((uint32_t)offset_x +
                                   (uint32_t)ps2_func_123350(projected));
    float height = ((1.0f + y) - x) - z;
    projected = (float)scale_y * height;
    *screen_y = object_signed_half((uint32_t)offset_y +
                                   (uint32_t)ps2_func_123350(projected) -
                                   (uint32_t)(int32_t)scale_y);
}

static void object_screen_offsets(int16_t scale_x, int16_t scale_y,
                                    float fx, float fy, float projected,
                                    float z, float height,
                                    ps2_object_screen_anchors_t *out) {
    out->sprite_x = object_signed_half((uint32_t)ps2_func_123350(
        (float)scale_x * (fx + fy)));
    out->sprite_y = object_signed_half((uint32_t)ps2_func_123350(
        (float)scale_y * (projected - z)));
    out->ground_x = out->sprite_x;
    out->ground_y = object_signed_half((uint32_t)ps2_func_123350(
        (float)scale_y * (projected - height)));
}

int ps2_object_screen_anchors(const ps2_object_t *self, const ps2_scn_map_t *map,
                              int32_t origin_x, int32_t origin_y,
                              ps2_object_screen_anchors_t *out) {
    if(self == NULL || map == NULL || map->tiles == NULL || out == NULL ||
       map->width <= 0 || map->width > 200 || map->height <= 0 || map->height > 200 ||
       !isfinite(self->x) || !isfinite(self->y) || !isfinite(self->z) ||
       self->x < 0 || self->y < 0 || self->x >= map->width || self->y >= map->height)
        return object_error("invalid original object screen projection");
    int32_t tx = ps2_func_123350(self->x), ty = ps2_func_123350(self->y);
    const ps2_scn_tile_t *tile = &map->tiles[(size_t)ty * (size_t)map->width + (size_t)tx];
    float fx = self->x - (float)tx, fy = self->y - (float)ty;
    ps2_scn_slope_t slope = ps2_scn_tile_slope(tile->f04, fx, fy);
    float height = (float)tile->elevation + slope.height;
    float projected = ((1.0f + slope.bias) + fy) - fx;
    int16_t base_x = object_signed_half((uint32_t)origin_x + (uint32_t)tile->screen_x);
    int16_t base_y = object_signed_half((uint32_t)origin_y + (uint32_t)tile->screen_y +
                                        tile->elevation * PS2_SCN_SCALE_Y);
    object_screen_offsets(PS2_SCN_SCALE_X, PS2_SCN_SCALE_Y, fx, fy, projected,
                            self->z, height, out);
    out->sprite_x += base_x;
    out->sprite_y += base_y;
    out->ground_x += base_x;
    out->ground_y += base_y;
    return 1;
}

int ps2_object_selection_geometry(const ps2_object_t *self,
                                  const ps2_scn_map_t *map, uint8_t flags,
                                  int32_t x, int32_t y,
                                  ps2_object_selection_geometry_t *out) {
    const ps2_object_master_t *master;
    const ps2_obstruction_record_t *obstruction;
    int32_t hp;
    int16_t hx, hy;
    if(self == NULL || self->master == NULL || out == NULL)
        return object_error("missing original selection object/master/output");
    master = self->master;
    x = object_signed_half((uint32_t)x);
    y = object_signed_half((uint32_t)y);
    if(!isfinite(master->f94) || !isfinite(master->f98) ||
       !isfinite(master->f9C) || !isfinite(self->hitpoints))
        return object_error("non-finite original selection dimensions/health");
    memset(out, 0, sizeof(*out));
    out->color = (flags & 9) == 9 ? 0xF3 : 0xFF;
    if(flags & 2) out->color = 0xF1;
    if(flags & 4) out->color = 0xF3;
    obstruction = self->obstruction;
    if(obstruction != NULL && obstruction->kind >= 5) {
        if(obstruction->kind == 5) {
            float radius = master->f94 > 0.0f ? master->f94 : obstruction->geometry[2];
            float cx = obstruction->geometry[0], cy = obstruction->geometry[1];
            volatile float r = radius * 1.4f;
            float a, b;
            int32_t center_x, center_y;
            if(!isfinite(r) || !isfinite(cx) || !isfinite(cy))
                return object_error("non-finite original selection obstruction");
            if(!ps2_scn_map_to_screen(map, self->x, self->y, &center_x, &center_y))
                return -1;
            if(radius < 0.125f) {
                volatile float diagonal = 0.7071f * radius;
                a = diagonal * 1.4f;
                b = a;
                out->count = 8;
            } else {
                a = r * 0.5f;
                b = 0.866f * r;
                out->count = 12;
            }
            const float dx[12] = {0, a, b, r, b, a, 0, -a, -b, -r, -b, -a};
            const float dy[12] = {-r, -b, -a, 0, a, b, r, b, a, 0, -a, -b};
            static const uint8_t octagon[8] = {0, 1, 3, 5, 6, 7, 9, 11};
            for(unsigned i = 0; i < out->count; ++i) {
                unsigned vertex = out->count == 8 ? octagon[i] : i;
                int32_t px, py;
                if(!ps2_scn_map_to_screen(map, cx + dx[vertex], cy + dy[vertex], &px, &py))
                    return -1;
                out->points[i][0] = object_signed_half((uint32_t)(px - center_x + x));
                out->points[i][1] = object_signed_half((uint32_t)(py - center_y + y));
            }
        }
    } else {
        const float dx[4] = {master->f94, master->f94, -master->f94, -master->f94};
        const float dy[4] = {-master->f98, master->f98, master->f98, -master->f98};
        out->count = 4;
        for(unsigned i = 0; i < out->count; ++i)
            ps2_func_1D0350(30, 15, dx[i], dy[i], 0.0f,
                             &out->points[i][0], &out->points[i][1], x, y);
    }
    hp = ps2_func_123350(self->hitpoints);
    if((flags & 9) != 1 || (master->f92 & 2) || hp <= 0 || master->hitpoints <= 0)
        return 1;
    ps2_func_1D0350(30, 15, master->f94, -master->f98, master->f9C + 1.5f,
                     &hx, &hy, x, y);
    out->has_health = 1;
    out->health[0] = object_signed_half((uint32_t)(hx - 12));
    out->health[1] = object_signed_half((uint32_t)(hy - 2));
    out->health[2] = object_signed_half((uint32_t)(hx + 11));
    out->health[3] = object_signed_half((uint32_t)(hy - 1));
    out->health[5] = 1;
    if(hp == master->hitpoints) {
        out->health[4] = out->health[2];
        out->health[6] = -1;
    } else {
        out->health[4] = object_signed_half((uint32_t)(out->health[0] +
                                      ((int64_t)hp * 24) / master->hitpoints));
        if(out->health[4] >= out->health[2])
            out->health[4] = object_signed_half((uint32_t)(out->health[2] - 1));
        out->health[6] = object_signed_half((uint32_t)(out->health[4] + 1));
        out->health[7] = 1;
    }
    return 1;
}

static float damage_random_offset(float size) {
    volatile float product = (2.0f * size) * (float)ps2_func_1AAB30();
    float offset = product / 32767.0f;
    return offset - size;
}

static int damage_set_graphic(ps2_object_t *self, const ps2_object_damage_view_t *view,
                              const ps2_graphic_t *graphic) {
    if(self->vtable == NULL || self->vtable->set_graphic == NULL)
        return object_error("func_266430 vt+4C not ported");
    return self->vtable->set_graphic(self, view->graphics, graphic);
}

int ps2_func_266430(ps2_object_t *self, const ps2_object_damage_view_t *view) {
    const ps2_object_master_t *master;
    const ps2_object_damage_graphic_t *entry;
    int32_t added = -1, removed = -1, count, i;
    uint8_t damage, old;
    if(self == NULL || self->master == NULL || view == NULL || view->graphics == NULL)
        return object_error("missing func_266430 object/master/view");
    master = self->master;
    if(master->hitpoints <= 0)
        return 1;
    count = master->damage_count;
    if(count == 0)
        return 1;
    if(master->damage_graphics == NULL || (size_t)count > master->damage_capacity)
        return object_error("func_266430 damage graphics outside native storage");
    volatile float scaled = 100.0f * self->hitpoints;
    damage = (uint8_t)(100u - ps2_func_1233E0(scaled / (float)master->hitpoints));
    old = self->f34;
    if(damage == old)
        return 1;
    if(damage < 100) {
        for(i = 0; i < count; ++i) {
            uint8_t threshold = master->damage_graphics[i].f04;
            if(threshold < damage)
                added = i;
            if(threshold < old)
                removed = i;
        }
    }
    if(added == removed) {
        self->f34 = damage;
        return 1;
    }
    if(added >= 0 && master->damage_graphics[added].graphic != NULL) {
        entry = &master->damage_graphics[added];
        if(entry->f05 == 2) {
            if(damage_set_graphic(self, view, entry->graphic) < 0)
                return -1;
        } else if(entry->f05 <= 1 && self->sprites != NULL) {
            int16_t x = 0, y = 0;
            if(view->graphics->sprites == NULL)
                return object_error("missing func_266430 sprite factory view");
            if(entry->f05 == 1) {
                float size_x = master->size_x, fx = self->x, fy = self->y, size_y;
                float offset = damage_random_offset(size_x);
                float rx = (fx - (float)ps2_func_123350(fx)) + offset;
                if(self->master == NULL)
                    return object_error("missing func_266430 post-random master");
                size_y = self->master->size_y;
                offset = damage_random_offset(size_y);
                float ry = (fy - (float)ps2_func_123350(fy)) + offset;
                ps2_func_1D0350(view->scale_x, view->scale_y, rx, ry, self->z, &x, &y, 0, 0);
                if(self->master == NULL || added >= self->master->damage_count)
                    return object_error("missing func_266430 reloaded damage entry");
                entry = &self->master->damage_graphics[added];
            }
            if(ps2_func_182610(self->sprites, view->graphics->sprites, entry->graphic,
                               0x5A, x, y, 0) < 0)
                return -1;
        }
    }
    if(removed >= 0) {
        master = self->master;
        if(master == NULL || removed >= master->damage_count ||
           (added >= 0 && added >= master->damage_count))
            return object_error("missing func_266430 removal damage entry");
        entry = &master->damage_graphics[removed];
        if(entry->graphic != NULL) {
            if(entry->f05 == 2) {
                if(added < 0 || master->damage_graphics[added].f05 != 2) {
                    if(damage_set_graphic(self, view, master->standing_graphic) < 0)
                        return -1;
                }
            } else if(entry->f05 <= 1 && self->sprites != NULL) {
                if(view->graphics->sprites == NULL)
                    return object_error("missing func_266430 sprite node pool");
                if(ps2_func_1827B0(self->sprites, view->graphics->sprites->nodes,
                                   entry->graphic) < 0)
                    return -1;
            }
        }
    }
    self->f34 = damage;
    return 1;
}

int ps2_func_263700(ps2_object_t *self, const ps2_object_initialization_view_t *view,
                    const ps2_object_master_t *master, ps2_object_player_t *owner,
                    int32_t enabled, float x, float y, float z) {
    if(self == NULL)
        return object_error("invalid func_263700 object");
    self->flags = 0;
    self->graphic = self->previous_graphic = NULL;
    self->f60 = -1;
    self->f62 = 0;
    self->obstruction = NULL;
    self->f58 = NULL;
    self->f5C = self->f5E = 0;
    self->f54 = NULL;
    self->f64 = -1;
    self->player_index = -1;
    return enabled != 0 ? ps2_func_263A30(self, view, master, owner, x, y, z) : 1;
}

int ps2_object_randomize_heading(ps2_object_t *self) {
    if(self == NULL)
        return object_error("missing random graphic heading object");
    if(self->graphic != NULL && (self->graphic->flags & 4) && self->graphic->angles > 0) {
        int32_t count = self->graphic->angles;
        self->heading = (uint8_t)((count * ps2_func_1AAB30()) / 32767);
        if(self->heading >= self->graphic->angles)
            self->heading = (uint8_t)(self->graphic->angles - 1);
    }
    return 1;
}

int ps2_func_263A30(ps2_object_t *self, const ps2_object_initialization_view_t *view,
                    const ps2_object_master_t *master, ps2_object_player_t *owner,
                    float x, float y, float z) {
    const ps2_graphic_t *graphic;
    int32_t index;
    float height;
    if(self == NULL || master == NULL || owner == NULL)
        return object_error("invalid func_263A30 object/master/owner");
    self->owner = owner;
    self->master = master;
    self->tile = NULL;
    self->f1C = NULL;
    self->f20 = NULL;
    self->hitpoints = (float)master->hitpoints;
    self->heading = 0;
    self->x = self->y = -999.0f;
    self->z = 0.0f;
    self->screen_x = self->screen_y = self->ground_x = self->ground_y = 0;
    self->f34 = self->f36 = self->f37 = self->f3A = self->f3B = 0;
    self->state = 2;
    ps2_func_26AD30(self, 1, self->pool_type == 10 && self->hitpoints > 0.0f);
    ps2_func_26AD30(self, 4, self->master->type == 25);
    ps2_func_26AD60(self, 2);
    if(ps2_func_264220(self) < 0 || ps2_func_264290(self) < 0)
        return -1;
    index = ps2_func_332EA0(self->owner->registry);
    if(index < 0)
        return -1;
    self->id = object_signed_half((uint32_t)index);
    self->sprites = NULL;
    self->x = x;
    self->y = y;
    self->z = z;
    if(view == NULL || self->vtable == NULL || self->vtable->set_graphic == NULL)
        return object_error("func_263A30 vt+4C/services not ported");
    if(object_graphic(self, view->graphics, NULL, &graphic) < 0 ||
       self->vtable->set_graphic(self, view->graphics, graphic) < 0)
        return -1;
    self->previous_graphic = NULL;
    if(ps2_object_randomize_heading(self) < 0)
        return -1;
    if(self->vtable == NULL || self->vtable->move == NULL)
        return object_error("func_263A30 vt+44 not ported");
    if(self->vtable->move(self, view->motion, x, y, z, &height) < 0)
        return -1;
    owner = self->owner;
    if(owner == NULL || owner->vtable == NULL || owner->vtable->add == NULL)
        return object_error("func_263A30 owner vt+110 not ported");
    index = owner->vtable->add(owner, self,
                               (uint8_t)ps2_func_26AD20(self, 1),
                               (uint8_t)ps2_func_26AD20(self, 4));
    if(index < 0 && !ps2_object_player_add_skipped(owner, index,
            (uint8_t)ps2_func_26AD20(self, 1), (uint8_t)ps2_func_26AD20(self, 4)))
        return -1;
    self->player_index = object_signed_half((uint32_t)index);
    if(self->master == NULL || self->owner == NULL || self->owner->registry == NULL)
        return object_error("missing func_263A30 post-registration master/world");
    index = self->master->creation_sound_id;
    if(index >= 0 && self->owner->number == self->owner->registry->current_player) {
        const ps2_graphic_sound_view_t *sounds = view->sounds;
        if(sounds == NULL || sounds->sounds == NULL || (size_t)index >= sounds->sound_count)
            return object_error("missing func_263A30 actual creation sound bank");
        if(sounds->sounds[index] != NULL &&
           ps2_func_25F6E0(sounds->sounds[index], sounds->playback, 0, 0, -1, -1) < 0)
            return -1;
    }
    return ps2_func_26A420(self);
}

int ps2_func_367FA0(ps2_object_t *self, const ps2_object_graphic_view_t *view,
                    const ps2_graphic_t *graphic) {
    if(self == NULL)
        return object_error("invalid func_367FA0 object");
    if(self->pool_type < 30)
        return ps2_func_2673D0(self, view, graphic);
    if(self->pool_type < 70)
        return ps2_func_1DC9D0(self, view, graphic);
    return ps2_func_279060(self, view, graphic);
}

int32_t ps2_func_207DB0(const ps2_object_player_t *player) {
    const int16_t *c = player->counts_a.by_class;
    return (int16_t)c[49] + ((int16_t)c[52] + ((int16_t)c[39] + ((int16_t)c[3] + (int16_t)c[27])));
}

int ps2_func_2E00D0(const ps2_object_player_t *player, const ps2_object_t *object,
                    const int32_t *app_f9BC) {
    const ps2_object_master_t *master;
    int32_t limit;
    if(player == NULL || object == NULL)
        return object_error("missing func_2E00D0 player/object");
    master = object->master;
    if(master == NULL || master->type < 0x46)
        return 0;
    switch(master->unit_class) {
    case 0x31: case 0x34: case 0x27: case 0x1B: case 3:
        return ps2_func_207DB0(player) >= 200;
    default:
        break;
    }
    if(player->resources == NULL || app_f9BC == NULL)
        return object_error("missing func_2E00D0 attributes/application");
    limit = ps2_func_123350(player->resources[32]);
    if(*app_f9BC != 0)
        limit = 100;
    return !(player->resources[11] <= (float)limit);
}

int ps2_func_267530(ps2_object_t *self, ps2_object_player_t *owner,
                    const ps2_object_graphic_view_t *graphics) {
    const ps2_object_master_t *master;
    const ps2_graphic_t *graphic;
    float hitpoints;
    int index;
    if(self == NULL || self->master == NULL || owner == NULL || owner->master == NULL)
        return object_error("missing func_267530 object/master/destination owner");
    int16_t id = self->master->id;
    if(id < 0 || (size_t)id >= owner->master_count)
        return object_error("func_267530 destination master outside native bank");
    master = owner->master[id];
    if(master == NULL)
        return 1;
    if((self->f36 & 1u) != 0) {
        if(self->owner == NULL || self->owner->selection == NULL)
            return object_error("missing func_267530 source selection");
        if(ps2_func_205F70(self->owner->selection, self) < 0)
            return -1;
    }
    if(self->master == NULL)
        return object_error("missing func_267530 post-selection master");
    volatile float scaled = (float)master->hitpoints * self->hitpoints;
    hitpoints = scaled / (float)self->master->hitpoints;
    if(ps2_func_2643C0(self) < 0)
        return -1;
    if(self->state == 2) {
        if(self->vtable == NULL || self->vtable->remove_vision == NULL)
            return object_error("func_267530 vt+F8 not ported");
        if(self->vtable->remove_vision(self, self->owner, 0, -1, 0) < 0)
            return -1;
    }
    if(self->owner == NULL || self->owner->vtable == NULL ||
       self->owner->vtable->remove == NULL)
        return object_error("func_267530 source owner vt+114 not ported");
    if(self->owner->vtable->remove(self->owner, self,
            (uint8_t)ps2_func_26AD20(self, 1), (uint8_t)ps2_func_26AD20(self, 4),
            self->player_index) < 0)
        return -1;
    if(owner->vtable == NULL || owner->vtable->add == NULL)
        return object_error("func_267530 destination owner vt+110 not ported");
    index = owner->vtable->add(owner, self,
            (uint8_t)ps2_func_26AD20(self, 1), (uint8_t)ps2_func_26AD20(self, 4));
    if(index < 0 && !ps2_object_player_add_skipped(owner, index,
            (uint8_t)ps2_func_26AD20(self, 1), (uint8_t)ps2_func_26AD20(self, 4)))
        return -1;
    self->player_index = object_signed_half((uint32_t)index);
    if(self->master == NULL)
        return object_error("missing func_267530 post-registration master");
    if(self->graphic == self->master->standing_graphic)
        graphic = master->standing_graphic;
    else if(self->graphic == self->master->dying_graphic)
        graphic = master->dying_graphic;
    else
        graphic = master->standing_graphic;
    if(graphic != NULL) {
        if(self->vtable == NULL || self->vtable->set_graphic == NULL)
            return object_error("func_267530 vt+4C not ported");
        if(self->vtable->set_graphic(self, graphics, graphic) < 0)
            return -1;
    }
    self->owner = owner;
    self->master = master;
    self->hitpoints = hitpoints;
    if(self->state == 2) {
        if(self->vtable == NULL || self->vtable->reveal == NULL)
            return object_error("func_267530 vt+F4 not ported");
        if(self->vtable->reveal(self, self->owner, 0, -1, 0) < 0)
            return -1;
    }
    if(ps2_func_264290(self) < 0)
        return -1;
    if(self->vtable == NULL || self->vtable->notify_event == NULL)
        return object_error("func_267530 vt+168 not ported");
    return self->vtable->notify_event(self, self->id, self->id, 0x20B, owner->number, 0, 0);
}

ps2_sprite_list_t *ps2_func_2641D0(ps2_object_t *self) {
    ps2_sprite_list_t *list = malloc(sizeof(*list));
    if(list == NULL) {
        object_error("func_2641D0 sprite list allocation failed");
        return NULL;
    }
    return ps2_func_1820D0(list, self);
}

int ps2_func_151A80(ps2_object_t *self, const ps2_object_initialization_view_t *view,
                    const ps2_object_master_t *master, ps2_object_player_t *owner,
                    int32_t enabled, float x, float y, float z) {
    if(ps2_func_263700(self, view, master, owner, 0, x, y, z) < 0)
        return -1;
    return enabled != 0 ? ps2_func_151BB0(self, view, master, owner, x, y, z) : 1;
}

int ps2_func_151BB0(ps2_object_t *self, const ps2_object_initialization_view_t *view,
                    const ps2_object_master_t *master, ps2_object_player_t *owner,
                    float x, float y, float z) {
    const ps2_graphic_t *graphic;
    if(ps2_func_263A30(self, view, master, owner, x, y, z) < 0)
        return -1;
    self->f68 = 0;
    if(ps2_func_26A540(self, 0) < 0)
        return -1;
    if(self->sprites != NULL)
        return 1;
    if(self->vtable == NULL || self->vtable->create_sprites == NULL)
        return object_error("func_151BB0 vt+2D0 not ported");
    self->sprites = self->vtable->create_sprites(self);
    if(self->sprites == NULL)
        return object_error("func_151BB0 actual sprite list creation failed");
    self->graphic = NULL;
    if(self->vtable == NULL || self->vtable->set_graphic == NULL)
        return object_error("func_151BB0 vt+4C not ported");
    if(object_graphic(self, view->graphics, NULL, &graphic) < 0)
        return -1;
    return self->vtable->set_graphic(self, view->graphics, graphic);
}

int ps2_func_1DEDB0(ps2_object_t *self, int32_t capacity) {
    ps2_object_vector_t *buffer;
    if(self == NULL)
        return object_error("invalid func_1DEDB0 object");
    if(capacity <= 0 || (self->f8E >= capacity && self->f8E > 0))
        return 0;
    if(capacity > INT16_MAX || self->f8C < 0 ||
       (self->f88 != NULL && (self->f8C > capacity || self->f8C > self->f8E)))
        return object_error("invalid func_1DEDB0 vector count/capacity");
    buffer = malloc((size_t)capacity * sizeof(*buffer));
    if(buffer == NULL)
        return object_error("func_1DEDB0 vector allocation failed");
    for(int32_t i = 0; i < capacity; ++i)
        buffer[i] = (ps2_object_vector_t){0.0f, 0.0f, 0.0f};
    if(self->f88 != NULL) {
        memcpy(buffer, self->f88, (size_t)self->f8C * sizeof(*buffer));
        free(self->f88);
    }
    self->f8E = (int16_t)capacity;
    self->f88 = buffer;
    return 1;
}

int ps2_func_1DEB80(ps2_object_t *self, float x, float y, float z) {
    ps2_object_vector_t *v;
    if(self == NULL)
        return object_error("invalid func_1DEB80 object");
    if(self->f88 == NULL)
        self->f8C = self->f8E = 0;
    if(self->f8C >= self->f8E &&
       ps2_func_1DEDB0(self, self->f8E == 0 ? 5 : self->f8E * 2) <= 0)
        return -1;
    v = &self->f88[self->f8C++];
    /* A corner stands for its tile. */
    *v = (ps2_object_vector_t){.x = fabsf(x - floorf(x)) < 1.0e-7f ? floorf(x) + 0.5f : x,
                               .y = z,
                               .z = fabsf(y - floorf(y)) < 1.0e-7f ? floorf(y) + 0.5f : y};
    return 1;
}

int ps2_func_1DED60(ps2_object_t *self) {
    if(self == NULL)
        return object_error("invalid func_1DED60 object");
    free(self->f88);
    self->f88 = NULL;
    self->f8C = self->f8E = 0;
    return 1;
}

int ps2_func_369AA0(ps2_object_t *self) {
    if(self == NULL)
        return object_error("invalid func_369AA0 object");
    return self->pool_type < 30 ? 1 : ps2_func_1DED60(self);
}

int ps2_func_1DEDA0(ps2_object_t *self) {
    if(self == NULL || self->vtable == NULL || self->vtable->clear_vectors == NULL)
        return object_error("unbound func_1DEDA0 object vt+1EC");
    return self->vtable->clear_vectors(self);
}

static float motion_request_distance(const float vector[3]) {
    volatile float xx = vector[0] * vector[0], yy = vector[2] * vector[2];
    return sqrtf(xx + yy);
}

int ps2_func_1DF530(ps2_object_t *self, const ps2_object_motion_request_view_t *view,
                    int32_t target_id, int32_t flag1, int32_t flag2, int32_t node_id,
                    float x, float y, float z, float range) {
    ps2_path_node_t *node;
    float point[3], origin[3], delta[3];
    if(self == NULL || view == NULL || view->world == NULL ||
       view->world->pools == NULL || view->vector_scratch == NULL ||
       view->reset_vectors == NULL)
        return object_error("missing func_1DF530 actual world/globals/vt+1E8");
    if(self->fB4 == NULL) {
        self->fB4 = ps2_func_1FC4F0(view->world->pools);
        if(self->fB4 == NULL)
            return 0;
    } else if(ps2_func_1FCD90(view->world, self->fB4) < 0) {
        return -1;
    }
    node = ps2_func_333500(view->world);
    if(node == NULL)
        return 0;
    node->f14 = view->world->timestamp;
    if(self->fB8 != NULL && self->fB8->node != NULL &&
       (int8_t)self->fB8->f26 == 2) {
        if(ps2_func_1FD4E0(point, self->fB8->node, 0) < 0)
            return -1;
        origin[0] = self->f90;
        origin[1] = self->f94;
        origin[2] = self->f98;
        if(ps2_func_315110(delta, origin, point, view->vector_scratch) < 0)
            return -1;
        delta[1] = 0.0f;
        if(!(motion_request_distance(delta) <= 1.0e-7f) &&
           ps2_func_1FD540(node, origin) < 0)
            return -1;
        for(int32_t i = 0; i < (int8_t)self->fB8->node->f20; ++i) {
            if(ps2_func_1FD4E0(point, self->fB8->node, i) < 0 ||
               ps2_func_1FD630(node, point) < 0)
                return -1;
        }
        self->fB4->f25 = self->fB8->f25;
        if((int8_t)self->fB8->f25 == 2) {
            if(ps2_func_1FCF40(view->world, self->fB4, node, range, target_id) < 0)
                return -1;
        } else {
            if(ps2_func_1FCFD0(view->world, self->fB4, node) < 0)
                return -1;
            self->fB4->f14 = range;
            self->fB4->f18 = target_id;
        }
        if(ps2_func_1FDA20(node, self->fB8->node->f1C, self->fB8->node->f23) < 0)
            return -1;
        if(self->fB8->child != NULL) {
            if(ps2_func_1FD030(self->fB4, self->fB8->child,
                               (int8_t)self->fB8->f24) < 0)
                return -1;
            self->fB8->child = NULL;
        }
        if(ps2_func_1FCD90(view->world, self->fB8) < 0 ||
           view->reset_vectors(self) < 0)
            return -1;
    } else {
        if(node_id == -1) {
            origin[0] = self->f90;
            origin[1] = self->f94;
            origin[2] = self->f98;
            if(ps2_func_1FD540(node, origin) < 0)
                return -1;
        }
        for(int32_t i = 0; i < self->f8C; ++i) {
            if(self->f88 == NULL)
                return object_error("missing func_1DF530 cached vectors");
            point[0] = self->f88[i].x;
            point[1] = self->f88[i].y;
            point[2] = self->f88[i].z;
            if(ps2_func_1FD630(node, point) < 0)
                return -1;
        }
        if(view->reset_vectors(self) < 0)
            return -1;
        if(self->fB8 != NULL && ps2_func_1FCD90(view->world, self->fB8) < 0)
            return -1;
        if(node_id == -1) {
            origin[0] = x;
            origin[1] = z;
            origin[2] = y;
            if(ps2_func_1FD4E0(point, node, (int8_t)node->f20 - 1) < 0 ||
               ps2_func_315110(delta, origin, point, view->vector_scratch) < 0)
                return -1;
            delta[1] = 0.0f;
            if(!(motion_request_distance(delta) <= 1.0e-7f) &&
               ps2_func_1FD630(node, origin) < 0)
                return -1;
        }
        if(self->fB4 == NULL)
            return object_error("missing func_1DF530 chain after vt+1E8");
        if(ps2_func_1FCF40(view->world, self->fB4, node, range, target_id) < 0)
            return -1;
        self->fB4->f25 = 2;
        if(node_id != -1)
            self->fB4->f10 = node_id;
    }
    node->f18 = flag1 != 0 ? node->f18 | UINT32_C(1) : node->f18 & ~UINT32_C(1);
    node->f18 = flag2 != 0 ? node->f18 | UINT32_C(2) : node->f18 & ~UINT32_C(2);
    return 1;
}

int ps2_func_1E3710(ps2_object_t *self, ps2_path_world_view_t *paths) {
    if(self == NULL)
        return object_error("invalid func_1E3710 object");
    self->trail_accumulator = self->f70 = self->f74 = self->f78 = self->f7C = 0.0f;
    self->f80 = self->f84 = 0.0f;
    ps2_func_26AD60(self, 0x40);
    self->fC4 = 0;
    if(ps2_func_1DEDA0(self) < 0)
        return -1;
    self->f90 = self->f94 = self->f98 = 0.0f;
    self->f9C = (ps2_object_vector_t){1.0f, 0.0f, 0.0f};
    self->fA8 = (ps2_object_vector_t){0.0f, 0.0f, -1.0f};
    if(self->fB4 != NULL) {
        if(ps2_func_1FC610(paths, self->fB4) < 0)
            return -1;
        self->fB4 = NULL;
    }
    if(self->fB8 != NULL) {
        if(ps2_func_1FC610(paths, self->fB8) < 0)
            return -1;
        self->fB8 = NULL;
    }
    if(self->fBC != NULL) {
        if(ps2_func_1FC460(paths != NULL ? paths->pools : NULL, self->fBC) < 0)
            return -1;
        self->fBC = NULL;
    }
    self->fC0 = 0;
    return 1;
}

int ps2_func_1DBEA0(ps2_object_t *self, const ps2_object_initialization_view_t *view,
                    const ps2_object_master_t *master, ps2_object_player_t *owner,
                    int32_t enabled, float x, float y, float z) {
    if(ps2_func_151A80(self, view, master, owner, 0, x, y, z) < 0)
        return -1;
    self->trail_accumulator = self->f70 = self->f74 = self->f78 = self->f7C = 0.0f;
    self->f80 = self->f84 = 0.0f;
    ps2_func_26AD60(self, 0x40);
    self->fC4 = 0;
    self->f88 = NULL;
    self->f98 = self->f94 = self->f90 = 0.0f;
    self->f9C = (ps2_object_vector_t){1.0f, 0.0f, 0.0f};
    self->fA8 = (ps2_object_vector_t){0.0f, 0.0f, -1.0f};
    self->fB4 = self->fB8 = NULL;
    self->fBC = NULL;
    self->fC0 = 0;
    ps2_func_26AD60(self, 0x20);
    if(ps2_func_1E3710(self, view != NULL ? view->paths : NULL) < 0)
        return -1;
    return enabled != 0 ? ps2_func_1DC180(self, view, master, owner, x, y, z) : 1;
}

int ps2_func_1DC180(ps2_object_t *self, const ps2_object_initialization_view_t *view,
                    const ps2_object_master_t *master, ps2_object_player_t *owner,
                    float x, float y, float z) {
    if(ps2_func_1E3710(self, view != NULL ? view->paths : NULL) < 0 ||
       ps2_func_151BB0(self, view, master, owner, x, y, z) < 0)
        return -1;
    if(self->graphic != NULL && (self->graphic->flags & 2) && self->graphic->angles >= 2) {
        int32_t count = self->graphic->angles;
        int32_t angle = (count * ps2_func_1AAB30()) / 32767;
        float increment = 0x1.921fb6p+2f / (float)count;
        self->f7C = increment * (float)angle;
        if(self->f7C < 0.0f)
            self->f7C += 0x1.921fb6p+2f;
        else if(self->f7C > 0x1.921fb6p+2f)
            self->f7C -= 0x1.921fb6p+2f;
    }
    if(self->vtable == NULL || self->vtable->refresh_heading == NULL)
        return object_error("func_1DC180 vt+2E8 not ported");
    if(self->vtable->refresh_heading(self, view != NULL && view->graphics != NULL
                                           ? view->graphics->sprites : NULL) < 0)
        return -1;
    return 1;
}

int ps2_func_366850(ps2_object_action_list_t *self) {
    if(self == NULL)
        return object_error("invalid func_366850 action list");
    self->kind = 0;
    return 1;
}

int ps2_func_366760(ps2_object_action_pool_t *pool) {
    if(pool == NULL)
        return object_error("missing func_366760 action pool");
    for(size_t i = 0; i < PS2_OBJECT_ACTION_LIST_COUNT; ++i)
        ps2_func_366850(&pool->lists[i]);
    return 1;
}

int ps2_func_366880(const ps2_object_action_pool_t *pool) {
    if(pool == NULL)
        return object_error("missing func_366880 action pool");
    for(int32_t i = 0; i < PS2_OBJECT_ACTION_LIST_COUNT; ++i) {
        if(pool->lists[i].kind == 0)
            return i;
    }
    return -1;
}

int ps2_func_138A40(ps2_object_action_list_t *self, ps2_object_t *owner) {
    if(self == NULL)
        return object_error("invalid func_138A40 action list");
    self->owner = owner;
    self->head = NULL;
    return 1;
}

int ps2_func_27F880(ps2_object_action_list_t *self, ps2_object_t *owner) {
    return ps2_func_138A40(self, owner);
}

int ps2_func_366930(ps2_object_action_list_t *self, ps2_object_t *owner) {
    if(self == NULL)
        return object_error("invalid func_366930 action list");
    if(self->kind == 1)
        return ps2_func_138A40(self, owner);
    if(self->kind == 2)
        return ps2_func_27F880(self, owner);
    return 1;
}

static ps2_object_action_list_t *object_action_list(ps2_object_action_pool_t *pool,
                                                    ps2_object_t *owner, uint8_t kind) {
    ps2_object_action_list_t *list;
    int32_t slot = ps2_func_366880(pool);
    if(slot < 0) {
        object_error("original action-list pool missing or exhausted");
        return NULL;
    }
    list = &pool->lists[slot];
    list->kind = kind;
    if(ps2_func_366930(list, owner) < 0)
        return NULL;
    return list;
}

ps2_object_action_list_t *ps2_func_3668C0(ps2_object_action_pool_t *pool, ps2_object_t *owner) {
    return object_action_list(pool, owner, 1);
}

ps2_object_action_list_t *ps2_func_366980(ps2_object_action_pool_t *pool, ps2_object_t *owner) {
    return object_action_list(pool, owner, 2);
}

ps2_object_action_list_t *ps2_func_139D40(ps2_object_t *self, ps2_object_action_pool_t *pool) {
    return ps2_func_3668C0(pool, self);
}

ps2_object_action_list_t *ps2_func_273320(ps2_object_t *self, ps2_object_action_pool_t *pool) {
    return ps2_func_366980(pool, self);
}

ps2_object_action_list_t *ps2_func_36A840(ps2_object_t *self, ps2_object_action_pool_t *pool) {
    if(self == NULL) {
        object_error("invalid func_36A840 object");
        return NULL;
    }
    return self->pool_type < 70 ? ps2_func_139D40(self, pool) : ps2_func_273320(self, pool);
}

int ps2_func_139A10(ps2_object_t *self, const ps2_object_initialization_view_t *view,
                    const ps2_object_master_t *master, ps2_object_player_t *owner,
                    int32_t enabled, float x, float y, float z) {
    if(self == NULL)
        return object_error("invalid func_139A10 object");
    self->fC8 = NULL;
    if(ps2_func_1DBEA0(self, view, master, owner, 0, x, y, z) < 0)
        return -1;
    return enabled != 0 ? ps2_func_139C80(self, view, master, owner, x, y, z) : 1;
}

int ps2_func_139C80(ps2_object_t *self, const ps2_object_initialization_view_t *view,
                    const ps2_object_master_t *master, ps2_object_player_t *owner,
                    float x, float y, float z) {
    if(ps2_func_1DC180(self, view, master, owner, x, y, z) < 0)
        return -1;
    self->fC5 = 0;
    if(self->vtable == NULL || self->vtable->create_actions == NULL)
        return object_error("func_139C80 vt+324 not ported");
    self->fCC = self->vtable->create_actions(self, view != NULL ? view->actions : NULL);
    return self->fCC != NULL ? 1 : object_error("func_139C80 actual action-list allocation failed");
}

int ps2_func_194C60(ps2_object_t *self, const ps2_object_initialization_view_t *view,
                    const ps2_object_master_t *master, ps2_object_player_t *owner,
                    int32_t enabled, float x, float y, float z) {
    if(ps2_func_139A10(self, view, master, owner, 0, x, y, z) < 0)
        return -1;
    return enabled != 0 ? ps2_func_194E90(self, view, master, owner, x, y, z) : 1;
}

int ps2_func_194E90(ps2_object_t *self, const ps2_object_initialization_view_t *view,
                    const ps2_object_master_t *master, ps2_object_player_t *owner,
                    float x, float y, float z) {
    if(self == NULL)
        return object_error("invalid func_194E90 object");
    for(size_t i = 0; i < 9; ++i)
        self->fD0[i] = NULL;
    self->fC6 = 0;
    self->fF4 = 0;
    self->fC7 = 0;
    self->fF8 = 0;
    if(ps2_func_139C80(self, view, master, owner, x, y, z) < 0)
        return -1;
    self->fFC = 0;
    ps2_func_26AD60(self, 0x80);
    return 1;
}

int ps2_func_272C20(ps2_object_t *self, const ps2_object_initialization_view_t *view,
                    const ps2_object_master_t *master, ps2_object_player_t *owner,
                    int32_t enabled, float x, float y, float z) {
    if(ps2_func_194C60(self, view, master, owner, 0, x, y, z) < 0)
        return -1;
    ps2_func_26AD60(self, 0x100);
    self->f10C = 0;
    ps2_func_26AD60(self, 0x400);
    self->f118 = 0;
    self->f10E = -1;
    self->f110 = self->f114 = -1.0f;
    self->f120 = 0.0f;
    self->f11A = 0;
    self->f124 = 0;
    self->f119 = 0;
    memset(self->f100, 0, sizeof(self->f100));
    return enabled != 0 ? ps2_func_272E80(self, view, master, owner, x, y, z) : 1;
}

int ps2_func_272E80(ps2_object_t *self, const ps2_object_initialization_view_t *view,
                    const ps2_object_master_t *master, ps2_object_player_t *owner,
                    float x, float y, float z) {
    int32_t cost = 0;
    if(self == NULL)
        return object_error("invalid func_272E80 object");
    self->fC8 = NULL;
    self->f124 = 0;
    ps2_func_26AD60(self, 0x200);
    self->f11C = 0;
    if(ps2_func_194E90(self, view, master, owner, x, y, z) < 0)
        return -1;
    if(self->owner->number == 0) {
        switch(self->master->unit_class) {
            case 40: case 42: case 58: case 14: case 11:
            case 1: case 38: case 41: case 9: case 10:
                break;
            default:
                ps2_func_26AD30(self, 0x80, 1);
                break;
        }
    }
    self->f118 = 0;
    if(self->vtable == NULL || self->vtable->create_behavior == NULL)
        return object_error("func_272E80 vt+374 not ported");
    if(self->vtable->create_behavior(self, view != NULL ? view->behaviors : NULL,
            view != NULL && view->paths != NULL ? view->paths->pools : NULL,
            view != NULL ? view->behavior_points : NULL) < 0)
        return -1;
    memcpy(&self->f120, &self->master->f148, sizeof(self->f120));
    self->f11A = 0;
    ps2_func_26AD60(self, 0x100);
    if(ps2_func_272A90(self, 1.0f) < 0)
        return -1;
    if(self->master->unit_class == 18 || self->master->unit_class == 53) {
        self->carried_amount = 100.0f;
        self->carried_resource = 34;
    }
    memset(self->f100, 0, sizeof(self->f100));
    if(self->owner->resources == NULL || self->owner->resource_count <= 65)
        return object_error("func_272E80 owner resource65 missing");
    self->f10C = object_signed_half((uint32_t)ps2_func_123350(
        1000.0f * self->owner->resources[65]));
    ps2_func_26AD60(self, 0x400);
    self->f10E = -1;
    self->f110 = self->f114 = -1.0f;
    if(self->master->type == 80)
        return 1;
    for(size_t i = 0; i < 3; ++i) {
        const ps2_object_cost_t *entry = &self->master->costs[i];
        if(entry->id >= 0 && entry->mode == 1)
            cost += entry->amount;
    }
    if(self->owner->vtable == NULL || self->owner->vtable->add_resource == NULL)
        return object_error("func_272E80 owner vt+7C not ported");
    if(self->owner->vtable->add_resource(self->owner, 98, (float)cost, 0) < 0)
        return -1;
    return self->owner->vtable->add_resource(self->owner, 164, (float)cost, 0) < 0 ? -1 : 1;
}

int ps2_func_26BA70(ps2_object_t *self, const ps2_object_initialization_view_t *view,
                    const ps2_object_master_t *master, ps2_object_player_t *owner,
                    float x, float y, float z) {
    const ps2_object_master_t *current;
    if(self == NULL || view == NULL || master == NULL || owner == NULL)
        return object_error("missing func_26BA70 object/master/owner/services");
    ps2_func_26AD60(self, 0x4000);
    if(master->unit_class == 51 || master->unit_class == 54)
        ps2_func_26AD30(self, 0x4000, 1);
    if(ps2_func_272E80(self, view, master, owner, x, y, z) < 0)
        return -1;
    self->pool_type = 80;
    self->state = 0;
    if(self->vtable == NULL || self->vtable->set_state == NULL)
        return object_error("func_26BA70 vt+70 not ported");
    if(self->vtable->set_state(self, 0) < 0)
        return -1;
    if(self->master == NULL || self->owner == NULL)
        return object_error("missing func_26BA70 post-state master/owner");
    if(ps2_func_207C30(self->owner, self->master->id, -1) < 0)
        return -1;
    current = self->master;
    if(current->unit_class == 51 || current->id == 357 || current->f1A0 != -1) {
        self->construction = (float)current->build_time;
    } else {
        if(current->build_time > 0) {
            const ps2_graphic_t *graphic = NULL;
            int16_t graphic_id = current->construction_graphic_id;
            if(graphic_id >= 0) {
                if(view->graphics == NULL || view->graphics->graphics == NULL ||
                   (size_t)graphic_id >= view->graphics->graphic_count)
                    return object_error("missing func_26BA70 construction graphic bank");
                graphic = view->graphics->graphics[graphic_id];
            }
            if(self->vtable == NULL || self->vtable->set_graphic == NULL)
                return object_error("func_26BA70 vt+4C not ported");
            if(self->vtable->set_graphic(self, view->graphics, graphic) < 0)
                return -1;
            current = self->master;
            if(current == NULL)
                return object_error("missing func_26BA70 post-graphic master");
            if(current->f1B0 != 0) {
                if(view->neighbors == NULL)
                    return object_error("missing func_26BA70 neighbor world");
                if(ps2_func_26E560(self, view->neighbors, 1) < 0)
                    return -1;
            }
            current = self->master;
            if(current == NULL)
                return object_error("missing func_26BA70 post-neighbor master");
            if(current->id == 50) {
                ps2_building_terrain_view_t terrain;
                if(view->building_terrain == NULL)
                    return object_error("missing func_26BA70 building terrain");
                terrain = *view->building_terrain;
                terrain.deferred = &self->f15A;
                if(ps2_func_270A20(self, &terrain, 29) < 0)
                    return -1;
            }
            current = self->master;
            if(current == NULL)
                return object_error("missing func_26BA70 post-terrain master");
            if(current->unit_class != 51)
                self->hitpoints = 1.0f;
        }
        self->construction = 0.0f;
    }
    current = self->master;
    if(current == NULL)
        return object_error("missing func_26BA70 construction master");
    if(current->build_time > 0 && current->unit_class != 51 && current->unit_class != 54) {
        if(view->motion == NULL || view->motion->base == NULL ||
           view->motion->base->obstructions == NULL)
            return object_error("missing func_26BA70 obstruction view");
        if(ps2_func_26E940(self, view->motion->base->obstructions) < 0)
            return -1;
    }
    current = self->master;
    if(current == NULL)
        return object_error("missing func_26BA70 post-obstruction master");
    if(current->f1B0 == 0 && current->unit_class != 51 && current->unit_class != 54)
        self->heading = (uint8_t)current->f170;
    self->f148 = 0;
    self->f130 = NULL;
    for(size_t i = 0; i < 4; ++i)
        self->child[i] = NULL;
    self->f144 = 0;
    if(self->owner == NULL || self->owner->registry == NULL || self->master == NULL ||
       view->overlap == NULL)
        return object_error("missing func_26BA70 overlap world");
    if(ps2_func_30FF80(self->owner->registry, view->overlap, self->owner->number,
                       self->master->id, 1, self->x, self->y) < 0)
        return -1;
    if(self->owner == NULL || self->owner->registry == NULL)
        return object_error("missing func_26BA70 post-overlap owner/world");
    self->owner->registry->forced = 0;
    for(size_t i = 0; i < 4; ++i) {
        int16_t id = master->f178[i];
        const ps2_object_master_t *child_master;
        ps2_object_t *child;
        if(id == -1)
            continue;
        if(id < 0 || owner->master == NULL || (size_t)id >= owner->master_count ||
           (child_master = owner->master[id]) == NULL ||
           child_master->create == NULL)
            return object_error("missing func_26BA70 child master factory");
        child = child_master->create(child_master, owner,
                                    x + master->f180[i], y + master->f190[i], z);
        self->child[i] = child;
        if(child != NULL) {
            child->f130 = self;
            current = self->master;
            if(current == NULL)
                return object_error("missing func_26BA70 post-factory master");
            if(current->unit_class != 39) {
                if(self->owner == NULL || self->owner->footprints == NULL)
                    return object_error("missing func_26BA70 child footprint list");
                if(ps2_func_1ECD00(self->owner->footprints, child) < 0)
                    return -1;
            }
        }
    }
    ps2_object_action_list_t **lists[] = {&self->f128, &self->f12C, &self->f14C};
    for(size_t i = 0; i < 3; ++i) {
        if(self->vtable == NULL || self->vtable->create_actions == NULL)
            return object_error("func_26BA70 vt+324 not ported");
        *lists[i] = self->vtable->create_actions(self, view->actions);
        if(*lists[i] == NULL)
            return object_error("func_26BA70 action-list allocation failed");
    }
    ps2_func_26AD60(self, 0x2000);
    self->f174 = 0;
    return 1;
}

int ps2_func_26B360(ps2_object_t *self, const ps2_object_initialization_view_t *view,
                    const ps2_object_master_t *master, ps2_object_player_t *owner,
                    int32_t enabled, float x, float y, float z) {
    uint32_t *cell;
    int registered;
    if(self == NULL)
        return object_error("invalid func_26B360 object");
    if(ps2_func_272C20(self, view, master, owner, 0, x, y, z) < 0)
        return -1;
    ps2_func_26AD60(self, 0x8000);
    self->f178 = -1;
    self->f130 = NULL;
    self->f127 = 0;
    self->f128 = NULL;
    self->f12C = NULL;
    self->f14C = NULL;
    self->f150 = NULL;
    self->f156 = self->f157 = self->f158 = self->f159 = 0;
    self->f154 = -1;
    self->f16C = 0;
    self->f126 = 0;
    ps2_func_26AD60(self, 0x800);
    ps2_func_26AD60(self, 0x1000);
    self->f16E = 0;
    ps2_func_26AD60(self, 0x2000);
    self->f174 = 0;
    self->f15A = 0xFF;
    for(size_t i = 0; i < 4; ++i)
        self->child[i] = NULL;
    self->f15B = 0;
    self->f164 = 0;
    self->f160 = self->f15C = 0.0f;
    self->f168 = self->f16A = -1;
    if(enabled != 0 && ps2_func_26BA70(self, view, master, owner, x, y, z) < 0)
        return -1;
    if(self->master == NULL)
        return object_error("missing func_26B360 current master");
    if(self->master->unit_class == 51 || self->master->unit_class == 54 ||
       ps2_func_26AD20(self, 0x800) != 0 ||
       (self->f130 != NULL && self->master->unit_class != 39))
        return 1;
    if(object_visibility_cell(self, self->x, self->y, &cell) < 0)
        return -1;
    if(self->owner->footprints == NULL)
        return object_error("missing func_26B360 visibility footprint list");
    registered = ps2_func_1ECBF0(self->owner->footprints, self, cell);
    if(registered < 0)
        return -1;
    return ps2_func_26AD30(self, 0x8000, (uint8_t)registered);
}

int ps2_func_26E940(ps2_object_t *self, ps2_obstruction_view_t *obstructions) {
    if(self == NULL)
        return object_error("invalid func_26E940 object");
    if(self->construction != 0.0f || ps2_func_26AD20(self, 0x800))
        return 1;
    if(ps2_func_1EDF20(obstructions, self) < 0)
        return -1;
    if(self->owner == NULL)
        return object_error("missing func_26E940 actual owner");
    if(ps2_func_1ECD00(self->owner->footprints, self) < 0)
        return -1;
    ps2_func_26AD60(self, 0x8000);
    ps2_func_26AD30(self, 0x800, 1);
    return 1;
}

int ps2_func_26E9C0(ps2_object_t *self, ps2_obstruction_view_t *obstructions) {
    int registered;
    if(self == NULL)
        return object_error("invalid func_26E9C0 object");
    if(!ps2_func_26AD20(self, 0x800))
        return 1;
    ps2_func_26AD60(self, 0x800);
    if(self->master == NULL)
        return object_error("missing func_26E9C0 master");
    if(self->master->unit_class != 51 && self->master->unit_class != 54 &&
       (self->f130 == NULL || self->master->unit_class == 39)) {
        uint32_t *cell;
        if(object_visibility_cell(self, self->x, self->y, &cell) < 0)
            return -1;
        registered = ps2_func_1ECBF0(self->owner->footprints, self, cell);
        if(registered < 0)
            return -1;
        ps2_func_26AD30(self, 0x8000, (uint8_t)registered);
    }
    if(ps2_func_1EDA80(obstructions, self) < 0)
        return -1;
    if(self->owner == NULL || self->owner->registry == NULL)
        return object_error("missing func_26E9C0 actual world clock");
    self->fC0 = self->owner->registry->timestamp;
    return 1;
}

static int object_tile_index(const ps2_scn_map_t *map, const ps2_scn_tile_t *tile) {
    uintptr_t base = (uintptr_t)map->tiles, address = (uintptr_t)tile;
    size_t index;
    if(address < base || (address - base) % sizeof(*tile) != 0)
        return object_error("foreign func_266D20 current tile");
    index = (address - base) / sizeof(*tile);
    if(index >= (size_t)map->width * (size_t)map->height)
        return object_error("out-of-map func_266D20 current tile");
    return (int)index;
}

int ps2_func_266D20(ps2_object_t *self, const ps2_object_motion_view_t *view,
                    float x, float y, float z, float *terrain_height) {
    ps2_scn_map_t *map;
    ps2_scn_tile_t *tile;
    ps2_scn_slope_t slope;
    int32_t tx, ty;
    float fx, fy, height, ignored, projected;
    if(self == NULL || terrain_height == NULL)
        return object_error("invalid func_266D20 object/output");
    if(self->f1C != NULL) {
        *terrain_height = 0.0f;
        return 1;
    }
    if(self->owner == NULL || self->owner->registry == NULL ||
       self->owner->registry->map == NULL || view == NULL)
        return object_error("missing func_266D20 owner map/view");
    map = self->owner->registry->map;
    if(map->tiles == NULL || map->width < 1 || map->width > 200 ||
       map->height < 1 || map->height > 200 ||
       !isfinite(view->limit_x) || view->limit_x < 1.0f || view->limit_x > 200.0f ||
       !isfinite(view->limit_y) || view->limit_y < 1.0f || view->limit_y > 200.0f)
        return object_error("invalid func_266D20 map/limits");
    if(x < 0.0f) x = 0.0f;
    if(!(x < view->limit_x)) x = view->limit_x - 0.001f; /* D_4E2810 */
    if(y < 0.0f) y = 0.0f;
    if(!(y < view->limit_y)) y = view->limit_y - 0.001f;
    tx = ps2_func_123350(x);
    ty = ps2_func_123350(y);
    fx = x - (float)tx;
    fy = y - (float)ty;
    if(tx >= map->width) tx = map->width - 1;
    if(tx < 0) tx = 0;
    if(ty >= map->height) ty = map->height - 1;
    if(ty < 0) ty = 0;
    tile = &map->tiles[(size_t)ty * (size_t)map->width + (size_t)tx];
    if(tile != self->tile) {
        if(view->map_objects == NULL || view->map_objects->map != map)
            return object_error("missing/mismatched func_266D20 global occupancy");
        if(self->tile != NULL) {
            int old = object_tile_index(map, self->tile);
            if(old < 0 || ps2_func_1D0B40(view->map_objects,
                    old % map->width, old / map->width, self) < 0)
                return -1;
        }
        if(ps2_func_1D0CB0(view->map_objects, tx, ty, self) < 0)
            return -1;
        if(self->tile != NULL) {
            if(self->vtable == NULL || self->vtable->remove_vision == NULL)
                return object_error("missing func_266D20 vt+F8 vision removal");
            if(self->vtable->remove_vision(self, self->owner, 0, -1, 0) < 0)
                return -1;
        }
        self->x = x;
        self->y = y;
        self->z = z;
        self->tile = tile;
        if(self->state == 2) {
            if(self->vtable == NULL || self->vtable->reveal == NULL)
                return object_error("missing func_266D20 vt+F4 vision reveal");
            if(self->vtable->reveal(self, self->owner, 0, -1, 0) < 0)
                return -1;
        }
    } else {
        self->x = x;
        self->y = y;
        self->z = z;
    }
    if(ps2_func_3675D0(self, &height) < 0)
        return -1;
    if(height > 0.0f && ps2_func_1EDA80(view->obstructions, self) < 0)
        return -1;
    slope = ps2_scn_tile_slope(tile->f04, fx, fy);
    if(self->tile == NULL)
        return object_error("missing func_266D20 post-callback tile");
    height = (float)self->tile->elevation + slope.height;
    if(self->vtable == NULL || self->vtable->set_elevation == NULL)
        return object_error("missing func_266D20 vt+48 elevation setter");
    if(self->vtable->set_elevation(self, height, &ignored) < 0)
        return -1;
    projected = ((1.0f + slope.bias) + fy) - fx;
    ps2_object_screen_anchors_t offsets;
    object_screen_offsets(view->scale_x, view->scale_y, fx, fy, projected,
                            self->z, height, &offsets);
    self->screen_x = offsets.sprite_x;
    self->screen_y = offsets.sprite_y;
    self->ground_x = offsets.ground_x;
    self->ground_y = offsets.ground_y;
    *terrain_height = height;
    return 1;
}

static int motion_emit(const ps2_object_derived_motion_view_t *view, int32_t graphic,
                         uint8_t direction, uint32_t flags, float x, float y, float z) {
    if(view->effects == NULL || view->graphics == NULL || graphic < 0 ||
       (size_t)graphic >= view->graphic_count || view->graphics[graphic] == NULL)
        return object_error("missing func_1DCFE0 real effect manager/graphic");
    return ps2_func_260AB0(view->effects, view->graphics[graphic], direction, flags, -1,
                            x, y, z, view->emission) != NULL ? 1 : -1;
}

static const ps2_object_terrain_effect_t *motion_terrain(
    const ps2_object_terrain_effect_bank_t *bank, uint8_t terrain) {
    if(bank->records == NULL || (size_t)terrain >= bank->count) {
        object_error("invalid func_1DCFE0 terrain effect records");
        return NULL;
    }
    return &bank->records[terrain];
}

int ps2_func_1DCFE0(ps2_object_t *self, const ps2_object_derived_motion_view_t *view,
                    float x, float y, float z, float *terrain_height) {
    const ps2_object_master_t *master;
    ps2_scn_tile_t *previous_tile;
    float old_x, old_y, old_z, speed, height;
    int previous_flag;
    if(self == NULL || self->master == NULL || view == NULL || terrain_height == NULL)
        return object_error("invalid func_1DCFE0 object/master/view/output");
    master = self->master;
    if(master->trail_mode != 0 && self->tile != NULL && master->trail_master_id != -1) {
        const ps2_object_master_t *trail;
        int32_t id = master->trail_master_id;
        if(self->owner == NULL || self->owner->master == NULL || id < 0 ||
           (size_t)id >= self->owner->master_count)
            return object_error("invalid func_1DCFE0 actual trail master table");
        trail = self->owner->master[id];
        if(trail != NULL && master->trail_mode == 1) {
            if(motion_emit(view, trail->standing_graphic_id, self->heading, 0,
                             self->x, self->y, self->z) < 0)
                return -1;
        } else if(trail != NULL && master->trail_mode == 2) {
            float dx = x - self->x, dy = y - self->y, dz = z - self->z;
            /* Keep the original float32 product rounding, without host FMA. */
            volatile float squared_x = dx * dx, squared_y = dy * dy, squared_z = dz * dz;
            float squared = squared_x;
            float total;
            int16_t count;
            squared += squared_y;
            squared += squared_z;
            total = self->trail_accumulator + sqrtf(squared);
            count = object_signed_half((uint32_t)ps2_func_123350(total / master->trail_spacing));
            if(count > 0) {
                float trail_x = self->x, trail_y = self->y, trail_z = self->z;
                dx /= (float)count;
                dy /= (float)count;
                dz /= (float)count;
                for(int32_t i = 0; i < count; ++i) {
                    if(motion_emit(view, trail->standing_graphic_id, self->heading, 0,
                                     trail_x, trail_y, trail_z) < 0)
                        return -1;
                    trail_x += dx;
                    trail_y += dy;
                    trail_z += dz;
                }
                volatile float consumed = (float)count * self->master->trail_spacing;
                self->trail_accumulator = total - consumed;
            } else {
                self->trail_accumulator += total;
            }
        }
    }
    previous_tile = self->tile;
    old_x = self->x;
    old_y = self->y;
    old_z = self->z;
    previous_flag = ps2_func_26AD20(self, 0x20);
    if(self->vtable == NULL || self->vtable->speed == NULL)
        return object_error("func_1DCFE0 speed vt+0x114 not ported");
    if(self->vtable->speed(self, &speed) < 0)
        return -1;
    if(!(speed <= 1.0e-7f)) {
        const ps2_scn_map_t *map;
        float half, lower;
        if(self->owner == NULL || self->owner->registry == NULL ||
           self->owner->registry->map == NULL)
            return object_error("missing func_1DCFE0 actual owner map");
        map = self->owner->registry->map;
        if(map->width < 1 || map->width > 200)
            return object_error("invalid func_1DCFE0 owner map width");
        half = self->master->size_x;
        lower = 0.01f + half;
        if(x < lower)
            x = lower;
        else if(!(x <= (float)map->width - lower))
            x = ((float)map->width - half) - 0.01f;
        half = self->master->size_y;
        lower = 0.01f + half;
        if(y < lower)
            y = lower;
        else if(!(y <= (float)map->width - lower))
            y = ((float)map->width - half) - 0.01f;
    }
    if(ps2_func_266D20(self, view->base, x, y, z, &height) < 0)
        return -1;
    if(self->master->terrain_effect_id >= 0 && self->tile != NULL) {
        const ps2_object_terrain_effect_bank_t *bank;
        const ps2_object_terrain_effect_t *entry;
        uint8_t terrain = self->tile->terrain;
        int current_flag;
        if(view->terrain_effects == NULL ||
           (size_t)self->master->terrain_effect_id >= view->terrain_effect_count)
            return object_error("missing func_1DCFE0 actual terrain effect bank");
        bank = &view->terrain_effects[self->master->terrain_effect_id];
        current_flag = ps2_func_26AD20(self, 0x20);
        if(previous_flag != 0 && previous_tile != NULL) {
            if(current_flag != 0) {
                if(previous_tile->terrain != terrain) {
                    entry = motion_terrain(bank, terrain);
                    if(entry == NULL)
                        return -1;
                    if(entry->f04 > 0 &&
                       motion_emit(view, entry->f04, self->heading, 8, self->x, self->y, self->z) < 0)
                        return -1;
                    entry = motion_terrain(bank, previous_tile->terrain);
                    if(entry == NULL)
                        return -1;
                    if(entry->f00 > 0 &&
                       motion_emit(view, entry->f04, self->heading, 8, old_x, old_y, old_z) < 0)
                        return -1;
                } else {
                    entry = motion_terrain(bank, terrain);
                    if(entry == NULL)
                        return -1;
                    if(entry->f08 > 0) {
                        float cadence = (float)entry->f0C;
                        int32_t now_x = ps2_func_123350(self->x * cadence);
                        int32_t before_x = ps2_func_123350(old_x * cadence);
                        int32_t now_y = ps2_func_123350(self->y * cadence);
                        int32_t before_y = ps2_func_123350(old_y * cadence);
                        if((now_x != before_x || now_y != before_y) &&
                           motion_emit(view, entry->f08, self->heading, 0, self->x, self->y, self->z) < 0)
                            return -1;
                    }
                }
            } else {
                entry = motion_terrain(bank, previous_tile->terrain);
                if(entry == NULL)
                    return -1;
                if(entry->f00 > 0 &&
                   motion_emit(view, entry->f00, self->heading, 8, old_x, old_y, old_z) < 0)
                    return -1;
            }
        } else if(current_flag != 0 && previous_tile != NULL) {
            entry = motion_terrain(bank, terrain);
            if(entry == NULL)
                return -1;
            if(entry->f04 > 0 &&
               motion_emit(view, entry->f04, self->heading, 8, self->x, self->y, self->z) < 0)
                return -1;
        }
    }
    if(!(fabsf(self->x - self->f90) <= 1.0e-7f) ||
       !(fabsf(self->y - self->f98) <= 1.0e-7f) ||
       !(fabsf(self->z - self->f94) <= 1.0e-7f)) {
        self->fC0 = view->world_timestamp;
        self->f90 = self->x;
        self->f94 = self->z;
        self->f98 = self->y;
    }
    *terrain_height = height;
    return 1;
}

int ps2_func_197E40(ps2_object_t *self, const ps2_object_derived_motion_view_t *view,
                    float x, float y, float z, float *terrain_height) {
    int32_t old_x, old_y;
    float height;
    if(self == NULL || terrain_height == NULL)
        return object_error("invalid func_197E40 object/output");
    old_x = ps2_func_123350(self->x);
    old_y = ps2_func_123350(self->y);
    if(ps2_func_1DCFE0(self, view, x, y, z, &height) < 0)
        return -1;
    if(self->id >= 0) {
        int32_t tile_x = ps2_func_123350(self->x);
        int32_t tile_y = ps2_func_123350(self->y);
        if(tile_x != old_x || tile_y != old_y) {
            for(size_t i = 0; i < 9; ++i) {
                if(self->fD0[i] != NULL) {
                    self->fD0[i][6] = (uint8_t)tile_x;
                    self->fD0[i][7] = (uint8_t)tile_y;
                }
            }
        }
    }
    *terrain_height = height;
    return 1;
}

static ps2_scn_map_t *motion_footprint(const ps2_object_t *self, int32_t bounds[4]) {
    if(self->master == NULL || self->owner == NULL || self->owner->registry == NULL ||
       self->owner->registry->map == NULL) {
        object_error("missing func_26F9E0 actual master/owner map");
        return NULL;
    }
    bounds[0] = ps2_func_123350(self->x - self->master->size_x);
    bounds[1] = ps2_func_123350(self->y - self->master->size_y);
    bounds[2] = ps2_func_123350((self->x + self->master->size_x) - 0.01f);
    bounds[3] = ps2_func_123350((self->y + self->master->size_y) - 0.01f);
    return self->owner->registry->map;
}

int ps2_object_clear_region(ps2_object_t *self) {
    int32_t bounds[4];
    ps2_scn_map_t *map;
    if(self->tile == NULL || self->f130 != NULL)
        return 1;
    map = motion_footprint(self, bounds);
    return map == NULL || ps2_func_1CA430(map, bounds[0], bounds[1], bounds[2], bounds[3]) < 0
               ? -1 : 1;
}

/* DC: the marks of 26F9E0 on the ground, for an object of a saved game. Those
 * of the shape it was placed with: a captured one can be of another kind now. */
int ps2_object_mark_region(ps2_object_t *self, ps2_scn_region_table_t *regions) {
    int32_t bounds[4];
    ps2_scn_map_t *map = motion_footprint(self, bounds);
    if(map == NULL)
        return -1;
    if(self->fC6 > 0 && self->fC6 <= regions->count) {
        uint8_t shape[4];
        memcpy(shape, &regions->regions[self->fC6 - 1], sizeof shape);
        bounds[0] = ps2_func_123350(self->x) - shape[0];
        bounds[1] = ps2_func_123350(self->y) - shape[1];
        bounds[2] = ps2_func_123350(self->x) + shape[2];
        bounds[3] = ps2_func_123350(self->y) + shape[3];
    }
    return self->tile == NULL || self->f130 != NULL ? 1 :
           ps2_func_1CA180(map, regions, ps2_func_123350(self->x), ps2_func_123350(self->y),
                           bounds[0], bounds[1], bounds[2], bounds[3]);
}

int ps2_func_26F9E0(ps2_object_t *self, const ps2_object_derived_motion_view_t *view,
                    float x, float y, float z, float *terrain_height) {
    ps2_scn_map_t *map;
    int32_t bounds[4];
    float height;
    if(self == NULL || terrain_height == NULL)
        return object_error("invalid func_26F9E0 object/output");
    if(self->tile != NULL && self->f130 == NULL) {
        map = motion_footprint(self, bounds);
        if(map == NULL || ps2_func_1CA430(map, bounds[0], bounds[1], bounds[2], bounds[3]) < 0)
            return -1;
    }
    if(ps2_func_197E40(self, view, x, y, z, &height) < 0)
        return -1;
    if(self->tile != NULL && self->f130 == NULL) {
        int32_t tile_x = ps2_func_123350(self->x);
        int32_t tile_y = ps2_func_123350(self->y);
        int region;
        map = motion_footprint(self, bounds);
        if(map == NULL)
            return -1;
        if(ps2_func_1CA180(map, view->regions, tile_x, tile_y,
                            bounds[0], bounds[1], bounds[2], bounds[3]) < 0)
            return -1;
        region = ps2_func_1CA7F0(map, view->regions, tile_x, tile_y,
                                 bounds[0], bounds[1], bounds[2], bounds[3]);
        if(region < 0)
            return -1;
        self->fC6 = (uint8_t)region;
        self->fC7 = (uint8_t)ps2_func_123350(
            0.5f + (self->master->size_x + self->master->size_y) / 2.0f);
    }
    *terrain_height = height;
    return 1;
}

int ps2_func_367EE0(ps2_object_t *self, const ps2_object_derived_motion_view_t *view,
                    float x, float y, float z, float *terrain_height) {
    if(self == NULL)
        return object_error("invalid func_367EE0 object");
    if(self->pool_type < 30)
        return ps2_func_266D20(self, view != NULL ? view->base : NULL, x, y, z, terrain_height);
    if(self->pool_type < 50)
        return ps2_func_1DCFE0(self, view, x, y, z, terrain_height);
    if(self->pool_type < 80)
        return ps2_func_197E40(self, view, x, y, z, terrain_height);
    return ps2_func_26F9E0(self, view, x, y, z, terrain_height);
}

int ps2_func_186010(const ps2_object_registry_t *world, ps2_object_player_t **player) {
    if(player == NULL)
        return object_error("missing func_186010 player output");
    *player = NULL;
    if(world == NULL || world->player_count == 0 || world->current_player < 0 ||
       (size_t)world->current_player >= world->player_count)
        return 1;
    if(world->players == NULL)
        return object_error("missing func_186010 world player array");
    *player = world->players[world->current_player];
    return 1;
}

int ps2_func_1DEA80(const ps2_object_t *self, float *speed) {
    if(self == NULL || self->master == NULL || speed == NULL)
        return object_error("invalid func_1DEA80 object/master/output");
    if(self->graphic != NULL && !(self->graphic->speed_multiplier <= 0.0f))
        *speed = self->master->speed * self->graphic->speed_multiplier;
    else
        *speed = self->master->speed;
    return 1;
}

int ps2_func_2796A0(const ps2_object_t *self, float *speed) {
    if(self == NULL || speed == NULL)
        return object_error("invalid func_2796A0 object/output");
    if(self->f124 > 0) {
        *speed = 0.0f;
        return 1;
    }
    return ps2_func_1DEA80(self, speed);
}

int ps2_func_1E2C90(const ps2_object_t *self, int32_t terrain, float *speed) {
    (void)terrain;
    return ps2_func_1DEA80(self, speed);
}

int ps2_func_26F8A0(const ps2_object_t *self, const ps2_object_production_sound_view_t *view) {
    int32_t pan = 0, attenuation = 0;
    int status;
    if(self == NULL || view == NULL)
        return object_error("invalid func_26F8A0 object/view");
    status = ps2_func_26A700(self, view->audio, &pan, &attenuation);
    if(status <= 0)
        return status;
    if(view->sound == NULL)
        return 0;
    if(ps2_func_25F6E0(view->sound, view->playback, pan, attenuation, -1, -1) < 0)
        return -1;
    return 1;
}

int ps2_func_26A700(const ps2_object_t *self, const ps2_object_audio_view_t *view,
                    int32_t *pan, int32_t *attenuation) {
    const ps2_scn_map_t *map;
    ps2_object_player_t *camera_player;
    int32_t x, y, visible;
    if(self == NULL || view == NULL || pan == NULL || attenuation == NULL)
        return object_error("invalid func_26A700 object/view/outputs");
    x = ps2_func_123350(self->x);
    y = ps2_func_123350(self->y);
    if(ps2_func_186010(view->game_world, &camera_player) < 0)
        return -1;
    if(camera_player == NULL || camera_player->visibility == NULL)
        return 0;
    if(x < 0 || y < 0) {
        *pan = 0;
        *attenuation = -5000;
        return 0;
    }
    if(self->owner == NULL || self->owner->registry == NULL ||
       self->owner->registry->map == NULL)
        return object_error("missing func_26A700 owner world/map");
    map = self->owner->registry->map;
    if(map->width < 1 || map->width > 200 || map->height < 1 || map->height > 200)
        return object_error("invalid func_26A700 map dimensions");
    if(x >= map->width || y >= map->height) {
        *pan = 0;
        *attenuation = -5000;
        return 0;
    }
    visible = ps2_func_1378C0(camera_player->visibility, x, y);
    if(visible < 0)
        return -1;
    if(visible != 0x0F &&
       (view->map_f8ECE != 0 || (visible != 0x80 && (visible != 0 || view->map_f8ECD == 0)))) {
        *pan = 0;
        *attenuation = -5000;
        return 0;
    }
    if(view->viewport_height == 0)
        return object_error("zero func_26A700 viewport height");
    return ps2_sound_project_levels(self->x - view->camera_x, self->y - view->camera_y,
                                     view->world_fA4, self->screen_y, view->viewport_height,
                                     pan, attenuation);
}

int ps2_func_267380(ps2_object_t *self, float elevation, float *result) {
    if(self == NULL || self->master == NULL || result == NULL)
        return object_error("invalid func_267380 object/master/output");
    if(self->master->elevation_mode == 0 ||
       (self->master->elevation_mode == 1 && self->z < elevation))
        self->z = elevation;
    *result = self->z;
    return 1;
}

int ps2_func_1DD650(ps2_object_t *self, float elevation, float *result) {
    if(ps2_func_267380(self, elevation, result) < 0)
        return -1;
    if(elevation == self->z) {
        if(ps2_func_26AD30(self, 0x20, 1) < 0)
            return -1;
    } else if(ps2_func_26AD60(self, 0x20) < 0) {
        return -1;
    }
    if(self->tile == NULL && ps2_func_26AD60(self, 0x20) < 0)
        return -1;
    return 1;
}

int ps2_func_367F60(ps2_object_t *self, float elevation, float *result) {
    if(self == NULL)
        return object_error("invalid func_367F60 object");
    return self->pool_type < 30 ? ps2_func_267380(self, elevation, result)
                                : ps2_func_1DD650(self, elevation, result);
}

int ps2_func_26A460(const ps2_object_t *self) {
    float height;
    int32_t x0, y0, x1, y1;
    uint32_t x0_word, y0_word;
    if(self == NULL || self->master == NULL || self->owner == NULL ||
       self->owner->registry == NULL || self->owner->registry->map == NULL)
        return object_error("invalid func_26A460 object/master/world map");
    x0_word = (uint32_t)ps2_func_123350(self->x - self->master->size_x);
    y0_word = (uint32_t)ps2_func_123350(self->y - self->master->size_y);
    if(ps2_func_3675D0(self, &height) < 0)
        return -1;
    y0_word -= (uint32_t)ps2_func_123350(height) + 1u;
    x0_word -= 1u;
    memcpy(&x0, &x0_word, sizeof(x0));
    memcpy(&y0, &y0_word, sizeof(y0));
    x1 = ps2_func_123350(self->x + self->master->size_x);
    y1 = ps2_func_123350(self->y + self->master->size_y);
    return ps2_func_1C9E00(self->owner->registry->map, x0, y0, x1, y1, 0);
}

int ps2_func_26AC40(const ps2_object_t *self, int32_t mode) {
    float value;
    if(self == NULL)
        return object_error("invalid func_26AC40 object");
    if(mode == 2) {
        if(self->vtable == NULL || self->vtable->speed == NULL)
            return object_error("missing func_26AC40 object vt+114");
        if(self->vtable->speed(self, &value) < 0)
            return -1;
        return value == 0.0f;
    }
    if(mode == 1) {
        if(ps2_func_3675D0(self, &value) < 0)
            return -1;
        if(value <= 0.0f)
            return 0;
        return !(self->master->size_x <= 0.0f || self->master->size_y <= 0.0f);
    }
    return mode == 3 || mode == 4;
}

int ps2_func_26AD20(const ps2_object_t *self, uint32_t mask) {
    if(self == NULL)
        return object_error("invalid func_26AD20 object");
    return (self->flags & mask) != 0;
}

int ps2_func_26AD30(ps2_object_t *self, uint32_t mask, int32_t enabled) {
    if(self == NULL)
        return object_error("invalid func_26AD30 object");
    if(enabled != 0)
        self->flags = (uint16_t)(self->flags | mask);
    else
        self->flags = (uint16_t)(self->flags & ~mask);
    return 1;
}

int ps2_func_26AD60(ps2_object_t *self, uint32_t mask) {
    if(self == NULL)
        return object_error("invalid func_26AD60 object");
    self->flags = (uint16_t)(self->flags & ~mask);
    return 1;
}

int ps2_func_26A300(ps2_object_t *self, int32_t id) {
    int32_t *ids;
    if(self == NULL)
        return object_error("invalid func_26A300 object");
    if(self->f5E <= self->f5C) {
        const int slots = self->f5E == 0 ? 0x18 : self->f5C * 2;
        if(slots > INT16_MAX || (ids = malloc((size_t)slots * sizeof *ids)) == NULL)
            return object_error("no memory for func_26A300");
        for(int i = 0; i < slots; ++i)
            ids[i] = self->f58 != NULL && i < self->f5C ? ((const int32_t *)self->f58)[i] : -1;
        free(self->f58);
        self->f58 = ids;
        self->f5E = (int16_t)slots;
    }
    ((int32_t *)self->f58)[self->f5C++] = id;
    return 1;
}

int ps2_func_26A420(ps2_object_t *self) {
    if(self == NULL)
        return object_error("invalid func_26A420 object");
    self->f5C = 0;
    if(self->f58 != NULL) {
        free(self->f58);
        self->f58 = NULL;
    }
    self->f5E = 0;
    return 1;
}

int ps2_func_152190(ps2_object_t *self, ps2_path_pools_t *paths) {
    (void)self;
    (void)paths;
    return 1;
}

static int object_motion_height(ps2_object_t *self, ps2_path_pools_t *paths,
                                  float value, size_t row) {
    if(self == NULL)
        return object_error("invalid original motion-height object");
    if(self->fBC == NULL && value != 0.0f) {
        self->fBC = ps2_func_1FC3B0(paths);
        if(self->fBC == NULL)
            return -1;
    }
    if(self->fBC != NULL)
        self->fBC->vectors[row][2] = value;
    return 1;
}

int ps2_func_1DFEF0(ps2_object_t *self, ps2_path_pools_t *paths, float value) {
    return object_motion_height(self, paths, value, 0);
}

int ps2_func_1DFF80(ps2_object_t *self, ps2_path_pools_t *paths, float value) {
    return object_motion_height(self, paths, value, 1);
}

int ps2_func_1DEB30(ps2_object_t *self, int32_t enabled) {
    return ps2_func_26AD30(self, 0x40, enabled);
}

int ps2_func_1E02D0(ps2_object_t *self, ps2_path_pools_t *paths) {
    if(self == NULL)
        return object_error("invalid func_1E02D0 object");
    if(self->vtable == NULL || self->vtable->set_motion_258 == NULL)
        return object_error("missing func_1E02D0 object vt+258");
    if(self->vtable->set_motion_258(self, paths, 0.0f) < 0)
        return -1;
    if(self->vtable == NULL || self->vtable->set_motion_260 == NULL)
        return object_error("missing func_1E02D0 object vt+260");
    if(self->vtable->set_motion_260(self, paths, 0.0f) < 0)
        return -1;
    if(self->vtable == NULL || self->vtable->set_motion_flag == NULL)
        return object_error("missing func_1E02D0 object vt+144");
    if(self->vtable->set_motion_flag(self, 0) < 0)
        return -1;
    return ps2_func_26A420(self);
}

int ps2_func_1C56E0(const ps2_object_master_t *self, int32_t terrain, float *value) {
    (void)self;
    (void)terrain;
    if(value == NULL)
        return object_error("missing original master58 float output");
    *value = 0x1.fffffep+127f;
    return 1;
}

int ps2_func_1C56F0(const ps2_object_master_t *self, int32_t terrain, float *value) {
    (void)self;
    (void)terrain;
    if(value == NULL)
        return object_error("missing original master5C float output");
    *value = -0x1.fffffep+127f;
    return 1;
}

int ps2_func_1C2AE0(const ps2_object_master_t *self, float *value) {
    if(self == NULL || value == NULL)
        return object_error("missing original master64 master/output");
    *value = self->fBC;
    return 1;
}

int ps2_func_1C3060(const ps2_object_master_t *self, int32_t terrain, float *value) {
    (void)self;
    (void)terrain;
    if(value == NULL)
        return object_error("missing original base master58 float output");
    *value = 0.0f;
    return 1;
}

int ps2_func_1C3070(const ps2_object_master_t *self, int32_t terrain, float *value) {
    return ps2_func_1C3060(self, terrain, value);
}

int ps2_func_1C3090(const ps2_object_master_t *self, float *value) {
    return ps2_func_1C56E0(self, 0, value);
}

int ps2_func_1E2E10(const ps2_object_t *self, const float current[3],
                    const float goal[3], float step, int32_t *changed,
                    float *angle, float scratch[3]) {
    float value, rate, cross[3];
    int status;
    if(self == NULL || changed == NULL || angle == NULL)
        return object_error("missing original turn object/outputs");
    if(ps2_func_3154A0(goal, current, &value) < 0)
        return -1;
    if(self->master == NULL || self->master->turn_rate == NULL)
        return object_error("missing original turn master vt+64");
    status = self->master->turn_rate(self->master, &rate);
    if(status < 0)
        return -1;
    if(status != 1)
        return object_error("invalid original turn master64 native status");
    volatile float limit = step * rate;
    if(value <= limit)
        *changed = 0;
    else {
        value = value < 0.0f ? -limit : limit;
        *changed = 1;
    }
    if(ps2_func_3151E0(cross, goal, current, scratch) < 0)
        return -1;
    if(!(cross[1] <= 0.0f))
        value = -value;
    *angle = value;
    return 1;
}

int ps2_func_1E0340(const ps2_object_t *self, float base, float factor,
                    float step, float *speed) {
    if(self == NULL || speed == NULL || self->owner == NULL ||
       self->owner->registry == NULL)
        return object_error("missing func_1E0340 object/output/owner/world");
    volatile float product = step * factor;
    float requested = base + product;
    ps2_group_t *group;
    if(ps2_func_333B30(self->owner->registry->groups, self->f64, &group) < 0)
        return -1;
    if(group != NULL) {
        if(group->motion_gate_70 == NULL)
            return object_error("func_1E0340 group vt+70 not ported");
        int gate = group->motion_gate_70(group);
        if(gate < 0)
            return -1;
        if(gate > 1)
            return object_error("invalid func_1E0340 native group70 result");
        int use_members = gate != 0;
        if(!use_members) {
            gate = ps2_func_1B8C80(group, self->id);
            if(gate < 0)
                return -1;
            use_members = gate == 0;
        }
        if(use_members) {
            int32_t state;
            if(ps2_func_1B94D0(group, self->id, &state) < 0)
                return -1;
            if(state == 2) {
                *speed = 0.0f;
                return 1;
            }
            if(ps2_func_1B94D0(group, self->id, &state) < 0)
                return -1;
            if(state != -1) {
                *speed = group->fB0;
                return 1;
            }
            if(requested < 10.0f) {
                *speed = requested < 0.0f ? 0.0f : requested;
                return 1;
            }
        }
    }
    if(self->master == NULL)
        return object_error("missing func_1E0340 master");
    float limit = self->master->speed;
    if(self->graphic != NULL && !(self->graphic->speed_multiplier <= 0.0f))
        limit *= self->graphic->speed_multiplier;
    *speed = requested <= limit ? (requested < 0.0f ? 0.0f : requested) : limit;
    return 1;
}

static int object_motion_graphic(ps2_object_t *self,
                                  const ps2_object_graphic_view_t *view,
                                  const ps2_graphic_t *graphic) {
    if(graphic == NULL)
        return 0;
    if(self->vtable == NULL || self->vtable->set_graphic == NULL)
        return object_error("missing original walking graphic vt+4C");
    int status = self->vtable->set_graphic(self, view, graphic);
    if(status < 0)
        return -1;
    return status == 1 ? 1 : object_error("invalid original walking graphic native4C status");
}

int ps2_func_1E3650(ps2_object_t *self, const ps2_object_graphic_view_t *view) {
    if(self == NULL || self->master == NULL)
        return object_error("missing func_1E3650 object/master");
    return object_motion_graphic(self, view, self->master->secondary_walking_graphic);
}

int ps2_func_1E3690(ps2_object_t *self, const ps2_object_graphic_view_t *view) {
    if(self == NULL || self->master == NULL)
        return object_error("missing func_1E3690 object/master");
    return object_motion_graphic(self, view, self->master->walking_graphic);
}

static int32_t object_wrap_add(int32_t value, int32_t delta) {
    uint32_t word = (uint32_t)value + (uint32_t)delta;
    int32_t result;
    memcpy(&result, &word, sizeof(result));
    return result;
}

static void object_tick_cached(const ps2_object_t *self, float point[3]) {
    point[0] = self->f90;
    point[1] = self->f94;
    point[2] = self->f98;
}

static int object_tick_virtual_status(int status) {
    return status == 1 ? 1 : status < 0 ? -1 :
                                  object_error("invalid original tick virtual status");
}

static int object_tick_stop(ps2_object_t *self, const ps2_object_motion_tick_view_t *view) {
    if(self->vtable == NULL || self->vtable->stop_motion == NULL)
        return object_error("missing original tick vt+274");
    return object_tick_virtual_status(self->vtable->stop_motion(self,
                   view->game_world == NULL ? NULL : view->game_world->pools));
}

static int object_tick_target_distance(const ps2_object_t *self, const ps2_object_t *target,
                    const ps2_object_motion_tick_view_t *view, int mode, float *distance) {
    if(ps2_func_2690D0(self, target, distance) < 0)
        return -1;
    float range = mode == 0 ? 0.0f : self->fB4->f14;
    if(mode != 0) {
        *distance -= range;
        if(mode == 1)
            *distance -= 0.1f;
    }
    if(target->master == NULL)
        return object_error("missing original tick target master");
    if(target->master->unit_class != 39)
        return 1;
    if(view->game_registry == NULL)
        return object_error("missing original tick global member registry");
    for(int32_t index = 0; index < 2; ++index) {
        int32_t id;
        if(target->vtable == NULL || target->vtable->motion_member_id == NULL)
            return object_error("missing original tick target vt+2C4");
        if(object_tick_virtual_status(target->vtable->motion_member_id(target, index, &id)) < 0)
            return -1;
        ps2_object_t *member = ps2_func_332E60(view->game_registry, id);
        if(member == NULL)
            continue;
        float value;
        if(ps2_func_2690D0(member, self, &value) < 0)
            return -1;
        if(mode != 0)
            value -= self->fB4->f14;
        if(mode != 2)
            value -= 0.1f;
        if(value < *distance)
            *distance = value;
    }
    return 1;
}

static int object_tick_ignore(ps2_object_t *self, ps2_object_t *target,
                              const ps2_object_motion_tick_view_t *view) {
    if(ps2_func_1DBB80(view->ignored) < 0 ||
       ps2_func_1DBB90(self, view->ignored) < 0)
        return -1;
    return target == NULL ? 1 : ps2_func_1DBB90(target, view->ignored);
}

static int object_tick_workspace(const ps2_object_motion_tick_view_t *view,
                                  ps2_object_point_workspace_t **workspace) {
    if(view->point == NULL || view->point->workspace == NULL ||
       view->segment == NULL || view->segment->point == NULL ||
       view->segment->point->workspace != view->point->workspace)
        return object_error("missing/mismatched original tick shared hit workspace");
    *workspace = view->point->workspace;
    return 1;
}

static int object_tick_grid_route(ps2_object_t *self,
                    const ps2_object_motion_tick_view_t *view,
                    ps2_path_grid_view_t *grid, ps2_path_node_t *output,
                    const ps2_path_node_t *source) {
    float goal[3], extent = 0.0f;
    if(view->detached == NULL)
        return object_error("missing original tick detached-search recovery output");
    if(*view->detached != NULL)
        return object_error("unrecovered original tick detached search constructor");
    if(self->fB4->f18 != -1) {
        ps2_object_t *target = ps2_func_332E60(view->game_registry, self->fB4->f18);
        if(target != NULL) {
            if(target->master == NULL)
                return object_error("missing original tick extent target master");
            extent = target->master->size_x;
        }
    }
    if(ps2_func_1FD4E0(goal, source, self->fB4->f10) < 0)
        return -1;
    return ps2_func_1D2DE0(grid, output, 0, NULL, 0, self->f90, self->f98,
                          goal[0], goal[2], extent + self->master->size_x,
                          self->fB4->f14, view->detached);
}

#define MOTION_TRY(call) do { if((call) < 0) return -1; } while(0)

int ps2_func_1E0500(ps2_object_t *self, const ps2_object_motion_tick_view_t *view) {
    int gate = ps2_func_26AC40(self, 2);
    if(gate < 0)
        return -1;
    if(gate)
        return 1;
    if(self == NULL || self->owner == NULL || self->owner->registry == NULL || view == NULL)
        return object_error("missing original tick object/owner/world/resources");
    float step, target_distance, child_distance, waypoint_distance, alternative_distance;
    float cached[3], goal[3], direction[3] = {0}, reached[3] = {0}, next[3] = {0};
    float point[3], delta[3], p[3], q[3], original_delta[3], angle;
    ps2_path_node_t *node, *built;
    ps2_path_chain_t *replacement;
    ps2_object_t *target;
    ps2_path_grid_view_t *grid;
    int32_t attempts = 0, allowed_count = 0, result, found, attach_mode;
    const float epsilon = 0x1.ad7f2ap-24f;
    MOTION_TRY(ps2_func_333EB0(view->owner_world, &step));
    if(self->fB4 != NULL) {
        float wait;
        memcpy(&wait, &self->fB4->f1C, sizeof(wait));
        if(!(wait <= 0.0f)) {
            wait -= step;
            memcpy(&self->fB4->f1C, &wait, sizeof(wait));
            memcpy(&wait, &self->fB4->f1C, sizeof(wait));
            if(!(wait <= 0.0f)) {
                MOTION_TRY(object_tick_stop(self, view));
                return 0;
            }
            self->fB4->f1C = 0;
        }
    }

restart:
    if(self->fB4 == NULL)
        return 1;
    node = self->fB4->node;
    if(node == NULL) {
        result = ps2_func_3334A0(view->owner_world, self->fB4->f0C, &node);
        if(result < 0)
            return -1;
        if(node == NULL)
            return 1;
        self->fB4->node = node;
    }
    target = self->fB4->f18 < 0 ? NULL :
             ps2_func_332E60(self->owner->registry, self->fB4->f18);
    target_distance = 0x1.fffffep+127f;
    if(target != NULL)
        MOTION_TRY(object_tick_target_distance(self, target, view, 0, &target_distance));
    child_distance = 0x1.fffffep+127f;
    if(target != NULL)
        child_distance = target_distance;
    else {
        ps2_path_chain_t *last = ps2_func_1FCE60(self->fB4);
        if(last != NULL) {
            ps2_path_node_t *last_node = last->node;
            if(last_node == NULL)
                MOTION_TRY(ps2_func_3334A0(view->game_world, last->f0C, &last_node));
            if(last_node != NULL) {
                MOTION_TRY(ps2_func_1FD4E0(p, last_node, (int8_t)last_node->f20 - 1));
                MOTION_TRY(ps2_func_269190(self, p[0], p[2], 0.0f, &child_distance));
            }
        }
    }
    if((uint32_t)self->fB4->f20 & 1u) {
        if((uint32_t)self->fB4->f20 & 2u) {
            if(self->fB4->f10 < (int8_t)node->f20) {
                float height;
                MOTION_TRY(ps2_func_1FD4E0(p, node, self->fB4->f10));
                if(self->vtable == NULL || self->vtable->move == NULL)
                    return object_error("missing original tick vt+44");
                MOTION_TRY(object_tick_virtual_status(
                    self->vtable->move(self, view->motion, p[0], p[2], p[1], &height)));
            }
            MOTION_TRY(ps2_func_1FD070(self->fB4, 1, 0));
        }
        MOTION_TRY(ps2_func_1FD070(self->fB4, 0, 0));
        self->fB4->f10 = object_wrap_add(self->fB4->f10, 1);
        if(self->fB4->f10 < (int8_t)node->f20) {
            MOTION_TRY(ps2_func_1FD4E0(p, node, self->fB4->f10));
            const ps2_scn_map_t *map = self->owner->registry->map;
            if(self->master == NULL || map == NULL)
                return object_error("missing original tick waypoint bounds");
            if(p[0] < self->master->size_x || p[2] < self->master->size_y ||
               !(p[0] <= (float)map->width - self->master->size_x) ||
               !(p[2] <= (float)map->width - self->master->size_y))
                self->fB4->f10 = object_wrap_add(self->fB4->f10, 1);
        }
        if(node->f18 & 1u) {
            self->fB4->f10 = ps2_func_1FD830(self->fB4->node,
                                           object_wrap_add(self->fB4->f10, -1), 1);
            self->fB4->f26 = 2;
        } else {
            MOTION_TRY(ps2_func_1FD4E0(p, node, object_wrap_add(self->fB4->f10, -1)));
            MOTION_TRY(ps2_func_269190(self, p[0], p[2], 0.0f, &waypoint_distance));
            float remaining;
            if(target != NULL) {
                MOTION_TRY(object_tick_target_distance(self, target, view, 1, &remaining));
                if((uint32_t)self->fB4->f20 & 4u) {
                    MOTION_TRY(ps2_func_1FD070(self->fB4, 2, 0));
                    remaining = 0.0f;
                }
            } else
                remaining = (waypoint_distance - self->fB4->f14) - 0.1f;
            if(self->fB4->f10 >= (int8_t)node->f20) {
                if(remaining < epsilon ||
                   (target == NULL && remaining < 1.0f && (int8_t)self->fB4->f25 != 0))
                    self->fB4->f26 = 4;
                else if(waypoint_distance < epsilon) {
                    self->fB4->f26 = (int8_t)self->fB4->f25 == 2 ? 6 : 4;
                    if(self->fB4->f26 == 6) {
                        MOTION_TRY(object_tick_stop(self, view));
                        return 1;
                    }
                } else {
                    self->fB4->f10 = object_wrap_add(self->fB4->f10, -1);
                    self->fB4->f26 = 2;
                }
            } else if((int8_t)self->fB4->f25 > 0)
                self->fB4->f26 = 2;
        }
    }
    if((int8_t)self->fB4->f26 == 4 || (int8_t)self->fB4->f26 == 5) {
        replacement = self->fB4->child;
        if(replacement != NULL && !(target_distance <= self->fB4->f14)) {
            int mode = (int8_t)self->fB4->f24;
            if(mode >= 1 && mode <= 3) {
                self->fB4->child = NULL;
                MOTION_TRY(ps2_func_1FC610(view->game_world, self->fB4));
                self->fB4 = replacement;
                if(mode == 1)
                    MOTION_TRY(ps2_func_1FD070(self->fB4, 0, 1));
                else
                    self->fB4->f26 = 2;
                if(mode == 2 && self->fB4->node != NULL && (self->fB4->node->f18 & 1u))
                    self->fB4->f10 = ps2_func_1FD830(self->fB4->node, self->fB4->f10, 1);
                goto restart;
            }
        } else {
            MOTION_TRY(ps2_func_1FCD90(view->game_world, self->fB4));
            MOTION_TRY(object_tick_stop(self, view));
            return 2;
        }
    }
    if((int8_t)self->fB4->f26 != 2)
        goto integrate;
    MOTION_TRY(ps2_func_1FD4E0(p, node, self->fB4->f10));
    object_tick_cached(self, cached);
    MOTION_TRY(ps2_func_315110(delta, cached, p, view->scratch));
    delta[1] = 0.0f;
    gate = ps2_func_26AC40(self, 1);
    if(gate < 0)
        return -1;
    if(gate) {
        result = ps2_func_2030D0(self->owner, self->fC4);
        if(result < 0)
            return -1;
        if(!result || attempts >= 3) {
            MOTION_TRY(object_tick_stop(self, view));
            self->fC4 = (uint8_t)(self->fC4 + 1u);
            return 0;
        }
        MOTION_TRY(ps2_func_203120(self->owner));
        self->fC4 = 0;
        attempts = object_wrap_add(attempts, 1);
    }
    built = ps2_func_1FCE30(self->fB4);
    if(built == NULL)
        MOTION_TRY(ps2_func_3334A0(view->game_world, ps2_func_1FCE00(self->fB4), &built));
    if(built == NULL || !(built->f18 & 1u)) {
        result = ps2_func_1FCF10(self->fB4, 1);
        if(result <= 0) {
            MOTION_TRY(ps2_func_1FD040(view->game_world, self->fB4));
            MOTION_TRY(object_tick_stop(self, view));
            return 1;
        }
    }
    if(self->vtable == NULL || self->vtable->set_motion_flag == NULL)
        return object_error("missing original tick vt+144");
    MOTION_TRY(object_tick_virtual_status(self->vtable->set_motion_flag(self, 0)));
    if(view->game_world == NULL || view->pending_chain == NULL || *view->pending_chain != NULL)
        return object_error("missing original tick pool/recovery or unrecovered chain");
    replacement = ps2_func_1FC4F0(view->game_world->pools);
    if(replacement == NULL) {
        MOTION_TRY(ps2_func_1FD040(view->game_world, self->fB4));
        MOTION_TRY(object_tick_stop(self, view));
        return 1;
    }
    *view->pending_chain = replacement;
    built = ps2_func_333500(view->game_world);
    if(built == NULL) {
        MOTION_TRY(ps2_func_1FC610(view->game_world, replacement));
        *view->pending_chain = NULL;
        MOTION_TRY(ps2_func_1FD040(view->game_world, self->fB4));
        MOTION_TRY(object_tick_stop(self, view));
        return 1;
    }
    found = attach_mode = 0;
    gate = ps2_func_26AC40(self, 1);
    if(gate < 0)
        return -1;
    object_tick_cached(self, cached);
    if(!gate) {
        MOTION_TRY(ps2_func_1FD540(built, cached));
        MOTION_TRY(ps2_func_1FD4E0(p, node, self->fB4->f10));
        MOTION_TRY(ps2_func_1FD630(built, p));
        MOTION_TRY(ps2_func_1FD770(built, view->scratch));
        found = 1;
        goto search_ready;
    }
    MOTION_TRY(ps2_func_1FD4E0(goal, node, self->fB4->f10));
    MOTION_TRY(ps2_func_315110(original_delta, goal, cached, view->scratch));
    original_delta[1] = 0.0f;
    waypoint_distance = object_vector_length(original_delta);
    if((int8_t)self->fB4->f25 == 2 && view->grid_enabled == NULL)
        return object_error("missing original tick grid gate");
    if((int8_t)self->fB4->f25 == 2 && *view->grid_enabled &&
       !(waypoint_distance <= 5.0f)) {
        result = ps2_func_1D7BB0(view->cache, self->master, &grid);
        if(result < 0)
            return -1;
        if(grid != NULL) {
            result = object_tick_grid_route(self, view, grid, built, node);
            if(result < 0)
                return -1;
            if((uint8_t)result != 3 && (uint8_t)result != 4 && (uint8_t)result != 0) {
                attach_mode = found = 1;
                MOTION_TRY(ps2_func_1DBC70(self, view->point, built));
                MOTION_TRY(ps2_func_1FD4E0(q, built, (int8_t)built->f20 - 1));
                MOTION_TRY(ps2_func_315110(delta, goal, q, view->scratch));
                delta[1] = 0.0f;
                if(!(object_vector_length(delta) <= waypoint_distance)) {
                    built->f20 = 0;
                    found = 0;
                }
            }
        } else {
            MOTION_TRY(ps2_func_1FD540(built, cached));
            MOTION_TRY(ps2_func_1FD630(built, goal));
            found = attach_mode = 1;
        }
        MOTION_TRY(ps2_func_1FD770(built, view->scratch));
        built->f14 = self->owner->registry->timestamp;
    }
    alternative_distance = 0x1.fffffep+127f;
    if((!found || (int8_t)built->f20 < 3) && view->polygon_enabled == NULL)
        return object_error("missing original tick polygon gate");
    if((!found || (int8_t)built->f20 < 3) && *view->polygon_enabled &&
       waypoint_distance <= 10.0f) {
        built->f20 = 0;
        attach_mode = 0;
        MOTION_TRY(object_tick_ignore(self, target, view));
        MOTION_TRY(ps2_func_1FD4E0(goal, node, self->fB4->f10));
        if(view->terrain == NULL || self->master == NULL ||
           self->master->terrain_effect_id < 0 ||
           (size_t)self->master->terrain_effect_id >= view->terrain->cost_bank_count ||
           view->terrain->costs == NULL || view->terrain->cost_count < 0)
            return object_error("missing original tick collision terrain costs");
        result = ps2_func_1FE0A0(view->collision, cached, goal, self->fB4->f18,
            view->ignored->ids, view->ignored->count, view->allowed, allowed_count,
            view->allowed_slots, built, self->master->size_x, self->fB4->f14,
            view->terrain->costs[self->master->terrain_effect_id],
            (size_t)view->terrain->cost_count, 0, self->owner->number);
        if(result < 0)
            return -1;
        MOTION_TRY(ps2_func_1FD770(built, view->scratch));
        built->f14 = self->owner->registry->timestamp;
        if(result != 3 && result != 4 && !(built->f10 <= epsilon)) {
            found = 1;
            MOTION_TRY(ps2_func_1FD4E0(q, built, (int8_t)built->f20 - 1));
            MOTION_TRY(ps2_func_315110(delta, goal, q, view->scratch));
            delta[1] = 0.0f;
            alternative_distance = object_vector_length(delta);
        }
    }
    if(!found && (waypoint_distance < 1.0f || target_distance < 1.0f)) {
        float height;
        const ps2_scn_map_t *map = self->owner->registry->map;
        MOTION_TRY(ps2_func_1FD4E0(goal, node, self->fB4->f10));
        if(self->master == NULL || map == NULL)
            return object_error("missing original tick straight-route bounds");
        if(!(goal[0] < self->master->size_x)) {
            MOTION_TRY(ps2_func_3675D0(self, &height));
            if(!(goal[2] < height) &&
               goal[0] <= (float)map->width - self->master->size_x &&
               goal[2] <= (float)map->height - self->master->size_y) {
                MOTION_TRY(object_tick_ignore(self, target, view));
                object_tick_cached(self, cached);
                MOTION_TRY(ps2_func_1DB890(self, view->segment, cached, goal,
                    view->ignored->ids, view->ignored->count, 1.0f, 1));
                ps2_object_point_workspace_t *workspace;
                MOTION_TRY(object_tick_workspace(view, &workspace));
                if(workspace->count == 0) {
                    built->f20 = 0;
                    MOTION_TRY(ps2_func_1FD540(built, cached));
                    MOTION_TRY(ps2_func_1FD630(built, goal));
                    built->f14 = self->owner->registry->timestamp;
                    MOTION_TRY(ps2_func_1FD770(built, view->scratch));
                    found = 1;
                }
            }
        }
    }
    if(!(found && (int8_t)built->f20 >= 2 && !(built->f10 < 0.01f))) {
        int try_tile = 0;
        if(target != NULL) {
            float distance;
            MOTION_TRY(ps2_func_2690D0(self, target, &distance));
            if(!(distance < 1.0f))
                try_tile = 1;
            else {
                if(target->master == NULL)
                    return object_error("missing original tick tile target master");
                try_tile = target->master->id == 45;
            }
        } else
            try_tile = !(waypoint_distance < 1.0f);
        if(try_tile && view->tile_enabled == NULL)
            return object_error("missing original tick tile gate");
        if(try_tile && *view->tile_enabled) {
            built->f20 = 0;
            attach_mode = 0;
            int32_t sx = ps2_func_123350(self->f90), sy = ps2_func_123350(self->f98);
            MOTION_TRY(ps2_func_1FD4E0(goal, node, self->fB4->f10));
            result = ps2_func_1FF060(view->tile, sx, sy,
                ps2_func_123350(goal[0]), ps2_func_123350(goal[2]), self,
                self->fB4->f18, NULL, self->fB4->f14, -1, -1, built, 0);
            if(result < 0)
                return -1;
            found = (uint8_t)result;
            built->f14 = self->owner->registry->timestamp;
            MOTION_TRY(ps2_func_1FD770(built, view->scratch));
            if(built->f10 < epsilon)
                found = 0;
            else {
                MOTION_TRY(ps2_func_1FD4E0(q, built, (int8_t)built->f20 - 1));
                MOTION_TRY(ps2_func_315110(delta, goal, q, view->scratch));
                delta[1] = 0.0f;
                float distance = object_vector_length(delta);
                if(!(distance <= object_vector_length(original_delta))) {
                    alternative_distance = distance;
                    built->f20 = 0;
                    built->f10 = 0.0f;
                }
            }
        }
    }
    if(!(found && (int8_t)built->f20 >= 2 && !(built->f10 < 0.01f)) &&
       (int8_t)self->fB4->f25 == 2 && *view->grid_enabled &&
       waypoint_distance < 5.0f) {
        result = ps2_func_1D7BB0(view->cache, self->master, &grid);
        if(result < 0)
            return -1;
        if(view->temporary == NULL)
            return object_error("missing original tick temporary-node backing");
        if(view->temporary->vectors != NULL || view->temporary->f1C != NULL)
            return object_error("unrecovered original tick temporary-node allocations");
        ps2_path_node_t *temporary = ps2_func_1FD400(view->temporary, -1);
        if(temporary == NULL)
            return -1;
        if(grid != NULL) {
            result = object_tick_grid_route(self, view, grid, temporary, node);
            if(result < 0)
                return -1;
            MOTION_TRY(ps2_func_1FD4E0(goal, node, self->fB4->f10));
            MOTION_TRY(ps2_func_1FD4E0(q, temporary, (int8_t)temporary->f20 - 1));
            MOTION_TRY(ps2_func_315110(delta, goal, q, view->scratch));
            delta[1] = 0.0f;
            if((uint8_t)result != 3 && (uint8_t)result != 4 && (uint8_t)result != 0 &&
               !(alternative_distance <= object_vector_length(delta))) {
                built->f20 = 0;
                for(found = 0; found < (int8_t)temporary->f20; ++found) {
                    MOTION_TRY(ps2_func_1FD4E0(p, temporary, found));
                    MOTION_TRY(ps2_func_1FD630(built, p));
                }
                attach_mode = 1;
                MOTION_TRY(ps2_func_1DBC70(self, view->point, built));
                MOTION_TRY(ps2_func_1FD770(built, view->scratch));
                built->f14 = self->owner->registry->timestamp;
                if(built->f10 < 5.0f) {
                    built->f20 = 0;
                    found = 0;
                }
            }
        }
        MOTION_TRY(ps2_func_1FD480(temporary, -1));
    }

search_ready:
    if((int8_t)built->f20 < 2 || built->f10 < epsilon) {
        MOTION_TRY(ps2_func_1FC610(view->game_world, replacement));
        *view->pending_chain = NULL;
        MOTION_TRY(ps2_func_333660(view->game_world, built));
        MOTION_TRY(ps2_func_1FD4E0(p, node, object_wrap_add(self->fB4->f10, -1)));
        MOTION_TRY(ps2_func_269190(self, p[0], p[2], 0.0f, &waypoint_distance));
        if(target != NULL) {
            float ignored_distance;
            MOTION_TRY(ps2_func_2690D0(target, self, &ignored_distance));
            if((uint32_t)self->fB4->f20 & 4u)
                MOTION_TRY(ps2_func_1FD070(self->fB4, 2, 0));
        }
        if(found && child_distance <= self->fB4->f14) {
            if(node->f18 & 1u) {
                MOTION_TRY(ps2_func_1FD070(self->fB4, 0, 1));
                goto restart;
            }
            MOTION_TRY(object_tick_stop(self, view));
            return 2;
        }
        if(self->fB4->f10 < (int8_t)node->f20 - 1) {
            MOTION_TRY(ps2_func_1FD070(self->fB4, 0, 1));
            goto restart;
        }
        result = ps2_func_1FCF10(self->fB4, 0);
        if(result > 0) {
            if(self->vtable == NULL || self->vtable->set_motion_wait == NULL)
                return object_error("missing original tick vt+280");
            MOTION_TRY(object_tick_virtual_status(self->vtable->set_motion_wait(self, 0.25f)));
            MOTION_TRY(object_tick_stop(self, view));
            return 0;
        }
        if(node->f18 & 1u) {
            if(self->vtable == NULL || self->vtable->set_motion_wait == NULL)
                return object_error("missing original tick cyclic wait vt+280");
            MOTION_TRY(object_tick_virtual_status(self->vtable->set_motion_wait(self, 0.5f)));
            return 0;
        }
        if((int8_t)self->fB4->f25 < 2) {
            gate = ps2_func_1FCE90(view->game_world, self->fB4);
            if(gate < 0)
                return -1;
            if(gate) {
                self->fB4->f26 = 5;
                goto restart;
            }
        }
        MOTION_TRY(ps2_func_1FD040(view->game_world, self->fB4));
        MOTION_TRY(object_tick_stop(self, view));
        return 1;
    }
    self->fB4->f26 = 0;
    self->fB4->f27 = 10;
    if((int8_t)self->fB4->f25 == 2 && attach_mode) {
        MOTION_TRY(ps2_func_1FCF40(view->game_world, replacement, built,
                                 self->fB4->f14, self->fB4->f18));
        MOTION_TRY(ps2_func_1FD030(replacement, self->fB4, found ? 1 : 2));
        replacement->f25 = 1;
    } else {
        MOTION_TRY(ps2_func_1FCFD0(view->game_world, replacement, built));
        MOTION_TRY(ps2_func_1FD030(replacement, self->fB4, found ? 1 : 2));
        replacement->f25 = 0;
    }
    replacement->f14 = self->fB4->f14;
    replacement->f18 = self->fB4->f18;
    self->fB4 = replacement;
    *view->pending_chain = NULL;
    node = built;
    if(replacement->f25 == 1) {
        if(view->polygon_enabled == NULL || view->tile_enabled == NULL)
            return object_error("missing original tick replacement search gates");
        if(*view->polygon_enabled || *view->tile_enabled)
            goto restart;
    }

integrate:
    MOTION_TRY(ps2_func_1FD4E0(goal, node, self->fB4->f10));
    object_tick_cached(self, cached);
    MOTION_TRY(ps2_func_315110(delta, cached, goal, view->scratch));
    delta[1] = 0.0f;
    if(object_vector_length(delta) < epsilon) {
        MOTION_TRY(ps2_func_1FD070(self->fB4, 1, 1));
        MOTION_TRY(ps2_func_1FD070(self->fB4, 0, 1));
        goto restart;
    }
    if(self->vtable == NULL || self->vtable->desired_direction == NULL)
        return object_error("missing original tick vt+290");
    MOTION_TRY(object_tick_virtual_status(
        self->vtable->desired_direction(self, cached, goal, direction, view->scratch)));
    if(self->vtable == NULL || self->vtable->motion_step_point == NULL)
        return object_error("missing original tick vt+2A0");
    MOTION_TRY(object_tick_virtual_status(
        self->vtable->motion_step_point(point, self, step, direction, view->scratch)));
    MOTION_TRY(ps2_func_1FD4E0(goal, node, self->fB4->f10));
    if(self->vtable == NULL || self->vtable->motion_step_status == NULL)
        return object_error("missing original tick vt+298");
    object_tick_cached(self, cached);
    result = self->vtable->motion_step_status(self, goal, cached, point, view->scratch);
    if(result < 0)
        return -1;
    if(result == 1 || result == 2) {
        MOTION_TRY(ps2_func_1FD070(self->fB4, 1, 1));
        MOTION_TRY(ps2_func_1FD070(self->fB4, 0, 1));
        if(result == 2)
            goto restart;
    }
    MOTION_TRY(ps2_func_1FD4E0(reached, node, self->fB4->f10));
    int32_t next_index = self->fB4->f10 < (int8_t)node->f20 - 1 ?
                            object_wrap_add(self->fB4->f10, 1) : self->fB4->f10;
    MOTION_TRY(ps2_func_1FD4E0(next, node, next_index));
    ps2_group_t *group;
    MOTION_TRY(ps2_func_333B30(self->owner->registry->groups, self->f64, &group));
    gate = ps2_func_26AC40(self, 1);
    if(gate < 0)
        return -1;
    if(gate) {
        MOTION_TRY(object_tick_ignore(self, NULL, view));
        object_tick_cached(self, cached);
        MOTION_TRY(ps2_func_1DB890(self, view->segment, cached, point,
                    view->ignored->ids, view->ignored->count, 1.0f, 0));
        ps2_object_point_workspace_t *workspace;
        MOTION_TRY(object_tick_workspace(view, &workspace));
        if(workspace->count > 0) {
            int32_t priority_count = 0, target_hit = 0;
            for(int32_t index = 0; index < workspace->count; ++index) {
                if((size_t)index >= sizeof(workspace->records) / sizeof(workspace->records[0]) ||
                   workspace->records[index] == NULL)
                    return object_error("invalid original tick collision record backing");
                ps2_object_t *record_object = workspace->records[index]->object;
                if(record_object == NULL)
                    continue;
                ps2_object_t *other = ps2_func_1DBE50(
                    ps2_func_332E60(self->owner->registry, record_object->id));
                if(other == NULL)
                    continue;
                gate = ps2_func_1FD9D0(node, other->id);
                if(gate < 0)
                    return -1;
                if(gate)
                    continue;
                ps2_path_node_t *previous = ps2_func_1FCE30(self->fB4);
                if(previous != NULL) {
                    gate = ps2_func_1FD9D0(previous, other->id);
                    if(gate < 0)
                        return -1;
                    if(gate)
                        continue;
                }
                if(self->fB4->f18 >= 0 && other->id == self->fB4->f18)
                    target_hit = 1;
                int inspect = 1;
                if(group != NULL) {
                    int32_t state;
                    MOTION_TRY(ps2_func_1B94D0(group, self->id, &state));
                    if(state == 0) {
                        if(record_object->master == NULL)
                            return object_error("missing original tick collision master");
                        int32_t kind = record_object->master->unit_class;
                        inspect = kind == 3 || kind == 27 || kind == 39 || kind == 52;
                    }
                }
                if(!inspect)
                    continue;
                uint32_t timestamp = (uint32_t)node->f14;
                int32_t priority;
                if(other->vtable == NULL || other->vtable->motion_priority == NULL)
                    return object_error("missing original tick other vt+27C");
                MOTION_TRY(object_tick_virtual_status(
                    other->vtable->motion_priority(other, &priority)));
                if(timestamp < (uint32_t)priority) {
                    priority_count = object_wrap_add(priority_count, 1);
                    if(allowed_count < 256) {
                        if(view->allowed == NULL || (size_t)allowed_count >= view->allowed_slots)
                            return object_error("missing original tick allowed-ID backing");
                        view->allowed[allowed_count] = other->id;
                        allowed_count = object_wrap_add(allowed_count, 1);
                    }
                }
            }
            MOTION_TRY(ps2_func_1E2790(self, workspace, point, view->scratch));
            if(workspace->count == 1 && target_hit) {
                MOTION_TRY(ps2_func_1FD070(self->fB4, 0, 1));
                MOTION_TRY(ps2_func_1FD070(self->fB4, 2, 1));
                goto restart;
            }
            if(priority_count > 0) {
                for(int32_t index = 0; index < workspace->count; ++index) {
                    if((size_t)index >= sizeof(workspace->records) / sizeof(workspace->records[0]) ||
                       workspace->records[index] == NULL)
                        return object_error("invalid original tick yield record backing");
                    ps2_object_t *record_object = workspace->records[index]->object;
                    if(record_object == NULL || (self->fB4->f18 >= 0 &&
                                                record_object->id == self->fB4->f18))
                        continue;
                    ps2_object_t *other = ps2_func_1DBE50(
                        ps2_func_332E60(self->owner->registry, record_object->id));
                    if(other == NULL)
                        continue;
                    int32_t other_id, own_id;
                    if(other->vtable == NULL || other->vtable->motion_object_id == NULL ||
                       self->vtable == NULL || self->vtable->motion_object_id == NULL)
                        return object_error("missing original tick yield vt+284");
                    MOTION_TRY(object_tick_virtual_status(
                        other->vtable->motion_object_id(other, &other_id)));
                    MOTION_TRY(object_tick_virtual_status(
                        self->vtable->motion_object_id(self, &own_id)));
                    if(own_id < other_id) {
                        if(other->vtable->set_motion_wait == NULL)
                            return object_error("missing original tick other wait vt+280");
                        MOTION_TRY(object_tick_virtual_status(
                            other->vtable->set_motion_wait(other, 0.5f)));
                    }
                }
                replacement = self->fB4->child;
                if(replacement == NULL) {
                    MOTION_TRY(object_tick_stop(self, view));
                    return 1;
                }
                replacement->f26 = 2;
                self->fB4->child = NULL;
                MOTION_TRY(ps2_func_1FC610(view->game_world, self->fB4));
                self->fB4 = replacement;
                goto restart;
            }
        }
    }
    if(target != NULL) {
        MOTION_TRY(object_tick_target_distance(self, target, view, 2, &target_distance));
        if(target_distance < epsilon) {
            MOTION_TRY(ps2_func_1FD070(self->fB4, 0, 1));
            goto restart;
        }
    } else if(!(node->f18 & 1u) && !(self->fB4->f14 <= 0.1f)) {
        ps2_path_node_t *previous = ps2_func_1FCE30(self->fB4);
        if(previous != NULL) {
            float distance;
            MOTION_TRY(ps2_func_1FD4E0(p, previous, (int8_t)previous->f20 - 1));
            MOTION_TRY(ps2_func_269190(self, p[0], p[2], 0.0f, &distance));
            distance -= self->fB4->f14;
            if(distance < epsilon) {
                MOTION_TRY(ps2_func_1FCD90(view->game_world, self->fB4));
                MOTION_TRY(object_tick_stop(self, view));
                return 2;
            }
        }
    }
    float current[3] = {self->f9C.x, self->f9C.y, self->f9C.z};
    gate = ps2_func_26AC40(self, 3);
    if(gate < 0)
        return -1;
    if(!gate) {
        gate = ps2_func_26AC40(self, 4);
        if(gate < 0)
            return -1;
    }
    if(gate) {
        current[1] = 0.0f;
        float length = object_vector_length(current);
        current[0] /= length;
        current[2] /= length;
    }
    int32_t changed = 0;
    if(self->vtable == NULL || self->vtable->turn_motion == NULL)
        return object_error("missing original tick vt+294");
    MOTION_TRY(object_tick_virtual_status(self->vtable->turn_motion(
                            self, current, direction, step, &changed, &angle, view->scratch)));
    gate = ps2_func_1DAA60(&self->fB4->f20, 0);
    if(gate < 0)
        return -1;
    if(!gate) {
        if(self->vtable == NULL || self->vtable->rotate_motion == NULL)
            return object_error("missing original tick vt+26C");
        MOTION_TRY(object_tick_virtual_status(self->vtable->rotate_motion(
                           self, angle, view->axis, view->half_sine, view->sprites, view->scratch)));
    }
    int32_t force = 0;
    ps2_path_node_t *previous = ps2_func_1FCE30(self->fB4);
    if(previous != NULL) {
        const float *last;
        if((int8_t)previous->f20 < 2) {
            if(view->fallback_point == NULL)
                return object_error("missing original tick fallback-point backing");
            last = view->fallback_point;
        } else {
            if(previous->vectors == NULL)
                return object_error("missing original tick previous polyline backing");
            last = previous->vectors[(int8_t)previous->f20 - 1];
        }
        if(fabsf(last[0] - reached[0]) < 0.5f &&
           fabsf(last[2] - reached[2]) < 0.5f)
            force = 1;
    }
    if(self->vtable == NULL || self->vtable->constrain_motion == NULL)
        return object_error("missing original tick vt+29C");
    MOTION_TRY(object_tick_virtual_status(self->vtable->constrain_motion(
        self, view->game_world == NULL ? NULL : view->game_world->pools,
        reached, force, changed, view->scratch)));
    return 0;
}

#undef MOTION_TRY

int ps2_func_1E04F0(ps2_object_t *self, const ps2_object_motion_tick_view_t *view) {
    return ps2_func_1E0500(self, view);
}

int ps2_func_13B3B0(const ps2_object_t *self, int32_t *priority) {
    if(self == NULL || priority == NULL)
        return object_error("missing func_13B3B0 object/output");
    *priority = self->fC0;
    return 1;
}

int ps2_func_1E04C0(ps2_object_t *self, float wait) {
    if(self == NULL)
        return object_error("missing func_1E04C0 object");
    if(self->fB4 != NULL)
        memcpy(&self->fB4->f1C, &wait, sizeof(wait));
    return 1;
}

int ps2_func_1E04E0(const ps2_object_t *self, int32_t *id) {
    if(self == NULL || id == NULL)
        return object_error("missing func_1E04E0 object/output");
    *id = self->id;
    return 1;
}

int ps2_func_13B700(const ps2_object_t *self, int32_t index, int32_t *id) {
    (void)self;
    (void)index;
    if(id == NULL)
        return object_error("missing func_13B700 output");
    *id = -1;
    return 1;
}

int ps2_func_2719E0(const ps2_object_t *self, int32_t index, int32_t *id) {
    if(id == NULL)
        return object_error("missing func_2719E0 output");
    if(index < 0 || index >= 4) {
        *id = -1;
        return 1;
    }
    if(self == NULL)
        return object_error("missing func_2719E0 object");
    *id = self->child[index] == NULL ? -1 : self->child[index]->id;
    return 1;
}

int ps2_func_1E2CE0(const ps2_object_t *self, const float current[3],
                    const float goal[3], float out[3], float scratch[3]) {
    if(current == NULL || goal == NULL || out == NULL)
        return object_error("missing func_1E2CE0 point/output");
    if(current[0] == goal[0] && current[1] == goal[1] && current[2] == goal[2]) {
        if(self == NULL)
            return object_error("missing func_1E2CE0 equal-point object");
        float x = self->f9C.x, y = self->f9C.y, z = self->f9C.z;
        out[0] = x;
        out[1] = y;
        out[2] = z;
        return 1;
    }
    float delta[3];
    if(ps2_func_315110(delta, goal, current, scratch) < 0)
        return -1;
    out[0] = delta[0];
    out[1] = delta[1];
    out[2] = delta[2];
    out[1] = 0.0f;
    volatile float zz = out[2] * out[2];
    volatile float xx = out[0] * out[0];
    float length = sqrtf(zz + xx);
    out[0] /= length;
    out[2] /= length;
    return 1;
}

int ps2_func_1E2F00(const ps2_object_t *self, const float goal[3],
                    const float current[3], const float point[3], float scratch[3]) {
    float remaining[3], after_step[3], traveled[3];
    if(ps2_func_315110(remaining, goal, current, scratch) < 0 ||
       ps2_func_315110(after_step, goal, point, scratch) < 0 ||
       ps2_func_315110(traveled, point, current, scratch) < 0)
        return -1;
    int projection = ps2_func_26AC40(self, 3);
    if(projection < 0)
        return -1;
    if(projection == 0) {
        projection = ps2_func_26AC40(self, 4);
        if(projection < 0)
            return -1;
    }
    if(projection) {
        remaining[1] = 0.0f;
        after_step[1] = 0.0f;
    }
    float to_goal = object_vector_length(remaining);
    float next_to_goal = object_vector_length(after_step);
    float step_length = object_vector_length(traveled);
    if(next_to_goal < 0x1.ad7f2ap-24f)
        return 1;
    if(step_length <= to_goal)
        return 0;
    return to_goal < next_to_goal ? 2 : 1;
}

static int object_cached_terrain(const ps2_object_t *self, int32_t *terrain) {
    const ps2_scn_map_t *map;
    int32_t x, y;
    if(self->owner == NULL || self->owner->registry == NULL ||
       self->owner->registry->map == NULL)
        return object_error("missing original constraint owner/world/map");
    map = self->owner->registry->map;
    y = ps2_func_123350(self->f98);
    x = ps2_func_123350(self->f90);
    if(map->width < 1 || map->width > 200 || map->height < 1 || map->height > 200 ||
       map->tiles == NULL || x < 0 || y < 0 || x >= map->width || y >= map->height)
        return object_error("invalid original constraint cached tile backing/coordinates");
    *terrain = map->tiles[(size_t)y * (size_t)map->width + (size_t)x].terrain;
    return 1;
}

int ps2_func_1E3490(float out[3], const ps2_object_t *self, float step,
                    const float direction[3], float scratch[3]) {
    if(out == NULL || self == NULL)
        return object_error("missing func_1E3490 output/object");
    if(self->fBC == NULL) {
        out[0] = self->f90;
        out[1] = self->f94;
        out[2] = self->f98;
        return 1;
    }
    float scaled[3], combined[3], speed, offset[3], point[3];
    if(ps2_func_314FE0(scaled, self->fBC->vectors[1], step, scratch) < 0 ||
       ps2_func_3150A0(combined, self->fBC->vectors[0], scaled, scratch) < 0)
        return -1;
    float candidate = combined[2];
    int32_t terrain;
    if(object_cached_terrain(self, &terrain) < 0)
        return -1;
    if(self->vtable == NULL || self->vtable->terrain_speed == NULL)
        return object_error("func_1E3490 vt+28C not ported");
    int status = self->vtable->terrain_speed(self, terrain, &speed);
    if(status < 0)
        return -1;
    if(status != 1)
        return object_error("invalid func_1E3490 native28C status");
    if(!(candidate <= speed) || candidate <= 0.0f)
        candidate = speed;
    volatile float scale = candidate * step;
    if(ps2_func_314FE0(offset, direction, scale, scratch) < 0)
        return -1;
    float cached[3] = {self->f90, self->f94, self->f98};
    if(ps2_func_3150A0(point, cached, offset, scratch) < 0)
        return -1;
    out[0] = point[0];
    out[1] = point[1];
    out[2] = point[2];
    return 1;
}

static int object_constraint_260(ps2_object_t *self, ps2_path_pools_t *paths, float value) {
    int status;
    if(self->vtable == NULL || self->vtable->set_motion_260 == NULL)
        return object_error("missing original constraint object vt+260");
    status = self->vtable->set_motion_260(self, paths, value);
    if(status < 0)
        return -1;
    return status == 1 ? 1 : object_error("invalid original constraint260 native status");
}

int ps2_func_1E30A0(ps2_object_t *self, ps2_path_pools_t *paths,
                    const float point[3], int32_t force, float scratch[3]) {
    float first, second, speed, angle, delta[3], normal[3], direction[3];
    int32_t terrain;
    int status;
    if(self == NULL)
        return object_error("missing original constraint object");
    if(object_cached_terrain(self, &terrain) < 0)
        return -1;
    if(self->master == NULL || self->master->motion_limit_58 == NULL)
        return object_error("missing original constraint master vt+58");
    status = self->master->motion_limit_58(self->master, terrain, &first);
    if(status < 0)
        return -1;
    if(status != 1)
        return object_error("invalid original constraint master58 native status");
    if(object_cached_terrain(self, &terrain) < 0)
        return -1;
    if(self->master == NULL || self->master->motion_limit_5C == NULL)
        return object_error("missing original constraint master vt+5C");
    status = self->master->motion_limit_5C(self->master, terrain, &second);
    if(status < 0)
        return -1;
    if(status != 1)
        return object_error("invalid original constraint master5C native status");
    if(self->fBC == NULL)
        return object_constraint_260(self, paths, first);
    if(object_cached_terrain(self, &terrain) < 0)
        return -1;
    if(self->vtable == NULL || self->vtable->terrain_speed == NULL)
        return object_error("missing original constraint object vt+28C");
    status = self->vtable->terrain_speed(self, terrain, &speed);
    if(status < 0)
        return -1;
    if(status != 1)
        return object_error("invalid original constraint28C native status");
    float cached[3] = {self->f90, self->f94, self->f98};
    if(ps2_func_315110(delta, point, cached, scratch) < 0)
        return -1;
    float length = object_vector_length(delta);
    normal[0] = delta[0] / length;
    normal[1] = delta[1] / length;
    normal[2] = delta[2] / length;
    direction[0] = self->f9C.x;
    direction[1] = self->f9C.y;
    direction[2] = self->f9C.z;
    if(ps2_func_3154A0(direction, normal, &angle) < 0)
        return -1;
    if(force != 0) {
        if(object_constraint_260(self, paths, second) < 0)
            return -1;
        if(self->vtable == NULL || self->vtable->set_motion_258 == NULL)
            return object_error("missing original forced constraint object vt+258");
        status = self->vtable->set_motion_258(self, paths, 0.0f);
        if(status < 0)
            return -1;
        return status == 1 ? 1 : object_error("invalid original constraint258 native status");
    }
    if(self->fBC == NULL)
        return object_error("missing original post-callback constraint pair");
    if(!(self->fBC->vectors[0][2] <= 0.0f) && !(fabsf(angle) <= 0x1.ad7f2ap-24f)) {
        float cross[3], offset[3], remaining[3];
        if(ps2_func_3151E0(cross, normal, direction, scratch) < 0)
            return -1;
        offset[0] = self->fA8.x;
        offset[1] = self->fA8.y;
        offset[2] = self->fA8.z;
        if(!(cross[1] <= 0.0f) && ps2_func_315180(offset, offset, scratch) < 0)
            return -1;
        for(unsigned i = 0; i < 3; ++i) {
            volatile float product = offset[i] * 0.0f;
            offset[i] = product;
        }
        offset[0] = offset[0] + self->f90;
        offset[1] = offset[1] + self->f94;
        offset[2] = offset[2] + self->f98;
        if(ps2_func_315110(remaining, point, offset, scratch) < 0)
            return -1;
        if(object_vector_length(remaining) < 0.0f)
            return object_constraint_260(self, paths, second);
    }
    if(self->fBC->vectors[0][2] < speed)
        return object_constraint_260(self, paths, first);
    return 1;
}

void ps2_object_terrain_tables_release(ps2_object_terrain_tables_t *tables) {
    free(tables);
}

ps2_object_terrain_tables_t *ps2_object_terrain_tables_load(const uint8_t *buf, size_t size) {
    ps2_object_terrain_tables_t *tables;
    size_t used;
    tables = calloc(1, sizeof(*tables));
    if(tables == NULL) {
        object_error("terrain tables allocation failed");
        return NULL;
    }
    if(genie_parse_terrain_tables(buf, size, &tables->data, &used) != 0 || used != size) {
        object_error("invalid or trailing world terrain tables");
        ps2_object_terrain_tables_release(tables);
        return NULL;
    }
    for(unsigned i = 0; i < GENIE_TERRAIN_TABLE_COUNT; ++i) {
        if(tables->data.cost_tokens[i] == 0) {
            if(tables->data.effect_tokens[i] != 0) {
                object_error("unresolved world terrain effect pointer");
                ps2_object_terrain_tables_release(tables);
                return NULL;
            }
            continue;
        }
        tables->costs[i] = tables->data.costs[i];
        tables->effects[i].records = tables->data.effects[i];
        tables->effects[i].count = GENIE_TERRAIN_COST_COUNT;
    }
    return tables;
}

ps2_object_terrain_tables_t *ps2_object_terrain_tables_load_archive(void) {
    ps2_object_terrain_tables_t *tables;
    size_t size;
    uint8_t *buf = ps2_campaign_load_resource(GENIE_TERRAIN_TABLE_ENTRY, &size);
    if(buf == NULL)
        return NULL;
    tables = ps2_object_terrain_tables_load(buf, size);
    free(buf);
    return tables;
}

ps2_object_task_t *ps2_func_2CBC10(ps2_object_task_t *self, int32_t index) {
    if(self == NULL) {
        object_error("missing complete command data");
        return NULL;
    }
    genie_task_data_t *d = &self->data;
    d->kind = 1; d->id = object_signed_half((uint32_t)index);
    d->f04 = 0; d->f06 = 0; d->f08 = 0; d->f0A = 0;
    d->f0C = 0; d->f0D = 0; d->f0E = -1;
    d->f10 = 0; d->f11 = 0; d->f12 = 0;
    d->f14 = -1; d->f16 = -1; d->f18 = -1; d->f1A = -1;
    d->f1C = 0; d->f20 = 0; d->f24 = 0; d->f28 = 0; d->f2C = 0;
    d->f30 = 0; d->f32 = 0;
    for(unsigned i = 0; i < 4; ++i) {
        self->graphics[i] = NULL;
        d->graphic_ids[i] = -1;
    }
    for(unsigned i = 0; i < 2; ++i) {
        self->sounds[i] = NULL;
        d->sound_ids[i] = -1;
    }
    return self;
}

ps2_object_task_t *ps2_func_2CC240(const ps2_object_task_list_t *self,
                                 int32_t kind, int32_t index) {
    (void)self;
    if(object_signed_half((uint32_t)kind) != 1)
        return NULL;
    ps2_object_task_t *task = malloc(sizeof(*task));
    if(task == NULL) {
        object_error("command data allocation failed");
        return NULL;
    }
    /* malloc padding is not original reader data. Give owned records a
     * defined initial padding value;2CBC10 itself preserves caller padding. */
    memset(task, 0, sizeof(*task));
    return ps2_func_2CBC10(task, index);
}

static int task_filter_owners(const ps2_object_t *actor, const ps2_object_t *target) {
    if(actor->owner == NULL || target->owner == NULL)
        return object_error("missing func_2CC660 original actor/target owner");
    return 1;
}

static int task_filter_ally(const ps2_object_player_t *player, int32_t other) {
    if(player->vtable == NULL || player->vtable->is_ally == NULL)
        return object_error("unbound func_2CC660 player vt+24");
    return player->vtable->is_ally(player, other);
}

int ps2_func_2CC660(const ps2_object_task_list_t *self, const ps2_object_task_t *task,
                    const ps2_object_t *actor, const ps2_object_t *target) {
    const ps2_object_player_t *mine, *theirs;
    int32_t number;
    int result;
    (void)self;
    if(task == NULL || target == NULL)
        return object_error("missing func_2CC660 original task/target");
    if(task->data.f11 == 1) {
        if(target->carried_resource == -1)
            return 0;
        if(target->carried_amount <= 0.0f)
            return 0;
    }
    if(task->data.f06 == 3 || task->data.f06 == 0x6A)
        return 0;
    switch(task->data.f10) {
    case 1: case 2: case 3: case 4: case 5: case 6:
        if(actor == NULL)
            return object_error("missing func_2CC660 original actor");
        if(task_filter_owners(actor, target) < 0)
            return -1;
        break;
    default:
        return actor != target;
    }
    mine = actor->owner;
    theirs = target->owner;
    number = theirs->number;
    switch(task->data.f10) {
    case 1:
        return mine == theirs ? actor != target : 0;
    case 2:
        if(theirs == mine || number == 0)
            return 0;
        result = ps2_func_205920(mine, number);
        if(result < 0)
            return -1;
        return result != 0 ? actor != target : 0;
    case 3:
        return number == 0 ? actor != target : 0;
    case 4:
        if(theirs == mine)
            return 1;
        if(number != 0) {
            result = task_filter_ally(mine, number);
            if(result < 0)
                return -1;
            if(result) {
                /* Original reloads both owners after the first callback. */
                if(task_filter_owners(actor, target) < 0)
                    return -1;
                result = task_filter_ally(target->owner, actor->owner->number);
                if(result < 0)
                    return -1;
                if(result) {
                    if(target->master == NULL)
                        return object_error("missing func_2CC660 original target master");
                    return !(target->master->id == 0x68 && target->state < 2);
                }
            }
            if(task_filter_owners(actor, target) < 0)
                return -1;
        }
        return target->owner->number == 0;
    case 5:
        if(theirs == mine)
            return 0;
        if(number != 0) {
            result = ps2_func_205920(mine, number);
            if(result < 0)
                return -1;
            if(result == 0)
                return 0;
            if(task_filter_owners(actor, target) < 0)
                return -1;
            if(target->owner->number != 0)
                return actor != target;
        }
        if(actor->master == NULL)
            return object_error("missing func_2CC660 original actor master");
        return actor->master->f74 != 0 ? actor != target : 0;
    default: /* 6 */
        return mine != theirs ? actor != target : 0;
    }
}

static int task_select_pass(const ps2_object_task_list_t *self, const ps2_object_t *actor,
                            const ps2_object_t *target, int16_t kind, int pass,
                            ps2_object_task_t **result) {
    for(int32_t i = 0; i < self->count; ++i) {
        ps2_object_task_t *task;
        int accepted;
        if(self->tasks == NULL || (size_t)i >= self->capacity || self->tasks[i] == NULL)
            return object_error("missing func_2CC2A0 original task entry");
        task = self->tasks[i];
        if(target->master == NULL)
            return object_error("missing func_2CC2A0 original target master");
        if(pass == 0 ? task->data.f0C == 0 :
           pass == 1 ? task->data.f0A != target->master->id :
                       task->data.f08 != target->master->unit_class)
            continue;
        if(self->methods == NULL || self->methods->filter == NULL)
            return object_error("unbound func_2CC2A0 task-list vt+14");
        accepted = self->methods->filter(self, task, actor, target);
        if(accepted < 0)
            return -1;
        if(accepted && (kind == -1 || task->data.f06 == kind)) {
            *result = task;
            return 1;
        }
    }
    return 0;
}

int ps2_func_2CC2A0(const ps2_object_task_list_t *self, ps2_object_t *actor,
                    const ps2_object_master_t *master, ps2_object_t *target,
                    int32_t kind, int32_t mode, float x, float y,
                    const ps2_terrain_map_view_t *terrain, ps2_object_task_t **result) {
    const ps2_scn_map_t *map;
    int16_t k = (int16_t)kind, tx, ty;
    int found;
    (void)master;
    if(self == NULL || result == NULL)
        return object_error("missing func_2CC2A0 original task list/result");
    *result = NULL;
    if(self->count == 0 || mode == 2)
        return 0;
    if(target != NULL) {
        if(target->master == NULL)
            return object_error("missing func_2CC2A0 original target master");
        if(target->master->type == 0x50 && target->f130 != NULL)
            target = target->f130;
        if(target->master == NULL)
            return object_error("missing func_2CC2A0 redirected target master");
        for(int pass = target->state < 3 && target->master->f74 != 0 ? 0 : 1; pass < 3; ++pass) {
            found = task_select_pass(self, actor, target, k, pass, result);
            if(found != 0)
                return found;
        }
    }
    if(x == -1.0f || y == -1.0f)
        return 0;
    tx = (int16_t)ps2_func_123350(x);
    ty = (int16_t)ps2_func_123350(y);
    if(actor == NULL || actor->owner == NULL || actor->owner->registry == NULL)
        return object_error("missing func_2CC2A0 original actor world");
    map = actor->owner->registry->map;
    if(map == NULL)
        return object_error("missing func_2CC2A0 original world map");
    if(tx < 0 || tx >= map->width || ty < 0 || ty >= map->height)
        return 0;
    if(terrain == NULL || terrain->map != map)
        return object_error("missing func_2CC2A0 terrain view of actor world map");
    found = ps2_func_1CF350(terrain, tx, ty);
    if(found < 0)
        return -1;
    found &= 0xFF;
    for(int32_t i = 0, count = self->count; i < count; ++i) {
        ps2_object_task_t *task;
        if(self->tasks == NULL || (size_t)i >= self->capacity || self->tasks[i] == NULL)
            return object_error("missing func_2CC2A0 original terrain task entry");
        task = self->tasks[i];
        if(task->data.f0E != found)
            continue;
        if(k == -1 || task->data.f06 == k) {
            *result = task;
            return 1;
        }
    }
    return 0;
}

int ps2_func_2CBCF0(ps2_object_task_t *self, const uint8_t *buf, size_t size,
                    const ps2_graphic_t *const *graphics, size_t graphic_count,
                    const ps2_sound_t *const *sounds, size_t sound_count, size_t *consumed) {
    if(self == NULL)
        return object_error("missing command reader destination");
    genie_task_data_t data = self->data;
    size_t used;
    if(genie_parse_task_data(buf, size, &data, &used) != 0)
        return object_error("truncated complete command data");
    for(unsigned i = 0; i < 4; ++i)
        if(graphics != NULL && data.graphic_ids[i] != -1 &&
           (data.graphic_ids[i] < 0 || (size_t)data.graphic_ids[i] >= graphic_count))
            return object_error("command graphic reference outside native bank");
    for(unsigned i = 0; i < 2; ++i)
        if(sounds != NULL && data.sound_ids[i] != -1 &&
           (data.sound_ids[i] < 0 || (size_t)data.sound_ids[i] >= sound_count))
            return object_error("command sound reference outside native bank");
    self->data = data;
    for(unsigned i = 0; i < 4; ++i)
        self->graphics[i] = graphics != NULL && data.graphic_ids[i] != -1 ?
            graphics[data.graphic_ids[i]] : NULL;
    for(unsigned i = 0; i < 2; ++i)
        self->sounds[i] = sounds != NULL && data.sound_ids[i] != -1 ?
            sounds[data.sound_ids[i]] : NULL;
    if(consumed != NULL) *consumed = used;
    return 1;
}

int ps2_func_2CBCA0(ps2_object_task_t *self, int32_t mode) {
    if(self != NULL && object_signed_half((uint32_t)mode) > 0)
        free(self);
    return 1;
}

int ps2_func_2CC1A0(ps2_object_task_list_t *self) {
    if(self == NULL || (self->count > 0 &&
       (self->tasks == NULL || (size_t)self->count > self->capacity)))
        return object_error("invalid owned complete command list");
    if(self->tasks != NULL) {
        for(int32_t i = 0; i < self->count; ++i) {
            ps2_func_2CBCA0(self->tasks[i], 1);
            self->tasks[i] = NULL;
        }
        free(self->tasks);
    }
    self->tasks = NULL;
    self->count = 0;
    self->capacity = 0;
    return 1;
}

int ps2_func_2CC080(ps2_object_task_list_t *self, const uint8_t *buf, size_t size,
                    const ps2_graphic_t *const *graphics, size_t graphic_count,
                    const ps2_sound_t *const *sounds, size_t sound_count, size_t *consumed) {
    ps2_object_task_list_t next = {0};
    size_t offset = 2;
    if(self == NULL || buf == NULL || size < 2 || (self->count > 0 &&
       (self->tasks == NULL || (size_t)self->count > self->capacity)))
        return object_error("invalid command list data reader");
    int16_t count = object_signed_half((uint32_t)buf[0] | (uint32_t)buf[1] << 8);
    if(count > 0) {
        if((size - 2) / 59 < (size_t)count)
            return object_error("truncated command list");
        next.tasks = calloc((size_t)count, sizeof(*next.tasks));
        if(next.tasks == NULL)
            return object_error("command pointer array allocation failed");
        next.count = count;
        next.capacity = (size_t)count;
        for(int32_t i = 0; i < count; ++i) {
            int16_t kind = object_signed_half((uint32_t)buf[offset] |
                                               (uint32_t)buf[offset + 1] << 8);
            offset += 2;
            next.tasks[i] = ps2_func_2CC240(&next, kind, i);
            if(next.tasks[i] == NULL ||
               ps2_func_2CBCF0(next.tasks[i], buf + offset, size - offset,
                                graphics, graphic_count, sounds, sound_count, NULL) != 1) {
                ps2_func_2CC1A0(&next);
                return object_error("unsupported/failed original command factory or data");
            }
            offset += 57;
        }
    } else {
        next.count = count;
    }
    next.methods = self->methods;
    memcpy(next.padding0A, self->padding0A, sizeof(next.padding0A));
    if(ps2_func_2CC1A0(self) != 1) {
        ps2_func_2CC1A0(&next);
        return -1;
    }
    *self = next;
    if(consumed != NULL) *consumed = offset;
    return 1;
}

void ps2_object_task_bank_release(ps2_object_task_bank_t *bank) {
    if(bank != NULL) {
        for(unsigned i = 0; i < PS2_OBJECT_MASTER_LIMIT; ++i)
            if(bank->lists[i] != NULL) {
                ps2_func_2CC1A0(bank->lists[i]);
                free(bank->lists[i]);
            }
        free(bank);
    }
}

ps2_object_task_bank_t *ps2_object_task_bank_load(const uint8_t *buf, size_t size,
                    const ps2_graphic_t *const *graphics, size_t graphic_count,
                    const ps2_sound_t *const *sounds, size_t sound_count) {
    if(buf == NULL) {
        object_error("missing complete command bank input");
        return NULL;
    }
    ps2_object_task_bank_t *bank = calloc(1, sizeof(*bank));
    if(bank == NULL) {
        object_error("command bank allocation failed");
        return NULL;
    }
    size_t offset = 0;
    for(unsigned i = 0; i < PS2_OBJECT_MASTER_LIMIT; ++i) {
        size_t used;
        if(offset >= size) goto fail;
        if(buf[offset++] == 0) continue;
        bank->lists[i] = calloc(1, sizeof(*bank->lists[i]));
        if(bank->lists[i] == NULL ||
           ps2_func_2CC080(bank->lists[i], buf + offset, size - offset,
                            graphics, graphic_count, sounds, sound_count, &used) != 1)
            goto fail;
        offset += used;
    }
    if(offset != size) goto fail;
    return bank;
fail:
    object_error("invalid, trailing or failed complete command bank data");
    ps2_object_task_bank_release(bank);
    return NULL;
}

ps2_object_task_bank_t *ps2_object_task_bank_load_archive(
                    const ps2_graphic_t *const *graphics, size_t graphic_count,
                    const ps2_sound_t *const *sounds, size_t sound_count) {
    size_t size;
    uint8_t *buf = ps2_campaign_load_resource(GENIE_COMMANDS_ENTRY, &size);
    if(buf == NULL)
        return NULL;
    ps2_object_task_bank_t *bank = ps2_object_task_bank_load(
        buf, size, graphics, graphic_count, sounds, sound_count);
    free(buf);
    return bank;
}

int ps2_object_master_bind_tasks(ps2_object_master_t *master,
                                  const ps2_object_task_bank_t *bank) {
    if(master == NULL || master->type < GENIE_UNIT_BIRD)
        return object_error("invalid family40 command-bank binding");
    if(bank != NULL && (master->id < 0 || master->id >= PS2_OBJECT_MASTER_LIMIT))
        return object_error("family40 command bank index outside world bank");
    master->tasks = bank == NULL ? NULL : bank->lists[master->id];
    return 1;
}

static ps2_memory_reclaim_t memory_reclaim;
static void *memory_reclaim_context;
static int memory_missed;

void ps2_memory_set_reclaim(ps2_memory_reclaim_t reclaim, void *context) {
    memory_reclaim = reclaim;
    memory_reclaim_context = context;
}

/* In brackets, the functions of the library and not the macros of ps2_memory.h. */
static int memory_give_way(void) {
    if(memory_reclaim != NULL && memory_reclaim(memory_reclaim_context) != 0)
        return 1;
    memory_missed = 1;
    return 0;
}

int ps2_memory_missed(void) {
    const int missed = memory_missed;
    memory_missed = 0;
    return missed;
}

void *ps2_memory_calloc(size_t count, size_t size) {
    void *data;
    while((data = (calloc)(count, size)) == NULL && count != 0 && size != 0 && memory_give_way())
        ;
    return data;
}

void *ps2_memory_malloc(size_t size) {
    void *data;
    while((data = (malloc)(size)) == NULL && size != 0 && memory_give_way())
        ;
    return data;
}

void *ps2_memory_realloc(void *data, size_t size) {
    void *moved;
    while((moved = (realloc)(data, size)) == NULL && size != 0 && memory_give_way())
        ;
    return moved;
}

size_t ps2_memory_free_bytes(void) {
#ifdef _arch_dreamcast
    extern void *sbrk(ptrdiff_t increment);
    struct mallinfo info = mallinfo();
    uintptr_t top = (uintptr_t)sbrk(0);
    uintptr_t limit = (uintptr_t)_arch_mem_top - 65536u; /* KOS sbrk limit */
    return (size_t)info.fordblks + (top < limit ? limit - top : 0);
#else
    return 0;
#endif
}

int ps2_object_master_table_load(ps2_object_master_table_t *table,
                                 const uint8_t *buf, size_t size) {
    genie_unit_t *units;
    ps2_object_damage_graphic_t *damage_storage;
    ps2_technology_attack_t *attribute_storage;
    ps2_object_master_t *entries;
    unsigned present, i, j;
    size_t used, damage_total = 0, damage_next = 0;
    size_t attribute_total = 0, attribute_next = 0;
    if(table == NULL || buf == NULL)
        return object_error("invalid civilization master table input");
    units = malloc(GENIE_MAX_UNITS * sizeof(*units));
    if(units == NULL)
        return object_error("civilization master parsing allocation failed");
    if(genie_parse_civ_units(buf, size, units, &present, &used) != 0 || used != size) {
        free(units);
        return object_error("invalid or trailing civilization master data");
    }
    for(i = 0; i < GENIE_MAX_UNITS; ++i)
        if(units[i].present) {
            damage_total += units[i].damage_count;
            if(units[i].attack_record_count > INT16_MAX ||
               units[i].armour_record_count > INT16_MAX) {
                free(units);
                return object_error("combat attribute count exceeds native signed16");
            }
            attribute_total += units[i].attack_record_count + units[i].armour_record_count;
        }
    damage_storage = damage_total == 0 ? NULL :
        calloc(damage_total, sizeof(*damage_storage));
    if(damage_total != 0 && damage_storage == NULL) {
        free(units);
        return object_error("civilization damage graphics allocation failed");
    }
    attribute_storage = attribute_total == 0 ? NULL :
        calloc(attribute_total, sizeof(*attribute_storage));
    if(attribute_total != 0 && attribute_storage == NULL) {
        free(damage_storage);
        free(units);
        return object_error("civilization combat attribute allocation failed");
    }
    entries = calloc(PS2_OBJECT_MASTER_LIMIT, sizeof(*entries));
    if(entries == NULL) {
        free(attribute_storage);
        free(damage_storage);
        free(units);
        return object_error("civilization master table allocation failed");
    }
    ps2_object_master_table_release(table);
    table->entries = entries;
    table->entry_count = PS2_OBJECT_MASTER_LIMIT;
    table->present = present;
    table->damage_storage = damage_storage;
    table->damage_storage_count = damage_total;
    table->attribute_storage = attribute_storage;
    table->attribute_storage_count = attribute_total;
    for(i = 0; i < PS2_OBJECT_MASTER_LIMIT; ++i) {
        const genie_unit_t *unit = &units[i];
        ps2_object_master_t *master = &table->entries[i];
        if(!unit->present)
            continue;
        master->id = unit->id;
        master->type = unit->type;
        master->base_id = unit->base_id;
        master->unit_class = unit->unit_class;
        master->hitpoints = unit->hp;
        master->build_time = unit->train_time;
        master->train_location = unit->train_location;
        master->f77 = unit->f77;
        master->attack_graphic_id = -1;
        master->fF6 = -1;
        master->f104 = -1;
        if(unit->type >= GENIE_UNIT_COMBAT) {
            master->attack_graphic_id = unit->attack_graphic;
            master->fE8 = unit->base_armor;
            master->fE9 = unit->fE9;
            master->fF6 = unit->fF6;
            master->fF8 = unit->range;
            master->fFC = unit->blast_radius;
            master->f100 = unit->reload;
            master->f104 = unit->projectile;
            master->f106 = unit->accuracy;
            master->f108 = unit->attack_type;
            memcpy(master->weapon_offset, unit->weapon_offset, sizeof(master->weapon_offset));
            master->f118 = unit->min_range;
            master->f11C = unit->displayed_melee_armour;
            master->f11E = unit->displayed_attack;
            master->f120 = unit->displayed_range;
            master->f124 = unit->displayed_reload;
            master->f128 = unit->accuracy_dispersion;
            master->native_attributes = 1;
            master->attack_count = (int16_t)unit->attack_record_count;
            master->armor_count = (int16_t)unit->armour_record_count;
            master->attack_capacity = unit->attack_record_count;
            master->armor_capacity = unit->armour_record_count;
            for(unsigned kind = 0; kind < 2; ++kind) {
                unsigned count = kind == 0 ? unit->attack_record_count : unit->armour_record_count;
                const uint8_t *raw = kind == 0 ? unit->attack_data : unit->armour_data;
                ps2_technology_attack_t *records = count != 0 ?
                    attribute_storage + attribute_next : NULL;
                for(unsigned k = 0; k < count; ++k) {
                    uint16_t type = (uint16_t)raw[k * 4u] | (uint16_t)((uint16_t)raw[k * 4u + 1u] << 8);
                    uint16_t amount = (uint16_t)raw[k * 4u + 2u] | (uint16_t)((uint16_t)raw[k * 4u + 3u] << 8);
                    records[k].kind = type <= INT16_MAX ? (int16_t)type : (int16_t)((int32_t)type - 65536);
                    records[k].amount = amount <= INT16_MAX ? (int16_t)amount : (int16_t)((int32_t)amount - 65536);
                }
                if(kind == 0) master->attacks = records;
                else master->armor = records;
                attribute_next += count;
            }
        }
        master->f172 = unit->building_f172;
        memcpy(master->f178, unit->building_f178, sizeof(master->f178));
        master->f1A0 = unit->building_f1A0;
        if(unit->type == GENIE_UNIT_BUILDING) {
            master->construction_graphic_id = unit->construction_graphic;
            master->f170 = unit->building_f170;
            master->f1A2 = unit->building_f1A2;
            master->f1B0 = unit->building_f1B0;
            master->f174 = unit->building_f174;
            master->f176 = unit->building_f176;
            master->f1B1 = unit->building_f1B1;
            master->building_sound_id = unit->building_sound_id;
            memcpy(master->f180, unit->building_f180, sizeof(master->f180));
            memcpy(master->f190, unit->building_f190, sizeof(master->f190));
            master->f1A4_id = unit->building_f1A4_id;
            master->f1A8 = unit->building_f1A8;
            master->f1AC = unit->building_f1AC;
            memcpy(master->f1B2, unit->building_f1B2, sizeof(master->f1B2));
        }
        master->size_x = unit->size_x;
        master->size_y = unit->size_y;
        master->size_z = unit->size_z;
        master->f40 = unit->f40;
        memcpy(&master->f4C, &unit->f4C, sizeof(master->f4C));
        memcpy(&master->f50, &unit->f50, sizeof(master->f50));
        master->f03 = unit->f03;
        master->f90 = unit->f90;
        master->f91 = unit->f91;
        master->f76 = unit->f76;
        master->f78 = unit->f78;
#define BASE_FIELD(field) master->field = unit->field
        BASE_FIELD(f01); BASE_FIELD(f04); BASE_FIELD(f06); BASE_FIELD(f0C);
        BASE_FIELD(f41); BASE_FIELD(f43); BASE_FIELD(f3C); BASE_FIELD(f46);
        BASE_FIELD(f48); BASE_FIELD(f4A); BASE_FIELD(f54); BASE_FIELD(f56);
        BASE_FIELD(f57); BASE_FIELD(f6C); BASE_FIELD(f73); BASE_FIELD(f74);
        BASE_FIELD(f75); BASE_FIELD(f81); BASE_FIELD(f84); BASE_FIELD(f88);
        BASE_FIELD(f8C); BASE_FIELD(f92); BASE_FIELD(f93);
        BASE_FIELD(f2C_id); BASE_FIELD(f34_id); BASE_FIELD(f38_id);
#undef BASE_FIELD
        memcpy(&master->f94, &unit->f94, sizeof(master->f94));
        memcpy(&master->f98, &unit->f98, sizeof(master->f98));
        memcpy(&master->f9C, &unit->f9C, sizeof(master->f9C));
        master->f42 = unit->enabled;
        master->f44 = unit->icon;
        master->secondary_graphic_id = unit->secondary_graphic;
        master->dying_graphic_id = unit->dying_graphic;
        master->damage_count = unit->damage_count;
        master->damage_capacity = unit->damage_count;
        if(unit->damage_count != 0) {
            master->damage_graphics = damage_storage + damage_next;
            for(j = 0; j < unit->damage_count; ++j) {
                const uint8_t *record = unit->damage_data + j * 5u;
                uint16_t id = (uint16_t)record[0] | (uint16_t)((uint16_t)record[1] << 8);
                ps2_object_damage_graphic_t *entry = &master->damage_graphics[j];
                entry->graphic_id = id <= INT16_MAX ? (int16_t)id :
                    (int16_t)((int32_t)id - 65536);
                entry->f04 = record[2];
                /* 1C5E50's final byte write replaces the short's high byte. */
                entry->f05 = record[4];
            }
            damage_next += unit->damage_count;
        }
        if(unit->type == 25)
            master->create_ghost = ps2_func_1C48C0;
        master->elevation_mode = unit->elevation_mode;
        master->los = unit->los;
        master->obstruction_kind = unit->obstruction_kind;
        master->obstruction_category = unit->obstruction_category;
        master->terrain_effect_id = unit->terrain_effect_id;
        master->trail_master_id = unit->trail_master_id;
        master->trail_mode = unit->trail_mode;
        master->trail_spacing = unit->trail_spacing;
        master->speed = unit->speed;
        if(unit->type >= GENIE_UNIT_BIRD) {
            master->fCC = unit->fCC; master->fCE = unit->fCE;
            master->fD8 = unit->fD8; master->fDA = unit->fDA;
            memcpy(&master->fD0, &unit->fD0, sizeof(master->fD0));
            memcpy(&master->fD4, &unit->fD4, sizeof(master->fD4));
            master->fDC_id = unit->fDC_id; master->fE0_id = unit->fE0_id;
        }
        if(unit->type >= GENIE_UNIT_DEAD) {
            master->walking_graphic_id = unit->walking_graphic;
            master->secondary_walking_graphic_id = unit->secondary_walking_graphic;
            memcpy(&master->fB0, &unit->fB0, sizeof(master->fB0));
            memcpy(&master->fBC, &unit->fBC, sizeof(master->fBC));
            memcpy(&master->fC0, &unit->fC0, sizeof(master->fC0));
            memcpy(&master->fC4, &unit->fC4, sizeof(master->fC4));
        }
        if(unit->type == GENIE_UNIT_PROJECTILE) {
            master->f12C = unit->projectile_smart_mode;
            master->f12D = unit->projectile_hit_mode;
            master->f12E = unit->projectile_vanish_mode;
            master->f130 = unit->projectile_arc;
        }
        master->standing_graphic_id = unit->standing_graphic;
        master->f15C = unit->f15C;
        master->creation_sound_id = unit->creation_sound_id;
        master->f160 = unit->f160;
        master->f158 = unit->f158;
        master->f148 = unit->f148;
        master->f14C = unit->f14C; master->f150 = unit->f150; master->f154 = unit->f154;
        master->f164_id = unit->f164_id;
        master->f144 = unit->f144;
        master->f145 = unit->max_projectiles;
        master->f142 = unit->displayed_pierce_armour;
        for(j = 0; j < 3; ++j) {
            master->storage[j].id = unit->storage[j].id;
            master->storage[j].amount = unit->storage[j].amount;
            master->storage[j].mode = unit->storage[j].mode;
            master->costs[j].id = unit->costs[j].type;
            master->costs[j].amount = unit->costs[j].amount;
            master->costs[j].mode = unit->cost_mode[j];
            master->cost_reserved[j] = unit->cost_reserved[j];
        }
        if(unit->unit_class == 5) {
            master->f76 = 1;
            master->f78 = 20;
        }
        /* func_1C5E50 overrides the serialized height/deletion flag here. */
        if(unit->unit_class == 5 || unit->unit_class == 31 || unit->unit_class == 33) {
            master->size_z = 0.01f;
            master->f40 = 0;
        }
        /* func_2D7050 overrides the time and second cost for these definitions. */
        if(unit->type >= GENIE_UNIT_CREATABLE) {
            switch(unit->id) {
            case 597: case 613: case 612: case 611: case 142:
            case 484: case 483: case 482: case 481: case 141:
            case 617: case 616: case 615: case 614: case 71:
            case 621: case 620: case 619: case 618: case 109:
                master->build_time = 164;
                master->costs[1] = (ps2_object_cost_t){2, 100, 1};
                master->cost_reserved[1] = 0;
                break;
            }
        }
        if(unit->type == GENIE_UNIT_FLAG || unit->type == GENIE_UNIT_DOPPEL)
            master->create = ps2_func_1C2DC0;
        else if(unit->type == GENIE_UNIT_BUILDING)
            master->create = ps2_func_2D5E60;
        table->master[i] = master;
    }
    free(units);
    return 0;
}

void ps2_object_master_table_release(ps2_object_master_table_t *table) {
    if(table != NULL) {
        for(unsigned i = 0; table->entries != NULL && i < table->entry_count; ++i) {
            if(table->entries[i].dynamic_attributes) {
                free(table->entries[i].attacks);
                free(table->entries[i].armor);
            }
        }
        free(table->damage_storage);
        free(table->attribute_storage);
        free(table->entries);
        memset(table, 0, sizeof(*table));
    }
}

int ps2_object_master_table_clone(ps2_object_master_table_t *table,
                                  const ps2_object_master_table_t *source) {
    ps2_object_master_table_t built = {0}, *copy = &built;
    size_t damage_total = 0, attribute_total = 0, damage_next = 0, attribute_next = 0;
    unsigned present = 0;
    if(table == NULL || source == NULL || table == source)
        return object_error("master table clone requires distinct tables");
    for(unsigned i = 0; i < PS2_OBJECT_MASTER_LIMIT; ++i) {
        const ps2_object_master_t *master = source->master[i];
        if(master == NULL)
            continue;
        ++present;
        damage_total += master->damage_count;
        if(master->attack_count > 0) attribute_total += (size_t)master->attack_count;
        if(master->armor_count > 0) attribute_total += (size_t)master->armor_count;
    }
    copy->entries = ps2_memory_calloc(present > 0 ? present : 1, sizeof(*copy->entries));
    if(copy->entries == NULL)
        return object_error("player master table allocation failed");
    copy->entry_count = present;
    if(damage_total != 0)
        copy->damage_storage = ps2_memory_calloc(damage_total, sizeof(*copy->damage_storage));
    if(attribute_total != 0)
        copy->attribute_storage = ps2_memory_calloc(attribute_total, sizeof(*copy->attribute_storage));
    if((damage_total != 0 && copy->damage_storage == NULL) ||
       (attribute_total != 0 && copy->attribute_storage == NULL)) {
        ps2_object_master_table_release(copy);
        return object_error("player master record allocation failed");
    }
    copy->damage_storage_count = damage_total;
    copy->attribute_storage_count = attribute_total;
    for(unsigned i = 0; i < PS2_OBJECT_MASTER_LIMIT; ++i) {
        const ps2_object_master_t *master = source->master[i];
        ps2_object_master_t *destination = &copy->entries[copy->present];
        ps2_technology_master_clone_storage_t storage = {0};
        int result;
        if(master == NULL)
            continue;
        storage.damage = master->damage_count != 0 ? copy->damage_storage + damage_next : NULL;
        storage.damage_capacity = master->damage_count;
        storage.attacks = master->attack_count > 0 ? copy->attribute_storage + attribute_next : NULL;
        storage.attack_capacity = master->attack_count > 0 ? (size_t)master->attack_count : 0;
        attribute_next += storage.attack_capacity;
        storage.armor = master->armor_count > 0 ? copy->attribute_storage + attribute_next : NULL;
        storage.armor_capacity = master->armor_count > 0 ? (size_t)master->armor_count : 0;
        attribute_next += storage.armor_capacity;
        switch(master->type) {
        case 10: result = ps2_func_1C5B50(destination, master, storage.damage, storage.damage_capacity); break;
        case 20: result = ps2_func_1C2C60(destination, master, &storage); break;
        case 25: result = ps2_func_1C47A0(destination, master, &storage); break;
        case 30: result = ps2_func_1C52B0(destination, master, &storage); break;
        case 40: result = ps2_func_1C2220(destination, master, &storage); break;
        case 50: result = ps2_func_1C3220(destination, master, &storage); break;
        case 60: result = ps2_func_1C4B80(destination, master, &storage); break;
        case 70: result = ps2_func_2D6F60(destination, master, &storage); break;
        case 80: result = ps2_func_2D53B0(destination, master, &storage); break;
        default: result = object_error("unported native master clone family"); break;
        }
        if(result != 1) {
            ps2_object_master_table_release(copy);
                return -1;
        }
        destination->base_methods = master->base_methods;
        destination->create = master->create;
        destination->create_ghost = master->create_ghost;
        destination->motion_limit_58 = master->motion_limit_58;
        destination->motion_limit_5C = master->motion_limit_5C;
        destination->turn_rate = master->turn_rate;
        destination->genie_def = master->genie_def;
        copy->master[i] = destination;
        ++copy->present;
        damage_next += storage.damage_capacity;
    }
    ps2_object_master_table_release(table);
    *table = *copy;
    return 0;
}

int ps2_object_master_bind_references(ps2_object_master_t *master,
                                     const ps2_graphic_t *const *graphics,
                                     size_t graphic_count,
                                     const ps2_sound_t *const *sounds,
                                     size_t sound_count) {
    int16_t graphic_ids[5], sound_ids[6];
    unsigned graphic_references, sound_references;
    if(master == NULL || (master->damage_count != 0 &&
       (master->damage_graphics == NULL || master->damage_count > master->damage_capacity)))
        return object_error("invalid base master reference storage");
    graphic_ids[0] = master->standing_graphic_id;
    graphic_ids[1] = master->secondary_graphic_id;
    graphic_ids[2] = master->dying_graphic_id;
    graphic_ids[3] = master->walking_graphic_id;
    graphic_ids[4] = master->secondary_walking_graphic_id;
    graphic_references = master->type >= GENIE_UNIT_DEAD ? 5 : 3;
    sound_ids[0] = master->f2C_id;
    sound_ids[1] = master->creation_sound_id;
    sound_ids[2] = master->f34_id;
    sound_ids[3] = master->f38_id;
    sound_ids[4] = master->fDC_id;
    sound_ids[5] = master->fE0_id;
    sound_references = master->type >= GENIE_UNIT_BIRD ? 6 : 4;
    for(unsigned i = 0; i < graphic_references; ++i)
        if(graphics != NULL && graphic_ids[i] >= 0 && (size_t)graphic_ids[i] >= graphic_count)
            return object_error("base master graphic id outside loaded bank");
    for(unsigned i = 0; i < sound_references; ++i)
        if(sounds != NULL && sound_ids[i] >= 0 && (size_t)sound_ids[i] >= sound_count)
            return object_error("base master sound id outside loaded bank");
    for(unsigned i = 0; i < master->damage_count; ++i)
        if(graphics != NULL && master->damage_graphics[i].graphic_id >= 0 &&
           (size_t)master->damage_graphics[i].graphic_id >= graphic_count)
            return object_error("base master damage graphic id outside loaded bank");
    if(master->type >= GENIE_UNIT_COMBAT && graphics != NULL &&
       master->attack_graphic_id >= 0 &&
       (size_t)master->attack_graphic_id >= graphic_count)
        return object_error("combat master attack graphic id outside loaded bank");
    if(master->type >= GENIE_UNIT_CREATABLE && graphics != NULL &&
       master->f164_id >= 0 && (size_t)master->f164_id >= graphic_count)
        return object_error("TRIBE master graphic id outside loaded bank");
    if(master->type == GENIE_UNIT_BUILDING) {
        if(graphics != NULL && master->construction_graphic_id >= 0 &&
           (size_t)master->construction_graphic_id >= graphic_count)
            return object_error("construction graphic id outside loaded bank");
        if(sounds != NULL && ((master->building_sound_id >= 0 &&
           (size_t)master->building_sound_id >= sound_count) || (master->f1A4_id >= 0 &&
           (size_t)master->f1A4_id >= sound_count)))
            return object_error("building sound id outside loaded bank");
    }
#define GRAPHIC(id) (graphics != NULL && (id) >= 0 ? graphics[(id)] : NULL)
#define SOUND(id) (sounds != NULL && (id) >= 0 ? sounds[(id)] : NULL)
    master->standing_graphic = GRAPHIC(graphic_ids[0]);
    master->secondary_graphic = GRAPHIC(graphic_ids[1]);
    master->dying_graphic = GRAPHIC(graphic_ids[2]);
    if(master->type >= GENIE_UNIT_DEAD) {
        master->walking_graphic = GRAPHIC(graphic_ids[3]);
        master->secondary_walking_graphic = GRAPHIC(graphic_ids[4]);
    }
    if(master->type >= GENIE_UNIT_COMBAT)
        master->attack_graphic = GRAPHIC(master->attack_graphic_id);
    if(master->type >= GENIE_UNIT_CREATABLE)
        master->f164 = GRAPHIC(master->f164_id);
    if(master->type == GENIE_UNIT_BUILDING) {
        master->construction_graphic = GRAPHIC(master->construction_graphic_id);
        master->building_sound = SOUND(master->building_sound_id);
        master->f1A4 = SOUND(master->f1A4_id);
    }
    master->f2C = SOUND(sound_ids[0]);
    master->creation_sound = SOUND(sound_ids[1]);
    master->f34 = SOUND(sound_ids[2]);
    master->f38 = SOUND(sound_ids[3]);
    if(master->type >= GENIE_UNIT_BIRD) {
        master->fDC = SOUND(sound_ids[4]);
        master->fE0 = SOUND(sound_ids[5]);
    }
    for(unsigned i = 0; i < master->damage_count; ++i)
        master->damage_graphics[i].graphic = GRAPHIC(master->damage_graphics[i].graphic_id);
#undef GRAPHIC
#undef SOUND
    return 1;
}

void ps2_object_civ_release(ps2_object_civ_t *civ) {
    if(civ != NULL) {
        ps2_object_master_table_release(&civ->masters);
        free(civ->unit_definitions);
        free(civ->unit_data);
        free(civ->resources);
        free(civ);
    }
}

ps2_object_civ_t *ps2_object_civ_load(const uint8_t *buf, size_t size) {
    genie_civ_t info;
    ps2_object_civ_t *civ;
    if(genie_parse_civ_info(buf, size, &info, NULL, 0, NULL) != 0) {
        object_error("invalid civilization header");
        return NULL;
    }
    civ = calloc(1, sizeof(*civ));
    if(civ == NULL) {
        object_error("civilization metadata allocation failed");
        return NULL;
    }
    civ->unit_data = malloc(size);
    civ->unit_definitions = calloc(GENIE_MAX_UNITS, sizeof(*civ->unit_definitions));
    if(civ->unit_data == NULL || civ->unit_definitions == NULL) {
        object_error("civilization unit table allocation failed");
        ps2_object_civ_release(civ);
        return NULL;
    }
    memcpy(civ->unit_data, buf, size);
    civ->unit_data_size = size;
    if(genie_parse_civ_units(civ->unit_data, civ->unit_data_size,
                             civ->unit_definitions,
                             &civ->unit_definition_count, NULL) != 0) {
        object_error("invalid civilization Genie unit table");
        ps2_object_civ_release(civ);
        return NULL;
    }
    if(info.resource_count != 0) {
        civ->resources = malloc((size_t)info.resource_count * sizeof(*civ->resources));
        if(civ->resources == NULL) {
            object_error("civilization resources allocation failed");
            ps2_object_civ_release(civ);
            return NULL;
        }
    }
    if(genie_parse_civ_info(civ->unit_data, civ->unit_data_size, &civ->info, civ->resources,
                            info.resource_count, NULL) != 0) {
        object_error("invalid civilization resources");
        ps2_object_civ_release(civ);
        return NULL;
    }
    if(ps2_object_master_table_load(&civ->masters, civ->unit_data,
                                    civ->unit_data_size) != 0) {
        ps2_object_civ_release(civ);
        return NULL;
    }
    for(unsigned i = 0; i < PS2_OBJECT_MASTER_LIMIT; ++i) {
        if(civ->masters.master[i] != NULL)
            civ->masters.entries[i].genie_def = &civ->unit_definitions[i];
    }
    return civ;
}

ps2_object_civ_t *ps2_object_civ_load_archive(int index) {
    ps2_object_civ_t *civ;
    uint8_t *buf;
    size_t size;
    if(index < 0 || (unsigned)index >= GENIE_CIV_COUNT) {
        object_error("civilization index outside archive");
        return NULL;
    }
    buf = ps2_campaign_load_resource(GENIE_CIV_FIRST_ENTRY + index, &size);
    if(buf == NULL)
        return NULL;
    civ = ps2_object_civ_load(buf, size);
    free(buf);
    return civ;
}

int ps2_func_26EAB0(ps2_object_t *self, float amount) {
    int i;
    float duration;
    if(self == NULL || self->master == NULL || !isfinite(amount) ||
       !isfinite(self->hitpoints) || !isfinite(self->construction))
        return object_error("invalid func_26EAB0 input");
    for(i = 0; i < 4; ++i) {
        if(self->child[i] != NULL && ps2_func_26EAB0(self->child[i], amount) < 0)
            return -1;
    }
    if(self->state != 0 || self->hitpoints < 1.0f)
        return 1;
    if((self->flags & 0x800u) != 0)
        return object_error("26E9C0: a foundation off the map (flag 0x800) must be placed first");
    duration = (float)self->master->build_time;
    if(amount + self->construction > duration)
        amount = duration - self->construction;
    if(duration < 1.0f)
        self->hitpoints = (float)self->master->hitpoints;
    else
        self->hitpoints += (float)self->master->hitpoints * amount / duration;
    if(self->hitpoints > (float)self->master->hitpoints)
        self->hitpoints = (float)self->master->hitpoints;
    self->construction += amount;
    if(self->construction < (float)self->master->build_time)
        return 0;
    if(self->vtable == NULL || self->vtable->set_state == NULL)
        return object_error("object vt+0x70 not ported");
    return self->vtable->set_state(self, 2) < 0 ? -1 : 1;
}

ps2_object_t *ps2_func_2DCC30(ps2_object_player_t *self, int16_t type, uint8_t state,
                             float x, float y, float z, float angle) {
    const ps2_object_master_t *master;
    ps2_object_t *object;
    switch(type) {
    case 0x2A0: case 0x29F: case 0x298: case 0x297: case 0x50: case 0x51:
    case 0x180: case 0x265: case 0x264: case 0x263: case 0x1E3: case 0x1E2:
    case 0x1E1: case 0x268: case 0x267: case 0x266: case 0x26C: case 0x26B:
    case 0x26A:
        return NULL;
    default:
        break;
    }
    if(self == NULL || self->master == NULL || type < 0 ||
       (size_t)type >= self->master_count || !isfinite(x) || !isfinite(y) ||
       !isfinite(z)) {
        object_error("invalid func_2DCC30 input");
        return NULL;
    }
    master = self->master[type];
    if(master == NULL)
        return NULL; /* Original absent-master branch at 0x2DCD64. */
    if(master->create == NULL) {
        object_error("master vt+0x34 factory not ported");
        return NULL;
    }
    object = master->create(master, self, x, y, z);
    if(object == NULL) {
        object_error("master vt+0x34 failed to create an object");
        return NULL; /* DC: original dereferences the result unconditionally. */
    }
    if(object->master == NULL || object->vtable == NULL) {
        object_error("factory returned an uninitialized native object");
        return NULL;
    }
    if(state >= 7) {
        if(object->vtable->state7 == NULL) {
            object_error("object vt+0x7C not ported");
            return NULL;
        }
        if(object->vtable->state7(object) < 0)
            return NULL;
    } else if(state >= 3) {
        if(object->vtable->state3 == NULL) {
            object_error("object vt+0x80 not ported");
            return NULL;
        }
        if(object->vtable->state3(object) < 0)
            return NULL;
    } else if(object->master->type >= 31) {
        if(object->vtable->set_angle == NULL) {
            object_error("object vt+0xC4 not ported");
            return NULL;
        }
        object->vtable->set_angle(object, angle);
    } else {
        object->heading = (uint8_t)ps2_func_1233E0(angle);
    }
    master = self->master[type]; /* The original reloads after the virtual call. */
    if(master == NULL) {
        object_error("object callback removed its master definition");
        return NULL;
    }
    if(master->type == 80 && state == 2 && ps2_func_26EAB0(object, 10000.0f) < 0)
        return NULL;
    return object;
}

void ps2_func_366F90(ps2_object_pool_t *pool) {
    size_t i;
    if(pool == NULL) {
        object_error("invalid func_366F90 pool");
        return;
    }
    pool->recycled = pool->next = 0;
    pool->remaining = PS2_POOL_NORMAL_COUNT;
    for(i = 0; i < PS2_POOL_NORMAL_BLOCKS * PS2_POOL_BLOCK_OBJECTS; ++i)
        if(pool->normal[i / PS2_POOL_BLOCK_OBJECTS] != NULL)
            pool->normal[i / PS2_POOL_BLOCK_OBJECTS][i % PS2_POOL_BLOCK_OBJECTS].pool_type = 0;
    for(i = 0; i < PS2_POOL_TYPE10_BLOCKS * PS2_POOL_BLOCK_OBJECTS; ++i)
        if(pool->type10[i / PS2_POOL_BLOCK_OBJECTS] != NULL)
            pool->type10[i / PS2_POOL_BLOCK_OBJECTS][i % PS2_POOL_BLOCK_OBJECTS].pool_type = 0;
    for(i = 0; i < PS2_POOL_TYPE60_COUNT; ++i)
        pool->type60[i].pool_type = 0;
    for(i = 0; i < PS2_POOL_TYPE25_BLOCKS * PS2_POOL_BLOCK_OBJECTS; ++i)
        if(pool->type25[i / PS2_POOL_BLOCK_OBJECTS] != NULL)
            pool->type25[i / PS2_POOL_BLOCK_OBJECTS][i % PS2_POOL_BLOCK_OBJECTS].pool_type = 0;
}

static ps2_object_t *pool_block_slot(ps2_object_t **blocks, size_t count, size_t index) {
    ps2_object_t **block;
    if(index >= count) {
        object_error("object pool slot outside its original limit");
        return NULL;
    }
    block = &blocks[index / PS2_POOL_BLOCK_OBJECTS];
    if(*block == NULL) {
        *block = ps2_memory_calloc(PS2_POOL_BLOCK_OBJECTS, sizeof(**block));
        if(*block == NULL) {
            object_error("object pool block allocation failed");
            return NULL;
        }
    }
    return &(*block)[index % PS2_POOL_BLOCK_OBJECTS];
}

ps2_object_t *ps2_object_pool_normal_slot(ps2_object_pool_t *pool, size_t index) {
    return pool == NULL ? NULL :
        pool_block_slot(pool->normal, PS2_POOL_NORMAL_COUNT, index);
}

ps2_object_t *ps2_object_pool_type10_slot(ps2_object_pool_t *pool, size_t index) {
    return pool == NULL ? NULL :
        pool_block_slot(pool->type10, PS2_POOL_TYPE10_COUNT, index);
}

ps2_object_t *ps2_object_pool_type25_slot(ps2_object_pool_t *pool, size_t index) {
    return pool == NULL ? NULL :
        pool_block_slot(pool->type25, PS2_POOL_TYPE25_COUNT, index);
}

void ps2_object_pool_release(ps2_object_pool_t *pool) {
    size_t i;
    if(pool == NULL)
        return;
    for(i = 0; i < PS2_POOL_NORMAL_BLOCKS; ++i) {
        free(pool->normal[i]);
        pool->normal[i] = NULL;
    }
    for(i = 0; i < PS2_POOL_TYPE10_BLOCKS; ++i) {
        free(pool->type10[i]);
        pool->type10[i] = NULL;
    }
    for(i = 0; i < PS2_POOL_TYPE25_BLOCKS; ++i) {
        free(pool->type25[i]);
        pool->type25[i] = NULL;
    }
}

/* Lowest free slot, exactly as in one contiguous array. */
static ps2_object_t *reserve_block_slot(ps2_object_t **blocks, size_t count, uint8_t type,
                                        int *failed) {
    size_t i;
    for(i = 0; i < count; ++i) {
        ps2_object_t *slot = pool_block_slot(blocks, count, i);
        if(slot == NULL) {
            *failed = 1;
            return NULL;
        }
        if(slot->pool_type == 0) {
            slot->pool_type = type;
            return slot;
        }
    }
    return NULL;
}

static int blocks_contain(ps2_object_t *const *blocks, size_t block_count, size_t count,
                          const ps2_object_t *object) {
    size_t i;
    for(i = 0; i < block_count; ++i) {
        uintptr_t base = (uintptr_t)blocks[i], address = (uintptr_t)object;
        if(blocks[i] != NULL && address >= base &&
           address - base < PS2_POOL_BLOCK_OBJECTS * sizeof(*object))
            return (address - base) % sizeof(*object) == 0 &&
                i * PS2_POOL_BLOCK_OBJECTS + (address - base) / sizeof(*object) < count;
    }
    return 0;
}

static ps2_object_t *reserve_slot(ps2_object_t *slots, size_t count, uint8_t type) {
    size_t i;
    for(i = 0; i < count; ++i) {
        if(slots[i].pool_type == 0) {
            slots[i].pool_type = type;
            return &slots[i];
        }
    }
    return NULL;
}

static int valid_pool_counters(const ps2_object_pool_t *pool) {
    return pool->next >= 0 && pool->next <= PS2_POOL_NORMAL_COUNT &&
        pool->recycled >= 0 && pool->recycled <= pool->next &&
        pool->remaining == PS2_POOL_NORMAL_COUNT - pool->next + pool->recycled;
}

ps2_object_t *ps2_func_367230(ps2_object_pool_t *pool, uint8_t type) {
    ps2_object_t *object;
    int failed = 0;
    if(pool == NULL) {
        object_error("invalid func_367230 pool");
        return NULL;
    }
    if(type == 10) {
        object = reserve_block_slot(pool->type10, PS2_POOL_TYPE10_COUNT, type, &failed);
        if(object != NULL || failed)
            return object;
        /* 0x367298: only exhausted type 10 falls through to the normal pool. */
    } else if(type == 60) {
        return reserve_slot(pool->type60, PS2_POOL_TYPE60_COUNT, type);
    } else if(type == 25) {
        object = reserve_block_slot(pool->type25, PS2_POOL_TYPE25_COUNT, type, &failed);
        if(object != NULL && object->vtable == NULL)
            object->vtable = pool->type25_vtable;
        return object;
    }
    if(!valid_pool_counters(pool)) {
        object_error("inconsistent func_367230 normal pool counters");
        return NULL;
    }
    if(pool->recycled != 0) {
        object = reserve_block_slot(pool->normal, PS2_POOL_NORMAL_COUNT, type, &failed);
        if(object == NULL) {
            object_error("func_367230 recycled slot not found");
            return NULL;
        }
        --pool->recycled;
    } else {
        if(pool->next == PS2_POOL_NORMAL_COUNT)
            return NULL;
        object = ps2_object_pool_normal_slot(pool, (size_t)pool->next);
        if(object == NULL)
            return NULL;
        ++pool->next;
        object->pool_type = type;
    }
    --pool->remaining;
    return object;
}

static int pool_contains(const ps2_object_t *slots, size_t count,
                         const ps2_object_t *object) {
    uintptr_t base = (uintptr_t)slots, address = (uintptr_t)object;
    return address >= base && address - base < count * sizeof(*slots) &&
        (address - base) % sizeof(*slots) == 0;
}

static int pool_release_kind(const ps2_object_pool_t *pool,
                             const ps2_object_t *object, int *normal) {
    int in_type10, in_normal;
    if(pool == NULL)
        return object_error("invalid func_367470 pool");
    in_type10 = blocks_contain(pool->type10, PS2_POOL_TYPE10_BLOCKS,
                               PS2_POOL_TYPE10_COUNT, object);
    in_normal = blocks_contain(pool->normal, PS2_POOL_NORMAL_BLOCKS,
                               PS2_POOL_NORMAL_COUNT, object);
    if(!in_type10 && !in_normal &&
       !pool_contains(pool->type60, PS2_POOL_TYPE60_COUNT, object) &&
       !blocks_contain(pool->type25, PS2_POOL_TYPE25_BLOCKS, PS2_POOL_TYPE25_COUNT, object))
        return object_error("func_367470 object does not belong to this pool");
    if(object->pool_type == 0)
        return object_error("func_367470 object already released");
    *normal = !((object->pool_type == 10 && in_type10) ||
               object->pool_type == 60 || object->pool_type == 25);
    if(*normal && (!in_normal || !valid_pool_counters(pool)))
       return object_error("inconsistent func_367470 normal pool");
    return 0;
}

static void pool_release_slot(ps2_object_pool_t *pool, ps2_object_t *object,
                             int normal) {
    object->pool_type = 0;
    if(normal) {
       ++pool->recycled;
       ++pool->remaining;
    }
}

int ps2_object_pool_release_destroyed(ps2_object_pool_t *pool,
                                     ps2_object_t *object) {
    int normal;
    if(object == NULL)
       return 0;
    if(pool_release_kind(pool, object, &normal) < 0)
       return -1;
    pool_release_slot(pool, object, normal);
    return 0;
}

int ps2_func_367470(ps2_object_pool_t *pool, ps2_object_t *object) {
    int normal;
    if(object == NULL)
       return 0;
    if(pool_release_kind(pool, object, &normal) < 0)
       return -1;
    if(!normal) {
        if(object->vtable == NULL || object->vtable->destroy == NULL)
            return object_error("object vt+0x14 destructor not ported");
        object->vtable->destroy(object, 1);
    } else {
        if(object->vtable == NULL || object->vtable->recycle == NULL)
            return object_error("object vt+0x398 recycle not ported");
        object->vtable->recycle(object);
    }
    pool_release_slot(pool, object, normal);
    return 0;
}

static ps2_object_t *create_pooled_object(const ps2_object_master_t *master,
                                         ps2_object_player_t *owner, uint8_t type,
                                         float x, float y, float z) {
    ps2_object_t *object;
    ps2_object_pool_t *pool;
    int32_t recycled, next, remaining;
    if(master == NULL || owner == NULL || !isfinite(x) || !isfinite(y) ||
       !isfinite(z)) {
        object_error("invalid pooled master factory input");
        return NULL;
    }
    if(ps2_func_1EBA00(&owner->objects) != 0)
        return NULL;
    pool = owner->pool;
    if(pool == NULL) {
        object_error("master factory has no native object pool");
        return NULL;
    }
    recycled = pool->recycled;
    next = pool->next;
    remaining = pool->remaining;
    object = ps2_func_367230(pool, type);
    if(object == NULL)
        return NULL;
    if(object->vtable == NULL || object->vtable->initialize == NULL) {
        /* DC: undo only this reservation; no initializer has run. */
        object->pool_type = 0;
        pool->recycled = recycled;
        pool->next = next;
        pool->remaining = remaining;
        object_error("object vt+0x0C initializer not ported");
        return NULL;
    }
    object->vtable->initialize(object, master, owner, 1, x, y, z);
    return object;
}

ps2_object_t *ps2_func_1C2DC0(const ps2_object_master_t *master,
                             ps2_object_player_t *owner, float x, float y, float z) {
    return create_pooled_object(master, owner, 20, x, y, z);
}

ps2_object_t *ps2_func_2D5E60(const ps2_object_master_t *master,
                             ps2_object_player_t *owner, float x, float y, float z) {
    return create_pooled_object(master, owner, 80, x, y, z);
}

void ps2_object_registry_init(ps2_object_registry_t *registry) {
    if(registry == NULL) {
        object_error("invalid native object registry");
        return;
    }
    memset(registry, 0, sizeof(*registry));
    registry->capacity = PS2_OBJECT_REGISTRY_CAPACITY;
    registry->vtable = &ps2_rge_object_registry_vtable;
}

static int valid_registry(const ps2_object_registry_t *registry) {
    return registry != NULL && registry->capacity > 0 &&
        registry->capacity <= PS2_OBJECT_REGISTRY_CAPACITY;
}

ps2_object_t *ps2_func_332E60(const ps2_object_registry_t *registry, int32_t id) {
    if(id < 0)
        return NULL;
    if(!valid_registry(registry)) {
        object_error("invalid func_332E60 registry");
        return NULL;
    }
    if(id >= registry->capacity)
        return NULL;
    return registry->objects[id];
}

int ps2_func_314550(const ps2_object_registry_t *world, int32_t player,
                    int32_t master_id, uint32_t kind, uint32_t work) {
    const ps2_object_player_t *owner;
    const ps2_object_master_t *master;
    const ps2_object_task_list_t *list;
    if(world == NULL || world->players == NULL || player < 0 ||
       (size_t)player >= world->player_count ||
       (owner = world->players[player]) == NULL || owner->master == NULL ||
       master_id < 0 || (size_t)master_id >= owner->master_count ||
       (master = owner->master[master_id]) == NULL || (list = master->tasks) == NULL)
        return object_error("missing func_314550 private master/task list");
    for(int32_t i = 0; i < list->count; ++i) {
        const ps2_object_task_t *task;
        if(list->tasks == NULL || (size_t)i >= list->capacity ||
           (task = list->tasks[i]) == NULL)
            return object_error("func_314550 task scan outside borrowed backing");
        if(task->data.f06 == (uint8_t)kind && task->data.f08 == (uint8_t)work)
            return 1;
    }
    return 0;
}

int32_t ps2_func_332EA0(ps2_object_registry_t *registry) {
    int32_t id;
    if(!valid_registry(registry))
        return object_error("invalid func_332EA0 registry");
    if(registry->forced != 0) {
        if(registry->forced_id < 0 || registry->forced_id >= registry->capacity)
            return object_error("func_332EA0 forced id outside registry");
        return registry->forced_id;
    }
    if(registry->cursor < 0)
        return object_error("func_332EA0 negative registry cursor");
    id = registry->cursor;
    while(id < registry->capacity && registry->objects[id] != NULL)
        ++id;
    if(id >= registry->capacity) {
        id = 0;
        while(id < registry->capacity && registry->objects[id] != NULL)
            ++id;
    }
    registry->cursor = id + 1;
    if(id == registry->capacity)
        return object_error("func_332EA0 object registry exhausted");
    return id;
}

int ps2_func_1EBA00(const ps2_object_list_t *list) {
    if(list == NULL)
        return object_error("invalid func_1EBA00 player object list");
    return list->count >= list->capacity;
}

static int valid_object_list(const ps2_object_list_t *list) {
    return list != NULL && list->count >= 0 && list->capacity >= 0 &&
        list->count <= list->capacity && (list->capacity == 0 || list->items != NULL);
}

int ps2_func_1EBAA0(ps2_object_list_t *list, ps2_object_t *object) {
    int index;
    if(!valid_object_list(list) || object == NULL)
        return object_error("invalid func_1EBAA0 player object list input");
    if(ps2_func_1EBA00(list))
        return -1;
    index = list->count;
    list->items[index] = object;
    ++list->count;
    return index;
}

int ps2_func_1EBB10(ps2_object_list_t *list, ps2_object_t *object, int16_t index) {
    int i, indexed;
    ps2_object_t *last;
    if(list == NULL)
        return object_error("invalid func_1EBB10 player object list");
    if(list->frozen != 0)
        return 0;
    if(!valid_object_list(list))
        return object_error("invalid func_1EBB10 player object list storage");
    indexed = index >= 0 && index < list->count;
    i = index;
    if(!indexed) {
        for(i = 0; i < list->count; ++i)
            if(list->items[i] == object)
                break;
        if(i == list->count)
            return 0;
    }
    last = list->items[list->count - 1];
    if((indexed || i < list->count - 1) && last == NULL)
        return object_error("func_1EBB10 null object in dense list");
    --list->count;
    if(indexed || i < list->count) {
        list->items[i] = last;
        last->player_index = (int16_t)i;
    }
    list->items[list->count] = NULL;
    return 1;
}

int ps2_func_1EC350(const ps2_object_list_t *list, int32_t master_id,
                    int32_t filter_state, uint32_t state, ps2_object_t *reference,
                    const ps2_object_region_view_t *regions, float x, float y,
                    ps2_object_t **result) {
    ps2_object_t *nearest = NULL;
    float best = -1.0f;
    int32_t region = -1;
    if(result == NULL)
        return object_error("missing func_1EC350 output");
    *result = NULL;
    if(!(x <= -1.0f) && !(y <= -1.0f) && reference != NULL) {
        int32_t rx = ps2_func_123350(x), ry = ps2_func_123350(y);
        region = ps2_func_269E50(reference, regions, rx, ry);
        if(region < 0)
            return -1;
        region = (uint8_t)region;
    }
    if(!valid_object_list(list))
        return object_error("invalid func_1EC350 player object list");
    for(int32_t i = 0; i < list->count; ++i) {
        ps2_object_t *object = list->items[i];
        float dx, dy, distance;
        volatile float squared_x, squared_y;
        if(object == NULL || object->master == NULL)
            return object_error("missing func_1EC350 dense object/master");
        if(object->master->id != master_id ||
           (filter_state != 0 && object->state != (uint8_t)state))
            continue;
        if(x == -1.0f || y == -1.0f) {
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
        dx = x - object->x;
        dy = y - object->y;
        squared_x = dx * dx;
        squared_y = dy * dy;
        distance = squared_x + squared_y;
        if(best == -1.0f || !(best <= distance)) {
            best = distance;
            nearest = object;
        }
    }
    *result = nearest;
    return nearest != NULL;
}

static void add_count(int16_t *value, int32_t amount) {
    /* Original addu/sh retains only the low 16 bits. */
    uint16_t bits = (uint16_t)((uint16_t)*value + (uint16_t)amount);
    *value = (int16_t)(bits <= INT16_MAX ? (int32_t)bits : (int32_t)bits - 65536);
}

static int count_master(const ps2_object_player_t *self, int32_t id,
                         const ps2_object_master_t **master) {
    if(id < 0 || id >= PS2_OBJECT_MASTER_LIMIT || (size_t)id >= self->master_count)
        return object_error("player count master id outside native table");
    *master = self->master[id];
    return *master != NULL;
}

static int update_player_counts(ps2_object_player_t *self, int32_t id,
                                 int32_t amount, int second_set) {
    const ps2_object_master_t *definition, *counted;
    ps2_object_counts_t *counts;
    int status, groups = 1, unit_class;
    if(self == NULL || self->master == NULL)
        return object_error("invalid player counts input");
    if(id < 0 || id >= PS2_OBJECT_MASTER_LIMIT)
        return 0;
    status = count_master(self, id, &definition);
    if(status <= 0)
        return status;
    if(definition->f77 != 2 && definition->f77 != 10) {
        id = definition->base_id;
        status = count_master(self, id, &definition);
        if(status <= 0)
            return status;
    }
    counted = definition;
    if(definition->type == 80) {
        if(definition->f172 != -1) {
            id = definition->f172;
            status = count_master(self, id, &counted);
            if(status <= 0)
                return status;
        }
        if(definition->f1A0 != -1 && definition->f178[0] == -1)
            groups = 0;
    }
    counts = second_set ? &self->counts_b : &self->counts_a;
    add_count(&counts->by_id[id], amount);
    unit_class = counted->unit_class;
    if(unit_class < 0 || unit_class >= PS2_OBJECT_CLASS_LIMIT || !groups)
        return 1;
    add_count(&counts->by_class[unit_class], amount);
    if(counted->type < 70 || unit_class == 27 || unit_class == 39)
        return 1;
    if(counted->train_location == 118)
        add_count(&counts->train_118, amount);
    else if(counted->train_location != -1)
        add_count(&counts->train_other, amount);
    return 1;
}

int ps2_func_207AB0(ps2_object_player_t *self, int32_t id, int32_t amount) {
    return update_player_counts(self, id, amount, 0);
}

int ps2_func_207C30(ps2_object_player_t *self, int32_t id, int32_t amount) {
    return update_player_counts(self, id, amount, 1);
}

static ps2_object_list_t *registration_list(ps2_object_player_t *self,
                                            uint8_t flag1, uint8_t flag4) {
    return flag1 ? &self->flag1_objects : flag4 ? &self->flag4_objects : &self->objects;
}

int ps2_object_player_add_skipped(const ps2_object_player_t *self, int index,
                                  uint8_t flag1, uint8_t flag4) {
    const ps2_object_list_t *list;
    if(index != -1 || self == NULL)
        return 0;
    list = flag1 ? &self->flag1_objects : flag4 ? &self->flag4_objects : &self->objects;
    return valid_object_list(list) && ps2_func_1EBA00(list);
}

int ps2_func_2077B0(ps2_object_player_t *self, ps2_object_t *object,
                    uint8_t flag1, uint8_t flag4) {
    int index;
    if(self == NULL || object == NULL || object->master == NULL ||
       !valid_registry(self->registry) || self->registry->vtable == NULL ||
       self->registry->vtable->add == NULL)
        return object_error("invalid func_2077B0 registration services");
    if(ps2_func_207AB0(self, object->master->id, 1) < 0 ||
       ps2_func_207C30(self, object->master->id, 1) < 0)
        return -1;
    if(!valid_object_list(registration_list(self, flag1, flag4)))
        return object_error("invalid func_2077B0 player object list");
    /* A full list yields index -1; the registry add still runs. */
    index = ps2_func_1EBAA0(registration_list(self, flag1, flag4), object);
    if(index < 0 && !ps2_object_player_add_skipped(self, index, flag1, flag4))
        return -1;
    if(self->registry->vtable->add(self->registry, object) < 0)
        return -1;
    return index;
}

int ps2_func_207890(ps2_object_player_t *self, ps2_object_t *object,
                    uint8_t flag1, uint8_t flag4, int16_t index) {
    if(self == NULL || object == NULL || object->master == NULL ||
       !valid_registry(self->registry) || self->registry->vtable == NULL ||
       self->registry->vtable->remove == NULL)
        return object_error("invalid func_207890 registration services");
    if(ps2_func_207AB0(self, object->master->id, -1) < 0 ||
       ps2_func_207C30(self, object->master->id, -1) < 0)
        return -1;
    if(ps2_func_1EBB10(registration_list(self, flag1, flag4), object, index) < 0)
        return -1;
    return self->registry->vtable->remove(self->registry, object->id);
}

int ps2_func_26A540(ps2_object_t *self, int32_t enabled) {
    ps2_object_player_t *owner;
    int index;
    if(self == NULL)
        return object_error("invalid func_26A540 object");
    if((uint8_t)enabled == ((self->flags & 1u) != 0))
        return 1;
    if(enabled != 0) {
        ps2_func_26AD30(self, 2, 1);
        ps2_func_26AD30(self, 1, enabled);
        return 1;
    }
    if((self->flags & 2u) != 0) {
        ps2_func_26AD30(self, 1, enabled);
        ps2_func_26AD60(self, 2);
        return 1;
    }
    owner = self->owner;
    if(owner == NULL || owner->vtable == NULL || owner->vtable->remove == NULL)
        return object_error("func_26A540 owner vt+0x114 not ported");
    if(owner->vtable->remove(owner, self, (self->flags & 1u) != 0,
                             (self->flags & 4u) != 0, self->player_index) < 0)
        return -1;
    ps2_func_26AD30(self, 1, enabled);
    owner = self->owner;
    if(owner == NULL || owner->vtable == NULL || owner->vtable->add == NULL)
        return object_error("func_26A540 owner vt+0x110 not ported");
    index = owner->vtable->add(owner, self, (self->flags & 1u) != 0,
                               (self->flags & 4u) != 0);
    if(index < 0 && !ps2_object_player_add_skipped(owner, index,
            (self->flags & 1u) != 0, (self->flags & 4u) != 0))
        return -1;
    self->player_index = (int16_t)index;
    return 1;
}

int ps2_func_269030(ps2_object_t *self, ps2_object_t *source,
                    int16_t kind, int32_t mode) {
    (void)source;
    (void)kind;
    (void)mode;
    if(self == NULL)
        return object_error("invalid func_269030 object");
    if(self->f3A < 250)
        ++self->f3A;
    return ps2_func_26A540(self, 0);
}

int ps2_func_269060(ps2_object_t *self, ps2_object_t *source) {
    (void)source;
    if(self == NULL)
        return object_error("invalid func_269060 object");
    if(self->f3A > 0)
        --self->f3A;
    if(self->f3A == 0 && self->state == 2 && !(self->hitpoints < 0.0f))
        return ps2_func_26A540(self, 1);
    return 1;
}

int ps2_func_151E70(ps2_object_t *self) {
    if(self == NULL)
        return object_error("invalid func_151E70 object");
    if(self->f3A > 0)
        --self->f3A;
    return 1;
}

int ps2_func_196AD0(ps2_object_t *self, int32_t sender, int32_t target,
                     int32_t event, int32_t value0, int32_t value1, int32_t value2) {
    ps2_behavior_slot_t *slot;
    ps2_object_player_t *owner;
    if(self == NULL)
        return object_error("invalid func_196AD0 object");
    if(self->state != 2 && (self->state != 0 || event != 500))
        return 1;
    slot = self->fC8;
    if(slot != NULL) {
        int handled;
        if(slot->state == NULL)
            return object_error("missing func_196AD0 actual common state");
        handled = ps2_func_147BD0(slot->state, object_signed_half((uint32_t)sender),
                                  object_signed_half((uint32_t)target),
                                  object_signed_half((uint32_t)event),
                                  value0, value1, value2);
        if(handled < 0)
            return -1;
        if(handled != 0)
            return 1;
    }
    if(event == 699)
        return 1;
    owner = self->owner;
    if(owner == NULL || owner->vtable == NULL || owner->vtable->notify_event == NULL)
        return object_error("missing func_196AD0 owner vt+118");
    if(owner->vtable->notify_event(owner, sender, target, event,
                                    value0, value1, value2) < 0)
        return -1;
    return 1;
}

int ps2_func_196500(ps2_object_t *self, ps2_object_t *source) {
    if(ps2_func_151E70(self) < 0)
        return -1;
    if(source == NULL)
        return object_error("missing func_196500 source");
    if(source->id < 0)
        return 1;
    if(source->master == NULL)
        return object_error("missing func_196500 source master");
    if(self->vtable == NULL || self->vtable->notify_event == NULL)
        return object_error("missing func_196500 object vt+168");
    return self->vtable->notify_event(self, source->id, self->id, 699,
                                      source->master->unit_class, 0, 0);
}

int ps2_func_147FC0(ps2_object_player_t *self, int32_t sender, int32_t target,
                     int32_t event, int32_t value0, int32_t value1, int32_t value2) {
    (void)self;
    (void)sender;
    (void)target;
    (void)event;
    (void)value0;
    (void)value1;
    (void)value2;
    return 1;
}

int ps2_func_264120(ps2_object_t *self) {
    ps2_object_player_t *owner;
    int32_t id;
    int index;
    if(self == NULL || self->owner == NULL || self->owner->vtable == NULL ||
       self->owner->vtable->remove == NULL)
        return object_error("func_264120 owner vt+0x114 not ported");
    owner = self->owner;
    if(owner->vtable->remove(owner, self, (self->flags & 1) != 0, (self->flags & 4) != 0,
                             self->player_index) < 0)
        return -1;
    owner = self->owner;
    if(owner == NULL || owner->vtable == NULL || owner->vtable->add == NULL)
        return object_error("func_264120 owner vt+0x110 not ported");
    id = ps2_func_332EA0(owner->registry);
    if(id < 0)
        return -1;
    self->id = (int16_t)id;
    index = owner->vtable->add(owner, self, (self->flags & 1) != 0, (self->flags & 4) != 0);
    if(index < 0 && !ps2_object_player_add_skipped(owner, index,
            (self->flags & 1) != 0, (self->flags & 4) != 0))
        return -1;
    self->player_index = (int16_t)index;
    return index;
}

int ps2_func_332F60(ps2_object_registry_t *self, ps2_object_t *object) {
    ps2_object_t *previous;
    if(!valid_registry(self) || object == NULL || object->id < 0)
        return object_error("invalid func_332F60 registry input");
    if(object->id >= self->capacity && ps2_func_264120(object) < 0)
        return -1;
    if(object->id < 0 || object->id >= self->capacity)
        return object_error("func_332F60 reassigned id outside registry");
    previous = self->objects[object->id];
    /* Reentrant owner removal may clear this slot; retain the ELF's order. */
    self->objects[object->id] = object;
    self->used[object->id >> 5] |= UINT32_C(1) << (object->id & 31);
    self->count = self->count == INT32_MAX ? INT32_MIN : self->count + 1;
    if(previous != NULL && self->forced != 0) {
        self->forced = 0;
        if(ps2_func_264120(previous) < 0)
            return -1;
    }
    return 1;
}

int ps2_func_333000(ps2_object_registry_t *self, int32_t id) {
    if(!valid_registry(self))
        return object_error("invalid func_333000 registry");
    if(id < 0 || id >= self->capacity)
        return 0;
    self->objects[id] = NULL;
    self->used[id >> 5] &= ~(UINT32_C(1) << (id & 31));
    self->count = self->count == INT32_MIN ? INT32_MAX : self->count - 1;
    return 1;
}

int ps2_func_13B6F0(const ps2_object_t *self, int32_t player) {
    (void)self;
    (void)player;
    return 0;
}

int ps2_func_137E90(const ps2_object_player_t *self, int32_t x, int32_t y) {
    (void)self;
    (void)x;
    (void)y;
    return 0;
}

const ps2_object_player_vtable_t ps2_rge_object_player_vtable = {
    .add = ps2_func_2077B0, .remove = ps2_func_207890, .add_resource = ps2_func_204160,
    .notify_tile = ps2_func_137E90, .is_ally = ps2_func_202B90,
    .is_enemy = ps2_func_202B20, .notify_event = ps2_func_147FC0
};

const ps2_object_registry_vtable_t ps2_rge_object_registry_vtable = {
    .add = ps2_func_332F60, .remove = ps2_func_333000
};

int ps2_func_1ECBD0(ps2_object_footprint_list_t *list, ps2_object_player_t *owner) {
    if(list == NULL)
        return object_error("invalid func_1ECBD0 list");
    list->owner = owner;
    list->capacity = PS2_OBJECT_FOOTPRINT_CAPACITY;
    list->count = 0;
    return 1;
}

int ps2_func_1ECBF0(ps2_object_footprint_list_t *list, ps2_object_t *object,
                    const uint32_t *cell) {
    int16_t index;
    if(list == NULL || list->count < 0 || list->capacity < 0 ||
       list->capacity > PS2_OBJECT_FOOTPRINT_CAPACITY ||
       list->count > list->capacity)
        return object_error("invalid func_1ECBF0 list");
    if(list->count >= list->capacity)
        return 0;
    if(object == NULL || object->owner == NULL || list->owner == NULL)
        return object_error("missing func_1ECBF0 object owner");
    if(object->owner->number != list->owner->number)
        return 0;
    for(index = 0; index < list->count; ++index)
        if(list->objects[index] == object)
            return 0;
    if(cell == NULL || object->master == NULL)
        return object_error("missing func_1ECBF0 cell/master");
    index = list->count;
    list->objects[index] = object;
    list->cells[index] = cell;
    list->cell_words[index] = *cell;
    list->ids[index] = object->id;
    if(object->master->type >= 50 && object->fC6 != 0)
        list->cells[index] = &object->fF4;
    list->count = index + 1;
    return 1;
}

int ps2_func_1ECD00(ps2_object_footprint_list_t *list, ps2_object_t *object) {
    int16_t index, last;
    if(list == NULL || list->count < 0 ||
       list->count > PS2_OBJECT_FOOTPRINT_CAPACITY)
        return object_error("invalid func_1ECD00 list");
    for(index = 0; index < list->count; ++index)
        if(list->objects[index] == object)
            break;
    if(index == list->count)
        return 0;
    last = --list->count;
    if(index != last) {
        list->objects[index] = list->objects[last];
        list->cells[index] = list->cells[last];
        list->cell_words[index] = list->cell_words[last];
        list->ids[index] = list->ids[last];
    }
    list->objects[last] = NULL;
    list->cells[last] = NULL;
    list->cell_words[last] = 0;
    list->ids[last] = 0;
    return 1;
}

int ps2_func_1EC970(ps2_object_linked_list_t *list) {
    if(list == NULL)
        return object_error("invalid func_1EC970 list");
    list->head = NULL;
    list->count = 0;
    return 1;
}

int ps2_func_1EC9E0(ps2_object_linked_list_t *list) {
    ps2_object_node_t *node, *next;
    if(list == NULL)
        return object_error("invalid func_1EC9E0 list");
    for(node = list->head; node != NULL; node = next) {
        next = node->next;
        free(node);
    }
    list->head = NULL;
    list->count = 0;
    return 1;
}

ps2_object_node_t *ps2_func_1ECAE0(ps2_object_linked_list_t *list, ps2_object_t *object) {
    ps2_object_node_t *node;
    if(list == NULL) {
        object_error("invalid func_1ECAE0 linked list");
        return NULL;
    }
    node = calloc(1, sizeof(*node));
    if(node == NULL) {
        object_error("func_1ECAE0 node allocation failed");
        return NULL;
    }
    node->object = object;
    node->next = list->head;
    node->prev = NULL;
    if(list->head != NULL)
        list->head->prev = node;
    list->head = node;
    add_count(&list->count, 1);
    return node;
}

int ps2_func_1ECA30(ps2_object_linked_list_t *list, ps2_object_t *object,
                    ps2_object_node_t *node) {
    ps2_object_node_t *found;
    if(list == NULL)
        return object_error("invalid func_1ECA30 linked list");
    for(found = list->head; found != NULL; found = found->next)
        if(node != NULL ? found == node : found->object == object)
            break;
    if(found == NULL)
        return node != NULL && list->head != NULL ?
            object_error("func_1ECA30 node does not belong to list") : 0;
    if(found->prev != NULL)
        found->prev->next = found->next;
    else
        list->head = found->next;
    if(found->next != NULL)
        found->next->prev = found->prev;
    free(found);
    add_count(&list->count, -1);
    return 1;
}

int ps2_func_204160(ps2_object_player_t *self, int16_t id, float amount, uint32_t mode) {
    float value;
    (void)mode;
    if(self == NULL)
        return object_error("invalid func_204160 player");
    if(id < 0 || (size_t)id >= self->resource_count)
        return 0;
    if(self->resources == NULL)
        return object_error("invalid func_204160 resource storage");
    self->resources[id] += amount;
    if(self->resource_f00 == 0 || id >= 4)
        return 1;
    /* Preserve the ELF's <= branches, including unordered comparisons. */
    if(!(amount <= 0.0f) && !(self->resource_f5C[id] <= 0.0f)) {
        float change = amount * self->resource_f5C[id];
        self->resource_f4C[id] += change;
    }
    value = self->resources[id];
    if(!(self->resource_f4C[id] <= value))
        self->resource_f4C[id] = value < 0.0f ? 0.0f : value;
    return 1;
}

int ps2_func_208260(ps2_object_player_t *self) {
    if(self == NULL)
        return object_error("invalid func_208260 player");
    if(self->number != 0 && self->f1B2E >= 50)
        return 0;
    add_count(&self->f1B2E, 1);
    return 1;
}

int ps2_func_2082A0(ps2_object_player_t *self) {
    if(self == NULL)
        return object_error("invalid func_2082A0 player");
    add_count(&self->f1B2E, -1);
    return 1;
}

/* The classes of 272A90, one bit each: what the player has of them goes to
 * resource 40 or to 37. */
#define CLASS(n) (UINT64_C(1) << (n))
#define CLASSES(from, to) ((CLASS(to) << 1) - CLASS(from))
static const uint64_t counted_40 = CLASS(0) | CLASS(6) | CLASSES(12, 13) | CLASSES(22, 24) |
    CLASS(26) | CLASS(28) | CLASSES(35, 36) | CLASSES(44, 47) | CLASSES(50, 51) | CLASSES(53, 57);
static const uint64_t counted_37 = CLASS(2) | CLASS(4) | CLASSES(19, 21);

int ps2_func_272A90(ps2_object_t *self, float amount) {
    uint64_t bit = 0;
    size_t resource;
    if(self == NULL || self->master == NULL)
        return object_error("invalid func_272A90 object master");
    if(self->master->unit_class >= 0 && self->master->unit_class < 64)
        bit = CLASS(self->master->unit_class);
    if(((counted_40 | counted_37) & bit) == 0)
        return 1;
    resource = (counted_40 & bit) != 0 ? 40 : 37;
    if(self->owner == NULL || self->owner->resources == NULL ||
       self->owner->resource_count <= resource)
        return object_error("invalid func_272A90 owner resource storage");
    self->owner->resources[resource] += amount;
    return 1;
}
#undef CLASSES
#undef CLASS

int ps2_func_264220(ps2_object_t *self) {
    int i;
    if(self == NULL || self->master == NULL)
        return object_error("invalid func_264220 object master");
    self->carried_resource = -1;
    self->carried_amount = 0.0f;
    for(i = 0; i < 3; ++i) {
        const ps2_object_storage_t *storage = &self->master->storage[i];
        if(storage->mode == 0 && storage->id != -1) {
            self->carried_resource = storage->id;
            self->carried_amount = storage->amount;
        }
    }
    return 1;
}

int ps2_func_264290(ps2_object_t *self) {
    int i;
    if(self == NULL)
        return object_error("invalid func_264290 object");
    for(i = 0; i < 3; ++i) {
        const ps2_object_storage_t *storage;
        ps2_object_player_t *owner;
        if(self->master == NULL)
            return object_error("invalid func_264290 object master");
        storage = &self->master->storage[i];
        if((storage->mode != 1 && storage->mode != 2) || storage->id < 0)
            continue;
        owner = self->owner;
        if(owner == NULL || owner->vtable == NULL || owner->vtable->add_resource == NULL)
            return object_error("func_264290 owner vt+0x7C not ported");
        if(owner->vtable->add_resource(owner, storage->id, storage->amount, 0) < 0)
            return -1;
    }
    return 1;
}

int ps2_func_2643C0(ps2_object_t *self) {
    if(self == NULL)
        return object_error("invalid func_2643C0 object");
    for(int i = 0; i < 3; ++i) {
        const ps2_object_storage_t *storage;
        ps2_object_player_t *owner;
        if(self->master == NULL)
            return object_error("invalid func_2643C0 object master");
        storage = &self->master->storage[i];
        if(storage->mode != 2 || storage->id < 0)
            continue;
        owner = self->owner;
        if(owner == NULL || owner->vtable == NULL || owner->vtable->add_resource == NULL)
            return object_error("func_2643C0 owner vt+0x7C not ported");
        if(owner->vtable->add_resource(owner, storage->id, -storage->amount, 0) < 0)
            return -1;
    }
    return 1;
}

int ps2_func_264330(ps2_object_t *self) {
    if(self == NULL)
        return object_error("invalid func_264330 object");
    for(int i = 0; i < 3; ++i) {
        const ps2_object_storage_t *storage;
        ps2_object_player_t *owner;
        if(self->master == NULL)
            return object_error("invalid func_264330 object master");
        storage = &self->master->storage[i];
        if(storage->mode != 2 || storage->id < 0)
            continue;
        owner = self->owner;
        if(owner == NULL || owner->vtable == NULL || owner->vtable->add_resource == NULL)
            return object_error("func_264330 owner vt+0x7C not ported");
        if(owner->vtable->add_resource(owner, storage->id, storage->amount, 0) < 0)
            return -1;
    }
    return 1;
}

static int master_change_vision(ps2_object_t *self, int reveal) {
    int (*method)(const ps2_object_t *, ps2_object_player_t *, int32_t, int32_t, int32_t);
    if(self->tile == NULL)
        return 1;
    method = self->vtable == NULL ? NULL :
             reveal ? self->vtable->reveal : self->vtable->remove_vision;
    if(method == NULL)
        return object_error(reveal ? "func_267A80 vt+F4 not ported" :
                                     "func_267A80 vt+F8 not ported");
    return method(self, self->owner, 0, -1, 0) < 0 ? -1 : 1;
}

static int master_change_damage(ps2_object_t *self, const ps2_object_master_change_view_t *view) {
    if(self->state != 2)
        return 1;
    if(self->vtable == NULL || self->vtable->update_damage == NULL)
        return object_error("func_267A80 vt+34 not ported");
    return self->vtable->update_damage(self, view != NULL ? view->damage : NULL) < 0 ? -1 : 1;
}

static int master_change_counts(ps2_object_t *self, int32_t amount) {
    if(self->master == NULL)
        return object_error("missing func_267A80 counted master");
    if(ps2_func_207AB0(self->owner, self->master->id, amount) < 0)
        return -1;
    if(self->master == NULL)
        return object_error("missing func_267A80 counted master");
    return ps2_func_207C30(self->owner, self->master->id, amount) < 0 ? -1 : 1;
}

int ps2_func_267A80(ps2_object_t *self, const ps2_object_master_t *master,
                    const ps2_object_master_change_view_t *view) {
    float hitpoints;
    if(self == NULL)
        return object_error("invalid func_267A80 object");
    if(self->state >= 3)
        return 1;
    if(ps2_func_2643C0(self) < 0)
        return -1;
    if(master == NULL || self->master == NULL)
        return object_error("missing func_267A80 new/current master");
    volatile float scaled = (float)master->hitpoints * self->hitpoints;
    self->hitpoints = (float)self->master->hitpoints;
    hitpoints = scaled / self->hitpoints;
    if(master_change_damage(self, view) < 0 || master_change_vision(self, 0) < 0 ||
       master_change_counts(self, -1) < 0 ||
       ps2_func_1EDF20(view != NULL ? view->obstructions : NULL, self) < 0)
        return -1;
    self->master = master;
    if(master_change_counts(self, 1) < 0 || master_change_vision(self, 1) < 0 ||
       ps2_func_1EDA80(view != NULL ? view->obstructions : NULL, self) < 0)
        return -1;
    if(self->vtable == NULL || self->vtable->set_graphic == NULL)
        return object_error("func_267A80 vt+4C not ported");
    if(self->vtable->set_graphic(self, view != NULL ? view->graphics : NULL,
                                 master->standing_graphic) < 0)
        return -1;
    self->hitpoints = hitpoints;
    if(master_change_damage(self, view) < 0)
        return -1;
    return ps2_func_264330(self);
}

int ps2_func_1DCAA0(ps2_object_t *self, const ps2_object_master_t *master,
                    const ps2_object_master_change_view_t *view) {
    if(ps2_func_267A80(self, master, view) < 0)
        return -1;
    self->f70 = self->f74 = self->f78 = 0.0f;
    self->f84 = self->f80 = 0.0f;
    if(self->vtable == NULL || self->vtable->refresh_heading == NULL)
        return object_error("func_1DCAA0 vt+2E8 not ported");
    return self->vtable->refresh_heading(self, view != NULL ? view->sprites : NULL) < 0 ? -1 : 1;
}

static int master_upgrade_graphic(ps2_object_t *self, const ps2_graphic_t *graphic,
                                  const ps2_object_master_change_view_t *view) {
    if(graphic == NULL)
        return 1;
    if(self->vtable == NULL || self->vtable->set_graphic == NULL)
        return object_error("master upgrade vt+4C not ported");
    return self->vtable->set_graphic(self, view != NULL ? view->graphics : NULL,
                                     graphic) < 0 ? -1 : 1;
}

int ps2_func_267C20(ps2_object_t *self, const ps2_object_master_t *master,
                    const ps2_object_master_change_view_t *view) {
    const ps2_object_master_t *old;
    const ps2_graphic_t *graphic = NULL;
    float hitpoints;
    int result;
    if(self == NULL || master == NULL || self->master == NULL)
        return object_error("invalid func_267C20 object/new/current master");
    if(self->tile != NULL && self->state == 2) {
        if(self->vtable == NULL || self->vtable->remove_vision == NULL ||
           self->vtable->reveal == NULL)
            return object_error("func_267C20 vt+F8/F4 not ported");
        if(self->vtable->remove_vision(self, self->owner, 0, -1, 0) < 0 ||
           self->vtable->reveal(self, self->owner, 0, ps2_func_123350(master->los), 0) < 0)
            return -1;
    }
    if(self->master->hitpoints == 0)
        hitpoints = self->hitpoints;
    else
        hitpoints = (float)((int32_t)master->hitpoints *
                            (int32_t)(int16_t)ps2_func_123350(self->hitpoints) /
                            (int32_t)self->master->hitpoints);
    self->hitpoints = (float)self->master->hitpoints;
    if(master_change_damage(self, view) < 0)
        return -1;
    if(self->graphic == self->master->standing_graphic)
        graphic = master->standing_graphic;
    else if(self->graphic == self->master->dying_graphic)
        graphic = master->dying_graphic;
    self->hitpoints = hitpoints;
    if(master_upgrade_graphic(self, graphic, view) < 0)
        return -1;
    old = self->master;
    self->master = master;
    result = master_change_damage(self, view);
    self->master = old;
    return result;
}

int ps2_func_1DF2C0(ps2_object_t *self, const ps2_object_master_t *master,
                    const ps2_object_master_change_view_t *view) {
    const ps2_graphic_t *graphic = NULL;
    if(self == NULL || master == NULL || self->master == NULL)
        return object_error("invalid func_1DF2C0 object/new/current master");
    if(self->graphic == self->master->walking_graphic)
        graphic = master->walking_graphic;
    else if(self->graphic == self->master->secondary_walking_graphic)
        graphic = master->secondary_walking_graphic;
    if(master_upgrade_graphic(self, graphic, view) < 0)
        return -1;
    return ps2_func_267C20(self, master, view);
}

int ps2_func_139DE0(ps2_object_t *self, const ps2_object_master_t *master,
                    const ps2_action_queue_view_t *view) {
    if(ps2_func_1DCAA0(self, master, view != NULL ? view->master_change : NULL) < 0)
        return -1;
    return ps2_func_138D10(self->fCC, view);
}

int ps2_func_268F40(ps2_object_t *self, int16_t id, float amount) {
    if(self == NULL)
        return object_error("invalid func_268F40 object");
    self->carried_resource = id;
    self->carried_amount = amount;
    return 1;
}

static int object_building_storage(ps2_object_t *self, int remove) {
    if(self == NULL)
        return object_error("invalid original building storage object");
    for(int i = 0; i < 3; ++i) {
        const ps2_object_storage_t *storage;
        ps2_object_player_t *owner;
        if(self->master == NULL)
            return object_error("missing original building storage master");
        storage = &self->master->storage[i];
        if(storage->mode < 4 || storage->id < 0)
            continue;
        owner = self->owner;
        if(owner == NULL || owner->vtable == NULL || owner->vtable->add_resource == NULL)
            return object_error("missing original building storage owner vt+7C");
        if(owner->vtable->add_resource(owner, storage->id,
                                       remove ? -storage->amount : storage->amount, 0) < 0)
            return -1;
    }
    return 1;
}

int ps2_func_26C2D0(ps2_object_t *self) {
    return object_building_storage(self, 0);
}

int ps2_func_26C1F0(ps2_object_t *self) {
    ps2_object_player_t *owner;
    if(object_building_storage(self, 1) < 0)
        return -1;
    if(self->carried_resource != 4)
        return 1;
    owner = self->owner;
    if(owner == NULL || owner->vtable == NULL || owner->vtable->add_resource == NULL)
        return object_error("missing func_26C1F0 carried-resource owner vt+7C");
    if(owner->vtable->add_resource(owner, self->carried_resource, -self->carried_amount, 0) < 0)
        return -1;
    if(self->vtable == NULL || self->vtable->set_resource == NULL)
        return object_error("missing func_26C1F0 object vt+90");
    return self->vtable->set_resource(self, -1, 0.0f) < 0 ? -1 : 1;
}

int ps2_func_26C360(ps2_object_t *self, const ps2_action_queue_view_t *view) {
    if(self == NULL)
        return object_error("invalid func_26C360 object");
    if(self->state == 2) {
        if(self->vtable == NULL || self->vtable->remove_storage == NULL)
            return object_error("missing func_26C360 object vt+384");
        if(self->vtable->remove_storage(self) < 0)
            return -1;
    }
    if(ps2_func_139E10(self, view) < 0)
        return -1;
    if(self->owner == NULL)
        return object_error("missing func_26C360 current footprint owner");
    if(ps2_func_1ECD00(self->owner->footprints, self) < 0)
        return -1;
    return ps2_func_26AD60(self, 0x8000);
}

int ps2_func_268500(const ps2_object_t *self) {
    if(self == NULL)
        return object_error("invalid func_268500 object");
    return self->f1C == NULL && self->f20 != NULL;
}

int ps2_func_268530(const ps2_object_t *self) {
    int enabled = ps2_func_268500(self);
    if(enabled <= 0)
        return enabled;
    int32_t count = 0;
    for(const ps2_object_t *child = self->f20; child != NULL; child = child->f20)
        count = count == INT32_MAX ? INT32_MIN : count + 1;
    return count;
}

ps2_object_t *ps2_func_268590(const ps2_object_t *self, int32_t index) {
    if(self == NULL) {
        object_error("invalid func_268590 object");
        return NULL;
    }
    ps2_object_t *child = self->f20;
    for(uint32_t current = 0; child != NULL && current != (uint32_t)index; ++current)
        child = child->f20;
    return child;
}

int ps2_func_268980(ps2_object_t *self, ps2_object_t *child) {
    ps2_object_t *tail;
    if(self == NULL || child == NULL)
        return object_error("invalid func_268980 parent/child");
    for(tail = self; tail->f20 != NULL; tail = tail->f20)
        ;
    tail->f20 = child;
    child->f1C = self;
    memcpy(&child->x, &self->x, sizeof(child->x));
    memcpy(&child->y, &self->y, sizeof(child->y));
    return 1;
}

int ps2_func_2689C0(ps2_object_t *self, ps2_object_t *child) {
    ps2_object_t *previous;
    if(child == NULL)
        return 1;
    if(self == NULL)
        return object_error("invalid func_2689C0 parent");
    for(previous = self; previous->f20 != NULL; previous = previous->f20) {
        if(previous->f20 != child)
            continue;
        previous->f20 = child->f20;
        child->f1C = NULL;
        child->f20 = NULL;
        break;
    }
    return 1;
}

int ps2_func_268940(ps2_object_t *self) {
    ps2_object_t *parent;
    if(self == NULL)
        return object_error("invalid func_268940 object");
    parent = self->f1C;
    if(parent == NULL)
        return 1;
    if(parent->vtable == NULL || parent->vtable->remove_attachment == NULL)
        return object_error("func_268940 parent vt+0xF0 not ported");
    return parent->vtable->remove_attachment(parent, self) < 0 ? -1 : 1;
}

int ps2_func_276080(ps2_object_t *self) {
    ps2_object_t *parent;
    if(self == NULL)
        return object_error("invalid func_276080 object");
    parent = self->f1C;
    if(parent == NULL)
        return 1;
    if(parent->vtable == NULL || parent->vtable->remove_attachment == NULL)
        return object_error("func_276080 parent vt+0xF0 not ported");
    if(parent->vtable->remove_attachment(parent, self) < 0)
        return -1;
    if(self->f1C != parent) {
        if(parent->master == NULL)
            return object_error("func_276080 missing original parent master");
        if(parent->master->type == 80) {
            if(parent->vtable == NULL || parent->vtable->remove_vision == NULL)
                return object_error("func_276080 parent vt+0xF8 not ported");
            if(parent->vtable->remove_vision(parent, self->owner, 0, 5, 0) < 0)
                return -1;
        }
    }
    if(self->f1C != parent)
        self->f118 = 0;
    return 1;
}

int ps2_func_2685C0(ps2_object_t *self) {
    int enabled = ps2_func_268500(self);
    if(enabled <= 0)
        return enabled < 0 ? -1 : 1;
    while(self->f20 != NULL) {
        ps2_object_t *child = self->f20;
        if(child->vtable == NULL || child->vtable->detach == NULL)
            return object_error("func_2685C0 child vt+0xE8 not ported");
        if(child->vtable->detach(child) < 0)
            return -1;
    }
    return 1;
}

int ps2_func_206010(ps2_object_selection_t *self, int32_t index) {
    ps2_object_t *object;
    int32_t slot = object_signed_half((uint32_t)index);
    if(self == NULL || slot < 0 || slot >= PS2_OBJECT_SELECTION_CAPACITY)
        return object_error("invalid func_206010 selection/index");
    object = self->items[slot];
    if(object == NULL)
        return 1;
    if(self->cache == NULL || self->count < 0 || self->count > PS2_OBJECT_SELECTION_CAPACITY)
        return object_error("invalid func_206010 selection cache/count");
    *self->cache = 0;
    object->f36 = 0;
    self->items[slot] = NULL;
    --self->count;
    while(slot < self->count) {
        self->items[slot] = self->items[slot + 1];
        ++slot;
    }
    self->items[slot] = NULL;
    if(self->primary == object) {
        self->primary = NULL;
        for(slot = object_signed_half((uint32_t)index); slot >= 0; --slot) {
            if(self->items[slot] != NULL) {
                self->primary = self->items[slot];
                break;
            }
        }
    }
    return 1;
}

int ps2_func_205F70(ps2_object_selection_t *self, ps2_object_t *object) {
    int32_t seen = 0;
    if(self == NULL)
        return object_error("invalid func_205F70 selection");
    for(int32_t slot = 0; slot < PS2_OBJECT_SELECTION_CAPACITY && seen < self->count; ++slot) {
        if(self->items[slot] == NULL)
            continue;
        if(self->items[slot] == object)
            return ps2_func_206010(self, slot);
        ++seen;
    }
    return 1;
}

int ps2_func_317410(ps2_object_reference_list_t *self, ps2_object_reference_node_t *node) {
    ps2_object_reference_node_t **link;
    if(self == NULL)
        return object_error("invalid func_317410 reference list");
    for(link = &self->head; *link != NULL; link = &(*link)->next) {
        if(*link != node)
            continue;
        *link = node->next;
        free(node);
        self->count = self->count == INT32_MIN ? INT32_MAX : self->count - 1;
        break;
    }
    return 1;
}

int ps2_func_316010(ps2_object_reference_list_t *self, ps2_object_t *object) {
    ps2_object_reference_node_t *node;
    if(self == NULL)
        return object_error("invalid func_316010 reference list");
    node = self->head;
    while(node != NULL) {
        ps2_object_reference_node_t *next = node->next;
        if((node->first == object || node->second == object) &&
           ps2_func_317410(self, node) < 0)
            return -1;
        node = next;
    }
    return 1;
}

static int object_index_remove(ps2_object_index_t *self, int32_t id, int32_t category,
                                int32_t *removed) {
    ps2_object_index_record_t *records;
    int32_t count;
    if(self == NULL)
        return object_error("invalid func_328300 object index");
    *removed = -1;
    if(self->enabled == 0)
        return 1;
    if(category < 0 || (size_t)category >= self->category_count || self->counts == NULL)
        return object_error("invalid func_328300 category/count storage");
    count = self->counts[category];
    if(count == 0) {
        *removed = 0;
        return 1;
    }
    if(count < 0 || self->records == NULL || self->capacities == NULL ||
       (size_t)count > self->capacities[category] || self->records[category] == NULL)
        return object_error("invalid func_328300 category backing/count");
    records = self->records[category];
    for(int32_t i = 0; i < count; ++i) {
        if(records[i].id != id)
            continue;
        if(i < count - 1)
            memcpy(&records[i], &records[count - 1], sizeof(*records));
        self->counts[category] = self->counts[category] == INT32_MIN ?
            INT32_MAX : self->counts[category] - 1;
        *removed = i;
        return 1;
    }
    return 1;
}

int32_t ps2_func_328300(ps2_object_index_t *self, int32_t id, int32_t category) {
    int32_t removed;
    return object_index_remove(self, id, category, &removed) < 0 ? -1 : removed;
}

int ps2_func_328230(ps2_object_index_t *self, const ps2_object_registry_t *registry,
                    int32_t id, int32_t category) {
    const ps2_object_t *object;
    ps2_object_index_record_t *record;
    int32_t count;
    uint32_t x, y;
    if(self == NULL)
        return object_error("invalid func_328230 object index");
    if(self->enabled == 0)
        return 1;
    if(!valid_registry(registry) || id < 0 || id >= registry->capacity)
        return object_error("invalid func_328230 global object id table");
    object = registry->objects[id];
    if(object == NULL)
        return 1;
    if(category < 0 || (size_t)category >= self->category_count ||
       self->counts == NULL || self->records == NULL || self->capacities == NULL)
        return object_error("invalid func_328230 category storage");
    count = self->counts[category];
    if(count < 0 || count == INT32_MAX || (size_t)count >= self->capacities[category] ||
       self->records[category] == NULL)
        return object_error("func_328230 category backing full/invalid");
    record = &self->records[category][count];
    x = (uint32_t)ps2_func_123350(object->x);
    y = (uint32_t)ps2_func_123350(object->y);
    record->id = id;
    record->data = ((x & UINT32_C(0xFF)) << 16) | ((y & UINT32_C(0xFF)) << 24);
    self->counts[category] = self->counts[category] == INT32_MAX ?
        INT32_MIN : self->counts[category] + 1;
    return 1;
}

ps2_object_index_record_t *ps2_func_3283C0(ps2_object_index_t *self, int32_t x, int32_t y,
                                           int32_t category, const int32_t *exclude,
                                           int32_t exclude_count) {
    ps2_object_index_record_t *records, *best_record = NULL;
    int32_t best = 9999, count;
    if(self == NULL || category < 0 || self->enabled == 0 || category >= self->enabled ||
       (size_t)category >= self->category_count || self->counts == NULL ||
       self->records == NULL)
        return NULL;
    count = self->counts[category];
    records = self->records[category];
    if(count == 0 || records == NULL)
        return NULL;
    for(int32_t i = 0; i < count; ++i) {
        int32_t rx = (int32_t)((records[i].data >> 16) & 0xFF);
        int32_t ry = (int32_t)((records[i].data >> 24) & 0xFF);
        int32_t dx = x < rx ? rx - x : x - rx;
        int32_t dy = y < ry ? ry - y : y - ry;
        int32_t distance, excluded = 0;
        if(dy < dx)
            distance = ps2_func_123350(0.61f + 1.4f * (float)dy) + (dx - dy);
        else
            distance = ps2_func_123350(0.61f + 1.4f * (float)dx) + (dy - dx);
        if(distance >= best)
            continue;
        if(exclude_count != 0 && exclude != NULL)
            for(int32_t k = 0; k < exclude_count; ++k)
                if(records[i].id == exclude[k]) {
                    excluded = 1;
                    break;
                }
        if(!excluded) {
            best = distance;
            best_record = &records[i];
        }
    }
    if(best >= 0x100)
        best = 0xFF;
    if(best_record != NULL)
        best_record->data = (best_record->data & ~UINT32_C(0xFF)) | (uint32_t)best;
    return best_record;
}

static int object_visibility_cell(const ps2_object_t *self, float x, float y,
                                   uint32_t **cell) {
    const ps2_object_registry_t *world;
    const ps2_scn_map_t *map;
    int32_t tx, ty;
    if(self == NULL || self->owner == NULL || self->owner->registry == NULL)
        return object_error("missing original visibility owner/world");
    world = self->owner->registry;
    map = world->map;
    if(map == NULL || map->width < 1 || map->width > 200 ||
       map->height < 1 || map->height > 200 || world->visibility_tiles == NULL)
        return object_error("missing original shared visibility plane");
    ty = ps2_func_123350(y);
    tx = ps2_func_123350(x);
    if(tx < 0 || tx >= map->width || ty < 0 || ty >= map->height)
        return object_error("original visibility cell outside native map");
    *cell = &world->visibility_tiles[(size_t)ty * (size_t)map->width + (size_t)tx];
    return 1;
}

static int object_world_player(const ps2_object_t *self, size_t index,
                                 ps2_object_player_t **player) {
    const ps2_object_registry_t *world;
    if(self->owner == NULL || self->owner->registry == NULL)
        return object_error("missing original visibility current owner/world");
    world = self->owner->registry;
    if(world->players == NULL || index >= world->player_count)
        return object_error("original visibility player outside native world");
    *player = world->players[index];
    return 1;
}

static int object_create_ghost(ps2_object_t *self, ps2_object_player_t *player, size_t index) {
    const ps2_object_master_t *master;
    ps2_object_t *created;
    if(player == NULL || player->master == NULL || player->master_count <= 243 ||
       player->master[243] == NULL)
        return object_error("missing original visibility ghost master243");
    master = player->master[243];
    if(master->create_ghost == NULL)
        return object_error("original ghost master vt+74 not ported");
    if(object_world_player(self, index, &player) < 0)
        return -1;
    return master->create_ghost(master, player, self, self->x, self->y, self->z, &created);
}

int ps2_func_267EB0(ps2_object_t *self) {
    uint32_t *cell, low, high;
    if(self == NULL)
        return object_error("invalid func_267EB0 object");
    if(self->id < 0 || self->owner == NULL || self->master == NULL)
        return 1;
    if(self->owner->registry == NULL)
        return object_error("missing func_267EB0 world mode");
    if((self->owner->registry->mode != 0 && self->owner->registry->mode != 3) ||
       (self->master->f90 == 0 && self->master->f03 == 0))
        return 1;
    if(object_visibility_cell(self, self->x, self->y, &cell) < 0)
        return -1;
    low = *cell & 0xFFFFu;
    high = *cell >> 16;
    for(size_t index = 0; high != 0; ++index, high >>= 1, low >>= 1) {
        ps2_object_player_t *player;
        if((high & 1u) == 0)
            continue;
        if(object_world_player(self, index, &player) < 0)
            return -1;
        if(self->master == NULL)
            return object_error("missing func_267EB0 current master");
        if(self->master->f03 != 0) {
            int32_t removed;
            if(player == NULL)
                return object_error("missing func_267EB0 indexed player");
            if(object_index_remove(player->object_index, self->id, self->master->f91, &removed) < 0)
                return -1;
        }
        if(self->master == NULL)
            return object_error("missing func_267EB0 post-index master");
        if(self->master->f90 == 1 && index > 0 && (low & 1u) == 0) {
            if(player == NULL)
                return object_error("missing func_267EB0 ghost player");
            if(!ps2_func_1EBA00(&player->flag4_objects) &&
               object_create_ghost(self, player, index) < 0)
                return -1;
        }
    }
    if(self->master == NULL)
        return object_error("missing func_267EB0 final master");
    if(self->master->f90 == 2) {
        if(self->owner == NULL)
            return object_error("missing func_267EB0 footprint owner");
        if(ps2_func_1ECD00(self->owner->footprints, self) < 0)
            return -1;
    }
    return 1;
}

int ps2_func_1ECE10(ps2_object_footprint_list_t *list) {
    ps2_object_t *gone = NULL;
    if(list == NULL || list->owner == NULL || list->owner->registry == NULL ||
       list->count < 0 || list->count > PS2_OBJECT_FOOTPRINT_CAPACITY)
        return object_error("invalid func_1ECE10 list");
    for(int16_t i = 0; i < list->count; ++i) {
        const uint32_t now = *list->cells[i], before = list->cell_words[i];
        ps2_object_t *object = list->objects[i];
        uint32_t lost;
        if(now == before)
            continue;
        list->cell_words[i] = now;
        if(object == NULL || ps2_func_332E60(list->owner->registry, list->ids[i]) != object) {
            gone = object;
            continue;
        }
        lost = (before & ~now & 0xFFFFu) >> 1;
        for(size_t index = 1; lost != 0; ++index, lost >>= 1) {
            ps2_object_player_t *player;
            if((lost & 1u) == 0 || (int32_t)index == list->owner->number)
                continue;
            if(object_world_player(object, index, &player) < 0)
                return -1;
            if(player == NULL)
                return object_error("missing func_1ECE10 player");
            if(!ps2_func_1EBA00(&player->flag4_objects) &&
               object_create_ghost(object, player, index) < 0)
                return -1;
        }
    }
    return gone != NULL && ps2_func_1ECD00(list, gone) < 0 ? -1 : 1;
}

int ps2_func_268070(ps2_object_t *self) {
    uint32_t *cell, low, high;
    if(self == NULL)
        return object_error("invalid func_268070 object");
    if(self->id < 0 || self->owner == NULL || self->master == NULL || self->master->f90 != 2)
        return 1;
    if(object_visibility_cell(self, self->x, self->y, &cell) < 0)
        return -1;
    low = (*cell & 0xFFFFu) >> 1;
    high = *cell >> 17;
    for(size_t index = 1; high != 0; ++index, high >>= 1, low >>= 1) {
        ps2_object_player_t *player;
        if(object_world_player(self, index, &player) < 0)
            return -1;
        if((high & 1u) != 0 && (low & 1u) == 0) {
            if(player == NULL)
                return object_error("missing func_268070 ghost player");
            if(!ps2_func_1EBA00(&player->flag4_objects) &&
               object_create_ghost(self, player, index) < 0)
                return -1;
        }
    }
    if(object_visibility_cell(self, self->x, self->y, &cell) < 0)
        return -1;
    return ps2_func_1ECBF0(self->owner->footprints, self, cell) < 0 ? -1 : 1;
}

int ps2_func_268200(ps2_object_t *self, int32_t state) {
    uint8_t requested = (uint8_t)state;
    if(self == NULL)
        return object_error("invalid func_268200 object");
    if(requested == self->state || (requested < self->state && requested != 0))
        return 1;
    if(requested >= 3 && self->state < 3) {
        if(ps2_func_2643C0(self) < 0)
            return -1;
        if(self->master == NULL)
            return object_error("missing func_268200 current master");
        if(self->master->f90 == 2) {
            if(self->vtable == NULL || self->vtable->cache_footprint == NULL)
                return object_error("func_268200 vt+78 not ported");
            if(self->vtable->cache_footprint(self) < 0)
                return -1;
        }
    }
    if(self->state < 4 && requested >= 7) {
        if(self->vtable == NULL || self->vtable->visibility_teardown == NULL)
            return object_error("func_268200 vt+74 not ported");
        if(self->vtable->visibility_teardown(self) < 0)
            return -1;
    }
    if((requested >= 3 || requested == 0) && self->state == 2 && self->tile != NULL) {
        if(self->vtable == NULL || self->vtable->remove_vision == NULL)
            return object_error("func_268200 vt+F8 not ported");
        if(self->vtable->remove_vision(self, self->owner, 0, -1, 0) < 0)
            return -1;
        if(self->master == NULL)
            return object_error("missing func_268200 post-vision master");
        if(!(self->master->los <= 0.0f)) {
            if(self->vtable == NULL || self->vtable->reveal == NULL)
                return object_error("func_268200 vt+F4 not ported");
            if(self->vtable->reveal(self, self->owner, 1, -1, 0) < 0)
                return -1;
        }
    }
    if(self->state < 7 && requested == 7 && self->tile != NULL) {
        if(self->master == NULL)
            return object_error("missing func_268200 final vision master");
        if(!(self->master->los <= 0.0f)) {
            if(self->vtable == NULL || self->vtable->remove_vision == NULL)
                return object_error("func_268200 final vt+F8 not ported");
            if(self->vtable->remove_vision(self, self->owner, 1, -1, 0) < 0)
                return -1;
        }
    }
    self->state = requested;
    if((self->flags & 1u) != 0 && self->state != 2)
        return ps2_func_26A540(self, 0);
    return 1;
}

int ps2_func_267DD0(ps2_object_t *self) {
    if(self == NULL)
        return object_error("invalid func_267DD0 object");
    if(self->state >= 7)
        return 1;
    if(self->f1C != NULL) {
        if(self->vtable == NULL || self->vtable->detach == NULL)
            return object_error("func_267DD0 vt+E8 not ported");
        if(self->vtable->detach(self) < 0)
            return -1;
    }
    if((self->f36 & 1u) != 0) {
        if(self->owner == NULL)
            return object_error("missing func_267DD0 selection owner");
        if(ps2_func_205F70(self->owner->selection, self) < 0)
            return -1;
    }
    self->hitpoints = 0.0f;
    if(ps2_func_26A540(self, 0) < 0)
        return -1;
    if(self->vtable == NULL || self->vtable->set_state == NULL)
        return object_error("func_267DD0 vt+70 not ported");
    return self->vtable->set_state(self, 7) < 0 ? -1 : 1;
}

int ps2_func_267E60(ps2_object_t *self) {
    if(self == NULL)
        return object_error("invalid func_267E60 object");
    if((self->f36 & 1u) != 0) {
        if(self->owner == NULL)
            return object_error("missing func_267E60 selection owner");
        if(ps2_func_205F70(self->owner->selection, self) < 0)
            return -1;
    }
    if(ps2_func_26A540(self, 0) < 0)
        return -1;
    self->hitpoints = 0.0f;
    return 1;
}

int ps2_func_2796E0(ps2_object_t *self) {
    if(self == NULL || self->master == NULL)
        return object_error("invalid func_2796E0 object/master");
    if(self->master->unit_class == 0x2A)
        return 1;
    if(self->master->unit_class == 0x3A && !(self->carried_amount <= 0.0f))
        return 1;
    return ps2_func_267E60(self);
}

int ps2_func_2742C0(ps2_object_t *self) {
    int16_t unit_class;
    if(self == NULL || self->master == NULL)
        return object_error("invalid func_2742C0 object/master");
    unit_class = self->master->unit_class;
    if(unit_class == 0x3A || unit_class == 1 || unit_class == 0x2A)
        return 1;
    if(ps2_func_26AD30(self, 0x200, 1) < 0)
        return -1;
    if(self->vtable == NULL || self->vtable->state3 == NULL)
        return object_error("func_2742C0 vt+80 not ported");
    return self->vtable->state3(self) < 0 ? -1 : 1;
}

int ps2_func_26E750(ps2_object_t *self) {
    float fraction;
    int32_t i;
    if(self == NULL || self->master == NULL)
        return object_error("invalid func_26E750 object/master");
    if(ps2_func_26A540(self, 0) < 0)
        return -1;
    if((self->f36 & 1u) != 0) {
        if(self->owner == NULL)
            return object_error("missing func_26E750 selection owner");
        if(ps2_func_205F70(self->owner->selection, self) < 0)
            return -1;
    }
    if(self->state < 2 && !(self->hitpoints < 1.0f)) {
        float build_time = (float)self->master->build_time;
        volatile float remaining = build_time - self->construction;
        fraction = remaining / build_time;
    } else {
        fraction = 0.0f;
    }
    if(!(fraction <= 1.0f))
        fraction = 1.0f;
    if(ps2_func_26AD20(self, 0x800) != 0 && !(self->hitpoints <= 0.0f))
        fraction = 1.0f;
    if(!(fraction <= 0.0f)) {
        for(i = 0; i < 3; ++i) {
            const ps2_object_cost_t *cost = &self->master->costs[i];
            if(cost->id < 0 || cost->mode == 0)
                continue;
            if(self->owner == NULL || self->owner->vtable == NULL ||
               self->owner->vtable->add_resource == NULL)
                return object_error("func_26E750 owner vt+7C not ported");
            volatile float amount = (float)cost->amount * fraction;
            if(self->owner->vtable->add_resource(self->owner, cost->id, amount, 0) < 0)
                return -1;
        }
    }
    self->hitpoints = 0.0f;
    if(self->state < 2 && ps2_func_26AD20(self, 0x800) != 0) {
        if(self->vtable == NULL || self->vtable->state7 == NULL)
            return object_error("func_26E750 vt+7C not ported");
        if(self->vtable->state7(self) < 0)
            return -1;
    }
    if(self->owner == NULL || self->owner->vtable == NULL ||
       self->owner->vtable->notify_location == NULL)
        return object_error("func_26E750 owner vt+158 not ported");
    return self->owner->vtable->notify_location(self->owner, 6, -1, 0, self->f178, -1,
                                                self->x, self->y) < 0 ? -1 : 1;
}

int ps2_func_26E710(ps2_object_t *self) {
    if(ps2_func_26AD30(self, 0x200, 1) < 0)
        return -1;
    return ps2_func_26E750(self);
}

int ps2_func_2E1870(ps2_object_player_t *self, int32_t event, int32_t a2, int32_t a3,
                    int32_t value, int32_t t1, float x, float y) {
    (void)event; (void)a2; (void)a3; (void)value; (void)t1; (void)x; (void)y;
    if(self == NULL)
        return object_error("invalid func_2E1870 player");
    if(self->ai_exploration == NULL)
        return 1;
    return object_error("func_2E1870 AI 284410/299EF0 not ported");
}

int ps2_func_13AB90(ps2_object_t *self, ps2_object_player_t *owner,
                    const ps2_object_owner_change_view_t *view) {
    if(self == NULL || view == NULL)
        return object_error("invalid func_13AB90 object/view");
    if(self->vtable == NULL || self->vtable->prepare_owner_change == NULL)
        return object_error("func_13AB90 vt+B8 not ported");
    if(self->vtable->prepare_owner_change(self, owner, view) < 0)
        return -1;
    if(ps2_func_267530(self, owner, view->graphics) < 0)
        return -1;
    if(self->vtable == NULL || self->vtable->queue_action == NULL)
        return object_error("func_13AB90 vt+310 not ported");
    return self->vtable->queue_action(self, NULL, view->queue);
}

int ps2_func_2E01E0(const ps2_object_player_t *self, int16_t id, float quantity,
                    uint16_t *failure, uint32_t skip_population,
                    uint32_t pending_commands, uint32_t pending_resources) {
    const ps2_object_master_t *master;
    int index;
    if(failure != NULL)
        *failure = UINT16_MAX;
    if(self == NULL || self->master == NULL || id < 0 ||
       (size_t)id >= self->master_count)
        return object_error("invalid func_2E01E0 player/master id");
    master = self->master[id];
    if(master == NULL || master->type < GENIE_UNIT_CREATABLE)
        return 0;
    if(master->type == GENIE_UNIT_BUILDING && master->f1A0 != -1) {
        if(master->f1A0 < 0 || (size_t)master->f1A0 >= self->master_count)
            return object_error("func_2E01E0 alternate master outside native bank");
        if(self->master[master->f1A0] != NULL)
            master = self->master[master->f1A0];
    }
    for(index = 0; index < 3; ++index) {
        const ps2_object_cost_t *cost = &master->costs[index];
        if(cost->id < 0)
            continue;
        if(cost->id == 4) {
            if(skip_population == 0) {
                float population, limit, houses, available;
                volatile float requested;
                if(self->resources == NULL || self->resource_count <= 80)
                    return object_error("func_2E01E0 missing native population resources");
                population = self->resources[11];
                limit = self->resources[32];
                if(limit <= population) {
                    if(failure != NULL)
                        *failure = 32;
                    return 0;
                }
                houses = population + self->resources[4];
                available = houses;
                if(limit < houses)
                    available = limit;
                requested = (float)cost->amount * quantity;
                requested = requested + population;
                requested = requested + self->resources[80];
                if(available < requested) {
                    if(failure != NULL)
                        *failure = houses < limit ? 4 : 32;
                    return 0;
                }
            }
        } else {
            volatile float available, required;
            if(self->resources == NULL || (size_t)cost->id >= self->resource_count)
                return object_error("func_2E01E0 cost resource outside native bank");
            available = self->resources[cost->id];
            if(cost->id < 4) {
                if(pending_commands != 0)
                    available = available - self->resource_f3C[cost->id];
                if(pending_resources != 0)
                    available = available - self->resource_f4C[cost->id];
            }
            required = (float)cost->amount * quantity;
            if(available < required) {
                if(failure != NULL)
                    *failure = (uint16_t)cost->id;
                return 0;
            }
        }
    }
    return 1;
}

int ps2_func_2E03F0(ps2_object_player_t *self, int16_t id, float quantity,
                    uint32_t skip_population) {
    const ps2_object_master_t *master;
    int index, result;
    result = ps2_func_2E01E0(self, id, quantity, NULL, skip_population, 0, 0);
    if(result <= 0)
        return result;
    master = self->master[id];
    for(index = 0; index < 3; ++index) {
        const ps2_object_cost_t *cost = &master->costs[index];
        volatile float amount;
        if(cost->id < 0 || cost->mode == 0)
            continue;
        if(self->resources == NULL || (size_t)cost->id >= self->resource_count)
            return object_error("func_2E03F0 payment resource outside native bank");
        amount = (float)cost->amount * quantity;
        self->resources[cost->id] = self->resources[cost->id] - amount;
    }
    return 1;
}

int ps2_func_2E04D0(ps2_object_player_t *self, int16_t id) {
    const ps2_object_master_t *master;
    int index;
    if(self == NULL || self->master == NULL || id < 0 || (size_t)id >= self->master_count)
        return object_error("invalid func_2E04D0 player/master id");
    master = self->master[id];
    if(master == NULL)
        return object_error("func_2E04D0 NULL master (original fault)");
    if(master->type < 0x46)
        return 1;
    for(index = 0; index < 3; ++index) {
        const ps2_object_cost_t *cost = &master->costs[index];
        if(cost->id < 0 || cost->mode == 0)
            continue;
        if(self->resources == NULL || (size_t)cost->id >= self->resource_count)
            return object_error("func_2E04D0 refund resource outside native bank");
        volatile float amount = (float)cost->amount;
        self->resources[cost->id] = self->resources[cost->id] + amount;
    }
    return 1;
}

int ps2_func_2E6C60(const ps2_object_player_t *self, int32_t id, float *out) {
    const ps2_object_master_t *master;
    int index;
    volatile float total = 0.0f;
    if(self == NULL || out == NULL || self->master == NULL || id < 0 ||
       (size_t)id >= self->master_count)
        return object_error("invalid func_2E6C60 player/master id");
    master = self->master[id];
    if(master != NULL) {
        for(index = 0; index < 3; ++index)
            if(master->storage[index].id == 4)
                total = total - master->storage[index].amount;
    }
    *out = total;
    return 1;
}

void ps2_func_26FF60(ps2_object_t *self) {
    if(self->f157 != 0)
        return;
    if(self->f150 != NULL) {
        free(self->f150);
        self->f150 = NULL;
    }
    self->f156 = 0;
}

int ps2_func_26FC20(ps2_object_t *self, int16_t tech, int32_t notification,
                    const ps2_action_queue_view_t *view) {
    ps2_action_state_t *action;
    if(self == NULL || view == NULL || view->actions == NULL)
        return object_error("missing func_26FC20 building/action pool");
    action = ps2_func_366B70(view->actions);
    if(action == NULL)
        return 0;
    if(ps2_func_363410(action, self, tech, notification, view) < 0)
        return -1;
    if(ps2_func_138D10(self->f12C, view) < 0)
        return -1;
    return ps2_func_139430(self->f12C, action, view) < 0 ? -1 : 1;
}

int ps2_func_270900(ps2_object_t *self, int16_t *id, int16_t *pct) {
    ps2_action_state_t *action;
    if(self == NULL || id == NULL || pct == NULL)
        return object_error("missing func_270900 building/outputs");
    *id = -1;
    *pct = 0;
    if(self->f14C == NULL)
        return object_error("missing func_270900 production list");
    action = ps2_func_139860(self->f14C);
    if(action != NULL && action->kind == 0x66)
        return ps2_func_347880(action, id, pct);
    if(self->f157 == 0)
        return 0;
    if(self->f150 == NULL)
        return object_error("missing func_270900 queued production");
    *id = self->f150[0].id;
    return 1;
}

int ps2_func_2794A0(ps2_object_t *self, int16_t *kind, int16_t *id, int16_t *pct) {
    ps2_action_state_t *action;
    if(self == NULL || kind == NULL || id == NULL || pct == NULL)
        return object_error("missing func_2794A0 object/outputs");
    *id = -1;
    *pct = 0;
    if(self->fCC == NULL)
        return object_error("missing func_2794A0 action list");
    action = ps2_func_139860(self->fCC);
    *kind = action != NULL ? action->kind : 0;
    if(*kind == 0x7B || *kind == 0x7C || *kind == 0x7D)
        return ps2_func_347810(action, pct);
    if(*kind == 0x67 || *kind == 0x66)
        return ps2_func_347880(action, id, pct);
    return 0;
}

int ps2_func_26EC90(ps2_object_t *self, int16_t *kind, int16_t *id, int16_t *pct,
                   uint8_t *flag, int32_t mode) {
    ps2_action_state_t *action;
    int result;
    (void)mode;
    if(self == NULL || kind == NULL || id == NULL || pct == NULL || self->f12C == NULL)
        return object_error("missing func_26EC90 building/research list/outputs");
    action = ps2_func_139860(self->f12C);
    if(action != NULL) {
        *id = -1;
        *pct = 0;
        *kind = action->kind;
        if(*kind == 0x67)
            return ps2_func_347880(action, id, pct);
    }
    if(self->owner == NULL)
        return object_error("missing func_26EC90 player");
    if(self->owner->resource_f00 != 0) {
        result = ps2_func_270900(self, id, pct);
        if(result < 0)
            return -1;
        if(result != 0) {
            *kind = 0x66;
            if(flag != NULL)
                *flag = 0;
            return 1;
        }
    }
    return ps2_func_2794A0(self, kind, id, pct);
}

int ps2_func_26FCC0(ps2_object_t *self, int16_t id, int32_t quantity,
                    const ps2_object_production_cancel_view_t *view) {
    ps2_object_production_t *next;
    uint16_t low = (uint16_t)quantity;
    int16_t count;
    float population;
    int result, merge;
    if(self == NULL || self->owner == NULL)
        return object_error("invalid func_26FCC0 building/owner");
    if(self->f158 >= 15) {
        if(view == NULL || view->game_notify == NULL)
            return object_error("func_26FCC0 full-queue game vt+44 not ported");
        if(view->game_notify(view->game, 0x84, self->owner->number, id) < 0)
            return -1;
        return 0;
    }
    memcpy(&count, &low, sizeof count);
    if((int)self->f158 + count > 15) {
        quantity = 15 - (int)self->f158;
        count = (int16_t)quantity;
    }
    for(;;) {
        result = ps2_func_2E03F0(self->owner, id, (float)quantity, 1);
        if(result < 0)
            return -1;
        if(result != 0)
            break;
        if(count < 2)
            return 0;
        quantity = (int32_t)count - 1;
        count = (int16_t)quantity;
    }
    if(ps2_func_2E6C60(self->owner, id, &population) < 0)
        return -1;
    if(self->owner->vtable == NULL || self->owner->vtable->add_resource == NULL)
        return object_error("func_26FCC0 owner vt+7C not ported");
    volatile float reserved = (float)quantity * population;
    if(self->owner->vtable->add_resource(self->owner, 0x50, reserved, 0) < 0)
        return -1;
    if(self->f157 > self->f156 || (self->f150 == NULL && self->f156 != 0))
        return object_error("func_26FCC0 invalid native production array");
    merge = self->f157 != 0 && self->f150[self->f157 - 1].id == id;
    if(!merge) {
        if(self->f157 == self->f156) {
            next = calloc((size_t)self->f156 + 15, sizeof *next);
            if(next == NULL)
                return object_error("func_26FCC0 could not grow native production array");
            if(self->f150 != NULL) {
                memcpy(next, self->f150, (size_t)self->f156 * sizeof *next);
                free(self->f150);
            }
            self->f150 = next;
            self->f156 = (uint8_t)(self->f156 + 15);
        }
        self->f150[self->f157].id = id;
        self->f150[self->f157].count = count;
        self->f157 = (uint8_t)(self->f157 + 1);
    } else {
        low = (uint16_t)((uint16_t)self->f150[self->f157 - 1].count +
                         (uint16_t)quantity);
        memcpy(&self->f150[self->f157 - 1].count, &low, sizeof low);
    }
    self->f158 = (uint8_t)(self->f158 + (uint8_t)quantity);
    self->f159 = (uint8_t)(self->f159 + 1);
    return 1;
}

int ps2_func_270530(ps2_object_t *self, const ps2_object_production_cancel_view_t *view) {
    int entry, repeat;
    if(self == NULL || view == NULL || self->owner == NULL)
        return object_error("invalid func_270530 building/view/owner");
    for(entry = 0; entry < self->f157; ++entry) {
        ps2_object_production_t queued;
        float storage;
        if(self->f150 == NULL)
            return object_error("func_270530 missing production queue");
        queued = self->f150[entry];
        for(repeat = 0; repeat < queued.count; ++repeat)
            if(ps2_func_2E04D0(self->owner, queued.id) < 0)
                return -1;
        if(ps2_func_2E6C60(self->owner, queued.id, &storage) < 0)
            return -1;
        if(self->owner->vtable == NULL || self->owner->vtable->add_resource == NULL)
            return object_error("func_270530 owner vt+7C not ported");
        volatile float negated = -storage;
        volatile float amount = (float)queued.count * negated;
        if(self->owner->vtable->add_resource(self->owner, 0x50, amount, 0) < 0)
            return -1;
    }
    if(self->f154 != -1) {
        if(view->game_notify == NULL)
            return object_error("func_270530 game vt+44 not ported");
        if(view->game_notify(view->game, 0x7D, self->owner->number, self->f154) < 0)
            return -1;
        self->f154 = -1;
    }
    self->f157 = 0;
    if(ps2_func_138D10(self->f14C, view->queue) < 0)
        return -1;
    self->f158 = 0;
    self->f159 = (uint8_t)(self->f159 + 1);
    ps2_func_26FF60(self);
    return 1;
}

int ps2_func_26FFB0(ps2_object_t *self, int16_t id, int32_t quantity,
                    const ps2_object_production_cancel_view_t *view) {
    int entry, count = (int16_t)quantity;
    float population;
    if(self == NULL || view == NULL || self->owner == NULL || count < 0 ||
       (self->f157 != 0 && self->f150 == NULL))
        return object_error("invalid func_26FFB0 building/view/queue");
    for(entry = (int)self->f157 - 1; entry >= 0 && self->f150[entry].id != id; --entry)
        ;
    if(entry < 0)
        return 0;
    if(count > self->f150[entry].count)
        count = self->f150[entry].count;
    for(int i = 0; i < count; ++i)
        if(ps2_func_2E04D0(self->owner, id) < 0)
            return -1;
    if(ps2_func_2E6C60(self->owner, id, &population) < 0)
        return -1;
    if(self->owner->vtable == NULL || self->owner->vtable->add_resource == NULL)
        return object_error("func_26FFB0 owner vt+7C not ported");
    volatile float reserved = (float)count * -population;
    if(self->owner->vtable->add_resource(self->owner, 0x50, reserved, 0) < 0)
        return -1;
    self->f150[entry].count = (int16_t)(self->f150[entry].count - count);
    self->f158 = (uint8_t)(self->f158 - count);
    self->f159 = (uint8_t)(self->f159 + 1);
    if(self->f150[entry].count < 1) {
        self->f157 = (uint8_t)(self->f157 - 1);
        for(int i = entry; i < self->f157; ++i)
            self->f150[i] = self->f150[i + 1];
        if(entry == 0) {
            if(self->f154 != -1) {
                if(view->game_notify == NULL)
                    return object_error("func_26FFB0 game vt+44 not ported");
                if(view->game_notify(view->game, 0x7D, self->owner->number, self->f154) < 0)
                    return -1;
                self->f154 = -1;
            }
            if(ps2_func_138D10(self->f14C, view->queue) < 0)
                return -1;
        }
    }
    ps2_func_26FF60(self);
    return count;
}

int ps2_func_2701D0(ps2_object_t *self, int32_t place,
                    const ps2_object_production_cancel_view_t *view) {
    int entry = 0, within = 0;
    float population;
    int16_t id;
    if(self == NULL || view == NULL || self->owner == NULL || place < 0 ||
       (self->f157 != 0 && self->f150 == NULL))
        return object_error("invalid func_2701D0 building/view/queue");
    if(self->f157 == 0)
        return 0;
    for(int i = 0; i != place; ++i)
        if(self->f150[entry].count <= ++within) {
            if(++entry >= (int)self->f157) {
                ps2_func_26FF60(self);
                return 0;
            }
            within = 0;
        }
    id = self->f150[entry].id;
    if(ps2_func_2E04D0(self->owner, id) < 0 ||
       ps2_func_2E6C60(self->owner, id, &population) < 0)
        return -1;
    if(self->owner->vtable == NULL || self->owner->vtable->add_resource == NULL)
        return object_error("func_2701D0 owner vt+7C not ported");
    if(self->owner->vtable->add_resource(self->owner, 0x50, -population, 0) < 0)
        return -1;
    self->f150[entry].count = (int16_t)(self->f150[entry].count - 1);
    self->f158 = (uint8_t)(self->f158 - 1);
    self->f159 = (uint8_t)(self->f159 + 1);
    if(self->f150[entry].count < 1) {
        self->f157 = (uint8_t)(self->f157 - 1);
        for(int i = entry; i < self->f157; ++i)
            self->f150[i] = self->f150[i + 1];
    }
    if(place == 0) { /* the one being made: the next begins again */
        if(self->f154 != -1) {
            if(view->game_notify == NULL)
                return object_error("func_2701D0 game vt+44 not ported");
            if(view->game_notify(view->game, 0x7D, self->owner->number, self->f154) < 0)
                return -1;
            self->f154 = -1;
        }
        if(ps2_func_138D10(self->f14C, view->queue) < 0)
            return -1;
    }
    ps2_func_26FF60(self);
    return 1;
}

int ps2_func_1950D0(ps2_object_t *self, ps2_object_player_t *owner,
                    const ps2_object_owner_change_view_t *view) {
    (void)owner;
    if(self == NULL || view == NULL)
        return object_error("invalid func_1950D0 object/view");
    if(ps2_func_13AA40(self, view->queue) < 0)
        return -1;
    ps2_behavior_slot_t *slot = self->fC8;
    if(slot == NULL)
        return 1;
    if(slot->state == NULL || view->behavior_vt5C == NULL)
        return object_error("func_1950D0 behavior state vt+5C not ported");
    if(view->behavior_vt5C(slot->state, 0) < 0)
        return -1;
    ps2_func_14BCE0(slot->state);
    return 1;
}

int ps2_func_270EF0(ps2_object_t *self, ps2_object_player_t *owner,
                    const ps2_object_owner_change_view_t *view) {
    int16_t id;
    if(self == NULL || self->master == NULL || view == NULL)
        return object_error("invalid func_270EF0 building/master/view");
    id = self->master->id;
    if(id == 0x32 || id == 0xC7 || id == 0x114)
        return 1;
    if(ps2_func_1950D0(self, owner, view) < 0)
        return -1;
    if(self->f12C == NULL)
        return object_error("func_270EF0 missing f12C action list");
    if(ps2_func_139860(self->f12C) != NULL) {
        if(ps2_func_1397A0(self->f12C) < 0)
            return -1;
        return ps2_func_138D10(self->f12C, view->queue) < 0 ? -1 : 1;
    }
    if(view->production == NULL)
        return object_error("func_270EF0 production cancel view missing");
    return ps2_func_270530(self, view->production);
}

static int object_spawn_probe(ps2_object_t *self, const ps2_object_spawn_search_view_t *view,
                              const ps2_object_master_t *master, float *out_x, float *out_y,
                              const ps2_object_t *height_object, float x, float y) {
    const ps2_terrain_placement_t *placement;
    int result;
    if(self == NULL || view == NULL || (placement = view->placement) == NULL ||
       placement->master != master || out_x == NULL || out_y == NULL)
        return object_error("missing original building exit placement/outputs");
    if(placement->check == NULL)
        return object_error("unbound original building exit master vt+3C");
    result = placement->check(view->terrain, placement, self->owner, x, y,
                              NULL, 1, 1, 1, 0, 0, 1, NULL, 0, height_object);
    if(result < 0)
        return -1;
    if((uint8_t)result != 0)
        return 0;
    *out_x = x;
    *out_y = y;
    return 1;
}

int ps2_func_272880(ps2_object_t *self, const ps2_object_spawn_search_view_t *view,
                    const ps2_object_master_t *master, float *out_x, float *out_y,
                    float x, float y, float dx, float dy) {
    for(int32_t step = 0; step < 4; ++step) {
        int result;
        if(step == 3)
            y = y + dy;
        else if(step == 2)
            x = x + dx;
        else if(step == 1)
            y = y - dy;
        result = object_spawn_probe(self, view, master, out_x, out_y, NULL, x, y);
        if(result != 0)
            return result;
    }
    return 0;
}

int ps2_func_2729D0(ps2_object_t *self, const ps2_object_spawn_search_view_t *view,
                    const ps2_object_master_t *master, float *out_x, float *out_y,
                    float x, float y) {
    return object_spawn_probe(self, view, master, out_x, out_y, self, x, y);
}

static int object_spawn_corner(const ps2_object_t *self, float ax, float ay,
                               float bx, float by, int *blocked) {
    int32_t count, id;
    if(self->owner == NULL)
        return object_error("missing original building exit owner/world");
    if(ps2_func_332C90(self->owner->registry, -1, 0x1B, ps2_func_123350(ax),
                       ps2_func_123350(ay), &count, 0, &id) < 0)
        return -1;
    if(id == -1)
        return 1;
    if(ps2_func_332C90(self->owner->registry, -1, 0x1B, ps2_func_123350(bx),
                       ps2_func_123350(by), &count, 0, &id) < 0)
        return -1;
    if(id != -1)
        *blocked = 1;
    return 1;
}

/* Each span macro mirrors one original 272880/2729D0 loop: return on found
 * or error, otherwise advance by the original step. */
#define SPAN_UP(start, limit, step, px, py, call) \
    for(float pos = (start); pos < (limit); pos = pos + (step)) { \
        int found = call(self, view, master, x, y, px, py); \
        if(found != 0) return found; }
#define SPAN_DOWN(start, limit, step, px, py, call) \
    for(float pos = (start); !(pos <= (limit)); pos = pos - (step)) { \
        int found = call(self, view, master, x, y, px, py); \
        if(found != 0) return found; }
#define EXIT_EDGE(self, view, master, x, y, px, py) \
    ps2_func_272880(self, view, master, x, y, px, py, ex, ey)

int ps2_func_271B40(ps2_object_t *self, const ps2_object_spawn_search_view_t *view,
                    const ps2_object_master_t *master, float *x, float *y) {
    float ex, ey, sx, sy, left, right, top, bottom, rx, ry, dx, dy, t;
    int top_left = 0, top_right = 0, bottom_right = 0, bottom_left = 0;
    if(self == NULL || self->master == NULL || master == NULL || x == NULL || y == NULL)
        return object_error("missing original building exit self/master/outputs");
    ex = 2.0f * master->size_x;
    ex = ex + 0.1f;
    ey = 2.0f * master->size_y;
    ey = ey + 0.1f;
    sx = self->master->size_x;
    sy = self->master->size_y;
    t = sx + ex;
    left = self->x - t;
    right = self->x + t;
    t = sy + ey;
    top = self->y + t;
    bottom = self->y - t;
    if(object_spawn_corner(self, left, top - 1.0f, 1.0f + left, top, &top_left) < 0 ||
       object_spawn_corner(self, right - 1.0f, top, right, top - 1.0f, &top_right) < 0 ||
       object_spawn_corner(self, right, 1.0f + bottom, right - 1.0f, bottom, &bottom_right) < 0 ||
       object_spawn_corner(self, 1.0f + left, bottom, left, 1.0f + bottom, &bottom_left) < 0)
        return -1;
    rx = *x;
    ry = *y;
    if(rx == -1.0f && self->f15B != 0 && self->f168 != self->id) {
        rx = self->f15C;
        ry = self->f160;
    }
    dx = fabsf(self->x - rx);
    dy = fabsf(self->y - ry);
    for(int32_t pass = 1; pass < 3; ++pass) {
        const float X = self->x, Y = self->y;
        int any = pass == 2;
        if(!top_left && (ry == -1.0f || any ||
                         (!(ry <= Y) && !(dy < dx) && (rx == -1.0f || rx < X)))) {
            t = 0.25f * sx;
            t = sx + t;
            SPAN_UP(left, left + t, ex, pos, top, EXIT_EDGE)
        }
        if(!top_left && (rx == -1.0f || any ||
                         (rx < X && !(dx <= dy) && (ry == -1.0f || !(ry <= Y))))) {
            t = 0.25f * sy;
            t = sy + t;
            SPAN_DOWN(top, top - t, ey, left, pos, EXIT_EDGE)
        }
        if(!top_left && !top_right &&
           (ry == -1.0f || any || (!(ry <= Y) && !(dy < dx)))) {
            float limit = left + 2.0f * sx, start;
            limit = 2.0f * ex + limit;
            t = 0.25f * sx;
            t = sx + t;
            start = left + t;
            SPAN_UP(start, limit, ex, pos, top, EXIT_EDGE)
        }
        if(!top_left && !bottom_left &&
           (rx == -1.0f || any || (rx < X && !(dx <= dy)))) {
            float limit = 2.0f * sy;
            limit = limit + 2.0f * ey;
            limit = top - limit;
            t = 0.25f * sy;
            t = sy + t;
            SPAN_DOWN(top - t, limit, ey, left, pos, EXIT_EDGE)
        }
        if(!top_right && (rx == -1.0f || any || (!(rx <= X) && !(dx <= dy)))) {
            if(ry == -1.0f || any || !(ry <= Y))
                SPAN_DOWN(top, top - sy, ey, right, pos, EXIT_EDGE)
            if(!bottom_right) {
                float limit = 2.0f * sy;
                limit = limit + 2.0f * ey;
                SPAN_DOWN(top - sy, top - limit, ey, right, pos, EXIT_EDGE)
            }
        }
        if(!bottom_left && (ry == -1.0f || any || (ry < Y && !(dy < dx)))) {
            if(rx == -1.0f || any || rx < X)
                SPAN_UP(left, left + sx, ex, pos, bottom, EXIT_EDGE)
            if(!bottom_right) {
                float limit = 2.0f * sx;
                limit = limit + 2.0f * ex;
                SPAN_UP(left + sx, left + limit, ex, pos, bottom, EXIT_EDGE)
            }
        }
        if(!bottom_right && top_right && bottom_left && pass == 2) {
            SPAN_DOWN(right, right - sx, ex, pos, bottom, EXIT_EDGE)
            SPAN_UP(bottom, bottom + sy, ey, right, pos, EXIT_EDGE)
        }
        if(rx == -1.0f)
            break;
    }
    {
        float hx = 0.5f + sx, hy = 0.5f + sy;
        const float X = self->x, Y = self->y;
        left = X - hx;
        right = X + hx;
        top = Y + hy;
        bottom = Y - hy;
    }
    SPAN_UP(1.0f + left, right, 1.0f, pos, top, ps2_func_2729D0)
    SPAN_DOWN(top - 1.0f, bottom, 1.0f, right, pos, ps2_func_2729D0)
    SPAN_DOWN(right - 1.0f, left, 1.0f, pos, bottom, ps2_func_2729D0)
    SPAN_UP(1.0f + bottom, top, 1.0f, left, pos, ps2_func_2729D0)
    return 0;
}
#undef SPAN_UP
#undef SPAN_DOWN
#undef EXIT_EDGE

static int object_274970_damage(ps2_object_t *self, const ps2_object_owner_change_view_t *view) {
    if(self->state != 2)
        return 1;
    if(self->vtable == NULL || self->vtable->update_damage == NULL)
        return object_error("func_274970 vt+34 not ported");
    return self->vtable->update_damage(self, view->damage) < 0 ? -1 : 1;
}

int ps2_func_274970(ps2_object_t *self, ps2_object_player_t *owner,
                    const ps2_object_owner_change_view_t *view) {
    const ps2_object_master_t *master;
    ps2_object_player_t *previous;
    int index;
    float old_hitpoints;
    if(self == NULL || self->master == NULL || owner == NULL || view == NULL)
        return object_error("invalid func_274970 object/master/owner/view");
    if(self->id >= 0) {
        for(index = 0; index < 9; ++index)
            if(self->fD0[index] != NULL)
                self->fD0[index][5] = (uint8_t)owner->number;
    }
    if(self->master->unit_class == 1)
        return ps2_func_13AB90(self, owner, view);
    if(owner->master == NULL || self->master->id < 0 ||
       (size_t)self->master->id >= owner->master_count)
        return object_error("func_274970 destination master outside native bank");
    if(owner->master[self->master->id] == NULL)
        return 1;
    if((self->f36 & 1u) != 0) {
        if(self->owner == NULL || self->owner->selection == NULL)
            return object_error("missing func_274970 source selection");
        if(ps2_func_205F70(self->owner->selection, self) < 0)
            return -1;
    }
    if(ps2_func_2643C0(self) < 0)
        return -1;
    previous = self->owner;
    if(previous == NULL || previous->vtable == NULL || previous->vtable->remove == NULL)
        return object_error("func_274970 source owner vt+114 not ported");
    if(previous->vtable->remove(previous, self,
            (uint8_t)ps2_func_26AD20(self, 1), (uint8_t)ps2_func_26AD20(self, 4),
            self->player_index) < 0)
        return -1;
    if(owner->vtable == NULL || owner->vtable->add == NULL)
        return object_error("func_274970 destination owner vt+110 not ported");
    index = owner->vtable->add(owner, self,
            (uint8_t)ps2_func_26AD20(self, 1), (uint8_t)ps2_func_26AD20(self, 4));
    if(index < 0 && !ps2_object_player_add_skipped(owner, index,
            (uint8_t)ps2_func_26AD20(self, 1), (uint8_t)ps2_func_26AD20(self, 4)))
        return -1;
    self->player_index = object_signed_half((uint32_t)index);
    if(self->state == 2) {
        if(self->vtable == NULL || self->vtable->remove_vision == NULL)
            return object_error("func_274970 vt+F8 not ported");
        if(self->vtable->remove_vision(self, self->owner, 0, -1, 0) < 0)
            return -1;
    }
    if(ps2_func_272A90(self, -1.0f) < 0)
        return -1;
    self->owner = owner;
    if(ps2_func_272A90(self, 1.0f) < 0)
        return -1;
    if(self->master == NULL || self->owner->master == NULL || self->master->id < 0 ||
       (size_t)self->master->id >= self->owner->master_count)
        return object_error("func_274970 reloaded master outside native bank");
    master = self->owner->master[self->master->id];
    if(master == NULL)
        return object_error("func_274970 reloaded destination master missing");
    old_hitpoints = self->hitpoints;
    self->hitpoints = (float)self->master->hitpoints;
    volatile float scaled = (float)master->hitpoints * old_hitpoints;
    volatile float hitpoints = scaled / self->hitpoints;
    if(object_274970_damage(self, view) < 0)
        return -1;
    self->master = master;
    self->hitpoints = hitpoints;
    if(master->standing_graphic != NULL) {
        if(self->vtable == NULL || self->vtable->set_graphic == NULL)
            return object_error("func_274970 vt+4C not ported");
        if(self->vtable->set_graphic(self, view->graphics, master->standing_graphic) < 0)
            return -1;
    }
    if(object_274970_damage(self, view) < 0)
        return -1;
    if(self->state == 2) {
        if(self->vtable == NULL || self->vtable->reveal == NULL)
            return object_error("func_274970 vt+F4 not ported");
        if(self->vtable->reveal(self, self->owner, 0, -1, 0) < 0)
            return -1;
    }
    if(ps2_func_264290(self) < 0)
        return -1;
    if(self->fC8 != NULL) {
        ps2_behavior_slot_t *slot = self->fC8;
        if(self->owner->registry == NULL)
            return object_error("func_274970 world time missing");
        if(ps2_func_150F50(slot->state, (uint32_t)self->owner->registry->timestamp,
                           view->behavior_vt5C) < 0)
            return -1;
    }
    if(self->vtable == NULL || self->vtable->notify_event == NULL)
        return object_error("func_274970 vt+168 not ported");
    if(self->vtable->notify_event(self, self->id, self->id, 0x20B, owner->number, 0, 0) < 0)
        return -1;
    if(self->pool_type != 0x46)
        return 1;
    index = ps2_func_2E00D0(self->owner, self, view->app_f9BC);
    if(index <= 0)
        return index < 0 ? -1 : 1;
    if(self->vtable == NULL || self->vtable->destroy_358 == NULL)
        return object_error("func_274970 vt+358 not ported");
    if(self->vtable->destroy_358(self) < 0)
        return -1;
    if(view->game_notify == NULL)
        return object_error("func_274970 game vt+48 not ported");
    return view->game_notify(view->game, 0xDAC8, owner->number) < 0 ? -1 : 1;
}

int ps2_func_1AA8A0(ps2_object_t *self) {
    const ps2_map_objects_t *objects;
    ps2_scn_map_t *map;
    int32_t x, y;
    size_t tile;
    uint8_t count;
    if(self == NULL || self->owner == NULL || self->owner->registry == NULL)
        return object_error("missing func_1AA8A0 owner/world");
    objects = self->owner->registry->map_objects;
    map = self->owner->registry->map;
    if(map == NULL || objects == NULL || objects->map != map || objects->items == NULL ||
       map->tiles == NULL || map->width < 1 || map->width > 200 ||
       map->height < 1 || map->height > 200)
        return object_error("missing func_1AA8A0 actual map/spatial sidecar");
    y = ps2_func_123350(self->y);
    x = ps2_func_123350(self->x);
    if(x < 0 || x >= map->width || y < 0 || y >= map->height)
        return object_error("func_1AA8A0 tile outside native map");
    tile = (size_t)y * (size_t)map->width + (size_t)x;
    count = map->tiles[tile].f0D;
    for(unsigned i = 0; i < count; ++i) {
        ps2_object_t *other;
        if(objects->items[tile] == NULL)
            return object_error("missing func_1AA8A0 current tile bucket");
        other = objects->items[tile][i];
        if(other == NULL || other->pool_type != 25 || other->id == self->id ||
           other->ghost_id != self->ghost_id || other->state != 2)
            continue;
        if(self->owner == NULL || other->owner == NULL)
            return object_error("missing func_1AA8A0 current ghost owner");
        if(other->owner->number == self->owner->number) {
            if(other->vtable == NULL || other->vtable->state7 == NULL)
                return object_error("func_1AA8A0 ghost vt+7C not ported");
            if(other->vtable->state7(other) < 0)
                return -1;
        } else {
            other->ghost_f84 |= UINT32_C(1) << ((uint32_t)self->owner->number & 31u);
            self->ghost_f84 |= UINT32_C(1) << ((uint32_t)other->owner->number & 31u);
        }
    }
    return 1;
}

int ps2_func_1AA370(ps2_object_t *self, const ps2_object_master_t *master,
                    ps2_object_player_t *owner, float x, float y, float z) {
    const ps2_object_initialization_view_t *view =
        owner != NULL && owner->registry != NULL ? owner->registry->initialization : NULL;
    if(ps2_func_151BB0(self, view, master, owner, x, y, z) < 0)
        return -1;
    if(object_visibility_cell(self, x, y, &self->ghost_cell) < 0)
        return -1;
    self->ghost_f80 = self->ghost_f84 = 0;
    return 1;
}

int ps2_func_1A9F40(ps2_object_t *self, const ps2_object_master_t *master,
                    ps2_object_player_t *owner, int32_t enabled,
                    ps2_object_t *source, float x, float y, float z) {
    const ps2_object_initialization_view_t *initialization =
        owner != NULL && owner->registry != NULL ? owner->registry->initialization : NULL;
    if(ps2_func_151A80(self, initialization, master, owner, 0, x, y, z) < 0)
        return -1;
    self->ghost_source = NULL;
    self->ghost_color = NULL;
    self->ghost_master = NULL;
    self->ghost_owner = 0;
    self->ghost_id = -1;
    self->ghost_cell = NULL;
    self->ghost_f80 = self->ghost_f84 = 0;
    self->ghost_f88 = self->ghost_f89 = self->ghost_f8A = self->ghost_f8B = 0;
    if(enabled != 0 && ps2_func_1AA370(self, master, owner, x, y, z) < 0)
        return -1;
    self->ghost_source = source;
    if(source != NULL) {
        const ps2_sprite_creation_view_t *sprites;
        ps2_sprite_creation_view_t muted_sprites;
        ps2_graphic_sound_view_t muted_sounds;
        ps2_sound_view_t muted_playback = {.disabled = 1};
        int alternate = 0, frame;
        self->ghost_master = source->master;
        if(source->owner == NULL)
            return object_error("missing func_1A9F40 source owner");
        self->ghost_owner = object_signed_half((uint32_t)source->owner->number);
        self->ghost_id = source->id;
        self->graphic = source->graphic;
        if(source->master == NULL || self->owner == NULL || self->owner->registry == NULL ||
           self->owner->registry->initialization == NULL ||
           self->owner->registry->initialization->graphics == NULL ||
           self->owner->registry->initialization->graphics->sprites == NULL)
            return object_error("missing func_1A9F40 actual master/graphics/pools");
        initialization = self->owner->registry->initialization;
        sprites = initialization->graphics->sprites;
        if(source->master->type == 80 && source->master->unit_class != 39 &&
           source->master->f1A0 >= 0) {
            int32_t id = source->master->f1A0;
            const ps2_object_master_t *alternative;
            if(source->owner->master == NULL || (size_t)id >= source->owner->master_count ||
               source->owner->master[id] == NULL)
                return object_error("missing func_1A9F40 alternate building master");
            alternative = source->owner->master[id];
            id = alternative->standing_graphic_id;
            if(id < 0)
                self->graphic = NULL;
            else {
                if(initialization->graphics->graphics == NULL ||
                   (size_t)id >= initialization->graphics->graphic_count)
                    return object_error("missing func_1A9F40 alternate standing graphic");
                self->graphic = initialization->graphics->graphics[id];
            }
            alternate = 1;
        }
        /* The original gp-73B4 is read only by 25F6E0. Scope its disabled
         * value to the actual sprite calls without mutating borrowed views. */
        muted_sprites = *sprites;
        if(sprites->sounds != NULL) {
            muted_sounds = *sprites->sounds;
            if(muted_sounds.playback != NULL)
                muted_playback = *muted_sounds.playback;
            muted_playback.disabled = 1;
            muted_sounds.playback = &muted_playback;
            muted_sprites.sounds = &muted_sounds;
        }
        if(source->sprites != NULL && !alternate) {
            ps2_sprite_node_t *copy = NULL;
            if(ps2_func_182550(source->sprites, &muted_sprites, &copy) < 0) {
                ps2_sprite_list_t partial = {.head = copy};
                if(ps2_func_1824A0(&partial, sprites->nodes) < 0)
                    return -1;
                return -1;
            }
            if(ps2_func_1825D0(self->sprites, sprites->nodes, copy) < 0) {
                ps2_sprite_list_t partial = {.head = copy};
                if(ps2_func_1824A0(&partial, sprites->nodes) < 0)
                    return -1;
                return -1;
            }
        } else {
            if(ps2_func_1824A0(self->sprites, sprites->nodes) < 0)
                return -1;
            if(self->graphic != NULL &&
               ps2_func_182610(self->sprites, &muted_sprites, self->graphic, 0, 0, 0, 0) < 0)
                return -1;
        }
        self->heading = source->heading;
        frame = ps2_func_2684B0(source, sprites);
        if(frame < 0 || ps2_func_268470(self, sprites, frame) < 0)
            return -1;
        self->ghost_color = source->owner->color;
        self->ghost_f88 = source->master->f76;
        if(self->ghost_f88 == 3)
            self->ghost_f89 = source->master->f78;
        else {
            if(source->owner->color == NULL)
                return object_error("missing func_1A9F40 actual source color");
            self->ghost_f89 = source->owner->color->id;
        }
        if(self->ghost_master->type >= 50)
            self->ghost_f8A = source->fC6;
        if(source->state >= 7) {
            self->ghost_source = NULL;
            self->ghost_id = -1;
        }
    } else {
        if(self->vtable == NULL || self->vtable->state7 == NULL)
            return object_error("func_1A9F40 vt+7C not ported");
        if(self->vtable->state7(self) < 0)
            return -1;
    }
    if(self->vtable == NULL || self->vtable->refresh_ghosts == NULL)
        return object_error("func_1A9F40 vt+2E0 not ported");
    return self->vtable->refresh_ghosts(self) < 0 ? -1 : 1;
}

int ps2_func_1C48C0(const ps2_object_master_t *master,
                    ps2_object_player_t *owner, ps2_object_t *source,
                    float x, float y, float z, ps2_object_t **result) {
    ps2_object_t *object;
    if(result == NULL)
        return object_error("missing func_1C48C0 native output");
    *result = NULL;
    if(owner == NULL)
        return object_error("missing func_1C48C0 player");
    if(ps2_func_1EBA00(&owner->flag4_objects))
        return 1;
    if(owner->pool == NULL)
        return object_error("missing func_1C48C0 original type25 pool");
    object = ps2_func_367230(owner->pool, 25);
    if(object == NULL)
        return 1;
    if(object->vtable == NULL || object->vtable->initialize_ghost == NULL) {
        object->pool_type = 0;
        return object_error("func_1C48C0 vt+2DC not ported");
    }
    *result = object;
    return object->vtable->initialize_ghost(object, master, owner, 1, source, x, y, z) < 0 ? -1 : 1;
}

static ps2_object_registry_t *object_destruction_world(const ps2_object_destruction_view_t *view) {
    if(view == NULL || view->game_world == NULL || *view->game_world == NULL) {
        object_error("missing original destructor actual global world");
        return NULL;
    }
    return *view->game_world;
}

int ps2_func_2637C0(ps2_object_t *self, const ps2_object_destruction_view_t *view) {
    if(self == NULL)
        return object_error("invalid func_2637C0 object");
    if(self->f1C != NULL) {
        if(self->vtable == NULL || self->vtable->detach == NULL)
            return object_error("func_2637C0 vt+E8 not ported");
        if(self->vtable->detach(self) < 0)
            return -1;
    }
    if(ps2_func_2685C0(self) < 0)
        return -1;
    if(self->vtable == NULL || self->vtable->visibility_teardown == NULL)
        return object_error("func_2637C0 vt+74 not ported");
    if(self->vtable->visibility_teardown(self) < 0)
        return -1;
    if(self->owner != NULL) {
        if(self->f62 != 0 && ps2_func_2082A0(self->owner) < 0)
            return -1;
        if(self->state < 3 && ps2_func_2643C0(self) < 0)
            return -1;
        if(self->state < 7) {
            if(self->owner == NULL)
                return object_error("missing func_2637C0 current reference owner");
            if(ps2_func_316010(self->owner->pending_references, self) < 0)
                return -1;
        }
    }
    if(self->sprites != NULL) {
        if(ps2_func_1820F0(self->sprites,
                          view != NULL && view->sprites != NULL ? view->sprites->nodes : NULL, 1) < 0)
            return -1;
        self->sprites = NULL;
    }
    if(self->owner != NULL) {
        ps2_object_player_t *owner;
        if((self->f36 & 1u) != 0 && ps2_func_205F70(self->owner->selection, self) < 0)
            return -1;
        owner = self->owner;
        if(owner == NULL || owner->vtable == NULL || owner->vtable->remove == NULL)
            return object_error("func_2637C0 owner vt+114 not ported");
        if(owner->vtable->remove(owner, self, (self->flags & 1u) != 0,
                                 (self->flags & 4u) != 0, self->player_index) < 0)
            return -1;
        self->owner = NULL;
    }
    if(self->tile != NULL) {
        if(self->tile->f0F == 0) {
            ps2_object_registry_t *world = object_destruction_world(view);
            int index;
            if(world == NULL)
                return -1;
            if(world->map == NULL || world->map->tiles == NULL ||
               world->map->width < 1 || world->map->width > 200 ||
               world->map->height < 1 || world->map->height > 200 ||
               world->map_objects == NULL || world->map_objects->map != world->map)
                return object_error("missing func_2637C0 actual global spatial map");
            index = object_tile_index(world->map, self->tile);
            if(index < 0)
                return -1;
            if(ps2_func_1D0B40(world->map_objects, index % world->map->width,
                               index / world->map->width, self) < 0)
                return -1;
            self->tile = NULL;
        }
    }
    if(self->master != NULL) {
        float height;
        if(ps2_func_3675D0(self, &height) < 0)
            return -1;
        if(!(height <= 0.0f) && (self->flags & 8u) == 0 &&
           ps2_func_1EDF20(view != NULL ? view->obstructions : NULL, self) < 0)
            return -1;
    }
    if(self->f54 != NULL &&
       ps2_func_1EE720(view != NULL ? view->obstructions : NULL, self) < 0)
        return -1;
    if(self->f64 != -1) {
        ps2_object_registry_t *world = object_destruction_world(view);
        ps2_group_t *group;
        if(world == NULL || ps2_func_333B30(world->groups, self->f64, &group) < 0)
            return -1;
        if(group != NULL && ps2_func_1B8910(group, world->groups, self->id) < 0)
            return -1;
    }
    return ps2_func_26A420(self);
}

int ps2_func_2639D0(ps2_object_t *self, const ps2_object_destruction_view_t *view, int32_t mode) {
    if(self == NULL)
        return 1;
    if(view == NULL || view->base_vtable == NULL)
        return object_error("missing func_2639D0 actual base vtable");
    self->vtable = view->base_vtable;
    if(ps2_func_2637C0(self, view) < 0)
        return -1;
    if(object_signed_half((uint32_t)mode) > 0)
        free(self);
    return 1;
}

int ps2_func_30FF80(ps2_object_registry_t *self, const ps2_object_overlap_view_t *view,
                    int32_t player, int32_t master, int32_t force, float x, float y) {
    const ps2_object_master_t *definition;
    ps2_object_player_t *owner;
    ps2_scn_map_t *map;
    int32_t x0, y0, x1, y1;
    float size_x, size_y;
    player = object_signed_half((uint32_t)player);
    master = object_signed_half((uint32_t)master);
    if(self == NULL || self->players == NULL || player < 0 ||
       (size_t)player >= self->player_count || self->players[player] == NULL)
        return object_error("invalid func_30FF80 world/player");
    owner = self->players[player];
    if(owner->master == NULL || master < 0 || (size_t)master >= owner->master_count)
        return object_error("invalid func_30FF80 master table/index");
    definition = owner->master[master];
    if(definition == NULL)
        return 1;
    size_x = definition->size_x;
    size_y = definition->size_y;
    if(size_x <= 0.0f && size_y <= 0.0f)
        return 1;
    map = self->map;
    if(map == NULL || map->width < 1 || map->width > 200 ||
       map->height < 1 || map->height > 200)
        return object_error("invalid func_30FF80 original map dimensions");
    x0 = object_signed_half((uint32_t)ps2_func_123350(x - 4.0f));
    y0 = object_signed_half((uint32_t)ps2_func_123350(y - 4.0f));
    x1 = object_signed_half((uint32_t)ps2_func_123350(4.0f + x));
    y1 = object_signed_half((uint32_t)ps2_func_123350(4.0f + y));
    if(x0 < 0) x0 = 0;
    if(x1 >= map->width) x1 = map->width - 1;
    if(y0 < 0) y0 = 0;
    if(y1 >= map->height) y1 = map->height - 1;
    for(int32_t ty = y0; ty <= y1; ++ty) {
        ps2_map_objects_t *objects = self->map_objects;
        map = self->map;
        if(map == NULL || map->tiles == NULL || objects == NULL ||
           objects->map != map || objects->items == NULL ||
           map->width < 1 || map->width > 200 || map->height < 1 || map->height > 200 ||
           ty < 0 || ty >= map->height ||
           x0 < 0 || x1 >= map->width)
            return object_error("missing func_30FF80 current map/spatial sidecar");
        for(int32_t tx = x0; tx <= x1; ++tx) {
            size_t index = (size_t)ty * (size_t)map->width + (size_t)tx;
            ps2_scn_tile_t *tile = &map->tiles[index];
            for(int32_t slot = 0; slot < tile->f0D; ++slot) {
                ps2_object_t *other;
                const ps2_object_master_t *other_master;
                float dx, dy;
                int deleting = force != 0;
                if(tile->f0D > 250)
                    return object_error("invalid func_30FF80 current tile count");
                if(objects->items[index] == NULL || objects->items[index][slot] == NULL)
                    return object_error("missing func_30FF80 current tile payload");
                other = objects->items[index][slot];
                other_master = other->master;
                if(other_master == NULL)
                    return object_error("missing func_30FF80 candidate master");
                if(other_master->id == master)
                    continue;
                if(other_master->f40 == 0 &&
                   !(((definition->unit_class == 39 || definition->unit_class == 52) &&
                      other_master->unit_class == 27) ||
                     (other_master->unit_class == 15 && other->hitpoints <= 1.0f)))
                    continue;
                dy = other->y - y;
                dx = other->x - x;
                if(dy < 0.0f) dy = -dy;
                if(dx < 0.0f) dx = -dx;
                if(!(dx < other_master->size_x + size_x) ||
                   !(dy < other_master->size_y + size_y))
                    continue;
                if(!deleting) {
                    if(view == NULL || view->game_mode == NULL || *view->game_mode == NULL)
                        return object_error("missing func_30FF80 actual application mode");
                    deleting = **view->game_mode == 7;
                }
                if(deleting) {
                    int result;
                    if(self->map != map || self->map_objects != objects)
                        return object_error("func_30FF80 borrowed spatial map changed");
                    result = ps2_func_1D09C0(objects, tx, ty, slot,
                                              view != NULL ? view->destruction : NULL);
                    if(result < 0)
                        return -1;
                    if(result == 0)
                        return object_error("func_30FF80 current indexed payload disappeared");
                    --slot;
                } else {
                    if(other->vtable == NULL || other->vtable->state7 == NULL)
                        return object_error("func_30FF80 vt+7C not ported");
                    if(other->vtable->state7(other) < 0)
                        return -1;
                }
            }
        }
    }
    return 1;
}
