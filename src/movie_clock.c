#include "movie_clock.h"

/* Fewer vblanks than this and an interrupt latency spike skews the average. */
#define MIN_PERIOD_SAMPLES 8u

int64_t movie_vblank_offset(int64_t delta_ns, int64_t period_ns) {
    int64_t whole, remainder;
    if(period_ns <= 0)
        return 0;
    whole = delta_ns / period_ns;
    remainder = delta_ns % period_ns;
    /* Round to nearest, with exact halves toward +infinity, without adding
     * half a period to delta_ns (which can overflow at the signed limits). */
    if(remainder >= 0) {
        if(remainder >= period_ns - period_ns / 2)
            ++whole;
    } else if(remainder < -(period_ns / 2)) {
        --whole;
    }
    return whole;
}

int64_t movie_period_ns(uint32_t first_count, uint64_t first_ns,
                        uint32_t count, uint64_t ns, int64_t fallback_ns) {
    uint32_t vblanks = count - first_count;
    if(vblanks < MIN_PERIOD_SAMPLES || ns <= first_ns)
        return fallback_ns;
    return (int64_t)((ns - first_ns) / vblanks);
}

movie_skip_t movie_skip(int start, int confirm, int cancel, int key, int click) {
    if(start)
        return MOVIE_SKIP_ALL;
    return confirm || cancel || key || click ? MOVIE_SKIP_ONE : MOVIE_SKIP_NONE;
}
