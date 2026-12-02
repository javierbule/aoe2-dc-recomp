"""Audio/Data self-boot DiscJuggler (.cdi) writer.

Python port of the audio/data mode of cdi4dc from img4dc by SiZiOUS
(https://github.com/sizious/img4dc, GPLv3). The output is byte-identical to
`cdi4dc image.iso image.cdi` for the same ISO and header file name.

The ISO must be built for a data session that starts at LBA 11702
(mkisofs -C 0,11702) with IP.BIN in its first 16 sectors.
"""
import struct

import numpy as np

MSINFO_LBA = 11702
SECTOR = 2336
_AUDIO_LEAD = 352800
_AUDIO_TRACK = 710304
_GAP_COUNT = 75
_MIN_DATA_BLOCKS = 302
_BATCH = 2048

_GAP1 = {0x002: 0x20, 0x006: 0x20, 0x91c: 0x3f, 0x91d: 0x13, 0x91e: 0xb0, 0x91f: 0xbe}
_GAP2 = dict(zip(
    [0x008, 0x009, 0x00a, 0x00b, 0x00c, 0x00d, 0x00e, 0x00f, 0x010, 0x011, 0x012, 0x013, 0x014,
     0x808, 0x809, 0x80a, 0x80b, 0x818, 0x819, 0x81a, 0x81b, 0x81c, 0x81d, 0x81e, 0x81f, 0x820,
     0x821, 0x822, 0x823, 0x824, 0x85e, 0x85f, 0x860, 0x861, 0x86e, 0x86f, 0x870, 0x871, 0x872,
     0x873, 0x874, 0x875, 0x876, 0x877, 0x878, 0x879, 0x87a, 0x8b4, 0x8b5, 0x8b6, 0x8b7, 0x8c6,
     0x8c7, 0x8c8, 0x8c9, 0x8ca, 0x8cb, 0x8cc, 0x8cd, 0x8d0, 0x8d2, 0x8d3, 0x8d4, 0x8d5, 0x8d6,
     0x8d7, 0x8d8, 0x8d9, 0x8da, 0x8db, 0x8dc, 0x8dd, 0x8de, 0x8df, 0x8e0, 0x8e1, 0x8fa, 0x8fb,
     0x8fc, 0x8fd, 0x8fe, 0x8ff, 0x900, 0x901, 0x904, 0x906, 0x907, 0x908, 0x909, 0x90a, 0x90b,
     0x90c, 0x90d, 0x90e, 0x90f, 0x910, 0x911, 0x912, 0x913, 0x914, 0x915],
    [0x54, 0x44, 0x49, 0x01, 0x50, 0x01, 0x02, 0x02, 0x02, 0x80, 0xff, 0xff, 0xff,
     0x78, 0x62, 0x21, 0x6d, 0x93, 0x78, 0x85, 0xf5, 0x60, 0xf5, 0xf7, 0xf7, 0xf7,
     0x0b, 0xaa, 0xaa, 0xaa, 0x88, 0xa6, 0x63, 0xb7, 0xc7, 0x3c, 0xcc, 0xf4, 0x30,
     0xf4, 0xf5, 0xf5, 0xf5, 0x8b, 0x55, 0x55, 0x55, 0xf0, 0xc4, 0x42, 0xda, 0x63,
     0xb7, 0xd0, 0xf7, 0x59, 0x26, 0xea, 0x66, 0xd1, 0xf3, 0x15, 0x4d, 0xf5, 0xf8,
     0x31, 0x7e, 0x2f, 0x6b, 0xcc, 0x41, 0x80, 0xe0, 0xf2, 0x23, 0x40, 0x42, 0xda,
     0xcb, 0x22, 0x93, 0x5a, 0x1a, 0xa2, 0x7b, 0x0c, 0xbf, 0x10, 0xab, 0x05, 0xb2,
     0xe9, 0xaf, 0xdc, 0xcf, 0x4e, 0x0d, 0x6e, 0xcf, 0x77, 0x04]))
_AUDIO_INFO = {0x00: 0x02, 0x02: 0x96, 0x06: 0x2e, 0x07: 0x01, 0x24: 0xc4, 0x25: 0x01, 0x38: 0x02,
               0x41: 0xc4, 0x42: 0x01, 0x5a: 0xff, 0x5b: 0xff, 0x5c: 0xff, 0x5d: 0xff, 0x5e: 0xff,
               0x5f: 0xff, 0x60: 0xff, 0x61: 0xff, 0x62: 0x01, 0x66: 0x80, 0x6a: 0x02, 0x6e: 0x10,
               0x72: 0x44, 0x73: 0xac, 0xa0: 0xff, 0xa1: 0xff, 0xa2: 0xff, 0xa3: 0xff, 0xbd: 0x01}
_DATA_INFO = {0x00: 0x02, 0x02: 0x96, 0x06: 0x9c, 0x07: 0x04, 0x10: 0x02, 0x18: 0x01, 0x20: 0xb6,
              0x21: 0x2d, 0x38: 0x01, 0x3c: 0x04, 0x5a: 0xff, 0x5b: 0xff, 0x5c: 0xff, 0x5d: 0xff,
              0x5e: 0xff, 0x5f: 0xff, 0x60: 0xff, 0x61: 0xff, 0x62: 0x01, 0x66: 0x80, 0x6a: 0x02,
              0x6e: 0x10, 0x72: 0x44, 0x73: 0xac, 0xa0: 0xff, 0xa1: 0xff, 0xa2: 0xff, 0xa3: 0xff,
              0xb0: 0x02, 0xb8: 0xb6, 0xb9: 0x2d}
