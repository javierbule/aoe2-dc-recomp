#include "ps2_player_profile.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int profile_error(const char *message) {
    fprintf(stderr, "player profile: %s\n", message);
    return -1;
}

static uint32_t read32(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
           (uint32_t)p[3] << 24;
}

static void write32(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

int ps2_player_profile_name_valid(const char *name) {
    unsigned i;
    if(name == NULL || name[0] == '\0')
        return 0;
    for(i = 0; i < PS2_PLAYER_NAME_CAPACITY; ++i) {
        unsigned char c = (unsigned char)name[i];
        if(c == 0)
            return 1;
        if(c < 0x20 || c == 0x7f)
            return 0;
    }
    return 0;
}

int ps2_player_profile_init(ps2_player_profile_t *profile, const char *name) {
    if(profile == NULL || !ps2_player_profile_name_valid(name))
        return profile_error("invalid new player name");
    memset(profile, 0, sizeof(*profile));
    memcpy(profile->name, name, strlen(name) + 1);
    profile->sound_attenuation = 15;
    profile->music_attenuation = 0;
    profile->stereo = profile->taunts = 1;
    profile->scroll_delay = 60;
    for(unsigned i = 0; i < PS2_CAMPAIGN_COUNT; ++i)
        profile->progress.status[i][0] = 2;
    return 0;
}

size_t ps2_player_profiles_save_size(unsigned count) {
    return count <= PS2_PLAYER_PROFILE_LIMIT
        ? 16 + count * PS2_PLAYER_PROFILE_RECORD_SIZE + 4 : 0;
}

static int profile_valid(const ps2_player_profile_t *p) {
    if(!ps2_player_profile_name_valid(p->name) ||
       p->sound_attenuation > 50 || p->music_attenuation > 50 ||
       p->stereo > 1 || p->taunts > 1 ||
       p->scroll_delay < 10 || p->scroll_delay > 110 ||
       p->speed < -1 || p->speed > 1 || p->screen_x < -32 || p->screen_x > 32 ||
       p->screen_y < -32 || p->screen_y > 32)
        return 0;
    for(unsigned c = 0; c < PS2_CAMPAIGN_COUNT; ++c) {
        if(p->progress.unlocked[c] >= PS2_CAMPAIGN_MAX_STATUS)
            return 0;
        for(unsigned s = 0; s < PS2_CAMPAIGN_MAX_STATUS; ++s)
            if(p->progress.status[c][s] > 2)
                return 0;
    }
    return 1;
}

int ps2_player_profiles_encode(const ps2_player_profiles_t *profiles,
                               uint8_t *out, size_t capacity, size_t *written) {
    size_t size = profiles == NULL ? 0 : ps2_player_profiles_save_size(profiles->count);
    if(size == 0 || out == NULL || written == NULL || capacity < size)
        return profile_error("invalid save buffer or profile count");
    for(unsigned i = 0; i < profiles->count; ++i)
        if(!profile_valid(&profiles->profiles[i]))
            return profile_error("refusing invalid profile data");
    memset(out, 0, size);
    memcpy(out, "A2PF", 4);
    write32(out + 4, 2);
    write32(out + 8, profiles->generation);
    write32(out + 12, profiles->count);
    for(unsigned i = 0; i < profiles->count; ++i) {
        const ps2_player_profile_t *p = &profiles->profiles[i];
        uint8_t *r = out + 16 + i * PS2_PLAYER_PROFILE_RECORD_SIZE;
        memcpy(r, p->name, strlen(p->name) + 1);
        r[16] = p->sound_attenuation;
        r[17] = p->music_attenuation;
        r[18] = p->stereo;
        r[19] = p->scroll_delay;
        r[20] = p->taunts;
        for(unsigned c = 0; c < PS2_CAMPAIGN_COUNT; ++c) {
            size_t pos = 21 + c * (1 + PS2_CAMPAIGN_MAX_STATUS);
            r[pos] = p->progress.unlocked[c];
            memcpy(r + pos + 1, p->progress.status[c], PS2_CAMPAIGN_MAX_STATUS);
        }
        r += PS2_PLAYER_PROFILE_RECORD_SIZE - 3;
        r[0] = (uint8_t)p->speed;
        r[1] = (uint8_t)p->screen_x;
        r[2] = (uint8_t)p->screen_y;
    }
    write32(out + size - 4, ps2_save_crc32(out, size - 4));
    *written = size;
    return 0;
}

int ps2_player_profiles_decode(const uint8_t *data, size_t size,
                               ps2_player_profiles_t *profiles) {
    ps2_player_profiles_t *parsed;
    unsigned count, version, record = PS2_PLAYER_PROFILE_RECORD_SIZE;
    if(data == NULL || profiles == NULL || size < 20 || memcmp(data, "A2PF", 4) != 0 ||
       (version = read32(data + 4)) < 1 || version > 2)
        return profile_error("invalid profile save header");
    count = read32(data + 12);
    if(version == 1) /* had no speed nor screen position */
        record -= 3;
    if(count > PS2_PLAYER_PROFILE_LIMIT || 16 + count * record + 4 != size ||
       read32(data + size - 4) != ps2_save_crc32(data, size - 4))
        return profile_error("invalid profile save size or checksum");
    parsed = calloc(1, sizeof(*parsed));
    if(parsed == NULL)
        return profile_error("not enough memory to read profiles");
    parsed->count = count;
    parsed->generation = read32(data + 8);
    for(unsigned i = 0; i < count; ++i) {
        ps2_player_profile_t *p = &parsed->profiles[i];
        const uint8_t *r = data + 16 + i * record;
        memcpy(p->name, r, PS2_PLAYER_NAME_CAPACITY);
        p->sound_attenuation = r[16];
        p->music_attenuation = r[17];
        p->stereo = r[18];
        p->scroll_delay = r[19];
        p->taunts = r[20];
        for(unsigned c = 0; c < PS2_CAMPAIGN_COUNT; ++c) {
            size_t pos = 21 + c * (1 + PS2_CAMPAIGN_MAX_STATUS);
            p->progress.unlocked[c] = r[pos];
            memcpy(p->progress.status[c], r + pos + 1, PS2_CAMPAIGN_MAX_STATUS);
        }
        if(version > 1) {
            r += record - 3;
            p->speed = (int8_t)r[0];
            p->screen_x = (int8_t)r[1];
            p->screen_y = (int8_t)r[2];
        }
        if(!profile_valid(p)) {
            free(parsed);
            return profile_error("invalid saved player preferences or progress");
        }
    }
    *profiles = *parsed;
    free(parsed);
    return 0;
}

int ps2_player_profiles_load(ps2_player_profiles_t *profiles, int *slot,
                             int *recovered, const ps2_player_profiles_io_t *io) {
    ps2_player_profiles_t *candidate;
    uint8_t *data;
    int found = 0, damaged = 0, selected = -1;
    if(profiles == NULL || slot == NULL || recovered == NULL ||
       io == NULL || io->read == NULL)
        return profile_error("invalid profile storage reader");
    candidate = malloc(sizeof(*candidate));
    data = malloc(PS2_PLAYER_PROFILE_SAVE_MAX);
    if(candidate == NULL || data == NULL) {
        free(candidate);
        free(data);
        return profile_error("not enough memory to load profiles");
    }
    for(int i = 0; i < 2; ++i) {
        size_t size = 0;
        int rc = io->read(io->context, i, data, PS2_PLAYER_PROFILE_SAVE_MAX, &size);
        if(rc == 0)
            continue;
        if(rc != 1 || size > PS2_PLAYER_PROFILE_SAVE_MAX ||
           ps2_player_profiles_decode(data, size, candidate) < 0) {
            damaged = 1;
            continue;
        }
        if(!found || ps2_campaign_progress_generation_is_newer(
                           candidate->generation, profiles->generation)) {
            *profiles = *candidate;
            selected = i;
            found = 1;
        }
    }
    free(candidate);
    free(data);
    *recovered = damaged;
    if(found) {
        *slot = selected;
        if(damaged)
            fprintf(stderr, "player profile: recovered the surviving save copy\n");
        return 1;
    }
    if(damaged)
        return profile_error("both profile save copies are unreadable");
    *slot = -1;
    return 0;
}

int ps2_player_profiles_commit(ps2_player_profiles_t *profiles, int *slot,
                               const ps2_player_profiles_io_t *io) {
    uint8_t *data, *verify;
    size_t size = 0, read_size = 0;
    uint32_t generation;
    int next, rc = -1;
    if(profiles == NULL || slot == NULL || *slot < -1 || *slot > 1 ||
       io == NULL || io->read == NULL || io->write == NULL)
        return profile_error("invalid profile storage writer");
    data = malloc(PS2_PLAYER_PROFILE_SAVE_MAX);
    verify = malloc(PS2_PLAYER_PROFILE_SAVE_MAX);
    if(data == NULL || verify == NULL) {
        profile_error("not enough memory to save profiles");
        goto done;
    }
    generation = profiles->generation;
    profiles->generation = generation + 1;
    rc = ps2_player_profiles_encode(profiles, data, PS2_PLAYER_PROFILE_SAVE_MAX, &size);
    profiles->generation = generation;
    if(rc < 0)
        goto done;
    next = *slot == 0 ? 1 : 0;
    rc = -1;
    if(io->write(io->context, next, data, size) < 0) {
        profile_error("profile write failed; keeping the previous save copy");
        goto done;
    }
    if(io->read(io->context, next, verify, PS2_PLAYER_PROFILE_SAVE_MAX, &read_size) != 1 ||
       read_size != size || memcmp(data, verify, size) != 0) {
        profile_error("profile verification failed; keeping the previous save copy");
        goto done;
    }
    profiles->generation = generation + 1;
    *slot = next;
    rc = 0;
done:
    free(data);
    free(verify);
    return rc;
}
