import io
import hashlib
import os
import struct
import sys
import tempfile
import unittest
from unittest import mock
from unittest.mock import patch

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from aoe2dc_builder.cdi import SECTOR, write_cdi  # noqa: E402
from aoe2dc_builder.iso9660 import IsoImage  # noqa: E402
from aoe2dc_builder.ps2disc import DiscError, PS2Disc, REQUIRED  # noqa: E402
from aoe2dc_builder import pipeline  # noqa: E402
from aoe2dc_builder.pss import PssError, extract_audio  # noqa: E402


def make_ps2_iso(path, serial, raw=False):
    cnf = b'BOOT2 = cdrom0:\\%s;1\r\nVER = 1.00\r\n' % serial.encode()
    files = {'SYSTEM.CNF': cnf, 'EN/AGE2_PS2.ELF': b'\x7fELF' + bytes(5000)}
    image = b''.join(IsoImage(files, b'', base_lba=0, timestamp=0).chunks())
    if raw:
        sectors = [image[i:i + 2048] for i in range(0, len(image), 2048)]
        image = b''.join(bytes(24) + s + bytes(280) for s in sectors)
    with open(path, 'wb') as f:
        f.write(image)


class BuilderTest(unittest.TestCase):
    def test_licences_of_what_the_builder_carries(self):
        import collect_licences
        try:
            import PyInstaller  # noqa: F401
        except ImportError:
            self.skipTest('only where the Builder is packed')
        text = collect_licences.collect()
        for needed in ('GNU GENERAL PUBLIC LICENSE', 'numpy', 'Python',
                       'Tcl/Tk', 'pl_mpeg', 'newlib', 'pyinstaller'):
            self.assertIn(needed, text)
        self.assertNotIn('ffmpeg', text.lower())

    def test_licence_of_tcl_where_the_system_has_none(self):
        import collect_licences
        real, own = os.path.isfile, os.path.join(collect_licences.HERE, 'licences', 'TCL-TK.txt')
        with mock.patch('collect_licences.os.path.isfile', lambda p: p == own and real(p)):
            self.assertIn('Scriptics', collect_licences.tcl_licence())

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()

    def tearDown(self):
        self.tmp.cleanup()

    def path(self, name):
        return os.path.join(self.tmp.name, name)

    def test_cdi_cleanup_keeps_only_latest_project_build_output(self):
        project = self.path('project')
        build_dir = os.path.join(project, 'build')
        release_dir = os.path.join(build_dir, 'release-test', 'v0.1.1')
        os.makedirs(release_dir)
        output = os.path.join(build_dir, 'disc.cdi')
        old_outputs = (
            os.path.join(build_dir, 'aoe2dc.cdi'),
            os.path.join(release_dir, 'disc.cdi'),
        )
        for path in (output,) + old_outputs:
            with open(path, 'wb') as cdi:
                cdi.write(b'cdi')

        external = self.path('custom.cdi')
        with open(external, 'wb') as cdi:
            cdi.write(b'cdi')

        fake_pipeline = os.path.join(project, 'builder', 'aoe2dc_builder', 'pipeline.py')
        with patch.object(pipeline, '__file__', fake_pipeline):
            pipeline._cleanup_previous_cdis(output)

        self.assertTrue(os.path.isfile(output))
        for path in old_outputs:
            self.assertFalse(os.path.exists(path))
        self.assertTrue(os.path.isfile(external))

    def test_reads_iso_and_raw_bin(self):
        for raw in (False, True):
            make_ps2_iso(self.path('game'), 'SLES_502.82', raw)
            with PS2Disc(self.path('game')) as disc:
                self.assertEqual(disc.check_supported(), 'SLES_502.82')
                self.assertEqual(disc.read_file('en/age2_ps2.elf'), b'\x7fELF' + bytes(5000))

    def test_rejects_ntsc_release(self):
        make_ps2_iso(self.path('game.iso'), 'SLUS_200.90')
        with PS2Disc(self.path('game.iso')) as disc, self.assertRaisesRegex(DiscError, 'NTSC-U'):
            disc.check_supported()

    def test_extracts_and_packages_original_language_files(self):
        source = self.path('languages.iso')
        files = {name: name.encode() + bytes(32) for name in REQUIRED}
        files['SYSTEM.CNF'] = b'BOOT2 = cdrom0:\\SLES_502.82;1\r\n'
        required = {name: (target, hashlib.sha1(files[name]).hexdigest())
                    for name, (target, _) in REQUIRED.items()}
        with open(source, 'wb') as out:
            out.write(b''.join(IsoImage(files, b'', base_lba=0, timestamp=0).chunks()))
        with patch('aoe2dc_builder.ps2disc.REQUIRED', required):
            with PS2Disc(source) as disc:
                progress = []
                disc.extract_verified(self.path('extracted'), progress.append)
            self.assertEqual(progress, [target for target, _ in required.values()])
            for name, (target, _) in required.items():
                with open(self.path('extracted/' + target), 'rb') as extracted:
                    self.assertEqual(extracted.read(), files[name])
            payload = self.path('payload')
            os.makedirs(payload)
            for name in pipeline.PAYLOAD_FILES:
                with open(os.path.join(payload, name), 'wb') as out:
                    out.write(b'fixture')
            fractions = []
            packaged_overlays = {}
            project = self.path('build-project')
            output_dir = os.path.join(project, 'build')
            release_dir = os.path.join(output_dir, 'release-test', 'v0.1.1')
            os.makedirs(release_dir)
            output = os.path.join(output_dir, 'disc.cdi')
            old_outputs = (
                os.path.join(output_dir, 'aoe2dc.cdi'),
                os.path.join(release_dir, 'disc.cdi'),
            )
            for old_output in old_outputs:
                with open(old_output, 'wb') as cdi:
                    cdi.write(b'old')
            fake_pipeline = os.path.join(project, 'builder', 'aoe2dc_builder', 'pipeline.py')
            with patch.object(pipeline, 'export_cursors', return_value=(b'one', b'all')), \
                    patch.object(pipeline, 'IsoImage') as image, \
                    patch.object(pipeline, 'write_cdi'), \
                    patch.object(pipeline, '__file__', fake_pipeline):
                def capture_overlays(entries, *_args, **_kwargs):
                    for target, path in entries.items():
                        if target.endswith(('-MULT.BIN', '-HIST.BIN')):
                            with open(path, 'rb') as overlay:
                                packaged_overlays[target] = overlay.read()
                    return image.return_value
                image.side_effect = capture_overlays
                image.return_value.total_sectors = 1
                pipeline.build(source, output, payload,
                               intros=False, log=lambda _: None, progress=fractions.append)
            self.assertTrue(os.path.isfile(output))
            for old_output in old_outputs:
                self.assertFalse(os.path.exists(old_output))
            packaged = image.call_args.args[0]
            for language in ('BOOT', 'EN', 'FR', 'GR', 'IT', 'SP'):
                self.assertIn('LANG/%s.ELF' % language, packaged)
            self.assertEqual(packaged['LANG/EN.ELF'], packaged['AGE2.ELF'])
            for language in ('EN', 'FR', 'GR', 'IT', 'SP'):
                for overlay, name in (('MULTIMCD', 'MULT'), ('HIST_CD', 'HIST')):
                    target = 'LANG/%s-%s.BIN' % (language, name)
                    self.assertIn(target, packaged)
                    self.assertEqual(packaged_overlays[target],
                                     files['%s/%s.BIN' % (language, overlay)])
            self.assertEqual(fractions[len(required) - 1], 0.25)
            self.assertEqual(fractions, sorted(fractions))
            self.assertEqual(fractions[-1], 1.0)

    def test_session_offset_is_applied_to_every_lba(self):
        image = IsoImage({'1ST_READ.BIN': b'x' * 3000, 'UI/A.BIN': b'y'}, b'SEGA', base_lba=11702)
        data = b''.join(image.chunks())
        self.assertEqual(len(data), image.total_sectors * 2048)
        self.assertEqual(data[:4], b'SEGA')
        root_lba = struct.unpack_from('<I', data, 16 * 2048 + 156 + 2)[0]
        self.assertGreaterEqual(root_lba, 11702 + 18)
        record = data[(root_lba - 11702) * 2048:]
        at = record[0] + record[record[0]]
        extent, size = struct.unpack_from('<I4xI', record, at + 2)
        self.assertEqual(record[at + 33:at + 33 + record[at + 32]], b'1ST_READ.BIN;1')
        self.assertEqual(size, 3000)
        self.assertEqual(data[(extent - 11702) * 2048:][:3000], b'x' * 3000)

    def test_small_cdi_layout(self):
        iso = IsoImage({'A.BIN': b'a'}, b'SEGA SEGAKATANA', base_lba=11702).chunks()
        out = io.BytesIO()
        blocks = write_cdi(out, iso, 'disc.cdi')
        self.assertEqual(blocks, 302)
        data = out.getvalue()
        header = struct.unpack('<I', data[-4:])[0]
        self.assertEqual(len(data) - header, 1413504 + blocks * SECTOR)
        self.assertEqual(data[1413504 + 8:1413504 + 23], b'SEGA SEGAKATANA')

    def test_pss_audio_requires_ps2_adpcm_header(self):
        payload = b'SShd' + bytes(28) + b'SSbd' + bytes(8)
        pes = bytes([0x81, 0x80, 0]) + b'\xa0\0\0' + payload
        pss = b'\0\0\1\xbd' + struct.pack('>H', len(pes)) + pes + b'\0\0\1\xb9'
        self.assertEqual(extract_audio(pss), payload)
        with self.assertRaises(PssError):
            extract_audio(pss.replace(b'SShd', b'XXXX'))


if __name__ == '__main__':
    unittest.main()
