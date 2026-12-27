#ifndef AOE2DC_PS2_LIVE_WORLD_H
#define AOE2DC_PS2_LIVE_WORLD_H

#include <stddef.h>
#include <stdint.h>
#include "ps2_ai.h"
#include "ps2_action.h"
#include "ps2_command_buffer.h"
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
#include "ps2_score.h"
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
    int16_t master_id; /* Technology id for PS2_LIVE_CMD_TECH. */
    int16_t icon;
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
    PS2_LIVE_HEAP_RECORDS = 4096,
    PS2_LIVE_OBSTRUCTION_CAPACITY = 2048,
#else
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

enum {
    PS2_LIVE_ATTACK_ALERTS = 64,
    PS2_LIVE_EVENT_RING = 5,
    PS2_LIVE_ICON_QUEUE = 8
};

/* 2E2050 0x1C-byte node: object id, seconds to live, attacker player,
 * position and flags (1 town/villager, 2 military, 8 predator, 4 pending). */
typedef struct {
    int32_t object_id;
    int32_t ttl;
    int32_t player;
    float x, y;
    uint8_t flags;
} ps2_live_attack_alert_t;

/* Game panel+0x1064 last-event ring (307320 init, 3074B0 add, 307A00 go). */
typedef struct {
    uint8_t write, cursor, wrapped;
    int32_t last;
    int32_t valid[PS2_LIVE_EVENT_RING];
    int32_t object_id[PS2_LIVE_EVENT_RING];
    uint32_t timestamp[PS2_LIVE_EVENT_RING]; /* panel+0x1FC, 2261C0 */
    float x[PS2_LIVE_EVENT_RING], y[PS2_LIVE_EVENT_RING], z[PS2_LIVE_EVENT_RING];
} ps2_live_event_ring_t;

/* 252D40 -> 2F5F60 request: picture (-1 = attack SLP 0xDBA6), frame and
 * tint player (-1 none). */
typedef struct {
    int32_t picture, frame, player;
} ps2_live_alert_icon_t;

/* Borrowed app+9CC mapping and persistent chat+4/+2C settings.
 * Fresh app/chat storage starts zero; starting a game does not reset it. */
