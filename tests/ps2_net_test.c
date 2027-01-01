/* Two people play a random map from two processes. Between them only a pair of
 * pipes that loses, repeats, delays, swaps and spoils packets. Before that,
 * bytes that nobody should trust. No network is used. */
#include "ps2_live_test_game.h"
#include "ps2_ai_script.h"
#include "ps2_net_game.h"
#include "ps2_net_test_world.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

enum { LINE = 256, OTHER_WORLD = 1, OTHER_SEED = 2, LEAVES = 4, DIES = 8, OTHER_PROGRAM = 16,
       SILENT = 32, STAYS = 64, RESUMES = 128,
       SHARED = 256, /* two people of one colour lead one people */
       GIVES_UP = 512, BOTH_GIVE_UP = 1024,
       ASKS = 2048 /* the host has a computer on its side, and asks it for wood */ };

typedef struct {
    int in, out, loss, twice, spoilt, delay, jitter, opened, dead, mute;
    uint32_t noise;
    struct { uint32_t due; uint16_t size; uint8_t data[PS2_NET_PACKET_MAX]; } line[LINE];
    uint8_t rest[PS2_NET_PACKET_MAX + 2], got[PS2_NET_PACKET_MAX + 2];
    size_t rest_size, got_size;
    long sent, lost;
} pipe_line_t;

/* The two consoles share a clock of their own, whatever the computer has to do
 * meanwhile: only the one that is behind runs, until it is ahead, and then it
 * gives way to the other. The same game every time. */
static uint64_t now_us[2]; /* own and other's */
static int turn_in = -1, turn_out = -1, second;
static uint32_t clock_ms(void) { return (uint32_t)(now_us[0] / 1000u); }

static void wait_turn(void) {
    uint64_t at;
    ssize_t n;
    while((n = read(turn_in, &at, sizeof at)) < 0 && errno == EINTR) {}
    now_us[1] = n == (ssize_t)sizeof at ? at : UINT64_MAX; /* it has gone */
}

static void nap(uint32_t us) {
    now_us[0] += us;
    if(now_us[0] < now_us[1] || (now_us[0] == now_us[1] && !second))
        return;
    if(write(turn_out, &now_us[0], sizeof now_us[0]) == (ssize_t)sizeof now_us[0])
        wait_turn();
    else
        now_us[1] = UINT64_MAX;
}

static int chance(pipe_line_t *l, int limit) {
    l->noise = l->noise * 1103515245u + 12345u;
    return (int)((l->noise >> 8) % (uint32_t)limit);
}

static int line_open(void *context) { ((pipe_line_t *)context)->opened = 1; return 1; }
static void line_close(void *context) { ((pipe_line_t *)context)->opened = 0; }
static ps2_net_link_state_t line_state(void *context) {
    return ((pipe_line_t *)context)->dead ? PS2_NET_LINK_DOWN : PS2_NET_LINK_UP;
}

/* Writes what has arrived at the other end by now. */
static void line_pump(pipe_line_t *l) {
    const uint32_t at = clock_ms();
    for(;;) {
        int next = -1;
        if(l->rest_size > 0) {
            const ssize_t n = write(l->out, l->rest, l->rest_size);
            if(n <= 0)
                return;
            l->rest_size -= (size_t)n;
            memmove(l->rest, l->rest + n, l->rest_size);
            continue;
        }
        for(int i = 0; i < LINE; ++i)
            if(l->line[i].size != 0 && (int32_t)(at - l->line[i].due) >= 0 &&
               (next < 0 || (int32_t)(l->line[i].due - l->line[next].due) < 0))
                next = i;
        if(next < 0)
            return;
        l->rest[0] = (uint8_t)l->line[next].size;
        l->rest[1] = (uint8_t)(l->line[next].size >> 8);
        memcpy(l->rest + 2, l->line[next].data, l->line[next].size);
        l->rest_size = 2u + l->line[next].size;
        l->line[next].size = 0;
    }
}

static int line_send(void *context, const uint8_t *data, size_t size) {
    pipe_line_t *l = context;
    assert(l->opened && size > 0 && size <= PS2_NET_PACKET_MAX);
    ++l->sent;
    for(int copies = 1 + (chance(l, 100) < l->twice); copies > 0; --copies) {
        if(l->mute || chance(l, 100) < l->loss) {
            ++l->lost;
            continue;
        }
        for(int i = 0; i < LINE; ++i)
            if(l->line[i].size == 0) {
                l->line[i].size = (uint16_t)size;
                memcpy(l->line[i].data, data, size);
                if(chance(l, 100) < l->spoilt)
                    l->line[i].data[chance(l, (int)size)] ^= (uint8_t)(1 << chance(l, 8));
                l->line[i].due = clock_ms() + (uint32_t)(l->delay + chance(l, l->jitter + 1));
                break;
            }
    }
    line_pump(l);
    return 1;
}

static int line_receive(void *context, uint8_t *data, size_t size) {
    pipe_line_t *l = context;
    size_t packet;
    ssize_t n;
    line_pump(l);
    if(l->got_size < 2 && (n = read(l->in, l->got + l->got_size, 2 - l->got_size)) > 0)
        l->got_size += (size_t)n;
    if(l->got_size < 2)
        return 0;
    packet = l->got[0] | (size_t)l->got[1] << 8;
    assert(packet > 0 && packet <= PS2_NET_PACKET_MAX && packet <= size);
    if((n = read(l->in, l->got + l->got_size, packet + 2 - l->got_size)) > 0)
        l->got_size += (size_t)n;
    if(l->got_size < packet + 2)
        return 0;
    memcpy(data, l->got + 2, packet);
    l->got_size = 0;
    return (int)packet;
}

/* Another way over the same pipes (ps2_net_modem_play_test.c). */
static ps2_net_link_t (*other_link)(pipe_line_t *line);

static const ps2_net_prints_t prints = {11, 22, 33};
static ps2_rms_config_t settings(int seed) {
    return (ps2_rms_config_t){
        .map_index = seed % 8, .map_size = 96, .player_count = 4, .player_civ = 1, .ai_civ = 13,
        .ai_civ_extra = {3, 8}, .difficulty = 1, .population = 75, .resources = 3,
        .player_color = {0, 1, 2, 3}, .people = 1 << 1 | 1 << 2, .rules = PS2_RULES_CURRENT, .seed = (uint32_t)seed,
        .game_mode = seed % 5 == 0 ? PS2_RMS_MODE_REGICIDE : PS2_RMS_MODE_RANDOM_MAP};
}

static const ps2_net_person_t persons[2] = {{"Host", 1, 0, 0}, {"Gu\xe9st", 9, 5, 0}};

typedef struct {
    int32_t tick, orders, end, stage, ping, turn, steps, lost, sent, bytes, bad, bad_turn, kinds,
            outcome, alone, step_ms;
    uint32_t silence;
    uint64_t sum[KINDS];
} report_t;

/* The half of each one of a game that both saved (18A980). */
typedef struct {
    uint8_t *data;
    size_t size;
    ps2_net_saved_t mark;
    int asked;
} half_t;

static void note_save(void *context, const ps2_net_order_t *order, int result, int detail) {
    (void)result; (void)detail;
    if(order->kind == PS2_NET_SAVE)
        ((half_t *)context)->asked = 1;
}

