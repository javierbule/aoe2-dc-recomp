#!/usr/bin/env python3
"""Audit third_party/age-of-empires-2-decomp sources for SH-4 C11 compilability."""
import os
import re
import subprocess
import sys

CORE_UNITS = [
    'src/engine/drs_parser.cpp',
    'src/engine/resfile_stream.cpp',
    'src/render/render_clip_math.cpp',
    'src/render/render_blit_converter.cpp',
    'src/render/hud_resource_bar.cpp',
    'src/render/hud_command_bar.cpp',
    'src/render/hud_panel_layout.cpp',
    'src/render/hud_panel_renderer.cpp',
    'src/render/matrix_mul_vec3.cpp',
    'src/render/render_font_context.cpp',
    'src/render/render_font_lookup.cpp',
    'src/app/screen_manager.cpp',
    'src/app/tribe_app.cpp',
    'src/kcet/game_window.c',
    'src/zone/visible_map.cpp',
    'src/zone/zone_calc_tile_slope.cpp',
    'src/zone/sight_table.cpp',
    'src/unit/unit_action_build_4c90.cpp',
    'src/unit/unit_action_build_5940.cpp',
    'src/ai/tactical_ai_action_waypoints.cpp',
    'src/trade/trade_action_market_ops.cpp',
]


def classify(text):
    if '#if defined(__mips__)' in text and '\n#else' not in text:
        return 'mips_asm'
    # Strip #ifdef __cplusplus blocks and comments roughly for C++ feature detection.
    if re.search(r'\b(class|namespace|template|typename|public:|private:|protected:|virtual\s)\b', text):
        return 'cpp_class'
    if re.search(r'[A-Za-z_][A-Za-z0-9_]*::[A-Za-z_~]', text):
        return 'cpp_class'
    if re.search(r'\bnew\s+[A-Za-z_]', text) or re.search(r'\bdelete\b', text):
        return 'cpp_class'
    return 'c_compat'


def main():
    root = sys.argv[1] if len(sys.argv) > 1 else 'third_party/age-of-empires-2-decomp'
    src_root = os.path.join(root, 'src')
    inc_dir = os.path.join(root, 'include')

    counts = {'c_compat': 0, 'cpp_class': 0, 'mips_asm': 0}
    by_sub = {}
    c_compat_kcet = []

    for dirpath, _, filenames in os.walk(src_root):
        sub = os.path.relpath(dirpath, src_root)
        for fn in sorted(filenames):
            if not (fn.endswith('.c') or fn.endswith('.cpp')):
                continue
            p = os.path.join(dirpath, fn)
            with open(p, 'r', encoding='latin-1', errors='replace') as f:
                txt = f.read()
            cls = classify(txt)
            counts[cls] += 1
            by_sub.setdefault(sub, {'c_compat': 0, 'cpp_class': 0, 'mips_asm': 0})
            by_sub[sub][cls] += 1
            if cls == 'c_compat' and sub == 'kcet':
                c_compat_kcet.append(os.path.relpath(p, root))

    total = sum(counts.values())
    print(f'Decomp audit ({root}): {total} total units -> '
          f"c_compat={counts['c_compat']}, cpp_class={counts['cpp_class']}, mips_asm={counts['mips_asm']}")
    for sub in sorted(by_sub):
        s = by_sub[sub]
        print(f"  src/{sub:10s}: c_compat={s['c_compat']:3d}  cpp_class={s['cpp_class']:3d}  mips_asm={s['mips_asm']:3d}")

    kos_environ = os.path.expanduser('~/dctools/kos/environ.sh')
    if not os.path.exists(kos_environ):
        print('KOS not found; skipping kos-cc compile probe')
        return

    core_ok = core_fail = 0
    for rel in CORE_UNITS:
        src = os.path.join(root, rel)
        obj = os.path.join('build', 'audit_obj', rel + '.o')
        cmd = (f'source "{kos_environ}" && python3 tools/decomp_cc.py '
               f'"{src}" "{obj}" -- kos-cc -std=gnu11 -O2 -I"{inc_dir}"')
        res = subprocess.run(['bash', '-c', cmd], capture_output=True, text=True)
        if res.returncode == 0:
            core_ok += 1
        else:
            core_fail += 1
            print(f'FAIL CORE {rel}: {res.stderr.strip()[:240]}')

    kcet_ok = kcet_fail = 0
    for rel in c_compat_kcet[:20]:
        src = os.path.join(root, rel)
        obj = os.path.join('build', 'audit_obj', rel + '.o')
        cmd = (f'source "{kos_environ}" && python3 tools/decomp_cc.py '
               f'"{src}" "{obj}" -- kos-cc -std=gnu11 -O2 -I"{inc_dir}"')
        res = subprocess.run(['bash', '-c', cmd], capture_output=True, text=True)
        if res.returncode == 0:
            kcet_ok += 1
        else:
            kcet_fail += 1
    print(f'SH-4 kos-cc probe: CORE {core_ok}/{core_ok + core_fail}, '
          f'KCET sample {kcet_ok}/{kcet_ok + kcet_fail}')
    if core_fail > 0:
        sys.exit(1)


if __name__ == '__main__':
    main()
