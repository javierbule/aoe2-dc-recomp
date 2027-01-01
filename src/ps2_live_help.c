#include "ps2_live_help.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "ps2_ui.h"

/* What the selected units can do (2E2C90, player+D4C). */
enum {
    CAN_ATTACK = 0x01, CAN_BOARD = 0x02, CAN_ATTACK_BUILDING = 0x04, CAN_HEAL = 0x10,
    CAN_REPAIR = 0x20, CAN_GATHER = 0x40, CAN_CONVERT = 0x80, CAN_GARRISON = 0x100,
    CAN_TOWER = 0x400, HAS_FOOD = 0x800, HAS_WOOD = 0x1000, HAS_ORE = 0x2000,
    HAS_FISH = 0x4000, HAS_RELIC = 0x8000
};

enum {
    ABILITIES = 0x489980, ABILITY_COUNT = 60,       /* u32 by unit class */
    WITH_SELECTION = 0x487040, ALONE = 0x487A90,    /* 60 records of 11 words */
    RECORDS = 60, RECORD_WORDS = 11,
    PAD = 200, /* the texts of the pad follow those of the mouse */
    CUR_ACT = 3, CUR_ATTACK = 4, CUR_MONK = 5, CUR_BOARD = 0x10
};

static int32_t word(uint32_t address) {
    const uint8_t *p = ps2_ui_ptr(address, 4);
    int32_t v;
    if(p == NULL)
        return 0;
    v = (int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
                  (uint32_t)p[3] << 24);
    return v;
}

/* 2E2C90. *monk gets the only monk selected, who cannot heal itself, or -1. */
static uint32_t abilities(const ps2_live_world_t *w, int32_t *monk) {
    const ps2_object_player_t *me = &w->players[w->active_player];
    uint32_t can = 0;
    int monks = 0;
    *monk = -1;
    for(int i = 0; i < w->selected_count; ++i) {
        const ps2_object_t *o = ps2_func_332E60(&w->registry, w->selected_ids[i]);
        int class, id;
        if(o == NULL || o->master == NULL || o->owner != me)
            continue;
        class = o->master->unit_class;
        id = o->master->id;
        if(class == 0x12) {
            can |= 0x116u;
            if(o->carried_amount >= 100.0f)
                can |= CAN_CONVERT;
            *monk = monks++ == 0 ? o->id : -1;
        } else if(class >= 0 && class < ABILITY_COUNT)
            can |= (uint32_t)word(ABILITIES + 4u * (uint32_t)class);
        if(class == 4 && o->carried_amount > 0.0f)
            switch(o->carried_resource) {
            case 0: case 0xF: case 0x10: case 0x11: can |= HAS_FOOD; break;
            case 1: can |= HAS_WOOD; break;
            case 2: case 3: can |= HAS_ORE; break;
            default: break;
            }
        else if(class != 4 && class != 0x12 && id == 0xD) {
            if(o->carried_amount > 0.0f)
                can |= HAS_FISH;
        } else if(class == 0x2B)
            can |= HAS_RELIC;
        if(id == 0x4F || (id >= 0xEA && id <= 0xEC))
            can |= CAN_ATTACK;
    }
    return can;
}

static int allied(const ps2_live_world_t *w, int a, int b) {
    return a == b || (a > 0 && b > 0 && w->diplomacy[a][b] == 0 && w->diplomacy[b][a] == 0);
}

/* player+BDC as 205930 leaves it: 1 itself, 0 nature, 2 ally, 3 neutral, 4 enemy. */
static int relation(const ps2_live_world_t *w, int player, int other) {
    if(other == 0)
        return 0;
    if(player == other)
        return 1;
    return w->diplomacy[player][other] == 0 ? 2 : w->diplomacy[player][other] == 1 ? 3 : 4;
}

static ps2_live_hover_t hover(int cursor, int text) {
    return (ps2_live_hover_t){cursor, text > 0 ? (unsigned)text : 0u};
}

