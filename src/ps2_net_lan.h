#ifndef AOE2DC_PS2_NET_LAN_H
#define AOE2DC_PS2_NET_LAN_H

#include <stddef.h>
#include <stdint.h>
#include "ps2_net_bytes.h"

/* The least of a network that carries packets between two consoles of the same
 * house, over Ethernet frames that somebody else sends and receives. The one
 * of KOS is not used: its start waits up to a minute for an address, it keeps
 * whatever comes for as long as there is memory, and it brings much that is
 * not needed. Here nothing waits, asks for memory or leaves the local network:
 * no names, no router, no connections. The address comes from DHCP or, when
 * nobody gives one, it is a link-local one (169.254, RFC 3927). Frames are not
 * to be trusted: whatever is not exactly as it should is dropped. */
enum {
    PS2_NET_LAN_PORT = 41186,
    PS2_NET_LAN_FRAME = 14 + 20 + 8 + PS2_NET_PACKET_MAX, /* bytes, the longest kept */
    PS2_NET_LAN_FRAMES = 16    /* that wait to be looked at */
};

typedef enum {
    PS2_NET_LAN_ASKING,        /* DHCP */
    PS2_NET_LAN_PROBING,       /* is this link-local address free? */
    PS2_NET_LAN_READY,
    PS2_NET_LAN_PUBLIC         /* not a home network: it is not used */
} ps2_net_lan_state_t;

typedef struct {
    /* 1 sent, 0 no room, -1 broken. The frame is aligned to 32 bytes and at
     * least 60 long. */
    int (*transmit)(void *context, const uint8_t *frame, size_t size);
    void *context;
    ps2_net_lan_state_t state;
    uint8_t mac[6];
    uint32_t ip, mask;         /* first number in the high byte, 0 not yet */
    uint8_t manual, given;     /* by hand; by DHCP */

    uint32_t now, random, asked_at, transaction, offer, server, lease_at, lease;
    uint8_t tries, requesting;

    /* The other, or whoever sent the last packet. */
    uint32_t from_ip, peer_ip;
    uint8_t from_mac[6], peer_mac[6], kept, broken;

    volatile uint32_t head, tail; /* only the receiver, only the reader */
    uint32_t taken, dropped, refused;
    uint16_t size[PS2_NET_LAN_FRAMES];
    uint8_t frames[PS2_NET_LAN_FRAMES][PS2_NET_LAN_FRAME];
    uint8_t out[(PS2_NET_LAN_FRAME + 31) / 32 * 32] __attribute__((aligned(32)));
} ps2_net_lan_t;

/* transmit and context are set before. ip 0 asks for one; if not, it is used
 * with that mask. seed: any number that is not always the same. */
void ps2_net_lan_start(ps2_net_lan_t *lan, const uint8_t mac[6], uint32_t ip, uint32_t mask,
                       uint32_t seed, uint32_t now_ms);

/* A frame has come. It only copies it, so an interrupt may call it. */
void ps2_net_lan_frame(ps2_net_lan_t *lan, const uint8_t *frame, size_t size);

/* Every frame of the game. */
void ps2_net_lan_poll(ps2_net_lan_t *lan, uint32_t now_ms);

/* As those of ps2_net_link.h. Until it is kept with one, to everybody. */
int ps2_net_lan_send(ps2_net_lan_t *lan, const uint8_t *data, size_t size);
int ps2_net_lan_receive(ps2_net_lan_t *lan, uint8_t *data, size_t size);
void ps2_net_lan_keep(ps2_net_lan_t *lan, int with);

/* 1 for the addresses that only exist inside a house: 10, 172.16-31, 192.168
 * and 169.254. */
int ps2_net_lan_home(uint32_t ip);

#endif
