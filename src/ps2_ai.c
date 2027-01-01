#ifdef __clang__
#pragma STDC FP_CONTRACT OFF
#endif
#include "ps2_ai.h"
#include "ps2_ai_notice.h"
#include "ps2_ai_script.h"
#include "ps2_ai_plan.h"
#include "ps2_ai_site.h"
#include "ps2_ai_symbols.h"
#include "ps2_ai_transport.h"
#include "ps2_ai_units.h"
#include "ps2_live_world.h"
#include "ps2_math.h"
#include "ps2_random.h"
#include "genie_data.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Compact runtime for PS2 ALL_DATA.BIN entry 4 tokenized .per AI scripts. */

enum {
    AI_CMP_EQ = 0,
    AI_CMP_NE,
    AI_CMP_LT,
    AI_CMP_LE,
    AI_CMP_GT,
    AI_CMP_GE
};

enum {
    AI_OP_TRUE = 0,
    AI_OP_FALSE,
    AI_OP_AND,
    AI_OP_OR,
    AI_OP_NOT,
    AI_OP_AGE,
    AI_OP_FOOD,
    AI_OP_WOOD,
    AI_OP_GOLD,
    AI_OP_STONE,
    AI_OP_POP,
    AI_OP_POP_HEADROOM,
    AI_OP_HOUSE_HEADROOM,
    AI_OP_UNIT_COUNT,
    AI_OP_UNIT_TOTAL,
    AI_OP_BLD_COUNT,
    AI_OP_BLD_TOTAL,
    AI_OP_CAN_TRAIN,
    AI_OP_CAN_BUILD,
    AI_OP_CAN_RESEARCH,
    AI_OP_MIL_POP,
    AI_OP_CIV_POP,
    AI_OP_GOAL,
    AI_OP_TIMER,
    AI_OP_UNDER_ATTACK,
    AI_OP_GAME_TIME,
    AI_OP_RANDOM_NUM,
    AI_OP_DIFFICULTY,
    AI_OP_CIV_SELECTED,
    AI_OP_SN,
    AI_OP_DROPSITE_DIST,
    AI_OP_EVENT,
    AI_OP_PLAYER_IN_GAME,
    AI_OP_PLAYER_UNIT_COUNT,
    AI_OP_SOLDIERS,
    AI_OP_ATTACK_SOLDIERS,
    AI_OP_DEFEND_SOLDIERS,
    AI_OP_XOR,
    AI_OP_ZERO,
    AI_OP_AGE_TIME,
    AI_OP_TECH_AVAILABLE,
    AI_OP_TECH_DONE,
    AI_OP_AVAILABLE,
    AI_OP_AFFORD_UNIT,
    AI_OP_AFFORD_BUILDING,
    AI_OP_START_RESOURCES,
    AI_OP_MAP_TYPE,
    AI_OP_IDLE_FARMS,
    AI_OP_BUILDING_OBJECTS,
    AI_OP_WARBOATS,
    AI_OP_PLAYER_COMPUTER,
    AI_OP_PLAYER_HUMAN,
    AI_OP_PLAYER_CIV,
    AI_OP_PLAYER_STANCE,
    AI_OP_STANCE_TOWARD,
    AI_OP_PLAYER_AGE,
    AI_OP_PLAYER_POP,
    AI_OP_PLAYER_MIL_POP,
    AI_OP_PLAYER_CIV_POP,
    AI_OP_PLAYER_BLD_COUNT,
    AI_OP_PLAYER_BLD_SEEN,
    AI_OP_FOUND,
    AI_OP_FOOD_TOO_FAR,
    AI_OP_CAN_SELL,
    AI_OP_CAN_BUY,
    AI_OP_SELL_PRICE,
    AI_OP_BUY_PRICE,
    AI_OP_PLAYER_BUILDINGS,
    AI_OP_DEFEND_WARBOATS,
    AI_OP_MULTI
};

enum {
    AI_ACT_DISABLE_SELF = 0,
    AI_ACT_SET_SN,
    AI_ACT_SET_GOAL,
    AI_ACT_ENABLE_TIMER,
    AI_ACT_DISABLE_TIMER,
    AI_ACT_TRAIN,
    AI_ACT_BUILD,
    AI_ACT_RESEARCH,
    AI_ACT_ATTACK_NOW,
    AI_ACT_GEN_RAND,
    AI_ACT_ADD_RES,
    AI_ACT_RESIGN,
    AI_ACT_SET_SIGNAL,
    AI_ACT_SELL,
    AI_ACT_BUY,
    AI_ACT_RULE
};

enum {
    SN_FOOD_PCT = 0,
    SN_WOOD_PCT,
    SN_GOLD_PCT,
    SN_STONE_PCT,
    SN_CAP_BUILDERS,
    SN_CAP_EXPLORERS,
    SN_DEF_DIST,
    SN_ATTACK_GROUPS,
    SN_PCT_ATTACK_SOLDIERS,
    SN_MILL_MAX_DISTANCE,
    SN_CAMP_MAX_DISTANCE,
    SN_MAX_FOOD_DROP,
    SN_MAX_WOOD_DROP,
    SN_MAX_STONE_DROP,
    SN_MAX_GOLD_DROP,
    SN_MAX_HUNT_DROP,
    AI_RESOURCES_FOUND /* not a strategic number: bits of +1CBC..+1CC8, saved with them */
};

typedef struct {
    char name[40];
    int32_t value;
} ai_const_t;

typedef struct {
    const uint8_t *raw;
    size_t size;
    uint16_t count;
    uint16_t stride;
    uint32_t str_off;
    uint16_t str_count;
} ai_archive_view_t;

typedef struct {
    ai_archive_view_t arc;
    ps2_ai_player_t *ai;
    ai_const_t *consts;
    int const_count, const_cap;
    char seen_scripts[96][32];
    int seen_count;
    int civ_id;
    int difficulty;
    const ps2_campaign_session_t *session;
    char (*rule_names)[40]; /* 142680: rules are told by the order of their names */
    int rule_name_count;
    int cond_stack[16];
    int cond_sp;
} ai_compiler_t;

