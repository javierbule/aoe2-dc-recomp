#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ps2_audio.h"

static void check_stereo_pcm(uint16_t cue, const char *data_path) {
    ps2_audio_stream_t stream;
    FILE *file = fopen(data_path, "rb");
    uint8_t input[0x5000], *channel[2];
    int16_t buffer[4097 * 2], *expected[2];
    uint32_t frames[2];
    size_t decoded = 0, destination = 0;
    int different = 0, peak = 0;

    assert(file != NULL && ps2_audio_stream_resolve(cue, &stream) == 1);
    assert(stream.channels == 2);
    size_t channel_bytes = (stream.lead_bytes + 2u * stream.bytes) / 2u;
    for(unsigned c = 0; c < 2; ++c) {
        channel[c] = malloc(channel_bytes);
        assert(channel[c] != NULL);
    }
    for(unsigned extent = 0; extent < 3; ++extent) {
        uint32_t offset = extent == 0 ? stream.lead_offset : stream.file_offset;
        uint32_t bytes = extent == 0 ? stream.lead_bytes : stream.bytes;
        if(bytes == 0)
            continue;
        assert(fseek(file, offset, SEEK_SET) == 0);
        for(uint32_t position = 0; position < bytes;) {
            size_t size = bytes - position;
            if(size > sizeof(input))
                size = sizeof(input);
            assert(fread(input, 1, size, file) == size && (size & 31u) == 0);
            for(unsigned c = 0; c < 2; ++c)
                memcpy(channel[c] + destination, input + c * (size / 2u), size / 2u);
            destination += size / 2u;
            position += (uint32_t)size;
        }
    }
    fclose(file);
    assert(destination == channel_bytes);
    for(unsigned c = 0; c < 2; ++c) {
        /* SPU voices keep their predictors while SDSTR feeds the next extent. */
        for(size_t b = 0; b < channel_bytes; b += 16)
            channel[c][b + 1] &= (uint8_t)~1u;
        assert(ps2_audio_decode_adpcm(channel[c], channel_bytes,
                                      &expected[c], &frames[c]) == 0);
        assert(frames[c] == channel_bytes / 16u * 28u);
        free(channel[c]);
    }
    assert(ps2_audio_stream_start(cue, 40) == 0);
    while(decoded < frames[0]) {
        size_t count = decoded == 0 ? 17u : 4097u;
        if(count > frames[0] - decoded)
            count = frames[0] - decoded;
        memset(buffer, 0xa5, sizeof(buffer));
        assert(ps2_audio_stream_read(buffer, count) == 0);
        for(size_t f = 0; f < count; ++f) {
            assert(buffer[f * 2] == expected[0][decoded + f]);
            assert(buffer[f * 2 + 1] == expected[1][decoded + f]);
            different |= buffer[f * 2] != buffer[f * 2 + 1];
            if(abs(buffer[f * 2]) > peak)
                peak = abs(buffer[f * 2]);
        }
        decoded += count;
    }
    assert(different && peak > 500);
    {
        size_t once_frames = ((uint64_t)stream.lead_bytes + stream.bytes) / 32u * 28u;
        decoded = 0;
        assert(ps2_audio_stream_start_once(cue, 40) == 0);
        while(decoded < once_frames + 33) {
            size_t count = once_frames + 33 - decoded;
            if(count > 4097)
                count = 4097;
            memset(buffer, 0xA5, sizeof buffer);
            assert(ps2_audio_stream_read(buffer, count) == 0);
            for(size_t f = 0; f < count; ++f)
                for(unsigned c = 0; c < 2; ++c)
                    assert(buffer[f * 2 + c] ==
                           (decoded + f < once_frames ? expected[c][decoded + f] : 0));
            decoded += count;
        }
        memset(buffer, 0xA5, sizeof buffer);
        assert(ps2_audio_stream_read(buffer, 17) == 0);
        for(unsigned i = 0; i < 34; ++i)
            assert(buffer[i] == 0);
    }
    free(expected[0]);
    free(expected[1]);
    ps2_audio_stream_stop();
    printf("ps2_audio: stereo 0x%04x, %zu frames per extent body, PCM and boundaries OK\n",
           cue, stream.bytes / 32u * (size_t)28);
}

