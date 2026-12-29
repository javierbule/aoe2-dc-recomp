"""Read files from a PS2 DVD/CD image (.iso with 2048-byte sectors or raw .bin)."""
import hashlib
import os
import re
import struct

SUPPORTED_SERIAL = 'SLES_502.82'
KNOWN_SERIALS = {
    'SLES_502.82': 'PAL (Europe) SLES-50282',
    'SLUS_200.90': 'NTSC-U (USA) SLUS-20090',
    'SLPM_650.25': 'NTSC-J (Japan) SLPM-65025',
}
REQUIRED = {
    'EN/AGE2_PS2.ELF': ('AGE2.ELF', 'f478e19f2059d52899b691483ef5c7522e30e17c'),
    'ALL_DATA.BIN': ('ALL_DATA.BIN', 'b52712eb1e04da7fac9310a3469ef673dc2f98c5'),
    'DATA.CAT': ('DATA.CAT', '73c6b074afb3a32f7a36aefefe1fb958ba710d42'),
    'SLES_502.82': ('LANG/BOOT.ELF', '2f5139c1cb45c6b22b93e0c32bbea8e94a7b4a5f'),
    'FR/AGE2_PS2.ELF': ('LANG/FR.ELF', '0aaf8461cb8ec79cf3cb960e8fe17e297abc6528'),
    'GR/AGE2_PS2.ELF': ('LANG/GR.ELF', '139a21467fa0f2bdc245ef3c205670f1e774eb32'),
    'IT/AGE2_PS2.ELF': ('LANG/IT.ELF', '6cb85763b37a0f157fab2421c3a78419b1f3a910'),
    'SP/AGE2_PS2.ELF': ('LANG/SP.ELF', 'c4c83c05f3eb82e2ef7a4f3078a31484e60965a0'),
    'EN/MULTIMCD.BIN': ('LANG/EN-MULT.BIN', '9e50c22f488e3ebfd84d69d1a4f56c0b4694c6e2'),
    'FR/MULTIMCD.BIN': ('LANG/FR-MULT.BIN', '1a560010d5f0aa57a1380794acb7910a10b57980'),
    'GR/MULTIMCD.BIN': ('LANG/GR-MULT.BIN', 'f7c9c3cfb6178956101488e77ac90f23e6f5fc02'),
    'IT/MULTIMCD.BIN': ('LANG/IT-MULT.BIN', '7aae4ad44874c4ed0a7aea318fb34548dd7395db'),
    'SP/MULTIMCD.BIN': ('LANG/SP-MULT.BIN', '2ae3a3f4b084b18d5ad60d154f41e04f78fa24e3'),
    'EN/HIST_CD.BIN': ('LANG/EN-HIST.BIN', 'bc53c25a9d240f15ed11d4f619b894b57f48de9f'),
    'FR/HIST_CD.BIN': ('LANG/FR-HIST.BIN', '8611224e25dea67139ce0db14840613a3125a132'),
    'GR/HIST_CD.BIN': ('LANG/GR-HIST.BIN', '86d040cf4f96a28cc66ee45e0c13799552aeea01'),
    'IT/HIST_CD.BIN': ('LANG/IT-HIST.BIN', '284e38ddaa2d80c054156ee24695394fb2319b87'),
    'SP/HIST_CD.BIN': ('LANG/SP-HIST.BIN', '561c9c7bb61dde48d5ad20e41a407b2ddf298ba9'),
}


class DiscError(Exception):
    pass


