/* The network of a house in memory: consoles, a router that gives addresses
 * and neighbours that lie. And the line of bytes of the cable, spoilt. */
#include "ps2_net_lan.h"
#include "ps2_net_wire.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { CONSOLES = 3, HELD = 64 };
typedef struct { int size; uint8_t data[1514]; } frame_t;

static ps2_net_lan_t lan[CONSOLES];
static int plugged[CONSOLES];
static uint32_t now, seed = 1;
static frame_t last, dhcp_seen;
static long frames;
/* The router: 0 none; its pool, mask and time. */
static uint32_t pool, pool_mask, lease_s;
static int silent_after_offer;

static uint32_t draw(uint32_t limit) {
    seed = seed * 1103515245u + 12345u;
    return (seed >> 8) % limit;
}
static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}
static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static void put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static unsigned sum16(uint32_t sum, const uint8_t *p, int size) {
    for(int i = 0; i < size; ++i)
        sum += i & 1 ? p[i] : (uint32_t)p[i] << 8;
    while(sum >> 16)
        sum = (sum & 0xFFFF) + (sum >> 16);
    return ~sum & 0xFFFF;
}

/* Written apart from the code it tests. */
static int udp(uint8_t *f, const uint8_t *to, const uint8_t *from, uint32_t src, uint32_t dst,
               int sport, int dport, const uint8_t *data, int size) {
    uint8_t pseudo[12];
    memcpy(f, to, 6); memcpy(f + 6, from, 6); put16(f + 12, 0x0800);
    memset(f + 14, 0, 28);
    f[14] = 0x45; put16(f + 16, (unsigned)(28 + size)); f[22] = 255; f[23] = 17;
    put32(f + 26, src); put32(f + 30, dst);
    put16(f + 24, sum16(0, f + 14, 20));
    put16(f + 34, (unsigned)sport); put16(f + 36, (unsigned)dport); put16(f + 38, (unsigned)(8 + size));
    memmove(f + 42, data, (size_t)size);
    memcpy(pseudo, f + 26, 8); pseudo[8] = 0; pseudo[9] = 17; put16(pseudo + 10, (unsigned)(8 + size));
    {
        uint32_t sum = ~sum16(0, pseudo, 12) & 0xFFFF;
        put16(f + 40, sum16(sum, f + 34, 8 + size));
    }
    return 42 + size;
}

static const uint8_t router_mac[6] = {2, 0, 0, 0, 0, 0xFE}, all[6] = {255, 255, 255, 255, 255, 255};

static void router(const uint8_t *f, int size) {
    uint8_t d[300] = {0}, out[600];
    const uint8_t *q = f + 42;
    int n = 240, kind;
    if(pool == 0 || size < 42 + 243 || f[12] != 8 || f[13] != 0 || f[23] != 17 || f[36] != 0 || f[37] != 67)
        return;
    assert(q[0] == 1 && get32(q + 236) == 0x63825363 && q[240] == 53);
    kind = q[242];
    memcpy(&dhcp_seen, &last, sizeof last);
    if(silent_after_offer && kind == 3)
        return;
    d[0] = 2; d[1] = 1; d[2] = 6;
    memcpy(d + 4, q + 4, 4);
    put32(d + 16, pool + q[33]); /* the last byte of the hardware address */
    memcpy(d + 28, q + 28, 6);
    put32(d + 236, 0x63825363);
    d[n++] = 53; d[n++] = 1; d[n++] = kind == 1 ? 2 : 5;
    d[n++] = 54; d[n++] = 4; put32(d + n, pool + 1); n += 4;
    d[n++] = 1; d[n++] = 4; put32(d + n, pool_mask); n += 4;
    d[n++] = 51; d[n++] = 4; put32(d + n, lease_s); n += 4;
    d[n++] = 255;
    size = udp(out, all, router_mac, pool + 1, 0xFFFFFFFFu, 67, 68, d, 300);
    for(int i = 0; i < CONSOLES; ++i)
        if(plugged[i])
            ps2_net_lan_frame(&lan[i], out, (size_t)size);
}

