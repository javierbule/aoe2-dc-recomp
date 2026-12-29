/* Movement of a group as one body, original 1D8AF0..1DB0E0 of AGE2.ELF. */
#include "ps2_group_move.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "ps2_math.h"
#include "ps2_path.h"
#include "ps2_tribe.h"

#define EPSILON 0x1.ad7f2ap-24f       /* 4E2824 */

static int move_error(const char *message) {
    fprintf(stderr, "ps2_group_move: %s\n", message);
    return -1;
}

static float length3(const float v[3]) {
    return sqrtf(v[2] * v[2] + (v[0] * v[0] + v[1] * v[1]));
}

static void subtract(float out[3], const float a[3], const float b[3]) {
    for (int i = 0; i < 3; ++i)
        out[i] = a[i] - b[i];
}

static void normalise(float v[3]) {
    const float length = length3(v);
    for (int i = 0; i < 3; ++i)
        v[i] /= length;
}

static void copy3(float out[3], const float in[3]) {
    memcpy(out, in, 3 * sizeof(float));
}

/* ---- state -------------------------------------------------------------- */

int ps2_group_flag(const ps2_group_t *self, int bit) {
    return bit >= 0 && bit < 32 && (self->fAC & (UINT32_C(1) << bit)) != 0;
}

void ps2_group_set_flag(ps2_group_t *self, int bit, int on) {
    if (bit < 0 || bit >= 32)
        return;
    if (on == 1)
        self->fAC |= UINT32_C(1) << bit;
    else
        self->fAC &= ~(UINT32_C(1) << bit);
}

void ps2_group_set_position(ps2_group_t *self, const float point[3]) {
    memmove(self->next_position, point, sizeof self->next_position);
    copy3(self->position, self->next_position);
}

int ps2_func_1D8CA0(ps2_group_t *self, const float forward[3], const float up[3], int commit) {
    float f[3], u[3], r[3];
    const float dot = forward[2] * up[2] + (forward[0] * up[0] + forward[1] * up[1]);
    if (dot < -0.05f || 0.05f < dot)
        return 0;
    copy3(f, forward);
    copy3(u, up);
    r[0] = u[1] * f[2] - u[2] * f[1];
    r[1] = u[2] * f[0] - u[0] * f[2];
    r[2] = u[0] * f[1] - u[1] * f[0];
    normalise(f);
    normalise(u);
    normalise(r);
    copy3(self->next_forward, f);
    copy3(self->next_up, u);
    copy3(self->next_right, r);
    if (commit == 1) {
        copy3(self->forward, f);
        copy3(self->up, u);
        copy3(self->right, r);
    }
    ps2_group_set_flag(self, 0, 1);
    return 1;
}

void ps2_group_motion_init(ps2_group_t *self) {
    static const float forward[3] = {1.0f, 0.0f, 0.0f}, up[3] = {0.0f, 1.0f, 0.0f};
    memset(self->position, 0, sizeof self->position);
    memset(self->next_position, 0, sizeof self->next_position);
    self->f64 = self->f68 = self->f6C = self->f78 = self->fA0 = self->fB0 = 0.0f;
    self->f98 = self->f9C = self->fA4 = FLT_MAX;
    self->fA8 = NULL;
    self->fAC = 0;
    self->fB4 = 0;
    self->leader = -1;
    (void)ps2_func_1D8CA0(self, forward, up, 1);
    ps2_group_set_flag(self, 1, 1);
}

void ps2_func_1D9070(ps2_group_t *self) {
    self->f6C = 0.0f;
    self->f64 = self->f68 = 0.0f;
}

static ps2_path_world_view_t *world_of(const ps2_group_view_t *view) {
    return view != NULL && view->motion != NULL ? view->motion->game_world : NULL;
}

int ps2_func_1D90C0(ps2_group_t *self, const ps2_group_view_t *view) {
    ps2_func_1D9070(self);
    return self->fA8 == NULL ? 1 : ps2_func_1FCD90(world_of(view), self->fA8) < 0 ? -1 : 1;
}

