#include "ps2_live_save.h"
#include "ps2_ai_plan.h"
#include "ps2_ai_script.h"
#include "ps2_ai_site.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ps2_campaign_progress.h"
#include "ps2_ai_units.h"
#include "ps2_live_world.h"
#include "ps2_random.h"
#include "ps2_triggers.h"

/* ------------------------------------------------------------------------
 * Adaptive binary range coder. One set of functions writes, reads and
 * fingerprints, so the three always agree about the layout.
 * ------------------------------------------------------------------------ */

enum { WRITE, READ, HASH };
enum { PROB_BITS = 15, CHANCE_BITS = 12, CHANCE_PARTS = 1 << (PROB_BITS - CHANCE_BITS),
       SAME_SLOTS = 4096, PREV_SLOTS = 48, PREV_WORDS = 176,
       HABITS = 16, HABIT_WORDS = 512,
       IDS = PS2_OBJECT_REGISTRY_CAPACITY, ID_BYTES = IDS / 8 };

typedef struct {
    uint32_t x, y, z;
    int known;
} hint_t;

typedef struct {
    int mode;
    uint8_t *data;
    size_t size, capacity, at;
    uint64_t low;
    uint32_t range, code, pending;
    uint8_t cache;
    /* A quick and a slow chance of each. In parts, because after a long game there is
     * room in all but not for 128 KB in one piece. */
    uint16_t (*chance[CHANCE_PARTS])[2];
    uint8_t *seen;                 /* times each chance was used, up to 30 */
    uint8_t *same;
    uint32_t (*prev)[PREV_WORDS]; /* last record of each kind */
    uint32_t (*habit)[HABIT_WORDS]; /* the same for behaviours */
    uint32_t hash, now;
    int bad, owner;                /* owner of the object at hand */
    hint_t hint;         /* where that object is probably going */
    ps2_live_world_t *w;           /* NULL while only checking a save */
    const ps2_live_save_info_t *info;
    uint8_t *gone, *saved;         /* object id bitmaps */
    ps2_object_t *leaks;           /* see remove_differing */
    int32_t leak_count;
    int arrow;                     /* the object at hand is one in flight */
    ps2_object_t *spare_object;    /* destinations while only checking */
    ps2_action_state_t *spare_action;
    ps2_behavior_state_t *spare_behavior;
    ps2_object_player_t *spare_player;
    ps2_ai_player_t *spare_ai;
    ps2_live_world_t *spare_world;
} codec_t;

struct ps2_live_save_base {
    uint32_t start_random, check;
    int32_t count;
    uint32_t hash[];               /* 0 = there was no object */
};

static char last_error[96] = "";

static int fail(codec_t *c, const char *text) {
    snprintf(last_error, sizeof last_error, "%s", text);
    if(c != NULL && !c->bad) {
        c->bad = 1;
        fprintf(stderr, "ps2 live save: %s\n", text);
    }
    return -1;
}

const char *ps2_live_save_last_error(void) {
    return last_error;
}

static int has(const uint8_t *bits, int32_t i) {
    return bits[i >> 3] >> (i & 7) & 1;
}

static void put_byte(codec_t *c, uint8_t value) {
    if(c->size == c->capacity) {
        uint8_t *grown = realloc(c->data, c->capacity + 8192u);
        if(grown == NULL) {
            (void)fail(c, "no memory for the saved game");
            return;
        }
        c->data = grown;
        c->capacity += 8192u;
    }
    if(!c->bad)
        c->data[c->size++] = value;
}

static void shift_low(codec_t *c) {
    if((uint32_t)c->low < 0xFF000000u || (c->low >> 32) != 0) {
        uint8_t carry = (uint8_t)(c->low >> 32), byte = c->cache;
        do {
            put_byte(c, (uint8_t)(byte + carry));
            byte = 0xFF;
        } while(--c->pending != 0);
        c->cache = (uint8_t)(c->low >> 24);
    }
    ++c->pending;
    c->low = (uint32_t)c->low << 8;
}

static uint8_t next_byte(codec_t *c) {
    /* The coder reads four bytes past the last one it needs. */
    if(c->at >= c->size) {
        if(c->at++ > c->size + 4u)
            (void)fail(c, "the saved game ends too soon");
        return 0;
    }
    return c->data[c->at++];
}

static int bit(codec_t *c, uint32_t context, uint32_t node, int value) {
    uint32_t key = context * 0x9E3779B1u, p, bound;
    uint16_t *chance;
    key ^= key >> 15;
    key = ((key + node) * 0x85EBCA6Bu) >> (32 - PROB_BITS);
    chance = c->chance[key >> CHANCE_BITS][key & ((1u << CHANCE_BITS) - 1u)];
    p = ((uint32_t)chance[0] + chance[1]) >> 2; /* chance of 0, 15 bits */
    p = p < 16u ? 16u : p > 32752u ? 32752u : p;
    bound = (c->range >> 15) * p;
    if(c->mode == WRITE) {
        if(value) {
            c->low += bound;
            c->range -= bound;
        } else
            c->range = bound;
        while(c->range < (1u << 24)) {
            c->range <<= 8;
            shift_low(c);
        }
    } else {
        value = c->code >= bound;
        if(value) {
            c->code -= bound;
            c->range -= bound;
        } else
            c->range = bound;
        while(c->range < (1u << 24)) {
            c->range <<= 8;
            c->code = c->code << 8 | next_byte(c);
        }
    }
    {
        /* The first values seen in a context count for more. */
        static const uint16_t part[] = {32768, 21845, 16384, 13107, 10922, 9362, 8192,
            7281, 6553, 5957, 5461, 5041, 4681, 4369, 4096, 3855, 3640, 3449, 3276, 3120,
            2978, 2849, 2730, 2621, 2520, 2427, 2340, 2259, 2184, 2114, 2048};
        unsigned n = c->seen[key];
        uint32_t quick = n < 14 ? part[n] : 4096u, slow = n < 30 ? part[n] : 1024u;
        if(n < 30)
            c->seen[key] = (uint8_t)(n + 1u);
        if(value) {
            chance[0] -= (uint16_t)(chance[0] * quick >> 16);
            chance[1] -= (uint16_t)(chance[1] * slow >> 16);
        } else {
            chance[0] += (uint16_t)((65535u - chance[0]) * quick >> 16);
            chance[1] += (uint16_t)((65535u - chance[1]) * slow >> 16);
        }
    }
    return value;
}

static uint32_t mix(codec_t *c, uint32_t value) {
    uint32_t h = c->hash ^ (value * 0xCC9E2D51u);
    h = (h << 13 | h >> 19) * 5u + 0xE6546B64u;
    c->hash = h ^ h >> 16;
    return value;
}

static uint32_t tree(codec_t *c, uint32_t context, int bits, uint32_t value) {
    uint32_t node = 1;
    if(c->mode == HASH)
        return mix(c, value);
    while(bits-- > 0)
        node = node << 1 | (uint32_t)bit(c, context, node, (int)(value >> bits & 1u));
    return node;
}

#define TREE(c, context, bits, value) \
    (tree(c, context, bits, value) & (((uint32_t)1 << (bits)) - 1u))

/* Any size of number: its length, three adaptive bits and the rest. */
static uint32_t number(codec_t *c, uint32_t context, uint32_t value) {
    uint32_t length = 0, result = 1, node = 1;
    if(c->mode == HASH)
        return mix(c, value);
    while(length < 32 && value >> length != 0)
        ++length;
    length = TREE(c, context, 6, length);
    if(length == 0)
        return 0;
    if(length > 32) {
        (void)fail(c, "a saved number is not valid");
        return 0;
    }
    for(int i = (int)length - 2; i >= 0; --i) {
        int b = (int)(value >> i & 1u);
        int depth = (int)length - 2 - i;
        b = bit(c, context ^ (depth < 3 ? 0x40000000u : 0x50000000u) ^ length << 22,
                depth < 3 ? node : (uint32_t)i, b);
        node = node << 1 | (uint32_t)b;
        result = result << 1 | (uint32_t)b;
    }
    return result;
}

static uint32_t difference(codec_t *c, uint32_t context, uint32_t value) {
    value = number(c, context, value << 1 ^ (0u - (value >> 31)));
    return value >> 1 ^ (0u - (value & 1u));
}

/* One value of a record: 'i' number, 't' time, 'f' float, 'b' byte. */
static uint32_t field(codec_t *c, uint32_t context, char kind, uint32_t value,
                      uint32_t expected) {
    uint8_t *history;
    int same;
    if(c->mode == HASH)
        return mix(c, value);
    history = &c->same[(context * 0x9E3779B1u) >> 20];
    same = bit(c, context ^ 0x10000000u, *history & 15u, value == expected);
    *history = (uint8_t)(*history << 1 | same);
    if(same)
        return expected;
    if(kind == 'b')
        return TREE(c, context, 8, value);
    if(kind == 't' || kind == 'f')
        if(bit(c, context ^ 0x20000000u, 1, value == 0))
            return 0;
    if(kind == 't')
        return c->now - difference(c, context, c->now - value);
    if(kind == 'f') {
        uint32_t top = TREE(c, context, 9, value >> 23);
        uint32_t a = TREE(c, context ^ 0x60000000u, 7, value >> 16 & 0x7Fu);
        uint32_t b = TREE(c, context ^ 0x70000000u, 8, value >> 8 & 0xFFu);
        return top << 23 | a << 16 | b << 8 |
               TREE(c, context ^ 0x80000000u, 8, value & 0xFFu);
    }
    return expected + difference(c, context, value - expected);
}

/* ------------------------------------------------------------------------
 * Tables of the fields that go into a record.
 * ------------------------------------------------------------------------ */

typedef struct {
    uint32_t offset;
    uint8_t size, count;
    char kind;
    uint8_t passing; /* changes by itself: does not make an object differ */
} member_t;

#define M(type, kind, name) \
    {offsetof(type, name), sizeof(((type *)0)->name), 1, kind, 0}
#define V(type, kind, name) \
    {offsetof(type, name), sizeof(((type *)0)->name[0]), \
     sizeof(((type *)0)->name) / sizeof(((type *)0)->name[0]), kind, 0}
#define P(type, kind, name) \
    {offsetof(type, name), sizeof(((type *)0)->name), 1, kind, 1}
#define COUNT(table) (sizeof(table) / sizeof((table)[0]))

#define O(kind, name) M(ps2_object_t, kind, name)
static const member_t object_members[] = {
    O('f', x), O('f', y), O('f', z), O('f', hitpoints), O('b', heading), P(ps2_object_t, 'b', state),
    O('i', flags), O('f', construction), O('i', carried_resource),
    O('f', carried_amount), O('i', f5C), O('i', f5E), O('i', f124),
    O('f', trail_accumulator), O('i', f90), O('i', f94), O('i', f98), O('t', fC0),
    O('b', fC6), O('b', fC7), O('f', f7C), O('i', f60), O('i', f62), O('i', f64),
    O('b', f34), O('b', f36), O('b', f37), O('b', f3A), O('b', f3B), O('i', f68),
    O('i', f8E), O('f', f70), O('f', f74), O('f', f78), O('f', f80), O('f', f84),
    O('f', f9C.x), O('f', f9C.y), O('b', fC4), O('b', fC5), O('i', fF8),
    O('f', fFC), V(ps2_object_t, 'i', f100), O('i', f10C), O('i', f10E), O('f', f110),
    O('f', f114), O('b', f118), O('b', f119), O('b', f11A), O('i', f11C), O('f', f120),
    O('b', f126), O('b', f127), O('b', f156), O('b', f157), O('b', f158), O('b', f159),
    O('b', f15A), O('b', f15B), O('i', f154), O('i', f168), O('i', f16A), O('i', f16C),
    O('i', f16E), O('i', f178), O('i', f144), O('i', f148), O('i', f164), O('i', f174),
    O('f', f15C), O('f', f160)
};

#define X(kind, name) M(ps2_action_state_t, kind, name)
static const member_t action_members[] = {
    X('b', f0C), X('i', target_id), X('i', secondary_id), X('f', x), X('f', y),
    X('f', z), X('f', f2C), X('b', f3C), X('b', f3D), X('f', f44), X('i', f54),
    X('i', f64), X('f', f6C), X('f', f70), X('i', f74), X('f', attack_x),
    X('f', attack_y), X('f', attack_z), X('i', attack_f80), X('i', attack_f82),
    X('b', attack_f4C), X('b', attack_f84), X('b', attack_f85), X('i', make_f48),
    X('f', make_f58), X('i', make_f5C), X('i', make_f60), X('i', gather_f50),
    X('f', gather_f64), X('f', gather_f68), X('b', gather_f6C), X('b', gather_f6D),
    X('b', gather_f6E), X('b', gather_f6F), X('b', transform_f58), X('i', research_f48),
    X('i', research_f58), X('f', convert_f64), X('f', convert_f68), X('f', convert_f70),
    X('f', convert_f74), X('i', convert_f78), X('b', convert_f7C), X('b', convert_f7D),
    X('b', countdown_f58), X('b', countdown_f59), X('f', k78_f64), X('b', k68_f6C),
    X('b', k6A_f64), X('f', k6F_f64), X('f', k6F_f68), X('i', k6E_f68)
};

#define B(kind, name) M(ps2_behavior_state_t, kind, name)
#define BV(kind, name) V(ps2_behavior_state_t, kind, name)
static const member_t behavior_members[] = {
    BV('b', f04), B('b', f2C), B('b', f2D), B('b', f2E), B('b', f2F), B('b', f30),
    B('b', f31), B('b', f32), B('b', f33), B('b', f34), B('b', f35), BV('b', f36),
    BV('i', f44), BV('f', f50), B('f', f5C), BV('i', f60), B('i', f68), B('i', f6A),
    B('i', f6C), B('b', f6E), B('b', f6F), {offsetof(ps2_behavior_state_t, f70), 4, 1, 't', 0},
    {offsetof(ps2_behavior_state_t, f70) + 4, 4, 6, 'f', 0}, B('i', f8C), BV('b', f90),
    B('i', fA8), B('i', fAC), B('i', fB0), BV('b', fB4), B('t', f134), B('t', f138),
    B('t', f13C), B('t', f140), B('i', f144), B('t', f148), B('t', f14C), B('i', f150),
    B('f', f154), B('f', f158), B('i', f15C), B('i', f160), B('i', f168), B('i', f16C),
    B('i', f170), B('b', f172)
};

#define L(kind, name) M(ps2_object_player_t, kind, name)
static const member_t player_members[] = {
    L('i', resource_f00), L('i', motion_f04), L('i', motion_f08), L('i', motion_f0C),
    V(ps2_object_player_t, 'f', resource_f3C), V(ps2_object_player_t, 'f', resource_f4C),
    V(ps2_object_player_t, 'f', resource_f5C), L('i', fog_explored_mask),
    L('i', fog_visible_mask), V(ps2_object_player_t, 'i', relations), L('i', f1B2E),
    V(ps2_object_player_t, 'i', diplomacy_stances), L('b', fBA6)
};

#define W(kind, name) M(ps2_live_world_t, kind, name)
#define WV(kind, name) V(ps2_live_world_t, kind, name)
static const member_t world_members[] = {
    W('i', active_player), W('i', world_time_ms), W('i', panel_time_ms),
    W('i', tick_count), W('i', spawn_count), W('i', skipped_eyecandy),
    W('i', selected_count), WV('i', selected_ids), W('f', last_order_x),
    W('f', last_order_y), W('b', has_last_order), W('i', trigger_accum_ms),
    W('i', ai_scan_accum_ms), W('i', triggers_fired), W('i', instruction_timer_ms),
    W('i', outcome), W('i', unported_ai_notifications), W('i', status_accum_ms),
    W('i', game_over), W('b', native_world_f31), WV('b', native_tech_app_flags),
    W('i', attack_alert_count), W('b', events.write), W('b', events.cursor),
    W('b', events.wrapped), W('i', events.last), WV('i', events.valid),
    WV('i', events.object_id), WV('i', events.timestamp), WV('f', events.x),
    WV('f', events.y), WV('f', events.z), W('i', registry.cursor),
    W('i', registry.current_player), W('i', registry.timestamp), W('i', registry.step_ms),
    W('b', registry.mode), W('i', registry.ai_active_player),
    WV('i', registry.ai_player_time), W('i', sound_view.world_random),
    W('i', derived_motion_view.world_timestamp), W('i', effect_world_view.timestamp),
    W('i', scn_id_count)
};

#define AI(kind, name) M(ps2_ai_player_t, kind, name)
#define AIV(kind, name) V(ps2_ai_player_t, kind, name)
static const member_t ai_members[] = {
    AIV('i', goals), AIV('i', sn), AIV('b', timer_enabled), AIV('i', timer_trigger_ms),
    AI('i', last_rand), AI('i', econ_accum_ms), AIV('i', native_production_buildings)
};

/* Where record() finds an action's x: its place in action_members. */
enum { ACTION_X = 3 };

/* Sections of the contexts. */
enum { S_LISTS = 1, S_EFFECTS, S_TERRAIN, S_OBJECT, S_LINK, S_ACTION, S_ACTION_LINK,
       S_BEHAVIOR, S_ORDERS, S_EVENTS, S_PRODUCTION, S_SPRITE, S_WORLD, S_PLAYER,
       S_COUNTS, S_RESOURCE, S_TECH, S_TRIGGER, S_AI, S_AI_RULE, S_SCORE, S_HISTORY,
       S_TIMELINE, S_TEXT, S_LETTER, S_SEEN, S_ALERT, S_SCENARIO_ID, S_MEMBERSHIP,
       S_FOOTPRINT, S_SELECTION, S_DIPLOMACY, S_FLAGS, S_MASTER, S_STATE, S_KNOWN, S_GRID, S_END,
       /* S_END + n belongs to the long records above; new sections go after. */
       S_PATROL = S_END + 60, S_VICTORY, S_MARKET, S_GROUP, S_REGION, S_SCRIPT, S_AI_UNITS,
       S_AI_SHIPS, S_AI_SITES, S_AI_PLAN, S_GHOST, S_AI_NOTICE, S_ARROW,
       S_WAYPOINT = S_ARROW + 3 };

#define CTX(section, index) ((uint32_t)(section) << 14 | (uint32_t)(index))

static uint32_t load_word(const uint8_t *at, unsigned size) {
    if(size == 1)
        return *at;
    if(size == 2) {
        int16_t half;
        memcpy(&half, at, 2);
        return (uint32_t)(int32_t)half;
    }
    {
        uint32_t word;
        memcpy(&word, at, 4);
        return word;
    }
}

static void store_word(uint8_t *at, unsigned size, uint32_t word) {
    if(size == 1)
        *at = (uint8_t)word;
    else if(size == 2) {
        uint16_t half = (uint16_t)word;
        memcpy(at, &half, 2);
    } else
        memcpy(at, &word, 4);
}

static void record(codec_t *c, unsigned section, const member_t *members, size_t count,
                   void *base, uint32_t *prev) {
    unsigned index = 0;
    for(size_t i = 0; i < count; ++i) {
        const member_t *m = &members[i];
        uint8_t *at = (uint8_t *)base + m->offset;
        for(unsigned k = 0; k < m->count; ++k, ++index, at += m->size) {
            uint32_t word = c->mode == READ ? 0 : load_word(at, m->size);
            uint32_t *expected = prev != NULL ? &prev[index] : NULL;
            if(c->mode == HASH && m->passing)
                continue;
            word = field(c, CTX(section, index), m->kind, word,
                         expected != NULL ? *expected : 0);
            if(expected != NULL)
                *expected = word;
            if(c->mode == READ)
                store_word(at, m->size, word);
        }
    }
}

