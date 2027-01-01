#include "ps2_object_update.h"
#include "ps2_math.h"
#include "ps2_random.h"
#include "ps2_sound.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int update_error(const char *message) {
    fprintf(stderr, "ps2 object update: %s\n", message);
    return -1;
}

static float word_float(uint32_t word) {
    float value;
    memcpy(&value, &word, sizeof value);
    return value;
}

static uint32_t float_word(float value) {
    uint32_t word;
    memcpy(&word, &value, sizeof word);
    return word;
}

static int set_state(ps2_object_t *self, int32_t state) {
    if(self->vtable == NULL || self->vtable->set_state == NULL)
        return update_error("missing object vt+70");
    return self->vtable->set_state(self, state) < 0 ? -1 : 1;
}

static int set_graphic(ps2_object_t *self, const ps2_object_update_view_t *view,
                       const ps2_graphic_t *graphic) {
    if(self->vtable == NULL || self->vtable->set_graphic == NULL)
        return update_error("missing object vt+4C");
    return self->vtable->set_graphic(self, view->graphics, graphic) < 0 ? -1 : 1;
}

static int world_step(const ps2_object_update_view_t *view, float *step) {
    if(view->world == NULL)
        return update_error("missing owner world+AC");
    *step = view->world->step;
    return 1;
}

int ps2_func_331990(const ps2_object_registry_t *registry, int32_t player) {
    if(registry == NULL)
        return update_error("invalid func_331990 registry");
    return (uint32_t)registry->ai_active_player == (uint32_t)player ? 1 : 0;
}

int ps2_func_3319B0(const ps2_object_registry_t *registry, int32_t player,
                    uint32_t *time) {
    if(registry == NULL || time == NULL ||
       player < 0 || player >= PS2_SCN_MAX_PLAYERS)
        return update_error("invalid func_3319B0 registry/player");
    *time = registry->ai_player_time[player];
    return 1;
}

static int mark_building_tiles(ps2_object_t *self) {
    const ps2_object_master_t *master = self->master;
    ps2_object_registry_t *registry;
    int32_t x0, y0, x1, y1;
    if(master == NULL || self->owner == NULL || self->owner->registry == NULL)
        return update_error("missing building map for 1C9E00");
    registry = self->owner->registry;
    if(registry->map == NULL)
        return update_error("missing building map");
    x0 = ps2_func_123350((self->x - master->size_x) - 1.0f);
    y0 = ps2_func_123350((self->y - master->size_y) - 1.0f);
    x1 = ps2_func_123350(self->x + master->size_x);
    y1 = ps2_func_123350(self->y + master->size_y);
    return ps2_func_1C9E00(registry->map, x0, y0, x1, y1, 0);
}

static int combat_read_visibility(const ps2_object_registry_t *registry,
                                  int32_t x, int32_t y, uint32_t *mask) {
    const ps2_scn_map_t *map;
    if(registry == NULL || registry->map == NULL || registry->visibility_tiles == NULL)
        return update_error("missing func_196610 visibility map/tiles");
    map = registry->map;
    if(map->width <= 0 || map->height <= 0 ||
       x < 0 || x >= map->width || y < 0 || y >= map->height)
        return update_error("func_196610 visibility coordinate out of bounds");
    *mask = registry->visibility_tiles[(size_t)y * (size_t)map->width + (size_t)x];
    return 1;
}

static int combat_update_los_mask(ps2_object_t *self, const ps2_object_registry_t *registry,
                                  int32_t *out_sx, int32_t *out_sy) {
    const ps2_object_master_t *master = self->master;
    const ps2_object_t *region_owner = self;
    int32_t sx, sy;
    uint32_t tile_mask;
    uint8_t region_id;
    if(master == NULL)
        return update_error("missing func_196610 master");
    if(master->type == 0x50 && self->f130 != NULL) {
        region_owner = self->f130;
        sx = (int32_t)region_owner->x;
        sy = (int32_t)region_owner->y;
    } else {
        sx = ps2_func_123350(self->x);
        sy = ps2_func_123350(self->y);
    }
    if(combat_read_visibility(registry, sx, sy, &tile_mask) < 0)
        return -1;
    self->fF4 = tile_mask;
    region_id = region_owner->fC6;
    if(region_id > 0) {
        const ps2_scn_region_table_t *table = registry->region_table;
        const ps2_scn_region_points_t *pts;
        if(table == NULL || (int32_t)region_id > table->count ||
           region_id > PS2_SCN_REGION_CAPACITY || table->points[region_id - 1] == NULL)
            return update_error("invalid func_196610 region table entry");
        pts = table->points[region_id - 1];
        for(int16_t i = 0; i < pts->count; ++i) {
            if(combat_read_visibility(registry, sx + pts->points[i].x,
                                      sy + pts->points[i].y, &tile_mask) < 0)
                return -1;
            self->fF4 |= tile_mask;
        }
    }
    *out_sx = sx;
    *out_sy = sy;
    return 1;
}

/* DC: the first part of 196610 for an object that a saved game left as it
 * was at the start; static scenery is not updated and keeps its mask. */
int ps2_object_refresh_sight_mask(ps2_object_t *self) {
    int32_t x, y;
    if(self->pool_type < 0x46 || self->id < 0 || self->tile == NULL || self->owner == NULL)
        return 1;
    return combat_update_los_mask(self, self->owner->registry, &x, &y);
}