typedef struct {
    int32_t slot_players[9];
    int32_t recipients[10], muted[10];
} ps2_live_signal_routes_t;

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
    ps2_path_cache_owned_t *path_cache;
    uint32_t *visibility_tiles;
    size_t visibility_tile_count;
    ps2_scn_map_t map_copy; /* owns mutable tiles, never aliases scenario template */
    ps2_region_cache_t region_cache;
    ps2_region_bank_t *region_bank;
    ps2_scn_region_table_t region_table;
    ps2_terrain_definition_t terrain_defs[GENIE_MAX_TERRAINS];
    int32_t terrain_slp[GENIE_MAX_TERRAINS];
    ps2_terrain_map_view_t terrain_map_view;
    ps2_terrain_update_view_t terrain_update_view;
    ps2_building_terrain_view_t building_terrain_view;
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
    /* player+0xC64 explored-object index; backing grows on demand up to the
     * native per-category limit to keep sparse indexes small on Dreamcast. */
    ps2_object_index_t player_index[PS2_SCN_MAX_PLAYERS];
    ps2_object_index_record_t *player_index_records[PS2_SCN_MAX_PLAYERS][PS2_LIVE_INDEX_CATEGORIES];
    int32_t player_index_counts[PS2_SCN_MAX_PLAYERS][PS2_LIVE_INDEX_CATEGORIES];
    ps2_object_selection_t player_selections[PS2_SCN_MAX_PLAYERS];
    const ps2_object_master_t *civ_masters[PS2_SCN_MAX_PLAYERS][PS2_OBJECT_MASTER_LIMIT];
    ps2_object_master_table_t *player_master_tables[PS2_SCN_MAX_PLAYERS];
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
    /* Original world+78 effect manager (32EC08 init, 331488 update). */
    ps2_effect_manager_t effect_manager;
    ps2_effect_world_view_t effect_world_view;
    ps2_effect_t **effect_tile_heads;
    ps2_effect_emission_view_t effect_emission_view;
    ps2_effect_audio_view_t effect_audio_view;
    /* Game panel+3434/+345C/+3484 (32E6B0/32E820). */
    ps2_effect_t *command_markers[10];
    int32_t command_marker_graphics[10], command_marker_write;
    /* Original A801D0 polygon collision controller (1ED150 -> 1E6340/1E6400)
     * and its 9397F0/93C3F0 pools; limit 64 comes from 1E70F0. */
    ps2_path_collision_search_view_t collision_search;
    ps2_path_candidate_state_t collision_candidates;
    ps2_path_collision_candidate_t collision_sentinels[2];
    ps2_path_collision_candidate_t collision_candidate_pool[256];
    uint8_t collision_pool_used;
    ps2_path_collision_query_view_t collision_query;
    ps2_obstruction_record_t *collision_query_records[256];
    ps2_path_polygon_bank_view_t collision_polygons;
    ps2_path_polygon_view_t *collision_polygon_slots[256];
    ps2_path_polygon_view_t collision_polygon_pool[256];
    ps2_path_polygon_shared_view_t collision_polygon_shared;
    ps2_path_polygon_input_view_t collision_input;
    ps2_path_ignored_ids_view_t collision_ignored;
    int32_t collision_ignored_ids[64];
    ps2_path_node_t collision_routes[8];
    int collision_ready;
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
    ps2_action_k67_view_t action_research_view;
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
    uint32_t panel_time_ms; /* unscaled real-time UI clock, supplied by the front end */
    uint32_t tick_count;
    int spawn_count;
    int skipped_eyecandy;
    int16_t selected_ids[PS2_LIVE_MAX_SELECTION];
    int selected_count;
    float last_order_x, last_order_y;
    uint8_t has_last_order;

    /* Milestone C: scenario-ID table, triggers/objectives, AI combat & audio cues. */
    int32_t *scn_unit_ids;
    int16_t *live_unit_ids;
    int scn_id_count;
    int scn_id_cap;
    uint8_t *trig_enabled; /* native states 0/1/2/3, not a boolean */
    uint32_t *trig_start_ms; /* active: start time; otherwise: elapsed ms */
    int32_t *trig_elapsed_s; /* native saved seconds, added to the ms clock */
    uint32_t trigger_accum_ms;
    uint32_t ai_scan_accum_ms;
    int triggers_fired;
    char instruction_text[4096];
    char instruction_extra[2][4096];
    char chat_text[4096];
    uint32_t instruction_timer_ms;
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

    /* Native catalog and constructor state are separate from the disabled
     * legacy research transaction above. No live effect dispatch is bound yet. */
    ps2_technology_definition_t *native_tech_defs;
    int16_t native_tech_count;
    ps2_technology_table_view_t native_tech_table;
    ps2_technology_state_t *native_tech_states[PS2_SCN_MAX_PLAYERS];
    int16_t native_player_tech_count[PS2_SCN_MAX_PLAYERS];
    ps2_technology_player_view_t native_tech_players[PS2_SCN_MAX_PLAYERS];
    ps2_technology_view_t native_tech_views[PS2_SCN_MAX_PLAYERS];
    ps2_technology_cargo_view_t native_tech_cargo[PS2_SCN_MAX_PLAYERS];
    ps2_technology_attribute_view_t native_tech_attributes[PS2_SCN_MAX_PLAYERS];
    uint8_t native_tech_civilization[PS2_SCN_MAX_PLAYERS];
    uint8_t native_tech_app_flags[4];
    uint8_t native_world_f31;
    ps2_technology_app_view_t native_tech_app_view;
    const ps2_technology_app_view_t *native_tech_app;
    int16_t native_tech_player_count;
    ps2_technology_player_view_t *native_tech_player_ptrs[PS2_SCN_MAX_PLAYERS];
    ps2_technology_world_view_t native_tech_world;
    ps2_event_view_t native_tech_events[PS2_SCN_MAX_PLAYERS];
    ps2_tribe_player_fields_t native_tribe_players[PS2_SCN_MAX_PLAYERS];
    ps2_tribe_app_view_t native_tribe_app;
    ps2_tribe_resource_view_t native_tribe_resources;
    const ps2_tribe_panel_view_t *native_primary_panel, *native_secondary_panel;

    /* Milestone E: real E[4] .per AI scripts per non-human player. */
    ps2_ai_player_t *ai_players[PS2_SCN_MAX_PLAYERS];
    /* Player vt184 2E2510 events whose tactical-AI receiver is unported. */
    uint32_t unported_ai_notifications;
    /* 2A6070 -> 2B9770 -> player vt38 202D00 AI STOP (0x2C2) orders waiting
     * for the command execution 19C590 that follows the world update. */
    int32_t ai_stop_objects[64];
    uint8_t ai_stop_players[64];
    uint32_t ai_stop_count;

    /* player+0xB90 score objects (310960/315F40), the 2DD3F0 one-second
     * status accumulator and the 3319E0 world game-over latch. */
    ps2_score_t scores[PS2_SCN_MAX_PLAYERS];
    ps2_score_history_t score_history[PS2_SCN_MAX_PLAYERS];
    ps2_event_t *score_event_head[PS2_SCN_MAX_PLAYERS];
    uint32_t status_accum_ms;
    int game_over;

    /* Active player's attack alerts (player+0x1B60 nodes from 2E2050,
     * consumed each second by 2DD3F0), newest first. */
    ps2_live_attack_alert_t attack_alerts[PS2_LIVE_ATTACK_ALERTS];
    int attack_alert_count;
    /* Last-event ring (3074B0/307A00) and 252D40 icon requests that the
     * front end drains into its 2F5F60 notification panel. */
    ps2_live_event_ring_t events;
    ps2_live_alert_icon_t icon_queue[PS2_LIVE_ICON_QUEUE];
    int icon_queue_count;
    size_t player_index_capacities[PS2_SCN_MAX_PLAYERS][PS2_LIVE_INDEX_CATEGORIES];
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
/* Execute (19C590 -> 202D60 -> 147A50) and clear the queued AI STOP
 * orders; ps2_live_world_tick calls it right after the object update. */
