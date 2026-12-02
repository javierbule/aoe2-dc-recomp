#ifndef AOE2DC_MEDIA_READER_H
#define AOE2DC_MEDIA_READER_H

#include <stddef.h>
#include <stdint.h>

/* Sequential file reader that keeps a RAM ring filled from a background
 * thread on Dreamcast, so slow CD reads never stall the decoder. Without
 * threads (host tests) it fills the ring synchronously on demand. */
typedef struct media_reader media_reader_t;

media_reader_t *media_reader_open(const char *path);
size_t media_reader_size(const media_reader_t *reader);
/* Times a read found the ring empty and had to wait for the disc. */
unsigned media_reader_stalls(const media_reader_t *reader);
/* Like fread(): returns fewer than `size` bytes only at the end of the file. */
size_t media_reader_read(media_reader_t *reader, uint8_t *dst, size_t size);
void media_reader_close(media_reader_t *reader);

#endif
