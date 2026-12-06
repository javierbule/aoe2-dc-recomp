#include "ps2_sprite.h"
#include "ps2_object.h"
#include "ps2_random.h"
#include "ps2_math.h"
#include "genie_data.h"
#include "ps2_campaign.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int sprite_error(const char *service) {
    fprintf(stderr, "ps2 sprite: %s\n", service);
    return -1;
}

static void bitmap_write16(uint8_t *output, uint16_t value) {
    output[0] = (uint8_t)value;
    output[1] = (uint8_t)(value >> 8);
}

static void bitmap_write32(uint8_t *output, uint32_t value) {
    for(unsigned i = 0; i < 4; ++i)
        output[i] = (uint8_t)(value >> (i * 8));
}

int ps2_func_25DBF0(ps2_bitmap_t *self, const ps2_bitmap_template_t *source) {
    size_t rows, offset_base, required;
    uint32_t size, header_size;
    if(self == NULL)
        return sprite_error("missing func_25DBF0 bitmap");
    self->size = 0;
    self->auxiliary = NULL;
    self->data = self->header = NULL;
    self->f10 = 0;
    self->f12 = 0;
    self->flags &= 0xE1;
    if(source == NULL)
        return sprite_error("missing func_25DBF0 bitmap descriptor");
    rows = source->f04 > 0 ? (size_t)source->f04 : 0;
    if(rows > (SIZE_MAX - 30) / 4 ||
       (rows != 0 && (source->f14 == NULL || source->f18 == NULL ||
                      source->f14_count < rows || source->f18_count < rows)))
        return sprite_error("invalid func_25DBF0 bitmap row tables/count");
    offset_base = ((24 + rows * 2 + 3) & ~(size_t)3) + 4;
    required = rows != 0 ? offset_base + rows * 2 : 24;
    size = (uint32_t)source->f04 * UINT32_C(4) + UINT32_C(28) + source->f10;
    if(required > size)
        return sprite_error("func_25DBF0 bitmap writes exceed original allocation");
    self->data = malloc(size);
    if(self->data == NULL)
        return sprite_error("func_25DBF0 bitmap allocation failed");
    self->header = self->data + 8;
    self->flags |= 2;
    self->f12 = 1;
    self->size = size;
    bitmap_write16(self->data + 4, self->f12);
    header_size = (((uint32_t)source->f04 * UINT32_C(2) + UINT32_C(27)) &
                   ~UINT32_C(3)) + UINT32_C(4);
    bitmap_write32(self->header, header_size);
    bitmap_write16(self->header + 4, 24);
    bitmap_write16(self->header + 6, 0);
    bitmap_write16(self->header + 8, source->f00);
    bitmap_write16(self->header + 10, (uint16_t)source->f04);
    bitmap_write16(self->header + 12, (uint16_t)source->f08);
    bitmap_write16(self->header + 14, (uint16_t)source->f0C);
    for(size_t i = 0; i < rows; ++i) {
        uint32_t word = source->f14[i];
        uint16_t packed = (uint16_t)((word & 0xFF) | ((word >> 8) & 0xFF00));
        bitmap_write16(self->data + 24 + i * 2, packed);
    }
    for(size_t i = 0; i < rows; ++i)
        bitmap_write16(self->data + offset_base + i * 2,
                         (uint16_t)(source->f18[i] - (uint16_t)header_size));
    return 1;
}

int ps2_bitmap_owned_release(ps2_bitmap_t *self) {
    if(self == NULL)
        return 1;
    if(self->auxiliary != NULL ||
       (self->data == NULL && (self->header != NULL || self->size != 0)) ||
       (self->data != NULL && ((self->flags & 0x1E) != 2 || self->size < 24 ||
                              self->header != self->data + 8)))
        return sprite_error("bitmap is not unchanged func_25DBF0-owned output");
    free(self->data);
    self->data = self->header = NULL;
    self->size = 0;
    return 1;
}

int ps2_func_260950(ps2_effect_manager_t *self, const ps2_effect_world_view_t *world) {
    if(self == NULL || world == NULL)
        return sprite_error("invalid func_260950 manager/world");
    self->world = world;
    self->timestamp = world->timestamp;
    self->chunks = NULL;
    self->free_head = self->active = NULL;
    memset(self->buckets, 0, sizeof(self->buckets));
    self->cursor = self->counter = 0;
    return 1;
}

int ps2_func_260A20(ps2_effect_manager_t *self) {
    ps2_effect_chunk_t *chunk;
    if(self == NULL)
        return sprite_error("invalid func_260A20 manager");
    chunk = calloc(1, sizeof(*chunk));
    if(chunk == NULL)
        return sprite_error("func_260A20 effect chunk allocation failed");
    chunk->next = self->chunks;
    self->chunks = chunk;
    for(unsigned i = 0; i < PS2_EFFECT_CHUNK_COUNT; ++i) {
        chunk->effects[i].next = self->free_head;
        self->free_head = &chunk->effects[i];
    }
    return 1;
}

void ps2_effect_manager_release(ps2_effect_manager_t *self) {
    if(self != NULL) {
        ps2_effect_chunk_t *chunk = self->chunks;
        while(chunk != NULL) {
            ps2_effect_chunk_t *next = chunk->next;
            free(chunk);
            chunk = next;
        }
        memset(self, 0, sizeof(*self));
    }
}

static int effect_member(const ps2_effect_manager_t *self, const ps2_effect_t *effect) {
    uintptr_t address = (uintptr_t)effect;
    for(const ps2_effect_chunk_t *chunk = self->chunks; chunk != NULL; chunk = chunk->next) {
        uintptr_t base = (uintptr_t)chunk->effects;
        if(address >= base && address - base < sizeof(chunk->effects) &&
           (address - base) % sizeof(*effect) == 0)
            return 1;
    }
    return 0;
}

static int32_t effect_projected_half(float value) {
    uint16_t half = (uint16_t)(uint32_t)ps2_func_123350(value);
    int16_t result;
    memcpy(&result, &half, sizeof(result));
    return result;
}

static int32_t effect_signed_word(uint32_t word) {
    int32_t value;
    memcpy(&value, &word, sizeof(value));
    return value;
}

