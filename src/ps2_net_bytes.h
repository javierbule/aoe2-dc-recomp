#ifndef AOE2DC_PS2_NET_BYTES_H
#define AOE2DC_PS2_NET_BYTES_H

#include <stddef.h>
#include <stdint.h>

enum { PS2_NET_PACKET_MAX = 1024 }; /* bytes, below what a frame carries */

/* Little endian, and the check of packets and files: go on with the last. */
void ps2_net_put32(uint8_t *out, uint32_t value);
uint32_t ps2_net_get32(const uint8_t *in);
uint32_t ps2_net_crc(uint32_t last, const uint8_t *data, size_t size);

#endif
