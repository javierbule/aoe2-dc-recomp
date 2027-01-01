#include "ps2_net_game.h"
#include "ps2_live_world.h"
#include "ps2_random.h"

#include <stdio.h>
#include <string.h>

/* Greeting: check, PS2_NET_HELLO, protocol (these three never move), rules,
 * data, elf, program, own number, the other's, sum of the world; player, what,
 * number of the choices (the host: the last it has seen), countdown or, when it
 * is ready, whether it knows that the other is; settings
 * agreed; name, civilization, colour, team, 0; and the settings and the saved
 * game, which only the host fills. */
enum { SETUP_FIELDS = 31, SETUP_AT = 68, SAVED_AT = SETUP_AT + 4 * SETUP_FIELDS,
       HELLO_SIZE = SAVED_AT + 12, HELLO_MS = 250,
       READS = 32, GOODBYES = 4 };
/* Message: check, PS2_NET_TALK, protocol, own number, the other's, number of
 * the message (0: only the next), the last one heard; length, team, 0, 0; text. */
enum { TALK_SIZE = 32, TALK_MS = 250 };
enum { HELLO_CALLS, HELLO_STARTS, HELLO_IS_READY, HELLO_LEAVES, HELLO_EJECTS };

static int between(int value, int low, int high) { return value >= low && value <= high; }

/* 379440: at least two peoples. */
static int enough(const ps2_rms_config_t *s) {
    return s->player_count > 2 || s->player_color[0] != s->player_color[1];
}

/* 3825F0: the partner has the civilization and the team of the host. */
static void share(ps2_rms_config_t *s) {
    if(!ps2_rms_shared(s))
        return;
    s->ai_civ = s->player_civ;
    s->player_team[1] = s->player_team[0];
}

static int possible(const ps2_rms_config_t *s) {
    int good = s != NULL && between(s->map_index, 0, 13) &&
               (s->map_size == 72 || s->map_size == 96 || s->map_size == 120 ||
                s->map_size == 144 || s->map_size == 168) &&
               between(s->player_count, 2, 4) && between(s->player_civ, 1, GENIE_CIV_COUNT - 1) &&
               between(s->ai_civ, 1, GENIE_CIV_COUNT - 1) &&
               between(s->game_mode, PS2_RMS_MODE_RANDOM_MAP, PS2_RMS_MODE_DEATHMATCH) &&
               between(s->difficulty, 0, 4) && between(s->resources, 0, 3) &&
               between(s->population, 25, 200) && between(s->starting_age, 0, 6) &&
               s->starting_age != 1 && between(s->reveal_map, 0, 2) &&
               (between(s->victory, 0, 1) || between(s->victory, 7, 8)) &&
               between(s->victory_time, 0, 1000000) && between(s->victory_score, 0, 1000000) &&
               between(s->fixed_positions, 0, 1) && between(s->team_together, 0, 1) &&
               between(s->all_techs, 0, 1) && s->lock_teams <= 1 &&
               s->people == (1 << PS2_NET_HOST | 1 << PS2_NET_GUEST) &&
               s->rules == PS2_RULES_CURRENT;
    for(int i = 0; good && i < 2; ++i)
        good = between(s->ai_civ_extra[i], 0, GENIE_CIV_COUNT - 1);
    for(int i = 0; good && i < 4; ++i)
        good = between(s->player_color[i], 0, 7) && between(s->player_team[i], 0, 4);
    return good;
}

int ps2_net_setup_valid(const ps2_rms_config_t *s) { return possible(s) && enough(s); }

/* With anything in the places of what is not known yet. */
static ps2_rms_config_t with_any(const ps2_rms_config_t *setup) {
    ps2_rms_config_t s = *setup;
    if(s.map_index == PS2_NET_MAP_ANY)
        s.map_index = 0;
    if(s.player_civ == PS2_NET_CIV_ANY)
        s.player_civ = 1;
    if(s.ai_civ == PS2_NET_CIV_ANY)
        s.ai_civ = 1;
    return s;
}

int ps2_net_setup_offered(const ps2_rms_config_t *setup) {
    ps2_rms_config_t s;
    if(setup == NULL)
        return 0;
    s = with_any(setup);
    return possible(&s);
}

static int drawn(uint32_t *seed, int count) {
    *seed = *seed * 1664525u + 1013904223u;
    return (int)((*seed >> 12) % (uint32_t)count);
}

void ps2_net_setup_draw(ps2_rms_config_t *s, uint32_t seed) {
    /* Up to which of a hundred, and with the numbers of ps2_rms.c. */
    static const uint8_t with[][2] = {{10, 1}, {20, 2}, {30, 3}, {40, 4}, {50, 8},
                                      {60, 0}, {70, 10}, {80, 12}, {90, 9}, {100, 13}};
    static const uint8_t without[][2] = {{9, 1}, {18, 2}, {28, 3}, {37, 4}, {46, 8}, {55, 0},
                                         {64, 10}, {73, 11}, {82, 12}, {91, 9}, {100, 13}};
    int *const civs[4] = {&s->player_civ, &s->ai_civ, &s->ai_civ_extra[0], &s->ai_civ_extra[1]};
    int any[4];
    if(s->map_index == PS2_NET_MAP_ANY) {
        const uint8_t (*row)[2] = s->player_count > 2 ? with : without;
        const int number = drawn(&seed, 100);
        while(number >= (*row)[0])
            ++row;
        s->map_index = (*row)[1];
    }
    for(int i = 0; i < 4; ++i) /* 377000: no two of them the same */
        for(int same = 1; same;) {
            any[i] = 1 + drawn(&seed, 13);
            same = 0;
            for(int k = 0; k < i; ++k)
                same |= any[k] == any[i];
        }
    for(int i = 0; i < s->player_count && i < 4; ++i)
        if(*civs[i] == PS2_NET_CIV_ANY)
            *civs[i] = any[i];
}

