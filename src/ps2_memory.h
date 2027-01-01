/* On the console the whole port is compiled with this (see the Makefile): when
 * there is no room for something of the game, pictures that can be read again
 * make it. The graphic cache itself and its decoders go without it. */
#ifndef PS2_MEMORY_H
#define PS2_MEMORY_H

#include <stdlib.h>
#include <string.h>

void *ps2_memory_malloc(size_t size);
void *ps2_memory_calloc(size_t count, size_t size);
void *ps2_memory_realloc(void *data, size_t size);

#define malloc(size) ps2_memory_malloc(size)
#define calloc(count, size) ps2_memory_calloc(count, size)
#define realloc(data, size) ps2_memory_realloc(data, size)

#endif
