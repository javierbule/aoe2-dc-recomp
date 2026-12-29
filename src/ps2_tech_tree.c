#include "ps2_tech_tree.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "genie_data.h"
#include "ps2_technology.h"

/* Reads the tree of entry 164 (1F761D0), marks what the civilization lacks
 * (1F76D80, 1F77270), gives every node its column and row (1F776B0, 1F6A4F0,
 * 1F6B250) and its place on the drawing (1F6E5C0, 1F6EAE0). */

enum { AGES = 5, ROWS = 5, MAX_COLUMNS = 96, FAR = 0x100, NO = 3, YES = 5 };
enum { T_AGE, T_BUILDING, T_UNIT, T_TECH, T_KINDS };  /* kinds inside the entry */
enum { CELL_SKIP = 6 };                               /* a line passes over it */

typedef struct { const uint8_t *data; uint8_t count; } list_t;
typedef struct {
    int16_t id, building;
    uint8_t state, mode, row, placed;
    list_t buildings, units, techs;   /* what it leads to */
    uint8_t need_count;
    const uint8_t *needs;             /* ten ids, then ten kinds */
    uint8_t columns[AGES];            /* +82 */
} item_t;
typedef struct {
    int16_t id, from;                 /* +18, +2D4 */
    uint8_t kind, linked, from_age, from_row; /* +E0, +270, +338, +39C */
} cell_t;
typedef struct {
    int16_t building;                 /* id */
    uint8_t primary;                  /* +14: the building is drawn here */
    int x, nodes_x;
    cell_t cells[AGES][ROWS];
} column_t;
typedef struct {
    int civ, count[T_KINDS], column_count, tops[AGES + 1];
    item_t *items[T_KINDS];
    column_t *columns;
} work_t;

static int tree_error(const char *text) {
    fprintf(stderr, "ps2_tech_tree: %s\n", text);
    return -1;
}

static int le32(const uint8_t *p) {
    return (int)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
                 (uint32_t)p[3] << 24);
}

static int le16(const uint8_t *p) {
    return (int16_t)(p[0] | p[1] << 8);
}

/* --- entry 164 ----------------------------------------------------------- */

typedef struct { const uint8_t *at; size_t left; int bad; } reader_t;

static const uint8_t *take(reader_t *r, size_t n) {
    static const uint8_t zero[84];
    const uint8_t *p = r->at;
    if(n > r->left) {
        r->bad = 1;
        return zero;
    }
    r->at += n;
    r->left -= n;
    return p;
}

static int take_int(reader_t *r) {
    return le32(take(r, 4));
}

static list_t take_list(reader_t *r) {
    list_t list;
    list.count = *take(r, 1);
    list.data = r->at;
    if(r->left < 4u * list.count)
        r->bad = 1;
    else
        (void)take(r, 0), r->at += 4u * list.count, r->left -= 4u * list.count;
    return list;
}

static void take_needs(reader_t *r, item_t *item) {
    const uint8_t *p = take(r, 84);
    item->need_count = p[0] > 10 ? 10 : p[0];
    item->needs = p + 4;
}

static int read_entry(work_t *w, const uint8_t *data, size_t size) {
    reader_t r = {data, size, 0};
    for(int kind = 0; kind < T_KINDS; ++kind)
        w->count[kind] = *take(&r, 1);
    (void)take_int(&r);
    for(int kind = 0; kind < T_KINDS; ++kind) {
        w->items[kind] = calloc((size_t)w->count[kind] + 1, sizeof(item_t));
        if(w->items[kind] == NULL)
            return tree_error("not enough memory for the tree");
    }
    for(int kind = 0; kind < T_KINDS && !r.bad; ++kind)
        for(int i = 0; i < w->count[kind] && !r.bad; ++i) {
            item_t *item = &w->items[kind][i];
            item->id = (int16_t)take_int(&r);
            item->state = *take(&r, 1);
            item->building = -1;
            if(kind == T_UNIT) {
                item->building = (int16_t)take_int(&r);
                take_needs(&r, item);
                (void)take_int(&r);
                item->units = take_list(&r);
                (void)take(&r, 8);
                item->mode = (uint8_t)take_int(&r);
                (void)take_int(&r);
                continue;
            }
            if(kind == T_TECH)
                item->building = (int16_t)take_int(&r);
            item->buildings = take_list(&r);
            item->units = take_list(&r);
            item->techs = take_list(&r);
            take_needs(&r, item);
            (void)take(&r, kind == T_AGE ? 22 : kind == T_BUILDING ? 11 : 8);
            item->mode = (uint8_t)take_int(&r);
            if(kind == T_BUILDING)
                (void)take_int(&r);
        }
    if(r.bad || r.left != 0)
        return tree_error("entry 164 is not the expected one");
    return 0;
}

/* --- searches (1F78BD0..1F78F00) ------------------------------------------ */

static item_t *find(const work_t *w, int kind, int id) {
    for(int i = 0; i < w->count[kind]; ++i)
        if(w->items[kind][i].id == id)
            return &w->items[kind][i];
    return NULL;
}

static item_t *listed(const work_t *w, int kind, const list_t *list, int i) {
    return i < list->count ? find(w, kind, le32(list->data + 4 * i)) : NULL;
}

static int need_id(const item_t *item, int i) { return le32(item->needs + 4 * i); }
static int need_kind(const item_t *item, int i) { return le32(item->needs + 40 + 4 * i); }

static int need_of(const item_t *item, int kind) {
    for(int i = 0; i < item->need_count; ++i)
        if(need_kind(item, i) == kind)
            return need_id(item, i);
    return -1;
}