static uint16_t rd_u16(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t rd_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int parse_archive(const uint8_t *raw, size_t size, ai_archive_view_t *out) {
    uint16_t cnt, st;
    uint32_t tail;
    if(raw == NULL || size < 40u || out == NULL)
        return -1;
    cnt = rd_u16(raw);
    st = rd_u16(raw + 2u);
    if(cnt < 2u || st == 0u || 4u + (size_t)cnt * 36u > size)
        return -1;
    tail = rd_u32(raw + 4u + (size_t)(cnt - 1u) * 36u + 32u);
    if(tail >= size)
        return -1;
    out->raw = raw;
    out->size = size;
    out->count = cnt;
    out->stride = st;
    out->str_off = tail;
    out->str_count = (uint16_t)((size - tail) / st);
    return 0;
}

int ps2_ai_archive_count(const uint8_t *raw, size_t size) {
    ai_archive_view_t arc;
    if(parse_archive(raw, size, &arc) != 0)
        return -1;
    return (int)(arc.count - 1u);
}

int ps2_ai_archive_entry_name(const uint8_t *raw, size_t size, int index,
                              char *out, size_t out_size) {
    ai_archive_view_t arc;
    size_t n;
    const char *src;
    if(out == NULL || out_size == 0u || parse_archive(raw, size, &arc) != 0)
        return -1;
    if(index < 0 || index >= (int)(arc.count - 1u))
        return -1;
    src = (const char *)(raw + 4u + (size_t)index * 36u);
    n = strnlen(src, 32u);
    if(n >= out_size)
        n = out_size - 1u;
    memcpy(out, src, n);
    out[n] = '\0';
    return 0;
}

static int archive_find_script(const ai_archive_view_t *arc, const char *name,
                               uint32_t *off_out, uint32_t *end_out) {
    uint16_t i;
    for(i = 0; i + 1u < arc->count; ++i) {
        char buf[33];
        const uint8_t *ent = arc->raw + 4u + (size_t)i * 36u;
        size_t len = strnlen((const char *)ent, 32u);
        memcpy(buf, ent, len);
        buf[len] = '\0';
        if(strcmp(buf, name) == 0) {
            uint32_t s = rd_u32(ent + 32u);
            uint32_t e = rd_u32(arc->raw + 4u + (size_t)(i + 1u) * 36u + 32u);
            if(s <= e && e <= arc->size) {
                *off_out = s;
                *end_out = e;
                return 0;
            }
        }
    }
    return -1;
}

static void token_text(const ai_archive_view_t *arc, uint16_t tok, char *out, size_t cap) {
    const uint8_t *s;
    size_t len;
    if(tok >= arc->str_count) {
        out[0] = '\0';
        return;
    }
    s = arc->raw + arc->str_off + (size_t)tok * arc->stride;
    len = strnlen((const char *)s, arc->stride);
    while(len > 0u && (s[len - 1u] == ' ' || s[len - 1u] == '\t' || s[len - 1u] == '\r'))
        --len;
    while(len > 0u && (*s == ' ' || *s == '\t')) {
        ++s;
        --len;
    }
    if(len >= cap)
        len = cap - 1u;
    memcpy(out, s, len);
    out[len] = '\0';
}

/* 28BD90: the standard amount counts as low. */
static int ai_starting_resources(const ps2_campaign_session_t *s) {
    return s->resources >= 1 && s->resources <= 3 ? s->resources : 1;
}

static int32_t lookup_symbol(const ai_compiler_t *comp, const char *s) {
    char clean[48];
    size_t len = strlen(s);
    int i;
    if(len >= 2u && s[0] == '"' && s[len - 1u] == '"') {
        size_t inner = len - 2u;
        if(inner >= sizeof(clean))
            inner = sizeof(clean) - 1u;
        memcpy(clean, s + 1u, inner);
        clean[inner] = '\0';
        s = clean;
    }
    if((s[0] >= '0' && s[0] <= '9') || (s[0] == '-' && isdigit((unsigned char)s[1])))
        return (int32_t)strtol(s, NULL, 10);

    for(i = comp->const_count - 1; i >= 0; --i) {
        if(strcmp(comp->consts[i].name, s) == 0)
            return comp->consts[i].value;
    }

    if(comp->ai->units != NULL && (i = ps2_ai_units_symbol(s)) >= 0)
        return i;
    if(strcmp(s, "true") == 0 || strcmp(s, "YES") == 0) return 1;
    if(strcmp(s, "false") == 0 || strcmp(s, "NO") == 0) return 0;
    if(strcmp(s, "my-player-number") == 0) return comp->ai->player_index;
    if(strncmp(s, "my-", 3) == 0 && comp->civ_id >= 1 && comp->civ_id <= 13) {
        /* 28BD90: unit, its upgrade, elite unit and line of each civilization. */
        static const int16_t own[13][4] = {
            {8, 360, 530, -278},   {281, 363, 531, -273}, {41, 365, 555, -280},
            {25, 364, 554, -274},  {291, 366, 560, -275}, {73, 362, 559, -281},
            {40, 361, 553, -282},  {239, 367, 558, -272}, {282, 368, 556, -277},
            {46, 369, 557, -279},  {692, 398, 694, -283}, {11, 371, 561, -276},
            {232, 370, 534, -271}};
        const int16_t *mine = own[comp->civ_id - 1];
        if(strcmp(s, "my-civ") == 0) return comp->civ_id;
        if(strcmp(s, "my-unique-unit") == 0) return mine[0];
        if(strcmp(s, "my-unique-unit-upgrade") == 0) return mine[1];
        if(strcmp(s, "my-elite-unique-unit") == 0) return mine[2];
        if(strcmp(s, "my-unique-unit-line") == 0) return mine[3];
    }
    {
        size_t lo = 0, hi = sizeof ai_symbols / sizeof *ai_symbols;
        while(lo < hi) {
            size_t mid = (lo + hi) / 2;
            int order = strcmp(s, ai_symbols[mid].name);
            if(order == 0) return ai_symbols[mid].value;
            if(order < 0) hi = mid;
            else lo = mid + 1;
        }
    }

    if(strcmp(s, "sn-food-gatherer-percentage") == 0) return SN_FOOD_PCT;
    if(strcmp(s, "sn-wood-gatherer-percentage") == 0) return SN_WOOD_PCT;
    if(strcmp(s, "sn-gold-gatherer-percentage") == 0) return SN_GOLD_PCT;
    if(strcmp(s, "sn-stone-gatherer-percentage") == 0) return SN_STONE_PCT;
    if(strcmp(s, "sn-cap-civilian-builders") == 0) return SN_CAP_BUILDERS;
    if(strcmp(s, "sn-cap-civilian-explorers") == 0) return SN_CAP_EXPLORERS;
    if(strcmp(s, "sn-defense-distance") == 0) return SN_DEF_DIST;
    if(strcmp(s, "sn-number-attack-groups") == 0) return SN_ATTACK_GROUPS;
    if(strcmp(s, "sn-percent-attack-soldiers") == 0) return SN_PCT_ATTACK_SOLDIERS;
    if(strcmp(s, "sn-maximum-food-drop-distance") == 0) return SN_MAX_FOOD_DROP;
    if(strcmp(s, "sn-maximum-wood-drop-distance") == 0) return SN_MAX_WOOD_DROP;
    if(strcmp(s, "sn-maximum-stone-drop-distance") == 0) return SN_MAX_STONE_DROP;
    if(strcmp(s, "sn-maximum-gold-drop-distance") == 0) return SN_MAX_GOLD_DROP;
    if(strcmp(s, "sn-maximum-hunt-drop-distance") == 0) return SN_MAX_HUNT_DROP;
    if(strcmp(s, "sn-mill-max-distance") == 0) return SN_MILL_MAX_DISTANCE;
    if(strcmp(s, "sn-camp-max-distance") == 0) return SN_CAMP_MAX_DISTANCE;

    return -1;
}

static int parse_cmp(const char *s) {
    if(strcmp(s, "==") == 0 || strcmp(s, "equal") == 0) return AI_CMP_EQ;
    if(strcmp(s, "!=") == 0 || strcmp(s, "not-equal") == 0) return AI_CMP_NE;
    if(strcmp(s, "<") == 0 || strcmp(s, "less-than") == 0) return AI_CMP_LT;
    if(strcmp(s, "<=") == 0 || strcmp(s, "less-or-equal") == 0) return AI_CMP_LE;
    if(strcmp(s, ">") == 0 || strcmp(s, "greater-than") == 0) return AI_CMP_GT;
    if(strcmp(s, ">=") == 0 || strcmp(s, "greater-or-equal") == 0) return AI_CMP_GE;
    return -1;
}

static int eval_directive_symbol(const ai_compiler_t *comp, const char *sym) {
    static const char *const civ_defs[] = {
        NULL, "BRITON-CIV", "FRANKISH-CIV", "GOTHIC-CIV", "TEUTONIC-CIV",
        "JAPANESE-CIV", "CHINESE-CIV", "BYZANTINE-CIV", "PERSIAN-CIV",
        "SARACEN-CIV", "TURKISH-CIV", "VIKING-CIV", "MONGOL-CIV", "CELTIC-CIV"
    };
    static const char *const difficulties[] = {
        "DIFFICULTY-HARDEST", "DIFFICULTY-HARD", "DIFFICULTY-MODERATE",
        "DIFFICULTY-EASY", "DIFFICULTY-EASIEST"
    };
    static const char *const maps[] = {
        "ARABIA-MAP", "ARCHIPELAGO-MAP", "BALTIC-MAP", "BLACK-FOREST-MAP", "COASTAL-MAP",
        "CONTINENTAL-MAP", "CRATER-LAKE-MAP", "FORTRESS-MAP", "GOLD-RUSH-MAP",
        "HIGHLAND-MAP", "ISLANDS-MAP", "MEDITERRANEAN-MAP", "MIGRATION-MAP", "RIVERS-MAP",
        "TEAM-ISLANDS-MAP"
    };
    static const char *const resources[] = {
        "LOW-RESOURCES-START", "MEDIUM-RESOURCES-START", "HIGH-RESOURCES-START"
    };
    static const char *const ages[] = {
        "DARK-AGE-START", "FEUDAL-AGE-START", "CASTLE-AGE-START", "IMPERIAL-AGE-START",
        "POST-IMPERIAL-AGE-START"
    };
    const ps2_campaign_session_t *s = comp->session;
    char cap[24];
    if(comp->difficulty >= 0 && comp->difficulty <= 4 &&
       strcmp(sym, difficulties[comp->difficulty]) == 0)
        return 1;
    if(comp->civ_id >= 1 && comp->civ_id <= 13 &&
       strcmp(sym, civ_defs[comp->civ_id]) == 0)
        return 1;
    /* A saved game needs the rules it was started with. */
    if(s == NULL || s->rules < PS2_RULES_START)
        return strcmp(sym, "DARK-AGE-START") == 0 || strcmp(sym, "POPULATION-CAP-75") == 0;
    /* The rest of 28BD90. */
    if(strcmp(sym, s->map_id >= 9 && s->map_id <= 23 ? maps[s->map_id - 9] : "SCENARIO-MAP") == 0)
        return 1;
    if(!s->random_map)
        return 0;
    /* 2FEAB0: tiny is 120 tiles wide, small 144 and medium 168. Smaller ones, of
     * before 1.0, are tiny. */
    if(strcmp(sym, s->world->map.width < 144 ? "TINY-MAP" :
                    s->world->map.width < 168 ? "SMALL-MAP" : "MEDIUM-MAP") == 0 ||
       strcmp(sym, resources[ai_starting_resources(s) - 1]) == 0 ||
       strcmp(sym, ages[s->starting_age >= 2 && s->starting_age <= 6 ?
                        s->starting_age - 2 : 0]) == 0 ||
       strcmp(sym, s->victory == 1 ? "VICTORY-CONQUEST" : s->victory == 7 ? "VICTORY-TIME-LIMIT" :
                   s->victory == 8 ? "VICTORY-SCORE" : "VICTORY-STANDARD") == 0)
        return 1;
    snprintf(cap, sizeof cap, "POPULATION-CAP-%d",
             (int)s->world->scenario.f1B74[comp->ai->player_index - 1]);
    return strcmp(sym, cap) == 0 || (s->deathmatch && strcmp(sym, "DEATH-MATCH") == 0) ||
           (s->regicide && strcmp(sym, "REGICIDE") == 0) ||
           (s->lock_teams && strcmp(sym, "TEAMS-LOCKED") == 0);
}

static int alloc_node(ps2_ai_player_t *ai) {
    if(ai->node_count >= ai->node_cap) {
        int nc = ai->node_cap == 0 ? 128 : ai->node_cap * 2;
        ps2_ai_node_t *np;
        if(nc > 6000) nc = 6000;
        if(ai->node_count >= nc)
            return -1;
        np = realloc(ai->nodes, (size_t)nc * sizeof *np);
        if(np == NULL) return -1;
        ai->nodes = np;
        ai->node_cap = nc;
    }
    return ai->node_count++;
}

static int alloc_action(ps2_ai_player_t *ai) {
    if(ai->action_count >= ai->action_cap) {
        int nc = ai->action_cap == 0 ? 64 : ai->action_cap * 2;
        ps2_ai_action_t *ap;
        if(nc > 3000) nc = 3000;
        if(ai->action_count >= nc)
            return -1;
        ap = realloc(ai->actions, (size_t)nc * sizeof *ap);
        if(ap == NULL) return -1;
        ai->actions = ap;
        ai->action_cap = nc;
    }
    return ai->action_count++;
}

static int alloc_rule(ps2_ai_player_t *ai) {
    if(ai->rule_count >= ai->rule_cap) {
        int nc = ai->rule_cap == 0 ? 64 : ai->rule_cap * 2;
        ps2_ai_rule_t *rp;
        if(nc > 900) nc = 900;
        if(ai->rule_count >= nc)
            return -1;
        rp = realloc(ai->rules, (size_t)nc * sizeof *rp);
        if(rp == NULL) return -1;
        ai->rules = rp;
        ai->rule_cap = nc;
    }
    return ai->rule_count++;
}

static void add_const(ai_compiler_t *comp, const char *name, int32_t val) {
    int i;
    for(i = 0; i < comp->const_count; ++i) {
        if(strcmp(comp->consts[i].name, name) == 0) {
            comp->consts[i].value = val;
            return;
        }
    }
    if(comp->const_count >= comp->const_cap) {
        int nc = comp->const_cap == 0 ? 64 : comp->const_cap * 2;
        ai_const_t *cp = realloc(comp->consts, (size_t)nc * sizeof *cp);
        if(cp == NULL) return;
        comp->consts = cp;
        comp->const_cap = nc;
    }
    snprintf(comp->consts[comp->const_count].name,
             sizeof comp->consts[comp->const_count].name, "%.39s", name);
    comp->consts[comp->const_count].value = val;
    ++comp->const_count;
}

typedef struct {
    const uint8_t *buf;
    uint32_t pos;
    uint32_t end;
} tok_stream_t;

static int next_token(const ai_archive_view_t *arc, tok_stream_t *ts, char *out, size_t cap) {
    while(ts->pos + 2u <= ts->end) {
        uint16_t t = rd_u16(ts->buf + ts->pos);
        ts->pos += 2u;
        if(t == 0xFFFEu)
            continue;
        if(t == 0xFFFFu)
            return 0;
        token_text(arc, t, out, cap);
        if(out[0] != '\0')
            return 1;
    }
    return 0;
}

static void skip_sexpr(const ai_archive_view_t *arc, tok_stream_t *ts) {
    int depth = 1;
    char tok[64];
    while(depth > 0 && next_token(arc, ts, tok, sizeof tok)) {
        if(strcmp(tok, "(") == 0) ++depth;
        else if(strcmp(tok, ")") == 0) --depth;
    }
}

/* Reads elements inside an already-opened '(' up to matching ')' */
static int parse_cond(ai_compiler_t *comp, tok_stream_t *ts) {
    char tok[64], arg1[64], arg2[64], arg3[64];
    int id;
    if(!next_token(&comp->arc, ts, tok, sizeof tok))
        return -1;
    if(strcmp(tok, "true") == 0) {
        id = alloc_node(comp->ai);
        if(id >= 0) comp->ai->nodes[id] = (ps2_ai_node_t){ .op = AI_OP_TRUE };
        skip_sexpr(&comp->arc, ts);
        return id;
    }
    if(strcmp(tok, "false") == 0) {
        id = alloc_node(comp->ai);
        if(id >= 0) comp->ai->nodes[id] = (ps2_ai_node_t){ .op = AI_OP_FALSE };
        skip_sexpr(&comp->arc, ts);
        return id;
    }
    if(strcmp(tok, "not") == 0) {
        int child = -1;
        if(next_token(&comp->arc, ts, arg1, sizeof arg1) && strcmp(arg1, "(") == 0)
            child = parse_cond(comp, ts);
        skip_sexpr(&comp->arc, ts);
        id = alloc_node(comp->ai);
        if(id >= 0)
            comp->ai->nodes[id] = (ps2_ai_node_t){
                .op = AI_OP_NOT, .a = (uint16_t)(child >= 0 ? child : 0)
            };
        return id;
    }
    if(strcmp(tok, "and") == 0 || strcmp(tok, "or") == 0 || strcmp(tok, "xor") == 0 ||
       strcmp(tok, "xnor") == 0 || strcmp(tok, "nand") == 0 || strcmp(tok, "nor") == 0) {
        const int negated = tok[0] == 'n' || strcmp(tok, "xnor") == 0;
        uint8_t op = strcmp(tok, "and") == 0 || strcmp(tok, "nand") == 0 ? AI_OP_AND :
                     tok[0] == 'x' ? AI_OP_XOR : AI_OP_OR;
        int children[8], nch = 0, i;
        while(next_token(&comp->arc, ts, arg1, sizeof arg1)) {
            if(strcmp(arg1, ")") == 0) break;
            if(strcmp(arg1, "(") == 0) {
                int c = parse_cond(comp, ts);
                if(c >= 0 && nch < 8) children[nch++] = c;
            }
        }
        if(nch == 0) {
            id = alloc_node(comp->ai);
            if(id >= 0) comp->ai->nodes[id] = (ps2_ai_node_t){
                .op = (op == AI_OP_AND) ? AI_OP_TRUE : AI_OP_FALSE
            };
            return id;
        }
        id = children[0];
        for(i = 1; i < nch; ++i) {
            int p = alloc_node(comp->ai);
            if(p < 0) break;
            comp->ai->nodes[p] = (ps2_ai_node_t){
                .op = op, .a = (uint16_t)id, .b = children[i]
            };
            id = p;
        }
        if(negated) {
            int p = alloc_node(comp->ai);
            if(p >= 0) {
                comp->ai->nodes[p] = (ps2_ai_node_t){ .op = AI_OP_NOT, .a = (uint16_t)id };
                id = p;
            }
        }
        return id;
    }

    /* Read up to 3 remaining tokens inside (...) before closing ')' */
    int nargs = 0;
    char args[4][64];
    while(next_token(&comp->arc, ts, arg2, sizeof arg2)) {
        if(strcmp(arg2, ")") == 0) break;
        if(strcmp(arg2, "(") == 0) {
            skip_sexpr(&comp->arc, ts);
            continue;
        }
        if(nargs < 4) {
            snprintf(args[nargs], sizeof args[nargs], "%s", arg2);
            ++nargs;
        }
    }
    (void)arg3;

    id = alloc_node(comp->ai);
    if(id < 0) return -1;
    ps2_ai_node_t nd = { .op = AI_OP_TRUE, .cmp = AI_CMP_EQ, .a = 0, .b = 0, .c = 0 };

    {
        enum { NONE, ID, CMP, ID_CMP, WHO, WHO_ID, WHO_CMP, WHO_ID_CMP };
        static const struct { const char *name; uint8_t op, args; } facts[] = {
            {"building-type-count-total", AI_OP_BLD_TOTAL, ID_CMP},
            {"building-type-count", AI_OP_BLD_COUNT, ID_CMP},
            {"can-build", AI_OP_CAN_BUILD, ID},
            {"can-build-with-escrow", AI_OP_CAN_BUILD, ID},
            {"unit-type-count-total", AI_OP_UNIT_TOTAL, ID_CMP},
            {"unit-type-count", AI_OP_UNIT_COUNT, ID_CMP},
            {"can-train", AI_OP_CAN_TRAIN, ID},
            {"can-train-with-escrow", AI_OP_CAN_TRAIN, ID},
            {"current-age", AI_OP_AGE, CMP},
            {"current-age-time", AI_OP_AGE_TIME, CMP},
            {"timer-triggered", AI_OP_TIMER, ID},
            {"random-number", AI_OP_RANDOM_NUM, CMP},
            {"dropsite-min-distance", AI_OP_DROPSITE_DIST, ID_CMP},
            {"can-research", AI_OP_CAN_RESEARCH, ID},
            {"can-research-with-escrow", AI_OP_CAN_RESEARCH, ID},
            {"research-available", AI_OP_TECH_AVAILABLE, ID},
            {"research-completed", AI_OP_TECH_DONE, ID},
            {"game-time", AI_OP_GAME_TIME, CMP},
            {"difficulty", AI_OP_DIFFICULTY, CMP},
            {"food-amount", AI_OP_FOOD, CMP},
            {"wood-amount", AI_OP_WOOD, CMP},
            {"gold-amount", AI_OP_GOLD, CMP},
            {"stone-amount", AI_OP_STONE, CMP},
            {"civ-selected", AI_OP_CIV_SELECTED, ID},
            {"population", AI_OP_POP, CMP},
            {"population-headroom", AI_OP_POP_HEADROOM, CMP},
            {"housing-headroom", AI_OP_HOUSE_HEADROOM, CMP},
            {"military-population", AI_OP_MIL_POP, CMP},
            {"civilian-population", AI_OP_CIV_POP, CMP},
            {"town-under-attack", AI_OP_UNDER_ATTACK, NONE},
            {"soldier-count", AI_OP_SOLDIERS, CMP},
            {"attack-soldier-count", AI_OP_ATTACK_SOLDIERS, CMP},
            {"defend-soldier-count", AI_OP_DEFEND_SOLDIERS, CMP},
            {"strategic-number", AI_OP_SN, ID_CMP},
            {"unit-available", AI_OP_AVAILABLE, ID},
            {"can-afford-unit", AI_OP_AFFORD_UNIT, ID},
            {"can-afford-building", AI_OP_AFFORD_BUILDING, ID},
            {"starting-resources", AI_OP_START_RESOURCES, CMP},
            {"map-type", AI_OP_MAP_TYPE, ID},
            {"idle-farm-count", AI_OP_IDLE_FARMS, CMP},
            {"building-object-count", AI_OP_BUILDING_OBJECTS, CMP},
            {"warboat-count", AI_OP_WARBOATS, CMP},
            {"defend-warboat-count", AI_OP_DEFEND_WARBOATS, CMP},
            {"player-in-game", AI_OP_PLAYER_IN_GAME, WHO},
            {"player-computer", AI_OP_PLAYER_COMPUTER, WHO},
            {"player-human", AI_OP_PLAYER_HUMAN, WHO},
            {"players-civ", AI_OP_PLAYER_CIV, WHO_ID},
            {"players-stance", AI_OP_PLAYER_STANCE, WHO_ID},
            {"stance-toward", AI_OP_STANCE_TOWARD, WHO_ID},
            {"players-current-age", AI_OP_PLAYER_AGE, WHO_CMP},
            {"players-population", AI_OP_PLAYER_POP, WHO_CMP},
            {"players-military-population", AI_OP_PLAYER_MIL_POP, WHO_CMP},
            {"players-civilian-population", AI_OP_PLAYER_CIV_POP, WHO_CMP},
            {"cc-players-unit-type-count", AI_OP_PLAYER_UNIT_COUNT, WHO_ID_CMP},
            {"cc-players-building-type-count", AI_OP_PLAYER_BLD_COUNT, WHO_ID_CMP},
            {"players-building-type-count", AI_OP_PLAYER_BLD_SEEN, WHO_ID_CMP},
            /* The port's computers have no escrow, tributes, taunts,
             * spies or walls: nothing was ever set aside, received or said. */
            {"escrow-amount", AI_OP_ZERO, ID_CMP},
            {"players-tribute", AI_OP_ZERO, WHO_ID_CMP},
            {"players-tribute-memory", AI_OP_ZERO, WHO_ID_CMP},
            {"wall-completed-percentage", AI_OP_ZERO, ID_CMP},
            {"wall-invisible-percentage", AI_OP_ZERO, ID_CMP},
            {"taunt-detected", AI_OP_FALSE, WHO_ID},
            {"can-sell-commodity", AI_OP_CAN_SELL, ID},
            {"can-buy-commodity", AI_OP_CAN_BUY, ID},
            {"commodity-buying-price", AI_OP_BUY_PRICE, ID_CMP},
            {"commodity-selling-price", AI_OP_SELL_PRICE, ID_CMP},
            {"can-spy", AI_OP_FALSE, NONE},
            {"can-afford-complete-wall", AI_OP_FALSE, WHO_ID},
            {"can-build-wall-with-escrow", AI_OP_FALSE, WHO_ID},
            {"can-build-gate-with-escrow", AI_OP_FALSE, ID},
            {"can-build-wall", AI_OP_FALSE, WHO_ID},
            {"can-build-gate", AI_OP_FALSE, ID},
            {"trace-fact", AI_OP_TRUE, ID}, /* 287F00 */
            {"cc-players-building-count", AI_OP_PLAYER_BUILDINGS, WHO_CMP},
            {"resource-found", AI_OP_FOUND, ID},
            {"sheep-and-forage-too-far", AI_OP_FOOD_TOO_FAR, NONE},
            /* 28BD80: a game over the network. */
            {"check-multi", AI_OP_MULTI, NONE},
            /* Told apart since PS2_RULES_SCRIPTS (ps2_ai_script.c). */
            {"enemy-captured-relics", AI_OP_FALSE, NONE},
            {"doctrine", AI_OP_FALSE, ID},
        };
        static const uint8_t count[] = {0, 1, 2, 3, 1, 2, 3, 4};
        size_t f = 0;
        const size_t nf = sizeof facts / sizeof *facts;
        while(f < nf && strcmp(tok, facts[f].name) != 0)
            ++f;
        if(strcmp(tok, "event-detected") == 0 && nargs == 2) {
            /* 289C50 ignores the event type: "trigger" is the only one. */
            nd.op = AI_OP_EVENT;
            nd.b = lookup_symbol(comp, args[1]);
        } else if(strcmp(tok, "goal") == 0 && nargs == 2) {
            nd.op = AI_OP_GOAL;
            nd.a = (uint16_t)(lookup_symbol(comp, args[0]) & 63);
            nd.b = lookup_symbol(comp, args[1]);
        } else if(f == nf || nargs < count[facts[f].args]) {
            fprintf(stderr, "ps2 ai: unported fact %s\n", tok);
        } else {
            const int script = comp->ai->script != NULL ? ps2_ai_script_fact(tok) : 0;
            const int kind = facts[f].args, compares = kind == CMP || kind == ID_CMP ||
                             kind == WHO_CMP || kind == WHO_ID_CMP;
            int at = 0;
            nd.op = facts[f].op;
            if(kind >= WHO)
                nd.c = lookup_symbol(comp, args[at++]);
            if(kind == ID || kind == WHO_ID)
                nd.b = lookup_symbol(comp, args[at++]);
            else if(kind == ID_CMP || kind == WHO_ID_CMP)
                nd.a = (uint16_t)lookup_symbol(comp, args[at++]);
            if(compares) {
                int c = parse_cmp(args[at++]);
                nd.cmp = (uint8_t)(c >= 0 ? c : AI_CMP_EQ);
                nd.b = lookup_symbol(comp, args[at]);
            }
            if(script == PS2_AI_FACT_WITH_ESCROW)
                nd.a = 1;
            else if(script != 0)
                nd.op = (uint8_t)script;
            if(script == PS2_AI_FACT_CAN_WALL || script == PS2_AI_FACT_CAN_GATE)
                nd.a = strstr(tok, "-with-escrow") == NULL; /* what is set aside stays */
            if(script == PS2_AI_FACT_NUMBER)
                nd.a = (uint16_t)(ps2_ai_script_number(args[0]) + 1);
            /* 2895A0 and 28A700: technologies 101..105 name the ages. */
            if((nd.op == AI_OP_AGE || nd.op == AI_OP_PLAYER_AGE) && nd.b >= 101 && nd.b <= 105)
                nd.b = nd.b == 104 ? 0 : nd.b == 105 ? 3 : nd.b - 100;
        }
    }
    comp->ai->nodes[id] = nd;
    return id;
}

static void parse_action(ai_compiler_t *comp, tok_stream_t *ts,
                         uint16_t *act_count) {
    char tok[64], arg[64], args[4][64];
    int nargs = 0;
    if(!next_token(&comp->arc, ts, tok, sizeof tok))
        return;
    while(next_token(&comp->arc, ts, arg, sizeof arg)) {
        if(strcmp(arg, ")") == 0) break;
        if(strcmp(arg, "(") == 0) {
            skip_sexpr(&comp->arc, ts);
            continue;
        }
        if(nargs < 4) {
            snprintf(args[nargs], sizeof args[nargs], "%s", arg);
            ++nargs;
        }
    }
    ps2_ai_action_t act;
    memset(&act, 0, sizeof act);
    if(strcmp(tok, "disable-self") == 0) {
        act.kind = AI_ACT_DISABLE_SELF;
    } else if((strcmp(tok, "enable-rule") == 0 || strcmp(tok, "disable-rule") == 0) && nargs >= 1) {
        act.kind = AI_ACT_RULE; /* 282840 and 282800 */
        act.pad = tok[0] == 'd';
        act.arg1 = lookup_symbol(comp, args[0]);
    } else if(strcmp(tok, "attack-now") == 0) {
        act.kind = AI_ACT_ATTACK_NOW;
    } else if(strcmp(tok, "resign") == 0 && comp->ai->script == NULL) {
        act.kind = AI_ACT_RESIGN;
    } else if(strcmp(tok, "set-strategic-number") == 0 && nargs >= 2) {
        int32_t sn = lookup_symbol(comp, args[0]);
        if(comp->ai->script != NULL)
            act.pad = (uint8_t)(ps2_ai_script_number(args[0]) + 1);
        if(sn < 0 && act.pad == 0) return;
        act.kind = AI_ACT_SET_SN;
        act.arg0 = (int16_t)sn;
        act.arg1 = lookup_symbol(comp, args[1]);
    } else if(strcmp(tok, "set-signal") == 0 && nargs >= 1) {
        act.kind = AI_ACT_SET_SIGNAL;
        act.arg1 = lookup_symbol(comp, args[0]);
    } else if(strcmp(tok, "set-goal") == 0 && nargs >= 2) {
        act.kind = AI_ACT_SET_GOAL;
        act.arg0 = (int16_t)(lookup_symbol(comp, args[0]) & 63);
        act.arg1 = lookup_symbol(comp, args[1]);
    } else if(strcmp(tok, "enable-timer") == 0 && nargs >= 2) {
        act.kind = AI_ACT_ENABLE_TIMER;
        act.arg0 = (int16_t)(lookup_symbol(comp, args[0]) & 15);
        act.arg1 = lookup_symbol(comp, args[1]);
    } else if(strcmp(tok, "disable-timer") == 0 && nargs >= 1) {
        act.kind = AI_ACT_DISABLE_TIMER;
        act.arg0 = (int16_t)(lookup_symbol(comp, args[0]) & 15);
    } else if(strcmp(tok, "train") == 0 && nargs >= 1) {
        act.kind = AI_ACT_TRAIN;
        act.arg0 = (int16_t)lookup_symbol(comp, args[0]);
    } else if((strcmp(tok, "build") == 0 ||
               (strcmp(tok, "build-forward") == 0 && comp->ai->script != NULL)) && nargs >= 1) {
        act.kind = AI_ACT_BUILD;
        act.pad = tok[5] != '\0';
        act.arg0 = (int16_t)lookup_symbol(comp, args[0]);
    } else if(strcmp(tok, "research") == 0 && nargs >= 1) {
        act.kind = AI_ACT_RESEARCH;
        act.arg0 = (int16_t)lookup_symbol(comp, args[0]);
    } else if(strcmp(tok, "generate-random-number") == 0 && nargs >= 1) {
        act.kind = AI_ACT_GEN_RAND;
        act.arg1 = lookup_symbol(comp, args[0]);
    } else if((strcmp(tok, "sell-commodity") == 0 || strcmp(tok, "buy-commodity") == 0) &&
              nargs >= 1 && comp->session != NULL && comp->session->rules >= PS2_RULES_MARKET) {
        act.kind = tok[0] == 's' ? AI_ACT_SELL : AI_ACT_BUY;
        act.arg0 = (int16_t)lookup_symbol(comp, args[0]);
    } else if(strcmp(tok, "cc-add-resource") == 0 && nargs >= 2) {
        act.kind = AI_ACT_ADD_RES;
        act.arg0 = (int16_t)lookup_symbol(comp, args[0]);
        act.arg1 = lookup_symbol(comp, args[1]);
    } else {
        int32_t value[4] = {0};
        for(int i = 0; i < nargs; ++i)
            value[i] = lookup_symbol(comp, args[i]);
        if(comp->ai->script == NULL || !ps2_ai_script_action(tok, value, nargs, &act))
            return;
    }
    int aid = alloc_action(comp->ai);
    if(aid >= 0) {
        comp->ai->actions[aid] = act;
        ++(*act_count);
    }
}

static int compile_script(ai_compiler_t *comp, const char *name, int depth);

/* 143AD0, load-random: pairs of a weight out of 100 and a script, of which at
 * most one is loaded. A script without weight is for when none came out. */
static void compile_random(ai_compiler_t *comp, tok_stream_t *ts, int depth) {
    const int roll = ps2_func_1AAB30() % 100 + 1;
    int sum = 0, weight = -1, loaded = 0;
    char tok[64];
    while(next_token(&comp->arc, ts, tok, sizeof tok) && strcmp(tok, ")") != 0) {
        const size_t l = strlen(tok);
        if(tok[0] != '"') {
            weight = atoi(tok);
            continue;
        }
        if(l < 2u || tok[l - 1u] != '"')
            continue;
        tok[l - 1u] = '\0';
        if(!loaded && (weight < 0 || (sum < roll && roll <= sum + weight))) {
            (void)compile_script(comp, tok + 1, depth + 1);
            loaded = 1;
        }
        sum += weight < 0 ? 0 : weight;
        weight = -1;
    }
}

/* 143E00: a rule may have a name before its facts, and several the same. */
static int rule_name(ai_compiler_t *comp, const char *name) {
    int i;
    for(i = 0; i < comp->rule_name_count; ++i)
        if(strncmp(comp->rule_names[i], name, sizeof *comp->rule_names - 1u) == 0)
            return i + 1;
    if(i < 255 && comp->rule_names == NULL)
        comp->rule_names = calloc(255, sizeof *comp->rule_names);
    if(i == 255 || comp->rule_names == NULL) {
        fprintf(stderr, "ps2 ai: too many names of rules\n");
        return 0;
    }
    snprintf(comp->rule_names[i], sizeof *comp->rule_names, "%.39s", name);
    return comp->rule_name_count = i + 1;
}

static int compile_script(ai_compiler_t *comp, const char *name, int depth) {
    uint32_t s_off, e_off;
    tok_stream_t ts;
    char tok[64];
    int i;
    if(depth > 8 || name == NULL || name[0] == '\0')
        return -1;
    for(i = 0; i < comp->seen_count; ++i) {
        if(strcmp(comp->seen_scripts[i], name) == 0)
            return 0;
    }
    if(archive_find_script(&comp->arc, name, &s_off, &e_off) != 0)
        return -1;
    if(comp->seen_count < 96)
        snprintf(comp->seen_scripts[comp->seen_count++], 32, "%.31s", name);

    ts.buf = comp->arc.raw;
    ts.pos = s_off;
    ts.end = e_off;

    while(next_token(&comp->arc, &ts, tok, sizeof tok)) {
        int active = 1;
        for(i = 0; i < comp->cond_sp; ++i) {
            if(!comp->cond_stack[i]) { active = 0; break; }
        }
        if(strcmp(tok, "#load-if-defined") == 0 || strcmp(tok, "#load-if-not-defined") == 0) {
            char sym[64];
            int match = 0;
            if(next_token(&comp->arc, &ts, sym, sizeof sym)) {
                match = eval_directive_symbol(comp, sym);
                if(strcmp(tok, "#load-if-not-defined") == 0)
                    match = !match;
            }
            if(comp->cond_sp < 16)
                comp->cond_stack[comp->cond_sp++] = match;
            continue;
        }
        if(strcmp(tok, "#else") == 0) {
            if(comp->cond_sp > 0)
                comp->cond_stack[comp->cond_sp - 1] = !comp->cond_stack[comp->cond_sp - 1];
            continue;
        }
        if(strcmp(tok, "#end-if") == 0) {
            if(comp->cond_sp > 0)
                --comp->cond_sp;
            continue;
        }
        if(strcmp(tok, "(") != 0)
            continue;
        if(!next_token(&comp->arc, &ts, tok, sizeof tok))
            break;
        if(!active) {
            skip_sexpr(&comp->arc, &ts);
            continue;
        }
        if(strcmp(tok, "load") == 0) {
            char sub[64];
            if(next_token(&comp->arc, &ts, sub, sizeof sub)) {
                size_t l = strlen(sub);
                if(l >= 2u && sub[0] == '"' && sub[l - 1u] == '"') {
                    sub[l - 1u] = '\0';
                    (void)compile_script(comp, sub + 1, depth + 1);
                }
            }
            skip_sexpr(&comp->arc, &ts);
        } else if(strcmp(tok, "load-random") == 0 && comp->session != NULL &&
                  comp->session->rules >= PS2_RULES_PERSONALITY) {
            compile_random(comp, &ts, depth);
        } else if(strcmp(tok, "defconst") == 0) {
            char cname[64], cval[64];
            if(next_token(&comp->arc, &ts, cname, sizeof cname) &&
               next_token(&comp->arc, &ts, cval, sizeof cval))
                add_const(comp, cname, lookup_symbol(comp, cval));
            skip_sexpr(&comp->arc, &ts);
        } else if(strcmp(tok, "defrule") == 0) {
            int fact_nodes[16], nfacts = 0, root = -1, name = 0;
            uint16_t act_start = (uint16_t)comp->ai->action_count;
            uint16_t act_cnt = 0;
            char sub[64];
            while(next_token(&comp->arc, &ts, sub, sizeof sub)) {
                if(strcmp(sub, "=>") == 0 || strcmp(sub, ")") == 0)
                    break;
                if(strcmp(sub, "(") == 0) {
                    int n = parse_cond(comp, &ts);
                    if(n >= 0 && nfacts < 16)
                        fact_nodes[nfacts++] = n;
                } else if(nfacts == 0 && isalpha((unsigned char)sub[0]))
                    name = rule_name(comp, sub);
            }
            if(nfacts == 0) {
                root = alloc_node(comp->ai);
                if(root >= 0) comp->ai->nodes[root] = (ps2_ai_node_t){ .op = AI_OP_TRUE };
            } else {
                root = fact_nodes[0];
                for(i = 1; i < nfacts; ++i) {
                    int p = alloc_node(comp->ai);
                    if(p < 0) break;
                    comp->ai->nodes[p] = (ps2_ai_node_t){
                        .op = AI_OP_AND, .a = (uint16_t)root, .b = fact_nodes[i]
                    };
                    root = p;
                }
            }
            if(strcmp(sub, "=>") == 0) {
                while(next_token(&comp->arc, &ts, sub, sizeof sub)) {
                    if(strcmp(sub, ")") == 0)
                        break;
                    if(strcmp(sub, "(") == 0)
                        parse_action(comp, &ts, &act_cnt);
                }
            }
            if(root >= 0 && act_cnt > 0) {
                int rid = alloc_rule(comp->ai);
                if(rid >= 0) {
                    comp->ai->rules[rid] = (ps2_ai_rule_t){
                        .node_root = (uint16_t)root,
                        .action_start = act_start,
                        .action_count = act_cnt,
                        .disabled = 0,
                        .name = (uint8_t)name
                    };
                }
            }
        } else {
            skip_sexpr(&comp->arc, &ts);
        }
    }
    return 0;
}

static void pick_script_name(const ps2_live_world_t *w, int player,
                             const ai_archive_view_t *arc, char *out, size_t cap) {
    const ps2_scn_world_t *scenario;
    const char *name = NULL;
    size_t len;
    uint32_t s, e;
    out[0] = '\0';
    if(w == NULL || w->session == NULL || player < 2 || player >= PS2_SCN_MAX_PLAYERS)
        return;
    if(w->session->campaign_resource == 0) {
        /* 2E1Dxx passes "RandomGame" (4D08B8) to 2A9830 as the script that
         * 2A98B0 loads; 21A3F0 lowercases it. Its top level loads
         * petersen_constants, map/supplement/groups/resign and then
         * ai_petersen_rules, so compiling the latter alone leaves every
         * defconst unresolved. */
        snprintf(out, cap, "randomgame");
        return;
    }
    scenario = w->session->world;
    if(scenario == NULL) {
        fprintf(stderr, "ps2 ai: missing campaign scenario for player %d\n", player);
        return;
    }
    /* 332450 passes 23A280(source - 1) to the mapped player's script loader. */
    for(int source = 1; source < PS2_SCN_MAX_PLAYERS; ++source) {
        if(scenario->player_map[source] == player) {
            name = scenario->scenario.personality_name[source - 1];
            break;
        }
    }
    if(name == NULL) {
        fprintf(stderr, "ps2 ai: missing campaign AI source for player %d\n", player);
        return;
    }
    if(name[0] == '\0')
        return;
    len = strlen(name);
    if(len >= cap) {
        fprintf(stderr, "ps2 ai: campaign script name exceeds %zu bytes\n", cap - 1);
        return;
    }
    /* 21A3F0 lowercases names before searching the tokenized archive. */
    for(size_t i = 0; i < len; ++i)
        out[i] = (char)tolower((unsigned char)name[i]);
    out[len] = '\0';
    if(archive_find_script(arc, out, &s, &e) != 0) {
        fprintf(stderr, "ps2 ai: missing campaign script '%s' for player %d\n", name, player);
        out[0] = '\0';
        return;
    }
}

static void *ai_trim(void *data, int count, int *capacity, size_t size) {
    void *trimmed;
    if(count <= 0 || count >= *capacity)
        return data;
    trimmed = realloc(data, (size_t)count * size);
    if(trimmed == NULL)
        return data;
    *capacity = count;
    return trimmed;
}

/* 2B6220: at the three easy levels a computer sends fewer soldiers than its
 * script says. No script asks for "do not scale" (0xE5). */
static void ai_set_sn(const ps2_live_world_t *w, ps2_ai_player_t *ai, int sn, int32_t value) {
    static const float part[5] = {1.0f, 1.0f, 0.75f, 0.5f, 0.25f};
    const int difficulty = w != NULL ? w->difficulty : 2;
    if(sn == SN_PCT_ATTACK_SOLDIERS && value > 0 && difficulty >= 0 && difficulty < 5) {
        value = ps2_func_123350((float)value * part[difficulty]);
        if(value == 0)
            value = 1;
    }
    if(ai->units != NULL)
        value = ps2_ai_units_scaled(w, ai, sn, value);
    ai->sn[sn] = value;
}

ps2_ai_player_t *ps2_ai_create_for_player(const ps2_live_world_t *w, int player,
                                          const uint8_t *raw_archive, size_t raw_size) {
    ai_compiler_t comp;
    char sname[32];
    ps2_ai_player_t *ai;
    uint32_t c;

    memset(&comp, 0, sizeof comp);
    if(parse_archive(raw_archive, raw_size, &comp.arc) != 0)
        return NULL;
    pick_script_name(w, player, &comp.arc, sname, sizeof sname);
    if(sname[0] == '\0')
        return NULL;

    ai = calloc(1, sizeof *ai);
    if(ai == NULL)
        return NULL;
    ai->player_index = player;
    for(int i = 0; i < 10; ++i)
        ai->native_production_buildings[i] = -1;
    snprintf(ai->script_name, sizeof ai->script_name, "%s", sname);
    ai->sn[SN_FOOD_PCT] = 50;
    ai->sn[SN_WOOD_PCT] = 35;
    ai->sn[SN_GOLD_PCT] = 10;
    ai->sn[SN_STONE_PCT] = 5;
    ai->sn[SN_CAP_BUILDERS] = 4;
    ai->sn[SN_MILL_MAX_DISTANCE] = 100; /* 2A6BB0 */
    ai->sn[SN_CAMP_MAX_DISTANCE] = 25;
    ai_set_sn(w, ai, SN_PCT_ATTACK_SOLDIERS, 75); /* 2A6BB0, number 0xE4 */
    if(w != NULL && w->session != NULL && w->session->rules >= PS2_RULES_SCRIPTS &&
       ps2_ai_script_create(w, ai) < 0) {
        ps2_ai_release(ai);
        return NULL;
    }

    if(w != NULL && w->session != NULL && w->session->rules >= PS2_RULES_AI_UNITS &&
       !ps2_ai_units_create(w, ai)) {
        ps2_ai_release(ai);
        return NULL;
    }

    if(w != NULL && w->session != NULL && w->session->rules >= PS2_RULES_SITES &&
       !ps2_ai_site_create(ai)) {
        ps2_ai_release(ai);
        return NULL;
    }

    if(w != NULL && w->session != NULL && w->session->rules >= PS2_RULES_PLAN &&
       !ps2_ai_plan_create(ai)) {
        ps2_ai_release(ai);
        return NULL;
    }

    comp.ai = ai;
    comp.civ_id = -1;
    comp.session = w != NULL ? w->session : NULL;
    comp.difficulty = w != NULL ? w->difficulty : 2;
    if(w != NULL && w->session != NULL && w->session->player_civ[player] != NULL) {
        for(c = 0; c < GENIE_CIV_COUNT; ++c) {
            if(w->session->civilizations[c] == w->session->player_civ[player]) {
                comp.civ_id = (int)c;
                break;
            }
        }
    }

    if(compile_script(&comp, sname, 0) != 0) {
        free(comp.consts);
        free(comp.rule_names);
        ps2_ai_release(ai);
        return NULL;
    }
    free(comp.consts);
    free(comp.rule_names);
    /* The tables grow by doubling and are read-only from here on. */
    ai->nodes = ai_trim(ai->nodes, ai->node_count, &ai->node_cap, sizeof *ai->nodes);
    ai->actions = ai_trim(ai->actions, ai->action_count, &ai->action_cap,
                          sizeof *ai->actions);
    ai->rules = ai_trim(ai->rules, ai->rule_count, &ai->rule_cap, sizeof *ai->rules);
    return ai;
}

void ps2_ai_release(ps2_ai_player_t *ai) {
    if(ai == NULL)
        return;
    ps2_ai_script_release(ai);
    free(ai->rules);
    free(ai->nodes);
    free(ai->actions);
    ps2_ai_units_release(ai);
    ps2_ai_site_release(ai);
    ps2_ai_plan_release(ai);
    free(ai);
}

int ps2_func_2A6750(int16_t master_id) {
    switch(master_id) {
    case 109: return 9;
    case 101: return 8;
    case 49: return 7;
    case 84: return 6;
    case 45: return 5;
    case 104: return 4;
    case 82: return 3;
    case 12: return 2;
    case 87: return 1;
    default: return 0;
    }
}

int ps2_func_2A6840(ps2_ai_player_t *self, const ps2_object_t *building) {
    if(self == NULL || building == NULL || building->master == NULL) {
        fprintf(stderr, "ps2 ai: invalid func_2A6840 AI/building/master binding\n");
        return -1;
    }
    self->native_production_buildings[ps2_func_2A6750(building->master->id)] = building->id;
    return 1;
}

int ps2_func_2A6890(const ps2_ai_player_t *self,
                   const ps2_object_registry_t *registry, int32_t category,
                   ps2_object_t **out) {
    int32_t id;
    if(self == NULL || out == NULL || category < 0 || category >= 10) {
        fprintf(stderr, "ps2 ai: invalid func_2A6890 cache/category/output binding\n");
        return -1;
    }
    id = self->native_production_buildings[category];
    if(id == -1) {
        *out = NULL;
        return 0;
    }
    if(id >= 0 && (registry == NULL || registry->capacity <= 0 ||
                  registry->capacity > PS2_OBJECT_REGISTRY_CAPACITY)) {
        fprintf(stderr, "ps2 ai: invalid func_2A6890 registry binding\n");
        return -1;
    }
    *out = ps2_func_332E60(registry, id);
    return *out != NULL;
}

static int cmp_i32(int32_t lhs, uint8_t cmp, int32_t rhs) {
    switch(cmp) {
    case AI_CMP_EQ: return lhs == rhs;
    case AI_CMP_NE: return lhs != rhs;
    case AI_CMP_LT: return lhs < rhs;
    case AI_CMP_LE: return lhs <= rhs;
    case AI_CMP_GT: return lhs > rhs;
    case AI_CMP_GE: return lhs >= rhs;
    default: return 0;
    }
}

/* 2B0D70 files these classes in the tactical AI's soldier list (+0xD4). */
static int is_soldier(const ps2_object_t *o) {
    int c;
    if(o == NULL || o->master == NULL || o->state != 2)
        return 0;
    c = o->master->unit_class;
    return c == 0 || c == 6 || c == 12 || c == 13 || c == 18 ||
           (c >= 23 && c <= 26) || c == 28 || c == 35 || c == 36 ||
           (c >= 43 && c <= 47) || c == 50 || c == 51 || (c >= 54 && c <= 57);
}

/* The original counts a soldier as attacking while an attack group (tactic
 * 100) holds it. In games without groups a soldier with an order stands in for
 * a grouped one. `attacking` is -1 for all, 0 for free, 1 for grouped. */
static int count_soldiers(const ps2_live_world_t *w, int p, int attacking) {
    const ps2_object_list_t *list = &w->players[p].objects;
    int count = 0;
    for(int16_t i = 0; i < list->count; ++i) {
        const ps2_object_t *o = list->items[i];
        if(is_soldier(o) && (attacking < 0 ||
           attacking == (w->ai_players[p] != NULL && w->ai_players[p]->units != NULL
                             ? ps2_ai_units_attacking(w->ai_players[p], o->id)
                             : o->fCC != NULL && o->fCC->head != NULL)))
            ++count;
    }
    return count;
}

static int count_player_units(const ps2_live_world_t *w, int p, int16_t master_id,
                              int is_building, int include_training) {
    const ps2_object_player_t *pl = &w->players[p];
    int16_t i;
    int cnt = 0;
    for(i = 0; i < pl->objects.count; ++i) {
        const ps2_object_t *o = pl->objects.items[i];
        if(o == NULL || o->master == NULL || o->state > 2)
            continue;
        if(is_building && o->master->type != GENIE_UNIT_BUILDING)
            continue;
        if(!include_training && o->state != 2)
            continue;
        /* 28B670 reads id 83 from the villager total (+0x1A5C): villagers
         * change master with their task. */
        if(master_id < 0 || o->master->id == master_id ||
           (master_id == 83 && !is_building && o->master->unit_class == 4))
            ++cnt;
        if(include_training && !is_building && o->master->type == GENIE_UNIT_BUILDING &&
           o->f150 != NULL) {
            for(uint8_t q = 0; q < o->f157; ++q) {
                if(o->f150[q].id == master_id)
                    cnt += o->f150[q].count;
            }
        }
    }
    return cnt;
}

static int16_t native_tech_status(const ps2_live_world_t *w, int p, int16_t tid) {
    if(tid < 0 || tid >= w->native_tech_count || w->native_tech_states[p] == NULL ||
       tid >= w->native_player_tech_count[p])
        return -1;
    return w->native_tech_states[p][tid].status;
}

static int16_t native_tech_location(const ps2_live_world_t *w, int16_t tid) {
    const uint8_t *r = w->native_tech_defs[tid].bytes + 0x36;
    return (int16_t)(r[0] | (r[1] << 8));
}

static int player_age(const ps2_live_world_t *w, int p) {
    if(native_tech_status(w, p, 103) == 3) return 3;
    if(native_tech_status(w, p, 102) == 3) return 2;
    if(native_tech_status(w, p, 101) == 3) return 1;
    return 0;
}

/* 203010: what a master stands for once upgraded, or its first annex. */
static int ai_available(const ps2_object_player_t *pl, int32_t id) {
    const ps2_object_master_t *m;
    if(id < 0 || (size_t)id >= pl->master_count || (m = pl->master[id]) == NULL)
        return 0;
    id = m->id;
    if(id < 0 || (size_t)id >= pl->master_count || (m = pl->master[id]) == NULL)
        return 0;
    if(m->type == GENIE_UNIT_BUILDING && m->f1A0 != -1) {
        if(m->f1A0 < 0 || (size_t)m->f1A0 >= pl->master_count ||
           (m = pl->master[m->f1A0]) == NULL)
            return 0;
        id = m->id;
        if(id < 0 || (size_t)id >= pl->master_count || (m = pl->master[id]) == NULL)
            return 0;
    }
    return m->f42 != 0;
}

static const int16_t *ai_line(int32_t id) {
    for(size_t i = 0; i < sizeof ai_lines / sizeof *ai_lines; ++i)
        if(ai_lines[i].line == id)
            return ai_lines[i].unit;
    return NULL;
}

/* 298880: the last available unit of a line; other ids when available. */
int32_t ps2_ai_best_unit(const ps2_object_player_t *pl, int32_t id) {
    const int16_t *unit = ai_line(id);
    int32_t best = -1;
    if(unit == NULL)
        return ai_available(pl, id) ? id : -1;
    for(int i = 0; i < 5 && unit[i] != 0; ++i)
        if(ai_available(pl, unit[i]))
            best = unit[i];
    return best;
}

/* 297C20 and 298100: orders name the first unit of the line. */
int32_t ps2_ai_base_unit(int32_t id) {
    for(size_t i = 0; i < sizeof ai_lines / sizeof *ai_lines; ++i)
        for(int k = 0; k < 5 && ai_lines[i].unit[k] != 0; ++k)
            if(ai_lines[i].unit[k] == id)
                return ai_lines[i].unit[0];
    return id;
}

static int count_line(const ps2_live_world_t *w, int p, int32_t id, int is_building,
                      int include_training) {
    const int16_t *unit = ai_line(id);
    int count = 0;
    if(unit == NULL)
        return id < 0 ? 0 : count_player_units(w, p, (int16_t)id, is_building, include_training);
    for(int i = 0; i < 5 && unit[i] != 0; ++i)
        count += count_player_units(w, p, unit[i], is_building, include_training);
    return count;
}

/* 28A2C0 reads a rival's buildings from what the computer has seen (2A0950).
 * Before PS2_RULES_MINDS there was no such memory: those on explored tiles. */
static int count_seen(const ps2_live_world_t *w, int p, int other, int32_t id) {
    const ps2_object_list_t *list = &w->players[other].objects;
    const int16_t *unit = ai_line(id), one[2] = {(int16_t)id, 0};
    int count = 0;
    if(other == p || (w->diplomacy[p][other] == 0 && w->diplomacy[other][p] == 0))
        return count_line(w, other, id, 1, 1);
    if(unit == NULL)
        unit = one;
    if(w->session->rules >= PS2_RULES_MINDS && w->ai_players[p] != NULL &&
       w->ai_players[p]->units != NULL) {
        const ps2_ai_units_t *u = w->ai_players[p]->units;
        for(int32_t i = 0; i < u->sighting_count; ++i)
            for(int k = 0; k < (unit == one ? 1 : 5) && unit[k] != 0; ++k)
                count += u->sightings[i].player == other && u->sightings[i].counted &&
                         u->sightings[i].master == unit[k];
        return count;
    }
    for(int16_t i = 0; i < list->count; ++i) {
        const ps2_object_t *o = list->items[i];
        if(o == NULL || o->master == NULL || o->state > 2 ||
           o->master->type != GENIE_UNIT_BUILDING || w->visibility[p] == NULL ||
           ps2_func_1378C0(w->visibility[p], ps2_func_123350(o->x), ps2_func_123350(o->y)) <= 0)
            continue;
        for(int k = 0; k < 5 && unit[k] != 0; ++k) {
            if(o->master->id == unit[k]) {
                ++count;
                break;
            }
            if(unit == one)
                break;
        }
    }
    return count;
}

static int count_classes(const ps2_live_world_t *w, int p, uint64_t classes, int unfinished) {
    const ps2_object_list_t *list = &w->players[p].objects;
    int count = 0;
    for(int16_t i = 0; i < list->count; ++i) {
        const ps2_object_t *o = list->items[i];
        if(o != NULL && o->master != NULL && (o->state == 2 || (unfinished && o->state < 2)) &&
           o->master->unit_class >= 0 && o->master->unit_class < 64 &&
           (classes >> o->master->unit_class & 1) != 0)
            ++count;
    }
    return count;
}

/* What 29EC20, 29F740 and 2A0B30 keep about the resources a computer has seen:
 * the distance from the nearest one of each kind to a building that takes it,
 * whether sheep or bushes are close to one, and which kinds were found. The
 * port looks at them again on each turn.
 * Computers that do not explore (PS2_RULES_AI_UNITS) know the whole map. */
typedef struct {
    int distance[4]; /* +360: food, wood, stone, gold; -1 none */
    const ps2_object_t *nearest[4]; /* +370 */
    int found;       /* one bit for each */
    int food_near;
} ai_resources_t;

static ai_resources_t ai_now; /* of the player whose rules are running */

/* 29F260: a building takes what is on its own land. The zones are those of a
 * villager; NULL before PS2_RULES_MINDS or without one. */
static const ps2_object_t *ai_walker(const ps2_live_world_t *w, int p) {
    const ps2_object_list_t *own = &w->players[p].objects;
    for(int16_t i = 0; i < own->count && w->session->rules >= PS2_RULES_MINDS; ++i)
        if(own->items[i] != NULL && own->items[i]->master != NULL && own->items[i]->state == 2 &&
           own->items[i]->master->unit_class == 4)
            return own->items[i];
    return NULL;
}

static int ai_zone(ps2_live_world_t *w, const ps2_object_t *walker, const ps2_object_t *o) {
    return walker == NULL ? 0 : ps2_ai_units_zone_at(w, walker, ps2_func_123350(o->x),
                                                     ps2_func_123350(o->y));
}

static void ai_look(ps2_live_world_t *w, const ps2_ai_player_t *ai, ai_resources_t *out) {
    const ps2_object_t *walker = ai_walker(w, ai->player_index);
    const ps2_object_list_t *lists[2] = {&w->players[0].objects, &w->players[0].flag1_objects};
    const ps2_object_list_t *own = &w->players[ai->player_index].objects;
    struct { float x, y; int kinds, zone; } sites[32];
    int count = 0, town = -1;
    float near[4] = {INFINITY, INFINITY, INFINITY, INFINITY};
    *out = (ai_resources_t){.distance = {-1, -1, -1, -1}, .found = ai->sn[AI_RESOURCES_FOUND]};
    for(int16_t i = 0; i < own->count && count < 32; ++i) {
        const ps2_object_t *o = own->items[i];
        int kinds;
        if(o == NULL || o->master == NULL || o->state != 2)
            continue;
        switch(o->master->id) { /* 29F260 */
        case 109: kinds = 15; break;
        case 68: kinds = 1; break;
        case 562: kinds = 2; break;
        case 584: kinds = 12; break;
        default: continue;
        }
        if(kinds == 15 && town < 0)
            town = count;
        sites[count].x = o->x;
        sites[count].y = o->y;
        sites[count].zone = ai_zone(w, walker, o);
        sites[count++].kinds = kinds;
    }
    for(int k = 0; k < 2; ++k)
        for(int16_t i = 0; i < lists[k]->count; ++i) {
            const ps2_object_t *o = lists[k]->items[i];
            float best = w->session->rules >= PS2_RULES_MINDS ? 255.0f * 255.0f : INFINITY, reach;
            int kind;
            if(o == NULL || o->master == NULL || o->state > 3 || o->carried_amount <= 0.0f ||
               (ai->units != NULL && !ps2_ai_units_knows(w, ai->player_index, o)))
                continue;
            switch(o->master->unit_class) {
            case 7: case 9: case 10: case 58: kind = 0; break;
            case 15: kind = 1; break;
            case 8: kind = 2; break;
            case 32: kind = 3; break;
            default: continue;
            }
            const int zone = ai_zone(w, walker, o);
            for(int s = 0; s < count; ++s)
                if((sites[s].kinds >> kind & 1) != 0 && sites[s].zone == zone) {
                    float dx = sites[s].x - o->x, dy = sites[s].y - o->y;
                    best = fminf(best, dx * dx + dy * dy);
                }
            if(best < near[kind]) {
                near[kind] = best;
                out->nearest[kind] = o;
            }
            if(kind == 0 && o->master->unit_class != 9 && o->master->unit_class != 10 &&
               best < 81.0f)
                out->food_near = 1;
            if((out->found >> kind & 1) != 0 || (kind == 0 && o->master->unit_class != 7))
                continue;
            reach = (float)ai->sn[kind == 0 ? SN_MILL_MAX_DISTANCE : SN_CAMP_MAX_DISTANCE];
            if(kind == 1 || town < 0 ||
               (sites[town].x - o->x) * (sites[town].x - o->x) +
               (sites[town].y - o->y) * (sites[town].y - o->y) < reach * reach)
                out->found |= 1 << kind;
        }
    for(int k = 0; k < 4; ++k)
        if(near[k] < INFINITY)
            out->distance[k] = ps2_func_123350(fminf(sqrtf(near[k]), 255.0f));
}

/* 2896C0: seconds since the event of the current age, or since the start. */
static int32_t ai_age_time(const ps2_live_world_t *w, int p) {
    const int age = player_age(w, p);
    uint32_t now = w->world_time_ms / 1000u;
    if(age > 0)
        for(const ps2_event_t *e = w->score_event_head[p]; e != NULL; e = e->next)
            if(e->kind == (uint8_t)(age - 1))
                return (int32_t)(now - e->timestamp / 1000u);
    return (int32_t)now;
}

/* 2A6540: the buildings that neither research nor train. The next one after the
 * last that worked takes its turn; an order to a busy one would cancel what it
 * is doing. */
static ps2_object_t *find_player_building_for_cmd(const ps2_live_world_t *w, int p,
                                                  int16_t loc_master) {
    const ps2_object_list_t *pl = &w->players[p].objects;
    const ps2_ai_player_t *ai = w->ai_players[p];
    const int32_t last = ai != NULL ?
        ai->native_production_buildings[ps2_func_2A6750(loc_master)] : -1;
    ps2_object_t *first = NULL, *previous = NULL, *latest = NULL;
    int count = 0;
    for(int16_t i = 0; i < pl->count && count < 16; ++i) {
        ps2_object_t *b = pl->items[i];
        int16_t kind = 0, id, pct;
        int busy;
        if(b == NULL || b->state != 2 || b->master == NULL ||
           b->master->type != GENIE_UNIT_BUILDING || b->master->id != loc_master ||
           b->fCC == NULL || b->f12C == NULL || b->f14C == NULL)
            continue;
        busy = ps2_func_26EC90(b, &kind, &id, &pct, NULL, 0);
        if(busy < 0 || (busy != 0 && kind == 0x67) || ps2_func_270900(b, &id, &pct) != 0)
            continue;
        if(first == NULL)
            first = b;
        if(previous != NULL && previous->id == last)
            return b;
        previous = latest = b;
        ++count;
    }
    return last == -1 || ps2_func_332E60(&w->registry, last) == NULL ? latest : first;
}

/* 296490 and 2964E0: a building that can start it now. */
static int can_work(const ps2_live_world_t *w, int p, int16_t location) {
    return w->session != NULL && w->session->rules >= PS2_RULES_MINDS
               ? find_player_building_for_cmd(w, p, location) != NULL
               : count_player_units(w, p, location, 1, 0) > 0;
}

static int eval_script(const ps2_live_world_t *w, const ps2_ai_player_t *ai,
                       const ps2_ai_node_t *nd, int who) {
    const int32_t value = ps2_ai_script_value(w, ai, nd->op, who, nd->a, nd->b);
    return nd->op >= PS2_AI_FACT_TRIBUTE ? cmp_i32(value, nd->cmp, nd->b) : value != 0;
}

static int eval_player(const ps2_live_world_t *w, const ps2_ai_player_t *ai,
                       const ps2_ai_node_t *nd, int q) {
    const ps2_object_player_t *other;
    const int p = ai->player_index;
    if(q < 0 || (size_t)q >= w->registry.player_count || q >= PS2_SCN_MAX_PLAYERS)
        return 0;
    other = &w->players[q];
    switch(nd->op) {
    case AI_OP_PLAYER_IN_GAME: return other->fBA6 == 0;
    case AI_OP_PLAYER_COMPUTER: return other->resource_f00 != 0;
    case AI_OP_PLAYER_HUMAN: return other->resource_f00 == 0;
    case AI_OP_PLAYER_CIV:
        return w->session != NULL && nd->b >= 0 && nd->b < (int)GENIE_CIV_COUNT &&
               w->session->player_civ[q] != NULL &&
               w->session->civilizations[nd->b] == w->session->player_civ[q];
    case AI_OP_PLAYER_STANCE: return q != p && w->diplomacy[q][p] == nd->b;
    case AI_OP_STANCE_TOWARD: return w->diplomacy[p][q] == nd->b;
    case AI_OP_PLAYER_AGE: return cmp_i32(player_age(w, q), nd->cmp, nd->b);
    case AI_OP_PLAYER_POP:
        return cmp_i32(ps2_func_123350(other->resources[11]), nd->cmp, nd->b);
    case AI_OP_PLAYER_MIL_POP:
        return cmp_i32(ps2_func_123350(other->resources[40]), nd->cmp, nd->b);
    case AI_OP_PLAYER_CIV_POP:
        return cmp_i32(ps2_func_123350(other->resources[37]), nd->cmp, nd->b);
    case AI_OP_PLAYER_UNIT_COUNT:
        return cmp_i32(count_line(w, q, (int16_t)nd->a, 0, 0), nd->cmp, nd->b);
    case AI_OP_PLAYER_BLD_COUNT:
        return cmp_i32(count_line(w, q, (int16_t)nd->a, 1, 1), nd->cmp, nd->b);
    case AI_OP_PLAYER_BUILDINGS: /* 288E40: what villagers made, +1B1E */
        return cmp_i32(w->players[q].counts_a.train_118, nd->cmp, nd->b);
    case AI_OP_PLAYER_BLD_SEEN:
        return cmp_i32(count_seen(w, p, q, (int16_t)nd->a), nd->cmp, nd->b);
    default: return eval_script(w, ai, nd, q);
    }
}

/* 2807D0: whether `other` is one of the players an any-* or every-* names. */
int ps2_ai_fits(const ps2_live_world_t *w, int p, int who, int q) {
    const int computer = w->players[q].resource_f00 != 0, stance = w->diplomacy[p][q];
    switch(who) {
    case -101: case -201: return q != p && stance == 0;
    case -102: case -202: return computer;
    case -103: return q != p && computer && stance == 0;
    case -104: return computer && stance == 3;
    case -105: return computer && stance == 1;
    case -106: case -203: return stance == 3;
    case -107: case -204: return !computer;
    case -108: return q != p && !computer && stance == 0;
    case -109: return !computer && stance == 3;
    case -110: return !computer && stance == 1;
    default: return stance == 1;
    }
}

static int8_t ai_matched[11]; /* D90160: whom each any-* of this rule found */
static int ai_built;          /* 4E3414: one building for each run of the rules */

/* 2855F0 and its copies: "any" needs one player that fits, "every" all of them. */
static int eval_players(const ps2_live_world_t *w, const ps2_ai_player_t *ai,
                        const ps2_ai_node_t *nd) {
    const int p = ai->player_index, who = nd->c;
    const int every = who <= -201 && who >= -205;
    if(who > -101 || who < -205 || (who < -111 && !every))
        return eval_player(w, ai, nd, who);
    for(int q = 1; q < (int)w->registry.player_count && q < PS2_SCN_MAX_PLAYERS; ++q) {
        if(ps2_ai_fits(w, p, who, q) && eval_player(w, ai, nd, q) != every) {
            if(!every)
                ai_matched[-101 - who] = (int8_t)q;
            return !every;
        }
    }
    return every;
}

/* 2E5980 and 2E59E0: neither what is reserved nor what is set aside is for sale. */
static float free_resource(const ps2_live_world_t *w, const ps2_object_player_t *pl, int id) {
    return w->session != NULL && w->session->rules >= PS2_RULES_MINDS
               ? pl->resources[id] - pl->resource_f3C[id] - pl->resource_f4C[id]
               : pl->resources[id];
}

static int eval_node(const ps2_live_world_t *w, const ps2_ai_player_t *ai,
                     uint16_t idx, int depth) {
    const ps2_ai_node_t *nd;
    const ps2_object_player_t *pl = &w->players[ai->player_index];
    int p = ai->player_index;
    if(depth > 24 || idx >= (uint16_t)ai->node_count)
        return 0;
    nd = &ai->nodes[idx];
    switch(nd->op) {
    case AI_OP_TRUE: return 1;
    case AI_OP_FALSE: return 0;
    case AI_OP_NOT: return !eval_node(w, ai, nd->a, depth + 1);
    case AI_OP_AND:
        return eval_node(w, ai, nd->a, depth + 1) &&
               eval_node(w, ai, (uint16_t)nd->b, depth + 1);
    case AI_OP_OR:
        return eval_node(w, ai, nd->a, depth + 1) ||
               eval_node(w, ai, (uint16_t)nd->b, depth + 1);
    case AI_OP_AGE: return cmp_i32(player_age(w, p), nd->cmp, nd->b);
    case AI_OP_FOOD: return cmp_i32((int32_t)pl->resources[0], nd->cmp, nd->b);
    case AI_OP_WOOD: return cmp_i32((int32_t)pl->resources[1], nd->cmp, nd->b);
    case AI_OP_STONE: return cmp_i32((int32_t)pl->resources[2], nd->cmp, nd->b);
    case AI_OP_GOLD: return cmp_i32((int32_t)pl->resources[3], nd->cmp, nd->b);
    case AI_OP_POP: return cmp_i32((int32_t)pl->resources[11], nd->cmp, nd->b);
    case AI_OP_POP_HEADROOM: /* 28AFA0: round(r32 - (r11 + r4)) */
        return cmp_i32(ps2_func_123350(pl->resources[32] -
                                       (pl->resources[11] + pl->resources[4])),
                       nd->cmp, nd->b);
    case AI_OP_HOUSE_HEADROOM: /* 289EC0: round(r4) */
        return cmp_i32(ps2_func_123350(pl->resources[4]), nd->cmp, nd->b);
    case AI_OP_MIL_POP:
        return cmp_i32((int32_t)pl->resources[40], nd->cmp, nd->b);
    case AI_OP_CIV_POP:
        return cmp_i32((int32_t)pl->resources[37], nd->cmp, nd->b);
    case AI_OP_UNIT_COUNT:
        return cmp_i32(count_line(w, p, (int16_t)nd->a, 0, 0), nd->cmp, nd->b);
    case AI_OP_UNIT_TOTAL:
        return cmp_i32(count_line(w, p, (int16_t)nd->a, 0, 1), nd->cmp, nd->b);
    case AI_OP_BLD_COUNT:
        return cmp_i32(count_line(w, p, (int16_t)nd->a, 1, 0), nd->cmp, nd->b);
    case AI_OP_BLD_TOTAL:
        return cmp_i32(count_line(w, p, (int16_t)nd->a, 1, 1), nd->cmp, nd->b);
    case AI_OP_CAN_TRAIN: { /* 288C80 */
        int32_t mid = ps2_ai_best_unit(pl, nd->b);
        return mid >= 0 && ps2_func_2E01E0(pl, (int16_t)mid, 1.0f, NULL, 0, 1, !nd->a) > 0 &&
               can_work(w, p, pl->master[mid]->train_location);
    }
    case AI_OP_CAN_BUILD: { /* 288400, and no such building waiting (2847C0) */
        int32_t mid = nd->b;
        if((ai->script != NULL && ai_built) || mid == 72 || mid == 117 || mid == 155 || mid == 487 || mid == -399 ||
           (mid = ps2_ai_best_unit(pl, mid)) < 0)
            return 0;
        if(ai->plan != NULL)
            return ps2_func_2E01E0(pl, (int16_t)mid, 1.0f, NULL, 1, 1, !nd->a) > 0 &&
                   !ps2_ai_plan_waiting(ai, ps2_ai_base_unit(mid));
        return ps2_func_2E01E0(pl, (int16_t)mid, 1.0f, NULL, 1, 1, !nd->a) > 0 &&
               count_player_units(w, p, (int16_t)mid, 1, 1) <=
                   count_player_units(w, p, (int16_t)mid, 1, 0);
    }
    case AI_OP_XOR:
        return eval_node(w, ai, nd->a, depth + 1) !=
               eval_node(w, ai, (uint16_t)nd->b, depth + 1);
    case AI_OP_ZERO: return cmp_i32(0, nd->cmp, nd->b);
    case AI_OP_AGE_TIME: return cmp_i32(ai_age_time(w, p), nd->cmp, nd->b);
    case AI_OP_TECH_AVAILABLE: return native_tech_status(w, p, (int16_t)nd->b) == 1;
    case AI_OP_TECH_DONE: return native_tech_status(w, p, (int16_t)nd->b) == 3;
    case AI_OP_AVAILABLE: return ps2_ai_best_unit(pl, nd->b) >= 0;
    case AI_OP_AFFORD_UNIT:
    case AI_OP_AFFORD_BUILDING: { /* 288380, 2881F0: the cost alone */
        int32_t mid = ai_line(nd->b) != NULL ? ps2_ai_best_unit(pl, nd->b) : nd->b;
        return mid >= 0 && (size_t)mid < pl->master_count && pl->master[mid] != NULL &&
               ps2_func_2E01E0(pl, (int16_t)mid, 1.0f, NULL, 1, 1, 1) > 0;
    }
    case AI_OP_START_RESOURCES:
        return cmp_i32(w->session != NULL ? ai_starting_resources(w->session) : 1, nd->cmp, nd->b);
    case AI_OP_MAP_TYPE: return w->session != NULL && w->session->map_id == nd->b;
    case AI_OP_IDLE_FARMS: /* 289F70: farms less farmers of both kinds */
        return cmp_i32(count_player_units(w, p, 50, 0, 0) - count_player_units(w, p, 259, 0, 1) -
                       count_player_units(w, p, 214, 0, 1), nd->cmp, nd->b);
    case AI_OP_BUILDING_OBJECTS: /* 28BC80 */
        return cmp_i32(count_classes(w, p, UINT64_C(1) << 3 | UINT64_C(1) << 27 |
                                     UINT64_C(1) << 39 | UINT64_C(1) << 49 | UINT64_C(1) << 52, 1),
                       nd->cmp, nd->b);
    case AI_OP_WARBOATS: /* 28BB30 */
    case AI_OP_DEFEND_WARBOATS: { /* 2898E0: without those of the groups that attack */
        const int minds = w->session != NULL && w->session->rules >= PS2_RULES_MINDS;
        int boats = count_classes(w, p, UINT64_C(1) << 22 | (minds ? UINT64_C(1) << 53 : 0), 0);
        if(minds && nd->op == AI_OP_DEFEND_WARBOATS)
            boats -= ps2_ai_units_boats_away(ai);
        return cmp_i32(boats, nd->cmp, nd->b);
    }
    case AI_OP_CAN_RESEARCH: {
        int16_t tid = (int16_t)nd->b;
        if(native_tech_status(w, p, tid) != 1 ||
           !can_work(w, p, native_tech_location(w, tid)))
            return 0;
        if(ai->script != NULL && !ps2_ai_script_can_research(w, p, tid, nd->a))
            return 0;
        /* 2D3EA0 with charge 0 only checks availability and cost. */
        return ps2_func_2D3EA0(pl->technology, tid, 0, NULL, -1) > 0;
    }
    case AI_OP_GOAL: return ai->goals[nd->a & 63u] == nd->b;
    case AI_OP_TIMER: {
        int t = nd->b & 15;
        return ai->timer_enabled[t] && w->world_time_ms >= ai->timer_trigger_ms[t];
    }
    case AI_OP_UNDER_ATTACK: return 0;
    case AI_OP_GAME_TIME: return cmp_i32((int32_t)(w->world_time_ms / 1000u), nd->cmp, nd->b);
    case AI_OP_RANDOM_NUM: return cmp_i32(ai->last_rand, nd->cmp, nd->b);
    case AI_OP_DIFFICULTY: return cmp_i32(w->difficulty, nd->cmp, nd->b);
    case AI_OP_CIV_SELECTED: /* 289370 */
        return nd->b >= 0 && (w->session == NULL || w->session->rules < PS2_RULES_MINDS ||
                              (nd->b < (int)GENIE_CIV_COUNT && w->session->player_civ[p] != NULL &&
                               w->session->civilizations[nd->b] == w->session->player_civ[p]));
    case AI_OP_SN: return cmp_i32(ai->sn[nd->a & 127u], nd->cmp, nd->b);
    case AI_OP_EVENT:
        return nd->b >= 0 && nd->b < 256 && w->ai_events[nd->b] != 0;
    case AI_OP_PLAYER_IN_GAME:
    case AI_OP_PLAYER_COMPUTER:
    case AI_OP_PLAYER_HUMAN:
    case AI_OP_PLAYER_CIV:
    case AI_OP_PLAYER_STANCE:
    case AI_OP_STANCE_TOWARD:
    case AI_OP_PLAYER_AGE:
    case AI_OP_PLAYER_POP:
    case AI_OP_PLAYER_MIL_POP:
    case AI_OP_PLAYER_CIV_POP:
    case AI_OP_PLAYER_UNIT_COUNT:
    case AI_OP_PLAYER_BLD_COUNT:
    case AI_OP_PLAYER_BUILDINGS:
    case AI_OP_PLAYER_BLD_SEEN: return eval_players(w, ai, nd);
    case AI_OP_SOLDIERS: return cmp_i32(count_soldiers(w, p, -1), nd->cmp, nd->b);
    case AI_OP_ATTACK_SOLDIERS: return cmp_i32(count_soldiers(w, p, 1), nd->cmp, nd->b);
    case AI_OP_DEFEND_SOLDIERS: return cmp_i32(count_soldiers(w, p, 0), nd->cmp, nd->b);
    case AI_OP_DROPSITE_DIST:
        return nd->a < 4 && cmp_i32(ai_now.distance[nd->a], nd->cmp, nd->b);
    case AI_OP_FOUND: return nd->b >= 0 && nd->b < 4 && (ai_now.found >> nd->b & 1) != 0;
    case AI_OP_FOOD_TOO_FAR: return !ai_now.food_near;
    case AI_OP_MULTI: /* 28BD80 */
        return w->session != NULL && w->session->rules >= PS2_RULES_MINDS &&
               w->session->people != 0;
    case AI_OP_CAN_SELL: /* 288BF0 */
        return nd->b >= 0 && nd->b < 3 && count_player_units(w, p, 84, 1, 0) > 0 &&
               free_resource(w, pl, nd->b) >= 100.0f;
    case AI_OP_CAN_BUY: { /* 288A20 */
        int price = nd->b >= 0 && nd->b < 3 && count_player_units(w, p, 84, 1, 0) > 0
                        ? ps2_live_world_market_price(w, p, nd->b, 1) : -1;
        return price >= 0 && (float)price <= free_resource(w, pl, 3);
    }
    case AI_OP_SELL_PRICE: /* 2894F0 and 289440 */
    case AI_OP_BUY_PRICE:
        return nd->a < 3 &&
               cmp_i32(ps2_live_world_market_price(w, p, nd->a, nd->op == AI_OP_BUY_PRICE),
                       nd->cmp, nd->b);
    case PS2_AI_FACT_TAUNT:
    case PS2_AI_FACT_TRIBUTE:
    case PS2_AI_FACT_TRIBUTE_MEMORY: return eval_players(w, ai, nd);
    default: return nd->op >= PS2_AI_FACT_OP && eval_script(w, ai, nd, nd->c);
    }
}

/* Games before PS2_RULES_SITES; `forward`, when there is one, is the middle. */
static int find_old_site(ps2_live_world_t *w, int p, int16_t mid, const float *forward,
                           float *ox, float *oy) {
    const ps2_object_player_t *pl = &w->players[p];
    const ps2_object_master_t *m;
    const ps2_object_t *anchor = NULL;
    float gap, frac;
    int16_t i;
    int ring, active, kind, found = -1;
    if(mid < 0 || (size_t)mid >= pl->master_count || (m = pl->master[mid]) == NULL)
        return -1;
    gap = m->size_x + 1.0f;
    frac = fmodf(m->size_x, 1.0f) != 0.0f ? 0.5f : 0.0f;
    for(i = 0; i < pl->objects.count; ++i) {
        const ps2_object_t *o = pl->objects.items[i];
        if(o != NULL && o->state == 2 && o->master != NULL &&
           o->master->id == 109) {
            anchor = o;
            break;
        }
    }
    if(anchor == NULL && pl->objects.count > 0)
        anchor = pl->objects.items[0];
    if(anchor == NULL)
        return -1;
    /* A mill or camp goes next to the closest resource it would take. */
    kind = mid == 68 ? 0 : mid == 562 ? 1 : mid == 584 ?
        (ai_now.distance[2] > ai_now.distance[3] ? 2 : 3) : -1;
    if(kind >= 0 && ai_now.nearest[kind] != NULL && ai_now.distance[kind] > 4)
        anchor = ai_now.nearest[kind];
    else
        kind = -1;

    active = w->active_player;
    w->active_player = p;
    for(ring = kind >= 0 || forward != NULL ? 1 : 4; ring <= 20 && found != 0; ++ring) {
        int cx = (int)(forward != NULL ? forward[0] : anchor->x);
        int cy = (int)(forward != NULL ? forward[1] : anchor->y);
        for(int k = 0; k < ring * 8 && found != 0; ++k) {
            int side = k / (ring * 2), off = k % (ring * 2) - ring;
            int mx = side == 0 ? cx + off : side == 1 ? cx + ring :
                     side == 2 ? cx - off : cx - ring;
            int my = side == 0 ? cy - ring : side == 1 ? cy + off :
                     side == 2 ? cy + ring : cy - off;
            float tx = (float)mx + frac, ty = (float)my + frac;
            uint8_t ter;
            int busy = 0;
            if(mx < 2 || my < 2 || mx >= w->map_copy.width - 2 ||
               my >= w->map_copy.height - 2)
                continue;
            ter = w->map_copy.tiles[my * w->map_copy.width + mx].terrain;
            if(ter == 1 || ter == 4 || ter == 10 || ter == 13 || ter == 19 ||
               ter == 22 || ter == 23)
                continue;
            /* Leave walking room between buildings. */
            for(int q = 0; q < PS2_SCN_MAX_PLAYERS && !busy; ++q)
            for(int16_t j = 0; j < w->players[q].objects.count && !busy; ++j) {
                const ps2_object_t *o = w->players[q].objects.items[j];
                if(o != NULL && o->state <= 2 && o->master != NULL &&
                   o->master->type == GENIE_UNIT_BUILDING) {
                    float ddx = fabsf(o->x - tx), ddy = fabsf(o->y - ty);
                    if(ddx < gap + o->master->size_x && ddy < gap + o->master->size_y)
                        busy = 1;
                }
            }
            if(busy || ps2_live_world_site_clear(w, mid, tx, ty) != 1)
                continue;
            *ox = tx;
            *oy = ty;
            found = 0;
        }
    }
    w->active_player = active;
    return found;
}

/* 29FE60: what a mining camp is wanted for most. */
static int ai_mine_for(const ps2_ai_player_t *ai) {
    return ai_now.distance[3] > ai->script->state.number[0xA6] ? 3 :
           ai_now.distance[2] > ai->script->state.number[0xA5] ? 2 : -1;
}

static int find_build_site(ps2_live_world_t *w, ps2_ai_player_t *ai, int16_t mid,
                           const float *forward, float *ox, float *oy) {
    if(ai->sites == NULL)
        return find_old_site(w, ai->player_index, mid, forward, ox, oy);
    return ps2_ai_site_find(w, ai, mid, forward, ai_mine_for(ai), ox, oy) == 1 ? 0 : -1;
}

/* 2BA160: a place was found for something of the plan. */
static int ai_place_planned(ps2_live_world_t *w, ps2_ai_player_t *ai, ps2_ai_plan_item_t *item,
                            const float at[2]) {
    ps2_object_t *who = ps2_ai_plan_builder(w, ai, at[0], at[1]), *b;
    int id;
    if(who == NULL)
        return 0;
    id = ps2_live_world_place_building_with(w, ai->player_index, item->type, at[0], at[1], who);
    if(id == -1)
        return -1;
    if(id <= 0) /* 2CD150 */
        return ps2_ai_plan_failed(w, ai, at[0], at[1], 0, -1, item->uid);
    if((b = ps2_func_332E60(&w->registry, id)) == NULL)
        return -1;
    b->f178 = item->uid;
    item->going = 1;
    if(item->type == 0x114)
        ai->plan->wonder = 1;
    ps2_ai_site_remember(ai, item->type, ps2_func_123350(at[0]), ps2_func_123350(at[1]),
                         PS2_AI_PLACE_BUILT); /* 285480 */
    return 1;
}

/* 2B0230 case 0xE: a step more in the search for a place. The original stops
 * after 2 ms (world+9D30, set in 331270), which is about 500 places on its
 * processor. Time would not repeat, so what is looked at counts: 4 a place. */
static int ai_keep_looking(ps2_live_world_t *w, ps2_ai_player_t *ai) {
    enum { TILES = 2000 };
    ps2_ai_plan_t *plan = ai->plan;
    ps2_ai_plan_item_t *item = ps2_ai_plan_item(ai, plan->looking);
    float at[2];
    int found = 0;
    if(item != NULL && w->players[ai->player_index].fBA6 != 2) {
        if(plan->search == NULL)
            found = ps2_ai_site_begin(w, ai, item->type, item->forward ? plan->middle : NULL,
                                      plan->mine, &plan->search);
        if(plan->search != NULL)
            found = ps2_ai_site_step(plan->search, TILES, &at[0], &at[1]);
    }
    if(found == 2)
        return 1;
    ps2_ai_site_end(plan->search);
    plan->search = NULL;
    plan->looking = 0;
    return found > 0 ? ai_place_planned(w, ai, item, at) : found;
}

/* 2B0230 case 0xD: one item of the plan. */
static int ai_build_planned(ps2_live_world_t *w, ps2_ai_player_t *ai) {
    ps2_ai_plan_t *plan = ai->plan;
    ps2_ai_plan_item_t *item;
    float at[2];
    if(plan->looking || !ps2_ai_plan_started(w, ai) || plan->wonder ||
       ps2_ai_plan_builders(w, ai) >= ai->script->state.number[4] ||
       (item = ps2_ai_plan_next(w, ai)) == NULL)
        return 0;
    if(item->forward &&
       !ps2_ai_script_forward(w, ai, &plan->middle[0], &plan->middle[1]))
        return 0;
    if(item->type == 45)
        return ps2_ai_units_dock_site(w, ai, 45, &at[0], &at[1]) == 1
                   ? ai_place_planned(w, ai, item, at) : 0;
    plan->mine = ai_mine_for(ai);
    if(w->session->rules >= PS2_RULES_SPREAD) {
        plan->looking = item->uid;
        return ai_keep_looking(w, ai);
    }
    return find_build_site(w, ai, item->type, item->forward ? plan->middle : NULL, &at[0],
                           &at[1]) == 0 ? ai_place_planned(w, ai, item, at) : 0;
}

/* Computer players (player+00 != 1) keep a kind0x6E gather, kind0x65 build or
 * kind5 action in its waiting state (3) until the AI retasks the villager. A
 * builder that could not reach its building waits there with it as target. */
static int ai_villager_needs_task(const ps2_object_t *v) {
    const ps2_action_state_t *a;
    if(v->fCC->head == NULL || (a = v->fCC->head->action) == NULL)
        return 1;
    return (a->kind == 0x6E || a->kind == 0x65 || a->kind == 5) && a->f0C == 3 &&
           (a->target == NULL || a->kind == 0x65);
}

enum { BOAR = 48 };

/* 0 food, 1 wood, 2 stone, 3 gold; -1 what the computers do not gather yet. */
static int ai_resource_kind(const ps2_object_t *o) {
    if(o == NULL || o->master == NULL)
        return -1;
    if(o->master->id == BOAR)
        return 0;
    if(o->master->id == 50)
        return 0;
    switch(o->master->unit_class) {
    case 7: case 9: case 58: return 0;
    case 15: return 1;
    case 8: return 2;
    case 32: return 3;
    default: return -1;
    }
}

static const ps2_object_t *ai_target(const ps2_object_t *v) {
    return v->fCC != NULL && v->fCC->head != NULL && v->fCC->head->action != NULL ?
        v->fCC->head->action->target : NULL;
}

/* The villagers that got work this turn (tactical AI+C70). */
static struct {
    int32_t id[PS2_AI_TASKS];
    int count;
} ai_sent;

static int ai_was_sent(int32_t id) {
    for(int i = 0; i < ai_sent.count; ++i)
        if(ai_sent.id[i] == id)
            return 1;
    return 0;
}

/* 2C0A30: a villager that would come along to hunt a boar. */
static int ai_joins_hunt(const ps2_ai_player_t *ai, ps2_object_t *v, const ps2_object_t *boar) {
    const ps2_object_t *target;
    int kind = -1;
    float distance;
    if(v == NULL || v->master == NULL || v->state != 2 || v->f1C != NULL ||
       v->master->unit_class != 4 || v->fCC == NULL || ps2_ai_units_explorer(ai, v->id))
        return 0;
    (void)ps2_ai_script_task_left(ai, v->id, &kind);
    target = ai_target(v);
    return kind <= 0 && !(target != NULL && target->master != NULL && target->master->id == BOAR &&
                          target->state == 2) &&
           !ai_was_sent(v->id) && ps2_func_2690D0(v, boar, &distance) > 0 && distance < 10.0f;
}

/* 2BF700 */
static int ai_hunters(const ps2_live_world_t *w, const ps2_ai_player_t *ai,
                      const ps2_object_t *boar) {
    const ps2_object_list_t *own = &w->players[ai->player_index].objects;
    int n = 0;
    for(int16_t i = 0; i < own->count; ++i)
        n += ai_joins_hunt(ai, own->items[i], boar);
    return n;
}

/* 295A40: twenty points for each tile from the resource to where it is taken,
 * more or less with the villager's own distance and the kind of food. The
 * first of the cheapest that has room for another villager. */
static ps2_object_t *ai_find_resource(ps2_live_world_t *w, ps2_ai_player_t *ai,
                                      ps2_object_t *v, int kind) {
    static const uint8_t limits[4] = {SN_MAX_FOOD_DROP, SN_MAX_WOOD_DROP, SN_MAX_STONE_DROP,
                                      SN_MAX_GOLD_DROP};
    const int p = ai->player_index;
    const ps2_object_list_t *own = &w->players[p].objects;
    /* 263A30 registers live type10 resources in gaia's flag1 list. */
    const ps2_object_list_t *lists[3] = {&w->players[0].objects, &w->players[0].flag1_objects, own};
    struct { float x, y; int zone; } sites[32];
    ps2_object_t *best = NULL;
    int count = 0, best_cost = 0;
    const int minds = w->session->rules >= PS2_RULES_MINDS;
    const int zone = minds ? ps2_ai_units_zone_at(w, v, ps2_func_123350(v->x),
                                                  ps2_func_123350(v->y)) : 0;
    for(int16_t i = 0; i < own->count && count < 32; ++i) {
        const ps2_object_t *o = own->items[i];
        if(o == NULL || o->master == NULL || o->state != 2 ||
           !(o->master->id == 109 || (kind == 0 && o->master->id == 68) ||
             (kind == 1 && o->master->id == 562) || (kind >= 2 && o->master->id == 584)))
            continue;
        sites[count].x = o->x;
        sites[count].zone = ai_zone(w, minds ? v : NULL, o);
        sites[count++].y = o->y;
    }
    for(int k = 0; k < 3; ++k)
        for(int16_t j = 0; j < lists[k]->count; ++j) {
            ps2_object_t *g = lists[k]->items[j];
            float near = 255.0f * 255.0f, far, dx, dy;
            int cost, room, limit, animal;
            if(ai_resource_kind(g) != kind || g->carried_amount <= 0.0f ||
               (g->state != 2 && g->state != 3) ||
               (g->master->id == 50 && k != 2) || (!minds && g->master->id == BOAR) ||
               (ai->units != NULL && !ps2_ai_units_knows(w, p, g)) ||
               ps2_ai_site_dangerous(w, ai, ps2_func_123350(g->x), ps2_func_123350(g->y)))
                continue;
            const int land = ai_zone(w, minds ? v : NULL, g);
            if(minds && land != zone)
                continue;
            for(int s = 0; s < count; ++s) {
                if(sites[s].zone != land)
                    continue;
                dx = sites[s].x - g->x;
                dy = sites[s].y - g->y;
                near = fminf(near, dx * dx + dy * dy);
            }
            near = sqrtf(near);
            animal = g->master->unit_class == 9 || g->master->id == BOAR;
            limit = ai->sn[animal ? SN_MAX_HUNT_DROP : limits[kind]];
            if(limit > 0 && ps2_func_123350(near) > limit)
                continue;
            dx = v->x - g->x;
            dy = v->y - g->y;
            far = sqrtf(dx * dx + dy * dy);
            cost = ps2_func_123350(near) * 20 + (far <= 2.0f ? -40 : far > 4.0f ? 40 : 0) -
                   (g->master->unit_class == 58 ? 100 : g->master->unit_class == 7 ? 75 :
                    g->master->id == 50 ? 50 : 0) + ps2_ai_units_picked(ai, g);
            if(minds && animal && g->state > 2 && g->carried_amount > 25.0f)
                cost -= 25;
            if(best != NULL && cost >= best_cost)
                continue;
            room = g->master->id == 50 ? 1 : kind == 1 ? 2 : kind >= 2 ? 5 : 4;
            for(int16_t i = 0; i < own->count && room > 0; ++i)
                if(own->items[i] != NULL && own->items[i] != v && own->items[i]->state == 2 &&
                   ai_target(own->items[i]) == g)
                    --room;
            if(room <= 0)
                continue;
            if(minds) {
                /* 1FE830 looks for the whole way. Here the zone of the tile
                 * and a free side say whether there is one. */
                int way;
                if(g->master->unit_class == 58 && w->visibility[p] != NULL &&
                   ps2_func_1378C0(w->visibility[p], ps2_func_123350(g->x),
                                   ps2_func_123350(g->y)) != 0x0F)
                    continue;
                if(g->master->id == BOAR && g->state == 2 && ai->script != NULL &&
                   ai_hunters(w, ai, g) < ai->script->state.number[0xCC])
                    continue;
                if((way = ps2_live_world_free_side(w, v, g)) == 0)
                    continue;
                if(way < 0)
                    break;
            }
            best = g;
            best_cost = cost;
        }
    if(!ps2_ai_units_pick(w, ai, best))
        fprintf(stderr, "ps2 ai: no memory to remember a resource\n");
    return best;
}

/* Inside something. Games started before computers used transports did not ask. */
static int ai_aboard(const ps2_live_world_t *w, const ps2_object_t *o) {
    return o->f1C != NULL && w->session->rules >= PS2_RULES_TRANSPORTS;
}

/* 2B8E30: the villager closest to a building nobody is working on, unless it
 * farms, builds or carries more than seven. */
static void ai_task_builders(ps2_live_world_t *w, const ps2_ai_player_t *ai) {
    const ps2_object_list_t *own = &w->players[ai->player_index].objects;
    for(int16_t i = 0; i < own->count; ++i) {
        ps2_object_t *b = own->items[i], *best = NULL;
        float best_d2 = 0.0f;
        int builders = 0, taken = 0;
        if(b == NULL || b->master == NULL || b->state != 0 ||
           b->master->type != GENIE_UNIT_BUILDING)
            continue;
        for(int16_t j = 0; j < own->count; ++j) {
            ps2_object_t *v = own->items[j];
            const ps2_object_t *target;
            float dx, dy, d2;
            if(v == NULL || v->master == NULL || v->state != 2 || v->fCC == NULL ||
               v->master->unit_class != 4 || ai_aboard(w, v))
                continue;
            target = ai_target(v);
            if(ai_villager_needs_task(v))
                target = NULL;
            taken |= target == b;
            if(v->fCC->head != NULL && v->fCC->head->action != NULL &&
               v->fCC->head->action->kind == 0x65 && target != NULL) {
                ++builders;
                continue;
            }
            if(v->master->id == 259 || v->master->id == 214 || v->carried_amount > 7.0f)
                continue;
            dx = v->x - b->x;
            dy = v->y - b->y;
            d2 = dx * dx + dy * dy;
            if(best == NULL || d2 < best_d2) {
                best = v;
                best_d2 = d2;
            }
        }
        if(best == NULL || taken || builders >= ai->sn[SN_CAP_BUILDERS])
            continue;
        (void)ps2_func_13A280(best, b, -1, b->x, b->y, b->z, &w->action_queue_view);
        return;
    }
}

/* 2B9140 and 2B9B30: the four percentages give how many villagers each
 * resource should have. One that carries nothing and works where there are too
 * many goes to the resource that lacks the most, as an idle one does. */
static void ai_task_villagers(ps2_live_world_t *w, ps2_ai_player_t *ai) {
    static const uint8_t percent[4] = {SN_FOOD_PCT, SN_WOOD_PCT, SN_STONE_PCT, SN_GOLD_PCT};
    ps2_object_list_t *pl = &w->players[ai->player_index].objects;
    int now[4] = {0}, want[4], total = 0, assigned = 0;

    for(int pass = 0; pass < 2; ++pass) {
        for(int16_t i = 0; i < pl->count && assigned < 2; ++i) {
            ps2_object_t *v = pl->items[i];
            const ps2_object_t *target;
            int idle, kind, tried = 0, first = -1;
            if(v == NULL || v->state != 2 || v->master == NULL || v->fCC == NULL ||
               v->master->unit_class != 4 || ps2_ai_units_explorer(ai, v->id) || ai_aboard(w, v))
                continue;
            idle = ai_villager_needs_task(v);
            target = ai_target(v);
            kind = ai_resource_kind(target);
            /* On the way back the target is the building; the load tells the rest. */
            if(kind < 0 && !idle && target != NULL && v->carried_amount > 0.0f &&
               v->carried_resource >= 0 && v->carried_resource < 4 && target->owner == v->owner)
                kind = v->carried_resource;
            if(pass == 0) {
                total += idle || kind >= 0;
                if(kind >= 0 && !idle)
                    ++now[kind];
                continue;
            }
            if(!idle && (kind < 0 || now[kind] <= want[kind] || v->carried_amount > 0.0f))
                continue;
            { /* 2B9B30: not until it has brought enough of what it was sent for */
                int same = -1;
                if(ps2_ai_script_task_left(ai, v->id, &same) > 0 && !idle)
                    continue;
                if(same >= 0 && ps2_ai_script_task_left(ai, v->id, NULL) > 0 && same < 4)
                    first = same;
            }
            for(int turn = 0; turn < 4; ++turn) {
                ps2_object_t *best;
                int pick = -1, lack = 0;
                for(int k = 0; k < 4; ++k) {
                    int part = want[k] < 1 ? -100 : (want[k] - now[k]) * 100 / want[k];
                    if((tried >> k & 1) == 0 && (pick < 0 || part > lack)) {
                        pick = k;
                        lack = part;
                    }
                }
                if(turn == 0 && first >= 0)
                    pick = first;
                if(!idle && lack <= 0)
                    break;
                tried |= 1 << pick;
                best = ai_find_resource(w, ai, v, pick);
                if(best == NULL ||
                   ps2_func_13A280(v, best, -1, best->x, best->y, best->z,
                                   &w->action_queue_view) < 0)
                    continue;
                if(kind >= 0 && !idle)
                    --now[kind];
                ++now[pick];
                ++assigned;
                ps2_ai_script_task(w, ai, v->id, pick);
                break;
            }
        }
        for(int k = 0; pass == 0 && k < 4; ++k)
            want[k] = ps2_func_123350((float)(total * ai->sn[percent[k]]) / 100.0f + 0.5f);
    }
}

/* What 2B9140 counts: `works` are the villagers that gather each kind, `want`
 * how many there should be and `order` the kinds from the most wanted on. */
typedef struct {
    int works[4], want[4], order[4];
} ai_share_t;

/* What a villager gathers now, its load on the way back included, or -1. */
static int ai_gathers(const ps2_object_t *v) {
    const ps2_object_t *target = ai_target(v);
    int kind;
    if(ai_villager_needs_task(v))
        return -1;
    kind = ai_resource_kind(target);
    if(kind < 0 && target != NULL && v->carried_amount > 0.0f && v->carried_resource >= 0 &&
       v->carried_resource < 4 && target->owner == v->owner)
        kind = v->carried_resource;
    return kind;
}

static int ai_gatherer(const ps2_live_world_t *w, const ps2_ai_player_t *ai,
                       const ps2_object_t *v) {
    return v != NULL && v->state == 2 && v->master != NULL && v->fCC != NULL &&
           v->master->unit_class == 4 && !ps2_ai_units_explorer(ai, v->id) && !ai_aboard(w, v);
}

/* 2B9140. The number 5 limits those that gather (2B1C60). */
static void ai_share(const ps2_live_world_t *w, const ps2_ai_player_t *ai, ai_share_t *out) {
    static const uint8_t percent[4] = {0x75, 0x78, 0x77, 0x76}, more[4] = {0x9C, 0x9D, 0x9E, 0x9F};
    const ps2_object_list_t *own = &w->players[ai->player_index].objects;
    const int32_t *number = ai->script->state.number;
    int with = 0, all = 0, left;
    memset(out, 0, sizeof *out);
    for(int16_t i = 0; i < own->count; ++i) {
        const ps2_object_t *v = own->items[i];
        int kind, task = -1;
        if(!ai_gatherer(w, ai, v))
            continue;
        ++all;
        kind = ai_gathers(v);
        (void)ps2_ai_script_task_left(ai, v->id, &task);
        if(kind == 0 && (v->master->id == 0x103 || v->master->id == 0xD6))
            task = 0;
        if(task < 0)
            continue;
        ++with;
        if(kind >= 0)
            ++out->works[task];
    }
    if(number[5] != -1 && number[5] < all)
        all = number[5];
    left = all;
    for(int k = 0; k < 4; ++k) {
        out->want[k] = ps2_func_123350((float)with * (float)(number[percent[k]] + number[more[k]]) /
                                       100.0f + 0.5f);
        left -= out->want[k];
        out->order[k] = k;
    }
    for(int k = 0; left > 0 && k < 4; ++k)
        out->want[k] += ps2_func_123350((float)left * (float)(number[percent[k]] + number[more[k]]) /
                                        100.0f + 0.5f);
    for(int a = 0; a < 4; ++a)
        for(int b = a; b < 4; ++b)
            if(out->want[out->order[a]] < out->want[out->order[b]]) {
                const int k = out->order[a];
                out->order[a] = out->order[b];
                out->order[b] = k;
            }
}

/* 2BAA20: to gather one kind, or with -1 the most wanted that is not in
 * `tried`. 1 sent, 0 nowhere. */
static int ai_send(ps2_live_world_t *w, ps2_ai_player_t *ai, ps2_object_t *v, int kind, int tried,
                   const ai_share_t *share, int *searches) {
    ps2_object_t *best = NULL;
    if(kind >= 0) {
        --*searches;
        best = ai_find_resource(w, ai, v, kind);
    } else
        for(int i = 0; i < 4 && best == NULL; ++i) {
            if((tried >> share->order[i] & 1) != 0)
                continue;
            kind = share->order[i];
            --*searches;
            best = ai_find_resource(w, ai, v, kind);
            tried |= 1 << kind;
            if(best != NULL)
                tried = -1;
        }
    if(best == NULL || ps2_func_13A280(v, best, -1, best->x, best->y, best->z,
                                       &w->action_queue_view) < 0)
        return 0;
    ps2_ai_script_task(w, ai, v->id, kind);
    if(tried == -1)
        ps2_ai_script_task_short(ai, v->id, 10);
    if(ai_sent.count < PS2_AI_TASKS)
        ai_sent.id[ai_sent.count++] = v->id;
    if(best->master->id == BOAR) { /* 2BF550 */
        const ps2_object_list_t *own = &w->players[ai->player_index].objects;
        int more = ai->script->state.number[0xCC] - 1;
        for(int16_t i = 0; i < own->count && more > 0; ++i) {
            ps2_object_t *o = own->items[i];
            if(!ai_joins_hunt(ai, o, best))
                continue;
            if(ps2_func_13A280(o, best, -1, best->x, best->y, best->z, &w->action_queue_view) < 0)
                break;
            if(ai_sent.count < PS2_AI_TASKS)
                ai_sent.id[ai_sent.count++] = o->id;
            --more;
        }
    }
    return 1;
}

/* 2C1920: again to what it was gathering. */
static int ai_send_again(ps2_live_world_t *w, ps2_ai_player_t *ai, ps2_object_t *v, int kind,
                         const ai_share_t *share, int *searches) {
    if(ai_send(w, ai, v, kind, 0, share, searches))
        return 1;
    ps2_ai_script_task(w, ai, v->id, -1);
    return 0;
}

/* 2B9B30, one villager. 1 when it got something else to do. */
static int ai_employ(ps2_live_world_t *w, ps2_ai_player_t *ai, ps2_object_t *v,
                     const ai_share_t *share, int *searches) {
    const int idle = ai_villager_needs_task(v), gathers = ai_gathers(v);
    int kind = -1, left = ps2_ai_script_task_left(ai, v->id, &kind), tried = 0;
    int order[4] = {0, 1, 2, 3}, lack[4];
    const ps2_object_t *prey = ai_target(v);
    if(!idle && gathers < 0) /* it builds, repairs, fights, runs */
        return 0;
    if(prey != NULL && prey->state == 2 && prey->master != NULL && prey->master->id == BOAR)
        return 0; /* it fights too, although here its order is to gather */
    if(v->carried_amount > 0.0f)
        return idle && ai_send_again(w, ai, v, kind, share, searches);
    if(kind >= 0 && share->works[kind] <= share->want[kind]) {
        if(!idle)
            return 0;
        if(ai_send_again(w, ai, v, kind, share, searches))
            return 1;
        tried = 1 << kind;
        kind = -1;
        left = 0;
    }
    if(kind >= 0 && left > 0) {
        if(!idle)
            return 0;
        if(ai_send_again(w, ai, v, kind, share, searches))
            return 1;
        tried = 1 << kind;
        kind = -1;
    }
    for(int k = 0; k < 4; ++k)
        lack[k] = share->want[k] < 1 ? -100
                                     : (share->want[k] - share->works[k]) * 100 / share->want[k];
    for(int a = 0; a < 3; ++a)
        for(int b = 0; b < 3; ++b)
            if(lack[order[b]] < lack[order[b + 1]]) {
                const int k = order[b];
                order[b] = order[b + 1];
                order[b + 1] = k;
            }
    for(int i = 0; i < 4; ++i) {
        const int k = order[i];
        if((tried >> k & 1) != 0 || share->works[k] >= share->want[k])
            continue;
        if(k == kind && !idle)
            return 0;
        tried |= 1 << k;
        if(ai_send(w, ai, v, k, 0, share, searches))
            return 1;
    }
    return (kind < 0 || idle) && ai_send(w, ai, v, -1, tried, share, searches);
}

/* 2B1EB0 goes through all the villagers, as many as fit in its time. Here it is
 * so many searches a turn: each one looks at all the resources of the map. */
static void ai_employ_villagers(ps2_live_world_t *w, ps2_ai_player_t *ai) {
    const ps2_object_list_t *own = &w->players[ai->player_index].objects;
    ai_share_t share;
    int searches = 8;
    ai_sent.count = 0;
    ai_share(w, ai, &share);
    for(int idle = 1; idle >= 0; --idle)
        for(int16_t i = 0; i < own->count && searches > 0; ++i) {
            ps2_object_t *v = own->items[i];
            if(ai_gatherer(w, ai, v) && ai_villager_needs_task(v) == idle &&
               !ai_was_sent(v->id) && ai_employ(w, ai, v, &share, &searches))
                ai_share(w, ai, &share);
        }
}

/* 2C16F0, from 284090: a building where they leave what they gather is up, and
 * those that gather it look again for the best place. */
void ps2_ai_new_store(ps2_live_world_t *w, ps2_ai_player_t *ai, const ps2_object_t *b) {
    const ps2_object_list_t *own = &w->players[ai->player_index].objects;
    const int id = b->master->id;
    const int kinds = id == 109 ? 15 : id == 68 ? 1 : id == 562 ? 2 : id == 584 ? 12 : 0;
    static const uint8_t order[4] = {2, 3, 1, 0};
    ai_share_t share;
    int searches = 0;
    if(kinds == 0 || w->session->rules < PS2_RULES_MINDS || ai->script == NULL)
        return;
    ai_sent.count = 0;
    memset(&share, 0, sizeof share);
    for(int i = 0; i < 4; ++i)
        for(int16_t j = 0; (kinds >> order[i] & 1) != 0 && j < own->count; ++j) {
            ps2_object_t *v = own->items[j];
            int kind = -1, work;
            if(!ai_gatherer(w, ai, v) || (ai_gathers(v) < 0 && !ai_villager_needs_task(v)))
                continue;
            /* 2C17D0 leaves alone those that fight, build or repair. The building
             * is finished from inside the action of its builder: an order now
             * would free that action while it runs. */
            work = v->fC8 != NULL && ((const ps2_behavior_slot_t *)v->fC8)->state != NULL
                       ? ((const ps2_behavior_slot_t *)v->fC8)->state->f44[2] : -1;
            if(work == 600 || work == 0x25A || work == 0x26A ||
               (v->fCC->head != NULL && v->fCC->head->action != NULL &&
                v->fCC->head->action->kind == 0x65))
                continue;
            (void)ps2_ai_script_task_left(ai, v->id, &kind);
            if(kind == order[i])
                (void)ai_send_again(w, ai, v, kind, &share, &searches);
        }
}

/* 2BC840: class 43 never joins an attack. Class 18 stays out from difficulty 3
 * (easy) on. */
static int can_attack(const ps2_live_world_t *w, const ps2_object_t *u) {
    return is_soldier(u) && u->f1C == NULL && u->fCC != NULL && u->fCC->head == NULL &&
           u->master->type == GENIE_UNIT_CREATABLE &&
           u->master->unit_class != 43 &&
           (u->master->unit_class != 18 || w->difficulty < 3) && u->master->speed > 0.0f;
}

/* 2BFA60 sends ceil(free soldiers * sn-percent-attack-soldiers / 100). The
 * original then splits them into groups by distance (1A0F50) and picks each
 * group's target, as ps2_ai_units_attack_now does; games started before that
 * send them all to the first enemy object. */
static void ai_launch_attack(ps2_live_world_t *w, ps2_ai_player_t *ai) {
    int limit, sent = 0;
    int p = ai->player_index;
    ps2_object_t *target = NULL;
    float tx = 0.0f, ty = 0.0f;
    size_t q;
    int16_t i;

    for(q = 1; q < w->registry.player_count; ++q) {
        const ps2_object_list_t *el;
        if((int)q == p || w->diplomacy[p][q] == 0)
            continue;
        el = &w->players[q].objects;
        for(i = 0; i < el->count; ++i) {
            ps2_object_t *e = el->items[i];
            if(e != NULL && e->state <= 2 && e->master != NULL &&
               (e->master->type == GENIE_UNIT_CREATABLE ||
                e->master->type == GENIE_UNIT_BUILDING)) {
                target = e;
                tx = e->x;
                ty = e->y;
                break;
            }
        }
        if(target != NULL) break;
    }
    if(target == NULL) return;

    limit = 0;
    for(i = 0; i < w->players[p].objects.count; ++i)
        limit += can_attack(w, w->players[p].objects.items[i]);
    limit = ai->sn[SN_PCT_ATTACK_SOLDIERS] <= 0 ? 0 :
        (limit * ai->sn[SN_PCT_ATTACK_SOLDIERS] + 99) / 100;
    for(i = 0; i < w->players[p].objects.count && sent < limit; ++i) {
        ps2_object_t *u = w->players[p].objects.items[i];
        if(!can_attack(w, u))
            continue;
        ++sent;
        (void)ps2_func_13A280(u, target, -1, tx, ty, target->z, &w->action_queue_view);
    }
}

void ps2_ai_tick(ps2_live_world_t *w, ps2_ai_player_t *ai, uint32_t dt_ms) {
    int r;
    int p;
    if(w == NULL || ai == NULL)
        return;
    p = ai->player_index;
    if(p <= 0 || p >= PS2_SCN_MAX_PLAYERS)
        return;

    if(ai->script != NULL && ps2_ai_defence_step(w, ai) < 0)
        fprintf(stderr, "ps2 ai: player %d could not answer an attack\n", p);
    if(ps2_ai_notice_step(w, ai) < 0)
        fprintf(stderr, "ps2 ai: player %d could not make room\n", p);
    if(ai->units != NULL && ps2_ai_units_walk(w, ai) < 0)
        fprintf(stderr, "ps2 ai: player %d could not explore\n", p);
    if(ai->plan != NULL && ai->plan->looking && ai_keep_looking(w, ai) < 0)
        fprintf(stderr, "ps2 ai: player %d could not look for a place\n", p);
    ai->econ_accum_ms += dt_ms;
    if(ai->econ_accum_ms < 2000u)
        return;
    ai->econ_accum_ms = 0u;
    if(ps2_ai_units_watch(w, ai) < 0)
        fprintf(stderr, "ps2 ai: player %d could not look at the others\n", p);
    ai_look(w, ai, &ai_now);
    ai->sn[AI_RESOURCES_FOUND] = ai_now.found;
    if(ai->script != NULL) {
        if(w->players[p].fBA6 == 2) /* it resigned */
            return;
        if(ps2_ai_script_turn(w, ai) < 0)
            fprintf(stderr, "ps2 ai: the turn of player %d failed\n", p);
    }
    ai_built = 0;

    for(r = 0; r < ai->rule_count; ++r) {
        ps2_ai_rule_t *rule = &ai->rules[r];
        uint16_t a;
        if(rule->disabled)
            continue;
        memset(ai_matched, 0, sizeof ai_matched);
        if(!eval_node(w, ai, rule->node_root, 0))
            continue;
        for(a = 0; a < rule->action_count; ++a) {
            const ps2_ai_action_t *act = &ai->actions[rule->action_start + a];
            switch(act->kind) {
            case AI_ACT_DISABLE_SELF:
                rule->disabled = 1u;
                break;
            case AI_ACT_RULE: /* 1418E0 and 141980: all those of the name */
                for(int k = 0; act->arg1 >= 0 && k < ai->rule_count; ++k)
                    if(ai->rules[k].name == act->arg1 + 1)
                        ai->rules[k].disabled = act->pad;
                break;
            case AI_ACT_SET_SN:
                if(act->arg0 >= 0 && act->arg0 < 128)
                    ai_set_sn(w, ai, act->arg0, act->arg1);
                if(act->pad != 0)
                    ps2_ai_script_set_number(w, ai, act->pad - 1, act->arg1);
                break;
            case AI_ACT_SET_SIGNAL: /* 282AF0 */
                if(act->arg1 >= 0 && act->arg1 < 256)
                    w->ai_signals[act->arg1] = 1u;
                break;
            case AI_ACT_SET_GOAL:
                ai->goals[act->arg0 & 63] = act->arg1;
                break;
            case AI_ACT_ENABLE_TIMER: {
                int tid = act->arg0 & 15;
                ai->timer_enabled[tid] = 1u;
                ai->timer_trigger_ms[tid] =
                    w->world_time_ms + (uint32_t)(act->arg1 > 0 ? act->arg1 * 1000 : 1000);
                break;
            }
            case AI_ACT_DISABLE_TIMER:
                ai->timer_enabled[act->arg0 & 15] = 0u;
                break;
            case AI_ACT_GEN_RAND: {
                int mod = act->arg1 > 0 ? act->arg1 : 10;
                ai->last_rand = (ps2_func_1AAB30() % mod) + 1;
                /* D8ED50: all the computers share the number. */
                for(int q = 0; q < PS2_SCN_MAX_PLAYERS && w->session != NULL &&
                               w->session->rules >= PS2_RULES_MINDS; ++q)
                    if(w->ai_players[q] != NULL)
                        w->ai_players[q]->last_rand = ai->last_rand;
                break;
            }
            case AI_ACT_TRAIN: {
                int32_t mid = ps2_ai_best_unit(&w->players[p], act->arg0);
                if(mid >= 0) { /* 282DF0 */
                    ps2_object_t *b = find_player_building_for_cmd(
                        w, p, w->players[p].master[mid]->train_location);
                    if(b != NULL &&
                       ps2_live_world_train_unit_for(w, p, b, (int16_t)ps2_ai_base_unit(mid)) > 0)
                        (void)ps2_func_2A6840(ai, b); /* 2CCCE0 */
                }
                break;
            }
            case AI_ACT_BUILD: {
                float bx = 0.0f, by = 0.0f, middle[2];
                const ps2_object_player_t *bp = &w->players[p];
                const int32_t best = ps2_ai_best_unit(bp, act->arg0);
                const int16_t mid = (int16_t)ps2_ai_base_unit(best);
                if(ai->script != NULL) { /* 281A90 */
                    if(ai_built)
                        break;
                    ai_built = 1;
                }
                if(best < 0 || bp->master[mid] == NULL ||
                   bp->master[mid]->type != GENIE_UNIT_BUILDING ||
                   ps2_func_2E01E0(bp, (int16_t)best, 1.0f, NULL, 1, ai->script != NULL,
                                   ai->script != NULL) <= 0)
                    break;
                if(ai->plan != NULL) {
                    if(act->arg0 != 72 && act->arg0 != 117 && act->arg0 != 155 &&
                       act->arg0 != 487 && act->arg0 != -399)
                        (void)ps2_ai_plan_add(ai, mid, act->pad != 0);
                    break;
                }
                /* One pending foundation per building type at a time. */
                if(count_player_units(w, p, (int16_t)best, 1, 1) >
                   count_player_units(w, p, (int16_t)best, 1, 0))
                    break;
                if(act->pad != 0 && !ps2_ai_script_forward(w, ai, &middle[0], &middle[1]))
                    break;
                if(ai->units != NULL && mid == 45 ? ps2_ai_units_dock_site(w, ai, mid, &bx, &by) == 1
                                                  : find_build_site(w, ai, mid, act->pad != 0 ? middle : NULL,
                                                                    &bx, &by) == 0)
                    (void)ps2_live_world_place_building_for(w, p, mid, bx, by);
                break;
            }
            case AI_ACT_RESEARCH: {
                if(native_tech_status(w, p, act->arg0) == 1) {
                    int16_t loc = native_tech_location(w, act->arg0);
                    ps2_object_t *b = find_player_building_for_cmd(w, p, loc);
                    if(b != NULL)
                        (void)ps2_live_world_research_tech_for(w, p, b, act->arg0);
                }
                break;
            }
            case AI_ACT_ATTACK_NOW:
                if(ai->units == NULL)
                    ai_launch_attack(w, ai);
                else if(ps2_ai_units_attack_now(w, ai) < 0)
                    fprintf(stderr, "ps2 ai: player %d could not attack\n", p);
                break;
            case AI_ACT_ADD_RES:
                if(act->arg0 >= 0 && act->arg0 <= 3)
                    (void)ps2_func_204160(&w->players[p], act->arg0, (float)act->arg1, 1);
                break;
            case AI_ACT_RESIGN:
                break;
            case AI_ACT_SELL: /* 2829F0 and 281EF0 */
            case AI_ACT_BUY:
                if(act->arg0 >= 0 && act->arg0 < 3 && count_player_units(w, p, 84, 1, 0) > 0)
                    (void)ps2_live_world_market_trade(w, p, act->arg0, act->kind == AI_ACT_BUY);
                break;
            default:
                if(act->kind >= PS2_AI_ACTION_KIND &&
                   ps2_ai_script_run(w, ai, act, ai_matched) < 0)
                    fprintf(stderr, "ps2 ai: an action of player %d failed\n", p);
                break;
            }
        }
    }
    if(ai->plan == NULL)
        ai_task_builders(w, ai);
    else if(ps2_ai_plan_tend(w, ai) < 0 || ai_build_planned(w, ai) < 0)
        fprintf(stderr, "ps2 ai: player %d could not build\n", p);
    if(ai->units != NULL && ps2_ai_units_tick(w, ai) < 0)
        fprintf(stderr, "ps2 ai: player %d could not order its groups\n", p);
    if(ai->units != NULL && ps2_ai_town_turn(w, ai) < 0)
        fprintf(stderr, "ps2 ai: player %d could not look after its town\n", p);
    if(w->session->rules >= PS2_RULES_MINDS && ai->script != NULL)
        ai_employ_villagers(w, ai);
    else
        ai_task_villagers(w, ai);
}
