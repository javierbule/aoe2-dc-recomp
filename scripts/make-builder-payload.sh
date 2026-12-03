#!/bin/bash
# Build the Dreamcast payload bundled by the builder app (no game data):
# 1ST_READ.BIN (scrambled port), IP.BIN (bootstrap) and third-party licences.
set -euo pipefail
cd "$(dirname "$0")/.."

DCTOOLS="${DCTOOLS:-$HOME/dctools}"
KOS_BASE="${KOS_BASE:-$DCTOOLS/kos}"
OBJCOPY="${KOS_CC_BASE:-$DCTOOLS/sh-elf}/bin/sh-elf-objcopy"
SCRAMBLE="$KOS_BASE/utils/scramble/scramble"
MAKEIP="$KOS_BASE/utils/makeip/makeip"
OUT=builder/payload

for tool in "$OBJCOPY" "$SCRAMBLE" "$MAKEIP"; do
    [ -x "$tool" ] || { echo "ERROR: missing $tool" >&2; exit 1; }
done
[ -f build/aoe2dc.elf ] || { echo "ERROR: build/aoe2dc.elf not found; run make first." >&2; exit 1; }

mkdir -p "$OUT"
temporary="$(mktemp -d build/payload.XXXXXX)"
trap 'rm -rf "$temporary"' EXIT
"$OBJCOPY" -R .stack -O binary build/aoe2dc.elf "$temporary/aoe2dc.bin"
"$SCRAMBLE" "$temporary/aoe2dc.bin" "$OUT/1ST_READ.BIN"
if [ -f assets/boot-credit.png ]; then
    "$MAKEIP" -l assets/boot-credit.png -s "$temporary/credit.mr"
    "$MAKEIP" -l "$temporary/credit.mr" config/ip.txt "$temporary/IP.BIN"
else
    "$MAKEIP" config/ip.txt "$temporary/IP.BIN"
fi
mv "$temporary/IP.BIN" "$OUT/IP.BIN"
cp third_party/pl_mpeg/LICENSE.txt "$OUT/PLM-LICENSE.TXT"
cp "$KOS_BASE/doc/license/LICENSE.KOS" "$OUT/KOS-LICENSE.TXT"
cp "$KOS_BASE/AUTHORS" "$OUT/KOS-AUTHORS.TXT"
(cd "$OUT" && shasum -a 256 1ST_READ.BIN IP.BIN *.TXT > SHA256SUMS)
# Release asset consumed by .github/workflows/build-release.yml.
rm -f build/aoe2dc-payload.zip
(cd "$OUT" && zip -q -X ../../build/aoe2dc-payload.zip 1ST_READ.BIN IP.BIN *.TXT SHA256SUMS)
echo "Payload ready in $OUT/ (release asset: build/aoe2dc-payload.zip)"
