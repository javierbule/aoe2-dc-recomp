"""Gathers in one file the licences of all that the packed Builder carries.

The spec calls it, so that the file goes inside the application; the release adds it
beside the downloads too. Run:  python builder/collect_licences.py OUTPUT"""
import glob
import importlib.metadata
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
NAME = 'THIRD-PARTY-LICENCES.txt'
PACKAGES = ('numpy', 'pyinstaller')


def read(path):
    with open(path, encoding='utf-8', errors='replace') as f:
        return f.read().strip()


def package_licences(name):
    dist = importlib.metadata.distribution(name)
    files = [f for f in dist.files or ()
             if re.search(r'(licen[cs]e|copying)[^/\\]*$', str(f), re.I) and '.dist-info' in str(f)]
    if not files:
        raise SystemExit('no licence found for ' + name)
    return [('%s %s: %s' % (name, dist.version, os.path.basename(str(f))),
             read(str(dist.locate_file(f)))) for f in sorted(files, key=str)]


def first(what, paths):
    for path in paths:
        if os.path.isfile(path):
            return read(path)
    raise SystemExit('no licence found for ' + what)


def python_licence():
    library = os.path.dirname(os.__file__)
    return first('Python', [os.path.join(d, n) for d in (library, sys.base_prefix)
                            for n in ('LICENSE.txt', 'LICENSE')])


def tcl_licence():
    import tkinter
    library = str(tkinter.Tcl().eval('info library'))
    up = [library, os.path.dirname(library), os.path.dirname(os.path.dirname(library))]
    return first('Tcl/Tk', [os.path.join(d, 'license.terms') for d in up]
                 + glob.glob('/usr/share/doc/tcl8.6*/copyright')
                 + glob.glob('/usr/share/doc/libtcl8.6*/copyright')
                 # the Python of Windows and macOS carries Tcl/Tk without its licence
                 + [os.path.join(HERE, 'licences', 'TCL-TK.txt')])


def collect():
    parts = [('AoE2DC and the Builder: GNU General Public License v3',
              'Source: https://github.com/javierbule/aoe2-dc-recomp\n\n'
              + read(os.path.join(HERE, '..', 'LICENSE')))]
    for name in PACKAGES:
        parts += package_licences(name)
    parts += [('Python', python_licence()), ('Tcl/Tk', tcl_licence()),
              ('pl_mpeg, in the Dreamcast program',
               read(os.path.join(HERE, '..', 'third_party', 'pl_mpeg', 'LICENSE.txt'))),
              ('newlib, in the Dreamcast program', read(os.path.join(HERE, 'licences', 'NEWLIB.txt')))]
    for name in ('KOS-LICENSE.TXT', 'KOS-AUTHORS.TXT'):
        path = os.path.join(HERE, 'payload', name)
        if os.path.isfile(path):
            parts.append(('KallistiOS, in the Dreamcast program: ' + name, read(path)))
    return '\n\n'.join('=' * 78 + '\n' + title + '\n' + '=' * 78 + '\n\n' + text
                       for title, text in parts) + '\n'


def write(path):
    text = collect()
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with open(path, 'w', encoding='utf-8') as f:
        f.write(text)
    return path


if __name__ == '__main__':
    print(write(sys.argv[1]))
