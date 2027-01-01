#ifdef __clang__
#pragma STDC FP_CONTRACT OFF
#endif
#include "ps2_rms.h"
#include "ps2_rms_gen.h"
#include "ps2_object.h"
#include "ps2_random.h"
#include "ps2_scenario.h"
#include "genie_data.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Real ALL_DATA.BIN E[5] .rms random map generator returning a standard
 * ps2_campaign_session_t ready for ps2_live_world_create(). */

typedef struct {
    const char *archive_name;
    const char *display_name;
} rms_map_info_t;

static const rms_map_info_t g_rms_maps[14] = {
    { "arabia.rms",       "Arabia" },
    { "archipelago.rms",  "Archipelago" },
    { "baltic.rms",       "Baltic" },
    { "coastal.rms",      "Coastal" },
    { "continental.rms",  "Continental" },
    { "crater_lake.rms",  "Crater Lake" },
    { "fortress.rms",     "Fortress" },
    { "gold_rush.rms",    "Gold Rush" },
    { "highland.rms",     "Highland" },
    { "islands.rms",      "Islands" },
    { "mediterranean.rms","Mediterranean" },
    { "migration.rms",    "Migration" },
    { "rivers.rms",       "Rivers" },
    { "team_islands.rms", "Team Islands" }
};

static const char *const g_civ_names[GENIE_CIV_COUNT] = {
    "Gaia", "Britons", "Franks", "Goths", "Teutons",
    "Japanese", "Chinese", "Byzantines", "Persians",
    "Saracens", "Turks", "Vikings", "Mongols", "Celts"
};

void ps2_rms_fix_mode(ps2_rms_config_t *cfg) {
    if(cfg->game_mode != PS2_RMS_MODE_DEATHMATCH)
        return;
    cfg->resources = 0;
    if(cfg->victory_score < 8000)
        cfg->victory_score = 8000;
}

int ps2_rms_map_count(void) { return 14; }

const char *ps2_rms_map_name(int index) {
    if(index < 0 || index >= 14) return "Arabia";
    return g_rms_maps[index].display_name;
}

/* 37E050; 14 is any of them */
unsigned ps2_rms_map_text(int map) {
    if(map < 0 || map > 14)
        map = 0;
    return map < 3 ? 0x2a7bu + (unsigned)map : map < 14 ? 0x2a7cu + (unsigned)map : 0x2a8au;
}

const char *ps2_rms_civ_name(int civ_id) {
    if(civ_id < 1 || civ_id >= (int)GENIE_CIV_COUNT) return "Britons";
    return g_civ_names[civ_id];
}

typedef struct {
    char name[36];
    int32_t value;
} rms_const_t;

typedef struct {
    const uint8_t *raw;
    size_t size;
    uint16_t count;
    uint16_t stride;
    uint32_t str_off;
    uint16_t str_count;
} rms_arc_t;

typedef struct {
    rms_arc_t arc;
    ps2_scn_world_t *world;
    const ps2_rms_config_t *cfg;
    rms_const_t consts[128];
    int const_count;
    char defines[48][32];
    int define_count;
    float px[PS2_SCN_MAX_PLAYERS], py[PS2_SCN_MAX_PLAYERS];
    int placed_objects;
} rms_ctx_t;

