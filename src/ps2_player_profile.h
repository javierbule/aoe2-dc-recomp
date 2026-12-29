#ifndef AOE2DC_PS2_PLAYER_PROFILE_H
#define AOE2DC_PS2_PLAYER_PROFILE_H

#include "ps2_campaign_progress.h"

#define PS2_PLAYER_NAME_CAPACITY 16
#define PS2_PLAYER_NAME_LIMIT 12
#define PS2_PLAYER_KEYBOARD_LIMIT 8
#define PS2_PLAYER_PROFILE_LIMIT 100
#define PS2_PLAYER_PROFILE_RECORD_SIZE \
    (PS2_PLAYER_NAME_CAPACITY + 5 + PS2_CAMPAIGN_COUNT * (1 + PS2_CAMPAIGN_MAX_STATUS) + 3)
#define PS2_PLAYER_PROFILE_SAVE_MAX \
    (16 + PS2_PLAYER_PROFILE_LIMIT * PS2_PLAYER_PROFILE_RECORD_SIZE + 4)

/* 344120/344290: preferences use native attenuation and scroll delay,
 * rather than the menu sliders' inverse positions. */
typedef struct {
    char name[PS2_PLAYER_NAME_CAPACITY];
    uint8_t sound_attenuation, music_attenuation, stereo, scroll_delay, taunts;
    int8_t speed;              /* +BCC, as DC_GAME_SPEED_ */
    int8_t screen_x, screen_y; /* +BBC, +BC0: -32..32 */
    ps2_campaign_progress_t progress;
} ps2_player_profile_t;

typedef struct {
    uint32_t generation;
    unsigned count;
    ps2_player_profile_t profiles[PS2_PLAYER_PROFILE_LIMIT];
} ps2_player_profiles_t;

/* New Player only creates RAM state; Save Player is a separate operation. */
int ps2_player_profile_init(ps2_player_profile_t *profile, const char *name);
int ps2_player_profile_name_valid(const char *name);
size_t ps2_player_profiles_save_size(unsigned count);
int ps2_player_profiles_encode(const ps2_player_profiles_t *profiles,
                               uint8_t *out, size_t capacity, size_t *written);
/* On failure, preserves the caller's current profiles. */
int ps2_player_profiles_decode(const uint8_t *data, size_t size,
                               ps2_player_profiles_t *profiles);

typedef struct {
    void *context;
    /* Read: 1 found, 0 absent, -1 I/O error. Write: 0 success, -1 error. */
    int (*read)(void *context, int slot, uint8_t *out, size_t capacity, size_t *size);
    int (*write)(void *context, int slot, const uint8_t *data, size_t size);
} ps2_player_profiles_io_t;
/* Reads the newest valid copy; 1 loaded, 0 both absent, -1 unreadable.
 * recovered is set when one copy was damaged but the other survived. */
int ps2_player_profiles_load(ps2_player_profiles_t *profiles, int *slot,
                             int *recovered, const ps2_player_profiles_io_t *io);
/* Alternates copies and verifies read-back before advancing generation/slot. */
int ps2_player_profiles_commit(ps2_player_profiles_t *profiles, int *slot,
                               const ps2_player_profiles_io_t *io);

#endif