static void setup_write(const ps2_rms_config_t *s, uint8_t *out) {
    const int32_t v[SETUP_FIELDS] = {
        s->map_index, s->map_size, s->player_count, s->player_civ, s->ai_civ, s->ai_civ_extra[0],
        s->ai_civ_extra[1], s->game_mode, s->difficulty, s->resources, s->population,
        s->starting_age, s->reveal_map, s->victory, s->victory_time, s->victory_score,
        s->fixed_positions, s->team_together, s->all_techs, s->lock_teams, s->people, s->rules,
        s->player_color[0], s->player_color[1], s->player_color[2], s->player_color[3],
        s->player_team[0], s->player_team[1], s->player_team[2], s->player_team[3],
        (int32_t)s->seed};
    for(int i = 0; i < SETUP_FIELDS; ++i)
        ps2_net_put32(out + 4 * i, (uint32_t)v[i]);
}

static int setup_read(ps2_rms_config_t *s, const uint8_t *in) {
    int32_t v[SETUP_FIELDS];
    for(int i = 0; i < SETUP_FIELDS; ++i)
        v[i] = (int32_t)ps2_net_get32(in + 4 * i);
    /* The narrow ones, before they are cut. */
    if(!between(v[19], 0, 1) || !between(v[20], 0, 255) || !between(v[21], 0, INT16_MAX))
        return 0;
    *s = (ps2_rms_config_t){
        .map_index = v[0], .map_size = v[1], .player_count = v[2], .player_civ = v[3],
        .ai_civ = v[4], .ai_civ_extra = {v[5], v[6]}, .game_mode = v[7], .difficulty = v[8],
        .resources = v[9], .population = v[10], .starting_age = v[11], .reveal_map = v[12],
        .victory = v[13], .victory_time = v[14], .victory_score = v[15],
        .fixed_positions = v[16], .team_together = v[17], .all_techs = v[18],
        .lock_teams = (uint8_t)v[19], .people = (uint8_t)v[20], .rules = (int16_t)v[21],
        .player_color = {v[22], v[23], v[24], v[25]}, .player_team = {v[26], v[27], v[28], v[29]},
        .seed = (uint32_t)v[30]};
    return ps2_net_setup_offered(s);
}

static void finish(ps2_net_game_t *g, ps2_net_end_t why) {
    if(g->stage == PS2_NET_ENDED)
        return;
    g->stage = PS2_NET_ENDED;
    g->end = why;
}

/* 0 when the line has too much to say already: what matters is tried again. */
static int send(ps2_net_game_t *g, const uint8_t *data, size_t size) {
    const int sent = g->link->send(g->link->context, data, size);
    if(sent < 0)
        finish(g, PS2_NET_END_LINK);
    return sent != 0;
}

/* Nothing that a screen could not show. */
static void read_text(char *text, const uint8_t *in, int length, int size) {
    int n = 0;
    for(; n < length && n < size - 1 && in[n] != 0; ++n)
        text[n] = (char)(in[n] < 0x20 || (in[n] >= 0x7F && in[n] <= 0xA0) ? '?' : in[n]);
    memset(text + n, 0, (size_t)(size - n));
}

static void read_name(char *name, const uint8_t *in) {
    read_text(name, in, PS2_NET_NAME, PS2_NET_NAME);
}

static void saved_write(const ps2_net_saved_t *s, uint8_t *out) {
    ps2_net_put32(out, s->id);
    ps2_net_put32(out + 4, s->turn);
    ps2_net_put32(out + 8, s->sum);
}

static ps2_net_saved_t saved_read(const uint8_t *in) {
    return (ps2_net_saved_t){ps2_net_get32(in), ps2_net_get32(in + 4), ps2_net_get32(in + 8)};
}

static uint32_t setup_sum(const ps2_rms_config_t *s, const ps2_net_saved_t *saved) {
    uint8_t data[4 * SETUP_FIELDS + 12];
    uint32_t sum;
    setup_write(s, data);
    saved_write(saved, data + 4 * SETUP_FIELDS);
    sum = ps2_net_crc(0, data, sizeof data);
    return sum != 0 ? sum : 1;
}

