/* Two consoles go through the screens before a game of two: what one presses,
 * the other sees. Between them only a queue of packets; no network. */
#include "dc_net_menu.h"
#include "ps2_net_wire.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { SIDES = 2, BOX = 64, UP = 0, DOWN = 1, LEFT = 2, RIGHT = 3 };
typedef struct { uint8_t data[BOX][PS2_NET_PACKET_MAX]; size_t size[BOX]; int from, count; } box_t;
static box_t box[SIDES];
static int opened[SIDES], broken[SIDES], times[SIDES], waits[SIDES], away;

static int side_of(void *c) { return (int)((int *)c - opened); }
static int side_open(void *c) { ++*(int *)c; ++times[side_of(c)]; box[side_of(c)].count = 0; return 1; }
static void side_close(void *c) { --*(int *)c; }
static ps2_net_link_state_t side_state(void *c) {
    return broken[side_of(c)] ? PS2_NET_LINK_DOWN : waits[side_of(c)] ? PS2_NET_LINK_WAITING : PS2_NET_LINK_UP;
}
static int side_send(void *c, const uint8_t *data, size_t size) {
    box_t *b = &box[1 - side_of(c)];
    if(b->count == BOX)
        return 0;
    memcpy(b->data[(b->from + b->count) % BOX], data, size);
    b->size[(b->from + b->count++) % BOX] = size;
    return 1;
}
static int side_receive(void *c, uint8_t *data, size_t size) {
    box_t *b = &box[side_of(c)];
    size_t got;
    if(b->count == 0)
        return 0;
    got = b->size[b->from];
    assert(got <= size);
    memcpy(data, b->data[b->from], got);
    b->from = (b->from + 1) % BOX;
    --b->count;
    return (int)got;
}
static char called[PS2_NET_MODEM_NUMBER];
static ps2_net_modem_status_t modem;
static void dial(void *context, const char *number) {
    (void)context;
    assert(strlen(number) < sizeof called);
    strcpy(called, number);
}
static ps2_net_modem_status_t doing(void *context) { (void)context; return modem; }
static unsigned reason(void *context, int way) {
    (void)context;
    if(way == DC_NET_WAY_MODEM)
        return DC_NET_MENU_MODEM + modem;
    return away == 2 ? DC_NET_MENU_NO_MEMORY : away && way == DC_NET_WAY_LAN ? 9618 : 9617;
}

static dc_net_menu_t menu[SIDES];
static ps2_net_game_t game[SIDES];
static uint32_t now = 5000;

static void pass(int frames) {
    while(frames-- > 0) {
        now += 50;
        for(int i = 0; i < SIDES; ++i)
            (void)dc_net_menu_update(&menu[i], now);
    }
}
static void press(int i) { assert(dc_net_menu_input(&menu[i], -1, 1, 0) == 1); }
static void back(int i) { assert(dc_net_menu_input(&menu[i], -1, 0, 1) == 1); }
/* With the pointer, as a person who reads the screen. */
static void click(int i, int x, int y) {
    const int hit = dc_net_menu_hit(&menu[i], x, y);
    assert(hit > 0);
    menu[i].selected = hit;
    press(i);
}

static void start(void) {
    ps2_rms_config_t setup = {.map_index = 14, .map_size = 96, .player_count = 2, .difficulty = 2,
                              .population = 75, .fixed_positions = 1,
                              .player_color = {3, 3, 3, 3}};
    static const char *const names[SIDES] = {"Ana", "Luis"};
    dc_net_menu_fix_setup(&setup);
    assert(ps2_net_setup_offered(&setup) && setup.map_index == 14 && setup.player_civ == 0);
    for(int i = 0; i < 4; ++i)
        for(int k = 0; k < i; ++k)
            assert(setup.player_color[i] != setup.player_color[k]);
    for(int i = 0; i < SIDES; ++i) {
        const ps2_net_link_t link = {&opened[i], side_open, side_send, side_receive, side_state,
                                     side_close, NULL};
        const dc_net_menu_links_t links = {NULL, {link, link, link}, reason, dial, doing, "12",
                                            i == 0 ? "Ana" : NULL};
        const ps2_net_prints_t prints = {1, 2, 3};
        broken[i] = 0;
        dc_net_menu_open(&menu[i], &game[i], &links, &prints, names[i], &setup, 77u + (unsigned)i,
                         now);
        assert(!opened[i]); /* nothing is touched until a way is chosen */
    }
}