ps2_effect_t *ps2_func_260AB0(ps2_effect_manager_t *self, const ps2_graphic_t *graphic,
                             int32_t direction, uint32_t flags, int32_t lifetime,
                             float x, float y, float z, const ps2_effect_emission_view_t *view) {
    const ps2_scn_map_t *map;
    ps2_effect_t *effect, *next;
    if(self == NULL || graphic == NULL || self->world == NULL || self->world->map == NULL) {
        sprite_error("invalid func_260AB0 manager/graphic/world");
        return NULL;
    }
    map = self->world->map;
    if(map->width < 1 || map->width > 200 || map->height < 1 || map->height > 200) {
        sprite_error("invalid func_260AB0 map dimensions");
        return NULL;
    }
    if(x < 0.0f)
        x = 0.0f;
    else if(!(x < (float)map->width))
        x = (float)(map->width - 1);
    if(y < 0.0f)
        y = 0.0f;
    else if(!(y < (float)map->height))
        y = (float)(map->height - 1);
    if(self->free_head == NULL && ps2_func_260A20(self) < 0)
        return NULL;
    effect = self->free_head;
    if(!effect_member(self, effect)) {
        sprite_error("foreign func_260AB0 free head");
        return NULL;
    }
    effect->flags = (uint8_t)(flags | 4u);
    effect->x = x;
    effect->y = y;
    effect->z = z;
    if((effect->flags & 0x20u) != 0) {
        if(view == NULL || view->clock == NULL) {
            sprite_error("missing func_260AB0 real clock backend");
            return NULL;
        }
        if(view->clock(view->clock_context, &effect->timestamp) < 0) {
            sprite_error("func_260AB0 clock backend failed");
            return NULL;
        }
    } else {
        effect->timestamp = self->world->timestamp;
    }
    effect->graphic = graphic;
    effect->direction = direction;
    effect->f10 = 0;
    effect->frame_interval = ps2_func_123350(1000.0f * graphic->frame_duration);
    if(ps2_func_261340(self, effect) < 0)
        return NULL;
    next = effect->next;
    if((self->active != NULL && !effect_member(self, self->active)) ||
       (next != NULL && !effect_member(self, next))) {
        sprite_error("invalid func_260AB0 active/free links");
        return NULL;
    }
    if(self->active != NULL)
        self->active->prev = effect;
    effect->next = self->active;
    effect->prev = NULL;
    self->active = effect;
    if(next != NULL)
        next->prev = NULL;
    self->free_head = next;
    if(lifetime < 0)
        lifetime = effect_signed_word((uint32_t)ps2_func_123350(
                                        graphic->frame_duration * (float)graphic->frames) + 1u);
    if((graphic->flags & 4u) != 0) {
        float duration = (float)graphic->frames * graphic->frame_duration;
        float phase;
        int32_t random;
        if(view == NULL) {
            sprite_error("missing func_260AB0 actual global world random");
            return NULL;
        }
        self->counter = effect_signed_word((uint32_t)self->counter + 1u);
        if(self->counter >= 101)
            self->counter = 0;
        random = effect_signed_word((uint32_t)view->game_world_random + (uint32_t)self->counter);
        if(random >= 32768)
            random = 32767;
        phase = ((float)random * duration) / 32767.0f;
        effect->timestamp = effect_signed_word((uint32_t)effect->timestamp -
                                                (uint32_t)ps2_func_123350(1000.0f * phase));
        if(lifetime > 0) {
            lifetime = effect_signed_word((uint32_t)lifetime - (uint32_t)ps2_func_123350(phase));
            if(lifetime <= 0)
                lifetime = 1;
        }
    }
    if(lifetime > 0 && (flags & 0x20u) == 0) {
        int32_t bucket;
        if(lifetime > 60)
            effect->f10 += lifetime / 60;
        bucket = effect_signed_word((uint32_t)lifetime + (uint32_t)self->cursor);
        if(bucket >= PS2_EFFECT_BUCKET_COUNT)
            bucket -= PS2_EFFECT_BUCKET_COUNT;
        if(bucket < 0 || bucket >= PS2_EFFECT_BUCKET_COUNT) {
            sprite_error("func_260AB0 original bucket index outside native manager");
            return NULL;
        }
        effect->bucket_next = self->buckets[bucket];
        self->buckets[bucket] = effect;
        effect->bucket = bucket;
    } else {
        effect->bucket = -1;
    }
    if(ps2_func_2617B0(effect, view != NULL ? view->audio : NULL) < 0)
        return NULL;
    return effect;
}

static size_t effect_capacity(const ps2_effect_manager_t *self) {
    size_t count = 0;
    for(const ps2_effect_chunk_t *chunk = self->chunks; chunk != NULL; chunk = chunk->next)
        count += PS2_EFFECT_CHUNK_COUNT;
    return count;
}

int ps2_func_261000(ps2_effect_t *effect, int32_t visible) {
    if(effect != NULL) {
        if(visible != 0)
            effect->flags &= (uint8_t)~0x10u;
        else
            effect->flags |= 0x10u;
    }
    return 1;
}

int ps2_func_261040(const ps2_effect_manager_t *self,
                    const ps2_effect_t *head, int32_t origin_x, int32_t origin_y,
                    uint32_t draw_argument, uint32_t visibility,
                    const ps2_effect_draw_view_t *view) {
    size_t visited = 0, capacity;
    if(head == NULL)
        return 1;
    if(self == NULL)
        return sprite_error("missing func_261040 effect manager");
    capacity = effect_capacity(self);
    for(const ps2_effect_t *effect = head; effect != NULL; effect = effect->tile_next) {
        int32_t frame = 0, interval, x, y;
        if(visited++ >= capacity || !effect_member(self, effect))
            return sprite_error("invalid func_261040 tile effect chain");
        if((uint8_t)visibility != 0x0Fu && (effect->flags & 2u) == 0)
            continue;
        if((effect->flags & 0x10u) != 0)
            continue;
        x = effect_signed_word((uint32_t)origin_x + (uint32_t)effect->screen_x);
        y = effect_signed_word((uint32_t)origin_y + (uint32_t)effect->screen_y);
        interval = effect->frame_interval;
        if(interval > 0) {
            int32_t timestamp;
            uint32_t elapsed, divisor = (uint32_t)interval;
            if((effect->flags & 0x20u) != 0) {
                if(view == NULL || view->clock == NULL)
                    return sprite_error("missing func_261040 real clock backend");
                if(view->clock(view->clock_context, &timestamp) < 0)
                    return sprite_error("func_261040 clock backend failed");
                divisor = (uint32_t)effect->frame_interval;
            } else {
                if(self->world == NULL)
                    return sprite_error("missing func_261040 actual world timestamp");
                timestamp = self->world->timestamp;
            }
            if(divisor == 0)
                return sprite_error("func_261040 frame interval became zero");
            elapsed = (uint32_t)timestamp - (uint32_t)effect->timestamp;
            frame = effect_signed_word(elapsed / divisor);
            if((effect->flags & 1u) != 0) {
                if(effect->graphic == NULL || effect->graphic->frames == 0)
                    return sprite_error("invalid func_261040 looping graphic frame count");
                frame %= effect->graphic->frames;
            }
        }
        if(effect->graphic == NULL)
            return sprite_error("missing func_261040 graphic");
        if(frame >= effect->graphic->frames)
            continue;
        if(view == NULL || view->begin == NULL || view->screen_y_state == NULL ||
           view->draw_graphic == NULL)
            return sprite_error("missing func_261040 draw submission backend");
        if(view->begin(view->context, 0x10) < 0)
            return sprite_error("func_261040 draw begin backend failed");
        *view->screen_y_state = y;
        if(view->draw_graphic(view->context, effect->graphic, effect->direction,
                               frame, x, y, draw_argument) < 0)
            return sprite_error("func_261040 graphic submission backend failed");
    }
    return 1;
}

static int effect_unlink_tile(ps2_effect_manager_t *self, ps2_effect_t *effect) {
    const ps2_effect_world_view_t *world = self->world;
    const ps2_scn_map_t *map = world->map;
    uintptr_t base = (uintptr_t)map->tiles, address = (uintptr_t)effect->tile;
    ps2_effect_t **link;
    size_t visited = 0, capacity = effect_capacity(self);
    if(address < base || (address - base) % sizeof(*map->tiles) != 0 ||
       (address - base) / sizeof(*map->tiles) >= world->tile_count ||
       (address - base) / sizeof(*map->tiles) >= (size_t)map->width * (size_t)map->height)
        return sprite_error("foreign original effect previous tile");
    link = &world->tile_heads[(address - base) / sizeof(*map->tiles)];
    while(*link != NULL) {
        if(visited++ >= capacity || !effect_member(self, *link))
            return sprite_error("invalid original effect previous tile chain");
        if(*link == effect) {
            *link = effect->tile_next;
            break;
        }
        link = &(*link)->tile_next;
    }
    return 1;
}

