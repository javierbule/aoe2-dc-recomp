#ifndef AOE2DC_PS2_AUDIO_H
#define AOE2DC_PS2_AUDIO_H

#include <stddef.h>
#include <stdint.h>

/* Original PS2 sound effects. DATA.CAT is the IOP SOUNDCD.IRX ("kcet sd drv")
 * catalog: SdDt blocks map cue ids (tvag) to (program, note, volume) and the
 * SCEI "IECS" banks (Prog -> Sset -> Smpl -> Vagi) map those to PS-ADPCM data
 * in the bank's BD area. The bank table below comes from that driver. */

typedef struct {
    uint32_t file_offset; /* PS-ADPCM data in DATA.CAT */
    uint32_t bytes;       /* multiple of 16 */
    uint32_t rate;        /* Vagi sample rate */
    int32_t note;         /* tvag note */
    int32_t center;       /* Smpl root key */
    uint8_t sample_volume, cue_volume;
    uint8_t bank, key_index;
    uint32_t loop_start, loop_end; /* decoded PCM frame range; empty if no loop */
    /* SOUNDCD note-on fields (FUN_5fec): Smpl center fine/pan/ADSR, Prog
     * volume/pan, Prog+Split transpose/fine, Split bend ranges, Sset curve. */
    uint8_t center_fine, sample_pan;
    uint16_t adsr1, adsr2;
    uint8_t program_volume, program_pan;
    int8_t transpose, fine;
    uint8_t bend_down, bend_up, velocity_curve;
    uint8_t reverb; /* Smpl +29 & 10: it goes to the core with the echo */
} ps2_audio_sample_t;

typedef struct {
    uint32_t file_offset, bytes, rate;
    uint8_t channels; /* one voice for 0x3200..2, two for 0x3000..55 */
    /* Optional segment played once before the looping body (0x3000). */
    uint32_t lead_offset, lead_bytes;
} ps2_audio_stream_t;

/* The SPU2 of the original: 24 voices for the music, on the core with the echo,
 * and 20 for the effects (SOUNDCD 9D88). */
enum { PS2_AUDIO_MUSIC_VOICES = 24, PS2_AUDIO_EFFECT_VOICES = 20 };
/* SOUNDCD counts vblanks, 50 a second in the PAL game: 551 between two songs. */
enum { PS2_AUDIO_VBLANKS = 50, PS2_AUDIO_MUSIC_PAUSE_MS = 551 * 1000 / PS2_AUDIO_VBLANKS };

typedef enum { PS2_AUDIO_VOICE_FREE, PS2_AUDIO_VOICE_ON, PS2_AUDIO_VOICE_RELEASING } ps2_audio_voice_t;
typedef struct {
    uint8_t state, channel;
    uint16_t note;
} ps2_audio_voice_state_t;

/* Opens DATA.CAT and loads the original cue mapping from AGE2.ELF. */
int ps2_audio_open(const char *data_cat_path, const char *elf_path);
void ps2_audio_close(void);
int ps2_audio_is_open(void);

/* Resolves a Genie ID through the ELF table, or passes through a direct
 * effect cue. Returns -1 for an unmapped ID. Not every cue has a sample. */
int32_t ps2_audio_cue_from_id(uint32_t sound_id);

/* 1=found, 0=cue absent or silent entry, -1=invalid catalog. */
int ps2_audio_resolve(uint32_t cue, ps2_audio_sample_t *out);
/* civilization is the Genie ID, not the bank index. */
int ps2_audio_resolve_civ(uint32_t cue, unsigned civilization,
                          ps2_audio_sample_t *out);
int ps2_audio_resolve_note(unsigned program, unsigned note, unsigned velocity,
                           ps2_audio_sample_t *out);
int ps2_audio_stream_resolve(uint16_t cue, ps2_audio_stream_t *out);