static int send_to(ps2_net_game_t *g, int what, uint32_t to) {
    uint8_t data[HELLO_SIZE] = {0};
    ps2_net_put32(data + 4, PS2_NET_HELLO);
    ps2_net_put32(data + 8, PS2_NET_PROTOCOL);
    ps2_net_put32(data + 12, PS2_RULES_CURRENT);
    ps2_net_put32(data + 16, g->prints.data);
    ps2_net_put32(data + 20, g->prints.elf);
    ps2_net_put32(data + 24, g->prints.program);
    ps2_net_put32(data + 28, g->nonce);
    ps2_net_put32(data + 32, to);
    ps2_net_put32(data + 36, g->sum);
    data[40] = g->self;
    data[41] = (uint8_t)what;
    data[42] = g->self == PS2_NET_HOST ? g->wish_seen : g->wish;
    data[43] = what == HELLO_IS_READY ? g->other_ready : g->count;
    ps2_net_put32(data + 44, g->agreed);
    memcpy(data + 48, g->person.name, PS2_NET_NAME);
    data[64] = g->person.civ;
    data[65] = g->person.color;
    data[66] = g->person.team;
    if(g->self == PS2_NET_HOST) {
        setup_write(&g->setup, data + SETUP_AT);
        saved_write(&g->saved, data + SAVED_AT);
    }
    ps2_net_put32(data, ps2_net_crc(0, data + 4, sizeof data - 4));
    return send(g, data, sizeof data);
}

static int send_hello(ps2_net_game_t *g, int what) {
    g->last_hello = g->now;
    return send_to(g, what, g->other_nonce);
}

static void hello_soon(ps2_net_game_t *g) { g->last_hello = g->now - HELLO_MS; }

static void say_goodbye(ps2_net_game_t *g);

static void keep(ps2_net_game_t *g, int with) {
    if(g->link->keep != NULL)
        g->link->keep(g->link->context, with);
}

static int start(ps2_net_game_t *g, const ps2_net_link_t *link, const ps2_rms_config_t *setup,
                 const ps2_net_person_t *person, const ps2_net_prints_t *prints, uint32_t nonce,
                 uint32_t now_ms, int is_open) {
    ps2_rms_config_t wanted = {0};
    ps2_net_person_t me;
    ps2_net_prints_t same;
    if(g == NULL || link == NULL || person == NULL || prints == NULL || nonce == 0)
        return -1;
    if(setup != NULL) /* these may be those of the game before */
        wanted = *setup;
    me = *person;
    same = *prints;
    memset(g, 0, sizeof *g);
    g->link = link;
    g->prints = same;
    g->person = me;
    read_name(g->person.name, (const uint8_t *)me.name);
    g->nonce = nonce;
    g->wish = 1;
    g->self = setup != NULL ? PS2_NET_HOST : PS2_NET_GUEST;
    g->other = setup != NULL ? PS2_NET_GUEST : PS2_NET_HOST;
    g->now = g->last_heard = now_ms;
    hello_soon(g);
    if(setup != NULL) {
        g->setup = wanted;
        g->setup.people = 1 << PS2_NET_HOST | 1 << PS2_NET_GUEST;
        if(!ps2_net_setup_offered(&g->setup)) {
            fprintf(stderr, "ps2 net game: these settings cannot be played\n");
            finish(g, PS2_NET_END_FAILED);
            return -1;
        }
    }
    if(!is_open && link->open(link->context) < 0) {
        finish(g, PS2_NET_END_LINK);
        return -1;
    }
    g->open = 1;
    if(is_open)
        keep(g, 0);
    return 1;
}

int ps2_net_game_open(ps2_net_game_t *g, const ps2_net_link_t *link, const ps2_rms_config_t *setup,
                      const ps2_net_person_t *person, const ps2_net_prints_t *prints,
                      uint32_t nonce, uint32_t now_ms) {
    return start(g, link, setup, person, prints, nonce, now_ms, 0);
}

int ps2_net_game_again(ps2_net_game_t *g, const ps2_net_link_t *link,
                       const ps2_rms_config_t *setup, const ps2_net_person_t *person,
                       const ps2_net_prints_t *prints, uint32_t nonce, uint32_t now_ms) {
    int stays, linked;
    if(g == NULL || link == NULL)
        return -1;
    stays = g->open && g->link == link && g->end != PS2_NET_END_LINK &&
            link->state(link->context) != PS2_NET_LINK_DOWN;
    linked = stays && g->linked;
    if(stays)
        say_goodbye(g);
    else
        ps2_net_game_close(g);
    /* The packets of before that still come are for another number. */
    if(start(g, link, setup, person, prints, nonce, now_ms, stays) == 1) {
        g->linked = (uint8_t)linked;
        return 1;
    }
    if(stays && !g->open)
        link->close(link->context);
    return -1;
}

int ps2_net_game_restore(ps2_net_game_t *g, const ps2_net_saved_t *saved) {
    if(g->self != PS2_NET_HOST || g->stage != PS2_NET_MEETING || saved->id == 0)
        return 0;
    g->saved = *saved;
    return 1;
}

/* The choices of the guest are those of player 2 of the settings (380280).
 * One that is not possible, or a colour of somebody else, stays as it was. */
