#include "ps2_net_match.h"
#include "ps2_net_game.h"
#include "ps2_live_world.h"
#include "ps2_random.h"

#include <stdio.h>
#include <string.h>

/* Packet: check, PS2_NET_PLAY, id, confirmed turn, first turn, clock, clock of
 * the other, sum with its turn, sender, how many turns, state, its frame; and the
 * turns: two bytes of size and the orders. */
enum { HEADER = 40, RESEND_MS = 100, ALIVE_MS = 250 };

static int match_fail(ps2_net_match_t *m, const char *message) {
    fprintf(stderr, "ps2 net match: %s in turn %d\n", message, (int)m->turn);
    m->state = PS2_NET_FAILED;
    return -1;
}

int ps2_net_match_init(ps2_net_match_t *m, uint32_t id, int self, int other, uint32_t now_ms) {
    memset(m, 0, sizeof *m);
    m->id = id;
    m->self = (uint8_t)self;
    m->other = (uint8_t)other;
    m->steps = PS2_NET_TURN_STEPS;
    m->step_ms = PS2_NET_STEP_MS;
    m->ping = -1;
    m->bad_turn = -1;
    m->now = m->last_sent = m->last_heard = now_ms;
    for(int i = 0; i < PS2_NET_WINDOW; ++i)
        m->mine[i].turn = -1;
    memset(m->sum_turn, 0xFF, sizeof m->sum_turn);
    /* The first turns can have no orders: nobody has to send them. */
    m->closed = m->received = m->confirmed = PS2_NET_DELAY - 1;
    m->open.turn = PS2_NET_DELAY;
    if(self < 1 || self > 7 || other < 1 || other > 7 || self == other)
        return match_fail(m, "not two players");
    if(ps2_func_197FF0(&m->queue, &m->arena) < 0)
        return match_fail(m, "no queue");
    return 1;
}

static int host_of(const ps2_net_match_t *m) { return m->self < m->other ? m->self : m->other; }
static int player_of(const ps2_net_match_t *m, int who) { return m->shared ? host_of(m) : who; }

static int turn_add(ps2_net_turn_t *t, const ps2_net_order_t *order) {
    uint8_t data[PS2_NET_ORDER_MAX];
    const int size = ps2_net_order_write(order, data, sizeof data);
    if(size < 0)
        return -1;
    if(t->size + size + 1 > PS2_NET_TURN_BYTES || t->count >= PS2_NET_TURN_ORDERS)
        return 0;
    ++t->count;
    t->data[t->size++] = (uint8_t)size;
    memcpy(t->data + t->size, data, (size_t)size);
    t->size = (uint16_t)(t->size + size);
    return 1;
}

int ps2_net_match_order(ps2_net_match_t *m, const ps2_net_order_t *order) {
    if(m->state != PS2_NET_RUNNING || order == NULL || order->player != player_of(m, m->self) ||
       (order->kind == PS2_NET_TURN && m->self > m->other))
        return -1;
    return turn_add(&m->open, order);
}

/* Checks a whole turn before any of it is used: 1, or 0. */
static int turn_valid(const uint8_t *data, size_t size, int player, int is_host) {
    ps2_net_order_t order;
    int count = 0;
    while(size > 0) {
        const size_t one = data[0];
        if(++count > PS2_NET_TURN_ORDERS || one + 1 > size || ps2_net_order_read(&order, data + 1, one) != (int)one ||
           order.player != player || (order.kind == PS2_NET_TURN && !is_host))
            return 0;
        data += one + 1;
        size -= one + 1;
    }
    return 1;
}

/* 1983D0 keeps the orders by turn; 1986A0 gives them back by player and then
 * as they were given, on both sides the same. */
static int turn_queue(ps2_net_match_t *m, int32_t turn, int player, const uint8_t *data,
                      size_t size) {
    uint32_t sequence = 1;
    while(size > 0) {
        const size_t one = data[0];
        uint8_t item[1 + PS2_NET_ORDER_MAX]; /* who sent it, before it */
        if(one > PS2_NET_ORDER_MAX)
            return match_fail(m, "an order too long");
        item[0] = (uint8_t)player;
        memcpy(item + 1, data + 1, one);
        if(ps2_func_1983D0(&m->queue, turn, item, (int32_t)one + 1, player, sequence++, 0,
                           player) < 0)
            return match_fail(m, "the queue refused an order");
        data += one + 1;
        size -= one + 1;
    }
    return 1;
}

