#!/usr/bin/env python3
"""Export the PS2 main-menu background from the user's ALL_DATA.BIN for Dreamcast.

Reads screen definition 50081 (interface archive) to find its background image
and palette, then writes a raw little-endian RGB565 image with a small header:
  "AOEM", u16 width, u16 height, then width*height pixels.
"""
import re
import struct
import sys

sys.path.insert(0, __file__.rsplit('/', 1)[0])
from drs_list import read_drs  # noqa: E402
from render_ui import jasc, raw_image  # noqa: E402

MAIN_MENU_SCREEN = 50081
CURSOR_SHAPE = 51000  # "mcursors", referenced by the screen's cursor_file
CURSOR_FRAME = 0
GAME_PALETTE = 50500  # in-game interface palette
TRANSPARENT = 255


def screen(data, by, ident):
    start, size = by[('bina', ident)]
    text = data[start:start + size].decode('latin-1')
    background = re.search(r'background1_files\s+\S+\s+\S+\s+(\d+)', text)
    palette = re.search(r'palette_file\s+\S+\s+(\d+)', text)
    if background is None or palette is None:
        raise ValueError('screen %d has no background or palette' % ident)
    return int(background.group(1)), int(palette.group(1))


def cursor(data, by, palette_rgb):
    """Frame 0 of the cursor shape as ARGB1555 in a 32x32 texture."""
    start, size = by[('slp', CURSOR_SHAPE)]
    blob = data[start:start + size]
    zero, count, kind = struct.unpack_from('<IHH', blob, 0)
    if zero != 0 or kind != 1 or count <= CURSOR_FRAME:
        raise ValueError('unexpected cursor shape')
    offset, _, _, w, h, hx, hy = struct.unpack_from('<IHHHHhh', blob, 8 + 16 * CURSOR_FRAME)
    stride = (w + 7) & ~7
    if w > 32 or h > 32 or offset + stride * h > size:
        raise ValueError('cursor frame does not fit')
    out = bytearray(b'AOEC' + struct.pack('<HHhh', w, h, hx, hy))
    for y in range(32):
        for x in range(32):
            v = blob[offset + y * stride + x] if x < w and y < h else TRANSPARENT
            if v == TRANSPARENT:
                out += struct.pack('<H', 0)
            else:
                r, g, b = palette_rgb[v]
                out += struct.pack('<H', 0x8000 | ((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3))
    return out, w, h


def cursor_set(data, by):
    """Every frame of the cursor shape with the in-game palette (ARGB1555).

    Layout: "AOEK", u16 count, then per frame i16 w, h, hx, hy followed by
    w*h little-endian ARGB1555 pixels (bit 15 clear = transparent).
    """
    start, size = by[('bina', GAME_PALETTE)]
    palette_rgb = jasc(data[start:start + size])
    start, size = by[('slp', CURSOR_SHAPE)]
    blob = data[start:start + size]
    zero, count, kind = struct.unpack_from('<IHH', blob, 0)
    if zero != 0 or kind != 1:
        raise ValueError('unexpected cursor shape')
    out = bytearray(b'AOEK' + struct.pack('<H', count))
    for i in range(count):
        offset, _, _, w, h, hx, hy = struct.unpack_from('<IHHHHhh', blob, 8 + 16 * i)
        stride = (w + 7) & ~7
        if w > 48 or h > 48 or offset + stride * h > size:
            raise ValueError('cursor frame %d does not fit' % i)
        out += struct.pack('<hhhh', w, h, hx, hy)
        for y in range(h):
            for x in range(w):
                v = blob[offset + y * stride + x]
                if v == TRANSPARENT:
                    out += struct.pack('<H', 0)
                else:
                    r, g, b = palette_rgb[v]
                    out += struct.pack('<H', 0x8000 | ((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3))
    return out, count


def rgb565(r, g, b):
    return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)


def main():
    if len(sys.argv) not in (4, 5):
        sys.exit('usage: export_menu.py ALL_DATA.BIN MAIN.BIN CURSOR.BIN [CURSORS.BIN]')
    data, entries = read_drs(sys.argv[1], 1)
    by = {(e[0], e[1]): (e[2], e[3]) for e in entries}
    image_id, palette_id = screen(data, by, MAIN_MENU_SCREEN)
    start, size = by[('bina', palette_id)]
    palette_rgb = jasc(data[start:start + size])
    palette = [rgb565(*c) for c in palette_rgb]
    if len(palette) != 256:
        raise ValueError('palette %d has %d colours' % (palette_id, len(palette)))
    start, size = by[('slp', image_id)]
    w, h, stride, pixels = raw_image(data[start:start + size])
    out = bytearray(b'AOEM' + struct.pack('<HH', w, h))
    for y in range(h):
        row = pixels[y * stride:y * stride + w]
        out += struct.pack('<%dH' % w, *(palette[p] for p in row))
    with open(sys.argv[2], 'wb') as f:
        f.write(out)
    print('menu: screen %d image %d palette %d -> %dx%d, %d bytes'
          % (MAIN_MENU_SCREEN, image_id, palette_id, w, h, len(out)))
    pointer, cw, ch = cursor(data, by, palette_rgb)
    with open(sys.argv[3], 'wb') as f:
        f.write(pointer)
    print('menu: cursor %d frame %d -> %dx%d' % (CURSOR_SHAPE, CURSOR_FRAME, cw, ch))
    if len(sys.argv) == 5:
        cursors, count = cursor_set(data, by)
        with open(sys.argv[4], 'wb') as f:
            f.write(cursors)
        print('menu: in-game cursors %d -> %d frames, %d bytes' % (CURSOR_SHAPE, count, len(cursors)))


if __name__ == '__main__':
    main()