int ps2_live_world_flush_ai_orders(ps2_live_world_t *w);

/* 202830: player+0xBA6 0 playing, 1 won, 2 lost; losing after 60 s kills
 * every remaining object of that player. Recomputes w->outcome. */
void ps2_live_world_set_player_status(ps2_live_world_t *w, int player, int status);
/* 204AF0 Declare Victory: the player wins, allied-victory partners win too,
 * everyone else loses. */
void ps2_live_world_declare_victory(ps2_live_world_t *w, int player);
/* 2DD3F0 + 3319E0: per-second exploration/defeat checks and conquest. */
void ps2_live_world_update_status(ps2_live_world_t *w, uint32_t dt_ms);
/* Copies the finished game's player scores for the Achievements screen. */
void ps2_live_world_score_summary(const ps2_live_world_t *w, ps2_score_summary_t *out);

/* Queries nearest live, visible-to-active-player object within max_dist of (wx, wy). */
ps2_object_t *ps2_live_world_pick(ps2_live_world_t *w, float wx, float wy, float max_dist);

/* Selection helpers for active_player units/buildings. */
int ps2_live_world_select(ps2_live_world_t *w, ps2_object_t *obj, int append);
enum {
    PS2_LIVE_GROUP_CREATE,
    PS2_LIVE_GROUP_ADD,
    PS2_LIVE_GROUP_SELECT,
    PS2_LIVE_GROUP_CENTER,
    PS2_LIVE_GROUP_DISSOLVE
};
/* Numbered control groups (object+0x37), not movement formations.
 * 2060F0/2062F0/206B6C: group 1..9; DISSOLVE ignores the number.
 * CENTER requests the 204920 camera position through pending_cam.
 * Returns 0 for success, -1 for diagnosed invalid arguments. */
int ps2_live_world_control_group(ps2_live_world_t *w, int group, int action);
/* 2DE630: first ready object of a master, or next state<3 object after
 * the supplied object, wrapping to the first ready one. */
ps2_object_t *ps2_live_world_find_building(const ps2_live_world_t *w,
                                          int16_t master_id,
                                          const ps2_object_t *after);
/* 24D260, including the master-444 fallback for Town Center (109).
 * 2460D0 key 0x19 centres on the integer coordinates of the primary selection.
 * Returns 0 for success/no match, -1 for diagnosed invalid input. */