static uint32_t *previous(codec_t *c, unsigned section, unsigned key) {
    return c->mode == HASH ? NULL
        : c->prev[(section * 7u + key * 0x9E37u % 65521u) % PREV_SLOTS];
}

static int32_t whole(codec_t *c, unsigned section, unsigned index, int32_t value,
                     int32_t expected) {
    return (int32_t)field(c, CTX(section, index), 'i', (uint32_t)value, (uint32_t)expected);
}

/* A count or id that must stay within limits when it is read. */
static int32_t within(codec_t *c, unsigned section, unsigned index, int32_t value,
                      int32_t expected, int32_t low, int32_t high) {
    value = whole(c, section, index, value, expected);
    if(value < low || value > high) {
        if(c->mode != HASH)
            (void)fail(c, "a saved value is out of range");
        return low;
    }
    return value;
}

static int flag(codec_t *c, unsigned section, unsigned index, unsigned near, int value) {
    if(c->mode == HASH)
        return (int)mix(c, value != 0);
    return bit(c, CTX(section, index), near + 1u, value != 0);
}

/* ------------------------------------------------------------------------
 * References.
 * ------------------------------------------------------------------------ */

/* Arrows in flight go apart (arrows()), after what they point at, and nothing
 * may point at one. */
static int kept(const ps2_object_t *o) {
    return o != NULL && o->master != NULL && o->pool_type != 0x3C;
}

/* While reading, a pointer holds the id plus one until all objects exist. */
static void save_link(codec_t *c, unsigned section, unsigned index, ps2_object_t **object,
                 uint32_t *prev) {
    int32_t id = c->mode != READ && kept(*object) ? (*object)->id : -1;
    id = within(c, section, index, id, prev != NULL ? (int32_t)*prev : -1, -1, IDS - 1);
    if(prev != NULL)
        *prev = (uint32_t)id;
    if(c->mode == READ)
        *object = (ps2_object_t *)(uintptr_t)(id + 1);
}

static int resolve(codec_t *c, ps2_object_t **object) {
    uintptr_t id = (uintptr_t)*object;
    if(id == 0)
        return 0;
    *object = c->w->registry.objects[id - 1u];
    return *object == NULL ? fail(c, "a saved link has no object") : 0;
}

static const ps2_graphic_t *graphic_at(codec_t *c, int32_t id) {
    return id < 0 || c->w == NULL ? NULL :
        ps2_graphic_table_references(c->w->session->graphics)[id];
}

static void graphic(codec_t *c, unsigned section, unsigned index,
                    const ps2_graphic_t **value, uint32_t *prev) {
    int32_t id = c->mode != READ && *value != NULL ? (*value)->id : -1;
    if(c->mode == WRITE && *value != NULL &&
       (id < 0 || id >= (int32_t)GENIE_MAX_GRAPHICS || graphic_at(c, id) != *value))
        (void)fail(c, "a graphic is not in the table");
    id = within(c, section, index, id, prev != NULL ? (int32_t)*prev : -1, -1,
                (int32_t)GENIE_MAX_GRAPHICS - 1);
    if(prev != NULL)
        *prev = (uint32_t)id;
    if(c->mode == READ)
        *value = graphic_at(c, id);
}

/* The action's task, as a position in the task list of one of the owner's
 * masters: normally the owner's own, another one if it was upgraded since. */
static void command(codec_t *c, const ps2_object_t *owner, ps2_action_state_t *a,
                    uint32_t *prev) {
    int32_t master = -1, index = -1;
    const ps2_object_task_list_t *list = owner != NULL && owner->master != NULL ?
        owner->master->tasks : NULL;
    if(c->mode != READ && a->command != NULL) {
        for(int32_t i = 0; list != NULL && i < list->count; ++i)
            if(list->tasks[i] == a->command)
                index = i;
        for(int32_t m = 0; index < 0 && m < (int32_t)owner->owner->master_count; ++m) {
            const ps2_object_master_t *other = owner->owner->master[m];
            list = other != NULL ? other->tasks : NULL;
            for(int32_t i = 0; list != NULL && i < list->count; ++i)
                if(list->tasks[i] == a->command) {
                    master = m;
                    index = i;
                    break;
                }
        }
        if(index < 0 && c->mode == WRITE)
            (void)fail(c, "an action uses an unknown task");
    }
    master = within(c, S_ACTION_LINK, 8, master, -1, -1, PS2_OBJECT_MASTER_LIMIT - 1);
    index = within(c, S_ACTION_LINK, 9, index, prev != NULL ? (int32_t)*prev : -1, -1, 255);
    if(prev != NULL)
        *prev = (uint32_t)index;
    if(c->mode != READ)
        return;
    a->command = NULL;
    if(index < 0 || c->w == NULL)
        return;
    if(master >= 0)
        list = owner->owner->master[master] != NULL ?
            owner->owner->master[master]->tasks : NULL;
    if(list == NULL || index >= list->count)
        (void)fail(c, "a saved task does not exist");
    else
        a->command = list->tasks[index];
}

/* ------------------------------------------------------------------------
 * Objects.
 * ------------------------------------------------------------------------ */

static void actions(codec_t *c, ps2_object_t *owner, ps2_object_action_list_t *list,
                    unsigned depth) {
    ps2_action_node_t *node = c->mode != READ ? list->head : NULL;
    ps2_action_node_t **tail = list != NULL ? &list->head : NULL;
    if(depth > 6) {
        (void)fail(c, "too many nested actions");
        return;
    }
    for(unsigned count = 0; !c->bad; ++count) {
        const ps2_graphic_t **graphics[4];
        ps2_action_state_t copy, *a;
        uint32_t *prev;
        int has_children;
        int32_t bytes;
        if(!flag(c, S_FLAGS, 1, depth * 8u + (count < 7u ? count : 7u), node != NULL))
            return;
        if(count > 200) {
            (void)fail(c, "too many saved actions");
            return;
        }
        if(c->mode != READ) {
            copy = *node->action;
            a = &copy;
            /* Walking: ask for the route again. */
            if(a->kind == 1 && a->f0C == 4)
                a->f0C = 3;
        } else if(c->w == NULL)
            a = c->spare_action;
        else {
            a = ps2_func_366C30(&c->w->action_pool);
            node = a != NULL ? ps2_func_138AE0(&c->w->action_node_pool) : NULL;
            if(node == NULL) {
                (void)fail(c, "too many actions to load");
                return;
            }
            node->action = a;
            node->next = NULL;
            *tail = node;
            tail = &node->next;
            a->owner = owner;
        }
        a->kind = (int16_t)field(c, CTX(S_ACTION_LINK, 0) + depth, 'b',
                                 (uint32_t)a->kind, 0x100);
        prev = previous(c, S_ACTION, (unsigned)a->kind);
        if(prev != NULL && c->hint.known) {
            prev[ACTION_X] = c->hint.x;
            prev[ACTION_X + 1] = c->hint.y;
            prev[ACTION_X + 2] = c->hint.z;
        }
        record(c, S_ACTION, action_members, COUNT(action_members), a, prev);
        if(prev != NULL)
            prev += 100;
        save_link(c, S_ACTION_LINK, 1, &a->target, prev);
        save_link(c, S_ACTION_LINK, 2, &a->secondary, prev != NULL ? prev + 1 : NULL);
        if(c->mode != READ && a->missile_hits != NULL && !c->arrow)
            (void)fail(c, "a unit holds an arrow's hit list");
        graphics[0] = &a->graphic;
        graphics[1] = &a->attack_g64;
        graphics[2] = &a->attack_g68;
        graphics[3] = &a->attack_g6C;
        for(unsigned i = 0; i < 4; ++i)
            graphic(c, S_ACTION_LINK, 3 + i, graphics[i], prev != NULL ? prev + 2 + i : NULL);
        command(c, owner, a, prev != NULL ? prev + 6 : NULL);
        bytes = within(c, S_ACTION_LINK, 10, (int32_t)a->k6C_f64_count, 0, 0, 64);
        if(c->mode == READ) {
            a->k6C_f64_count = (size_t)bytes;
            a->k6C_f64 = bytes > 0 && c->w != NULL ? calloc((size_t)bytes, 1) : NULL;
            if(bytes > 0 && c->w != NULL && a->k6C_f64 == NULL)
                (void)fail(c, "no memory to load an action");
        }
        for(int32_t i = 0; i < bytes && !c->bad; ++i) {
            int set = flag(c, S_FLAGS, 2, 0, a->k6C_f64 != NULL && a->k6C_f64[i] != 0);
            if(c->mode == READ && a->k6C_f64 != NULL)
                a->k6C_f64[i] = (uint8_t)set;
        }
        has_children = flag(c, S_FLAGS, 3, 0, a->children != NULL);
        if(c->mode == READ) {
            a->children = NULL;
            if(has_children && c->w != NULL &&
               (a->children = ps2_func_3668C0(&c->w->action_lists, owner)) == NULL) {
                (void)fail(c, "too many action lists to load");
                return;
            }
        }
        if(has_children)
            actions(c, owner, a->children, depth + 1);
        if(c->mode != READ)
            node = node->next;
    }
}

static void bytes_of(codec_t *c, unsigned section, uint8_t *data, size_t size,
                     const uint8_t *before) {
    for(size_t i = 0; i < size; ++i) {
        uint32_t value = field(c, CTX(section, i), 'b', c->mode == READ ? 0 : data[i],
                               before != NULL ? before[i] : 0);
        if(c->mode == READ)
            data[i] = (uint8_t)value;
    }
}

static void behavior(codec_t *c, ps2_object_t *o) {
    ps2_behavior_slot_t *own = o->fC8;
    ps2_behavior_state_t *b = c->mode != READ ? own->state : c->spare_behavior;
    ps2_behavior_state_t walking;
    ps2_live_patrol_t route;
    uint8_t scratch[24];
    uint32_t *last;
    uint32_t kind = field(c, CTX(S_LINK, 40), 'b', c->mode == READ ? 0 : b->f2B, 6);
    if(kind > 12 || (c->mode == READ && kind == 0)) {
        (void)fail(c, "a saved unit has an unknown behaviour");
        return;
    }
    if(c->mode == READ && c->w != NULL) {
        o->fC8 = own = ps2_func_2C2D20(&c->w->behavior_pool, (int32_t)kind);
        if(own == NULL) {
            (void)fail(c, "too many units to load");
            return;
        }
        b = own->state;
        b->owner = o;
    }
    last = c->mode == HASH ? NULL : c->habit[c->owner % HABITS];
    if(c->mode == WRITE && ps2_live_world_patrol_route(c->w, o, &route) > 0) {
        /* Loading keeps the route here (patrols()), with the point in +168. */
        walking = *b;
        walking.f168 = route.index;
        b = &walking;
    }
    if(c->mode != READ && (b->f174 != NULL || b->f173 != 0 ||
                           (b->fA4 != own->state->f90 && b->fA4 != NULL)))
        (void)fail(c, "a unit has state that cannot be saved");
    /* f04, f90 and fB4 are long and mostly empty: 187 bytes and 80 words. */
    record(c, S_BEHAVIOR, behavior_members, 1, b, last);
    record(c, S_BEHAVIOR + S_END, behavior_members + 1, COUNT(behavior_members) - 1, b,
           last != NULL ? last + sizeof b->f04 : NULL);
    if(flag(c, S_FLAGS, 4, 0, c->mode != READ && b->fA4 != NULL) && c->mode == READ)
        b->fA4 = b->f90;
    if(c->mode == READ && c->w != NULL) {
        b->f3C = malloc((size_t)b->f33 * sizeof *b->f3C + 1u);
        b->f40 = calloc((size_t)b->f34 + 1u, sizeof *b->f40);
        if(b->f3C == NULL || b->f40 == NULL || b->f31 > b->f33 || b->f32 > b->f34) {
            (void)fail(c, "a saved order list is not valid");
            b->f31 = b->f32 = 0;
            return;
        }
        for(unsigned i = 0; i < b->f34; ++i)
            b->f40[i].id = -1;
    }
    for(unsigned i = 0; i < b->f31 && !c->bad; ++i)
        bytes_of(c, S_ORDERS, c->mode == READ && c->w == NULL ? scratch : b->f3C[i], 24, NULL);
    for(unsigned i = 0; i < b->f32 && !c->bad; ++i) {
        uint8_t *at = c->mode == READ && c->w == NULL ? scratch : (uint8_t *)&b->f40[i];
        bytes_of(c, S_EVENTS, at, 20, NULL);
    }
    c->hint.x = load_word((uint8_t *)&b->f50[0], 4);
    c->hint.y = load_word((uint8_t *)&b->f50[1], 4);
    c->hint.z = load_word((uint8_t *)&b->f50[2], 4);
    c->hint.known = 1;
    if(kind == 3 || kind == 4) {
        ps2_behavior_slot_t none, *slot = own;
        if(c->mode == READ && c->w == NULL)
            slot = &none;
        for(unsigned i = 0; i < 4; ++i) {
            uint8_t *at = i < 3 ? (uint8_t *)&slot->f20[i] : (uint8_t *)&slot->f34;
            uint32_t word = field(c, CTX(S_LINK, 41 + i), 'f',
                                  c->mode == READ ? 0 : load_word(at, 4), 0);
            if(c->mode == READ)
                store_word(at, 4, word);
        }
    }
}

/* Both are unit vectors and the second is the first one turned: only what
 * differs from that costs anything. */
static void directions(codec_t *c, ps2_object_t *o) {
    uint32_t word = load_word((uint8_t *)&o->f9C.z, 4), guess;
    float length = 1.0f - o->f9C.x * o->f9C.x;
    int back = flag(c, S_FLAGS, 13, 0, word >> 31 != 0);
    length = length > 0.0f ? sqrtf(length) : 0.0f;
    guess = load_word((uint8_t *)&length, 4);
    if(c->mode == HASH)
        (void)mix(c, word);
    else
        word = (guess + difference(c, CTX(S_LINK, 50), (word & 0x7FFFFFFFu) - guess)) &
               0x7FFFFFFFu;
    if(c->mode != HASH)
        word |= (uint32_t)back << 31;
    if(c->mode == READ)
        store_word((uint8_t *)&o->f9C.z, 4, word);
    for(unsigned i = 0; i < 3; ++i) {
        uint8_t *at = i == 0 ? (uint8_t *)&o->fA8.x : i == 1 ? (uint8_t *)&o->fA8.y :
                                                               (uint8_t *)&o->fA8.z;
        guess = i == 0 ? word : i == 1 ? 0 :
                load_word((uint8_t *)&o->f9C.x, 4) ^ 0x80000000u;
        guess = field(c, CTX(S_LINK, 51 + i), 'f', load_word(at, 4), guess);
        if(c->mode == READ)
            store_word(at, 4, guess);
    }
}

static int whole_byte(codec_t *c, unsigned section, unsigned index, int value) {
    return (int)field(c, CTX(section, index), 'b', (uint32_t)value, 0x100);
}

/* Animated sprites hold the frame that decides when a blow lands. */
static void sprites(codec_t *c, ps2_object_t *o) {
    ps2_sprite_node_t *node = c->mode != READ ? o->sprites->head : NULL;
    ps2_sprite_node_t **tail = c->w != NULL ? &o->sprites->head : NULL;
    const ps2_graphic_t *expected = o->graphic;
    for(unsigned count = 0; !c->bad; ++count) {
        const ps2_graphic_t *g;
        ps2_sprite_t none = {0}, *s = &none;
        ps2_animated_sprite_t *moving;
        int animated;
        if(!flag(c, S_FLAGS, 5, count < 7u ? count : 7u, node != NULL))
            return;
        if(count > 100) {
            (void)fail(c, "too many saved sprites");
            return;
        }
        g = c->mode != READ ? node->sprite->graphic : NULL;
        /* Checking has no graphics; the flag keeps both ways alike. */
        if(flag(c, S_FLAGS, 6, count != 0, c->mode != READ && g == expected)) {
            g = expected;
        } else {
            graphic(c, S_SPRITE, 0, &g, NULL);
        }
        animated = flag(c, S_FLAGS, 7, 0, c->mode != READ && node->animated != 0);
        if(c->mode == READ && c->w != NULL) {
            ps2_animated_sprite_t *a = NULL;
            node = g != NULL ? ps2_func_1831B0(&c->w->sprite_nodes) : NULL;
            if(node == NULL || ((g->flags & 1u) != 0) != animated) {
                (void)fail(c, "a saved sprite is not valid");
                return;
            }
            if(animated) {
                a = ps2_func_184210(&c->w->animated_sprites, g);
                s = a != NULL ? &a->base : NULL;
            } else
                s = ps2_func_1840D0(&c->w->static_sprites, g, 0, o, 0,
                                    &c->w->graphic_sound_view);
            if(s == NULL) {
                (void)ps2_func_183210(&c->w->sprite_nodes, node);
                (void)fail(c, "too many sprites to load");
                return;
            }
            node->sprite = s;
            node->next = NULL;
            node->animated = (uint8_t)animated;
            *tail = node;
            tail = &node->next;
        } else if(c->mode != READ)
            s = node->sprite;
        {
            ps2_sprite_node_t blank = {0}, *n = node != NULL ? node : &blank;
            ps2_animated_sprite_t still = {0};
            n->order = (uint8_t)whole_byte(c, S_SPRITE, 1, n->order);
            n->flags = (uint8_t)whole_byte(c, S_SPRITE, 2, n->flags);
            n->extra_refs = (uint8_t)whole_byte(c, S_SPRITE, 3, n->extra_refs);
            s->f04 = (int16_t)whole(c, S_SPRITE, 4, s->f04, 0);
            s->f06 = (int16_t)whole(c, S_SPRITE, 5, s->f06, 0);
            s->frame = (uint8_t)whole_byte(c, S_SPRITE, 6, s->frame);
            s->kind = (uint8_t)whole_byte(c, S_SPRITE, 7, s->kind);
            s->f0A = (uint8_t)whole_byte(c, S_SPRITE, 8, s->f0A);
            if(animated) {
                uint32_t word;
                uint8_t *at;
                moving = s == &none ? &still : (ps2_animated_sprite_t *)s;
                at = (uint8_t *)&moving->frame_duration;
                for(unsigned i = 0; i < 3; ++i) {
                    at = i == 0 ? (uint8_t *)&moving->frame_duration :
                         i == 1 ? (uint8_t *)&moving->f10 : (uint8_t *)&moving->f14;
                    word = field(c, CTX(S_SPRITE, 9 + i), 'f',
                                 c->mode == READ ? 0 : load_word(at, 4), 0);
                    if(c->mode == READ)
                        store_word(at, 4, word);
                }
                moving->f18 = (uint8_t)whole_byte(c, S_SPRITE, 12, moving->f18);
                moving->f19 = (uint8_t)whole_byte(c, S_SPRITE, 13, moving->f19);
                moving->f1A = (uint8_t)whole_byte(c, S_SPRITE, 14, moving->f1A);
                moving->f1B = (uint8_t)whole_byte(c, S_SPRITE, 15, moving->f1B);
            }
        }
        if(c->mode != READ)
            node = node->next;
        else if(c->w == NULL)
            node = NULL;
    }
}