int ps2_func_261340(ps2_effect_manager_t *self, ps2_effect_t *effect) {
    const ps2_effect_world_view_t *world;
    ps2_scn_map_t *map;
    ps2_scn_slope_t slope;
    int32_t x, y;
    float fx, fy, height, projected;
    size_t index;
    if(self == NULL || effect == NULL || self->world == NULL || self->world->map == NULL)
        return sprite_error("invalid func_261340 manager/effect/world");
    world = self->world;
    map = world->map;
    if(map->tiles == NULL || map->width < 1 || map->width > 200 ||
       map->height < 1 || map->height > 200 || world->tile_heads == NULL ||
       world->tile_count < (size_t)map->width * (size_t)map->height ||
       !effect_member(self, effect))
        return sprite_error("invalid func_261340 map/sidecar/effect membership");
    x = ps2_func_123350(effect->x);
    y = ps2_func_123350(effect->y);
    if(x < 0 || x >= map->width || y < 0 || y >= map->height)
        return sprite_error("func_261340 coordinates outside native map");
    fx = effect->x - (float)x;
    fy = effect->y - (float)y;
    if(effect->tile != NULL && effect_unlink_tile(self, effect) < 0)
        return -1;
    index = (size_t)y * (size_t)map->width + (size_t)x;
    if(world->tile_heads[index] != NULL && !effect_member(self, world->tile_heads[index]))
        return sprite_error("foreign func_261340 destination head");
    effect->tile = &map->tiles[index];
    effect->tile_next = world->tile_heads[index];
    world->tile_heads[index] = effect;
    slope = ps2_scn_tile_slope(effect->tile->f04, fx, fy);
    height = (float)effect->tile->elevation + slope.height;
    if(effect->z < height)
        effect->z = height;
    effect->screen_x = effect_projected_half((float)world->scale_x * (fx + fy));
    projected = ((1.0f + slope.bias) + fy) - fx;
    effect->screen_y = effect_projected_half((float)world->scale_y * (projected - effect->z));
    return 1;
}

int ps2_func_260FD0(ps2_effect_manager_t *self, ps2_effect_t *effect,
                    float x, float y, float z) {
    if(effect == NULL)
        return 1;
    effect->x = x;
    effect->y = y;
    effect->z = z;
    return ps2_func_261340(self, effect);
}

int ps2_func_260ED0(ps2_effect_manager_t *self, ps2_effect_t *effect) {
    size_t visited = 0, capacity;
    const ps2_effect_world_view_t *world;
    const ps2_scn_map_t *map;
    if(self == NULL || effect == NULL || (effect->flags & 4u) == 0)
        return 1;
    if(!effect_member(self, effect))
        return sprite_error("foreign func_260ED0 effect");
    effect->flags = 0;
    world = self->world;
    if(world == NULL || world->map == NULL || world->tile_heads == NULL)
        return sprite_error("missing func_260ED0 world/tile sidecar");
    map = world->map;
    if(map->tiles == NULL || map->width < 1 || map->width > 200 ||
       map->height < 1 || map->height > 200 ||
       world->tile_count < (size_t)map->width * (size_t)map->height ||
       effect->tile == NULL)
        return sprite_error("invalid func_260ED0 map/previous tile");
    if(effect_unlink_tile(self, effect) < 0)
        return -1;
    effect->tile = NULL;
    capacity = effect_capacity(self);
    if(effect->bucket >= 0) {
        ps2_effect_t **link;
        if(effect->bucket >= PS2_EFFECT_BUCKET_COUNT)
            return sprite_error("invalid func_260ED0 bucket");
        link = &self->buckets[effect->bucket];
        while(*link != NULL) {
            if(visited++ >= capacity || !effect_member(self, *link))
                return sprite_error("invalid func_260ED0 bucket chain");
            if(*link == effect) {
                *link = effect->bucket_next;
                break;
            }
            link = &(*link)->bucket_next;
        }
    }
    if((effect->next != NULL && !effect_member(self, effect->next)) ||
       (effect->prev != NULL && !effect_member(self, effect->prev)))
        return sprite_error("invalid func_260ED0 active links");
    if(effect->next != NULL)
        effect->next->prev = effect->prev;
    if(effect->prev != NULL)
        effect->prev->next = effect->next;
    else
        self->active = effect->next;
    effect->next = self->free_head;
    effect->prev = NULL;
    if(self->free_head != NULL) {
        if(!effect_member(self, self->free_head))
            return sprite_error("foreign func_260ED0 free head");
        self->free_head->prev = effect;
    }
    self->free_head = effect;
    effect->tile = NULL;
    return 1;
}

int ps2_func_2611E0(ps2_effect_manager_t *self) {
    if(self == NULL || self->world == NULL)
        return sprite_error("invalid func_2611E0 manager/world");
    while((uint32_t)self->world->timestamp - (uint32_t)self->timestamp > 1000u) {
        ps2_effect_t **link;
        size_t visited = 0, capacity = effect_capacity(self);
        uint32_t timestamp;
        if(self->cursor < 0 || self->cursor >= PS2_EFFECT_BUCKET_COUNT)
            return sprite_error("invalid func_2611E0 cursor");
        link = &self->buckets[self->cursor];
        while(*link != NULL) {
            ps2_effect_t *effect = *link;
            if(visited++ >= capacity || !effect_member(self, effect))
                return sprite_error("invalid func_2611E0 bucket chain");
            if(effect->f10 <= 0) {
                effect->bucket = -1;
                if(ps2_func_260ED0(self, effect) < 0)
                    return -1;
                *link = effect->bucket_next;
            } else {
                --effect->f10;
                link = &effect->bucket_next;
            }
        }
        if(++self->cursor >= PS2_EFFECT_BUCKET_COUNT)
            self->cursor -= PS2_EFFECT_BUCKET_COUNT;
        timestamp = (uint32_t)self->timestamp + 1000u;
        memcpy(&self->timestamp, &timestamp, sizeof(timestamp));
    }
    return 1;
}

int ps2_func_2612C0(ps2_effect_manager_t *self) {
    size_t visited = 0, capacity;
    if(self == NULL || self->world == NULL)
        return sprite_error("invalid func_2612C0 manager/world");
    self->timestamp = self->world->timestamp;
    capacity = effect_capacity(self);
    while(self->active != NULL) {
        ps2_effect_t *effect = self->active;
        if(visited++ >= capacity || !effect_member(self, effect))
            return sprite_error("invalid func_2612C0 active chain");
        if(ps2_func_260ED0(self, effect) < 0)
            return -1;
        if(self->active == effect)
            return sprite_error("func_2612C0 inactive active head would not advance");
    }
    memset(self->buckets, 0, sizeof(self->buckets));
    return 1;
}

struct ps2_graphic_table {
    ps2_graphic_t entries[GENIE_MAX_GRAPHICS];
    const ps2_graphic_t *by_id[GENIE_MAX_GRAPHICS];
    const ps2_graphic_t **delta_buffers[GENIE_MAX_GRAPHICS];
    ps2_graphic_delta_offset_t *delta_offset_buffers[GENIE_MAX_GRAPHICS];
    ps2_graphic_angle_sound_t *sound_buffers[GENIE_MAX_GRAPHICS];
};

