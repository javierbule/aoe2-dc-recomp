#ifndef AOE2DC_PS2_LIVE_WORLD_H
#define AOE2DC_PS2_LIVE_WORLD_H

#include <stddef.h>
#include <stdint.h>
#include "ps2_ai.h"
#include "ps2_action.h"
#include "ps2_action_attack.h"
#include "ps2_action_build.h"
#include "ps2_action_core_a.h"
#include "ps2_action_core_b.h"
#include "ps2_action_dispatch.h"
#include "ps2_action_factory.h"
#include "ps2_action_gather.h"
#include "ps2_action_k3.h"
#include "ps2_action_k67.h"
#include "ps2_action_k6A.h"
#include "ps2_action_k6E.h"
#include "ps2_action_k7A.h"
#include "ps2_action_k7C.h"
#include "ps2_action_k87.h"
#include "ps2_action_make.h"
#include "ps2_action_missile.h"
#include "ps2_action_move.h"
#include "ps2_behavior.h"
#include "ps2_campaign.h"
#include "ps2_combat.h"
#include "ps2_group.h"
#include "ps2_object.h"
#include "ps2_object_update.h"
#include "ps2_path.h"
#include "ps2_scenario.h"
#include "ps2_sound.h"
#include "ps2_spatial.h"
#include "ps2_sprite.h"
#include "ps2_technology.h"
#include "ps2_terrain.h"
#include "ps2_tracker.h"
#include "ps2_tribe.h"
#include "ps2_visibility.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    PS2_LIVE_AUDIO_SELECT = 1u,
    PS2_LIVE_AUDIO_ORDER = 2u,
    PS2_LIVE_AUDIO_COMBAT = 4u,
    PS2_LIVE_AUDIO_BANNER = 8u,
    PS2_LIVE_AUDIO_MAKE = 16u,
    PS2_LIVE_AUDIO_OUTCOME = 32u
};

enum {
    PS2_LIVE_CMD_NONE = 0,
    PS2_LIVE_CMD_TRAIN = 1,
    PS2_LIVE_CMD_BUILD = 2,
    PS2_LIVE_CMD_TECH = 3
};

typedef struct {
    int kind;
    int16_t master_id;
    int16_t wood, food, gold, stone;
    char label[24];
} ps2_live_cmd_t;

typedef struct {
    int16_t prereqs[6];
    int16_t cost_id[3], cost_amt[3];
    uint8_t cost_paid[3];
    int16_t req_count, civ, location, research_time, effect_id, icon;
    uint8_t button;
    char name[24];
} ps2_live_tech_def_t;

enum {
    PS2_LIVE_MESSAGE_CAPACITY = 51, /* 188DF0 / 188EA0: slots 0..0x32 */
    PS2_LIVE_MAX_SELECTION = 40, /* 205CA0 player+0xD50 limit 0x28 */
#ifdef _arch_dreamcast
    PS2_LIVE_MAX_PLAYER_OBJECTS = 1600,
    PS2_LIVE_HEAP_RECORDS = 4096,
    PS2_LIVE_OBSTRUCTION_CAPACITY = 2048,
#else
    PS2_LIVE_MAX_PLAYER_OBJECTS = 2048,
    PS2_LIVE_HEAP_RECORDS = 16384,
    PS2_LIVE_OBSTRUCTION_CAPACITY = 4096,
#endif
    PS2_LIVE_SPRITE_LIST_CAP = (PS2_POOL_NORMAL_COUNT + PS2_POOL_TYPE10_COUNT +
                                PS2_POOL_TYPE60_COUNT + PS2_POOL_TYPE25_COUNT),
    PS2_LIVE_TILE_STRIDE = 255,
    PS2_LIVE_TILE_PLANE = 255 * 255,
    PS2_LIVE_PLAYER_RESOURCE_COUNT = 256,
    PS2_LIVE_INDEX_CATEGORIES = 7,     /* 2DC57C: func_327C50(index, player, 7) */
    PS2_LIVE_INDEX_CAPACITY = 0xAF0    /* 327CDC: 0x5780-byte record block */
};