static int wire(void *context, const uint8_t *frame, size_t size) {
    const int who = (int)((ps2_net_lan_t *)context - lan);
    assert(size >= 60 && size <= PS2_NET_LAN_FRAME && ((uintptr_t)frame & 31) == 0);
    last.size = (int)size;
    memcpy(last.data, frame, size);
    ++frames;
    if(!plugged[who])
        return 1;
    for(int i = 0; i < CONSOLES; ++i)
        if(i != who && plugged[i])
            ps2_net_lan_frame(&lan[i], frame, size);
    router(frame, (int)size);
    return 1;
}

static void start(int i, uint32_t ip, uint32_t mask) {
    const uint8_t mac[6] = {0, 0xD0, 0xF1, 1, 2, (uint8_t)(10 + i)};
    lan[i].transmit = wire;
    lan[i].context = &lan[i];
    plugged[i] = 1;
    ps2_net_lan_start(&lan[i], mac, ip, mask, 1000u + (unsigned)i + seed, now);
}
static void run(int ms) {
    uint8_t data[PS2_NET_PACKET_MAX];
    for(int t = 0; t < ms; t += 20) {
        now += 20;
        for(int i = 0; i < CONSOLES; ++i)
            if(plugged[i]) {
                ps2_net_lan_poll(&lan[i], now);
                while(ps2_net_lan_receive(&lan[i], data, sizeof data) > 0) {}
            }
    }
}
static void unplug(void) { memset(plugged, 0, sizeof plugged); }

static void test_addresses(void) {
    uint8_t data[PS2_NET_PACKET_MAX], got[PS2_NET_PACKET_MAX];
    /* From a router. */
    pool = 0xC0A80100; pool_mask = 0xFFFFFF00; lease_s = 3600;
    start(0, 0, 0); start(1, 0, 0);
    run(200);
    assert(lan[0].state == PS2_NET_LAN_READY && lan[0].ip == 0xC0A8010A && lan[0].mask == pool_mask);
    assert(lan[1].state == PS2_NET_LAN_READY && lan[1].ip == 0xC0A8010B);
    /* Every size, to everybody and then only to one. */
    for(int k = 0; k < 2; ++k) {
        for(int size = 1; size <= PS2_NET_PACKET_MAX; ++size) {
            for(int i = 0; i < size; ++i)
                data[i] = (uint8_t)draw(256);
            assert(ps2_net_lan_send(&lan[0], data, (size_t)size) == 1);
            assert(ps2_net_lan_receive(&lan[1], got, sizeof got) == size && memcmp(got, data, (size_t)size) == 0);
        }
        assert(ps2_net_lan_send(&lan[1], data, 5) == 1 && ps2_net_lan_receive(&lan[0], got, sizeof got) == 5);
        assert((last.data[0] == 255) == (k == 0));
        ps2_net_lan_keep(&lan[0], 1); ps2_net_lan_keep(&lan[1], 1);
    }
    /* One that is kept does not hear a third, until it is let go. */
    start(2, 0, 0);
    run(200);
    assert(ps2_net_lan_send(&lan[2], data, 9) == 1 && ps2_net_lan_receive(&lan[0], got, sizeof got) == 0);
    ps2_net_lan_keep(&lan[0], 0);
    assert(ps2_net_lan_send(&lan[2], data, 9) == 1 && ps2_net_lan_receive(&lan[0], got, sizeof got) == 9);
    /* The address is asked for again at half of its time, and it stays. */
    dhcp_seen.size = 0;
    run(1790000);
    assert(dhcp_seen.size == 0);
    run(20000);
    assert(dhcp_seen.size > 0 && dhcp_seen.data[42 + 242] == 3 && get32(dhcp_seen.data + 42 + 12) != 0);
    assert(lan[0].ip == 0xC0A8010A && now - lan[0].lease_at < 40000);
    unplug();

    /* Nobody gives one: link-local, never the same. */
    pool = 0;
    start(0, 0, 0); start(1, 0, 0);
    run(17000);
    assert(lan[0].state == PS2_NET_LAN_READY && lan[0].ip >> 16 == 0xA9FE && lan[0].mask == 0xFFFF0000);
    assert(lan[1].state == PS2_NET_LAN_READY && lan[1].ip != lan[0].ip);
    assert(ps2_net_lan_send(&lan[0], data, 70) == 1 && ps2_net_lan_receive(&lan[1], got, sizeof got) == 70);
    { /* a third that wants the address of the first takes another */
        const uint32_t taken = lan[0].ip;
        start(2, 0, 0);
        run(15100);
        assert(lan[2].state == PS2_NET_LAN_PROBING);
        lan[2].offer = taken;
        lan[2].tries = 0;
        run(3000);
        assert(lan[2].state == PS2_NET_LAN_READY && lan[2].ip != taken && lan[0].ip == taken);
    }
    /* A router that wakes up later gives them theirs, unless they are playing. */
    pool = 0x0A000000; pool_mask = 0xFF000000;
    assert(ps2_net_lan_send(&lan[0], data, 70) == 1);
    assert(ps2_net_lan_receive(&lan[1], got, sizeof got) == 70);
    ps2_net_lan_keep(&lan[1], 1);
    run(40000);
    assert(lan[0].ip == 0x0A00000A && lan[1].ip >> 16 == 0xA9FE);
    unplug();

    /* One that offers and then says nothing. */
    silent_after_offer = 1;
    start(0, 0, 0);
    run(17000);
    assert(lan[0].state == PS2_NET_LAN_READY && lan[0].ip >> 16 == 0xA9FE);
    silent_after_offer = 0;
    unplug();
    /* An address of the Internet, or a mask without sense, is not used. */
    pool = 0x08080800; pool_mask = 0xFFFFFF00;
    start(0, 0, 0);
    run(500);
    assert(lan[0].state == PS2_NET_LAN_PUBLIC && ps2_net_lan_send(&lan[0], data, 10) == 0);
    unplug();
    pool = 0xC0A80100; pool_mask = 0xFF00FF00;
    start(0, 0, 0);
    run(500);
    assert(lan[0].state == PS2_NET_LAN_PUBLIC);
    unplug();
    /* By hand. */
    start(0, 0xC0A80005, 0xFFFFFF00); start(1, 0xC0A80006, 0xFFFFFF00); start(2, 0xC0A80106, 0xFFFFFF00);
    assert(lan[0].state == PS2_NET_LAN_READY);
    run(100);
    assert(ps2_net_lan_send(&lan[0], data, 70) == 1 && ps2_net_lan_receive(&lan[1], got, sizeof got) == 70 &&
           ps2_net_lan_receive(&lan[2], got, sizeof got) == 0);
    unplug();
    start(0, 0x08080808, 0xFFFFFF00);
    assert(lan[0].state == PS2_NET_LAN_PUBLIC);
    start(0, 0xC0A80000, 0xFFFFFF00);
    assert(lan[0].state == PS2_NET_LAN_PUBLIC);
    unplug();
}

