#ifdef __clang__
#pragma STDC FP_CONTRACT OFF
#endif
#include "ps2_ai.h"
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
    AI_OP_DROPSITE_DIST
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
    AI_ACT_RESIGN
};

enum {
    SN_FOOD_PCT = 0,
    SN_WOOD_PCT,
    SN_GOLD_PCT,
    SN_STONE_PCT,
    SN_CAP_BUILDERS,
    SN_CAP_EXPLORERS,
    SN_DEF_DIST,
    SN_ATTACK_GROUPS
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

    if(strcmp(s, "true") == 0 || strcmp(s, "YES") == 0) return 1;
    if(strcmp(s, "false") == 0 || strcmp(s, "NO") == 0) return 0;
    if(strcmp(s, "dark-age") == 0) return 0;
    if(strcmp(s, "feudal-age") == 0) return 101;
    if(strcmp(s, "castle-age") == 0) return 102;
    if(strcmp(s, "imperial-age") == 0) return 103;
    if(strcmp(s, "ri-loom") == 0) return 22;
    if(strcmp(s, "ri-wheel-barrow") == 0) return 213;
    if(strcmp(s, "ri-hand-cart") == 0) return 249;
    if(strcmp(s, "ri-man-at-arms") == 0) return 222;
    if(strcmp(s, "ri-long-swordsman") == 0) return 207;
    if(strcmp(s, "ri-pikeman") == 0) return 197;
    if(strcmp(s, "ri-crossbow") == 0) return 100;
    if(strcmp(s, "ri-fletching") == 0) return 199;
    if(strcmp(s, "ri-bodkin-arrow") == 0) return 200;
    if(strcmp(s, "ri-forging") == 0) return 67;
    if(strcmp(s, "ri-scale-mail") == 0) return 74;
    if(strcmp(s, "ri-padded-archer-armor") == 0) return 211;
    if(strcmp(s, "ri-double-bit-axe") == 0) return 202;
    if(strcmp(s, "ri-horse-collar") == 0) return 14;
    if(strcmp(s, "ri-gold-mining") == 0) return 55;
    if(strcmp(s, "ri-stone-mining") == 0) return 278;

    /* Common unit / line IDs in AGE2.ELF / ALL_DATA.BIN */
    if(strcmp(s, "villager") == 0) return 83;
    if(strcmp(s, "militiaman-line") == 0 || strcmp(s, "militiaman") == 0) return 74;
    if(strcmp(s, "spearman-line") == 0 || strcmp(s, "spearman") == 0) return 93;
    if(strcmp(s, "archer-line") == 0 || strcmp(s, "archer") == 0) return 4;
    if(strcmp(s, "skirmisher-line") == 0 || strcmp(s, "skirmisher") == 0) return 7;
    if(strcmp(s, "scout-cavalry-line") == 0 || strcmp(s, "scout-cavalry") == 0) return 448;
    if(strcmp(s, "knight-line") == 0 || strcmp(s, "knight") == 0) return 38;
    if(strcmp(s, "battering-ram-line") == 0 || strcmp(s, "battering-ram") == 0) return 35;

    /* Common building IDs */
    if(strcmp(s, "town-center") == 0) return 109;
    if(strcmp(s, "house") == 0) return 70;
    if(strcmp(s, "mill") == 0) return 68;
    if(strcmp(s, "lumber-camp") == 0) return 562;
    if(strcmp(s, "mining-camp") == 0) return 584;
    if(strcmp(s, "farm") == 0) return 50;
    if(strcmp(s, "barracks") == 0) return 12;
    if(strcmp(s, "archery-range") == 0) return 87;
    if(strcmp(s, "stable") == 0) return 101;
    if(strcmp(s, "blacksmith") == 0) return 103;
    if(strcmp(s, "market") == 0) return 84;
    if(strcmp(s, "watch-tower-line") == 0 || strcmp(s, "watch-tower") == 0) return 79;
    if(strcmp(s, "castle") == 0) return 82;
    if(strcmp(s, "monastery") == 0) return 104;
    if(strcmp(s, "siege-workshop") == 0) return 49;
    if(strcmp(s, "university") == 0) return 209;
    if(strcmp(s, "dock") == 0) return 45;

