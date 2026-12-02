#ifndef AOE2DC_MEDIA_H
#define AOE2DC_MEDIA_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "../third_party/pl_mpeg/pl_mpeg.h"
#include "media_reader.h"

typedef struct media media_t;

media_t *media_open(const char *path);
plm_frame_t *media_video(media_t *media);
size_t media_audio(media_t *media, int16_t *output, size_t frames);
/* Reads only already-decoded PCM; reports missing frames unless audio ended. */
size_t media_audio_stream_read(media_t *media, int16_t *output, size_t frames,
                               size_t *underrun_frames);
/* Capacity of the audio queue and size of one MP2 frame, in stereo frames. */
#define MEDIA_AUDIO_QUEUE_FRAMES 12288u
#define MEDIA_AUDIO_PUMP_FRAMES 1152u
/* Stereo frames already decoded and waiting in the audio queue. */
size_t media_audio_queued(media_t *media);
/* Times the decoder had to wait because the disc could not keep up. */
unsigned media_stalls(const media_t *media);
/* Decodes at most one MP2 frame into the queue; returns the frames added. */
size_t media_audio_pump(media_t *media);
/* Fill before snd_stream_start: two 4096-frame reads plus one refill in reserve. */
void media_audio_prefill(media_t *media);
void media_close(media_t *media);

#endif