int ps2_func_1D9020(const ps2_group_t *self) {
    return self->fA8 != NULL && (self->fA8->f26 == 1 || self->fA8->f26 == 2);
}

/* A new order drops the partial routes and leaves the main one to be redone. */
int ps2_func_1D9110(ps2_group_t *self, const ps2_group_view_t *view) {
    ps2_path_chain_t *chain = self->fA8;
    if (chain == NULL || chain->child == NULL)
        return 1;
    while (chain != NULL && chain->f25 != 2 && chain->child != NULL) {
        ps2_path_chain_t *next = chain->child;
        chain->child = NULL;
        self->fA8 = next;
        if (ps2_func_1FC610(world_of(view), chain) < 0)
            return -1;
        chain = next;
    }
    if (chain->f25 != 2)
        return ps2_func_1FCD90(world_of(view), chain) < 0 ? -1 : 1;
    chain->f10 = 1;
    chain->f26 = 2;
    chain->f27 = 10;
    return 1;
}

int ps2_func_1D91D0(const ps2_group_t *self, const ps2_group_view_t *view, ps2_path_node_t **node) {
    ps2_path_chain_t *chain;
    *node = NULL;
    if (self->fA8 == NULL || (chain = ps2_func_1FCE60(self->fA8)) == NULL)
        return 1;
    *node = chain->node;
    if (*node == NULL && chain->f0C != -1)
        return ps2_func_3334A0(world_of(view), chain->f0C, node) < 0 ? -1 : 1;
    return 1;
}

int ps2_func_1D9250(const ps2_group_t *self, const ps2_group_view_t *view) {
    ps2_path_node_t *node;
    if (ps2_func_1D91D0(self, view, &node) < 0)
        return -1;
    return node != NULL && (int8_t)node->f20 - 1 <= ps2_func_1FCE60(self->fA8)->f10;
}

void ps2_func_1D93C0(ps2_group_t *self) {
    ps2_group_set_flag(self, 0, 0);
    if (ps2_group_flag(self, 1))
        ps2_group_set_flag(self, 1, 0);
}

/* 0 on the way, 1 reaches the point in this step, 2 already there. */
int ps2_func_1DACD0(const float goal[3], const float current[3], const float point[3]) {
    float before[3], after[3], step[3], distance, advance;
    subtract(before, goal, current);
    subtract(after, goal, point);
    subtract(step, point, current);
    before[1] = after[1] = 0.0f;
    distance = length3(before);
    advance = length3(step);
    if (!(distance < advance))
        return 0;
    if (distance < length3(after))
        return 2;
    return advance < 0.1f ? 2 : 1;
}

/* ---- route -------------------------------------------------------------- */

#define TRY(call) do { if ((call) < 0) return -1; } while (0)

/* Gives up the route: 1FD040, 1FCD90 and halt. */
static int route_lost(ps2_group_t *self, ps2_path_world_view_t *world) {
    TRY(ps2_func_1FD040(world, self->fA8));
    TRY(ps2_func_1FCD90(world, self->fA8));
    ps2_func_1D9070(self);
    return 0;
}

static int route_done(ps2_group_t *self, ps2_path_world_view_t *world) {
    TRY(ps2_func_1FCD90(world, self->fA8));
    ps2_func_1D9070(self);
    return 1;
}

/* Leaves the current partial route and continues with the one below it. */
static int route_pop(ps2_group_t *self, ps2_path_world_view_t *world) {
    ps2_path_chain_t *next = self->fA8->child;
    self->fA8->child = NULL;
    TRY(ps2_func_1FC610(world, self->fA8));
    self->fA8 = next;
    return 1;
}