int ps2_func_196610(ps2_object_t *self, const ps2_object_update_view_t *view) {
    uint8_t ret;
    int res;
    if(self == NULL || view == NULL)
        return update_error("invalid func_196610 object");
    {
        float ffc = word_float(self->fFC);
        if(!(ffc <= 0.0f)) {
            float step, next;
            if(world_step(view, &step) < 0)
                return -1;
            next = ffc - step;
            self->fFC = float_word(next);
            if(next < 0.0f)
                self->fFC = 0u;
        }
    }
    res = ps2_func_13AA80(self, view);
    if(res < 0)
        return -1;
    ret = (uint8_t)res;
    if(self->id >= 0 && self->tile != NULL) {
        const ps2_object_master_t *master = self->master;
        ps2_object_player_t *owner = self->owner;
        ps2_object_registry_t *registry;
        uint32_t old_mask = self->fF4;
        int32_t sx, sy;
        if(owner == NULL || owner->registry == NULL)
            return update_error("missing func_196610 owner/registry");
        registry = owner->registry;
        if(combat_update_los_mask(self, registry, &sx, &sy) < 0)
            return -1;
        if(self->fF4 != old_mask) {
            int flag;
            if(ps2_func_3278E0(view->tracker, registry, self->id, owner->number, sx, sy,
                               self->fC7, master->unit_class, old_mask, self->fF4,
                               self->fD0, 9) < 0)
                return -1;
            flag = ps2_func_26AD20(self, 0x80);
            if(flag < 0)
                return -1;
            if(flag) {
                int32_t first_player = -1;
                if(registry->player_count > 0 && registry->players == NULL)
                    return update_error("missing func_196610 players array");
                for(size_t p = 1; p < registry->player_count; ++p) {
                    if((int32_t)p == owner->number)
                        continue;
                    if(p < 32u && (self->fF4 & (1u << p)) != 0u) {
                        first_player = (int32_t)p;
                        break;
                    }
                }
                if(first_player >= 0) {
                    ps2_object_player_t *captor = registry->players[first_player];
                    if(captor == NULL)
                        return update_error("missing func_196610 captor player");
                    if(captor->resource_f00 == 0) {
                        ps2_object_player_t *active = NULL;
                        int notify = 1;
                        if(view->object_58 == NULL)
                            return update_error("missing func_196610 object vt+58");
                        if(view->object_58(self, captor) < 0)
                            return -1;
                        if(ps2_func_186010(view->game_world, &active) < 0)
                            return -1;
                        if(captor == active) {
                            if(self->master->type == 0x50 && self->f130 != NULL)
                                notify = 0;
                            if(notify) {
                                void *panel = NULL;
                                if(view->sound == NULL || view->sound->play == NULL)
                                    return update_error("missing func_196610 sound playback");
                                if(view->sound->play(view->sound->context, 0x4029) < 0)
                                    return -1;
                                if(view->game_38 == NULL)
                                    return update_error("missing func_196610 game vt+38");
                                if(view->game_38(view->game, &panel) < 0)
                                    return -1;
                                if(panel != NULL) {
                                    if(view->flare_31A160 == NULL)
                                        return update_error("missing func_196610 flare 31A160");
                                    if(view->flare_31A160(panel, self->id, 1500, 2, 4) < 0)
                                        return -1;
                                }
                            }
                        }
                        if(ps2_func_26AD20(self, 0x80) > 0 &&
                           ps2_func_26AD60(self, 0x80) < 0)
                            return -1;
                    }
                }
            }
        }
    }
    if(self->fC8 != NULL) {
        ps2_object_player_t *owner = self->owner;
        int active;
        if(owner == NULL || owner->registry == NULL)
            return update_error("missing func_196610 AI timer owner/registry");
        active = ps2_func_331990(owner->registry, owner->number);
        if(active < 0)
            return -1;
        if(active) {
            uint32_t ai_time = 0;
            ps2_behavior_slot_t *slot = self->fC8;
            if(ps2_func_3319B0(owner->registry, owner->number, &ai_time) < 0)
                return -1;
            if(slot->state == NULL || view->behavior_1471F0 == NULL)
                return update_error("missing func_196610 behavior 1471F0");
            if(view->behavior_1471F0(slot->state, ai_time) < 0)
                return -1;
        }
    }
    return (int)ret;
}

int ps2_func_2734F0(ps2_object_t *self, const ps2_object_update_view_t *view) {
    const ps2_object_master_t *master;
    ps2_object_player_t *owner;
    float step;
    int res;
    uint8_t ret;
    if(self == NULL || view == NULL)
        return update_error("invalid func_2734F0 object");
    master = self->master;
    owner = self->owner;
    if(master == NULL)
        return update_error("missing func_2734F0 master");
    if(self->state == 2) {
        if(master->unit_class == 0x12) {
            if(owner == NULL || owner->resources == NULL || owner->resource_count <= 35u)
                return update_error("missing func_2734F0 owner resource 35");
            if(world_step(view, &step) < 0)
                return -1;
            self->carried_amount += step * owner->resources[35];
            if(!(self->carried_amount < 100.0f))
                self->carried_amount = 100.0f;
            self->carried_resource = 0x22;
        }
        if(master->unit_class == 0x35) {
            if(owner == NULL || owner->resources == NULL || owner->resource_count <= 83u)
                return update_error("missing func_2734F0 owner resource 83");
            if(world_step(view, &step) < 0)
                return -1;
            self->carried_amount += step * owner->resources[83];
            if(!(self->carried_amount < 100.0f))
                self->carried_amount = 100.0f;
            self->carried_resource = 0x22;
        }
    }
    if(master->unit_class == 0x28 && !(self->carried_amount <= 0.0f)) {
        if(owner == NULL || owner->registry == NULL)
            return update_error("missing func_2734F0 trebuchet timer owner/registry");
        self->f10C = (int16_t)(self->f10C - owner->registry->step_ms);
        if(self->f10C <= 0) {
            self->carried_amount -= 1.0f;
            for(int i = 0; i < 6; ++i)
                self->f100[i] = (int16_t)(self->f100[i] - 1);
            if(owner->resources == NULL || owner->resource_count <= 65u)
                return update_error("missing func_2734F0 owner resource 65");
            self->f10C = (int16_t)ps2_func_123350(1000.0f * owner->resources[65]);
        }
    }
    if(self->hitpoints < 1.0f && self->state == 2 &&
       (master->id == 0x20F || master->id == 0x210 || master->id == 0x2C2)) {
        if(view->object_32C == NULL)
            return update_error("missing func_2734F0 object vt+32C");
        if(view->object_32C(self, self, NULL, NULL, self->x, self->y, self->z) < 0)
            return -1;
    }
    res = ps2_func_196610(self, view);
    if(res < 0)
        return -1;
    ret = (uint8_t)res;
    master = self->master;
    if(master != NULL && (master->id == 0x2B4 || master->id == 0x2B6) &&
       !(self->hitpoints < 1.0f)) {
        owner = self->owner;
        if(owner == NULL || owner->resources == NULL || owner->resource_count <= 96u)
            return update_error("missing func_2734F0 berserk regen resource 96");
        if(!(owner->resources[96] <= 0.0f) &&
           self->hitpoints < (float)master->hitpoints) {
            float accum;
            if(world_step(view, &step) < 0)
                return -1;
            accum = word_float(self->f11C) + step;
            self->f11C = float_word(accum);
            while(!(word_float(self->f11C) < owner->resources[96])) {
                self->f11C = float_word(word_float(self->f11C) - owner->resources[96]);
                self->hitpoints += 1.0f;
                if(!(self->hitpoints < (float)self->master->hitpoints)) {
                    self->hitpoints = (float)self->master->hitpoints;
                    break;
                }
            }
        }
    }
    return (int)ret;
}

