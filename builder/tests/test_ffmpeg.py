"""The search for FFmpeg. No program is run but the FFmpeg already installed, if there is one."""
import contextlib
import io
import os
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from aoe2dc_builder import __main__ as cli, ffmpeg, pipeline  # noqa: E402

CODECS = """Codecs:
 D..... = Decoding supported
 -------
 DEA.L. adpcm_psx            ADPCM Playstation
 DEV.L. mpeg1video           MPEG-1 video
 DEV.L. mpeg2video           MPEG-2 video
 DEA.L. mp2                  MP2 (MPEG audio layer 2)
"""
FORMATS = """File formats:
 D. = Demuxing supported
 --
 D  ads             Sony PS2 ADS
  E mpeg            MPEG-1 Systems / MPEG program stream
"""


class FFmpegTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.ours = os.path.join(tmp.name, 'ffmpeg')
        with open(self.ours, 'wb'):
            pass
        self.codecs, self.formats, self.ran = CODECS, FORMATS, []
        self.which = None
        for change in (patch.object(ffmpeg, 'USUAL_PLACES', ()),
                       patch.object(ffmpeg.shutil, 'which', lambda _name: self.which),
                       patch.object(ffmpeg.subprocess, 'run', self.run_program)):
            change.start()
            self.addCleanup(change.stop)

    def run_program(self, command, **_options):
        self.ran.append(command[0])
        if self.codecs is None:
            raise OSError('not a program')
        text = self.codecs if command[-1] == '-codecs' else self.formats
        return subprocess.CompletedProcess(command, 0, text.encode())

    def test_finds_the_one_in_the_path(self):
        self.which = self.ours
        self.assertEqual(ffmpeg.find(), self.ours)

    @unittest.skipIf(sys.platform == 'win32', 'only the PATH is searched there')
    def test_finds_the_one_in_a_usual_folder(self):
        with patch.object(ffmpeg, 'USUAL_PLACES', (os.path.dirname(self.ours),)):
            self.assertEqual(ffmpeg.find(), self.ours)

    def test_none(self):
        self.assertIsNone(ffmpeg.find())
        self.which = self.ours + '-gone'
        self.assertIsNone(ffmpeg.find())
        self.assertEqual(self.ran, [])

    def test_says_what_is_missing(self):
        self.which, said = self.ours, []
        self.codecs = CODECS.replace('DEV.L. mpeg1video', 'D.V.L. mpeg1video')
        self.formats = FORMATS.replace(' ads ', ' xxx ')
        self.assertIsNone(ffmpeg.find(said.append))
        self.assertIn('it lacks mpeg1video, ads', said[0])
        with self.assertRaisesRegex(ffmpeg.FFmpegError, 'it lacks mpeg1video, ads'):
            ffmpeg.check(self.ours)

    def test_what_does_not_run(self):
        self.codecs = None
        with self.assertRaisesRegex(ffmpeg.FFmpegError, 'does not run'):
            ffmpeg.check(self.ours)

    def test_how_to_get_it_on_each_system(self):
        for system, text in (('win32', 'ffmpeg.exe'), ('darwin', 'brew'), ('linux', 'apt')):
            with patch.object(ffmpeg.sys, 'platform', system):
                self.assertIn(text, ffmpeg.how_to_get())
                self.assertIn('https://ffmpeg.org/download.html', ffmpeg.how_to_get())

    def command(self, *options):
        """What the command line gives to the build, or its error."""
        built, said = [], io.StringIO()
        with patch.object(pipeline, 'verify', lambda _: 'SLES_502.82'), \
                patch.object(pipeline, 'check_payload', lambda _: None), \
                patch.object(pipeline, 'build', lambda *a, **k: built.append((a[3], k['ffmpeg']))), \
                contextlib.redirect_stdout(said), contextlib.redirect_stderr(said):
            code = cli.main(['--cli', 'game.iso', *options])
        return code, built, said.getvalue()

    def test_command_line(self):
        code, built, said = self.command()
        self.assertEqual((code, built), (1, []))
        for text in ('https://ffmpeg.org/download.html', '--ffmpeg', '--no-intros'):
            self.assertIn(text, said)
        self.assertEqual(self.command('--no-intros')[:2], (0, [(False, None)]))
        self.assertEqual(self.command('--ffmpeg', self.ours)[:2], (0, [(True, self.ours)]))
        self.which = self.ours
        self.assertEqual(self.command()[:2], (0, [(True, self.ours)]))
        self.codecs = None
        code, built, said = self.command('--ffmpeg', self.ours)
        self.assertEqual((code, built), (1, []))
        self.assertIn('cannot be used', said)

    def test_a_build_without_it_stops_first(self):
        with patch.object(pipeline, 'check_payload', lambda _: None), \
                self.assertRaisesRegex(pipeline.BuildError, 'ffmpeg.org'):
            pipeline.build('game.iso', 'disc.cdi')


class InstalledProgramTest(unittest.TestCase):
    def test_the_installed_one_is_understood(self):
        path = ffmpeg.find()
        if not path:
            self.skipTest('no FFmpeg on this computer')
        self.assertEqual(ffmpeg.lacks(path), '')


if __name__ == '__main__':
    unittest.main()