/* Decodes PS-ADPCM to mono PCM16 (malloc'd, caller frees). 0 on success. */
int ps2_audio_decode_adpcm(const uint8_t *data, size_t bytes, int16_t **pcm,
                           uint32_t *frames);
int ps2_audio_decode_adpcm_ex(const uint8_t *data, size_t bytes, int16_t **pcm,
                              uint32_t *frames, uint32_t *loop_start,
                              uint32_t *loop_end);
int ps2_audio_decode(const ps2_audio_sample_t *sample, int16_t **pcm,
                     uint32_t *frames);
int ps2_audio_decode_full(const ps2_audio_sample_t *sample, int16_t **pcm,
                          uint32_t *frames, uint32_t *loop_start,
                          uint32_t *loop_end);
/* How long the effect sounds. */
uint32_t ps2_audio_sample_ms(const ps2_audio_sample_t *sample);
/* 0..255, for a position of the slider of the music. */
int ps2_audio_stream_level(int master);
/* The voice for a new note, or -1: it is not heard. */
int ps2_audio_music_voice_pick(const ps2_audio_voice_state_t *voices, int count,
                               unsigned channel, unsigned note);
int ps2_audio_music_start(uint16_t track_id);
/* SOUNDCD's game cue selects a clock-dependent track excluding the last four.
 * clock_tick is the SH4 equivalent of the IOP vblank counter. Returns cue/-1. */
int ps2_audio_music_start_game(uint32_t clock_tick);
int ps2_audio_music_next(void);
void ps2_audio_music_stop(void);
void ps2_audio_music_tick(uint32_t dt_ms, int master_volume);
size_t ps2_audio_music_event_count(void);
int ps2_audio_stream_start(uint16_t cue, int master_volume);
/* SOUNDCD 1890 mode 0xC06 (SDSTR repeat bit 8 clear): narrative/credits. */
int ps2_audio_stream_start_once(uint16_t cue, int master_volume);
/* Fill frames of PCM16, interleaved when channels==2, including the stream loop.
 * out has space for frames*channels samples. On Dreamcast this runs during
 * prefill and on the decoder worker, never in the AICA callback. */
int ps2_audio_stream_read(int16_t *out, size_t frames);
int ps2_audio_stream_tick(int master_volume);
void ps2_audio_stream_stop(void);

/* Playback rate in Hz after applying (note - center) semitones. */
uint32_t ps2_audio_playback_rate(const ps2_audio_sample_t *sample);
/* KDT voice rate: pitch is note*128 + fine + bend + modulation in 1/128
 * semitone units (SOUNDCD FUN_3098 -> sceSdNote2Pitch). */
uint32_t ps2_audio_note_rate(const ps2_audio_sample_t *sample, int32_t pitch);
/* SOUNDCD FUN_3020: 14-bit bend (0x2000 centre) to 1/128 semitones. */
int32_t ps2_audio_bend_units(const ps2_audio_sample_t *sample, unsigned bend);
/* SOUNDCD velocity curve table at 0x13fb4 indexed by Sset[0] & 0xf. */
unsigned ps2_audio_velocity_curve(unsigned velocity, unsigned curve);
/* Music KDT1 tempo/timing helpers for tests: file ticks after dt_ms. */
uint32_t ps2_audio_music_current_tick(void);
unsigned ps2_audio_music_tempo_step(void);
/* How much echo the song has, as the SPU2 counts it. */
unsigned ps2_audio_music_reverb_depth(void);
size_t ps2_audio_music_event_type_count(unsigned type);
typedef struct {
    uint16_t reg16, reg20; /* AICA D2R/D1R/AR and KRS/DL/RR */
    uint32_t attack_ms, release_ms;
} ps2_audio_aica_envelope_t;
/* Maps SPU2 ADSR1/ADSR2 from the IECS Smpl entry onto AICA EG registers. */
void ps2_audio_aica_envelope(uint16_t adsr1, uint16_t adsr2,
                             ps2_audio_aica_envelope_t *out);
