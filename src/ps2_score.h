#ifndef AOE2DC_PS2_SCORE_H
#define AOE2DC_PS2_SCORE_H

#include <stddef.h>
#include <stdint.h>
#include "ps2_event.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Original per-player score object (player+0xB90). 310960 builds exactly
 * these 56 entries, 315F40 refreshes them from the player attributes. */
enum {
    PS2_SCORE_ENTRY_COUNT = 56,
    PS2_SCORE_ALL_CATEGORIES = 0xFF,
    PS2_SCORE_MAX_PLAYERS = 9,
    PS2_SCORE_NAME_SIZE = 64
};

enum { PS2_SCORE_HISTORY_SAMPLES = 120 };
typedef struct {
    int16_t civilian, military;
} ps2_score_sample_t;
typedef struct {
    ps2_score_sample_t samples[PS2_SCORE_HISTORY_SAMPLES];
    int32_t count;
    uint32_t interval, seconds;
    ps2_event_t events[PS2_EVENT_POOL_COUNT];
} ps2_score_history_t;

/* 27AC90/27B4B0: one call per simulated second, resources 37 and 40. 1 when
 * it took a sample.
 * The event list belongs to the live owner, not to snapshots. */
int ps2_score_history_second(ps2_score_history_t *history,
                             ps2_event_t *head, float civilian, float military);

/* The rest of 27AC90: what each player's battles are told by. */
enum { PS2_SCORE_BATTLE_LOSSES = 4, PS2_SCORE_BATTLE_FOES = 8 };
typedef struct {
    int32_t value[PS2_SCORE_BATTLE_LOSSES]; /* killed, razed and both lost, at the last sample */
    int32_t worth;                          /* units and buildings, then */
    int32_t foe[PS2_SCORE_BATTLE_FOES];     /* taken from each player before this battle */
    int32_t fighting;
    float size;
} ps2_score_battle_t;

/* After each sample. A battle that ends goes to the events as a kind 11. */
int ps2_score_battle_sample(ps2_score_battle_t *battle, const float *resources,
                            const ps2_event_view_t *events);

typedef struct {
    uint8_t type;      /* 0 attribute, 3 best-of-players, 4 maximum, 7 difference */
    uint8_t category;  /* 0 military, 1 economy, 3 technology, 5 society */
    int16_t key;       /* 3182E0 lookup key */
    int16_t attr, attr_b;
    int32_t div;       /* type 3 reuses +0x10 as the running threshold */
    int32_t points_per;
    float value_a, value_b;
    int32_t points;
} ps2_score_entry_t;

typedef struct {
    ps2_score_entry_t entries[PS2_SCORE_ENTRY_COUNT];
    int32_t total;
} ps2_score_t;

/* Native attribute rows; rows[p] may be NULL for absent players. */
typedef struct {
    const float *rows[PS2_SCORE_MAX_PLAYERS];
    size_t counts[PS2_SCORE_MAX_PLAYERS];
    int player_count;
} ps2_score_attrs_t;

void ps2_score_init(ps2_score_t *score);
void ps2_score_update(ps2_score_t *score, const ps2_score_attrs_t *attrs, int self);
int32_t ps2_score_total(const ps2_score_t *score);                    /* 318280 */
int32_t ps2_score_category(const ps2_score_t *score, int category);   /* 318290 */
int32_t ps2_score_value(const ps2_score_t *score, int key);           /* 3182E0 */
int32_t ps2_score_military(const ps2_score_t *score);                 /* 3147C0 */

/* Snapshot handed from the finished game to the Achievements screen
 * (23ADC0/23C660), which the original reads from the still-live world. */
typedef struct {
    int valid;
    int player_count;  /* world+0x50: players 1..player_count-1 are shown */
    uint32_t elapsed_ms;
    uint8_t active_player;
    uint8_t reason; /* world+0x32: 100 wonder, 101 relics */
    uint8_t civilization[PS2_SCORE_MAX_PLAYERS];
    uint8_t present[PS2_SCORE_MAX_PLAYERS];
    uint8_t status[PS2_SCORE_MAX_PLAYERS]; /* player+0xBA6: 1 won, 2 lost */
    uint8_t color[PS2_SCORE_MAX_PLAYERS];  /* player+0xC68 -> +0: 0 blue, 1 red... */
    uint8_t team[PS2_SCORE_MAX_PLAYERS];   /* world+0x9E2A: <2 means no team */
    char name[PS2_SCORE_MAX_PLAYERS][PS2_SCORE_NAME_SIZE];
    ps2_score_t score[PS2_SCORE_MAX_PLAYERS];
    /* Snapshot event arrays follow the live list order, with next=NULL. */
    ps2_score_history_t history[PS2_SCORE_MAX_PLAYERS];
} ps2_score_summary_t;

/* 2F34D0 and 2F41D0, shared with the original timeline renderer. */
void ps2_score_timeline_heights(const ps2_score_summary_t *summary, int sample,
                                int height, int out[PS2_SCORE_MAX_PLAYERS][2]);
float ps2_score_timeline_interpolate(int a, int b, int span, int offset);

/* 314880: 1 when the player leads its team (team >= 2) by military score. */
int ps2_score_team_best(const ps2_score_summary_t *summary, int player);

#ifdef __cplusplus
}
#endif

#endif
