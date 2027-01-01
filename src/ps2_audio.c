#include "ps2_audio.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>

#ifdef _arch_dreamcast
#include "aica_fw.h"
#include "aica_reverb.h"

#include <dc/g2bus.h>
#include <dc/sound/sfxmgr.h>
#include <dc/sound/stream.h>
#include <kos/mutex.h>
#include <kos/thread.h>
#include <kos/timer.h>
#endif

#define AUDIO_SECTOR 2048u
#define AUDIO_STREAM_INPUT_BYTES 0x5000u
#define AUDIO_STREAM_BUFFER_BYTES 32768u
#define AUDIO_STREAM_QUEUE_FRAMES 32768u
#define AUDIO_STREAM_DECODE_FRAMES 4096u
#define AUDIO_STREAM_PREFILL_FRAMES (AUDIO_STREAM_BUFFER_BYTES / sizeof(int16_t))
#define AUDIO_EFFECT_BANKS 15u
#define AUDIO_BANKS 16u
#define AUDIO_MAX_KEYS 1100u
#define AUDIO_MAX_SAMPLES 65534u
#define AUDIO_CACHE_BYTES (1400u * 1024u)
#define AUDIO_CACHE_SLOTS 128u
#define AUDIO_SOUND_ID_FIRST 5000u
#define AUDIO_SOUND_ID_COUNT 1500u
#define AUDIO_SOUND_ID_TABLE 0x3855e0L

/* HD and SdDt locations recovered from DATA.CAT; BD data is concatenated in
 * effect-bank order, followed by the instrument bank. */
typedef struct {
    uint32_t hd_offset, hd_size, bd_offset, bd_size, sdt_offset, sdt_size;
} audio_bank_t;

static audio_bank_t audio_banks[AUDIO_BANKS] = {
    {.hd_offset = 0x3a000, .sdt_offset = 0x2d800},
    {.hd_offset = 0x3c000, .sdt_offset = 0x2e800},
    {.hd_offset = 0x3e000, .sdt_offset = 0x2f800},
    {.hd_offset = 0x3f000, .sdt_offset = 0x30000},
    {.hd_offset = 0x40000, .sdt_offset = 0x30800},
    {.hd_offset = 0x41000, .sdt_offset = 0x31000},
    {.hd_offset = 0x42000, .sdt_offset = 0x31800},
    {.hd_offset = 0x43000, .sdt_offset = 0x32000},
    {.hd_offset = 0x44000, .sdt_offset = 0x32800},
    {.hd_offset = 0x45000, .sdt_offset = 0x33000},
    {.hd_offset = 0x46000, .sdt_offset = 0x33800},
    {.hd_offset = 0x47000, .sdt_offset = 0x34000},
    {.hd_offset = 0x48000, .sdt_offset = 0x34800},
    {.hd_offset = 0x49000, .sdt_offset = 0x35000},
    {.hd_offset = 0x4a000, .sdt_offset = 0x35800},
    {.hd_offset = 0x36000},
};

typedef struct {
    uint32_t key;
    uint8_t bank, note, volume;
} audio_key_t;

typedef struct {
    uint8_t *hd[AUDIO_BANKS];
    audio_key_t keys[AUDIO_MAX_KEYS];
    uint16_t sound_cues[AUDIO_SOUND_ID_COUNT];
    size_t key_count;
    int file_fd;
    uint32_t file_size;
    int open;
} audio_t;

static audio_t audio = {.file_fd = -1};
#define AUDIO_READ_BYTES (32u * 1024u)
static uint8_t audio_read_buffer[AUDIO_READ_BYTES] __attribute__((aligned(32)));
static uint32_t audio_read_offset;
static size_t audio_read_size;
#ifdef _arch_dreamcast
static mutex_t audio_file_lock = MUTEX_INITIALIZER;
#endif

typedef struct {
    uint32_t tick, order;
    uint16_t value;
    uint8_t channel, type;
} audio_music_event_t;

typedef struct {
    audio_music_event_t *events;
    size_t count, capacity, cursor;
    uint16_t track_id, tick_division;
    uint64_t tick_fp;
    uint32_t last_note[16];
    uint8_t volume[16], pan[16], expression[16], program[16];
    uint8_t mono[16];
    uint8_t nrpn; /* CC 0x62: what CC 6 sets */
    uint16_t bend[16];
    /* Channel modulation LFO (FUN_3294): da92, daa8, daaa, daac, daae, dab0. */
    uint8_t mod_amount[16], mod_rate[16], mod_mode[16], mod_dir[16];
    int16_t mod_step[16], mod_value[16], mod_depth[16];
    ps2_audio_lfo_t vibrato[16], tremolo[16];
    ps2_audio_glide_t glide[16];
    uint8_t sequence_volume;
    uint16_t tempo; /* SOUNDCD per-timer-call accumulator step */
    uint16_t tick_mul, tick_div;
    uint64_t lfo_fp;
    int active;
    uint32_t playlist_tick;
    uint8_t automatic;
    uint32_t ended_ms;
} audio_music_t;

static audio_music_t music;
static uint8_t music_recent[4] = {8, 8, 8, 8};
static unsigned music_recent_cursor;
static unsigned music_candidate;
static uint32_t music_playlist_tick;
static void music_stop_playback(void);
/* 114C leaves it at 0x7f and each song sets its own; it is not lost between songs. */
static uint16_t music_reverb_depth = 0x7f00;

enum {
    MUSIC_NOTE_ON = PS2_MUSIC_NOTE_ON,
    MUSIC_NOTE_OFF = PS2_MUSIC_NOTE_OFF,
    MUSIC_PROGRAM = PS2_MUSIC_PROGRAM,
    MUSIC_CONTROL = PS2_MUSIC_CONTROL,
    MUSIC_BEND = PS2_MUSIC_BEND,
    MUSIC_TEMPO = PS2_MUSIC_TEMPO
};

/* SOUNDCD timer: HLINE source (15625 Hz PAL) compare 27, see FUN_76a0. */
#define MUSIC_TIMER_NUM 15625u
#define MUSIC_TIMER_DEN 27u
#define MUSIC_DEFAULT_STEP 0x68u

static const struct {
    uint16_t id;
    uint32_t offset, size;
} music_tracks[] = {
    {0x5000, 0x30, 0x8078}, {0x5001, 0x80d0, 0x4f92},
    {0x5002, 0xd090, 0x5640}, {0x5003, 0x126f0, 0x7637},
    {0x5004, 0x19d50, 0x5306}, {0x5005, 0x1f080, 0x3af5},
    {0x5006, 0x22ba0, 0x4284}, {0x5007, 0x26e50, 0x67b7},
};

static const struct {
    uint16_t cue;
    uint32_t sector, bytes, rate;
} original_streams[] = {
    /* SOUNDCD.IRX selects country=1 at startup; sector offsets are DATA.CAT-relative. */
    {0x3001, 0x180ae, 0x236920, 44100},
    {0x3002, 0x1851c, 0x3b6960, 44100},
    {0x3003, 0x1698f, 0x2fa1e0, 44100},
    {0x3004, 0x173b9, 0x2ef300, 44100},
    {0x3005, 0x17aed, 0x288020, 22050},
    {0x3006, 0x14df6, 0xa74940, 44100},
    {0x3007, 0x16960, 0x17160, 16000},
    {0x3008, 0x14d4b, 0x365c0, 44100},
    {0x3009, 0x14db8, 0x1e9a0, 44100},
    {0x300a, 0x162e0, 0x2b280, 44100},
    {0x300b, 0x16337, 0x4f5a0, 44100},
    {0x300c, 0x168e4, 0x3db40, 44100},
    {0x300d, 0x16f84, 0x46340, 44100},
    {0x300e, 0x17998, 0x28bc0, 44100},
    {0x300f, 0x179ea, 0x354e0, 44100},
    {0x3010, 0x17a55, 0x26560, 44100},
    {0x3011, 0x17aa2, 0x25140, 44100},
    {0x3012, 0x17ffe, 0x2d200, 44100},
    {0x3013, 0x18059, 0x2a4c0, 44100},
    {0x3014, 0x7d8, 0x31980, 44100},
    {0x3015, 0x83c, 0x3a440, 44100},
    {0x3016, 0x7a9, 0x17280, 44100},
    {0x3017, 0x163d6, 0x286ba0, 44100},
    {0x3018, 0x8b1, 0x46bc20, 44100},
    {0x3019, 0x1189, 0x30a820, 44100},
    {0x301a, 0x179f, 0x4e91e0, 44100},
    {0x301b, 0x2172, 0x1fc820, 44100},
    {0x301c, 0x256c, 0x3a2de0, 44100},
    {0x301d, 0x2cb2, 0x262680, 44100},
    {0x301e, 0x3177, 0x2ff960, 44100},
    {0x301f, 0x3777, 0x3301e0, 44100},
    {0x3020, 0x3dd8, 0x240a80, 44100},
    {0x3021, 0x425a, 0x254420, 44100},
    {0x3022, 0x4703, 0x3835e0, 44100},
    {0x3023, 0x4e0a, 0x362960, 44100},
    {0x3024, 0x54d0, 0x577300, 44100},
    {0x3025, 0x5fbf, 0x206280, 44100},
    {0x3026, 0x63cc, 0x37fd60, 44100},
    {0x3027, 0x6acc, 0x220820, 44100},
    {0x3028, 0x6f0e, 0x371b00, 44100},
    {0x3029, 0x75f2, 0x1f9f00, 44100},
    {0x302a, 0x79e6, 0x1d97a0, 44100},
    {0x302b, 0x7d99, 0x1adc20, 44100},
    {0x302c, 0x80f5, 0x27f560, 44100},
    {0x302d, 0x85f4, 0x2804c0, 44100},
    {0x302e, 0x8af5, 0x3adcc0, 44100},
    {0x302f, 0x9251, 0x4563a0, 44100},
    {0x3030, 0x9afe, 0x55e700, 44100},
    {0x3031, 0xa5bb, 0x2457a0, 44100},
    {0x3032, 0xaa46, 0x275b00, 44100},
    {0x3033, 0xaf32, 0x1e79e0, 44100},
    {0x3034, 0xb302, 0x28f160, 44100},
    {0x3035, 0xb821, 0x22f4c0, 44100},
    {0x3036, 0xbc80, 0x2ae960, 44100},
    {0x3037, 0xc1de, 0x3031e0, 44100},
    {0x3038, 0xc7e5, 0x3f5280, 44100},
    {0x3039, 0xcfd0, 0x24cde0, 44100},
    {0x303a, 0xd46a, 0x37d420, 44100},
    {0x303b, 0xdb65, 0x338280, 44100},
    {0x303c, 0xe1d6, 0x372560, 44100},
    {0x303d, 0xe8bb, 0x1b0a80, 44100},
    {0x303e, 0xec1d, 0x298160, 44100},
    {0x303f, 0xf14e, 0x2095e0, 44100},
    {0x3040, 0xf561, 0x321020, 44100},
    {0x3041, 0xfba4, 0x1d9280, 44100},
    {0x3042, 0xff57, 0x27ad60, 44100},
    {0x3043, 0x1044d, 0x2b69e0, 44100},
    {0x3044, 0x109bb, 0x3753a0, 44100},
    {0x3045, 0x110a6, 0x278420, 44100},
    {0x3046, 0x11597, 0x24af00, 44100},
    {0x3047, 0x11a2d, 0x2be560, 44100},
    {0x3048, 0x11faa, 0x272cc0, 44100},
    {0x3049, 0x12490, 0x125280, 44100},
    {0x304a, 0x126db, 0x117560, 44100},
    {0x304b, 0x1290a, 0x19acc0, 44100},
    {0x304c, 0x12c40, 0x19b700, 44100},
    {0x304d, 0x12f77, 0x134960, 44100},
    {0x304e, 0x131e1, 0x1478c0, 44100},
    {0x304f, 0x13471, 0x167b00, 44100},
    {0x3050, 0x13741, 0x162de0, 44100},
    {0x3051, 0x13a07, 0x24e280, 44100},
    {0x3052, 0x13ea4, 0x14d560, 44100},
    {0x3053, 0x1413f, 0x1a7fa0, 44100},
    {0x3054, 0x1448f, 0x17e300, 44100},
    {0x3055, 0x1478c, 0x2df1e0, 44100},
    {0x3200, 0x77d, 0xa750, 22050},
    {0x3201, 0x792, 0xb1e0, 22050},
    {0x3202, 0x766, 0xb0c0, 22050},
};

