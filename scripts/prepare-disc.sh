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
mkdir -p "$destination/LANG"
for entry in \
    'SLES_502.82 BOOT 2f5139c1cb45c6b22b93e0c32bbea8e94a7b4a5f' \
    'FR/AGE2_PS2.ELF FR 0aaf8461cb8ec79cf3cb960e8fe17e297abc6528' \
    'GR/AGE2_PS2.ELF GR 139a21467fa0f2bdc245ef3c205670f1e774eb32' \
    'IT/AGE2_PS2.ELF IT 6cb85763b37a0f157fab2421c3a78419b1f3a910' \
    'SP/AGE2_PS2.ELF SP c4c83c05f3eb82e2ef7a4f3078a31484e60965a0'
do
    set -- $entry
    temporary="$destination/LANG/$2.ELF.tmp"
    7z x -so "$iso" "$1" > "$temporary"
    actual=$(shasum -a 1 "$temporary" | cut -d ' ' -f 1)
    if [ "$actual" != "$3" ]; then
        echo "Recurso de idioma distinto de SLES-50282: $1 (SHA-1: $actual)." >&2
        exit 1
    fi
    mv "$temporary" "$destination/LANG/$2.ELF"
done
cp "$destination/AGE2.ELF" "$destination/LANG/EN.ELF"
for entry in \
    'EN 9e50c22f488e3ebfd84d69d1a4f56c0b4694c6e2' \
    'FR 1a560010d5f0aa57a1380794acb7910a10b57980' \
    'GR f7c9c3cfb6178956101488e77ac90f23e6f5fc02' \
    'IT 7aae4ad44874c4ed0a7aea318fb34548dd7395db' \
    'SP 2ae3a3f4b084b18d5ad60d154f41e04f78fa24e3'
do
    set -- $entry
    temporary="$destination/LANG/$1-MULT.BIN.tmp"
    7z x -so "$iso" "$1/MULTIMCD.BIN" > "$temporary"
    actual=$(shasum -a 1 "$temporary" | cut -d ' ' -f 1)
    if [ "$actual" != "$2" ]; then
        echo "MULTIMCD distinto de SLES-50282: $1 (SHA-1: $actual)." >&2
        exit 1
    fi
    mv "$temporary" "$destination/LANG/$1-MULT.BIN"
done
for entry in \
    'EN bc53c25a9d240f15ed11d4f619b894b57f48de9f' \
    'FR 8611224e25dea67139ce0db14840613a3125a132' \
    'GR 86d040cf4f96a28cc66ee45e0c13799552aeea01' \
    'IT 284e38ddaa2d80c054156ee24695394fb2319b87' \
    'SP 561c9c7bb61dde48d5ad20e41a407b2ddf298ba9'
do
    set -- $entry
    temporary="$destination/LANG/$1-HIST.BIN.tmp"
    7z x -so "$iso" "$1/HIST_CD.BIN" > "$temporary"
    actual=$(shasum -a 1 "$temporary" | cut -d ' ' -f 1)
    if [ "$actual" != "$2" ]; then
        echo "HIST_CD distinto de SLES-50282: $1 (SHA-1: $actual)." >&2
        exit 1
    fi
    mv "$temporary" "$destination/LANG/$1-HIST.BIN"
done
echo "ELF, recursos y catalogo de audio verificados en $destination/"
