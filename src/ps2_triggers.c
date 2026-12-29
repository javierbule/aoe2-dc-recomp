#include "ps2_triggers.h"
#include "ps2_combat.h"
#include "ps2_live_world.h"
#include "ps2_math.h"
#include "ps2_ui.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __clang__
#pragma STDC FP_CONTRACT OFF
#endif

enum {
    TRIG_TICK_INTERVAL_MS = 250
};

static uint64_t trigger_elapsed_ms(const ps2_live_world_t *w, int32_t index) {
    uint32_t ms = w->trig_start_ms[index];
    if(w->trig_enabled[index] == PS2_TRIGGER_ACTIVE)
        ms = w->world_time_ms - ms;
    return (uint64_t)w->trig_elapsed_s[index] * 1000u + ms;
}

static void sanitize_text(char *dst, size_t cap, const char *src) {
    size_t i = 0;
    int special = 0;
    if(dst == NULL || cap == 0)
        return;
    if(src == NULL) {
        dst[0] = '\0';
        return;
    }
    while(*src != '\0' && i + 1 < cap) {
        unsigned char c = (unsigned char)*src++;
        if(c == 0x11u) {
            special ^= 1;
            dst[i++] = (char)c;
            continue;
        }
        if(special) {
            dst[i++] = (char)c;
            continue;
        }
        if(c == '\r') {
            if(*src == '\n')
                ++src;
            c = '\n';
        } else if(c == '\t')
            c = ' ';
        else if(c != '\n' && (c < 32u || c == 127u))
            c = ' ';
        dst[i++] = (char)c;
    }
    dst[i] = '\0';
}

static int valid_player(const ps2_live_world_t *w, int32_t p) {
    return p >= 0 && (size_t)p < w->registry.player_count && p < PS2_SCN_MAX_PLAYERS;
}

static int in_count_area(const ps2_object_t *o, int32_t x0, int32_t y0,
                         int32_t x1, int32_t y1) {
    int32_t tx, ty;
    if(x0 < 0)
        return 1;
    tx = ps2_func_123350(o->x);
    ty = ps2_func_123350(o->y);
    return tx >= x0 && ty >= y0 && tx <= x1 && ty <= y1;
}

static int unit_matches_filter(const ps2_object_t *o, int32_t master_id,
                               int32_t unit_group, int32_t unit_type) {
    const ps2_object_master_t *m;
    if(o == NULL || o->master == NULL || o->state > 2)
        return 0;
    m = o->master;
    if(master_id >= 0)
        return m->id == master_id;
    if(m->type < GENIE_UNIT_BIRD)
        return 0;
    if(unit_group >= 0 && m->unit_class != unit_group)
        return 0;
    if(unit_type >= 0) {
        switch(unit_type) {
        case 1: /* Other */
            return m->type < GENIE_UNIT_BUILDING && m->unit_class != 4;
        case 2: /* Building */
            return m->type == GENIE_UNIT_BUILDING;
        case 3: /* Civilian */
            return m->unit_class == 4;
        case 4: /* Military */
            return m->type >= GENIE_UNIT_COMBAT && m->type != GENIE_UNIT_BUILDING &&
                   m->unit_class != 4;
        default:
            break;
        }
    }
    return 1;
}

static int count_matching_list(const ps2_object_list_t *lst, int32_t master_id,
                               int32_t unit_group, int32_t unit_type,
                               int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    int count = 0;
    int16_t i;
    for(i = 0; i < lst->count; ++i) {
        const ps2_object_t *o = lst->items[i];
        if(o == NULL || o->master == NULL || o->state != 2)
            continue;
        if((master_id >= 0 && o->master->id != master_id) ||
           (master_id < 0 && unit_group >= 0 &&
            o->master->unit_class != unit_group) ||
           (master_id < 0 && unit_group < 0 && unit_type >= 0 &&
            !unit_matches_filter(o, master_id, unit_group, unit_type)))
            continue;
        if(!in_count_area(o, x0, y0, x1, y1))
            continue;
        ++count;
    }
    return count;
}

static int count_matching_objects(ps2_live_world_t *w, int32_t player, int32_t master_id,
                                  int32_t unit_group, int32_t unit_type,
                                  int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    const ps2_object_player_t *owner;
    if(!valid_player(w, player))
        return 0;
    owner = &w->players[player];
    return count_matching_list(&owner->objects, master_id, unit_group, unit_type,
                               x0, y0, x1, y1) +
           count_matching_list(&owner->flag1_objects, master_id, unit_group, unit_type,
                               x0, y0, x1, y1);
}