/* Members of the group of the leader, or the leader alone. */
static int companions(const ps2_group_view_t *view, const ps2_object_t *leader, int32_t *self_id,
                      const int32_t **ids, int32_t *count) {
    ps2_group_t *group;
    TRY(ps2_func_333B30(view, leader->f64, &group));
    *self_id = leader->id;
    *ids = group != NULL ? group->ids : self_id;
    *count = group != NULL ? group->count : 1;
    return 1;
}

static float flat_distance(const float a[3], const float b[3]) {
    const float x = a[0] - b[0], z = a[2] - b[2];
    return sqrtf(z * z + x * x);
}

/* Route to the point of the current chain. Returns the original "found"
 * word; *built has less than two points when there is no usable route. */
static int32_t route_search(ps2_group_t *self, const ps2_group_view_t *view, ps2_object_t *leader,
                            const float goal[3], float target_distance, ps2_path_node_t *built,
                            int *by_grid) {
    const ps2_object_motion_tick_view_t *m = view->motion;
    ps2_path_chain_t *chain = self->fA8;
    const float distance = flat_distance(goal, self->position);
    const int32_t *ids;
    int32_t own, count, found = 0;
    *by_grid = 0;
    if (chain->f25 == 2 && *m->grid_enabled && 5.0f < distance) {
        ps2_path_grid_view_t *grid;
        TRY(ps2_func_1D7BB0(m->cache, leader->master, &grid));
        if (grid == NULL) {
            TRY(ps2_func_1FD540(built, self->position));
            TRY(ps2_func_1FD630(built, goal));
            found = 1;
        } else {
            const ps2_object_t *target = ps2_func_332E60(view->registry, chain->f18);
            float extent = leader->master->size_x;
            int result;
            if (target != NULL && target->master != NULL)
                extent = target->master->size_x + leader->master->size_x;
            if (m->detached == NULL || *m->detached != NULL)
                return move_error("unrecovered search of a group");
            result = ps2_func_1D2DE0(grid, built, 0, NULL, 0, self->position[0], self->position[2],
                                     goal[0], goal[2], extent, chain->f14, m->detached);
            if (result < 0)
                return -1;
            result &= 0xff;
            if (result != 3 && result != 4 && result != 0) {
                found = 1;
                TRY(ps2_func_1DBC70(leader, m->point, built));
            }
        }
        TRY(ps2_func_1FD770(built, m->scratch));
        built->f14 = view->registry->timestamp;
    }
    *by_grid = found;
    if ((!found || (int8_t)built->f20 < 3) && *m->polygon_enabled && distance <= 10.0f) {
        const int16_t bank = leader->master->terrain_effect_id;
        int result;
        if (m->terrain == NULL || m->terrain->costs == NULL || bank < 0 ||
            (size_t)bank >= m->terrain->cost_bank_count)
            return move_error("missing terrain costs of a group");
        built->f20 = 0;
        *by_grid = 0;
        TRY(companions(view, leader, &own, &ids, &count));
        result = ps2_func_1FE0A0(m->collision, self->position, goal, chain->f18, ids, count,
                                 m->allowed, 0, m->allowed_slots, built, leader->master->size_x,
                                 chain->f14, m->terrain->costs[bank],
                                 (size_t)m->terrain->cost_count, 0, leader->owner->number);
        if (result < 0)
            return -1;
        TRY(ps2_func_1FD770(built, m->scratch));
        built->f14 = leader->owner->registry->timestamp;
        if (result != 3 && result != 4 && EPSILON < built->f10)
            found = 1;
    }
    if (!found && (distance < 1.0f || target_distance < 1.0f)) {
        TRY(companions(view, leader, &own, &ids, &count));
        TRY(ps2_func_1DB890(leader, m->segment, self->position, goal, ids, count, 1.0f, 1));
        if (m->point->workspace->count == 0) {
            built->f20 = 0;
            TRY(ps2_func_1FD540(built, self->position));
            TRY(ps2_func_1FD630(built, goal));
            built->f14 = view->registry->timestamp;
            TRY(ps2_func_1FD770(built, m->scratch));
            found = 1;
        }
    }
    if ((!found || (int8_t)built->f20 < 2 || built->f10 < 0.01f) && *m->tile_enabled) {
        int result;
        built->f20 = 0;
        result = ps2_func_1FF060(m->tile, ps2_func_123350(self->position[0]),
                                 ps2_func_123350(self->position[2]), ps2_func_123350(goal[0]),
                                 ps2_func_123350(goal[2]), leader, chain->f18, NULL, chain->f14,
                                 -1, -1, built, 0);
        if (result < 0)
            return -1;
        found = result & 0xff;
        built->f14 = leader->owner->registry->timestamp;
        TRY(ps2_func_1FD770(built, m->scratch));
        if (built->f10 < EPSILON)
            found = 0;
        else {
            float end[3];
            TRY(ps2_func_1FD4E0(end, built, (int8_t)built->f20 - 1));
            if (distance < flat_distance(goal, end)) {
                built->f20 = 0;
                built->f10 = 0.0f;
            }
        }
    }
    return found;
}

