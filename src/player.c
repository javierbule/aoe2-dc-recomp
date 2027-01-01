#include <dc/maple.h>
#include <dc/maple/controller.h>
#include <dc/maple/keyboard.h>
#include <dc/maple/mouse.h>
#include <dc/pvr.h>
#include <dc/sound/sound.h>
#include <dc/sound/stream.h>
#include <dc/sq.h>
#include <dc/vblank.h>
#include <dc/video.h>
#include <kos/irq.h>
#include <kos/thread.h>
#include <kos/timer.h>

#include <stdio.h>
#include <string.h>

#include "aica_fw.h"
#include "dc_video.h"
#include "media.h"
#include "movie_clock.h"
#include "player.h"

#define VIDEO_W 320
#define VIDEO_H 240
#define TEXTURE_W 512
#define TEXTURE_H 256
/* Decoded frames wait in VRAM so one slow frame never stalls the picture. */
#define MIN_SLOTS 2u
#define MAX_SLOTS 6u

static int16_t audio_buffer[16384] __attribute__((aligned(32)));
static uint32_t previous_buttons;
static int audio_error;

typedef struct {
    media_t *media;
    uint32_t underrun_frames;
} audio_state_t;

static pvr_ptr_t textures[MAX_SLOTS];
static pvr_poly_hdr_t headers[MAX_SLOTS] __attribute__((aligned(32)));
static unsigned slot_count;
static pvr_vertex_t quad[4];

static maple_device_t *first_maple_device(uint32_t function) {
    unsigned port;
    for(port = 0; port < MAPLE_PORT_COUNT; ++port) {
        maple_device_t *device = maple_enum_type((int)port, function);
        if(device != NULL)
            return device;
    }
    return NULL;
}

static volatile ps2_keyboard_packet_t keyboard_ring[16];
static volatile unsigned keyboard_ring_count;
static int keyboard_is_raw;

static int keyboard_packet(maple_device_t *device, ps2_keyboard_packet_t *packet) {
    const kbd_state_t *state = kbd_get_state(device);
    unsigned i;
    /* Under 4 are errors, like too many keys at once: nothing is known then. */
    if(state == NULL || (state->cond.keys[0] > 0 && state->cond.keys[0] < KBD_KEY_A))
        return 0;
    packet->mods = state->cond.modifiers.raw;
    packet->leds = state->cond.leds.raw;
    for(i = 0; i < 6; ++i)
        packet->keys[i] = (uint8_t)state->cond.keys[i];
    return 1;
}

/* In the Maple IRQ, once for each key that goes down or up. */
static void keyboard_changed(maple_device_t *device, kbd_key_t key, key_state_t state,
                             kbd_mods_t mods, kbd_leds_t leds, void *user_data) {
    ps2_keyboard_packet_t packet;
    (void)key; (void)state; (void)mods; (void)leds; (void)user_data;
    if(keyboard_ring_count < 16 && device == first_maple_device(MAPLE_FUNC_KEYBOARD) &&
       keyboard_packet(device, &packet))
        keyboard_ring[keyboard_ring_count++] = packet;
}

int keyboard_poll(ps2_keyboard_t *kb, uint32_t now_ms) {
    maple_device_t *device = first_maple_device(MAPLE_FUNC_KEYBOARD);
    ps2_keyboard_packet_t packets[17];
    unsigned count, i;
    int old;
    kbd_event_handler_t handler;
    void *user_data;
    kbd_get_event_handler(&handler, &user_data);
    if(handler != keyboard_changed)
        kbd_set_event_handler(keyboard_changed, NULL);
    old = irq_disable();
    count = keyboard_ring_count;
    for(i = 0; i < count; ++i)
        packets[i] = keyboard_ring[i];
    keyboard_ring_count = 0;
    if(device != NULL && keyboard_packet(device, &packets[count]))
        ++count;
    irq_restore(old);
    if(device == NULL) {
        ps2_keyboard_gone(kb);
        return 0;
    }
    for(i = 0; i < count; ++i)
        ps2_keyboard_packet(kb, &packets[i], now_ms);
    ps2_keyboard_repeat(kb, now_ms);
    return 1;
}

int keyboard_letter(void) {
    maple_device_t *device = first_maple_device(MAPLE_FUNC_KEYBOARD);
    const int key = device != NULL ? kbd_queue_pop(device, true) : KBD_QUEUE_END;
    return key == KBD_QUEUE_END ? -1 : key;
}

void keyboard_raw(int on) {
    keyboard_is_raw = on;
}

static uint32_t keyboard_buttons(void) {
    static const struct { kbd_key_t key; uint32_t button; } map[] = {
        {KBD_KEY_ENTER, CONT_START}, {KBD_KEY_SPACE, CONT_A}, {KBD_KEY_Z, CONT_A},
        {KBD_KEY_ESCAPE, CONT_B}, {KBD_KEY_BACKSPACE, CONT_B}, {KBD_KEY_X, CONT_B},
        {KBD_KEY_C, CONT_X},
        {KBD_KEY_UP, CONT_DPAD_UP}, {KBD_KEY_DOWN, CONT_DPAD_DOWN},
        {KBD_KEY_LEFT, CONT_DPAD_LEFT}, {KBD_KEY_RIGHT, CONT_DPAD_RIGHT}
    };
    uint32_t buttons = 0;
    unsigned port, i;
    for(port = 0; port < MAPLE_PORT_COUNT && !keyboard_is_raw; ++port) {
        maple_device_t *device = maple_enum_type((int)port, MAPLE_FUNC_KEYBOARD);
        kbd_state_t *state = device == NULL ? NULL : maple_dev_status(device);
        if(state == NULL)
            continue;
        for(i = 0; i < sizeof(map) / sizeof(map[0]); ++i)
            if(state->key_states[map[i].key].is_down)
                buttons |= map[i].button;
    }
    return buttons;
}

