#include "ps2_live_ui_save.h"

#include "ps2_campaign_progress.h"
#include "ps2_live_world.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { HEADER_SIZE = 44, CRC_SIZE = 4, VERSION = 1, TEXT_CAP = 4096 };

_Static_assert(sizeof(float) == 4, "UI save requires binary32 floats");

static void put_u32(uint8_t *p, uint32_t n) {
    p[0] = (uint8_t)n;
    p[1] = (uint8_t)(n >> 8);
    p[2] = (uint8_t)(n >> 16);
    p[3] = (uint8_t)(n >> 24);
}

static uint32_t get_u32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int32_t get_i32(const uint8_t *p) {
    uint32_t bits = get_u32(p);
    int32_t value;
    memcpy(&value, &bits, sizeof value);
    return value;
}

static void put_float(uint8_t *p, float value) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof bits);
    put_u32(p, bits);
}

static float get_float(const uint8_t *p) {
    uint32_t bits = get_u32(p);
    float value;
    memcpy(&value, &bits, sizeof value);
    return value;
}

static const char *text_at(const ps2_live_world_t *w, unsigned index) {
    return index == 0 ? w->instruction_text :
           index == 3 ? w->chat_text : w->instruction_extra[index - 1];
}

static char *mutable_text_at(ps2_live_world_t *w, unsigned index) {
    return index == 0 ? w->instruction_text :
           index == 3 ? w->chat_text : w->instruction_extra[index - 1];
}

static int valid_world(const ps2_live_world_t *w) {
    return w != NULL && w->session != NULL && w->session->world != NULL &&
           w->session->campaign_resource >= 0 && w->session->scenario_index >= 0 &&
           w->map_copy.tiles != NULL && w->map_copy.width > 0 &&
           w->map_copy.height > 0 && w->map_copy.width <= 200 &&
           w->map_copy.height <= 200 &&
           w->map_copy.width == w->session->world->map.width &&
           w->map_copy.height == w->session->world->map.height &&
           w->message_start < PS2_LIVE_MESSAGE_CAPACITY &&
           w->message_count <= PS2_LIVE_MESSAGE_CAPACITY &&
           w->outcome >= -1 && w->outcome <= 1 &&
           w->has_pending_cam <= PS2_LIVE_CAM_GLIDES &&
           isfinite(w->pending_cam_x) && isfinite(w->pending_cam_y);
}

int ps2_live_ui_save(const ps2_live_world_t *w,
                     uint8_t **data, size_t *size) {
    uint8_t *out, *cursor;
    size_t bytes = HEADER_SIZE + CRC_SIZE;
    if(data == NULL || size == NULL || !valid_world(w))
        goto failed;
    for(unsigned i = 0; i < 4; ++i) {
        const char *text = text_at(w, i);
        const char *end = memchr(text, '\0', TEXT_CAP);
        if(end == NULL)
            goto failed;
        bytes += 4 + (size_t)(end - text) + 1;
    }
    for(unsigned i = 0; i < w->message_count; ++i) {
        const char *text = ps2_live_world_message(w, i);
        size_t length;
        if(text == NULL)
            goto failed;
        length = strnlen(text, TEXT_CAP);
        if(length == TEXT_CAP)
            goto failed;
        bytes += 4 + length + 1;
    }
    out = malloc(bytes);
    if(out == NULL)
        goto failed;
    memcpy(out, "A2UI", 4);
    put_u32(out + 4, VERSION);
    put_u32(out + 8, (uint32_t)w->session->campaign_resource);
    put_u32(out + 12, (uint32_t)w->session->scenario_index);
    put_u32(out + 16, (uint32_t)w->map_copy.width);
    put_u32(out + 20, (uint32_t)w->map_copy.height);
    put_u32(out + 24, w->message_count);
    put_u32(out + 28, (uint32_t)w->outcome);
    put_u32(out + 32, w->has_pending_cam != 0);
    put_float(out + 36, w->pending_cam_x);
    put_float(out + 40, w->pending_cam_y);
    cursor = out + HEADER_SIZE;
    for(unsigned i = 0; i < 4 + w->message_count; ++i) {
        const char *text = i < 4 ? text_at(w, i) :
                                       ps2_live_world_message(w, i - 4);
        size_t length = strlen(text) + 1;
        put_u32(cursor, (uint32_t)length);
        cursor += 4;
        memcpy(cursor, text, length);
        cursor += length;
    }
    put_u32(cursor, ps2_save_crc32(out, bytes - CRC_SIZE));
    *data = out;
    *size = bytes;
    return 0;
failed:
    fprintf(stderr, "ps2 live UI: cannot serialize texts and history\n");
    return -1;
}