int ps2_live_help_hover(const ps2_live_world_t *w, const ps2_object_t *target, int mode,
                        ps2_live_hover_t *out) {
    const ps2_object_player_t *me;
    const ps2_object_master_t *m;
    uint32_t can;
    int32_t monk;
    int owner, class, id, state, hp, max, damaged;
    if(w == NULL || out == NULL || w->active_player < 0 ||
       (size_t)w->active_player >= w->registry.player_count ||
       w->active_player >= PS2_SCN_MAX_PLAYERS) {
        fprintf(stderr, "live help: invalid pointer input\n");
        return -1;
    }
    *out = hover(0, 0);
    switch(mode) {
    case PS2_LIVE_POINTER_REPAIR:
    case PS2_LIVE_POINTER_BUILD: *out = hover(7, 0); return 0;
    case PS2_LIVE_POINTER_GROUND: *out = hover(8, 0); return 0;
    case PS2_LIVE_POINTER_GARRISON: *out = hover(PS2_LIVE_CURSOR_ENTER, 0); return 0;
    case PS2_LIVE_POINTER_PATROL: *out = hover(0x12, 0xE89 + PAD); return 0;
    case PS2_LIVE_POINTER_FOLLOW: *out = hover(0xB, 0xE87 + PAD); return 0;
    case PS2_LIVE_POINTER_GUARD: *out = hover(9, 0xE86 + PAD); return 0;
    case PS2_LIVE_POINTER_SIGNAL: *out = hover(10, 0xE85 + PAD); return 0;
    case PS2_LIVE_POINTER_GATHER: *out = hover(0x12, 0xE88 + PAD); return 0;
    case PS2_LIVE_POINTER_UNLOAD: *out = hover(0xF, 0xE83 + PAD); return 0;
    default: break;
    }
    if(target == NULL)
        return 0;
    if(target->master != NULL && target->master->type == GENIE_UNIT_BUILDING &&
       target->f130 != NULL)
        target = target->f130;
    m = target->master;
    owner = target->owner != NULL ? target->owner->number : -1;
    if(target->pool_type == 0x19) { /* what is remembered of a building under the fog */
        m = target->ghost_master;
        owner = target->ghost_owner;
    }
    if(m == NULL || owner < 0 || (size_t)owner >= w->registry.player_count ||
       owner >= PS2_SCN_MAX_PLAYERS)
        return 0;
    me = &w->players[w->active_player];
    class = m->unit_class;
    id = m->id;
    state = target->state;
    hp = (int)target->hitpoints;
    max = m->hitpoints;
    damaged = hp > 0 && hp < max;
    can = abilities(w, &monk);
    if(class < 0 || class >= RECORDS)
        return 0;
    for(;;) {
        const uint32_t record = (can != 0 ? WITH_SELECTION : ALONE) +
                                (uint32_t)class * RECORD_WORDS * 4u;
        int offset = id == 0x9E || id == 0xA3 ? 0x32 : 0, column, kind, text;
        if(ps2_ui_ptr(record, RECORD_WORDS * 4u) == NULL || word(record) != class) {
            fprintf(stderr, "live help: the table of the pointer is not in the executable\n");
            return -1;
        }
        switch(relation(w, me->number, owner)) {
        case 0: column = 3; break;
        case 1: column = 1; break;
        case 2: /* an ally is what they think of us */
            column = relation(w, owner, me->number) == 2 ? 5
                : relation(w, owner, me->number) == 3 ? 7 : 9;
            break;
        case 3: column = 7; break;
        default: column = 9; break;
        }
        kind = word(record + 4u * (uint32_t)column);
        text = word(record + 4u * (uint32_t)column + 4u);
        if((can & CAN_REPAIR) != 0 && target->hitpoints < (float)max &&
           (class == 2 || (class == 0x14 && (can & CAN_BOARD) == 0) || class == 0x15 ||
            class == 0x16 || class == 0xD || class == 0x33 || class == 0x36 || class == 0x37) &&
           allied(w, me->number, owner)) {
            *out = hover(CUR_ACT, 0xE95 + PAD);
            return 0;
        }
        if(kind == -1)
            return 0;
        if(kind == 9 && (can & CAN_GATHER) == 0) {
            offset = 0x32;
            kind = 1;
        }
        if((kind == 1 || kind == 8) && (can & CAN_ATTACK) != 0 && state < 3) {
            *out = hover(CUR_ATTACK, text + offset);
            return 0;
        }
        if(kind == 8) {
            offset = 0x32;
            kind = 7;
        }
        switch(kind) {
        case 0:
            if(owner != me->number)
                *out = hover(0, text != 0 ? text + offset : 0);
            else if(id == 0x165)
                *out = (can & CAN_GATHER) != 0 && (can & CAN_ATTACK) != 0
                    ? hover(CUR_ACT, 0xE92 + PAD) : hover(0, 0xEF6);
            else if(id == 0x116)
                *out = (can & CAN_GATHER) != 0 && (can & CAN_ATTACK) == 0
                    ? hover(CUR_ACT, 0xE93 + PAD) : hover(0, 0xEF7);
            else
                *out = hover(0, text != 0 ? text + offset + (id == 199) : 0);
            break;
        case 2:
            if((can & CAN_BOARD) != 0)
                *out = hover(CUR_BOARD, text + offset);
            break;
        case 3:
            if((can & CAN_ATTACK_BUILDING) != 0 && mode != PS2_LIVE_POINTER_CONVERT &&
               mode != PS2_LIVE_POINTER_HEAL && text != 0)
                *out = hover(CUR_MONK, text + offset);
            break;
        case 4:
            if((can & CAN_HEAL) != 0 && target->id != monk && damaged &&
               mode != PS2_LIVE_POINTER_CONVERT)
                *out = hover(CUR_MONK, text + offset);
            break;
        case 5:
            if((can & CAN_REPAIR) != 0 && damaged)
                *out = hover(CUR_ACT, text + (state == 0 ? 0x32 : offset));
            break;
        case 6:
        case 9:
            if((can & CAN_GATHER) == 0)
                break;
            if((can & CAN_ATTACK) == 0) { /* fishing ships */
                if(id == 199)
                    *out = hover(CUR_ACT, (state == 0 ? 0xE8C : 0xE90) + PAD);
                else if(class == 5 || class == 0x1F || class == 0x21)
                    *out = hover(CUR_ACT, text + offset);
            } else if(id == 0x32 && state == 0)
                *out = hover(CUR_ACT, 0xEAB + PAD);
            else if(id != 199 && class != 5 && class != 0x1F)
                *out = hover(CUR_ACT, text + offset);
            break;
        case 7: /* other monks need resource 27, and buildings 28 */
            if((can & CAN_CONVERT) != 0 && mode != PS2_LIVE_POINTER_HEAL &&
               ((class != 0x12 && class != 0x2B) || me->resources[27] != 0.0f) &&
               (class != 3 || (me->resources[28] != 0.0f && id != 0x6D && id != 0x114)))
                *out = hover(CUR_MONK, text + offset);
            break;
        case 10:
            if((can & CAN_GARRISON) != 0 && state == 2)
                *out = hover(PS2_LIVE_CURSOR_ENTER, text + offset);
            break;
        case 0xB: {
            const int shelter = state == 2 && m->f01 != 0 &&
                (((id == 0x6D || class == 0x34) && (can & CAN_GARRISON) != 0) ||
                 (id == 0x52 && (can & (CAN_GARRISON | CAN_TOWER)) != 0));
            if(shelter && mode == PS2_LIVE_POINTER_ENTER)
                *out = hover(PS2_LIVE_CURSOR_ENTER, 0xE96 + PAD);
            else if(state == 2 &&
               (((can & HAS_FOOD) != 0 && (id == 0x6D || id == 0x44)) ||
                ((can & HAS_WOOD) != 0 && (id == 0x6D || id == 0x232)) ||
                ((can & HAS_ORE) != 0 && (id == 0x6D || id == 0x248)) ||
                ((can & HAS_FISH) != 0 && id == 0x2D)))
                *out = hover(CUR_ACT, 0xE8B + PAD);
            else if(state == 2 && (can & HAS_RELIC) != 0 && id == 0x68)
                *out = hover(CUR_ACT, 0xE94 + PAD);
            else if((can & CAN_REPAIR) != 0 && state == 0 && id != 199)
                *out = hover(CUR_ACT, 0xEAB + PAD);
            else if((can & CAN_REPAIR) != 0 && damaged)
                *out = hover(CUR_ACT, 0xE79 + PAD);
            else if(shelter)
                *out = hover(0, text + offset);
            break;
        }
        default: break;
        }
        if(can == 0 || out->cursor != 0 || out->text != 0)
            return 0;
        can = 0; /* nothing to do with it: say who could */
    }
}