/* Ana makes a game and Luis comes in. */
static void meet(void) {
    click(0, 200, 210);
    click(1, 200, 210);
    assert(opened[0] == 1 && opened[1] == 1 && menu[1].step == DC_NET_MENU_GAMES);
    click(0, 210, 390);
    pass(10);
    assert(times[0] == 1 && opened[0] == 1); /* the same link goes on */
    assert(menu[0].step == DC_NET_MENU_SETUP && game[1].found[0].nonce != 0);
    click(1, 80, 100);
    pass(20);
    assert(menu[1].step == DC_NET_MENU_SETUP && strcmp(game[0].guest.name, "Luis") == 0 &&
           strcmp(game[1].guest.name, "Ana") == 0);
}

static void key(int i, char k) {
    const int at = (int)(strchr("123456789*0#,", k) - "123456789*0#,");
    click(i, 230 + 68 * (at % 3), 130 + 40 * (at / 3));
}

/* The modem: a number, a call, and all the ways in which it does not come off. */
static void telephone(void) {
    static const uint8_t bad[] = {PS2_NET_MODEM_NO_MODEM, PS2_NET_MODEM_NO_TONE, PS2_NET_MODEM_BUSY,
        PS2_NET_MODEM_NO_ANSWER, PS2_NET_MODEM_NO_CARRIER, PS2_NET_MODEM_DROPPED,
        PS2_NET_MODEM_NO_MEMORY};
    start();
    assert(dc_net_menu_phone_key(&menu[0], '1') == 0);
    click(0, 200, 250);
    assert(menu[0].step == DC_NET_MENU_PHONE && strcmp(menu[0].number, "12") == 0);
    click(0, 330, 290); /* delete */
    click(0, 330, 290);
    click(0, 330, 290);
    assert(menu[0].number[0] == 0);
    click(0, 450, 390);
    assert(menu[0].message == DC_NET_MENU_MODEM + PS2_NET_MODEM_NO_NUMBER && !opened[0]);
    press(0);
    assert(menu[0].step == DC_NET_MENU_PHONE);
    for(const char *k = "0,91*5#"; *k != 0; ++k)
        key(0, *k);
    assert(strcmp(menu[0].number, "0,91*5#") == 0);
    assert(dc_net_menu_phone_key(&menu[0], 'a') == 0 && dc_net_menu_phone_key(&menu[0], '%') == 0 &&
           dc_net_menu_phone_key(&menu[0], 0) == 0 && dc_net_menu_phone_key(&menu[0], 0x181) == 0);
    for(int i = 0; i < 40; ++i)
        (void)dc_net_menu_phone_key(&menu[0], '7');
    assert(strlen(menu[0].number) == PS2_NET_MODEM_NUMBER - 1);
    while(dc_net_menu_phone_key(&menu[0], 8)) {}
    assert(menu[0].number[0] == 0 && dc_net_menu_phone_key(&menu[0], '5') == 1);
    waits[0] = waits[1] = 1;
    for(size_t i = 0; i < sizeof bad; ++i) {
        modem = PS2_NET_MODEM_TONE;
        broken[0] = 0;
        assert(dc_net_menu_phone_key(&menu[0], 13) == 1);
        assert(menu[0].step == DC_NET_MENU_CALL && opened[0] == 1 && strcmp(called, "5") == 0);
        pass(30);
        assert(menu[0].doing == PS2_NET_MODEM_TONE && now - menu[0].since == 1450);
        modem = PS2_NET_MODEM_CALLING;
        pass(1);
        assert(menu[0].since == now);
        modem = (ps2_net_modem_status_t)bad[i];
        broken[0] = 1;
        pass(1);
        assert(menu[0].step == DC_NET_MENU_MESSAGE && !opened[0] &&
               menu[0].message == DC_NET_MENU_MODEM + bad[i] &&
               dc_net_menu_text(menu[0].message)[0] != 0);
        press(0);
        assert(menu[0].step == DC_NET_MENU_PHONE);
    }
    broken[0] = 0;
    modem = PS2_NET_MODEM_CALLING;
    click(0, 450, 390);
    back(0); /* it hangs up */
    assert(menu[0].step == DC_NET_MENU_PHONE && !opened[0]);
    /* One calls, the other waits, and then all is as over the cable. */
    click(1, 200, 250);
    click(1, 300, 390);
    assert(menu[1].step == DC_NET_MENU_CALL && called[0] == 0);
    click(0, 450, 390);
    pass(100);
    waits[0] = waits[1] = 0;
    modem = PS2_NET_MODEM_OPEN;
    pass(1);
    assert(menu[0].step == DC_NET_MENU_GAMES && menu[1].step == DC_NET_MENU_GAMES);
    click(1, 210, 390);
    pass(20);
    assert(menu[1].step == DC_NET_MENU_SETUP && game[0].found[0].nonce != 0);
    click(0, 80, 100);
    pass(20);
    assert(menu[0].step == DC_NET_MENU_SETUP && strcmp(game[1].guest.name, "Ana") == 0);
    back(0);
    pass(20);
    assert(menu[0].step == DC_NET_MENU_GAMES && opened[0] == 1); /* the call goes on */
    /* It is cut off. */
    modem = PS2_NET_MODEM_DROPPED;
    broken[0] = broken[1] = 1;
    pass(2);
    for(int i = 0; i < SIDES; ++i) {
        assert(menu[i].message == DC_NET_MENU_MODEM + PS2_NET_MODEM_DROPPED && !opened[i]);
        press(i);
        back(i);
        assert(menu[i].step == DC_NET_MENU_WAY);
        back(i);
        assert(menu[i].result == DC_NET_MENU_CLOSED);
        broken[i] = 0;
    }
}

