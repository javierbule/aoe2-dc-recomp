#ifndef AOE2DC_PS2_TECHNOLOGY_H
#define AOE2DC_PS2_TECHNOLOGY_H

#include <stddef.h>
#include <stdint.h>
#include "ps2_event.h"

/* Original mutable stride16 records, not a technology class or vtable. */
typedef struct {
    float progress;                    /* +00 */
    int16_t status, cost_delta[3];      /* +04/+06/+08/+0A */
    int16_t time_delta;
    uint16_t reserved;
} ps2_technology_state_t;

enum { PS2_TECHNOLOGY_STATE_CAPACITY = 0x1AC0 / 16 };

/* Complete original stride64 backing record. Unknown words remain borrowed
 * opaque data; accessors decode the PS2 little-endian fields they consume. */
typedef struct { uint8_t bytes[64]; } ps2_technology_definition_t;
typedef struct ps2_technology_player_view ps2_technology_player_view_t;
typedef struct ps2_technology_view ps2_technology_view_t;
/* Complete original stride12 command data. The byte at+01 is preserved. */
typedef struct {
    uint8_t opcode, reserved;
    int16_t unit, unit_class;
    uint16_t attribute;               /* dispatcher consumes low8 */
    float value;
} ps2_technology_command_t;
typedef struct {
    int16_t count;
    const ps2_technology_command_t *commands;
} ps2_technology_effect_record_t;

/* Original PS2 entries 165 and 166, respectively. Returns 1 for an exact
 * parse, -1 for malformed data or insufficient caller-owned storage. The
 * effect records borrow slices of the caller's command storage. */
int ps2_technology_parse_definitions(const uint8_t *data, size_t size,
                     ps2_technology_definition_t *records, size_t capacity,
                     int16_t *count);
int ps2_technology_parse_effects(const uint8_t *data, size_t size,
                     ps2_technology_effect_record_t *records, size_t capacity,
                     ps2_technology_command_t *commands, size_t command_capacity,
                     int32_t *count);

/* Borrowed fields of each original stride44 effect record, NOT a class.
 * Both fields are live and reloaded between commands. */
typedef struct {
    const int16_t *count;              /* effect record+24 */
    const ps2_technology_command_t *const *commands; /* record+28 */
    size_t capacity;
} ps2_technology_program_view_t;
typedef struct {
    const ps2_technology_program_view_t *programs; /* manager+00 */
    const int32_t *count;              /* manager+04 */
    size_t capacity;
    /* DC: tells saved games which effects were applied; may be NULL. */
    void (*applied)(void *context, int16_t id,
                    const struct ps2_technology_player_view *player);
    void *context;
} ps2_technology_effect_view_t;
typedef struct {
    uint8_t *enabled;                  /* actual master+42 */
    const uint8_t *locked;             /* actual master+43 */
} ps2_technology_master_view_t;
/* Borrowed scalar destinations, NOT a master class, vtable or default
 * derived-master implementation. Each original method below implements
 * its complete inheritance path; only fields actually accessed are required.
 * Bind fields to live native storage. Unrecognized low8 attributes are
 * skipped by the original base methods. */
typedef struct {
    uint8_t *f01;
    float *f1C, *f20, *f24;
    int16_t *f3E, *f54;
    float *f60, *fA4, *fB0, *fD0, *fD4;
} ps2_technology_master_attributes_t;
int ps2_func_1C6D60(const ps2_technology_master_attributes_t *, uint32_t, float);
int ps2_func_1C6E40(const ps2_technology_master_attributes_t *, uint32_t, float);
int ps2_func_1C6F60(const ps2_technology_master_attributes_t *, uint32_t, float);
int ps2_func_1C2F10(const ps2_technology_master_attributes_t *, uint32_t, float);
int ps2_func_1C2F50(const ps2_technology_master_attributes_t *, uint32_t, float);
int ps2_func_1C2F90(const ps2_technology_master_attributes_t *, uint32_t, float);
int ps2_func_1C58B0(const ps2_technology_master_attributes_t *, uint32_t, float);
int ps2_func_1C58F0(const ps2_technology_master_attributes_t *, uint32_t, float);
int ps2_func_1C5930(const ps2_technology_master_attributes_t *, uint32_t, float);
int ps2_func_1C27C0(const ps2_technology_master_attributes_t *, uint32_t, float);
int ps2_func_1C2810(const ps2_technology_master_attributes_t *, uint32_t, float);
int ps2_func_1C2870(const ps2_technology_master_attributes_t *, uint32_t, float);
struct ps2_object;
struct ps2_object_master;
struct ps2_object_damage_graphic;
/* Original BASE-only1C5B50 initializer. The caller supplies independent
 * damage storage for36C8D0; it owns that storage and its lifetime.
 * Preserves destination class capabilities and padding, resets +0A/+0C
 * to the source ID and leaves all derived fields/source entries untouched.
 * Invalid bindings fail before mutation. Does not install a clone class. */
