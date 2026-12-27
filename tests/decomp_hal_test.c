#include "../src/dc_kcet_hal.h"
#include "../src/decomp_manifest_info.h"
#include "../src/elf_globals.h"
#include "../src/ps2_sprite.h"
#include "../src/ps2_ui.h"
#include "../src/ps2_multimedia.h"
#include "../third_party/age-of-empires-2-decomp/include/tribe_app.h"
#include "../third_party/age-of-empires-2-decomp/include/screen_manager.h"

#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

extern void func_119858(unsigned int seed);
extern void func_00119858(unsigned int seed);
extern int func_119868(void);
extern int func_00119868(void);
extern void func_1AAB70(unsigned int seed);
extern void func_001AAB70(unsigned int seed);
extern int func_1AAB30(void);
extern int func_001AAB30(void);

static void check_original_random(void) {
    static const int expected[] = {1103527590, 377401575, 662824084, 1147902781};
    int host_value;
    assert(func_119868() == expected[0]);
    func_00119858(1);
    for(unsigned i = 0; i < sizeof(expected) / sizeof(expected[0]); ++i)
        assert((i & 1 ? func_00119868() : func_119868()) == expected[i]);
    srand(17);
    host_value = rand();
    srand(17);
    func_119858(1);
    assert(func_119868() == expected[0]);
    assert(rand() == host_value);
    func_1AAB70(1);
    assert(func_1AAB30() == (expected[0] & 0x7FFF));
    assert(func_00119868() == expected[1]);
    func_001AAB70(1);
    assert(func_001AAB30() == (expected[0] & 0x7FFF));
    assert(func_119868() == expected[1]);
    {
        ps2_graphic_t graphic = {.frames = 10, .flags = 4};
        ps2_animated_sprite_t sprite = {0};
        func_119858(1);
        assert(ps2_func_183780(&sprite, &graphic) == 1 && sprite.base.frame == 9);
        assert(func_119868() == expected[1]); /* HAL and sprites share the stream. */
    }
}

static void check_unported_entry_points(void) {
    _Alignas(void *) unsigned char app[TRIBE_APP_SIZE];
    memset(app, 0xA5, sizeof(app));
    assert(func_2F61F0(app, NULL, 0) == NULL);
    assert(app[0] == 0xA5 && app[0x1430] == 0xA5);
    memset(app, 0, sizeof(app));
    assert(func_002FC350(app) == 0);
    assert(func_002F8EA0(app) == 0);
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

int main(int argc, char **argv) {
    dc_decomp_stats_t st;
    int rc;
    check_display_aspect();
    if(argc < 2) {
        puts("decomp_hal_test: skipped (no ALL_DATA.BIN arg)");
        return 0;
    }
    assert(argc > 2 && elf_globals_load(argv[2]) == 0);
    check_original_random();
    check_unported_entry_points();
    check_live_options();
    check_black_text(argv[2]);
    check_multimedia_state();
    assert(dc_decomp_verify_screens(argv[1], argv[2]) == 0);
    rc = dc_decomp_run(argv[1], 10u, &st);
    if (rc != 0)
        fprintf(stderr,
                "decomp_hal_test: integration failed (drs=%d resources=%d "
                "hud=%d math=%d font=%d zone=%d unit=%d ai=%d trade=%d "
                "abi=%d slp=%d input=%d)\n",
                st.drs_valid, st.resources_loaded, st.hud_rendered,
                st.math_ok, st.font_ok, st.zone_ok, st.unit_ok, st.ai_ok,
                st.trade_ok, st.abi_ok, st.slp_ok, st.input_ok);
    assert(rc == 0);
    assert(st.drs_valid == 1);
    assert(st.resources_loaded == 1);
    assert(st.hud_rendered == 1);
    assert(st.math_ok == 1);
    assert(st.font_ok == 1);
    assert(st.zone_ok == 1);
    assert(st.unit_ok == 1);
    assert(st.ai_ok == 1);
    assert(st.trade_ok == 1);
    assert(st.abi_ok == 1);
    assert(st.slp_ok == 1);
    assert(st.input_ok == 1);
    assert(AOE2DC_DECOMP_UNIT_COUNT >= 500u);
    assert(st.units_linked == AOE2DC_DECOMP_UNIT_COUNT);
    assert(st.frames_pumped == 10u);
    assert(st.nonzero_pixels > 200000u);
    assert(strcmp(st.age_str, "Dark Age") == 0);
    assert(strcmp(st.pop_str, "4/5") == 0);
    (void)argc;
    printf("decomp_hal_test: OK (10 PS2 backgrounds, 128 background reuses each, %u source files linked, selected abi/slp/input tests OK, frames=%u, pixels=%u)\n",
           st.units_linked, st.frames_pumped, st.nonzero_pixels);
    return 0;
}
