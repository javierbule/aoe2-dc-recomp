#ifndef AOE2DC_PS2_AI_SCRIPT_H
#define AOE2DC_PS2_AI_SCRIPT_H

/* What the computer players' scripts order and ask beyond building, training
 * and attacking: tributes, escrow, chat, walls, spies and the answer to an
 * attack. Only games started with PS2_RULES_SCRIPTS have one of these. */

#include "ps2_ai.h"

struct ps2_object_player;

enum {
    PS2_AI_NUMBERS = 0xEF,     /* strategic numbers of 2A6BB0 */
    PS2_AI_ATTACKED = 50,
    PS2_AI_WALLS = 2,
    PS2_AI_WALL_SEGMENTS = 400
};

/* Node operations from PS2_AI_FACT_OP on; those from TRIBUTE on give a
 * number to compare. */
enum {
    PS2_AI_FACT_OP = 128,
    PS2_AI_FACT_WITH_ESCROW = PS2_AI_FACT_OP, /* the plain fact, counting what is set aside */
    PS2_AI_FACT_UNDER_ATTACK,
    PS2_AI_FACT_TAUNT,
    PS2_AI_FACT_CAN_SPY,
    PS2_AI_FACT_AFFORD_WALL,
    PS2_AI_FACT_CAN_WALL,
    PS2_AI_FACT_CAN_GATE,
    PS2_AI_FACT_ENEMY_RELICS,
    PS2_AI_FACT_DOCTRINE,
    PS2_AI_FACT_TRIBUTE,
    PS2_AI_FACT_TRIBUTE_MEMORY,
    PS2_AI_FACT_ESCROW,
    PS2_AI_FACT_WALL_DONE,
    PS2_AI_FACT_WALL_UNSEEN,
    PS2_AI_FACT_NUMBER,
    PS2_AI_ACTION_KIND = 128   /* kinds of action from here on are run here */
};

typedef struct {
    int16_t x1, y1, x2, y2;    /* x1 <= x2 */
    int16_t length, unseen, missing;
    int16_t master;            /* what it was built with, -1 nothing yet */
    uint8_t natural, gates;    /* natural: water or cliffs close it already */
} ps2_ai_wall_segment_t;

typedef struct { /* info AI+A278, 2C bytes each */
    int32_t enabled, count, gates, wide, done, length, unseen, missing, cursor;
} ps2_ai_wall_t;

/* Whole 32-bit numbers first and bytes after: a saved game goes through it. */
typedef struct {
    int32_t tribute[9][4], tribute_memory[9][4]; /* MainAI+158 and +1D8 */
    int32_t number[PS2_AI_NUMBERS + 1];
    int32_t difficulty[2];     /* player+1B5E dodge missiles, +1B5F keep distance */
    int32_t doctrine;          /* info AI+C0 */
    int32_t hostility[9], liking[9], any_value[9]; /* +339C: B0, D8 and 100 */
    int32_t hits[9];           /* tactical AI+EA4 */
    int32_t under_attack;      /* +EF8 */
    int32_t attacked_count, attacked[PS2_AI_ATTACKED]; /* +ED8 */
    int32_t recent_count, recent[PS2_AI_ATTACKED];     /* +EE8 */
    int32_t attacked_ms, help_ms; /* +F18, +D08: when they were last done */
    int32_t help_leader;       /* world+9DB6, 0 none yet */
    int32_t wall_turn;
    ps2_ai_wall_t wall[PS2_AI_WALLS];
    uint8_t taunt[256];        /* one bit for each player that said it */
    uint8_t relics[12], wonder[12];
} ps2_ai_script_state_t;

enum { PS2_AI_TASKS = 50 };
typedef struct { /* tactical AI+164: what a villager was sent for and has brought */
    int32_t id, kind, brought;
} ps2_ai_task_t;

typedef struct ps2_ai_script {
    ps2_ai_script_state_t state;
    ps2_ai_task_t tasks[PS2_AI_TASKS]; /* since PS2_RULES_NUMBERS */
    int32_t task_count;
    ps2_ai_wall_segment_t *segments[PS2_AI_WALLS];
    int16_t heard[16][2];      /* victims and attackers of this step */
    int heard_count;
} ps2_ai_script_t;

