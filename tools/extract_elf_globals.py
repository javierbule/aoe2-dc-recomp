#!/usr/bin/env python3
"""Extract bounded raw-byte/BSS candidates from SLES-50282 AGE2.ELF.

This does not establish native types or relocate original pointers.
"""
import os
import re
import struct
import sys

ELF_PATH = 'build/disc/AGE2.ELF'
SYM_PATH = 'third_party/age-of-empires-2-decomp/config/SLES-50282/symbols.txt'
DECOMP_ROOT = 'third_party/age-of-empires-2-decomp'
OUT_C = 'build/generated/elf_globals.c'

# Native globals owned by port modules or visible_map.cpp.
SKIP_SYMS = {
    'D_004E32FC', 'D_0047BDE0', 'D_0038FA40', 'D_0038FAA0',
    'D_004E2824', 'D_004E3058', 'D_50A5A0', 'D_0050A5A0',
    'D_00391C30', 'D_004E89C4', 'D_004E89C8', 'D_004E8F20',
}


def is_printable_cstr(buf):
    for b in buf:
        if b == 0:
            continue
        if not (9 <= b <= 13 or 32 <= b <= 126):
            return False
    return any(32 <= b <= 126 for b in buf)


def has_ps2_pointer(buf):
    if is_printable_cstr(buf):
        return False
    n4 = len(buf) // 4
    for i in range(n4):
        w = struct.unpack_from('<I', buf, i * 4)[0]
        if 0x00100000 <= w < 0x02000000:
            return True
    return False


