/* What the other console could send and no person at it could: orders and
 * greetings that are well made and against the rules. Every one that gets
 * through is said; no network is used. */
#include "ps2_live_test_game.h"
#include "ps2_net_game.h"
#include "ps2_net_test_world.h"

static int faults;
static void must(int good, const char *what) {
    printf("%s: %s\n", good ? "refused" : "FAULT", what);
    faults += !good;
}

static const ps2_net_person_t persons[2] = {{"Host", 1, 0, 0}, {"Guest", 9, 5, 3}};
static const ps2_net_prints_t prints = {11, 22, 33};

/* Two ends with a queue in between that takes its time. */
enum { QUEUE = 512 };
typedef struct { uint32_t due; size_t size; uint8_t data[PS2_NET_PACKET_MAX]; } mail_t;
static struct { mail_t mail[QUEUE]; int from, count, sent; } ends[2];
static uint32_t now_ms = 1000, way_ms;
static int side(void *c) { return (int)((char *)c - (char *)ends); }
static int end_open(void *c) { (void)c; return 1; }
static void end_close(void *c) { (void)c; }
static ps2_net_link_state_t end_state(void *c) { (void)c; return PS2_NET_LINK_UP; }
static int end_send(void *c, const uint8_t *data, size_t size) {
    const int to = 1 - side(c);
    mail_t *m = &ends[to].mail[(ends[to].from + ends[to].count) % QUEUE];
    assert(ends[to].count < QUEUE && size <= sizeof m->data);
    ++ends[to].count;
    ++ends[side(c)].sent;
    m->due = now_ms + way_ms;
    memcpy(m->data, data, m->size = size);
    return 1;
}
static int end_receive(void *c, uint8_t *data, size_t size) {
    const int i = side(c);
    const mail_t *m = &ends[i].mail[ends[i].from];
    if(ends[i].count == 0 || (int32_t)(now_ms - m->due) < 0)
        return 0;
    assert(m->size <= size);
    memcpy(data, m->data, m->size);
    ends[i].from = (ends[i].from + 1) % QUEUE;
    --ends[i].count;
    return (int)m->size;
}
static const ps2_net_link_t links[2] = {
    {(char *)ends, end_open, end_send, end_receive, end_state, end_close, NULL},
    {(char *)ends + 1, end_open, end_send, end_receive, end_state, end_close, NULL}};

static ps2_net_game_t game[2];
static void pass(int ms) {
    for(; ms > 0; ms -= 20) {
        now_ms += 20;
        for(int i = 0; i < 2; ++i)
            (void)ps2_net_game_poll(&game[i], now_ms);
    }
}

static ps2_rms_config_t settings(void) {
    ps2_rms_config_t s = {.map_index = 0, .map_size = 96, .player_count = 2, .player_civ = 1,
                          .ai_civ = 13, .difficulty = 2, .population = 75, .seed = 3, .reveal_map = 2,
                          .player_color = {0, 1, 2, 3}, .people = 6, .rules = PS2_RULES_CURRENT};
    return s;
}

static void open_two(void) {
    const ps2_rms_config_t setup = settings();
    memset(ends, 0, sizeof ends);
    assert(ps2_net_game_open(&game[0], &links[0], &setup, &persons[0], &prints, 77, now_ms) == 1);
    assert(ps2_net_game_open(&game[1], &links[1], NULL, &persons[1], &prints, 99, now_ms) == 1);
    pass(600);
    assert(game[1].found[0].nonce == 77);
}

/* A host whose settings cannot be played takes nobody into its game. */
static void test_empty_lobby(void) {
    open_two();
    assert(ps2_net_game_join(&game[1], 0) == 1);
    game[0].setup.map_size = 97; /* since the guest saw it */
    pass(1000);
    must(game[1].stage != PS2_NET_LOBBY || ps2_net_setup_valid(&game[1].setup),
         "a room without settings");
}

/* Far away, both start and then only the match has something to say. */
static void test_greetings(void) {
    int before;
    way_ms = 0;
    open_two();
    assert(ps2_net_game_join(&game[1], 0) == 1);
    pass(1000);
    assert(ps2_net_game_set_ready(&game[1], 1) == 1);
    pass(600);
    assert(ps2_net_game_start(&game[0], 1) == 1);
    way_ms = 300;
    pass(14000);
    for(int i = 0; i < 2; ++i) {
        assert(game[i].stage == PS2_NET_LOADING);
        game[i].sum = 5;
        game[i].stage = PS2_NET_READY;
    }
    pass(6000);
    assert(game[0].stage == PS2_NET_PLAYING && game[1].stage == PS2_NET_PLAYING);
    before = ends[0].count + ends[1].count;
    for(int i = 0; i < 2; ++i) /* what is on its way now */
        for(int k = 0; k < ends[i].count; ++k)
            before -= ps2_net_get32(ends[i].mail[(ends[i].from + k) % QUEUE].data + 4) != PS2_NET_HELLO;
    must(before == 0, "greetings that answer each other for ever");
    way_ms = 0;
}