static int find_master(const codec_t *c, const ps2_object_t *o, int32_t *player) {
    int32_t id = o->master->id;
    for(int32_t p = o->owner->number, tries = 0;
        tries <= (int32_t)c->w->registry.player_count; p = tries++)
        if(p < (int32_t)c->w->registry.player_count && id >= 0 &&
           (size_t)id < c->w->players[p].master_count &&
           c->w->players[p].master[id] == o->master) {
            *player = p;
            return 1;
        }
    return 0;
}

static void object(codec_t *c, int32_t id, ps2_object_t *o, int32_t *last_master) {
    ps2_object_action_list_t *lists[4] = {0};
    ps2_object_t copy;
    uint32_t *prev, *links;
    int32_t master = 0, from = 0, owner = 0, pool = 0;
    unsigned have = 0, placed = 0;
    int thinks;
    if(c->mode != READ) {
        copy = *o;
        if(copy.fB4 != NULL || copy.fB8 != NULL || copy.fBC != NULL)
            copy.fC4 = 0;
        o = &copy;
        memcpy(&copy.f90, &(uint32_t){load_word((uint8_t *)&copy.f90, 4) -
                                      load_word((uint8_t *)&copy.x, 4)}, 4);
        memcpy(&copy.f94, &(uint32_t){load_word((uint8_t *)&copy.f94, 4) -
                                      load_word((uint8_t *)&copy.z, 4)}, 4);
        memcpy(&copy.f98, &(uint32_t){load_word((uint8_t *)&copy.f98, 4) -
                                      load_word((uint8_t *)&copy.y, 4)}, 4);
        lists[0] = o->fCC;
        lists[1] = o->f128;
        lists[2] = o->f12C;
        lists[3] = o->f14C;
        master = o->master->id;
        owner = o->owner->number;
        pool = o->pool_type;
        if(!find_master(c, o, &from) || o->sprites == NULL)
            (void)fail(c, "an object has state that cannot be saved");
        for(unsigned i = 0; i < 4; ++i)
            have |= (lists[i] != NULL ? 1u : 0u) << i;
        placed = (o->tile != NULL ? 1u : 0u) | (o->obstruction != NULL ? 2u : 0u);
        /* Fields without a record still mark the grid of the map. */
        if(ps2_live_world_marks_grid(o))
            placed |= 2u;
    }
    if(!flag(c, S_FLAGS, 8, 0, master == *last_master))
        *last_master = (int32_t)TREE(c, CTX(S_MASTER, 0), 10, (uint32_t)master);
    master = *last_master;
    prev = previous(c, S_OBJECT, (unsigned)master);
    links = prev != NULL ? prev + 120 : NULL;
    owner = within(c, S_LINK, 0, owner, links != NULL ? (int32_t)links[0] : 0, 0,
                   c->info->players - 1);
    from = within(c, S_LINK, 1, from - owner, 0, -PS2_SCN_MAX_PLAYERS, PS2_SCN_MAX_PLAYERS) +
           owner;
    pool = (int32_t)field(c, CTX(S_LINK, 2), 'b', (uint32_t)pool,
                          links != NULL ? links[1] : 0);
    have = field(c, CTX(S_LINK, 3), 'b', have, links != NULL ? links[2] : 0);
    placed = field(c, CTX(S_LINK, 4), 'b', placed, links != NULL ? links[3] : 0);
    if(master >= PS2_OBJECT_MASTER_LIMIT || from < 0 || from >= c->info->players ||
       (c->arrow ? pool != 0x3C || (have & 1u) == 0 :
        pool != 0x0A && pool != 0x14 && pool != 0x19 && pool != 0x1E && pool != 0x28 &&
        pool != 0x32 && pool != 0x46 && pool != 0x50) || have > 15u) {
        (void)fail(c, "a saved object is not valid");
        return;
    }
    if(links != NULL) {
        links[0] = (uint32_t)owner;
        links[1] = (uint32_t)pool;
        links[2] = have;
        links[3] = placed;
    }
    if(c->mode == READ) {
        if(c->w != NULL) {
            const ps2_object_master_t *m = c->w->players[from].master[master];
            o = ps2_live_world_restore_object(c->w, id, (uint8_t)pool, owner, m, have);
            if(o == NULL) {
                (void)fail(c, "a saved object could not be created");
                return;
            }
            lists[0] = o->fCC;
            lists[1] = o->f128;
            lists[2] = o->f12C;
            lists[3] = o->f14C;
        } else {
            o = c->spare_object;
            memset(o, 0, sizeof *o);
        }
    }
    graphic(c, S_LINK, 5, &o->graphic, links != NULL ? links + 4 : NULL);
    graphic(c, S_LINK, 6, &o->previous_graphic, links != NULL ? links + 5 : NULL);
    save_link(c, S_LINK, 7, &o->f1C, links != NULL ? links + 6 : NULL);
    save_link(c, S_LINK, 8, &o->f20, links != NULL ? links + 7 : NULL);
    save_link(c, S_LINK, 9, &o->f130, links != NULL ? links + 8 : NULL);
    for(unsigned i = 0; i < 4; ++i)
        save_link(c, S_LINK, 10 + i, &o->child[i], links != NULL ? links + 9 + i : NULL);
    /* +8E is the room of its waypoints, which are read again one by one. */
    const int16_t room = o->f8E;
    if(c->mode != READ)
        o->f8E = 0;
    record(c, S_OBJECT, object_members, COUNT(object_members), o, prev);
    if(c->mode != READ)
        o->f8E = room;
    directions(c, o);
    c->owner = owner;
    c->hint.known = 0;
    if(c->mode == READ) {
        store_word((uint8_t *)&o->f90, 4, load_word((uint8_t *)&o->f90, 4) +
                                          load_word((uint8_t *)&o->x, 4));
        store_word((uint8_t *)&o->f94, 4, load_word((uint8_t *)&o->f94, 4) +
                                          load_word((uint8_t *)&o->z, 4));
        store_word((uint8_t *)&o->f98, 4, load_word((uint8_t *)&o->f98, 4) +
                                          load_word((uint8_t *)&o->y, 4));
        if(!(o->x >= 0.0f && o->x < (float)c->info->width && o->y >= 0.0f &&
             o->y < (float)c->info->height) || o->state > 8 || o->f157 > o->f156) {
            (void)fail(c, "a saved object is out of place");
            return;
        }
    }
    thinks = flag(c, S_FLAGS, 9, 0, c->mode != READ && o->fC8 != NULL);
    if(thinks)
        behavior(c, o);
    for(unsigned i = 0; i < 4 && !c->bad; ++i)
        if((have >> i & 1u) != 0)
            actions(c, o, lists[i], i == 0 ? 0 : 1);
    if(o->f156 != 0) {
        if(c->mode == READ && c->w != NULL &&
           (o->f150 = calloc(o->f156, sizeof *o->f150)) == NULL)
            (void)fail(c, "no memory to load a building");
        for(unsigned i = 0; i < o->f157 && !c->bad; ++i) {
            ps2_object_production_t none = {0};
            ps2_object_production_t *q = c->mode == READ && c->w == NULL ? &none : &o->f150[i];
            q->id = (int16_t)within(c, S_PRODUCTION, 0, q->id, 0, -1,
                                    PS2_OBJECT_MASTER_LIMIT - 1);
            q->count = (int16_t)whole(c, S_PRODUCTION, 1, q->count, 1);
        }
    }
    if(c->mode != HASH && !c->bad)
        sprites(c, o);
    if(c->mode == READ && c->w != NULL && !c->bad) {
        if(ps2_live_world_restore_place(c->w, o, (int)(placed & 1u), (int)(placed >> 1 & 1u)) < 0)
            (void)fail(c, "a saved object could not be placed");
    }
}

static int resolve_actions(codec_t *c, ps2_object_action_list_t *list) {
    for(ps2_action_node_t *n = list != NULL ? list->head : NULL; n != NULL; n = n->next)
        if(resolve(c, &n->action->target) < 0 || resolve(c, &n->action->secondary) < 0 ||
           resolve_actions(c, n->action->children) < 0)
            return -1;
    return 0;
}

static int resolve_object(codec_t *c, ps2_object_t *o) {
    for(unsigned i = 0; i < 4; ++i)
        if(resolve(c, &o->child[i]) < 0)
            return -1;
    return resolve(c, &o->f1C) < 0 || resolve(c, &o->f20) < 0 || resolve(c, &o->f130) < 0 ||
           resolve_actions(c, o->fCC) < 0 || resolve_actions(c, o->f128) < 0 ||
           resolve_actions(c, o->f12C) < 0 || resolve_actions(c, o->f14C) < 0 ? -1 : 0;
}

/* ------------------------------------------------------------------------
 * The rest of the world.
 * ------------------------------------------------------------------------ */

static void text(codec_t *c, char *out, size_t size) {
    static const char empty[1] = "";
    char *buffer = NULL;
    const char *source = out != NULL ? out : empty;
    int32_t reference = -1;
    unsigned a = 0, b = 0;
    size_t i = 0;
    if(!flag(c, S_FLAGS, 10, 0, c->mode == WRITE && source[0] != '\0')) {
        if(c->mode == READ && out != NULL && size > 0)
            out[0] = '\0';
        return;
    }
    if(c->mode == WRITE) {
        buffer = malloc(4096);
        if(buffer == NULL) {
            (void)fail(c, "no memory for the saved game");
            return;
        }
        for(int32_t n = 0; reference < 0 && ps2_triggers_text(c->w, n, buffer, 4096); ++n)
            if(strcmp(buffer, source) == 0)
                reference = n;
        free(buffer);
    }
    reference = within(c, S_TEXT, 0, reference, -1, -1, 100000);
    if(reference >= 0) {
        if(c->mode == READ && c->w != NULL && out != NULL &&
           !ps2_triggers_text(c->w, reference, out, size))
            (void)fail(c, "a saved message does not exist");
        return;
    }
    for(;; ++i) {
        unsigned letter = TREE(c, CTX(S_LETTER, 0) + (a << 8 | b) * 0x10001u, 8,
                               c->mode == WRITE ? (uint8_t)source[i] : 0);
        if(c->mode == READ && out != NULL && i < size)
            out[i] = (char)letter;
        if(letter == 0 || c->bad)
            break;
        if(i >= 4095) {
            (void)fail(c, "a saved message is too long");
            break;
        }
        a = b;
        b = letter;
    }
    if(c->mode == READ && out != NULL && size > 0)
        out[size - 1] = '\0';
}

static void messages(codec_t *c) {
    ps2_live_world_t *w = c->w;
    int32_t count = within(c, S_TEXT, 1, c->mode == WRITE ? (int32_t)w->message_count : 0, 0,
                           0, PS2_LIVE_MESSAGE_CAPACITY);
    char *buffer = c->mode == READ ? malloc(4096) : NULL;
    if(c->mode == READ && buffer == NULL) {
        (void)fail(c, "no memory to load the messages");
        return;
    }
    for(int32_t i = 0; i < count && !c->bad; ++i) {
        if(c->mode == WRITE) {
            text(c, (char *)(uintptr_t)ps2_live_world_message(w, (unsigned)i), 4096);
            continue;
        }
        text(c, buffer, 4096);
        if(w != NULL && !c->bad && ps2_live_world_record_message(w, buffer) < 0)
            (void)fail(c, "no memory to load the messages");
    }
    free(buffer);
}

static void technologies(codec_t *c) {
    ps2_live_world_t *w = c->w;
    int32_t count = within(c, S_TECH, 0, c->mode == WRITE ? w->native_tech_count : 0, 0, 0,
                           PS2_TECHNOLOGY_STATE_CAPACITY);
    if(w != NULL && count != w->native_tech_count) {
        (void)fail(c, "the technologies are not the same");
        return;
    }
    for(int32_t i = 0; i < count && !c->bad; ++i) {
        ps2_technology_state_t before = {0};
        for(int32_t p = 0; p < c->info->players; ++p) {
            ps2_technology_state_t none = {0};
            ps2_technology_state_t *s = w != NULL && w->native_tech_states[p] != NULL ?
                &w->native_tech_states[p][i] : &none;
            uint32_t word = field(c, CTX(S_TECH, 1), 'f',
                                  load_word((uint8_t *)&s->progress, 4),
                                  load_word((uint8_t *)&before.progress, 4));
            store_word((uint8_t *)&s->progress, 4, word);
            s->status = (int16_t)whole(c, S_TECH, 2, s->status, before.status);
            for(unsigned k = 0; k < 3; ++k)
                s->cost_delta[k] = (int16_t)whole(c, S_TECH, 3 + k, s->cost_delta[k],
                                                  before.cost_delta[k]);
            s->time_delta = (int16_t)whole(c, S_TECH, 6, s->time_delta, before.time_delta);
            before = *s;
        }
    }
}

static void counts(codec_t *c, ps2_object_counts_t *t, unsigned set) {
    int16_t *words = (int16_t *)t;
    size_t n = sizeof *t / sizeof *words;
    int last = 0;
    for(size_t i = 0; i < n; ++i) {
        int used = flag(c, S_COUNTS, set, (unsigned)last, words[i] != 0);
        last = used;
        words[i] = used ? (int16_t)whole(c, S_COUNTS, 2 + set, words[i], 0) : 0;
    }
}

static void players(codec_t *c) {
    ps2_live_world_t *w = c->w;
    float before[PS2_LIVE_PLAYER_RESOURCE_COUNT] = {0};
    uint32_t *prev = previous(c, S_PLAYER, 0);
    int16_t samples[2] = {0};
    for(int32_t p = 0; p < c->info->players && !c->bad; ++p) {
        ps2_object_player_t *pl = w != NULL ? &w->players[p] : c->spare_player;
        ps2_score_history_t *h = w != NULL ? &w->score_history[p] : NULL;
        ps2_ai_player_t *ai = w != NULL ? w->ai_players[p] : c->spare_ai;
        int32_t rules, n;
        record(c, S_PLAYER, player_members, COUNT(player_members), pl, prev);
        counts(c, &pl->counts_a, 0);
        counts(c, &pl->counts_b, 1);
        for(unsigned i = 0; i < PS2_LIVE_PLAYER_RESOURCE_COUNT; ++i) {
            float none = 0.0f, *r = w != NULL ? &pl->resources[i] : &none;
            store_word((uint8_t *)r, 4,
                       field(c, CTX(S_RESOURCE, i), 'f', load_word((uint8_t *)r, 4),
                             load_word((uint8_t *)&before[i], 4)));
            before[i] = *r;
        }
        for(unsigned q = 0; q < PS2_SCN_MAX_PLAYERS; ++q) {
            uint8_t none = 0, *d = w != NULL ? &w->diplomacy[p][q] : &none;
            *d = (uint8_t)field(c, CTX(S_DIPLOMACY, 0), 'b', *d, 3);
            n = whole(c, S_DIPLOMACY, 1,
                      w != NULL ? (int32_t)w->native_tribe_players[p].indirect[q] : 0, 0);
            if(w != NULL)
                w->native_tribe_players[p].indirect[q] = (uint32_t)n;
        }
        n = whole(c, S_DIPLOMACY, 2, w != NULL ? w->native_tribe_players[p].shared_los : 0, 0);
        if(w != NULL)
            w->native_tribe_players[p].shared_los = n;
        n = whole(c, S_DIPLOMACY, 3,
                  w != NULL ? (int32_t)w->native_tribe_players[p].indirect_mask : 0, 0);
        if(w != NULL)
            w->native_tribe_players[p].indirect_mask = (uint32_t)n;
        /* Everything else in the score is worked out every tick. */
        for(unsigned i = 0; i < PS2_SCORE_ENTRY_COUNT; ++i) {
            ps2_score_entry_t none = {0}, *e = w != NULL ? &w->scores[p].entries[i] : &none;
            e->div = whole(c, S_SCORE, i, e->div, p == 0 ? 0 : (int32_t)prev[100 + i]);
            prev[100 + i] = (uint32_t)e->div;
        }
        n = within(c, S_HISTORY, 0, h != NULL ? h->count : 0, 0, 0, PS2_SCORE_HISTORY_SAMPLES);
        if(h != NULL) {
            h->count = n;
            h->interval = (uint32_t)whole(c, S_HISTORY, 1, (int32_t)h->interval, 30);
            h->seconds = (uint32_t)whole(c, S_HISTORY, 2, (int32_t)h->seconds, 0);
        } else {
            (void)whole(c, S_HISTORY, 1, 0, 30);
            (void)whole(c, S_HISTORY, 2, 0, 0);
        }
        samples[0] = samples[1] = 0;
        for(int32_t i = 0; i < n; ++i) {
            ps2_score_sample_t none = {0}, *s = h != NULL ? &h->samples[i] : &none;
            samples[0] = s->civilian = (int16_t)whole(c, S_HISTORY, 3, s->civilian, samples[0]);
            samples[1] = s->military = (int16_t)whole(c, S_HISTORY, 4, s->military, samples[1]);
        }
        for(unsigned i = 0; i < PS2_EVENT_POOL_COUNT; ++i) {
            ps2_event_t none = {0}, *e = h != NULL ? &h->events[i] : &none;
            int32_t next = c->mode == WRITE && e->next != NULL ?
                (int32_t)(e->next - h->events) : -1;
            if(!flag(c, S_FLAGS, 11, 0, c->mode == WRITE && (e->timestamp != 0 || next >= 0))) {
                if(c->mode == READ)
                    memset(e, 0, sizeof *e);
                continue;
            }
            e->kind = (uint8_t)whole_byte(c, S_TIMELINE, 0, e->kind);
            e->gate = whole(c, S_TIMELINE, 1, e->gate, 0);
            e->timestamp = field(c, CTX(S_TIMELINE, 2), 't', e->timestamp, 0);
            for(unsigned k = 0; k < 3; ++k) {
                uint8_t *at = k == 0 ? (uint8_t *)&e->x : k == 1 ? (uint8_t *)&e->y :
                                                                    (uint8_t *)&e->value;
                store_word(at, 4, field(c, CTX(S_TIMELINE, 3 + k), 'f', load_word(at, 4), 0));
            }
            next = within(c, S_TIMELINE, 6, next, (int32_t)i - 1, -1, PS2_EVENT_POOL_COUNT - 1);
            if(c->mode == READ)
                e->next = next >= 0 && h != NULL ? &h->events[next] : NULL;
        }
        n = -1;
        if(c->mode == WRITE && w->score_event_head[p] != NULL)
            n = (int32_t)(w->score_event_head[p] - h->events);
        n = within(c, S_TIMELINE, 7, n, 0, -1, PS2_EVENT_POOL_COUNT - 1);
        if(c->mode == READ && w != NULL)
            w->score_event_head[p] = n >= 0 ? &h->events[n] : NULL;
        if(!flag(c, S_FLAGS, 12, 0, c->mode == WRITE && ai != NULL)) {
            if(c->mode == READ && w != NULL && ai != NULL)
                (void)fail(c, "the computer players are not the same");
            continue;
        }
        if(ai == NULL) {
            (void)fail(c, "the computer players are not the same");
            return;
        }
        rules = within(c, S_AI_RULE, 0, c->mode == WRITE ? ai->rule_count : 0, 0, 0, 100000);
        if(w != NULL && rules != ai->rule_count) {
            (void)fail(c, "the computer players are not the same");
            return;
        }
        record(c, S_AI, ai_members, COUNT(ai_members), ai, NULL);
        for(int32_t i = 0; i < rules && !c->bad; ++i) {
            int off = flag(c, S_AI_RULE, 1, 0, w != NULL && ai->rules[i].disabled != 0);
            if(w != NULL)
                ai->rules[i].disabled = (uint8_t)off;
        }
    }
}

