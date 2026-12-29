#ifdef __clang__
#pragma STDC FP_CONTRACT OFF
#endif
#include "ps2_ai_script.h"
#include "ps2_live_world.h"
#include "ps2_math.h"
#include "ps2_random.h"
#include "ps2_ui.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    ACT_IGNORED = PS2_AI_ACTION_KIND,
    ACT_TRIBUTE,
    ACT_CLEAR_TRIBUTE,
    ACT_RELEASE_ESCROW,
    ACT_SET_ESCROW,
    ACT_CHAT_TO,
    ACT_CHAT_ALL,
    ACT_CHAT_RANGE,
    ACT_ACKNOWLEDGE,
    ACT_STANCE,
    ACT_DIFFICULTY,
    ACT_DOCTRINE,
    ACT_DELETE_UNIT,
    ACT_DELETE_BUILDING,
    ACT_SPY,
    ACT_RESIGN,
    ACT_ENABLE_WALL,
    ACT_BUILD_WALL,
    ACT_BUILD_GATE
};

/* The names 28CB70 gives to the strategic numbers; only the
  * ones the scripts of the game use. Sorted by name. */
static const struct { const char *name; uint16_t number; } script_numbers[] = {
    {"sn-allow-civilian-defense", 0xE1},
    {"sn-attack-group-gather-spacing", 0x29},
    {"sn-attack-intelligence", 0x67},
    {"sn-blot-exploration-map", 0x87},
    {"sn-camp-max-distance", 0x56},
    {"sn-cap-civilian-builders", 0x04},
    {"sn-cap-civilian-explorers", 0x03},
    {"sn-cap-civilian-gatherers", 0x05},
    {"sn-consecutive-idle-unit-limit", 0x4C},
    {"sn-coop-share-attacking", 0xC4},
    {"sn-coop-share-information", 0xC2},
    {"sn-defense-distance", 0x39},
    {"sn-dock-defend-priority", 0x46},
    {"sn-easier-reaction-percentage", 0xDB},
    {"sn-easiest-reaction-percentage", 0xDA},
    {"sn-enemy-sighted-response-distance", 0x14},
    {"sn-food-dropsite-distance", 0xA3},
    {"sn-food-gatherer-percentage", 0x75},
    {"sn-forage-defend-priority", 0x34},
    {"sn-gather-defense-units", 0xE8},
    {"sn-gold-defend-priority", 0x32},
    {"sn-gold-dropsite-distance", 0xA6},
    {"sn-gold-gatherer-percentage", 0x76},
    {"sn-group-form-distance", 0xE6},
    {"sn-hits-before-alliance-change", 0xDD},
    {"sn-ignore-attack-group-under-attack", 0xE7},
    {"sn-initial-attack-delay", 0x68},
    {"sn-initial-attack-delay-type", 0x86},
    {"sn-maximum-boat-attack-group-size", 0x3C},
    {"sn-maximum-boat-defend-group-size", 0x45},
    {"sn-maximum-boat-explore-group-size", 0x3F},
    {"sn-maximum-explore-group-size", 0x2C},
    {"sn-maximum-fish-boat-drop-distance", 0xEC},
    {"sn-maximum-food-drop-distance", 0xEA},
    {"sn-maximum-gaia-attack-response", 0x100},
    {"sn-maximum-gold-drop-distance", 0xED},
    {"sn-maximum-hunt-drop-distance", 0xEB},
    {"sn-maximum-stone-drop-distance", 0xEE},
    {"sn-maximum-town-size", 0x4A},
    {"sn-maximum-wood-drop-distance", 0xE9},
    {"sn-mill-max-distance", 0x57},
    {"sn-minimum-boar-hunt-group-size", 0xCC},
    {"sn-minimum-boat-attack-group-size", 0x3B},
    {"sn-minimum-boat-defend-group-size", 0x44},
    {"sn-minimum-boat-explore-group-size", 0x3E},
    {"sn-minimum-civilian-explorers", 0x23},
    {"sn-minimum-explore-group-size", 0x2B},
    {"sn-minimum-town-size", 0x49},
    {"sn-minimum-water-body-size-for-dock", 0x70},
    {"sn-number-attack-groups", 0x24},
    {"sn-number-boat-attack-groups", 0x3A},
    {"sn-number-boat-defend-groups", 0x43},
    {"sn-number-boat-explore-groups", 0x3D},
    {"sn-number-defend-groups", 0x26},
    {"sn-number-explore-groups", 0x2A},
    {"sn-number-forward-builders", 0xE2},
    {"sn-percent-attack-boats", 0xE4},
    {"sn-percent-attack-soldiers", 0xE3},
    {"sn-percent-civilian-builders", 0x01},
    {"sn-percent-civilian-explorers", 0x00},
    {"sn-percent-civilian-gatherers", 0x02},
    {"sn-percent-enemy-sighted-response", 0x13},
    {"sn-relic-defend-priority", 0x37},
    {"sn-retask-gather-amount", 0x94},
    {"sn-sentry-distance", 0x16},
    {"sn-special-attack-type1", 0x6A},
    {"sn-stone-defend-priority", 0x33},
    {"sn-stone-dropsite-distance", 0xA5},
    {"sn-stone-gatherer-percentage", 0x77},
    {"sn-task-ungrouped-soldiers", 0x8F},
    {"sn-town-defend-priority", 0x38},
    {"sn-wood-dropsite-distance", 0xA4},
    {"sn-wood-gatherer-percentage", 0x78},
    {"sn-zero-priority-distance", 0x22},
};

