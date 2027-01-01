/* Groups of units, original 1AFB70..1C0A00 of AGE2.ELF, and the commands that
 * make them, 1A0660 and 333930. */
#include "ps2_group_order.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ps2_combat.h"
#include "ps2_math.h"
#include "ps2_random.h"
#include "ps2_tribe.h"

#define EPSILON 0x1.ad7f2ap-24f       /* 4E2824 */
#define QUARTER_PI 0.7853982f         /* 4E28B0 */
#define CATCH_UP 1.2f                 /* 4E28B8 */

/* Tactical words of every player, written by 202120 and by nobody else:
 * +28, +2C and +34. +30 is 1 (split by distance) and +38 is 0. */
#define LINE_DISTANCE 10.0f
#define COLUMN_DISTANCE 3.0f
#define CLUSTER_DISTANCE 7.0f

#define TRY(call) do { if ((call) < 0) return -1; } while (0)

static int order_error(const char *message) {
    fprintf(stderr, "ps2_group_order: %s\n", message);
    return -1;
}

/* ---- units -------------------------------------------------------------- */

static ps2_object_t *unit_of(const ps2_group_view_t *view, int32_t id) {
    return ps2_func_332E60(view->registry, id);
}

static ps2_object_t *member_of(const ps2_group_t *self, const ps2_group_view_t *view, int index) {
    return unit_of(view, self->ids[index]);
}

static void unit_position(const ps2_object_t *o, float out[3]) { /* vt+220 */
    out[0] = o->f90;
    out[1] = o->f94;
    out[2] = o->f98;
}

static float flat_distance(const float a[3], const float b[3]) {
    const float x = a[0] - b[0], z = a[2] - b[2];
    return sqrtf(z * z + x * x);
}

static float length3(const float v[3]) {
    return sqrtf(v[2] * v[2] + (v[0] * v[0] + v[1] * v[1]));
}

static int unit_state(const ps2_object_t *o, ps2_behavior_state_t **state) { /* vt+164 */
    ps2_behavior_slot_t *slot = NULL;
    *state = NULL;
    if (o->vtable == NULL || o->vtable->get_behavior == NULL)
        return order_error("unit without vt+164");
    TRY(o->vtable->get_behavior(o, &slot));
    if (slot != NULL)
        *state = slot->state;
    return 1;
}

static int unit_speed(const ps2_object_t *o, float *speed) { /* vt+114 */
    return o->vtable != NULL && o->vtable->speed != NULL
               ? o->vtable->speed(o, speed) : order_error("unit without vt+114");
}

static int unit_moving(const ps2_object_t *o) { /* vt+270 */
    return o->vtable != NULL && o->vtable->is_moving != NULL
               ? o->vtable->is_moving(o) : order_error("unit without vt+270");
}

static ps2_path_world_view_t *world_of(const ps2_group_view_t *view) {
    return view->motion->game_world;
}

static int unit_halt(ps2_object_t *o, const ps2_group_view_t *view) { /* vt+274 */
    if (o->vtable == NULL || o->vtable->stop_motion == NULL)
        return order_error("unit without vt+274");
    return o->vtable->stop_motion(o, world_of(view)->pools);
}

static int unit_stand(ps2_object_t *o, const ps2_group_view_t *view) {
    return view->ops->stand(view->ops->context, o);
}

static int unit_order(ps2_object_t *o, const ps2_group_view_t *view, ps2_object_t *target,
                      int32_t kind, float x, float y, float z) {
    return view->ops->order(view->ops->context, o, target, kind, x, y, z);
}

static int order_to_target(ps2_object_t *o, const ps2_group_view_t *view, ps2_object_t *target) {
    return unit_order(o, view, target, -1, target->x, target->y, target->z);
}

static int bound(const ps2_group_view_t *view) {
    const ps2_object_motion_tick_view_t *m = view != NULL ? view->motion : NULL;
    if (view == NULL || view->registry == NULL || view->sentinel == NULL ||
        view->range_124 == NULL || view->leave_group == NULL || view->ops == NULL ||
        m == NULL || m->game_world == NULL || m->point == NULL || m->point->workspace == NULL)
        return order_error("unbound world of the groups");
    return 1;
}

int ps2_func_1DF970(ps2_object_t *self, ps2_path_world_view_t *world, float range,
                    ps2_path_node_t *node, int32_t target, int32_t type) {
    if (node == NULL)
        return 0;
    if (self->fB8 != NULL)
        TRY(ps2_func_1FCD90(world, self->fB8));
    if (self->fB4 == NULL) {
        self->fB4 = ps2_func_1FC4F0(world->pools);
        if (self->fB4 == NULL)
            return 0;
    } else
        TRY(ps2_func_1FCD90(world, self->fB4));
    self->fB4->f25 = (uint8_t)type;
    if (type != 0)
        return ps2_func_1FCF40(world, self->fB4, node, range, target) < 0 ? -1 : 1;
    TRY(ps2_func_1FCFD0(world, self->fB4, node));
    self->fB4->f14 = range;
    self->fB4->f18 = target;
    return 1;
}

int ps2_func_1DFA60(ps2_object_t *self, ps2_path_world_view_t *world, float range,
                    ps2_path_node_t *node, int32_t target, int32_t type) {
    ps2_path_chain_t *base = NULL;
    if (node == NULL || (int8_t)node->f20 < 2)
        return 0;
    if (self->fB8 == NULL) {
        self->fB8 = ps2_func_1FC4F0(world->pools);
        if (self->fB8 == NULL)
            return 0;
    } else
        TRY(ps2_func_1FCD90(world, self->fB8));
    if (type != 2) {
        ps2_path_node_t *ends = ps2_func_333500(world);
        if (ends != NULL) {
            float point[3];
            TRY(ps2_func_1FD4E0(point, node, 0));
            TRY(ps2_func_1FD540(ends, point));
            TRY(ps2_func_1FD4E0(point, node, (int8_t)node->f20 - 1));
            TRY(ps2_func_1FD630(ends, point));
            ends->f14 = world->timestamp;
            base = ps2_func_1FC4F0(world->pools);
            if (base == NULL)
                /* The original frees the route itself here, and uses it below. */
                TRY(ps2_func_333660(world, ends));
            else {
                base->f25 = 2;
                TRY(ps2_func_1FCFD0(world, base, ends));
                base->f14 = range;
                base->f18 = target;
            }
        }
    }
    TRY(ps2_func_1FCF40(world, self->fB8, node, range, target));
    self->fB8->f25 = (uint8_t)type;
    if (base != NULL)
        TRY(ps2_func_1FD030(self->fB8, base, 1));
    return 1;
}

int ps2_func_1DFC00(ps2_object_t *self, ps2_path_world_view_t *world) {
    if (self->vtable == NULL || self->vtable->stop_motion == NULL)
        return order_error("unit without vt+274");
    TRY(self->vtable->stop_motion(self, world->pools));
    return self->fB4 != NULL && ps2_func_1FCD90(world, self->fB4) < 0 ? -1 : 1;
}

/* ---- members ------------------------------------------------------------ */

static void member_reset(ps2_group_member_t *m) {
    memset(m, 0, sizeof *m);
    m->words[0] = UINT32_MAX;         /* path */
    m->f25 = UINT8_MAX;
}

/* Words of a member: 0 path, 1..3 destination, 4 time left, 5 distance left,
 * 6..8 last position. */
static float member_float(const ps2_group_member_t *m, int word) {
    float value;
    memcpy(&value, &m->words[word], sizeof value);
    return value;
}

static void member_set(ps2_group_member_t *m, int word, float value) {
    memcpy(&m->words[word], &value, sizeof value);
}

static void member_set3(ps2_group_member_t *m, int word, const float value[3]) {
    memcpy(&m->words[word], value, 3 * sizeof *value);
}

int ps2_func_1C0490(ps2_group_t *self, int32_t count) {
    int32_t *ids;
    ps2_group_member_t *members;
    float *away;
    if (count < 1 || (size_t)count <= self->capacity)
        return 0;
    ids = malloc((size_t)count * sizeof *ids);
    members = malloc((size_t)count * sizeof *members);
    away = malloc((size_t)count * sizeof *away);
    if (ids == NULL || members == NULL || away == NULL) {
        free(ids);
        free(members);
        free(away);
        return order_error("no memory for the members of a group");
    }
    for (int32_t i = 0; i < count; ++i) {
        ids[i] = i < self->count ? self->ids[i] : -1;
        away[i] = i < self->count ? self->away[i] : FLT_MAX;
        if (i < self->count)
            members[i] = self->members[i];
        else
            member_reset(&members[i]);
    }
    free(self->ids);
    free(self->members);
    free(self->away);
    self->ids = ids;
    self->members = members;
    self->away = away;
    self->capacity = (size_t)count;
    return 1;
}

static int bucket_measure(ps2_group_bucket_t *self, const ps2_group_view_t *view) { /* 1B6040 */
    float widest = 0.0f;
    if (self->count < 1)
        return 1;
    self->range = 0.0f;
    for (int i = 0; i < self->count; ++i) {
        ps2_object_t *o = unit_of(view, self->ids[i]);
        const float radius = ps2_func_1B0D50(o);
        if (o != NULL) {
            float range;
            TRY(view->range_124(o, &range));
            if (self->range < range)
                self->range = range;
        }
        if (i == 0 || widest < radius)
            widest = radius;
    }
    self->spacing = widest * 2.0f;
    return 1;
}

static int bucket_add(ps2_group_bucket_t *self, const ps2_group_view_t *view, int32_t id) { /* 1B5D40 */
    const ps2_object_t *o = unit_of(view, id);
    float width;
    if (o == NULL)
        return 0;
    if ((size_t)self->count >= self->capacity) {
        const size_t capacity = self->capacity == 0 ? 0x10 : self->capacity + 8;
        int32_t *ids = realloc(self->ids, capacity * sizeof *ids);
        if (ids == NULL)
            return order_error("no memory for a kind of units");
        self->ids = ids;
        self->capacity = capacity;
    }
    width = ps2_func_1B0D50(o) * 2.0f;
    if (self->spacing < width)
        self->spacing = width;
    self->ids[self->count++] = id;
    return ps2_func_1B64E0(self, view) < 0 ? -1 : 1;
}

static ps2_group_bucket_t *bucket_remove(ps2_group_buckets_t *self, ps2_group_bucket_t *bucket) {
    ps2_group_bucket_t *next = bucket->next;
    bucket->prev->next = next;
    next->prev = bucket->prev;
    free(bucket->ids);
    free(bucket);
    --self->count;
    return next;
}

int ps2_func_1B6710(ps2_group_buckets_t *self, const ps2_group_view_t *view, int32_t id,
                    int32_t target) {
    const ps2_object_t *o = unit_of(view, id);
    ps2_group_bucket_t *bucket;
    int32_t kind;
    if (o == NULL)
        return 0;
    TRY(ps2_func_1B0AE0(o, unit_of(view, target), &kind));
    if (kind == -1)
        return 0;
    TRY(ps2_func_1B6A10(self, kind, &bucket));
    if (bucket != NULL)
        return bucket_add(bucket, view, id);
    bucket = calloc(1, sizeof *bucket);
    if (bucket == NULL)
        return order_error("no memory for a kind of units");
    bucket->next = &self->sentinel;
    bucket->prev = self->sentinel.prev;
    self->sentinel.prev->next = bucket;
    self->sentinel.prev = bucket;
    ++self->count;
    bucket->kind = kind;
    if (bucket_add(bucket, view, id) < 0) {
        if (bucket->count < 1)
            bucket_remove(self, bucket);
        return -1;
    }
    return 1;
}

static void buckets_drop_empty(ps2_group_buckets_t *self) { /* 1B6920 */
    ps2_group_bucket_t *bucket = self->sentinel.next;
    while (bucket != &self->sentinel)
        bucket = bucket->count < 1 ? bucket_remove(self, bucket) : bucket->next;
}

