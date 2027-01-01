/* Memory for what can be dropped and made again: a few large segments, or half
 * as large where those do not fit, each one divided here. The game keeps its own blocks out of them, so a segment
 * goes back to the heap in one piece whatever was in it. Only one thread. */
#ifndef DC_POOL_H
#define DC_POOL_H

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

enum { DC_POOL_SEGMENT = 128 * 1024, DC_POOL_SMALL = 64 * 1024, DC_POOL_MAX = 64, DC_POOL_LARGEST = 32 * 1024 };

/* Before each block: its size with this header, odd when it is taken, and the
 * size of the one before it, 0 for the first. */
typedef struct {
  uint32_t size, before;
} dc_pool_block_t;

typedef struct {
  uint8_t *at[DC_POOL_MAX];
  uint32_t size[DC_POOL_MAX];
  uint32_t live[DC_POOL_MAX]; /* bytes taken, with their headers */
  uint32_t room[DC_POOL_MAX]; /* no free block is larger than this */
  int count, limit;           /* segments there are, and there may be */
} dc_pool_t;

static inline int dc_pool_segment(const dc_pool_t *p, const void *block) {
  for (int i = 0; i < p->count; ++i)
    if ((uintptr_t)block - (uintptr_t)p->at[i] < p->size[i])
      return i;
  return -1;
}

static inline uint32_t dc_pool_bytes(const void *block) {
  return ((const dc_pool_block_t *)block)[-1].size & ~UINT32_C(1);
}

static inline int dc_pool_grow(dc_pool_t *p, uint32_t size) {
  uint8_t *at;
  if (p->count >= p->limit || p->count >= DC_POOL_MAX || (at = malloc(size)) == NULL)
    return 0;
  *(dc_pool_block_t *)(void *)at = (dc_pool_block_t){size, 0};
  p->at[p->count] = at;
  p->size[p->count] = size;
  p->live[p->count] = 0;
  p->room[p->count++] = size;
  return 1;
}

static inline void *dc_pool_get(dc_pool_t *p, size_t bytes) {
  const uint32_t need = (uint32_t)((bytes + sizeof(dc_pool_block_t) + 7u) & ~(size_t)7);
  if (bytes == 0 || bytes > DC_POOL_LARGEST)
    return NULL;
  for (int i = 0; i < p->count; ++i) {
    uint32_t largest = 0;
    if (p->room[i] < need)
      continue;
    for (uint32_t at = 0; at < p->size[i];) {
      dc_pool_block_t *b = (dc_pool_block_t *)(void *)(p->at[i] + at);
      const uint32_t size = b->size & ~UINT32_C(1);
      if ((b->size & 1u) == 0) {
        if (size >= need) {
          uint32_t taken = size;
          if (size - need >= 32u) {
            dc_pool_block_t *rest = (dc_pool_block_t *)(void *)(p->at[i] + at + need);
            *rest = (dc_pool_block_t){size - need, need};
            if (at + size < p->size[i])
              ((dc_pool_block_t *)(void *)(p->at[i] + at + size))->before = size - need;
            taken = need;
          }
          b->size = taken | 1u;
          p->live[i] += taken;
          return b + 1;
        }
        if (size > largest)
          largest = size;
      }
      at += size;
    }
    p->room[i] = largest;
  }
  return NULL;
}

/* Returns 0 if the block is not of the pool. */
static inline int dc_pool_free(dc_pool_t *p, void *block) {
  const int i = dc_pool_segment(p, block);
  dc_pool_block_t *b = block, *next;
  uint32_t at, size;
  if (i < 0)
    return 0;
  --b;
  at = (uint32_t)((uint8_t *)b - p->at[i]);
  size = b->size & ~UINT32_C(1);
  p->live[i] -= size;
  if (at + size < p->size[i]) {
    next = (dc_pool_block_t *)(void *)(p->at[i] + at + size);
    if ((next->size & 1u) == 0)
      size += next->size;
  }
  if (b->before != 0) {
    dc_pool_block_t *last = (dc_pool_block_t *)(void *)(p->at[i] + at - b->before);
    if ((last->size & 1u) == 0) {
      size += last->size;
      at -= last->size;
      b = last;
    }
  }
  b->size = size;
  if (at + size < p->size[i])
    ((dc_pool_block_t *)(void *)(p->at[i] + at + size))->before = size;
  if (size > p->room[i])
    p->room[i] = size;
  return 1;
}

/* Gives back a segment with nothing in it. */
static inline int dc_pool_release(dc_pool_t *p, int i) {
  if (i < 0 || i >= p->count || p->live[i] != 0)
    return 0;
  free(p->at[i]);
  --p->count;
  p->at[i] = p->at[p->count];
  p->size[i] = p->size[p->count];
  p->live[i] = p->live[p->count];
  p->room[i] = p->room[p->count];
  return 1;
}

#endif