void keyboard_pages(int *page, int *end) {
    *page = *end = 0;
    for(unsigned port = 0; port < MAPLE_PORT_COUNT; ++port) {
        maple_device_t *device = maple_enum_type((int)port, MAPLE_FUNC_KEYBOARD);
        const kbd_state_t *state = device == NULL ? NULL : maple_dev_status(device);
        if(state == NULL)
            continue;
        *page += !!state->key_states[KBD_KEY_PGDOWN].is_down - !!state->key_states[KBD_KEY_PGUP].is_down;
        *end += !!state->key_states[KBD_KEY_END].is_down - !!state->key_states[KBD_KEY_HOME].is_down;
    }
}

static uint32_t controller_buttons(void) {
    maple_device_t *controller = first_maple_device(MAPLE_FUNC_CONTROLLER);
    cont_state_t *state = controller == NULL ? NULL : maple_dev_status(controller);
    return state == NULL ? 0u : (uint32_t)state->buttons;
}

uint32_t input_held(void) {
    return controller_buttons() | keyboard_buttons();
}

uint32_t input_controller_held(void) {
    return controller_buttons();
}

int input_analog(int *jx, int *jy) {
    maple_device_t *controller = first_maple_device(MAPLE_FUNC_CONTROLLER);
    cont_state_t *state = controller == NULL ? NULL : maple_dev_status(controller);
    *jx = state == NULL ? 0 : state->joyx;
    *jy = state == NULL ? 0 : state->joyy;
    return state != NULL;
}

uint32_t input_pressed(void) {
    uint32_t buttons = input_held();
    uint32_t pressed = buttons & ~previous_buttons;
    previous_buttons = buttons;
    return pressed;
}

uint32_t input_controller_pressed(void) {
    uint32_t buttons = controller_buttons();
    uint32_t pressed = buttons & ~previous_buttons;
    previous_buttons = buttons;
    return pressed;
}
uint32_t game_hotkeys_held(void) {
    static const struct { kbd_key_t key; uint32_t bit; } map[] = {
        {KBD_KEY_1, GAME_KEY_1}, {KBD_KEY_2, GAME_KEY_2}, {KBD_KEY_3, GAME_KEY_3},
        {KBD_KEY_4, GAME_KEY_4}, {KBD_KEY_5, GAME_KEY_5}, {KBD_KEY_H, GAME_KEY_H},
        {KBD_KEY_ESCAPE, GAME_KEY_ESC}, {KBD_KEY_W, GAME_KEY_W},
        {KBD_KEY_A, GAME_KEY_A}, {KBD_KEY_S, GAME_KEY_S}, {KBD_KEY_D, GAME_KEY_D}
    };
    uint32_t mask = 0;
    unsigned port, i;
    for(port = 0; port < MAPLE_PORT_COUNT; ++port) {
        maple_device_t *device = maple_enum_type((int)port, MAPLE_FUNC_KEYBOARD);
        kbd_state_t *state = device == NULL ? NULL : maple_dev_status(device);
        if(state == NULL)
            continue;
        for(i = 0; i < sizeof(map) / sizeof(map[0]); ++i)
            if(state->key_states[map[i].key].is_down)
                mask |= map[i].bit;
    }
    return mask;
}

uint32_t game_hotkeys_pressed(void) {
    static uint32_t previous_hotkeys;
    uint32_t held = game_hotkeys_held();
    uint32_t pressed = held & ~previous_hotkeys;
    previous_hotkeys = held;
    return pressed;
}

void input_sync(void) {
    previous_buttons = input_held();
}

/* The KOS mouse driver overwrites dx/dy/buttons on every 60 Hz Maple reply.
 * Reading that status from a loop running at a different rate drops or
 * repeats motion and misses short clicks. The driver's periodic poll is
 * replaced by an equivalent GETCOND poll whose reply also accumulates the
 * motion and button edges in the Maple IRQ; mouse_read() drains them. */
#define MOUSE_RAW_CENTER 0x200

typedef struct {
    uint16_t buttons;
    uint16_t dummy1;
    int16_t dx;
    int16_t dy;
    int16_t dz;
    uint16_t dummy2;
    uint32_t dummy3;
    uint32_t dummy4;
} mouse_raw_cond_t;

static int mouse_hooked;
static int mouse_acc_dx, mouse_acc_dy, mouse_acc_dz;
static uint32_t mouse_acc_buttons, mouse_acc_pressed, mouse_acc_released;

static void mouse_acc_reply(maple_state_t *st, maple_frame_t *frm) {
    maple_response_t *resp = (maple_response_t *)frm->recv_buf;
    uint32_t *data = (uint32_t *)resp->data;
    const mouse_raw_cond_t *raw;
    mouse_state_t *state;
    (void)st;
    maple_frame_unlock(frm);
    if(resp->response != MAPLE_RESPONSE_DATATRF || data[0] != MAPLE_FUNC_MOUSE ||
       frm->dev == NULL ||
       (resp->data_len - 1) * sizeof(uint32_t) != sizeof(mouse_raw_cond_t))
        return;
    raw = (const mouse_raw_cond_t *)(data + 1);
    state = (mouse_state_t *)maple_dev_status(frm->dev);
    state->buttons = (~raw->buttons) & MOUSE_BUTTONS;
    state->dx = raw->dx - MOUSE_RAW_CENTER;
    state->dy = raw->dy - MOUSE_RAW_CENTER;
    state->dz = raw->dz - MOUSE_RAW_CENTER;
    mouse_acc_dx += state->dx;
    mouse_acc_dy += state->dy;
    mouse_acc_dz += (state->dz > 0) - (state->dz < 0);
    mouse_acc_pressed |= state->buttons & ~mouse_acc_buttons;
    mouse_acc_released |= mouse_acc_buttons & ~state->buttons;
    mouse_acc_buttons = state->buttons;
}

