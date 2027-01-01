#ifdef __clang__
#pragma STDC FP_CONTRACT OFF
#endif
#include "ps2_ai_script.h"
#include "ps2_ai_site.h"
#include "ps2_ai_units.h"
#include "ps2_combat.h"
#include "ps2_live_world.h"
#include "ps2_math.h"
#include "ps2_random.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* What a computer does when something of its own is hit (2B66B0). */

enum { MAX_FORCE = 50 };

static int defence_error(const char *what) {
    fprintf(stderr, "ps2 ai defence: %s\n", what);
    return -1;
}

void ps2_ai_script_attacked(ps2_ai_player_t *ai, const ps2_object_t *victim,
                            const ps2_object_t *attacker) {
    ps2_ai_script_t *s = ai != NULL ? ai->script : NULL;
    if(s == NULL || s->heard_count >= (int)(sizeof s->heard / sizeof *s->heard))
        return;
    for(int i = 0; i < s->heard_count; ++i)
        if(s->heard[i][0] == victim->id)
            return;
    s->heard[s->heard_count][0] = (int16_t)victim->id;
    s->heard[s->heard_count++][1] = (int16_t)attacker->id;
}

void ps2_ai_script_killed(ps2_ai_player_t *ai, int by) { /* event 0x209 */
    if(ai != NULL)
        ps2_ai_script_feel(ai->script, by, 0, 10, 1);
}

static ps2_object_t *town_centre(const ps2_live_world_t *w, int player) {
    const ps2_object_list_t *own = &w->players[player].objects;
    for(int16_t i = 0; i < own->count; ++i)
        if(own->items[i] != NULL && own->items[i]->master != NULL && own->items[i]->state == 2 &&
           own->items[i]->master->id == 109)
            return own->items[i];
    return NULL;
}

static float distance(const ps2_object_t *a, const ps2_object_t *b) {
    float d;
    return ps2_func_2690D0(a, b, &d) < 0 ? INFINITY : d;
}

static int is_ship(const ps2_object_t *o) {
    const int c = o->master->unit_class;
    return c == 2 || (c >= 0x14 && c <= 0x16) || c == 0x35;
}

/* What 2B7BB0 counts against a ship. */
static int fights_ships(const ps2_object_t *o) {
    const int c = o->master->unit_class;
    return is_ship(o) || c == 0x12 || c == 0xD || c == 0x36;
}

static int alive(const ps2_object_t *o) {
    return o != NULL && o->master != NULL && o->owner != NULL && o->state == 2 &&
           o->f1C == NULL;
}

static const ps2_object_t *target_of(const ps2_object_t *o, int kind) {
    const ps2_action_state_t *a = o->fCC != NULL && o->fCC->head != NULL ?
        o->fCC->head->action : NULL;
    return a != NULL && (kind < 0 || a->kind == kind) ? a->target : NULL;
}

/* Already fighting something that is not a wall. */
static int is_fighting(const ps2_object_t *o) {
    const ps2_object_t *t = target_of(o, -1);
    return t != NULL && t->owner != NULL && t->master != NULL && t->state <= 2 &&
           t->owner->number != 0 && o->owner->diplomacy[t->owner->number] == 3 &&
           t->master->unit_class != 27;
}

/* Soldiers with nothing better to do (2BFCD0, 2B7BB0). The original also takes
 * those that fight by their own choice, by the priority of their order. */
static int can_fight(const ps2_live_world_t *w, const ps2_object_t *o) {
    return alive(o) && o->master->type == GENIE_UNIT_CREATABLE && o->fCC != NULL &&
           !ps2_ai_units_busy(w->ai_players[o->owner->number], o->id) &&
           o->master->unit_class != 4 && o->master->unit_class != 43 &&
           o->master->speed > 0.0f &&
           (o->master->unit_class == 18 || o->master->attack_count > 0) && !is_fighting(o);
}

