"""Finds the FFmpeg that converts the intro movies.

The Builder carries no FFmpeg and downloads none: it uses the one installed on the computer,
or the one the person chooses, and otherwise says how to get it."""
import os
import shutil
import subprocess
import sys

# An application opened from the Finder does not see these in its PATH.
USUAL_PLACES = ('/opt/homebrew/bin', '/usr/local/bin', '/opt/local/bin', '/usr/bin')
PAGE = 'https://ffmpeg.org/download.html'


class FFmpegError(Exception):
    pass


def run_options():
    """For subprocess: no console window, and the libraries of the system, not the
    packed Builder's, for a program that is not its own."""
    options = {'stdin': subprocess.DEVNULL}
    if sys.platform == 'win32':
        options['creationflags'] = 0x08000000  # CREATE_NO_WINDOW
    elif getattr(sys, 'frozen', False):
        env = dict(os.environ)
        for name in ('LD_LIBRARY_PATH', 'DYLD_LIBRARY_PATH'):
            before = env.pop(name + '_ORIG', None)
            env.pop(name, None)
            if before:
                env[name] = before
        options['env'] = env
    return options


def _listed(path, what):
    shown = subprocess.run([path, '-hide_banner', what], stdout=subprocess.PIPE,
                           stderr=subprocess.DEVNULL, timeout=60, check=True, **run_options())
    rows = {}
    for line in shown.stdout.decode('utf-8', 'replace').splitlines():
        parts = line[1:].split(None, 1)
        flags = line[1:4]
        if len(parts) > 1:
            for name in line[7 if what == '-codecs' else 4:].split()[:1]:
                for each in name.split(','):
                    rows[each] = rows.get(each, '') + flags
    return rows


def lacks(path):
    """What this FFmpeg cannot do of what the movies need; '' if it will do."""
    try:
        codecs, formats = _listed(path, '-codecs'), _listed(path, '-formats')
    except (OSError, subprocess.SubprocessError) as exc:
        return 'it does not run (%s)' % exc
    missing = [name for name, flag in (('mpeg2video', 'D'), ('adpcm_psx', 'D'), ('mpeg1video', 'E'),
                                       ('mp2', 'E')) if flag not in codecs.get(name, '')]
    missing += [name for name, flag in (('ads', 'D'), ('mpeg', 'E'))
                if flag not in formats.get(name, '')]
    return 'it lacks ' + ', '.join(missing) if missing else ''


def find(log=lambda text: None):
    """The FFmpeg of this computer, or None."""
    paths = [shutil.which('ffmpeg')]
    if sys.platform != 'win32':
        paths += [os.path.join(place, 'ffmpeg') for place in USUAL_PLACES]
    for path in dict.fromkeys(p for p in paths if p and os.path.isfile(p)):
        why = lacks(path)
        if not why:
            return path
        log('FFmpeg in %s cannot be used: %s.' % (path, why))
    return None


def check(path):
    """The program the person chose, or FFmpegError if it will not do."""
    why = lacks(path)
    if why:
        raise FFmpegError('%s cannot be used: %s.' % (path, why))
    return path


def how_to_get():
    """What to tell a person whose computer has none."""
    if sys.platform == 'win32':
        how = ('That page links to FFmpeg programs for Windows. Extract the one you download and '
               'choose its ffmpeg.exe, or add its folder to the PATH.')
    elif sys.platform == 'darwin':
        how = 'That page links to FFmpeg programs for macOS. With Homebrew: brew install ffmpeg'
    else:
        how = ('Your distribution most likely has it. On Debian and Ubuntu: '
               'sudo apt install ffmpeg')
    return ('The intro movies need FFmpeg, a separate free program, and this computer has none '
            'that can be used. The Builder does not include or download it.\n\n'
            'Install it from its official page:\n%s\n%s' % (PAGE, how))