static int object_is_selected(const ps2_live_world_t *w, const ps2_object_t *o) {
    int i;
    if(o == NULL)
        return 0;
    for(i = 0; i < w->selected_count; ++i) {
        if(w->selected_ids[i] == o->id)
            return 1;
    }
    return 0;
}

static int eval_condition(ps2_live_world_t *w, int trig_idx, const ps2_scn_condition_t *c) {
    const int32_t *p = c->param;
    switch(c->type) {
    case 0:
        return 1;
    case 1: { /* Bring Object to Area */
        ps2_object_t *o = ps2_live_world_find_scn_id(w, p[2]);
        if(o == NULL)
            return 0;
        int32_t x = ps2_func_123350(o->x);
        int32_t y = ps2_func_123350(o->y);
        return x >= p[9] && y >= p[10] && x <= p[11] && y <= p[12];
    }
    case 2: { /* Bring Object to Object */
        ps2_object_t *a = ps2_live_world_find_scn_id(w, p[2]);
        ps2_object_t *b = ps2_live_world_find_scn_id(w, p[3]);
        int32_t dx, dy, limit;
        if(a == NULL || b == NULL || a->master == NULL || b->master == NULL)
            return 0;
        dx = ps2_func_123350(a->x - b->x);
        dy = ps2_func_123350(a->y - b->y);
        limit = ps2_func_123350(a->master->size_x + b->master->size_x) + 2;
        return dx >= -limit && dy >= -limit && dx <= limit && dy <= limit;
    }
    case 3: { /* Own Objects */
        return count_matching_objects(w, p[5], p[4], p[13], p[14],
                                      -1, -1, -1, -1) >= p[0];
    }
    case 4: { /* Own Fewer Objects */
        return count_matching_objects(w, p[5], p[4], p[13], p[14],
                                      -1, -1, -1, -1) <= p[0];
    }
    case 5: { /* Objects in Area */
        return count_matching_objects(w, p[5], p[4], p[13], p[14],
                                      p[9], p[10], p[11], p[12]) >= p[0];
    }
    case 6: { /* Destroy Object */
        ps2_object_t *o = ps2_live_world_find_scn_id(w, p[2]);
        return o == NULL;
    }
    case 7: { /* Capture Object */
        ps2_object_t *o = ps2_live_world_find_scn_id(w, p[2]);
        return o != NULL && o->owner != NULL && o->owner->number == p[5];
    }
    case 8: { /* Accumulate Attribute */
        int attr = p[1];
        if(!valid_player(w, p[5]) || attr < 0 || attr >= PS2_LIVE_PLAYER_RESOURCE_COUNT)
            return 0;
        return w->players[p[5]].resources[attr] >= (float)p[0];
    }
    case 9: /* Research Technology */
    case 17: { /* Researching Technology */
        int16_t status;
        if(!valid_player(w, p[5])) {
            fprintf(stderr, "ps2 triggers: invalid research condition player %" PRId32 "\n", p[5]);
            return -1;
        }
        if(ps2_func_2D33E0(&w->native_tech_views[p[5]], (int16_t)p[6], &status) < 0)
            return -1;
        return status == (c->type == 9 ? 3 : 2);
    }
    case 10: { /* Timer */
        uint64_t wait_ms = p[7] > 0 ? (uint64_t)p[7] * 1000u : 0u;
        return trigger_elapsed_ms(w, trig_idx) >= wait_ms;
    }
    case 11: { /* Object Selected */
        ps2_object_t *o = ps2_live_world_find_scn_id(w, p[2]);
        return object_is_selected(w, o);
    }
    case 12: /* AI Signal (290250) */
        return p[15] >= 0 && p[15] < 256 && w->ai_signals[p[15]] != 0;
    case 13: /* Player Defeated */
        if(!valid_player(w, p[5])) {
            fprintf(stderr, "ps2 triggers: invalid defeat condition player %" PRId32 "\n", p[5]);
            return -1;
        }
        return w->players[p[5]].fBA6 == 2u;
    case 14: { /* Object Has Target */
        ps2_object_t *o = ps2_live_world_find_scn_id(w, p[2]);
        return o != NULL && o->state <= 2 && o->fCC != NULL && o->fCC->head != NULL;
    }
    case 15: { /* Object Visible */
        ps2_object_t *o = ps2_live_world_find_scn_id(w, p[2]);
        int pl = valid_player(w, p[5]) ? p[5] : w->active_player;
        return o != NULL && o->state <= 2 && ps2_live_world_on_screen(w, o) &&
               ps2_func_197F40(o, &w->players[pl]) > 0;
    }
    case 16: { /* Object Not Visible */
        ps2_object_t *o = ps2_live_world_find_scn_id(w, p[2]);
        int pl = valid_player(w, p[5]) ? p[5] : w->active_player;
        return o != NULL && (o->state > 2 || !ps2_live_world_on_screen(w, o) ||
                             ps2_func_197F40(o, &w->players[pl]) == 0);
    }
    case 19: /* Difficulty Level */
        return p[0] <= w->difficulty;
    case 18: { /* Units Garrisoned */
        ps2_object_t *o = ps2_live_world_find_scn_id(w, p[2]);
        int inside = o != NULL ? ps2_func_268530(o) : 0;
        return inside < 0 ? -1 : inside > 0 && p[0] <= inside;
    }
    default:
        return 0;
    }
}