int ps2_func_1C5B50(struct ps2_object_master *, const struct ps2_object_master *,
                   struct ps2_object_damage_graphic *, size_t);
/* Complete BASE-only1C6C20, not a derived-master clone. Shares+7C storage;
 * its original native owner must outlive both masters. Copies all base
 * fields including original padding, preserves destination identity, and
 * mutates source+41/+0C. Fields beyond base0xA4 remain untouched.
 * Original body is void; native status is1/-1 (complete/binding error). */
int ps2_func_1C6C20(struct ps2_object_master *, struct ps2_object_master *);
/* Complete derived DATA copies: type20/25 original size0xA8, type30 size0xC8.
 * 1C49E0 is the actual type25 vt+1C tail entry. 1C5850 leaves destination
 * paddingB7/fBC/fC0/fC4 unchanged, exactly as the original body does.
 * The base copy's borrowed storage lifetime and status contract apply.
 * No complete method tables, constructors or class installation implied. */
int ps2_func_1C2ED0(struct ps2_object_master *, struct ps2_object_master *);
int ps2_func_1C49E0(struct ps2_object_master *, struct ps2_object_master *);
int ps2_func_1C5850(struct ps2_object_master *, struct ps2_object_master *);
/* Complete family40 data copy, original extent0xE4. Tasks/sounds are borrowed;
 * paddingCF and inherited non-copied type30 fields remain destination data.
 * Does not execute commands, install a class, or copy any family50+ payload. */
int ps2_func_1C2740(struct ps2_object_master *, struct ps2_object_master *);
/* Original attack entries are data, stride4. This registry borrows only
 * fields absent from the existing native master view.
 * Identity must be that object's actual native master, never a class copy. */
typedef struct ps2_technology_attack { int16_t kind, amount; } ps2_technology_attack_t;
typedef struct {
    struct ps2_object_damage_graphic *damage;
    size_t damage_capacity;
    ps2_technology_attack_t *attacks, *armor;
    size_t attack_capacity, armor_capacity;
} ps2_technology_master_clone_storage_t;
int ps2_func_1C57C0(struct ps2_object_master *, float);
int ps2_func_1C5700(struct ps2_object_master *, int32_t *);
int ps2_func_1C2C60(struct ps2_object_master *, const struct ps2_object_master *,
                   const ps2_technology_master_clone_storage_t *);
int ps2_func_1C47A0(struct ps2_object_master *, const struct ps2_object_master *,
                   const ps2_technology_master_clone_storage_t *);
int ps2_func_1C52B0(struct ps2_object_master *, const struct ps2_object_master *,
                   const ps2_technology_master_clone_storage_t *);
int ps2_func_1C2220(struct ps2_object_master *, const struct ps2_object_master *,
                   const ps2_technology_master_clone_storage_t *);
int ps2_func_1C3220(struct ps2_object_master *, const struct ps2_object_master *,
                   const ps2_technology_master_clone_storage_t *);
int ps2_func_1C4B80(struct ps2_object_master *, const struct ps2_object_master *,
                   const ps2_technology_master_clone_storage_t *);
int ps2_func_2D6F60(struct ps2_object_master *, const struct ps2_object_master *,
                   const ps2_technology_master_clone_storage_t *);
int ps2_func_2D53B0(struct ps2_object_master *, const struct ps2_object_master *,
                   const ps2_technology_master_clone_storage_t *);