int ps2_live_world_goto_building(ps2_live_world_t *w, int16_t master_id);
int ps2_live_world_center_selection(ps2_live_world_t *w);
/* Filter callbacks return 0/1, or -1 after diagnosing a failure. A failure
 * propagates with any selection already applied; no rollback is performed. */
int ps2_live_world_select_units(ps2_live_world_t *w,
                                int (*matches)(const ps2_object_t *, const void *),
                                const void *context);
/* 30C000 double click: selects the clicked owned unit/building (interaction
 * mode 3/4, not class 27) and every owned object of the same master id, or
 * every interface-kind-3 object when the clicked one is kind 3, for which
 * on_screen() holds. Returns the selection count, 0 if not applicable,
 * or -1 for a diagnosed filter/input failure (possibly after mutations). */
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
/* Complete native catalogue, without allocating a catalogue-sized buffer.
 * Returns copied entries or a diagnosed -1. NULL/0 output counts only. */
int ps2_live_world_list_commands_page(const ps2_live_world_t *w, int offset,
                                      ps2_live_cmd_t *out, int capacity,
                                      int *total);
int ps2_live_world_technology_command(const ps2_live_world_t *w, int player,
                                     int16_t tech_id, ps2_live_cmd_t *out);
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
/* Native research submission, not instant completion:1=submitted,0=refused
 * or exhausted pool,-1=diagnosed invalid/unbound services. AI/selector/panel
 * paths without complete original services remain explicitly gated. */
int ps2_live_world_research_tech(ps2_live_world_t *w, ps2_object_t *building,
                                 int16_t tech_id);
/* Original senders2D0FB0/2D1070 and command101 receiver2CCF20. The sender
 * transfers a zero-padded16-byte packet to19E680 and only then reserves
 * costs/marks the object. It does not start research. The receiver releases
 * those reservations before lookup/state/location/busy gates, then26FC20.
 * 1=submitted/admitted,0=original no-op/refusal,-1=diagnosed error.
 * The supplied native manager/comms/clock remain caller-owned. */
int ps2_func_2D0FB0(ps2_live_world_t *, ps2_command_manager_t *,
                   ps2_object_t *, int16_t);
/* Explicit sender preserves the full object/notification words; negative
 * object is an original no-op, absent positive object still submits/reserves. */
int ps2_func_2D1070(ps2_live_world_t *, ps2_command_manager_t *,
                   int, int32_t, int16_t, int32_t);
/* Original player2DF460 reads native CA8 only, then delegates to2D0FB0
 * for type80. 1=handled building selection (not receiver admission),
 * 0=no/non-building primary,-1=diagnosed binding/submission error. */
int ps2_func_2DF460(ps2_live_world_t *, ps2_command_manager_t *,
                   ps2_object_player_t *, int16_t);
int ps2_func_2CCF20(ps2_live_world_t *, const uint8_t *, size_t);
/* Original command100 sender2D0EC0 uses full object/notification words,
 * reservations mode0 and post-submission lookup/flag. Negative object no-op.
 * Receiver2CCCE0 returns1 when the ORIGINAL gates admit the command, even
 * if26FCC0 cannot pay or the queue is full; this is not an enqueue guarantee.
 * NULL production view uses the verified game84->text3088 active-player/
 * absent-panel guards; present unported panels fail explicitly. A supplied
 * view must provide its real game84 callback when full. Neither path uses
 * the legacy live_game_notify no-op.
 * 0=original refusal,-1=diagnosed invalid/unbound service. */
int ps2_func_2D0EC0(ps2_live_world_t *, ps2_command_manager_t *,
                   int, int32_t, int16_t, int32_t);
int ps2_func_2CCCE0(ps2_live_world_t *, const uint8_t *, size_t,
                   const ps2_object_production_cancel_view_t *);
/* Original2056E0/2E4140 path, separate from research admission/completion.
 * 1 = completed (including absent native definitions), -1 = diagnosed error. */
int ps2_live_world_upgrade_unit(ps2_live_world_t *w, int player,
                                int16_t from_id, int16_t to_id);