typedef struct {
    ps2_object_t **items;
    int count;
} trig_targets_t;

static int collect_effect_targets(ps2_live_world_t *w, const ps2_scn_effect_t *e,
                                  trig_targets_t *out) {
    const int32_t *p = e->param;
    const ps2_object_list_t *lists[2] = {NULL, NULL};
    size_t capacity = 0;
    out->items = NULL;
    out->count = 0;
    if(p[4] > 0 && e->selected != NULL) {
        capacity = (size_t)p[4];
    } else if(valid_player(w, p[7])) {
        lists[0] = &w->players[p[7]].objects;
        lists[1] = &w->players[p[7]].flag1_objects;
        for(int list = 0; list < 2; ++list) {
            if(lists[list]->count > 0)
                capacity += (size_t)lists[list]->count;
        }
    }
    if(capacity == 0)
        return 0;
    /* Snapshot the original order before removals or ownership changes
     * compact the player's dense object list. */
    if(capacity > SIZE_MAX / sizeof(*out->items) ||
       (out->items = malloc(capacity * sizeof(*out->items))) == NULL) {
        fprintf(stderr, "ps2 triggers: could not collect %zu effect targets\n",
                capacity);
        return -1;
    }
    if(p[4] > 0 && e->selected != NULL) {
        int32_t k;
        for(k = 0; k < p[4]; ++k) {
            ps2_object_t *o = ps2_live_world_find_scn_id(w, e->selected[k]);
            if(o != NULL && o->state <= 2)
                out->items[out->count++] = o;
        }
    } else {
        for(int list = 0; list < 2 && lists[list] != NULL; ++list) {
            const ps2_object_list_t *lst = lists[list];
            for(int16_t i = 0; i < lst->count; ++i) {
                ps2_object_t *o = lst->items[i];
                if(o == NULL || o->master == NULL || o->state != 2)
                    continue;
                if((p[6] >= 0 && o->master->id != p[6]) ||
                   (p[6] < 0 && p[20] >= 0 && o->master->unit_class != p[20]) ||
                   (p[6] < 0 && p[20] < 0 && p[21] >= 0 &&
                    !unit_matches_filter(o, p[6], p[20], p[21])))
                    continue;
                if(!in_count_area(o, p[16], p[17], p[18], p[19]))
                    continue;
                out->items[out->count++] = o;
            }
        }
    }
    return 0;
}

/* 301A90: effects 14 and 15 only call the object's vt+80 and vt+7C, which take
 * care of its orders, sight, tile, counts and annexes. */
static int remove_or_kill_object(ps2_object_t *o, int kill) {
    if(o == NULL || o->vtable == NULL || (kill && o->state > 2))
        return 0;
    if(o->vtable->state3 == NULL || o->vtable->state7 == NULL)
        return -1;
    return kill ? o->vtable->state3(o) : o->vtable->state7(o);
}

int ps2_triggers_objective_touched(const ps2_live_world_t *w) {
    const ps2_scn_triggers_t *trigs;
    if(w == NULL || w->session == NULL || w->session->world == NULL || w->trig_enabled == NULL)
        return 0;
    trigs = &w->session->world->triggers;
    for(int32_t i = 0; i < trigs->count; ++i)
        if(trigs->triggers[i].f05 != 0 && w->trig_enabled[i] != trigs->triggers[i].enabled)
            return 1;
    return 0;
}

/* 303240 and 302E00: an objective that changes is announced, once until the
 * player reads them. */
static int objective_changes(ps2_live_world_t *w, int32_t tid) {
    const ps2_scn_triggers_t *trigs = &w->session->world->triggers;
    if(trigs->triggers[tid].f05 == 0 || w->objectives_changed != 0)
        return 0;
    w->objectives_changed = 1;
    return ps2_live_world_objective_changed(w);
}