int ps2_func_1B86F0(ps2_group_t *self, const ps2_group_view_t *view, int32_t id, int32_t target) {
    ps2_object_t *o = unit_of(view, id);
    int32_t kind;
    float width;
    if (o == NULL)
        return 0;
    TRY(ps2_func_1B0AE0(o, NULL, &kind));
    if (kind == -1)
        return 0;
    if (ps2_func_1C0440(self, id) >= 0)
        return 1;
    if (self->count >= PS2_GROUP_MAX_MEMBERS)
        return 0;
    TRY(ps2_group_leave(view, o));
    if ((size_t)self->count >= self->capacity)
        TRY(ps2_func_1C0490(self, self->capacity == 0 ? 0x10 : (int32_t)self->capacity + 8));
    o->f64 = self->id;
    self->ids[self->count] = id;
    member_reset(&self->members[self->count]);
    ++self->count;
    if (ps2_func_1B6710(&self->buckets, view, id, target) < 0) {
        (void)ps2_group_leave(view, o); /* DC: not a member without its kind */
        return -1;
    }
    width = ps2_func_1B0D50(o) * 2.0f;
    if (self->spacing < width)
        self->spacing = width;
    self->flags |= PS2_GROUP_MEMBERS_CHANGED;
    return 1;
}

int ps2_group_leave(const ps2_group_view_t *view, ps2_object_t *object) {
    ps2_group_t *group;
    if (object->f64 == -1)
        return 1;
    TRY(ps2_func_333B30(view, object->f64, &group));
    return group != NULL && ps2_func_1B8910(group, view, object->id) < 0 ? -1 : 1;
}

/* 1 when the unit does nothing of its own. */
int ps2_func_1B9220(const ps2_group_view_t *view, int32_t id) {
    const ps2_object_t *o = unit_of(view, id);
    ps2_behavior_state_t *state;
    uint8_t activity;
    if (o == NULL)
        return 0;
    if (o->vtable == NULL || o->vtable->get_action_state == NULL)
        return order_error("unit without vt+14C");
    TRY(o->vtable->get_action_state(o, &activity));
    if (activity != 0 && activity != 1 && activity != 2 && activity != 3 && activity != 0xD &&
        activity != 0xE)
        return 0;
    TRY(unit_state(o, &state));
    return state == NULL || ps2_func_1471A0(state) == -1;
}

/* A unit that was walking with the group and has nothing else to do. */
static int member_dismiss(ps2_object_t *o, const ps2_group_view_t *view) {
    int moving, calm;
    o->f64 = -1;
    TRY(moving = unit_moving(o));
    if (moving != 1)
        return 1;
    TRY(calm = ps2_func_1B9220(view, o->id));
    if (calm != 1)
        return 1;
    TRY(unit_halt(o, view));
    return unit_stand(o, view) < 0 ? -1 : 1;
}

int ps2_func_1B8AB0(ps2_group_t *self, const ps2_group_view_t *view) {
    for (int i = 0; i < self->count; ++i) {
        ps2_object_t *o = member_of(self, view, i);
        if (o != NULL && o->f64 == self->id)
            TRY(member_dismiss(o, view));
        TRY(ps2_func_1B6830(&self->buckets, view, self->ids[i]));
        self->ids[i] = -1;
        member_reset(&self->members[i]);
    }
    self->count = 0;
    self->flags |= PS2_GROUP_MEMBERS_CHANGED | PS2_GROUP_DISBANDED;
    return 1;
}

int ps2_func_1B8D20(const ps2_group_t *self, const ps2_group_view_t *view) {
    for (int i = 0; i < self->count; ++i) {
        const ps2_object_t *o = member_of(self, view, i);
        int16_t c;
        if (o == NULL)
            continue;
        c = o->master->unit_class;
        if (c != 4 && c != 0x3A && c != 0x15 && c != 2 && c != 0x14 && c != 0x16 && c != 0x35)
            return 0;
    }
    return 1;
}

/* ---- life --------------------------------------------------------------- */

static void clear_target(ps2_group_t *self) {
    self->target = self->target_kind = -1;
    memset(self->target_position, 0, sizeof self->target_position);
    self->target_range = self->target_radius = 0.0f;
}

static int set_target(ps2_group_t *self, const ps2_object_t *target, float range) {
    const float x = target->master->size_x, y = target->master->size_y;
    self->target = target->id;
    self->target_kind = 1;
    unit_position(target, self->target_position);
    self->target_range = range;
    self->target_radius = sqrtf(y * y + x * x);
    return 1;
}

static void idle_restart(ps2_group_t *self) { /* 1C0850 */
    self->idle_ms = (int32_t)((uint32_t)ps2_func_1AAB30() % 0x2EEu);
}

ps2_group_t *ps2_group_create(ps2_group_view_t *view) {
    ps2_group_t *self;
    int used = 0;
    if (bound(view) < 0)
        return NULL;
    for (const ps2_group_t *g = view->sentinel->next; g != view->sentinel; g = g->next)
        ++used;
    if (used >= PS2_GROUP_LIMIT)
        return NULL;
    self = calloc(1, sizeof *self);
    if (self == NULL) {
        (void)order_error("no memory for a group");
        return NULL;
    }
    ps2_group_motion_init(self);
    self->motion_gate_70 = ps2_func_1D8FD0;
    self->fA8 = ps2_func_1FC4F0(world_of(view)->pools);
    if (self->fA8 == NULL) {
        free(self);
        return NULL;
    }
    self->buckets.sentinel.next = self->buckets.sentinel.prev = &self->buckets.sentinel;
    self->player = self->stance = -1;
    self->order = -1;
    self->command = -1;
    clear_target(self);
    self->flags = PS2_GROUP_NEW_DIRECTION;
    idle_restart(self);
    self->next = view->sentinel;
    self->prev = view->sentinel->prev;
    view->sentinel->prev->next = self;
    view->sentinel->prev = self;
    self->id = view->next_id++;
    return self;
}

void ps2_group_release(ps2_group_t *self, const ps2_group_view_t *view) {
    ps2_group_bucket_t *bucket = self->buckets.sentinel.next;
    if (self->next != NULL) {
        self->prev->next = self->next;
        self->next->prev = self->prev;
    }
    ps2_func_1B5A30(&self->trail);
    while (bucket != &self->buckets.sentinel)
        bucket = bucket_remove(&self->buckets, bucket);
    free(self->ids);
    free(self->members);
    free(self->away);
    free(self->siblings);
    free(self->waypoints);
    free(self->layout.items);
    if (self->previous != NULL)
        ps2_formation_free(self->previous);
    if (self->tasks != NULL)
        ps2_formation_free(self->tasks);
    if (self->fA8 != NULL)
        (void)ps2_func_1FC610(world_of(view), self->fA8);
    free(self);
}

int ps2_group_destroy(ps2_group_t *self, const ps2_group_view_t *view) {
    int result = 1;
    for (int i = 0; i < self->count && result > 0; ++i) {
        ps2_object_t *o = member_of(self, view, i);
        if (o != NULL && o->f64 == self->id)
            result = member_dismiss(o, view);
    }
    ps2_group_release(self, view);
    return result < 0 ? -1 : 1;
}

/* ---- formation ---------------------------------------------------------- */

/* 1B7360: the stance of most of the members becomes the one of all. */
static int adopt_formation(ps2_group_t *self, const ps2_group_view_t *view, int set_stance,
                           int32_t type) {
    int votes[4] = {0, 0, 0, 0}, best = 0;
    ps2_behavior_state_t *state;
    for (int i = 0; i < self->count; ++i) {
        const ps2_object_t *o = member_of(self, view, i);
        if (o == NULL)
            continue;
        TRY(unit_state(o, &state));
        if (state != NULL && state->f2E < 4)
            ++votes[state->f2E];
    }
    for (int i = 1; i < 4; ++i)
        if (votes[best] < votes[i])
            best = i;
    self->stance = (int16_t)best;
    for (int i = 0; i < self->count; ++i) {
        const ps2_object_t *o = member_of(self, view, i);
        if (o == NULL)
            continue;
        TRY(unit_state(o, &state));
        if (state == NULL)
            continue;
        state->f30 = (uint8_t)type;
        if (set_stance)
            TRY(ps2_func_14C7F0(state, (uint8_t)best, view->ops->behavior_vt5C));
    }
    return 1;
}

static int default_formation(ps2_group_t *self, const ps2_group_view_t *view) { /* 1B98F0 */
    self->permanent = 0;
    self->type = 0;
    TRY(ps2_func_1B9930(self, view, -1));
    return adopt_formation(self, view, 1, self->type);
}

int ps2_func_1B9890(ps2_group_t *self, const ps2_group_view_t *view, int32_t type) {
    if (type == 1 || type == 2)
        return default_formation(self, view);
    self->type = type;
    TRY(ps2_func_1B9930(self, view, type));
    return adopt_formation(self, view, 1, type);
}

/* The formation most of the members had, when it is one the player chose. */
int ps2_func_1B7690(ps2_group_t *self, const ps2_group_view_t *view) {
    int votes[9] = {0}, best = 0;
    ps2_behavior_state_t *state;
    for (int i = 0; i < self->count; ++i) {
        const ps2_object_t *o = member_of(self, view, i);
        if (o == NULL)
            continue;
        TRY(unit_state(o, &state));
        if (state != NULL && state->f30 < 9)
            ++votes[state->f30];
    }
    for (int i = 1; i < 9; ++i)
        if (votes[best] < votes[i])
            best = i;
    if (best >= 3)
        return ps2_func_1B9890(self, view, best);
    return default_formation(self, view); /* it writes +30 = 0 in all of them */
}

static int patrolling(const ps2_group_t *self, const ps2_group_view_t *view) { /* 1BBF40 */
    ps2_path_node_t *node;
    TRY(ps2_func_1D91D0(self, view, &node));
    return node != NULL && (node->f18 & 1u) != 0;
}

/* Column or line, by how far the end of the route is. */
static int automatic_formation(const ps2_group_t *self, const ps2_group_view_t *view) {
    ps2_path_node_t *node;
    int type = 2;
    if (self->fA8 == NULL)
        return order_error("group without a route");
    TRY(ps2_func_3334A0(world_of(view), ps2_func_1FCE00(self->fA8), &node));
    if (node == NULL)
        node = self->fA8->node;
    if (node != NULL) {
        const float *end = (int8_t)node->f20 < 2 ? view->motion->fallback_point
                                               : node->vectors[(int8_t)node->f20 - 1];
        const int column = self->tasks->type == 1;
        float distance, near = COLUMN_DISTANCE;
        int last, patrol = 0;
        if (end == NULL)
            return order_error("missing last point of a route");
        distance = flat_distance(end, self->position);
        if (self->target != -1)
            near += self->target_range + self->target_radius;
        TRY(last = ps2_func_1D9250(self, view));
        if (last == 1)
            TRY(patrol = patrolling(self, view));
        if (last != 1 || patrol)
            type = 1;
        else if ((!column || near <= distance) && (column || LINE_DISTANCE <= distance) &&
                 LINE_DISTANCE < distance && near < distance)
            type = 1;
    }
    if (self->flags & PS2_GROUP_FLAG_4)
        type = 2;
    return ps2_func_1B8D20(self, view) == 1 ? 0 : type;
}

int ps2_func_1B9930(ps2_group_t *self, const ps2_group_view_t *view, int32_t type) {
    const int chosen = type != -1;
    ps2_group_task_list_t *f;
    int computed = 0, reassigned = 0, result = 1;
    if (self->count < 1)
        return 1;
    if (self->tasks == NULL && (self->tasks = ps2_formation_create()) == NULL)
        return -1;
    if (!chosen) {
        type = self->type;
        if (type == -1 || type == 0)
            TRY(type = automatic_formation(self, view));
    }
    if (type != self->tasks->type || chosen) {
        if (self->previous != NULL)
            ps2_formation_free(self->previous);
        self->previous = self->tasks;
        self->tasks = ps2_formation_create();
        if (self->tasks == NULL)
            return -1;
    }
    f = self->tasks;
    if (f->type != type || self->count != f->count)
        switch (type) {
        case 0: result = ps2_func_1B2510(f, self, view); break;
        case 1:
            result = ps2_func_1B1300(f, self, view, 1, self->previous, 0, 0);
            computed = 1;
            break;
        case 2:
        case 7:
        case 8:
            result = ps2_func_1B1300(f, self, view, 0, self->previous, type == 7, type == 8);
            computed = 1;
            break;
        case 3: result = ps2_func_1B2AA0(f, self, view); computed = 1; break;
        case 4: result = ps2_func_1B1EA0(f, self, view); computed = 1; break;
        case 5: result = ps2_func_1B27E0(f, self, view); break;
        default: break;
        }
    if (result < 0)
        return -1;
    if (!computed)
        TRY(ps2_func_1B3AC0(f, self, view, &reassigned, 0));
    return 1;
}