/* tremolo is what 2518 adds to both sides, of 16383. */
void ps2_audio_kdt_levels(const ps2_audio_sample_t *sample, unsigned velocity,
                          unsigned volume, unsigned expression, unsigned pan,
                          unsigned sequence_volume, int master, int tremolo,
                          uint8_t *tl, uint8_t *dipan);
/* SOUNDCD 27C0 and 2518: the vibrato or tremolo of one voice, a triangle that
 * starts after a delay and grows. A channel keeps the settings (52E8) and each
 * new note copies them (5FEC). */
typedef struct {
    uint16_t depth, grow, amount;
    uint8_t delay, rate, steps; /* CC 14/19, 15/1A and 17/1C */
    uint8_t waited, grown, phase;
} ps2_audio_lfo_t;
enum { PS2_AUDIO_VIBRATO = 10, PS2_AUDIO_TREMOLO = 8 }; /* shift of the result */
/* which: 0 delay, 1 rate, 2 depth (already scaled), 3 steps to grow. */
void ps2_audio_lfo_set(ps2_audio_lfo_t *lfo, unsigned which, unsigned value);
void ps2_audio_lfo_start(ps2_audio_lfo_t *voice, const ps2_audio_lfo_t *channel);
/* One LFO turn: 1/128 of a semitone, or volume of 16383. */
int ps2_audio_lfo_step(ps2_audio_lfo_t *lfo, unsigned shift);
/* SOUNDCD 5FEC and 3344: portamento (CC 5). The note starts at the previous one
 * and the channel slides, all its voices with it. */
typedef struct {
    uint8_t time, last, up;
    int16_t now, step;
    uint16_t target;
} ps2_audio_glide_t;
/* Returns the note that the voice counts from. */
unsigned ps2_audio_glide_note(ps2_audio_glide_t *glide, unsigned note);
void ps2_audio_glide_step(ps2_audio_glide_t *glide);
enum {
    PS2_MUSIC_NOTE_ON = 1,
    PS2_MUSIC_NOTE_OFF,
    PS2_MUSIC_PROGRAM,
    PS2_MUSIC_CONTROL, /* value = controller | data << 8 */
    PS2_MUSIC_BEND,    /* value = 14-bit bend */
    PS2_MUSIC_TEMPO    /* value = SOUNDCD timer step (2*p + 2) */
};
/* Highest Options volume position (SMENU 1DA09F0 range 50). */
#define PS2_AUDIO_MASTER_MAX 49
int ps2_audio_note_gain(uint8_t velocity, uint8_t volume, uint8_t expression,
                        uint8_t sample_volume, int master);

/* SOUNDCD 1F84 and CBAC: how loud an effect is on each side, up to 16383. The
 * slider takes away from the volume, it does not divide it. Returns the louder
 * side as 0..255 and, in *pan, both as the 0..255 of the AICA, 3 dB each 8. */
int ps2_audio_effect_gain(const ps2_audio_sample_t *sample, int32_t pan, int32_t volume,
                          int master, int side[2], int *aica_pan);

/* 25D060: how loud a sound asked by number is, before the slider. */
int ps2_audio_volume_of(uint32_t sound_id);
/* 25D060: whether that cue of a sound of the game has just been asked for, less
 * than a quarter of a second ago; it is not heard again. */
int ps2_audio_repeated(uint32_t cue, uint32_t now_ms);
/* Of the console; on the host, where nothing is heard, it always moves on. */
uint32_t ps2_audio_clock_ms(void);

/* Plays a cue. pan/volume use the original 0..127 scale (64 = center),
 * master is the Options slider position (0..PS2_AUDIO_MASTER_MAX). 1=started, 0=nothing to play (no
 * backend, absent cue or master muted), -1=error. */
int ps2_audio_play(uint32_t cue, int32_t pan, int32_t volume, int master);
int ps2_audio_play_civ(uint32_t cue, unsigned civilization, int32_t pan,
                       int32_t volume, int master);

#endif
