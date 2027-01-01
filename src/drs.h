#ifndef AOE2DC_DRS_H
#define AOE2DC_DRS_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define DRS_ARCHIVE_GRAPHICS  0u
#define DRS_ARCHIVE_INTERFACE 1u
#define DRS_ARCHIVE_TERRAIN   2u

#define DRS_TEAM_BLUE 16u
#define DRS_TEAM_RED  32u

typedef struct {
    char ext[4];
    int32_t id;
    uint32_t off;
    uint32_t size;
} drs_entry_t;

typedef struct {
    uint32_t base;
    unsigned count;
    drs_entry_t *entries;
} drs_archive_t;

typedef struct {
    uint16_t *pixels;
    uint16_t w;
    uint16_t h;
    uint16_t tex_w;
    uint16_t tex_h;
    int16_t hx;
    int16_t hy;
} drs_bitmap_t;

/* Opens one of the 3 concatenated DRS archives inside ALL_DATA.BIN. */
int drs_open_archive(FILE *alldata, unsigned archive_idx, drs_archive_t *out);
void drs_close_archive(drs_archive_t *ar);

/* Finds an entry by extension ("slp", "bina") and resource ID. */
int drs_find(const drs_archive_t *ar, const char *ext, int32_t id, uint32_t *off, uint32_t *size);

/* Reads raw bytes from ALL_DATA.BIN into a newly allocated buffer. */
int drs_read_blob(FILE *alldata, uint32_t off, uint32_t size, uint8_t **out_buf);
/* Sector-aligned grouped read; give it an unbuffered FILE on the Dreamcast. */
int drs_read_at(FILE *alldata, uint32_t off, void *dst, size_t size);

/* Loads a 256-color JASC-PAL palette from Archive 1. */
int drs_load_palette(FILE *alldata, const drs_archive_t *ar1, int32_t pal_id, uint8_t rgb[256][3]);

/* Returns frame count of a 4.1k, 4.2k, kind=3 or kind=4 blob (0 on error). */
unsigned drs_frame_count(const uint8_t *blob, size_t size);

/* Reads one frame of a "4.1k", "4.2k" or kind 3 SLP without the rest of the
 * file: the result has the frame table and that frame, which the decoders take
 * with the same index. Fails on any other kind. Free it with free(). */
int drs_read_frame(FILE *alldata, uint32_t off, uint32_t size, unsigned frame_idx,
                   uint8_t **out_buf, size_t *out_size);

/* The same for some rows of a frame of a "4.2k" one, as a file with only them:
 * its frame is the 0. Returns the rows of the whole frame, or -1. */
int drs_read_frame_part(FILE *alldata, uint32_t off, uint32_t size, unsigned frame_idx,
                        unsigned first, unsigned rows, uint8_t **out_buf, size_t *out_size);

/* Decoders: 4.1k -> ARGB1555, 4.2k & kinds3/4 -> ARGB4444. */
int drs_decode_41k(const uint8_t *blob, size_t size, unsigned frame_idx,
                   const uint8_t pal[256][3], drs_bitmap_t *out);
int drs_decode_42k(const uint8_t *blob, size_t size, unsigned frame_idx,
                   const uint8_t pal[256][3], uint8_t team_base, drs_bitmap_t *out);
int drs_decode_k3(const uint8_t *blob, size_t size, unsigned frame_idx,
                  const uint8_t pal[256][3], uint8_t team_base, drs_bitmap_t *out);
/* 31E110 kind4: 1024-wide packed atlas from resource195 (223FF0), per-frame
 * 16-entry LUT; entries14/15 are transparent, team remapping only in8..13.
 * The atlas comes in bands of DRS_ATLAS_BAND_ROWS rows of 512 bytes; those
 * outside the frame may be NULL. */
#define DRS_ATLAS_BAND_ROWS 32u
int drs_decode_k4(const uint8_t *blob, size_t size, unsigned frame_idx,
                  const uint8_t *const *bands, size_t atlas_size,
                  const uint8_t pal[256][3], uint8_t team_base, drs_bitmap_t *out);
/* Any of the above for the game: colours of 5:6:5 with DRS_SPRITE_COLOR set, or
 * one of the marks. `bands` and `atlas_size` are only for kind 4. */
#define DRS_SPRITE_COLOR   0x0020u
#define DRS_SPRITE_CLEAR   0x0000u
#define DRS_SPRITE_SHADOW  0x0040u /* command 0B */
#define DRS_SPRITE_OUTLINE 0x0080u /* index FE: only seen over what hides it */
int drs_decode_sprite(const uint8_t *blob, size_t size, unsigned frame_idx,
                      const uint8_t *const *bands, size_t atlas_size,
                      const uint8_t pal[256][3], uint8_t team_base, drs_bitmap_t *out);
/* The same for `rows` of its rows from `first` on, or what is left of them: a
 * whole one takes up to 400 KB in one block. The bitmap has only those rows. */
int drs_decode_sprite_rows(const uint8_t *blob, size_t size, unsigned frame_idx,
                           const uint8_t *const *bands, size_t atlas_size,
                           const uint8_t pal[256][3], uint8_t team_base,
                           unsigned first, unsigned rows, drs_bitmap_t *out);
/* The rows of a frame, or -1. */
int drs_frame_rows(const uint8_t *blob, size_t size, unsigned frame_idx);
/* Atlas rows [y, y + h) that a frame covers. */
int drs_k4_rows(const uint8_t *blob, size_t size, unsigned frame_idx,
                unsigned *y, unsigned *h);

void drs_bitmap_free(drs_bitmap_t *bm);

#endif