static void check_sums(ps2_net_match_t *m) {
    for(int a = 0; a < 4; ++a)
        for(int b = 0; b < 4; ++b)
            if(m->sum_turn[0][a] >= 0 && m->sum_turn[0][a] == m->sum_turn[1][b] &&
               m->sum[0][a] != m->sum[1][b] && m->state == PS2_NET_RUNNING) {
                m->state = PS2_NET_OUT_OF_SYNC; /* 199CD0 */
                m->bad_turn = m->sum_turn[0][a];
            }
}

static void keep_sum(ps2_net_match_t *m, int side, int32_t turn, uint32_t sum) {
    const int slot = (int)(turn / PS2_NET_SUM_TURNS % 4);
    if(turn <= m->sum_turn[side][slot])
        return;
    m->sum_turn[side][slot] = turn;
    m->sum[side][slot] = sum;
    check_sums(m);
}

/* The whole packet is looked at before any of it is used. */
static int packet_valid(const ps2_net_match_t *m, const uint8_t *data, size_t size) {
    size_t at = HEADER;
    int32_t first, confirmed, sum_turn;
    if(data == NULL || size < HEADER || size > PS2_NET_PACKET_MAX ||
       ps2_net_get32(data + 4) != PS2_NET_PLAY || ps2_net_get32(data + 8) != m->id ||
       ps2_net_get32(data) != ps2_net_crc(0, data + 4, size - 4) || data[36] != m->other ||
       data[37] > PS2_NET_WINDOW || data[38] > PS2_NET_LEFT)
        return 0;
    confirmed = (int32_t)ps2_net_get32(data + 12);
    first = (int32_t)ps2_net_get32(data + 16);
    sum_turn = (int32_t)ps2_net_get32(data + 28);
    /* Nobody is further than the turns that were given to it. */
    if(confirmed < PS2_NET_DELAY - 1 || confirmed > m->closed || first < PS2_NET_DELAY ||
       first > m->received + 1 || sum_turn < -1 || sum_turn > m->closed ||
       (sum_turn >= 0 && sum_turn % PS2_NET_SUM_TURNS != 0))
        return 0;
    for(int i = 0; i < data[37]; ++i) {
        size_t bytes;
        if(at + 2 > size)
            return 0;
        bytes = data[at] | (size_t)data[at + 1] << 8;
        at += 2;
        if(bytes > PS2_NET_TURN_BYTES || at + bytes > size || first + i > m->closed + PS2_NET_DELAY ||
           !turn_valid(data + at, bytes, player_of(m, m->other), m->other == host_of(m)))
            return 0;
        at += bytes;
    }
    return at == size;
}

int ps2_net_match_receive(ps2_net_match_t *m, const uint8_t *data, size_t size) {
    int32_t confirmed, first;
    uint32_t answered;
    size_t at = HEADER;
    if(m->state != PS2_NET_RUNNING || m->alone)
        return 0;
    if(!packet_valid(m, data, size)) {
        ++m->packets_bad;
        return 0;
    }
    ++m->packets_in;
    confirmed = (int32_t)ps2_net_get32(data + 12);
    first = (int32_t)ps2_net_get32(data + 16);
    answered = ps2_net_get32(data + 24);
    m->last_heard = m->now;
    m->echo = ps2_net_get32(data + 20);
    m->echo_at = m->now;
    m->other_frame_ms = data[39];
    if(answered != 0) { /* 18B340: there and back */
        const uint32_t ping = m->now - answered;
        if(ping < 30000)
            m->ping = m->ping < 0 ? (int32_t)ping : (m->ping * 7 + (int32_t)ping + 4) / 8;
    }
    if(confirmed > m->confirmed)
        m->confirmed = confirmed;
    for(int i = 0; i < data[37]; ++i) {
        const size_t bytes = data[at] | (size_t)data[at + 1] << 8;
        at += 2;
        if(first + i == m->received + 1) {
            if(turn_queue(m, first + i, m->other, data + at, bytes) < 0)
                return 0;
            m->received = first + i;
            m->dirty = 1;
        }
        at += bytes;
    }
    if((int32_t)ps2_net_get32(data + 28) >= 0)
        keep_sum(m, 1, (int32_t)ps2_net_get32(data + 28), ps2_net_get32(data + 32));
    if(m->state == PS2_NET_RUNNING && data[38] == PS2_NET_LEFT) {
        m->alone = 1;
        m->steps = PS2_NET_TURN_STEPS;
    }
    else if(m->state == PS2_NET_RUNNING && data[38] == PS2_NET_OUT_OF_SYNC)
        m->state = PS2_NET_OUT_OF_SYNC;
    return 1;
}

