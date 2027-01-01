#include "drs.h"
#include "disc_read.h"

#include <stdlib.h>
#include <string.h>

static const uint32_t archive_offsets[3] = { 0x0u, 0x1405800u, 0x2cc4800u };
static const char drs_signature[] = "Copyright (c) 1997 Ensemble Studios";

static uint16_t read_le16(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static int16_t read_les16(const uint8_t *p) {
    return (int16_t)read_le16(p);
}

static uint32_t read_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int32_t read_les32(const uint8_t *p) {
    return (int32_t)read_le32(p);
}

static uint16_t pack_argb1555(const uint8_t rgb[3]) {
    return (uint16_t)(0x8000u | ((rgb[0] >> 3) << 10) | ((rgb[1] >> 3) << 5) | (rgb[2] >> 3));
}

static uint16_t pack_argb4444(const uint8_t rgb[3]) {
    return (uint16_t)(0xf000u | ((rgb[0] >> 4) << 8) | ((rgb[1] >> 4) << 4) | (rgb[2] >> 4));
}

/* What the decoders write: DRS_4444 and DRS_1555 are the ones of the menus. */
enum { DRS_4444, DRS_1555, DRS_SPRITE };

static uint16_t pack_pixel(int format, const uint8_t rgb[3]) {
    if(format == DRS_4444)
        return pack_argb4444(rgb);
    if(format == DRS_1555)
        return pack_argb1555(rgb);
    /* The CLUTs are 5:5:5 (189480), so the low bit of green is free. */
    return (uint16_t)((rgb[0] >> 3) << 11 | (rgb[1] >> 3) << 6 | DRS_SPRITE_COLOR | rgb[2] >> 3);
}

int drs_read_at(FILE *alldata, uint32_t off, void *dst, size_t size) {
    if(alldata == NULL || (dst == NULL && size != 0))
        return -1;
    return disc_read_exact(alldata, off, dst, size);
}

/* Header, table list and every item table are read as whole blocks: on the
 * Dreamcast a 12-byte fread per record went to the CD one sector at a time. */
int drs_open_archive(FILE *alldata, unsigned archive_idx, drs_archive_t *out) {
    uint8_t hdr[64];
    uint8_t tbls[16 * 12];
    uint8_t *recs = NULL;
    uint32_t table_count, base;
    unsigned total = 0, t, idx = 0;

    if(alldata == NULL || out == NULL || archive_idx >= 3u)
        return -1;
    memset(out, 0, sizeof(*out));
    base = archive_offsets[archive_idx];
    if(drs_read_at(alldata, base, hdr, sizeof(hdr)) != 0)
        return -1;
    if(memcmp(hdr, drs_signature, sizeof(drs_signature) - 1u) != 0)
        return -1;

    table_count = read_le32(hdr + 56);
    if(table_count == 0 || table_count > 16u)
        return -1;
    if(drs_read_at(alldata, base + 64u, tbls, table_count * 12u) != 0)
        return -1;
    for(t = 0; t < table_count; ++t)
        total += read_le32(tbls + t * 12u + 8);
    if(total == 0 || total > 10000u)
        return -1;

    out->entries = malloc((size_t)total * sizeof(*out->entries));
    recs = malloc((size_t)total * 12u);
    if(out->entries == NULL || recs == NULL) {
        free(recs);
        drs_close_archive(out);
        return -1;
    }
    out->base = base;
    out->count = total;

    for(t = 0; t < table_count; ++t) {
        const uint8_t *tbl = tbls + t * 12u;
        char ext[4];
        uint32_t tbl_off, item_count, i;
        int k;

        /* DRS stores the extension reversed and space-padded (e.g. " pls"). */
        for(k = 0; k < 4; ++k)
            ext[k] = (char)tbl[3 - k];
        for(k = 3; k >= 0 && ext[k] == ' '; --k)
            ext[k] = '\0';
        tbl_off = read_le32(tbl + 4);
        item_count = read_le32(tbl + 8);

        if(drs_read_at(alldata, base + tbl_off, recs, (size_t)item_count * 12u) != 0) {
            free(recs);
            drs_close_archive(out);
            return -1;
        }
        for(i = 0; i < item_count; ++i) {
            const uint8_t *rec = recs + i * 12u;
            memcpy(out->entries[idx].ext, ext, 4);
            out->entries[idx].id = read_les32(rec);
            out->entries[idx].off = base + read_le32(rec + 4);
            out->entries[idx].size = read_le32(rec + 8);
            ++idx;
        }
    }
    free(recs);
    return 0;
}

void drs_close_archive(drs_archive_t *ar) {
    if(ar == NULL)
        return;
    free(ar->entries);
    memset(ar, 0, sizeof(*ar));
}

int drs_find(const drs_archive_t *ar, const char *ext, int32_t id, uint32_t *off, uint32_t *size) {
    unsigned i;
    if(ar == NULL || ext == NULL || ar->entries == NULL)
        return -1;
    for(i = 0; i < ar->count; ++i) {
        if(ar->entries[i].id == id && strncmp(ar->entries[i].ext, ext, 4) == 0) {
            if(off != NULL)
                *off = ar->entries[i].off;
            if(size != NULL)
                *size = ar->entries[i].size;
            return 0;
        }
    }
    return -1;
}

int drs_read_blob(FILE *alldata, uint32_t off, uint32_t size, uint8_t **out_buf) {
    uint8_t *buf;
    if(alldata == NULL || out_buf == NULL || size == 0 || size > 4u * 1024u * 1024u)
        return -1;
    buf = malloc(size);
    if(buf == NULL)
        return -1;
    if(drs_read_at(alldata, off, buf, size) != 0) {
        free(buf);
        return -1;
    }
    *out_buf = buf;
    return 0;
}

int drs_load_palette(FILE *alldata, const drs_archive_t *ar1, int32_t pal_id, uint8_t rgb[256][3]) {
    uint32_t off, size;
    uint8_t *blob;
    const char *p, *end;
    long count;
    int line = 0, idx = 0;

    if(drs_find(ar1, "bina", pal_id, &off, &size) != 0)
        return -1;
    if(drs_read_blob(alldata, off, size, &blob) != 0)
        return -1;
    p = (const char *)blob;
    end = p + size;
    if(size < 16 || memcmp(p, "JASC-PAL", 8) != 0) {
        free(blob);
        return -1;
    }

    while(p < end && line < 3) {
        if(line == 2) {
            char *next;
            count = strtol(p, &next, 10);
            if(next == p || count != 256) {
                free(blob);
                return -1;
            }
        }
        while(p < end && *p != '\n')
            ++p;
        if(p < end && *p == '\n')
            ++p;
        ++line;
    }

    while(p < end && idx < 256) {
        char *next;
        long r = strtol(p, &next, 10);
        long g = strtol(next, &next, 10);
        long b = strtol(next, &next, 10);
        if(next == p || r < 0 || r > 255 || g < 0 || g > 255 || b < 0 || b > 255) {
            free(blob);
            return -1;
        }
        rgb[idx][0] = (uint8_t)r;
        rgb[idx][1] = (uint8_t)g;
        rgb[idx][2] = (uint8_t)b;
        ++idx;
        p = next;
        while(p < end && (*p == '\r' || *p == '\n' || *p == ' '))
            ++p;
    }
    free(blob);
    return idx == 256 ? 0 : -1;
}

unsigned drs_frame_count(const uint8_t *blob, size_t size) {
    if(blob == NULL || size < 8u)
        return 0;
    if(memcmp(blob, "4.1k", 4) == 0 || memcmp(blob, "4.2k", 4) == 0)
        return (unsigned)read_le32(blob + 4);
    if(read_le32(blob) == 0u &&
       (read_le16(blob + 6) == 3u || read_le16(blob + 6) == 4u))
        return (unsigned)read_le16(blob + 4);
    return 0;
}

static int decode_slp_row(const uint8_t *blob, size_t pos, size_t end, uint16_t width,
                          uint16_t start_x, int format, const uint8_t pal[256][3],
                          uint8_t team_base, uint16_t *dst) {
    uint16_t x = start_x;
    const uint16_t shadow_px = format == DRS_4444 ? 0x7000u :
                               format == DRS_1555 ? 0x8000u : DRS_SPRITE_SHADOW;

    for(;;) {
        uint8_t b, lo2, lo4;
        uint16_t n, k;
        if(pos >= end)
            return -1;
        b = blob[pos++];
        if(b == 0x0f)
            return 0;
        lo2 = b & 3u;
        lo4 = b & 15u;
        if(lo2 == 0) {
            n = (uint16_t)(b >> 2);
            if(x + n > width || pos + n > end)
                return -1;
            for(k = 0; k < n; ++k) {
                uint8_t c = blob[pos++];
                dst[x++] = pack_pixel(format, pal[c]);
            }
        } else if(lo2 == 1) {
            x = (uint16_t)(x + (b >> 2));
        } else if(lo4 == 2) {
            if(pos >= end)
                return -1;
            n = (uint16_t)(((uint16_t)(b & 0xf0u) << 4) + blob[pos++]);
            if(x + n > width || pos + n > end)
                return -1;
            for(k = 0; k < n; ++k) {
                uint8_t c = blob[pos++];
                dst[x++] = pack_pixel(format, pal[c]);
            }
        } else if(lo4 == 3) {
            if(pos >= end)
                return -1;
            x = (uint16_t)(x + (((uint16_t)(b & 0xf0u) << 4) + blob[pos++]));
        } else if(lo4 == 6 || lo4 == 7 || lo4 == 10 || lo4 == 11) {
            n = (uint16_t)(b >> 4);
            if(n == 0) {
                if(pos >= end)
                    return -1;
                n = blob[pos++];
            }
            if(x + n > width)
                return -1;
            if(lo4 == 6) {
                if(pos + n > end)
                    return -1;
                for(k = 0; k < n; ++k) {
                    uint8_t c = (uint8_t)((team_base + (blob[pos++] & 7u)) & 255u);
                    dst[x++] = pack_pixel(format, pal[c]);
                }
            } else if(lo4 == 7) {
                uint8_t c;
                uint16_t px;
                if(pos >= end)
                    return -1;
                c = blob[pos++];
                px = pack_pixel(format, pal[c]);
                for(k = 0; k < n; ++k)
                    dst[x++] = px;
            } else if(lo4 == 10) {
                uint8_t c;
                uint16_t px;
                if(pos >= end)
                    return -1;
                c = (uint8_t)((team_base + (blob[pos++] & 7u)) & 255u);
                px = pack_pixel(format, pal[c]);
                for(k = 0; k < n; ++k)
                    dst[x++] = px;
            } else {
                for(k = 0; k < n; ++k)
                    dst[x++] = shadow_px;
            }
        } else if(lo4 == 14) {
            if(b == 0x0e || b == 0x1e || b == 0x2e || b == 0x3e)
                continue;
            /* 31DCD0: 4E and 5E are the outline, 6E and 7E leave a hole. */
            const uint16_t special = format != DRS_SPRITE ? shadow_px :
                                     b < 0x60u ? DRS_SPRITE_OUTLINE : DRS_SPRITE_CLEAR;
            if(b == 0x4e || b == 0x6e) {
                if(x >= width)
                    return -1;
                dst[x++] = special;
            } else if(b == 0x5e || b == 0x7e) {
                if(pos >= end)
                    return -1;
                n = blob[pos++];
                if(x + n > width)
                    return -1;
                for(k = 0; k < n; ++k)
                    dst[x++] = special;
            } else {
                return -1;
            }
        } else {
            return -1;
        }
        if(x > width)
            return -1;
    }
}

/* Rows of a frame to decode. */
typedef struct {
    unsigned first, rows;
} drs_part_t;

static const drs_part_t whole_frame = {0u, UINT16_MAX};

/* Makes the bitmap of those rows of a frame of w x h. */
static int make_part(drs_bitmap_t *out, drs_part_t part, uint16_t w, uint16_t h,
                     int16_t hx, int16_t hy) {
    if(part.rows == 0u || part.first >= h)
        return -1;
    if(part.rows > h - part.first)
        part.rows = h - part.first;
    out->pixels = calloc((size_t)w * part.rows, sizeof(uint16_t));
    if(out->pixels == NULL)
        return -1;
    out->w = out->tex_w = w;
    out->h = out->tex_h = (uint16_t)part.rows;
    out->hx = hx;
    out->hy = hy;
    return 0;
}

static int decode_slp_packed(const uint8_t *blob, size_t size, uint32_t cmd_off,
                           uint32_t outline_off, int use_outline, uint16_t w, uint16_t h,
                           int16_t hx, int16_t hy, int format, const uint8_t pal[256][3],
                           uint8_t team_base, drs_part_t part, drs_bitmap_t *out) {
    int is_u16;

    if(w == 0 || h == 0 || w > 1024u || h > 1024u || cmd_off + (size_t)h * 2u > size)
        return -1;
    if(read_le16(blob + cmd_off) == (uint16_t)(2u * h))
        is_u16 = 1;
    else if(cmd_off + (size_t)h * 4u <= size && read_le32(blob + cmd_off) == (uint32_t)(4u * h))
        is_u16 = 0;
    else
        return -1;

    if(make_part(out, part, w, h, hx, hy) != 0)
        return -1;

    for(unsigned i = 0; i < out->h; ++i) {
        const unsigned r = part.first + i;
        uint32_t rel = is_u16 ? (uint32_t)read_le16(blob + cmd_off + r * 2u)
                              : read_le32(blob + cmd_off + r * 4u);
        uint16_t start_x = 0;
        if(use_outline) {
            uint8_t left;
            if((size_t)outline_off + r * 2u + 2u > size) {
                drs_bitmap_free(out);
                return -1;
            }
            left = blob[outline_off + r * 2u];
            start_x = left != 0xffu ? left : 0u;
        }
        if(cmd_off + rel >= size ||
           decode_slp_row(blob, (size_t)cmd_off + rel, size, w, start_x,
                          format, pal, team_base, out->pixels + (size_t)i * w) != 0) {
            drs_bitmap_free(out);
            return -1;
        }
    }
    return 0;
}

static int decode_41k(const uint8_t *blob, size_t size, unsigned frame_idx,
                      const uint8_t pal[256][3], int format, drs_part_t part,
                      drs_bitmap_t *out) {
    uint32_t count, cmd, outline;
    uint16_t w, h;
    int16_t hx, hy;
    const uint8_t *rec;

    if(blob == NULL || out == NULL || size < 24u || memcmp(blob, "4.1k", 4) != 0)
        return -1;
    memset(out, 0, sizeof(*out));
    count = read_le32(blob + 4);
    if(frame_idx >= count || 8u + (size_t)count * 16u > size)
        return -1;
    rec = blob + 8u + (size_t)frame_idx * 16u;
    cmd = read_le32(rec);
    outline = read_le32(rec + 4);
    w = read_le16(rec + 8);
    h = read_le16(rec + 10);
    hx = read_les16(rec + 12);
    hy = read_les16(rec + 14);
    return decode_slp_packed(blob, size, cmd, outline, 1, w, h, hx, hy, format, pal, 0, part,
                             out);
}

int drs_decode_41k(const uint8_t *blob, size_t size, unsigned frame_idx,
                   const uint8_t pal[256][3], drs_bitmap_t *out) {
    return decode_41k(blob, size, frame_idx, pal, DRS_1555, whole_frame, out);
}

static int decode_42k(const uint8_t *blob, size_t size, unsigned frame_idx,
                      const uint8_t pal[256][3], uint8_t team_base, int format,
                      drs_part_t part, drs_bitmap_t *out) {
    uint32_t count, cmd, outline;
    uint16_t w, h;
    int16_t hx, hy;
    const uint8_t *rec;

    if(blob == NULL || out == NULL || size < 24u || memcmp(blob, "4.2k", 4) != 0)
        return -1;
    memset(out, 0, sizeof(*out));
    count = read_le32(blob + 4);
    if(frame_idx >= count || 8u + (size_t)count * 16u > size)
        return -1;
    rec = blob + 8u + (size_t)frame_idx * 16u;
    cmd = read_le32(rec);
    /* Low 16 bits: offset of the per-row (left, right) outline table; high bits are flags. */
    outline = read_le16(rec + 4);
    w = read_le16(rec + 8);
    h = read_le16(rec + 10);
    hx = read_les16(rec + 12);
    hy = read_les16(rec + 14);
    if(outline < 8u + (size_t)count * 16u || (size_t)outline + (size_t)h * 2u > cmd)
        return -1;
    return decode_slp_packed(blob, size, cmd, outline, 1, w, h, hx, hy, format, pal,
                             team_base, part, out);
}

int drs_decode_42k(const uint8_t *blob, size_t size, unsigned frame_idx,
                   const uint8_t pal[256][3], uint8_t team_base, drs_bitmap_t *out) {
    return decode_42k(blob, size, frame_idx, pal, team_base, DRS_4444, whole_frame, out);
}

static uint16_t indexed_pixel(int format, uint8_t idx, const uint8_t pal[256][3],
                              uint8_t team_base) {
    if(idx == 0xffu)
        return 0x0000u;
    if(idx == 0xfeu)
        return format == DRS_SPRITE ? DRS_SPRITE_OUTLINE : 0x7000u;
    if(idx >= 16u && idx <= 23u)
        return pack_pixel(format, pal[team_base + (idx - 16u)]);
    return pack_pixel(format, pal[idx]);
}

static int decode_k3(const uint8_t *blob, size_t size, unsigned frame_idx,
                     const uint8_t pal[256][3], uint8_t team_base, int format,
                     drs_part_t part, drs_bitmap_t *out) {
    uint16_t count, kind, w, h, x, y, stride;
    int16_t hx, hy;
    uint32_t off, next_off;
    const uint8_t *rec, *lut, *src;

    if(blob == NULL || out == NULL || size < 24u || read_le32(blob) != 0u)
        return -1;
    memset(out, 0, sizeof(*out));
    count = read_le16(blob + 4);
    kind = read_le16(blob + 6);
    if(kind != 3u || frame_idx >= count || 8u + (size_t)count * 16u > size)
        return -1;

    rec = blob + 8u + (size_t)frame_idx * 16u;
    off = read_le32(rec);
    w = read_le16(rec + 8);
    h = read_le16(rec + 10);
    hx = read_les16(rec + 12);
    hy = read_les16(rec + 14);
    next_off = (frame_idx + 1u < count) ? read_le32(rec + 16) : (uint32_t)size;
    /* PS2 PSMT4 rows: 4 bits per pixel, width padded to a multiple of 8 pixels. */
    stride = (uint16_t)(((w + 7u) & ~7u) / 2u);
    if(w == 0 || h == 0 || w > 1024u || h > 1024u || next_off > size || next_off < 16u ||
       off + (uint32_t)stride * h > next_off - 16u)
        return -1;

    if(make_part(out, part, w, h, hx, hy) != 0)
        return -1;

    lut = blob + next_off - 16u;
    src = blob + off + (size_t)part.first * stride;
    for(y = 0; y < out->h; ++y) {
        const uint8_t *row = src + (size_t)y * stride;
        uint16_t *dst = out->pixels + (size_t)y * w;
        for(x = 0; x < w; ++x) {
            uint8_t b = row[x >> 1];
            uint8_t nib = (x & 1u) ? (uint8_t)(b >> 4) : (uint8_t)(b & 15u);
            uint8_t idx = lut[nib];
            /* 31E110 reserves the two last ones whatever the table has. */
            if(format == DRS_SPRITE && nib >= 14u)
                dst[x] = nib == 14u ? DRS_SPRITE_OUTLINE : DRS_SPRITE_CLEAR;
            else
                dst[x] = indexed_pixel(format, idx, pal, team_base);
        }
    }
    return 0;
}

int drs_decode_k3(const uint8_t *blob, size_t size, unsigned frame_idx,
                  const uint8_t pal[256][3], uint8_t team_base, drs_bitmap_t *out) {
    return decode_k3(blob, size, frame_idx, pal, team_base, DRS_4444, whole_frame, out);
}

int drs_read_frame(FILE *alldata, uint32_t off, uint32_t size, unsigned frame_idx,
                   uint8_t **out_buf, size_t *out_size) {
    uint8_t head[8], *table = NULL, *buf = NULL, *rec;
    uint32_t count, start, end, outline = 0, rows = 0;
    size_t table_size;
    int packed;

    if(out_buf == NULL || out_size == NULL)
        return -1;
    *out_buf = NULL;
    if(size < 24u || drs_read_at(alldata, off, head, sizeof head) != 0)
        return -1;
    count = drs_frame_count(head, sizeof head);
    packed = read_le32(head) != 0u;
    if(frame_idx >= count || count > (size - 8u) / 16u ||
       (!packed && read_le16(head + 6) != 3u))
        return -1;
    table_size = 8u + (size_t)count * 16u;
    if((table = malloc(table_size)) == NULL ||
       drs_read_at(alldata, off, table, table_size) != 0)
        goto fail;
    rec = table + 8u + (size_t)frame_idx * 16u;
    start = read_le32(rec);
    if(packed) {
        rows = 2u * read_le16(rec + 10);
        outline = memcmp(head, "4.1k", 4) == 0 ? read_le32(rec + 4) : read_le16(rec + 4);
        if(outline > size || rows > size - outline)
            goto fail;
        /* Its rows end where the next frame begins. */
        end = size;
        for(uint32_t i = 0; i < count; ++i) {
            uint32_t other = read_le32(table + 8u + (size_t)i * 16u);
            if(other > start && other < end)
                end = other;
        }
    } else {
        end = frame_idx + 1u < count ? read_le32(rec + 16) : size;
    }
    if(start < table_size || start >= end || end > size)
        goto fail;
    *out_size = table_size + rows + (end - start);
    if((buf = realloc(table, *out_size)) == NULL)
        goto fail;
    table = NULL;
    if((rows != 0 && drs_read_at(alldata, off + outline, buf + table_size, rows) != 0) ||
       drs_read_at(alldata, off + start, buf + table_size + rows, end - start) != 0)
        goto fail;
    rec = buf + 8u + (size_t)frame_idx * 16u;
    if(packed) {
        if(table_size > 0xffffu)
            goto fail;
        for(unsigned i = 0; i < 4u; ++i) {
            if(i < 2u || memcmp(head, "4.1k", 4) == 0)
                rec[4u + i] = (uint8_t)(table_size >> (8u * i));
        }
    } else if(frame_idx + 1u < count) {
        for(unsigned i = 0; i < 4u; ++i)
            rec[16u + i] = (uint8_t)(*out_size >> (8u * i));
    }
    for(unsigned i = 0; i < 4u; ++i)
        rec[i] = (uint8_t)((table_size + rows) >> (8u * i));
    *out_buf = buf;
    return 0;
fail:
    free(table);
    free(buf);
    return -1;
}

int drs_read_frame_part(FILE *alldata, uint32_t off, uint32_t size, unsigned frame_idx,
                        unsigned first, unsigned rows, uint8_t **out_buf, size_t *out_size) {
    enum { HEAD = 24 };
    uint8_t head[HEAD], word[4], *buf = NULL, *cells, *grown;
    uint32_t cmd, outline, begin, end, width, table, last, h;

    if(out_buf == NULL || out_size == NULL)
        return -1;
    *out_buf = NULL;
    if(size < HEAD || drs_read_at(alldata, off, head, 8u) != 0 || memcmp(head, "4.2k", 4) != 0 ||
       frame_idx >= read_le32(head + 4) || read_le32(head + 4) > (size - 8u) / 16u ||
       drs_read_at(alldata, off + 8u + frame_idx * 16u, head + 8, 16u) != 0)
        return -1;
    cmd = read_le32(head + 8);
    outline = read_le16(head + 12);
    h = read_le16(head + 18);
    if(rows == 0u || first >= h || cmd > size - 4u ||
       drs_read_at(alldata, off + cmd, word, sizeof word) != 0)
        return -1;
    if(rows > h - first)
        rows = h - first;
    width = read_le16(word) == (uint16_t)(2u * h) ? 2u : read_le32(word) == 4u * h ? 4u : 0u;
    if(width == 0u || (uint64_t)cmd + h * width > size || outline + h * 2u > size)
        return -1;
    /* The frame table, the sides of the rows, where each one begins and their cells. */
    table = HEAD + rows * 2u;
    if((buf = malloc(table + (rows + 1u) * width)) == NULL)
        return -1;
    memcpy(buf, head, HEAD);
    last = first + rows < h ? rows + 1u : rows;
    if(drs_read_at(alldata, off + outline + first * 2u, buf + HEAD, rows * 2u) != 0 ||
       drs_read_at(alldata, off + cmd + first * width, buf + table, last * width) != 0)
        goto fail;
    cells = buf + table;
    begin = width == 2u ? read_le16(cells) : read_le32(cells);
    if(last > rows) {
        end = width == 2u ? read_le16(cells + rows * 2u) : read_le32(cells + rows * 4u);
    } else { /* the last rows end where the next frame begins */
        uint8_t records[256];
        const uint32_t count = read_le32(head + 4);
        end = size - cmd;
        for(uint32_t i = 0; i < count; i += 16u) {
            const uint32_t n = count - i < 16u ? count - i : 16u;
            if(drs_read_at(alldata, off + 8u + i * 16u, records, n * 16u) != 0)
                goto fail;
            for(uint32_t k = 0; k < n; ++k) {
                const uint32_t other = read_le32(records + k * 16u);
                if(other > cmd && other - cmd < end)
                    end = other - cmd;
            }
        }
    }
    if(begin >= end || end > size - cmd)
        goto fail;
    for(uint32_t i = 0; i < rows; ++i) {
        uint32_t at = width == 2u ? read_le16(cells + i * 2u) : read_le32(cells + i * 4u);
        if(at < begin || at >= end)
            goto fail;
        at = at - begin + rows * width;
        if(width == 2u && at > UINT16_MAX)
            goto fail;
        for(uint32_t k = 0; k < width; ++k)
            cells[i * width + k] = (uint8_t)(at >> (8u * k));
    }
    *out_size = table + rows * width + (end - begin);
    if((grown = realloc(buf, *out_size)) == NULL)
        goto fail;
    buf = grown;
    if(drs_read_at(alldata, off + cmd + begin, buf + table + rows * width, end - begin) != 0)
        goto fail;
    for(unsigned k = 0; k < 4u; ++k) {
        buf[4u + k] = k == 0u;
        buf[8u + k] = (uint8_t)(table >> (8u * k));
    }
    buf[12] = HEAD;
    buf[13] = 0;
    buf[18] = (uint8_t)rows;
    buf[19] = (uint8_t)(rows >> 8);
    *out_buf = buf;
    return (int)h;
fail:
    free(buf);
    return -1;
}

int drs_frame_rows(const uint8_t *blob, size_t size, unsigned frame_idx) {
    if(blob == NULL || size < 24u || frame_idx >= drs_frame_count(blob, size) ||
       8u + ((size_t)frame_idx + 1u) * 16u > size)
        return -1;
    return read_le16(blob + 8u + (size_t)frame_idx * 16u + 10u);
}

int drs_k4_rows(const uint8_t *blob, size_t size, unsigned frame_idx,
                unsigned *y, unsigned *h) {
    const uint8_t *rec;
    if(blob == NULL || y == NULL || h == NULL || size < 24u ||
       read_le32(blob) != 0u || read_le16(blob + 6) != 4u ||
       frame_idx >= read_le16(blob + 4) ||
       8u + ((size_t)frame_idx + 1u) * 16u > size)
        return -1;
    rec = blob + 8u + (size_t)frame_idx * 16u;
    *y = read_le16(rec + 2);
    *h = read_le16(rec + 10);
    return *h == 0 || *y + *h > 1024u ? -1 : 0;
}

static int decode_k4(const uint8_t *blob, size_t size, unsigned frame_idx,
                     const uint8_t *const *bands, size_t atlas_size,
                     const uint8_t pal[256][3], uint8_t team_base, int format,
                     drs_part_t part, drs_bitmap_t *out) {
    const uint8_t *rec, *lut;
    uint16_t count, w, h, x0, y0, lut_off;
    if(blob == NULL || bands == NULL || pal == NULL || out == NULL ||
       size < 24u || read_le32(blob) != 0u || read_le16(blob + 6) != 4u ||
       atlas_size > 512u * 1024u || team_base > 248u)
        return -1;
    memset(out, 0, sizeof(*out));
    count = read_le16(blob + 4);
    if(frame_idx >= count || 8u + (size_t)count * 16u > size)
        return -1;
    rec = blob + 8u + (size_t)frame_idx * 16u;
    x0 = read_le16(rec);
    y0 = read_le16(rec + 2);
    lut_off = read_le16(rec + 4);
    w = read_le16(rec + 8);
    h = read_le16(rec + 10);
    if(w == 0 || h == 0 || (size_t)x0 + w > 1024u ||
       (size_t)y0 + h > 1024u || lut_off < 8u + (size_t)count * 16u ||
       (size_t)lut_off + 16u > size ||
       ((size_t)y0 + h - 1u) * 512u + ((size_t)x0 + w + 1u) / 2u > atlas_size)
        return -1;
    if(make_part(out, part, w, h, read_les16(rec + 12), read_les16(rec + 14)) != 0)
        return -1;
    y0 = (uint16_t)(y0 + part.first);
    for(unsigned y = y0 / DRS_ATLAS_BAND_ROWS;
        y <= ((unsigned)y0 + out->h - 1u) / DRS_ATLAS_BAND_ROWS; ++y)
        if(bands[y] == NULL) {
            drs_bitmap_free(out);
            return -1;
        }
    lut = blob + lut_off;
    for(unsigned y = 0; y < out->h; ++y) {
        const uint8_t *row = bands[(y0 + y) / DRS_ATLAS_BAND_ROWS] +
                             ((y0 + y) % DRS_ATLAS_BAND_ROWS) * 512u;
        uint16_t *dst = out->pixels + (size_t)y * out->tex_w;
        for(unsigned x = 0; x < w; ++x) {
            unsigned column = x0 + x;
            uint8_t b = row[column >> 1];
            uint8_t nib = column & 1u ? b >> 4 : b & 15u;
            if(nib >= 14u)
                dst[x] = nib == 14u && format == DRS_SPRITE ? DRS_SPRITE_OUTLINE : 0;
            else
                dst[x] = indexed_pixel(format, lut[nib], pal,
                                       nib < 8u || team_base == 0 ? 16u : team_base);
        }
    }
    return 0;
}

int drs_decode_k4(const uint8_t *blob, size_t size, unsigned frame_idx,
                  const uint8_t *const *bands, size_t atlas_size,
                  const uint8_t pal[256][3], uint8_t team_base, drs_bitmap_t *out) {
    return decode_k4(blob, size, frame_idx, bands, atlas_size, pal, team_base, DRS_4444, whole_frame, out);
}

int drs_decode_sprite(const uint8_t *blob, size_t size, unsigned frame_idx,
                      const uint8_t *const *bands, size_t atlas_size,
                      const uint8_t pal[256][3], uint8_t team_base, drs_bitmap_t *out) {
    return drs_decode_sprite_rows(blob, size, frame_idx, bands, atlas_size, pal, team_base,
                                  0u, UINT16_MAX, out);
}

int drs_decode_sprite_rows(const uint8_t *blob, size_t size, unsigned frame_idx,
                           const uint8_t *const *bands, size_t atlas_size,
                           const uint8_t pal[256][3], uint8_t team_base,
                           unsigned first, unsigned rows, drs_bitmap_t *out) {
    const drs_part_t part = {first, rows};
    int rc = -1;
    if(blob == NULL || out == NULL || size < 24u)
        return -1;
    if(memcmp(blob, "4.1k", 4) == 0)
        return decode_41k(blob, size, frame_idx, pal, DRS_SPRITE, part, out);
    if(memcmp(blob, "4.2k", 4) == 0)
        rc = decode_42k(blob, size, frame_idx, pal, team_base, DRS_SPRITE, part, out);
    else if(read_le32(blob) == 0u && read_le16(blob + 6) == 3u)
        rc = decode_k3(blob, size, frame_idx, pal, team_base, DRS_SPRITE, part, out);
    else if(read_le32(blob) == 0u && read_le16(blob + 6) == 4u)
        rc = decode_k4(blob, size, frame_idx, bands, atlas_size, pal, team_base,
                       DRS_SPRITE, part, out);
    /* 31E110 only draws the outline of the frames with this flag. */
    if(rc == 0 && (read_le16(blob + 8u + (size_t)frame_idx * 16u + 6u) & 8u) == 0u)
        for(size_t i = 0; i < (size_t)out->tex_w * out->tex_h; ++i)
            if(out->pixels[i] == DRS_SPRITE_OUTLINE)
                out->pixels[i] = DRS_SPRITE_CLEAR;
    return rc;
}

void drs_bitmap_free(drs_bitmap_t *bm) {
    if(bm == NULL)
        return;
    free(bm->pixels);
    memset(bm, 0, sizeof(*bm));
}