static int attack(ps2_live_world_t *w, ps2_object_t *o, ps2_object_t *target) { /* 2BB730 */
    if(target_of(o, -1) == target)
        return 1;
    if(ps2_group_leave(&w->group_view, o) < 0)
        return -1;
    return ps2_func_13A280(o, target, -1, target->x, target->y, target->z,
                           &w->action_queue_view) < 0 ? -1 : 1;
}

/* 1A2880: how long `ours` need to kill all of `theirs`. The heights count, and a
 * monk with all its faith is worth a tenth of the life of whom it can convert. */
float ps2_func_1A2880(const ps2_live_world_t *w, ps2_object_t *const *ours, int count,
                      ps2_object_t *const *theirs, int enemies) {
    const ps2_combat_damage_view_t *view = &w->combat_damage_view;
    const int minds = w->session->rules >= PS2_RULES_MINDS;
    float life = 0.0f, damage = 0.0f;
    if(count < 1 || enemies < 1)
        return INFINITY;
    for(int e = 0; e < enemies; ++e) {
        life += theirs[e]->hitpoints;
        for(int i = 0; i < count; ++i) {
            const ps2_object_master_t *m = ours[i]->master;
            const ps2_behavior_slot_t *slot = ours[i]->fC8;
            float hit = 0.0f, factor = 1.0f;
            if(minds && (slot == NULL || slot->state == NULL))
                continue;
            if(m->attack_count > 0 &&
               ((minds && ps2_func_368B60(ours[i], theirs[e], view, &factor) < 0) ||
                ps2_func_1960D0(theirs[e], m->attack_count, m->attacks, factor,
                                view->terrain_tables, &hit) < 0))
                return INFINITY;
            if(hit > 1e-7f) {
                if(m->f100 > 0.0f)
                    damage += hit / m->f100;
            } else if(minds && slot->state->f2B == 5 &&
                      ps2_live_world_can_convert(ours[i], theirs[e]))
                damage += theirs[e]->hitpoints / 10.0f;
        }
    }
    return damage < 1e-7f ? INFINITY : life / damage;
}

/* 2A0420: what it was building is given up, and nobody goes to gather there for
 * a while. */
static int leave_place(ps2_live_world_t *w, ps2_ai_player_t *ai, const ps2_object_t *victim,
                       const ps2_object_t *attacker, const ps2_object_t *town) {
    const int id = attacker->master->id;
    ps2_object_t *site = (ps2_object_t *)(uintptr_t)target_of(victim, 0x65);
    if(site != NULL && attacker->owner->number != 0 && site->owner == victim->owner &&
       site->state == 0 && site->master != NULL && site->master->id != 0x114 &&
       site->master->unit_class != 0x1B && site->master->unit_class != 0x27 &&
       ps2_live_world_destroy_object(w, site) < 0)
        return -1;
    if(attacker->master->unit_class == 0x34 || id == 0x52 || id == 0x6D || town == NULL ||
       distance(town, victim) > 10.0f)
        ps2_ai_site_run_from(w, ai, ps2_func_123350(victim->x), ps2_func_123350(victim->y));
    return 1;
}

/* 2BFE30: a villager was hit. Those around it and the soldiers near it fight
 * when they would win; otherwise the villagers run and the soldiers fight. */
