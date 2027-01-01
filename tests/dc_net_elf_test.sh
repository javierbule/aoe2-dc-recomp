#!/bin/sh
# The program that two consoles compare (hal_net_prints) must hold nothing that
# KOS writes: its stack and context of the interrupts are in .text, and what the
# linker takes first decides where. Needs the ELF of the Dreamcast.
elf=${1:-build/aoe2dc.elf}
nm=${KOS_CC_BASE:-$HOME/dctools/sh-elf}/bin/sh-elf-nm
[ -x "$nm" ] || nm=$(command -v sh-elf-nm)
if [ ! -f "$elf" ] || [ -z "$nm" ]; then
    echo "net elf: SKIPPED, no $elf or no sh-elf-nm"
    exit 0
fi
at() { echo $((0x$("$nm" "$elf" | awk -v n="$1" '$3 == n {print $1}'))); }
main=$(at _main) save=$(at _irq_save_regs) arch=$(at _arch_main) context=$(at _irq_srt_addr)
end=$((save - 4096))
if [ "$save" -lt "$main" ] || [ "$end" -gt "$arch" ]; then end=$arch; fi
[ "$end" -gt $((main + 1000000)) ] || { echo "net elf: too little is compared"; exit 1; }
[ "$context" -lt "$main" ] || [ "$context" -ge "$end" ] || { echo "net elf: the context of KOS is compared"; exit 1; }
[ "$save" -lt "$main" ] || [ $((save - 4096)) -ge "$end" ] || { echo "net elf: the stack of KOS is compared"; exit 1; }
[ $(($(at _dc_net_guard_table) % 4)) = 0 ] && [ "$(at _dc_net_guard_back)" -ge "$end" ] ||
    { echo "net elf: the guard is misplaced"; exit 1; }
echo "net elf: ok, $((end - main)) bytes compared"
python3 "$(dirname "$0")/dc_net_guard_test.py" "$elf" "$nm"