typedef struct ps2_live_world {
    const ps2_campaign_session_t *session;
    ps2_math_tables_t math;

    /* Pooled PS2 engine subsystems (all heap-allocated inside this struct). */
    ps2_object_pool_t object_pool;
    ps2_object_registry_t registry;
    ps2_action_pool_t action_pool;
    ps2_action_node_pool_t action_node_pool;
    ps2_object_action_pool_t action_lists;
    ps2_path_pools_t path_pools;
    ps2_behavior_pool_t behavior_pool;
    ps2_behavior_point_pool_t behavior_points;
    ps2_behavior_state_t *behavior_states;

    ps2_static_sprite_pool_t static_sprites;
    ps2_animated_sprite_pool_t animated_sprites;
    ps2_sprite_node_pool_t sprite_nodes;
    ps2_sprite_list_t *sprite_lists;
    int sprite_list_used;

    ps2_map_objects_t *map_objects;
    ps2_obstruction_pool_t *obs_pool;
    ps2_obstruction_view_t *obs_view;
    ps2_obstruction_query_geometry_t obs_query_geometry;
    ps2_obstruction_hit_t obs_query_hits[64];
    int32_t obs_query_hit_count;
    ps2_obstruction_grid_t obs_grid;
    uint32_t *obs_grid_tiles;
    uint32_t *visibility_tiles;
    size_t visibility_tile_count;
    ps2_scn_map_t map_copy;
    ps2_region_cache_t region_cache;
    ps2_region_bank_t *region_bank;
    ps2_scn_region_table_t region_table;
    ps2_terrain_definition_t terrain_defs[GENIE_MAX_TERRAINS];
    int32_t terrain_slp[GENIE_MAX_TERRAINS];
    ps2_terrain_map_view_t terrain_map_view;
    ps2_tracker_t tracker;
    ps2_object_registry_t *registry_ptr;

    /* Per-player runtime state & borrowed resource/object arrays. */
    ps2_object_player_t players[PS2_SCN_MAX_PLAYERS];
    ps2_object_player_t *player_ptrs[PS2_SCN_MAX_PLAYERS];
    ps2_group_t group_sentinel;
    ps2_group_workspace_t group_workspace;
    ps2_group_view_t group_view;
    ps2_visibility_t *visibility[PS2_SCN_MAX_PLAYERS];
    float *player_resources[PS2_SCN_MAX_PLAYERS];
    ps2_object_t **player_object_items[PS2_SCN_MAX_PLAYERS];
    ps2_object_t **player_flag1_items[PS2_SCN_MAX_PLAYERS];
    ps2_object_t **player_flag4_items[PS2_SCN_MAX_PLAYERS];
    uint8_t diplomacy[PS2_SCN_MAX_PLAYERS][PS2_SCN_MAX_PLAYERS];
    ps2_object_color_t player_colors[PS2_SCN_MAX_PLAYERS];
    ps2_object_footprint_list_t player_footprints[PS2_SCN_MAX_PLAYERS];
    /* player+0xC64 explored-object index; record blocks are allocated on the
     * first add so unused categories do not cost DC memory. */
    ps2_object_index_t player_index[PS2_SCN_MAX_PLAYERS];
    ps2_object_index_record_t *player_index_records[PS2_SCN_MAX_PLAYERS][PS2_LIVE_INDEX_CATEGORIES];
    int32_t player_index_counts[PS2_SCN_MAX_PLAYERS][PS2_LIVE_INDEX_CATEGORIES];
    ps2_object_selection_t player_selections[PS2_SCN_MAX_PLAYERS];
    const ps2_object_master_t *civ_masters[PS2_SCN_MAX_PLAYERS][PS2_OBJECT_MASTER_LIMIT];
    int32_t selection_cache_word;

    /* Tile pathfinding & shared motion workspaces (immovable inside this struct). */
    uint8_t tile_directions[PS2_LIVE_TILE_PLANE];
    int32_t tile_scores[PS2_LIVE_TILE_PLANE];
    ps2_path_route_heap_record_t tile_heap_records[PS2_LIVE_HEAP_RECORDS];
    int32_t collected_ids[132];
    ps2_object_point_workspace_t point_workspace;
    ps2_object_ignore_workspace_t ignore_workspace;
    int32_t ignored_id_backing[136];
    int32_t allowed_ids[136];
    ps2_path_node_t temp_path_node;
    ps2_path_search_node_t *detached_search;
    ps2_path_chain_t *pending_chain;
    ps2_path_node_t world_path_sentinel;
    float motion_scratch[3];
    float axis[3];
    float fallback_point[3];
    int32_t grid_enabled, polygon_enabled, tile_enabled;
    int32_t game_f9C4, game_mode;

    /* Wired vtables and subsystem views. */
    ps2_object_vtable_t unit_vtable;
    ps2_object_vtable_t building_vtable;
    ps2_object_player_vtable_t player_vtable;
    ps2_object_registry_vtable_t registry_vtable;
    ps2_action_methods_t action_methods;
    struct ps2_object_task_methods task_methods;

    ps2_sound_view_t sound_view;
    ps2_graphic_sound_view_t graphic_sound_view;
    const ps2_sound_t *sound_slots[512];
    ps2_sprite_creation_view_t sprite_creation_view;
    ps2_object_graphic_view_t graphic_view;
    ps2_object_damage_view_t damage_view;
    ps2_object_motion_view_t base_motion_view;
    ps2_object_derived_motion_view_t derived_motion_view;
    ps2_object_region_view_t region_view;
    ps2_object_point_query_view_t point_query_view;
    ps2_object_segment_query_view_t segment_query_view;
    ps2_object_master_change_view_t master_change_view;
    ps2_object_destruction_view_t destruction_view;
    ps2_object_initialization_view_t init_view;
    ps2_path_world_view_t path_world_view;
    ps2_path_tile_search_view_t tile_search_view;
    ps2_object_motion_tick_view_t motion_tick_view;
    ps2_combat_damage_view_t combat_damage_view;

    ps2_action_queue_view_t action_queue_view;
    ps2_action_dispatch_view_t action_dispatch_view;
    ps2_action_core_a_view_t action_core_a_view;
    ps2_action_core_b_view_t action_core_b_view;
    ps2_action_update_view_t action_update_view;
    ps2_action_attack_view_t action_attack_view;
    ps2_action_gather_view_t action_gather_view;
    ps2_action_missile_view_t action_missile_view;
    ps2_action_build_view_t action_build_view;
    ps2_action_make_view_t action_make_view;
    ps2_action_k3_view_t action_k3_view;
    ps2_action_k67_view_t action_k67_view;
    ps2_action_k6A_view_t action_k6A_view;
    ps2_action_k6B_view_t action_k6B_view;
    ps2_object_owner_change_view_t owner_change_view;
    ps2_action_k6E_view_t action_k6E_view;
    ps2_action_k7A_view_t action_k7A_view;
    ps2_action_k7C_view_t action_k7C_view;
    ps2_action_k87_view_t action_k87_view;
    ps2_action_factory_view_t action_factory_view;
    ps2_object_production_cancel_view_t production_cancel_view;
    ps2_object_update_view_t update_view;

    /* Live gameplay state. */
    int active_player;
    uint32_t world_time_ms;
    uint32_t tick_count;
    int spawn_count;
    int skipped_eyecandy;
    int32_t next_spawn_id;
    int16_t selected_ids[PS2_LIVE_MAX_SELECTION];
    int selected_count;
    float last_order_x, last_order_y;
    uint8_t has_last_order;

    /* Milestone C: scenario-ID table, triggers/objectives, AI combat & audio cues. */
    int32_t *scn_unit_ids;
    int16_t *live_unit_ids;
    int scn_id_count;
    int scn_id_cap;
    uint8_t *trig_enabled;
    uint32_t *trig_start_ms;
    uint32_t trigger_accum_ms;
    uint32_t ai_scan_accum_ms;
    int triggers_fired;
    char instruction_text[256];
    uint32_t instruction_timer_ms;
    char objective_text[160];
    int outcome;
    float pending_cam_x, pending_cam_y;
    uint8_t has_pending_cam;
    uint32_t audio_events;
    char *messages[PS2_LIVE_MESSAGE_CAPACITY];
    unsigned message_start, message_count;

    /* Milestone D2: real E[170] sound table + spatialized sound queue. */
    int32_t sound_pan, sound_volume;
    int sound_master;
    ps2_sound_t *sound_defs;
    ps2_sound_entry_t *sound_entries;
    size_t sound_def_count;
    ps2_object_audio_view_t object_audio_view;
    struct { uint16_t sample; uint8_t pan; uint8_t vol; } sound_queue[16];
    uint8_t sound_q_head, sound_q_tail;
    int32_t sound_pending_pan, sound_pending_vol;

    /* Milestone D3: real E[165] techs + E[166] effects via ps2_technology.c. */
    ps2_live_tech_def_t *tech_defs;
    int16_t tech_count;
    ps2_technology_command_t *effect_cmds;
    int16_t *effect_cmd_counts;
    const ps2_technology_command_t **effect_cmd_ptrs;
    ps2_technology_program_view_t *effect_programs;
    ps2_technology_effect_view_t tech_effect_view;
    int32_t effect_count;
    uint8_t *tech_status[PS2_SCN_MAX_PLAYERS];
    int16_t research_tech_id[PS2_SCN_MAX_PLAYERS];
    int16_t research_bld_id[PS2_SCN_MAX_PLAYERS];
    float research_progress[PS2_SCN_MAX_PLAYERS];

    /* Milestone E: real E[4] .per AI scripts per non-human player. */
    ps2_ai_player_t *ai_players[PS2_SCN_MAX_PLAYERS];
} ps2_live_world_t;

