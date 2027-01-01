#include "dc_net_lan.h"
#include "dc_net_guard.h"

#include <arch/irq.h>
#include <dc/asic.h>
#include <dc/fs_dcload.h>
#include <dc/g2bus.h>
#include <dc/net/broadband_adapter.h>
#include <dc/net/lan_adapter.h>
#include <kos/net.h>
#include <kos/thread.h>
#include <kos/timer.h>
#include <kos/worker_thread.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>

/* Only the drivers of KOS, which are started here and not at boot, and the
 * place where they leave their frames. The rest of its network never starts. */
extern netif_t bba_if, la_if; /* no header of KOS names them */
static struct dc_net_lan_state *volatile receiver;

/* ROOM: what the drivers ask for, with their threads. They do not look whether
 * each thing was given, so it is looked at before. */
enum { STACK = 8192, QUEUE = 4, SETTLE_MS = 10, ROOM = 176 * 1024, LISTEN_MS = 5,
       MASK = 0xa1001700 + RT_INTRMASK };

struct dc_net_lan_state {
    ps2_net_lan_t net;       /* first: its buffer is aligned */
    /* The older adapter waits for the one before with thd_sleep: not here. */
    uint8_t queue[QUEUE][(PS2_NET_LAN_FRAME + 31) / 32 * 32] __attribute__((aligned(32)));
    uint16_t queue_size[QUEUE];
    volatile uint32_t queued, sent;
    netif_t *device;
    net_input_func input_before;
    kthread_worker_t *sender;
    asic_evt_handler_entry_t heard;  /* what its driver does with an interrupt */
    kthread_t *listener;
    volatile uint8_t quiet;
    volatile dc_net_lan_status_t status;
    volatile uint8_t leaving, done, started, owned;
    uint32_t manual_ip, manual_mask;
};

static dc_net_lan_status_t last_failure = DC_NET_LAN_CLOSED;
static struct dc_net_lan_state *volatile pending; /* one that still starts */

/* In the thread of one driver and in the interrupt of the other. */
static int input(netif_t *device, const uint8_t *data, int size) {
    struct dc_net_lan_state *s = receiver;
    if(s != NULL && device == s->device && size > 0)
        ps2_net_lan_frame(&s->net, data, (size_t)size);
    return 0;
}

static int has_room(void) {
    void *volatile room = malloc(ROOM); /* or the compiler takes both away */
    free(room);
    return room != NULL;
}

static int is_old(const struct dc_net_lan_state *s) { return s->device->name[0] == 'l'; }

static void send_old(void *data) {
    struct dc_net_lan_state *s = data;
    while(s->sent != s->queued) {
        const uint32_t at = s->sent % QUEUE;
        (void)s->device->if_tx(s->device, s->queue[at], s->queue_size[at], NETIF_BLOCK);
        ++s->sent;
    }
}

static int transmit(void *context, const uint8_t *frame, size_t size) {
    struct dc_net_lan_state *s = context;
    if(!is_old(s)) /* a frame that does not go now is one that is lost */
        return s->device->if_tx(s->device, frame, (int)size, NETIF_NOBLOCK) == NETIF_TX_OK;
    if(s->queued - s->sent >= QUEUE)
        return 0;
    /* This driver sends 96 bytes at least, whatever comes after the frame. */
    memset(s->queue[s->queued % QUEUE] + size, 0, size < 96 ? 96 - size : 0);
    memcpy(s->queue[s->queued % QUEUE], frame, size);
    s->queue_size[s->queued % QUEUE] = (uint16_t)size;
    ++s->queued;
    thd_worker_wakeup(s->sender);
    return 1;
}

static netif_t *find(void) {
    /* Their init only looks and fills the table: once is enough. */
    static netif_t *found;
    if(found != NULL)
        return found->if_detect(found) >= 0 ? found : NULL;
    if(bba_init() >= 0)
        found = &bba_if;
    else if(la_init() >= 0)
        found = &la_if;
    return found;
}

/* The broadband adapter is asked for its frames instead of interrupting: with
 * the one that Flycast emulates, what dc_net_guard.c is for happens hundreds of
 * times less so. In a console it is the same: a ring of 16 KB waits. */