int ps2_func_280680(ps2_object_action_list_t *list, const ps2_action_queue_view_t *view) {
    ps2_action_node_t *node, *prev = NULL;
    int count = 0;
    if(list == NULL)
        return update_error("invalid func_280680 action list");
    node = list->head;
    while(node != NULL) {
        ps2_action_state_t *action = node->action;
        int res;
        uint8_t low;
        if(action == NULL || action->methods == NULL || action->methods->update_30 == NULL)
            return update_error("missing func_280680 action vt+30");
        res = action->methods->update_30(action, view);
        if(res < 0)
            return -1;
        low = (uint8_t)res;
        if(low == 1u || low == 3u) {
            ps2_action_node_t *next = node->next;
            if(prev == NULL)
                list->head = next;
            else
                prev->next = next;
            if(ps2_func_366AF0(view != NULL ? view->actions : NULL, action) < 0)
                return -1;
            if(action->methods->cleanup == NULL)
                return update_error("missing func_280680 action vt+68");
            if(action->methods->cleanup(action, view) < 0)
                return -1;
            if(ps2_func_138B50(view != NULL ? view->nodes : NULL, node) < 0)
                return -1;
            node = next;
        } else {
            prev = node;
            node = node->next;
            ++count;
        }
    }
    return count;
}

int ps2_func_270450(ps2_object_t *self,
                    const ps2_object_production_cancel_view_t *view) {
    ps2_object_player_t *owner;
    float storage = 0.0f;
    (void)view;
    if(self == NULL)
        return update_error("invalid func_270450 building");
    if(self->f157 == 0)
        return 1;
    if(self->f150 == NULL)
        return update_error("missing func_270450 queue array");
    owner = self->owner;
    if(owner == NULL || owner->vtable == NULL || owner->vtable->add_resource == NULL)
        return update_error("missing func_270450 owner vt+7C");
    if(ps2_func_2E6C60(owner, self->f150[0].id, &storage) < 0)
        return -1;
    if(self->owner->vtable->add_resource(self->owner, 0x50, -storage, 0) < 0)
        return -1;
    self->f150[0].count = (int16_t)(self->f150[0].count - 1);
    self->f158 = (uint8_t)(self->f158 - 1u);
    self->f159 = (uint8_t)(self->f159 + 1u);
    if(self->f150[0].count <= 0) {
        self->f157 = (uint8_t)(self->f157 - 1u);
        for(uint8_t i = 0; i < self->f157; ++i)
            self->f150[i] = self->f150[i + 1u];
        ps2_func_26FF60(self);
    }
    return 1;
}

int ps2_func_35D7C0(ps2_action_state_t *action, ps2_object_t *owner,
                    int16_t trained_id, int32_t f48_word, uint8_t flag,
                    const ps2_action_queue_view_t *view) {
    ps2_behavior_slot_t *slot = NULL;
    if(action == NULL || owner == NULL)
        return update_error("invalid func_35D7C0 action/owner");
    if(ps2_func_13B740(action, owner, 1, view) < 0)
        return -1;
    action->kind = 0x66;
    action->make_f48 = f48_word;
    action->make_f5C = 0;
    action->make_f60 = trained_id;
    action->make_f58 = 0.0f;
    action->f3C = (flag == 0) ? 1u : 0u;
    if(owner->vtable != NULL && owner->vtable->get_behavior != NULL) {
        if(owner->vtable->get_behavior(owner, &slot) < 0)
            return -1;
        if(slot != NULL) {
            if(slot->state == NULL)
                return update_error("missing func_35D7C0 behavior state");
            ps2_func_147180(slot->state, 719);
            ps2_func_1471B0(slot->state, 619);
        }
    }
    return 1;
}

