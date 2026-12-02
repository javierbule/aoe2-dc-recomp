#include "ps2_triggers.h"
#include "ps2_combat.h"
#include "ps2_live_world.h"
#include "ps2_math.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __clang__
#pragma STDC FP_CONTRACT OFF
#endif

enum {
    TRIG_TICK_INTERVAL_MS = 250,
    TRIG_DIFFICULTY_NORMAL = 1
};

static void sanitize_text(char *dst, size_t cap, const char *src) {
    size_t i = 0;
    if(dst == NULL || cap == 0)
        return;
    if(src == NULL) {
        dst[0] = '\0';
        return;
    }
    while(*src != '\0' && i + 1 < cap) {
        unsigned char c = (unsigned char)*src++;
        if(c == '\r' || c == '\n' || c == '\t')
            c = ' ';
        else if(c < 32u || c >= 127u)
            c = ' ';
        if(c == ' ' && i > 0 && dst[i - 1] == ' ')
            continue;
        dst[i++] = (char)c;
    }
    while(i > 0 && dst[i - 1] == ' ')
        --i;
    dst[i] = '\0';
}

static int valid_player(const ps2_live_world_t *w, int32_t p) {
    return p >= 0 && (size_t)p < w->registry.player_count && p < PS2_SCN_MAX_PLAYERS;
}

static int valid_area(int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    return x0 >= 0 && y0 >= 0 && x1 >= 0 && y1 >= 0;
}

static void norm_area(int32_t *x0, int32_t *y0, int32_t *x1, int32_t *y1) {
    int32_t t;
    if(*x0 > *x1) { t = *x0; *x0 = *x1; *x1 = t; }
    if(*y0 > *y1) { t = *y0; *y0 = *y1; *y1 = t; }
}