static void *listen_to(void *data) {
    struct dc_net_lan_state *s = data;
    while(!s->quiet) {
        const irq_mask_t old = irq_disable();
        s->heard.hdl(ASIC_EVT_EXP_PCI, s->heard.data);
        irq_restore(old);
        thd_sleep(LISTEN_MS);
    }
    return NULL;
}

static int listen_start(struct dc_net_lan_state *s) {
    const kthread_attr_t attr = {.stack_size = STACK, .label = "aoe2hear"};
    const irq_mask_t old = irq_disable();
    g2_write_16(MASK, 0);
    asic_evt_disable(ASIC_EVT_EXP_PCI, ASIC_IRQ_DEFAULT);
    s->heard = asic_evt_set_handler(ASIC_EVT_EXP_PCI, NULL, NULL);
    irq_restore(old);
    return s->heard.hdl != NULL &&
           (s->listener = thd_create_ex(&attr, listen_to, s)) != NULL;
}

static void stop_device(struct dc_net_lan_state *s) {
    netif_t *d = s->device;
    if(d == NULL)
        return;
    if(s->sender != NULL)
        thd_worker_destroy(s->sender); /* it finishes what it is sending */
    s->sender = NULL;
    s->quiet = 1;
    if(s->listener != NULL)
        thd_join(s->listener, NULL);
    s->listener = NULL;
    if(receiver == s) {
        receiver = NULL;
        net_input_set_target(s->input_before);
    }
    if(!is_old(s)) {
        /* if_stop of KOS takes away its thread and still listens: a frame in
         * between would wake a thread that is no more. */
        asic_evt_disable(ASIC_EVT_EXP_PCI, ASIC_IRQ_DEFAULT);
        thd_sleep(SETTLE_MS); /* a copy under way ends */
    }
    if(d->flags & NETIF_RUNNING)
        d->if_stop(d);
    if(d->flags & NETIF_INITIALIZED)
        d->if_shutdown(d);
    dc_net_guard_stop();
    s->device = NULL;
}

static void *begin(void *data) {
    struct dc_net_lan_state *s = data;
    dc_net_lan_status_t status = DC_NET_LAN_ADDRESS;
    irq_mask_t old;
    s->device = find();
    if(s->device == NULL)
        status = DC_NET_LAN_NO_ADAPTER;
    else if(!has_room() || (dc_net_guard_start(), s->device->if_init(s->device)) < 0) {
        status = has_room() ? DC_NET_LAN_NO_ADAPTER : DC_NET_LAN_NO_MEMORY;
        s->device = NULL;
        dc_net_guard_stop();
    } else if(is_old(s) && (s->sender = thd_worker_create(send_old, s)) == NULL)
        status = DC_NET_LAN_NO_MEMORY;
    else if(s->device->if_start(s->device) < 0) /* up to ten seconds */
        status = DC_NET_LAN_NO_CABLE;
    else if(!is_old(s) && !listen_start(s))
        status = DC_NET_LAN_NO_MEMORY;
    if(status != DC_NET_LAN_ADDRESS)
        stop_device(s);
    old = irq_disable();
    s->status = status;
    s->done = 1;
    if(s->leaving) { /* nobody waits for it any more */
        irq_restore(old);
        stop_device(s);
        free(s);
        pending = NULL;
        return NULL;
    }
    pending = NULL;
    irq_restore(old);
    return NULL;
}

