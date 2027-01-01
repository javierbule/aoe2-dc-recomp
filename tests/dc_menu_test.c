#include "../src/dc_kcet_hal.h"
#include "../src/dc_video.h"
#include "../src/ps2_random.h"
#include "../src/ps2_sprite.h"
#include "../src/ps2_ui.h"
#include "../src/ps2_multimedia.h"

#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

static void check_original_random(void) {
    static const int expected[] = {1103527590, 377401575, 662824084, 1147902781};
    int host_value;
    assert(ps2_func_119868() == expected[0]); /* as it starts, without a seed */
    ps2_func_119858(1);
    for(unsigned i = 0; i < sizeof(expected) / sizeof(expected[0]); ++i)
        assert(ps2_func_119868() == expected[i]);
    srand(17);
    host_value = rand();
    srand(17);
    ps2_func_119858(1);
    assert(ps2_func_119868() == expected[0]);
    assert(rand() == host_value); /* the one of the library is another */
    ps2_func_119858(1);
    assert(ps2_func_1AAB30() == (expected[0] & 0x7FFF));
    assert(ps2_func_119868() == expected[1]);
    {
        ps2_graphic_t graphic = {.frames = 10, .flags = 4};
        ps2_animated_sprite_t sprite = {0};
        ps2_func_119858(1);
        assert(ps2_func_183780(&sprite, &graphic) == 1 && sprite.base.frame == 9);
        assert(ps2_func_119868() == expected[1]); /* and sprites share the stream */
    }
}

static void check_live_options(void) {
    dc_options_t original = *dc_options_get();
    dc_options_t changed = {0, 49, 0, DC_OPTIONS_SCROLL_INITIAL, 0};
    assert(dc_options_apply(&changed) == 0);
    assert(memcmp(dc_options_get(), &changed, sizeof changed) == 0);
    changed.music_volume = DC_OPTIONS_VOLUME_POSITIONS;
    assert(dc_options_apply(&changed) == 0); /* Native new-player attenuation 0. */
    changed.music_volume = DC_OPTIONS_VOLUME_POSITIONS + 1;
    assert(dc_options_apply(&changed) == -1);
    assert(dc_options_get()->music_volume == 50);
    changed.music_volume = 49;
    changed.scroll_speed = DC_OPTIONS_SCROLL_INITIAL + 1;
    assert(dc_options_apply(&changed) == -1);
    assert(dc_options_get()->scroll_speed == DC_OPTIONS_SCROLL_INITIAL);
    assert(dc_options_apply(NULL) == -1);
    assert(dc_options_apply(&original) == 0);
}

static void check_black_text(const char *elf) {
    uint16_t pixels[32 * 32];
    ps2_surface_t surface = {pixels, 32, 32, 32};
    assert(ps2_ui_load(elf) == 0);
    memset(pixels, 0xFF, sizeof pixels);
    ps2_ui_draw_black_text(&surface, 4, 0, 0, "A");
    /* Original glyph A: ink, 96/128 edge and transparent outline. */
    assert(pixels[4 * 32 + 7] == 0);
    assert(pixels[3 * 32 + 6] == 0x39E7);
    assert(pixels[1 * 32 + 6] == 0xFFFF);
    for(unsigned i = 0; i < sizeof pixels / sizeof pixels[0]; ++i)
        pixels[i] = 0x001F;
    ps2_ui_draw_black_text(&surface, 4, 0, 0, "A");
    assert(pixels[4 * 32 + 7] == 0);
    assert(pixels[3 * 32 + 6] == 0x0007);
    assert(pixels[1 * 32 + 6] == 0x001F);
    memset(pixels, 0xFF, sizeof pixels);
    assert(ps2_ui_draw_black_text_box(&surface, 4, 0, 0, 32, 16, "A",
                                      PS2_ALIGN_LEFT, 0, 0) == 1);
    assert(pixels[4 * 32 + 7] == 0);
    assert(pixels[3 * 32 + 6] == 0x39E7);
    assert(pixels[1 * 32 + 6] == 0xFFFF);
    memset(pixels, 0xFF, sizeof pixels);
    assert(ps2_ui_draw_native_text_box(&surface, 4, 0, 0, 32, 16, "A",
                                       PS2_ALIGN_LEFT, 0x0000F2) == 1);
    assert(pixels[4 * 32 + 7] == 0xF000);
    assert(pixels[3 * 32 + 6] == 0xA000);
    assert(pixels[1 * 32 + 6] == 0x41E7);
    ps2_ui_unload();
}

static void check_multimedia_state(void) {
    ps2_multimedia_event_t events[] = {
        {.kind = PS2_MULT_TEXT, .start = 100, .duration = 5000},
        {.kind = PS2_MULT_TEXT, .start = 500, .duration = 2000},
        {.kind = PS2_MULT_SOUND, .start = 0}
    };
    ps2_multimedia_t scene = {.events = events, .count = 3, .end = 6000};
    assert(ps2_multimedia_update(&scene, 99) == 0);
    assert(!ps2_multimedia_visible(&events[0]));
    assert(ps2_multimedia_update(&scene, 100) == 0);
    assert(ps2_multimedia_visible(&events[0]) && events[0].fade == 0);
    ps2_multimedia_presented(&events[0]);
    assert(ps2_multimedia_update(&scene, 140) == 0 && events[0].fade == 11);
    assert(ps2_multimedia_advance(&scene, 1099) == 1099);
    assert(ps2_multimedia_advance(&scene, 1500) == 2500);
    assert(ps2_multimedia_update(&scene, 6000) == 0);
    assert(ps2_multimedia_update(&scene, 6001) == 1);
}

