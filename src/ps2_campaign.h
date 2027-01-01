#ifndef AOE2DC_PS2_CAMPAIGN_H
#define AOE2DC_PS2_CAMPAIGN_H

/* Port of the SLES-50282 campaign/scenario file chain (AGE2.ELF).
 * Every ps2_func_XXXXXX mirrors the PS2 function at that address. */

#include <stddef.h>
#include <stdint.h>
#include "ps2_object.h"
#include "ps2_sprite.h"
#include "ps2_visibility.h"

#define PS2_CAMPAIGN_COUNT 5
#define PS2_CAMPAIGN_ENTRY_SIZE 72u
#define PS2_CAMPAIGN_SLOT_SIZE 0x1B0u
#define PS2_CAMPAIGN_MAX_STATUS 7
#define PS2_STAGING_CHUNK 0x100000u
/* 0x1E98000..0x2000000: the PS2 staging area runs to the end of 32 MB RAM. */
#define PS2_STAGING_SIZE 0x168000u
#define PS2_MEMFILE_SLOTS 2

typedef struct {
    uint32_t size;
    uint32_t start_sector;
    uint32_t sector_count;
} ps2_resource_t;

/* Reads count 2048-byte sectors; lba is relative to ALL_DATA.BIN (the PS2
 * adds 50000 in func_12C388). Returns 0 on success. */
typedef int (*ps2_sector_reader_t)(void *ctx, uint32_t lba, uint32_t count, void *dst);

/* Campaign file info, 0x1C bytes on PS2. */
typedef struct {
    char version[4];
    char name[12];
    uint32_t count;
    const uint8_t *entries;
    int32_t resource;
} ps2_campaign_info_t;

/* Campaign progress record, 0x28 bytes on PS2. */
typedef struct {
    char name[16];
    int32_t current;
    int32_t count;
    int32_t unlocked;
    uint8_t status[PS2_CAMPAIGN_MAX_STATUS];
    const ps2_campaign_info_t *info;
} ps2_campaign_record_t;

/* Installs the resource table (D_003921D0) and the sector source. */
int ps2_campaign_runtime_init(const ps2_resource_t *table, unsigned count,
                              ps2_sector_reader_t reader, void *ctx);
/* The buffer scenarios are read through. 1 when it was allocated now (release
 * it after the read), 0 when it was already there, -1 without memory. */
int ps2_campaign_acquire_staging(void);
void ps2_campaign_release_staging(void);
void ps2_campaign_runtime_shutdown(void);
/* Borrowed table entry; NULL when the source is absent or index is outside it. */
const ps2_resource_t *ps2_campaign_resource(int32_t resource);
/* Owned private resource bytes, read with raw=1 and sector padding so an
 * active staging-backed memory file stays intact. size receives the logical
 * byte count on success only. NULL on diagnosed error; caller frees result. */
uint8_t *ps2_campaign_load_resource(int32_t resource, size_t *size);

/* Memory files (0xC5C2A0). */
int ps2_func_219FB0(const uint8_t *base, uint32_t size, int8_t flag_a, int8_t flag_b);
void ps2_func_21A040(int slot);
void ps2_func_21A0F0(int slot);
int ps2_func_21A100(int slot, void *dst, uint32_t n);
int ps2_func_21A4E0(int slot);
void ps2_func_21A500(int slot, int8_t value);
int ps2_func_21A0A0(const ps2_resource_t *entry, uint32_t offset, uint32_t size);
/* Resource reader. */
int ps2_func_21BC30(const ps2_resource_t *entry, uint8_t *dest, uint32_t offset,
                    uint32_t size, int raw);
/* Engine file read/close on memory slots. */
int ps2_func_226D40(int fd, void *buf, uint32_t n);
int ps2_func_226BF0(int fd);
/* Engine read through the decompressor gate. */
int ps2_func_226D90(int fd, void *buf, uint32_t n);
/* DC glue: read position of a memory slot, or -1. */
int ps2_memfile_tell(int slot);
/* Borrow unread bytes from an uncompressed slot until it is closed.
 * Returns 0 on success, -1 for an invalid slot or decompressor stream. */