void ps2_graphic_table_release(ps2_graphic_table_t *table) {
    if(table != NULL) {
        for(unsigned i = 0; i < GENIE_MAX_GRAPHICS; ++i) {
            free(table->delta_buffers[i]);
            free(table->delta_offset_buffers[i]);
            free(table->sound_buffers[i]);
        }
        free(table);
    }
}

static int16_t graphic_sound_half(const uint8_t *bytes) {
    uint16_t half = (uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8);
    int16_t result;
    memcpy(&result, &half, sizeof(result));
    return result;
}

static int bind_graphic_metadata(void *ctx, const genie_graphic_t *graphic,
                                  const uint8_t *deltas, const uint8_t *sounds) {
    ps2_graphic_table_t *table = ctx;
    const ps2_graphic_t **buffer = table->delta_buffers[graphic->id];
    ps2_graphic_delta_offset_t *offsets =
        table->delta_offset_buffers[graphic->id];
    for(unsigned i = 0; i < graphic->serialized_delta_count; ++i) {
        int32_t id = (int32_t)((uint16_t)deltas[i * 16] |
                               ((uint16_t)deltas[i * 16 + 1] << 8));
        if(id >= 32768)
            id -= 65536;
        if(id == -1)
            buffer[i] = &table->entries[graphic->id];
        else if(id < 0 || (unsigned)id >= GENIE_MAX_GRAPHICS)
            return sprite_error("graphic delta id outside native table");
        else
            buffer[i] = table->by_id[id];
        offsets[i].x = graphic_sound_half(deltas + i * 16u + 8u);
        offsets[i].y = graphic_sound_half(deltas + i * 16u + 10u);
        offsets[i].direction = graphic_sound_half(deltas + i * 16u + 12u);
    }
    if(graphic->angle_sounds != 0) {
        ps2_graphic_angle_sound_t *angles = table->sound_buffers[graphic->id];
        for(unsigned i = 0; i < graphic->angles; ++i) {
            for(unsigned j = 0; j < 3; ++j) {
                const uint8_t *record = sounds + i * 12u + j * 4u;
                angles[i].events[j].frame = graphic_sound_half(record);
                angles[i].events[j].sound_id = graphic_sound_half(record + 2);
            }
        }
    }
    return 0;
}

ps2_graphic_table_t *ps2_graphic_table_load(const uint8_t *buf, size_t size) {
    genie_graphic_t *graphics;
    ps2_graphic_table_t *table;
    size_t used;
    graphics = malloc(GENIE_MAX_GRAPHICS * sizeof(*graphics));
    if(graphics == NULL) {
        sprite_error("graphic parsing allocation failed");
        return NULL;
    }
    if(genie_parse_graphics(buf, size, graphics, NULL, &used) != 0 || used != size) {
        sprite_error("invalid or trailing graphic table data");
        free(graphics);
        return NULL;
    }
    table = calloc(1, sizeof(*table));
    if(table == NULL) {
        sprite_error("native graphic table allocation failed");
        free(graphics);
        return NULL;
    }
    for(unsigned i = 0; i < GENIE_MAX_GRAPHICS; ++i) {
        const genie_graphic_t *source = &graphics[i];
        ps2_graphic_t *graphic = &table->entries[i];
        if(!source->present)
            continue;
        if(source->serialized_delta_count > UINT8_MAX || source->angles > UINT8_MAX) {
            sprite_error("graphic counts exceed original byte fields");
            free(graphics);
            ps2_graphic_table_release(table);
            return NULL;
        }
        graphic->frame_duration = source->frame_duration;
        graphic->speed_multiplier = source->speed_multiplier;
        graphic->replay_delay = source->replay_delay;
        graphic->frames = (uint8_t)source->frames;
        graphic->flags = source->flags;
        graphic->angles = (uint8_t)source->angles;
        graphic->mirror = source->mirror;
        graphic->layer = source->layer;
        graphic->delta_count = (uint8_t)source->serialized_delta_count;
        graphic->delta_capacity = source->serialized_delta_count;
        graphic->sound_id = source->sound_id;
        graphic->id = source->id;
        graphic->slp_id = source->slp_id;
        graphic->angle_sounds = source->angle_sounds;
        graphic->sound_capacity = source->angle_sounds != 0 ? source->angles : 0;
        if(graphic->delta_count != 0) {
            table->delta_buffers[i] = calloc(graphic->delta_count,
                                              sizeof(*table->delta_buffers[i]));
            table->delta_offset_buffers[i] =
                calloc(graphic->delta_count,
                       sizeof(*table->delta_offset_buffers[i]));
            if(table->delta_buffers[i] == NULL ||
               table->delta_offset_buffers[i] == NULL) {
                sprite_error("native graphic delta allocation failed");
                free(graphics);
                ps2_graphic_table_release(table);
                return NULL;
            }
            graphic->deltas = table->delta_buffers[i];
            graphic->delta_offsets = table->delta_offset_buffers[i];
        }
        if(graphic->sound_capacity != 0) {
            table->sound_buffers[i] = calloc(graphic->sound_capacity,
                                               sizeof(*table->sound_buffers[i]));
            if(table->sound_buffers[i] == NULL) {
                sprite_error("native graphic sound metadata allocation failed");
                free(graphics);
                ps2_graphic_table_release(table);
                return NULL;
            }
            graphic->sounds = table->sound_buffers[i];
        }
        table->by_id[i] = graphic;
    }
    free(graphics);
    if(genie_visit_graphics(buf, size, bind_graphic_metadata, table, NULL, NULL) != 0) {
        ps2_graphic_table_release(table);
        return NULL;
    }
    return table;
}

ps2_graphic_table_t *ps2_graphic_table_load_archive(void) {
    size_t size;
    uint8_t *buf = ps2_campaign_load_resource(GENIE_GRAPHICS_ENTRY, &size);
    ps2_graphic_table_t *table;
    if(buf == NULL)
        return NULL;
    table = ps2_graphic_table_load(buf, size);
    free(buf);
    return table;
}

const ps2_graphic_t *ps2_graphic_table_find(const ps2_graphic_table_t *table, int id) {
    if(table == NULL) {
        sprite_error("invalid native graphic table lookup");
        return NULL;
    }
    if(id < 0 || (unsigned)id >= GENIE_MAX_GRAPHICS)
        return NULL;
    return table->by_id[id];
}

const ps2_graphic_t *const *ps2_graphic_table_references(const ps2_graphic_table_t *table) {
    if(table == NULL) {
        sprite_error("invalid native graphic reference bank");
        return NULL;
    }
    return table->by_id;
}

int ps2_func_2634A0(const ps2_graphic_t *self) {
    if(self == NULL)
        return sprite_error("invalid func_2634A0 graphic");
    if(self->delta_count == 0 || self->deltas == NULL)
        return self->layer < 6;
    for(unsigned i = 0; i < self->delta_count; ++i) {
        if(i >= self->delta_capacity || self->deltas[i] == NULL)
            return sprite_error("invalid func_2634A0 delta");
        if(self->deltas[i]->layer < 6)
            return 1;
    }
    return 0;
}

int ps2_func_183740(const ps2_sprite_t *self) {
    if(self == NULL)
        return sprite_error("invalid func_183740 sprite");
    return self->graphic == NULL ? 0 : ps2_func_2634A0(self->graphic);
}