static int mouse_acc_poll(maple_device_t *dev) {
    if(maple_frame_trylock(&dev->frame) < 0)
        return 0;
    maple_frame_init(&dev->frame);
    dev->frame.send_buf[0] = MAPLE_FUNC_MOUSE;
    dev->frame.cmd = MAPLE_COMMAND_GETCOND;
    dev->frame.dst_port = dev->port;
    dev->frame.dst_unit = dev->unit;
    dev->frame.length = 1;
    dev->frame.callback = mouse_acc_reply;
    maple_queue_frame(&dev->frame);
    return 0;
}

static void mouse_acc_periodic(maple_driver_t *drv) {
    maple_driver_foreach(drv, mouse_acc_poll);
}

static int mouse_hook(maple_device_t *device) {
    if(!mouse_hooked && device->drv != NULL &&
       device->drv->functions == MAPLE_FUNC_MOUSE) {
        irq_mask_t mask = irq_disable();
        device->drv->periodic = mouse_acc_periodic;
        mouse_hooked = 1;
        irq_restore(mask);
    }
    return mouse_hooked;
}

int mouse_read_edges(int *dx, int *dy, uint32_t *held, uint32_t *pressed,
                     uint32_t *released) {
    static uint32_t previous;
    maple_device_t *device = first_maple_device(MAPLE_FUNC_MOUSE);
    mouse_state_t *state = device == NULL ? NULL : maple_dev_status(device);
    uint32_t buttons, down, up;
    *dx = *dy = 0;
    if(held != NULL)
        *held = 0;
    if(pressed != NULL)
        *pressed = 0;
    if(released != NULL)
        *released = 0;
    if(state == NULL)
        return 0;
    if(mouse_hook(device)) {
        static uint64_t last_read;
        uint64_t now = timer_ms_gettime64();
        irq_mask_t mask = irq_disable();
        /* Input left unread across a movie or load is stale, not a click. */
        if(last_read == 0 || now - last_read > 500) {
            mouse_acc_dx = mouse_acc_dy = 0;
            mouse_acc_pressed = mouse_acc_released = 0;
        }
        last_read = now;
        *dx = mouse_acc_dx;
        *dy = mouse_acc_dy;
        buttons = mouse_acc_buttons;
        down = mouse_acc_pressed;
        up = mouse_acc_released;
        mouse_acc_dx = mouse_acc_dy = 0;
        mouse_acc_pressed = mouse_acc_released = 0;
        irq_restore(mask);
        /* A click shorter than one read still reports as held once. */
        if(held != NULL)
            *held = buttons | (down & ~buttons);
    } else {
        *dx = state->dx;
        *dy = state->dy;
        buttons = state->buttons;
        down = buttons & ~previous;
        up = previous & ~buttons;
        if(held != NULL)
            *held = buttons;
    }
    previous = buttons;
    if(pressed != NULL)
        *pressed = down;
    if(released != NULL)
        *released = up;
    return 1;
}

int mouse_wheel(void) {
    irq_mask_t mask = irq_disable();
    const int turns = mouse_acc_dz;
    mouse_acc_dz = 0;
    irq_restore(mask);
    return turns;
}

void mouse_keys(ps2_keyboard_t *kb, const ps2_hotkeys_t *keys, uint32_t pressed, int scroll[2]) {
    static uint64_t last;
    const uint64_t now = timer_ms_gettime64();
    const int turns = mouse_wheel();
    ps2_keyboard_wheel(kb, keys, now - last > 500 ? 0 : turns, scroll);
    last = now;
    if(pressed & MOUSE_SIDEBUTTON)
        ps2_keyboard_side(kb, 0);
    /* The second side button of 245590: a mouse here tells of four buttons, and
     * the middle one has nothing else to do. */
    if(pressed & MOUSE_MIDDLEBUTTON)
        ps2_keyboard_side(kb, 1);
}

int mouse_read(int *dx, int *dy, uint32_t *held, uint32_t *pressed) {
    return mouse_read_edges(dx, dy, held, pressed, NULL);
}

int mouse_poll(int *dx, int *dy, uint32_t *pressed) {
    return mouse_read(dx, dy, NULL, pressed);
}

static void *audio_callback(snd_stream_hnd_t handle, int bytes, int *received) {
    audio_state_t *audio = snd_stream_get_userdata(handle);
    size_t frames;
    size_t underrun_frames;
    /* KOS snd_stream_fill passes interleaved byte counts, not sample counts. */
    if(bytes <= 0 || (size_t)bytes > sizeof(audio_buffer) || bytes % 4 != 0) {
        fprintf(stderr, "player: invalid audio request: %d bytes\n", bytes);
        __atomic_store_n(&audio_error, 1, __ATOMIC_RELEASE);
        *received = 0;
        return NULL;
    }
    frames = media_audio_stream_read(audio->media, audio_buffer, (size_t)bytes / 4,
                                     &underrun_frames);
    __atomic_fetch_add(&audio->underrun_frames, (uint32_t)underrun_frames, __ATOMIC_RELAXED);
    /* The final MP2 block can end before the last video frame. */
    memset(audio_buffer + frames * 2, 0, (size_t)bytes - frames * 4);
    *received = bytes;
    return audio_buffer;
}