static int in_area(const ps2_object_t *o, int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    int32_t tx, ty;
    if(!valid_area(x0, y0, x1, y1))
        return 1;
    norm_area(&x0, &y0, &x1, &y1);
    tx = (int32_t)floorf(o->x);
    ty = (int32_t)floorf(o->y);
    return tx >= x0 && tx <= x1 && ty >= y0 && ty <= y1;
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

static int count_matching_objects(ps2_live_world_t *w, int32_t player, int32_t master_id,
                                  int32_t unit_group, int32_t unit_type,
                                  int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    const ps2_object_list_t *lst;
    int count = 0;
    int16_t i;
    if(!valid_player(w, player))
        return 0;
    lst = &w->players[player].objects;
    for(i = 0; i < lst->count; ++i) {
        const ps2_object_t *o = lst->items[i];
        if(!unit_matches_filter(o, master_id, unit_group, unit_type))
            continue;
        if(!in_area(o, x0, y0, x1, y1))
            continue;
        ++count;
    }
    return count;
}

static int object_is_selected(const ps2_live_world_t *w, const ps2_object_t *o) {
    int i;
    if(o == NULL || o->state > 2)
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
        return o != NULL && o->state <= 2 && in_area(o, p[9], p[10], p[11], p[12]);
    }
    case 2: { /* Bring Object to Object */
        ps2_object_t *a = ps2_live_world_find_scn_id(w, p[2]);
        ps2_object_t *b = ps2_live_world_find_scn_id(w, p[3]);
        float dx, dy;
        if(a == NULL || b == NULL || a->state > 2 || b->state > 2)
            return 0;
        dx = a->x - b->x;
        dy = a->y - b->y;
        return (dx * dx + dy * dy) <= (2.5f * 2.5f);
    }
    case 3: { /* Own Objects */
        int qty = p[0] > 0 ? p[0] : 1;
        return count_matching_objects(w, p[5], p[4], p[13], p[14], -1, -1, -1, -1) >= qty;
    }
    case 4: { /* Own Fewer Objects */
        int qty = p[0] >= 0 ? p[0] : 0;
        return count_matching_objects(w, p[5], p[4], p[13], p[14], -1, -1, -1, -1) <= qty;
    }
    case 5: { /* Objects in Area */
        int qty = p[0] > 0 ? p[0] : 1;
        return count_matching_objects(w, p[5], p[4], p[13], p[14],
                                      p[9], p[10], p[11], p[12]) >= qty;
    }
    case 6: { /* Destroy Object */
        ps2_object_t *o = ps2_live_world_find_scn_id(w, p[2]);
        return o == NULL || o->state >= 3 || o->hitpoints <= 0.0f;
    }
    case 7: { /* Capture Object */
        ps2_object_t *o = ps2_live_world_find_scn_id(w, p[2]);
        return o != NULL && o->state <= 2 && o->owner != NULL && o->owner->number == p[5];
    }
    case 8: { /* Accumulate Attribute */
        int attr = p[1];
        if(!valid_player(w, p[5]) || attr < 0 || attr >= PS2_LIVE_PLAYER_RESOURCE_COUNT)
            return 0;
        return w->players[p[5]].resources[attr] >= (float)p[0];
    }
    case 10: { /* Timer */
        uint32_t wait_ms = p[7] > 0 ? (uint32_t)p[7] * 1000u : 0u;
        return (w->world_time_ms - w->trig_start_ms[trig_idx]) >= wait_ms;
    }
    case 11: { /* Object Selected */
        ps2_object_t *o = ps2_live_world_find_scn_id(w, p[2]);
        return object_is_selected(w, o);
    }
    case 13: /* Player Defeated */
        return count_matching_objects(w, p[5], -1, -1, -1, -1, -1, -1, -1) == 0;
    case 14: { /* Object Has Target */
        ps2_object_t *o = ps2_live_world_find_scn_id(w, p[2]);
        return o != NULL && o->state <= 2 && o->fCC != NULL && o->fCC->head != NULL;
    }
    case 15: { /* Object Visible */
        ps2_object_t *o = ps2_live_world_find_scn_id(w, p[2]);
        int pl = valid_player(w, p[5]) ? p[5] : w->active_player;
        return o != NULL && o->state <= 2 && ps2_func_197F40(o, &w->players[pl]) > 0;
    }
    case 16: { /* Object Not Visible */
        ps2_object_t *o = ps2_live_world_find_scn_id(w, p[2]);
        int pl = valid_player(w, p[5]) ? p[5] : w->active_player;
        return o == NULL || o->state > 2 || ps2_func_197F40(o, &w->players[pl]) == 0;
    }
    case 19: /* Difficulty Level */
        return p[0] == TRIG_DIFFICULTY_NORMAL;
    default:
        return 0;
    }
}

typedef struct {
    ps2_object_t *items[64];
    int count;
} trig_targets_t;

static void collect_effect_targets(ps2_live_world_t *w, const ps2_scn_effect_t *e,
                                   trig_targets_t *out) {
    const int32_t *p = e->param;
    out->count = 0;
    if(p[4] > 0 && e->selected != NULL) {
        int32_t k;
        for(k = 0; k < p[4] && out->count < 64; ++k) {
            ps2_object_t *o = ps2_live_world_find_scn_id(w, e->selected[k]);
            if(o != NULL && o->state <= 2)
                out->items[out->count++] = o;
        }
        return;
    }
    if(valid_player(w, p[7])) {
        const ps2_object_list_t *lst = &w->players[p[7]].objects;
        int16_t i;
        for(i = 0; i < lst->count && out->count < 64; ++i) {
            ps2_object_t *o = lst->items[i];
            if(!unit_matches_filter(o, p[6], -1, p[21]))
                continue;
            if(!in_area(o, p[16], p[17], p[18], p[19]))
                continue;
            out->items[out->count++] = o;
        }
    }
}

