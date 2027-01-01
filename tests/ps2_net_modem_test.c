/* A telephone call and its line, with an exchange, a modem and a clock of
 * their own: no hardware and no network. */
#include "ps2_net_modem.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int modem, dial_tone;      /* it has them */
    unsigned on, off, on2, off2; /* what is heard after dialling */
    unsigned answers, connects, fails; /* ms after the last digit (or the mode), 0 never */
    unsigned slow;             /* ms that a digit takes */
    int fails_left;
    /* what happens */
    int mode, modes;
    unsigned now, since, digit_at, gone_at;
    char dialed[64];
    uint8_t leaving, status;
    unsigned seen;             /* each status that there was */
} exchange_t;

static int x_init(void *c) { return ((exchange_t *)c)->modem; }
static int x_mode(void *c, int answer) {
    exchange_t *x = c;
    x->mode = answer;
    ++x->modes;
    x->since = x->now;
    return 1;
}
static int x_tone(void *c) {
    exchange_t *x = c;
    unsigned at;
    if(x->dialed[0] == '\0')
        return x->dial_tone;
    if(x->on == 0)
        return 0;
    at = (x->now - x->since) % (x->on + x->off + x->on2 + x->off2);
    return at < x->on || (at >= x->on + x->off && at < x->on + x->off + x->on2);
}
static int x_dial(void *c, char digit) {
    exchange_t *x = c;
    const size_t n = strlen(x->dialed);
    if(n > 0 && x->now - x->digit_at < x->slow)
        return 0;
    assert(n + 1 < sizeof x->dialed);
    x->dialed[n] = digit;
    x->since = x->digit_at = x->now;
    return 1;
}
static ps2_net_modem_event_t x_event(void *c) {
    exchange_t *x = c;
    const unsigned at = x->now - x->since;
    if(x->fails != 0 && x->fails_left > 0 && at >= x->fails) {
        --x->fails_left;
        return PS2_NET_MODEM_FAILED;
    }
    if(x->connects != 0 && at >= x->connects)
        return PS2_NET_MODEM_CONNECTED;
    return x->answers != 0 && at >= x->answers ? PS2_NET_MODEM_HEARD : PS2_NET_MODEM_NOTHING;
}
static void x_sleep(void *c, unsigned ms) {
    exchange_t *x = c;
    assert(ms > 0 && ms <= 20);
    x->now += ms;
    x->seen |= 1u << x->status;
    if(x->gone_at != 0 && x->now >= x->gone_at)
        x->leaving = 1;
    assert(x->now < 1000000);
}
static ps2_net_modem_status_t call(exchange_t *x, const char *number) {
    const ps2_net_modem_port_t port = {x, x_init, x_mode, x_tone, x_dial, x_event, x_sleep};
    return ps2_net_modem_call(&port, number, &x->status, &x->leaving);
}
#define HAS(x, s) (((x).seen >> (s)) & 1)

