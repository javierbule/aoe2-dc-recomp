#ifndef AOE2DC_PS2_FORMATION_H
#define AOE2DC_PS2_FORMATION_H

#include "ps2_group.h"

/* Formation of a group: the places of its members around its head.
 *
 * Types (+30): 0 as they stand, 1 column, 2 line, 3 wedge, 4 box, 5 as they
 * stand behind the head, 6 around a target, 7 staggered, 8 flanks.
 * Modes (+32): 0 lines along the walked path, 1 around the group, 2 around the
 * target of the group, 3 fixed offsets.
 * Functions return 1 done, 0 not possible (as the original), -1 error. */

enum { PS2_GROUP_MAX_MEMBERS = 50 };

ps2_group_task_list_t *ps2_formation_create(void);          /* 1B11D0 */
void ps2_formation_free(ps2_group_task_list_t *self);       /* 1B1220 */
int ps2_formation_reserve(ps2_group_task_list_t *self, int32_t count); /* 1B51A0 */
int ps2_formation_reserve_lines(ps2_group_task_list_t *self, int32_t count); /* 1B52F0 */
int ps2_formation_line(ps2_group_line_t *line, int32_t count, int32_t index); /* 1B0F00 */

void ps2_func_1B0780(const ps2_group_view_t *view, float point[3]);
void ps2_func_1B0840(int32_t count, int32_t *cols, int32_t *rows);
void ps2_func_1B0990(int32_t count, int32_t *cols, int32_t *rows);
float ps2_func_1B0D50(const ps2_object_t *object);
int ps2_func_1B4970(float spacing, int32_t count, float (*out)[3], int32_t capacity,
                    float low[3], float high[3]);

int ps2_func_1B1300(ps2_group_task_list_t *self, ps2_group_t *group,
                    const ps2_group_view_t *view, int column,
                    const ps2_group_task_list_t *previous, int staggered, int flanks);
int ps2_func_1B1EA0(ps2_group_task_list_t *self, ps2_group_t *group, const ps2_group_view_t *view);
int ps2_func_1B22A0(ps2_group_task_list_t *self, ps2_group_t *group, const ps2_group_view_t *view,
                    const ps2_group_attack_layout_t *layout);
int ps2_func_1B2510(ps2_group_task_list_t *self, ps2_group_t *group, const ps2_group_view_t *view);
int ps2_func_1B27E0(ps2_group_task_list_t *self, ps2_group_t *group, const ps2_group_view_t *view);
int ps2_func_1B2AA0(ps2_group_task_list_t *self, ps2_group_t *group, const ps2_group_view_t *view);
void ps2_func_1B2F90(ps2_group_task_list_t *self);
void ps2_func_1B2FE0(ps2_group_task_list_t *self, ps2_group_t *group, const ps2_group_view_t *view,
                     const ps2_group_task_list_t *previous);
void ps2_func_1B3270(ps2_group_task_list_t *self, ps2_group_t *group, const ps2_group_view_t *view);
void ps2_func_1B3910(ps2_group_task_list_t *self, ps2_group_t *group, const ps2_group_view_t *view);
int ps2_func_1B3AC0(ps2_group_task_list_t *self, ps2_group_t *group, const ps2_group_view_t *view,
                    int *reassigned, int mirrored);
int ps2_func_1B4260(ps2_group_task_list_t *self, const ps2_group_view_t *view);

int ps2_func_1B5440(const ps2_group_trail_t *self, float distance, float point[3],
                    float forward[3], float right[3]);
int ps2_func_1B57A0(ps2_group_trail_t *self, const float point[3], const float forward[3],
                    const float up[3], const float right[3]);
void ps2_func_1B5A30(ps2_group_trail_t *self);

int32_t ps2_func_1B8DF0(const ps2_group_t *group, const ps2_group_view_t *view, const float point[3],
                        int kind, int master, const int32_t *taken, int taken_count);
int32_t ps2_func_1B8FF0(const ps2_group_t *group, const ps2_group_view_t *view, const float point[3],
                        int kind, const int32_t *taken, int taken_count,
                        const ps2_group_task_list_t *formation, int line);
float ps2_func_1DAC10(const ps2_group_t *self, float step, const float reference[3],
                      const float direction[3], int limited);

#endif
