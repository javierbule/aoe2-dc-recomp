#!/bin/bash
set -e
cd "$(dirname "$0")"

DCTOOLS="${DCTOOLS:-$HOME/dctools}"
if [ -z "${KOS_BASE:-}" ]; then
    [ -f "$DCTOOLS/kos/environ.sh" ] || {
        echo "ERROR: falta $DCTOOLS/kos/environ.sh (toolchain de KallistiOS)." >&2
        exit 1
    }
    source "$DCTOOLS/kos/environ.sh"
fi

PYTHON="${PYTHON:-$PWD/builder/.venv/bin/python}"
[ -x "$PYTHON" ] || {
    echo "ERROR: crea el entorno de builder/README.md o define PYTHON con la ruta absoluta de su interprete." >&2
    exit 1
}
SOURCE="${1:-PS2/SLES_502.82.Age of Empires II.iso}"
SOURCE="$(cd "$(dirname "$SOURCE")" && pwd)/$(basename "$SOURCE")"
sh scripts/prepare-disc.sh "$SOURCE" build/disc
make all builder-payload PYTHON="$PYTHON"
OUTPUT="$PWD/build/disc.cdi"
cd builder
"$PYTHON" -m aoe2dc_builder --cli "$SOURCE" -o "$OUTPUT"