static size_t write_packet(ps2_net_match_t *m, uint8_t *data) {
    size_t size = HEADER;
    int count = 0;
    int32_t newest = -1;
    memset(data, 0, HEADER);
    for(int32_t turn = m->confirmed + 1; turn <= m->closed; ++turn) {
        const ps2_net_turn_t *t = &m->mine[turn % PS2_NET_WINDOW];
        if(t->turn != turn || size + 2 + t->size > PS2_NET_PACKET_MAX)
            break;
        data[size++] = (uint8_t)t->size;
        data[size++] = (uint8_t)(t->size >> 8);
        memcpy(data + size, t->data, t->size);
        size += t->size;
        ++count;
    }
    ps2_net_put32(data + 4, PS2_NET_PLAY);
    ps2_net_put32(data + 8, m->id);
    ps2_net_put32(data + 12, (uint32_t)m->received);
    ps2_net_put32(data + 16, (uint32_t)(m->confirmed + 1));
    ps2_net_put32(data + 20, m->now);
    /* Its clock plus what it has waited here, so that this does not count. */
    ps2_net_put32(data + 24, m->echo != 0 ? m->echo + (m->now - m->echo_at) : 0);
    for(int i = 0; i < 4; ++i)
        if(m->sum_turn[0][i] > newest) {
            newest = m->sum_turn[0][i];
            ps2_net_put32(data + 32, m->sum[0][i]);
        }
    ps2_net_put32(data + 28, (uint32_t)newest);
    data[36] = m->self;
    data[37] = (uint8_t)count;
    data[38] = m->leaving ? PS2_NET_LEFT :
               m->state == PS2_NET_OUT_OF_SYNC ? PS2_NET_OUT_OF_SYNC : PS2_NET_RUNNING;
    data[39] = m->frame_ms;
    ps2_net_put32(data, ps2_net_crc(0, data + 4, size - 4));
    m->last_sent = m->now;
    m->dirty = 0;
    ++m->packets_out;
    m->bytes_out += (uint32_t)size;
    return size;
}

void ps2_net_match_leave(ps2_net_match_t *m) {
    m->leaving = 1;
    m->dirty = 1;
}

size_t ps2_net_match_poll(ps2_net_match_t *m, uint32_t now_ms, uint8_t *data) {
    m->now = now_ms;
    if(m->alone)
        return 0;
    if(m->state == PS2_NET_RUNNING && ps2_net_match_silence(m) >= PS2_NET_PATIENCE_MS)
        m->state = PS2_NET_LOST;
    /* It goes on after a difference, so that the other learns of it too. */
    if(m->state != PS2_NET_RUNNING && m->state != PS2_NET_OUT_OF_SYNC)
        return 0;
    if(m->dirty || now_ms - m->last_sent >= (m->confirmed < m->closed ? RESEND_MS : ALIVE_MS))
        return write_packet(m, data);
    return 0;
}

/* 199750: the host makes the turns as long as the way there and back asks,
 * not more often than each five turns nor by much at once. */
static void fit_turn(ps2_net_match_t *m) {
    ps2_net_order_t order;
    int steps, step_ms;
    if(m->self > m->other || m->alone || m->ping < 0 || m->turn < 0x14 || m->turn - m->last_change < 5)
        return;
    /* A step lasts what a frame of the slower one, as in a game of one. */
    step_ms = m->frame_ms > m->other_frame_ms ? m->frame_ms : m->other_frame_ms;
    step_ms = (step_ms + 9) / 10 * 10;
    if(step_ms < PS2_NET_STEP_MS)
        step_ms = PS2_NET_STEP_MS;
    if(step_ms > PS2_NET_STEP_MS_MAX)
        step_ms = PS2_NET_STEP_MS_MAX;
    if(step_ms == m->step_ms - 10) /* it would go up and down */
        step_ms = m->step_ms;
    steps = (m->ping + 100) / step_ms;
    if(steps < m->steps - 5)
        steps = m->steps - 5;
    if(steps > m->steps + 15)
        steps = m->steps + 15;
    if(steps < PS2_NET_TURN_STEPS)
        steps = PS2_NET_TURN_STEPS;
    if(steps > PS2_NET_TURN_STEPS_MAX)
        steps = PS2_NET_TURN_STEPS_MAX;
    /* One step less is not worth it: it would go up and down. */
    if((steps == m->steps || steps == m->steps - 1) && step_ms == m->step_ms)
        return;
    ps2_net_order_init(&order, NULL, PS2_NET_TURN);
    order.player = m->self;
    order.value = (int16_t)steps;
    order.amount = step_ms;
    if(turn_add(&m->open, &order) > 0)
        m->last_change = m->turn;
}

