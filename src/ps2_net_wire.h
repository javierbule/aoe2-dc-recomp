#ifndef AOE2DC_PS2_NET_WIRE_H
#define AOE2DC_PS2_NET_WIRE_H

#include <stddef.h>
#include <stdint.h>
#include "ps2_net_bytes.h"

/* Packets over a line of bytes that loses and spoils them: a mark before and
 * after, the bytes that look like one written as two, and a check at the end.
 * After an error it goes on at the next mark. */
enum { PS2_NET_WIRE_MAX = 2 * (PS2_NET_PACKET_MAX + 4) + 2 }; /* bytes, at worst */

typedef struct {
    uint8_t data[PS2_NET_PACKET_MAX + 4];
    uint16_t size;
    uint8_t inside, escaped;
    uint32_t good, bad;
} ps2_net_wire_t;

/* Bytes written, or 0 when they do not fit. */
size_t ps2_net_wire_write(const uint8_t *packet, size_t size, uint8_t *out, size_t room);
/* One byte of the line. The size of the packet that it completes, which is in
 * `data` until the next call, or 0. */
int ps2_net_wire_read(ps2_net_wire_t *wire, uint8_t byte);

#endif
