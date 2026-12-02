"""Command-line and GUI entry point: `python -m aoe2dc_builder [--cli ...]`."""
import argparse
import sys

from . import __version__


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
    parser.add_argument('--verify-only', action='store_true', help='only check the disc image')
    args = parser.parse_args(argv)

    if not args.cli:
        from .gui import run
        return run(args.source)
    if not args.source:
        parser.error('a PS2 disc image is required with --cli')

    from .pipeline import BuildError, build, verify
    from .ps2disc import DiscError
    try:
        if args.verify_only:
            print('OK: %s' % verify(args.source))
            return 0
        last = [-1]

        def progress(fraction):
            pct = int(fraction * 100)
            if pct != last[0] and pct % 5 == 0:
                last[0] = pct
                print('[%3d%%]' % pct, flush=True)

        build(args.source, args.output, args.payload, not args.no_intros, progress=progress)
        return 0
    except (BuildError, DiscError, OSError) as exc:
        print('ERROR: %s' % exc, file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