static void set_vertex(pvr_vertex_t *vertex, float x, float y, float u, float v, uint32_t flags) {
    vertex->flags = flags;
    vertex->x = x;
    vertex->y = y;
    vertex->z = 1.0f;
    vertex->u = u;
    vertex->v = v;
    vertex->argb = PVR_PACK_COLOR(1.0f, 1.0f, 1.0f, 1.0f);
    vertex->oargb = 0;
}

static void reset_converter(pvr_ptr_t texture) {
    PVR_SET(PVR_YUV_ADDR, ((uintptr_t)texture) & 0xffffff);
    PVR_SET(PVR_YUV_CFG, ((VIDEO_H / 16 - 1) << 8) | (VIDEO_W / 16 - 1));
    (void)PVR_GET(PVR_YUV_CFG);
}

/* The vblank interrupt stamps the refresh so frames can be scheduled on it. */
#define NOMINAL_PERIOD_NS 16683333
static volatile uint32_t vblank_count;
static volatile uint64_t vblank_ns;
static uint32_t vblank_first_count;
static uint64_t vblank_first_ns;
static int vblank_handle = -1;

typedef struct {
    uint32_t count;
    uint64_t ns;
    int64_t period;
} vblank_t;

static void vblank_hook(uint32_t code, void *data) {
    uint64_t ns = timer_ns_gettime64();
    (void)code;
    (void)data;
    ++vblank_count;
    vblank_ns = ns;
    if(vblank_count == 1) {
        vblank_first_count = 1;
        vblank_first_ns = ns;
    }
}

/* 64-bit loads are not atomic on the SH4, so read the stamp with IRQs off. */
static vblank_t vblank_read(void) {
    vblank_t v;
    uint32_t first_count;
    uint64_t first_ns;
    irq_mask_t mask;

    if(vblank_handle < 0) {
        /* No interrupt hook: pretend the refresh is a perfect nominal clock. */
        uint64_t now = timer_ns_gettime64();
        v.count = (uint32_t)(now / NOMINAL_PERIOD_NS);
        v.ns = (uint64_t)v.count * NOMINAL_PERIOD_NS;
        v.period = NOMINAL_PERIOD_NS;
        return v;
    }
    mask = irq_disable();
    v.count = vblank_count;
    v.ns = vblank_ns;
    first_count = vblank_first_count;
    first_ns = vblank_first_ns;
    irq_restore(mask);
    v.period = movie_period_ns(first_count, first_ns, v.count, v.ns, NOMINAL_PERIOD_NS);
    return v;
}

/* The PowerVR TA converts YUV420 macroblocks into a YUV422 texture
   (technique from the KallistiOS yuv_converter example). */
static int video_begin(void) {
    pvr_poly_cxt_t context;
    float u = (float)VIDEO_W / TEXTURE_W;
    float v = (float)VIDEO_H / TEXTURE_H;
    const float lines = (float)dc_video_lines(dc_video_mode());
    unsigned i;

    if(dc_video_pvr_init() != 0) {
        fprintf(stderr, "player: PVR init failed\n");
        return -1;
    }
    pvr_txr_set_stride(VIDEO_W);
    for(slot_count = 0; slot_count < MAX_SLOTS; ++slot_count) {
        textures[slot_count] = pvr_mem_malloc(VIDEO_W * TEXTURE_H * 2);
        if(textures[slot_count] == NULL)
            break;
    }
    if(slot_count < MIN_SLOTS) {
        fprintf(stderr, "player: no VRAM for video textures\n");
        while(slot_count > 0)
            pvr_mem_free(textures[--slot_count]);
        pvr_shutdown();
        return -1;
    }
    for(i = 0; i < slot_count; ++i) {
        pvr_poly_cxt_txr(&context, PVR_LIST_OP_POLY,
                         PVR_TXRFMT_YUV422 | PVR_TXRFMT_NONTWIDDLED | PVR_TXRFMT_X32_STRIDE,
                         TEXTURE_W, TEXTURE_H, textures[i], PVR_FILTER_BILINEAR);
        pvr_poly_compile(&headers[i], &context);
    }
    set_vertex(&quad[0], 0.0f, 0.0f, 0.0f, 0.0f, PVR_CMD_VERTEX);
    set_vertex(&quad[1], 640.0f, 0.0f, u, 0.0f, PVR_CMD_VERTEX);
    set_vertex(&quad[2], 0.0f, lines, 0.0f, v, PVR_CMD_VERTEX);
    set_vertex(&quad[3], 640.0f, lines, u, v, PVR_CMD_VERTEX_EOL);
    vblank_count = 0;
    vblank_handle = vblank_handler_add(vblank_hook, NULL);
    if(vblank_handle < 0)
        fprintf(stderr, "player: no vblank hook, frames follow the timer\n");
    printf("player: %u video texture slots\n", slot_count);
    return 0;
}

static void video_end(void) {
    if(vblank_handle >= 0)
        vblank_handler_remove(vblank_handle);
    vblank_handle = -1;
    while(slot_count > 0)
        pvr_mem_free(textures[--slot_count]);
    pvr_shutdown();
    dc_video_start();
}

static void send_rows(uint32_t *target, const uint8_t *plane, unsigned stride, unsigned rows) {
    unsigned row;
    for(row = 0; row < rows; ++row) {
        const uint32_t *source = (const uint32_t *)(plane + row * stride);
        target[row * 2] = source[0];
        target[row * 2 + 1] = source[1];
        if((row & 3) == 3)
            sq_flush(&target[row * 2 - 6]);
    }
}

static uint64_t nanos(void);
static uint64_t upload_wait_ns;

