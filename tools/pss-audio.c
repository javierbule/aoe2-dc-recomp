#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    FILE *input, *output;
    unsigned char packet[65536];
    unsigned window = 0xffffff;
    size_t written = 0;
    int byte, result = EXIT_FAILURE;

    if(argc != 3) {
        fprintf(stderr, "Usage: %s input.PSS output.ads\n", argv[0]);
        return EXIT_FAILURE;
    }
    input = fopen(argv[1], "rb");
    if(input == NULL) {
        perror(argv[1]);
        return EXIT_FAILURE;
    }
    output = fopen(argv[2], "wb");
    if(output == NULL) {
        perror(argv[2]);
        fclose(input);
        return EXIT_FAILURE;
    }
    while((byte = fgetc(input)) != EOF) {
        unsigned id, length, start;
        window = ((window << 8) | (unsigned)byte) & 0xffffff;
        if(window != 1)
            continue;
        byte = fgetc(input);
        if(byte == EOF)
            goto invalid;
        id = (unsigned)byte;
        window = 0xffffff;
        if(id == 0xb9)
            break;
        if(id == 0xba) {
            if(fread(packet, 1, 10, input) != 10 ||
               (packet[0] & 0xc0) != 0x40 ||
               fseek(input, packet[9] & 7, SEEK_CUR) != 0)
                goto invalid;
            continue;
        }
        if(id < 0xbb)
            goto invalid;
        if(fread(packet, 1, 2, input) != 2)
            goto invalid;
        length = ((unsigned)packet[0] << 8) | packet[1];
        if(length == 0 || fread(packet, 1, length, input) != length)
            goto invalid;
        if(id != 0xbd)
            continue;
        if(length < 6 || (packet[0] & 0xc0) != 0x80)
            goto invalid;
        start = 3 + packet[2];
        while(start < length && packet[start] == 0xff)
            ++start;
        if(start + 3 > length || packet[start] != 0xa0)
            goto invalid;
        start += 3;
        if(written == 0 &&
           (length - start < 40 || memcmp(packet + start, "SShd", 4) != 0 ||
            memcmp(packet + start + 32, "SSbd", 4) != 0))
            goto invalid;
        if(fwrite(packet + start, 1, length - start, output) != length - start)
            goto invalid;
        written += length - start;
    }
    if(ferror(input) || written < 40)
        goto invalid;
    result = EXIT_SUCCESS;
    goto done;

invalid:
    fprintf(stderr, "Invalid/truncated PSS or unsupported private audio: %s at %ld\n",
            argv[1], ftell(input));
done:
    fclose(input);
    if(fclose(output) != 0)
        result = EXIT_FAILURE;
    return result;
}
