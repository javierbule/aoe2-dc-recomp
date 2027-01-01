/* A disc of its own, not part of the game: opens a transport (NET_TEST_LAN,
 * NET_TEST_MODEM with the number to call or "" to wait, or the cable), talks to the same program at the other console and says how much
 * memory it took and gave back. Build with mk/net_disc.sh. */
#include "dc_net_cable.h"
#ifdef NET_TEST_LAN
#include "dc_net_lan.h"
#endif
#ifdef NET_TEST_MODEM
#include "dc_net_modem.h"
static dc_net_modem_t modem = {.number = NET_TEST_MODEM};
static int doing = -1;
#endif
#include "ps2_net_bytes.h"

#include <kos/init.h>
#include <kos/thread.h>
#include <kos/timer.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>

KOS_INIT_FLAGS(INIT_DEFAULT);

#ifndef NET_TEST_SECONDS
#define NET_TEST_SECONDS 20
#endif

static unsigned used(void) { return (unsigned)mallinfo().uordblks; }

/* Number, last one heard, clock, clock heard, then bytes that follow from it. */
static size_t fill(uint8_t *data, uint32_t number, uint32_t heard, uint32_t now, uint32_t echo) {
    const size_t size = 16 + number * 37u % (PS2_NET_PACKET_MAX - 16 + 1);
    ps2_net_put32(data, number);
    ps2_net_put32(data + 4, heard);
    ps2_net_put32(data + 8, now);
    ps2_net_put32(data + 12, echo);
    for(size_t i = 16; i < size; ++i)
        data[i] = (uint8_t)(number * 7u + i * 13u);
    return size;
}

static void round_of(ps2_net_link_t link, int round) {
    static uint8_t data[PS2_NET_PACKET_MAX], want[PS2_NET_PACKET_MAX];
    uint32_t number = 0, heard = 0, wrong = 0, got = 0, full = 0, echo = 0, echo_at = 0, ping = 0,
             pings = 0, worst = 0, bytes = 0;
    const unsigned before = used();
    unsigned open;
    uint64_t begin, next, now, up = 0;
    uint64_t t0 = timer_us_gettime64();
    const int rc = link.open(link.context);
    const unsigned opening = (unsigned)(timer_us_gettime64() - t0);
    begin = next = timer_ms_gettime64();
    open = used();
    while(rc > 0 && (now = timer_ms_gettime64()) - (up != 0 ? up : begin) <
                        (up != 0 ? NET_TEST_SECONDS : 120) * 1000u) {
        int size;
#ifdef NET_TEST_MODEM
        if(doing != (int)dc_net_modem_status(&modem)) {
            doing = (int)dc_net_modem_status(&modem);
            printf("NET modem %d after %d ms\n", doing, (int)(now - begin));
        }
#endif
        const ps2_net_link_state_t state = link.state(link.context);
        if(state == PS2_NET_LINK_DOWN)
            break;
        if(state == PS2_NET_LINK_UP && up == 0) {
            up = now;
            open = used();
        }
        if(state == PS2_NET_LINK_UP && now >= next) {
            const size_t out = fill(data, ++number, heard, (uint32_t)now,
                                    echo != 0 ? echo + (uint32_t)now - echo_at : 0);
            t0 = timer_us_gettime64();
            if(link.send(link.context, data, out) != 1)
                ++full;
            t0 = timer_us_gettime64() - t0;
            worst = t0 > worst ? (uint32_t)t0 : worst;
            next = now + 100;
        }
        while((size = link.receive(link.context, data, sizeof data)) > 0) {
            const uint32_t from = size >= 16 ? ps2_net_get32(data) : 0;
            if(from == 0 || fill(want, from, ps2_net_get32(data + 4), ps2_net_get32(data + 8),
                                 ps2_net_get32(data + 12)) != (size_t)size ||
               memcmp(data, want, (size_t)size) != 0) {
                ++wrong;
                continue;
            }
            if(link.keep != NULL && got == 0)
                link.keep(link.context, 1);
            ++got;
            bytes += (uint32_t)size;
            heard = from;
            echo = ps2_net_get32(data + 8);
            echo_at = (uint32_t)now;
            if(ps2_net_get32(data + 12) != 0) {
                ping += (uint32_t)now - ps2_net_get32(data + 12);
                ++pings;
            }
        }
        thd_sleep(5);
    }
#ifdef NET_TEST_MODEM
    {
        const dc_net_modem_counts_t c = dc_net_modem_counts(&modem);
        printf("NET modem %lu bits, good %lu bad %lu lost %lu refused %lu\n", (unsigned long)c.rate,
               (unsigned long)c.good, (unsigned long)c.bad, (unsigned long)c.lost,
               (unsigned long)c.refused);
    }
#endif
    link.close(link.context);
#ifdef NET_TEST_MODEM
    thd_sleep(8000); /* it hangs up by itself */
#endif
    printf("NET round %d rc %d opening %u us, up after %d ms; sent %lu (%lu no room, worst %lu us), "
           "got %lu (last %lu, wrong %lu, %lu bytes), ping %lu ms; memory %u -> %u -> %u\n",
           round, rc, opening, up != 0 ? (int)(up - begin) : -1, (unsigned long)number,
           (unsigned long)full, (unsigned long)worst, (unsigned long)got, (unsigned long)heard,
           (unsigned long)wrong, (unsigned long)bytes,
           (unsigned long)(pings != 0 ? ping / pings : 0), before, open, used());
}

int main(void) {
    printf("NET begins\n");
    for(int round = 1; round <= 3; ++round) {
#ifdef NET_TEST_LAN
        static dc_net_lan_t lan;
        round_of(dc_net_lan_link(&lan), round);
#elif defined NET_TEST_MODEM
        round_of(dc_net_modem_link(&modem), round);
#else
        static dc_net_cable_t cable;
        round_of(dc_net_cable_link(&cable), round);
#endif
        thd_sleep(1000);
    }
    printf("MT DONE\n");
    for(;;)
        thd_sleep(1000);
}
