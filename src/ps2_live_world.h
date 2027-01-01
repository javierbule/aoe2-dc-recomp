#ifndef AOE2DC_PS2_LIVE_WORLD_H
#define AOE2DC_PS2_LIVE_WORLD_H

#include <stddef.h>
#include <stdint.h>
#include "ps2_ai.h"
#include "ps2_ai_notice.h"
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
#include "ps2_group_order.h"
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
    PS2_LIVE_CMD_TECH = 3,
    PS2_LIVE_CMD_GARRISON = 4,     /* then the building or transport */
    PS2_LIVE_CMD_UNLOAD = 5,       /* everybody out of the selected buildings */
    PS2_LIVE_CMD_UNLOAD_SHIP = 6,  /* then the place to unload at */
    PS2_LIVE_CMD_GATE = 7,         /* lock or unlock the selected gate */
    PS2_LIVE_CMD_BELL = 8,         /* town bell of the selected town centers */
    PS2_LIVE_CMD_PATROL = 9,       /* then the place to go to and come back from */
    PS2_LIVE_CMD_ATTACK_GROUND = 10, /* then the place to fire at */
    PS2_LIVE_CMD_STANCE = 11,      /* master_id: 0 aggressive to 3 no attack */
    PS2_LIVE_CMD_GUARD = 12,       /* then the unit or building to guard */
    PS2_LIVE_CMD_FOLLOW = 13,      /* then the unit to follow */
    PS2_LIVE_CMD_KILL = 14,        /* asks first */
    PS2_LIVE_CMD_KILL_YES = 15,
    PS2_LIVE_CMD_KILL_NO = 16,
    PS2_LIVE_CMD_STOP = 17,
    PS2_LIVE_CMD_MARKET = 18,      /* master_id: resource, +4 to buy it */
    PS2_LIVE_CMD_FORMATION = 19,   /* master_id: 2 line, 4 box, 7 and 8 */
    PS2_LIVE_CMD_PACK = 20,        /* trebuchets, to move */
    PS2_LIVE_CMD_UNPACK = 21,      /* and to fire */
    PS2_LIVE_CMD_HEAL = 22,        /* then the unit to heal */
    PS2_LIVE_CMD_CONVERT = 23,     /* then the unit to convert */
    PS2_LIVE_CMD_DROP_RELIC = 24,
    PS2_LIVE_CMD_GATHER = 25,      /* then where new units go */
    PS2_LIVE_CMD_GATHER_OFF = 26,  /* only while it waits for that place */
    PS2_LIVE_CMD_CANCEL = 27,     /* of what waits for a click */
    PS2_LIVE_CMD_BACK_TO_WORK = 28, /* the villagers inside, to what they did */
    PS2_LIVE_CMD_TREASON = 29,      /* only in a regicide: where the kings are */
    PS2_LIVE_CMD_REPAIR = 30,       /* then the building or boat to repair */
    PS2_LIVE_CMD_PAGE = 31,         /* master_id: the panel it opens */
    PS2_LIVE_CMD_LABEL = 32         /* only text: "Sell:" and "Buy:" */
};

/* What the 15 buttons show (game panel+174C: 1, 3, 4, and 9 or 10). */
enum {
    PS2_LIVE_PANEL_MAIN,
    PS2_LIVE_PANEL_BUILDINGS,
    PS2_LIVE_PANEL_MILITARY,
    PS2_LIVE_PANEL_MORE,            /* of a dock or a market */
    PS2_LIVE_PANELS,
    PS2_LIVE_GRID = 15
};

enum { PS2_LIVE_BUILDING_ATTACKERS = 64, PS2_LIVE_UNREACHED = 32 };

/* Who aims at a building that has no behaviour of its own (its list +A4). */
typedef struct {
    int16_t building, attacker, used;
} ps2_live_attacker_t;

/* 150770: a target that a unit leaves alone until some time. */
typedef struct {
    int16_t unit, target;
    uint32_t until;
} ps2_live_unreached_t;