    /* Resource names / difficulties / civ constants */
    if(strcmp(s, "food") == 0) return 0;
    if(strcmp(s, "wood") == 0) return 1;
    if(strcmp(s, "stone") == 0) return 2;
    if(strcmp(s, "gold") == 0) return 3;
    if(strcmp(s, "easiest") == 0) return 4;
    if(strcmp(s, "easy") == 0) return 3;
    if(strcmp(s, "moderate") == 0) return 2;
    if(strcmp(s, "hard") == 0) return 1;
    if(strcmp(s, "hardest") == 0) return 0;

    if(strcmp(s, "briton") == 0) return 1;
    if(strcmp(s, "frankish") == 0) return 2;
    if(strcmp(s, "gothic") == 0) return 3;
    if(strcmp(s, "teutonic") == 0) return 4;
    if(strcmp(s, "japanese") == 0) return 5;
    if(strcmp(s, "chinese") == 0) return 6;
    if(strcmp(s, "byzantine") == 0) return 7;
    if(strcmp(s, "persian") == 0) return 8;
    if(strcmp(s, "saracen") == 0) return 9;
    if(strcmp(s, "turkish") == 0) return 10;
    if(strcmp(s, "viking") == 0) return 11;
    if(strcmp(s, "mongol") == 0) return 12;
    if(strcmp(s, "celtic") == 0) return 13;

