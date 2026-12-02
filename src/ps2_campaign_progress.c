#include "ps2_campaign_progress.h"

#include <string.h>

enum {
    PROGRESS_HEADER_SIZE = 12,
    PROGRESS_RECORD_SIZE = 1 + PS2_CAMPAIGN_MAX_STATUS,
    PROGRESS_CRC_OFFSET =
        PROGRESS_HEADER_SIZE + PS2_CAMPAIGN_COUNT * PROGRESS_RECORD_SIZE
};

static void put_u16le(uint8_t *out, uint16_t value) {
    out[0] = (uint8_t)value;
    out[1] = (uint8_t)(value >> 8);
}

static void put_u32le(uint8_t *out, uint32_t value) {
    out[0] = (uint8_t)value;
    out[1] = (uint8_t)(value >> 8);
    out[2] = (uint8_t)(value >> 16);
    out[3] = (uint8_t)(value >> 24);
}

static uint16_t get_u16le(const uint8_t *data) {
    return (uint16_t)data[0] | ((uint16_t)data[1] << 8);
}

static uint32_t get_u32le(const uint8_t *data) {
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8) |
           ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
}

static uint32_t progress_crc32(const uint8_t *data, size_t size) {
    uint32_t crc = UINT32_MAX;
    size_t i;
    for(i = 0; i < size; ++i) {
        unsigned bit;
        crc ^= data[i];
        for(bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (UINT32_C(0xedb88320) & (0u - (crc & 1u)));
    }
    return ~crc;
}

int ps2_campaign_progress_generation_is_newer(uint32_t candidate,
                                               uint32_t current) {
    uint32_t difference = candidate - current;
    return difference != 0 && difference < UINT32_C(0x80000000);
}

static int progress_is_valid(const ps2_campaign_progress_t *progress) {
    unsigned campaign, mission;
    if(progress == NULL)
        return 0;
    for(campaign = 0; campaign < PS2_CAMPAIGN_COUNT; ++campaign) {
        if(progress->unlocked[campaign] >= PS2_CAMPAIGN_MAX_STATUS)
            return 0;
        for(mission = 0; mission < PS2_CAMPAIGN_MAX_STATUS; ++mission)
            if(progress->status[campaign][mission] > 2)
                return 0;
    }
    return 1;
}

int ps2_campaign_progress_encode(const ps2_campaign_progress_t *progress,
                                 uint8_t *out, size_t out_size) {
    unsigned campaign;
    if(out == NULL || out_size < PS2_CAMPAIGN_PROGRESS_SIZE ||
       !progress_is_valid(progress))
        return -1;
    memcpy(out, "A2DC", 4);
    put_u16le(out + 4, 1);
    put_u16le(out + 6, PS2_CAMPAIGN_PROGRESS_SIZE);
    put_u32le(out + 8, progress->generation);
    for(campaign = 0; campaign < PS2_CAMPAIGN_COUNT; ++campaign) {
        size_t offset = PROGRESS_HEADER_SIZE + campaign * PROGRESS_RECORD_SIZE;
        out[offset] = progress->unlocked[campaign];
        memcpy(out + offset + 1, progress->status[campaign],
               PS2_CAMPAIGN_MAX_STATUS);
    }
    put_u32le(out + PROGRESS_CRC_OFFSET,
              progress_crc32(out, PROGRESS_CRC_OFFSET));
    return 0;
}

int ps2_campaign_progress_decode(const uint8_t *data, size_t data_size,
                                 ps2_campaign_progress_t *progress) {
    ps2_campaign_progress_t parsed;
    unsigned campaign;
    if(data == NULL || progress == NULL ||
       data_size != PS2_CAMPAIGN_PROGRESS_SIZE ||
       memcmp(data, "A2DC", 4) != 0 || get_u16le(data + 4) != 1 ||
       get_u16le(data + 6) != PS2_CAMPAIGN_PROGRESS_SIZE ||
       get_u32le(data + PROGRESS_CRC_OFFSET) !=
           progress_crc32(data, PROGRESS_CRC_OFFSET))
        return -1;
    parsed.generation = get_u32le(data + 8);
    for(campaign = 0; campaign < PS2_CAMPAIGN_COUNT; ++campaign) {
        size_t offset = PROGRESS_HEADER_SIZE + campaign * PROGRESS_RECORD_SIZE;
        parsed.unlocked[campaign] = data[offset];
        memcpy(parsed.status[campaign], data + offset + 1,
               PS2_CAMPAIGN_MAX_STATUS);
    }
    if(!progress_is_valid(&parsed))
        return -1;
    *progress = parsed;
    return 0;
}