/* 2A6BB0: how the strategic numbers start. */
static const int16_t number_defaults[PS2_AI_NUMBERS] = {
    34, 0, 66, 2, 2, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
    4, -1, 4, 50, 25, -1, 12, 10, 75, 1, 10, -1, 4, 85, -1, -1,
    100, -1, 50, 0, 0, 0, 0, 0, -1, 4, 0, 1, 1, 0, -1, -1,
    -1, -1, 0, 0, 0, 0, 0, 0, 7, 3, 0, 1, 5, 0, 1, 2,
    -1, -1, 0, 0, 0, 0, 0, -1, 2, 12, 20, 3, 15, 50, 0, 0,
    0, 0, 0, 0, -1, -1, 25, 100, -1, -25, 0, -1, 5, 1, 0, -1,
    -1, -1, 1, 10, 3, 1, 15, 0, 0, 0, -1, -1, -1, 0, 0, 0,
    300, -1, 25, 10, 10, 0, 0, 0, 0, -1, 100, 0, 0, 0, 0, 0,
    -1, 0, 0, 3, 0, 0, 0, 1, 15, -1, 0, 0, 0, 0, 0, 1,
    0, 10, 50, 10, 20, 40, -1, -1, -1, -1, -1, 10, 0, 0, 0, 0,
    50, -1, -1, 3, 3, 3, 3, 2, 50, 10, 200, 250, 150, 200, -1, -1,
    -1, -1, 10, 30, -1, -1, -1, -1, 20, 50, 0, 0, 1, 50, 3000, 2000,
    1500, 3000, 1, 25, 1, 120, 50, 25, 50, 0, 25, 0, 5, -1, -1, -1,
    -1, -1, -1, -1, 0, 0, 0, 1, 50, 0, 100, 100, -1, 3, 10, -1,
    0, 1, 0, 75, 75, 0, 20, 0, 0, -1, -1, -1, -1, -1, -1,
};

static int script_error(const char *what) {
    fprintf(stderr, "ps2 ai script: %s\n", what);
    return -1;
}

int ps2_ai_script_number(const char *name) {
    size_t lo = 0, hi = sizeof script_numbers / sizeof *script_numbers;
    while(lo < hi) {
        size_t mid = (lo + hi) / 2;
        int order = strcmp(name, script_numbers[mid].name);
        if(order == 0)
            return script_numbers[mid].number < PS2_AI_NUMBERS ? script_numbers[mid].number : -1;
        if(order < 0)
            hi = mid;
        else
            lo = mid + 1;
    }
    return -1;
}