/* Appends with snprintf; the text is cut at the end of the buffer. */
__attribute__((format(printf, 3, 4)))
static void add(char *out, size_t size, const char *format, ...) {
    const size_t used = strlen(out);
    va_list args;
    if(used + 1 >= size)
        return;
    va_start(args, format);
    vsnprintf(out + used, size - used, format, args);
    va_end(args);
}

/* What the panel shows of a master: attack, armour, range, pierce. */
static int shown(const ps2_object_master_t *m, int which) {
    const genie_unit_t *d = m->native_attributes ? NULL : m->genie_def;
    switch(which) {
    case 0: return d != NULL ? d->displayed_attack : m->f11E;
    case 1: return d != NULL ? d->displayed_melee_armour : m->f11C;
    case 2: return (int)((d != NULL ? d->displayed_range : m->f120) + 0.5f);
    default: return d != NULL ? d->displayed_pierce_armour : m->f142;
    }
}

void ps2_live_help_expand(const ps2_live_world_t *w, const char *text,
                          const ps2_object_master_t *master, const ps2_live_cmd_t *price,
                          char *out, size_t size) {
    const ps2_object_master_t *arms = master;
    if(out == NULL || size == 0)
        return;
    out[0] = '\0';
    if(w == NULL || text == NULL)
        return;
    if(master != NULL && master->id == 621 && w->players[w->active_player].master[109] != NULL)
        arms = w->players[w->active_player].master[109]; /* a town centre being built */
    while(*text != '\0') {
        const char *end = *text == '<' ? strchr(text, '>') : NULL;
        const size_t length = end != NULL ? (size_t)(end - text - 1) : 0;
        char tag[16];
        if(end == NULL || length >= sizeof tag) {
            const size_t used = strlen(out);
            if(used + 1 >= size)
                return;
            out[used] = *text++;
            out[used + 1] = '\0';
            continue;
        }
        memcpy(tag, text + 1, length);
        tag[length] = '\0';
        text = end + 1;
        if(strcmp(tag, "cost") == 0 && price != NULL) {
            const int amount[4] = {price->food, price->wood, price->stone, price->gold};
            const char *between = "";
            add(out, size, "%s", ps2_ui_string(20200));
            for(unsigned i = 0; i < 4; ++i)
                if(amount[i] > 0) {
                    add(out, size, "%s%d %s", between, amount[i], ps2_ui_string(0x10CDu + i));
                    between = ", ";
                }
        } else if(master == NULL)
            continue;
        else if(strcmp(tag, "hp") == 0)
            add(out, size, "%s%d", ps2_ui_string(20201), master->hitpoints);
        else if(strcmp(tag, "attack") == 0)
            add(out, size, "%s%d", ps2_ui_string(20202), shown(arms, 0));
        else if(strcmp(tag, "range") == 0)
            add(out, size, "%s%d", ps2_ui_string(20203), shown(master, 2));
        else if(strcmp(tag, "armor") == 0)
            add(out, size, "%s%d", ps2_ui_string(20204), shown(master, 1));
        else if(strcmp(tag, "piercearmor") == 0)
            add(out, size, "%s%d", ps2_ui_string(20205), shown(master, 3));
        else if(strcmp(tag, "garrison") == 0)
            add(out, size, "%s%d", ps2_ui_string(20206), arms->f01);
        /* <b> and <i> only change the font; the port has one for all of it */
    }
}