int ps2_func_1C39F0(struct ps2_object_master *, struct ps2_object_master *);
int ps2_func_1C4E50(struct ps2_object_master *, struct ps2_object_master *);
int ps2_func_2D75E0(struct ps2_object_master *, struct ps2_object_master *);
int ps2_func_2D5950(struct ps2_object_master *, struct ps2_object_master *);
/* Live combat-master fields layered on the complete scalar methods above.
 * The two pointer fields and counts remain borrowed; no allocation or
 * fabricated master/vtable is introduced. Capacity bounds native storage. */
typedef struct {
    const ps2_technology_master_attributes_t *base;
    float *fF8, *fFC, *f100, *f118;
    int16_t *fF6, *f104, *f106;
    uint8_t *fE8, *f12C;
    ps2_technology_attack_t *const *armor, *const *attacks; /* +EC/+F0 */
    const int16_t *armor_count, *attack_count; /* +EA/+F4 */
    size_t armor_capacity, attack_capacity;
} ps2_technology_combat_attributes_t;
int ps2_func_1C3B70(const ps2_technology_combat_attributes_t *, uint32_t, float);
int ps2_func_1C3CB0(const ps2_technology_combat_attributes_t *, uint32_t, float);
int ps2_func_1C3F00(const ps2_technology_combat_attributes_t *, uint32_t, float);
int ps2_func_1C4EF0(const ps2_technology_combat_attributes_t *, uint32_t, float);
int ps2_func_1C4F60(const ps2_technology_combat_attributes_t *, uint32_t, float);
int ps2_func_1C4FD0(const ps2_technology_combat_attributes_t *, uint32_t, float);
typedef struct {
    const int16_t *id;
    int16_t *amount;
    const uint8_t *mode;
} ps2_technology_cost_fields_t;
typedef struct {
    const ps2_technology_combat_attributes_t *base;
    ps2_technology_cost_fields_t costs[3]; /* original inline stride6 records */
    int16_t *f13E, *f170;
    float *f148;
    uint8_t *f145;
} ps2_technology_tribe_master_attributes_t;
int ps2_func_2D76C0(const ps2_technology_tribe_master_attributes_t *, uint32_t, float);
int ps2_func_2D7860(const ps2_technology_tribe_master_attributes_t *, uint32_t, float);
int ps2_func_2D7A20(const ps2_technology_tribe_master_attributes_t *, uint32_t, float);
int ps2_func_2D5A60(const ps2_technology_tribe_master_attributes_t *, uint32_t, float);
int ps2_func_2D5AB0(const ps2_technology_tribe_master_attributes_t *, uint32_t, float);
int ps2_func_2D5B10(const ps2_technology_tribe_master_attributes_t *, uint32_t, float);
typedef struct {
    const struct ps2_object_master *identity;
    const float *fF8, *f100;
    const int32_t *f158;
    const int16_t *fF4;
    const ps2_technology_attack_t *const *fF0;
    size_t attack_capacity;
} ps2_technology_cargo_master_t;
typedef struct {
    const ps2_technology_cargo_master_t *masters;
    size_t count;
    struct ps2_object_master_table *native_table;
    int foreign; /* masters may lack those of an ally's units inside */
} ps2_technology_cargo_view_t;
/* Complete attached-unit accounting prerequisites of all four TRIBE
 * attribute/upgrade wrappers. 2786F0's float return is separate from
 * diagnosed native binding errors. No callback replaces an original body. */
int ps2_func_2786F0(const ps2_technology_cargo_view_t *,
                   const struct ps2_object *, float *);
int ps2_func_278870(const ps2_technology_cargo_view_t *,
                   const struct ps2_object *, float *, float);
int ps2_func_278900(const ps2_technology_cargo_view_t *,
                   const struct ps2_object *, float *, float);
int ps2_func_278EE0(const ps2_technology_cargo_view_t *, struct ps2_object *);
int ps2_func_278FA0(const ps2_technology_cargo_view_t *, struct ps2_object *);
struct ps2_object_player;
struct ps2_object_master_table;
struct ps2_action_queue_view;
typedef struct {
    struct ps2_object_master_table *masters;
    const struct ps2_action_queue_view *queue;
    ps2_technology_cargo_master_t *cargo_records;
    const ps2_technology_attack_t **cargo_attacks;
    size_t cargo_capacity;
} ps2_technology_player_upgrade_view_t;
int ps2_func_2056E0(struct ps2_object_player *, int16_t, int16_t,
                   const ps2_technology_player_upgrade_view_t *);
