#include "ps2_player_profile.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { PS2_PLAYER_PROFILE_NOBODY = 255 };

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

void ps2_player_setup_default(ps2_player_setup_t *s) {
    *s = (ps2_player_setup_t){
        .map = 3, .size = 120, .players = 2, .difficulty = 3, .population = 50,
        .together = 1, .time = 11000, .score = 10000, .color = {0, 1, 2, 3}};
}

static int setup_valid(const ps2_player_setup_t *s) {
    for(int i = 0; i < 4; ++i)
        if(s->civ[i] > 13 || s->color[i] > 7 || s->team[i] > 4)
            return 0;
    return s->map <= 14 && s->size >= 64 && s->size <= 168 && s->players >= 2 &&
           s->players <= 4 && s->difficulty <= 4 && s->resources <= 3 &&
           s->population >= 25 && s->population <= 200 && s->age <= 6 && s->reveal <= 2 &&
           s->victory <= 8 && s->together <= 1 && s->all_techs <= 1 && s->lock_teams <= 1;
}

static void setup_write(uint8_t *r, const ps2_player_setup_t *s) {
    const uint8_t head[16] = {
        s->map, s->size, s->players, s->difficulty, s->resources, s->population,
        s->age, s->reveal, s->victory, s->together, s->all_techs, s->lock_teams,
        (uint8_t)s->time, (uint8_t)(s->time >> 8), (uint8_t)s->score, (uint8_t)(s->score >> 8)};
    memcpy(r, head, 16);
    memcpy(r + 16, s->civ, 4);
    memcpy(r + 20, s->color, 4);
    memcpy(r + 24, s->team, 4);
}

static void setup_read(const uint8_t *r, ps2_player_setup_t *s) {
    *s = (ps2_player_setup_t){
        .map = r[0], .size = r[1], .players = r[2], .difficulty = r[3], .resources = r[4],
        .population = r[5], .age = r[6], .reveal = r[7], .victory = r[8], .together = r[9],
        .all_techs = r[10], .lock_teams = r[11], .time = (uint16_t)(r[12] | r[13] << 8),
        .score = (uint16_t)(r[14] | r[15] << 8)};
    memcpy(s->civ, r + 16, 4);
    memcpy(s->color, r + 20, 4);
    memcpy(s->team, r + 24, 4);
}

int ps2_player_profile_init(ps2_player_profile_t *profile, const char *name) {
    if(profile == NULL || !ps2_player_profile_name_valid(name))
        return profile_error("invalid new player name");
    memset(profile, 0, sizeof(*profile));
    memcpy(profile->name, name, strlen(name) + 1);
    profile->sound_attenuation = 0;
    profile->music_attenuation = 15; /* +BB8, which 25D320 sends as 1E00: the music */
    profile->stereo = profile->taunts = 1;
    profile->scroll_delay = 60;
    ps2_player_setup_default(&profile->setup);
    for(unsigned i = 0; i < PS2_CAMPAIGN_COUNT; ++i)
        profile->progress.status[i][0] = 2;
    return 0;
}

size_t ps2_player_profiles_save_size(const ps2_player_profiles_t *profiles) {
    size_t changed = 0;
    if(profiles->count > PS2_PLAYER_PROFILE_LIMIT)
        return 0;
    for(unsigned i = 0; i < profiles->count; ++i)
        changed += profiles->profiles[i].net.players != 0 ? PS2_PLAYER_NET_ENTRIES : 0;
    for(unsigned i = 0; i < profiles->count; ++i)
        for(unsigned k = 0; k < PS2_HOTKEY_COUNT; ++k)
            changed += (profiles->profiles[i].hotkeys[k][1] & PS2_HOTKEY_CHANGED) != 0;
    changed += profiles->video != 0;
    return 16 + profiles->count * PS2_PLAYER_PROFILE_RECORD_SIZE + changed * 4 + 4;
}

