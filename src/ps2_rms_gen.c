#ifdef __clang__
#pragma STDC FP_CONTRACT OFF
#endif
#include "ps2_rms_gen.h"
#include "ps2_ai_walls.h"
#include "ps2_math.h"
#include "ps2_object.h"
#include "ps2_random.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    MAX_LANDS = 40, MAX_TERRAINS = 64, MAX_HILLS = 64, MAX_OBJECTS = 128, MAX_ROADS = 16,
    MAX_SYMBOLS = 128, MAX_NESTING = 32, ROAD_TERRAINS = 40, ROAD_POINTS = 40,
    MAX_CLUMPS = 999, MAIN_LIST = MAX_CLUMPS, LIST_COUNT = MAX_CLUMPS + 1,
    WORD_ROOM = 64, WALL_ROOM = 400
};

enum { WATER = 1, BEACH = 2, SHALLOW = 4, DIRT = 6, DEEP_WATER = 0x16, MED_WATER = 0x17 };
/* 22C6C0 and 227ED0: what a cell of the grid says besides a zone. */
enum { CELL_FREE = 0xFE, CELL_OFF = 0xFF };

typedef struct {
    int tiles, terrain, x, y, base, avoid, clumping;
    int left, top, right, bottom, apart;
    int id, player; /* of its place for objects */
    uint8_t zone;
    int8_t fuzziness;
} land_t;

typedef struct {
    int tiles, clumps, spacing, clumping, low, high;
    uint8_t terrain, base, avoid_players, flat, scaling;
} terrain_t;

typedef struct {
    int tiles, clumps, height, spacing, from, scaling;
    int8_t base;
} hill_t;

typedef struct {
    int id, terrain, per_group, variance, groups, radius, owner, land;
    int near, far, apart, apart_once, zone_margin;
    uint8_t grouping, scaling; /* 1 loose, 2 tight; 1 by map size, 2 by players */
} object_t;

typedef struct {
    int kind, points;
    int16_t point[ROAD_POINTS][2];
    int size[ROAD_TERRAINS], variance[ROAD_TERRAINS], change[ROAD_TERRAINS];
    float cost[ROAD_TERRAINS];
} road_t;

typedef struct {
    char name[36];
    int32_t value;
    uint8_t constant;
} symbol_t;

/* A piece of a cliff, on a block of 3x3 tiles. */
typedef struct {
    float x, y;
    int16_t id, x3, y3; /* id -1 once another piece took its place */
    uint8_t frame;
} cliff_t;

/* What 2DA2D0 keeps between two calls. */
typedef struct {
    int last_x, last_y, x, y, from;
} cliff_line_t;

typedef struct {
    float total;
    uint16_t next, prev;
} node_t;

typedef struct {
    float x, y;
    int16_t id; /* -1 once something took its place (30FF80) */
    uint8_t player, frame; /* frame: only the cliffs choose theirs */
    uint16_t next; /* on the same tile */
} placed_t;

enum { NONE = 0xFFFF };

struct ps2_rms_gen {
    ps2_rms_gen_input_t in;
    land_t land[MAX_LANDS];
    terrain_t terrain[MAX_TERRAINS];
    hill_t hill[MAX_HILLS];
    object_t object[MAX_OBJECTS];
    int lands, terrains, hills, objects, roads, base_terrain, failed;
    road_t *road;
    /* 228AD0: the cliffs the script asks for, and the pieces they are made of. */
    int has_cliffs, least_cliffs, most_cliffs, least_length, most_length, curl;
    int from_water, apart_cliffs;
    cliff_t *cliff;
    int cliffs, cliff_room;
    cliff_line_t line;
    /* Work space of one stage. */
    ps2_scn_map_t *map;
    int width, height, count;
    uint8_t *grid;
    node_t *node; /* a tile each, then the heads of the lists */
    float *cost;
    /* Objects. */
    const ps2_campaign_session_t *session;
    placed_t *placed;
    int placed_count, placed_room;
    uint16_t *first;
    float widest;
    uint8_t *zone;
    uint32_t zone_open; /* terrains that were open in `zone` */
    int zone_ready;
    uint8_t *open; /* for the walls */
    ps2_ai_wall_segment_t *wall[PS2_SCN_MAX_PLAYERS];
    int walls[PS2_SCN_MAX_PLAYERS], walls_ready;
};

static int gen_error(const char *what) {
    fprintf(stderr, "ps2 rms gen: %s\n", what);
    return -1;
}

/* A random number from 0 to n, n only when the draw is the highest. */
static int draw(int n) {
    return n * ps2_func_1AAB30() / 0x7FFF;
}

/* ---- 2324A0: the script. ---- */

typedef enum {
    K_UNKNOWN, K_DEFINE, K_UNDEFINE, K_CONST, K_IF, K_ELSEIF, K_ELSE, K_ENDIF, K_START_RANDOM,
    K_CHANCE, K_END_RANDOM, K_COMMENT, K_COMMENT_END, K_OPEN, K_CLOSE,
    K_PLAYERS, K_LANDS, K_HILLS, K_CLIFFS, K_TERRAINS, K_ROADS, K_OBJECTS, /* sections */
    K_IGNORED, K_BASE_TERRAIN, K_PLAYER_LANDS, K_LAND, K_TERRAIN_TYPE, K_LAND_PERCENT,
    K_TILES, K_BASE_SIZE, K_LEFT, K_RIGHT, K_TOP, K_BOTTOM, K_FUZZINESS, K_ZONE, K_ZONE_BY_TEAM,
    K_ZONE_RANDOM, K_AVOID, K_CLUMPING, K_LAND_ID, K_LAND_POSITION, K_ASSIGN, K_LAND_APART,
    K_ELEVATION, K_CLUMPS, K_SPACING, K_SCALE_GROUPS, K_SCALE_SIZE, K_TERRAIN, K_TERRAIN_SPACING,
    K_AVOID_PLAYERS, K_HEIGHTS, K_FLAT, K_ROAD_PLAYERS, K_ROAD_TEAMS, K_ROAD_ALL, K_ROAD_SAME,
    K_DEFAULT_CHANGE, K_CHANGE, K_COST, K_SIZE, K_OBJECT, K_OBJECT_COUNT, K_VARIANCE, K_GROUPS,
    K_RADIUS, K_LOOSE, K_TIGHT, K_ON_TERRAIN, K_GAIA, K_EVERY_PLAYER, K_ON_LAND, K_NEAR, K_FAR,
    K_APART, K_APART_ONCE, K_ZONE_MARGIN, K_PER_SIZE, K_PER_PLAYERS, K_LEAST_CLIFFS,
    K_MOST_CLIFFS, K_LEAST_LENGTH, K_MOST_LENGTH, K_CURL, K_APART_CLIFFS, K_FROM_WATER
} word_key_t;

typedef struct {
    const char *name;
    uint8_t key;
    const char *args; /* s any word, n number, c a constant that must exist */
} keyword_t;

static const keyword_t keywords[] = {
    {"#define", K_DEFINE, "s"}, {"#undefine", K_UNDEFINE, "s"}, {"#const", K_CONST, "sn"},
    {"if", K_IF, "s"}, {"elseif", K_ELSEIF, "s"}, {"else", K_ELSE, ""}, {"endif", K_ENDIF, ""},
    {"start_random", K_START_RANDOM, ""}, {"percent_chance", K_CHANCE, "n"},
    {"end_random", K_END_RANDOM, ""}, {"/*", K_COMMENT, ""}, {"*/", K_COMMENT_END, ""},
    {"{", K_OPEN, ""}, {"}", K_CLOSE, ""},
    {"<PLAYER_SETUP>", K_PLAYERS, ""}, {"<LAND_GENERATION>", K_LANDS, ""},
    {"<ELEVATION_GENERATION>", K_HILLS, ""}, {"<CLIFF_GENERATION>", K_CLIFFS, ""},
    {"<TERRAIN_GENERATION>", K_TERRAINS, ""}, {"<CONNECTION_GENERATION>", K_ROADS, ""},
    {"<OBJECTS_GENERATION>", K_OBJECTS, ""},
    {"random_placement", K_IGNORED, ""}, {"min_number_of_cliffs", K_LEAST_CLIFFS, "n"},
    {"max_number_of_cliffs", K_MOST_CLIFFS, "n"}, {"min_length_of_cliff", K_LEAST_LENGTH, "n"},
    {"max_length_of_cliff", K_MOST_LENGTH, "n"}, {"cliff_curliness", K_CURL, "n"},
    {"min_distance_cliffs", K_APART_CLIFFS, "n"}, {"min_terrain_distance", K_FROM_WATER, "n"},
    {"base_terrain", K_BASE_TERRAIN, "c"}, {"create_player_lands", K_PLAYER_LANDS, ""},
    {"create_land", K_LAND, ""}, {"terrain_type", K_TERRAIN_TYPE, "c"},
    {"land_percent", K_LAND_PERCENT, "n"}, {"number_of_tiles", K_TILES, "n"},
    {"base_size", K_BASE_SIZE, "n"}, {"left_border", K_LEFT, "n"}, {"right_border", K_RIGHT, "n"},
    {"top_border", K_TOP, "n"}, {"bottom_border", K_BOTTOM, "n"},
    {"border_fuzziness", K_FUZZINESS, "n"}, {"zone", K_ZONE, "n"},
    {"set_zone_by_team", K_ZONE_BY_TEAM, ""}, {"set_zone_randomly", K_ZONE_RANDOM, ""},
    {"other_zone_avoidance_distance", K_AVOID, "n"}, {"clumping_factor", K_CLUMPING, "n"},
    {"land_id", K_LAND_ID, "n"}, {"land_position", K_LAND_POSITION, "nn"},
    {"assign_to_player", K_ASSIGN, "n"}, {"min_placement_distance", K_LAND_APART, "n"},
    {"create_elevation", K_ELEVATION, "n"}, {"number_of_clumps", K_CLUMPS, "n"},
    {"spacing", K_SPACING, "n"}, {"set_scale_by_groups", K_SCALE_GROUPS, ""},
    {"set_scale_by_size", K_SCALE_SIZE, ""}, {"create_terrain", K_TERRAIN, "c"},
    {"spacing_to_other_terrain_types", K_TERRAIN_SPACING, "n"},
    {"set_avoid_player_start_areas", K_AVOID_PLAYERS, ""}, {"height_limits", K_HEIGHTS, "nn"},
    {"set_flat_terrain_only", K_FLAT, ""},
    {"create_connect_all_players_land", K_ROAD_PLAYERS, ""},
    {"create_connect_teams_lands", K_ROAD_TEAMS, ""},
    {"create_connect_all_lands", K_ROAD_ALL, ""},
    {"create_connect_same_land_zones", K_ROAD_SAME, ""},
    {"default_terrain_replacement", K_DEFAULT_CHANGE, "c"}, {"replace_terrain", K_CHANGE, "cc"},
    {"terrain_cost", K_COST, "cn"}, {"terrain_size", K_SIZE, "cnn"},
    {"create_object", K_OBJECT, "c"}, {"number_of_objects", K_OBJECT_COUNT, "n"},
    {"group_variance", K_VARIANCE, "n"}, {"number_of_groups", K_GROUPS, "n"},
    {"group_placement_radius", K_RADIUS, "n"}, {"set_loose_grouping", K_LOOSE, ""},
    {"set_tight_grouping", K_TIGHT, ""}, {"terrain_to_place_on", K_ON_TERRAIN, "c"},
    {"set_gaia_object_only", K_GAIA, ""}, {"set_place_for_every_player", K_EVERY_PLAYER, ""},
    {"place_on_specific_land_id", K_ON_LAND, "n"}, {"min_distance_to_players", K_NEAR, "n"},
    {"max_distance_to_players", K_FAR, "n"}, {"min_distance_group_placement", K_APART, "n"},
    {"temp_min_distance_group_placement", K_APART_ONCE, "n"},
    {"max_distance_to_other_zones", K_ZONE_MARGIN, "n"},
    {"set_scaling_to_map_size", K_PER_SIZE, ""},
    {"set_scaling_to_player_number", K_PER_PLAYERS, ""}
};

typedef struct {
    ps2_rms_gen_t *g;
    symbol_t *symbol;
    int symbols, pos;
    int section, braces;
    int first, last;  /* lands or hills of the last command, -1 none */
    int single;       /* 2F129: one land, not one for each player */
    int terrain, road, object;
    char text[WORD_ROOM]; /* the argument s */
    int32_t arg[3];
} parser_t;

static const keyword_t *find_keyword(const char *name) {
    for(size_t i = 0; i < sizeof keywords / sizeof *keywords; ++i)
        if(strcmp(keywords[i].name, name) == 0)
            return &keywords[i];
    return NULL;
}

static symbol_t *find_symbol(const parser_t *p, const char *name) {
    for(int i = 0; i < p->symbols; ++i)
        if(strcmp(p->symbol[i].name, name) == 0)
            return &p->symbol[i];
    return NULL;
}

/* 231EF0: the first meaning of a name stays. */
static void add_symbol(parser_t *p, const char *name, int constant, int32_t value) {
    symbol_t *s;
    if(find_symbol(p, name) != NULL)
        return;
    if(p->symbols >= MAX_SYMBOLS) {
        (void)gen_error("too many names in the script");
        p->g->failed = 1;
        return;
    }
    s = &p->symbol[p->symbols++];
    snprintf(s->name, sizeof s->name, "%.35s", name);
    s->constant = constant != 0;
    s->value = value;
}

/* 2324A0: 0 when an argument is missing, and then the command does nothing. */
static int read_args(parser_t *p, const char *args) {
    char word[WORD_ROOM];
    int count = 0;
    for(; *args != '\0'; ++args) {
        if(p->pos >= p->g->in.words)
            return 0;
        p->g->in.word(p->g->in.context, p->pos++, word, sizeof word);
        if(*args == 's') {
            memcpy(p->text, word, sizeof p->text);
            continue;
        }
        if(find_keyword(word) != NULL) {
            --p->pos;
            return 0;
        }
        if(*args == 'n')
            p->arg[count++] = (int32_t)strtol(word, NULL, 10);
        else {
            const symbol_t *s = find_symbol(p, word);
            if(s == NULL || !s->constant)
                return 0;
            p->arg[count++] = s->value;
        }
    }
    return 1;
}

static int allied(const ps2_rms_gen_t *g, int p, int q) {
    return p == q || (g->in.allies[p] >> q & 1) != 0;
}

