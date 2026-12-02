#include "ps2_sound.h"
#include "ps2_object.h"
#include "ps2_sprite.h"
#include "ps2_math.h"

#include <stdio.h>
#include <string.h>

static int sound_error(const char *service) {
    fprintf(stderr, "ps2 sound: %s\n", service);
    return -1;
}

static int32_t sound_signed_word(uint32_t word) {
    int32_t value;
    memcpy(&value, &word, sizeof(value));
    return value;
}

static int16_t sound_signed_half(int32_t word) {
    uint16_t half = (uint16_t)(uint32_t)word;
    int16_t value;
    memcpy(&value, &half, sizeof(value));
    return value;
}

static int32_t sound_shift(int32_t value, unsigned shift) {
    uint32_t word = (uint32_t)value;
    uint32_t result = word >> shift;
    if((word & UINT32_C(0x80000000)) != 0)
        result |= UINT32_MAX << (32u - shift);
    return sound_signed_word(result);
}

int ps2_sound_project_levels(float dx, float dy, float scale, int32_t screen_y,
                             int32_t viewport_height, int32_t *pan, int32_t *attenuation) {
    float projected, offset;
    int32_t vertical;
    if(pan == NULL || attenuation == NULL || viewport_height == 0)
        return sound_error("invalid spatial audio outputs/viewport");
    *pan = ps2_func_123350(scale * (dx + dy));
    projected = scale * (dy - dx);
    offset = 2000.0f * (float)screen_y;
    offset /= (float)viewport_height;
    vertical = ps2_func_123350(projected + offset);
    *attenuation = sound_signed_word(vertical > 0 ? 1000u - (uint32_t)vertical
                                                 : (uint32_t)vertical + 1000u);
    *attenuation = *attenuation > 0 ? 0 : sound_signed_word((uint32_t)*attenuation * 3u);
    if(*pan < -1000) {
        uint32_t delta = (uint32_t)*pan + 1000u;
        *attenuation = sound_signed_word((uint32_t)*attenuation + delta * 6u);
        *pan = -1000;
    } else if(*pan > 1000) {
        uint32_t delta = 1000u - (uint32_t)*pan;
        *attenuation = sound_signed_word((uint32_t)*attenuation + delta * 6u);
        *pan = 1000;
    }
    return *attenuation >= -4999;
}

int ps2_func_25F6E0(const ps2_sound_t *self, const ps2_sound_view_t *view,
                    int32_t pan, int32_t attenuation, int32_t filter_a, int32_t filter_b) {
    int16_t a, b;
    int32_t ticket;
    if(view == NULL)
        return sound_error("missing func_25F6E0 global sound view");
    if(view->disabled != 0)
        return 0;
    if(self == NULL)
        return sound_error("missing func_25F6E0 sound");
    if(self->count <= 0)
        return 0;
    if(self->entries == NULL || (size_t)self->count > self->capacity)
        return sound_error("invalid func_25F6E0 entry storage");
    ticket = (int32_t)((view->world_random * 100u) / 32767u);
    a = sound_signed_half(filter_a);
    b = sound_signed_half(filter_b);
    for(int32_t i = self->count - 1; i >= 0; --i) {
        const ps2_sound_entry_t *entry = &self->entries[i];
        if((entry->filter_a != -1 && entry->filter_a != a) ||
           (entry->filter_b != -1 && entry->filter_b != b))
            continue;
        ticket = sound_signed_word((uint32_t)ticket - (uint32_t)(int32_t)entry->weight);
        if(ticket > 0)
            continue;
        if(view->set_levels == NULL || view->play == NULL)
            return sound_error("missing func_25F6E0 playback backend");
        if(view->set_levels(view->context, sound_shift(pan, 4) + 64,
                             sound_shift(attenuation, 6) + 127) < 0)
            return sound_error("func_25F6E0 level backend failed");
        if(view->play(view->context, entry->sample) < 0)
            return sound_error("func_25F6E0 playback backend failed");
        return 1;
    }
    return 0;
}

