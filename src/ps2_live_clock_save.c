#include "ps2_live_clock_save.h"

#include "ps2_campaign_progress.h"
#include "ps2_live_world.h"
#include "ps2_random.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { HEADER_SIZE = 28, CLOCK_WORDS = 9, CRC_SIZE = 4, VERSION = 1 };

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

static int valid_world(const ps2_live_world_t *w, size_t *players) {
    if(w == NULL || w->session == NULL || w->session->world == NULL ||
       w->session->campaign_resource < 0 || w->session->scenario_index < 0 ||
       w->map_copy.tiles == NULL || w->map_copy.width <= 0 ||
       w->map_copy.height <= 0 || w->map_copy.width > 200 ||
       w->map_copy.height > 200 ||
       w->map_copy.width != w->session->world->map.width ||
       w->map_copy.height != w->session->world->map.height ||
       w->registry.player_count == 0 ||
       w->registry.player_count > PS2_SCN_MAX_PLAYERS ||
       w->registry.player_count != (size_t)w->session->world->player_count ||
       w->registry.ai_active_player < 0 ||
       (size_t)w->registry.ai_active_player >= w->registry.player_count ||
       w->trigger_accum_ms > 1000u ||
       w->ai_scan_accum_ms >= 500u ||
       w->sound_view.world_random > 0x7fffu ||
       w->registry.step_ms < 0 || w->registry.step_ms > 100)
        return 0;
    *players = w->registry.player_count;
    return 1;
}

int ps2_live_clock_save(const ps2_live_world_t *w,
                        uint8_t **data, size_t *size) {
    uint8_t *out;
    size_t players, bytes;
    if(data == NULL || size == NULL || !valid_world(w, &players))
        goto failed;
    bytes = HEADER_SIZE + (CLOCK_WORDS + players) * 4 + CRC_SIZE;
    out = calloc(bytes, 1);
    if(out == NULL)
        goto failed;
    memcpy(out, "A2CK", 4);
    put_u32(out + 4, VERSION);
    put_u32(out + 8, (uint32_t)w->session->campaign_resource);
    put_u32(out + 12, (uint32_t)w->session->scenario_index);
    put_u32(out + 16, (uint32_t)w->map_copy.width);
    put_u32(out + 20, (uint32_t)w->map_copy.height);
    put_u32(out + 24, (uint32_t)players);
    put_u32(out + 28, w->world_time_ms);
    put_u32(out + 32, w->tick_count);
    put_u32(out + 36, w->trigger_accum_ms);
    put_u32(out + 40, w->ai_scan_accum_ms);
    put_u32(out + 44, w->instruction_timer_ms);
    put_u32(out + 48, w->sound_view.world_random);
    put_u32(out + 52, ps2_random_get_state());
    put_u32(out + 56, (uint32_t)w->registry.ai_active_player);
    put_u32(out + 60, (uint32_t)w->registry.step_ms);
    for(size_t p = 0; p < players; ++p)
        put_u32(out + 64 + p * 4, w->registry.ai_player_time[p]);
    put_u32(out + bytes - CRC_SIZE, ps2_save_crc32(out, bytes - CRC_SIZE));
    *data = out;
    *size = bytes;
    return 0;
failed:
    fprintf(stderr, "ps2 live clock: cannot serialize world clocks and RNG\n");
    return -1;
}

int ps2_live_clock_restore(ps2_live_world_t *w,
                           const uint8_t *data, size_t size) {
    size_t players, bytes;
    if(data == NULL || !valid_world(w, &players))
        goto failed;
    bytes = HEADER_SIZE + (CLOCK_WORDS + players) * 4 + CRC_SIZE;
    if(size != bytes || memcmp(data, "A2CK", 4) != 0 ||
       get_u32(data + 4) != VERSION ||
       get_u32(data + 8) != (uint32_t)w->session->campaign_resource ||
       get_u32(data + 12) != (uint32_t)w->session->scenario_index ||
       get_u32(data + 16) != (uint32_t)w->map_copy.width ||
       get_u32(data + 20) != (uint32_t)w->map_copy.height ||
       get_u32(data + 24) != players ||
       get_u32(data + bytes - CRC_SIZE) != ps2_save_crc32(data, bytes - CRC_SIZE) ||
       get_u32(data + 36) > 250u ||
       get_u32(data + 40) >= 500u ||
       get_u32(data + 48) > 0x7fffu ||
       get_u32(data + 56) >= players ||
       get_u32(data + 60) > 100u)
        goto failed;
    w->world_time_ms = get_u32(data + 28);
    w->tick_count = get_u32(data + 32);
    w->trigger_accum_ms = get_u32(data + 36);
    w->ai_scan_accum_ms = get_u32(data + 40);
    w->instruction_timer_ms = get_u32(data + 44);
    w->sound_view.world_random = get_u32(data + 48);
    w->registry.ai_active_player = (int32_t)get_u32(data + 56);
    w->registry.step_ms = (int16_t)get_u32(data + 60);
    for(size_t p = 0; p < players; ++p)
        w->registry.ai_player_time[p] = get_u32(data + 64 + p * 4);
    w->registry.timestamp = w->world_time_ms;
    w->derived_motion_view.world_timestamp = w->world_time_ms;
    w->effect_world_view.timestamp = w->world_time_ms;
    w->effect_emission_view.game_world_random = w->sound_view.world_random;
    ps2_func_119858(get_u32(data + 52));
    return 0;
failed:
    fprintf(stderr, "ps2 live clock: invalid or incompatible clock save\n");
    return -1;
}