int ps2_ai_script_fact(const char *name) {
    static const struct { const char *name; uint8_t fact; } facts[] = {
        {"can-build-with-escrow", PS2_AI_FACT_WITH_ESCROW},
        {"can-train-with-escrow", PS2_AI_FACT_WITH_ESCROW},
        {"can-research-with-escrow", PS2_AI_FACT_WITH_ESCROW},
        {"town-under-attack", PS2_AI_FACT_UNDER_ATTACK},
        {"taunt-detected", PS2_AI_FACT_TAUNT},
        {"can-spy", PS2_AI_FACT_CAN_SPY},
        {"can-afford-complete-wall", PS2_AI_FACT_AFFORD_WALL},
        {"can-build-wall-with-escrow", PS2_AI_FACT_CAN_WALL},
        {"can-build-gate-with-escrow", PS2_AI_FACT_CAN_GATE},
        {"enemy-captured-relics", PS2_AI_FACT_ENEMY_RELICS},
        {"doctrine", PS2_AI_FACT_DOCTRINE},
        {"players-tribute", PS2_AI_FACT_TRIBUTE},
        {"players-tribute-memory", PS2_AI_FACT_TRIBUTE_MEMORY},
        {"escrow-amount", PS2_AI_FACT_ESCROW},
        {"wall-completed-percentage", PS2_AI_FACT_WALL_DONE},
        {"wall-invisible-percentage", PS2_AI_FACT_WALL_UNSEEN},
        {"strategic-number", PS2_AI_FACT_NUMBER},
    };
    for(size_t i = 0; i < sizeof facts / sizeof *facts; ++i)
        if(strcmp(name, facts[i].name) == 0)
            return facts[i].fact;
    return 0;
}

int ps2_ai_script_action(const char *name, const int32_t *value, int count,
                         ps2_ai_action_t *action) {
    /* Which value goes to arg0, pad and arg1; -1 none. */
    static const struct { const char *name; uint8_t kind, count; int8_t arg0, pad, arg1; } known[] = {
        /* 281FD0: only the computer itself would read it. */
        {"chat-local-to-self", ACT_IGNORED, 0, -1, -1, -1},
        {"tribute-to-player", ACT_TRIBUTE, 3, 0, 1, 2},
        {"clear-tribute-memory", ACT_CLEAR_TRIBUTE, 2, 0, 1, -1},
        {"release-escrow", ACT_RELEASE_ESCROW, 1, 0, -1, -1},
        {"set-escrow-percentage", ACT_SET_ESCROW, 2, 0, -1, 1},
        {"chat-to-player-using-id", ACT_CHAT_TO, 2, 0, -1, 1},
        {"chat-to-all-using-id", ACT_CHAT_ALL, 1, -1, -1, 0},
        {"chat-to-all-using-range", ACT_CHAT_RANGE, 2, 1, -1, 0},
        {"acknowledge-taunt", ACT_ACKNOWLEDGE, 2, 0, -1, 1},
        {"set-stance", ACT_STANCE, 2, 0, -1, 1},
        {"set-difficulty-parameter", ACT_DIFFICULTY, 2, 0, -1, 1},
        {"set-doctrine", ACT_DOCTRINE, 1, -1, -1, 0},
        {"delete-unit", ACT_DELETE_UNIT, 1, 0, -1, -1},
        {"delete-building", ACT_DELETE_BUILDING, 1, 0, -1, -1},
        {"spy", ACT_SPY, 0, -1, -1, -1},
        {"resign", ACT_RESIGN, 0, -1, -1, -1},
        {"enable-wall-placement", ACT_ENABLE_WALL, 1, 0, -1, -1},
        {"build-wall", ACT_BUILD_WALL, 2, 0, -1, 1},
        {"build-gate", ACT_BUILD_GATE, 1, 0, -1, -1},
    };
    for(size_t i = 0; i < sizeof known / sizeof *known; ++i)
        if(strcmp(name, known[i].name) == 0) {
            if(count < known[i].count)
                return 0;
            action->kind = known[i].kind;
            if(known[i].arg0 >= 0)
                action->arg0 = (int16_t)value[known[i].arg0];
            if(known[i].pad >= 0)
                action->pad = (uint8_t)value[known[i].pad];
            if(known[i].arg1 >= 0)
                action->arg1 = value[known[i].arg1];
            return 1;
        }
    return 0;
}