static int graphic_sound_lookup(const ps2_graphic_sound_view_t *view, int16_t id,
                                  const ps2_sound_t **sound) {
    *sound = NULL;
    if(id < 0)
        return 1;
    if(view == NULL || view->sounds == NULL || (size_t)id >= view->sound_count)
        return sound_error("invalid func_261ED0 sound lookup");
    *sound = view->sounds[id];
    return 1;
}

static int graphic_object_audio(const ps2_graphic_sound_view_t *view,
                                  const ps2_object_t *object, int32_t *pan, int32_t *attenuation) {
    if(view == NULL || view->object_audio == NULL)
        return sound_error("missing func_261ED0 object audio view");
    return ps2_func_26A700(object, view->object_audio, pan, attenuation);
}

static int graphic_sound_play(const ps2_graphic_sound_view_t *view,
                               const ps2_sound_t *sound, int32_t pan, int32_t attenuation) {
    if(view == NULL)
        return sound_error("missing func_261ED0 sound view");
    return ps2_func_25F6E0(sound, view->playback, pan, attenuation, -1, -1);
}

int ps2_func_261ED0(const ps2_graphic_t *self, const ps2_graphic_sound_view_t *view,
                    int32_t start, int32_t end, int32_t direction,
                    const ps2_object_t *object, int32_t pan, int32_t attenuation) {
    const ps2_sound_t *sound;
    int32_t first = sound_signed_half(start), last = sound_signed_half(end);
    int32_t angle = sound_signed_half(direction);
    if(self == NULL)
        return sound_error("missing func_261ED0 graphic");
    if(angle >= self->angles)
        angle = 0;
    if(first == last)
        return 1;
    if(first == 0 || (last < first && last != 0)) {
        int audible = 1;
        if(graphic_sound_lookup(view, self->sound_id, &sound) < 0)
            return -1;
        if(sound != NULL) {
            if(object != NULL)
                audible = graphic_object_audio(view, object, &pan, &attenuation);
            if(audible < 0 || (audible != 0 && graphic_sound_play(view, sound, pan, attenuation) < 0))
                return -1;
        }
    }
    if(self->angle_sounds == 0)
        return 1;
    if(angle < 0 || (size_t)angle >= self->sound_capacity || self->sounds == NULL)
        return sound_error("invalid func_261ED0 directional sound storage");
    for(unsigned i = 0; i < 3; ++i) {
        const ps2_graphic_sound_event_t *event = &self->sounds[angle].events[i];
        int audible = 1;
        int32_t event_pan = pan, event_attenuation = attenuation;
        if(event->frame < 0)
            break;
        if(first < last ? (event->frame < first || event->frame >= last)
                        : (event->frame < first && event->frame >= last))
            continue;
        if(object != NULL) {
            audible = graphic_object_audio(view, object, &pan, &attenuation);
            event_pan = pan;
            event_attenuation = attenuation;
        } else if(first < last) {
            event_pan = event_attenuation = 0;
        }
        if(audible < 0)
            return -1;
        if(audible == 0)
            continue;
        if(graphic_sound_lookup(view, event->sound_id, &sound) < 0)
            return -1;
        if(sound != NULL && graphic_sound_play(view, sound, event_pan, event_attenuation) < 0)
            return -1;
    }
    return 1;
}

int ps2_func_2617B0(const ps2_effect_t *effect, const ps2_effect_audio_view_t *view) {
    int32_t pan, attenuation;
    int audible;
    if(effect == NULL)
        return sound_error("missing func_2617B0 effect");
    if((effect->flags & 8u) == 0)
        return 1;
    if(view == NULL)
        return sound_error("missing func_2617B0 world/viewport view");
    audible = ps2_sound_project_levels(effect->x - view->camera_x, effect->y - view->camera_y,
                                        view->world_fA4, effect->screen_y, view->viewport_height,
                                        &pan, &attenuation);
    if(audible < 0)
        return -1;
    if(audible == 0)
        return 1;
    return ps2_func_261ED0(effect->graphic, view->graphics, 0, 1, effect->direction, NULL,
                            pan, attenuation);
}