static void put_choices(ps2_rms_config_t *setup, const ps2_net_person_t *p, int first) {
    ps2_rms_config_t s = *setup;
    const int slot = PS2_NET_GUEST - 1;
    s.ai_civ = p->civ;
    if(ps2_net_setup_offered(&s))
        *setup = s;
    s = *setup;
    s.player_team[slot] = p->team;
    if(ps2_net_setup_offered(&s))
        *setup = s;
    s = *setup;
    /* That of the host only when it is chosen, not because both came with it. */
    s.player_color[slot] = p->color;
    for(int i = 0; i < s.player_count; ++i)
        if(i != slot && (i != 0 || first) && s.player_color[i] == p->color)
            s.player_color[slot] = setup->player_color[slot];
    if(ps2_net_setup_offered(&s))
        *setup = s;
    share(setup);
}

int ps2_net_game_join(ps2_net_game_t *g, int which) {
    if(g->self != PS2_NET_GUEST || g->stage != PS2_NET_MEETING)
        return 0;
    g->other_nonce = 0;
    if(which < 0)
        return 1;
    if(which >= PS2_NET_FOUND || g->found[which].nonce == 0 || g->found[which].full ||
       g->found[which].refused != PS2_NET_REFUSED_NONE)
        return 0;
    g->other_nonce = g->found[which].nonce;
    g->last_heard = g->now;
    hello_soon(g);
    return 1;
}

int ps2_net_game_choose(ps2_net_game_t *g, const ps2_net_person_t *person) {
    if(g->self != PS2_NET_GUEST || g->stage > PS2_NET_LOBBY || g->count != 0)
        return 0;
    g->person = *person;
    read_name(g->person.name, (const uint8_t *)person->name);
    if(++g->wish == 0)
        g->wish = 1;
    g->agreed = 0;
    hello_soon(g);
    return 1;
}

int ps2_net_game_set_ready(ps2_net_game_t *g, int ready) {
    if(g->self != PS2_NET_GUEST || g->stage != PS2_NET_LOBBY ||
       (ready && g->wish_seen != g->wish)) /* the settings do not have them yet */
        return 0;
    g->agreed = ready ? setup_sum(&g->setup, &g->saved) : 0;
    hello_soon(g);
    return 1;
}

int ps2_net_game_is_ready(const ps2_net_game_t *g) {
    return g->stage == PS2_NET_LOBBY && g->agreed != 0 &&
           g->agreed == setup_sum(&g->setup, &g->saved);
}

int ps2_net_game_change(ps2_net_game_t *g, const ps2_rms_config_t *setup) {
    ps2_rms_config_t s = *setup;
    const int slot = PS2_NET_GUEST - 1;
    if(g->self != PS2_NET_HOST || g->stage > PS2_NET_LOBBY || g->count != 0 || g->saved.id != 0)
        return 0;
    s.people = g->setup.people;
    if(g->stage == PS2_NET_LOBBY) {
        s.ai_civ = g->setup.ai_civ;
        s.player_color[slot] = g->setup.player_color[slot];
        s.player_team[slot] = g->setup.player_team[slot];
    }
    share(&s);
    if(!ps2_net_setup_offered(&s))
        return 0;
    g->setup = s;
    hello_soon(g);
    return 1;
}

/* The place of the guest is free again. */
static void vacate(ps2_net_game_t *g) {
    g->stage = PS2_NET_MEETING;
    g->other_nonce = g->agreed = 0;
    g->count = g->wish_seen = 0;
    g->heard_number = 0;
    g->said_waiting = g->said_answer = 0;
    memset(&g->guest, 0, sizeof g->guest);
    keep(g, 0);
    hello_soon(g);
}

int ps2_net_game_eject(ps2_net_game_t *g) {
    if(g->self != PS2_NET_HOST || g->stage != PS2_NET_LOBBY)
        return 0;
    g->ejected[g->next_ejected++ % PS2_NET_EJECTED] = g->other_nonce;
    for(int i = 0; i < GOODBYES; ++i)
        send_hello(g, HELLO_EJECTS);
    if(g->stage == PS2_NET_LOBBY)
        vacate(g);
    return 1;
}

int ps2_net_game_start(ps2_net_game_t *g, int start) {
    if(g->self != PS2_NET_HOST || (start && (!ps2_net_game_is_ready(g) || !enough(&g->setup))))
        return 0;
    if(g->stage != PS2_NET_LOBBY)
        return 0;
    if(!start || g->count == 0)
        g->count_from = g->now;
    g->count = start ? PS2_NET_COUNTDOWN : 0;
    hello_soon(g);
    return 1;
}

static void count_down(ps2_net_game_t *g) {
    const uint32_t gone = (g->now - g->count_from) / 1000;
    if(g->self != PS2_NET_HOST || g->count == 0)
        return;
    if(!ps2_net_game_is_ready(g) || !enough(&g->setup)) /* 377E10 */
        g->count = 0;
    else if(gone >= PS2_NET_COUNTDOWN) {
        const ps2_rms_config_t agreed = g->setup;
        const uint8_t count = g->count;
        g->count = 0;
        if(g->saved.id == 0)
            ps2_net_setup_draw(&g->setup, g->nonce * 31u ^ g->other_nonce ^ g->now);
        if(!send_hello(g, HELLO_STARTS)) { /* a slow line is full: not without the other */
            g->setup = agreed;
            g->count = count;
            return;
        }
        if(g->stage == PS2_NET_ENDED)
            return;
        g->last_heard = g->now;
        g->stage = PS2_NET_LOADING;
        for(int i = 1; i < GOODBYES; ++i) /* the map leaves no time to repeat it */
            (void)send_hello(g, HELLO_STARTS);
        return;
    } else if(g->count == PS2_NET_COUNTDOWN - gone)
        return;
    else
        g->count = (uint8_t)(PS2_NET_COUNTDOWN - gone);
    hello_soon(g);
}

