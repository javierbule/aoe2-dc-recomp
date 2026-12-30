# aoe2-dc-recomp

<img width="1200" height="896" alt="image" src="https://github.com/user-attachments/assets/898e5e1a-c061-4104-ad69-facdc7588bd7" />

**Age of Empires II: The Age of Kings for the Sega Dreamcast**, built from the
original PlayStation 2 engine.

`aoe2-dc-recomp` is a static recompilation of the original PS2 game engine:
the MIPS R5900 code, recovered through a public decompilation, is rebuilt as
native Hitachi SH-4 code and runs on the Dreamcast through a compatibility
layer for KallistiOS. That layer
replaces the PS2 hardware services with Dreamcast equivalents:

| PS2 subsystem                  | Dreamcast replacement                       |
| ------------------------------ | ------------------------------------------- |
| Emotion Engine (MIPS R5900)    | SH-4 code generated from the decompilation  |
| GS / GIF rendering             | PowerVR2 (CLX2) through KOS `pvr`           |
| SPU2 / IOP sound               | AICA streaming through KOS `snd_stream`     |
| PSS (MPEG-2) intro movies      | MPEG-1 playback with `pl_mpeg`              |
| Memory card, pad, CD/DVD files | VMU, Maple controller, ISO9660 `/cd`        |