/* Each of these is right but for one thing. */
static void test_strangers(void) {
    uint8_t f[600], data[100], got[PS2_NET_PACKET_MAX];
    const uint8_t you[6] = {2, 0, 0, 0, 0, 9}, *me = lan[0].mac;
    const uint32_t mine = 0xC0A80005, your = 0xC0A80007;
    const int port = PS2_NET_LAN_PORT;
    int size;
    memset(data, 7, sizeof data);
    start(0, mine, 0xFFFFFF00);
    run(20);
#define GOES(expected, ...) do { \
        size = udp(f, me, you, your, mine, port, port, data, 100); \
        __VA_ARGS__; \
        ps2_net_lan_frame(&lan[0], f, (size_t)size); \
        assert(ps2_net_lan_receive(&lan[0], got, sizeof got) == (expected)); \
    } while(0)
    GOES(100, (void)0);
    GOES(100, size += 18);                                                    /* padding */
    GOES(100, f[40] = f[41] = 0);                                             /* no check */
    GOES(100, size = udp(f, all, you, your, 0xFFFFFFFFu, port, port, data, 100));
    GOES(0, size = udp(f, me, you, 0x08080808, mine, port, port, data, 100)); /* from outside */
    GOES(0, size = udp(f, me, you, 0xC0A80107, mine, port, port, data, 100)); /* the next street */
    GOES(0, size = udp(f, me, you, mine, mine, port, port, data, 100));       /* from itself */
    GOES(0, size = udp(f, me, you, 0xC0A800FF, mine, port, port, data, 100));
    GOES(0, size = udp(f, me, you, 0, mine, port, port, data, 100));
    GOES(0, size = udp(f, me, you, your, 0xC0A80006, port, port, data, 100));
    GOES(0, size = udp(f, me, you, your, mine, 53, port, data, 100));
    GOES(0, size = udp(f, me, you, your, mine, port, port + 1, data, 100));
    GOES(0, f[0] = 2);                                                        /* another's */
    GOES(0, f[22] = 254; put16(f + 24, 0); put16(f + 24, sum16(0, f + 14, 20))); /* by a router */
    GOES(0, f[20] = 0x20; put16(f + 24, 0); put16(f + 24, sum16(0, f + 14, 20))); /* a piece */
    GOES(0, f[50] ^= 1);
    GOES(0, f[24] ^= 1);
    GOES(0, --size);
    GOES(0, size = 41);
    GOES(0, size = 0);
    GOES(0, put16(f + 38, 200));
    GOES(0, put16(f + 16, 28); put16(f + 38, 8); put16(f + 24, 0); put16(f + 24, sum16(0, f + 14, 20)); f[40] = f[41] = 0);
    /* A mask wider than the house: addresses of the Internet stay out of it. */
    unplug();
    start(0, mine, 0xFF000000);
    run(20);
    GOES(100, (void)0);
    GOES(0, size = udp(f, me, you, 0xC0050607, mine, port, port, data, 100));
    { /* nor is one of them told where this console is */
        uint8_t ask[60] = {0};
        const uint8_t head[8] = {0, 1, 8, 0, 6, 4, 0, 1};
        const long sent = frames;
        memcpy(ask, all, 6); memcpy(ask + 6, you, 6); put16(ask + 12, 0x0806);
        memcpy(ask + 14, head, 8); memcpy(ask + 22, you, 6);
        put32(ask + 28, your); put32(ask + 38, mine);
        ps2_net_lan_frame(&lan[0], ask, sizeof ask);
        assert(ps2_net_lan_receive(&lan[0], got, sizeof got) == 0 && frames == sent + 1);
        put32(ask + 28, 0xC0050607);
        ps2_net_lan_frame(&lan[0], ask, sizeof ask);
        assert(ps2_net_lan_receive(&lan[0], got, sizeof got) == 0 && frames == sent + 1);
    }