/* ---- measures ----------------------------------------------------------- */

static int member_drop(ps2_group_t *self, const ps2_group_view_t *view, int *index,
                       ps2_object_t *o) {
    int dropped;
    TRY(dropped = ps2_func_1B8910(self, view, self->ids[*index]));
    if (dropped == 1) {
        if (o != NULL)
            TRY(unit_halt(o, view));
        --*index;
    }
    return 1;
}

/* Drops the members that are gone and measures the rest. With far == 1, or
 * when the owner is not a computer, also those lost at more than 20 tiles. */
int ps2_func_1B9F40(ps2_group_t *self, const ps2_group_view_t *view, int far) {
    float slowest = 0.0f, step;
    int counted = 0, attacked = 0;
    TRY(ps2_func_333EB0(world_of(view), &step));
    memset(self->centre, 0, sizeof self->centre);
    self->height = self->radius = self->inner_radius = self->spacing = 0.0f;
    self->min_range = self->min_ranged = self->max_range = self->f120 = self->length = 0.0f;
    /* +2E8 and +3B4, the enemies in sight, are only read by permanent groups. */
    for (int i = 0; i < self->count; ++i) {
        ps2_object_t *o = member_of(self, view, i);
        ps2_behavior_state_t *state = NULL;
        float position[3], radius, speed, range;
        if (o != NULL)
            TRY(unit_state(o, &state));
        if (o == NULL || state == NULL || o->hitpoints < 1.0f || o->owner->number != self->player) {
            TRY(member_drop(self, view, &i, o));
            continue;
        }
        unit_position(o, position);
        if ((far == 1 || o->owner->resource_f00 == 0) && self->tasks != NULL) {
            const int32_t place = ps2_func_1B12B0(self->tasks, self->ids[i]);
            if (place >= 0 && 20.0f < flat_distance(position, self->tasks->tasks[place].goal)) {
                TRY(member_drop(self, view, &i, o));
                continue;
            }
        }
        ++counted;
        for (int k = 0; k < 3; ++k)
            self->centre[k] += position[k];
        radius = ps2_func_1B0D50(o);
        self->length += radius;
        if (i == 0 || self->radius < radius)
            self->radius = radius;
        if (i == 0 || radius < self->inner_radius)
            self->inner_radius = radius;
        TRY(unit_speed(o, &speed));
        if (i == 0 || speed < slowest)
            slowest = speed;
        TRY(view->range_124(o, &range));
        if (i == 0 || range < self->min_range)
            self->min_range = range;
        if (i == 0 || self->max_range < range)
            self->max_range = range;
        if (0.0f < range && (i == 0 || range < self->min_ranged))
            self->min_ranged = range;
        if (0.0f < range && (i == 0 || range < self->f120))
            self->f120 = range;
        if (ps2_func_26AD20(o, 0x10))
            attacked = 1;
        if (ps2_func_1471A0(state) == 600)
            self->away[i] = 0.0f;
        else
            self->away[i] += step;
        if (o->f1C != NULL)
            TRY(unit_halt(o, view));
    }
    if (counted > 0)
        for (int k = 0; k < 3; ++k)
            self->centre[k] /= (float)counted;
    self->spacing = self->radius * 2.0f;
    self->length = (self->length + self->radius) * 2.0f;
    self->trail.limit = self->spacing * (float)self->count;
    self->fB0 = self->flags & PS2_GROUP_CATCHING_UP ? slowest / CATCH_UP : slowest;
    self->calm = attacked ? 0.0f : self->calm + step;
    self->ranged = 0;
    for (ps2_group_bucket_t *b = self->buckets.sentinel.next; b != &self->buckets.sentinel;
         b = b->next)
        TRY(bucket_measure(b, view));
    return ps2_group_flag(self, 1) ? ps2_func_1B7690(self, view) : 1;
}

/* Puts the group where its middle member is, looking where they look. */
int ps2_func_1BA6D0(ps2_group_t *self, const ps2_group_view_t *view) {
    static const float up[3] = {0.0f, 1.0f, 0.0f};
    float best = FLT_MAX, point[3], forward[3] = {0.0f, 0.0f, 0.0f}, length;
    int counted = 0;
    memcpy(point, self->centre, sizeof point);
    for (int i = 0; i < self->count; ++i) {
        const ps2_object_t *o = member_of(self, view, i);
        float position[3], distance;
        if (o == NULL)
            continue;
        unit_position(o, position);
        distance = flat_distance(position, self->centre);
        if (distance < best) {
            best = distance;
            memcpy(point, position, sizeof point);
        }
        forward[0] += o->f9C.x;      /* 1BA8C0, vt+2A8 */
        forward[1] += o->f9C.y;
        forward[2] += o->f9C.z;
        ++counted;
    }
    ps2_func_1B5A30(&self->trail);
    ps2_group_set_position(self, point);
    if (counted > 0) {
        for (int k = 0; k < 3; ++k)
            forward[k] /= (float)counted;
        length = length3(forward);
        /* Members that look in opposite directions: the original divides by
         * zero here. The group keeps the direction it had. */
        if (length > 0.0f) {
            for (int k = 0; k < 3; ++k)
                forward[k] /= length;
            (void)ps2_func_1D8CA0(self, forward, up, 1);
        }
    }
    self->flags |= PS2_GROUP_PLACED;
    return 1;
}

/* Moves the group to the member that goes first in its new direction, one of
 * the middle files if there is any. */
int ps2_func_1BAC00(ps2_group_t *self, const ps2_group_view_t *view, float distance) {
    float ahead[3], middle[3] = {0.0f, 0.0f, 0.0f}, best = FLT_MAX, best_file = FLT_MAX;
    float aside = FLT_MAX;
    const ps2_object_t *first = NULL, *file = NULL, *chosen = NULL;
    int files = 0;
    if (self->count < 1)
        return 1;
    for (int k = 0; k < 3; ++k)
        ahead[k] = self->forward[k] * distance + self->position[k];
    if (ps2_group_flag(self, 1)) {
        for (int i = 0; i < self->count; ++i) {
            const ps2_object_t *o = member_of(self, view, i);
            if (o == NULL)
                continue;
            middle[0] += o->f90;
            middle[1] += o->f94;
            middle[2] += o->f98;
        }
        for (int k = 0; k < 3; ++k)
            middle[k] /= (float)self->count;
    } else
        memcpy(middle, self->position, sizeof middle);
    if (self->type == 8) {
        const ps2_object_t *leader = unit_of(view, self->leader);
        if (leader != NULL) {
            const int free_place = ps2_func_1DD980(leader, view->motion->point, self->ids,
                                                   self->count, middle[0], middle[2]);
            TRY(free_place);
            if (free_place == 1) {
                ps2_group_set_position(self, middle);
                return 1;
            }
        }
    }
    for (int i = 0; i < self->count; ++i) {
        const ps2_object_t *o = member_of(self, view, i);
        float position[3], side, d;
        if (o == NULL)
            continue;
        unit_position(o, position);
        side = fabsf(self->forward[0]) < fabsf(self->forward[2]) ? position[0] - middle[0]
                                                                 : position[2] - middle[2];
        d = flat_distance(position, ahead);
        if (fabsf(side) < self->spacing / 2.0f) {
            ++files;
            if (file == NULL || d < best_file) {
                best_file = d;
                file = o;
                aside = flat_distance(position, middle);
            }
        }
        if (d < best) {
            best = d;
            first = o;
        }
    }
    if (file != NULL && (files != 0 || aside <= file->master->size_x * 2.0f || best_file <= best))
        chosen = file;
    if (chosen == NULL)
        chosen = first;
    if (chosen != NULL) {
        float position[3];
        unit_position(chosen, position);
        ps2_func_1B5A30(&self->trail);
        ps2_group_set_position(self, position);
    }
    return 1;
}

static void nearest_leader(ps2_group_t *self, const ps2_group_view_t *view) { /* 1C0890 */
    float best = FLT_MAX;
    self->leader = -1;
    for (int i = 0; i < self->count; ++i) {
        const ps2_object_t *o = member_of(self, view, i);
        float d[3];
        if (o == NULL)
            continue;
        d[0] = o->f90 - self->position[0];
        d[1] = o->f94 - self->position[1];
        d[2] = o->f98 - self->position[2];
        if (length3(d) < best) {
            best = length3(d);
            self->leader = o->id;
        }
    }
}

/* 1 when the group has nothing to do; with attacking == 1 also in a fight. */
int ps2_func_1BBE40(const ps2_group_t *self, const ps2_group_view_t *view, int attacking) {
    if (self->flags & PS2_GROUP_DISBANDED)
        return 1;
    if (self->command == 1) {
        int patrol;
        TRY(patrol = patrolling(self, view));
        if (patrol)
            return 1;
    }
    if (ps2_func_1D8FD0(self) == 1 || ps2_func_1D9020(self) == 1)
        return 0;
    if (self->command == -1)
        return 1;
    return attacking == 1 && self->command == 9;
}

/* ---- orders ------------------------------------------------------------- */

/* 1C0A00: rams count as another kind of unit against some targets. */
static int regroup_rams(ps2_group_t *self, const ps2_group_view_t *view, int32_t target) {
    int32_t rams[PS2_GROUP_MAX_MEMBERS], count = 0, kind;
    ps2_group_bucket_t *bucket = NULL;
    for (int i = 0; i < self->count; ++i) {
        const ps2_object_t *o = member_of(self, view, i);
        if (o != NULL && o->master->unit_class == 0xD &&
            (o->master->id == 0x23 || o->master->id == 0x1A6 || o->master->id == 0x224))
            rams[count++] = o->id;
    }
    if (count == 0)
        return 1;
    TRY(ps2_func_1B0AE0(unit_of(view, rams[0]), NULL, &kind)); /* 1B69A0 */
    if (kind != -1)
        TRY(ps2_func_1B6A10(&self->buckets, kind, &bucket));
    if (bucket != NULL && ((bucket->kind == 0 && target != -1) ||
                           (bucket->kind == 3 && target == -1)))
        return 1;
    for (int i = 0; i < count; ++i) {
        TRY(ps2_func_1B8910(self, view, rams[i]));
        TRY(ps2_func_1B86F0(self, view, rams[i], target));
    }
    return 1;
}

static int clear_orders(ps2_group_t *self, const ps2_group_view_t *view) { /* 1BE3C0 */
    for (int i = 0; i < self->count; ++i) {
        ps2_object_t *o = member_of(self, view, i);
        if (o == NULL)
            continue;
        TRY(view->ops->stop(view->ops->context, o));
        TRY(view->leave_group(o));
        member_reset(&self->members[i]);
    }
    return 1;
}

static int group_halt(ps2_group_t *self, const ps2_group_view_t *view) { /* 1BF810 */
    TRY(ps2_func_1D90C0(self, view));
    self->command = -1;
    clear_target(self);
    return 1;
}

/* Route for a unit between two points, 1 or 2 when there is one. */
static int short_route(const ps2_group_t *self, const ps2_group_view_t *view, const ps2_object_t *o,
                       const float goal[3], int32_t target, const int32_t *ignored,
                       int32_t ignored_count, ps2_path_node_t *node) {
    const ps2_object_motion_tick_view_t *m = view->motion;
    const int16_t bank = o->master->terrain_effect_id;
    float start[3];
    if (m->terrain == NULL || m->terrain->costs == NULL || bank < 0 ||
        (size_t)bank >= m->terrain->cost_bank_count)
        return order_error("missing terrain costs of a unit");
    unit_position(o, start);
    return ps2_func_1FE0A0(m->collision, start, goal, target, ignored, ignored_count, m->allowed,
                           0, m->allowed_slots, node, o->master->size_x, 0.0f,
                           m->terrain->costs[bank], (size_t)m->terrain->cost_count, 0,
                           self->player);
}

