#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "movie_clock.h"

#define FRAME_NS 40000000
#define FRAMES 2655

static void check(int condition, const char *message) {
    if(!condition) {
        fprintf(stderr, "movie_clock_test: %s\n", message);
        exit(1);
    }
}

/* Vblank on which each frame of a 25 fps movie is shown when the screen
 * refreshes every `period_ns`, with frame 0 on vblank 0. */
static void cadence(int64_t period_ns, int64_t *vblank) {
    int n;
    for(n = 0; n < FRAMES; ++n)
        vblank[n] = movie_vblank_offset((int64_t)n * FRAME_NS, period_ns);
}

static void check_cadence(int64_t period_ns, int64_t min_hold, int64_t max_hold,
                          const char *name) {
    static int64_t vblank[FRAMES];
    int64_t shortest = 1000, longest = 0;
    int n;

    cadence(period_ns, vblank);
    for(n = 1; n < FRAMES; ++n) {
        int64_t hold = vblank[n] - vblank[n - 1];
        if(hold < shortest)
            shortest = hold;
        if(hold > longest)
            longest = hold;
    }
    printf("movie_clock_test: %s frames are held %lld..%lld vblanks\n",
           name, (long long)shortest, (long long)longest);
    check(shortest == min_hold && longest == max_hold, name);
}

int main(void) {
    int64_t p5994 = 16683333;
    int i;

    /* 25 fps cannot divide 60 Hz evenly: frames alternate 2 and 3 vblanks, but
     * never 1 or 4, and the average still tracks the movie speed. */
    check_cadence(p5994, 2, 3, "59.94 Hz");
    check_cadence(16666667, 2, 3, "60 Hz");
    /* 50 Hz is exact, so every frame is held for the same time. */
    check_cadence(20000000, 2, 2, "50 Hz");
    check(movie_vblank_offset((int64_t)FRAMES * FRAME_NS, p5994) ==
          (int64_t)((double)FRAMES * FRAME_NS / p5994 + 0.5), "long movie keeps its speed");

    check(movie_vblank_offset(0, p5994) == 0, "zero offset");
    check(movie_vblank_offset(p5994 / 2 - 1, p5994) == 0, "just under half rounds down");
    check(movie_vblank_offset(p5994 / 2 + 1, p5994) == 1, "just over half rounds up");
    check(movie_vblank_offset(-p5994 / 2 + 1, p5994) == 0, "late by under half");
    check(movie_vblank_offset(-p5994 / 2 - 1, p5994) == -1, "late by over half");
    check(movie_vblank_offset(-3 * p5994, p5994) == -3, "late by whole periods");
    check(movie_vblank_offset(100, 0) == 0, "invalid period is ignored");
    check(movie_vblank_offset(100, -1) == 0, "negative period is ignored");
    check(movie_vblank_offset(INT64_MAX, 1) == INT64_MAX,
          "maximum positive offset does not overflow");
    check(movie_vblank_offset(INT64_MIN, 1) == INT64_MIN,
          "maximum negative offset does not overflow");
    check(movie_vblank_offset(INT64_MAX, INT64_MAX) == 1,
          "maximum period and offset");
    check(movie_vblank_offset(INT64_MIN, INT64_MAX) == -1,
          "minimum offset with maximum period");
    check(movie_vblank_offset(INT64_MAX, 3) == INT64_MAX / 3,
          "positive extreme rounds without overflow");
    check(movie_vblank_offset(INT64_MIN, 3) == INT64_MIN / 3 - 1,
          "negative extreme rounds without overflow");
    /* Rounding must be symmetric around zero apart from the tie. */
    for(i = 1; i < 1000; ++i) {
        int64_t delta = (int64_t)i * 37000;
        int64_t pos = movie_vblank_offset(delta, p5994);
        int64_t neg = movie_vblank_offset(-delta, p5994);
        check(pos == -neg || pos == -neg + 1, "symmetric rounding");
    }

    check(movie_period_ns(10, 1000, 14, 5000, 777) == 777, "too few samples use the fallback");
    check(movie_period_ns(10, 1000, 10 + 600, 1000 + 600 * (uint64_t)p5994, 777) == p5994,
          "period is measured from timestamps");
    check(movie_period_ns(0xfffffff8u, 1000, 0x10u, 1000 + 24 * (uint64_t)p5994, 777) == p5994,
          "vblank counter wraps");
    check(movie_period_ns(5, 9000, 50, 9000, 777) == 777, "non-increasing time uses the fallback");

    /* BOOT 140CE0, 140DF0: only START on the pad leaves for the title */
    check(movie_skip(0, 0, 0, 0, 0) == MOVIE_SKIP_NONE, "nothing pressed");
    check(movie_skip(0, 1, 0, 0, 0) == MOVIE_SKIP_ONE && movie_skip(0, 0, 1, 0, 0) == MOVIE_SKIP_ONE &&
          movie_skip(0, 0, 0, 1, 0) == MOVIE_SKIP_ONE && movie_skip(0, 0, 0, 0, 1) == MOVIE_SKIP_ONE,
          "cross, circle, keys and click end one movie");
    check(movie_skip(1, 1, 0, 0, 0) == MOVIE_SKIP_ALL, "START ends them all");

    printf("movie_clock_test: ok\n");
    return 0;
}
