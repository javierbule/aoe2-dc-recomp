#ifndef AOE2DC_PS2_AI_NOTICE_H
#define AOE2DC_PS2_AI_NOTICE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct ps2_ai_player;
struct ps2_live_world;

/* What the world tells a computer in the middle of a step (2E2510) and its
 * tactical part answers with orders. They run after the step, as commands do.
 * Only in games of PS2_RULES_HEIGHTS or later. */
enum { PS2_AI_NOTICES = 64, PS2_AI_NOTICE_PLAYERS = 9 };

typedef struct {
    int16_t event, object, player;
} ps2_ai_notice_t;

typedef struct {
    ps2_ai_notice_t waiting[PS2_AI_NOTICES];
    int32_t count;
    /* +F20 and +F1C: when the exit of a building and a beach were last cleared. */
    uint32_t exit_ms[PS2_AI_NOTICE_PLAYERS], beach_ms[PS2_AI_NOTICE_PLAYERS];
} ps2_ai_notices_t;

/* 1 when the event is one of these. */
int ps2_ai_notice_hear(struct ps2_live_world *w, int player, int event, int object);
int ps2_ai_notice_step(struct ps2_live_world *w, struct ps2_ai_player *ai);

#ifdef __cplusplus
}
#endif

#endif
