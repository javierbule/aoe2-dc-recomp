#include "dc_net_cable.h"
#include "ps2_net_wire.h"

#include <arch/irq.h>
#include <dc/fs_dcload.h>
#include <dc/scif.h>
#include <kos/dbgio.h>
#include <kos/thread.h>
#include <stdlib.h>
#include <string.h>

/* The driver of KOS waits with the processor for each byte it sends, and
 * after one that takes long it stops sending for ever. This one has a ring for
 * each way and interrupts that empty and fill the sixteen bytes of the chip. */
#define SCSMR2 (*(volatile uint16_t *)0xFFE80000)
#define SCBRR2 (*(volatile uint8_t *)0xFFE80004)
#define SCSCR2 (*(volatile uint16_t *)0xFFE80008)
#define SCFTDR2 (*(volatile uint8_t *)0xFFE8000C)
#define SCFSR2 (*(volatile uint16_t *)0xFFE80010)
#define SCFRDR2 (*(volatile uint8_t *)0xFFE80014)
#define SCFCR2 (*(volatile uint16_t *)0xFFE80018)
#define SCFDR2 (*(volatile uint16_t *)0xFFE8001C)
#define SCSPTR2 (*(volatile uint16_t *)0xFFE80020)
#define SCLSR2 (*(volatile uint16_t *)0xFFE80024)

enum {
    RING = 4096,         /* a third of a second */
    RATE = 12,           /* 50 MHz / 32 / (12 + 1): 120192 bits */
    TIE = 0x80, RIE = 0x40, TE = 0x20, RE = 0x10,
    TEND = 0x40, RX_FLAGS = 0x03, ERRORS = 0x9C,
    TOO_MANY = 500,      /* errors between two looks: a line that nobody holds */
    GOODBYE_MS = 200
};

struct dc_net_cable_state {
    volatile uint32_t in_head, in_tail, out_head, out_tail;
    volatile uint32_t errors, dropped, storm;
    uint8_t in[RING], out[RING], frame[PS2_NET_WIRE_MAX];
    ps2_net_wire_t wire;
    const char *talker;  /* who took the messages of KOS */
};

static void clear_errors(struct dc_net_cable_state *s) {
    if((SCFSR2 & ERRORS) != 0 || (SCLSR2 & 1) != 0) {
        ++s->errors;
        if(++s->storm >= TOO_MANY)
            SCSCR2 &= (uint16_t)~RIE; /* until the next receive */
    }
    SCFSR2 &= (uint16_t)~ERRORS;
    (void)SCLSR2;
    SCLSR2 = 0;
}

static void take(struct dc_net_cable_state *s) {
    while((SCFDR2 & 0x1F) != 0) {
        const uint8_t byte = SCFRDR2;
        if(s->in_head - s->in_tail < RING) {
            s->in[s->in_head % RING] = byte;
            ++s->in_head;
        } else
            ++s->dropped;
    }
    SCFSR2 &= (uint16_t)~RX_FLAGS;
}

static void on_receive(irq_t source, irq_context_t *context, void *data) {
    (void)source;
    (void)context;
    take(data);
}

static void on_error(irq_t source, irq_context_t *context, void *data) {
    (void)source;
    (void)context;
    take(data); /* what came with it is caught by the check */
    clear_errors(data);
}

static void on_transmit(irq_t source, irq_context_t *context, void *data) {
    struct dc_net_cable_state *s = data;
    (void)source;
    (void)context;
    while((SCFDR2 >> 8 & 0x1F) < 16 && s->out_head != s->out_tail) {
        SCFTDR2 = s->out[s->out_tail % RING];
        ++s->out_tail;
    }
    SCFSR2 &= 0xFF9F;
    if(s->out_head == s->out_tail)
        SCSCR2 &= (uint16_t)~TIE;
}