int ps2_func_2E4140(struct ps2_object_player *, int16_t, int16_t,
                   const ps2_technology_player_upgrade_view_t *);
/* Explicit associations to existing native identities. set_entry identifies
 * the original complete method FAMILY, not a copied/installed vtable.
 * Supported master families: 1C6D60/1C2F10/1C58B0/1C27C0/1C3B70/1C4EF0/
 * 2D76C0/2D5A60.
 * Supported object families: 267750/273810/26E1E0. The module calls only
 * their real ports; unknown families are diagnosed, never downgraded.
 * All borrowed storage and original native identities must remain live. */
typedef struct {
    const struct ps2_object_master *identity;
    uint32_t set_entry;
    const ps2_technology_master_attributes_t *scalar;
    const ps2_technology_combat_attributes_t *combat;
    const ps2_technology_tribe_master_attributes_t *tribe;
} ps2_technology_attribute_master_t;
typedef struct {
    const void *vtable_identity;        /* actual native object's full vtable */
    uint32_t set_entry;
} ps2_technology_attribute_object_t;
typedef struct {
    struct ps2_object_player *player;
    const ps2_technology_attribute_master_t *masters;
    size_t master_binding_count, master_capacity; /* live player+70 backing */
    const ps2_technology_attribute_object_t *objects;
    size_t object_binding_count;
    const ps2_technology_cargo_view_t *cargo;
    struct ps2_object_master_table *native_table;
} ps2_technology_attribute_view_t;
int ps2_func_267750(struct ps2_object *, uint32_t, float);
int ps2_func_2678A0(struct ps2_object *, uint32_t, float);
int ps2_func_2679A0(struct ps2_object *, uint32_t, float);
int ps2_func_273810(struct ps2_object *, uint32_t, float);
int ps2_func_273840(struct ps2_object *, uint32_t, float);
int ps2_func_273870(struct ps2_object *, uint32_t, float);
int ps2_func_26E1E0(struct ps2_object *, uint32_t, float);
int ps2_func_204EA0(const ps2_technology_attribute_view_t *,
                   int16_t, int16_t, uint32_t, float);
int ps2_func_205160(const ps2_technology_attribute_view_t *,
                   int16_t, int16_t, uint32_t, float);
int ps2_func_205420(const ps2_technology_attribute_view_t *,
                   int16_t, int16_t, uint32_t, float);
int ps2_func_2E3DE0(const ps2_technology_attribute_view_t *,
                   int16_t, int16_t, uint32_t, float);
int ps2_func_2E3F00(const ps2_technology_attribute_view_t *,
                   int16_t, int16_t, uint32_t, float);
int ps2_func_2E4020(const ps2_technology_attribute_view_t *,
                   int16_t, int16_t, uint32_t, float);
/* Attribute callbacks use the actual selectors, wrappers and methods;
 * native per-player upgrades and clones have separate live bindings. */
typedef struct {
    int (*upgrade)(void *, int16_t, int16_t);
} ps2_technology_opcode_services_t;
typedef struct {
    const int16_t *count;              /* world+50 */
    ps2_technology_player_view_t *const *players; /* world+54 */
    size_t capacity;
} ps2_technology_world_view_t;

struct ps2_technology_player_view {
    void *self;                        /* actual owning player, never owned */
    const int32_t *id, *cheat_resources; /* player+BA0/+00 */
    const uint8_t *state, *civilization; /* player+BA6/+C59 */
    float *resources;                  /* player+BAC */
    size_t resource_capacity;
    const ps2_technology_world_view_t *world; /* player+B98 */
    /* Actual player vt+24 and vt+7C. Callback status is 1/-1; the
     * relationship result is separate, because original results can be 0. */
    int (*is_ally)(void *, int32_t, int *);
    int (*add_resource)(void *, int16_t, float, uint32_t);
    /* Borrowed boundary to complete 27B700 on actual player+2178.
     * Bind the real event implementation; no event class is fabricated. */
    const ps2_event_view_t *events;
    ps2_technology_view_t *technology; /* actual player+1B34 */
    const ps2_technology_master_view_t *masters; /* actual player+70 */
    size_t master_capacity;
    int (*set_resource)(void *, int16_t, float); /* actual player vt+78 */
    const ps2_technology_opcode_services_t *opcodes;
    const ps2_technology_attribute_view_t *attributes;
    struct ps2_object_master_table *native_table;
};

