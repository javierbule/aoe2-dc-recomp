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

/* DC glue, not PS2 code: selects a scenario with func_342AB0 (not forced),
 * runs the func_003322F0 gate and reads the scenario through world vt+0x50.
 * The parsed world is released here; engine object construction and gameplay
 * integration are pending. Live registries can be advanced with
 * ps2_object_update_registry_tick once their original update services exist. */
int ps2_campaign_try_scenario(ps2_campaign_record_t *rec, int index,
                              char *msg, size_t msg_size);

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
    int scenario_index;
    char version[5];
    ps2_object_task_bank_t *commands;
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
void ps2_campaign_session_release(ps2_campaign_session_t *session);

#endif
