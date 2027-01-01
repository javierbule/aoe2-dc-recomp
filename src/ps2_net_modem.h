#ifndef AOE2DC_PS2_NET_MODEM_H
#define AOE2DC_PS2_NET_MODEM_H

#include "ps2_net_wire.h"

/* One console calls another by telephone: no provider and no Internet. The
 * original only dials to a provider (AVEPPP). Here is what does not depend on the
 * console: how a call is made, and the line once it is open. */

enum { PS2_NET_MODEM_NUMBER = 24 }; /* with its end */

typedef enum {
    PS2_NET_MODEM_CLOSED,
    PS2_NET_MODEM_STARTING,
    PS2_NET_MODEM_TONE,      /* for the dial tone */
    PS2_NET_MODEM_DIALING,
    PS2_NET_MODEM_CALLING,   /* it rings there */
    PS2_NET_MODEM_WAITING,   /* for somebody to call */
    PS2_NET_MODEM_JOINING,   /* the two modems whistle */
    PS2_NET_MODEM_OPEN,
    /* From here on, why not. */
    PS2_NET_MODEM_NO_MODEM,
    PS2_NET_MODEM_NO_TONE,
    PS2_NET_MODEM_BUSY,
    PS2_NET_MODEM_NO_ANSWER,
    PS2_NET_MODEM_NO_CARRIER,
    PS2_NET_MODEM_DROPPED,
    PS2_NET_MODEM_NO_MEMORY,
    PS2_NET_MODEM_NO_NUMBER,
    PS2_NET_MODEM_STATUSES
} ps2_net_modem_status_t;

typedef enum {
    PS2_NET_MODEM_NOTHING,
    PS2_NET_MODEM_HEARD,     /* the other modem, or a bell */
    PS2_NET_MODEM_CONNECTED,
    PS2_NET_MODEM_FAILED
} ps2_net_modem_event_t;

/* The hardware. Any of these may take a while: not in the thread of the game. */
typedef struct {
    void *context;
    int (*init)(void *context);             /* 0: there is no modem */
    int (*mode)(void *context, int answer); /* takes the line, or waits for a call */
    int (*tone)(void *context);             /* something sounds in the line now */
    int (*dial)(void *context, char digit); /* 0: not yet */
    ps2_net_modem_event_t (*event)(void *context);
    void (*sleep)(void *context, unsigned ms);
} ps2_net_modem_port_t;

/* 1 when it has a digit and nothing that cannot be dialled: 0-9 * # and commas,
 * which wait for two seconds. */
int ps2_net_modem_number_valid(const char *number);

/* The whole call, from the start to a line that is open or the reason why not,
 * with `status` as it goes. number NULL: it waits for a call, for ever. It looks
 * at `leaving` often and then gives PS2_NET_MODEM_CLOSED. */
ps2_net_modem_status_t ps2_net_modem_call(const ps2_net_modem_port_t *port, const char *number,
                                          volatile uint8_t *status,
                                          const volatile uint8_t *leaving);

/* The bytes of an open line. The driver takes from `out` and gives to `in`,
 * perhaps in an interrupt; the game does the rest. */
enum { PS2_NET_MODEM_IN = 4096, PS2_NET_MODEM_OUT = 4096 };
typedef struct {
    volatile uint32_t in_head, in_tail, out_head, out_tail;
    volatile uint32_t lost;       /* bytes that did not fit */
    uint32_t refused;             /* packets that would have waited for too long */
    uint32_t rate;                /* bits per second */
    ps2_net_wire_t wire;
    uint8_t in[PS2_NET_MODEM_IN], out[PS2_NET_MODEM_OUT], frame[PS2_NET_WIRE_MAX];
} ps2_net_modem_line_t;

void ps2_net_modem_line_start(ps2_net_modem_line_t *line, uint32_t rate);
/* 1 taken, 0 the line is behind (as if lost), -1 it can never go. */
int ps2_net_modem_line_send(ps2_net_modem_line_t *line, const uint8_t *data, size_t size);
/* Bytes of the next packet, 0 when there is none. */
int ps2_net_modem_line_receive(ps2_net_modem_line_t *line, uint8_t *data, size_t size);
void ps2_net_modem_line_give(ps2_net_modem_line_t *line, uint8_t byte);
/* The next byte to send, or -1. */
int ps2_net_modem_line_take(ps2_net_modem_line_t *line);

#endif