static void triggers(codec_t *c) {
    ps2_live_world_t *w = c->w;
    for(int32_t i = 0; i < c->info->triggers && !c->bad; ++i) {
        uint32_t state = TREE(c, CTX(S_TRIGGER, 0), 2, w != NULL ? w->trig_enabled[i] : 0);
        uint32_t start = field(c, CTX(S_TRIGGER, 1 + (state == PS2_TRIGGER_ACTIVE)),
                               state == PS2_TRIGGER_ACTIVE ? 't' : 'i',
                               w != NULL ? w->trig_start_ms[i] : 0, 0);
        int32_t elapsed = whole(c, S_TRIGGER, 3, w != NULL ? w->trig_elapsed_s[i] : 0, 0);
        if(w != NULL && c->mode == READ) {
            w->trig_enabled[i] = (uint8_t)state;
            w->trig_start_ms[i] = start;
            w->trig_elapsed_s[i] = elapsed;
        }
    }
    if(w != NULL && c->mode == READ)
        w->objectives_changed = (uint8_t)ps2_triggers_objective_touched(w);
}

static void terrain(codec_t *c) {
    ps2_live_world_t *w = c->w;
    int32_t width = c->info->width, height = c->info->height;
    uint8_t *row = calloc((size_t)width + 2u, 1);
    uint32_t kind = 0;
    if(row == NULL) {
        (void)fail(c, "no memory for the saved game");
        return;
    }
    for(int32_t y = 0; y < height && !c->bad; ++y)
        for(int32_t x = 0; x < width; ++x) {
            ps2_scn_tile_t *t = w != NULL ? &w->map_copy.tiles[y * width + x] : NULL;
            unsigned near = row[x] | row[x + 1] << 1 | row[x + 2] << 2;
            int changed = flag(c, S_TERRAIN, 0, near,
                               c->mode == WRITE && t->f18[3] != 0);
            row[x + 1] = (uint8_t)changed;
            if(!changed)
                continue;
            kind = field(c, CTX(S_TERRAIN, 1), 'b', c->mode == WRITE ? t->terrain : 0, kind);
            if(kind >= GENIE_MAX_TERRAINS) {
                (void)fail(c, "a saved terrain is not valid");
                break;
            }
            if(c->mode == READ && w != NULL && t->terrain != kind) {
                t->terrain = (uint8_t)kind;
                ++ps2_navigation_source_version;
                t->f18[3] = 1;
                if(ps2_func_1CF9B0(&w->terrain_update_view, NULL, x, y, x, y,
                                   (int32_t)kind, 1, 0) < 0)
                    (void)fail(c, "a saved terrain could not be applied");
            } else if(c->mode == READ && w != NULL)
                t->f18[3] = 1;
        }
    free(row);
}

static void explored(codec_t *c, uint16_t *seen) {
    int32_t width = c->info->width;
    /* Row by row: the whole map only when loading, into a game that has just begun. */
    uint16_t *rows = calloc((size_t)width * 2u, sizeof *rows), *row = rows, *above;
    if(rows == NULL) {
        (void)fail(c, "no memory for the explored map");
        return;
    }
    above = rows + width;
    for(int32_t y = 0; y < c->info->height && !c->bad; ++y) {
        uint16_t *swap = above;
        above = row;
        row = swap;
        for(int32_t x = 0; x < width && !c->bad; ++x) {
            size_t i = (size_t)y * (size_t)width + (size_t)x;
            unsigned left = x != 0 ? row[x - 1] : 0, up = above[x];
            unsigned next = x + 1 < width ? above[x + 1] : up, corner = x != 0 ? above[x - 1] : up;
            unsigned value = c->mode == WRITE ? c->w->visibility_tiles[i] >> 16 & 0xFFFFu : 0;
            unsigned now = 0;
            for(int32_t p = 0; p < c->info->players; ++p) {
                unsigned near = (left >> p & 1u) | (up >> p & 1u) << 1 | (next >> p & 1u) << 2 |
                                (corner >> p & 1u) << 3;
                now |= (unsigned)flag(c, S_SEEN, (unsigned)p, near, (int)(value >> p & 1u)) << p;
            }
            row[x] = (uint16_t)now;
            if(seen != NULL)
                seen[i] = (uint16_t)now;
        }
    }
    free(rows);
}

/* The order inside a player's lists decides who acts or is chosen first. */
static void membership(codec_t *c) {
    ps2_live_world_t *w = c->w;
    for(int32_t p = 0; p < c->info->players && !c->bad; ++p)
        for(unsigned k = 0; k < 3; ++k) {
            ps2_object_list_t *list = w == NULL ? NULL : k == 0 ? &w->players[p].objects :
                k == 1 ? &w->players[p].flag1_objects : &w->players[p].flag4_objects;
            int32_t last = -1, count = 0, at = 0;
            if(c->mode == WRITE)
                for(int32_t i = 0; i < list->count; ++i)
                    count += kept(list->items[i]);
            count = within(c, S_MEMBERSHIP, 0, count, 0, 0, 5000);
            if(c->mode == READ && w != NULL) {
                if(count > list->capacity) {
                    (void)fail(c, "a saved list is too long");
                    return;
                }
                memset(list->items, 0, (size_t)list->capacity * sizeof *list->items);
                list->count = (int16_t)count;
            }
            for(int32_t i = 0; i < count && !c->bad; ++i) {
                int32_t id = 0;
                if(c->mode == WRITE) {
                    while(!kept(list->items[at]))
                        ++at;
                    id = list->items[at++]->id;
                }
                id = within(c, S_MEMBERSHIP, 1, id, last + 1, 0, IDS - 1);
                last = id;
                if(c->mode == READ && w != NULL) {
                    ps2_object_t *o = w->registry.objects[id];
                    if(o == NULL || o->owner != &w->players[p]) {
                        (void)fail(c, "a saved list has a wrong object");
                        return;
                    }
                    list->items[i] = o;
                    o->player_index = (int16_t)i;
                }
            }
        }
}

/* The obstruction grid, where it is not what the objects would mark now. */
static void grid(codec_t *c) {
    uint32_t row[200];
    unsigned near = 0;
    for(int32_t y = 0; y < c->info->height && !c->bad; ++y) {
        uint32_t *live = c->w != NULL ? &c->w->obs_grid_tiles[y * c->info->width] : NULL;
        if(live != NULL)
            ps2_live_world_expected_grid(c->w, y, row);
        for(int32_t x = 0; x < c->info->width; ++x) {
            uint32_t mark = c->mode == WRITE ? live[x] >> 8 : 0;
            int differs = flag(c, S_GRID, 0, near, c->mode == WRITE && mark != row[x] >> 8);
            near = (near << 1 | (unsigned)differs) & 7u;
            if(differs)
                mark = field(c, CTX(S_GRID, 1), 'i', mark, 0);
            else if(live != NULL)
                mark = row[x] >> 8;
            if(c->mode == READ && live != NULL)
                live[x] = (live[x] & 0xFFu) | mark << 8;
        }
    }
    ++ps2_navigation_source_version;
}

/* What each player knows of (resources above all) normally follows from the
 * explored map; only the exceptions, seen through allies, are marked. */
static void known(codec_t *c) {
    ps2_live_world_t *w = c->w;
    for(int32_t p = 0; p < c->info->players && !c->bad; ++p) {
        uint8_t *listed = c->mode == WRITE ? calloc(ID_BYTES, 1) : NULL;
        unsigned near = 0;
        if(c->mode == WRITE) {
            if(listed == NULL) {
                (void)fail(c, "no memory for the saved game");
                return;
            }
            for(unsigned k = 0; k < PS2_LIVE_INDEX_CATEGORIES; ++k)
                for(int32_t i = 0; i < w->player_index_counts[p][k]; ++i) {
                    int32_t id = w->player_index_records[p][k][i].id;
                    if(id >= 0 && id < IDS)
                        listed[id >> 3] |= (uint8_t)(1u << (id & 7));
                }
        }
        for(int32_t i = 0; i < IDS && !c->bad; ++i) {
            const ps2_object_t *o = w != NULL ? w->registry.objects[i] : NULL;
            int differs = c->mode == WRITE && kept(o) && o->tile != NULL &&
                o->master->f03 != 0 && has(listed, i) != ps2_live_world_expects_known(w, p, o);
            differs = flag(c, S_KNOWN, 0, near, differs);
            near = (near << 1 | (unsigned)differs) & 7u;
            if(differs && c->mode == READ && w != NULL &&
               (!kept(o) || o->tile == NULL || o->master->f03 == 0 ||
                ps2_live_world_restore_known(w, p, o) < 0))
                (void)fail(c, "a saved list has a wrong object");
        }
        free(listed);
    }
}

static void footprints(codec_t *c) {
    ps2_live_world_t *w = c->w;
    for(int32_t p = 0; p < c->info->players && !c->bad; ++p) {
        ps2_object_footprint_list_t *f = w != NULL ? &w->player_footprints[p] : NULL;
        ps2_object_selection_t *s = w != NULL ? &w->player_selections[p] : NULL;
        int32_t count = within(c, S_FOOTPRINT, 0, f != NULL ? f->count : 0, 0, 0,
                               PS2_OBJECT_FOOTPRINT_CAPACITY);
        if(c->mode == READ && f != NULL)
            f->count = 0; /* the buildings of the start were watched */
        for(int32_t i = 0; i < count && !c->bad; ++i) {
            int32_t id = within(c, S_FOOTPRINT, 1, c->mode == WRITE ? f->ids[i] : 0, 0, 0,
                                IDS - 1);
            uint32_t word = field(c, CTX(S_FOOTPRINT, 2), 'i',
                                  c->mode == WRITE ? f->cell_words[i] : 0, 0);
            int own = flag(c, S_FOOTPRINT, 3, 0,
                           c->mode == WRITE && f->cells[i] == &f->objects[i]->fF4);
            if(c->mode == READ && w != NULL) {
                ps2_object_t *o = w->registry.objects[id];
                if(o == NULL) {
                    (void)fail(c, "a saved footprint has no object");
                    return;
                }
                f->objects[i] = o;
                f->ids[i] = (int16_t)id;
                f->cell_words[i] = word;
                f->cells[i] = own ? &o->fF4 :
                    &w->visibility_tiles[(int32_t)o->y * w->map_copy.width + (int32_t)o->x];
                f->count = (int16_t)(i + 1);
            }
        }
        count = within(c, S_SELECTION, 0, s != NULL ? s->count : 0, 0, 0,
                       PS2_OBJECT_SELECTION_CAPACITY);
        if(s != NULL && c->mode == READ)
            s->count = count;
        for(int32_t i = -1; i < count && !c->bad; ++i) {
            ps2_object_t *none = NULL;
            ps2_object_t **at = s == NULL ? &none : i < 0 ? &s->primary : &s->items[i];
            save_link(c, S_SELECTION, 1, at, NULL);
            if(s != NULL && c->mode == READ)
                (void)resolve(c, at);
        }
    }
}

/* Who aims at the buildings, and what the units cannot get to. */
static void minds(codec_t *c, ps2_live_world_t *w) {
    if(c->info->rms.rules < PS2_RULES_MINDS)
        return;
    w->building_attacker_next = (uint8_t)within(c, S_WORLD, 4002, w->building_attacker_next, 0,
                                                0, PS2_LIVE_BUILDING_ATTACKERS - 1);
    for(int i = 0; i < PS2_LIVE_BUILDING_ATTACKERS; ++i) {
        ps2_live_attacker_t *at = &w->building_attackers[i];
        if(!(at->used = (int16_t)flag(c, S_WORLD, 4003, 0, at->used)))
            continue;
        at->building = (int16_t)whole(c, S_WORLD, 4004, at->building, 0);
        at->attacker = (int16_t)whole(c, S_WORLD, 4005, at->attacker, 0);
    }
    for(int i = 0; i < PS2_LIVE_UNREACHED; ++i) {
        ps2_live_unreached_t *at = &w->unreached[i];
        const int32_t now = (int32_t)w->world_time_ms;
        if(!flag(c, S_WORLD, 4006, 0, at->until != 0)) {
            memset(at, 0, sizeof *at);
            continue;
        }
        at->unit = (int16_t)whole(c, S_WORLD, 4007, at->unit, 0);
        at->target = (int16_t)whole(c, S_WORLD, 4008, at->target, 0);
        at->until = (uint32_t)whole(c, S_WORLD, 4009, (int32_t)at->until, now);
    }
    for(int p = 0; p < PS2_SCN_MAX_PLAYERS; ++p) { /* and their battles, for the time line */
        ps2_score_battle_t *b = &w->score_battle[p];
        if(!flag(c, S_WORLD, 4010, 0, p > 0 && w->score_history[p].count > 0))
            continue;
        for(int i = 0; i < PS2_SCORE_BATTLE_LOSSES; ++i)
            b->value[i] = whole(c, S_WORLD, 4011, b->value[i], 0);
        b->worth = whole(c, S_WORLD, 4012, b->worth, 0);
        for(int i = 0; i < PS2_SCORE_BATTLE_FOES; ++i)
            b->foe[i] = whole(c, S_WORLD, 4013, b->foe[i], 0);
        if((b->fighting = flag(c, S_WORLD, 4014, 0, b->fighting))) {
            int32_t bits;
            memcpy(&bits, &b->size, sizeof bits);
            bits = whole(c, S_WORLD, 4015, bits, 0);
            memcpy(&b->size, &bits, sizeof bits);
        }
    }
}

static void world(codec_t *c) {
    ps2_live_world_t *w = c->w != NULL ? c->w : c->spare_world;
    int32_t base = c->w != NULL ? c->w->scn_id_count : 0, extra = 0;
    if(c->mode == WRITE && w->ai_stop_count != 0) {
        (void)fail(c, "the game is in the middle of a turn");
        return;
    }
    if(c->mode == WRITE)
        base = w->save_base->count >> 16;
    record(c, S_WORLD, world_members, COUNT(world_members), w, NULL);
    minds(c, w);
    if(c->mode == READ &&
       (w->selected_count < 0 || w->selected_count > PS2_LIVE_MAX_SELECTION ||
        w->attack_alert_count < 0 || w->attack_alert_count > PS2_LIVE_ATTACK_ALERTS ||
        w->scn_id_count < 0 || w->scn_id_count > 65535 ||
        w->events.write >= PS2_LIVE_EVENT_RING || w->registry.cursor < 0 ||
        w->registry.cursor > IDS || w->active_player <= 0 ||
        w->active_player >= c->info->players)) {
        (void)fail(c, "a saved value is out of range");
        return;
    }
    extra = within(c, S_SCENARIO_ID, 0, w->scn_id_count - base, 0, 0, 64);
    if(c->mode == READ && c->w != NULL &&
       (w->scn_id_count != base + extra || w->scn_id_count > w->scn_id_cap)) {
        (void)fail(c, "the scenario units are not the same");
        return;
    }
    for(int32_t i = base; i < base + extra && !c->bad; ++i) {
        int32_t scenario = whole(c, S_SCENARIO_ID, 1, c->mode == WRITE ? w->scn_unit_ids[i] : 0, 0);
        int32_t live = within(c, S_SCENARIO_ID, 2, c->mode == WRITE ? w->live_unit_ids[i] : 0, 0,
                              0, IDS - 1);
        if(c->mode == READ && c->w != NULL) {
            w->scn_unit_ids[i] = scenario;
            w->live_unit_ids[i] = (int16_t)live;
        }
    }
    for(int32_t i = 0; i < w->attack_alert_count && !c->bad; ++i) {
        static const member_t alert[] = {
            M(ps2_live_attack_alert_t, 'i', object_id), M(ps2_live_attack_alert_t, 'i', ttl),
            M(ps2_live_attack_alert_t, 'i', player), M(ps2_live_attack_alert_t, 'f', x),
            M(ps2_live_attack_alert_t, 'f', y), M(ps2_live_attack_alert_t, 'b', flags)
        };
        record(c, S_ALERT, alert, COUNT(alert), &w->attack_alerts[i], NULL);
    }
    for(unsigned i = 0; i < 256; ++i) {
        w->ai_events[i] = (uint8_t)flag(c, S_WORLD, 4000, 0, w->ai_events[i]);
        w->ai_signals[i] = (uint8_t)flag(c, S_WORLD, 4001, 0, w->ai_signals[i]);
    }
}

static void effects(codec_t *c) {
    ps2_live_world_t *w = c->w;
    int32_t count = within(c, S_EFFECTS, 0, c->mode == WRITE ? (int32_t)w->effect_log_count : 0,
                           0, 0, 20000);
    for(int32_t i = 0; i < count && !c->bad; ++i) {
        uint32_t entry = c->mode == WRITE ? w->effect_log[i] : 0;
        entry = TREE(c, CTX(S_EFFECTS, 1), 4, entry >> 12) << 12 |
                TREE(c, CTX(S_EFFECTS, 2), 12, entry & 0xFFFu);
        if((int32_t)(entry >> 12) >= c->info->players) {
            (void)fail(c, "a saved technology is not valid");
            return;
        }
        if(c->mode == READ && w != NULL) {
            const ps2_technology_player_view_t *pl = &w->native_tech_players[entry >> 12];
            if((int32_t)(entry & 0xFFFu) >= w->effect_count ||
               ps2_func_1AEAE0(&w->tech_effect_view, (int16_t)(entry & 0xFFFu),
                               &w->native_tech_players[entry >> 12]) < 0) {
                (void)fail(c, "a saved technology could not be applied");
                return;
            }
            w->tech_effect_view.applied(w, (int16_t)(entry & 0xFFFu), pl);
        }
    }
}

/* ------------------------------------------------------------------------
 * Which objects differ from the start.
 * ------------------------------------------------------------------------ */

static uint32_t fingerprint(codec_t *c, ps2_object_t *o) {
    int32_t master = -1;
    c->hash = 0x9747B28Cu;
    object(c, o->id, o, &master);
    return c->hash == 0 ? 1u : c->hash;
}

static int points_at(const uint8_t *saved, const ps2_object_t *o) {
    return o != NULL && has(saved, o->id);
}

static void compare(codec_t *c) {
    ps2_live_world_t *w = c->w;
    const struct ps2_live_save_base *base = w->save_base;
    int32_t objects = base->count & 0xFFFF;
    int again = 1;
    for(int32_t i = 0; i < IDS && !c->bad; ++i) {
        ps2_object_t *o = w->registry.objects[i];
        uint32_t old = i < objects ? base->hash[i] : 0;
        if(!kept(o)) {
            if(old != 0)
                c->gone[i >> 3] |= (uint8_t)(1u << (i & 7));
        } else if(old == 0 || fingerprint(c, o) != old)
            c->saved[i >> 3] |= (uint8_t)(1u << (i & 7));
    }
    /* An object tied to one that is created again is created again too. */
    while(again && !c->bad) {
        again = 0;
        for(int32_t i = 0; i < IDS; ++i) {
            const ps2_object_t *o = w->registry.objects[i];
            if(!kept(o) || has(c->saved, i))
                continue;
            if(points_at(c->saved, o->f1C) || points_at(c->saved, o->f20) ||
               points_at(c->saved, o->f130) || points_at(c->saved, o->child[0]) ||
               points_at(c->saved, o->child[1]) || points_at(c->saved, o->child[2]) ||
               points_at(c->saved, o->child[3])) {
                c->saved[i >> 3] |= (uint8_t)(1u << (i & 7));
                again = 1;
            }
        }
    }
}