int ps2_live_ui_restore(ps2_live_world_t *w,
                        const uint8_t *data, size_t size) {
    const uint8_t *cursor, *end, *texts[4];
    size_t lengths[4];
    char *messages[PS2_LIVE_MESSAGE_CAPACITY] = {0};
    unsigned count;
    int32_t outcome;
    float cam_x, cam_y;
    if(data == NULL || !valid_world(w) || size < HEADER_SIZE + 4 * 5 + CRC_SIZE ||
       memcmp(data, "A2UI", 4) != 0 || get_u32(data + 4) != VERSION ||
       get_u32(data + 8) != (uint32_t)w->session->campaign_resource ||
       get_u32(data + 12) != (uint32_t)w->session->scenario_index ||
       get_u32(data + 16) != (uint32_t)w->map_copy.width ||
       get_u32(data + 20) != (uint32_t)w->map_copy.height ||
       get_u32(data + 24) > PS2_LIVE_MESSAGE_CAPACITY ||
       get_u32(data + size - CRC_SIZE) != ps2_save_crc32(data, size - CRC_SIZE))
        goto failed;
    count = get_u32(data + 24);
    outcome = get_i32(data + 28);
    cam_x = get_float(data + 36);
    cam_y = get_float(data + 40);
    if(outcome < -1 || outcome > 1 || get_u32(data + 32) > 1 ||
       !isfinite(cam_x) || !isfinite(cam_y))
        goto failed;
    cursor = data + HEADER_SIZE;
    end = data + size - CRC_SIZE;
    for(unsigned i = 0; i < 4 + count; ++i) {
        size_t length;
        if((size_t)(end - cursor) < 4)
            goto failed;
        length = get_u32(cursor);
        cursor += 4;
        if(length < 1 || length > TEXT_CAP || length > (size_t)(end - cursor) ||
           cursor[length - 1] != '\0' ||
           memchr(cursor, '\0', length - 1) != NULL)
            goto failed;
        if(i < 4) {
            texts[i] = cursor;
            lengths[i] = length;
        } else {
            messages[i - 4] = malloc(length);
            if(messages[i - 4] == NULL)
                goto failed;
            memcpy(messages[i - 4], cursor, length);
        }
        cursor += length;
    }
    if(cursor != end)
        goto failed;
    for(unsigned i = 0; i < 4; ++i)
        memcpy(mutable_text_at(w, i), texts[i], lengths[i]);
    for(unsigned i = 0; i < PS2_LIVE_MESSAGE_CAPACITY; ++i) {
        free(w->messages[i]);
        w->messages[i] = messages[i];
    }
    w->message_start = 0;
    w->message_count = count;
    w->outcome = outcome;
    w->has_pending_cam = (uint8_t)get_u32(data + 32);
    w->pending_cam_x = cam_x;
    w->pending_cam_y = cam_y;
    return 0;
failed:
    for(unsigned i = 0; i < PS2_LIVE_MESSAGE_CAPACITY; ++i)
        free(messages[i]);
    fprintf(stderr, "ps2 live UI: invalid, incompatible or unallocatable UI save\n");
    return -1;
}