int ps2_func_270660(ps2_object_t *self, const ps2_object_update_view_t *view) {
    int16_t ws_kind = 0, ws_a2 = 0, ws_a3 = 0;
    int ws;
    int res;
    uint8_t low;
    if(self == NULL || view == NULL)
        return update_error("invalid func_270660 building");
    if(self->f157 == 0)
        return 1;
    if(view->building_work_state == NULL)
        return update_error("missing func_270660 building vt+36C");
    ws = view->building_work_state(self, &ws_kind, &ws_a2, &ws_a3, 0, 0);
    if(ws < 0)
        return -1;
    if(ws != 0) {
        if(ws_kind == 0x66) {
            if(self->owner == NULL)
                return update_error("missing func_270660 owner");
            if(self->owner->resource_f00 == 0)
                return 1;
        }
        if(ws_kind == 0x67 || (uint32_t)(ws_kind - 0x7B) < 3u)
            return 1;
    }
    if(self->f14C == NULL)
        return update_error("missing func_270660 f14C list");
    if(self->f14C->head == NULL) {
        ps2_object_player_t *owner = self->owner;
        float neg_storage = 0.0f;
        int16_t reason = -1;
        if(self->f150 == NULL)
            return update_error("missing func_270660 queue array");
        if(owner == NULL || owner->resources == NULL || owner->resource_count <= 81u)
            return update_error("missing func_270660 owner resources");
        if(ps2_func_2E6C60(owner, self->f150[0].id, &neg_storage) < 0)
            return -1;
        {
            float r11 = owner->resources[11];
            float r81 = owner->resources[81];
            float r32 = owner->resources[32];
            if(!(neg_storage + (r11 + r81) <= r32)) {
                reason = 0x20;
            } else {
                float r4 = owner->resources[4];
                if((r4 - r81) - neg_storage < 0.0f)
                    reason = 4;
            }
        }
        if(reason != -1) {
            if(owner->resource_f00 != 0) {
                if(ps2_func_270530(self, view->production) < 0)
                    return -1;
                return 1;
            }
            if(self->f154 != reason) {
                if(self->f154 != -1) {
                    if(view->production == NULL || view->production->game_notify == NULL)
                        return update_error("missing func_270660 game vt+44");
                    if(view->production->game_notify(view->production->game, 0x7D,
                                                     owner->number, self->f154) < 0)
                        return -1;
                }
                self->f154 = reason;
                if(view->production == NULL || view->production->game_notify == NULL)
                    return update_error("missing func_270660 game vt+44");
                if(view->production->game_notify(view->production->game, 0x7C,
                                                 owner->number, self->f154) < 0)
                    return -1;
            }
            return 1;
        }
        if(self->f154 != -1) {
            if(view->production == NULL || view->production->game_notify == NULL)
                return update_error("missing func_270660 game vt+44");
            if(view->production->game_notify(view->production->game, 0x7D,
                                             owner->number, self->f154) < 0)
                return -1;
            self->f154 = -1;
        }
        if(view->actions == NULL || view->actions->actions == NULL)
            return update_error("missing func_270660 action pool");
        {
            ps2_action_state_t *action = ps2_func_366B70(view->actions->actions);
            if(action != NULL) {
                if(ps2_func_35D7C0(action, self, self->f150[0].id, -1, 0,
                                   view->actions) < 0)
                    return -1;
                if(ps2_func_139430(self->f14C, action, view->actions) < 0)
                    return -1;
            }
        }
    }
    if(view->actions == NULL || view->actions->update_list_18 == NULL)
        return update_error("missing func_270660 f14C list vt+18");
    res = view->actions->update_list_18(self->f14C, view->actions);
    if(res < 0)
        return -1;
    low = (uint8_t)res;
    if(low == 1u || low == 2u || low == 3u) {
        if(ps2_func_139580(self->f14C, view->actions) < 0)
            return -1;
        if(ps2_func_270450(self, view->production) < 0)
            return -1;
    }
    return 1;
}

static int building_update_sprite_construction(ps2_object_t *self,
                                               const ps2_object_update_view_t *view) {
    const ps2_object_master_t *master = self->master;
    if(master->build_time <= 0 || self->sprites == NULL || self->graphic == NULL)
        return 1;
    {
        uint8_t total = self->graphic->frames;
        uint8_t frame = (uint8_t)ps2_func_1233E0(
            (self->construction * (float)total) / (float)master->build_time);
        if(frame < total) {
            int current = ps2_func_182D20(self->sprites, view->sprite_nodes, self->graphic);
            if(current < 0)
                return -1;
            if((int32_t)frame != (int16_t)current) {
                if(ps2_func_182E00(self->sprites, view->sprite_nodes,
                                   self->graphic, frame) < 0)
                    return -1;
                if(mark_building_tiles(self) < 0)
                    return -1;
            }
        }
    }
    return 1;
}