static void differing(codec_t *c) {
    unsigned near = 0;
    for(int32_t i = 0; i < IDS && !c->bad; ++i) {
        int kind = flag(c, S_LISTS, 0, near, has(c->gone, i) || has(c->saved, i));
        if(kind)
            kind += flag(c, S_LISTS, 1, near, has(c->saved, i));
        near = (near << 2 | (unsigned)kind) & 15u;
        if(c->mode == READ && kind != 0)
            (kind == 1 ? c->gone : c->saved)[i >> 3] |= (uint8_t)(1u << (i & 7));
    }
}

/* The other objects are as the mission created them, but some have settled
 * into their resting state or have begun to die since. */
static void states(codec_t *c) {
    unsigned near = 0;
    for(int32_t i = 0; i < IDS && !c->bad; ++i) {
        ps2_object_t *o = c->w != NULL && !has(c->saved, i) ? c->w->registry.objects[i] : NULL;
        uint32_t state = 15;
        if(!kept(o) || has(c->gone, i))
            o = NULL;
        if(c->mode == WRITE && o != NULL)
            state = o->state;
        state = TREE(c, CTX(S_STATE, near), 4, state);
        near = (near << 4 | state) & 0xFFu;
        if(c->mode == READ && c->w != NULL) {
            if(state > 8 ? o != NULL : o == NULL) {
                (void)fail(c, "the mission does not have the same objects");
                return;
            }
            if(o != NULL)
                o->state = (uint8_t)state;
        }
    }
}

static void remove_differing(codec_t *c) {
    ps2_live_world_t *w = c->w;
    /* A gate's hidden halves and some fish are created alive and put away at
     * once. What they saw then stays in sight for the whole game. */
    for(int pass = 0; pass < 2; ++pass) {
        c->leak_count = 0;
        for(int32_t i = 0; i < IDS; ++i) {
            const ps2_object_t *o = w->registry.objects[i];
            if(!kept(o) || o->state < 7 || o->tile == NULL)
                continue;
            if(pass != 0)
                c->leaks[c->leak_count] = *o;
            ++c->leak_count;
        }
        if(pass == 0 && c->leak_count != 0 &&
           (c->leaks = malloc((size_t)c->leak_count * sizeof *c->leaks)) == NULL) {
            (void)fail(c, "no memory for the saved game");
            return;
        }
    }
    for(int pass = 0; pass < 2; ++pass)
        for(int32_t i = 0; i < IDS && !c->bad; ++i) {
            ps2_object_t *o = w->registry.objects[i];
            if(!has(c->gone, i) && !has(c->saved, i))
                continue;
            if(o == NULL) {
                if(has(c->gone, i))
                    (void)fail(c, "a lost object was not there");
                continue;
            }
            if(pass == 0) {
                o->f1C = o->f20 = o->f130 = NULL;
                memset(o->child, 0, sizeof o->child);
            } else if(ps2_live_world_restore_remove(w, o) < 0)
                (void)fail(c, "an object could not be removed");
        }
}

/* Patrols, for units that walk one and units that fight before going on. */
static void patrols(codec_t *c) {
    ps2_live_world_t *w = c->w;
    int32_t id = 0;
    for(;;) {
        ps2_live_patrol_t route = {0};
        ps2_object_t *o = NULL;
        if(c->mode == WRITE)
            for(; id < IDS; ++id) {
                o = has(c->saved, id) ? w->registry.objects[id] : NULL;
                if(o != NULL && ps2_live_world_patrol_route(w, o, &route) > 0)
                    break;
            }
        id = (int32_t)field(c, CTX(S_PATROL, 0), 'i', (uint32_t)(id < IDS ? id : -1), 0);
        if(c->bad || id < 0)
            return;
        route.count = (int32_t)field(c, CTX(S_PATROL, 1), 'b', (uint32_t)route.count, 2);
        route.index = (int32_t)field(c, CTX(S_PATROL, 2), 'b', (uint32_t)route.index, 1);
        route.flags = field(c, CTX(S_PATROL, 3), 'b', route.flags, 7);
        if(id >= IDS || !has(c->saved, id) || route.count < 2 ||
           route.count > PS2_LIVE_PATROL_POINTS || route.index >= route.count ||
           route.flags > 7 || (route.flags & 1u) == 0) {
            (void)fail(c, "a saved patrol is not valid");
            return;
        }
        for(int32_t i = 0; i < route.count; ++i)
            for(unsigned k = 0; k < 3; ++k) {
                const float limit = k == 2 ? (float)c->info->height : (float)c->info->width;
                uint8_t *at = (uint8_t *)&route.points[i][k];
                store_word(at, 4, field(c, CTX(S_PATROL, 4 + k), 'f', load_word(at, 4), 0));
                if(k != 1 && !(route.points[i][k] >= 0.0f && route.points[i][k] <= limit)) {
                    (void)fail(c, "a saved patrol leaves the map");
                    return;
                }
            }
        if(c->mode == READ && w != NULL &&
           (w->registry.objects[id] == NULL ||
            ps2_live_world_restore_patrol(w, w->registry.objects[id], &route) < 0)) {
            (void)fail(c, "a saved patrol could not be loaded");
            return;
        }
        ++id;
    }
}

static int any_patrol(const codec_t *c) {
    ps2_live_patrol_t route;
    for(int32_t i = 0; i < IDS; ++i)
        if(has(c->saved, i) && c->w->registry.objects[i] != NULL &&
           ps2_live_world_patrol_route(c->w, c->w->registry.objects[i], &route) > 0)
            return 1;
    return 0;
}

/* 1BB940 and 1DEB80: the points that somebody will go through with their next
 * order, or has ahead in this one, first of the units and then of the groups. */
static void waypoints(codec_t *c) {
    static float ahead[PS2_LIVE_WAYPOINTS][3];
    ps2_live_world_t *w = c->w;
    int32_t id = 0;
    ps2_group_t *g = w != NULL ? w->group_sentinel.next : NULL;
    for(int groups = 0; groups < 2 && !c->bad;) {
        int32_t count = 0;
        ps2_object_t *o = NULL;
        if(c->mode == WRITE && !groups) {
            for(count = 0; id < IDS; ++id)
                if(has(c->saved, id) && w->registry.objects[id] != NULL &&
                   (count = ps2_live_world_points_ahead(w->registry.objects[id], ahead,
                                                        PS2_LIVE_WAYPOINTS)) != 0)
                    break;
        } else if(c->mode == WRITE) {
            while(g != &w->group_sentinel && (g->count < 1 || g->waypoint_count < 1))
                g = g->next;
            count = g != &w->group_sentinel ? g->waypoint_count : 0;
            id = count > 0 ? g->id : 0;
        }
        count = within(c, S_WAYPOINT, 0, count, 1, 0, PS2_LIVE_WAYPOINTS);
        if(c->bad)
            return;
        if(count == 0) {
            ++groups;
            id = 0;
            continue;
        }
        id = (int32_t)field(c, CTX(S_WAYPOINT, 1), 'i', (uint32_t)id, 0);
        if(c->mode == READ && w != NULL && !groups)
            o = id >= 0 && id < IDS && has(c->saved, id) ? w->registry.objects[id] : NULL;
        else if(c->mode == READ && w != NULL && ps2_func_333B30(&w->group_view, id, &g) < 0)
            g = NULL;
        if(c->mode == READ && w != NULL && (groups ? g == NULL : o == NULL)) {
            (void)fail(c, "a saved waypoint is not valid");
            return;
        }
        for(int32_t i = 0; i < count && !c->bad; ++i) {
            float point[3] = {0.0f, 0.0f, 0.0f};
            if(c->mode == WRITE && groups)
                memcpy(point, g->waypoints[i], sizeof point);
            else if(c->mode == WRITE)
                memcpy(point, ahead[i], sizeof point);
            for(unsigned k = 0; k < 3; ++k)
                store_word((uint8_t *)&point[k], 4,
                           field(c, CTX(S_WAYPOINT, 2 + k), 'f',
                                 load_word((uint8_t *)&point[k], 4), 0));
            if(c->bad)
                return;
            if(!isfinite(point[1]) || !(point[0] >= 0.0f && point[0] <= (float)c->info->width) ||
               !(point[2] >= 0.0f && point[2] <= (float)c->info->height) ||
               (c->mode == READ && w != NULL &&
                (groups ? ps2_group_add_waypoint(g, point)
                        : ps2_func_1DEB80(o, point[0], point[2], point[1])) < 0))
                (void)fail(c, "a saved waypoint is not valid");
            else if(c->mode == READ && w != NULL && !groups) /* 1DEB80 moves the corners */
                o->f88[o->f8C - 1] = (ps2_object_vector_t){.x = point[0], .y = point[1], .z = point[2]};
        }
        if(c->mode == WRITE && groups)
            g = g->next;
        else
            ++id;
    }
}

static int any_waypoint(const codec_t *c) {
    const ps2_live_world_t *w = c->w;
    float ahead[1][3];
    for(int32_t i = 0; i < IDS; ++i)
        if(has(c->saved, i) && w->registry.objects[i] != NULL &&
           ps2_live_world_points_ahead(w->registry.objects[i], ahead, 1) != 0)
            return 1;
    for(const ps2_group_t *g = w->group_sentinel.next; g != &w->group_sentinel; g = g->next)
        if(g->count > 0 && g->waypoint_count > 0)
            return 1;
    return 0;
}

/* The last mark: 0xA4 when waypoints follow. */
static uint32_t last_mark(const codec_t *c) {
    return c->mode == WRITE && any_waypoint(c) ? 0xA4 : 0xA5;
}

#define G(kind, name) M(ps2_group_t, kind, name)
#define GV(kind, name) V(ps2_group_t, kind, name)
static const member_t group_members[] = {
    G('i', id), G('b', count), G('i', flags), G('f', f64), G('f', f68), G('f', f6C), G('f', fB0),
    GV('f', position), GV('f', forward), GV('f', up), GV('f', right), GV('f', next_position),
    GV('f', next_forward), GV('f', next_up), GV('f', next_right), G('f', f78), G('f', f98),
    G('f', f9C), G('f', fA0), G('f', fA4), G('i', fAC), G('i', fB4), G('i', leader),
    G('i', player), G('i', stance), G('i', order), G('b', sibling_count), G('i', type),
    GV('f', centre), G('f', height), G('f', radius), G('f', inner_radius), G('f', spacing),
    G('f', min_range), G('f', min_ranged), G('f', max_range), G('f', f120), G('f', length),
    G('i', command), G('i', target), G('i', target_kind), GV('f', target_position),
    G('f', target_range), G('f', target_radius), G('i', idle_ms), G('f', calm),
    G('b', breaker_count), GV('i', breakers)
};

/* A group whose units all left lives until its next turn, which only frees it:
 * it is not saved. */
static const ps2_group_t *used_group(const ps2_live_world_t *w, const ps2_group_t *g) {
    while(g != &w->group_sentinel && g->count < 1)
        g = g->next;
    return g;
}

static int any_group(const codec_t *c) {
    const ps2_live_world_t *w = c->w;
    if(used_group(w, w->group_sentinel.next) != &w->group_sentinel)
        return 1;
    for(int32_t i = 0; i < IDS; ++i)
        if(has(c->saved, i) && w->registry.objects[i] != NULL &&
           w->registry.objects[i]->f58 != NULL)
            return 1;
    return 0;
}

static int valid_group(const codec_t *c, const ps2_group_saved_t *g) {
    const ps2_group_t *s = &g->state;
    for(size_t i = 0; i < COUNT(group_members); ++i)
        for(unsigned k = 0; k < group_members[i].count && group_members[i].kind == 'f'; ++k) {
            float value;
            memcpy(&value, (const uint8_t *)s + group_members[i].offset + 4u * k, 4);
            if(!isfinite(value))
                return 0;
        }
    for(int k = 0; k < 3; k += 2) {
        const float limit = k == 2 ? (float)c->info->height : (float)c->info->width;
        if(!(s->position[k] >= 0.0f && s->position[k] <= limit))
            return 0;
        for(int32_t i = 0; i < g->point_count; ++i)
            if(!(g->points[i][k] >= 0.0f && g->points[i][k] <= limit))
                return 0;
    }
    return s->id >= 0 && s->player >= 0 && s->player < c->info->players && s->type >= 0 &&
           s->type <= 8 && s->breaker_count >= 0 && s->breaker_count <= 4 && s->spacing > 0.0f &&
           s->sibling_count <= PS2_GROUP_SPLIT && s->target >= -1 && s->target < IDS;
}

/* Units that go together, and those that may cross each other. */
static void groups(codec_t *c) {
    ps2_live_world_t *w = c->w;
    const ps2_group_t *next = c->mode == WRITE ? used_group(w, w->group_sentinel.next) : NULL;
    ps2_group_saved_t *g = malloc(sizeof *g);
    uint32_t *prev = NULL;
    int32_t id = 0, number;
    if(g == NULL) {
        (void)fail(c, "no memory for the saved game");
        return;
    }
    number = (int32_t)field(c, CTX(S_GROUP, 1), 'i',
                            c->mode == WRITE ? (uint32_t)w->group_view.next_id : 0, 0);
    if(c->mode == READ && w != NULL)
        w->group_view.next_id = number;
    number = (int32_t)field(c, CTX(S_GROUP, 2), 'i',
                            c->mode == WRITE ? (uint32_t)w->group_view.order_number : 0, 0);
    if(c->mode == READ && w != NULL)
        w->group_view.order_number = number;
    while(!c->bad && flag(c, S_GROUP, 0, 0, c->mode == WRITE && next != &w->group_sentinel)) {
        memset(g, 0, sizeof *g);
        if(c->mode == WRITE) {
            if(ps2_group_save(next, &w->group_view, g) < 0)
                (void)fail(c, "a group of units could not be saved");
            next = used_group(w, next->next);
        }
        record(c, S_GROUP, group_members, COUNT(group_members), &g->state, prev);
        prev = previous(c, S_GROUP, 0);
        if(g->state.count < 1 || g->state.count > PS2_GROUP_MAX_MEMBERS ||
           g->state.sibling_count < 0 || g->state.sibling_count > PS2_GROUP_SPLIT) {
            (void)fail(c, "a saved group is not valid");
            break;
        }
        for(int i = 0; i < g->state.count; ++i) {
            g->ids[i] = within(c, S_GROUP, 100, g->ids[i], i > 0 ? g->ids[i - 1] + 1 : 0, 0,
                               IDS - 1);
            g->retries[i] = within(c, S_GROUP, 101, g->retries[i], 0, 0, 0xC);
            if(!c->bad && !has(c->saved, g->ids[i]))
                (void)fail(c, "a saved group is not valid");
        }
        for(int i = 0; i < g->state.sibling_count; ++i)
            g->siblings[i] = (int32_t)field(c, CTX(S_GROUP, 102), 'i', (uint32_t)g->siblings[i],
                                            (uint32_t)g->state.id);
        g->formation = within(c, S_GROUP, 103, g->formation, 1, -1, 8);
        g->point_count = within(c, S_GROUP, 104, g->point_count, 2, 0, PS2_GROUP_SAVED_POINTS);
        if(g->point_count > 0) {
            g->point = within(c, S_GROUP, 105, g->point, 1, 0, PS2_GROUP_SAVED_POINTS);
            g->target = within(c, S_GROUP, 106, g->target, -1, -1, IDS - 1);
            g->route_flags = (uint32_t)within(c, S_GROUP, 107, (int32_t)g->route_flags, 2, 0, 7);
            store_word((uint8_t *)&g->range, 4,
                       field(c, CTX(S_GROUP, 108), 'f', load_word((uint8_t *)&g->range, 4), 0));
        }
        for(int i = 0; i < g->point_count && !c->bad; ++i)
            for(unsigned k = 0; k < 3; ++k) {
                uint8_t *at = (uint8_t *)&g->points[i][k];
                store_word(at, 4, field(c, CTX(S_GROUP, 109 + k), 'f', load_word(at, 4), 0));
            }
        if(!c->bad && (!isfinite(g->range) || g->point > g->point_count || !valid_group(c, g)))
            (void)fail(c, "a saved group is not valid");
        if(!c->bad && c->mode == READ && w != NULL && ps2_group_load(&w->group_view, g) < 0)
            (void)fail(c, "a saved group could not be loaded");
    }
    free(g);
    while(!c->bad) {
        ps2_object_t *o = NULL;
        int32_t count = 0;
        if(c->mode == WRITE) {
            for(; id < IDS; ++id) {
                o = has(c->saved, id) ? w->registry.objects[id] : NULL;
                if(o != NULL && o->f58 != NULL)
                    break;
            }
            count = o != NULL && id < IDS ? o->f5C : 0;
        }
        id = (int32_t)field(c, CTX(S_GROUP, 112), 'i', (uint32_t)(id < IDS ? id : -1), 0);
        if(id < 0)
            return;
        count = within(c, S_GROUP, 113, count, 4, 0, INT16_MAX);
        if(id >= IDS || !has(c->saved, id))
            (void)fail(c, "a saved group is not valid");
        if(c->bad)
            return;
        if(c->mode == READ && w != NULL) {
            o = w->registry.objects[id];
            if(o == NULL || ps2_func_26A420(o) < 0)
                (void)fail(c, "a saved group could not be loaded");
        }
        for(int32_t i = 0; i < count && !c->bad; ++i) {
            const int32_t other = within(c, S_GROUP, 114,
                                         c->mode == WRITE ? ((const int32_t *)o->f58)[i] : 0, id,
                                         0, IDS - 1);
            if(c->mode == READ && w != NULL && !c->bad && ps2_func_26A300(o, other) < 0)
                (void)fail(c, "a saved group could not be loaded");
        }
        ++id;
    }
}

static int any_ai_units(const codec_t *c) {
    for(int p = 0; p < c->info->players && p < PS2_SCN_MAX_PLAYERS; ++p)
        if(c->w->ai_players[p] != NULL && c->w->ai_players[p]->units != NULL)
            return 1;
    return 0;
}

static void ai_walk(codec_t *c, ps2_ai_walk_t *walk) {
    uint8_t *part[4] = {&walk->from_x, &walk->from_y, &walk->to_x, &walk->to_y};
    for(int i = 0; i < 4; ++i)
        *part[i] = (uint8_t)within(c, S_AI_UNITS, 10 + (i & 1), *part[i], 0, 0,
                                   ((i & 1) == 0 ? c->info->width : c->info->height) - 1);
}

