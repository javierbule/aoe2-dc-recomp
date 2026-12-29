#ifndef AOE2DC_PS2_GROUP_MOVE_H
#define AOE2DC_PS2_GROUP_MOVE_H

#include "ps2_formation.h"

/* Movement of a group as one body, original base class 4D9610.
 * Functions return 1/0 as the original ones and -1 on a native error. */

void ps2_group_motion_init(ps2_group_t *self);                          /* 1D8AF0 */
int ps2_group_flag(const ps2_group_t *self, int bit);                   /* vt+8C, 1C0D80 */
void ps2_group_set_flag(ps2_group_t *self, int bit, int on);            /* vt+90, 1C0D10 */
void ps2_group_set_position(ps2_group_t *self, const float point[3]);   /* vt+10, 1BA880 */
int ps2_func_1D8CA0(ps2_group_t *self, const float forward[3], const float up[3], int commit);
void ps2_func_1D9070(ps2_group_t *self);                                /* vt+74, halt */
int ps2_func_1D90C0(ps2_group_t *self, const ps2_group_view_t *view);   /* vt+78, halt and forget */
int ps2_func_1D9020(const ps2_group_t *self);
int ps2_func_1D9110(ps2_group_t *self, const ps2_group_view_t *view);
/* Node of the main route of the group; *node is NULL without one. */
int ps2_func_1D91D0(const ps2_group_t *self, const ps2_group_view_t *view, ps2_path_node_t **node);
int ps2_func_1D9250(const ps2_group_t *self, const ps2_group_view_t *view);
void ps2_func_1D93C0(ps2_group_t *self);
int ps2_func_1DACD0(const float goal[3], const float current[3], const float point[3]);
int ps2_func_1D9430(ps2_group_t *self, const ps2_group_view_t *view, int limited);
int ps2_func_1D92F0(ps2_group_t *self, const ps2_group_view_t *view, int limited);
int ps2_func_1B8620(ps2_group_t *self);                                 /* vt+80 */

#endif