int ps2_memfile_view(int slot, const uint8_t **data, size_t *size);
/* Staging area at 0x1E98000, for tests. */
const uint8_t *ps2_campaign_staging(void);

/* Campaign file info. */
int ps2_func_188C20(ps2_campaign_info_t *info, int index);
int ps2_func_188CF0(const ps2_campaign_info_t *info, int scenario);
const char *ps2_func_188DB0(const ps2_campaign_info_t *info);
uint32_t ps2_func_188DC0(const ps2_campaign_info_t *info);
const char *ps2_func_188DD0(const ps2_campaign_info_t *info, int scenario);

/* Campaign progress record. */
void ps2_func_342820(ps2_campaign_record_t *rec);
void ps2_func_342900(ps2_campaign_record_t *rec, const ps2_campaign_info_t *info);
void ps2_func_3429E0(ps2_campaign_record_t *rec, const ps2_campaign_info_t *infos, int count);
int ps2_func_342AB0(ps2_campaign_record_t *rec, int index, int force);
int ps2_func_342B30(const char *a, const char *b);
int ps2_func_342B60(const ps2_campaign_record_t *rec, char ***list, int *current);
int ps2_func_342C20(const ps2_campaign_record_t *rec);
void ps2_func_342C30(ps2_campaign_record_t *rec);
int ps2_func_342CD0(const ps2_campaign_record_t *rec, int index);
int ps2_func_342D20(const ps2_campaign_record_t *rec);
void ps2_campaign_free_list(char **list, int count);

/* Scenario version gate of func_003322F0 (versions at 0x4D1E20). The body
 * loader is vtable slot 0x50 of the world object and is passed in as a
 * callback; reset (slot 0x5C) is optional. Returns 1 on an accepted file. */
typedef void (*ps2_scenario_reset_t)(void *self);
typedef int (*ps2_scenario_body_t)(void *self, int fd, int arg);
int ps2_func_003322F0(void *self, const ps2_campaign_record_t *rec, int arg,
                      ps2_scenario_reset_t reset, ps2_scenario_body_t body,
                      char version_out[5]);

/* Index of the "cam8" info, as searched by func_00258A80 for Tutorial. */
int ps2_campaign_find_tutorial(const ps2_campaign_info_t *infos, int count);

/* DC glue, not PS2 code: selects a scenario with func_342AB0 (forced, as 255BF0),
 * runs the func_003322F0 gate and reads the scenario through world vt+0x50.
 * The parsed world is released here; engine object construction and gameplay
 * integration are pending. Live registries can be advanced with
 * ps2_object_update_registry_tick once their original update services exist. */
int ps2_campaign_try_scenario(ps2_campaign_record_t *rec, int index,
                              char *msg, size_t msg_size);

/* How a game starts. A saved game only holds what differs from its start, so
 * it must be rebuilt with the rules it was saved with. */