static void ai_group(codec_t *c, ps2_ai_group_t *g) {
    float *last[2] = {&g->last_x, &g->last_y};
    g->type = (uint8_t)within(c, S_AI_UNITS, 20, g->type, 100, 100, 0x6D);
    g->state = (uint8_t)within(c, S_AI_UNITS, 21, g->state, 1, 0, PS2_AI_BRING);
    g->tries = (uint8_t)within(c, S_AI_UNITS, 22, g->tries, 0, 0, 255);
    g->blocked = (uint8_t)flag(c, S_AI_UNITS, 23, 0, g->blocked);
    g->count = (int16_t)within(c, S_AI_UNITS, 24, g->count, 1, 1, PS2_AI_GROUP_MEMBERS);
    ai_walk(c, &g->walk);
    g->target = within(c, S_AI_UNITS, 25, g->target, -1, -1, IDS - 1);
    g->skipped = within(c, S_AI_UNITS, 26, g->skipped, -1, -1, IDS - 1);
    g->skipped_ms = field(c, CTX(S_AI_UNITS, 27), 't', g->skipped_ms, 0);
    g->since = field(c, CTX(S_AI_UNITS, 28), 't', g->since, 0);
    g->when = field(c, CTX(S_AI_UNITS, 29), 't', g->when, 0);
    for(int i = 0; i < 2 && !c->bad; ++i) {
        const float limit = (float)(i == 0 ? c->info->width : c->info->height);
        store_word((uint8_t *)last[i], 4,
                   field(c, CTX(S_AI_UNITS, 30 + i), 'f', load_word((uint8_t *)last[i], 4), 0));
        if(!(*last[i] >= -1.0f && *last[i] <= limit))
            (void)fail(c, "a saved group of a computer is not valid");
    }
    for(int i = 0; i < g->count && !c->bad; ++i)
        g->ids[i] = (int16_t)within(c, S_AI_UNITS, 32, g->ids[i], i > 0 ? g->ids[i - 1] + 1 : 0, 0,
                                    IDS - 1);
}

static void ai_picks(codec_t *c, ps2_ai_units_t *u, int checking) {
    const int32_t count = within(c, S_AI_UNITS, 36, u->pick_count, 0, 0, IDS);
    int32_t last = -1;
    if(c->mode == READ && !checking && count > u->pick_capacity) {
        ps2_ai_pick_t *picks = realloc(u->picks, (size_t)count * sizeof *picks);
        if(picks == NULL) {
            (void)fail(c, "no memory for the saved game");
            return;
        }
        u->picks = picks;
        u->pick_capacity = count;
    }
    for(int32_t i = 0; i < count && !c->bad; ++i) {
        ps2_ai_pick_t none = {0}, *at = checking ? &none : &u->picks[i];
        const int32_t id = c->mode != READ ? at->id : 0;
        at->id = (int16_t)(last + 1 + within(c, S_AI_UNITS, 37, id - last - 1, 0, 0, IDS - 2 - last));
        at->times = (uint8_t)within(c, S_AI_UNITS, 38, at->times, 1, 0, 255);
        last = at->id;
    }
    if(c->mode == READ && !checking)
        u->pick_count = c->bad ? 0 : count;
}

static void ai_sightings(codec_t *c, ps2_ai_units_t *u, int checking) {
    const int32_t count = within(c, S_AI_UNITS, 39, u->sighting_count, 0, 0, PS2_AI_SIGHTINGS);
    int32_t last = -1;
    uint32_t when = 0;
    if(c->mode == READ && !checking && count > u->sighting_capacity) {
        ps2_ai_sighting_t *all = realloc(u->sightings, (size_t)count * sizeof *all);
        if(all == NULL) {
            (void)fail(c, "no memory for the saved game");
            return;
        }
        u->sightings = all;
        u->sighting_capacity = count;
    }
    for(int32_t i = 0; i < count && !c->bad; ++i) {
        ps2_ai_sighting_t none = {0}, *at = checking ? &none : &u->sightings[i];
        const int32_t id = c->mode != READ ? at->id : 0;
        at->id = (int16_t)(last + 1 + within(c, S_AI_UNITS, 40, id - last - 1, 0, 0, IDS - 2 - last));
        at->master = (int16_t)within(c, S_AI_UNITS, 41, at->master, 0, 0, INT16_MAX);
        at->player = (uint8_t)within(c, S_AI_UNITS, 42, at->player, 1, 1, c->info->players - 1);
        at->x = (uint8_t)within(c, S_AI_UNITS, 43, at->x, 0, 0, c->info->width - 1);
        at->y = (uint8_t)within(c, S_AI_UNITS, 44, at->y, 0, 0, c->info->height - 1);
        at->counted = (uint8_t)flag(c, S_AI_UNITS, 45, 1, at->counted);
        when = at->when = field(c, CTX(S_AI_UNITS, 46), 't', at->when, when);
        last = at->id;
    }
    if(c->mode == READ && !checking)
        u->sighting_count = c->bad ? 0 : count;
    u->recounted_ms = field(c, CTX(S_AI_UNITS, 47), 't', u->recounted_ms, 0);
    u->looked = (uint8_t)flag(c, S_AI_UNITS, 48, 1, u->looked);
    u->renewed_ms = field(c, CTX(S_AI_UNITS, 49), 't', u->renewed_ms, 0);
}

static void ai_killers(codec_t *c, ps2_ai_units_t *u, int checking) {
    const int32_t count = within(c, S_AI_UNITS, 50, u->killer_count, 0, 0, PS2_AI_KILLERS);
    if(c->mode == READ && !checking && count > u->killer_capacity) {
        ps2_ai_killer_t *all = realloc(u->killers, (size_t)count * sizeof *all);
        if(all == NULL) {
            (void)fail(c, "no memory for the saved game");
            return;
        }
        u->killers = all;
        u->killer_capacity = count;
    }
    for(int32_t i = 0; i < count && !c->bad; ++i) {
        ps2_ai_killer_t none = {0}, *at = checking ? &none : &u->killers[i];
        at->id = (int16_t)within(c, S_AI_UNITS, 51, at->id, 0, 0, IDS - 1);
        at->player = (uint8_t)within(c, S_AI_UNITS, 52, at->player, 1, 1, c->info->players - 1);
        at->x = (uint8_t)within(c, S_AI_UNITS, 53, at->x, 0, 0, c->info->width - 1);
        at->y = (uint8_t)within(c, S_AI_UNITS, 54, at->y, 0, 0, c->info->height - 1);
        at->radius = (uint8_t)within(c, S_AI_UNITS, 55, at->radius, 4, 4, 255);
        at->when = field(c, CTX(S_AI_UNITS, 56), 't', at->when, 0);
    }
    if(c->mode == READ && !checking)
        u->killer_count = c->bad ? 0 : count;
}

/* What the computers do with groups of units: ps2_ai_units.h. */
static void ai_units(codec_t *c) {
    for(int p = 0; p < c->info->players && p < PS2_SCN_MAX_PLAYERS && !c->bad; ++p) {
        ps2_ai_player_t *ai = c->w != NULL ? c->w->ai_players[p] : NULL;
        ps2_ai_units_t *u = ai != NULL ? ai->units : NULL, blank = {0};
        const size_t bytes = ((size_t)c->info->width * (size_t)c->info->height + 3) / 4;
        int32_t groups;
        uint32_t previous_word = 0;
        if(!flag(c, S_AI_UNITS, 0, 0, c->mode == WRITE && u != NULL))
            continue;
        if(c->w != NULL && (u == NULL || u->mark_bytes != bytes)) {
            (void)fail(c, "the computer players are not the same");
            return;
        }
        if(u == NULL)
            u = &blank; /* only checking */
        u->rest_ms = field(c, CTX(S_AI_UNITS, 1), 't', u->rest_ms, 0);
        for(int i = 0; i < 16; ++i)
            u->visits[i] = (uint8_t)within(c, S_AI_UNITS, 2, u->visits[i], 0, 0, 255);
        u->civil_count = within(c, S_AI_UNITS, 3, u->civil_count, 0, 0, PS2_AI_CIVIL_EXPLORERS);
        for(int32_t i = 0; i < u->civil_count && !c->bad; ++i) {
            u->civil[i] = (int16_t)within(c, S_AI_UNITS, 4, u->civil[i], 0, 0, IDS - 1);
            ai_walk(c, &u->civil_walk[i]);
        }
        for(size_t i = 0; i < bytes && !c->bad; i += 4) {
            uint32_t word = 0;
            const size_t n = bytes - i < 4 ? bytes - i : 4;
            if(c->mode == WRITE)
                memcpy(&word, u->marks + i, n);
            previous_word = word = field(c, CTX(S_AI_UNITS, 5), 'i', word, previous_word);
            if(c->mode == READ && u->marks != NULL)
                memcpy(u->marks + i, &word, n);
        }
        groups = within(c, S_AI_UNITS, 6, u->group_count, 0, 0, IDS);
        if(c->mode == READ)
            u->group_count = 0;
        for(int32_t i = 0; i < groups && !c->bad; ++i) {
            ps2_ai_group_t spare = {0}, *g = &spare;
            if(c->mode == WRITE)
                g = &u->groups[i];
            else if(u != &blank && (g = ps2_ai_units_new_group(u, PS2_AI_GROUP_ATTACK)) == NULL) {
                (void)fail(c, "no memory for the saved game");
                return;
            }
            ai_group(c, g);
            if(c->info->rms.rules >= PS2_RULES_ATTACKERS)
                g->alone = (uint8_t)flag(c, S_AI_UNITS, 33, 0, g->alone);
        }
        if(c->info->rms.rules >= PS2_RULES_ATTACKERS) {
            u->grown_ms = field(c, CTX(S_AI_UNITS, 34), 't', u->grown_ms, 0);
            u->may_attack = (uint8_t)flag(c, S_AI_UNITS, 35, 0, u->may_attack);
            ai_picks(c, u, u == &blank);
        }
        if(c->info->rms.rules >= PS2_RULES_MINDS) {
            ai_sightings(c, u, u == &blank);
            ai_killers(c, u, u == &blank);
        }
    }
}

static int any_ai_ship(const codec_t *c) {
    for(int p = 0; p < c->info->players && p < PS2_SCN_MAX_PLAYERS; ++p) {
        const ps2_ai_units_t *u = c->w->ai_players[p] != NULL ? c->w->ai_players[p]->units : NULL;
        for(int32_t i = 0; u != NULL && i < u->group_count; ++i)
            if(u->groups[i].ship >= 0)
                return 1;
    }
    return 0;
}

/* The groups of the computers that have a transport, after ai_units. */
static void ai_ships(codec_t *c) {
    for(int p = 0; p < c->info->players && p < PS2_SCN_MAX_PLAYERS && !c->bad; ++p) {
        ps2_ai_player_t *ai = c->w != NULL ? c->w->ai_players[p] : NULL;
        ps2_ai_units_t *u = ai != NULL ? ai->units : NULL;
        int32_t count = 0, group = -1;
        for(int32_t i = 0; c->mode == WRITE && u != NULL && i < u->group_count; ++i)
            count += u->groups[i].ship >= 0;
        count = within(c, S_AI_SHIPS, 0, count, 0, 0, IDS);
        for(int32_t i = 0; i < count && !c->bad; ++i) {
            int32_t ship = 0;
            ++group;
            if(c->mode == WRITE) {
                while(u->groups[group].ship < 0)
                    ++group;
                ship = u->groups[group].ship;
            }
            group = within(c, S_AI_SHIPS, 1, group, 0, 0, IDS);
            ship = within(c, S_AI_SHIPS, 2, ship, 0, 0, IDS - 1);
            if(c->mode != READ || c->w == NULL || c->bad)
                continue;
            if(u == NULL || group >= u->group_count)
                (void)fail(c, "a saved transport of a computer is not valid");
            else
                u->groups[group].ship = (int16_t)ship;
        }
    }
}

static int any_ai_site(const codec_t *c) {
    for(int p = 0; p < c->info->players && p < PS2_SCN_MAX_PLAYERS; ++p) {
        const ps2_ai_player_t *ai = c->w->ai_players[p];
        if(ai != NULL && ai->sites != NULL &&
           (ai->sites->place[0].state != 0 || ai->sites->fight[0].used != 0 ||
            ai->sites->danger[0].used != 0))
            return 1;
    }
    return 0;
}

/* ps2_ai_site.h. Both lists fill from the start and lose nothing. */
static void ai_sites(codec_t *c) {
    for(int p = 0; p < c->info->players && p < PS2_SCN_MAX_PLAYERS && !c->bad; ++p) {
        ps2_ai_player_t *ai = c->w != NULL ? c->w->ai_players[p] : NULL;
        ps2_ai_sites_t *s = ai != NULL ? ai->sites : NULL;
        ps2_ai_place_t place = {0};
        ps2_ai_fight_t fight = {0};
        ps2_ai_danger_t danger = {0};
        int32_t places = 0, fights = 0, dangers = 0;
        while(c->mode == WRITE && s != NULL && places < PS2_AI_PLACES && s->place[places].state != 0)
            ++places;
        while(c->mode == WRITE && s != NULL && fights < PS2_AI_FIGHTS && s->fight[fights].used)
            ++fights;
        while(c->mode == WRITE && s != NULL && dangers < PS2_AI_DANGERS && s->danger[dangers].used)
            ++dangers;
        places = within(c, S_AI_SITES, 0, places, 0, 0, PS2_AI_PLACES);
        fights = within(c, S_AI_SITES, 1, fights, 0, 0, PS2_AI_FIGHTS);
        dangers = within(c, S_AI_SITES, 12, dangers, 0, 0, PS2_AI_DANGERS);
        if(c->bad || (c->w != NULL && s == NULL && places + fights + dangers > 0)) {
            (void)fail(c, "a computer that builds is not the same");
            return;
        }
        if(c->mode == READ && s != NULL)
            memset(s, 0, sizeof *s);
        for(int32_t i = 0; i < places && !c->bad; ++i) {
            if(c->mode == WRITE)
                place = s->place[i];
            place.state = (uint8_t)within(c, S_AI_SITES, 2, place.state, PS2_AI_PLACE_BUILT,
                                          PS2_AI_PLACE_BUILT, PS2_AI_PLACE_FAILED);
            place.master = (int16_t)within(c, S_AI_SITES, 3, place.master, 0, 0, 1000);
            place.x = (uint8_t)within(c, S_AI_SITES, 4, place.x, 0, 0, c->info->width);
            place.y = (uint8_t)within(c, S_AI_SITES, 5, place.y, 0, 0, c->info->height);
            if(c->mode == READ && s != NULL)
                s->place[i] = place;
        }
        for(int32_t i = 0; i < fights && !c->bad; ++i) {
            if(c->mode == WRITE)
                fight = s->fight[i];
            fight.used = 1;
            fight.x0 = (uint8_t)within(c, S_AI_SITES, 6, fight.x0, 0, 0, c->info->width - 1);
            fight.y0 = (uint8_t)within(c, S_AI_SITES, 7, fight.y0, 0, 0, c->info->height - 1);
            fight.x1 = (uint8_t)within(c, S_AI_SITES, 8, fight.x1, fight.x0, 0, c->info->width - 1);
            fight.y1 = (uint8_t)within(c, S_AI_SITES, 9, fight.y1, fight.y0, 0, c->info->height - 1);
            fight.against = (uint8_t)within(c, S_AI_SITES, 10, fight.against, 0, 0,
                                            PS2_SCN_MAX_PLAYERS - 1);
            fight.when = field(c, CTX(S_AI_SITES, 11), 't', fight.when, 0);
            if(c->mode == READ && s != NULL)
                s->fight[i] = fight;
        }
        for(int32_t i = 0; i < dangers && !c->bad; ++i) {
            if(c->mode == WRITE)
                danger = s->danger[i];
            danger.used = 1;
            danger.x = (uint8_t)within(c, S_AI_SITES, 13, danger.x, 0, 0, c->info->width - 1);
            danger.y = (uint8_t)within(c, S_AI_SITES, 14, danger.y, 0, 0, c->info->height - 1);
            danger.when = field(c, CTX(S_AI_SITES, 15), 't', danger.when, 0);
            if(c->mode == READ && s != NULL)
                s->danger[i] = danger;
        }
    }
}

static int any_ai_plan(const codec_t *c) {
    for(int p = 0; p < c->info->players && p < PS2_SCN_MAX_PLAYERS; ++p) {
        const ps2_ai_player_t *ai = c->w->ai_players[p];
        if(ai != NULL && ai->plan != NULL && ai->plan->last_uid != 0)
            return 1;
    }
    return 0;
}

/* ps2_ai_plan.h. */
static void ai_plans(codec_t *c) {
    for(int p = 0; p < c->info->players && p < PS2_SCN_MAX_PLAYERS && !c->bad; ++p) {
        ps2_ai_player_t *ai = c->w != NULL ? c->w->ai_players[p] : NULL;
        ps2_ai_plan_t *plan = ai != NULL ? ai->plan : NULL;
        ps2_ai_plan_item_t item = {0};
        struct { int32_t looking, mine; float middle[2]; } now = {0};
        int32_t last = 0, count = 0, wonder = 0;
        if(c->mode == WRITE && plan != NULL) {
            now.looking = plan->looking;
            now.mine = plan->mine;
            memcpy(now.middle, plan->middle, sizeof now.middle);
            last = plan->last_uid;
            count = plan->count;
            wonder = plan->wonder;
        }
        last = within(c, S_AI_PLAN, 0, last, 0, 0, INT32_MAX);
        count = within(c, S_AI_PLAN, 1, count, 0, 0, PS2_AI_PLAN_ITEMS);
        wonder = flag(c, S_AI_PLAN, 2, 0, wonder);
        now.looking = within(c, S_AI_PLAN, 9, now.looking, 0, 0, INT32_MAX);
        if(now.looking) {
            now.mine = within(c, S_AI_PLAN, 10, now.mine, -1, -1, 3);
            for(int k = 0; k < 2; ++k)
                store_word((uint8_t *)&now.middle[k], 4,
                           field(c, CTX(S_AI_PLAN, 11), 'f',
                                 load_word((const uint8_t *)&now.middle[k], 4), 0));
            if(!c->bad && !(now.middle[0] >= 0.0f && now.middle[0] <= 512.0f &&
                            now.middle[1] >= 0.0f && now.middle[1] <= 512.0f))
                (void)fail(c, "a saved place is not valid");
        }
        if(c->bad || (c->w != NULL && plan == NULL && last != 0)) {
            (void)fail(c, "a computer that plans is not the same");
            return;
        }
        if(c->mode == READ && plan != NULL) {
            ps2_ai_site_end(plan->search);
            memset(plan, 0, sizeof *plan);
            plan->looking = now.looking;
            plan->mine = now.mine;
            memcpy(plan->middle, now.middle, sizeof now.middle);
            plan->last_uid = last;
            plan->count = count;
            plan->wonder = (uint8_t)wonder;
        }
        for(int32_t i = 0; i < count && !c->bad; ++i) {
            if(c->mode == WRITE)
                item = plan->item[i];
            item.uid = within(c, S_AI_PLAN, 3, item.uid, 1, 1, INT32_MAX);
            item.attempts = within(c, S_AI_PLAN, 4, item.attempts, 0, INT32_MIN, INT32_MAX);
            item.type = (int16_t)within(c, S_AI_PLAN, 5, item.type, 0, 0, 1000);
            item.skip = (uint8_t)flag(c, S_AI_PLAN, 6, 0, item.skip);
            item.going = (uint8_t)flag(c, S_AI_PLAN, 7, 0, item.going);
            item.forward = (uint8_t)flag(c, S_AI_PLAN, 8, 0, item.forward);
            if(c->mode == READ && plan != NULL)
                plan->item[i] = item;
        }
    }
}

/* The time limit and the count of whoever holds every relic. Everything else
 * about the victory comes with the mission or is worked out again. */
