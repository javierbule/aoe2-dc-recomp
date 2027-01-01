#ifndef AOE2DC_DC_NET_CABLE_H
#define AOE2DC_DC_NET_CABLE_H

#include "ps2_net_link.h"

/* Two consoles joined by their serial ports (transmit to receive). KOS writes
 * its messages to the same port: while this is open they go nowhere. */
typedef struct dc_net_cable dc_net_cable_t;
struct dc_net_cable {
    struct dc_net_cable_state *state;
    int no_memory; /* why open failed */
};

/* The link over `cable`, which has to be zero the first time and outlive it. */
ps2_net_link_t dc_net_cable_link(dc_net_cable_t *cable);

typedef struct { uint32_t good, bad, errors, dropped; } dc_net_cable_counts_t;
dc_net_cable_counts_t dc_net_cable_counts(const dc_net_cable_t *cable);

#endif