static void video_upload(const plm_frame_t *frame, unsigned slot) {
    uint32_t *sq = (uint32_t *)SQ_MASK_DEST_ADDR(PVR_TA_YUV_CONV);
    unsigned bx, by;
    uint64_t w0 = nanos();

    /* The converter shares the TA with the display lists. */
    pvr_wait_ready();
    upload_wait_ns = nanos() - w0;
    reset_converter(textures[slot]);
    sq_lock((void *)PVR_TA_YUV_CONV);
    for(by = 0; by < VIDEO_H / 16; ++by) {
        for(bx = 0; bx < VIDEO_W / 16; ++bx) {
            const uint8_t *y = frame->y.data + by * 16 * frame->y.width + bx * 16;
            send_rows(sq, frame->cb.data + by * 8 * frame->cb.width + bx * 8,
                      frame->cb.width, 8);
            send_rows(sq + 16, frame->cr.data + by * 8 * frame->cr.width + bx * 8,
                      frame->cr.width, 8);
            send_rows(sq + 32, y, frame->y.width, 8);
            send_rows(sq + 48, y + 8, frame->y.width, 8);
            send_rows(sq + 64, y + 8 * frame->y.width, frame->y.width, 8);
            send_rows(sq + 80, y + 8 * frame->y.width + 8, frame->y.width, 8);
        }
    }
    sq_unlock();
}

static void video_present(unsigned slot) {
    pvr_wait_ready();
    pvr_scene_begin();
    pvr_list_begin(PVR_LIST_OP_POLY);
    pvr_prim(&headers[slot], sizeof(headers[slot]));
    pvr_prim(&quad[0], sizeof(quad[0]));
    pvr_prim(&quad[1], sizeof(quad[1]));
    pvr_prim(&quad[2], sizeof(quad[2]));
    pvr_prim(&quad[3], sizeof(quad[3]));
    pvr_list_finish();
    pvr_scene_finish();
}

/* Presents an empty scene so the gap between two movies is black. */
static void show_black(void) {
    pvr_wait_ready();
    pvr_scene_begin();
    pvr_list_begin(PVR_LIST_OP_POLY);
    dc_video_backdrop();
    pvr_list_finish();
    pvr_scene_finish();
}

#define FRAME_NS 40000000
/* Keep this many stereo frames decoded ahead of the AICA (two stream fills). */
#define AUDIO_QUEUE_TARGET (MEDIA_AUDIO_QUEUE_FRAMES - MEDIA_AUDIO_PUMP_FRAMES)
/* Below this the AICA could run dry, so audio goes before any video work. */
#define AUDIO_CRITICAL_FRAMES 4096u
#define AUDIO_POLL_NS 4000000u
#define PUMP_COST_FIRST_NS 8000000u
#define VIDEO_COST_FIRST_NS 20000000u
/* Rendering a scene takes a couple of ms: it must start before this margin. */
#define RENDER_MARGIN_NS 3000000
/* thd_sleep() wakes on a 10 ms tick, so only sleep when far from the deadline. */
#define SLEEP_MIN_NS 15000000
/* A frame this many refreshes late is not worth uploading when nothing else
 * is queued: decoding continues so the picture catches up with the audio. */
#define STALE_VBLANKS 6
/* Lets the AICA ring drain the last decoded audio before the movie is stopped. */
#define AUDIO_TAIL_NS 100000000u

static uint64_t nanos(void);

typedef struct {
    snd_stream_hnd_t stream;
    uint32_t quit, failed;
    uint64_t poll_ns;
    volatile uint32_t gap_max_us;
} audio_worker_t;

static void *audio_poll_worker(void *arg) {
    audio_worker_t *worker = arg;
    uint64_t last = nanos();
    while(!__atomic_load_n(&worker->quit, __ATOMIC_ACQUIRE)) {
        uint64_t start = nanos();
        int poll;
        uint32_t gap = (uint32_t)((start - last) / 1000);
        if(gap > worker->gap_max_us)
            worker->gap_max_us = gap;
        last = start;
        poll = snd_stream_poll(worker->stream);
        worker->poll_ns += nanos() - start;
        if(poll < 0 || __atomic_load_n(&audio_error, __ATOMIC_ACQUIRE)) {
            __atomic_store_n(&worker->failed, 1, __ATOMIC_RELEASE);
            break;
        }
        thd_sleep(1);
    }
    return NULL;
}

#define SKIP_BUTTONS (CONT_START | CONT_A | CONT_B)
#define INPUT_POLL_MS 8
/* A second tap this soon after a skip belongs to the same press. */
#define SKIP_DEBOUNCE_US 150000u

typedef struct {
    unsigned decoded, presented, late, dropped;
    uint64_t decode_ns, decode_max_ns, upload_ns, draw_ns, poll_ns, pump_ns, pump_count;
    uint32_t skip_latency_us;
    uint32_t audio_underrun_frames;
    int skipped;
} playback_stats_t;

static uint64_t nanos(void) {
    return timer_ns_gettime64();
}

/* Buttons are sampled on their own thread so a skip is never missed while the
 * playback loop is busy decoding or waiting on the disc. */
static volatile int input_quit;
static volatile uint32_t skip_seq, skip_stamp_us;
static uint32_t skip_handled_seq, skip_last_us;
static int skip_have_last;
static kthread_t *input_handle;
/* Used by the playback loop itself if the input thread cannot start. */
static uint32_t inline_previous;
static volatile int skip_all; /* START on the pad: straight to the title */

/* The buttons that skip, with those of the keyboard above the ones of the pad
 * (its Enter is not START here) and the left one of the mouse. */
