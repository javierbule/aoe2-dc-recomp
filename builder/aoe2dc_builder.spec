# PyInstaller spec: `pyinstaller --noconfirm aoe2dc_builder.spec` (from builder/).
# Bundles the Dreamcast payload (builder/payload/). FFmpeg never goes inside: see ffmpeg.py.
import os
import runpy
import sys

version = runpy.run_path(os.path.join(SPECPATH, 'aoe2dc_builder', '__init__.py'))['__version__']
payload = os.path.join(SPECPATH, 'payload')
required = ('1ST_READ.BIN', 'IP.BIN', 'PLM-LICENSE.TXT', 'KOS-LICENSE.TXT', 'KOS-AUTHORS.TXT')
missing = [n for n in required if not os.path.isfile(os.path.join(payload, n))]
if missing:
    raise SystemExit('builder/payload is incomplete (%s); run `make builder-payload`.' % missing)

sys.path.insert(0, SPECPATH)
import collect_licences
licences = collect_licences.write(os.path.join(SPECPATH, 'build', collect_licences.NAME))

a = Analysis(
    ['launcher.py'],
    pathex=[SPECPATH, os.path.join(SPECPATH, '..', 'tools')],
    datas=[(os.path.join(payload, n), 'payload') for n in required] + [(licences, '.')],
    hiddenimports=['export_menu', 'drs_list', 'render_ui', 'aoe2dc_builder.gui'],
    excludes=['matplotlib', 'PIL', 'scipy', 'pandas', 'imageio_ffmpeg'],
)
carried = [name for name, *_ in a.binaries + a.datas if 'ffmpeg' in name.lower()]
if carried:
    raise SystemExit('FFmpeg must not go inside the Builder: %s' % carried)
pyz = PYZ(a.pure)
name = 'AoE2DC-Builder'

if sys.platform == 'darwin':
    exe = EXE(pyz, a.scripts, [], exclude_binaries=True, name=name, console=False)
    coll = COLLECT(exe, a.binaries, a.datas, name=name)
    app = BUNDLE(coll, name=name + '.app', bundle_identifier='io.github.javierbule.aoe2dc-builder',
                 info_plist={'CFBundleShortVersionString': version, 'CFBundleVersion': version,
                             'NSHighResolutionCapable': True})
else:
    exe = EXE(pyz, a.scripts, a.binaries, a.datas, [], name=name, console=False, upx=False)