static int saves, waits;
static void hear(void *context, const ps2_net_order_t *o, int result, int detail) {
    (void)context; (void)detail;
    saves += o->kind == PS2_NET_SAVE && result > 0;
    waits += o->kind == PS2_NET_SAVE && result == 0;
}

/* Each one opens the screen of the card over whatever is there. */
static void test_saves(ps2_live_world_t *w) {
    static ps2_net_match_t m;
    ps2_net_order_t order;
    int late;
    assert(ps2_net_match_init(&m, 5, 1, 2, 0) == 1);
    m.told.say = hear;
    m.alone = m.resigned = 1;
    ps2_net_order_init(&order, NULL, PS2_NET_SAVE);
    order.player = 1;
    for(int i = 0; i < 40 * PS2_NET_TURN_STEPS; ++i) {
        assert(ps2_net_match_order(&m, &order) >= 0);
        assert(ps2_net_match_step(&m, w) == 1);
    }
    must(saves == 1, "to save in every turn");
    /* The one that came too soon is not lost: it is said, and done later. */
    assert(waits > 100);
    for(int i = 0; i < 40 * PS2_NET_TURN_STEPS; ++i)
        assert(ps2_net_match_step(&m, w) == 1);
    assert(saves == 1);
    for(int i = 0; i < 30 * PS2_NET_TURN_STEPS; ++i)
        assert(ps2_net_match_step(&m, w) == 1);
    late = saves;
    assert(saves == 2 && !m.save_waits[0]);
    for(int i = 0; i < 200 * PS2_NET_TURN_STEPS; ++i)
        assert(ps2_net_match_step(&m, w) == 1);
    assert(saves == 2);
    saves = 0;
    assert(ps2_net_match_order(&m, &order) == 1);
    for(int i = 0; i < 4 * PS2_NET_TURN_STEPS; ++i)
        assert(ps2_net_match_step(&m, w) == 1);
    assert(late >= 1 && saves == 1); /* later it can be done again */
}

static int run(ps2_live_world_t *w, ps2_net_order_t *o) {
    const int rc = ps2_net_order_run(w, o, NULL);
    if(rc < 0)
        fprintf(stderr, "kind %d value %d: %s\n", o->kind, o->value, ps2_live_world_last_error());
    assert(rc >= 0);
    return rc;
}

static int count_of(const ps2_live_world_t *w, int player, int unit_class) {
    int n = 0;
    for(int i = 0; i < w->players[player].objects.count; ++i) {
        const ps2_object_t *o = w->players[player].objects.items[i];
        n += o != NULL && o->master != NULL && o->state <= 2 && o->master->type == GENIE_UNIT_BUILDING &&
             (unit_class < 0 || o->master->unit_class == unit_class);
    }
    return n;
}

static void test_trade(ps2_live_world_t *w) {
    ps2_net_order_t o;
    ps2_net_order_init(&o, NULL, PS2_NET_MARKET);
    o.player = 1;
    w->players[1].resources[1] = 1000.0f;
    assert(!ps2_live_world_has_market(w, 1));
    must(run(w, &o) == 0 && w->players[1].resources[1] == 1000.0f, "to trade without a market");
}

/* Everywhere on the map, until it no longer gives anything. */
static void fill(ps2_live_world_t *w, int kind, int master, int builder, int step) {
    ps2_net_order_t o;
    for(int y = 4; y < w->map_copy.height - 4; y += step)
        for(int x = 4; x < w->map_copy.width - 4; x += step) {
            for(int r = 0; r < 4; ++r)
                w->players[1].resources[r] = 20000.0f;
            ps2_net_order_init(&o, NULL, kind);
            o.player = 1;
            o.value = (int16_t)master;
            o.x = (float)x + (kind == PS2_NET_WALL ? 0.5f : 0.0f);
            o.y = (float)y + (kind == PS2_NET_WALL ? 0.5f : 0.0f);
            if(builder >= 0)
                o.units[o.count++] = (int16_t)builder;
            (void)run(w, &o);
        }
}