#undef GOES
    /* More than it can hold is lost, and nothing else happens. */
    size = udp(f, me, you, your, mine, port, port, data, 100);
    for(int i = 0; i < 1000; ++i)
        ps2_net_lan_frame(&lan[0], f, (size_t)size);
    for(int i = 0; i < PS2_NET_LAN_FRAMES; ++i)
        assert(ps2_net_lan_receive(&lan[0], got, sizeof got) == 100);
    assert(ps2_net_lan_receive(&lan[0], got, sizeof got) == 0 && lan[0].dropped == 1000 - PS2_NET_LAN_FRAMES);
    unplug();
}

/* Spoilt frames of all kinds, in memory of their exact size. */
static void test_noise(int count) {
    static frame_t kept[HELD];
    int held = 0;
    long given = 0, taken = 0;
    uint8_t got[PS2_NET_PACKET_MAX];
    pool = 0xC0A80100; pool_mask = 0xFFFFFF00; lease_s = 3600;
    for(int i = 0; i < count; ++i) {
        uint8_t *exact;
        frame_t *f;
        size_t size;
        if(i % 50 == 0) {
            pool = draw(4) == 0 ? 0 : 0xC0A80100;
            start(0, 0, 0);
            start(1, 0, 0);
        }
        now += draw(400);
        for(int k = 0; k < 2; ++k) {
            ps2_net_lan_poll(&lan[k], now);
            if(ps2_net_lan_send(&lan[k], got, 1 + draw(300)) == 1 && draw(3) == 0)
                ps2_net_lan_keep(&lan[k], (int)draw(2));
        }
        if(last.size > 0)
            kept[held++ % HELD] = last;
        { /* an answer of the router to this one, now and then */
            uint8_t d[300] = {2, 1, 6};
            int n = 240;
            put32(d + 4, lan[0].transaction);
            put32(d + 16, 0xC0A80100 + draw(256));
            memcpy(d + 28, lan[0].mac, 6);
            put32(d + 236, 0x63825363);
            while(n < 290) {
                static const uint8_t kinds[] = {53, 54, 1, 51, 0, 255, 61};
                d[n++] = kinds[draw(7)];
                d[n++] = (uint8_t)(draw(3) ? 4 : draw(3) ? 1 : draw(256));
                for(int k = 0; k < 4; ++k)
                    d[n++] = (uint8_t)(draw(2) ? draw(6) : draw(256));
            }
            f = &kept[held++ % HELD];
            f->size = udp(f->data, all, router_mac, 0xC0A80101, 0xFFFFFFFFu, 67, 68, d, 200 + (int)draw(101));
        }
        f = &kept[draw((uint32_t)(held < HELD ? held : HELD))];
        size = draw(6) == 0 ? draw(1515) : (size_t)f->size;
        exact = calloc(1, size + 1);
        memcpy(exact, f->data, size < (size_t)f->size ? size : (size_t)f->size);
        exact = realloc(exact, size > 0 ? size : 1);
        for(uint32_t k = draw(4); k > 0 && size > 0; --k)
            exact[draw((uint32_t)size)] = (uint8_t)draw(256);
        if(size >= 42 && draw(2)) { /* with the checks right */
            put16(exact + 24, 0);
            put16(exact + 24, sum16(0, exact + 14, 20));
            put16(exact + 40, 0);
        }
        for(int k = 0; k < 2; ++k) {
            ps2_net_lan_frame(&lan[k], exact, size);
            while(ps2_net_lan_receive(&lan[k], got, 1 + draw(PS2_NET_PACKET_MAX)) > 0)
                ++taken;
            assert(lan[k].ip == 0 || ps2_net_lan_home(lan[k].ip));
            assert(lan[k].head - lan[k].tail <= PS2_NET_LAN_FRAMES);
            given += lan[k].given;
        }
        free(exact);
    }
    assert(taken > 1000 && given > 1000);
    unplug();
}