Status: **[Beta 0.1.3](https://github.com/javierbule/aoe2-dc-recomp/releases/tag/v0.1.3)
(experimental pre-release)**. Packaged Builders are available for Windows, macOS
and Linux (x86-64). See the [changelog](CHANGELOG.md) for what changed.
The game boots and plays on **real Dreamcast hardware** and in Flycast:
menus, the 31 campaign missions and Random Map / Regicide / Death Match games
against up to three AI players. Games can be saved on a VMU.
As in the PS2 original, skirmishes allow 2–4 players in total: open
**Settings** in the game lobby and change **Other Players** (1–3).
The changes made since 0.1.1 have been tested on a Mac and in Flycast, not yet
on a console. Bugs and missing features remain, among them network play; see
the [changelog](CHANGELOG.md) for the known gaps and
the [documentation index](docs/README.md) for the current developer guide and
the historical investigation notes (Spanish).

Since 0.1.1 the disc also includes the original five-language startup selector
and localized UI text; see [language support and limits](docs/DEVELOPMENT.md#original-language-selection).

## Historical context

A Dreamcast version of Age of Empires II was planned around 2000, with Konami
as publisher, but it never shipped. This project aims to fill that gap with
the game as it was released on PS2 (2001), running natively on Dreamcast
hardware.

## Legal disclaimer (Bring Your Own Game)

> [!IMPORTANT]
> This repository **does not contain or distribute any copyrighted file** from
> Microsoft, Ensemble Studios, Konami or any other rights holder: no disc
> images, executables, graphics, sounds, movies or game data.
>
> To play, you need **your own original copy** of *Age of Empires II: The Age
> of Kings* for PlayStation 2. The Builder reads that copy **on your own
> computer** and generates a Dreamcast disc image for personal use. Do not share
> the generated `disc.cdi`: it contains the game's copyrighted data.
>
> Age of Empires is a trademark of Microsoft Corporation. This is an
> unofficial fan project, with no affiliation with or endorsement by Microsoft,
> Ensemble Studios, Konami or Sega. Use it at your own risk.

## Supported disc

All Builder apps (Windows, macOS and Linux) need the same disc:

| Field | Required value |
|-------|----------------|
| Game | *Age of Empires II: The Age of Kings* for PlayStation 2 |
| Release | **PAL (Europe), serial SLES-50282** |
| Version (`SYSTEM.CNF`) | `VER = 2.00`, `VMODE = PAL` |
| Image format | `.iso` (2048-byte sectors) or raw `.bin` (2352-byte Mode 2 sectors) |

The Builder checks the SHA-1 of every file it needs (the five localized
executables, `ALL_DATA.BIN`, `DATA.CAT` and the language files), so any clean
dump of that release works. Other versions, such as NTSC-U SLUS-20090 or
NTSC-J SLPM-65025, or modified images are refused with a clear message.
For reference, the 2048-byte `.iso` dump used for development is
551,100,416 bytes, SHA-1 `77a9cec2083a7c3d82518b3ae47371b55ec2e7ce`.

## Using the Builder

Download the Builder for your system
from the [Releases](https://github.com/javierbule/aoe2-dc-recomp/releases) page.
For local setup and packaging, see the [Builder guide](builder/README.md).

Discs generated with the published 0.1.1 Builder have been booted and played
on a real Dreamcast console.

### Windows

1. Download `AoE2DC-Builder-Windows.exe` and run it. The app is not signed, so
   SmartScreen may warn you: choose **More info → Run anyway**.
2. Click **Browse…** and select your PS2 `.iso` or `.bin`. The disc is checked
   automatically.
3. Choose where to save the image (the default name is `disc.cdi`).
4. Click **Build disc.cdi** and wait one or two minutes.

### macOS

1. Download `AoE2DC-Builder-macOS.dmg`, open it and drag **AoE2DC-Builder** to
   *Applications*.
2. The app is not notarised. On the first launch, right-click it and choose
   **Open**; on recent macOS versions, go to **System Settings → Privacy &
   Security → Open Anyway**.
3. Follow steps 2–4 of the Windows instructions.

### Linux

1. Download `AoE2DC-Builder-Linux-x86_64.tar.gz` and extract it:
   `tar -xzf AoE2DC-Builder-Linux-x86_64.tar.gz`.
2. Run `./AoE2DC-Builder` from a desktop session (or use
   `./AoE2DC-Builder --cli /path/to/your/PS2.iso -o disc.cdi` without a GUI).
   The build targets x86-64 with glibc 2.35 or newer (Ubuntu 22.04 or later).
3. Follow steps 2–4 of the Windows instructions.

### Container (Docker/Podman, command line)

The Linux Builder is also published as a container image in the repository's
[Packages](https://github.com/javierbule/aoe2-dc-recomp/pkgs/container/aoe2dc-builder).
It contains only the Builder, no game data. Run it from the folder that holds
your PS2 image:

```sh
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD:/work" ghcr.io/javierbule/aoe2dc-builder:0.1.3 \
  "SLES_502.82.iso" -o disc.cdi
```

### What the Builder does

Everything happens locally; nothing is downloaded or uploaded.

1. Reads the ISO9660 file system of your PS2 image and verifies the game files.
2. Extracts the game data (`AGE2.ELF`, `ALL_DATA.BIN`, `DATA.CAT`), builds the
   menu cursors and converts the three PSS intro movies to MPEG-1 with ffmpeg
   (included in the app). Untick *Include intro movies* to skip them.
3. Adds the Dreamcast port: the scrambled `1ST_READ.BIN` and the `IP.BIN`
   bootstrap.
4. Writes a bootable, self-booting `.cdi` image (audio + data session, the
   same layout as `cdi4dc`).

### Playing

- **GDEMU / MODE / USB-GDROM:** copy `disc.cdi` into a numbered folder on the
  SD card (for example `02/disc.cdi`).
- **CD-R:** burn the `.cdi` with a tool that supports DiscJuggler images
  (ImgBurn on Windows, or DiscJuggler).
- **Emulators:** open the `.cdi` in Flycast.

### Command-line mode

The Builder also runs without a GUI, which is useful from source:

```sh
cd builder
python3 -m venv .venv && .venv/bin/pip install -r requirements.txt
.venv/bin/python -m aoe2dc_builder --cli "/path/to/AoE2.iso" -o disc.cdi
.venv/bin/python -m aoe2dc_builder --cli "/path/to/AoE2.iso" --verify-only
```

Without `--cli`, the same command opens the GUI (Python with Tk 8.6 or later).

## Building from source (developers)

The [development guide](docs/DEVELOPMENT.md) describes the prerequisites,
source layout, test targets and generated files. The usual first build is:

```sh
# Public decompilation the engine is recompiled from (not vendored)
git clone https://github.com/samuelcaldas/age-of-empires-2-decomp \
    third_party/age-of-empires-2-decomp
# The published 0.1.3 executable also has three small local changes to it;
# see docs/DEVELOPMENT.md.
git -C third_party/age-of-empires-2-decomp checkout 505de76dfcb1f3a2eab081a4370d517cb16025ee

source ~/dctools/kos/environ.sh
# Set up builder/.venv first, as described in builder/README.md.
bash build.sh "/absolute/path/to/your/PS2.iso"
```

This verifies and prepares your own disc data, compiles
`build/aoe2dc.elf`, prepares the payload and uses the Python Builder to write
`build/disc.cdi`. Later builds can use `make` and `make builder-payload`,
then the Builder. For release acceptance, use the packaged application rather
than the legacy `make disc` path. Run `make help`
to list the main commands; host-only test targets do not need a KallistiOS
environment.

### Releases

The Dreamcast payload needs KallistiOS, so the maintainer builds it locally:

1. `make builder-payload`.
2. Follow the [release checklist](builder/README.md#release-checklist), including
   the runtime redistribution review. The tag must match the Builder version
   (`v0.1.3` for version `0.1.3`).
3. Create a draft GitHub release and attach `build/aoe2dc-payload.zip`
   before publishing the release.
4. The [build-release](.github/workflows/build-release.yml) workflow verifies
   the payload checksums, runs the tests and attaches
   `AoE2DC-Builder-Windows.exe`, `AoE2DC-Builder-macOS.dmg` and
   `AoE2DC-Builder-Linux-x86_64.tar.gz`, built with
   PyInstaller, plus SHA-256 checksum files. It builds the tagged source and
   smoke-tests each frozen application with synthetic disc headers.

**Antivirus reports for v0.1.1:** Some scanners flag the Windows and Linux
Builder downloads. We have not established whether these detections are false
positives; do not disable your antivirus or add an exclusion to run them.
Download only from the [official release](https://github.com/javierbule/aoe2-dc-recomp/releases/tag/v0.1.1)
and compare the downloaded file's SHA-256 against its adjacent `.sha256` file.
On Linux, run `sha256sum -c AoE2DC-Builder-Linux-x86_64.tar.gz.sha256`
in the download directory; on Windows, use
`Get-FileHash .\AoE2DC-Builder-Windows.exe -Algorithm SHA256` and compare
the result with `AoE2DC-Builder-Windows.exe.sha256`. Matching hashes establish
that you downloaded the published file, **not** that it is safe.

## Repository layout

| Path         | Contents                                                       |
| ------------ | -------------------------------------------------------------- |
| `src/`       | Dreamcast HAL, ported engine code and runtime bridges          |
| `tests/`     | Host-side tests                                                |
| `tools/`     | Data extraction and analysis tools                             |
| `scripts/`   | Disc and payload build scripts                                 |
| `builder/`   | Cross-platform Builder app (Python + Tkinter)                  |
| `config/`    | Dreamcast bootstrap configuration                              |
| `mk/`        | Host test rules and the generated engine source manifest        |
| `docs/`      | Current guides and a separate historical archive                |
| `third_party/` | `pl_mpeg`, AICA driver and decompilation source reference    |

`PS2/`, `assets/`, `build/`, `.local/` and the Builder's environment and
outputs are local-only and ignored by Git. Compiler outputs are never written
into `src/`. See the [directory policy](docs/DEVELOPMENT.md#directory-policy).

## Credits

- **Author:** Javier Bule ([@javierbule](https://github.com/javierbule)).
- age-of-empires-2-decomp:
  the public decompilation of the PS2 engine.
- KallistiOS and its contributors.
- pl_mpeg by Dominic Szablewski (MIT).
- The CDI writer in the Builder is a Python port of `cdi4dc` from
  img4dc by SiZiOUS (GPLv3).
- FFmpeg, bundled in the Builder through
  imageio-ffmpeg for the intro
  movie conversion.

## License

The source code in this repository is released under the
[GNU GPL v3](LICENSE). Third-party components keep their own licences. Game
assets are **not** covered by this license and are not included.