static int full(ps2_rms_gen_t *g, int used, int room) {
    if(used < room)
        return 0;
    g->failed = 1;
    (void)gen_error("the script asks for too many things");
    return 1;
}

/* 233B20 */
static void default_land(ps2_rms_gen_t *g, int i, int player) {
    g->land[i] = (land_t){.tiles = g->in.size * g->in.size, .x = -1, .y = -1, .base = 3,
                          .clumping = 8, .right = g->in.size, .bottom = g->in.size, .apart = -1,
                          .id = player > 0, .player = player, .zone = (uint8_t)player,
                          .fuzziness = 20};
}

/* 233070 */
static void land_command(parser_t *p, int key) {
    ps2_rms_gen_t *g = p->g;
    const int size = g->in.size, n = p->arg[0];
    if(!p->braces) {
        const int count = key == K_PLAYER_LANDS ? g->in.players : 1;
        if(key == K_BASE_TERRAIN)
            g->base_terrain = n;
        if((key != K_PLAYER_LANDS && key != K_LAND) || full(g, g->lands + count - 1, MAX_LANDS))
            return;
        p->first = g->lands;
        p->last = p->first + count - 1;
        for(int i = 0; i < count; ++i)
            default_land(g, p->first + i, key == K_LAND ? 0 : i + 1);
        g->lands += count;
        p->single = key == K_LAND;
        return;
    }
    if(p->first < 0 || p->last < 0)
        return;
    if(key == K_ASSIGN && p->single) {
        if(n <= g->in.players) {
            g->land[p->first].player = n;
            if(g->land[p->first].id == 0)
                g->land[p->first].id = 1;
        } else {
            --g->lands;
            p->single = 0;
        }
        return;
    }
    if(key == K_LAND_POSITION && p->single) {
        g->land[p->first].x = n * size / 100;
        g->land[p->first].y = p->arg[1] * size / 100;
        return;
    }
    for(int i = p->first; i <= p->last; ++i) {
        land_t *land = &g->land[i];
        const int player = i - p->first + 1;
        switch(key) {
        case K_LAND_APART: land->apart = n; break;
        case K_CLUMPING: land->clumping = n; break;
        case K_BASE_SIZE: land->base = n; break;
        case K_LAND_ID: land->id = n + 10; break;
        case K_AVOID: land->avoid = n; break;
        case K_ZONE_RANDOM: land->zone = (uint8_t)(draw(g->in.players) + 2); break;
        case K_ZONE_BY_TEAM: {
            int q = 1;
            while(q < player && !allied(g, q, player))
                ++q;
            land->zone = (uint8_t)(q + 1);
            break;
        }
        case K_ZONE: land->zone = (uint8_t)(n + 10); break;
        case K_FUZZINESS: land->fuzziness = (int8_t)n; break;
        case K_BOTTOM: land->bottom = size - size * n / 100; break;
        case K_TOP: land->top = size * n / 100; break;
        case K_RIGHT: land->right = size - size * n / 100; break;
        case K_LEFT: land->left = size * n / 100; break;
        case K_TERRAIN_TYPE: land->terrain = n; break;
        case K_TILES: land->tiles = n; break;
        case K_LAND_PERCENT: land->tiles = n * size * size / ((p->last - p->first + 1) * 100); break;
        default: return;
        }
    }
}

/* 234EE0 */
static void hill_command(parser_t *p, int key) {
    ps2_rms_gen_t *g = p->g;
    const int n = p->arg[0];
    if(!p->braces) {
        if(key != K_ELEVATION || full(g, g->hills + n - 1, MAX_HILLS))
            return;
        p->first = g->hills;
        for(int i = 0; i < n; ++i)
            g->hill[g->hills++] = (hill_t){.tiles = g->in.size, .clumps = 1, .from = i,
                                           .height = i + 1 < 7 ? i + 1 : 7,
                                           .spacing = i == 0 ? 2 : 1};
        p->last = g->hills;
        return;
    }
    if(p->first < 0 || p->last < 0)
        return;
    for(int i = p->first; i < p->last; ++i) {
        hill_t *hill = &g->hill[i];
        switch(key) {
        case K_SCALE_SIZE: hill->scaling = 2; break;
        case K_SCALE_GROUPS: hill->scaling = 1; break;
        case K_TILES: hill->tiles = n; break;
        case K_CLUMPS: hill->clumps = n; break;
        case K_BASE_TERRAIN: hill->base = (int8_t)n; break;
        case K_SPACING:
            if(n > 0 && i > p->first)
                hill->spacing = n;
            break;
        default: return;
        }
    }
}

/* 239230 and 233C50 */
static void terrain_command(parser_t *p, int key) {
    ps2_rms_gen_t *g = p->g;
    const int n = p->arg[0];
    terrain_t *t;
    if(!p->braces) {
        if(key != K_TERRAIN || full(g, g->terrains, MAX_TERRAINS))
            return;
        p->terrain = g->terrains++;
        g->terrain[p->terrain] = (terrain_t){.tiles = g->in.size, .clumps = 1, .clumping = 20,
                                             .high = 0xFF, .terrain = (uint8_t)n,
                                             .flat = n == WATER};
        return;
    }
    if(p->terrain < 0)
        return;
    t = &g->terrain[p->terrain];
    switch(key) {
    case K_FLAT: t->flat = 1; break;
    case K_HEIGHTS: t->low = n; t->high = p->arg[1]; break;
    case K_SCALE_SIZE: t->scaling = 1; break;
    case K_SCALE_GROUPS: t->scaling = 2; break;
    case K_AVOID_PLAYERS: t->avoid_players = 1; break;
    case K_CLUMPING: t->clumping = n; break;
    case K_TERRAIN_SPACING: t->spacing = n; break;
    case K_CLUMPS: t->clumps = n; break;
    case K_TILES: t->tiles = n; break;
    case K_LAND_PERCENT: t->tiles = -n; break;
    case K_BASE_TERRAIN: t->base = (uint8_t)n; break;
    default: break;
    }
}

/* 234C00 */
static void road_command(parser_t *p, int key) {
    ps2_rms_gen_t *g = p->g;
    const int t = p->arg[0];
    road_t *road;
    if(!p->braces) {
        if((key != K_ROAD_PLAYERS && key != K_ROAD_TEAMS && key != K_ROAD_ALL &&
            key != K_ROAD_SAME) || full(g, g->roads, MAX_ROADS))
            return;
        if((road = realloc(g->road, (size_t)(g->roads + 1) * sizeof *road)) == NULL) {
            (void)gen_error("no memory for the connections");
            g->failed = 1;
            return;
        }
        g->road = road;
        p->road = g->roads++;
        road = &road[p->road];
        *road = (road_t){.kind = key};
        for(int i = 0; i < ROAD_TERRAINS; ++i) {
            road->cost[i] = 1.0f;
            road->size[i] = 1;
            road->change[i] = -1;
        }
        return;
    }
    if(p->road < 0)
        return;
    road = &g->road[p->road];
    if(key == K_DEFAULT_CHANGE)
        for(int i = 0; i < ROAD_TERRAINS; ++i)
            road->change[i] = t;
    if(t < 0 || t >= ROAD_TERRAINS)
        return;
    switch(key) {
    case K_SIZE: road->size[t] = p->arg[1]; road->variance[t] = p->arg[2]; break;
    case K_COST: road->cost[t] = (float)p->arg[1]; break;
    case K_CHANGE: road->change[t] = p->arg[1]; break;
    default: break;
    }
}

/* 234290 */
static void object_command(parser_t *p, int key) {
    ps2_rms_gen_t *g = p->g;
    const int n = p->arg[0];
    object_t *o;
    if(!p->braces) {
        if(key != K_OBJECT || full(g, g->objects, MAX_OBJECTS))
            return;
        p->object = g->objects++;
        g->object[p->object] = (object_t){.id = n, .terrain = -1, .per_group = 1, .groups = 1,
                                          .radius = 3, .owner = -1, .land = -1, .near = -1,
                                          .far = -1};
        return;
    }
    /* The original asks for a terrain command before, not for an object. */
    if(p->terrain < 0 || p->object < 0)
        return;
    o = &g->object[p->object];
    switch(key) {
    case K_ZONE_MARGIN: o->zone_margin = n; break;
    case K_FAR:
    case K_NEAR:
        if(o->land == -1)
            o->land = -2;
        *(key == K_FAR ? &o->far : &o->near) = n;
        break;
    case K_APART_ONCE: o->apart_once = n; break;
    case K_APART: o->apart = n; break;
    case K_ON_LAND: o->land = n + 10; break;
    case K_EVERY_PLAYER: o->land = 1; break;
    case K_GAIA: o->owner = 0; break;
    case K_ON_TERRAIN: o->terrain = n; break;
    case K_TIGHT:
    case K_LOOSE:
        if(o->grouping == 0) {
            o->per_group = o->groups;
            o->groups = 1;
        }
        o->grouping = key == K_TIGHT ? 2 : 1;
        break;
    case K_RADIUS: o->radius = n; break;
    case K_VARIANCE: o->variance = n; break;
    case K_OBJECT_COUNT: *(o->grouping == 0 ? &o->groups : &o->per_group) = n; break;
    case K_GROUPS:
        if(o->grouping == 0) {
            o->per_group = o->groups;
            o->grouping = 1;
        }
        o->groups = n;
        break;
    case K_PER_PLAYERS: o->scaling = 2; break;
    case K_PER_SIZE: o->scaling = 1; break;
    default: break;
    }
}

static void cliff_command(ps2_rms_gen_t *g, int key, int n) {
    switch(key) {
    case K_LEAST_CLIFFS: g->least_cliffs = n; break;
    case K_MOST_CLIFFS: g->most_cliffs = n; break;
    case K_LEAST_LENGTH: g->least_length = n; break;
    case K_MOST_LENGTH: g->most_length = n; break;
    case K_CURL: g->curl = n; break;
    case K_APART_CLIFFS: g->apart_cliffs = n; break;
    case K_FROM_WATER: g->from_water = n; break;
    default: break;
    }
}

static void run_command(parser_t *p, int key) {
    if(key >= K_PLAYERS && key <= K_OBJECTS) {
        p->section = key;
        p->first = p->last = -1;
        if(key == K_TERRAINS)
            p->terrain = -1;
        else if(key == K_ROADS)
            p->road = -1;
        else if(key == K_OBJECTS)
            p->object = -1;
        else if(key == K_CLIFFS && !p->g->has_cliffs) {
            p->g->has_cliffs = 1;
            p->g->least_cliffs = 3;
            p->g->most_cliffs = 9;
            p->g->least_length = 5;
            p->g->most_length = 9;
            p->g->curl = 36;
            p->g->from_water = p->g->apart_cliffs = 2;
        }
    } else if(key == K_OPEN || key == K_CLOSE)
        p->braces = key == K_OPEN;
    else if(p->section == K_LANDS)
        land_command(p, key);
    else if(p->section == K_HILLS)
        hill_command(p, key);
    else if(p->section == K_CLIFFS)
        cliff_command(p->g, key, p->arg[0]);
    else if(p->section == K_TERRAINS)
        terrain_command(p, key);
    else if(p->section == K_ROADS)
        road_command(p, key);
    else if(p->section == K_OBJECTS)
        object_command(p, key);
}

static int run_script(parser_t *p) {
    enum { WAITING = 1, ACTIVE, DONE };
    uint8_t branch[MAX_NESTING] = {ACTIVE}, chance[MAX_NESTING] = {ACTIVE};
    int left[MAX_NESTING] = {0};
    int branches = 0, chances = 0, comment = 0;
    char word[WORD_ROOM];
    while(p->pos < p->g->in.words && !p->g->failed) {
        const keyword_t *k;
        int key;
        p->g->in.word(p->g->in.context, p->pos++, word, sizeof word);
        if((k = find_keyword(word)) == NULL)
            continue;
        key = k->key;
        if(key == K_COMMENT || key == K_COMMENT_END) {
            comment += key == K_COMMENT ? 1 : comment > 0 ? -1 : 0;
            continue;
        }
        if(comment > 0 || !read_args(p, k->args))
            continue;
        if(key >= K_IF && key <= K_ENDIF) {
            uint8_t *now = &branch[branches];
            if(chance[chances] != ACTIVE)
                continue;
            if(key == K_IF) {
                if(branches + 1 >= MAX_NESTING)
                    return gen_error("too many conditions, one inside another");
                branch[++branches] = *now != ACTIVE ? DONE :
                                     find_symbol(p, p->text) != NULL ? ACTIVE : WAITING;
            } else if(branches > 0) {
                if(key == K_ENDIF)
                    --branches;
                else if(*now != WAITING)
                    *now = DONE;
                else if(key == K_ELSE || find_symbol(p, p->text) != NULL)
                    *now = ACTIVE;
            }
            continue;
        }
        if(branch[branches] != ACTIVE)
            continue;
        if(key == K_START_RANDOM) {
            if(chances + 1 >= MAX_NESTING)
                return gen_error("too many random blocks, one inside another");
            left[++chances] = draw(100);
            chance[chances] = WAITING;
        } else if(key == K_CHANCE) {
            if(chances == 0)
                continue;
            if(chance[chances] != WAITING)
                chance[chances] = DONE;
            else if(p->arg[0] < left[chances])
                left[chances] -= p->arg[0];
            else
                chance[chances] = ACTIVE;
        } else if(key == K_END_RANDOM)
            chances -= chances > 0;
        else if(chance[chances] != ACTIVE)
            continue;
        else if(key == K_DEFINE)
            add_symbol(p, p->text, 0, 0);
        else if(key == K_CONST)
            add_symbol(p, p->text, 1, p->arg[0]);
        else if(key == K_UNDEFINE) {
            symbol_t *s = find_symbol(p, p->text);
            if(s != NULL)
                *s = p->symbol[--p->symbols];
        } else
            run_command(p, key);
    }
    return p->g->failed ? -1 : 1;
}