class PS2Disc:
    """Minimal ISO9660 reader; names are matched case-insensitively without ';1'."""

    def __init__(self, path):
        self.path = path
        self.file = open(path, 'rb')
        size = os.path.getsize(path)
        self.sector_size, self.data_offset = 2048, 0
        for sector_size, offset in ((2048, 0), (2352, 24), (2352, 16)):
            if size % sector_size and sector_size == 2352:
                continue
            if self._raw(16 * sector_size + offset, 6) == b'\x01CD001':
                self.sector_size, self.data_offset = sector_size, offset
                break
        else:
            raise DiscError('Not an ISO9660 image: no primary volume descriptor found.')
        pvd = self.read_sector(16)
        self.volume_id = pvd[40:72].decode('ascii', 'replace').strip()
        self.root = self._record(pvd, 156)

    def close(self):
        self.file.close()

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def _raw(self, offset, size):
        self.file.seek(offset)
        return self.file.read(size)

    def read_sector(self, lba):
        data = self._raw(lba * self.sector_size + self.data_offset, 2048)
        if len(data) != 2048:
            raise DiscError('Image is truncated at sector %d.' % lba)
        return data

    @staticmethod
    def _record(buf, at):
        length = buf[at]
        extent, size = struct.unpack_from('<I4xI', buf, at + 2)
        flags, name_len = buf[at + 25], buf[at + 32]
        name = buf[at + 33:at + 33 + name_len].decode('ascii', 'replace')
        return {'len': length, 'extent': extent, 'size': size, 'dir': bool(flags & 2),
                'name': name.split(';', 1)[0].rstrip('.').upper()}

    def _list(self, directory):
        entries = []
        for i in range((directory['size'] + 2047) // 2048):
            sector = self.read_sector(directory['extent'] + i)
            at = 0
            while at < 2048 and sector[at]:
                record = self._record(sector, at)
                if record['name'] not in ('\0', '\1', ''):
                    entries.append(record)
                at += record['len']
        return entries

    def find(self, path):
        node = self.root
        for part in path.upper().split('/'):
            matches = [e for e in self._list(node) if e['name'] == part]
            if not matches:
                return None
            node = matches[0]
        return node

    def read_chunks(self, entry, chunk_sectors=512):
        remaining, lba = entry['size'], entry['extent']
        while remaining > 0:
            count = min(chunk_sectors, (remaining + 2047) // 2048)
            if self.sector_size == 2048:
                data = self._raw(lba * 2048, count * 2048)
            else:
                data = b''.join(self.read_sector(lba + i) for i in range(count))
            if len(data) < min(remaining, count * 2048):
                raise DiscError('Image is truncated.')
            data = data[:remaining]
            yield data
            remaining -= len(data)
            lba += count

    def read_file(self, path):
        entry = self.find(path)
        if entry is None:
            raise DiscError('Missing file on disc: %s' % path)
        return b''.join(self.read_chunks(entry))

    def boot_serial(self):
        entry = self.find('SYSTEM.CNF')
        if entry is None:
            raise DiscError('SYSTEM.CNF not found: this is not a PlayStation 2 game disc.')
        text = b''.join(self.read_chunks(entry)).decode('ascii', 'replace')
        match = re.search(r'BOOT2\s*=\s*cdrom0:\\?([A-Za-z0-9_.]+)', text)
        if match is None:
            raise DiscError('SYSTEM.CNF has no BOOT2 entry: this is not a PS2 game disc.')
        return match.group(1).split(';', 1)[0].upper()

    def check_supported(self):
        serial = self.boot_serial()
        if serial != SUPPORTED_SERIAL:
            region = KNOWN_SERIALS.get(serial)
            if region:
                raise DiscError('Detected Age of Empires II %s. This build only supports the '
                                'PAL release SLES-50282 v2.00 (engine addresses are fixed).'
                                % region)
            raise DiscError('Unsupported PS2 disc (%s). Age of Empires II PAL SLES-50282 '
                            'is required.' % serial)
        return serial

    def extract_verified(self, destination, progress=None):
        """Copy the required game files to destination, verifying their SHA-1."""
        os.makedirs(destination, exist_ok=True)
        for source, (name, expected) in REQUIRED.items():
            entry = self.find(source)
            if entry is None:
                raise DiscError('Missing %s on the disc.' % source)
            digest = hashlib.sha1()
            target = os.path.join(destination, name)
            os.makedirs(os.path.dirname(target), exist_ok=True)
            with open(target + '.tmp', 'wb') as out:
                for chunk in self.read_chunks(entry):
                    digest.update(chunk)
                    out.write(chunk)
            if digest.hexdigest() != expected:
                os.remove(target + '.tmp')
                raise DiscError('%s does not match PAL SLES-50282 v2.00 (SHA-1 %s). '
                                'The disc image may be modified or a different revision.'
                                % (source, digest.hexdigest()))
            os.replace(target + '.tmp', target)
            if progress:
                progress(name)
