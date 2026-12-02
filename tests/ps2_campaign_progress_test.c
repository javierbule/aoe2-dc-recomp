#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "ps2_campaign_progress.h"

int main(void) {
    ps2_campaign_progress_t input = {0}, output = {0};
    uint8_t encoded[PS2_CAMPAIGN_PROGRESS_SIZE];

    input.generation = 17;
    input.unlocked[0] = 2;
    input.status[0][0] = 1;
    input.status[0][1] = 1;
    input.status[0][2] = 2;
    input.unlocked[4] = 6;
    input.status[4][6] = 1;

    assert(ps2_campaign_progress_encode(&input, encoded, sizeof(encoded)) == 0);
    assert(ps2_campaign_progress_decode(encoded, sizeof(encoded), &output) == 0);
    assert(input.generation == output.generation);
    assert(memcmp(input.unlocked, output.unlocked, sizeof(input.unlocked)) == 0);
    assert(memcmp(input.status, output.status, sizeof(input.status)) == 0);

    encoded[10] ^= 1;
    assert(ps2_campaign_progress_decode(encoded, sizeof(encoded), &output) == -1);
    encoded[10] ^= 1;
    assert(ps2_campaign_progress_decode(encoded, sizeof(encoded) - 1, &output) == -1);
    assert(ps2_campaign_progress_decode(encoded, sizeof(encoded) + 1, &output) == -1);

    input.unlocked[0] = PS2_CAMPAIGN_MAX_STATUS;
    assert(ps2_campaign_progress_encode(&input, encoded, sizeof(encoded)) == -1);
    input.unlocked[0] = 0;
    input.status[0][0] = 3;
    assert(ps2_campaign_progress_encode(&input, encoded, sizeof(encoded)) == -1);
    assert(ps2_campaign_progress_generation_is_newer(1, UINT32_MAX));
    assert(!ps2_campaign_progress_generation_is_newer(UINT32_MAX, 1));
    assert(!ps2_campaign_progress_generation_is_newer(7, 7));
    assert(!ps2_campaign_progress_generation_is_newer(UINT32_C(0x80000000), 0));
    puts("ps2_campaign_progress: OK");
    return 0;
}