/* Long texts of the orders (24E270, 250A20), beside the short ones. */
static unsigned order_text(const ps2_live_cmd_t *c) {
    switch(c->kind) {
    case PS2_LIVE_CMD_GARRISON: return 41068;
    case PS2_LIVE_CMD_UNLOAD: return 41014;
    case PS2_LIVE_CMD_UNLOAD_SHIP: return 4907;
    case PS2_LIVE_CMD_BELL: return 41111;
    case PS2_LIVE_CMD_BACK_TO_WORK: return 41015;
    case PS2_LIVE_CMD_TREASON: return 41112;
    case PS2_LIVE_CMD_PATROL: return 4938;
    case PS2_LIVE_CMD_ATTACK_GROUND: return 4923;
    case PS2_LIVE_CMD_GUARD: return 4936;
    case PS2_LIVE_CMD_FOLLOW: return 4937;
    case PS2_LIVE_CMD_KILL: return 4941;
    case PS2_LIVE_CMD_KILL_YES: return 4930;
    case PS2_LIVE_CMD_KILL_NO:
    case PS2_LIVE_CMD_CANCEL: return 4911;
    case PS2_LIVE_CMD_STOP: return 4905;
    case PS2_LIVE_CMD_PACK: return 41055;
    case PS2_LIVE_CMD_UNPACK: return 41056;
    case PS2_LIVE_CMD_HEAL: return 4924;
    case PS2_LIVE_CMD_REPAIR: return 4927;
    case PS2_LIVE_CMD_CONVERT: return 4925;
    case PS2_LIVE_CMD_DROP_RELIC: return 41106;
    case PS2_LIVE_CMD_GATHER: return 4944;
    case PS2_LIVE_CMD_GATHER_OFF: return 4949;
    case PS2_LIVE_CMD_PAGE: /* 250290, 250540, 250A20 */
        return c->slot == 14 && c->icon == 0 ? 4911
            : c->master_id == PS2_LIVE_PANEL_BUILDINGS && c->slot == 0 ? 41061
            : c->master_id == PS2_LIVE_PANEL_MILITARY && c->slot == 1 ? 41062
            : c->slot == 13 ? 4912 : c->slot == 14 ? 4918 : 4919;
    default: return 0;
    }
}

