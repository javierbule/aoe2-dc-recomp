#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "ps2_campaign_progress.h"
#include "ps2_player_profile.h"

typedef struct {
    uint8_t data[2][PS2_PLAYER_PROFILE_FILE_MAX];
    size_t size[2];
    int fail_write, truncate_read;
} profile_storage_t;

static int read_profile(void *context, int slot, uint8_t *out,
                         size_t capacity, size_t *size) {
    profile_storage_t *storage = context;
    if(storage->size[slot] == 0)
        return 0;
    assert(storage->size[slot] <= capacity);
    *size = storage->size[slot] - (storage->truncate_read != 0);
    memcpy(out, storage->data[slot], *size);
    return 1;
}

static int write_profile(void *context, int slot, const uint8_t *data, size_t size) {
    profile_storage_t *storage = context;
    if(storage->fail_write)
        return -1;
    memcpy(storage->data[slot], data, size);
    storage->size[slot] = size;
    return 0;
}

static void check_player_profiles(void) {
    static ps2_player_profiles_t input, output, previous;
    static profile_storage_t storage;
    static uint8_t encoded[PS2_PLAYER_PROFILE_FILE_MAX];
    ps2_player_profiles_io_t io = {&storage, read_profile, write_profile};
    size_t size = 99;
    int slot = -1, recovered = -1;

    assert(ps2_player_profiles_load(&output, &slot, &recovered, &io) == 0);
    assert(slot == -1 && recovered == 0);
    assert(ps2_player_profile_init(&input.profiles[0], "Wallace") == 0);
    assert(ps2_player_profile_init(&input.profiles[1], "Andr\xe9") == 0);
    input.count = 2;
    input.profiles[0].progress.unlocked[4] = 3;
    input.profiles[0].progress.status[4][2] = 1;
    input.profiles[1].music_attenuation = 21;
    input.profiles[1].speed = -1;
    input.profiles[1].screen_x = -32;
    input.profiles[0].screen_y = 32;
    assert(ps2_player_profiles_commit(&input, &slot, &io) == 0);
    assert(slot == 0 && input.generation == 1);
    assert(ps2_player_profiles_load(&output, &slot, &recovered, &io) == 1);
    assert(memcmp(&input, &output, sizeof input) == 0);
    assert(output.profiles[1].progress.unlocked[4] == 0);

    input.profiles[1].progress.status[0][0] = 1;
    assert(ps2_player_profiles_commit(&input, &slot, &io) == 0);
    assert(slot == 1 && input.generation == 2);
    storage.data[1][30] ^= 1;
    assert(ps2_player_profiles_load(&output, &slot, &recovered, &io) == 1);
    assert(slot == 0 && recovered == 1 && output.generation == 1);
    assert(output.profiles[1].progress.status[0][0] == 2);
    storage.data[1][30] ^= 1;

    previous = input;
    slot = 1;
    storage.fail_write = 1;
    assert(ps2_player_profiles_commit(&input, &slot, &io) == -1);
    assert(slot == 1 && memcmp(&input, &previous, sizeof input) == 0);
    storage.fail_write = 0;
    storage.truncate_read = 1;
    assert(ps2_player_profiles_commit(&input, &slot, &io) == -1);
    assert(slot == 1 && memcmp(&input, &previous, sizeof input) == 0);
    storage.truncate_read = 0;

    input.generation = UINT32_MAX;
    assert(ps2_player_profiles_encode(&input, storage.data[1],
                                      sizeof storage.data[1], &storage.size[1]) == 0);
    assert(ps2_player_profiles_commit(&input, &slot, &io) == 0);
    assert(input.generation == 0 && slot == 0);
    assert(ps2_player_profiles_load(&output, &slot, &recovered, &io) == 1);
    assert(output.generation == 0 && slot == 0);

    for(unsigned version = 1; version < 3; ++version) {
        /* version 2 had no random game, and 1 no speed nor place of the screen */
        const size_t OLD = PS2_PLAYER_PROFILE_RECORD_SIZE - PS2_PLAYER_SETUP_SIZE -
                           (version == 1 ? 3 : 0);
        uint32_t crc;
        assert(ps2_player_profiles_encode(&input, encoded, sizeof encoded, &size) == 0);
        encoded[4] = (uint8_t)version;
        memmove(encoded + 16 + OLD, encoded + 16 + PS2_PLAYER_PROFILE_RECORD_SIZE, OLD);
        size = 16 + 2 * OLD + 4;
        crc = ps2_save_crc32(encoded, size - 4);
        for(unsigned i = 0; i < 4; ++i)
            encoded[size - 4 + i] = (uint8_t)(crc >> (i * 8));
        assert(ps2_player_profiles_decode(encoded, size, &output) == 0);
        previous = input;
        if(version == 1) {
            previous.profiles[1].speed = previous.profiles[1].screen_x = 0;
            previous.profiles[0].screen_y = 0;
        }
        assert(memcmp(&output, &previous, sizeof output) == 0);
    }
    { /* the resolution: a file without it stays as it was, of version 3 or 4 */
        size_t plain;
        assert(ps2_player_profiles_encode(&input, encoded, sizeof encoded, &plain) == 0);
        assert(encoded[4] == 3);
        input.video = 3;
        for(int hotkeys = 0; hotkeys < 2; ++hotkeys) {
            input.profiles[1].hotkeys[2][0] = hotkeys ? 'J' : 0;
            input.profiles[1].hotkeys[2][1] = hotkeys ? PS2_HOTKEY_CHANGED | 1 : 0;
            assert(ps2_player_profiles_encode(&input, encoded, sizeof encoded, &size) == 0);
            assert(encoded[4] == 5 && size == plain + 4 + 4 * (size_t)hotkeys);
            assert(ps2_player_profiles_decode(encoded, size, &output) == 0);
            assert(output.video == 3 && memcmp(&output, &input, sizeof input) == 0);
        }
        input.video = 0;
        assert(ps2_player_profiles_encode(&input, encoded, sizeof encoded, &size) == 0);
        assert(encoded[4] == 4 && ps2_player_profiles_decode(encoded, size, &output) == 0);
        assert(memcmp(&output, &input, sizeof input) == 0);
        input.profiles[1].hotkeys[2][0] = input.profiles[1].hotkeys[2][1] = 0;
    }
    input.generation = 7;
    assert(ps2_player_profiles_encode(&input, encoded, sizeof encoded, &size) == 0);
    previous = output;
    encoded[25] ^= 1;
    assert(ps2_player_profiles_decode(encoded, size, &output) == -1);
    assert(memcmp(&output, &previous, sizeof output) == 0);
    encoded[25] ^= 1;
    assert(ps2_player_profiles_decode(encoded, size - 1, &output) == -1);
    assert(ps2_player_profiles_decode(encoded, size + 1, &output) == -1);
    assert(memcmp(&output, &previous, sizeof output) == 0);

    memset(encoded + 16, 'X', PS2_PLAYER_NAME_CAPACITY);
    uint32_t crc = ps2_save_crc32(encoded, size - 4);
    for(unsigned i = 0; i < 4; ++i)
        encoded[size - 4 + i] = (uint8_t)(crc >> (i * 8));
    assert(ps2_player_profiles_decode(encoded, size, &output) == -1);
    assert(memcmp(&output, &previous, sizeof output) == 0);
    input.profiles[1].scroll_delay = 9;
    assert(ps2_player_profiles_encode(&input, encoded, sizeof encoded, &size) == -1);
    input.profiles[1].scroll_delay = 60;
    input.count = PS2_PLAYER_PROFILE_LIMIT + 1;
    assert(ps2_player_profiles_encode(&input, encoded, sizeof encoded, &size) == -1);
    input.count = PS2_PLAYER_PROFILE_LIMIT;
    for(unsigned i = 2; i < input.count; ++i) {
        char name[16];
        snprintf(name, sizeof name, "Player%u", i);
        assert(ps2_player_profile_init(&input.profiles[i], name) == 0);
    }
    assert(ps2_player_profiles_encode(&input, encoded, sizeof encoded, &size) == 0);
    assert(size == ps2_player_profiles_save_size(&input) && size <= sizeof encoded);
    assert(ps2_player_profiles_decode(encoded, size, &output) == 0);
    assert(output.count == 100 && strcmp(output.profiles[99].name, "Player99") == 0);
    /* 343F90: the settings of a game of two, with hotkeys before and after. */
    assert(encoded[4] < 5);
    input.count = 3;
    input.profiles[1].net = (ps2_player_setup_t){.map = 11, .size = 144, .players = 3, .difficulty = 1,
        .population = 200, .victory = 8, .time = 300, .score = 65000, .lock_teams = 1};
    input.profiles[2].net = input.profiles[1].net;
    input.profiles[2].net.map = 14;
    input.profiles[2].hotkeys[3][0] = 65;
    input.profiles[2].hotkeys[3][1] = PS2_HOTKEY_CHANGED | 1;
    assert(ps2_player_profiles_encode(&input, encoded, sizeof encoded, &size) == 0);
    assert(encoded[4] == 5 && size == ps2_player_profiles_save_size(&input));
    assert(ps2_player_profiles_decode(encoded, size, &output) == 0);
    assert(memcmp(output.profiles, input.profiles, 3 * sizeof *input.profiles) == 0);
    /* Anything else in their place is refused, with a good sum. */
    for(size_t at = size - 4 - 4 * PS2_PLAYER_NET_ENTRIES; at < size - 4; ++at)
        for(int bit = 0; bit < 8; ++bit) {
            const uint8_t was = encoded[at];
            uint32_t crc;
            encoded[at] ^= (uint8_t)(1 << bit);
            crc = ps2_save_crc32(encoded, size - 4);
            for(unsigned i = 0; i < 4; ++i)
                encoded[size - 4 + i] = (uint8_t)(crc >> (i * 8));
            if(ps2_player_profiles_decode(encoded, size, &output) == 0)
                assert((at - (size - 4)) % 4 >= 2 && output.profiles[2].net.players >= 2 &&
                       output.profiles[2].net.players <= 4);
            encoded[at] = was;
        }
    input.profiles[1].net.players = 5;
    assert(ps2_player_profiles_encode(&input, encoded, sizeof encoded, &size) == -1);
    assert(ps2_player_profile_init(&input.profiles[0], "") == -1);
    assert(ps2_player_profile_init(&input.profiles[0], "bad\nname") == -1);
}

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
    check_player_profiles();
    puts("ps2_campaign_progress: OK");
    return 0;
}