/* 13FB50 and 13FC80. */
void ps2_ai_script_feel(ps2_ai_script_t *s, int player, int liking, int32_t value, int add) {
    int32_t *at, low, high = 100;
    if(s == NULL || player < 1 || player > 8)
        return;
    at = liking ? &s->state.liking[player] : &s->state.hostility[player];
    low = liking || s->state.any_value[player] ? 0 : 50;
    if(liking && !s->state.any_value[player])
        high = 48;
    *at = (add ? *at : 0) + value;
    if(*at < low)
        *at = low;
    else if(*at > high)
        *at = high;
}

int ps2_ai_script_create(const ps2_live_world_t *w, ps2_ai_player_t *ai) {
    ps2_ai_script_t *s = calloc(1, sizeof *s);
    if(s == NULL)
        return script_error("no memory for a computer player");
    for(int i = 0; i < PS2_AI_NUMBERS; ++i)
        s->state.number[i] = number_defaults[i];
    s->state.difficulty[0] = s->state.difficulty[1] = 100;
    s->state.doctrine = -1;
    ai->script = s;
    ps2_ai_script_set_number(w, ai, 0xE4, 75);
    for(int q = 1; q < (int)w->registry.player_count && q <= 8; ++q) { /* 2E1B40 */
        const int stance = w->diplomacy[ai->player_index][q], own = q == ai->player_index;
        ps2_ai_script_feel(s, q, 0, own ? 0 : stance == 0 ? 24 : stance == 3 ? 74 : 49, 0);
        ps2_ai_script_feel(s, q, 1, own ? 100 : stance == 0 ? 74 : stance == 3 ? 24 : 49, 0);
        s->state.any_value[q] = !own && stance == 1;
    }
    return 1;
}

void ps2_ai_script_release(ps2_ai_player_t *ai) {
    if(ai == NULL || ai->script == NULL)
        return;
    for(int i = 0; i < PS2_AI_WALLS; ++i)
        free(ai->script->segments[i]);
    free(ai->script);
    ai->script = NULL;
}

int ps2_ai_script_valid(const ps2_ai_script_state_t *s) {
    if(s->attacked_count < 0 || s->attacked_count > PS2_AI_ATTACKED || s->recent_count < 0 ||
       s->recent_count > PS2_AI_ATTACKED || s->wall_turn < 0 || s->wall_turn >= PS2_AI_WALLS)
        return 0;
    for(int i = 0; i < PS2_AI_WALLS; ++i) {
        const ps2_ai_wall_t *wall = &s->wall[i];
        if(wall->count < 0 || wall->count > PS2_AI_WALL_SEGMENTS || wall->cursor < 0 ||
           (wall->count > 0 && wall->cursor >= wall->count) || (wall->count > 0 && wall->length <= 0))
            return 0;
    }
    return 1;
}