int ps2_func_26D010(ps2_object_t *self, const ps2_object_update_view_t *view) {
    const ps2_object_master_t *master;
    int res;
    uint8_t ret;
    if(self == NULL || view == NULL)
        return update_error("invalid func_26D010 building");
    master = self->master;
    if(master == NULL)
        return update_error("missing func_26D010 master");
    if(master->unit_class == 0x1B || master->id == 0x46) {
        if(self->state == 0 && building_update_sprite_construction(self, view) < 0)
            return -1;
        if(!(self->construction < (float)self->master->build_time) &&
           set_state(self, 2) < 0)
            return -1;
        return ps2_func_2734F0(self, view);
    }
    if(self->f130 != NULL && !(self->f130->state < 7))
        self->f130 = NULL;
    for(int i = 0; i < 4; ++i) {
        if(self->child[i] != NULL && !(self->child[i]->state < 7))
            self->child[i] = NULL;
    }
    if(master->unit_class == 0x27) {
        if(view->gate_271640 == NULL)
            return update_error("missing func_26D010 gate 271640");
        if(view->gate_271640(self) < 0)
            return -1;
    }
    if(self->state == 2) {
        master = self->master;
        if(master == NULL)
            return update_error("missing func_26D010 state2 master");
        if(self->hitpoints <= word_float(0x3E4CCCCDu) * (float)master->hitpoints &&
           ps2_func_268500(self) > 0) {
            int count = ps2_func_268530(self);
            if(count < 0)
                return -1;
            for(int i = count - 1; i >= 0; --i) {
                ps2_object_t *child = ps2_func_268590(self, i);
                if(view->eject_26F590 == NULL)
                    return update_error("missing func_26D010 eject 26F590");
                if(view->eject_26F590(self, child, -1.0f, -1.0f) < 0)
                    return -1;
            }
            count = ps2_func_268530(self);
            if(count < 0)
                return -1;
            for(int i = count - 1; i >= 0; --i) {
                ps2_object_t *child = ps2_func_268590(self, i);
                if(child == NULL || child->vtable == NULL ||
                   child->vtable->detach == NULL || child->vtable->state7 == NULL)
                    return update_error("missing func_26D010 garrison child vt+E8/7C");
                if(child->vtable->detach(child) < 0 || child->vtable->state7(child) < 0)
                    return -1;
            }
        }
        if(self->owner == NULL || self->owner->registry == NULL)
            return update_error("missing func_26D010 timer owner/registry");
        {
            uint32_t diff = (uint32_t)self->owner->registry->timestamp - self->f144;
            int32_t periods = (int32_t)(diff / 1000u);
            if(periods > 0) {
                int count;
                self->f144 += (uint32_t)periods * 1000u;
                if(self->f3B > 0)
                    self->f3B = (uint8_t)(self->f3B - 1u);
                if(self->master->id == 0x68 && self->owner->fBA6 == 0) {
                    float gold = (0.25f * (float)self->f16C) * (float)periods;
                    if(self->owner->vtable == NULL || self->owner->vtable->add_resource == NULL)
                        return update_error("missing func_26D010 owner vt+7C");
                    if(self->owner->vtable->add_resource(self->owner, 3, gold, 1) < 0 ||
                       self->owner->vtable->add_resource(self->owner, 100, gold, 1) < 0)
                        return -1;
                }
                count = ps2_func_268530(self);
                if(count < 0)
                    return -1;
                for(int i = count - 1; i >= 0; --i) {
                    ps2_object_t *unit = ps2_func_268590(self, i);
                    if(unit != NULL && unit->master != NULL &&
                       unit->master->type == 0x46 && unit->f118 > 0) {
                        if(unit->f118 < 2u) {
                            ps2_behavior_slot_t *slot = NULL;
                            if(unit->vtable != NULL && unit->vtable->get_behavior != NULL) {
                                if(unit->vtable->get_behavior(unit, &slot) < 0)
                                    return -1;
                                if(slot != NULL) {
                                    if(view->actions == NULL ||
                                       view->actions->behavior_vt5C == NULL ||
                                       slot->state == NULL)
                                        return update_error("missing func_26D010 unit behavior vt+5C");
                                    if(view->actions->behavior_vt5C(slot->state, 1) < 0)
                                        return -1;
                                }
                            }
                            if(view->eject_26F590 == NULL)
                                return update_error("missing func_26D010 eject 26F590");
                            if(view->eject_26F590(self, unit, -1.0f, -1.0f) < 0)
                                return -1;
                        } else {
                            unit->f118 = (uint8_t)(unit->f118 - 1u);
                        }
                    }
                }
                count = ps2_func_268530(self);
                if(count < 0)
                    return -1;
                if(count > 0) {
                    int can_heal = !(self->master->f1AC <= 0.0f);
                    for(int i = 0; i < count; ++i) {
                        ps2_object_t *unit = ps2_func_268590(self, i);
                        if(!can_heal)
                            continue;
                        if(unit == NULL || unit->master == NULL)
                            return update_error("missing func_26D010 garrison unit/master");
                        if(unit->hitpoints < (float)unit->master->hitpoints) {
                            if(view->object_98 == NULL)
                                return update_error("missing func_26D010 object vt+98");
                            if(view->object_98(unit, self->master->f1AC) < 0)
                                return -1;
                        }
                    }
                }
            }
        }
    } else if(self->state == 0) {
        if(master->build_time > 0) {
            if(master->unit_class == 0x1B) {
                if(building_update_sprite_construction(self, view) < 0)
                    return -1;
            } else if(master->id == 0x32) {
                ps2_building_terrain_view_t painting;
                uint8_t terrain = (uint8_t)ps2_func_1233E0(
                    (3.0f * self->construction) / (float)master->build_time);
                if(terrain >= 3u)
                    terrain = 2u;
                if(view->building_terrain == NULL)
                    return update_error("missing farm construction terrain view");
                painting = *view->building_terrain;
                painting.deferred = &self->f15A;
                if(ps2_func_270A20(self, &painting,
                                   (uint8_t)(terrain + 29u)) < 0)
                    return -1;
            } else if(self->graphic != NULL) {
                uint8_t angles = self->graphic->angles;
                uint8_t stage = (uint8_t)ps2_func_1233E0(
                    (self->construction * (float)angles) / (float)master->build_time);
                if(stage < angles && stage != self->heading) {
                    self->heading = stage;
                    if(mark_building_tiles(self) < 0)
                        return -1;
                }
            }
        }
        if(!(self->construction < (float)self->master->build_time) &&
           set_state(self, 2) < 0)
            return -1;
    }
    res = ps2_func_2734F0(self, view);
    if(res < 0)
        return -1;
    ret = (uint8_t)res;
    if(self->state >= 3) {
        if(self->f128 == NULL || self->f12C == NULL)
            return update_error("missing func_26D010 f128/f12C list");
        if(self->f128->head != NULL && ps2_func_138D10(self->f128, view->actions) < 0)
            return -1;
        if(self->f12C->head != NULL && ps2_func_138D10(self->f12C, view->actions) < 0)
            return -1;
        if(ps2_func_270530(self, view->production) < 0)
            return -1;
    } else {
        int active = ps2_func_280680(self->f128, view->actions);
        if(active < 0)
            return -1;
        self->f127 = (uint8_t)active;
        if(ps2_func_280680(self->f12C, view->actions) < 0)
            return -1;
        if(ps2_func_270660(self, view) < 0)
            return -1;
    }
    return (int)ret;
}

int ps2_func_367CD0(ps2_object_t *self, const ps2_object_update_view_t *view) {
    if(self == NULL || view == NULL)
        return update_error("invalid func_367CD0 object");
    switch(self->pool_type) {
    case 0x50: return ps2_func_26D010(self, view);
    case 0x46: return ps2_func_2734F0(self, view);
    case 0x32: return ps2_func_196610(self, view);
    case 0x28: return ps2_func_13AA80(self, view);
    case 0x1E: return ps2_func_1DD700(self, view);
    case 0x14: return ps2_func_151C80(self, view);
    case 0x0A: return ps2_func_2660C0(self, view);
    case 0x19: return view->ghost_reach != NULL ? ps2_func_1AA560(self, view) : 0;
    default: return 0;
    }
}