static void test_calls(void) {
    const exchange_t good = {.modem = 1, .dial_tone = 1, .on = 1500, .off = 3000, .slow = 160,
                             .answers = 12000, .connects = 27000};
    exchange_t x = good;
    assert(call(&x, "0,91*5#") == PS2_NET_MODEM_OPEN && strcmp(x.dialed, "091*5#") == 0);
    assert(HAS(x, PS2_NET_MODEM_TONE) && HAS(x, PS2_NET_MODEM_DIALING) &&
           HAS(x, PS2_NET_MODEM_CALLING) && HAS(x, PS2_NET_MODEM_JOINING) && x.mode == 0);
    x = good;
    assert(call(&x, "12") == PS2_NET_MODEM_OPEN && strcmp(x.dialed, "12") == 0);
    x = good;
    x.modem = 0;
    assert(call(&x, "12") == PS2_NET_MODEM_NO_MODEM && call(&x, NULL) == PS2_NET_MODEM_NO_MODEM);
    x = good;
    x.dial_tone = 0;
    assert(call(&x, "12") == PS2_NET_MODEM_NO_TONE && x.dialed[0] == '\0' && x.now < 7000);
    x = good;
    x.connects = 0;
    x.answers = 0;
    assert(call(&x, "12") == PS2_NET_MODEM_NO_ANSWER && x.now > 60000 && x.now < 70000);
    x = good;
    x.connects = 0;
    x.fails = 40000;
    x.fails_left = 1;
    assert(call(&x, "12") == PS2_NET_MODEM_NO_CARRIER);
    x.now = x.since = 0;
    x = good;
    x.connects = 0; /* a driver that never says anything */
    assert(call(&x, "12") == PS2_NET_MODEM_NO_CARRIER);
    x = good;
    x.slow = 100000; /* the second digit never goes */
    assert(call(&x, "12") == PS2_NET_MODEM_NO_CARRIER);
    /* Engaged in several countries, and what is not. */
    {
        static const unsigned busy[][4] = {{500, 500}, {375, 375}, {250, 250}, {200, 200},
                                           {480, 480}, {500, 250}};
        static const unsigned rings[][4] = {{1500, 3000}, {2000, 4000}, {1000, 4000}, {400, 200, 400, 2000},
                                            {1000, 5000}, {0}, {100000, 1}};
        for(size_t i = 0; i < sizeof busy / sizeof *busy; ++i) {
            x = good;
            x.answers = x.connects = 0;
            x.on = busy[i][0]; x.off = busy[i][1]; x.on2 = x.off2 = 0;
            assert(call(&x, "12") == PS2_NET_MODEM_BUSY && x.now < 8000);
        }
        for(size_t i = 0; i < sizeof rings / sizeof *rings; ++i) {
            x = good;
            x.answers = 50000; x.connects = 65000;
            x.on = rings[i][0]; x.off = rings[i][1]; x.on2 = rings[i][2]; x.off2 = rings[i][3];
            assert(call(&x, "12") == PS2_NET_MODEM_OPEN);
        }
    }
    /* It waits for a call; a person who hangs up does not end it. */
    x = good;
    x.dial_tone = 0;
    x.answers = 200000;
    x.connects = 0;
    x.fails = 225000;
    x.fails_left = 2;
    x.gone_at = 600000;
    assert(call(&x, NULL) == PS2_NET_MODEM_CLOSED && x.modes == 3 && x.mode == 1);
    x = good;
    x.answers = 300000;
    x.connects = 315000;
    assert(call(&x, NULL) == PS2_NET_MODEM_OPEN && HAS(x, PS2_NET_MODEM_WAITING) &&
           !HAS(x, PS2_NET_MODEM_NO_ANSWER) && x.dialed[0] == '\0');
    /* Nobody wants it any more, at any moment: it stops at once. */
    for(unsigned at = 20; at < 28000; at += 20) {
        x = good;
        x.gone_at = at;
        assert(call(&x, "0,91") == PS2_NET_MODEM_CLOSED && x.now <= at + 20);
    }
    /* What is not a number. */
    assert(ps2_net_modem_number_valid("0912345678") && ps2_net_modem_number_valid("*70,12"));
    assert(!ps2_net_modem_number_valid("") && !ps2_net_modem_number_valid(",*#") &&
           !ps2_net_modem_number_valid("12a") && !ps2_net_modem_number_valid("91 2") &&
           !ps2_net_modem_number_valid("123456789012345678901234"));
    x = good;
    assert(call(&x, "") == PS2_NET_MODEM_NO_NUMBER && x.modes == 0);
}

static unsigned luck = 1;
static unsigned draw(unsigned limit) {
    luck = luck * 1103515245u + 12345u;
    return (luck >> 8) % limit;
}

static ps2_net_modem_line_t a, b;

/* `errors` bytes of each 10000 are spoilt; 0 none. */
static unsigned pass(ps2_net_modem_line_t *from, ps2_net_modem_line_t *to, unsigned bytes,
                     unsigned errors) {
    unsigned n = 0;
    int byte;
    for(; n < bytes && (byte = ps2_net_modem_line_take(from)) >= 0; ++n)
        ps2_net_modem_line_give(to, (uint8_t)(draw(10000) < errors ? byte ^ (1 << draw(8)) : byte));
    return n;
}

