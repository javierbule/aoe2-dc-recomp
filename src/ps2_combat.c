#include "ps2_combat.h"
#include "ps2_action_missile.h"
#include "ps2_group.h"
#include "ps2_random.h"
#include "ps2_tribe.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#ifdef __clang__
#pragma STDC FP_CONTRACT OFF
#endif

static int combat_error(const char *message) {
    fprintf(stderr, "ps2 combat: %s\n", message);
    return -1;
}

static uint16_t read_u16_le(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t read_u32_le(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static float bits_to_float(uint32_t bits) {
    float v;
    memcpy(&v, &bits, sizeof v);
    return v;
}

static int read_elf_vaddr(FILE *fp, uint32_t phoff, uint16_t phentsize, uint16_t phnum,
                          uint32_t vaddr, void *dst, size_t nbytes) {
    uint16_t i;
    uint8_t phdr[32];
    if(phentsize < 20)
        return -1;
    for(i = 0; i < phnum; ++i) {
        uint32_t p_type, p_offset, p_vaddr, p_filesz;
        if(fseek(fp, (long)(phoff + (uint32_t)i * phentsize), SEEK_SET) != 0 ||
           fread(phdr, 1, 20, fp) != 20)
            return -1;
        p_type = read_u32_le(phdr + 0);
        p_offset = read_u32_le(phdr + 4);
        p_vaddr = read_u32_le(phdr + 8);
        p_filesz = read_u32_le(phdr + 16);
        if(p_type == 1 && vaddr >= p_vaddr && vaddr - p_vaddr <= p_filesz &&
           nbytes <= (size_t)(p_filesz - (vaddr - p_vaddr))) {
            long file_off = (long)(p_offset + (vaddr - p_vaddr));
            if(fseek(fp, file_off, SEEK_SET) != 0 || fread(dst, 1, nbytes, fp) != nbytes)
                return -1;
            return 0;
        }
    }
    return -1;
}

int ps2_math_tables_load(ps2_math_tables_t *out, const char *elf_path) {
    FILE *fp;
    uint8_t ehdr[52];
    uint32_t phoff;
    uint16_t phentsize, phnum;
    uint8_t raw[PS2_HALF_SINE_LEN * 4];
    int i;

    if(out == NULL || elf_path == NULL)
        return combat_error("invalid math_tables_load args");
    memset(out, 0, sizeof *out);

    fp = fopen(elf_path, "rb");
    if(fp == NULL)
        return combat_error("failed to open AGE2.ELF for math tables");
    if(fread(ehdr, 1, sizeof ehdr, fp) != sizeof ehdr ||
       read_u32_le(ehdr) != 0x464C457Fu || ehdr[4] != 1 || ehdr[5] != 1) {
        fclose(fp);
        return combat_error("invalid ELF32 header");
    }
    phoff = read_u32_le(ehdr + 28);
    phentsize = read_u16_le(ehdr + 42);
    phnum = read_u16_le(ehdr + 44);

    if(read_elf_vaddr(fp, phoff, phentsize, phnum, PS2_ELF_ATAN_VADDR,
                      raw, PS2_ATAN_TABLE_LEN * 4u) != 0) {
        fclose(fp);
        return combat_error("failed to read atan_table from ELF");
    }
    for(i = 0; i < PS2_ATAN_TABLE_LEN; ++i)
        out->atan_table[i] = bits_to_float(read_u32_le(raw + (size_t)i * 4u));

    if(read_elf_vaddr(fp, phoff, phentsize, phnum, PS2_ELF_HALF_SINE_VADDR,
                      raw, PS2_HALF_SINE_LEN * 4u) != 0) {
        fclose(fp);
        return combat_error("failed to read half_sine from ELF");
    }
    for(i = 0; i < PS2_HALF_SINE_LEN; ++i)
        out->half_sine[i] = bits_to_float(read_u32_le(raw + (size_t)i * 4u));

    fclose(fp);

    for(i = 0; i < PS2_DIAGONAL_COSTS_LEN; ++i)
        out->diagonal_costs[i] = (int32_t)(i * 22 + i / 2);
    return 0;
}

ps2_object_task_t *ps2_func_1C2680(const ps2_object_master_t *master, int32_t task_index) {
    int16_t idx = (int16_t)task_index;
    const ps2_object_task_list_t *list;
    if(master == NULL || idx == -1)
        return NULL;
    list = master->tasks;
    if(list == NULL || list->tasks == NULL || idx < 0 || idx >= list->count)
        return NULL;
    return list->tasks[idx];
}

int ps2_func_139730(const ps2_object_action_list_t *list, int32_t kind) {
    const ps2_action_node_t *node;
    if(list == NULL)
        return combat_error("invalid func_139730 list");
    for(node = list->head; node != NULL; node = node->next) {
        int16_t k;
        if(node->action == NULL || node->action->methods == NULL ||
           node->action->methods->kind_of == NULL)
            return combat_error("missing action vt+20 in func_139730");
        k = node->action->methods->kind_of(node->action, &k) < 0 ? -1 : k;
        /* kind_of writes *kind; negative status already error-reported */
        if((int16_t)kind == k)
            return 1;
    }
    return 0;
}

int ps2_func_13A870(ps2_object_t *self, int32_t task_index,
                    const ps2_action_queue_view_t *view) {
    ps2_object_task_t *task;
    ps2_action_state_t *action = NULL;
    int has_task;
    if(self == NULL || self->master == NULL || self->fCC == NULL || view == NULL)
        return combat_error("invalid func_13A870 object/view");
    task = ps2_func_1C2680(self->master, task_index);
    if(task == NULL)
        return 0;
    has_task = ps2_func_139730(self->fCC, task->data.f06);
    if(has_task < 0)
        return -1;
    if(has_task)
        return 0;
    if(ps2_func_366E20(self->fCC, task, NULL, -1.0f, -1.0f, -1.0f, view, &action) < 0)
        return -1;
    if(action == NULL)
        return 0;
    if(self->vtable == NULL || self->vtable->queue_action == NULL)
        return combat_error("missing object vt+310 in func_13A870");
    return self->vtable->queue_action(self, action, view) < 0 ? -1 : 1;
}

int ps2_func_268F50(ps2_object_t *self, int32_t add_mode, int32_t clamp_cap, float amount) {
    float cur;
    if(self == NULL || self->master == NULL)
        return combat_error("invalid func_268F50 object");
    if((uint8_t)add_mode != 0)
        cur = self->carried_amount + amount;
    else
        cur = amount;
    self->carried_amount = cur;
    if((uint8_t)clamp_cap != 0) {
        float cap = (float)self->master->f54;
        if(cap < self->carried_amount)
            self->carried_amount = cap;
    }
    return 1;
}

int ps2_func_268FB0(ps2_object_t *self, float amount) {
    float next_hp, max_hp;
    if(self == NULL || self->master == NULL)
        return combat_error("invalid func_268FB0 object");
    next_hp = self->hitpoints + amount;
    self->hitpoints = next_hp;
    if(amount < 0.0f) {
        if(self->hitpoints < 1.0f)
            self->hitpoints = 1.0f;
    }
    max_hp = (float)self->master->hitpoints;
    if(self->hitpoints < max_hp)
        return 0;
    self->hitpoints = max_hp;
    return 1;
}

int ps2_func_1962A0(const ps2_object_t *self) {
    float reload;
    if(self == NULL)
        return combat_error("invalid func_1962A0 object");
    reload = bits_to_float(self->fFC);
    return reload <= 0.0f ? 1 : 0;
}

int ps2_func_197CB0(const ps2_object_t *self, float *out) {
    if(self == NULL || self->master == NULL || out == NULL)
        return combat_error("invalid func_197CB0 args");
    *out = self->master->fF8;
    return 1;
}

int ps2_func_197CC0(const ps2_object_t *self, float *out) {
    if(self == NULL || self->master == NULL || out == NULL)
        return combat_error("invalid func_197CC0 args");
    *out = self->master->f118;
    return 1;
}

int ps2_func_197F40(const ps2_object_t *self, const ps2_object_player_t *player) {
    int32_t vis;
    uint8_t low;
    if(self == NULL || player == NULL)
        return combat_error("invalid func_197F40 object/player");
    if(player->visibility == NULL)
        return combat_error("missing player->visibility in func_197F40");
    vis = ps2_func_1378C0(player->visibility, ps2_func_123350(self->x),
                           ps2_func_123350(self->y));
    if(vis < 0)
        return -1;
    low = (uint8_t)(vis & 0xFF);
    if(low != 0x0Fu && self->fC6 != 0) {
        if((self->fF4 & player->fog_visible_mask) != 0)
            return 0x0F;
        if((self->fF4 & player->fog_explored_mask) != 0)
            return 0x80;
    }
    return (int)low;
}

int ps2_func_1DCB30(const ps2_object_t *self, const ps2_object_t *target,
                    float x, float y, const float atan_table[PS2_ATAN_TABLE_LEN],
                    float *out) {
    uint8_t facets;
    float dx, dy, goal_angle = 0.0f, cur_angle, delta, pi, two_pi, step_facets;

    if(self == NULL || out == NULL)
        return combat_error("invalid func_1DCB30 args");
    facets = self->graphic != NULL ? self->graphic->angles : 0;
    if(facets == 0) {
        *out = 0.0f;
        return 1;
    }
    if(facets < 8) facets = 8;

    pi = bits_to_float(0x40490FDBu);
    two_pi = bits_to_float(0x40C90FDBu);

    if(target != NULL) {
        dx = target->x - self->x;
        dy = target->y - self->y;
    } else {
        dx = x - self->x;
        dy = y - self->y;
    }
    if(ps2_func_33D590(dy, dx, atan_table, &goal_angle) < 0)
        return -1;
    if(goal_angle < 0.0f)
        goal_angle += two_pi;
    cur_angle = self->f7C;
    delta = goal_angle - cur_angle;
    if(delta < -pi)
        delta += two_pi;
    else if(delta > pi)
        delta -= two_pi;
    step_facets = (float)facets / two_pi;
    *out = delta * step_facets;
    return 1;
}

int ps2_func_1DCC50(ps2_object_t *self, ps2_object_t *target, float x, float y,
                    uint32_t world_time_ms, const float atan_table[PS2_ATAN_TABLE_LEN],
                    const struct ps2_sprite_creation_view *sprites) {
    uint8_t facets;
    float facet_delta = 0.0f, step, two_pi;

    if(self == NULL || self->master == NULL)
        return combat_error("invalid func_1DCC50 object");
    facets = self->graphic != NULL ? self->graphic->angles : 0;
    if(facets < 8) facets = 8;
    if(ps2_func_1DCB30(self, target, x, y, atan_table, &facet_delta) < 0)
        return -1;
    if(facet_delta <= 0.5f && facet_delta >= -0.5f)
        return 1;
    two_pi = bits_to_float(0x40C90FDBu);
    if(self->master->fB0 == 0.0f) {
        float new_angle = self->f7C + facet_delta * (two_pi / (float)facets);
        if(new_angle < 0.0f)
            new_angle += two_pi;
        else if(new_angle > two_pi)
            new_angle -= two_pi;
        self->f7C = new_angle;
        if(self->vtable != NULL && self->vtable->refresh_heading != NULL) {
            if(self->vtable->refresh_heading(self, sprites) < 0)
                return -1;
        }
        return 1;
    }
    step = (float)world_time_ms / 1000.0f;
    if((step - self->f80) < self->master->fB0)
        return 0;
    {
        float rad_step = two_pi / (float)facets;
        float cur = self->f7C;
        if(facet_delta < 0.0f)
            cur -= rad_step;
        else
            cur += rad_step;
        if(cur < 0.0f)
            cur += two_pi;
        else if(cur > two_pi)
            cur -= two_pi;
        self->f7C = cur;
        if(self->vtable != NULL && self->vtable->refresh_heading != NULL) {
            if(self->vtable->refresh_heading(self, sprites) < 0)
                return -1;
        }
        self->f80 = step;
        if(ps2_func_1DCB30(self, target, x, y, atan_table, &facet_delta) < 0)
            return -1;
        return (facet_delta <= 0.5f && facet_delta >= -0.5f) ? 1 : 0;
    }
}

int ps2_func_274C90(const ps2_object_t *self, const ps2_object_t *target,
                    int (*is_elevated)(const ps2_object_t *, const ps2_object_t *),
                    float *out) {
    float mult = 1.0f;
    if(self == NULL || target == NULL || out == NULL)
        return combat_error("invalid func_274C90 args");
    if(is_elevated != NULL && is_elevated(self, target) != 0) {
        mult *= 1.25f;
    } else if(target->z < self->z) {
        /* 274CD8..274CFC: if s1->z < s0->z (self->z < target->z), *= 0.75f */
    }
    /* Match 274CD8: lwc1 f1,76(s1)[self->z]; lwc1 f0,76(s0)[target->z]; c.olt.s f1,f0 */
    if(!(is_elevated != NULL && is_elevated(self, target) != 0) && self->z < target->z)
        mult *= 0.75f;
    *out = mult;
    return 1;
}

int ps2_func_1960D0(const ps2_object_t *self, int32_t n_atk,
                    const ps2_technology_attack_t *attacks, float factor,
                    const ps2_object_terrain_tables_t *terrain_tables, float *out) {
    const ps2_object_master_t *master;
    float mult = 1.0f;
    float total = 0.0f;
    int32_t i;

    if(self == NULL || self->master == NULL || out == NULL)
        return combat_error("invalid func_1960D0 args");
    master = self->master;

    if(master->fF6 >= 0 && self->tile != NULL && terrain_tables != NULL) {
        const float *row = terrain_tables->costs[master->fF6];
        if(row != NULL) {
            uint8_t terr = self->tile->terrain;
            if(terr < GENIE_TERRAIN_COST_COUNT) {
                mult = row[terr];
                if(mult == 0.0f)
                    mult = 1.0f;
            }
        }
    }

    if(attacks != NULL) {
        const genie_unit_t *g = master->genie_def;
        uint16_t arm_cnt = master->native_attributes ?
            (master->armor_count > 0 ? (uint16_t)master->armor_count : 0) :
            (g != NULL ? (g->armour_count > 4 ? 4 : g->armour_count) : 0);
        const genie_attr_t *arms = g != NULL ? g->armours : NULL;
        if(master->native_attributes && arm_cnt != 0 &&
           (master->armor == NULL || arm_cnt > master->armor_capacity))
            return combat_error("missing native armor attribute backing");
        for(i = 0; i < n_atk; ++i) {
            int16_t arm = (int16_t)master->fE8;
            float diff, scaled, term;
            if(master->native_attributes) {
                for(uint16_t j = 0; j < arm_cnt; ++j)
                    if(master->armor[j].kind == attacks[i].kind)
                        arm = master->armor[j].amount;
            } else if(arms != NULL) {
                uint16_t j;
                for(j = 0; j < arm_cnt; ++j) {
                    if(arms[j].type == attacks[i].kind)
                        arm = arms[j].amount;
                }
            }
            diff = (float)attacks[i].amount - (float)arm;
            scaled = factor * diff;
            term = mult * scaled;
            if((double)term > 0.0)
                total += term;
        }
        if(n_atk > 0 && total < 1.0f)
            total = 1.0f;
    }

    *out = total;
    return 1;
}

int ps2_func_195F40(ps2_object_t *self, float factor, int32_t n_atk,
                    const ps2_technology_attack_t *attacks,
                    ps2_object_player_t *attacker_player, ps2_object_t *attacker,
                    const ps2_combat_damage_view_t *view) {
    float dmg = 0.0f;
    const ps2_object_terrain_tables_t *tt = view != NULL ? view->terrain_tables : NULL;

    if(self == NULL || self->master == NULL)
        return combat_error("invalid func_195F40 args");
    if(ps2_func_1960D0(self, n_atk, attacks, factor, tt, &dmg) < 0)
        return -1;
    self->hitpoints = self->hitpoints - dmg;
    if(attacker != NULL && self->vtable != NULL && self->vtable->notify_event != NULL) {
        int32_t src_id = attacker->master != NULL && attacker->master->type == 60
                             ? (int32_t)attacker->f100[2]
                             : (int32_t)attacker->id;
        (void)self->vtable->notify_event(self, src_id, (int32_t)self->id, 500,
                                         (int32_t)attacker->id,
                                         ps2_func_123350(self->hitpoints),
                                         (int32_t)self->master->hitpoints);
    }
    if(attacker != NULL && attacker->owner != self->owner && self->owner != NULL &&
       self->owner->vtable != NULL && self->owner->vtable->notify_event != NULL) {
        (void)self->owner->vtable->notify_event(self->owner, (int32_t)self->id,
                                                (int32_t)self->id, 530,
                                                (int32_t)attacker->id, 0,
                                                ps2_func_123350(self->hitpoints));
    }
    if((double)self->hitpoints < 1.0) {
        self->hitpoints = 0.0f;
        if(self->vtable != NULL && self->vtable->state3 != NULL)
            (void)self->vtable->state3(self);
    }
    if(view != NULL && view->damage_view != NULL && self->vtable != NULL &&
       self->vtable->update_damage != NULL) {
        (void)self->vtable->update_damage(self, view->damage_view);
    }
    (void)attacker_player;
    return 1;
}

int ps2_func_274320(ps2_object_t *self, float factor, int32_t n_atk,
                    const ps2_technology_attack_t *attacks,
                    ps2_object_player_t *attacker_player, ps2_object_t *attacker,
                    const ps2_combat_damage_view_t *view) {
    float old_hp;
    if(self == NULL || self->master == NULL)
        return combat_error("invalid func_274320 args");
    old_hp = self->hitpoints;
    if(old_hp < 1.0f)
        return 1;
    if(ps2_func_195F40(self, factor, n_atk, attacks, attacker_player, attacker, view) < 0)
        return -1;
    if(self->hitpoints < 1.0f && attacker != NULL && attacker->master != NULL &&
       view != NULL && view->object_154_gate != NULL &&
       view->object_154_gate(self, attacker->master->unit_class) == 0) {
        (void)ps2_func_268F50(self, 0, 1, 0.0f);
    }
    if((old_hp - self->hitpoints) < 1.0f)
        self->hitpoints = old_hp - 1.0f;
    if(self->hitpoints < 1.0f) {
        self->hitpoints = 0.0f;
        if(self->vtable != NULL && self->vtable->state3 != NULL)
            (void)self->vtable->state3(self);
        if(attacker_player != NULL && attacker_player->vtable != NULL &&
           attacker_player->vtable->add_resource != NULL && self->owner != NULL &&
           self->owner->number > 0) {
            (void)attacker_player->vtable->add_resource(attacker_player, 20, 1.0f, 0);
            if(self->owner->vtable != NULL && self->owner->vtable->add_resource != NULL)
                (void)self->owner->vtable->add_resource(self->owner, 154, 1.0f, 0);
            if(self->owner->number >= 1 && self->owner->number <= 8)
                (void)attacker_player->vtable->add_resource(
                    attacker_player, (int16_t)(68 + self->owner->number), 1.0f, 0);
        }
    }
    return 1;
}

int ps2_func_195DD0(ps2_object_t *self, ps2_object_t *target, ps2_object_t *source,
                    float factor, const ps2_combat_damage_view_t *view) {
    int32_t roll, acc;
    float mult = 1.0f;
    const genie_unit_t *g;
    ps2_technology_attack_t atk_buf[16];
    int32_t n_atk = 0;

    if(self == NULL || self->master == NULL)
        return combat_error("invalid func_195DD0 attacker");
    if(target == NULL)
        return 0;
    if(self->master->fFC > 0.0f && self->vtable != NULL &&
       self->vtable->attack_32C != NULL) {
        (void)self->vtable->attack_32C(self, source, 0, (int32_t)target->id,
                                       target->x, target->y, target->z);
        return 1;
    }
    if(self->master->id != 73 && self->master->id != 559 &&
       self->vtable != NULL && self->vtable->notify_event != NULL) {
        (void)self->vtable->notify_event(self, (int32_t)self->id, (int32_t)self->id,
                                         512, 600, (int32_t)target->id, 0);
    }
    roll = (ps2_func_1AAB30() * 100) / 32767;
    acc = (int32_t)self->master->f106;
    if(roll > acc && self->master->f104 < 0)
        return 1;
    if(ps2_func_274C90(self, target, view != NULL ? view->is_elevated : NULL, &mult) < 0)
        return -1;
    if(self->master->native_attributes) {
        n_atk = self->master->attack_count;
        if(n_atk > 0 && (self->master->attacks == NULL ||
           (size_t)n_atk > self->master->attack_capacity))
            return combat_error("missing native attack attribute backing");
        return ps2_func_274320(target, mult * factor, n_atk, self->master->attacks,
                               self->owner, source, view);
    }
    g = self->master->genie_def;
    if(g != NULL && g->attack_count > 0) {
        uint16_t i;
        n_atk = g->attack_count > 4 ? 4 : (int32_t)g->attack_count;
        for(i = 0; i < (uint16_t)n_atk; ++i) {
            atk_buf[i].kind = g->attacks[i].type;
            atk_buf[i].amount = g->attacks[i].amount;
        }
    }
    return ps2_func_274320(target, mult * factor, n_atk, atk_buf, self->owner, source, view);
}

int ps2_func_1D8650(ps2_object_t *projectile, ps2_object_t *attacker, ps2_object_t *target,
                    float max_range, uint32_t shot,
                    const ps2_action_queue_view_t *queue) {
    ps2_action_state_t *action;
    if(projectile == NULL || projectile->master == NULL || target == NULL ||
       projectile->fCC == NULL || queue == NULL || queue->actions == NULL)
        return combat_error("invalid func_1D8650 args");
    projectile->fF8 = shot;
    action = ps2_func_366C30(queue->actions);
    if(action == NULL)
        return combat_error("projectile action pool exhausted");
    if(ps2_func_13B740(action, projectile, 1, queue) < 0)
        return -1;
    action->kind = 8;
    action->x = target->x;
    action->y = target->y;
    action->z = target->z;
    action->missile_f64 = action->missile_f68 = action->missile_f6C = 0.0f;
    action->missile_f70 = action->missile_f74 = action->missile_f78 = 0.0f;
    action->missile_f80 = projectile->master->f12D;
    action->missile_hits = NULL;
    if(action->methods == NULL || action->methods->set_target == NULL ||
       action->methods->set_secondary == NULL)
        return combat_error("missing projectile target setters");
    if(action->methods->set_target(action, target) < 0 ||
       action->methods->set_secondary(action, attacker) < 0)
        return -1;
    projectile->missile_f100 = max_range;
    projectile->f100[2] = attacker != NULL ? attacker->id : -1;
    projectile->missile_f107 = attacker != NULL;
    return ps2_func_139430(projectile->fCC, action, queue);
}

int ps2_func_195660(ps2_object_t *self, ps2_object_t *target, ps2_object_t *source,
                    const ps2_combat_damage_view_t *view) {
    const ps2_object_master_t *master;
    const ps2_object_master_t *proj_master;
    int32_t phase;
    float s = 0.0f, c = 0.0f, wx, wy, wz, range;
    ps2_object_t *proj = NULL;

    if(self == NULL || self->master == NULL)
        return combat_error("invalid func_195660 attacker");
    if(target == NULL)
        return 0;
    self->fF8 += 1u;
    master = self->master;
    if(master->f104 < 0)
        return ps2_func_195DD0(self, target, source, 1.0f, view);

    if(self->owner == NULL || self->owner->master == NULL ||
       (size_t)master->f104 >= self->owner->master_count ||
       view == NULL || view->math == NULL)
        return combat_error("missing projectile master/math in func_195660");
    proj_master = self->owner->master[master->f104];
    if(proj_master == NULL)
        return ps2_func_195DD0(self, target, source, 1.0f, view);

    {
        float pi = bits_to_float(0x40490FDBu);
        float two_pi = bits_to_float(0x40C90FDBu);
        phase = ps2_func_123350((pi + 4096.0f * self->f7C) / two_pi);
    }
    (void)ps2_func_33D560(view->math->half_sine, phase, &c);
    (void)ps2_func_33D530(view->math->half_sine, phase, &s);
    wx = self->x + (master->weapon_offset[1] * c - master->weapon_offset[0] * s);
    wy = self->y + (master->weapon_offset[1] * s + master->weapon_offset[0] * c);
    wz = self->z + master->weapon_offset[2];

    if(view->spawn_projectile != NULL) {
        if(view->spawn_projectile(self, proj_master, wx, wy, wz, &proj) < 0)
            return -1;
    } else if(proj_master->create != NULL) {
        proj = proj_master->create(proj_master, self->owner, wx, wy, wz);
    }
    if(proj == NULL)
        return 0;

    range = 6.0f + master->fF8 +
            sqrtf(master->size_x * master->size_x + master->size_y * master->size_y);
    if(ps2_func_1D8650(proj, source, target, range, self->fF8, view->queue) < 0)
        return -1;
    if(master->fF8 <= 1.0f && view->cheat_instant_kill && target->owner != NULL) {
        /* 195830: notification on zero-range stealth shot omitted when unneeded */
    }
    return 1;
}

int ps2_func_3499D0(ps2_action_state_t *self, int32_t *word,
                    const ps2_action_attack_view_t *view) {
    ps2_object_t *owner, *target;
    float max_r = 0.0f, dist = FLT_MAX, threshold;

    if(self == NULL || word == NULL || view == NULL || self->owner == NULL)
        return combat_error("invalid func_3499D0 args");
    owner = self->owner;
    target = self->target;
    if(target != NULL && ps2_func_2690D0(owner, target, &dist) < 0)
        return -1;
    if(view->query_124 != NULL) {
        if(view->query_124(owner, &max_r) < 0)
            return -1;
    } else if(owner->master != NULL) {
        max_r = owner->master->fF8;
    }
    if(max_r <= 0.1f)
        dist -= 0.5f;

    if(target == NULL) {
        float px = self->x, py = self->y;
        float pd = FLT_MAX;
        if(px == -1.0f) {
            px = self->attack_x;
            py = self->attack_y;
        }
        if(px == -1.0f) {
            if(self->methods && self->methods->set_state)
                (void)self->methods->set_state(self, 13, view->queue);
            return 0;
        }
        (void)ps2_func_269190(owner, px, py, self->z, &pd);
        if(pd < self->f70) {
            *word = 0;
            if(self->methods && self->methods->set_state)
                (void)self->methods->set_state(self, 13, view->queue);
            return 0;
        }
        dist = pd;
    } else if(target->state > 2) {
        *word = 0;
        if(self->methods && self->methods->set_state)
            (void)self->methods->set_state(self, 13, view->queue);
        return 0;
    } else if(view->relation_100 != NULL) {
        int32_t rel = 0;
        if(view->relation_100(target, owner->owner, &rel) < 0)
            return -1;
        if((rel & 0xFF) == 0 && (owner->master == NULL || owner->master->unit_class != 128 ||
                                  target->master == NULL || !target->master->f75)) {
            if(self->methods && self->methods->set_state)
                (void)self->methods->set_state(self, 5, view->queue);
            return 0;
        }
    }

    threshold = self->f44;
    if(max_r <= 0.1f)
        threshold += 0.5f;
    if(dist <= threshold) {
        if(target != NULL) {
            self->x = target->x;
            self->y = target->y;
            self->z = target->z;
        }
        *word = 1;
        if(owner->vtable != NULL && view->query_A0 != NULL) {
            int32_t ready = 0;
            if(view->query_A0(owner, &ready) < 0)
                return -1;
            return (ready & 0xFF) ? 1 : 0;
        }
        return ps2_func_1962A0(owner);
    }

    *word = 2;
    if(owner->vtable != NULL && owner->vtable->notify_event != NULL)
        (void)owner->vtable->notify_event(owner, (int32_t)owner->id, (int32_t)owner->id,
                                          509, 0, 0, 0);
    if(owner->vtable != NULL && owner->vtable->speed != NULL) {
        float spd = 0.0f;
        if(owner->vtable->speed(owner, &spd) >= 0 && spd == 0.0f) {
            if(self->methods && self->methods->set_state)
                (void)self->methods->set_state(self, 13, view->queue);
            return 0;
        }
    }
    if(self->methods && self->methods->set_state)
        (void)self->methods->set_state(self, 4, view->queue);
    return 0;
}

int ps2_func_1EC080(const ps2_object_list_t *list, int32_t id_a, int32_t id_b,
                    uint8_t filter_state, int32_t state, ps2_object_t *reference,
                    float x, float y, ps2_object_t **result) {
    int16_t i;
    float best_d2 = -1.0f;
    ps2_object_t *best = NULL;

    if(list == NULL || result == NULL)
        return combat_error("invalid func_1EC080 args");
    *result = NULL;
    if(list->count <= 0 || list->items == NULL)
        return 1;

    for(i = 0; i < list->count; ++i) {
        ps2_object_t *obj = list->items[i];
        int16_t mid;
        float dx, dy, d2;
        if(obj == NULL || obj->master == NULL)
            continue;
        mid = obj->master->id;
        if((int32_t)mid != id_a && (int32_t)mid != id_b)
            continue;
        if(filter_state != 0 && obj->state != (uint8_t)state)
            continue;
        if(x == -1.0f && y == -1.0f) {
            *result = obj;
            return 1;
        }
        dx = x - obj->x;
        dy = y - obj->y;
        d2 = dx * dx + dy * dy;
        if(best_d2 == -1.0f || d2 < best_d2) {
            best_d2 = d2;
            best = obj;
        }
    }
    (void)reference;
    *result = best;
    return 1;
}

int ps2_func_266780(ps2_object_t *self, const ps2_combat_damage_view_t *view,
                    ps2_object_t **out_trail) {
    const ps2_object_master_t *trail_m;
    ps2_object_t *trail = NULL;
    int reserved;

    if(out_trail != NULL)
        *out_trail = NULL;
    if(self == NULL || self->master == NULL)
        return combat_error("invalid func_266780 args");
    if(self->master->trail_master_id < 0 || self->owner == NULL ||
       self->owner->master == NULL ||
       (size_t)self->master->trail_master_id >= self->owner->master_count)
        return 1;
    trail_m = self->owner->master[self->master->trail_master_id];
    if(trail_m == NULL || trail_m->create == NULL)
        return 1;
    reserved = ps2_func_208260(self->owner);
    if(reserved <= 0)
        return reserved < 0 ? -1 : 1;
    trail = trail_m->create(trail_m, self->owner, self->x, self->y, self->z);
    if(trail == NULL) {
        if(ps2_func_2082A0(self->owner) < 0)
            return -1;
    } else {
        trail->f62 = 1;
    }
    (void)view;
    if(out_trail != NULL)
        *out_trail = trail;
    return 1;
}

int ps2_func_1DCA30(ps2_object_t *self, const ps2_combat_damage_view_t *view,
                    ps2_object_t **out_trail) {
    ps2_object_t *trail = NULL;
    if(ps2_func_266780(self, view, &trail) < 0)
        return -1;
    if(trail != NULL && trail->master != NULL && trail->master->type >= 30 &&
       trail->vtable != NULL && trail->vtable->set_angle != NULL) {
        trail->vtable->set_angle(trail, self->f7C);
    }
    if(out_trail != NULL)
        *out_trail = trail;
    return 1;
}