/* One console, at 20 frames a second. Sends the parent a report every 100 steps. */
static int console(int host, int seed, int what, int steps, pipe_line_t *line, int out) {
    static ps2_net_game_t game;
    const ps2_net_link_t link = other_link != NULL ? other_link(line) :
        (ps2_net_link_t){line, line_open, line_send, line_receive, line_state, line_close, NULL};
    ps2_rms_config_t setup = settings(seed);
    ps2_net_prints_t mine = prints;
    int heard = 0;
    ps2_campaign_session_t *session = NULL;
    ps2_live_world_t *w = NULL;
    report_t report = {0};
    uint32_t next = 0, begun = clock_ms();
    char message[256] = "";
    half_t half = {0};
    const int me = host || (what & SHARED) ? 1 : 2;
    int resigned = 0, tick = 0, kinds[PS2_NET_KINDS] = {0};
    if(what & ASKS)
        setup.player_team[0] = setup.player_team[2] = 1;
    order_state = 0x1234567u * (unsigned)(host + 1) + (unsigned)seed;
    if((what & OTHER_PROGRAM) && !host)
        mine.program = 34;
    assert(ps2_net_game_open(&game, &link, host ? &setup : NULL, &persons[!host], &mine,
                             0x1000u + (unsigned)host, clock_ms()) == 1);
    while(tick < steps) {
        const ps2_net_stage_t stage = ps2_net_game_poll(&game, clock_ms());
        int rc;
        if(stage == PS2_NET_ENDED)
            break;
        if(stage == PS2_NET_MEETING && clock_ms() - begun > 30000)
            break;
        if(stage == PS2_NET_MEETING && !host && game.other_nonce == 0)
            (void)ps2_net_game_join(&game, 0);
        if(stage == PS2_NET_LOBBY && half.data != NULL && !host)
            assert(memcmp(&game.saved, &half.mark, sizeof half.mark) == 0);
        if(stage == PS2_NET_LOBBY && !host && (what & SHARED) && half.data == NULL &&
           game.setup.player_color[1] != game.setup.player_color[0]) {
            if(game.wish == game.wish_seen) { /* it did not come so by itself */
                ps2_net_person_t same = persons[1];
                same.color = 0;
                assert(ps2_net_game_choose(&game, &same) == 1);
            }
        } else if(stage == PS2_NET_LOBBY && !host && game.agreed == 0)
            (void)ps2_net_game_set_ready(&game, 1);
        if(stage == PS2_NET_LOBBY && host && game.count == 0 && ps2_net_game_is_ready(&game))
            assert(strcmp(game.guest.name, persons[1].name) == 0 && ps2_net_game_start(&game, 1));
        if(stage == PS2_NET_LOADING) {
            assert(game.setup.seed == setup.seed);
            assert((what & SHARED) ? game.setup.ai_civ == 1 && game.setup.player_color[1] == 0 :
                                     game.setup.ai_civ == 9 && game.setup.player_color[1] == 5);
            session = ps2_net_game_session(&game, los_tables, message, sizeof message);
            assert(session != NULL);
            if(half.data != NULL) {
                ps2_live_save_info_t info;
                assert(ps2_live_save_check(half.data, half.size, &info) == 0);
                ps2_func_119858(info.start_random);
            }
            w = ps2_live_world_create_consuming(session, elf_path);
            assert(w != NULL && w->active_player == me);
            assert(!(what & SHARED) || (w->registry.player_count == 4 && session->people == 1 << 1));
            if(half.data == NULL)
                furnish(w);
            else if(ps2_live_save_load(w, half.data, half.size) < 0) {
                fprintf(stderr, "load: %s\n", ps2_live_save_last_error());
                assert(0);
            } else
                assert(w->active_player == me &&
                       ps2_net_world_sum(w) == half.mark.sum);
            if((what & OTHER_WORLD) && !host)
                w->players[1].resources[0] += 1.0f;
            nap(host ? 3000000 : 4500000); /* to make the map */
            assert(ps2_net_game_ready(&game, w) == 1);
            next = clock_ms();
            continue;
        }
        if(stage != PS2_NET_PLAYING) {
            nap(4000);
            continue;
        }
        if((int32_t)(clock_ms() - next) < 0) {
            nap(2000);
            continue;
        }
        if((what & (GIVES_UP | BOTH_GIVE_UP)) && tick == (host ? 1000 : 700) && !resigned &&
           (!host || (what & BOTH_GIVE_UP))) {
            ps2_net_order_t order;
            ps2_net_order_init(&order, w, PS2_NET_RESIGN);
            resigned = ps2_net_game_order(&game, &order);
            assert(resigned == 1);
        }
        if(tick % 30 == 0 && w->players[me].fBA6 == 0) {
            ps2_net_order_t order;
            make_order(w, me, &order);
            rc = ps2_net_game_order(&game, &order);
            assert(rc >= 0 || game.stage == PS2_NET_ENDED);
            kinds[order.kind] += rc > 0;
        }
        if(tick % 500 == 250) { /* those of the match, of any of them */
            static const char hello[] = "Hola \xe1 todos";
            ps2_net_order_t order;
            const int kind = tick / 500 % 3;
            ps2_net_order_init(&order, w, kind == 0 ? PS2_NET_CHAT : kind == 1 ? PS2_NET_SPEED :
                                                                                 PS2_NET_PAUSE);
            order.value = (int16_t)(kind == 0 ? 6 : kind == 1 ? draw(3) - 1 : host);
            order.length = kind == 0 ? sizeof hello - 1 : 0;
            memcpy(order.text, hello, sizeof hello);
            assert(ps2_net_game_order(&game, &order) >= 0 || game.stage == PS2_NET_ENDED);
        }
        if((what & ASKS) && tick % 400 == 100) {
            ps2_net_order_t order;
            ps2_net_order_init(&order, w, PS2_NET_CHAT);
            order.value = 0xFF;
            order.length = 1;
            memcpy(order.text, host ? "4" : "3", 2);
            assert(ps2_net_game_order(&game, &order) >= 0 || game.stage == PS2_NET_ENDED);
        }
        if(tick % 500 == 270 && game.match.paused) {
            ps2_net_order_t order;
            ps2_net_order_init(&order, w, PS2_NET_PAUSE);
            (void)ps2_net_game_order(&game, &order);
        }
        game.match.frame_ms = (uint8_t)(host ? 40 : 40 + seed * 17);
        if(!host && tick == 700 && (what & OTHER_SEED)) {
            what &= ~OTHER_SEED;
            ps2_func_1AAB30();
        }
        if((what & RESUMES) && host && tick == 1000) {
            ps2_net_order_t order;
            ps2_net_order_init(&order, w, PS2_NET_SAVE);
            game.told = game.match.told = (ps2_net_told_t){note_save, &half};
            (void)ps2_net_game_order(&game, &order);
        } else if((what & RESUMES) && !host && tick == 1000)
            game.match.told = (ps2_net_told_t){note_save, &half};
        if((what & RESUMES) && half.data != NULL && half.asked && tick == 1500) {
            /* The game went on after saving; now it is played again from there. */
            /* The other may still need the last turns. */
            for(begun = clock_ms(); clock_ms() - begun < 4000; nap(4000))
                (void)ps2_net_game_poll(&game, clock_ms());
            ps2_net_game_close(&game);
            stop(w, session);
            w = NULL;
            half.asked = 0;
            begun = clock_ms();
            assert(ps2_net_game_open(&game, &link, host ? &game.setup : NULL, &persons[!host], &mine,
                                     0x100000u + (unsigned)host, clock_ms()) == 1);
            assert(!host || ps2_net_game_restore(&game, &half.mark) == 1);
            continue;
        }
        if(!host && tick == 700 && (what & LEAVES))
            break;
        if(host && (what & LEAVES) && !(what & STAYS) && game.gone)
            break;
        if(!host && tick == 700 && (what & DIES))
            _exit(0);
        if(!host && tick == 700 && (what & SILENT))
            line->mute = 1;
        ps2_ground_hide(&w->registry, 0); /* as when it is drawn */
        ps2_ground_show(&w->registry);
        rc = ps2_net_game_step(&game, w);
        if(rc < 0)
            break;
        if(rc == 0) {
            const uint32_t silence = ps2_net_match_silence(&game.match);
            report.silence = silence > report.silence ? silence : report.silence;
            nap(2000);
            continue;
        }
        if(what & ASKS)
            heard |= w->ai_players[3]->script->state.taunt[3] == 1;
        if(half.asked && half.data == NULL) { /* the first step of the turn, on both */
            ps2_live_save_info_t info = {.campaign = -1, .rms = game.setup};
            half.mark = (ps2_net_saved_t){game.match.id, (uint32_t)game.match.turn,
                                          ps2_net_world_sum(w)};
            assert(game.match.step == 1);
            if(ps2_live_save_write(w, &info, &half.data, &half.size) < 0) {
                fprintf(stderr, "save: %s\n", ps2_live_save_last_error());
                assert(0);
            }
        }
        if(line->loss > 0 && chance(line, 100) == 0)
            nap((uint32_t)chance(line, 800) * 1000u); /* a console that falls behind */
        next += (uint32_t)game.match.step_ms;
        if((int32_t)(clock_ms() - next) > 500)
            next = clock_ms(); /* it does not run after what it lost */
        if(++tick % 100 == 0) {
            now.tick = tick;
            observe(w);
            memcpy(report.sum, now.sum, sizeof report.sum);
            report.tick = tick;
            assert(write(out, &report, sizeof report) == (ssize_t)sizeof report);
        }
    }
    report.tick = -tick;
    report.end = game.end;
    report.alone = game.gone;
    report.outcome = w != NULL ? w->outcome : 0;
    if(w != NULL && (what & (GIVES_UP | BOTH_GIVE_UP)))
        assert((w->players[1].fBA6 == 2) == ((what & BOTH_GIVE_UP) != 0));
    assert(!(what & ASKS) || heard); /* the computers of both heard it */
    report.stage = game.stage;
    report.orders = 0;
    for(int k = 0; k < PS2_NET_KINDS; ++k) {
        report.orders += kinds[k];
        report.kinds += kinds[k] > 0;
    }
    report.ping = game.match.ping;
    report.turn = game.match.turn;
    report.steps = game.match.steps;
    report.step_ms = game.match.step_ms;
    report.bad = (int)game.match.packets_bad;
    report.bytes = (int)game.match.bytes_out;
    report.bad_turn = game.match.bad_turn;
    if(what & OTHER_PROGRAM)
        report.end = 100 + (int)(host ? game.refused : game.found[0].refused);
    /* The other may need the last turns; then it goes. */
    for(begun = clock_ms(); game.stage == PS2_NET_PLAYING && tick >= steps &&
                            clock_ms() - begun < 4000;) {
        (void)ps2_net_game_poll(&game, clock_ms());
        nap(4000);
    }
    ps2_net_game_close(&game);
    assert(!line->opened);
    for(begun = clock_ms(); clock_ms() - begun < 1000; nap(4000))
        line_pump(line);
    report.lost = (int)line->lost;
    report.sent = (int)line->sent;
    assert(write(out, &report, sizeof report) == (ssize_t)sizeof report);
    if(w != NULL)
        stop(w, session);
    free(half.data);
    return 0;
}