/* 2B6220: the easy levels send, scatter and defend with less. */
void ps2_ai_script_set_number(const ps2_live_world_t *w, ps2_ai_player_t *ai, int number,
                              int32_t value) {
    static const float half[5] = {1.0f, 1.0f, 0.75f, 0.5f, 0.25f};
    static const float less[5] = {1.0f, 1.0f, 0.6f, 0.4f, 0.2f};
    static const int16_t later[5] = {0, 0, 240, 900, 1260};
    int32_t *at;
    if(ai->script == NULL || number < 0 || number >= PS2_AI_NUMBERS)
        return;
    at = &ai->script->state.number[number];
    if(value > 0 && (unsigned)w->difficulty < 5) {
        float part = 0.0f;
        switch(number) {
        case 0xE3: case 0xE4: case 0x10: case 0x1A: case 0x3B: case 0x3C:
            part = half[w->difficulty];
            break;
        case 0x13: case 0x14: case 0x24: case 0x3A:
            part = less[w->difficulty];
            break;
        case 0x68: value += later[w->difficulty]; break;
        default: break;
        }
        if(part > 0.0f && (value = ps2_func_123350((float)value * part)) == 0)
            value = 1;
    }
    if((number >= 0x75 && number < 0x79) || (number >= 0x9C && number < 0xA0))
        value = value < 0 ? 0 : value > 100 ? 100 : value;
    if((number == 0x14 && value > 50) || (number == 0xE6 && value > 30))
        value = number == 0x14 ? 50 : 30;
    if((number == 0x2B || number == 0x2C) && value > 0)
        value = 1;
    if(number == 0xCC && value > 8)
        value = 8;
    *at = value;
}

static int count_finished(const ps2_live_world_t *w, int player, int16_t master) {
    const ps2_object_list_t *own = &w->players[player].objects;
    int n = 0;
    for(int16_t i = 0; i < own->count; ++i)
        n += own->items[i] != NULL && own->items[i]->master != NULL &&
             own->items[i]->state == 2 && own->items[i]->master->id == master;
    return n;
}

/* 288C30 and 2E0590. */
static int can_spy(const ps2_live_world_t *w, int player) {
    const ps2_object_player_t *pl = &w->players[player];
    return count_finished(w, player, 82) > 0 &&
           pl->resources[3] - pl->resource_f3C[3] - pl->resource_f4C[3] >= 400.0f;
}

int32_t ps2_ai_script_value(const ps2_live_world_t *w, const ps2_ai_player_t *ai, int fact,
                            int who, int id, int32_t arg) {
    const ps2_ai_script_state_t *s;
    if(ai->script == NULL)
        return 0;
    s = &ai->script->state;
    switch(fact) {
    case PS2_AI_FACT_UNDER_ATTACK: return s->under_attack != 0;
    case PS2_AI_FACT_TAUNT: /* 28B2D0 */
        return who >= 1 && who <= 8 && arg >= 1 && arg <= 256 &&
               (s->taunt[arg - 1] >> (who - 1) & 1) != 0;
    case PS2_AI_FACT_CAN_SPY: return can_spy(w, ai->player_index);
    case PS2_AI_FACT_AFFORD_WALL:
    case PS2_AI_FACT_CAN_WALL: return ps2_ai_walls_value(w, ai, fact, who - 1, arg);
    case PS2_AI_FACT_CAN_GATE: return ps2_ai_walls_value(w, ai, fact, arg - 1, 0);
    case PS2_AI_FACT_WALL_DONE:
    case PS2_AI_FACT_WALL_UNSEEN: return ps2_ai_walls_value(w, ai, fact, id - 1, 0);
    case PS2_AI_FACT_ENEMY_RELICS: /* 289B00 */
        for(int q = 1; q < (int)w->registry.player_count && q <= 8; ++q)
            if(q != ai->player_index && w->diplomacy[ai->player_index][q] != 0 && s->relics[q])
                return 1;
        return 0;
    case PS2_AI_FACT_DOCTRINE: return s->doctrine == arg;
    case PS2_AI_FACT_TRIBUTE:
    case PS2_AI_FACT_TRIBUTE_MEMORY:
        if(who < 0 || who > 8 || id < 0 || id > 3)
            return 0;
        return fact == PS2_AI_FACT_TRIBUTE ? s->tribute[who][id] : s->tribute_memory[who][id];
    case PS2_AI_FACT_ESCROW: /* 289BA0 */
        return id >= 0 && id < 4 ?
            ps2_func_123350(w->players[ai->player_index].resource_f4C[id]) : 0;
    case PS2_AI_FACT_NUMBER:
        return id >= 1 && id <= PS2_AI_NUMBERS ? s->number[id - 1] : -1;
    default: return 0;
    }
}