static int lan_open(void *context) {
    dc_net_lan_t *lan = context;
    const kthread_attr_t attr = {
        .create_detached = true, .stack_size = STACK, .label = "aoe2net"};
    struct dc_net_lan_state *s;
    irq_mask_t old = irq_disable();
    if(lan->state == NULL && pending != NULL && pending->leaving && !pending->done) { /* it was not over yet */
        lan->state = pending;
        lan->state->leaving = 0;
        irq_restore(old);
        return 1;
    }
    irq_restore(old);
    last_failure = DC_NET_LAN_CLOSED;
    /* dcload over the adapter has it already. */
    if(lan->state != NULL || pending != NULL || dcload_type == DCLOAD_TYPE_IP)
        return -1;
    if(!has_room() || (s = memalign(32, sizeof *s)) == NULL) {
        last_failure = DC_NET_LAN_NO_MEMORY;
        return -1;
    }
    memset(s, 0, sizeof *s);
    s->manual_ip = lan->manual_ip;
    s->manual_mask = lan->manual_mask;
    s->status = DC_NET_LAN_STARTING;
    pending = s;
    if(thd_create_ex(&attr, begin, s) == NULL) {
        pending = NULL;
        free(s);
        last_failure = DC_NET_LAN_NO_MEMORY;
        return -1;
    }
    lan->state = s;
    return 1;
}

/* Everything that the network does on its own happens here. */
static ps2_net_link_state_t lan_state(void *context) {
    struct dc_net_lan_state *s = ((dc_net_lan_t *)context)->state;
    const uint64_t now = timer_ms_gettime64();
    if(s == NULL)
        return PS2_NET_LINK_DOWN;
    if(!s->done)
        return PS2_NET_LINK_WAITING;
    if(s->status == DC_NET_LAN_ADDRESS && !s->started) {
        s->started = 1;
        s->net.transmit = transmit;
        s->net.context = s;
        ps2_net_lan_start(&s->net, s->device->mac_addr, s->manual_ip, s->manual_mask,
                          (uint32_t)timer_us_gettime64(), (uint32_t)now);
        s->input_before = net_input_set_target(input);
        receiver = s;
    }
    if(s->started) {
        ps2_net_lan_poll(&s->net, (uint32_t)now);
        s->status = s->net.broken ? DC_NET_LAN_BROKEN :
                    s->net.state == PS2_NET_LAN_READY ? DC_NET_LAN_OPEN :
                    s->net.state == PS2_NET_LAN_PUBLIC ? DC_NET_LAN_NOT_HOME : DC_NET_LAN_ADDRESS;
    }
    return s->status == DC_NET_LAN_OPEN ? PS2_NET_LINK_UP :
           s->status == DC_NET_LAN_ADDRESS ? PS2_NET_LINK_WAITING : PS2_NET_LINK_DOWN;
}

static int lan_send(void *context, const uint8_t *data, size_t size) {
    struct dc_net_lan_state *s = ((dc_net_lan_t *)context)->state;
    return s == NULL ? -1 : s->started ? ps2_net_lan_send(&s->net, data, size) : 0;
}

static int lan_receive(void *context, uint8_t *data, size_t size) {
    struct dc_net_lan_state *s = ((dc_net_lan_t *)context)->state;
    return s == NULL ? -1 : s->started ? ps2_net_lan_receive(&s->net, data, size) : 0;
}

static void lan_keep(void *context, int with) {
    struct dc_net_lan_state *s = ((dc_net_lan_t *)context)->state;
    if(s != NULL && s->started)
        ps2_net_lan_keep(&s->net, with);
}

static void lan_close(void *context) {
    dc_net_lan_t *lan = context;
    struct dc_net_lan_state *s = lan->state;
    irq_mask_t old;
    if(s == NULL)
        return;
    lan->state = NULL;
    if(s->status >= DC_NET_LAN_NO_ADAPTER)
        last_failure = s->status;
    old = irq_disable();
    if(!s->done) { /* the thread that starts it gives it all back */
        s->leaving = 1;
        irq_restore(old);
        return;
    }
    irq_restore(old);
    if(s->started)
        thd_sleep(SETTLE_MS); /* the goodbyes go out */
    stop_device(s);
    free(s);
}

ps2_net_link_t dc_net_lan_link(dc_net_lan_t *lan) {
    return (ps2_net_link_t){lan, lan_open, lan_send, lan_receive, lan_state, lan_close, lan_keep};
}

dc_net_lan_status_t dc_net_lan_status(const dc_net_lan_t *lan, uint32_t *ip) {
    const struct dc_net_lan_state *s = lan->state;
    if(ip != NULL)
        *ip = s != NULL && s->started ? s->net.ip : 0;
    return s != NULL ? s->status : last_failure;
}
