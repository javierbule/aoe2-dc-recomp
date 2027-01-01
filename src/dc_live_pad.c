#include "dc_live_pad.h"
#include "dc_live_play.h"

#include <string.h>

static int step(float *rest, int direction, uint32_t ms) {
    int whole;
    if(direction == 0) {
        *rest = 0.0f;
        return 0;
    }
    *rest += (float)(direction * DC_LIVE_PAD_STEP) * (float)ms / (float)DC_LIVE_PAD_STEP_MS;
    whole = (int)*rest;
    *rest -= (float)whole;
    return whole;
}

void dc_live_pad_lose(dc_live_pad_t *pad, unsigned held) {
    memset(pad, 0, sizeof *pad);
    pad->ignored = held;
}

void dc_live_pad_read(dc_live_pad_t *pad, unsigned held, int stick, int buttons, int triggers,
                      uint32_t ms, dc_live_pad_input_t *out) {
    unsigned pressed, released, before;
    int cross_x, cross_y, x, was_left;
    memset(out, 0, sizeof *out);
    out->jump = -1;
    pad->ignored &= held;
    held &= ~pad->ignored;
    before = pad->held;
    pressed = held & ~before;
    released = before & ~held;
    pad->held = held;
    x = (held & DC_LIVE_PAD_X) != 0;

    if(pressed & DC_LIVE_PAD_X)
        pad->x_waits = 1;
    if(pressed & DC_LIVE_PAD_Y)
        pad->y_waits = 1;
    if(x && ((held & ~(unsigned)(DC_LIVE_PAD_X | DC_LIVE_PAD_Y)) != 0 || stick))
        pad->x_waits = 0;
    if(pressed & ~(unsigned)DC_LIVE_PAD_Y)
        pad->y_waits = 0;
    if(released & DC_LIVE_PAD_X) {
        out->x = pad->x_waits;
        pad->x_waits = 0;
    }
    if(released & DC_LIVE_PAD_Y) {
        out->y = pad->y_waits;
        pad->y_waits = 0;
    }

    /* A trigger goes on being the button it was when it went down. */
    was_left = (before & DC_LIVE_PAD_A) != 0 || pad->trigger_left;
    if(pressed & DC_LIVE_PAD_L) {
        pad->trigger_left = triggers && !x;
        out->panel = !pad->trigger_left;
    } else if(!(held & DC_LIVE_PAD_L))
        pad->trigger_left = 0;
    if(pressed & DC_LIVE_PAD_R) {
        pad->trigger_right = triggers && !x;
        if(!pad->trigger_right) {
            out->cross = triggers || !x;
            out->unit = !triggers && x;
        }
    } else if(!(held & DC_LIVE_PAD_R))
        pad->trigger_right = 0;

    out->left = (held & DC_LIVE_PAD_A) != 0 || pad->trigger_left;
    out->left_pressed = out->left && !was_left;
    out->left_released = !out->left && was_left;
    out->right_pressed = (pressed & DC_LIVE_PAD_B) != 0 ||
                         ((pressed & DC_LIVE_PAD_R) && pad->trigger_right);
    out->ctrl = x;
    out->shift = (held & DC_LIVE_PAD_Y) != 0;
    if(out->left) /* 21F280: not while something is dragged */
        out->cross = 0;
    if(pressed & DC_LIVE_PAD_START) {
        out->pause = x;
        out->menu = !x;
    }

    cross_x = ((held & DC_LIVE_PAD_RIGHT) != 0) - ((held & DC_LIVE_PAD_LEFT) != 0);
    cross_y = ((held & DC_LIVE_PAD_DOWN) != 0) - ((held & DC_LIVE_PAD_UP) != 0);
    if(x) {
        out->view_x = cross_x;
        out->view_y = cross_y;
        out->view_stick = 1;
        cross_x = cross_y = 0;
    } else if(buttons) {
        if(held & DC_LIVE_PAD_CROSS)
            out->jump = held & DC_LIVE_PAD_UP ? DC_LIVE_JUMP_UP
                        : held & DC_LIVE_PAD_DOWN ? DC_LIVE_JUMP_DOWN
                        : held & DC_LIVE_PAD_RIGHT ? DC_LIVE_JUMP_RIGHT : DC_LIVE_JUMP_LEFT;
        cross_x = cross_y = 0;
    }
    out->move_x = step(&pad->rest_x, cross_x, ms);
    out->move_y = step(&pad->rest_y, cross_y, ms);
}
