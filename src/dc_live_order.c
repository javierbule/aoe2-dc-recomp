#include "dc_live_order.h"
#include "dc_kcet_hal.h"
#include "ps2_audio.h"
#include "ps2_ui.h"

#include <stdio.h>
#include <string.h>

static ps2_net_game_t *net;
static ps2_live_world_t *net_world;
static int notice, save_slot = -1;

static void sound(int id) {
#ifdef _arch_dreamcast
    (void)ps2_audio_play(id, 64, 127, dc_options_get()->sound_volume);
#else
    (void)id;
#endif
}

/* What the person hears and reads of its own order. */
static void answer(const ps2_net_order_t *o, int result, int detail) {
    if(o->kind == PS2_NET_MARKET) /* 20BA60 */
        sound(result <= 0 ? 0x4028 : o->amount != 0 ? 0x401E : 0x40C1);
    else if(o->kind == PS2_NET_GATE && result > 0) /* 2D0160 */
        sound(result == 2 ? 0x4070 : 0x4072);
    else if(o->kind == PS2_NET_BELL && result > 0 && detail != 0) /* 2E4640 and 2E4A90 */
        sound(result == 2 ? 0x40E0 : 0x40E1);
    else if((o->kind == PS2_NET_TRAIN || o->kind == PS2_NET_BUILD ||
              o->kind == PS2_NET_WALLS) && detail != 0)
        notice = detail;
}

/* From the match, for the orders of both when they are carried out. */
static void told(void *context, const ps2_net_order_t *o, int result, int detail) {
    const int own = net->match.sender == net->match.self;
    char name[64], text[PS2_NET_ORDER_TEXT + PS2_NET_NAME + 4];
    (void)context;
    if(o->kind == PS2_NET_CHAT && net->match.shared) {
        snprintf(text, sizeof text, "%s: %s", own ? net->person.name : net->guest.name, o->text);
        (void)ps2_live_world_say(net_world, text);
    } else if(o->kind == PS2_NET_RESIGN && net->match.shared && net_world->outcome == 0 &&
              net_world->players[o->player].fBA6 != 2) { /* 19C880: only for one of the two */
        if(own) {
            net_world->outcome = -1; /* here it is over, and it goes */
            return;
        }
        snprintf(text, sizeof text, ps2_ui_string(3013), net->guest.name);
        (void)ps2_live_world_say(net_world, text);
    } else if(o->kind == PS2_NET_CHAT) { /* 18EA0 */
        if(o->player == net_world->active_player || (o->value >> net_world->active_player & 1))
            (void)ps2_live_world_chat(net_world, o->player, o->text);
    } else if(o->kind == PS2_NET_SAVE && result > 0)
        save_slot = o->value;
    else if(o->kind == PS2_NET_SAVE && own)
        notice = 9007; /* it waits, since the one before is too near */
    else if(o->kind == PS2_NET_RESIGN && o->player != net_world->active_player && result > 0) {
        ps2_live_world_player_name(net_world, o->player, name, sizeof name);
        snprintf(text, sizeof text, ps2_ui_string(3013), name);
        (void)ps2_live_world_say(net_world, text);
    } else if(own)
        answer(o, result, detail);
}

/* 18D520 and 2F9F30 case 5: nothing more comes from the other console. */
void dc_live_order_lost(void) {
    char name[64], text[128];
    if(net == NULL || net_world == NULL || net->end != PS2_NET_END_LOST)
        return;
    ps2_live_world_player_name(net_world, net->match.other, name, sizeof name);
    snprintf(text, sizeof text, ps2_ui_string(3012), name);
    (void)ps2_live_world_say(net_world, text);
}

void dc_live_order_net(ps2_net_game_t *game, ps2_live_world_t *w) {
    net = game;
    net_world = w;
    notice = 0;
    save_slot = -1;
    if(game != NULL)
        game->told = (ps2_net_told_t){told, NULL};
}

ps2_net_game_t *dc_live_order_game(void) { return net; }

int dc_live_order_notice(void) {
    const int text = notice;
    notice = 0;
    return text;
}

int dc_live_order_save(void) {
    const int slot = save_slot;
    save_slot = -1;
    return slot;
}

static int has_own_unit(const ps2_live_world_t *w, const ps2_net_order_t *o) {
    for(int i = 0; i < o->count; ++i) {
        const ps2_object_t *u = ps2_func_332E60(&w->registry, o->units[i]);
        if(u != NULL && u->owner != NULL && u->owner->number == w->active_player && u->state <= 2)
            return 1;
    }
    return 0;
}

static int needs_unit(int kind) { return kind < PS2_NET_WALL && kind != PS2_NET_UNLOAD_ONE; }

static int give(ps2_live_world_t *w, const ps2_net_order_t *o) {
    int result, detail;
    if(net != NULL) {
        if(needs_unit(o->kind) && !has_own_unit(w, o))
            return 0;
        result = ps2_net_game_order(net, o);
        return result > 0; /* that the game is over is seen elsewhere */
    }
    if((result = ps2_net_order_run(w, o, &detail)) >= 0)
        answer(o, result, detail);
    return result;
}