typedef struct {
    const uint8_t *f11FD, *f1209, *f120A, *f9A6;
} ps2_technology_app_view_t;
typedef struct {
    const ps2_technology_definition_t *records; /* original inline records */
    size_t capacity;
    const int16_t *count;              /* definition table+6B00 */
    /* Actual (table+6B04)->world+60, consumed directly by complete
     * 1AED60 -> 1AEAE0. There is NO general apply-effect callback. */
    const ps2_technology_effect_view_t *effects;
} ps2_technology_table_view_t;
struct ps2_technology_view {
    ps2_technology_state_t *states;
    size_t capacity;
    const int16_t *count;              /* technology+1AC0 */
    const ps2_technology_table_view_t *table; /* technology+1AC4 */
    ps2_technology_player_view_t *player; /* technology+1AC8 */
    /* Live global binding: callers update it when gp-7640 changes. */
    const ps2_technology_app_view_t *const *app;
};

/* 2D3310 binds caller-owned fields, copies the table count into a distinct
 * count cell and clears all 428 inline records when count > 0.
 * Nonzero initialize calls 2D42A0 after those mutations; no rollback.
 * The count cell and state backing must outlive the view. */
int ps2_func_2D3310(ps2_technology_view_t *, int16_t *,
                    const ps2_technology_table_view_t *,
                    ps2_technology_player_view_t *, int32_t initialize);
/* 2D3150 saved-state constructor. Version is the original saved-game
 * version, not the scenario version. Trailing blocks remain unconsumed.
 * Malformed bytes/constructor bindings fail before mutation. After parsing, consumed
 * is written even if optional completed-effect reapplication then fails;
 * those original engine mutations are not rolled back. Count0 preserves
 * state backing and skips reapplication/recalculation entirely. */
int ps2_func_2D3150(ps2_technology_view_t *, int16_t *,
                    const ps2_technology_table_view_t *,
                    ps2_technology_player_view_t *,
                    const uint8_t *, size_t, float version,
                    int32_t reapply_completed, size_t *consumed);
/* 2D4540 always writes the current 14-byte record layout, without reserved
 * padding or a version header. The enclosing save must supply its version.
 * Caller owns the output; insufficient space/bindings leave it unchanged. */
int ps2_func_2D4540(const ps2_technology_view_t *, uint8_t *, size_t,
                    size_t *written);
/* Original signed status (-1 for IDs outside count), separate from binding
 * errors: return1 with status written, or diagnosed -1 without writing it. */
int ps2_func_2D33E0(const ps2_technology_view_t *, int16_t, int16_t *status);
/* Original percentage query: researching uses time + time_delta,
 * completed returns100, other states/IDs return0. No percentage clamp.
 * Return1 with the native signed low16 result, or diagnosed -1 without writing. */
int ps2_func_2D4630(const ps2_technology_view_t *, int16_t, int16_t *);

/* Complete original bodies. Original boolean results are retained; -1 is
 * a diagnosed invalid native binding, possibly after original mutations.
 * No allocation, ownership transfer, installed vtable, rollback or default
 * effect/resource/event service is supplied by this module.
 * 2D34A0 is NOT a complete live technology engine: native research states
 * are constructed, but their effects and timed actions remain unbound.
 * Object vision/resource virtual calls require their actual native
 * services (268A60/268C30 or 26D960/26DA20; resource add2E2A00).
 * Attribute opcodes0/4/5 call the actual TRIBE/base selectors. Missing
 * services fail AFTER preceding original mutations; no rollback occurs.
 * Bind add_resource to the owning player's real vt+7C (TRIBE:2E2A00).
 * Events call the complete shared ps2_event module directly. */
int ps2_func_2D3430(ps2_technology_view_t *, int16_t);
int ps2_func_2D34A0(ps2_technology_view_t *, int16_t);
/* 2D47E0 grants prerequisites in source order, recursing only through
 * states0..2, then calls 2D34A0 for the requested research.
 * Return1 after traversal/no-op, -1 for bad bindings/cycles/services.
 * Original preceding grants/effects are not rolled back on failure. */