int ps2_func_262570(const ps2_graphic_t *self, int32_t direction, int32_t frame,
                    int32_t x, int32_t y, int32_t ground_x, int32_t ground_y,
                    uintptr_t render_argument, uint32_t draw_argument,
                    uint32_t minimum_layer, const ps2_graphic_draw_view_t *view) {
    if(self == NULL)
        return sprite_error("missing func_262570 graphic");
    if(direction >= self->angles)
        direction = 0;
    if(self->delta_count == 0 || self->deltas == NULL) {
        if(view == NULL || view->draw_frame == NULL)
            return sprite_error("missing func_262570 frame backend");
        if(view->draw_frame(view->context, self, direction, frame,
                             self->layer < 11 ? ground_x : x,
                             self->layer < 11 ? ground_y : y,
                             render_argument, draw_argument,
                             (uint8_t)minimum_layer) < 0)
            return sprite_error("func_262570 frame backend failed");
        return 1;
    }
    if(self->delta_count > self->delta_capacity || self->delta_offsets == NULL)
        return sprite_error("invalid func_262570 delta backing");
    for(unsigned i = 0; i < self->delta_count; ++i) {
        const ps2_graphic_delta_offset_t *offset = &self->delta_offsets[i];
        const ps2_graphic_t *delta;
        int32_t heading, dx, dy;
        if(offset->direction >= 0 && direction != offset->direction)
            continue;
        delta = self->deltas[i];
        if(delta == NULL || self->angles == 0)
            return sprite_error("invalid func_262570 delta graphic/angle divisor");
        heading = effect_signed_word((uint32_t)delta->angles * (uint32_t)direction);
        heading /= self->angles;
        dx = delta->layer < 11 ? ground_x : x;
        dy = delta->layer < 11 ? ground_y : y;
        dx = effect_signed_word((uint32_t)dx + (uint32_t)(int32_t)offset->x);
        dy = effect_signed_word((uint32_t)dy + (uint32_t)(int32_t)offset->y);
        if(view == NULL || view->draw_frame == NULL)
            return sprite_error("missing func_262570 frame backend");
        if(view->draw_frame(view->context, delta, heading, frame, dx, dy,
                             render_argument, draw_argument,
                             (uint8_t)minimum_layer) < 0)
            return sprite_error("func_262570 delta frame backend failed");
    }
    return self->delta_count;
}

int ps2_func_2621E0(const ps2_graphic_t *self, int32_t direction,
                   int32_t frame, ps2_graphic_frame_t *out) {
    uint32_t mapped_direction = (uint32_t)direction, index;
    int32_t mirror = 0;
    if(self == NULL || out == NULL)
        return sprite_error("invalid func_2621E0 graphic/output");
    if(self->mirror != 0 && self->angles == 2) {
        out->index = frame;
        out->mirror = direction;
        return 1;
    }
    if(self->mirror != 0) {
        uint32_t quarter = self->angles / 4u;
        if(direction > self->mirror || direction < (int32_t)quarter) {
            uint32_t half = self->angles / 2u;
            mapped_direction = direction > (int32_t)half
                ? half + self->angles - (uint32_t)direction
                : half - (uint32_t)direction;
            mirror = 1;
        }
        mapped_direction -= quarter;
    }
    index = mapped_direction * self->frames + (uint32_t)frame;
    memcpy(&out->index, &index, sizeof(index));
    out->mirror = mirror;
    return 1;
}

int ps2_func_183240(ps2_sprite_t *self, const ps2_graphic_t *graphic,
                    int32_t direction, const ps2_object_t *owner, int play_sound,
                    const ps2_graphic_sound_view_t *sounds) {
    if(self == NULL || graphic == NULL)
        return sprite_error("invalid func_183240 sprite/graphic");
    self->kind = 1;
    self->graphic = graphic;
    self->f04 = self->f06 = 0;
    self->frame = self->f0A = 0;
    if(play_sound != 0 && ps2_func_261ED0(graphic, sounds, 0, 1, direction, owner, 0, 0) < 0)
        return -1;
    return 1;
}

int ps2_func_183390(ps2_sprite_t *self, int32_t x, int32_t y) {
    uint16_t low_x = (uint16_t)x, low_y = (uint16_t)y;
    if(self == NULL)
        return sprite_error("invalid func_183390 sprite");
    memcpy(&self->f04, &low_x, sizeof(low_x));
    memcpy(&self->f06, &low_y, sizeof(low_y));
    return 1;
}

static int32_t sprite_draw_half(int32_t value) {
    uint16_t low = (uint16_t)value;
    int16_t result;
    memcpy(&result, &low, sizeof(result));
    return result;
}

static int sprite_draw_visible(const ps2_sprite_t *self,
                                const ps2_object_t *owner,
                                const ps2_sprite_draw_view_t *view) {
    int16_t world_player;
    int32_t owner_player;
    if(self->f0A == 0)
        return 1;
    if(owner == NULL)
        return 0;
    if(view == NULL || view->owner_view == NULL)
        return sprite_error("missing original sprite owner-view backend");
    if(view->owner_view(view->context, owner, &world_player, &owner_player) < 0)
        return sprite_error("sprite owner-view backend failed");
    return world_player == owner_player;
}

int ps2_func_183460(const ps2_sprite_t *self, int32_t direction,
                    int32_t x, int32_t y, int32_t ground_x, int32_t ground_y,
                    uintptr_t render_argument, uint32_t draw_argument,
                    const ps2_object_t *owner,
                    const ps2_sprite_draw_view_t *view) {
    int visible;
    if(self == NULL)
        return sprite_error("invalid func_183460 sprite");
    visible = sprite_draw_visible(self, owner, view);
    if(visible < 0)
        return -1;
    if(!visible || self->graphic == NULL)
        return 1;
    x = effect_signed_word((uint32_t)x + (uint32_t)(int32_t)self->f04);
    y = effect_signed_word((uint32_t)y + (uint32_t)(int32_t)self->f06);
    return ps2_func_262570(self->graphic, sprite_draw_half(direction), self->frame,
                           x, y, ground_x, ground_y, render_argument, draw_argument,
                           0, view != NULL ? view->graphics : NULL) < 0 ? -1 : 1;
}

int ps2_func_183CC0(ps2_animated_sprite_t *self, int32_t direction,
                    int32_t x, int32_t y, int32_t ground_x, int32_t ground_y,
                    uintptr_t render_argument, uint32_t draw_argument,
                    const ps2_object_t *owner,
                    const ps2_sprite_draw_view_t *view) {
    if(self == NULL)
        return sprite_error("invalid func_183CC0 animated sprite");
    if(self->base.graphic == NULL)
        return 1;
    if(ps2_func_183460(&self->base, direction, x, y, ground_x, ground_y,
                       render_argument, draw_argument, owner, view) < 0)
        return -1;
    if(self->f19 != 0 && !(view != NULL && view->preserve_pending_sound)) {
        if(view == NULL)
            return sprite_error("missing func_183CC0 sound queue state");
        if(view->queue_mask == 0 &&
           ps2_func_261ED0(self->base.graphic, view->sounds, self->f18,
                            self->base.frame, direction, owner, 0, 0) < 0)
            return -1;
        self->f19 = 0;
    }
    return 1;
}

