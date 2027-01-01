#include "dc_live_net.h"
#include "dc_kcet_hal.h"
#include "ps2_ui.h"

#include <stdio.h>
#include <string.h>

/* As in a game of one, a picture is one step of the world: the second is only
 * for what the picture before was late. */
enum { STEPS = 2, LATE_MS = 500 };

static void options_speed(int speed) {
    dc_options_t options = *dc_options_get();
    if(options.game_speed == speed)
        return;
    options.game_speed = speed;
    (void)dc_options_apply(&options);
}

int dc_live_net_begin(dc_live_net_t *n, ps2_net_game_t *game, ps2_live_world_t *w,
                      uint32_t now_ms) {
    if(n == NULL || game == NULL || w == NULL)
        return -1;
    memset(n, 0, sizeof *n);
    n->game = game;
    n->world = w;
    n->before = dc_options_get()->game_speed;
    n->next_ms = n->last_ms = n->wait_from = now_ms;
    n->frame_ms = PS2_NET_STEP_MS;
    if(game->self != PS2_NET_HOST) /* it plays at the speed of the host */
        options_speed(DC_GAME_SPEED_NORMAL);
    dc_live_order_net(game, w);
    return ps2_net_game_ready(game, w);
}

/* Order 67: whoever changes it changes it for both. */
static void share_speed(dc_live_net_t *n) {
    const int now = n->game->match.speed;
    if(now != n->match_speed) {
        n->match_speed = n->speed = now;
        options_speed(now);
    } else if(dc_options_get()->game_speed != n->speed) {
        n->speed = dc_options_get()->game_speed;
        (void)dc_live_order_value(n->world, PS2_NET_SPEED, n->speed, 0);
        (void)dc_live_order_chat(n->world, ps2_ui_string(3059), 0xFFu); /* 24C5A0 */
    }
}

int dc_live_net_frame(dc_live_net_t *n, uint32_t now_ms) {
    const ps2_net_stage_t stage = ps2_net_game_poll(n->game, now_ms);
    const uint32_t frame = now_ms - n->last_ms;
    n->last_ms = now_ms;
    if(stage == PS2_NET_ENDED)
        return -1;
    if(stage != PS2_NET_PLAYING) {
        n->waiting = 1;
        return 0;
    }
    if(!n->started) {
        n->started = 1;
        n->next_ms = now_ms;
    }
    n->frame_ms = (n->frame_ms * 15 + (frame > 250u ? 250 : (int)frame) + 8) / 16;
    n->game->match.frame_ms = (uint8_t)n->frame_ms;
    share_speed(n);
    for(int i = 0; i < STEPS && (int32_t)(now_ms - n->next_ms) >= 0; ++i) {
        const int step = n->game->match.step;
        const int done = ps2_net_game_step(n->game, n->world);
        if(done < 0)
            return -1;
        if(done == 0) {
            if(!n->waiting)
                n->wait_from = now_ms;
            n->waiting = 1;
            return 0;
        }
        n->waiting = 0;
        n->next_ms += (uint32_t)n->game->match.step_ms;
        /* What it could not play is not run after. */
        if((int32_t)(now_ms - n->next_ms) > LATE_MS)
            n->next_ms = now_ms;
        if(step == 0) /* somebody may have saved: both, after this same step */
            break;
    }
    return 1;
}

int dc_live_net_waits(const dc_live_net_t *n, uint32_t now_ms) {
    return n->waiting && now_ms - n->wait_from >= DC_LIVE_NET_WAIT_MS;
}

void dc_live_net_end(dc_live_net_t *n) {
    if(n->game == NULL)
        return;
    options_speed(n->before);
    dc_live_order_net(NULL, NULL);
    memset(n, 0, sizeof *n);
}