static int age_of(const item_t *item) { return need_of(item, T_AGE); }

/* 1F6FE30 */
static int age_index(const work_t *w, int id) {
    for(int i = 0; i < w->count[T_AGE] && i < AGES; ++i)
        if(w->items[T_AGE][i].id == id)
            return i;
    return -1;
}

static const list_t *next_of(const item_t *item, int kind) {
    return kind == T_BUILDING ? &item->buildings : kind == T_UNIT ? &item->units : &item->techs;
}

/* --- what the civilization lacks (1F76D80) -------------------------------- */

typedef struct {
    ps2_technology_definition_t *techs;
    ps2_technology_effect_record_t *effects;
    ps2_technology_command_t *commands;
    int16_t tech_count;
    int32_t effect_count;
} rules_t;

static void set_state(work_t *w, int kind, int id, int state) {
    item_t *item = find(w, kind, id);
    if(item != NULL)
        item->state = (uint8_t)state;
}

static const ps2_technology_effect_record_t *effect_of(const rules_t *rules, int id) {
    return id >= 0 && id < rules->effect_count ? &rules->effects[id] : NULL;
}

/* Units that the effect of a technology would give. */
static void mark_effect(work_t *w, const ps2_technology_effect_record_t *effect, int state) {
    for(int i = 0; effect != NULL && i < effect->count; ++i) {
        const ps2_technology_command_t *c = &effect->commands[i];
        if(c->opcode == 3)
            set_state(w, T_UNIT, c->unit_class, NO);
        else if(c->opcode == 2)
            set_state(w, T_UNIT, c->unit, state);
    }
}

static int mark_civ(work_t *w, const rules_t *rules, int tree_effect) {
    const ps2_technology_effect_record_t *effect = effect_of(rules, tree_effect);
    int last = 0;
    if(effect == NULL)
        return tree_error("the civilization has no tree effect");
    for(int i = 0; i < effect->count; ++i) {
        const ps2_technology_command_t *c = &effect->commands[i];
        if(c->opcode == 102) {
            const int tech = (int)c->value;
            if(tech < 0 || tech >= rules->tech_count)
                continue;
            set_state(w, T_TECH, tech, NO);
            mark_effect(w, effect_of(rules, le16(rules->techs[tech].bytes + 0x22)), NO);
        } else if(c->opcode == 2) {
            last = c->unit_class;
            set_state(w, T_BUILDING, c->unit, last == 1 ? 2 : NO);
            set_state(w, T_UNIT, c->unit, last == 1 ? 2 : NO);
        }
    }
    for(int i = 0; i < rules->tech_count; ++i) { /* the units of the others */
        const int civ = le16(rules->techs[i].bytes + 0x12);
        if(civ > 0 && civ != w->civ)
            mark_effect(w, effect_of(rules, le16(rules->techs[i].bytes + 0x22)),
                        last == 1 ? 2 : NO);
    }
    for(int kind = T_BUILDING; kind < T_KINDS; ++kind) /* 1F77270 */
        for(int i = 0; i < w->count[kind]; ++i) {
            item_t *item = &w->items[kind][i];
            for(int k = 0; k < item->need_count; ++k) {
                const int needed = need_kind(item, k);
                const item_t *need = needed >= 0 && needed < T_KINDS
                    ? find(w, needed, need_id(item, k)) : NULL;
                if(need != NULL && need->state == NO) {
                    item->state = NO;
                    break;
                }
            }
        }
    if(w->civ == 3) {
        set_state(w, T_BUILDING, 0x75, NO);
        set_state(w, T_BUILDING, 0x1E7, NO);
    }
    for(int kind = 0; kind < T_KINDS; ++kind) /* 1F77800(5, 3) */
        for(int i = 0; i < w->count[kind]; ++i)
            if(w->items[kind][i].state != NO)
                w->items[kind][i].state = YES;
    if(w->civ == 4) /* 1F6CB30 without a player */
        set_state(w, T_UNIT, 5, YES);
    return 0;
}

/* --- rows and columns (1F776B0, 1F771D0) ----------------------------------- */

/* Another node of the same kind, age and building comes before it. */
static int follows(const work_t *w, const item_t *item, int kind, int age) {
    for(int i = 0; i < item->need_count; ++i)
        if(need_kind(item, i) == kind) {
            const item_t *need = find(w, kind, need_id(item, i));
            if(need != NULL && age_of(need) == age &&
               (kind == T_BUILDING || need->building == item->building))
                return 1;
        }
    return 0;
}

static void follow_rows(work_t *w, item_t *item, int kind, int age, int row, int depth) {
    if(item == NULL || item->row != 0 || age_of(item) != age || depth > 16)
        return;
    item->row = (uint8_t)row;
    for(int i = 0; i < next_of(item, kind)->count; ++i)
        follow_rows(w, listed(w, kind, next_of(item, kind), i), kind, age, row + 1, depth + 1);
}

static void set_rows(work_t *w) {
    for(int a = 0; a < w->count[T_AGE]; ++a) {
        const item_t *age = &w->items[T_AGE][a];
        for(int kind = T_BUILDING; kind < T_KINDS; ++kind)
            for(int i = 0; i < next_of(age, kind)->count; ++i) {
                item_t *item = listed(w, kind, next_of(age, kind), i);
                if(item == NULL || item->row != 0 || follows(w, item, kind, age->id))
                    continue;
                item->row = 1;
                for(int k = 0; k < next_of(item, kind)->count; ++k) {
                    item_t *next = listed(w, kind, next_of(item, kind), k);
                    if(next != NULL && (kind == T_BUILDING || next->building == item->building))
                        follow_rows(w, next, kind, age->id, 2, 0);
                }
            }
    }
}

