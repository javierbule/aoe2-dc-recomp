#ifndef AOE2DC_GENIE_DATA_H
#define AOE2DC_GENIE_DATA_H

#include <stdint.h>
#include <stdio.h>

#define GENIE_TABLE_OFFSET 0x2923b0u
#define GENIE_ENTRY_COUNT  200u
#define GENIE_SECTOR_SIZE  2048u
#define GENIE_CIV_COUNT    14u
#define GENIE_MAX_TERRAINS 42u
#define GENIE_TERRAIN_TABLE_ENTRY 169u
#define GENIE_TERRAIN_TABLE_COUNT 20u
#define GENIE_TERRAIN_COST_COUNT 32u

typedef struct {
    int32_t f00, f04, f08, f0C;
} genie_terrain_effect_t;

typedef struct {
    uint32_t cost_tokens[GENIE_TERRAIN_TABLE_COUNT];
    uint32_t effect_tokens[GENIE_TERRAIN_TABLE_COUNT];
    float costs[GENIE_TERRAIN_TABLE_COUNT][GENIE_TERRAIN_COST_COUNT];
    genie_terrain_effect_t effects[GENIE_TERRAIN_TABLE_COUNT][GENIE_TERRAIN_COST_COUNT];
} genie_terrain_tables_t;

typedef struct {
    uint32_t size;
    uint32_t start_sector;
    uint32_t sector_count;
} genie_entry_t;

typedef struct {
    char name[24];
    uint16_t resource_count;
    uint16_t unit_count;
    uint16_t present_units;
    int16_t tech_tree_id;
    int16_t team_bonus_id;
    uint8_t icon_set;
    uint32_t byte_size;
} genie_civ_t;

typedef struct {
    char name[16];
    char filename[16];
    int32_t slp_id;
    uint8_t enabled;
} genie_terrain_t;

typedef struct {
    unsigned entry_count;
    uint32_t total_sectors;
    uint32_t shared_bytes;
    uint32_t all_civs_bytes;
    uint32_t match_1v1_bytes;
    uint16_t tech_count;
    uint16_t rms_count;
    uint16_t ai_count;
    unsigned campaign_count;
    unsigned terrain_count;
    genie_terrain_t terrains[GENIE_MAX_TERRAINS];
    genie_civ_t civs[GENIE_CIV_COUNT];
    char sample_rms[4][24];
} genie_summary_t;

#define GENIE_GRAPHICS_ENTRY 163u
#define GENIE_CIV_FIRST_ENTRY 172u
#define GENIE_MAX_UNITS 750u
#define GENIE_MAX_GRAPHICS 5577u
#define GENIE_COMMANDS_ENTRY 171u

/* Complete2CBCF0 command data, including all six serialized reference keys.
 * The padding bytes are original constructor/reader-preserved data. */
typedef struct {
    int16_t kind, id;
    uint8_t f04, padding05;
    int16_t f06, f08, f0A;
    uint8_t f0C, f0D;
    int16_t f0E;
    uint8_t f10, f11, f12, padding13;
    int16_t f14, f16, f18, f1A;
    float f1C, f20, f24;
    uint8_t f28, padding29[3];
    float f2C;
    int16_t f30, f32;
    int16_t graphic_ids[4], sound_ids[2];
} genie_task_data_t;

/* Reads exactly57 bytes after the outer command-kind short. Preserves
 * existing kind and original padding; output/consumed unchanged on error. */
int genie_parse_task_data(const uint8_t *buf, size_t size,
                          genie_task_data_t *out, size_t *consumed);

enum {
    GENIE_UNIT_EYECANDY = 10, GENIE_UNIT_FLAG = 20, GENIE_UNIT_DOPPEL = 25,
    GENIE_UNIT_DEAD = 30, GENIE_UNIT_BIRD = 40, GENIE_UNIT_COMBAT = 50,
    GENIE_UNIT_PROJECTILE = 60, GENIE_UNIT_CREATABLE = 70, GENIE_UNIT_BUILDING = 80
};

typedef struct {
    int16_t type;
    int16_t amount;
} genie_attr_t;

typedef struct {
    int16_t id;
    float amount;
    uint8_t mode;
} genie_storage_t;

