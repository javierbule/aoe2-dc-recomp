#include "dc_net_modem.h"

#include <arch/irq.h>
#include <dc/g2bus.h>
#include <dc/modem/modem.h>
#include <kos/thread.h>
#include <kos/timer.h>
#include <stdlib.h>
#include <string.h>

/* Of the driver of KOS, which has no header for them. */
extern void (*modemCallbackCode)(void);
extern unsigned char modemInternalFlags;
void modemConnectedUpdate(void);
void modemDropLine(void);
void modemIntShutdown(void);

/* The registers that it looks at too (dc/modem/mintern.h). */
#define REG(x) (0xA0600400 + (x) * 4)
enum {
    TONES = 0xE0, ANSWER_TONE = 0x10,             /* 0B */
    NOT_FULL = 0x02,                              /* 0D */
    CARRIER = 0x80, CAN_SEND = 0x20, BELL = 0x08, /* 0F */
    DIAL_EMPTY = 0x08,                            /* 1E */
    AT_EXIT = 0x03,
    /* What KOS asks for without looking: a thread for its timer and two rings. */
    STACK = 8192, ROOM = 48 * 1024,
    PUMP_MS = 5, GOODBYE_MS = 800,
    NO_CARRIER_MS = 20000 /* more than the two need to agree again on a speed */
};

struct dc_net_modem_state {
    ps2_net_modem_line_t line;
    char number[PS2_NET_MODEM_NUMBER];
    volatile uint8_t status, leaving, connected, failed, dialed;
    uint64_t silent; /* since when there is no carrier, or 0 */
};

/* One telephone line: who has it, until it has hung up. */
static struct dc_net_modem_state *volatile owner;
static volatile uint8_t last_failure = PS2_NET_MODEM_CLOSED;

/* In an interrupt, or in the thread of the timer of KOS. */
static void on_event(modemEvent_t event) {
    if(owner == NULL)
        return;
    if(event == MODEM_EVENT_CONNECTED)
        owner->connected = 1;
    else if(event == MODEM_EVENT_CONNECTION_FAILED || event == MODEM_EVENT_DISCONNECTED)
        owner->failed = 1;
}

/* With interrupts off. What goes out never waits in the ring of KOS: it empties
 * it in the interrupt, turning round until the line lets it, and a line that is
 * gone never does. */
static void pump(struct dc_net_modem_state *s) {
    uint8_t data[64];
    int count, byte;
    while((count = modem_read_data(data, sizeof data)) > 0)
        for(int i = 0; i < count; ++i)
            ps2_net_modem_line_give(&s->line, data[i]);
    for(int i = 0; i < (int)sizeof data && (g2_read_8(REG(0x0F)) & CAN_SEND) &&
        (g2_read_8(REG(0x0D)) & NOT_FULL) && (byte = ps2_net_modem_line_take(&s->line)) >= 0; ++i)
        g2_write_8(REG(0x10), (uint8_t)byte);
}

/* In the interrupt, after what KOS does while it is connected. */
static void update(void) {
    modemConnectedUpdate();
    if(modemCallbackCode == update && owner != NULL)
        pump(owner);
}

static int port_init(void *context) {
    (void)context;
    modemInternalFlags |= AT_EXIT; /* it is all given back here, once */
    return modem_init();
}

static int port_mode(void *context, int answer) {
    struct dc_net_modem_state *s = context;
    s->connected = s->failed = s->dialed = 0;
    modem_set_event_handler(on_event);
    return modem_set_mode(answer ? MODEM_MODE_ANSWER : MODEM_MODE_REMOTE, MODEM_SPEED_V8_AUTO);
}

/* The dial tone is in the three filters. The others may not be. */
static int port_tone(void *context) {
    const struct dc_net_modem_state *s = context;
    const int heard = g2_read_8(REG(0x0B)) & TONES;
    return s->dialed ? heard != 0 : heard == TONES;
}

/* One at a time: of a number of two, modem_dial leaves the second unsent. */
static int port_dial(void *context, char digit) {
    struct dc_net_modem_state *s = context;
    const char text[2] = {digit, '\0'};
    if(!(g2_read_8(REG(0x1E)) & DIAL_EMPTY) || !modem_dial(text))
        return 0;
    s->dialed = 1;
    return 1;
}

static ps2_net_modem_event_t port_event(void *context) {
    const struct dc_net_modem_state *s = context;
    if(s->failed)
        return PS2_NET_MODEM_FAILED;
    if(s->connected)
        return PS2_NET_MODEM_CONNECTED;
    return (s->number[0] != '\0' ? g2_read_8(REG(0x0B)) & ANSWER_TONE :
                                   g2_read_8(REG(0x0F)) & BELL) ?
           PS2_NET_MODEM_HEARD : PS2_NET_MODEM_NOTHING;
}

static void port_sleep(void *context, unsigned ms) {
    (void)context;
    thd_sleep(ms);
}

static int has_room(void) {
    void *volatile room = malloc(ROOM); /* or the compiler takes both away */
    free(room);
    return room != NULL;
}

/* An open line, until nobody wants it. The interrupt does the same; this is for
 * when none comes. */
