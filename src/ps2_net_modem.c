#include "ps2_net_modem.h"

#include <string.h>

enum {
    LOOK_MS = 20,
    TONE_MS = 6000,         /* for the dial tone to come, */
    TONE_STEADY_MS = 300,   /* and to be one */
    DIGIT_MS = 200, DIGITS_MS = 2000, COMMA_MS = 2000,
    ANSWER_MS = 60000,
    JOIN_MS = 90000,        /* the driver gives up before */
    /* Engaged: the same short sound and silence several times. What is heard
     * while it rings there has a silence of more than a second. */
    BEAT_MIN = 100, BEAT_MAX = 700, BEATS = 6,
    /* What may wait to go out. More would only make each order come later; what
     * does not go is sent again, newer (ps2_net_match). */
    BEHIND_MS = 250,
    BITS = 10               /* of each byte in the line */
};

int ps2_net_modem_number_valid(const char *number) {
    int digits = 0;
    size_t i = 0;
    for(; i < PS2_NET_MODEM_NUMBER && number[i] != '\0'; ++i) {
        if(number[i] >= '0' && number[i] <= '9')
            ++digits;
        else if(number[i] != '*' && number[i] != '#' && number[i] != ',')
            return 0;
    }
    return digits > 0 && i < PS2_NET_MODEM_NUMBER;
}

typedef struct {
    const ps2_net_modem_port_t *port;
    const volatile uint8_t *leaving;
} call_t;

/* 0 when nobody wants it any more. */
static int rest(const call_t *c, unsigned ms) {
    for(; ms > 0 && !*c->leaving; ms -= ms < LOOK_MS ? ms : LOOK_MS)
        c->port->sleep(c->port->context, ms < LOOK_MS ? ms : LOOK_MS);
    return !*c->leaving;
}

static int hear_tone(const call_t *c) {
    unsigned steady = 0;
    for(unsigned ms = 0; ms < TONE_MS && rest(c, LOOK_MS); ms += LOOK_MS) {
        steady = c->port->tone(c->port->context) ? steady + LOOK_MS : 0;
        if(steady >= TONE_STEADY_MS)
            return 1;
    }
    return 0;
}

static int dial(const call_t *c, const char *number) {
    for(; *number != '\0'; ++number) {
        unsigned ms = 0;
        if(*number == ',') {
            if(!rest(c, COMMA_MS))
                return 0;
            continue;
        }
        while(!c->port->dial(c->port->context, *number)) {
            if((ms += LOOK_MS) > DIGITS_MS || !rest(c, LOOK_MS))
                return 0;
        }
        if(!rest(c, DIGIT_MS))
            return 0;
    }
    return 1;
}

typedef struct { unsigned length; int sounds, beats; } cadence_t;

static int is_engaged(cadence_t *k, int sounds) {
    sounds = sounds != 0;
    if(sounds == k->sounds) {
        k->length += LOOK_MS;
        if(k->length > BEAT_MAX)
            k->beats = 0;
        return 0;
    }
    k->beats = k->length >= BEAT_MIN && k->length <= BEAT_MAX ? k->beats + 1 : 0;
    k->sounds = sounds;
    k->length = LOOK_MS;
    return k->beats >= BEATS;
}

/* Until the line is open or it cannot be. */
static ps2_net_modem_status_t listen_line(const call_t *c, int answer, volatile uint8_t *status) {
    cadence_t cadence = {0};
    unsigned ms = 0;
    int joining = 0;
    while(rest(c, LOOK_MS)) {
        const ps2_net_modem_event_t event = c->port->event(c->port->context);
        ms += LOOK_MS;
        if(event == PS2_NET_MODEM_CONNECTED)
            return PS2_NET_MODEM_OPEN;
        if(event == PS2_NET_MODEM_FAILED || (joining && ms >= JOIN_MS))
            return PS2_NET_MODEM_NO_CARRIER;
        if(joining)
            continue;
        if(event == PS2_NET_MODEM_HEARD) {
            joining = 1;
            ms = 0;
            *status = PS2_NET_MODEM_JOINING;
        } else if(!answer) {
            if(is_engaged(&cadence, c->port->tone(c->port->context)))
                return PS2_NET_MODEM_BUSY;
            if(ms >= ANSWER_MS)
                return PS2_NET_MODEM_NO_ANSWER;
        } else
            ms = 0; /* it waits for ever */
    }
    return PS2_NET_MODEM_CLOSED;
}