static void victory(codec_t *c) {
    ps2_live_victory_t *v = &(c->w != NULL ? c->w : c->spare_world)->victory;
    float *value = &v->time_left;
    for(int i = 0; i <= c->info->players && !c->bad; ++i) {
        uint8_t *at = (uint8_t *)(i == 0 ? value : &v->relic_time[i - 1]);
        store_word(at, 4, field(c, CTX(S_VICTORY, i != 0), 'f', load_word(at, 4), 0));
        if(!(*(float *)(void *)at >= -1.0f && *(float *)(void *)at <= 100000.0f))
            (void)fail(c, "a saved time is not valid");
    }
    for(int i = 0; i < 2 && !c->bad; ++i) {
        v->time_notice[i] = (uint8_t)flag(c, S_VICTORY, 2, 0, v->time_notice[i]);
        v->relic_notice[i] = (uint8_t)flag(c, S_VICTORY, 3, 0, v->relic_notice[i]);
    }
}

static int any_victory(const codec_t *c) {
    const ps2_live_victory_t *v = &c->w->victory;
    for(int i = 0; i < c->info->players; ++i)
        if(v->relic_time[i] != -1.0f)
            return 1;
    return v->mode == PS2_LIVE_VICTORY_TIME || v->relic_notice[0] || v->relic_notice[1];
}

/* The computers' scripts: tributes, taunts, strategic numbers, walls. */
static int any_script(const codec_t *c) {
    for(int p = 0; p < c->info->players; ++p)
        if(c->w->ai_players[p] != NULL && c->w->ai_players[p]->script != NULL)
            return 1;
    return 0;
}

static void script(codec_t *c, ps2_ai_script_t *s, ps2_ai_script_state_t *before) {
    ps2_ai_script_state_t *now = &s->state;
    const unsigned words = offsetof(ps2_ai_script_state_t, taunt) / 4u;
    for(unsigned i = 0; i < words; ++i) {
        int32_t *at = (int32_t *)(void *)now + i;
        *at = whole(c, S_SCRIPT, 1 + i, *at, ((int32_t *)(void *)before)[i]);
    }
    for(size_t i = words * 4u; i < sizeof *now; ++i)
        ((uint8_t *)now)[i] = (uint8_t)TREE(c, CTX(S_SCRIPT, 1 + words), 8, ((uint8_t *)now)[i]);
    if(!c->bad && !ps2_ai_script_valid(now)) {
        (void)fail(c, "a computer's memory is not valid");
        return;
    }
    *before = *now;
    for(int k = 0; k < PS2_AI_WALLS && !c->bad; ++k) {
        ps2_ai_wall_segment_t last = {0};
        if(c->mode == READ) {
            free(s->segments[k]);
            s->segments[k] = now->wall[k].count > 0 ?
                calloc((size_t)now->wall[k].count, sizeof *s->segments[k]) : NULL;
            if(now->wall[k].count > 0 && s->segments[k] == NULL) {
                (void)fail(c, "no memory for a perimeter");
                return;
            }
        }
        for(int i = 0; i < now->wall[k].count && !c->bad; ++i) {
            ps2_ai_wall_segment_t *g = &s->segments[k][i];
            int16_t *at[4] = {&g->x1, &g->y1, &g->x2, &g->y2};
            const int16_t was[4] = {last.x2, last.y2, last.x2, last.y2};
            const unsigned base = words + 2u;
            int dx, dy;
            for(unsigned j = 0; j < 4; ++j)
                *at[j] = (int16_t)within(c, S_SCRIPT, base + j, *at[j], was[j], 0,
                                         (j & 1u ? c->info->height : c->info->width) - 1);
            dx = abs(g->x2 - g->x1);
            dy = abs(g->y2 - g->y1);
            g->length = (int16_t)within(c, S_SCRIPT, base + 4, g->length, (dx > dy ? dx : dy) + 1,
                                        1, 400);
            g->unseen = (int16_t)within(c, S_SCRIPT, base + 5, g->unseen, g->length, 0, 400);
            g->missing = (int16_t)within(c, S_SCRIPT, base + 6, g->missing, 0, 0, 400);
            g->master = (int16_t)within(c, S_SCRIPT, base + 7, g->master, -1, -1, 1000);
            g->natural = (uint8_t)flag(c, S_SCRIPT, base + 8, 0, g->natural);
            g->gates = (uint8_t)within(c, S_SCRIPT, base + 9, g->gates, 0, 0, 255);
            last = *g;
        }
    }
}

/* What each villager was sent for and has brought. */
static void tasks(codec_t *c, ps2_ai_script_t *s, unsigned base) {
    int32_t last = 0;
    if(c->info->rms.rules < PS2_RULES_NUMBERS || c->bad)
        return;
    s->task_count = within(c, S_SCRIPT, base, s->task_count, 0, 0, PS2_AI_TASKS);
    for(int i = 0; i < s->task_count && !c->bad; ++i) {
        ps2_ai_task_t *t = &s->tasks[i];
        last = t->id = whole(c, S_SCRIPT, base + 1, t->id, last);
        t->kind = within(c, S_SCRIPT, base + 2, t->kind, 0, 0, 3);
        t->brought = within(c, S_SCRIPT, base + 3, t->brought, 0, 0, 2000000);
    }
}

static void scripts(codec_t *c) {
    ps2_ai_script_state_t *before = calloc(1, sizeof *before);
    ps2_ai_script_t *spare = calloc(1, sizeof *spare);
    if(before == NULL || spare == NULL)
        (void)fail(c, "no memory for the computers' scripts");
    for(int p = 0; p < c->info->players && !c->bad; ++p) {
        ps2_ai_player_t *ai = c->w != NULL ? c->w->ai_players[p] : NULL;
        ps2_ai_script_t *s = c->w == NULL ? spare : ai != NULL ? ai->script : NULL;
        if(!flag(c, S_SCRIPT, 0, 0, c->mode == WRITE && s != NULL))
            continue;
        if(s == NULL)
            (void)fail(c, "a computer's memory has no computer");
        else
        {
            script(c, s, before);
            tasks(c, s, offsetof(ps2_ai_script_state_t, taunt) / 4u + 12u);
        }
    }
    if(spare != NULL)
        for(int k = 0; k < PS2_AI_WALLS; ++k)
            free(spare->segments[k]);
    free(spare);
    free(before);
}

/* An objective changed and the player has read them already; without the mark
 * they are still to be read. */
static int objectives_read(const codec_t *c) {
    return c->w->objectives_changed == 0 && ps2_triggers_objective_touched(c->w);
}

/* What is remembered of a lost object under the fog (type 25, 1A9F40): whose it
 * was and what it was. 1AA560 works +80 out again. */
static int any_ghost(const codec_t *c) {
    for(int32_t i = 0; i < IDS; ++i)
        if(kept(c->w->registry.objects[i]) && c->w->registry.objects[i]->pool_type == 0x19)
            return 1;
    return 0;
}

static void ghosts(codec_t *c) {
    ps2_live_world_t *w = c->w;
    int32_t id = 0;
    for(;; ++id) {
        ps2_object_t *o = NULL;
        int32_t owner, master;
        int has_master, has_source;
        if(c->mode == WRITE)
            while(id < IDS && !(kept(w->registry.objects[id]) &&
                                w->registry.objects[id]->pool_type == 0x19))
                ++id;
        id = whole(c, S_GHOST, 0, id < IDS ? id : -1, -1);
        if(c->bad || id < 0)
            return;
        o = id >= IDS ? NULL : w != NULL ? w->registry.objects[id] : c->spare_object;
        if(o == NULL || (w != NULL && o->pool_type != 0x19)) {
            (void)fail(c, "a saved memory is not valid");
            return;
        }
        has_master = flag(c, S_GHOST, 1, 0, o->ghost_master != NULL);
        if(!has_master)
            continue; /* it is being put away */
        owner = within(c, S_GHOST, 2, o->ghost_owner, 2, 0, c->info->players - 1);
        master = within(c, S_GHOST, 3, c->mode == WRITE ? o->ghost_master->id : 0, 0, 0,
                        PS2_OBJECT_MASTER_LIMIT - 1);
        o->ghost_id = (int16_t)within(c, S_GHOST, 4, o->ghost_id, -1, -1, IDS - 1);
        has_source = flag(c, S_GHOST, 5, 0, c->mode == WRITE && o->ghost_source != NULL &&
                                              o->ghost_id >= 0 &&
                                              w->registry.objects[o->ghost_id] == o->ghost_source);
        o->ghost_f84 = field(c, CTX(S_GHOST, 6), 'i', o->ghost_f84, 0);
        o->ghost_f88 = (uint8_t)field(c, CTX(S_GHOST, 7), 'b', o->ghost_f88, 0);
        o->ghost_f89 = (uint8_t)field(c, CTX(S_GHOST, 8), 'b', o->ghost_f89, 0);
        o->ghost_f8A = (uint8_t)field(c, CTX(S_GHOST, 9), 'b', o->ghost_f8A, 0);
        o->ghost_f8B = (uint8_t)field(c, CTX(S_GHOST, 10), 'b', o->ghost_f8B, 0);
        if(c->mode == READ && w != NULL && !c->bad) {
            o->ghost_owner = (int16_t)owner;
            o->ghost_master = w->players[owner].master[master];
            o->ghost_color = w->players[owner].color;
            o->ghost_source = has_source && o->ghost_id >= 0
                                  ? w->registry.objects[o->ghost_id] : NULL;
            if(o->ghost_master == NULL)
                (void)fail(c, "a saved memory is not valid");
        }
    }
}

/* What the computers were told and when they last made room; a while later it
 * says nothing any more. */
static int recent_notice(const ps2_live_world_t *w, uint32_t when) {
    return when != 0 && w->world_time_ms - when < 3000u;
}

static int any_notice(const codec_t *c) {
    int n = c->w->ai_notices.count;
    for(int p = 0; p < PS2_AI_NOTICE_PLAYERS; ++p)
        n += recent_notice(c->w, c->w->ai_notices.exit_ms[p]) +
             recent_notice(c->w, c->w->ai_notices.beach_ms[p]);
    return n > 0;
}

static void notices(codec_t *c) {
    ps2_live_world_t *w = c->w;
    int32_t count = within(c, S_AI_NOTICE, 0, w != NULL ? w->ai_notices.count : 0, 0, 0,
                           PS2_AI_NOTICES);
    for(int32_t i = 0; i < count && !c->bad; ++i) {
        ps2_ai_notice_t one = c->mode == WRITE ? w->ai_notices.waiting[i] : (ps2_ai_notice_t){0};
        one.event = (int16_t)within(c, S_AI_NOTICE, 1, one.event, 0x68, 0, 0x400);
        one.object = (int16_t)within(c, S_AI_NOTICE, 2, one.object, 0, 0, IDS - 1);
        one.player = (int16_t)within(c, S_AI_NOTICE, 3, one.player, 0, 0,
                                     PS2_AI_NOTICE_PLAYERS - 1);
        if(c->mode == READ && w != NULL)
            w->ai_notices.waiting[i] = one;
    }
    if(c->mode == READ && w != NULL)
        w->ai_notices.count = c->bad ? 0 : count;
    for(int p = 0; p < 2 * PS2_AI_NOTICE_PLAYERS && !c->bad; ++p) {
        uint32_t *at = w == NULL ? NULL : p < PS2_AI_NOTICE_PLAYERS ? &w->ai_notices.exit_ms[p]
                                 : &w->ai_notices.beach_ms[p - PS2_AI_NOTICE_PLAYERS];
        uint32_t when = c->mode == WRITE && recent_notice(w, *at) ? *at : 0;
        when = field(c, CTX(S_AI_NOTICE, 4), 't', when, 0);
        if(c->mode == READ && at != NULL)
            *at = when;
    }
}

/* Games saved before did not say whose those were: they are forgotten. */
static void forget_ghosts(codec_t *c) {
    for(int32_t i = 0; i < IDS && !c->bad; ++i) {
        ps2_object_t *o = c->w->registry.objects[i];
        if(kept(o) && o->pool_type == 0x19 && o->state < 7 && o->ghost_color == NULL &&
           o->vtable->state7(o) < 0)
            (void)fail(c, "an object could not be removed");
    }
}

/* What flies: 1EBE80 writes the objects of the class 3C as any other (only the
 * trails, +62, are left out) and 1EBCC0 makes them again. As in 34E610, whom
 * it has already gone through (+7C) is forgotten and the way it hits (+80) is
 * that of its kind. */
static int flies(const codec_t *c, const ps2_object_t *o) {
    return o != NULL && o->master != NULL && o->pool_type == 0x3C && o->fCC != NULL &&
           o->x >= 0.0f && o->x < (float)c->info->width && o->y >= 0.0f &&
           o->y < (float)c->info->height;
}

static int any_arrow(const codec_t *c) {
    for(int32_t i = 0; i < IDS; ++i)
        if(flies(c, c->w->registry.objects[i]))
            return 1;
    return 0;
}

#define K(kind, name) M(ps2_action_state_t, kind, name)
static const member_t arrow_action_members[] = {
    K('f', missile_f64), K('f', missile_f68), K('f', missile_f6C), K('f', missile_f70),
    K('f', missile_f74), K('f', missile_f78)
};
static const member_t arrow_members[] = {
    O('f', missile_f100), O('b', missile_f106), O('b', missile_f107)
};

/* Its place in the lists of its player, from the first on: who acts before. */
static void arrow_place(codec_t *c, uint8_t *flying, int32_t p, unsigned k) {
    ps2_live_world_t *w = c->w;
    ps2_object_list_t *list = w == NULL ? NULL : k == 0 ? &w->players[p].objects :
        k == 1 ? &w->players[p].flag1_objects : &w->players[p].flag4_objects;
    int32_t last = -1;
    for(int32_t at = 0; !c->bad; ++at) {
        int32_t id = 0;
        if(c->mode == WRITE)
            while(at < list->count && !flies(c, list->items[at]))
                ++at;
        if(!flag(c, S_ARROW, 2, k, c->mode == WRITE && at < list->count))
            return;
        if(c->mode == WRITE)
            id = list->items[at]->id;
        at = within(c, S_ARROW, 3, at, last + 1, last + 1, 5000);
        id = within(c, S_ARROW, 4, id, 0, 0, IDS - 1);
        last = at;
        if(c->bad)
            return;
        if(!has(flying, id)) {
            (void)fail(c, "a saved arrow is not valid");
            return;
        }
        flying[id >> 3] &= (uint8_t)~(1u << (id & 7));
        if(c->mode == READ && w != NULL) {
            ps2_object_t *o = w->registry.objects[id];
            if(at > list->count || list->count >= list->capacity || o->owner != &w->players[p]) {
                (void)fail(c, "a saved list has a wrong object");
                return;
            }
            for(int32_t i = list->count++; i > at; --i) {
                list->items[i] = list->items[i - 1];
                list->items[i]->player_index = (int16_t)i;
            }
            list->items[at] = o;
            o->player_index = (int16_t)at;
        }
    }
}

static void arrows(codec_t *c) {
    ps2_live_world_t *w = c->w;
    uint8_t *flying = calloc(ID_BYTES, 1);
    int32_t master = -1, id = 0;
    const uint32_t random = ps2_random_get_state();
    if(flying == NULL) {
        (void)fail(c, "no memory for the saved game");
        return;
    }
    c->arrow = 1;
    for(int32_t before = -1; !c->bad; before = id++) {
        ps2_object_t *o;
        ps2_action_node_t *node;
        if(c->mode == WRITE)
            while(id < IDS && !flies(c, w->registry.objects[id]))
                ++id;
        if(!flag(c, S_ARROW, 0, 0, c->mode == WRITE && id < IDS))
            break;
        id = within(c, S_ARROW, 1, id, before + 1, before + 1, IDS - 1);
        if(c->bad)
            break;
        if(has(c->saved, id)) {
            (void)fail(c, "a saved arrow is not valid");
            break;
        }
        flying[id >> 3] |= (uint8_t)(1u << (id & 7));
        object(c, id, c->mode == WRITE ? w->registry.objects[id] : NULL, &master);
        if(c->bad)
            break;
        o = w != NULL ? w->registry.objects[id] : c->spare_object;
        record(c, S_ARROW + 1, arrow_members, COUNT(arrow_members), o, NULL);
        node = w != NULL ? o->fCC->head : NULL;
        for(unsigned n = 0; n < 200 && flag(c, S_ARROW, 5, n != 0, c->mode == WRITE && node != NULL);
            ++n) {
            if(c->mode == READ && w != NULL && node == NULL) {
                (void)fail(c, "a saved arrow is not valid");
                break;
            }
            record(c, S_ARROW + 2, arrow_action_members,
                   COUNT(arrow_action_members), node != NULL ? node->action : c->spare_action,
                   NULL);
            node = node != NULL ? node->next : NULL;
        }
        if(c->mode == READ && w != NULL && !c->bad)
            for(node = o->fCC->head; node != NULL; node = node->next)
                if(node->action->kind == 8)
                    node->action->missile_f80 = o->master->f12D;
        if(c->mode == READ && w != NULL && !c->bad &&
           (o->master->type != 0x3C || resolve_object(c, o) < 0))
            (void)fail(c, "a saved arrow is not valid");
    }
    c->arrow = 0;
    if(c->mode == READ && w != NULL)
        ps2_func_119858(random); /* its pictures have drawn some */
    for(int32_t p = 0; p < c->info->players && !c->bad; ++p)
        for(unsigned k = 0; k < 3; ++k)
            arrow_place(c, flying, p, k);
    free(flying);
}

/* The mark of what a game has that others do not, from the highest under
 * `below` to 0xA8: only what there is takes room. */
static uint32_t end_mark(codec_t *c, uint32_t below) {
    uint32_t mark = 0xA8;
    if(c->bad)
        return 0;
    if(c->mode == WRITE)
        mark = below > 0xB3 && any_arrow(c) ? 0xB3 :
               below > 0xB2 && any_notice(c) ? 0xB2 :
               below > 0xB1 && any_ai_plan(c) ? 0xB1 :
               below > 0xB0 && any_ghost(c) ? 0xB0 :
               below > 0xAF && any_ai_site(c) ? 0xAF :
               below > 0xAE && objectives_read(c) ? 0xAE :
               below > 0xAD && any_ai_ship(c) ? 0xAD :
               below > 0xAC && any_ai_units(c) ? 0xAC :
               below > 0xAB && any_script(c) ? 0xAB :
               below > 0xAA && c->w->region_table.count > 0 ? 0xAA :
               below > 0xA9 && any_group(c) ? 0xA9 : 0xA8;
    return TREE(c, CTX(S_END, 1), 8, mark);
}

/* What the market asks, once somebody has traded. */
static void market(codec_t *c) {
    ps2_live_world_t *w = c->w != NULL ? c->w : c->spare_world;
    int traded = 0;
    for(int i = 0; i < 3 && c->mode == WRITE; ++i)
        traded |= w->market_trades[i] != 0;
    if(!flag(c, S_MARKET, 0, 0, traded))
        return;
    for(int i = 0; i < 3 && !c->bad; ++i) {
        uint8_t *at = (uint8_t *)&w->market_price[i];
        w->market_trades[i] = (int32_t)field(c, CTX(S_MARKET, 1), 'i',
                                             (uint32_t)w->market_trades[i], 0);
        store_word(at, 4, field(c, CTX(S_MARKET, 2), 'f', load_word(at, 4), 0));
        if(!(w->market_price[i] >= 0.2f && w->market_price[i] <= 100.0f))
            (void)fail(c, "a saved price is not valid");
    }
}

