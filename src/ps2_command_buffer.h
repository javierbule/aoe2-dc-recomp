#ifndef AOE2DC_PS2_COMMAND_BUFFER_H
#define AOE2DC_PS2_COMMAND_BUFFER_H

#include <stddef.h>
#include <stdint.h>

enum {
    PS2_COMMAND_CAPACITY = 500, PS2_COMMAND_ARENA_SIZE = 60000,
    PS2_COMMAND_SLOT_COUNT = 10
};

typedef struct {
    uint8_t data[PS2_COMMAND_ARENA_SIZE];
    uint32_t cursor; /* native shared 4E31F8; data at584380 */
} ps2_command_arena_t;

typedef struct {
    uint32_t key;                /* +14: origin*1000 + low8 sequence */
    int32_t size, context_owner; /* +18/+1C */
    int32_t processed, turn;     /* +20/+24 */
    int32_t origin;              /* +28 */
    uint8_t sequence;            /* +2C */
    const uint8_t *data;         /* +30, borrowed shared arena */
} ps2_command_record_t;

/* Native semantic sidecar, not a PS2 memory image. Record500 is the
 * constructor/destructor sentinel; normal scans stop at499. */
typedef struct {
    uint32_t last_slot, max_slot, capacity;
    int32_t sequence_turn;
    uint8_t sequence;
    ps2_command_record_t records[PS2_COMMAND_CAPACITY + 1];
    uint32_t write_slot, history_cursor;
    int32_t history[8][4], peak, peak_player, peak_turn;
    ps2_command_arena_t *arena;
} ps2_command_buffer_t;

/* 197FF0/198160/198240: fresh storage, capacity500, sequence1, zero
 * histories. Resets the shared arena cursor, NOT its bytes. No allocation.
 * 198190 clears all records but preserves the header and shared arena.
 * Both return1/-1; the caller owns both objects and their lifetime. */
int ps2_func_197FF0(ps2_command_buffer_t *self, ps2_command_arena_t *arena);
int ps2_func_198190(ps2_command_buffer_t *self);

/* 1983D0: copies bytes, aligned arena wrap, cyclic record replacement and
 * contributor history. Turn/origin/sequence are actual comms values, not
 * simulated milliseconds. 1/-1. Returned data views remain borrowed and
 * can be overwritten by later submissions or another buffer's arena use. */
int ps2_func_1983D0(ps2_command_buffer_t *self, int32_t turn,
                    const uint8_t *data, int32_t size, int32_t origin,
                    uint32_t sequence, int32_t context_owner,
                    int32_t contributor);
int ps2_func_1985F0(ps2_command_buffer_t *self, size_t slot);

/* 198620 scans slots in index order. 1986A0 chooses the smallest nonzero
 * unsigned key for exactly this turn, with first-slot tie breaking.
 * Both mark the selected record processed. 1=found,0=none,-1=diagnosed
 * error. No result leaves size unchanged; 1986A0 also leaves it unchanged
 * when its incoming value is0, as the native routine does. */
int ps2_func_198620(ps2_command_buffer_t *self, const uint8_t **data,
                    int32_t *size);
int ps2_func_1986A0(ps2_command_buffer_t *self, int32_t turn,
                    const uint8_t **data, int32_t *size);
/* Native per-current-turn byte counter. LBU returns0..254; 0xFF returns0
 * without changing the stored0xFF, so the subsequent byte wrap also yields0.
 * -1 is a diagnosed error. */
int ps2_func_198790(ps2_command_buffer_t *self, int32_t turn);

/* Native acknowledgment filters, not removal/free. 198270 counts matching
 * slots, including empty records;0/0 matches every slot. 198330 marks only
 * unprocessed records from this origin. Count/1 respectively, or-1. */
int ps2_func_198270(ps2_command_buffer_t *self, uint32_t first, uint32_t last);
int ps2_func_198330(ps2_command_buffer_t *self, int32_t origin);