/* Objects in the way of this step. *yields counts those that arrived after the
 * route was made; *only_target says that the target is the only one. */
static int step_hits(ps2_group_t *self, const ps2_group_view_t *view, ps2_object_t *leader,
                     const ps2_path_node_t *node, const float point[3], int *yields,
                     int *only_target) {
    const ps2_object_motion_tick_view_t *m = view->motion;
    ps2_object_point_workspace_t *hits = m->point->workspace;
    ps2_group_t *group;
    int target_hit = 0;
    *yields = *only_target = 0;
    TRY(ps2_func_1DBB80(m->ignored));
    TRY(ps2_func_1DBB90(leader, m->ignored));
    TRY(ps2_func_333B30(view, leader->f64, &group));
    if (group != NULL)
        for (int i = 0; i < group->count; ++i) {
            ps2_object_t *member = ps2_func_332E60(view->registry, group->ids[i]);
            if (member != NULL)
                TRY(ps2_func_1DBB90(member, m->ignored));
        }
    TRY(ps2_func_1DB890(leader, m->segment, self->position, point, m->ignored->ids,
                        m->ignored->count, 1.0f, 0));
    for (int i = 0; i < hits->count; ++i) {
        const ps2_path_node_t *last;
        ps2_object_t *other;
        int32_t priority;
        int known;
        if (hits->records[i] == NULL)
            return move_error("invalid collision record of a group");
        if (hits->records[i]->object == NULL)
            continue;
        other = ps2_func_332E60(view->registry, hits->records[i]->object->id);
        if (other == NULL)
            continue;
        TRY(known = ps2_func_1FD9D0(node, other->id));
        if (known == 1)
            continue;
        last = ps2_func_1FCE30(self->fA8);
        if (last != NULL) {
            TRY(known = ps2_func_1FD9D0(last, other->id));
            if (known == 1)
                continue;
        }
        if (self->fA8->f18 >= 0 && other->id == self->fA8->f18)
            target_hit = 1;
        if (other->vtable == NULL || other->vtable->motion_priority == NULL ||
            other->vtable->motion_priority(other, &priority) != 1)
            return move_error("missing priority of an object in the way");
        if ((uint32_t)node->f14 < (uint32_t)priority)
            ++*yields;
    }
    *only_target = hits->count == 1 && target_hit;
    return 1;
}

/* 1DAFE0: turns the pending forward and right around the pending up. */
static int turn(ps2_group_t *self, const ps2_object_motion_tick_view_t *m, float angle) {
    float matrix[12], v[3];
    if (!(EPSILON < fabsf(angle)))
        return 1;
    TRY(ps2_func_1D7ED0(matrix, self->next_up, angle, m->half_sine));
    TRY(ps2_func_1D8000(v, matrix, self->next_forward));
    normalise(v);
    copy3(self->next_forward, v);
    TRY(ps2_func_1D8000(v, matrix, self->next_right));
    normalise(v);
    copy3(self->next_right, v);
    ps2_group_set_flag(self, 0, 1);
    return 1;
}

