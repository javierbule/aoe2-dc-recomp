#!/usr/bin/env python3
"""List an Ensemble DRS archive and the frame sizes of its SLP entries."""
import struct
import sys


SIGNATURE = b'Copyright (c) 1997 Ensemble Studios'


def archive_bases(data):
    bases, at = [], data.find(SIGNATURE)
    while at >= 0:
        bases.append(at)
        at = data.find(SIGNATURE, at + 1)
    return bases


def read_archive(data, base):
    """Entries of the DRS archive at base; offsets in the archive are base-relative."""
    tables = struct.unpack_from('<i', data, base + 56)[0]
    entries = []
    for t in range(tables):
        ext, offset, count = struct.unpack_from('<4sii', data, base + 64 + t * 12)
        ext = ext[::-1].decode('latin-1').strip()
        for i in range(count):
            ident, start, size = struct.unpack_from('<iii', data, base + offset + i * 12)
            entries.append((ext, ident, base + start, size))
    return entries


def read_drs(path, archive=0):
    with open(path, 'rb') as f:
        data = f.read()
    return data, read_archive(data, archive_bases(data)[archive])


def slp_frames(blob):
    if len(blob) < 32 or blob[:3] != b'2.0':
        return None
    count = struct.unpack_from('<i', blob, 4)[0]
    frames = []
    for i in range(min(count, 512)):
        base = 32 + i * 32
        if base + 32 > len(blob):
            break
        cmd, outline, palette, props, w, h, hx, hy = struct.unpack_from('<IIIIiiii', blob, base)
        frames.append((w, h, palette, props))
    return blob[:4].decode('latin-1'), count, frames


def main():
    data, entries = read_drs(sys.argv[1])
    for ext, ident, start, size in entries:
        blob = data[start:start + size]
        info = slp_frames(blob) if ext == 'slp' else None
        if info:
            version, count, frames = info
            w, h, pal, props = frames[0] if frames else (0, 0, 0, 0)
            maxw = max((f[0] for f in frames), default=0)
            maxh = max((f[1] for f in frames), default=0)
            print(f'{ext} {ident:6d} size {size:8d} {version} frames {count:4d} '
                  f'first {w}x{h} max {maxw}x{maxh} pal {pal} props {props:#x}')
        else:
            print(f'{ext} {ident:6d} size {size:8d} head {blob[:8].hex()}')


if __name__ == '__main__':
    main()
