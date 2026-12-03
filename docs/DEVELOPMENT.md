# Development

All commands below start at the repository root unless stated otherwise.
The Dreamcast and C/C++ host workflow is a POSIX maintainer workflow, verified
on macOS. The [Builder guide](../builder/README.md) covers Windows as well.

## Directory policy

```text
Makefile             Dreamcast build and main command entry point
build.sh             Verify/extract a local ISO, compile, run the Python Builder
config/ip.txt        Dreamcast IP.BIN metadata
mk/
  decomp_units.mk    Generated, versioned external engine source selection
  tests.mk           C/C++ host test rules
src/                 Port sources and headers; no compiler products
tests/               Host regressions and manifest tool tests
tools/               Build-time converters and source/data inspection tools
scripts/             Local disc preparation and packaging entry points
builder/             Self-contained Python Builder and packaging spec
third_party/         Vendored dependencies and provenance records
docs/                Current guides
  history/           Historical research, not current build instructions
```

Local-only directories are intentionally separate:

| Path | Purpose |
| --- | --- |
| `PS2/` | Your original PS2 disc images; never tracked |
| `assets/` | Optional local boot credit image; never tracked |
| `build/disc/` | Verified/extracted game files and converted media |
| `build/obj/` | Dreamcast port object files and dependency files |
| `build/generated/` | Generated ELF global-storage C file and AICA firmware header |
| `build/decomp_obj/`, `build/decomp_inc/` | External engine objects and staged C headers |
| `build/host/`, `build/host_san/` | HAL host objects, normal and sanitized |
| `build/engine/`, `build/engine_san/` | Shared host simulation-test objects |
| `build/tests/`, `build/tools/` | Host test executables and the PSS audio extraction helper |
| `build/logs/` | Local build/test logs |
| `build/source-media/`, `build/cd_root/` | Movie conversion scratch files and Dreamcast disc staging |
| `builder/.venv/`, `builder/build/`, `builder/dist/`, `builder/payload/` | Builder environment, packaging outputs and local runtime payload |
| `.local/` | Local research, obsolete prototypes and reversible archives |

Do not move a Python virtual environment: its launchers can contain absolute
paths. Keep disc images, the external source checkout and the optional credit
image in the locations above so the existing default commands keep working.

## Prerequisites

- KallistiOS and its SH-4 toolchain, normally under `~/dctools`, with
  `kos-cc`, `kos-c++` and `sh-elf-ar` available after sourcing its environment.
- Python 3 for the standard-library build tools.
- A host C/C++ compiler and `xxd`.
- For `build.sh`: `7z`, `shasum` and the Builder environment below.
- Only for the legacy `make disc` path: `ffmpeg`, `ffprobe`,
  `mkisofs` (or `genisoimage`) and `cdi4dc`.
- For `make builder-payload`: the KOS `scramble` and `makeip` tools,
  `shasum` and `zip`.
- For the Python Builder: its own requirements and a Tk-enabled Python;
  see the [Builder guide](../builder/README.md).

The external engine checkout must be present at
`third_party/age-of-empires-2-decomp`, at revision
`505de76dfcb1f3a2eab081a4370d517cb16025ee`. Its source is recorded in
[the provenance file](../third_party/age-of-empires-2-decomp-SOURCE.txt).
That checkout is ignored, not vendored, and is not included in this project's
license grant. Do not copy its bundled executables or proprietary tools
into the tracked tree.

## First local disc build

Only the PAL SLES-50282 English executable/data set is currently supported.
Use your own original disc dump.
Set up `builder/.venv/` using the [Builder guide](../builder/README.md) first.
An alternative interpreter can be selected with an absolute `PYTHON` path.

```sh
source ~/dctools/kos/environ.sh
bash build.sh "/absolute/path/to/your/PS2.iso"
```

Without an argument, the script looks for
`PS2/SLES_502.82.Age of Empires II.iso`.

The script runs the following stages in order:

1. [prepare-disc.sh](../scripts/prepare-disc.sh) verifies the SHA-1 hashes and
   extracts `AGE2.ELF`, `ALL_DATA.BIN` and `DATA.CAT` into `build/disc/`.
2. `make all builder-payload` compiles the port and external engine source
   selection and prepares the scrambled executable, bootstrap and notices.
3. The Python Builder verifies the source again, extracts the data and UI,
   converts the intros and writes `build/disc.cdi`.

The shell workflow expects an ISO; the Python Builder also accepts the
supported raw BIN sector layout. These are different entry points.

## Normal iteration

Once `build/disc/` exists:

```sh
source ~/dctools/kos/environ.sh
make -j4
make builder-payload
cd builder
.venv/bin/python -m aoe2dc_builder --cli "/absolute/path/to/your/PS2.iso" -o ../build/disc.cdi
```

| Output | Meaning |
| --- | --- |
| `build/aoe2dc.elf` | Linked, unscrambled SH-4 executable |
| `builder/payload/1ST_READ.BIN` | Scrambled Dreamcast executable |
| `builder/payload/IP.BIN` | Bootstrap built from `config/ip.txt` |
| `build/disc.cdi` | Playable disc image written by the Builder |