/* Allocates and initializes a complete live scenario world from a loaded
 * campaign session and ELF path (for math tables). Returns NULL on error. */
ps2_live_world_t *ps2_live_world_create(const ps2_campaign_session_t *session,
                                        const char *elf_path);
const char *ps2_live_world_last_error(void);
void ps2_live_world_release(ps2_live_world_t *w);

/* 188EA0 history; entries are owned by the world and retained after the HUD
 * notice expires. Lookup is oldest first. */
int ps2_live_world_record_message(ps2_live_world_t *w, const char *text);
const char *ps2_live_world_message(const ps2_live_world_t *w, unsigned index);

/* Advances world simulation by dt_ms milliseconds using ps2_object_update_registry_tick. */
int ps2_live_world_tick(ps2_live_world_t *w, uint32_t dt_ms);

/* Queries nearest live, visible-to-active-player object within max_dist of (wx, wy). */
ps2_object_t *ps2_live_world_pick(ps2_live_world_t *w, float wx, float wy, float max_dist);

/* Selection helpers for active_player units/buildings. */
int ps2_live_world_select(ps2_live_world_t *w, ps2_object_t *obj, int append);
int ps2_live_world_select_units(ps2_live_world_t *w,
                                int (*matches)(const ps2_object_t *, const void *),
                                const void *context);