int main(void) {
    telephone();
    for(int i = 0; i < SIDES; ++i)
        times[i] = box[i].count = 0;
    start();
    meet();
    /* Each one changes only its own; the other sees it. */
    {
        int shared = 0;
        const int civ = game[0].setup.ai_civ, first = game[0].setup.player_civ;
        click(1, 200, 105);
        click(1, 350, 105);
        pass(20);
        assert(game[0].setup.ai_civ == (civ + 1) % 14 && game[0].setup.player_team[1] == 1);
        assert(dc_net_menu_hit(&menu[1], 200, 78) < 0 && dc_net_menu_hit(&menu[0], 200, 105) < 0);
        click(0, 200, 78);
        for(int i = 0; i < 9; ++i) {
            click(0, 320, 78);
            if(game[0].setup.player_color[0] == game[0].setup.player_color[1]) {
                /* The two lead one people: with its civilization and team. */
                assert(game[0].setup.player_count == 2 ||
                       (game[0].setup.ai_civ == game[0].setup.player_civ &&
                        game[0].setup.player_team[1] == game[0].setup.player_team[0]));
                pass(20);
                click(1, 30, 410);
                pass(20);
                click(0, 30, 410);
                assert(menu[0].message == 0x25C6 && game[0].count == 0); /* against nobody */
                press(0);
                click(1, 30, 410);
                pass(20);
                ++shared;
            }
        }
        assert(shared > 0);
        if(game[0].setup.player_color[0] == game[0].setup.player_color[1])
            click(0, 320, 78);
        pass(20);
        assert(game[1].setup.player_civ == (first + 1) % 14);
        assert(game[1].setup.player_color[0] == game[0].setup.player_color[0]);
        click(0, 50, 200);
        pass(20);
        assert(game[1].setup.game_mode == PS2_RMS_MODE_REGICIDE);
    }
    /* 377F70: what is said is in both lists. */
    click(0, 60, 365);
    assert(menu[0].result == DC_NET_MENU_WRITE);
    menu[0].result = DC_NET_MENU_STAY;
    assert(dc_net_menu_writes(&menu[0]));
    strcpy(menu[0].text, "hola");
    press(0);
    assert(menu[0].text[0] == 0);
    pass(10);
    assert(menu[0].line_count == 1 && menu[1].line_count == 1 &&
           strcmp(menu[1].line[0], "Ana: hola") == 0 && strcmp(menu[0].line[0], "Ana: hola") == 0);
    click(1, 60, 365);
    menu[1].result = DC_NET_MENU_STAY;
    for(int i = 0; i < 2 * DC_NET_MENU_LINES; ++i) {
        snprintf(menu[1].text, sizeof menu[1].text, "%d", i);
        dc_net_menu_send(&menu[1]);
        pass(4);
    }
    assert(menu[0].line_count == DC_NET_MENU_LINES && menu[0].scroll == 0 &&
           strcmp(menu[0].line[DC_NET_MENU_LINES - 1], "Luis: 95") == 0);
    assert(dc_net_menu_hit(&menu[0], 360, 335) < 0);
    click(0, 360, 285);
    click(0, 360, 285);
    strcpy(menu[1].text, "more");
    dc_net_menu_send(&menu[1]);
    pass(6);
    assert(menu[0].scroll == 3); /* what is being read stays */
    for(int i = 0; i < 200 && dc_net_menu_hit(&menu[0], 360, 285) > 0; ++i)
        click(0, 360, 285);
    assert(menu[0].scroll == DC_NET_MENU_LINES - 5);
    for(int i = 0; i < DC_NET_MENU_LINES - 5; ++i)
        click(0, 360, 335);
    assert(menu[0].scroll == 0);
    dc_net_menu_stop_writing(&menu[1]);
    assert(!dc_net_menu_writes(&menu[1]));
    /* 377F70: only the host saves the settings, and it is asked. */
    assert(menu[0].made && !menu[1].made);
    click(0, 400, 410);
    assert(menu[0].step == DC_NET_MENU_KEEP);
    back(0);
    assert(menu[0].step == DC_NET_MENU_SETUP && menu[0].result == DC_NET_MENU_STAY);
    click(0, 400, 410);
    click(0, 200, 310);
    assert(menu[0].result == DC_NET_MENU_SAVE && game[0].stage == PS2_NET_LOBBY);
    menu[0].result = DC_NET_MENU_STAY;
    dc_net_menu_tell(&menu[0], 50118);
    assert(menu[0].step == DC_NET_MENU_MESSAGE);
    press(0);
    assert(menu[0].step == DC_NET_MENU_SETUP && dc_net_menu_hit(&menu[1], 400, 410) < 0);
    menu[0].links.card = NULL;
    click(0, 400, 410);
    assert(menu[0].message == 50118 && menu[0].result == DC_NET_MENU_STAY);
    press(0);
    /* 37EA10: the same way, only the host. */
    click(0, 330, 205);
    assert(menu[0].step == DC_NET_MENU_ANEW && dc_net_menu_hit(&menu[1], 330, 205) < 0);
    click(0, 370, 310); /* no */
    assert(menu[0].step == DC_NET_MENU_SETUP && menu[0].result == DC_NET_MENU_STAY);
    click(0, 330, 205);
    press(0);
    assert(menu[0].step == DC_NET_MENU_SETUP && menu[0].result == DC_NET_MENU_RESET);
    menu[0].result = DC_NET_MENU_STAY;
    /* Not before the guest is ready; the settings wait too. */
    click(0, 30, 410);
    assert(game[0].count == 0 && menu[0].note == 9665);
    click(0, 210, 410);
    assert(menu[0].result == DC_NET_MENU_SETTINGS);
    menu[0].result = DC_NET_MENU_STAY;
    {
        ps2_rms_config_t s = game[0].setup;
        s.player_count = 4;
        s.player_color[1] = 7; /* not for the host to say */
        s.map_index = 14;
        dc_net_menu_fix_setup(&s);
        dc_net_menu_set_setup(&menu[0], &s);
    }
    pass(20);
    assert(game[1].setup.player_count == 4 && game[1].setup.player_color[1] != 7);
    click(1, 30, 410);
    pass(20);
    assert(ps2_net_game_is_ready(&game[0]));
    click(0, 30, 410);
    pass(40);
    assert(game[0].count > 0 && game[1].count > 0);
    back(0); /* only stops the count */
    pass(20);
    assert(game[1].count == 0 && menu[0].step == DC_NET_MENU_SETUP && menu[1].note == 12109);
    /* Put out, and it knows why. */
    click(0, 40, 110);
    assert(menu[0].step == DC_NET_MENU_EJECT);
    back(0);
    assert(menu[0].step == DC_NET_MENU_SETUP && game[0].stage == PS2_NET_LOBBY);
    click(0, 40, 110);
    click(0, 200, 310);
    pass(20);
    assert(game[0].stage == PS2_NET_MEETING && menu[1].step == DC_NET_MENU_MESSAGE &&
           menu[1].message == 0x25C9);
    press(1);
    pass(20);
    click(1, 80, 100); /* another number: it may ask again */
    pass(20);
    assert(menu[1].step == DC_NET_MENU_SETUP);
    /* The guest leaves, and the host waits for another one. */
    back(1);
    pass(20);
    assert(menu[1].step == DC_NET_MENU_GAMES && game[0].stage == PS2_NET_MEETING);
    /* The host leaves: the guest is told. */
    pass(20);
    click(1, 80, 100);
    pass(20);
    back(0);
    pass(20);
    assert(menu[1].message == 0x25CA && menu[0].step == DC_NET_MENU_GAMES);
    press(1);
    pass(150); /* nobody makes a game */
    assert(game[1].found[0].nonce == 0);
    /* A saved game: nobody changes anything, and without its half no start. */
    click(0, 350, 390);
    assert(menu[0].result == DC_NET_MENU_SAVED);
    menu[0].result = DC_NET_MENU_STAY;
    dc_net_menu_restore(&menu[0], NULL, NULL);
    assert(menu[0].message == 9719);
    press(0);
    {
        const ps2_net_saved_t mark = {9, 8, 7};
        ps2_rms_config_t s = menu[0].setup;
        ps2_net_setup_draw(&s, 5);
        dc_net_menu_restore(&menu[0], &s, &mark);
    }
    pass(20);
    click(1, 80, 100);
    pass(20);
    assert(menu[1].result == DC_NET_MENU_HALF && game[1].saved.id == 9 && game[1].saved.sum == 7);
    menu[1].result = DC_NET_MENU_STAY;
    dc_net_menu_half(&menu[1], 0);
    press(1);
    assert(dc_net_menu_hit(&menu[1], 200, 105) < 0);
    click(1, 30, 410);
    assert(menu[1].message == 9719 && game[1].agreed == 0);
    press(1);
    dc_net_menu_half(&menu[1], 1);
    click(1, 30, 410);
    pass(20);
    click(0, 30, 410);
    pass(260);
    assert(menu[0].result == DC_NET_MENU_PLAY && menu[1].result == DC_NET_MENU_PLAY);
    assert(game[0].stage == PS2_NET_LOADING && game[0].saved.id == 9);
    assert(memcmp(&game[0].setup, &game[1].setup, sizeof game[0].setup) == 0);
    for(int i = 0; i < SIDES; ++i) {
        dc_net_menu_close(&menu[i]);
        assert(opened[i] == 1); /* it is the one to play */
        ps2_net_game_close(&game[i]);
        assert(opened[i] == 0);
    }
    /* No adapter: said, and back to the first screen. */
    start();
    broken[0] = away = 1;
    click(0, 200, 160);
    pass(2);
    assert(menu[0].message == 9618 && opened[0] == 0);
    press(0);
    assert(menu[0].step == DC_NET_MENU_WAY);
    click(0, 200, 210);
    pass(2);
    assert(menu[0].message == 9617);
    press(0);
    away = 2;
    click(0, 200, 210);
    pass(2);
    assert(menu[0].message == DC_NET_MENU_NO_MEMORY);
    press(0);
    /* While there is no address the seconds go by on the screen, and the time to
     * hear of games counts from when there is one. */
    broken[0] = 0;
    waits[0] = 1;
    click(0, 200, 160);
    for(int i = 0; i < 16; ++i) {
        int drawn = 0;
        for(int k = 0; k < 20; ++k)
            drawn += dc_net_menu_update(&menu[0], now += 50);
        assert(drawn >= 1 && !game[0].linked);
    }
    waits[0] = 0;
    assert(dc_net_menu_update(&menu[0], now += 50) == 1 && game[0].linked && menu[0].since == now);
    back(0);
    back(0);
    assert(menu[0].result == DC_NET_MENU_CLOSED);
    /* With the cross every item can be reached. */
    assert(dc_net_menu_input(&menu[1], DOWN, 0, 0) == 1 &&
           menu[1].selected == dc_net_menu_hit(&menu[1], 200, 210));
    assert(dc_net_menu_input(&menu[1], UP, 0, 0) == 1 &&
           menu[1].selected == dc_net_menu_hit(&menu[1], 200, 160));
    (void)LEFT; (void)RIGHT;
    puts("dc_net_menu_test passed");
    return 0;
}