static void test_line(void) {
    uint8_t packet[PS2_NET_PACKET_MAX], got[PS2_NET_PACKET_MAX];
    int size = 0, whole = 0;
    /* One of each size arrives as it was. */
    ps2_net_modem_line_start(&a, 33600);
    ps2_net_modem_line_start(&b, 33600);
    for(int n = 1; n <= PS2_NET_PACKET_MAX; ++n) {
        for(int i = 0; i < n; ++i)
            packet[i] = n == PS2_NET_PACKET_MAX ? 0x7E : (uint8_t)draw(256);
        assert(ps2_net_modem_line_send(&a, packet, (size_t)n) == 1);
        (void)pass(&a, &b, 100000, 0);
        assert(ps2_net_modem_line_receive(&b, got, sizeof got) == n &&
               memcmp(packet, got, (size_t)n) == 0);
        assert(ps2_net_modem_line_receive(&b, got, sizeof got) == 0);
    }
    assert(ps2_net_modem_line_send(&a, packet, 0) == -1 &&
           ps2_net_modem_line_send(&a, packet, sizeof packet + 1) == -1);
    /* What waits is never much: at any speed, a new packet is out soon. */
    for(uint32_t rate = 1200; rate <= 33600; rate *= 2) {
        uint32_t most = 0;
        ps2_net_modem_line_start(&a, rate);
        ps2_net_modem_line_start(&b, rate);
        for(int ms = 0; ms < 20000; ms += 10) {
            (void)ps2_net_modem_line_send(&a, packet, 60);
            most = a.out_head - a.out_tail > most ? a.out_head - a.out_tail : most;
            (void)pass(&a, &b, rate / 1000, 0);
        }
        assert(a.refused > 0 && most * 10000 / rate <= 250 + 140 * 10000 / rate);
    }
    /* With errors a packet comes whole or does not come. */
    ps2_net_modem_line_start(&a, 33600);
    ps2_net_modem_line_start(&b, 33600);
    for(int n = 0; n < 20000; ++n) {
        const unsigned bytes = 1 + draw(100);
        for(unsigned i = 0; i < bytes; ++i)
            packet[i] = (uint8_t)(i == 0 ? bytes : (bytes * 31 + i) ^ (i % 7 == 0 ? 0x7E : 0));
        assert(ps2_net_modem_line_send(&a, packet, bytes) == 1);
        (void)pass(&a, &b, 100000, 50);
        while((size = ps2_net_modem_line_receive(&b, got, sizeof got)) > 0) {
            assert(got[0] == size);
            for(int i = 1; i < size; ++i)
                assert(got[i] == (uint8_t)((size * 31 + i) ^ (i % 7 == 0 ? 0x7E : 0)));
            ++whole;
        }
    }
    assert(whole > 12000 && b.wire.bad > 1000 && b.lost == 0);
    /* Anything that a stranger may send, and more than there is room for. */
    for(int i = 0; i < 2000000; ++i) {
        ps2_net_modem_line_give(&b, (uint8_t)(draw(50) == 0 ? 0x7E : draw(256)));
        if(draw(3000) == 0)
            while((size = ps2_net_modem_line_receive(&b, got, sizeof got)) > 0)
                assert(size <= (int)sizeof got);
        assert(b.in_head - b.in_tail <= PS2_NET_MODEM_IN);
    }
    for(int i = 0; i < 3 * PS2_NET_MODEM_IN; ++i)
        ps2_net_modem_line_give(&b, 0x11);
    assert(b.lost > 0);
    while(ps2_net_modem_line_receive(&b, got, sizeof got) > 0) {}
    ps2_net_modem_line_start(&a, 33600);
    assert(ps2_net_modem_line_send(&a, packet, 60) == 1);
    ps2_net_modem_line_give(&b, 0x7E);
    (void)pass(&a, &b, 100000, 0);
    while((size = ps2_net_modem_line_receive(&b, got, sizeof got)) == 0 && b.in_tail != b.in_head) {}
    assert(size == 60); /* and it goes on afterwards */
}

int main(void) {
    test_calls();
    test_line();
    puts("ps2_net_modem_test passed");
    return 0;
}
