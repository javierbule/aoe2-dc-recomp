#!/usr/bin/env python3
"""Render interface-archive images of the user's own disc to PNG for inspection."""
import struct
import sys
import zlib

sys.path.insert(0, __file__.rsplit('/', 1)[0])
from drs_list import read_drs  # noqa: E402


def jasc(text):
    lines = text.decode('latin-1').split('\n')
    count = int(lines[2])
    return [tuple(int(v) for v in lines[3 + i].split()[:3]) for i in range(count)]


def raw_image(blob):
    zero, count, kind = struct.unpack_from('<IHH', blob, 0)
    offset, _, pal, w, h = struct.unpack_from('<IHHHH', blob, 8)
    stride = (len(blob) - offset) // h
    if zero != 0 or count != 1 or kind != 1 or stride < w or offset + stride * h != len(blob):
        raise ValueError('not a raw interface image (count %d kind %d)' % (count, kind))
    return w, h, stride, blob[offset:]


def write_png(path, w, h, rgb_rows):
    raw = b''.join(b'\x00' + bytes(row) for row in rgb_rows)
    def chunk(tag, payload):
        return struct.pack('>I', len(payload)) + tag + payload + struct.pack('>I', zlib.crc32(tag + payload))
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0))
                + chunk(b'IDAT', zlib.compress(raw, 6)) + chunk(b'IEND', b''))


def main():
    data, entries = read_drs(sys.argv[1], 1)
    by = {(e[0], e[1]): e for e in entries}
    image_id, palette_id, out = int(sys.argv[2]), int(sys.argv[3]), sys.argv[4]
    _, _, ps, pz = by[('bina', palette_id)]
    palette = jasc(data[ps:ps + pz])
    _, _, s, z = by[('slp', image_id)]
    w, h, stride, pixels = raw_image(data[s:s + z])
    rows = []
    for y in range(h):
        row = []
        for x in range(w):
            row.extend(palette[pixels[y * stride + x]])
        rows.append(row)
    write_png(out, w, h, rows)
    print(out, w, h, 'stride', stride)


if __name__ == '__main__':
    main()