typedef struct {
    ps2_command_buffer_t *buffer; /* +15EC */
    ps2_command_buffer_t *secondary_buffer; /* +15F0, optional */
    int32_t current_turn;        /* +10C8 */
    int32_t origin;              /* +10E0, local comms peer index */
    int32_t network_mode;        /* +10E4 */
    uint8_t delivery_delay;      /* +1E6C */
    int32_t state;               /* +1E34 */
    uint16_t slot_count;         /* +12DC */
    int32_t slot_states[PS2_COMMAND_SLOT_COUNT]; /* +1FB0 */
    int32_t slot_peers[PS2_COMMAND_SLOT_COUNT];  /* +1E40 */
    int32_t slot_ready[PS2_COMMAND_SLOT_COUNT];  /* +1E70 */
    int32_t host;                /* +1C */
    uint8_t slot_update_pending; /* +1E2C */
    int network_session_active; /* shared4E31B4, explicit network guard */
    int32_t sync_pending;        /* +152C */
    int sync_resource_active;    /* +164C, unported1A9BF0 resource guard */
    uint32_t poll_timestamp;     /* world+18, supplied by the actual caller */
    uint32_t last_poll_timestamp;/* +1610 */
    void (*publish)(void *userdata, uint32_t category, uint32_t subtype,
                    int32_t parameter); /* 18BFB0 -> 2265E0 */
    void *publish_userdata;
} ps2_command_comms_t;

/* Initializes the supported 18A010 field view, not the entire application:
 * state3, turn4, delay2, origin0, offline, empty slots. The actual
 * configuration supplies slot count (native low byte), and the caller supplies
 * shared network-session presence; neither routing nor that global is invented.
 * Buffer storage and publisher remain caller-owned. */
int ps2_command_comms_init(ps2_command_comms_t *self,
                           ps2_command_buffer_t *buffer,
                           uint32_t configured_slots,
                           int network_session_active,
                           void (*publish)(void *, uint32_t, uint32_t, int32_t),
                           void *userdata);
/* Explicit comms field view; no invented turn/clock/routing defaults.
 * 18A810's MIPS moves its fourth argument to contributor and passes0 as
 * the route/context word. 18A840's offline branch advances sequence using
 * current_turn, not the delayed delivery turn. Network submission is not
 * ported and returns a diagnosed-1 rather than using the offline queue. */
int ps2_func_18A810(ps2_command_comms_t *self, const uint8_t *data, int32_t size,
                    int32_t contributor);
int ps2_func_18A840(ps2_command_comms_t *self, const uint8_t *data, int32_t size,
                    int32_t context_owner, int32_t contributor);
/* 18A780 uses slot order when state3 OR offline, exact-turn order otherwise.
 * It records the supplied world timestamp even when no packet is found.
 * Its native size temporary starts at1, irrespective of the caller's
 * incoming size. 1/0/-1; this adapter writes size only when found. */
int ps2_func_18A780(ps2_command_comms_t *self, const uint8_t **data, int32_t *size);
/* 18A9C0 returns0 when offline and paused (state4), -1 otherwise.
 * The network branch requires the unported peer protocol and fails
 * explicitly; it must not advance the offline current turn. */
int ps2_func_18A9C0(ps2_command_comms_t *self);
/* 190B90/190BB0 publish category400 with native resume/pause subtypes
 * 17A3/17A2 and the caller-supplied origin. A publisher is required. */
int ps2_func_190B90(ps2_command_comms_t *self, int32_t origin);
int ps2_func_190BB0(ps2_command_comms_t *self, int32_t origin);
/* 190CB0/190D30 route offline pause/resume through those publishers
 * using comms+10E0. Their network branch is not implemented. */
int ps2_func_190CB0(ps2_command_comms_t *self);
int ps2_func_190D30(ps2_command_comms_t *self);
/* Offline 190EF0 includes 1920C0's peer/readiness updates, 17AC/17AE
 * notifications and the host/state3 dirty flag. Slots0 or above the configured
 * limit are native no-ops. Network sessions/peer lookups fail explicitly. */