static int cable_open(void *context) {
    dc_net_cable_t *cable = context;
    struct dc_net_cable_state *s;
    cable->no_memory = 0;
    if(cable->state != NULL || dcload_type == DCLOAD_TYPE_SER)
        return -1;
    if((s = calloc(1, sizeof *s)) == NULL) {
        cable->no_memory = 1;
        return -1;
    }
    if((s->talker = dbgio_dev_get()) != NULL) {
        /* Turning them off is not enough: the screen of the game turns them on
         * again (lp_block_fits). No flush: with nothing to send, that of KOS
         * waits for its limit and never writes again. */
        if(dbgio_dev_select("null") < 0) {
            free(s);
            return -1;
        }
    }
    SCSCR2 = 0;
    SCFCR2 = 0x06; /* empties both */
    SCSMR2 = 0;    /* 8 bits, no parity, one stop */
    SCBRR2 = RATE;
    thd_sleep(1);  /* more than a bit */
    SCFCR2 = 0x80; /* interrupts at 8 received and 8 left to send */
    SCSPTR2 = 0;
    (void)SCFSR2;
    SCFSR2 = 0x60;
    (void)SCLSR2;
    SCLSR2 = 0;
    irq_set_handler(EXC_SCIF_ERI, on_error, s);
    irq_set_handler(EXC_SCIF_BRI, on_error, s);
    irq_set_handler(EXC_SCIF_RXI, on_receive, s);
    irq_set_handler(EXC_SCIF_TXI, on_transmit, s);
    irq_set_priority(IRQ_SRC_SCIF, 14);
    SCSCR2 = RIE | TE | RE;
    cable->state = s;
    return 1;
}

static int cable_send(void *context, const uint8_t *data, size_t size) {
    struct dc_net_cable_state *s = ((dc_net_cable_t *)context)->state;
    size_t bytes;
    if(s == NULL)
        return -1;
    bytes = ps2_net_wire_write(data, size, s->frame, sizeof s->frame);
    if(bytes == 0)
        return -1;
    if(bytes > RING - (s->out_head - s->out_tail))
        return 0;
    for(size_t i = 0; i < bytes; ++i)
        s->out[(s->out_head + i) % RING] = s->frame[i];
    {
        const irq_mask_t old = irq_disable();
        s->out_head += (uint32_t)bytes;
        SCSCR2 |= TIE;
        irq_restore(old);
    }
    return 1;
}

static int cable_receive(void *context, uint8_t *data, size_t size) {
    struct dc_net_cable_state *s = ((dc_net_cable_t *)context)->state;
    if(s == NULL)
        return -1;
    if(s->storm != 0) {
        const irq_mask_t old = irq_disable();
        if(s->storm >= TOO_MANY)
            SCSCR2 |= RIE;
        s->storm = 0;
        irq_restore(old);
    }
    /* No more than what a ring holds, however fast it comes. */
    for(int i = 0; i < RING && s->in_tail != s->in_head; ++i) {
        const uint8_t byte = s->in[s->in_tail % RING];
        int packet;
        ++s->in_tail;
        packet = ps2_net_wire_read(&s->wire, byte);
        if(packet > 0 && (size_t)packet <= size) {
            memcpy(data, s->wire.data, (size_t)packet);
            return packet;
        }
    }
    return 0;
}

/* The cable does not say whether there is anybody at the other end. */
static ps2_net_link_state_t cable_state(void *context) {
    return ((dc_net_cable_t *)context)->state != NULL ? PS2_NET_LINK_UP : PS2_NET_LINK_DOWN;
}

static void cable_close(void *context) {
    dc_net_cable_t *cable = context;
    struct dc_net_cable_state *s = cable->state;
    if(s == NULL)
        return;
    for(int i = 0; i < GOODBYE_MS && (s->out_head != s->out_tail || !(SCFSR2 & TEND)); ++i)
        thd_sleep(1);
    SCSCR2 = 0;
    irq_set_priority(IRQ_SRC_SCIF, IRQ_PRIO_MASKED);
    irq_set_handler(EXC_SCIF_ERI, NULL, NULL);
    irq_set_handler(EXC_SCIF_BRI, NULL, NULL);
    irq_set_handler(EXC_SCIF_RXI, NULL, NULL);
    irq_set_handler(EXC_SCIF_TXI, NULL, NULL);
    scif_init(); /* as KOS had it */
    if(s->talker != NULL && dbgio_dev_select(s->talker) < 0)
        dbgio_dev_select_auto();
    cable->state = NULL;
    free(s);
}

ps2_net_link_t dc_net_cable_link(dc_net_cable_t *cable) {
    return (ps2_net_link_t){cable, cable_open, cable_send, cable_receive, cable_state, cable_close,
                            NULL};
}

dc_net_cable_counts_t dc_net_cable_counts(const dc_net_cable_t *cable) {
    const struct dc_net_cable_state *s = cable->state;
    return s == NULL ? (dc_net_cable_counts_t){0} :
           (dc_net_cable_counts_t){s->wire.good, s->wire.bad, s->errors, s->dropped};
}