static int exec_effect(ps2_live_world_t *w, const ps2_scn_effect_t *e) {
    const int32_t *p = e->param;
    const ps2_scn_triggers_t *trigs = &w->session->world->triggers;
    trig_targets_t tgt = {0};
    int i;

    switch(e->type) {
    case 1: /* Change Diplomacy */
        if(valid_player(w, p[7]) && valid_player(w, p[8])) {
            /* 2CE430 ignores any other stance */
            if((p[3] == 0 || p[3] == 1 || p[3] == 3) &&
               ps2_live_world_set_stance(w, p[7], p[8], p[3]) < 0)
                return -1;
        }
        break;
    case 2: /* Research Technology */
        if(valid_player(w, p[7]) &&
           ps2_func_2D34A0(&w->native_tech_views[p[7]], (int16_t)p[9]) < 0)
            return -1;
        break;
    case 6: /* Unlock Gate */
    case 7: /* Lock Gate */
        if(collect_effect_targets(w, e, &tgt) < 0)
            return -1;
        for(i = 0; i < tgt.count; ++i)
            if(ps2_live_world_lock_gate(w, tgt.items[i], e->type == 7) < 0) {
                free(tgt.items);
                return -1;
            }
        break;
    case 17: /* Unload */
    case 22: /* Stop Unit */
        if(collect_effect_targets(w, e, &tgt) < 0)
            return -1;
        for(i = 0; i < tgt.count; ++i) {
            ps2_object_t *u = tgt.items[i];
            if(u->master == NULL || (e->type == 22 && u->master->type == 60))
                continue;
            if((e->type == 17
                    ? ps2_live_world_unload_effect(w, u, (float)p[14], (float)p[15])
                    : ps2_live_world_stop_object(w, u)) < 0) {
                free(tgt.items);
                return -1;
            }
        }
        break;
    case 3:  /* Send Chat */
    case 20: /* Display Instructions */
        {
            char *destination = w->chat_text;
            char instruction_copy[512];
            size_t capacity = sizeof w->chat_text;
            if(e->type == 3 && p[7] != w->active_player)
                break;
            if(e->type == 20) {
                int slot = p[22] >= 0 && p[22] < 3 ? p[22] : 0;
                destination = slot == 0 ? w->instruction_text
                                        : w->instruction_extra[slot - 1];
                capacity = sizeof w->instruction_text;
            }
            const char *text = p[10] > 0 ? ps2_ui_string((unsigned)p[10]) : "";
            if(text[0] == '\0')
                text = e->text;
            if(text == NULL || text[0] == '\0') {
                if(e->type == 20)
                    destination[0] = '\0';
                break;
            }
            if(e->type == 20) {
                size_t length = strlen(text);
                if(length >= sizeof instruction_copy)
                    length = sizeof instruction_copy - 1;
                memcpy(instruction_copy, text, length);
                instruction_copy[length] = '\0';
                text = instruction_copy;
            }
            sanitize_text(destination, capacity, text);
            if(e->type == 3 &&
               ps2_live_world_record_message(w, destination) < 0)
                return -1;
            if(e->type == 3)
                w->instruction_timer_ms = PS2_LIVE_CHAT_MS;
            else /* 245F90: seconds; without them it stays until cleared */
                w->instruction_left_ms[p[22] >= 0 && p[22] < 3 ? p[22] : 0] =
                    p[12] > 0 ? p[12] * 1000 : 0;
            w->audio_events |= PS2_LIVE_AUDIO_BANNER;
        }
        break;
    case 21: /* Clear Instructions */
        if(p[22] > 0 && p[22] < 3)
            w->instruction_extra[p[22] - 1][0] = '\0';
        else
            w->instruction_text[0] = '\0';
        break;
    case 10: /* AI Script Goal: only the computer player's vt+0x14C (2E1700)
              * does anything, and it records the event for every script. */
        if(valid_player(w, p[7]) && p[7] != w->active_player &&
           p[0] >= 0 && p[0] < 256)
            w->ai_events[p[0]] = 1u;
        break;
    case 5: /* Tribute */
        if(valid_player(w, p[7]) && valid_player(w, p[8])) {
            ps2_object_player_t *donor = &w->players[p[7]];
            ps2_object_player_t *recipient = &w->players[p[8]];
            float amount = (float)p[1];
            if(p[2] < 0 || p[2] > INT16_MAX ||
               (size_t)p[2] >= donor->resource_count ||
               (size_t)p[2] >= recipient->resource_count ||
               donor->resources == NULL || recipient->resources == NULL) {
                fprintf(stderr, "ps2 triggers: invalid tribute resource %" PRId32 "\n", p[2]);
                return -1;
            }
            if(donor->resources[p[2]] < amount)
                amount = donor->resources[p[2]];
            if(ps2_func_204160(recipient, (int16_t)p[2], amount, 1) < 0 ||
               ps2_func_204160(donor, (int16_t)p[2], -amount, 1) < 0 ||
               ps2_func_204160(donor, 0x35, amount, 1) < 0 ||
               ps2_func_204160(donor, 0xaf, amount, 1) < 0)
                return -1;
            if(p[8] >= 1 && p[8] <= 8 &&
               ps2_func_204160(donor, (int16_t)(0x65 + p[8]), amount, 1) < 0)
                return -1;
            if(ps2_func_204160(recipient, 0xab, amount, 1) < 0)
                return -1;
            if(p[7] >= 1 && p[7] <= 8 &&
               ps2_func_204160(recipient, (int16_t)(0x9b + p[7]), amount, 1) < 0)
                return -1;
        }
        break;
    case 8: /* Activate Trigger */
        if(p[13] >= 0 && p[13] < trigs->count && w->trig_enabled != NULL) {
            if(w->trig_enabled[p[13]] != PS2_TRIGGER_ACTIVE) {
                if(objective_changes(w, p[13]) < 0)
                    return -1;
                w->trig_start_ms[p[13]] = w->world_time_ms - w->trig_start_ms[p[13]];
                w->trig_enabled[p[13]] = PS2_TRIGGER_ACTIVE;
            }
        }
        break;
    case 9: /* Deactivate Trigger */
        if(p[13] >= 0 && p[13] < trigs->count && w->trig_enabled != NULL) {
            if(w->trig_enabled[p[13]] != PS2_TRIGGER_DISABLED &&
               objective_changes(w, p[13]) < 0)
                return -1;
            if(w->trig_enabled[p[13]] == PS2_TRIGGER_ACTIVE)
                w->trig_start_ms[p[13]] = w->world_time_ms - w->trig_start_ms[p[13]];
            w->trig_enabled[p[13]] = PS2_TRIGGER_DISABLED;
        }
        break;
    case 11: /* Create Object */
        if(valid_player(w, p[7]) && p[6] >= 0 && p[14] >= 0 && p[15] >= 0) {
            if(p[6] > INT16_MAX ||
               ps2_live_world_spawn_unit(w, p[7], (int16_t)p[6],
                                         (float)p[14] + 0.5f, (float)p[15] + 0.5f,
                                         0.0f, 2) == NULL) {
                fprintf(stderr, "ps2 triggers: could not create scenario object %" PRId32
                                " for player %" PRId32 "\n",
                        p[6], p[7]);
                return -1;
            }
        }
        break;
    case 19: /* Patrol: 19F960, back and forth from where each one is */
        if(p[14] < 0 || p[15] < 0)
            break;
        if(collect_effect_targets(w, e, &tgt) < 0)
            return -1;
        for(i = 0; i < tgt.count; ++i)
            if(ps2_live_world_patrol(w, tgt.items[i], (float)p[14], (float)p[15]) < 0) {
                free(tgt.items);
                return -1;
            }
        break;
    case 23: /* Shows the order buttons that a new player does not see at first
              * (252D20); this port always shows them. */
        break;
    case 12: /* Task Object */
        if(collect_effect_targets(w, e, &tgt) < 0)
            return -1;
        if(p[5] >= 0) { /* the place is an object */
            ps2_object_t *place = ps2_live_world_find_scn_id(w, p[5]);
            for(i = 0; place != NULL && i < tgt.count; ++i) {
                ps2_object_t *u = tgt.items[i];
                if(u != place && u->fCC != NULL && u->master != NULL &&
                   u->master->type != 60 && u->master->speed > 0.0f)
                    (void)ps2_func_13A280(u, place, -1, place->x, place->y, place->z,
                                          &w->action_queue_view);
            }
        } else if(p[14] >= 0 && p[15] >= 0) {
            for(i = 0; i < tgt.count; ++i) {
                ps2_object_t *u = tgt.items[i];
                if(u->fCC != NULL && u->master != NULL && u->master->speed > 0.0f) {
                    float gx = (float)p[14] + 0.5f + (float)((i % 3) - 1) * 0.6f;
                    float gy = (float)p[15] + 0.5f + (float)((i / 3) - 1) * 0.6f;
                    (void)ps2_func_13A280(u, NULL, -1, gx, gy, u->z, &w->action_queue_view);
                }
            }
        }
        break;
    case 13: /* Declare Victory: 204A90. Scenarios award several allies in a
              * row, and some name slots that have no player. */
        ps2_live_world_award_victory(w, p[7]);
        break;
    case 14: /* Kill Object */
    case 15: /* Remove Object */
        if(collect_effect_targets(w, e, &tgt) < 0)
            return -1;
        for(i = 0; i < tgt.count; ++i)
            if(remove_or_kill_object(tgt.items[i], e->type == 14) < 0) {
                free(tgt.items);
                return -1;
            }
        break;
    case 16: /* Change View */
        if(p[7] == w->active_player && p[14] >= 0 && p[15] >= 0) {
            w->pending_cam_x = (float)p[14] + 0.5f;
            w->pending_cam_y = (float)p[15] + 0.5f;
            w->has_pending_cam = 1u;
        }
        break;
    case 18: /* Change Ownership */
        if(valid_player(w, p[8])) {
            if(collect_effect_targets(w, e, &tgt) < 0)
                return -1;
            for(i = 0; i < tgt.count; ++i)
                if(ps2_live_world_change_owner(w, tgt.items[i], p[8]) < 0) {
                    free(tgt.items);
                    return -1;
                }
        }
        break;
    default:
        break;
    }
    free(tgt.items);
    return 0;
}