/* Most of a map is trees and rocks that 2660C0 with 266430 leaves as they are. */
static inline int scenery_at_rest(const ps2_object_t *o) {
    return o->pool_type == 0x0A && o->state == 2 && (o->flags & 2u) == 0 && o->f1C == NULL &&
           o->master != NULL && o->master->damage_count == 0 && o->hitpoints >= 1.0f &&
           o->vtable != NULL && o->vtable->update_damage == ps2_func_266430;
}

/* 1 when it is gone. */
static int update_one(ps2_object_t *object, const ps2_object_update_view_t *view) {
    /* The live registry also contains projectiles, absent from 367CD0.
     * Their own vtable binds 196610 at +30. */
    const int status = object->pool_type == 0x3C ? ps2_func_196610(object, view) :
                                                   ps2_func_367CD0(object, view);
    if(status < 0)
        return -1;
    /* 1EBFD0 hands every object whose update returns nonzero to 367470;
     * the live binding retires finished (state 8) objects of any pool. */
    if(status != 1 || object->state != 8)
        return 0;
    if(view->retire_object == NULL)
        return update_error("missing object retirement binding");
    return view->retire_object(object) < 0 ? -1 : 1;
}

int ps2_func_1EBFD0(ps2_object_list_t *list, const ps2_object_update_view_t *view) {
    if(list == NULL || view == NULL)
        return update_error("invalid func_1EBFD0 list");
    for(int i = 0; i < list->count;) {
        ps2_object_t *object = list->items[i];
        if(object == NULL)
            return update_error("missing func_1EBFD0 object");
        if(!scenery_at_rest(object) && update_one(object, view) < 0)
            return -1;
        /* The last one takes the place of who leaves the list (1EBB10). */
        if(i < list->count && list->items[i] == object)
            ++i;
    }
    return 1;
}

int ps2_object_update_registry_tick(ps2_object_registry_t *registry,
                                    const ps2_object_update_view_t *view) {
    int32_t i;
    if(registry == NULL || view == NULL)
        return update_error("invalid object registry tick");
    if(registry->capacity < 0 || registry->capacity > PS2_OBJECT_REGISTRY_CAPACITY)
        return update_error("invalid object registry tick capacity");
    for(i = 0; (i = ps2_object_registry_next(registry, i)) < registry->capacity; ++i) {
        ps2_object_t *object = registry->objects[i];
        if(object == NULL)
            continue;
        if(scenery_at_rest(object))
            continue;
        if(update_one(object, view) < 0)
            return -1;
    }
    return 1;
}

int ps2_func_1392C0(ps2_object_action_list_t *self, const ps2_object_update_view_t *view) {
    ps2_action_state_t *action;
    ps2_action_node_t *node;
    int result;
    if(self == NULL || view == NULL)
        return update_error("invalid func_1392C0 action list");
    if(self->head == NULL)
        return 1;
    action = self->head->action;
    if(action == NULL || view->action_28 == NULL)
        return update_error("missing func_1392C0 head action vt+28");
    result = view->action_28(action, view->actions);
    if(result < 0)
        return -1;
    result = (uint8_t)result;
    /* The original reloads the head without a NULL test. */
    if(self->head == NULL)
        return update_error("func_1392C0 head removed by vt+28");
    for(node = self->head->next; node != NULL; node = node->next) {
        action = node->action;
        if(action == NULL || action->methods == NULL || action->methods->update_2C == NULL)
            return update_error("missing func_1392C0 following action vt+2C");
        if(action->methods->update_2C(action, view->actions) < 0)
            return -1;
    }
    if(result == 1 && ps2_func_139580(self, view->actions) < 0)
        return -1;
    return result;
}

int ps2_func_1FCC40(ps2_path_pair_t *pair, float step, ps2_object_t *object,
                    const ps2_object_update_view_t *view) {
    ps2_object_vector_t position = {0.0f, 0.0f, 0.0f};
    float speed;
    if(object == NULL)
        return 0;
    if(pair == NULL || view == NULL)
        return update_error("invalid func_1FCC40 pair");
    if(object->vtable == NULL || object->vtable->get_position == NULL)
        return update_error("missing func_1FCC40 object vt+220");
    if(object->vtable->get_position(object, &position) < 0)
        return -1;
    if(object->vtable->motion_speed_candidate == NULL)
        return update_error("missing func_1FCC40 object vt+278");
    if(object->vtable->motion_speed_candidate(object, pair->vectors[0][2],
            pair->vectors[1][2], step, &speed) < 0)
        return -1;
    pair->vectors[0][2] = speed;
    if(view->object_264 == NULL)
        return update_error("missing func_1FCC40 object vt+264");
    if(view->object_264(object, speed * step) < 0)
        return -1;
    return 1;
}

int ps2_func_1DD700(ps2_object_t *self, const ps2_object_update_view_t *view) {
    float step, sum;
    const float *vector;
    if(self == NULL || view == NULL)
        return update_error("invalid func_1DD700 object");
    if(self->fBC != NULL) {
        if(view->world == NULL)
            return update_error("missing func_1DD700 owner world");
        if(ps2_func_333EB0(view->world, &step) < 0 ||
           ps2_func_1FCC40(self->fBC, step, self, view) < 0)
            return -1;
        vector = self->fBC->vectors[0];
        sum = vector[0] * vector[0];
        sum = sum + vector[1] * vector[1];
        sum = sum + vector[2] * vector[2];
        self->f68 = float_word(sqrtf(sum));
    } else {
        self->f68 = 0;
    }
    return ps2_func_151C80(self, view);
}