ps2_rms_gen_t *ps2_rms_gen_parse(const ps2_rms_gen_input_t *input) {
    ps2_rms_gen_t *g = calloc(1, sizeof *g);
    parser_t p = {.g = g, .first = -1, .last = -1, .terrain = -1, .road = -1, .object = -1};
    int ok = 0;
    p.symbol = calloc(MAX_SYMBOLS, sizeof *p.symbol);
    if(g == NULL || p.symbol == NULL)
        (void)gen_error("no memory for the script");
    else {
        g->in = *input;
        g->width = g->height = input->size;
        g->count = input->size * input->size;
        /* 238670 and 2FEAB0. The maps of before 1.0 had other names. */
        add_symbol(&p, input->sizes ? (input->size < 144 ? "TINY_MAP" :
                                       input->size < 168 ? "SMALL_MAP" : "MEDIUM_MAP") :
                       input->size <= 76 ? "TINY_MAP" : input->size <= 104 ? "SMALL_MAP" :
                       input->size <= 128 ? "MEDIUM_MAP" : "LARGE_MAP", 0, 0);
        if(input->regicide || input->deathmatch)
            add_symbol(&p, input->regicide ? "REGICIDE" : "DEATH_MATCH", 0, 0);
        ok = run_script(&p) > 0;
    }
    free(p.symbol);
    if(!ok) {
        ps2_rms_gen_release(g);
        return NULL;
    }
    g->in.word = NULL;
    g->in.context = NULL;
    return g;
}

/* ---- Tiles and their lists. ---- */

typedef struct {
    int x0, y0, x1, y1;
} box_t;

static box_t around(const ps2_rms_gen_t *g, int x, int y, int radius) {
    box_t b = {x - radius, y - radius, x + radius, y + radius};
    if(b.x0 < 0) b.x0 = 0;
    if(b.y0 < 0) b.y0 = 0;
    if(b.x1 >= g->width) b.x1 = g->width - 1;
    if(b.y1 >= g->height) b.y1 = g->height - 1;
    return b;
}

static uint8_t *terrain_at(const ps2_rms_gen_t *g, int x, int y) {
    return &g->map->tiles[y * g->width + x].terrain;
}

static uint8_t *height_at(const ps2_rms_gen_t *g, int x, int y) {
    return &g->map->tiles[y * g->width + x].elevation;
}

static int start_work(ps2_rms_gen_t *g) {
    g->grid = malloc((size_t)g->count);
    g->node = malloc(((size_t)g->count + LIST_COUNT) * sizeof *g->node);
    if(g->grid == NULL || g->node == NULL)
        return gen_error("no memory to draw the map");
    for(int i = 0; i < g->count + LIST_COUNT; ++i)
        g->node[i] = (node_t){.next = NONE, .prev = NONE};
    return 1;
}

static void end_work(ps2_rms_gen_t *g) {
    free(g->grid);
    free(g->node);
    free(g->cost);
    g->grid = NULL;
    g->node = NULL;
    g->cost = NULL;
}

static uint16_t *head(ps2_rms_gen_t *g, int list) {
    return &g->node[g->count + list].next;
}

/* 227BE0 */
static void take_out(ps2_rms_gen_t *g, int n) {
    node_t *node = &g->node[n];
    if(node->prev != NONE)
        g->node[node->prev].next = node->next;
    if(node->next != NONE)
        g->node[node->next].prev = node->prev;
    node->next = node->prev = NONE;
}

/* 227B70. In the original a tile put after itself stays in its place. */
static void put_after(ps2_rms_gen_t *g, int after, int n) {
    if(after == n)
        return;
    take_out(g, n);
    g->node[n].next = g->node[after].next;
    g->node[n].prev = (uint16_t)after;
    if(g->node[n].next != NONE)
        g->node[g->node[n].next].prev = (uint16_t)n;
    g->node[after].next = (uint16_t)n;
}

static void put_first(ps2_rms_gen_t *g, int list, int n) {
    put_after(g, g->count + list, n);
}

/* 227A20: before the first that is not cheaper. */
static void put_sorted(ps2_rms_gen_t *g, int list, int x, int y, float total) {
    const int n = y * g->width + x;
    int at = g->count + list;
    take_out(g, n);
    while(g->node[at].next != NONE && g->node[g->node[at].next].total < total)
        at = g->node[at].next;
    put_after(g, at, n);
    g->node[n].total = total;
}

/* 227B10 */
static int take_first(ps2_rms_gen_t *g, int list, int *x, int *y) {
    const int n = *head(g, list);
    if(n == NONE)
        return 0;
    take_out(g, n);
    *x = n % g->width;
    *y = n / g->width;
    return 1;
}

static void empty_list(ps2_rms_gen_t *g, int list) {
    while(*head(g, list) != NONE)
        take_out(g, *head(g, list));
}

/* 227CA0 */
static void shuffle(ps2_rms_gen_t *g, int list) {
    for(int round = 0; round < 2; ++round) {
        while(*head(g, list) != NONE) {
            const int k = draw(100);
            put_first(g, k > 99 ? 99 : k, *head(g, list));
        }
        for(int i = 0; i < 100; i += 2)
            while(*head(g, i) != NONE || *head(g, i + 1) != NONE)
                for(int k = i; k < i + 2; ++k)
                    if(*head(g, k) != NONE)
                        put_first(g, list, *head(g, k));
    }
}

static void remove_box(ps2_rms_gen_t *g, box_t b) {
    for(int y = b.y0; y <= b.y1; ++y)
        for(int x = b.x0; x <= b.x1; ++x)
            take_out(g, y * g->width + x);
}

/* ---- 22F950: where the lands go. ---- */

/* 238A60 and 230530: along a band, the allies side by side in the first. */
static void place_players(ps2_rms_gen_t *g) {
    const int together = g->in.teams_together;
    int order[8], at[MAX_LANDS] = {0};
    uint8_t done[MAX_LANDS] = {0};
    int wide = g->width, high = g->height, left = 0, top = 0, count = 0;
    int a, b, c, turn, start;
    for(int i = 0; i < g->lands; ++i) {
        const land_t *land = &g->land[i];
        const int w = land->right - land->left - 2 * land->base;
        const int h = land->bottom - land->top - 2 * land->base;
        if(land->player < 1)
            continue;
        ++count;
        if(w < wide) wide = w;
        if(h < high) high = h;
        if(left < land->left + land->base) left = land->left + land->base;
        if(top < land->top + land->base) top = land->top + land->base;
    }
    if(count < 1)
        count = 1;
    a = wide * 6 / 10;
    b = high * 6 / 10;
    c = wide * 2 / 10;
    turn = (a + b) * 2;
    for(int i = 0; i < 8; ++i)
        for(int again = 1; again;) {
            order[i] = draw(8) + 1;
            if(order[i] == 9)
                order[i] = 8;
            again = 0;
            for(int k = 0; k < i; ++k)
                again |= order[k] == order[i];
        }
    start = draw(turn);
    for(int i = 0; i < 8; ++i)
        for(int k = 0; k < (together ? 8 : 1); ++k) {
            const int p = together ? order[k] : order[i], step = turn / count / count;
            if(p > g->in.players ||
               (together && p != order[i] &&
                (order[i] > g->in.players || !allied(g, p, order[i]))))
                continue;
            for(int n = 0; n < g->lands; ++n) {
                if(done[n] || g->land[n].player != p)
                    continue;
                done[n] = 1;
                at[n] = start;
                if(together) {
                    at[n] += draw(step) - (step >> 1);
                    if(at[n] < 0) at[n] += turn;
                    if(at[n] > turn) at[n] -= turn;
                }
                start += turn / count;
                if(start >= turn)
                    start -= turn;
            }
        }
    for(int n = 0; n < g->lands; ++n) {
        land_t *land = &g->land[n];
        const int t = at[n];
        int *across;
        if(land->player < 1)
            continue;
        if(t < a) {
            land->x = left + c + t;
            land->y = top + (c >> 1);
            across = &land->y;
        } else if(t < a + b) {
            land->x = left + a + (c >> 1) + (together ? c : 0);
            land->y = top + c + t - a;
            across = &land->x;
        } else if(t < a + b + a) {
            land->x = left + c + (a - (t - (a + b)));
            land->y = top + b + (c >> 1) + (together ? c : 0);
            across = &land->y;
        } else {
            land->x = left + (c >> 1);
            land->y = top + c + (b - (t - (a + b + a)));
            across = &land->x;
        }
        if(together)
            *across += draw(c) - (c >> 1);
    }
}

static int far_enough(const ps2_rms_gen_t *g, int n) {
    const land_t *land = &g->land[n];
    for(int i = 0; i < g->lands; ++i) {
        const land_t *other = &g->land[i];
        int apart = land->apart;
        if(i == n || other->x < 0 || land->y < 0)
            continue;
        if(apart < 0)
            apart = other->base + land->base +
                    (land->avoid > other->avoid ? land->avoid : other->avoid);
        if(abs(land->x - other->x) < apart && abs(land->y - other->y) < apart)
            return 0;
    }
    return 1;
}

static int scaled(const ps2_rms_gen_t *g, int n) {
    return g->height * n * g->width / 10000;
}

static int place_lands(ps2_rms_gen_t *g) {
    int team[PS2_SCN_MAX_PLAYERS] = {0}, teams = 0, roads = g->roads;
    for(int p = 1; p <= g->in.players; ++p) {
        int q = 1;
        while(q < p && !allied(g, p, q))
            ++q;
        team[p] = q == p ? ++teams : team[q];
    }
    place_players(g);
    for(int i = 0; i < g->lands; ++i) {
        land_t *land = &g->land[i];
        const int w = land->right - land->left - 2 * land->base;
        const int h = land->bottom - land->top - 2 * land->base;
        int tries = 0x3DE;
        if(land->x >= 0 && land->y >= 0)
            continue;
        if(w < 1 || h < 1)
            return gen_error("a land has no room between its borders");
        while(tries > 0) {
            land->x = draw(w);
            land->y = draw(h);
            if((land->x < w / 3 || land->x > w - w / 3) &&
               (land->y < h / 3 || land->y > h - h / 3))
                continue; /* not in the corners */
            land->x += land->left + land->base;
            land->y += land->top + land->base;
            if(far_enough(g, i))
                break;
            --tries;
        }
        if(tries == 0) {
            land->x = g->width >> 1;
            land->y = g->height >> 1;
        }
    }
    for(int i = 0; i < g->terrains; ++i) {
        terrain_t *t = &g->terrain[i];
        if(t->scaling == 2)
            t->clumps = scaled(g, t->clumps);
        if(t->scaling != 0 && t->tiles > 0)
            t->tiles = scaled(g, t->tiles);
        if(t->tiles < 0)
            t->tiles = -(g->height * t->tiles * g->width / 100);
    }
    for(int i = 0; i < g->hills; ++i) {
        hill_t *hill = &g->hill[i];
        if(hill->scaling == 2)
            hill->clumps = scaled(g, hill->clumps);
        else if(hill->scaling == 1)
            hill->tiles = scaled(g, hill->tiles);
    }
    for(int i = 0; i < roads; ++i) {
        const int base = g->roads, kind = g->road[i].kind;
        if(kind == K_ROAD_TEAMS && teams > 1) { /* a copy for each team */
            road_t *road = realloc(g->road, (size_t)(base + teams - 1) * sizeof *road);
            if(road == NULL)
                return gen_error("no memory for the connections");
            g->road = road;
            for(int k = 1; k < teams; ++k)
                road[g->roads++] = road[i];
        }
        for(int k = 0; k < g->lands; ++k) {
            const land_t *land = &g->land[k];
            road_t *road = &g->road[i];
            if(land->player < 1 && kind != K_ROAD_ALL && kind != K_ROAD_SAME)
                continue;
            if(kind == K_ROAD_TEAMS && team[land->player] > 1)
                road = &g->road[base + team[land->player] - 2];
            road->point[road->points][0] = (int16_t)land->x;
            road->point[road->points++][1] = (int16_t)land->y;
        }
    }
    return 1;
}

/* ---- Rules to close gaps (1CC6E0 and 1CBFE0). ---- */

enum { N = 1, E = 2, S = 4, W = 8, NE = 16, SE = 32, SW = 64, NW = 128 };

/* A corner of the group whose neighbours do not join it. */
static int open_corner(unsigned m) {
#define HAS(a, b) ((m & (a)) != 0 && (m & (b)) == 0)
    return ((m & NW) != 0 && (HAS(NE, N) || HAS(E, NE) || HAS(SW, W) || HAS(S, SW) ||
                              HAS(SE, S | E))) ||
           ((m & NE) != 0 && (HAS(NW, N) || HAS(W, NW) || HAS(SE, E) || HAS(S, SE) ||
                              HAS(SW, W | S))) ||
           ((m & SE) != 0 && (HAS(NE, E) || HAS(N, NE) || HAS(SW, S) || HAS(W, SW) ||
                              HAS(NW, W | N))) ||
           ((m & SW) != 0 && (HAS(NW, W) || HAS(N, NW) || HAS(SE, S) || HAS(E, SE) ||
                              HAS(NE, E | N)));
#undef HAS
}

static int between(unsigned m) {
    return (m & (N | S)) == (N | S) || (m & (E | W)) == (E | W);
}

static const struct { int8_t x, y; uint8_t bit; } round_tile[8] = {
    {0, -1, N}, {1, 0, E}, {0, 1, S}, {-1, 0, W}, {1, -1, NE}, {1, 1, SE}, {-1, 1, SW}, {-1, -1, NW}
};

static unsigned neighbours(const ps2_rms_gen_t *g, int x, int y, int terrain, int height) {
    unsigned m = 0;
    for(int i = 0; i < 8; ++i) {
        const int nx = x + round_tile[i].x, ny = y + round_tile[i].y;
        if(nx < 0 || ny < 0 || nx >= g->width || ny >= g->height)
            continue;
        if(terrain >= 0 ? *terrain_at(g, nx, ny) == terrain : *height_at(g, nx, ny) > height)
            m |= round_tile[i].bit;
    }
    return m;
}

/* 1CC6E0 */
static void close_terrain(ps2_rms_gen_t *g, int terrain) {
    for(int changed = 1; changed;) {
        changed = 0;
        for(int corners = 0; corners < 2; ++corners)
            for(int y = 0; y < g->height; ++y)
                for(int x = 0; x < g->width; ++x) {
                    unsigned m;
                    if(*terrain_at(g, x, y) == terrain)
                        continue;
                    m = neighbours(g, x, y, terrain, 0);
                    if(corners ? !open_corner(m) : !between(m))
                        continue;
                    *terrain_at(g, x, y) = (uint8_t)terrain;
                    changed = 1;
                }
    }
}

enum { HIGHEST = 8 };