/* 1F78780: columns that a building needs in each age. */
static void set_columns(work_t *w) {
    for(int b = 0; b < w->count[T_BUILDING]; ++b) {
        item_t *building = &w->items[T_BUILDING][b];
        building->mode = building->units.count == 0 && building->techs.count == 0 &&
                         building->buildings.count == 0 ? 6 : 5;
        for(int a = 0; a < w->count[T_AGE] && a < AGES; ++a)
            for(int kind = T_UNIT; kind < T_KINDS; ++kind)
                for(int i = 0; i < next_of(building, kind)->count; ++i) {
                    const item_t *item = listed(w, kind, next_of(building, kind), i);
                    const int age = w->items[T_AGE][a].id;
                    int same = 0;
                    if(item == NULL || age_of(item) != age)
                        continue;
                    for(int k = 0; k < item->need_count; ++k)
                        if(need_kind(item, k) == kind) {
                            const item_t *need = find(w, kind, need_id(item, k));
                            if(need != NULL && age_of(need) == age &&
                               need->building == building->id)
                                same = 1;
                        }
                    if(!same)
                        ++building->columns[a];
                }
        for(int kind = T_UNIT; kind < T_KINDS; ++kind) /* lines over an age */
            for(int i = 0; i < next_of(building, kind)->count; ++i) {
                const item_t *item = listed(w, kind, next_of(building, kind), i);
                const item_t *next = item != NULL ? listed(w, kind, next_of(item, kind), 0) : NULL;
                if(next != NULL && age_of(item) > 0)
                    for(int age = age_of(item); age_of(next) > age + 1; ++age)
                        if(age < AGES)
                            ++building->columns[age];
            }
    }
}

/* 1F6F2E0, 1F78370 */
static int columns_of(const work_t *w, const item_t *building) {
    int most = 1;
    if(building->id == 0x52)
        return 6;
    if(building->id == 0x2D)
        return w->civ == 0xB ? 7 : 6;
    for(int a = 0; a < AGES; ++a)
        if(building->columns[a] > most)
            most = building->columns[a];
    return most;
}

/* 1F6A4F0. The first ten are built first but the rest goes before them. */
static int make_columns(work_t *w) {
    static const int16_t order[] = {
        0x57, 0xC, 0x65, 0x114, 0x2D, 0xC7, 0x256, 0x4F, 0xEA, 0xEB, 0xEC, 0x48, 0x1E7, 0x75, 0x9B,
        0x68, 0x52, 0x46, 0x6D, 0x26D, 0x31, 0x67, 0xD1, 0x248, 0x232, 0x54, 0x44, 0x32};
    w->columns = calloc(MAX_COLUMNS, sizeof(*w->columns));
    if(w->columns == NULL)
        return tree_error("not enough memory for the columns");
    for(size_t i = 0; i < sizeof order / sizeof order[0]; ++i) {
        item_t *building = find(w, T_BUILDING, order[i]);
        int n, primary;
        if(building == NULL || age_index(w, age_of(building)) < 0)
            continue;
        if(i >= 6 && i <= 14)
            building->mode = 6;
        if(building->id == 0xEC)
            building->row = 2;
        n = columns_of(w, building);
        primary = n - (n >> 1) - 1; /* 1F6F450 */
        for(int k = 0; k < n; ++k) {
            column_t *c;
            if(w->column_count == MAX_COLUMNS)
                return tree_error("too many columns");
            c = &w->columns[w->column_count++];
            c->building = building->id;
            c->primary = k == (primary < 0 ? 0 : primary);
            for(int a = 0; a < AGES; ++a)
                for(int row = 0; row < ROWS; ++row)
                    c->cells[a][row].id = c->cells[a][row].from = -1;
        }
    }
    return w->column_count > 0 ? 0 : tree_error("the tree has no buildings");
}

/* 1F70AC0 techs, 1F70D50 units: the line has a free place in the column. */
static int fits(const work_t *w, int kind, int row, int column, const item_t *building,
                const item_t *item) {
    const int age = age_index(w, age_of(item));
    const list_t *next = next_of(item, kind);
    if(row < 0 || row >= ROWS || age < 0 || column >= w->column_count ||
       w->columns[column].building != building->id)
        return 0;
    for(int i = 0; i < next->count; ++i) {
        const item_t *after = listed(w, kind, next, i);
        if(after != NULL && after->building == building->id) /* only the last one counts */
            return age_index(w, age_of(after)) < 0
                ? w->columns[column].cells[age][row].kind == 0
                : fits(w, kind, age_of(after) == age_of(item) ? row + 1 : 0, column, building, after);
    }
    return w->columns[column].cells[age][row].kind == 0;
}

typedef struct { int age, row, id; } from_t;

/* 1F6FEA0 units, 1F704A0 techs: puts a node and the line of its improvements.
 * into -1 looks for a column from first to last. */
