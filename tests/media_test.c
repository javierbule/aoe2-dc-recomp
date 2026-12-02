#include "../src/media.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    unsigned frames, nonzero_audio, nonblack_video;
    size_t audio_frames;
    uint32_t audio_hash;
} movie_stats_t;

static void hash_pcm(movie_stats_t *stats, const int16_t *pcm, size_t samples) {
    size_t i;
    for(i = 0; i < samples * 2; ++i) {
        stats->audio_hash = (stats->audio_hash ^ (uint16_t)pcm[i]) * 16777619u;
        if(pcm[i] != 0)
            ++stats->nonzero_audio;
    }
    stats->audio_frames += samples;
}

/* `pump` decodes audio ahead into the queue the way the player does while it
 * waits for the next video frame; the PCM stream must not change. */
static movie_stats_t play(const char *path, int pump) {
    media_t *media = media_open(path);
    plm_frame_t *frame;
    int16_t pcm[8192];
    movie_stats_t stats = {0, 0, 0, 0, 2166136261u};
    double previous_time = -1;

    assert(media != NULL);
    /* Match AICA's two initial prefills before playback starts. */
    hash_pcm(&stats, pcm, media_audio(media, pcm, 4096));
    hash_pcm(&stats, pcm, media_audio(media, pcm, 4096));
    while((frame = media_video(media)) != NULL) {
        size_t before;
        assert(frame->width == 320 && frame->height == 240);
        assert(frame->time > previous_time);
        previous_time = frame->time;
        if(frame->y.data[120 * frame->y.width + 160] > 24)
            ++stats.nonblack_video;
        ++stats.frames;
        if(pump) {
            while(media_audio_queued(media) < 4096 && media_audio_pump(media) != 0)
                ;
            assert(media_audio_queued(media) <= MEDIA_AUDIO_QUEUE_FRAMES);
        }
        before = media_audio_queued(media);
        hash_pcm(&stats, pcm, media_audio(media, pcm, 1764));
        assert(!pump || before >= 1764 || media_audio_queued(media) == 0);
    }
    for(;;) {
        size_t samples = media_audio(media, pcm, 4096);
        hash_pcm(&stats, pcm, samples);
        if(samples == 0)
            break;
    }
    media_close(media);
    return stats;
}

static movie_stats_t play_streamed(const char *path) {
    media_t *media = media_open(path);
    plm_frame_t *frame;
    int16_t pcm[8192];
    movie_stats_t stats = {0, 0, 0, 0, 2166136261u};
    double previous_time = -1;

    assert(media != NULL);
    media_audio_prefill(media);
    for(unsigned i = 0; i < 2; ++i) {
        size_t underrun;
        size_t got = media_audio_stream_read(media, pcm, 4096, &underrun);
        assert(got == 4096 && underrun == 0);
        hash_pcm(&stats, pcm, got);
    }
    assert(media_audio_queued(media) >= 4096);
    while((frame = media_video(media)) != NULL) {
        size_t underrun, got;
        assert(frame->time > previous_time);
        previous_time = frame->time;
        ++stats.frames;
        while(media_audio_queued(media) < 4096 && media_audio_pump(media) != 0)
            ;
        got = media_audio_stream_read(media, pcm, 1764, &underrun);
        assert(underrun == 0);
        hash_pcm(&stats, pcm, got);
    }
    for(;;) {
        size_t underrun, got;
        size_t pumped = 0;
        while(media_audio_queued(media) < 4096 &&
              (pumped = media_audio_pump(media)) != 0)
            ;
        if(media_audio_queued(media) == 0 && pumped == 0)
            break;
        got = media_audio_stream_read(media, pcm, 4096, &underrun);
        assert(underrun == 0);
        hash_pcm(&stats, pcm, got);
    }
    media_close(media);
    return stats;
}

static void check_stream_underflow(const char *path) {
    media_t *media = media_open(path);
    int16_t pcm[2];
    size_t underrun = 0;

    assert(media != NULL);
    assert(media_audio_stream_read(media, pcm, 1, &underrun) == 0);
    assert(underrun == 1);
    media_close(media);
}

int main(int argc, char **argv) {
    movie_stats_t direct, pumped, streamed;

    if(argc != 3) {
        fprintf(stderr, "Usage: %s movie.MPG expected-frame-count\n", argv[0]);
        return EXIT_FAILURE;
    }
    direct = play(argv[1], 0);
    pumped = play(argv[1], 1);
    streamed = play_streamed(argv[1]);
    check_stream_underflow(argv[1]);
    assert(direct.frames == (unsigned)strtoul(argv[2], NULL, 10));
    assert(direct.nonblack_video > 0 && direct.nonzero_audio > 0);
    assert(fabs((double)direct.audio_frames / 44100 - (double)direct.frames / 25) < 0.15);
    assert(pumped.frames == direct.frames);
    assert(pumped.audio_frames == direct.audio_frames);
    assert(pumped.audio_hash == direct.audio_hash);
    assert(streamed.frames == direct.frames);
    assert(streamed.audio_frames == direct.audio_frames);
    assert(streamed.audio_hash == direct.audio_hash);
    printf("%s: %u frames, %.3fs video, %.3fs audio, nonzero sound: %u\n",
           argv[1], direct.frames, (double)direct.frames / 25,
           (double)direct.audio_frames / 44100, direct.nonzero_audio);
    return EXIT_SUCCESS;
}