    if(strcmp(s, "sn-food-gatherer-percentage") == 0) return SN_FOOD_PCT;
    if(strcmp(s, "sn-wood-gatherer-percentage") == 0) return SN_WOOD_PCT;
    if(strcmp(s, "sn-gold-gatherer-percentage") == 0) return SN_GOLD_PCT;
    if(strcmp(s, "sn-stone-gatherer-percentage") == 0) return SN_STONE_PCT;
    if(strcmp(s, "sn-cap-civilian-builders") == 0) return SN_CAP_BUILDERS;
    if(strcmp(s, "sn-cap-civilian-explorers") == 0) return SN_CAP_EXPLORERS;
    if(strcmp(s, "sn-defense-distance") == 0) return SN_DEF_DIST;
    if(strcmp(s, "sn-number-attack-groups") == 0) return SN_ATTACK_GROUPS;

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
    if(strcmp(sym, "DIFFICULTY-MODERATE") == 0 ||
       strcmp(sym, "DARK-AGE-START") == 0 ||
       strcmp(sym, "MAP-SIZE-MEDIUM") == 0 ||
       strcmp(sym, "MAP-SIZE-SMALL") == 0 ||
       strcmp(sym, "POPULATION-CAP-75") == 0 ||
       strcmp(sym, "STANDARD-RESOURCES") == 0)
        return 1;
    if(comp->civ_id >= 1 && comp->civ_id <= 13 &&
       strcmp(sym, civ_defs[comp->civ_id]) == 0)
        return 1;
    return 0;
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
    if(strcmp(tok, "and") == 0 || strcmp(tok, "or") == 0) {
        uint8_t op = strcmp(tok, "and") == 0 ? AI_OP_AND : AI_OP_OR;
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

    if(strcmp(tok, "can-train") == 0 && nargs >= 1) {
        nd.op = AI_OP_CAN_TRAIN;
        nd.b = lookup_symbol(comp, args[0]);
    } else if(strcmp(tok, "can-build") == 0 && nargs >= 1) {
        nd.op = AI_OP_CAN_BUILD;
        nd.b = lookup_symbol(comp, args[0]);
    } else if((strcmp(tok, "can-research") == 0 ||
               strcmp(tok, "can-research-with-escrow") == 0) && nargs >= 1) {
        nd.op = AI_OP_CAN_RESEARCH;
        nd.b = lookup_symbol(comp, args[0]);
    } else if(strcmp(tok, "can-afford-building") == 0 && nargs >= 1) {
        nd.op = AI_OP_CAN_BUILD;
        nd.b = lookup_symbol(comp, args[0]);
    } else if(strcmp(tok, "town-under-attack") == 0) {
        nd.op = AI_OP_UNDER_ATTACK;
    } else if(strcmp(tok, "timer-triggered") == 0 && nargs >= 1) {
        nd.op = AI_OP_TIMER;
        nd.b = lookup_symbol(comp, args[0]);
    } else if(nargs == 2) {
        int c = parse_cmp(args[0]);
        if(c >= 0) {
            nd.cmp = (uint8_t)c;
            nd.b = lookup_symbol(comp, args[1]);
            if(strcmp(tok, "current-age") == 0) {
                nd.op = AI_OP_AGE;
                if(strcmp(args[1], "feudal-age") == 0) nd.b = 1;
                else if(strcmp(args[1], "castle-age") == 0) nd.b = 2;
                else if(strcmp(args[1], "imperial-age") == 0) nd.b = 3;
            } else if(strcmp(tok, "food-amount") == 0) nd.op = AI_OP_FOOD;
            else if(strcmp(tok, "wood-amount") == 0) nd.op = AI_OP_WOOD;
            else if(strcmp(tok, "gold-amount") == 0) nd.op = AI_OP_GOLD;
            else if(strcmp(tok, "stone-amount") == 0) nd.op = AI_OP_STONE;
            else if(strcmp(tok, "population") == 0) nd.op = AI_OP_POP;
            else if(strcmp(tok, "population-headroom") == 0) nd.op = AI_OP_POP_HEADROOM;
            else if(strcmp(tok, "housing-headroom") == 0) nd.op = AI_OP_HOUSE_HEADROOM;
            else if(strcmp(tok, "military-population") == 0) nd.op = AI_OP_MIL_POP;
            else if(strcmp(tok, "civilian-population") == 0) nd.op = AI_OP_CIV_POP;
            else if(strcmp(tok, "game-time") == 0) nd.op = AI_OP_GAME_TIME;
            else if(strcmp(tok, "random-number") == 0) nd.op = AI_OP_RANDOM_NUM;
            else if(strcmp(tok, "difficulty") == 0) nd.op = AI_OP_DIFFICULTY;
            else nd.op = AI_OP_TRUE;
        } else if(strcmp(tok, "goal") == 0) {
            nd.op = AI_OP_GOAL;
            nd.a = (uint16_t)(lookup_symbol(comp, args[0]) & 63);
            nd.b = lookup_symbol(comp, args[1]);
        } else {
            nd.op = AI_OP_TRUE;
        }
    } else if(nargs >= 3) {
        int c = parse_cmp(args[1]);
        nd.cmp = (uint8_t)(c >= 0 ? c : AI_CMP_EQ);
        nd.a = (uint16_t)lookup_symbol(comp, args[0]);
        nd.b = lookup_symbol(comp, args[2]);
        if(strcmp(tok, "unit-type-count") == 0) nd.op = AI_OP_UNIT_COUNT;
        else if(strcmp(tok, "unit-type-count-total") == 0) nd.op = AI_OP_UNIT_TOTAL;
        else if(strcmp(tok, "building-type-count") == 0) nd.op = AI_OP_BLD_COUNT;
        else if(strcmp(tok, "building-type-count-total") == 0) nd.op = AI_OP_BLD_TOTAL;
        else if(strcmp(tok, "strategic-number") == 0) nd.op = AI_OP_SN;
        else if(strcmp(tok, "dropsite-min-distance") == 0) nd.op = AI_OP_DROPSITE_DIST;
        else nd.op = AI_OP_TRUE;
    } else if(nargs == 1) {
        if(strcmp(tok, "civ-selected") == 0) {
            nd.op = AI_OP_CIV_SELECTED;
            nd.b = lookup_symbol(comp, args[0]);
        } else if(strcmp(tok, "resource-found") == 0) {
            nd.op = AI_OP_TRUE;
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
    } else if(strcmp(tok, "attack-now") == 0) {
        act.kind = AI_ACT_ATTACK_NOW;
    } else if(strcmp(tok, "resign") == 0) {
        act.kind = AI_ACT_RESIGN;
    } else if(strcmp(tok, "set-strategic-number") == 0 && nargs >= 2) {
        int32_t sn = lookup_symbol(comp, args[0]);
        if(sn < 0) return;
        act.kind = AI_ACT_SET_SN;
        act.arg0 = (int16_t)sn;
        act.arg1 = lookup_symbol(comp, args[1]);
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
    } else if(strcmp(tok, "build") == 0 && nargs >= 1) {
        act.kind = AI_ACT_BUILD;
        act.arg0 = (int16_t)lookup_symbol(comp, args[0]);
    } else if(strcmp(tok, "research") == 0 && nargs >= 1) {
        act.kind = AI_ACT_RESEARCH;
        act.arg0 = (int16_t)lookup_symbol(comp, args[0]);
    } else if(strcmp(tok, "generate-random-number") == 0 && nargs >= 1) {
        act.kind = AI_ACT_GEN_RAND;
        act.arg1 = lookup_symbol(comp, args[0]);
    } else if(strcmp(tok, "cc-add-resource") == 0 && nargs >= 2) {
        act.kind = AI_ACT_ADD_RES;
        act.arg0 = (int16_t)lookup_symbol(comp, args[0]);
        act.arg1 = lookup_symbol(comp, args[1]);
    } else {
        return;
    }
    int aid = alloc_action(comp->ai);
    if(aid >= 0) {
        comp->ai->actions[aid] = act;
        ++(*act_count);
    }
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
        } else if(strcmp(tok, "defconst") == 0) {
            char cname[64], cval[64];
            if(next_token(&comp->arc, &ts, cname, sizeof cname) &&
               next_token(&comp->arc, &ts, cval, sizeof cval))
                add_const(comp, cname, lookup_symbol(comp, cval));
            skip_sexpr(&comp->arc, &ts);
        } else if(strcmp(tok, "defrule") == 0) {
            int fact_nodes[16], nfacts = 0, root = -1;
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
                }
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
                        .pad = 0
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

    comp.ai = ai;
    comp.civ_id = -1;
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
        ps2_ai_release(ai);
        return NULL;
    }
    free(comp.consts);
    return ai;
}

