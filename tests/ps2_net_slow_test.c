/* Two people over slow telephone lines, thousands of games: what they say each
 * other to begin and to go on has to pass however full the line is. There is no
 * world behind, only the turns, so that it is quick. No network is used. */
#include "ps2_net_game.h"
#include "ps2_net_modem.h"
#include "ps2_live_world.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The world of these games: nothing happens in it. */
static int no_tick(ps2_live_world_t *w, uint32_t ms) { (void)w; (void)ms; return 1; }
static int no_order(ps2_live_world_t *w, const ps2_net_order_t *o, int *detail) {
    (void)w; (void)o; *detail = 0;
    return 1;
}
static void no_heard(ps2_live_world_t *w, int from, unsigned players, const char *text) {
    (void)w; (void)from; (void)players; (void)text;
}
#define ps2_live_world_tick no_tick
#define ps2_net_order_run no_order
#define ps2_net_order_run_partner no_order
#define ps2_net_order_heard no_heard
#include "../src/ps2_net_match.c"

enum { DELAYED = 4096 };
typedef struct {
    ps2_net_modem_line_t line;
    uint8_t flying[DELAYED];      /* what is on its way to the other */
    uint32_t due[DELAYED], head, tail, credit;
} end_t;

static end_t ends[2];
static uint32_t now, noise, rate, delay, errors;

static uint32_t chance(uint32_t limit) {
    noise ^= noise << 13;
    noise ^= noise >> 17;
    noise ^= noise << 5;
    return noise % limit;
}

/* A millisecond of the line, each way. */
static void line_ms(void) {
    for(int i = 0; i < 2; ++i) {
        end_t *e = &ends[i];
        int byte;
        e->credit += rate;
        while(e->credit >= 10000 && (byte = ps2_net_modem_line_take(&e->line)) >= 0) {
            e->credit -= 10000;
            assert(e->head - e->tail < DELAYED);
            e->flying[e->head % DELAYED] =
                (uint8_t)(chance(100000) < errors ? byte ^ 1 << chance(8) : byte);
            e->due[e->head++ % DELAYED] = now + delay;
        }
        if(e->credit > 40 * 10000)
            e->credit = 40 * 10000;
        for(; e->tail != e->head && (int32_t)(now - e->due[e->tail % DELAYED]) >= 0; ++e->tail)
            ps2_net_modem_line_give(&ends[1 - i].line, e->flying[e->tail % DELAYED]);
    }
}

static int end_open(void *c) { ps2_net_modem_line_start(&((end_t *)c)->line, rate); return 1; }
static void end_close(void *c) { (void)c; }
static ps2_net_link_state_t end_state(void *c) { (void)c; return PS2_NET_LINK_UP; }
static int end_send(void *c, const uint8_t *data, size_t size) {
    return ps2_net_modem_line_send(&((end_t *)c)->line, data, size);
}
static int end_receive(void *c, uint8_t *data, size_t size) {
    return ps2_net_modem_line_receive(&((end_t *)c)->line, data, size);
}

typedef struct { uint32_t begins, silence; } result_t; /* ms: from ready to play, and the longest */

