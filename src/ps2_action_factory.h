#ifndef AOE2DC_PS2_ACTION_FACTORY_H
#define AOE2DC_PS2_ACTION_FACTORY_H

#include "ps2_action.h"
#include "ps2_action_k6A.h"

/* Borrowed external services used by a small subset of action constructors
 * in RGE 138F90 and TRIBE 27FF20 (34A590->34B350, 360080->360FA0,
 * 365FA0->2FEAA0). Constructors do NOT overwrite action->methods; callers
 * must supply pooled action slots with pre-bound method tables when virtual
 * calls (set_target/set_secondary) are needed, or those boundaries diagnose
 * -1 while keeping prior field writes. */
typedef struct ps2_action_factory_view {
    int (*func_34B350)(ps2_action_state_t *self, float *x, float *y, int32_t *result);
    const ps2_action_k6A_view_t *k6A;
    void *game;
    int (*game_2FEAA0)(void *game, int32_t *map_size);
} ps2_action_factory_view_t;

/* Complete RGE and TRIBE action constructors (36 total). Return 1 on success,
 * -1 on diagnosed invalid input or missing borrowed virtual/service. */
int ps2_func_347DE0(ps2_action_state_t *self, ps2_object_t *owner,
                    ps2_object_t *target, const struct ps2_graphic *g64,
                    const struct ps2_graphic *g68, const struct ps2_graphic *g6C,
                    float range, float min_range, int16_t missile_id,
                    int16_t fire_flag, const ps2_action_queue_view_t *view);
int ps2_func_348000(ps2_action_state_t *self, ps2_object_t *owner,
                    float x, float y, float z,
                    const struct ps2_graphic *g64, const struct ps2_graphic *g68,
                    const struct ps2_graphic *g6C, float range, float min_range,
                    int16_t missile_id, int16_t fire_flag,
                    const ps2_action_queue_view_t *view);
int ps2_func_34A590(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, ps2_object_t *target,
                    const ps2_action_queue_view_t *view);
int ps2_func_34B760(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, float x, float y, float z,
                    const ps2_action_queue_view_t *view);
int ps2_func_34BCE0(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, ps2_object_t *target,
                    const ps2_action_queue_view_t *view);
int ps2_func_34BE60(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, float x, float y, float z,
                    const ps2_action_queue_view_t *view);
int ps2_func_34E1E0(ps2_action_state_t *self, ps2_object_t *owner,
                    ps2_object_t *target, const ps2_action_queue_view_t *view);
int ps2_func_34E370(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command,
                    const ps2_action_queue_view_t *view);

int ps2_func_3505E0(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, float x, float y, float z,
                    const ps2_action_queue_view_t *view);
int ps2_func_351190(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, ps2_object_t *target,
                    const ps2_action_queue_view_t *view);
int ps2_func_3511F0(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, float x, float y, float z,
                    const ps2_action_queue_view_t *view);
int ps2_func_352230(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, ps2_object_t *target,
                    const ps2_action_queue_view_t *view);
int ps2_func_3522E0(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, float x, float y, float z,
                    const ps2_action_queue_view_t *view);
int ps2_func_353680(ps2_action_state_t *self, ps2_object_t *owner,
                    ps2_object_t *target, const ps2_action_queue_view_t *view);
int ps2_func_354AD0(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, ps2_object_t *target,
                    const ps2_action_queue_view_t *view);
int ps2_func_354B90(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, float x, float y, float z,
                    const ps2_action_queue_view_t *view);
int ps2_func_356D10(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, ps2_object_t *target,
                    const ps2_action_queue_view_t *view);
int ps2_func_356D90(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, float x, float y, float z,
                    const ps2_action_queue_view_t *view);
int ps2_func_357260(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command,
                    const ps2_action_queue_view_t *view);
int ps2_func_357540(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, ps2_object_t *target,
                    const ps2_action_queue_view_t *view);
int ps2_func_359670(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, ps2_object_t *target,
                    const ps2_action_queue_view_t *view);
int ps2_func_3596F0(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, float x, float y, float z,
                    const ps2_action_queue_view_t *view);
int ps2_func_35A210(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, ps2_object_t *target,
                    const ps2_action_queue_view_t *view);
int ps2_func_35A2E0(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, float x, float y, float z,
                    const ps2_action_queue_view_t *view);
int ps2_func_35CA80(ps2_action_state_t *self, int32_t f48_word,
                    const ps2_action_queue_view_t *view, ps2_object_t *owner);
int ps2_func_35CF40(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, ps2_object_t *target,
                    const ps2_action_queue_view_t *view);
int ps2_func_35E530(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, ps2_object_t *target,
                    const ps2_action_queue_view_t *view);
int ps2_func_35EE90(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, float x, float y, float z,
                    const ps2_action_queue_view_t *view);
int ps2_func_360080(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, ps2_object_t *target,
                    const ps2_action_queue_view_t *view);
int ps2_func_360110(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, float x, float y, float z,
                    const ps2_action_queue_view_t *view);
int ps2_func_361370(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, ps2_object_t *target,
                    const ps2_action_queue_view_t *view);
int ps2_func_363410(ps2_action_state_t *self, ps2_object_t *owner,
                    int16_t tech, int32_t value, const ps2_action_queue_view_t *view);
int ps2_func_363A00(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, ps2_object_t *target,
                    const ps2_action_queue_view_t *view);
int ps2_func_363AE0(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_object_task_t *command, float x, float y, float z,
                    const ps2_action_queue_view_t *view);
int ps2_func_35FAC0(ps2_action_state_t *self, ps2_object_t *owner, int32_t f48_word,
                    const ps2_action_queue_view_t *view);
int ps2_func_364E20(ps2_action_state_t *self, ps2_object_t *owner,
                    ps2_object_t *target, int32_t f48_word,
                    float x, float y, const ps2_action_queue_view_t *view);
int ps2_func_365FA0(ps2_action_state_t *self, ps2_object_t *owner,
                    const ps2_action_queue_view_t *view);

/* Pooled task-action factories matching ps2_action_queue_view_t slots
 * (RGE list kind 1 -> 138F90, TRIBE list kind 2 -> 27FF20).
 * Returns 1 with *result != NULL on creation, 0 with *result == NULL on
 * pool exhaustion or unhandled task id, and -1 on diagnosed error (including
 * task id 0x0A debug trap in 138F90). */
int ps2_func_138F90(ps2_object_action_list_t *list, const ps2_object_task_t *task,
                    ps2_object_t *target, float x, float y, float z,
                    const ps2_action_queue_view_t *view,
                    ps2_action_state_t **result);
int ps2_func_27FF20(ps2_object_action_list_t *list, const ps2_object_task_t *task,
                    ps2_object_t *target, float x, float y, float z,
                    const ps2_action_queue_view_t *view,
                    ps2_action_state_t **result);

#endif