int ps2_func_183610(const ps2_sprite_t *self, int32_t direction,
                    const ps2_object_t *owner, const ps2_graphic_sound_view_t *sounds) {
    if(self == NULL)
        return sprite_error("invalid func_183610 sprite");
    return self->graphic == NULL ? 1 :
        ps2_func_261ED0(self->graphic, sounds, 0, 1, direction, owner, 0, 0);
}

int ps2_func_183780(ps2_animated_sprite_t *self, const ps2_graphic_t *graphic) {
    if(self == NULL || graphic == NULL)
        return sprite_error("invalid func_183780 sprite/graphic");
    if(ps2_func_183240(&self->base, graphic, 0, NULL, 0, NULL) < 0)
        return -1;
    self->base.kind = 2;
    self->f14 = 0;
    self->f18 = 0;
    self->frame_duration = graphic->frame_duration;
    if(self->frame_duration < 0.001f)
        self->frame_duration = 0.001f;
    if((graphic->flags & 4u) != 0 && graphic->frame_duration <= 0.0f) {
        self->base.frame = (uint8_t)((graphic->frames * ps2_func_1AAB30()) / 32767);
        self->f18 = self->base.frame;
    }
    self->f10 = 0.0f;
    self->f19 = self->f1A = 0;
    self->f1B = 1;
    return 1;
}

static void sprite_set_duration(ps2_animated_sprite_t *self, float speed) {
    const ps2_graphic_t *graphic = self->base.graphic;
    if(graphic->speed_multiplier == 0.0f || speed == 0.0f) {
        self->frame_duration = graphic->frame_duration;
    } else {
        float scaled = graphic->frame_duration * graphic->speed_multiplier;
        self->frame_duration = scaled / speed;
    }
    if(self->frame_duration < 0.001f)
        self->frame_duration = 0.001f;
    memcpy(&self->f14, &speed, sizeof(speed));
}

int ps2_func_1839D0(ps2_animated_sprite_t *self, float elapsed, float speed) {
    const ps2_graphic_t *graphic;
    float previous_speed, quotient;
    uint16_t step_bits;
    int16_t steps;
    if(self == NULL)
        return sprite_error("invalid func_1839D0 sprite");
    self->f19 = self->f1A = 0;
    graphic = self->base.graphic;
    if(graphic == NULL || self->f1B == 0)
        return 1;
    if(self->base.frame >= graphic->frames)
        self->base.frame = (uint8_t)(graphic->frames - 1);
    if((graphic->flags & 1u) == 0)
        return 1;
    self->f10 += elapsed;
    memcpy(&previous_speed, &self->f14, sizeof(previous_speed));
    if(previous_speed != speed)
        sprite_set_duration(self, speed);
    if(self->f10 < self->frame_duration)
        return 1;
    self->f19 = 1;
    self->f18 = self->base.frame;
    if(self->frame_duration == 0.0f)
        return sprite_error("func_1839D0 zero frame interval");
    quotient = self->f10 / self->frame_duration;
    if(!(quotient >= -2147483648.0f && quotient < 2147483648.0f))
        return sprite_error("func_1839D0 float-to-word conversion outside native model");
    step_bits = (uint16_t)(int32_t)quotient;
    memcpy(&steps, &step_bits, sizeof(steps));
    /* Preserve separate float32 multiply/subtract operations, not an FMA. */
    volatile float consumed = (float)steps * self->frame_duration;
    self->f10 -= consumed;
    if(!(speed <= 0.0f) || graphic->speed_multiplier == 0.0f) {
        self->base.frame = (uint8_t)(self->base.frame + steps);
        if(self->base.frame >= graphic->frames)
            self->f1A = 1;
    }
    sprite_set_duration(self, speed);
    if(self->f1A != 0) {
        if(graphic->replay_delay <= 0.0f || self->f1B == 2) {
            self->f1B = 1;
        } else {
            volatile float overshoot = graphic->frame_duration *
                (float)((int32_t)self->base.frame - graphic->frames);
            self->frame_duration = graphic->replay_delay - overshoot;
            self->base.frame = (uint8_t)(graphic->frames - 1);
            self->f1B = 2;
            self->f1A = 0;
        }
    }
    if(graphic->frames == 0)
        return sprite_error("func_1839D0 zero-frame wrap would not terminate");
    while(self->base.frame >= graphic->frames)
        self->base.frame = (uint8_t)(self->base.frame - graphic->frames);
    if(self->f1A != 0 && (graphic->flags & 8u) != 0) {
        self->f1B = 0;
        self->base.frame = (uint8_t)(graphic->frames - 1);
    }
    return 1;
}

int ps2_func_1841B0(ps2_animated_sprite_pool_t *pool) {
    if(pool == NULL)
        return sprite_error("invalid func_1841B0 pool");
    for(unsigned i = 0; i < PS2_ANIMATED_SPRITE_COUNT; ++i)
        pool->sprites[i].base.active = 0;
    return 1;
}

ps2_animated_sprite_t *ps2_func_184210(ps2_animated_sprite_pool_t *pool,
                                     const ps2_graphic_t *graphic) {
    if(pool == NULL || graphic == NULL) {
        sprite_error("invalid func_184210 pool/graphic");
        return NULL;
    }
    for(unsigned i = 0; i < PS2_ANIMATED_SPRITE_COUNT; ++i) {
        ps2_animated_sprite_t *sprite = &pool->sprites[i];
        if(sprite->base.active != 0)
            continue;
        sprite->base.active = 1;
        ps2_func_183780(sprite, graphic);
        return sprite;
    }
    return NULL;
}

int ps2_func_184070(ps2_static_sprite_pool_t *pool) {
    if(pool == NULL)
        return sprite_error("invalid func_184070 static pool");
    for(unsigned i = 0; i < PS2_STATIC_SPRITE_COUNT; ++i)
        pool->sprites[i].active = 0;
    return 1;
}

ps2_sprite_t *ps2_func_1840D0(ps2_static_sprite_pool_t *pool, const ps2_graphic_t *graphic,
                              int32_t direction, const ps2_object_t *owner, int play_sound,
                              const ps2_graphic_sound_view_t *sounds) {
    if(pool == NULL || graphic == NULL) {
        sprite_error("invalid func_1840D0 pool/graphic");
        return NULL;
    }
    for(unsigned i = 0; i < PS2_STATIC_SPRITE_COUNT; ++i) {
        ps2_sprite_t *sprite = &pool->sprites[i];
        if(sprite->active != 0)
            continue;
        sprite->active = 1;
        if(ps2_func_183240(sprite, graphic, direction, owner, play_sound, sounds) < 0)
            return NULL;
        return sprite;
    }
    return NULL;
}

ps2_sprite_t *ps2_func_263450(const ps2_graphic_t *graphic, const ps2_object_t *owner,
                              int32_t direction, const ps2_sprite_creation_view_t *view) {
    ps2_sprite_t *sprite;
    if(graphic == NULL || view == NULL) {
        sprite_error("invalid func_263450 graphic/actual pools");
        return NULL;
    }
    if((graphic->flags & 1u) != 0) {
        ps2_animated_sprite_t *animated = ps2_func_184210(view->animated, graphic);
        sprite = animated != NULL ? &animated->base : NULL;
    } else {
        sprite = ps2_func_1840D0(view->statics, graphic, direction, owner, 1, view->sounds);
    }
    if(sprite == NULL)
        sprite_error("func_263450 sprite allocation/initialization failed");
    return sprite;
}