static int profile_valid(const ps2_player_profile_t *p) {
    if(!ps2_player_profile_name_valid(p->name) ||
       p->sound_attenuation > 50 || p->music_attenuation > 50 ||
       p->stereo > 1 || p->taunts > 1 ||
       p->garrison_button > 1 || p->trigger_clicks > 1 ||
       p->scroll_delay < 10 || p->scroll_delay > 110 ||
       p->speed < -1 || p->speed > 1 || p->screen_x < -32 || p->screen_x > 32 ||
       p->screen_y < -32 || p->screen_y > 32 || !setup_valid(&p->setup) ||
       (p->net.players != 0 && !setup_valid(&p->net)))
        return 0;
    for(unsigned c = 0; c < PS2_CAMPAIGN_COUNT; ++c) {
        if(p->progress.unlocked[c] >= PS2_CAMPAIGN_MAX_STATUS)
            return 0;
        for(unsigned s = 0; s < PS2_CAMPAIGN_MAX_STATUS; ++s)
            if(p->progress.status[c][s] > 2)
                return 0;
    }
    for(unsigned i = 0; i < PS2_HOTKEY_COUNT; ++i)
        if((p->hotkeys[i][1] & ~(PS2_HOTKEY_CHANGED | 7)) != 0 ||
           (!(p->hotkeys[i][1] & PS2_HOTKEY_CHANGED) && (p->hotkeys[i][0] | p->hotkeys[i][1]) != 0))
            return 0;
    return 1;
}

