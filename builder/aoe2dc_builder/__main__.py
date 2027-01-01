"""Command-line and GUI entry point: `python -m aoe2dc_builder [--cli ...]`."""
import argparse
import os
import shutil
import sys

from . import __version__


def choose_ffmpeg(args):
    """The program for the intro movies, or None to go without them."""
    from . import ffmpeg
    if args.no_intros:
        return None
    if args.ffmpeg:
        return ffmpeg.check(args.ffmpeg)
    found = ffmpeg.find(print)
    if not found:
        raise ffmpeg.FFmpegError(
            ffmpeg.how_to_get() + '\n\nThen run the Builder again. --ffmpeg PROGRAM uses the one '
            'you say, and --no-intros builds the disc without the intro movies.')
    return found


def main(argv=None):
    parser = argparse.ArgumentParser(prog='aoe2dc-builder',
                                     description='Build a Dreamcast disc.cdi from your own '
                                                 'Age of Empires II PS2 disc image (PAL SLES-50282).')
    parser.add_argument('--version', action='version', version=__version__)
    parser.add_argument('--cli', action='store_true', help='run without the graphical interface')
    parser.add_argument('source', nargs='?', help='PS2 disc image (.iso or raw .bin)')
    parser.add_argument('-o', '--output', default='disc.cdi', help='output CDI (default: disc.cdi)')
    parser.add_argument('--payload', help='directory with 1ST_READ.BIN, IP.BIN and licences')
    parser.add_argument('--no-intros', action='store_true', help='skip the intro movies')
    parser.add_argument('--ffmpeg', metavar='PROGRAM', help='the FFmpeg to convert the intro movies')
    parser.add_argument('--verify-only', action='store_true', help='only check the disc image')
    parser.add_argument('--licences', metavar='FILE',
                        help='write to FILE the licences of what the packed Builder carries')
    args = parser.parse_args(argv)

    if args.licences:
        if not hasattr(sys, '_MEIPASS'):
            parser.error('from the source, run collect_licences.py')
        shutil.copyfile(os.path.join(sys._MEIPASS, 'THIRD-PARTY-LICENCES.txt'), args.licences)
        return 0

    if not args.cli:
        from .gui import run
        return run(args.source)
    if not args.source:
        parser.error('a PS2 disc image is required with --cli')

    from .ffmpeg import FFmpegError
    from .pipeline import BuildError, build, check_payload, default_payload_dir, verify
    from .ps2disc import DiscError
    try:
        if args.verify_only:
            print('OK: %s' % verify(args.source))
            return 0
        verify(args.source)
        check_payload(args.payload or default_payload_dir())
        ffmpeg = choose_ffmpeg(args)
        last = [-1]

        def progress(fraction):
            pct = int(fraction * 100)
            if pct != last[0] and pct % 5 == 0:
                last[0] = pct
                print('[%3d%%]' % pct, flush=True)

        build(args.source, args.output, args.payload, ffmpeg is not None, progress=progress,
              ffmpeg=ffmpeg)
        return 0
    except (BuildError, DiscError, FFmpegError, OSError) as exc:
        print('ERROR: %s' % exc, file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