static ps2_net_refused_t compare(const ps2_net_game_t *g, const uint8_t *data) {
    return ps2_net_get32(data + 12) != PS2_RULES_CURRENT ? PS2_NET_REFUSED_RULES :
           ps2_net_get32(data + 16) != g->prints.data ||
           ps2_net_get32(data + 20) != g->prints.elf ? PS2_NET_REFUSED_DATA :
           ps2_net_get32(data + 24) != g->prints.program ? PS2_NET_REFUSED_PROGRAM :
           PS2_NET_REFUSED_NONE;
}

static void begin(ps2_net_game_t *g) {
    const uint32_t a = g->self == PS2_NET_HOST ? g->nonce : g->other_nonce;
    const uint32_t b = g->self == PS2_NET_HOST ? g->other_nonce : g->nonce;
    if(g->sum != g->other_sum) {
        if(send_hello(g, HELLO_IS_READY)) /* it finds out the same */
            finish(g, PS2_NET_END_WORLDS);
    } else if(ps2_net_match_init(&g->match, a * 31u ^ b, g->self, g->other, g->now) < 0)
        finish(g, PS2_NET_END_FAILED);
    else {
        g->match.told = g->told;
        g->match.shared = ps2_rms_shared(&g->setup) != 0;
        g->stage = PS2_NET_PLAYING;
        g->owes_answer = !g->other_knows;
    }
}

/* A game that somebody makes: into the list, over itself, a free place or the
 * oldest one that is not wanted. */
static void add_found(ps2_net_game_t *g, uint32_t from, uint32_t to, const uint8_t *data) {
    ps2_net_found_t *f = NULL;
    for(int i = 0; i < PS2_NET_FOUND; ++i)
        if(g->found[i].nonce == from)
            f = &g->found[i];
    for(int i = 0; f == NULL && i < PS2_NET_FOUND; ++i)
        if(g->found[i].nonce == 0)
            f = &g->found[i];
    if(f == NULL)
        return; /* they go by themselves when they are no longer heard */
    f->nonce = from;
    f->heard = g->now;
    f->full = to != 0 && to != g->nonce;
    f->refused = compare(g, data);
    f->saved = saved_read(data + SAVED_AT);
    read_name(f->name, data + 48);
    if(f->refused == PS2_NET_REFUSED_NONE && !setup_read(&f->setup, data + SETUP_AT))
        f->refused = PS2_NET_REFUSED_SETUP;
}

static void read_person(ps2_net_person_t *p, const uint8_t *data) {
    read_name(p->name, data + 48);
    p->civ = data[64];
    p->color = data[65];
    p->team = data[66];
}

/* The host in MEETING: somebody asks to come in. */
static void somebody(ps2_net_game_t *g, uint32_t from, const uint8_t *data) {
    const ps2_net_refused_t why = compare(g, data);
    for(int i = 0; i < PS2_NET_EJECTED; ++i)
        if(g->ejected[i] == from) {
            if(g->now - g->last_answer >= HELLO_MS) {
                g->last_answer = g->now;
                send_to(g, HELLO_EJECTS, from);
            }
            return;
        }
    if(why != PS2_NET_REFUSED_NONE) {
        g->refused = why;
        read_name(g->refused_name, data + 48);
        return;
    }
    g->refused = PS2_NET_REFUSED_NONE;
    g->other_nonce = from;
    g->stage = PS2_NET_LOBBY;
    keep(g, 1);
}