static int run_match_order(ps2_net_match_t *m, ps2_live_world_t *w, const ps2_net_order_t *order) {
    if(order->kind == PS2_NET_PAUSE)
        m->paused = order->value != 0; /* 190BB0, 190B90 */
    else if(order->kind == PS2_NET_CHAT) /* in the same turn on both, as each has the computers */
        ps2_net_order_heard(w, order->player, (uint16_t)order->value, order->text);
    else if(order->kind == PS2_NET_SPEED) {
        if(order->value >= PS2_NET_SPEED_SLOW && order->value <= PS2_NET_SPEED_FAST)
            m->speed = order->value; /* order 67 */
    } else if(order->kind == PS2_NET_TURN && order->value >= PS2_NET_TURN_STEPS && order->value <= PS2_NET_TURN_STEPS_MAX &&
              order->amount >= PS2_NET_STEP_MS && order->amount <= PS2_NET_STEP_MS_MAX &&
              order->amount % 2 == 0) {
        m->steps = order->value; /* 199410 */
        m->step_ms = (int)order->amount;
    }
    return 1;
}

/* To save opens a screen on both: not again and again, or the other could do
 * nothing else. The one that comes too soon waits for its turn, and its player
 * is told (result 0). By number of player: both have to do it in one order. */
static int saves_too_often(ps2_net_match_t *m, const ps2_net_order_t *order) {
    const int who = m->sender == host_of(m) ? 0 : 1;
    if(order->kind != PS2_NET_SAVE)
        return 0;
    m->save_waits[who] = m->turn < m->save_from[who];
    if(m->save_waits[who])
        m->save[who] = *order;
    else
        m->save_from[who] = m->turn + PS2_NET_SAVE_TURNS;
    return m->save_waits[who];
}

/* Any order. Neither the result nor who hears it changes what is played. */
static int run_order(ps2_net_match_t *m, ps2_live_world_t *w, const ps2_net_order_t *order) {
    int detail = 0, result, gives_up = 1;
    if(saves_too_often(m, order)) {
        if(m->told.say != NULL)
            m->told.say(m->told.context, order, 0, 0);
        return 0;
    }
    if(m->shared && order->kind == PS2_NET_RESIGN) {
        m->gave_up |= (uint8_t)(1u << m->sender);
        gives_up = m->gave_up == (1u << m->self | 1u << m->other);
    }
    result = order->kind >= PS2_NET_WORLD_KINDS ? run_match_order(m, w, order) :
             !gives_up ? 1 : /* 19C880: not while somebody else leads it */
             m->shared && m->sender != m->self ? ps2_net_order_run_partner(w, order, &detail) :
                                                 ps2_net_order_run(w, order, &detail);
    if(result >= 0 && m->told.say != NULL)
        m->told.say(m->told.context, order, result, detail);
    return result;
}