static void check_stream_pcm(uint16_t cue, size_t loop_start) {
    ps2_audio_stream_t stream;
    int16_t first[4097], buffer[4097], *expected;
    uint32_t frames;
    int peak = 0;
    const size_t count = sizeof(first) / sizeof(*first);

    assert(ps2_audio_stream_resolve(cue, &stream) == 1);
    assert(stream.channels == 1);
    ps2_audio_sample_t prefix = {.file_offset = stream.file_offset, .bytes = 4096};
    assert(ps2_audio_decode(&prefix, &expected, &frames) == 0 && frames >= count);
    assert(ps2_audio_stream_start(cue, 40) == 0);
    assert(ps2_audio_stream_read(first, 17) == 0);
    assert(ps2_audio_stream_read(first + 17, count - 17) == 0);
    assert(memcmp(expected, first, sizeof(first)) == 0);
    free(expected);
    for(size_t i = 0; i < count; ++i)
        if(abs(first[i]) > peak)
            peak = abs(first[i]);
    assert(peak > 500);

    size_t remaining = stream.bytes / 16u * 28u - count;
    while(remaining > 0) {
        size_t chunk = remaining < count ? remaining : count;
        assert(ps2_audio_stream_read(buffer, chunk) == 0);
        remaining -= chunk;
    }
    assert(ps2_audio_stream_read(buffer, count - loop_start) == 0);
    assert(memcmp(buffer, first + loop_start, (count - loop_start) * sizeof(*first)) == 0);
    ps2_audio_stream_stop();
    assert(ps2_audio_stream_read(buffer, 1) < 0);
}