static int villager_hit(ps2_live_world_t *w, ps2_ai_player_t *ai, ps2_object_t *victim,
                        ps2_object_t *attacker) {
    const ps2_object_list_t *own = &w->players[ai->player_index].objects;
    const ps2_object_list_t *foes = &attacker->owner->objects;
    const ps2_object_t *town = town_centre(w, ai->player_index);
    const int shoots = attacker->master->fF8 > 0.0f, wolf = attacker->master->id == 126;
    ps2_object_t *ours[MAX_FORCE] = {NULL}, *theirs[MAX_FORCE] = {NULL};
    int fighters = 0, all, enemies = 1, villagers = 0, joined = 0, run;
    theirs[0] = attacker;
    for(int16_t i = 0; i < foes->count && enemies < MAX_FORCE; ++i) {
        ps2_object_t *o = foes->items[i];
        if(o != attacker && alive(o) && o->master->type == GENIE_UNIT_CREATABLE &&
           o->master->unit_class != 4 &&
           distance(victim, o) <= victim->master->los)
            theirs[enemies++] = o;
    }
    if(!shoots)
        ours[fighters++] = victim;
    for(int16_t i = 0; i < own->count; ++i) {
        ps2_object_t *o = own->items[i];
        if(!alive(o))
            continue;
        villagers += o->master->unit_class == 4;
        if(fighters < MAX_FORCE && can_fight(w, o) && o->master->unit_class != 13 &&
           distance(victim, o) <= fmaxf(o->master->fF8, 10.0f) &&
           ps2_live_world_same_land(w, o, attacker))
            ours[fighters++] = o;
    }
    all = fighters;
    for(int16_t i = 0; i < own->count && all < MAX_FORCE; ++i) {
        ps2_object_t *o = own->items[i];
        if(!alive(o) || o->master->unit_class != 4 || o->fCC == NULL ||
           (!shoots && o == victim) || distance(victim, o) > 5.0f ||
           !ps2_live_world_same_land(w, o, attacker))
            continue;
        ours[all++] = o;
        joined += !shoots;
    }
    if(!shoots)
        fighters = all;
    if(wolf && joined > 2) {
        fighters -= joined - 2;
        joined = 2;
    }
    run = !wolf && !(ps2_func_1A2880(w, ours, fighters, theirs, enemies) <
                         ps2_func_1A2880(w, theirs, enemies, ours, fighters) &&
                     joined < villagers / 3 && enemies < 5);
    if(run) {
        const int away = ps2_func_1AAB30() % 3 < 1 || town == NULL;
        if(ai->sites != NULL && leave_place(w, ai, victim, attacker, town) < 0)
            return -1;
        for(int i = 0; i < all; ++i) {
            ps2_object_t *o = ours[i];
            int r;
            if(target_of(o, -1) == attacker && is_fighting(o))
                continue;
            if(o->master->unit_class != 4)
                r = attack(w, o, attacker);
            else if(away)
                r = ps2_live_world_flee(w, o);
            else
                r = ps2_func_13A280(o, NULL, -1, town->x, town->y, 0.0f, &w->action_queue_view);
            if(r < 0)
                return -1;
        }
    } else
        for(int i = 0; i < fighters; ++i)
            if(!is_fighting(ours[i]) && attack(w, ours[i], attacker) < 0)
                return -1;
    return 1;
}

/* 2C22E0: the villagers next to the town centre go in when the attacker is
 * within its reach. */
static int hide_villagers(ps2_live_world_t *w, ps2_ai_player_t *ai, ps2_object_t *town,
                          const ps2_object_t *attacker) {
    const ps2_object_list_t *own = &w->players[ai->player_index].objects;
    int room;
    if(town == NULL || !((float)town->master->hitpoints * 0.2f < town->hitpoints) ||
       !(distance(town, attacker) <= town->master->fF8 - 0.5f))
        return 1;
    room = (int)town->master->f01 - ps2_func_268530(town);
    if(room > 20)
        room = 20;
    for(int16_t i = 0; i < own->count && room > 0; ++i) {
        ps2_object_t *o = own->items[i];
        int r;
        if(!alive(o) || o->master->unit_class != 4 || o->fCC == NULL || is_fighting(o) ||
           distance(o, town) > 8.0f)
            continue;
        if(target_of(o, 3) != town && (r = ps2_live_world_garrison_unit(w, o, town)) < 0)
            return -1;
        --room;
    }
    return 1;
}

/* Whatever thinks and does not have the order to explore. */
static int not_exploring(const ps2_object_t *o) {
    const ps2_behavior_slot_t *slot = o->fC8;
    return slot != NULL && slot->state != NULL && ps2_func_147170(slot->state) != 0x2C1;
}