static void hello(ps2_net_game_t *g, const uint8_t *data, size_t size) {
    ps2_rms_config_t setup;
    uint32_t from, to;
    int what;
    if(size < 12 || ps2_net_get32(data) != ps2_net_crc(0, data + 4, size - 4))
        return;
    if(ps2_net_get32(data + 8) != PS2_NET_PROTOCOL) {
        if(g->stage == PS2_NET_MEETING) {
            g->refused = PS2_NET_REFUSED_PROTOCOL;
            g->refused_name[0] = '\0';
        }
        return;
    }
    if(size != HELLO_SIZE || data[40] != g->other || data[41] > HELLO_EJECTS ||
       data[43] > PS2_NET_COUNTDOWN)
        return;
    what = data[41];
    from = ps2_net_get32(data + 28);
    to = ps2_net_get32(data + 32);
    if(from == 0 || from == g->nonce)
        return;
    if(g->stage == PS2_NET_MEETING) {
        if(g->self == PS2_NET_GUEST) {
            if(what == HELLO_CALLS)
                add_found(g, from, to, data);
            if(from != g->other_nonce || to != g->nonce)
                return; /* not asked, or not answered yet */
            if(what == HELLO_CALLS && compare(g, data) == PS2_NET_REFUSED_NONE &&
               setup_read(&setup, data + SETUP_AT)) {
                g->stage = PS2_NET_LOBBY;
                keep(g, 1);
            }
        } else if(to == g->nonce && what == HELLO_CALLS)
            somebody(g, from, data);
        if(g->stage == PS2_NET_MEETING && what != HELLO_EJECTS)
            return;
        hello_soon(g);
    }
    if(from != g->other_nonce || to != g->nonce)
        return;
    g->last_heard = g->now;
    if(what == HELLO_LEAVES) {
        if(g->stage == PS2_NET_LOBBY && g->self == PS2_NET_HOST)
            vacate(g);
        else if(g->stage == PS2_NET_PLAYING) { /* it left before its first turn */
            g->match.alone = 1;
            g->match.steps = PS2_NET_TURN_STEPS;
        } else
            finish(g, PS2_NET_END_LEFT);
        return;
    }
    if(what == HELLO_EJECTS) {
        if(g->self == PS2_NET_GUEST && g->stage <= PS2_NET_LOBBY)
            finish(g, PS2_NET_END_EJECTED);
        return;
    }
    if(g->stage == PS2_NET_LOBBY && g->self == PS2_NET_HOST) {
        read_person(&g->guest, data);
        /* Not after the count is over: then the settings are those sent. */
        if(data[42] != g->wish_seen) {
            if(g->saved.id == 0)
                put_choices(&g->setup, &g->guest, g->wish_seen == 0);
            g->wish_seen = data[42];
            hello_soon(g);
        }
        g->agreed = ps2_net_get32(data + 44);
    } else if(g->stage == PS2_NET_LOBBY) {
        if(!setup_read(&setup, data + SETUP_AT) ||
           (what != HELLO_CALLS && !ps2_net_setup_valid(&setup)))
            return;
        g->setup = setup;
        g->saved = saved_read(data + SAVED_AT);
        read_person(&g->guest, data);
        g->wish_seen = data[42];
        g->count = data[43];
        if(g->agreed != 0 && g->agreed != setup_sum(&setup, &g->saved)) {
            g->agreed = 0;
            hello_soon(g);
        }
        if(what == HELLO_STARTS || what == HELLO_IS_READY) {
            g->count = 0;
            g->stage = PS2_NET_LOADING;
        }
    }
    if(what == HELLO_IS_READY && data[43] != 0)
        g->other_knows = 1;
    if(what == HELLO_IS_READY && g->stage >= PS2_NET_LOADING && !g->other_ready) {
        g->other_ready = 1;
        g->other_sum = ps2_net_get32(data + 36);
    }
    /* It has not heard that this one is ready. When it has, no answer: the two
     * would go on for ever, and in a slow line no turn would pass. */
    if(g->stage == PS2_NET_PLAYING && !g->other_knows && g->now - g->last_answer >= HELLO_MS) {
        g->last_answer = g->now;
        g->owes_answer = 1;
    }
}

static int same_team(const ps2_net_game_t *g) {
    return g->setup.player_team[0] == g->setup.player_team[1];
}

static void add_line(ps2_net_game_t *g, int player, int team, const uint8_t *text, int length) {
    ps2_net_line_t *l = &g->line[g->line_count++ % PS2_NET_LINES];
    l->player = (uint8_t)player;
    l->team = (uint8_t)team;
    read_text(l->text, text, length, sizeof l->text);
}

/* The oldest message that has not been answered; none when it is only to say
 * what was heard. */
static void send_talk(ps2_net_game_t *g) {
    uint8_t data[TALK_SIZE + PS2_NET_ORDER_TEXT] = {0};
    size_t length = 0;
    ps2_net_put32(data + 4, PS2_NET_TALK);
    ps2_net_put32(data + 8, PS2_NET_PROTOCOL);
    ps2_net_put32(data + 12, g->nonce);
    ps2_net_put32(data + 16, g->other_nonce);
    if(g->said_waiting > 0) {
        const ps2_net_line_t *l = &g->said[(g->said_count - g->said_waiting) % PS2_NET_SAID];
        length = strlen(l->text);
        ps2_net_put32(data + 20, l->number);
        data[29] = l->team;
        memcpy(data + TALK_SIZE, l->text, length);
    }
    ps2_net_put32(data + 24, g->heard_number);
    data[28] = (uint8_t)length;
    ps2_net_put32(data, ps2_net_crc(0, data + 4, TALK_SIZE + length - 4));
    g->said_answer = 0;
    g->last_said = g->now;
    send(g, data, TALK_SIZE + length);
}

