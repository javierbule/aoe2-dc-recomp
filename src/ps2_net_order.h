#ifndef AOE2DC_PS2_NET_ORDER_H
#define AOE2DC_PS2_NET_ORDER_H

#include <stddef.h>
#include <stdint.h>

/* An order of a person with everything it needs, so that each console can
 * carry it out at the same turn. It does what the commands of 2CC910 and
 * 19AA10 do, but the bytes are of this port: nobody else reads them. */

struct ps2_live_world;

enum {
    PS2_NET_ORDER_UNITS = 40,  /* 205CA0 */
    PS2_NET_ORDER_POINTS = 10, /* 30A310 */
    PS2_NET_ORDER_MAX = 255,   /* bytes: its length has to fit in one */
    PS2_NET_ORDER_TEXT = PS2_NET_ORDER_MAX - 5 /* 18E070 has 255 letters */
};

enum {
    PS2_NET_NONE,
    /* For the units, the first ones chosen first. */
    PS2_NET_GO,            /* target or x, y: walk, attack, gather, gather point */
    PS2_NET_STOP,
    PS2_NET_GARRISON,      /* target */
    PS2_NET_UNLOAD,        /* x, y; (-1, -1) only buildings */
    PS2_NET_UNLOAD_ONE,    /* units[0] the container, target who comes out,
                            * value PS2_LIVE_UNLOAD_*: or who else */
    PS2_NET_PATROL,        /* points */
    PS2_NET_WAYPOINT,      /* x, y: to go through later */
    PS2_NET_ATTACK_GROUND, /* x, y */
    PS2_NET_GUARD,         /* target */
    PS2_NET_FOLLOW,        /* target */
    PS2_NET_HEAL,          /* target */
    PS2_NET_CONVERT,       /* target */
    PS2_NET_REPAIR,        /* target */
    PS2_NET_DROP_RELIC,
    PS2_NET_PACK,          /* value 1 pack, 0 unpack */
    PS2_NET_FORMATION,     /* value */
    PS2_NET_STANCE,        /* value */
    PS2_NET_KILL,
    PS2_NET_BUILD,         /* value master, x, y */
    PS2_NET_WALLS,         /* value master, points: the tiles of both ends */
    /* For buildings. */
    PS2_NET_TRAIN,         /* value master, amount: below 0 takes out */
    PS2_NET_UNQUEUE,       /* value place of the queue, -1 stops the research */
    PS2_NET_RESEARCH,      /* value technology */
    PS2_NET_GATHER,        /* target or x, y */
    PS2_NET_GATHER_OFF,
    PS2_NET_GATE,
    PS2_NET_BELL,
    PS2_NET_BACK_TO_WORK,
    /* For the player. */
    PS2_NET_WALL,          /* value master, x, y: one piece */
    PS2_NET_MARKET,        /* value resource, amount 1 buys */
    PS2_NET_SPY,
    PS2_NET_ALLIED_VICTORY, /* value */
    PS2_NET_DIPLOMACY,     /* target the other player, value the stance */
    PS2_NET_TRIBUTE,       /* target the other player, value resource, x how much */
    PS2_NET_SIGNAL,        /* x, y */
    PS2_NET_RESIGN,
    PS2_NET_WORLD_KINDS,
    /* For the match itself (ps2_net_match.c). */
    PS2_NET_PAUSE = PS2_NET_WORLD_KINDS, /* value 1 pauses, 0 goes on */
    PS2_NET_SPEED,         /* value: PS2_NET_SPEED_*, as in the options */
    PS2_NET_TURN,          /* value: steps of a turn, amount: ms of a step; only the host */
    PS2_NET_CHAT,          /* value: a bit for each player it is for, text */
    PS2_NET_SAVE,          /* value: the slot. All save the same turn (1B) */
    PS2_NET_KINDS
};

typedef struct {
    uint8_t player, kind, count;
    int16_t value;
    int32_t amount, target; /* target: object or player, -1 none */
    float x, y;
    int16_t units[PS2_NET_ORDER_UNITS];
    uint8_t length;         /* of points or text */
    union {
        float points[PS2_NET_ORDER_POINTS][2];
        char text[PS2_NET_ORDER_TEXT + 1]; /* Latin-1, ends in 0 */
    };
} ps2_net_order_t;

/* An order of the player at the screen for what is selected. */
void ps2_net_order_init(ps2_net_order_t *order, const struct ps2_live_world *w, int kind);

/* The bytes, at most PS2_NET_ORDER_MAX, or -1. */
int ps2_net_order_write(const ps2_net_order_t *order, uint8_t *data, size_t size);
/* How many bytes it took, or -1 when they are not an order. */
int ps2_net_order_read(ps2_net_order_t *order, const uint8_t *data, size_t size);

/* Carries out an order of any person. Above 0 when it did something, 0 when
 * it no longer can (dead units, no money), -1 on error. Only the player at
 * the screen hears and reads what comes of it, and its selection stays.
 * *detail, which can be NULL: the string of why it did not do it all or 0; of
 * a bell, whether the player hears it. */
int ps2_net_order_run(struct ps2_live_world *w, const ps2_net_order_t *order, int *detail);
/* 18E070 and 18BFD0: the computers that a line of text is for (a bit for each
 * player) hear its number, from 1 to 256. What they do is up to their scripts. */
void ps2_net_order_heard(struct ps2_live_world *w, int from, unsigned players, const char *text);
/* The same, of somebody at another screen who leads the player of this one too. */
int ps2_net_order_run_partner(struct ps2_live_world *w, const ps2_net_order_t *order,
                              int *detail);

#endif