/* 2BF1E0 and 2BF4A0: the allied computers turn against the attacker. */
static void ask_help(ps2_live_world_t *w, ps2_ai_player_t *ai, int against) {
    ps2_ai_script_state_t *s = &ai->script->state;
    const int p = ai->player_index, players = (int)w->registry.player_count;
    if(s->number[0xC4] != 1 ||
       ((int32_t)w->world_time_ms - s->help_ms) / 1000 < s->number[0xC5])
        return;
    s->help_ms = (int32_t)w->world_time_ms;
    if(s->help_leader == 0) {
        int count = 0, leader = p;
        for(int q = 1; q < players && q <= 8; ++q)
            count += w->players[q].resource_f00 == 1;
        if(count > 1) {
            int left = ps2_func_1AAB30() % count + 1;
            for(int q = 1; q < players && q <= 8; ++q)
                if(w->players[q].resource_f00 == 1 && --left == 0)
                    leader = q;
        }
        for(int q = 1; q < players && q <= 8; ++q)
            if(w->ai_players[q] != NULL && w->ai_players[q]->script != NULL)
                w->ai_players[q]->script->state.help_leader = leader;
    }
    for(int q = 1; q < players && q <= 8; ++q)
        if(q != p && w->ai_players[q] != NULL && w->diplomacy[p][q] == 0 &&
           ((p < q && q != s->help_leader) || p == s->help_leader) &&
           (w->session->rules < PS2_RULES_ATTACKERS || w->ai_players[q]->units == NULL ||
            w->ai_players[q]->units->may_attack)) /* +CE0. Here no group waits for more */
            ps2_ai_script_feel(w->ai_players[q]->script, against, 0, 100, 0);
}

static int answer(ps2_live_world_t *w, ps2_ai_player_t *ai, ps2_object_t *victim,
                  ps2_object_t *attacker) {
    ps2_ai_script_state_t *s = &ai->script->state;
    const int p = ai->player_index, foe = attacker->owner->number;
    const int human = attacker->owner->resource_f00 != 1 && foe != 0;
    const int building = victim->master->unit_class == 27 || victim->master->unit_class == 39 ||
                         victim->master->unit_class == 3;
    const ps2_object_list_t *own = &w->players[p].objects;
    ps2_object_t *town = town_centre(w, p);
    int near, count, sent = 0;
    if(foe < 0 || foe > 8)
        return 1;
    for(int i = 0; i < s->recent_count; ++i)
        if(s->recent[i] == victim->id)
            return 1;
    if(s->recent_count < PS2_AI_ATTACKED)
        s->recent[s->recent_count++] = victim->id;
    for(count = 0; count < s->attacked_count && s->attacked[count] != victim->id; ++count)
        ;
    if(count == s->attacked_count && count < PS2_AI_ATTACKED)
        s->attacked[s->attacked_count++] = victim->id;

    if(ps2_ai_units_unmoved(ai, victim->id, s->number[0xE7] != 0))
        return 1;

    if(w->session->rules >= PS2_RULES_ATTACKERS && foe != 0 &&
       ((victim->master->unit_class == 4 && !ps2_ai_units_explorer(ai, victim->id)) ||
        (w->session->rules >= PS2_RULES_MINDS && not_exploring(victim)))) {
        if(w->difficulty >= 3) /* the easy ones only hurry up */
            s->number[0x68] -= w->difficulty == 3 ? 2 : 1;
        else
            ps2_ai_units_let_attack(ai, 3);
    }

    ++s->hits[foe];
    if(human) {
        if(w->diplomacy[p][foe] == 0 && s->hits[foe] >= s->number[0xDD] && s->number[0xD7] == 1)
            ps2_ai_script_feel(ai->script, foe, 0, 100, 0);
        else {
            ps2_ai_script_feel(ai->script, foe, 1, s->number[0xB2], 1);
            ps2_ai_script_feel(ai->script, foe, 0, s->number[0xB2], 1);
        }
    } else if(foe != 0 && w->diplomacy[p][foe] == 0 && w->diplomacy[foe][p] == 3)
        ps2_ai_script_feel(ai->script, foe, 0, 100, 0);

    if(foe != 0) { /* 29DD20 */
        const int x = ps2_func_123350(victim->x), y = ps2_func_123350(victim->y);
        ps2_ai_site_fight(w, ai, x, y, x, y, p);
    }
    if(victim->master->unit_class == 4) {
        if(attacker->master->id == 48) /* a boar: whoever hunts it goes on */
            return 1;
        if(villager_hit(w, ai, victim, attacker) < 0)
            return -1;
    }
    if(victim->master->unit_class == 0x15) { /* 2B9770 */
        if(ps2_live_world_flee(w, victim) < 0 ||
           (w->session->rules >= PS2_RULES_MINDS && ai->sites != NULL &&
            leave_place(w, ai, victim, attacker, town) < 0))
            return -1;
    }

    if((sent = ps2_ai_units_respond(w, ai, attacker, s->number[0x14])) != 0)
        return sent;

    near = town != NULL && distance(town, victim) < (float)(s->number[0x4A] + 4);
    if(near)
        s->under_attack = 1;
    else if(s->under_attack)
        return 1;
    count = 0;
    for(int16_t i = 0; i < own->count; ++i)
        count += can_fight(w, own->items[i]) &&
                 (near || building || !is_ship(attacker) || fights_ships(own->items[i]));
    if(near || building) {
        if(hide_villagers(w, ai, town, attacker) < 0)
            return -1;
        ask_help(w, ai, foe);
    } else
        count = count * s->number[0x13] / 100;
    for(int16_t i = 0; i < own->count && sent < count; ++i) {
        ps2_object_t *o = own->items[i];
        if(!can_fight(w, o) ||
           (!near && distance(victim, o) > (float)s->number[0x14]) ||
           (o->master->unit_class == 18 && !ps2_live_world_can_convert(o, attacker)) ||
           (o->master->fF8 < 1.0f && !ps2_live_world_same_land(w, o, attacker)))
            continue;
        if(attack(w, o, attacker) < 0)
            return -1;
        ++sent;
    }
    return 1;
}