static void talk(ps2_net_game_t *g, const uint8_t *data, size_t size) {
    uint32_t number;
    if(g->stage != PS2_NET_LOBBY || size < TALK_SIZE || size != (size_t)TALK_SIZE + data[28] ||
       data[28] > PS2_NET_ORDER_TEXT || data[29] > 1 ||
       ps2_net_get32(data) != ps2_net_crc(0, data + 4, size - 4) ||
       ps2_net_get32(data + 8) != PS2_NET_PROTOCOL || ps2_net_get32(data + 12) != g->other_nonce ||
       ps2_net_get32(data + 16) != g->nonce)
        return;
    g->last_heard = g->now;
    if(g->said_waiting > 0 && ps2_net_get32(data + 24) ==
                                  g->said[(g->said_count - g->said_waiting) % PS2_NET_SAID].number) {
        --g->said_waiting;
        g->last_said = g->now - TALK_MS; /* the next one now */
    }
    number = ps2_net_get32(data + 20);
    if(number == 0 || data[28] == 0)
        return;
    g->said_answer = 1;
    /* The first one of somebody new may have any number. */
    if(g->heard_number != 0 && number != g->heard_number + 1)
        return;
    g->heard_number = number;
    add_line(g, g->other, data[29], data + TALK_SIZE, data[28]);
}

int ps2_net_game_say(ps2_net_game_t *g, const char *text) {
    const int team = text[0] == ';';
    size_t length;
    text += team;
    length = strlen(text);
    if(length > PS2_NET_ORDER_TEXT)
        length = PS2_NET_ORDER_TEXT;
    if(length == 0 || g->stage > PS2_NET_LOBBY)
        return 0;
    if(g->stage == PS2_NET_LOBBY && (!team || same_team(g))) {
        ps2_net_line_t *l = &g->said[g->said_count % PS2_NET_SAID];
        if(g->said_waiting >= PS2_NET_SAID)
            return 0;
        if(++g->said_number == 0)
            g->said_number = 1;
        l->number = g->said_number;
        l->team = (uint8_t)team;
        read_text(l->text, (const uint8_t *)text, (int)length, sizeof l->text);
        ++g->said_count;
        if(g->said_waiting++ == 0)
            g->last_said = g->now - TALK_MS;
    }
    add_line(g, g->self, team, (const uint8_t *)text, (int)length);
    return 1;
}

static void playing(ps2_net_game_t *g) {
    static const ps2_net_end_t ends[] = {
        [PS2_NET_OUT_OF_SYNC] = PS2_NET_END_SYNC, [PS2_NET_LEFT] = PS2_NET_END_FAILED,
        [PS2_NET_LOST] = PS2_NET_END_LOST, [PS2_NET_FAILED] = PS2_NET_END_FAILED};
    uint8_t data[PS2_NET_PACKET_MAX];
    size_t size;
    /* The other cannot play before it has this one, so it goes first: in a slow
     * line the turns, sent again and again, would never leave room for it. */
    if(g->owes_answer && (g->other_knows || g->match.packets_in > 0 || send_hello(g, HELLO_IS_READY)))
        g->owes_answer = 0;
    if(g->stage == PS2_NET_ENDED)
        return;
    size = ps2_net_match_poll(&g->match, g->now, data);
    if(size > 0 && !g->owes_answer)
        send(g, data, size);
    if(g->match.state != PS2_NET_RUNNING)
        finish(g, ends[g->match.state]);
    g->gone = g->match.alone;
}

static void forget_found(ps2_net_game_t *g) {
    for(int i = 0; i < PS2_NET_FOUND; ++i)
        if(g->found[i].nonce != 0 && g->now - g->found[i].heard >= PS2_NET_FOUND_MS) {
            if(g->stage == PS2_NET_MEETING && g->other_nonce == g->found[i].nonce)
                g->other_nonce = 0;
            memset(&g->found[i], 0, sizeof g->found[i]);
        }
}

/* What is due before the game: who is silent for too long, and the greetings. */
static void before_play(ps2_net_game_t *g) {
    const uint32_t silence = g->now - g->last_heard;
    if(g->stage == PS2_NET_LOBBY) {
        count_down(g);
        if(g->stage == PS2_NET_LOBBY &&
           (g->said_answer || (g->said_waiting > 0 && g->now - g->last_said >= TALK_MS)))
            send_talk(g);
        if(g->stage == PS2_NET_LOBBY && silence >= PS2_NET_LOBBY_MS) {
            if(g->self == PS2_NET_HOST)
                vacate(g);
            else
                finish(g, PS2_NET_END_LOST);
        }
    } else if(g->stage != PS2_NET_MEETING && silence >= PS2_NET_LOAD_MS)
        finish(g, PS2_NET_END_LOST);
    if(g->stage == PS2_NET_ENDED || g->now - g->last_hello < HELLO_MS)
        return;
    /* A guest that only looks says nothing. */
    if(g->self == PS2_NET_HOST || g->other_nonce != 0)
        send_hello(g, g->stage == PS2_NET_READY ? HELLO_IS_READY :
                      g->stage == PS2_NET_LOADING ? HELLO_STARTS : HELLO_CALLS);
}