typedef struct { int loss, twice, spoilt, delay, jitter; } weather_t;

static report_t last[2];
static uint32_t weather; /* another luck for the packets */
/* The steps that both played the same, or minus the first that is not. */
static int play(int seed, int what, int steps, weather_t bad, const char *data) {
    int to[2][2], out[2][2], turn[2][2], same = 0, status;
    pid_t child[2];
    report_t got[2];
    for(int i = 0; i < 2; ++i) {
        assert(pipe(to[i]) == 0 && pipe(out[i]) == 0 && pipe(turn[i]) == 0);
        for(int k = 0; k < 2; ++k)
            assert(fcntl(to[i][k], F_SETFL, O_NONBLOCK) == 0);
    }
    fflush(NULL);
    for(int i = 0; i < 2; ++i)
        if((child[i] = fork()) == 0) {
            pipe_line_t *line = calloc(1, sizeof *line);
            char *args[] = {(char *)"", (char *)(uintptr_t)data, (char *)(uintptr_t)elf_path};
            FILE *archive = open_game(3, args); /* its own place in the file */
            line->in = to[i][0];
            line->out = to[1 - i][1];
            close(to[i][1]); close(to[1 - i][0]); close(out[1 - i][0]); close(out[1 - i][1]);
            turn_in = turn[i][0];
            turn_out = turn[1 - i][1];
            close(turn[i][1]); close(turn[1 - i][0]);
            now_us[0] = now_us[1] = 1000000000u;
            if((second = i) != 0)
                wait_turn();
            line->loss = bad.loss; line->twice = bad.twice; line->spoilt = bad.spoilt;
            line->delay = bad.delay; line->jitter = bad.jitter;
            line->noise = (uint32_t)(seed * 7 + i) + weather * 1000u;
            status = console(i == 0, seed, what, steps, line, out[i][1]);
            free(line);
            fclose(archive);
            fflush(NULL);
            _exit(status);
        }
    for(int i = 0; i < 2; ++i) {
        close(to[i][0]); close(to[i][1]); close(out[i][1]);
        close(turn[i][0]); close(turn[i][1]);
    }
    memset(last, 0, sizeof last);
    for(int ended[2] = {0, 0}; !ended[0] || !ended[1];) {
        for(int i = 0; i < 2; ++i)
            if(!ended[i]) {
                size_t have = 0;
                ssize_t n;
                while(have < sizeof got[i] &&
                      (n = read(out[i][0], (char *)&got[i] + have, sizeof got[i] - have)) > 0)
                    have += (size_t)n;
                if(have == sizeof got[i] && got[i].tick <= 0)
                    last[i] = got[i];
                if(have != sizeof got[i] || got[i].tick <= 0)
                    ended[i] = 1;
            }
        if(ended[0] || ended[1])
            continue;
        assert(got[0].tick == got[1].tick);
        if(same >= 0 && memcmp(got[0].sum, got[1].sum, sizeof got[0].sum) != 0) {
            printf("  different at %d:", got[0].tick);
            for(int k = 0; k < KINDS; ++k)
                if(got[0].sum[k] != got[1].sum[k])
                    printf(" %s", kind_names[k]);
            printf("\n");
            same = -got[0].tick;
        } else if(same >= 0)
            same = got[0].tick;
    }
    for(int i = 0; i < 2; ++i) {
        close(out[i][0]);
        assert(waitpid(child[i], &status, 0) == child[i]);
        if(!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
            printf("  console %d ended badly (%x)\n", i, (unsigned)status);
            same = -1000000;
        }
    }
    printf("map %d what %2d loss %d%% delay %d+%d: %d steps the same; end %d/%d at %d/%d, turn %d of %d "
           "steps, ping %d, orders %d+%d (%d+%d kinds), packets %d (%d lost, %d bad), %d bytes, "
           "longest silence %u/%u\n", seed, what, bad.loss, bad.delay, bad.jitter, same, last[0].end,
           last[1].end, -last[0].tick, -last[1].tick, last[0].turn, last[0].steps, last[0].ping,
           last[0].orders, last[1].orders, last[0].kinds, last[1].kinds, last[0].sent, last[0].lost,
           last[0].bad + last[1].bad, last[0].bytes, last[0].silence, last[1].silence);
    return same;
}