/* Who wins with their allies: the diplomacy panel can change it. */
static void allied(codec_t *c) {
    ps2_live_world_t *w = c->w != NULL ? c->w : c->spare_world;
    for(unsigned p = 1; p < PS2_SCN_MAX_PLAYERS; ++p) {
        ps2_scn_player_t *player = w->session != NULL && w->session->world != NULL
                                       ? &w->session->world->player[p] : NULL;
        int on = flag(c, S_MARKET, 3, 0, player != NULL && player->fC58 != 0);
        if(player != NULL && c->mode == READ)
            player->fC58 = (uint8_t)on;
    }
}

static void hold_places(codec_t *c) {
    for(int32_t i = 0; i < IDS; ++i) {
        ps2_object_t *o = has(c->saved, i) ? c->w->registry.objects[i] : NULL;
        ps2_behavior_slot_t *slot = o != NULL ? o->fC8 : NULL;
        if(slot != NULL && slot->state != NULL) {
            slot->state->f154 = o->x;
            slot->state->f158 = o->y;
        }
    }
}

/* The shapes that objects see from (1CA7F0). They are numbered as they appear,
 * and a trebuchet that unfolds brings its own. */
static void regions(codec_t *c) {
    ps2_live_world_t *w = c->w;
    int32_t count = within(c, S_REGION, 0, c->mode == WRITE ? w->region_table.count : 0, 1, 1,
                           PS2_SCN_REGION_CAPACITY);
    for(int32_t i = 0; i < count && !c->bad; ++i) {
        uint8_t shape[4] = {0};
        if(c->mode == WRITE)
            memcpy(shape, &w->region_table.regions[i], sizeof shape);
        for(unsigned k = 0; k < 4; ++k)
            shape[k] = (uint8_t)within(c, S_REGION, 1 + k, shape[k], 2, 0, 15);
        if(c->mode == READ && w != NULL && !c->bad &&
           ps2_func_1CA7F0(&w->map_copy, &w->region_table, shape[0], shape[1], 0, 0,
                           shape[0] + shape[2], shape[1] + shape[3]) != i + 1)
            (void)fail(c, "a saved shape is not valid");
    }
    for(int32_t i = 0; i < IDS && !c->bad && c->mode == READ && w != NULL; ++i) {
        ps2_object_t *o = w->registry.objects[i];
        if(o != NULL && o->fC6 > 0 && o->master->type == GENIE_UNIT_BUILDING &&
           (c->info->rms.rules < PS2_RULES_MINDS ||
            (o->state <= 2 && !ps2_func_26AD20(o, 8))) &&
           ps2_object_mark_region(o, &w->region_table) < 0)
            (void)fail(c, "the ground of an object could not be loaded");
    }
}

static void body(codec_t *c) {
    ps2_live_world_t *w = c->w;
    size_t tiles = (size_t)c->info->width * (size_t)c->info->height;
    uint16_t *seen;
    int32_t master = -1;
    differing(c);
    if(c->mode == READ && w != NULL && !c->bad)
        remove_differing(c);
    if(!c->bad)
        states(c);
    if(!c->bad)
        effects(c);
    if(!c->bad)
        terrain(c);
    for(int32_t i = 0; i < IDS && !c->bad; ++i)
        if(has(c->saved, i))
            object(c, i, c->mode == WRITE ? w->registry.objects[i] : NULL, &master);
    if(c->mode == READ && w != NULL)
        for(int32_t i = 0; i < IDS && !c->bad; ++i)
            if(has(c->saved, i))
                (void)resolve_object(c, w->registry.objects[i]);
    if(!c->bad)
        world(c);
    if(!c->bad)
        technologies(c);
    if(!c->bad)
        triggers(c);
    if(!c->bad)
        players(c);
    if(!c->bad)
        messages(c);
    if(!c->bad) {
        ps2_live_world_t *t = w != NULL ? w : c->spare_world;
        text(c, t->instruction_text, sizeof t->instruction_text);
        text(c, t->instruction_extra[0], sizeof t->instruction_extra[0]);
        text(c, t->instruction_extra[1], sizeof t->instruction_extra[1]);
        text(c, t->chat_text, sizeof t->chat_text);
    }
    if(!c->bad)
        membership(c);
    seen = c->bad || c->mode != READ || w == NULL ? NULL : calloc(tiles, sizeof *seen);
    if(!c->bad && c->mode == READ && w != NULL && seen == NULL)
        (void)fail(c, "no memory for the saved game");
    if(!c->bad) {
        explored(c, seen);
        if(seen != NULL && !c->bad &&
           ps2_live_world_restore_sight(w, seen) < 0)
            (void)fail(c, "the explored map could not be loaded");
        for(int32_t i = 0; i < c->leak_count && !c->bad; ++i)
            if(ps2_live_world_restore_leak(w, &c->leaks[i]) < 0)
                (void)fail(c, "the explored map could not be loaded");
        if(c->mode == READ && w != NULL && !c->bad && ps2_live_world_restore_heights(w) < 0)
            (void)fail(c, "the heights could not be loaded");
    }
    free(seen);
    if(!c->bad)
        grid(c);
    if(!c->bad)
        known(c);
    if(!c->bad)
        footprints(c);
    {
        uint32_t end = field(c, CTX(S_END, 0), 'i',
                             c->mode == WRITE ? ps2_random_get_state() : 0, 0);
        if(c->mode == READ && w != NULL && !c->bad)
            ps2_func_119858(end);
        /* 0xA8: units know the place they hold. In games saved before, it is
         * wherever they are. 0xA7: the victory follows; 0xA6: patrols follow. Games saved before
         * they existed have 0xA5, and their time limit is worked out. */
        end = end_mark(c, 0xB4);
        if(end == 0xB3) { /* something is in the air */
            arrows(c);
            end = end_mark(c, 0xB3);
        }
        if(end == 0xB2) { /* the computers have just been told something */
            notices(c);
            end = end_mark(c, 0xB2);
        }
        if(end == 0xB1) { /* what the computers want to build */
            ai_plans(c);
            end = end_mark(c, 0xB1);
        }
        if(end == 0xB0) { /* something remembered under the fog */
            ghosts(c);
            end = end_mark(c, 0xB0);
        } else if(c->mode == READ && w != NULL && !c->bad)
            forget_ghosts(c);
        if(end == 0xAF) { /* where the computers have built and fought */
            ai_sites(c);
            end = end_mark(c, 0xAF);
        }
        if(end == 0xAE) { /* nothing follows: the mark says it all */
            if(c->mode == READ && w != NULL)
                w->objectives_changed = 0;
            end = end_mark(c, 0xAE);
        }
        if(end == 0xAD || end == 0xAC) { /* computers with groups of their own */
            ai_units(c);
            if(end == 0xAD) /* and some of them with a transport */
                ai_ships(c);
            end = end_mark(c, 0xAC);
        }
        if(end == 0xAB) { /* what the computers' scripts remember */
            scripts(c);
            end = end_mark(c, 0xAB);
        }
        if(end == 0xAA) { /* there are shapes to see from */
            regions(c);
            end = end_mark(c, 0xAA);
        }
        if(end == 0xA9) { /* there are groups of units */
            groups(c);
            end = 0xA8;
        }
        if(end == 0xA8 && !c->bad) {
            market(c);
            allied(c);
        }
        if(end == 0xA8)
            end = c->bad ? 0 : TREE(c, CTX(S_END, 1), 8,
                                    c->mode != WRITE ? 0xA5 : any_victory(c) ? 0xA7 :
                                    any_patrol(c) ? 0xA6 : last_mark(c));
        else if(c->mode == READ && w != NULL && !c->bad)
            hold_places(c);
        if(end == 0xA7) {
            victory(c);
            end = c->bad ? 0 : TREE(c, CTX(S_END, 1), 8,
                                    c->mode == WRITE && any_patrol(c) ? 0xA6 : last_mark(c));
        } else if(c->mode == READ && w != NULL && !c->bad &&
                  w->victory.mode == PS2_LIVE_VICTORY_TIME) {
            w->victory.time_left -= (float)w->world_time_ms / 500.0f;
            if(w->victory.time_left < 1.0f)
                w->victory.time_left = 1.0f;
        }
        if(end == 0xA6) {
            patrols(c);
            end = c->bad ? 0 : TREE(c, CTX(S_END, 1), 8, last_mark(c));
        }
        if(end == 0xA4) {
            waypoints(c);
            end = c->bad ? 0 : TREE(c, CTX(S_END, 1), 8, 0xA5);
        }
        if(!c->bad && end != 0xA5)
            (void)fail(c, "the saved game does not end where it should");
    }
}

/* ------------------------------------------------------------------------
 * Files.
 * ------------------------------------------------------------------------ */

enum { HEADER = 8 + sizeof(ps2_live_save_info_t) + 12 };

static void codec_close(codec_t *c) {
    for(unsigned i = 0; i < CHANCE_PARTS; ++i)
        free(c->chance[i]);
    free(c->seen);
    free(c->same);
    free(c->prev);
    free(c->habit);
    free(c->leaks);
    free(c->gone);
    free(c->spare_object);
    free(c->spare_action);
    free(c->spare_behavior);
    free(c->spare_player);
    free(c->spare_ai);
    free(c->spare_world);
}

static int codec_open(codec_t *c, int mode, ps2_live_world_t *w,
                      const ps2_live_save_info_t *info) {
    size_t probs = (size_t)1 << PROB_BITS;
    memset(c, 0, sizeof *c);
    c->mode = mode;
    c->w = w;
    c->info = info;
    c->now = info->world_time_ms;
    c->range = 0xFFFFFFFFu;
    c->pending = 1;
    if(mode == HASH)
        return 0;
    if(mode == READ && w == NULL) { /* the largest piece, so the first */
        void *part = calloc(1, offsetof(ps2_live_world_t, object_pool));
        c->spare_world = part;
    }
    for(unsigned i = 0; i < CHANCE_PARTS; ++i) {
        c->chance[i] = malloc(sizeof *c->chance[i] << CHANCE_BITS);
        if(c->chance[i] == NULL)
            return fail(c, "no memory for the saved game");
        for(size_t k = 0; k < (size_t)1 << CHANCE_BITS; ++k)
            c->chance[i][k][0] = c->chance[i][k][1] = 0x8000u;
    }
    c->seen = calloc(probs, 1);
    c->same = calloc(SAME_SLOTS, 1);
    c->prev = calloc(PREV_SLOTS, sizeof *c->prev);
    c->habit = calloc(HABITS, sizeof *c->habit);
    c->gone = calloc(ID_BYTES, 2);
    if(mode == READ && w == NULL) {
        c->spare_object = calloc(1, sizeof *c->spare_object);
        c->spare_action = calloc(1, sizeof *c->spare_action);
        c->spare_behavior = calloc(1, sizeof *c->spare_behavior);
        c->spare_player = calloc(1, sizeof *c->spare_player);
        c->spare_ai = calloc(1, sizeof *c->spare_ai);
        if(c->spare_object == NULL || c->spare_action == NULL || c->spare_behavior == NULL ||
           c->spare_player == NULL || c->spare_ai == NULL || c->spare_world == NULL)
            return fail(c, "no memory to check the saved game");
    }
    if(c->seen == NULL || c->same == NULL || c->prev == NULL || c->habit == NULL ||
       c->gone == NULL)
        return fail(c, "no memory for the saved game");
    c->saved = c->gone + ID_BYTES;
    return 0;
}

static void read_start(codec_t *c) {
    (void)next_byte(c);
    for(int i = 0; i < 4; ++i)
        c->code = c->code << 8 | next_byte(c);
}

struct ps2_live_save_base *ps2_live_save_base_create(ps2_live_world_t *w,
                                                    uint32_t start_random) {
    ps2_live_save_info_t info = {.width = w->map_copy.width, .height = w->map_copy.height,
                                 .players = (int32_t)w->registry.player_count};
    struct ps2_live_save_base *base;
    codec_t c;
    int32_t objects = 0;
    uint32_t check = (uint32_t)w->native_tech_count;
    for(int32_t i = 0; i < IDS; ++i)
        if(w->registry.objects[i] != NULL)
            objects = i + 1;
    base = calloc(1, sizeof *base + (size_t)objects * sizeof base->hash[0]);
    if(base == NULL || w->scn_id_count > 0x7FFF || codec_open(&c, HASH, w, &info) < 0) {
        free(base);
        return NULL;
    }
    for(int32_t i = 0; i < objects && !c.bad; ++i) {
        ps2_object_t *o = w->registry.objects[i];
        if(kept(o))
            base->hash[i] = fingerprint(&c, o);
        c.hash = check;
        check = (mix(&c, base->hash[i]), c.hash);
    }
    codec_close(&c);
    base->start_random = start_random;
    base->check = check;
    base->count = objects | w->scn_id_count << 16;
    if(c.bad) {
        free(base);
        return NULL;
    }
    return base;
}

void ps2_live_save_base_release(struct ps2_live_save_base *base) {
    free(base);
}

static void put32(uint8_t *at, uint32_t value) {
    for(int i = 0; i < 4; ++i)
        at[i] = (uint8_t)(value >> 8 * i);
}

static uint32_t get32(const uint8_t *at) {
    return (uint32_t)at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 |
           (uint32_t)at[3] << 24;
}

int ps2_live_save_write(const ps2_live_world_t *w, const ps2_live_save_info_t *given,
                        uint8_t **data, size_t *size) {
    ps2_live_save_info_t info;
    codec_t c;
    if(w == NULL || given == NULL || data == NULL || size == NULL)
        return fail(NULL, "nothing to save");
    *data = NULL;
    *size = 0;
    if(w->save_base == NULL || w->effect_log_lost)
        return fail(NULL, "there was no memory to follow the game");
    if(w->outcome != 0)
        return fail(NULL, "the game is over");
    info = *given;
    info.campaign_resource = w->session->campaign_resource;
    info.rms.rules = (int16_t)w->session->rules;
    info.scenario_index = w->session->scenario_index;
    info.start_random = w->save_base->start_random;
    info.start_check = w->save_base->check;
    info.world_time_ms = w->world_time_ms;
    info.width = w->map_copy.width;
    info.height = w->map_copy.height;
    info.players = (int32_t)w->registry.player_count;
    info.triggers = w->session->world->triggers.count;
    info.difficulty = w->difficulty;
    /* Writing never changes the world; reading shares the code and does. */
    if(codec_open(&c, WRITE, (ps2_live_world_t *)(uintptr_t)w, &info) == 0) {
        for(size_t i = 0; i < HEADER; ++i)
            put_byte(&c, 0);
        c.mode = HASH;
        compare(&c);
        c.mode = WRITE;
        body(&c);
        for(int i = 0; i < 5; ++i)
            shift_low(&c);
    }
    codec_close(&c);
    if(c.bad) {
        free(c.data);
        return -1;
    }
    memcpy(c.data, "A2SG", 4);
    c.data[4] = PS2_LIVE_SAVE_VERSION;
    c.data[6] = (uint8_t)HEADER;
    c.data[7] = (uint8_t)(HEADER >> 8);
    memcpy(c.data + 8, &info, sizeof info);
    put32(c.data + HEADER - 12, (uint32_t)(c.size - HEADER));
    put32(c.data + HEADER - 8, ps2_save_crc32(c.data + HEADER, c.size - HEADER));
    put32(c.data + HEADER - 4, ps2_save_crc32(c.data, HEADER - 4));
    *data = c.data;
    *size = c.size;
    return 0;
}

int ps2_live_save_peek(const uint8_t *data, size_t size, ps2_live_save_info_t *info) {
    if(data == NULL || info == NULL || size < HEADER || memcmp(data, "A2SG", 4) != 0)
        return fail(NULL, "this is not a saved game");
    if(data[4] != PS2_LIVE_SAVE_VERSION || data[5] != 0 ||
       (size_t)(data[6] | data[7] << 8) != HEADER)
        return fail(NULL, "the saved game is from another version");
    if(get32(data + HEADER - 4) != ps2_save_crc32(data, HEADER - 4))
        return fail(NULL, "the saved game is damaged");
    memcpy(info, data + 8, sizeof *info);
    if(info->width <= 0 || info->width > 200 || info->height <= 0 || info->height > 200 ||
       info->players < 2 || info->players > PS2_SCN_MAX_PLAYERS || info->triggers < 0 ||
       info->triggers > 100000 || info->campaign < -1 || info->campaign > 4 ||
       info->scenario < 0 || info->difficulty < 0 || info->difficulty > 4)
        return fail(NULL, "the saved game is not valid");
    return 0;
}

static int read_header(const uint8_t *data, size_t size, ps2_live_save_info_t *info) {
    if(ps2_live_save_peek(data, size, info) < 0)
        return -1;
    if(size <= HEADER || get32(data + HEADER - 12) != size - HEADER ||
       get32(data + HEADER - 8) != ps2_save_crc32(data + HEADER, size - HEADER))
        return fail(NULL, "the saved game is damaged");
    return 0;
}

int ps2_live_save_check(const uint8_t *data, size_t size, ps2_live_save_info_t *info) {
    ps2_live_save_info_t local;
    codec_t c;
    if(info == NULL)
        info = &local;
    if(read_header(data, size, info) < 0)
        return -1;
    if(codec_open(&c, READ, NULL, info) == 0) {
        c.data = (uint8_t *)(uintptr_t)data;
        c.size = size;
        c.at = HEADER;
        read_start(&c);
        body(&c);
    }
    codec_close(&c);
    return c.bad ? -1 : 0;
}

int ps2_live_save_load(ps2_live_world_t *w, const uint8_t *data, size_t size) {
    ps2_live_save_info_t info;
    codec_t c;
    if(w == NULL || w->save_base == NULL)
        return fail(NULL, "there is no new game to load into");
    if(read_header(data, size, &info) < 0)
        return -1;
    if(info.campaign_resource != w->session->campaign_resource ||
       info.scenario_index != w->session->scenario_index ||
       info.width != w->map_copy.width || info.height != w->map_copy.height ||
       info.players != (int32_t)w->registry.player_count ||
       info.triggers != w->session->world->triggers.count ||
       info.difficulty != w->difficulty || w->tick_count != 0)
        return fail(NULL, "the saved game is from another mission");
    if(info.start_random != w->save_base->start_random ||
       info.start_check != w->save_base->check)
        return fail(NULL, "the mission does not start as it did");
    if(codec_open(&c, READ, w, &info) == 0) {
        c.data = (uint8_t *)(uintptr_t)data;
        c.size = size;
        c.at = HEADER;
        read_start(&c);
        body(&c);
    }
    if(!c.bad) {
        for(int32_t i = 0; i < IDS && !c.bad; ++i) {
            ps2_object_t *o = w->registry.objects[i];
            if(o != NULL && ps2_object_refresh_sight_mask(o) < 0)
                (void)fail(&c, "the sight of an object could not be loaded");
        }
        w->effect_world_view.timestamp = w->registry.timestamp;
        w->effect_emission_view.game_world_random = w->sound_view.world_random;
        w->audio_events = 0;
        w->sound_q_head = w->sound_q_tail = 0;
        w->icon_queue_count = 0;
        w->has_pending_cam = 0;
        w->ai_stop_count = 0;
        ps2_triggers_restart_texts(w);
    }
    codec_close(&c);
    return c.bad ? -1 : 0;
}