/* 2D3B20: the price against what is left after the commands already paid for
 * and, without escrow, after what is set aside. */
int ps2_ai_script_can_research(const ps2_live_world_t *w, int player, int16_t tech,
                               int with_escrow) {
    const ps2_object_player_t *pl = &w->players[player];
    int16_t resource[3], cost[3];
    if(pl->technology == NULL ||
       ps2_func_2D3880(pl->technology, tech, &resource[0], &cost[0], &resource[1], &cost[1],
                       &resource[2], &cost[2]) < 0)
        return 0;
    for(int i = 0; i < 3; ++i) {
        float have;
        if(resource[i] < 0 || resource[i] > 3)
            continue;
        have = pl->resources[resource[i]] - pl->resource_f3C[resource[i]];
        if(!with_escrow)
            have -= pl->resource_f4C[resource[i]];
        if(have < (float)cost[i])
            return 0;
    }
    return 1;
}

/* 282530 and 282650: the first of its kind, or of the kind it was improved
 * from. Of the villagers, one with nothing to do or else the last. */
static int delete_one(ps2_live_world_t *w, int player, int16_t id, int building) {
    const ps2_object_list_t *own = &w->players[player].objects;
    const int32_t base = ps2_ai_base_unit(id);
    ps2_object_t *found = NULL;
    for(int pass = 0; pass < 2 && found == NULL; ++pass)
        for(int16_t i = 0; i < own->count; ++i) {
            ps2_object_t *o = own->items[i];
            if(o == NULL || o->master == NULL || o->state != 2 ||
               (o->master->type == GENIE_UNIT_BUILDING) != building)
                continue;
            if(!building && id == 83 && o->master->unit_class == 4) {
                found = o;
                if(ps2_live_world_unit_idle(o))
                    break;
            } else if(o->master->id == (pass == 0 ? id : base)) {
                found = o;
                break;
            }
        }
    return found == NULL ? 0 : ps2_live_world_destroy_object(w, found);
}

/* 281FF0, 282080 and 2820D0. The computers only listen to the numbers. */
static int chat(ps2_live_world_t *w, int from, int to, int32_t id) {
    const char *text = ps2_ui_string((unsigned)id);
    const long taunt = strtol(text, NULL, 10);
    if(to < 1 || to >= (int)w->registry.player_count || to > 8 || text[0] == '\0')
        return 0;
    if(w->ai_players[to] != NULL && w->ai_players[to]->script != NULL && taunt >= 1 &&
       taunt <= 256)
        w->ai_players[to]->script->state.taunt[taunt - 1] |= (uint8_t)(1u << (from - 1));
    return to == w->active_player ? ps2_live_world_chat(w, from, text) : 1;
}

static int order(ps2_live_world_t *w, ps2_ai_player_t *ai, const ps2_ai_action_t *act, int who) {
    ps2_ai_script_state_t *s = &ai->script->state;
    const int p = ai->player_index;
    ps2_object_player_t *pl = &w->players[p];
    if(who < 0 || who >= (int)w->registry.player_count || who > 8)
        return 0;
    switch(act->kind) {
    case ACT_TRIBUTE: /* 282F00 */
        if(who == p || who < 1 || act->pad > 3 || !(pl->resources[act->pad] > 0.0f) ||
           count_finished(w, p, 84) == 0 || act->arg1 <= 0)
            return 0;
        return ps2_live_world_tribute(w, p, who, act->pad, (float)act->arg1, pl->resources[46]);
    case ACT_CLEAR_TRIBUTE:
        if(act->pad < 4)
            s->tribute_memory[who][act->pad] = 0;
        return 1;
    case ACT_CHAT_TO: return chat(w, p, who, act->arg1);
    case ACT_ACKNOWLEDGE:
        if(who >= 1 && act->arg1 >= 1 && act->arg1 <= 256)
            s->taunt[act->arg1 - 1] &= (uint8_t)~(1u << (who - 1));
        return 1;
    case ACT_STANCE:
        if(who == p || (act->arg1 != 0 && act->arg1 != 1 && act->arg1 != 3))
            return 0;
        return ps2_live_world_set_stance(w, p, who, act->arg1);
    default: return 0;
    }
}