static int load_trigger_runtime(ps2_live_world_t *w, const ps2_scn_triggers_t *trigs) {
    uint8_t *states = NULL;
    uint32_t *starts = NULL;
    int32_t *seconds = NULL;
    if(trigs->count < 0 || (trigs->count > 0 && trigs->triggers == NULL) ||
       (size_t)trigs->count > SIZE_MAX / sizeof *starts)
        goto failed;
    if(trigs->count > 0) {
        states = calloc((size_t)trigs->count, sizeof *states);
        starts = calloc((size_t)trigs->count, sizeof *starts);
        seconds = calloc((size_t)trigs->count, sizeof *seconds);
        if(states == NULL || starts == NULL || seconds == NULL)
            goto failed;
        for(int32_t i = 0; i < trigs->count; ++i) {
            const ps2_scn_trigger_t *t = &trigs->triggers[i];
            if(t->enabled < PS2_TRIGGER_DISABLED || t->enabled > PS2_TRIGGER_ERROR ||
               t->f38 < 0)
                goto failed;
            states[i] = (uint8_t)t->enabled;
            starts[i] = states[i] == PS2_TRIGGER_ACTIVE ? w->world_time_ms : 0u;
            seconds[i] = t->f38;
        }
    }
    ps2_triggers_release(w);
    w->trig_enabled = states;
    w->trig_start_ms = starts;
    w->trig_elapsed_s = seconds;
    return 0;
failed:
    free(states);
    free(starts);
    free(seconds);
    fprintf(stderr, "ps2 triggers: invalid or unallocatable runtime state\n");
    return -1;
}

