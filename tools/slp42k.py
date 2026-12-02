#!/usr/bin/env python3
"""Decoder for the PS2 "4.2k" shape format (reverse engineered from SLES-50282 data).

Layout: "4.2k", u32 frame count, then 16-byte frame records:
  u32 command table offset, u16 outline offset, u16 palette id,
  u16 width, u16 height, i16 hotspot x, i16 hotspot y.
Outline: 2 bytes per row (left, right). 0xFF/0xFF marks... see decode_row.
Command table: one offset per row, relative to the command table start. It is
u16 when the first entry equals 2*height, u32 when it equals 4*height.
Row bytecode: Genie SLP 2.0 command set, terminated by 0x0F.
"""
import struct
import sys

TRANSPARENT = -1
SHADOW = -2
PLAYER = 0x10000


class FormatError(Exception):
    pass


def frames(blob):
    if blob[:4] != b'4.2k':
        raise FormatError('tag')
    count = struct.unpack_from('<I', blob, 4)[0]
    out = []
    for i in range(count):
        cmd, outline, pal, w, h, hx, hy = struct.unpack_from('<IHHHHhh', blob, 8 + 16 * i)
        out.append(dict(cmd=cmd, outline=outline, palette=pal, w=w, h=h, hx=hx, hy=hy))
    return out


def decode_row(blob, pos, end, width, start_x):
    row = [TRANSPARENT] * width
    x = start_x

    def put(value, n=1):
        nonlocal x
        if x + n > width:
            raise FormatError('row overflow x=%d n=%d w=%d' % (x, n, width))
        for k in range(n):
            row[x + k] = value
        x += n

    while True:
        if pos >= end:
            raise FormatError('no end-of-row')
        b = blob[pos]
        pos += 1
        lo2, lo4 = b & 3, b & 15
        if b == 0x0F:
            return row, x, pos
        if lo2 == 0:
            n = b >> 2
            for k in range(n):
                put(blob[pos + k])
            pos += n
        elif lo2 == 1:
            x += b >> 2
        elif lo4 == 2:
            n = ((b & 0xF0) << 4) + blob[pos]
            pos += 1
            for k in range(n):
                put(blob[pos + k])
            pos += n
        elif lo4 == 3:
            x += ((b & 0xF0) << 4) + blob[pos]
            pos += 1
        elif lo4 in (6, 7, 10, 11):
            n = b >> 4
            if n == 0:
                n = blob[pos]
                pos += 1
            if lo4 == 6:
                for k in range(n):
                    put(PLAYER | blob[pos + k])
                pos += n
            elif lo4 == 7:
                put(blob[pos], n)
                pos += 1
            elif lo4 == 10:
                put(PLAYER | blob[pos], n)
                pos += 1
            else:
                put(SHADOW, n)
        elif lo4 == 14:
            if b in (0x0E, 0x1E, 0x2E, 0x3E):
                continue
            if b in (0x4E, 0x6E):
                put(SHADOW)
            elif b in (0x5E, 0x7E):
                n = blob[pos]
                pos += 1
                put(SHADOW, n)
            else:
                raise FormatError('extended %02x' % b)
        else:
            raise FormatError('command %02x' % b)
        if x > width:
            raise FormatError('skip overflow')


def row_offsets(blob, f):
    h = f['h']
    if struct.unpack_from('<H', blob, f['cmd'])[0] == 2 * h:
        return list(struct.unpack_from('<%dH' % h, blob, f['cmd']))
    if struct.unpack_from('<I', blob, f['cmd'])[0] == 4 * h:
        return list(struct.unpack_from('<%dI' % h, blob, f['cmd']))
    raise FormatError('row table')


def decode(blob, index=0, use_outline=False):
    f = frames(blob)[index]
    rows = []
    stats = []
    offsets = row_offsets(blob, f)
    for r in range(f['h']):
        rel = offsets[r]
        left, right = blob[f['outline'] + 2 * r], blob[f['outline'] + 2 * r + 1]
        start = left if use_outline and left != 0xFF else 0
        row, x, _ = decode_row(blob, f['cmd'] + rel, len(blob), f['w'], start)
        rows.append(row)
        stats.append((left, right, x))
    return f, rows, stats


if __name__ == '__main__':
    sys.path.insert(0, __file__.rsplit('/', 1)[0])
    from drs_list import read_drs
    data, entries = read_drs(sys.argv[1])
    use_outline = len(sys.argv) > 2
    ok = bad = 0
    errors = {}
    for ext, ident, start, size in entries:
        blob = data[start:start + size]
        if blob[:4] != b'4.2k':
            continue
        for i in range(len(frames(blob))):
            try:
                decode(blob, i, use_outline)
                ok += 1
            except (FormatError, IndexError, struct.error) as e:
                bad += 1
                key = str(e).split(' x=')[0]
                errors.setdefault(key, []).append((ident, i))
    print('frames ok', ok, 'bad', bad)
    for k, v in sorted(errors.items(), key=lambda kv: -len(kv[1]))[:10]:
        print(len(v), k, v[:5])