int ps2_func_183380(ps2_sprite_t *self) {
    if(self == NULL)
        return sprite_error("invalid func_183380 sprite");
    self->active = 0;
    return 1;
}

int ps2_func_183920(ps2_animated_sprite_t *self) {
    if(self == NULL)
        return sprite_error("invalid func_183920 sprite");
    return ps2_func_183380(&self->base);
}

static int sprite_node_belongs(const ps2_sprite_node_pool_t *pool,
                                const ps2_sprite_node_t *node) {
    uintptr_t base = (uintptr_t)pool->nodes, address = (uintptr_t)node;
    return address >= base && address - base < sizeof(pool->nodes) &&
           (address - base) % sizeof(*node) == 0;
}

int ps2_func_1829F0(const ps2_sprite_list_t *self,
                    const ps2_sprite_node_pool_t *pool, int32_t direction,
                    int32_t x, int32_t y, int32_t ground_x, int32_t ground_y,
                    uintptr_t render_argument, uint32_t draw_argument,
                    const ps2_sprite_draw_view_t *view) {
    unsigned visited = 0;
    int suppress = 0;
    uint8_t order = 0;
    if(self == NULL || (self->head != NULL && pool == NULL))
        return sprite_error("invalid func_1829F0 sprite list/pool");
    x = sprite_draw_half(x);
    y = sprite_draw_half(y);
    ground_x = sprite_draw_half(ground_x);
    ground_y = sprite_draw_half(ground_y);
    for(ps2_sprite_node_t *node = self->head; node != NULL; node = node->next) {
        int status;
        if(++visited > PS2_SPRITE_NODE_COUNT || !sprite_node_belongs(pool, node))
            return sprite_error("invalid func_1829F0 sprite node/chain");
        if(suppress && node->order == order)
            continue;
        suppress = 0;
        if(node->sprite == NULL)
            return sprite_error("missing func_1829F0 node sprite");
        if(node->animated)
            status = ps2_func_183CC0((ps2_animated_sprite_t *)node->sprite,
                                      direction, x, y, ground_x, ground_y,
                                      render_argument, draw_argument, self->owner, view);
        else
            status = ps2_func_183460(node->sprite, direction, x, y, ground_x, ground_y,
                                      render_argument, draw_argument, self->owner, view);
        if(status < 0)
            return -1;
        if((node->flags & 2u) != 0) {
            suppress = 1;
            order = node->order;
        }
    }
    return 1;
}

int ps2_func_183150(ps2_sprite_node_pool_t *pool) {
    if(pool == NULL)
        return sprite_error("invalid func_183150 node pool");
    memset(pool->nodes, 0, sizeof(pool->nodes));
    for(unsigned i = 0; i + 1 < PS2_SPRITE_NODE_COUNT; ++i)
        pool->nodes[i].next = &pool->nodes[i + 1];
    pool->free_head = &pool->nodes[0];
    return 1;
}

ps2_sprite_node_t *ps2_func_1831B0(ps2_sprite_node_pool_t *pool) {
    ps2_sprite_node_t *node;
    if(pool == NULL) {
        sprite_error("invalid func_1831B0 node pool");
        return NULL;
    }
    node = pool->free_head;
    if(node == NULL) {
        sprite_error("func_1831B0 sprite node pool exhausted");
        return NULL;
    }
    if(!sprite_node_belongs(pool, node)) {
        sprite_error("func_1831B0 free node outside pool");
        return NULL;
    }
    pool->free_head = node->next;
    return node;
}

int ps2_func_183210(ps2_sprite_node_pool_t *pool, ps2_sprite_node_t *node) {
    if(node == NULL)
        return 1;
    if(pool == NULL || !sprite_node_belongs(pool, node))
        return sprite_error("invalid func_183210 node pool/member");
    node->next = pool->free_head;
    pool->free_head = node;
    return 1;
}

ps2_sprite_list_t *ps2_func_1820D0(ps2_sprite_list_t *self, ps2_object_t *owner) {
    if(self == NULL) {
        sprite_error("invalid func_1820D0 list");
        return NULL;
    }
    self->head = NULL;
    self->owner = owner;
    return self;
}

static int sprite_list_release(ps2_sprite_list_t *self, ps2_sprite_node_pool_t *pool,
                                ps2_sprite_node_t *node) {
    int dirty = ps2_func_183740(node->sprite);
    if(dirty < 0)
        return -1;
    if(dirty && self->owner != NULL && ps2_func_26A460(self->owner) < 0)
        return -1;
    if(node->animated)
        ps2_func_183920((ps2_animated_sprite_t *)node->sprite);
    else
        ps2_func_183380(node->sprite);
    return ps2_func_183210(pool, node);
}

int ps2_func_182610(ps2_sprite_list_t *self, const ps2_sprite_creation_view_t *view,
                    const ps2_graphic_t *graphic, int32_t order,
                    int32_t x, int32_t y, int32_t direction) {
    ps2_sprite_node_t *node, **link;
    unsigned visited = 0;
    int dirty;
    if(graphic == NULL)
        return 1;
    if(self == NULL || view == NULL || view->nodes == NULL)
        return sprite_error("invalid func_182610 list/actual pools");
    dirty = ps2_func_2634A0(graphic);
    if(dirty < 0 || (dirty && self->owner != NULL && ps2_func_26A460(self->owner) < 0))
        return -1;
    for(node = self->head; node != NULL; node = node->next) {
        if(++visited > PS2_SPRITE_NODE_COUNT || !sprite_node_belongs(view->nodes, node) ||
           node->sprite == NULL)
            return sprite_error("invalid func_182610 list node/chain");
        if(node->sprite->graphic == graphic) {
            node->extra_refs = (uint8_t)(node->extra_refs + 1u);
            return 1;
        }
    }
    link = &self->head;
    while(*link != NULL && (*link)->order < (uint8_t)order)
        link = &(*link)->next;
    node = ps2_func_1831B0(view->nodes);
    if(node == NULL)
        return -1;
    node->sprite = ps2_func_263450(graphic, self->owner, direction, view);
    if(node->sprite == NULL) {
        if(ps2_func_183210(view->nodes, node) < 0)
            return -1;
        return -1;
    }
    node->animated = (graphic->flags & 1u) != 0;
    if(ps2_func_183390(node->sprite, x, y) < 0)
        return -1;
    node->order = (uint8_t)order;
    node->next = *link;
    node->flags = 0;
    *link = node;
    return 1;
}

int ps2_func_182E90(const ps2_sprite_list_t *self, const ps2_sprite_node_pool_t *pool,
                    int32_t direction, const ps2_graphic_sound_view_t *sounds) {
    unsigned visited = 0;
    if(self == NULL || pool == NULL)
        return sprite_error("invalid func_182E90 list/pool");
    for(const ps2_sprite_node_t *node = self->head; node != NULL; node = node->next) {
        if(++visited > PS2_SPRITE_NODE_COUNT || !sprite_node_belongs(pool, node) ||
           node->sprite == NULL)
            return sprite_error("invalid func_182E90 list node/chain");
        if(node->animated == 0 && ps2_func_183610(node->sprite, direction, self->owner, sounds) < 0)
            return -1;
    }
    return 1;
}

