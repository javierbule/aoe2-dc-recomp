#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."

DCTOOLS="${DCTOOLS:-$HOME/dctools}"
KOS_BASE="${KOS_BASE:-$DCTOOLS/kos}"
OBJCOPY="${KOS_CC_BASE:-$DCTOOLS/sh-elf}/bin/sh-elf-objcopy"
SCRAMBLE="$KOS_BASE/utils/scramble/scramble"
MAKEIP="$KOS_BASE/utils/makeip/makeip"
CDI4DC="$(command -v cdi4dc || printf '%s' "$DCTOOLS/bin/cdi4dc")"
ISO="$(command -v mkisofs || command -v genisoimage || true)"

for tool in "$OBJCOPY" "$SCRAMBLE" "$MAKEIP" "$CDI4DC" "$ISO"; do
    [ -x "$tool" ] || {
        echo "ERROR: falta una herramienta de disco: ${tool:-mkisofs/genisoimage}" >&2
        exit 1
    }
done
for input in build/aoe2dc.elf build/disc/AGE2.ELF build/disc/ALL_DATA.BIN build/disc/DATA.CAT \
    build/disc/MEDIA/MSLOGO.MPG build/disc/MEDIA/ESLOGO.MPG build/disc/MEDIA/AGE2.MPG \
    build/disc/UI/CURSOR.BIN build/disc/UI/CURSORS.BIN \
    "$KOS_BASE/doc/license/LICENSE.KOS" "$KOS_BASE/AUTHORS"; do
    [ -f "$input" ] || {
        echo "ERROR: falta $input. Ejecuta bash build.sh primero." >&2
        exit 1
    }
done

for language in BOOT EN FR GR IT SP; do
    [ -f "build/disc/LANG/$language.ELF" ] || {
        echo "ERROR: falta LANG/$language.ELF. Ejecuta scripts/prepare-disc.sh primero." >&2
        exit 1
    }
done
for language in EN FR GR IT SP; do
    [ -f "build/disc/LANG/$language-MULT.BIN" ] || {
        echo "ERROR: falta LANG/$language-MULT.BIN. Ejecuta scripts/prepare-disc.sh primero." >&2
        exit 1
    }
    [ -f "build/disc/LANG/$language-HIST.BIN" ] || {
        echo "ERROR: falta LANG/$language-HIST.BIN. Ejecuta scripts/prepare-disc.sh primero." >&2
        exit 1
    }
done

mkdir -p build/cd_root
"$OBJCOPY" -R .stack -O binary build/aoe2dc.elf build/aoe2dc.bin
"$SCRAMBLE" build/aoe2dc.bin build/cd_root/1ST_READ.BIN
# makeip rejects existing output; generate at a new temporary path on each build.
temporary="$(mktemp -d build/ip.XXXXXX)"
trap 'rm -f "$temporary/IP.BIN" "$temporary/credit.mr" "$temporary/aoe2dc.cdi"; rmdir "$temporary"' EXIT
# assets/ is not versioned; without the credit image the bootstrap has no logo.
if [ -f assets/boot-credit.png ]; then
    "$MAKEIP" -l assets/boot-credit.png -s "$temporary/credit.mr"
    if [ "$(wc -c < "$temporary/credit.mr")" -gt 8192 ]; then
        echo "ERROR: la imagen de credito excede los 8192 bytes del bootstrap." >&2
        exit 1
    fi
    "$MAKEIP" -l "$temporary/credit.mr" config/ip.txt "$temporary/IP.BIN"
else
    "$MAKEIP" config/ip.txt "$temporary/IP.BIN"
fi
mv "$temporary/IP.BIN" build/IP.BIN
cp build/disc/AGE2.ELF build/cd_root/AGE2.ELF
cp build/disc/ALL_DATA.BIN build/cd_root/ALL_DATA.BIN
cp build/disc/DATA.CAT build/cd_root/DATA.CAT
mkdir -p build/cd_root/LANG
for language in BOOT EN FR GR IT SP; do
    cp "build/disc/LANG/$language.ELF" "build/cd_root/LANG/$language.ELF"
done
for language in EN FR GR IT SP; do
    cp "build/disc/LANG/$language-MULT.BIN" "build/cd_root/LANG/$language-MULT.BIN"
    cp "build/disc/LANG/$language-HIST.BIN" "build/cd_root/LANG/$language-HIST.BIN"
done
mkdir -p build/cd_root/MEDIA
cp build/disc/MEDIA/MSLOGO.MPG build/disc/MEDIA/ESLOGO.MPG build/disc/MEDIA/AGE2.MPG build/cd_root/MEDIA/
mkdir -p build/cd_root/UI
rm -f build/cd_root/UI/MAIN.BIN
cp build/disc/UI/CURSOR.BIN build/disc/UI/CURSORS.BIN build/cd_root/UI/
cp third_party/pl_mpeg/LICENSE.txt build/cd_root/PLM-LICENSE.TXT
cp "$KOS_BASE/doc/license/LICENSE.KOS" build/cd_root/KOS-LICENSE.TXT
cp "$KOS_BASE/AUTHORS" build/cd_root/KOS-AUTHORS.TXT

# Same Audio/Data selfboot layout used by DCLLM.
"$ISO" -C 0,11702 -V AOE2DC -G build/IP.BIN -r -J -l \
    -o build/aoe2dc.iso build/cd_root/
"$CDI4DC" build/aoe2dc.iso "$temporary/aoe2dc.cdi"
mv "$temporary/aoe2dc.cdi" build/disc.cdi
rm -f build/aoe2dc.cdi build/release-test/v0.1.1/disc.cdi
echo "CDI generado: build/disc.cdi (recursos PS2 originales; campana interactiva experimental)."
