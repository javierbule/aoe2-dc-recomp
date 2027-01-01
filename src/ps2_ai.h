#ifndef AOE2DC_PS2_AI_H
#define AOE2DC_PS2_AI_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct ps2_live_world;
struct ps2_object;
struct ps2_object_registry;
struct ps2_ai_units;
struct ps2_ai_sites;
struct ps2_ai_plan;

typedef struct ps2_ai_rule {
    uint16_t node_root;
    uint16_t action_start;
    uint16_t action_count;
    uint8_t disabled;
    uint8_t name;                /* 1 + the place of its name, 0 none */
} ps2_ai_rule_t;

typedef struct ps2_ai_node {
    uint8_t op;
    uint8_t cmp;
    uint16_t a;
    int32_t b;
    int32_t c;
} ps2_ai_node_t;

typedef struct ps2_ai_action {
    uint8_t kind;
    uint8_t pad;
    int16_t arg0;
    int32_t arg1;
} ps2_ai_action_t;

typedef struct ps2_ai_player {
    int player_index;
    char script_name[32];
    ps2_ai_rule_t *rules;
    ps2_ai_node_t *nodes;
    ps2_ai_action_t *actions;
    int rule_count, rule_cap;
    int node_count, node_cap;
    int action_count, action_cap;
    int32_t goals[64];
    int32_t sn[128];
    uint8_t timer_enabled[16];
    uint32_t timer_trigger_ms[16];
    int32_t last_rand;
    uint32_t econ_accum_ms;
    int32_t native_production_buildings[10]; /* original1F380..1F3A4 */
    struct ps2_ai_units *units;   /* NULL before PS2_RULES_AI_UNITS */
    struct ps2_ai_script *script; /* NULL before PS2_RULES_SCRIPTS */
    struct ps2_ai_sites *sites;   /* NULL before PS2_RULES_SITES */
    struct ps2_ai_plan *plan;     /* NULL before PS2_RULES_PLAN */
} ps2_ai_player_t;

/* Original building-category classifier and acceptance cache writer.
 * The writer sign-extends the native16-bit object ID into its32-bit cache.
 * 1=written,-1=diagnosed invalid binding; no production/AI services started. */
int ps2_func_2A6750(int16_t master_id);
int ps2_func_2A6840(ps2_ai_player_t *, const struct ps2_object *);
/* Original2A6890: -1 cache skips world access; otherwise332E60 lookup.
 * 1=found,0=absent (output NULL),-1=diagnosed binding/category error
 * (output untouched). The registry represents the original owner's world. */
int ps2_func_2A6890(const ps2_ai_player_t *, const struct ps2_object_registry *,
                   int32_t, struct ps2_object **);

/* Loads and compiles the matching E[4] .per script for an AI player in world w.
 * Frees the temporary E[4] archive buffer before returning. Returns NULL when no
 * matching script applies (e.g. scripted tutorial scenarios without AI scripts). */
ps2_ai_player_t *ps2_ai_create_for_player(const struct ps2_live_world *w, int player,
                                          const uint8_t *raw_archive, size_t raw_size);
void ps2_ai_release(ps2_ai_player_t *ai);

/* Evaluates active rules, villagers, and attack orders for an AI player. */
void ps2_ai_tick(struct ps2_live_world *w, ps2_ai_player_t *ai, uint32_t dt_ms);
void ps2_ai_new_store(struct ps2_live_world *w, ps2_ai_player_t *ai,
                      const struct ps2_object *building); /* 2C16F0 */

/* Inspects E[4] entry count and script name at index (for diagnostics/tests). */
int ps2_ai_archive_count(const uint8_t *raw, size_t size);
int ps2_ai_archive_entry_name(const uint8_t *raw, size_t size, int index,
                              char *out, size_t out_size);

#ifdef __cplusplus
}
#endif

#endif