/* 1BD1C0: villagers and the like share the route but go each on their own. */
static int civil_order(ps2_group_t *self, const ps2_group_view_t *view, float x, float y,
                       float range, int32_t command, ps2_object_t *target) {
    const ps2_object_motion_tick_view_t *m = view->motion;
    ps2_path_world_view_t *world = world_of(view);
    const ps2_object_t *leader;
    ps2_path_grid_view_t *grid;
    ps2_path_node_t route;
    int result = 1;
    clear_target(self);
    TRY(regroup_rams(self, view, -1));
    nearest_leader(self, view);
    leader = unit_of(view, self->leader);
    if (leader == NULL) {
        self->flags |= PS2_GROUP_FINISHED;
        return 0;
    }
    if (target != NULL)
        TRY(set_target(self, target, range + 2.0f));
    else {
        self->target_position[0] = x;
        self->target_position[2] = y;
        self->target_range = range;
    }
    memset(&route, 0, sizeof route);
    (void)ps2_func_1FD400(&route, -1);
    TRY(ps2_func_1D7BB0(m->cache, leader->master, &grid));
    if (grid == NULL)
        result = ps2_func_1FF060(m->tile, ps2_func_123350(leader->x), ps2_func_123350(leader->y),
                                 ps2_func_123350(x), ps2_func_123350(y), leader, self->target,
                                 NULL, range, -1, -1, &route, 0);
    else if (m->detached == NULL || *m->detached != NULL)
        return order_error("unrecovered search of a group");
    else
        result = ps2_func_1D2DE0(grid, &route, 0, NULL, 0, leader->x, leader->y, x, y,
                                 self->target_radius + leader->master->size_x, range,
                                 m->detached);
    for (int i = 0; result >= 0 && i < self->count; ++i) {
        ps2_object_t *o = member_of(self, view, i);
        ps2_path_node_t *node;
        if (o == NULL || (node = ps2_func_333500(world)) == NULL)
            continue;
        for (int k = o == leader ? 0 : 1; result >= 0 && k < (int8_t)route.f20; ++k) {
            float point[3];
            result = ps2_func_1FD4E0(point, &route, k);
            if (result >= 0)
                result = ps2_func_1FD630(node, point);
        }
        if (result < 0)
            break;
        result = (int8_t)node->f20 < 2 ? ps2_func_333660(world, node)
                                       : ps2_func_1DFA60(o, world, range, node, self->target, 2);
        if (result >= 0)
            result = unit_order(o, view, target, -1, x, y, 1.0f);
    }
    self->command = command;
    self->flags |= PS2_GROUP_FINISHED;
    if (ps2_func_1FD480(&route, -1) < 0 || result < 0)
        return -1;
    return 1;
}

/* Walks to a point, through the waypoints that the group had. */
int ps2_func_1BB540(ps2_group_t *self, const ps2_group_view_t *view, float x, float y,
                    float range, ps2_object_t *target, int patrol) {
    ps2_path_world_view_t *world = world_of(view);
    ps2_path_node_t *node;
    float goal[3];
    int civil;
    clear_target(self);
    TRY(regroup_rams(self, view, -1));
    TRY(civil = ps2_func_1B8D20(self, view));
    if (civil == 1)
        return civil_order(self, view, x, y, range, 1, target);
    if (self->fB0 < EPSILON)
        return 0;
    node = ps2_func_333500(world);
    if (node == NULL)
        return 0;
    TRY(ps2_func_1FD630(node, self->position));
    for (int i = 0; i < self->waypoint_count; ++i)
        TRY(ps2_func_1FD630(node, self->waypoints[i]));
    self->waypoint_count = 0;
    goal[0] = x;
    goal[1] = self->height;
    goal[2] = y;
    TRY(ps2_func_1FD630(node, goal));
    if (!patrol)
        node->f18 = (node->f18 & ~1u) | 2u;
    else {
        node->f18 |= 1u;
        if (flat_distance(self->position, goal) < 5.0f)
            node->f18 &= ~2u;
        else
            node->f18 |= 2u;
    }
    TRY(ps2_func_1FD770(node, view->motion->scratch));
    TRY(ps2_func_1FCD90(world, self->fA8));
    TRY(ps2_func_1FCF40(world, self->fA8, node, range, target != NULL ? target->id : -1));
    self->fA8->f25 = 2;
    TRY(clear_orders(self, view));
    for (int i = 0; i < self->count; ++i) {
        const ps2_object_t *o = member_of(self, view, i);
        ps2_behavior_state_t *state;
        if (o == NULL)
            continue;
        TRY(unit_state(o, &state));
        if (state != NULL)
            TRY(ps2_func_150F50(state, view->registry->timestamp, view->ops->behavior_vt5C));
    }
    self->command = 1;
    self->target_position[0] = x;
    self->target_position[2] = y;
    if (!ps2_group_flag(self, 1))
        TRY(ps2_func_1B9930(self, view, node->f10 <= LINE_DISTANCE ? 2 : 1));
    self->flags |= PS2_GROUP_NEW_DIRECTION;
    return 1;
}

int ps2_group_add_waypoint(ps2_group_t *self, const float point[3]) {
    if (self->waypoint_count >= self->waypoint_capacity) { /* 1C0720 */
        const int capacity = self->waypoint_capacity == 0 ? 10 : self->waypoint_capacity * 2;
        float (*points)[3];
        if (capacity > INT16_MAX)
            return 0;
        points = realloc(self->waypoints, (size_t)capacity * sizeof *points);
        if (points == NULL)
            return order_error("no memory for the waypoints of a group");
        self->waypoints = points;
        self->waypoint_capacity = (int16_t)capacity;
    }
    memcpy(self->waypoints[self->waypoint_count++], point, 3 * sizeof *point);
    return 1;
}

int ps2_func_1BB940(ps2_group_t *self, const ps2_group_view_t *view, float x, float y) {
    clear_target(self);
    TRY(regroup_rams(self, view, -1));
    return ps2_group_add_waypoint(self, (const float[3]){x, self->height, y});
}

int ps2_func_1BBA70(ps2_group_t *self, const ps2_group_view_t *view) {
    TRY(group_halt(self, view));
    TRY(regroup_rams(self, view, -1));
    TRY(clear_orders(self, view));
    return ps2_func_1B8AB0(self, view);
}

static int is_ram_or_petard(const ps2_object_t *o) {
    const int id = o->master->id;
    return id == 0x149 || id == 0x14A || id == 0x11A || id == 0x22C;
}

/* 1BCAC0: up to four members that renew their orders when they arrive. */
static void choose_breakers(ps2_group_t *self, const ps2_group_view_t *view,
                            const ps2_object_t *target) {
    int32_t cavalry[3], camels[3];
    int cavalry_count = 0, camel_count = 0, limit = self->count > 4 ? 4 : self->count >> 2;
    const int c = target->master->unit_class, id = target->master->id;
    if (limit < 1)
        limit = 1;
    self->breaker_count = 0;
    for (int i = 0; i < self->count; ++i) {
        const ps2_object_t *o = member_of(self, view, i);
        if (o == NULL)
            continue;
        if (cavalry_count < 3 && o->master->unit_class == 0x2E)
            cavalry[cavalry_count++] = o->id;
        if (camel_count < 3 && is_ram_or_petard(o))
            camels[camel_count++] = o->id;
    }
    if (c == 0x18 || c == 0x39 || c == 0xC || c == 0x23 || c == 0x2F) {
        for (int i = 0; i < camel_count && self->breaker_count < limit; ++i)
            self->breakers[self->breaker_count++] = camels[i];
        for (int i = 0; i < cavalry_count && self->breaker_count < limit; ++i)
            self->breakers[self->breaker_count++] = cavalry[i];
    } else if (id == 7 || id == 6) {
        for (int i = 0; i < cavalry_count && self->breaker_count < limit; ++i)
            self->breakers[self->breaker_count++] = cavalry[i];
    } else if (c == 4 || c == 0x12 || c == 0x2B || c == 0xD || c == 0x36 || c == 0x33 ||
               c == 0x3B)
        for (int kind = 0; kind < 4 && self->breaker_count < limit; ++kind) {
            ps2_group_bucket_t *b = NULL;
            if (ps2_func_1B6A10(&self->buckets, kind, &b) < 0 || b == NULL)
                continue;
            for (int i = 0; i < b->count && self->breaker_count < limit; ++i)
                self->breakers[self->breaker_count++] = b->ids[i];
        }
}

int ps2_func_1BBAD0(ps2_group_t *self, const ps2_group_view_t *view, float x, float y,
                    ps2_object_t *target) {
    float range;
    int walking;
    if (target == NULL)
        return 0;
    target = ps2_func_1DBE50(target);  /* 1C0400 */
    clear_target(self);
    TRY(regroup_rams(self, view, target->pool_type == 0x50 ? target->id : -1));
    for (int i = 0; i < self->count;) { /* 1C0300: those in range start now */
        ps2_object_t *o = member_of(self, view, i);
        float distance, reach;
        if (o == NULL) {
            /* The original never leaves this loop with a member missing. */
            ++i;
            continue;
        }
        TRY(ps2_func_2690D0(o, target, &distance));
        TRY(view->range_124(o, &reach));
        if (reach < distance) {
            ++i;
            continue;
        }
        TRY(ps2_func_1B8910(self, view, o->id));
        TRY(order_to_target(o, view, target));
    }
    range = self->min_range;
    choose_breakers(self, view, target);
    TRY(walking = ps2_func_1BB540(self, view, x, y, range, target, 0));
    if (walking != 1)
        return 0;
    TRY(set_target(self, target, range));
    self->command = 9;
    self->flags = (self->flags & ~(uint32_t)PS2_GROUP_ARRIVED) | PS2_GROUP_LAYOUT_PENDING;
    return 1;
}

int ps2_func_1BBCE0(ps2_group_t *self, const ps2_group_view_t *view, float x, float y,
                    float range, int32_t command, ps2_object_t *target) {
    int walking;
    clear_target(self);
    TRY(regroup_rams(self, view, -1));
    TRY(walking = ps2_func_1BB540(self, view, x, y, range, target, 0));
    if (walking == 0)
        return 0;
    if (target != NULL)
        TRY(set_target(self, target, range + 2.0f));
    else {
        clear_target(self);
        self->target_position[0] = x;
        self->target_position[2] = y;
        self->target_range = range;
    }
    self->command = command;
    return 1;
}

int ps2_func_1BB260(ps2_group_t *self, const ps2_group_view_t *view, float x, float y,
                    ps2_object_t *target) {
    int32_t command = -1;
    float range = 0.0f;
    int done = 0, civil;
    for (int i = 0; i < self->count && command == -1; ++i) {
        ps2_object_t *o = member_of(self, view, i);
        if (o != NULL && 1.0f <= o->hitpoints)
            TRY(view->ops->command(view->ops->context, o, target, x, y, &command, &range));
    }
    TRY(civil = ps2_func_1B8D20(self, view));
    if (civil == 1)
        return civil_order(self, view, x, y, command == -1 ? 0.0f : range,
                           command == -1 ? 1 : command, target);
    switch (command) {
    case -1:
        done = ps2_func_1BB540(self, view, x, y, 0.0f, target, 0);
        break;
    case 1:
        TRY(ps2_func_1BB540(self, view, x, y, 0.0f, target, 0));
        /* fall through */
    case 7:
    case 9:
    case 0x7D:
    case 0x68:
        done = ps2_func_1BBAD0(self, view, x, y, target);
        break;
    case 0x84:
    case 0x88:
    case 0x6A:
    case 0x69:
    case 0x6F:
    case 0x6E:
    case 0x65:
    case 0xC:
    case 5:
    case 3:
        done = ps2_func_1BBCE0(self, view, x, y, range, command, target);
        break;
    default:
        break;
    }
    if (done < 0)
        return -1;
    if (done == 1)
        TRY(clear_orders(self, view));
    return done;
}

