# PyInstaller spec: `pyinstaller --noconfirm aoe2dc_builder.spec` (from builder/).
# Bundles the Dreamcast payload (builder/payload/) and ffmpeg from imageio-ffmpeg.
import os
import runpy
import sys

version = runpy.run_path(os.path.join(SPECPATH, 'aoe2dc_builder', '__init__.py'))['__version__']
payload = os.path.join(SPECPATH, 'payload')
required = ('1ST_READ.BIN', 'IP.BIN', 'PLM-LICENSE.TXT', 'KOS-LICENSE.TXT', 'KOS-AUTHORS.TXT')
missing = [n for n in required if not os.path.isfile(os.path.join(payload, n))]
if missing:
    raise SystemExit('builder/payload is incomplete (%s); run `make builder-payload`.' % missing)

a = Analysis(
    ['launcher.py'],
    pathex=[SPECPATH, os.path.join(SPECPATH, '..', 'tools')],
    datas=[(os.path.join(payload, n), 'payload') for n in required],
    hiddenimports=['export_menu', 'drs_list', 'render_ui', 'aoe2dc_builder.gui'],
    excludes=['matplotlib', 'PIL', 'scipy', 'pandas'],
)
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
