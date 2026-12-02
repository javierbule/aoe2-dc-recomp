#include "ps2_live_world.h"
#include "ps2_math.h"
#include "ps2_audio.h"
#include "ps2_random.h"
#include "ps2_triggers.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _arch_dreamcast
#include <malloc.h>
#endif

#ifdef __clang__
#pragma STDC FP_CONTRACT OFF
#endif

static char g_live_last_error[128] = "sin error";

static int live_error(const char *msg) {
  snprintf(g_live_last_error, sizeof g_live_last_error, "%s",
           msg ? msg : "error");
  fprintf(stderr, "ps2 live world: %s\n", g_live_last_error);
  return -1;
}

const char *ps2_live_world_last_error(void) { return g_live_last_error; }

static ps2_live_world_t *world_from_registry(const ps2_object_registry_t *reg) {
  if (reg == NULL)
    return NULL;
  return (ps2_live_world_t *)((uint8_t *)reg -
                              offsetof(ps2_live_world_t, registry));
}

static ps2_live_world_t *world_from_object(const ps2_object_t *obj) {
  if (obj == NULL || obj->owner == NULL || obj->owner->registry == NULL)
    return NULL;
  return world_from_registry(obj->owner->registry);
}

/* -------------------------------------------------------------------------
 * Sound / game / sprite / behavior / object adapters for PS2 views
 * ------------------------------------------------------------------------- */

static int live_game_vt44(void *game, int32_t a1, int32_t a2, int32_t a3,
                          int32_t a4, int32_t a5) {
  (void)game;
  (void)a1;
  (void)a2;
  (void)a3;
  (void)a4;
  (void)a5;
  return 0;
}

static int live_game_vt48(void *game, int32_t msg, int32_t num) {
  (void)game;
  (void)msg;
  (void)num;
  return 0;
}

static int live_game_vt38(void *game, void **panel) {
  (void)game;
  if (panel != NULL)
    *panel = NULL;
  return 0;
}

static ps2_live_world_t *g_audio_world;
static uint8_t g_missing_audio_ids[UINT16_MAX / 8u + 1u];

static void live_audio_missing(uint16_t sample) {
  uint8_t mask = (uint8_t)(1u << (sample & 7u));
  if ((g_missing_audio_ids[sample >> 3] & mask) == 0) {
    fprintf(stderr, "ps2 live audio: no playable cue for original sample %u\n", sample);
    g_missing_audio_ids[sample >> 3] |= mask;
  }
}

static unsigned live_civilization_id(const ps2_live_world_t *w, int player) {
  const ps2_object_civ_t *target;
  unsigned i;
  if (w == NULL || w->session == NULL || player < 0 ||
      player >= PS2_SCN_MAX_PLAYERS)
    return 0;
  target = w->session->player_civ[player];
  if (target == NULL)
    return 0;
  for (i = 0; i < GENIE_CIV_COUNT; ++i)
    if (w->session->civilizations[i] == target)
      return i;
  return 0;
}

static void live_unit_sound(ps2_live_world_t *w, const ps2_object_t *obj,
                            const ps2_sound_t *sound) {
  if (sound != NULL && obj->owner != NULL &&
      ps2_func_25F6E0(sound, &w->sound_view, 0, 0,
                       (int32_t)live_civilization_id(w, obj->owner->number),
                       -1) < 0)
    fprintf(stderr, "ps2 live audio: unit %d feedback failed\n", obj->id);
}

static int live_sound_set_levels(void *context, int32_t pan, int32_t volume) {
  ps2_live_world_t *w = context;
  w->sound_pan = pan;
  w->sound_volume = volume;
  return 0;
}

static int live_sound_play(void *context, uint16_t sample) {
  ps2_live_world_t *w = context;
  int cue;
  int pan = w->sound_pan, vol = w->sound_volume;
  int result;
  if (sample == UINT16_MAX || w->sound_master <= 0 || !ps2_audio_is_open())
    return 0;
  cue = ps2_audio_cue_from_id(sample);
  if (cue < 0) {
    live_audio_missing(sample);
    return 0;
  }
  pan = pan < 0 ? 0 : pan > 127 ? 127 : pan;
  vol = vol < 0 ? 0 : vol > 127 ? 127 : vol;
  result = ps2_audio_play_civ((uint32_t)cue, live_civilization_id(w, w->active_player),
                              pan, vol, w->sound_master);
  if (result == 0 && vol > 0)
    live_audio_missing(sample);
  return result < 0 ? -1 : 0;
}

static int live_sound_dummy(const ps2_sound_t *sound, int32_t pan,
                            int32_t atten, int32_t fa, int32_t fb) {
  ps2_live_world_t *w = g_audio_world;
  if (w == NULL)
    return 1;
  return ps2_func_25F6E0(sound, &w->sound_view, pan, atten, fa, fb) < 0 ? -1 : 1;
}

static int live_load_sounds(ps2_live_world_t *w) {
  size_t size = 0, off = 10, n = 0;
  uint8_t *raw = ps2_campaign_load_resource(170, &size);
  uint32_t total = 0, i, k = 0;
  if (raw == NULL) {
    fprintf(stderr, "ps2 live audio: sound definitions resource 170 unavailable\n");
    return -1;
  }
  if (size < off) {
    free(raw);
    fprintf(stderr, "ps2 live audio: truncated sound definitions\n");
    return -1;
  }
  while (off < size) {
    uint16_t cnt;
    if (size - off < 10) {
      free(raw);
      fprintf(stderr, "ps2 live audio: truncated sound definition header\n");
      return -1;
    }
    cnt = (uint16_t)(raw[off + 4] | raw[off + 5] << 8);
    if ((size - off - 10) / 23u < cnt) {
      free(raw);
      fprintf(stderr, "ps2 live audio: invalid sound definition extent\n");
      return -1;
    }
    total += cnt;
    off += 10 + (size_t)cnt * 23u;
    ++n;
  }
  w->sound_defs = calloc(n ? n : 1, sizeof *w->sound_defs);
  w->sound_entries = calloc(total ? total : 1, sizeof *w->sound_entries);
  if (w->sound_defs == NULL || w->sound_entries == NULL) {
    free(raw);
    return -1;
  }
  off = 10;
  w->sound_def_count = 0;
  while (w->sound_def_count < n) {
    uint16_t id = (uint16_t)(raw[off] | raw[off + 1] << 8);
    uint16_t cnt = (uint16_t)(raw[off + 4] | raw[off + 5] << 8);
    ps2_sound_t *def = &w->sound_defs[w->sound_def_count];
    off += 10;
    def->count = (int16_t)cnt;
    def->entries = &w->sound_entries[k];
    def->capacity = cnt;
    for (i = 0; i < cnt; ++i, off += 23, ++k) {
      const uint8_t *e = raw + off;
      uint32_t sid = e[13] | e[14] << 8 | (uint32_t)e[15] << 16 | (uint32_t)e[16] << 24;
      ps2_sound_entry_t *d = &w->sound_entries[k];
      d->sample = (uint16_t)sid;
      d->f02 = (uint16_t)(sid >> 16);
      d->weight = (int16_t)(e[17] | e[18] << 8);
      d->filter_a = (int16_t)(e[19] | e[20] << 8);
      d->filter_b = (int16_t)(e[21] | e[22] << 8);
    }
    if (id < 512)
      w->sound_slots[id] = def;
    ++w->sound_def_count;
  }
  free(raw);
  return 0;
}

static int live_behavior_vt5C(ps2_behavior_state_t *state, int32_t value) {
  (void)state;
  (void)value;
  return 1;
}

static int live_behavior_vt1C(ps2_behavior_state_t *state, int32_t a1,
                              int32_t a2, int32_t a3, int32_t t0, int32_t t1,
                              int32_t t2, float f12, float f13, float f14,
                              float f15) {
  (void)a1;
  (void)a2;
  (void)a3;
  (void)t0;
  (void)t1;
  (void)t2;
  (void)f12;
  (void)f13;
  (void)f14;
  (void)f15;
  if (state != NULL)
    return ps2_func_147BD0(state, a1, a2, a3, t0, t1, t2);
  return 1;
}

/* Adaptation of owner vt+0x1B8 (1DDBE0 -> path request 1FE340), whose
 * pathfinder is not ported: the target is reachable when the original
 * point query 1DD7E0 accepts the owner on one of the 4 points just outside
 * the target's footprint edges (diagonal corners are not trusted because
 * the obstruction grid is tile-quantized). Rejects resources buried under
 * buildings or inside a forest, as the original path request does. */