static void place(work_t *w, int kind, from_t from, int row, int first, int last, int into,
                  const item_t *building, item_t *item) {
    const int age = age_index(w, age_of(item));
    const list_t *next = next_of(item, kind);
    cell_t *cell = NULL;
    int branch = 0;
    if(row < 0 || row >= ROWS || age < 0 || first < 0 || first >= w->column_count ||
       w->columns[first].building != building->id || item->placed)
        return;
    if(into < 0) {
        for(into = first; into < w->column_count; ++into) {
            cell = &w->columns[into].cells[age][row];
            if(cell->id < 1 && cell->kind == 0) {
                *cell = (cell_t){.id = item->id, .from = -1, .kind = (uint8_t)kind};
                item->placed = 1;
                break;
            }
            if(into == last)
                break;
        }
        if(into >= w->column_count)
            return;
    } else {
        cell = &w->columns[into].cells[age][row];
        if(cell->id < 1) {
            *cell = (cell_t){.id = item->id, .from = (int16_t)from.id, .kind = (uint8_t)kind,
                             .linked = 1, .from_age = (uint8_t)from.age,
                             .from_row = (uint8_t)from.row};
            item->placed = 1;
            for(int a = from.age + 1; a < age; ++a)
                for(int i = 0; i < ROWS; ++i)
                    w->columns[into].cells[a][i].kind = CELL_SKIP;
        }
    }
    for(int i = 0; i < next->count; ++i) {
        item_t *after = listed(w, kind, next, i);
        const int far_techs = kind == T_TECH && item->id >= 0x65 && item->id <= 0x68;
        int same;
        if(after == NULL || after->building != building->id || age_index(w, age_of(after)) < 0 ||
           (far_techs && (after->id < 0x65 || after->id > 0x68)))
            continue;
        same = age_of(after) == age_of(item);
        if(!branch) {
            w->columns[into].cells[age][row].linked = 1;
            place(w, kind, (from_t){age, row, item->id}, same ? row + 1 : 0, first, last, into,
                  building, after);
            branch = 1;
        } else if(first != last && last >= 0)
            place(w, kind, (from_t){age, row, item->id}, same ? row + 1 : 0, first + 1, last, -1,
                  building, after);
    }
}

/* 1F6B250 */
static void fill_columns(work_t *w) {
    static const struct { int16_t building; uint8_t column, kind; int16_t id; } fixed[] = {
        {0x54, 0, T_TECH, 0x13}, {0x54, 0, T_TECH, 0xF}, {0x54, 1, T_TECH, 0x17},
        {0x54, 2, T_UNIT, 0x80}, {0x248, 0, T_TECH, 0x116}, {0x248, 1, T_TECH, 0x37},
        {0x31, 0, T_UNIT, 0x118}, {0x31, 1, T_UNIT, 0x23}, {0x31, 2, T_UNIT, 0x117},
        {0x68, 0, T_TECH, 0x13C}, {0x68, 0, T_TECH, 0xE6}, {0x68, 1, T_TECH, 0xFC},
        {0x68, 1, T_TECH, 0xE9}, {0x68, 2, T_TECH, 0xE7}, {0x68, 2, T_TECH, 0x2D},
        {0x68, 3, T_TECH, 0x13F}, {0x68, 4, T_UNIT, 0x7D}, {0x2D, 0, T_UNIT, 0xD},
        {0x2D, 0, T_UNIT, 0x11}, {0x2D, 0, T_UNIT, 0x211}, {0x2D, 1, T_UNIT, 0x221},
        {0x2D, 1, T_UNIT, 0x20F}, {0x2D, 2, T_UNIT, 0x21B}, {0x2D, 3, T_UNIT, 0xFA},
        {0x65, 0, T_UNIT, 0x149}, {0x65, 1, T_UNIT, 0x26}, {0x65, 2, T_UNIT, 0x1C0}};
    const from_t none = {0, 0, -1};
    for(int first = 0, last; first < w->column_count; first = last + 1) {
        const item_t *building = find(w, T_BUILDING, w->columns[first].building);
        int limit;
        for(last = first; last + 1 < w->column_count &&
                          w->columns[last + 1].building == building->id; ++last)
            continue;
        limit = last + 1 < w->column_count ? last : -1; /* the last building has no limit */
        for(size_t i = 0; limit >= 0 && i < sizeof fixed / sizeof fixed[0]; ++i) {
            item_t *item = fixed[i].building == building->id
                ? find(w, fixed[i].kind, fixed[i].id) : NULL;
            if(item != NULL && (item->id != 0xFA || w->civ == 0xB) &&
               fits(w, fixed[i].kind, 0, first + fixed[i].column, building, item))
                place(w, fixed[i].kind, none, 0, first + fixed[i].column, limit, -1, building, item);
        }
        for(int column = first; column <= last; ++column)
            for(int a = 0; a < w->count[T_AGE]; ++a)
                for(int kind = T_UNIT; kind < T_KINDS; ++kind)
                    for(int i = 0; i < next_of(building, kind)->count; ++i) {
                        item_t *item = listed(w, kind, next_of(building, kind), i);
                        int inside = 0;
                        if(item == NULL || item->placed || age_of(item) != w->items[T_AGE][a].id)
                            continue;
                        if(kind == T_TECH && item->id >= 0x66 && item->id <= 0x68)
                            continue;
                        /* The castle has a unit of its own; two ships are of one civilization. */
                        if(limit >= 0 && kind == T_UNIT &&
                           ((building->id == 0x52 && item->state == NO && item->id != 0x14B) ||
                            (building->id == 0x2D && (item->id == 0xFA || item->id == 0x215) &&
                             w->civ != 0xB)))
                            continue;
                        for(int k = 0; k < item->need_count; ++k)
                            if(need_kind(item, k) == kind) {
                                const item_t *need = find(w, kind, need_id(item, k));
                                if(need != NULL && need->building == item->building)
                                    inside = 1;
                            }
                        if(!inside && fits(w, kind, 0, column, building, item))
                            place(w, kind, none, 0, column, limit, -1, building, item);
                    }
    }
}