/* ---- places around a target ---------------------------------------------- */

enum { RING_POINTS = 0x200 };

typedef struct {
    int count;
    float points[RING_POINTS][3];
} ring_t;

/* 19FF00 without the turn: points around a box, those where o fits. */
static int ring_build(ring_t *ring, const ps2_group_view_t *view, float spacing, float range,
                      const float low[3], const float high[3], const ps2_object_t *o,
                      const int32_t *ids, int32_t id_count) {
    const float half = spacing / 2.0f, r = range < 0.0f ? 0.0f : range;
    float (*p)[3] = ring->points;
    int n = 1, kept = 0;
    if (!(spacing > 0.0f))
        return order_error("group without separation");
    memset(p, 0, sizeof ring->points);
    p[0][0] = (low[0] - half) - r;
    p[0][2] = (low[2] - half) - r;
    do {
        if (n >= RING_POINTS)
            break;
        p[n][0] = spacing + p[n - 1][0];
        p[n][2] = (low[2] - half) - r;
        ++n;
    } while (half + p[n - 1][0] <= high[0] + r);
    do {
        if (n >= RING_POINTS)
            break;
        p[n][0] = r + (high[0] + half);
        p[n][2] = spacing + p[n - 1][2];
        ++n;
    } while (r + (half + p[n - 1][2]) <= high[2] + r);
    do {
        if (n >= RING_POINTS)
            break;
        p[n][0] = p[n - 1][0] - spacing;
        p[n][2] = r + (high[2] + half);
        ++n;
    } while (low[0] - r <= p[n - 1][0] - half);
    while (n < RING_POINTS && !((p[n - 1][2] - half) - spacing < low[2] - r)) {
        p[n][0] = (low[0] - half) - r;
        p[n][2] = p[n - 1][2] - spacing;
        ++n;
    }
    for (int i = 0; i < n; ++i) {
        const int fits = ps2_func_1DD980(o, view->motion->point, ids, id_count, p[i][0], p[i][2]);
        TRY(fits);
        if (fits)
            memmove(p[kept++], p[i], sizeof p[i]);
    }
    ring->count = kept;
    return 1;
}

static int layout_add(ps2_group_attack_layout_t *layout, int32_t id, int32_t target,
                      const float position[3], const float offset[3]) { /* 1A1520 */
    ps2_group_attack_place_t *place;
    if (layout->count >= layout->capacity) {
        const int32_t capacity = layout->capacity == 0 ? 5 : layout->capacity * 2;
        ps2_group_attack_place_t *items = realloc(layout->items,
                                                  (size_t)capacity * sizeof *items);
        if (items == NULL)
            return order_error("no memory for the places around a target");
        layout->items = items;
        layout->capacity = capacity;
    }
    place = &layout->items[layout->count++];
    memset(place, 0, sizeof *place);
    place->id = id;
    place->target = target;
    memcpy(place->position, position, sizeof place->position);
    memcpy(place->offset, offset, sizeof place->offset);
    return 1;
}

/* Middle of the units, or end of the route outside the target. */
static void ring_start(const ps2_group_t *self, const ps2_group_view_t *view, const int32_t *ids,
                       int32_t count, const float low[3], const float high[3],
                       const ps2_path_node_t *node, float out[3]) {
    int counted = 0;
    memset(out, 0, 3 * sizeof *out);
    if (count == self->count) {
        const int n = node != NULL ? (int8_t)node->f20 : 0;
        const float *a, *b;
        if (n < 2 || node->vectors == NULL) {
            memcpy(out, self->position, 3 * sizeof *out);
            return;
        }
        a = node->vectors[n - 1];
        b = node->vectors[n - 2];
        memcpy(out, a, 3 * sizeof *out);
        /* The original does not stop when both points are the same. */
        while ((a[0] != b[0] || a[2] != b[2]) && low[0] <= out[0] && out[0] <= high[0] &&
               low[2] <= out[2] && out[2] <= high[2]) {
            out[0] += b[0] < a[0] ? -1.0f : a[0] < b[0] ? 1.0f : 0.0f;
            out[2] += b[2] < a[2] ? -1.0f : a[2] < b[2] ? 1.0f : 0.0f;
        }
        return;
    }
    for (int32_t i = 0; i < count; ++i) {
        const ps2_object_t *o = unit_of(view, ids[i]);
        if (o == NULL)
            continue;
        out[0] += o->f90;
        out[2] += o->f98;
        ++counted;
    }
    if (counted > 0) {
        out[0] /= (float)counted;
        out[2] /= (float)counted;
    }
}

int ps2_func_1A18C0(const ps2_group_t *self, const ps2_group_view_t *view, float range,
                    const int32_t *ids, int32_t count, ps2_object_t *target,
                    ps2_group_attack_layout_t *layout, const ps2_path_node_t *node) {
    static const float none[3] = {0.0f, 0.0f, 0.0f};
    int32_t ignored[PS2_GROUP_MAX_MEMBERS + 3], left[PS2_GROUP_MAX_MEMBERS], ignored_count = count;
    const ps2_object_t *first;
    float low[3], high[3], start[3], centre[3];
    ring_t *ring;
    int index = -1, places = 0;
    if (ids == NULL || count < 1 || count > PS2_GROUP_MAX_MEMBERS || target == NULL ||
        (first = unit_of(view, ids[0])) == NULL)
        return 0;
    layout->count = 0;
    low[0] = target->x - target->master->size_x;
    low[2] = target->y - target->master->size_y;
    high[0] = target->x + target->master->size_x;
    high[2] = target->y + target->master->size_y;
    low[1] = high[1] = 0.0f;
    memcpy(ignored, ids, (size_t)count * sizeof *ids);
    ignored[ignored_count++] = target->id;
    if (target->master->unit_class == 0x27) { /* gates and their two posts */
        const int along_y = target->master->size_x == 0.5f;
        const int along_x = !along_y && target->master->size_y == 0.5f;
        if (!along_x) {
            low[2] -= 1.0f;
            high[2] += 1.0f;
        }
        if (!along_y) {
            low[0] -= 1.0f;
            high[0] += 1.0f;
        }
        if (target->vtable == NULL || target->vtable->motion_member_id == NULL)
            return order_error("gate without vt+2C4");
        for (int k = 0; k < 2; ++k) {
            int32_t post;
            TRY(target->vtable->motion_member_id(target, k, &post));
            if (post != -1)
                ignored[ignored_count++] = post;
        }
    }
    ring_start(self, view, ids, count, low, high, node, start);
    ring = malloc(sizeof *ring);
    if (ring == NULL)
        return order_error("no memory for the places around a target");
    if (ring_build(ring, view, self->spacing, range, low, high, first, ignored,
                   ignored_count) < 0) {
        free(ring);
        return -1;
    }
    for (int i = 0; i < ring->count; ++i) { /* 1A0330 */
        float d[3], best = 0.0f, length;
        for (int k = 0; k < 3; ++k)
            d[k] = start[k] - ring->points[i][k];
        length = length3(d);
        if (index < 0 || length < best) {
            best = length;
            index = i;
        }
    }
    unit_position(target, centre);
    index -= count >> 1;
    if (index < 0)
        index += ring->count;
    if (index < 0)
        index = 0;
    for (; places < count && places < ring->count; ++places) {
        float offset[3];
        for (int k = 0; k < 3; ++k)
            offset[k] = ring->points[index][k] - centre[k];
        if (layout_add(layout, -1, target->id, ring->points[index], offset) < 0) {
            free(ring);
            return -1;
        }
        if (++index >= ring->count)
            index = 0;
    }
    free(ring);
    /* 1BCF90: the units nearest to the group choose first. */
    memcpy(left, ids, (size_t)count * sizeof *ids);
    for (int turn = 0; turn < count; ++turn) {
        const ps2_object_t *o = NULL;
        float best = FLT_MAX, position[3];
        int chosen = -1, nearest = -1;
        for (int i = 0; i < count; ++i) {
            const ps2_object_t *other = left[i] == -1 ? NULL : unit_of(view, left[i]);
            float d;
            if (other == NULL)
                continue;
            unit_position(other, position);
            d = flat_distance(position, self->position);
            if (d < best) {
                best = d;
                chosen = i;
                o = other;
            }
        }
        if (o == NULL)
            break;
        left[chosen] = -1;
        unit_position(o, position);
        best = FLT_MAX;
        for (int i = 0; i < places; ++i)
            if (layout->items[i].id == -1 &&
                flat_distance(position, layout->items[i].position) < best) {
                best = flat_distance(position, layout->items[i].position);
                nearest = i;
            }
        if (nearest >= 0)
            layout->items[nearest].id = o->id;
    }
    if (places < count)
        for (int i = 0; i < count; ++i) {
            int known = 0;
            for (int k = 0; k < layout->count && !known; ++k)
                known = layout->items[k].id == ids[i];
            if (!known)
                TRY(layout_add(layout, ids[i], target->id, centre, none));
        }
    return 1;
}

/* ---- arrival ------------------------------------------------------------ */

static int is_breaker(const ps2_group_t *self, int32_t id) { /* 1BCA70 */
    for (int i = 0; i < self->breaker_count; ++i)
        if (self->breakers[i] == id)
            return 1;
    return 0;
}

static int breaker_wait(const ps2_group_t *self, ps2_object_t *o, float distance) {
    ps2_behavior_state_t *state;
    float speed;
    if (!is_breaker(self, o->id))
        return 1;
    TRY(unit_speed(o, &speed));
    if (!(EPSILON < speed))
        return 1;
    TRY(unit_state(o, &state));
    return state != NULL &&
           ps2_func_14BE80(state, ps2_func_1233E0(distance / speed) * 2000u) < 0 ? -1 : 1;
}

/* 1BFB60: each one leaves the group and attacks by itself. */
static int attack_each(ps2_group_t *self, const ps2_group_view_t *view, const int32_t *ids,
                       int32_t count, ps2_object_t *target) {
    for (int32_t i = 0; i < count; ++i) {
        ps2_object_t *o = unit_of(view, ids[i]);
        ps2_behavior_state_t *state;
        float distance;
        if (o == NULL)
            continue;
        TRY(unit_state(o, &state));
        if (state == NULL)
            continue;
        TRY(ps2_func_1B8910(self, view, o->id));
        TRY(unit_halt(o, view));
        TRY(order_to_target(o, view, target));
        TRY(ps2_func_2690D0(o, target, &distance));
        TRY(breaker_wait(self, o, distance));
    }
    return 1;
}

/* 1BFD40: the same, each one to its place around the target. */
static int attack_places(ps2_group_t *self, const ps2_group_view_t *view) {
    ps2_path_world_view_t *world = world_of(view);
    for (int32_t i = 0; i < self->layout.count; ++i) {
        const ps2_group_attack_place_t place = self->layout.items[i];
        ps2_object_t *o = unit_of(view, place.id), *target = unit_of(view, place.target);
        ps2_path_node_t *node;
        float distance;
        if (o == NULL || target == NULL)
            continue;
        TRY(unit_halt(o, view));
        node = ps2_func_333500(world);
        if (node != NULL) {
            const int32_t pair[2] = {o->id, target->id};
            const int found = short_route(self, view, o, place.position, target->id, pair, 2, node);
            TRY(found);
            if (found == 1 || found == 2)
                TRY(ps2_func_1DFA60(o, world, 0.0f, node, place.target, 0));
            else {
                TRY(ps2_func_333660(world, node));
                node = NULL;
            }
        }
        TRY(ps2_func_2690D0(o, target, &distance));
        if (node != NULL) {
            TRY(ps2_func_1FD770(node, view->motion->scratch));
            distance = node->f10;
        }
        TRY(ps2_func_1B8910(self, view, o->id));
        TRY(order_to_target(o, view, target));
        TRY(breaker_wait(self, o, distance));
    }
    return 1;
}