int ps2_func_1824A0(ps2_sprite_list_t *self, ps2_sprite_node_pool_t *pool) {
    ps2_sprite_node_t *node;
    unsigned visited = 0;
    if(self == NULL || pool == NULL)
        return sprite_error("invalid func_1824A0 list/pool");
    node = self->head;
    while(node != NULL) {
        ps2_sprite_node_t *next;
        if(++visited > PS2_SPRITE_NODE_COUNT || !sprite_node_belongs(pool, node) ||
           node->sprite == NULL)
            return sprite_error("invalid func_1824A0 list node/chain");
        next = node->next;
        if(sprite_list_release(self, pool, node) < 0)
            return -1;
        node = next;
    }
    self->head = NULL;
    return 1;
}

int ps2_func_1825D0(ps2_sprite_list_t *self, ps2_sprite_node_pool_t *pool,
                   ps2_sprite_node_t *head) {
    if(self == NULL || pool == NULL || (head != NULL && !sprite_node_belongs(pool, head)))
        return sprite_error("invalid func_1825D0 list/pool/head");
    if(ps2_func_1824A0(self, pool) < 0)
        return -1;
    self->head = head;
    return 1;
}

int ps2_func_1820F0(ps2_sprite_list_t *self, ps2_sprite_node_pool_t *pool, int32_t mode) {
    uint16_t half = (uint16_t)mode;
    int16_t signed_mode;
    if(self == NULL)
        return 1;
    if(ps2_func_1824A0(self, pool) < 0)
        return -1;
    self->head = NULL;
    self->owner = NULL;
    memcpy(&signed_mode, &half, sizeof(signed_mode));
    if(signed_mode > 0)
        free(self);
    return 1;
}

int ps2_func_182550(ps2_sprite_list_t *self, const ps2_sprite_creation_view_t *view,
                    ps2_sprite_node_t **copy) {
    ps2_sprite_node_t *head, *node;
    unsigned visited = 0;
    int result = 1;
    if(self == NULL || copy == NULL || copy == &self->head)
        return sprite_error("invalid func_182550 list/output");
    if(self->head != NULL && (view == NULL || view->nodes == NULL))
        return sprite_error("missing func_182550 actual sprite pools");
    head = self->head;
    self->head = NULL;
    for(node = head; node != NULL; node = node->next) {
        if(++visited > PS2_SPRITE_NODE_COUNT || !sprite_node_belongs(view->nodes, node) ||
           node->sprite == NULL) {
            result = sprite_error("invalid func_182550 source node/chain");
            break;
        }
        if(ps2_func_182610(self, view, node->sprite->graphic, node->order,
                           node->sprite->f04, node->sprite->f06, 0) < 0) {
            result = -1;
            break;
        }
    }
    *copy = self->head;
    self->head = head;
    return result;
}

int ps2_func_1835F0(const ps2_sprite_t *self) {
    return self == NULL ? sprite_error("missing func_1835F0 sprite") : self->frame;
}

int ps2_func_183F00(const ps2_animated_sprite_t *self) {
    if(self == NULL)
        return sprite_error("missing func_183F00 animated sprite");
    return ps2_func_1835F0(&self->base);
}

int ps2_func_183600(ps2_sprite_t *self, int32_t frame) {
    if(self == NULL)
        return sprite_error("missing func_183600 sprite");
    self->frame = (uint8_t)frame;
    return 1;
}

int ps2_func_183F10(ps2_animated_sprite_t *self, int32_t frame) {
    if(self == NULL)
        return sprite_error("missing func_183F10 animated sprite");
    if(ps2_func_183600(&self->base, frame) < 0)
        return -1;
    self->f18 = (uint8_t)frame;
    return 1;
}

int ps2_func_182D20(const ps2_sprite_list_t *self, const ps2_sprite_node_pool_t *pool,
                    const ps2_graphic_t *graphic) {
    unsigned visited = 0;
    if(self == NULL || (self->head != NULL && pool == NULL))
        return sprite_error("invalid func_182D20 list/pool");
    for(const ps2_sprite_node_t *node = self->head; node != NULL; node = node->next) {
        if(++visited > PS2_SPRITE_NODE_COUNT || !sprite_node_belongs(pool, node) ||
           node->sprite == NULL)
            return sprite_error("invalid func_182D20 node/chain");
        if(node->sprite->graphic == graphic)
            return node->animated ? ps2_func_183F00((const ps2_animated_sprite_t *)node->sprite)
                                  : ps2_func_1835F0(node->sprite);
    }
    return 0;
}

int ps2_func_182E00(ps2_sprite_list_t *self, const ps2_sprite_node_pool_t *pool,
                    const ps2_graphic_t *graphic, int32_t frame) {
    unsigned visited = 0;
    if(self == NULL || (self->head != NULL && pool == NULL))
        return sprite_error("invalid func_182E00 list/pool");
    for(ps2_sprite_node_t *node = self->head; node != NULL; node = node->next) {
        int result;
        if(++visited > PS2_SPRITE_NODE_COUNT || !sprite_node_belongs(pool, node) ||
           node->sprite == NULL)
            return sprite_error("invalid func_182E00 node/chain");
        if(node->sprite->graphic != graphic)
            continue;
        result = node->animated ? ps2_func_183F10((ps2_animated_sprite_t *)node->sprite, frame)
                                : ps2_func_183600(node->sprite, frame);
        if(result < 0)
            return -1;
    }
    return 1;
}

int ps2_func_1827B0(ps2_sprite_list_t *self, ps2_sprite_node_pool_t *pool,
                   const ps2_graphic_t *graphic) {
    ps2_sprite_node_t **link, *node;
    unsigned visited = 0;
    if(self == NULL || pool == NULL)
        return sprite_error("invalid func_1827B0 list/pool");
    link = &self->head;
    while((node = *link) != NULL) {
        if(++visited > PS2_SPRITE_NODE_COUNT || !sprite_node_belongs(pool, node) ||
           node->sprite == NULL)
            return sprite_error("invalid func_1827B0 list node/chain");
        if(node->sprite->graphic == graphic) {
            if(node->extra_refs != 0) {
                --node->extra_refs;
                return 1;
            }
            *link = node->next;
            return sprite_list_release(self, pool, node);
        }
        link = &node->next;
    }
    return 1;
}

int ps2_func_182890(ps2_sprite_list_t *self, ps2_sprite_node_pool_t *pool,
                   float elapsed, float speed) {
    ps2_sprite_node_t **link, *node;
    unsigned visited = 0;
    if(self == NULL || pool == NULL)
        return sprite_error("invalid func_182890 list/pool");
    link = &self->head;
    node = self->head;
    while(node != NULL) {
        ps2_sprite_node_t *next;
        ps2_animated_sprite_t *animated = NULL;
        if(++visited > PS2_SPRITE_NODE_COUNT || !sprite_node_belongs(pool, node) ||
           node->sprite == NULL)
            return sprite_error("invalid func_182890 list node/chain");
        next = node->next;
        /* Static 183450 is an actual no-op; static 183670 returns zero. */
        if(node->animated) {
            animated = (ps2_animated_sprite_t *)node->sprite;
            if(ps2_func_1839D0(animated, elapsed, speed) < 0)
                return -1;
        }
        if((node->flags & 1) != 0) {
            if(animated != NULL && animated->f1A != 0) {
                *link = node->next;
                if(sprite_list_release(self, pool, node) < 0)
                    return -1;
            }
            /* The original does not advance link for flag-1 survivors. */
        } else {
            link = &node->next;
        }
        node = next;
    }
    return 1;
}