ps2_net_stage_t ps2_net_game_poll(ps2_net_game_t *g, uint32_t now_ms) {
    uint8_t data[PS2_NET_PACKET_MAX];
    ps2_net_link_state_t state;
    int size;
    g->now = now_ms;
    g->match.now = now_ms;
    if(g->stage == PS2_NET_ENDED || (g->stage == PS2_NET_PLAYING && g->match.alone))
        return g->stage; /* the link is no longer needed */
    state = g->link->state(g->link->context);
    if(state == PS2_NET_LINK_DOWN) {
        finish(g, PS2_NET_END_LINK);
        return g->stage;
    }
    g->linked = state == PS2_NET_LINK_UP;
    if(state != PS2_NET_LINK_UP && g->stage == PS2_NET_MEETING) {
        g->last_heard = now_ms;
        return g->stage;
    }
    /* Not for ever, however much comes. */
    for(int i = 0; i < READS && g->stage != PS2_NET_ENDED; ++i) {
        size = g->link->receive(g->link->context, data, sizeof data);
        if(size < 0 || size > (int)sizeof data)
            finish(g, PS2_NET_END_LINK);
        if(size <= 0)
            break;
        if(size < 12)
            continue;
        if(ps2_net_get32(data + 4) == PS2_NET_HELLO)
            hello(g, data, (size_t)size);
        else if(ps2_net_get32(data + 4) == PS2_NET_TALK)
            talk(g, data, (size_t)size);
        else if(g->stage == PS2_NET_PLAYING)
            (void)ps2_net_match_receive(&g->match, data, (size_t)size);
    }
    forget_found(g);
    if(g->stage == PS2_NET_READY && g->other_ready)
        begin(g);
    if(g->stage == PS2_NET_PLAYING)
        playing(g);
    else if(g->stage != PS2_NET_ENDED)
        before_play(g);
    return g->stage;
}

unsigned ps2_net_game_end_string(const ps2_net_game_t *g) {
    switch(g->end) {
    case PS2_NET_END_LOST: return 0xDF0C;    /* 1A8F50, after a minute of silence */
    case PS2_NET_END_LEFT: return 0x25CA;    /* before the game */
    case PS2_NET_END_EJECTED: return 0x25C9; /* 2FF430 */
    case PS2_NET_END_WORLDS:
    case PS2_NET_END_SYNC: return 0x2649;    /* 0x2648 promises a saved game */
    case PS2_NET_END_LINK: return 0x2592;    /* 9618 */
    default: return 0;
    }
}

ps2_campaign_session_t *ps2_net_game_session(const ps2_net_game_t *g,
                                             const ps2_los_tables_t *los_tables, char *message,
                                             size_t message_size) {
    ps2_campaign_session_t *session;
    int shared;
    if(g == NULL || g->stage != PS2_NET_LOADING)
        return NULL;
    ps2_func_119858(g->setup.seed);
    session = ps2_rms_generate_session(&g->setup, los_tables, message, message_size);
    if(session == NULL || session->world == NULL)
        return session;
    shared = ps2_rms_shared(&g->setup);
    session->local_player = shared ? PS2_NET_HOST : g->self;
    for(int i = 0; i < 2; ++i) { /* 1A82F0 */
        const int slot = (i == 0 ? g->self : g->other) - 1;
        const ps2_net_person_t *p = i == 0 ? &g->person : &g->guest;
        if(p->name[0] == '\0' || (shared && slot != 0)) /* it goes with the name of the host */
            continue;
        snprintf(session->world->scenario.player_name[slot],
                 sizeof session->world->scenario.player_name[slot], "%s", p->name);
        session->world->scenario.player_name_id[slot] = -1;
    }
    return session;
}

int ps2_net_game_ready(ps2_net_game_t *g, const ps2_live_world_t *w) {
    if(g == NULL || w == NULL || g->stage != PS2_NET_LOADING)
        return -1;
    g->sum = ps2_net_world_sum(w);
    g->stage = PS2_NET_READY;
    hello_soon(g);
    return 1;
}

int ps2_net_game_order(ps2_net_game_t *g, const ps2_net_order_t *order) {
    return g->stage == PS2_NET_PLAYING ? ps2_net_match_order(&g->match, order) :
           g->stage == PS2_NET_ENDED ? -1 : 0;
}

int ps2_net_game_step(ps2_net_game_t *g, ps2_live_world_t *w) {
    int done;
    if(g->stage != PS2_NET_PLAYING)
        return g->stage == PS2_NET_ENDED ? -1 : 0;
    done = ps2_net_match_step(&g->match, w);
    if(g->match.state != PS2_NET_RUNNING)
        playing(g);
    return done;
}

static void say_goodbye(ps2_net_game_t *g) {
    uint8_t data[PS2_NET_PACKET_MAX];
    /* Some more, since any may be lost; if all are, the other stops waiting. */
    if((g->end == PS2_NET_END_NONE && !g->match.alone) || g->end == PS2_NET_END_SYNC)
        for(int i = 0; i < GOODBYES; ++i) {
            if(g->stage == PS2_NET_PLAYING || g->end == PS2_NET_END_SYNC) {
                size_t size;
                g->match.dirty = 1;
                if(g->end == PS2_NET_END_NONE)
                    ps2_net_match_leave(&g->match);
                if((size = ps2_net_match_poll(&g->match, g->now, data)) > 0)
                    send(g, data, size);
            } else if(g->other_nonce != 0 && g->stage != PS2_NET_ENDED)
                send_hello(g, HELLO_LEAVES);
        }
}

void ps2_net_game_close(ps2_net_game_t *g) {
    if(g == NULL || !g->open)
        return;
    say_goodbye(g);
    finish(g, PS2_NET_END_NONE);
    g->link->close(g->link->context);
    g->open = 0;
}