static int forget_ghost(ps2_object_t *self) {
    if(self->vtable == NULL || self->vtable->state7 == NULL)
        return update_error("missing func_1AA560 object vt+7C");
    return self->vtable->state7(self);
}

/* A memory goes when its player sees the place again, and hides from the
 * allies who see it through another one. */
int ps2_func_1AA560(ps2_object_t *self, const ps2_object_update_view_t *view) {
    const uint32_t *reach;
    uint32_t mask, center, all;
    int result, x, y;
    if(self == NULL || view == NULL || view->ghost_reach == NULL)
        return update_error("invalid func_1AA560 object");
    result = ps2_func_151C80(self, view);
    if(result < 0)
        return -1;
    if(self->ghost_f8B != 0 && self->state <= 2)
        return forget_ghost(self) < 0 ? -1 : result;
    if(self->owner == NULL || self->owner->registry == NULL)
        return update_error("missing func_1AA560 owner/world");
    if(self->ghost_source == NULL)
        self->ghost_id = -1;
    else if(self->ghost_source->state > 6 ||
            ps2_func_332E60(self->owner->registry, self->ghost_id) != self->ghost_source) {
        self->ghost_source = NULL;
        self->ghost_id = -1;
    }
    x = ps2_func_123350(self->x);
    y = ps2_func_123350(self->y);
    if(combat_read_visibility(self->owner->registry, x, y, &center) < 0)
        return -1;
    all = center;
    if(self->ghost_f8A != 0) {
        const ps2_scn_region_table_t *table = self->owner->registry->region_table;
        const ps2_scn_region_points_t *points;
        uint32_t cell;
        if(table == NULL || self->ghost_f8A > table->count ||
           table->points[self->ghost_f8A - 1] == NULL)
            return update_error("invalid func_1AA560 region table entry");
        points = table->points[self->ghost_f8A - 1];
        for(int16_t i = 0; i < points->count; ++i) {
            if(combat_read_visibility(self->owner->registry, x + points->points[i].x,
                                      y + points->points[i].y, &cell) < 0)
                return -1;
            all |= cell;
        }
    }
    if(all == self->ghost_f80)
        return result;
    mask = self->owner->fog_visible_mask;
    if((all & mask) != 0 && self->state <= 2) {
        if(self->ghost_f8A != 0 && self->ghost_source != NULL &&
           (self->ghost_source->fF4 & mask) == 0 && (center & mask) == 0)
            self->ghost_f8B = 1;
        if(self->ghost_f8B == 0 && forget_ghost(self) < 0)
            return -1;
    }
    if(view->ghost_reach(self->owner, &mask, &reach) < 0)
        return -1;
    mask &= all;
    for(unsigned i = 0; mask != 0; ++i, mask >>= 1)
        if((mask & 1u) != 0)
            self->ghost_f84 |= reach[i];
    self->ghost_f80 = all;
    return result;
}

int ps2_func_1DD780(ps2_object_t *self, const ps2_object_update_view_t *view) {
    int moving;
    if(self == NULL || view == NULL)
        return update_error("invalid func_1DD780 object");
    if(self->vtable == NULL || self->vtable->is_moving == NULL)
        return update_error("missing func_1DD780 object vt+270");
    moving = self->vtable->is_moving(self);
    if(moving < 0)
        return -1;
    if(view->func_1EE040 == NULL)
        return update_error("missing func_1DD780 1EE040");
    return view->func_1EE040(view->obstructions, self, moving ? 0x10 : 0);
}

int ps2_func_13AA80(ps2_object_t *self, const ps2_object_update_view_t *view) {
    ps2_object_action_list_t *list;
    int result, status;
    uint8_t state;
    if(self == NULL || view == NULL)
        return update_error("invalid func_13AA80 object");
    result = ps2_func_1DD700(self, view);
    if(result < 0)
        return -1;
    result = (uint8_t)result;
    state = self->state;
    list = self->fCC;
    if(list == NULL)
        return update_error("missing func_13AA80 fCC action list");
    if(state >= 3) {
        if(list->head != NULL && ps2_func_138D10(list, view->actions) < 0)
            return -1;
    } else if(list->head == NULL) {
        if(state == 2) {
            if(self->master == NULL)
                return update_error("missing func_13AA80 master");
            if(self->master->fCC != -1) {
                if(view->object_304 == NULL)
                    return update_error("missing func_13AA80 object vt+304");
                if(view->object_304(self, self->master->fCC) < 0)
                    return -1;
            }
        }
    } else if(self->f1C != NULL) {
        if(ps2_func_1392C0(list, view) < 0)
            return -1;
    } else {
        status = ps2_func_139370(list, view->actions);
        if(status < 0)
            return -1;
        status = (uint8_t)status;
        if((status == 3 || status == 1) &&
           ps2_func_139580(self->fCC, view->actions) < 0)
            return -1;
    }
    if(ps2_func_1DD780(self, view) < 0)
        return -1;
    return result;
}

static int sprites_query(ps2_object_t *self,
                         int (*query)(ps2_sprite_list_t *, const ps2_graphic_t *, int32_t *),
                         const char *message, int32_t *value) {
    if(query == NULL)
        return update_error(message);
    return query(self->sprites, self->graphic, value) < 0 ? -1 : 1;
}