static int raise_when(ps2_rms_gen_t *g, int (*rule)(unsigned)) {
    int changed = 0;
    for(int y = 0; y < g->height; ++y)
        for(int x = 0; x < g->width; ++x) {
            uint8_t *height = height_at(g, x, y);
            const unsigned m = neighbours(g, x, y, -1, *height);
            if(!rule(m))
                continue;
            changed = 1;
            if(*height < HIGHEST) {
                ++*height;
                continue;
            }
            for(int i = 0; i < 8; ++i)
                if(m & round_tile[i].bit)
                    *height_at(g, x + round_tile[i].x, y + round_tile[i].y) = *height;
        }
    return changed;
}

/* 1CBFE0 with 1CBB90 and 1CB6D0 */
static void smooth_heights(ps2_rms_gen_t *g) {
    for(int changed = 1; changed;) {
        while(raise_when(g, between)) {}
        changed = raise_when(g, open_corner);
        for(int y = 0; y < g->height; ++y)
            for(int x = 0; x < g->width; ++x) {
                uint8_t *height = height_at(g, x, y);
                if(*height >= HIGHEST || neighbours(g, x, y, -1, *height + 1) == 0)
                    continue;
                ++*height;
                changed = 1;
            }
    }
}

/* ---- 22C280: lands. ---- */

/* 22C5C0: how probable it is, in per cent, that a tile stays out. */
static int border_chance(const ps2_rms_gen_t *g, const land_t *land, int x, int y) {
    int before = land->left - x, after = x - land->right;
    int out = before > after ? before : after, v, h;
    if(land->fuzziness < 1)
        return 0;
    before += land->left;
    after += g->width - land->right;
    h = before > after ? before : after;
    if(h >= 1 && h > (land->bottom - land->top) / 3)
        h = (land->bottom - land->top) / 3;
    if(h < 1)
        v = land->top - y > y - land->bottom ? land->top - y : y - land->bottom;
    else
        v = land->top - y > y - land->bottom ? h + land->top - y : h + y - land->bottom;
    if(out < 0)
        out = 0;
    if(v >= 0)
        out += v;
    out *= land->fuzziness;
    return out > 99 ? 101 : out;
}

/* 22C330: neighbours of the same zone, or 0 too near to another. */
static int land_neighbours(const ps2_rms_gen_t *g, const land_t *land, int x, int y) {
    const int d = land->avoid;
    int side = ps2_func_123350(0.666666f * (float)d), count = 0, x0, x1;
    if(g->grid[y * g->width + x] != CELL_FREE)
        return 0;
    if(side < 2)
        side = 2;
    x0 = x - side;
    x1 = x + side;
    for(int row = d > 2 ? y - d : y - 2; row <= (d > 2 ? y + d : y + 2); ++row) {
        if(row < 0)
            count += row > y - 1 ? 3 : 0;
        else if(row >= g->height)
            count += row < y + 1 ? 3 : 0;
        else
            for(int col = x0; col <= x1; ++col) {
                int zone;
                if(col < 0) {
                    count += col > x - 1;
                    continue;
                }
                if(col >= g->width) {
                    count += col < x + 1;
                    continue;
                }
                zone = g->grid[row * g->width + col];
                if(zone == land->zone)
                    count += abs(row - y) <= 2 && abs(col - x) <= 2;
                else if(zone < CELL_FREE && abs(col - x) <= d && abs(row - y) <= d)
                    return 0;
            }
        if(row < y - side) {
            --x0;
            ++x1;
        }
        if(row > y + side) {
            --x0;
            ++x1;
        }
    }
    return count;
}