/* A link in memory, for packets made by hand. */
static uint8_t box[PS2_NET_PACKET_MAX], sent[PS2_NET_PACKET_MAX];
static size_t box_size, sent_size;
static int box_open(void *c) { (void)c; return 1; }
static void box_close(void *c) { (void)c; }
static ps2_net_link_state_t box_state(void *c) { (void)c; return PS2_NET_LINK_UP; }
static int box_send(void *c, const uint8_t *data, size_t size) {
    (void)c;
    if(sent_size > 41 && ps2_net_get32(sent + 4) == PS2_NET_HELLO && sent[41] == 4)
        return 1; /* there is only one place: "you are out" stays in it */
    memcpy(sent, data, size);
    sent_size = size;
    return 1;
}
static int box_receive(void *c, uint8_t *data, size_t size) {
    const int got = (int)box_size;
    (void)c;
    assert(box_size <= size);
    memcpy(data, box, box_size);
    box_size = 0;
    return got;
}
static const ps2_net_link_t box_link = {NULL, box_open, box_send, box_receive, box_state, box_close,
                                       NULL};

static void check(uint8_t *data, size_t size) {
    if(size >= 4)
        ps2_net_put32(data, ps2_net_crc(0, data + 4, size - 4));
}

/* One look of each at what the other has sent. */
static uint32_t now_box = 1000;
static void look(ps2_net_game_t *host, ps2_net_game_t *guest, int times) {
    for(int i = 0; i < times; ++i) {
        now_box += 260;
        sent_size = 0;
        ps2_net_game_poll(host, now_box);
        memcpy(box, sent, box_size = sent_size);
        sent_size = 0;
        ps2_net_game_poll(guest, now_box);
        memcpy(box, sent, box_size = sent_size);
    }
}

/* A guest with a host, until both have to make the map. */
static void meet(ps2_net_game_t *host, ps2_net_game_t *guest, const ps2_rms_config_t *setup) {
    box_size = 0;
    assert(ps2_net_game_open(host, &box_link, setup, &persons[0], &prints, 77, now_box) == 1);
    assert(ps2_net_game_open(guest, &box_link, NULL, &persons[1], &prints, 99, now_box) == 1);
    look(host, guest, 3);
    /* The guest sees the game and is not in it until it asks. */
    assert(host->stage == PS2_NET_MEETING && guest->stage == PS2_NET_MEETING && sent_size == 0);
    assert(guest->found[0].nonce == 77 && strcmp(guest->found[0].name, "Host") == 0 &&
           guest->found[0].setup.seed == setup->seed && !guest->found[0].full);
    assert(ps2_net_game_join(guest, 1) == 0 && ps2_net_game_join(guest, 0) == 1);
    look(host, guest, 4);
    assert(host->stage == PS2_NET_LOBBY && guest->stage == PS2_NET_LOBBY);
    /* The host sees who it is; what it chose is in the settings of both. */
    assert(strcmp(host->guest.name, persons[1].name) == 0 && host->setup.ai_civ == 9);
    assert(memcmp(&host->setup, &guest->setup, sizeof host->setup) == 0);
    /* It does not start until the guest is ready, for these settings. */
    look(host, guest, 100);
    assert(host->stage == PS2_NET_LOBBY && ps2_net_game_start(host, 1) == 0);
    assert(ps2_net_game_set_ready(guest, 1) == 1);
    look(host, guest, 2);
    assert(ps2_net_game_is_ready(host));
    {
        ps2_rms_config_t other = host->setup;
        other.map_index = (other.map_index + 1) % 8;
        other.ai_civ = 2; /* not for the host to say */
        assert(ps2_net_game_change(host, &other) == 1 && !ps2_net_game_is_ready(host));
        look(host, guest, 3);
        assert(guest->agreed == 0 && ps2_net_game_start(host, 1) == 0 && host->setup.ai_civ == 9);
        assert(guest->setup.map_index == other.map_index);
        other.map_index = setup->map_index;
        assert(ps2_net_game_change(host, &other) == 1);
    }
    {
        ps2_net_person_t mine = {"Other", 200, 2, 3}; /* no such civilization, a colour in use */
        assert(ps2_net_game_choose(guest, &mine) == 1 && ps2_net_game_set_ready(guest, 1) == 0);
        look(host, guest, 3);
        assert(host->setup.ai_civ == 9 && host->setup.player_color[1] == 5 && host->setup.player_team[1] == 3);
        assert(strcmp(host->guest.name, "Other") == 0);
        assert(ps2_net_game_choose(guest, &persons[1]) == 1);
        look(host, guest, 3);
    }
    assert(ps2_net_game_set_ready(guest, 1) == 1);
    look(host, guest, 2);
    /* The count, which both see and either can stop. */
    assert(ps2_net_game_start(host, 1) == 1);
    look(host, guest, 8);
    assert(host->count > 6 && host->count < 10 && guest->count >= host->count);
    assert(ps2_net_game_set_ready(guest, 0) == 1);
    look(host, guest, 2);
    assert(host->count == 0 && guest->count == 0);
    assert(ps2_net_game_set_ready(guest, 1) == 1);
    look(host, guest, 2);
    assert(ps2_net_game_start(host, 1) == 1);
    look(host, guest, 5);
    assert(ps2_net_game_start(host, 0) == 1);
    look(host, guest, 60);
    assert(host->stage == PS2_NET_LOBBY && guest->count == 0 && ps2_net_game_start(host, 1) == 1);
    look(host, guest, 45);
    box_size = 0;
    assert(host->stage == PS2_NET_LOADING && guest->stage == PS2_NET_LOADING);
    assert(memcmp(&host->setup, &guest->setup, sizeof host->setup) == 0);
}