static int no_world(const ps2_live_world_t *w) {
    if(w == NULL)
        fprintf(stderr, "live order: no world\n");
    return w == NULL;
}

int dc_live_order_value(ps2_live_world_t *w, int kind, int value, int amount) {
    ps2_net_order_t order;
    if(no_world(w))
        return -1;
    ps2_net_order_init(&order, w, kind);
    order.value = (int16_t)value;
    order.amount = amount;
    return give(w, &order);
}

int dc_live_order(ps2_live_world_t *w, int kind) { return dc_live_order_value(w, kind, 0, 0); }

/* As ps2_live_world_order does with a place next to the map. */
static float within(float value, int size) {
    return value < 0.0f ? 0.0f : value >= (float)size ? (float)size - 0.1f : value;
}

int dc_live_order_on(ps2_live_world_t *w, int kind, const ps2_object_t *target, float x, float y) {
    ps2_net_order_t order;
    if(no_world(w))
        return -1;
    ps2_net_order_init(&order, w, kind);
    if(target != NULL)
        order.target = target->id;
    order.x = kind == PS2_NET_UNLOAD || kind == PS2_NET_SIGNAL ? x : within(x, w->map_copy.width);
    order.y = kind == PS2_NET_UNLOAD || kind == PS2_NET_SIGNAL ? y : within(y, w->map_copy.height);
    return give(w, &order);
}

int dc_live_order_build(ps2_live_world_t *w, int master, float x, float y) {
    ps2_net_order_t order;
    if(no_world(w))
        return -1;
    ps2_net_order_init(&order, w, PS2_NET_BUILD);
    order.value = (int16_t)master;
    order.x = x;
    order.y = y;
    return give(w, &order);
}

int dc_live_order_walls(ps2_live_world_t *w, int master, int x0, int y0, int x1, int y1) {
    ps2_net_order_t order;
    if(no_world(w))
        return -1;
    ps2_net_order_init(&order, w, PS2_NET_WALLS);
    order.value = (int16_t)master;
    order.length = 2;
    order.points[0][0] = (float)x0;
    order.points[0][1] = (float)y0;
    order.points[1][0] = (float)x1;
    order.points[1][1] = (float)y1;
    return give(w, &order);
}

int dc_live_order_patrol(ps2_live_world_t *w, const float (*points)[2], int count) {
    ps2_net_order_t order;
    if(no_world(w) || count < 1 || count > PS2_NET_ORDER_POINTS)
        return -1;
    ps2_net_order_init(&order, w, PS2_NET_PATROL);
    order.length = (uint8_t)count;
    for(int i = 0; i < count; ++i) {
        order.points[i][0] = within(points[i][0], w->map_copy.width);
        order.points[i][1] = within(points[i][1], w->map_copy.height);
    }
    return give(w, &order);
}

int dc_live_order_unload(ps2_live_world_t *w, const ps2_object_t *container,
                         const ps2_object_t *unit, int mode) {
    ps2_net_order_t order;
    if(no_world(w) || container == NULL || unit == NULL)
        return -1;
    ps2_net_order_init(&order, w, PS2_NET_UNLOAD_ONE);
    order.count = 1;
    order.units[0] = (int16_t)container->id;
    order.target = unit->id;
    order.value = (int16_t)mode;
    return give(w, &order);
}

int dc_live_order_player(ps2_live_world_t *w, int kind, int other, int value, float amount) {
    ps2_net_order_t order;
    if(no_world(w))
        return -1;
    /* The menu gives what it shows: nothing to say when it is as it was. */
    if(net != NULL && (kind == PS2_NET_DIPLOMACY ? w->diplomacy[w->active_player][other] == value :
                       kind == PS2_NET_ALLIED_VICTORY &&
                       (w->session->world->player[w->active_player].fC58 != 0) == (value != 0)))
        return 0;
    ps2_net_order_init(&order, w, kind);
    order.target = other;
    order.value = (int16_t)value;
    order.x = amount;
    return give(w, &order);
}

/* 18E070: one line, only what the original letters have. */
int dc_live_order_chat(ps2_live_world_t *w, const char *text, unsigned players) {
    ps2_net_order_t order;
    if(no_world(w) || text == NULL)
        return -1;
    ps2_net_order_init(&order, w, PS2_NET_CHAT);
    order.value = (int16_t)(players & 0xFFu);
    for(; *text != '\0' && order.length < PS2_NET_ORDER_TEXT; ++text)
        if((uint8_t)*text >= 0x20 && ((uint8_t)*text < 0x7F || (uint8_t)*text > 0xA0))
            order.text[order.length++] = *text;
    if(order.length == 0)
        return 0;
    if(net == NULL) { /* alone there are still the computers */
        ps2_net_order_heard(w, w->active_player, players, order.text);
        return ps2_live_world_chat(w, w->active_player, order.text);
    }
    return give(w, &order);
}