/* --- places on the drawing (1F6E5C0, 1F6EAE0) ------------------------------ */

static int first_cell(const column_t *c, int *age, int *row) {
    for(*age = 0; *age < AGES; ++*age)
        for(*row = 0; *row < ROWS; ++*row)
            if(c->cells[*age][*row].kind == T_UNIT || c->cells[*age][*row].kind == T_TECH)
                return 1;
    return 0;
}

static int cell_y(const work_t *w, const column_t *c, int age, int row) {
    enum { STEP = PS2_TECH_TREE_CELL + 9 };
    const item_t *building = find(w, T_BUILDING, c->building);
    const item_t *item = find(w, c->cells[age][row].kind, c->cells[age][row].id);
    const int above = age_index(w, age_of(building)) == age ? building->row * STEP : 0;
    return above + (item->row - 1) * STEP + 3 + w->tops[age];
}

/* Buildings that share the last place of another one. */
static void join(work_t *w, int from, int to, int *width) {
    int a = -1, b = -1, shift;
    for(int i = 0; i < w->column_count && (a < 0 || b < 0); ++i) {
        if(w->columns[i].building == from)
            a = i;
        if(w->columns[i].building == to)
            b = i;
    }
    if(a < 0 || b < 0 || (shift = w->columns[b].x - w->columns[a].x) <= 0)
        return;
    for(int i = a; i <= b; ++i)
        w->columns[i].x = w->columns[a].x;
    for(int i = b + 1; i < w->column_count; ++i) {
        w->columns[i].x -= shift;
        w->columns[i].nodes_x -= shift;
    }
    *width += 10 - shift;
}

static int set_places(work_t *w) {
    enum { STEP = PS2_TECH_TREE_CELL + 9, WIDE = PS2_TECH_TREE_CELL + 26 };
    int gap = 10, width;
    w->tops[0] = 0x26;
    for(int a = 0; a < AGES; ++a) { /* 1F6FAE0 */
        int most = 0;
        for(int i = 0; i < w->column_count; ++i) {
            const column_t *c = &w->columns[i];
            const item_t *building = find(w, T_BUILDING, c->building);
            int high = age_index(w, age_of(building)) == a ? building->row * STEP : 0;
            for(int row = 0; row < ROWS; ++row)
                if(c->cells[a][row].kind == T_UNIT || c->cells[a][row].kind == T_TECH)
                    high += STEP;
            if(high > most)
                most = high;
        }
        w->tops[a + 1] = w->tops[a] + 3 + most;
    }
    for(int i = 0; i < w->column_count; ++i) {
        if(i > 0 && w->columns[i].building != w->columns[i - 1].building)
            gap += 10;
        w->columns[i].x = w->columns[i].nodes_x = 0xC3 + gap + i * WIDE;
    }
    width = 0x1F + 0xC3 + gap + WIDE * w->column_count + 26;
    for(int i = 0; i < w->column_count; ++i)
        if(w->columns[i].primary &&
           columns_of(w, find(w, T_BUILDING, w->columns[i].building)) % 2 == 0)
            w->columns[i].x += WIDE / 2;
    join(w, 0x256, 0xEC, &width);
    join(w, 0x48, 0x9B, &width);
    return width;
}

/* --- the nodes and lines that stay ----------------------------------------- */

static void node_stats(ps2_tree_node_t *n, const genie_unit_t *u) {
    for(int i = 0; i < 3; ++i)
        if(u->costs[i].type >= 0 && u->costs[i].type < 4)
            n->cost[u->costs[i].type] = (int16_t)(n->cost[u->costs[i].type] + u->costs[i].amount);
    n->hp = u->hp;
    n->attack = u->displayed_attack;
    n->range = (int16_t)u->displayed_range;
    n->armor = u->displayed_melee_armour;
    n->pierce = u->displayed_pierce_armour;
    n->garrison = u->f01;
}

/* 1F78F30, 1F79140, 1F79330: what it needs from another building. */
static void node_needs(const work_t *w, const ps2_tech_tree_t *tree, ps2_tree_node_t *n) {
    static const uint8_t drawn[T_KINDS] = {0, PS2_TREE_BUILDING, PS2_TREE_UNIT, PS2_TREE_TECH};
    const int kind = n->kind == PS2_TREE_BUILDING ? T_BUILDING : n->kind == PS2_TREE_UNIT
        ? T_UNIT : T_TECH;
    const item_t *item = find(w, kind, n->id);
    const int own = kind == T_BUILDING ? need_of(item, T_BUILDING) : item->building;
    for(int i = 0; i < item->need_count; ++i) {
        const int needed = need_kind(item, i);
        const item_t *need;
        if(needed <= T_AGE || needed >= T_KINDS ||
           (need = find(w, needed, need_id(item, i))) == NULL)
            continue;
        if(needed == T_BUILDING ? kind == T_BUILDING || need->id == item->building
                                : need->building < 0 || need->building == own)
            continue;
        if(n->need_count < PS2_TECH_TREE_NEEDS)
            n->needs[n->need_count++] = (int16_t)ps2_tech_tree_find(tree, drawn[needed], need->id);
    }
    if(kind == T_UNIT && n->need_count == 0 &&
       (n->id == 0x218 || n->id == 0x210 || n->id == 0x214)) {
        n->needs[0] = (int16_t)ps2_tech_tree_find(tree, PS2_TREE_UNIT, 0x15);
        n->need_count = 1;
    }
}