int ps2_player_profiles_encode(const ps2_player_profiles_t *profiles,
                               uint8_t *out, size_t capacity, size_t *written) {
    size_t size = profiles == NULL ? 0 : ps2_player_profiles_save_size(profiles);
    if(size == 0 || out == NULL || written == NULL || capacity < size)
        return profile_error("invalid save buffer or profile count");
    for(unsigned i = 0; i < profiles->count; ++i)
        if(!profile_valid(&profiles->profiles[i]))
            return profile_error("refusing invalid profile data");
    memset(out, 0, size);
    memcpy(out, "A2PF", 4);
    write32(out + 4, 3);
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
        r[20] = (uint8_t)(p->taunts | p->garrison_button << 1 | p->trigger_clicks << 2);
        for(unsigned c = 0; c < PS2_CAMPAIGN_COUNT; ++c) {
            size_t pos = 21 + c * (1 + PS2_CAMPAIGN_MAX_STATUS);
            r[pos] = p->progress.unlocked[c];
            memcpy(r + pos + 1, p->progress.status[c], PS2_CAMPAIGN_MAX_STATUS);
        }
        r += PS2_PLAYER_PROFILE_RECORD_SIZE - 3 - PS2_PLAYER_SETUP_SIZE;
        r[0] = (uint8_t)p->speed;
        r[1] = (uint8_t)p->screen_x;
        r[2] = (uint8_t)p->screen_y;
        setup_write(r + 3, &p->setup);
    }
    for(unsigned i = 0, at = 16 + profiles->count * PS2_PLAYER_PROFILE_RECORD_SIZE; i < profiles->count; ++i) {
        for(unsigned k = 0; k < PS2_HOTKEY_COUNT; ++k) {
            const uint8_t *key = profiles->profiles[i].hotkeys[k];
            if(key[1] & PS2_HOTKEY_CHANGED) {
                const uint8_t entry[4] = {(uint8_t)i, (uint8_t)k, key[0], key[1] & 7};
                memcpy(out + at, entry, 4);
                at += 4;
                if(read32(out + 4) < 4)
                    write32(out + 4, 4);
            }
        }
        if(profiles->profiles[i].net.players != 0) {
            uint8_t setup[PS2_PLAYER_SETUP_SIZE];
            setup_write(setup, &profiles->profiles[i].net);
            for(unsigned k = 0; k < PS2_PLAYER_NET_ENTRIES; ++k, at += 4) {
                const uint8_t entry[4] = {(uint8_t)(PS2_PLAYER_PROFILE_NET + i), (uint8_t)k,
                                          setup[2 * k], setup[2 * k + 1]};
                memcpy(out + at, entry, 4);
            }
            write32(out + 4, 5);
        }
    }
    if(profiles->video != 0) {
        out[size - 8] = PS2_PLAYER_PROFILE_NOBODY;
        out[size - 6] = profiles->video;
        write32(out + 4, 5);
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
       (version = read32(data + 4)) < 1 || version > 5)
        return profile_error("invalid profile save header");
    count = read32(data + 12);
    if(version < 3) /* had no random game */
        record -= PS2_PLAYER_SETUP_SIZE;
    if(version == 1) /* nor speed nor screen position */
        record -= 3;
    if(count > PS2_PLAYER_PROFILE_LIMIT || 16 + count * record + 4 > size ||
       (size - 20 - count * record) % 4 != 0 ||
       (version < 4 && size != 20 + count * record) || /* had no hotkeys */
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
        p->taunts = r[20] & 1;
        p->garrison_button = r[20] >> 1 & 1;
        p->trigger_clicks = r[20] >> 2;
        for(unsigned c = 0; c < PS2_CAMPAIGN_COUNT; ++c) {
            size_t pos = 21 + c * (1 + PS2_CAMPAIGN_MAX_STATUS);
            p->progress.unlocked[c] = r[pos];
            memcpy(p->progress.status[c], r + pos + 1, PS2_CAMPAIGN_MAX_STATUS);
        }
        if(version > 1) {
            r += PS2_PLAYER_PROFILE_RECORD_SIZE - 3 - PS2_PLAYER_SETUP_SIZE;
            p->speed = (int8_t)r[0];
            p->screen_x = (int8_t)r[1];
            p->screen_y = (int8_t)r[2];
        }
        if(version > 2)
            setup_read(r + 3, &p->setup);
        else
            ps2_player_setup_default(&p->setup);
        if(!profile_valid(p)) {
            free(parsed);
            return profile_error("invalid saved player preferences or progress");
        }
    }
    for(size_t at = 16 + count * record; at < size - 4; at += 4) {
        const uint8_t *key = data + at;
        if(version > 4 && at == size - 8 && key[0] == PS2_PLAYER_PROFILE_NOBODY && key[1] == 0) {
            parsed->video = key[2]; /* whoever uses it checks it against the cable */
            continue;
        }
        if(version > 4 && key[0] >= PS2_PLAYER_PROFILE_NET && key[0] - PS2_PLAYER_PROFILE_NET < (int)count) {
            uint8_t setup[PS2_PLAYER_SETUP_SIZE] = {0}; /* all of them, one after another */
            unsigned k = 0;
            for(; k < PS2_PLAYER_NET_ENTRIES && at + 4 * k < size - 4 && key[4 * k] == key[0] &&
                  key[4 * k + 1] == k; ++k)
                memcpy(setup + 2 * k, key + 4 * k + 2, 2);
            setup_read(setup, &parsed->profiles[key[0] - PS2_PLAYER_PROFILE_NET].net);
            if(k != PS2_PLAYER_NET_ENTRIES ||
               !setup_valid(&parsed->profiles[key[0] - PS2_PLAYER_PROFILE_NET].net)) {
                free(parsed);
                return profile_error("invalid saved settings of a game of two");
            }
            at += 4 * (k - 1);
            continue;
        }
        if(key[0] >= count || key[1] >= PS2_HOTKEY_COUNT || key[3] > 7) {
            free(parsed);
            return profile_error("invalid saved hotkeys");
        }
        parsed->profiles[key[0]].hotkeys[key[1]][0] = key[2];
        parsed->profiles[key[0]].hotkeys[key[1]][1] = key[3] | PS2_HOTKEY_CHANGED;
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
    data = malloc(PS2_PLAYER_PROFILE_FILE_MAX);
    if(candidate == NULL || data == NULL) {
        free(candidate);
        free(data);
        return profile_error("not enough memory to load profiles");
    }
    for(int i = 0; i < 2; ++i) {
        size_t size = 0;
        int rc = io->read(io->context, i, data, PS2_PLAYER_PROFILE_FILE_MAX, &size);
        if(rc == 0)
            continue;
        if(rc != 1 || size > PS2_PLAYER_PROFILE_FILE_MAX ||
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
    data = malloc(PS2_PLAYER_PROFILE_FILE_MAX);
    verify = malloc(PS2_PLAYER_PROFILE_FILE_MAX);
    if(data == NULL || verify == NULL) {
        profile_error("not enough memory to save profiles");
        goto done;
    }
    generation = profiles->generation;
    profiles->generation = generation + 1;
    rc = ps2_player_profiles_encode(profiles, data, PS2_PLAYER_PROFILE_FILE_MAX, &size);
    profiles->generation = generation;
    if(rc < 0)
        goto done;
    next = *slot == 0 ? 1 : 0;
    rc = -1;
    if(io->write(io->context, next, data, size) < 0) {
        profile_error("profile write failed; keeping the previous save copy");
        goto done;
    }
    if(io->read(io->context, next, verify, PS2_PLAYER_PROFILE_FILE_MAX, &read_size) != 1 ||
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