static void test_line(int count) {
    static ps2_net_wire_t w;
    static uint8_t packet[PS2_NET_PACKET_MAX], line[PS2_NET_WIRE_MAX + 64];
    long good = 0, sent = 0;
    memset(packet, 0x7E, sizeof packet); /* the longest */
    assert(ps2_net_wire_write(packet, sizeof packet, line, PS2_NET_WIRE_MAX) <= PS2_NET_WIRE_MAX);
    assert(ps2_net_wire_write(packet, 0, line, sizeof line) == 0);
    assert(ps2_net_wire_write(packet, sizeof packet + 1, line, sizeof line) == 0);
    for(int i = 0; i < count; ++i) {
        const size_t size = 1 + draw(i % 5 == 0 ? PS2_NET_PACKET_MAX : 60);
        const int spoilt = draw(4) == 0;
        size_t bytes;
        int found = 0;
        for(size_t k = 0; k < size; ++k)
            packet[k] = (uint8_t)(draw(3) ? draw(256) : 0x7D + draw(2));
        bytes = ps2_net_wire_write(packet, size, line, PS2_NET_WIRE_MAX);
        assert(bytes >= size + 6);
        {
            uint8_t *exact = malloc(bytes);
            assert(ps2_net_wire_write(packet, size, exact, bytes) == bytes);
            assert(ps2_net_wire_write(packet, size, exact, bytes - 1) == 0);
            free(exact);
        }
        if(spoilt)
            for(uint32_t k = 1 + draw(3); k > 0; --k) {
                const size_t at = draw((uint32_t)bytes);
                if(draw(3) == 0 && bytes > 1)
                    memmove(line + at, line + at + 1, --bytes - at);
                else
                    line[at] ^= (uint8_t)(1 + draw(255));
            }
        for(size_t k = 0; k < bytes; ++k) {
            const int got = ps2_net_wire_read(&w, line[k]);
            assert(got >= 0 && got <= PS2_NET_PACKET_MAX);
            if(got > 0) {
                assert((size_t)got == size && memcmp(w.data, packet, size) == 0);
                ++found;
            }
        }
        assert(found <= 1 && (spoilt || found == 1));
        good += found;
        ++sent;
        for(uint32_t k = draw(3) ? 0 : draw(2000); k > 0; --k) /* noise in between */
            assert(ps2_net_wire_read(&w, (uint8_t)(draw(200) ? draw(0x7D) : draw(256))) == 0);
        (void)ps2_net_wire_read(&w, 0x7E);
    }
    printf("line: %ld sent, %ld whole, %u bad\n", sent, good, (unsigned)w.bad);
}

int main(int argc, char **argv) {
    const int count = argc > 1 ? atoi(argv[1]) : 300000;
    test_addresses();
    test_strangers();
    test_noise(count);
    test_line(count / 10);
    printf("ps2_net_lan_test passed, %ld frames\n", frames);
    return 0;
}
