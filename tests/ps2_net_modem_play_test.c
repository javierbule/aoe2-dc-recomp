/* Two people play a random map over a telephone line: slow, late, that spoils
 * bytes, stops while the modems agree on another speed, or is cut. The consoles
 * and their clock are those of ps2_net_test.c. No network is used. */
#define main other_main
#include "ps2_net_test.c"
#undef main
#include "ps2_net_modem.h"

typedef struct {
    uint32_t rate;       /* bits per second */
    int delay, errors;   /* ms; spoilt bytes in 100000 */
    uint32_t stops, stops_ms, rate_after; /* when it is silent, and the speed then */
    uint32_t cut;        /* ms from the start, 0 never */
} phone_t;
static phone_t phone;

typedef struct {
    ps2_net_modem_line_t line;
    pipe_line_t *wire;
    uint32_t begun, last, credit, most;
    long bytes;
} modem_t;
static modem_t modem;

static uint32_t phone_rate(const modem_t *m) {
    const uint32_t at = clock_ms() - m->begun;
    if(phone.stops == 0 || at < phone.stops)
        return phone.rate;
    return at - phone.stops < phone.stops_ms ? 0 : phone.rate_after;
}

/* Never two pieces in the same millisecond: they could change places. */
static void phone_pump(modem_t *m) {
    const uint32_t at = clock_ms(), rate = phone_rate(m);
    uint8_t piece[PS2_NET_PACKET_MAX];
    size_t n = 0;
    int byte, size;
    if(rate != 0)
        m->line.rate = rate;
    if(at != m->last) {
        m->credit += (at - m->last) * rate;
        if(m->credit > 40 * 10000) /* the modem holds back only a few */
            m->credit = 40 * 10000;
        m->last = at;
        for(; m->credit >= 10000 && n < sizeof piece &&
              (byte = ps2_net_modem_line_take(&m->line)) >= 0; m->credit -= 10000)
            piece[n++] = (uint8_t)(chance(m->wire, 100000) < phone.errors ?
                                   byte ^ 1 << chance(m->wire, 8) : byte);
        m->bytes += (long)n;
        if(n > 0)
            (void)line_send(m->wire, piece, n);
        else
            line_pump(m->wire);
    }
    while((size = line_receive(m->wire, piece, sizeof piece)) > 0)
        for(int i = 0; i < size; ++i)
            ps2_net_modem_line_give(&m->line, piece[i]);
}

static int phone_open(void *c) {
    modem_t *m = c;
    ps2_net_modem_line_start(&m->line, phone.rate);
    m->begun = m->last = clock_ms();
    return line_open(m->wire);
}
static void phone_close(void *c) {
    modem_t *m = c;
    for(int i = 0; i < 800 && m->line.out_head != m->line.out_tail; i += 5) { /* as dc_net_modem.c */
        nap(5000);
        phone_pump(m);
    }
    printf("  %ld bytes in %u s (%ld a second, of %u), %u refused, %u packets good, %u bad\n",
           m->bytes, (clock_ms() - m->begun) / 1000,
           m->bytes * 1000 / (long)(clock_ms() - m->begun + 1), phone.rate / 10, m->line.refused,
           m->line.wire.good, m->line.wire.bad);
    line_close(m->wire);
}
static ps2_net_link_state_t phone_state(void *c) {
    modem_t *m = c;
    phone_pump(m);
    return phone.cut != 0 && clock_ms() - m->begun >= phone.cut ? PS2_NET_LINK_DOWN : PS2_NET_LINK_UP;
}
static int phone_send(void *c, const uint8_t *data, size_t size) {
    const int sent = ps2_net_modem_line_send(&((modem_t *)c)->line, data, size);
    phone_pump(c);
    return sent;
}
static int phone_receive(void *c, uint8_t *data, size_t size) {
    phone_pump(c);
    return ps2_net_modem_line_receive(&((modem_t *)c)->line, data, size);
}
static ps2_net_link_t phone_link(pipe_line_t *wire) {
    modem.wire = wire;
    wire->loss = wire->twice = wire->spoilt = wire->jitter = 0;
    wire->delay = phone.delay;
    return (ps2_net_link_t){&modem, phone_open, phone_send, phone_receive, phone_state,
                            phone_close, NULL};
}

static int telephone(const char *name, phone_t line, int seed, int what, int steps,
                     const char *data) {
    const weather_t none = {0};
    int same;
    phone = line;
    printf("%s: %u bits, %d ms, %d errors in 100000\n", name, line.rate, line.delay, line.errors);
    same = play(seed, what, steps, none, data);
    printf("  an order is seen after %d ms\n", 2 * last[0].steps * last[0].step_ms);
    return same;
}

int main(int argc, char **argv) {
    static const phone_t good = {33600, 60, 0, 0, 0, 0, 0}, usual = {28800, 75, 10, 0, 0, 0, 0};
    FILE *archive;
    (void)other_main;
    if(argc < 3)
        return 2;
    signal(SIGPIPE, SIG_IGN);
    setbuf(stdout, NULL);
    other_link = phone_link;
    archive = open_game(3, argv);
    assert(telephone("good", good, 2, 0, 3000, argv[1]) == 3000 && last[0].end == 0);
    assert(telephone("usual", usual, 1, 0, 3000, argv[1]) == 3000 && last[0].end == 0);
    assert(telephone("bad", (phone_t){14400, 100, 100, 0, 0, 0, 0}, 3, 0, 3000, argv[1]) == 3000);
    assert(telephone("very slow", (phone_t){4800, 100, 20, 0, 0, 0, 0}, 1, 0, 2000, argv[1]) == 2000);
    assert(last[0].silence < 10000 && last[1].silence < 10000); /* it was 52.9 s once */
    assert(telephone("slowest", (phone_t){2400, 100, 0, 0, 0, 0, 0}, 1, 0, 1000, argv[1]) == 1000);
    /* The two agree again on a speed, slower, in the middle of the game. */
    assert(telephone("retrain", (phone_t){33600, 75, 10, 60000, 12000, 9600, 0}, 1, 0, 3000,
                     argv[1]) == 3000);
    assert(last[0].silence > 10000 && last[0].silence < 20000);
    /* Saved, left and met again over the same call. */
    assert(telephone("saved", usual, 3, RESUMES, 3000, argv[1]) == 3000 && last[0].end == 0);
    /* The other goes: its goodbye comes. */
    (void)telephone("leaves", usual, 1, LEAVES | STAYS, 3000, argv[1]);
    assert(last[0].end == PS2_NET_END_NONE && last[0].alone && last[0].tick == -3000);
    /* The line is cut: both know, and what they played until then was the same. */
    assert(telephone("cut", (phone_t){28800, 75, 10, 0, 0, 0, 90000}, 1, 0, 3000, argv[1]) > 0);
    assert(last[0].end == PS2_NET_END_LINK && last[1].end == PS2_NET_END_LINK);
    /* Silent for ever, with the carrier there. */
    (void)telephone("dead", (phone_t){28800, 75, 0, 60000, 1000000000, 0, 0}, 1, 0, 3000, argv[1]);
    assert(last[0].end == PS2_NET_END_LOST && last[1].end == PS2_NET_END_LOST);
    fclose(archive);
    puts("ps2_net_modem_play_test passed");
    return 0;
}
