#include "ps2_net_bytes.h"

void ps2_net_put32(uint8_t *out, uint32_t v) {
    for(int i = 0; i < 4; ++i)
        out[i] = (uint8_t)(v >> 8 * i);
}

uint32_t ps2_net_get32(const uint8_t *in) {
    return in[0] | (uint32_t)in[1] << 8 | (uint32_t)in[2] << 16 | (uint32_t)in[3] << 24;
}

uint32_t ps2_net_crc(uint32_t last, const uint8_t *data, size_t size) {
    static uint32_t table[256];
    uint32_t crc = ~last;
    if(table[1] == 0)
        for(uint32_t i = 0; i < 256; ++i) {
            uint32_t v = i;
            for(int k = 0; k < 8; ++k)
                v = v >> 1 ^ (0xEDB88320u & (0u - (v & 1u)));
            table[i] = v;
        }
    while(size-- > 0)
        crc = crc >> 8 ^ table[(crc ^ *data++) & 0xFFu];
    return ~crc;
}