static int make_nodes(const work_t *w, ps2_tech_tree_t *tree, const rules_t *rules,
                      const genie_unit_t *units) {
    static const int16_t special[4][2] = {{0x9B, 0x2E}, {0xEA, 0x4C}, {0xEB, 0x10}, {0xEC, 0x2A}};
    int count = 0;
    for(int i = 0; i < w->column_count; ++i) {
        count += w->columns[i].primary;
        for(int a = 0; a < AGES; ++a)
            for(int row = 0; row < ROWS; ++row)
                count += w->columns[i].cells[a][row].id >= 0;
    }
    tree->nodes = calloc((size_t)count, sizeof(*tree->nodes));
    if(tree->nodes == NULL)
        return tree_error("not enough memory for the nodes");
    for(int i = 0; i < w->column_count; ++i) {
        const item_t *b = find(w, T_BUILDING, w->columns[i].building);
        ps2_tree_node_t *n = &tree->nodes[tree->node_count];
        const genie_unit_t *u = &units[b->id];
        if(!w->columns[i].primary)
            continue;
        ++tree->node_count;
        n->id = b->id;
        n->kind = PS2_TREE_BUILDING;
        n->state = b->state;
        n->mode = b->mode;
        n->x = (int16_t)w->columns[i].x;
        n->y = (int16_t)((b->row - 1) * (PS2_TECH_TREE_CELL + 9) + 3 +
                         w->tops[age_index(w, age_of(b))]);
        n->icon = -1;
        n->building = -1;
        n->from = -1;
        if(!u->present)
            continue;
        n->icon = (int16_t)(u->icon + u->building_f170);
        for(int k = 0; k < 4; ++k)
            if(special[k][0] == b->id)
                n->icon = special[k][1];
        n->name = u->f04;
        node_stats(n, u);
    }
    for(int i = 0; i < w->column_count; ++i)
        for(int a = 0; a < AGES; ++a)
            for(int row = 0; row < ROWS; ++row) {
                const column_t *c = &w->columns[i];
                const cell_t *cell = &c->cells[a][row];
                ps2_tree_node_t *n = &tree->nodes[tree->node_count];
                const item_t *item;
                int first_age, first_row;
                if(cell->id < 0)
                    continue;
                ++tree->node_count;
                item = find(w, cell->kind, cell->id);
                n->id = cell->id;
                n->kind = cell->kind == T_UNIT ? PS2_TREE_UNIT : PS2_TREE_TECH;
                n->state = item->state;
                n->mode = cell->kind == T_TECH ? 4 : cell->id == 0x53 ? 2 : item->mode;
                n->x = (int16_t)c->nodes_x;
                n->y = (int16_t)cell_y(w, c, a, row);
                n->icon = -1;
                n->building = c->building;
                n->first = first_cell(c, &first_age, &first_row) && first_age == a &&
                           first_row == row;
                n->from = -1;
                if(cell->kind == T_UNIT && units[cell->id].present) {
                    n->icon = units[cell->id].icon;
                    n->name = units[cell->id].f04;
                    node_stats(n, &units[cell->id]);
                } else if(cell->kind == T_TECH && cell->id < rules->tech_count) {
                    const uint8_t *t = rules->techs[cell->id].bytes;
                    n->icon = (int16_t)le16(t + 0x26);
                    n->name = (int16_t)le16(t + 0x38);
                    for(int k = 0; k < 3; ++k)
                        if(le16(t + 0x14 + 2 * k) >= 0 && le16(t + 0x14 + 2 * k) < 4)
                            n->cost[le16(t + 0x14 + 2 * k)] =
                                (int16_t)(n->cost[le16(t + 0x14 + 2 * k)] + le16(t + 0x1A + 2 * k));
                }
            }
    for(int i = 0; i < w->column_count; ++i) /* the lines need every node */
        for(int a = 0; a < AGES; ++a)
            for(int row = 0; row < ROWS; ++row) {
                const cell_t *cell = &w->columns[i].cells[a][row];
                if(cell->id >= 0 && cell->from >= 0) {
                    const int kind = cell->kind == T_UNIT ? PS2_TREE_UNIT : PS2_TREE_TECH;
                    const int n = ps2_tech_tree_find(tree, kind, cell->id);
                    tree->nodes[n].from = (int16_t)ps2_tech_tree_find(tree, kind, cell->from);
                }
            }
    for(int i = 0; i < tree->node_count; ++i)
        node_needs(w, tree, &tree->nodes[i]);
    return 0;
}

static int line(ps2_tech_tree_t *tree, int limit, int x0, int y0, int x1, int y1) {
    if(tree->line_count == limit)
        return tree_error("too many lines");
    if(x1 < x0) {
        const int t = x0;
        x0 = x1;
        x1 = t;
    }
    tree->lines[tree->line_count++] =
        (ps2_tree_rect_t){(int16_t)x0, (int16_t)y0, (int16_t)x1, (int16_t)y1};
    return 0;
}

