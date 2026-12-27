#include <dc/video.h>
#include <dc/flashrom.h>
#include <kos/thread.h>
#include <kos/timer.h>

#include <stdio.h>

#include "dc_kcet_hal.h"
#include "elf_globals.h"
#include "player.h"
#include "ps2_ui.h"

static const char *const intros[] = {
    "/cd/MEDIA/MSLOGO.MPG", "/cd/MEDIA/ESLOGO.MPG", "/cd/MEDIA/AGE2.MPG"
};

static int show_intros(void) {
    if(play_movies(intros, 2) < 0) {
        fprintf(stderr, "intro: playback failed\n");
        return -1;
    }
    if(dc_decomp_screen("/cd/ALL_DATA.BIN", "/cd/AGE2.ELF",
                        DC_SCREEN_KONAMI) != DC_REQUEST_INTRO_FINISHED) {
        fprintf(stderr, "intro: original Konami screen did not complete\n");
        return -1;
    }
    if(play_movies(intros + 2, 1) < 0) {
        fprintf(stderr, "intro: AGE2 playback failed\n");
        return -1;
    }
    return 0;
}

static int run_request(int request) {
    printf("menu: request %d at %lu ms\n", request, (unsigned long)timer_ms_gettime64());
    if(request == DC_REQUEST_PLAY_SCENARIO)
        return dc_decomp_play_scenario("/cd/ALL_DATA.BIN", "/cd/AGE2.ELF");
    return 0;
}

static void report_video_mode(void) {
    if(vid_mode == NULL) {
        fprintf(stderr, "video: KallistiOS did not report the active mode\n");
        return;
    }
    if(vid_mode->width == 640 && vid_mode->height == 480 &&
       (vid_mode->flags & VID_INTERLACE) == 0) {
        printf("video: 640x480p progressive output active\n");
    } else if(vid_mode->width == 640 && vid_mode->height == 480) {
        printf("video: 640x480 interlaced; 480p requires a VGA cable\n");
    } else {
        printf("video: %ux%u output selected\n", vid_mode->width, vid_mode->height);
    }
}

static void report_display_aspect(void) {
    dc_display_viewport_t viewport = dc_display_viewport();
    printf("video: selected %s aspect, viewport %dx%d at %d,%d\n",
           dc_display_get_aspect() == DC_ASPECT_16_9 ? "16:9" : "4:3",
           viewport.width, viewport.height, viewport.x, viewport.y);
}

int main(void) {
#ifdef AOE2DC_LIVE_AUTOTEST
    dc_screen_t screen = DC_SCREEN_TUTORIAL;
#else
    dc_screen_t screen = DC_SCREEN_MAIN;
#endif
    printf("boot: main at %lu ms\n", (unsigned long)timer_ms_gettime64());
    vid_set_mode(DM_640x480, PM_RGB565);
    report_video_mode();
    vid_clear(0, 0, 0);
    if(elf_globals_load("/cd/AGE2.ELF") != 0) {
        fprintf(stderr, "boot: cannot read original data from /cd/AGE2.ELF\n");
        return 1;
    }
#if !defined(AOE2DC_AUTOTEST) && !defined(AOE2DC_LIVE_AUTOTEST)
    flashrom_syscfg_t config;
    int language = 0;
    if(flashrom_get_syscfg(&config) == 0) {
        switch(config.language) {
            case FLASHROM_LANG_FRENCH: language = 1; break;
            case FLASHROM_LANG_GERMAN: language = 2; break;
            case FLASHROM_LANG_ITALIAN: language = 3; break;
            case FLASHROM_LANG_SPANISH: language = 4; break;
            default: break;
        }
    } else {
        fprintf(stderr, "boot: cannot read BIOS language; using English initially\n");
    }
    if(ps2_ui_load("/cd/AGE2.ELF") < 0 ||
       ps2_ui_load_language_menu("/cd/LANG/BOOT.ELF") < 0) {
        fprintf(stderr, "boot: cannot load original language resources\n");
        return 1;
    }
    if(ps2_ui_select_language("/cd/LANG", language) < 0) {
        fprintf(stderr, "boot: cannot load BIOS-selected language\n");
        return 1;
    }
    if(dc_decomp_screen("/cd/ALL_DATA.BIN", "/cd/AGE2.ELF",
                        DC_SCREEN_LANGUAGE) != DC_REQUEST_LANGUAGE_SELECTED) {
        fprintf(stderr, "boot: original language selection did not complete\n");
        return 1;
    }
    if(dc_decomp_screen("/cd/ALL_DATA.BIN", "/cd/AGE2.ELF",
                        DC_SCREEN_ASPECT) != DC_REQUEST_ASPECT_SELECTED) {
        fprintf(stderr, "boot: display aspect selection did not complete\n");
        return 1;
    }
    report_display_aspect();
    if(show_intros() < 0)
        return 1;
    screen = DC_SCREEN_TITLE;
#endif
    for(;;) {
        int r = dc_decomp_screen("/cd/ALL_DATA.BIN", "/cd/AGE2.ELF", screen);
        if(r < 0) {
            fprintf(stderr, "menu: cannot load original menus (AGE2.ELF / ALL_DATA.BIN)\n");
            return 1;
        }
        if(r == 0)
            break;
        vid_set_mode(DM_640x480, PM_RGB565);
        int play_result = run_request(r);
        if(play_result < 0)
            fprintf(stderr, "menu: scenario failed; returning after error acknowledgment\n");
#ifdef AOE2DC_LIVE_AUTOTEST
        if(r == DC_REQUEST_PLAY_SCENARIO) {
            printf("LIVE_AUTOTEST: finished %s\n",
                   play_result < 0 ? "with error" : "clean exit");
            fflush(stdout);
            for(;;)
                thd_sleep(1000);
        }
#endif
        screen = dc_decomp_return_screen();
    }
    return 0;
}