static unsigned half(const uint8_t *p) {
    return (unsigned)p[0] | (unsigned)p[1] << 8;
}

int ps2_live_help_age_waits(const ps2_live_cmd_t *command) {
    return command->kind == PS2_LIVE_CMD_TECH && command->off &&
           command->master_id >= 101 && command->master_id <= 103;
}

void ps2_live_help_command(const ps2_live_world_t *w, const ps2_live_cmd_t *command, int whole,
                           char *out, size_t size) {
    const ps2_object_master_t *master = NULL;
    unsigned text = 0;
    int i, prices = 0;
    if(out == NULL || size == 0)
        return;
    out[0] = '\0';
    if(w == NULL || command == NULL)
        return;
    i = command->master_id;
    if(command->kind == PS2_LIVE_CMD_TRAIN || command->kind == PS2_LIVE_CMD_BUILD) {
        const ps2_object_player_t *me = &w->players[w->active_player];
        if(i >= 0 && (size_t)i < me->master_count)
            master = me->master[i];
        text = master != NULL && master->f06 > 0 ? (unsigned)master->f06 : 0;
    } else if(command->kind == PS2_LIVE_CMD_TECH) {
        if(i >= 0 && i < w->native_tech_count)
            text = half(w->native_tech_defs[i].bytes + 0x3A); /* 2D4740 */
    } else if(whole) { /* the orders: 11 to 13 depend on what they set */
        static const uint16_t stances[4] = {4933, 4934, 4922, 4935};
        switch(command->kind) {
        case PS2_LIVE_CMD_STANCE: text = i >= 0 && i < 4 ? stances[i] : 0; break;
        case PS2_LIVE_CMD_FORMATION:
            text = i == 2 ? 41021 : i == 4 ? 41020 : i == 7 ? 41022 : i == 8 ? 41023 : 0;
            break;
        case PS2_LIVE_CMD_GATE: text = command->icon == 0x30 ? 41105 : 41104; break;
        case PS2_LIVE_CMD_MARKET: {
            static const uint8_t place[4] = {1, 0, 2, 0}; /* food, wood, stone */
            const int buy = i >= 4;
            snprintf(out, size, ps2_ui_string(41072u + 4u * (unsigned)buy + place[i & 3]),
                     command->gold);
            return;
        }
        default: text = order_text(command); break;
        }
        ps2_live_help_expand(w, ps2_ui_string(text), NULL, command, out, size);
        return;
    }
    if(text == 0 || text == 0xFFFFu || ps2_ui_string(text)[0] == '\0') {
        if(!whole) /* the label of this one would be cut */
            snprintf(out, size, "%s", command->kind == PS2_LIVE_CMD_TREASON
                                          ? ps2_ui_string(40112) : command->label);
        return;
    }
    if(whole) {
        text = command->kind == PS2_LIVE_CMD_TECH && i == 0x198 ? 41113 : text + 20000u;
        ps2_live_help_expand(w, ps2_ui_string(text), master, command, out, size);
        return;
    }
    if(ps2_live_help_age_waits(command)) {
        /* Not as the original, whose line gives only the price: from its own long
         * text, the first line and the last sentence, which names the buildings. */
        char *line, *last = NULL;
        ps2_live_help_expand(w, ps2_ui_string(text + 20000u), NULL, command, out, size);
        if((line = strchr(out, '\n')) != NULL) {
            for(char *at = line; (at = strstr(at, ". ")) != NULL; at += 2)
                last = at + 2;
            if(last != NULL)
                memmove(line + 1, last, strlen(last) + 1);
        }
        return;
    }
    snprintf(out, size, "%s", ps2_ui_string(text));
    for(i = 0; i < 4; ++i) { /* 248A10 */
        const int amount[4] = {command->food, command->wood, command->stone, command->gold};
        if(amount[i] > 0)
            add(out, size, "%s%s: %d", prices++ == 0 ? " (" : "  ",
                ps2_ui_string(0x10CDu + (unsigned)i), amount[i]);
    }
    if(prices > 0)
        add(out, size, ")");
}