void ps2_ai_release(ps2_ai_player_t *ai) {
    if(ai == NULL)
        return;
    free(ai->rules);
    free(ai->nodes);
    free(ai->actions);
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
        if(master_id < 0 || o->master->id == master_id)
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
        return cmp_i32(count_player_units(w, p, (int16_t)nd->a, 0, 0), nd->cmp, nd->b);
    case AI_OP_UNIT_TOTAL:
        return cmp_i32(count_player_units(w, p, (int16_t)nd->a, 0, 1), nd->cmp, nd->b);
    case AI_OP_BLD_COUNT:
        return cmp_i32(count_player_units(w, p, (int16_t)nd->a, 1, 0), nd->cmp, nd->b);
    case AI_OP_BLD_TOTAL:
        return cmp_i32(count_player_units(w, p, (int16_t)nd->a, 1, 1), nd->cmp, nd->b);
    case AI_OP_CAN_TRAIN: {
        int16_t mid = (int16_t)nd->b;
        const ps2_object_master_t *m;
        if(mid < 0 || (size_t)mid >= pl->master_count || (m = pl->master[mid]) == NULL)
            return 0;
        /* 288C80: availability, 2E01E0(player, id, 1, NULL, 0, 1, 1), then
         * a train location. */
        if(!m->f42 || ps2_func_2E01E0(pl, mid, 1.0f, NULL, 0, 1, 1) <= 0)
            return 0;
        return count_player_units(w, p, m->train_location, 1, 0) > 0;
    }
    case AI_OP_CAN_BUILD: {
        int16_t mid = (int16_t)nd->b;
        const ps2_object_master_t *m;
        if(mid < 0 || (size_t)mid >= pl->master_count || (m = pl->master[mid]) == NULL)
            return 0;
        /* 288400 rejects these ids, then checks availability and
         * 2E01E0(player, id, 1, NULL, 1, 1, 1). */
        if(mid == 72 || mid == 117 || mid == 155 || mid == 487 || !m->f42)
            return 0;
        return ps2_func_2E01E0(pl, mid, 1.0f, NULL, 1, 1, 1) > 0;
    }
    case AI_OP_CAN_RESEARCH: {
        int16_t tid = (int16_t)nd->b;
        if(native_tech_status(w, p, tid) != 1 ||
           count_player_units(w, p, native_tech_location(w, tid), 1, 0) == 0)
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
    case AI_OP_DIFFICULTY: return cmp_i32(2, nd->cmp, nd->b);
    case AI_OP_CIV_SELECTED: return nd->b >= 0;
    case AI_OP_SN: return cmp_i32(ai->sn[nd->a & 127u], nd->cmp, nd->b);
    case AI_OP_DROPSITE_DIST: return cmp_i32(4, nd->cmp, nd->b);
    default: return 0;
    }
}