int ps2_ai_defence_step(ps2_live_world_t *w, ps2_ai_player_t *ai) {
    ps2_ai_script_t *s = ai->script;
    int result = 1, seed;
    if(s->heard_count == 0)
        return 1;
    seed = ps2_func_1AAB30(); /* 2E2050 puts the random numbers back */
    for(int i = 0; i < s->heard_count && result > 0; ++i) {
        ps2_object_t *victim = ps2_func_332E60(&w->registry, s->heard[i][0]);
        ps2_object_t *attacker = ps2_func_332E60(&w->registry, s->heard[i][1]);
        if(!alive(victim) || !alive(attacker) || victim->owner->number != ai->player_index ||
           w->players[ai->player_index].fBA6 == 2)
            continue;
        result = answer(w, ai, victim, attacker);
    }
    s->heard_count = 0;
    ps2_func_119858((uint32_t)seed);
    return result < 0 ? defence_error("an order failed") : 1;
}

/* 2AF010 forgets whom it has answered for; 2AF520, every ten seconds, looks
 * whether the town is still under attack. */
int ps2_ai_defence_turn(ps2_live_world_t *w, ps2_ai_player_t *ai) {
    ps2_ai_script_state_t *s = &ai->script->state;
    const ps2_object_t *town;
    int keep = 0;
    s->recent_count = 0;
    if((int32_t)w->world_time_ms - s->attacked_ms <= 10000)
        return 1;
    s->attacked_ms = (int32_t)w->world_time_ms;
    s->under_attack = 0;
    town = town_centre(w, ai->player_index);
    for(int i = 0; i < s->attacked_count; ++i) {
        const ps2_object_t *o = ps2_func_332E60(&w->registry, s->attacked[i]);
        if(!alive(o) || ps2_func_26AD20(o, 0x10) <= 0)
            continue;
        s->attacked[keep++] = s->attacked[i];
        s->under_attack |= town != NULL &&
                           distance(town, o) < (float)(s->number[0x4A] + 4);
    }
    s->attacked_count = keep;
    return 1;
}