def main():
    if not os.path.isfile(ELF_PATH):
        sys.exit(f'missing {ELF_PATH}')
    elf = open(ELF_PATH, 'rb').read()
    e_phoff = struct.unpack_from('<I', elf, 28)[0]
    _, p_off, p_va, _, p_fsz, p_msz, _, _ = struct.unpack_from('<8I', elf, e_phoff)
    prog_end = p_va + p_fsz
    mem_end = p_va + p_msz

    # Parse symbols.txt for known addresses and sizes
    sym_sizes = {}
    all_va_sorted = set()
    if os.path.isfile(SYM_PATH):
        for line in open(SYM_PATH, 'r', encoding='latin-1'):
            m = re.match(r'^(\S+)\s*=\s*0x([0-9A-Fa-f]+);(.*)$', line)
            if not m:
                continue
            va = int(m.group(2), 16)
            all_va_sorted.add(va)
            sz_m = re.search(r'size:(0x[0-9A-Fa-f]+|\d+)', m.group(3))
            if sz_m:
                sym_sizes[va] = int(sz_m.group(1), 0)

    # Scan all referenced D_XXXXXX globals across decomp src/ and include/
    by_va = {}
    for sub in ('src', 'include'):
        base = os.path.join(DECOMP_ROOT, sub)
        for dp, _, fns in os.walk(base):
            if 'overlays' in dp:
                continue
            for fn in fns:
                if not fn.endswith(('.c', '.cpp', '.h')) or '_test' in fn:
                    continue
                txt = open(os.path.join(dp, fn), 'r', encoding='latin-1', errors='replace').read()
                for m in re.finditer(r'\b(D_[0-9A-Fa-f]{6,8})\b', txt):
                    nm = m.group(1)
                    if nm in SKIP_SYMS:
                        continue
                    va = int(nm.split('_')[1], 16)
                    if 0x00380000 <= va < mem_end:
                        by_va.setdefault(va, set()).add(nm)
                        all_va_sorted.add(va)

    sorted_vas = sorted(all_va_sorted)
    next_va = {}
    for i in range(len(sorted_vas) - 1):
        next_va[sorted_vas[i]] = sorted_vas[i + 1]

    # Only addresses, sizes and file offsets are emitted. The original bytes
    # are copied at run time from the user's own AGE2.ELF by elf_globals_load,
    # so neither the generated source nor the built binary contains them.
    lines = [
        '/* Auto-generated from SLES-50282 AGE2.ELF by tools/extract_elf_globals.py - DO NOT EDIT.\n'
        ' * Contains no original data: elf_globals_load() fills the storage from the user\'s AGE2.ELF. */\n',
        '#include <stdint.h>\n',
        '#include <stdio.h>\n',
        '#include <stdlib.h>\n',
        '#include "disc_read.h"\n',
        '#include "elf_globals.h"\n\n',
    ]
    slots = []

    emitted_vas = 0
    emitted_aliases = 0
    total_bytes = 0

    for va in sorted(by_va.keys()):
        names = sorted(by_va[va], key=lambda s: (-len(s), s))

        gap = next_va.get(va, va + 8) - va
        sz = sym_sizes.get(va, min(max(gap, 4), 64))
        if sz <= 0 or sz > 2048:
            continue
        if total_bytes + sz > 98304:
            continue

        storage = f'elf_g_{va:08X}'
        if va < prog_end:
            end_va = min(va + sz, prog_end)
            raw = elf[p_off + (va - p_va): p_off + (end_va - p_va)]
            if len(raw) < 4 or has_ps2_pointer(raw):
                continue
            actual_sz = len(raw)
            slots.append((storage, p_off + (va - p_va), actual_sz))
        else:
            actual_sz = sz
        # A strong definition elsewhere always wins and is never overwritten:
        # ELF uses weak aliases of static storage; Mach-O cannot weaken `.set`
        # aliases, so its weak primary lives in a section the loader checks.
        primary = names[0]
        lines.append(
            f'#ifdef __APPLE__\n'
            f'__attribute__((weak, aligned(8), section("__DATA,__aoe2_elfg"))) uint8_t {primary}[{actual_sz}];\n'
            f'#define {storage} {primary}\n'
            f'#else\n'
            f'static uint8_t {storage}[{actual_sz}] __attribute__((used, aligned(8)));\n'
            f'extern uint8_t {primary}[{actual_sz}] __attribute__((weak, alias("{storage}")));\n'
            f'#endif\n'
        )
        total_bytes += actual_sz

        for al in names[1:]:
            lines.append(
                f'#ifdef __APPLE__\n'
                f'__asm__(".globl _{al}\\n.weak_definition _{al}\\n.set _{al}, _{primary}");\n'
                f'#else\n'
                f'extern uint8_t {al}[{actual_sz}] __attribute__((weak, alias("{storage}")));\n'
                f'#endif\n'
            )
        emitted_aliases += len(names) - 1
        emitted_vas += 1

    first = min(o for _, o, _ in slots)
    last = max(o + n for _, o, n in slots)
    lines.append('\nstatic const struct { uint8_t *dst; uint32_t offset, size; } slots[] = {\n')
    for storage, off, n in slots:
        lines.append(f'    {{ {storage}, 0x{off:X}u, {n}u }},\n')
    lines.append('};\n\n')
    lines.append(
        '#ifdef __APPLE__\n'
        'extern uint8_t elfg_start[] __asm("section$start$__DATA$__aoe2_elfg");\n'
        'extern uint8_t elfg_end[] __asm("section$end$__DATA$__aoe2_elfg");\n'
        'static int slot_is_ours(const uint8_t *p) { return p >= elfg_start && p < elfg_end; }\n'
        '#else\n'
        'static int slot_is_ours(const uint8_t *p) { (void)p; return 1; }\n'
        '#endif\n\n'
        f'#define ELF_SPAN_FIRST 0x{first:X}u\n'
        f'#define ELF_SPAN_SIZE 0x{last - first:X}u\n\n'
        'int elf_globals_load(const char *elf_path) {\n'
        '    FILE *f = fopen(elf_path, "rb");\n'
        '    uint8_t *span;\n'
        '    size_t i;\n'
        '    int rc = -1;\n'
        '    if (f == NULL)\n'
        '        return -1;\n'
        '    setvbuf(f, NULL, _IONBF, 0);\n'
        '    span = malloc(ELF_SPAN_SIZE);\n'
        '    if (span != NULL && disc_read_exact(f, ELF_SPAN_FIRST, span, ELF_SPAN_SIZE) == 0) {\n'
        '        for (i = 0; i < sizeof slots / sizeof slots[0]; ++i)\n'
        '            if (slot_is_ours(slots[i].dst))\n'
        '                memcpy(slots[i].dst, span + (slots[i].offset - ELF_SPAN_FIRST), slots[i].size);\n'
        '        rc = 0;\n'
        '    }\n'
        '    free(span);\n'
        '    fclose(f);\n'
        '    return rc;\n'
        '}\n'
    )

    os.makedirs(os.path.dirname(OUT_C), exist_ok=True)
    with open(OUT_C, 'w', encoding='ascii') as fh:
        fh.writelines(lines)

    print(f'extract_elf_globals: emitted {emitted_vas} globals (+{emitted_aliases} aliases), total={total_bytes} bytes -> {OUT_C}')


if __name__ == '__main__':
    main()