int ps2_func_151C80(ps2_object_t *self, const ps2_object_update_view_t *view) {
    const ps2_object_master_t *master;
    const ps2_graphic_t *secondary, *next;
    int32_t value;
    float step;
    int result;
    if(self == NULL || view == NULL)
        return update_error("invalid func_151C80 object");
    result = ps2_func_2660C0(self, view);
    if(result < 0)
        return -1;
    result = (uint8_t)result;
    if(self->state == 4) {
        if(sprites_query(self, view->sprites_20, "missing func_151C80 sprite vt+20",
                         &value) < 0)
            return -1;
        if((uint8_t)value == 0) {
            self->state = 5;
            self->f68 = 0;
        }
    } else if(self->state == 3) {
        if(self->master == NULL)
            return update_error("missing func_151C80 master");
        if(set_state(self, self->master->dying_graphic == NULL ? 5 : 4) < 0)
            return -1;
    }
    if(self->owner == NULL)
        return update_error("missing func_151C80 owner");
    if(world_step(view, &step) < 0)
        return -1;
    if(self->sprites == NULL)
        return update_error("missing func_151C80 sprite list");
    if(ps2_func_182890(self->sprites, view->sprite_nodes, step, word_float(self->f68)) < 0)
        return -1;
    master = self->master;
    if(master == NULL)
        return update_error("missing func_151C80 master");
    secondary = master->secondary_graphic;
    if(secondary == NULL)
        return result;
    if(self->graphic == master->standing_graphic)
        next = secondary;
    else if(self->graphic == secondary)
        next = NULL;
    else
        return result;
    if(sprites_query(self, view->sprites_30, "missing func_151C80 sprite vt+30",
                     &value) < 0)
        return -1;
    if(value == 0 || ps2_func_1AAB30() < 0x4000)
        return result;
    master = self->master;
    if(set_graphic(self, view, next != NULL ? master->secondary_graphic
                                            : master->standing_graphic) < 0)
        return -1;
    return result;
}

static int dying_update(ps2_object_t *self, const ps2_object_update_view_t *view) {
    const ps2_graphic_t *graphic;
    const ps2_object_master_t *master;
    ps2_object_player_t *owner;
    int32_t random, angles;
    uint8_t heading;
    if(!(self->hitpoints < 1.0f))
        return 0;
    if(set_state(self, 3) < 0)
        return -1;
    if(self->master == NULL)
        return update_error("missing func_2660C0 master");
    if(set_graphic(self, view, self->master->dying_graphic) < 0)
        return -1;
    graphic = self->graphic;
    if(self->sprites == NULL && graphic != NULL && (graphic->flags & 4) != 0 &&
       graphic->angles > 0) {
        angles = graphic->angles;
        random = ps2_func_1AAB30();
        heading = (uint8_t)((int32_t)((uint32_t)angles * (uint32_t)random) / 0x7FFF);
        self->heading = heading;
        if(!(heading < self->graphic->angles))
            self->heading = (uint8_t)(self->graphic->angles - 1);
    }
    master = self->master;
    if(master->f34 == NULL)
        return 0;
    random = ps2_func_1AAB30();
    owner = self->owner;
    if(owner == NULL || owner->registry == NULL)
        return update_error("missing func_2660C0 owner world");
    if(owner->number == (int32_t)owner->registry->current_player &&
       ps2_func_25F6E0(self->master->f34, view->sound, 0, 0, -1, -1) < 0)
        return -1;
    ps2_func_119858((uint32_t)random);
    return 0;
}

static int carried_update(ps2_object_t *self, const ps2_object_update_view_t *view) {
    const ps2_object_master_t *master;
    float rate, step, decay, carried;
    if(self->carried_resource != -1 && !(self->carried_amount <= 0.0f)) {
        master = self->master;
        if(master == NULL)
            return update_error("missing func_2660C0 master");
        rate = word_float(master->f6C);
        if(rate <= 0.0f)
            return 0;
        if(self->owner == NULL)
            return update_error("missing func_2660C0 owner");
        if(world_step(view, &step) < 0)
            return -1;
        decay = rate * step;
        if(self->owner->number != 0 && master->id != 0x165 && master->id != 0x2B9 &&
           master->id != 0x116)
            decay = decay * 8.0f;
        carried = self->carried_amount - decay;
        self->carried_amount = carried;
        if(carried < 0.0f)
            self->carried_amount = 0.0f;
        return 0;
    }
    if(set_state(self, 7) < 0)
        return -1;
    if(view->object_C8 == NULL)
        return update_error("missing func_2660C0 object vt+C8");
    return view->object_C8(self) < 0 ? -1 : 0;
}

int ps2_func_2660C0(ps2_object_t *self, const ps2_object_update_view_t *view) {
    ps2_object_player_t *owner;
    int flag, index;
    if(self == NULL || view == NULL)
        return update_error("invalid func_2660C0 object");
    flag = ps2_func_26AD20(self, 2);
    if(flag < 0)
        return -1;
    if(flag) {
        if(ps2_func_26AD60(self, 2) < 0 || ps2_func_26AD30(self, 1, 1) < 0)
            return -1;
        owner = self->owner;
        if(owner == NULL || owner->vtable == NULL || owner->vtable->remove == NULL)
            return update_error("missing func_2660C0 owner vt+114");
        if(owner->vtable->remove(owner, self, 0, (uint8_t)ps2_func_26AD20(self, 4),
                                 self->player_index) < 0)
            return -1;
        owner = self->owner;
        if(owner == NULL || owner->vtable == NULL || owner->vtable->add == NULL)
            return update_error("missing func_2660C0 owner vt+110");
        index = owner->vtable->add(owner, self, 1, (uint8_t)ps2_func_26AD20(self, 4));
        if(index < 0 && !ps2_object_player_add_skipped(owner, index, 1,
                (uint8_t)ps2_func_26AD20(self, 4)))
            return -1;
        self->player_index = (int16_t)index;
        return 0;
    }
    if(self->f1C != NULL) {
        if(self->f1C->state >= 3 && set_state(self, self->f1C->state) < 0)
            return -1;
        return 0;
    }
    switch(self->state) {
    case 2:
        if(self->vtable == NULL || self->vtable->update_damage == NULL)
            return update_error("missing func_2660C0 object vt+34");
        if(self->vtable->update_damage(self, view->damage) < 0)
            return -1;
        /* fall through */
    case 0:
        return dying_update(self, view);
    case 3:
    case 5:
        return carried_update(self, view);
    case 7:
        return set_state(self, 8) < 0 ? -1 : 0;
    case 8:
        return 1;
    default:
        return 0;
    }
}
