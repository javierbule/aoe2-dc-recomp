"""ISO9660 writer for a Dreamcast self-boot data session.

Produces the same logical layout as `mkisofs -C 0,<base_lba> -G IP.BIN -l`:
IP.BIN occupies the 16 system-area sectors and every recorded LBA is offset by
the start of the data session, so the image can be wrapped by cdi.write_cdi.
"""
import os
import struct
import time

SECTOR = 2048
_END_PADDING = 150


def _both16(v):
    return struct.pack('<H', v) + struct.pack('>H', v)


def _both32(v):
    return struct.pack('<I', v) + struct.pack('>I', v)


def _date7(t):
    return bytes([t.tm_year - 1900, t.tm_mon, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec, 0])


def _date17(t):
    return time.strftime('%Y%m%d%H%M%S00', t).encode('ascii') + b'\0'


def _sectors(size):
    return (size + SECTOR - 1) // SECTOR


class _Dir:
    def __init__(self, name, parent):
        self.name, self.parent = name, parent
        self.dirs, self.files = {}, {}
        self.lba = self.number = 0
        self.size = 0


def _record(name, lba, size, is_dir, date):
    length = 33 + len(name) + (1 - len(name) % 2)
    rec = struct.pack('<BB', length, 0) + _both32(lba) + _both32(size) + date
    rec += struct.pack('<BBB', 2 if is_dir else 0, 0, 0) + _both16(1)
    rec += struct.pack('<B', len(name)) + name
    return rec + bytes(length - len(rec))


def _check_name(name):
    if not name or len(name) > 31 or any(c not in 'ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-'
                                         for c in name):
        raise ValueError('Invalid ISO9660 name: %r' % name)
    return name


class IsoImage:
    """files maps 'DIR/NAME.EXT' to a filesystem path or a bytes object."""

    def __init__(self, files, ip_bin, volume='AOE2DC', base_lba=11702, timestamp=None):
        if len(ip_bin) > 16 * SECTOR:
            raise ValueError('IP.BIN is larger than 32 KiB')
        self.ip_bin, self.volume, self.base = ip_bin, volume.upper(), base_lba
        self.time = time.gmtime(timestamp if timestamp is not None else time.time())
        self.date = _date7(self.time)
        self.root = _Dir(b'\0', None)
        for iso_path, source in files.items():
            parts = [_check_name(p.upper()) for p in iso_path.split('/')]
            node = self.root
            for part in parts[:-1]:
                node = node.dirs.setdefault(part, _Dir(part.encode('ascii'), node))
            size = len(source) if isinstance(source, (bytes, bytearray)) else os.path.getsize(source)
            node.files[parts[-1]] = {'source': source, 'size': size, 'lba': 0}
        self._layout()

    def _ordered_dirs(self):
        order, level = [self.root], [self.root]
        while level:
            nxt = []
            for d in level:
                nxt.extend(d.dirs[k] for k in sorted(d.dirs))
            order.extend(nxt)
            level = nxt
        for i, d in enumerate(order, 1):
            d.number = i
        return order

    def _entries(self, d):
        items = [(n.encode('ascii'), sub, True) for n, sub in d.dirs.items()]
        items += [((n + ';1').encode('ascii'), f, False) for n, f in d.files.items()]
        return sorted(items, key=lambda x: x[0])

    def _dir_bytes(self, d):
        parent = d.parent or d
        records = [_record(b'\0', self.base + d.lba, d.size, True, self.date),
                   _record(b'\1', self.base + parent.lba, parent.size, True, self.date)]
        for name, item, is_dir in self._entries(d):
            if is_dir:
                records.append(_record(name, self.base + item.lba, item.size, True, self.date))
            else:
                records.append(_record(name, self.base + item['lba'], item['size'], False, self.date))
        out = bytearray()
        for rec in records:
            if len(out) % SECTOR + len(rec) > SECTOR:
                out += bytes(SECTOR - len(out) % SECTOR)
            out += rec
        return bytes(out) + bytes((-len(out)) % SECTOR)

    def _path_table(self, big_endian):
        fmt = '>' if big_endian else '<'
        out = bytearray()
        for d in self.dirs:
            name = d.name
            parent = d.parent.number if d.parent else 1
            out += struct.pack(fmt + 'BBIH', len(name), 0, self.base + d.lba, parent) + name
            if len(name) % 2:
                out += b'\0'
        return bytes(out)

    def _layout(self):
        self.dirs = self._ordered_dirs()
        for d in self.dirs:
            d.size = len(self._dir_bytes(d))
        self.path_table_size = len(self._path_table(False))
        pt_sectors = _sectors(self.path_table_size)
        lba = 18
        self.l_table, lba = lba, lba + pt_sectors
        self.m_table, lba = lba, lba + pt_sectors
        for d in self.dirs:
            d.lba = lba
            lba += d.size // SECTOR
        for d in self.dirs:
            for name in sorted(d.files):
                f = d.files[name]
                f['lba'] = lba
                lba += _sectors(f['size'])
        self.total_sectors = lba + _END_PADDING

    def _pvd(self):
        pad = lambda s, n: s.encode('ascii')[:n].ljust(n, b' ')  # noqa: E731
        unset = b'0' * 16 + b'\0'
        root = _record(b'\0', self.base + self.root.lba, self.root.size, True, self.date)
        pvd = bytearray(b'\x01CD001\x01\x00')
        pvd += pad('', 32) + pad(self.volume, 32) + bytes(8)
        pvd += _both32(self.total_sectors) + bytes(32)
        pvd += _both16(1) + _both16(1) + _both16(SECTOR) + _both32(self.path_table_size)
        pvd += struct.pack('<II', self.base + self.l_table, 0)
        pvd += struct.pack('>II', self.base + self.m_table, 0)
        pvd += root
        pvd += pad('', 128) + pad('', 128) + pad('AOE2DC BUILDER', 128) + pad('AOE2DC BUILDER', 128)
        pvd += pad('', 37) * 3
        pvd += _date17(self.time) * 2 + unset * 2 + b'\x01\x00'
        return bytes(pvd) + bytes(SECTOR - len(pvd))

    def chunks(self, chunk_size=1 << 20):
        """Yield the image as bytes chunks (each a multiple of 2048 bytes)."""
        yield self.ip_bin + bytes(16 * SECTOR - len(self.ip_bin))
        yield self._pvd()
        yield (b'\xff' + b'CD001\x01').ljust(SECTOR, b'\0')
        for big in (False, True):
            table = self._path_table(big)
            yield table + bytes(_sectors(len(table)) * SECTOR - len(table))
        for d in self.dirs:
            yield self._dir_bytes(d)
        for d in self.dirs:
            for name in sorted(d.files):
                f = d.files[name]
                if isinstance(f['source'], (bytes, bytearray)):
                    data = bytes(f['source'])
                    yield data + bytes((-len(data)) % SECTOR)
                    continue
                written = 0
                with open(f['source'], 'rb') as src:
                    while True:
                        data = src.read(chunk_size)
                        if not data:
                            break
                        written += len(data)
                        if len(data) % SECTOR:
                            data += bytes((-len(data)) % SECTOR)
                        yield data
                if written != f['size']:
                    raise IOError('%s changed while building the image' % f['source'])
        yield bytes(_END_PADDING * SECTOR)