static void transfer_owner(ps2_live_world_t *w, ps2_object_t *o, int new_player) {
    ps2_object_player_t *old_pl, *new_pl;
    if(o == NULL || o->owner == NULL || !valid_player(w, new_player))
        return;
    old_pl = o->owner;
    if(old_pl->number == new_player)
        return;
    new_pl = &w->players[new_player];
    if(o->vtable != NULL && o->vtable->remove_vision != NULL)
        (void)o->vtable->remove_vision(o, old_pl, 0, -1, 0);
    (void)ps2_func_207890(old_pl, o, 0, 0, o->player_index);
    o->owner = new_pl;
    o->player_index = (int16_t)ps2_func_2077B0(new_pl, o, 0, 0);
    if(o->vtable != NULL && o->vtable->reveal != NULL)
        (void)o->vtable->reveal(o, new_pl, 0, -1, 0);
}

static void remove_or_kill_object(ps2_live_world_t *w, ps2_object_t *o, int kill) {
    if(o == NULL || o->state > 2)
        return;
    if(kill) {
        o->hitpoints = 0.0f;
        o->state = 3;
    } else {
        if(o->owner != NULL && o->vtable != NULL && o->vtable->remove_vision != NULL)
            (void)o->vtable->remove_vision(o, o->owner, 0, -1, 0);
        if(w->obs_view != NULL && o->master != NULL && o->master->obstruction_kind != 0)
            (void)ps2_func_1EDF20(w->obs_view, o);
        if(o->owner != NULL)
            (void)ps2_func_207890(o->owner, o, 0, 0, o->player_index);
        o->hitpoints = 0.0f;
        o->state = 5;
    }
}

static int exec_effect(ps2_live_world_t *w, const ps2_scn_effect_t *e) {
    const int32_t *p = e->param;
    const ps2_scn_triggers_t *trigs = &w->session->world->triggers;
    trig_targets_t tgt;
    int i;

    switch(e->type) {
    case 1: /* Change Diplomacy */
        if(valid_player(w, p[7]) && valid_player(w, p[8])) {
            uint8_t dip = (uint8_t)(p[3] >= 0 ? p[3] : 0);
            w->diplomacy[p[7]][p[8]] = dip;
            w->players[p[7]].relations[p[8]] = (dip == 0 || p[7] == p[8]) ? 1 : 0;
        }
        break;
    case 2: /* Research Technology (safe gate if scenario pre-researches) */
    case 6: /* Unlock Gate */
    case 7: /* Lock Gate */
        break;
    case 3:  /* Send Chat */
    case 20: /* Display Instructions */
        if(e->text != NULL && e->text[0] != '\0') {
            sanitize_text(w->instruction_text, sizeof w->instruction_text, e->text);
            if(e->type == 3 &&
               ps2_live_world_record_message(w, w->instruction_text) < 0)
                return -1;
            w->instruction_timer_ms = p[12] > 0 ? (uint32_t)p[12] * 1000u : 12000u;
            w->audio_events |= PS2_LIVE_AUDIO_BANNER;
        }
        break;
    case 21: /* Clear Instructions */
        w->instruction_text[0] = '\0';
        w->instruction_timer_ms = 0;
        break;
    case 5: /* Tribute */
        if(valid_player(w, p[7]) && valid_player(w, p[8]) && p[1] >= 0 && p[0] != 0) {
            (void)ps2_func_204160(&w->players[p[7]], (int16_t)p[1], -(float)p[0], 1);
            (void)ps2_func_204160(&w->players[p[8]], (int16_t)p[1], (float)p[0], 1);
        }
        break;
    case 8: /* Activate Trigger */
        if(p[13] >= 0 && p[13] < trigs->count && w->trig_enabled != NULL) {
            w->trig_enabled[p[13]] = 1u;
            w->trig_start_ms[p[13]] = w->world_time_ms;
        }
        break;
    case 9: /* Deactivate Trigger */
        if(p[13] >= 0 && p[13] < trigs->count && w->trig_enabled != NULL)
            w->trig_enabled[p[13]] = 0u;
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
    case 12: /* Task Object */
    case 19: /* Patrol */
        collect_effect_targets(w, e, &tgt);
        if(p[14] >= 0 && p[15] >= 0) {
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
    case 13: /* Declare Victory */
        if(p[7] == w->active_player) {
            w->outcome = 1;
            w->audio_events |= PS2_LIVE_AUDIO_OUTCOME;
        } else if(w->outcome == 0 && valid_player(w, p[7]) &&
                  w->players[w->active_player].relations[p[7]] == 0) {
            w->outcome = -1;
            w->audio_events |= PS2_LIVE_AUDIO_OUTCOME;
        }
        break;
    case 14: /* Kill Object */
    case 15: /* Remove Object */
        collect_effect_targets(w, e, &tgt);
        for(i = 0; i < tgt.count; ++i)
            remove_or_kill_object(w, tgt.items[i], e->type == 14);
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
            collect_effect_targets(w, e, &tgt);
            for(i = 0; i < tgt.count; ++i)
                transfer_owner(w, tgt.items[i], p[8]);
        }
        break;
    default:
        break;
    }
    return 0;
}

