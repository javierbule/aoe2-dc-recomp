#include "ps2_net_lan.h"

#include <string.h>

enum { ETHER = 14, IP = 20, UDP = 8, HEAD = ETHER + IP + UDP, ARP = 28 };
enum { DHCP_FIXED = 240, DHCP_SIZE = 300, DHCP_SERVER = 67, DHCP_CLIENT = 68 };
enum { DISCOVER = 1, OFFER, REQUEST, DECLINE, ACK, NAK };
enum {
    ASK_MS = 1000,       /* the first wait, then twice as long */
    ASK_TRIES = 4,       /* 1 + 2 + 4 + 8 seconds, and it goes on alone */
    ASK_AGAIN_MS = 30000, /* but now and then it asks, if nobody is here yet */
    PROBE_MS = 300, PROBES = 3,
    RENEW_MS = 60000
};

static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static unsigned get16(const uint8_t *p) { return (unsigned)p[0] << 8 | p[1]; }
static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}
static void put16(uint8_t *p, unsigned v) {
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static uint32_t add16(uint32_t sum, const uint8_t *p, size_t size) {
    for(size_t i = 0; i + 1 < size; i += 2)
        sum += get16(p + i);
    if(size & 1)
        sum += (uint32_t)p[size - 1] << 8;
    return sum;
}
static unsigned fold(uint32_t sum) {
    while(sum >> 16)
        sum = (sum & 0xFFFF) + (sum >> 16);
    return ~sum & 0xFFFF;
}
/* Of a UDP datagram, with the addresses before it. */
static unsigned udp_sum(const uint8_t *ip, size_t udp) {
    return fold(add16(add16((uint32_t)(17 + udp), ip + 12, 8), ip + IP, udp));
}

static uint32_t draw(ps2_net_lan_t *l) {
    l->random = l->random * 1103515245u + 12345u;
    return l->random >> 8 ^ l->random << 16;
}

int ps2_net_lan_home(uint32_t ip) {
    return ip >> 24 == 10 || ip >> 20 == 0xAC1 || ip >> 16 == 0xC0A8 || ip >> 16 == 0xA9FE;
}

/* A mask of ones and then zeros that leaves room for two. */
static int mask_good(uint32_t mask) {
    return (~mask & (~mask + 1)) == 0 && mask >= 0xFF000000u && mask <= 0xFFFFFFFCu;
}
/* Somebody of this network, neither its first nor its last address. */
static int in_network(const ps2_net_lan_t *l, uint32_t ip) {
    return l->ip != 0 && ps2_net_lan_home(ip) && ((ip ^ l->ip) & l->mask) == 0 && (ip & ~l->mask) != 0 &&
           (ip & ~l->mask) != ~l->mask;
}

static int transmit(ps2_net_lan_t *l, size_t size) {
    int rc;
    if(size < 60) {
        memset(l->out + size, 0, 60 - size);
        size = 60;
    }
    rc = l->transmit(l->context, l->out, size);
    if(rc < 0)
        l->broken = 1;
    return rc;
}

static void ether(ps2_net_lan_t *l, const uint8_t *to, unsigned type) {
    if(to != NULL)
        memcpy(l->out, to, 6);
    else
        memset(l->out, 0xFF, 6);
    memcpy(l->out + 6, l->mac, 6);
    put16(l->out + 12, type);
}

/* What it carries is already in its place. */
static int send_udp(ps2_net_lan_t *l, const uint8_t *mac, uint32_t from, uint32_t to,
                    unsigned from_port, unsigned to_port, size_t size) {
    uint8_t *ip = l->out + ETHER;
    unsigned sum;
    ether(l, mac, 0x0800);
    memset(ip, 0, IP + UDP);
    ip[0] = 0x45;
    put16(ip + 2, (unsigned)(IP + UDP + size));
    put16(ip + 4, draw(l) & 0xFFFF);
    ip[6] = 0x40; /* never in pieces */
    ip[8] = 255;  /* a router would leave less, and then it is not taken */
    ip[9] = 17;
    put32(ip + 12, from);
    put32(ip + 16, to);
    put16(ip + 10, fold(add16(0, ip, IP)));
    put16(ip + 20, from_port);
    put16(ip + 22, to_port);
    put16(ip + 24, (unsigned)(UDP + size));
    sum = udp_sum(ip, UDP + size);
    put16(ip + 26, sum != 0 ? sum : 0xFFFF);
    return transmit(l, HEAD + size);
}

static void send_arp(ps2_net_lan_t *l, const uint8_t *mac, int reply, uint32_t from, uint32_t to) {
    uint8_t *arp = l->out + ETHER;
    static const uint8_t kind[6] = {0, 1, 8, 0, 6, 4};
    ether(l, mac, 0x0806);
    memcpy(arp, kind, 6);
    put16(arp + 6, reply ? 2 : 1);
    memcpy(arp + 8, l->mac, 6);
    put32(arp + 14, from);
    if(mac != NULL)
        memcpy(arp + 18, mac, 6);
    else
        memset(arp + 18, 0, 6);
    put32(arp + 24, to);
    (void)transmit(l, ETHER + ARP);
}

static uint8_t *option(uint8_t *at, uint8_t kind, uint32_t value) {
    at[0] = kind;
    at[1] = 4;
    put32(at + 2, value);
    return at + 6;
}

/* Nothing about the console but its hardware address. */
static void send_dhcp(ps2_net_lan_t *l, int kind) {
    uint8_t *d = l->out + HEAD, *at = d + DHCP_FIXED;
    const int renews = kind == REQUEST && l->given;
    memset(d, 0, DHCP_SIZE);
    d[0] = d[1] = 1;
    d[2] = 6;
    put32(d + 4, l->transaction);
    if(renews)
        put32(d + 12, l->ip);
    else
        d[10] = 0x80; /* it has no address yet: answer to everybody */
    memcpy(d + 28, l->mac, 6);
    put32(d + 236, 0x63825363);
    *at++ = 53;
    *at++ = 1;
    *at++ = (uint8_t)kind;
    if(kind == REQUEST && !renews) {
        at = option(at, 50, l->offer);
        at = option(at, 54, l->server);
    }
    *at++ = 55; /* only the mask and for how long */
    *at++ = 2;
    *at++ = 1;
    *at++ = 51;
    *at = 255;
    l->asked_at = l->now;
    (void)send_udp(l, NULL, renews ? l->ip : 0, 0xFFFFFFFFu, DHCP_CLIENT, DHCP_SERVER, DHCP_SIZE);
}

static void ask(ps2_net_lan_t *l) {
    l->transaction = draw(l);
    l->requesting = 0;
    send_dhcp(l, DISCOVER);
}

static void probe(ps2_net_lan_t *l, int another) {
    l->state = PS2_NET_LAN_PROBING;
    l->mask = 0xFFFF0000u;
    if(another || l->offer >> 16 != 0xA9FE)
        l->offer = 0xA9FE0100u + draw(l) % 0xFE00u; /* 169.254.1.0 to 254.255 */
    l->ip = 0;
    l->tries = 0;
    l->asked_at = l->now - PROBE_MS;
}

void ps2_net_lan_start(ps2_net_lan_t *l, const uint8_t mac[6], uint32_t ip, uint32_t mask,
                       uint32_t seed, uint32_t now_ms) {
    int (*const out)(void *, const uint8_t *, size_t) = l->transmit;
    void *const context = l->context;
    memset(l, 0, sizeof *l);
    l->transmit = out;
    l->context = context;
    memcpy(l->mac, mac, 6);
    l->now = now_ms;
    l->random = seed ^ get32(mac + 2) * 0x9E3779B9u;
    if(ip != 0) {
        l->manual = 1;
        l->ip = ip;
        l->mask = mask;
        l->state = mask_good(mask) && ps2_net_lan_home(ip) && in_network(l, ip) ?
                       PS2_NET_LAN_READY : PS2_NET_LAN_PUBLIC;
        if(l->state == PS2_NET_LAN_READY)
            send_arp(l, NULL, 0, l->ip, l->ip);
        return;
    }
    l->tries = 1;
    ask(l);
}

void ps2_net_lan_frame(ps2_net_lan_t *l, const uint8_t *frame, size_t size) {
    const uint32_t at = l->head % PS2_NET_LAN_FRAMES;
    /* A house is full of other talk: it does not take a place. */
    if(size < ETHER + ARP || size > 1514)
        return;
    if((frame[0] & 1) == 0 && memcmp(frame, l->mac, 6) != 0)
        return;
    if(get16(frame + 12) == 0x0800) {
        const unsigned port = size >= HEAD ? get16(frame + ETHER + 22) : 0;
        if(frame[ETHER] != 0x45 || frame[ETHER + 9] != 17 ||
           (port != PS2_NET_LAN_PORT && port != DHCP_CLIENT) || size > PS2_NET_LAN_FRAME)
            return;
    } else if(get16(frame + 12) != 0x0806)
        return;
    if(l->head - l->tail >= PS2_NET_LAN_FRAMES) {
        ++l->dropped;
        return;
    }
    memcpy(l->frames[at], frame, size < PS2_NET_LAN_FRAME ? size : PS2_NET_LAN_FRAME);
    l->size[at] = (uint16_t)(size < PS2_NET_LAN_FRAME ? size : PS2_NET_LAN_FRAME);
    __atomic_signal_fence(__ATOMIC_SEQ_CST); /* the frame before the number */
    ++l->head;
}

static void got_arp(ps2_net_lan_t *l, const uint8_t *frame) {
    const uint8_t *arp = frame + ETHER;
    static const uint8_t kind[6] = {0, 1, 8, 0, 6, 4};
    const uint32_t from = get32(arp + 14), to = get32(arp + 24);
    if(memcmp(arp, kind, 6) != 0 || (get16(arp + 6) != 1 && get16(arp + 6) != 2) ||
       memcmp(arp + 8, frame + 6, 6) != 0 || memcmp(arp + 8, l->mac, 6) == 0 || (arp[8] & 1) != 0)
        return;
    if(l->state == PS2_NET_LAN_PROBING) {
        /* Somebody has it, or wants it too. */
        if(from == l->offer || (from == 0 && to == l->offer))
            probe(l, 1);
        return;
    }
    if(l->state == PS2_NET_LAN_READY && get16(arp + 6) == 1 && to == l->ip &&
       (from == 0 || in_network(l, from)))
        send_arp(l, arp + 8, 1, l->ip, from);
}

/* The options of an answer, each inside of what came: its kind, or 0. */
static int read_options(const uint8_t *d, size_t size, uint32_t *server, uint32_t *mask,
                        uint32_t *lease) {
    int kind = 0;
    size_t at = DHCP_FIXED;
    while(at < size && d[at] != 255) {
        size_t length;
        if(d[at] == 0) {
            ++at;
            continue;
        }
        if(at + 2 > size || (length = d[at + 1]) > size - at - 2)
            return 0;
        if(d[at] == 53 && length == 1)
            kind = d[at + 2];
        else if(d[at] == 54 && length == 4)
            *server = get32(d + at + 2);
        else if(d[at] == 1 && length == 4)
            *mask = get32(d + at + 2);
        else if(d[at] == 51 && length == 4)
            *lease = get32(d + at + 2);
        at += 2 + length;
    }
    return kind;
}

static void got_dhcp(ps2_net_lan_t *l, const uint8_t *d, size_t size) {
    uint32_t server = 0, mask = 0xFFFFFF00u, lease = 0xFFFFFFFFu, ip;
    int kind;
    if(l->manual || size < DHCP_FIXED + 3 || d[0] != 2 || d[1] != 1 || d[2] != 6 ||
       get32(d + 4) != l->transaction || memcmp(d + 28, l->mac, 6) != 0 ||
       get32(d + 236) != 0x63825363)
        return;
    kind = read_options(d, size, &server, &mask, &lease);
    ip = get32(d + 16);
    if(kind == OFFER && !l->requesting && !l->given && server != 0 && ip != 0) {
        l->offer = ip;
        l->server = server;
        l->requesting = 1;
        send_dhcp(l, REQUEST);
        return;
    }
    if(kind == NAK && l->requesting && !l->given) {
        l->requesting = 0;
        l->asked_at = l->now;
        return;
    }
    /* In a game the address does not change any more. */
    if(kind != ACK || !(l->given ? ip == l->ip : l->requesting && ip == l->offer && !l->kept))
        return;
    l->requesting = 0;
    l->lease_at = l->now;
    l->lease = lease < 120 ? 120 : lease > 1000000 ? 1000000 : lease; /* seconds */
    if(l->given)
        return;
    l->ip = ip;
    l->mask = mask;
    if(!mask_good(mask) || !ps2_net_lan_home(ip) || !in_network(l, ip)) {
        l->ip = 0;
        l->state = PS2_NET_LAN_PUBLIC;
        return;
    }
    l->given = 1;
    l->state = PS2_NET_LAN_READY;
    send_arp(l, NULL, 0, l->ip, l->ip);
}

/* The bytes that a frame carries for a port of this console, or 0. */
static size_t open_udp(const ps2_net_lan_t *l, const uint8_t *frame, size_t size, unsigned *port) {
    const uint8_t *ip = frame + ETHER;
    size_t all, udp;
    if(size < HEAD || ip[0] != 0x45 || ip[9] != 17 || (get16(ip + 6) & 0xBFFF) != 0)
        return 0;
    all = get16(ip + 2);
    udp = get16(ip + 24);
    if(all < IP + UDP || all > size - ETHER || udp != all - IP || udp == UDP ||
       fold(add16(0, ip, IP)) != 0 || (get16(ip + 26) != 0 && udp_sum(ip, udp) != 0))
        return 0;
    (void)l;
    *port = get16(ip + 22);
    return udp - UDP;
}

/* Takes frames until one has a packet for the game: its bytes, or 0. */
static size_t next_packet(ps2_net_lan_t *l, uint8_t *data, size_t room) {
    for(int i = 0; i < PS2_NET_LAN_FRAMES && l->tail != l->head; ++i) {
        const uint32_t at = l->tail % PS2_NET_LAN_FRAMES;
        const uint8_t *frame = l->frames[at], *ip = frame + ETHER;
        size_t size, result = 0;
        unsigned port = 0;
        if(get16(frame + 12) == 0x0806)
            got_arp(l, frame);
        else if((size = open_udp(l, frame, l->size[at], &port)) > 0) {
            const uint32_t from = get32(ip + 12), to = get32(ip + 16);
            if(port == DHCP_CLIENT && get16(ip + 20) == DHCP_SERVER)
                got_dhcp(l, ip + IP + UDP, size);
            else if(port == PS2_NET_LAN_PORT) {
                if(l->state == PS2_NET_LAN_READY && get16(ip + 20) == PS2_NET_LAN_PORT &&
                   ip[8] == 255 && in_network(l, from) && from != l->ip && (frame[6] & 1) == 0 &&
                   (to == l->ip || to == 0xFFFFFFFFu) && data != NULL && size <= room &&
                   (!l->kept || (from == l->peer_ip && memcmp(frame + 6, l->peer_mac, 6) == 0))) {
                    memcpy(data, ip + IP + UDP, size);
                    memcpy(l->from_mac, frame + 6, 6);
                    l->from_ip = from;
                    ++l->taken;
                    result = size;
                } else
                    ++l->refused;
            }
        }
        __atomic_signal_fence(__ATOMIC_SEQ_CST);
        ++l->tail;
        if(result > 0)
            return result;
    }
    return 0;
}

void ps2_net_lan_poll(ps2_net_lan_t *l, uint32_t now_ms) {
    uint32_t wait;
    l->now = now_ms;
    /* Without an address nobody calls receive: its answers are read here. */
    if(l->state != PS2_NET_LAN_READY)
        (void)next_packet(l, NULL, 0);
    wait = now_ms - l->asked_at;
    switch(l->state) {
    case PS2_NET_LAN_ASKING:
        if(wait < (uint32_t)ASK_MS << (l->tries - 1))
            break;
        if(++l->tries > ASK_TRIES)
            probe(l, 0);
        else
            ask(l);
        break;
    case PS2_NET_LAN_PROBING:
        if(wait < PROBE_MS)
            break;
        if(l->tries++ < PROBES) {
            l->asked_at = now_ms;
            send_arp(l, NULL, 0, 0, l->offer);
        } else {
            l->ip = l->offer;
            l->state = PS2_NET_LAN_READY;
            l->asked_at = now_ms;
            send_arp(l, NULL, 0, l->ip, l->ip);
        }
        break;
    case PS2_NET_LAN_READY:
        if(l->manual)
            break;
        if(l->given) { /* half of the time it was given for has gone */
            if(now_ms - l->lease_at >= l->lease * 500u && wait >= RENEW_MS)
                send_dhcp(l, REQUEST);
        } else if(!l->kept && wait >= ASK_AGAIN_MS)
            ask(l);
        break;
    case PS2_NET_LAN_PUBLIC:
        break;
    }
}

int ps2_net_lan_send(ps2_net_lan_t *l, const uint8_t *data, size_t size) {
    if(l->broken || size == 0 || size > PS2_NET_PACKET_MAX)
        return -1;
    if(l->state != PS2_NET_LAN_READY)
        return 0;
    memcpy(l->out + HEAD, data, size);
    return send_udp(l, l->kept ? l->peer_mac : NULL, l->ip, l->kept ? l->peer_ip : 0xFFFFFFFFu,
                    PS2_NET_LAN_PORT, PS2_NET_LAN_PORT, size);
}

int ps2_net_lan_receive(ps2_net_lan_t *l, uint8_t *data, size_t size) {
    return l->broken ? -1 : (int)next_packet(l, data, size);
}

void ps2_net_lan_keep(ps2_net_lan_t *l, int with) {
    l->kept = with && l->from_ip != 0;
    if(l->kept) {
        l->peer_ip = l->from_ip;
        memcpy(l->peer_mac, l->from_mac, 6);
    }
}