int ps2_triggers_init(ps2_live_world_t *w) {
    if(w == NULL || w->session == NULL || w->session->world == NULL) {
        fprintf(stderr, "ps2 triggers: initialization requires a scenario\n");
        return -1;
    }
    if(load_trigger_runtime(w, &w->session->world->triggers) < 0)
        return -1;
    w->trigger_accum_ms = TRIG_TICK_INTERVAL_MS;
    return 0;
}

int ps2_triggers_text(const ps2_live_world_t *w, int index, char *out, size_t size) {
    const ps2_scn_triggers_t *all = &w->session->world->triggers;
    for(int32_t i = 0; i < all->count; ++i)
        for(int32_t j = 0; j < all->triggers[i].effect_count; ++j) {
            const ps2_scn_effect_t *e = &all->triggers[i].effects[j];
            const char *text;
            char copy[512];
            if((e->type != 3 && e->type != 20) || index-- > 0)
                continue;
            text = e->param[10] > 0 ? ps2_ui_string((unsigned)e->param[10]) : "";
            if(text[0] == '\0')
                text = e->text != NULL ? e->text : "";
            if(e->type == 20) {
                snprintf(copy, sizeof copy, "%s", text);
                text = copy;
            }
            sanitize_text(out, size, text);
            return 1;
        }
    return 0;
}