int ps2_func_2D47E0(ps2_technology_view_t *, int16_t);
/* 2D48B0 grants the requested research and traverses its direct dependents
 * in source order through 2D47E0, excluding research408. Not a fixed point.
 * Return1 for a valid request, 0 for an invalid ID, diagnosed -1 on failure.
 * Preceding native grants/effects are retained on failure. */
int ps2_func_2D48B0(ps2_technology_view_t *, int16_t);
/* Work returns 1 while in progress, 0 when completed or not researching. */
int ps2_func_2D3790(ps2_technology_view_t *, int16_t, float);
/* 1 if admitted, 0 if refused, -1 for invalid bindings. charge == 0
 * checks without starting. building < 0 bypasses the location filter. */
int ps2_func_2D3EA0(ps2_technology_view_t *, int16_t, int32_t charge,
                    int16_t *failure, int16_t building);
/* Cancellation returns 1 on completion/no-op, -1 on invalid binding. */
int ps2_func_2D4110(ps2_technology_view_t *, int16_t, int32_t);
int ps2_func_2D42A0(ps2_technology_view_t *);
/* Original civilization-effect commands: e adjusts a paid resource cost,
 * g adjusts research time, f disables a research ID. Other opcodes are
 * skipped. These do not recalculate technology availability. */
int ps2_func_2D3D80(ps2_technology_view_t *, int16_t, int16_t, int16_t, uint8_t);
int ps2_func_2D3E30(ps2_technology_view_t *, int16_t, int16_t, uint8_t);
int ps2_func_1AEE80(const ps2_technology_effect_view_t *, int16_t,
                   ps2_technology_player_view_t *);
int ps2_func_2D2E40(const ps2_technology_table_view_t *, int16_t,
                   ps2_technology_player_view_t *);
int ps2_func_2D3880(const ps2_technology_view_t *, int16_t,
                   int16_t *, int16_t *, int16_t *, int16_t *,
                   int16_t *, int16_t *);
/* Original command-cost aggregation into caller-owned food/wood/stone/gold
 * shorts, retaining prior totals and signed16 wrapping. mode0 uses the
 * private type70/80 master costs; nonzero uses native2D3880. Missing research
 * or out-of-range IDs are original no-ops, not a price of zero.
 * Reservation wrappers update player+3C..48, NOT the resource wallet. */
int ps2_func_2E4240(const struct ps2_object_player *, int16_t, int32_t,
                   int16_t *, int16_t *, int16_t *, int16_t *);
int ps2_func_2E44A0(struct ps2_object_player *, int16_t, int32_t);
int ps2_func_2E4580(struct ps2_object_player *, int16_t, int32_t);
/* Original population sum can itself be negative; status is separate. */
int ps2_func_2E6DB0(const ps2_technology_player_view_t *, int32_t *);
/* Complete two-pass TRIBE effect dispatch and base opcode dispatch.
 * Original unknown opcodes (including101/103) are skipped, not errors.
 * 102 disables research in the first pass, before ANY base opcode. */
int ps2_func_1AED60(const ps2_technology_effect_view_t *, int16_t,
                   ps2_technology_player_view_t *);
int ps2_func_1AEAE0(const ps2_technology_effect_view_t *, int16_t,
                   ps2_technology_player_view_t *);
int ps2_func_2D4990(ps2_technology_view_t *, int16_t);
int ps2_func_2D4A30(ps2_technology_view_t *, int16_t);
int ps2_func_2E05F0(ps2_technology_player_view_t *, int16_t, uint32_t);
int ps2_func_1C8490(const ps2_technology_master_view_t *, uint32_t);
int ps2_func_204290(ps2_technology_player_view_t *, int16_t, uint32_t);
struct ps2_object_player;
struct ps2_tribe_resource_view;
/* Complete actual resource-set bodies, using the existing native player.
 * TRIBE setter performs its original shared-LOS/app notification work. */
int ps2_func_204090(struct ps2_object_player *, int16_t, float);
int ps2_func_2E2950(struct ps2_object_player *,
                   const struct ps2_tribe_resource_view *, int16_t, float);
/* Direct real vt+78 adapter, taking actual ps2_object_player_t as self. */
int ps2_technology_tribe_set_resource(void *, int16_t, float);

#endif