/* 1F71C40 */
static int make_lines(const work_t *w, ps2_tech_tree_t *tree) {
    enum { HALF = PS2_TECH_TREE_CELL / 2, LIMIT = 256 };
    tree->lines = malloc(LIMIT * sizeof(*tree->lines));
    if(tree->lines == NULL)
        return tree_error("not enough memory for the lines");
    for(int i = 0; i < tree->node_count; ++i) { /* improvements */
        const ps2_tree_node_t *n = &tree->nodes[i];
        if(n->from >= 0) {
            const ps2_tree_node_t *above = &tree->nodes[n->from];
            if(line(tree, LIMIT, above->x + HALF, above->y + PS2_TECH_TREE_CELL + 1,
                    above->x + HALF + 1, n->y - 1) < 0)
                return -1;
        }
    }
    for(int first = 0, last; first < w->column_count; first = last + 1) { /* from a building */
        const int node = ps2_tech_tree_find(tree, PS2_TREE_BUILDING, w->columns[first].building);
        const ps2_tree_node_t *b = &tree->nodes[node];
        const int x = b->x + HALF, y = b->y + PS2_TECH_TREE_CELL;
        const item_t *item = find(w, T_BUILDING, b->id);
        for(last = first; last + 1 < w->column_count &&
                          w->columns[last + 1].building == b->id; ++last)
            continue;
        if(b->mode == 5) {
            int left = 0, right = 0, any = 0;
            for(int i = first; i <= last; ++i) {
                int age, row;
                if(!first_cell(&w->columns[i], &age, &row))
                    continue;
                if(!any++)
                    left = w->columns[i].nodes_x;
                right = w->columns[i].nodes_x;
                if(line(tree, LIMIT, right + HALF, y + 5, right + HALF + 1,
                        cell_y(w, &w->columns[i], age, row) - 1) < 0)
                    return -1;
            }
            if(any && (line(tree, LIMIT, x, y + 1, x + 1, y + 4) < 0 ||
                       line(tree, LIMIT, left + HALF, y + 4, right + HALF + 1, y + 5) < 0))
                return -1;
        }
        if(b->id == 0x48 || b->id == 0x256 || b->id == 0x1E7 || b->id == 0xEB)
            continue;
        for(int i = 0; i < item->buildings.count && i < 5; ++i) { /* to the next buildings */
            const int k = ps2_tech_tree_find(tree, PS2_TREE_BUILDING,
                                             le32(item->buildings.data + 4 * i));
            const ps2_tree_node_t *next = &tree->nodes[k];
            if(k < 0)
                continue;
            if(line(tree, LIMIT, x, y + 1, x + 1, y + 4) < 0 ||
               line(tree, LIMIT, x, y + 4, next->x + HALF + (next->x >= b->x), y + 5) < 0 ||
               line(tree, LIMIT, next->x + HALF, y + 5, next->x + HALF + 1, next->y - 1) < 0)
                return -1;
        }
    }
    return 0;
}

static int read_rules(rules_t *rules, const ps2_tech_tree_data_t *data) {
    enum { TECHS = PS2_TECHNOLOGY_STATE_CAPACITY };
    const size_t effects = data->effect_size / 33 + 1, commands = data->effect_size / 11 + 1;
    rules->techs = calloc(TECHS, sizeof(*rules->techs));
    rules->effects = calloc(effects, sizeof(*rules->effects));
    rules->commands = calloc(commands, sizeof(*rules->commands));
    if(rules->techs == NULL || rules->effects == NULL || rules->commands == NULL)
        return tree_error("not enough memory for the technologies");
    if(ps2_technology_parse_definitions(data->techs, data->tech_size, rules->techs, TECHS,
                                        &rules->tech_count) < 0 ||
       ps2_technology_parse_effects(data->effects, data->effect_size, rules->effects, effects,
                                    rules->commands, commands, &rules->effect_count) < 0)
        return tree_error("damaged technologies");
    return 0;
}

int ps2_tech_tree_build(ps2_tech_tree_t *tree, const ps2_tech_tree_data_t *data, int civ) {
    work_t w = {.civ = civ};
    rules_t rules = {0};
    genie_unit_t *units = NULL;
    genie_civ_t info;
    unsigned present;
    size_t used;
    int rc = -1;
    memset(tree, 0, sizeof(*tree));
    if(civ < 1 || civ > PS2_TECH_TREE_CIVS || data->tree == NULL || data->techs == NULL ||
       data->effects == NULL || data->civ == NULL)
        return tree_error("missing data");
    tree->civ = civ;
    if(read_entry(&w, data->tree, data->tree_size) < 0 ||
       genie_parse_civ_info(data->civ, data->civ_size, &info, NULL, 0, &used) != 0 ||
       read_rules(&rules, data) < 0 || mark_civ(&w, &rules, info.tech_tree_id) < 0)
        goto done;
    set_rows(&w);
    set_columns(&w);
    if(make_columns(&w) < 0)
        goto done;
    fill_columns(&w);
    tree->width = set_places(&w);
    units = malloc(GENIE_MAX_UNITS * sizeof(*units));
    if(units == NULL || genie_parse_civ_units(data->civ, data->civ_size, units, &present, &used) != 0) {
        tree_error("the units of the civilization cannot be read");
        goto done;
    }
    if(make_nodes(&w, tree, &rules, units) == 0 && make_lines(&w, tree) == 0) {
        ps2_tree_rect_t *lines = realloc(tree->lines, (size_t)tree->line_count * sizeof(*lines));
        if(lines != NULL)
            tree->lines = lines;
        rc = 0;
    }
done:
    if(rc < 0)
        ps2_tech_tree_free(tree);
    free(units);
    free(rules.techs);
    free(rules.effects);
    free(rules.commands);
    free(w.columns);
    for(int kind = 0; kind < T_KINDS; ++kind)
        free(w.items[kind]);
    return rc;
}

void ps2_tech_tree_free(ps2_tech_tree_t *tree) {
    free(tree->nodes);
    free(tree->lines);
    memset(tree, 0, sizeof(*tree));
}

int ps2_tech_tree_find(const ps2_tech_tree_t *tree, int kind, int id) {
    for(int i = 0; i < tree->node_count; ++i)
        if(tree->nodes[i].kind == kind && tree->nodes[i].id == id)
            return i;
    return -1;
}