/* Who is put out, who goes and who is silent before the game. */
static void test_lobby(void) {
    static ps2_net_game_t host, guest, late;
    const ps2_rms_config_t setup = settings(1);
    const ps2_net_person_t ugly = {"a\n\x01%s\xff", 3, 4, 0};
    for(int way = 0; way < 5; ++way) {
        box_size = 0;
        assert(ps2_net_game_open(&host, &box_link, &setup, &persons[0], &prints, 77, now_box) == 1);
        assert(ps2_net_game_open(&guest, &box_link, NULL, &ugly, &prints, 99, now_box) == 1);
        look(&host, &guest, 2);
        assert(ps2_net_game_join(&guest, 0) == 1);
        look(&host, &guest, 3);
        assert(host.stage == PS2_NET_LOBBY && strcmp(host.guest.name, "a??%s\xff") == 0);
        /* Another one that looks sees that there is no place. */
        assert(ps2_net_game_open(&late, &box_link, NULL, &persons[1], &prints, 55, now_box) == 1);
        sent_size = 0;
        now_box += 260;
        ps2_net_game_poll(&host, now_box);
        memcpy(box, sent, box_size = sent_size);
        ps2_net_game_poll(&late, now_box);
        assert(late.found[0].full && ps2_net_game_join(&late, 0) == 0);
        if(way == 0) {
            assert(ps2_net_game_eject(&host) == 1 && host.stage == PS2_NET_MEETING);
            memcpy(box, sent, box_size = sent_size);
            ps2_net_game_poll(&guest, now_box);
            assert(guest.end == PS2_NET_END_EJECTED && ps2_net_game_end_string(&guest) == 0x25C9);
            /* It asks again, as it was: no. */
            guest.stage = PS2_NET_LOBBY;
            guest.end = PS2_NET_END_NONE;
            look(&host, &guest, 3);
            assert(host.stage == PS2_NET_MEETING && guest.end == PS2_NET_END_EJECTED);
        } else if(way == 1) {
            ps2_net_game_close(&guest);
            memcpy(box, sent, box_size = sent_size);
            ps2_net_game_poll(&host, now_box);
            assert(host.stage == PS2_NET_MEETING && host.other_nonce == 0);
        } else if(way == 2) {
            ps2_net_game_close(&host);
            memcpy(box, sent, box_size = sent_size);
            ps2_net_game_poll(&guest, now_box);
            assert(guest.end == PS2_NET_END_LEFT && ps2_net_game_end_string(&guest) == 0x25CA);
        } else {
            ps2_net_game_t *one = way == 3 ? &host : &guest;
            box_size = 0;
            assert(ps2_net_game_poll(one, now_box + 119000) == PS2_NET_LOBBY);
            ps2_net_game_poll(one, now_box + 121000);
            assert(way == 3 ? host.stage == PS2_NET_MEETING : guest.end == PS2_NET_END_LOST);
        }
    }
    /* A game that is no longer heard of leaves the list. */
    look(&host, &late, 1);
    now_box += 6000;
    box_size = 0;
    ps2_net_game_poll(&late, now_box);
    assert(late.found[0].nonce == 0);
}

/* 18E020 and 379AE0: what is said arrives once and in order over a link that
 * loses packets, and what was left to chance is not known until the start. */
static void test_talk(void) {
    static ps2_net_game_t host, guest;
    ps2_rms_config_t setup = settings(1), was;
    const ps2_net_person_t any = {"Guest", PS2_NET_CIV_ANY, 5, 2};
    char text[300];
    int maps[14] = {0}, civs[14] = {0}, heard = 0, said = 0;
    setup.player_civ = PS2_NET_CIV_ANY;
    setup.map_index = PS2_NET_MAP_ANY;
    assert(!ps2_net_setup_valid(&setup) && ps2_net_setup_offered(&setup));
    box_size = 0;
    assert(ps2_net_game_open(&host, &box_link, &setup, &persons[0], &prints, 77, now_box) == 1);
    assert(ps2_net_game_say(&host, "alone") == 1 && host.said_waiting == 0 && host.line_count == 1);
    assert(ps2_net_game_open(&guest, &box_link, NULL, &any, &prints, 99, now_box) == 1);
    look(&host, &guest, 2);
    assert(guest.found[0].setup.map_index == PS2_NET_MAP_ANY && ps2_net_game_join(&guest, 0) == 1);
    look(&host, &guest, 4);
    assert(guest.stage == PS2_NET_LOBBY && host.setup.ai_civ == PS2_NET_CIV_ANY);
    memset(text, 'x', sizeof text);
    text[299] = 0;
    assert(ps2_net_game_say(&host, "") == 0 && ps2_net_game_say(&host, ";") == 0);
    /* Each one has its own box, and a packet of three is lost. */
    for(int round = 0; heard < 200 || host.said_waiting > 0; ++round) {
        assert(round < 6000);
        if(said < 200) {
            char line[32];
            snprintf(line, sizeof line, "number %d", said);
            if(ps2_net_game_say(&host, line)) {
                assert(strcmp(host.line[(host.line_count - 1) % PS2_NET_LINES].text, line) == 0);
                ++said;
            } else
                assert(host.said_waiting == PS2_NET_SAID);
        }
        now_box += 50;
        host.last_hello = guest.last_hello = now_box; /* only what is said goes */
        sent_size = 0;
        ps2_net_game_poll(&host, now_box);
        memcpy(box, sent, box_size = draw(3) == 0 ? 0 : sent_size);
        sent_size = 0;
        ps2_net_game_poll(&guest, now_box);
        memcpy(box, sent, box_size = draw(3) == 0 ? 0 : sent_size);
        assert(guest.line_count - (uint32_t)heard <= 1);
        if(guest.line_count != (uint32_t)heard) {
            char line[32];
            const ps2_net_line_t *l = &guest.line[heard % PS2_NET_LINES];
            snprintf(line, sizeof line, "number %d", heard++);
            assert(strcmp(l->text, line) == 0 && l->player == PS2_NET_HOST && !l->team);
        }
    }
    box_size = 0;
    /* 18DF80: only for the team, and it is not the same. */
    assert(ps2_net_game_say(&guest, ";secret") == 1 && guest.said_waiting == 0);
    setup = host.setup;
    setup.player_team[0] = 2;
    assert(ps2_net_game_change(&host, &setup) == 1);
    look(&host, &guest, 3);
    assert(ps2_net_game_say(&guest, ";together") == 1 && guest.said_waiting == 1);
    assert(ps2_net_game_say(&guest, text) == 1);
    look(&host, &guest, 1);
    now_box += 260;
    host.last_hello = guest.last_hello = now_box + 1000;
    for(int i = 0; i < 6; ++i) {
        now_box += 260;
        host.last_hello = guest.last_hello = now_box;
        sent_size = 0;
        ps2_net_game_poll(&guest, now_box);
        memcpy(box, sent, box_size = sent_size);
        sent_size = 0;
        ps2_net_game_poll(&host, now_box);
        memcpy(box, sent, box_size = sent_size);
    }
    {
        const ps2_net_line_t *l = &host.line[(host.line_count - 2) % PS2_NET_LINES];
        assert(strcmp(l->text, "together") == 0 && l->team == 1 && l->player == PS2_NET_GUEST);
        l = &host.line[(host.line_count - 1) % PS2_NET_LINES];
        assert(strlen(l->text) == PS2_NET_ORDER_TEXT && l->team == 0);
    }
    /* The draw: at the start, and the same for both. */
    box_size = 0;
    assert(ps2_net_game_set_ready(&guest, 1) == 1);
    look(&host, &guest, 3);
    was = host.setup;
    assert(ps2_net_game_start(&host, 1) == 1);
    look(&host, &guest, 30);
    assert(host.count > 0 && memcmp(&was, &host.setup, sizeof was) == 0 &&
           guest.setup.map_index == PS2_NET_MAP_ANY);
    look(&host, &guest, 20);
    assert(host.stage == PS2_NET_LOADING && guest.stage == PS2_NET_LOADING);
    assert(ps2_net_setup_valid(&host.setup) && host.setup.seed == was.seed &&
           memcmp(&host.setup, &guest.setup, sizeof was) == 0);
    /* 377000: every map and civilization comes, and no two civilizations alike. */
    for(uint32_t i = 0; i < 20000; ++i) {
        ps2_rms_config_t s = was;
        s.player_count = 2 + (int)(i % 3);
        s.ai_civ_extra[0] = s.ai_civ_extra[1] = PS2_NET_CIV_ANY;
        ps2_net_setup_draw(&s, i * 2654435761u);
        assert(ps2_net_setup_valid(&s) && s.player_civ != s.ai_civ);
        assert(s.player_count < 4 || (s.ai_civ_extra[0] != s.ai_civ_extra[1] && s.ai_civ_extra[1] != s.ai_civ));
        assert(s.map_index != 5 && s.map_index != 6 && s.map_index != 7 &&
               (s.map_index != 11 || s.player_count == 2));
        ++maps[s.map_index];
        ++civs[s.player_civ];
    }
    for(int i = 0; i < 14; ++i)
        assert((i >= 5 && i <= 7) || maps[i] > 400);
    for(int i = 1; i < 14; ++i)
        assert(civs[i] > 1200 && civs[i] < 1900);
}

