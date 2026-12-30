#include "ps2_live_world.h"
#include "ps2_ai_script.h"
#include "ps2_live_save.h"
#include "ps2_math.h"
#include "ps2_audio.h"
#include "ps2_random.h"
#include "ps2_triggers.h"
#include "ps2_ui.h"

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

/* Allocation failure text with what is needed to diagnose it from a photo. */
static int live_oom(const char *what, size_t bytes) {
  char message[sizeof g_live_last_error];
  snprintf(message, sizeof message, "%s (%lu bytes needed, %lu free)", what,
           (unsigned long)bytes, (unsigned long)ps2_memory_free_bytes());
  return live_error(message);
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

static int live_game_text_2FC2D0(ps2_live_world_t *w, int32_t text,
                                 int32_t player);

static int live_game_vt48(void *game, int32_t msg, int32_t num) {
  return live_game_text_2FC2D0(game, msg, num);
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

/* Owner vt+0x1AC: 197A90 in the TRIBE unit/building tables (4DC670/4DC2D0,
 * the only ones whose behavior factory 276D50 creates UnitAI states) clears
 * every action through 138D10(fCC) and, for a live object (state 2), sets
 * the master standing graphic through vt+4C; the base 4D7230 entry 13B640
 * returns 0. */
static int live_object_1AC(ps2_object_t *self) {
  ps2_live_world_t *w = world_from_object(self);
  if (w == NULL || self->master == NULL)
    return live_error("invalid object vt+1AC owner");
  if (self->master->type < 70)
    return 0;
  if (ps2_func_138D10(self->fCC, &w->action_queue_view) < 0)
    return -1;
  if (self->state == 2) {
    if (self->vtable == NULL || self->vtable->set_graphic == NULL)
      return live_error("unbound object vt+4C in 197A90");
    if (self->vtable->set_graphic(self, &w->graphic_view,
                                  self->master->standing_graphic) < 0)
      return -1;
  }
  return 1;
}

/* Shared behavior vt+5C 149E30 with the owner's real vt+1AC. */
static int live_behavior_vt5C(ps2_behavior_state_t *state, int32_t value) {
  return ps2_func_149E30(state, value, live_object_1AC);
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

/* The same slot for 365210: a trebuchet just unfolded keeps the order to
 * attack, that starts in its next turn (147A50). */
static int live_behavior_queue_1C(ps2_behavior_state_t *state, int32_t a1, int32_t a2,
                                  int32_t a3, int32_t t0, int32_t t1, int32_t t2, float f12,
                                  float f13, float f14, float f15) {
  const float pos[4] = {f12, f13, f14, f15};
  return ps2_func_147A50(state, (int16_t)a1, (int16_t)a2, (int16_t)a3, t0, t1, (int16_t)t2, pos,
                         live_behavior_vt5C);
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

static int live_ship_class(int c) {
  return c == 2 || c == 0x14 || c == 0x15 || c == 0x16 || c == 0x35;
}

int ps2_live_world_is_mobile(const ps2_object_t *o) {
  return o->master->type != GENIE_UNIT_BUILDING || o->master->unit_class == 0x33 ||
         o->master->unit_class == 0x36;
}

/* 147D80: how far a unit looks around, in tiles. */
static int32_t live_seen_radius(const ps2_object_t *o) {
  int32_t radius = ps2_func_123350(o->master->los);
  if (radius < ps2_func_123350(o->master->size_x) + 1)
    radius = ps2_func_123350(o->master->size_x) + 1;
  return radius > 15 ? 15 : radius;
}

/* Tiles between two objects as 327A30 counts them, -1 out of the radius. */
static int32_t live_seen_distance(const ps2_object_t *o, const ps2_object_t *other,
                                  int32_t radius) {
  const int32_t dx = abs(ps2_func_123350(other->x) - ps2_func_123350(o->x));
  const int32_t dy = abs(ps2_func_123350(other->y) - ps2_func_123350(o->y));
  const int32_t lo = dx < dy ? dx : dy, hi = dx < dy ? dy : dx;
  int32_t d = (int32_t)floorf(0.61f + 1.4f * (float)lo) + (hi - lo);
  if (d > radius) {
    const int32_t size = ps2_func_123350(other->master->size_x);
    d = size >= d ? 1 : d - size;
  }
  return d > radius ? -1 : d;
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
  int32_t radius, best_d = 0x7FFFFFFF;
  *result = -1;
  if (state == NULL || (self_owner = state->owner) == NULL ||
      self_owner->master == NULL || (w = world_from_object(self_owner)) == NULL)
    return 1;
  radius = live_seen_radius(self_owner);
  for (int32_t n = 0; n < w->registry.capacity; ++n) {
    ps2_object_t *obj = w->registry.objects[n];
    int32_t d;
    int reachable;
    if (obj == NULL || obj == self_owner || obj->master == NULL ||
        obj->f1C != NULL || obj->state >= 7 || obj->master->unit_class != unit_class)
      continue;
    if (max_f3A != -1 && !((int32_t)obj->f3A < max_f3A))
      continue;
    if (unit_class == 0x3A && obj->owner != self_owner->owner && obj->state == 2)
      continue;
    if ((d = live_seen_distance(self_owner, obj, radius)) < 0 || d >= best_d)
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

/* TRIBE unit/building vt+0x180 276120 (the base 4D7230 entry 13B5A0
 * returns 0). a1 == 0 keeps a head kind 0x6E action already aimed at the
 * target; a head kind 0x6E action is otherwise retargeted; else vt+0x318
 * 13AE00 picks a task (with the villager job change) and a pooled 35A210
 * action replaces the cleared list through vt+0x310 13A9D0. */
static int live_object_276120(ps2_object_t *self, int32_t id, int32_t a1) {
  ps2_live_world_t *w = world_from_object(self);
  ps2_object_t *target, *current;
  ps2_action_state_t *action;
  ps2_object_task_t *task = NULL;
  int16_t kind;
  if (w == NULL || self->master == NULL)
    return live_error("invalid 276120 owner");
  if (self->master->type < 70)
    return 0;
  if ((target = ps2_func_332E60(&w->registry, id)) == NULL)
    return 0;
  if (self->fCC == NULL)
    return live_error("missing 276120 action list");
  action = ps2_func_139720(self->fCC) ? ps2_func_139860(self->fCC) : NULL;
  if (action != NULL &&
      (action->methods == NULL || action->methods->kind_of == NULL ||
       action->methods->target_object == NULL || action->methods->retarget == NULL))
    return live_error("unbound 276120 head action vt+20/3C/54");
  if (action != NULL && a1 == 0) {
    if (action->methods->target_object(action, &current) < 0)
      return -1;
    if (current == target) {
      if (action->methods->kind_of(action, &kind) < 0)
        return -1;
      if (kind == 0x6E)
        return 1;
    }
  }
  if (action != NULL) {
    if (action->methods->kind_of(action, &kind) < 0)
      return -1;
    if (kind == 0x6E)
      return action->methods->retarget(action, target, target->x, target->y,
                                       target->z) < 0 ? -1 : 1;
  }
  if (ps2_func_13AE00(self, target, target->x, target->y,
                      &w->action_queue_view, &task) < 0)
    return -1;
  if (task == NULL)
    return 0;
  if ((action = ps2_func_366B70(&w->action_pool)) == NULL)
    return 0;
  if (ps2_func_35A210(action, self, task, target, &w->action_queue_view) < 0 ||
      ps2_func_138D10(self->fCC, &w->action_queue_view) < 0)
    return -1;
  if (self->vtable == NULL || self->vtable->queue_action == NULL)
    return live_error("unbound 276120 object vt+310");
  return self->vtable->queue_action(self, action, &w->action_queue_view) < 0 ? -1 : 1;
}

/* Behavior vt+0x68 149EE0 (2C4A80 passes a1 = 1). */
static int live_behavior_149EE0(ps2_behavior_state_t *state, int32_t id,
                                int32_t a1) {
  ps2_object_t *owner = state->owner, *obj;
  ps2_live_world_t *w = world_from_object(owner);
  int r;
  if (w == NULL)
    return live_error("invalid 149EE0 owner");
  if (a1 == 0 && state->f44[2] == 0x265)
    return 0;
  if (live_behavior_vt5C(state, 1) < 0)
    return -1;
  if ((r = live_object_276120(owner, id, a1)) != 1)
    return r < 0 ? -1 : 0;
  obj = ps2_func_332E60(&w->registry, id);
  ps2_func_1471B0(state, 0x265);
  if (obj == NULL)
    ps2_func_14BD90(state, (int16_t)id, -1, 0.0f, 0.0f, 0.0f);
  else
    ps2_func_14BD90(state, (int16_t)id,
                    obj->master != NULL ? obj->master->unit_class : -1,
                    obj->x, obj->y, obj->z);
  return 1;
}

static int live_auto_target_148050(ps2_live_world_t *w, ps2_object_t *u,
                                   const ps2_behavior_state_t *state,
                                   ps2_object_t **result);

/* Recent attackers of a unit: up to fB0 signed16 ids at fA4. */
static int16_t live_attacker_id(const ps2_behavior_state_t *state, uint32_t i) {
  int16_t id;
  memcpy(&id, (const uint8_t *)state->fA4 + (size_t)i * sizeof id, sizeof id);
  return id;
}

static int live_attacker_add(ps2_behavior_state_t *state, int16_t id) {
  if (state->fA4 == NULL) { /* 1460C0 */
    state->fA4 = state->f90;
    state->fA8 = state->fAC = 0;
    state->fB0 = 10;
  }
  for (uint32_t i = 0; i < state->fA8; ++i)
    if (live_attacker_id(state, i) == id)
      return ps2_func_26AD30(state->owner, 0x10, 1) < 0 ? -1 : 1;
  if (state->fA8 < state->fB0) {
    memcpy((uint8_t *)state->fA4 + (size_t)state->fA8 * sizeof id, &id, sizeof id);
    ++state->fA8;
  }
  return ps2_func_26AD30(state->owner, 0x10, 1) < 0 ? -1 : 1;
}

static void live_attacker_remove(ps2_behavior_state_t *state, uint32_t i) {
  uint8_t *ids = state->fA4;
  if (i >= state->fA8)
    return;
  memmove(ids + (size_t)i * 2, ids + (size_t)(i + 1) * 2,
          (size_t)(state->fA8 - i - 1) * 2);
  --state->fA8;
}

/* 1471F0: each update drops one attacker that is gone or that no longer
 * aims at the owner, and clears object flag 0x10 with the last one. */
static int live_attackers_update(ps2_live_world_t *w, ps2_behavior_state_t *state) {
  if (state->fA8 == 0)
    return ps2_func_26AD20(state->owner, 0x10) != 0 &&
           ps2_func_26AD30(state->owner, 0x10, 0) < 0 ? -1 : 1;
  for (uint32_t i = 0; i < state->fA8; ++i) {
    ps2_object_t *o = ps2_func_332E60(&w->registry, live_attacker_id(state, i));
    const ps2_behavior_slot_t *slot = o != NULL ? o->fC8 : NULL;
    if (slot == NULL || o->state > 2 || slot->state == NULL ||
        slot->state->f44[3] != (int16_t)state->owner->id) {
      live_attacker_remove(state, i);
      break;
    }
  }
  return 1;
}

/* 14B320 (behavior vt+A8): run two seconds of walking away from the recent
 * attackers. The computer players' call for help against siege weapons
 * (slot vt+158) is not ported. */
static int live_behavior_flee_14B320(ps2_live_world_t *w, ps2_behavior_state_t *state,
                                     int force) {
  ps2_object_t *o = state->owner;
  float dx = 0.0f, dy = 0.0f, distance, length, speed, x, y;
  if ((state->f2E == 2 || state->f2E == 3) && o->owner->number != 0)
    return 0;
  if (!force && state->f44[2] != -1)
    return 0;
  for (uint32_t i = 0; i < state->fA8; ++i) {
    const ps2_object_t *a = ps2_func_332E60(&w->registry, live_attacker_id(state, i));
    if (a != NULL) {
      dx += a->x - o->x;
      dy += a->y - o->y;
    }
  }
  if (ps2_func_2796A0(o, &speed) < 0)
    return -1;
  distance = speed * 2.0f;
  if (o->owner->resource_f00 == 1 && o->master->unit_class == 0x14)
    distance = 10.0f;
  length = sqrtf(dx * dx + dy * dy);
  if (length < 0.001f) {
    dx = (float)ps2_func_1AAB30() * 2.0f / 32767.0f - 1.0f;
    dy = (float)ps2_func_1AAB30() * 2.0f / 32767.0f - 1.0f;
    length = sqrtf(dx * dx + dy * dy);
    if (length < 0.001f)
      return 0;
  }
  dx = -dx / length;
  dy = -dy / length;
  x = o->x + distance * dx;
  y = o->y + distance * dy;
  if (o->owner->number != 0 && state->f2E == 1 && o->f64 == -1) {
    float gx = state->f154 - x, gy = state->f158 - y;
    if (sqrtf(gx * gx + gy * gy) > 5.0f) {
      x = state->f154 + dx * 5.0f;
      y = state->f158 + dy * 5.0f;
    }
  }
  /* 14AB30: clamp to the map and look for a free point near it. */
  for (int tries = 0;; ++tries) {
    int clear;
    if (x < 0.0f) x = 0.0f;
    if (y < 0.0f) y = 0.0f;
    if (x >= (float)w->map_copy.width) x = (float)w->map_copy.width - 1.0f;
    if (y >= (float)w->map_copy.height) y = (float)w->map_copy.height - 1.0f;
    if ((clear = ps2_func_1DD7E0(o, &w->point_query_view, x, y)) < 0)
      return -1;
    if (clear || tries == 5)
      break;
    x += (float)((ps2_func_1AAB30() & 1) ? (ps2_func_1AAB30() & 3)
                                         : -(int)(ps2_func_1AAB30() & 3));
    y += (float)((ps2_func_1AAB30() & 1) ? (ps2_func_1AAB30() & 3)
                                         : -(int)(ps2_func_1AAB30() & 3));
  }
  {
    int16_t order = state->f44[0], word = state->f44[1];
    if (ps2_func_13A280(o, NULL, -1, x, y, o->z, &w->action_queue_view) < 0)
      return -1;
    /* Only the target changes: this is not a player's move order. */
    state->f44[0] = order;
    state->f44[1] = word;
    state->f44[2] = 0x262;
  }
  return 1;
}

/* 147A50 with immediate = save = 0: queue the order in progress behind the
 * pending ones, to be resumed once the unit is idle again. */
static int live_behavior_save_order(ps2_behavior_state_t *state) {
  float pos[4] = {state->f50[0], state->f50[1], state->f50[2], state->f5C};
  if (state->f44[0] == -1 && state->f44[2] == 0x265) /* gathering on its own */
    return ps2_func_150920(state, pos, (int16_t)state->owner->id, 0x2C9,
                           state->f44[3], 0, state->f44[1]) < 0 ? -1 : 1;
  return ps2_func_147A50(state, (int16_t)state->owner->id, state->f44[0],
                         state->f44[3], 0, 0, state->f44[1], pos,
                         live_behavior_vt5C) < 0 ? -1 : 1;
}

/* Event 0x201 to the computer that owns what was hit. */
static int live_tell_attack(ps2_live_world_t *w, ps2_object_t *o, ps2_object_t *a) {
  const int p = o->owner->number;
  if (p >= 0 && p < PS2_SCN_MAX_PLAYERS && a->owner != o->owner)
    ps2_ai_script_attacked(w->ai_players[p], o, a);
  return 1;
}

/* Event 500 (hit by an attacker) of the villager handler 2C4A80. */
static int live_villager_attacked(ps2_live_world_t *w, ps2_behavior_state_t *state,
                                  ps2_object_t *a) {
  ps2_object_t *o = state->owner, *target;
  int16_t order = state->f44[0];
  uint8_t step = 0;
  if (o->owner->resource_f00 == 1) { /* its player decides (2B66B0) */
    if (w->session->rules >= PS2_RULES_SCRIPTS &&
        (live_attacker_add(state, (int16_t)a->id) < 0 || live_tell_attack(w, o, a) < 0))
      return -1;
    return 2;
  }
  if (live_attacker_add(state, (int16_t)a->id) < 0)
    return -1;
  target = ps2_func_332E60(&w->registry, state->f44[3]);
  if (ps2_func_13AF70(o, &step) < 0)
    return -1;
  if (((order == 0x2C6 || order == 0x2CD) && o->carried_amount > 0.0f) ||
      order == 700 || order == 0x2CE ||
      (order == 0x2C9 &&
       (step == 15 || (step == 12 && target != NULL && target->master != NULL &&
                       target->master->unit_class == 10 && a->owner->number == 0))))
    return 2;
  if (a->owner->number != 0) {
    if (state->f44[2] != 0x262 || o->carried_amount == 0.0f) {
      if (live_behavior_save_order(state) < 0 || live_behavior_vt5C(state, 1) < 0 ||
          live_behavior_flee_14B320(w, state, 1) < 0)
        return -1;
    }
    return 3;
  }
  /* Gaia: fight back (2C4890), a wild animal as one more prey. */
  if (order != -1 && (int16_t)a->id != state->f44[3]) {
    if (live_behavior_save_order(state) < 0)
      return -1;
    state->f44[0] = 700;
    state->f44[1] = 100;
  }
  if (a->master->unit_class == 9 || a->master->unit_class == 10 ||
      a->master->unit_class == 15) {
    if (live_behavior_149EE0(state, a->id, 1) < 0)
      return -1;
  } else if (ps2_func_13A280(o, a, -1, a->x, a->y, a->z, &w->action_queue_view) < 0)
    return -1;
  return 3;
}

/* Event 500 of the other units. Fighting back is done by the automatic
 * targets of ps2_live_world.c; what is ported here is the escape of the
 * ones that cannot: 14D2A0 with no target, 2C3A00 (kind 3), 2C8120 (kind 2),
 * 2C73F0 (kind 9) and 2C7C20 (kind 10). */
static int live_unit_attacked(ps2_live_world_t *w, ps2_behavior_state_t *state,
                              ps2_object_t *a) {
  ps2_object_t *o = state->owner, *target = NULL;
  int idle = state->f44[0] == -1 && state->f44[2] == -1 && state->f44[3] == -1;
  float speed;
  if (live_attacker_add(state, (int16_t)a->id) < 0 || live_tell_attack(w, o, a) < 0)
    return -1;
  switch (state->f2B) {
  case 2: case 9:
    if (o->owner->resource_f00 != 1 && state->f44[0] != -1)
      return 2;
    if (state->f44[2] != 0x262 &&
        (live_behavior_save_order(state) < 0 || live_behavior_vt5C(state, 1) < 0))
      return -1;
    return live_behavior_flee_14B320(w, state, 1) < 0 ? -1 : 3;
  case 3:
    return live_behavior_flee_14B320(w, state, 1) < 0 ? -1 : 3;
  case 10:
    if (state->f44[0] != -1 || (o->fCC != NULL && ps2_func_139720(o->fCC) != 0))
      return 2;
    return live_behavior_flee_14B320(w, state, 1) < 0 ? -1 : 3;
  case 4: case 5: case 6: case 7: case 8:
    if (!idle)
      return 2;
    if (ps2_func_2796A0(o, &speed) < 0)
      return -1;
    if (speed < 0.001f)
      return 2;
    if (live_auto_target_148050(w, o, state, &target) < 0)
      return -1;
    if (target != NULL)
      return 2;
    return live_behavior_flee_14B320(w, state, 1) < 0 ? -1 : 3;
  default:
    return 2;
  }
}

/* 2C6330: what a monk can convert; without `any` only with all its faith. */
static int live_monk_can_convert(const ps2_object_t *monk, const ps2_object_t *e, int any) {
  const float *has = monk->owner->resources;
  const int c = e->master->unit_class, id = e->master->id;
  const int ship = live_ship_class(c);
  if (monk->master->unit_class == 0x2B || (!any && monk->carried_amount < 100.0f) ||
      e->owner->number == 0 || has[67] <= 0.0f || c == 0x3A)
    return 0;
  if (monk->master->id == 0x35)
    return ship;
  if (ship && has[87] <= 0.0f)
    return 0;
  if (id == 0x6D || (id >= 0x26A && id <= 0x26D) || c == 0x1B || c == 0x27)
    return 0;
  if ((c == 0xD || id == 0x117 || id == 0x21E || c == 0x36 || c == 0x33 || c == 3 ||
       c == 0x34) && has[28] <= 0.0f)
    return 0;
  if (id == 0x9F || id == 0x114 || id == 0x68 || id == 0x52 || id == 0x32 || id == 199 ||
      id == 0x1AE || id == 0x275 || c == 0x1E || c == 0x3B)
    return 0;
  return (c != 0x12 && c != 0x2B) || has[27] > 0.0f;
}

/* Lists 1, 2 and 4 of 327A30: ours, allies and enemies. */
static int live_monk_side(const ps2_live_world_t *w, const ps2_object_t *monk,
                          const ps2_object_t *o) {
  const int me = monk->owner->number, p = o->owner->number;
  return p == me ? 1 : p == 0 ? 0 : w->diplomacy[me][p] == 0 ? 2
                                 : w->diplomacy[me][p] == 3 ? 4 : 3;
}

/* Where the units and buildings are while the automatic targets are chosen,
 * when nothing moves, appears or changes hands: two entries for each, in the
 * order of the registry and in that of each player's list. It only rules out
 * who is too far away; the rest is still asked to the objects, which are
 * scattered in memory. Without memory for it all of them are visited. */
typedef struct {
  int16_t index, x, y, size;
} live_place_t;

static struct {
  const ps2_live_world_t *w; /* NULL out of the scan */
  int tried;
  live_place_t *all;   /* registry order */
  live_place_t *lists; /* player lists, `first` to `first` of the next */
  int32_t count, first[PS2_SCN_MAX_PLAYERS + 1];
} live_places;

static int live_place_of(const ps2_object_t *o, int32_t index, live_place_t *out) {
  const int32_t x = ps2_func_123350(o->x), y = ps2_func_123350(o->y);
  const float size = ceilf(o->master->size_x);
  if (x < -1000 || x > 1000 || y < -1000 || y > 1000 || !(size >= 0.0f && size < 1000.0f))
    return -1;
  *out = (live_place_t){(int16_t)index, (int16_t)x, (int16_t)y, (int16_t)size};
  return 1;
}

static void live_places_end(void) {
  free(live_places.all);
  memset(&live_places, 0, sizeof live_places);
}

static void live_places_begin(const ps2_live_world_t *w) {
  live_places_end();
  live_places.w = w;
}

static int live_places_ready(const ps2_live_world_t *w) {
  int32_t total = 0, n = 0;
  if (live_places.w != w)
    return 0;
  if (live_places.tried)
    return live_places.all != NULL;
  live_places.tried = 1;
  for (int32_t i = 0; i < w->registry.capacity; ++i) {
    const ps2_object_t *o = w->registry.objects[i];
    total += o != NULL && o->master != NULL && o->master->type >= 70;
  }
  for (size_t p = 0; p < w->registry.player_count; ++p)
    n += w->players[p].objects.count;
  if (total + n == 0 ||
      (live_places.all = malloc((size_t)(total + n) * sizeof *live_places.all)) == NULL)
    return 0;
  live_places.lists = live_places.all + total;
  for (int32_t i = 0; i < w->registry.capacity; ++i) {
    const ps2_object_t *o = w->registry.objects[i];
    if (o == NULL || o->master == NULL || o->master->type < 70 || o->owner == NULL ||
        o->f1C != NULL || o->state >= 3)
      continue;
    if (live_place_of(o, i, &live_places.all[live_places.count++]) < 0)
      goto failed;
  }
  n = 0;
  for (size_t p = 0; p < PS2_SCN_MAX_PLAYERS; ++p) {
    const ps2_object_list_t *list = &w->players[p].objects;
    live_places.first[p] = n;
    if (p >= w->registry.player_count)
      continue;
    for (int32_t i = 0; i < list->count; ++i) {
      const ps2_object_t *e = list->items[i];
      if (e == NULL || e->master == NULL || e->owner == NULL || e->state > 2 ||
          e->f1C != NULL ||
          (e->fC8 == NULL && e->master->type != GENIE_UNIT_BUILDING) ||
          (e->master->type != GENIE_UNIT_CREATABLE &&
           e->master->type != GENIE_UNIT_BUILDING))
        continue;
      if (live_place_of(e, i, &live_places.lists[n++]) < 0)
        goto failed;
    }
  }
  live_places.first[PS2_SCN_MAX_PLAYERS] = n;
  return 1;
failed:
  free(live_places.all);
  live_places.all = NULL;
  return 0;
}

/* More than `reach` tiles away along one axis. */
static inline int live_place_far(const live_place_t *at, int32_t x, int32_t y,
                                 int32_t reach) {
  const int32_t dx = at->x - x, dy = at->y - y;
  return dx > reach || -dx > reach || dy > reach || -dy > reach;
}

/* What a monk sees: number `*n` of the registry on, NULL at the end. */
static ps2_object_t *live_monk_sees(ps2_live_world_t *w, ps2_object_t *monk, int32_t *n,
                                    int32_t *distance) {
  const int32_t radius = live_seen_radius(monk);
  const int places = live_places_ready(w);
  const int32_t end = places ? live_places.count : w->registry.capacity;
  const int32_t x = ps2_func_123350(monk->x), y = ps2_func_123350(monk->y);
  while (*n < end) {
    const int32_t at = (*n)++;
    ps2_object_t *o;
    /* live_seen_distance is never less than the longer side. */
    if (places && live_place_far(&live_places.all[at], x, y,
                                 radius + live_places.all[at].size))
      continue;
    o = w->registry.objects[places ? live_places.all[at].index : at];
    if (o == NULL || o == monk || o->master == NULL || o->owner == NULL ||
        o->f1C != NULL || o->master->type < 70 || o->state >= 3 ||
        (*distance = live_seen_distance(monk, o, radius)) < 0)
      continue;
    if (w->visibility[monk->owner->number] != NULL &&
        ps2_func_1378C0(w->visibility[monk->owner->number], ps2_func_123350(o->x),
                        ps2_func_123350(o->y)) != 0x0F)
      continue;
    return o;
  }
  return NULL;
}

/* 2C67A0: the wounded unit to heal, ours before those of the allies. */
static int live_monk_wounded(ps2_live_world_t *w, ps2_object_t *monk, float range,
                             ps2_object_t **result) {
  *result = NULL;
  for (int side = 1; side <= 2 && *result == NULL; ++side) {
    ps2_object_t *o;
    float best = 0.0f;
    int32_t n = 0, distance;
    while ((o = live_monk_sees(w, monk, &n, &distance)) != NULL) {
      const int c = o->master->unit_class;
      const float most = (float)o->master->hitpoints;
      float score;
      int reachable;
      if (live_monk_side(w, monk, o) != side || (float)distance > range ||
          c == 0x31 || c == 0x27 || c == 0x1B || c == 0x34 || c == 0x37 || c == 0x33 ||
          c == 0x36 || c == 0xD || c == 3 || live_ship_class(c) || !(o->hitpoints < most))
        continue;
      if ((reachable = live_target_reachable(w, monk, o)) < 0)
        return -1;
      score = distance > 0 ? most - o->hitpoints / (float)distance : -FLT_MAX;
      if (reachable && (*result == NULL || score < best)) {
        *result = o;
        best = score;
      }
    }
  }
  return 1;
}

/* 2C6AE0: the enemy that a computer player's monk converts next. */
static ps2_object_t *live_monk_convert_next(ps2_live_world_t *w, ps2_object_t *monk) {
  ps2_object_t *o, *result = NULL;
  float best = 0.0f;
  int32_t n = 0, distance;
  while ((o = live_monk_sees(w, monk, &n, &distance)) != NULL) {
    float score, away = distance < 1 ? 1.0f : (float)distance;
    if (live_monk_side(w, monk, o) != 4 || !live_monk_can_convert(monk, o, 0))
      continue;
    if (o->master->id == 0x1C0 || o->master->id == 0x222)
      away = away + 4.0f;
    score = (float)o->master->hitpoints / away;
    if (result == NULL || best < score) {
      result = o;
      best = score;
    }
  }
  return result;
}

static int live_behavior_attack_14D170(ps2_live_world_t *w, ps2_behavior_state_t *state,
                                       ps2_object_t *target);
static int live_can_occupy_12C(const ps2_object_t *self,
                               const ps2_object_point_query_view_t *view, float x, float y);
static int live_target_vt17C(ps2_object_t *s, int32_t target, int32_t mode,
                             float x, float y, float z, float f15);

/* 14AB30: walk to a free point at most a few tiles away from the asked one. */
static int live_behavior_walk_14AB30(ps2_live_world_t *w, ps2_behavior_state_t *state,
                                     float x, float y) {
  ps2_object_t *o = state->owner;
  float at[2] = {x, y};
  int tries, ok = 0;
  for (tries = 0;; ++tries) {
    for (int k = 0; k < 2; ++k) {
      const float limit = (float)(k == 0 ? w->map_copy.width : w->map_copy.height);
      at[k] = at[k] < 0.0f ? 0.0f : limit <= at[k] ? limit - 1.0f : at[k];
    }
    if (tries == 5)
      return 0;
    if ((ok = live_can_occupy_12C(o, &w->point_query_view, at[0], at[1])) < 0)
      return -1;
    if (ok == 1)
      break;
    for (int k = 0; k < 2; ++k) {
      const int add = ps2_func_1AAB30() & 1;
      const float by = (float)(ps2_func_1AAB30() & 3);
      at[k] = add ? at[k] + by : at[k] - by;
    }
  }
  if (live_target_vt17C(o, 1, 0, at[0], at[1], o->z, 0.0f) < 0)
    return -1;
  ps2_func_1471B0(state, 0x262);
  return ps2_func_14BD20(state, -1, at[0], at[1], o->z) < 0 ? -1 : 1;
}

/* 2C6F60, a monk with nothing to do: it heals who is near. Those of the
 * computer players have already looked for somebody to convert, and keep
 * away from the enemy. */
static int live_monk_idle_2C6F60(ps2_live_world_t *w, ps2_behavior_state_t *state) {
  ps2_object_t *monk = state->owner, *o, *near = NULL, *hurt;
  int32_t n = 0, distance, closest = 0;
  int computer = monk->owner->resource_f00 == 1, enemies = 0, roll = 0;
  float dx, dy, length, away;
  if (monk->master->unit_class == 0x2B)
    return 0;
  if (computer) {
    while ((o = live_monk_sees(w, monk, &n, &distance)) != NULL) {
      if (live_monk_side(w, monk, o) != 4)
        continue;
      ++enemies;
      if (o->f3A < 2 && (near == NULL || distance < closest)) {
        near = o;
        closest = distance;
      }
    }
    if (enemies > 0)
      roll = (int)ps2_func_1AAB30() % (enemies << 1);
  }
  if (enemies == 0 || enemies < roll) {
    if (live_monk_wounded(w, monk, computer ? monk->master->los : 5.0f, &hurt) < 0)
      return -1;
    if (hurt != NULL)
      return live_behavior_attack_14D170(w, state, hurt);
  }
  if (near == NULL)
    return 0;
  dx = near->x - monk->x;
  dy = near->y - monk->y;
  length = sqrtf(dy * dy + dx * dx);
  away = monk->master->fF8 - length;
  if (away <= 0.0f || length <= 0.0f)
    return 0;
  return live_behavior_walk_14AB30(w, state, monk->x + away * (-dx / length),
                                   monk->y + away * (-dy / length));
}

/* 2C6CE0, events of a monk: the end of what it was doing. */
static int live_monk_event_2C6CE0(ps2_live_world_t *w, ps2_behavior_state_t *state,
                                  int event) {
  ps2_object_t *o;
  int keep = 0;
  if (event == 0x1FC) {
    o = ps2_func_332E60(&w->registry, state->f44[3]);
    if (o != NULL && w->visibility[state->owner->owner->number] != NULL &&
        ps2_func_1378C0(w->visibility[state->owner->owner->number],
                        ps2_func_123350(o->x), ps2_func_123350(o->y)) == 0x0F)
      return 2;
    keep = 1;
  } else if (state->f44[2] == 0x25C) {
    if (state->owner->owner->resource_f00 == 0)
      keep = 1;
    else if ((o = live_monk_convert_next(w, state->owner)) != NULL)
      return live_behavior_attack_14D170(w, state, o) < 0 ? -1 : 3;
  }
  ps2_func_14BCE0(state);
  return live_behavior_vt5C(state, keep) < 0 ? -1 : 2;
}

/* Port of the villager (f2B == 1) UnitAI event handler 2C4A80, event 0x202
 * (gather search, 2C5340) with task 0x265: pick the nearest resource of the
 * same class and retarget; of event 500 for every kind; and of the end of
 * the fight or walk that event 500 started. Other events/tasks (2C557C...)
 * are not ported and leave the record unhandled (0). */
static int live_behavior_event_2C4A80(ps2_behavior_state_t *state,
                                      const ps2_behavior_record_t *rec) {
  int16_t event, s2;
  int32_t value1, value2, category = -1, id = -1, r;
  ps2_behavior_slot_t head;
  memcpy(&event, rec->payload + 2, sizeof event);
  memcpy(&value1, rec->payload + 10, sizeof value1);
  memcpy(&value2, rec->payload + 14, sizeof value2);
  if (event == 500) {
    ps2_live_world_t *w = world_from_object(state->owner);
    ps2_object_t *a = ps2_func_332E60(&w->registry, rec->id);
    if (value1 < 1)
      return 4;
    if (a == NULL || a->master == NULL || a->owner == NULL ||
        a->master->type == GENIE_UNIT_PROJECTILE ||
        state->owner->owner == NULL || state->owner->f1C != NULL ||
        !ps2_live_world_is_mobile(state->owner) ||
        a->owner == state->owner->owner)
      return 2;
    return state->f2B == 1 ? live_villager_attacked(w, state, a)
                           : live_unit_attacked(w, state, a);
  }
  if (state->f2B == 5 &&
      (event == 0x1FC || event == 0x202 || event == 0x1FB || event == 0x1F9))
    return live_monk_event_2C6CE0(world_from_object(state->owner), state, event);
  if (state->f2B == 1 && state->f44[2] == 0x26A && (event == 0x1F9 || event == 0x1FA)) {
    int32_t done; /* a repair */
    memcpy(&done, rec->payload + 6, sizeof done);
    if (done != 0x26A)
      return 2;
    ps2_func_14BCE0(state);
    return live_behavior_vt5C(state, 1) < 0 ? -1 : 2;
  }
  if (event == 0x1FA && state->f44[2] == 0x277 && state->f44[0] == 0x277 + 100) {
    int32_t done; /* 14D2A0: folded */
    memcpy(&done, rec->payload + 6, sizeof done);
    if (done == 0x277) {
      ps2_func_14BCE0(state);
      return live_behavior_vt5C(state, 1) < 0 ? -1 : 2;
    }
  }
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
    if ((r = live_behavior_149EE0(state, id, 1)) < 0)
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

/* 14CAC0 for the orders that attacked units save and resume (attack, build,
 * repair, gather, garrison, move): the shared handler only knows the ones
 * without a target. 1 when the unit has something to do again. */
static int live_behavior_resume(ps2_behavior_state_t *state, const uint8_t *record,
                                int32_t index) {
  ps2_live_world_t *w = world_from_object(state->owner);
  ps2_object_t *target;
  int16_t order, word, id;
  float x, y;
  int started = 0;
  memcpy(&order, record + 2, 2);
  memcpy(&word, record + 4, 2);
  memcpy(&id, record + 6, 2);
  memcpy(&x, record + 8, 4);
  memcpy(&y, record + 12, 4);
  if (order != 0x2C9 && order != 0x2C6 && order != 0x2BC && order != 0x2BE &&
      order != 0x2BF && order != 0x2C0 && order != 0x2C5 && order != 0x2CA &&
      order != 0x2CD && order != 0x2CE && order != 0x2C1)
    return ps2_func_14CAC0(state, state->f3C + index, index, live_behavior_vt5C) < 0
               ? -1 : 0;
  target = id != -1 ? ps2_func_332E60(&w->registry, id) : NULL;
  if (target != NULL && (target->state > 6 || target->f1C != NULL))
    target = NULL;
  for (int32_t i = index; i < state->f31 - 1; ++i)
    memcpy(state->f3C[i], state->f3C[i + 1], sizeof state->f3C[i]);
  --state->f31;
  if (order == 0x2C9) {
    if (target != NULL && (started = live_behavior_149EE0(state, id, 1)) < 0)
      return -1;
  } else if (target != NULL || (id == -1 && x >= 0.0f && y >= 0.0f)) {
    if (ps2_func_13A280(state->owner, target, -1, target != NULL ? target->x : x,
                        target != NULL ? target->y : y, state->owner->z,
                        &w->action_queue_view) < 0)
      return -1;
    started = 1;
  }
  if (started) {
    state->f44[0] = order;
    state->f44[1] = word;
    if (order == 0x2C1) /* a computer's explorer: ps2_ai_units.c follows the task */
      state->f44[2] = 0x25D;
  }
  return started;
}

/* 310960: what 100 units are worth when nobody has traded. */
static const float live_market_base[3] = {1.0f, 1.0f, 1.3f};

static int live_target_vt17C(ps2_object_t *s, int32_t target, int32_t mode,
                             float x, float y, float z, float f15);
static int live_resume_patrol(ps2_live_world_t *w, ps2_object_t *o,
                              ps2_behavior_state_t *state);

/* 14C880: go back to the place the unit holds, when it is not there. */
static int live_behavior_return_14C880(ps2_behavior_state_t *state) {
  ps2_object_t *o = state->owner;
  float distance, speed;
  if (ps2_func_269190(o, state->f154, state->f158, o->z, &distance) < 0 ||
      ps2_func_2796A0(o, &speed) < 0)
    return -1;
  if (distance <= 1.0f || speed <= 0.0f || o->fCC == NULL)
    return 0;
  if (live_target_vt17C(o, 0, 1, state->f154, state->f158, o->z, 0.0f) < 0)
    return -1;
  ps2_func_1471B0(state, 0x262);
  return 1;
}

/* 14A980 (behavior vt+98) with object vt+178 197020: walk up to an object. */
static int live_behavior_walk_14A980(ps2_live_world_t *w, ps2_behavior_state_t *state,
                                     ps2_object_t *target, float range) {
  ps2_object_t *o = state->owner;
  ps2_action_state_t *action;
  const ps2_graphic_t *graphic = o->master->secondary_walking_graphic;
  if (graphic == NULL)
    graphic = o->master->walking_graphic;
  if ((action = ps2_func_366B70(&w->action_pool)) == NULL)
    return 0;
  if (ps2_func_34FB10(action, o, target, graphic, range, &w->action_queue_view) < 0 ||
      ps2_func_138D10(o->fCC, &w->action_queue_view) < 0 ||
      o->vtable->queue_action(o, action, &w->action_queue_view) < 0)
    return -1;
  ps2_func_1471B0(state, 0x262);
  return ps2_func_14BD20(state, (int16_t)target->id, target->x, target->y, target->z) < 0
             ? -1 : 1;
}

static int live_behavior_attack_14D170(ps2_live_world_t *w, ps2_behavior_state_t *state,
                                       ps2_object_t *target) {
  int16_t order = state->f44[0];
  if (ps2_func_13A280(state->owner, target, -1, target->x, target->y, target->z,
                      &w->action_queue_view) < 0)
    return -1;
  /* Fighting on its own is no order, except for the one that guards. */
  state->f44[0] = order == 0x2BD ? order : -1;
  return 1;
}

static int live_behavior_drop_order(ps2_behavior_state_t *state) {
  state->f44[5] = -1;
  ps2_func_14BCE0(state);
  if (live_behavior_vt5C(state, 1) < 0)
    return -1;
  state->f44[0] = -1;
  return 1;
}

/* Order 0x2BD of 14F7D0: stay near the guarded object, and fight whoever
 * attacks it. The search for other targets is left to the automatic ones. */
static int live_behavior_guard(ps2_live_world_t *w, ps2_behavior_state_t *state) {
  ps2_object_t *o = state->owner, *kept = ps2_func_332E60(&w->registry, state->f44[5]);
  ps2_behavior_slot_t *slot;
  ps2_action_state_t *action;
  float distance;
  if (kept == NULL || kept->owner == NULL || kept->state > 2 ||
      w->diplomacy[o->owner->number][kept->owner->number] != 0)
    return live_behavior_drop_order(state);
  action = o->fCC != NULL ? ps2_func_139860(o->fCC) : NULL;
  if (state->f44[2] == 600 ||
      (state->f44[2] == 0x262 && action != NULL && action->target == kept))
    return 1;
  state->f50[0] = kept->x;
  state->f50[1] = kept->y;
  state->f50[2] = kept->z;
  if (ps2_func_2690D0(o, kept, &distance) < 0)
    return -1;
  if (distance > state->f5C + 1.0f)
    return live_behavior_walk_14A980(w, state, kept, state->f5C) < 0 ? -1 : 1;
  slot = kept->fC8;
  if (slot != NULL && slot->state != NULL) { /* 150440 */
    ps2_object_t *nearest = NULL;
    float best = 0.0f;
    for (uint32_t i = 0; i < slot->state->fA8; ++i) {
      ps2_object_t *a = ps2_func_332E60(&w->registry, live_attacker_id(slot->state, i));
      if (a == NULL || a->state > 2 || a->owner == NULL || a->owner == o->owner)
        continue;
      if (ps2_func_2690D0(o, a, &distance) < 0)
        return -1;
      if (nearest == NULL || distance < best) {
        nearest = a;
        best = distance;
      }
    }
    if (nearest != NULL)
      return live_behavior_attack_14D170(w, state, nearest);
  }
  return 1;
}

/* Order 0x2C8 of 14F7D0. As in the original the order ends once the unit has
 * caught up with the other one, or loses sight of it. */
static int live_behavior_follow(ps2_live_world_t *w, ps2_behavior_state_t *state) {
  ps2_object_t *o = state->owner, *led = ps2_func_332E60(&w->registry, state->f44[3]);
  float distance;
  int p = o->owner->number, seen;
  if (led == NULL || led->state > 2 || led->f1C != NULL)
    return live_behavior_drop_order(state);
  if (w->visibility[p] != NULL) {
    if ((seen = ps2_func_1378C0(w->visibility[p], ps2_func_123350(led->x),
                                ps2_func_123350(led->y))) < 0)
      return -1;
    if (seen != 0x0F)
      return live_behavior_drop_order(state);
  }
  if (fabsf(led->x - state->f50[0]) <= 1.0f && fabsf(led->y - state->f50[1]) <= 1.0f)
    return 1;
  state->f50[0] = led->x;
  state->f50[1] = led->y;
  state->f50[2] = led->z;
  if (ps2_func_2690D0(o, led, &distance) < 0)
    return -1;
  return distance > state->f5C &&
         live_behavior_walk_14A980(w, state, led, state->f5C) < 0 ? -1 : 1;
}

/* 315320: from a point to a segment, over the ground. */
static int live_segment_315320(const float p[3], const float a[3],
                               const float b[3], float *distance) {
  float dx = b[0] - a[0], dy = b[2] - a[2], length = dx * dx + dy * dy, t = 0.0f;
  if (length > 0.0f) {
    t = ((p[0] - a[0]) * dx + (p[2] - a[2]) * dy) / length;
    t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
  }
  dx = p[0] - a[0] - t * dx;
  dy = p[2] - a[2] - t * dy;
  *distance = sqrtf(dx * dx + dy * dy);
  return 1;
}

/* 1FD910: how far a point is from a route. */
static int live_route_distance_1FD910(const ps2_path_node_t *node, const ps2_object_t *o,
                                      float *out) {
  const float p[3] = {o->x, o->z, o->y};
  float a[3], b[3], distance;
  *out = 1e9f;
  for (int i = 0; i + 1 < (int8_t)node->f20; ++i) {
    if (ps2_func_1FD4E0(a, node, i) < 0 || ps2_func_1FD4E0(b, node, i + 1) < 0 ||
        live_segment_315320(p, a, b, &distance) < 0)
      return -1;
    if (distance < *out)
      *out = distance;
  }
  return 1;
}

/* 14F7D0 (behavior vt+E4), every update: orders to guard and to follow, and
 * how far a unit may go on its own in the defensive (1) and stand ground (2)
 * stances. The change to a better target while fighting is not ported. */
static int live_behavior_14F7D0(ps2_live_world_t *w, ps2_behavior_state_t *state) {
  ps2_object_t *o = state->owner;
  const float limit = state->f2E == 1 ? 5.0f : 0.5f;
  const ps2_action_state_t *action;
  float distance;
  if (o->owner == NULL || o->master == NULL || o->master->type != GENIE_UNIT_CREATABLE ||
      o->state != 2 || o->f1C != NULL || o->fCC == NULL)
    return 1;
  if (state->f44[0] == 0x2BD && live_behavior_guard(w, state) < 0)
    return -1;
  if (state->f44[0] == 0x2C8 && live_behavior_follow(w, state) < 0)
    return -1;
  if ((state->f2E != 1 && state->f2E != 2) || state->f44[0] != -1 ||
      state->f44[2] == 0x263 || o->owner->number == 0 || o->f64 != -1)
    return 1;
  if (state->f164 != NULL) {
    if (live_route_distance_1FD910(state->f164, o, &distance) < 0)
      return -1;
    if (distance <= limit)
      return 1;
    if (live_behavior_vt5C(state, 1) < 0)
      return -1;
    ps2_func_14BCE0(state);
    return live_resume_patrol(w, o, state) < 0 ? -1 : 1;
  }
  if (ps2_func_269190(o, state->f154, state->f158, o->z, &distance) < 0)
    return -1;
  if (distance <= limit)
    return 1;
  /* The original starts this walk again at every update; same result. */
  action = ps2_func_139860(o->fCC);
  if (state->f44[2] == 0x262 && action != NULL && action->target == NULL &&
      action->x == state->f154 && action->y == state->f158)
    return 1;
  if (live_behavior_vt5C(state, 1) < 0)
    return -1;
  ps2_func_14BCE0(state);
  return live_behavior_return_14C880(state) < 0 ? -1 : 1;
}

/* Event loop and pending-order drain of UnitAI update 1471F0. The remaining
 * pre/post task bookkeeping (vt+0x38, vt+0xE0, vt+0x9C, 151120/1511A0 ...)
 * is not ported. */
static int live_behavior_1471F0(ps2_behavior_state_t *state, uint32_t time) {
  int event_result = 2;
  int active_action;
  if (state == NULL || state->owner == NULL)
    return -1;
  if (state->owner->state >= 3)
    return 0;
  if (state->f31 != 0 && state->f3C == NULL)
    return live_error("invalid UnitAI pending order queue");
  active_action = state->owner->fCC != NULL &&
                  ps2_func_139720(state->owner->fCC) != 0;
  if (state->owner->master != NULL &&
      state->owner->master->type == GENIE_UNIT_BUILDING)
    active_action |= state->owner->f14C != NULL &&
                     ps2_func_139720(state->owner->f14C) != 0;
  if (live_attackers_update(world_from_object(state->owner), state) < 0)
    return -1;
  if (state->f44[0] != -1) { /* what it was told to do says where it stays */
    state->f154 = state->owner->x;
    state->f158 = state->owner->y;
  }
  for (int32_t i = 0; i < state->f32; ++i) {
    event_result = live_behavior_event_2C4A80(state, &state->f40[i]);
    if (event_result < 0)
      return -1;
    if (event_result == 4)
      return ps2_func_150F50(state, time, live_behavior_vt5C) < 0 ? -1 : 0;
    if (event_result == 3 || event_result == 0xD)
      break;
  }
  if (ps2_func_150F50(state, time, live_behavior_vt5C) < 0)
    return -1;
  if (!active_action) {
    /* 151120/1511A0: a target or order that lives in an action ends with it. */
    int16_t t = state->f44[2], o = state->f44[0];
    if (t == 0x269 || t == 600 || t == 0x262 || t == 0x265 || t == 0x261 ||
        t == 0x26C || t == 0x26B)
      state->f44[2] = -1;
    if (o == 0x269 || o == 700 || o == 0x2C6 || o == 0x2C9 || o == 0x2C5 ||
        o == 0x2D0 || o == 0x2CF) {
      ps2_func_14BCE0(state);
      state->f44[0] = -1;
    }
    if (state->f44[2] == -1 && state->f44[3] != -1)
      ps2_func_14BCE0(state);
  }
  if (!active_action && state->f44[2] == -1 && event_result != 0xD) {
    for (int32_t i = 0; i < state->f31;) {
      uint8_t before = state->f31;
      int started = live_behavior_resume(state, state->f3C[i], i);
      if (started < 0)
        return -1;
      if (started)
        break;
      if (state->f31 == before)
        ++i;
    }
  }
  return live_behavior_14F7D0(world_from_object(state->owner), state);
}

/* What the owner of the unit sees of a tile, as 1378C0. */
static int live_14BDC0(ps2_behavior_state_t *state, struct ps2_visibility *vis,
                       int32_t x, int32_t y) {
  (void)state;
  return ps2_func_1378C0(vis, x, y);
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
      self->master->type == GENIE_UNIT_BUILDING) {
    if (ps2_func_26AD20(self, 0x4000) == 0)
      rect = 1;
    return ps2_func_26DA20(self, player, rect, range, mode);
  }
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

/* Shots of a player with ballistics aim ahead of the target: 13B3E0 is how
 * far it moved in its last step (1DD700) and 13B380 where it is heading. */
static int live_step_13B3E0(ps2_object_t *self, float *step) {
  memcpy(step, &self->f68, sizeof *step);
  return 1;
}

static int live_heading_13B380(ps2_object_t *self, float *angle) {
  *angle = self->f7C;
  return 1;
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

static int live_detach_annexes(ps2_object_t *self);

static void live_destroy_14(ps2_object_t *self, int mode) {
  ps2_live_world_t *w = world_from_object(self);
  (void)mode;
  if (w != NULL && self != NULL) {
    if (live_detach_annexes(self) < 0)
      return;
    (void)ps2_func_2637C0(self, &w->destruction_view);
  }
}

static void live_recycle_398(ps2_object_t *self) {
  ps2_live_world_t *w = world_from_object(self);
  if (w != NULL && self != NULL)
    (void)ps2_func_367470(&w->object_pool, self);
}

/* 139B20/26B710: return the pooled slot through 3669F0, then run the list's
 * vt+2C (138AB0) and clear the owner's pointer. */
static int live_release_action_list(ps2_live_world_t *w,
                                    ps2_object_action_list_t **list) {
  if (*list == NULL)
    return 1;
  if (ps2_func_3669F0(&w->action_lists, *list) < 0 ||
      ps2_func_138AB0(*list, &w->action_queue_view) < 0)
    return -1;
  *list = NULL;
  return 1;
}

static int live_retire_object(ps2_object_t *self) {
  ps2_live_world_t *w = world_from_object(self);
  if (w == NULL || self->pool_type == 0 ||
      (self->pool_type == 0x3C && self->fCC == NULL))
    return live_error("missing object retirement world/type/action list");
  if (self->pool_type == 0x50) {
    /* 26B710: unlink annexes and parent, then release the three building
     * lists and the production array. */
    for (unsigned i = 0; i < 4; ++i)
      if (self->child[i] != NULL) {
        self->child[i]->f130 = NULL;
        self->child[i] = NULL;
      }
    if (self->f130 != NULL) {
      for (unsigned i = 0; i < 4; ++i)
        if (self->f130->child[i] == self) {
          self->f130->child[i] = NULL;
          break;
        }
      self->f130 = NULL;
    }
    if (self->owner != NULL && self->owner->footprints != NULL &&
        ps2_func_1ECD00(self->owner->footprints, self) < 0)
      return -1;
    if (live_release_action_list(w, &self->f128) < 0 ||
        live_release_action_list(w, &self->f12C) < 0 ||
        live_release_action_list(w, &self->f14C) < 0)
      return -1;
    free(self->f150);
    self->f150 = NULL;
  }
  if (live_release_action_list(w, &self->fCC) < 0)
    return -1;
  if (self->fC8 != NULL) {
    if (ps2_func_2C2DC0(&w->behavior_pool, self->fC8, &w->path_pools,
                        &w->behavior_points) < 0)
      return -1;
    self->fC8 = NULL;
  }
  /* 272DD0, the type-70 destructor, undoes the r37/r40 count from 272E80. */
  if (self->master != NULL && self->master->type >= 70 &&
      ps2_func_272A90(self, -1.0f) < 0)
    return -1;
  /* The live sprite list is pooled, whereas the base destructor frees it. */
  if (ps2_func_1820F0(self->sprites, &w->sprite_nodes, 0) < 0)
    return -1;
  self->sprites = NULL;
  if (ps2_func_2637C0(self, &w->destruction_view) < 0)
    return -1;
  /* 2637C0 leaves out what has no height; older games did record it. */
  if (self->obstruction != NULL) {
    if (ps2_func_1EE780(w->obs_view, self->obstruction) < 0)
      return -1;
    self->obstruction = NULL;
  }
  if (ps2_object_pool_release_destroyed(&w->object_pool, self) < 0)
    return -1;
  memset(self, 0, sizeof(*self));
  return 1;
}

static int live_leave_group(ps2_object_t *self) { /* vt+23C */
  ps2_live_world_t *w = world_from_object(self);
  if (self == NULL || self->pool_type < 0x1E)
    return ps2_func_1520A0(self);
  return w == NULL ? -1 : ps2_func_1DFC00(self, &w->path_world_view);
}

/* +EC marks a permanent group; nothing in the original makes one. */
static int live_group_fEC(const ps2_group_t *group, uint32_t *result) {
  (void)group;
  *result = 0;
  return 1;
}

/* Games saved before there were groups go on without them. */
static int live_has_groups(const ps2_live_world_t *w) {
  return w->session->rules >= PS2_RULES_GROUPS;
}

/* What every order to a single unit does first. */
static int live_leave(ps2_live_world_t *w, ps2_object_t *o) {
  return ps2_group_leave(&w->group_view, o);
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

static int live_detach_annexes(ps2_object_t *self) {
  if (self != NULL && self->master != NULL &&
      self->master->type == GENIE_UNIT_BUILDING) {
    if (self->f130 != NULL) {
      for (unsigned i = 0; i < 4; ++i)
        if (self->f130->child[i] == self)
          self->f130->child[i] = NULL;
      self->f130 = NULL;
    }
    for (unsigned i = 0; i < 4; ++i) {
      ps2_object_t *child = self->child[i];
      if (child == NULL)
        continue;
      if (child->vtable == NULL || child->vtable->set_state == NULL ||
          child->vtable->set_state(child, 7) < 0)
        return live_error("could not retire building annex");
      child->f130 = NULL;
      self->child[i] = NULL;
    }
  }
  return 1;
}

static int live_delete_object_08(ps2_object_t *self,
                                 const ps2_object_destruction_view_t *view,
                                 int32_t mode) {
  if (live_detach_annexes(self) < 0)
    return -1;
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

static int live_building_research(ps2_live_world_t *w, ps2_object_t *building,
                                   int grant) {
  int player;
  int16_t tech = building->master->f176;
  if (tech < 0)
    return 0;
  player = building->owner->number;
  if (player < 0 || player >= PS2_SCN_MAX_PLAYERS ||
      w->native_tech_states[player] == NULL)
    return live_error("missing building completion research view");
  if (!grant) {
    for (int i = 0; i < w->registry.capacity; ++i) {
      const ps2_object_t *other = w->registry.objects[i];
      if (other != NULL && other->owner == building->owner &&
          other->master != NULL && other->master->id == building->master->id &&
          other->state >= 1 && other->state <= 2)
        return 0;
    }
    return ps2_func_2D3430(&w->native_tech_views[player], tech);
  }
  return ps2_func_2D34A0(&w->native_tech_views[player], tech);
}

static int live_built_notice(ps2_object_t *self);

static int live_set_state_70(ps2_object_t *self, int32_t state) {
  int revoke = self != NULL && self->master != NULL &&
               self->master->type == GENIE_UNIT_BUILDING &&
               self->state == 2 && (uint8_t)state == 3;
  const int built = self != NULL && self->master != NULL &&
                    self->master->type == GENIE_UNIT_BUILDING &&
                    self->state == 0 && (uint8_t)state == 2;
  if (built) {
    ps2_live_world_t *w = world_from_object(self);
    if (w == NULL)
      return live_error("missing building completion world");
    /* Native 26C734: vt+0x388 adds mode>=4 storage on completion. */
    if (ps2_func_26C2D0(self) < 0)
      return -1;
    /* Native 26C7A4, within the still-partial building state adapter. */
    if (live_set_graphic(self, &w->graphic_view,
                         self->master->standing_graphic) < 0)
      return -1;
    if (ps2_func_26AD20(self, 0x4000) == 0) {
      if (live_remove_vision(self, self->owner, 1, -1, 0) < 0)
        return -1;
      ps2_func_26AD30(self, 0x4000, 1);
      if (live_reveal(self, self->owner, 0, -1, 0) < 0)
        return -1;
    }
    if (self->master->f174 >= 0) {
      ps2_building_terrain_view_t terrain = w->building_terrain_view;
      terrain.deferred = &self->f15A;
      if (ps2_func_270A20(self, &terrain, self->master->f174) < 0)
        return -1;
    }
    /* 26C7xx grants master+176, including age building prerequisites. */
    if (live_building_research(w, self, 1) < 0)
      return -1;
  }
  /* Native 26CC68: vt+0x384 removes the storage when 2 -> 3. */
  if (revoke && ps2_func_26C1F0(self) < 0)
    return -1;
  if (built && live_built_notice(self) < 0)
    return -1;
  if (ps2_func_268200(self, state) < 0)
    return -1;
  if (revoke) {
    ps2_live_world_t *w = world_from_object(self);
    if (w == NULL)
      return live_error("missing building removal research world");
    if (live_building_research(w, self, 0) < 0)
      return -1;
  }
  if (self->master != NULL && self->master->type == GENIE_UNIT_BUILDING &&
      state >= 3) {
    for (unsigned i = 0; i < 4; ++i)
      if (self->child[i] != NULL &&
          live_set_state_70(self->child[i], state) < 0)
        return -1;
  }
  return 1;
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
  ps2_live_world_t *w = event == 500 ? world_from_object(self) : NULL;
  if (w != NULL && self->master != NULL && self->owner != NULL) {
    ps2_object_t *a = ps2_func_332E60(&w->registry, sender);
    /* The original gives every building a behaviour that does this (2CAC20). */
    if (a != NULL && a->master != NULL && a->owner != NULL &&
        a->master->type != GENIE_UNIT_PROJECTILE && a->owner != self->owner) {
      if (v1 < 1 && self->owner->number > 0 && self->owner->number < PS2_SCN_MAX_PLAYERS)
        ps2_ai_script_killed(w->ai_players[self->owner->number], a->owner->number);
      else if (v1 >= 1 && self->master->type == GENIE_UNIT_BUILDING &&
               live_tell_attack(w, self, a) < 0)
        return -1;
    }
  }
  return ps2_func_196AD0(self, sender, target, event, v0, v1, v2);
}

static int live_get_behavior_164(const ps2_object_t *self,
                                 ps2_behavior_slot_t **slot) {
  return ps2_func_1392B0_behavior(self, slot);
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
  (void)mode;
  if(self != NULL && self->master != NULL && self->master->type == GENIE_UNIT_CREATABLE)
    return ps2_func_2794A0(self, task, a2, a3);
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
  r = ps2_func_275700(self, target, a2, x, y, z, factor,
                      w != NULL ? &w->combat_damage_view : NULL);
  if (w != NULL && r >= 0 && target != NULL)
    w->audio_events |= PS2_LIVE_AUDIO_COMBAT;
  return r;
}

static int live_attack_32C(ps2_object_t *self, ps2_object_t *source,
                           ps2_object_t *skip, ps2_object_t *target, float x,
                           float y, float z) {
  ps2_live_world_t *w = world_from_object(self);
  (void)z;
  if (w == NULL)
    return live_error("invalid area attack");
  w->audio_events |= PS2_LIVE_AUDIO_COMBAT;
  return ps2_func_2777A0(self, source, skip, target, x, y,
                         &w->combat_damage_view);
}

static int
live_prepare_owner_change_B8(ps2_object_t *self, ps2_object_player_t *owner,
                             const ps2_object_owner_change_view_t *view) {
  /* vt+B8: 270EF0 for buildings, 1950D0 for units. */
  return self != NULL && self->master != NULL && self->master->type == 80
             ? ps2_func_270EF0(self, owner, view)
             : ps2_func_1950D0(self, owner, view);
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
    (void)ps2_func_1FC610(&w->path_world_view, w->pending_chain);
    w->pending_chain = NULL;
  }
  if (w->temp_path_node.vectors != NULL || w->temp_path_node.f1C != NULL)
    (void)ps2_func_1FDFC0(&w->temp_path_node);
  memset(&w->temp_path_node, 0, sizeof w->temp_path_node);
  w->detached_search = NULL;
  return 1;
}

static int live_reset_waypoints(ps2_object_t *self) { /* vt+1E8, no list here */
  self->f8C = 0;
  return 1;
}

static int live_owner_path_2F4(ps2_object_t *owner, int32_t target_id, float x,
                               float y, float z, float range, int32_t a2,
                               int32_t a3, int32_t t0, int32_t *result) {
  ps2_live_world_t *w = world_from_object(owner);
  ps2_path_chain_t *chain;
  ps2_path_node_t *node;
  const ps2_path_node_t *kept = NULL;
  float p_start[3], p_goal[3];

  if (result != NULL)
    *result = 0;
  if (w == NULL || owner == NULL)
    return -1;
  if (owner->fB8 != NULL && owner->fB8->node != NULL && owner->fB8->f26 == 2) {
    /* The route that a group left for this order. */
    const ps2_object_motion_request_view_t view = {
        &w->path_world_view, w->motion_scratch, live_reset_waypoints};
    int r = ps2_func_1DF530(owner, &view, target_id, a2, a3, t0, x, y, z, range);
    if (r < 0)
      return -1;
    w->last_order_x = x;
    w->last_order_y = y;
    w->has_last_order = 1;
    (void)live_recover_tick_temp(w);
    if (result != NULL)
      *result = r;
    return 1;
  }
  /* Release the slot, not just reset it: dropping a reset chain leaks pool bits. */
  if (owner->fB4 != NULL)
    (void)ps2_func_1FC610(&w->path_world_view, owner->fB4);
  owner->fB4 = NULL;

  chain = ps2_func_1FC4F0(&w->path_pools);
  node = ps2_func_333500(&w->path_world_view);
  if (chain == NULL || node == NULL) {
    if (chain != NULL)
      (void)ps2_func_1FC610(&w->path_world_view, chain);
    if (node != NULL)
      (void)ps2_func_333660(&w->path_world_view, node);
    return 1;
  }
  p_start[0] = owner->x;
  p_start[1] = owner->z;
  p_start[2] = owner->y;
  p_goal[0] = x;
  p_goal[1] = z;
  p_goal[2] = y;
  if (a2 != 0 && owner->fC8 != NULL &&
      ((ps2_behavior_slot_t *)owner->fC8)->state != NULL)
    kept = ((ps2_behavior_slot_t *)owner->fC8)->state->f164;
  if (kept != NULL) {
    /* A patrol that goes on after a fight, or after loading. */
    for (int i = 0; i < (int8_t)kept->f20; ++i) {
      float point[3];
      if (ps2_func_1FD4E0(point, kept, i) < 0 || ps2_func_1FD630(node, point) < 0)
        return -1;
    }
  } else {
    (void)ps2_func_1FD540(node, p_start);
    (void)ps2_func_1FD630(node, p_goal);
  }
  if (a2 != 0) { /* 1DF530: a patrol, and whether it goes back and forth */
    node->f18 = (node->f18 | 1u) & ~2u;
    if (a3 != 0)
      node->f18 |= 2u;
    if (kept != NULL)
      node->f18 = (node->f18 & ~4u) | (kept->f18 & 4u);
  }
  (void)ps2_func_1FCF40(&w->path_world_view, chain, node, range, target_id);
  chain->f25 = 1;
  chain->f26 = 2;
  (void)ps2_func_1FD070(chain, 0, 1);
  if (kept != NULL && t0 >= 0 && t0 < (int8_t)node->f20)
    chain->f10 = t0;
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
      (void)ps2_func_1FC610(&w->path_world_view, owner->fB4);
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

/* vt+28 13BD90 of the pooled action table 4DF5A0: a unit inside a building or
 * transport only drops targets that died. Same body as 13BE10 (vt+2C). */
static int live_action_28(ps2_action_state_t *action,
                          const ps2_action_queue_view_t *view) {
  return ps2_func_13BE10(action, view);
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

static int live_action_k7C_begin(ps2_action_state_t *s, int32_t mode,
                                  const ps2_action_dispatch_view_t *v) {
  return s->kind == 0x7C ? ps2_func_35FD50(s, mode, v->queue) : ps2_func_365000(s, mode, v->queue);
}

static int live_action_k7C_state(ps2_action_state_t *s, int32_t state,
                                  const ps2_action_dispatch_view_t *v) {
  ps2_live_world_t *w = world_from_object(s->owner);
  (void)v;
  if (w == NULL)
    return live_error("invalid pack action owner");
  return s->kind == 0x7C ? ps2_func_35FD80(s, state, &w->action_k7C_view)
                         : ps2_func_365030(s, state, &w->action_k7C_view);
}

static int live_action_k7C_cleanup(ps2_action_state_t *s,
                                    const ps2_action_dispatch_view_t *v) {
  ps2_live_world_t *w = world_from_object(s->owner);
  (void)v;
  if (w == NULL)
    return live_error("invalid pack action owner");
  return s->kind == 0x7C ? ps2_func_35FB70(s, &w->action_k7C_view)
                         : ps2_func_364EF0(s, &w->action_k7C_view);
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

static int live_action_k6F_begin(ps2_action_state_t *s, int32_t mode,
                                  const ps2_action_dispatch_view_t *v) {
  ps2_live_world_t *w = s != NULL ? world_from_object(s->owner) : NULL;
  return w != NULL ? ps2_func_363C00(s, mode, &w->action_k6E_view)
                   : live_action_noop_begin(s, mode, v);
}

static int live_action_k6F_state(ps2_action_state_t *s, int32_t state,
                                  const ps2_action_dispatch_view_t *v) {
  ps2_live_world_t *w = s != NULL ? world_from_object(s->owner) : NULL;
  return w != NULL ? ps2_func_363C90(s, state, &w->action_k6E_view)
                   : live_action_noop_state(s, state, v);
}

static int live_action_k6F_cleanup(ps2_action_state_t *s,
                                    const ps2_action_dispatch_view_t *v) {
  ps2_live_world_t *w = s != NULL ? world_from_object(s->owner) : NULL;
  return w != NULL ? ps2_func_363B60(s) : live_action_noop_cleanup(s, v);
}

static int live_victory_notice(void *game, int32_t message, int32_t player, int32_t value,
                               int32_t object, int32_t a5);

/* Every other player sees a wonder: its site first, all around it once built. */
static int live_wonder_sight(ps2_live_world_t *w, const ps2_object_t *o, int rect, int add) {
  for (int p = 1; p < (int)w->registry.player_count && p < PS2_SCN_MAX_PLAYERS; ++p)
    if (p != o->owner->number &&
        (add ? live_reveal(o, &w->players[p], rect, -1, 0)
             : live_remove_vision(o, &w->players[p], rect, -1, 0)) < 0)
      return -1;
  return 1;
}

/* 1888B0: only a smaller number replaces the one shown. */
static int live_wonder_time_1888B0(void *game, int32_t player, int32_t value) {
  ps2_live_world_t *w = game;
  if (w == NULL || player < 0 || player >= PS2_SCN_MAX_PLAYERS)
    return live_error("invalid original 1888B0 player");
  if (value < w->victory.wonder_time[player] || w->victory.wonder_time[player] < 0)
    w->victory.wonder_time[player] = value;
  return 1;
}

static int live_player_wins_204AF0(ps2_object_player_t *player) {
  ps2_live_world_t *w = player != NULL ? world_from_registry(player->registry) : NULL;
  if (w == NULL)
    return live_error("invalid original 204AF0 player");
  ps2_live_world_declare_victory(w, player->number);
  return 1;
}

/* Kind 0x78 vt+64 366300: 6 the site has been started, 7 the wonder stands. */
static int live_action_k78_state(ps2_action_state_t *s, int32_t state,
                                 const ps2_action_dispatch_view_t *v) {
  ps2_live_world_t *w = s != NULL ? world_from_object(s->owner) : NULL;
  int32_t years;
  if (live_action_noop_state(s, state, v) < 0)
    return -1;
  if (state != 6 && state != 7)
    return 1;
  if (w == NULL || s->owner->owner == NULL)
    return live_error("invalid original 366300 wonder");
  if ((state == 7 && live_wonder_sight(w, s->owner, 1, 0) < 0) ||
      live_wonder_sight(w, s->owner, state == 6, 1) < 0)
    return -1;
  years = ps2_func_123350(s->k78_f64);
  if (state == 7 && w->victory.mode == PS2_LIVE_VICTORY_STANDARD &&
      live_wonder_time_1888B0(w, s->owner->owner->number, years) < 0)
    return -1;
  return live_victory_notice(w, state == 6 ? 0x6C : 0x6D, s->owner->owner->number, years,
                             s->owner->id, 0);
}

/* Kind 0x78 vt+24 3662D0. */
static int live_action_k78_begin(ps2_action_state_t *s, int32_t mode,
                                 const ps2_action_dispatch_view_t *v) {
  return mode != 0 ? live_action_k78_state(s, 2, v) : 1;
}

/* Kind 0x78 vt+68 366090: the wonder is gone. */
static int live_action_k78_cleanup(ps2_action_state_t *s,
                                   const ps2_action_dispatch_view_t *v) {
  ps2_live_world_t *w = s != NULL ? world_from_object(s->owner) : NULL;
  if (w != NULL && w->native_world_f31 == 0 && !w->game_over &&
      s->owner->owner != NULL && s->owner->master != NULL) {
    const ps2_object_t *o = s->owner;
    int player = o->owner->number;
    if ((s->f0C == 6 || s->f0C == 7) && live_wonder_sight(w, o, s->f0C == 6, 0) < 0)
      return -1;
    if (s->f0C == 7 && w->victory.mode == PS2_LIVE_VICTORY_STANDARD) {
      w->victory.wonder_time[player] = -1;
      for (int i = 0; i < o->owner->objects.count; ++i) {
        const ps2_object_t *other = o->owner->objects.items[i];
        if (other != NULL && other != o && other->master != NULL &&
            other->master->id == 0x114 && other->state > 1) {
          if (live_wonder_time_1888B0(w, player, ps2_func_123350(s->k78_f64)) < 0)
            return -1;
          break;
        }
      }
    }
    if (live_victory_notice(w, 0x6E, player, 0, o->id, 0) < 0)
      return -1;
  }
  return ps2_func_13B820(s, v != NULL ? v->queue : NULL);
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
  if(s->kind == 0x67) {
    ps2_action_update_view_t view = w->action_update_view;
    view.k67 = &w->action_research_view;
    return ps2_func_346050(s, &view);
  }
  return ps2_func_346050(s, &w->action_update_view);
}

static int live_action_query34_method(ps2_action_state_t *s) {
  ps2_live_world_t *w = s != NULL ? world_from_object(s->owner) : NULL;
  if(w != NULL && s->kind == 0x67)
    return ps2_func_345C60(s, &w->action_dispatch_view);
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

static int live_action_upgrade_graphics_method(ps2_action_state_t *s,
                                               const ps2_object_master_t *master,
                                               const ps2_object_task_t *old_task,
                                               const ps2_object_task_t *new_task) {
  ps2_live_world_t *w = s != NULL ? world_from_object(s->owner) : NULL;
  return ps2_func_346FF0(s, master, old_task, new_task,
                         w != NULL ? &w->action_dispatch_view : NULL);
}

/* vt+6C by original class: 4DC2D0 building, 4D7F00/4D92B0 combat and
 * missile, 4D7230 RGE unit, 4D96B0 moving, the rest 267C20. */
static int live_upgrade_master_6C(ps2_object_t *self, const ps2_object_master_t *master,
                                  const ps2_action_queue_view_t *view) {
  const ps2_object_master_change_view_t *change = view != NULL ? view->master_change : NULL;
  if (self == NULL || self->master == NULL)
    return -1;
  if (self->master->type >= 80)
    return ps2_func_26EDF0(self, master, view);
  if (self->master->type >= 50)
    return ps2_func_196A60(self, master, view);
  if (self->master->type >= 40)
    return ps2_func_13ABF0(self, master, view);
  if (self->master->type >= 30)
    return ps2_func_1DF2C0(self, master, change);
  return ps2_func_267C20(self, master, change);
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
  int r = ps2_func_274FD0(s, t, src, w != NULL ? &w->combat_damage_view : NULL);
  if (r < 0)
    return -1;
  if (out != NULL)
    *out = r;
  return 1;
}

static int live_attack_334(ps2_object_t *s, ps2_object_t *src, float x, float y,
                           float z, int32_t *out) {
  ps2_live_world_t *w = world_from_object(s);
  int r = ps2_func_274D20(s, src, x, y, z, w != NULL ? &w->combat_damage_view : NULL);
  if (r < 0)
    return -1;
  if (out != NULL)
    *out = r;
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

/* Game 2FEAA0 returns game+119C. After a world load, TRIBE world vt44
 * 3145E0 stores that map-size index from the map width; the port has no
 * original setup-menu index, so every live world uses that width table. */
static int live_game_2FEAA0(void *game, int32_t *map_size) {
  const ps2_live_world_t *w = game;
  if (w == NULL || map_size == NULL)
    return live_error("invalid original game 2FEAA0 binding");
  switch (w->map_copy.width) {
  case 0xFF:
  case 0xF0: *map_size = 5; break;
  case 0xDC: *map_size = 4; break;
  case 200: *map_size = 3; break;
  case 0xA8: *map_size = 2; break;
  case 0x90: *map_size = 1; break;
  case 0x78: *map_size = 0; break;
  default: *map_size = 3; break;
  }
  return 1;
}

/* 2717B0: units standing between the two posts of a gate, and how many of
 * them belong to allies of its owner. */
static int live_gate_units_2717B0(ps2_live_world_t *w, ps2_object_t *gate,
                                  int *units, int *allies) {
  ps2_obstruction_record_t *found[10] = {NULL};
  const ps2_object_t *a = gate->child[0], *b = gate->child[1];
  int32_t ids[3], count = 0;
  int i, r;
  *units = *allies = 0;
  if (a == NULL || b == NULL) /* a post was destroyed: the original needs both */
    return 1;
  ids[0] = gate->id;
  ids[1] = a->id;
  ids[2] = b->id;
  if (ps2_func_1EE850(w->obs_view, 1, ids, 3) < 0 ||
      ps2_func_1EE8F0(w->obs_view, 1, 0.4f) < 0 ||
      ps2_func_1EF900(w->obs_view, 0x10, &count, found, 10,
                      sizeof found / sizeof *found, -2, NULL, 0, a->x, a->y,
                      b->x, b->y) < 0 ||
      ps2_func_1EE8F0(w->obs_view, 0, 0.0f) < 0)
    return -1;
  for (i = 0; i < count && i < 10; ++i) {
    const ps2_object_t *u = found[i] != NULL ? found[i]->object : NULL;
    float speed;
    int c;
    if (u == NULL || u->master == NULL || u->owner == NULL)
      continue;
    c = u->master->unit_class;
    if (c == 0x1B || c == 3 || c == 0x27 || c == 0x34)
      continue;
    if (ps2_func_2796A0(u, &speed) < 0)
      return -1;
    if (speed < 1e-7f && u->owner->number == 0)
      continue;
    ++*units;
    if ((r = gate->owner->vtable->is_ally(gate->owner, u->owner->number)) < 0)
      return -1;
    *allies += r != 0;
  }
  return 1;
}

/* 2E6330: the gate becomes its open or closed master. */
static int live_gate_swap_2E6330(ps2_live_world_t *w, ps2_object_t *gate) {
  int16_t id = gate->master->f1A2;
  const ps2_object_master_t *other;
  if (id < 0 || (size_t)id >= gate->owner->master_count ||
      (other = gate->owner->master[id]) == NULL)
    return 1;
  if (gate->vtable->change_master(gate, other, &w->action_queue_view) < 0)
    return -1;
  gate->fC0 = w->registry.timestamp;
  return 1;
}

/* Gate update 271640. f174 counts half a second before closing. */
static int live_gate_271640(ps2_object_t *s) {
  ps2_live_world_t *w = world_from_object(s);
  float height, wait;
  int units, allies, locked;
  if (w == NULL || s->master == NULL || s->owner == NULL ||
      s->owner->vtable == NULL || s->owner->vtable->is_ally == NULL ||
      s->vtable == NULL || s->vtable->change_master == NULL)
    return live_error("invalid 271640 gate");
  if (s->master->f1A2 == -1 || s->state != 2)
    return 1;
  if (ps2_func_3675D0(s, &height) < 0)
    return -1;
  locked = ps2_func_26AD20(s, 0x2000) != 0;
  if (locked && height > 1e-7f)
    return 1;
  if (live_gate_units_2717B0(w, s, &units, &allies) < 0)
    return -1;
  if (height > 1e-7f) {
    if (allies < 1)
      return 1;
    s->f174 = 0;
    return height < 1.0f ? 1 : live_gate_swap_2E6330(w, s); /* 2E61B0/2E6230 */
  }
  if (units != 0)
    return 1;
  memcpy(&wait, &s->f174, sizeof wait);
  if (wait > 0.0f) {
    wait -= w->path_world_view.step;
    if (wait < 0.0f) {
      s->f174 = 0;
      return live_gate_swap_2E6330(w, s); /* 2E6150/2E62C0 */
    }
  } else
    wait = 0.5f;
  memcpy(&s->f174, &wait, sizeof wait);
  return 1;
}

/* -------------------------------------------------------------------------
 * Garrison: entering, leaving and boarding (original 268800 family)
 * ------------------------------------------------------------------------- */

/* The world whose 1D7BB0/1D2C70 are bound: those two get no object. */
static ps2_live_world_t *live_unload_world;

static void live_bind(ps2_live_world_t *w) {
  live_unload_world = g_audio_world = w;
}
static int live_building_exit_271B40(ps2_object_t *owner,
                                     const ps2_object_master_t *master,
                                     float *x, float *y);
static int live_object_vt300(ps2_object_t *s, ps2_object_t *t, int32_t a2,
                             int32_t a3, float x, float y, float z);
static int live_object_vtA8(ps2_object_t *s, ps2_object_t *t, float x, float y,
                            float z);
static ps2_object_civ_t *mutable_player_civ(ps2_live_world_t *w, int p);

/* Unit/building vt+E0 275F70: free space (268530 < master+1); a unit carrying
 * a relic (resource 9) also counts its rounded load. */
static int live_capacity_275F70(ps2_object_t *self, int32_t *result) {
  int count;
  if (self == NULL || self->master == NULL || result == NULL)
    return live_error("invalid original vt+E0 object");
  count = ps2_func_268530(self);
  if (count < 0)
    return -1;
  *result = count < (int)self->master->f01;
  if (*result && self->carried_resource == 9 && self->master->type != 80)
    *result = ps2_func_123350((float)count + self->carried_amount) <
              (int)self->master->f01;
  return 1;
}

/* Gaia uses its civilization's table directly; the rest have a private copy. */
static ps2_object_master_table_t *live_master_table(ps2_live_world_t *w, int p) {
  if (p == 0) {
    ps2_object_civ_t *civ = mutable_player_civ(w, 0);
    return civ != NULL ? &civ->masters : NULL;
  }
  return w->player_master_tables[p];
}

static int live_cargo_view(ps2_live_world_t *w, const ps2_object_t *self,
                           ps2_technology_cargo_view_t *cargo) {
  memset(cargo, 0, sizeof *cargo);
  cargo->native_table = live_master_table(w, self->owner->number);
  return cargo->native_table != NULL
             ? 1 : live_error("missing garrison cargo master table");
}

/* The arrow contribution of 278D50/278E20. A child of another player is read
 * from that player's own private masters, as the original object pointers do. */
static int live_garrison_arrows(ps2_live_world_t *w, ps2_object_t *self,
                                ps2_object_t *child, int remove) {
  ps2_technology_cargo_view_t cargo;
  float divisor;
  if (live_cargo_view(w, self, &cargo) < 0 ||
      ps2_func_2786F0(&cargo, self, &divisor) < 0 ||
      live_cargo_view(w, child, &cargo) < 0)
    return -1;
  return remove ? ps2_func_278900(&cargo, child, &self->f120, divisor)
                : ps2_func_278870(&cargo, child, &self->f120, divisor);
}

/* vt+EC: 278D50 for units, 26F430 for buildings. */
static int live_garrison_add(ps2_object_t *self, ps2_object_t *child) {
  ps2_live_world_t *w = world_from_object(self);
  if (w == NULL || self->master == NULL || child == NULL ||
      child->master == NULL || child->owner == NULL)
    return live_error("invalid original vt+EC parent/child");
  if (child->master->type == 70 && live_garrison_arrows(w, self, child, 0) < 0)
    return -1;
  if (ps2_func_268980(self, child) < 0)
    return -1;
  if (self->master->f164 != NULL && ps2_func_268500(self) > 0 &&
      ps2_func_268530(self) == 1 && self->sprites != NULL &&
      (ps2_func_1827B0(self->sprites, &w->sprite_nodes, self->master->f164) < 0 ||
       ps2_func_182610(self->sprites, &w->sprite_creation_view,
                       self->master->f164, 0x5A, 0, 0, 0) < 0))
    return -1;
  if (self->master->type != 80)
    return 1;
  if (child->master->type == 70 && child->f118 != 0)
    ++self->f16E;
  if (child->master->unit_class == 0x2A && self->owner->number != 0) {
    ++self->f16C;
    if (self->owner->resources != NULL && self->owner->resource_count > 7)
      self->owner->resources[7] = self->owner->resources[7] + 1.0f;
  }
  return 1;
}

/* vt+F0: 278E20 for units, 26F4E0 for buildings. */
static int live_garrison_remove(ps2_object_t *self, ps2_object_t *child) {
  ps2_live_world_t *w = world_from_object(self);
  if (w == NULL || self->master == NULL || child == NULL ||
      child->master == NULL || child->owner == NULL)
    return live_error("invalid original vt+F0 parent/child");
  if (child->master->type == 70 && live_garrison_arrows(w, self, child, 1) < 0)
    return -1;
  if (self->master->f164 != NULL && ps2_func_268500(self) > 0 &&
      ps2_func_268530(self) == 1 && self->sprites != NULL &&
      ps2_func_1827B0(self->sprites, &w->sprite_nodes, self->master->f164) < 0)
    return -1;
  if (ps2_func_2689C0(self, child) < 0)
    return -1;
  if (ps2_func_268530(self) == 0)
    memcpy(&self->f120, &self->master->f148, sizeof self->f120);
  if (self->master->type != 80)
    return 1;
  if (child->master->type == 70 && child->f118 != 0)
    --self->f16E;
  if (child->master->unit_class == 0x2A && self->owner->number != 0) {
    --self->f16C;
    if (self->owner->resources != NULL && self->owner->resource_count > 7)
      self->owner->resources[7] = self->owner->resources[7] - 1.0f;
  }
  return 1;
}

static int live_selection_drop(ps2_live_world_t *w, int32_t id) {
  int keep = 0, dropped = 0;
  for (int i = 0; i < w->selected_count; ++i) {
    if (w->selected_ids[i] == id)
      dropped = 1;
    else
      w->selected_ids[keep++] = w->selected_ids[i];
  }
  w->selected_count = keep;
  return dropped;
}

/* vt+E4 268800/196570/276010: leave the map and attach to target. Any mode
 * skips the capacity test. The 3278E0 note of 196570 belongs to the tactical
 * manager of the computer player, which this port does not have. */
static int live_enter_276010(ps2_object_t *self, ps2_object_t *target,
                             int32_t mode) {
  ps2_live_world_t *w = world_from_object(self);
  int32_t room = 1;
  if (w == NULL || target == NULL || target->owner == NULL ||
      target->master == NULL || self->master == NULL)
    return live_error("invalid original vt+E4 object/target");
  if (mode == 0 && live_capacity_275F70(target, &room) < 0)
    return -1;
  if (room == 0)
    return 1;
  if (self->f1C != NULL && self->vtable->detach(self) < 0)
    return -1;
  if (self->tile != NULL) {
    int32_t tx = ps2_func_123350(self->x), ty = ps2_func_123350(self->y);
    if (self->vtable->remove_vision(self, self->owner, 0, -1, 0) < 0 ||
        ps2_func_1D0B40(w->map_objects, tx, ty, self) < 0)
      return -1;
    self->tile = NULL;
  }
  if (ps2_func_1EDF20(w->obs_view, self) < 0 ||
      (self->f54 != NULL && ps2_func_1EE720(w->obs_view, self) < 0))
    return -1;
  if (self->f64 != -1 &&
      (ps2_group_leave(&w->group_view, self) < 0 || live_leave_group(self) < 0))
    return -1;
  if (live_garrison_add(target, self) < 0)
    return -1;
  live_selection_drop(w, self->id);
  if (self->f1C == target && target->master->type == 80 &&
      target->vtable->reveal(target, self->owner, 0, 5, 0) < 0)
    return -1;
  return 1;
}

static int live_object_vtE4(ps2_object_t *s, ps2_object_t *b, int32_t mode) {
  return live_enter_276010(s, b, mode);
}

/* World sounds +65C (leave) and +660 (enter), played at the object. */
static int live_garrison_sound(ps2_live_world_t *w, const ps2_object_t *at,
                               int32_t slot) {
  int32_t pan, attenuation;
  int audible = ps2_func_26A700(at, &w->object_audio_view, &pan, &attenuation);
  if (audible < 0)
    return -1;
  if (audible == 0 || w->sound_slots[slot] == NULL)
    return 1;
  return ps2_func_25F6E0(w->sound_slots[slot], &w->sound_view, pan, attenuation,
                         -1, -1) < 0 ? -1 : 1;
}

static int live_object_26A700(const ps2_object_t *o, int32_t *pan, int32_t *attenuation) {
  ps2_live_world_t *w = world_from_object(o);
  return w == NULL ? -1 : ps2_func_26A700(o, &w->object_audio_view, pan, attenuation);
}

static int live_k3_notify(ps2_object_t *o, int32_t event) {
  return o->vtable->notify_event(o, o->id, o->id, event, 0x269, 0, 0) < 0 ? -1 : 1;
}

/* Original 34AF70: the unit reached its transport or building. */
static int live_action_34AF70(ps2_action_state_t *self,
                              const ps2_action_queue_view_t *queue,
                              int32_t *result) {
  ps2_object_t *unit = self->owner, *target = self->target;
  ps2_live_world_t *w = world_from_object(unit);
  int selected;
  if (w == NULL || result == NULL || target == NULL || target->master == NULL ||
      unit->master == NULL || self->methods == NULL)
    return live_error("invalid original 34AF70 action");
  *result = 0;
  if (unit->master->unit_class == 4 && target->master->unit_class != 0x34 &&
      target->master->id != 0x52 && unit->carried_amount > 0.0f &&
      target->master->type == 80) {
    int32_t id = unit->carried_resource;
    if (id >= 0xF && id <= 0x11)
      id = 0;
    if ((id >= 0 && id <= 3) || id == 0x38) {
      ps2_object_player_t *player = unit->owner;
      unit->carried_amount = (float)ps2_func_123350(unit->carried_amount + 0.5f);
      if (player->vtable->add_resource(player, (int16_t)id, unit->carried_amount, 1) < 0 ||
          live_player_vt60(player, unit->id, id,
                           ps2_func_123350(unit->carried_amount)) < 0 ||
          unit->vtable->set_resource(unit, -1, 0.0f) < 0)
        return -1;
    }
  }
  if (target->master->type == 80 &&
      !(0.2f * (float)target->master->hitpoints < target->hitpoints)) {
    if (live_game_text_2FC2D0(w, 0xBEB, unit->owner->number) < 0 ||
        (self->f3C == 0 && live_k3_notify(unit, 0x1F9) < 0))
      return -1;
    return self->methods->set_state(self, 0xD, queue) < 0 ? -1 : 1;
  }
  selected = 0;
  for (int i = 0; i < w->selected_count; ++i)
    selected |= w->selected_ids[i] == unit->id;
  if (live_enter_276010(unit, target, 0) < 0)
    return -1;
  if (unit->f1C == NULL) {
    if (live_game_text_2FC2D0(w, target->master->type == 80 ? 0xBF9 : 0xBFA,
                              unit->owner->number) < 0 ||
        self->methods->set_target(self, NULL) < 0)
      return -1;
    return self->methods->set_state(self, 0xD, queue) < 0 ? -1 : 1;
  }
  if (target->master->type == 80 && live_garrison_sound(w, unit, 408) < 0)
    return -1;
  if (target->owner->number == 0 &&
      ps2_func_267530(target, unit->owner, &w->graphic_view) < 0)
    return -1;
  if (self->f3C == 0 && live_k3_notify(unit, 0x1FA) < 0)
    return -1;
  if (self->methods->set_state(self, 1, queue) < 0)
    return -1;
  if (selected && w->selected_count == 0)
    (void)ps2_live_world_select(w, target, 0);
  *result = 1;
  return 1;
}

/* Original vt+1D4 1DE850: first tile between two points whose terrain is
 * either value and where the unit can stand. */
static int live_shore_1DE850(ps2_live_world_t *w, ps2_object_t *self, int32_t fx,
                             int32_t fy, int32_t tx, int32_t ty, int32_t out[2],
                             int32_t terrain) {
  float dx = (float)(tx - fx), dy = (float)(ty - fy);
  float x = (float)fx, y = (float)fy, count;
  int32_t steps, last_x = -999, last_y = -999;
  if (dx == 0.0f && dy == 0.0f)
    return 0;
  steps = abs(ps2_func_123350(fabsf(dx) < fabsf(dy) ? dy : dx)) * 2;
  count = (float)steps;
  for (int32_t i = 0; i < steps; ++i) {
    int32_t ix, iy, kind;
    int ok;
    x = x + dx / count;
    y = y + dy / count;
    ix = ps2_func_123350(x);
    iy = ps2_func_123350(y);
    if (ix == last_x && iy == last_y)
      continue;
    last_x = ix;
    last_y = iy;
    if ((kind = ps2_func_1CF350(&w->terrain_map_view, ix, iy)) < 0)
      return -1;
    if ((kind & 0xFF) != terrain)
      continue;
    if ((ok = live_can_occupy_12C(self, &w->point_query_view, x, y)) < 0)
      return -1;
    if (ok != 0) {
      out[0] = ix;
      out[1] = iy;
      return 1;
    }
  }
  return 0;
}

/* Original 34B350: where to meet the container. Result 1 asks the transport
 * to come to the same beach tile (terrain 2). */
static int live_func_34B350(ps2_action_state_t *s, float *x, float *y,
                            int32_t *out) {
  ps2_object_t *unit = s->owner, *target = s->target;
  ps2_live_world_t *w = world_from_object(unit);
  float speed;
  uint8_t state;
  int32_t room, point[2], terrain;
  int r;
  if (w == NULL || out == NULL)
    return live_error("invalid original 34B350 action");
  *out = 0;
  if (target == NULL)
    return 1;
  if (target->master == NULL)
    return live_error("missing original 34B350 target master");
  if ((r = ps2_func_268500(target)) < 0 ||
      target->vtable->speed(target, &speed) < 0 ||
      target->vtable->get_action_state(target, &state) < 0 ||
      live_capacity_275F70(target, &room) < 0)
    return -1;
  if (r != 0 && ps2_func_268530(target) >= (int)target->master->f01) {
    *x = target->x;
    *y = target->y;
    return 1;
  }
  if (speed <= 0.0f || ((state == 2 || state == 0) && room != 1)) {
    *x = target->x;
    *y = target->y;
  } else if (state == 2 || state == 0) {
    r = live_shore_1DE850(w, unit, ps2_func_123350(unit->x),
                          ps2_func_123350(unit->y), ps2_func_123350(target->x),
                          ps2_func_123350(target->y), point, 2);
    if (r < 0)
      return -1;
    if (r == 1) {
      *x = (float)point[0] + 0.5f;
      *y = (float)point[1] + 0.5f;
      *out = 1;
      return 1;
    }
    terrain = ps2_func_1CF350(&w->terrain_map_view, ps2_func_123350(unit->x),
                              ps2_func_123350(unit->y));
    if (terrain < 0)
      return -1;
    if (terrain == 2) {
      *x = floorf(unit->x) + 0.5f;
      *y = floorf(unit->y) + 0.5f;
      *out = 1;
    } else {
      *x = target->x;
      *y = target->y;
    }
  } else if (state == 11 || state == 4 || state == 3) {
    const ps2_action_state_t *head = ps2_func_139860(target->fCC);
    if (head == NULL)
      return live_error("missing original 34B350 target action");
    *x = head->x;
    *y = head->y;
  } else {
    *x = target->x;
    *y = target->y;
  }
  return 1;
}

/* What a trebuchet does: 0x7C folding, 0x7D unfolding, 0 anything else. */
static int live_siege_kind(const ps2_object_t *o) {
  const ps2_action_state_t *action;
  if (o->master->unit_class != 0x36 && o->master->unit_class != 0x33)
    return 0;
  action = o->fCC != NULL ? ps2_func_139860(o->fCC) : NULL;
  return action != NULL && (action->kind == 0x7C || action->kind == 0x7D) ? action->kind : 0;
}

/* 35FAC0 through vt+310: fold here. */
static int live_pack(ps2_live_world_t *w, ps2_object_t *o) {
  ps2_action_state_t *action = ps2_func_366B70(&w->action_pool);
  if (action == NULL)
    return 0;
  if (ps2_func_35FAC0(action, o, -1, &w->action_queue_view) < 0 ||
      o->vtable->queue_action(o, action, &w->action_queue_view) < 0)
    return -1;
  return 1;
}

/* 364E20 through vt+310: unfold here, or in range of the target. */
static int live_unpack(ps2_live_world_t *w, ps2_object_t *o, ps2_object_t *target) {
  ps2_action_state_t *action = ps2_func_366B70(&w->action_pool);
  if (action == NULL)
    return 0;
  if (ps2_func_364E20(action, o, target, -1, o->x, o->y, &w->action_queue_view) < 0 ||
      o->vtable->queue_action(o, action, &w->action_queue_view) < 0)
    return -1;
  return 1;
}

/* Start of 27A070 and 279F70. Returns 1 when the unit cannot walk now. */
static int live_must_pack(ps2_live_world_t *w, ps2_object_t *o) {
  if (live_siege_kind(o) != 0)
    return 1;
  if (o->master->unit_class != 0x36)
    return 0;
  return live_pack(w, o) < 0 ? -1 : 1;
}

/* Original vt+17C 27A070 -> 197180: walk straight to a point, unless the
 * current action already goes there or accepts it. */
static int live_target_vt17C(ps2_object_t *s, int32_t target, int32_t mode,
                             float x, float y, float z, float f15) {
  ps2_live_world_t *w = world_from_object(s);
  ps2_action_state_t *action;
  const ps2_graphic_t *graphic;
  int16_t kind;
  int r;
  if (w == NULL || s->master == NULL)
    return live_error("invalid original vt+17C object");
  if ((r = live_must_pack(w, s)) != 0) /* it has to fold before it moves */
    return r < 0 ? -1 : 0;
  action = ps2_func_139860(s->fCC);
  if (action != NULL) {
    if (target == 0 && action->x == x && action->y == y && action->z == z) {
      if (action->methods->kind_of(action, &kind) < 0)
        return -1;
      if (kind == 1)
        return 1;
    }
    if ((r = ps2_func_1397E0(s->fCC, NULL, x, y, z, &w->action_queue_view)) != 0)
      return r < 0 ? -1 : 1;
  }
  graphic = s->master->walking_graphic;
  if (mode == 0 && s->master->secondary_walking_graphic != NULL)
    graphic = s->master->secondary_walking_graphic;
  if ((action = ps2_func_366B70(&w->action_pool)) == NULL)
    return 1;
  if (ps2_func_34FA60(action, s, graphic, x, y, z, f15, &w->action_queue_view) < 0 ||
      ps2_func_138D10(s->fCC, &w->action_queue_view) < 0)
    return -1;
  return s->vtable->queue_action(s, action, &w->action_queue_view) < 0 ? -1 : 1;
}

/* Original 26F590: place a garrisoned unit outside. Returns 1 when it left, 0
 * when there is no room, -1 on error; (-1, -1) means no requested point. */
static int live_unload_26F590(ps2_object_t *self, ps2_object_t *unit, float x,
                              float y) {
  ps2_live_world_t *w = world_from_object(self);
  ps2_behavior_slot_t *slot = NULL;
  ps2_object_t *rally;
  float ex = x, ey = y, height;
  int r;
  if (w == NULL || self->master == NULL || unit == NULL || unit->master == NULL)
    return live_error("invalid original 26F590 building/unit");
  if ((r = live_building_exit_271B40(self, unit->master, &ex, &ey)) <= 0)
    return r;
  if (live_garrison_sound(w, self, 407) < 0)
    return -1;
  ps2_func_2697B0(unit, ex, ey, self->z);
  if (unit->vtable->detach(unit) < 0 ||
      unit->vtable->move(unit, &w->derived_motion_view, ex, ey, self->z, &height) < 0 ||
      unit->vtable->get_behavior(unit, &slot) < 0)
    return -1;
  if (x == -1.0f && self->f15B != 0 && self->f168 != self->id) {
    x = self->f15C;
    y = self->f160;
    if (self->f168 != -1 &&
        (rally = ps2_func_332E60(&w->registry, self->f168)) != NULL) {
      ps2_object_task_t *task = NULL;
      const ps2_object_master_t *master = unit->master;
      if (slot != NULL && slot->state != NULL)
        ps2_func_14BCE0(slot->state);
      if (unit->vtable->set_motion_flag(unit, 1) < 0)
        return -1;
      if (rally->master != NULL && rally->master->type == 80 &&
          master->tasks != NULL && master->tasks->methods != NULL &&
          master->tasks->methods->select(master->tasks, unit, master, rally, 3, 0,
                                         x, y, &w->terrain_map_view, &task) < 0)
        return -1;
      if (task != NULL)
        return live_object_vt300(unit, rally, 0, 3, x, y, 0.0f) < 0 ? -1 : 1;
      return live_object_vtA8(unit, rally, x, y, 0.0f) < 0 ? -1 : 1;
    }
  }
  if (x == -1.0f || y == -1.0f) {
    if (slot != NULL && slot->state != NULL) {
      if (live_behavior_vt5C(slot->state, 1) < 0)
        return -1;
      ps2_func_14BCE0(slot->state);
      if (ps2_func_14C7F0(slot->state, slot->state->f2E, live_behavior_vt5C) < 0)
        return -1;
    }
    return 1;
  }
  if (slot != NULL && slot->state != NULL)
    ps2_func_14BCE0(slot->state);
  if (unit->vtable->set_motion_flag(unit, 1) < 0 ||
      live_object_vtA8(unit, NULL, x, y, 0.0f) < 0)
    return -1;
  return 1;
}

static int live_eject_26F590(ps2_object_t *self, ps2_object_t *unit, float x,
                             float y) {
  return live_unload_26F590(self, unit, x, y) < 0 ? -1 : 1;
}

static const ps2_object_diplomacy_view_t live_diplomacy_view = {live_eject_26F590};

static int live_diplomacy_changed_278590(ps2_object_t *self, int32_t player,
                                         uint8_t stance) {
  return ps2_func_278590(self, &live_diplomacy_view, player, stance);
}

static int live_diplomacy_changed_26F910(ps2_object_t *self, int32_t player,
                                         uint8_t stance) {
  return ps2_func_26F910(self, &live_diplomacy_view, player, stance);
}

/* Original 2CFC20 mode 0 for one type 80 container, and the relic/transport
 * variant of the same loop: last child first, every child tried once. */
int ps2_live_world_unload(ps2_live_world_t *w, ps2_object_t *container, float x,
                          float y) {
  int left = 0, count;
  if (w == NULL || container == NULL || container->master == NULL)
    return live_error("invalid unload container");
  container = ps2_func_1DBE50(container);
  if ((count = ps2_func_268530(container)) < 0)
    return -1;
  while (--count >= 0) {
    ps2_object_t *child = ps2_func_268590(container, count);
    int r;
    if (child == NULL)
      continue;
    if ((r = live_unload_26F590(container, child, x, y)) < 0 ||
        ps2_func_26AD60(child, 0x400) < 0)
      return -1;
    left += r;
  }
  return left;
}

static int live_building_work_state(ps2_object_t *self, int16_t *kind,
                                    int16_t *a2, int16_t *a3, int32_t a4,
                                    int32_t a5) {
  (void)a4;
  (void)a5;
  return ps2_func_26EC90(self, kind, a2, a3, NULL, 0);
}

/* 2A6070 -> 2B6180(AI+1E374, object). object -1 only reaches the empty
 * 1454C0. Otherwise 2BBCD0 updates the tactical AI's production records (not
 * modelled: the live AI is the script-rule AI) and 2B9770 calls player vt38
 * (202D00 in both TRIBE tables), which queues a 19EF50 opcode-10 command:
 * order 0x2C2 (STOP), target -1, word 100, immediate (+24 = 1, +25 = 0),
 * floats -1. The command waits for ps2_live_world_flush_ai_orders. */
static int live_player_ai_2A6070(ps2_live_world_t *w, ps2_object_player_t *p,
                                 int32_t object) {
  if (object == -1)
    return 1;
  if (w->ai_stop_count >= sizeof w->ai_stop_objects / sizeof w->ai_stop_objects[0])
    return live_error("AI STOP command queue full");
  w->ai_stop_objects[w->ai_stop_count] = object;
  w->ai_stop_players[w->ai_stop_count] = (uint8_t)p->number;
  ++w->ai_stop_count;
  return 1;
}

/* Command execution 19C590 for one queued AI STOP: 26A420(object), then
 * player vt3C 202D60 resolves the object, requires its vt164 behavior slot
 * and the issuing player's ownership, and calls the state's vt1C 147A50. */
static int live_execute_ai_stop(ps2_live_world_t *w, int32_t number, int32_t id) {
  static const float none[4] = {-1.0f, -1.0f, -1.0f, -1.0f};
  ps2_object_t *obj = ps2_func_332E60(&w->registry, id);
  ps2_behavior_slot_t *slot = NULL;
  if (obj == NULL)
    return 1;
  if (ps2_func_26A420(obj) < 0)
    return -1;
  if (obj->vtable == NULL || obj->vtable->get_behavior == NULL)
    return live_error("unbound object vt164 in 202D60");
  if (obj->vtable->get_behavior(obj, &slot) < 0)
    return -1;
  if (slot == NULL || obj->owner == NULL || obj->owner->number != number)
    return 1;
  if (slot->state == NULL)
    return live_error("missing behavior state in 202D60");
  return ps2_func_147A50(slot->state, (int16_t)number, 0x2C2, -1, 1, 0, 100,
                         none, live_behavior_vt5C) < 0 ? -1 : 1;
}

int ps2_live_world_flush_ai_orders(ps2_live_world_t *w) {
  uint32_t i, count = w->ai_stop_count;
  w->ai_stop_count = 0;
  for (i = 0; i < count; ++i)
    if (live_execute_ai_stop(w, w->ai_stop_players[i], w->ai_stop_objects[i]) < 0)
      return -1;
  return 1;
}

static int live_player_2E1930(ps2_object_player_t *p, int32_t a1, int32_t a2,
                             int32_t a3, int32_t a4) {
  ps2_live_world_t *w = p == NULL ? NULL : world_from_registry(p->registry);
  (void)a1;
  (void)a3;
  (void)a4;
  if (w == NULL || p->number < 0 || p->number >= PS2_SCN_MAX_PLAYERS ||
      p != &w->players[p->number])
    return live_error("invalid native player168 completion binding");
  if (w->ai_players[p->number] != NULL)
    return live_player_ai_2A6070(w, p, a2);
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

/* 279B80: a villager remembers its work before it takes shelter. */
static int live_shelter_279B80(ps2_live_world_t *w, ps2_object_t *unit) {
  ps2_action_state_t *action = ps2_func_139860(unit->fCC);
  ps2_object_t *work = NULL;
  int inside = ps2_func_26AD20(unit, 0x400);
  if (inside != 0)
    return inside < 0 ? -1 : 0;
  if (ps2_func_26AD30(unit, 0x400, 1) < 0)
    return -1;
  if (action != NULL &&
      (action->methods == NULL || action->methods->target_object == NULL ||
       action->methods->target_object(action, &work) < 0))
    return live_error("unbound 279B80 action vt+54");
  if (work == NULL && unit->fC8 != NULL) {
    /* 151970: the target of the first order of its own in the list. */
    const ps2_behavior_state_t *state = ((ps2_behavior_slot_t *)unit->fC8)->state;
    for (int i = 0; state != NULL && state->f3C != NULL && i < state->f31; ++i) {
      int16_t self_id, target_id;
      memcpy(&self_id, state->f3C[i], sizeof self_id);
      memcpy(&target_id, state->f3C[i] + 6, sizeof target_id);
      if (target_id >= 0 && self_id == unit->id) {
        work = ps2_func_332E60(&w->registry, target_id);
        break;
      }
    }
  }
  unit->f10E = work != NULL ? work->id : -1;
  unit->f110 = work != NULL ? work->x : unit->x;
  unit->f114 = work != NULL ? work->y : unit->y;
  return 1;
}

/* The part of 2790F0 about the town bell: any order but one to go into a town
 * center, tower or castle makes a villager forget what it did before. */
static int live_forget_2790F0(ps2_live_world_t *w, ps2_object_t *unit,
                              const ps2_object_t *target) {
  if (unit->pool_type < 0x46 || unit->master == NULL || unit->owner == NULL)
    return 1;
  if (target != NULL && target->owner != NULL && target->master != NULL &&
      unit->master->unit_class == 4 && target->owner->number >= 0 &&
      target->owner->number < PS2_SCN_MAX_PLAYERS &&
      ps2_func_202B90(unit->owner, target->owner->number) == 1 &&
      (target->master->unit_class == 0x34 || target->master->id == 0x6D ||
       target->master->id == 0x52))
    return live_shelter_279B80(w, unit) < 0 ? -1 : 1;
  return ps2_func_26AD60(unit, 0x400) < 0 ? -1 : 1;
}

/* DC: any new order ends a patrol. The original keeps its route (behaviour
 * +164), so a unit could walk back to an old patrol after a later order. */
static int live_forget_patrol(ps2_live_world_t *w, ps2_object_t *unit) {
  ps2_behavior_slot_t *slot = NULL;
  if (unit->vtable == NULL || unit->vtable->get_behavior == NULL)
    return 1;
  if (unit->vtable->get_behavior(unit, &slot) < 0)
    return -1;
  return slot == NULL || slot->state == NULL
             ? 1 : ps2_func_151450(slot->state, &w->path_pools);
}

/* 2790F0, a trebuchet: returns 1 when it does something else instead. Those of
 * the computer players fold and unfold for the target. */
static int live_siege_2790F0(ps2_live_world_t *w, ps2_object_t *s, ps2_object_t *t) {
  float distance;
  int reaches, computer = s->owner->resource_f00 == 1;
  const int c = s->master->unit_class;
  if (c != 0x36 && c != 0x33)
    return 0;
  if (c == 0x36 && live_siege_kind(s) != 0)
    return 1;
  if (!computer)
    return 0;
  if (t == NULL)
    return c != 0x36 ? 0 : live_pack(w, s) < 0 ? -1 : 1;
  if (ps2_func_202B90(s->owner, t->owner->number) == 1)
    return 0;
  if (ps2_func_2690D0(s, t, &distance) < 0)
    return -1;
  reaches = distance <= s->master->fF8 && !(distance < s->master->f118); /* 197C10 */
  if (c == 0x36 && !reaches)
    return live_pack(w, s) < 0 ? -1 : 1;
  if (c == 0x33 && reaches)
    return live_unpack(w, s, t) < 0 ? -1 : 1;
  if (distance < s->master->f118)
    return s->vtable->notify_event(s, s->id, s->id, 0x1FE, t->id, -1, -1) < 0 ? -1 : 1;
  return 0;
}

static int live_object_vt300(ps2_object_t *s, ps2_object_t *t, int32_t a2,
                             int32_t a3, float x, float y, float z) {
  ps2_live_world_t *w = world_from_object(s);
  (void)a2;
  int siege;
  if (w == NULL)
    return -1;
  if ((siege = live_siege_2790F0(w, s, t)) != 0)
    return siege < 0 ? -1 : 0;
  if (live_forget_2790F0(w, s, t) < 0 || live_forget_patrol(w, s) < 0)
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

/* What the groups ask of the running game, ps2_group_ops_t. */
static int live_group_command(void *context, ps2_object_t *o, ps2_object_t *target,
                              float x, float y, int32_t *kind, float *range) {
  ps2_live_world_t *w = context;
  return ps2_func_139EA0(o, target, x, y, &w->action_queue_view, live_attack_query_124,
                         kind, range);
}

static int live_group_order(void *context, ps2_object_t *o, ps2_object_t *target,
                            int32_t kind, float x, float y, float z) {
  (void)context;
  return kind == -1 ? live_object_vtA8(o, target, x, y, z)
                    : live_object_vt300(o, target, 0, kind, x, y, z);
}

static int live_group_stop(void *context, ps2_object_t *o) {
  ps2_live_world_t *w = context;
  return o->vtable->prepare_owner_change(o, o->owner, &w->owner_change_view);
}

static int live_group_stand(void *context, ps2_object_t *o) { /* 1E36D0 */
  ps2_live_world_t *w = context;
  if (o->master->standing_graphic == NULL)
    return 0;
  return o->vtable->set_graphic(o, &w->graphic_view, o->master->standing_graphic);
}

static int live_group_walk(void *context, ps2_object_t *o, int run) {
  ps2_live_world_t *w = context;
  return run ? o->vtable->set_secondary_walking_graphic(o, &w->graphic_view)
             : o->vtable->set_walking_graphic(o, &w->graphic_view);
}

static int live_group_tick(void *context, ps2_object_t *o, int32_t *status) {
  (void)context;
  return live_owner_path_288(o, status);
}

static int live_group_place(void *context, ps2_object_t *o, const float point[3]) {
  ps2_live_world_t *w = context;
  float height;
  return o->vtable->move(o, &w->derived_motion_view, point[0], point[2], point[1], &height);
}

/* 1880A0: the campaign population cheat of the original application. */
static const int32_t live_app_f9BC = 0;

/* Game vt+48: DAC7/DAC8, a captured building/unit over the limit is lost. */
static int live_owner_change_notify(void *game, int32_t message, int32_t player) {
  (void)game;
  (void)message;
  (void)player;
  return 1;
}

/* Housing of a finished building and the food left on a farm. */
static int live_building_stock(ps2_object_t *self, int remove) {
  if ((remove ? ps2_func_26C1F0(self) : ps2_func_26C2D0(self)) < 0)
    return -1;
  if (self->carried_resource != 4)
    return 1;
  return self->owner->vtable->add_resource(
             self->owner, 4,
             remove ? -self->carried_amount : self->carried_amount, 0) < 0
             ? -1 : 1;
}

/* Original building vt+58 26DE90. Not ported: the stacked building of
 * master+172, which only foundations of gates and towers name. */
static int live_building_owner_26DE90(ps2_live_world_t *w, ps2_object_t *self,
                                      ps2_object_player_t *player) {
  int count;
  if (self->state == 2 && live_building_stock(self, 1) < 0)
    return -1;
  if (self->state == 0 &&
      self->vtable->remove_vision(self, self->owner, 1, -1, 0) < 0)
    return -1;
  if (ps2_func_138D10(self->fCC, &w->action_queue_view) < 0 ||
      ps2_func_138D10(self->f128, &w->action_queue_view) < 0 ||
      ps2_func_138D10(self->f12C, &w->action_queue_view) < 0 ||
      ps2_func_270530(self, &w->production_cancel_view) < 0 ||
      ps2_func_274970(self, player, &w->owner_change_view) < 0)
    return -1;
  if (self->state == 0 &&
      self->vtable->reveal(self, self->owner, 1, -1, 0) < 0)
    return -1;
  if (self->state == 2) {
    if (self->master->f172 >= 0)
      fprintf(stderr, "ps2 live: 26DE90 stacked building %d not ported\n",
              self->master->f172);
    if (live_building_research(w, self, 1) < 0 || live_building_stock(self, 0) < 0)
      return -1;
  }
  if ((count = ps2_func_268530(self)) < 0)
    return -1;
  while (--count >= 0) {
    ps2_object_t *child = ps2_func_268590(self, count);
    if (child != NULL && live_unload_26F590(self, child, -1.0f, -1.0f) < 0)
      return -1;
  }
  if ((count = ps2_func_268530(self)) < 0)
    return -1;
  while (--count >= 0) {
    ps2_object_t *child = ps2_func_268590(self, count);
    if (child != NULL && (child->vtable->detach(child) < 0 ||
                          child->vtable->state7(child) < 0))
      return -1;
  }
  if (self->pool_type != 0x50)
    return 1;
  count = ps2_func_2E00D0(self->owner, self, w->owner_change_view.app_f9BC);
  if (count <= 0)
    return count < 0 ? -1 : 1;
  return self->vtable->destroy_358(self) < 0 ||
                 w->owner_change_view.game_notify(w, 0xDAC7, player->number) < 0
             ? -1 : 1;
}

static int live_object_vt58_player(ps2_object_t *s,
                                   ps2_object_player_t *player) {
  ps2_live_world_t *w = world_from_object(s);
  int r;
  if (w == NULL || s->master == NULL || player == NULL)
    return live_error("invalid original vt+58 object/player");
  r = s->master->type == 80   ? live_building_owner_26DE90(w, s, player)
      : s->master->type >= 70 ? ps2_func_274970(s, player, &w->owner_change_view)
                              : ps2_func_267530(s, player, &w->graphic_view);
  if (r < 0)
    return -1;
  if (s->owner->number != w->active_player)
    live_selection_drop(w, s->id);
  return r;
}

static int live_give_to_gaia(ps2_object_t *self) {
  ps2_live_world_t *w = world_from_object(self);
  return w == NULL ? live_error("invalid 274320 world")
                   : live_object_vt58_player(self, &w->players[0]);
}

static int live_razed_event(ps2_object_player_t *player, uint32_t kind, int32_t victim) {
  ps2_live_world_t *w = world_from_registry(player->registry);
  if (w == NULL || player->number < 0 || player->number >= PS2_SCN_MAX_PLAYERS)
    return live_error("invalid 26EF50 player");
  return ps2_func_27B700(&w->native_tech_events[player->number], kind, (float)victim,
                         0.0f, 0);
}

int ps2_live_world_change_owner(ps2_live_world_t *w, ps2_object_t *o,
                                int player) {
  void *panel = NULL;
  if (w == NULL || o == NULL || player < 0 || player >= PS2_SCN_MAX_PLAYERS ||
      w->players[player].master == NULL)
    return live_error("invalid ownership change");
  if (live_object_vt58_player(o, &w->players[player]) < 0)
    return -1;
  /* 301A90 case 12: the same sound and flare as finding a Gaia unit. */
  if (player != w->active_player || o->master == NULL ||
      (o->master->type == 80 && o->f130 != NULL))
    return 1;
  if (w->update_view.sound->play(w->update_view.sound->context, 0x4029) < 0 ||
      w->update_view.game_38(w->update_view.game, &panel) < 0)
    return -1;
  return panel == NULL ? 1
         : w->update_view.flare_31A160(panel, o->id, 1500, 2, 4) < 0 ? -1 : 1;
}

static int live_game_notify(void *game, int32_t msg, int32_t player,
                            int32_t val) {
  /* 2F9F30 case 0x7C: training stops for lack of houses (4) or at the
   * population limit (0x20). One notice, however many buildings stop. */
  ps2_live_world_t *w = game;
  const ps2_object_list_t *own;
  int stopped = 0;
  if (w == NULL || msg != 0x7C || player != w->active_player ||
      (val != 4 && val != 0x20))
    return 1;
  own = &w->players[player].objects;
  for (int32_t i = 0; i < own->count; ++i)
    stopped += own->items[i] != NULL && own->items[i]->pool_type == 80 &&
               own->items[i]->f157 != 0 && own->items[i]->f154 == val;
  if (stopped > 1)
    return 1;
  snprintf(w->chat_text, sizeof w->chat_text, "%s", ps2_ui_string(val == 4 ? 3075 : 3076));
  w->instruction_timer_ms = PS2_LIVE_CHAT_MS;
  w->audio_events |= PS2_LIVE_AUDIO_BANNER;
  return ps2_live_world_record_message(w, w->chat_text) < 0 ? -1 : 1;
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

static void live_push_alert_icon(ps2_live_world_t *w, int32_t picture,
                                 int32_t frame, int32_t player) {
  ps2_live_alert_icon_t *icon;
  if (w->icon_queue_count == PS2_LIVE_ICON_QUEUE) {
    memmove(w->icon_queue, w->icon_queue + 1,
            sizeof w->icon_queue[0] * (PS2_LIVE_ICON_QUEUE - 1));
    --w->icon_queue_count;
  }
  icon = &w->icon_queue[w->icon_queue_count++];
  icon->picture = picture;
  icon->frame = frame;
  icon->player = player;
}

int ps2_live_world_pop_alert_icon(ps2_live_world_t *w,
                                  ps2_live_alert_icon_t *out) {
  if (w == NULL || out == NULL || w->icon_queue_count <= 0)
    return 0;
  *out = w->icon_queue[0];
  memmove(w->icon_queue, w->icon_queue + 1,
          sizeof w->icon_queue[0] * (size_t)(--w->icon_queue_count));
  return 1;
}

static void live_event_ring_init(ps2_live_event_ring_t *r) {
  memset(r, 0, sizeof *r);
  r->last = -1;
}

void ps2_live_world_record_event(ps2_live_world_t *w, const ps2_object_t *object) {
  ps2_live_event_ring_t *r;
  int i;
  if (w == NULL || object == NULL)
    return;
  r = &w->events;
  if (r->last != -1 && r->valid[r->last] == 1 &&
      r->object_id[r->last] == object->id) {
    i = r->last;
    r->timestamp[i] = w->panel_time_ms;
    r->x[i] = object->x;
    r->y[i] = object->y;
    r->z[i] = object->z;
    r->cursor = (uint8_t)r->last;
    return;
  }
  i = r->write;
  r->timestamp[i] = w->panel_time_ms;
  r->x[i] = object->x;
  r->y[i] = object->y;
  r->z[i] = object->z;
  r->object_id[i] = object->id;
  r->valid[i] = 1;
  r->cursor = r->write;
  r->last = r->write;
  if (++r->write > 4) {
    r->wrapped = 1;
    r->write = 0;
  }
}

int ps2_live_world_next_event(ps2_live_world_t *w, float *x, float *y) {
  ps2_live_event_ring_t *r;
  int found = 0, i;
  if (w == NULL || x == NULL || y == NULL)
    return 0;
  r = &w->events;
  i = r->cursor;
  if (!r->valid[i]) {
    if (r->last == -1)
      return 0;
    r->cursor = (uint8_t)r->last;
    i = r->cursor;
  }
  if (r->valid[i]) {
    /* 204920 clamps the player's view to [0, size - 1]. */
    float mx = (float)(w->map_copy.width - 1), my = (float)(w->map_copy.height - 1);
    *x = r->x[i] < 0.0f ? 0.0f : r->x[i] > mx ? mx : r->x[i];
    *y = r->y[i] < 0.0f ? 0.0f : r->y[i] > my ? my : r->y[i];
    found = 1;
  }
  --r->cursor;
  if (r->cursor > 0x7F)
    r->cursor = r->wrapped ? 4 : (uint8_t)r->last;
  return found;
}

int ps2_live_world_player_notify(ps2_live_world_t *w, ps2_object_player_t *player,
                                 int32_t victim_id, int32_t event,
                                 int32_t attacker_id) {
  ps2_object_t *victim, *attacker;
  ps2_behavior_slot_t *slot = NULL;
  int16_t attacker_class, victim_class;
  uint8_t kind;
  int i;

  if (w == NULL || player == NULL)
    return -1;
  if ((event != 0x212 && event != 0x201) || player->number != w->active_player)
    return 1;
  victim = ps2_func_332E60(&w->registry, victim_id);
  attacker = ps2_func_332E60(&w->registry, attacker_id);
  if (victim == NULL || attacker == NULL || victim->master == NULL ||
      attacker->master == NULL || attacker->owner == NULL ||
      attacker->vtable == NULL || attacker->vtable->get_behavior == NULL)
    return 1;
  if (attacker->vtable->get_behavior(attacker, &slot) < 0)
    return -1;
  if (slot == NULL || slot->state == NULL ||
      ps2_func_1471C0(slot->state) != victim_id)
    return 1;
  attacker_class = attacker->master->unit_class;
  if (attacker_class == 0x12 || attacker->master->id == 0x30)
    return 1;
  victim_class = victim->master->unit_class;
  if (attacker_class == 0x0A)
    kind = 8;
  else if (victim_class == 0x15 || victim_class == 0x04 || victim_class == 0x34 ||
           victim_class == 0x1B || victim_class == 0x03)
    kind = 1;
  else
    kind = 2;
  for (i = 0; i < w->attack_alert_count; ++i) {
    ps2_live_attack_alert_t *a = &w->attack_alerts[i];
    if (fabsf(victim->x - a->x) < 10.0f && fabsf(victim->y - a->y) < 10.0f &&
        a->player == attacker->owner->number) {
      if ((kind & 1) && (a->flags & 2)) {
        a->flags = 5;
        a->x = victim->x;
        a->y = victim->y;
        a->player = attacker->owner->number;
        a->object_id = victim->id;
      }
      a->ttl = 15;
      return 1;
    }
  }
  /* 2E2050 allocates unbounded nodes; the port keeps the oldest 64. */
  if (w->attack_alert_count == PS2_LIVE_ATTACK_ALERTS)
    --w->attack_alert_count;
  memmove(w->attack_alerts + 1, w->attack_alerts,
          sizeof w->attack_alerts[0] * (size_t)w->attack_alert_count);
  ++w->attack_alert_count;
  w->attack_alerts[0].flags = (uint8_t)(kind + 4);
  w->attack_alerts[0].ttl = 15;
  w->attack_alerts[0].x = victim->x;
  w->attack_alerts[0].y = victim->y;
  w->attack_alerts[0].player = attacker->owner->number;
  w->attack_alerts[0].object_id = victim->id;
  return 1;
}

/* RGE 147FC0 is empty; the TRIBE player uses 2E2050. */
static int live_player_upgrade_2E4140(ps2_object_player_t *self,
                                     int16_t from_id, int16_t to_id) {
  ps2_live_world_t *w = self != NULL ? world_from_registry(self->registry) : NULL;
  if(w == NULL || self->number < 0 || self->number >= PS2_SCN_MAX_PLAYERS ||
     self != &w->players[self->number])
    return live_error("invalid native player upgrade identity");
  return ps2_live_world_upgrade_unit(w, self->number, from_id, to_id);
}

static ps2_technology_view_t *live_player_research(const ps2_object_player_t *player) {
  ps2_live_world_t *w = player != NULL ? world_from_registry(player->registry) : NULL;
  if(w == NULL || player->number < 0 ||
     (size_t)player->number >= w->registry.player_count ||
     player->number >= PS2_SCN_MAX_PLAYERS ||
     w->player_ptrs[player->number] != player ||
     w->native_tech_states[player->number] == NULL ||
     player->technology != &w->native_tech_views[player->number]) {
    live_error("invalid native research player binding");
    return NULL;
  }
  return player->technology;
}

static int live_research_progress_2D3790(ps2_object_player_t *player,
                                         int16_t tech, float work) {
  ps2_technology_view_t *view = live_player_research(player);
  return view != NULL ? ps2_func_2D3790(view, tech, work) : -1;
}

static int live_research_cancel_2D4110(ps2_object_player_t *player,
                                       int16_t tech, int32_t refund) {
  ps2_technology_view_t *view = live_player_research(player);
  return view != NULL ? ps2_func_2D4110(view, tech, refund) : -1;
}

static int live_research_admission_2D3EA0(ps2_object_player_t *player,
                                          int16_t tech, int32_t charge,
                                          int16_t *failure, int16_t building) {
  ps2_technology_view_t *view = live_player_research(player);
  return view != NULL ? ps2_func_2D3EA0(view, tech, charge, failure, building) : -1;
}

static int live_research_begin_363590(ps2_action_state_t *action, int32_t mode,
                                      const ps2_action_dispatch_view_t *view) {
  return ps2_func_363590(action, mode, view->k67);
}

static int live_play_sound_25D060(int32_t sound);

/* 245C70: a line of text at the top, kept with the other messages. */
static int live_say(ps2_live_world_t *w, const char *text) {
  if (w->tick_count == 0) /* no game screen (app+1468) while it is made or loaded */
    return 1;
  snprintf(w->chat_text, sizeof w->chat_text, "%s", text);
  w->instruction_timer_ms = PS2_LIVE_CHAT_MS;
  w->audio_events |= PS2_LIVE_AUDIO_BANNER;
  return ps2_live_world_record_message(w, w->chat_text) < 0 ? -1 : 1;
}

static int live_warn(ps2_live_world_t *w, unsigned text) {
  return live_play_sound_25D060(0x4028) < 0 ? -1 : live_say(w, ps2_ui_string(text));
}

/* 2F5F60: the pictures of what is finished, as the sheet they come from. */
enum { LIVE_BUILDING_ICONS = 0xC612, LIVE_RESEARCH_ICONS = 0xC629, LIVE_UNIT_ICONS = 0xC62A };

/* 2F9F30 cases 0x64, 0x66 and 0x69: something was researched, trained or
 * built. Everybody hears of a new age; the rest is for the player's eyes. */
static int live_done_notice(ps2_live_world_t *w, int32_t message, int32_t player,
                            int32_t what, int32_t object) {
  ps2_object_player_t *pl;
  const ps2_object_master_t *m;
  ps2_object_t *o = ps2_func_332E60(&w->registry, object);
  if (w->tick_count == 0)
    return 1;
  if (player < 0 || player >= (int32_t)w->registry.player_count || what < 0)
    return live_error("invalid original 2F9F30 notice");
  pl = &w->players[player];
  if (message == 0x64) {
    ps2_live_cmd_t command;
    const int age = what >= 0x65 && what <= 0x67;
    if (age) {
      char text[256], name[128] = "";
      if (player != w->active_player && live_play_sound_25D060(0x402D) < 0)
        return -1;
      ps2_live_world_player_name(w, player, name, sizeof name);
      snprintf(text, sizeof text, ps2_ui_string((unsigned)what + 0xB77), name);
      if (live_say(w, text) < 0)
        return -1;
    }
    if (player != w->active_player)
      return 1;
    if (live_play_sound_25D060(age ? 0x410C : 0x40BA) < 0)
      return -1;
    if (pl->fBA6 == 2)
      return 1;
    if (ps2_live_world_technology_command(w, player, what, &command) < 0)
      return -1;
    live_push_alert_icon(w, LIVE_RESEARCH_ICONS, command.icon, player);
  } else {
    if (player != w->active_player || pl->fBA6 == 2)
      return 1;
    if ((size_t)what >= pl->master_count || (m = pl->master[what]) == NULL)
      return live_error("missing master of an original 2F9F30 notice");
    if (m->unit_class == 0x32 || m->unit_class == 0x1B)
      return 1;
    if (message == 0x66)
      live_push_alert_icon(w, LIVE_UNIT_ICONS, m->f44, player);
    else if (what == 0x165 || what == 0x116) /* a spent farm or fish trap */
      live_push_alert_icon(w, -1, what == 0x165 ? 2 : 3, what == 0x165 ? -1 : player);
    else
      live_push_alert_icon(w, LIVE_BUILDING_ICONS, m->f44 + m->f170, -1);
  }
  if (o != NULL)
    ps2_live_world_record_event(w, o);
  return 1;
}

/* End of 26C600: not for walls, parts of a building or those that leave
 * something else on the ground (master+172). */
static int live_built_notice(ps2_object_t *self) {
  ps2_live_world_t *w = world_from_object(self);
  if (w == NULL || self->owner == NULL)
    return live_error("missing building completion world");
  if (self->master->unit_class == 0x33 || self->f130 != NULL || self->master->f172 != -1)
    return 1;
  return live_done_notice(w, 0x69, self->owner->number, self->master->id, self->id);
}

int ps2_live_world_objective_changed(ps2_live_world_t *w) {
  return live_say(w, ps2_ui_string(3098)); /* 2F9F30 case 0x8A */
}

static int live_research_cleanup_363460(ps2_action_state_t *action,
                                        const ps2_action_dispatch_view_t *view) {
  return ps2_func_363460(action, view->k67);
}

static int live_research_state_363670(ps2_action_state_t *action, int32_t state,
                                      const ps2_action_dispatch_view_t *view) {
  (void)view;
  return ps2_func_363670(action, state);
}

static int live_research_cancel_notification_2E1980(ps2_object_player_t *player,
                                                     int32_t tech, int32_t object,
                                                     int32_t a3, int32_t value) {
  /* Original 2E1980 is exactly jr ra / nop. */
  (void)player; (void)tech; (void)object; (void)a3; (void)value;
  return 1;
}

static int live_make_refusal_2E1920(ps2_object_player_t *player, int32_t a1,
                                   int32_t unit, int32_t object, int32_t value) {
  /* Both original TRIBE player tables select jr ra / nop at2E1920. */
  (void)player; (void)a1; (void)unit; (void)object; (void)value;
  return 1;
}

static int live_research_complete_notification_2E1990(ps2_object_player_t *player,
                                                       int32_t tech, int32_t object,
                                                       int32_t value) {
  ps2_live_world_t *w;
  (void)tech; (void)value;
  if(live_player_research(player) == NULL)
    return -1;
  w = world_from_registry(player->registry);
  /* 2E1990 is 2E1930's body: 2A6070(player+1B6C, object) only with an AI. */
  if(w->ai_players[player->number] != NULL)
    return live_player_ai_2A6070(w, player, object);
  return 1;
}

static int live_research_game_notification(void *game, int32_t message,
                                           int32_t player, int32_t tech,
                                           int32_t object, int32_t a5) {
  ps2_live_world_t *w = game;
  (void)a5;
  if(w == NULL)
    return live_error("missing native research application binding");
  if(message == 101) /* 2F9F30 has no such case */
    return 1;
  if(message == 100 && w->native_primary_panel == NULL)
    return live_done_notice(w, message, player, tech, object);
  return live_error("unbound original game-panel research notification");
}

static int live_native_training_game_notification(void *game, int32_t message,
                                                   int32_t player, int32_t unit,
                                                   int32_t object, int32_t a5) {
  ps2_live_world_t *w = game;
  (void)a5;
  if (w == NULL)
    return live_error("missing native training application binding");
  if (message == 0x67)
    return 1;
  if (message == 0x66 &&
      (player != w->registry.current_player || w->native_primary_panel == NULL))
    return live_done_notice(w, message, player, unit, object);
  if (message == 0x66)
    return live_error("unbound original unit-created panel notification");
  if (message == 0x68) {
    /* Case0x68: 332E60(t0, the producer id) precedes the world98/app1468 gate; the panel
     * text, 248840 and 3074B0 run only for the current player with a panel.
     * The owner's player118 call is unconditional. */
    ps2_object_t *obj = ps2_func_332E60(&w->registry, object);
    ps2_object_player_t *owner;
    if (player == w->registry.current_player && w->native_primary_panel != NULL)
      return live_error("unbound original blocked-exit panel notification");
    if (obj == NULL || (owner = obj->owner) == NULL || owner->vtable == NULL ||
        owner->vtable->notify_event == NULL)
      return live_error("blocked-exit object missing for original player118");
    if (owner->number < 0 || owner->number >= PS2_SCN_MAX_PLAYERS ||
        &w->players[owner->number] != owner)
      return live_error("blocked-exit owner outside the world player table");
    if (player == w->active_player) {
      if (live_warn(w, 3010) < 0)
        return -1;
      ps2_live_world_record_event(w, obj);
    }
    return owner->vtable->notify_event(owner, owner->number, owner->number,
                                       0x68, (int16_t)obj->id, 0, 0) < 0
               ? -1
               : 1;
  }
  return live_error("unsupported native training game notification");
}

static int live_native_production_game_notification(void *game, int32_t message,
                                                     int32_t player, int32_t unit) {
  ps2_live_world_t *w = game;
  (void)unit;
  if(w == NULL)
    return live_error("missing native production application binding");
  if(message != 0x84)
    return live_error("unbound native production game notification");
  /* 2F9F30 case132 calls2FC2D0(3088, player). */
  return live_game_text_2FC2D0(w, 3088, player);
}

/* Player vt184 2E2510 (both TRIBE tables). Events outside its list need a
 * sender with a behavior state (vt164); only the listed effect events reach
 * the tactical AI at player1B6C. That receiver (2C2AA0, 297880, 1E374 vt48,
 * 2A6200, 13FB50, 295440/2B6180/2BB230, 2BE490/2BDE20) belongs to the
 * original tactical AI, which the live script-rule AI does not model; such
 * events are counted rather than aborting the world update. */
static int live_player_ai_2E2510(ps2_live_world_t *w, ps2_object_player_t *self,
                                 int32_t sender, int32_t event, int32_t value0) {
  ps2_object_t *object = ps2_func_332E60(&w->registry, sender);
  int listed = event == 0x20A || event == 0x72 || event == 0x73 ||
               event == 0x74 || event == 0x75 || event == 0x6D ||
               event == 0x6E || event == 0x6C || event == 0x88 ||
               event == 0x68 || event == 0x20D;
  int effect;
  (void)self;
  if (!listed) {
    ps2_behavior_slot_t *slot = NULL;
    if (object == NULL)
      return 1;
    if (object->vtable == NULL || object->vtable->get_behavior == NULL)
      return live_error("missing original AI notification sender vt+164");
    if (object->vtable->get_behavior(object, &slot) < 0)
      return -1;
    if (slot == NULL)
      return 1;
  }
  if (event == 0x209)
    effect = ps2_func_332E60(&w->registry, value0) != NULL;
  else if (event == 0x202)
    effect = value0 == 0x26F || value0 == 0x25D;
  else if (event == 0x1F9)
    effect = value0 == 0x25D;
  else
    effect = listed || event == 0x207 || event == 0x201;
  if (effect)
    ++w->unported_ai_notifications;
  return 1;
}

static int live_game_text_2FC2D0(ps2_live_world_t *w, int32_t text, int32_t player) {
  if (w == NULL)
    return live_error("missing original game for 2FC2D0 text");
  if (w->native_primary_panel != NULL)
    return player != w->registry.current_player ? 1 :
        live_error("unbound original 2FC2D0 panel text notification");
  return player != w->active_player ? 1 : live_warn(w, (unsigned)text);
}

static int live_player_notify_2E2050(ps2_object_player_t *self, int32_t sender,
                                     int32_t target, int32_t event,
                                     int32_t value0, int32_t value1,
                                     int32_t value2) {
  ps2_live_world_t *w;
  int32_t seed;
  int result = 1;
  (void)target;
  (void)value1;
  (void)value2;
  if (self == NULL || (w = world_from_registry(self->registry)) == NULL)
    return live_error("invalid original player118 notification");
  /* game44 cases2/1/3 are vt48 2FC2D0 texts0xBC0/0xBBF/0xBC3. */
  if (event == 0x206)
    result = live_game_text_2FC2D0(w, 0xBC0, self->number);
  else if (event == 0x207)
    result = live_game_text_2FC2D0(w, 0xBBF, self->number);
  else if (event == 0x20C) {
    if (value0 == 0x267)
      result = live_game_text_2FC2D0(w, 0xBC3, self->number);
  } else if (event == 0x212 || event == 0x201)
    result = ps2_live_world_player_notify(w, self, sender, event, value0);
  if (result < 0)
    return -1;
  /* Common tail: seed=1AAB30, 1E9130 on the A801D0 controller bounds,
   * vt184 only with player1B6C, then 1AAB70(seed). */
  seed = ps2_func_1AAB30();
  for (int i = 0; i < 4; ++i)
    w->collision_input.bounds[i] = -1;
  if (self->number >= 0 && self->number < PS2_SCN_MAX_PLAYERS &&
      w->ai_players[self->number] != NULL)
    result = live_player_ai_2E2510(w, self, sender, event, value0);
  ps2_func_119858((uint32_t)seed);
  return result < 0 ? -1 : 1;
}

static int live_play_sound_25D060(int32_t sound);

/* 2DD3F0 one-second pass over player+0x1B60. */
static void live_attack_alerts_second(ps2_live_world_t *w) {
  int i = 0;
  while (i < w->attack_alert_count) {
    ps2_live_attack_alert_t *a = &w->attack_alerts[i];
    if (a->flags & 4) {
      ps2_object_t *o = ps2_func_332E60(&w->registry, a->object_id);
      if (o != NULL) {
        (void)live_play_sound_25D060((a->flags & 1) ? 0x404A
                                     : (a->flags & 8) ? 0x40FD : 0x4006);
        ps2_live_world_record_event(w, o);
        if (a->flags & 8)
          live_push_alert_icon(w, -1, 5, -1);
        else
          live_push_alert_icon(w, -1, 0, a->player);
      }
      a->flags = (uint8_t)(a->flags - 4);
    }
    if (--a->ttl < 0) {
      memmove(a, a + 1,
              sizeof *a * (size_t)(w->attack_alert_count - i - 1));
      --w->attack_alert_count;
    } else {
      ++i;
    }
  }
}

static int live_notify_3074B0(void *panel, ps2_object_t *object, int32_t mode) {
  (void)mode;
  ps2_live_world_record_event((ps2_live_world_t *)panel, object);
  return 1;
}

/* 2F9F30 case 0x8C: one of our monks took a relic. */
static int live_relic_vt44(void *game, int32_t message, int32_t player, int32_t object,
                           int32_t a4, int32_t a5) {
  ps2_live_world_t *w = game;
  ps2_object_t *o;
  (void)a4;
  (void)a5;
  if (w == NULL || message != 0x8C || player != w->active_player)
    return 1;
  if (live_play_sound_25D060(0x40B2) < 0)
    return -1;
  live_push_alert_icon(w, -1, 4, -1);
  if ((o = ps2_func_332E60(&w->registry, object)) != NULL)
    ps2_live_world_record_event(w, o);
  return 1;
}

static int live_message_252D40(void *game, int32_t a1, int32_t a2,
                               int32_t player_number) {
  if (game != NULL)
    live_push_alert_icon((ps2_live_world_t *)game, a1, a2, player_number);
  return 1;
}

/* Game screen+0x1064: the last-event ring lives in the world. */
static void *live_game_panel_3C(void *game) { return game; }

static int live_selector_332DA0(ps2_object_registry_t *world) {
  const ps2_live_world_t *w = world_from_registry(world);
  return w != NULL ? w->difficulty : -1;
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

/* Placement view of a mobile master. A garrisoned ally keeps the master of its
 * own player's private table. */
static int live_unit_placement(ps2_live_world_t *w, int player,
                               const ps2_object_master_t *master,
                               ps2_terrain_placement_t *placement) {
  ps2_object_master_t *mutable = NULL;
  int k, i;
  /* 2D6290 hands the trebuchets, which are of type 80, to 2D7F90 as well. */
  if (master == NULL || (master->type != 70 && master->unit_class != 0x36 &&
                         master->unit_class != 0x33))
    return live_error("unbound native unit placement master");
  for (k = 0; k < PS2_SCN_MAX_PLAYERS && mutable == NULL; ++k) {
    ps2_object_master_table_t *table =
        live_master_table(w, (player + k) % PS2_SCN_MAX_PLAYERS);
    for (i = 0; table != NULL && i < PS2_OBJECT_MASTER_LIMIT; ++i)
      if (table->master[i] == master &&
          master == ps2_object_master_table_entry(table, i)) {
        mutable = ps2_object_master_table_entry(table, i);
        break;
      }
  }
  if (mutable == NULL)
    return live_error("unbound native training exit master vt+3C");
  if (!(master->size_x >= 0.0f && master->size_x <= w->map_copy.width) ||
      !(master->size_y >= 0.0f && master->size_y <= w->map_copy.height))
    return live_error("unsafe native unit placement size");
  if (w->session == NULL || w->session->terrain_tables == NULL ||
      master->terrain_effect_id < 0 ||
      (size_t)master->terrain_effect_id >= GENIE_TERRAIN_TABLE_COUNT)
    return live_error("missing native training exit terrain costs");
  *placement = (ps2_terrain_placement_t){
    .master = mutable, .adjacent = master->f46,
    .terrain_a = master->f48, .terrain_b = master->f4A, .slope = master->f56,
    .costs = w->session->terrain_tables->costs[master->terrain_effect_id],
    .cost_count = GENIE_TERRAIN_COST_COUNT, .check = ps2_func_2D7F90
  };
  return 1;
}

static int live_building_exit_271B40(ps2_object_t *owner,
                                     const ps2_object_master_t *master,
                                     float *x, float *y) {
  ps2_live_world_t *w = world_from_object(owner);
  ps2_terrain_placement_t placement;
  ps2_terrain_update_view_t terrain = {0};
  ps2_object_spawn_search_view_t search;
  int player;
  if (w == NULL || owner == NULL || owner->master == NULL || master == NULL ||
      owner->owner == NULL || owner->owner->master == NULL || x == NULL || y == NULL)
    return live_error("missing native training exit object/master/outputs");
  player = owner->owner->number;
  if (player < 0 || player >= PS2_SCN_MAX_PLAYERS ||
      owner->owner != &w->players[player] || live_master_table(w, player) == NULL)
    return live_error("missing native training exit private master table");
  if (!isfinite(owner->x) || !isfinite(owner->y) || !isfinite(*x) || !isfinite(*y) ||
      !(owner->x >= 0.0f && owner->x < w->map_copy.width) ||
      !(owner->y >= 0.0f && owner->y < w->map_copy.height) ||
      !(owner->master->size_x >= 0.0f && owner->master->size_x <= w->map_copy.width) ||
      !(owner->master->size_y >= 0.0f && owner->master->size_y <= w->map_copy.height))
    return live_error("unsafe native training exit geometry");
  if (live_unit_placement(w, player, master, &placement) < 0)
    return -1;
  terrain.terrain = &w->terrain_map_view;
  terrain.objects = w->map_objects;
  terrain.game_mode = w->game_mode;
  search = (ps2_object_spawn_search_view_t){&placement, &terrain};
  return ps2_func_271B40(owner, &search, master, x, y);
}

/* Services of task kind 0xC: a transport sails to a point and unloads. */
static int live_unload_269E50(ps2_object_t *owner, int32_t x, int32_t y) {
  ps2_live_world_t *w = world_from_object(owner);
  return w == NULL ? -1 : ps2_func_269E50(owner, &w->region_view, x, y);
}

/* 26A0C0 -> 335040: a tile of that region within range of the object. */
static int live_unload_26A0C0(ps2_object_t *owner, int32_t region, float range) {
  ps2_live_world_t *w = world_from_object(owner);
  int cx, cy, r, x, y;
  if (w == NULL)
    return -1;
  cx = ps2_func_123350(owner->x);
  cy = ps2_func_123350(owner->y);
  r = ps2_func_123350(range);
  for (x = cx - r < 0 ? 0 : cx - r; x <= cx + r && x < w->map_copy.width; ++x)
    for (y = cy - r < 0 ? 0 : cy - r; y <= cy + r && y < w->map_copy.height; ++y) {
      int found;
      if (sqrtf((float)((cx - x) * (cx - x) + (cy - y) * (cy - y))) > range)
        continue;
      if ((found = ps2_func_269E50(owner, &w->region_view, x, y)) < 0)
        return -1;
      if ((uint8_t)found == (uint8_t)region)
        return 1;
    }
  return 0;
}

static int live_unload_1CF350(const ps2_scn_map_t *map, int32_t x, int32_t y) {
  const ps2_live_world_t *w =
      (const ps2_live_world_t *)((const char *)map -
                                 offsetof(ps2_live_world_t, map_copy));
  return ps2_func_1CF350(&w->terrain_map_view, x, y);
}

static int live_unload_2697C0(ps2_object_t *owner, int32_t region) {
  ps2_live_world_t *w = world_from_object(owner);
  ps2_terrain_placement_t *placements;
  const ps2_terrain_placement_t **list;
  ps2_terrain_update_view_t terrain = {0};
  ps2_object_member_placement_view_t view = {0};
  float x = 0.0f, y = 0.0f;
  int count, i, used = 0, result = -1;
  if (w == NULL || (count = ps2_func_268530(owner)) < 0)
    return -1;
  if (count == 0)
    return 0;
  placements = calloc((size_t)count, sizeof *placements);
  list = calloc((size_t)count, sizeof *list);
  if (placements == NULL || list == NULL) {
    (void)live_oom("could not unload a transport", (size_t)count * sizeof *placements);
    goto done;
  }
  for (i = 0; i < count; ++i) {
    const ps2_object_t *child = ps2_func_268590(owner, i);
    int k;
    if (child == NULL || child->master == NULL)
      continue;
    for (k = 0; k < used && placements[k].master != child->master; ++k)
      ;
    if (k < used)
      continue;
    if (live_unit_placement(w, owner->owner->number, child->master,
                            &placements[used]) < 0)
      goto done;
    list[used] = &placements[used];
    ++used;
  }
  terrain.terrain = &w->terrain_map_view;
  terrain.objects = w->map_objects;
  terrain.game_mode = w->game_mode;
  view.placements = list;
  view.placement_count = (size_t)used;
  view.terrain = &terrain;
  view.regions = &w->region_view;
  view.point = &w->point_query_view;
  view.motion = &w->derived_motion_view;
  view.search_x = &x;
  view.search_y = &y;
  result = ps2_func_2697C0(owner, &view, region);
done:
  free(list);
  free(placements);
  return result;
}

static int live_unload_1D7BB0(const ps2_object_master_t *master, void **grid) {
  ps2_live_world_t *w = NULL;
  ps2_path_grid_view_t *found = NULL;
  *grid = NULL;
  if (live_unload_world == NULL)
    return live_error("unbound original 1D7BB0 world");
  w = live_unload_world;
  if (ps2_func_1D7BB0(ps2_path_cache_view(w->path_cache), master, &found) < 0)
    return -1;
  *grid = found;
  return 1;
}

static int live_unload_1D2C70(void *grid, float start_x, float start_y,
                              float target_x, float target_y, float *x, float *y) {
  ps2_live_world_t *w = live_unload_world;
  if (w == NULL || w->detached_search != NULL)
    return live_error("unbound original 1D2C70 world");
  return ps2_func_1D2C70(grid, &w->path_world_view, start_x, start_y, target_x,
                         target_y, x, y, &w->detached_search);
}

static ps2_object_t *spawn_unit_internal(
    ps2_live_world_t *w, int p, int16_t master_id, float ux, float uy,
    float uz, float angle, uint8_t state, int32_t scn_id, ps2_object_t *parent);

static ps2_object_t *live_master_create(const ps2_object_master_t *self,
                                        ps2_object_player_t *owner, float x,
                                        float y, float z) {
  ps2_live_world_t *w;
  if (self == NULL || owner == NULL || owner->registry == NULL)
    return NULL;
  w = world_from_registry(owner->registry);
  if (w == NULL)
    return NULL;
  return spawn_unit_internal(w, owner->number, self->id, x, y, z, 0.0f, 2, -1, NULL);
}

static int live_signal_routes_valid(const ps2_live_signal_routes_t *routes) {
  if (routes == NULL)
    return live_error("missing native signal routing view");
  for (size_t slot = 0; slot < 9; ++slot)
    if (routes->slot_players[slot] >= 9)
      return live_error("native signal slot maps outside player flags");
  return 1;
}

int ps2_live_signal_assign_slots(ps2_live_signal_routes_t *routes,
                                  int slot_count, uint16_t comms_slot_count,
                                  const int32_t states[9], uint8_t orders[8]) {
  int32_t mapping[9] = {0}, assigned[9];
  uint8_t updated_orders[8], reserved[8] = {0};
  int count = 0;
  if (routes == NULL || states == NULL || orders == NULL ||
      slot_count < 0 || slot_count > 8)
    return live_error("invalid native signal slot setup inputs");
  for (int slot = 1; slot <= slot_count; ++slot)
    if (slot <= comms_slot_count && states[slot] == 2 &&
        (orders[slot - 1] < 1 || orders[slot - 1] > 9))
      return live_error("native human slot order outside player positions");
  memcpy(updated_orders, orders, sizeof updated_orders);
  for (int position = 0; position < 9; ++position)
    assigned[position] = -1;
  for (int slot = 1; slot < 9; ++slot) {
    if (slot <= comms_slot_count && states[slot] == 2 &&
        orders[slot - 1] > 0 && orders[slot - 1] <= 8)
      reserved[orders[slot - 1] - 1] = 1;
  }
  for (int slot = 1; slot <= slot_count; ++slot) {
    int32_t state = slot <= comms_slot_count ? states[slot] : 0;
    if (state == 2) {
      size_t position = orders[slot - 1] - 1u;
      if (assigned[position] == -1)
        assigned[position] = count++;
      mapping[slot] = assigned[position] + 1;
    } else if (state == 4) {
      size_t position = 0;
      while (position < 8 && (assigned[position] != -1 || reserved[position]))
        ++position;
      if (position == 8)
        return live_error("no native player position for AI slot");
      updated_orders[slot - 1] = (uint8_t)(position + 1);
      assigned[position] = count++;
      mapping[slot] = assigned[position] + 1;
    }
  }
  memcpy(routes->slot_players, mapping, sizeof mapping);
  memcpy(orders, updated_orders, sizeof updated_orders);
  return count;
}

int ps2_live_signal_mark_local(ps2_live_signal_routes_t *routes, int32_t player) {
  if (live_signal_routes_valid(routes) < 0)
    return -1;
  if (player < 1 || player > 8)
    return live_error("invalid native signal local player");
  for (size_t slot = 1; slot < 9; ++slot)
    if (routes->slot_players[slot] == player)
      routes->recipients[slot] = 1;
  return 1;
}

static void live_signal_store_word(uint8_t *out, uint32_t value) {
  for (unsigned byte = 0; byte < 4; ++byte)
    out[byte] = (uint8_t)(value >> (byte * 8u));
}

static uint32_t live_signal_load_word(const uint8_t *in) {
  return (uint32_t)in[0] | (uint32_t)in[1] << 8 |
         (uint32_t)in[2] << 16 | (uint32_t)in[3] << 24;
}

int ps2_live_signal_build_command(const ps2_live_signal_routes_t *routes,
                                   uint8_t command[32], float x, float y,
                                   int32_t context_id, uint8_t sender,
                                   uint8_t context_slot) {
  uint8_t packet[32] = {0};
  uint32_t word;
  if (live_signal_routes_valid(routes) < 0)
    return -1;
  if (command == NULL || sender > 8 || context_slot > 9 ||
      !isfinite(x) || !isfinite(y))
    return live_error("invalid native signal command input");
  packet[0] = 0x73;
  memcpy(&word, &context_id, sizeof word);
  live_signal_store_word(packet + 4, word);
  memcpy(&word, &x, sizeof word);
  live_signal_store_word(packet + 0x14, word);
  memcpy(&word, &y, sizeof word);
  live_signal_store_word(packet + 0x18, word);
  packet[0x1C] = sender;
  packet[0x1D] = context_slot;
  for (size_t slot = 1; slot < 9; ++slot) {
    int32_t player = routes->slot_players[slot];
    if (player > 0 && routes->recipients[slot] != 0)
      packet[player + 8] = 1;
  }
  memcpy(command, packet, sizeof packet);
  return 1;
}

int ps2_live_world_receive_signal_command(ps2_live_world_t *w,
                                           const ps2_live_signal_routes_t *routes,
                                           const uint8_t command[32]) {
  uint32_t word;
  int32_t context_id;
  float x, y;
  if (routes == NULL || command == NULL || command[0] != 0x73 ||
      command[0x1C] > 8 || command[0x1D] > 9)
    return live_error("invalid native received signal command");
  word = live_signal_load_word(command + 4);
  memcpy(&context_id, &word, sizeof context_id);
  word = live_signal_load_word(command + 0x14);
  memcpy(&x, &word, sizeof x);
  word = live_signal_load_word(command + 0x18);
  memcpy(&y, &word, sizeof y);
  return ps2_live_world_receive_signal(
      w, command[0x1C], command + 8, x, y, context_id,
      routes->muted[command[0x1D]] != 0);
}

static int live_release_command_marker(ps2_live_world_t *w, int32_t slot) {
  ps2_effect_t *effect = w->command_markers[slot];
  if (effect != NULL && (effect->flags & 4u) != 0 &&
      effect->graphic != NULL &&
      effect->graphic->id == w->command_marker_graphics[slot]) {
    if (ps2_func_260ED0(&w->effect_manager, effect) < 0)
      return -1;
    w->command_markers[slot] = NULL;
  }
  return 1;
}

int ps2_live_world_clear_command_markers(ps2_live_world_t *w) {
  if (w == NULL)
    return live_error("invalid command marker clear input");
  for (int32_t slot = 0; slot < 10; ++slot)
    if (live_release_command_marker(w, slot) < 0)
      return -1;
  w->command_marker_write = 0;
  return 1;
}

int ps2_live_world_emit_command_marker(ps2_live_world_t *w, int32_t graphic_id,
                                       uint32_t extra_flags, int32_t lifetime,
                                       float x, float y, int clear) {
  const ps2_graphic_t *graphic;
  ps2_effect_t *effect;
  int32_t slot;
  uint32_t flags = graphic_id == 0xB92 ? 0x23u : 0x22u;
  if (w == NULL || w->graphic_view.graphics == NULL ||
      w->command_marker_write < 0 || w->command_marker_write > 10 ||
      graphic_id < 0 || (size_t)graphic_id >= w->graphic_view.graphic_count ||
      !isfinite(x) || !isfinite(y))
    return live_error("invalid command marker emission input");
  graphic = w->graphic_view.graphics[graphic_id];
  if (graphic == NULL)
    return live_error("missing original command marker graphic");
  if (clear != 0) {
    if (ps2_live_world_clear_command_markers(w) < 0)
      return -1;
  } else {
    if (w->command_marker_write == 10)
      w->command_marker_write = 0;
    if (live_release_command_marker(w, w->command_marker_write) < 0)
      return -1;
  }
  slot = w->command_marker_write;
  flags |= extra_flags & 0xFFu;
  effect = ps2_func_260AB0(&w->effect_manager, graphic, 0, flags, lifetime,
                           x, y, 0.0f, &w->effect_emission_view);
  w->command_markers[slot] = effect;
  w->command_marker_graphics[slot] = graphic_id;
  ++w->command_marker_write;
  return effect != NULL ? 1 : live_error("native command marker emission failed");
}

int ps2_live_world_update_gather_flag(ps2_live_world_t *w) {
  const ps2_object_t *o;
  ps2_effect_t *flag;
  if (w == NULL || w->active_player < 0 ||
      (size_t)w->active_player >= w->registry.player_count)
    return live_error("invalid gather flag input");
  o = w->selected_count > 0 ? ps2_func_332E60(&w->registry, w->selected_ids[0]) : NULL;
  flag = w->gather_flag;
  if (o == NULL || o->master == NULL || o->master->type != GENIE_UNIT_BUILDING ||
      o->owner != &w->players[w->active_player] || o->state > 2 || o->f15B == 0 ||
      o->f168 == o->id || !(o->f15C >= 0.0f && o->f15C < (float)w->map_copy.width) ||
      !(o->f160 >= 0.0f && o->f160 < (float)w->map_copy.height))
    return ps2_func_261000(flag, 0);
  if (flag == NULL) {
    const ps2_graphic_t *graphic =
        w->graphic_view.graphics != NULL && w->graphic_view.graphic_count > 0xB92
            ? w->graphic_view.graphics[0xB92] : NULL;
    if (graphic == NULL)
      return live_error("missing original gather flag graphic");
    flag = ps2_func_260AB0(&w->effect_manager, graphic, 0, 0x13, 0, o->f15C, o->f160,
                           0.0f, &w->effect_emission_view);
    if (flag == NULL)
      return live_error("gather flag emission failed");
    w->gather_flag = flag;
  } else if ((flag->x != o->f15C || flag->y != o->f160) &&
             ps2_func_260FD0(&w->effect_manager, flag, o->f15C, o->f160, 0.0f) < 0)
    return -1;
  return ps2_func_261000(flag, 1);
}

int ps2_live_world_receive_signal(ps2_live_world_t *w, uint8_t sender,
                                  const uint8_t *recipients, float x, float y,
                                  int32_t context_id, int muted) {
  const ps2_object_t *context = NULL;
  float z = 0.0f;
  int created = 0;
  if (w == NULL || recipients == NULL || w->session == NULL ||
      w->session->world == NULL || w->registry.player_count == 0 ||
      w->registry.player_count > PS2_SCN_MAX_PLAYERS || (muted != 0 && muted != 1))
    return live_error("invalid signal receiver input");
  if (context_id != -1)
    context = ps2_func_332E60(&w->registry, context_id);
  if (context != NULL) {
    x = context->x;
    y = context->y;
    z = context->z;
  }
  if (!isfinite(x) || !isfinite(y) || !isfinite(z) || x < 0.0f || y < 0.0f ||
      x >= w->map_copy.width || y >= w->map_copy.height)
    return live_error("signal coordinates outside map");
  if (sender == w->active_player && live_play_sound_25D060(0) < 0)
    return -1;
  for (size_t p = 1; p < w->registry.player_count; ++p) {
    ps2_object_t *signal;
    if (recipients[p] == 0)
      continue;
    signal = spawn_unit_internal(w, (int)p, 0x112, x, y, z, 0.0f, 2, -1, NULL);
    if (signal == NULL)
      return live_error("failed creating native signal object");
    ++created;
    if (p == (size_t)w->active_player && !muted) {
      if (live_play_sound_25D060(0x4069) < 0)
        return -1;
      ps2_live_world_record_event(w, signal);
    }
  }
  return created;
}

static int live_index_reserve(ps2_live_world_t *w, size_t player,
                              size_t category, size_t needed) {
  size_t capacity = w->player_index_capacities[player][category];
  size_t new_capacity = capacity == 0 ? 16 : capacity;
  ps2_object_index_record_t *records;
  if (needed > PS2_LIVE_INDEX_CAPACITY)
    return live_error("explored object index capacity exceeded");
  while (new_capacity < needed) {
    if (new_capacity > PS2_LIVE_INDEX_CAPACITY / 2) {
      new_capacity = PS2_LIVE_INDEX_CAPACITY;
      break;
    }
    new_capacity *= 2;
  }
  if (new_capacity == capacity)
    return 1;
  records = realloc(w->player_index_records[player][category],
                    new_capacity * sizeof(*records));
  if (records == NULL)
    return live_error("OOM growing explored object index");
  w->player_index_records[player][category] = records;
  w->player_index_capacities[player][category] = new_capacity;
  return 1;
}

static int live_index_add(ps2_live_world_t *w, size_t p, const ps2_object_t *obj) {
  uint8_t category = obj->master->f91;
  if (category < PS2_LIVE_INDEX_CATEGORIES) {
    int32_t count = w->player_index_counts[p][category];
    if (count < 0 || count >= PS2_LIVE_INDEX_CAPACITY)
      return live_error("explored object index full or invalid");
    if (live_index_reserve(w, p, category, (size_t)count + 1) < 0)
      return -1;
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
 * player's exploration batch with 208380. The minimap update 1A3640 clears the
 * allied batch after drawing it; this port draws the minimap from the fog, so
 * the batch only has to be cleared or it would grow for the whole game. */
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
    if (ps2_func_208380(&pl->explored_tiles) < 0 ||
        ps2_func_208380(&pl->allied_explored_tiles) < 0)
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
                          2, -1, NULL);
  if (*projectile != NULL)
    return 1;
  /* 367230: with 200 missiles in the air the shot is simply lost. */
  for (int i = 0; i < PS2_POOL_TYPE60_COUNT; ++i)
    if (w->object_pool.type60[i].pool_type == 0)
      return live_error("could not spawn projectile");
  return 1;
}

static int live_create_object_A4(ps2_object_player_t *player, int32_t id, float x,
                                 float y, float z, ps2_object_t **out) {
  ps2_live_world_t *w =
      player != NULL ? world_from_registry(player->registry) : NULL;
  if (w == NULL || out == NULL)
    return live_error("invalid original player vt+A4");
  *out = spawn_unit_internal(w, player->number, (int16_t)id, x, y, z, 0.0f, 2, -1,
                             NULL);
  return 1;
}

/* 2F9F30, the messages of monks and repairs. */
static int live_work_notice(void *game, int32_t message, int32_t player,
                            int32_t value, int32_t object, int32_t a5) {
  ps2_live_world_t *w = game;
  ps2_object_t *o;
  int id;
  (void)a5;
  if (w == NULL)
    return live_error("missing original game for a work notice");
  switch (message) {
  case 0x7B: /* somebody converted one of ours, or is trying to */
  case 0x89:
    if (value != w->active_player || (message == 0x7B && player == value))
      return 1;
    if (live_play_sound_25D060(message == 0x7B ? 0x4033 : 0x4036) < 0)
      return -1;
    if ((o = ps2_func_332E60(&w->registry, object)) != NULL &&
        w->players[value].fBA6 != 2)
      ps2_live_world_record_event(w, o);
    return 1;
  case 0x88: /* the site of a farm or trap is taken */
    if ((o = ps2_func_332E60(&w->registry, object)) == NULL || o->owner == NULL)
      return live_error("missing original object of a work notice");
    if (player == w->active_player) {
      if (live_warn(w, 3094) < 0)
        return -1;
      ps2_live_world_record_event(w, o);
    }
    return o->owner->vtable->notify_event(o->owner, o->owner->number, o->owner->number,
                                          0x88, (int16_t)o->id, 0, 0) < 0 ? -1 : 1;
  case 0x6B: id = 3018; break;
  case 0x76: id = 3047; break;
  case 0x77: id = value == 2 ? 3086 : value == 1 ? 3087 : 3048; break;
  case 0x78: id = 3049; break;
  case 0x79: id = 3050; break;
  case 0x81: id = 3063; break;
  case 0x87: id = 3093; break;
  default:
    return live_error("unbound original work notice");
  }
  if (player != w->active_player)
    return 1;
  if (live_play_sound_25D060(0x4028) < 0)
    return -1;
  snprintf(w->chat_text, sizeof w->chat_text, "%s", ps2_ui_string((unsigned)id));
  w->instruction_timer_ms = PS2_LIVE_CHAT_MS;
  w->audio_events |= PS2_LIVE_AUDIO_BANNER;
  return ps2_live_world_record_message(w, w->chat_text) < 0 ? -1 : 1;
}

/* Monks and repair: player vt+A4 and vt+78, target vt+98, +214 and +370. */
static int live_relic_vtA4(ps2_object_player_t *player, int32_t id, int32_t a2,
                           float x, float y, float z, ps2_object_t **out) {
  (void)a2;
  return live_create_object_A4(player, id, x, y, z, out);
}

static int live_convert_vtA4(ps2_object_player_t *player, int32_t id, int32_t a2,
                             float x, float y, float z) {
  ps2_object_t *made;
  (void)a2;
  return live_create_object_A4(player, id, x, y, z, &made);
}

static int live_player_vt78(ps2_object_player_t *player, int32_t id, float value) {
  return ps2_func_2E2950(player, player->tribe_resources, (int16_t)id, value);
}

static int live_object_vt214(ps2_object_t *o) { /* 279670 */
  if (o->f124 <= 0)
    return 0;
  --o->f124;
  return 1;
}

/* Mended with nothing left to pay (1) or not enough of it (2). */
static int live_mend(ps2_object_t *o, ps2_object_player_t *player, float amount,
                     uint32_t skip_population, int *paid) {
  const int r = ps2_func_2E03F0(player, o->master->id,
                                amount / (float)(o->master->hitpoints * 2), skip_population);
  *paid = r > 0;
  return r < 0 ? -1 : 1;
}

static float live_mend_limit(const ps2_object_t *o, float amount) {
  const float most = (float)o->master->hitpoints;
  return most < o->hitpoints + amount ? most - o->hitpoints : amount;
}

static float live_mend_by_time(const ps2_object_t *o, float amount) {
  return live_mend_limit(o, (amount * (float)o->master->hitpoints) /
                                (float)o->master->build_time);
}

static int live_277D50(ps2_object_t *o, float amount) {
  int paid;
  if (!live_ship_class(o->master->unit_class))
    return ps2_func_268FB0(o, amount);
  amount = live_mend_by_time(o, amount);
  if (live_mend(o, o->owner, amount, 1, &paid) < 0)
    return -1;
  return paid ? ps2_func_268FB0(o, amount) : 2;
}

static int live_object_vt98(ps2_object_t *o, float amount) {
  int paid;
  if (o == NULL || o->master == NULL || o->owner == NULL || o->master->type < 70)
    return live_error("invalid original vt+98 object");
  if (o->master->type != 80)
    return live_277D50(o, amount);
  amount = live_mend_by_time(o, amount); /* 26C3C0 */
  if (live_mend(o, o->owner, amount, 0, &paid) < 0)
    return -1;
  return paid ? live_277D50(o, amount) : 2;
}

static int live_repair_vt98(ps2_object_t *o, float amount, int32_t *result) {
  return (*result = live_object_vt98(o, amount)) < 0 ? -1 : 1;
}

static int live_277E50(ps2_object_t *o, ps2_object_player_t *player, float amount) {
  const int c = o->master->unit_class;
  int paid;
  if (!live_ship_class(c) && c != 0xD && c != 0x33 && c != 0x36 && c != 0x37)
    return ps2_func_268FB0(o, amount);
  amount = live_mend_limit(o, amount);
  if (live_mend(o, player, amount, 1, &paid) < 0)
    return -1;
  return paid ? ps2_func_268FB0(o, amount) : 2;
}

/* 26C480: a building of several parts is mended whole, from its main part. */
static int live_repair_vt370(ps2_object_t *o, ps2_object_player_t *player,
                             int32_t whole, float amount, int32_t *result) {
  int paid;
  if (o == NULL || o->master == NULL || o->master->type < 70 || player == NULL)
    return live_error("invalid original vt+370 object");
  if (o->master->type != 80 || o->master->unit_class == 0x33 ||
      o->master->unit_class == 0x36)
    return (*result = live_277E50(o, player, amount)) < 0 ? -1 : 1;
  if (whole != 0 && o->f130 != NULL)
    return live_repair_vt370(o->f130, player, 1, amount, result);
  for (int i = 0; i < 4; ++i)
    if (o->child[i] != NULL &&
        live_repair_vt370(o->child[i], player, 0, amount, result) < 0)
      return -1;
  amount = live_mend_limit(o, amount);
  if (live_mend(o, player, amount, 1, &paid) < 0)
    return -1;
  return (*result = paid ? live_277E50(o, player, amount) : 2) < 0 ? -1 : 1;
}

static int live_repair_vt1D4(ps2_object_t *o, const int32_t from[2],
                             const int32_t to[2], int32_t out[2], int32_t a4,
                             int32_t a5, int32_t terrain, int32_t *result) {
  ps2_live_world_t *w = world_from_object(o);
  (void)a4;
  (void)a5;
  if (w == NULL)
    return -1;
  *result = live_shore_1DE850(w, o, from[0], from[1], to[0], to[1], out, terrain);
  return *result < 0 ? -1 : 1;
}

static int32_t live_func_1AAB30(void) { return (int32_t)ps2_func_1AAB30(); }

/* -------------------------------------------------------------------------
 * Vtable + View initialization
 * ------------------------------------------------------------------------- */

static int live_can_afford_legacy(ps2_object_player_t *player, int32_t id,
                                  float f12) {
  const ps2_object_master_t *m;
  int i;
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

static int live_func_2E03F0(ps2_object_player_t *player, int32_t id,
                            int32_t skip_population, float quantity) {
  uint16_t low = (uint16_t)id;
  int16_t native_id;
  memcpy(&native_id, &low, sizeof native_id);
  return ps2_func_2E03F0(player, native_id, quantity, (uint32_t)skip_population);
}

static int live_init_collision(ps2_live_world_t *w) {
  ps2_path_collision_search_view_t *s = &w->collision_search;
  int i;
  /* 1ED150 reserves the four map-edge records consumed by 1EF450. */
  for (i = 0; i < 4; ++i) {
    w->obs_view->query_boundaries[i] = ps2_func_1F2320(w->obs_pool);
    if (w->obs_view->query_boundaries[i] == NULL)
      return -1;
  }
  w->collision_candidates.banks[0].sentinel = &w->collision_sentinels[0];
  w->collision_candidates.banks[1].sentinel = &w->collision_sentinels[1];
  w->collision_candidates.pool = w->collision_candidate_pool;
  w->collision_candidates.pool_count = 256;
  w->collision_candidates.pool_used = &w->collision_pool_used;
  w->collision_query.obstructions = w->obs_view;
  w->collision_query.initial_records = w->collision_query_records;
  w->collision_query.initial_record_slots = 256;
  w->collision_polygons.initial_polygons = w->collision_polygon_slots;
  w->collision_polygons.initial_polygon_slots = 256;
  w->collision_polygons.pool = w->collision_polygon_pool;
  w->collision_polygons.pool_count = 256;
  w->collision_polygons.shared = &w->collision_polygon_shared;
  w->collision_ignored.initial_storage = w->collision_ignored_ids;
  w->collision_ignored.initial_storage_count = 64;
  w->collision_input.bank = &w->collision_polygons;
  w->collision_input.grid = &w->obs_grid;
  w->collision_input.map_objects = w->map_objects;
  w->collision_input.ignored = &w->collision_ignored;
  for (i = 0; i < 4; ++i)
    w->collision_input.bounds[i] = -1;
  for (i = 0; i < 8; ++i)
    if (ps2_func_1FD400(&w->collision_routes[i], -1) == NULL)
      return -1;
  s->candidates = &w->collision_candidates;
  s->query = &w->collision_query;
  s->input = &w->collision_input;
  s->registry = &w->registry;
  s->ignored = &w->collision_ignored;
  s->routes[0] = &w->collision_routes[0];
  s->routes[1] = &w->collision_routes[4];
  s->route_slots[0] = s->route_slots[1] = 4;
  s->limit = 64;
  w->collision_ready = 1;
  return 1;
}

static void live_release_collision(ps2_live_world_t *w) {
  int i;
  if (!w->collision_ready)
    return;
  for (i = 0; i < 8; ++i)
    (void)ps2_func_1FDFC0(&w->collision_routes[i]);
  for (i = 0; i < 256; ++i)
    (void)ps2_func_1E4090(&w->collision_polygon_pool[i],
                          &w->collision_polygon_shared);
  for (i = 0; i < 2; ++i)
    if (w->collision_candidates.banks[i].closed.owned)
      free(w->collision_candidates.banks[i].closed.items);
  if (w->collision_candidates.recycled.owned)
    free(w->collision_candidates.recycled.items);
  w->collision_ready = 0;
}

static void init_vtables_and_views(ps2_live_world_t *w) {
  int k;
  w->axis[0] = 0.0f;
  w->axis[1] = 1.0f;
  w->axis[2] = 0.0f;
  /* The grid gate requires a populated cache; an empty cache misses into a
   * straight segment through obstacles. */
  w->grid_enabled = w->path_cache != NULL;
  w->polygon_enabled = w->collision_ready;
  w->tile_enabled = 1;

  w->player_vtable.add = ps2_func_2077B0;
  w->player_vtable.remove = ps2_func_207890;
  w->player_vtable.add_resource = ps2_tribe_add_resource;
  w->player_vtable.notify_tile = ps2_func_2E6EA0;
  w->player_vtable.is_ally = ps2_func_202B90;
  w->player_vtable.is_enemy = ps2_func_202B20;
  w->player_vtable.notify_event = live_player_notify_2E2050;
  w->player_vtable.notify_location = ps2_func_2E1870;
  w->player_vtable.upgrade = live_player_upgrade_2E4140;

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
  w->group_view.motion = &w->motion_tick_view;
  w->group_view.range_124 = live_attack_query_124;
  w->group_view.ops = &w->group_ops;
  w->group_ops.context = w;
  w->group_ops.behavior_vt5C = live_behavior_vt5C;
  w->group_ops.command = live_group_command;
  w->group_ops.order = live_group_order;
  w->group_ops.stop = live_group_stop;
  w->group_ops.stand = live_group_stand;
  w->group_ops.walk = live_group_walk;
  w->group_ops.tick = live_group_tick;
  w->group_ops.place = live_group_place;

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
  w->unit_vtable.remove_attachment = live_garrison_remove;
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
  w->unit_vtable.upgrade_master = live_upgrade_master_6C;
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

  w->unit_vtable.diplomacy_changed = live_diplomacy_changed_278590;
  w->building_vtable = w->unit_vtable;
  w->building_vtable.diplomacy_changed = live_diplomacy_changed_26F910;
  w->building_vtable.motion_member_id = ps2_func_2719E0;
  w->building_vtable.get_behavior = live_get_behavior_164;
  w->building_vtable.work_state = ps2_func_26EC90;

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
  w->action_methods.upgrade_master = ps2_func_13C0D0;
  w->action_methods.upgrade_graphics = live_action_upgrade_graphics_method;


  w->graphic_sound_view.sounds = w->sound_slots;
  w->graphic_sound_view.sound_count =
      sizeof(w->sound_slots) / sizeof(w->sound_slots[0]);
  w->graphic_sound_view.playback = &w->sound_view;
  w->object_audio_view.game_world = &w->registry;
  w->object_audio_view.viewport_height = 1;
  w->object_audio_view.map_f8ECE = w->session->reveal_map != 2;
  w->graphic_sound_view.object_audio = &w->object_audio_view;
  w->sprite_creation_view.statics = &w->static_sprites;
  w->sprite_creation_view.animated = &w->animated_sprites;
  w->sprite_creation_view.nodes = &w->sprite_nodes;
  w->sprite_creation_view.sounds = &w->graphic_sound_view;

  w->graphic_view.sprites = &w->sprite_creation_view;
  w->graphic_view.graphics = ps2_graphic_table_references(w->session->graphics);
  w->graphic_view.graphic_count = GENIE_MAX_GRAPHICS;

  w->damage_view.graphics = &w->graphic_view;
  w->damage_view.scale_x = PS2_SCN_SCALE_X;
  w->damage_view.scale_y = PS2_SCN_SCALE_Y;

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
  w->derived_motion_view.effects = &w->effect_manager;
  w->derived_motion_view.emission = &w->effect_emission_view;

  w->effect_world_view.map = &w->map_copy;
  w->effect_world_view.tile_heads = w->effect_tile_heads;
  w->effect_world_view.tile_count =
      (size_t)w->map_copy.width * (size_t)w->map_copy.height;
  w->effect_world_view.scale_x = PS2_SCN_SCALE_X;
  w->effect_world_view.scale_y = PS2_SCN_SCALE_Y;
  w->effect_audio_view.viewport_height = 1;
  w->effect_audio_view.graphics = &w->graphic_sound_view;
  w->effect_emission_view.audio = &w->effect_audio_view;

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
  /* 1FEE40 leaves the three terrain overrides (+CE83C..CE844) at -1: with any
   * other value 1FF060 lets units onto blocked tiles that anchor no object. */
  for (int i = 128; i < 131; ++i)
    w->collected_ids[i] = -1;
  w->tile_search_view.diagonal_costs = w->math.diagonal_costs;
  w->tile_search_view.diagonal_slots = PS2_DIAGONAL_COSTS_LEN;
  w->tile_search_view.budget = 2000;
  w->tile_search_view.member_id_slots = 2 * PS2_GROUP_SPLIT; /* 26A300 */

  w->motion_tick_view.owner_world = &w->path_world_view;
  w->motion_tick_view.game_world = &w->path_world_view;
  w->motion_tick_view.game_registry = &w->registry;
  w->motion_tick_view.tile = &w->tile_search_view;
  w->motion_tick_view.collision =
      w->collision_ready ? &w->collision_search : NULL;
  w->motion_tick_view.segment = &w->segment_query_view;
  w->motion_tick_view.point = &w->point_query_view;
  w->motion_tick_view.terrain = &w->region_view;
  w->motion_tick_view.cache = ps2_path_cache_view(w->path_cache);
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
  w->combat_damage_view.map_objects = w->map_objects;
  w->combat_damage_view.spawn_projectile = live_spawn_projectile;
  w->combat_damage_view.create_object = live_create_object_A4;
  w->combat_damage_view.world_time_ms = &w->world_time_ms;
  w->combat_damage_view.full_counts = w->session->rules >= PS2_RULES_COUNTS;
  w->combat_damage_view.give_to_gaia = live_give_to_gaia;
  w->combat_damage_view.razed_event = live_razed_event;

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
  w->terrain_update_view.terrain = &w->terrain_map_view;
  w->terrain_update_view.terrain_count = GENIE_MAX_TERRAINS;
  w->terrain_update_view.objects = w->map_objects;
  w->terrain_update_view.game_mode = w->game_mode;
  w->building_terrain_view.updates = &w->terrain_update_view;
  w->building_terrain_view.map_f8ECE = w->object_audio_view.map_f8ECE;
  w->update_view.building_terrain = &w->building_terrain_view;
  w->init_view.building_terrain = &w->building_terrain_view;
  w->action_queue_view.terrain = &w->terrain_map_view;
  w->action_queue_view.create_rge_task_action = ps2_func_138F90;
  w->action_queue_view.create_tribe_task_action = ps2_func_27FF20;
  w->action_queue_view.master_change = &w->master_change_view;
  w->neighbor_maps[0] = w->map_objects;
  w->neighbor_view.maps = w->neighbor_maps;
  w->neighbor_view.map_count = 1;
  w->neighbor_view.sprites = &w->sprite_creation_view;
  w->action_queue_view.neighbors = &w->neighbor_view;
  w->action_queue_view.factory = &w->action_factory_view;

  w->action_factory_view.func_34B350 = live_func_34B350;
  w->action_factory_view.k6A = &w->action_k6A_view;
  w->action_factory_view.game = w;
  w->action_factory_view.game_2FEAA0 = live_game_2FEAA0;

  w->action_k3_view.queue = &w->action_queue_view;
  w->action_k3_view.world_step = &w->path_world_view.step;
  w->action_k3_view.func_34AF70 = live_action_34AF70;

  w->action_attack_view.group_fEC = live_group_fEC;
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
  w->action_missile_view.effects = &w->effect_manager;
  w->action_missile_view.emission = &w->effect_emission_view;
  w->action_missile_view.emit_effect = ps2_func_260AB0;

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
  w->action_make_view.game_vt44 = live_native_training_game_notification;
  w->action_make_view.func_332DA0 = live_selector_332DA0;
  w->action_make_view.func_1AAB30 = live_func_1AAB30;
  w->action_make_view.func_271B40 = live_building_exit_271B40;
  w->action_make_view.func_207AB0 = ps2_func_207AB0;
  w->action_make_view.func_2E6C60 = ps2_func_2E6C60;
  w->action_make_view.func_2E04D0 = ps2_func_2E04D0;
  w->action_make_view.func_1EC080 = live_make_find_1EC080;
  w->action_make_view.player_vt168 = live_player_2E1930;
  w->action_make_view.object_vt20C = live_building_vt20C;
  w->action_make_view.object_vtE4 = live_object_vtE4;
  w->action_make_view.object_vt300 = live_object_vt300;
  w->action_make_view.object_vtA8 = live_object_vtA8;
  w->action_make_view.terrain = &w->terrain_map_view;
  w->action_make_view.func_269E50 = live_unload_269E50;
  w->action_make_view.func_26A0C0 = live_unload_26A0C0;
  w->action_make_view.func_1CF350 = live_unload_1CF350;
  w->action_make_view.func_2697C0 = live_unload_2697C0;

  w->action_k6A_view.queue = &w->action_queue_view;
  w->action_k6A_view.game_world = &w->registry;
  w->action_k6A_view.world_step = &w->path_world_view.step;
  w->action_k6A_view.game_vt44 = live_work_notice;
  w->action_k6A_view.target_vt17C = live_target_vt17C;
  w->action_k6A_view.distance_4E35E8 = &w->distance_4E35E8;
  w->action_k6A_view.game = w;
  w->action_k6A_view.owner_vt2E4 = live_gather_2E4;
  w->action_k6A_view.target_vt98 = live_repair_vt98;
  w->action_k6A_view.target_vt370 = live_repair_vt370;
  w->action_k6A_view.owner_vt1D4 = live_repair_vt1D4;

  w->owner_change_view.graphics = &w->graphic_view;
  w->owner_change_view.damage = &w->damage_view;
  w->owner_change_view.queue = &w->action_queue_view;
  w->owner_change_view.behavior_vt5C = live_behavior_vt5C;
  w->owner_change_view.game = w;
  w->owner_change_view.app_f9BC = &live_app_f9BC;
  w->owner_change_view.game_notify = live_owner_change_notify;
  w->owner_change_view.production = &w->production_cancel_view;

  w->action_k6B_view.queue = &w->action_queue_view;
  w->action_k6B_view.world_step = &w->path_world_view.step;
  w->action_k6B_view.owner_vtB8 = live_k6B_vtB8;
  w->action_k6B_view.owner_vt58 = live_object_vt58_player;
  w->action_k6B_view.game_world = &w->registry;
  w->action_k6B_view.game = w;
  w->action_k6B_view.game_panel_38 = live_game_panel;
  w->action_k6B_view.game_panel_3C = live_game_panel_3C;
  w->action_k6B_view.flare_31A160 = live_flare_31A160;
  w->action_k6B_view.play_sound_25D060 = live_play_sound_25D060;
  w->action_k6B_view.notify_3074B0 = live_notify_3074B0;
  w->action_k6B_view.message_252D40 = live_message_252D40;

  w->action_k67_view.queue = &w->action_queue_view;
  w->action_k67_view.world_step = &w->path_world_view.step;
  w->action_k67_view.game_f9C4 = &w->game_f9C4;
  w->action_k67_view.game = w;
  w->action_k67_view.game_vt44 = live_work_notice;
  w->action_k67_view.func_14BDC0 = live_14BDC0;
  w->action_k67_view.func_332DA0 = live_selector_332DA0;
  w->action_k67_view.owner_vt2E4 = live_gather_2E4;
  w->action_k67_view.func_1AAB30 = live_func_1AAB30;
  w->action_k67_view.game_1468_1064 = &w->event_panel;
  w->action_k67_view.func_3074B0 = live_notify_3074B0;
  w->action_k67_view.player_vtA4 = live_convert_vtA4;
  w->action_k67_view.player_vt78 = live_player_vt78;
  w->action_k67_view.object_vt58 = live_object_vt58_player;
  w->action_k67_view.object_vt214 = live_object_vt214;
  w->action_k67_view.object_vt98 = live_object_vt98;
  w->action_research_view = w->action_k67_view;
  w->action_research_view.game = w;
  w->action_research_view.game_vt44 = live_research_game_notification;
  w->action_research_view.func_2D3790 = live_research_progress_2D3790;
  w->action_research_view.func_2D4110 = live_research_cancel_2D4110;
  w->action_research_view.func_2D3EA0 = live_research_admission_2D3EA0;
  w->action_research_view.world_f31 = &w->native_world_f31;
  w->action_research_view.player_vt170 = live_research_cancel_notification_2E1980;
  w->action_research_view.player_vt174 = live_research_complete_notification_2E1990;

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
  w->action_k7A_view.game = w;
  w->action_k7A_view.game_44 = live_victory_notice;
  w->action_k7A_view.game_1888B0 = live_wonder_time_1888B0;
  w->action_k7A_view.player_204AF0 = live_player_wins_204AF0;
  w->action_k7A_view.game_world_f32 = &w->victory.reason;
  w->action_k7A_view.object_94 = live_object_94;
  w->action_k7A_view.object_A0 = live_attack_query_A0;
  w->action_k7A_view.object_150 = live_gather_150;
  w->action_k7A_view.object_2E4 = live_gather_2E4;
  w->action_k7A_view.player_60 = live_player_vt60;

  w->action_k7C_view.queue = &w->action_queue_view;
  w->action_k7C_view.game_f9C4 = &w->game_f9C4;
  w->action_k7C_view.world_step = &w->path_world_view.step;
  w->action_k7C_view.game_vt44 = live_relic_vt44;
  w->action_k7C_view.game = w;
  w->action_k7C_view.object_vt7C = live_state7_7C;
  w->action_k7C_view.object_vt124 = live_attack_query_124;
  w->action_k7C_view.behavior_1C = live_behavior_queue_1C;

  w->action_k87_view.queue = &w->action_queue_view;
  w->action_k87_view.world_step = &w->path_world_view.step;
  w->action_k87_view.sprites_30 = live_sprites_30;
  w->action_k87_view.object_vtE4 = live_object_vtE4;
  w->action_k87_view.object_vtE0 = live_capacity_275F70;
  w->action_k87_view.object_vt58 = live_object_vt58_player;
  w->action_k87_view.func_25F6E0 = live_sound_dummy;
  w->action_k87_view.player_vtA4 = live_relic_vtA4;
  w->action_k87_view.func_26A700 = live_object_26A700;

  w->action_core_a_view.game_f9C4 = &w->game_f9C4;
  w->action_core_a_view.game = w;
  w->action_core_a_view.game_vt48 = live_game_vt48;
  w->action_core_a_view.object_vtE0 = live_capacity_275F70;
  w->action_core_a_view.target_vt17C = live_target_vt17C;
  w->action_core_a_view.func_34B350 = live_func_34B350;
  w->action_core_a_view.func_3478D0 = live_gather_walk;
  w->action_core_a_view.func_347A10 = live_gather_stand;
  w->action_core_a_view.owner_vt158 = live_object_vt158;
  w->action_core_a_view.owner_vt150 = live_gather_150;
  w->action_core_a_view.target_vt58 = live_object_vt58_player;
  w->action_core_a_view.half_sine = w->math.half_sine;
  w->action_core_a_view.func_34E890 = ps2_func_34E890;
  w->action_core_a_view.target_vt10C = live_step_13B3E0;
  w->action_core_a_view.target_vt110 = live_heading_13B380;

  w->action_core_b_view.game_world = &w->registry;
  w->action_core_b_view.func_1D7BB0 = live_unload_1D7BB0;
  w->action_core_b_view.func_1D2C70 = live_unload_1D2C70;
  live_unload_world = w;
  w->action_core_b_view.game = w;
  w->action_core_b_view.game_vt44 = live_work_notice;
  w->event_panel = w;
  w->action_core_b_view.func_2E03F0 = live_func_2E03F0;
  w->action_core_b_view.player_vt164 = live_make_refusal_2E1920;
  w->action_core_b_view.behavior_1C = live_behavior_vt1C;
  w->action_core_b_view.func_25F6E0 = live_sound_dummy;

  w->action_dispatch_view.queue = &w->action_queue_view;
  w->action_dispatch_view.k3 = &w->action_k3_view;
  w->action_dispatch_view.gather = &w->action_gather_view;
  w->action_dispatch_view.missile = &w->action_missile_view;
  w->action_dispatch_view.attack = &w->action_attack_view;
  w->action_dispatch_view.make = &w->action_make_view;
  w->action_dispatch_view.k67 = &w->action_research_view;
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
  w->action_dispatch_view.begin_24[0x67] = live_research_begin_363590;
  w->action_dispatch_view.state_64[0x67] = live_research_state_363670;
  w->action_dispatch_view.cleanup_68[0x67] = live_research_cleanup_363460;
  w->action_dispatch_view.begin_24[0x68] = ps2_func_354D20;
  w->action_dispatch_view.state_64[0x68] = ps2_func_355540;
  w->action_dispatch_view.cleanup_68[0x68] = ps2_func_354C30;
  w->action_dispatch_view.begin_24[0x69] = ps2_func_359760;
  w->action_dispatch_view.state_64[0x69] = ps2_func_3597F0;
  w->action_dispatch_view.begin_24[0x6A] = ps2_func_3602D0;
  w->action_dispatch_view.state_64[0x6A] = ps2_func_360320;
  w->action_dispatch_view.cleanup_68[0x6A] = ps2_func_360190;
  w->action_dispatch_view.begin_24[0x6B] = live_action_k6B_begin;
  w->action_dispatch_view.state_64[0x6B] = live_action_k6B_state;
  w->action_dispatch_view.begin_24[0x78] = live_action_k78_begin;
  w->action_dispatch_view.state_64[0x78] = live_action_k78_state;
  w->action_dispatch_view.cleanup_68[0x78] = live_action_k78_cleanup;
  w->action_dispatch_view.begin_24[0x6E] = live_action_k6E_begin;
  w->action_dispatch_view.state_64[0x6E] = live_action_k6E_state;
  w->action_dispatch_view.cleanup_68[0x66] = live_action_k66_cleanup;
  w->action_dispatch_view.begin_24[0x6F] = live_action_k6F_begin;
  w->action_dispatch_view.state_64[0x6F] = live_action_k6F_state;
  w->action_dispatch_view.cleanup_68[0x6F] = live_action_k6F_cleanup;
  w->action_dispatch_view.begin_24[0x7C] = live_action_k7C_begin;
  w->action_dispatch_view.state_64[0x7C] = live_action_k7C_state;
  w->action_dispatch_view.cleanup_68[0x7C] = live_action_k7C_cleanup;
  w->action_dispatch_view.begin_24[0x7D] = live_action_k7C_begin;
  w->action_dispatch_view.state_64[0x7D] = live_action_k7C_state;
  w->action_dispatch_view.cleanup_68[0x7D] = live_action_k7C_cleanup;
  w->action_dispatch_view.begin_24[0x84] = ps2_func_35E680;
  w->action_dispatch_view.state_64[0x84] = ps2_func_35E6A0;
  w->action_dispatch_view.cleanup_68[0x84] = ps2_func_35E600;
  w->action_dispatch_view.begin_24[0x88] = ps2_func_35E680; /* 35D090 */
  w->action_dispatch_view.state_64[0x88] = ps2_func_35D0B0;
  w->action_dispatch_view.cleanup_68[0x88] = ps2_func_35E600; /* 35D010 */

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
  w->update_view.retire_object = live_retire_object;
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

/* The masters belong to the session and outlive the world. */
static const struct ps2_object_task_methods live_task_methods = {
    .select = ps2_func_305F30, .filter = ps2_func_2CC660};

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
        tl->methods = &live_task_methods;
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
    }
  }
  if(p != 0) {
    w->player_master_tables[p] = calloc(1, sizeof(*w->player_master_tables[p]));
    if(w->player_master_tables[p] == NULL)
      return live_oom("could not allocate native player master table",
                      sizeof(*w->player_master_tables[p]));
    if(ps2_object_master_table_clone(w->player_master_tables[p], &civ->masters) < 0)
      return live_oom("could not construct native player master copies",
                      PS2_OBJECT_MASTER_LIMIT * sizeof(ps2_object_master_t));
  }
  for(i = 0; i < PS2_OBJECT_MASTER_LIMIT; ++i)
    w->civ_masters[p][i] = p == 0 ? civ->masters.master[i] :
      w->player_master_tables[p]->master[i];
  w->players[p].master = w->civ_masters[p];
  w->players[p].master_count = PS2_OBJECT_MASTER_LIMIT;
  return 0;
}

int ps2_live_world_upgrade_unit(ps2_live_world_t *w, int player,
                                int16_t from_id, int16_t to_id) {
  ps2_technology_player_upgrade_view_t view = {0};
  int result;
  if(w == NULL || player < 0 || player >= PS2_SCN_MAX_PLAYERS ||
     from_id < 0 || to_id < 0 || (size_t)from_id >= w->players[player].master_count ||
     (size_t)to_id >= w->players[player].master_count)
    return live_error("invalid native live player upgrade request");
  if(player == 0) {
    ps2_object_civ_t *civ = mutable_player_civ(w, 0);
    if(civ == NULL) return live_error("missing Gaia upgrade master table");
    view.masters = &civ->masters;
  } else {
    view.masters = w->player_master_tables[player];
  }
  if(view.masters == NULL)
    return live_error("missing isolated live upgrade master table");
  view.cargo_capacity = w->players[player].master_count;
  view.cargo_records = calloc(view.cargo_capacity, sizeof(*view.cargo_records));
  view.cargo_attacks = calloc(view.cargo_capacity, sizeof(*view.cargo_attacks));
  if(view.cargo_records == NULL || view.cargo_attacks == NULL) {
    free(view.cargo_records); free(view.cargo_attacks);
    return live_error("native upgrade cargo view allocation failed");
  }
  view.queue = &w->action_queue_view;
  result = ps2_func_2E4140(&w->players[player], from_id, to_id, &view);
  free(view.cargo_records); free(view.cargo_attacks);
  return result;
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

static int live_technology_upgrade(void *player, int16_t from, int16_t to) {
  return live_player_upgrade_2E4140(player, from, to);
}

static int live_technology_add_resource(void *player, int16_t id,
                                        float amount, uint32_t mode) {
  return ps2_tribe_add_resource(player, id, amount, mode);
}

static int live_technology_is_ally(void *player, int32_t other, int *result) {
  int ally = ps2_func_202B90(player, other);
  if(ally < 0) return -1;
  *result = ally;
  return 1;
}

static const ps2_tribe_panel_view_t *live_native_primary_panel(void *self) {
  return ((ps2_live_world_t *)self)->native_primary_panel;
}

static const ps2_tribe_panel_view_t *live_native_secondary_panel(void *self) {
  return ((ps2_live_world_t *)self)->native_secondary_panel;
}

static int live_native_resource_notification(void *self, int32_t event,
                                              int32_t argument, int32_t a3,
                                              int32_t t0, int32_t t1) {
  ps2_live_world_t *w = self;
  (void)a3; (void)t0; (void)t1;
  if(w != NULL && event == 139 && w->native_primary_panel == NULL &&
     argument >= 0 && argument < (int32_t)w->registry.player_count) {
    const int enemy = w->player_vtable.is_enemy(&w->players[argument], w->active_player);
    if(enemy < 0)
      return -1;
    return enemy == 0 ? 1 : live_say(w, ps2_ui_string(3099));
  }
  /* The live renderer polls fields; it has no original game panel. */
  if((event == 128 || event == 139) && w->native_primary_panel == NULL)
    return 1;
  return live_error("unbound original game-panel resource notification");
}

/* 2E0630: the ages before the one asked for, each with what depends on it.
 * Attributes 58 and 23..25 hold the research of the dark age, castle,
 * imperial and feudal. */
static int live_start_age_2E0630(ps2_live_world_t *w, int p, int32_t age) {
  static const struct { int32_t age, before; int8_t hold, grant; } steps[] = {
      {0x19, 0, 25, 58}, {0x17, 0x19, 23, 25}, {0x18, 0x17, 24, 23}, {0x27, 0x18, -1, 24}};
  ps2_technology_view_t *view = &w->native_tech_views[p];
  const float *attr = w->players[p].resources;
  for (size_t i = 0; i < sizeof steps / sizeof *steps; ++i) {
    int16_t hold, grant;
    if (steps[i].age != age)
      continue;
    if (steps[i].before != 0 && live_start_age_2E0630(w, p, steps[i].before) < 0)
      return -1;
    hold = steps[i].hold < 0 ? -1 : (int16_t)ps2_func_123350(attr[steps[i].hold]);
    grant = (int16_t)ps2_func_123350(attr[steps[i].grant]);
    if (hold >= 0 && ps2_func_2D4990(view, hold) < 0)
      return -1;
    if (ps2_func_2D48B0(view, grant) < 0)
      return -1;
    if (hold >= 0 && (ps2_func_2D4A30(view, hold) < 0 || ps2_func_2D34A0(view, hold) < 0))
      return -1;
    w->players[p].resources[99] = 0.0f;
    return 1;
  }
  return live_error("unknown starting age");
}

/* 305CB0, before any object exists: what the mission takes away from a player,
 * and the age it starts in. */
static int live_mission_start_305CB0(ps2_live_world_t *w, int p) {
  static const int32_t ages[4] = {0x19, 0x17, 0x18, 0x27};
  enum { TECHS = 30, UNITS = 30, BUILDINGS = 20, TOWN_CENTRE = 0x6D };
  const ps2_scenario_t *s = &w->session->world->scenario;
  ps2_object_player_t *pl = &w->players[p];
  const int k = p - 1, age = s->f51E4[k];
  int town = 0;
  if (s->f5230[k] > TECHS || s->f59F0[k] > UNITS || s->f61B0[k] > BUILDINGS)
    return live_error("a mission forbids more than fits in its lists");
  for (int i = 0; i < s->f5230[k]; ++i)
    if (ps2_func_2E05F0(&w->native_tech_players[p], (int16_t)s->f5270[k][i], 0) < 0)
      return -1;
  for (int i = 0; i < s->f59F0[k] + s->f61B0[k]; ++i) {
    const int building = i >= s->f59F0[k];
    const int32_t id = building ? s->f4CD8[k][i - s->f59F0[k]] : s->f5A30[k][i];
    ps2_object_master_t *m = id >= 0 && (size_t)id < pl->master_count ?
        ps2_object_master_table_entry(w->player_master_tables[p], (unsigned)id) : NULL;
    if (m == NULL)
      continue;
    m->f43 = 1;
    m->f42 = 0;
    town |= building && id == TOWN_CENTRE;
  }
  if (ps2_func_2D42A0(&w->native_tech_views[p]) < 0 ||
      (age >= 1 && age <= 4 && live_start_age_2E0630(w, p, ages[age - 1]) < 0))
    return -1;
  if (town)
    pl->resources[48] = 1.0f;
  return 1;
}

static int init_native_research_catalog(ps2_live_world_t *w, int player_count) {
  enum { definition_capacity = 0x6B00 / sizeof(ps2_technology_definition_t) };
  size_t definitions_size = 0, effects_size = 0, effect_capacity, command_capacity;
  uint8_t *definitions = ps2_campaign_load_resource(165, &definitions_size);
  uint8_t *effects = ps2_campaign_load_resource(166, &effects_size);
  ps2_technology_effect_record_t *records = NULL;
  int result = -1;
  static const ps2_technology_opcode_services_t opcodes = {
      .upgrade = live_technology_upgrade};

  if (player_count < 0 || player_count > PS2_SCN_MAX_PLAYERS) {
    live_error("invalid native research player count");
    goto done;
  }
  if (definitions == NULL || effects == NULL) {
    live_error("missing native research definitions or effects");
    goto done;
  }
  effect_capacity = effects_size / 33;
  command_capacity = effects_size / 11;
  w->native_tech_defs = calloc(definition_capacity, sizeof(*w->native_tech_defs));
  records = calloc(effect_capacity ? effect_capacity : 1, sizeof(*records));
  w->effect_cmds = calloc(command_capacity ? command_capacity : 1,
                          sizeof(*w->effect_cmds));
  if (w->native_tech_defs == NULL || records == NULL || w->effect_cmds == NULL) {
    live_error("could not allocate native research catalog");
    goto done;
  }
  if (ps2_technology_parse_definitions(definitions, definitions_size,
                                         w->native_tech_defs, definition_capacity,
                                         &w->native_tech_count) < 0 ||
      ps2_technology_parse_effects(effects, effects_size, records, effect_capacity,
                                   w->effect_cmds, command_capacity,
                                   &w->effect_count) < 0) {
    live_error("invalid native research catalog");
    goto done;
  }
  w->effect_cmd_counts = calloc(w->effect_count ? (size_t)w->effect_count : 1,
                                 sizeof(*w->effect_cmd_counts));
  w->effect_cmd_ptrs = calloc(w->effect_count ? (size_t)w->effect_count : 1,
                               sizeof(*w->effect_cmd_ptrs));
  w->effect_programs = calloc(w->effect_count ? (size_t)w->effect_count : 1,
                               sizeof(*w->effect_programs));
  if (w->effect_cmd_counts == NULL || w->effect_cmd_ptrs == NULL ||
      w->effect_programs == NULL) {
    live_error("could not allocate native research effects");
    goto done;
  }
  for (int32_t i = 0; i < w->effect_count; ++i) {
    w->effect_cmd_counts[i] = records[i].count;
    w->effect_cmd_ptrs[i] = records[i].commands;
    w->effect_programs[i] = (ps2_technology_program_view_t){
        &w->effect_cmd_counts[i], &w->effect_cmd_ptrs[i],
        (size_t)records[i].count};
  }
  w->tech_effect_view = (ps2_technology_effect_view_t){
      w->effect_programs, &w->effect_count, (size_t)w->effect_count, NULL, NULL};
  w->native_tech_table = (ps2_technology_table_view_t){
      w->native_tech_defs, definition_capacity, &w->native_tech_count,
      &w->tech_effect_view};
  w->native_tech_app_flags[0] = w->session->all_techs != 0;
  w->native_tech_app_flags[2] = w->session->regicide != 0;
  w->native_tech_app_flags[3] = w->difficulty;
  w->native_tech_app_view = (ps2_technology_app_view_t){
      &w->native_tech_app_flags[0], &w->native_tech_app_flags[1],
      &w->native_tech_app_flags[2], &w->native_tech_app_flags[3]};
  w->native_tech_app = &w->native_tech_app_view;
  w->native_tech_player_count = (int16_t)player_count;
  w->native_tech_world = (ps2_technology_world_view_t){
      &w->native_tech_player_count, w->native_tech_player_ptrs, PS2_SCN_MAX_PLAYERS};
  w->native_tribe_app = (ps2_tribe_app_view_t){
      w, live_native_primary_panel, live_native_secondary_panel,
      live_native_resource_notification};
  w->native_tribe_resources = (ps2_tribe_resource_view_t){
      w->native_tribe_players, (size_t)player_count, &w->native_tribe_app};
  for (int p = 0; p < player_count; ++p) {
    ps2_object_player_t *pl = &w->players[p];
    ps2_object_civ_t *civ = mutable_player_civ(w, p);
    ps2_technology_player_view_t *owner = &w->native_tech_players[p];
    ps2_technology_view_t *view = &w->native_tech_views[p];
    ps2_object_master_table_t *table = p == 0 && civ != NULL ?
        &civ->masters : w->player_master_tables[p];
    w->native_tech_states[p] =
        calloc(PS2_TECHNOLOGY_STATE_CAPACITY, sizeof(*w->native_tech_states[p]));
    if (w->native_tech_states[p] == NULL) {
      live_error("could not allocate native player research state");
      goto done;
    }
    *owner = (ps2_technology_player_view_t){
        .self = pl, .id = &pl->number, .resources = pl->resources,
        .resource_capacity = pl->resource_count, .technology = view,
        .native_table = table,
        .master_capacity = pl->master_count, .attributes = &w->native_tech_attributes[p], .opcodes = &opcodes,
        .add_resource = live_technology_add_resource,
        .set_resource = ps2_technology_tribe_set_resource,
        .cheat_resources = &pl->resource_f00, .state = &pl->fBA6,
        .civilization = &w->native_tech_civilization[p],
        .world = &w->native_tech_world, .is_ally = live_technology_is_ally,
        .events = &w->native_tech_events[p]};
    w->native_tech_civilization[p] = (uint8_t)live_civilization_id(w, p);
    w->native_tech_player_ptrs[p] = owner;
    w->native_tech_events[p] = (ps2_event_view_t){
        &w->score_event_head[p], w->score_history[p].events, PS2_EVENT_POOL_COUNT,
        &w->score_history[p].count, &w->world_time_ms};
    w->native_tribe_players[p].diplomacy = pl->diplomacy;
    w->native_tribe_players[p].diplomacy_count = pl->diplomacy_count;
    pl->tribe_resources = &w->native_tribe_resources;
    w->native_tech_cargo[p] = (ps2_technology_cargo_view_t){
        .native_table = table};
    w->native_tech_attributes[p] = (ps2_technology_attribute_view_t){
        .player = pl, .master_capacity = pl->master_count,
        .cargo = &w->native_tech_cargo[p], .native_table = table};
    view->states = w->native_tech_states[p];
    view->capacity = PS2_TECHNOLOGY_STATE_CAPACITY;
    view->app = &w->native_tech_app;
    if (ps2_func_2D3310(view, &w->native_player_tech_count[p],
                        &w->native_tech_table, owner, 0) < 0) {
      live_error("could not construct native player research state");
      goto done;
    }
    pl->technology = view;
    if (p != 0 && !w->session->all_techs &&
        civ != NULL && civ->info.tech_tree_id >= 0 &&
        ps2_func_1AEE80(&w->tech_effect_view, civ->info.tech_tree_id,
                        owner) < 0) {
      live_error("could not apply native civilization research restrictions");
      goto done;
    }
  }
  /* Apart, because an age may share what allies see and that asks all of them. */
  for (int p = 1; w->session->rules >= PS2_RULES_MISSIONS && w->session->campaign_resource != 0 &&
                  p < player_count; ++p)
    if (live_mission_start_305CB0(w, p) < 0)
      goto done;
  for(int p = 1; p < player_count; ++p)
    if(ps2_func_2D42A0(&w->native_tech_views[p]) < 0) {
      live_error("could not recalculate native player technologies");
      goto done;
    }
  result = 0;
done:
  free(records);
  free(effects);
  free(definitions);
  return result;
}

int ps2_live_world_apply_technology_effect(ps2_live_world_t *w, int player,
                                           int16_t effect_id) {
  if(w == NULL || player < 0 || (size_t)player >= w->registry.player_count ||
     player >= PS2_SCN_MAX_PLAYERS || effect_id < 0 || effect_id >= w->effect_count)
    return live_error("invalid native live technology effect request");
  return ps2_func_1AED60(&w->tech_effect_view, effect_id,
                        &w->native_tech_players[player]);
}

/* The end of 310960, once the players and their objects exist: what each
 * civilization and its allies give, resources, age and known map. */
static int live_start_310960(ps2_live_world_t *w) {
  static const int32_t ages[] = {0x19, 0x17, 0x18, 0x27};
  const ps2_campaign_session_t *s = w->session;
  const int n = (int)w->registry.player_count;
  for (int p = 1; s->random_map && p < n; ++p)
    for (int q = 1; q < n; ++q) {
      const ps2_object_t *town = NULL;
      if (ps2_func_202B90(&w->players[p], q) <= 0 || ps2_func_202B90(&w->players[q], p) <= 0)
        continue;
      for (int pass = 0; pass < 2 && town == NULL; ++pass)
        for (int32_t i = 0; i < w->players[q].objects.count && town == NULL; ++i) {
          const ps2_object_t *o = w->players[q].objects.items[i];
          if (o != NULL && o->master != NULL && o->master->id == (pass ? 0x53 : 0x6D))
            town = o;
        }
      if (town != NULL &&
          spawn_unit_internal(w, p, 0x14C, town->x, town->y, town->z, 0.0f, 2, -1, NULL) == NULL)
        return -1;
    }
  for (int p = 1; !s->all_techs && s->world->scenario.f51D8[2] == 0 && p < n; ++p) {
    uint8_t given[GENIE_CIV_COUNT] = {0};
    if (s->player_civ[p] == NULL)
      continue;
    if (s->player_civ[p]->info.tech_tree_id >= 0 &&
        ps2_live_world_apply_technology_effect(w, p, s->player_civ[p]->info.tech_tree_id) < 0)
      return -1;
    for (int q = 1; q < n; ++q)
      if (q == p || ps2_func_202B90(&w->players[p], q) > 0)
        given[live_civilization_id(w, q)] = 1;
    for (int c = 1; c < (int)GENIE_CIV_COUNT; ++c)
      if (given[c] && s->civilizations[c] != NULL &&
          s->civilizations[c]->info.team_bonus_id != -1 &&
          ps2_live_world_apply_technology_effect(w, p, s->civilizations[c]->info.team_bonus_id) < 0)
        return -1;
  }
  for (int p = 1; p < n; ++p) {
    /* food, wood, stone, gold; each on top of attributes 91..94 */
    static const int16_t start[][4] = {{200, 200, 200, 100}, {200, 200, 200, 100},
                                       {500, 500, 400, 300}, {1000, 1000, 800, 700},
                                       {20000, 20000, 5000, 10000}, {500, 500, 150, 0}};
    static const uint8_t extra[4] = {91, 92, 93, 94};
    const int row = s->regicide ? 5 : s->deathmatch ? 4 :
                    s->resources >= 0 && s->resources <= 3 ? s->resources : 0;
    float *attr = w->players[p].resources;
    for (int i = 0; s->random_map && i < 4; ++i)
      attr[i] = attr[extra[i]] + (float)start[row][i];
    if (s->starting_age >= 3 && s->starting_age <= 6 &&
        live_start_age_2E0630(w, p, ages[s->starting_age - 3]) < 0)
      return -1;
    attr[33] = 0.0f;
    attr[30] = 500.0f;
    attr[45] = 1.0f;
  }
  /* 2FC950 opens the map to people, not to computers. */
  for (int p = 1; s->reveal_map != 0 && p < n; ++p)
    if (w->players[p].resource_f00 == 0 &&
        ps2_func_1384C0(w->visibility[p], 0, 0, w->map_copy.width - 1,
                        w->map_copy.height - 1, 0) < 0)
      return -1;
  return 1;
}

/* Saved games replay the effects that changed the players' masters. */
static void live_effect_applied(void *context, int16_t id,
                                const ps2_technology_player_view_t *player) {
  ps2_live_world_t *w = context;
  ptrdiff_t p = player - w->native_tech_players;
  uint16_t *grown;
  if (w->save_base == NULL || p < 0 || p >= PS2_SCN_MAX_PLAYERS)
    return;
  if (w->effect_log_count == w->effect_log_capacity) {
    grown = realloc(w->effect_log, (w->effect_log_capacity + 64u) * sizeof *grown);
    if (grown == NULL) {
      w->effect_log_lost = 1;
      return;
    }
    w->effect_log = grown;
    w->effect_log_capacity += 64u;
  }
  w->effect_log[w->effect_log_count++] = (uint16_t)((uint16_t)p << 12 | (uint16_t)id);
}

static ps2_object_t *spawn_unit_internal(
    ps2_live_world_t *w, int p, int16_t master_id, float ux, float uy,
    float uz, float angle, uint8_t state, int32_t scn_id, ps2_object_t *parent) {
    const ps2_object_master_t *master;
    const ps2_graphic_t *graphic;
    ps2_object_t *obj;
    uint8_t ptype;
    int idx, building_ready;
    int32_t object_id, registry_cursor;
    float hx, hy;

    if (p < 0 || p >= w->session->world->player_count)
      return NULL;
    if (master_id < 0 || master_id >= PS2_OBJECT_MASTER_LIMIT)
      return NULL;
    master = w->players[p].master[master_id];
    if (master == NULL)
      return NULL;
    for (const ps2_object_t *ancestor = parent; ancestor != NULL;
         ancestor = ancestor->f130) {
      if (ancestor->master == master) {
        live_error("cyclic building annex definitions");
        return NULL;
      }
    }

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
    registry_cursor = w->registry.cursor;
    object_id = ps2_func_332EA0(&w->registry);
    if (object_id < 0)
      return NULL;
    obj = ps2_func_367230(&w->object_pool, ptype);
    if (obj == NULL) {
      w->registry.cursor = registry_cursor;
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
    obj->id = (int16_t)object_id;
    obj->player_index = -1;
    obj->state = state;
    obj->flags = ptype == 0x50 &&
                         (state == 2 || master->unit_class == 51 ||
                          master->unit_class == 54)
                     ? 0x4000 : 0;
    obj->f130 = parent;
    obj->hitpoints = (float)master->hitpoints;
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
    /* The original gives one to every building too. Only those that shoot use
     * it here: walls and houses would exhaust the Dreamcast's smaller pool. */
    if (ptype == 0x46 || (ptype == 0x50 && master->f1A2 != -1 && ps2_live_world_is_mobile(obj) &&
                          (w->save_base != NULL || w->session->rules >= PS2_RULES_SIEGE)) ||
        (ptype == 0x50 && (master->unit_class == 52 || master->f158 >= 0) &&
         master->attack_count > 0 && master->fF8 > 0.0f))
      (void)ps2_func_276D50(obj, &w->behavior_pool, &w->path_pools,
                            &w->behavior_points);
    if (ptype >= 0x46) /* 272E80: arrows before anybody is garrisoned */
      memcpy(&obj->f120, &master->f148, sizeof obj->f120);
    /* 272E80: a monk starts with all its faith. Those of the start of an older
     * game got it with time, and its saves count on that start. */
    if (ptype >= 0x46 && (master->unit_class == 18 || master->unit_class == 53) &&
        (w->save_base != NULL || w->session->rules >= PS2_RULES_MONKS)) {
      obj->carried_amount = 100.0f;
      obj->carried_resource = 34;
    }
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

    /* 263A30's list selection: live type10 objects go to flag1, type25
     * masters to flag4. */
    ps2_func_26AD30(obj, 1, ptype == 0x0A && obj->hitpoints > 0.0f);
    ps2_func_26AD30(obj, 4, master->type == 25);
    /* 272E80: Gaia's troops and buildings join the first player to see them. */
    if (p == 0 && ptype >= 0x46)
      switch (master->unit_class) {
      case 40: case 42: case 58: case 14: case 11:
      case 1: case 38: case 41: case 9: case 10:
        break;
      default:
        ps2_func_26AD30(obj, 0x80, 1);
        break;
      }
    {
      uint8_t flag1 = (uint8_t)ps2_func_26AD20(obj, 1);
      uint8_t flag4 = (uint8_t)ps2_func_26AD20(obj, 4);
      idx = ps2_func_2077B0(&w->players[p], obj, flag1, flag4);
      if (idx < 0 &&
          !ps2_object_player_add_skipped(&w->players[p], idx, flag1, flag4))
        return NULL;
    }
    obj->player_index = (int16_t)idx;

    if (w->map_objects != NULL) {
      int32_t tx = ps2_func_123350(obj->x), ty = ps2_func_123350(obj->y);
      if (tx >= 0 && tx < w->map_copy.width && ty >= 0 &&
          ty < w->map_copy.height) {
        obj->tile = &w->map_copy.tiles[ty * w->map_copy.width + tx];
        (void)ps2_func_1D0CB0(w->map_objects, tx, ty, obj);
      }
    }
    /* 266D20: what has no height, like a flag, is in nobody's way. */
    if (w->obs_view != NULL && master->obstruction_kind != 0 &&
        (master->size_z > 0.0f || w->session->rules < PS2_RULES_COUNTS))
      (void)ps2_func_1EDA80(w->obs_view, obj);

    if (live_reveal(obj, &w->players[p], 0, -1, 0) < 0)
      return NULL;
    if (live_index_created(w, obj) < 0)
      return NULL;
    /* 263A30 applies the master's mode 1/2 storage and 272E80 counts
     * creatable units into r37/r40. */
    if (ps2_func_264290(obj) < 0)
      return NULL;
    if (ptype == 0x46 && ps2_func_272A90(obj, 1.0f) < 0)
      return NULL;
    if (scn_id >= 0 && w->scn_unit_ids != NULL && w->live_unit_ids != NULL &&
        w->scn_id_count < w->scn_id_cap) {
      w->scn_unit_ids[w->scn_id_count] = scn_id;
      w->live_unit_ids[w->scn_id_count] = obj->id;
      ++w->scn_id_count;
    }
    ++w->spawn_count;
    if (ptype == 0x50) {
      for (unsigned i = 0; i < 4; ++i) {
        if (master->f178[i] == -1)
          continue;
        obj->child[i] = spawn_unit_internal(
            w, p, master->f178[i], obj->x + master->f180[i],
            obj->y + master->f190[i], obj->z, 0.0f, state, -1, obj);
        if (obj->child[i] == NULL) {
          live_error("could not create building annex");
          return NULL;
        }
      }
      /* 26BA70 creates buildings in state 0; 26C600's 0->2 transition adds
       * the mode>=4 storage (housing) through vt+0x388. */
      if (obj->state == 2 && ps2_func_26C2D0(obj) < 0)
        return NULL;
      if (obj->state == 2 && live_building_research(w, obj, 1) < 0)
        return NULL;
      /* 26B130: only the wonder starts with its task, 120. One already
       * standing gets it in its first update (13AA80), which leaves the start
       * of the missions as games saved earlier know it. */
      if (master->id == 0x114 && obj->state != 2 && live_object_304(obj, master->fCC) < 0)
        return NULL;
    }
    return obj;
}

static ps2_object_t *spawn_unit_object(ps2_live_world_t *w, int p,
                                       const ps2_scn_unit_t *u) {
    uint8_t state = u->state != 0 ? u->state : 2;
    return spawn_unit_internal(w, p, u->type, u->x, u->y, u->z, u->angle, state,
                               u->id, NULL);
  }

  ps2_object_t *ps2_live_world_spawn_unit(ps2_live_world_t * w, int player,
                                          int16_t master_id, float wx, float wy,
                                          float angle, uint8_t state) {
    if (w == NULL)
      return NULL;
    return spawn_unit_internal(w, player, master_id, wx, wy, 0.0f, angle, state,
                               -1, NULL);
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

  /* Builds the grids the starting units will ask for while loading, not at
   * their first order. Other profiles are built on demand. */
  static int live_warm_paths(ps2_live_world_t *w) {
    const ps2_path_cache_view_t *cache = ps2_path_cache_view(w->path_cache);
    for (int32_t i = 0; i < w->registry.capacity; ++i) {
      const ps2_object_t *o = w->registry.objects[i];
      ps2_path_grid_view_t *grid;
      if (o == NULL || o->master == NULL || o->master->type < GENIE_UNIT_COMBAT ||
          !ps2_live_world_is_mobile(o) || o->master->speed <= 0.0f ||
          o->master->terrain_effect_id < 0 ||
          (size_t)o->master->terrain_effect_id >= w->region_view.cost_bank_count)
        continue;
      if (ps2_func_1D7BB0(cache, o->master, &grid) < 0)
        return live_oom("could not build a navigation grid",
                        w->visibility_tile_count * 2u);
    }
    return 0;
  }

  /* 310960: random maps use the menu's victory, campaigns the scenario's. */
  static void live_victory_init(ps2_live_world_t *w) {
    ps2_live_victory_t *v = &w->victory;
    const ps2_campaign_session_t *s = w->session;
    const ps2_scenario_t *scenario = &s->world->scenario;
    int32_t limit = 0;
    v->mode = PS2_LIVE_VICTORY_CUSTOM;
    if (s->campaign_resource == 0) {
      switch (s->victory) {
      case 0: case 9: v->mode = PS2_LIVE_VICTORY_STANDARD; break;
      case 1: v->mode = PS2_LIVE_VICTORY_CONQUEST; break;
      case 7: v->mode = PS2_LIVE_VICTORY_TIME; break;
      case 8: v->mode = PS2_LIVE_VICTORY_SCORE; break;
      }
      v->score = limit = s->victory_amount;
    } else {
      switch (scenario->f5224) {
      case 0: v->mode = PS2_LIVE_VICTORY_STANDARD; break;
      case 1: v->mode = PS2_LIVE_VICTORY_CONQUEST; break;
      case 2: v->mode = PS2_LIVE_VICTORY_SCORE; break;
      case 3: v->mode = PS2_LIVE_VICTORY_TIME; break;
      }
      v->score = scenario->f5228;
      limit = scenario->f522C;
    }
    if (v->mode == PS2_LIVE_VICTORY_TIME) {
      v->time_left = (float)limit;
      v->time_notice[0] = v->time_left < 1000.0f;
      v->time_notice[1] = v->time_left < 500.0f;
    }
    for (int p = 0; p < PS2_SCN_MAX_PLAYERS; ++p) {
      v->relic_time[p] = -1.0f;
      v->wonder_time[p] = -1;
    }
    v->relics = 0;
    for (int p = 0; p < (int)w->registry.player_count && p < PS2_SCN_MAX_PLAYERS; ++p)
      for (int i = 0; i < w->players[p].objects.count; ++i) {
        const ps2_object_t *o = w->players[p].objects.items[i];
        v->relics += o != NULL && o->master != NULL && o->master->id == 0x11D;
      }
    /* 3054F0: conditions of each player. The game's own missions have one, in
     * Joan of Arc 3, for a fifth player that does not exist there. */
    for (int p = 1; p < (int)w->registry.player_count && p <= PS2_SCN_PLAYERS; ++p)
      for (int i = 0; i < 12; ++i)
        if (scenario->f1B8C[p - 1][i][0x20] != 0)
          fprintf(stderr, "ps2_live_world: victory condition %d of player %d is not ported\n",
                  scenario->f1B8C[p - 1][i][0x20], p);
  }

  static ps2_live_world_t *live_world_create(const ps2_campaign_session_t *session,
                                             ps2_campaign_session_t *owned,
                                             const char *elf_path) {
    ps2_live_world_t *w;
    size_t tile_count;
    int p;
    uint32_t start_random = ps2_random_get_state();
    uint32_t i;

    if (session == NULL || session->world == NULL ||
        session->world->map.tiles == NULL || elf_path == NULL) {
      live_error("invalid session or elf path");
      return NULL;
    }

    if (session->player_setup_pending) {
      live_error("non-identity player setup requires application/trigger remapping");
      return NULL;
    }

#ifdef _arch_dreamcast
    {
      struct mallinfo mi = mallinfo();
      printf("live_world: sizeof=%u heap_used=%d heap_free=%d\n",
             (unsigned)sizeof(*w), mi.uordblks, mi.fordblks);
    }
#endif

    if (owned != NULL && ps2_campaign_session_compact_definitions(owned) < 0) {
      live_oom("could not compact the unit definitions", sizeof(genie_unit_t));
      return NULL;
    }
    w = calloc(1, sizeof(*w));
    if (w == NULL) {
      live_oom("could not allocate the live world", sizeof(*w));
      return NULL;
    }
    w->native_world_f31 = 2;
    w->session = session;
    w->difficulty = (uint8_t)session->difficulty;
    w->active_player = 1;
    live_event_ring_init(&w->events);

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
        w->terrain_defs[i].blend = slot[0x2C];
      }
      free(tbuf);
    }

    w->map_copy.width = session->world->map.width;
    w->map_copy.height = session->world->map.height;
    if(w->map_copy.width <= 0 || w->map_copy.height <= 0 ||
       w->map_copy.width > 200 || w->map_copy.height > 200) {
      live_error("invalid live map shape");
      ps2_live_world_release(w);
      return NULL;
    }
    tile_count = (size_t)w->map_copy.width * (size_t)w->map_copy.height;
    if(owned != NULL) {
      w->map_copy.tiles = owned->world->map.tiles;
      owned->world->map.tiles = NULL;
    } else {
      w->map_copy.tiles = malloc(tile_count * sizeof(*w->map_copy.tiles));
      if(w->map_copy.tiles == NULL) {
        live_oom("could not copy the live map tiles",
                 tile_count * sizeof(*w->map_copy.tiles));
        ps2_live_world_release(w);
        return NULL;
      }
      memcpy(w->map_copy.tiles, session->world->map.tiles,
             tile_count * sizeof(*w->map_copy.tiles));
    }
    w->visibility_tile_count = tile_count;
    w->visibility_tiles =
        calloc(tile_count > 0 ? tile_count : 1, sizeof(uint32_t));
    w->obs_grid_tiles =
        calloc(tile_count > 0 ? tile_count : 1, sizeof(uint32_t));
    w->behavior_states =
        calloc(PS2_BEHAVIOR_SLOT_COUNT, sizeof(ps2_behavior_state_t));
    w->sprite_lists =
        calloc(PS2_LIVE_SPRITE_LIST_CAP, sizeof(ps2_sprite_list_t));
    w->effect_tile_heads =
        calloc(tile_count > 0 ? tile_count : 1, sizeof(ps2_effect_t *));
    w->terrain_map_view.items = calloc(tile_count, sizeof(void *));
    w->terrain_map_view.item_count = tile_count;
    if (w->visibility_tiles == NULL || w->obs_grid_tiles == NULL ||
        w->behavior_states == NULL || w->sprite_lists == NULL ||
        w->effect_tile_heads == NULL || w->terrain_map_view.items == NULL) {
      live_oom("could not allocate the live world tile tables",
               tile_count * 4u * sizeof(uint32_t));
      ps2_live_world_release(w);
      return NULL;
    }

    w->obs_grid.width = w->map_copy.width;
    w->obs_grid.height = w->map_copy.height;
    w->obs_grid.tiles = w->obs_grid_tiles;
    w->obs_grid.tile_count = tile_count;
    /* 330524/330FB0 refresh the manager terrain classes after map load. */
    if (ps2_func_1ED9B0(&w->obs_grid, &w->map_copy) < 0) {
      ps2_live_world_release(w);
      return NULL;
    }
    w->region_bank = ps2_region_bank_create();
    w->region_cache.map = &w->map_copy;
    w->region_cache.bank = w->region_bank;

    w->map_objects = ps2_map_objects_create(&w->map_copy);
    w->obs_pool = ps2_obstruction_pool_create(PS2_LIVE_OBSTRUCTION_CAPACITY,
                                              PS2_LIVE_OBSTRUCTION_GROW);
    if (w->map_objects == NULL || w->obs_pool == NULL ||
        w->region_bank == NULL) {
      live_oom("could not create the live world spatial structures",
               tile_count * sizeof(uint32_t));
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
    if (live_init_collision(w) < 0) {
      live_error("could not initialize obstruction boundaries/collision search");
      ps2_live_world_release(w);
      return NULL;
    }

    ps2_func_366F90(&w->object_pool);
    /* 1C48C0 calls vt+2DC on the reserved type25 slot without constructing
     * it, so those slots carry their class before any factory use. */
    for (i = 0; i < PS2_POOL_TYPE25_COUNT; ++i)
      w->object_pool.type25[i].vtable = &w->unit_vtable;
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
    w->path_cache = ps2_path_cache_create(&w->map_copy, &w->obs_grid,
                                           &w->region_view);
    if (w->path_cache == NULL ||
        ps2_func_1EE700(&w->obs_grid, ps2_path_cache_changed,
                         w->path_cache) < 0) {
      live_error("could not initialize the navigation grid cache");
      ps2_live_world_release(w);
      return NULL;
    }
    w->motion_tick_view.cache = ps2_path_cache_view(w->path_cache);
    w->grid_enabled = 1;
    if (ps2_func_260950(&w->effect_manager, &w->effect_world_view) < 0) {
      live_error("could not initialize the effect manager");
      ps2_live_world_release(w);
      return NULL;
    }
    if (live_load_sounds(w) < 0 || live_bind_task_sounds(w) < 0) {
      live_error("could not load live sound definitions");
      ps2_live_world_release(w);
      return NULL;
    }
    g_audio_world = w;
    w->action_k87_view.sound_660 = w->sound_slots[408];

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
      {
        /* 202770: gaia main/flag1/flag4 = 1000/4000/10, others 800/10/200. */
        int cap = p == 0 ? 1000 : 800;
        int cap1 = p == 0 ? 4000 : 10;
        int cap4 = p == 0 ? 10 : 200;
        w->player_resources[p] =
            calloc(PS2_LIVE_PLAYER_RESOURCE_COUNT, sizeof(float));
        w->player_object_items[p] = calloc((size_t)cap, sizeof(ps2_object_t *));
        w->player_flag1_items[p] = calloc((size_t)cap1, sizeof(ps2_object_t *));
        w->player_flag4_items[p] = calloc((size_t)cap4, sizeof(ps2_object_t *));
        w->visibility[p] = calloc(1, sizeof(ps2_visibility_t));
        if (w->player_resources[p] == NULL ||
            w->player_object_items[p] == NULL ||
            w->player_flag1_items[p] == NULL ||
            w->player_flag4_items[p] == NULL || w->visibility[p] == NULL) {
          live_oom("could not allocate player state", sizeof(ps2_visibility_t));
          ps2_live_world_release(w);
          return NULL;
        }
        pl->resources = w->player_resources[p];
        pl->objects.items = w->player_object_items[p];
        pl->objects.capacity = (int16_t)cap;
        pl->flag1_objects.items = w->player_flag1_items[p];
        pl->flag1_objects.capacity = (int16_t)cap1;
        pl->flag4_objects.items = w->player_flag4_items[p];
        pl->flag4_objects.capacity = (int16_t)cap4;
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
      w->player_colors[p].id = session->color[p] != 0 ? session->color[p] : (uint8_t)p;
      pl->color = &w->player_colors[p];
      (void)ps2_func_1ECBD0(&w->player_footprints[p], pl);
      pl->footprints = &w->player_footprints[p];
      w->player_index[p].records = w->player_index_records[p];
      w->player_index[p].counts = w->player_index_counts[p];
      w->player_index[p].enabled = PS2_LIVE_INDEX_CATEGORIES;
      w->player_index[p].category_count = PS2_LIVE_INDEX_CATEGORIES;
      w->player_index[p].capacities = w->player_index_capacities[p];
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

      /* 2DC480: computers are kind 1, the human player and Gaia 0. */
      pl->resource_f00 = p != 0 && p != w->active_player;
      if (session->rules >= PS2_RULES_GROUPS) { /* 201900: routes searched in a turn */
        pl->motion_f04 = 6;                       /* 4E2DC4 */
        pl->motion_f08 = 10;
      }
      w->player_ptrs[p] = pl;
      if (bind_player_masters(w, p) != 0) {
        ps2_live_world_release(w);
        return NULL;
      }
      init_player_resources(w, p);
    }
    /* Every other player has its own copy; Gaia uses its table directly. */
    for (i = 0; owned != NULL && i < GENIE_CIV_COUNT; ++i)
      if (owned->civilizations[i] != NULL &&
          owned->civilizations[i] != owned->player_civ[0])
        ps2_object_master_table_release(&owned->civilizations[i]->masters);
    w->registry.player_count = (size_t)session->world->player_count;
    if (init_native_research_catalog(w, session->world->player_count) < 0) {
      ps2_live_world_release(w);
      return NULL;
    }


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
      for (int32_t u = 0; u < sp->unit_count; ++u) {
        if (spawn_unit_object(w, p, &sp->units[u]) == NULL &&
            session->campaign_resource == 0) {
          char error[sizeof g_live_last_error];
          snprintf(error, sizeof error,
                   "RMS initial object failed p=%d master=%d id=%ld: %.40s",
                   p, sp->units[u].type, (long)sp->units[u].id,
                   ps2_live_world_last_error());
          live_error(error);
          ps2_live_world_release(w);
          return NULL;
        }
      }
    }

    /* 332450 keeps a positive garrison id with every unit; once all of them
     * exist, 266840 looks it up and sends the unit in with vt+E4 mode 1. */
    for (p = 0; p < session->world->player_count && p < PS2_SCN_MAX_PLAYERS;
         ++p) {
      const ps2_scn_player_t *sp = &session->world->player[p];
      for (int32_t u = 0; u < sp->unit_count; ++u) {
        ps2_object_t *unit, *host;
        if (sp->units[u].garrison <= 0)
          continue;
        unit = ps2_live_world_find_scn_id(w, sp->units[u].id);
        host = ps2_live_world_find_scn_id(w, sp->units[u].garrison);
        if (unit != NULL && host != NULL && live_enter_276010(unit, host, 1) < 0) {
          ps2_live_world_release(w);
          return NULL;
        }
      }
    }

    if (live_warm_paths(w) < 0) {
      ps2_live_world_release(w);
      return NULL;
    }

    for (p = 0; p < PS2_SCN_MAX_PLAYERS; ++p)
      ps2_score_init(&w->scores[p]);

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
      if (ai_raw == NULL && session->campaign_resource == 0) {
        live_error("missing RMS AI archive");
        ps2_live_world_release(w);
        return NULL;
      }
      if (ai_raw != NULL) {
        for (p = 2; p < session->world->player_count && p < PS2_SCN_MAX_PLAYERS;
             ++p) {
          w->ai_players[p] = ps2_ai_create_for_player(w, p, ai_raw, ai_size);
          if (w->ai_players[p] == NULL && session->campaign_resource == 0) {
            char error[96];
            snprintf(error, sizeof error, "RMS AI initialization failed for player %d", p);
            live_error(error);
            free(ai_raw);
            ps2_live_world_release(w);
            return NULL;
          }
        }
        free(ai_raw);
      }
    }

    memcpy(w->market_price, live_market_base, sizeof w->market_price);
    if ((session->rules >= PS2_RULES_START && live_start_310960(w) < 0) ||
        (session->rules >= PS2_RULES_SCRIPTS && ps2_ai_walls_start(w) < 0)) {
      ps2_live_world_release(w);
      return NULL;
    }
    /* 2FC950: allies only see for each other after Cartography. */
    if (session->rules >= PS2_RULES_MARKET &&
        ps2_func_3330A0(&w->registry, &w->native_tribe_resources) < 0) {
      live_error("diplomacy or tribute failed in the player records");
      ps2_live_world_release(w);
      return NULL;
    }
    live_victory_init(w);
    w->native_world_f31 = 0;
    w->tech_effect_view.applied = live_effect_applied;
    w->tech_effect_view.context = w;
    /* Without it the game runs, but it cannot be saved. */
    w->save_base = ps2_live_save_base_create(w, start_random);
    return w;
  }

  ps2_live_world_t *ps2_live_world_create(const ps2_campaign_session_t *session,
                                          const char *elf_path) {
    return live_world_create(session, NULL, elf_path);
  }

  ps2_live_world_t *ps2_live_world_create_consuming(ps2_campaign_session_t *session,
                                                    const char *elf_path) {
    return live_world_create(session, session, elf_path);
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
    memmove(w->chat_left_ms + 1, w->chat_left_ms,
            sizeof w->chat_left_ms - sizeof w->chat_left_ms[0]);
    w->chat_left_ms[0] = PS2_LIVE_CHAT_MS;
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
    w->native_world_f31 = 2;
    for(size_t i = 0; i < PS2_ACTION_COUNT; ++i) {
      ps2_action_state_t *action = &w->action_pool.actions[i];
      if(action->pool_flag != 0 && action->kind == 0x67 &&
         ps2_func_363460(action, &w->action_research_view) < 0)
        live_error("could not clean native research action during world release");
    }
    if (g_audio_world == w)
      g_audio_world = NULL;
    if (live_unload_world == w)
      live_unload_world = NULL;
    ps2_live_save_base_release(w->save_base);
    free(w->effect_log);
    free(w->sound_defs);
    free(w->sound_entries);
    free(w->native_tech_defs);
    free(w->effect_programs);
    free(w->effect_cmd_ptrs);
    free(w->effect_cmd_counts);
    free(w->effect_cmds);
    for (p = 0; p < PS2_SCN_MAX_PLAYERS; ++p)
      free(w->native_tech_states[p]);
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
    while (w->group_sentinel.next != NULL && w->group_sentinel.next != &w->group_sentinel)
      ps2_group_release(w->group_sentinel.next, &w->group_view);
    /* Units still walking own the points of their routes. */
    for (int32_t i = 0; i < w->registry.capacity; ++i)
      if (w->registry.objects[i] != NULL &&
          w->registry.objects[i]->f58 != NULL)
        (void)ps2_func_26A420(w->registry.objects[i]);
    for (int i = 0; i < PS2_PATH_NODE_COUNT; ++i)
      (void)ps2_func_1FDFC0(&w->path_pools.nodes[i]);
    ps2_effect_manager_release(&w->effect_manager);
    free(w->effect_tile_heads);
    (void)ps2_func_1EE700(&w->obs_grid, NULL, NULL);
    ps2_path_cache_release(w->path_cache);
    ps2_object_pool_release(&w->object_pool);
    live_release_collision(w);
    ps2_obstruction_view_release(w->obs_view);
    ps2_obstruction_pool_release(w->obs_pool);
    ps2_map_objects_release(w->map_objects);
    ps2_scn_region_table_release(&w->region_table);
    ps2_region_bank_release(w->region_bank);
    free(w->obs_grid_tiles);
    free(w->sprite_lists);
    free(w->behavior_states);
    free(w->visibility_tiles);
    free(w->terrain_map_view.items);
    free(w->map_copy.tiles);
    for(p = 0; p < PS2_SCN_MAX_PLAYERS; ++p) {
      ps2_object_master_table_release(w->player_master_tables[p]);
      free(w->player_master_tables[p]);
    }
    free(w);
  }

  int ps2_live_world_unit_idle(const ps2_object_t *o);

  /* Automatic targets of idle units: 14F6D0/2C93E0 -> 148050, with the class
   * filters of the unit's behaviour kind (vt+54/58) and the 149000/149460/
   * 149670 ranking. The registry replaces the per-player visible lists of
   * 327A30, reachability is tested at the target instead of with the 1DDBE0
   * path search, and there is no memory of recent attackers (f70/f6E). */
  typedef struct live_auto_target {
    ps2_object_t *object;
    float ratio, distance, total;
    uint8_t mobile;
  } live_auto_target_t;

  static int live_auto_enemy(const ps2_live_world_t *w, int p, int q) {
    return p != q && w->diplomacy[p][q] != 0; /* vt+24, 202B90 */
  }

  /* vt+54 for kinds 6 (2CA0C0), 7 (2C8960) and 8 (2C9A80), then vt+58. */
  static int live_auto_wants(const ps2_object_t *u, const ps2_behavior_state_t *state,
                             const ps2_object_t *e, float distance) {
    const ps2_object_master_t *m = u->master, *t = e->master;
    int c = t->unit_class, computer = u->owner->resource_f00 == 1;
    int gaia = e->owner->number == 0;
    if (c == 1 || c == 0x2A || (t->type == GENIE_UNIT_BUILDING && ps2_func_26AD20(e, 0x800) != 0))
      return 0;
    if (state->f2B == 5) /* 2C6740 and 2C66E0 */
      return !(c == 0x1B || c == 0x27 || c == 0x31 || (c >= 2 && c <= 4) ||
               (c >= 0x13 && c <= 0x15)) && live_monk_can_convert(u, e, 0);
    if (gaia && (state->f2B == 6 || (c != 9 && c != 10)))
      return 0;
    if (state->f2B == 8) {
      if (t->id == 0x32 || (c == 10 && t->id != 0x7E))
        return 0;
    } else {
      float reach = m->fF8 + 0.5f + (gaia ? 1.5f : 0.0f);
      if (state->f2E == 3 || (state->f2E == 2 && distance > reach) ||
          (state->f2E == 1 && distance > m->fF8 + 5.0f))
        return 0;
      if (state->f2B == 6) {
        int wall = c == 3 || c == 0x1B || c == 0x27 || c == 0x31;
        if (m->unit_class == 0x33 && !computer)
          return 0;
        if (m->id == 0x1A6 || m->id == 0x23 || m->id == 0x224)
          return wall || c == 0x34;
        if (m->unit_class == 0x36 || m->unit_class == 0x33)
          return wall || c == 0x36 || c == 0x33 || c == 0x34;
      } else if (m->unit_class == 0x33 || m->id == 0x1BC || m->id == 0x2C2)
        return 0;
    }
    /* 148050: farms, walls and gates are never picked on their own, and a
     * computer player leaves ships to ships, towers and castles. */
    if (c == 0x1B || c == 0x27 || (computer && c == 10 && t->id != 0x7E))
      return 0;
    if (computer && (c == 0x15 || c == 2 || c == 0x14 || c == 0x16 || c == 0x35) &&
        m->unit_class != 0x34 && m->id != 0x52 && m->unit_class != 0x15 &&
        m->unit_class != 2 && m->unit_class != 0x14 && m->unit_class != 0x16 &&
        m->unit_class != 0x35)
      return 0;
    return 1;
  }

  /* 149670 orders by total (descending) inside these groups. */
  static int live_auto_group(const live_auto_target_t *t, int siege) {
    if (t->mobile)
      return siege ? 3 : 0;
    return t->object->master->unit_class == 0x31 ? 2 : 1;
  }

  static int live_auto_target_148050(ps2_live_world_t *w, ps2_object_t *u,
                                     const ps2_behavior_state_t *state,
                                     ps2_object_t **result) {
    enum { LIMIT = 64 };
    static live_auto_target_t found[LIMIT];
    const ps2_object_master_t *m = u->master;
    const ps2_combat_damage_view_t *view = &w->combat_damage_view;
    float lo_r[2] = {1e9f, 1e9f}, hi_r[2] = {-1.0f, -1.0f};
    float lo_d[2] = {1e9f, 1e9f}, hi_d[2] = {-1.0f, -1.0f};
    float limit = m->los * 2.0f, speed;
    int p = u->owner->number, count = 0, i, tries;
    int radius = ps2_func_123350(m->los);
    int siege = m->id == 0x23 || m->id == 0x1A6 || m->id == 0x224 ||
                m->id == 0x1A4 || m->id == 0x2B3;
    const int places = live_places_ready(w);
    const int32_t ux = ps2_func_123350(u->x), uy = ps2_func_123350(u->y);
    *result = NULL;
    if (radius < ps2_func_123350(m->size_x) + 1)
      radius = ps2_func_123350(m->size_x) + 1;
    if (radius > 15)
      radius = 15;
    /* 149A00: easy computers look less far. */
    if (u->owner->resource_f00 != 0 && w->difficulty >= 3) {
      limit = m->los * (w->difficulty == 3 ? 0.75f : 0.5f);
      if (limit < 1.0f)
        limit = 1.0f;
    }
    if (ps2_func_2796A0(u, &speed) < 0)
      return -1;
    for (size_t q = 0; q < w->registry.player_count && count < LIMIT; ++q) {
      const ps2_object_list_t *list = &w->players[q].objects;
      int32_t at = places ? live_places.first[q] : 0;
      const int32_t end = places ? live_places.first[q + 1] : list->count;
      if (!live_auto_enemy(w, p, (int)q))
        continue;
      for (; at < end && count < LIMIT; ++at) {
        ps2_object_t *e;
        if (places && live_place_far(&live_places.lists[at], ux, uy,
                                     radius + live_places.lists[at].size + 2))
          continue;
        e = list->items[places ? live_places.lists[at].index : at];
        live_auto_target_t *t = &found[count];
        float distance, target_speed, factor, damage, reach;
        if (e == NULL || e->master == NULL || e->owner == NULL || e->state > 2 ||
            e->f1C != NULL ||
            (e->fC8 == NULL && e->master->type != GENIE_UNIT_BUILDING) ||
            (e->master->type != GENIE_UNIT_CREATABLE &&
             e->master->type != GENIE_UNIT_BUILDING))
          continue;
        reach = (float)radius + e->master->size_x + 1.0f;
        if (fabsf(e->x - u->x) > reach || fabsf(e->y - u->y) > reach)
          continue;
        if (ps2_func_2690D0(u, e, &distance) < 0)
          return -1;
        if (distance > (float)radius || distance > limit || distance < m->f118 ||
            (distance > m->fF8 && (speed == 0.0f || state->f2E > 1)))
          continue;
        if (!live_auto_wants(u, state, e, distance))
          continue;
        if (w->visibility[p] != NULL) {
          int seen = ps2_func_1378C0(w->visibility[p], ps2_func_123350(e->x),
                                     ps2_func_123350(e->y));
          if (seen < 0)
            return -1;
          if (seen != 0x0F)
            continue;
        }
        if (ps2_func_2796A0(e, &target_speed) < 0 ||
            ps2_func_274C90(u, e, view->is_elevated, &factor) < 0 ||
            ps2_func_1960D0(e, m->attack_count, m->attacks, factor, view->terrain_tables,
                            &damage) < 0)
          return -1;
        t->object = e;
        t->distance = distance;
        t->mobile = target_speed > 0.0f;
        /* 149000: rounds needed to destroy it over the reload time. */
        t->ratio = damage <= 0.001f ? 9999.0f
                 : e->hitpoints / damage / (m->f100 > 0.0f ? m->f100 : 1.0f);
        for (int g = 0; g < 2; ++g) {
          if (g == 1 && !t->mobile)
            break;
          if (t->ratio < lo_r[g]) lo_r[g] = t->ratio;
          if (t->ratio > hi_r[g]) hi_r[g] = t->ratio;
          if (distance < lo_d[g]) lo_d[g] = distance;
          if (distance > hi_d[g]) hi_d[g] = distance;
        }
        ++count;
      }
    }
    for (i = 0; i < count; ++i) { /* 149460 */
      live_auto_target_t *t = &found[i];
      int g = t->mobile;
      t->total = hi_r[g] - lo_r[g] < 0.001f ? 10.0f
               : 10.0f - (t->ratio - lo_r[g]) / (hi_r[g] - lo_r[g]) * 10.0f;
      t->total += hi_d[g] - lo_d[g] < 0.001f ? 75.0f
                : 75.0f - (t->distance - lo_d[g]) / (hi_d[g] - lo_d[g]) * 75.0f;
    }
    for (tries = 0; tries < 3 && tries < count; ++tries) {
      live_auto_target_t *best = NULL;
      int reachable;
      for (i = 0; i < count; ++i) {
        live_auto_target_t *t = &found[i];
        int a, b;
        if (t->object == NULL)
          continue;
        a = live_auto_group(t, siege);
        b = best != NULL ? live_auto_group(best, siege) : 0;
        if (best == NULL || a < b || (a == b && t->total > best->total))
          best = t;
      }
      if (best == NULL)
        break;
      reachable = best->distance <= m->fF8 ? 1
                                           : live_target_reachable(w, u, best->object);
      if (reachable < 0)
        return -1;
      if (reachable) {
        *result = best->object;
        return 1;
      }
      best->object = NULL;
    }
    return 0;
  }

  /* 1DEED0 and 1512B0's view of it: the points of the patrol a unit is on, or
   * will go back to after a fight. 0 when there is none. */
  int ps2_live_world_patrol_route(const ps2_live_world_t *w, const ps2_object_t *o,
                                  ps2_live_patrol_t *out) {
    const ps2_behavior_slot_t *slot = o->fC8;
    const ps2_path_node_t *node;
    (void)w;
    memset(out, 0, sizeof *out);
    if (slot == NULL || slot->state == NULL)
      return 0;
    if ((node = slot->state->f164) != NULL)
      out->index = (int32_t)slot->state->f168;
    else {
      const ps2_path_chain_t *chain = o->fB4;
      if (slot->state->f44[0] != 0x2C7 || chain == NULL)
        return 0;
      while (chain->child != NULL)
        chain = chain->child;
      node = chain->node;
      out->index = chain->f10;
      out->walking = 1;
    }
    if (node == NULL || (node->f18 & 1u) == 0 || (int8_t)node->f20 < 2 ||
        (int8_t)node->f20 > PS2_LIVE_PATROL_POINTS)
      return 0;
    out->count = (int8_t)node->f20;
    out->flags = node->f18 & 7u;
    if (out->index < 0 || out->index >= out->count)
      out->index = out->count - 1;
    for (int i = 0; i < out->count; ++i)
      if (ps2_func_1FD4E0(out->points[i], node, i) < 0)
        return -1;
    return 1;
  }

  /* 151230: keep the route in the behaviour while the unit fights. */
  static int live_keep_patrol(ps2_live_world_t *w, ps2_behavior_state_t *state,
                              const ps2_live_patrol_t *route) {
    ps2_path_node_t *node;
    if (ps2_func_151450(state, &w->path_pools) < 0)
      return -1;
    if ((node = ps2_func_1FC6C0(&w->path_pools, -1)) == NULL)
      return 0;
    for (int i = 0; i < route->count; ++i)
      if (ps2_func_1FD630(node, route->points[i]) < 0)
        return -1;
    node->f18 = route->flags;
    state->f164 = node;
    state->f168 = (uint32_t)route->index;
    return 1;
  }

  /* 1512B0, with the route handed to 2F4 at once instead of through +88. */
  static int live_resume_patrol(ps2_live_world_t *w, ps2_object_t *o,
                                ps2_behavior_state_t *state) {
    ps2_live_patrol_t route;
    const float *last;
    if (ps2_live_world_patrol_route(w, o, &route) <= 0)
      return ps2_func_151450(state, &w->path_pools) < 0 ? -1 : 0;
    last = route.points[route.count - 1];
    if (live_target_vt17C(o, 0, 1, last[0], last[2], last[1], 0.0f) < 0)
      return -1;
    state->f44[0] = 0x2C7;
    state->f44[2] = 0x263;
    state->f148 = 0;
    return 1;
  }

  static int live_auto_combat_players(ps2_live_world_t * w) {
    size_t p;
    for (p = 1; p < w->registry.player_count; ++p) {
      const ps2_object_list_t *pl = &w->players[p].objects;
      int16_t i;
      for (i = 0; i < pl->count; ++i) {
        ps2_object_t *u = pl->items[i];
        ps2_object_t *best = NULL;
        ps2_behavior_slot_t *slot = NULL;
        ps2_live_patrol_t route = {0};
        int patrol = 0;
        if (u == NULL || u->master == NULL || u->state != 2 || u->fCC == NULL ||
            u->f1C != NULL ||
            (u->master->type != GENIE_UNIT_CREATABLE &&
             u->master->type != GENIE_UNIT_BUILDING))
          continue;
        if (u->vtable == NULL || u->vtable->get_behavior == NULL ||
            u->vtable->get_behavior(u, &slot) < 0)
          return live_error("unbound automatic combat behavior");
        if (slot == NULL || slot->state == NULL)
          continue;
        /* Idle units, and those on patrol, which leave it to fight (2C93E0). */
        if ((u->fCC->head == NULL ? slot->state->f164 != NULL
                                  : slot->state->f44[0] == 0x2C7) &&
            (patrol = ps2_live_world_patrol_route(w, u, &route)) < 0)
          return -1;
        if ((u->fCC->head != NULL && patrol == 0) || slot->state->f44[0] == 0x2C8 ||
            (u->f64 != -1 && !ps2_live_world_unit_idle(u)))
          continue;
        if (slot->state->f2B >= 6 && slot->state->f2B <= 8 &&
            u->master->native_attributes && u->master->attack_count > 0 &&
            u->master->attacks != NULL) {
          if (live_auto_target_148050(w, u, slot->state, &best) < 0)
            return -1;
          if (best != NULL) {
            if ((patrol && live_keep_patrol(w, slot->state, &route) < 0) ||
                live_behavior_attack_14D170(w, slot->state, best) < 0)
              return -1;
            continue;
          }
        }
        if (patrol) {
          if (u->fCC->head == NULL && live_resume_patrol(w, u, slot->state) < 0)
            return -1;
          continue;
        }
        if (slot->state->f2B == 5) {
          int busy;
          if (u->master->speed <= 0.0f)
            continue;
          if (u->owner->resource_f00 == 1 && slot->state->f2E != 3) { /* 14F6D0 */
            if (live_auto_target_148050(w, u, slot->state, &best) < 0)
              return -1;
            if (best != NULL) {
              if (live_behavior_attack_14D170(w, slot->state, best) < 0)
                return -1;
              continue;
            }
          }
          if ((busy = live_monk_idle_2C6F60(w, slot->state)) < 0)
            return -1;
          if (busy)
            continue;
        }
        /* 2C93E0: back to its place, for the players that are not computers. */
        if (slot->state->f2B >= 5 && slot->state->f2B <= 7 && slot->state->f2E != 0 &&
            u->f64 == -1 && slot->state->f44[0] == -1 &&
            (slot->state->f2E == 3 || u->owner->resource_f00 != 1)) {
          int back = live_behavior_return_14C880(slot->state);
          if (back < 0)
            return -1;
          if (back)
            continue;
        }
      }
    }
    return 1;
  }

  static int ai_auto_combat_scan(ps2_live_world_t *w) {
    int result;
    live_places_begin(w);
    result = live_auto_combat_players(w);
    live_places_end();
    return result;
  }

  static int live_status_player_count(const ps2_live_world_t *w) {
    int n = (int)w->registry.player_count;
    return n > PS2_SCN_MAX_PLAYERS ? PS2_SCN_MAX_PLAYERS : n;
  }

  static void live_refresh_outcome(ps2_live_world_t *w) {
    int status;
    if (w->active_player < 1 || w->active_player >= PS2_SCN_MAX_PLAYERS)
      return;
    status = w->players[w->active_player].fBA6;
    if (w->outcome == 0 && status != 0)
      w->audio_events |= PS2_LIVE_AUDIO_OUTCOME;
    if (status == 1)
      w->outcome = 1;
    else if (status == 2)
      w->outcome = -1;
  }

  void ps2_live_world_set_player_status(ps2_live_world_t *w, int player,
                                        int status) {
    ps2_object_player_t *pl;
    if (w == NULL || player < 0 || player >= live_status_player_count(w) ||
        status < 0 || status > 2)
      return;
    pl = &w->players[player];
    if (pl->fBA6 == (uint8_t)status)
      return;
    pl->fBA6 = (uint8_t)status;
    /* 202830: single player only kills the loser's objects after 60 s. */
    if (status == 2 && w->world_time_ms > 60000u) {
      for (int16_t i = 0; i < pl->objects.count; ++i) {
        ps2_object_t *o = pl->objects.items[i];
        if (o != NULL && o->state <= 2) {
          o->hitpoints = 0.0f;
          o->state = 3;
        }
      }
    }
    live_refresh_outcome(w);
  }

  void ps2_live_world_award_victory(ps2_live_world_t *w, int player) {
    if (w != NULL && player >= 1 && player < live_status_player_count(w) &&
        w->players[player].fBA6 == 0)
      ps2_live_world_set_player_status(w, player, 1);
  }

  void ps2_live_world_declare_victory(ps2_live_world_t *w, int player) {
    const ps2_scn_world_t *scn;
    int n, q;
    if (w == NULL || w->session == NULL || w->session->world == NULL)
      return;
    n = live_status_player_count(w);
    if (player < 1 || player >= n)
      return;
    scn = w->session->world;
    ps2_live_world_award_victory(w, player);
    for (q = 1; q < n; ++q) {
      int lose;
      if (q == player)
        continue;
      if (scn->player[player].fC58 == 0 || w->diplomacy[player][q] != 0)
        lose = 1;
      else
        lose = w->diplomacy[q][player] != 0 || scn->player[q].fC58 == 0;
      /* 204A90/204AC0 leave players whose game is already decided. */
      if (w->players[q].fBA6 == 0)
        ps2_live_world_set_player_status(w, q, lose ? 2 : 1);
    }
  }

  static int live_master_keeps_alive(const ps2_object_master_t *m) {
    static const int16_t classes[] = {0x0b, 0x1e, 0x1b, 0x34, 0x27, 0x01,
                                      0x2a, 0x15, 0x14, 0x02, 0x13, 0x31,
                                      0x25, 0x3a, 0x0e};
    static const int16_t ids[] = {0x46, 0x67, 0xd1, 0x80, 0x256,
                                  0x248, 0x44, 0x232};
    size_t i;
    for (i = 0; i < sizeof classes / sizeof classes[0]; ++i)
      if (m->unit_class == classes[i])
        return 0;
    for (i = 0; i < sizeof ids / sizeof ids[0]; ++i)
      if (m->id == ids[i])
        return 0;
    if ((m->id >= 0x270 && m->id <= 0x272) || (m->id >= 0x2c8 && m->id <= 0x2cf))
      return 0;
    return 1;
  }

  /* 2DD3F0 defeat scan: any live qualifying object or pending foundation. */
  static int live_player_has_presence(const ps2_object_player_t *pl) {
    for (int16_t i = 0; i < pl->objects.count; ++i) {
      const ps2_object_t *o = pl->objects.items[i];
      if (o == NULL || o->master == NULL)
        continue;
      if (o->state == 2 && live_master_keeps_alive(o->master))
        return 1;
      if (o->state == 0 &&
          (o->master->unit_class == 0x33 || o->master->unit_class == 0x36))
        return 1;
    }
    return 0;
  }

  static void live_fill_score_attrs(const ps2_live_world_t *w,
                                    ps2_score_attrs_t *attrs) {
    int p;
    memset(attrs, 0, sizeof *attrs);
    attrs->player_count = live_status_player_count(w);
    for (p = 0; p < attrs->player_count && p < PS2_SCORE_MAX_PLAYERS; ++p) {
      attrs->rows[p] = w->players[p].resources;
      attrs->counts[p] = w->players[p].resource_count;
    }
  }

  void ps2_live_world_player_name(const ps2_live_world_t *w, int player,
                                  char *out, size_t size) {
    const ps2_scenario_t *scenario;
    const char *name = "";
    if (out == NULL || size == 0)
      return;
    out[0] = '\0';
    if (w == NULL || player < 1 || player > PS2_SCN_PLAYERS || player >= PS2_SCN_MAX_PLAYERS)
      return;
    scenario = &w->session->world->scenario;
    if (scenario->player_name_id[player - 1] >= 0)
      name = ps2_ui_string((unsigned)scenario->player_name_id[player - 1]);
    if (name[0] == '\0')
      name = scenario->player_name[player - 1];
    if (name[0] == '\0')
      name = w->session->world->player[player].name;
    if (name == NULL || name[0] == '\0')
      snprintf(out, size, ps2_ui_string(9652), player);
    else
      snprintf(out, size, "%s", name);
  }

  /* Both see the other as an ally and both allow an allied victory. */
  static int live_shares_victory(const ps2_live_world_t *w, int a, int b) {
    const ps2_scn_player_t *player = w->session->world->player;
    return player[a].fC58 != 0 && player[b].fC58 != 0 && w->diplomacy[a][b] == 0 &&
           w->diplomacy[b][a] == 0;
  }

  /* 2F9F30, the messages about wonders, relics and time. The notices it also
   * sends to the computer players (vt+118) have no receiver in this port. */
  static int live_victory_notice(void *game, int32_t message, int32_t player, int32_t value,
                                 int32_t object, int32_t a5) {
    ps2_live_world_t *w = game;
    char text[256], name[128] = "";
    const char *format;
    int me, mine, standard, sound = 0, id, named = 0;
    (void)a5;
    if (w == NULL)
      return live_error("missing original game for a victory notice");
    me = w->active_player;
    if (message >= 0x6C && message <= 0x73) /* 2E2510 */
      for (int q = 1; q < PS2_SCN_MAX_PLAYERS; ++q)
        ps2_ai_script_event(w->ai_players[q], player, message);
    standard = w->victory.mode == PS2_LIVE_VICTORY_STANDARD;
    if (player >= 1 && player < PS2_SCN_MAX_PLAYERS)
      ps2_live_world_player_name(w, player, name, sizeof name);
    mine = player == me ? 2 : player >= 1 && player < PS2_SCN_MAX_PLAYERS && me >= 1 &&
           me < PS2_SCN_MAX_PLAYERS && live_shares_victory(w, player, me);
    switch (message) {
    case 0x6C:
      sound = 0x410A;
      id = mine == 2 ? 3058 : 3019;
      named = mine != 2;
      break;
    case 0x6D:
      sound = 0x4107;
      named = mine != 2;
      id = !standard ? (mine == 2 ? 3054 : 3055) : mine == 2 ? 3020 : mine ? 3021 : 3022;
      break;
    case 0x6E:
      if (!standard)
        return 1;
      sound = 0x4109;
      id = mine == 2 ? 3023 : 3024;
      named = mine != 2;
      break;
    case 0x72: id = mine ? 3028 : 3029; break;
    case 0x73: sound = 0x4102; id = 3030; break;
    case 0x82: case 0x83:
      if (mine)
        return 1;
      id = 3105;
      named = 1;
      break;
    case 0x8D: case 0x8E:
      if (mine)
        return 1;
      id = 3104;
      break;
    case 0x8F: case 0x90: id = 3108; break;
    default:
      return live_error("unbound original victory notice");
    }
    if (live_play_sound_25D060(sound) < 0)
      return -1;
    format = ps2_ui_string((unsigned)id);
    if (named)
      snprintf(text, sizeof text, format, name, (int)(value / 10));
    else
      snprintf(text, sizeof text, format, (int)(value / 10));
    snprintf(w->chat_text, sizeof w->chat_text, "%s", text);
    w->instruction_timer_ms = PS2_LIVE_CHAT_MS;
    w->audio_events |= PS2_LIVE_AUDIO_BANNER;
    if (ps2_live_world_record_message(w, text) < 0)
      return -1;
    if (message >= 0x6C && message <= 0x6E && me >= 0 && me < PS2_SCN_MAX_PLAYERS &&
        w->players[me].fBA6 != 2) {
      ps2_object_t *o = ps2_func_332E60(&w->registry, object);
      if (o != NULL)
        ps2_live_world_record_event(w, o);
    }
    return 1;
  }

  /* 2F9F30 cases 0x72 and 0x73: while someone holds every relic, all players
   * see the monasteries that keep them, through an object 201 of their own. */
  static int live_relic_sight(ps2_live_world_t *w, int show) {
    int n = live_status_player_count(w);
    for (int i = 0; i < w->registry.capacity; ++i) {
      ps2_object_t *o = w->registry.objects[i];
      if (o == NULL || o->master == NULL)
        continue;
      if (!show) {
        if (o->master->id == 0xC9 && o->state <= 2 && o->owner != NULL &&
            o->owner->number > 0 &&
            (o->vtable == NULL || o->vtable->state3 == NULL || o->vtable->state3(o) < 0))
          return live_error("could not remove the sight of the relics");
      } else if (o->master->id == 0x68 && o->f16C > 0 && o->owner != NULL &&
                 o->owner->number > 0) {
        for (int p = 1; p < n; ++p)
          if (ps2_live_world_spawn_unit(w, p, 0xC9, o->x, o->y, 0.0f, 2) == NULL)
            return live_error("could not show the relics to every player");
      }
    }
    return 1;
  }

  static int live_team_score(const ps2_live_world_t *w, int p) {
    int32_t total = ps2_score_total(&w->scores[p]), members = 1;
    for (int q = 1; q < live_status_player_count(w); ++q)
      if (q != p && live_shares_victory(w, p, q)) {
        total += ps2_score_total(&w->scores[q]);
        ++members;
      }
    return total / members;
  }

  /* 3132A0 up to its call to 3319E0. World+9DA8 (ruins) is always 0 and its
   * rules are left out. */
  static int live_victory_rules(ps2_live_world_t *w, float step) {
    ps2_live_victory_t *v = &w->victory;
    int n = live_status_player_count(w), group[PS2_SCN_MAX_PLAYERS] = {0};
    if (v->mode == PS2_LIVE_VICTORY_TIME) {
      if (v->time_left < 1000.0f && !v->time_notice[0]) {
        v->time_notice[0] = 1;
        if (live_victory_notice(w, 0x8F, -1, 1000, -1, 0) < 0)
          return -1;
      }
      if (v->time_left < 500.0f && !v->time_notice[1]) {
        v->time_notice[1] = 1;
        if (live_victory_notice(w, 0x90, -1, 500, -1, 0) < 0)
          return -1;
      }
      if (v->time_left >= 1.0f && (v->time_left -= step * 2.0f) < 1.0f) {
        int best = -1, winner = 0;
        for (int p = 1; p < n; ++p) {
          int score = live_team_score(w, p);
          if (score > best) {
            best = score;
            winner = p;
          }
        }
        if (winner != 0) {
          ps2_live_world_declare_victory(w, winner);
          v->reason = 103;
        }
      }
    }
    if (v->relics <= 0)
      return 1;
    for (int first = 1; first < n; ++first) {
      int held = 0;
      float left;
      if (group[first] != 0)
        continue;
      group[first] = first;
      for (int p = 1; p < n; ++p)
        if (group[p] == 0 && live_shares_victory(w, first, p))
          group[p] = first;
      for (int p = first; p < n; ++p)
        if (group[p] == first && w->players[p].fBA6 == 0 && w->players[p].resources != NULL)
          held += ps2_func_123350(w->players[p].resources[7]);
      left = v->relic_time[first];
      if (held != v->relics) {
        if (left == -1.0f)
          continue;
        for (int p = first; p < n; ++p)
          if (group[p] == first && w->players[p].resource_count > 55) {
            w->players[p].resources[55] = 0.0f;
            v->relic_time[p] = -1.0f;
          }
        if (v->mode == PS2_LIVE_VICTORY_STANDARD &&
            (live_victory_notice(w, 0x73, first, 0, -1, 0) < 0 || live_relic_sight(w, 0) < 0))
          return -1;
        continue;
      }
      if (left != -1.0f) {
        if (left < 1.0f || v->mode != PS2_LIVE_VICTORY_STANDARD)
          continue;
        left -= step * 2.0f;
        for (int p = first; p < n; ++p)
          if (group[p] == first)
            v->relic_time[p] = left;
        if (left < 1000.0f && !v->relic_notice[0]) {
          v->relic_notice[0] = 1;
          if (live_victory_notice(w, 0x8D, first, 1000, -1, 0) < 0)
            return -1;
        }
        if (left < 500.0f && !v->relic_notice[1]) {
          v->relic_notice[1] = 1;
          if (live_victory_notice(w, 0x8E, first, 500, -1, 0) < 0)
            return -1;
        }
        if (left < 1.0f) {
          ps2_live_world_declare_victory(w, first);
          v->reason = 101;
        }
        continue;
      }
      for (int p = first; p < n; ++p)
        if (group[p] == first && w->players[p].resource_count > 55)
          w->players[p].resources[55] = 1.0f;
      if (v->mode == PS2_LIVE_VICTORY_STANDARD) {
        static const float limit[] = {2000.0f, 2000.0f, 2000.0f, 3000.0f, 3500.0f, 4000.0f};
        int32_t size = -1;
        if (live_game_2FEAA0(w, &size) < 0)
          return -1;
        left = size >= 0 && size < 6 ? limit[size] : 3000.0f;
        v->relic_notice[0] = v->relic_notice[1] = 0;
        for (int p = first; p < n; ++p)
          if (group[p] == first)
            v->relic_time[p] = left;
        if (live_victory_notice(w, 0x72, first, ps2_func_123350(left), -1, 0) < 0 ||
            live_relic_sight(w, 1) < 0)
          return -1;
      }
    }
    return 1;
  }

  /* 316D70 */
  static int live_score_reached(const ps2_live_world_t *w, int p) {
    return live_team_score(w, p) >= w->victory.score;
  }

  /* 204D30: with allied victory, every ally must be in on it. */
  static void live_check_score(ps2_live_world_t *w, int p) {
    const ps2_scn_player_t *player = w->session->world->player;
    int n = live_status_player_count(w);
    if (w->victory.mode != PS2_LIVE_VICTORY_SCORE ||
        w->players[p].fBA6 == 2 || !live_score_reached(w, p))
      return;
    if (player[p].fC58 != 0)
      for (int q = 1; q < n; ++q) {
        if (q != p && w->diplomacy[p][q] != 0)
          continue;
        if (w->players[q].fBA6 == 2)
          continue;
        for (int r = 1; r < n; ++r)
          if (r != q && w->diplomacy[q][r] == 0 &&
              (w->diplomacy[r][q] != 0 || player[r].fC58 == 0))
            return;
        if (player[q].fC58 == 0 || !live_score_reached(w, q))
          return;
      }
    ps2_live_world_set_player_status(w, p, 1);
    w->victory.reason = 2;
  }

  int ps2_live_world_clocks(const ps2_live_world_t *w, ps2_live_clock_t out[PS2_LIVE_CLOCKS]) {
    const ps2_live_victory_t *v;
    int count = 0;
    if (w == NULL || out == NULL)
      return 0;
    v = &w->victory;
#define CLOCK(k, p, value) \
    out[count++] = (ps2_live_clock_t){(k), (p), ((int)(value) + 4) / 5 * 5 / 10}
    if (v->mode == PS2_LIVE_VICTORY_TIME)
      CLOCK(PS2_LIVE_CLOCK_TIME, 0, v->time_left);
    else if (v->mode == PS2_LIVE_VICTORY_STANDARD)
      for (int p = 1; p < live_status_player_count(w); ++p) {
        int shown = v->relic_time[p] == -1.0f;
        if (v->wonder_time[p] > 0) {
          CLOCK(PS2_LIVE_CLOCK_WONDER, p, v->wonder_time[p]);
          if (count == PS2_LIVE_CLOCKS)
            break;
        }
        for (int q = 1; q < p && !shown; ++q) /* once for each team */
          shown = live_shares_victory(w, p, q);
        if (shown)
          continue;
        CLOCK(PS2_LIVE_CLOCK_RELICS, p, v->relic_time[p]);
        if (count == PS2_LIVE_CLOCKS)
          break;
      }
#undef CLOCK
    return count;
  }

  int ps2_live_world_update_status(ps2_live_world_t *w, uint32_t dt_ms) {
    ps2_score_attrs_t attrs;
    int n, p, won = 0, lost = 0, alive = 0, allied = 0, ref = -1;
    const ps2_scn_world_t *scn;

    if (w == NULL || w->session == NULL || w->session->world == NULL)
      return -1;
    scn = w->session->world;
    n = live_status_player_count(w);
    w->status_accum_ms += dt_ms;
    while (w->status_accum_ms >= 1000u) {
      w->status_accum_ms -= 1000u;
      live_attack_alerts_second(w);
      for (p = 1; p < n; ++p) {
        ps2_object_player_t *pl = &w->players[p];
        const ps2_visibility_t *vis = w->visibility[p];
        float *r = pl->resources;
        if (r == NULL || pl->resource_count <= 45)
          continue;
        ps2_score_history_second(&w->score_history[p], w->score_event_head[p],
                                  r[37], r[40]);
        if (vis != NULL && vis->area > 0)
          r[22] = (float)vis->explored / (float)vis->area * 100.0f;
        r[44] = r[20] - (r[19] - r[11]);
        if (r[44] < 0.0f)
          r[44] = 0.0f;
        /* The king count is player+0x1138: every object of master 434 that the
         * player owns in any state, so a king in a garrison still counts. */
        if (pl->fBA6 == 0 &&
            (!live_player_has_presence(pl) ||
             (w->session->regicide && pl->counts_a.by_id[434] == 0))) {
          ps2_live_world_set_player_status(w, p, 2);
          r[45] = 0.0f;
        }
      }
    }
    /* 2042D0 -> 315F40 after the second loop. */
    live_fill_score_attrs(w, &attrs);
    for (p = 1; p < n; ++p)
      ps2_score_update(&w->scores[p], &attrs, p);

    if (w->game_over)
      return 1;
    if (live_victory_rules(w, (float)dt_ms / 1000.0f) < 0)
      return -1;
    /* 3319E0 conquest. */
    for (p = 1; p < n; ++p) {
      int status;
      live_check_score(w, p);
      status = w->players[p].fBA6;
      if (status == 2) {
        ++lost;
      } else if (status == 1) {
        ++won;
      } else {
        ++alive;
        if (ref < 0) {
          ref = p;
          allied = 1;
        } else if (scn->player[p].fC58 == 0 || w->diplomacy[ref][p] != 0 ||
                   w->diplomacy[p][ref] != 0) {
          allied = -1;
        }
      }
    }
    if (won == 0) {
      if (scn->scenario.f0008 != 0 &&
          ((lost > 0 && allied == 1) || alive == 0)) {
        for (p = 1; p < n; ++p)
          if (w->players[p].fBA6 == 0)
            ps2_live_world_set_player_status(w, p, 1);
        w->victory.reason = 1;
        w->game_over = 1;
      }
    } else {
      for (p = 1; p < n; ++p)
        if (w->players[p].fBA6 == 0)
          ps2_live_world_set_player_status(w, p, 2);
      w->game_over = 1;
    }
    live_refresh_outcome(w);
    return 1;
  }

  void ps2_live_world_score_summary(const ps2_live_world_t *w,
                                    ps2_score_summary_t *out) {
    int p, n;
    if (out == NULL)
      return;
    memset(out, 0, sizeof *out);
    if (w == NULL)
      return;
    n = live_status_player_count(w);
    out->valid = 1;
    out->player_count = n;
    out->elapsed_ms = w->world_time_ms;
    out->active_player = (uint8_t)w->active_player;
    out->reason = w->victory.reason;
    for (p = 1; p < n && p < PS2_SCORE_MAX_PLAYERS; ++p) {
      const ps2_object_player_t *pl = &w->players[p];
      out->present[p] = pl->resources != NULL;
      out->status[p] = pl->fBA6;
      /* The colour's own first word, 0 blue; the port's id is one more. */
      out->color[p] = (uint8_t)((pl->color != NULL && pl->color->id > 0 ? pl->color->id : p) - 1);
      out->team[p] = w->session != NULL && w->session->team[p] > 1 ? w->session->team[p] : 1;
      out->score[p] = w->scores[p];
      if (w->session != NULL) {
        for (int c = 1; c < (int)GENIE_CIV_COUNT; ++c)
          if (w->session->player_civ[p] == w->session->civilizations[c] &&
              w->session->player_civ[p] != NULL) {
            out->civilization[p] = (uint8_t)c;
            break;
          }
      }
      out->history[p] = w->score_history[p];
      memset(out->history[p].events, 0, sizeof out->history[p].events);
      {
        const ps2_event_t *event = w->score_event_head[p];
        int e = 0;
        /* 27B8D0/27B850 enumerate the live list, not allocation-slot order. */
        while (event != NULL && e < PS2_EVENT_POOL_COUNT) {
          out->history[p].events[e] = *event;
          out->history[p].events[e++].next = NULL;
          event = event->next;
        }
        if (event != NULL) {
          fprintf(stderr, "ps2_live_world: unterminated score event list for player %d\n", p);
          out->valid = 0;
          return;
        }
      }
    }
  }

  int ps2_live_world_tick(ps2_live_world_t * w, uint32_t dt_ms) {
    float step;
    int i, keep;

    if (w == NULL)
      return -1;
    live_bind(w);
    if (dt_ms == 0)
      dt_ms = 16;
    if (dt_ms > PS2_LIVE_TICK_MAX_MS)
      dt_ms = PS2_LIVE_TICK_MAX_MS;

    w->world_time_ms += dt_ms;
    w->sound_view.world_random = (w->sound_view.world_random * 1103515245u + 12345u) >> 8 & 0x7fffu;
    w->registry.timestamp = w->world_time_ms;
    w->registry.step_ms = (int16_t)dt_ms;
    w->derived_motion_view.world_timestamp = w->registry.timestamp;
    w->effect_world_view.timestamp = w->registry.timestamp;
    w->effect_emission_view.game_world_random = w->sound_view.world_random;
    /* 331488: expire timed effects before objects move or emit new ones. */
    if (ps2_func_2611E0(&w->effect_manager) < 0)
      return -1;
    step = (float)dt_ms / 1000.0f;
    w->path_world_view.step = step;
    w->action_attack_view.step = step;
    w->action_gather_view.step = step;
    w->action_missile_view.world_fAC = step;
    w->action_k6E_view.step = step;
    w->action_k7A_view.step = step;
    w->action_k7A_view.game_world_9DA0 = w->victory.mode;

    /* 331270: every player accumulates AI time (world+0x9D08[p] += step);
     * after the update the active player's time resets and the UnitAI gate
     * (world+0x9D04) rotates round-robin over the players. */
    for (i = 0; (size_t)i < w->registry.player_count && i < PS2_SCN_MAX_PLAYERS; ++i)
      w->registry.ai_player_time[i] += dt_ms;
    /* The groups of a player move before the units of that player. Here the
     * units of all players move together, so all the groups go first. */
    if (live_has_groups(w)) {
      if (ps2_func_333930(&w->group_view) < 0)
        return live_error("the groups of an order could not be joined");
      for (i = 0; (size_t)i < w->registry.player_count && i < PS2_SCN_MAX_PLAYERS; ++i)
        if (ps2_group_player_turn(&w->group_view, i) < 0)
          return live_error("a group of units could not move");
      for (i = 0; (size_t)i < w->registry.player_count && i < PS2_SCN_MAX_PLAYERS; ++i)
        w->players[i].motion_f0C = 0; /* 2042D0 */
    }
    if (ps2_object_update_registry_tick(&w->registry, &w->update_view) < 0)
      return -1;
    /* Commands queued during the update (AI STOP 0x2C2) run before the AI
     * acts on the new objects, like the command turn following the update. */
    if (ps2_live_world_flush_ai_orders(w) < 0)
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
      if (ai_auto_combat_scan(w) < 0)
        return -1;
    }

    if (ps2_triggers_tick(w, dt_ms) < 0)
      return live_error("scenario trigger failed");
    if (ps2_live_world_update_status(w, dt_ms) < 0)
      return -1;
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

    for (i = 0; i < w->registry.capacity; ++i) {
      ps2_object_t *o = w->registry.objects[i];
      float dx, dy, d2, rx, ry;
      int vis;
      if (o == NULL || o->master == NULL || o->state > 2 || o->f1C != NULL)
        continue;
      vis = ps2_live_world_seen(w, ps2_func_197F40(o, active));
      if (vis != 0x0F && (vis <= 0 || o->master->f57 == 0))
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
    return ps2_func_1DBE50(best);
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
    w->effect_audio_view.camera_x = cam_x;
    w->effect_audio_view.camera_y = cam_y;
    w->effect_audio_view.viewport_height = viewport_h;
    w->effect_audio_view.world_fA4 = audio_scale;
  }

  int ps2_live_world_select(ps2_live_world_t * w, ps2_object_t * obj,
                            int append) {
    int i;
    obj = ps2_func_1DBE50(obj);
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

  static void live_center_object(ps2_live_world_t *w, const ps2_object_t *o,
                                  int integral) {
    float x = integral ? (float)ps2_func_123350(o->x) : o->x;
    float y = integral ? (float)ps2_func_123350(o->y) : o->y;
    w->pending_cam_x = fminf(fmaxf(x, 0.0f), (float)w->map_copy.width - 1.0f);
    w->pending_cam_y = fminf(fmaxf(y, 0.0f), (float)w->map_copy.height - 1.0f);
    w->has_pending_cam = 1;
  }

  ps2_object_t *ps2_live_world_find_building(const ps2_live_world_t *w,
                                             int16_t master_id,
                                             const ps2_object_t *after) {
    const ps2_object_list_t *list;
    int i, passed = 0;
    if (w == NULL || w->active_player <= 0 ||
        w->active_player >= (int)w->registry.player_count ||
        master_id < 0 || master_id >= PS2_OBJECT_MASTER_LIMIT) {
      (void)live_error("invalid building lookup");
      return NULL;
    }
    list = &w->players[w->active_player].objects;
    if (after != NULL)
      for (i = 0; i < list->count; ++i) {
        ps2_object_t *o = list->items[i];
        if (o == NULL || o->master == NULL)
          continue;
        if (passed && o->master->id == master_id && o->state < 3)
          return o;
        if (o == after)
          passed = 1;
      }
    for (i = 0; i < list->count; ++i) {
      ps2_object_t *o = list->items[i];
      if (o != NULL && o->master != NULL &&
          o->master->id == master_id && o->state == 2)
        return o;
    }
    return NULL;
  }

  int ps2_live_world_goto_building(ps2_live_world_t *w, int16_t master_id) {
    ps2_object_t *after = NULL, *building;
    if (w == NULL || w->active_player <= 0 ||
        w->active_player >= (int)w->registry.player_count ||
        master_id < 0 || master_id >= PS2_OBJECT_MASTER_LIMIT)
      return live_error("invalid goto building command");
    if (w->selected_count > 0)
      after = ps2_func_332E60(&w->registry,
                             w->selected_ids[w->selected_count - 1]);
    building = ps2_live_world_find_building(
        w, master_id, after != NULL && after->master != NULL &&
            after->master->id == master_id ? after : NULL);
    if (building == NULL && master_id == 109)
      building = ps2_live_world_find_building(
          w, 444, after != NULL && after->master != NULL &&
              after->master->id == 444 ? after : NULL);
    if (building != NULL) {
      (void)ps2_live_world_select(w, building, 0);
      live_center_object(w, building, 0);
    }
    return 0;
  }

  int ps2_live_world_center_selection(ps2_live_world_t *w) {
    ps2_object_t *o;
    if (w == NULL)
      return live_error("invalid center selection command");
    if (w->selected_count > 0) {
      o = ps2_func_332E60(&w->registry,
                         w->selected_ids[w->selected_count - 1]);
      if (o != NULL)
        live_center_object(w, o, 1);
    }
    return 0;
  }

  int ps2_live_world_control_group(ps2_live_world_t *w, int group, int action) {
    ps2_object_list_t *list;
    ps2_object_t *primary = NULL;
    int i;
    if (w == NULL || w->active_player <= 0 ||
        w->active_player >= (int)w->registry.player_count ||
        action < PS2_LIVE_GROUP_CREATE || action > PS2_LIVE_GROUP_DISSOLVE ||
        (action != PS2_LIVE_GROUP_DISSOLVE && (group < 1 || group > 9)))
      return live_error("invalid control group command");
    list = &w->players[w->active_player].objects;
    if (action == PS2_LIVE_GROUP_SELECT || action == PS2_LIVE_GROUP_CENTER)
      w->selected_count = 0;
    if (action == PS2_LIVE_GROUP_SELECT || action == PS2_LIVE_GROUP_CENTER ||
        action == PS2_LIVE_GROUP_ADD) {
      int first = 1;
      for (i = 0; i < list->count; ++i) {
        ps2_object_t *o = list->items[i];
        int j, present = 0;
        if (o == NULL || o->master == NULL || o->f37 != group)
          continue;
        if (first && w->selected_count > 0) {
          uint8_t kind = 0xFF;
          primary = ps2_func_332E60(
              &w->registry, w->selected_ids[w->selected_count - 1]);
          for (j = 0; j < w->selected_count; ++j) {
            ps2_object_t *s = ps2_func_332E60(&w->registry, w->selected_ids[j]);
            if (s != NULL && s->master != NULL && s->master->f75 < kind)
              kind = s->master->f75;
          }
          if (primary == NULL || primary->owner != &w->players[w->active_player] ||
              kind != o->master->f75)
            w->selected_count = 0;
        }
        for (j = 0; j < w->selected_count; ++j)
          present |= w->selected_ids[j] == o->id;
        if (!present) {
          if (w->selected_count == PS2_LIVE_MAX_SELECTION)
            break;
          w->selected_ids[w->selected_count++] = o->id;
        }
        if (first && (!present || (o->f36 & 8)) && o->state < 3) {
          live_unit_sound(w, o, o->master->f2C);
          w->audio_events |= PS2_LIVE_AUDIO_SELECT;
        }
        o->f36 &= (uint8_t)~8u;
        primary = o;
        first = 0;
      }
      if (action == PS2_LIVE_GROUP_CENTER && w->selected_count > 0) {
        /* 24DAA0 follows player+CA8, the last object selected by 205CA0. */
        primary = ps2_func_332E60(
            &w->registry, w->selected_ids[w->selected_count - 1]);
        if (primary != NULL)
          live_center_object(w, primary, 0);
      }
    }
    if (action == PS2_LIVE_GROUP_CREATE || action == PS2_LIVE_GROUP_ADD) {
      if (w->selected_count == 0)
        return 0;
      for (i = 0; i < list->count; ++i)
        if (list->items[i] != NULL && list->items[i]->f37 == group)
          list->items[i]->f37 = 0;
    }
    if (action == PS2_LIVE_GROUP_CREATE || action == PS2_LIVE_GROUP_ADD ||
        action == PS2_LIVE_GROUP_DISSOLVE)
      for (i = 0; i < w->selected_count; ++i) {
        ps2_object_t *o = ps2_func_332E60(&w->registry, w->selected_ids[i]);
        if (o != NULL &&
            (action == PS2_LIVE_GROUP_DISSOLVE ||
             (o->owner == &w->players[w->active_player] && !(o->f36 & 8))))
          o->f37 = action == PS2_LIVE_GROUP_DISSOLVE ? 0 : (uint8_t)group;
      }
    return 0;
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
      if (!ps2_live_world_is_mobile(o))
        continue;
      int matched = matches(o, context);
      if (matched < 0)
        return -1;
      if (matched)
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
      int visible = on_screen(o, context);
      if (visible < 0)
        return -1;
      if (!visible)
        continue;
      for (j = 0; j < w->selected_count && !present; ++j)
        present = w->selected_ids[j] == o->id;
      if (!present)
        w->selected_ids[w->selected_count++] = o->id;
    }
    return w->selected_count;
  }

  static int live_has_task(ps2_live_world_t *w, ps2_object_t *u,
                           ps2_object_t *target, int32_t kind, float x, float y) {
    const ps2_object_master_t *m = u->master;
    ps2_object_task_t *task = NULL;
    if (m->tasks == NULL || m->tasks->methods == NULL ||
        m->tasks->methods->select == NULL)
      return 0;
    if (m->tasks->methods->select(m->tasks, u, m, target, kind, 0, x, y,
                                  &w->terrain_map_view, &task) < 0)
      return -1;
    return task != NULL;
  }

  int ps2_live_world_garrison(ps2_live_world_t *w, ps2_object_t *target) {
    int i, ordered = 0;
    if (w == NULL)
      return live_error("invalid garrison order");
    target = ps2_func_1DBE50(target);
    if (target == NULL || target->master == NULL || target->state != 2)
      return 0;
    for (i = 0; i < w->selected_count; ++i) {
      ps2_object_t *u = ps2_func_332E60(&w->registry, w->selected_ids[i]);
      int has;
      if (u == NULL || u == target || u->state > 2 || u->owner == NULL ||
          u->owner->number != w->active_player || u->master == NULL ||
          !ps2_live_world_is_mobile(u) || u->fCC == NULL)
        continue;
      if ((has = live_has_task(w, u, target, 3, target->x, target->y)) < 0)
        return -1;
      if (has == 0)
        continue;
      if (live_leave(w, u) < 0 || ps2_func_26A420(u) < 0 ||
          live_object_vt300(u, target, 0, 3, target->x, target->y, target->z) < 0)
        return -1;
      if (ordered++ == 0)
        live_unit_sound(w, u, u->master->fE0);
    }
    return ordered;
  }

  /* 1EC7B0 as the town bell uses it: complete objects of one master, or of one
   * class when master is -1, within 25 tiles. */
  static int live_near_1EC7B0(const ps2_object_player_t *player, int master, int unit_class,
                              const ps2_object_t *at, ps2_object_t **out, int capacity) {
    const int x = ps2_func_123350(at->x), y = ps2_func_123350(at->y);
    int count = 0;
    for (int i = 0; i < player->objects.count; ++i) {
      ps2_object_t *o = player->objects.items[i];
      if (o == NULL || o->master == NULL || o->state != 2 ||
          (master >= 0 ? o->master->id != master : o->master->unit_class != unit_class) ||
          abs(ps2_func_123350(o->x) - x) > 25 || abs(ps2_func_123350(o->y) - y) > 25)
        continue;
      if (count >= capacity)
        return live_error("too many objects around the town bell");
      out[count++] = o;
    }
    return count;
  }

  /* Town centers, towers and castles, in the order of 2E4640 and 2E4A90. */
  static int live_shelters(const ps2_object_player_t *player, const ps2_object_t *at,
                           ps2_object_t **out, int capacity) {
    int count = live_near_1EC7B0(player, 0x6D, -1, at, out, capacity), more;
    if (count < 0 ||
        (more = live_near_1EC7B0(player, -1, 0x34, at, out + count, capacity - count)) < 0)
      return -1;
    count += more;
    more = live_near_1EC7B0(player, 0x52, -1, at, out + count, capacity - count);
    return more < 0 ? -1 : count + more;
  }

  static int live_bell_heard(ps2_live_world_t *w, const ps2_object_t *at) {
    int32_t pan, attenuation;
    if (ps2_func_26A700(at, &w->object_audio_view, &pan, &attenuation) < 0)
      return -1;
    return attenuation > -3000;
  }

  /* 279C80: back to the work it did before. */
  static int live_resume_279C80(ps2_live_world_t *w, ps2_object_t *unit) {
    int sheltered = ps2_func_26AD20(unit, 0x400);
    ps2_object_t *work = NULL;
    if (sheltered <= 0)
      return sheltered;
    if (ps2_func_26AD60(unit, 0x400) < 0)
      return -1;
    if (unit->f10E >= 0)
      work = ps2_func_332E60(&w->registry, unit->f10E);
    else if (!(unit->f110 > -1.0f && unit->f114 > -1.0f))
      return 1;
    return live_object_vt300(unit, work, 1, -1, unit->f110, unit->f114, 0.0f) < 0 ? -1 : 1;
  }

  enum { LIVE_BELL_OBJECTS = 1000 };

  /* 2E4640: the villagers go to the nearest place with room, the closest ones
   * first. Rings of 5 squared tiles, up to 25 tiles. */
  static int live_bell_on(ps2_live_world_t *w, ps2_object_t *center, int *audible) {
    struct {
      ps2_object_t *villagers[LIVE_BELL_OBJECTS], *shelters[LIVE_BELL_OBJECTS];
      int room[LIVE_BELL_OBJECTS], distance[LIVE_BELL_OBJECTS], place[LIVE_BELL_OBJECTS];
      uint8_t settled[LIVE_BELL_OBJECTS];
    } *b = calloc(1, sizeof *b);
    int villagers, shelters, done = 0, result = -1;
    if (b == NULL)
      return live_error("no memory for the town bell");
    villagers = live_near_1EC7B0(center->owner, -1, 4, center, b->villagers, LIVE_BELL_OBJECTS);
    shelters = live_shelters(center->owner, center, b->shelters, LIVE_BELL_OBJECTS);
    if (villagers < 0 || shelters < 0)
      goto out;
    for (int i = 0; i < shelters; ++i) {
      ps2_object_t *o = b->shelters[i];
      int inside = ps2_func_268530(o), heard = live_bell_heard(w, o);
      if (inside < 0 || heard < 0 || ps2_func_26AD30(o, 0x400, 1) < 0)
        goto out;
      b->room[i] = (int)o->master->f01 - inside;
      *audible |= heard;
    }
    for (int i = 0; i < villagers; ++i) {
      b->distance[i] = 999999;
      b->place[i] = -1;
    }
    for (int limit = 5; !done && limit < 0x272; limit += 5) {
      done = 1;
      for (int i = 0; i < villagers; ++i) {
        ps2_object_t *v = b->villagers[i];
        int place = b->place[i], distance = b->distance[i];
        if (b->settled[i] || v->f1C != NULL)
          continue;
        done = 0;
        if (place < 0 || b->room[place] < 1) {
          const int x = ps2_func_123350(v->x), y = ps2_func_123350(v->y);
          place = -1;
          distance = 999999;
          for (int k = 0; k < shelters; ++k) {
            const int dx = ps2_func_123350(b->shelters[k]->x) - x;
            const int dy = ps2_func_123350(b->shelters[k]->y) - y;
            if (b->room[k] > 0 && dx * dx + dy * dy < distance) {
              distance = dx * dx + dy * dy;
              place = k;
            }
          }
        }
        if (place < 0 || limit < distance) {
          if (distance < 0x272) {
            b->distance[i] = distance;
            b->place[i] = place;
          } else
            b->settled[i] = 1;
          continue;
        }
        if (live_shelter_279B80(w, v) < 0 ||
            live_object_vt300(v, b->shelters[place], 1, 3, b->shelters[place]->x,
                              b->shelters[place]->y, 0.0f) < 0)
          goto out;
        --b->room[place];
        b->settled[i] = 1;
      }
    }
    result = 1;
  out:
    free(b);
    return result;
  }

  /* 2E4A90: everybody who came because of the bell goes back to work. */
  static int live_bell_off(ps2_live_world_t *w, ps2_object_t *center, int *audible) {
    ps2_object_t **found = calloc(LIVE_BELL_OBJECTS, sizeof *found);
    int count, result = -1;
    if (found == NULL)
      return live_error("no memory for the town bell");
    count = live_shelters(center->owner, center, found, LIVE_BELL_OBJECTS);
    if (count < 0)
      goto out;
    for (int i = 0; i < count; ++i) {
      ps2_object_t *o = found[i];
      int heard = live_bell_heard(w, o);
      if (heard < 0 || ps2_func_26AD60(o, 0x400) < 0)
        goto out;
      *audible |= heard;
      for (int k = ps2_func_268530(o) - 1; k >= 0; --k) {
        ps2_object_t *child = ps2_func_268590(o, k);
        int sheltered, left;
        if (child == NULL || child->master == NULL || child->master->type != 70)
          continue;
        if ((sheltered = ps2_func_26AD20(child, 0x400)) < 0)
          goto out;
        if (sheltered == 0)
          continue;
        if ((left = live_unload_26F590(o, child, child->f110, child->f114)) < 0)
          goto out;
        if (left == 0)
          break;
        if (ps2_func_26AD30(child, 0x400, 1) < 0)
          goto out;
      }
    }
    count = live_near_1EC7B0(center->owner, -1, 4, center, found, LIVE_BELL_OBJECTS);
    if (count < 0)
      goto out;
    for (int i = 0; i < count; ++i)
      if (found[i]->f1C == NULL && live_resume_279C80(w, found[i]) < 0)
        goto out;
    result = 1;
  out:
    free(found);
    return result;
  }

  int ps2_live_world_bell_rung(const ps2_object_t *center) {
    return center != NULL && ps2_func_26AD20(center, 0x400) > 0;
  }

  int ps2_live_world_ring_bell(ps2_live_world_t *w, int *audible) {
    int result = 0;
    *audible = 0;
    if (w == NULL)
      return live_error("invalid town bell");
    for (int i = 0; i < w->selected_count; ++i) { /* 2E4F30 */
      ps2_object_t *o = ps2_func_332E60(&w->registry, w->selected_ids[i]);
      int on;
      if (o == NULL || o->master == NULL || o->master->id != 0x6D || o->state != 2 ||
          o->owner == NULL || o->owner->number != w->active_player)
        continue;
      on = !ps2_live_world_bell_rung(o);
      if ((on ? live_bell_on(w, o, audible) : live_bell_off(w, o, audible)) < 0)
        return -1;
      result = 1 + on;
    }
    return result;
  }

  /* Object vt+1A8 197810, then the order state of 14A6F0 (order 0x2CA). The
   * ship itself as the target is what makes 350CD0 unload on arrival. */
  static int live_unload_at_197810(ps2_live_world_t *w, ps2_object_t *o, float x,
                                   float y, float z) {
    ps2_action_state_t *action = ps2_func_139860(o->fCC);
    ps2_behavior_slot_t *slot = NULL;
    int16_t kind = -1;
    if (action != NULL && action->methods->kind_of(action, &kind) < 0)
      return -1;
    if (kind != 0xC) {
      if ((action = ps2_func_366B70(&w->action_pool)) == NULL)
        return 0;
      if (ps2_func_3505E0(action, o, NULL, x, y, z, &w->action_queue_view) < 0 ||
          ps2_func_138D10(o->fCC, &w->action_queue_view) < 0 ||
          o->vtable->queue_action(o, action, &w->action_queue_view) < 0)
        return -1;
    }
    if (action->methods->retarget(action, o, x, y, z) < 0 ||
        o->vtable->get_behavior(o, &slot) < 0)
      return -1;
    if (slot != NULL && slot->state != NULL) {
      ps2_func_147180(slot->state, 0x2CA);
      ps2_func_1471B0(slot->state, 0x266);
      if (ps2_func_14BD20(slot->state, -1, x, y, z) < 0)
        return -1;
    }
    return 1;
  }

  int ps2_live_world_unload_effect(ps2_live_world_t *w, ps2_object_t *o, float x,
                                   float y) {
    if (w == NULL || o == NULL || o->master == NULL)
      return live_error("invalid unload order");
    if (o->master->type == GENIE_UNIT_BUILDING)
      return ps2_live_world_unload(w, o, -1.0f, -1.0f);
    if (o->master->type != GENIE_UNIT_CREATABLE || o->fCC == NULL || x < 0.0f ||
        y < 0.0f || ps2_func_268530(o) <= 0)
      return 0;
    if (ps2_func_26A420(o) < 0)
      return -1;
    return live_unload_at_197810(w, o, x, y, 0.0f);
  }

  int ps2_live_world_unload_selected(ps2_live_world_t *w, float x, float y) {
    int i, r, done = 0;
    int32_t ids[PS2_LIVE_MAX_SELECTION];
    int count;
    if (w == NULL)
      return live_error("invalid unload order");
    /* Units that come out may change the selection. */
    count = w->selected_count;
    for (i = 0; i < count; ++i)
      ids[i] = w->selected_ids[i];
    for (i = 0; i < count; ++i) {
      ps2_object_t *o = ps2_func_332E60(&w->registry, ids[i]);
      if (o == NULL || o->state != 2 || o->owner == NULL || o->master == NULL ||
          o->owner->number != w->active_player)
        continue;
      if ((r = ps2_live_world_unload_effect(w, o, x, y)) < 0)
        return -1;
      done += r > 0;
    }
    return done;
  }

  static int live_can_garrison(const ps2_object_t *o) {
    /* 24E270: the classes that show the Garrison button. */
    static const uint8_t classes[] = {0, 4, 6, 0xC, 0x12, 0x24, 0x2B, 0x2C,
                                      0x2D, 0x2E, 0x2F, 0x32, 0x38, 0x39, 0x3B};
    size_t i;
    if (o->master->id == 700 || o->master->type != GENIE_UNIT_CREATABLE)
      return 0;
    for (i = 0; i < sizeof classes; ++i)
      if (o->master->unit_class == classes[i])
        return 1;
    return 0;
  }

  static int live_can_patrol(const ps2_object_t *o) {
    return o->master->f77 == 4 && live_can_garrison(o);
  }

  static int live_state_of(ps2_object_t *o, ps2_behavior_state_t **state) {
    ps2_behavior_slot_t *slot = NULL;
    if (o->vtable == NULL || o->vtable->get_behavior == NULL ||
        o->vtable->get_behavior(o, &slot) < 0)
      return live_error("unbound object vt+164");
    *state = slot != NULL ? slot->state : NULL;
    return 1;
  }

  /* 19D6C0 for one unit and one point: walk there with order 0x2C7, which
   * makes 34FDC0 ask for a route that goes back and forth. */
  int ps2_live_world_patrol(ps2_live_world_t *w, ps2_object_t *o, float x, float y) {
    ps2_behavior_state_t *state;
    if (w == NULL || o == NULL || o->master == NULL)
      return live_error("invalid patrol order");
    if (o->master->type != GENIE_UNIT_CREATABLE || o->master->speed <= 0.0f ||
        o->state != 2 || o->fCC == NULL || o->f1C != NULL || x < 0.0f || y < 0.0f ||
        o->master->unit_class == 0x36 || o->master->unit_class == 0x33 ||
        (fabsf(x - o->x) < 1.0f && fabsf(y - o->y) < 1.0f))
      return 0;
    if (live_state_of(o, &state) < 0)
      return -1;
    if (live_leave(w, o) < 0 || ps2_func_26A420(o) < 0 || ps2_func_26AD60(o, 0x400) < 0 ||
        (state != NULL && ps2_func_151450(state, &w->path_pools) < 0) ||
        o->vtable->set_motion_flag(o, 1) < 0 ||
        live_target_vt17C(o, 0, 1, x, y, o->z, 0.0f) < 0)
      return -1;
    if (state != NULL) {
      ps2_func_147180(state, 0x2C7);
      ps2_func_1471B0(state, 0x262);
      ps2_func_14BD90(state, -1, -1, x, y, o->z);
    }
    return 1;
  }

  /* The selected units of the player that can take orders. */
  static int live_selected_units(ps2_live_world_t *w, int32_t *ids) {
    int n = 0;
    for (int i = 0; i < w->selected_count; ++i) {
      const ps2_object_t *o = ps2_func_332E60(&w->registry, w->selected_ids[i]);
      if (o != NULL && o->master != NULL && o->owner != NULL && o->state <= 2 &&
          o->owner->number == w->active_player && o->fCC != NULL && o->f1C == NULL &&
          ps2_live_world_is_mobile(o))
        ids[n++] = o->id;
    }
    return n;
  }

  /* Units that go alone may cross each other (26A300). */
  static int live_ignore_singles(ps2_object_t *o, const ps2_group_split_t *split) {
    if (ps2_func_26A420(o) < 0 || o->vtable->set_motion_flag(o, 1) < 0)
      return -1;
    for (int i = 0; i < split->single_count; ++i)
      if (split->singles[i] != o->id && ps2_func_26A300(o, split->singles[i]) < 0)
        return -1;
    return 1;
  }

  typedef struct live_group_goal {
    float x, y;
    ps2_object_t *target;
    int32_t type;
  } live_group_goal_t;

  static int live_group_go(ps2_group_t *group, const ps2_group_view_t *view, void *context) {
    const live_group_goal_t *goal = context;
    return ps2_func_1BB260(group, view, goal->x, goal->y, goal->target);
  }

  static int live_group_patrol_to(ps2_group_t *group, const ps2_group_view_t *view,
                                  void *context) {
    const live_group_goal_t *goal = context;
    const float dx = goal->x - group->position[0], dy = goal->y - group->position[2];
    if (fabsf(dx) < 1.0f && fabsf(dy) < 1.0f)
      return 0;
    return ps2_func_1BB540(group, view, goal->x, goal->y, 0.0f, NULL, 1);
  }

  static int live_group_form(ps2_group_t *group, const ps2_group_view_t *view, void *context) {
    return ps2_func_1B9890(group, view, ((const live_group_goal_t *)context)->type);
  }

  /* 19D6C0 */
  static int live_group_patrol(ps2_live_world_t *w, float x, float y) {
    live_group_goal_t goal = {x, y, NULL, -1};
    int32_t ids[PS2_LIVE_MAX_SELECTION];
    ps2_group_split_t split;
    const ps2_object_t *first = NULL;
    int n = live_selected_units(w, ids), kept = 0;
    for (int i = 0; i < n; ++i) {
      const ps2_object_t *o = ps2_func_332E60(&w->registry, ids[i]);
      if (!live_can_patrol(o) || o->state != 2)
        continue;
      if (first == NULL)
        first = o;
      ids[kept++] = ids[i];
    }
    if (kept == 0)
      return 0;
    if (ps2_func_1A0660(&w->group_view, x, y, ids, kept, NULL, 1, &split) < 0 ||
        ps2_group_order_clusters(&w->group_view, &split, live_group_patrol_to, &goal) < 0)
      return -1;
    for (int i = 0; i < split.single_count; ++i) {
      ps2_object_t *o = ps2_func_332E60(&w->registry, split.singles[i]);
      if (o == NULL)
        continue;
      if (ps2_live_world_patrol(w, o, x, y) < 0 || live_ignore_singles(o, &split) < 0)
        return -1;
    }
    live_unit_sound(w, first, first->master->fE0);
    return kept;
  }

  /* 19DE00 */
  int ps2_live_world_formation_selected(ps2_live_world_t *w, int type) {
    live_group_goal_t goal = {-1.0f, -1.0f, NULL, type};
    int32_t ids[PS2_LIVE_MAX_SELECTION];
    ps2_group_split_t split;
    int n;
    if (w == NULL || (type != 2 && type != 4 && type != 7 && type != 8))
      return live_error("invalid formation order");
    if (!live_has_groups(w))
      return 0;
    n = live_selected_units(w, ids);
    for (int i = 0; i < n; ++i) { /* they stop guarding or following */
      ps2_object_t *o = ps2_func_332E60(&w->registry, ids[i]);
      ps2_behavior_state_t *state;
      if (live_state_of(o, &state) < 0)
        return -1;
      if (state != NULL && (state->f44[0] == 0x2BD || state->f44[0] == 0x2C8) &&
          (ps2_func_26A420(o) < 0 || live_group_stop(w, o) < 0 ||
           o->vtable->leave_group(o) < 0))
        return -1;
    }
    if (ps2_func_1A0660(&w->group_view, -1.0f, -1.0f, ids, n, NULL, 1, &split) < 0 ||
        ps2_group_order_clusters(&w->group_view, &split, live_group_form, &goal) < 0)
      return -1;
    return split.cluster_count;
  }

  int ps2_live_world_formation_in_use(const ps2_live_world_t *w) {
    int votes[9] = {0}, best = 0;
    if (w == NULL)
      return live_error("invalid formation query");
    for (int i = 0; i < w->selected_count; ++i) { /* 1B0630 */
      const ps2_object_t *o = ps2_func_332E60(&w->registry, w->selected_ids[i]);
      const ps2_behavior_slot_t *slot = o != NULL ? o->fC8 : NULL;
      if (slot != NULL && slot->state != NULL && slot->state->f30 < 9)
        ++votes[slot->state->f30];
    }
    for (int i = 1; i < 9; ++i)
      if (votes[best] < votes[i])
        best = i;
    return best == 4 || best == 7 || best == 8 ? best : 2;
  }

  /* 19AD30: units near each other go as a group; the others keep the place
   * they had among themselves, when that is less than 8 tiles wide. */
  static int live_group_orders(ps2_live_world_t *w, ps2_object_t *target, float x, float y,
                               const int32_t *ids, int n) {
    live_group_goal_t goal = {x, y, target, -1};
    ps2_group_split_t split;
    float low[2] = {FLT_MAX, FLT_MAX}, high[2] = {-FLT_MAX, -FLT_MAX}, sum[2] = {0.0f, 0.0f};
    int counted = 0, together;
    if (ps2_func_1A0660(&w->group_view, x, y, ids, n, target, 0, &split) < 0 ||
        ps2_group_order_clusters(&w->group_view, &split, live_group_go, &goal) < 0)
      return -1;
    for (int i = 0; i < split.single_count; ++i) {
      ps2_object_t *o = ps2_func_332E60(&w->registry, split.singles[i]);
      const float at[2] = {o != NULL ? o->x : 0.0f, o != NULL ? o->y : 0.0f};
      if (o == NULL)
        continue;
      if (live_leave(w, o) < 0)
        return -1;
      if (o->pool_type < 0x1E || o->master->speed <= 0.0f)
        continue;
      for (int k = 0; k < 2; ++k) {
        low[k] = at[k] < low[k] ? at[k] : low[k];
        high[k] = at[k] > high[k] ? at[k] : high[k];
        sum[k] += at[k];
      }
      ++counted;
    }
    together = split.single_count > 1 && counted > 0 && high[0] - low[0] <= 8.0f &&
               high[1] - low[1] <= 8.0f;
    for (int i = 0; i < split.single_count; ++i) {
      ps2_object_t *o = ps2_func_332E60(&w->registry, split.singles[i]);
      float tx = x, ty = y;
      if (o == NULL)
        continue;
      if (o->pool_type >= 0x1E && o->master->speed > 0.0f) {
        if (live_ignore_singles(o, &split) < 0)
          return -1;
        if (together) {
          tx += o->x - sum[0] / (float)counted;
          ty += o->y - sum[1] / (float)counted;
          tx = tx < 0.0f ? 1.0f : tx >= (float)w->map_copy.width ? (float)w->map_copy.width - 1.0f
                                                                 : tx;
          ty = ty < 0.0f ? 1.0f
                         : ty >= (float)w->map_copy.height ? (float)w->map_copy.height - 1.0f : ty;
        }
      }
      if (live_object_vtA8(o, target, tx, ty, 0.0f) < 0)
        return -1;
    }
    return 1;
  }

  int ps2_live_world_patrol_selected(ps2_live_world_t *w, float x, float y) {
    int done = 0;
    if (w == NULL)
      return live_error("invalid patrol order");
    if (live_has_groups(w) && w->selected_count > 1)
      return live_group_patrol(w, x, y);
    for (int i = 0; i < w->selected_count; ++i) {
      ps2_object_t *o = ps2_func_332E60(&w->registry, w->selected_ids[i]);
      int r;
      if (o == NULL || o->owner == NULL || o->owner->number != w->active_player ||
          !live_can_patrol(o))
        continue;
      if ((r = ps2_live_world_patrol(w, o, x, y)) < 0)
        return -1;
      if (r > 0 && done++ == 0)
        live_unit_sound(w, o, o->master->fE0);
    }
    return done;
  }

  /* Player vt+C4 206F10, command 1 (19B510) for the selected units. */
  int ps2_live_world_stop_selected(ps2_live_world_t *w) {
    int done = 0;
    if (w == NULL)
      return live_error("invalid stop order");
    if (live_has_groups(w)) { /* a whole group stops together */
      int32_t ids[PS2_LIVE_MAX_SELECTION];
      int n = live_selected_units(w, ids);
      ps2_group_t *group;
      if (ps2_func_333B30(&w->group_view, ps2_func_333D10(&w->group_view, ids, n), &group) < 0)
        return -1;
      if (n > 1 && group != NULL && group->count == n)
        return ps2_func_1BBA70(group, &w->group_view) < 0 ? -1 : n;
    }
    for (int i = 0; i < w->selected_count; ++i) {
      ps2_object_t *o = ps2_func_332E60(&w->registry, w->selected_ids[i]);
      if (o == NULL || o->owner == NULL || o->owner->number != w->active_player ||
          o->master == NULL || o->state != 2 || o->fCC == NULL || o->f1C != NULL ||
          (o->master->type != GENIE_UNIT_CREATABLE && live_siege_kind(o) == 0))
        continue;
      if (live_leave(w, o) < 0 || live_forget_patrol(w, o) < 0 || ps2_func_26A420(o) < 0 ||
          ps2_func_1950D0(o, o->owner, &w->owner_change_view) < 0 ||
          (live_has_groups(w) && o->vtable->leave_group(o) < 0))
        return -1;
      ++done;
    }
    return done;
  }

  int ps2_live_world_order_units(ps2_live_world_t *w, ps2_object_t *target, float x, float y,
                                 const int32_t *ids, int count) {
    if (w == NULL || ids == NULL || count < 1 || count > PS2_GROUP_SPLIT)
      return live_error("invalid order for several units");
    live_bind(w);
    return live_group_orders(w, target, x, y, ids, count);
  }

  int ps2_live_world_stop_unit(ps2_live_world_t *w, ps2_object_t *o) {
    if (w == NULL || o == NULL || o->owner == NULL)
      return live_error("invalid stop order");
    if (live_leave(w, o) < 0 || live_forget_patrol(w, o) < 0 || ps2_func_26A420(o) < 0 ||
        ps2_func_1950D0(o, o->owner, &w->owner_change_view) < 0 ||
        (live_has_groups(w) && o->vtable->leave_group(o) < 0))
      return -1;
    return 1;
  }

  /* 24E270: the units that have the stance, guard and follow buttons. */
  static int live_has_stance(const ps2_object_t *o) {
    const ps2_behavior_slot_t *slot = o->fC8;
    return o->master->type == GENIE_UNIT_CREATABLE && o->master->f77 == 4 &&
           o->master->id != 0x1B2 && slot != NULL && slot->state != NULL;
  }

  /* 19D270: siege weapons have no defensive or stand ground stance. */
  static int live_takes_stance(const ps2_object_t *o, int stance) {
    return live_has_stance(o) &&
           ((stance != 1 && stance != 2) ||
            (o->master->unit_class != 0x36 && o->master->unit_class != 0x33));
  }

  int ps2_live_world_stance_selected(ps2_live_world_t *w, int stance) {
    int done = 0;
    if (w == NULL || stance < 0 || stance > 3)
      return live_error("invalid stance order");
    for (int i = 0; i < w->selected_count; ++i) {
      ps2_object_t *o = ps2_func_332E60(&w->registry, w->selected_ids[i]);
      if (o == NULL || o->owner == NULL || o->owner->number != w->active_player ||
          o->state != 2 || o->master == NULL || !live_takes_stance(o, stance))
        continue;
      if (ps2_func_14C7F0(((ps2_behavior_slot_t *)o->fC8)->state, (uint8_t)stance,
                          live_behavior_vt5C) < 0)
        return -1;
      ++done;
    }
    return done;
  }

  /* Commands 0x13 (19D410, order 0x2BD) and 0x14 (19D560, order 0x2C8). */
  static int live_escort(ps2_live_world_t *w, ps2_object_t *target, int follow) {
    int done = 0;
    target = ps2_func_1DBE50(target);
    if (w == NULL)
      return live_error("invalid guard order");
    if (target == NULL || target->master == NULL || target->owner == NULL ||
        target->state > 2 || target->f1C != NULL ||
        target->master->type < GENIE_UNIT_CREATABLE ||
        (!follow && w->diplomacy[w->active_player][target->owner->number] != 0))
      return 0;
    for (int i = 0; i < w->selected_count; ++i) {
      ps2_object_t *o = ps2_func_332E60(&w->registry, w->selected_ids[i]);
      ps2_behavior_state_t *state;
      int16_t id = (int16_t)target->id;
      float distance;
      if (o == NULL || o == target || o->owner == NULL ||
          o->owner->number != w->active_player || o->state != 2 || o->master == NULL ||
          o->fCC == NULL || o->f1C != NULL || !live_can_patrol(o) || !live_has_stance(o))
        continue;
      state = ((ps2_behavior_slot_t *)o->fC8)->state;
      if (live_leave(w, o) < 0 || ps2_func_26A420(o) < 0 || live_forget_patrol(w, o) < 0)
        return -1;
      state->f30 = 2;
      ps2_func_14BCE0(state);
      if (live_behavior_vt5C(state, 1) < 0)
        return -1;
      ps2_func_1471B0(state, follow ? 0x264 : 0x259); /* 14B900, 14B9F0 */
      if (ps2_func_14BD20(state, id, target->x, target->y, target->z) < 0)
        return -1;
      state->f44[0] = follow ? 0x2C8 : 0x2BD;
      state->f44[1] = 100;
      state->f44[5] = follow ? -1 : id;
      state->f5C = follow ? o->master->los / 2.0f : 2.5f;
      if (follow) {
        if (ps2_func_2690D0(o, target, &distance) < 0 ||
            (distance > state->f5C &&
             live_behavior_walk_14A980(w, state, target, state->f5C) < 0))
          return -1;
      }
      if (done++ == 0)
        live_unit_sound(w, o, o->master->fE0);
    }
    return done;
  }

  int ps2_live_world_guard_selected(ps2_live_world_t *w, ps2_object_t *target) {
    return live_escort(w, target, 0);
  }

  int ps2_live_world_follow_selected(ps2_live_world_t *w, ps2_object_t *target) {
    return live_escort(w, target, 1);
  }

  int ps2_live_world_market_price(const ps2_live_world_t *w, int player, int resource,
                                  int buy) {
    const ps2_object_player_t *pl;
    float price, fee;
    if (w == NULL || player < 0 || player >= PS2_SCN_MAX_PLAYERS || resource < 0 ||
        resource > 2 || (pl = &w->players[player])->resources == NULL ||
        pl->resource_count <= 78)
      return live_error("invalid market price");
    price = w->market_price[resource] * 100.0f;
    fee = price * pl->resources[78];
    price = buy ? price + fee + 0.5f : price - fee + 0.5f;
    if (buy && price < 25.0f)
      price = 25.0f;
    return ps2_func_123350(price);
  }

  int ps2_live_world_market_trade(ps2_live_world_t *w, int player, int resource, int buy) {
    /* 2D2750 and 2D2800 write the amount for the fee of the player at the
     * screen in the order, also when it is a computer that trades. */
    int asked = ps2_live_world_market_price(w, player, resource, buy);
    int gold = ps2_live_world_market_price(w, w != NULL ? w->active_player : 0, resource, buy);
    ps2_object_player_t *pl;
    float *price;
    if (asked < 0 || gold < 0)
      return -1;
    pl = &w->players[player];
    price = &w->market_price[resource];
    if (*price <= 0.0f || pl->resources[buy ? 3 : resource] < (buy ? (float)asked : 100.0f))
      return 0;
    if (ps2_tribe_add_resource(pl, 3, buy ? (float)-gold : (float)gold, !buy) < 0 ||
        ps2_tribe_add_resource(pl, (int16_t)resource, buy ? 100.0f : -100.0f, 0) < 0)
      return -1;
    /* 313FB0 and 314190: dearer when bought, cheaper when sold. */
    w->market_trades[resource] += buy ? 1 : -1;
    if (w->market_trades[resource] == 0)
      *price = live_market_base[resource];
    else {
      *price += buy ? 0.03f : -0.03f;
      if (*price < 0.2f)
        *price = 0.2f;
      if (*price > 99.99f)
        *price = 99.99f;
    }
    return 1;
  }

  int ps2_live_world_has_market(const ps2_live_world_t *w, int player) {
    const ps2_object_list_t *list;
    if (w == NULL || player < 0 || player >= PS2_SCN_MAX_PLAYERS)
      return 0;
    list = &w->players[player].objects;
    for (int i = 0; i < list->count; ++i)
      if (list->items[i] != NULL && list->items[i]->master != NULL &&
          list->items[i]->master->id == 0x54 && list->items[i]->state == 2)
        return 1;
    return 0;
  }

  /* 245F70: a line for the player at the screen. */
  static int live_player_notice(ps2_live_world_t *w, int id, int player, int value) {
    char text[256], name[128] = "";
    ps2_live_world_player_name(w, player, name, sizeof name);
    snprintf(text, sizeof text, ps2_ui_string((uint16_t)id), name, value);
    snprintf(w->chat_text, sizeof w->chat_text, "%s", text);
    w->instruction_timer_ms = PS2_LIVE_CHAT_MS;
    w->audio_events |= PS2_LIVE_AUDIO_BANNER;
    return ps2_live_world_record_message(w, text);
  }

  int ps2_live_world_set_stance(ps2_live_world_t *w, int player, int other, int stance) {
    if (w == NULL || player < 0 || player >= (int)w->registry.player_count || other < 0 ||
        other >= (int)w->registry.player_count || (stance != 0 && stance != 1 && stance != 3))
      return live_error("invalid diplomacy order");
    if (w->session->lock_teams || w->diplomacy[player][other] == stance)
      return 0;
    if (ps2_func_205930(&w->players[player], other, (uint32_t)stance) < 0)
      return live_error("an object could not follow the change of diplomacy");
    if (other == w->active_player && player != other && /* 2F9F30 case 8 */
        live_player_notice(w, stance == 0 ? 3026 : stance == 1 ? 3025 : 3027, player, 0) < 0)
      return -1;
    if (ps2_func_3330A0(&w->registry, &w->native_tribe_resources) < 0)
      return live_error("diplomacy or tribute failed in the player records");
    return 1;
  }

  int ps2_live_world_set_allied_victory(ps2_live_world_t *w, int player, int allied) {
    if (w == NULL || player < 1 || player >= (int)w->registry.player_count)
      return live_error("invalid allied victory order");
    if (w->session->lock_teams)
      return 0;
    w->session->world->player[player].fC58 = allied != 0; /* 205900 */
    return 1;
  }

  int ps2_live_world_tribute(ps2_live_world_t *w, int from, int to, int resource,
                             float amount, float rate) {
    static const uint16_t text[4] = {3016, 3015, 3017, 3009};
    ps2_object_player_t *a, *b;
    float fee, have;
    if (w == NULL || from < 1 || from >= (int)w->registry.player_count || to < 1 ||
        to >= (int)w->registry.player_count || resource < 0 || resource > 3 ||
        (a = &w->players[from])->resources == NULL ||
        (b = &w->players[to])->resources == NULL)
      return live_error("invalid tribute order");
    if (!(amount > 0.0f)) /* 2DF920 sends none */
      return 0;
    fee = amount * rate;
    have = a->resources[resource];
    if (have < amount + fee) {
      fee = rate * have;
      amount = have - fee;
    }
    if (ps2_tribe_add_resource(b, (int16_t)resource, amount, 0) < 0 ||
        ps2_tribe_add_resource(a, (int16_t)resource, -(amount + fee), 0) < 0 ||
        ps2_tribe_add_resource(a, 0x35, amount, 0) < 0 ||
        ps2_tribe_add_resource(a, 0xAF, amount + fee, 0) < 0 ||
        ps2_tribe_add_resource(a, (int16_t)(0x65 + to), amount, 0) < 0 ||
        ps2_tribe_add_resource(b, 0xAB, amount, 0) < 0 ||
        ps2_tribe_add_resource(b, (int16_t)(0x9B + from), amount, 0) < 0)
      return live_error("diplomacy or tribute failed in the player records");
    ps2_ai_script_tribute(w->ai_players[to], from, resource, ps2_func_123350(amount));
    if (to == w->active_player) { /* 2F9F30 case 7 */
      if (live_play_sound_25D060(0x410E) < 0 ||
          live_player_notice(w, text[resource], from, ps2_func_123350(amount)) < 0)
        return -1;
    }
    return 1;
  }

  int ps2_live_world_chat(ps2_live_world_t *w, int from, const char *text) {
    char name[128] = "";
    if (w == NULL || text == NULL || from < 1 || from >= (int)w->registry.player_count)
      return live_error("invalid chat order");
    if (live_play_sound_25D060(0x402D) < 0)
      return -1;
    ps2_live_world_player_name(w, from, name, sizeof name);
    snprintf(w->chat_text, sizeof w->chat_text, "%s: %s", name, text);
    w->instruction_timer_ms = PS2_LIVE_CHAT_MS;
    w->audio_events |= PS2_LIVE_AUDIO_BANNER;
    return ps2_live_world_record_message(w, w->chat_text) < 0 ? -1 : 1;
  }

  int ps2_live_world_destroy_object(ps2_live_world_t *w, ps2_object_t *o) {
    if (w == NULL || o == NULL || o->master == NULL)
      return live_error("invalid object to destroy");
    return live_destroy_358(o) < 0 ? -1 : 1;
  }

  int ps2_live_world_same_land(const ps2_live_world_t *w, const ps2_object_t *a,
                               const ps2_object_t *b) {
    return (uint8_t)ps2_func_269FF0((ps2_object_t *)(uintptr_t)a, &w->region_view) ==
           (uint8_t)ps2_func_269FF0((ps2_object_t *)(uintptr_t)b, &w->region_view);
  }

  /* 2E5030: 400 gold show every rival king. */
  int ps2_live_world_spy(ps2_live_world_t *w, int player) {
    const int n = live_status_player_count(w);
    if (player < 1 || player >= n)
      return live_error("invalid spy order");
    if (!w->session->regicide || w->players[player].resources[3] < 400.0f)
      return 0;
    w->players[player].resources[3] -= 400.0f;
    for (int q = 1; q < n; ++q) {
      const ps2_object_list_t *theirs = &w->players[q].objects;
      const ps2_object_t *king = NULL;
      if (q == player || w->diplomacy[player][q] == 0)
        continue;
      for (int16_t i = 0; i < theirs->count && king == NULL; ++i)
        if (theirs->items[i] != NULL && theirs->items[i]->master != NULL &&
            theirs->items[i]->state <= 2 && theirs->items[i]->master->id == 0x1B2)
          king = theirs->items[i];
      if (king == NULL)
        continue;
      if (king->f1C != NULL)
        king = king->f1C;
      for (int ally = 1; ally < n; ++ally) {
        ps2_object_t *seen;
        if (ally != player && w->diplomacy[player][ally] != 0)
          continue;
        if (live_create_object_A4(&w->players[ally], 0x2B9, king->x, king->y, king->z, &seen) < 0)
          return -1;
        if (ally == w->active_player) {
          if (live_play_sound_25D060(0x4069) < 0)
            return -1;
          ps2_live_world_record_event(w, king);
        }
      }
    }
    return 1;
  }

  /* The price goes where the text has %d, up to the first full stop or line. */
  static void live_market_label(char *out, size_t size, const char *text, int gold) {
    const char *value = strstr(text, "%d");
    if (value == NULL)
      snprintf(out, size, "%s", text);
    else
      snprintf(out, size, "%.*s%d%s", (int)(value - text), text, gold, value + 2);
    out[strcspn(out, ".\n")] = '\0';
  }

  /* 24C170: the first selected object that can be destroyed by its owner. */
  static ps2_object_t *live_kill_candidate(const ps2_live_world_t *w) {
    for (int i = 0; i < w->selected_count; ++i) {
      ps2_object_t *o = ps2_func_332E60(&w->registry, w->selected_ids[i]);
      if (o != NULL && o->master != NULL && o->owner != NULL &&
          o->owner->number == w->active_player && o->state <= 2 && o->f1C == NULL &&
          o->master->type >= GENIE_UNIT_CREATABLE && o->master->unit_class != 0x3A &&
          o->master->unit_class != 0x2A && o->master->unit_class != 1)
        return o;
    }
    return NULL;
  }

  int ps2_live_world_kill_selected(ps2_live_world_t *w) {
    ps2_object_t *o = w != NULL ? live_kill_candidate(w) : NULL;
    if (w == NULL)
      return live_error("invalid kill order");
    if (o == NULL)
      return 0;
    return live_destroy_358(o) < 0 ? -1 : 1; /* 2CE730 */
  }

  int ps2_live_world_restore_patrol(ps2_live_world_t *w, ps2_object_t *o,
                                    const ps2_live_patrol_t *route) {
    ps2_behavior_state_t *state;
    if (w == NULL || o == NULL || live_state_of(o, &state) < 0)
      return -1;
    if (state == NULL)
      return live_error("a saved patrol has no behaviour");
    return live_keep_patrol(w, state, route) <= 0 ? -1 : 1;
  }

  /* 2CE7A0: siege weapons and cannon galleons fire at a place. */
  static int live_can_attack_ground(const ps2_object_t *o) {
    int id = o->master->id;
    return id == 0x118 || id == 0x226 || id == 0x24C || id == 0x1A4 || id == 0x24 ||
           id == 0xEC || o->master->unit_class == 0x36;
  }

  int ps2_live_world_attack_ground(ps2_live_world_t *w, float x, float y) {
    int done = 0;
    if (w == NULL)
      return live_error("invalid attack ground order");
    for (int i = 0; i < w->selected_count; ++i) {
      ps2_object_t *o = ps2_func_332E60(&w->registry, w->selected_ids[i]);
      const ps2_object_master_t *m;
      ps2_action_state_t *action;
      if (o == NULL || o->owner == NULL || o->owner->number != w->active_player ||
          o->state != 2 || (m = o->master) == NULL || o->fCC == NULL || o->f1C != NULL ||
          !live_can_attack_ground(o))
        continue;
      if (live_leave(w, o) < 0 || ps2_func_26A420(o) < 0 || live_forget_patrol(w, o) < 0)
        return -1;
      if ((action = ps2_func_366B70(&w->action_pool)) == NULL)
        continue;
      /* 196E50 */
      if (ps2_func_348000(action, o, x, y, 0.0f, NULL, NULL, NULL, m->fF8, m->f118,
                          m->f104, m->f108, &w->action_queue_view) < 0 ||
          ps2_func_138D10(o->fCC, &w->action_queue_view) < 0 ||
          o->vtable->queue_action(o, action, &w->action_queue_view) < 0)
        return -1;
      if (done++ == 0)
        live_unit_sound(w, o, m->fDC);
    }
    return done;
  }

  int ps2_live_world_pack_selected(ps2_live_world_t *w, int pack) {
    int done = 0;
    if (w == NULL)
      return live_error("invalid pack order");
    for (int i = 0; i < w->selected_count; ++i) {
      ps2_object_t *o = ps2_func_332E60(&w->registry, w->selected_ids[i]);
      int r;
      if (o == NULL || o->owner == NULL || o->owner->number != w->active_player ||
          o->state != 2 || o->master == NULL || o->fCC == NULL || o->f1C != NULL ||
          o->master->unit_class != (pack ? 0x36 : 0x33) || live_siege_kind(o) != 0)
        continue;
      if (live_leave(w, o) < 0 || live_forget_patrol(w, o) < 0 ||
          (r = pack ? live_pack(w, o) : live_unpack(w, o, NULL)) < 0)
        return -1;
      done += r;
    }
    return done;
  }

  int ps2_live_world_gate_locked(const ps2_object_t *gate) {
    return gate != NULL && ps2_func_26AD20(gate, 0x2000) != 0;
  }

  int ps2_live_world_lock_gate(ps2_live_world_t *w, ps2_object_t *gate,
                               int locked) {
    gate = ps2_func_1DBE50(gate);
    if (w == NULL || gate == NULL || gate->master == NULL)
      return live_error("invalid gate");
    if (gate->master->type != GENIE_UNIT_BUILDING)
      return 0;
    if (ps2_func_26AD30(gate, 0x2000, locked) < 0)
      return -1;
    if (locked)
      gate->fC0 = w->registry.timestamp;
    return 1;
  }

  int ps2_live_world_toggle_gate(ps2_live_world_t *w, ps2_object_t *gate) {
    int locked = !ps2_live_world_gate_locked(ps2_func_1DBE50(gate));
    int r = ps2_live_world_lock_gate(w, gate, locked);
    return r > 0 ? 1 + locked : r;
  }

  int ps2_live_world_stop_object(ps2_live_world_t *w, ps2_object_t *o) {
    ps2_behavior_slot_t *slot = NULL;
    if (w == NULL || o == NULL || o->vtable == NULL ||
        o->vtable->get_behavior == NULL)
      return live_error("invalid stop order");
    if (o->vtable->get_behavior(o, &slot) < 0)
      return -1;
    if (slot == NULL || slot->state == NULL)
      return 0;
    if (live_leave(w, o) < 0 || ps2_func_151450(slot->state, &w->path_pools) < 0 ||
        live_behavior_vt5C(slot->state, 1) < 0 ||
        ps2_func_14C7F0(slot->state, 3, live_behavior_vt5C) < 0)
      return -1;
    return 1;
  }

  int ps2_live_world_on_screen(const ps2_live_world_t *w, const ps2_object_t *o) {
    float dx, dy, sx, sy;
    if (w == NULL || o == NULL)
      return 0;
    if (w->object_audio_view.viewport_height <= 0)
      return 1;
    dx = o->x - w->object_audio_view.camera_x;
    dy = o->y - w->object_audio_view.camera_y;
    sx = (dx + dy) * (float)PS2_SCN_SCALE_X;
    sy = (dy - dx) * (float)PS2_SCN_SCALE_Y;
    return fabsf(sx) <= 320.0f &&
           fabsf(sy) <= 0.5f * (float)w->object_audio_view.viewport_height;
  }

  /* 2D03F0. Of something that moves only the place counts (30A7F0). */
  static void live_set_gather(ps2_object_t *building, const ps2_object_t *target,
                              float x, float y) {
    const int follows = target != NULL && target->master != NULL &&
                        target->master->speed <= 0.0f;
    building->f15C = target != NULL ? target->x : x;
    building->f160 = target != NULL ? target->y : y;
    building->f168 = follows ? target->id : -1;
    building->f16A = follows ? target->master->id : -1;
    building->f15B = 1;
  }

  /* 2DEB80 finds something to train, or units can wait inside. */
  static int live_can_gather(const ps2_object_t *o) {
    if (o->state != 2 || o->master->type != GENIE_UNIT_BUILDING ||
        o->owner->master == NULL)
      return 0;
    if (o->master->f01 != 0 && o->master->f1A8 != 0)
      return 1;
    for (size_t i = 0; i < o->owner->master_count; ++i) {
      const ps2_object_master_t *m = o->owner->master[i];
      if (m != NULL && m->type >= GENIE_UNIT_CREATABLE &&
          m->train_location == o->master->id && m->f42 != 0 && m->f43 == 0)
        return 1;
    }
    return 0;
  }

  static ps2_object_t *live_selected_own(ps2_live_world_t *w, int i) {
    ps2_object_t *o = ps2_func_332E60(&w->registry, w->selected_ids[i]);
    return o != NULL && o->master != NULL && o->owner != NULL && o->state == 2 &&
           o->owner->number == w->active_player ? o : NULL;
  }

  int ps2_live_world_gather_selected(ps2_live_world_t *w, ps2_object_t *target,
                                     float x, float y) {
    int done = 0;
    if (w == NULL || !isfinite(x) || !isfinite(y))
      return live_error("invalid gather point");
    target = ps2_func_1DBE50(target);
    for (int i = 0; i < w->selected_count; ++i) {
      ps2_object_t *o = live_selected_own(w, i);
      if (o == NULL || !live_can_gather(o))
        continue;
      live_set_gather(o, target, x, y);
      ++done;
    }
    return done;
  }

  int ps2_live_world_gather_off(ps2_live_world_t *w) {
    int done = 0;
    if (w == NULL)
      return live_error("invalid gather point");
    for (int i = 0; i < w->selected_count; ++i) {
      ps2_object_t *o = live_selected_own(w, i);
      if (o == NULL || !live_can_gather(o))
        continue;
      o->f15C = o->f160 = -1.0f;
      o->f168 = o->f16A = -1;
      o->f15B = 0;
      ++done;
    }
    return done;
  }

  /* 189160: in a game of one player only the slot of that player is marked. */
  int ps2_live_world_send_signal(ps2_live_world_t *w, float x, float y) {
    uint8_t recipients[PS2_SCN_MAX_PLAYERS] = {0};
    if (w == NULL || w->active_player < 1 || w->active_player >= PS2_SCN_MAX_PLAYERS)
      return live_error("invalid signal");
    if (!(x >= 0.0f && y >= 0.0f && x < w->map_copy.width && y < w->map_copy.height))
      return 0;
    recipients[w->active_player] = 1;
    return ps2_live_world_receive_signal(w, (uint8_t)w->active_player, recipients, x, y, -1, 0);
  }

  /* 30A7F0 modes 0x65 and 0x66: tasks 0x68 and 0x69 of the selected monks. */
  static int live_monk_order(ps2_live_world_t *w, ps2_object_t *target, int32_t task) {
    int done = 0;
    if (w == NULL)
      return live_error("invalid monk order");
    target = ps2_func_1DBE50(target);
    if (target == NULL || target->master == NULL || target->state > 2)
      return 0;
    for (int i = 0; i < w->selected_count; ++i) {
      ps2_object_t *o = live_selected_own(w, i);
      int has;
      if (o == NULL || o == target || o->fCC == NULL || o->master->f77 != 6)
        continue;
      if ((has = live_has_task(w, o, target, task, target->x, target->y)) < 0)
        return -1;
      if (has == 0)
        continue;
      if (live_leave(w, o) < 0 || ps2_func_26A420(o) < 0 ||
          live_object_vt300(o, target, 0, task, target->x, target->y, target->z) < 0)
        return -1;
      if (done++ == 0)
        live_unit_sound(w, o, o->master->fE0);
    }
    return done;
  }

  int ps2_live_world_heal_selected(ps2_live_world_t *w, ps2_object_t *target) {
    return live_monk_order(w, target, 0x69);
  }

  int ps2_live_world_convert_selected(ps2_live_world_t *w, ps2_object_t *target) {
    return live_monk_order(w, target, 0x68);
  }

  /* 2D08B0: the relic each kind of monk with a relic carries. */
  static int live_carried_relic(int monk) {
    static const int16_t pairs[][2] = {
        {0x11E, 0x11D}, {0x12C, 0x11F}, {0x12D, 0x120}, {0x12E, 0x121}, {0x12F, 0x122},
        {0x130, 0x124}, {0x131, 0x126}, {0x132, 0x127}, {0x133, 0x128}, {0x134, 0x129},
        {0x135, 0x12A}};
    for (size_t i = 0; i < sizeof pairs / sizeof pairs[0]; ++i)
      if (pairs[i][0] == monk)
        return pairs[i][1];
    return -1;
  }

  int ps2_live_world_drop_relic(ps2_live_world_t *w) {
    int done = 0;
    if (w == NULL)
      return live_error("invalid relic order");
    for (int i = 0; i < w->selected_count; ++i) {
      ps2_object_t *o = live_selected_own(w, i), *made;
      const ps2_object_player_t *gaia = &w->players[0];
      const ps2_object_master_t *relic;
      ps2_terrain_update_view_t terrain = {0};
      ps2_terrain_placement_t placement;
      float x, y, at[4][2];
      int id, k;
      if (o == NULL || o->f1C != NULL || o->master->unit_class != 0x2B)
        continue;
      if (gaia->master_count <= 0x12A || o->owner->master_count <= 125 ||
          (relic = gaia->master[0x11D]) == NULL || o->owner->master[125] == NULL)
        return live_error("missing the masters of a relic");
      if (live_unit_placement(w, 0, relic, &placement) < 0)
        return -1;
      terrain.terrain = &w->terrain_map_view;
      terrain.objects = w->map_objects;
      terrain.game_mode = w->game_mode;
      x = relic->size_x + o->master->size_x;
      y = relic->size_y + o->master->size_y;
      at[0][0] = o->x - x - 0.01f; at[0][1] = o->y;
      at[1][0] = o->x; at[1][1] = o->y + y;
      at[2][0] = o->x + x; at[2][1] = o->y;
      at[3][0] = o->x; at[3][1] = o->y - y - 0.01f;
      for (k = 0; k < 4; ++k) {
        int blocked = placement.check(&terrain, &placement, &w->players[0], at[k][0],
                                      at[k][1], NULL, 1, 0, 0, 0, 0, 1, NULL, 0, NULL);
        if (blocked < 0)
          return -1;
        if (blocked == 0)
          break;
      }
      x = k < 4 ? at[k][0] : o->x;
      y = k < 4 ? at[k][1] : o->y;
      if ((id = live_carried_relic(o->master->id)) >= 0 &&
          (live_create_object_A4(&w->players[0], id, x, y, o->z, &made) < 0 || made == NULL))
        return live_error("could not leave the relic");
      if (o->vtable->change_master(o, o->owner->master[125], &w->action_queue_view) < 0)
        return -1;
      ++done;
    }
    return done;
  }

  int ps2_live_world_order(ps2_live_world_t * w, ps2_object_t * target,
                           float wx, float wy) {
    int i, ordered = 0, grouped = 0;
    int32_t ids[PS2_LIVE_MAX_SELECTION];
    target = ps2_func_1DBE50(target);
    if (w == NULL)
      return -1;
    live_bind(w);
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
      if (!ps2_live_world_is_mobile(u)) {
        int accepts_rally = u->master->f01 != 0 && u->master->f1A8 != 0;
        size_t j;
        if (u->state != 2 || u->owner->master == NULL)
          continue;
        if (target == u) {
          if (u->master->f01 == 0 || u->master->f1A8 == 0)
            continue;
          accepts_rally = 1; /* new units stay inside */
        }
        for (j = 0; !accepts_rally && j < u->owner->master_count; ++j) {
          const ps2_object_master_t *m = u->owner->master[j];
          if (m != NULL && m->type >= GENIE_UNIT_CREATABLE &&
              m->train_location == u->master->id)
            accepts_rally = 1;
        }
        if (!accepts_rally)
          continue;
        live_set_gather(u, target, wx, wy);
        ++ordered;
        continue;
      }
      if (u->fCC == NULL)
        continue;
      if (live_has_groups(w)) {
        if (u != target)
          ids[grouped++] = u->id;
        continue;
      }
      if (target == NULL && w->selected_count > 1) { /* before there were groups */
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
      if (live_object_vt300(u, target, 0, -1, tx, ty, u->z) < 0)
        continue;
      if (ordered == 0) {
        const ps2_action_state_t *action = ps2_func_139860(u->fCC);
        if (action != NULL)
          live_unit_sound(w, u, action->kind == 9 ? u->master->fDC :
                                                     u->master->fE0);
      }
      ++ordered;
    }
    if (grouped > 0) {
      ps2_object_t *u = ps2_func_332E60(&w->registry, ids[0]);
      const float x = target != NULL ? target->x : wx, y = target != NULL ? target->y : wy;
      int32_t kind;
      float range;
      if (live_group_command(w, u, target, x, y, &kind, &range) < 0 ||
          live_group_orders(w, target, x, y, ids, grouped) < 0)
        return -1;
      live_unit_sound(w, u, kind == 7 || kind == 9 ? u->master->fDC : u->master->fE0);
      ordered += grouped;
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

  /* 1EC350 at (0,0): the object of this master nearest the map origin. */
  static const ps2_object_t *live_first_of(const ps2_object_list_t *list, int id) {
    const ps2_object_t *best = NULL;
    float best_d = 0.0f;
    int16_t i;
    for (i = 0; i < list->count; ++i) {
      const ps2_object_t *o = list->items[i];
      float d;
      if (o == NULL || o->master == NULL || o->master->id != id)
        continue;
      d = o->x * o->x + o->y * o->y;
      if (best == NULL || d < best_d) {
        best = o;
        best_d = d;
      }
    }
    return best;
  }

  /* 2E08C0: a new game opens on the town centre (109, then 444), else on the
   * player's first object; the starting point stored in the scenario (+61F0)
   * wins. The view saved with the player (+C6C) is the editor's last one. */
  int ps2_live_world_start_view(const ps2_live_world_t *w,
                                const ps2_scenario_t *scenario, float *x, float *y) {
    const ps2_object_list_t *list = &w->players[w->active_player].objects;
    const ps2_object_t *o = NULL;
    float vx, vy;
    if (list->count > 0) {
      o = live_first_of(list, 109);
      if (o == NULL)
        o = live_first_of(list, 444);
      if (o == NULL)
        o = list->items[0];
    }
    if (scenario != NULL && scenario->f61F0 != -1) {
      vx = (float)scenario->f61F0;
      vy = (float)scenario->f61F4;
    } else if (o != NULL) {
      vx = o->x;
      vy = o->y;
    } else {
      return 0;
    }
    /* 204920 */
    *x = fminf(fmaxf(vx, 0.0f), (float)w->map_copy.width - 1.0f);
    *y = fminf(fmaxf(vy, 0.0f), (float)w->map_copy.height - 1.0f);
    return 1;
  }

  /* 13ACA0 (unit vt+160): idle when its group has no order or, without one,
   * when the fCC list has no current action or its state is below 4 or 13/14.
   * The type 0x6B branch is not ported and counts as busy. */
  int ps2_live_world_unit_idle(const ps2_object_t *o) {
    const ps2_action_state_t *a;
    if (o == NULL)
      return 0;
    if (o->f64 != -1) {
      const ps2_live_world_t *w = world_from_object(o);
      ps2_group_t *group;
      if (w == NULL || ps2_func_333B30(&w->group_view, o->f64, &group) < 0)
        return 0;
      if (group != NULL)
        return group->command == -1;
    }
    if (o->fCC == NULL || o->fCC->head == NULL || o->fCC->head->action == NULL)
      return 1;
    a = o->fCC->head->action;
    if (a->f0C < 4u || a->f0C == 13u || a->f0C == 14u)
      return 1;
    return 0;
  }

  /* 309330: its group attacks (command 9) or it answers an attacker (700). */
  int ps2_live_world_unit_fighting(const ps2_object_t *o) {
    ps2_behavior_slot_t *slot = NULL;
    const ps2_live_world_t *w = world_from_object(o);
    ps2_group_t *group;
    if (w == NULL || ps2_func_1392B0_behavior(o, &slot) < 0)
      return 0;
    if (slot != NULL && slot->state != NULL)
      return slot->state->f44[0] == 700;
    return o->f64 != -1 && ps2_func_333B30(&w->group_view, o->f64, &group) >= 0 &&
           group != NULL && group->command == 9;
  }

  /* 268610(-1, -1, 2, ..., 4): the soldiers in a building. */
  int ps2_live_world_troops_inside(const ps2_object_t *o) {
    int count = 0;
    for (const ps2_object_t *in = o->f20; in != NULL; in = in->f20)
      count += in->state == 2 && in->master != NULL && in->master->f74 == 4;
    return count;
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
      if (!ps2_live_world_unit_idle(o))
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
    cmd->icon = m->f44 + (kind == PS2_LIVE_CMD_BUILD ? m->f170 : 0);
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

  static int16_t live_command_half(const uint8_t *bytes) {
    uint16_t word = (uint16_t)((uint16_t)bytes[0] | (uint16_t)bytes[1] << 8);
    int16_t result;
    memcpy(&result, &word, sizeof result);
    return result;
  }

  int ps2_live_world_technology_command(const ps2_live_world_t *w, int player,
                                       int16_t tech_id, ps2_live_cmd_t *out) {
    const uint8_t *record;
    int16_t resource[3], cost[3];
    const char *name;
    int i;
    if (w == NULL || out == NULL || player < 0 ||
        (size_t)player >= w->registry.player_count ||
        player >= PS2_SCN_MAX_PLAYERS || tech_id < 0 ||
        tech_id >= w->native_tech_count || w->native_tech_defs == NULL ||
        w->native_tech_states[player] == NULL)
      return live_error("invalid native technology command");
    record = w->native_tech_defs[tech_id].bytes;
    if (ps2_func_2D3880(&w->native_tech_views[player], tech_id,
                        &resource[0], &cost[0], &resource[1], &cost[1],
                        &resource[2], &cost[2]) < 0)
      return -1;
    memset(out, 0, sizeof *out);
    out->kind = PS2_LIVE_CMD_TECH;
    out->master_id = tech_id;
    out->icon = live_command_half(record + 0x26);
    for (i = 0; i < 3; ++i) {
      switch (resource[i]) {
      case 0: out->food = cost[i]; break;
      case 1: out->wood = cost[i]; break;
      case 2: out->stone = cost[i]; break;
      case 3: out->gold = cost[i]; break;
      default: break;
      }
    }
    name = ps2_ui_string((uint16_t)live_command_half(record + 0x38));
    if (name[0] != '\0')
      snprintf(out->label, sizeof out->label, "%s", name);
    else
      snprintf(out->label, sizeof out->label, "T%d", tech_id);
    return 1;
  }

  static int live_buildable_master(const ps2_live_world_t *w,
                                    const ps2_object_player_t *pl,
                                    const ps2_object_master_t *m) {
    int i;
    if (m == NULL || m->type != GENIE_UNIT_BUILDING ||
        m->train_location != 118 || m->f43 != 0 || m->f144 >= 230 ||
        (m->f77 != 2 && m->f77 != 10))
      return 0;
    if (m->f42 != 0)
      return 1;
    /* 2DEB80: a lost town centre can be rebuilt through master 621. */
    if (m->id != 621 || pl->resource_count <= 48 || pl->resources[48] != 0)
      return 0;
    for (i = 0; i < w->registry.capacity; ++i) {
      const ps2_object_t *o = w->registry.objects[i];
      if (o != NULL && o->owner == pl && o->master != NULL && o->state < 3 &&
          (o->master->id == 109 || o->master->id == 621))
        return 0;
    }
    return 1;
  }

  /* 24D4F0: one of the units is doing something. */
  enum { LIVE_ORDERS = 24 };

  void ps2_live_button_label(char *out, size_t size, unsigned string) {
    size_t n;
    snprintf(out, size, "%s", ps2_ui_string(string));
    n = strcspn(out, "\n");
    while (n > 0 && out[n - 1] == ' ')
      --n;
    out[n] = '\0';
  }

  /* Order buttons of the selection (24E270 / 250A20), string ids and frames of
   * command sheet 0xC621. */
  static int live_order_commands(const ps2_live_world_t *w,
                                 ps2_live_cmd_t out[LIVE_ORDERS]) {
    const ps2_object_t *first = NULL;
    int i, n = 0, garrison = 0, ship = 0, cargo = 0, gate = 0, bell = 0;
    int patrol = 0, ground = 0, stop = 0, units = 0, stances = 0, siege = 0, stance = -2;
    int escort = 0, villagers = 0, land = 0, apart = 0, folded = 0, ready = 0;
    int monks = 0, relics = 0, gather = 0;
    for (i = 0; i < w->selected_count; ++i) {
      const ps2_object_t *o = ps2_func_332E60(&w->registry, w->selected_ids[i]);
      if (o == NULL || o->master == NULL || o->owner == NULL || o->state != 2 ||
          o->owner->number != w->active_player)
        continue;
      if (first == NULL)
        first = o;
      if (ps2_live_world_is_mobile(o)) {
        garrison |= live_can_garrison(o);
        ship |= o->master->f77 == 7 && ps2_func_268530(o) > 0;
        patrol |= live_can_patrol(o);
        ground |= live_can_attack_ground(o);
        folded |= o->master->unit_class == 0x33;
        ready |= o->master->unit_class == 0x36;
        ++units;
        monks += o->master->f77 == 6;
        relics += o->master->f77 == 8 && o->master->unit_class == 0x2B;
        villagers |= o->master->unit_class == 4;
        land |= o->master->f77 == 4 || o->master->f77 == 6;
        apart |= o->master->f77 == 7 || o->master->f77 == 9 || o->master->unit_class == 0x16 ||
                 o->master->id == 0x11;
        stop |= !ps2_live_world_unit_idle(o);
        if (live_has_stance(o)) {
          int now = ((const ps2_behavior_slot_t *)o->fC8)->state->f2E;
          stance = stance == -2 || stance == now ? now : -1;
          ++stances;
          siege += !live_takes_stance(o, 1);
          escort |= live_can_patrol(o);
        }
      } else if (o == first) {
        cargo = ps2_func_268530(o) > 0;
        gate = o->master->unit_class == 0x27;
        bell = o->master->id == 0x6D;
        gather = (o->f12C == NULL || o->f12C->head == NULL) && live_can_gather(o);
      }
    }
    memset(out, 0, LIVE_ORDERS * sizeof *out);
#define ORDER(k, frame, string) do { \
      out[n].kind = (k); out[n].icon = (frame); \
      ps2_live_button_label(out[n].label, sizeof out[n].label, (string)); \
      ++n; } while (0)
    if (monks > 0 && monks == units) { /* 24E270 */
      if (first->owner->resource_count > 67 && first->owner->resources[67] > 0.0f)
        ORDER(PS2_LIVE_CMD_CONVERT, 0xE, 4925);
      ORDER(PS2_LIVE_CMD_HEAL, 0xF, 4924);
    }
    if (relics > 0 && relics == units)
      ORDER(PS2_LIVE_CMD_DROP_RELIC, 0x10, 41106);
    if (gather) /* 250A20 */
      ORDER(PS2_LIVE_CMD_GATHER, 0x2D, 4944);
    if (garrison)
      ORDER(PS2_LIVE_CMD_GARRISON, 0x45, 10109);
    if (ship)
      ORDER(PS2_LIVE_CMD_UNLOAD_SHIP, 0x11, 10567);
    if (cargo)
      ORDER(PS2_LIVE_CMD_UNLOAD, 2, 19278);
    if (gate) {
      int locked = ps2_live_world_gate_locked(first);
      ORDER(PS2_LIVE_CMD_GATE, locked ? 0x30 : 0x2F, locked ? 10556 : 10557);
    }
    if (ground) /* 24E270: one or the other */
      ORDER(PS2_LIVE_CMD_ATTACK_GROUND, 0x3C, 19220);
    else if (patrol)
      ORDER(PS2_LIVE_CMD_PATROL, 6, 19312);
    if (ready) /* 24E270 */
      ORDER(PS2_LIVE_CMD_PACK, 0xC, 0xA05F);
    if (folded)
      ORDER(PS2_LIVE_CMD_UNPACK, 0xD, 0xA060);
    if (stances > 0 && stances == units) { /* the one in use has another frame */
      ORDER(PS2_LIVE_CMD_STANCE, stance == 0 ? 0x35 : 9, 4133);
      if (siege != stances) {
        ORDER(PS2_LIVE_CMD_STANCE, stance == 1 ? 0x34 : 0xA, 4134);
        out[n - 1].master_id = 1;
        ORDER(PS2_LIVE_CMD_STANCE, stance == 2 ? 0x33 : 0xB, 4122);
        out[n - 1].master_id = 2;
      }
      ORDER(PS2_LIVE_CMD_STANCE, stance == 3 ? 0x36 : 0x32, 4135);
      out[n - 1].master_id = 3;
    }
    if (units > 1 && land && !apart && live_has_groups(w)) { /* 24E270 */
      static const struct { int16_t type, icon, lit, text; } forms[] = { /* 24FC30 */
          {2, 0x28, 0x41, 19304}, {4, 0x2B, 0x42, 19303},
          {7, 0x3F, 0x44, 19305}, {8, 0x3E, 0x43, 19306}};
      const int used = ps2_live_world_formation_in_use(w);
      for (i = 0; i < 4; ++i) {
        ORDER(PS2_LIVE_CMD_FORMATION, forms[i].type == used ? forms[i].lit : forms[i].icon,
              (uint16_t)forms[i].text);
        out[n - 1].master_id = forms[i].type;
      }
    }
    if (escort && !ground) {
      ORDER(PS2_LIVE_CMD_GUARD, 7, 4136);
      ORDER(PS2_LIVE_CMD_FOLLOW, 8, 4137);
    }
    if (bell)
      ORDER(PS2_LIVE_CMD_BELL, ps2_live_world_bell_rung(first) ? 0x3D : 0x31, 19319);
    if (first != NULL && first->master->id == 0x54) { /* 250A20 and 24AB80 */
      static const struct { int16_t resource, icon; } goods[] = {{1, 0x12}, {0, 0x13}, {2, 0x15}};
      for (i = 0; i < 6; ++i) {
        const int buy = i > 2, resource = goods[i % 3].resource;
        const int gold = ps2_live_world_market_price(w, w->active_player, resource, buy);
        if (gold < 0)
          break;
        out[n].kind = PS2_LIVE_CMD_MARKET;
        out[n].master_id = (int16_t)(resource + 4 * buy);
        out[n].icon = goods[i % 3].icon;
        out[n].gold = (int16_t)(gold > 32767 ? 32767 : gold);
        live_market_label(out[n].label, sizeof out[n].label,
                          ps2_ui_string((uint16_t)((buy ? 0xA074 : 0xA070) + i % 3)), gold);
        ++n;
      }
    }
    if (!villagers && live_kill_candidate(w) != NULL)
      ORDER(PS2_LIVE_CMD_KILL, 0x3B, 4130);
    if (stop)
      ORDER(PS2_LIVE_CMD_STOP, 3, 4105);
#undef ORDER
    return n;
  }

  static int live_append_orders(const ps2_live_world_t *w, int offset,
                                ps2_live_cmd_t *out, int capacity, int count,
                                int copied, int *total) {
    ps2_live_cmd_t orders[LIVE_ORDERS];
    int i, n = live_order_commands(w, orders);
    for (i = 0; i < n; ++i, ++count)
      if (count >= offset && copied < capacity)
        out[copied++] = orders[i];
    if (total != NULL)
      *total = count;
    return copied;
  }

  int ps2_live_world_list_commands_page(const ps2_live_world_t *w, int offset,
                                        ps2_live_cmd_t *out, int capacity,
                                        int *total) {
    const ps2_object_t *sel;
    const ps2_object_player_t *pl;
    int count = 0, copied = 0, building, id;
    if (total != NULL)
      *total = 0;
    if (w == NULL || offset < 0 || capacity < 0 ||
        (capacity > 0 && out == NULL) || w->active_player < 0 ||
        w->active_player >= PS2_SCN_MAX_PLAYERS ||
        (size_t)w->active_player >= w->registry.player_count)
      return live_error("invalid native command page");
    if (w->selected_count <= 0)
      return 0;
    sel = ps2_func_332E60(&w->registry, w->selected_ids[0]);
    if (sel == NULL || sel->owner == NULL ||
        sel->owner->number != w->active_player || sel->master == NULL ||
        sel->state > 2)
      return 0;
    if (sel->state != 2) /* a foundation can only be given up */
      return live_append_orders(w, offset, out, capacity, 0, 0, total);
    pl = &w->players[w->active_player];
    if (pl->master_count > PS2_OBJECT_MASTER_LIMIT ||
        (pl->master_count > 0 && pl->master == NULL))
      return live_error("invalid native command master table");
    building = !ps2_live_world_is_mobile(sel);
    if (!building && sel->master->unit_class != 4 &&
        sel->master->id != 83 && sel->master->id != 293)
      return live_append_orders(w, offset, out, capacity, 0, 0, total);
    if (building && sel->f12C != NULL && sel->f12C->head != NULL)
      return live_append_orders(w, offset, out, capacity, 0, 0, total);
    if (building && w->native_tech_count > 0 &&
        (w->native_tech_defs == NULL ||
         w->native_tech_states[w->active_player] == NULL))
      return live_error("unbound native research catalogue");
    for (id = 0; (size_t)id < pl->master_count; ++id) {
      const ps2_object_master_t *m = pl->master[id];
      if (building) {
        if (m == NULL || m->type <= 69 || m->f42 == 0 || m->f43 != 0 ||
            m->train_location != sel->master->id || m->f144 >= 230 ||
            m->build_time <= 0)
          continue;
      } else if (!live_buildable_master(w, pl, m))
        continue;
      if (count >= offset && copied < capacity)
        fill_cmd_from_master(&out[copied++],
                             building ? PS2_LIVE_CMD_TRAIN : PS2_LIVE_CMD_BUILD, m);
      ++count;
    }
    if (building && sel->f157 == 0) {
      for (id = 0; id < w->native_tech_count; ++id) {
        const uint8_t *record = w->native_tech_defs[id].bytes;
        if (w->native_tech_states[w->active_player][id].status != 1 ||
            live_command_half(record + 0x36) != sel->master->id ||
            record[0x3F] >= 230)
          continue;
        if (count >= offset && copied < capacity) {
          if (ps2_live_world_technology_command(w, w->active_player, id,
                                               &out[copied]) < 0)
            return -1;
          ++copied;
        }
        ++count;
      }
    }
    return live_append_orders(w, offset, out, capacity, count, copied, total);
  }

  int ps2_live_world_list_commands(const ps2_live_world_t *w,
                                   ps2_live_cmd_t *out, int max_cmds) {
    return ps2_live_world_list_commands_page(w, 0, out, max_cmds, NULL);
  }

  int ps2_live_world_population(const ps2_live_world_t *w, int player) {
    const ps2_object_list_t *list;
    int count = 0;
    if (w == NULL || player < 0 || player >= PS2_SCN_MAX_PLAYERS)
      return 0;
    list = &w->players[player].objects;
    for (int32_t i = 0; i < list->count; ++i) {
      const ps2_object_t *o = list->items[i];
      if (o != NULL && o->master != NULL && o->state <= 2 &&
          (o->master->type == GENIE_UNIT_CREATABLE || o->master->unit_class == 0x36 ||
           o->master->unit_class == 0x33)) /* trebuchets */
        ++count;
    }
    return count;
  }

  int ps2_live_world_train_unit(ps2_live_world_t * w, ps2_object_t * building,
                                int16_t master_id) {
    ps2_object_player_t *pl;
    const ps2_object_master_t *m;
    float population;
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
    if (m == NULL || m->type < GENIE_UNIT_CREATABLE || /* 2DEB80: the trebuchet is 80 */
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
    /* 24D550 queues without houses: 270660 waits when the turn comes, except
     * for the computer (282DF0), whose queue it would cancel. */
    if ((w->session->rules < PS2_RULES_COUNTS || pl->resource_f00 != 0) &&
        (float)ps2_live_world_population(w, pl->number) + pl->resources[81] +
            1.0f >
        pl->resources[32])
      return 0;
    if (!live_can_afford_legacy(pl, master_id, 1.0f))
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
    /* 26FCC0: room kept for it until it comes out */
    if (ps2_func_2E6C60(pl, master_id, &population) < 0 ||
        pl->vtable->add_resource(pl, 0x50, population, 0) < 0)
      return -1;
    return 1;
  }

  /* Before PS2_RULES_BEACHES the random maps had no beaches: on a map without
   * any, all land is one. */
  static int live_old_shore(const ps2_live_world_t *w, int x, int y) {
    const ps2_scn_map_t *map = &w->map_copy;
    int land = 0;
    if (x < 0 || y < 0 || x >= map->width || y >= map->height)
      return 0;
    for (int dy = -2; dy <= 2; ++dy)
      for (int dx = -2; dx <= 2; ++dx) {
        int terrain;
        if (x + dx < 0 || y + dy < 0 || x + dx >= map->width || y + dy >= map->height)
          continue;
        terrain = map->tiles[(y + dy) * map->width + x + dx].terrain;
        if (terrain == 2)
          return 1;
        land |= terrain != 1 && terrain != 4 && terrain != 15 && terrain != 22 &&
                terrain != 23 && terrain != 26;
      }
    for (int i = 0; land && i < map->width * map->height; ++i)
      if (map->tiles[i].terrain == 2)
        return 0;
    return land;
  }

  /* 2D7F90: docks go on their own terrains (master+48 and +4A) and beside a
   * beach (master+46). */
  int ps2_live_world_on_shore(const ps2_live_world_t *w, const ps2_object_master_t *m,
                              float x, float y) {
    const ps2_scn_map_t *map = &w->map_copy;
    const int cx = ps2_func_123350(x), cy = ps2_func_123350(y);
    const int own = m->f48 >= 0 || m->f4A >= 0; /* then only its middle tile counts */
    const int x0 = own ? cx : ps2_func_123350(x - m->f4C);
    const int y0 = own ? cy : ps2_func_123350(y - m->f50);
    const int x1 = own ? cx : ps2_func_123350((x + m->f4C) - 0.001f);
    const int y1 = own ? cy : ps2_func_123350((y + m->f50) - 0.001f);
    if (w->session->rules < PS2_RULES_BEACHES)
      return m->f46 == -1 || live_old_shore(w, cx, cy);
    if (x0 < 0 || y0 < 0 || x1 >= map->width || y1 >= map->height)
      return 0;
    if (own) {
      const int terrain = map->tiles[cy * map->width + cx].terrain;
      if (terrain != m->f48 && terrain != m->f4A)
        return 0;
    }
    if (m->f46 < 0)
      return 1;
    for (int i = x0; i <= x1; ++i)
      if ((y0 > 0 && map->tiles[(y0 - 1) * map->width + i].terrain == m->f46) ||
          (y1 < map->height - 1 && map->tiles[(y1 + 1) * map->width + i].terrain == m->f46))
        return 1;
    for (int i = y0; i <= y1; ++i)
      if ((x0 > 0 && map->tiles[i * map->width + x0 - 1].terrain == m->f46) ||
          (x1 < map->width - 1 && map->tiles[i * map->width + x1 + 1].terrain == m->f46))
        return 1;
    return 0;
  }

  int ps2_live_world_train_units(ps2_live_world_t *w, ps2_object_t *building,
                                 int16_t master_id, int quantity, int *notice) {
    int done = 0, result = 0;
    if (notice != NULL)
      *notice = 0;
    if (w == NULL || building == NULL || building->owner == NULL ||
        building->owner->number != w->active_player || building->master == NULL ||
        building->master->type != GENIE_UNIT_BUILDING)
      return live_error("invalid training building");
    if (quantity < 0)
      return building->f157 == 0 ? 0 : ps2_func_26FFB0(building, master_id, -quantity,
                                                       &w->production_cancel_view);
    if (building->f158 >= 15) {
      if (notice != NULL)
        *notice = 3088;
      return 0;
    }
    if (quantity > 15 - building->f158)
      quantity = 15 - building->f158;
    while (done < quantity &&
           (result = ps2_live_world_train_unit(w, building, master_id)) > 0)
      ++done;
    if (result < 0)
      return -1;
    if (done < quantity && notice != NULL) {
      const ps2_object_player_t *p = building->owner;
      const ps2_object_master_t *m = p->master[master_id];
      static const int16_t lacks[] = {3001, 3002, 3003, 3004}; /* food, wood, stone, gold */
      for (int i = 0; i < 3 && *notice == 0; ++i)
        if (m->costs[i].mode != 0 && m->costs[i].id >= 0 && m->costs[i].id < 4 &&
            p->resources[m->costs[i].id] < (float)m->costs[i].amount)
          *notice = lacks[m->costs[i].id];
      if (*notice == 0)
        *notice = 3046; /* games before PS2_RULES_COUNTS do not queue over the limit */
    }
    return done;
  }

  /* Probes the footprint with a villager-sized circle against the original
   * obstruction grid (terrain, trees, mines, buildings). */
  /* `gap` leaves out what only touches the edge, as walls in a row do. */
  static int live_site_clear(ps2_live_world_t * w, int player,
                             int16_t building_master_id, float wx, float wy, float gap) {
    const ps2_object_player_t *pl;
    const ps2_object_master_t *m;
    const ps2_object_t *probe = NULL;
    ps2_object_t afloat;
    ps2_object_master_t afloat_master;
    float radius, hx, hy, step_x, step_y;
    int i, nx, ny, ix, iy;
    if (w == NULL || !isfinite(wx) || !isfinite(wy) ||
        player < 0 || player >= PS2_SCN_MAX_PLAYERS) {
      fprintf(stderr, "live world: invalid construction site input\n");
      return -1;
    }
    pl = &w->players[player];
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
    if (w->session->rules >= PS2_RULES_AI_UNITS && !ps2_live_world_on_shore(w, m, wx, wy))
      return 0;
    if (probe == NULL)
      return 1;
    if (w->session->rules >= PS2_RULES_AI_UNITS && w->session->terrain_tables != NULL &&
        w->session->terrain_tables->costs[m->terrain_effect_id][1] > 0.0f &&
        w->session->terrain_tables->costs[probe->master->terrain_effect_id][1] <= 0.0f) {
      /* What stands on water: the terrain of the building, not of who builds it. */
      afloat = *probe;
      afloat_master = *probe->master;
      afloat_master.terrain_effect_id = m->terrain_effect_id;
      afloat.master = &afloat_master;
      probe = &afloat;
    }
    radius = probe->master->size_x;
    hx = m->size_x - radius - gap;
    hy = m->size_y - radius - gap;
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

  int ps2_live_world_site_clear(ps2_live_world_t * w,
                                int16_t building_master_id, float wx,
                                float wy) {
    if (w == NULL)
      return live_site_clear(NULL, 0, building_master_id, wx, wy, 0.0f);
    return live_site_clear(w, w->active_player, building_master_id, wx, wy, 0.0f);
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
    if (!live_buildable_master(w, pl, m))
      return 0;
    if (!live_can_afford_legacy(pl, building_master_id, 1.0f))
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
      /* Nearest villager not already constructing (head kind 0x65). */
      ps2_object_t *builder = NULL;
      float best_d2 = 0.0f;
      for (int16_t j = 0; j < pl->objects.count; ++j) {
        ps2_object_t *v = pl->objects.items[j];
        float d2;
        if (v == NULL || v->state != 2 || v->master == NULL || v->fCC == NULL ||
            v->f1C != NULL ||
            !(v->master->unit_class == 4 || v->master->id == 83 ||
              v->master->id == 293))
          continue;
        if (v->fCC->head != NULL && v->fCC->head->action != NULL &&
            v->fCC->head->action->kind == 0x65)
          continue;
        d2 = (v->x - b->x) * (v->x - b->x) + (v->y - b->y) * (v->y - b->y);
        if (builder == NULL || d2 < best_d2) {
          builder = v;
          best_d2 = d2;
        }
      }
      if (builder != NULL)
        (void)ps2_func_13A280(builder, b, -1, b->x, b->y, b->z,
                              &w->action_queue_view);
    }
    w->audio_events |= PS2_LIVE_AUDIO_MAKE;
    return b->id;
  }

  int ps2_live_world_tile_site(ps2_live_world_t *w, int player, int16_t master, int x, int y) {
    if (w == NULL || player < 1 || player >= PS2_SCN_MAX_PLAYERS || x < 0 || y < 0 ||
        x >= w->map_copy.width || y >= w->map_copy.height)
      return live_error("invalid wall tile");
    if (ps2_func_1378C0(w->visibility[player], x, y) == 0)
      return 2;
    return live_site_clear(w, player, master, (float)x + 0.5f, (float)y + 0.5f, 0.05f);
  }

  /* What a wall or gate at x, y would cover: 1 nothing or walls of its owner,
   * which go into `under` as far as they fit; 0 anything else. */
  static int live_wall_covers(ps2_live_world_t *w, int player, const ps2_object_master_t *m,
                              float x, float y, ps2_object_t **under, int room, int *count) {
    const ps2_object_player_t *pl = &w->players[player];
    for (int part = -1; part < 4; ++part) {
      const ps2_object_master_t *piece = m;
      float px = x, py = y;
      if (part >= 0) {
        if (m->f178[part] < 0)
          continue;
        if ((size_t)m->f178[part] >= pl->master_count ||
            (piece = pl->master[m->f178[part]]) == NULL)
          return live_error("a gate without one of its posts");
        px += m->f180[part];
        py += m->f190[part];
      }
      if (px - piece->size_x < 0.0f || py - piece->size_y < 0.0f ||
          px + piece->size_x > (float)w->map_copy.width ||
          py + piece->size_y > (float)w->map_copy.height)
        return 0;
      for (int ty = (int)floorf(py - piece->size_y + 0.01f);
           ty <= (int)floorf(py + piece->size_y - 0.01f); ++ty)
        for (int tx = (int)floorf(px - piece->size_x + 0.01f);
             tx <= (int)floorf(px + piece->size_x - 0.01f); ++tx) {
          ps2_object_t *wall = NULL;
          int site;
          for (int16_t i = 0; i < pl->objects.count && wall == NULL; ++i) {
            ps2_object_t *o = pl->objects.items[i];
            if (o != NULL && o->master != NULL && o->state <= 2 && o->master->unit_class == 27 &&
                (int)o->x == tx && (int)o->y == ty)
              wall = o;
          }
          if (wall == NULL) {
            if ((site = ps2_live_world_tile_site(w, player, 72, tx, ty)) != 1)
              return site < 0 ? -1 : 0;
            continue;
          }
          for (int i = 0; i < *count && wall != NULL; ++i)
            if (under[i] == wall)
              wall = NULL;
          if (wall != NULL && *count < room)
            under[(*count)++] = wall;
        }
    }
    return 1;
  }

  int ps2_live_world_place_wall(ps2_live_world_t *w, int player, int16_t master, float x,
                                float y) {
    ps2_object_t *under[16];
    const ps2_object_master_t *m;
    ps2_object_player_t *pl;
    int buildings = 0, count = 0, r;
    if (w == NULL || player < 1 || player >= (int)w->registry.player_count || master < 0 ||
        (size_t)master >= w->players[player].master_count ||
        (m = w->players[player].master[master]) == NULL || m->type != GENIE_UNIT_BUILDING)
      return live_error("invalid wall order");
    pl = &w->players[player];
    for (int16_t i = 0; i < pl->objects.count; ++i) { /* 207DB0 */
      const ps2_object_t *o = pl->objects.items[i];
      buildings += o != NULL && o->master != NULL && o->state <= 2 && o->f130 == NULL &&
                   o->master->type == GENIE_UNIT_BUILDING;
    }
    if (buildings >= 200)
      return 0;
    if ((r = live_wall_covers(w, player, m, x, y, under, 16, &count)) <= 0)
      return r;
    if ((r = ps2_func_2E03F0(pl, master, 1.0f, 1)) <= 0)
      return r;
    for (int i = 0; i < count; ++i)
      if (live_state7_7C(under[i]) < 0) /* 30FF80 */
        return -1;
    return ps2_live_world_spawn_unit(w, player, master, x, y, 0.0f, 0) != NULL ? 1 : -1;
  }

  /* 2D2050 with command 5: into a building. 0 when it cannot. */
  int ps2_live_world_garrison_unit(ps2_live_world_t *w, ps2_object_t *o, ps2_object_t *target) {
    int has;
    if (w == NULL || o == NULL || target == NULL)
      return live_error("invalid garrison order");
    if ((has = live_has_task(w, o, target, 3, target->x, target->y)) <= 0)
      return has;
    return live_leave(w, o) < 0 || ps2_func_26A420(o) < 0 ||
                   live_object_vt300(o, target, 0, 3, target->x, target->y, target->z) < 0
               ? -1 : 1;
  }

  int ps2_live_world_can_convert(const ps2_object_t *monk, const ps2_object_t *target) {
    return live_monk_can_convert(monk, target, 0);
  }

  int ps2_live_world_flee(ps2_live_world_t *w, ps2_object_t *o) {
    ps2_behavior_state_t *state;
    if (w == NULL || o == NULL || live_state_of(o, &state) < 0)
      return -1;
    if (state == NULL || state->f44[2] == 0x262)
      return 0;
    if (live_behavior_save_order(state) < 0 || live_behavior_vt5C(state, 1) < 0)
      return -1;
    return live_behavior_flee_14B320(w, state, 1);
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
    ps2_object_player_t *pl;
    ps2_technology_view_t *view;
    int result;
    int16_t failure = 0, kind = 0, id, pct;
    if (w == NULL || player < 0 || player >= PS2_SCN_MAX_PLAYERS ||
        (size_t)player >= w->registry.player_count ||
        tech_id < 0 || tech_id >= w->native_tech_count ||
        w->native_tech_states[player] == NULL || building == NULL ||
        building->owner != &w->players[player] || building->master == NULL ||
        building->master->type != GENIE_UNIT_BUILDING || building->f12C == NULL)
      return live_error("invalid native research queue request");
    pl = &w->players[player];
    view = live_player_research(pl);
    if(view == NULL)
      return -1;
    if (building->state != 2)
      return 0;
    if(w->native_world_f31 != 0 || w->native_primary_panel != NULL)
      return live_error("research requires unbound native world/panel services");
    /* 2CCF20 refuses the order while the building works on something else:
     * 26FC20 would drop the research in progress. */
    result = ps2_func_26EC90(building, &kind, &id, &pct, NULL, 0);
    if(result < 0)
      return -1;
    if((kind >= 0x7B && kind <= 0x7D) || kind == 0x66 || kind == 0x67)
      return 0;
    result = ps2_func_2D3EA0(view, tech_id, 0,
                             &failure, building->master->id);
    if(result <= 0)
      return result;
    return ps2_func_26FC20(building, tech_id, -1, &w->action_queue_view);
  }

  int ps2_live_world_research_tech(ps2_live_world_t *w,
                                   ps2_object_t *building, int16_t tech_id) {
    if (w == NULL)
      return live_error("missing native research world");
    return ps2_live_world_research_tech_for(w, w->active_player, building,
                                             tech_id);
  }

  int ps2_live_world_research_progress(const ps2_live_world_t *w,
                                       const ps2_object_t *building,
                                       int16_t *out_tech_id, int *out_pct) {
    const ps2_action_state_t *action;
    int16_t tech, pct;
    int player;
    if(w == NULL || building == NULL || building->owner == NULL ||
       building->master == NULL || building->master->type != GENIE_UNIT_BUILDING)
      return live_error("invalid native research progress request");
    player = building->owner->number;
    if(player < 0 || player >= PS2_SCN_MAX_PLAYERS ||
       (size_t)player >= w->registry.player_count ||
       building->owner != &w->players[player])
      return live_error("invalid native research progress owner");
    if(building->f12C == NULL)
      return live_error("missing native research action list");
    if(building->f12C->head == NULL)
      return 0;
    action = building->f12C->head->action;
    if(action == NULL)
      return live_error("missing native research list-head action");
    if(action->kind != 0x67)
      return 0;
    if(live_player_research(building->owner) == NULL)
      return -1;
    if(ps2_func_3638E0(action, &tech, &pct) < 0)
      return -1;
    if(out_tech_id != NULL)
      *out_tech_id = tech;
    if(out_pct != NULL)
      *out_pct = pct;
    return 1;
  }

  static int live_submit_player_object_command(ps2_command_manager_t *manager,
                                               uint8_t opcode, int player,
                                               int32_t object, int16_t id,
                                               int32_t notification) {
    uint8_t *packet = calloc(1, 16);
    uint16_t half = (uint16_t)id;
    int result;
    if(packet == NULL)
      return live_error("could not allocate native player-object command");
    packet[0] = opcode;
    live_signal_store_word(packet + 4, (uint32_t)object);
    packet[8] = (uint8_t)player;
    packet[10] = (uint8_t)half;
    packet[11] = (uint8_t)(half >> 8);
    live_signal_store_word(packet + 12, (uint32_t)notification);
    result = ps2_func_19E680(manager, packet, 16, player);
    if(result < 0)
      free(packet);
    return result;
  }

  int ps2_func_2D0FB0(ps2_live_world_t *w, ps2_command_manager_t *manager,
                      ps2_object_t *building, int16_t tech) {
    ps2_technology_view_t *view;
    uint16_t half;
    int16_t id;
    int result;
    if(building == NULL)
      return 0;
    if(w == NULL || manager == NULL || building->owner == NULL ||
       building->owner->number < 0 ||
       building->owner->number >= PS2_SCN_MAX_PLAYERS ||
       (size_t)building->owner->number >= w->registry.player_count ||
       building->owner != &w->players[building->owner->number])
      return live_error("invalid native research sender world/manager/owner");
    view = live_player_research(building->owner);
    if(view == NULL)
      return -1;
    if(view->count == NULL || tech < 0 || tech >= *view->count)
      return live_error("invalid native research sender technology");
    if(w->native_world_f31 != 0 || w->native_primary_panel != NULL ||
       w->ai_players[building->owner->number] != NULL || building->owner->resource_f00 != 0)
      return live_error("research sender requires unbound native world/panel/AI/selector services");
    half = (uint16_t)building->id;
    memcpy(&id, &half, sizeof id);
    result = live_submit_player_object_command(manager, 0x65, building->owner->number,
                                               id, tech, -1);
    if(result < 0)
      return -1;
    if(result != 0) {
      if(ps2_func_2E44A0(building->owner, tech, 1) < 0)
        return -1;
      if(ps2_func_26AD30(building, 0x1000, 1) < 0)
        return -1;
    }
    return result;
  }

  int ps2_func_2D1070(ps2_live_world_t *w, ps2_command_manager_t *manager,
                      int player, int32_t object, int16_t tech,
                      int32_t notification) {
    ps2_object_player_t *owner;
    ps2_object_t *building;
    ps2_technology_view_t *view;
    int result;
    if(object < 0)
      return 0;
    if(w == NULL || manager == NULL || player < 0 ||
       player >= PS2_SCN_MAX_PLAYERS ||
       (size_t)player >= w->registry.player_count || w->registry.players == NULL ||
       w->registry.capacity <= 0 || w->registry.capacity > PS2_OBJECT_REGISTRY_CAPACITY ||
       (owner = w->registry.players[player]) != &w->players[player])
      return live_error("invalid native explicit research sender world/manager/player");
    view = live_player_research(owner);
    if(view == NULL)
      return -1;
    if(view->count == NULL || tech < 0 || tech >= *view->count)
      return live_error("invalid native explicit research sender technology");
    if(w->native_world_f31 != 0 || w->native_primary_panel != NULL ||
       w->ai_players[player] != NULL || owner->resource_f00 != 0)
      return live_error("explicit research sender requires unbound native world/panel/AI/selector services");
    result = live_submit_player_object_command(manager, 0x65, player, object,
                                               tech, notification);
    if(result < 0)
      return -1;
    if(result != 0) {
      if(ps2_func_2E44A0(owner, tech, 1) < 0)
        return -1;
      building = ps2_func_332E60(&w->registry, object);
      if(building != NULL && ps2_func_26AD30(building, 0x1000, 1) < 0)
        return -1;
    }
    return result;
  }

  int ps2_func_2D0EC0(ps2_live_world_t *w, ps2_command_manager_t *manager,
                      int player, int32_t object, int16_t unit,
                      int32_t notification) {
    ps2_object_player_t *owner;
    ps2_object_t *building;
    int result;
    if(object < 0)
      return 0;
    if(w == NULL || manager == NULL || player < 0 ||
       player >= PS2_SCN_MAX_PLAYERS ||
       (size_t)player >= w->registry.player_count || w->registry.players == NULL ||
       w->registry.capacity <= 0 || w->registry.capacity > PS2_OBJECT_REGISTRY_CAPACITY ||
       (owner = w->registry.players[player]) != &w->players[player])
      return live_error("invalid native training sender world/manager/player");
    if(owner->number != player || owner->registry != &w->registry ||
       owner->master == NULL || unit < 0 || (size_t)unit >= owner->master_count)
      return live_error("invalid native training sender master binding");
    if(w->native_world_f31 != 0 ||
       w->ai_players[player] != NULL || owner->resource_f00 != 0)
      return live_error("training sender requires unbound native world/AI/selector services");
    result = live_submit_player_object_command(manager, 0x64, player, object,
                                               unit, notification);
    if(result < 0)
      return -1;
    if(result != 0) {
      if(ps2_func_2E44A0(owner, unit, 0) < 0)
        return -1;
      building = ps2_func_332E60(&w->registry, object);
      if(building != NULL && ps2_func_26AD30(building, 0x1000, 1) < 0)
        return -1;
    }
    return result;
  }

  int ps2_func_2DF460(ps2_live_world_t *w, ps2_command_manager_t *manager,
                      ps2_object_player_t *player, int16_t tech) {
    ps2_object_t *building;
    if(player == NULL || player->selection == NULL)
      return live_error("missing native research primary-selection binding");
    building = player->selection->primary;
    if(building == NULL)
      return 0;
    if(building->master == NULL)
      return live_error("missing native research selected-object master");
    if(building->master->type != GENIE_UNIT_BUILDING)
      return 0;
    if(w == NULL || player->registry != &w->registry)
      return live_error("invalid native research selected-player world binding");
    return ps2_func_2D0FB0(w, manager, building, tech) < 0 ? -1 : 1;
  }

  static int live_command_work_busy(int16_t kind) {
    return kind == 0x67 || kind == 0x66 || kind == 0x7B || kind == 0x7C || kind == 0x7D;
  }

  int ps2_func_2CCCE0(ps2_live_world_t *w, const uint8_t *packet, size_t size,
                      const ps2_object_production_cancel_view_t *production) {
    const ps2_object_production_cancel_view_t native_production = {
      .game = w, .game_notify = live_native_production_game_notification
    };
    ps2_object_player_t *player, *owner;
    ps2_object_t *building;
    const ps2_object_master_t *master;
    ps2_behavior_slot_t *slot;
    int16_t unit, kind = -1, id = -1, pct = 0;
    int32_t object, notification;
    uint32_t word;
    int result;
    if(w == NULL || packet == NULL || size != 16 || packet[0] != 0x64 ||
       packet[8] >= PS2_SCN_MAX_PLAYERS ||
       packet[8] >= w->registry.player_count || w->registry.players == NULL ||
       w->registry.capacity <= 0 || w->registry.capacity > PS2_OBJECT_REGISTRY_CAPACITY ||
       (player = w->registry.players[packet[8]]) != &w->players[packet[8]])
      return live_error("invalid native command100 packet/player/registry");
    unit = live_command_half(packet + 10);
    word = live_signal_load_word(packet + 4);
    memcpy(&object, &word, sizeof object);
    word = live_signal_load_word(packet + 12);
    memcpy(&notification, &word, sizeof notification);
    if(ps2_func_2E4580(player, unit, 0) < 0)
      return -1;
    building = ps2_func_332E60(&w->registry, object);
    if(building != NULL) {
      if(ps2_func_26AD60(building, 0x1000) < 0)
        return -1;
      owner = building->owner;
      if(owner == NULL || owner->number < 0 || owner->number >= PS2_SCN_MAX_PLAYERS ||
         (size_t)owner->number >= w->registry.player_count ||
         owner != &w->players[owner->number] || owner->registry != &w->registry ||
         owner->master == NULL ||
         unit < 0 || (size_t)unit >= owner->master_count || building->master == NULL)
        return live_error("invalid native command100 object/owner/master binding");
      master = owner->master[unit];
      if(building->master->type == GENIE_UNIT_BUILDING && building->state == 2 &&
         master != NULL && master->f42 != 0 &&
         master->train_location == building->master->id) {
        if(building->vtable == NULL || building->vtable->work_state == NULL)
          return live_error("missing native command100 work query");
        if(building->vtable->work_state(building, &kind, &id, &pct, NULL, 0) < 0)
          return -1;
        if(!live_command_work_busy(kind)) {
          if(w->native_world_f31 != 0 ||
             w->ai_players[owner->number] != NULL || owner->resource_f00 != 0)
            return live_error("command100 requires unbound native world/AI/selector services");
          result = ps2_func_26FCC0(building, unit, 1,
                                  production != NULL ? production : &native_production);
          if(result < 0)
            return -1;
          if(building->vtable->get_behavior == NULL)
            return live_error("missing native command100 behavior getter");
          if(building->vtable->get_behavior(building, &slot) < 0)
            return -1;
          if(slot != NULL) {
            if(slot->state == NULL)
              return live_error("missing native command100 behavior state");
            ps2_func_1471B0(slot->state, 0x26C);
            ps2_func_14BD90(slot->state, live_command_half(packet + 12),
                            -1, -1.0f, -1.0f, -1.0f);
          }
          return 1;
        }
      }
    }
    if(w->action_core_b_view.player_vt164 == NULL)
      return live_error("missing native command100 refusal callback");
    if(w->action_core_b_view.player_vt164(player, 0, unit, object, notification) < 0)
      return -1;
    return 0;
  }

  int ps2_func_2CCF20(ps2_live_world_t *w, const uint8_t *packet, size_t size) {
    ps2_object_player_t *player;
    ps2_object_t *building;
    ps2_technology_view_t *view;
    ps2_behavior_slot_t *slot;
    int16_t tech, status, kind = -1, id = -1, pct = 0;
    int32_t object, notification;
    uint32_t word;
    int result;
    if(w == NULL || packet == NULL || size != 16 || packet[0] != 0x65 ||
       packet[8] >= PS2_SCN_MAX_PLAYERS ||
       packet[8] >= w->registry.player_count || w->registry.players == NULL ||
       (player = w->registry.players[packet[8]]) == NULL)
      return live_error("invalid native command101 packet/player");
    tech = live_command_half(packet + 10);
    word = live_signal_load_word(packet + 4);
    memcpy(&object, &word, sizeof object);
    word = live_signal_load_word(packet + 12);
    memcpy(&notification, &word, sizeof notification);
    if(ps2_func_2E4580(player, tech, 1) < 0)
      return -1;
    building = ps2_func_332E60(&w->registry, object);
    if(building != NULL) {
      if(ps2_func_26AD60(building, 0x1000) < 0)
        return -1;
      if(building->master == NULL)
        return live_error("missing native command101 object master");
      if(building->master->type == GENIE_UNIT_BUILDING &&
         building->state == 2) {
        view = live_player_research(building->owner);
        if(view == NULL)
          return -1;
        if(view->count == NULL || tech < 0 || tech >= *view->count || view->table == NULL ||
           view->table->records == NULL || (size_t)tech >= view->table->capacity)
          return live_error("invalid native command101 research definition");
        if(ps2_func_2D33E0(view, tech, &status) < 0)
          return -1;
        if(status == 1 && building->master->id ==
           live_command_half(view->table->records[tech].bytes + 0x36)) {
          if(building->vtable == NULL || building->vtable->work_state == NULL)
            return live_error("missing native command101 building work query");
          if(building->vtable->work_state(building, &kind, &id, &pct, NULL, 0) < 0)
            return -1;
          if(!live_command_work_busy(kind)) {
            if(w->native_world_f31 != 0 || w->native_primary_panel != NULL ||
               building->owner->resource_f00 != 0)
              return live_error("command101 requires unbound native world/panel/selector services");
            result = ps2_func_26FC20(building, tech, notification, &w->action_queue_view);
            if(result < 0)
              return -1;
            if(result != 0) {
              if(building->vtable->get_behavior == NULL)
                return live_error("missing native command101 behavior getter");
              if(building->vtable->get_behavior(building, &slot) < 0)
                return -1;
              if(slot != NULL) {
                if(slot->state == NULL)
                  return live_error("missing native command101 behavior state");
                ps2_func_1471B0(slot->state, 0x26C);
                ps2_func_14BD90(slot->state, live_command_half(packet + 12),
                                -1, -1.0f, -1.0f, -1.0f);
              }
              return 1;
            }
          }
        }
      }
    }
    if(w->action_research_view.player_vt170 == NULL)
      return live_error("missing native command101 refusal callback");
    if(w->action_research_view.player_vt170(player, tech, object, -1, notification) < 0)
      return -1;
    return 0;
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

  /* ---- Rebuilding a saved game (ps2_live_save.c) ---- */

  int ps2_live_world_restore_remove(ps2_live_world_t *w, ps2_object_t *o) {
    if (w == NULL || o == NULL)
      return live_error("invalid object to remove while loading");
    /* The counts a living object takes back are all loaded afterwards. */
    o->state = 7;
    if (o->tile != NULL && w->obs_view != NULL && ps2_func_1EDF20(w->obs_view, o) < 0)
      return -1;
    return live_retire_object(o);
  }

  ps2_object_t *ps2_live_world_restore_object(ps2_live_world_t *w, int32_t id,
                                              uint8_t pool, int player,
                                              const ps2_object_master_t *master,
                                              unsigned lists) {
    ps2_object_action_list_t **slot[4];
    ps2_object_t *o;
    if (w == NULL || master == NULL || player < 0 ||
        (size_t)player >= w->registry.player_count || id < 0 ||
        id >= w->registry.capacity || w->registry.objects[id] != NULL ||
        (o = ps2_func_367230(&w->object_pool, pool)) == NULL) {
      live_error("could not recreate a saved object");
      return NULL;
    }
    o->vtable = pool == 0x50 ? &w->building_vtable : &w->unit_vtable;
    o->master = master;
    o->owner = &w->players[player];
    o->pool_type = pool;
    o->id = (int16_t)id;
    o->player_index = -1;
    o->sprites = live_create_sprites(o);
    slot[0] = &o->fCC;
    slot[1] = &o->f128;
    slot[2] = &o->f12C;
    slot[3] = &o->f14C;
    for (unsigned i = 0; i < 4; ++i)
      if ((lists >> i & 1u) != 0 &&
          (*slot[i] = live_create_actions(o, &w->action_lists)) == NULL)
        return NULL;
    if (o->sprites == NULL || w->registry.vtable->add(&w->registry, o) < 0)
      return NULL;
    return o;
  }

  int ps2_live_world_restore_place(ps2_live_world_t *w, ps2_object_t *o,
                                   int on_map, int obstructs) {
    int32_t x = ps2_func_123350(o->x), y = ps2_func_123350(o->y);
    if (x < 0 || y < 0 || x >= w->map_copy.width || y >= w->map_copy.height)
      return live_error("saved object outside the map");
    if (on_map) {
      o->tile = &w->map_copy.tiles[y * w->map_copy.width + x];
      if (ps2_func_1D0CB0(w->map_objects, x, y, o) < 0)
        return -1;
    }
    return obstructs && ps2_func_1EDA80(w->obs_view, o) < 0 ? -1 : 1;
  }

  /* Whether the object is marked in the obstruction grid. */
  int ps2_live_world_marks_grid(const ps2_object_t *o) {
    if (o->master->obstruction_kind == 2)
      return o->obstruction != NULL;
    return o->master->obstruction_kind == 1 && o->tile != NULL && o->state <= 2 &&
           !(o->master->type == 80 && ps2_func_26AD20(o, 0x800) != 0);
  }

  /* One row of the grid as the objects alone would leave it. The real one also
   * depends on what overlapped them before. */
  void ps2_live_world_expected_grid(const ps2_live_world_t *w, int32_t y,
                                    uint32_t *row) {
    memset(row, 0, (size_t)w->map_copy.width * sizeof *row);
    for (int32_t i = 0; i < w->registry.capacity; ++i) {
      const ps2_object_t *o = w->registry.objects[i];
      int32_t b[4];
      if (o == NULL || o->master == NULL || o->master->obstruction_category == 0 ||
          o->y - o->master->size_y > (float)y + 1.0f ||
          o->y + o->master->size_y < (float)y - 1.0f || !ps2_live_world_marks_grid(o))
        continue;
      ps2_obstruction_tile_bounds(o, b);
      if (y < b[1] || y > b[3])
        continue;
      for (int32_t x = b[0] < 0 ? 0 : b[0]; x <= b[2] && x < w->map_copy.width; ++x)
        row[x] = ((uint32_t)o->master->obstruction_category << 8 & 0x3F00u) | 0x4000u |
                 (uint32_t)o->owner->number << 16 |
                 (o->master->obstruction_category == 5 ? 0x8000u : 0u);
    }
  }

  int ps2_live_world_expects_known(const ps2_live_world_t *w, int32_t p,
                                   const ps2_object_t *o) {
    int32_t x = ps2_func_123350(o->x), y = ps2_func_123350(o->y);
    return w->registry.mode == 0 && w->players[p].visibility != NULL &&
           ps2_func_1378C0(w->players[p].visibility, x, y) > 0;
  }

  /* The other way round than the explored map says: known or not known. */
  int ps2_live_world_restore_known(ps2_live_world_t *w, int32_t p,
                                   const ps2_object_t *o) {
    if (!ps2_live_world_expects_known(w, p, o))
      return live_index_add(w, (size_t)p, o);
    return ps2_func_328300(&w->player_index[p], o->id, o->master->f91) < -1 ? -1 : 1;
  }

  /* Current sight comes from the objects; what was seen before comes from the
   * saved words. Then the explored objects are indexed again. */
  int ps2_live_world_restore_leak(ps2_live_world_t *w, const ps2_object_t *o) {
    (void)w;
    return live_reveal(o, o->owner,
                       o->master->type == GENIE_UNIT_BUILDING &&
                           ps2_func_26AD20(o, 0x4000) == 0, -1, 0);
  }

  int ps2_live_world_restore_sight(ps2_live_world_t *w, const uint16_t *explored) {
    size_t tiles = w->visibility_tile_count;
    memset(w->visibility_tiles, 0, tiles * sizeof *w->visibility_tiles);
    for (size_t p = 0; p < w->registry.player_count; ++p)
      if (ps2_func_1374E0(w->visibility[p], &w->map_copy, &w->players[p]) < 0)
        return -1;
    for (int32_t i = 0; i < w->registry.capacity; ++i) {
      const ps2_object_t *o = w->registry.objects[i];
      if (o == NULL || o->master == NULL || o->pool_type == 0x3C)
        continue;
      /* 268200: a dying object only sees its own footprint, until state 7. */
      if (o->tile != NULL && o->state < 7 &&
          (o->state <= 2 || o->master->los > 0.0f) &&
          live_reveal(o, o->owner, o->state > 2, -1, 0) < 0)
        return -1;
      if (o->f1C != NULL && o->f1C->master->type == 80 &&
          live_reveal(o->f1C, o->owner, 0, 5, 0) < 0)
        return -1;
      if (o->master->id == 0x114 && o->tile != NULL && o->state < 7 && o->fCC != NULL) {
        ps2_action_state_t *action = ps2_func_139860(o->fCC);
        /* Games saved before the wonder worked left its task unstarted. */
        if (action != NULL && action->kind == 0x78 && action->f0C == 0 &&
            live_action_k78_state(action, 2, &w->action_dispatch_view) < 0)
          return -1;
        if (action != NULL && action->kind == 0x78 &&
            (action->f0C == 6 || action->f0C == 7) &&
            live_wonder_sight(w, o, action->f0C == 6, 1) < 0)
          return -1;
      }
    }
    for (size_t p = 0; p < w->registry.player_count; ++p) {
      ps2_visibility_t *v = w->visibility[p];
      ps2_object_player_t *pl = &w->players[p];
      for (size_t i = 0; i < tiles; ++i)
        if ((explored[i] >> p & 1u) != 0) {
          w->visibility_tiles[i] |= v->explored_bit;
          if (v->counts[i] == 0xFF) {
            v->counts[i] = 0;
            ++v->explored;
          }
        }
      if (ps2_func_208380(&pl->explored_tiles) < 0 ||
          ps2_func_208380(&pl->allied_explored_tiles) < 0)
        return -1;
      for (int c = 0; c < PS2_LIVE_INDEX_CATEGORIES; ++c)
        w->player_index_counts[p][c] = 0;
    }
    for (int32_t i = 0; i < w->registry.capacity; ++i) {
      const ps2_object_t *o = w->registry.objects[i];
      if (o != NULL && o->master != NULL && o->tile != NULL &&
          live_index_created(w, o) < 0)
        return -1;
    }
    return 1;
  }