void ps2_triggers_restart_texts(ps2_live_world_t *w) {
    const ps2_scn_triggers_t *all = &w->session->world->triggers;
    char text[1024];
    int index = 0;
    memset(w->instruction_left_ms, 0, sizeof w->instruction_left_ms);
    memset(w->chat_left_ms, 0, sizeof w->chat_left_ms);
    w->chat_left_ms[0] = w->instruction_timer_ms;
    for(int32_t i = 0; i < all->count; ++i)
        for(int32_t j = 0; j < all->triggers[i].effect_count; ++j) {
            const ps2_scn_effect_t *e = &all->triggers[i].effects[j];
            int slot = e->param[22] >= 0 && e->param[22] < 3 ? e->param[22] : 0;
            if(e->type != 3 && e->type != 20)
                continue;
            if(ps2_triggers_text(w, index++, text, sizeof text) != 0 && e->type == 20 &&
               e->param[12] > 0 && text[0] != '\0' &&
               strcmp(text, slot == 0 ? w->instruction_text : w->instruction_extra[slot - 1]) == 0)
                w->instruction_left_ms[slot] = e->param[12] * 1000;
        }
}

int ps2_triggers_save(const ps2_live_world_t *w, uint8_t **data, size_t *size) {
    ps2_scn_triggers_t snapshot;
    ps2_scn_trigger_t *triggers = NULL;
    int result;
    if(w == NULL || w->session == NULL || w->session->world == NULL)
        goto failed;
    snapshot = w->session->world->triggers;
    if(snapshot.count < 0 ||
       (size_t)snapshot.count > SIZE_MAX / sizeof *triggers ||
       (snapshot.count > 0 && (snapshot.triggers == NULL || w->trig_enabled == NULL ||
        w->trig_start_ms == NULL || w->trig_elapsed_s == NULL)))
        goto failed;
    if(snapshot.count > 0) {
        triggers = malloc((size_t)snapshot.count * sizeof *triggers);
        if(triggers == NULL)
            goto failed;
        memcpy(triggers, snapshot.triggers, (size_t)snapshot.count * sizeof *triggers);
        snapshot.triggers = triggers;
        for(int32_t i = 0; i < snapshot.count; ++i) {
            uint64_t seconds = trigger_elapsed_ms(w, i) / 1000u;
            if(seconds > INT32_MAX || w->trig_enabled[i] > PS2_TRIGGER_ERROR)
                goto failed;
            triggers[i].enabled = w->trig_enabled[i];
            triggers[i].f38 = (int32_t)seconds;
        }
    }
    result = ps2_scn_triggers_encode(&snapshot, data, size);
    free(triggers);
    return result;
failed:
    free(triggers);
    fprintf(stderr, "ps2 triggers: cannot capture trigger runtime\n");
    return -1;
}

static int same_string(const char *a, const char *b) {
    return a == NULL || b == NULL ? a == b : strcmp(a, b) == 0;
}

static int same_order(const int32_t *a, const int32_t *b, int32_t count) {
    for(int32_t i = 0; i < count; ++i)
        if((a != NULL ? a[i] : i) != (b != NULL ? b[i] : i))
            return 0;
    return 1;
}

static int same_trigger_definition(const ps2_scn_triggers_t *a,
                                    const ps2_scn_triggers_t *b) {
    if(memcmp(&a->version, &b->version, sizeof a->version) != 0 ||
       a->f04 != b->f04 || a->count != b->count ||
       (a->count > 0 && (a->triggers == NULL || b->triggers == NULL)) ||
       !same_order(a->order, b->order, a->count))
        return 0;
    for(int32_t i = 0; i < a->count; ++i) {
        const ps2_scn_trigger_t *x = &a->triggers[i], *y = &b->triggers[i];
        if(x->looping != y->looping || x->f05 != y->f05 ||
           x->f08 != y->f08 || x->f10 != y->f10 ||
           !same_string(x->description, y->description) || !same_string(x->name, y->name) ||
           x->effect_count != y->effect_count || x->condition_count != y->condition_count ||
           (x->effect_count > 0 && (x->effects == NULL || y->effects == NULL)) ||
           (x->condition_count > 0 && (x->conditions == NULL || y->conditions == NULL)) ||
           !same_order(x->effect_order, y->effect_order, x->effect_count) ||
           !same_order(x->condition_order, y->condition_order, x->condition_count))
            return 0;
        for(int32_t j = 0; j < x->effect_count; ++j) {
            const ps2_scn_effect_t *e = &x->effects[j], *f = &y->effects[j];
            if(e->type != f->type || memcmp(e->param, f->param, sizeof e->param) != 0 ||
               !same_string(e->text, f->text) || !same_string(e->sound, f->sound))
                return 0;
            if(e->param[4] > 0 &&
               (e->selected == NULL || f->selected == NULL ||
                memcmp(e->selected, f->selected, (size_t)e->param[4] * sizeof *e->selected) != 0))
                return 0;
        }
        for(int32_t j = 0; j < x->condition_count; ++j) {
            const ps2_scn_condition_t *c = &x->conditions[j], *d = &y->conditions[j];
            if(c->type != d->type || memcmp(c->param, d->param, sizeof c->param) != 0)
                return 0;
        }
    }
    return 1;
}

