"""End-to-end build: PS2 disc image -> Dreamcast self-boot disc.cdi."""
import os
import shutil
import sys
import tempfile

from . import ffmpeg as ffmpeg_tool, media
from .assets import export_cursors
from .cdi import MSINFO_LBA, write_cdi
from .iso9660 import IsoImage
from .ps2disc import PS2Disc, REQUIRED

PAYLOAD_FILES = ('1ST_READ.BIN', 'IP.BIN', 'PLM-LICENSE.TXT', 'KOS-LICENSE.TXT', 'KOS-AUTHORS.TXT')


class BuildError(Exception):
    pass


def _cleanup_previous_cdis(output):
    build_dir = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..', 'build'))
    output_path = os.path.abspath(output)
    try:
        if os.path.commonpath((build_dir, output_path)) != build_dir:
            return
    except ValueError:
        return

    previous_cdis = (
        os.path.join(build_dir, 'disc.cdi'),
        os.path.join(build_dir, 'aoe2dc.cdi'),
        os.path.join(build_dir, 'release-test', 'v0.1.1', 'disc.cdi'),
    )
    for path in previous_cdis:
        if os.path.abspath(path) == output_path:
            continue
        try:
            os.remove(path)
        except FileNotFoundError:
            pass


def default_payload_dir():
    base = getattr(sys, '_MEIPASS', None)
    if base:
        return os.path.join(base, 'payload')
    return os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'payload')


def check_payload(payload_dir):
    missing = [n for n in PAYLOAD_FILES if not os.path.isfile(os.path.join(payload_dir, n))]
    if missing:
        raise BuildError('The Dreamcast payload is missing (%s) in %s. Use an official builder '
                         'release or run `make builder-payload`.' % (', '.join(missing), payload_dir))


def verify(source):
    """Return the boot serial of a supported disc or raise an error."""
    with PS2Disc(source) as disc:
        return disc.check_supported()


def build(source, output, payload_dir=None, intros=True, log=print, progress=None, ffmpeg=None):
    """`ffmpeg` is the program for the intros; without it, the one of the computer."""
    payload_dir = payload_dir or default_payload_dir()
    check_payload(payload_dir)
    if intros and not ffmpeg:
        ffmpeg = ffmpeg_tool.find(log)
        if not ffmpeg:
            raise BuildError(ffmpeg_tool.how_to_get())
    progress = progress or (lambda fraction: None)
    out_dir = os.path.dirname(os.path.abspath(output))
    os.makedirs(out_dir, exist_ok=True)
    work = tempfile.mkdtemp(prefix='aoe2dc-', dir=out_dir)
    try:
        with PS2Disc(source) as disc:
            log('Disc: %s' % disc.check_supported())
            log('Extracting and verifying game data...')
            steps = iter(0.25 * (i + 1) / len(REQUIRED) for i in range(len(REQUIRED)))
            disc.extract_verified(work, lambda name: (log('  %s OK' % name),
                                                      progress(next(steps))))
            files = {name: os.path.join(work, name) for name, _ in REQUIRED.values()}
            files['LANG/EN.ELF'] = files['AGE2.ELF']

            log('Exporting cursors...')
            pointer, cursors = export_cursors(files['ALL_DATA.BIN'])
            files['UI/CURSOR.BIN'], files['UI/CURSORS.BIN'] = pointer, cursors
            progress(0.28)

            for i, name in enumerate(media.INTROS if intros else ()):
                log('Converting intro %s...' % name)
                entry = disc.find('PPS_PAL/%s_2.PSS' % name)
                if entry is None:
                    log('  WARNING: PPS_PAL/%s_2.PSS not found; skipped.' % name)
                    continue
                pss_path = os.path.join(work, name + '.PSS')
                with open(pss_path, 'wb') as f:
                    for chunk in disc.read_chunks(entry):
                        f.write(chunk)
                mpg = os.path.join(work, name + '.MPG')
                try:
                    media.convert_intro(ffmpeg, name, pss_path, work, mpg)
                    files['MEDIA/%s.MPG' % name] = mpg
                except Exception as exc:  # noqa: BLE001 - intros are optional
                    log('  WARNING: %s skipped (%s)' % (name, str(exc).strip()[:300]))
                os.remove(pss_path)
                progress(0.28 + 0.22 * (i + 1) / len(media.INTROS))

        for name in PAYLOAD_FILES:
            if name != 'IP.BIN':
                files[name] = os.path.join(payload_dir, name)
        with open(os.path.join(payload_dir, 'IP.BIN'), 'rb') as f:
            ip_bin = f.read()
        image = IsoImage(files, ip_bin, volume='AOE2DC', base_lba=MSINFO_LBA)
        log('Writing %s (%d MB)...' % (os.path.basename(output),
                                       (image.total_sectors * 2336 + 1413504) >> 20))
        partial = output + '.part'
        total = image.total_sectors
        with open(partial, 'wb') as out:
            write_cdi(out, image.chunks(), os.path.basename(output),
                      lambda done: progress(0.5 + 0.5 * min(done, total) / total))
        os.replace(partial, output)
        _cleanup_previous_cdis(output)
        progress(1.0)
        log('Done: %s' % output)
        return output
    finally:
        shutil.rmtree(work, ignore_errors=True)
        if os.path.exists(output + '.part'):
            os.remove(output + '.part')