_HEAD_NEXT = {0x0b: 0x02, 0x16: 0x80, 0x17: 0x40, 0x18: 0x7e, 0x19: 0x05, 0x1d: 0x98}
_HEAD_END = {0x01: 0x01, 0x05: 0x01, 0x26: 0x06, 0x29: 0x80}
_TRACK_MARK = bytes([0, 0, 1, 0, 0, 0, 0xff, 0xff, 0xff, 0xff]) * 2


def _block(size, values):
    out = bytearray(size)
    for offset, value in values.items():
        out[offset] = value
    return out


def _tables():
    edc = np.zeros(256, np.uint32)
    for i in range(256):
        v = i
        for _ in range(8):
            v = (v >> 1) ^ (0xD8018001 if v & 1 else 0)
        edc[i] = v
    f = np.zeros(256, np.uint8)
    b = np.zeros(256, np.uint8)
    for i in range(256):
        j = (i << 1) ^ (0x11D if i & 0x80 else 0)
        f[i] = j & 0xff
        b[i ^ (j & 0xff)] = i
    return edc, f, b


_EDC, _ECC_F, _ECC_B = _tables()


def _ecc_indices(major_count, minor_count, major_mult, minor_inc):
    size = major_count * minor_count
    idx = np.zeros((major_count, minor_count), np.intp)
    for major in range(major_count):
        index = (major >> 1) * major_mult + (major & 1)
        for minor in range(minor_count):
            idx[major, minor] = index
            index += minor_inc
            if index >= size:
                index -= size
    return idx


_P_IDX = _ecc_indices(86, 24, 2, 86)
_Q_IDX = _ecc_indices(52, 43, 86, 88)


def _ecc_block(src, idx):
    a = np.zeros((src.shape[0], idx.shape[0]), np.uint8)
    b = np.zeros_like(a)
    for minor in range(idx.shape[1]):
        t = src[:, idx[:, minor]]
        a ^= t
        b ^= t
        a = _ECC_F[a]
    a = _ECC_B[_ECC_F[a] ^ b]
    return np.concatenate([a, a ^ b], axis=1)


def encode_mode2_form1(user_data):
    """Encode N*2048 bytes into N 2336-byte Mode 2 Form 1 sectors (zero subheader)."""
    n = len(user_data) // 2048
    sec = np.zeros((n, 2340), np.uint8)  # header(4) zeroed for P/Q + 2336 output bytes
    sec[:, 12:2060] = np.frombuffer(user_data, np.uint8, n * 2048).reshape(n, 2048)
    crc = np.zeros(n, np.uint32)
    body = sec[:, 4:2060]
    for col in range(body.shape[1]):
        crc = (crc >> 8) ^ _EDC[(crc ^ body[:, col]) & 0xff]
    sec[:, 2060:2064] = crc.astype('<u4').view(np.uint8).reshape(n, 4)
    sec[:, 2064:2236] = _ecc_block(sec[:, :2064], _P_IDX)
    sec[:, 2236:2340] = _ecc_block(sec[:, :2236], _Q_IDX)
    return sec[:, 4:].tobytes()


def _volume_name(first_sectors):
    raw = bytes(first_sectors[0x8028:0x8028 + 33])
    return raw.split(b'\0', 1)[0]


def _header_start(name):
    return (_TRACK_MARK + struct.pack('<HHB', 0x00AB, 0x0210, len(name)) + name
            + _block(31, _HEAD_NEXT))


def write_cdi(out, sectors, header_name='disc.cdi', progress=None):
    """Write an audio/data CDI to the binary file `out`.

    `sectors` yields bytes objects whose lengths are multiples of 2048; the
    concatenation is the ISO image. Returns the number of data blocks.
    """
    out.write(bytes(_AUDIO_LEAD + _AUDIO_TRACK))
    gap1 = bytes(_block(SECTOR, _GAP1))
    out.write(gap1 * _GAP_COUNT)
    out.write(bytes(_block(SECTOR, _GAP2)) * _GAP_COUNT)

    pending = bytearray()
    head = bytearray()
    blocks = 2
    for chunk in sectors:
        if len(head) < 0x8049:
            head += chunk[:0x8049 - len(head)]
        pending += chunk
        while len(pending) >= _BATCH * 2048:
            out.write(encode_mode2_form1(bytes(pending[:_BATCH * 2048])))
            del pending[:_BATCH * 2048]
            blocks += _BATCH
            if progress:
                progress(blocks - 2)
    if len(pending) % 2048:
        raise ValueError('ISO size is not a multiple of 2048 bytes')
    if pending:
        out.write(encode_mode2_form1(bytes(pending)))
        blocks += len(pending) // 2048
    while blocks < _MIN_DATA_BLOCKS:
        out.write(bytes(SECTOR))
        blocks += 1
    if progress:
        progress(blocks - 2)
    out.write(gap1 * 2)

    name = header_name.encode('utf-8')[:255]
    total = (301 + MSINFO_LBA + (blocks - 1)) - 150
    data_info = _block(195, _DATA_INFO)
    for offset, value in ((0x06, blocks), (0x24, blocks + 150), (0x41, blocks + 150)):
        data_info[offset:offset + 4] = struct.pack('<I', value)
    volume = _volume_name(head)
    header = bytearray(struct.pack('<HHI', 2, 1, 0))
    header += _header_start(name) + _block(195, _AUDIO_INFO)
    header += _header_start(name) + data_info
    header += _header_start(name) + struct.pack('<IB', total, len(volume)) + volume
    header += _block(42, _HEAD_END)
    header += struct.pack('<I', len(header) + 4)
    out.write(header)
    return blocks
