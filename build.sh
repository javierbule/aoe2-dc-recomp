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

sh scripts/prepare-disc.sh "${1:-PS2/SLES_502.82.Age of Empires II.iso}" build/disc
mkdir -p build/disc/UI
python3 tools/export_menu.py build/disc/ALL_DATA.BIN build/disc/UI/MAIN.BIN build/disc/UI/CURSOR.BIN build/disc/UI/CURSORS.BIN
bash scripts/prepare-media.sh "${1:-PS2/SLES_502.82.Age of Empires II.iso}"
make all
make disc