/* 1C0030 for a walk: whoever is not in its place yet goes there alone. */
static int finish_walk(ps2_group_t *self, const ps2_group_view_t *view) {
    ps2_path_world_view_t *world = world_of(view);
    const ps2_group_task_list_t *f = self->tasks;
    if (f == NULL || f->tasks == NULL)
        return 1;
    for (int32_t i = 0; i < f->count; ++i) {
        const ps2_group_task_t *place = &f->tasks[i];
        ps2_object_t *o = place->id == -1 ? NULL : unit_of(view, place->id);
        ps2_path_node_t *node;
        int found;
        if (o == NULL || place->state == 3 || (node = ps2_func_333500(world)) == NULL)
            continue;
        TRY(found = short_route(self, view, o, place->goal, -1, self->ids, self->count, node));
        if ((found != 1 && found != 2) || (int8_t)node->f20 < 2) {
            TRY(ps2_func_333660(world, node));
            node = NULL;
        }
        TRY(unit_halt(o, view));
        if (node != NULL) {
            if (self->count > 0)
                TRY(ps2_func_1FDA20(node, self->ids, self->count));
            TRY(ps2_func_1DFA60(o, world, 0.0f, node, self->target, 0));
        }
        TRY(unit_order(o, view, NULL, -1, place->goal[0], place->goal[2], place->goal[1]));
    }
    return 1;
}

/* The turns of each command return 1 when the group is over. */

static int turn_walk(ps2_group_t *self, const ps2_group_view_t *view, int *reform) { /* 1BE4A0 */
    if (ps2_group_flag(self, 1) || ps2_func_1D8FD0(self) == 1) {
        *reform = 1;
        return 0;
    }
    if (self->fB4 != 0 || ps2_func_1D9020(self) == 1)
        return 0;
    self->command = -1;
    self->flags = (self->flags & ~(uint32_t)PS2_GROUP_FLAG_4) | PS2_GROUP_DISBANDED;
    return finish_walk(self, view) < 0 ? -1 : 1;
}

static int kind_reaches(const ps2_group_bucket_t *b, const ps2_group_view_t *view, float margin,
                        ps2_object_t *target) { /* 1B5F30 */
    float reach;
    TRY(view->range_124(target, &reach));
    for (int i = 0; i < b->count; ++i) {
        const ps2_object_t *o = unit_of(view, b->ids[i]);
        float distance;
        if (o == NULL)
            continue;
        TRY(ps2_func_2690D0(o, target, &distance));
        distance -= margin;
        if (distance <= b->range || distance <= reach)
            return 1;
    }
    return 0;
}

static int deploy(ps2_group_t *self, const ps2_group_view_t *view, float range,
                  const int32_t *ids, int32_t count, ps2_object_t *target) {
    TRY(ps2_func_1A18C0(self, view, range, ids, count, target, &self->layout, self->fA8->node));
    return self->layout.count < 1 ? attack_each(self, view, ids, count, target)
                                  : attack_places(self, view);
}

static int turn_attack(ps2_group_t *self, const ps2_group_view_t *view, int *reform) { /* 1BE5C0 */
    int32_t ids[PS2_GROUP_MAX_MEMBERS];
    const ps2_object_t *first = member_of(self, view, 0);
    ps2_object_t *target = unit_of(view, self->target);
    float position[3], distance;
    int32_t count;
    if (first == NULL)
        return 0;
    if (target == NULL) {
        const float x = self->target_position[0], y = self->target_position[2];
        const float range = self->target_range;
        TRY(group_halt(self, view));
        TRY(ps2_func_1BB540(self, view, x, y, range, NULL, 0));
        *reform = 1;
        return 0;
    }
    for (int kind = 0; kind < 4; ++kind) { /* the ones with range stop before */
        ps2_group_bucket_t *b;
        int reaches;
        TRY(ps2_func_1B6A10(&self->buckets, kind, &b));
        if (b == NULL || b->count < 1 || !(0.0f < b->range))
            continue;
        TRY(reaches = kind_reaches(b, view, 2.0f, target));
        if (!reaches)
            continue;
        count = b->count;
        if (count > PS2_GROUP_MAX_MEMBERS)
            return order_error("too many units of a kind");
        memcpy(ids, b->ids, (size_t)count * sizeof *ids);
        TRY(7.0f <= b->range ? attack_each(self, view, ids, count, target)
                             : deploy(self, view, b->range, ids, count, target));
    }
    unit_position(target, position);
    if (1.0f < flat_distance(position, self->target_position)) { /* it has moved */
        int seen;
        if (target->vtable == NULL)
            return order_error("target without vt+100");
        TRY(seen = ps2_func_197F40(target, first->owner));
        if ((seen & 0xff) == 0xF || ((seen & 0xff) == 0x80 && target->master->f57 != 0))
            TRY(ps2_func_1BBAD0(self, view, position[0], position[2], target));
        else
            TRY(ps2_func_1BB540(self, view, self->target_position[0], self->target_position[2],
                                0.0f, NULL, 0));
        return 0;
    }
    if (ps2_func_1D8FD0(self) == 1)
        *reform = 1;
    else if (ps2_func_1D9020(self) != 1)
        self->flags |= PS2_GROUP_ARRIVED;
    TRY(ps2_func_269190(target, self->position[0], self->position[2], 0.0f, &distance));
    if (distance <= self->target_range) {
        TRY(ps2_func_1D90C0(self, view));
        self->flags |= PS2_GROUP_ARRIVED;
    }
    if (!(self->flags & PS2_GROUP_ARRIVED) || !(self->flags & PS2_GROUP_LAYOUT_PENDING))
        return 0;
    self->flags &= ~(uint32_t)PS2_GROUP_LAYOUT_PENDING;
    count = self->count;
    if (count > 0) {
        memcpy(ids, self->ids, (size_t)count * sizeof *ids);
        TRY(deploy(self, view, self->target_range, ids, count, target));
    }
    return 1;
}

static int turn_task(ps2_group_t *self, const ps2_group_view_t *view, int *reform) { /* 1BF630 */
    ps2_object_t *target = unit_of(view, self->target);
    float distance = FLT_MAX;
    if (target != NULL)
        TRY(ps2_func_269190(target, self->position[0], self->position[2], 0.0f, &distance));
    if (ps2_func_1D8FD0(self) == 1 && !(target != NULL && distance <= self->target_range)) {
        *reform = 1;
        return 0;
    }
    if (target != NULL)
        for (int i = 0; i < self->count; ++i) {
            ps2_object_t *o = member_of(self, view, i);
            if (o == NULL)
                continue;
            TRY(view->ops->stop(view->ops->context, o));
            TRY(view->leave_group(o));
            TRY(unit_order(o, view, target, self->command == 0x2713 ? 3 : -1, target->x,
                           target->y, target->z));
        }
    TRY(group_halt(self, view));
    self->flags &= ~(uint32_t)PS2_GROUP_FLAG_4;
    return 1;
}

/* ---- members on the way ------------------------------------------------- */

static int face_forward(ps2_object_t *o, const ps2_group_t *self, const ps2_group_view_t *view) {
    const ps2_object_vector_t direction = {self->forward[0], self->forward[1], self->forward[2]};
    if (o->vtable == NULL || o->vtable->set_motion_orientation == NULL)
        return order_error("unit without vt+240");
    return o->vtable->set_motion_orientation(o, &direction, self->up, view->motion->sprites,
                                             view->motion->scratch);
}

/* Stops a member that is walking without an order of its own. */
static int member_pause(ps2_object_t *o, const ps2_group_view_t *view) {
    uint8_t activity;
    int moving;
    if (o->fCC != NULL && ps2_func_139730(o->fCC, 1) != 0)
        return 1;
    if (o->vtable == NULL || o->vtable->get_action_state == NULL)
        return order_error("unit without vt+14C");
    TRY(o->vtable->get_action_state(o, &activity));
    if (activity == 4 || activity == 5 || activity == 0xB)
        return 1;
    TRY(moving = unit_moving(o));
    return moving == 1 && unit_halt(o, view) < 0 ? -1 : 1;
}

/* 1B9310: a member goes by itself for a while. */
static void member_detach(ps2_group_t *self, int index, const ps2_object_t *o, int32_t path,
                          int state, const float point[3], float time, float distance) {
    ps2_group_member_t *m = &self->members[index];
    float position[3];
    m->f24 = 1;
    m->words[0] = (uint32_t)path;
    m->f25 = (uint8_t)state;
    member_set3(m, 1, point);
    member_set(m, 4, time);
    member_set(m, 5, distance);
    unit_position(o, position);
    member_set3(m, 6, position);
}

static int members_step(const ps2_group_t *self, const ps2_group_view_t *view, ps2_object_t *o,
                        const float goal[3], const int32_t *ids, int32_t count) {
    float start[3];
    (void)self;
    unit_position(o, start);
    TRY(ps2_func_1DB890(o, view->motion->segment, start, goal, ids, count, 1.0f, 1));
    return view->motion->point->workspace->count;
}

static void remember_place(ps2_behavior_state_t *state, const ps2_group_task_t *place) {
    state->f154 = place->goal[0];
    state->f158 = place->goal[2];
}

/* A step straight to the place in the formation. */
static int member_step(ps2_group_t *self, const ps2_group_view_t *view, ps2_object_t *o,
                       ps2_behavior_state_t *state, ps2_group_task_t *place, float distance) {
    const ps2_object_motion_tick_view_t *m = view->motion;
    const ps2_object_vtable_t *vt = o->vtable;
    const float forward[3] = {o->f9C.x, o->f9C.y, o->f9C.z};
    float position[3], direction[3], point[3], angle = 0.0f, step, speed;
    int32_t changed = 0;
    if (vt->desired_direction == NULL || vt->turn_motion == NULL || vt->rotate_motion == NULL ||
        vt->motion_step_point == NULL || vt->set_motion_258 == NULL)
        return order_error("unit without the methods of motion");
    TRY(ps2_func_333EB0(m->game_world, &step));
    unit_position(o, position);
    TRY(vt->desired_direction(o, position, place->goal, direction, m->scratch));
    TRY(vt->turn_motion(o, forward, direction, step, &changed, &angle, m->scratch));
    TRY(vt->rotate_motion(o, angle, m->axis, m->half_sine, m->sprites, m->scratch));
    TRY(vt->motion_step_point(point, o, step, direction, m->scratch));
    place->state = (int8_t)ps2_func_1DACD0(place->goal, position, point);
    if (place->state == 2) {
        TRY(unit_halt(o, view));
        TRY(unit_stand(o, view));
    } else {
        int run = 0;
        if (distance <= o->master->size_x)
            speed = self->fB0;
        else {
            self->flags |= PS2_GROUP_CATCHING_UP;
            TRY(unit_speed(o, &speed));
            if (distance < 3.0f)
                speed = ((CATCH_UP * speed - speed) * distance) / 3.0f + speed;
            else if (distance < 5.0f)
                speed = CATCH_UP * speed;
            run = distance < 5.0f;
        }
        TRY(vt->set_motion_258(o, m->game_world->pools, speed));
        if (run)
            TRY(run = view->ops->walk(view->ops->context, o, 1));
        if (!run)
            TRY(view->ops->walk(view->ops->context, o, 0));
    }
    remember_place(state, place);
    return 1;
}