enum {
    PS2_RULES_FIRST = 0,
    PS2_RULES_SPREAD_RELICS = 1, /* 22D930 places the relics */
    PS2_RULES_START = 2,         /* what 330950 and 310960 set up */
    PS2_RULES_MARKET = 3,        /* computers buy and sell */
    PS2_RULES_GROUPS = 4,        /* orders to several units make groups */
    PS2_RULES_MONKS = 5,         /* monks start with their faith */
    PS2_RULES_SIEGE = 6,         /* trebuchets can take orders */
    PS2_RULES_SCRIPTS = 7,       /* everything the computers' scripts order and ask */
    PS2_RULES_AI_UNITS = 8,      /* computers explore, fish, trade and attack in groups */
    PS2_RULES_COUNTS = 9,        /* 26EF50 counts, flat flags, queues without houses */
    PS2_RULES_TRANSPORTS = 10,   /* computers cross the water with transports */
    PS2_RULES_BEACHES = 11,      /* 22F520 draws the random maps; docks need a beach */
    PS2_RULES_MISSIONS = 12,     /* 305CB0: first ages and what a mission forbids */
    PS2_RULES_CLIFFS = 13,       /* 228AD0: cliffs on the random maps; 2DCC30: pictures */
    PS2_RULES_SITES = 14,        /* 298900: where the computers build; 1C7860: slopes and what nobody saw */
    PS2_RULES_PERSONALITY = 15,  /* 143AD0: the character of each computer is drawn */
    PS2_RULES_STACKED = 16,      /* master+172: what a finished town centre or gate leaves */
    PS2_RULES_PLAN = 17,         /* 283A10: computers plan what they build and try again */
    PS2_RULES_SPREAD = 18,       /* 29B680: a place is looked for in several steps */
    PS2_RULES_FISHING = 19,      /* 295A40 and 296540 to the letter: fish and docks */
    PS2_RULES_ATTACKERS = 20,    /* groups that attack by themselves (sn 0x24, 0x3A) */
    PS2_RULES_ROUTES = 21,       /* 1E9150: no way around something leaves the map */
    PS2_RULES_HEIGHTS = 22,      /* 277450: blows from above; 276CA0: spoilt meat; 2C4A80: villagers; 26E940: foundations */
    PS2_RULES_WALLS = 23,        /* 26E560: a wall takes the shape its neighbours ask for */
    PS2_RULES_TRIGGERS = 24,     /* 301A90: where the triggers create and send */
    PS2_RULES_NUMBERS = 25,      /* 2B9B30: sn 0x94 of the computers; a patrol goes on where it was */
    PS2_RULES_MINDS = 26,        /* 2C3630: animals, kings, carts and boats with nothing to do; the computers to
                                  * the letter; 14C480, 14D2A0, 148050: calls for help, who is attacked and when */
    PS2_RULES_CLEARINGS = 27,    /* 22F950: no cliff within 15 tiles of where a land starts */
    PS2_RULES_HEARD = 28,        /* 2902A0: the computers hear the numbers that people write */
    PS2_RULES_EVENTS = 29,       /* 303720, 302E00, 302350 and 3014A0: when the triggers look and what stops them;
                                  * 238670: the names of the map sizes in the scripts */
    PS2_RULES_REGICIDE = 30,     /* 310960: a regicide is always won by conquest */
    PS2_RULES_DELETES = 31,      /* 282530, 282650: what a computer pulls down */
    PS2_RULES_REACHES = 32,      /* 2A2360: a group of a computer that cannot get to a target takes another */
    PS2_RULES_GROUND = 33,       /* 266D20: all that a game starts with stands on the ground */
    PS2_RULES_WAYS = 34,         /* 1DDE40: a computer attacks what only walls are around */
    PS2_RULES_EXITS = 35,        /* 1EA7E0: a way out of what a unit touches counts on any side */
    PS2_RULES_CURRENT = PS2_RULES_EXITS
};

