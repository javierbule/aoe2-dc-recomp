#include <dc/video.h>
#include <kos/thread.h>
#include <kos/timer.h>

#include <stdio.h>

#include "dc_kcet_hal.h"
#include "elf_globals.h"
#include "player.h"

/* Boot logos exactly as the PS2 disc plays them. */
static const char *const intros[] = {
    "/cd/MEDIA/MSLOGO.MPG", "/cd/MEDIA/ESLOGO.MPG", "/cd/MEDIA/AGE2.MPG"
};

static void show_intros(void) {
    if(play_movies(intros, sizeof(intros) / sizeof(intros[0])) < 0)
        fprintf(stderr, "intro: playback failed\n");
}

static void run_request(int request) {
    printf("menu: request %d at %lu ms\n", request, (unsigned long)timer_ms_gettime64());
    if(request == DC_REQUEST_PLAY_SCENARIO)
        dc_decomp_play_scenario("/cd/ALL_DATA.BIN", "/cd/AGE2.ELF");
}

int main(void) {
#ifdef AOE2DC_LIVE_AUTOTEST
    dc_screen_t screen = DC_SCREEN_TUTORIAL;
#else
    dc_screen_t screen = DC_SCREEN_MAIN;
#endif
    printf("boot: main at %lu ms\n", (unsigned long)timer_ms_gettime64());
    vid_set_mode(DM_640x480, PM_RGB565);
    vid_clear(0, 0, 0);
    if(elf_globals_load("/cd/AGE2.ELF") != 0) {
        fprintf(stderr, "boot: cannot read original data from /cd/AGE2.ELF\n");
        return 1;
    }
#if !defined(AOE2DC_AUTOTEST) && !defined(AOE2DC_LIVE_AUTOTEST)
    show_intros();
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
        run_request(r);
#ifdef AOE2DC_LIVE_AUTOTEST
        if(r == DC_REQUEST_PLAY_SCENARIO) {
            printf("LIVE_AUTOTEST: finished clean exit\n");
            fflush(stdout);
            for(;;)
                thd_sleep(1000);
        }
#endif
        screen = DC_SCREEN_MAIN;
    }
    return 0;
}
