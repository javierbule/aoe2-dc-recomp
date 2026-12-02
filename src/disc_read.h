#ifndef AOE2DC_DISC_READ_H
#define AOE2DC_DISC_READ_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Call with an unbuffered FILE: KOS needs sector offsets and 32-byte
   destinations to use multi-sector DMA instead of its single-sector cache. */
static inline int disc_read_exact(FILE *file, uint32_t offset, void *dst, size_t size) {
    static uint8_t buffer[32768] __attribute__((aligned(32)));
    uint8_t *out = dst;
    while(size != 0) {
        uint32_t base = offset & ~2047u;
        size_t skip = offset - base;
        size_t take = sizeof(buffer) - skip;
        size_t want, got;
        if(take > size)
            take = size;
        want = (skip + take + 2047u) & ~(size_t)2047u;
        if(fseek(file, (long)base, SEEK_SET) != 0)
            return -1;
        got = fread(buffer, 1, want, file);
        if(got < skip + take)
            return -1;
        memcpy(out, buffer + skip, take);
        out += take;
        offset += (uint32_t)take;
        size -= take;
    }
    return 0;
}

#endif