int ps2_triggers_init(ps2_live_world_t *w) {
    const ps2_scn_triggers_t *trigs;
    int32_t i;
    if(w == NULL || w->session == NULL || w->session->world == NULL)
        return -1;
    trigs = &w->session->world->triggers;
    if(trigs->count > 0 && trigs->triggers != NULL) {
        w->trig_enabled = calloc((size_t)trigs->count, sizeof(uint8_t));
        w->trig_start_ms = calloc((size_t)trigs->count, sizeof(uint32_t));
        if(w->trig_enabled == NULL || w->trig_start_ms == NULL)
            return -1;
        for(i = 0; i < trigs->count; ++i) {
            w->trig_enabled[i] = trigs->triggers[i].enabled != 0 ? 1u : 0u;
            w->trig_start_ms[i] = 0u;
        }
    }
    if(w->session->world->scenario.instructions != NULL &&
       w->session->world->scenario.instructions[0] != '\0') {
        sanitize_text(w->objective_text, sizeof w->objective_text,
                      w->session->world->scenario.instructions);
    } else {
        snprintf(w->objective_text, sizeof w->objective_text,
                 "Cumple los objetivos del escenario");
    }
    w->trigger_accum_ms = TRIG_TICK_INTERVAL_MS;
    return 0;
}

void ps2_triggers_release(ps2_live_world_t *w) {
    if(w == NULL)
        return;
    free(w->trig_enabled);
    free(w->trig_start_ms);
    w->trig_enabled = NULL;
    w->trig_start_ms = NULL;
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
            w->instruction_text[0] = '\0';
        } else {
            w->instruction_timer_ms -= dt_ms;
        }
    }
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

        if(tid < 0 || tid >= trigs->count || !w->trig_enabled[tid])
            continue;
        t = &trigs->triggers[tid];
        for(ci = 0; ci < t->condition_count; ++ci) {
            int32_t cid = (t->condition_order != NULL) ? t->condition_order[ci] : ci;
            if(cid < 0 || cid >= t->condition_count)
                continue;
            if(!eval_condition(w, tid, &t->conditions[cid])) {
                all_ok = 0;
                break;
            }
        }
        if(!all_ok)
            continue;

        if(!t->looping)
            w->trig_enabled[tid] = 0u;
        else
            w->trig_start_ms[tid] = w->world_time_ms;
        for(ei = 0; ei < t->effect_count; ++ei) {
            int32_t eid = (t->effect_order != NULL) ? t->effect_order[ei] : ei;
            if(eid < 0 || eid >= t->effect_count)
                continue;
            if(exec_effect(w, &t->effects[eid]) < 0)
                return -1;
        }
        ++w->triggers_fired;
        ++fired;
    }
    return fired;
}