/* 1 when what a saved game holds can be used. */
int ps2_ai_script_valid(const ps2_ai_script_state_t *state);
int ps2_ai_script_create(const struct ps2_live_world *w, ps2_ai_player_t *ai);
void ps2_ai_script_release(ps2_ai_player_t *ai);

/* While a script is read. The number of a strategic number, -1 unknown; the
 * operation of a fact, 0 when it is not one of these. */
int ps2_ai_script_number(const char *name);
int ps2_ai_script_fact(const char *name);
int ps2_ai_script_action(const char *name, const int32_t *value, int count,
                         ps2_ai_action_t *action);

/* While the rules run. `matched` is the player each any-* fact found, or 0. */
int32_t ps2_ai_script_value(const struct ps2_live_world *w, const ps2_ai_player_t *ai,
                            int fact, int who, int id, int32_t arg);
int ps2_ai_script_can_research(const struct ps2_live_world *w, int player, int16_t tech,
                               int with_escrow);
int ps2_ai_script_run(struct ps2_live_world *w, ps2_ai_player_t *ai,
                      const ps2_ai_action_t *action, const int8_t *matched);
void ps2_ai_script_set_number(const struct ps2_live_world *w, ps2_ai_player_t *ai,
                              int number, int32_t value);
/* 298900: the middle of where a forward building goes. 0 with no known enemy. */
/* 13FEF0: the enemy to go for, or -1. */
int ps2_ai_script_enemy(const struct ps2_live_world *w, const ps2_ai_player_t *ai);
int ps2_ai_script_forward(const struct ps2_live_world *w, const ps2_ai_player_t *ai,
                          float *x, float *y);
/* Once a turn, before the rules. */
int ps2_ai_script_turn(struct ps2_live_world *w, ps2_ai_player_t *ai);

/* 2BAA20: this villager goes for a resource. 2B9B30: what is left of its number
 * 0x94 before it may change to another, and which one it was sent for. */
void ps2_ai_script_task(const struct ps2_live_world *w, ps2_ai_player_t *ai, int32_t id, int kind);
void ps2_ai_script_task_short(ps2_ai_player_t *ai, int32_t id, int32_t amount); /* no more than this */
int32_t ps2_ai_script_task_left(const ps2_ai_player_t *ai, int32_t id, int *kind);

/* What the world tells them. Without a script they do nothing. */
void ps2_ai_script_brought(ps2_ai_player_t *ai, int32_t id, int kind, int32_t amount); /* 2BF0B0 */
void ps2_ai_script_tribute(ps2_ai_player_t *ai, int from, int resource, int32_t amount);
void ps2_ai_script_event(ps2_ai_player_t *ai, int player, int event);
/* 13FB50 and 13FC80. */
void ps2_ai_script_feel(ps2_ai_script_t *s, int player, int liking, int32_t value, int add);

/* From ps2_ai.c: 2807D0's players of an any-* or every-*, 298880 and 297C20. */
int ps2_ai_fits(const struct ps2_live_world *w, int player, int who, int other);
int32_t ps2_ai_best_unit(const struct ps2_object_player *player, int32_t id);
int32_t ps2_ai_base_unit(int32_t id);

/* ps2_ai_walls.c. The perimeters of every computer, once the game is set up. */
int ps2_ai_walls_start(struct ps2_live_world *w);
int ps2_ai_walls_turn(struct ps2_live_world *w, ps2_ai_player_t *ai);
int32_t ps2_ai_walls_value(const struct ps2_live_world *w, const ps2_ai_player_t *ai,
                           int fact, int perimeter, int32_t wall, int spare);
int ps2_ai_walls_build(struct ps2_live_world *w, ps2_ai_player_t *ai, int perimeter,
                       int32_t wall);
int ps2_ai_walls_gate(struct ps2_live_world *w, ps2_ai_player_t *ai, int perimeter);

/* ps2_ai_defence.c */
/* 2B66B0. An attack is only written down when it happens; the answer comes at
 * the end of the same step, so a saved game never holds any. */
void ps2_ai_script_attacked(ps2_ai_player_t *ai, const struct ps2_object *victim,
                            const struct ps2_object *attacker);
void ps2_ai_script_killed(ps2_ai_player_t *ai, int by);
int ps2_ai_defence_step(struct ps2_live_world *w, ps2_ai_player_t *ai);
int ps2_ai_defence_turn(struct ps2_live_world *w, ps2_ai_player_t *ai);

#endif