int ps2_func_1D9430(ps2_group_t *self, const ps2_group_view_t *view, int limited) {
    const ps2_object_motion_tick_view_t *m = view->motion;
    ps2_path_world_view_t *world;
    ps2_object_t *leader;
    float step;
    if (self->fA8 == NULL)
        return 0;
    if (m == NULL || (world = m->game_world) == NULL || m->grid_enabled == NULL ||
        m->polygon_enabled == NULL || m->tile_enabled == NULL || m->point == NULL ||
        m->point->workspace == NULL)
        return move_error("unbound world of a moving group");
    TRY(ps2_func_333EB0(world, &step));
    {
        float wait;
        memcpy(&wait, &self->fA8->f1C, sizeof wait);
        if (0.0f < wait) {
            wait -= step;
            memcpy(&self->fA8->f1C, &wait, sizeof wait);
            if (0.0f < wait) {
                ps2_func_1D9070(self);
                return 0;
            }
            self->fA8->f1C = 0;
        }
    }
    for (int turns = 0; turns < 20; ++turns) {
        ps2_path_chain_t *chain = self->fA8;
        ps2_path_node_t *node = chain->node, *built;
        ps2_object_t *target;
        float target_distance = FLT_MAX, goal[3], direction[3], point[3], reference[3], angle;
        int was_reached, status, yields, only_target;
        if (node == NULL) {
            TRY(ps2_func_3334A0(world, chain->f0C, &node));
            if (node == NULL)
                return 0;
            chain->node = node;
        }
        target = chain->f18 < 0 ? NULL : ps2_func_332E60(view->registry, chain->f18);
        if (target != NULL)
            TRY(ps2_func_269190(target, self->position[0], self->position[2], 0.0f,
                                &target_distance));
        was_reached = (chain->f20 & 4u) != 0;
        if (chain->f20 & 1u) {
            if (chain->f20 & 2u) {
                if (chain->f10 < (int8_t)node->f20) {
                    TRY(ps2_func_1FD4E0(point, node, chain->f10));
                    ps2_group_set_position(self, point);
                }
                TRY(ps2_func_1FD070(chain, 1, 0));
            }
            TRY(ps2_func_1FD070(chain, 0, 0));
            ++chain->f10;
            if (node->f18 & 1u) {
                chain->f10 = ps2_func_1FD830(node, chain->f10 - 1, 1);
                chain->f26 = 2;
            } else {
                float d[3], passed, remaining;
                TRY(ps2_func_1FD4E0(point, node, chain->f10 - 1));
                subtract(d, self->position, point);
                passed = length3(d);
                if (target == NULL)
                    remaining = passed - chain->f14 - 0.1f;
                else {
                    remaining = target_distance;
                    TRY(ps2_func_269190(target, self->position[0], self->position[2], 0.0f,
                                        &remaining));
                    remaining = remaining - chain->f14 - 0.1f;
                    if (chain->f20 & 4u) {
                        remaining = 0.0f;
                        TRY(ps2_func_1FD070(chain, 2, 0));
                    }
                }
                if (chain->f10 < (int8_t)node->f20) {
                    if ((int8_t)chain->f25 > 0)
                        chain->f26 = 2;
                } else if (remaining < EPSILON ||
                           (target == NULL && remaining < 1.0f && chain->f25 != 0) ||
                           passed < EPSILON)
                    chain->f26 = 4;
                else {
                    --chain->f10;
                    chain->f26 = 2;
                }
            }
        }
        if (chain->f26 == 4 || chain->f26 == 5) {
            const int mode = chain->f24;
            if (chain->child == NULL)
                return route_done(self, world);
            if (mode == 1 || was_reached) {
                TRY(route_pop(self, world));
                TRY(ps2_func_1FD070(self->fA8, 0, 1));
                continue;
            }
            if (mode == 2 || mode == 3) {
                TRY(route_pop(self, world));
                self->fA8->f26 = 2;
                if (mode == 2 && self->fA8->node != NULL && (self->fA8->node->f18 & 1u))
                    self->fA8->f10 = ps2_func_1FD830(self->fA8->node, self->fA8->f10, 1);
                continue;
            }
        }
        leader = ps2_func_332E60(view->registry, self->leader);
        if (leader == NULL || leader->master == NULL || leader->owner == NULL)
            return move_error("group without a leader");
        if (chain->f26 == 2) {
            ps2_path_chain_t *added;
            ps2_path_node_t *last;
            int32_t found;
            int by_grid;
            if (limited == 1) {
                const int allowed = ps2_func_2030D0(leader->owner, self->fB4);
                if (allowed < 0)
                    return -1;
                if (allowed == 0) {
                    ps2_func_1D9070(self);
                    ++self->fB4;
                    return 0;
                }
            }
            TRY(ps2_func_203120(leader->owner));
            self->fB4 = 0;
            last = ps2_func_1FCE30(chain);
            if (last == NULL)
                TRY(ps2_func_3334A0(world, ps2_func_1FCE00(chain), &last));
            if ((last == NULL || !(last->f18 & 1u)) && ps2_func_1FCF10(chain, 1) < 1)
                return route_lost(self, world);
            if (m->pending_chain == NULL || *m->pending_chain != NULL)
                return move_error("unrecovered route of a group");
            added = ps2_func_1FC4F0(world->pools);
            if (added == NULL)
                return route_lost(self, world);
            *m->pending_chain = added;
            built = ps2_func_333500(world);
            if (built == NULL) {
                *m->pending_chain = NULL;
                TRY(ps2_func_1FC610(world, added));
                return route_lost(self, world);
            }
            TRY(ps2_func_1FD4E0(goal, node, chain->f10));
            found = route_search(self, view, leader, goal, target_distance, built, &by_grid);
            if (found < 0)
                return -1;
            if ((int8_t)built->f20 < 2) {
                *m->pending_chain = NULL;
                TRY(ps2_func_1FC610(world, added));
                TRY(ps2_func_333660(world, built));
                if (found == 1) {
                    if (!(node->f18 & 1u))
                        return route_done(self, world);
                    TRY(ps2_func_1FD070(chain, 0, 1));
                } else if (chain->f10 < (int8_t)node->f20 - 1) {
                    TRY(ps2_func_1FD070(chain, 0, 1));
                } else {
                    int last_point;
                    if (ps2_func_1FCF10(chain, 0) > 0) {
                        ps2_func_1D9070(self);
                        return 0;
                    }
                    if (node->f18 & 1u) {
                        const float wait = 0.5f;
                        memcpy(&chain->f1C, &wait, sizeof wait);
                        return 0;
                    }
                    if ((int8_t)chain->f25 > 1)
                        return route_lost(self, world);
                    TRY(last_point = ps2_func_1FCE90(world, chain));
                    if (last_point != 1)
                        return route_lost(self, world);
                    chain->f26 = 5;
                }
                continue;
            }
            chain->f26 = 0;
            chain->f27 = 10;
            if (chain->f25 == 2 && by_grid == 1) {
                TRY(ps2_func_1FCF40(world, added, built, chain->f14, chain->f18));
                TRY(ps2_func_1FD030(added, chain, found == 1 ? 1 : 2));
                added->f25 = 1;
            } else {
                TRY(ps2_func_1FCFD0(world, added, built));
                TRY(ps2_func_1FD030(added, chain, found == 1 ? 1 : 2));
                added->f25 = 0;
            }
            added->f14 = chain->f14;
            added->f18 = chain->f18;
            self->fA8 = added;
            *m->pending_chain = NULL;
            if (added->f25 == 1 && (*m->polygon_enabled || *m->tile_enabled))
                continue;
            chain = added;
            node = built;
        }
        TRY(ps2_func_1FD4E0(goal, node, chain->f10));
        if (flat_distance(self->position, goal) < EPSILON) {
            TRY(ps2_func_1FD070(chain, 1, 1));
            TRY(ps2_func_1FD070(chain, 0, 1));
            continue;
        }
        subtract(direction, goal, self->position);      /* 1DAB50 */
        direction[1] = 0.0f;
        normalise(direction);
        for (int i = 0; i < 3; ++i)                     /* 1DAAB0 */
            point[i] = self->position[i] + direction[i] * ((self->f6C + step * self->f78) * step);
        status = ps2_func_1DACD0(goal, self->position, point);
        if (status != 0) {
            TRY(ps2_func_1FD070(chain, 1, 1));
            TRY(ps2_func_1FD070(chain, 0, 1));
            if (status == 2)
                continue;
        }
        TRY(step_hits(self, view, leader, node, point, &yields, &only_target));
        if (only_target) {
            TRY(ps2_func_1FD070(chain, 0, 1));
            TRY(ps2_func_1FD070(chain, 2, 1));
            continue;
        }
        if (yields > 0) {
            if (chain->child == NULL)
                return route_done(self, world);
            chain->child->f26 = 2;
            TRY(route_pop(self, world));
            continue;
        }
        if (target != NULL) {
            TRY(ps2_func_269190(target, self->position[0], self->position[2], 0.0f,
                                &target_distance));
            if (fabsf(target_distance - chain->f14) < EPSILON) {
                TRY(ps2_func_1FD070(chain, 0, 1));
                continue;
            }
        } else if (!(node->f18 & 1u) && 0.1f < chain->f14) {
            const ps2_path_node_t *last = ps2_func_1FCE30(chain);
            if (last != NULL) {
                float end[3], d[3];
                TRY(ps2_func_1FD4E0(end, last, (int8_t)last->f20 - 1));
                subtract(d, self->position, end);
                if (length3(d) - chain->f14 < EPSILON)
                    return route_done(self, world);
            }
        }
        copy3(reference, self->forward);
        reference[1] = 0.0f;
        normalise(reference);
        angle = ps2_func_1DAC10(self, step, reference, direction, 1);
        TRY(turn(self, m, angle));
        self->f6C = self->fB0;
        return 1;
    }
    return 0;
}