typedef struct {
    int kind;
    int16_t master_id; /* Technology id for PS2_LIVE_CMD_TECH. */
    int16_t icon;
    int16_t wood, food, gold, stone;
    int8_t slot;  /* 0 to 14, five in a row */
    uint8_t off;  /* shown, but it cannot be pressed */
    char label[48];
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
    PS2_LIVE_CAM_GLIDES = 2,
    PS2_LIVE_CHAT_LINES = 8, PS2_LIVE_CHAT_MS = 10000,
    PS2_LIVE_MESSAGE_CAPACITY = 51, /* 188DF0 / 188EA0: slots 0..0x32 */
    PS2_LIVE_MAX_SELECTION = 40, /* 205CA0 player+0xD50 limit 0x28 */
#ifdef _arch_dreamcast
    PS2_LIVE_HEAP_RECORDS = 8192,
#else
    PS2_LIVE_HEAP_RECORDS = 16384,
#endif
    /* Most games never need more than the first; a long path does. */
    PS2_LIVE_OBSTRUCTION_CAPACITY = 4096, PS2_LIVE_OBSTRUCTION_GROW = 512,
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

/* How the game can be won (world+9DA0..9E35 and player+2174). */
enum { PS2_LIVE_VICTORY_STANDARD, PS2_LIVE_VICTORY_CONQUEST, PS2_LIVE_VICTORY_TIME,
       PS2_LIVE_VICTORY_SCORE, PS2_LIVE_VICTORY_CUSTOM };
typedef struct {
    int32_t mode;                              /* world+9DA0 */
    int32_t relics;                            /* world+9DA4: relics on the map */
    int32_t score;                             /* 3173C0 goal */
    float time_left;                           /* world+9DB0 */
    float relic_time[PS2_SCN_MAX_PLAYERS];     /* player+2174, -1 without them */
    int32_t wonder_time[PS2_SCN_MAX_PLAYERS];  /* application+9F8, -1 without one */
    uint8_t time_notice[2], relic_notice[2];   /* 1000 and 500 already said */
    uint8_t reason; /* world+32: 1 conquest, 2 score, 100 wonder, 101 relics, 103 time */
} ps2_live_victory_t;

/* One line of the clocks at the top right (2F0360, 249140). */
enum { PS2_LIVE_CLOCK_TIME = 3, PS2_LIVE_CLOCK_WONDER = 4, PS2_LIVE_CLOCK_RELICS = 5,
       PS2_LIVE_CLOCKS = 10 };
typedef struct {
    int kind, player, years; /* player 0 for the time limit */
} ps2_live_clock_t;

typedef struct ps2_live_world {
    const ps2_campaign_session_t *session;
    ps2_object_registry_t registry;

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

    ps2_sound_view_t sound_view;
    ps2_graphic_sound_view_t graphic_sound_view;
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
    ps2_effect_t *gather_flag; /* 4E3394: where the units of the building go */
    /* world+9E38 +4: an objective is not as it was, and 1D988E0 has not shown
     * them since; the Menu button blinks meanwhile (250030). */
    uint8_t objectives_changed;
    /* Original A801D0 polygon collision controller (1ED150 -> 1E6340/1E6400)
     * and its 9397F0/93C3F0 pools; limit 64 comes from 1E70F0. */
    ps2_path_collision_search_view_t collision_search;
    ps2_path_candidate_state_t collision_candidates;
    ps2_path_collision_candidate_t collision_sentinels[2];
    uint8_t collision_pool_used;
    ps2_path_collision_query_view_t collision_query;
    ps2_path_polygon_bank_view_t collision_polygons;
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
    const ps2_map_objects_t *neighbor_maps[1];
    ps2_object_neighbor_view_t neighbor_view;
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
    int host_player;     /* a game of several consoles: whose fee the computers
                          * pay in the market (2D2750); 0 the one at the screen */
    uint8_t order_quiet; /* an order of somebody at another console: no lines */
    uint32_t world_time_ms;
    uint32_t panel_time_ms; /* unscaled real-time UI clock, supplied by the front end */
    /* 31A160: outlines that blink, one per mask (2 ordered, 4 gained). Only
     * drawn: they are not part of the simulation nor of a saved game. */
    struct { uint32_t since; int16_t id; uint8_t on; } blinks[2];
    /* 252080: buildings that the idle unit buttons gave in this round, civilians and
     * soldiers. Of the screen too, like the blinks. */
    struct { int16_t id[250]; uint16_t next; } idle_in[2];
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
    ps2_live_attacker_t building_attackers[PS2_LIVE_BUILDING_ATTACKERS];
    ps2_live_unreached_t unreached[PS2_LIVE_UNREACHED];
    uint8_t building_attacker_next;
    uint8_t restoring; /* a saved game is taking away what it does not have */
    int triggers_fired;
    char instruction_text[4096];
    char instruction_extra[2][4096];
    char chat_text[4096];
    uint32_t instruction_timer_ms;
    /* 212770: how long each instructions slot still shows; 0 until cleared,
     * -1 gone (its text stays for the objectives). Not saved: a loaded game
     * shows its messages again for their whole time. */
    int32_t instruction_left_ms[3];
    /* 245C70: the last messages on screen, newest first, each for 10 s. */
    uint32_t chat_left_ms[PS2_LIVE_CHAT_LINES];
    int outcome;
    float pending_cam_x, pending_cam_y;
    uint8_t has_pending_cam; /* 1 at once, PS2_LIVE_CAM_GLIDES on its way (208000) */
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
    /* D8F160: scenario effect 10 -> script fact "event-detected".
     * D8ED60: script action "set-signal" -> scenario condition 12. Both are
     * shared by all players and never cleared during a game. */
    uint8_t ai_events[256], ai_signals[256];
    uint8_t difficulty; /* app+9A6: 0 hardest .. 4 easiest, 2 by default */
    uint32_t unported_ai_notifications; /* only kept for the saved games */
    ps2_ai_notices_t ai_notices;        /* 2E2510, until the end of the step */
    /* 2A6070 -> 2B9770 -> player vt38 202D00 AI STOP (0x2C2) orders waiting
     * for the command execution 19C590 that follows the world update. */
    int32_t ai_stop_objects[64];
    uint8_t ai_stop_players[64];
    uint32_t ai_stop_count;

    /* player+0xB90 score objects (310960/315F40), the 2DD3F0 one-second
     * status accumulator and the 3319E0 world game-over latch. */
    ps2_score_history_t score_history[PS2_SCN_MAX_PLAYERS];
    ps2_event_t *score_event_head[PS2_SCN_MAX_PLAYERS];
    ps2_score_battle_t score_battle[PS2_SCN_MAX_PLAYERS];
    uint32_t status_accum_ms;
    int game_over;
    ps2_live_victory_t victory;
    float market_price[3];   /* world +9DCC, +9DC8, +9DD0: food, wood, stone */
    int32_t market_trades[3]; /* +9DE8, +9DD8, +9DE0: bought minus sold */

    /* Active player's attack alerts (player+0x1B60 nodes from 2E2050,
     * consumed each second by 2DD3F0), newest first. */
    ps2_live_attack_alert_t attack_alerts[PS2_LIVE_ATTACK_ALERTS];
    int attack_alert_count;
    /* Last-event ring (3074B0/307A00) and 252D40 icon requests that the
     * front end drains into its 2F5F60 notification panel. */
    ps2_live_event_ring_t events;
    void *event_panel;               /* game+1468 +1064, for 3074B0 */
    float distance_4E35E8;           /* last distance of a repair */
    ps2_live_alert_icon_t icon_queue[PS2_LIVE_ICON_QUEUE];
    int icon_queue_count;
    size_t player_index_capacities[PS2_SCN_MAX_PLAYERS][PS2_LIVE_INDEX_CATEGORIES];

    /* Saved games: how the start looked, and the technology effects applied
     * since then (player << 12 | effect), in order. */
    struct ps2_live_save_base *save_base;
    uint16_t *effect_log;
    size_t effect_log_count, effect_log_capacity;
    uint8_t effect_log_lost;
    uint8_t speed_locked; /* 188510: the speed cannot be changed; not saved */

    /* From here on nothing that a saved game holds: to check one in the middle of a game
     * only what is above is allocated (codec_open), because the whole does not fit. */
    ps2_object_pool_t object_pool;
    ps2_score_t scores[PS2_SCN_MAX_PLAYERS];
    ps2_math_tables_t math;
    /* Pooled PS2 engine subsystems (all heap-allocated inside this struct). */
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
    /* Zones of the map for the computers' groups. Units are created with
     * f60 = 0 and so never fill region_cache; these take the last slots of its
     * bank. ai_zone_of: slot + 1 of each table of costs. */
    int8_t ai_zone_count, ai_zone_of[GENIE_TERRAIN_TABLE_COUNT];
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
    ps2_group_ops_t group_ops;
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
    const ps2_sound_t *sound_slots[512];
    ps2_path_collision_candidate_t collision_candidate_pool[256];
    ps2_obstruction_record_t *collision_query_records[256];
    ps2_path_polygon_view_t *collision_polygon_slots[256];
    ps2_path_polygon_view_t collision_polygon_pool[256];
} ps2_live_world_t;

/* Allocates and initializes a complete live scenario world from a loaded
 * campaign session and ELF path (for math tables). Returns NULL on error. */
ps2_live_world_t *ps2_live_world_create(const ps2_campaign_session_t *session,
                                        const char *elf_path);
/* Same world, but takes the map tiles and frees the civilization data that
 * only creation needs, so the session cannot create another world (reload it
 * to restart). The caller still releases the session, also after a failure. */
ps2_live_world_t *ps2_live_world_create_consuming(ps2_campaign_session_t *session,
                                                  const char *elf_path);
const char *ps2_live_world_last_error(void);
void ps2_live_world_release(ps2_live_world_t *w);

/* 188EA0 history; entries are owned by the world and retained after the HUD
 * notice expires. Lookup is oldest first. */
int ps2_live_world_record_message(ps2_live_world_t *w, const char *text);
const char *ps2_live_world_message(const ps2_live_world_t *w, unsigned index);

/* Advances world simulation by dt_ms milliseconds using ps2_object_update_registry_tick. */
enum { PS2_LIVE_TICK_MAX_MS = 300 }; /* 331270: 100 real ones by the fast speed, 3 */
int ps2_live_world_tick(ps2_live_world_t *w, uint32_t dt_ms);
/* 253F20 and 212770: what is written on the screen lasts in real time, whatever
 * the speed of the world. */
void ps2_live_world_age_texts(ps2_live_world_t *w, uint32_t real_ms);
/* Execute (19C590 -> 202D60 -> 147A50) and clear the queued AI STOP
 * orders; ps2_live_world_tick calls it right after the object update. */
int ps2_live_world_flush_ai_orders(ps2_live_world_t *w);

/* 202830: player+0xBA6 0 playing, 1 won, 2 lost; the objects of who
 * loses after 60 s stop and stay on the map (rules before MINDS kill them).
 * Recomputes w->outcome. */
void ps2_live_world_set_player_status(ps2_live_world_t *w, int player, int status);
/* The same for one who gives up, which is told in other words. */
void ps2_live_world_resign(ps2_live_world_t *w, int player);
/* 204A90 (trigger effect 13): an undecided player wins; the status pass
 * (3319E0) then defeats everyone still undecided. */
void ps2_live_world_award_victory(ps2_live_world_t *w, int player);
/* 204AF0: the player wins, allied-victory partners win too, everyone else
 * loses. */
void ps2_live_world_declare_victory(ps2_live_world_t *w, int player);
/* The clocks to show, at most PS2_LIVE_CLOCKS. Returns how many. */
int ps2_live_world_clocks(const ps2_live_world_t *w, ps2_live_clock_t out[PS2_LIVE_CLOCKS]);
/* The player's name as the original shows it. */
void ps2_live_world_player_name(const ps2_live_world_t *w, int player, char *out, size_t size);
/* 2DD3F0 + 3319E0: per-second exploration/defeat checks and conquest. */
int ps2_live_world_update_status(ps2_live_world_t *w, uint32_t dt_ms);
/* Copies the finished game's player scores for the Achievements screen. */
void ps2_live_world_score_summary(const ps2_live_world_t *w, ps2_score_summary_t *out);

/* Queries nearest live, visible-to-active-player object within max_dist of (wx, wy). */
/* Whether the active player is shown this memory (type 25) under the fog. */
int ps2_live_world_remembered(const ps2_live_world_t *w, const ps2_object_t *o);
ps2_object_t *ps2_live_world_pick(ps2_live_world_t *w, float wx, float wy, float max_dist);

/* Selection helpers for active_player units/buildings. */
int ps2_live_world_select(ps2_live_world_t *w, ps2_object_t *obj, int append);
enum {
    PS2_LIVE_GROUP_CREATE,
    PS2_LIVE_GROUP_ADD,
    PS2_LIVE_GROUP_SELECT,
    PS2_LIVE_GROUP_CENTER,
    PS2_LIVE_GROUP_DISSOLVE,
    PS2_LIVE_GROUP_JOIN /* 24CCD0 with Shift: selects them too, nothing else */
};
/* A click with Ctrl or Shift on one of the selected; how many are left. */
int ps2_live_world_select_filter(ps2_live_world_t *w, const ps2_object_t *obj, int shift,
                                 int ctrl);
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
/* 31C8D0: adds these, in their order and without a sound, up to 40. What was
 * selected goes when it is not the player's or is of another kind. Returns how
 * many are in it, those that already were included, or -1. */
int ps2_live_world_select_box(ps2_live_world_t *w, ps2_object_t *const *objects, int count);
/* 32AAD0 with Shift or Ctrl: one more, by the same rule, or one less if it was
 * selected. Returns the selection count, -1 for invalid arguments. */
int ps2_live_world_select_toggle(ps2_live_world_t *w, ps2_object_t *obj);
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
/* 1 when this one has a task of a kind, or of any with -1, for the target. */
int ps2_live_world_has_order(ps2_live_world_t *w, ps2_object_t *o, ps2_object_t *target,
                             int32_t kind);
/* 30A7F0, mode 0x6F: what the unit that a building is there for would do with
 * the target of its gather point: 0 nothing, 1 something, 2 attack or convert.
 * which: 0 to 2, a dock has three units and the rest one. */
int ps2_live_world_gather_task(ps2_live_world_t *w, ps2_object_t *building, ps2_object_t *target,
                               int which);
/* 1 when something selected would attack the target if ordered to it. */
int ps2_live_world_would_attack(ps2_live_world_t *w, ps2_object_t *target);
/* What can be chosen: what is alive, and what there is something to take from. */
int ps2_live_world_selectable(const ps2_object_t *o);
/* 32DA90: how many of the selection have a task of that kind for it. each:
 * ask every one, or only the first of each type for all of them. */
int ps2_live_world_acting_units(ps2_live_world_t *w, ps2_object_t *target, int32_t kind,
                                int each);
/* Unload every unit of a building or transport (command 2CFC20, mode 0).
 * (-1, -1) lets each one leave at the nearest free point. Returns how many
 * left, or -1. */
int ps2_live_world_unload(ps2_live_world_t *w, ps2_object_t *container, float x,
                          float y);
/* One unit of the player's building or transport (command 2CFC20, mode 3).
 * Returns 1 when it left, 0 when there is no room. */
int ps2_live_world_unload_one(ps2_live_world_t *w, ps2_object_t *container,
                              ps2_object_t *unit);
/* The same for a building of any player (2D2250 mode 3). */
int ps2_live_world_let_out(ps2_live_world_t *w, ps2_object_t *building, ps2_object_t *unit);
/* Modes 3 to 6 of 2CFC20: this one, the ones of its kind, all but this one, or
 * all but its kind. How many left; only the first works in a transport. */
enum { PS2_LIVE_UNLOAD_ONE = 3, PS2_LIVE_UNLOAD_KIND, PS2_LIVE_UNLOAD_OTHERS,
       PS2_LIVE_UNLOAD_OTHER_KINDS };
int ps2_live_world_unload_like(ps2_live_world_t *w, ps2_object_t *container,
                               ps2_object_t *unit, int mode);
/* Garrison order (task kind 3) for the selected units that have that task;
 * returns how many took it. */
int ps2_live_world_garrison(ps2_live_world_t *w, ps2_object_t *target);
/* 2D2250 mode 0 for the selection: buildings let everybody out, transports
 * sail to (x, y) and unload there (task kind 0xC); (-1, -1) = buildings only. */
int ps2_live_world_unload_selected(ps2_live_world_t *w, float x, float y);
/* Building vt+38C (2715E0) and vt+390 (2715F0): locked gate flag 0x2000. */
/* Everything but buildings. A trebuchet is one for the game data, folded or
 * not (classes 0x33 and 0x36), and a unit for the player. */
int ps2_live_world_is_mobile(const ps2_object_t *o);
/* 2CF100, orders 1 and 2: the selected trebuchets pack or unpack where they
 * are. Returns how many do. */
int ps2_live_world_pack_selected(ps2_live_world_t *w, int pack);
int ps2_live_world_gate_locked(const ps2_object_t *gate);
int ps2_live_world_lock_gate(ps2_live_world_t *w, ps2_object_t *gate, int locked);
/* 2D0160: the player's button. Returns 2 when now locked, 1 when unlocked. */
int ps2_live_world_toggle_gate(ps2_live_world_t *w, ps2_object_t *gate);
/* 2E4F30: villagers near the selected town centers take shelter, or go back to
 * work if it was already rung. 2 when now rung, 1 when not, 0 without a town
 * center. *audible says whether the player hears it from the current view. */
int ps2_live_world_ring_bell(ps2_live_world_t *w, int *audible);
int ps2_live_world_bell_rung(const ps2_object_t *center);
/* 2E4D80: the villagers inside the selected buildings go back to work. */
int ps2_live_world_back_to_work(ps2_live_world_t *w);
/* Order 0x2C7: walk between the present place and (x, y), fighting on the way.
 * 1 when the unit patrols, 0 when it cannot, -1 on error. */
int ps2_live_world_patrol(ps2_live_world_t *w, ps2_object_t *o, float x, float y);
int ps2_live_world_patrol_selected(ps2_live_world_t *w, float x, float y);
/* The same through several points of the map, ten at most. */
int ps2_live_world_patrol_points(ps2_live_world_t *w, const float (*points)[2], int count);
/* 207140 and 19CAA0: the selected units go through the middle of this tile when
 * they are next sent somewhere. How many took it. */
enum { PS2_LIVE_WAYPOINTS = 100 }; /* a route counts its points in a signed byte */
int ps2_live_world_waypoint_selected(ps2_live_world_t *w, float x, float y);
/* 2CE7A0: the selected siege weapons and cannon galleons fire at a place. */
int ps2_live_world_attack_ground(ps2_live_world_t *w, float x, float y);
/* Orders of the selected units. How many took them, or -1. */
int ps2_live_world_stop_selected(ps2_live_world_t *w);
/* The same orders for units of a computer: 19AD30 for up to forty units, which
 * makes groups of them, and a stop for one. */
int ps2_live_world_order_units(ps2_live_world_t *w, ps2_object_t *target, float x, float y,
                               const int32_t *ids, int count);
/* 19CE60 (order 0x1F) before it: the groups go through some points first. */
int ps2_live_world_order_units_through(ps2_live_world_t *w, ps2_object_t *target, float x, float y,
                                       const int32_t *ids, int count, const float (*points)[2],
                                       int point_count);
int ps2_live_world_stop_unit(ps2_live_world_t *w, ps2_object_t *unit);
/* The terrains a building asks for: where a dock may stand. */
int ps2_live_world_on_shore(const ps2_live_world_t *w, const ps2_object_master_t *m,
                            float x, float y);
/* 0 aggressive, 1 defensive, 2 stand ground, 3 no attack. */
int ps2_live_world_stance_selected(ps2_live_world_t *w, int stance);
int ps2_live_world_guard_selected(ps2_live_world_t *w, ps2_object_t *target);
int ps2_live_world_follow_selected(ps2_live_world_t *w, ps2_object_t *target);
/* Destroys the first selected object of the player, unit or building. */
int ps2_live_world_kill_selected(ps2_live_world_t *w);
/* The same for a building of a computer. */
int ps2_live_world_destroy(ps2_live_world_t *w, ps2_object_t *o);
/* Market, for resource 0 food, 1 wood or 2 stone, 100 units at a time.
 * The price in gold a player gets or pays (2E5A60). */
int ps2_live_world_market_price(const ps2_live_world_t *w, int player, int resource,
                                int buy);
/* 2E5720 and 2E5830. 1 done, 0 when the player cannot pay, -1 on error. */
int ps2_live_world_market_trade(ps2_live_world_t *w, int player, int resource, int buy);
/* Diplomacy panel (1DAC350). A finished market is what the panel asks before
 * it offers tributes. */
int ps2_live_world_has_market(const ps2_live_world_t *w, int player);
/* 2CE430, mode 0: 0 ally, 1 neutral, 3 enemy. 1 changed, 0 nothing to change
 * or the teams are locked, -1 on error. */
int ps2_live_world_set_stance(ps2_live_world_t *w, int player, int other, int stance);
int ps2_live_world_set_allied_victory(ps2_live_world_t *w, int player, int allied);
/* 2CE8A0. rate is the fee, resource 46 of the player that pays. */
int ps2_live_world_tribute(ps2_live_world_t *w, int from, int to, int resource,
                           float amount, float rate);
/* What the player at the controls reads and hears when it gets one. */
int ps2_live_world_tribute_notice(ps2_live_world_t *w, int from, int to, int resource,
                                  float amount);
/* What a computer or a person writes to the player at the controls, "name: text". */
int ps2_live_world_chat(ps2_live_world_t *w, int from, const char *text);
/* A line of the game itself. */
int ps2_live_world_say(ps2_live_world_t *w, const char *text);
int ps2_live_world_destroy_object(ps2_live_world_t *w, ps2_object_t *o); /* vt+358 */
int ps2_live_world_unit_idle(const ps2_object_t *o);                     /* 13ACA0 */
int ps2_live_world_same_land(const ps2_live_world_t *w, const ps2_object_t *a,
                             const ps2_object_t *b);                    /* 269FF0 */
/* 2E5030. 1 done, 0 without a regicide or the gold, -1 on error. */
int ps2_live_world_spy(ps2_live_world_t *w, int player);
/* 1 a wall fits on the tile, 0 no, 2 the player has not seen it, -1 on error. */
int ps2_live_world_tile_site(ps2_live_world_t *w, int player, int16_t master, int x, int y);
/* 2CDA10 and 2CD150: pays for the site of a wall or gate, a gate in place of
 * the walls under it. 0 when it cannot be paid or does not fit. */
int ps2_live_world_place_wall(ps2_live_world_t *w, int player, int16_t master, float x, float y);
/* 24BCB0 and 2CD150: why the player cannot build it now, as a string id: too
 * many of them or not enough of something. 0 when it can, or -1. */
int ps2_live_world_build_refusal(const ps2_live_world_t *w, int16_t master);
/* 30C6C0: the tile number k of a wall drawn from one tile to another, straight
 * or with one corner, and the shape its piece has there. 0 past the end. */
int ps2_live_world_wall_line(int x0, int y0, int x1, int y1, int k, int *x, int *y, int *shape);
/* 2CD550: the chosen villagers build that wall as far as it can be paid. The
 * pieces placed, or -1. */
int ps2_live_world_build_walls(ps2_live_world_t *w, int16_t master, int x0, int y0, int x1,
                               int y1);
/* 31B8E0: the gate that goes with the walls around the place, or the same. */
int ps2_live_world_gate_facing(const ps2_live_world_t *w, int16_t master, float x, float y);
int ps2_live_world_garrison_unit(ps2_live_world_t *w, ps2_object_t *o, ps2_object_t *target);
int ps2_live_world_can_convert(const ps2_object_t *monk, const ps2_object_t *target);
/* Whether the unit has room on some side of the target. */
int ps2_live_world_free_side(ps2_live_world_t *w, ps2_object_t *o, const ps2_object_t *target);
int ps2_live_world_flee(ps2_live_world_t *w, ps2_object_t *o); /* 14B320 */
enum { PS2_LIVE_PATROL_POINTS = 11 }; /* where it began and ten more (30A310) */
typedef struct {
    int32_t count, index;   /* points, and the one the unit walks to */
    uint32_t flags;         /* path node +18: 1 patrol, 2 and back, 4 forwards */
    int32_t walking;        /* 0 while it fights before going on */
    float points[PS2_LIVE_PATROL_POINTS][3]; /* x, z, y */
} ps2_live_patrol_t;
/* The waypoints that a unit has still to go through, x, z, y. */
int ps2_live_world_points_ahead(const ps2_object_t *o, float (*points)[3], int limit);
int ps2_live_world_patrol_route(const ps2_live_world_t *w, const ps2_object_t *o,
                                ps2_live_patrol_t *out);
/* The formation of the selected units; those near each other form a group.
 * How many groups, 0 when they are too far apart. */
int ps2_live_world_formation_selected(ps2_live_world_t *w, int type);
/* 24FC30: which of the four formation buttons is lit, 2, 4, 7 or 8. */
int ps2_live_world_formation_in_use(const ps2_live_world_t *w);
/* Name of a button: the first line of its string, the rest explains it. */
void ps2_live_button_label(char *out, size_t size, unsigned string);
/* Buttons Heal and Convert: the selected monks that can do it to the target. */
int ps2_live_world_heal_selected(ps2_live_world_t *w, ps2_object_t *target);
int ps2_live_world_repair_selected(ps2_live_world_t *w, ps2_object_t *target);
int ps2_live_world_convert_selected(ps2_live_world_t *w, ps2_object_t *target);
/* 2D08B0: the selected monks leave their relics beside them. */
int ps2_live_world_drop_relic(ps2_live_world_t *w);
/* 2D03F0: gather point of the selected buildings; how many took it. */
int ps2_live_world_gather_selected(ps2_live_world_t *w, ps2_object_t *target,
                                   float x, float y);
int ps2_live_world_gather_off(ps2_live_world_t *w);
/* 24D550: queues up to `quantity` units, fewer when there is no room (15) or
 * not enough to pay them. How many; *notice is the string of the reason when
 * they are fewer, or 0. A negative quantity takes units out (26FFB0). */
int ps2_live_world_train_units(ps2_live_world_t *w, ps2_object_t *building,
                               int16_t master_id, int quantity, int *notice);
/* 2CF100 case 4: takes out the unit at a place of the queue. */
int ps2_live_world_unqueue(ps2_live_world_t *w, ps2_object_t *building, int place);
/* 24D4F0 on a building -> 270EF0: stops its research, or else empties the queue. */
int ps2_live_world_stop_building(ps2_live_world_t *w, ps2_object_t *building);
/* 24DCF0 -> 2D2420: the flare of the shortcuts window at a place of the map. */
int ps2_live_world_send_signal(ps2_live_world_t *w, float x, float y);
int ps2_live_world_restore_patrol(ps2_live_world_t *w, ps2_object_t *o,
                                  const ps2_live_patrol_t *route);
/* vt+58 of any object plus the notice of trigger effect 18. */
int ps2_live_world_change_owner(ps2_live_world_t *w, ps2_object_t *o, int player);
/* Trigger effects 17 and 22 for one object. */
int ps2_live_world_unload_effect(ps2_live_world_t *w, ps2_object_t *o, float x, float y);
int ps2_live_world_stop_object(ps2_live_world_t *w, ps2_object_t *o);
/* 324910: the object is inside the current view. 1 without a camera. */
int ps2_live_world_on_screen(const ps2_live_world_t *w, const ps2_object_t *o);

/* Cycles active player's controllable units / town center for L/R focus jump. */
ps2_object_t *ps2_live_world_next_player_unit(ps2_live_world_t *w, int *cursor);
/* Where a new game's view starts (2E08C0); 0 when the player has nothing.
 * scenario is NULL for random maps. */
int ps2_live_world_start_view(const ps2_live_world_t *w, const ps2_scenario_t *scenario,
                              float *x, float *y);
/* Game screen buttons 0xA1/0xAC (251B70/251CD0): next idle civilian or
 * military unit after the object whose id is *last_id, which is updated. */
/* What the views of the minimap ask about a unit (13ACA0, 309330, 268610). */
int ps2_live_world_unit_fighting(const ps2_object_t *o);
int ps2_live_world_troops_inside(const ps2_object_t *o);
/* 2EDA60: what another player has is no longer chosen once it is out of sight,
 * but for docks and markets. 1 when something was let go. */
int ps2_live_world_let_go_unseen(ps2_live_world_t *w);
ps2_object_t *ps2_live_world_next_idle_unit(ps2_live_world_t *w, int military,
                                            int32_t *last_id);

/* Scenario ID lookup & live runtime spawning (used by triggers and production). */
ps2_object_t *ps2_live_world_find_scn_id(ps2_live_world_t *w, int32_t scn_id);
/* A tile's visibility as it is drawn: without fog (map+8ECE is 0) what was
 * explored is in sight. */
static inline int ps2_live_world_seen(const ps2_live_world_t *w, int visible) {
    return visible == 0x80 && w->object_audio_view.map_f8ECE == 0 ? 0x0F : visible;
}
/* vt+3C as 301A90 asks before a trigger creates a unit: 1 there is room, 0 no. */
int ps2_live_world_create_fits(ps2_live_world_t *w, int player, int16_t id, float x, float y);
ps2_object_t *ps2_live_world_spawn_unit(ps2_live_world_t *w, int player,
                                        int16_t master_id, float wx, float wy,
                                        float angle, uint8_t state);

/* C2: Building unit production & villager construction commands. */
int ps2_live_world_list_commands(const ps2_live_world_t *w, ps2_live_cmd_t *out, int max_cmds);
/* 24E270: what each of the 15 places has, kind 0 for none. The number of
 * buttons, or a diagnosed -1. */
int ps2_live_world_command_grid(const ps2_live_world_t *world, int page,
                                ps2_live_cmd_t out[PS2_LIVE_GRID]);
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
/* The same, and `who` goes to build it. */
int ps2_live_world_place_building_with(ps2_live_world_t *w, int player,
                                       int16_t building_master_id, float wx, float wy,
                                       ps2_object_t *who);
/* 1FE340: whether `who` can walk up to an object: 1, 0 or -1. */
int ps2_live_world_route(ps2_live_world_t *w, ps2_object_t *who, ps2_object_t *target);
/* 1DDBE0: the same until the target is `range` away. */
int ps2_live_world_reaches(ps2_live_world_t *w, ps2_object_t *who, ps2_object_t *target,
                           float range);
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
/* 248520 and 290425: shows or hides the flag at the gather point of the first
 * selected object. Not part of the game's rules nor of its saves. 1, or -1. */
int ps2_live_world_update_gather_flag(ps2_live_world_t *w);
int ps2_live_world_clear_command_markers(ps2_live_world_t *w);
/* 31A160 and 31A040: blink the outline of an object for 1.5 s, and the bits
 * (2 or 4) its outline has now. */
void ps2_live_world_blink(ps2_live_world_t *w, ps2_object_t *o, uint8_t mask);
uint8_t ps2_live_world_blink_flags(const ps2_live_world_t *w, int16_t id);
int ps2_live_world_emit_command_marker(ps2_live_world_t *w, int32_t graphic_id,
                                       uint32_t extra_flags, int32_t lifetime,
                                       float x, float y, int clear);
/* 307A00: steps back through the event ring; returns 1 with the clamped
 * view position or 0 when there is no event. */
int ps2_live_world_next_event(ps2_live_world_t *w, float *x, float *y);
/* Removes the oldest pending 252D40 icon request; returns 0 when empty. */
int ps2_live_world_objective_changed(ps2_live_world_t *w);
int ps2_live_world_pop_alert_icon(ps2_live_world_t *w, ps2_live_alert_icon_t *out);
int ps2_live_world_research_tech_for(ps2_live_world_t *w, int player,
                                     ps2_object_t *building, int16_t tech_id);

/* Pieces of ps2_live_save.c that need the live services. Objects come back
 * without any of the side effects of creating or losing one. */
int ps2_live_world_restore_remove(ps2_live_world_t *w, ps2_object_t *o);
ps2_object_t *ps2_live_world_restore_object(ps2_live_world_t *w, int32_t id,
                                            uint8_t pool, int player,
                                            const ps2_object_master_t *master,
                                            unsigned lists);
int ps2_live_world_restore_place(ps2_live_world_t *w, ps2_object_t *o,
                                 int on_map, int obstructs);
int ps2_live_world_marks_grid(const ps2_object_t *o);
void ps2_live_world_expected_grid(const ps2_live_world_t *w, int32_t y, uint32_t *row);
int ps2_live_world_restore_leak(ps2_live_world_t *w, const ps2_object_t *o);
int ps2_live_world_expects_known(const ps2_live_world_t *w, int32_t player,
                                 const ps2_object_t *o);
int ps2_live_world_restore_known(ps2_live_world_t *w, int32_t player,
                                 const ps2_object_t *o);
int ps2_live_world_restore_sight(ps2_live_world_t *w, const uint16_t *explored);
int ps2_live_world_restore_heights(ps2_live_world_t *w);

#ifdef __cplusplus
}
#endif

#endif