static void test_building(ps2_live_world_t *w) {
    const ps2_object_t *villager = one_of(w, 1, is_villager), *foe = one_of(w, 2, is_villager);
    const int had = count_of(w, 1, -1);
    assert(villager != NULL && foe != NULL);
    w->players[1].resources[32] = 200.0f;
    fill(w, PS2_NET_BUILD, HOUSE, -1, 12);
    must(count_of(w, 1, -1) == had, "to build with nobody");
    fill(w, PS2_NET_BUILD, HOUSE, foe->id, 12);
    must(count_of(w, 1, -1) == had, "to build with somebody else's villager");
    fill(w, PS2_NET_WALL, 72, -1, 9);
    must(count_of(w, 1, 27) == 0, "a wall with nobody");
    for(int y = 6; y < w->map_copy.height - 6 && count_of(w, 1, 27) == 0; y += 3) {
        ps2_net_order_t o; /* and dragged, as the screen gives them, a person can */
        ps2_net_order_init(&o, NULL, PS2_NET_WALLS);
        o.player = 1;
        o.value = 72;
        o.length = 2;
        o.points[0][0] = 6.5f; o.points[1][0] = 12.5f;
        o.points[0][1] = o.points[1][1] = (float)y + 0.5f;
        assert(run(w, &o) == 0 && count_of(w, 1, 27) == 0);
        o.units[o.count++] = villager->id;
        (void)run(w, &o);
    }
    assert(count_of(w, 1, 27) > 0);
    fill(w, PS2_NET_BUILD, HOUSE, villager->id, 3);
    printf("%d buildings\n", (int)ps2_func_207DB0(&w->players[1]));
    assert(count_of(w, 1, -1) > had); /* a person can */
    must(ps2_func_207DB0(&w->players[1]) <= 200, "more than 200 buildings");
}

/* The orders of one with the units of the other among its own. */
static uint64_t mark;
static void add(uint32_t v) { mark = (mark ^ v) * 1099511628211ull; mark ^= mark >> 29; }
static void add_float(float f) { uint32_t v; memcpy(&v, &f, sizeof v); add(v); }
static uint64_t what_is_of(const ps2_live_world_t *w, int player) {
    const ps2_object_player_t *pl = &w->players[player];
    mark = 1469598103934665603ull;
    add(pl->fBA6);
    for(int q = 0; q < PS2_SCN_MAX_PLAYERS; ++q) {
        add((uint32_t)pl->relations[q]);
        add(w->diplomacy[player][q]);
    }
    for(size_t k = 0; k < pl->resource_count; ++k)
        add_float(pl->resources[k]);
    for(int i = 0; i < pl->objects.count; ++i) {
        const ps2_object_t *o = pl->objects.items[i];
        const ps2_behavior_slot_t *slot = o != NULL ? o->fC8 : NULL;
        const ps2_object_action_list_t *list = o != NULL ? o->fCC : NULL;
        if(o == NULL)
            continue;
        add((uint32_t)o->id); add(o->state); add_float(o->hitpoints); add_float(o->x); add_float(o->y);
        add(o->f1C != NULL ? (uint32_t)o->f1C->id : ~0u);
        add((uint32_t)o->f157); add_float(o->f110); add_float(o->f114);
        if(slot != NULL && slot->state != NULL) {
            const ps2_behavior_state_t *s = slot->state;
            add((uint32_t)s->f2C); add((uint32_t)s->f2D); add((uint32_t)s->f30); add((uint32_t)s->f134);
        }
        if(list != NULL)
            for(const ps2_action_node_t *n = list->head; n != NULL && n->action != NULL; n = n->next) {
                add((uint32_t)n->action->kind); add((uint32_t)n->action->target_id);
                add_float(n->action->x); add_float(n->action->y);
            }
    }
    return mark;
}

