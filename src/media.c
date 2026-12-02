#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __DREAMCAST__
#include <kos/mutex.h>
#endif

#define PL_MPEG_IMPLEMENTATION
#include "media.h"

struct media {
    plm_t *decoder;
    media_reader_t *reader;
    plm_samples_t *samples;
    size_t sample_offset;
    /* PCM decoded ahead of the AICA so audio never competes with a video frame. */
    int16_t *queue;
    size_t queue_head, queue_count;
    int audio_eof;
#ifdef __DREAMCAST__
    mutex_t audio_lock;
#endif
};

#ifdef __DREAMCAST__
#define AUDIO_LOCK(media) mutex_lock(&(media)->audio_lock)
#define AUDIO_UNLOCK(media) mutex_unlock(&(media)->audio_lock)
#else
#define AUDIO_LOCK(media) ((void)0)
#define AUDIO_UNLOCK(media) ((void)0)
#endif

/* Feeds pl_mpeg from the read-ahead ring, filling the whole demux buffer like
 * the stock file loader so no packet is ever split across two loads. */
static void load_from_reader(plm_buffer_t *buffer, void *user) {
    media_t *media = user;
    size_t room, got;

    plm_buffer_discard_read_bytes(buffer);
    room = buffer->capacity - buffer->length;
    got = media_reader_read(media->reader, buffer->bytes + buffer->length, room);
    buffer->length += got;
    if(got == 0)
        buffer->has_ended = TRUE;
}

static plm_t *open_decoder(media_t *media, const char *path) {
    plm_buffer_t *buffer;

    media->reader = media_reader_open(path);
    if(media->reader == NULL)
        return NULL;
    buffer = plm_buffer_create_with_callbacks(load_from_reader, NULL, NULL,
                                              media_reader_size(media->reader), media);
    return plm_create_with_buffer(buffer, 1);
}

media_t *media_open(const char *path) {
    media_t *media = calloc(1, sizeof(*media));
    if(media == NULL) {
        fprintf(stderr, "media: out of memory\n");
        return NULL;
    }
#ifdef __DREAMCAST__
    mutex_init(&media->audio_lock, MUTEX_TYPE_NORMAL);
#endif
    media->queue = malloc(MEDIA_AUDIO_QUEUE_FRAMES * 2u * sizeof(int16_t));
    media->decoder = media->queue == NULL ? NULL : open_decoder(media, path);
    if(media->decoder == NULL || !plm_has_headers(media->decoder) ||
       plm_get_width(media->decoder) != 320 || plm_get_height(media->decoder) != 240 ||
       plm_get_framerate(media->decoder) != 25 ||
       plm_get_num_audio_streams(media->decoder) != 1 ||
       plm_get_samplerate(media->decoder) != 44100) {
        fprintf(stderr, "media: cannot open or unsupported MPEG-1/MP2 file: %s\n", path);
        media_close(media);
        return NULL;
    }
    return media;
}

plm_frame_t *media_video(media_t *media) {
    return plm_decode_video(media->decoder);
}

/* Decodes straight from pl_mpeg into `output`. */
static size_t decode_pcm(media_t *media, int16_t *output, size_t frames) {
    size_t written = 0;
    while(written < frames) {
        size_t available, count, i;
        if(media->samples == NULL || media->sample_offset == media->samples->count) {
            media->samples = plm_decode_audio(media->decoder);
            media->sample_offset = 0;
            if(media->samples == NULL)
                break;
        }
        available = media->samples->count - media->sample_offset;
        count = available < frames - written ? available : frames - written;
        for(i = 0; i < count * 2; ++i) {
            float value = media->samples->interleaved[media->sample_offset * 2 + i];
            if(value > 1.0f)
                value = 1.0f;
            if(value < -1.0f)
                value = -1.0f;
            output[written * 2 + i] = (int16_t)(value * 32767.0f);
        }
        media->sample_offset += count;
        written += count;
    }
    return written;
}

