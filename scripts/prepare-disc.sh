#!/bin/sh
set -eu

if [ "$#" -ne 2 ]; then
    echo "Uso: $0 <ISO PAL SLES-50282> <directorio-de-datos>" >&2
    exit 2
fi

iso=$1
destination=$2
expected=f478e19f2059d52899b691483ef5c7522e30e17c
expected_archive=b52712eb1e04da7fac9310a3469ef673dc2f98c5
expected_audio=73c6b074afb3a32f7a36aefefe1fb958ba710d42

command -v 7z >/dev/null 2>&1 || {
    echo "Se necesita 7z para leer la ISO." >&2
    exit 1
}
command -v shasum >/dev/null 2>&1 || {
    echo "Se necesita shasum para verificar los recursos originales." >&2
    exit 1
}
[ -f "$iso" ] || {
    echo "No existe la ISO: $iso" >&2
    exit 1
}

mkdir -p "$destination"
temporary="$destination/AGE2.ELF.tmp"
archive_temporary="$destination/ALL_DATA.BIN.tmp"
audio_temporary="$destination/DATA.CAT.tmp"
trap 'rm -f "$temporary" "$archive_temporary" "$audio_temporary"' EXIT HUP INT TERM
7z x -so "$iso" EN/AGE2_PS2.ELF > "$temporary"
actual=$(shasum -a 1 "$temporary" | cut -d ' ' -f 1)
if [ "$actual" != "$expected" ]; then
    echo "ELF distinto de SLES-50282 PAL v2.00 (SHA-1: $actual)." >&2
    exit 1
fi
7z x -so "$iso" ALL_DATA.BIN > "$archive_temporary"
actual_archive=$(shasum -a 1 "$archive_temporary" | cut -d ' ' -f 1)
if [ "$actual_archive" != "$expected_archive" ]; then
    echo "ALL_DATA.BIN distinto de SLES-50282 PAL v2.00 (SHA-1: $actual_archive)." >&2
    exit 1
fi
mv "$temporary" "$destination/AGE2.ELF"
mv "$archive_temporary" "$destination/ALL_DATA.BIN"
7z x -so "$iso" DATA.CAT > "$audio_temporary"
actual_audio=$(shasum -a 1 "$audio_temporary" | cut -d ' ' -f 1)
if [ "$actual_audio" != "$expected_audio" ]; then
    echo "DATA.CAT distinto de SLES-50282 PAL v2.00 (SHA-1: $actual_audio)." >&2
    exit 1
fi
mv "$audio_temporary" "$destination/DATA.CAT"
echo "ELF, recursos y catalogo de audio verificados en $destination/"
