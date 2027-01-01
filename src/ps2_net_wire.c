#include "ps2_net_wire.h"

enum { MARK = 0x7E, ESCAPE = 0x7D, CHANGE = 0x20 };

static size_t put(uint8_t *out, size_t at, size_t room, uint8_t byte) {
    const int two = byte == MARK || byte == ESCAPE;
    if(at + 1u + (unsigned)two > room)
        return room + 1;
    if(two) {
        out[at++] = ESCAPE;
        byte ^= CHANGE;
    }
    out[at++] = byte;
    return at;
}

size_t ps2_net_wire_write(const uint8_t *packet, size_t size, uint8_t *out, size_t room) {
    uint8_t check[4];
    size_t at = 1;
    if(packet == NULL || size == 0 || size > PS2_NET_PACKET_MAX || room < 2)
        return 0;
    ps2_net_put32(check, ps2_net_crc(0, packet, size));
    out[0] = MARK;
    for(size_t i = 0; i < size + 4 && at <= room; ++i)
        at = put(out, at, room, i < size ? packet[i] : check[i - size]);
    if(at + 1 > room)
        return 0;
    out[at++] = MARK;
    return at;
}

int ps2_net_wire_read(ps2_net_wire_t *w, uint8_t byte) {
    int size = 0;
    if(byte == MARK) {
        if(w->inside && w->size > 4 && !w->escaped &&
           ps2_net_get32(w->data + w->size - 4) == ps2_net_crc(0, w->data, w->size - 4u)) {
            size = w->size - 4;
            ++w->good;
        } else if(w->inside && w->size > 0)
            ++w->bad;
        /* The one that ends a packet may also start the next. */
        w->inside = 1;
        w->escaped = 0;
        w->size = 0;
        return size;
    }
    if(!w->inside)
        return 0;
    if(byte == ESCAPE && !w->escaped) {
        w->escaped = 1;
        return 0;
    }
    if(w->size >= sizeof w->data) {
        w->inside = 0;
        ++w->bad;
        return 0;
    }
    w->data[w->size++] = w->escaped ? byte ^ CHANGE : byte;
    w->escaped = 0;
    return 0;
}
