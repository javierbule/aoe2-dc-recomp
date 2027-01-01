#ifndef AOE2DC_DC_NET_MODEM_H
#define AOE2DC_DC_NET_MODEM_H

#include "ps2_net_link.h"
#include "ps2_net_modem.h"

/* The modem of the console: one calls and the other answers, with nothing in
 * between but the telephone line. The driver of KOS and ps2_net_modem.h. */
typedef struct {
    char number[PS2_NET_MODEM_NUMBER]; /* before open; empty waits for a call */
    struct dc_net_modem_state *state;
} dc_net_modem_t;

/* The link over `modem`, which has to be zero the first time and outlive it.
 * open and close return at once: another thread makes the call and hangs up. */
ps2_net_link_t dc_net_modem_link(dc_net_modem_t *modem);

/* For the screen; the last failure stays after closing. */
ps2_net_modem_status_t dc_net_modem_status(const dc_net_modem_t *modem);

typedef struct { uint32_t rate, good, bad, lost, refused; } dc_net_modem_counts_t;
dc_net_modem_counts_t dc_net_modem_counts(const dc_net_modem_t *modem);

#endif