/* 24A260: the masters of each line, in its order from the bottom. */
static const int16_t infantry[] = {
    232, 430, 706, 692, 534, 694, 554, 531, 560, 555, 25, 77, 281, 75, 74, 291, 93, 358, 299,
    700, 432, 76, 473, 704, 428, 640, 567, 94, 41, -1};
static const int16_t ranged[] = {
    7, 686, 557, 46, 5, 530, 559, 8, 6, 642, 73, 24, 4, 492, 493, -1};
static const int16_t siege[] = {
    279, 542, 331, 479, 42, 683, 682, 588, 548, 550, 280, 644, 650, 422, 36, 35, -1};
static const int16_t ships[] = {
    442, 545, 533, 539, 527, 250, 532, 21, 529, 528, 420, 691, -1};
static const int16_t horse_archers[] = {474, 698, 561, 39, 11, -1};
static const int16_t cavalry[] = {
    556, 558, 553, 283, 239, 546, 37, 38, 646, 678, 680, 634, 702, 648, 629, 652, 632, 569,
    424, 330, 636, 638, 282, 329, 448, 40, -1};
static const int16_t monks[] = {125, 286, -1};

__attribute__((format(printf, 4, 0)))
static int stat_line(ps2_live_stat_t *rows, int count, int player, const char *format, int value) {
    if(value < 1 || count >= PS2_LIVE_STAT_ROWS)
        return count;
    rows[count].player = player;
    snprintf(rows[count].text, sizeof rows[count].text, format, value);
    return count + 1;
}

static int combat(const ps2_live_world_t *w, ps2_live_stat_t *rows) {
    static const struct { const int16_t *masters; uint16_t text; } lines[] = {
        {infantry, 20515}, {ranged, 20516}, {siege, 20517}, {ships, 20518},
        {horse_archers, 20520}, {cavalry, 20521}, {monks, 20522}};
    const ps2_object_player_t *me = &w->players[w->active_player];
    int count = 0;
    for(unsigned i = 0; i < sizeof lines / sizeof lines[0]; ++i) {
        int units = 0;
        for(const int16_t *id = lines[i].masters; *id >= 0; ++id)
            units += me->counts_b.by_id[*id];
        count = stat_line(rows, count, w->active_player, ps2_ui_string(lines[i].text), units);
    }
    return count;
}

/* 249CF0: which line the work of a villager goes to. */
static int trade_line(int id) {
    switch(id) {
    case 0x245: case 0xDC: case 0x243: case 0x7C: return 2; /* miner */
    case 0xDA: case 0x7B: return 3;                         /* lumberjack */
    case 0xD8: case 0x7A: return 4;                         /* hunter */
    case 0x162: case 0x78: return 5;                        /* forager */
    case 0xD6: case 0x103: return 6;                        /* farmer */
    case 0xDE: case 0x9C: return 7;                         /* repairman */
    case 0xD4: case 0x76: return 8;                         /* builder */
    case 0x38: case 0x39: return 10;                        /* fisherman */
    case 0x250: case 0x24E: return 11;                      /* shepherd */
    default: return -1;
    }
}

