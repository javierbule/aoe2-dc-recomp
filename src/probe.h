#ifndef AOE2DC_PROBE_H
#define AOE2DC_PROBE_H

#include <stdio.h>

typedef enum {
    PROBE_OK,
    PROBE_IO_ERROR,
    PROBE_WRONG_ELF,
    PROBE_WRONG_SIZE
} probe_result_t;

typedef void (*probe_progress_t)(unsigned percent, void *context);

probe_result_t probe_elf(FILE *file, probe_progress_t progress, void *context);

typedef enum {
    ARCHIVE_OK,
    ARCHIVE_IO_ERROR,
    ARCHIVE_INVALID
} archive_result_t;

archive_result_t probe_archive(FILE *file, unsigned *entries);

#endif