size_t media_audio(media_t *media, int16_t *output, size_t frames) {
    size_t written = 0;
    AUDIO_LOCK(media);
    while(written < frames && media->queue_count != 0) {
        size_t n = frames - written;
        size_t first;
        if(n > media->queue_count)
            n = media->queue_count;
        first = MEDIA_AUDIO_QUEUE_FRAMES - media->queue_head;
        if(first > n)
            first = n;
        memcpy(output + written * 2, media->queue + media->queue_head * 2,
               first * 2u * sizeof(int16_t));
        memcpy(output + (written + first) * 2, media->queue,
               (n - first) * 2u * sizeof(int16_t));
        media->queue_head = (media->queue_head + n) % MEDIA_AUDIO_QUEUE_FRAMES;
        media->queue_count -= n;
        written += n;
    }
    AUDIO_UNLOCK(media);
    if(written < frames) {
        size_t decoded = decode_pcm(media, output + written * 2, frames - written);
        written += decoded;
        if(decoded == 0) {
            AUDIO_LOCK(media);
            media->audio_eof = 1;
            AUDIO_UNLOCK(media);
        }
    }
    return written;
}

size_t media_audio_stream_read(media_t *media, int16_t *output, size_t frames,
                               size_t *underrun_frames) {
    size_t written = 0;

    AUDIO_LOCK(media);
    while(written < frames && media->queue_count != 0) {
        size_t n = frames - written;
        size_t first;
        if(n > media->queue_count)
            n = media->queue_count;
        first = MEDIA_AUDIO_QUEUE_FRAMES - media->queue_head;
        if(first > n)
            first = n;
        memcpy(output + written * 2, media->queue + media->queue_head * 2,
               first * 2u * sizeof(int16_t));
        memcpy(output + (written + first) * 2, media->queue,
               (n - first) * 2u * sizeof(int16_t));
        media->queue_head = (media->queue_head + n) % MEDIA_AUDIO_QUEUE_FRAMES;
        media->queue_count -= n;
        written += n;
    }
    if(underrun_frames != NULL)
        *underrun_frames = media->audio_eof ? 0 : frames - written;
    AUDIO_UNLOCK(media);
    return written;
}

size_t media_audio_queued(media_t *media) {
    size_t count;
    AUDIO_LOCK(media);
    count = media->queue_count;
    AUDIO_UNLOCK(media);
    return count;
}

unsigned media_stalls(const media_t *media) {
    return media_reader_stalls(media->reader);
}

size_t media_audio_pump(media_t *media) {
    int16_t block[MEDIA_AUDIO_PUMP_FRAMES * 2];
    size_t room;
    size_t got, tail, first;

    AUDIO_LOCK(media);
    room = MEDIA_AUDIO_QUEUE_FRAMES - media->queue_count;
    AUDIO_UNLOCK(media);
    if(room > MEDIA_AUDIO_PUMP_FRAMES)
        room = MEDIA_AUDIO_PUMP_FRAMES;
    if(room == 0)
        return 0;
    got = decode_pcm(media, block, room);
    AUDIO_LOCK(media);
    tail = (media->queue_head + media->queue_count) % MEDIA_AUDIO_QUEUE_FRAMES;
    first = MEDIA_AUDIO_QUEUE_FRAMES - tail;
    if(first > got)
        first = got;
    memcpy(media->queue + tail * 2, block, first * 2u * sizeof(int16_t));
    memcpy(media->queue, block + first * 2, (got - first) * 2u * sizeof(int16_t));
    media->queue_count += got;
    if(got == 0)
        media->audio_eof = 1;
    AUDIO_UNLOCK(media);
    return got;
}

void media_audio_prefill(media_t *media) {
    while(media_audio_queued(media) < MEDIA_AUDIO_QUEUE_FRAMES && media_audio_pump(media) != 0)
        ;
}

void media_close(media_t *media) {
    if(media != NULL) {
        if(media->decoder != NULL)
            plm_destroy(media->decoder);
        media_reader_close(media->reader);
#ifdef __DREAMCAST__
        mutex_destroy(&media->audio_lock);
#endif
        free(media->queue);
        free(media);
    }
}