static int live_target_reachable(ps2_live_world_t *w, ps2_object_t *owner,
                                 const ps2_object_t *target) {
  static const int8_t dirs[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
  float ox = owner->master != NULL ? owner->master->size_x : 0.0f;
  float rx = (target->master != NULL ? target->master->size_x : 0.0f) + ox + 0.1f;
  float ry = (target->master != NULL ? target->master->size_y : 0.0f) + ox + 0.1f;
  for (int i = 0; i < 4; ++i) {
    int rc = ps2_func_1DD7E0(owner, &w->point_query_view,
                             target->x + (float)dirs[i][0] * rx,
                             target->y + (float)dirs[i][1] * ry);
    if (rc < 0)
      return -1;
    if (rc != 0)
      return 1;
  }
  return 0;
}

/* Port of UnitAI vt+0x4C (14EE90): nearest indexed object of a category,
 * searched from the owner (or a same-region "near" object), with up to four
 * widening stages; reachability through live_target_reachable. */
static int live_behavior_vt4C(ps2_behavior_state_t *state, int32_t category,
                              int32_t near_id, int32_t limit, int32_t out,
                              int32_t *result) {
  ps2_live_world_t *w;
  ps2_object_t *self_owner, *origin, *near = NULL;
  ps2_object_index_t *index;
  int32_t exclude[100], excluded = 0, rejects = 0, mode = 2;
  (void)out;
  if (result == NULL)
    return -1;
  *result = -1;
  if (state == NULL || (self_owner = state->owner) == NULL ||
      (w = world_from_object(self_owner)) == NULL)
    return 1;
  index = self_owner->owner->object_index;
  origin = self_owner;
  if (near_id != -1) {
    near = ps2_func_332E60(&w->registry, near_id);
    if (near != NULL &&
        (uint8_t)ps2_func_269FF0(near, &w->region_view) ==
            (uint8_t)ps2_func_269FF0(self_owner, &w->region_view)) {
      origin = near;
      mode = 0;
    }
  }
  if (limit == -1)
    mode = mode == 0 ? 1 : 3;
  while (mode < 4 && excluded < 100 && rejects < 30) {
    ps2_object_index_record_t *rec = ps2_func_3283C0(
        index, ps2_func_123350(origin->x), ps2_func_123350(origin->y),
        category, exclude, excluded);
    ps2_object_t *obj;
    int advance = 0;
    if (rec == NULL)
      advance = 1;
    else if ((obj = ps2_func_332E60(&w->registry, rec->id)) == NULL) {
      exclude[excluded++] = rec->id;
      continue;
    } else {
      float d = (float)(rec->data & 0xFF);
      if (origin == self_owner && self_owner->master != NULL &&
          d > self_owner->master->los + 5.0f)
        advance = 1;
      else if (origin == near && near->master != NULL &&
               d > near->master->los + 10.0f)
        advance = 1;
      else if (self_owner->state < 2 ||
               (limit != -1 && (mode == 0 || mode == 2) &&
                (int32_t)obj->f3A >= limit)) {
        exclude[excluded++] = rec->id;
        ++rejects;
        continue;
      } else {
        int reachable = live_target_reachable(w, self_owner, obj);
        if (reachable < 0)
          return -1;
        if (reachable) {
          *result = rec->id;
          return 1;
        }
        exclude[excluded++] = rec->id;
        ++rejects;
        continue;
      }
    }
    if (advance) {
      if (mode == 1) {
        origin = self_owner;
        mode = limit == -1 ? 3 : 2;
      } else
        ++mode;
    }
  }
  return 1;
}

/* Adaptation of UnitAI vt+0x48 (14EA50) as called from 2C5340
 * (list filter -1, state filter -1, master+8 filter -1): nearest object of
 * unit class `unit_class` around the owner. The original reads the global
 * visible-unit lists filled by vt+0x2C (147D80 -> 327A30, radius
 * max(LOS, size + 1) capped at 15 tiles, tile distance table minus the
 * object's size byte); that manager is not ported, so the registry is
 * scanned with the 3283C0 tile metric instead. Kept filters: self, state
 * < 7, f3A < max_f3A, alive livestock (0x3A) of another player, and owner
 * vt+0x1B8 reachability. vt+0x138/vt+0x228 (0x6B) are not ported. Called
 * only from the 0x202 search event (every 10 s per idle gatherer). */
static int live_behavior_vt48(ps2_behavior_state_t *state, int32_t unit_class,
                              int32_t max_f3A, int32_t *result) {
  ps2_live_world_t *w;
  ps2_object_t *self_owner;
  int32_t radius, best_d = 0x7FFFFFFF, sx, sy;
  *result = -1;
  if (state == NULL || (self_owner = state->owner) == NULL ||
      self_owner->master == NULL || (w = world_from_object(self_owner)) == NULL)
    return 1;
  radius = ps2_func_123350(self_owner->master->los);
  if (radius < ps2_func_123350(self_owner->master->size_x) + 1)
    radius = ps2_func_123350(self_owner->master->size_x) + 1;
  if (radius > 15)
    radius = 15;
  sx = ps2_func_123350(self_owner->x);
  sy = ps2_func_123350(self_owner->y);
  for (int32_t n = 0; n < w->registry.capacity; ++n) {
    ps2_object_t *obj = w->registry.objects[n];
    int32_t dx, dy, lo, hi, d, size;
    int reachable;
    if (obj == NULL || obj == self_owner || obj->master == NULL ||
        obj->state >= 7 || obj->master->unit_class != unit_class)
      continue;
    if (max_f3A != -1 && !((int32_t)obj->f3A < max_f3A))
      continue;
    if (unit_class == 0x3A && obj->owner != self_owner->owner && obj->state == 2)
      continue;
    dx = abs(ps2_func_123350(obj->x) - sx);
    dy = abs(ps2_func_123350(obj->y) - sy);
    lo = dx < dy ? dx : dy;
    hi = dx < dy ? dy : dx;
    d = (int32_t)floorf(0.61f + 1.4f * (float)lo) + (hi - lo);
    if (d > radius) {
      size = ps2_func_123350(obj->master->size_x);
      d = size >= d ? 1 : d - size;
      if (d > radius)
        continue;
    }
    if (d >= best_d)
      continue;
    if ((reachable = live_target_reachable(w, self_owner, obj)) < 0)
      return -1;
    if (!reachable)
      continue;
    best_d = d;
    *result = obj->id;
  }
  return 1;
}

static int live_behavior_vtD0(ps2_behavior_state_t *state, int32_t id,
                              int32_t *result) {
  (void)state;
  (void)id;
  if (result != NULL)
    *result = 1;
  return 1;
}

/* Port of slot vt+0x168 (2C34C0): kind f2B 1 -> 2C49D0, 2 -> 2C80E0,
 * otherwise 14BF00 (-1). Maps a resource value to its index category. */
static int live_head_vt168(ps2_behavior_slot_t *head, int32_t value,
                           int32_t *result) {
  int32_t category = -1;
  if (result == NULL)
    return -1;
  if (head != NULL && head->state != NULL) {
    if (head->state->f2B == 1) {
      switch (value) {
      case 0x21: case 5: case 0x1F: category = 2; break;
      case 0xF: category = 0; break;
      case 8: category = 3; break;
      case 0x20: category = 4; break;
      case 7: category = 1; break;
      default: break;
      }
    } else if (head->state->f2B == 2) {
      if (value == 0x1F || value == 5 || value == 0x21)
        category = 2;
    }
  }
  *result = category;
  return 1;
}

/* Port of 149EE0 with a1 = 1: owner vt+0x180 (276120) retargets a running
 * kind 0x6E gather action; the action-creation branch of 276120 and the
 * 13B5A0 default of other owners are not ported (returns 0 like 13B5A0). */
static int live_behavior_149EE0(ps2_behavior_state_t *state, int32_t id) {
  ps2_object_t *owner = state->owner, *obj;
  ps2_action_state_t *action;
  ps2_live_world_t *w = world_from_object(owner);
  if (w == NULL || live_behavior_vt5C(state, 1) < 0)
    return -1;
  if ((obj = ps2_func_332E60(&w->registry, id)) == NULL)
    return 0;
  action = owner->fCC != NULL ? ps2_func_139860(owner->fCC) : NULL;
  if (action == NULL || action->kind != 0x6E || action->methods == NULL ||
      action->methods->retarget == NULL)
    return 0;
  if (action->methods->retarget(action, obj, obj->x, obj->y, obj->z) < 0)
    return -1;
  ps2_func_1471B0(state, 0x265);
  ps2_func_14BD90(state, (int16_t)id,
                  obj->master != NULL ? obj->master->unit_class : -1,
                  obj->x, obj->y, obj->z);
  return 1;
}

/* Port of the villager (f2B == 1) UnitAI event handler 2C4A80, event 0x202
 * (gather search, 2C5340) with task 0x265: pick the nearest resource of the
 * same class and retarget. Other events/tasks (14D2A0, 2C557C...) are not
 * ported and leave the record unhandled (0). vt+0x24 (record forward) is
 * not ported. */
static int live_behavior_event_2C4A80(ps2_behavior_state_t *state,
                                      const ps2_behavior_record_t *rec) {
  int16_t event, s2;
  int32_t value1, value2, category = -1, id = -1, r;
  ps2_behavior_slot_t head;
  memcpy(&event, rec->payload + 2, sizeof event);
  memcpy(&value1, rec->payload + 10, sizeof value1);
  memcpy(&value2, rec->payload + 14, sizeof value2);
  if (state->f2B != 1 || event != 0x202 || state->f44[2] != 0x265)
    return 0;
  s2 = state->f44[4];
  if (s2 == -1)
    s2 = state->f60[3];
  if (s2 == -1)
    s2 = (int16_t)value1;
  if (s2 == -1) {
    ps2_func_14BCE0(state);
    return live_behavior_vt5C(state, 1) < 0 ? -1 : 2;
  }
  memset(&head, 0, sizeof head);
  head.state = state;
  if (live_head_vt168(&head, s2, &category) < 0)
    return -1;
  if (category == -1) {
    if (live_behavior_vt48(state, s2, s2 == 0x31 ? 1 : -1, &id) < 0)
      return -1;
  } else if (live_behavior_vt4C(state, category, value2,
                                category == 0 ? 2 : -1, 0, &id) < 0)
    return -1;
  if (id != -1) {
    if ((r = live_behavior_149EE0(state, id)) < 0)
      return -1;
    if (r == 1)
      return 3;
    ps2_func_14BCE0(state);
    return live_behavior_vt5C(state, 1) < 0 ? -1 : 2;
  }
  if (state->owner->owner != NULL && state->owner->owner->resource_f00 == 1) {
    ps2_func_14BCE0(state);
    if (live_behavior_vt5C(state, 1) < 0)
      return -1;
  }
  return 2;
}

/* Event loop of UnitAI update 1471F0: each queued record goes to vt+0xDC
 * (2C3530 -> 2C4A80); 4 stops the update, 3/0xD stop the loop; the queue is
 * then flushed by 150F50. The pre/post task bookkeeping of 1471F0 (vt+0x38,
 * vt+0xE0, vt+0x9C, 151120/1511A0 ...) is not ported. */
static int live_behavior_1471F0(ps2_behavior_state_t *state, uint32_t time) {
  if (state == NULL || state->owner == NULL)
    return -1;
  if (state->owner->state >= 3)
    return 0;
  for (int32_t i = 0; i < state->f32; ++i) {
    int r = live_behavior_event_2C4A80(state, &state->f40[i]);
    if (r < 0)
      return -1;
    if (r == 4)
      return ps2_func_150F50(state, time, live_behavior_vt5C) < 0 ? -1 : 0;
    if (r == 3 || r == 0xD)
      break;
  }
  return ps2_func_150F50(state, time, live_behavior_vt5C) < 0 ? -1 : 1;
}

static int live_14BDC0(ps2_behavior_state_t *state, struct ps2_visibility *vis,
                       int32_t x, int32_t y) {
  (void)state;
  (void)vis;
  (void)x;
  (void)y;
  return 0;
}

/* -------------------------------------------------------------------------
 * Object vtable callbacks
 * ------------------------------------------------------------------------- */

static ps2_sprite_list_t *live_create_sprites(ps2_object_t *self) {
  ps2_live_world_t *w = world_from_object(self);
  ps2_sprite_list_t *list;
  if (w == NULL || w->sprite_lists == NULL)
    return NULL;
  if (self->pool_type == 0x3C || w->sprite_list_used >= PS2_LIVE_SPRITE_LIST_CAP) {
    for (int i = w->sprite_list_used - 1; i >= 0; --i) {
      if (w->sprite_lists[i].owner == NULL)
        return ps2_func_1820D0(&w->sprite_lists[i], self);
    }
  }
  if (w->sprite_list_used >= PS2_LIVE_SPRITE_LIST_CAP)
    return NULL;
  list = &w->sprite_lists[w->sprite_list_used++];
  return ps2_func_1820D0(list, self);
}

static ps2_object_action_list_t *
live_create_actions(ps2_object_t *self, ps2_object_action_pool_t *pool) {
  if (self == NULL || self->master == NULL)
    return NULL;
  if (self->master->type >= 70)
    return ps2_func_273320(self, pool);
  return ps2_func_139D40(self, pool);
}

static int live_reveal(const ps2_object_t *self, ps2_object_player_t *player,
                       int32_t rect, int32_t range, int32_t mode) {
  if (self != NULL && self->master != NULL &&
      self->master->type == GENIE_UNIT_BUILDING)
    return ps2_func_26D960(self, player, rect, range, mode);
  return ps2_func_368A70(self, player, rect, range, mode);
}

static int live_remove_vision(const ps2_object_t *self,
                              ps2_object_player_t *player, int32_t rect,
                              int32_t range, int32_t mode) {
  if (self != NULL && self->master != NULL &&
      self->master->type == GENIE_UNIT_BUILDING)
    return ps2_func_26DA20(self, player, rect, range, mode);
  return ps2_func_368AB0(self, player, rect, range, mode);
}

static int live_set_graphic(ps2_object_t *self,
                            const ps2_object_graphic_view_t *view,
                            const ps2_graphic_t *graphic) {
  if (self != NULL && self->master != NULL && self->master->type >= 70)
    return ps2_func_367FA0(self, view, graphic);
  return ps2_func_1DC9D0(self, view, graphic);
}

static int live_move_dispatch(ps2_object_t *self,
                              const ps2_object_derived_motion_view_t *view,
                              float x, float y, float z, float *height) {
  return ps2_func_367EE0(self, view, x, y, z, height);
}

static int live_speed_114(const ps2_object_t *self, float *speed) {
  return ps2_func_2796A0(self, speed);
}

static int live_refresh_heading_2E8(ps2_object_t *self,
                                    const ps2_sprite_creation_view_t *sprites) {
  if (self != NULL && self->master != NULL && self->master->type >= 80)
    return ps2_func_26EE70(self, sprites);
  return ps2_func_1DCF10(self, sprites);
}

static void live_set_angle_C4(ps2_object_t *self, float angle) {
  ps2_live_world_t *w = world_from_object(self);
  if (self == NULL)
    return;
  self->f7C = angle;
  if (w != NULL)
    (void)live_refresh_heading_2E8(self, &w->sprite_creation_view);
}

static void live_destroy_14(ps2_object_t *self, int mode) {
  ps2_live_world_t *w = world_from_object(self);
  (void)mode;
  if (w != NULL && self != NULL)
    (void)ps2_func_2637C0(self, &w->destruction_view);
}

static void live_recycle_398(ps2_object_t *self) {
  ps2_live_world_t *w = world_from_object(self);
  if (w != NULL && self != NULL)
    (void)ps2_func_367470(&w->object_pool, self);
}

static int live_retire_projectile(ps2_object_t *self) {
  ps2_live_world_t *w = world_from_object(self);
  if (w == NULL || self->fCC == NULL)
    return live_error("missing projectile retirement world/action list");
  if (ps2_func_138AB0(self->fCC, &w->action_queue_view) < 0)
    return -1;
  self->fCC = NULL;
  /* The live sprite list is pooled, whereas the base destructor frees it. */
  if (ps2_func_1820F0(self->sprites, &w->sprite_nodes, 0) < 0)
    return -1;
  self->sprites = NULL;
  if (ps2_func_2637C0(self, &w->destruction_view) < 0)
    return -1;
  memset(self, 0, sizeof(*self));
  return 1;
}

static int live_leave_group(ps2_object_t *self) {
  return ps2_func_1520A0(self);
}

static int live_constrain_motion(ps2_object_t *self, ps2_path_pools_t *paths,
                                 const float point[3], int32_t force,
                                 int32_t changed, float scratch[3]) {
  (void)force;
  return ps2_func_1E30A0(self, paths, point, changed, scratch);
}

static int live_func_1EE040(ps2_obstruction_view_t *manager,
                            ps2_object_t *object, int32_t mode) {
  (void)mode;
  if (manager == NULL || object == NULL)
    return 0;
  return ps2_func_1EDA80(manager, object);
}

static int live_delete_object_08(ps2_object_t *self,
                                 const ps2_object_destruction_view_t *view,
                                 int32_t mode) {
  return ps2_func_2639D0(self, view, mode);
}

static void live_initialize_0C(ps2_object_t *self,
                               const ps2_object_master_t *master,
                               ps2_object_player_t *owner, int mode, float x,
                               float y, float z) {
  ps2_live_world_t *w =
      world_from_registry(owner != NULL ? owner->registry : NULL);
  if (w == NULL || self == NULL || master == NULL)
    return;
  if (master->type >= GENIE_UNIT_BUILDING)
    (void)ps2_func_26B360(self, &w->init_view, master, owner, mode, x, y, z);
  else if (master->type >= GENIE_UNIT_FLAG)
    (void)ps2_func_151A80(self, &w->init_view, master, owner, mode, x, y, z);
  else
    (void)ps2_func_263700(self, &w->init_view, master, owner, mode, x, y, z);
}

static int live_set_state_70(ps2_object_t *self, int32_t state) {
  if (self != NULL && self->master != NULL &&
      self->master->type == GENIE_UNIT_BUILDING &&
      self->state == 0 && (uint8_t)state == 2) {
    ps2_live_world_t *w = world_from_object(self);
    if (w == NULL)
      return live_error("missing building completion world");
    /* Native 26C7A4, within the still-partial building state adapter. */
    if (live_set_graphic(self, &w->graphic_view,
                         self->master->standing_graphic) < 0)
      return -1;
  }
  return ps2_func_268200(self, state);
}

static int live_state7_7C(ps2_object_t *self) {
  ps2_live_world_t *w = world_from_object(self);
  if (w != NULL && self != NULL && self->master != NULL &&
      self->master->type >= GENIE_UNIT_BUILDING)
    return ps2_func_26C360(self, &w->action_queue_view);
  return ps2_func_267DD0(self);
}

static int live_state3_80(ps2_object_t *self) {
  if (self != NULL && self->master != NULL && self->master->type >= 70)
    return ps2_func_2796E0(self);
  return ps2_func_267E60(self);
}

static int live_visibility_teardown_74(ps2_object_t *self) {
  return ps2_func_267EB0(self);
}

static int live_cache_footprint_78(ps2_object_t *self) {
  return ps2_func_268070(self);
}

static int live_queue_action_310(ps2_object_t *self, ps2_action_state_t *action,
                                 const ps2_action_queue_view_t *view) {
  return ps2_func_13A9D0(self, action, view);
}

static int live_set_order_31C(ps2_object_t *self, int16_t kind,
                              ps2_object_t *target, float x, float y, float z,
                              const ps2_action_queue_view_t *view) {
  return ps2_func_279910(self, kind, target, x, y, z, view);
}

static int live_default_order_B0(ps2_object_t *self, ps2_object_t *target,
                                 float x, float y, float z,
                                 const ps2_action_queue_view_t *view) {
  if (self != NULL && self->master != NULL &&
      self->master->type >= GENIE_UNIT_BUILDING)
    return ps2_func_279430(self, target, x, y, z, view);
  return ps2_func_13A0A0(self, target, x, y, z, view);
}

static int live_notify_event_168(ps2_object_t *self, int32_t sender,
                                 int32_t target, int32_t event, int32_t v0,
                                 int32_t v1, int32_t v2) {
  return ps2_func_196AD0(self, sender, target, event, v0, v1, v2);
}

static int live_get_behavior_164(const ps2_object_t *self,
                                 ps2_behavior_slot_t **slot) {
  return ps2_func_1392B0_behavior(self, slot);
}

static int live_no_behavior_164(const ps2_object_t *self,
                                ps2_behavior_slot_t **slot) {
  return ps2_func_144D00_behavior(self, slot);
}

static int live_ignore_obstruction_2C0(const ps2_object_t *self,
                                       int32_t player) {
  if (self != NULL && self->master != NULL &&
      self->master->type >= GENIE_UNIT_BUILDING)
    return ps2_func_271500(self, player);
  return ps2_func_13B6F0(self, player);
}

static int live_can_occupy_12C(const ps2_object_t *self,
                               const ps2_object_point_query_view_t *view,
                               float x, float y) {
  if (self != NULL && self->pool_type >= 0x1E)
    return ps2_func_1DD7E0(self, view, x, y);
  return ps2_func_14AEF0(self, view, x, y);
}

static int live_is_moving_270(const ps2_object_t *self) {
  if (self != NULL && self->pool_type >= 0x1E)
    return ps2_func_1E0270(self);
  return ps2_func_13B5A0(self);
}

static int live_terrain_speed_28C(const ps2_object_t *self, int32_t terrain,
                                  float *spd) {
  return ps2_func_1E2C90(self, terrain, spd);
}

static int live_stop_motion_274(ps2_object_t *self, ps2_path_pools_t *paths) {
  if (self != NULL && self->pool_type >= 0x1E)
    return ps2_func_1E02D0(self, paths);
  return ps2_func_152190(self, paths);
}

static int live_current_target_DC(ps2_object_t *self,
                                  ps2_object_t **out_target) {
  ps2_action_state_t *head;
  if (out_target == NULL)
    return -1;
  *out_target = NULL;
  if (self == NULL || self->fCC == NULL)
    return 1;
  head = ps2_func_139860(self->fCC);
  if (head != NULL && head->target != NULL)
    *out_target = head->target;
  return 1;
}

static int live_object_138(ps2_object_t *self, float *result) {
  if (self == NULL || result == NULL)
    return live_error("invalid action position query");
  const ps2_action_state_t *action =
      self->fCC != NULL ? ps2_func_139860(self->fCC) : NULL;
  *result = action != NULL ? action->x : -1.0f;
  return 1;
}

static int live_work_state_36C(ps2_object_t *self, int16_t *task, int16_t *a2,
                               int16_t *a3, uint8_t *flag, int32_t mode) {
  (void)self;
  (void)mode;
  if (task != NULL)
    *task = -1;
  if (a2 != NULL)
    *a2 = -1;
  if (a3 != NULL)
    *a3 = -1;
  if (flag != NULL)
    *flag = 0;
  return 0;
}

static int live_attack_338(ps2_object_t *self, ps2_object_t *target,
                           ps2_object_t *a2, float x, float y, float z,
                           float factor) {
  ps2_live_world_t *w = world_from_object(self);
  int r;
  (void)x;
  (void)y;
  (void)z;
  r = ps2_func_195DD0(self, target, a2, factor,
                      w != NULL ? &w->combat_damage_view : NULL);
  if (w != NULL && r >= 0 && target != NULL)
    w->audio_events |= PS2_LIVE_AUDIO_COMBAT;
  return r;
}

static int live_attack_32C(ps2_object_t *self, ps2_object_t *a1, int32_t a2,
                           int32_t a3, float x, float y, float z) {
  (void)a1;
  (void)a2;
  (void)a3;
  (void)x;
  (void)y;
  (void)z;
  if (self != NULL && self->master != NULL) {
    float reload = self->master->f100;
    memcpy(&self->fFC, &reload, sizeof reload);
  }
  return 1;
}

static int
live_prepare_owner_change_B8(ps2_object_t *self, ps2_object_player_t *owner,
                             const ps2_object_owner_change_view_t *view) {
  return ps2_func_267530(self, owner, view != NULL ? view->graphics : NULL);
}

static int live_destroy_358(ps2_object_t *self) {
  if (self != NULL && self->master != NULL &&
      self->master->type >= GENIE_UNIT_BUILDING)
    return ps2_func_26E710(self);
  return ps2_func_2742C0(self);
}

/* -------------------------------------------------------------------------
 * View bridge callbacks (object update, action update, motion, combat)
 * ------------------------------------------------------------------------- */

static int live_recover_tick_temp(ps2_live_world_t *w) {
  if (w->pending_chain != NULL) {
    if (w->pending_chain->node != NULL)
      (void)ps2_func_1FCD90(&w->path_world_view, w->pending_chain);
    else
      (void)ps2_func_1FC610(&w->path_world_view, w->pending_chain);
    w->pending_chain = NULL;
  }
  if (w->temp_path_node.vectors != NULL || w->temp_path_node.f1C != NULL)
    (void)ps2_func_1FDFC0(&w->temp_path_node);
  memset(&w->temp_path_node, 0, sizeof w->temp_path_node);
  w->detached_search = NULL;
  return 1;
}

static int live_owner_path_2F4(ps2_object_t *owner, int32_t target_id, float x,
                               float y, float z, float range, int32_t a2,
                               int32_t a3, int32_t t0, int32_t *result) {
  ps2_live_world_t *w = world_from_object(owner);
  ps2_path_chain_t *chain;
  ps2_path_node_t *node;
  float p_start[3], p_goal[3];
  (void)a2;
  (void)a3;
  (void)t0;

  if (result != NULL)
    *result = 0;
  if (w == NULL || owner == NULL)
    return -1;
  if (owner->fB4 != NULL)
    (void)ps2_func_1FCD90(&w->path_world_view, owner->fB4);
  owner->fB4 = NULL;

  chain = ps2_func_1FC4F0(&w->path_pools);
  node = ps2_func_333500(&w->path_world_view);
  if (chain == NULL || node == NULL) {
    if (chain != NULL)
      (void)ps2_func_1FC610(&w->path_world_view, chain);
    return 1;
  }
  p_start[0] = owner->x;
  p_start[1] = owner->z;
  p_start[2] = owner->y;
  p_goal[0] = x;
  p_goal[1] = z;
  p_goal[2] = y;
  (void)ps2_func_1FD540(node, p_start);
  (void)ps2_func_1FD630(node, p_goal);
  (void)ps2_func_1FCF40(&w->path_world_view, chain, node, range, target_id);
  chain->f25 = 1;
  chain->f26 = 2;
  (void)ps2_func_1FD070(chain, 0, 1);
  owner->fB4 = chain;
  w->last_order_x = x;
  w->last_order_y = y;
  w->has_last_order = 1;
  (void)live_recover_tick_temp(w);
  if (result != NULL)
    *result = 1;
  return 1;
}

static int live_owner_path_288(ps2_object_t *owner, int32_t *result) {
  ps2_live_world_t *w = world_from_object(owner);
  int r;
  if (result != NULL)
    *result = 0;
  if (w == NULL || owner == NULL)
    return -1;
  (void)live_recover_tick_temp(w);
  r = ps2_func_1E0500(owner, &w->motion_tick_view);
  (void)live_recover_tick_temp(w);
  if (r < 0) {
    if (owner->fB4 != NULL) {
      (void)ps2_func_1FCD90(&w->path_world_view, owner->fB4);
      owner->fB4 = NULL;
    }
    if (result != NULL)
      *result = 1;
    return 1;
  }
  if (result != NULL)
    *result = r;
  return 1;
}

static int live_object_264_step(ps2_object_t *self, float dist) {
  ps2_live_world_t *w = world_from_object(self);
  float nx, ny, len, h = 0.0f;
  if (w == NULL || self == NULL || self->vtable == NULL ||
      self->vtable->move == NULL)
    return 1;
  if (dist <= 0.0f)
    return 1;
  nx = self->f9C.x;
  ny = self->f9C.z;
  len = sqrtf(nx * nx + ny * ny);
  if (len <= 1e-5f)
    return 1;
  nx /= len;
  ny /= len;
  if (self->vtable->move(self, &w->derived_motion_view, self->x + nx * dist,
                         self->y + ny * dist, self->z, &h) < 0)
    return -1;
  return 1;
}

static int live_object_94(ps2_object_t *self, int32_t a1, int32_t a2,
                          float amount) {
  return ps2_func_268F50(self, a1, a2, amount);
}

static int live_object_98(ps2_object_t *self, float amount) {
  return ps2_func_268FB0(self, amount);
}

static int live_object_304(ps2_object_t *self, int32_t task) {
  ps2_live_world_t *w = world_from_object(self);
  return w != NULL ? ps2_func_13A870(self, task, &w->action_queue_view) : 0;
}

static int live_object_C8(ps2_object_t *self) {
  ps2_live_world_t *w = world_from_object(self);
  if (self != NULL && self->master != NULL && self->master->type >= 30)
    return ps2_func_1DCA30(self, w != NULL ? &w->combat_damage_view : NULL,
                           NULL);
  return ps2_func_266780(self, w != NULL ? &w->combat_damage_view : NULL, NULL);
}

static int live_action_28(ps2_action_state_t *action,
                          const ps2_action_queue_view_t *view) {
  ps2_live_world_t *w =
      action != NULL ? world_from_object(action->owner) : NULL;
  (void)view;
  if (action == NULL || w == NULL)
    return 0;
  return ps2_func_3454A0(action, NULL, &w->action_dispatch_view);
}

static int live_action_k9_begin(ps2_action_state_t *self, int32_t mode,
                                const ps2_action_dispatch_view_t *view) {
  (void)mode;
  return ps2_func_348300(self, mode, view);
}

static int live_action_k1_save(ps2_action_state_t *self, void *stream,
                               const ps2_action_dispatch_view_t *view) {
  (void)self;
  (void)stream;
  (void)view;
  return 1;
}

static int live_action_k1_begin(ps2_action_state_t *self, int32_t mode,
                                const ps2_action_dispatch_view_t *view) {
  (void)mode;
  return ps2_func_34FC50(self, mode, view != NULL ? view->queue : NULL);
}

static int live_action_k1_state(ps2_action_state_t *self, int32_t state,
                                const ps2_action_dispatch_view_t *view) {
  return ps2_func_34FD10(self, state, view != NULL ? view->queue : NULL);
}

static int live_action_k1_cleanup(ps2_action_state_t *self,
                                  const ps2_action_dispatch_view_t *view) {
  return ps2_func_34FBD0(self, view != NULL ? view->queue : NULL);
}

static int live_action_k1_master(ps2_action_state_t *self,
                                 const ps2_object_master_t *master,
                                 const void *a2, const void *a3,
                                 const ps2_action_dispatch_view_t *view) {
  (void)view;
  return ps2_func_3504D0(self, master, (const ps2_object_task_t *)a2,
                         (const ps2_object_task_t *)a3);
}

static int live_action_k9_master(ps2_action_state_t *self,
                                 const ps2_object_master_t *master,
                                 const void *a2, const void *a3,
                                 const ps2_action_dispatch_view_t *view) {
  (void)view;
  return ps2_func_34A3B0(self, master, (const ps2_object_task_t *)a2,
                         (const ps2_object_task_t *)a3);
}

static int live_action_k3_state(ps2_action_state_t *s, int32_t st,
                                const ps2_action_dispatch_view_t *v) {
  return ps2_func_34A780(s, st, v);
}

static int live_action_k4_begin(ps2_action_state_t *s, int32_t m,
                                const ps2_action_dispatch_view_t *v) {
  return ps2_func_34B7D0(s, m, v);
}

static int live_action_k4_state(ps2_action_state_t *s, int32_t st,
                                const ps2_action_dispatch_view_t *v) {
  return ps2_func_34B830(s, st, v);
}

static int live_action_k5_begin(ps2_action_state_t *s, int32_t m,
                                const ps2_action_dispatch_view_t *v) {
  return ps2_func_34BFA0(s, m, v);
}

static int live_action_k5_state(ps2_action_state_t *s, int32_t st,
                                const ps2_action_dispatch_view_t *v) {
  return ps2_func_34C180(s, st, v);
}

static int live_action_k8_begin(ps2_action_state_t *s, int32_t m,
                                const ps2_action_dispatch_view_t *v) {
  return ps2_func_34E7F0(s, m, v);
}

static int live_action_k8_state(ps2_action_state_t *s, int32_t st,
                                const ps2_action_dispatch_view_t *v) {
  return ps2_func_34EB20(s, st, v);
}

static int live_action_k8_cleanup(ps2_action_state_t *s,
                                  const ps2_action_dispatch_view_t *v) {
  return ps2_func_34E7B0(s, v);
}

static int live_action_k9_state(ps2_action_state_t *s, int32_t st,
                                const ps2_action_dispatch_view_t *v) {
  return ps2_func_3484E0(s, st, v);
}

static int live_action_k9_cleanup(ps2_action_state_t *s,
                                  const ps2_action_dispatch_view_t *v) {
  return ps2_func_348190(s, v);
}

static int live_action_kC_begin(ps2_action_state_t *s, int32_t m,
                                const ps2_action_dispatch_view_t *v) {
  return ps2_func_350650(s, m, v);
}

static int live_action_kC_state(ps2_action_state_t *s, int32_t st,
                                const ps2_action_dispatch_view_t *v) {
  return ps2_func_3506E0(s, st, v);
}

static int live_action_kD_begin(ps2_action_state_t *s, int32_t m,
                                const ps2_action_dispatch_view_t *v) {
  return ps2_func_34E230(s, m, v);
}

static int live_action_k15_begin(ps2_action_state_t *s, int32_t m,
                                 const ps2_action_dispatch_view_t *v) {
  return ps2_func_34E400(s, m, v);
}

static int live_action_k15_state(ps2_action_state_t *s, int32_t st,
                                 const ps2_action_dispatch_view_t *v) {
  return ps2_func_34E470(s, st, v);
}

static int live_action_k65_begin(ps2_action_state_t *s, int32_t m,
                                 const ps2_action_dispatch_view_t *v) {
  return ps2_func_3523F0(s, m, v);
}

static int live_action_k65_state(ps2_action_state_t *s, int32_t st,
                                 const ps2_action_dispatch_view_t *v) {
  return ps2_func_352460(s, st, v);
}

static int live_action_k65_cleanup(ps2_action_state_t *s,
                                   const ps2_action_dispatch_view_t *v) {
  return ps2_func_352360(s, v);
}

static int live_action_k66_begin(ps2_action_state_t *s, int32_t m,
                                 const ps2_action_dispatch_view_t *v) {
  return ps2_func_35DA00(s, m, v);
}

static int live_action_k66_state(ps2_action_state_t *s, int32_t st,
                                 const ps2_action_dispatch_view_t *v) {
  return ps2_func_35DB90(s, st, v);
}

static int live_action_k66_cleanup(ps2_action_state_t *s,
                                   const ps2_action_dispatch_view_t *v) {
  return ps2_func_35D8A0(s, v);
}

static int live_action_k6B_begin(ps2_action_state_t *s, int32_t mode,
                                  const ps2_action_dispatch_view_t *v) {
  return ps2_func_351270(s, mode, v != NULL ? v->queue : NULL);
}

static int live_action_k6B_state(ps2_action_state_t *s, int32_t state,
                                  const ps2_action_dispatch_view_t *v) {
  return ps2_func_351310(s, state, v != NULL ? v->queue : NULL);
}

static int live_action_k6E_begin(ps2_action_state_t *s, int32_t mode,
                                  const ps2_action_dispatch_view_t *v) {
  ps2_live_world_t *w = s != NULL ? world_from_object(s->owner) : NULL;
  (void)v;
  return ps2_func_35A400(s, mode, w != NULL ? &w->action_k6E_view : NULL);
}

static int live_action_k6E_state(ps2_action_state_t *s, int32_t state,
                                  const ps2_action_dispatch_view_t *v) {
  ps2_live_world_t *w = s != NULL ? world_from_object(s->owner) : NULL;
  (void)v;
  return ps2_func_35A580(s, state, w != NULL ? &w->action_k6E_view : NULL);
}

static int live_action_noop_begin(ps2_action_state_t *s, int32_t m,
                                  const ps2_action_dispatch_view_t *v) {
  (void)v;
  return ps2_func_13BD20(s, m, NULL);
}

static int live_action_noop_state(ps2_action_state_t *s, int32_t st,
                                  const ps2_action_dispatch_view_t *v) {
  return ps2_func_13BD80(s, st, v != NULL ? v->queue : NULL);
}

static int live_action_noop_cleanup(ps2_action_state_t *s,
                                    const ps2_action_dispatch_view_t *v) {
  (void)s;
  (void)v;
  return 1;
}

static int live_action_set_target_method(ps2_action_state_t *s,
                                         ps2_object_t *t) {
  ps2_live_world_t *w = s != NULL ? world_from_object(s->owner) : NULL;
  return ps2_func_346830(s, t, w != NULL ? &w->registry : NULL);
}

static int live_action_cleanup_method(ps2_action_state_t *s,
                                      const ps2_action_queue_view_t *q) {
  ps2_live_world_t *w = s != NULL ? world_from_object(s->owner) : NULL;
  if (w != NULL && s->kind < PS2_ACTION_DISPATCH_KIND_COUNT &&
      w->action_dispatch_view.cleanup_68[s->kind] != NULL) {
    (void)ps2_func_3450C0(s, &w->action_dispatch_view);
  }
  return ps2_func_13B820(s, q);
}

static int live_action_begin_method(ps2_action_state_t *s, int32_t mode,
                                    const ps2_action_queue_view_t *q) {
  ps2_live_world_t *w = s != NULL ? world_from_object(s->owner) : NULL;
  (void)q;
  if (w != NULL && s->kind < PS2_ACTION_DISPATCH_KIND_COUNT &&
      w->action_dispatch_view.begin_24[s->kind] != NULL)
    return ps2_func_345880(s, mode, &w->action_dispatch_view);
  return 1;
}

static int live_action_set_state_method(ps2_action_state_t *s, int32_t state,
                                        const ps2_action_queue_view_t *q) {
  ps2_live_world_t *w = s != NULL ? world_from_object(s->owner) : NULL;
  if (w != NULL && s->kind < PS2_ACTION_DISPATCH_KIND_COUNT &&
      w->action_dispatch_view.state_64[s->kind] != NULL)
    return ps2_func_346C10(s, state, &w->action_dispatch_view);
  return ps2_func_13BD80(s, state, q);
}

static int live_action_update30_method(ps2_action_state_t *s,
                                       const ps2_action_queue_view_t *q) {
  ps2_live_world_t *w = s != NULL ? world_from_object(s->owner) : NULL;
  (void)q;
  if (w == NULL)
    return 0;
  return ps2_func_346050(s, &w->action_update_view);
}

static int live_action_query34_method(ps2_action_state_t *s) {
  ps2_live_world_t *w = s != NULL ? world_from_object(s->owner) : NULL;
  if (w != NULL && s->kind < PS2_ACTION_DISPATCH_KIND_COUNT &&
      w->action_dispatch_view.save_1C[s->kind] != NULL)
    return ps2_func_345C60(s, &w->action_dispatch_view);
  return 0;
}

static int live_action_retarget_method(ps2_action_state_t *s, ps2_object_t *t,
                                       float x, float y, float z) {
  ps2_live_world_t *w = s != NULL ? world_from_object(s->owner) : NULL;
  if (w == NULL)
    return 1;
  return ps2_func_346440(s, t, x, y, z, &w->action_dispatch_view);
}

static int live_action_attack_3499D0(ps2_action_state_t *self, int32_t *word,
                                     const ps2_action_attack_view_t *view,
                                     int32_t *result) {
  int r = ps2_func_3499D0(self, word, view);
  if (r < 0)
    return -1;
  if (result != NULL)
    *result = r;
  return 1;
}

/* The attack bodies dereference the returned fields immediately, so one
 * reused scratch view over the master's own fields is enough. */
static const ps2_technology_combat_attributes_t *
live_attack_combat_master(const ps2_object_master_t *m) {
  static ps2_technology_combat_attributes_t fields;
  ps2_object_master_t *mm = (ps2_object_master_t *)m;
  if (mm == NULL)
    return NULL;
  memset(&fields, 0, sizeof(fields));
  fields.fF6 = &mm->fF6;
  fields.fF8 = &mm->fF8;
  fields.fFC = &mm->fFC;
  fields.f100 = &mm->f100;
  fields.f104 = &mm->f104;
  fields.f106 = &mm->f106;
  fields.f118 = &mm->f118;
  return &fields;
}

static int live_attack_relation_100(ps2_object_t *t, ps2_object_player_t *p,
                                    int32_t *out) {
  int r = ps2_func_197F40(t, p);
  if (r < 0)
    return -1;
  if (out != NULL)
    *out = r;
  return 1;
}

static int live_attack_query_A0(ps2_object_t *s, int32_t *out) {
  int r = ps2_func_1962A0(s);
  if (r < 0)
    return -1;
  if (out != NULL)
    *out = r;
  return 1;
}

static int live_attack_query_124(ps2_object_t *s, float *out) {
  return ps2_func_197CB0(s, out);
}

static int live_attack_330(ps2_object_t *s, ps2_object_t *t, ps2_object_t *src,
                           int32_t *out) {
  ps2_live_world_t *w = world_from_object(s);
  int r = ps2_func_195660(s, t, src, w != NULL ? &w->combat_damage_view : NULL);
  if (r < 0)
    return -1;
  if (out != NULL)
    *out = r;
  return 1;
}

static int live_attack_334(ps2_object_t *s, ps2_object_t *src, float x, float y,
                           float z, int32_t *out) {
  (void)s;
  (void)src;
  (void)x;
  (void)y;
  (void)z;
  if (out != NULL)
    *out = 1;
  return 1;
}

static int live_gather_150(ps2_object_t *s, int32_t mid, int32_t *out) {
  (void)s;
  (void)mid;
  if (out != NULL)
    *out = 0;
  return 1;
}

static int live_gather_walk(ps2_action_state_t *action, const ps2_graphic_t **out) {
  return ps2_action_gather_graphic(action, 1, out);
}

static int live_gather_stand(ps2_action_state_t *action, const ps2_graphic_t **out) {
  return ps2_action_gather_graphic(action, 0, out);
}

static int live_gather_2E4(ps2_object_t *s, ps2_object_t *t, float a, float b,
                           int32_t *out) {
  ps2_live_world_t *w = world_from_object(s);
  int r;
  if (w == NULL)
    return -1;
  r = ps2_func_1DCC50(s, t, a, b, w->world_time_ms, w->math.atan_table,
                      &w->sprite_creation_view);
  if (r < 0)
    return -1;
  if (out != NULL)
    *out = r;
  return 1;
}

static int live_sprites_30(ps2_sprite_list_t *l, const ps2_graphic_t *g,
                           int32_t *out) {
  ps2_sprite_node_t *n;
  (void)g;
  if (out != NULL)
    *out = 0;
  if (l == NULL)
    return 1;
  for (n = l->head; n != NULL; n = n->next) {
    if (n->sprite != NULL && n->sprite->graphic == g && n->animated != 0) {
      const ps2_animated_sprite_t *a = (const ps2_animated_sprite_t *)n->sprite;
      if (a->f19 != 0 && out != NULL)
        *out = 1;
    }
  }
  return 1;
}

static int live_sprites_20(ps2_sprite_list_t *l, const ps2_graphic_t *g,
                           int32_t *out) {
  ps2_sprite_node_t *n;
  (void)g;
  if (out != NULL)
    *out = 0;
  if (l == NULL)
    return 1;
  for (n = l->head; n != NULL; n = n->next) {
    if (n->sprite != NULL && n->sprite->graphic == g && n->animated != 0) {
      const ps2_animated_sprite_t *a = (const ps2_animated_sprite_t *)n->sprite;
      if (a->f1B != 0 && out != NULL)
        *out = 1;
    }
  }
  return 1;
}

static int live_sprites_2C(ps2_sprite_list_t *l, const ps2_graphic_t *g,
                           int32_t frame, int32_t *out) {
  ps2_live_world_t *w = l != NULL ? world_from_object(l->owner) : NULL;
  int r = ps2_func_182E00(l, w != NULL ? &w->sprite_nodes : NULL, g, frame);
  if (r < 0)
    return -1;
  if (out != NULL)
    *out = r;
  return 1;
}

static int live_missile_collect_hits(const ps2_action_missile_view_t *view,
                                     ps2_object_t *self, float x, float y,
                                     float z, ps2_missile_hit_list_t **out) {
  ps2_live_world_t *w = world_from_object(self);
  ps2_object_t *hits[25];
  struct {
    ps2_missile_hit_list_t list;
    ps2_missile_hit_node_t nodes[];
  } *result;
  size_t count = 0;
  float height;
  (void)view;
  if (w == NULL || self->master == NULL || out == NULL)
    return live_error("missing projectile collision world/output");
  *out = NULL;
  if (self->master->size_x <= 0.0f || self->master->size_y <= 0.0f)
    return 1;
  const float start[3] = {x, z, y}, end[3] = {self->x, self->z, self->y};
  if (ps2_func_1DB890(self, &w->segment_query_view, start, end, NULL, 0,
                      1.0f, 0) < 0 ||
      ps2_func_3675D0(self, &height) < 0)
    return -1;
  if (w->point_workspace.count < 0 ||
      (size_t)w->point_workspace.count > sizeof(hits) / sizeof(*hits))
    return live_error("invalid projectile intersection count");
  for (int i = 0; i < w->point_workspace.count; ++i) {
    const ps2_obstruction_record_t *record = w->point_workspace.records[i];
    ps2_object_t *hit = record != NULL ? record->object : NULL;
    if (hit != NULL) {
      float other_height, dz = hit->z - self->z;
      if (ps2_func_3675D0(hit, &other_height) < 0)
        return -1;
      if (-other_height <= dz && dz <= height)
        hits[count++] = hit;
    }
  }
  if (count == 0)
    return 1;
  result = malloc(sizeof(*result) + count * sizeof(*result->nodes));
  if (result == NULL)
    return live_error("cannot allocate projectile intersections");
  result->list.head = &result->nodes[count - 1];
  for (size_t i = 0; i < count; ++i) {
    result->nodes[i].object = hits[i];
    result->nodes[i].next = i == 0 ? NULL : &result->nodes[i - 1];
  }
  *out = &result->list;
  return 1;
}

static int live_missile_release_hits(const ps2_action_missile_view_t *view,
                                     ps2_missile_hit_list_t *list,
                                     int32_t mode) {
  (void)view;
  (void)mode;
  free(list);
  return 1;
}

static int live_player_vt60(ps2_object_player_t *self, int32_t obj_id,
                            int32_t res_id, int32_t amount) {
  /* 2E2850 updates the original AI task counter, not the resource balance.
   * The live AI reads the balance already credited through vt+7C. */
  (void)self;
  (void)obj_id;
  (void)res_id;
  (void)amount;
  return 1;
}

static int live_object_vt158(ps2_object_t *self, int32_t *out) {
  (void)self;
  if (out != NULL)
    *out = 1;
  return 1;
}

static int live_func_34B350(ps2_action_state_t *s, float *x, float *y,
                            int32_t *out) {
  (void)s;
  (void)x;
  (void)y;
  if (out != NULL)
    *out = 0;
  return 1;
}

static int live_gate_271640(ps2_object_t *s) {
  (void)s;
  return 1;
}

static int live_eject_26F590(ps2_object_t *self, ps2_object_t *unit, float x,
                             float y) {
  (void)self;
  (void)unit;
  (void)x;
  (void)y;
  return 1;
}

static int live_building_work_state(ps2_object_t *self, int16_t *kind,
                                    int16_t *a2, int16_t *a3, int32_t a4,
                                    int32_t a5) {
  (void)a4;
  (void)a5;
  return live_work_state_36C(self, kind, a2, a3, NULL, 0);
}

static int live_player_vt168(ps2_object_player_t *p, int32_t a1, int32_t a2,
                             int32_t a3, int32_t a4) {
  (void)p;
  (void)a1;
  (void)a2;
  (void)a3;
  (void)a4;
  return 1;
}

static int live_player_vt3C(ps2_object_player_t *self, int32_t number,
                            int32_t object_id, int32_t event, int32_t target_id,
                            int32_t target_number, int32_t a6, float x, float y,
                            float z, float scale, int32_t stack0) {
  (void)self;
  (void)number;
  (void)object_id;
  (void)event;
  (void)target_id;
  (void)target_number;
  (void)a6;
  (void)x;
  (void)y;
  (void)z;
  (void)scale;
  (void)stack0;
  return 1;
}

static int live_object_vtE4(ps2_object_t *s, ps2_object_t *b, int32_t mode) {
  (void)s;
  (void)b;
  (void)mode;
  return 1;
}

static int live_object_vt300(ps2_object_t *s, ps2_object_t *t, int32_t a2,
                             int32_t a3, float x, float y, float z) {
  ps2_live_world_t *w = world_from_object(s);
  (void)a2;
  if (w == NULL)
    return -1;
  return ps2_func_13A280(s, t, a3, x, y, z, &w->action_queue_view);
}

static int live_object_vtA8(ps2_object_t *s, ps2_object_t *t, float x, float y,
                            float z) {
  ps2_live_world_t *w = world_from_object(s);
  if (w == NULL)
    return -1;
  if (s == t)
    return 0;
  if (live_object_vt300(s, t, 0, -1, x, y, z) < 0)
    return -1;
  ++s->fC5;
  return 0;
}

static int live_object_vt58_player(ps2_object_t *s,
                                   ps2_object_player_t *player) {
  ps2_live_world_t *w = world_from_object(s);
  return ps2_func_267530(s, player, w != NULL ? &w->graphic_view : NULL);
}

static int live_target_vt17C(ps2_object_t *s, int32_t a1, int32_t a2, float x,
                             float y, float z, float f15) {
  (void)s;
  (void)a1;
  (void)a2;
  (void)x;
  (void)y;
  (void)z;
  (void)f15;
  return 1;
}

static int live_game_notify(void *game, int32_t msg, int32_t player,
                            int32_t val) {
  (void)game;
  (void)msg;
  (void)player;
  (void)val;
  return 1;
}

static int live_flare_31A160(void *panel, int16_t id, int32_t a2, int32_t a3,
                             int32_t t0) {
  (void)panel;
  (void)id;
  (void)a2;
  (void)a3;
  (void)t0;
  return 1;
}

/* Kind 0x6B capture: vt+B8 of the type70 herdable is 1950D0. */
static int live_k6B_vtB8(ps2_object_t *s) {
  ps2_live_world_t *w = world_from_object(s);
  if (w == NULL)
    return -1;
  return ps2_func_1950D0(s, s->owner, &w->owner_change_view);
}

/* The headless world has no HUD panels; NULL skips the flare and ping. */
static void *live_game_panel(void *game) {
  (void)game;
  return NULL;
}

static int live_play_sound_25D060(int32_t sound) {
  ps2_live_world_t *w = g_audio_world;
  int32_t cue;
  int result;
  if (w == NULL || sound < 0 || w->sound_master <= 0 || !ps2_audio_is_open())
    return 1;
  cue = ps2_audio_cue_from_id((uint32_t)sound);
  if (cue < 0) {
    if (sound <= UINT16_MAX)
      live_audio_missing((uint16_t)sound);
    return 1;
  }
  result = ps2_audio_play_civ((uint32_t)cue, live_civilization_id(w, w->active_player),
                              64, 127, w->sound_master);
  if (result == 0 && sound <= UINT16_MAX)
    live_audio_missing((uint16_t)sound);
  return result < 0 ? -1 : 1;
}

static int live_notify_3074B0(void *panel, ps2_object_t *object, int32_t mode) {
  (void)panel;
  (void)object;
  (void)mode;
  return 1;
}

static int live_message_252D40(void *game, int32_t a1, int32_t a2,
                               int32_t player_number) {
  (void)game;
  (void)a1;
  (void)a2;
  (void)player_number;
  return 1;
}

static int live_selector_332DA0(ps2_object_registry_t *world) {
  (void)world;
  return 0;
}

static int live_building_vt20C(ps2_object_t *self) {
  (void)self;
  return 0;
}

static int live_make_find_1EC080(ps2_object_list_t *list, int32_t id_a,
                                 int32_t a2, int32_t a3, int32_t a4, int32_t a5,
                                 float x, float y, ps2_object_t **out) {
  (void)a5;
  return ps2_func_1EC080(list, id_a, a2, (uint8_t)a3, a4, NULL, x, y, out);
}

static int live_building_exit_271B40(ps2_object_t *owner,
                                     const ps2_object_master_t *master,
                                     float *x, float *y) {
  ps2_live_world_t *w = world_from_object(owner);
  float sx, sy, px, py;
  int mw, mh, i;
  static const float dirs[8][2] = {{1.0f, 1.0f},  {1.0f, 0.0f},  {0.0f, 1.0f},
                                   {-1.0f, 1.0f}, {1.0f, -1.0f}, {-1.0f, 0.0f},
                                   {0.0f, -1.0f}, {-1.0f, -1.0f}};
  if (w == NULL || owner == NULL || owner->master == NULL || master == NULL ||
      x == NULL || y == NULL)
    return -1;
  mw = w->map_copy.width;
  mh = w->map_copy.height;
  sx = owner->master->size_x + master->size_x + 0.6f;
  sy = owner->master->size_y + master->size_y + 0.6f;
  if (owner->f15B != 0 && owner->f168 != owner->id) {
    float dx = owner->f15C - owner->x;
    float dy = owner->f160 - owner->y;
    float len = sqrtf(dx * dx + dy * dy);
    if (len > 0.25f) {
      px = owner->x + (dx / len) * sx;
      py = owner->y + (dy / len) * sy;
      if (px >= 1.0f && py >= 1.0f && px < (float)(mw - 1) &&
          py < (float)(mh - 1)) {
        *x = px;
        *y = py;
        return 1;
      }
    }
  }
  for (i = 0; i < 8; ++i) {
    px = owner->x + dirs[i][0] * sx;
    py = owner->y + dirs[i][1] * sy;
    if (px >= 1.0f && py >= 1.0f && px < (float)(mw - 1) &&
        py < (float)(mh - 1)) {
      *x = px;
      *y = py;
      return 1;
    }
  }
  *x = owner->x + 1.0f;
  *y = owner->y + 1.0f;
  return 1;
}

static ps2_object_t *live_master_create(const ps2_object_master_t *self,
                                        ps2_object_player_t *owner, float x,
                                        float y, float z) {
  ps2_live_world_t *w;
  (void)z;
  if (self == NULL || owner == NULL || owner->registry == NULL)
    return NULL;
  w = world_from_registry(owner->registry);
  if (w == NULL)
    return NULL;
  return ps2_live_world_spawn_unit(w, owner->number, self->id, x, y, 0.0f, 2);
}

static ps2_object_t *spawn_unit_internal(
    ps2_live_world_t *w, int p, int16_t master_id, float ux, float uy,
    float uz, float angle, uint8_t state, int32_t scn_id);

static const size_t live_index_capacities[PS2_LIVE_INDEX_CATEGORIES] = {
  PS2_LIVE_INDEX_CAPACITY, PS2_LIVE_INDEX_CAPACITY, PS2_LIVE_INDEX_CAPACITY,
  PS2_LIVE_INDEX_CAPACITY, PS2_LIVE_INDEX_CAPACITY, PS2_LIVE_INDEX_CAPACITY,
  PS2_LIVE_INDEX_CAPACITY
};

static int live_index_add(ps2_live_world_t *w, size_t p, const ps2_object_t *obj) {
  uint8_t category = obj->master->f91;
  if (category < PS2_LIVE_INDEX_CATEGORIES &&
      w->player_index_records[p][category] == NULL) {
    w->player_index_records[p][category] =
        calloc(PS2_LIVE_INDEX_CAPACITY, sizeof(ps2_object_index_record_t));
    if (w->player_index_records[p][category] == NULL)
      return live_error("OOM allocating explored object index");
  }
  return ps2_func_328230(&w->player_index[p], &w->registry, obj->id, category);
}

/* Tail of player vt create-object 2DE710: a new object with master+3 set is
 * indexed by every player who has already explored its tile. */
static int live_index_created(ps2_live_world_t *w, const ps2_object_t *obj) {
  int32_t x, y;
  if (obj->master->f03 == 0 || w->registry.mode != 0)
    return 1;
  x = ps2_func_123350(obj->x);
  y = ps2_func_123350(obj->y);
  for (size_t p = 0; p < w->registry.player_count; ++p) {
    int seen;
    if (w->players[p].visibility == NULL)
      continue;
    seen = ps2_func_1378C0(w->players[p].visibility, x, y);
    if (seen < 0)
      return -1;
    if (seen == 0)
      continue;
    if (live_index_add(w, p, obj) < 0)
      return -1;
  }
  return 1;
}

/* Player update 2042D0 -> 328100 indexes master+3 objects on the tiles the
 * player explored since the last update; world update 331110 then clears the
 * player's exploration batch with 208380. */
static int live_index_explored(ps2_live_world_t *w) {
  for (size_t p = 0; p < w->registry.player_count; ++p) {
    ps2_object_player_t *pl = &w->players[p];
    const ps2_explored_tile_t *tiles;
    int32_t count;
    if (pl->explored_tiles.tiles == NULL)
      continue;
    if (ps2_func_208480(&pl->explored_tiles, &tiles, &count) < 0)
      return -1;
    for (int32_t i = 0; i < count && w->map_objects != NULL; ++i) {
      int32_t x = tiles[i].x, y = tiles[i].y, index;
      if (x < 0 || y < 0 || x >= w->map_copy.width || y >= w->map_copy.height)
        return live_error("explored tile outside map");
      index = y * w->map_copy.width + x;
      for (unsigned k = 0; k < w->map_copy.tiles[index].f0D; ++k) {
        const ps2_object_t *obj = w->map_objects->items[index][k];
        if (obj != NULL && obj->master != NULL && obj->master->f03 != 0 &&
            live_index_add(w, p, obj) < 0)
          return -1;
      }
    }
    if (ps2_func_208380(&pl->explored_tiles) < 0)
      return -1;
  }
  return 1;
}

static int live_spawn_projectile(ps2_object_t *shooter,
                                 const ps2_object_master_t *master, float x,
                                 float y, float z, ps2_object_t **projectile) {
  ps2_live_world_t *w;
  if (shooter == NULL || shooter->owner == NULL || master == NULL ||
      projectile == NULL ||
      (w = world_from_registry(shooter->owner->registry)) == NULL)
    return live_error("invalid projectile spawn");
  *projectile =
      spawn_unit_internal(w, shooter->owner->number, master->id, x, y, z, 0.0f,
                          2, -1);
  return *projectile != NULL ? 1 : live_error("could not spawn projectile");
}

static int32_t live_func_1AAB30(void) { return (int32_t)ps2_func_1AAB30(); }

/* -------------------------------------------------------------------------
 * Vtable + View initialization
 * ------------------------------------------------------------------------- */

static int live_func_2E03F0(ps2_object_player_t *player, int32_t id, int32_t a2,
                            float f12) {
  const ps2_object_master_t *m;
  int i;
  (void)a2;
  if (player == NULL || player->master == NULL || id < 0 ||
      (size_t)id >= player->master_count)
    return 0;
  m = player->master[id];
  if (m == NULL || player->resources == NULL)
    return 0;
  for (i = 0; i < 3; ++i) {
    if (m->costs[i].mode != 0 && m->costs[i].id >= 0 &&
        (size_t)m->costs[i].id < player->resource_count) {
      if (player->resources[m->costs[i].id] < (float)m->costs[i].amount * f12)
        return 0;
    }
  }
  return 1;
}

static void init_vtables_and_views(ps2_live_world_t *w) {
  int k;
  w->axis[0] = 0.0f;
  w->axis[1] = 1.0f;
  w->axis[2] = 0.0f;
  w->grid_enabled = 0;
  w->polygon_enabled = 0;
  w->tile_enabled = 1;

  w->player_vtable.add = ps2_func_2077B0;
  w->player_vtable.remove = ps2_func_207890;
  w->player_vtable.add_resource = ps2_func_204160;
  w->player_vtable.notify_tile = ps2_func_2E6EA0;
  w->player_vtable.is_ally = ps2_func_202B90;
  w->player_vtable.is_enemy = ps2_func_202B20;
  w->player_vtable.notify_event = ps2_func_147FC0;
  w->player_vtable.notify_location = ps2_func_2E1870;

  w->sound_view.disabled = 0;
  w->sound_view.set_levels = live_sound_set_levels;
  w->sound_view.play = live_sound_play;
  w->sound_view.context = w;
  w->sound_master = 40; /* Options volume position, see dc_options_t. */
  w->registry_ptr = &w->registry;
  w->group_sentinel.next = &w->group_sentinel;
  w->group_sentinel.prev = &w->group_sentinel;
  w->group_view.registry = &w->registry;
  w->group_view.sentinel = &w->group_sentinel;
  w->group_view.workspace = &w->group_workspace;
  w->group_view.leave_group = live_leave_group;

  w->registry_vtable.add = ps2_func_332F60;
  w->registry_vtable.remove = ps2_func_333000;
  w->registry.vtable = &w->registry_vtable;
  w->registry.map = &w->map_copy;
  w->registry.los_tables = w->session->los_tables;
  w->registry.visibility_tiles = w->visibility_tiles;
  w->registry.current_player = 1;
  w->registry.players = w->player_ptrs;
  w->registry.initialization = &w->init_view;
  w->registry.map_objects = w->map_objects;
  w->registry.region_table = &w->region_table;
  w->registry.groups = &w->group_view;

  w->unit_vtable.set_state = live_set_state_70;
  w->unit_vtable.state7 = live_state7_7C;
  w->unit_vtable.state3 = live_state3_80;
  w->unit_vtable.set_angle = live_set_angle_C4;
  w->unit_vtable.destroy = live_destroy_14;
  w->unit_vtable.recycle = live_recycle_398;
  w->unit_vtable.initialize = live_initialize_0C;
  w->unit_vtable.set_elevation = ps2_func_367F60;
  w->unit_vtable.reveal = live_reveal;
  w->unit_vtable.remove_vision = live_remove_vision;
  w->unit_vtable.speed = live_speed_114;
  w->unit_vtable.refresh_heading = live_refresh_heading_2E8;
  w->unit_vtable.set_graphic = live_set_graphic;
  w->unit_vtable.move = live_move_dispatch;
  w->unit_vtable.create_sprites = live_create_sprites;
  w->unit_vtable.clear_vectors = ps2_func_26A420;
  w->unit_vtable.create_actions = live_create_actions;
  w->unit_vtable.create_behavior = ps2_func_276D50;
  w->unit_vtable.detach = ps2_func_276080;
  w->unit_vtable.remove_attachment = ps2_func_2689C0;
  w->unit_vtable.visibility_teardown = live_visibility_teardown_74;
  w->unit_vtable.cache_footprint = live_cache_footprint_78;
  w->unit_vtable.initialize_ghost = ps2_func_1A9F40;
  w->unit_vtable.refresh_ghosts = ps2_func_1AA8A0;
  w->unit_vtable.leave_group = live_leave_group;
  w->unit_vtable.delete_object = live_delete_object_08;
  w->unit_vtable.add_reference = ps2_func_269030;
  w->unit_vtable.remove_reference = ps2_func_196500;
  w->unit_vtable.set_resource = ps2_func_268F40;
  w->unit_vtable.remove_storage = ps2_func_26C1F0;
  w->unit_vtable.ignore_obstruction = live_ignore_obstruction_2C0;
  w->unit_vtable.can_occupy = live_can_occupy_12C;
  w->unit_vtable.get_behavior = live_get_behavior_164;
  w->unit_vtable.queue_action = live_queue_action_310;
  w->unit_vtable.stop_motion = live_stop_motion_274;
  w->unit_vtable.set_motion_258 = ps2_func_1DFEF0;
  w->unit_vtable.set_motion_260 = ps2_func_1DFF80;
  w->unit_vtable.set_motion_flag = ps2_func_1DEB30;
  w->unit_vtable.change_master = ps2_func_139DE0;
  w->unit_vtable.set_order = live_set_order_31C;
  w->unit_vtable.default_order = live_default_order_B0;
  w->unit_vtable.notify_event = live_notify_event_168;
  w->unit_vtable.get_position = ps2_func_13B360;
  w->unit_vtable.is_moving = live_is_moving_270;
  w->unit_vtable.is_path_ignored = ps2_func_1DEAD0;
  w->unit_vtable.get_action_state = ps2_func_13AF70;
  w->unit_vtable.terrain_speed = live_terrain_speed_28C;
  w->unit_vtable.set_motion_orientation = ps2_func_1DFC50;
  w->unit_vtable.rotate_motion = ps2_func_1E00E0;
  w->unit_vtable.desired_direction = ps2_func_1E2CE0;
  w->unit_vtable.motion_step_status = ps2_func_1E2F00;
  w->unit_vtable.motion_step_point = ps2_func_1E3490;
  w->unit_vtable.motion_priority = ps2_func_13B3B0;
  w->unit_vtable.set_motion_wait = ps2_func_1E04C0;
  w->unit_vtable.motion_object_id = ps2_func_1E04E0;
  w->unit_vtable.motion_member_id = ps2_func_13B700;
  w->unit_vtable.motion_speed_candidate = ps2_func_1E0340;
  w->unit_vtable.set_secondary_walking_graphic = ps2_func_1E3650;
  w->unit_vtable.set_walking_graphic = ps2_func_1E3690;
  w->unit_vtable.update_damage = ps2_func_266430;
  w->unit_vtable.prepare_owner_change = live_prepare_owner_change_B8;
  w->unit_vtable.destroy_358 = live_destroy_358;
  w->unit_vtable.turn_motion = ps2_func_1E2E10;
  w->unit_vtable.constrain_motion = live_constrain_motion;
  w->unit_vtable.current_target = live_current_target_DC;
  w->unit_vtable.work_state = live_work_state_36C;
  w->unit_vtable.attack_338 = live_attack_338;
  w->unit_vtable.attack_32C = live_attack_32C;

  w->building_vtable = w->unit_vtable;
  w->building_vtable.motion_member_id = ps2_func_2719E0;
  w->building_vtable.get_behavior = live_no_behavior_164;

  w->action_methods.set_target = live_action_set_target_method;
  w->action_methods.set_secondary = ps2_func_13C010;
  w->action_methods.cleanup = live_action_cleanup_method;
  w->action_methods.begin = live_action_begin_method;
  w->action_methods.create_children = ps2_func_13BAD0;
  w->action_methods.query_38 = ps2_func_3473D0;
  w->action_methods.set_state = live_action_set_state_method;
  w->action_methods.update_30 = live_action_update30_method;
  w->action_methods.update_2C = ps2_func_13BE10;
  w->action_methods.query_34 = live_action_query34_method;
  w->action_methods.kind_of = ps2_func_13BD10;
  w->action_methods.retarget = live_action_retarget_method;
  w->action_methods.target_object = ps2_func_13C470;

  w->task_methods.select = ps2_func_305F30;
  w->task_methods.filter = ps2_func_2CC660;

  w->graphic_sound_view.sounds = w->sound_slots;
  w->graphic_sound_view.sound_count =
      sizeof(w->sound_slots) / sizeof(w->sound_slots[0]);
  w->graphic_sound_view.playback = &w->sound_view;
  w->object_audio_view.game_world = &w->registry;
  w->object_audio_view.viewport_height = 1;
  w->object_audio_view.map_f8ECE = 1;
  w->graphic_sound_view.object_audio = &w->object_audio_view;
  w->sprite_creation_view.statics = &w->static_sprites;
  w->sprite_creation_view.animated = &w->animated_sprites;
  w->sprite_creation_view.nodes = &w->sprite_nodes;
  w->sprite_creation_view.sounds = &w->graphic_sound_view;

  w->graphic_view.sprites = &w->sprite_creation_view;
  w->graphic_view.graphics = ps2_graphic_table_references(w->session->graphics);
  w->graphic_view.graphic_count = GENIE_MAX_GRAPHICS;

  w->damage_view.graphics = &w->graphic_view;
  w->damage_view.scale_x = 96;
  w->damage_view.scale_y = 48;

  w->base_motion_view.map_objects = w->map_objects;
  w->base_motion_view.obstructions = w->obs_view;
  w->base_motion_view.limit_x = (float)w->map_copy.width;
  w->base_motion_view.limit_y = (float)w->map_copy.height;
  w->base_motion_view.scale_x = w->damage_view.scale_x;
  w->base_motion_view.scale_y = w->damage_view.scale_y;

  w->derived_motion_view.base = &w->base_motion_view;
  w->derived_motion_view.graphics = w->graphic_view.graphics;
  w->derived_motion_view.graphic_count = GENIE_MAX_GRAPHICS;
  if (w->session->terrain_tables != NULL) {
    w->derived_motion_view.terrain_effects =
        w->session->terrain_tables->effects;
    w->derived_motion_view.terrain_effect_count = GENIE_TERRAIN_TABLE_COUNT;
  }
  w->derived_motion_view.regions = &w->region_table;

  w->region_view.cache = &w->region_cache;
  if (w->session->terrain_tables != NULL) {
    w->region_view.costs = w->session->terrain_tables->costs;
    w->region_view.cost_bank_count = GENIE_TERRAIN_TABLE_COUNT;
    w->region_view.cost_count = GENIE_TERRAIN_COST_COUNT;
  }

  w->point_query_view.obstructions = w->obs_view;
  w->point_query_view.terrain_tables = w->session->terrain_tables;
  w->point_query_view.workspace = &w->point_workspace;

  w->segment_query_view.point = &w->point_query_view;
  w->segment_query_view.game_map = &w->map_copy;

  w->ignore_workspace.ids = w->ignored_id_backing;
  w->ignore_workspace.id_slots =
      sizeof(w->ignored_id_backing) / sizeof(w->ignored_id_backing[0]);

  w->master_change_view.damage = &w->damage_view;
  w->master_change_view.graphics = &w->graphic_view;
  w->master_change_view.sprites = &w->sprite_creation_view;
  w->master_change_view.obstructions = w->obs_view;

  w->destruction_view.game_world = &w->registry_ptr;
  w->destruction_view.obstructions = w->obs_view;
  w->destruction_view.sprites = &w->sprite_creation_view;

  w->init_view.graphics = &w->graphic_view;
  w->init_view.motion = &w->derived_motion_view;
  w->init_view.sounds = &w->graphic_sound_view;
  w->init_view.paths = &w->path_world_view;
  w->init_view.actions = &w->action_lists;
  w->init_view.behaviors = &w->behavior_pool;
  w->init_view.behavior_points = &w->behavior_points;

  w->world_path_sentinel.f08 = -1;
  w->world_path_sentinel.next = &w->world_path_sentinel;
  w->world_path_sentinel.prev = &w->world_path_sentinel;
  w->path_world_view.pools = &w->path_pools;
  w->path_world_view.root = &w->world_path_sentinel;
  w->path_world_view.step = 0.033f;

  w->tile_search_view.width = w->map_copy.width;
  w->tile_search_view.height = w->map_copy.height;
  w->tile_search_view.world = &w->registry;
  w->tile_search_view.map_objects = w->map_objects;
  w->tile_search_view.terrain = &w->region_view;
  w->tile_search_view.obstructions = &w->obs_grid;
  w->tile_search_view.directions = w->tile_directions;
  w->tile_search_view.direction_slots = PS2_LIVE_TILE_PLANE;
  w->tile_search_view.scores = w->tile_scores;
  w->tile_search_view.score_slots = PS2_LIVE_TILE_PLANE;
  w->tile_search_view.heap.records = w->tile_heap_records;
  w->tile_search_view.heap.record_slots = PS2_LIVE_HEAP_RECORDS;
  w->tile_search_view.collected_ids = w->collected_ids;
  w->tile_search_view.collected_slots = 132;
  w->tile_search_view.diagonal_costs = w->math.diagonal_costs;
  w->tile_search_view.diagonal_slots = PS2_DIAGONAL_COSTS_LEN;
  w->tile_search_view.budget = 2000;

  w->motion_tick_view.owner_world = &w->path_world_view;
  w->motion_tick_view.game_world = &w->path_world_view;
  w->motion_tick_view.game_registry = &w->registry;
  w->motion_tick_view.tile = &w->tile_search_view;
  w->motion_tick_view.segment = &w->segment_query_view;
  w->motion_tick_view.point = &w->point_query_view;
  w->motion_tick_view.terrain = &w->region_view;
  w->motion_tick_view.motion = &w->derived_motion_view;
  w->motion_tick_view.sprites = &w->sprite_creation_view;
  w->motion_tick_view.ignored = &w->ignore_workspace;
  w->motion_tick_view.allowed = w->allowed_ids;
  w->motion_tick_view.allowed_slots =
      sizeof(w->allowed_ids) / sizeof(w->allowed_ids[0]);
  w->motion_tick_view.grid_enabled = &w->grid_enabled;
  w->motion_tick_view.polygon_enabled = &w->polygon_enabled;
  w->motion_tick_view.tile_enabled = &w->tile_enabled;
  w->motion_tick_view.axis = w->axis;
  w->motion_tick_view.half_sine = w->math.half_sine;
  w->motion_tick_view.fallback_point = w->fallback_point;
  w->motion_tick_view.scratch = w->motion_scratch;
  w->motion_tick_view.temporary = &w->temp_path_node;
  w->motion_tick_view.detached = &w->detached_search;
  w->motion_tick_view.pending_chain = &w->pending_chain;

  w->combat_damage_view.terrain_tables = w->session->terrain_tables;
  w->combat_damage_view.los_tables = w->session->los_tables;
  w->combat_damage_view.sound = &w->sound_view;
  w->combat_damage_view.queue = &w->action_queue_view;
  w->combat_damage_view.damage_view = &w->damage_view;
  w->combat_damage_view.sprites = &w->sprite_creation_view;
  w->combat_damage_view.math = &w->math;
  w->combat_damage_view.spawn_projectile = live_spawn_projectile;
  w->combat_damage_view.world_time_ms = &w->world_time_ms;

  /* Action subviews */
  w->action_queue_view.actions = &w->action_pool;
  w->action_queue_view.nodes = &w->action_node_pool;
  w->action_queue_view.lists = &w->action_lists;
  w->action_queue_view.graphics = &w->graphic_view;
  w->action_queue_view.update_list_18 = ps2_func_139370;
  w->action_queue_view.paths = &w->path_pools;
  w->action_queue_view.behavior_vt5C = live_behavior_vt5C;
  w->terrain_map_view.map = &w->map_copy;
  w->terrain_map_view.definitions = w->terrain_defs;
  w->terrain_map_view.definition_count = GENIE_MAX_TERRAINS;
  w->action_queue_view.terrain = &w->terrain_map_view;
  w->action_queue_view.create_rge_task_action = ps2_func_138F90;
  w->action_queue_view.create_tribe_task_action = ps2_func_27FF20;
  w->action_queue_view.master_change = &w->master_change_view;
  w->action_queue_view.factory = &w->action_factory_view;

  w->action_factory_view.func_34B350 = live_func_34B350;
  w->action_factory_view.k6A = &w->action_k6A_view;

  w->action_k3_view.queue = &w->action_queue_view;
  w->action_k3_view.world_step = &w->path_world_view.step;

  w->action_attack_view.queue = &w->action_queue_view;
  w->action_attack_view.step = w->path_world_view.step;
  w->action_attack_view.combat_master = live_attack_combat_master;
  w->action_attack_view.relation_100 = live_attack_relation_100;
  w->action_attack_view.query_A0 = live_attack_query_A0;
  w->action_attack_view.query_124 = live_attack_query_124;
  w->action_attack_view.attack_330 = live_attack_330;
  w->action_attack_view.attack_334 = live_attack_334;
  w->action_attack_view.sprites_30 = live_sprites_30;
  w->action_attack_view.sprites_2C = live_sprites_2C;
  w->action_attack_view.behavior_D0 = live_behavior_vtD0;
  w->action_attack_view.func_3499D0 = live_action_attack_3499D0;

  w->action_gather_view.queue = &w->action_queue_view;
  w->action_gather_view.step = w->path_world_view.step;
  w->action_gather_view.sounds = &w->sound_view;
  w->action_gather_view.game_44 = live_game_vt44;
  w->action_gather_view.find_1EC080 = ps2_func_1EC080;
  w->action_gather_view.object_94 = live_object_94;
  w->action_gather_view.object_150 = live_gather_150;
  w->action_gather_view.object_2E4 = live_gather_2E4;
  w->action_gather_view.player_60 = live_player_vt60;
  w->action_gather_view.head_168 = live_head_vt168;
  w->action_gather_view.state_4C = live_behavior_vt4C;

  w->action_missile_view.queue = &w->action_queue_view;
  w->action_missile_view.world_fAC = w->path_world_view.step;
  w->action_missile_view.atan_table = w->math.atan_table;
  w->action_missile_view.sprite_nodes = &w->sprite_nodes;
  w->action_missile_view.motion = &w->derived_motion_view;
  w->action_missile_view.collect_hits = live_missile_collect_hits;
  w->action_missile_view.release_hits = live_missile_release_hits;

  w->action_build_view.queue = &w->action_queue_view;
  w->action_build_view.game_world = &w->registry;
  w->action_build_view.game_f9C4 = &w->game_f9C4;
  w->action_build_view.world_step = &w->path_world_view.step;
  w->action_build_view.player_vt3C = live_player_vt3C;
  w->action_build_view.owner_vtA8 = live_object_vtA8;
  w->action_build_view.owner_vt2E4 = live_gather_2E4;

  w->action_make_view.queue = &w->action_queue_view;
  w->action_make_view.world_step = &w->path_world_view.step;
  w->action_make_view.game = w;
  w->action_make_view.game_f9C4 = &w->game_f9C4;
  w->action_make_view.game_vt44 = live_game_vt44;
  w->action_make_view.func_332DA0 = live_selector_332DA0;
  w->action_make_view.func_1AAB30 = live_func_1AAB30;
  w->action_make_view.func_271B40 = live_building_exit_271B40;
  w->action_make_view.func_207AB0 = ps2_func_207AB0;
  w->action_make_view.func_2E6C60 = ps2_func_2E6C60;
  w->action_make_view.func_2E04D0 = ps2_func_2E04D0;
  w->action_make_view.func_1EC080 = live_make_find_1EC080;
  w->action_make_view.player_vt168 = live_player_vt168;
  w->action_make_view.object_vt20C = live_building_vt20C;
  w->action_make_view.object_vtE4 = live_object_vtE4;
  w->action_make_view.object_vt300 = live_object_vt300;
  w->action_make_view.object_vtA8 = live_object_vtA8;
  w->action_make_view.terrain = &w->terrain_map_view;

  w->action_k6A_view.queue = &w->action_queue_view;
  w->action_k6A_view.game_world = &w->registry;
  w->action_k6A_view.world_step = &w->path_world_view.step;
  w->action_k6A_view.game_vt44 = live_game_vt44;
  w->action_k6A_view.target_vt17C = live_target_vt17C;

  w->owner_change_view.graphics = &w->graphic_view;
  w->owner_change_view.damage = &w->damage_view;
  w->owner_change_view.queue = &w->action_queue_view;
  w->owner_change_view.behavior_vt5C = live_behavior_vt5C;
  w->owner_change_view.game = w;

  w->action_k6B_view.queue = &w->action_queue_view;
  w->action_k6B_view.world_step = &w->path_world_view.step;
  w->action_k6B_view.owner_vtB8 = live_k6B_vtB8;
  w->action_k6B_view.owner_vt58 = live_object_vt58_player;
  w->action_k6B_view.game_world = &w->registry;
  w->action_k6B_view.game = w;
  w->action_k6B_view.game_panel_38 = live_game_panel;
  w->action_k6B_view.game_panel_3C = live_game_panel;
  w->action_k6B_view.flare_31A160 = live_flare_31A160;
  w->action_k6B_view.play_sound_25D060 = live_play_sound_25D060;
  w->action_k6B_view.notify_3074B0 = live_notify_3074B0;
  w->action_k6B_view.message_252D40 = live_message_252D40;

  w->action_k67_view.queue = &w->action_queue_view;
  w->action_k67_view.world_step = &w->path_world_view.step;
  w->action_k67_view.game_f9C4 = &w->game_f9C4;
  w->action_k67_view.game_vt44 = live_game_vt44;
  w->action_k67_view.func_14BDC0 = live_14BDC0;

  w->action_k6E_view.queue = &w->action_queue_view;
  w->action_k6E_view.step = w->path_world_view.step;
  w->action_k6E_view.sounds = &w->sound_view;
  w->action_k6E_view.find_1EC080 = ps2_func_1EC080;
  w->action_k6E_view.object_94 = live_object_94;
  w->action_k6E_view.object_2E4 = live_gather_2E4;
  w->action_k6E_view.object_138 = live_object_138;
  w->action_k6E_view.player_60 = live_player_vt60;
  w->action_k6E_view.head_168 = live_head_vt168;
  w->action_k6E_view.state_4C = live_behavior_vt4C;

  w->action_k7A_view.queue = &w->action_queue_view;
  w->action_k7A_view.step = w->path_world_view.step;
  w->action_k7A_view.sounds = &w->sound_view;
  w->action_k7A_view.game_44 = live_game_vt44;
  w->action_k7A_view.object_94 = live_object_94;
  w->action_k7A_view.object_A0 = live_attack_query_A0;
  w->action_k7A_view.object_150 = live_gather_150;
  w->action_k7A_view.object_2E4 = live_gather_2E4;
  w->action_k7A_view.player_60 = live_player_vt60;

  w->action_k7C_view.queue = &w->action_queue_view;
  w->action_k7C_view.game_f9C4 = &w->game_f9C4;
  w->action_k7C_view.world_step = &w->path_world_view.step;
  w->action_k7C_view.game_vt44 = live_game_vt44;
  w->action_k7C_view.object_vt7C = live_state7_7C;
  w->action_k7C_view.object_vt124 = live_attack_query_124;
  w->action_k7C_view.behavior_1C = live_behavior_vt1C;

  w->action_k87_view.queue = &w->action_queue_view;
  w->action_k87_view.world_step = &w->path_world_view.step;
  w->action_k87_view.sprites_30 = live_sprites_30;
  w->action_k87_view.object_vtE4 = live_object_vtE4;
  w->action_k87_view.object_vt58 = live_object_vt58_player;
  w->action_k87_view.func_25F6E0 = live_sound_dummy;

  w->action_core_a_view.game_f9C4 = &w->game_f9C4;
  w->action_core_a_view.game_vt48 = live_game_vt48;
  w->action_core_a_view.target_vt17C = live_target_vt17C;
  w->action_core_a_view.func_34B350 = live_func_34B350;
  w->action_core_a_view.func_3478D0 = live_gather_walk;
  w->action_core_a_view.func_347A10 = live_gather_stand;
  w->action_core_a_view.owner_vt158 = live_object_vt158;
  w->action_core_a_view.owner_vt150 = live_gather_150;
  w->action_core_a_view.target_vt58 = live_object_vt58_player;
  w->action_core_a_view.half_sine = w->math.half_sine;
  w->action_core_a_view.func_34E890 = ps2_func_34E890;

  w->action_core_b_view.game_world = &w->registry;
  w->action_core_b_view.game_vt44 = live_game_vt44;
  w->action_core_b_view.func_2E03F0 = live_func_2E03F0;
  w->action_core_b_view.behavior_1C = live_behavior_vt1C;
  w->action_core_b_view.func_25F6E0 = live_sound_dummy;

  w->action_dispatch_view.queue = &w->action_queue_view;
  w->action_dispatch_view.k3 = &w->action_k3_view;
  w->action_dispatch_view.gather = &w->action_gather_view;
  w->action_dispatch_view.missile = &w->action_missile_view;
  w->action_dispatch_view.attack = &w->action_attack_view;
  w->action_dispatch_view.make = &w->action_make_view;
  w->action_dispatch_view.k67 = &w->action_k67_view;
  w->action_dispatch_view.k6A = &w->action_k6A_view;
  w->action_dispatch_view.k7A = &w->action_k7A_view;
  w->action_dispatch_view.k87 = &w->action_k87_view;
  w->action_dispatch_view.core_a = &w->action_core_a_view;
  w->action_dispatch_view.core_b = &w->action_core_b_view;

  for (k = 0; k < PS2_ACTION_DISPATCH_KIND_COUNT; ++k) {
    w->action_dispatch_view.begin_24[k] = live_action_noop_begin;
    w->action_dispatch_view.state_64[k] = live_action_noop_state;
    w->action_dispatch_view.cleanup_68[k] = live_action_noop_cleanup;
  }
  w->action_dispatch_view.save_1C[1] = live_action_k1_save;
  w->action_dispatch_view.begin_24[1] = live_action_k1_begin;
  w->action_dispatch_view.state_64[1] = live_action_k1_state;
  w->action_dispatch_view.cleanup_68[1] = live_action_k1_cleanup;
  w->action_dispatch_view.master_4C[1] = live_action_k1_master;

  w->action_dispatch_view.state_64[3] = live_action_k3_state;
  w->action_dispatch_view.begin_24[4] = live_action_k4_begin;
  w->action_dispatch_view.state_64[4] = live_action_k4_state;
  w->action_dispatch_view.begin_24[5] = live_action_k5_begin;
  w->action_dispatch_view.state_64[5] = live_action_k5_state;
  w->action_dispatch_view.begin_24[8] = live_action_k8_begin;
  w->action_dispatch_view.state_64[8] = live_action_k8_state;
  w->action_dispatch_view.cleanup_68[8] = live_action_k8_cleanup;
  w->action_dispatch_view.begin_24[9] = live_action_k9_begin;
  w->action_dispatch_view.state_64[9] = live_action_k9_state;
  w->action_dispatch_view.cleanup_68[9] = live_action_k9_cleanup;
  w->action_dispatch_view.master_4C[9] = live_action_k9_master;
  w->action_dispatch_view.begin_24[0xC] = live_action_kC_begin;
  w->action_dispatch_view.state_64[0xC] = live_action_kC_state;
  w->action_dispatch_view.begin_24[0xD] = live_action_kD_begin;
  w->action_dispatch_view.begin_24[0x15] = live_action_k15_begin;
  w->action_dispatch_view.state_64[0x15] = live_action_k15_state;
  w->action_dispatch_view.begin_24[0x65] = live_action_k65_begin;
  w->action_dispatch_view.state_64[0x65] = live_action_k65_state;
  w->action_dispatch_view.cleanup_68[0x65] = live_action_k65_cleanup;
  w->action_dispatch_view.begin_24[0x66] = live_action_k66_begin;
  w->action_dispatch_view.state_64[0x66] = live_action_k66_state;
  w->action_dispatch_view.begin_24[0x6B] = live_action_k6B_begin;
  w->action_dispatch_view.state_64[0x6B] = live_action_k6B_state;
  w->action_dispatch_view.begin_24[0x6E] = live_action_k6E_begin;
  w->action_dispatch_view.state_64[0x6E] = live_action_k6E_state;
  w->action_dispatch_view.cleanup_68[0x66] = live_action_k66_cleanup;

  w->action_update_view.queue = &w->action_queue_view;
  w->action_update_view.owner_path_2F4 = live_owner_path_2F4;
  w->action_update_view.owner_path_288 = live_owner_path_288;
  w->action_update_view.owner_vt94 = live_object_94;
  w->action_update_view.world_step = &w->path_world_view.step;
  w->action_update_view.k3 = &w->action_k3_view;
  w->action_update_view.gather = &w->action_gather_view;
  w->action_update_view.missile = &w->action_missile_view;
  w->action_update_view.attack = &w->action_attack_view;
  w->action_update_view.make = &w->action_make_view;
  w->action_update_view.build = &w->action_build_view;
  w->action_update_view.k67 = &w->action_k67_view;
  w->action_update_view.k6A = &w->action_k6A_view;
  w->action_update_view.k6B = &w->action_k6B_view;
  w->action_update_view.k6E = &w->action_k6E_view;
  w->action_update_view.k7A = &w->action_k7A_view;
  w->action_update_view.k7C = &w->action_k7C_view;
  w->action_update_view.k87 = &w->action_k87_view;

  w->production_cancel_view.queue = &w->action_queue_view;
  w->production_cancel_view.game = w;
  w->production_cancel_view.game_notify = live_game_notify;

  w->tracker.player_count = PS2_SCN_MAX_PLAYERS;
  w->tracker.class_count = 0;
  w->update_view.tracker = &w->tracker;
  w->update_view.actions = &w->action_queue_view;
  w->update_view.world = &w->path_world_view;
  w->update_view.graphics = &w->graphic_view;
  w->update_view.damage = &w->damage_view;
  w->update_view.sprite_nodes = &w->sprite_nodes;
  w->update_view.sound = &w->sound_view;
  w->update_view.obstructions = w->obs_view;
  w->update_view.func_1EE040 = live_func_1EE040;
  w->update_view.action_28 = live_action_28;
  w->update_view.object_304 = live_object_304;
  w->update_view.object_C8 = live_object_C8;
  w->update_view.retire_projectile = live_retire_projectile;
  w->update_view.object_264 = live_object_264_step;
  w->update_view.sprites_20 = live_sprites_20;
  w->update_view.sprites_30 = live_sprites_30;
  w->update_view.game_world = &w->registry;
  w->update_view.game = w;
  w->update_view.object_58 = live_object_vt58_player;
  w->update_view.game_38 = live_game_vt38;
  w->update_view.flare_31A160 = live_flare_31A160;
  w->update_view.behavior_1471F0 = live_behavior_1471F0;
  w->update_view.object_32C = live_attack_32C;
  w->update_view.gate_271640 = live_gate_271640;
  w->update_view.eject_26F590 = live_eject_26F590;
  w->update_view.object_98 = live_object_98;
  w->update_view.production = &w->production_cancel_view;
  w->update_view.building_work_state = live_building_work_state;
}

/* -------------------------------------------------------------------------
 * Scenario creation & unit spawning
 * ------------------------------------------------------------------------- */

static uint8_t master_pool_type(const ps2_object_master_t *m) {
  if (m == NULL)
    return 0;
  switch (m->type) {
  case GENIE_UNIT_EYECANDY:
    return 0x0A;
  case GENIE_UNIT_FLAG:
    return 0x14;
  case GENIE_UNIT_DOPPEL:
    return 0x19;
  case GENIE_UNIT_DEAD:
    return 0x1E;
  case GENIE_UNIT_BIRD:
    return 0x28;
  case GENIE_UNIT_COMBAT:
    return 0x32;
  case GENIE_UNIT_PROJECTILE:
    return 0x3C;
  case GENIE_UNIT_CREATABLE:
    return 0x46;
  case GENIE_UNIT_BUILDING:
    return 0x50;
  default:
    return 0x0A;
  }
}

static ps2_object_civ_t *mutable_player_civ(ps2_live_world_t *w, int p) {
  const ps2_object_civ_t *target = w->session->player_civ[p];
  unsigned c;
  if (target == NULL)
    target = w->session->player_civ[0];
  if (target == NULL)
    return NULL;
  for (c = 0; c < GENIE_CIV_COUNT; ++c) {
    if (w->session->civilizations[c] == target)
      return w->session->civilizations[c];
  }
  return NULL;
}

static int live_bind_task_sounds(ps2_live_world_t *w) {
  const ps2_object_task_bank_t *bank = w->session->commands;
  if (bank == NULL)
    return 0;
  for (size_t i = 0; i < PS2_OBJECT_MASTER_LIMIT; ++i) {
    const ps2_object_task_list_t *list = bank->lists[i];
    if (list == NULL)
      continue;
    for (int j = 0; j < list->count; ++j) {
      ps2_object_task_t *task = list->tasks[j];
      for (size_t k = 0; k < 2; ++k) {
        int id = task->data.sound_ids[k];
        if (id < -1 || (id >= 0 && (size_t)id >= w->graphic_sound_view.sound_count))
          return live_error("task sound reference outside live sound bank");
        task->sounds[k] = id < 0 ? NULL : w->sound_slots[id];
      }
    }
  }
  return 0;
}

static int bind_player_masters(ps2_live_world_t *w, int p) {
  ps2_object_civ_t *civ = mutable_player_civ(w, p);
  const ps2_graphic_t *const *gfx =
      ps2_graphic_table_references(w->session->graphics);
  uint32_t i;

  if (civ == NULL)
    return live_error("missing player civ for masters");

  for (i = 0; i < PS2_OBJECT_MASTER_LIMIT; ++i) {
    if (civ->masters.master[i] != NULL) {
      ps2_object_master_t *m = &civ->masters.entries[i];
      if (ps2_object_master_bind_references(m, gfx, GENIE_MAX_GRAPHICS,
                                             w->sound_slots,
                                             w->graphic_sound_view.sound_count) < 0)
        return live_error("could not bind live unit graphics and sounds");
      if (w->session->commands != NULL && m->type >= GENIE_UNIT_BIRD)
        (void)ps2_object_master_bind_tasks(m, w->session->commands);
      if (m->tasks != NULL) {
        ps2_object_task_list_t *tl = (ps2_object_task_list_t *)m->tasks;
        tl->methods = &w->task_methods;
      }
      if (m->type >= GENIE_UNIT_DEAD) {
        m->motion_limit_58 = ps2_func_1C56E0;
        m->motion_limit_5C = ps2_func_1C56F0;
        m->turn_rate = ps2_func_1C2AE0;
      } else {
        m->motion_limit_58 = ps2_func_1C3060;
        m->motion_limit_5C = ps2_func_1C3070;
        m->turn_rate = ps2_func_1C3090;
      }
      m->create = live_master_create;
      w->civ_masters[p][i] = m;
    }
  }
  w->players[p].master = w->civ_masters[p];
  w->players[p].master_count = PS2_OBJECT_MASTER_LIMIT;
  return 0;
}

static void init_player_resources(ps2_live_world_t *w, int p) {
  const ps2_scn_player_t *sp = &w->session->world->player[p];
  const ps2_object_civ_t *civ = w->session->player_civ[p];
  ps2_object_player_t *pl = &w->players[p];
  uint16_t rc = civ != NULL ? civ->info.resource_count : 0;
  size_t i;

  if (civ != NULL && civ->resources != NULL) {
    for (i = 0; i < rc && i < PS2_LIVE_PLAYER_RESOURCE_COUNT; ++i)
      pl->resources[i] = civ->resources[i];
  }
  for (i = 0; i < sizeof(sp->attr) / sizeof(sp->attr[0]); ++i)
    if ((sp->attr_mask & (UINT64_C(1) << i)) != 0)
      pl->resources[i] = sp->attr[i];
  if (pl->resources[32] <= 0.0f)
    pl->resources[32] = 75.0f;
}

static ps2_object_t *spawn_unit_internal(
    ps2_live_world_t *w, int p, int16_t master_id, float ux, float uy,
    float uz, float angle, uint8_t state, int32_t scn_id) {
    const ps2_object_master_t *master;
    const ps2_graphic_t *graphic;
    ps2_object_t *obj;
    uint8_t ptype;
    int idx, building_ready;
    float hx, hy;

    if (p < 0 || p >= w->session->world->player_count)
      return NULL;
    if (master_id < 0 || master_id >= PS2_OBJECT_MASTER_LIMIT)
      return NULL;
    master = w->players[p].master[master_id];
    if (master == NULL)
      return NULL;

    ptype = master_pool_type(master);
    graphic = master->standing_graphic;
    building_ready = master->unit_class == 51 || master->id == 357 ||
                     master->f1A0 != -1;
    if (ptype == 0x50 && state == 0 && !building_ready &&
        master->build_time > 0) {
      int16_t id = master->construction_graphic_id;
      if (id >= 0 && (w->graphic_view.graphics == NULL ||
                     (size_t)id >= w->graphic_view.graphic_count)) {
        live_error("missing building construction graphic bank");
        return NULL;
      }
      graphic = id < 0 ? NULL : w->graphic_view.graphics[id];
    }
    obj = ps2_func_367230(&w->object_pool, ptype);
    if (obj == NULL) {
      if (ptype == 0x0A) {
        ++w->skipped_eyecandy;
        return NULL;
      }
      return NULL;
    }

    obj->vtable = (ptype == 0x50) ? &w->building_vtable : &w->unit_vtable;
    obj->master = master;
    obj->owner = &w->players[p];
    obj->pool_type = ptype;
    obj->id = (int16_t)w->next_spawn_id++;
    obj->player_index = -1;
    obj->state = state;
    obj->flags = 0;
    obj->hitpoints = (float)master->hitpoints;
    if (obj->hitpoints <= 0.0f)
      obj->hitpoints = 1.0f;
    if (ptype == 0x50 && state == 0 && !building_ready &&
        master->build_time > 0)
      obj->hitpoints = 1.0f;
    obj->f7C = angle;
    {
      float two_pi = 6.283185307179586f;
      uint8_t facets = master->standing_graphic != NULL &&
                               master->standing_graphic->angles > 0
                           ? master->standing_graphic->angles
                           : 8;
      int h = ps2_func_123350((angle / two_pi) * (float)facets + 0.5f);
      obj->heading = (uint8_t)((h % facets + facets) % facets);
    }
    obj->f9C.x = cosf(angle);
    obj->f9C.y = 0.0f;
    obj->f9C.z = sinf(angle);
    (void)ps2_func_264220(obj);
    obj->fC6 = 0;
    obj->f64 = -1;
    obj->f154 = -1;

    hx = ux;
    hy = uy;
    if (hx < 0.0f)
      hx = 0.0f;
    if (hy < 0.0f)
      hy = 0.0f;
    if (hx >= (float)w->map_copy.width)
      hx = (float)w->map_copy.width - 0.1f;
    if (hy >= (float)w->map_copy.height)
      hy = (float)w->map_copy.height - 0.1f;
    obj->x = hx;
    obj->y = hy;
    obj->z = uz;
    obj->f90 = hx;
    obj->f94 = uz;
    obj->f98 = hy;

    obj->graphic = graphic;
    if(w->session->campaign_resource == 0 && ps2_object_randomize_heading(obj) < 0)
      return NULL;
    obj->sprites = live_create_sprites(obj);
    if (obj->sprites != NULL && obj->graphic != NULL)
      (void)ps2_func_182610(obj->sprites, &w->sprite_creation_view,
                            obj->graphic, 0, 0, 0, obj->heading);

    if (ptype >= 0x28)
      obj->fCC = live_create_actions(obj, &w->action_lists);
    /* Combat/attack actions bail out (state 0xD) when the unit has no fC8
     * behavior slot, so creatable units must get one like the original init. */
    if (ptype == 0x46)
      (void)ps2_func_276D50(obj, &w->behavior_pool, &w->path_pools,
                            &w->behavior_points);
    if (ptype == 0x50) {
      obj->f128 = live_create_actions(obj, &w->action_lists);
      obj->f12C = live_create_actions(obj, &w->action_lists);
      obj->f14C = live_create_actions(obj, &w->action_lists);
      obj->f178 = -1;
      obj->f15A = 0xFF;
      obj->f168 = -1;
      obj->f16A = -1;
      obj->construction = (obj->state == 2 || building_ready)
                              ? (float)master->build_time : 0.0f;
    }

    idx = ps2_func_2077B0(&w->players[p], obj, 0, 0);
    if (idx < 0)
      return NULL;
    obj->player_index = (int16_t)idx;

    if (w->map_objects != NULL) {
      int32_t tx = ps2_func_123350(obj->x), ty = ps2_func_123350(obj->y);
      if (tx >= 0 && tx < w->map_copy.width && ty >= 0 &&
          ty < w->map_copy.height) {
        obj->tile = &w->map_copy.tiles[ty * w->map_copy.width + tx];
        (void)ps2_func_1D0CB0(w->map_objects, tx, ty, obj);
      }
    }
    if (w->obs_view != NULL && master->obstruction_kind != 0)
      (void)ps2_func_1EDA80(w->obs_view, obj);

    (void)live_reveal(obj, &w->players[p], 0, -1, 0);
    if (live_index_created(w, obj) < 0)
      return NULL;
    if (scn_id >= 0 && w->scn_unit_ids != NULL && w->live_unit_ids != NULL &&
        w->scn_id_count < w->scn_id_cap) {
      w->scn_unit_ids[w->scn_id_count] = scn_id;
      w->live_unit_ids[w->scn_id_count] = obj->id;
      ++w->scn_id_count;
    }
    ++w->spawn_count;
    return obj;
}

static ps2_object_t *spawn_unit_object(ps2_live_world_t *w, int p,
                                       const ps2_scn_unit_t *u) {
    uint8_t state = u->state != 0 ? u->state : 2;
    return spawn_unit_internal(w, p, u->type, u->x, u->y, u->z, u->angle, state,
                               u->id);
  }

  ps2_object_t *ps2_live_world_spawn_unit(ps2_live_world_t * w, int player,
                                          int16_t master_id, float wx, float wy,
                                          float angle, uint8_t state) {
    if (w == NULL)
      return NULL;
    return spawn_unit_internal(w, player, master_id, wx, wy, 0.0f, angle, state,
                               -1);
  }

  ps2_object_t *ps2_live_world_find_scn_id(ps2_live_world_t * w,
                                           int32_t scn_id) {
    int i;
    if (w == NULL || scn_id < 0 || w->scn_unit_ids == NULL ||
        w->live_unit_ids == NULL)
      return NULL;
    for (i = 0; i < w->scn_id_count; ++i) {
      if (w->scn_unit_ids[i] == scn_id)
        return ps2_func_332E60(&w->registry, w->live_unit_ids[i]);
    }
    return NULL;
  }

  ps2_live_world_t *ps2_live_world_create(const ps2_campaign_session_t *session,
                                          const char *elf_path) {
    ps2_live_world_t *w;
    size_t tile_count;
    int p;
    uint32_t i;

    if (session == NULL || session->world == NULL ||
        session->world->map.tiles == NULL || elf_path == NULL) {
      live_error("invalid session or elf path");
      return NULL;
    }

#ifdef _arch_dreamcast
    {
      struct mallinfo mi = mallinfo();
      printf("live_world: sizeof=%u heap_used=%d heap_free=%d\n",
             (unsigned)sizeof(*w), mi.uordblks, mi.fordblks);
    }
#endif

    w = calloc(1, sizeof(*w));
    if (w == NULL) {
      live_error("OOM calloc ps2_live_world_t");
      return NULL;
    }
    w->session = session;
    w->active_player = 1;
    w->next_spawn_id = 1;

    if (ps2_math_tables_load(&w->math, elf_path) != 0) {
      ps2_live_world_release(w);
      return NULL;
    }

    {
      size_t tsz = 0;
      uint8_t *tbuf = ps2_campaign_load_resource(168, &tsz);
      if (tbuf == NULL || tsz < 140u + GENIE_MAX_TERRAINS * 416u) {
        free(tbuf);
        live_error("missing entry 168 terrain definitions");
        ps2_live_world_release(w);
        return NULL;
      }
      for (i = 0; i < GENIE_MAX_TERRAINS; ++i) {
        const uint8_t *slot = tbuf + 140u + i * 416u;
        uint32_t pri = (uint32_t)slot[0x28] | ((uint32_t)slot[0x29] << 8) |
                       ((uint32_t)slot[0x2A] << 16) |
                       ((uint32_t)slot[0x2B] << 24);
        uint16_t alt = (uint16_t)slot[0xC0] | ((uint16_t)slot[0xC1] << 8);
        w->terrain_slp[i] = (int32_t)((uint32_t)slot[28] | ((uint32_t)slot[29] << 8) |
                                      ((uint32_t)slot[30] << 16) |
                                      ((uint32_t)slot[31] << 24));
        w->terrain_defs[i].enabled = slot[0];
        w->terrain_defs[i].priority = (int32_t)pri;
        w->terrain_defs[i].alternate = (int16_t)alt;
      }
      free(tbuf);
    }

    w->map_copy = session->world->map;
    tile_count = (size_t)w->map_copy.width * (size_t)w->map_copy.height;
    w->visibility_tile_count = tile_count;
    w->visibility_tiles =
        calloc(tile_count > 0 ? tile_count : 1, sizeof(uint32_t));
    w->obs_grid_tiles =
        calloc(tile_count > 0 ? tile_count : 1, sizeof(uint32_t));
    w->behavior_states =
        calloc(PS2_BEHAVIOR_SLOT_COUNT, sizeof(ps2_behavior_state_t));
    w->sprite_lists =
        calloc(PS2_LIVE_SPRITE_LIST_CAP, sizeof(ps2_sprite_list_t));
    if (w->visibility_tiles == NULL || w->obs_grid_tiles == NULL ||
        w->behavior_states == NULL || w->sprite_lists == NULL) {
      live_error("OOM allocating live world auxiliary tables");
      ps2_live_world_release(w);
      return NULL;
    }

    w->obs_grid.width = w->map_copy.width;
    w->obs_grid.height = w->map_copy.height;
    w->obs_grid.tiles = w->obs_grid_tiles;
    w->obs_grid.tile_count = tile_count;
    w->region_bank = ps2_region_bank_create();
    w->region_cache.map = &w->map_copy;
    w->region_cache.bank = w->region_bank;

    w->map_objects = ps2_map_objects_create(&w->map_copy);
    w->obs_pool = ps2_obstruction_pool_create(PS2_LIVE_OBSTRUCTION_CAPACITY,
                                              PS2_LIVE_OBSTRUCTION_CAPACITY);
    if (w->map_objects == NULL || w->obs_pool == NULL ||
        w->region_bank == NULL) {
      live_error("OOM creating spatial structures");
      ps2_live_world_release(w);
      return NULL;
    }
    w->obs_view = ps2_obstruction_view_create(&w->obs_grid, w->obs_pool);
    if (w->obs_view == NULL) {
      ps2_live_world_release(w);
      return NULL;
    }
    w->obs_view->query_geometry = &w->obs_query_geometry;
    w->obs_view->query_hits = w->obs_query_hits;
    w->obs_view->query_hit_count = &w->obs_query_hit_count;
    w->obs_view->query_hit_capacity = 64;

    ps2_func_366F90(&w->object_pool);
    ps2_object_registry_init(&w->registry);
    (void)ps2_scn_region_table_init(&w->region_table);
    for (i = 0; i < PS2_BEHAVIOR_SLOT_COUNT; ++i)
      w->behavior_pool.slots[i].state = &w->behavior_states[i];
    if (ps2_func_1FCB60(&w->path_pools) < 0 ||
        ps2_func_2C2C20(&w->behavior_pool, &w->behavior_points) < 0 ||
        ps2_func_184070(&w->static_sprites) < 0 ||
        ps2_func_1841B0(&w->animated_sprites) < 0 ||
        ps2_func_183150(&w->sprite_nodes) < 0) {
      live_error("pool init failed");
      ps2_live_world_release(w);
      return NULL;
    }

    init_vtables_and_views(w);
    if (live_load_sounds(w) < 0 || live_bind_task_sounds(w) < 0) {
      live_error("could not load live sound definitions");
      ps2_live_world_release(w);
      return NULL;
    }
    g_audio_world = w;

    for (i = 0; i < PS2_ACTION_COUNT; ++i)
      w->action_pool.actions[i].methods = &w->action_methods;

    for (p = 0; p < session->world->player_count && p < PS2_SCN_MAX_PLAYERS;
         ++p) {
      ps2_object_player_t *pl = &w->players[p];
      int q;
      pl->vtable = &w->player_vtable;
      pl->pool = &w->object_pool;
      pl->registry = &w->registry;
      pl->number = p;
      pl->resource_count = PS2_LIVE_PLAYER_RESOURCE_COUNT;
#ifdef _arch_dreamcast
      {
        int cap = (p == 0) ? 2048 : 512;
#else
      {
        int cap = PS2_LIVE_MAX_PLAYER_OBJECTS;
#endif
        w->player_resources[p] =
            calloc(PS2_LIVE_PLAYER_RESOURCE_COUNT, sizeof(float));
        w->player_object_items[p] = calloc((size_t)cap, sizeof(ps2_object_t *));
        w->player_flag1_items[p] = calloc((size_t)cap, sizeof(ps2_object_t *));
        w->player_flag4_items[p] = calloc((size_t)cap, sizeof(ps2_object_t *));
        w->visibility[p] = calloc(1, sizeof(ps2_visibility_t));
        if (w->player_resources[p] == NULL ||
            w->player_object_items[p] == NULL ||
            w->player_flag1_items[p] == NULL ||
            w->player_flag4_items[p] == NULL || w->visibility[p] == NULL) {
          live_error("OOM allocating player state");
          ps2_live_world_release(w);
          return NULL;
        }
        pl->resources = w->player_resources[p];
        pl->objects.items = w->player_object_items[p];
        pl->objects.capacity = (int16_t)cap;
        pl->flag1_objects.items = w->player_flag1_items[p];
        pl->flag1_objects.capacity = (int16_t)cap;
        pl->flag4_objects.items = w->player_flag4_items[p];
        pl->flag4_objects.capacity = (int16_t)cap;
      }

      pl->visibility = w->visibility[p];
      if (ps2_func_1374E0(w->visibility[p], &w->map_copy, pl) < 0) {
        live_error("visibility init failed");
        ps2_live_world_release(w);
        return NULL;
      }
      pl->fog_explored_mask = w->visibility[p]->explored_bit;
      pl->fog_visible_mask = w->visibility[p]->visible_bit;
      if (ps2_func_2083D0(&pl->explored_tiles, 64) < 0 ||
          ps2_func_2083D0(&pl->allied_explored_tiles, 64) < 0) {
        ps2_live_world_release(w);
        return NULL;
      }
      w->player_colors[p].id = (uint8_t)p;
      pl->color = &w->player_colors[p];
      (void)ps2_func_1ECBD0(&w->player_footprints[p], pl);
      pl->footprints = &w->player_footprints[p];
      w->player_index[p].records = w->player_index_records[p];
      w->player_index[p].counts = w->player_index_counts[p];
      w->player_index[p].enabled = PS2_LIVE_INDEX_CATEGORIES;
      w->player_index[p].category_count = PS2_LIVE_INDEX_CATEGORIES;
      w->player_index[p].capacities = live_index_capacities;
      pl->object_index = &w->player_index[p];
      w->player_selections[p].cache = &w->selection_cache_word;
      pl->selection = &w->player_selections[p];

      for (q = 0; q < PS2_SCN_MAX_PLAYERS; ++q) {
        uint8_t dip = session->world->player[p].relation[q];
        w->diplomacy[p][q] = (p == q) ? 0 : dip;
        pl->relations[q] = (p == q || dip == 0) ? 1 : 0;
      }
      pl->diplomacy = w->diplomacy[p];
      pl->diplomacy_count = PS2_SCN_MAX_PLAYERS;

      w->player_ptrs[p] = pl;
      if (bind_player_masters(w, p) != 0) {
        ps2_live_world_release(w);
        return NULL;
      }
      init_player_resources(w, p);
    }
    w->registry.player_count = (size_t)session->world->player_count;

    w->scn_id_cap = (int)session->unit_count + 64;
    w->scn_unit_ids = calloc((size_t)w->scn_id_cap, sizeof(int32_t));
    w->live_unit_ids = calloc((size_t)w->scn_id_cap, sizeof(int16_t));
    if (w->scn_unit_ids == NULL || w->live_unit_ids == NULL) {
      live_error("OOM allocating scenario id table");
      ps2_live_world_release(w);
      return NULL;
    }

    for (p = 0; p < session->world->player_count && p < PS2_SCN_MAX_PLAYERS;
         ++p) {
      const ps2_scn_player_t *sp = &session->world->player[p];
      for (int32_t u = 0; u < sp->unit_count; ++u)
        (void)spawn_unit_object(w, p, &sp->units[u]);
    }

    if (ps2_triggers_init(w) != 0) {
      live_error("OOM initializing scenario triggers");
      ps2_live_world_release(w);
      return NULL;
    }

    /* Real E[4] .per AI scripts; scripted scenarios without a matching
     * script simply keep a NULL AI for that player. */
    {
      size_t ai_size = 0;
      uint8_t *ai_raw = ps2_campaign_load_resource(4, &ai_size);
      if (ai_raw != NULL) {
        for (p = 2; p < session->world->player_count && p < PS2_SCN_MAX_PLAYERS;
             ++p)
          w->ai_players[p] = ps2_ai_create_for_player(w, p, ai_raw, ai_size);
        free(ai_raw);
      }
    }

    return w;
  }

  int ps2_live_world_record_message(ps2_live_world_t *w, const char *text) {
    char *copy;
    unsigned slot;
    if (w == NULL || text == NULL) {
      live_error("invalid message history input");
      return -1;
    }
    copy = malloc(strlen(text) + 1u);
    if (copy == NULL) {
      live_error("OOM recording message history");
      return -1;
    }
    strcpy(copy, text);
    slot = (w->message_start + w->message_count) % PS2_LIVE_MESSAGE_CAPACITY;
    free(w->messages[slot]);
    w->messages[slot] = copy;
    if (w->message_count == PS2_LIVE_MESSAGE_CAPACITY)
      w->message_start = (w->message_start + 1u) % PS2_LIVE_MESSAGE_CAPACITY;
    else
      ++w->message_count;
    return 0;
  }

  const char *ps2_live_world_message(const ps2_live_world_t *w, unsigned index) {
    if (w == NULL || index >= w->message_count)
      return NULL;
    return w->messages[(w->message_start + index) % PS2_LIVE_MESSAGE_CAPACITY];
  }

  void ps2_live_world_release(ps2_live_world_t * w) {
    int p, q;
    if (w == NULL)
      return;
    if (g_audio_world == w)
      g_audio_world = NULL;
    free(w->sound_defs);
    free(w->sound_entries);
    for (p = 0; p < PS2_LIVE_MESSAGE_CAPACITY; ++p)
      free(w->messages[p]);
    ps2_triggers_release(w);
    for (p = 0; p < PS2_SCN_MAX_PLAYERS; ++p)
      ps2_ai_release(w->ai_players[p]);
    free(w->scn_unit_ids);
    free(w->live_unit_ids);
    for (size_t i = 0; i < PS2_ACTION_COUNT; ++i) {
      ps2_action_state_t *action = &w->action_pool.actions[i];
      if (action->kind == 8)
        free(action->missile_hits);
    }
    for (int32_t i = 0; i < w->registry.count; ++i) {
      ps2_object_t *o = w->registry.objects[i];
      if (o != NULL && o->pool_type == 0x50 && o->f150 != NULL) {
        o->f157 = 0;
        ps2_func_26FF60(o);
      }
    }
    (void)live_recover_tick_temp(w);
    for (p = 0; p < PS2_SCN_MAX_PLAYERS; ++p) {
      ps2_exploration_queue_release(&w->players[p].explored_tiles);
      ps2_exploration_queue_release(&w->players[p].allied_explored_tiles);
      for (q = 0; q < PS2_LIVE_INDEX_CATEGORIES; ++q)
        free(w->player_index_records[p][q]);
      free(w->visibility[p]);
      free(w->player_resources[p]);
      free(w->player_object_items[p]);
      free(w->player_flag1_items[p]);
      free(w->player_flag4_items[p]);
    }
    if (w->sprite_lists != NULL) {
      for (int i = 0; i < w->sprite_list_used; ++i)
        (void)ps2_func_1824A0(&w->sprite_lists[i], &w->sprite_nodes);
    }
    ps2_func_2C2C80(&w->behavior_pool, &w->path_pools, &w->behavior_points);
    ps2_obstruction_view_release(w->obs_view);
    ps2_obstruction_pool_release(w->obs_pool);
    ps2_map_objects_release(w->map_objects);
    ps2_scn_region_table_release(&w->region_table);
    ps2_region_bank_release(w->region_bank);
    free(w->obs_grid_tiles);
    free(w->sprite_lists);
    free(w->behavior_states);
    free(w->visibility_tiles);
    free(w);
  }

  static void ai_auto_combat_scan(ps2_live_world_t * w) {
    size_t p, q;
    for (p = 1; p < w->registry.player_count; ++p) {
      const ps2_object_list_t *pl = &w->players[p].objects;
      int16_t i;
      for (i = 0; i < pl->count; ++i) {
        ps2_object_t *u = pl->items[i];
        ps2_object_t *best = NULL;
        float scan_r, best_d2;
        if (u == NULL || u->master == NULL || u->state != 2 || u->fCC == NULL)
          continue;
        if (u->fCC->head != NULL)
          continue;
        if (u->master->type < GENIE_UNIT_COMBAT ||
            u->master->type == GENIE_UNIT_BUILDING ||
            u->master->unit_class == 4 || u->master->speed <= 0.0f)
          continue;
        scan_r = u->master->los > 5.0f ? u->master->los : 5.0f;
        if (scan_r > 9.0f)
          scan_r = 9.0f;
        best_d2 = scan_r * scan_r;
        for (q = 1; q < w->registry.player_count; ++q) {
          const ps2_object_list_t *el;
          int16_t j;
          if (q == p)
            continue;
          if (w->diplomacy[p][q] != 3 && w->players[p].relations[q] != 0)
            continue;
          el = &w->players[q].objects;
          for (j = 0; j < el->count; ++j) {
            ps2_object_t *e = el->items[j];
            float dx, dy, d2;
            if (e == NULL || e->master == NULL || e->state > 2 ||
                e->master->type < GENIE_UNIT_BIRD)
              continue;
            dx = e->x - u->x;
            dy = e->y - u->y;
            d2 = dx * dx + dy * dy;
            if (d2 < best_d2) {
              best_d2 = d2;
              best = e;
            }
          }
        }
        if (best != NULL)
          (void)ps2_func_13A280(u, best, -1, best->x, best->y, best->z,
                                &w->action_queue_view);
      }
    }
  }

  int ps2_live_world_tick(ps2_live_world_t * w, uint32_t dt_ms) {
    float step;
    int i, keep;

    if (w == NULL)
      return -1;
    if (dt_ms == 0)
      dt_ms = 16;
    if (dt_ms > 100)
      dt_ms = 100;

    w->world_time_ms += dt_ms;
    w->sound_view.world_random = (w->sound_view.world_random * 1103515245u + 12345u) >> 8 & 0x7fffu;
    w->registry.timestamp = w->world_time_ms;
    w->registry.step_ms = (int16_t)dt_ms;
    w->derived_motion_view.world_timestamp = w->registry.timestamp;
    step = (float)dt_ms / 1000.0f;
    w->path_world_view.step = step;
    w->action_attack_view.step = step;
    w->action_gather_view.step = step;
    w->action_missile_view.world_fAC = step;
    w->action_k6E_view.step = step;
    w->action_k7A_view.step = step;

    /* 331270: every player accumulates AI time (world+0x9D08[p] += step);
     * after the update the active player's time resets and the UnitAI gate
     * (world+0x9D04) rotates round-robin over the players. */
    for (i = 0; (size_t)i < w->registry.player_count && i < PS2_SCN_MAX_PLAYERS; ++i)
      w->registry.ai_player_time[i] += dt_ms;
    if (ps2_object_update_registry_tick(&w->registry, &w->update_view) < 0)
      return -1;
    if (w->registry.ai_active_player >= 0 &&
        w->registry.ai_active_player < PS2_SCN_MAX_PLAYERS)
      w->registry.ai_player_time[w->registry.ai_active_player] = 0;
    if ((size_t)++w->registry.ai_active_player >= w->registry.player_count)
      w->registry.ai_active_player = 0;
    if (live_index_explored(w) < 0)
      return -1;
    ++w->tick_count;

    w->ai_scan_accum_ms += dt_ms;
    if (w->ai_scan_accum_ms >= 500u) {
      w->ai_scan_accum_ms = 0u;
      ai_auto_combat_scan(w);
    }

    if (ps2_triggers_tick(w, dt_ms) < 0)
      return live_error("scenario trigger failed");
    for (i = 0; i < PS2_SCN_MAX_PLAYERS; ++i)
      ps2_ai_tick(w, w->ai_players[i], dt_ms);

    /* Prune dead objects from active selection. */
    keep = 0;
    for (i = 0; i < w->selected_count; ++i) {
      ps2_object_t *o = ps2_func_332E60(&w->registry, w->selected_ids[i]);
      if (o != NULL && o->state < 3)
        w->selected_ids[keep++] = w->selected_ids[i];
    }
    w->selected_count = keep;
    return 1;
  }

  ps2_object_t *ps2_live_world_pick(ps2_live_world_t * w, float wx, float wy,
                                    float max_dist) {
    int32_t i;
    ps2_object_t *best = NULL;
    float best_d2;
    const ps2_object_player_t *active;

    if (w == NULL || max_dist <= 0.0f)
      return NULL;
    best_d2 = max_dist * max_dist;
    active = &w->players[w->active_player];

    for (i = 0; i < w->registry.count; ++i) {
      ps2_object_t *o = w->registry.objects[i];
      float dx, dy, d2, rx, ry;
      int vis;
      if (o == NULL || o->master == NULL || o->state > 2)
        continue;
      vis = ps2_func_197F40(o, active);
      if (vis == 0)
        continue;
      rx = o->master->size_x > 0.35f ? o->master->size_x : 0.35f;
      ry = o->master->size_y > 0.35f ? o->master->size_y : 0.35f;
      dx = fabsf(o->x - wx) - rx;
      dy = fabsf(o->y - wy) - ry;
      if (dx < 0.0f)
        dx = 0.0f;
      if (dy < 0.0f)
        dy = 0.0f;
      d2 = dx * dx + dy * dy;
      if (d2 < best_d2 || (best != NULL && d2 == best_d2 &&
                           o->master->type > best->master->type)) {
        best_d2 = d2;
        best = o;
      }
    }
    return best;
  }

  void ps2_live_world_clear_selection(ps2_live_world_t * w) {
    if (w != NULL)
      w->selected_count = 0;
  }

  void ps2_live_world_set_camera(ps2_live_world_t *w, float cam_x, float cam_y,
                                 int32_t viewport_h, float audio_scale) {
    if (w == NULL || viewport_h <= 0) {
      (void)live_error("invalid camera audio view");
      return;
    }
    w->object_audio_view.camera_x = cam_x;
    w->object_audio_view.camera_y = cam_y;
    w->object_audio_view.viewport_height = viewport_h;
    w->object_audio_view.world_fA4 = audio_scale;
  }

  int ps2_live_world_select(ps2_live_world_t * w, ps2_object_t * obj,
                            int append) {
    int i;
    if (w == NULL)
      return 0;
    if (!append)
      w->selected_count = 0;
    if (obj == NULL || obj->state > 2)
      return w->selected_count;
    for (i = 0; i < w->selected_count; ++i) {
      if (w->selected_ids[i] == obj->id)
        return w->selected_count;
    }
    if (w->selected_count < PS2_LIVE_MAX_SELECTION) {
      w->selected_ids[w->selected_count++] = obj->id;
      if (obj->master != NULL && obj->owner != NULL &&
          (obj->owner->number == w->active_player || obj->owner->number == 0))
        live_unit_sound(w, obj, obj->master->f2C);
      w->audio_events |= PS2_LIVE_AUDIO_SELECT;
    }
    return w->selected_count;
  }

  int ps2_live_world_select_units(ps2_live_world_t *w,
                                  int (*matches)(const ps2_object_t *, const void *),
                                  const void *context) {
    ps2_object_list_t *list;
    int16_t i;

    if (w == NULL || matches == NULL)
      return live_error("invalid unit selection filter");
    w->selected_count = 0;
    list = &w->players[w->active_player].objects;
    for (i = 0; i < list->count && w->selected_count < PS2_LIVE_MAX_SELECTION;
         ++i) {
      ps2_object_t *o = list->items[i];
      if (o == NULL || o->master == NULL || o->state > 2)
        continue;
      if (o->master->type < GENIE_UNIT_BIRD ||
          o->master->type == GENIE_UNIT_PROJECTILE)
        continue;
      if (o->master->type == GENIE_UNIT_BUILDING)
        continue;
      if (matches(o, context))
        w->selected_ids[w->selected_count++] = o->id;
    }
    return w->selected_count;
  }

  int ps2_live_world_select_same_type(
      ps2_live_world_t *w, ps2_object_t *clicked, int append,
      int (*on_screen)(const ps2_object_t *, const void *),
      const void *context) {
    const ps2_object_master_t *m;
    ps2_object_list_t *list;
    int16_t i;
    int kind;
    if (w == NULL || on_screen == NULL)
      return live_error("invalid same-type selection");
    if (clicked == NULL || clicked->state > 2 || clicked->owner == NULL ||
        clicked->owner->number != w->active_player ||
        (m = clicked->master) == NULL || m->genie_def == NULL ||
        (m->genie_def->f75 != 3 && m->genie_def->f75 != 4) ||
        m->unit_class == 27)
      return 0;
    if (!append)
      w->selected_count = 0;
    (void)ps2_live_world_select(w, clicked, 1);
    /* 30C000 compares master+0x77 against -1 unless the clicked one is 3. */
    kind = m->f77 == 3 ? 3 : -1;
    list = &w->players[w->active_player].objects;
    for (i = 0; i < list->count && w->selected_count < PS2_LIVE_MAX_SELECTION;
         ++i) {
      ps2_object_t *o = list->items[i];
      int j, present = 0;
      if (o == NULL || o == clicked || o->master == NULL || o->state > 2)
        continue;
      if (o->master->id != m->id && (int)o->master->f77 != kind)
        continue;
      if (!on_screen(o, context))
        continue;
      for (j = 0; j < w->selected_count && !present; ++j)
        present = w->selected_ids[j] == o->id;
      if (!present)
        w->selected_ids[w->selected_count++] = o->id;
    }
    return w->selected_count;
  }

  int ps2_live_world_order(ps2_live_world_t * w, ps2_object_t * target,
                           float wx, float wy) {
    int i, ordered = 0;
    if (w == NULL)
      return -1;
    if (wx < 0.0f)
      wx = 0.0f;
    if (wy < 0.0f)
      wy = 0.0f;
    if (wx >= (float)w->map_copy.width)
      wx = (float)w->map_copy.width - 0.1f;
    if (wy >= (float)w->map_copy.height)
      wy = (float)w->map_copy.height - 0.1f;

    for (i = 0; i < w->selected_count; ++i) {
      ps2_object_t *u = ps2_func_332E60(&w->registry, w->selected_ids[i]);
      int ox, oy;
      float tx = wx, ty = wy;
      if (u == NULL || u->state > 2 || u->owner == NULL ||
          u->owner->number != w->active_player || u->master == NULL)
        continue;
      if (u->master->type == GENIE_UNIT_BUILDING) {
        int accepts_rally = u->master->f01 != 0 && u->master->f1A8 != 0;
        size_t j;
        if (u->state != 2 || u->owner->master == NULL)
          continue;
        if (target == u) {
          (void)live_error("rally garrison is not supported");
          continue;
        }
        for (j = 0; !accepts_rally && j < u->owner->master_count; ++j) {
          const ps2_object_master_t *m = u->owner->master[j];
          if (m != NULL && m->type == GENIE_UNIT_CREATABLE &&
              m->train_location == u->master->id)
            accepts_rally = 1;
        }
        if (!accepts_rally)
          continue;
        u->f15C = target != NULL ? target->x : wx;
        u->f160 = target != NULL ? target->y : wy;
        u->f168 = target != NULL ? target->id : -1;
        u->f16A = target != NULL && target->master != NULL
                       ? target->master->id
                       : -1;
        u->f15B = 1;
        ++ordered;
        continue;
      }
      if (u->fCC == NULL)
        continue;
      if (target == NULL && w->selected_count > 1) {
        ox = (i % 4) - 1;
        oy = (i / 4) - 1;
        tx += (float)ox * 0.9f;
        ty += (float)oy * 0.9f;
        if (tx < 0.5f)
          tx = 0.5f;
        if (ty < 0.5f)
          ty = 0.5f;
        if (tx > (float)w->map_copy.width - 0.5f)
          tx = (float)w->map_copy.width - 0.5f;
        if (ty > (float)w->map_copy.height - 0.5f)
          ty = (float)w->map_copy.height - 0.5f;
      }
      if (ps2_func_13A280(u, target, -1, tx, ty, u->z, &w->action_queue_view) <
          0)
        continue;
      if (ordered == 0) {
        const ps2_action_state_t *action = ps2_func_139860(u->fCC);
        if (action != NULL)
          live_unit_sound(w, u, action->kind == 9 ? u->master->fDC :
                                                     u->master->fE0);
      }
      ++ordered;
    }
    if (ordered > 0) {
      w->last_order_x = target != NULL ? target->x : wx;
      w->last_order_y = target != NULL ? target->y : wy;
      w->has_last_order = 1;
      w->audio_events |= PS2_LIVE_AUDIO_ORDER;
    }
    return ordered;
  }

  ps2_object_t *ps2_live_world_next_player_unit(ps2_live_world_t * w,
                                                int *cursor) {
    ps2_object_list_t *list;
    int16_t i, start;
    if (w == NULL || cursor == NULL)
      return NULL;
    list = &w->players[w->active_player].objects;
    if (list->count <= 0)
      return NULL;
    start = (int16_t)((*cursor % list->count + list->count) % list->count);
    for (i = 0; i < list->count; ++i) {
      int16_t idx = (int16_t)((start + i) % list->count);
      ps2_object_t *o = list->items[idx];
      if (o != NULL && o->master != NULL && o->state <= 2 &&
          (o->master->speed > 0.0f || o->master->unit_class == 3)) {
        *cursor = (idx + 1) % list->count;
        return o;
      }
    }
    return NULL;
  }

  /* 13ACA0 (unit vt+160) for ungrouped objects: idle when the fCC list has
   * no current action or its state is below 4 or 13/14. The type 0x6B and
   * grouped (f64 != -1) branches are not ported and count as busy. */
  static int live_unit_idle(const ps2_object_t *o) {
    const ps2_action_state_t *a;
    if (o->f64 != -1)
      return 0;
    if (o->fCC == NULL || o->fCC->head == NULL || o->fCC->head->action == NULL)
      return 1;
    a = o->fCC->head->action;
    if (a->f0C < 4u || a->f0C == 13u || a->f0C == 14u)
      return 1;
    return 0;
  }

  /* Unit classes tested by 251EC0 (civilians) and 2521F0 (military). */
  static int live_idle_class(int16_t c, int military) {
    if (!military)
      return c == 4 || c == 0x13 || c == 2 || c == 0x15;
    return c == 0 || c == 6 || c == 12 || c == 13 || c == 0x12 ||
           (c >= 0x16 && c <= 0x18) || c == 0x1A || c == 0x1C || c == 0x23 ||
           c == 0x24 || (c >= 0x2C && c <= 0x2F) || c == 0x32 || c == 0x33 ||
           c == 0x14 || c == 0x3B || c == 0x36 || c == 0x37;
  }

  ps2_object_t *ps2_live_world_next_idle_unit(ps2_live_world_t * w,
                                              int military, int32_t *last_id) {
    ps2_object_list_t *list;
    int16_t i, start = 0;
    if (w == NULL || last_id == NULL)
      return NULL;
    list = &w->players[w->active_player].objects;
    if (list->count <= 0)
      return NULL;
    for (i = 0; i < list->count; ++i) {
      if (list->items[i] != NULL && list->items[i]->id == *last_id) {
        start = i;
        break;
      }
    }
    for (i = 1; i <= list->count; ++i) {
      ps2_object_t *o = list->items[(start + i) % list->count];
      if (o == NULL || o->master == NULL ||
          !live_idle_class(o->master->unit_class, military))
        continue;
      if (military && o->state != 2u)
        continue;
      if (!live_unit_idle(o))
        continue;
      *last_id = o->id;
      return o;
    }
    return NULL;
  }

  static void fill_cmd_from_master(ps2_live_cmd_t * cmd, int kind,
                                   const ps2_object_master_t *m) {
    int i;
    memset(cmd, 0, sizeof *cmd);
    cmd->kind = kind;
    cmd->master_id = m->id;
    for (i = 0; i < 3; ++i) {
      if (m->costs[i].mode == 0)
        continue;
      switch (m->costs[i].id) {
      case 0:
        cmd->food = m->costs[i].amount;
        break;
      case 1:
        cmd->wood = m->costs[i].amount;
        break;
      case 2:
        cmd->stone = m->costs[i].amount;
        break;
      case 3:
        cmd->gold = m->costs[i].amount;
        break;
      default:
        break;
      }
    }
    if (m->genie_def != NULL && m->genie_def->name[0] != '\0')
      snprintf(cmd->label, sizeof cmd->label, "%.18s", m->genie_def->name);
    else
      snprintf(cmd->label, sizeof cmd->label, "U%d", (int)m->id);
  }

  int ps2_live_world_list_commands(const ps2_live_world_t *w,
                                   ps2_live_cmd_t *out, int max_cmds) {
    const ps2_object_t *sel;
    const ps2_object_player_t *pl;
    int count = 0;
    if (w == NULL || out == NULL || max_cmds <= 0 || w->selected_count <= 0)
      return 0;
    sel = ps2_func_332E60(&w->registry, w->selected_ids[0]);
    if (sel == NULL || sel->owner == NULL ||
        sel->owner->number != w->active_player || sel->master == NULL)
      return 0;
    pl = &w->players[w->active_player];

    if (sel->master->type == GENIE_UNIT_BUILDING && sel->state == 2) {
      static const int16_t pref[] = {83, 74, 93, 4, 7, 448, 38, 39, 125};
      unsigned pi;
      uint32_t id;
      for (pi = 0; pi < sizeof(pref) / sizeof(pref[0]) && count < max_cmds;
           ++pi) {
        const ps2_object_master_t *m =
            (pref[pi] < PS2_OBJECT_MASTER_LIMIT) ? pl->master[pref[pi]] : NULL;
        if (m != NULL && m->type == GENIE_UNIT_CREATABLE && m->f42 != 0 &&
            m->train_location == sel->master->id && m->build_time > 0)
          fill_cmd_from_master(&out[count++], PS2_LIVE_CMD_TRAIN, m);
      }
      for (id = 0; id < PS2_OBJECT_MASTER_LIMIT && count < max_cmds; ++id) {
        const ps2_object_master_t *m = pl->master[id];
        int dup = 0, k;
        /* master+0x42 is the availability byte that technologies toggle;
         * villager task variants (VMFIS, VMBLD, ...) stay disabled. */
        if (m == NULL || m->type != GENIE_UNIT_CREATABLE || m->f42 == 0 ||
            m->train_location != sel->master->id || m->build_time <= 0)
          continue;
        for (k = 0; k < count; ++k)
          if (out[k].master_id == m->id) {
            dup = 1;
            break;
          }
        if (!dup)
          fill_cmd_from_master(&out[count++], PS2_LIVE_CMD_TRAIN, m);
      }
    } else if (sel->state == 2 &&
               (sel->master->unit_class == 4 || sel->master->id == 83 ||
                sel->master->id == 293)) {
      static const int16_t blds[] = {70, 12, 68, 562, 87, 79};
      unsigned bi;
      for (bi = 0; bi < sizeof(blds) / sizeof(blds[0]) && count < max_cmds;
           ++bi) {
        const ps2_object_master_t *m =
            (blds[bi] < PS2_OBJECT_MASTER_LIMIT) ? pl->master[blds[bi]] : NULL;
        if (m != NULL && m->type == GENIE_UNIT_BUILDING)
          fill_cmd_from_master(&out[count++], PS2_LIVE_CMD_BUILD, m);
      }
    }
    return count;
  }

  int ps2_live_world_population(const ps2_live_world_t *w, int player) {
    int32_t i;
    int count = 0;
    if (w == NULL)
      return 0;
    for (i = 0; i < w->registry.capacity; ++i) {
      const ps2_object_t *o = w->registry.objects[i];
      if (o != NULL && o->master != NULL && o->owner != NULL &&
          o->owner->number == player && o->state <= 2 &&
          o->master->type == GENIE_UNIT_CREATABLE)
        ++count;
    }
    return count;
  }

  int ps2_live_world_train_unit(ps2_live_world_t * w, ps2_object_t * building,
                                int16_t master_id) {
    ps2_object_player_t *pl;
    const ps2_object_master_t *m;
    int i, merge;
    if (w == NULL || building == NULL || building->owner == NULL ||
        building->owner->number != w->active_player || building->state != 2 ||
        building->master == NULL ||
        building->master->type != GENIE_UNIT_BUILDING)
      return live_error("invalid training building");
    pl = building->owner;
    if (pl->master == NULL || pl->resources == NULL || pl->resource_count <= 81 ||
        master_id < 0 || (size_t)master_id >= pl->master_count)
      return live_error("invalid training player/master");
    m = pl->master[master_id];
    if (m == NULL || m->type != GENIE_UNIT_CREATABLE ||
        m->train_location != building->master->id)
      return live_error("invalid training unit/location");
    if (m->f42 == 0)
      return 0;
    if (building->f157 > building->f156 ||
        (building->f157 > 0 && building->f150 == NULL))
      return live_error("invalid production queue");
    merge = building->f157 > 0 &&
            building->f150[building->f157 - 1].id == master_id;
    if (building->f158 == UINT8_MAX ||
        (merge && building->f150[building->f157 - 1].count == INT16_MAX) ||
        (!merge && building->f150 != NULL &&
         building->f157 == building->f156))
      return 0;
    for (i = 0; i < 3; ++i)
      if (m->costs[i].mode != 0 && m->costs[i].id >= 0 &&
          ((size_t)m->costs[i].id >= pl->resource_count ||
           !isfinite(pl->resources[m->costs[i].id])))
        return live_error("invalid training resource");
    if ((float)ps2_live_world_population(w, pl->number) + pl->resources[81] +
            1.0f >
        pl->resources[32])
      return 0;
    if (!live_func_2E03F0(pl, master_id, 0, 1.0f))
      return 0;

    if (building->f150 == NULL) {
      building->f150 = calloc(16, sizeof(ps2_object_production_t));
      if (building->f150 == NULL)
        return live_error("OOM allocating production queue");
      building->f156 = 16;
    }
    for (i = 0; i < 3; ++i) {
      if (m->costs[i].mode != 0 && m->costs[i].id >= 0)
        if (ps2_func_204160(pl, m->costs[i].id, -(float)m->costs[i].amount,
                             1) < 0)
          return -1;
    }
    if (merge) {
      building->f150[building->f157 - 1].count++;
    } else {
      building->f150[building->f157].id = master_id;
      building->f150[building->f157].count = 1;
      ++building->f157;
    }
    ++building->f158;
    w->audio_events |= PS2_LIVE_AUDIO_MAKE;
    return 1;
  }

  /* Probes the footprint with a villager-sized circle against the original
   * obstruction grid (terrain, trees, mines, buildings). */
  int ps2_live_world_site_clear(ps2_live_world_t * w,
                                int16_t building_master_id, float wx,
                                float wy) {
    const ps2_object_player_t *pl;
    const ps2_object_master_t *m;
    const ps2_object_t *probe = NULL;
    float radius, hx, hy, step_x, step_y;
    int i, nx, ny, ix, iy;
    if (w == NULL || !isfinite(wx) || !isfinite(wy) ||
        w->active_player < 0 || w->active_player >= PS2_SCN_MAX_PLAYERS) {
      fprintf(stderr, "live world: invalid construction site input\n");
      return -1;
    }
    pl = &w->players[w->active_player];
    if (building_master_id < 0 ||
        (size_t)building_master_id >= pl->master_count || pl->master == NULL) {
      fprintf(stderr, "live world: invalid construction master %d\n",
              building_master_id);
      return -1;
    }
    m = pl->master[building_master_id];
    if (m == NULL || m->type != GENIE_UNIT_BUILDING ||
        !isfinite(m->size_x) || !isfinite(m->size_y) ||
        m->size_x <= 0.0f || m->size_y <= 0.0f) {
      fprintf(stderr, "live world: invalid construction footprint %d\n",
              building_master_id);
      return -1;
    }
    if (wx - m->size_x < 0.0f || wy - m->size_y < 0.0f ||
        wx + m->size_x > (float)w->map_copy.width ||
        wy + m->size_y > (float)w->map_copy.height)
      return 0;
    for (i = 0; i < pl->objects.count && probe == NULL; ++i) {
      const ps2_object_t *o = pl->objects.items[i];
      if (o != NULL && o->state <= 2 && o->master != NULL &&
          o->master->unit_class == 4 && o->master->size_x > 0.0f)
        probe = o;
    }
    if (probe == NULL)
      return 1;
    radius = probe->master->size_x;
    hx = m->size_x - radius;
    hy = m->size_y - radius;
    if (hx < 0.0f)
      hx = 0.0f;
    if (hy < 0.0f)
      hy = 0.0f;
    nx = (int)ceilf(hx / radius);
    ny = (int)ceilf(hy / radius);
    step_x = nx > 0 ? hx / (float)nx : 0.0f;
    step_y = ny > 0 ? hy / (float)ny : 0.0f;
    for (iy = -ny; iy <= ny; ++iy) {
      for (ix = -nx; ix <= nx; ++ix) {
        int rc = ps2_func_1DD7E0(probe, &w->point_query_view,
                                 wx + (float)ix * step_x,
                                 wy + (float)iy * step_y);
        if (rc < 0)
          return -1;
        if (rc == 0)
          return 0;
      }
    }
    return 1;
  }

  int ps2_live_world_place_building(
      ps2_live_world_t * w, int16_t building_master_id, float wx, float wy) {
    ps2_object_player_t *pl;
    const ps2_object_master_t *m;
    ps2_object_t *b;
    int i, ordered = 0;
    int site = ps2_live_world_site_clear(w, building_master_id, wx, wy);
    if (site < 0)
      return -1;
    pl = &w->players[w->active_player];
    m = pl->master[building_master_id];
    if (!live_func_2E03F0(pl, building_master_id, 0, 1.0f))
      return 0;
    if (site == 0)
      return -2;
    for (i = 0; i < 3; ++i)
      if (m->costs[i].mode != 0 && m->costs[i].id >= 0 &&
          (pl->resources == NULL ||
           (size_t)m->costs[i].id >= pl->resource_count ||
           !isfinite(pl->resources[m->costs[i].id])))
        return live_error("invalid construction resource");
    b = ps2_live_world_spawn_unit(w, w->active_player, building_master_id, wx,
                                  wy, 0.0f, 0);
    if (b == NULL)
      return live_error("could not allocate building");
    for (i = 0; i < 3; ++i) {
      if (m->costs[i].mode != 0 && m->costs[i].id >= 0)
        if (ps2_func_204160(pl, m->costs[i].id, -(float)m->costs[i].amount,
                             1) < 0)
          return -1;
    }
    for (i = 0; i < w->selected_count; ++i) {
      ps2_object_t *v = ps2_func_332E60(&w->registry, w->selected_ids[i]);
      if (v != NULL && v->state == 2 && v->owner == pl && v->master != NULL &&
          v->fCC != NULL &&
          (v->master->unit_class == 4 || v->master->id == 83 ||
           v->master->id == 293)) {
        if (ps2_func_13A280(v, b, -1, b->x, b->y, b->z,
                            &w->action_queue_view) >= 0)
          ++ordered;
      }
    }
    if (ordered == 0) {
      for (int16_t j = 0; j < pl->objects.count; ++j) {
        ps2_object_t *v = pl->objects.items[j];
        if (v != NULL && v->state == 2 && v->master != NULL && v->fCC != NULL &&
            (v->master->unit_class == 4 || v->master->id == 83 ||
             v->master->id == 293)) {
          (void)ps2_func_13A280(v, b, -1, b->x, b->y, b->z,
                                &w->action_queue_view);
          break;
        }
      }
    }
    w->audio_events |= PS2_LIVE_AUDIO_MAKE;
    return b->id;
  }

  int ps2_live_world_train_unit_for(ps2_live_world_t *w, int player,
                                    ps2_object_t *building,
                                    int16_t master_id) {
    int active_player;
    int rc;
    if (w == NULL || player < 0 || player >= PS2_SCN_MAX_PLAYERS)
      return -1;
    active_player = w->active_player;
    w->active_player = player;
    rc = ps2_live_world_train_unit(w, building, master_id);
    w->active_player = active_player;
    return rc;
  }

  int ps2_live_world_place_building_for(ps2_live_world_t *w, int player,
                                        int16_t building_master_id, float wx,
                                        float wy) {
    int active_player;
    int rc;
    if (w == NULL || player < 0 || player >= PS2_SCN_MAX_PLAYERS)
      return -1;
    active_player = w->active_player;
    w->active_player = player;
    rc = ps2_live_world_place_building(w, building_master_id, wx, wy);
    w->active_player = active_player;
    return rc;
  }

  int ps2_live_world_research_tech_for(ps2_live_world_t *w, int player,
                                        ps2_object_t *building,
                                        int16_t tech_id) {
    const ps2_live_tech_def_t *tech;
    ps2_object_player_t *pl;
    int i;
    if (w == NULL || player < 0 || player >= PS2_SCN_MAX_PLAYERS ||
        tech_id < 0 || tech_id >= w->tech_count || w->tech_defs == NULL ||
        w->tech_status[player] == NULL || building == NULL ||
        building->owner == NULL || building->owner->number != player ||
        building->master == NULL)
      return -1;
    tech = &w->tech_defs[tech_id];
    pl = &w->players[player];
    if (w->tech_status[player][tech_id] != 1u ||
        w->research_tech_id[player] >= 0 ||
        (tech->location >= 0 && building->master->id != tech->location))
      return 0;
    for (i = 0; i < tech->req_count && i < 6; ++i) {
      int16_t required = tech->prereqs[i];
      if (required >= 0 && required < w->tech_count &&
          w->tech_status[player][required] != 3u)
        return 0;
    }
    for (i = 0; i < 3; ++i) {
      if (tech->cost_paid[i] != 0 && tech->cost_id[i] >= 0 &&
          (size_t)tech->cost_id[i] < pl->resource_count &&
          pl->resources[tech->cost_id[i]] < (float)tech->cost_amt[i])
        return 0;
    }
    for (i = 0; i < 3; ++i) {
      if (tech->cost_paid[i] != 0 && tech->cost_id[i] >= 0)
        (void)ps2_func_204160(pl, tech->cost_id[i],
                              -(float)tech->cost_amt[i], 1);
    }
    /* This runtime has no separate per-building research action yet; make the
     * validated transaction atomic so the AI cannot queue it repeatedly. */
    w->tech_status[player][tech_id] = 3u;
    w->research_tech_id[player] = -1;
    w->research_bld_id[player] = -1;
    w->research_progress[player] = 1.0f;
    w->audio_events |= PS2_LIVE_AUDIO_MAKE;
    return 1;
  }

  int ps2_live_world_research_tech(ps2_live_world_t *w,
                                   ps2_object_t *building, int16_t tech_id) {
    if (w == NULL)
      return -1;
    return ps2_live_world_research_tech_for(w, w->active_player, building,
                                             tech_id);
  }

  int ps2_live_world_building_progress(const ps2_object_t *building,
                                       int16_t *out_unit_id, int *out_pct,
                                       int *out_queued) {
    const ps2_action_state_t *act;
    const ps2_object_master_t *m;
    int pct = 0;
    if (building == NULL || building->master == NULL ||
        building->master->type != GENIE_UNIT_BUILDING || building->f157 == 0)
      return 0;
    if (out_queued != NULL)
      *out_queued = (int)building->f158;
    if (out_unit_id != NULL)
      *out_unit_id = building->f150 != NULL ? building->f150[0].id : -1;
    if (building->f14C != NULL && building->f14C->head != NULL &&
        building->f14C->head->action != NULL && building->owner != NULL) {
      act = building->f14C->head->action;
      if (act->kind == 0x66 && act->make_f60 >= 0 &&
          (size_t)act->make_f60 < building->owner->master_count &&
          (m = building->owner->master[act->make_f60]) != NULL &&
          m->build_time > 0) {
        pct = (int)((act->make_f58 * 100.0f) / (float)m->build_time);
        if (pct < 0)
          pct = 0;
        if (pct > 100)
          pct = 100;
      }
    }
    if (out_pct != NULL)
      *out_pct = pct;
    return 1;
  }
