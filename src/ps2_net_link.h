#ifndef AOE2DC_PS2_NET_LINK_H
#define AOE2DC_PS2_NET_LINK_H

#include <stddef.h>
#include <stdint.h>

/* What carries packets to the other console: a pipe in the tests, the
 * broadband adapter, a serial cable or a modem. Packets arrive whole or not at
 * all, and may be lost, repeated or change order. None of these may wait. */
typedef enum { PS2_NET_LINK_DOWN = -1, PS2_NET_LINK_WAITING, PS2_NET_LINK_UP } ps2_net_link_state_t;

typedef struct {
    void *context;
    /* Takes the hardware and memory; nothing is touched before. 1 or -1. */
    int (*open)(void *context);
    /* 1 taken, 0 no room now (as if lost), -1 broken. */
    int (*send)(void *context, const uint8_t *data, size_t size);
    /* Bytes of the next packet, 0 none, -1 broken. Longer ones are dropped. */
    int (*receive)(void *context, uint8_t *data, size_t size);
    ps2_net_link_state_t (*state)(void *context);
    void (*close)(void *context); /* gives everything back */
    /* 1: from now on only with whoever sent the last packet received; 0: with
     * anybody again. NULL when there can only be one. */
    void (*keep)(void *context, int with);
} ps2_net_link_t;

#endif