/* 1DAE30/1DAEC0/1DAF50 */
static void advance(ps2_group_t *self, const float axis[3], float distance) {
    if (!(EPSILON < fabsf(distance)))
        return;
    for (int i = 0; i < 3; ++i)
        self->next_position[i] += distance * axis[i];
    ps2_group_set_flag(self, 0, 1);
}

int ps2_func_1D92F0(ps2_group_t *self, const ps2_group_view_t *view, int limited) {
    float step;
    if (view == NULL || view->motion == NULL)
        return move_error("unbound world of a group");
    TRY(ps2_func_1D9430(self, view, limited));
    TRY(ps2_func_333EB0(view->motion->game_world, &step));
    self->f6C += step * self->f78;
    advance(self, self->next_forward, self->f6C * step);
    advance(self, self->next_right, self->f64 * step);
    advance(self, self->next_up, self->f68 * step);
    copy3(self->position, self->next_position);
    copy3(self->forward, self->next_forward);
    copy3(self->up, self->next_up);
    copy3(self->right, self->next_right);
    return 1;
}

int ps2_func_1B8620(ps2_group_t *self) {
    if (ps2_group_flag(self, 0) &&
        ps2_func_1B57A0(&self->trail, self->next_position, self->next_forward, self->next_up,
                        self->next_right) < 0)
        return -1;
    if (ps2_group_flag(self, 1))
        self->flags |= PS2_GROUP_MEMBERS_CHANGED;
    ps2_func_1D93C0(self);
    return 1;
}
