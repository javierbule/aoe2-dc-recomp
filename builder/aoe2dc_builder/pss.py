"""Extract the PS2 ADPCM (SShd/SSbd) audio stream from a PSS movie.

Python port of tools/pss-audio.c. The output is a Sony .ads stream that
ffmpeg's `ads` demuxer can decode.
"""


class PssError(Exception):
    pass


def extract_audio(data):
    out = bytearray()
    size, pos = len(data), 0
    while True:
        at = data.find(b'\0\0\1', pos)
        if at < 0 or at + 3 >= size:
            break
        ident, pos = data[at + 3], at + 4
        if ident == 0xb9:
            break
        if ident == 0xba:
            if pos + 10 > size or (data[pos] & 0xc0) != 0x40:
                raise PssError('invalid pack header at %d' % pos)
            pos += 10 + (data[pos + 9] & 7)
            continue
        if ident < 0xbb or pos + 2 > size:
            raise PssError('invalid stream id at %d' % pos)
        length = (data[pos] << 8) | data[pos + 1]
        pos += 2
        packet = data[pos:pos + length]
        if length == 0 or len(packet) != length:
            raise PssError('truncated packet at %d' % pos)
        pos += length
        if ident != 0xbd:
            continue
        if length < 6 or (packet[0] & 0xc0) != 0x80:
            raise PssError('invalid private stream at %d' % pos)
        start = 3 + packet[2]
        while start < length and packet[start] == 0xff:
            start += 1
        if start + 3 > length or packet[start] != 0xa0:
            raise PssError('unsupported private audio at %d' % pos)
        start += 3
        if not out and (length - start < 40 or packet[start:start + 4] != b'SShd'
                        or packet[start + 32:start + 36] != b'SSbd'):
            raise PssError('missing SShd/SSbd audio header')
        out += packet[start:]
    if len(out) < 40:
        raise PssError('no audio stream found')
    return bytes(out)
