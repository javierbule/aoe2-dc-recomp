#ifndef AOE2DC_PS2_PLAYER_PROFILE_H
#define AOE2DC_PS2_PLAYER_PROFILE_H

#include "ps2_campaign_progress.h"
#include "ps2_hotkeys.h"

#define PS2_PLAYER_NAME_CAPACITY 16
#define PS2_PLAYER_NAME_LIMIT 12
#define PS2_PLAYER_KEYBOARD_LIMIT 8
#define PS2_PLAYER_PROFILE_LIMIT 100
#define PS2_PLAYER_SETUP_SIZE 28
#define PS2_PLAYER_PROFILE_RECORD_SIZE \
    (PS2_PLAYER_NAME_CAPACITY + 5 + PS2_CAMPAIGN_COUNT * (1 + PS2_CAMPAIGN_MAX_STATUS) + 3 + \
     PS2_PLAYER_SETUP_SIZE)
#define PS2_PLAYER_PROFILE_SAVE_MAX \
    (16 + PS2_PLAYER_PROFILE_LIMIT * PS2_PLAYER_PROFILE_RECORD_SIZE + 4)

/* 343E40: the random game that the player saved, which 343ED0 brings back each
 * time that its screen opens. */
typedef struct {
    uint8_t map;               /* 0..13, 14 any of them (0x18) */
    uint8_t size, players, difficulty, resources, population, age, reveal, victory;
    uint8_t together, all_techs, lock_teams;
    uint16_t time, score;
    uint8_t civ[4], color[4], team[4];
} ps2_player_setup_t;

/* 344120/344290: preferences use native attenuation and scroll delay,
 * rather than the menu sliders' inverse positions. */
typedef struct {
    char name[PS2_PLAYER_NAME_CAPACITY];
    uint8_t sound_attenuation, music_attenuation, stereo, scroll_delay, taunts;
    int8_t speed;              /* +BCC, as DC_GAME_SPEED_ */
    int8_t screen_x, screen_y; /* +BBC, +BC0: -32..32 */
    uint8_t garrison_button, trigger_clicks; /* +BC8, +BC9; two more bits of the taunts */
    ps2_hotkeys_saved_t hotkeys; /* 1C0F50 and 1C0F70 */
    ps2_campaign_progress_t progress;
    ps2_player_setup_t setup;
    ps2_player_setup_t net;    /* 343F90: the game of two, of which only what is not of
                                * a player counts; players 0: none was saved */
} ps2_player_profile_t;

typedef struct {
    uint32_t generation;
    unsigned count;
    uint8_t video; /* DC_VIDEO_..., of the television and not of a player */
    ps2_player_profile_t profiles[PS2_PLAYER_PROFILE_LIMIT];
} ps2_player_profiles_t;

void ps2_player_setup_default(ps2_player_setup_t *setup); /* 342DF0, 37EA10 */

/* New Player only creates RAM state; Save Player is a separate operation. */
int ps2_player_profile_init(ps2_player_profile_t *profile, const char *name);
int ps2_player_profile_name_valid(const char *name);
/* Version 4 is version 3 with the hotkeys that are not the default ones after all
 * the players: {player, position in the table, key, modifiers} of each. Without
 * any the file is of version 3. In version 5 they may also be {128 + player, n, two
 * bytes}, for n below 8: the first 16 bytes of the settings of its game of two; and
 * the last one may be {255, 0, resolution, 0}, not written with the normal one. */
enum { PS2_PLAYER_PROFILE_NET = 128, PS2_PLAYER_NET_ENTRIES = 8 };
#define PS2_PLAYER_PROFILE_FILE_MAX \
    (PS2_PLAYER_PROFILE_SAVE_MAX + PS2_PLAYER_PROFILE_LIMIT * (PS2_HOTKEY_COUNT + PS2_PLAYER_NET_ENTRIES) * 4 + 4)
size_t ps2_player_profiles_save_size(const ps2_player_profiles_t *profiles);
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
