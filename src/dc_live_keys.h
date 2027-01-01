#ifndef AOE2DC_DC_LIVE_KEYS_H
#define AOE2DC_DC_LIVE_KEYS_H

#include <stdint.h>
#include "dc_live_play.h"
#include "ps2_hotkeys.h"

/* The keyboard during a game (2460D0). What only needs the world is done
 * here; the rest is for the screen of the game, which owns those things. */
typedef enum {
    DC_LIVE_KEY_NONE, /* no use for that key */
    DC_LIVE_KEY_DONE,
    DC_LIVE_KEY_REFUSED, /* sound 0x4028 */
    DC_LIVE_KEY_FASTER, DC_LIVE_KEY_SLOWER,
    DC_LIVE_KEY_PAUSE,
    DC_LIVE_KEY_PANEL,
    DC_LIVE_KEY_LAST_EVENT,
    DC_LIVE_KEY_OLDER, DC_LIVE_KEY_NEWER, /* messages */
    DC_LIVE_KEY_STATS,
    DC_LIVE_KEY_MAP_NORMAL, DC_LIVE_KEY_MAP_COMBAT, DC_LIVE_KEY_MAP_ECONOMY,
    DC_LIVE_KEY_DIPLOMACY, DC_LIVE_KEY_OBJECTIVES, DC_LIVE_KEY_MESSAGES
} dc_live_key_t;

typedef struct {
    ps2_keyboard_t keyboard;
    uint32_t speed_ms, pause_ms; /* +1738, +173C: when they were last used */
} dc_live_keys_t;

/* The parts of the screen that the keys read and change. */
typedef struct {
    ps2_live_world_t *world;
    const ps2_hotkeys_t *keys;
    dc_live_commands_t *commands;
    int16_t *target;     /* building to place or DC_LIVE_TARGET_, or -1 */
    int32_t *idle;       /* last idle villager and soldier */
    int wide;            /* the object panel covers the buttons */
    int speed_locked;    /* 188510: ps2_live_world_t.speed_locked */
} dc_live_keys_view_t;

/* A dc_live_key_t, or -1 for a game that cannot go on. */
int dc_live_keys_press(dc_live_keys_t *k, const dc_live_keys_view_t *view,
                       const ps2_key_event_t *event, uint32_t now_ms);

#endif