static void hold(struct dc_net_modem_state *s) {
    irq_mask_t old = irq_disable();
    ps2_net_modem_line_start(&s->line, (uint32_t)modem_get_connection_rate());
    if(!s->failed) {
        modemCallbackCode = update;
        s->status = PS2_NET_MODEM_OPEN;
    } else
        s->status = PS2_NET_MODEM_DROPPED;
    irq_restore(old);
    for(unsigned left = GOODBYE_MS; s->status == PS2_NET_MODEM_OPEN && left > 0; ) {
        const uint32_t rate = (uint32_t)modem_get_connection_rate();
        if(rate != 0) /* the two may agree on another; meanwhile it is 0 */
            s->line.rate = rate;
        if(g2_read_8(REG(0x0F)) & CARRIER)
            s->silent = 0;
        else if(s->silent == 0)
            s->silent = timer_ms_gettime64();
        if(s->failed || (s->silent != 0 && timer_ms_gettime64() - s->silent >= NO_CARRIER_MS)) {
            s->status = PS2_NET_MODEM_DROPPED;
            break;
        }
        old = irq_disable();
        pump(s);
        irq_restore(old);
        thd_sleep(PUMP_MS);
        if(s->leaving) /* the goodbyes go out */
            left = s->line.out_head == s->line.out_tail || left <= PUMP_MS ? 0 : left - PUMP_MS;
    }
}

static void hang_up(int started) {
    modem_set_event_handler(NULL);
    if(!started)
        return;
    modem_disconnect(); /* up to five seconds, only when there was a line */
    modemDropLine();
    modemIntShutdown();
    modem_shutdown();
}

static void *run(void *data) {
    struct dc_net_modem_state *s = data;
    const ps2_net_modem_port_t port = {s, port_init, port_mode, port_tone, port_dial, port_event,
                                       port_sleep};
    ps2_net_modem_status_t status = PS2_NET_MODEM_CLOSED;
    while(owner != NULL && !s->leaving) /* the call before still hangs up */
        thd_sleep(PUMP_MS);
    if(!s->leaving) {
        owner = s;
        status = !has_room() ? PS2_NET_MODEM_NO_MEMORY :
                 ps2_net_modem_call(&port, s->number[0] != '\0' ? s->number : NULL, &s->status,
                                    &s->leaving);
        if(status == PS2_NET_MODEM_OPEN)
            hold(s);
        else
            s->status = (uint8_t)status;
        hang_up(status != PS2_NET_MODEM_NO_MODEM && status != PS2_NET_MODEM_NO_MEMORY &&
                status != PS2_NET_MODEM_NO_NUMBER);
    }
    while(!s->leaving) /* the screen still has to read why */
        thd_sleep(PUMP_MS);
    if(owner == s)
        owner = NULL;
    free(s);
    return NULL;
}

static int modem_link_open(void *context) {
    dc_net_modem_t *modem = context;
    const kthread_attr_t attr = {
        .create_detached = true, .stack_size = STACK, .label = "aoe2modem"};
    struct dc_net_modem_state *s;
    last_failure = PS2_NET_MODEM_CLOSED;
    if(modem->state != NULL)
        return -1;
    if((s = calloc(1, sizeof *s)) == NULL) {
        last_failure = PS2_NET_MODEM_NO_MEMORY;
        return -1;
    }
    memcpy(s->number, modem->number, sizeof s->number - 1);
    s->status = PS2_NET_MODEM_STARTING;
    if(thd_create_ex(&attr, run, s) == NULL) {
        free(s);
        last_failure = PS2_NET_MODEM_NO_MEMORY;
        return -1;
    }
    modem->state = s;
    return 1;
}

static ps2_net_link_state_t modem_link_state(void *context) {
    const struct dc_net_modem_state *s = ((dc_net_modem_t *)context)->state;
    return s == NULL || s->status >= PS2_NET_MODEM_NO_MODEM ? PS2_NET_LINK_DOWN :
           s->status == PS2_NET_MODEM_OPEN ? PS2_NET_LINK_UP : PS2_NET_LINK_WAITING;
}

static int modem_link_send(void *context, const uint8_t *data, size_t size) {
    struct dc_net_modem_state *s = ((dc_net_modem_t *)context)->state;
    if(s == NULL)
        return -1;
    return s->status == PS2_NET_MODEM_OPEN ? ps2_net_modem_line_send(&s->line, data, size) : 0;
}

static int modem_link_receive(void *context, uint8_t *data, size_t size) {
    struct dc_net_modem_state *s = ((dc_net_modem_t *)context)->state;
    if(s == NULL)
        return -1;
    return s->status == PS2_NET_MODEM_OPEN ? ps2_net_modem_line_receive(&s->line, data, size) : 0;
}

static void modem_link_close(void *context) {
    dc_net_modem_t *modem = context;
    struct dc_net_modem_state *s = modem->state;
    if(s == NULL)
        return;
    modem->state = NULL;
    if(s->status >= PS2_NET_MODEM_NO_MODEM)
        last_failure = s->status;
    s->leaving = 1; /* the last thing: its thread gives it back */
}

ps2_net_link_t dc_net_modem_link(dc_net_modem_t *modem) {
    return (ps2_net_link_t){modem, modem_link_open, modem_link_send, modem_link_receive,
                            modem_link_state, modem_link_close, NULL};
}

ps2_net_modem_status_t dc_net_modem_status(const dc_net_modem_t *modem) {
    return modem->state != NULL ? modem->state->status : last_failure;
}

dc_net_modem_counts_t dc_net_modem_counts(const dc_net_modem_t *modem) {
    const struct dc_net_modem_state *s = modem->state;
    return s == NULL ? (dc_net_modem_counts_t){0} :
           (dc_net_modem_counts_t){s->line.rate, s->line.wire.good, s->line.wire.bad, s->line.lost,
                                   s->line.refused};
}
