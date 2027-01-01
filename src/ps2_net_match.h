#ifndef AOE2DC_PS2_NET_MATCH_H
#define AOE2DC_PS2_NET_MATCH_H

#include <stddef.h>
#include <stdint.h>
#include "ps2_command_buffer.h"
#include "ps2_net_bytes.h"
#include "ps2_net_order.h"

struct ps2_live_world;

/* A game of two consoles that play the same steps and only send each other
 * orders. As in the original (18A9C0): an order is carried out two turns after
 * it is given, a turn starts when both have closed it, and every forty turns
 * they compare sums. Unlike it, there is no layer of numbered messages: each
 * packet repeats the turns the other has not confirmed, so losing, repeating
 * or swapping packets needs nothing else. It knows no transport and no clock:
 * ps2_net_game.c gives both. Packets are not to be trusted: whatever is not
 * exactly as it should is dropped whole. */
enum {
    PS2_NET_PROTOCOL = 4,      /* any change of the bytes, orders included */
    PS2_NET_STEP_MS = 50,      /* 199380: the least of a frame in a network */
    PS2_NET_STEP_MS_MAX = 100, /* 331270: the most a frame moves the world */
    PS2_NET_DELAY = 2,         /* turns, comms +1E6C */
    PS2_NET_SUM_TURNS = 40,    /* 199E20 */
    PS2_NET_TURN_STEPS = 4,    /* the least of 199750 */
    PS2_NET_TURN_STEPS_MAX = 40, /* 2000 ms, 199750 */
    PS2_NET_TURN_BYTES = 480,  /* orders of a player in a turn */
    PS2_NET_TURN_ORDERS = 40,  /* so that the queue (500) can never fill */
    PS2_NET_SAVE_TURNS = 100,  /* between two saved games of a player */
    PS2_NET_WINDOW = 8,        /* turns kept, more than can be open */
    PS2_NET_PATIENCE_MS = 60000 /* 18A9C0 asks the player after them */
};

enum { PS2_NET_SPEED_SLOW = -1, PS2_NET_SPEED_NORMAL, PS2_NET_SPEED_FAST };

typedef enum {
    PS2_NET_RUNNING,
    PS2_NET_OUT_OF_SYNC,       /* the sums of a turn differ */
    PS2_NET_LEFT,              /* only in packets: who sends it goes */
    PS2_NET_LOST,              /* nothing of the other for too long */
    PS2_NET_FAILED             /* the world or the queue failed */
} ps2_net_state_t;

typedef struct {
    int32_t turn;              /* -1 empty */
    uint16_t size, count;
    uint8_t data[PS2_NET_TURN_BYTES]; /* a length byte before each order */
} ps2_net_turn_t;

/* What came of each order when it was carried out, whoever gave it; for the
 * screen, never for the world. detail as in ps2_net_order_run. */
typedef struct {
    void (*say)(void *context, const ps2_net_order_t *order, int result, int detail);
    void *context;
} ps2_net_told_t;

typedef struct {
    ps2_net_told_t told;
    uint32_t id;               /* of the match, agreed before it starts */
    uint8_t self, other;       /* who sends; the lowest is the host */
    uint8_t shared;            /* set after init: both lead the player of the host (2FC350) */
    uint8_t sender;            /* of the order that is being told */
    uint8_t gave_up;           /* bit of each one that did, when shared */
    uint8_t leaving;
    uint8_t alone;             /* the other left: it goes on without waiting */
    uint8_t resigned;          /* and its player has given up */
    ps2_net_state_t state;

    ps2_command_buffer_t queue; /* 1983D0, 1986A0 */
    ps2_command_arena_t arena;

    int32_t turn;              /* the one that is being played */
    int step, steps;           /* of this turn */
    ps2_net_turn_t open;       /* orders given now, for turn + delay */
    ps2_net_turn_t mine[PS2_NET_WINDOW]; /* closed, until confirmed */
    int32_t closed;            /* last turn closed here */
    int32_t received;          /* last one of the other, with all before it */
    int32_t confirmed;         /* last one of mine that the other has */

    int32_t sum_turn[2][4];    /* own and other's, the last ones */
    uint32_t sum[2][4];
    int32_t bad_turn;

    uint32_t now, last_sent, last_heard;
    uint32_t echo, echo_at;    /* the other's clock, to measure the way back */
    int32_t ping;              /* ms, -1 not known */
    int32_t last_change;       /* turn of the last change of length */
    int32_t save_from[2];      /* turn of the next saved game, by player */
    uint8_t save_waits[2];     /* asked for before that turn */
    ps2_net_order_t save[2];
    int paused;
    int speed;                 /* PS2_NET_SPEED_* */
    int step_ms;               /* real time of a step, the same on both */
    uint8_t frame_ms;          /* what a frame takes here: the caller says */
    uint8_t other_frame_ms;
    uint8_t dirty;             /* something new to send */
    uint8_t waiting;           /* the last step had to wait for the other */
    uint32_t packets_out, packets_in, packets_bad, bytes_out, waits;
} ps2_net_match_t;

/* self and other are players 1..7; the lowest is the host. 1 or -1. */
int ps2_net_match_init(ps2_net_match_t *match, uint32_t id, int self, int other,
                       uint32_t now_ms);

/* Gives an order of the player here; it is carried out two turns later, on
 * both consoles. 1, 0 when no more fit in this turn, -1 on error. */
int ps2_net_match_order(ps2_net_match_t *match, const ps2_net_order_t *order);

/* A packet, whole. 1 when it was good, 0 when it was dropped. */
int ps2_net_match_receive(ps2_net_match_t *match, const uint8_t *data, size_t size);

/* Call it every frame, also while waiting. The bytes of a packet that is due,
 * for `data` of PS2_NET_PACKET_MAX, or 0. */
size_t ps2_net_match_poll(ps2_net_match_t *match, uint32_t now_ms, uint8_t *data);

/* Tells the other in the next packets that this player goes. */
void ps2_net_match_leave(ps2_net_match_t *match);

/* Plays the next step, of step_ms. 1 played (or paused), 0 waiting for the
 * other, -1 when the state is no longer PS2_NET_RUNNING. */
int ps2_net_match_step(ps2_net_match_t *match, struct ps2_live_world *w);

/* How long the other has said nothing. */
uint32_t ps2_net_match_silence(const ps2_net_match_t *match);

/* What both must have the same: clock, random numbers, and the objects,
 * resources and relations of the players (18E600, 188590). */
uint32_t ps2_net_world_sum(const struct ps2_live_world *w);

#endif