/* Something is in the way: a route of its own to the place, or near it. */
static int member_route(ps2_group_t *self, const ps2_group_view_t *view, int index,
                        ps2_object_t *o, ps2_group_task_t *place, float distance) {
    const ps2_object_motion_tick_view_t *m = view->motion;
    ps2_path_world_view_t *world = m->game_world;
    ps2_path_node_t *node = ps2_func_333500(world);
    const int moving = ps2_func_1D8FD0(self) == 1 || ps2_func_1D9020(self) == 1;
    ps2_group_member_t *member = &self->members[index];
    float point[3], position[3], direction[3];
    int found = 3, fits;
    unit_position(o, position);
    if (node != NULL) {
        memcpy(point, place->goal, sizeof point);
        TRY(fits = ps2_func_1DD980(o, m->point, self->ids, self->count, point[0], point[2]));
        if (fits == 1)
            TRY(found = short_route(self, view, o, point, -1, self->ids, self->count, node));
        if (found != 1) {
            float length;
            for (int k = 0; k < 3; ++k)
                direction[k] = moving ? self->forward[k] : place->goal[k] - position[k];
            direction[1] = 0.0f;
            length = length3(direction);
            for (int k = 0; k < 3; ++k)
                direction[k] /= length;
            for (int i = 1; i < 5 && found != 1; ++i) {
                for (int k = 0; k < 3; ++k)
                    point[k] = position[k] + direction[k] * (float)i;
                TRY(fits = ps2_func_1DD980(o, m->point, self->ids, self->count, point[0],
                                           point[2]));
                if (fits == 0)
                    continue;
                node->f20 = 0;
                TRY(found = short_route(self, view, o, point, -1, self->ids, self->count, node));
            }
        }
        if (found != 1 && found != 2) {
            memcpy(point, self->position, sizeof point);
            TRY(fits = ps2_func_1DD980(o, m->point, self->ids, self->count, point[0], point[2]));
            if (fits == 1) {
                node->f20 = 0;
                TRY(found = short_route(self, view, o, point, -1, self->ids, self->count, node));
            }
        }
        if (found != 1 && found != 2) {
            node->f20 = 0;
            TRY(ps2_func_1FF060(m->tile, ps2_func_123350(position[0]),
                                ps2_func_123350(position[2]), ps2_func_123350(place->goal[0]),
                                ps2_func_123350(place->goal[2]), o, -1, NULL, 0.0f, -1, -1, node,
                                0));
            if ((int8_t)node->f20 > 2) {
                found = 1;
                TRY(ps2_func_1FD4E0(point, node, (int8_t)node->f20 - 1));
            }
        }
        if (found == 1 || found == 2) {
            float end[3];
            int attached;
            TRY(ps2_func_1FD4E0(end, node, (int8_t)node->f20 - 1));
            if (!moving && distance < flat_distance(place->goal, end)) {
                /* It would end farther than it is: stays here. */
                TRY(unit_halt(o, view));
                TRY(unit_stand(o, view));
                member->f26 = 0;
                place->state = 3;
                return ps2_func_333660(world, node) < 0 ? -1 : 1;
            }
            TRY(attached = ps2_func_1DF970(o, world, 0.0f, node, -1, 0));
            if (attached == 1) {
                member_detach(self, index, o, node->f08, 0, point, 3.0f, 3.0f);
                node = NULL;
            }
        }
        if (node != NULL)
            TRY(ps2_func_333660(world, node));
    }
    place->state = 0;
    TRY(unit_halt(o, view));
    if (member->f26 < 0xC)            /* 1B9560 */
        ++member->f26;
    return 1;
}

static int member_turn(ps2_group_t *self, const ps2_group_view_t *view, int index,
                       ps2_group_task_t *place, const int32_t *ids, int32_t count) { /* 1BD580 */
    ps2_object_t *o = member_of(self, view, index);
    ps2_group_member_t *member = &self->members[index];
    ps2_behavior_state_t *state;
    float position[3], distance;
    int calm, moving, hits;
    if (o == NULL)
        return 1;
    TRY(unit_state(o, &state));
    if (state == NULL)
        return 1;
    unit_position(o, position);
    distance = flat_distance(place->goal, position);
    if (!(EPSILON < distance) && place->state == 3) {
        member->f26 = 0;
        remember_place(state, place);
        return 1;
    }
    if (member->f26 >= 0xB) {         /* waits a second after many failures */
        member_detach(self, index, o, -1, 2, position, 1.0f, 0.0f);
        self->flags |= PS2_GROUP_CATCHING_UP;
        return unit_halt(o, view) < 0 ? -1 : 1;
    }
    moving = ps2_func_1D8FD0(self) == 1;
    TRY(calm = ps2_func_1B9220(view, o->id));
    if (calm == 1 && place->state == 3 && (moving || ps2_func_1D9020(self) == 1))
        place->state = 0;
    else if (calm == 0) {
        member->f26 = 0;
        return member_pause(o, view);
    }
    if ((int64_t)place->time < (int64_t)view->registry->timestamp) {
        int placed = 0;
        if (place->state == 1) {
            place->state = 2;
            TRY(unit_halt(o, view));
        }
        if (place->state == 2) {
            placed = !moving;
            if (placed) {
                TRY(view->ops->place(view->ops->context, o, place->goal));
                TRY(face_forward(o, self, view));
            }
            place->state = 3;
        }
        if (place->state == 3) {
            TRY(unit_stand(o, view));
            if (placed)
                TRY(face_forward(o, self, view));
            member->f26 = 0;
            return 1;
        }
    }
    TRY(hits = members_step(self, view, o, place->goal, ids, count));
    return hits < 1 ? member_step(self, view, o, state, place, distance)
                    : member_route(self, view, index, o, place, distance);
}

static int members_to_places(ps2_group_t *self, const ps2_group_view_t *view) {
    int32_t ids[PS2_GROUP_MAX_MEMBERS]; /* 1C09B0: copy made before the orders */
    const int32_t count = self->count;
    memcpy(ids, self->ids, (size_t)count * sizeof *ids);
    if (self->tasks == NULL || self->tasks->tasks == NULL || self->tasks->count < 1)
        return 1;
    for (int i = 0; i < self->count; ++i) {
        ps2_object_t *o = member_of(self, view, i);
        ps2_group_member_t *member = &self->members[i];
        int32_t place;
        if (o == NULL)
            continue;
        place = ps2_func_1B12B0(self->tasks, self->ids[i]);
        if (place == -2)
            return -1;
        if (place == -1) {
            TRY(member_pause(o, view));
            continue;
        }
        if (member->f24 == 1) {
            float step;
            int hits;
            TRY(hits = members_step(self, view, o, self->tasks->tasks[place].goal, self->ids,
                                    self->count));
            if (hits > 0) {
                TRY(ps2_func_333EB0(world_of(view), &step));
                member_set(member, 4, member_float(member, 4) - step);
                if (0.0f < member_float(member, 4) && 0.0f < member_float(member, 5))
                    continue;
            }
            TRY(view->leave_group(o));
            member_reset(member);
        }
        TRY(member_turn(self, view, i, &self->tasks->tasks[place], ids, count));
    }
    return 1;
}

/* Members with a route of their own. */
static int members_alone(ps2_group_t *self, const ps2_group_view_t *view) {
    for (int i = 0; i < self->count; ++i) {
        ps2_group_member_t *member = &self->members[i];
        ps2_object_t *o;
        float position[3], last[3], step;
        int32_t status;
        if (member->f24 == 0 || (o = member_of(self, view, i)) == NULL)
            continue;
        if (member->f25 == 2) {
            TRY(unit_halt(o, view));
            TRY(unit_stand(o, view));
            TRY(ps2_func_333EB0(world_of(view), &step));
            member_set(member, 4, member_float(member, 4) - step);
            if (member_float(member, 4) <= 0.0f) {
                member_reset(member);
                TRY(view->leave_group(o));
            }
            continue;
        }
        TRY(view->ops->tick(view->ops->context, o, &status));
        if (status != 0) {
            member_reset(member);
            continue;
        }
        TRY(view->ops->walk(view->ops->context, o, 0));
        unit_position(o, position);
        memcpy(last, &member->words[6], sizeof last);
        member_set(member, 5, member_float(member, 5) - flat_distance(position, last));
        member_set3(member, 6, position);
    }
    return 1;
}

/* ---- turn --------------------------------------------------------------- */

/* The group starts in another direction. */
static int new_direction(ps2_group_t *self, const ps2_group_view_t *view, const float before[3]) {
    float angle;
    int reassigned = 0;
    TRY(ps2_func_3154A0(self->forward, before, &angle));
    if (fabsf(angle) <= QUARTER_PI) {
        if (ps2_group_flag(self, 1))
            TRY(ps2_func_1BAC00(self, view, 100.0f));
    } else {
        ps2_func_1B5A30(&self->trail);
        TRY(ps2_func_1BAC00(self, view, 100.0f));
        TRY(ps2_func_1B9930(self, view, -1));
        if (self->tasks != NULL) {
            ps2_func_1B2F90(self->tasks);
            ps2_func_1B3270(self->tasks, self, view);
        }
    }
    TRY(ps2_func_1D9110(self, view));
    TRY(ps2_func_1D92F0(self, view, 1));
    if (self->tasks != NULL)
        TRY(ps2_func_1B3AC0(self->tasks, self, view, &reassigned, 0));
    self->flags &= ~(uint32_t)PS2_GROUP_NEW_DIRECTION;
    return 1;
}

int ps2_func_1B7950(ps2_group_t *self, const ps2_group_view_t *view) {
    float before[3];
    int32_t count;
    int reform = 0, refill = 0, over = 0, idle;
    TRY(bound(view));
    if (self->ids == NULL || self->count < 1 || (self->flags & PS2_GROUP_FINISHED))
        return 0;
    nearest_leader(self, view);
    if (self->leader == -1)
        return 0;
    if (ps2_group_flag(self, 1) && !(self->flags & PS2_GROUP_PLACED) &&
        !(self->tasks != NULL && self->tasks->type == 0))
        TRY(ps2_func_1BA6D0(self, view));
    buckets_drop_empty(&self->buckets);
    memcpy(before, self->forward, sizeof before);
    TRY(ps2_func_1D92F0(self, view, self->flags & PS2_GROUP_NEW_DIRECTION ? 0 : 1));
    if (self->flags & PS2_GROUP_NEW_DIRECTION)
        TRY(new_direction(self, view, before));
    count = self->count;
    TRY(ps2_func_1B9F40(self, view, 1));
    if (self->tasks != NULL)
        TRY(ps2_func_1B4260(self->tasks, view));
    if (count != self->count) {
        if (self->command == 9 && self->tasks != NULL && self->tasks->type == 6)
            refill = 1;
        else if (6.0f < self->calm)
            reform = 1;
        else
            self->flags |= PS2_GROUP_REFORM;
    }
    if ((self->flags & PS2_GROUP_REFORM) && 6.0f < self->calm) {
        reform = 1;
        self->flags &= ~(uint32_t)(PS2_GROUP_REFORM | PS2_GROUP_MEMBERS_CHANGED);
    }
    if ((self->flags & PS2_GROUP_MEMBERS_CHANGED) && 6.0f < self->calm) {
        TRY(idle = ps2_func_1BBE40(self, view, 0));
        if (idle == 1) {
            reform = 1;
            self->flags &= ~(uint32_t)PS2_GROUP_MEMBERS_CHANGED;
        }
    }
    if (self->count > 0 && self->command != -1)
        over = self->command == 1   ? turn_walk(self, view, &reform)
               : self->command == 9 ? turn_attack(self, view, &reform)
                                    : turn_task(self, view, &reform);
    if (over != 0)
        return over < 0 ? -1 : 0;
    if (refill && self->tasks != NULL)
        ps2_func_1B3910(self->tasks, self, view);
    else if (reform)
        TRY(ps2_func_1B9930(self, view, -1));
    self->flags &= ~(uint32_t)PS2_GROUP_CATCHING_UP;
    TRY(members_to_places(self, view));
    TRY(members_alone(self, view));
    TRY(idle = ps2_func_1BBE40(self, view, 0));
    if (idle == 1) {
        self->idle_ms += view->registry->step_ms;
        if ((uint32_t)self->idle_ms > 3000u)
            idle_restart(self);
    } else
        idle_restart(self);
    return self->count > 0;
}

int ps2_group_player_turn(ps2_group_view_t *view, int32_t player) {
    ps2_group_t *g, *next;
    TRY(bound(view));
    for (g = view->sentinel->next; g != view->sentinel; g = next) {
        int alive;
        next = g->next;
        if (g->player != player)
            continue;
        TRY(alive = ps2_func_1B7950(g, view));
        next = g->next;
        TRY(alive ? ps2_func_1B8620(g) : ps2_group_destroy(g, view));
    }
    return 1;
}

/* ---- commands ------------------------------------------------------------ */

int ps2_func_1B7860(ps2_group_t *self, const int32_t *ids, int32_t count) {
    free(self->siblings);
    self->sibling_count = 0;
    self->siblings = malloc((size_t)(count > 0 ? count : 1) * sizeof *ids);
    if (self->siblings == NULL)
        return order_error("no memory for the groups of an order");
    if (count > 0)
        memcpy(self->siblings, ids, (size_t)count * sizeof *ids);
    self->sibling_count = count;
    return 1;
}

