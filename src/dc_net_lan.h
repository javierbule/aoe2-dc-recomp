#ifndef AOE2DC_DC_NET_LAN_H
#define AOE2DC_DC_NET_LAN_H

#include "ps2_net_lan.h"
#include "ps2_net_link.h"

/* Two consoles in the network of a house, with the broadband adapter or the
 * older LAN adapter: the drivers of KOS and the network of ps2_net_lan.h. */
typedef struct {
    /* Before open; 0 asks for an address (DHCP, then link-local). */
    uint32_t manual_ip, manual_mask;
    struct dc_net_lan_state *state;
} dc_net_lan_t;

/* The link over `lan`, which has to be zero the first time and outlive it.
 * open returns at once: finding the adapter and its cable takes from half a
 * second to ten, meanwhile the state is PS2_NET_LINK_WAITING. */
ps2_net_link_t dc_net_lan_link(dc_net_lan_t *lan);

typedef enum {
    DC_NET_LAN_CLOSED, DC_NET_LAN_STARTING, DC_NET_LAN_ADDRESS, DC_NET_LAN_OPEN,
    DC_NET_LAN_NO_ADAPTER, DC_NET_LAN_NO_CABLE, DC_NET_LAN_NOT_HOME, DC_NET_LAN_BROKEN,
    DC_NET_LAN_NO_MEMORY
} dc_net_lan_status_t;
/* For the screen; the last failure stays after closing. ip as in ps2_net_lan.h. */
dc_net_lan_status_t dc_net_lan_status(const dc_net_lan_t *lan, uint32_t *ip);

#endif