int ps2_ai_script_run(ps2_live_world_t *w, ps2_ai_player_t *ai, const ps2_ai_action_t *act,
                      const int8_t *matched) {
    const int p = ai->player_index, players = (int)w->registry.player_count;
    ps2_object_player_t *pl = &w->players[p];
    ps2_ai_script_state_t *s;
    int32_t id = act->arg1;
    if(ai->script == NULL)
        return 0;
    s = &ai->script->state;
    switch(act->kind) {
    case ACT_TRIBUTE:
    case ACT_CLEAR_TRIBUTE:
    case ACT_CHAT_TO:
    case ACT_ACKNOWLEDGE:
    case ACT_STANCE: {
        const int who = act->arg0;
        if(who >= 101 && who <= 111) /* the one the same any-* fact found */
            return matched[who - 101] > 0 ? order(w, ai, act, matched[who - 101]) : 0;
        if(who > -101)
            return order(w, ai, act, who);
        for(int q = 1; q < players && q < PS2_SCN_MAX_PLAYERS; ++q) /* 281030 */
            if(ps2_ai_fits(w, p, who, q)) {
                if(order(w, ai, act, q) < 0)
                    return -1;
                if(who >= -111)
                    return 1;
            }
        return 1;
    }
    case ACT_RELEASE_ESCROW: /* 282900 */
        if(act->arg0 >= 0 && act->arg0 < 4)
            pl->resource_f4C[act->arg0] = 0.0f;
        return 1;
    case ACT_SET_ESCROW: /* 282AD0 */
        if(act->arg0 >= 0 && act->arg0 < 4)
            pl->resource_f5C[act->arg0] = (float)(id < 0 ? 0 : id > 100 ? 100 : id) / 100.0f;
        return 1;
    case ACT_CHAT_RANGE:
        if(act->arg0 <= 0)
            return 0;
        id += ps2_func_1AAB30() % act->arg0;
        /* fall through */
    case ACT_CHAT_ALL:
        for(int q = 1; q < players && q < PS2_SCN_MAX_PLAYERS; ++q)
            if(q != p && chat(w, p, q, id) < 0)
                return -1;
        return 1;
    case ACT_DIFFICULTY:
        if(act->arg0 >= 0 && act->arg0 < 2)
            s->difficulty[act->arg0] = (uint8_t)id;
        return 1;
    case ACT_DOCTRINE: s->doctrine = id; return 1;
    case ACT_DELETE_UNIT: return delete_one(w, p, act->arg0, 0);
    case ACT_DELETE_BUILDING: return delete_one(w, p, act->arg0, 1);
    case ACT_SPY: return can_spy(w, p) ? ps2_live_world_spy(w, p) : 0;
    case ACT_RESIGN: /* 2829A0 and 207100 */
        if(pl->fBA6 == 0)
            ps2_live_world_set_player_status(w, p, 2);
        return 1;
    case ACT_ENABLE_WALL: /* 299D60 */
        if(act->arg0 >= 1 && act->arg0 <= PS2_AI_WALLS && s->wall[act->arg0 - 1].count > 0)
            s->wall[act->arg0 - 1].enabled = 1;
        return 1;
    case ACT_BUILD_WALL: return ps2_ai_walls_build(w, ai, act->arg0 - 1, id);
    case ACT_BUILD_GATE: return ps2_ai_walls_gate(w, ai, act->arg0 - 1);
    default: return 0;
    }
}

/* 2A6200 */
void ps2_ai_script_tribute(ps2_ai_player_t *ai, int from, int resource, int32_t amount) {
    if(ai == NULL || ai->script == NULL || from < 0 || from > 8 || resource < 0 || resource > 3)
        return;
    ai->script->state.tribute[from][resource] += amount;
    ai->script->state.tribute_memory[from][resource] += amount;
}