typedef struct {
    ps2_scn_world_t *world;
    ps2_object_civ_t *civilizations[GENIE_CIV_COUNT];
    const ps2_object_civ_t *player_civ[PS2_SCN_MAX_PLAYERS];
    /* Borrowed, parsed Genie tables indexed by unit id. These point into the
     * corresponding owned player_civ and are ready for world_spawn_scenario_units
     * with definition_count=GENIE_MAX_UNITS; valid until session release. */
    const genie_unit_t *player_unit_definitions[PS2_SCN_MAX_PLAYERS];
    ps2_graphic_table_t *graphics;
    ps2_object_terrain_tables_t *terrain_tables;
    const ps2_los_tables_t *los_tables;
    unsigned civilization_count, unit_count;
    int32_t campaign_resource;
    int all_techs; /* original application+11FD: skip civ tech-tree restrictions */
    int regicide; /* application+120A (2FEE80): a player without a king loses */
    int difficulty; /* application+9A6: 0 hardest .. 4 easiest; campaigns use 2 */
    /* Random map settings 2FEC00/2FEC10; campaigns use scenario+5224 instead. */
    int victory, victory_amount;
    int rules;        /* PS2_RULES_* */
    int random_map;   /* application+910 is 0: 310960 sets the resources */
    int map_id;       /* 2FEB80: 9 arabia .. 23 team islands, 0 for scenarios */
    int lock_teams;   /* 188520 */
    int resources;    /* 2FEDA0: 0 and 1 low, 2 medium, 3 high */
    int deathmatch;   /* 2FEDD0 */
    int starting_age; /* 2FEDB0: 3 feudal .. 6 post-imperial */
    int reveal_map;   /* 2FEA80: 1 explored, 2 also without fog */
    uint8_t team[PS2_SCN_MAX_PLAYERS];  /* world+9E2A: 2..5, below 2 none */
    uint8_t color[PS2_SCN_MAX_PLAYERS]; /* colour + 1; 0 the player's own */
    int scenario_index;
    char version[5];
    ps2_object_task_bank_t *commands;
    genie_unit_t *compact_definitions; /* owned, only after compacting */
    uint8_t people;       /* bit of each player that is a person; 0 only player 1 */
    uint32_t seed;        /* of the random map */
    uint8_t local_player; /* who plays at this screen; 0 is player 1 */
    int player_setup_pending; /* non-identity resources lack live app/trigger setup */
} ps2_campaign_session_t;

/* DC resource lifetime, NOT a world/player/object constructor or game loop.
 * Owns the parsed scenario, unique archive civilizations and full graphic
 * metadata, world terrain-cost/effect tables and entry171 command data.
 * Masters borrow command lists by their original id; command/master graphic
 * references use the owned graphic bank. Sound references remain unbound.
 * Commands are data only, not running actions or an installed task class.
 * Identity-mapped player slots use scenario+1970 (23A450 /
 * setup 2FCF04), NOT player+C58. Gaia binds archive index0; inactive
 * scenario slots remain unbound. Random/out-of-range civs fail explicitly;
 * native game-setup selection/remapping is not supplied here.
 * Borrows decoded LOS tables, which must outlive the session.
 * Requires the installed archive source while loading; successful storage
 * survives later scenario/staging reads and runtime shutdown.
 * NULL on locked/invalid scenario, missing assets or allocation failure;
 * msg is a required nonempty output buffer with the reason. */
ps2_campaign_session_t *ps2_campaign_session_load(ps2_campaign_record_t *rec,
                                                  int index,
                                                  const ps2_los_tables_t *los_tables,
                                                  char *msg, size_t msg_size);
/* Explicit target-world-player -> scenario-player permutation passed to
 * 332450. All nine positions must be unique/in-range and Gaia must remain0.
 * NULL retains the existing identity path. Resources/civilizations follow
 * their source scenario slots. Compact/duplicate maps and application/trigger
 * setup are not supplied by this resource loader. Non-identity sessions are
 * marked player_setup_pending and cannot be launched as a live world yet. */
ps2_campaign_session_t *ps2_campaign_session_load_mapped(
    ps2_campaign_record_t *rec, int index, const ps2_los_tables_t *los_tables,
    const int32_t player_slot[PS2_SCN_MAX_PLAYERS], char *msg, size_t msg_size);
/* DC memory: drops the archive bytes of every civilization and keeps one copy
 * of each distinct unit definition that its masters still name. The complete
 * unit_definitions/player_unit_definitions tables become NULL. 0 = success;
 * -1 = no memory, session unchanged. */
int ps2_campaign_session_compact_definitions(ps2_campaign_session_t *session);
void ps2_campaign_session_release(ps2_campaign_session_t *session);

#endif