int main(int argc, char **argv) {
    unsigned found = 0, silent = 0, civ_found = 0, stream_found = 0;
    ps2_audio_sample_t s;
    int16_t *pcm;
    uint32_t frames;

    if(argc != 3) {
        fprintf(stderr, "usage: %s DATA.CAT AGE2.ELF\n", argv[0]);
        return 2;
    }
    assert(ps2_audio_open("/nonexistent/DATA.CAT", argv[2]) != 0);
    assert(ps2_audio_open(argv[1], argv[1]) != 0);
    assert(ps2_audio_cue_from_id(5755) < 0);
    assert(ps2_audio_open(argv[1], argv[2]) == 0);
    check_stereo_pcm(0x3004, argv[1]);
    check_stereo_pcm(0x3000, argv[1]);
    check_stream_pcm(0x3200, 28);
    assert(ps2_audio_cue_from_id(5011) == 0x4103);
    assert(ps2_audio_cue_from_id(0x4114) == 0x4114);
    assert(ps2_audio_volume_of(0x4028) == 0x50 && ps2_audio_volume_of(5011) == 127 &&
           ps2_audio_volume_of(0x2008) == 127);
    assert(!ps2_audio_repeated(0x4103, 1000) && ps2_audio_repeated(0x4103, 1200) &&
           !ps2_audio_repeated(0x4104, 1200) && !ps2_audio_repeated(0x4103, 1262) &&
           ps2_audio_repeated(0x4103, 1523) && !ps2_audio_repeated(0x4103, 1524));
    assert(ps2_audio_cue_from_id(5345) == 0x4091);
    assert(ps2_audio_cue_from_id(6281) == 0x4508);
    assert(ps2_audio_cue_from_id(6342) == 0x4500);
    assert(ps2_audio_cue_from_id(4999) < 0 &&
           ps2_audio_cue_from_id(6499) < 0 &&
           ps2_audio_cue_from_id(6500) < 0);
    assert(ps2_audio_cue_from_id(5278) == 0x0105);
    assert(ps2_audio_resolve(0x0105, &s) == 0);
    for(uint32_t id = 5755; id <= 5758; ++id) {
        int32_t cue = ps2_audio_cue_from_id(id);
        assert(cue == (int32_t)(0x453Au + id - 5755u));
        assert(ps2_audio_resolve_civ((uint32_t)cue, 13, &s) == 1 && s.bank == 5);
        assert(ps2_audio_decode(&s, &pcm, &frames) == 0);
        int peak = 0;
        for(uint32_t i = 0; i < frames; ++i)
            if(abs(pcm[i]) > peak)
                peak = abs(pcm[i]);
        assert(peak > 500);
        free(pcm);
    }
    assert(ps2_audio_resolve(0x9999, &s) == 0);

    for(uint32_t cue = 0x4000; cue <= 0x4114; ++cue) {
        int r = ps2_audio_resolve(cue, &s);
        assert(r >= 0);
        if(r == 0) {
            ++silent;
            continue;
        }
        assert(s.rate >= 4000 && s.rate <= 48000 && (s.bytes & 15u) == 0);
        assert(ps2_audio_decode(&s, &pcm, &frames) == 0);
        /* Every original sample ends on an end-flag block. */
        assert(frames > 0 && frames <= s.bytes / 16u * 28u);
        free(pcm);
        ++found;
    }
    assert(found == 277 - silent && silent <= 20);
    assert(ps2_audio_resolve(0x400A, &s) == 1);
    assert(ps2_audio_resolve(0x40fe, &s) == 1);
    assert(ps2_audio_resolve(0x40ff, &s) == 1);
    assert(ps2_audio_decode(&s, &pcm, &frames) == 0);
    {
        int peak = 0;
        for(uint32_t i = 0; i < frames; ++i)
            peak = abs(pcm[i]) > peak ? abs(pcm[i]) : peak;
        assert(peak > 500);
    }
    free(pcm);
    assert(ps2_audio_decode_adpcm(NULL, 16, &pcm, &frames) != 0);
    uint32_t banks_seen = 0;
    for(unsigned civ = 1; civ <= 13; ++civ) {
        assert(ps2_audio_resolve_civ(0x4500, civ, &s) == 1);
        unsigned bank = s.bank;
        assert(bank >= 3 && bank <= 14);
        if((banks_seen & (1u << bank)) != 0)
            continue;
        banks_seen |= 1u << bank;
        for(uint32_t cue = 0x4500; cue <= 0x453D; ++cue) {
            int r = ps2_audio_resolve_civ(cue, civ, &s);
            assert(r >= 0);
            if(r > 0) {
                assert(s.bank == bank);
                assert(s.bytes > 0 && (s.bytes & 15u) == 0);
                ++civ_found;
            }
        }
    }
    assert(civ_found == 12u * 62u);
    assert(ps2_audio_resolve_civ(0x4500, 3, &s) == 1 && s.bank == 8);
    assert(ps2_audio_resolve_civ(0x4500, 4, &s) == 1 && s.bank == 8);
    { /* 220E90: the long streams at 100 of 127, whatever the slider says over its first place */
        assert(ps2_audio_stream_level(PS2_AUDIO_MASTER_MAX) == 100 * 255 / 127);
        assert(ps2_audio_stream_level(35) == 100 * 255 / 127);
        assert(ps2_audio_stream_level(20) == 62 * 255 / 127 && ps2_audio_stream_level(0) == 0);
        for(int i = 1; i <= 50; ++i)
            assert(ps2_audio_stream_level(i) >= ps2_audio_stream_level(i - 1));
        assert(PS2_AUDIO_MUSIC_PAUSE_MS == 11020);
    }
    { /* SOUNDCD 3F2C */
        ps2_audio_voice_state_t v[PS2_AUDIO_MUSIC_VOICES];
        for(int i = 0; i < PS2_AUDIO_MUSIC_VOICES; ++i)
            v[i] = (ps2_audio_voice_state_t){PS2_AUDIO_VOICE_ON, (uint8_t)(i & 15), (uint16_t)(40 + i)};
        assert(ps2_audio_music_voice_pick(v, PS2_AUDIO_MUSIC_VOICES, 3, 99) == -1);
        assert(ps2_audio_music_voice_pick(v, PS2_AUDIO_MUSIC_VOICES, 3, 43) == 3);
        assert(ps2_audio_music_voice_pick(v, PS2_AUDIO_MUSIC_VOICES, 4, 43) == -1);
        v[9].state = v[7].state = PS2_AUDIO_VOICE_RELEASING;
        assert(ps2_audio_music_voice_pick(v, PS2_AUDIO_MUSIC_VOICES, 3, 43) == 7);
        v[20].state = PS2_AUDIO_VOICE_FREE;
        assert(ps2_audio_music_voice_pick(v, PS2_AUDIO_MUSIC_VOICES, 3, 43) == 20);
    }
    assert(ps2_audio_resolve(0x4015, &s) == 1);
    {
        int16_t *pcm; uint32_t frames;
        assert(ps2_audio_decode(&s, &pcm, &frames) == 0);
        free(pcm);
        /* the block with the end mark, 28 frames, may count too */
        const uint32_t rate = ps2_audio_playback_rate(&s), ms = ps2_audio_sample_ms(&s);
        assert(ms >= (uint32_t)((uint64_t)frames * 1000u / rate) &&
               ms <= (uint32_t)((uint64_t)(frames + 28u) * 1000u / rate));
    }
    assert(ps2_audio_resolve_note(0, 60, 64, &s) == 1);
    assert(s.bank == 15 && s.bytes > 0);
    /* Bank 15 program 0: Smpl root 81 fine 64, Split bend 3/3, Sset curve 4. */
    assert(s.center == 81 && s.center_fine == 64);
    assert(s.bend_down == 3 && s.bend_up == 3 && s.velocity_curve == 4);
    assert(s.program_volume == 100 && s.program_pan == 64 && s.sample_pan == 64);
    assert(ps2_audio_bend_units(&s, 0x2000) == 0);
    assert(ps2_audio_bend_units(&s, 0x3f80) == (3 * 0x1f80) >> 6);
    assert(ps2_audio_bend_units(&s, 0) == -384);
    {
        double expected = s.rate * pow(2.0, -0.5 / 12.0);
        uint32_t rate = ps2_audio_note_rate(&s, 81 * 128);
        assert(fabs((double)rate - expected) <= 1.0);
    }
    assert(ps2_audio_resolve_note(8, 60, 64, &s) == 1 && s.transpose == 12);
    assert(ps2_audio_resolve_note(1, 100, 64, &s) == 1 && s.center == 60);
    assert(ps2_audio_note_rate(&s, 100 * 128) > 48000u);
    assert(ps2_audio_velocity_curve(64, 4) == 96);
    assert(ps2_audio_velocity_curve(64, 0) == 64);
    assert(ps2_audio_velocity_curve(100, 1) == 28);
    {
        ps2_audio_aica_envelope_t env;
        /* Most bank 15 samples: full sustain, 0.68 s linear SPU release. */
        ps2_audio_aica_envelope(0x00ff, 0x1fce, &env);
        assert(env.reg16 == 0x001f && env.reg20 == 0x3c0d && env.attack_ms == 0);
        assert(env.release_ms > 500 && env.release_ms < 2000);
        /* Decreasing linear sustain rate 0x35 and fast release 8. */
        ps2_audio_aica_envelope(0x00ff, 0x4d48, &env);
        assert(env.reg16 == 0x781f && env.reg20 == 0x3c19);
        /* Slow linear attack 0x3f takes about 2.7 s on the SPU2. */
        ps2_audio_aica_envelope(0x3ffe, 0x52cf, &env);
        assert(env.attack_ms > 2600 && env.attack_ms < 2800);
    }
    {
        ps2_audio_sample_t full;
        uint8_t tl, dipan;
        memset(&full, 0, sizeof(full));
        full.program_volume = full.sample_volume = 127;
        full.program_pan = full.sample_pan = 64;
        ps2_audio_kdt_levels(&full, 127, 127, 127, 64, 127, PS2_AUDIO_MASTER_MAX, 0, &tl, &dipan);
        assert(tl <= 2 && dipan == 0);
        ps2_audio_kdt_levels(&full, 127, 127, 127, 127, 127, PS2_AUDIO_MASTER_MAX, 0, &tl, &dipan);
        assert(dipan == 12);
        ps2_audio_kdt_levels(&full, 127, 127, 127, 1, 127, PS2_AUDIO_MASTER_MAX, 0, &tl, &dipan);
        assert(dipan == (0x10 | 12));
        /* The music slider takes away too: 25 of 127 at 40, all of it at 0. */
        ps2_audio_kdt_levels(&full, 127, 127, 127, 64, 127, 40, 0, &tl, &dipan);
        assert(tl >= 5 && tl <= 7);
        ps2_audio_kdt_levels(&full, 127, 127, 127, 64, 127, 0, 0, &tl, &dipan);
        assert(tl == 255);
        /* 2518: the tremolo goes to both sides, up to the top and down to nothing. */
        ps2_audio_kdt_levels(&full, 127, 127, 127, 64, 127, PS2_AUDIO_MASTER_MAX, 0x3fff, &tl, &dipan);
        assert(tl == 1 && dipan == 0);
        ps2_audio_kdt_levels(&full, 127, 127, 127, 64, 127, PS2_AUDIO_MASTER_MAX, -8000, &tl, &dipan);
        assert(tl == 19); /* (15505 - 8000) * 125 >> 7 of 16383 */
        ps2_audio_kdt_levels(&full, 127, 127, 127, 64, 127, PS2_AUDIO_MASTER_MAX, -0x3fff, &tl, &dipan);
        assert(tl == 255);
    }
    { /* SOUNDCD 52E8, 5FEC, 27C0, 2518 and 3344 with what song 5000 sends */
        ps2_audio_lfo_t channel = {0}, voice;
        ps2_audio_glide_t glide = {.last = 0x3c};
        int top = 0, low = 0, turns = 0;
        ps2_audio_lfo_start(&voice, &channel);
        assert(ps2_audio_lfo_step(&voice, PS2_AUDIO_VIBRATO) == 0);
        ps2_audio_lfo_set(&channel, 0, 5); /* channel 1: CC 14..17 = 5, 21, 11, 6 */
        ps2_audio_lfo_set(&channel, 1, 21);
        ps2_audio_lfo_set(&channel, 2, 11 << 4);
        ps2_audio_lfo_set(&channel, 3, 6);
        assert(channel.delay == 10 && channel.grow == 29 && channel.depth == 176);
        ps2_audio_lfo_start(&voice, &channel);
        for(int i = 0; i < 10; ++i)
            assert(ps2_audio_lfo_step(&voice, PS2_AUDIO_VIBRATO) == 0);
        assert(ps2_audio_lfo_step(&voice, PS2_AUDIO_VIBRATO) == (29 * 42) >> 10);
        assert(ps2_audio_lfo_step(&voice, PS2_AUDIO_VIBRATO) == (58 * 84) >> 10);
        assert(ps2_audio_lfo_step(&voice, PS2_AUDIO_VIBRATO) == (87 * 126) >> 10);
        assert(ps2_audio_lfo_step(&voice, PS2_AUDIO_VIBRATO) == (116 * 88) >> 10);
        for(; turns < 256; ++turns) {
            int v = ps2_audio_lfo_step(&voice, PS2_AUDIO_VIBRATO);
            top = v > top ? v : top;
            low = v < low ? v : low;
        }
        assert(top == 22 && low == -22); /* 176 * 128 / 1024: a sixth of a semitone */
        ps2_audio_lfo_set(&channel, 2, 0); /* CC 16 = 0: the next notes have none */
        ps2_audio_lfo_start(&voice, &channel);
        assert(ps2_audio_lfo_step(&voice, PS2_AUDIO_VIBRATO) == 0);
        ps2_audio_lfo_set(&channel, 0, 0);
        ps2_audio_lfo_set(&channel, 1, 64);
        ps2_audio_lfo_set(&channel, 2, 27 << 7); /* the tremolo of channel 6 */
        ps2_audio_lfo_start(&voice, &channel);
        assert(ps2_audio_lfo_step(&voice, PS2_AUDIO_TREMOLO) == 1728);
        assert(ps2_audio_lfo_step(&voice, PS2_AUDIO_TREMOLO) == 0);
        assert(ps2_audio_lfo_step(&voice, PS2_AUDIO_TREMOLO) == -1728);
        assert(ps2_audio_glide_note(&glide, 64) == 64 && glide.now == 0);
        glide.time = 2; /* channel 13: it gets there in one turn */
        assert(ps2_audio_glide_note(&glide, 67) == 64 && glide.now == 0);
        ps2_audio_glide_step(&glide);
        assert(glide.now == 3 * 128);
        ps2_audio_glide_step(&glide);
        assert(glide.now == 3 * 128);
        glide.time = 40;
        assert(ps2_audio_glide_note(&glide, 55) == 67);
        ps2_audio_glide_step(&glide);
        assert(glide.now == -(12 * 128 * 4 / 40));
        for(int i = 0; i < 10; ++i)
            ps2_audio_glide_step(&glide);
        assert(glide.now == -12 * 128);
        assert(ps2_audio_glide_note(&glide, 55) == 55);
        ps2_audio_glide_step(&glide);
        assert(glide.now == 0);
    }
    assert(ps2_audio_resolve_note(0, 60, 64, &s) == 1);
    assert(ps2_audio_note_gain(127, 127, 127, 127, PS2_AUDIO_MASTER_MAX) == 255);
    assert(ps2_audio_note_gain(127, 127, 127, 127, 40) == 208);
    assert(ps2_audio_note_gain(64, 100, 95, 119, 40) == 57);
    assert(ps2_audio_note_gain(127, 127, 127, 127, 0) == 0);
    { /* SOUNDCD 2254, 1F84 and CBAC with the numbers of the disc */
        ps2_audio_sample_t e = {.program_volume = 127, .sample_volume = 127, .cue_volume = 127};
        int side[2], where, at49, quieter = 0, all = 0;
        assert(ps2_audio_effect_gain(&e, 64, 127, 50, side, &where) >= 245 && where == 0x80 &&
               side[0] == side[1] && side[0] > 15700);
        assert(ps2_audio_effect_gain(&e, 64, 127, 0, side, &where) == 0);
        at49 = ps2_audio_effect_gain(&e, 64, 127, 40, side, &where); /* 25 less of 127 */
        assert(side[0] == (127 * 127 * 127 >> 7) * 102 >> 7);
        (void)ps2_audio_effect_gain(&e, 64, 80, 40, side, &where); /* 25 less of 80 */
        assert(side[0] == (127 * 127 * 127 >> 7) * 55 >> 7 && at49 > 0);
        assert(ps2_audio_effect_gain(&e, 64, 20, 40, side, &where) == 0); /* nothing is left */
        (void)ps2_audio_effect_gain(&e, 96, 127, 50, side, &where);
        assert(side[1] > side[0] && side[0] * 2 <= side[1] + 200 && where == 0x90); /* -6 dB */
        (void)ps2_audio_effect_gain(&e, 32, 127, 50, side, &where);
        assert(side[0] > side[1] && where == 0x6F);
        (void)ps2_audio_effect_gain(&e, 0, 127, 50, side, &where);
        assert(side[1] == 0 && where == 7);
        for(uint32_t cue = 0x4000; cue < 0x453e; ++cue)
            if(ps2_audio_resolve(cue, &e) == 1) {
                assert(e.program_volume >= 88 && e.program_volume <= 120 && e.program_pan == 64 &&
                       e.sample_pan == 64);
                assert(ps2_audio_effect_gain(&e, 64, 80, 50, side, &where) > 0);
                ++all;
                quieter += ps2_audio_effect_gain(&e, 64, 80, 39, side, &where) > 0;
            }
        printf("effects heard with the slider at 39 of 50: %d of %d\n", quieter, all);
        assert(quieter > 0 && quieter <= all);
    }
    assert(ps2_audio_resolve_civ(0x4500, 14, &s) < 0);
    for(uint16_t cue = 0x3004; cue <= 0x3005; ++cue) {
        ps2_audio_stream_t stream;
        int peak = 0;
        assert(ps2_audio_stream_resolve(cue, &stream) == 1);
        ++stream_found;
        if(cue == 0x3004) {
            assert(stream.file_offset == 0x0b9dc800u);
            assert(stream.bytes == 0x2ef300u && stream.rate == 44100);
        } else {
            assert(stream.file_offset == 0x0bd76800u);
            assert(stream.bytes == 0x288020u && stream.rate == 22050);
        }
        s.file_offset = stream.file_offset +
                        (cue == 0x3005 ? stream.bytes / 2u : 0u);
        s.bytes = 8192;
        assert(ps2_audio_decode(&s, &pcm, &frames) == 0);
        assert(frames == 8192 / 16 * 28);
        for(uint32_t i = 0; i < frames; ++i)
            peak = abs(pcm[i]) > peak ? abs(pcm[i]) : peak;
        assert(peak > 500);
        free(pcm);
        s.file_offset = stream.file_offset + stream.bytes - 8192;
        assert(ps2_audio_decode(&s, &pcm, &frames) == 0);
        assert(frames > 0 && frames <= 8192 / 16 * 28);
        free(pcm);
        assert(ps2_audio_stream_start(cue, 40) == 0);
    }
    for(uint16_t cue = 0x3001; cue <= 0x3017; ++cue) {
        ps2_audio_stream_t stream;
        if(cue == 0x3004 || cue == 0x3005)
            continue;
        assert(ps2_audio_stream_resolve(cue, &stream) == 1);
        ++stream_found;
        assert(stream.bytes >= 8192 && (stream.bytes & 15u) == 0);
        assert(stream.rate >= 16000 && stream.rate <= 44100);
        s.file_offset = stream.file_offset;
        s.bytes = 8192;
        assert(ps2_audio_decode(&s, &pcm, &frames) == 0);
        assert(frames == 8192 / 16 * 28);
        free(pcm);
        s.file_offset += stream.bytes - 8192;
        assert(ps2_audio_decode(&s, &pcm, &frames) == 0);
        assert(frames > 0 && frames <= 8192 / 16 * 28);
        free(pcm);
    }
    for(uint16_t cue = 0x3018; cue <= 0x3055; ++cue) {
        ps2_audio_stream_t stream;
        assert(ps2_audio_stream_resolve(cue, &stream) == 1);
        ++stream_found;
        assert(stream.bytes >= 8192 && (stream.bytes & 15u) == 0);
        assert(stream.rate == 44100);
        s.file_offset = stream.file_offset;
        s.bytes = 8192;
        assert(ps2_audio_decode(&s, &pcm, &frames) == 0);
        assert(frames == 8192 / 16 * 28);
        free(pcm);
        s.file_offset += stream.bytes - 8192;
        assert(ps2_audio_decode(&s, &pcm, &frames) == 0);
        assert(frames > 0 && frames <= 8192 / 16 * 28);
        free(pcm);
    }
    {
        ps2_audio_stream_t stream;
        assert(ps2_audio_stream_resolve(0x3018, &stream) == 1);
        assert(stream.file_offset == 0x00458800u &&
               stream.bytes == 0x46bc20u);
        assert(ps2_audio_stream_resolve(0x3030, &stream) == 1);
        assert(stream.file_offset == 0x04d7f000u &&
               stream.bytes == 0x55e700u);
        assert(ps2_audio_stream_resolve(0x3055, &stream) == 1);
        assert(stream.file_offset == 0x0a3c6000u &&
               stream.bytes == 0x2df1e0u);
    }
    for(uint16_t cue = 0x3200; cue <= 0x3202; ++cue) {
        ps2_audio_stream_t stream;
        uint32_t loop_start, loop_end;
        assert(ps2_audio_stream_resolve(cue, &stream) == 1);
        ++stream_found;
        assert(stream.rate == 22050 && stream.bytes >= 8192);
        s.file_offset = stream.file_offset;
        s.bytes = stream.bytes;
        assert(ps2_audio_decode_full(&s, &pcm, &frames, &loop_start,
                                     &loop_end) == 0);
        /* These streams carry another END+REPEAT marker after an earlier END. */
        assert(loop_start == 28 && loop_end == 0 && frames > loop_start);
        free(pcm);
        assert(ps2_audio_stream_start(cue, 40) == 0);
        s.file_offset = stream.file_offset;
        s.bytes = 8192;
        assert(ps2_audio_decode(&s, &pcm, &frames) == 0);
        assert(frames == 8192 / 16 * 28);
        free(pcm);
        s.file_offset += stream.bytes - 8192;
        assert(ps2_audio_decode(&s, &pcm, &frames) == 0);
        assert(frames > 0 && frames <= 8192 / 16 * 28);
        free(pcm);
    }
    {
        ps2_audio_stream_t stream;
        assert(ps2_audio_stream_resolve(0x3000, &stream) == 1);
        assert(stream.lead_offset == 0x17011u * 2048u &&
               stream.lead_bytes == 0x1dac0u &&
               stream.file_offset == 0x1704du * 2048u &&
               stream.bytes == 0x1b5b80u && stream.rate == 44100);
        s.file_offset = stream.lead_offset;
        s.bytes = stream.lead_bytes;
        assert(ps2_audio_decode(&s, &pcm, &frames) == 0 && frames > 0);
        free(pcm);
        s.file_offset = stream.file_offset;
        s.bytes = 8192;
        assert(ps2_audio_decode(&s, &pcm, &frames) == 0 && frames > 0);
        free(pcm);
        assert(ps2_audio_stream_start(0x3000, 40) == 0);
        ++stream_found;
        assert(ps2_audio_stream_resolve(0x3056, &stream) == 0);
        assert(ps2_audio_stream_resolve(0x3203, &stream) == 0);
    }
    for(uint16_t track = 0x5000; track <= 0x5007; ++track) {
        static const size_t bends[8] = {435, 962, 44, 2066, 0, 1, 52, 0};
        assert(ps2_audio_music_start(track) == 0);
        assert(ps2_audio_music_event_count() > 0);
        assert(ps2_audio_music_event_type_count(PS2_MUSIC_BEND) == bends[track - 0x5000]);
        assert(ps2_audio_music_event_type_count(PS2_MUSIC_TEMPO) > 0);
        assert(ps2_audio_music_event_type_count(PS2_MUSIC_CONTROL) > 0);
        assert(ps2_audio_music_tempo_step() == 0x68);
    }
    { /* the echo: each song sets its depth (NRPN 16) and the instruments say who has it */
        static const uint8_t depth[8] = {36, 40, 36, 36, 36, 41, 40, 40};
        static uint8_t seen[2][65536];
        unsigned count[2] = {0, 0};
        assert(ps2_audio_music_reverb_depth() == 0x7f00);
        for(unsigned i = 0; i < 8; ++i) {
            assert(ps2_audio_music_start((uint16_t)(0x5000u + i)) == 0);
            ps2_audio_music_tick(1000, 40);
            assert(ps2_audio_music_reverb_depth() == (unsigned)depth[i] << 8);
        }
        for(unsigned program = 0; program < 128; ++program)
            for(unsigned note = 0; note < 128; ++note)
                for(unsigned velocity = 1; velocity < 128; ++velocity) {
                    ps2_audio_sample_t s;
                    if(ps2_audio_resolve_note(program, note, velocity, &s) > 0 &&
                       !seen[s.reverb][s.key_index]) {
                        seen[s.reverb][s.key_index] = 1;
                        ++count[s.reverb];
                    }
                }
        printf("instrument samples with echo %u, without %u\n", count[1], count[0]);
        assert(count[1] == 76 && count[0] == 0); /* all of them; no effect has it */
        {
            ps2_audio_sample_t effect;
            assert(ps2_audio_resolve(0x40feu, &effect) > 0 && !effect.reverb);
        }
    }
    {
        /* 480-division tracks advance 4 file ticks per sequencer tick at
         * 15625/27 timer calls per second and step/256 ticks per call. */
        unsigned step;
        uint32_t before, after;
        assert(ps2_audio_music_start(0x5000) == 0);
        ps2_audio_music_tick(0, 40);
        step = ps2_audio_music_tempo_step();
        assert(step == 2u * 78u + 2u);
        before = ps2_audio_music_current_tick();
        ps2_audio_music_tick(1000, 40);
        after = ps2_audio_music_current_tick();
        assert(before == 0 && after >= 1400u && after <= 1430u);
        assert(ps2_audio_music_start(0x5007) == 0);
    }
    for(unsigned i = 0; i < 8; ++i) {
        assert(ps2_audio_music_next() == (int)(0x5000u + i));
        assert(ps2_audio_music_event_count() > 0);
    }
    {
        int recent[4] = {-1, -1, -1, -1};
        unsigned seen = 0, candidate = 0;
        uint32_t last_tick = 0;
        for(unsigned i = 0; i < 24; ++i) {
            uint32_t tick = i * 137u;
            for(uint32_t t = last_tick; t < tick; ++t) {
                int conflict;
                do {
                    candidate = (candidate + 1u) & 7u;
                    conflict = 0;
                    for(unsigned j = 0; j < 4; ++j)
                        conflict |= recent[j] == (int)(0x5000u + candidate);
                } while(conflict);
            }
            last_tick = tick;
            int cue = ps2_audio_music_start_game(tick);
            assert(cue == (int)(0x5000u + candidate));
            assert(cue >= 0x5000 && cue <= 0x5007);
            for(unsigned j = 0; j < 4; ++j)
                assert(cue != recent[j]);
            recent[i & 3u] = cue;
            seen |= 1u << (cue - 0x5000);
            ps2_audio_close();
            assert(ps2_audio_open(argv[1], argv[2]) == 0);
        }
        assert(seen == 0xffu);
        recent[0] = ps2_audio_music_start_game(100);
        assert(recent[0] >= 0x5000 && recent[0] <= 0x5007);
        int next = ps2_audio_music_next();
        assert(next >= 0x5000 && next <= 0x5007);
        for(unsigned j = 0; j < 4; ++j)
            assert(next != recent[j]);
    }
    assert(stream_found == 89);
    ps2_audio_close();
    printf("ps2_audio_test: %u effects, %u silent, %u civ samples; "
           "8 KDT tracks, %u streams\n",
           found, silent, civ_found, stream_found);
    return 0;
}