/* 2A03C0 and 2A03F0. */
void ps2_ai_script_event(ps2_ai_player_t *ai, int player, int event) {
    if(ai == NULL || ai->script == NULL || player < 0 || player > 8)
        return;
    if(event == 0x72 || event == 0x73)
        ai->script->state.relics[player] = event == 0x72;
    else if(event == 0x6D || event == 0x6E)
        ai->script->state.wonder[player] = event == 0x6D;
}

int ps2_ai_script_turn(ps2_live_world_t *w, ps2_ai_player_t *ai) {
    if(ai->script == NULL)
        return 1;
    if(ps2_ai_walls_turn(w, ai) < 0)
        return -1;
    return ps2_ai_defence_turn(w, ai);
}

static const ps2_object_t *town_centre(const ps2_live_world_t *w, int player) {
    const ps2_object_list_t *own = &w->players[player].objects;
    for(int16_t i = 0; i < own->count; ++i)
        if(own->items[i] != NULL && own->items[i]->master != NULL && own->items[i]->state == 2 &&
           own->items[i]->master->id == 109)
            return own->items[i];
    return NULL;
}

/* 13FEF0: the enemy to go for. */
int ps2_ai_script_enemy(const ps2_live_world_t *w, const ps2_ai_player_t *ai) {
    const ps2_ai_script_state_t *s = &ai->script->state;
    int best = -1, target = -1;
    for(int q = 1; q < (int)w->registry.player_count && q <= 8; ++q) {
        int value = s->hostility[q];
        if(q == ai->player_index || w->players[q].fBA6 == 2 ||
           w->diplomacy[ai->player_index][q] != 3)
            continue;
        if(s->number[0xC3] > 1) {
            const int part = ps2_score_total(&w->scores[q]) / s->number[0xC3];
            value += s->number[0xBC] == 1 ? part : -part;
        }
        if(value > best) {
            best = value;
            target = q;
        }
    }
    return target;
}

int ps2_ai_script_forward(const ps2_live_world_t *w, const ps2_ai_player_t *ai, float *x,
                          float *y) {
    const ps2_object_t *town = town_centre(w, ai->player_index), *found = NULL;
    const ps2_visibility_t *seen = w->visibility[ai->player_index];
    const ps2_object_list_t *theirs;
    float best = INFINITY, home_x, home_y;
    int target;
    if(ai->script == NULL || seen == NULL || (target = ps2_ai_script_enemy(w, ai)) < 0)
        return 0;
    if(town == NULL && w->players[ai->player_index].objects.count > 0)
        town = w->players[ai->player_index].objects.items[0];
    if(town == NULL)
        return 0;
    home_x = floorf(town->x);
    home_y = floorf(town->y);
    theirs = &w->players[target].objects;
    for(int16_t i = 0; i < theirs->count; ++i) {
        const ps2_object_t *o = theirs->items[i];
        float dx, dy;
        if(o == NULL || o->master == NULL || o->state > 2 ||
           (o->master->unit_class != 0x34 && o->master->unit_class != 0x27 &&
            o->master->unit_class != 0x1B && o->master->unit_class != 0x31 &&
            o->master->unit_class != 3) ||
           ps2_func_1378C0(seen, ps2_func_123350(o->x), ps2_func_123350(o->y)) <= 0)
            continue;
        dx = o->x - home_x;
        dy = o->y - home_y;
        if(dx * dx + dy * dy < 900.0f)
            continue;
        if(o->master->id == 109) {
            found = o;
            break;
        }
        if(dx * dx + dy * dy < best) {
            best = dx * dx + dy * dy;
            found = o;
        }
    }
    if(found == NULL)
        return 0;
    *x = found->x;
    *y = found->y;
    if(ps2_live_world_same_land(w, town, found)) { /* 15 tiles short of it */
        const float dx = found->x - home_x, dy = found->y - home_y;
        const float part = 15.0f / sqrtf(dx * dx + dy * dy);
        *x = found->x - dx * part;
        *y = found->y - dy * part;
    }
    return 1;
}
