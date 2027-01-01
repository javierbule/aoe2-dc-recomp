# AoE2DC Builder development

For player instructions, see the [project README](../README.md).
The Builder is an independent Python/Tkinter application; it does not require
KallistiOS when run with an already-built local payload.

## Environment

Use Python 3.12 with Tk 8.6 or newer. The legacy Tk shipped with Apple's
system Python can produce a blank window, so do not use that Python for the
GUI. Keep the environment inside this directory; it is ignored by Git.

On macOS, from `builder/`:

```sh
python3.12 -m venv .venv
.venv/bin/python -m pip install -r requirements.txt
.venv/bin/python -m aoe2dc_builder
```

On Linux, install Tk first (for example `sudo apt install python3.12-venv
python3-tk` on Debian/Ubuntu), then use the macOS commands from `builder/`.

On Windows, from `builder/`:

```powershell
py -3.12 -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r requirements.txt
.\.venv\Scripts\python.exe -m aoe2dc_builder
```

The only runtime dependency is NumPy. Tk comes with the Python installation, not pip.

FFmpeg converts the intro movies and is never part of the Builder, nor downloaded by it.
[ffmpeg.py](aoe2dc_builder/ffmpeg.py) looks for one that has the codecs it needs in the `PATH`
and the usual folders. With none, the Builder says how to install it and lets the person choose
the program or go without the movies.

## CLI and tests

On macOS, from `builder/`:

```sh
.venv/bin/python -m aoe2dc_builder --cli "/path/to/your/PS2.iso" --verify-only
.venv/bin/python -m aoe2dc_builder --cli "/path/to/your/PS2.iso" -o "/path/to/disc.cdi"
.venv/bin/python -m unittest discover -s tests -v
```

On Linux use the same commands; on Windows, replace `.venv/bin/python` with
`.\.venv\Scripts\python.exe`.
Use `--no-intros` to omit the movies, `--ffmpeg PROGRAM` to choose the FFmpeg,
or `--payload /path/to/payload` to select a different local payload directory. The default output is `disc.cdi` in
the current directory.

The tests use synthetic files and do not require a game image, a payload, FFmpeg or the
Internet.
`--verify-only` needs the user's supported disc but not the Dreamcast payload.

Source builds extract and verify the PAL bootstrap and all five localized
executables in addition to the canonical engine/data/audio files. The disc
contains `LANG/{BOOT,EN,FR,GR,IT,SP}.ELF` for the original startup selector and
localized UI text. English remains the engine layout; no localized MIPS code
is executed. See [language selection](../docs/DEVELOPMENT.md#original-language-selection)
for behavior and current localization limits. These are included since 0.1.1.

## Payload

The default source-checkout payload is `builder/payload/`. Generate it at the
repository root after setting up the native build:

```sh
source ~/dctools/kos/environ.sh
make builder-payload
```

The payload is ignored by Git and contains `1ST_READ.BIN`, `IP.BIN` and the
dependency notices. The source checkout also supplies UI extraction helpers
from [tools/](../tools/); do not copy this directory elsewhere in isolation.

## Standalone application

On macOS, from `builder/`:

```sh
.venv/bin/python -m pip install -r requirements-build.txt
.venv/bin/python -m PyInstaller --noconfirm aoe2dc_builder.spec
```

On Linux, use the same commands; on Windows, use them with
`.\.venv\Scripts\python.exe`.
The spec requires the payload before freezing and bundles the UI helper
modules and the payload, and stops if an FFmpeg would go inside. Outputs stay local:

| Path | Contents |
| --- | --- |
| `build/` | PyInstaller working files |
| `dist/AoE2DC-Builder.app` | macOS application |
| `dist/AoE2DC-Builder.exe` | Windows application |
| `dist/AoE2DC-Builder` | Linux application (single executable) |

Build each application on its target platform; PyInstaller is not a
cross-compiler. A Linux build requires at least the glibc version of the
machine that built it. A macOS build targets the runner's architecture,
not automatically a universal Intel/Apple Silicon application.

The [release workflow](../.github/workflows/build-release.yml) tests and
freezes the app on Windows, macOS and Linux (Ubuntu 22.04, x86-64), then
packages the macOS app as a DMG and the Linux executable as a `.tar.gz`.
It requires a release with a manually supplied `aoe2dc-payload.zip` asset;
manual dispatch takes that release's tag. Do not publish a generated CDI or
extracted resources, and review runtime/dependency redistribution rights
before attaching compiled applications or payloads to a release.

## Release checklist

The version in [__init__.py](aoe2dc_builder/__init__.py) is the source of truth
for the CLI, GUI and macOS bundle. Update the development version in the
[project README](../README.md) together with it; do not invent a published
release or bump a version just to fill GitHub metadata.

1. Review runtime redistribution rights and dependency notices before any
   binary upload. Bring Your Own Game does not establish those rights.
2. Commit and review the exact source to release, with no game data or local
   outputs tracked. Build a fresh matching payload with KallistiOS.
3. Create a tag `v<version>` pointing to that commit, and a **draft** release.
   Attach `aoe2dc-payload.zip` before publishing. The workflow checks the tag
   against the Builder version and checks out that tag, including for manual
   retries. Never reuse an existing tag for different source or payload.
4. Verify the Windows, macOS and Linux jobs succeed. They run unit tests, freeze
   the app, test acceptance/rejection of synthetic disc headers with the frozen
   executable, and upload the app and its `.sha256` file. Synthetic tests do
   not prove that a full game image builds or boots.
5. Download the actual release packages on each target platform, verify their
   checksums, and generate `disc.cdi` from your own supported disc **using
   those packages**, including intros. Boot that output in Flycast and record
   the tested version/platform. Do not substitute `make disc` for this check.
6. Describe known limitations, supported disc, tested architectures, unsigned
   app warnings and hardware/emulator coverage in the release notes. Do not
   label an untested platform build as verified; mention real-hardware
   testing only for versions that were actually booted on a Dreamcast.

For local checks before a release exists, use the freshly packaged app.
On macOS its CLI executable is
`dist/AoE2DC-Builder.app/Contents/MacOS/AoE2DC-Builder` (from `builder/`).
Generated CDIs stay private and are never release attachments.