static void test_orders(void) {
    ps2_net_order_t order, read;
    uint8_t data[PS2_NET_ORDER_MAX], again[PS2_NET_ORDER_MAX];
    for(int i = 0; i < 400000; ++i) {
        const size_t size = (size_t)draw(PS2_NET_ORDER_MAX + 1);
        uint8_t *exact = malloc(size + 1); /* the sanitizer sees one more */
        int n;
        for(size_t k = 0; k < size; ++k)
            exact[k] = (uint8_t)draw(256);
        if(size > 1 && i % 2)
            exact[1] = (uint8_t)(1 + draw(PS2_NET_KINDS - 1));
        if(size > 2 && i % 4)
            exact[2] = (uint8_t)draw(42);
        exact = realloc(exact, size > 0 ? size : 1);
        n = ps2_net_order_read(&read, exact, size);
        if(n > 0) {
            assert((size_t)n <= size && ps2_net_order_write(&read, again, sizeof again) == n &&
                   memcmp(again, exact, (size_t)n) == 0);
        }
        free(exact);
    }
    ps2_net_order_init(&order, NULL, PS2_NET_GO);
    order.count = PS2_NET_ORDER_UNITS;
    assert(ps2_net_order_write(&order, data, sizeof data) == 2 + 1 + 80 + 2 + 8);
    assert(ps2_net_order_write(&order, data, 92) == -1);
    order.kind = PS2_NET_PATROL;
    order.length = PS2_NET_ORDER_POINTS;
    assert(ps2_net_order_write(&order, data, sizeof data) == 2 + 1 + 80 + 1 + 80);
    order.length = PS2_NET_ORDER_POINTS + 1;
    assert(ps2_net_order_write(&order, data, sizeof data) == -1);
    ps2_net_order_init(&order, NULL, PS2_NET_CHAT);
    assert(ps2_net_order_write(&order, data, sizeof data) == -1); /* nothing said */
    order.length = PS2_NET_ORDER_TEXT;
    memset(order.text, 'a', PS2_NET_ORDER_TEXT);
    assert(ps2_net_order_write(&order, data, sizeof data) == PS2_NET_ORDER_MAX);
    assert(ps2_net_order_read(&read, data, sizeof data) == PS2_NET_ORDER_MAX &&
           strlen(read.text) == PS2_NET_ORDER_TEXT);
    data[40] = '\n';
    assert(ps2_net_order_read(&read, data, sizeof data) == -1);
    ps2_net_order_init(&order, NULL, PS2_NET_GO);
    order.count = PS2_NET_ORDER_UNITS + 1;
    assert(ps2_net_order_write(&order, data, sizeof data) == -1);
}