typedef struct {
    char name[24];
    uint8_t present;
    uint8_t type;
    uint8_t enabled;
    uint8_t attack_count;
    uint8_t armour_count;
    int16_t id;
    int16_t unit_class;
    int16_t hp;
    int16_t standing_graphic;
    int16_t dying_graphic;
    int16_t walking_graphic;
    int16_t attack_graphic;
    int16_t construction_graphic;
    int16_t icon;
    int16_t projectile;
    int16_t train_time;
    int16_t train_location;
    float los;
    float size_x;
    float size_y;
    float size_z;
    float speed;
    float range;
    float reload;
    genie_attr_t attacks[4];
    genie_attr_t armours[4];
    /* Complete borrowed little-endian type/amount records, independent of
     * the four-entry summaries above. Valid while the source blob is owned. */
    const uint8_t *attack_data, *armour_data;
    uint16_t attack_record_count, armour_record_count;
    genie_attr_t costs[3];
    int16_t base_id;                    /* original master+0x0A */
    uint8_t f77;                       /* original master+0x77 */
    genie_storage_t storage[3];         /* original 1C5E50 storage loop */
    int16_t building_f172, building_f178[4], building_f1A0;
    uint8_t elevation_mode;            /* original master+0x02 */
    uint8_t obstruction_kind, obstruction_category; /* original master+0x82/+0x83 */
    int16_t terrain_effect_id;         /* original master+0x58 */
    int16_t trail_master_id;           /* original type30+ master+0xB4 */
    uint8_t trail_mode;                /* original master+0xB6 */
    float trail_spacing;              /* original master+0xB8 */
    int32_t f15C;                      /* original type70+ master word, graphic index in 279060 */
    int16_t creation_sound_id;          /* serialized reference resolved to master+0x30 */
    uint8_t f160;                     /* original type70+ master byte */
    int32_t f158;                     /* original type70+ master word */
    uint8_t cost_mode[3];             /* original master+0x130 + 6*i */
    uint8_t cost_reserved[3];
    float f148;                      /* original type70+ master float */
    float f14C, f150, f154;
    int32_t f164_id;
    uint8_t f144;
    int16_t building_f170, building_f1A2;
    uint8_t building_f1B0;
    float building_f180[4], building_f190[4];
    uint8_t f40;                      /* original master byte, used by30FF80 */
    float f4C, f50;                    /* original master floats, used by270BA0 */
    uint8_t f03, f90, f91;             /* original visibility/index bytes */
    uint8_t f76, f78;                  /* original ghost color mode/value */
    int16_t building_f174, building_f176;
    uint8_t building_f1B1;
    int16_t building_sound_id;         /* serialized reference resolved to master+0x168 */
    int16_t building_f1A4_id;
    uint8_t building_f1A8, building_f1B2[6];
    float building_f1AC;
    uint8_t f01, f41, f43, f56, f57, f73, f74, f75, f81, f92, f93;
    int16_t f04, f06, f0C, secondary_graphic, f3C, f46, f48, f4A, f54;
    int16_t f2C_id, f34_id, f38_id;
    uint32_t f6C, f84, f88, f8C;
    float f94, f98, f9C;
    uint8_t damage_count;
    /* Complete borrowed serialized stride5 span, valid while input lives.
     * References are signed archive IDs, not loaded graphic pointers. */
    const uint8_t *damage_data;
    int16_t secondary_walking_graphic; /* serialized original+AC lookup key */
    float fB0, fBC, fC0, fC4;         /* complete original type30 extension */
    int16_t fCC, fD8, fDA, fDC_id, fE0_id;
    float fD0, fD4;
    uint8_t fCE;
    uint8_t base_armor;                /* original type50 +0xE8 */
    uint8_t fE9;                       /* original type50 +0xE9 */
    int16_t fF6;                       /* original type50 +0xF6 (defense terrain table) */
    int16_t accuracy;                  /* original type50 +0x106 */
    int16_t attack_type;               /* original type50 +0x108 */
    float blast_radius, min_range;     /* original type50 +0xFC/+0x118 */
    float accuracy_dispersion;        /* original type50 +0x128 */
    uint8_t projectile_smart_mode, projectile_hit_mode, projectile_vanish_mode;
    float projectile_arc;             /* original type60 +0x130 */
    float weapon_offset[3];            /* original type50 +0x10C/+0x110/+0x114 */
    /* HUD base values of the 2E9630 stat rows. */
    int16_t displayed_melee_armour;    /* original type50 +0x11C */
    int16_t displayed_attack;          /* original type50 +0x11E */
    float displayed_range;             /* original type50 +0x120 */
    float displayed_reload;            /* original type50 +0x124 */
    int16_t displayed_pierce_armour;   /* original type70 +0x142 */
    uint8_t max_projectiles;           /* original type70 +0x145 */
} genie_unit_t;