static void test_other_units(ps2_live_world_t *w, int count) {
    int touched[PS2_NET_KINDS] = {0}, did[PS2_NET_KINDS] = {0}, bad = 0, all = 0;
    furnish(w);
    for(int i = 0; i < count; ++i) {
        ps2_net_order_t o;
        const int from = 1 + draw(2), other = 3 - from;
        uint64_t before;
        make_order(w, other, &o); /* a good one of the other, signed by this one */
        o.player = (uint8_t)from;
        if(o.kind == PS2_NET_TRIBUTE || o.kind == PS2_NET_RESIGN)
            continue; /* gives to the other; its own affair */
        if(draw(3) == 0)
            for(int k = 0; k < o.count; ++k)
                if(draw(2)) {
                    const ps2_object_t *own = one_of(w, from, is_unit);
                    if(own != NULL)
                        o.units[k] = (int16_t)own->id;
                }
        before = what_is_of(w, other);
        did[o.kind] += run(w, &o) > 0;
        if(what_is_of(w, other) != before)
            ++touched[o.kind];
        if(i % 5 == 0) {
            make_order(w, other, &o);
            (void)run(w, &o);
            assert(ps2_live_world_tick(w, 50) >= 0);
        }
    }
    for(int k = 0; k < PS2_NET_KINDS; ++k)
        all += did[k];
    printf("%d of %d orders did something\n", all, count);
    assert(all > count / 20);
    for(int k = 0; k < PS2_NET_KINDS; ++k)
        if(touched[k] > 0) {
            printf("  kind %d changed something of the other %d times (did %d)\n", k, touched[k], did[k]);
            ++bad;
        }
    must(bad == 0, "orders for the units of somebody else");
}

/* The same unit many times in an order. */
static void test_repeated(ps2_live_world_t *w, int count) {
    for(int i = 0; i < count; ++i) {
        ps2_net_order_t o;
        make_order(w, 1 + draw(2), &o);
        if(o.count > 0) {
            const int kinds = o.count < 3 ? o.count : 1 + draw(3);
            while(o.count < PS2_NET_ORDER_UNITS) {
                o.units[o.count] = o.units[draw(kinds)];
                ++o.count;
            }
        }
        (void)run(w, &o);
        if(i % 3 == 0)
            assert(ps2_live_world_tick(w, 50) >= 0);
        for(const ps2_group_t *g = w->group_sentinel.next; g != &w->group_sentinel; g = g->next)
            for(int a = 0; a < g->count; ++a)
                for(int b = 0; b < a; ++b)
                    if(g->ids[a] == g->ids[b]) {
                        printf("  order %d kind %d: %d is twice in a group of %d\n", i, o.kind,
                               (int)g->ids[a], g->count);
                        must(0, "a unit twice in a group");
                        return;
                    }
    }
    must(1, "a unit twice in a group");
}

/* Text of any letters, as long as it can be, on the screen that shows it. */
static void test_text(ps2_live_world_t *w) {
    static uint16_t pixels[512 * 480];
    ps2_surface_t screen = {pixels, 512, 512, 480};
    for(int i = 0; i < 3000; ++i) {
        char text[PS2_NET_ORDER_TEXT + 1];
        const int size = 1 + draw(PS2_NET_ORDER_TEXT), spaces = draw(3);
        for(int k = 0; k < size; ++k) {
            int c = spaces > 0 && draw(9) == 0 ? ' ' : 0x20 + draw(0xE0);
            text[k] = (char)(c >= 0x7F && c <= 0xA0 ? 'W' : draw(3) == 0 && i % 2 ? '%' : c);
        }
        text[size] = '\0';
        assert(ps2_live_world_chat(w, 1 + draw(2), text) >= 0);
        for(int font = 0; font < 5; ++font) {
            assert(ps2_ui_text_lines(font, 20 + draw(400), text) > 0);
            ps2_ui_draw_text_box(&screen, font, draw(500), draw(470), 20 + draw(400), 20 + draw(200),
                                 text, 0, 0, 1, 0xFFFF, 0);
        }
    }
}

static ps2_live_world_t *begin(ps2_campaign_session_t **session) {
    const ps2_rms_config_t map = settings();
    char message[256] = "";
    ps2_live_world_t *w;
    *session = ps2_rms_generate_session(&map, los_tables, message, sizeof message);
    assert(*session != NULL && (*session)->people == 6);
    (*session)->local_player = 2;
    assert((w = ps2_live_world_create_consuming(*session, elf_path)) != NULL);
    return w;
}

int main(int argc, char **argv) {
    ps2_campaign_session_t *session;
    ps2_live_world_t *w;
    FILE *archive;
    (void)start; (void)ticks; (void)write_save; (void)used_groups; (void)observe;
    setbuf(stdout, NULL);
    order_state = 0x1234567u;
    test_empty_lobby();
    test_greetings();
    archive = open_game(argc, argv);
    w = begin(&session);
    test_saves(w);
    test_trade(w);
    test_text(w);
    test_building(w);
    stop(w, session);
    w = begin(&session);
    test_other_units(w, 6000);
    stop(w, session);
    w = begin(&session);
    furnish(w);
    test_repeated(w, 6000);
    stop(w, session);
    fclose(archive);
    if(faults == 0)
        puts("ps2_net_hostile_test passed");
    return faults != 0;
}