static int economy(const ps2_live_world_t *w, ps2_live_stat_t *rows) {
    const ps2_object_list_t *own = &w->players[w->active_player].objects;
    int people[13] = {0}, count = 0;
    for(int32_t i = 0; i < own->count; ++i) {
        const ps2_object_t *o = own->items[i];
        int line = -1;
        if(o == NULL || o->master == NULL)
            continue;
        switch(o->master->unit_class) {
        case 0x15: line = ps2_live_world_unit_idle(o) ? 0 : -1; break;
        case 0x02:
        case 0x13: line = ps2_live_world_unit_idle(o) ? 12 : -1; break;
        case 0x04: line = ps2_live_world_unit_idle(o) ? 9 : trade_line(o->master->id); break;
        default: break;
        }
        if(line >= 0)
            ++people[line];
    }
    for(int i = 0; i < 13; ++i)
        count = stat_line(rows, count, -1, ps2_ui_string(i == 12 ? 20523u : 20503u + (unsigned)i),
                          people[i]);
    return count;
}

/* 249510 and the order of 249450: teams by their average, then own points. */
static int scores(const ps2_live_world_t *w, ps2_live_stat_t *rows) {
    struct { int player, team, own, average; } line[PS2_SCN_MAX_PLAYERS], t;
    const ps2_scn_player_t *setup;
    int n = 0, teams = 0, count = 0;
    if(w->session == NULL || w->session->world == NULL)
        return 0;
    setup = w->session->world->player;
#define TOGETHER(a, b) \
    (setup[a].fC58 != 0 && setup[b].fC58 != 0 && w->diplomacy[a][b] == 0 && w->diplomacy[b][a] == 0)
    for(int p = 1; p < PS2_SCN_MAX_PLAYERS && (size_t)p < w->registry.player_count; ++p) {
        int members = 1, team = 0;
        if(w->players[p].resources == NULL)
            continue;
        line[n].player = p;
        line[n].own = line[n].average = ps2_score_total(&w->scores[p]);
        for(int q = 1; q < PS2_SCN_MAX_PLAYERS && (size_t)q < w->registry.player_count; ++q)
            if(q != p && w->players[q].resources != NULL && TOGETHER(p, q)) {
                line[n].average += ps2_score_total(&w->scores[q]);
                ++members;
            }
        for(int i = 0; i < n && team == 0; ++i)
            team = TOGETHER(p, line[i].player) ? line[i].team : 0;
        line[n].team = team != 0 ? team : ++teams;
        line[n++].average /= members;
    }
#undef TOGETHER
#define BEFORE(a, b) \
    ((a).average != (b).average ? (a).average > (b).average : (a).team != (b).team \
         ? (a).team < (b).team : (a).own != (b).own ? (a).own > (b).own : (a).player < (b).player)
    for(int i = 1; i < n; ++i)
        for(int j = i; j > 0 && BEFORE(line[j], line[j - 1]); --j) {
            t = line[j];
            line[j] = line[j - 1];
            line[j - 1] = t;
        }
#undef BEFORE
    for(int i = n - 1; i >= 0; --i) {
        const ps2_object_player_t *p = &w->players[line[i].player];
        const int wonder = p->counts_a.by_id[276] != 0; /* player+FFC */
        const int relic = w->victory.mode == PS2_LIVE_VICTORY_STANDARD && w->victory.relics > 0 &&
                          p->resources[7] > 0.0f;
        if(p->fBA6 == 2)
            continue;
        rows[count].player = line[i].player;
        snprintf(rows[count].text, sizeof rows[count].text, "%s%s%s%d/%d",
                 wonder ? ps2_ui_string(3106) : "", relic ? ps2_ui_string(3107) : "",
                 wonder || relic ? " " : "", line[i].own, line[i].average);
        ++count;
    }
    return count;
}

int ps2_live_help_stats(const ps2_live_world_t *w, int mode,
                        ps2_live_stat_t rows[PS2_LIVE_STAT_ROWS]) {
    if(w == NULL || rows == NULL || w->active_player < 0 ||
       (size_t)w->active_player >= w->registry.player_count)
        return 0;
    return mode == PS2_LIVE_STATS_COMBAT ? combat(w, rows)
        : mode == PS2_LIVE_STATS_ECONOMY ? economy(w, rows) : scores(w, rows);
}

int ps2_live_help_review(const ps2_live_world_t *w, int first, int step) {
    const int count = w != NULL ? (int)w->message_count : 0;
    first = (first < 0 ? count : first) + 4 * step;
    if(first < 0)
        first = 0;
    return first < count ? first : -1;
}
