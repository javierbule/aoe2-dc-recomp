#ifndef AOE2DC_MOVIE_CLOCK_H
#define AOE2DC_MOVIE_CLOCK_H

#include <stdint.h>

/* Whole display periods closest to `delta_ns` (halves round up). Used to pick
 * the vblank at which a movie frame should become visible, so frames change
 * on a refresh boundary instead of wherever the timer happens to fall. */
int64_t movie_vblank_offset(int64_t delta_ns, int64_t period_ns);

/* Display period from two vblank timestamps. Returns `fallback_ns` until the
 * samples are far enough apart for the measurement to be trustworthy. */
int64_t movie_period_ns(uint32_t first_count, uint64_t first_ns,
                        uint32_t count, uint64_t ns, int64_t fallback_ns);

/* What a press does to the intros. BOOT 140CE0: the cross, the circle, Enter,
 * Space, Esc and a click end the movie on the screen (mask 860); BOOT 140DF0
 * and 140910: START on the pad (800) goes to the title from any of them. */
typedef enum { MOVIE_SKIP_NONE, MOVIE_SKIP_ONE, MOVIE_SKIP_ALL } movie_skip_t;
movie_skip_t movie_skip(int start, int confirm, int cancel, int key, int click);

#endif
