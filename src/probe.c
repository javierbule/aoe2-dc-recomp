#include "probe.h"

#include <stdint.h>
#include <string.h>

#define EXPECTED_SIZE 4076904u
#define ARCHIVE_HEADER_SIZE 76u
#define ARCHIVE_ENTRY_SIZE 12u

static uint32_t read_le32(const unsigned char *data) {
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8) |
           ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
}

probe_result_t probe_elf(FILE *file, probe_progress_t progress, void *context) {
    unsigned char buffer[32768];
    size_t read_count;
    size_t total = 0;
    unsigned last_percent = 0;

    if(file == NULL)
        return PROBE_IO_ERROR;

    while((read_count = fread(buffer, 1, sizeof(buffer), file)) != 0) {
        if(total == 0) {
            if(read_count < 20 || memcmp(buffer, "\x7f" "ELF", 4) != 0 ||
               buffer[4] != 1 || buffer[5] != 1 ||
               buffer[16] != 2 || buffer[17] != 0 ||
               buffer[18] != 8 || buffer[19] != 0)
                return PROBE_WRONG_ELF;
        }

        total += read_count;
        if(total > EXPECTED_SIZE)
            return PROBE_WRONG_SIZE;

        if(progress != NULL) {
            unsigned percent = (unsigned)((uint64_t)total * 100 / EXPECTED_SIZE);
            if(percent >= last_percent + 5 || percent == 100) {
                progress(percent, context);
                last_percent = percent;
            }
        }
    }

    if(ferror(file))
        return PROBE_IO_ERROR;
    if(total != EXPECTED_SIZE)
        return PROBE_WRONG_SIZE;
    return PROBE_OK;
}

archive_result_t probe_archive(FILE *file, unsigned *entries) {
    unsigned char header[ARCHIVE_HEADER_SIZE];
    unsigned char record[ARCHIVE_ENTRY_SIZE];
    unsigned count, i;
    long file_size;
    uint64_t payload_start;

    if(file == NULL || entries == NULL)
        return ARCHIVE_IO_ERROR;
    if(fseek(file, 0, SEEK_END) != 0 || (file_size = ftell(file)) < 0 ||
       fseek(file, 0, SEEK_SET) != 0)
        return ARCHIVE_IO_ERROR;
    if(fread(header, 1, sizeof(header), file) != sizeof(header))
        return ferror(file) ? ARCHIVE_IO_ERROR : ARCHIVE_INVALID;
    count = read_le32(header + 72);
    payload_start = ARCHIVE_HEADER_SIZE + (uint64_t)count * ARCHIVE_ENTRY_SIZE;
    if(read_le32(header + 68) != ARCHIVE_HEADER_SIZE ||
       count == 0 || count > 10000 || payload_start > (uint64_t)file_size)
        return ARCHIVE_INVALID;

    for(i = 0; i < count; ++i) {
        uint32_t offset, size;
        if(fread(record, 1, sizeof(record), file) != sizeof(record))
            return ferror(file) ? ARCHIVE_IO_ERROR : ARCHIVE_INVALID;
        offset = read_le32(record + 4);
        size = read_le32(record + 8);
        if((offset == 0 && size == 0))
            continue;
        if(offset < payload_start || (uint64_t)offset + size > (uint64_t)file_size)
            return ARCHIVE_INVALID;
    }

    *entries = count;
    return ARCHIVE_OK;
}