int ps2_live_world_apply_technology_effect(ps2_live_world_t *w, int player,
                                           int16_t effect_id);
/* Original3638E0/2D4630 percentage of the actual f12C head;0=no research action
 * (outputs untouched),1=query completed,-1=diagnosed binding error. */
int ps2_live_world_research_progress(const ps2_live_world_t *w,
                                     const ps2_object_t *building,
                                     int16_t *out_tech_id, int *out_pct);
int ps2_live_world_train_unit_for(ps2_live_world_t *w, int player,
                                  ps2_object_t *building, int16_t master_id);
int ps2_live_world_place_building_for(ps2_live_world_t *w, int player,
                                      int16_t building_master_id, float wx, float wy);
/* 2E2050 TRIBE player notification (attack alerts; other codes ignored). */
int ps2_live_world_player_notify(ps2_live_world_t *w, ps2_object_player_t *player,
                                 int32_t victim_id, int32_t event,
                                 int32_t attacker_id);
/* 3074B0: records/refreshes a last-event entry for `object`. */
void ps2_live_world_record_event(ps2_live_world_t *w, const ps2_object_t *object);
/* 2CC910(kind 0x73) -> 2D0260. Recipient bytes are indexed by player;
 * Gaia is ignored. A live context object overrides the supplied coordinates.
 * Muting suppresses only the local received cue and last-event entry.
 * Returns the created count, or a diagnosed -1 on failure. */
int ps2_live_world_receive_signal(ps2_live_world_t *w, uint8_t sender,
                                  const uint8_t *recipients, float x, float y,
                                  int32_t context_id, int muted);
/* 2FC950's 188880/190EB0/2FEC70 slot setup. The caller supplies the
 * actual configured slot count, comms+12DC limit and states[0..8].
 * State2 human orders are1..9; state4 AI orders use only positions1..8,
 * excluding ALL reserved human positions. Resets slot mapping, preserves chat
 * preferences, updates the original order bytes, returns distinct count/-1.
 * This is the mapping section, not the rest of the application constructor. */
int ps2_live_signal_assign_slots(ps2_live_signal_routes_t *routes,
                                  int slot_count, uint16_t comms_slot_count,
                                  const int32_t states[9], uint8_t orders[8]);
/* Single-player 2FD5C0 -> 189160: enables the local mapped slots without
 * clearing previous settings. 2D2420 builds all32 little-endian bytes;
 * neither function invents a slot-to-player mapping or enables all allies.
 * Returns1/-1. Receive returns created count/-1, using 1891D0's mute slot.
 * These adapters do not replace 19E680's pending command dispatch. */
int ps2_live_signal_mark_local(ps2_live_signal_routes_t *routes, int32_t player);
int ps2_live_signal_build_command(const ps2_live_signal_routes_t *routes,
                                   uint8_t command[32], float x, float y,
                                   int32_t context_id, uint8_t sender,
                                   uint8_t context_slot);
int ps2_live_world_receive_signal_command(ps2_live_world_t *w,
                                           const ps2_live_signal_routes_t *routes,
                                           const uint8_t command[32]);
/* Native command-marker ring and 260E50 graphic lookup/emission.
 * Preserves recycled slots with a different graphic ID. Uses the caller's
 * real effect clock; no default is supplied. 1/-1, without error rollback.
 * The separate 32E640 timer-2 refresh is not dispatched by this adapter. */
int ps2_live_world_clear_command_markers(ps2_live_world_t *w);
int ps2_live_world_emit_command_marker(ps2_live_world_t *w, int32_t graphic_id,
                                       uint32_t extra_flags, int32_t lifetime,
                                       float x, float y, int clear);
/* 307A00: steps back through the event ring; returns 1 with the clamped
 * view position or 0 when there is no event. */
int ps2_live_world_next_event(ps2_live_world_t *w, float *x, float *y);
/* Removes the oldest pending 252D40 icon request; returns 0 when empty. */
int ps2_live_world_pop_alert_icon(ps2_live_world_t *w, ps2_live_alert_icon_t *out);
int ps2_live_world_research_tech_for(ps2_live_world_t *w, int player,
                                     ps2_object_t *building, int16_t tech_id);

#ifdef __cplusplus
}
#endif

#endif