static uint16_t rms_u16(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t rms_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint32_t rms_rand_u(int mod) {
    int r = ps2_func_1AAB30();
    return mod > 0 ? (uint32_t)(r % mod) : 0u;
}

static int parse_rms_archive(const uint8_t *raw, size_t size, rms_arc_t *out) {
    uint16_t cnt, st;
    uint32_t tail;
    if(raw == NULL || size < 40u || out == NULL)
        return -1;
    cnt = rms_u16(raw);
    st = rms_u16(raw + 2u);
    if(cnt < 2u || st == 0u || 4u + (size_t)cnt * 36u > size)
        return -1;
    tail = rms_u32(raw + 4u + (size_t)(cnt - 1u) * 36u + 32u);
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

static int find_rms_entry(const rms_arc_t *arc, const char *name,
                          uint32_t *s_out, uint32_t *e_out) {
    uint16_t i;
    for(i = 0; i + 1u < arc->count; ++i) {
        char buf[33];
        const uint8_t *ent = arc->raw + 4u + (size_t)i * 36u;
        size_t len = strnlen((const char *)ent, 32u);
        memcpy(buf, ent, len);
        buf[len] = '\0';
        if(strcmp(buf, name) == 0) {
            uint32_t s = rms_u32(ent + 32u);
            uint32_t e = rms_u32(arc->raw + 4u + (size_t)(i + 1u) * 36u + 32u);
            if(s <= e && e <= arc->size) {
                *s_out = s;
                *e_out = e;
                return 0;
            }
        }
    }
    return -1;
}

static void rms_tok(const rms_arc_t *arc, uint16_t idx, char *out, size_t cap) {
    const uint8_t *s;
    size_t len;
    if(idx >= arc->str_count) {
        out[0] = '\0';
        return;
    }
    s = arc->raw + arc->str_off + (size_t)idx * arc->stride;
    len = strnlen((const char *)s, arc->stride);
    while(len > 0u && (s[len - 1u] == ' ' || s[len - 1u] == '\t' || s[len - 1u] == '\r'))
        --len;
    while(len > 0u && (*s == ' ' || *s == '\t')) {
        ++s;
        --len;
    }
    if(len >= cap) len = cap - 1u;
    memcpy(out, s, len);
    out[len] = '\0';
}

static void rms_add_const(rms_ctx_t *ctx, const char *nm, int32_t val) {
    int i;
    for(i = 0; i < ctx->const_count; ++i) {
        if(strcmp(ctx->consts[i].name, nm) == 0) {
            ctx->consts[i].value = val;
            return;
        }
    }
    if(ctx->const_count < 128) {
        snprintf(ctx->consts[ctx->const_count].name, 36, "%.35s", nm);
        ctx->consts[ctx->const_count].value = val;
        ++ctx->const_count;
    }
}

static void rms_add_define(rms_ctx_t *ctx, const char *nm) {
    int i;
    for(i = 0; i < ctx->define_count; ++i) {
        if(strcmp(ctx->defines[i], nm) == 0)
            return;
    }
    if(ctx->define_count < 48)
        snprintf(ctx->defines[ctx->define_count++], 32, "%.31s", nm);
}

static int rms_is_defined(const rms_ctx_t *ctx, const char *nm) {
    int i;
    for(i = 0; i < ctx->define_count; ++i) {
        if(strcmp(ctx->defines[i], nm) == 0)
            return 1;
    }
    return 0;
}

static int32_t rms_val(const rms_ctx_t *ctx, const char *s) {
    int i;
    if((s[0] >= '0' && s[0] <= '9') || (s[0] == '-' && isdigit((unsigned char)s[1])))
        return (int32_t)strtol(s, NULL, 10);
    for(i = 0; i < ctx->const_count; ++i) {
        if(strcmp(ctx->consts[i].name, s) == 0)
            return ctx->consts[i].value;
    }
    /* Standard AoE2 object/terrain names referenced in RMS scripts */
    if(strcmp(s, "TOWN_CENTER") == 0) return 109;
    if(strcmp(s, "VILLAGER") == 0) return 83;
    if(strcmp(s, "SCOUT") == 0) return 448;
    if(strcmp(s, "SHEEP") == 0) return 594;
    if(strcmp(s, "FORAGE") == 0) return 59;
    if(strcmp(s, "GOLD") == 0) return 66;
    if(strcmp(s, "STONE") == 0) return 102;
    if(strcmp(s, "BOAR") == 0) return 48;
    if(strcmp(s, "DEER") == 0) return 65;
    if(strcmp(s, "RELIC") == 0) return 285;
    if(strcmp(s, "WOLF") == 0 || strcmp(s, "RABID_WOLF") == 0) return 126;
    if(strcmp(s, "CASTLE") == 0) return 82;
    if(strcmp(s, "KING") == 0) return 434;
    if(strcmp(s, "WATCH_TOWER") == 0) return 79;
    if(strcmp(s, "FOREST_TREE") == 0) return 411;
    if(strcmp(s, "OAKTREE") == 0) return 349;
    if(strcmp(s, "PINETREE") == 0) return 350;
    if(strcmp(s, "PALMTREE") == 0) return 351;
    if(strcmp(s, "BAMBOO_TREE") == 0) return 348;
    if(strcmp(s, "CACTUS") == 0) return 709;
    if(strcmp(s, "FISH") == 0 || strcmp(s, "SALMON") == 0) return 455;
    if(strcmp(s, "MARLIN1") == 0) return 450;
    if(strcmp(s, "MARLIN2") == 0) return 451;
    if(strcmp(s, "GRASS") == 0) return 0;
    if(strcmp(s, "WATER") == 0) return 1;
    if(strcmp(s, "BEACH") == 0) return 2;
    if(strcmp(s, "DIRT3") == 0) return 3;
    if(strcmp(s, "SHALLOW") == 0) return 4;
    if(strcmp(s, "LEAVES") == 0) return 5;
    if(strcmp(s, "DIRT") == 0) return 6;
    if(strcmp(s, "GRASS3") == 0) return 9;
    if(strcmp(s, "FOREST") == 0) return 10;
    if(strcmp(s, "DIRT2") == 0) return 11;
    if(strcmp(s, "GRASS2") == 0) return 12;
    if(strcmp(s, "PALM_DESERT") == 0) return 13;
    if(strcmp(s, "DESERT") == 0) return 14;
    if(strcmp(s, "BAMBOO") == 0) return 18;
    if(strcmp(s, "PINE_FOREST") == 0) return 19;
    if(strcmp(s, "DEEP_WATER") == 0) return 22;
    if(strcmp(s, "MED_WATER") == 0) return 23;
    return -1;
}

static void add_scn_unit(rms_ctx_t *ctx, int p, int16_t id, float x, float y, float ang) {
    ps2_scn_player_t *sp;
    ps2_scn_unit_t *u;
    int mw = ctx->world->map.width, mh = ctx->world->map.height;
    if(id < 0 || p < 0 || p >= ctx->world->player_count)
        return;
    if(x < 1.5f) x = 1.5f;
    if(y < 1.5f) y = 1.5f;
    if(x > (float)mw - 1.5f) x = (float)mw - 1.5f;
    if(y > (float)mh - 1.5f) y = (float)mh - 1.5f;

    sp = &ctx->world->player[p];
    u = realloc(sp->units, (size_t)(sp->unit_count + 1) * sizeof *sp->units);
    if(u == NULL)
        return;
    sp->units = u;
    memset(&u[sp->unit_count], 0, sizeof u[sp->unit_count]);
    u[sp->unit_count].x = x;
    u[sp->unit_count].y = y;
    u[sp->unit_count].z = 0.0f;
    u[sp->unit_count].id = ctx->world->next_object_id++;
    u[sp->unit_count].type = id;
    u[sp->unit_count].state = 2;
    u[sp->unit_count].angle = ang;
    u[sp->unit_count].frame = 0;
    u[sp->unit_count].garrison = -1;
    ++sp->unit_count;
    ++ctx->placed_objects;
}

static int near_any_player(const rms_ctx_t *ctx, float x, float y, float min_d) {
    int p;
    for(p = 1; p < ctx->world->player_count; ++p) {
        float dx = x - ctx->px[p], dy = y - ctx->py[p];
        if(dx * dx + dy * dy < min_d * min_d)
            return 1;
    }
    return 0;
}

static int rms_team(const ps2_rms_config_t *cfg, int p) {
    return p >= 1 && p <= 4 && cfg->player_team[p - 1] >= 1 && cfg->player_team[p - 1] <= 4 ?
        cfg->player_team[p - 1] : 0;
}

/* 2FC950: a computer whose colour is taken gets the first free one. */
static uint8_t rms_color(const ps2_rms_config_t *cfg, int player) {
    unsigned used = 0;
    int color = 0;
    for(int p = 1; p <= player && p <= 4; ++p) {
        color = cfg->player_color[p - 1] & 7;
        if((used & 1u << color) != 0)
            for(color = 0; (used & 1u << color) != 0; ++color) {}
        used |= 1u << color;
    }
    return (uint8_t)(color + 1);
}

static int rms_person(const ps2_rms_config_t *cfg, int p) {
    return cfg->people != 0 ? cfg->people >> p & 1 : p == 1;
}

/* 330950: the same team, or two computers without one. */
static int rms_allies(const ps2_rms_config_t *cfg, int a, int b) {
    int team = rms_team(cfg, a);
    return cfg->rules >= PS2_RULES_START && a >= 1 && b >= 1 && a != b &&
           rms_team(cfg, b) == team && (team != 0 || (!rms_person(cfg, a) && !rms_person(cfg, b)));
}

static void paint_blob(ps2_scn_map_t *map, int cx, int cy, int target_tiles,
                       uint8_t terrain, int base_filter, int avoid_players,
                       const rms_ctx_t *ctx) {
    int mw = map->width, mh = map->height;
    int rx = (int)(sqrtf((float)target_tiles) * 0.7f) + 2;
    int placed = 0, x, y;
    for(y = cy - rx; y <= cy + rx && placed < target_tiles; ++y) {
        for(x = cx - rx; x <= cx + rx && placed < target_tiles; ++x) {
            float dx = (float)(x - cx), dy = (float)(y - cy);
            float n = (float)(rms_rand_u(100)) * 0.008f + 0.65f;
            if(x < 1 || y < 1 || x >= mw - 1 || y >= mh - 1) continue;
            if(dx * dx + dy * dy > (float)(rx * rx) * n) continue;
            if(avoid_players && near_any_player(ctx, (float)x, (float)y, 11.0f)) continue;
            ps2_scn_tile_t *t = &map->tiles[y * mw + x];
            if(base_filter >= 0 && t->terrain != (uint8_t)base_filter) continue;
            t->terrain = terrain;
            ++placed;
        }
    }
}

/* 230530 takes the players in random order; 238A60 (team together) follows
 * each one with its allies. The port keeps its circle instead of the band. */
static void player_land_order(const rms_ctx_t *ctx, int order[PS2_SCN_MAX_PLAYERS]) {
    int n = ctx->world->player_count - 1, count = 0;
    int mixed[PS2_SCN_MAX_PLAYERS], used[PS2_SCN_MAX_PLAYERS] = {0};
    for(int i = 0; i < n; ++i)
        order[i] = mixed[i] = i + 1;
    if(ctx->cfg->rules < PS2_RULES_START)
        return;
    for(int i = n - 1; i > 0; --i) {
        int j = (int)rms_rand_u((uint32_t)i + 1u), t = mixed[i];
        mixed[i] = mixed[j];
        mixed[j] = t;
    }
    for(int i = 0; i < n; ++i)
        for(int j = i; j < n; ++j) {
            int a = mixed[i], b = mixed[j];
            if(used[b] || (a != b && (!ctx->cfg->team_together || !rms_allies(ctx->cfg, a, b))))
                continue;
            used[b] = 1;
            order[count++] = b;
        }
}

static void place_player_lands(rms_ctx_t *ctx, uint8_t ter, int base_sz, int land_pct) {
    int mw = ctx->world->map.width, mh = ctx->world->map.height;
    int n = ctx->world->player_count - 1;
    float base_a = (float)rms_rand_u(360) * (3.1415926f / 180.0f);
    float ring = (float)mw * 0.31f;
    int order[PS2_SCN_MAX_PLAYERS];
    int per_tiles = (mw * mh * (land_pct > 0 ? land_pct : 30)) / (100 * (n > 0 ? n : 1));
    int i;
    if(per_tiles < base_sz * base_sz * 3) per_tiles = base_sz * base_sz * 3;
    player_land_order(ctx, order);
    for(i = 0; i < n; ++i) {
        const int p = order[i];
        float ang = base_a + (2.0f * 3.1415926f * (float)i) / (float)n;
        float cx = (float)mw * 0.5f + cosf(ang) * ring;
        float cy = (float)mh * 0.5f + sinf(ang) * ring;
        if(cx < 14.0f) cx = 14.0f;
        if(cy < 14.0f) cy = 14.0f;
        if(cx > (float)mw - 14.0f) cx = (float)mw - 14.0f;
        if(cy > (float)mh - 14.0f) cy = (float)mh - 14.0f;
        ctx->px[p] = cx;
        ctx->py[p] = cy;
        paint_blob(&ctx->world->map, (int)cx, (int)cy, per_tiles, ter, -1, 0, ctx);
    }
}

static int is_water_terrain(uint8_t t) {
    return t == 1 || t == 4 || t == 22 || t == 23;
}

static void smooth_elevation(ps2_scn_map_t *map) {
    int mw = map->width, mh = map->height, pass, x, y;
    for(pass = 0; pass < 4; ++pass) {
        for(y = 1; y < mh - 1; ++y) {
            for(x = 1; x < mw - 1; ++x) {
                ps2_scn_tile_t *t = &map->tiles[y * mw + x];
                if(is_water_terrain(t->terrain)) {
                    t->elevation = 0;
                    continue;
                }
                int nb[4] = {
                    map->tiles[(y - 1) * mw + x].elevation,
                    map->tiles[(y + 1) * mw + x].elevation,
                    map->tiles[y * mw + x - 1].elevation,
                    map->tiles[y * mw + x + 1].elevation
                };
                for(int k = 0; k < 4; ++k) {
                    if(t->elevation > nb[k] + 1)
                        t->elevation = (uint8_t)(nb[k] + 1);
                }
            }
        }
    }
}

typedef struct {
    uint16_t *toks;
    int count;
    int pos;
} rms_stream_t;

static int append_script_tokens(const rms_arc_t *arc, const char *name,
                                rms_stream_t *st, int depth) {
    uint32_t s, e, p;
    if(depth > 6 || find_rms_entry(arc, name, &s, &e) != 0)
        return -1;
    for(p = s; p + 2u <= e; p += 2u) {
        uint16_t t = rms_u16(arc->raw + p);
        char txt[64];
        if(t == 0xFFFEu) continue;
        if(t == 0xFFFFu) break;
        rms_tok(arc, t, txt, sizeof txt);
        if(strcmp(txt, "#include_drs") == 0 && p + 4u <= e) {
            uint16_t nt = rms_u16(arc->raw + p + 2u);
            char inc[64];
            rms_tok(arc, nt, inc, sizeof inc);
            p += 2u;
            /* Skip optional resource id right after #include_drs name */
            if(p + 2u <= e) {
                uint16_t maybe_id = rms_u16(arc->raw + p + 2u);
                char it[64];
                rms_tok(arc, maybe_id, it, sizeof it);
                if(isdigit((unsigned char)it[0])) p += 2u;
            }
            (void)append_script_tokens(arc, inc, st, depth + 1);
            continue;
        }
        uint16_t *nb = realloc(st->toks, (size_t)(st->count + 1) * sizeof(uint16_t));
        if(nb == NULL) return -1;
        st->toks = nb;
        st->toks[st->count++] = t;
    }
    return 0;
}

static int next_rms(const rms_arc_t *arc, rms_stream_t *st, char *out, size_t cap) {
    if(st->pos >= st->count) return 0;
    rms_tok(arc, st->toks[st->pos++], out, cap);
    return 1;
}

/* 22D930, objects without grouping: every tile in random order, far enough
 * from each start (22D650) and, with 22D840, from the ones already placed. */
static void spread_relics(rms_ctx_t *ctx, int16_t id, int count, int from_players, int apart) {
    const ps2_scn_map_t *map = &ctx->world->map;
    int tiles = map->width * map->height, placed = 0;
    int spot[16][2];
    uint16_t *order = malloc((size_t)tiles * sizeof *order);
    if(order == NULL)
        return;
    for(int i = 0; i < tiles; ++i)
        order[i] = (uint16_t)i;
    if(count > 16)
        count = 16;
    for(int left = tiles; left > 0 && placed < count; --left) {
        int pick = (int)rms_rand_u((uint32_t)left);
        int x = order[pick] % map->width, y = order[pick] / map->width, ok;
        uint8_t ter = map->tiles[order[pick]].terrain;
        order[pick] = order[left - 1];
        ok = x >= 3 && y >= 3 && x < map->width - 3 && y < map->height - 3 &&
             !is_water_terrain(ter) && ter != 10 && ter != 13 && ter != 18 && ter != 19;
        for(int p = 1; p < ctx->world->player_count && ok; ++p)
            ok = abs(x - (int)ctx->px[p]) >= from_players ||
                 abs(y - (int)ctx->py[p]) >= from_players;
        for(int i = 0; i < placed && ok; ++i)
            ok = abs(x - spot[i][0]) > apart || abs(y - spot[i][1]) > apart;
        for(int p = 0; p < ctx->world->player_count && ok; ++p)
            for(int i = 0; i < ctx->world->player[p].unit_count && ok; ++i) {
                const ps2_scn_unit_t *u = &ctx->world->player[p].units[i];
                ok = fabsf(u->x - (float)x - 0.5f) > 1.5f || fabsf(u->y - (float)y - 0.5f) > 1.5f;
            }
        if(!ok)
            continue;
        spot[placed][0] = x;
        spot[placed][1] = y;
        ++placed;
        add_scn_unit(ctx, 0, id, (float)x + 0.5f, (float)y + 0.5f, 0.0f);
    }
    free(order);
}

static void execute_rms_tokens(rms_ctx_t *ctx, rms_stream_t *st) {
    int if_stack[16], if_taken[16], sp = 0;
    int section = 0; /* 1 player, 2 land, 3 elev, 4 terrain, 5 obj */
    char tok[64];
    int mw = ctx->world->map.width, mh = ctx->world->map.height;

    while(next_rms(&ctx->arc, st, tok, sizeof tok)) {
        int active = 1, i;
        for(i = 0; i < sp; ++i) if(!if_stack[i]) { active = 0; break; }

        if(strcmp(tok, "if") == 0) {
            char cond[64];
            int ok = 0;
            if(next_rms(&ctx->arc, st, cond, sizeof cond))
                ok = rms_is_defined(ctx, cond);
            if(sp < 16) {
                if_stack[sp] = active ? ok : 0;
                if_taken[sp] = ok;
                ++sp;
            }
            continue;
        }
        if(strcmp(tok, "elseif") == 0) {
            char cond[64];
            int ok = 0;
            if(next_rms(&ctx->arc, st, cond, sizeof cond))
                ok = rms_is_defined(ctx, cond);
            if(sp > 0) {
                int parent_ok = 1;
                for(i = 0; i < sp - 1; ++i) if(!if_stack[i]) parent_ok = 0;
                if(parent_ok && !if_taken[sp - 1] && ok) {
                    if_stack[sp - 1] = 1;
                    if_taken[sp - 1] = 1;
                } else {
                    if_stack[sp - 1] = 0;
                }
            }
            continue;
        }
        if(strcmp(tok, "else") == 0) {
            if(sp > 0) {
                int parent_ok = 1;
                for(i = 0; i < sp - 1; ++i) if(!if_stack[i]) parent_ok = 0;
                if_stack[sp - 1] = (parent_ok && !if_taken[sp - 1]) ? 1 : 0;
            }
            continue;
        }
        if(strcmp(tok, "endif") == 0) {
            if(sp > 0) --sp;
            continue;
        }
        if(!active) continue;

        if(strcmp(tok, "#const") == 0) {
            char nm[64], val[64];
            if(next_rms(&ctx->arc, st, nm, sizeof nm) &&
               next_rms(&ctx->arc, st, val, sizeof val))
                rms_add_const(ctx, nm, rms_val(ctx, val));
        } else if(strcmp(tok, "#define") == 0) {
            char nm[64];
            if(next_rms(&ctx->arc, st, nm, sizeof nm))
                rms_add_define(ctx, nm);
        } else if(strcmp(tok, "start_random") == 0) {
            int roll = (int)rms_rand_u(100), acc = 0, triggered = 0;
            while(next_rms(&ctx->arc, st, tok, sizeof tok)) {
                if(strcmp(tok, "end_random") == 0) break;
                if(strcmp(tok, "percent_chance") == 0) {
                    char pv[32];
                    int ch = next_rms(&ctx->arc, st, pv, sizeof pv) ? rms_val(ctx, pv) : 0;
                    acc += ch;
                    if(!triggered && roll < acc) {
                        triggered = 1;
                        if(next_rms(&ctx->arc, st, tok, sizeof tok) && strcmp(tok, "#define") == 0) {
                            char dn[64];
                            if(next_rms(&ctx->arc, st, dn, sizeof dn)) rms_add_define(ctx, dn);
                        }
                    }
                }
            }
        } else if(strcmp(tok, "<PLAYER_SETUP>") == 0) { section = 1; }
        else if(strcmp(tok, "<LAND_GENERATION>") == 0) { section = 2; }
        else if(strcmp(tok, "<ELEVATION_GENERATION>") == 0) { section = 3; }
        else if(strcmp(tok, "<TERRAIN_GENERATION>") == 0) { section = 4; }
        else if(strcmp(tok, "<OBJECTS_GENERATION>") == 0) { section = 5; }
        else if(section == 2 && strcmp(tok, "base_terrain") == 0) {
            char tn[64];
            if(next_rms(&ctx->arc, st, tn, sizeof tn)) {
                int32_t t = rms_val(ctx, tn);
                if(t >= 0) {
                    int k;
                    for(k = 0; k < mw * mh; ++k)
                        ctx->world->map.tiles[k].terrain = (uint8_t)t;
                }
            }
        } else if(section == 2 && (strcmp(tok, "create_player_lands") == 0 ||
                                   strcmp(tok, "create_land") == 0)) {
            int is_pl = (strcmp(tok, "create_player_lands") == 0);
            int32_t ter = 0, bsz = 9, pct = 25;
            if(next_rms(&ctx->arc, st, tok, sizeof tok) && strcmp(tok, "{") == 0) {
                while(next_rms(&ctx->arc, st, tok, sizeof tok)) {
                    if(strcmp(tok, "}") == 0) break;
                    if(strcmp(tok, "terrain_type") == 0 && next_rms(&ctx->arc, st, tok, sizeof tok))
                        ter = rms_val(ctx, tok);
                    else if(strcmp(tok, "base_size") == 0 && next_rms(&ctx->arc, st, tok, sizeof tok))
                        bsz = rms_val(ctx, tok);
                    else if(strcmp(tok, "land_percent") == 0 && next_rms(&ctx->arc, st, tok, sizeof tok))
                        pct = rms_val(ctx, tok);
                }
            }
            if(ter < 0) ter = 0;
            if(is_pl) place_player_lands(ctx, (uint8_t)ter, bsz, pct);
            else {
                int tiles = (mw * mh * (pct > 0 ? pct : 12)) / 100;
                paint_blob(&ctx->world->map, mw / 2, mh / 2, tiles, (uint8_t)ter, -1, 0, ctx);
            }
        } else if(section == 3 && strcmp(tok, "create_elevation") == 0) {
            char hv[32];
            int hmax = next_rms(&ctx->arc, st, hv, sizeof hv) ? rms_val(ctx, hv) : 3;
            int clumps = 8, x, y;
            if(next_rms(&ctx->arc, st, tok, sizeof tok) && strcmp(tok, "{") == 0) {
                while(next_rms(&ctx->arc, st, tok, sizeof tok)) {
                    if(strcmp(tok, "}") == 0) break;
                    if(strcmp(tok, "number_of_clumps") == 0 && next_rms(&ctx->arc, st, tok, sizeof tok))
                        clumps = rms_val(ctx, tok);
                }
            }
            if(hmax < 1) hmax = 1;
            if(hmax > 5) hmax = 5;
            for(int c = 0; c < clumps; ++c) {
                int cx = 8 + (int)rms_rand_u(mw - 16);
                int cy = 8 + (int)rms_rand_u(mh - 16);
                int rad = 4 + (int)rms_rand_u(6);
                if(near_any_player(ctx, (float)cx, (float)cy, 10.0f)) continue;
                for(y = cy - rad; y <= cy + rad; ++y) {
                    for(x = cx - rad; x <= cx + rad; ++x) {
                        if(x < 1 || y < 1 || x >= mw - 1 || y >= mh - 1) continue;
                        float d = sqrtf((float)((x - cx) * (x - cx) + (y - cy) * (y - cy)));
                        if(d < (float)rad) {
                            int e = (int)((1.0f - d / (float)rad) * (float)hmax);
                            ps2_scn_tile_t *t = &ctx->world->map.tiles[y * mw + x];
                            if(!is_water_terrain(t->terrain) && t->elevation < (uint8_t)e)
                                t->elevation = (uint8_t)e;
                        }
                    }
                }
            }
        } else if(section == 4 && strcmp(tok, "create_terrain") == 0) {
            char tn[64];
            int32_t ter = next_rms(&ctx->arc, st, tn, sizeof tn) ? rms_val(ctx, tn) : -1;
            int32_t base_f = -1, clumps = 8, tiles = 200, avoid = 0, pct = 0;
            if(next_rms(&ctx->arc, st, tok, sizeof tok) && strcmp(tok, "{") == 0) {
                while(next_rms(&ctx->arc, st, tok, sizeof tok)) {
                    if(strcmp(tok, "}") == 0) break;
                    if(strcmp(tok, "base_terrain") == 0 && next_rms(&ctx->arc, st, tok, sizeof tok))
                        base_f = rms_val(ctx, tok);
                    else if(strcmp(tok, "number_of_clumps") == 0 && next_rms(&ctx->arc, st, tok, sizeof tok))
                        clumps = rms_val(ctx, tok);
                    else if(strcmp(tok, "number_of_tiles") == 0 && next_rms(&ctx->arc, st, tok, sizeof tok))
                        tiles = rms_val(ctx, tok);
                    else if(strcmp(tok, "land_percent") == 0 && next_rms(&ctx->arc, st, tok, sizeof tok))
                        pct = rms_val(ctx, tok);
                    else if(strcmp(tok, "set_avoid_player_start_areas") == 0)
                        avoid = 1;
                }
            }
            if(ter >= 0) {
                int total = pct > 0 ? (mw * mh * pct) / 100 : tiles;
                int per = clumps > 0 ? total / clumps : total;
                if(per < 12) per = 12;
                if(clumps > 24) clumps = 24;
                for(int c = 0; c < clumps; ++c) {
                    int cx = 4 + (int)rms_rand_u(mw - 8);
                    int cy = 4 + (int)rms_rand_u(mh - 8);
                    paint_blob(&ctx->world->map, cx, cy, per, (uint8_t)ter, base_f, avoid, ctx);
                }
            }
        } else if(section == 5 && strcmp(tok, "create_object") == 0) {
            char on[64];
            int32_t oid = next_rms(&ctx->arc, st, on, sizeof on) ? rms_val(ctx, on) : -1;
            int per_player = 0, gaia_only = 0, num_obj = 1, num_grp = 1;
            int min_d = 4, max_d = 18, apart = 0;
            if(next_rms(&ctx->arc, st, tok, sizeof tok) && strcmp(tok, "{") == 0) {
                while(next_rms(&ctx->arc, st, tok, sizeof tok)) {
                    if(strcmp(tok, "}") == 0) break;
                    if(strcmp(tok, "set_place_for_every_player") == 0) per_player = 1;
                    else if(strcmp(tok, "set_gaia_object_only") == 0) gaia_only = 1;
                    else if(strcmp(tok, "number_of_objects") == 0 && next_rms(&ctx->arc, st, tok, sizeof tok))
                        num_obj = rms_val(ctx, tok);
                    else if(strcmp(tok, "number_of_groups") == 0 && next_rms(&ctx->arc, st, tok, sizeof tok))
                        num_grp = rms_val(ctx, tok);
                    else if(strcmp(tok, "min_distance_to_players") == 0 && next_rms(&ctx->arc, st, tok, sizeof tok))
                        min_d = rms_val(ctx, tok);
                    else if(strcmp(tok, "max_distance_to_players") == 0 && next_rms(&ctx->arc, st, tok, sizeof tok))
                        max_d = rms_val(ctx, tok);
                    else if(strcmp(tok, "temp_min_distance_group_placement") == 0 && next_rms(&ctx->arc, st, tok, sizeof tok))
                        apart = rms_val(ctx, tok);
                }
            }
            if(oid < 0) continue;
            if(oid == 285 && ctx->cfg->rules >= PS2_RULES_SPREAD_RELICS) {
                spread_relics(ctx, (int16_t)oid, num_obj, min_d, apart);
                continue;
            }
            if(per_player) {
                int p;
                for(p = 1; p < ctx->world->player_count; ++p) {
                    int owner = gaia_only ? 0 : p;
                    int d = (oid == 109) ? 0 : (min_d > 0 ? min_d : 3);
                    if(oid == 117) {
                        /* Wall requests (fortress.rms asks for 9999) are not
                         * stacked at one point: approximate the original ring
                         * with one wall per free land tile at the mid radius. */
                        float r = 0.5f * (float)(d + (max_d > d ? max_d : d));
                        int x0 = (int)(ctx->px[p] - r) - 1, x1 = (int)(ctx->px[p] + r) + 1;
                        int y0 = (int)(ctx->py[p] - r) - 1, y1 = (int)(ctx->py[p] + r) + 1;
                        int placed = 0;
                        for(int ty = y0; ty <= y1 && placed < num_obj; ++ty) {
                            for(int tx = x0; tx <= x1 && placed < num_obj; ++tx) {
                                float cx = (float)tx + 0.5f, cy = (float)ty + 0.5f;
                                float dx = cx - ctx->px[p], dy = cy - ctx->py[p];
                                float dd = sqrtf(dx * dx + dy * dy);
                                if(dd < r - 0.5f || dd >= r + 0.5f)
                                    continue;
                                if(tx < 2 || ty < 2 || tx >= mw - 2 || ty >= mh - 2)
                                    continue;
                                if(is_water_terrain(ctx->world->map.tiles[ty * mw + tx].terrain))
                                    continue;
                                add_scn_unit(ctx, owner, (int16_t)oid, cx, cy, 0.0f);
                                ++placed;
                            }
                        }
                        continue;
                    }
                    for(int g = 0; g < num_grp; ++g) {
                        float ang = (float)rms_rand_u(360) * 0.017453f;
                        float dist = (oid == 109) ? 0.0f : (float)(d + (max_d > d ? (int)rms_rand_u(max_d - d) : 0));
                        float gx = ctx->px[p] + cosf(ang) * dist;
                        float gy = ctx->py[p] + sinf(ang) * dist;
                        for(int k = 0; k < num_obj; ++k) {
                            float ox = gx + (k > 0 ? ((float)(k % 3) - 1.0f) * 1.1f : 0.0f);
                            float oy = gy + (k > 0 ? ((float)(k / 3) - 0.5f) * 1.1f : 0.0f);
                            add_scn_unit(ctx, owner, (int16_t)oid, ox, oy, 0.0f);
                        }
                    }
                }
            } else {
                for(int g = 0; g < (num_grp > 24 ? 24 : num_grp); ++g) {
                    int gx = 6 + (int)rms_rand_u(mw - 12);
                    int gy = 6 + (int)rms_rand_u(mh - 12);
                    uint8_t ter = ctx->world->map.tiles[gy * mw + gx].terrain;
                    if(oid == 455 || oid == 450 || oid == 451) {
                        if(!is_water_terrain(ter)) continue;
                    } else if(is_water_terrain(ter)) {
                        continue;
                    }
                    if(near_any_player(ctx, (float)gx, (float)gy, (float)(min_d > 8 ? min_d : 8)))
                        continue;
                    for(int k = 0; k < (num_obj > 6 ? 6 : num_obj); ++k)
                        add_scn_unit(ctx, 0, (int16_t)oid, (float)gx + (float)(k % 2),
                                     (float)gy + (float)(k / 2), 0.0f);
                }
            }
        }
    }
}

static void populate_forest_trees(rms_ctx_t *ctx) {
    int mw = ctx->world->map.width, mh = ctx->world->map.height;
    int y, x;
    for(y = 2; y < mh - 2; y += 2) {
        for(x = 2; x < mw - 2; x += 2) {
            uint8_t ter = ctx->world->map.tiles[y * mw + x].terrain;
            if(ter == 10 || ter == 19 || ter == 13 || ter == 18) {
                int16_t tid = (ter == 19) ? 350 : (ter == 13 ? 351 : (ter == 18 ? 348 : 411));
                if(!near_any_player(ctx, (float)x, (float)y, 6.0f))
                    add_scn_unit(ctx, 0, tid, (float)x + 0.5f, (float)y + 0.5f, 0.0f);
            }
        }
    }
}

static void ensure_starting_core_units(rms_ctx_t *ctx) {
    int p;
    for(p = 1; p < ctx->world->player_count; ++p) {
        int has_tc = 0, vils = 0, has_king = 0;
        const ps2_scn_player_t *sp = &ctx->world->player[p];
        for(int i = 0; i < sp->unit_count; ++i) {
            if(sp->units[i].type == 109) has_tc = 1;
            else if(sp->units[i].type == 83) ++vils;
            else if(sp->units[i].type == 434) has_king = 1;
        }
        if(!has_tc) add_scn_unit(ctx, p, 109, ctx->px[p], ctx->py[p], 0.0f);
        while(vils < 3) {
            add_scn_unit(ctx, p, 83, ctx->px[p] - 2.0f + (float)vils * 1.4f,
                         ctx->py[p] + 3.2f, 0.0f);
            ++vils;
        }
        if(ctx->cfg->game_mode == PS2_RMS_MODE_REGICIDE && !has_king) {
            add_scn_unit(ctx, p, 434, ctx->px[p] + 3.2f, ctx->py[p] + 2.0f, 0.0f);
            add_scn_unit(ctx, p, 82, ctx->px[p] - 5.5f, ctx->py[p] - 4.0f, 0.0f);
        }
    }
}

typedef struct {
    const rms_arc_t *arc;
    const rms_stream_t *stream;
} rms_words_t;

static void script_word(const void *context, int index, char *out, size_t room) {
    const rms_words_t *words = context;
    rms_tok(words->arc, words->stream->toks[index], out, room);
}

static ps2_rms_gen_t *start_original_map(const rms_ctx_t *ctx, const rms_stream_t *stream) {
    const ps2_rms_config_t *cfg = ctx->cfg;
    const rms_words_t words = {&ctx->arc, stream};
    ps2_rms_gen_input_t in = {.size = ctx->world->map.width, .players = cfg->player_count,
                              .teams_together = cfg->team_together != 0,
                              .regicide = cfg->game_mode == PS2_RMS_MODE_REGICIDE,
                              .deathmatch = cfg->game_mode == PS2_RMS_MODE_DEATHMATCH,
                              .cliffs = cfg->rules >= PS2_RULES_CLIFFS,
                              .clearings = cfg->rules >= PS2_RULES_CLEARINGS,
                              .sizes = cfg->rules >= PS2_RULES_EVENTS,
                              .word = script_word, .context = &words, .words = stream->count};
    ps2_rms_gen_t *gen;
    for(int p = 1; p <= in.players; ++p)
        for(int q = 1; q <= in.players; ++q)
            if(rms_allies(cfg, p, q))
                in.allies[p] |= (uint8_t)(1u << q);
    if((gen = ps2_rms_gen_parse(&in)) != NULL &&
       ps2_rms_gen_land(gen, &ctx->world->map) < 0) {
        ps2_rms_gen_release(gen);
        gen = NULL;
    }
    return gen;
}

int ps2_rms_shared(const ps2_rms_config_t *cfg) {
    return cfg->people == (1 << 1 | 1 << 2) && cfg->player_count > 2 &&
           (cfg->player_color[0] & 7) == (cfg->player_color[1] & 7);
}

/* With the second one inside the first. */
static ps2_rms_config_t rms_joined(const ps2_rms_config_t *cfg) {
    ps2_rms_config_t s = *cfg;
    s.people = 1 << 1;
    --s.player_count;
    s.ai_civ = cfg->ai_civ_extra[0] >= 1 ? cfg->ai_civ_extra[0] : cfg->ai_civ;
    s.ai_civ_extra[0] = cfg->ai_civ_extra[1];
    s.ai_civ_extra[1] = 0;
    for(int i = 1; i < 3; ++i) {
        s.player_color[i] = cfg->player_color[i + 1];
        s.player_team[i] = cfg->player_team[i + 1];
    }
    return s;
}

ps2_campaign_session_t *ps2_rms_generate_session(const ps2_rms_config_t *cfg,
                                                 const ps2_los_tables_t *los_tables,
                                                 char *msg, size_t msg_size) {
    ps2_campaign_session_t *session;
    uint8_t *ebuf = NULL;
    size_t esz = 0;
    rms_ctx_t ctx;
    rms_stream_t stream;
    ps2_rms_gen_t *gen = NULL;
    int map_idx, size, pcount, pciv, aciv, population, p, q;
    ps2_rms_config_t joined;

    if(msg == NULL || msg_size == 0 || los_tables == NULL || cfg == NULL)
        return NULL;
    if(ps2_rms_shared(cfg)) {
        joined = rms_joined(cfg);
        cfg = &joined;
    }

    if(cfg->player_count < 2 || cfg->player_count > 4) {
        snprintf(msg, msg_size, "Numero de jugadores RMS fuera de rango (2..4): %d",
                 cfg->player_count);
        return NULL;
    }
    map_idx = (cfg->map_index >= 0 && cfg->map_index < 14) ? cfg->map_index : 0;
    size = (cfg->map_size >= 64 && cfg->map_size <= 168) ? cfg->map_size : 120;
    pcount = cfg->player_count;
    pciv = (cfg->player_civ >= 1 && cfg->player_civ < (int)GENIE_CIV_COUNT) ? cfg->player_civ : 1;
    aciv = (cfg->ai_civ >= 1 && cfg->ai_civ < (int)GENIE_CIV_COUNT) ? cfg->ai_civ : 2;

    ebuf = ps2_campaign_load_resource(5, &esz);
    if(ebuf == NULL) {
        snprintf(msg, msg_size, "Falta entrada 5 (RMS)");
        return NULL;
    }

    session = calloc(1, sizeof *session);
    if(session == NULL) {
        free(ebuf);
        snprintf(msg, msg_size, "Sin memoria RMS");
        return NULL;
    }
    session->all_techs = cfg->all_techs;
    session->rules = cfg->rules;
    session->random_map = 1;
    session->people = cfg->people;
    session->seed = cfg->seed;
    if(cfg->rules >= PS2_RULES_START) {
        /* The original's list has Black Forest (12), which the port leaves out. */
        session->map_id = map_idx + (map_idx < 3 ? 9 : 10);
        session->lock_teams = cfg->lock_teams;
        session->resources = cfg->resources;
        session->deathmatch = cfg->game_mode == PS2_RMS_MODE_DEATHMATCH;
        session->starting_age = cfg->starting_age;
        session->reveal_map = cfg->reveal_map;
    }
    session->world = calloc(1, sizeof *session->world);
    if(session->world == NULL) {
        free(ebuf);
        ps2_campaign_session_release(session);
        snprintf(msg, msg_size, "Sin memoria mundo RMS");
        return NULL;
    }

    session->world->next_object_id = 1;
    session->world->player_count = pcount + 1; /* 0 = Gaia, 1..pcount */
    session->world->map.width = size;
    session->world->map.height = size;
    session->world->map.tiles = calloc((size_t)size * (size_t)size, sizeof(ps2_scn_tile_t));
    if(session->world->map.tiles == NULL) {
        free(ebuf);
        ps2_campaign_session_release(session);
        snprintf(msg, msg_size, "Sin memoria tiles RMS");
        return NULL;
    }

    memset(&ctx, 0, sizeof ctx);
    if(parse_rms_archive(ebuf, esz, &ctx.arc) != 0) {
        free(ebuf);
        ps2_campaign_session_release(session);
        snprintf(msg, msg_size, "Indice RMS corrupto");
        return NULL;
    }
    ctx.world = session->world;
    ctx.cfg = cfg;
    ps2_func_119858(cfg->seed != 0u ? cfg->seed : 0xA0E2DC01u);

    if(size <= 76)
        rms_add_define(&ctx, "TINY_MAP");
    else if(size <= 104)
        rms_add_define(&ctx, "SMALL_MAP");
    else if(size <= 128)
        rms_add_define(&ctx, "MEDIUM_MAP");
    else
        rms_add_define(&ctx, "LARGE_MAP");
    if(cfg->game_mode == PS2_RMS_MODE_REGICIDE) rms_add_define(&ctx, "REGICIDE");
    else if(cfg->game_mode == PS2_RMS_MODE_DEATHMATCH) rms_add_define(&ctx, "DEATH_MATCH");

    for(p = 1; p < session->world->player_count; ++p) {
        ctx.px[p] = (float)size * 0.5f;
        ctx.py[p] = (float)size * 0.5f;
    }

    memset(&stream, 0, sizeof stream);
    if(append_script_tokens(&ctx.arc, g_rms_maps[map_idx].archive_name, &stream, 0) != 0) {
        free(stream.toks);
        free(ebuf);
        ps2_campaign_session_release(session);
        snprintf(msg, msg_size, "Script RMS no encontrado");
        return NULL;
    }
    if(cfg->rules >= PS2_RULES_BEACHES)
        gen = start_original_map(&ctx, &stream);
    else
        execute_rms_tokens(&ctx, &stream);
    free(stream.toks);
    free(ebuf);

    if(cfg->rules >= PS2_RULES_BEACHES) {
        if(gen == NULL) {
            ps2_campaign_session_release(session);
            snprintf(msg, msg_size, "Error al generar el mapa RMS");
            return NULL;
        }
    } else {
        smooth_elevation(&session->world->map);
        populate_forest_trees(&ctx);
        ensure_starting_core_units(&ctx);
        ps2_scn_map_rebuild_geometry(&session->world->map);
    }

    /* 310960 enables the 3319E0 conquest check in all four victory modes. */
    session->world->scenario.f0008 = 1;
    session->victory = cfg->victory;
    session->victory_amount = cfg->victory == 7 ? cfg->victory_time : cfg->victory_score;
    session->regicide = cfg->game_mode == PS2_RMS_MODE_REGICIDE;
    if(session->regicide && cfg->rules >= PS2_RULES_REGICIDE)
        session->victory = session->victory_amount = 1; /* 2FEC20 */
    session->difficulty = cfg->difficulty < 0 ? 0 : cfg->difficulty > 4 ? 4 : cfg->difficulty;

    population = cfg->rules >= PS2_RULES_START && cfg->population > 0 ? cfg->population : 75;
    /* Configure scenario player slots & resources (0=Gaia, 1=Human, 2..=AI). */
    for(p = 0; p < session->world->player_count; ++p) {
        ps2_scn_player_t *sp = &session->world->player[p];
        sp->present = 1;
        sp->view_x = (p > 0) ? ctx.px[p] : (float)size * 0.5f;
        sp->view_y = (p > 0) ? ctx.py[p] : (float)size * 0.5f;
        for(q = 0; q < PS2_SCN_MAX_PLAYERS; ++q)
            sp->relation[q] = (p == q || p == 0 || q == 0 || rms_allies(cfg, p, q)) ? 0 : 3;
        if(p > 0) {
            int civ = p == 1 ? pciv : aciv;
            if(p >= 3 && p <= 4 && cfg->ai_civ_extra[p - 3] >= 1 &&
               cfg->ai_civ_extra[p - 3] < (int)GENIE_CIV_COUNT)
                civ = cfg->ai_civ_extra[p - 3];
            session->world->scenario.f19B0[p - 1] = 1;
            session->world->scenario.f1970[p - 1] = civ;
            session->world->scenario.f1B74[p - 1] = population;
            if(cfg->rules >= PS2_RULES_START) {
                for(q = 1; q < session->world->player_count; ++q)
                    if(rms_allies(cfg, p, q))
                        sp->fC58 = 1;
                session->team[p] = (uint8_t)(rms_team(cfg, p) + 1);
                session->color[p] = rms_color(cfg, p);
            }
            if(cfg->game_mode == PS2_RMS_MODE_DEATHMATCH) {
                session->world->scenario.resources[p - 1][0] = 20000;
                session->world->scenario.resources[p - 1][1] = 20000;
                session->world->scenario.resources[p - 1][2] = 10000;
                session->world->scenario.resources[p - 1][3] = 5000;
            } else if(cfg->game_mode == PS2_RMS_MODE_REGICIDE) {
                session->world->scenario.resources[p - 1][0] = 500;
                session->world->scenario.resources[p - 1][1] = 500;
                session->world->scenario.resources[p - 1][2] = 0;
                session->world->scenario.resources[p - 1][3] = 150;
            } else {
                session->world->scenario.resources[p - 1][0] = 200;
                session->world->scenario.resources[p - 1][1] = 200;
                session->world->scenario.resources[p - 1][2] = 100;
                session->world->scenario.resources[p - 1][3] = 200;
            }
        }
    }

    for(p = 0; p < session->world->player_count; ++p) {
        int civ = (p == 0) ? 0 : session->world->scenario.f1970[p - 1];
        if(session->civilizations[civ] == NULL) {
            session->civilizations[civ] = ps2_object_civ_load_archive(civ);
            if(session->civilizations[civ] == NULL) {
                ps2_rms_gen_release(gen);
                ps2_campaign_session_release(session);
                snprintf(msg, msg_size, "Error civ %d", civ);
                return NULL;
            }
            ++session->civilization_count;
        }
        session->player_civ[p] = session->civilizations[civ];
        session->player_unit_definitions[p] = session->player_civ[p]->unit_definitions;
        if(p > 0) {
            ps2_scn_player_t *sp = &session->world->player[p];
            sp->attr[0] = (float)session->world->scenario.resources[p - 1][0];
            sp->attr[1] = (float)session->world->scenario.resources[p - 1][1];
            sp->attr[2] = (float)session->world->scenario.resources[p - 1][2];
            sp->attr[3] = (float)session->world->scenario.resources[p - 1][3];
            sp->attr[32] = (float)population;
            sp->attr_mask = UINT64_C(0x0F) | (UINT64_C(1) << 32);
        }
    }

    session->terrain_tables = ps2_object_terrain_tables_load_archive();
    if(session->terrain_tables == NULL) {
        ps2_rms_gen_release(gen);
        ps2_campaign_session_release(session);
        snprintf(msg, msg_size, "Error terreno RMS");
        return NULL;
    }
    if(gen != NULL) {
        const int placed = ps2_rms_gen_objects(gen, session);
        ps2_rms_gen_release(gen);
        if(placed < 0) {
            ps2_campaign_session_release(session);
            snprintf(msg, msg_size, "Error al colocar los objetos RMS");
            return NULL;
        }
    }
    for(p = 0; p < session->world->player_count; ++p)
        session->unit_count += (unsigned)session->world->player[p].unit_count;

    session->graphics = ps2_graphic_table_load_archive();
    if(session->graphics == NULL) {
        ps2_campaign_session_release(session);
        snprintf(msg, msg_size, "Error graficos RMS");
        return NULL;
    }
    const ps2_graphic_t *const *graphics = ps2_graphic_table_references(session->graphics);
    session->commands = ps2_object_task_bank_load_archive(graphics, GENIE_MAX_GRAPHICS, NULL, 0);
    if(session->commands == NULL) {
        ps2_campaign_session_release(session);
        snprintf(msg, msg_size, "Error comandos RMS");
        return NULL;
    }
    for(unsigned civ = 0; civ < GENIE_CIV_COUNT; ++civ) {
        if(session->civilizations[civ] == NULL) continue;
        ps2_object_master_table_t *table = &session->civilizations[civ]->masters;
        for(unsigned slot = 0; slot < PS2_OBJECT_MASTER_LIMIT; ++slot) {
            if(table->master[slot] == NULL) continue;
            ps2_object_master_t *master = &table->entries[slot];
            if(ps2_object_master_bind_references(master, graphics, GENIE_MAX_GRAPHICS, NULL, 0) != 1 ||
               (master->type >= GENIE_UNIT_BIRD &&
                ps2_object_master_bind_tasks(master, session->commands) != 1)) {
                ps2_campaign_session_release(session);
                snprintf(msg, msg_size, "Error enlace RMS");
                return NULL;
            }
        }
    }
    session->los_tables = los_tables;
    session->campaign_resource = 0; /* Triggers the E[4] RandomGame script in ps2_ai */
    session->scenario_index = map_idx;
    snprintf(session->version, sizeof session->version, "1.19");
    snprintf(msg, msg_size, "RMS %s %dx%d %s vs %s (%uu)",
             g_rms_maps[map_idx].display_name, size, size,
             ps2_rms_civ_name(pciv), ps2_rms_civ_name(aciv), session->unit_count);
    return session;
}