static void check_display_aspect(void) {
    dc_display_viewport_t viewport;
    assert(dc_display_set_aspect(DC_ASPECT_4_3) == 0);
    viewport = dc_display_viewport();
    assert(viewport.x == 0 && viewport.width == 640);
    assert(viewport.y == 16 && viewport.height == 448);
    assert(dc_display_set_aspect(DC_ASPECT_16_9) == 0);
    viewport = dc_display_viewport();
    assert(viewport.x == 63 && viewport.width == 514);
    assert(viewport.y == 60 && viewport.height == 360);
    assert(dc_display_get_aspect() == DC_ASPECT_16_9);
    assert(dc_display_set_aspect((dc_display_aspect_t)2) < 0);
    assert(dc_display_get_aspect() == DC_ASPECT_16_9);
    assert(dc_display_set_aspect(DC_ASPECT_4_3) == 0);
}

static void check_video_modes(void) {
    static const int vga[DC_VIDEO_COUNT] = {1, 1, 0, 0};
    /* x, y, width and height of the picture in 4:3 and in 16:9 */
    static const int places[DC_VIDEO_COUNT][8] = {
        {0, 16, 640, 448, 63, 60, 514, 360}, {0, 0, 640, 480, 0, 60, 640, 360},
        {0, 16, 640, 448, 63, 60, 514, 360}, {0, 0, 640, 512, 63, 64, 514, 384}};
    dc_options_t options = *dc_options_get();
    dc_video_ask_t ask = {0};
    assert(dc_video_mode() == DC_VIDEO_NORMAL && options.video == DC_VIDEO_NORMAL);
    for(int mode = 0; mode < DC_VIDEO_COUNT; ++mode) {
        assert(dc_video_allowed(mode, 0) && dc_video_allowed(mode, 1) == vga[mode]);
        assert(dc_video_usable(mode, 1) == (vga[mode] ? mode : DC_VIDEO_NORMAL));
        for(int cable = 0; cable < 2; ++cable)
            if(dc_video_allowed(mode, cable))
                assert(dc_video_step(dc_video_step(mode, 1, cable), -1, cable) == mode);
        options.video = mode;
        assert(dc_options_apply(&options) == 0 && dc_video_mode() == mode);
        for(int wide = 0; wide < 2; ++wide) {
            const int *p = places[mode] + wide * 4;
            dc_display_viewport_t v;
            assert(dc_display_set_aspect(wide ? DC_ASPECT_16_9 : DC_ASPECT_4_3) == 0);
            v = dc_display_viewport();
            assert(v.x == p[0] && v.y == p[1] && v.width == p[2] && v.height == p[3]);
            assert(dc_display_scaled() == (p[2] != 640 || p[3] != 448));
        }
        assert(dc_display_set_aspect(DC_ASPECT_4_3) == 0);
        for(int language = 0; language < 5; ++language)
            assert(dc_video_text(DC_VIDEO_TEXT_MODES + mode, language)[0] != '\0');
        assert(strstr(dc_video_size(mode, 0), mode == DC_VIDEO_PAL ? "512i 50" : "480i 60") != NULL);
        assert(!dc_video_allowed(mode, 1) || strstr(dc_video_size(mode, 1), "480p 60") != NULL);
    }
    assert(!dc_video_allowed(-1, 0) && !dc_video_allowed(DC_VIDEO_COUNT, 0));
    assert(dc_video_usable(200, 0) == DC_VIDEO_NORMAL); /* a mode of a later version */
    assert(dc_video_step(DC_VIDEO_PAL, 1, 1) == DC_VIDEO_FULL);
    options.video = DC_VIDEO_COUNT;
    assert(dc_options_apply(&options) == -1 && dc_video_mode() == DC_VIDEO_PAL);
    options.video = DC_VIDEO_NORMAL;
    assert(dc_options_apply(&options) == 0);

    dc_video_ask_open(&ask, DC_VIDEO_FULL, 0xFFFFFF00u); /* and the clock goes round */
    assert(ask.active && ask.before == DC_VIDEO_FULL && ask.selected == 1);
    assert(dc_video_ask_left(&ask, 0xFFFFFF00u) == 10);
    assert(dc_video_ask_left(&ask, 0xFFFFFF00u + 1u) == 10);
    assert(dc_video_ask_left(&ask, 0xFFFFFF00u + 9001u) == 1);
    assert(dc_video_ask_left(&ask, 0xFFFFFF00u + 9999u) == 1);
    assert(dc_video_ask_left(&ask, 0xFFFFFF00u + 10000u) == 0);
}

int main(int argc, char **argv) {
    check_display_aspect();
    check_video_modes();
    if(argc < 2) {
        puts("dc_menu_test: skipped (no ALL_DATA.BIN arg)");
        return 0;
    }
    assert(argc > 2);
    check_original_random();
    check_live_options();
    check_black_text(argv[2]);
    check_multimedia_state();
    assert(dc_menu_verify_screens(argv[1], argv[2]) == 0);
    puts("dc_menu_test passed");
    return 0;
}