static void music_reset(void) {
    music_stop_playback();
    free(music.events);
    memset(&music, 0, sizeof(music));
}

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static uint32_t rd16(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

static int audio_error(const char *message) {
    fprintf(stderr, "ps2_audio: %s\n", message);
    return -1;
}

static int audio_read(uint32_t offset, void *out, size_t size) {
    int result = -1;
    uint8_t *dst = out;
#ifdef _arch_dreamcast
    mutex_lock(&audio_file_lock);
#endif
    if(audio.file_fd < 0 || offset > audio.file_size || size > audio.file_size - offset)
        goto done;
    while(size != 0) {
        size_t pos, take;
        if(audio_read_size == 0 || offset < audio_read_offset ||
           offset - audio_read_offset >= audio_read_size) {
            uint32_t base = offset & ~(AUDIO_READ_BYTES - 1u);
            size_t want = audio.file_size - base, filled = 0;
            if(want > AUDIO_READ_BYTES)
                want = AUDIO_READ_BYTES;
            audio_read_size = 0;
            if(lseek(audio.file_fd, (off_t)base, SEEK_SET) != (off_t)base)
                goto done;
            /* Both the file offset and destination must be DMA aligned.
               A raw read into an unaligned decoder buffer still reads sector by sector. */
            while(filled < want) {
                ssize_t got = read(audio.file_fd, audio_read_buffer + filled, want - filled);
                if(got < 0 && errno == EINTR)
                    continue;
                if(got <= 0)
                    goto done;
                filled += (size_t)got;
            }
            audio_read_offset = base;
            audio_read_size = filled;
        }
        pos = offset - audio_read_offset;
        take = audio_read_size - pos;
        if(take > size)
            take = size;
        memcpy(dst, audio_read_buffer + pos, take);
        dst += take;
        offset += (uint32_t)take;
        size -= take;
    }
    result = 0;
done:
#ifdef _arch_dreamcast
    mutex_unlock(&audio_file_lock);
#endif
    return result;
}

static void backend_reset(void);
static void music_reset(void);

void ps2_audio_close(void) {
    music_reset();
    backend_reset();
    for(unsigned i = 0; i < AUDIO_BANKS; ++i) {
        free(audio.hd[i]);
        audio.hd[i] = NULL;
    }
    if(audio.file_fd >= 0)
        close(audio.file_fd);
    memset(&audio, 0, sizeof(audio));
    audio.file_fd = -1;
    audio_read_size = 0;
}

static int audio_index_bank(unsigned bank) {
    const audio_bank_t *b = &audio_banks[bank];
    uint8_t *sdt = NULL;
    uint32_t total, pos;
    int result = -1;

    audio.hd[bank] = malloc(b->hd_size);
    if(bank < AUDIO_EFFECT_BANKS) {
        sdt = malloc(b->sdt_size);
        if(sdt == NULL)
            return audio_error("out of memory");
    }
    if(audio.hd[bank] == NULL ||
       (bank < AUDIO_EFFECT_BANKS &&
        audio_read(b->sdt_offset, sdt, b->sdt_size) != 0) ||
       audio_read(b->hd_offset, audio.hd[bank], b->hd_size) != 0) {
        audio_error("cannot read catalog");
        goto done;
    }
    if(memcmp(audio.hd[bank], "IECSsreV", 8) != 0 ||
       rd32(audio.hd[bank] + 0x1c) != b->hd_size ||
       rd32(audio.hd[bank] + 0x20) != b->bd_size) {
        audio_error("DATA.CAT is not the original sound catalog");
        goto done;
    }
    if(bank == AUDIO_EFFECT_BANKS) {
        result = 0;
        goto done;
    }
    if(memcmp(sdt, "SdDt", 4) != 0 || rd32(sdt + 4) != 8 ||
       rd32(sdt + 12) != b->sdt_size || b->sdt_size < 16 ||
       ((b->sdt_size - 16u) & 31u) != 0) {
        audio_error("invalid SdDt section");
        goto done;
    }
    total = b->sdt_size;
    for(pos = 16; pos < total; pos += 32) {
        audio_key_t *key;
        if(total - pos < 32 || memcmp(sdt + pos, "tvag", 4) != 0 ||
           rd32(sdt + pos + 4) != 0x18) {
            audio_error("invalid SdDt cue record");
            goto done;
        }
        if(audio.key_count >= AUDIO_MAX_KEYS) {
            audio_error("too many cues");
            goto done;
        }
        key = &audio.keys[audio.key_count++];
        key->key = rd32(sdt + pos + 8);
        key->bank = (uint8_t)bank;
        /* program (+0x10) is always 0 in the shared banks; note selects the split. */
        key->note = sdt[pos + 0x11];
        key->volume = sdt[pos + 0x12];
    }
    result = 0;
done:
    free(sdt);
    return result;
}

static int audio_read_sound_cues(const char *elf_path) {
    uint8_t bytes[20];
    int status = -1;
    FILE *elf = elf_path != NULL ? fopen(elf_path, "rb") : NULL;
    if(elf == NULL)
        return audio_error("cannot open AGE2.ELF sound table");
    /* 25D060 indexes this executable's u32 cue table by Genie sample ID. */
    if(fread(bytes, 1, sizeof(bytes), elf) != sizeof(bytes) ||
       memcmp(bytes, "\x7f" "ELF\x01\x01", 6) != 0 ||
       rd16(bytes + 16) != 2 || rd16(bytes + 18) != 8 ||
       fseek(elf, AUDIO_SOUND_ID_TABLE, SEEK_SET) != 0)
        goto done;
    for(size_t i = 0; i < AUDIO_SOUND_ID_COUNT; ++i) {
        uint32_t cue;
        if(fread(bytes, 1, 4, elf) != 4)
            goto done;
        cue = rd32(bytes);
        if(cue > UINT16_MAX)
            goto done;
        audio.sound_cues[i] = (uint16_t)cue;
    }
    if(audio.sound_cues[5011 - AUDIO_SOUND_ID_FIRST] == 0x4103 &&
       audio.sound_cues[5755 - AUDIO_SOUND_ID_FIRST] == 0x453A)
        status = 0;
done:
    fclose(elf);
    return status == 0 ? 0 : audio_error("invalid AGE2.ELF sound table");
}

int ps2_audio_open(const char *path, const char *elf_path) {
    uint8_t header[0x34], sdt_header[16];
    uint32_t bd_offset = 0x14du * AUDIO_SECTOR;
    off_t file_size;

    ps2_audio_close();
    audio.file_fd = open(path, O_RDONLY);
    if(audio.file_fd < 0)
        return audio_error("cannot open DATA.CAT");
    file_size = lseek(audio.file_fd, 0, SEEK_END);
    if(file_size <= 0 || (uint64_t)file_size > UINT32_MAX ||
       lseek(audio.file_fd, 0, SEEK_SET) != 0) {
        ps2_audio_close();
        return audio_error("invalid DATA.CAT file size");
    }
    audio.file_size = (uint32_t)file_size;
    for(unsigned i = 0; i < AUDIO_BANKS; ++i) {
        audio_bank_t *b = &audio_banks[i];
        if(audio_read(b->hd_offset, header, sizeof(header)) != 0 ||
           memcmp(header, "IECSsreV", 8) != 0) {
            audio_error("missing IECS bank header");
            goto invalid_catalog;
        }
        b->hd_size = rd32(header + 0x1c);
        b->bd_size = rd32(header + 0x20);
        if(b->hd_size < sizeof(header) || b->hd_size > 0x10000u ||
           b->bd_size == 0 || b->bd_size > 0x100000u)
            {
                audio_error("invalid IECS bank sizes");
                goto invalid_catalog;
            }
        if(i < AUDIO_EFFECT_BANKS) {
            if(audio_read(b->sdt_offset, sdt_header, sizeof(sdt_header)) != 0 ||
               memcmp(sdt_header, "SdDt", 4) != 0) {
                audio_error("missing SdDt bank header");
                goto invalid_catalog;
            }
            b->sdt_size = rd32(sdt_header + 12);
            if(b->sdt_size < 16 || b->sdt_size > 0x1000u) {
                audio_error("invalid SdDt size");
                goto invalid_catalog;
            }
            b->bd_offset = bd_offset;
            bd_offset = (bd_offset + b->bd_size + AUDIO_SECTOR - 1u) &
                        ~(AUDIO_SECTOR - 1u);
        } else {
            b->bd_offset = bd_offset;
        }
    }
    if(audio_read_sound_cues(elf_path) < 0) {
        ps2_audio_close();
        return -1;
    }
    if(audio_banks[AUDIO_EFFECT_BANKS].bd_offset != 0x3b3000u) {
        audio_error("unexpected instrument bank offset");
        goto invalid_catalog;
    }
    for(unsigned i = 0; i < AUDIO_BANKS; ++i) {
        if(audio_index_bank(i) != 0) {
            ps2_audio_close();
            return -1;
        }
    }
    audio.open = 1;
    return 0;

invalid_catalog:
    ps2_audio_close();
    return audio_error("invalid DATA.CAT bank directory");
}

int ps2_audio_volume_of(uint32_t sound_id) {
    if((sound_id >= 0x4000u && sound_id <= 0x4FFFu) ||
       (sound_id >= 5000u && sound_id <= 0x1963u && ps2_audio_cue_from_id(sound_id) == 0x3100))
        return 0x50;
    return 127;
}

int ps2_audio_repeated(uint32_t cue, uint32_t now_ms) {
    static struct { uint32_t cue, ms; } last[32];
    static unsigned next;
    for(unsigned i = 0; i < 32; ++i)
        if(last[i].cue == cue && now_ms - last[i].ms < 262u)
            return 1;
    last[next].cue = cue;
    last[next].ms = now_ms;
    next = (next + 1u) % 32u;
    return 0;
}

uint32_t ps2_audio_clock_ms(void) {
#ifdef _arch_dreamcast
    return (uint32_t)timer_ms_gettime64();
#else
    static uint32_t now;
    return now += 1000u;
#endif
}

int32_t ps2_audio_cue_from_id(uint32_t sound_id) {
    if(sound_id >= 0x4000u && sound_id <= 0x4fffu)
        return (int32_t)sound_id;
    if(!audio.open || sound_id < AUDIO_SOUND_ID_FIRST ||
       sound_id - AUDIO_SOUND_ID_FIRST >= AUDIO_SOUND_ID_COUNT)
        return -1;
    uint16_t cue = audio.sound_cues[sound_id - AUDIO_SOUND_ID_FIRST];
    return cue != 0 ? (int32_t)cue : -1;
}

int ps2_audio_is_open(void) {
    return audio.open;
}

/* Chunk entry: tag(8) size count then u32 offsets from the chunk start. */
static const uint8_t *audio_entry(const uint8_t *hd, uint32_t hd_size, uint32_t chunk,
                                  uint32_t index, uint32_t need) {
    uint32_t first, count, off;
    if(chunk == 0 || chunk + 20 > hd_size)
        return NULL;
    first = rd32(hd + chunk + 16);
    if(first < 20 || first > hd_size - chunk)
        return NULL;
    count = (first - 16) / 4;
    if(index >= count)
        return NULL;
    off = rd32(hd + chunk + 16 + index * 4);
    if(off > hd_size - chunk || need > hd_size - chunk - off)
        return NULL;
    return hd + chunk + off;
}

static int audio_resolve_note_in_bank(unsigned bank_index, unsigned program,
                                      unsigned note, unsigned velocity,
                                      uint8_t cue_volume,
                                      ps2_audio_sample_t *out) {
    const audio_bank_t *bank = &audio_banks[bank_index];
    const uint8_t *hd = audio.hd[bank_index];
    const uint8_t *prog, *split = NULL, *sset, *smpl = NULL, *vagi;
    uint32_t prog_chunk = rd32(hd + 0x24);
    uint32_t sset_chunk = rd32(hd + 0x28);
    uint32_t smpl_chunk = rd32(hd + 0x2c);
    uint32_t vagi_chunk = rd32(hd + 0x30);
    uint32_t splits, count, vagi_index, offset, end, i;

    if(note > 127 || velocity > 127)
        return -1;
    prog = audio_entry(hd, bank->hd_size, prog_chunk, program, 0x24);
    if(prog == NULL)
        return 0;
    splits = prog[4];
    if(splits > 128 ||
       (size_t)(prog - hd) + 0x24 + (size_t)splits * 0x14 > bank->hd_size)
        return audio_error("invalid program splits");
    for(i = 0; i < splits; ++i) {
        const uint8_t *candidate = prog + 0x24 + i * 0x14;
        if(candidate[2] <= note && note <= candidate[4]) {
            split = candidate;
            break;
        }
    }
    if(split == NULL)
        return 0;
    sset = audio_entry(hd, bank->hd_size, sset_chunk, rd16(split), 4);
    if(sset == NULL)
        return audio_error("invalid Sset entry");
    count = sset[3];
    if(count == 0)
        return 0;
    if(count > 64 || (size_t)(sset - hd) + 4u + (size_t)count * 2u > bank->hd_size)
        return audio_error("invalid Sset sample list");
    for(i = 0; i < count; ++i) {
        const uint8_t *candidate = audio_entry(
            hd, bank->hd_size, smpl_chunk, rd16(sset + 4 + i * 2), 0x2a);
        if(candidate == NULL)
            return audio_error("invalid Smpl entry");
        if(candidate[2] <= velocity && velocity <= candidate[4]) {
            smpl = candidate;
            break;
        }
    }
    if(smpl == NULL)
        return 0;
    vagi_index = rd16(smpl);
    vagi = audio_entry(hd, bank->hd_size, vagi_chunk, vagi_index, 8);
    if(vagi == NULL)
        return audio_error("invalid Vagi entry");
    offset = rd32(vagi);
    end = bank->bd_size;
    for(i = 0;; ++i) {
        const uint8_t *other = audio_entry(hd, bank->hd_size, vagi_chunk, i, 8);
        uint32_t other_offset;
        if(other == NULL)
            break;
        other_offset = rd32(other);
        if(other_offset > offset && other_offset < end)
            end = other_offset;
    }
    if(offset >= end || ((end - offset) & 15u) != 0)
        return audio_error("invalid sample extent");

    memset(out, 0, sizeof(*out));
    out->file_offset = bank->bd_offset + offset;
    out->bytes = end - offset;
    out->rate = rd16(vagi + 4);
    out->note = (int32_t)note;
    out->center = smpl[0x0b];
    out->center_fine = smpl[0x0c];
    out->sample_pan = smpl[0x0d];
    out->sample_volume = smpl[0x10];
    out->reverb = (smpl[0x29] & 0x10) != 0;
    out->adsr1 = (uint16_t)rd16(smpl + 0x12);
    out->adsr2 = (uint16_t)rd16(smpl + 0x14);
    out->program_volume = prog[6];
    out->program_pan = prog[7];
    out->transpose = (int8_t)((int8_t)prog[8] + (int8_t)split[0x12]);
    out->fine = (int8_t)((int8_t)prog[9] + (int8_t)split[0x13]);
    out->bend_down = (uint8_t)(rd16(split + 6) >> 7);
    out->bend_up = (uint8_t)(rd16(split + 8) >> 7);
    out->velocity_curve = sset[0];
    out->cue_volume = cue_volume;
    out->bank = (uint8_t)bank_index;
    out->key_index = (uint8_t)vagi_index;
    return 1;
}

static int audio_resolve_cue_bank(uint32_t cue, unsigned selected_bank,
                                  ps2_audio_sample_t *out) {
    size_t i;
    for(i = 0; i < audio.key_count; ++i) {
        const audio_key_t *key = &audio.keys[i];
        if(key->key == cue && (selected_bank >= AUDIO_EFFECT_BANKS ||
                               key->bank == selected_bank))
            return audio_resolve_note_in_bank(key->bank, 0, key->note, 64,
                                              key->volume, out);
    }
    return 0;
}

int ps2_audio_resolve(uint32_t cue, ps2_audio_sample_t *out) {
    if(!audio.open || out == NULL)
        return -1;
    return audio_resolve_cue_bank(cue, AUDIO_EFFECT_BANKS, out);
}

int ps2_audio_resolve_civ(uint32_t cue, unsigned civilization,
                          ps2_audio_sample_t *out) {
    /* 188A90 selects 0x1010 + bank; startup loads bank 3 by default. */
    static const uint8_t voice_banks[] = {3, 3, 7, 8, 8, 9, 6, 4, 11, 12, 13, 14, 10, 5};
    if(!audio.open || out == NULL || civilization >= sizeof(voice_banks))
        return audio_error("invalid civilization or unopened sound catalog");
    if(cue < 0x4500u || cue > 0x453du)
        return ps2_audio_resolve(cue, out);
    return audio_resolve_cue_bank(cue, voice_banks[civilization], out);
}

int ps2_audio_resolve_note(unsigned program, unsigned note, unsigned velocity,
                           ps2_audio_sample_t *out) {
    if(!audio.open || out == NULL)
        return -1;
    return audio_resolve_note_in_bank(AUDIO_EFFECT_BANKS, program, note,
                                      velocity, 127, out);
}

/* SDSTR plays the first extent once and loops the second in two channels. */
static const struct {
    uint32_t lead_sector, lead_bytes, body_sector, body_bytes;
} intro_stream = {0x17011, 0x1dac0, 0x1704d, 0x1b5b80};

int ps2_audio_stream_resolve(uint16_t cue, ps2_audio_stream_t *out) {
    if(!audio.open || out == NULL)
        return -1;
    memset(out, 0, sizeof(*out));
    if(cue == 0x3000) {
        uint32_t lead = intro_stream.lead_sector * AUDIO_SECTOR;
        uint32_t body = intro_stream.body_sector * AUDIO_SECTOR;
        if(lead > audio.file_size || intro_stream.lead_bytes > audio.file_size - lead ||
           body > audio.file_size || intro_stream.body_bytes > audio.file_size - body)
            return audio_error("invalid original stream extent");
        out->lead_offset = lead;
        out->lead_bytes = intro_stream.lead_bytes;
        out->file_offset = body;
        out->bytes = intro_stream.body_bytes;
        out->rate = 44100;
        out->channels = 2;
        return 1;
    }
    for(size_t i = 0; i < sizeof(original_streams) / sizeof(original_streams[0]); ++i) {
        uint32_t offset = original_streams[i].sector * AUDIO_SECTOR;
        if(original_streams[i].cue != cue)
            continue;
        if(offset > audio.file_size ||
           original_streams[i].bytes > audio.file_size - offset ||
           (original_streams[i].bytes & (cue < 0x3200u ? 31u : 15u)) != 0)
            return audio_error("invalid original stream extent");
        out->file_offset = offset;
        out->bytes = original_streams[i].bytes;
        out->rate = original_streams[i].rate;
        out->channels = cue < 0x3200u ? 2 : 1;
        return 1;
    }
    return 0;
}

static int music_event_add(uint32_t tick, uint8_t channel, uint8_t type,
                           uint16_t value) {
    audio_music_event_t *event;
    if(music.count >= 65536u)
        return audio_error("KDT1 event limit exceeded");
    if(music.count == music.capacity) {
        size_t capacity = music.capacity == 0 ? 512u : music.capacity * 2u;
        if(capacity > 65536u)
            capacity = 65536u;
        event = realloc(music.events, capacity * sizeof(*event));
        if(event == NULL)
            return audio_error("out of memory parsing KDT1");
        music.events = event;
        music.capacity = capacity;
    }
    event = &music.events[music.count];
    event->tick = tick;
    event->order = (uint32_t)music.count;
    event->channel = channel;
    event->type = type;
    event->value = value;
    ++music.count;
    return 0;
}

static int music_event_compare(const void *left, const void *right) {
    const audio_music_event_t *a = left, *b = right;
    if(a->tick != b->tick)
        return a->tick < b->tick ? -1 : 1;
    return a->order < b->order ? -1 : a->order > b->order;
}

static int music_parse_track(const uint8_t *data, size_t size) {
    uint32_t file_size;
    uint16_t tick_division, track_count;
    uint16_t track_sizes[32];
    size_t pos, i, total_track_bytes = 0;

    if(data == NULL || size < 0x10 || memcmp(data, "KDT1", 4) != 0)
        return audio_error("invalid KDT1 header");
    file_size = rd32(data + 4);
    tick_division = (uint16_t)rd16(data + 8);
    track_count = (uint16_t)rd16(data + 0x0c);
    if(file_size > size || file_size < 0x10 || tick_division == 0 ||
       track_count == 0 || track_count > 32 ||
       0x10u + (size_t)track_count * 2u > file_size)
        return audio_error("invalid KDT1 dimensions");
    for(i = 0; i < track_count; ++i) {
        track_sizes[i] = (uint16_t)rd16(data + 0x10 + i * 2);
        total_track_bytes += track_sizes[i];
    }
    pos = 0x10u + (size_t)track_count * 2u;
    if(total_track_bytes > file_size - pos)
        return audio_error("KDT1 tracks exceed sequence bounds");
    music.tick_division = tick_division;

    for(i = 0; i < track_count; ++i) {
        size_t cursor = pos, end = pos + track_sizes[i];
        uint32_t last_note[16];
        uint32_t tick = 0;
        unsigned channel = 0;
        int running = 0;
        for(unsigned c = 0; c < 16; ++c)
            last_note[c] = UINT32_MAX;

        while(cursor < end) {
            uint8_t code;
            if(!running) {
                uint32_t delta = 0;
                unsigned length = 0;
                do {
                    if(cursor >= end || length++ >= 5)
                        return audio_error("invalid KDT1 delta time");
                    code = data[cursor++];
                    if(delta > (UINT32_MAX >> 7))
                        return audio_error("KDT1 delta time overflow");
                    delta = (delta << 7) | (code & 0x7fu);
                } while(code & 0x80u);
                if(UINT32_MAX - tick < delta)
                    return audio_error("KDT1 tick overflow");
                tick += delta;
                running = 1;
                if(cursor >= end)
                    break;
            }
            code = data[cursor];
            if(code & 0x80u) {
                unsigned command = code & 0x7fu;
                uint8_t parameter = 0;
                cursor++;
                if(command == 0x4a || command == 0x4b) {
                    if(last_note[channel] != UINT32_MAX &&
                       music_event_add(tick, (uint8_t)channel, MUSIC_NOTE_OFF,
                                       (uint16_t)last_note[channel]) < 0)
                        return -1;
                    running = command == 0x4b;
                    continue;
                }
                if(cursor >= end)
                    return audio_error("truncated KDT1 command");
                parameter = data[cursor++];
                running = (parameter & 0x80u) != 0;
                parameter &= 0x7fu;
                /* FUN_8d40: 0x46 channel, 0x47 timer step, 0x48 bend MSB,
                 * 0x49 program, 0x7f end; every other command is a CC. */
                if(command == 0x46) {
                    channel = parameter & 0x0fu;
                } else if(command == 0x7f) {
                    break;
                } else if(command == 0x49) {
                    if(music_event_add(tick, (uint8_t)channel, MUSIC_PROGRAM,
                                       parameter) < 0)
                        return -1;
                } else if(command == 0x47) {
                    if(music_event_add(tick, (uint8_t)channel, MUSIC_TEMPO,
                                       (uint16_t)(parameter * 2u + 2u)) < 0)
                        return -1;
                } else if(command == 0x48) {
                    if(music_event_add(tick, (uint8_t)channel, MUSIC_BEND,
                                       (uint16_t)(parameter << 7)) < 0)
                        return -1;
                } else if(music_event_add(tick, (uint8_t)channel, MUSIC_CONTROL,
                                          (uint16_t)(command | (parameter << 8))) < 0) {
                    return -1;
                }
            } else {
                uint8_t note, velocity;
                if(cursor + 1 >= end)
                    return audio_error("truncated KDT1 note");
                note = data[cursor++] & 0x7fu;
                velocity = data[cursor++];
                running = (velocity & 0x80u) != 0;
                velocity &= 0x7fu;
                if(velocity == 0) {
                    if(music_event_add(tick, (uint8_t)channel, MUSIC_NOTE_OFF,
                                       note) < 0)
                        return -1;
                } else if(music_event_add(tick, (uint8_t)channel, MUSIC_NOTE_ON,
                                          (uint16_t)(note | (velocity << 8))) < 0) {
                    return -1;
                }
                last_note[channel] = note;
            }
        }
        pos = end;
    }
    qsort(music.events, music.count, sizeof(*music.events), music_event_compare);
    return 0;
}

#ifdef _arch_dreamcast
static int audio_ensure_snd(void);
static void music_prewarm_track(void);
#endif

int ps2_audio_music_start(uint16_t track_id) {
    uint8_t *data;
    size_t i;
    const uint32_t sequence_base = 0;

    if(!audio.open)
        return audio_error("music requested before DATA.CAT open");
    for(i = 0; i < sizeof(music_tracks) / sizeof(music_tracks[0]); ++i)
        if(music_tracks[i].id == track_id)
            break;
    if(i == sizeof(music_tracks) / sizeof(music_tracks[0]))
        return audio_error("unknown KDT1 music track");
    music_reset();
    data = malloc(music_tracks[i].size);
    if(data == NULL)
        return audio_error("out of memory loading KDT1");
    if(audio_read(sequence_base + music_tracks[i].offset, data,
                  music_tracks[i].size) != 0) {
        free(data);
        return audio_error("cannot read KDT1 music");
    }
    if(music_parse_track(data, music_tracks[i].size) != 0) {
        free(data);
        music_reset();
        return -1;
    }
    free(data);
#ifdef _arch_dreamcast
    if(audio_ensure_snd() != 0)
        return -1;
    if(aica_reverb_start() == 0)
        aica_reverb_set_depth(music_reverb_depth);
#endif
    music.track_id = track_id;
    music.tempo = MUSIC_DEFAULT_STEP;
    music.sequence_volume = 127;
    /* FUN_9040 delta normalisation: file ticks per sequencer tick. */
    music.tick_mul = 1;
    music.tick_div = 1;
    switch(music.tick_division) {
    case 0x30: music.tick_mul = 10; music.tick_div = 4; break;
    case 0x60: music.tick_mul = 5; music.tick_div = 4; break;
    case 0xc0: case 0xf0: music.tick_div = 2; break;
    case 0x120: case 0x168: music.tick_div = 3; break;
    case 0x180: case 0x1e0: music.tick_div = 4; break;
    case 0x300: case 0x3c0: music.tick_div = 8; break;
    default: break;
    }
    for(i = 0; i < 16; ++i) {
        music.volume[i] = 127;
        music.pan[i] = 64;
        music.expression[i] = 127;
        music.program[i] = 0;
        music.bend[i] = 0x2000;
        music.glide[i].last = 0x3c; /* 38C4 */
        music.last_note[i] = UINT32_MAX;
    }
    music.active = 1;
#ifdef _arch_dreamcast
    music_prewarm_track();
    printf("ps2_audio: KDT1 track 0x%04x (%lu events)\n",
           track_id, (unsigned long)music.count);
#endif
    return 0;
}

int ps2_audio_music_start_game(uint32_t clock_tick) {
    uint8_t eligible[8];
    unsigned available = 8;
    memset(eligible, 1, sizeof(eligible));
    for(unsigned i = 0; i < 4u; ++i) {
        if(music_recent[i] < 8u && eligible[music_recent[i]]) {
            eligible[music_recent[i]] = 0;
            --available;
        }
    }
    if(available == 0)
        return audio_error("no eligible KDT1 playlist track");
    uint32_t elapsed = clock_tick - music_playlist_tick;
    music_playlist_tick = clock_tick;
    /* SOUNDCD advances past recent tracks each vblank; skip complete cycles. */
    unsigned steps = elapsed != 0 ? (elapsed - 1u) % available + 1u : 0;
    while(steps-- > 0)
        do {
            music_candidate = (music_candidate + 1u) & 7u;
        } while(!eligible[music_candidate]);
    while(!eligible[music_candidate])
        music_candidate = (music_candidate + 1u) & 7u;
    uint16_t cue = (uint16_t)(0x5000u + music_candidate);
    if(ps2_audio_music_start(cue) < 0)
        return -1;
    music_recent[music_recent_cursor] = (uint8_t)music_candidate;
    music_recent_cursor = (music_recent_cursor + 1u) & 3u;
    music.automatic = 1;
    music.playlist_tick = clock_tick;
    return cue;
}

int ps2_audio_music_next(void) {
    uint16_t next;
    if(!music.active || music.track_id < 0x5000u || music.track_id > 0x5007u)
        return audio_error("no active KDT1 music track");
    if(music.automatic) {
#ifdef _arch_dreamcast
        uint32_t tick = (uint32_t)(timer_ms_gettime64() * PS2_AUDIO_VBLANKS / 1000u);
#else
        uint32_t tick = music.playlist_tick + 1u;
#endif
        return ps2_audio_music_start_game(tick);
    }
    next = music.track_id == 0x5007u ? 0x5000u : music.track_id + 1u;
    return ps2_audio_music_start(next) == 0 ? next : -1;
}

void ps2_audio_music_stop(void) {
    music_reset();
}

size_t ps2_audio_music_event_count(void) {
    return music.count;
}

size_t ps2_audio_music_event_type_count(unsigned type) {
    size_t count = 0;
    for(size_t i = 0; i < music.count; ++i)
        count += music.events[i].type == type;
    return count;
}

/* 4F78 case 0x10: NRPN 16 is the depth of the echo, the same on both sides. */
static int music_reverb_control(unsigned control, unsigned value) {
    if(control == 0x62)
        music.nrpn = (uint8_t)value;
    else if(control == 0x06 && music.nrpn == 0x10) {
        music_reverb_depth = (uint16_t)(value << 8);
        return 1;
    }
    return 0;
}

unsigned ps2_audio_music_reverb_depth(void) {
    return music_reverb_depth;
}

unsigned ps2_audio_music_tempo_step(void) {
    return music.tempo;
}

static uint32_t music_tick_now(void) {
    uint64_t den = (uint64_t)MUSIC_TIMER_DEN * 1000u * 256u * music.tick_mul;
    return den == 0 ? 0 : (uint32_t)(music.tick_fp / den);
}

static void music_advance_clock(uint32_t dt_ms) {
    /* acc += step per 578.7 Hz timer call; each carry is one sequencer tick. */
    music.tick_fp += (uint64_t)dt_ms * MUSIC_TIMER_NUM * music.tempo * music.tick_div;
    music.lfo_fp += (uint64_t)dt_ms * MUSIC_TIMER_NUM;
}

uint32_t ps2_audio_music_current_tick(void) {
    return music_tick_now();
}

int32_t ps2_audio_bend_units(const ps2_audio_sample_t *sample, unsigned bend) {
    if(bend < 0x2000u)
        return -(int32_t)(((int32_t)sample->bend_down * (int32_t)(0x2000u - bend)) >> 6);
    return ((int32_t)sample->bend_up * (int32_t)(bend - 0x2000u)) >> 6;
}

void ps2_audio_lfo_set(ps2_audio_lfo_t *lfo, unsigned which, unsigned value) {
    if(which == 0)
        lfo->delay = (uint8_t)(value << 1);
    else if(which == 1)
        lfo->rate = (uint8_t)value;
    else if(which == 2) {
        lfo->depth = lfo->amount = (uint16_t)value;
        lfo->steps = 0;
    } else {
        lfo->steps = (uint8_t)value;
        if(value != 0 && lfo->depth != 0) {
            lfo->grow = (uint16_t)(lfo->depth / value);
            if(lfo->grow == 0)
                lfo->grow = 1;
        }
    }
}

void ps2_audio_lfo_start(ps2_audio_lfo_t *voice, const ps2_audio_lfo_t *channel) {
    *voice = *channel;
    voice->waited = voice->grown = voice->phase = 0;
    voice->amount = 0;
}

int ps2_audio_lfo_step(ps2_audio_lfo_t *lfo, unsigned shift) {
    int phase, wave, value;
    if(lfo->depth == 0)
        return 0;
    if(lfo->waited != lfo->delay) {
        ++lfo->waited;
        return 0;
    }
    if(lfo->grown < lfo->steps) {
        lfo->amount = (uint16_t)(lfo->grown == 0 ? lfo->grow : lfo->amount + lfo->grow);
        ++lfo->grown;
    } else
        lfo->amount = lfo->depth;
    lfo->phase = (uint8_t)(lfo->phase + lfo->rate);
    phase = lfo->phase < 128 ? lfo->phase : lfo->phase - 256;
    wave = phase < 0 ? -phase : phase;
    wave = wave <= 64 ? wave * 2 : 256 - wave * 2;
    value = (lfo->amount * wave) >> shift; /* towards zero */
    return phase < 0 ? -value : value;
}

unsigned ps2_audio_glide_note(ps2_audio_glide_t *glide, unsigned note) {
    unsigned from = glide->last;
    glide->now = 0;
    glide->last = (uint8_t)note;
    if(glide->time == 0)
        return note;
    if(from == note) {
        glide->step = 0;
        return note;
    }
    glide->up = from < note;
    glide->target = (uint16_t)((from < note ? note - from : from - note) * 0x80u);
    glide->step = (int16_t)(((unsigned)glide->target << 2) / glide->time);
    return from;
}

void ps2_audio_glide_step(ps2_audio_glide_t *glide) {
    int reached = glide->step + (glide->up ? glide->now : -glide->now);
    if(glide->time == 0)
        return;
    if(reached >= (int)glide->target)
        reached = glide->target;
    glide->now = (int16_t)(glide->up ? reached : -reached);
}

static unsigned velocity_square(unsigned v) {
    unsigned u = v * v, u1 = u / 127u;
    unsigned r = (u1 + ((u - u1) >> 1)) >> 6;
    return r == 0 ? 1 : r;
}

unsigned ps2_audio_velocity_curve(unsigned v, unsigned curve) {
    static const uint8_t table[10] = {0, 1, 2, 3, 4, 5, 0, 1, 2, 3};
    unsigned index = curve & 0x0fu;
    v &= 0x7fu;
    switch(index < 10 ? table[index] : 0) {
    case 1: return 0x80u - v;
    case 2: return velocity_square(v);
    case 3: return 0x80u - velocity_square(v);
    case 4: return 0x80u - velocity_square(0x80u - v);
    case 5: return velocity_square(0x80u - v);
    default: return v;
    }
}

static void audio_decode_adpcm_block(const uint8_t *blk, int *s1, int *s2,
                                      int16_t *out) {
    static const int f0[5] = {0, 60, 115, 98, 122};
    static const int f1[5] = {0, 0, -52, -55, -60};
    unsigned shift = blk[0] & 15, filter = blk[0] >> 4;
    if(shift > 12)
        shift = 9;
    if(filter > 4)
        filter = 0;
    for(unsigned i = 0; i < 28; ++i) {
        int nib = (blk[2 + i / 2] >> ((i & 1) * 4)) & 15;
        int v, s;
        if(nib & 8)
            nib -= 16;
        v = (nib * 4096) >> shift;
        s = v + ((*s1 * f0[filter] + *s2 * f1[filter] + 32) >> 6);
        s = s > 32767 ? 32767 : s < -32768 ? -32768 : s;
        *s2 = *s1;
        *s1 = s;
        out[i] = (int16_t)s;
    }
}

int ps2_audio_decode_adpcm_ex(const uint8_t *data, size_t bytes, int16_t **pcm,
                              uint32_t *frames, uint32_t *loop_start,
                              uint32_t *loop_end) {
    size_t blocks = bytes / 16, b;
    int16_t *out;
    int s1 = 0, s2 = 0;
    uint32_t n = 0;
    uint32_t loop_a = UINT32_MAX, loop_b = 0;

    if(data == NULL || pcm == NULL || frames == NULL || blocks == 0 ||
       (bytes & 15u) != 0 || blocks > 0x100000)
        return -1;
    out = malloc(blocks * 28 * sizeof(int16_t));
    if(out == NULL)
        return -1;
    for(b = 0; b < blocks; ++b) {
        const uint8_t *blk = data + b * 16;
        if((blk[1] & 4u) != 0 && loop_a == UINT32_MAX)
            loop_a = n;
        audio_decode_adpcm_block(blk, &s1, &s2, out + n);
        n += 28;
        if((blk[1] & 2u) != 0 && loop_a != UINT32_MAX)
            loop_b = n;
        if(blk[1] & 1)
            break;
    }
    *pcm = out;
    *frames = n;
    if(loop_start != NULL)
        *loop_start = loop_a;
    if(loop_end != NULL)
        *loop_end = loop_b;
    return 0;
}

int ps2_audio_decode_adpcm(const uint8_t *data, size_t bytes, int16_t **pcm,
                           uint32_t *frames) {
    return ps2_audio_decode_adpcm_ex(data, bytes, pcm, frames, NULL, NULL);
}

int ps2_audio_decode_full(const ps2_audio_sample_t *sample, int16_t **pcm,
                          uint32_t *frames, uint32_t *loop_start,
                          uint32_t *loop_end) {
    uint8_t *data;
    int result;

    if(sample == NULL || sample->bytes == 0 || sample->bytes > 0x400000)
        return -1;
    data = malloc(sample->bytes);
    if(data == NULL)
        return -1;
    if(audio_read(sample->file_offset, data, sample->bytes) != 0) {
        free(data);
        return audio_error("cannot read sample");
    }
    result = ps2_audio_decode_adpcm_ex(data, sample->bytes, pcm, frames,
                                       loop_start, loop_end);
    free(data);
    return result;
}

int ps2_audio_decode(const ps2_audio_sample_t *sample, int16_t **pcm,
                     uint32_t *frames) {
    return ps2_audio_decode_full(sample, pcm, frames, NULL, NULL);
}

/* AICA OCT/FNS floor is 44100 * 2^-8; KOS computes (freq << 10) in 32 bits. */
#define AUDIO_RATE_MIN 173.0
#define AUDIO_RATE_MAX 4000000.0

uint32_t ps2_audio_playback_rate(const ps2_audio_sample_t *sample) {
    double rate = (double)sample->rate *
                  pow(2.0, (double)(sample->note - sample->center) / 12.0);
    if(rate < AUDIO_RATE_MIN)
        rate = AUDIO_RATE_MIN;
    if(rate > AUDIO_RATE_MAX)
        rate = AUDIO_RATE_MAX;
    return (uint32_t)(rate + 0.5);
}

uint32_t ps2_audio_sample_ms(const ps2_audio_sample_t *sample) {
    return (uint32_t)((uint64_t)(sample->bytes / 16u) * 28u * 1000u /
                      ps2_audio_playback_rate(sample));
}

uint32_t ps2_audio_note_rate(const ps2_audio_sample_t *sample, int32_t pitch) {
    int32_t units = pitch + sample->fine;
    int32_t note, fine;
    double rate;
    if(units < 0)
        units = 0;
    note = sample->transpose + (units >> 7);
    fine = units & 0x7f;
    rate = (double)sample->rate *
           pow(2.0, ((double)(note - sample->center) +
                     (double)(fine - (int32_t)sample->center_fine) / 128.0) / 12.0);
    if(rate < AUDIO_RATE_MIN)
        rate = AUDIO_RATE_MIN;
    if(rate > AUDIO_RATE_MAX)
        rate = AUDIO_RATE_MAX;
    return (uint32_t)(rate + 0.5);
}

int ps2_audio_note_gain(uint8_t velocity, uint8_t volume, uint8_t expression,
                        uint8_t sample_volume, int master) {
    if(master <= 0)
        return 0;
    uint64_t scaled = (uint64_t)velocity * volume * expression * sample_volume *
                      (unsigned)(master > PS2_AUDIO_MASTER_MAX ? PS2_AUDIO_MASTER_MAX : master) * 255u;
    scaled /= 127ull * 127u * 127u * 127u * (unsigned)PS2_AUDIO_MASTER_MAX;
    return scaled > 255u ? 255 : (int)scaled;
}

/* 344120: what a position of a slider takes away, of 127. */
static int slider_attenuation(int master) {
    const int steps = master < 0 ? 50 : 50 - (master > 50 ? 50 : master);
    return steps == 50 ? 127 : steps * 5 / 2;
}

/* 220E90 gives the long streams (1E80, 1F80) 0x1B of attenuation for good: the
 * sliders only move 1E00 and 1F00. Here the slider of the music still turns
 * them down when it is under its first position (344120), and off. */
int ps2_audio_stream_level(int master) {
    enum { STREAM_LESS = 0x1b, FIRST_LESS = 0xf * 5 / 2 };
    const int slider = slider_attenuation(master);
    const int less = STREAM_LESS + (slider > FIRST_LESS ? slider - FIRST_LESS : 0);
    return slider == 127 || less >= 127 ? 0 : (127 - less) * 255 / 127;
}

/* SOUNDCD 3F2C: a free voice; if there is none, the first one that is fading
 * out; then the one with the same note; or none, and the note is not heard. */
int ps2_audio_music_voice_pick(const ps2_audio_voice_state_t *voices, int count,
                               unsigned channel, unsigned note) {
    for(int i = 0; i < count; ++i)
        if(voices[i].state == PS2_AUDIO_VOICE_FREE)
            return i;
    for(int i = 0; i < count; ++i)
        if(voices[i].state == PS2_AUDIO_VOICE_RELEASING)
            return i;
    for(int i = 0; i < count; ++i)
        if(voices[i].channel == channel && voices[i].note == note)
            return i;
    return -1;
}

int ps2_audio_effect_gain(const ps2_audio_sample_t *sample, int32_t pan, int32_t volume,
                          int master, int side[2], int *aica_pan) {
    const int less = slider_attenuation(master);
    const int voice = sample->program_volume * sample->sample_volume * 127 >> 7;
    int level, loud, quiet;
    volume = volume < 0 ? 0 : volume > 127 ? 127 : volume;
    pan = pan < 0 ? 0 : pan > 127 ? 127 : pan;
    level = sample->cue_volume * volume / 127 & 0x7f;
    side[0] = pan > 0x40 ? level * (0x80 - pan) >> 6 : level;
    side[1] = pan < 0x40 ? level * pan >> 6 : level;
    for(int i = 0; i < 2; ++i)
        side[i] = side[i] > less ? voice * (side[i] - less) >> 7 : 0;
    loud = side[0] > side[1] ? side[0] : side[1];
    quiet = side[0] > side[1] ? side[1] : side[0];
    *aica_pan = 0x80;
    if(loud != quiet) {
        int db = quiet > 0 ? (int)(20.0 * log10((double)loud / quiet) / 3.0 + 0.5) : 15;
        db = db > 15 ? 15 : db;
        if(db > 0)
            *aica_pan = side[0] > side[1] ? 0x7f - 8 * db : 0x80 + 8 * db;
    }
    return (loud * 255 + 8191) / 16383;
}

/* AICA decay times in ms to -96 dB per effective rate (2*R with KRS=0xF). */
static const float aica_decay_ms[64] = {
    100000, 100000, 118200, 101300, 88600, 70900, 59100, 50700, 44300, 35500,
    29600, 25300, 22200, 17700, 14800, 12700, 11100, 8900, 7400, 6300, 5500,
    4400, 3700, 3200, 2800, 2200, 1800, 1600, 1400, 1100, 920, 790, 690, 550,
    460, 390, 340, 270, 230, 200, 170, 140, 110, 98, 85, 68, 57, 49, 43, 34,
    28, 25, 22, 18, 14, 12, 11, 8.5f, 7.1f, 6.1f, 5.4f, 4.3f, 3.6f, 3.1f};

/* SPU2 envelope magnitude per 48 kHz sample for rate R (step 7-(R&3) up or
 * 8-(R&3) down, applied every 2^((R>>2)-11) samples or shifted left). */
static double spu_env_step(unsigned rate, int increasing) {
    int shift = (int)(rate >> 2) - 11;
    double step = increasing ? 7.0 - (rate & 3u) : 8.0 - (rate & 3u);
    return shift < 0 ? step * (double)(1u << -shift) : step / (double)(1u << shift);
}

/* Equivalent AICA -96 dB time: linear SPU segments matched at -40 dB
 * (x96/40), exponential segments by their dB slope (tau x 96/8.686). */
static double spu_decay_equivalent_ms(unsigned rate, int exponential) {
    double samples = 32768.0 / spu_env_step(rate, 0);
    return samples / 48.0 * (exponential ? 96.0 / 8.686 : 96.0 / 40.0);
}

static unsigned aica_rate_for(double target_ms) {
    unsigned best = 1;
    double best_error = 1e30;
    for(unsigned r = 1; r < 32; ++r) {
        double error = fabs(log(aica_decay_ms[r * 2] / target_ms));
        if(error < best_error) {
            best_error = error;
            best = r;
        }
    }
    return best;
}

void ps2_audio_aica_envelope(uint16_t adsr1, uint16_t adsr2,
                             ps2_audio_aica_envelope_t *out) {
    unsigned ar = (adsr1 >> 8) & 0x7fu, dr = (adsr1 >> 4) & 0x0fu;
    unsigned sl = adsr1 & 0x0fu, sr = (adsr2 >> 6) & 0x7fu;
    unsigned rr = adsr2 & 0x1fu, d1r = 0, d2r = 0, dl = 0, release;
    double level_db, attack;

    level_db = -20.0 * log10((double)(sl + 1u) / 16.0);
    dl = (unsigned)(level_db / 3.0 + 0.5);
    if(dl > 31u)
        dl = 31u;
    if(dl != 0)
        d1r = aica_rate_for(spu_decay_equivalent_ms(dr * 4u, 1));
    /* Decreasing sustain; 0x7f is "hold" and increasing sustain has no
     * AICA counterpart after decay (it starts at the sustain level). */
    if((adsr2 & 0x4000u) != 0 && sr != 0x7fu)
        d2r = aica_rate_for(spu_decay_equivalent_ms(sr, (adsr2 & 0x8000u) != 0));
    release = rr == 0 ? 31u :
              aica_rate_for(spu_decay_equivalent_ms(rr * 4u, (adsr2 & 0x20u) != 0));
    attack = ar == 0x7fu ? 0.0 :
             ((adsr1 & 0x8000u) != 0 ? 0x6000 + 0x2000 * 4.0 : 32768.0) /
             spu_env_step(ar, 1) / 48.0;
    out->reg16 = (uint16_t)((d2r << 11) | (d1r << 6) | 0x1fu);
    out->reg20 = (uint16_t)((0x0fu << 10) | (dl << 5) | release);
    out->attack_ms = attack < 8.0 ? 0 : attack > 10000.0 ? 10000u : (uint32_t)attack;
    /* Voice is freed once the AICA release passes about -60 dB. */
    out->release_ms = (uint32_t)(aica_decay_ms[release * 2] * 0.625f);
    if(out->release_ms > 4000u)
        out->release_ms = 4000u;
}

/* FUN_299c volume and pan, returning AICA TL (0.375 dB units) and DIPAN. */
void ps2_audio_kdt_levels(const ps2_audio_sample_t *sample, unsigned velocity,
                          unsigned volume, unsigned expression, unsigned pan,
                          unsigned sequence_volume, int master, int tremolo,
                          uint8_t *tl, uint8_t *dipan) {
    uint32_t level, left, right;
    int32_t position;
    int slider = 127 - slider_attenuation(master);
    unsigned curve = ps2_audio_velocity_curve(velocity, sample->velocity_curve);
    level = (127u * sequence_volume * expression * volume) >> 14;
    level = (level * sample->program_volume * sample->sample_volume) >> 14;
    level = (level * (uint32_t)slider) >> 7; /* 2198 */
    level = (level * (curve & 0x7fu)) >> 7;
    position = 64 + (int32_t)sample->program_pan + (int32_t)sample->sample_pan +
               (int32_t)(pan == 0 ? 1u : pan) - 0xc0;
    if(position < 0)
        position = 0;
    if(position > 127)
        position = 127;
    left = right = level;
    if(position < 0x40)
        right = (uint32_t)(position * (int32_t)level * 2) >> 7;
    else if(position != 0x40)
        left = ((0x40u - ((uint32_t)position & 0x3fu)) * level * 2u) >> 7;
    if(tremolo != 0) { /* 2518: a side that is silent stays so */
        uint32_t *side[2] = {&left, &right};
        for(unsigned i = 0; i < 2; ++i) {
            int32_t v = (int32_t)*side[i] + ((tremolo * slider) >> 7);
            int32_t top = (0x3fff * slider) >> 7;
            if(*side[i] != 0)
                *side[i] = (uint32_t)(v < 0 ? 0 : v > top ? top : v);
        }
    }
    {
        uint32_t loud = left > right ? left : right;
        uint32_t quiet = left > right ? right : left;
        double gain = (double)loud / 16383.0;
        double t = gain <= 0.0 ? 255.0 : -16.0 * log2(gain);
        unsigned steps = 15;
        if(quiet != 0) {
            double db = 20.0 * log10((double)loud / (double)quiet);
            steps = (unsigned)(db / 3.0 + 0.5);
            if(steps > 15u)
                steps = 15u;
        }
        *tl = (uint8_t)(t > 255.0 ? 255 : t < 0.0 ? 0 : (int)(t + 0.5));
        *dipan = (uint8_t)(steps == 0 ? 0 : left > right ? (0x10u | steps) : steps);
    }
}

typedef struct {
    ps2_audio_stream_t sample;
    uint32_t cursor, unread;
    uint32_t loop_cursor, loop_unread;
    uint8_t input[AUDIO_STREAM_INPUT_BYTES];
    size_t input_size, input_pos;
    int16_t block[2][28];
    size_t block_pos;
    int s1[2], s2[2], loop_s1, loop_s2;
    uint8_t loop_valid, loop_pending;
    int repeat;
    uint64_t remaining_frames;
} audio_stream_state_t;

static audio_stream_state_t stream_pcm;

static void audio_stream_begin(const ps2_audio_stream_t *sample, int repeat) {
    memset(&stream_pcm, 0, sizeof(stream_pcm));
    stream_pcm.sample = *sample;
    stream_pcm.cursor = sample->lead_bytes != 0 ? sample->lead_offset : sample->file_offset;
    stream_pcm.unread = sample->lead_bytes != 0 ? sample->lead_bytes : sample->bytes;
    stream_pcm.block_pos = 28;
    stream_pcm.repeat = repeat;
    stream_pcm.remaining_frames = ((uint64_t)sample->lead_bytes + sample->bytes) /
                                  (16u * sample->channels) * 28u;
}

int ps2_audio_stream_read(int16_t *out, size_t frames) {
    audio_stream_state_t *state = &stream_pcm;
    size_t count = 0;
    unsigned channels = state->sample.channels;
    if(state->sample.bytes == 0 || out == NULL || channels < 1 || channels > 2)
        return audio_error("no active stream or missing PCM buffer");
    if(frames > SIZE_MAX / (channels * sizeof(int16_t)))
        return audio_error("original stream PCM size overflow");
    while(count < frames) {
        size_t take;
        if(!state->repeat && state->remaining_frames == 0) {
            memset(out + count * channels, 0,
                    (frames - count) * channels * sizeof(int16_t));
            return 0;
        }
        if(state->block_pos == 28u) {
            if(state->loop_pending) {
                state->loop_pending = 0;
                state->cursor = state->loop_cursor;
                state->unread = state->loop_unread;
                state->input_size = state->input_pos = 0;
                state->s1[0] = state->loop_s1;
                state->s2[0] = state->loop_s2;
            }
            if(state->input_pos == state->input_size / channels) {
                if(state->unread == 0) {
                    state->cursor = state->sample.file_offset;
                    state->unread = state->sample.bytes;
                    if(channels == 1)
                        state->s1[0] = state->s2[0] = 0;
                }
                state->input_size = state->unread < sizeof(state->input) ?
                                    state->unread : sizeof(state->input);
                if(audio_read(state->cursor, state->input, state->input_size) != 0) {
                    state->sample.bytes = 0;
                    return audio_error("cannot read original stream");
                }
                state->cursor += (uint32_t)state->input_size;
                state->unread -= (uint32_t)state->input_size;
                state->input_pos = 0;
            }
            for(unsigned c = 0; c < channels; ++c) {
                const uint8_t *adpcm = state->input +
                                       c * (state->input_size / channels) +
                                       state->input_pos;
                uint8_t flags = adpcm[1];
                if(state->repeat && channels == 1 && state->sample.lead_bytes == 0 &&
                   !state->loop_valid &&
                   (flags & 4u) != 0) {
                    uint32_t block_offset = state->cursor -
                                            (uint32_t)state->input_size +
                                            (uint32_t)state->input_pos;
                    uint32_t stream_end = state->sample.file_offset +
                                          state->sample.bytes;
                    if(block_offset >= state->sample.file_offset &&
                       block_offset < stream_end) {
                        state->loop_cursor = block_offset;
                        state->loop_unread = stream_end - block_offset;
                        state->loop_s1 = state->s1[0];
                        state->loop_s2 = state->s2[0];
                        state->loop_valid = 1;
                    }
                }
                audio_decode_adpcm_block(adpcm,
                                         &state->s1[c], &state->s2[c], state->block[c]);
                if(state->loop_valid && (flags & 3u) == 3u)
                    state->loop_pending = 1;
            }
            state->input_pos += 16;
            state->block_pos = 0;
        }
        take = 28u - state->block_pos;
        if(take > frames - count)
            take = frames - count;
        if(!state->repeat && take > state->remaining_frames)
            take = (size_t)state->remaining_frames;
        if(channels == 1)
            memcpy(out + count, state->block[0] + state->block_pos,
                   take * sizeof(int16_t));
        else
            for(size_t f = 0; f < take; ++f)
                for(unsigned c = 0; c < channels; ++c)
                    out[(count + f) * channels + c] = state->block[c][state->block_pos + f];
        state->block_pos += take;
        count += take;
        if(!state->repeat)
            state->remaining_frames -= take;
    }
    return 0;
}

#ifdef _arch_dreamcast
typedef struct {
    uint32_t cue;
    sfxhnd_t handle;
    uint32_t bytes;
    uint32_t stamp;
    uint32_t loop_start, loop_end;
} audio_slot_t;

typedef struct {
    int channel;
    uint16_t note;
    uint8_t midi_channel, active, releasing, started;
    uint8_t dirty, velocity, tl, dipan;
    uint16_t reg16, reg20;
    uint32_t stamp, start_ms, release_end_ms, attack_ms;
    uint32_t freq_reg;
    uint8_t base; /* the note it counts from: the one before with portamento */
    int16_t vibrato_now, tremolo_now;
    ps2_audio_lfo_t vibrato, tremolo;
    ps2_audio_sample_t sample;
} audio_music_voice_t;

#define MUSIC_VOICES PS2_AUDIO_MUSIC_VOICES

static audio_slot_t slots[AUDIO_CACHE_SLOTS];
static uint32_t slot_bytes, slot_clock;
static uint32_t channel_cue[64]; /* the effect last started on each channel */
static uint32_t channel_end[64]; /* and the ms when it ends */
static audio_music_voice_t music_voices[MUSIC_VOICES];
static uint32_t music_clock_ms;
static snd_stream_hnd_t stream_handle = SND_STREAM_INVALID;
static int stream_failed;
static int stream_quit;
static kthread_t *stream_thread;
static mutex_t stream_lock = MUTEX_INITIALIZER;
static mutex_t playback_lock = MUTEX_INITIALIZER;
static int16_t stream_output[2][AUDIO_STREAM_PREFILL_FRAMES] __attribute__((aligned(32)));
static unsigned stream_output_index;
static int16_t stream_queue[AUDIO_STREAM_QUEUE_FRAMES * 2] __attribute__((aligned(32)));
static int16_t stream_decode_block[AUDIO_STREAM_DECODE_FRAMES * 2] __attribute__((aligned(32)));
static size_t stream_queue_head, stream_queue_count;
static mutex_t stream_queue_lock = MUTEX_INITIALIZER;
static kthread_t *stream_decoder_thread;
static int stream_decoder_quit;
static uint64_t stream_read_ns, stream_read_max_ns;
static uint32_t stream_callback_calls, stream_callback_bytes;
static uint32_t stream_poll_gap_max_us;
static uint32_t stream_underrun_frames;
static uint64_t stream_decode_max_ns;
static uint64_t stream_trace_ns;
static uint64_t music_trace_ns;
static uint32_t music_tick_max_us, music_gap_max_ms, music_cold_loads;

static void slot_free(audio_slot_t *slot) {
    if(slot->handle != 0)
        snd_sfx_unload(slot->handle);
    slot_bytes -= slot->bytes;
    memset(slot, 0, sizeof(*slot));
}

static int audio_ensure_snd(void) {
    return aica_fw_init() < 0 ? audio_error("cannot initialize AICA firmware") : 0;
}

static void *audio_stream_callback(snd_stream_hnd_t handle, int bytes, int *received) {
    int16_t *output = stream_output[stream_output_index];
    uint64_t t0 = timer_ns_gettime64();
    unsigned channels = stream_pcm.sample.channels;
    size_t frame_bytes = channels * sizeof(int16_t);
    size_t frames;
    size_t written = 0;
    (void)handle;
    if(channels < 1 || channels > 2 || bytes <= 0 ||
       bytes > (int)sizeof(stream_output[0]) || (size_t)bytes % frame_bytes != 0) {
        stream_failed = 1;
        *received = 0;
        return NULL;
    }
    frames = (size_t)bytes / frame_bytes;
    mutex_lock(&stream_queue_lock);
    while(written < frames && stream_queue_count != 0) {
        size_t n = frames - written;
        if(n > stream_queue_count)
            n = stream_queue_count;
        if(n > AUDIO_STREAM_QUEUE_FRAMES - stream_queue_head)
            n = AUDIO_STREAM_QUEUE_FRAMES - stream_queue_head;
        memcpy(output + written * channels, stream_queue + stream_queue_head * channels,
               n * frame_bytes);
        stream_queue_head = (stream_queue_head + n) % AUDIO_STREAM_QUEUE_FRAMES;
        stream_queue_count -= n;
        written += n;
    }
    stream_underrun_frames += (uint32_t)(frames - written);
    mutex_unlock(&stream_queue_lock);
    if(written < frames)
        memset(output + written * channels, 0, (frames - written) * frame_bytes);
    stream_output_index ^= 1u;
    *received = bytes;
    ++stream_callback_calls;
    stream_callback_bytes += (uint32_t)bytes;
    {
        uint64_t dt = timer_ns_gettime64() - t0;
        stream_read_ns += dt;
        if(dt > stream_read_max_ns)
            stream_read_max_ns = dt;
    }
    return output;
}

static void *audio_stream_decoder_worker(void *arg) {
    (void)arg;
    unsigned channels = stream_pcm.sample.channels;
    for(;;) {
        int quit;
        size_t queued;
        mutex_lock(&stream_queue_lock);
        queued = stream_queue_count;
        quit = stream_decoder_quit;
        mutex_unlock(&stream_queue_lock);
        if(quit)
            break;
        if(queued >= AUDIO_STREAM_PREFILL_FRAMES) {
            thd_sleep(1);
            continue;
        }
        uint64_t decode_start = timer_ns_gettime64();
        if(ps2_audio_stream_read(stream_decode_block, AUDIO_STREAM_DECODE_FRAMES) < 0) {
            mutex_lock(&stream_lock);
            stream_failed = 1;
            mutex_unlock(&stream_lock);
            break;
        }
        mutex_lock(&stream_queue_lock);
        uint64_t decode_ns = timer_ns_gettime64() - decode_start;
        if(decode_ns > stream_decode_max_ns)
            stream_decode_max_ns = decode_ns;
        size_t tail = (stream_queue_head + stream_queue_count) % AUDIO_STREAM_QUEUE_FRAMES;
        size_t first = AUDIO_STREAM_QUEUE_FRAMES - tail;
        if(first > AUDIO_STREAM_DECODE_FRAMES)
            first = AUDIO_STREAM_DECODE_FRAMES;
        memcpy(stream_queue + tail * channels, stream_decode_block,
               first * channels * sizeof(int16_t));
        memcpy(stream_queue, stream_decode_block + first * channels,
               (AUDIO_STREAM_DECODE_FRAMES - first) * channels * sizeof(int16_t));
        stream_queue_count += AUDIO_STREAM_DECODE_FRAMES;
        mutex_unlock(&stream_queue_lock);
    }
    return NULL;
}

static void *audio_stream_worker(void *arg) {
    (void)arg;
    uint64_t last = timer_ns_gettime64();
    for(;;) {
        int quit;
        uint64_t now = timer_ns_gettime64();
        uint32_t gap = (uint32_t)((now - last) / 1000);
        last = now;
        mutex_lock(&stream_lock);
        if(gap > stream_poll_gap_max_us)
            stream_poll_gap_max_us = gap;
        quit = stream_quit;
        if(!quit && (snd_stream_poll(stream_handle) < 0 || stream_failed)) {
            stream_failed = 1;
            quit = 1;
            fprintf(stderr, "ps2_audio: AICA stream refill failed\n");
        }
        mutex_unlock(&stream_lock);
        if(quit)
            break;
        thd_sleep(1);
    }
    return NULL;
}

void ps2_audio_stream_stop(void) {
    if(stream_decoder_thread != NULL) {
        mutex_lock(&stream_queue_lock);
        stream_decoder_quit = 1;
        mutex_unlock(&stream_queue_lock);
    }
    if(stream_thread != NULL) {
        mutex_lock(&stream_lock);
        stream_quit = 1;
        mutex_unlock(&stream_lock);
        thd_join(stream_thread, NULL);
        stream_thread = NULL;
    }
    if(stream_handle != SND_STREAM_INVALID)
        snd_stream_stop(stream_handle);
    /* A disc read may still be in flight; do not keep playing while joining it. */
    if(stream_decoder_thread != NULL) {
        thd_join(stream_decoder_thread, NULL);
        stream_decoder_thread = NULL;
    }
    if(stream_handle != SND_STREAM_INVALID) {
        printf("ps2_audio: stream stopped: underrun=%lu frames, decode-max=%lu us, poll-gap=%lu us\n",
               (unsigned long)stream_underrun_frames,
               (unsigned long)(stream_decode_max_ns / 1000),
               (unsigned long)stream_poll_gap_max_us);
        snd_stream_destroy(stream_handle);
        snd_stream_shutdown();
        stream_handle = SND_STREAM_INVALID;
    }
    stream_failed = 0;
    stream_quit = 0;
    stream_decoder_quit = 0;
    mutex_lock(&stream_queue_lock);
    stream_queue_head = 0;
    stream_queue_count = 0;
    mutex_unlock(&stream_queue_lock);
    memset(&stream_pcm, 0, sizeof(stream_pcm));
}

#ifdef _arch_dreamcast
static void menu_effect_prewarm(void);
#endif

static int audio_stream_start(uint16_t cue, int master_volume, int repeat) {
    ps2_audio_stream_t sample;
    int resolved = ps2_audio_stream_resolve(cue, &sample);
    if(resolved <= 0)
        return resolved == 0 ? audio_error("unknown original stream cue") : -1;
    ps2_audio_stream_stop();
    if(audio_ensure_snd() != 0)
        return audio_error("cannot initialize AICA stream");
    if(snd_stream_init_ex(sample.channels, AUDIO_STREAM_BUFFER_BYTES) != 0) {
        snd_stream_shutdown();
        return audio_error("cannot initialize AICA stream");
    }
    menu_effect_prewarm();
    stream_handle = snd_stream_alloc(audio_stream_callback, AUDIO_STREAM_BUFFER_BYTES);
    if(stream_handle == SND_STREAM_INVALID) {
        snd_stream_shutdown();
        return audio_error("cannot allocate AICA stream");
    }
    audio_stream_begin(&sample, repeat);
    stream_queue_head = 0;
    stream_queue_count = 0;
    stream_decoder_quit = 0;
    {
        for(size_t f = 0; f < AUDIO_STREAM_PREFILL_FRAMES; f += AUDIO_STREAM_DECODE_FRAMES) {
            if(ps2_audio_stream_read(stream_decode_block, AUDIO_STREAM_DECODE_FRAMES) < 0) {
                ps2_audio_stream_stop();
                return audio_error("cannot prefill original stream");
            }
            memcpy(stream_queue + f * sample.channels, stream_decode_block,
                   AUDIO_STREAM_DECODE_FRAMES * sample.channels * sizeof(int16_t));
        }
        stream_queue_count = AUDIO_STREAM_PREFILL_FRAMES;
    }
    stream_output_index = 0;
    stream_callback_calls = 0;
    stream_callback_bytes = 0;
    stream_read_ns = 0;
    stream_read_max_ns = 0;
    stream_poll_gap_max_us = 0;
    stream_underrun_frames = 0;
    stream_decode_max_ns = 0;
    stream_trace_ns = timer_ns_gettime64();
    snd_stream_start(stream_handle, sample.rate, sample.channels == 2);
    if(stream_failed) {
        ps2_audio_stream_stop();
        return audio_error("cannot read original stream");
    }
    snd_stream_volume(stream_handle, ps2_audio_stream_level(master_volume));
    {
        kthread_attr_t attr;
        memset(&attr, 0, sizeof(attr));
        attr.label = "ps2-audio-stream";
        attr.prio = PRIO_DEFAULT - 1;
        stream_thread = thd_create_ex(&attr, audio_stream_worker, NULL);
    }
    {
        kthread_attr_t attr;
        memset(&attr, 0, sizeof(attr));
        attr.label = "ps2-audio-decode";
        attr.prio = PRIO_DEFAULT - 2;
        stream_decoder_thread = thd_create_ex(&attr, audio_stream_decoder_worker, NULL);
    }
    if(stream_thread == NULL || stream_decoder_thread == NULL) {
        ps2_audio_stream_stop();
        return audio_error("cannot start AICA stream refill thread");
    }
    printf("ps2_audio: original stream 0x%04x at %lu Hz, %u channels\n",
           cue, (unsigned long)sample.rate, sample.channels);
    return 0;
}

int ps2_audio_stream_tick(int master_volume) {
    int failed;
    uint64_t now = timer_ns_gettime64();
    if(stream_handle == SND_STREAM_INVALID)
        return 0;
    mutex_lock(&stream_lock);
#ifdef PS2_AUDIO_TRACE
    if(now - stream_trace_ns >= 5000000000ull) {
        uint32_t calls = stream_callback_calls;
        uint32_t underrun;
        uint64_t decode_max;
        mutex_lock(&stream_queue_lock);
        underrun = stream_underrun_frames;
        decode_max = stream_decode_max_ns;
        mutex_unlock(&stream_queue_lock);
        stream_callback_calls = 0;
        stream_callback_bytes = 0;
        stream_trace_ns = now;
        fprintf(stderr, "ps2_audio: stream 5s callbacks=%lu avg=%lu us max=%lu us poll-gap=%lu us underrun=%lu decode-max=%lu us\n",
                (unsigned long)calls,
                (unsigned long)(calls ? stream_read_ns / calls / 1000 : 0),
                (unsigned long)(stream_read_max_ns / 1000),
                (unsigned long)stream_poll_gap_max_us,
                (unsigned long)underrun, (unsigned long)(decode_max / 1000));
        stream_read_ns = 0;
        stream_read_max_ns = 0;
        stream_poll_gap_max_us = 0;
    }
#else
    (void)now;
#endif
    snd_stream_volume(stream_handle, ps2_audio_stream_level(master_volume));
    failed = stream_failed;
    mutex_unlock(&stream_lock);
    if(failed) {
        ps2_audio_stream_stop();
        return audio_error("AICA stream refill failed");
    }
    return 0;
}

static void backend_reset(void) {
    ps2_audio_stream_stop();
    for(unsigned i = 0; i < AUDIO_CACHE_SLOTS; ++i)
        if(slots[i].handle != 0)
            slot_free(&slots[i]);
    memset(channel_cue, 0, sizeof channel_cue);
    aica_reverb_stop();
    aica_fw_shutdown();
}

static audio_slot_t *slot_load_sample(uint32_t cue,
                                      const ps2_audio_sample_t *sample) {
    int16_t *pcm;
    uint32_t frames, padded, bytes, loop_start, loop_end;
    audio_slot_t *slot = NULL;
    sfxhnd_t handle = SFXHND_INVALID;

    if(sample == NULL ||
       ps2_audio_decode_full(sample, &pcm, &frames, &loop_start, &loop_end) != 0)
        return NULL;
    if(frames == 0) {
        free(pcm);
        return NULL;
    }
    if(frames > AUDIO_MAX_SAMPLES - 14u)
        frames = AUDIO_MAX_SAMPLES - 14u;
    if(loop_start >= frames || loop_end > frames || loop_end <= loop_start) {
        loop_start = UINT32_MAX;
        loop_end = 0;
    }
    padded = (frames + 15u) & ~15u;
    bytes = padded * 2u;
    {
        int16_t *buf = realloc(pcm, bytes);
        if(buf == NULL) {
            free(pcm);
            return NULL;
        }
        pcm = buf;
        memset(pcm + frames, 0, (padded - frames) * sizeof(int16_t));
    }
    for(;;) {
        audio_slot_t *oldest = NULL;
        slot = NULL;
        for(unsigned i = 0; i < AUDIO_CACHE_SLOTS; ++i) {
            if(slots[i].handle == 0 && slot == NULL)
                slot = &slots[i];
            else if(slots[i].handle != 0 &&
                    (slots[i].cue & 0x80000000u) == 0 &&
                    (oldest == NULL || slots[i].stamp < oldest->stamp))
                oldest = &slots[i];
        }
        /* The sound memory also splits: with bytes to spare a long effect may
         * need the place of some of the old ones. */
        if(slot != NULL && slot_bytes + bytes <= AUDIO_CACHE_BYTES &&
           (handle = snd_sfx_load_raw_buf((char *)pcm, bytes,
                                          ps2_audio_playback_rate(sample), 16, 1)) !=
               SFXHND_INVALID)
            break;
        if(oldest == NULL)
            break;
        slot_free(oldest);
    }
    free(pcm);
    if(handle == SFXHND_INVALID)
        return NULL;
    slot->cue = cue;
    slot->handle = handle;
    slot->bytes = bytes;
    slot->loop_start = loop_start;
    slot->loop_end = loop_end;
    slot_bytes += bytes;
    return slot;
}

static void menu_effect_prewarm(void) {
    static const uint32_t cues[] = {0x40feu, 0x40ffu};
    for(unsigned i = 0; i < sizeof(cues) / sizeof(cues[0]); ++i) {
        ps2_audio_sample_t sample;
        if(ps2_audio_resolve(cues[i], &sample) > 0)
            (void)slot_load_sample(cues[i], &sample);
    }
}

static void music_prewarm_track(void) {
    unsigned programs[16];
    unsigned failed = 0;
    music_trace_ns = timer_ns_gettime64();
    music_tick_max_us = music_gap_max_ms = music_cold_loads = 0;
    memset(programs, 0, sizeof(programs));
    for(size_t i = 0; i < music.count; ++i) {
        const audio_music_event_t *event = &music.events[i];
        ps2_audio_sample_t sample;
        uint32_t key;
        if(event->channel >= 16u)
            continue;
        if(event->type == MUSIC_PROGRAM)
            programs[event->channel] = event->value;
        else if(event->type == MUSIC_NOTE_ON &&
                ps2_audio_resolve_note(programs[event->channel],
                                       event->value & 0xffu,
                                       event->value >> 8, &sample) > 0) {
            key = 0x80000000u | (sample.file_offset & 0x7fffffffu);
            unsigned cached = 0;
            for(unsigned s = 0; s < AUDIO_CACHE_SLOTS; ++s)
                if(slots[s].handle != 0 && slots[s].cue == key) {
                    cached = 1;
                    break;
                }
            if(!cached && slot_load_sample(key, &sample) == NULL)
                ++failed;
        }
    }
    if(failed != 0)
        fprintf(stderr, "ps2_audio: could not prefill %u instrument references\n", failed);
}

#define AICA_CHANNEL_REG(ch, reg) (0xa0700000u + (uint32_t)(ch) * 0x80u + (reg))

static uint32_t aica_freq_reg(uint32_t freq) {
    uint32_t base = 5644800u;
    int octave = 7;
    while(freq < base && octave > -8) {
        base >>= 1;
        --octave;
    }
    return ((uint32_t)(octave & 0xf) << 11) |
           (uint32_t)((((uint64_t)freq << 10) / base) & 1023u);
}

static int32_t music_voice_pitch(const audio_music_voice_t *voice) {
    unsigned ch = voice->midi_channel;
    return (int32_t)voice->base * 128 + voice->vibrato_now + music.glide[ch].now +
           ps2_audio_bend_units(&voice->sample, music.bend[ch]) + music.mod_value[ch];
}

static void music_voice_levels(audio_music_voice_t *voice, int master) {
    unsigned ch = voice->midi_channel;
    uint8_t tl, dipan;
    ps2_audio_kdt_levels(&voice->sample, voice->velocity, music.volume[ch],
                         music.expression[ch], music.pan[ch], music.sequence_volume,
                         master, voice->tremolo_now, &tl, &dipan);
    if(tl != voice->tl || dipan != voice->dipan) {
        voice->tl = tl;
        voice->dipan = dipan;
        voice->dirty |= 2u;
    }
}

static void music_voice_retune(audio_music_voice_t *voice) {
    uint32_t reg = aica_freq_reg(ps2_audio_note_rate(&voice->sample,
                                                     music_voice_pitch(voice)));
    if(reg != voice->freq_reg) {
        voice->freq_reg = reg;
        voice->dirty |= 1u;
    }
}

static void music_voice_release_hw(int channel) {
    g2_write_32(AICA_CHANNEL_REG(channel, 0x14), 0x1fu);
    aica_reverb_channel(channel, -1); /* an effect may take it next */
}

static void music_voice_stop(audio_music_voice_t *voice) {
    if(voice->active) {
        snd_sfx_stop(voice->channel);
        music_voice_release_hw(voice->channel);
        snd_sfx_chn_free(voice->channel);
        memset(voice, 0, sizeof(*voice));
        voice->channel = -1;
    }
}

static void music_stop_playback(void) {
    for(unsigned i = 0; i < MUSIC_VOICES; ++i)
        music_voice_stop(&music_voices[i]);
    for(unsigned i = 0; i < AUDIO_CACHE_SLOTS; ++i)
        if(slots[i].handle != 0 && (slots[i].cue & 0x80000000u) != 0)
            slot_free(&slots[i]);
}

/* Key-off enters the AICA release programmed from Smpl ADSR2 (reg20). */
static void music_voice_release(audio_music_voice_t *voice) {
    ps2_audio_aica_envelope_t envelope;
    if(!voice->active || voice->releasing)
        return;
    ps2_audio_aica_envelope(voice->sample.adsr1, voice->sample.adsr2, &envelope);
    snd_sfx_stop(voice->channel);
    voice->releasing = 1;
    voice->release_end_ms = music_clock_ms + envelope.release_ms;
}

static void music_note_off(unsigned channel, unsigned note) {
    for(unsigned i = 0; i < MUSIC_VOICES; ++i)
        if(music_voices[i].active && !music_voices[i].releasing &&
           music_voices[i].midi_channel == channel && music_voices[i].note == note)
            music_voice_release(&music_voices[i]);
}

static void music_all_notes_off(unsigned channel) {
    for(unsigned i = 0; i < MUSIC_VOICES; ++i)
        if(music_voices[i].active && music_voices[i].midi_channel == channel)
            music_voice_release(&music_voices[i]);
}

/* 5FEC: what a voice takes from its channel when a note starts or goes on. */
static void music_voice_begin(audio_music_voice_t *voice, unsigned channel,
                              unsigned note, unsigned base, unsigned velocity) {
    voice->note = (uint16_t)note;
    voice->base = (uint8_t)base;
    voice->velocity = (uint8_t)velocity;
    voice->vibrato_now = voice->tremolo_now = 0;
    ps2_audio_lfo_start(&voice->vibrato, &music.vibrato[channel]);
    ps2_audio_lfo_start(&voice->tremolo, &music.tremolo[channel]);
}

static void music_note_on(unsigned channel, unsigned note, unsigned velocity,
                          int master) {
    ps2_audio_sample_t sample;
    ps2_audio_aica_envelope_t envelope;
    audio_slot_t *slot = NULL;
    audio_music_voice_t *voice = NULL;
    uint32_t key;
    unsigned base;
    int result = ps2_audio_resolve_note(music.program[channel], note, velocity, &sample);
    if(result <= 0 || audio_ensure_snd() < 0)
        return;
    base = ps2_audio_glide_note(&music.glide[channel], note);
    if(music.mono[channel]) {
        /* CC 0x7e: mono channels reuse the sounding voice (legato) and cut a
         * releasing one, as FUN_5fec does when daa2 is set. */
        for(unsigned i = 0; i < MUSIC_VOICES; ++i) {
            audio_music_voice_t *other = &music_voices[i];
            if(!other->active || other->midi_channel != channel)
                continue;
            if(!other->releasing && other->sample.file_offset == sample.file_offset) {
                music_voice_begin(other, channel, note, base, velocity);
                music_voice_retune(other);
                music_voice_levels(other, master);
                return;
            }
            music_voice_stop(other);
        }
    }
    key = 0x80000000u | (sample.file_offset & 0x7fffffffu);
    for(unsigned i = 0; i < AUDIO_CACHE_SLOTS; ++i)
        if(slots[i].handle != 0 && slots[i].cue == key) {
            slot = &slots[i];
            break;
        }
    if(slot == NULL) {
        ++music_cold_loads;
        slot = slot_load_sample(key, &sample);
    }
    if(slot == NULL)
        return;
    {
        ps2_audio_voice_state_t states[MUSIC_VOICES];
        int pick;
        for(unsigned i = 0; i < MUSIC_VOICES; ++i) {
            const audio_music_voice_t *other = &music_voices[i];
            states[i].state = !other->active ? PS2_AUDIO_VOICE_FREE :
                              other->releasing ? PS2_AUDIO_VOICE_RELEASING : PS2_AUDIO_VOICE_ON;
            states[i].channel = other->midi_channel;
            states[i].note = other->note;
        }
        pick = ps2_audio_music_voice_pick(states, (int)MUSIC_VOICES, channel, note);
        if(pick < 0)
            return;
        voice = &music_voices[pick];
        if(voice->active)
            music_voice_stop(voice);
    }
    voice->channel = snd_sfx_chn_alloc();
    if(voice->channel < 0)
        return;
    voice->sample = sample;
    voice->midi_channel = (uint8_t)channel;
    music_voice_begin(voice, channel, note, base, velocity);
    voice->tl = 0xff;
    voice->dipan = 0xff;
    voice->freq_reg = 0;
    music_voice_levels(voice, master);
    ps2_audio_aica_envelope(sample.adsr1, sample.adsr2, &envelope);
    voice->reg16 = envelope.reg16;
    voice->reg20 = envelope.reg20;
    voice->attack_ms = envelope.attack_ms;
    voice->start_ms = music_clock_ms;
    /* reg20 (KRS/DL/RR) is not touched by the ARM's aica_play. */
    g2_write_32(AICA_CHANNEL_REG(voice->channel, 0x14), voice->reg20);
    aica_reverb_channel(voice->channel, sample.reverb ? voice->dipan : -1);
    {
        unsigned linear = voice->tl >= 255 ? 0 :
                          (unsigned)(255.0 * pow(2.0, -(double)voice->tl / 16.0) + 0.5);
        unsigned pan = voice->dipan & 0x10u ? 0x7fu - (voice->dipan & 0xfu) * 8u :
                       0x80u + (voice->dipan & 0xfu) * 8u;
        sfx_play_data_t play = {
            .chn = voice->channel,
            .idx = slot->handle,
            .vol = voice->attack_ms != 0 ? 0 : (int)(linear > 255 ? 255 : linear),
            .pan = (int)pan,
            .loop = slot->loop_start != UINT32_MAX,
            .freq = (int)ps2_audio_note_rate(&sample, music_voice_pitch(voice)),
            .loopstart = slot->loop_start == UINT32_MAX ? 0 : slot->loop_start,
            .loopend = slot->loop_start == UINT32_MAX ? 0 : slot->loop_end,
        };
        voice->freq_reg = aica_freq_reg((uint32_t)play.freq);
        if(snd_sfx_play_ex(&play) < 0) {
            music_voice_release_hw(voice->channel);
            snd_sfx_chn_free(voice->channel);
            memset(voice, 0, sizeof(*voice));
            voice->channel = -1;
            return;
        }
    }
    voice->active = 1;
    voice->releasing = 0;
    voice->started = 0;
    voice->dirty = voice->attack_ms != 0 ? 2u : 0u;
    voice->stamp = ++slot_clock;
    slot->stamp = slot_clock;
}

static void music_channel_changed(unsigned channel, int pitch, int master) {
    for(unsigned i = 0; i < MUSIC_VOICES; ++i) {
        audio_music_voice_t *voice = &music_voices[i];
        if(!voice->active || (channel < 16u && voice->midi_channel != channel))
            continue;
        if(pitch)
            music_voice_retune(voice);
        else
            music_voice_levels(voice, master);
    }
}

/* FUN_3294 channel modulation (CC1 amount, CC2 rate/depth, CC3 mode). */
static void music_modulation_control(unsigned ch, unsigned control, unsigned value) {
    if(control == 3) {
        music.mod_mode[ch] = (uint8_t)value;
    } else if(control == 1) {
        music.mod_amount[ch] = (uint8_t)value;
        if(music.mod_mode[ch] < 0x40) {
            music.mod_depth[ch] = (int16_t)(value << 1);
            if(music.mod_rate[ch] != 0)
                music.mod_step[ch] = (int16_t)((value << 3) / music.mod_rate[ch]);
            if(value == 0 || music.mod_step[ch] == 0)
                music.mod_value[ch] = 0;
        } else {
            music.mod_rate[ch] = (uint8_t)value;
            if(value != 0)
                music.mod_step[ch] = (int16_t)((music.mod_depth[ch] / (int)value) << 1);
        }
    } else if(control == 2) {
        if(music.mod_mode[ch] < 0x40)
            music.mod_rate[ch] = (uint8_t)value;
        else
            music.mod_depth[ch] = (int16_t)(value << 1);
    }
}

/* 27C0, 2518 and 3098: the voices, after their channels. */
static void music_voices_step(int master) {
    for(unsigned i = 0; i < MUSIC_VOICES; ++i) {
        audio_music_voice_t *voice = &music_voices[i];
        int vibrato, tremolo;
        if(!voice->active)
            continue;
        vibrato = ps2_audio_lfo_step(&voice->vibrato, PS2_AUDIO_VIBRATO);
        tremolo = ps2_audio_lfo_step(&voice->tremolo, PS2_AUDIO_TREMOLO);
        if(vibrato != voice->vibrato_now) {
            voice->vibrato_now = (int16_t)vibrato;
            music_voice_retune(voice);
        }
        if(tremolo != voice->tremolo_now) {
            voice->tremolo_now = (int16_t)tremolo;
            music_voice_levels(voice, master);
        }
    }
}

static void music_modulation_step(void) {
    for(unsigned ch = 0; ch < 16; ++ch) {
        const int16_t slid = music.glide[ch].now;
        int16_t before = music.mod_value[ch];
        int cur = before, step = music.mod_step[ch], depth = music.mod_depth[ch];
        if(music.mod_amount[ch] == 0) {
            cur = 0;
        } else if(music.mod_dir[ch] == 0) {
            if(-depth < cur - step)
                cur -= step;
            else {
                music.mod_dir[ch] = 1;
                cur = -depth;
            }
        } else if(cur + step < depth) {
            cur += step;
        } else {
            music.mod_dir[ch] = 0;
            cur = depth;
        }
        music.mod_value[ch] = (int16_t)cur;
        ps2_audio_glide_step(&music.glide[ch]);
        if(cur != before || music.glide[ch].now != slid)
            music_channel_changed(ch, 1, 0);
    }
}

static void music_control(unsigned ch, unsigned control, unsigned value, int master) {
    switch(control) {
    case 0x01: case 0x02: case 0x03:
        music_modulation_control(ch, control, value);
        break;
    case 0x05:
        music.glide[ch].time = (uint8_t)value;
        break;
    case 0x14: case 0x15: case 0x16: case 0x17:
        ps2_audio_lfo_set(&music.vibrato[ch], control - 0x14u,
                          control == 0x16 ? value << 4 : value);
        break;
    case 0x19: case 0x1a: case 0x1b: case 0x1c:
        ps2_audio_lfo_set(&music.tremolo[ch], control - 0x19u,
                          control == 0x1b ? value << 7 : value);
        break;
    case 0x07:
        music.volume[ch] = (uint8_t)value;
        music_channel_changed(ch, 0, master);
        break;
    case 0x0a:
        music.pan[ch] = (uint8_t)value;
        music_channel_changed(ch, 0, master);
        break;
    case 0x0b:
        music.expression[ch] = (uint8_t)value;
        music_channel_changed(ch, 0, master);
        break;
    case 0x1e:
        music.sequence_volume = (uint8_t)value;
        music_channel_changed(16u, 0, master);
        break;
    case 0x78: case 0x79: case 0x7b:
        music_all_notes_off(ch);
        break;
    case 0x7e:
        music.mono[ch] = (uint8_t)value;
        break;
    case 0x06: case 0x62:
        if(music_reverb_control(control, value))
            aica_reverb_set_depth(music_reverb_depth);
        break;
    default:
        /* CC 0x5b is only stored and 0x76 marks the loop. */
        break;
    }
}

static void music_service_voices(int master) {
    for(unsigned i = 0; i < MUSIC_VOICES; ++i) {
        audio_music_voice_t *voice = &music_voices[i];
        if(!voice->active)
            continue;
        if(voice->releasing) {
            if((int32_t)(music_clock_ms - voice->release_end_ms) >= 0) {
                music_voice_release_hw(voice->channel);
                snd_sfx_chn_free(voice->channel);
                memset(voice, 0, sizeof(*voice));
                voice->channel = -1;
                continue;
            }
            if(!voice->started || voice->attack_ms != 0)
                continue; /* it keeps the level it had */
        }
        if(!voice->started) {
            /* The ARM keys on asynchronously and rewrites reg16; program the
             * decay rates once KYONB is visible. */
            if((g2_read_32(AICA_CHANNEL_REG(voice->channel, 0x00)) & 0x4000u) == 0)
                continue;
            g2_write_32(AICA_CHANNEL_REG(voice->channel, 0x10), voice->reg16);
            voice->started = 1;
            voice->dirty |= 3u;
        }
        if(voice->attack_ms != 0) {
            uint32_t elapsed = music_clock_ms - voice->start_ms;
            voice->dirty |= 2u;
            if(elapsed >= voice->attack_ms)
                voice->attack_ms = 0;
            else {
                double gain = (double)elapsed / voice->attack_ms;
                double t = voice->tl - (gain <= 0.0 ? -255.0 : 16.0 * log2(gain));
                g2_write_32(AICA_CHANNEL_REG(voice->channel, 0x28),
                            ((uint32_t)(t > 255.0 ? 255 : (int)t) << 8) | 0x24u);
                voice->dirty &= ~2u;
            }
        }
        if(voice->dirty & 1u)
            g2_write_32(AICA_CHANNEL_REG(voice->channel, 0x18), voice->freq_reg);
        if(voice->dirty & 2u) {
            g2_write_32(AICA_CHANNEL_REG(voice->channel, 0x24), 0x0f00u | voice->dipan);
            if(voice->sample.reverb)
                aica_reverb_channel(voice->channel, voice->dipan);
            g2_write_32(AICA_CHANNEL_REG(voice->channel, 0x28),
                        ((uint32_t)voice->tl << 8) | 0x24u);
        }
        voice->dirty = 0;
    }
    (void)master;
}

static void music_apply_event(const audio_music_event_t *event, int master) {
    unsigned channel = event->channel;
    switch(event->type) {
    case MUSIC_NOTE_ON:
        music_note_on(channel, event->value & 0xffu, event->value >> 8, master);
        music.last_note[channel] = event->value & 0xffu;
        break;
    case MUSIC_NOTE_OFF:
        music_note_off(channel, event->value);
        break;
    case MUSIC_PROGRAM:
        music.program[channel] = (uint8_t)event->value;
        break;
    case MUSIC_CONTROL:
        music_control(channel, event->value & 0xffu, event->value >> 8, master);
        break;
    case MUSIC_BEND:
        music.bend[channel] = event->value;
        music_channel_changed(channel, 1, master);
        break;
    case MUSIC_TEMPO:
        music.tempo = event->value;
        break;
    default:
        break;
    }
}

void ps2_audio_music_tick(uint32_t dt_ms, int master_volume) {
    uint64_t current_tick;
    uint64_t start_ns = timer_ns_gettime64();
    const uint64_t lfo_period = (uint64_t)11u * MUSIC_TIMER_DEN * 1000u;
    mutex_lock(&playback_lock);
    if(dt_ms > music_gap_max_ms)
        music_gap_max_ms = dt_ms;
    music_clock_ms += dt_ms;
    if(!music.active) {
        music_service_voices(master_volume);
        goto done;
    }
    if(master_volume <= 0) {
        music_stop_playback();
        goto done;
    }
    if(music.tempo == 0)
        music.tempo = MUSIC_DEFAULT_STEP;
    music_advance_clock(dt_ms);
    current_tick = music_tick_now();
    while(music.cursor < music.count && music.events[music.cursor].tick <= current_tick)
        music_apply_event(&music.events[music.cursor++], master_volume);
    /* FUN_3554 runs the channel LFO on every 11th timer interrupt. */
    while(music.lfo_fp >= lfo_period) {
        music.lfo_fp -= lfo_period;
        music_modulation_step();
        music_voices_step(master_volume);
    }
    music_service_voices(master_volume);
    if(music.cursor >= music.count && music.count != 0 &&
       current_tick > music.events[music.count - 1].tick) {
        /* SOUNDCD thread 0x1C0: after the sequencer reports state3 it counts
         * vblanks (50 a second, PAL) and queues the next candidate once the counter exceeds
         * 0x225, i.e. on the 551st vblank of silence. */
        if(music.automatic) {
            music.ended_ms += dt_ms;
            if(music.ended_ms < PS2_AUDIO_MUSIC_PAUSE_MS)
                goto done;
        }
        if(ps2_audio_music_next() < 0)
            ps2_audio_music_stop();
    }
done:
    {
        uint64_t now = timer_ns_gettime64();
        uint32_t cost_us = (uint32_t)((now - start_ns) / 1000);
        if(cost_us > music_tick_max_us)
            music_tick_max_us = cost_us;
#ifdef PS2_AUDIO_TRACE
        if(music.active && now - music_trace_ns >= 5000000000ull) {
            fprintf(stderr, "ps2_audio: KDT tick-max=%lu us gap-max=%lu ms cold-loads=%lu\n",
                    (unsigned long)music_tick_max_us, (unsigned long)music_gap_max_ms,
                    (unsigned long)music_cold_loads);
            music_trace_ns = now;
        }
#endif
    }
    mutex_unlock(&playback_lock);
}

static int audio_play_sample_locked(uint32_t cache_key, const ps2_audio_sample_t *sample,
                                   int32_t pan, int32_t volume, int master) {
    audio_slot_t *slot = NULL;
    int gain, pos, side[2], channel, playing = 0;
    uint32_t now;
    if(!audio.open || master <= 0)
        return 0;
    gain = ps2_audio_effect_gain(sample, pan, volume, master, side, &pos);
    if(audio_ensure_snd() < 0)
        return -1;
    for(unsigned i = 0; i < AUDIO_CACHE_SLOTS; ++i)
        if(slots[i].handle != 0 && slots[i].cue == cache_key) {
            slot = &slots[i];
            break;
        }
    if(slot == NULL)
        slot = slot_load_sample(cache_key, sample);
    if(slot == NULL) { /* it is not heard; no reason to stop a game */
        (void)audio_error("cannot load decoded sound into AICA");
        return 1;
    }
    slot->stamp = ++slot_clock;
    for(channel = 0; channel < 64; ++channel) /* C078: an effect cuts itself */
        if(channel_cue[channel] == cache_key) {
            int music_has_it = 0;
            for(unsigned i = 0; i < MUSIC_VOICES; ++i)
                music_has_it |= music_voices[i].active && music_voices[i].channel == channel;
            if(!music_has_it)
                snd_sfx_stop(channel);
            channel_cue[channel] = 0;
        }
    if(gain <= 0)
        return 1;
    /* BCA0: with its 20 voices busy the new effect is not heard. */
    now = (uint32_t)timer_ms_gettime64();
    for(channel = 0; channel < 64; ++channel)
        playing += channel_cue[channel] != 0 && (int32_t)(channel_end[channel] - now) > 0;
    if(playing >= PS2_AUDIO_EFFECT_VOICES)
        return 1;
    channel = snd_sfx_play(slot->handle, gain > 255 ? 255 : gain, pos);
    if(channel < 0)
        return 1; /* none free: not heard either */
    if(channel < 64) {
        channel_cue[channel] = cache_key;
        channel_end[channel] = now + ps2_audio_sample_ms(sample);
    }
    return 1;
}

static int audio_play_sample(uint32_t cache_key, const ps2_audio_sample_t *sample,
                             int32_t pan, int32_t volume, int master) {
    int result;
    mutex_lock(&playback_lock);
    result = audio_play_sample_locked(cache_key, sample, pan, volume, master);
    mutex_unlock(&playback_lock);
    return result;
}

int ps2_audio_play(uint32_t cue, int32_t pan, int32_t volume, int master) {
    ps2_audio_sample_t sample;
    int resolved = ps2_audio_resolve(cue, &sample);
    if(resolved <= 0)
        return resolved;
    volume = volume * ps2_audio_volume_of(cue) / 127;
    return audio_play_sample(cue, &sample, pan, volume, master);
}

int ps2_audio_play_civ(uint32_t cue, unsigned civilization, int32_t pan,
                       int32_t volume, int master) {
    ps2_audio_sample_t sample;
    int resolved = ps2_audio_resolve_civ(cue, civilization, &sample);
    uint32_t cache_key = cue;
    if(resolved <= 0)
        return resolved;
    if(cue >= 0x4500u && cue <= 0x453du)
        cache_key = 0x40000000u | ((uint32_t)sample.bank << 16) | cue;
    return audio_play_sample(cache_key, &sample, pan, volume, master);
}
#else
static void backend_reset(void) {
    ps2_audio_stream_stop();
}
static void music_stop_playback(void) {}

static int audio_stream_start(uint16_t cue, int master_volume, int repeat) {
    ps2_audio_stream_t sample;
    int resolved = ps2_audio_stream_resolve(cue, &sample);
    (void)master_volume;
    if(resolved <= 0)
        return resolved == 0 ? audio_error("unknown original stream cue") : -1;
    audio_stream_begin(&sample, repeat);
    return 0;
}

int ps2_audio_stream_tick(int master_volume) {
    (void)master_volume;
    return 0;
}

void ps2_audio_stream_stop(void) {
    memset(&stream_pcm, 0, sizeof(stream_pcm));
}

void ps2_audio_music_tick(uint32_t dt_ms, int master_volume) {
    (void)master_volume;
    if(!music.active)
        return;
    music_advance_clock(dt_ms);
    while(music.cursor < music.count &&
          music.events[music.cursor].tick <= music_tick_now()) {
        if(music.events[music.cursor].type == MUSIC_TEMPO)
            music.tempo = music.events[music.cursor].value;
        else if(music.events[music.cursor].type == MUSIC_CONTROL)
            music_reverb_control(music.events[music.cursor].value & 0xffu,
                                 music.events[music.cursor].value >> 8);
        ++music.cursor;
    }
}

int ps2_audio_play(uint32_t cue, int32_t pan, int32_t volume, int master) {
    (void)cue;
    (void)pan;
    (void)volume;
    (void)master;
    return 0;
}

int ps2_audio_play_civ(uint32_t cue, unsigned civilization, int32_t pan,
                       int32_t volume, int master) {
    (void)cue;
    (void)civilization;
    (void)pan;
    (void)volume;
    (void)master;
    return 0;
}
#endif

int ps2_audio_stream_start(uint16_t cue, int master_volume) {
    return audio_stream_start(cue, master_volume, 1);
}

int ps2_audio_stream_start_once(uint16_t cue, int master_volume) {
    return audio_stream_start(cue, master_volume, 0);
}
