#include "ps2_combat.h"
#include "ps2_action_missile.h"
#include "ps2_group.h"
#include "ps2_random.h"
#include "ps2_tribe.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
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

    for(i = 0; i < PS2_CLIFF_ARC_COUNT; ++i) { /* two arcs, then what 277180 ignores */
        if(read_elf_vaddr(fp, phoff, phentsize, phnum,
                          PS2_ELF_CLIFF_ARCS_VADDR + (uint32_t)i * 32u, raw, 16u) != 0) {
            fclose(fp);
            return combat_error("failed to read cliff_arcs from ELF");
        }
        for(int k = 0; k < 4; ++k)
            out->cliff_arcs[i][k] = bits_to_float(read_u32_le(raw + (size_t)k * 4u));
    }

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

/* vt+364 277190: a cliff on the tile counts for or against whoever looks along
 * `angle`, worked out once. Returns 1 if there was one. */
static int cliff_277190(const ps2_object_t *self, const ps2_object_t *target, int32_t x,
                        int32_t y, const ps2_scn_map_t *map,
                        const ps2_combat_damage_view_t *view, float *angle, int32_t *count) {
    size_t tile;
    if(x < 0 || y < 0 || x >= map->width || y >= map->height)
        return 0;
    tile = (size_t)y * (size_t)map->width + (size_t)x;
    for(int i = 0; i < map->tiles[tile].f0D; ++i) {
        const ps2_object_t *cliff = view->map_objects->items[tile][i];
        const float *arc;
        if(cliff == NULL || cliff->master == NULL)
            return combat_error("invalid func_277190 tile object");
        if(cliff->master->unit_class != 0x22)
            continue;
        if(*angle == -1.0f) {
            if(ps2_func_33D590(target->y - self->y, target->x - self->x,
                               view->math->atan_table, angle) < 0)
                return -1;
            if(*angle < 0.0f)
                *angle += bits_to_float(0x40C90FDBu); /* 4E28D4 */
        }
        if(cliff->heading >= PS2_CLIFF_ARC_COUNT)
            return combat_error("func_277190 cliff picture outside 486C70");
        arc = view->math->cliff_arcs[cliff->heading];
        *count += (arc[0] <= *angle && *angle <= arc[1]) ||
                  (arc[2] <= *angle && *angle <= arc[3]) ? 1 : -1;
        return 1;
    }
    return 0;
}

/* vt+368 277450: whether self hits target from above, on a slope or over a cliff. */
int ps2_func_277450(const ps2_object_t *self, const ps2_object_t *target,
                    const ps2_combat_damage_view_t *view) {
    const ps2_scn_map_t *map;
    float dx, dy, x, y, angle = -1.0f;
    int32_t steps, count = 0, last_x = -999, last_y = -999, side_x, side_y;
    if(self == NULL || target == NULL || view == NULL)
        return combat_error("invalid func_277450 args");
    if(target->z < self->z)
        return 1;
    dx = target->x - self->x;
    dy = target->y - self->y;
    if(dx == 0.0f && dy == 0.0f)
        return 0;
    if(self->owner == NULL || self->owner->registry == NULL ||
       (map = self->owner->registry->map) == NULL || map->tiles == NULL ||
       view->map_objects == NULL || view->math == NULL)
        return combat_error("missing func_277450 world");
    steps = abs(ps2_func_123350(fabsf(dx) < fabsf(dy) ? dy : dx)) * 2;
    if(steps == 0)
        return 0;
    dx /= (float)steps;
    dy /= (float)steps;
    side_x = fabsf(dy) < fabsf(dx) ? 0 : 1;
    side_y = 1 - side_x;
    x = self->x;
    y = self->y;
    for(int32_t i = 0; i < steps; ++i) {
        int32_t tx, ty;
        x += dx;
        y += dy;
        tx = ps2_func_123350(x);
        ty = ps2_func_123350(y);
        if(tx == last_x && ty == last_y)
            continue;
        for(int k = 0; k < 3; ++k) {
            const int32_t side = k == 0 ? 0 : k == 1 ? -1 : 1;
            const int found = cliff_277190(self, target, tx + side * side_x,
                                           ty + side * side_y, map, view, &angle, &count);
            if(found < 0)
                return -1;
            if(found != 0)
                break;
        }
        last_x = tx;
        last_y = ty;
    }
    return count > 0;
}

/* vt+154 276CA0: only a villager leaves meat on an animal it kills. */
int ps2_func_276CA0(const ps2_object_t *self, int16_t attacker_class) {
    const int16_t c = self->master->unit_class;
    return !(c == 9 || c == 10 || c == 0x3A) || attacker_class == 4 ||
           self->master->type == 0x3C;
}