/* Groups of the same order that meet become one. */
int ps2_func_333930(ps2_group_view_t *view) {
    TRY(bound(view));
    for (ps2_group_t *g = view->sentinel->next; g != view->sentinel; g = g->next) {
        if (g->count < 1)
            continue;
        for (int i = 0; i < g->sibling_count; ++i) {
            ps2_group_t *other;
            float x, z;
            if (g->siblings[i] == -1 || g->siblings[i] == g->id)
                continue;
            TRY(ps2_func_333B30(view, g->siblings[i], &other));
            if (other == NULL) {
                g->siblings[i] = -1;  /* 1B7900 */
                continue;
            }
            x = g->position[0] - other->position[0];
            z = g->position[2] - other->position[2];
            if (!(z * z + x * x < 9.0f))
                continue;
            while (other->count > 0) {
                const int before = other->count;
                TRY(ps2_func_1B86F0(g, view, other->ids[0], -1));
                if (other->count == before)
                    break;            /* the original hangs with a full group */
            }
            TRY(ps2_func_1B7690(g, view));
        }
    }
    return 1;
}

/* Group that all the units share, or -1. */
int32_t ps2_func_333D10(const ps2_group_view_t *view, const int32_t *ids, int32_t count) {
    int32_t group = -1;
    if (ids == NULL)
        return -1;
    for (int32_t i = 0; i < count; ++i) {
        const ps2_object_t *o = unit_of(view, ids[i]);
        if (o == NULL)
            continue;
        if (o->f64 == -1)
            return -1;
        if (i == 0)
            group = o->f64;
        else if (group != o->f64)
            return -1;
    }
    return group;
}

static int split_single(ps2_group_split_t *split, int32_t id) { /* 1A0500 */
    if (split->single_count >= PS2_GROUP_SPLIT)
        return 0;
    split->singles[split->single_count++] = id;
    return 1;
}

static int split_cluster(ps2_group_split_t *split, const int32_t *ids, int32_t count) { /* 1A05C0 */
    if (count < 2)
        return split_single(split, ids[0]);
    if (split->cluster_count >= PS2_GROUP_SPLIT || count > PS2_GROUP_SPLIT)
        return 0;
    memcpy(split->clusters[split->cluster_count], ids, (size_t)count * sizeof *ids);
    split->cluster_size[split->cluster_count++] = count;
    return 1;
}

static int is_worker(const ps2_object_t *o) {
    return o->master->unit_class == 4 || o->master->unit_class == 0x3A;
}

/* Units that may go together: near enough, and workers with workers. */
static int go_together(const ps2_object_t *a, const ps2_object_t *b) {
    float p[3], q[3];
    if (is_worker(a) != is_worker(b))
        return 0;
    unit_position(a, p);
    unit_position(b, q);
    return flat_distance(p, q) <= CLUSTER_DISTANCE;
}

int ps2_func_1A0660(const ps2_group_view_t *view, float x, float y, const int32_t *ids,
                    int32_t count, const ps2_object_t *target, int anywhere,
                    ps2_group_split_t *split) {
    int32_t left[PS2_GROUP_SPLIT], members[PS2_GROUP_SPLIT];
    const ps2_object_t *first;
    split->player = -1;
    split->single_count = split->cluster_count = 0;
    if (ids == NULL || count < 1)
        return 1;
    if (count > PS2_GROUP_SPLIT)
        return order_error("too many units in a command");
    first = unit_of(view, ids[0]);
    if (first == NULL || first->owner == NULL)
        return 1;
    split->player = first->owner->number;
    for (int32_t i = 0; i < count; ++i)
        left[i] = unit_of(view, ids[i]) != NULL ? ids[i] : -1;
    for (int32_t i = 0; i < count; ++i) { /* those already in a group */
        ps2_group_t *group;
        int32_t n = 1;
        if (left[i] == -1)
            continue;
        TRY(ps2_func_333B30(view, unit_of(view, left[i])->f64, &group));
        if (group == NULL)
            continue;
        members[0] = left[i];
        left[i] = -1;
        for (int32_t k = 0; k < count; ++k)
            if (left[k] != -1 && ps2_func_1C0440(group, left[k]) >= 0) {
                members[n++] = left[k];
                left[k] = -1;
            }
        (void)split_cluster(split, members, n);
    }
    for (int32_t i = 0; i < count; ++i) { /* those that always go alone */
        const ps2_object_t *o = left[i] == -1 ? NULL : unit_of(view, left[i]);
        int16_t c;
        int alone;
        if (o == NULL)
            continue;
        c = o->master->unit_class;
        alone = c == 4 || c == 0x3A || c == 0x15 || c == 2 || c == 0x14 || c == 0x16 ||
                c == 0x35 || c == 0x36;
        if (!alone && !anywhere && (target != NULL || x != -1.0f)) {
            const float reach = o->master->los > LINE_DISTANCE ? o->master->los : LINE_DISTANCE;
            float distance;
            TRY(target != NULL ? ps2_func_2690D0(o, target, &distance)
                               : ps2_func_269190(o, x, y, 0.0f, &distance));
            alone = distance <= reach;
        }
        if (alone && split_single(split, o->id))
            left[i] = -1;
    }
    for (;;) { /* the rest, starting by who has more around */
        int32_t n = 0, best = 0, chosen = -1;
        const ps2_object_t *o;
        for (int32_t i = 0; i < count; ++i) {
            int32_t around = 1;
            if (left[i] == -1)
                continue;
            o = unit_of(view, left[i]);
            for (int32_t k = 0; k < count; ++k)
                if (k != i && left[k] != -1 && go_together(o, unit_of(view, left[k])))
                    ++around;
            if (best < around) {
                best = around;
                chosen = i;
            }
        }
        if (chosen < 0)
            return 1;
        o = unit_of(view, left[chosen]);
        members[n++] = left[chosen];
        left[chosen] = -1;
        for (int32_t k = 0; k < count; ++k)
            if (left[k] != -1 && go_together(o, unit_of(view, left[k]))) {
                members[n++] = left[k];
                left[k] = -1;
            }
        (void)split_cluster(split, members, n);
    }
}

int ps2_group_order_clusters(ps2_group_view_t *view, const ps2_group_split_t *split,
                             ps2_group_order_t order, void *context) {
    int32_t made[PS2_GROUP_SPLIT], count = 0;
    TRY(bound(view));
    for (int32_t i = 0; i < split->cluster_count; ++i) {
        const int32_t *ids = split->clusters[i], size = split->cluster_size[i];
        const int32_t id = ps2_func_333D10(view, ids, size);
        ps2_group_t *group = NULL;
        if (id != -1)
            TRY(ps2_func_333B30(view, id, &group));
        if (id == -1 || (group != NULL && group->count != size)) {
            group = ps2_group_create(view);
            if (group == NULL)
                continue;
            group->player = (int16_t)split->player;
            for (int32_t k = 0; k < size; ++k)
                TRY(ps2_func_1B86F0(group, view, ids[k], -1));
            TRY(ps2_func_1B9F40(group, view, 0));
            TRY(ps2_func_1BA6D0(group, view));
        }
        if (group == NULL)
            continue;
        made[count++] = group->id;
        group->order = view->order_number;
        TRY(order(group, view, context));
    }
    for (int32_t i = 0; i < count; ++i) {
        ps2_group_t *group;
        TRY(ps2_func_333B30(view, made[i], &group));
        if (group != NULL)
            TRY(ps2_func_1B7860(group, made, count));
    }
    ++view->order_number;
    return 1;
}

/* ---- saved games -------------------------------------------------------- */

int ps2_group_save(const ps2_group_t *self, const ps2_group_view_t *view, ps2_group_saved_t *out) {
    const ps2_path_chain_t *chain = self->fA8;
    ps2_path_node_t *node;
    memset(out, 0, sizeof *out);
    if (self->count > PS2_GROUP_MAX_MEMBERS || self->sibling_count > PS2_GROUP_SPLIT)
        return order_error("a group is too big to be saved");
    out->state = *self;
    out->state.next = out->state.prev = NULL;
    out->state.sibling_count = 0;
    for (int i = 0; i < self->sibling_count; ++i)
        if (self->siblings[i] != -1)
            out->siblings[out->state.sibling_count++] = self->siblings[i];
    for (int i = 0; i < self->count; ++i) {
        out->ids[i] = self->ids[i];
        out->retries[i] = self->members[i].f26;
    }
    out->formation = self->tasks != NULL ? self->tasks->type : -1;
    while (chain != NULL && chain->child != NULL)
        chain = chain->child;
    if (chain == NULL)
        return 1;
    node = chain->node;
    if (node == NULL && chain->f0C != -1)
        TRY(ps2_func_3334A0(world_of(view), chain->f0C, &node));
    if (node == NULL)
        return 1;
    if ((int8_t)node->f20 > PS2_GROUP_SAVED_POINTS)
        return order_error("the route of a group is too long to be saved");
    out->point_count = (int8_t)node->f20;
    out->point = chain->f10;
    out->target = chain->f18;
    out->range = chain->f14;
    out->route_flags = node->f18 & 7u;
    for (int i = 0; i < out->point_count; ++i)
        TRY(ps2_func_1FD4E0(out->points[i], node, i));
    return 1;
}

int ps2_group_load(ps2_group_view_t *view, const ps2_group_saved_t *saved) {
    ps2_path_world_view_t *world;
    const uint32_t random = ps2_random_get_state();
    const int32_t next_id = view->next_id;
    ps2_group_t *self = ps2_group_create(view), kept;
    int32_t solid = -1;
    ps2_func_119858(random);
    view->next_id = next_id;
    if (self == NULL)
        return order_error("no room for a saved group");
    world = world_of(view);
    kept = *self;
    *self = saved->state;
    self->next = kept.next;
    self->prev = kept.prev;
    self->buckets = kept.buckets;
    self->buckets.sentinel.next = self->buckets.sentinel.prev = &self->buckets.sentinel;
    self->fA8 = kept.fA8;
    self->motion_gate_70 = kept.motion_gate_70;
    self->trail = kept.trail;
    self->ids = NULL;
    self->members = NULL;
    self->away = NULL;
    self->siblings = NULL;
    self->waypoints = NULL;
    self->waypoint_count = self->waypoint_capacity = 0;
    self->tasks = self->previous = NULL;
    self->capacity = 0;
    self->count = 0;
    memset(&self->layout, 0, sizeof self->layout);
    if (self->command == 9 && self->target != -1) {
        const ps2_object_t *target = unit_of(view, self->target);
        if (target != NULL && target->pool_type == 0x50)
            solid = target->id;
    }
    TRY(ps2_func_1C0490(self, saved->state.count));
    for (int i = 0; i < saved->state.count; ++i) {
        ps2_object_t *o = unit_of(view, saved->ids[i]);
        if (o == NULL || o->f64 != self->id)
            return order_error("a saved group lost one of its units");
        self->ids[i] = saved->ids[i];
        self->members[i].f26 = (int16_t)saved->retries[i];
        ++self->count;
        TRY(ps2_func_1B6710(&self->buckets, view, o->id, solid));
    }
    TRY(ps2_func_1B7860(self, saved->siblings, saved->state.sibling_count));
    if (saved->point_count > 0) {
        ps2_path_node_t *node = ps2_func_333500(world);
        if (node == NULL)
            return order_error("no room for the route of a saved group");
        for (int i = 0; i < saved->point_count; ++i)
            TRY(ps2_func_1FD630(node, saved->points[i]));
        node->f18 = saved->route_flags;
        TRY(ps2_func_1FD770(node, view->motion->scratch));
        TRY(ps2_func_1FCF40(world, self->fA8, node, saved->range, saved->target));
        self->fA8->f25 = 2;
        self->fA8->f10 = saved->point;
    }
    nearest_leader(self, view);
    if (saved->formation >= 0)
        TRY(ps2_func_1B9930(self, view, saved->formation));
    self->flags = saved->state.flags;
    self->leader = saved->state.leader;
    return 1;
}
