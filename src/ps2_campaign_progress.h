#ifndef AOE2DC_PS2_CAMPAIGN_PROGRESS_H
#define AOE2DC_PS2_CAMPAIGN_PROGRESS_H

#include <stddef.h>
#include <stdint.h>

#include "ps2_campaign.h"

enum {
    PS2_CAMPAIGN_PROGRESS_SIZE =
        12 + PS2_CAMPAIGN_COUNT * (1 + PS2_CAMPAIGN_MAX_STATUS) + 4
};

typedef struct {
    uint32_t generation;
    uint8_t unlocked[PS2_CAMPAIGN_COUNT];
    uint8_t status[PS2_CAMPAIGN_COUNT][PS2_CAMPAIGN_MAX_STATUS];
} ps2_campaign_progress_t;

int ps2_campaign_progress_encode(const ps2_campaign_progress_t *progress,
                                 uint8_t *out, size_t out_size);
int ps2_campaign_progress_decode(const uint8_t *data, size_t data_size,
                                 ps2_campaign_progress_t *progress);
int ps2_campaign_progress_generation_is_newer(uint32_t candidate,
                                               uint32_t current);
/* Shared save-block CRC-32 (IEEE, initialized and finalized with all bits set). */
uint32_t ps2_save_crc32(const uint8_t *data, size_t size);

#endif