static void test_packets(void) {
    static ps2_net_game_t host, guest;
    static ps2_net_match_t a, b;
    const ps2_rms_config_t setup = settings(1);
    uint8_t good[PS2_NET_PACKET_MAX], *exact;
    size_t size = 0;
    uint32_t t = 3000;
    long taken = 0, lines = 0;
    meet(&host, &guest, &setup);

    /* Greetings spoilt with a right check: refused, or settings that can be played. */
    for(int i = 0; i < 200000; ++i) {
        static ps2_net_game_t one, two;
        static ps2_rms_config_t before;
        static uint32_t lines_before[2];
        const int side = i & 1; /* who hears it */
        ps2_net_game_t *hears = side ? &two : &one;
        if(i % 40 < 2) {
            assert(ps2_net_game_open(&one, &box_link, &setup, &persons[0], &prints, 77, now_box) == 1);
            assert(ps2_net_game_open(&two, &box_link, NULL, &persons[1], &prints, 99, now_box) == 1);
            box_size = 0;
            if(i % 80 < 40) {
                look(&one, &two, 2);
                assert(ps2_net_game_join(&two, 0) == 1);
                look(&one, &two, 3);
                assert(one.stage == PS2_NET_LOBBY && two.stage == PS2_NET_LOBBY);
            }
        }
        if(two.stage == PS2_NET_MEETING && draw(2))
            (void)ps2_net_game_join(&two, draw(PS2_NET_FOUND + 1) - 1);
        box_size = sent_size = 0;
        now_box += 260;
        ps2_net_game_poll(side ? &one : &two, now_box);
        if(sent_size > 0)
            memcpy(good, sent, size = sent_size);
        memcpy(box, good, size);
        box_size = draw(10) == 0 ? (size_t)draw(PS2_NET_PACKET_MAX + 1) : size;
        for(int k = draw(4); k > 0 && box_size > 12; --k)
            box[12 + draw((int)box_size - 12)] = (uint8_t)(draw(2) ? draw(256) : draw(6));
        if(hears->stage == PS2_NET_LOBBY && draw(3) == 0) { /* or something said */
            const int length = draw(4) ? draw(PS2_NET_ORDER_TEXT + 1) : draw(256);
            for(int k = 12; k < 32 + length; ++k)
                box[k] = (uint8_t)(k < 32 ? 0 : draw(256));
            ps2_net_put32(box + 4, PS2_NET_TALK);
            ps2_net_put32(box + 12, hears->other_nonce);
            ps2_net_put32(box + 16, hears->nonce);
            ps2_net_put32(box + 20, hears->heard_number + (uint32_t)draw(3));
            ps2_net_put32(box + 24, hears->said_number - (uint32_t)draw(3));
            box[28] = (uint8_t)length;
            box[29] = (uint8_t)draw(3);
            box_size = (size_t)(32 + length + (draw(5) ? 0 : draw(5) - 2));
            (void)ps2_net_game_say(hears, draw(2) ? "hola" : ";hola");
        }
        check(box, box_size);
        ps2_net_game_poll(hears, now_box);
        lines += hears->line_count - lines_before[side] > 0;
        lines_before[side] = hears->line_count;
        assert(hears->said_waiting <= PS2_NET_SAID);
        for(int k = 0; k < PS2_NET_LINES; ++k) {
            const char *text = hears->line[k].text;
            assert(memchr(text, 0, sizeof hears->line[k].text) != NULL);
            for(; *text != 0; ++text)
                assert((uint8_t)*text >= 0x20 && ((uint8_t)*text < 0x7F || (uint8_t)*text > 0xA0));
        }
        assert(ps2_net_setup_offered(&one.setup) &&
               (one.stage <= PS2_NET_LOBBY || ps2_net_setup_valid(&one.setup)));
        if(two.stage >= PS2_NET_LOBBY && two.stage < PS2_NET_ENDED && two.setup.map_size != 0) {
            assert(ps2_net_setup_offered(&two.setup) &&
                   (two.stage == PS2_NET_LOBBY || ps2_net_setup_valid(&two.setup)));
            taken += memcmp(&before, &two.setup, sizeof before) != 0;
            before = two.setup;
        }
        for(int k = 0; k < PS2_NET_FOUND; ++k)
            assert(two.found[k].nonce == 0 || two.found[k].refused != PS2_NET_REFUSED_NONE ||
                   ps2_net_setup_offered(&two.found[k].setup));
        assert(one.guest.name[PS2_NET_NAME - 1] == 0 && two.guest.name[PS2_NET_NAME - 1] == 0);
    }
    assert(taken > 1000 && lines > 1000);

    /* What does not match is said, on both sides. */
    for(int field = 12; field <= 24; field += 4) {
        static const ps2_net_refused_t why[] = {PS2_NET_REFUSED_RULES, PS2_NET_REFUSED_DATA,
                                                PS2_NET_REFUSED_DATA, PS2_NET_REFUSED_PROGRAM};
        static ps2_net_game_t one, two;
        assert(ps2_net_game_open(&one, &box_link, &setup, &persons[0], &prints, 77, now_box) == 1);
        assert(ps2_net_game_open(&two, &box_link, NULL, &persons[1], &prints, 99, now_box) == 1);
        box_size = 0;
        ps2_net_game_poll(&one, now_box);
        memcpy(box, sent, box_size = sent_size);
        box[field] ^= 1;
        check(box, box_size);
        ps2_net_game_poll(&two, now_box);
        assert(two.found[0].refused == why[(field - 12) / 4] && ps2_net_game_join(&two, 0) == 0);
        two.found[0].refused = PS2_NET_REFUSED_NONE; /* it insists */
        assert(ps2_net_game_join(&two, 0) == 1);
        ps2_net_game_poll(&two, now_box);
        memcpy(box, sent, box_size = sent_size);
        box[field] ^= 1;
        check(box, box_size);
        ps2_net_game_poll(&one, now_box);
        assert(one.stage == PS2_NET_MEETING && one.refused == why[(field - 12) / 4] &&
               strcmp(one.refused_name, persons[1].name) == 0);
    }

    /* Packets of the match: nobody can push the turns, fill the queue or bring
     * an order of somebody else. */
    assert(ps2_net_match_init(&a, 5, 1, 2, 0) == 1 && ps2_net_match_init(&b, 5, 2, 1, 0) == 1);
    assert(ps2_net_match_init(&b, 5, 2, 2, 0) == -1);
    assert(ps2_net_match_init(&b, 5, 2, 1, 0) == 1);
    t = 1;
    taken = 0;
    for(int i = 0; i < 400000; ++i) {
        ps2_net_order_t order;
        ps2_net_match_t *from = &b;
        if(from->open.size == 0 || i % 50 == 0) {
            /* As if turns went by there, without a world. */
            from->mine[2].turn = 2;
            from->mine[2].size = from->mine[2].count = 0;
            for(int k = draw(5); k > 0; --k) {
                ps2_net_order_init(&order, NULL, 1 + draw(PS2_NET_SPEED));
                order.player = 2;
                order.count = (uint8_t)draw(10);
                from->mine[2].count++;
                from->mine[2].data[from->mine[2].size] = (uint8_t)ps2_net_order_write(
                    &order, from->mine[2].data + from->mine[2].size + 1, PS2_NET_ORDER_MAX);
                from->mine[2].size += 1 + from->mine[2].data[from->mine[2].size];
            }
            from->open.size = 1;
            from->closed = 2;
            from->dirty = 1;
            size = ps2_net_match_poll(from, ++t, good);
            assert(size > 0);
        }
        if(a.received != 1 || a.state != PS2_NET_RUNNING || a.confirmed != 1)
            assert(ps2_net_match_init(&a, 5, 1, 2, t) == 1);
        exact = malloc(size + 64);
        memcpy(exact, good, size);
        {
            size_t cut = draw(8) == 0 ? (size_t)draw((int)size + 1) : size;
            for(int k = draw(4); k > 0 && cut > 12; --k)
                exact[12 + draw((int)cut - 12)] = (uint8_t)(draw(2) ? draw(256) : draw(4));
            check(exact, cut);
            exact = realloc(exact, cut > 0 ? cut : 1);
            taken += ps2_net_match_receive(&a, exact, cut);
        }
        assert(a.received >= 1 && a.received <= a.closed + PS2_NET_DELAY && a.confirmed <= a.closed);
        free(exact);
    }
    assert(taken > 1000);

    /* An order the turn has no room for waits for the next. */
    assert(ps2_net_match_init(&a, 5, 1, 2, 0) == 1);
    for(int i = 0; i <= PS2_NET_TURN_ORDERS; ++i) {
        ps2_net_order_t order;
        ps2_net_order_init(&order, NULL, PS2_NET_SPY);
        order.player = 1;
        assert(ps2_net_match_order(&a, &order) == (i < PS2_NET_TURN_ORDERS));
        order.player = 2;
        assert(ps2_net_match_order(&a, &order) == -1);
    }
    /* Alone it does not go on by itself, and it ends. */
    assert(ps2_net_match_poll(&a, 59000, good) > 0 && a.state == PS2_NET_RUNNING);
    assert(ps2_net_match_poll(&a, 60000, good) == 0 && a.state == PS2_NET_LOST);
}

/* The ground of an enemy's building changes in the world at once and at the
 * screen when it is seen. */
static void test_ground(ps2_live_world_t *w) {
    const ps2_object_registry_t *world = &w->registry;
    ps2_object_t *building = NULL;
    ps2_scn_tile_t *tile;
    size_t at;
    uint8_t before;
    for(int32_t i = 0; i < world->capacity; ++i)
        if(world->objects[i] != NULL && world->objects[i]->owner == w->player_ptrs[1] &&
           world->objects[i]->pool_type == 80 && world->objects[i]->master->f4C >= 1.0f &&
           (world->visibility_tiles[(int)world->objects[i]->y * w->map_copy.width +
                                    (int)world->objects[i]->x] &
            w->player_ptrs[2]->fog_visible_mask) == 0)
            building = world->objects[i];
    assert(building != NULL && world->hidden_ground != NULL);
    at = (size_t)((int)building->y * w->map_copy.width + (int)building->x);
    tile = &w->map_copy.tiles[at];
    for(int round = 0; round < 2; ++round) {
        before = tile->terrain;
        assert(ps2_func_270A20(building, &w->building_terrain_view, round == 0 ? 29 : 30) == 1);
        assert(tile->terrain == (round == 0 ? 29 : 30) && world->hidden_ground->count > 0);
        assert(ps2_func_270A20(building, &w->building_terrain_view, round == 0 ? 31 : 7) == 1);
        ps2_ground_hide(world, 0);
        assert(tile->terrain == before);
        ps2_ground_hide(world, 0);
        ps2_ground_show(world);
        assert(tile->terrain == (round == 0 ? 31 : 7));
        ps2_ground_show(world);
        if(round == 0) {
            const uint32_t flags = world->visibility_tiles[at];
            world->visibility_tiles[at] |= w->player_ptrs[2]->fog_visible_mask;
            ps2_ground_hide(world, 0);
            assert(tile->terrain == 31);
            ps2_ground_show(world);
            world->visibility_tiles[at] = flags; /* what was seen stays so */
            ps2_ground_hide(world, 0);
            assert(tile->terrain == 31);
            ps2_ground_show(world);
        }
    }
    ps2_ground_hide(world, 1);
    assert(tile->terrain == 7 && world->hidden_ground->count == 0);
    ps2_ground_show(world);
}