/* vt+108 368B60: 274C90 for units, 2709B0 for buildings. */
int ps2_func_368B60(const ps2_object_t *self, const ps2_object_t *target,
                    const ps2_combat_damage_view_t *view, float *out) {
    const int heights = view != NULL && view->heights;
    int above = 0;
    if(self == NULL || target == NULL || out == NULL || self->master == NULL ||
       target->master == NULL)
        return combat_error("invalid func_368B60 args");
    if(heights && (above = ps2_func_277450(self, target, view)) < 0)
        return -1;
    *out = above ? 1.25f : self->z < target->z ? 0.75f : 1.0f;
    if(heights && self->master->type == GENIE_UNIT_BUILDING) { /* the relics inside */
        const float relics = bits_to_float(0x3F8CCCCDu); /* 4E2828, 1.1 */
        if(self->f16C > 0)
            *out *= relics;
        if(target->master->type == GENIE_UNIT_BUILDING && target->f16C > 0)
            *out /= relics;
    }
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

static int combat_count(ps2_object_player_t *player, int id, float amount) {
    if(player == NULL || player->vtable == NULL || player->vtable->add_resource == NULL)
        return 1;
    return player->vtable->add_resource(player, (int16_t)id, amount, 0) < 0 ? -1 : 1;
}

/* What the dead one had cost, in the resources that are really spent. */
static float combat_value(const ps2_object_master_t *master) {
    float value = 0.0f;
    for(int i = 0; i < 3; ++i)
        if(master->costs[i].id >= 0 && master->costs[i].mode == 1)
            value += (float)master->costs[i].amount;
    return value;
}

/* End of 274320 (units) and 26EF50 (buildings): the counts of both players
 * that the score and the statistics read. Trebuchets count as units there. */
static int combat_count_kill(const ps2_object_t *self, ps2_object_player_t *killer,
                             int razed) {
    ps2_object_player_t *victim = self->owner;
    const float value = combat_value(self->master);
    const int building = self->master->type == GENIE_UNIT_BUILDING;
    if(killer == NULL)
        return 1;
    if(combat_count(killer, razed ? 0x2B : 0x14, 1.0f) < 0 ||
       combat_count(victim, razed ? 0x9B : 0x9A, 1.0f) < 0 ||
       combat_count(killer, 0xAA, value) < 0 || combat_count(victim, 0x98, value) < 0)
        return -1;
    if(building && (combat_count(killer, 0xAC, value) < 0 ||
                    combat_count(victim, 0x99, value) < 0))
        return -1;
    if(victim->number <= 8 &&
       (combat_count(killer, (razed ? 0x75 : 0x44) + victim->number, 1.0f) < 0 ||
        combat_count(killer, (razed ? 0x7D : 0x6D) + victim->number, value) < 0))
        return -1;
    if(killer->number > 0 && killer->number <= 8 &&
       combat_count(victim, (razed ? 0x8F : 0x87) + killer->number, 1.0f) < 0)
        return -1;
    return 1;
}

/* Building vt+84. A part of a building passes the damage on to the whole. */
int ps2_func_26EF50(ps2_object_t *self, float factor, int32_t n_atk,
                    const ps2_technology_attack_t *attacks,
                    ps2_object_player_t *attacker_player, ps2_object_t *attacker,
                    const ps2_combat_damage_view_t *view) {
    float old_hp;
    int16_t id;
    if(self != NULL && self->f130 != NULL)
        self = self->f130;
    if(self == NULL || self->master == NULL || self->owner == NULL || view == NULL)
        return combat_error("invalid func_26EF50 args");
    old_hp = self->hitpoints;
    if(!(old_hp > 0.0f))
        return 1;
    if(ps2_func_195F40(self, factor, n_atk, attacks, attacker_player, attacker, view) < 0)
        return -1;
    if(old_hp - self->hitpoints < 1.0f)
        self->hitpoints = old_hp - 1.0f;
    id = self->master->id;
    if(self->hitpoints < 1.0f) {
        self->hitpoints = 0.0f;
        if(self->vtable != NULL && self->vtable->state3 != NULL &&
           self->vtable->state3(self) < 0)
            return -1;
        if(self->owner->number > 0) {
            if((id == 0x52 || id == 0x114) && attacker_player != NULL &&
               view->razed_event != NULL &&
               view->razed_event(attacker_player, id == 0x52 ? 7 : 5,
                                 self->owner->number) < 0)
                return -1;
            /* Walls do not count. */
            if(id != 0x48 && id != 0x75 && id != 0x9B &&
               combat_count_kill(self, attacker_player,
                   id != 0x2A && id != 0x14B && id != 0x2AA && id != 0x2DA &&
                   id != 0x2AB && id != 0x2D9) < 0)
                return -1;
        }
    }
    self->f3B = 0x3C;
    for(int i = 0; i < 4; ++i)
        if(self->child[i] != NULL)
            self->child[i]->hitpoints = self->hitpoints;
    return 1;
}

int ps2_func_274320(ps2_object_t *self, float factor, int32_t n_atk,
                    const ps2_technology_attack_t *attacks,
                    ps2_object_player_t *attacker_player, ps2_object_t *attacker,
                    const ps2_combat_damage_view_t *view) {
    float old_hp;
    if(self == NULL || self->master == NULL)
        return combat_error("invalid func_274320 args");
    if(view != NULL && view->full_counts && self->master->type == GENIE_UNIT_BUILDING)
        return ps2_func_26EF50(self, factor, n_atk, attacks, attacker_player, attacker, view);
    old_hp = self->hitpoints;
    if(old_hp < 1.0f)
        return 1;
    if(ps2_func_195F40(self, factor, n_atk, attacks, attacker_player, attacker, view) < 0)
        return -1;
    if(self->hitpoints < 1.0f && attacker != NULL && attacker->master != NULL &&
       view != NULL && view->heights &&
       ps2_func_276CA0(self, attacker->master->unit_class) == 0) {
        (void)ps2_func_268F50(self, 0, 1, 0.0f);
    }
    if((old_hp - self->hitpoints) < 1.0f)
        self->hitpoints = old_hp - 1.0f;
    if(self->hitpoints < 1.0f) {
        self->hitpoints = 0.0f;
        if(self->vtable != NULL && self->vtable->state3 != NULL)
            (void)self->vtable->state3(self);
        if(view != NULL && view->full_counts) {
            /* A dead sheep is nobody's, and nobody's dead do not count. */
            if(self->master->id == 0x252 && self->owner != NULL &&
               self->owner->number != 0 && view->give_to_gaia != NULL &&
               view->give_to_gaia(self) < 0)
                return -1;
            return self->owner != NULL && self->owner->number > 0
                ? combat_count_kill(self, attacker_player, 0) : 1;
        }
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

/* The hit itself: vt+108 height factor, vt+84 with the attacks of the master. */
static int combat_hit(ps2_object_t *self, ps2_object_t *target, ps2_object_t *source,
                      float factor, const ps2_combat_damage_view_t *view) {
    const genie_unit_t *g;
    ps2_technology_attack_t atk_buf[4];
    int32_t n_atk = 0;
    if(self->master->native_attributes) {
        n_atk = self->master->attack_count;
        if(n_atk > 0 && (self->master->attacks == NULL ||
           (size_t)n_atk > self->master->attack_capacity))
            return combat_error("missing native attack attribute backing");
        return ps2_func_274320(target, factor, n_atk, self->master->attacks,
                               self->owner, source, view);
    }
    g = self->master->genie_def;
    if(g != NULL && g->attack_count > 0) {
        n_atk = g->attack_count > 4 ? 4 : (int32_t)g->attack_count;
        for(int32_t i = 0; i < n_atk; ++i) {
            atk_buf[i].kind = g->attacks[i].type;
            atk_buf[i].amount = g->attacks[i].amount;
        }
    }
    return ps2_func_274320(target, factor, n_atk, atk_buf, self->owner, source, view);
}

static int combat_misses(const ps2_object_t *self) {
    return (ps2_func_1AAB30() * 100) / 32767 > (int32_t)self->master->f106;
}

/* vt+32C of units and buildings, 2777A0: the damage of an area. `skip` is left
 * out; `target` is the one aimed at, which rams hit even if not a building. */
int ps2_func_2777A0(ps2_object_t *self, ps2_object_t *source, const ps2_object_t *skip,
                    const ps2_object_t *target, float x, float y,
                    const ps2_combat_damage_view_t *view) {
    const ps2_object_master_t *master;
    const ps2_scn_map_t *map;
    const ps2_map_objects_t *lists;
    ps2_object_player_t *player;
    float blast;
    int x0, y0, x1, y1;
    int ram, falloff;
    if(self == NULL || self->master == NULL || view == NULL)
        return combat_error("invalid func_2777A0 attacker");
    master = self->master;
    blast = master->fFC;
    if(blast <= 0.0f)
        return 0;
    player = self->owner;
    if(player == NULL || player->registry == NULL || (map = player->registry->map) == NULL ||
       (lists = view->map_objects) == NULL || map->tiles == NULL)
        return combat_error("missing func_2777A0 world");
    ram = master->id == 0x23 || master->id == 0x1A6 || master->id == 0x224;
    falloff = master->id == 0x20F || master->id == 0x210;
    x0 = ps2_func_123350(x - blast) - 6;
    y0 = ps2_func_123350(y - blast) - 6;
    x1 = ps2_func_123350(x + blast) + 6;
    y1 = ps2_func_123350(y + blast) + 6;
    x0 = x0 < 0 ? 0 : x0;
    y0 = y0 < 0 ? 0 : y0;
    x1 = x1 > map->width ? map->width : x1;
    y1 = y1 > map->height ? map->height : y1;
    for(int ty = y0; ty < y1; ++ty)
        for(int tx = x0; tx < x1; ++tx) {
            const size_t tile = (size_t)ty * (size_t)map->width + (size_t)tx;
            for(int i = 0; i < map->tiles[tile].f0D; ++i) {
                ps2_object_t *hit = lists->items[tile][i];
                float dx, dy, d2, factor;
                int level;
                if(hit == NULL || hit->master == NULL || hit->owner == NULL)
                    return combat_error("invalid func_2777A0 tile object");
                if(hit == skip || hit == self)
                    continue;
                if((level = ps2_func_367560(hit)) < 0)
                    return -1;
                if((level & 0xFF) < (int)master->fE9 ||
                   (hit->master->type == GENIE_UNIT_BUILDING && hit->f130 != NULL))
                    continue;
                if(!(master->fF8 > 1.0f)) {
                    int ally;
                    if(player->vtable == NULL || player->vtable->is_ally == NULL)
                        return combat_error("missing func_2777A0 player vt+24");
                    if((ally = player->vtable->is_ally(player, hit->owner->number)) < 0)
                        return -1;
                    if(ally != 0)
                        continue;
                }
                if(ram && hit->master->type != GENIE_UNIT_BUILDING && hit != target)
                    continue;
                dx = fabsf(hit->x - x);
                dy = fabsf(hit->y - y);
                dx = hit->master->size_x < dx ? dx - hit->master->size_x : 0.0f;
                dy = hit->master->size_y < dy ? dy - hit->master->size_y : 0.0f;
                d2 = dy * dy + dx * dx;
                if(!(d2 < blast * blast) || combat_misses(self))
                    continue;
                if(ps2_func_368B60(self, hit, view, &factor) < 0)
                    return -1;
                if(master->f104 >= 0 || (falloff && hit != target)) {
                    float left = hit == target && hit->master->type == GENIE_UNIT_BUILDING ?
                                 blast : blast - sqrtf(d2);
                    factor *= left / blast;
                }
                if(master->id == 0xEF || master->id == 0x22E)
                    factor *= 0.5f;
                if(combat_hit(self, hit, source, factor, view) < 0)
                    return -1;
                if(hit->hitpoints < 1.0f && ps2_func_268F50(hit, 0, 1, 0.0f) < 0)
                    return -1;
            }
        }
    return 1;
}

static int combat_area(ps2_object_t *self, ps2_object_t *source, ps2_object_t *skip,
                       ps2_object_t *target, float x, float y, float z) {
    if(self->vtable == NULL || self->vtable->attack_32C == NULL)
        return combat_error("missing object vt+32C");
    return self->vtable->attack_32C(self, source, skip, target, x, y, z) < 0 ? -1 : 1;
}

/* (x, y, z) is where the hit happens: the attacker, or its missile. */
int ps2_func_195DD0(ps2_object_t *self, ps2_object_t *target, ps2_object_t *source,
                    float x, float y, float z, float factor,
                    const ps2_combat_damage_view_t *view) {
    float mult = 1.0f;

    if(self == NULL || self->master == NULL)
        return combat_error("invalid func_195DD0 attacker");
    if(target == NULL)
        return 0;
    if(self->master->fFC > 0.0f)
        return combat_area(self, source, NULL, target, x, y, z);
    if(self->master->id != 73 && self->master->id != 559 &&
       self->vtable != NULL && self->vtable->notify_event != NULL) {
        (void)self->vtable->notify_event(self, (int32_t)self->id, (int32_t)self->id,
                                         512, 600, (int32_t)target->id, 0);
    }
    if(combat_misses(self) && self->master->f104 < 0)
        return 1;
    if(ps2_func_368B60(self, target, view, &mult) < 0)
        return -1;
    return combat_hit(self, target, source, mult * factor, view);
}

/* TRIBE vt+338 275700: 195DD0, but who fights hand to hand and hurts an area
 * hits the one in front in full and whoever is around it apart. */
int ps2_func_275700(ps2_object_t *self, ps2_object_t *target, ps2_object_t *source,
                    float x, float y, float z, float factor,
                    const ps2_combat_damage_view_t *view) {
    const ps2_object_master_t *master;
    float mult = 1.0f;
    int result;
    if(self == NULL || self->master == NULL)
        return combat_error("invalid func_275700 attacker");
    if(target == NULL)
        return 0;
    master = self->master;
    if(master->fFC <= 0.0f || !(master->fF8 < bits_to_float(0x3F7D70A4u))) { /* 4E2950, 0.99 */
        result = ps2_func_195DD0(self, target, source, x, y, z, factor, view);
        if(result >= 0 && target->hitpoints < 1.0f && master->id == 0x2A &&
           ps2_func_268F50(target, 0, 1, 0.0f) < 0)
            return -1;
        return result;
    }
    if(combat_area(self, source, target, NULL, x, y, z) < 0)
        return -1;
    if(self->vtable->notify_event != NULL)
        (void)self->vtable->notify_event(self, (int32_t)self->id, (int32_t)self->id,
                                         512, 600, (int32_t)target->id, 0);
    if(combat_misses(self))
        return 1;
    if(ps2_func_368B60(self, target, view, &mult) < 0)
        return -1;
    return combat_hit(self, target, source, mult * factor, view);
}

/* Original 1D8710: aim at an explicit point, with an optional target object.
 * Unlike 1D8650 it leaves the missile's +107 byte alone. */
int ps2_func_1D8710(ps2_object_t *projectile, ps2_object_t *attacker, ps2_object_t *target,
                    float x, float y, float z, float max_range, uint32_t shot,
                    const ps2_action_queue_view_t *queue) {
    ps2_action_state_t *action;
    if(projectile == NULL || projectile->master == NULL ||
       projectile->fCC == NULL || queue == NULL || queue->actions == NULL)
        return combat_error("invalid func_1D8710 args");
    projectile->fF8 = shot;
    action = ps2_func_366C30(queue->actions);
    if(action == NULL)
        return combat_error("projectile action pool exhausted");
    if(ps2_func_13B740(action, projectile, 1, queue) < 0)
        return -1;
    action->kind = 8;
    action->x = x;
    action->y = y;
    action->z = z;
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
    return ps2_func_139430(projectile->fCC, action, queue);
}

int ps2_func_1D8650(ps2_object_t *projectile, ps2_object_t *attacker, ps2_object_t *target,
                    float max_range, uint32_t shot,
                    const ps2_action_queue_view_t *queue) {
    if(projectile == NULL || target == NULL)
        return combat_error("invalid func_1D8650 args");
    projectile->missile_f107 = attacker != NULL;
    return ps2_func_1D8710(projectile, attacker, target, target->x, target->y, target->z,
                           max_range, shot, queue);
}

static int combat_direct(ps2_object_t *self, ps2_object_t *target, ps2_object_t *source,
                         const ps2_combat_damage_view_t *view) {
    if(self->vtable != NULL && self->vtable->attack_338 != NULL)
        return self->vtable->attack_338(self, target, source, self->x, self->y, self->z, 1.0f);
    return ps2_func_275700(self, target, source, self->x, self->y, self->z, 1.0f, view);
}

/* Event 0x20F: a unit of a computer player hears of the missile that has left. */
static void combat_warn(const ps2_object_t *self, ps2_object_t *target) {
    if(self->master->fF8 > 1.0f && target->owner != NULL && target->owner->resource_f00 == 1 &&
       target->master != NULL && target->vtable != NULL && target->vtable->notify_event != NULL)
        (void)target->vtable->notify_event(target, (int32_t)self->id, (int32_t)target->id, 0x20F,
                                           (int32_t)self->id, ps2_func_123350(target->hitpoints),
                                           target->master->hitpoints);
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
        return combat_direct(self, target, source, view);

    if(self->owner == NULL || self->owner->master == NULL ||
       (size_t)master->f104 >= self->owner->master_count ||
       view == NULL || view->math == NULL)
        return combat_error("missing projectile master/math in func_195660");
    proj_master = self->owner->master[master->f104];
    if(proj_master == NULL)
        return combat_direct(self, target, source, view);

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
    if(master->id != 73 && master->id != 559 &&
       self->vtable != NULL && self->vtable->notify_event != NULL)
        (void)self->vtable->notify_event(self, (int32_t)self->id, (int32_t)self->id,
                                         0x200, 600, (int32_t)target->id, 0);
    combat_warn(self, target);
    return 1;
}

static int combat_spawn_missile(ps2_object_t *self, int32_t id, float x, float y, float z,
                                const ps2_combat_damage_view_t *view, ps2_object_t **missile) {
    const ps2_object_master_t *master;
    *missile = NULL;
    if(self->owner == NULL || self->owner->master == NULL || id < 0 ||
       (size_t)id >= self->owner->master_count || (master = self->owner->master[id]) == NULL)
        return 0;
    if(view->spawn_projectile != NULL)
        return view->spawn_projectile(self, master, x, y, z, missile);
    if(master->create != NULL)
        *missile = master->create(master, self->owner, x, y, z);
    return 1;
}

/* Original 2753E0: one extra arrow of a volley. The offset (ox, oy) moves the
 * aim point and, scaled down by master+154, the launch point too. */
static int combat_volley_arrow_2753E0(ps2_object_t *self, ps2_object_t *source,
                                      ps2_object_t *target, float x, float y, float z,
                                      float ox, float oy, const ps2_combat_damage_view_t *view) {
    const ps2_object_master_t *master = self->master;
    float s = 0.0f, c = 0.0f, lx, ly, lz, range, wx, wy, wz;
    ps2_object_t *missile = NULL;
    int32_t phase = ps2_func_123350((bits_to_float(0x40490FDBu) + 4096.0f * self->f7C) /
                                    bits_to_float(0x40C90FDBu));
    (void)ps2_func_33D560(view->math->half_sine, phase, &c);
    (void)ps2_func_33D530(view->math->half_sine, phase, &s);
    x = x + ox * -s + oy * c;
    y = y + ox * c + oy * s;
    lx = master->weapon_offset[0];
    ly = master->weapon_offset[1];
    lz = master->weapon_offset[2];
    if(master->f154 > 0.0f) {
        lx = lx + ox / master->f154;
        ly = ly + oy / master->f154;
    }
    wx = self->x + lx * -s + ly * c;
    wy = self->y + lx * c + ly * s;
    wz = self->z + lz;
    range = master->fF8 +
            sqrtf(master->size_x * master->size_x + master->size_y * master->size_y) + 6.0f;
    if(master->f158 >= 0 &&
       combat_spawn_missile(self, master->f158, wx, wy, wz, view, &missile) < 0)
        return -1;
    if(missile != NULL)
        source = NULL;
    else if(combat_spawn_missile(self, master->f104, wx, wy, wz, view, &missile) < 0)
        return -1;
    if(missile == NULL)
        return 1;
    if(ps2_func_1D8710(missile, source, target, x, y, z, range, self->fF8, view->queue) < 0)
        return -1;
    missile->f100[2] = self->id;
    return 1;
}

/* Extra missiles of this shot, and whether it is the first of its volley: the
 * part that 274FD0 and 274D20 share. */
static int32_t combat_volley(ps2_object_t *self, int *first) {
    const ps2_object_master_t *master = self->master;
    int32_t shots, total;
    *first = 1;
    if(master->f145 == 0)
        return 0;
    total = ps2_func_123350(self->f120);
    *first = self->f11A == 0;
    total = ((int32_t)master->f145 < total ? (int32_t)master->f145 : total) -
            (int32_t)self->f11A;
    if(master->unit_class == 13)
        shots = total;
    else if(master->f14C > 0.0f || master->f150 > 0.0f)
        shots = (int32_t)(ps2_func_1AAB30() << 1) / 0x7FFF + 1;
    else
        shots = 1;
    if(shots < total) {
        float reload = bits_to_float(0x3D4CCCCDu); /* 4E2804, 0.05 s */
        self->f11A = (uint8_t)(self->f11A + shots);
        memcpy(&self->fFC, &reload, sizeof(reload));
    } else {
        self->f11A = 0;
        shots = total;
    }
    return *first ? shots - 1 : shots;
}

/* Original 1958C0: the main missile at a point of the ground. It also tells the
 * units there (event 0x20F). */
static int combat_shoot_point_1958C0(ps2_object_t *self, ps2_object_t *source,
                                     float x, float y, float z,
                                     const ps2_combat_damage_view_t *view) {
    const ps2_object_master_t *master = self->master;
    const ps2_scn_map_t *map = self->owner != NULL && self->owner->registry != NULL ?
                               self->owner->registry->map : NULL;
    const ps2_map_objects_t *lists;
    float s = 0.0f, c = 0.0f, range;
    ps2_object_t *missile = NULL;
    int32_t phase;
    if(master->f104 < 0)
        return 0;
    phase = ps2_func_123350((bits_to_float(0x40490FDBu) + 4096.0f * self->f7C) /
                            bits_to_float(0x40C90FDBu));
    (void)ps2_func_33D560(view->math->half_sine, phase, &c);
    (void)ps2_func_33D530(view->math->half_sine, phase, &s);
    if(combat_spawn_missile(self, master->f104,
                            self->x + master->weapon_offset[0] * -s + master->weapon_offset[1] * c,
                            self->y + master->weapon_offset[0] * c + master->weapon_offset[1] * s,
                            self->z + master->weapon_offset[2], view, &missile) < 0)
        return -1;
    if(missile == NULL)
        return 0;
    if(map != NULL && map->tiles != NULL && x >= 0.0f && y >= 0.0f &&
       x < (float)map->width && y < (float)map->height)
        z = (float)map->tiles[(size_t)ps2_func_123350(y) * (size_t)map->width +
                              (size_t)ps2_func_123350(x)].elevation;
    range = master->fF8 +
            sqrtf(master->size_x * master->size_x + master->size_y * master->size_y) + 6.0f;
    if(ps2_func_1D8710(missile, source, NULL, x, y, z, range, self->fF8, view->queue) < 0)
        return -1;
    if(map != NULL && map->tiles != NULL && master->fF8 > 1.0f && master->fFC > 0.0f &&
       (lists = view->map_objects) != NULL && lists->items != NULL) {
        const int x0 = ps2_func_123350(x - master->fFC) - 2, y0 = ps2_func_123350(y - master->fFC) - 2;
        const int x1 = ps2_func_123350(x + master->fFC) + 2, y1 = ps2_func_123350(y + master->fFC) + 2;
        for(int ty = y0 < 0 ? 0 : y0; ty < y1 && ty < map->height; ++ty)
            for(int tx = x0 < 0 ? 0 : x0; tx < x1 && tx < map->width; ++tx) {
                const size_t tile = (size_t)ty * (size_t)map->width + (size_t)tx;
                for(int i = 0; i < map->tiles[tile].f0D; ++i) {
                    ps2_object_t *near = lists->items[tile][i];
                    if(near != NULL && near != self && near->master != NULL &&
                       (ps2_func_367560(near) & 0xFF) >= (int)master->fE9)
                        combat_warn(self, near);
                }
            }
    }
    if(self->vtable != NULL && self->vtable->notify_event != NULL)
        (void)self->vtable->notify_event(self, (int32_t)self->id, (int32_t)self->id,
                                         0x200, 600, -1, 0);
    return 1;
}

/* Original TRIBE vt+334 274D20: the attack at a point instead of a unit. */
int ps2_func_274D20(ps2_object_t *self, ps2_object_t *source, float x, float y, float z,
                    const ps2_combat_damage_view_t *view) {
    const ps2_object_master_t *master;
    int32_t shots;
    int first;
    if(self == NULL || self->master == NULL || view == NULL)
        return combat_error("invalid func_274D20 attacker");
    master = self->master;
    if(master->f104 < 0 && (master->f158 < 0 || self->owner == NULL ||
                            (size_t)master->f158 >= self->owner->master_count))
        return 1;
    if(view->math == NULL)
        return combat_error("missing func_274D20 math tables");
    shots = combat_volley(self, &first);
    for(int32_t i = 0; i < shots; ++i) {
        float ox = (master->f14C * (float)ps2_func_1AAB30()) / 32767.0f - master->f14C / 2.0f;
        float oy = (master->f150 * (float)ps2_func_1AAB30()) / 32767.0f - master->f150 / 2.0f;
        if(combat_volley_arrow_2753E0(self, source, NULL, x, y, z, ox, oy, view) < 0)
            return -1;
    }
    return first ? combat_shoot_point_1958C0(self, source, x, y, z, view) < 0 ? -1 : 1 : 1;
}

/* Original TRIBE vt+330 274FD0, the attack of units and buildings: 195660 plus
 * the extra arrows of master+145 (garrisoned buildings, chu ko nu, scorpions). */
int ps2_func_274FD0(ps2_object_t *self, ps2_object_t *target, ps2_object_t *source,
                    const ps2_combat_damage_view_t *view) {
    const ps2_object_master_t *master;
    ps2_object_t *flare = NULL;
    int32_t shots;
    int first;
    if(self == NULL || self->master == NULL || view == NULL)
        return combat_error("invalid func_274FD0 attacker");
    if(target == NULL)
        return 0;
    master = self->master;
    if((master->id == 0x20F || master->id == 0x210 || master->id == 0x2C2) && self->state == 2) {
        if(view->create_object == NULL || self->vtable == NULL || self->vtable->state3 == NULL)
            return combat_error("missing func_274FD0 demolition services");
        if(view->create_object(self->owner, 0x70, self->x, self->y, self->z, &flare) < 0)
            return -1;
        return self->vtable->state3(self) < 0 ? -1 : 1;
    }
    if(master->f104 < 0 && (master->f158 < 0 || self->owner == NULL ||
                            (size_t)master->f158 >= self->owner->master_count))
        return ps2_func_195660(self, target, source, view);
    if(view->math == NULL)
        return combat_error("missing func_274FD0 math tables");
    shots = combat_volley(self, &first);
    if(((first && master->f104 >= 0) || shots > 0) && target->owner != NULL &&
       target->owner->number > 0 && view->create_object != NULL) {
        /* The victim sees who shoots: a map revealer at the attacker. */
        if(view->create_object(target->owner, 0x70, self->x, self->y, self->z, &flare) < 0)
            return -1;
        if(flare != NULL && master->unit_class == 0x36)
            flare->carried_amount = flare->carried_amount * 2.0f;
    }
    for(int32_t i = 0; i < shots; ++i) {
        float ox, oy, height;
        ox = (master->f14C * (float)ps2_func_1AAB30()) / 32767.0f - master->f14C / 2.0f;
        oy = (master->f150 * (float)ps2_func_1AAB30()) / 32767.0f - master->f150 / 2.0f;
        if(ps2_func_3675D0(target, &height) < 0 ||
           combat_volley_arrow_2753E0(self, source, target, target->x, target->y,
                                      target->z + height / 2.0f, ox, oy, view) < 0)
            return -1;
    }
    if(first && master->f104 >= 0)
        return ps2_func_195660(self, target, source, view);
    return 1;
}

/* Whether the unit may go after its target (vt+114 and behavior vt+D0). */
static int combat_may_walk(const ps2_action_state_t *self, const ps2_action_attack_view_t *view) {
    ps2_object_t *owner = self->owner;
    ps2_behavior_slot_t *slot = NULL;
    float speed = 0.0f;
    int32_t known = 1;
    if(owner->vtable == NULL || owner->vtable->speed == NULL)
        return 1;
    if(owner->vtable->speed(owner, &speed) < 0)
        return -1;
    if(speed == 0.0f)
        return 0;
    if(view->behavior_D0 != NULL && owner->vtable->get_behavior != NULL) {
        if(owner->vtable->get_behavior(owner, &slot) < 0)
            return -1;
        if(slot != NULL && slot->state != NULL &&
           view->behavior_D0(slot->state, self->target_id, &known) < 0)
            return -1;
    }
    return known != 0;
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

    if(target == NULL || fabsf(target->x - self->x) > 0.5f ||
       fabsf(target->y - self->y) > 0.5f || fabsf(target->z - self->z) > 0.5f) {
        float near = dist;
        if(target != NULL && ps2_func_2690D0(owner, target, &near) < 0)
            return -1;
        if(near < self->f70) { /* too close to fire at it */
            int walks;
            *word = 0;
            if(self->f3C == 0 && owner->vtable != NULL && owner->vtable->notify_event != NULL)
                (void)owner->vtable->notify_event(owner, (int32_t)owner->id, (int32_t)owner->id,
                                                  0x1FE, -1, -1, -1);
            if((walks = combat_may_walk(self, view)) != 0)
                return walks < 0 ? -1 : 0;
            if(self->methods && self->methods->set_state)
                (void)self->methods->set_state(self, 13, view->queue);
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
    {
        const int walks = combat_may_walk(self, view);
        if(walks < 0)
            return -1;
        if(self->methods && self->methods->set_state)
            (void)self->methods->set_state(self, walks ? 4 : 13, view->queue);
    }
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
    /* master+0x3C: what the object leaves behind when it goes. */
    if(self->master->f3C < 0 || self->owner == NULL ||
       self->owner->master == NULL ||
       (size_t)self->master->f3C >= self->owner->master_count)
        return 1;
    trail_m = self->owner->master[self->master->f3C];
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