#define GENIE_MAX_DELTAS 4u

/* Sub-sprite drawn with a graphic; graphic_id -1 means "the parent graphic itself". */
typedef struct {
    int16_t graphic_id;
    int16_t offset_x;
    int16_t offset_y;
} genie_delta_t;

typedef struct {
    char name[24];
    int32_t slp_id;
    uint16_t frames;
    uint16_t angles;
    float frame_duration;
    int16_t id;
    uint8_t present;
    uint8_t layer;
    uint8_t mirror;
    uint8_t delta_count;
    genie_delta_t deltas[GENIE_MAX_DELTAS];
    uint16_t serialized_delta_count;
    uint8_t flags;                      /* original graphic+0x3B */
    float speed_multiplier, replay_delay; /* original graphic+0x1C/+0x24 */
    int16_t sound_id;                  /* source of original graphic+0x14 lookup */
    uint8_t angle_sounds;              /* original graphic+0x38 */
} genie_graphic_t;

/* Loads and validates the 200-entry ALL_DATA.BIN sector table embedded in AGE2.ELF. */
int genie_load_table(FILE *elf_file, uint64_t alldata_size, genie_entry_t out[GENIE_ENTRY_COUNT]);

/* Inspects Genie engine tables, civilizations, terrains, RMS, AI, and campaigns. */
int genie_inspect(FILE *elf_file, FILE *alldata_file, genie_summary_t *out);

/* Reads one table entry from ALL_DATA.BIN into a newly allocated buffer. */
int genie_read_blob(FILE *alldata_file, const genie_entry_t *entry, uint8_t **out_buf);

/* Reads the civilization header and presence mask, not the unit records.
 * resources may be NULL to query its count, otherwise capacity must suffice.
 * Outputs are left unchanged on error. consumed points just after the mask. */
int genie_parse_civ_info(const uint8_t *buf, size_t size, genie_civ_t *out,
                         float *resources, size_t capacity, size_t *consumed);

/* Original 32F3E0 payload: both raw token arrays, then costs/effects for
 * each nonzero COST token, regardless of its effect token. Tokens are
 * serialized words, never native pointers. Preserves float bits and
 * signed record words. Outputs remain unchanged on error. */
int genie_parse_terrain_tables(const uint8_t *buf, size_t size,
                                genie_terrain_tables_t *out, size_t *consumed);

/* Parses a civilization table into out[GENIE_MAX_UNITS] indexed by unit id.
 * Complete base/type20/type25/type30/type40 metadata is retained; damage_data is a borrowed
 * archive span and must not outlive buf. It never contains native pointers. */
int genie_parse_civ_units(const uint8_t *buf, size_t size, genie_unit_t *out,
                          unsigned *out_present, size_t *out_consumed);

/* Parses the shared graphics table [163] into out[GENIE_MAX_GRAPHICS]. */
int genie_parse_graphics(const uint8_t *buf, size_t size, genie_graphic_t *out,
                         unsigned *out_present, size_t *out_consumed);

/* Visits each graphic, all serialized 16-byte delta records and, when
 * angle_sounds != 0, angles*12 bytes of sound events (three frame/id pairs
 * per direction). Sound records are NULL when the flag is zero.
 * Both spans are borrowed only for the callback. Unlike deltas[] in the
 * sandbox view, the delta span is not capped at GENIE_MAX_DELTAS. A negative
 * callback result aborts parsing; prior callbacks may already have run. */
typedef int (*genie_graphic_visitor_t)(void *ctx, const genie_graphic_t *graphic,
                                      const uint8_t *deltas, const uint8_t *sounds);
int genie_visit_graphics(const uint8_t *buf, size_t size,
                         genie_graphic_visitor_t visitor, void *ctx,
                         unsigned *out_present, size_t *out_consumed);

#endif