static uint32_t skip_held(void) {
    maple_device_t *mouse = first_maple_device(MAPLE_FUNC_MOUSE);
    const mouse_state_t *state = mouse == NULL ? NULL : maple_dev_status(mouse);
    return (controller_buttons() & SKIP_BUTTONS) |
           (keyboard_buttons() & SKIP_BUTTONS) << 16 |
           (state != NULL && (state->buttons & MOUSE_LEFTBUTTON) ? 1u << 15 : 0u);
}

static void sample_input(uint32_t *previous) {
    uint32_t held = skip_held(), down = held & ~*previous;
    movie_skip_t skip = movie_skip((down & CONT_START) != 0, (down & CONT_A) != 0,
                                   (down & CONT_B) != 0, (down >> 16) != 0,
                                   (down & 1u << 15) != 0);
    if(skip != MOVIE_SKIP_NONE) {
        skip_stamp_us = (uint32_t)timer_us_gettime64();
        if(skip == MOVIE_SKIP_ALL)
            skip_all = 1;
        ++skip_seq;
    }
    *previous = held;
}

static void *input_thread(void *arg) {
    /* A button still held from the boot must not skip the first movie. */
    uint32_t previous = skip_held();
    (void)arg;
    while(!input_quit) {
        sample_input(&previous);
        thd_sleep(INPUT_POLL_MS);
    }
    return NULL;
}

/* Ends the current movie; play_movies looks at skip_all for the rest. */
static int skip_requested(uint32_t *latency_us) {
    uint32_t seq = skip_seq, stamp;
    if(seq == skip_handled_seq)
        return 0;
    stamp = skip_stamp_us;
    skip_handled_seq = seq;
    if(skip_have_last && (uint32_t)(stamp - skip_last_us) < SKIP_DEBOUNCE_US)
        return 0;
    skip_have_last = 1;
    skip_last_us = stamp;
    *latency_us = (uint32_t)timer_us_gettime64() - stamp;
    return 1;
}

static uint64_t decay_peak(uint64_t estimate, uint64_t sample) {
    return sample > estimate ? sample : estimate - (estimate - sample) / 8;
}

typedef struct {
    uint64_t start_ns, decode_ns, decode_max_ns, wait_ns, wait_max_ns, xfer_ns;
    unsigned decoded, presented, late, dropped;
    size_t queue_min;
} interval_t;

typedef struct {
    media_t *media;
    playback_stats_t stats;
    interval_t iv;
    uint64_t video_cost, pump_cost, anchor_ns;
    unsigned next_frame, head, write, ready;
    /* Vblank on which each queued frame is meant to appear. */
    uint32_t target[MAX_SLOTS];
    int ended, audio_done;
} movie_t;

/* Decodes one frame and converts it into the next free VRAM slot, stamped
 * with the vblank where its time falls on the audio clock. */
static void movie_decode(movie_t *m) {
    playback_stats_t *stats = &m->stats;
    uint64_t t0 = nanos(), t1, t2;
    plm_frame_t *frame = media_video(m->media);
    int64_t target;
    vblank_t vb;

    t1 = nanos();
    if(frame == NULL) {
        m->ended = 1;
        return;
    }
    stats->decode_ns += t1 - t0;
    if(t1 - t0 > stats->decode_max_ns)
        stats->decode_max_ns = t1 - t0;
    ++stats->decoded;
    m->iv.decode_ns += t1 - t0;
    if(t1 - t0 > m->iv.decode_max_ns)
        m->iv.decode_max_ns = t1 - t0;
    ++m->iv.decoded;
    upload_wait_ns = 0;
    vb = vblank_read();
    target = (int64_t)vb.count +
             movie_vblank_offset((int64_t)(m->anchor_ns + (uint64_t)m->next_frame * FRAME_NS) -
                                 (int64_t)vb.ns, vb.period);
    ++m->next_frame;
    if(m->ready == 0 && target + STALE_VBLANKS < (int64_t)vb.count) {
        ++stats->dropped;
        ++m->iv.dropped;
    } else {
        video_upload(frame, m->write);
        m->target[m->write] = (uint32_t)target;
        m->write = (m->write + 1) % slot_count;
        ++m->ready;
    }
    t2 = nanos();
    stats->upload_ns += t2 - t1;
    m->iv.wait_ns += upload_wait_ns;
    if(upload_wait_ns > m->iv.wait_max_ns)
        m->iv.wait_max_ns = upload_wait_ns;
    m->iv.xfer_ns += t2 - t1 - upload_wait_ns;
    m->video_cost = decay_peak(m->video_cost, t2 - t0);
}

static void movie_pump(movie_t *m) {
    uint64_t t0 = nanos(), cost;
    if(media_audio_pump(m->media) == 0)
        m->audio_done = 1;
    cost = nanos() - t0;
    m->stats.pump_ns += cost;
    ++m->stats.pump_count;
    m->pump_cost = decay_peak(m->pump_cost, cost);
}

static void movie_present(movie_t *m, const vblank_t *vb) {
    uint64_t t0 = nanos();
    video_present(m->head);
    m->stats.draw_ns += nanos() - t0;
    /* The intended refresh had already passed when the frame was sent. */
    if((int32_t)(vb->count - m->target[m->head]) >= 0) {
        ++m->stats.late;
        ++m->iv.late;
    }
    ++m->iv.presented;
    m->head = (m->head + 1) % slot_count;
    --m->ready;
    ++m->stats.presented;
}

#ifdef PLAYER_TRACE
#define INTERVAL_NS 2000000000ull

