#ifndef AOE2DC_PS2_RMS_H
#define AOE2DC_PS2_RMS_H

#include <stddef.h>
#include <stdint.h>
#include "ps2_campaign.h"
#include "ps2_visibility.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    PS2_RMS_MODE_RANDOM_MAP = 0,
    PS2_RMS_MODE_REGICIDE = 1,
    PS2_RMS_MODE_DEATHMATCH = 2
};

typedef struct {
    int map_index;      /* 0..13 playable .rms scripts in E[5] */
    int map_size;       /* e.g. 72 (Tiny), 96 (Small), 120 (Medium) */
    int player_count;   /* 2..4 (human player 1 + AI players 2..player_count) */
    int player_civ;     /* 1..13 real PS2 civs in E[173..185] */
    int ai_civ;         /* 1..13 real PS2 civs in E[173..185] */
    int ai_civ_extra[2]; /* optional civ overrides for players 3 and 4 */
    int game_mode;      /* PS2_RMS_MODE_* */
    int difficulty;     /* 0 hardest .. 4 easiest */
    int resources;      /* 0 standard, 1 low, 2 medium, 3 high */
    int population;     /* requested population limit */
    int starting_age;   /* 0 standard, 2 dark .. 6 post-imperial */
    int reveal_map;     /* 0 normal, 1 explored, 2 all visible */
    int victory;        /* 0 standard, 1 conquest, 7 time, 8 score */
    int victory_time;   /* world+9DB0: ten per year shown, two per second */
    int victory_score;  /* points a player or team needs */
    int fixed_positions;
    int team_together;
    int all_techs;
    int16_t lock_teams;
    int16_t rules; /* PS2_RULES_*. With lock_teams it fills one old int, so
                    * games saved before it existed read 0. */
    int player_color[4]; /* map colour index 0..7, stored */
    int player_team[4];  /* 0 none (-), 1..4, stored */
    uint32_t seed;
} ps2_rms_config_t;

int ps2_rms_map_count(void);
const char *ps2_rms_map_name(int index);
const char *ps2_rms_civ_name(int civ_id);

/* Generates a playable ps2_campaign_session_t from real ALL_DATA.BIN E[5] .rms
 * scripts and E[163..185] game data. Ownership transfers to caller, who frees
 * it via ps2_campaign_session_release(). Player counts outside 2..4 fail with
 * a diagnostic in msg rather than generating a two-player match. */
ps2_campaign_session_t *ps2_rms_generate_session(const ps2_rms_config_t *cfg,
                                                 const ps2_los_tables_t *los_tables,
                                                 char *msg, size_t msg_size);

#ifdef __cplusplus
}
#endif

#endif