/* 22C6C0 */
static void grow_lands(ps2_rms_gen_t *g) {
    static const int8_t go[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    int size[256] = {0};
    memset(g->grid, CELL_FREE, (size_t)g->count);
    for(int i = 0; i < g->lands; ++i) {
        const land_t *land = &g->land[i];
        const box_t b = around(g, land->x, land->y, land->base);
        size[i] = 0;
        /* The original counts the start under the zone, not under the land. */
        size[land->zone] = (b.x1 - b.x0 + 1) * (b.y1 - b.y0 + 1);
        for(int y = b.y0; y <= b.y1; ++y)
            for(int x = b.x0; x <= b.x1; ++x) {
                *terrain_at(g, x, y) = (uint8_t)land->terrain;
                g->grid[y * g->width + x] = land->zone;
            }
        for(int y = b.y0; b.x0 > 0 && y <= b.y1; ++y)
            put_sorted(g, i, b.x0 - 1, y, 0.0f);
        for(int x = b.x0; b.y0 > 0 && x <= b.x1; ++x)
            put_sorted(g, i, x, b.y0 - 1, 0.0f);
        for(int y = b.y0; b.x1 < g->width - 1 && y <= b.y1; ++y)
            put_sorted(g, i, b.x1 + 1, y, 0.0f);
        for(int x = b.x0; b.y1 < g->height - 1 && x <= b.x1; ++x)
            put_sorted(g, i, x, b.y1 + 1, 0.0f);
    }
    for(int growing = 1; growing;) {
        growing = 0;
        for(int i = 0; i < g->lands; ++i) {
            const land_t *land = &g->land[i];
            int x, y, near;
            if(size[i] >= land->tiles || !take_first(g, i, &x, &y))
                continue;
            growing = 1;
            if(draw(100) < (border_chance(g, land, x, y) & 0xFF)) {
                g->grid[y * g->width + x] = CELL_OFF;
                continue;
            }
            near = land_neighbours(g, land, x, y) & 0xFF;
            if(near == 0)
                continue;
            *terrain_at(g, x, y) = (uint8_t)land->terrain;
            g->grid[y * g->width + x] = land->zone;
            for(int k = 0; k < 4; ++k) {
                const int nx = x + go[k][0], ny = y + go[k][1];
                if(nx >= 0 && ny >= 0 && nx < g->width && ny < g->height &&
                   g->grid[ny * g->width + nx] == CELL_FREE)
                    put_sorted(g, i, nx, ny, (float)(draw(100) + 250 - near * land->clumping));
            }
            ++size[i];
        }
    }
    for(int i = 0; i < g->lands; ++i) {
        const land_t *land = &g->land[i];
        int x, y;
        while(take_first(g, i, &x, &y)) {
            const uint8_t *cell = &g->grid[y * g->width + x];
            if((x > 0 && x < g->width - 1 && cell[-1] == land->zone && cell[1] == land->zone) ||
               (y > 0 && y < g->height - 1 && cell[-g->width] == land->zone &&
                cell[g->width] == land->zone))
                *terrain_at(g, x, y) = (uint8_t)land->terrain;
        }
    }
}

/* ---- 22B330: heights. ---- */

/* 22B700 and 237640: where the players start, in per cent. */
static void mark_starts(ps2_rms_gen_t *g) {
    for(int y = 0; y < g->height; ++y)
        for(int x = 0; x < g->width; ++x) {
            int near = 0;
            for(int i = 0; i < g->lands; ++i) {
                const land_t *land = &g->land[i];
                const int dx = x - land->x, dy = y - land->y;
                int left;
                if(land->player < 1 || abs(dx) > 13 || abs(dy) > 13)
                    continue;
                left = 13 - ps2_func_123350(sqrtf((float)(dx * dx + dy * dy)));
                if(left > 0)
                    near += left * 20;
            }
            g->grid[y * g->width + x] = (uint8_t)(near < 101 ? near : 101);
        }
}

/* 22B430 */
static int hill_fits(const ps2_rms_gen_t *g, const hill_t *hill, int x, int y) {
    const box_t b = around(g, x, y, hill->spacing & 0xFF);
    for(int row = b.y0; row <= b.y1; ++row)
        for(int col = b.x0; col <= b.x1; ++col)
            if(hill->base == -1 || (int8_t)*terrain_at(g, col, row) != hill->base ||
               *height_at(g, col, row) < hill->from)
                return 0;
    return 1;
}

/* 22B530 */
static int hill_neighbours(const ps2_rms_gen_t *g, const hill_t *hill, int x, int y) {
    const box_t b = around(g, x, y, 2);
    int count = 0;
    if(hill->spacing > 0 && !hill_fits(g, hill, x, y))
        return 0;
    for(int row = b.y0; row <= b.y1; ++row)
        for(int col = b.x0; col <= b.x1; ++col)
            count += *height_at(g, col, row) == hill->height;
    return count & 0xFF;
}

static void push_around(ps2_rms_gen_t *g, int list, int x, int y) {
    if(x > 0) put_sorted(g, list, x - 1, y, 0.0f);
    if(y > 0) put_sorted(g, list, x, y - 1, 0.0f);
    if(x < g->width - 1) put_sorted(g, list, x + 1, y, 0.0f);
    if(y < g->height - 1) put_sorted(g, list, x, y + 1, 0.0f);
}

/* 22BA80 */
static void grow_hill(ps2_rms_gen_t *g, const hill_t *hill) {
    static const int8_t go[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    const int clumps = hill->clumps > MAX_CLUMPS ? MAX_CLUMPS : hill->clumps;
    int radius = 2, size = 0, x, y;
    for(int i = 0; i < g->count; ++i)
        if((int8_t)g->map->tiles[i].terrain == hill->base &&
           g->map->tiles[i].elevation == hill->from && g->grid[i] == 0)
            put_first(g, MAIN_LIST, i);
    shuffle(g, MAIN_LIST);
    if(clumps > 0)
        radius = ps2_func_123350(sqrtf((float)hill->tiles / (float)clumps)) >> 1;
    if(radius < 2)
        radius = 2;
    for(int i = 0; i < clumps && take_first(g, MAIN_LIST, &x, &y);) {
        box_t b;
        if(g->grid[y * g->width + x] != 0 || !hill_fits(g, hill, x, y))
            continue;
        /* 22B9B0: the original takes the last row from x, not from y. */
        b = around(g, x, y, radius);
        b.y1 = b.x1;
        remove_box(g, b);
        *height_at(g, x, y) = (uint8_t)hill->height;
        push_around(g, i++, x, y);
        ++size;
    }
    empty_list(g, MAIN_LIST);
    for(int growing = 1; growing;) {
        growing = 0;
        for(int i = 0; i < clumps; ++i) {
            uint8_t *cell;
            int near;
            if(size >= hill->tiles || !take_first(g, i, &x, &y))
                continue;
            growing = 1;
            cell = &g->grid[y * g->width + x];
            if(draw(100) < *cell) {
                *cell = 101;
                continue;
            }
            near = hill_neighbours(g, hill, x, y);
            if(*height_at(g, x, y) != hill->from || near == 0)
                continue;
            *height_at(g, x, y) = (uint8_t)hill->height;
            for(int k = 0; k < 4; ++k) {
                const int nx = x + go[k][0], ny = y + go[k][1];
                if(nx >= 0 && ny >= 0 && nx < g->width && ny < g->height &&
                   *height_at(g, nx, ny) == hill->from)
                    put_sorted(g, i, nx, ny, (float)(250 - 15 * near) + (float)draw(100));
            }
            ++size;
        }
    }
    for(int i = 0; i < clumps; ++i)
        empty_list(g, i);
}

/* ---- 236FC0: terrains. ---- */

/* 237410: 0 where the terrain cannot be, or one more than what it touches. */
static int terrain_neighbours(const ps2_rms_gen_t *g, const terrain_t *t, int x, int y) {
    const int height = *height_at(g, x, y);
    box_t b;
    int count = 1;
    if(height < t->low || height > t->high)
        return 0;
    if(t->spacing > 0) {
        b = around(g, x, y, t->spacing);
        for(int row = b.y0; row <= b.y1; ++row)
            for(int col = b.x0; col <= b.x1; ++col) {
                const ps2_scn_tile_t *tile = &g->map->tiles[row * g->width + col];
                if((tile->terrain != t->base && tile->terrain != t->terrain) ||
                   (t->flat && tile->f04 != 0))
                    return 0;
            }
    }
    b = around(g, x, y, 2);
    for(int row = b.y0; row <= b.y1; ++row)
        for(int col = b.x0; col <= b.x1; ++col)
            count += *terrain_at(g, col, row) == t->terrain;
    return count;
}

/* 237A20 */
static void grow_terrain(ps2_rms_gen_t *g, const terrain_t *t) {
    static const int8_t go[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    const int clumps = t->clumps > MAX_CLUMPS ? MAX_CLUMPS : t->clumps;
    int radius = 2, size = 0, used = 0, x, y;
    for(int i = g->count - 1; i >= 0; --i) /* 2377D0 */
        put_first(g, MAIN_LIST, i);
    for(int i = 0; i < g->count >> 3; ++i) {
        const int col = draw(g->width - 1), row = draw(g->height - 1);
        put_first(g, MAIN_LIST, row * g->width + col);
    }
    if(clumps > 0)
        radius = ps2_func_123350(sqrtf((float)t->tiles / (float)clumps)) * 2;
    if(radius < 2)
        radius = 2;
    while(used < clumps && take_first(g, MAIN_LIST, &x, &y)) {
        if(*terrain_at(g, x, y) != t->base || terrain_neighbours(g, t, x, y) == 0 ||
           (t->avoid_players && g->grid[y * g->width + x] != 0))
            continue;
        remove_box(g, around(g, x, y, radius)); /* 237930 */
        *terrain_at(g, x, y) = t->terrain;
        push_around(g, used++, x, y);
        ++size;
    }
    empty_list(g, MAIN_LIST);
    for(int growing = 1; growing;) {
        growing = 0;
        for(int i = 0; i < used; ++i) {
            const uint8_t *cell;
            float cost;
            int near;
            if(size >= t->tiles || !take_first(g, i, &x, &y))
                continue;
            growing = 1;
            cell = &g->grid[y * g->width + x];
            if(t->avoid_players && *cell > draw(100))
                continue;
            if(*terrain_at(g, x, y) != t->base ||
               (near = terrain_neighbours(g, t, x, y) & 0xFF) == 0)
                continue;
            cost = (float)(250 - near * t->clumping) + (t->avoid_players ? (float)*cell : 0.0f);
            *terrain_at(g, x, y) = t->terrain;
            for(int k = 0; k < 4; ++k) {
                const int nx = x + go[k][0], ny = y + go[k][1];
                if(nx >= 0 && ny >= 0 && nx < g->width && ny < g->height &&
                   *terrain_at(g, nx, ny) == t->base)
                    put_sorted(g, i, nx, ny, cost + (float)draw(100));
            }
            ++size;
        }
    }
    /* The original means to look up and down too, but its test never holds. */
    for(int i = 0; i < used; ++i)
        while(take_first(g, i, &x, &y))
            if(x > 0 && x < g->width - 1 && *terrain_at(g, x - 1, y) == t->terrain &&
               *terrain_at(g, x + 1, y) == t->terrain)
                *terrain_at(g, x, y) = t->terrain;
}

static int is_water(int terrain) { /* 237130 */
    return terrain == WATER || terrain == SHALLOW || terrain == DEEP_WATER || terrain == MED_WATER;
}

/* 237190, and 2353F0 that also clears the beaches left without water. */
static void make_beaches(ps2_rms_gen_t *g, int clear) {
    for(int y = 0; y < g->height; ++y)
        for(int x = 0; x < g->width; ++x) {
            uint8_t *terrain = terrain_at(g, x, y);
            const box_t b = around(g, x, y, 1);
            int wet = 0;
            if(is_water(*terrain))
                continue;
            for(int row = b.y0; row <= b.y1; ++row)
                for(int col = b.x0; col <= b.x1; ++col)
                    wet |= is_water(*terrain_at(g, col, row));
            if(wet)
                *terrain = BEACH;
            else if(clear && *terrain == BEACH)
                *terrain = DIRT;
        }
}

/* ---- 2352A0: ways between lands. ---- */

enum { WAY_BLOCKED = 1, WAY_END, WAY_START, WAY_WEST, WAY_EAST, WAY_NORTH, WAY_SOUTH,
       WAY_NORTH_WEST, WAY_SOUTH_WEST, WAY_NORTH_EAST, WAY_SOUTH_EAST };

typedef struct {
    ps2_rms_gen_t *g;
    const road_t *road;
    int x, y; /* the tile being left */
    float spent;
} walk_t;

/* One step of 227ED0: 1 at the end, 0 when it goes on. */
static int walk_to(walk_t *w, int x, int y, int code, int allowed, float factor, float left,
                   int *open) {
    ps2_rms_gen_t *g = w->g;
    const int n = y * g->width + x;
    uint8_t *cell = &g->grid[n];
    const uint8_t terrain = g->map->tiles[n].terrain;
    float cost = terrain < ROAD_TERRAINS ? w->road->cost[terrain] : 0.0f;
    if(*cell == WAY_END) {
        *cell = (uint8_t)code;
        return 1;
    }
    if(*cell == 0) {
        if(!(cost > 0.0f))
            *cell = WAY_BLOCKED;
        else if(allowed) {
            cost = w->spent + factor * cost;
            *cell = (uint8_t)code;
            put_sorted(g, MAIN_LIST, x, y, cost + left);
            g->cost[n] = cost;
        }
    }
    if(open != NULL)
        *open = *cell != WAY_BLOCKED;
    return 0;
}

/* 227ED0: marks how each tile was reached; 1 when the end was. */
static int find_way(ps2_rms_gen_t *g, const road_t *road, int x, int y, int to_x, int to_y) {
    walk_t w = {.g = g, .road = road, .x = x, .y = y};
    memset(g->grid, 0, (size_t)g->count);
    empty_list(g, MAIN_LIST);
    g->grid[y * g->width + x] = WAY_START;
    g->grid[to_y * g->width + to_x] = WAY_END;
    if(*terrain_at(g, to_x, to_y) >= ROAD_TERRAINS ||
       !(road->cost[*terrain_at(g, to_x, to_y)] > 0.0f))
        return 0;
    do {
        const int dx = w.x - to_x, dy = w.y - to_y;
        const float d = sqrtf((float)(dx * dx + dy * dy));
        const float side_y = w.y > to_y ? d - 1.0f : d + 1.0f;
        int south = 0, north = 0;
        if(d == 0.0f)
            return 1;
        if(w.y < g->height - 1 &&
           walk_to(&w, w.x, w.y + 1, WAY_SOUTH, 1, 1.0f, w.y < to_y ? d - 1.0f : d + 1.0f, &south))
            return 1;
        if(w.y > 0 && walk_to(&w, w.x, w.y - 1, WAY_NORTH, 1, 1.0f, side_y, &north))
            return 1;
        for(int side = -1; side <= 1; side += 2) {
            const int nx = w.x + side, west = side < 0;
            const float turn = west ? 0.41f : 0.40f; /* 4E2B94, 4E2B98 */
            float left;
            int open = 0;
            if(nx < 0 || nx >= g->width)
                continue;
            left = (west ? w.x > to_x : w.x < to_x) ? d - 1.0f : d + 1.0f;
            if(walk_to(&w, nx, w.y, west ? WAY_WEST : WAY_EAST, 1, 1.0f, left, &open))
                return 1;
            if(w.y > 0 &&
               walk_to(&w, nx, w.y - 1, west ? WAY_NORTH_WEST : WAY_NORTH_EAST, north && open,
                       1.36f, w.y > to_y ? left - turn : turn + left, NULL)) /* 4E2B90 */
                return 1;
            if(w.y < g->height - 1 &&
               walk_to(&w, nx, w.y + 1, west ? WAY_SOUTH_WEST : WAY_SOUTH_EAST, south && open,
                       1.36f, w.y < to_y ? left - turn : turn + left, NULL))
                return 1;
        }
        if(!take_first(g, MAIN_LIST, &w.x, &w.y))
            return 0;
        w.spent = g->cost[w.y * g->width + w.x];
    } while(1);
}

/* 2356A0 */
static void make_way(ps2_rms_gen_t *g, const road_t *road, int from, int to) {
    static const int8_t back[12][2] = {
        [WAY_WEST] = {1, 0}, [WAY_EAST] = {-1, 0}, [WAY_NORTH] = {0, 1}, [WAY_SOUTH] = {0, -1},
        [WAY_NORTH_WEST] = {1, 1}, [WAY_SOUTH_WEST] = {1, -1}, [WAY_NORTH_EAST] = {-1, 1},
        [WAY_SOUTH_EAST] = {-1, -1}};
    int x = road->point[to][0], y = road->point[to][1];
    /* A way that cannot be finished still widens what it wrote at its end. */
    (void)find_way(g, road, road->point[from][0], road->point[from][1], x, y);
    empty_list(g, MAIN_LIST);
    for(;;) {
        uint8_t *cell = &g->grid[y * g->width + x];
        const int code = *cell;
        int nx, ny, terrain, least, more, x0, y0, x1, y1;
        if(code < WAY_WEST || code > WAY_SOUTH_EAST)
            break;
        nx = x + back[code][0];
        ny = y + back[code][1];
        if(nx < 0 || ny < 0 || nx >= g->width || ny >= g->height)
            break;
        terrain = *terrain_at(g, nx, ny);
        more = terrain < ROAD_TERRAINS ? road->variance[terrain] : 0;
        least = (terrain < ROAD_TERRAINS ? road->size[terrain] : 0) - more;
        more *= 2;
        x0 = nx - (least + draw(more));
        y0 = ny - (least + draw(more));
        x1 = nx + least + draw(more);
        y1 = ny + least + draw(more);
        if(x0 < 0) x0 = 0;
        if(y0 < 0) y0 = 0;
        if(x1 >= g->width) x1 = g->width - 1;
        if(y1 >= g->height) y1 = g->height - 1;
        for(int row = y0; row <= y1; ++row)
            for(int col = x0; col <= x1; ++col)
                put_sorted(g, MAIN_LIST, col, row, 0.0f);
        *cell = CELL_OFF;
        x = nx;
        y = ny;
    }
    while(take_first(g, MAIN_LIST, &x, &y)) {
        uint8_t *terrain = terrain_at(g, x, y);
        if(*terrain < ROAD_TERRAINS && road->change[*terrain] >= 0)
            *terrain = (uint8_t)road->change[*terrain];
    }
}

/* ---- 228AD0: cliffs, on blocks of 3x3 tiles. ---- */

enum { CLIFF_FIRST = 264, CLIFF_LAST = 273, CLIFF_TERRAIN = 0x10, LIST_CLIFF = 100 };
/* The sides of a block, and 2D9AF0. */
enum { SIDE_X1, SIDE_Y1, SIDE_X0, SIDE_Y0, SIDES };

static int opposite(int side) {
    return (side + 2) % SIDES;
}

/* 2D9200: the pieces by how the cliff leaves the block through each side: 0 it
 * does not, 1 or -1 it does, with the high ground on one hand or on the other. */
typedef struct {
    int8_t side[SIDES];
    int16_t id;
    uint8_t frame;
    int16_t other; /* 0 when there is only one */
    uint8_t other_frame;
    float x, y;
} piece_t;

static const piece_t pieces[] = {
    {{1, 0, 0, 0}, 264, 16, 0, 0, 1.5f, 1.5f}, {{0, 1, 0, 0}, 264, 18, 0, 0, 1.5f, 1.5f},
    {{0, 0, 1, 0}, 264, 17, 0, 0, 1.5f, 1.5f}, {{0, 0, 0, 1}, 264, 19, 0, 0, 1.5f, 1.5f},
    {{-1, 0, 0, 0}, 266, 20, 0, 0, 1.5f, 1.5f}, {{0, -1, 0, 0}, 265, 22, 0, 0, 1.5f, 1.5f},
    {{0, 0, -1, 0}, 266, 21, 0, 0, 1.5f, 1.5f}, {{0, 0, 0, -1}, 265, 23, 0, 0, 1.5f, 1.5f},
    {{-1, 1, 0, 0}, 270, 0, 0, 0, 1.5f, 2.0f}, {{0, -1, -1, 0}, 272, 9, 0, 0, 1.0f, 2.0f},
    {{0, 0, 1, -1}, 268, 6, 0, 0, 1.0f, 1.5f}, {{1, 0, 0, 1}, 264, 3, 0, 0, 1.5f, 1.5f},
    {{1, -1, 0, 0}, 267, 12, 0, 0, 2.0f, 1.5f}, {{0, 1, 1, 0}, 264, 15, 0, 0, 1.5f, 1.5f},
    {{0, 0, -1, 1}, 269, 14, 0, 0, 1.5f, 1.0f}, {{-1, 0, 0, -1}, 271, 13, 0, 0, 2.0f, 1.0f},
    {{1, 0, 1, 0}, 264, 4, 264, 5, 1.5f, 1.5f}, {{0, 1, 0, 1}, 264, 1, 264, 2, 1.5f, 1.5f},
    {{-1, 0, -1, 0}, 266, 11, 266, 10, 1.5f, 1.5f},
    {{0, -1, 0, -1}, 265, 8, 265, 7, 1.5f, 1.5f}
};

/* 2D9610 */
static const piece_t *piece_for(const int side[SIDES]) {
    for(size_t i = 0; i < sizeof pieces / sizeof *pieces; ++i) {
        int same = 1;
        for(int k = 0; k < SIDES; ++k)
            same &= pieces[i].side[k] == side[k];
        if(same)
            return &pieces[i];
    }
    return NULL;
}

/* 2D92C0 and 2D94C0: the piece that stands on a block, and its sides. */
static cliff_t *cliff_on(ps2_rms_gen_t *g, int x3, int y3, int side[SIDES]) {
    memset(side, 0, SIDES * sizeof *side);
    for(int i = g->cliffs - 1; i >= 0; --i) {
        cliff_t *c = &g->cliff[i];
        if(c->id < 0 || c->x3 != x3 || c->y3 != y3)
            continue;
        for(size_t k = 0; k < sizeof pieces / sizeof *pieces; ++k)
            if((pieces[k].id == c->id && pieces[k].frame == c->frame) ||
               (pieces[k].other == c->id && pieces[k].other_frame == c->frame)) {
                for(int s = 0; s < SIDES; ++s)
                    side[s] = pieces[k].side[s];
                break;
            }
        return c;
    }
    return NULL;
}

/* 2D96A0 */
static void put_cliff(ps2_rms_gen_t *g, int x3, int y3, const int side[SIDES]) {
    const piece_t *piece = piece_for(side);
    int other;
    if(piece == NULL || g->failed)
        return;
    other = piece->other != 0 && ps2_func_1AAB30() * 2 >= 0x8000;
    if(g->cliffs == g->cliff_room) {
        const int room = g->cliff_room == 0 ? 128 : g->cliff_room * 2;
        cliff_t *more = realloc(g->cliff, (size_t)room * sizeof *more);
        if(more == NULL) {
            (void)gen_error("no memory for the cliffs");
            g->failed = 1;
            return;
        }
        g->cliff = more;
        g->cliff_room = room;
    }
    g->cliff[g->cliffs++] = (cliff_t){
        .x = piece->x + (float)(x3 * 3), .y = piece->y + (float)(y3 * 3), .x3 = (int16_t)x3,
        .y3 = (int16_t)y3, .id = other ? piece->other : piece->id,
        .frame = other ? piece->other_frame : piece->frame};
}

/* 2D9920: the piece beyond that side no longer joins this block. */
static void part_cliff(ps2_rms_gen_t *g, int x3, int y3, int side) {
    int joins[SIDES];
    cliff_t *c;
    x3 += (side == SIDE_X1) - (side == SIDE_X0);
    y3 += (side == SIDE_Y1) - (side == SIDE_Y0);
    if((c = cliff_on(g, x3, y3, joins)) == NULL)
        return;
    c->id = -1;
    joins[opposite(side)] = 0;
    put_cliff(g, x3, y3, joins);
}

/* The two other sides of a block, tried again once the new one is there. */
static int try_side(int joins[SIDES], int side, int *value) {
    if(side < 0)
        return 0;
    joins[side] = *value;
    if(piece_for(joins) == NULL) {
        joins[side] = 0;
        return 0;
    }
    *value = 0;
    return 1;
}

static void part_others(ps2_rms_gen_t *g, int x3, int y3, int joins[SIDES], int side) {
    for(int i = 0; i < SIDES; ++i)
        if(i != side && joins[i] != 0) {
            part_cliff(g, x3, y3, i);
            joins[i] = 0;
        }
}

/* 2D9B10: the cliff goes out of a block through `side`. `value` is how, 0 to
 * choose; `keep` a side that stays as it is, or -1. Returns how it goes out. */
static int join_cliff(ps2_rms_gen_t *g, int x3, int y3, int side, int value, int keep) {
    int joins[SIDES], first = -1, second = -1, first_value = 0, second_value = 0;
    cliff_t *c = cliff_on(g, x3, y3, joins);
    if(joins[side] != 0 && (value == 0 || value == joins[side]))
        return joins[side];
    if(c != NULL)
        c->id = -1;
    if(keep == side || keep < 0) {
        int count = 0;
        for(int i = 0; i < SIDES; ++i)
            count += i != side && joins[i] != 0;
        for(int i = 0; count == 2 && i < SIDES; ++i) {
            if(i == side || joins[i] == 0)
                continue;
            if(first < 0) {
                first = i;
                first_value = joins[i];
            } else {
                second = i;
                second_value = joins[i];
            }
            joins[i] = 0;
        }
    } else
        for(int i = 0; i < SIDES; ++i)
            if(i != keep) {
                part_cliff(g, x3, y3, i);
                joins[i] = 0;
            }
    if(value == 0) {
        int done = 0;
        for(value = 1; !done; value = -1) {
            joins[side] = value;
            done = try_side(joins, first, &first_value) ||
                   try_side(joins, second, &second_value) || piece_for(joins) != NULL;
            if(done || value < 0)
                break;
        }
        if(!done)
            part_others(g, x3, y3, joins, side);
        if(first_value != 0)
            part_cliff(g, x3, y3, first);
        if(second_value != 0)
            part_cliff(g, x3, y3, second);
    } else {
        joins[side] = value;
        if(first >= 0 && !try_side(joins, first, &first_value))
            part_cliff(g, x3, y3, first);
        if(second >= 0 && !try_side(joins, second, &second_value))
            part_cliff(g, x3, y3, second);
        if(piece_for(joins) == NULL)
            part_others(g, x3, y3, joins, side);
    }
    put_cliff(g, x3, y3, joins);
    return value;
}

/* 2DA2D0: a tile of the line of a cliff. */
static void cliff_step(ps2_rms_gen_t *g, int x, int y) {
    cliff_line_t *at = &g->line;
    int x3 = x / 3, y3 = y / 3, side, value;
    at->x = x3;
    at->y = y3;
    if((at->last_x == x3 && at->last_y == y3) || x3 * 3 + 2 >= g->width ||
       y3 * 3 + 2 >= g->height)
        return;
    if(at->last_x != -1 && at->last_y != -1) { /* one direction at a time */
        if(x - at->last_x * 3 >= 0 && x - at->last_x * 3 < 3)
            x3 = at->last_x;
        else
            y3 = at->last_y;
        if(x3 == at->last_x && y3 == at->last_y)
            return;
    }
    if(at->last_x == -1) {
        at->last_x = x3;
        at->last_y = y3;
        at->from = -1;
        return;
    }
    side = at->last_x < x3 ? SIDE_X1 : x3 < at->last_x ? SIDE_X0 :
           at->last_y < y3 ? SIDE_Y1 : SIDE_Y0;
    value = join_cliff(g, at->last_x, at->last_y, side, 0, at->from);
    at->from = opposite(side);
    at->last_x = x3;
    at->last_y = y3;
    (void)join_cliff(g, x3, y3, at->from, value, -1);
}

/* 2DA600 and 1CD3D0 between the middles of two blocks, side by side or the same. */
static void cliff_line(ps2_rms_gen_t *g, int x, int y, int to_x, int to_y) {
    if(g->line.x != x / 3 || g->line.y != y / 3)
        g->line = (cliff_line_t){-1, -1, -1, -1, -1};
    cliff_step(g, x, y);
    while(x != to_x || y != to_y) {
        x += (x < to_x) - (x > to_x);
        y += (y < to_y) - (y > to_y);
        cliff_step(g, x, y);
    }
}

/* The terrain that keeps the woods off, with what 2DA730 does to the beaches
 * around that touch no water. */
static void cliff_ground(ps2_rms_gen_t *g, int x, int y, int to_x, int to_y) {
    const int x0 = x < to_x ? x : to_x, x1 = x < to_x ? to_x : x;
    const int y0 = y < to_y ? y : to_y, y1 = y < to_y ? to_y : y;
    for(int row = y0; row <= y1; ++row)
        for(int col = x0; col <= x1; ++col)
            *terrain_at(g, col, row) = CLIFF_TERRAIN;
    for(int row = y0 - 4; row <= y1 + 4; ++row)
        for(int col = x0 - 4; col <= x1 + 4; ++col) {
            int wet = 0;
            if(row < 0 || col < 0 || row >= g->height || col >= g->width ||
               *terrain_at(g, col, row) != BEACH)
                continue;
            for(int i = 0; i < 8; ++i) {
                const int nx = col + round_tile[i].x, ny = row + round_tile[i].y;
                wet |= nx >= 0 && ny >= 0 && nx < g->width && ny < g->height &&
                       is_water(*terrain_at(g, nx, ny));
            }
            if(!wet)
                *terrain_at(g, col, row) = CLIFF_TERRAIN;
        }
}

/* 229420 */
static void clear_blocks(ps2_rms_gen_t *g, int x3, int y3, int radius) {
    for(int y = y3 - radius < 0 ? 0 : y3 - radius; y <= y3 + radius && y < g->height / 3; ++y)
        for(int x = x3 - radius < 0 ? 0 : x3 - radius; x <= x3 + radius && x < g->width / 3; ++x) {
            const int n = y * g->width + x;
            if(g->grid[n] == 0)
                continue;
            g->grid[n] = 0;
            take_out(g, n);
        }
}

/* 228B60: where a cliff can go. A block has its height and one in the grid. */
static void list_blocks(ps2_rms_gen_t *g) {
    const int wide = g->width / 3, high = g->height / 3;
    empty_list(g, MAIN_LIST);
    empty_list(g, LIST_CLIFF);
    memset(g->grid, 1, (size_t)g->count);
    for(int y3 = 0; y3 < high; ++y3)
        for(int x3 = 0; x3 < wide; ++x3) {
            const int n = y3 * g->width + x3;
            int level = -1, flat = 1, water = 0;
            for(int i = 0; i < 9; ++i) {
                const int x = x3 * 3 + i % 3, y = y3 * 3 + i / 3;
                if(is_water(*terrain_at(g, x, y)))
                    water = 1;
                else if(level < 0)
                    level = *height_at(g, x, y);
                else
                    flat &= level == *height_at(g, x, y);
            }
            if(flat && !water) {
                if(g->grid[n] != 0) {
                    g->grid[n] = (uint8_t)(level + 1);
                    put_sorted(g, MAIN_LIST, x3, y3, 0.0f);
                }
                continue;
            }
            if(water)
                clear_blocks(g, x3, y3, g->from_water);
            g->grid[n] = 0;
        }
    for(int i = 0; i < g->lands; ++i) /* 22FE24: 15 tiles for all of them */
        clear_blocks(g, g->land[i].x / 3, g->land[i].y / 3,
                     (g->in.clearings ? 15 : g->land[i].base) / 3 + 2);
    for(int y3 = 0; y3 < high; ++y3)
        for(int x3 = 0; x3 < wide; ++x3) {
            const int n = y3 * g->width + x3;
            if(g->grid[n] != 0 && (y3 < 1 || g->grid[n - g->width] == 0) &&
               (x3 < 1 || g->grid[n - 1] == 0) &&
               (y3 >= high - 1 || g->grid[n + g->width] == 0) &&
               (x3 >= wide - 1 || g->grid[n + 1] == 0)) {
                g->grid[n] = 0;
                take_out(g, n);
            }
        }
    shuffle(g, MAIN_LIST);
}

/* 2292D0: to the next block, if it is as high as the first and free. */
static int next_block(const ps2_rms_gen_t *g, int way, int *x3, int *y3, int level) {
    static const int8_t go[4][2] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}};
    int x, y;
    while(way > 3)
        way -= 3;
    while(way < 0)
        way += 3;
    x = *x3 + go[way][0];
    y = *y3 + go[way][1];
    if(x < 0 || y < 0 || x >= g->width / 3 || y >= g->height / 3 ||
       g->grid[y * g->width + x] != level)
        return 0;
    *x3 = x;
    *y3 = y;
    return 1;
}

/* 228F20 */
static void make_cliff(ps2_rms_gen_t *g) {
    const int length = g->least_length + draw(g->most_length - g->least_length);
    int x3, y3, level = 0, way, from_x = -1, from_y = -1;
    if(length <= 2)
        return;
    while(level == 0) {
        if(!take_first(g, MAIN_LIST, &x3, &y3))
            return;
        level = g->grid[y3 * g->width + x3];
    }
    put_sorted(g, LIST_CLIFF, x3, y3, 0.0f);
    g->grid[y3 * g->width + x3] = 0;
    way = (ps2_func_1AAB30() << 2) / 0x7FFF;
    for(int i = 0; i < length; ++i) {
        const int turn = draw(100);
        if(turn < g->curl >> 1)
            way = way < 1 ? 3 : way - 1;
        else if(turn < g->curl)
            way = way > 2 ? 0 : way + 1;
        if(!next_block(g, way, &x3, &y3, level) && !next_block(g, way + 1, &x3, &y3, level) &&
           !next_block(g, way - 1, &x3, &y3, level) &&
           (i > 0 || !next_block(g, way - 2, &x3, &y3, level)))
            break;
        put_sorted(g, LIST_CLIFF, x3, y3, 0.0f);
        g->grid[y3 * g->width + x3] = 0;
    }
    while(take_first(g, LIST_CLIFF, &x3, &y3)) {
        if(from_x == -1) {
            from_x = x3;
            from_y = y3;
        }
        cliff_ground(g, from_x * 3 + 1, from_y * 3 + 1, x3 * 3 + 1, y3 * 3 + 1);
        cliff_line(g, from_x * 3 + 1, from_y * 3 + 1, x3 * 3 + 1, y3 * 3 + 1);
        from_x = x3;
        from_y = y3;
        clear_blocks(g, x3, y3, g->apart_cliffs);
    }
}

static void make_cliffs(ps2_rms_gen_t *g) {
    int count;
    g->line = (cliff_line_t){-1, -1, -1, -1, -1};
    list_blocks(g);
    count = g->least_cliffs + draw(g->most_cliffs - g->least_cliffs);
    for(int i = 0; i < count && !g->failed; ++i)
        make_cliff(g);
    empty_list(g, MAIN_LIST);
}

int ps2_rms_gen_land(ps2_rms_gen_t *g, ps2_scn_map_t *map) {
    if(g == NULL || map == NULL || map->tiles == NULL || map->width != g->width ||
       map->height != g->height)
        return gen_error("the map is not the one of the script");
    g->map = map;
    if(place_lands(g) < 0 || start_work(g) < 0) {
        end_work(g);
        return -1;
    }
    for(int i = 0; i < g->count; ++i) {
        map->tiles[i].terrain = (uint8_t)g->base_terrain;
        map->tiles[i].elevation = 0;
    }
    grow_lands(g);
    close_terrain(g, g->base_terrain);
    mark_starts(g);
    for(int i = 0; i < g->hills; ++i) {
        grow_hill(g, &g->hill[i]);
        smooth_heights(g);
    }
    ps2_scn_map_rebuild_geometry(map);
    if(g->in.cliffs && g->has_cliffs)
        make_cliffs(g);
    mark_starts(g);
    for(int i = 0; i < g->terrains; ++i)
        grow_terrain(g, &g->terrain[i]);
    for(int i = 0; i < g->count; ++i)
        if(map->tiles[i].terrain == CLIFF_TERRAIN)
            map->tiles[i].terrain = 0;
    close_terrain(g, WATER);
    make_beaches(g, 0);
    if(g->roads > 0) {
        if((g->cost = malloc((size_t)g->count * sizeof *g->cost)) == NULL) {
            end_work(g);
            return gen_error("no memory for the connections");
        }
        for(int i = 0; i < g->roads; ++i)
            for(int from = 0; from < g->road[i].points; ++from)
                for(int to = from + 1; to < g->road[i].points; ++to)
                    make_way(g, &g->road[i], from, to);
        close_terrain(g, WATER);
        make_beaches(g, 1);
    }
    end_work(g);
    return g->failed ? -1 : 1;
}

/* ---- 22D1A0: objects. ---- */

static const ps2_object_master_t *master_of(const ps2_rms_gen_t *g, int player, int id) {
    const ps2_object_civ_t *civ = g->session->player_civ[player];
    return civ == NULL || id < 0 || id >= PS2_OBJECT_MASTER_LIMIT ? NULL : civ->masters.master[id];
}

static float height_of(const ps2_object_master_t *m) {
    return m->id == 59 ? 1.0f : m->size_z;
}

/* The tiles where something can stand that touches a box around x, y. */
static box_t reach(const ps2_rms_gen_t *g, float x, float y, float sx, float sy) {
    box_t b = {ps2_func_123350(x - sx - g->widest) - 1, ps2_func_123350(y - sy - g->widest) - 1,
               ps2_func_123350(x + sx + g->widest) + 1, ps2_func_123350(y + sy + g->widest) + 1};
    if(b.x0 < 0) b.x0 = 0;
    if(b.y0 < 0) b.y0 = 0;
    if(b.x1 >= g->width) b.x1 = g->width - 1;
    if(b.y1 >= g->height) b.y1 = g->height - 1;
    return b;
}

/* 2D6290, 2D7F90 and 1C7860 against what stands already. */
static int something_there(const ps2_rms_gen_t *g, const ps2_object_master_t *m, int owner,
                           float x, float y) {
    const box_t b = reach(g, x, y, m->f4C, m->f50);
    const int building = m->type == GENIE_UNIT_BUILDING && m->unit_class != 0x33 &&
                         m->unit_class != 0x36;
    for(int row = b.y0; row <= b.y1; ++row)
        for(int col = b.x0; col <= b.x1; ++col)
            for(int i = g->first[row * g->width + col]; i != NONE; i = g->placed[i].next) {
                const placed_t *at = &g->placed[i];
                const ps2_object_master_t *o;
                float height;
                int blocks;
                if(at->id < 0 || (o = master_of(g, at->player, at->id)) == NULL || o->f40 == 1 ||
                   !(o->size_x > 0.0f && o->size_y > 0.0f) ||
                   !(fabsf(at->x - x) < o->size_x + m->f4C) ||
                   !(fabsf(at->y - y) < o->size_y + m->f50))
                    continue;
                height = height_of(o);
                if((m->unit_class == 15 && o->unit_class == 49) ||
                   (height == 0.0f && o->type == GENIE_UNIT_BUILDING && o->id != 50))
                    height = 1.0f;
                blocks = height > 0.0f && height_of(m) > 0.0f;
                if(!blocks && building) {
                    const int moves = o->type >= 30 && o->speed > 0.0f;
                    blocks = (height > 0.0f || o->id == 50) && !(m->id == 50 && moves) &&
                             !(m->unit_class == 0x27 && o->unit_class == 0x1B &&
                               at->player == owner) &&
                             !(moves && (at->player == 0 || allied(g, owner, at->player)));
                }
                if(blocks)
                    return 1;
            }
    return 0;
}

/* The original vt+3C of the master with the arguments of 22DCC0 and 22E030. */
static int can_stand(const ps2_rms_gen_t *g, const ps2_object_master_t *m, int owner,
                     float x, float y) {
    const float *costs = m->terrain_effect_id < 0 ||
                         m->terrain_effect_id >= (int)GENIE_TERRAIN_TABLE_COUNT ? NULL :
                         g->session->terrain_tables->costs[m->terrain_effect_id];
    const float left = x - m->f4C, right = (x + m->f4C) - 0.001f;
    const float top = y - m->f50, bottom = (y + m->f50) - 0.001f;
    int x0, y0, x1, y1, cx, cy, baseline;
    if(costs == NULL || left < 0.0f || top < 0.0f || !(right < (float)g->width) ||
       !(bottom < (float)g->height))
        return 0;
    x0 = ps2_func_123350(left);
    x1 = ps2_func_123350(right);
    y0 = ps2_func_123350(top);
    y1 = ps2_func_123350(bottom);
    cx = ps2_func_123350(x);
    cy = ps2_func_123350(y);
    if(m->f48 >= 0 || m->f4A >= 0) {
        const int terrain = *terrain_at(g, cx, cy);
        if(terrain != m->f48 && terrain != m->f4A)
            return 0;
    }
    if(m->f46 >= 0) {
        const int own = m->f48 >= 0 || m->f4A >= 0;
        const int ax0 = own ? cx : x0, ax1 = own ? cx : x1, ay0 = own ? cy : y0;
        const int ay1 = own ? cy : y1;
        int beside = 0;
        for(int col = ax0; col <= ax1; ++col) {
            beside |= ay0 > 0 && *terrain_at(g, col, ay0 - 1) == m->f46;
            beside |= ay1 < g->height - 1 && *terrain_at(g, col, ay1 + 1) == m->f46;
        }
        for(int row = ay0; row <= ay1; ++row) {
            beside |= ax0 > 0 && *terrain_at(g, ax0 - 1, row) == m->f46;
            beside |= ax1 < g->width - 1 && *terrain_at(g, ax1 + 1, row) == m->f46;
        }
        if(!beside)
            return 0;
    }
    baseline = *height_at(g, x0, y1);
    for(int col = x0; col <= x1; ++col)
        for(int row = y0; row <= y1; ++row) {
            const ps2_scn_tile_t *tile = &g->map->tiles[row * g->width + col];
            const int slope = tile->f04;
            if(((m->id == 665 || m->id == 666) && col - x0 != row - y0) ||
               ((m->id == 673 || m->id == 674) && x1 - col != row - y0))
                continue;
            if(tile->terrain >= GENIE_TERRAIN_COST_COUNT || costs[tile->terrain] <= 0.0f)
                return 0;
            if((m->f56 == 1 && slope != 0 && (slope < 5 || slope > 8)) ||
               (m->f56 == 2 && slope != 0) ||
               (m->f56 == 3 && (col == x0 || row == y1) &&
                (tile->elevation < baseline - 1 || tile->elevation > baseline + 1)))
                return 0;
        }
    return (m->f4C <= 0.0f && m->f50 <= 0.0f) || !something_there(g, m, owner, x, y);
}

/* 30FF80: what gives way to the new object. */
static void clear_place(ps2_rms_gen_t *g, const ps2_object_master_t *m, float x, float y) {
    const box_t b = reach(g, x, y, m->size_x, m->size_y);
    if(!(m->size_x > 0.0f || m->size_y > 0.0f))
        return;
    for(int row = b.y0; row <= b.y1; ++row)
        for(int col = b.x0; col <= b.x1; ++col)
            for(int i = g->first[row * g->width + col]; i != NONE; i = g->placed[i].next) {
                placed_t *at = &g->placed[i];
                const ps2_object_master_t *o;
                if(at->id < 0 || at->id == m->id || (o = master_of(g, at->player, at->id)) == NULL)
                    continue;
                if((o->f40 != 0 ||
                    ((m->unit_class == 0x27 || m->unit_class == 0x34) && o->unit_class == 0x1B) ||
                    (o->unit_class == 0xF && o->hitpoints <= 1)) &&
                   fabsf(at->x - x) < o->size_x + m->size_x &&
                   fabsf(at->y - y) < o->size_y + m->size_y)
                    at->id = -1;
            }
}

/* The original vt+A4 of the player, 2DE710; `clears` as its last argument. */
static void create(ps2_rms_gen_t *g, int player, int id, float x, float y, int clears) {
    const ps2_object_master_t *m = master_of(g, player, id);
    placed_t *at;
    int tile;
    if(m == NULL || g->failed)
        return;
    if(clears)
        clear_place(g, m, x, y);
    if(g->placed_count == g->placed_room) {
        const int room = g->placed_room == 0 ? 512 : g->placed_room + g->placed_room / 2;
        placed_t *more = room >= NONE ? NULL : realloc(g->placed, (size_t)room * sizeof *more);
        if(more == NULL) {
            (void)gen_error("no memory for the objects");
            g->failed = 1;
            return;
        }
        g->placed = more;
        g->placed_room = room;
    }
    tile = ps2_func_123350(y) * g->width + ps2_func_123350(x);
    if(tile < 0 || tile >= g->count)
        return;
    at = &g->placed[g->placed_count];
    *at = (placed_t){.x = x, .y = y, .id = (int16_t)id, .player = (uint8_t)player,
                     .next = g->first[tile]};
    g->first[tile] = (uint16_t)g->placed_count++;
    if(m->size_x > g->widest) g->widest = m->size_x;
    if(m->size_y > g->widest) g->widest = m->size_y;
}

/* 1CDF30 over the whole map: what grows on each terrain. */
static int grow_trees(ps2_rms_gen_t *g) {
    enum { FIRST = 0x8C, STRIDE = 0x1A0, IDS = 0x106, DENSITY = 0x142, MODE = 0x17E, COUNT = 0x19C };
    size_t size = 0;
    uint8_t *data = ps2_campaign_load_resource(168, &size);
#define SHORT(at) ((int16_t)((uint16_t)data[at] | (uint16_t)data[(at) + 1] << 8))
    if(data == NULL)
        return gen_error("the terrain records are missing");
    for(int i = 0; i < g->count; ++i) {
        const int x = i % g->width, y = i / g->width;
        const size_t record = FIRST + (size_t)g->map->tiles[i].terrain * STRIDE;
        int count;
        if(record + STRIDE > size)
            continue;
        count = SHORT(record + COUNT);
        for(int k = 0; k < count && k < 30; ++k) {
            const int id = SHORT(record + IDS + (size_t)k * 2);
            const ps2_object_master_t *m = master_of(g, 0, id);
            float px = 0.5f + (float)x, py = 0.5f + (float)y;
            if(m == NULL)
                continue;
            for(int left = SHORT(record + DENSITY + (size_t)k * 2); left > 0; left -= 1000) {
                if(data[record + MODE + (size_t)k] == 0) {
                    px = (float)x + (float)ps2_func_1AAB30() / 32767.0f;
                    py = (float)y + (float)ps2_func_1AAB30() / 32767.0f;
                }
                if((left >= 1000 || ps2_func_1AAB30() * 1000 / 32767 < left) &&
                   can_stand(g, m, 0, px, py))
                    create(g, 0, id, px, py, 0);
            }
        }
    }
#undef SHORT
    free(data);
    return 1;
}

/* 334520: regions joined by their sides, of tiles where the object can be or
 * of the others. `always` is a terrain that counts as open, or -1. */
static void find_zones(ps2_rms_gen_t *g, const ps2_object_master_t *m, int always) {
    const float *costs = g->session->terrain_tables->costs[
        m->terrain_effect_id < 0 || m->terrain_effect_id >= (int)GENIE_TERRAIN_TABLE_COUNT ? 0 :
        m->terrain_effect_id];
    uint32_t open = always >= 0 && always < 32 ? UINT32_C(1) << always : 0;
    int zone = 0;
    for(int i = 0; costs != NULL && i < (int)GENIE_TERRAIN_COST_COUNT; ++i)
        if(costs[i] > 0.0f)
            open |= UINT32_C(1) << i;
    if(g->zone_ready && open == g->zone_open)
        return;
    g->zone_ready = 1;
    g->zone_open = open;
    memset(g->zone, 0xFF, (size_t)g->count);
#define OPEN(n) (open >> (g->map->tiles[n].terrain & 31) & 1)
    for(int i = 0; i < g->count; ++i) {
        const uint32_t kind = OPEN(i);
        int x, y;
        if(g->zone[i] != 0xFF)
            continue;
        if(zone > 0xFE)
            zone = 0;
        g->zone[i] = (uint8_t)zone;
        put_first(g, 0, i); /* a list that nobody uses while objects are placed */
        while(take_first(g, 0, &x, &y)) {
            const int n = y * g->width + x;
            const int to[4] = {x > 0 ? n - 1 : -1, y > 0 ? n - g->width : -1,
                               x < g->width - 1 ? n + 1 : -1,
                               y < g->height - 1 ? n + g->width : -1};
            for(int k = 0; k < 4; ++k)
                if(to[k] >= 0 && g->zone[to[k]] == 0xFF && OPEN(to[k]) == kind) {
                    g->zone[to[k]] = (uint8_t)zone;
                    put_first(g, 0, to[k]);
                }
        }
        ++zone;
    }
#undef OPEN
}

/* 22EF90 */
static int zone_near(const ps2_rms_gen_t *g, int x, int y) {
    if(x < 0) x = 0;
    if(y < 0) y = 0;
    if(x >= g->width) x = g->width - 1;
    if(y >= g->height) y = g->height - 1;
    return g->zone[y * g->width + x];
}

/* 22EDF0: the same zone all around at that distance. */
static int zone_margin(const ps2_rms_gen_t *g, int x, int y, int d) {
    for(int i = 0; d > 0 && i < 8; ++i) {
        const int far = round_tile[i].x != 0 && round_tile[i].y != 0 ? d * 10 / 14 : d;
        if(zone_near(g, x + round_tile[i].x * far, y + round_tile[i].y * far) !=
           zone_near(g, x, y))
            return 0;
    }
    return 1;
}

enum { LIST_PLACES = 1, LIST_GROUP };

/* 22D410: the tiles still free, a part of them in random order. */
static void list_tiles(ps2_rms_gen_t *g, int list, int x, int y, int radius) {
    const box_t b = x < 0 || y < 0 || radius < 0 ?
        (box_t){0, 0, g->width - 1, g->height - 1} : around(g, x, y, radius);
    const int w = b.x1 - b.x0 - 1, h = b.y1 - b.y0 - 1;
    empty_list(g, list);
    for(int row = b.y1; row >= b.y0; --row)
        for(int col = b.x1; col >= b.x0; --col)
            if(g->grid[row * g->width + col] != 0)
                put_first(g, list, row * g->width + col);
    for(int i = 0; w > 1 && h > 1 && i < w * h >> 2; ++i) {
        const int col = b.x0 + draw(w), row = b.y0 + draw(h);
        if(g->grid[row * g->width + col] != 0)
            put_first(g, list, row * g->width + col);
    }
}

/* 22D650 */
static int near_start(const ps2_rms_gen_t *g, const object_t *o, int x, int y) {
    for(int i = 0; i < g->lands; ++i)
        if(abs(x - g->land[i].x) < o->near && abs(y - g->land[i].y) < o->near)
            return 1;
    return 0;
}

/* 22D6E0: other groups stay away, where the object could be at all. */
static void keep_clear(ps2_rms_gen_t *g, const object_t *o, int x, int y) {
    const box_t b = around(g, x, y, o->apart);
    const ps2_object_master_t *m = NULL;
    const float *costs;
    for(int p = 0; p <= g->in.players && m == NULL; ++p)
        m = master_of(g, p, o->id);
    if(m == NULL || m->terrain_effect_id < 0 ||
       m->terrain_effect_id >= (int)GENIE_TERRAIN_TABLE_COUNT ||
       (costs = g->session->terrain_tables->costs[m->terrain_effect_id]) == NULL)
        return;
    for(int row = b.y0; row <= b.y1; ++row)
        for(int col = b.x0; col <= b.x1; ++col) {
            const int terrain = *terrain_at(g, col, row);
            if(terrain < (int)GENIE_TERRAIN_COST_COUNT && costs[terrain] > 0.0f)
                g->grid[row * g->width + col] = 0;
        }
}

static float centre(int tile, float size) {
    return size - (float)ps2_func_123350(size) > 0.0f ? (float)tile + 0.5f : (float)tile;
}

static int group_count(const object_t *o) {
    const int n = o->per_group + draw(o->variance * 2) - o->variance;
    return n < 1 ? 1 : n;
}

static int right_terrain(const ps2_rms_gen_t *g, const object_t *o, int x, int y) {
    return o->terrain < 0 || *terrain_at(g, x, y) == o->terrain;
}

/* 22E690 */
static void loose_group(ps2_rms_gen_t *g, const object_t *o, int player,
                        const ps2_object_master_t *m, int x, int y) {
    int count;
    list_tiles(g, LIST_GROUP, x, y, o->radius);
    count = group_count(o);
    while(count > 0 && take_first(g, LIST_GROUP, &x, &y)) {
        const float px = centre(x, m->size_x), py = centre(y, m->size_y);
        if(!right_terrain(g, o, x, y) || !can_stand(g, m, player, px, py))
            continue;
        create(g, player, o->id, px, py, 1);
        --count;
    }
    empty_list(g, LIST_GROUP);
}

/* 1C84B0: inside the map, and on the middle or the corner of a tile. */
static float settle(float at, float size, int limit) {
    const float last = (float)limit - 1.0e-5f, high = at + size;
    float v = at;
    int tile;
    if(at - size < 0.0f)
        v -= at - size;
    if(last <= high)
        v += last - high;
    tile = ps2_func_123350(v);
    if(size - (float)ps2_func_123350(size) != 0.0f)
        return (float)tile + 0.5f;
    return v - (float)tile > 0.5f ? (float)tile + 1.0f : (float)tile;
}

/* 22E8F0 */
static void tight_group(ps2_rms_gen_t *g, const object_t *o, int player,
                        const ps2_object_master_t *m, int x, int y) {
    static const int8_t go[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    const box_t b = around(g, x, y, o->radius);
    int count;
    empty_list(g, LIST_GROUP);
    put_first(g, LIST_GROUP, y * g->width + x);
    count = group_count(o);
    while(count > 0 && take_first(g, LIST_GROUP, &x, &y)) {
        const float px = settle(centre(x, m->size_x), m->size_x, g->width);
        const float py = settle(centre(y, m->size_y), m->size_y, g->height);
        create(g, player, o->id, px, py, 1);
        g->grid[y * g->width + x] = 0;
        --count;
        for(int k = 0; k < 4; ++k) {
            const int nx = x + go[k][0], ny = y + go[k][1];
            if(nx >= b.x0 && nx <= b.x1 && ny >= b.y0 && ny <= b.y1 &&
               can_stand(g, m, player, px + (float)go[k][0], py + (float)go[k][1]))
                put_sorted(g, LIST_GROUP, nx, ny, (float)ps2_func_1AAB30());
        }
    }
    empty_list(g, LIST_GROUP);
}

/* 22DCC0 and 22D930: anywhere, or away from the starts. */
static void place_anywhere(ps2_rms_gen_t *g, const object_t *o) {
    const int player = o->owner < 0 ? 0 : o->owner;
    const ps2_object_master_t *m = master_of(g, player, o->id);
    int left = o->groups, x, y;
    if(m == NULL)
        return;
    find_zones(g, m, -1);
    list_tiles(g, LIST_PLACES, -1, -1, -1);
    while(left > 0 && take_first(g, LIST_PLACES, &x, &y)) {
        float px, py;
        if(!right_terrain(g, o, x, y) || (o->land == -2 && near_start(g, o, x, y)) ||
           !zone_margin(g, x, y, o->zone_margin))
            continue;
        px = centre(x, m->size_x);
        py = centre(y, m->size_y);
        if(!can_stand(g, m, player, px, py))
            continue;
        remove_box(g, around(g, x, y, o->apart)); /* 22D840 */
        remove_box(g, around(g, x, y, o->apart_once));
        if(o->grouping == 2)
            tight_group(g, o, player, m, x, y);
        else if(o->grouping == 1)
            loose_group(g, o, player, m, x, y);
        else
            create(g, player, o->id, px, py, 1);
        keep_clear(g, o, x, y);
        --left;
    }
    empty_list(g, LIST_PLACES);
}

/* ---- 22EFE0: walls around every player. ---- */

static int wall_edges(const void *context, int x, int y) { /* 1D29F0 */
    const ps2_rms_gen_t *g = context;
    const int n = y * g->width + x;
    if(!g->open[n])
        return 0;
    return (y > 0 && g->open[n - g->width] ? 1 : 0) | (x > 0 && g->open[n - 1] ? 2 : 0) |
           (x < g->width - 1 && g->open[n + 1] ? 4 : 0) |
           (y < g->height - 1 && g->open[n + g->width] ? 8 : 0);
}

static int wall_mine(const void *context, int x, int y) { /* 1D5A30 */
    const ps2_rms_gen_t *g = context;
    for(int i = g->first[y * g->width + x]; i != NONE; i = g->placed[i].next) {
        const ps2_object_master_t *o = master_of(g, g->placed[i].player, g->placed[i].id);
        if(o != NULL && (o->unit_class == 8 || o->unit_class == 0x20))
            return 1;
    }
    return 0;
}

/* 1D4E70 once for all the players. */
static int find_walls(ps2_rms_gen_t *g, const object_t *o) {
    const ps2_object_master_t *villager = master_of(g, 0, 83);
    ps2_walls_view_t view = {.map = g->map, .players = g->in.players + 1, .edges = wall_edges,
                             .mine = wall_mine, .context = g,
                             .cost_count = GENIE_TERRAIN_COST_COUNT};
    int result = 1;
    g->walls_ready = 1;
    if(villager == NULL || villager->terrain_effect_id < 0 ||
       villager->terrain_effect_id >= (int)GENIE_TERRAIN_TABLE_COUNT ||
       (view.costs = g->session->terrain_tables->costs[villager->terrain_effect_id]) == NULL)
        return gen_error("nobody to walk along the walls");
    if((g->open = malloc((size_t)g->count)) == NULL)
        return gen_error("no memory for the walls");
    for(int i = 0; i < g->count; ++i)
        g->open[i] = g->map->tiles[i].terrain < GENIE_TERRAIN_COST_COUNT &&
                     view.costs[g->map->tiles[i].terrain] > 0.0f;
    for(int i = 0; i < g->placed_count; ++i) { /* 1EDA80 */
        const placed_t *at = &g->placed[i];
        const ps2_object_master_t *m = master_of(g, at->player, at->id);
        box_t b;
        if(m == NULL)
            continue;
        if(at->player > 0 && (m->id == 109 || (view.town[at->player][0] == 0 &&
                                              view.town[at->player][1] == 0))) {
            view.town[at->player][0] = (int16_t)ps2_func_123350(at->x);
            view.town[at->player][1] = (int16_t)ps2_func_123350(at->y);
        }
        if(m->obstruction_kind == 0 || m->obstruction_kind > 2 || m->obstruction_category == 0 ||
           !(m->size_z > 0.0f))
            continue;
        b = (box_t){ps2_func_123350(at->x - m->size_x), ps2_func_123350(at->y - m->size_y),
                    ps2_func_123350(at->x + m->size_x - 0.001f),
                    ps2_func_123350(at->y + m->size_y - 0.001f)};
        for(int row = b.y0 < 0 ? 0 : b.y0; row <= b.y1 && row < g->height; ++row)
            for(int col = b.x0 < 0 ? 0 : b.x0; col <= b.x1 && col < g->width; ++col)
                g->open[row * g->width + col] = 0;
    }
    for(int p = 1; p <= g->in.players; ++p)
        for(int q = 1; q <= g->in.players; ++q)
            if(!allied(g, p, q))
                view.enemies[p] |= (uint8_t)(1u << (q - 1));
    for(int p = 1; p <= g->in.players && result > 0; ++p) {
        if((g->wall[p] = malloc(WALL_ROOM * sizeof *g->wall[p])) == NULL)
            result = gen_error("no memory for the walls");
        else if((g->walls[p] = ps2_walls_find(&view, o->near, o->far, p, g->wall[p],
                                              WALL_ROOM)) < 0)
            result = -1;
        else if(g->walls[p] > WALL_ROOM) {
            (void)gen_error("a wall has too many pieces");
            g->walls[p] = WALL_ROOM;
        }
    }
    free(g->open);
    g->open = NULL;
    return result;
}

static int towards(int from, int to) {
    return from < to ? 1 : from > to ? -1 : 0;
}

static void place_walls(ps2_rms_gen_t *g, const object_t *o, int player) {
    uint8_t gate[4] = {0};
    if(!g->walls_ready && find_walls(g, o) < 0) {
        g->failed = 1;
        return;
    }
    for(int i = 0; player > 0 && i < g->walls[player]; ++i) {
        const ps2_ai_wall_segment_t *s = &g->wall[player][i];
        int x = s->x1, y = s->y1, length = 1, kind, id;
        float px = (float)(s->x1 + ((s->x2 - s->x1) >> 1));
        float py = (float)(s->y1 + ((s->y2 - s->y1) >> 1));
        if(s->natural)
            continue;
        create(g, player, o->id, (float)x + 0.5f, (float)y + 0.5f, 1);
        for(; x != s->x2 || y != s->y2; ++length) {
            x += towards(x, s->x2);
            y += towards(y, s->y2);
            create(g, player, o->id, (float)x + 0.5f, (float)y + 0.5f, 1);
        }
        if(length <= 3)
            continue;
        if(s->y2 < s->y1) {
            kind = 0;
            id = 0x29B;
            px += 1.0f;
            py = (float)(s->y2 + ((s->y1 - s->y2) >> 1)) + 1.0f;
        } else if(s->x1 < s->x2 && s->y1 < s->y2) {
            kind = 1;
            id = 0x293;
        } else if(s->x1 < s->x2) {
            kind = 2;
            id = 0x40;
            py += 0.5f;
        } else {
            kind = 3;
            id = 0x58;
            px += 0.5f;
        }
        if(!gate[kind]) {
            gate[kind] = 1;
            create(g, player, id, px, py, 1);
        }
    }
}

/* 22E030: at a distance from one land. */
static void place_at_land(ps2_rms_gen_t *g, const object_t *o, const land_t *land) {
    const int player = o->owner >= 0 ? o->owner : land->player > 0 ? land->player : 0;
    const ps2_object_civ_t *civ = g->session->player_civ[player];
    const ps2_object_master_t *m = master_of(g, player, o->id);
    int left = o->groups, x0 = land->x - o->near, y0 = land->y - o->near;
    int x1 = land->x + o->near, y1 = land->y + o->near, zone, x, y;
    if(m == NULL)
        return;
    if(m->unit_class == 0x1B) {
        place_walls(g, o, player);
        return;
    }
    if(x0 < 0) x0 = 0;
    if(y0 < 0) y0 = 0;
    if(x1 >= g->width) x1 = g->width - 1;
    if(y1 >= g->height) y1 = g->height - 1;
    find_zones(g, m, *terrain_at(g, land->x, land->y));
    list_tiles(g, LIST_PLACES, land->x, land->y, o->far);
    zone = zone_near(g, land->x, land->y);
    if(o->id == 83 && left == 1 && civ->resources != NULL)
        left = ps2_func_123350(civ->resources[84]);
    while(left > 0 && take_first(g, LIST_PLACES, &x, &y)) {
        float px, py;
        if(near_start(g, o, x, y) || zone != zone_near(g, x, y) ||
           !zone_margin(g, x, y, o->zone_margin) || !right_terrain(g, o, x, y) ||
           (x > x0 && x < x1 && y > y0 && y < y1))
            continue;
        px = centre(x, m->size_x);
        py = centre(y, m->size_y);
        remove_box(g, around(g, x, y, o->apart)); /* 22D840 */
        if(can_stand(g, m, player, px, py)) {
            remove_box(g, around(g, x, y, o->apart_once));
            if(o->grouping == 2)
                tight_group(g, o, player, m, x, y);
            else if(o->grouping == 1)
                loose_group(g, o, player, m, x, y);
            else {
                int id = o->id;
                if(id == 109 && civ->resources != NULL && civ->resources[82] > 0.0f && player == 1)
                    id = 444;
                if(id == 83 && ps2_func_1AAB30() > 0x3FFF)
                    id = 293;
                create(g, player, id, px, py, 1);
            }
            --left;
        } else if(o->grouping == 0 && *head(g, LIST_PLACES) == NONE && m->id != 50)
            create(g, player, o->id, px, py, 1); /* the last place, good or not */
        keep_clear(g, o, x, y);
    }
    empty_list(g, LIST_PLACES);
}

/* 22D2B0 */
static void place_object(ps2_rms_gen_t *g, object_t *o) {
    if(o->scaling == 1)
        o->groups = o->groups * g->width * g->height / 10000;
    else if(o->scaling == 2)
        o->groups *= g->in.players;
    if(o->scaling != 0 && o->groups < 1)
        o->groups = 1;
    if(o->land < 0) {
        place_anywhere(g, o);
        return;
    }
    for(int i = 0; i < g->lands; ++i)
        if(g->land[i].id == o->land)
            place_at_land(g, o, &g->land[i]);
}

/* The units of the session, in the order they were made. */
static int give_units(ps2_rms_gen_t *g, ps2_campaign_session_t *session) {
    ps2_scn_world_t *world = session->world;
    int count[PS2_SCN_MAX_PLAYERS] = {0};
    for(int i = 0; i < g->placed_count; ++i)
        count[g->placed[i].player] += g->placed[i].id >= 0;
    for(int p = 0; p <= g->in.players; ++p) {
        ps2_scn_player_t *sp = &world->player[p];
        if(count[p] == 0)
            continue;
        if((sp->units = calloc((size_t)count[p], sizeof *sp->units)) == NULL)
            return gen_error("no memory for the units");
        sp->unit_count = 0;
    }
    for(int i = 0; i < g->placed_count; ++i) {
        const placed_t *at = &g->placed[i];
        ps2_scn_player_t *sp = &world->player[at->player];
        if(at->id < 0)
            continue;
        if(at->player > 0 && (sp->unit_count == 0 || at->id == 109)) { /* 2E08C0 */
            sp->view_x = at->x;
            sp->view_y = at->y;
        }
        sp->units[sp->unit_count++] = (ps2_scn_unit_t){
            .x = at->x, .y = at->y, .id = world->next_object_id++, .type = at->id, .state = 2,
            .garrison = -1, .angle = (float)at->frame};
    }
    return 1;
}

int ps2_rms_gen_objects(ps2_rms_gen_t *g, ps2_campaign_session_t *session) {
    ps2_object_master_t *forage;
    int result;
    if(g == NULL || g->map == NULL || session == NULL || session->terrain_tables == NULL ||
       session->player_civ[0] == NULL)
        return gen_error("the map has nobody to give objects to");
    g->session = session;
    g->zone = malloc((size_t)g->count);
    g->first = malloc((size_t)g->count * sizeof *g->first);
    if(start_work(g) < 0 || g->zone == NULL || g->first == NULL)
        result = gen_error("no memory for the objects");
    else {
        memset(g->first, 0xFF, (size_t)g->count * sizeof *g->first);
        memset(g->grid, 1, (size_t)g->count);
        for(int i = 0; i < g->cliffs; ++i) { /* they stood before anything grew */
            const cliff_t *c = &g->cliff[i];
            const int before = g->placed_count;
            if(c->id < 0)
                continue;
            create(g, 0, c->id, c->x, c->y, 0);
            if(g->placed_count > before)
                g->placed[before].frame = c->frame;
        }
        result = grow_trees(g);
        for(int i = 0; result > 0 && i < g->objects && !g->failed; ++i)
            place_object(g, &g->object[i]);
        if(g->failed)
            result = -1;
    }
    end_work(g);
    if(result > 0)
        result = give_units(g, session);
    /* 1C7860 leaves this height in the master of whoever asked for a place. */
    forage = ps2_object_master_table_entry(&session->civilizations[0]->masters, 59);
    if(result > 0 && forage != NULL)
        forage->size_z = 1.0f;
    return result;
}

void ps2_rms_gen_release(ps2_rms_gen_t *g) {
    if(g == NULL)
        return;
    end_work(g);
    for(int p = 0; p < PS2_SCN_MAX_PLAYERS; ++p)
        free(g->wall[p]);
    free(g->open);
    free(g->zone);
    free(g->first);
    free(g->placed);
    free(g->road);
    free(g->cliff);
    free(g);
}