int ps2_tech_tree_hit(const ps2_tech_tree_t *tree, int x, int y) {
    for(int i = 0; i < tree->node_count; ++i) {
        const ps2_tree_node_t *n = &tree->nodes[i];
        if(x >= n->x && x <= n->x + PS2_TECH_TREE_CELL && y >= n->y &&
           y <= n->y + PS2_TECH_TREE_CELL)
            return i;
    }
    return -1;
}

int ps2_tech_tree_path(const ps2_tech_tree_t *tree, int node,
                       ps2_tree_rect_t out[PS2_TECH_TREE_PATH_RECTS]) {
    enum { CELL = PS2_TECH_TREE_CELL, HALF = CELL / 2 };
    int count = 0;
    while(node >= 0 && node < tree->node_count && count + 7 <= PS2_TECH_TREE_PATH_RECTS) {
        const ps2_tree_node_t *n = &tree->nodes[node], *up;
        const int x = n->x, y = n->y;
        int next = -1;
        const ps2_tree_rect_t frame[4] = {
            {(int16_t)(x - 2), (int16_t)(y - 2), (int16_t)(x + CELL + 1), (int16_t)(y - 1)},
            {(int16_t)(x - 2), (int16_t)(y + CELL), (int16_t)(x + CELL + 1), (int16_t)(y + CELL + 1)},
            {(int16_t)(x - 2), (int16_t)(y - 2), (int16_t)(x - 1), (int16_t)(y + CELL + 1)},
            {(int16_t)(x + CELL), (int16_t)(y - 2), (int16_t)(x + CELL + 1), (int16_t)(y + CELL + 1)}};
        memcpy(out + count, frame, sizeof frame);
        count += 4;
        if(n->kind != PS2_TREE_BUILDING)
            next = n->first || n->from < 0 ? ps2_tech_tree_find(tree, PS2_TREE_BUILDING, n->building)
                                           : n->from;
        else
            for(int i = 0; i < tree->node_count && next < 0; ++i) {
                /* The building whose line comes here, as 1F71C40 draws it. */
                for(int k = 0; k < tree->line_count && next < 0; ++k) {
                    const ps2_tree_node_t *b = &tree->nodes[i];
                    const ps2_tree_rect_t *l = &tree->lines[k];
                    if(b->kind == PS2_TREE_BUILDING && i != node && l->x0 == x + HALF &&
                       l->y1 == y - 1 && l->y0 == b->y + CELL + 5 && k >= 2 &&
                       tree->lines[k - 2].x0 == b->x + HALF && tree->lines[k - 2].y0 == b->y + CELL + 1)
                        next = i;
                }
            }
        if(next < 0)
            break;
        up = &tree->nodes[next];
        if(up->x == n->x)
            out[count++] = (ps2_tree_rect_t){(int16_t)(x + HALF), (int16_t)(up->y + CELL + 2),
                                             (int16_t)(x + HALF + 1), (int16_t)(y - 2)};
        else {
            const int left = up->x < x ? up->x : x, right = up->x < x ? x : up->x;
            const int turn = up->y + CELL + 4;
            out[count++] = (ps2_tree_rect_t){(int16_t)(up->x + HALF), (int16_t)(turn - 2),
                                             (int16_t)(up->x + HALF + 1), (int16_t)turn};
            out[count++] = (ps2_tree_rect_t){(int16_t)(left + HALF), (int16_t)turn,
                                             (int16_t)(right + HALF + 1), (int16_t)(turn + 1)};
            out[count++] = (ps2_tree_rect_t){(int16_t)(x + HALF), (int16_t)turn,
                                             (int16_t)(x + HALF + 1), (int16_t)(y - 2)};
        }
        node = next;
    }
    return count;
}

void ps2_tech_tree_text(const ps2_tree_node_t *n, const char *text,
                        const char *(*words)(unsigned id), char *out, size_t size) {
    static const struct { const char *mark; unsigned word; } marks[] = {
        {"hp", 20201}, {"attack", 20202}, {"range", 20203}, {"armor", 20204},
        {"piercearmor", 20205}, {"garrison", 20206}};
    const int values[] = {n->hp, n->attack, n->range, n->armor, n->pierce, n->garrison};
    size_t used = 0;
    if(size == 0)
        return;
    out[0] = '\0';
    while(*text != '\0' && used + 1 < size) {
        const char *end = *text == '<' ? strchr(text, '>') : NULL;
        const size_t length = end != NULL ? (size_t)(end - text - 1) : 0;
        if(end == NULL) {
            out[used++] = *text++;
            out[used] = '\0';
            continue;
        }
        if(length == 4 && memcmp(text + 1, "cost", 4) == 0) {
            const char *separator = words(20200);
            for(int i = 0; i < 4; ++i)
                if(n->cost[i] > 0 && used < size) {
                    used += (size_t)snprintf(out + used, size - used, "%s%d %s", separator,
                                             n->cost[i], words(4301u + (unsigned)i));
                    separator = ", ";
                }
        } else
            for(size_t i = 0; i < sizeof marks / sizeof marks[0]; ++i)
                if(strlen(marks[i].mark) == length && memcmp(marks[i].mark, text + 1, length) == 0 &&
                   n->kind != PS2_TREE_TECH && used < size)
                    used += (size_t)snprintf(out + used, size - used, "%s%d", words(marks[i].word),
                                             values[i]);
        if(used >= size)
            used = size - 1;
        text = end + 1;
    }
}