static void print_interval(movie_t *m, uint64_t now, uint64_t start, audio_worker_t *worker,
                           const audio_state_t *audio) {
    interval_t *iv = &m->iv;
    unsigned d = iv->decoded ? iv->decoded : 1;
    printf("player: t=%lu ms frame %u: dec %u pres %u late %u drop %u | decode avg %lu max %lu us"
           " | pvr wait avg %lu max %lu us, xfer avg %lu us | poll gap max %lu us"
           " | audio q min %lu, underrun %lu | disc stalls %u\n",
           (unsigned long)((now - start) / 1000000), m->next_frame, iv->decoded, iv->presented,
           iv->late, iv->dropped, (unsigned long)(iv->decode_ns / d / 1000),
           (unsigned long)(iv->decode_max_ns / 1000), (unsigned long)(iv->wait_ns / d / 1000),
           (unsigned long)(iv->wait_max_ns / 1000), (unsigned long)(iv->xfer_ns / d / 1000),
           (unsigned long)(worker ? worker->gap_max_us : 0), (unsigned long)iv->queue_min,
           (unsigned long)__atomic_load_n(&audio->underrun_frames, __ATOMIC_RELAXED),
           media_stalls(m->media));
    if(worker)
        worker->gap_max_us = 0;
    memset(iv, 0, sizeof(*iv));
    iv->start_ns = now;
    iv->queue_min = (size_t)-1;
}
#endif

static void print_stats(const movie_t *m, const char *path, uint64_t start, int result,
                        const vblank_t *vb) {
    const playback_stats_t *s = &m->stats;
    printf("player: %s: %u frames in %lu ms (result %d%s); presented %u, dropped %u, late %u\n",
           path, m->next_frame, (unsigned long)((nanos() - start) / 1000000), result,
           s->skipped ? ", skipped" : "", s->presented, s->dropped, s->late);
    printf("player: per frame: decode avg %lu max %lu us, upload avg %lu us, draw avg %lu us; "
           "pump avg %lu us x%lu, audio poll total %lu us\n",
           (unsigned long)(s->decode_ns / (s->decoded ? s->decoded : 1) / 1000),
           (unsigned long)(s->decode_max_ns / 1000),
           (unsigned long)(s->upload_ns / (s->decoded ? s->decoded : 1) / 1000),
           (unsigned long)(s->draw_ns / (s->presented ? s->presented : 1) / 1000),
           (unsigned long)(s->pump_ns / (s->pump_count ? s->pump_count : 1) / 1000),
           (unsigned long)s->pump_count, (unsigned long)(s->poll_ns / 1000));
    printf("player: refresh %lu us, disc stalls %u, audio underrun %lu frames\n",
           (unsigned long)(vb->period / 1000), media_stalls(m->media),
           (unsigned long)s->audio_underrun_frames);
    if(s->skipped)
        printf("player: skip seen %lu us after the button press\n",
               (unsigned long)s->skip_latency_us);
}

/* Frames are decoded ahead into VRAM during idle time and each one is sent
 * to the PVR on the refresh that matches the audio clock. Audio is pumped in
 * the same idle time, so the CD, the decoder and the AICA refill never
 * compete inside the window where a frame has to be presented. */
