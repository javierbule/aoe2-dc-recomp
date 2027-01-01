#!/bin/bash
# net_disc.sh OUT [-DNET_TEST_LAN or -DNET_TEST_MODEM='"12"' ...]: the disc of tests/dc_net_link_test.c in
# OUT/t.cdi. A test of the transports, apart from the game.
set -e
O=$1; shift
. ~/dctools/kos/environ.sh
mkdir -p "$O/cd"
S="src/dc_net_cable.c src/ps2_net_wire.c src/ps2_net_bytes.c"
case "$*" in *NET_TEST_LAN*) S="$S src/dc_net_lan.c src/ps2_net_lan.c";; esac
case "$*" in *NET_TEST_MODEM*) S="$S src/dc_net_modem.c src/ps2_net_modem.c";; esac
kos-cc -Isrc -O2 -Werror -ffp-contract=off "$@" tests/dc_net_link_test.c $S -o "$O/t.elf"
sh-elf-size "$O/t.elf"
sh-elf-objcopy -R .stack -O binary "$O/t.elf" "$O/t.bin"
"$KOS_BASE/utils/scramble/scramble" "$O/t.bin" "$O/cd/1ST_READ.BIN"
mkisofs -quiet -C 0,11702 -V NETTEST -G builder/payload/IP.BIN -r -J -l -o "$O/t.iso" "$O/cd/" 2>/dev/null
~/dctools/bin/cdi4dc "$O/t.iso" "$O/t.cdi" >/dev/null
rm "$O/t.iso"