static ps2_object_t *find_player_building_for_cmd(const ps2_live_world_t *w, int p,
                                                  int16_t loc_master) {
    const ps2_object_list_t *pl = &w->players[p].objects;
    int16_t i;
    for(i = 0; i < pl->count; ++i) {
        ps2_object_t *b = pl->items[i];
        if(b != NULL && b->state == 2 && b->master != NULL &&
           b->master->type == GENIE_UNIT_BUILDING && b->master->id == loc_master &&
           b->f158 < 4u)
            return b;
    }
    return NULL;
}

static int find_build_site(ps2_live_world_t *w, int p, int16_t mid,
                           float *ox, float *oy) {
    const ps2_object_player_t *pl = &w->players[p];
    const ps2_object_master_t *m;
    const ps2_object_t *anchor = NULL;
    float gap, frac;
    int16_t i;
    int ring, active, found = -1;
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

    active = w->active_player;
    w->active_player = p;
    for(ring = 4; ring <= 20 && found != 0; ++ring) {
        int cx = (int)anchor->x, cy = (int)anchor->y;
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

/* Computer players (player+00 != 1) keep a targetless kind0x6E gather or
 * kind0x65 build action in its search state (3) until the AI retasks the
 * villager. */
static int ai_villager_needs_task(const ps2_object_t *v) {
    const ps2_action_state_t *a;
    if(v->fCC->head == NULL || (a = v->fCC->head->action) == NULL)
        return 1;
    return (a->kind == 0x6E || a->kind == 0x65) && a->f0C == 3 && a->target == NULL;
}

static int ai_farm_taken(const ps2_object_list_t *pl, const ps2_object_t *farm) {
    for(int16_t i = 0; i < pl->count; ++i) {
        const ps2_object_t *u = pl->items[i];
        if(u != NULL && u->state == 2 && u->fCC != NULL && u->fCC->head != NULL &&
           u->fCC->head->action != NULL && u->fCC->head->action->target == farm)
            return 1;
    }
    return 0;
}

/* Nearest gaia resource of the wanted kind (0 food, 1 wood, 3 gold, 2 stone);
 * food also accepts an unworked completed farm of the villager's player. */
static ps2_object_t *ai_find_resource(ps2_live_world_t *w, ps2_object_list_t *gaia_lists[2],
                                      const ps2_object_list_t *pl, const ps2_object_t *v,
                                      int kind) {
    ps2_object_t *best = NULL;
    float best_d2 = 60.0f * 60.0f;
    (void)w;
    for(int k = 0; k < 2; ++k)
    for(int16_t j = 0; j < gaia_lists[k]->count; ++j) {
        ps2_object_t *g = gaia_lists[k]->items[j];
        int match = 0;
        float d2;
        if(g == NULL || g->master == NULL ||
           (!(g->state == 2 && g->hitpoints > 0.0f) &&
            !(g->state == 3 && (g->master->id == 66 || g->master->id == 102) &&
              g->carried_amount > 0.0f)))
            continue;
        if(kind == 0 && (g->master->id == 59 || g->master->id == 594 ||
                         g->master->unit_class == 9))
            match = 1;
        else if(kind == 1 && g->master->unit_class == 15)
            match = 1;
        else if(kind == 3 && g->master->id == 66)
            match = 1;
        else if(kind == 2 && g->master->id == 102)
            match = 1;
        if(!match) continue;
        d2 = (g->x - v->x) * (g->x - v->x) + (g->y - v->y) * (g->y - v->y);
        if(d2 < best_d2) {
            best_d2 = d2;
            best = g;
        }
    }
    if(kind == 0 && best == NULL) {
        best_d2 = 60.0f * 60.0f;
        for(int16_t j = 0; j < pl->count; ++j) {
            ps2_object_t *f = pl->items[j];
            float d2;
            if(f == NULL || f->state != 2 || f->master == NULL || f->master->id != 50 ||
               f->carried_amount <= 0.0f || ai_farm_taken(pl, f))
                continue;
            d2 = (f->x - v->x) * (f->x - v->x) + (f->y - v->y) * (f->y - v->y);
            if(d2 < best_d2) {
                best_d2 = d2;
                best = f;
            }
        }
    }
    return best;
}

static void ai_task_idle_villagers(ps2_live_world_t *w, ps2_ai_player_t *ai) {
    ps2_object_list_t *pl = &w->players[ai->player_index].objects;
    /* 263A30 registers live type10 resources in gaia's flag1 list. */
    ps2_object_list_t *gaia_lists[2] = {&w->players[0].objects,
                                        &w->players[0].flag1_objects};
    int p = ai->player_index;
    int want_food = ai->sn[SN_FOOD_PCT];
    int want_wood = ai->sn[SN_WOOD_PCT];
    int want_gold = ai->sn[SN_GOLD_PCT];
    int n_vil = 0, assigned = 0;
    int16_t i;

    for(i = 0; i < pl->count && assigned < 2; ++i) {
        ps2_object_t *v = pl->items[i];
        int wants_kind = 0;
        ps2_object_t *best = NULL;
        if(v == NULL || v->state != 2 || v->master == NULL || v->fCC == NULL ||
           v->master->unit_class != 4)
            continue;
        ++n_vil;
        if(!ai_villager_needs_task(v))
            continue;
        {
            int tot = want_food + want_wood + want_gold + ai->sn[SN_STONE_PCT];
            int bucket = tot > 0 ? (n_vil * 100 / (n_vil + 1)) % tot : 0;
            int mod = (n_vil * 23 + p * 7) % (tot > 0 ? tot : 100);
            (void)bucket;
            if(mod < want_food) wants_kind = 0;
            else if(mod < want_food + want_wood) wants_kind = 1;
            else if(mod < want_food + want_wood + want_gold) wants_kind = 3;
            else wants_kind = 2;
        }
        for(int attempt = 0; attempt < 4 && best == NULL; ++attempt) {
            static const int order[4] = {0, 1, 3, 2};
            int kind = attempt == 0 ? wants_kind : order[attempt - 1];
            if(attempt > 0 && kind == wants_kind)
                kind = order[3];
            best = ai_find_resource(w, gaia_lists, pl, v, kind);
        }
        if(best != NULL &&
           ps2_func_13A280(v, best, -1, best->x, best->y, best->z, &w->action_queue_view) >= 0)
            ++assigned;
    }
}

static void ai_launch_attack(ps2_live_world_t *w, ps2_ai_player_t *ai) {
    int p = ai->player_index;
    ps2_object_t *target = NULL;
    float tx = 0.0f, ty = 0.0f;
    size_t q;
    int16_t i;

    for(q = 1; q < w->registry.player_count; ++q) {
        const ps2_object_list_t *el;
        if((int)q == p || (w->diplomacy[p][q] != 3 && w->players[p].relations[q] != 0))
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

    for(i = 0; i < w->players[p].objects.count; ++i) {
        ps2_object_t *u = w->players[p].objects.items[i];
        if(u == NULL || u->state != 2 || u->master == NULL || u->fCC == NULL ||
           u->master->type != GENIE_UNIT_CREATABLE || u->master->unit_class == 4 ||
           u->master->speed <= 0.0f)
            continue;
        if(u->fCC->head != NULL)
            continue;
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

    ai->econ_accum_ms += dt_ms;
    if(ai->econ_accum_ms < 2000u)
        return;
    ai->econ_accum_ms = 0u;

    for(r = 0; r < ai->rule_count; ++r) {
        ps2_ai_rule_t *rule = &ai->rules[r];
        uint16_t a;
        if(rule->disabled)
            continue;
        if(!eval_node(w, ai, rule->node_root, 0))
            continue;
        for(a = 0; a < rule->action_count; ++a) {
            const ps2_ai_action_t *act = &ai->actions[rule->action_start + a];
            switch(act->kind) {
            case AI_ACT_DISABLE_SELF:
                rule->disabled = 1u;
                break;
            case AI_ACT_SET_SN:
                if(act->arg0 >= 0 && act->arg0 < 128)
                    ai->sn[act->arg0] = act->arg1;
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
                break;
            }
            case AI_ACT_TRAIN: {
                const ps2_object_master_t *m =
                    (act->arg0 >= 0 && (size_t)act->arg0 < w->players[p].master_count)
                        ? w->players[p].master[act->arg0] : NULL;
                if(m != NULL) {
                    ps2_object_t *b = find_player_building_for_cmd(w, p, m->train_location);
                    if(b != NULL)
                        (void)ps2_live_world_train_unit_for(w, p, b, act->arg0);
                }
                break;
            }
            case AI_ACT_BUILD: {
                float bx = 0.0f, by = 0.0f;
                const ps2_object_player_t *bp = &w->players[p];
                const ps2_object_master_t *bm =
                    (act->arg0 >= 0 && (size_t)act->arg0 < bp->master_count)
                        ? bp->master[act->arg0] : NULL;
                if(bm == NULL || bm->type != GENIE_UNIT_BUILDING || !bm->f42 ||
                   ps2_func_2E01E0(bp, act->arg0, 1.0f, NULL, 1, 0, 0) <= 0)
                    break;
                /* One pending foundation per building type at a time. */
                if(count_player_units(w, p, act->arg0, 1, 1) >
                   count_player_units(w, p, act->arg0, 1, 0))
                    break;
                if(find_build_site(w, p, act->arg0, &bx, &by) == 0)
                    (void)ps2_live_world_place_building_for(w, p, act->arg0, bx, by);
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
                ai_launch_attack(w, ai);
                break;
            case AI_ACT_ADD_RES:
                if(act->arg0 >= 0 && act->arg0 <= 3)
                    (void)ps2_func_204160(&w->players[p], act->arg0, (float)act->arg1, 1);
                break;
            case AI_ACT_RESIGN:
                break;
            default:
                break;
            }
        }
    }
    ai_task_idle_villagers(w, ai);
}