ps2_net_modem_status_t ps2_net_modem_call(const ps2_net_modem_port_t *port, const char *number,
                                          volatile uint8_t *status,
                                          const volatile uint8_t *leaving) {
    const call_t c = {port, leaving};
    ps2_net_modem_status_t result;
    if(number != NULL && !ps2_net_modem_number_valid(number))
        return PS2_NET_MODEM_NO_NUMBER;
    *status = PS2_NET_MODEM_STARTING;
    if(!port->init(port->context) || !port->mode(port->context, number == NULL))
        return PS2_NET_MODEM_NO_MODEM;
    if(number != NULL) {
        *status = PS2_NET_MODEM_TONE;
        if(!hear_tone(&c))
            return *leaving ? PS2_NET_MODEM_CLOSED : PS2_NET_MODEM_NO_TONE;
        *status = PS2_NET_MODEM_DIALING;
        if(!dial(&c, number))
            return *leaving ? PS2_NET_MODEM_CLOSED : PS2_NET_MODEM_NO_CARRIER;
        *status = PS2_NET_MODEM_CALLING;
        return listen_line(&c, 0, status);
    }
    do { /* it may have been a person, or a wrong number: the next one */
        *status = PS2_NET_MODEM_WAITING;
        result = listen_line(&c, 1, status);
    } while(result == PS2_NET_MODEM_NO_CARRIER && port->mode(port->context, 1));
    return result;
}

void ps2_net_modem_line_start(ps2_net_modem_line_t *l, uint32_t rate) {
    memset(l, 0, sizeof *l);
    l->rate = rate < 300 ? 300 : rate;
}

int ps2_net_modem_line_send(ps2_net_modem_line_t *l, const uint8_t *data, size_t size) {
    const uint32_t waits = l->out_head - l->out_tail;
    const size_t bytes = ps2_net_wire_write(data, size, l->frame, sizeof l->frame);
    if(bytes == 0)
        return -1;
    if(bytes > PS2_NET_MODEM_OUT - waits || waits * BITS * 1000u / BEHIND_MS > l->rate) {
        ++l->refused;
        return 0;
    }
    for(size_t i = 0; i < bytes; ++i)
        l->out[(l->out_head + i) % PS2_NET_MODEM_OUT] = l->frame[i];
    l->out_head += (uint32_t)bytes;
    return 1;
}

int ps2_net_modem_line_receive(ps2_net_modem_line_t *l, uint8_t *data, size_t size) {
    for(int i = 0; i < PS2_NET_MODEM_IN && l->in_tail != l->in_head; ++i) {
        const uint8_t byte = l->in[l->in_tail % PS2_NET_MODEM_IN];
        int packet;
        ++l->in_tail;
        packet = ps2_net_wire_read(&l->wire, byte);
        if(packet > 0 && (size_t)packet <= size) {
            memcpy(data, l->wire.data, (size_t)packet);
            return packet;
        }
    }
    return 0;
}

void ps2_net_modem_line_give(ps2_net_modem_line_t *l, uint8_t byte) {
    if(l->in_head - l->in_tail >= PS2_NET_MODEM_IN) {
        ++l->lost;
        return;
    }
    l->in[l->in_head % PS2_NET_MODEM_IN] = byte;
    ++l->in_head;
}

int ps2_net_modem_line_take(ps2_net_modem_line_t *l) {
    int byte;
    if(l->out_tail == l->out_head)
        return -1;
    byte = l->out[l->out_tail % PS2_NET_MODEM_OUT];
    ++l->out_tail;
    return byte;
}