int ps2_func_190EF0(ps2_command_comms_t *self, uint32_t slot, int32_t state);
/* 37D040 is called from the setup dialog's app1880D0 path. Its188070 input
 * controls whether orders are reset to1..8 or preserved. It configures
 * human1, AI2..8, unused9 through 190EF0; not a campaign/constructor default. */
int ps2_func_37D040(ps2_command_comms_t *self, uint8_t scenario_file_mode,
                    uint8_t orders[8]);
/* 189B40/189BC0 acknowledge both existing buffers with198270(0,0),
 * set turn0 and clear sync_pending, without reconstructing storage/sequence.
 * An active sync resource needing1A9BF0 release fails before mutation. */
int ps2_func_189B40(ps2_command_comms_t *self);

typedef struct {
    int32_t source_players[9]; /* application+11C4, scenario indices */
    uint8_t orders[9];         /* +11E8 */
    uint8_t enabled[9];        /* +9A8, 1883D0 setup flags */
    uint8_t player_count;      /* +99B, not comms+12DC */
} ps2_command_player_setup_t;

/* Slot section of the tutorial's255BF0, not its header load/options/UI.
 * Uses scenario19B0 active flags and1930 human flags, scans indices0..8,
 * packs active slots and swaps the first human (flag exactly1) to slot0.
 * Remaining setup entries are preserved. 1=prepared,0=no active player,
 * -1=diagnosed error; unsupported comms fails before setup mutation. */
int ps2_command_prepare_tutorial_slots(ps2_command_comms_t *self,
                                       ps2_command_player_setup_t *setup,
                                       const int32_t active[9],
                                       const int32_t human[9]);

enum { PS2_COMMAND_CONSTRUCTION_CAPACITY = 200 };

typedef struct {
    int initialized, entered; /* shared 4E320C/4E3208 */
} ps2_command_flush_guard_t;

typedef struct {
    ps2_command_comms_t *comms; /* +25AC */
    uint8_t *previous;         /* +4, owned */
    int32_t previous_size;     /* +8 */
    uint32_t previous_time;    /* +C */
    uint8_t pending[PS2_COMMAND_CONSTRUCTION_CAPACITY][40]; /* +668 */
    size_t pending_count;      /* +25A8 */
    ps2_command_flush_guard_t *guard;
    uint32_t (*clock)(void *userdata); /* actual 2261C0 clock */
    void *clock_userdata;
} ps2_command_manager_t;

typedef struct {
    float coordinates[4];
    int32_t object_id, master_id, target;
    uint8_t player, flags, option, mode, tail0, tail1;
} ps2_command_construction_t;

/* Fresh caller-owned storage and explicit shared guard/clock/comms.
 * Initialization preserves pending bytes; 19EF50 leaves native padding
 * untouched. Release frees the last owned packet, not storage/comms/arena. */
int ps2_command_manager_init(ps2_command_manager_t *self,
                             ps2_command_comms_t *comms,
                             ps2_command_flush_guard_t *guard,
                             uint32_t (*clock)(void *), void *userdata);
void ps2_command_manager_release(ps2_command_manager_t *self);
int ps2_func_19EF50(ps2_command_manager_t *self,
                    const ps2_command_construction_t *construction);
int ps2_func_19EFF0(ps2_command_manager_t *self);
/* 19E680 consumes the incoming malloc-owned packet on1=queued OR0=duplicate,
 * frees the prior owned packet and refreshes its actual clock in both cases.
 * A diagnosed-1 leaves the incoming packet with the caller. Construction
 * groups already submitted before a failure remain committed; the remainder
 * is retained for retry. Signal73 is NEVER duplicate-filtered. */
int ps2_func_19E680(ps2_command_manager_t *self, uint8_t *data, int32_t size,
                    int32_t contributor);

#endif