Use the packaged Builder for release acceptance, not only the source CLI.
The legacy `make disc` target remains for diagnostics/comparison and writes
`build/aoe2dc.bin`, `build/IP.BIN`, `build/aoe2dc.iso` and `build/aoe2dc.cdi`;
it is not evidence that the standalone application works.

`make` requires the extracted data even for a code build: the global-storage
generator reads the local `AGE2.ELF` layout. It emits storage declarations and
runtime loading metadata; the data is filled from `/cd/AGE2.ELF` at runtime.

`make AUTOTEST=1`, `make LIVE_AUTOTEST=1` and `make AUDIO_TRACE=1` retain
their existing debugging roles. Run `make clean` before switching these
compiler flags: Make does not otherwise track command-line flag changes.
`make clean` removes Dreamcast compiler products and generated source files,
not the original images, extracted data, CDI/ISO outputs, Builder environment,
host-test products or `.local/` archive. It does not recursively delete
directories. Never substitute `git clean -fdx`: it would include your
ignored disc images and research.

## Tests

Host-only targets and `make help` do not require a KallistiOS environment.

Small checks without game data:

```sh
make test-event test-campaign-progress test-movie-clock test-tools
```

Builder checks, using its own interpreter:

```sh
make test-builder PYTHON="$PWD/builder/.venv/bin/python"
```

Integration checks using the local `build/disc/` data:

```sh
make -j4 test-runtime test-hal test-campaign test-live-world
make -j4 test-runtime-sanitize test-hal-sanitize \
    test-campaign-sanitize test-live-world-sanitize
```

The HAL link rule currently uses macOS's `-force_load` linker option.
Do not assume that particular target works unchanged on other host platforms.

Other existing targets are `test-tribe`, `test-tribe-registration`,
`test-group`, `test-spatial-delete`, `test-terrain`, `test-action`,
`test-technology`, `test-ai`, `test-rms` and `test-audio`. The first seven,
and `test-event`, also have `-sanitize` variants. See
[tests.mk](../mk/tests.mk) for exact arguments and prerequisites.
Some error messages are deliberate invalid-input cases; a passing run must
still end with a successful process exit. Do not suppress failures by piping
a build directly into `tail` without preserving its exit status.

`PYTHON` can select an existing interpreter for Make's Python commands.
Use a virtual environment for package installation; no global installation
is needed for the standard-library-only tools.

## Generated manifests and tools

| Tool | Role |
| --- | --- |
| [extract_elf_globals.py](../tools/extract_elf_globals.py) | Generates `build/generated/elf_globals.c` from the local executable layout; run automatically by Make |
| [decomp_cc.py](../tools/decomp_cc.py) | Header adaptation and compilation support used by the build and manifest tools |
| [decomp_manifest.py](../tools/decomp_manifest.py) | Expensive maintainer source-selection/link-closure investigation; writes `mk/decomp_units.mk`, `src/decomp_manifest_info.h` and local reports |
| [decomp_audit.py](../tools/decomp_audit.py) | Source compilation investigation; not part of an ordinary build |
| [export_menu.py](../tools/export_menu.py), [drs_list.py](../tools/drs_list.py), [render_ui.py](../tools/render_ui.py) | UI extraction helpers also imported by the Builder; retain their module names and paths |
| [alldata_catalog.py](../tools/alldata_catalog.py), [slp42k.py](../tools/slp42k.py) | Original resource catalog and sprite-format inspection |
| [pss-audio.c](../tools/pss-audio.c) | PSS audio demuxer compiled by the shell movie preparation step |
| [make_boot_logo.swift](../tools/make_boot_logo.swift) | Optional macOS-only boot credit image generator |

Do not regenerate the engine source manifest as part of routine cleanup.
It changes the selected/link-closed source subset and needs a separate review.
The count header in `src/` is deliberately versioned with the source manifest;
it is not a disposable compiler output.

## Builder payload and application packaging

```sh
source ~/dctools/kos/environ.sh
make builder-payload
```

This writes `builder/payload/` and `build/aoe2dc-payload.zip`. The payload
contains the compiled Dreamcast runtime and its accompanying dependency
notices; it does not contain the extracted game resources. It still includes
recompiled engine code and must not be treated as exempt from licensing review.
See the [Builder guide](../builder/README.md) for PyInstaller commands and the
[release workflow](../.github/workflows/build-release.yml) for automation.
No release or upload happens during a local `make` invocation.

## Local archives and Git hygiene

During the local reorganization, the previous `build/` workspace and the
root-level ELF/source-directory objects were moved into
`.local/archive/2026-12-02-restructure/`, without deleting them. Verified game
inputs remain at `build/disc/`. The archive contains `moves.tsv` with the exact
old/new paths and `baseline-sha256.txt` with checksums recorded before moving.
Its presence is specific to the maintainer's working copy, not a fresh clone.

Local Ghidra scripts and their investigation notes are under
`.local/research/`, unused menu prototypes under `.local/legacy/`, and optional
debug utilities under `.local/tools/`. Existing editor settings and virtual
environments stay where they were. `.local/` is ignored in its entirety.

Before any later commit:

```sh
git status --short
git diff --check
git diff --stat
git diff --cached --name-status
```

Review the staged paths explicitly. Do not force-add game data, archives,
virtual environments, payload binaries or generated disc images.