/* A whole game: 0 when it does not get to the end. */
static int play(uint32_t seed, int turns, result_t *r) {
    static ps2_net_game_t game[2];
    static ps2_live_world_t world;
    const ps2_net_prints_t prints = {11, 22, 33};
    const ps2_net_person_t people[2] = {{.name = "a", .civ = 1}, {.name = "b", .civ = 9, .color = 5}};
    const ps2_rms_config_t setup = {.map_size = 96, .player_count = 4, .player_civ = 1,
        .ai_civ = 13, .ai_civ_extra = {3, 8}, .difficulty = 1, .population = 75, .resources = 3,
        .player_color = {0, 1, 2, 3}, .people = 1 << 1 | 1 << 2, .rules = PS2_RULES_CURRENT, .seed = 1};
    const ps2_net_link_t link[2] = {
        {&ends[0], end_open, end_send, end_receive, end_state, end_close, NULL},
        {&ends[1], end_open, end_send, end_receive, end_state, end_close, NULL}};
    uint32_t wakes[2] = {0}, step[2] = {0}, both = 0, end;
    int32_t given[2] = {-1, -1};
    memset(ends, 0, sizeof ends);
    memset(r, 0, sizeof *r);
    noise = seed * 2654435761u | 1u;
    now = 1000000;
    for(int i = 0; i < 2; ++i)
        assert(ps2_net_game_open(&game[i], &link[i], i == 0 ? &setup : NULL, &people[i], &prints,
                                 0x1000u + (unsigned)i, now) == 1);
    for(end = now + 1200000; now != end; ++now) {
        line_ms();
        for(int i = 0; i < 2; ++i) {
            ps2_net_game_t *g = &game[i];
            ps2_net_stage_t stage;
            if((int32_t)(now - wakes[i]) < 0)
                continue;
            wakes[i] = now + 2 + chance(15);
            stage = ps2_net_game_poll(g, now);
            if(stage == PS2_NET_ENDED)
                return 0;
            if(stage == PS2_NET_MEETING && i == 1 && g->other_nonce == 0)
                (void)ps2_net_game_join(g, 0);
            if(stage == PS2_NET_LOBBY && i == 1 && g->agreed == 0)
                (void)ps2_net_game_set_ready(g, 1);
            if(stage == PS2_NET_LOBBY && i == 0 && g->count == 0 && ps2_net_game_is_ready(g))
                (void)ps2_net_game_start(g, 1);
            if(stage == PS2_NET_LOADING) {
                if(step[i] == 0) /* the map: nothing is heard meanwhile */
                    step[i] = wakes[i] = now + 1000 + chance(20000);
                else {
                    assert(ps2_net_game_ready(g, &world) == 1);
                    both = now;
                }
            }
            if(stage != PS2_NET_PLAYING || (int32_t)(now - step[i]) < 0)
                continue;
            if(r->begins == 0 && game[0].stage == PS2_NET_PLAYING && game[1].stage == PS2_NET_PLAYING)
                r->begins = now - both;
            if(ps2_net_match_silence(&g->match) > r->silence)
                r->silence = ps2_net_match_silence(&g->match);
            if(g->match.turn != given[i]) {
                ps2_net_order_t order;
                given[i] = g->match.turn;
                ps2_net_order_init(&order, NULL, PS2_NET_CHAT);
                order.player = (uint8_t)(i + 1);
                order.length = (uint8_t)(1 + chance(60));
                memset(order.text, '}', order.length); /* two bytes each in the line */
                if(chance(3) == 0)
                    (void)ps2_net_game_order(g, &order);
            }
            if(ps2_net_game_step(g, &world) > 0)
                step[i] = now + (uint32_t)g->match.step_ms;
        }
        if(game[0].match.turn >= turns && game[1].match.turn >= turns)
            return 1;
    }
    return 0;
}

int main(int argc, char **argv) {
    static const struct { uint32_t rate, delay, errors, begins, silence; } lines[] = {
        {2400, 100, 0, 6000, 6000}, {4800, 100, 20, 6000, 6000}, {4800, 250, 100, 10000, 10000},
        {9600, 100, 20, 4000, 4000}, {14400, 100, 100, 4000, 4000}, {33600, 60, 0, 2000, 2000}};
    const int games = argc > 1 ? atoi(argv[1]) : 300;
    int wrong = 0;
    for(size_t k = 0; k < sizeof lines / sizeof *lines; ++k) {
        result_t most = {0};
        int unfinished = 0, late = 0;
        rate = lines[k].rate;
        delay = lines[k].delay;
        errors = lines[k].errors;
        for(int s = 1; s <= games; ++s) {
            result_t r;
            unfinished += !play((uint32_t)s, 40, &r);
            late += r.begins > lines[k].begins || r.silence > lines[k].silence;
            most.begins = r.begins > most.begins ? r.begins : most.begins;
            most.silence = r.silence > most.silence ? r.silence : most.silence;
        }
        printf("%u bits, %u ms, %u errors: %d games, %d unfinished, %d late; to begin %u ms at most, "
               "silence %u\n", rate, delay, errors, games, unfinished, late, most.begins, most.silence);
        wrong += unfinished + late;
    }
    if(wrong != 0)
        return 1;
    puts("ps2_net_slow_test passed");
    return 0;
}