/* 30C000 double click: selects the clicked owned unit/building (interaction
 * mode 3/4, not class 27) and every owned object of the same master id, or
 * every interface-kind-3 object when the clicked one is kind 3, for which
 * on_screen() holds. Returns the selection count, or 0 if not applicable. */
int ps2_live_world_select_same_type(ps2_live_world_t *w, ps2_object_t *clicked,
                                    int append,
                                    int (*on_screen)(const ps2_object_t *,
                                                     const void *),
                                    const void *context);
void ps2_live_world_clear_selection(ps2_live_world_t *w);

/* Orders selected owned units, or sets the rally point of eligible owned
 * buildings. Returns the number of objects ordered. */
int ps2_live_world_order(ps2_live_world_t *w, ps2_object_t *target, float wx, float wy);

/* Cycles active player's controllable units / town center for L/R focus jump. */
ps2_object_t *ps2_live_world_next_player_unit(ps2_live_world_t *w, int *cursor);
/* Game screen buttons 0xA1/0xAC (251B70/251CD0): next idle civilian or
 * military unit after the object whose id is *last_id, which is updated. */
ps2_object_t *ps2_live_world_next_idle_unit(ps2_live_world_t *w, int military,
                                            int32_t *last_id);

/* Scenario ID lookup & live runtime spawning (used by triggers and production). */
ps2_object_t *ps2_live_world_find_scn_id(ps2_live_world_t *w, int32_t scn_id);
ps2_object_t *ps2_live_world_spawn_unit(ps2_live_world_t *w, int player,
                                        int16_t master_id, float wx, float wy,
                                        float angle, uint8_t state);

/* C2: Building unit production & villager construction commands. */
int ps2_live_world_list_commands(const ps2_live_world_t *w, ps2_live_cmd_t *out, int max_cmds);
int ps2_live_world_train_unit(ps2_live_world_t *w, ps2_object_t *building, int16_t master_id);
/* Living creatable units owned by a player (the HUD population count). */
int ps2_live_world_population(const ps2_live_world_t *w, int player);
/* Returns the new building id, 0 if unaffordable, -2 if the site is blocked. */
int ps2_live_world_place_building(ps2_live_world_t *w, int16_t building_master_id,
                                  float wx, float wy);
/* 1 if the footprint is free, 0 if blocked, -1 on invalid input. */
int ps2_live_world_site_clear(ps2_live_world_t *w, int16_t building_master_id,
                              float wx, float wy);
int ps2_live_world_building_progress(const ps2_object_t *building, int16_t *out_unit_id,
                                     int *out_pct, int *out_queued);

/* D1/D2/D3/E: camera audio, queued PS2 sounds, techs, and multi-player AI hooks. */
void ps2_live_world_set_camera(ps2_live_world_t *w, float cam_x, float cam_y,
                               int32_t viewport_h, float audio_scale);
int ps2_live_world_pop_sound(ps2_live_world_t *w, uint16_t *sample,
                             uint8_t *pan, uint8_t *vol);
int ps2_live_world_research_tech(ps2_live_world_t *w, ps2_object_t *building,
                                 int16_t tech_id);
int ps2_live_world_research_progress(const ps2_live_world_t *w,
                                     const ps2_object_t *building,
                                     int16_t *out_tech_id, int *out_pct);
int ps2_live_world_train_unit_for(ps2_live_world_t *w, int player,
                                  ps2_object_t *building, int16_t master_id);
int ps2_live_world_place_building_for(ps2_live_world_t *w, int player,
                                      int16_t building_master_id, float wx, float wy);
int ps2_live_world_research_tech_for(ps2_live_world_t *w, int player,
                                     ps2_object_t *building, int16_t tech_id);

#ifdef __cplusplus
}
#endif

#endif