int ps2_triggers_restore(ps2_live_world_t *w, const uint8_t *data, size_t size) {
    ps2_scn_triggers_t saved = {0};
    size_t consumed;
    int result = -1;
    if(w == NULL || w->session == NULL || w->session->world == NULL) {
        fprintf(stderr, "ps2 triggers: restore requires a scenario\n");
        return -1;
    }
    if(ps2_scn_triggers_decode(data, size, &saved, &consumed) < 0)
        return -1;
    if(consumed != size || !same_trigger_definition(&saved, &w->session->world->triggers)) {
        fprintf(stderr, "ps2 triggers: saved block does not match scenario trigger definitions\n");
    } else {
        result = load_trigger_runtime(w, &saved);
        if(result == 0)
            w->trigger_accum_ms = 0u;
    }
    ps2_scn_triggers_release(&saved);
    return result;
}

void ps2_triggers_release(ps2_live_world_t *w) {
    if(w == NULL)
        return;
    free(w->trig_enabled);
    free(w->trig_start_ms);
    free(w->trig_elapsed_s);
    w->trig_enabled = NULL;
    w->trig_start_ms = NULL;
    w->trig_elapsed_s = NULL;
}

int ps2_triggers_tick(ps2_live_world_t *w, uint32_t dt_ms) {
    const ps2_scn_triggers_t *trigs;
    int32_t oi;
    int fired = 0;

    if(w == NULL || w->session == NULL || w->session->world == NULL)
        return -1;
    if(w->instruction_timer_ms > 0u) {
        if(dt_ms >= w->instruction_timer_ms) {
            w->instruction_timer_ms = 0u;
            w->chat_text[0] = '\0';
        } else {
            w->instruction_timer_ms -= dt_ms;
        }
    }
    for(int i = 0; i < 3; ++i)
        if(w->instruction_left_ms[i] > 0) {
            w->instruction_left_ms[i] -= (int32_t)dt_ms;
            if(w->instruction_left_ms[i] <= 0)
                w->instruction_left_ms[i] = -1;
        }
    for(int i = 0; i < PS2_LIVE_CHAT_LINES; ++i)
        w->chat_left_ms[i] -= w->chat_left_ms[i] < dt_ms ? w->chat_left_ms[i] : dt_ms;
    trigs = &w->session->world->triggers;
    if(trigs->count <= 0 || trigs->triggers == NULL || w->trig_enabled == NULL)
        return 0;

    w->trigger_accum_ms += dt_ms;
    if(w->trigger_accum_ms < TRIG_TICK_INTERVAL_MS)
        return 0;
    w->trigger_accum_ms = 0u;

    for(oi = 0; oi < trigs->count; ++oi) {
        int32_t tid = (trigs->order != NULL) ? trigs->order[oi] : oi;
        const ps2_scn_trigger_t *t;
        int all_ok = 1;
        int32_t ci, ei;

        if(tid < 0 || tid >= trigs->count || w->trig_enabled[tid] != PS2_TRIGGER_ACTIVE)
            continue;
        t = &trigs->triggers[tid];
        for(ci = 0; ci < t->condition_count; ++ci) {
            int32_t cid = (t->condition_order != NULL) ? t->condition_order[ci] : ci;
            if(cid < 0 || cid >= t->condition_count)
                continue;
            int result = eval_condition(w, tid, &t->conditions[cid]);
            if(result < 0)
                return -1;
            if(!result) {
                all_ok = 0;
                break;
            }
        }
        if(!all_ok)
            continue;

        for(ei = 0; ei < t->effect_count; ++ei) {
            int32_t eid = (t->effect_order != NULL) ? t->effect_order[ei] : ei;
            if(eid < 0 || eid >= t->effect_count)
                continue;
            if(exec_effect(w, &t->effects[eid]) < 0)
                return -1;
        }
        if(!t->looping) {
            if(w->trig_enabled[tid] != PS2_TRIGGER_COMPLETED && objective_changes(w, tid) < 0)
                return -1;
            w->trig_enabled[tid] = PS2_TRIGGER_COMPLETED;
            w->trig_start_ms[tid] = 0u;
        } else {
            w->trig_start_ms[tid] =
                w->trig_enabled[tid] == PS2_TRIGGER_ACTIVE ? w->world_time_ms : 0u;
        }
        w->trig_elapsed_s[tid] = 0;
        ++w->triggers_fired;
        ++fired;
    }
    return fired;
}