static int play_one(const char *path) {
    movie_t m;
    plm_frame_t *first;
    snd_stream_hnd_t stream;
    kthread_t *audio_thread = NULL;
    audio_worker_t audio_worker = {SND_STREAM_INVALID, 0, 0, 0, 0};
    audio_state_t audio_state;
    vblank_t vb;
    uint64_t opened, first_shown, start, last_poll, tail_start = 0;
    int result = 0;

    memset(&m, 0, sizeof(m));
    m.video_cost = VIDEO_COST_FIRST_NS;
    m.pump_cost = PUMP_COST_FIRST_NS;
    opened = nanos();
    printf("player: opening %s\n", path);
    m.media = media_open(path);
    if(m.media == NULL)
        return -1;
    first = media_video(m.media);
    if(first == NULL) {
        fprintf(stderr, "player: no video frames: %s\n", path);
        media_close(m.media);
        return -1;
    }
    /* Show original video immediately instead of black during audio prefill. */
    video_upload(first, 0);
    video_present(0);
    first_shown = nanos();
    media_audio_prefill(m.media);
    stream = snd_stream_alloc(audio_callback, 16384);
    if(stream == SND_STREAM_INVALID) {
        fprintf(stderr, "player: could not allocate audio stream\n");
        media_close(m.media);
        return -1;
    }
    __atomic_store_n(&audio_error, 0, __ATOMIC_RELEASE);
    audio_state.media = m.media;
    audio_state.underrun_frames = 0;
    snd_stream_set_userdata(stream, &audio_state);
    m.head = m.write = 1 % slot_count;
    m.next_frame = 1;
    m.stats.decoded = m.stats.presented = 1;
    snd_stream_start(stream, 44100, 1);
    start = last_poll = m.anchor_ns = nanos();
    m.iv.start_ns = start;
    m.iv.queue_min = (size_t)-1;
    audio_worker.stream = stream;
    {
        kthread_attr_t attr;
        memset(&attr, 0, sizeof(attr));
        attr.label = "movie-audio";
        /* Sleeps between polls, so it can preempt the decoder on every refill. */
        attr.prio = PRIO_DEFAULT - 1;
        audio_thread = thd_create_ex(&attr, audio_poll_worker, &audio_worker);
    }
    if(audio_thread == NULL)
        fprintf(stderr, "player: audio poll thread unavailable; using playback thread\n");
    printf("player: playback started after %lu ms (first frame %lu ms, %lu ms since boot)\n",
           (unsigned long)((start - opened) / 1000000),
           (unsigned long)((first_shown - opened) / 1000000),
           (unsigned long)(first_shown / 1000000));

    for(;;) {
        uint64_t now = nanos();
        int64_t slack = INT64_MAX, to_open = 0;
        size_t queued;
        int audio_low, audio_room, video_room, pump_fits, video_fits;

        if(input_handle == NULL)
            sample_input(&inline_previous);
        if(skip_requested(&m.stats.skip_latency_us)) {
            m.stats.skipped = 1;
            break;
        }
        if(audio_thread == NULL && now - last_poll >= AUDIO_POLL_NS) {
            int poll = snd_stream_poll(stream);
            last_poll = nanos();
            m.stats.poll_ns += last_poll - now;
            if(__atomic_load_n(&audio_error, __ATOMIC_ACQUIRE) || poll < 0) {
                fprintf(stderr, "player: audio streaming failed: %s\n", path);
                result = -1;
                break;
            }
        } else if(__atomic_load_n(&audio_error, __ATOMIC_ACQUIRE) ||
                  __atomic_load_n(&audio_worker.failed, __ATOMIC_ACQUIRE)) {
            fprintf(stderr, "player: audio streaming failed: %s\n", path);
            result = -1;
            break;
        }
        vb = vblank_read();
        if(m.ready > 0) {
            uint32_t target;
            int64_t target_ns;

            /* A frame is stale once the next one is due as well. */
            while(m.ready >= 2 &&
                  (int32_t)(m.target[(m.head + 1) % slot_count] - (vb.count + 1)) <= 0) {
                m.head = (m.head + 1) % slot_count;
                --m.ready;
                ++m.stats.dropped;
            }
            target = m.target[m.head];
            /* Without refresh interrupts the frame would wait forever. */
            if((int32_t)(vb.count + 1 - target) >= 0 ||
               (int64_t)(now - vb.ns) > 5 * vb.period) {
                movie_present(&m, &vb);
                continue;
            }
            target_ns = (int64_t)vb.ns + (int64_t)(int32_t)(target - vb.count) * vb.period;
            slack = target_ns - RENDER_MARGIN_NS - (int64_t)now;
            to_open = target_ns - vb.period - (int64_t)now;
        } else if(m.ended) {
            if(tail_start == 0)
                tail_start = now;
            else if(now - tail_start >= AUDIO_TAIL_NS)
                break;
        }
        queued = media_audio_queued(m.media);
        if(queued < m.iv.queue_min)
            m.iv.queue_min = queued;
#ifdef PLAYER_TRACE
        /* Serial output blocks the SH4, so the 2 s breakdown is opt-in. */
        if(now - m.iv.start_ns >= INTERVAL_NS)
            print_interval(&m, now, start, audio_thread ? &audio_worker : NULL, &audio_state);
#endif
        audio_low = !m.audio_done && queued < AUDIO_CRITICAL_FRAMES;
        audio_room = !m.audio_done && queued < AUDIO_QUEUE_TARGET;
        video_room = !m.ended && m.ready + 2 <= slot_count;
        pump_fits = (int64_t)m.pump_cost < slack;
        video_fits = (int64_t)m.video_cost < slack;
        if(audio_low && pump_fits)
            movie_pump(&m);
        else if(video_room && m.ready < 2 && video_fits)
            movie_decode(&m);
        else if(audio_room && pump_fits)
            movie_pump(&m);
        else if(video_room && video_fits)
            movie_decode(&m);
        else if(to_open > SLEEP_MIN_NS)
            thd_sleep(1);
        else
            thd_pass();
    }
    /* Silence and black first so a skip feels instant; the slower teardown
     * of the audio stream and the reader thread comes after. */
    if(audio_thread != NULL) {
        __atomic_store_n(&audio_worker.quit, 1, __ATOMIC_RELEASE);
        thd_join(audio_thread, NULL);
        m.stats.poll_ns = audio_worker.poll_ns;
    }
    m.stats.audio_underrun_frames =
        __atomic_load_n(&audio_state.underrun_frames, __ATOMIC_RELAXED);
    snd_stream_stop(stream);
    show_black();
    vb = vblank_read();
    print_stats(&m, path, start, result, &vb);
    snd_stream_destroy(stream);
    media_close(m.media);
    return result;
}

/* The PVR and the audio driver stay up for the whole sequence: restarting
 * them for every movie is what made the gaps between intros long. */
int play_movies(const char *const *paths, unsigned count) {
    unsigned i;
    int result = 0;

    if(count == 0)
        return 0;
    printf("player: init at %lu ms since boot\n", (unsigned long)timer_ms_gettime64());
    if(video_begin() != 0)
        return -1;
    if(aica_fw_init() < 0 || snd_stream_init_ex(2, 16384) != 0) {
        fprintf(stderr, "player: could not initialize audio\n");
        snd_stream_shutdown();
        aica_fw_shutdown();
        video_end();
        return -1;
    }
    skip_handled_seq = skip_seq;
    skip_have_last = 0;
    skip_all = 0;
    input_quit = 0;
    inline_previous = skip_held();
    {
        kthread_attr_t attr;
        memset(&attr, 0, sizeof(attr));
        attr.label = "movie-input";
        /* Ahead of the playback thread so a press is noticed on the next tick. */
        attr.prio = PRIO_DEFAULT / 2;
        input_handle = thd_create_ex(&attr, input_thread, NULL);
        if(input_handle == NULL)
            fprintf(stderr, "player: no input thread, polling from the playback loop\n");
    }
    for(i = 0; i < count && result == 0 && !skip_all; ++i) {
        show_black();
        result = play_one(paths[i]);
    }
    if(input_handle != NULL) {
        input_quit = 1;
        thd_join(input_handle, NULL);
        input_handle = NULL;
    }
    /* A skip button may still be held: it must not read as a new press. */
    (void)input_pressed();
    snd_stream_shutdown();
    aica_fw_shutdown();
    video_end();
    return result == 0 && skip_all ? 1 : result;
}
