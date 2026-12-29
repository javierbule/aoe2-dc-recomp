/* Formations of the groups, original 1B0780..1B5A30 of AGE2.ELF. */
#include "ps2_formation.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ps2_math.h"
#include "ps2_path.h"

#define EPSILON 1e-7f                 /* 4E2824 */
#define HALF_PI 1.5707964f            /* 4E2844 */

static int formation_error(const char *message) {
    fprintf(stderr, "ps2_formation: %s\n", message);
    return -1;
}

static float length3(const float v[3]) {
    return sqrtf(v[2] * v[2] + (v[0] * v[0] + v[1] * v[1]));
}

static float distance3(const float a[3], const float b[3]) {
    const float d[3] = {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
    return length3(d);
}

static void copy3(float out[3], const float in[3]) {
    memmove(out, in, 3 * sizeof(float));
}

/* unit vt+220 */
static void unit_position(const ps2_object_t *o, float out[3]) {
    out[0] = o->f90;
    out[1] = o->f94;
    out[2] = o->f98;
}

/* ---- storage ------------------------------------------------------------ */

ps2_group_task_list_t *ps2_formation_create(void) {
    ps2_group_task_list_t *self = calloc(1, sizeof *self);
    if (self == NULL) {
        (void)formation_error("no memory for a formation");
        return NULL;
    }
    self->direction[0] = 1.0f;
    return self;
}

static void line_clear(ps2_group_line_t *line) { /* 1B1180 */
    free(line->ids);
    line->ids = NULL;
    line->count = line->index = 0;
    line->speed = 0.0f;
}

void ps2_formation_free(ps2_group_task_list_t *self) {
    if (self == NULL)
        return;
    for (int i = 0; i < self->line_capacity; ++i)
        line_clear(&self->lines[i]);
    free(self->lines);
    free(self->tasks);
    free(self);
}

int ps2_formation_reserve(ps2_group_task_list_t *self, int32_t count) {
    ps2_group_task_t *slots;
    if (count < 1 || (size_t)count <= self->capacity)
        return 0;
    slots = realloc(self->tasks, (size_t)count * sizeof *slots);
    if (slots == NULL)
        return formation_error("no memory for the places of a formation");
    memset(slots + self->capacity, 0, ((size_t)count - self->capacity) * sizeof *slots);
    for (size_t i = self->capacity; i < (size_t)count; ++i)
        slots[i].id = slots[i].master = -1;
    self->tasks = slots;
    self->capacity = (size_t)count;
    return 1;
}

int ps2_formation_reserve_lines(ps2_group_task_list_t *self, int32_t count) {
    ps2_group_line_t *lines;
    if (count < 1 || count <= self->line_capacity)
        return 0;
    lines = calloc((size_t)count, sizeof *lines);
    if (lines == NULL)
        return formation_error("no memory for the lines of a formation");
    for (int i = 0; i < self->line_capacity; ++i)
        line_clear(&self->lines[i]);
    free(self->lines);
    self->lines = lines;
    self->line_capacity = count;
    if (self->line_count > count)
        self->line_count = count;
    return 1;
}

int ps2_formation_line(ps2_group_line_t *line, int32_t count, int32_t index) {
    line_clear(line);
    if (count < 1 || index < 0)
        return 0;
    if (count > 255)
        return formation_error("a line of a formation is too long");
    line->ids = malloc((size_t)count * sizeof *line->ids);
    if (line->ids == NULL)
        return formation_error("no memory for a line of a formation");
    for (int i = 0; i < count; ++i)
        line->ids[i] = -1;
    line->count = (uint8_t)count;
    line->index = (uint8_t)index;
    return 1;
}

static int32_t line_get(const ps2_group_line_t *line, int i) { /* 1B0EB0 */
    return i >= 0 && i < line->count && line->ids != NULL ? line->ids[i] : -1;
}

static void line_set(ps2_group_line_t *line, int i, int32_t slot) { /* 1B0FC0 */
    if (i >= 0 && i < line->count && line->ids != NULL)
        line->ids[i] = slot;
}

/* Common start of the seven layouts. */
static int formation_begin(ps2_group_task_list_t *self, int32_t slots, int32_t lines, int type,
                           int mode) {
    if ((size_t)slots > self->capacity && ps2_formation_reserve(self, slots) <= 0)
        return -1;
    if (lines > self->line_capacity && ps2_formation_reserve_lines(self, lines) <= 0)
        return -1;
    for (size_t i = 0; i < self->capacity; ++i)
        self->tasks[i].used = 0;
    self->count = 0;
    self->type = (int8_t)type;
    self->mode = (uint8_t)mode;
    self->line_count = lines;
    return 1;
}

static void slot_reset(ps2_group_task_t *slot, const float offset[3], int32_t time, int line,
                       int kind) {
    slot->id = -1;
    copy3(slot->offset, offset);
    memset(slot->position, 0, sizeof slot->position);
    memset(slot->goal, 0, sizeof slot->goal);
    slot->time = time;
    slot->state = 0;
    slot->line = (int8_t)line;
    slot->assigned = 0;
    slot->used = 1;
    slot->kind = (int8_t)kind;
    slot->master = -1;
}

/* ---- geometry ----------------------------------------------------------- */

void ps2_func_1B0780(const ps2_group_view_t *view, float point[3]) {
    const ps2_scn_map_t *map = view->registry->map;
    if (map == NULL)
        return;
    if (point[0] < 0.0f)
        point[0] = 0.0f;
    if (point[2] < 0.0f)
        point[2] = 0.0f;
    if ((float)map->width <= point[0])
        point[0] = (float)map->width - 0.1f;
    if ((float)map->height <= point[2]) /* the original uses the width here too */
        point[2] = (float)map->width - 0.1f;
}

void ps2_func_1B0840(int32_t count, int32_t *cols, int32_t *rows) {
    int32_t side = ps2_func_123350(ceilf(sqrtf((float)count)));
    if (side < 1)
        side = 1;
    *cols = count / side;
    if (*cols < 1)
        *cols = 1;
    *rows = count / *cols + (count % *cols > 0);
    while (*cols > *rows >> 1) {
        if (--*cols < 1) {
            *cols = 1;
            *rows = count;
            return;
        }
        *rows = count / *cols + (count % *cols > 0);
    }
}

void ps2_func_1B0990(int32_t count, int32_t *cols, int32_t *rows) {
    ps2_func_1B0840(count, rows, cols);
}

float ps2_func_1B0D50(const ps2_object_t *object) {
    const ps2_object_master_t *m;
    if (object == NULL)
        return 0.5f;
    m = object->master;
    switch (m->unit_class) {
    case 0x24: case 0x2F: case 0x23: case 0x0C: case 0x39: case 0x18:
        return m->size_x * 1.25f;
    case 0x0D:
        if (m->id == 0x23 || m->id == 0x1A6 || m->id == 0x224)
            return m->size_x * 1.25f;
        break;
    default:
        break;
    }
    return m->size_x;
}

int ps2_func_1B4970(float spacing, int32_t count, float (*out)[3], int32_t capacity,
                    float low[3], float high[3]) {
    float side, around, need, step, turn = 0.0f, mid_x, mid_z;
    int edge = 0;
    if (capacity < count || out == NULL || count < 1)
        return 0;
    side = high[0] - low[0];
    need = (float)count * spacing;
    around = side * 4.0f;
    if (around < need) {
        float grow = (need / 4.0f - side) / 2.0f;
        low[0] -= grow;
        low[2] -= grow;
        high[0] += grow;
        high[2] += grow;
        around = need;
    }
    step = around / (float)count;
    mid_x = (low[0] + high[0]) / 2.0f;
    mid_z = (low[2] + high[2]) / 2.0f;
#define PUT(i, px, pz) (out[i][0] = (px), out[i][2] = (pz))
    switch (count) {
    case 1:
        PUT(0, high[0], mid_z);
        return 1;
    case 2:
        PUT(0, high[0], mid_z);
        PUT(1, low[0], mid_z);
        return 1;
    case 3:
        PUT(0, high[0], low[2]);
        PUT(1, high[0], high[2]);
        PUT(2, low[0], mid_z);
        return 1;
    case 4:
        PUT(0, high[0], low[2]);
        PUT(1, high[0], high[2]);
        PUT(2, low[0], low[2]);
        PUT(3, low[0], high[2]);
        return 1;
    case 5: case 6: case 7: case 8: {
        int n = 3;
        PUT(0, high[0], low[2]);
        PUT(1, high[0], mid_z);
        PUT(2, high[0], high[2]);
        if (count >= 7) {
            PUT(n, mid_x, low[2]);
            ++n;
            PUT(n, mid_x, high[2]);
            ++n;
        }
        PUT(n, low[0], low[2]);
        ++n;
        if (count == 6 || count == 8) {
            PUT(n, low[0], mid_z);
            ++n;
        }
        PUT(n, low[0], high[2]);
        return 1;
    }
    default:
        break;
    }
    PUT(0, high[0], low[2]);
    for (int i = 1; i < count; ++i) {
        const float *last = out[i - 1];
        if (edge == 0) {
            if (high[2] <= step + last[2]) {
                edge = 1;
                turn = high[2] - (step - (high[2] - last[2]));
                PUT(i, turn, high[2]);
            } else
                PUT(i, high[0], step + last[2]);
        } else if (edge == 1) {
            float x = last[0] - step;
            if (x <= low[0]) {
                edge = 2;
                PUT(i, low[0], high[2] - (step - (last[0] - low[0])));
            } else
                PUT(i, x, high[2]);
        } else if (edge == 2) {
            if (last[2] - step <= low[2]) {
                edge = 3;
                PUT(i, turn, low[2]);
            } else
                PUT(i, low[0], last[2] - step);
        } else if (edge == 3) {
            if (last[0] - step <= low[0]) {
                edge = 4;
                PUT(i, high[0], low[2]);
            } else
                PUT(i, last[0] - step, low[2]);
        } else
            copy3(out[i], out[0]);
    }
#undef PUT
    return 1;
}

/* 1B3790: no place farther than limit from the head. */
static void clamp_offsets(ps2_group_task_list_t *self, float limit) {
    for (int i = 0; i < self->count; ++i) {
        float *offset = self->tasks[i].offset;
        float length = length3(offset);
        if (limit < length) {
            float scale = limit / length;
            offset[0] *= scale;
            offset[1] *= scale;
            offset[2] *= scale;
        }
    }
}

/* 1B3870: everybody behind the head. */
static void push_back(ps2_group_task_list_t *self, float extra) {
    float front = 0.0f;
    for (int i = 0; i < self->count; ++i)
        if (front < self->tasks[i].offset[0])
            front = self->tasks[i].offset[0];
    for (int i = 0; i < self->count; ++i)
        self->tasks[i].offset[0] -= front + extra;
}

/* 1B4F90: lines of the places with the same depth. */
static int lines_by_depth(ps2_group_task_list_t *self) {
    static float depth[PS2_GROUP_MAX_MEMBERS];
    static int32_t counts[PS2_GROUP_MAX_MEMBERS];
    static uint8_t rows[PS2_GROUP_MAX_MEMBERS][PS2_GROUP_MAX_MEMBERS];
    int lines = 0;
    if (self->count > PS2_GROUP_MAX_MEMBERS)
        return formation_error("too many places in a box");
    for (int i = 0; i < self->count; ++i) {
        int line;
        float x = self->tasks[i].offset[0];
        for (line = 0; line < lines; ++line)
            if (fabsf(depth[line] - x) < EPSILON)
                break;
        if (line == lines) {
            depth[line] = x;
            counts[line] = 0;
            ++lines;
        }
        rows[line][counts[line]++] = (uint8_t)i;
    }
    if (lines > self->line_capacity && ps2_formation_reserve_lines(self, lines) <= 0)
        return -1;
    self->line_count = lines;
    for (int line = 0; line < lines; ++line) {
        if (ps2_formation_line(&self->lines[line], counts[line], line) < 0)
            return -1;
        for (int i = 0; i < counts[line]; ++i)
            line_set(&self->lines[line], i, rows[line][i]);
    }
    return 1;
}

/* ---- path walked by the group ------------------------------------------- */

void ps2_func_1B5A30(ps2_group_trail_t *self) {
    ps2_group_trail_node_t *node = self->head;
    while (node != NULL) {
        ps2_group_trail_node_t *next = node->next;
        free(node);
        node = next;
    }
    self->count = 0;
    self->head = self->tail = NULL;
}

int ps2_func_1B57A0(ps2_group_trail_t *self, const float point[3], const float forward[3],
                    const float up[3], const float right[3]) {
    ps2_group_trail_node_t *node = calloc(1, sizeof *node);
    if (node == NULL)
        return formation_error("no memory for the path of a group");
    copy3(node->point, point);
    node->point[1] = 0.0f;
    copy3(node->forward, forward);
    copy3(node->up, up);
    copy3(node->right, right);
    node->next = self->head;
    if (self->head != NULL)
        self->head->prev = node;
    else
        self->tail = node;
    self->head = node;
    if (++self->count == 1)
        self->length = 0.0f;
    else
        self->length += distance3(node->point, node->next->point);
    if (self->limit < self->length && self->count > 1) {
        ps2_group_trail_node_t *last = self->tail;
        float piece = distance3(last->point, last->prev->point);
        while (self->limit < self->length - piece && self->count > 1 && last->prev != NULL) {
            ps2_group_trail_node_t *prev = last->prev;
            prev->next = NULL;
            self->tail = prev;
            free(last);
            --self->count;
            self->length -= piece;
            last = prev;
            piece = last->prev != NULL ? distance3(last->point, last->prev->point) : 0.0f;
        }
    }
    return 1;
}

static void average(float out[3], const float a[3], const float b[3]) {
    float length;
    for (int i = 0; i < 3; ++i)
        out[i] = (a[i] + b[i]) / 2.0f;
    length = length3(out);
    for (int i = 0; i < 3; ++i)
        out[i] /= length;
}

int ps2_func_1B5440(const ps2_group_trail_t *self, float distance, float point[3],
                    float forward[3], float right[3]) {
    const ps2_group_trail_node_t *node = self->head;
    float walked = 0.0f;
    memset(point, 0, 3 * sizeof(float));
    memset(forward, 0, 3 * sizeof(float));
    memset(right, 0, 3 * sizeof(float));
    if (self->count < 2)
        return 0;
    for (; node->next != NULL; node = node->next) {
        const float dx = node->next->point[0] - node->point[0];
        const float dz = node->next->point[2] - node->point[2];
        const float piece = sqrtf(dz * dz + dx * dx);
        if (distance <= walked + piece) {
            copy3(point, node->point);
            if (distance > 0.0f) {
                float part = (distance - walked) / piece;
                point[0] = dx * part + node->point[0];
                point[1] = 0.0f * part + node->point[1];
                point[2] = dz * part + node->point[2];
            }
            average(forward, node->forward, node->next->forward);
            average(right, node->right, node->next->right);
            return 1;
        }
        walked += piece;
    }
    return 0;
}

/* ---- who goes where ------------------------------------------------------ */

static int is_taken(int32_t id, const int32_t *taken, int count) {
    for (int i = 0; taken != NULL && i < count; ++i)
        if (taken[i] == id)
            return 1;
    return 0;
}

int32_t ps2_func_1B8DF0(const ps2_group_t *group, const ps2_group_view_t *view, const float point[3],
                        int kind, int master, const int32_t *taken, int taken_count) {
    const ps2_object_t *target = ps2_func_332E60(view->registry, group->target);
    float best = FLT_MAX;
    int32_t found = -1;
    for (int i = 0; i < group->count; ++i) {
        const ps2_object_t *o = ps2_func_332E60(view->registry, group->ids[i]);
        float at[3], distance;
        int32_t own;
        if (o == NULL || ps2_func_1B0AE0(o, target, &own) < 0 || (kind != -1 && own != kind) ||
            (master != -1 && o->master->id != (int16_t)master) ||
            is_taken(group->ids[i], taken, taken_count))
            continue;
        unit_position(o, at);
        distance = distance3(point, at);
        if (distance < best) {
            best = distance;
            found = group->ids[i];
        }
    }
    return found;
}

int32_t ps2_func_1B8FF0(const ps2_group_t *group, const ps2_group_view_t *view, const float point[3],
                        int kind, const int32_t *taken, int taken_count,
                        const ps2_group_task_list_t *formation, int line) {
    float best = FLT_MAX;
    int32_t found = -1;
    for (int i = 0; i < group->count; ++i) {
        const ps2_object_t *o = ps2_func_332E60(view->registry, group->ids[i]);
        float at[3], distance;
        int32_t own, slot;
        if (o == NULL || ps2_func_1B0AE0(o, NULL, &own) < 0 || (kind != -1 && own != kind) ||
            is_taken(group->ids[i], taken, taken_count))
            continue;
        if (formation != NULL && (slot = ps2_func_1B12B0(formation, group->ids[i])) >= 0 &&
            line >= formation->tasks[slot].line)
            continue;
        unit_position(o, at);
        distance = distance3(point, at);
        if (distance < best) {
            best = distance;
            found = group->ids[i];
        }
    }
    return found;
}

void ps2_func_1B2F90(ps2_group_task_list_t *self) {
    for (size_t i = 0; i < self->capacity; ++i) {
        self->tasks[i].id = -1;
        self->tasks[i].assigned = 0;
    }
}

/* The unit that takes a place in the three passes of 1B3270. */
static int32_t slot_choose(const ps2_group_task_t *slot, const ps2_group_t *group,
                           const ps2_group_view_t *view, const int32_t *taken, int count) {
    return ps2_func_1B8DF0(group, view, slot->goal, slot->kind, slot->master, taken, count);
}

void ps2_func_1B3270(ps2_group_task_list_t *self, ps2_group_t *group,
                     const ps2_group_view_t *view) {
    /* From the head to the tail, or keeping the unit of the head for later. */
    static int32_t taken[PS2_GROUP_MAX_MEMBERS + 2];
    float plain = 0.0f, reserved = 0.0f;
    int32_t head = -1;
    int plain_count = 0, reserved_count = 0, n = 0, first = 1, keep;
    memset(taken, 0, sizeof taken);
    for (int i = 0; i < self->count; ++i) {
        const ps2_group_task_t *slot = &self->tasks[i];
        const ps2_object_t *o;
        float at[3];
        int32_t id;
        if (!slot->valid || !slot->used)
            continue;
        id = slot_choose(slot, group, view, taken, n);
        if (id == -1 || (o = ps2_func_332E60(view->registry, id)) == NULL)
            continue;
        unit_position(o, at);
        at[1] = slot->goal[1];
        taken[n++] = id;
        plain += distance3(slot->goal, at);
        if (head == -1)
            head = id;
        ++plain_count;
    }
    /* taken[0] is still the unit of the head; the rest is counted again. */
    n = 1;
    for (int i = 0; i < self->count; ++i) {
        const ps2_group_task_t *slot = &self->tasks[i];
        const ps2_object_t *o;
        float at[3];
        int32_t id;
        if (!slot->valid || !slot->used)
            continue;
        id = slot_choose(slot, group, view, taken, n);
        if (id == -1 || (o = ps2_func_332E60(view->registry, id)) == NULL)
            continue;
        unit_position(o, at);
        at[1] = slot->goal[1];
        reserved += distance3(slot->goal, at);
        if (first) {
            first = 0;
            taken[0] = id;
        } else
            taken[n++] = id;
        ++reserved_count;
    }
    keep = !(plain < reserved || reserved_count < plain_count);
    first = keep;
    n = keep ? 1 : 0;
    if (keep)
        taken[0] = head;
    for (int i = 0; i < self->count; ++i) {
        ps2_group_task_t *slot = &self->tasks[i];
        if (!slot->valid || !slot->used)
            continue;
        slot->id = slot_choose(slot, group, view, taken, n);
        if (slot->id == -1)
            continue;
        slot->assigned = 1;
        if (first) {
            first = 0;
            taken[0] = slot->id;
        } else
            taken[n++] = slot->id;
    }
}

void ps2_func_1B2FE0(ps2_group_task_list_t *self, ps2_group_t *group, const ps2_group_view_t *view,
                     const ps2_group_task_list_t *previous) {
    static int32_t taken[PS2_GROUP_MAX_MEMBERS * 2];
    int n = 0;
    if (previous == NULL || self->type == 1 || self->type == 4 || previous->type != 1)
        return;
    if (self->cols == 0 || self->placed % self->cols != 0) {
        ps2_func_1B3270(self, group, view);
        return;
    }
    memset(taken, 0, sizeof taken);
    for (int row = 0; row < self->rows; ++row) {
        const int cols = self->cols;
        int step = cols % 2 == 0 ? 1 : -1;
        int at = cols / 2 + row * cols - (cols % 2 == 0), same = 0;
        for (int done = 0; done < cols; ++done) {
            ps2_group_task_t *slot;
            if (done > 0) {
                /* the original steps from the centre without moving it */
                int next = at + step;
                if (cols * (row + 1) - 1 < next || next < cols * row)
                    break;
                slot = &self->tasks[next];
            } else
                slot = &self->tasks[at];
            if (n >= (int)(sizeof taken / sizeof taken[0]) || slot >= self->tasks + self->capacity)
                return;
            slot->id = slot_choose(slot, group, view, taken, n);
            slot->assigned = 1;
            taken[n++] = slot->id;
            if (done > 0) {
                step = -step;
                if (++same > 1) {
                    step += step < 1 ? -1 : 1;
                    same = 0;
                }
            }
        }
    }
}

void ps2_func_1B3910(ps2_group_task_list_t *self, ps2_group_t *group,
                     const ps2_group_view_t *view) {
    static int32_t taken[PS2_GROUP_MAX_MEMBERS * 2];
    int n = 0;
    for (int i = 0; i < self->count; ++i) {
        ps2_group_task_t *slot = &self->tasks[i];
        const ps2_object_t *o;
        int32_t id, old;
        if (!slot->used)
            continue;
        o = ps2_func_332E60(view->registry, slot->id);
        if (slot->id != -1 && o != NULL && o->hitpoints >= 1.0f)
            continue;
        id = ps2_func_1B8FF0(group, view, slot->goal, slot->kind, taken, n, self, slot->line);
        if (id == -1) {
            slot->id = -1;
            slot->assigned = 0;
            continue;
        }
        old = ps2_func_1B12B0(self, id);
        if (old >= 0) {
            self->tasks[old].id = -1;
            self->tasks[old].assigned = 0;
        }
        slot->id = id;
        slot->assigned = 1;
        if (n < (int)(sizeof taken / sizeof taken[0]))
            taken[n++] = id;
    }
}

/* ---- places on the map --------------------------------------------------- */

float ps2_func_1DAC10(const ps2_group_t *self, float step, const float reference[3],
                      const float direction[3], int limited) {
    float angle = 0.0f, cross[3], scratch[3];
    (void)ps2_func_3154A0(direction, reference, &angle);
    if (limited == 1 && self->f9C * step < angle)
        angle = self->f9C * step;
    (void)ps2_func_3151E0(cross, direction, reference, scratch);
    return cross[1] > 0.0f ? -angle : angle;
}

static void slot_place(ps2_group_task_list_t *self, const ps2_group_view_t *view,
                       const float matrix[12], const float base[3], int32_t index, int mode) {
    ps2_group_task_t *slot;
    float offset[3];
    if (index < 0 || index >= self->count)
        return;
    slot = &self->tasks[index];
    if (slot->valid)
        return;
    copy3(offset, slot->offset);
    if (mode < 2)
        (void)ps2_func_1D8000(offset, matrix, slot->offset);
    for (int i = 0; i < 3; ++i)
        slot->position[i] = slot->goal[i] = base[i] + offset[i];
    slot->valid = 1;
    slot->time = view->registry->timestamp;
    ps2_func_1B0780(view, slot->position);
    ps2_func_1B0780(view, slot->goal);
}

int ps2_func_1B3AC0(ps2_group_task_list_t *self, ps2_group_t *group, const ps2_group_view_t *view,
                    int *reassigned, int mirrored) {
    float reference[3] = {self->backwards ? -1.0f : 1.0f, 0.0f, 0.0f};
    float matrix[12], angle, before, step;
    int turned;
    *reassigned = 0;
    if (self->count == 0)
        return 1;
    if (view->motion == NULL || ps2_func_333EB0(view->motion->game_world, &step) < 0)
        return formation_error("unbound world of a formation");
    angle = ps2_func_1DAC10(group, step, reference, group->forward, 0);
    before = ps2_func_1DAC10(group, step, reference, self->direction, 0);
    turned = HALF_PI < fabsf(angle - before) && group->buckets.count < 2;
    if (ps2_func_1D7ED0(matrix, group->up, angle, view->motion->half_sine) < 0)
        return formation_error("invalid direction of a group");
    copy3(self->direction, group->forward);
    for (size_t i = 0; i < self->capacity; ++i)
        self->tasks[i].valid = 0;
    self->placed = 0;
    if (self->mode == 0) {
        for (int line = 0; line < self->line_count && self->placed < (int32_t)self->capacity;
             ++line) {
            float distance = 0.0f, base[3], forward[3], right[3];
            const ps2_group_line_t *row = &self->lines[line];
            if (line > 0 && (distance = row->distance) <= 0.0f)
                distance = (float)line * group->spacing;
            if (!ps2_func_1B5440(&group->trail, distance, base, forward, right))
                for (int i = 0; i < 3; ++i)
                    base[i] = group->position[i] - distance * group->forward[i];
            for (int i = 0; i < row->count; ++i)
                slot_place(self, view, matrix, base, line_get(row, i), 0);
            self->placed += row->count;
        }
    } else {
        const float *base = self->mode == 2 ? group->target_position : group->position;
        for (; self->placed < (int32_t)self->capacity; ++self->placed)
            slot_place(self, view, matrix, base, self->placed, self->mode);
    }
    if (turned) {
        ps2_func_1B2F90(self);
        if (mirrored)
            ps2_func_1B2FE0(self, group, view, group->previous);
        else
            ps2_func_1B3270(self, group, view);
        *reassigned = 1;
    }
    return 1;
}

int ps2_func_1B4260(ps2_group_task_list_t *self, const ps2_group_view_t *view) {
    for (int i = 0; i < self->line_count; ++i) {
        ps2_group_line_t *line = &self->lines[i];
        line->speed = FLT_MAX;
        for (int j = 0; j < line->count; ++j) {
            int32_t slot = line_get(line, j);
            float range;
            ps2_object_t *o = slot < 0 || slot >= (int32_t)self->capacity ? NULL :
                ps2_func_332E60(view->registry, self->tasks[slot].id);
            if (o == NULL)
                continue;
            if (view->range_124 == NULL || view->range_124(o, &range) < 0)
                return formation_error("unbound range of a unit");
            if (range < line->speed)
                line->speed = range;
        }
    }
    return 1;
}

/* ---- layouts ------------------------------------------------------------- */

static int bucket_of(const ps2_group_t *group, int kind, ps2_group_bucket_t **out) {
    if (ps2_func_1B6A10(&group->buckets, kind, out) < 0)
        *out = NULL;
    return *out != NULL && (*out)->count > 0;
}

/* Places the formation and gives the places to the units. */
static int formation_finish(ps2_group_task_list_t *self, ps2_group_t *group,
                            const ps2_group_view_t *view, const ps2_group_task_list_t *previous,
                            int mirrored) {
    int reassigned;
    if (ps2_func_1B3AC0(self, group, view, &reassigned, mirrored) < 0)
        return -1;
    if (reassigned)
        return 1;
    ps2_func_1B2F90(self);
    if (mirrored && self->placed >= 1 && previous != NULL)
        ps2_func_1B2FE0(self, group, view, previous);
    else
        ps2_func_1B3270(self, group, view);
    return 1;
}

int ps2_func_1B1300(ps2_group_task_list_t *self, ps2_group_t *group,
                    const ps2_group_view_t *view, int column,
                    const ps2_group_task_list_t *previous, int staggered, int flanks) {
    static int32_t used[PS2_GROUP_MASTER_SLOTS + 1];
    int32_t wide[4] = {0}, deep[4] = {0}, cols = 0, rows = 0, slot = 0;
    int widest = -1, kinds = 0, line = 0, status;
    float width = 0.0f, distance = 0.0f, last = 0.0f;
    ps2_group_bucket_t *b;
    if (group->count < 1)
        return 0;
    for (int k = 0; k < 4; ++k) {
        if (!bucket_of(group, k, &b))
            continue;
        ++kinds;
        if (column)
            ps2_func_1B0840(b->count, &wide[k], &deep[k]);
        else
            ps2_func_1B0990(b->count, &wide[k], &deep[k]);
        if (widest == -1 || width < (float)wide[k] * b->spacing) {
            width = (float)wide[k] * b->spacing;
            widest = k;
        }
    }
    for (int k = 0; kinds > 1 && k < 4; ++k) {
        float own;
        if (k == widest || !bucket_of(group, k, &b))
            continue;
        own = (float)b->count * b->spacing;
        if (own <= width) {
            wide[k] = b->count;
            deep[k] = 1;
            continue;
        }
        deep[k] = ps2_func_123350(ceilf(own / width));
        if (deep[k] < 1)
            deep[k] = 1;
        wide[k] = b->count / deep[k] + (b->count % deep[k] > 0);
        while (wide[k] < wide[k] * deep[k] - b->count && deep[k] > 1)
            --deep[k];
    }
    for (int k = 0; k < 4; ++k) {
        if (cols < wide[k])
            cols = wide[k];
        rows += deep[k];
    }
    if (cols < 1 || rows < 1)
        return 0;
    status = formation_begin(self, cols * rows, rows, column ? 1 : flanks ? 8 : staggered ? 7 : 2, 0);
    if (status <= 0)
        return status;
    self->cols = cols;
    self->rows = rows;
    for (int k = 0; k < 4; ++k) {
        int m;
        float step;
        if (!bucket_of(group, k, &b) || b->unique_count < 1)
            continue;
        m = b->unique_count == 1 ? -1 : 0;
        memset(used, 0, sizeof used);
        step = -b->spacing;
        if (staggered)
            step *= 2.0f;
        if (EPSILON < distance && EPSILON < last && last < b->spacing)
            distance += b->spacing - last;
        for (int row = 0; row < deep[k]; ++row) {
            int n = wide[k];
            float z;
            if (deep[k] > 1 && row == deep[k] - 1)
                n = b->count - (deep[k] - 1) * wide[k];
            if (n < 0 || (size_t)(slot + n) > self->capacity || line >= self->line_capacity)
                return formation_error("invalid size of a formation");
            z = (float)(n >> 1) * step;
            if (staggered)
                z += line % 2 == 0 ? -(step / 4.0f) : step / 4.0f;
            else if (n % 2 == 0)
                z -= step / 2.0f;
            if (ps2_formation_line(&self->lines[line], n, line) < 0)
                return -1;
            self->lines[line].distance = distance;
            for (int i = 0; i < n; ++i, ++slot, z -= step) {
                float offset[3] = {0.0f, 0.0f, z};
                if (flanks) {
                    float open = 2.5f - (float)line / (float)rows;
                    offset[2] = z < 0.0f ? z - open : z + open;
                }
                slot_reset(&self->tasks[slot], offset, view->registry->timestamp, line, k);
                if (m >= 0)
                    self->tasks[slot].master = b->master_ids[m];
                line_set(&self->lines[line], i, slot);
                if (m < 0)
                    continue;
                ++used[m];
                if (b->unique_count != 2 || i < n - 1)
                    ++m;
                if (b->unique_count <= m)
                    m = 0;
                if (b->master_counts[m] <= used[m]) {
                    int next = m + 1 < b->unique_count ? m + 1 : 0;
                    while (next != m && b->master_counts[next] <= used[next])
                        next = next + 1 < b->unique_count ? next + 1 : 0;
                    m = next == m ? -1 : next;
                }
            }
            self->count += n;
            ++line;
            last = staggered ? b->spacing * 2.0f : b->spacing;
            distance += last;
        }
    }
    return formation_finish(self, group, view, previous,
                            !column && previous != NULL && previous->type == 1);
}

int ps2_func_1B1EA0(ps2_group_task_list_t *self, ps2_group_t *group, const ps2_group_view_t *view) {
    static float places[PS2_GROUP_MAX_MEMBERS][3]; /* 5A0C90, 40 in the original */
    const float half = group->spacing / 2.0f;
    float low[3] = {-half, 0.0f, -half}, high[3] = {half, 0.0f, half};
    int status;
    if (group->count < 1)
        return 0;
    status = formation_begin(self, group->count, 0, 4, 1);
    if (status < 0)
        return status;
    for (int k = 3; k >= 0; --k) {
        ps2_group_bucket_t *b;
        if (!bucket_of(group, k, &b))
            continue;
        if ((size_t)(self->count + b->count) > self->capacity &&
            ps2_formation_reserve(self, self->count + b->count) <= 0)
            return -1;
        if (self->count == 0 && b->count == 1) {
            memset(places[0], 0, sizeof places[0]);
            low[0] = low[2] = high[0] = high[2] = 0.0f;
        } else {
            if (self->count > 0) {
                low[0] -= group->spacing;
                low[2] -= group->spacing;
                high[0] += group->spacing;
                high[2] += group->spacing;
            }
            (void)ps2_func_1B4970(group->spacing, b->count, places, 40, low, high);
        }
        for (int i = 0; i < b->count; ++i)
            slot_reset(&self->tasks[self->count + i], places[i], view->registry->timestamp, 0, k);
        self->count += b->count;
    }
    self->cols = self->rows = ps2_func_123350(high[0] - low[0]);
    push_back(self, 0.0f);
    if (lines_by_depth(self) < 0)
        return -1;
    return formation_finish(self, group, view, NULL, 0);
}

int ps2_func_1B22A0(ps2_group_task_list_t *self, ps2_group_t *group, const ps2_group_view_t *view,
                    const ps2_group_attack_layout_t *layout) {
    int reassigned;
    if (group->count < 1 || layout == NULL)
        return 0;
    if (formation_begin(self, layout->count, 0, 6, 2) < 0)
        return -1;
    self->cols = self->rows = -1;
    for (int i = 0; i < layout->count; ++i) {
        const ps2_group_attack_place_t *item = &layout->items[i];
        const ps2_object_t *o = ps2_func_332E60(view->registry, item->id);
        ps2_group_task_t *slot = &self->tasks[i];
        int32_t kind = -1;
        if (o == NULL)
            continue;
        if (ps2_func_1B0AE0(o, NULL, &kind) < 0)
            return -1;
        slot_reset(slot, item->offset, view->registry->timestamp, item->line, kind);
        slot->id = item->id;
        copy3(slot->position, item->position);
        copy3(slot->goal, item->position);
        slot->valid = slot->assigned = 1;
    }
    self->count = layout->count;
    return ps2_func_1B3AC0(self, group, view, &reassigned, 0);
}

/* Common part of 1B2510 and 1B27E0: everybody stays where it is. */
static int formation_as_they_stand(ps2_group_task_list_t *self, ps2_group_t *group,
                                   const ps2_group_view_t *view, int type, int mode) {
    if (group->count < 1)
        return 0;
    if (formation_begin(self, group->count, 0, type, mode) < 0)
        return -1;
    self->cols = self->rows = -1;
    for (int i = 0; i < group->count; ++i) {
        const ps2_object_t *o = ps2_func_332E60(view->registry, group->ids[i]);
        ps2_group_task_t *slot = &self->tasks[i];
        float at[3], offset[3];
        int32_t kind = -1;
        if (o == NULL)
            continue;
        if (ps2_func_1B0AE0(o, NULL, &kind) < 0)
            return -1;
        unit_position(o, at);
        for (int j = 0; j < 3; ++j)
            offset[j] = at[j] - group->position[j];
        slot_reset(slot, offset, view->registry->timestamp, 0, kind);
        slot->id = group->ids[i];
        copy3(slot->position, at);
        copy3(slot->goal, at);
        slot->valid = slot->assigned = 1;
    }
    self->count = group->count;
    return 1;
}

int ps2_func_1B2510(ps2_group_task_list_t *self, ps2_group_t *group, const ps2_group_view_t *view) {
    int status = formation_as_they_stand(self, group, view, 0, 3);
    if (status <= 0)
        return status;
    clamp_offsets(self, 5.0f);
    if (group->permanent == 1)
        group->flags &= ~(uint32_t)PS2_GROUP_NEW_DIRECTION;
    return 1;
}

int ps2_func_1B27E0(ps2_group_task_list_t *self, ps2_group_t *group, const ps2_group_view_t *view) {
    int status = formation_as_they_stand(self, group, view, 5, 1);
    if (status <= 0)
        return status;
    push_back(self, 0.5f);
    clamp_offsets(self, 5.0f);
    return 1;
}

int ps2_func_1B2AA0(ps2_group_task_list_t *self, ps2_group_t *group, const ps2_group_view_t *view) {
    const float step = -group->spacing;
    ps2_group_bucket_t *b = NULL;
    int lines = 0, slot = 0, used = 0;
    if (group->count < 1)
        return 0;
    for (int left = group->count; left > 0; left -= lines)
        ++lines;
    if (formation_begin(self, lines * lines, lines, 3, 0) < 0)
        return -1;
    self->cols = self->rows = lines;
    for (int line = 0; line < lines; ++line) {
        int n = lines > 1 && line == lines - 1 ? group->count - slot : line + 1;
        float z = (float)(n >> 1) * step;
        if (ps2_formation_line(&self->lines[line], n, line) < 0)
            return -1;
        if (n % 2 == 0)
            z -= step / 2.0f;
        for (int i = 0; i < n; ++i, ++slot, ++used, z -= step) {
            const float offset[3] = {0.0f, 0.0f, z};
            if (b == NULL || b->count <= used) {
                int kind = b != NULL ? b->kind + 1 : 0;
                used = 0;
                for (b = NULL; kind < 4 && !bucket_of(group, kind, &b); ++kind)
                    b = NULL;
            }
            slot_reset(&self->tasks[slot], offset, view->registry->timestamp, line,
                       b != NULL ? b->kind : -1);
            line_set(&self->lines[line], i, slot);
        }
    }
    self->count = group->count;
    return formation_finish(self, group, view, NULL, 0);
}