static int begin_turn(ps2_net_match_t *m, ps2_live_world_t *w) {
    const uint8_t *data;
    int32_t size = 1;
    int found;
    if(m->alone && !m->resigned) { /* 18C610, 186C20: as if it gave up */
        ps2_net_order_t order;
        ps2_net_order_init(&order, NULL, PS2_NET_RESIGN);
        order.player = (uint8_t)player_of(m, m->other);
        m->sender = m->other;
        if((m->gave_up >> m->other & 1) == 0 && run_order(m, w, &order) < 0)
            return match_fail(m, "the one that left could not give up");
        m->resigned = 1;
        m->paused = 0; /* it may have been its pause */
    }
    if(!m->alone && m->turn % PS2_NET_SUM_TURNS == 0) {
        keep_sum(m, 0, m->turn, ps2_net_world_sum(w));
        if(m->state != PS2_NET_RUNNING)
            return -1;
    }
    while((found = ps2_func_1986A0(&m->queue, m->turn, &data, &size)) > 0) {
        ps2_net_order_t order;
        if(size < 2 || ps2_net_order_read(&order, data + 1, (size_t)size - 1) != size - 1)
            return match_fail(m, "a broken order in the queue");
        m->sender = data[0];
        if(run_order(m, w, &order) < 0)
            return match_fail(m, "an order failed");
        size = 1;
    }
    if(found < 0)
        return match_fail(m, "the queue failed");
    for(int i = 0; i < 2; ++i)
        if(m->save_waits[i] && m->turn >= m->save_from[i]) {
            const ps2_net_order_t order = m->save[i];
            m->sender = i == 0 ? (uint8_t)host_of(m) : m->self > m->other ? m->self : m->other;
            if(run_order(m, w, &order) < 0)
                return match_fail(m, "an order failed");
        }
    /* What was given until now is for two turns later: closed and sent. */
    fit_turn(m);
    m->mine[m->open.turn % PS2_NET_WINDOW] = m->open;
    if(turn_queue(m, m->open.turn, m->self, m->open.data, m->open.size) < 0)
        return -1;
    m->closed = m->open.turn;
    m->open.turn = m->closed + 1;
    m->open.size = m->open.count = 0;
    m->dirty = 1;
    return 1;
}

/* 331270: by 1.5, 2 or 3, as dc_live_play_step_ms. */
static uint32_t world_ms(const ps2_net_match_t *m) {
    return (uint32_t)(m->step_ms * (m->speed < 0 ? 3 : m->speed > 0 ? 6 : 4) / 2);
}

int ps2_net_match_step(ps2_net_match_t *m, ps2_live_world_t *w) {
    if(m->state != PS2_NET_RUNNING)
        return -1;
    if(m->step == 0) {
        m->waiting = !m->alone &&
                     (m->received < m->turn || m->closed < m->turn || /* 18E540 */
                      m->closed - m->confirmed >= PS2_NET_WINDOW);
        if(m->waiting) {
            ++m->waits;
            return 0;
        }
        if(begin_turn(m, w) < 0)
            return -1;
    }
    if(!m->paused && ps2_live_world_tick(w, world_ms(m)) < 0)
        return match_fail(m, "the world failed");
    if(++m->step >= m->steps) {
        m->step = 0;
        ++m->turn;
    }
    return 1;
}

uint32_t ps2_net_match_silence(const ps2_net_match_t *m) { return m->now - m->last_heard; }

static uint32_t mix(uint32_t sum, uint32_t value) {
    sum = (sum ^ value) * 0x01000193u;
    return sum ^ sum >> 15;
}

static uint32_t mix_float(uint32_t sum, float value) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof bits);
    return mix(sum, bits);
}

uint32_t ps2_net_world_sum(const ps2_live_world_t *w) {
    uint32_t sum = mix(mix(0x811C9DC5u, w->world_time_ms), ps2_random_get_state());
    for(int k = 0; k < 3; ++k)
        sum = mix_float(sum, w->market_price[k]);
    for(int p = 1; p < (int)w->registry.player_count; ++p) {
        const ps2_object_player_t *pl = &w->players[p];
        sum = mix(sum, pl->fBA6);
        for(size_t k = 0; pl->resources != NULL && k < pl->resource_count; ++k)
            sum = mix_float(sum, pl->resources[k]);
        for(int q = 1; q < (int)w->registry.player_count; ++q)
            sum = mix(sum, w->diplomacy[p][q]);
        for(int i = 0; i < pl->objects.count; ++i) {
            const ps2_object_t *o = pl->objects.items[i];
            if(o == NULL)
                continue;
            sum = mix(sum, (uint32_t)(uint16_t)o->id | (uint32_t)o->state << 16);
            sum = mix(sum, o->master != NULL ? (uint32_t)o->master->id : ~0u);
            sum = mix_float(mix_float(mix_float(sum, o->hitpoints), o->x), o->y);
            sum = mix_float(sum, o->carried_amount);
        }
    }
    return sum;
}