/* Orders with any numbers, on a world that has to stand them. */
static void test_hostile_orders(int count) {
    ps2_rms_config_t setup = settings(3);
    static ps2_net_game_t host, guest;
    ps2_campaign_session_t *session;
    ps2_live_world_t *w;
    char message[256] = "";
    long did = 0;
    meet(&host, &guest, &setup);
    session = ps2_net_game_session(&guest, los_tables, message, sizeof message);
    assert(session != NULL && (w = ps2_live_world_create_consuming(session, elf_path)) != NULL);
    furnish(w);
    test_ground(w);
    for(int i = 0; i < count; ++i) {
        ps2_net_order_t order;
        const int mode = draw(3);
        int rc;
        make_order(w, 1 + draw(2), &order);
        if(mode > 0) {
            if(draw(3) == 0) order.kind = (uint8_t)(1 + draw(PS2_NET_WORLD_KINDS - 1));
            if(order.kind == PS2_NET_RESIGN) order.kind = PS2_NET_GO;
            if(draw(3) == 0) order.value = (int16_t)(draw(4) ? draw(900) : draw(65536) - 32768);
            if(draw(3) == 0) order.amount = draw(2) ? draw(20) - 10 : (int32_t)(order_state);
            if(draw(3) == 0) order.target = draw(2) ? draw(w->registry.capacity) : draw(65536) - 32768;
            if(draw(4) == 0) {
                order.length = (uint8_t)draw(PS2_NET_ORDER_POINTS + 1);
                for(int k = 0; k < order.length; ++k)
                    order.points[k][draw(2)] = draw(4) ? (float)draw(96) : draw(2) ? 3e38f : -2.5f;
            }
            if(draw(4) == 0) { order.x = (float)(draw(400) - 150); order.y = (float)draw(97); }
            if(draw(8) == 0) { order.x = 3e38f; order.y = -3e38f; }
            if(draw(4) == 0) {
                order.count = (uint8_t)(1 + draw(40));
                for(int k = 0; k < order.count; ++k)
                    order.units[k] = (int16_t)(draw(3) ? draw(w->registry.capacity) : draw(65536) - 32768);
            }
        }
        rc = ps2_net_order_run(w, &order, NULL);
        if(rc < 0)
            printf("  order %d kind %d value %d amount %d target %d at %g %g, %d units: %s\n", i,
                   order.kind, order.value, (int)order.amount, (int)order.target, order.x, order.y,
                   order.count, ps2_live_world_last_error());
        assert(rc >= 0);
        did += rc > 0;
        assert(w->active_player == 2 && w->order_quiet == 0);
        if(i % 5 == 0)
            assert(ps2_live_world_tick(w, 50) >= 0);
    }
    printf("%d hostile orders, %ld did something\n", count, did);
    stop(w, session);
}

/* 2FC350: two people of one colour lead one people against the computers. */
static void test_shared(const char *data) {
    static const weather_t home = {2, 1, 1, 5, 20};
    assert(play(1, SHARED, 3000, home, data) == 3000 && last[0].end == 0);
    assert(last[0].orders > 50 && last[1].orders > 50);
    assert(play(3, SHARED | RESUMES, 3000, home, data) == 3000 && last[0].end == 0);
    /* 19C880: it gives up when the two have, not when one has. */
    assert(play(1, SHARED | GIVES_UP, 2000, home, data) == 2000 && last[0].outcome == 0);
    assert(play(1, SHARED | BOTH_GIVE_UP, 2000, home, data) == 2000 && last[0].outcome == -1 &&
           last[1].outcome == -1);
    /* One goes: the other goes on with all of it. */
    (void)play(1, SHARED | LEAVES | STAYS, 3000, home, data);
    assert(last[0].end == PS2_NET_END_NONE && last[0].alone && last[0].tick == -3000 &&
           last[0].outcome == 0);
}

int main(int argc, char **argv) {
    static const weather_t fair = {0, 0, 0, 1, 2}, home = {2, 1, 1, 5, 20}, storm = {20, 10, 5, 60, 150};
    FILE *archive;
    int wrong = 0;
    (void)start; (void)ticks; (void)write_save; (void)used_groups;
    if(argc < 3)
        return 2;
    signal(SIGPIPE, SIG_IGN);
    setbuf(stdout, NULL);
    order_state = 0xABCDEF1u;
    test_orders();
    test_lobby();
    test_talk();
    test_packets();
    puts("spoilt packets: passed");
    archive = open_game(3, argv);
    if(argc == 4) {
        test_shared(argv[1]);
        puts("shared people: passed");
        return 0;
    }
    if(argc > 4) { /* MAPS STEPS: long ones, and others with all that can happen */
        const int maps = atoi(argv[3]), steps = atoi(argv[4]);
        for(int m = 1; m <= maps; ++m) {
            weather = (uint32_t)m;
            wrong += play(m, 0, steps, m % 3 == 0 ? storm : home, argv[1]) != steps;
            wrong += play(3, RESUMES, 3000, m % 3 == 0 ? storm : home, argv[1]) != 3000 ||
                     last[0].end != 0;
            (void)play(1, LEAVES | STAYS, 3000, home, argv[1]);
            wrong += last[0].end != PS2_NET_END_NONE || !last[0].alone || last[0].tick != -3000;
        }
        printf("%d wrong\n", wrong);
        test_hostile_orders(steps);
        return wrong != 0;
    }
    test_hostile_orders(4000);
    assert(play(1, 0, 3000, fair, argv[1]) == 3000 && last[0].end == 0);
    assert(play(2, 0, 3000, home, argv[1]) == 3000 && last[0].step_ms == 80);
    assert(play(5, 0, 2000, storm, argv[1]) == 2000 && last[0].steps * last[0].step_ms >= last[0].ping);
    /* The slower one makes the steps longer, for both. */
    assert(last[0].step_ms == PS2_NET_STEP_MS_MAX && last[1].step_ms == PS2_NET_STEP_MS_MAX);
    /* Saved, played on, left, met again and played from the saved game. */
    assert(play(3, RESUMES, 3000, home, argv[1]) == 3000 && last[0].end == 0);
    test_shared(argv[1]);
    assert(play(1, ASKS, 3000, home, argv[1]) == 3000 && last[0].end == 0);
    /* A difference is found in the next sums, and both know. */
    {
        const int same = play(1, OTHER_SEED, 3000, home, argv[1]);
        assert(same < 0 || same == 700); /* or found before the next record */
    }
    assert(last[0].end == PS2_NET_END_SYNC && last[1].end == PS2_NET_END_SYNC);
    assert(play(1, OTHER_WORLD, 1000, home, argv[1]) == 0);
    assert(last[0].end == PS2_NET_END_WORLDS && last[1].end == PS2_NET_END_WORLDS);
    /* The other leaves: its player gives up and the game goes on (18C610). */
    (void)play(1, LEAVES | STAYS, 3000, home, argv[1]);
    assert(last[0].end == PS2_NET_END_NONE && last[0].alone && last[0].tick == -3000);
    assert(last[0].silence < 2000 && last[0].steps == PS2_NET_TURN_STEPS);
    (void)play(1, DIES, 3000, home, argv[1]);
    assert(last[0].end == PS2_NET_END_LOST && last[0].silence > 40000);
    (void)play(1, SILENT, 3000, home, argv[1]);
    assert(last[0].end == PS2_NET_END_LOST);
    (void)play(1, OTHER_PROGRAM, 1000, home, argv[1]);
    assert(last[0].end == 100 && last[1].end == 100 + PS2_NET_REFUSED_PROGRAM); /* it does not ask */
    fclose(archive);
    puts("ps2_net_test passed");
    return 0;
}
