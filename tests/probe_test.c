#include "../src/probe.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

#define EXPECTED_SIZE 4076904u

static FILE *fixture(size_t size, int valid_header) {
    unsigned char buffer[4096] = {0};
    FILE *file = tmpfile();
    size_t remaining = size;
    assert(file != NULL);

    if(valid_header) {
        memcpy(buffer, "\x7f" "ELF", 4);
        buffer[4] = 1;
        buffer[5] = 1;
        buffer[16] = 2;
        buffer[18] = 8;
    }
    while(remaining > 0) {
        size_t count = remaining < sizeof(buffer) ? remaining : sizeof(buffer);
        assert(fwrite(buffer, 1, count, file) == count);
        remaining -= count;
        memset(buffer, 0, sizeof(buffer));
    }
    rewind(file);
    return file;
}

static FILE *archive_fixture(int valid) {
    unsigned char bytes[128] = {0};
    FILE *file = tmpfile();
    assert(file != NULL);
    bytes[68] = 76;
    bytes[72] = 2;
    bytes[76] = 2;
    bytes[80] = 100;
    bytes[84] = 12;
    bytes[88] = 5;
    bytes[92] = valid ? 112 : 127;
    bytes[96] = 16;
    assert(fwrite(bytes, 1, sizeof(bytes), file) == sizeof(bytes));
    rewind(file);
    return file;
}

int main(int argc, char **argv) {
    FILE *file;
    unsigned entries = 0;

    assert(probe_elf(NULL, NULL, NULL) == PROBE_IO_ERROR);

    file = fixture(EXPECTED_SIZE, 1);
    assert(probe_elf(file, NULL, NULL) == PROBE_OK);
    fclose(file);

    file = fixture(EXPECTED_SIZE - 1, 1);
    assert(probe_elf(file, NULL, NULL) == PROBE_WRONG_SIZE);
    fclose(file);

    file = fixture(EXPECTED_SIZE + 1, 1);
    assert(probe_elf(file, NULL, NULL) == PROBE_WRONG_SIZE);
    fclose(file);

    file = fixture(EXPECTED_SIZE, 0);
    assert(probe_elf(file, NULL, NULL) == PROBE_WRONG_ELF);
    fclose(file);

    assert(probe_archive(NULL, &entries) == ARCHIVE_IO_ERROR);
    file = archive_fixture(1);
    assert(probe_archive(file, &entries) == ARCHIVE_OK && entries == 2);
    fclose(file);
    file = archive_fixture(0);
    assert(probe_archive(file, &entries) == ARCHIVE_INVALID);
    fclose(file);
    file = archive_fixture(1);
    assert(fseek(file, 92, SEEK_SET) == 0);
    assert(fputc(0, file) != EOF);
    assert(fseek(file, 96, SEEK_SET) == 0);
    assert(fputc(0, file) != EOF);
    rewind(file);
    assert(probe_archive(file, &entries) == ARCHIVE_OK && entries == 2);
    fclose(file);

    file = fixture(EXPECTED_SIZE, 1);
    assert(fseek(file, 18, SEEK_SET) == 0);
    assert(fputc(3, file) != EOF);
    rewind(file);
    assert(probe_elf(file, NULL, NULL) == PROBE_WRONG_ELF);
    fclose(file);

    if(argc > 1) {
        file = fopen(argv[1], "rb");
        assert(file != NULL);
        assert(probe_elf(file, NULL, NULL) == PROBE_OK);
        fclose(file);
    }
    if(argc > 2) {
        file = fopen(argv[2], "rb");
        assert(file != NULL);
        assert(probe_archive(file, &entries) == ARCHIVE_OK && entries == 1347);
        fclose(file);
    }
    puts("probe: OK");
    return 0;
}
