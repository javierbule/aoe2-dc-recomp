#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>

#include "media_reader.h"

#ifdef __DREAMCAST__
#include <kos/mutex.h>
#include <kos/thread.h>
#endif

#define READER_RING_BYTES (512u * 1024u)
/* Small enough that one CD read never holds the disc longer than the AICA
 * buffer lasts, large enough to stay close to the drive's sequential speed. */
#define READER_CHUNK_BYTES (32u * 1024u)

struct media_reader {
    /* Raw descriptor: stdio would split every chunk into small CD commands. */
    int fd;
    size_t size;
    uint8_t *ring;
    uint8_t *chunk;
    size_t head, count;
    int eof;
    int quit;
    /* Times the decoder found the ring empty and had to wait for the disc. */
    unsigned stalls;
#ifdef __DREAMCAST__
    mutex_t lock;
    kthread_t *thread;
#endif
};

#ifdef __DREAMCAST__
#define READER_LOCK(r) mutex_lock(&(r)->lock)
#define READER_UNLOCK(r) mutex_unlock(&(r)->lock)
#else
#define READER_LOCK(r) ((void)0)
#define READER_UNLOCK(r) ((void)0)
#endif

/* Reads one chunk into the ring. Returns 1 after reading, 0 when the ring is
 * full and -1 once the file has ended. */
static int reader_fill(media_reader_t *r) {
    size_t space, got, tail, first;
    int eof;

    READER_LOCK(r);
    space = READER_RING_BYTES - r->count;
    eof = r->eof;
    READER_UNLOCK(r);
    if(eof)
        return -1;
    if(space < READER_CHUNK_BYTES)
        return 0;

    {
        ssize_t n = read(r->fd, r->chunk, READER_CHUNK_BYTES);
        got = n > 0 ? (size_t)n : 0;
    }

    READER_LOCK(r);
    tail = (r->head + r->count) % READER_RING_BYTES;
    first = READER_RING_BYTES - tail < got ? READER_RING_BYTES - tail : got;
    memcpy(r->ring + tail, r->chunk, first);
    memcpy(r->ring, r->chunk + first, got - first);
    r->count += got;
    if(got < READER_CHUNK_BYTES)
        r->eof = 1;
    READER_UNLOCK(r);
    return 1;
}

#ifdef __DREAMCAST__
static void *reader_thread(void *arg) {
    media_reader_t *r = arg;
    for(;;) {
        int quit, state;
        READER_LOCK(r);
        quit = r->quit;
        READER_UNLOCK(r);
        if(quit)
            break;
        state = reader_fill(r);
        if(state < 0)
            break;
        if(state == 0)
            thd_sleep(10);
    }
    return NULL;
}
#endif

media_reader_t *media_reader_open(const char *path) {
    media_reader_t *r = calloc(1, sizeof(*r));
    long size;

    if(r == NULL)
        return NULL;
    r->fd = -1;
#ifdef __DREAMCAST__
    mutex_init(&r->lock, MUTEX_TYPE_NORMAL);
#endif
    r->fd = open(path, O_RDONLY);
    if(r->fd < 0 || (size = (long)lseek(r->fd, 0, SEEK_END)) <= 0 ||
       lseek(r->fd, 0, SEEK_SET) != 0) {
        media_reader_close(r);
        return NULL;
    }
    r->size = (size_t)size;
    r->ring = malloc(READER_RING_BYTES);
    r->chunk = aligned_alloc(32, READER_CHUNK_BYTES);
    if(r->ring == NULL || r->chunk == NULL) {
        media_reader_close(r);
        return NULL;
    }
#ifdef __DREAMCAST__
    {
        kthread_attr_t attr;
        memset(&attr, 0, sizeof(attr));
        attr.label = "movie-reader";
        /* Mostly blocked on the drive: it must not wait behind a video decode
           every time a CD command step completes. */
        attr.prio = PRIO_DEFAULT - 2;
        /* NULL keeps the synchronous fallback if the thread cannot start. */
        r->thread = thd_create_ex(&attr, reader_thread, r);
    }
#endif
    return r;
}

size_t media_reader_size(const media_reader_t *r) {
    return r->size;
}

unsigned media_reader_stalls(const media_reader_t *r) {
    return r->stalls;
}

size_t media_reader_read(media_reader_t *r, uint8_t *dst, size_t size) {
    size_t done = 0;

    while(done < size) {
        size_t n, first;
        int eof;

        READER_LOCK(r);
        n = r->count < size - done ? r->count : size - done;
        first = READER_RING_BYTES - r->head < n ? READER_RING_BYTES - r->head : n;
        memcpy(dst + done, r->ring + r->head, first);
        memcpy(dst + done + first, r->ring, n - first);
        r->head = (r->head + n) % READER_RING_BYTES;
        r->count -= n;
        eof = r->eof;
        READER_UNLOCK(r);
        done += n;
        if(n != 0)
            continue;
        if(eof)
            break;
        ++r->stalls;
#ifdef __DREAMCAST__
        if(r->thread != NULL) {
            thd_sleep(1);
            continue;
        }
#endif
        reader_fill(r);
    }
    return done;
}

void media_reader_close(media_reader_t *r) {
    if(r == NULL)
        return;
#ifdef __DREAMCAST__
    if(r->thread != NULL) {
        READER_LOCK(r);
        r->quit = 1;
        READER_UNLOCK(r);
        thd_join(r->thread, NULL);
    }
    mutex_destroy(&r->lock);
#endif
    if(r->fd >= 0)
        close(r->fd);
    free(r->ring);
    free(r->chunk);
    free(r);
}
