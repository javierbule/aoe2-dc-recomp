#!/usr/bin/env python3
"""Select and verify a SH-4 + host link-closed subset of the decompilation."""
import concurrent.futures
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(__file__))
import decomp_cc

ROOT = 'third_party/age-of-empires-2-decomp'
SRC_ROOT = os.path.join(ROOT, 'src')
INC_DIR = os.path.join(ROOT, 'include')
SUBDIRS = ['engine', 'app', 'render', 'core', 'zone', 'unit', 'ai', 'trade', 'ui', 'network', 'kcet']

PRIORITY_UNITS = {
    'engine/drs_parser.cpp',
    'engine/resfile_stream.cpp',
    'render/render_clip_math.cpp',
    'render/render_blit_converter.cpp',
    'render/hud_resource_bar.cpp',
    'render/hud_command_bar.cpp',
    'render/hud_panel_layout.cpp',
    'render/hud_panel_renderer.cpp',
    'render/matrix_mul_vec3.cpp',
    'render/render_font_context.cpp',
    'render/render_font_lookup.cpp',
    'render/slp_decoder.cpp',
    'render/slp_rasterizer.cpp',
    'app/screen_manager.cpp',
    'app/tribe_app.cpp',
    'kcet/game_window.c',
    'kcet/ps2_mouse.c',
    'kcet/ps2_keyboard.c',
    'core/base_list.cpp',
    'core/base_list_ops.cpp',
    'core/base_list_node_mgr.cpp',
    'core/base_list_update.cpp',
    'zone/visible_map.cpp',
    'zone/zone_calc_tile_slope.cpp',
    'zone/sight_table.cpp',
    'unit/unit_action_build_4c90.cpp',
    'unit/unit_action_build_5940.cpp',
    'ai/tactical_ai_action_waypoints.cpp',
    'trade/trade_action_market_ops.cpp',
}

LIB_PREFIXES = ('___', '__', '_impure_ptr')
LIB_SYMS = {
    '_main', '_abort', '_exit', '_malloc', '_calloc', '_realloc', '_free',
    '_memcpy', '_memmove', '_memset', '_memcmp', '_memchr', '_bzero',
    '_strlen', '_strcpy', '_strncpy', '_strcmp', '_strncmp', '_strcat', '_strncat', '_strchr', '_strrchr', '_strstr',
    '_sprintf', '_snprintf', '_vsprintf', '_vsnprintf', '_sscanf', '_printf', '_fprintf', '_puts', '_fputs',
    '_fopen', '_fclose', '_fread', '_fwrite', '_fseek', '_ftell', '_fflush', '_rewind',
    '_qsort', '_bsearch', '_abs', '_labs', '_atoi', '_atol', '_atof', '_strtol', '_strtoul', '_strtod',
    '_rand', '_srand', '_sinf', '_cosf', '_tanf', '_sqrtf', '_fabsf', '_floorf', '_ceilf',
    '_atan2f', '_powf', '_fmodf', '_acosf', '_asinf', '_atanf', '_expf', '_logf', '_log10f',
    '_sin', '_cos', '_tan', '_sqrt', '_fabs', '_floor', '_ceil', '_atan2', '_pow',
    '_fmod', '_acos', '_asin', '_atan', '_exp', '_log', '_log10', '_ldexp', '_frexp',
    '___cxa_pure_virtual', '__Znwj', '__Znaj', '__ZdlPv', '__ZdlPvj', '__ZdaPv', '__ZdaPvj',
    '__Znwm', '__Znam', '__ZdlPvm', '__ZdaPvm',
}


def strip_comments(text):
    text = re.sub(r'/\*.*?\*/', '', text, flags=re.S)
    text = re.sub(r'//.*', '', text)
    return text


def is_decomp_candidate(text):
    clean = strip_comments(text)
    if re.search(r'0x1[0-2]00[0-9a-fA-F]{4}|__asm__|\basm\s*\(|#if\s+defined\(__mips__\)', clean):
        return False
    return True


def parse_nm(nm_exe, obj_path):
    macho = sys.platform == 'darwin' and nm_exe == 'nm'
    command = [nm_exe, '-g']
    if macho:
        command.append('-m')
    command.append(obj_path)
    nm = subprocess.run(command, capture_output=True, text=True, check=True)
    strong_defs, weak_defs, undefs = set(), set(), set()
    for line in nm.stdout.splitlines():
        if macho:
            match = re.search(r'\bexternal\s+(\S+)', line)
            if match is None:
                continue
            sym = match.group(1)
            if '(undefined)' in line:
                undefs.add(sym)
            elif re.search(r'\bweak\b', line) or '(common)' in line:
                weak_defs.add(sym)
            else:
                strong_defs.add(sym)
            continue
        parts = line.split()
        if len(parts) == 2 and parts[0] == 'U':
            undefs.add(parts[1])
        elif len(parts) == 3:
            t, sym = parts[1], parts[2]
            if t == 'U':
                undefs.add(sym)
            elif t in ('W', 'V', 'C'):
                weak_defs.add(sym)
            elif t in ('T', 'D', 'B', 'R', 'S', 'G'):
                strong_defs.add(sym)
    return strong_defs, weak_defs, undefs


def main():
    # Step 0: regenerate build/generated/elf_globals.c from AGE2.ELF
    subprocess.check_call([sys.executable, 'tools/extract_elf_globals.py'])

    tmpdir = tempfile.mkdtemp(prefix='aoe2_manifest_')
    try:
        inc_stage = os.path.join(tmpdir, 'inc')
        sh4_dir = os.path.join(tmpdir, 'sh4')
        host_dir = os.path.join(tmpdir, 'host')
        os.makedirs(inc_stage)
        os.makedirs(sh4_dir)
        os.makedirs(host_dir)

        for fn in os.listdir(INC_DIR):
            fp = os.path.join(INC_DIR, fn)
            if os.path.isfile(fp) and fn.endswith('.h'):
                txt = open(fp, 'r', encoding='latin-1', errors='replace').read()
                if re.search(r'\b(class|namespace|template|typename|virtual\s)\b|::', strip_comments(txt)):
                    continue
                with open(os.path.join(inc_stage, fn), 'w', encoding='latin-1') as fh:
                    fh.write(decomp_cc.adapt_to_c11(txt))

        # Compile HAL, support modules, ABI bridge, and ELF globals on SH-4 & Host
        hal_sh4 = os.path.join(tmpdir, 'hal_sh4.o')
        drs_sh4 = os.path.join(tmpdir, 'drs_sh4.o')
        genie_sh4 = os.path.join(tmpdir, 'genie_sh4.o')
        menu_sh4 = os.path.join(tmpdir, 'menu_sh4.o')
        app_data_sh4 = os.path.join(tmpdir, 'app_data_sh4.o')
        bridge_sh4 = os.path.join(tmpdir, 'bridge_sh4.o')
        glob_sh4 = os.path.join(tmpdir, 'glob_sh4.o')
        subprocess.check_call([
            'kos-cc', '-std=gnu11', '-O2', '-I' + inc_stage, '-I' + INC_DIR, '-Isrc',
            '-c', 'src/dc_kcet_hal.c', '-o', hal_sh4,
        ])
        subprocess.check_call(['kos-cc', '-std=gnu11', '-O2', '-Isrc', '-c', 'src/drs.c', '-o', drs_sh4])
        subprocess.check_call(['kos-cc', '-std=gnu11', '-O2', '-Isrc', '-c', 'src/genie_data.c', '-o', genie_sh4])
        subprocess.check_call(['kos-cc', '-std=gnu11', '-O2', '-Isrc', '-c', 'src/menu_layout.c', '-o', menu_sh4])
        subprocess.check_call(['kos-c++', '-std=gnu++14', '-O2', '-c', 'src/ps2_app_data.cpp', '-o', app_data_sh4])
        subprocess.check_call([
            'kos-c++', '-std=gnu++14', '-fno-exceptions', '-fno-rtti', '-O2', '-I' + INC_DIR,
            '-c', 'src/ps2_abi_bridge.cpp', '-o', bridge_sh4,
        ])
        subprocess.check_call(['kos-cc', '-std=gnu11', '-O2', '-Isrc', '-c', 'build/generated/elf_globals.c', '-o', glob_sh4])

        hal_s, hal_w, _ = parse_nm('sh-elf-nm', hal_sh4)
        br_s, br_w, _ = parse_nm('sh-elf-nm', bridge_sh4)
        gl_s, gl_w, _ = parse_nm('sh-elf-nm', glob_sh4)
        app_s, app_w, _ = parse_nm('sh-elf-nm', app_data_sh4)

        strong_runtime_syms = hal_s | br_s | app_s | LIB_SYMS
        provided_syms = hal_s | hal_w | br_s | br_w | gl_s | gl_w | app_s | app_w | (LIB_SYMS - {'_main'})

        def is_external_ok(sym, extra_provided):
            if sym in extra_provided:
                return True
            if sym.startswith(('__Z', '___vt__', '__vt_')):
                return False
            for p in LIB_PREFIXES:
                if sym.startswith(p):
                    return True
            return False

        unit_report = {}
        for dp, _, filenames in os.walk(SRC_ROOT):
            for fn in filenames:
                if fn.endswith(('.c', '.cpp')):
                    rel = os.path.relpath(os.path.join(dp, fn), SRC_ROOT)
                    unit_report[rel] = {'status': 'outside_scan_scope'}

        cands = []
        for sub in SUBDIRS:
            dp = os.path.join(SRC_ROOT, sub)
            if not os.path.isdir(dp):
                continue
            for fn in sorted(os.listdir(dp)):
                if not fn.endswith(('.c', '.cpp')) or '_test' in fn or fn.startswith('test_'):
                    continue
                fp = os.path.join(dp, fn)
                txt = open(fp, 'r', encoding='latin-1', errors='replace').read()
                if not is_decomp_candidate(txt):
                    unit_report[f'{sub}/{fn}'] = {'status': 'platform_asm_or_mmio'}
                    continue
                unit_report[f'{sub}/{fn}'] = {'status': 'candidate'}
                cands.append((sub, fn, fp))

        print(f'decomp_manifest: {len(cands)} non-MMIO/non-asm candidates scanned', flush=True)

        def compile_both(item):
            sub, fn, fp = item
            rel = f'{sub}/{fn}'
            tag = f'{sub}__{fn}'
            sh4_o = os.path.join(sh4_dir, tag + '.o')
            host_o = os.path.join(host_dir, tag + '.o')

            if fn.endswith('.c'):
                c1 = ['kos-cc', '-std=gnu11', '-O2', '-I' + INC_DIR, '-c', fp, '-o', sh4_o]
                c2 = ['cc', '-std=gnu11', '-O2', '-I' + INC_DIR, '-c', fp, '-o', host_o]
            else:
                cpp_flags = [
                    '-std=gnu++14', '-fno-exceptions', '-fno-rtti', '-fpermissive',
                    '-O2', '-Wno-unknown-pragmas', '-I' + INC_DIR, '-c', fp,
                ]
                c1 = ['kos-c++'] + cpp_flags + ['-o', sh4_o]
                c2 = ['c++'] + cpp_flags + ['-o', host_o]

            res = subprocess.run(c1, capture_output=True, text=True)
            if res.returncode != 0:
                unit_report[rel] = {'status': 'compile_failed_sh4', 'diagnostic': res.stderr[:4000]}
                return None
            res = subprocess.run(c2, capture_output=True, text=True)
            if res.returncode != 0:
                unit_report[rel] = {'status': 'compile_failed_host', 'diagnostic': res.stderr[:4000]}
                return None

            sz = subprocess.run(['sh-elf-size', sh4_o], capture_output=True, text=True)
            lines = sz.stdout.strip().splitlines()
            if len(lines) >= 2:
                cols = lines[1].split()
                data_sz, bss_sz = int(cols[1]), int(cols[2])
                if data_sz + bss_sz > 262144:
                    unit_report[rel] = {'status': 'static_data_over_budget',
                                        'data_bytes': data_sz, 'bss_bytes': bss_sz}
                    return None

            s4, w4, u4 = parse_nm('sh-elf-nm', sh4_o)
            sh, wh, uh = parse_nm('nm', host_o)
            unit_report[rel] = {'status': 'compiled_both'}
            return (rel, sh4_o, host_o, s4, w4, u4, sh, wh, uh)

        compiled = {}
        with concurrent.futures.ThreadPoolExecutor(max_workers=10) as ex:
            for res in ex.map(compile_both, cands):
                if res is not None:
                    rel, sh4_o, host_o, s4, w4, u4, sh, wh, uh = res
                    if (s4 | w4) and not (s4 & strong_runtime_syms):
                        compiled[rel] = (sh4_o, host_o, s4, w4, u4, sh, wh, uh)
                    else:
                        unit_report[rel] = {'status': 'runtime_symbol_overlap_or_no_definitions',
                                            'symbols': sorted(s4 & strong_runtime_syms)}

        print(f'decomp_manifest: {len(compiled)} units compile natively on both SH-4 & host', flush=True)

        # Deduplicate strong symbol owners on BOTH SH-4 and Host
        order = sorted(compiled.keys(), key=lambda r: (0 if r in PRIORITY_UNITS else 1, r))
        claimed_sh4 = set()
        claimed_host = set()
        deduped = {}
        hal_host = os.path.join(tmpdir, 'hal_host.o')
        drs_host = os.path.join(tmpdir, 'drs_host.o')
        genie_host = os.path.join(tmpdir, 'genie_host.o')
        menu_host = os.path.join(tmpdir, 'menu_host.o')
        app_data_host = os.path.join(tmpdir, 'app_data_host.o')
        bridge_host = os.path.join(tmpdir, 'bridge_host.o')
        glob_host = os.path.join(tmpdir, 'glob_host.o')
        subprocess.check_call(['cc', '-std=c11', '-O2', '-I' + inc_stage, '-I' + INC_DIR, '-Isrc', '-c', 'src/dc_kcet_hal.c', '-o', hal_host])
        subprocess.check_call(['cc', '-std=c11', '-O2', '-Isrc', '-c', 'src/drs.c', '-o', drs_host])
        subprocess.check_call(['cc', '-std=c11', '-O2', '-Isrc', '-c', 'src/genie_data.c', '-o', genie_host])
        subprocess.check_call(['cc', '-std=c11', '-O2', '-Isrc', '-c', 'src/menu_layout.c', '-o', menu_host])
        subprocess.check_call(['c++', '-std=c++14', '-O2', '-c', 'src/ps2_app_data.cpp', '-o', app_data_host])
        subprocess.check_call(['c++', '-std=gnu++14', '-fno-exceptions', '-fno-rtti', '-O2', '-I' + INC_DIR, '-c', 'src/ps2_abi_bridge.cpp', '-o', bridge_host])
        subprocess.check_call(['cc', '-std=c11', '-O2', '-Isrc', '-c', 'build/generated/elf_globals.c', '-o', glob_host])
        hhal_s, hhal_w, _ = parse_nm('nm', hal_host)
        hbr_s, hbr_w, _ = parse_nm('nm', bridge_host)
        hgl_s, hgl_w, _ = parse_nm('nm', glob_host)
        happ_s, happ_w, _ = parse_nm('nm', app_data_host)
        provided_host = hhal_s | hhal_w | hbr_s | hbr_w | hgl_s | hgl_w | happ_s | happ_w | (LIB_SYMS - {'_main'})

        for rel in order:
            sh4_o, host_o, s4, w4, u4, sh, wh, uh = compiled[rel]
            if (s4 & claimed_sh4) or (sh & claimed_host):
                unit_report[rel] = {'status': 'duplicate_definition',
                                    'sh4_symbols': sorted(s4 & claimed_sh4),
                                    'host_symbols': sorted(sh & claimed_host)}
                continue
            claimed_sh4 |= s4
            claimed_host |= sh
            deduped[rel] = (sh4_o, host_o, s4 | w4, u4, sh | wh, uh)

        # Fixed-point linker closure pruning on BOTH SH-4 and Host
        changed = True
        while changed:
            changed = False
            all_defs_sh4 = set()
            all_defs_host = set()
            for _, _, d4, _, dh, _ in deduped.values():
                all_defs_sh4 |= d4
                all_defs_host |= dh
            to_drop = [
                rel for rel, (_, _, _, u4, _, uh) in deduped.items()
                if any(u not in all_defs_sh4 and not is_external_ok(u, provided_syms) for u in u4)
                or any(u not in all_defs_host and not is_external_ok(u, provided_host) for u in uh)
            ]
            if to_drop:
                for rel in to_drop:
                    _, _, _, u4, _, uh = deduped[rel]
                    unit_report[rel] = {
                        'status': 'unresolved_dependencies',
                        'sh4_symbols': sorted(u for u in u4 if u not in all_defs_sh4 and not is_external_ok(u, provided_syms)),
                        'host_symbols': sorted(u for u in uh if u not in all_defs_host and not is_external_ok(u, provided_host)),
                    }
                    del deduped[rel]
                changed = True

        report_path = 'build/decomp_link_report.json'

        def write_report(probe_status, diagnostic=None):
            status_counts = {}
            for row in unit_report.values():
                status = row['status']
                status_counts[status] = status_counts.get(status, 0) + 1
            with open(report_path, 'w', encoding='utf-8') as fh:
                json.dump({
                    'scope': 'Source compilation and link closure only; not matching, functional coverage or a complete game port.',
                    'source_root': SRC_ROOT,
                    'source_files': len(unit_report),
                    'selected_source_files': len(deduped),
                    'link_probe': probe_status,
                    'link_diagnostic': diagnostic,
                    'status_counts': status_counts,
                    'units': dict(sorted(unit_report.items())),
                }, fh, indent=2, sort_keys=True)
                fh.write('\n')

        for rel in deduped:
            unit_report[rel] = {'status': 'dependency_closed'}
        write_report('pending')

        # Verify actual SH-4 C++ link cleanly
        dummy_c = os.path.join(tmpdir, 'dummy_main.c')
        with open(dummy_c, 'w') as fh:
            fh.write(
                'unsigned int input_pressed(void) { return 0; }\n'
                'unsigned int input_held(void) { return 0; }\n'
                'int input_analog(int *x, int *y) { (void)x; (void)y; return 0; }\n'
                'int mouse_read(int *dx, int *dy, unsigned int *held, unsigned int *pressed) {\n'
                '    (void)dx; (void)dy; (void)held; (void)pressed; return 0;\n'
                '}\n'
                'int mouse_poll(int *dx, int *dy, unsigned int *pressed) {\n'
                '    (void)dx; (void)dy; (void)pressed; return 0;\n'
                '}\n'
                'int dc_decomp_run(const char *, unsigned, void *);\n'
                'int dc_decomp_screen(const char *, int);\n'
                'int dc_verify_abi_bridge(void);\n'
                'int main(void) { return dc_decomp_run(0, 0, 0) + dc_decomp_screen(0, 0) + dc_verify_abi_bridge(); }\n'
            )
        dummy_o = os.path.join(tmpdir, 'dummy.o')
        subprocess.check_call(['kos-cc', '-O2', '-c', dummy_c, '-o', dummy_o])

        sh4_objs = [deduped[r][0] for r in sorted(deduped)]
        probe_elf = os.path.join(tmpdir, 'probe.elf')
        probe_a = os.path.join(tmpdir, 'probe.a')
        subprocess.check_call(['sh-elf-ar', 'rcs', probe_a] + sh4_objs)
        link_res = subprocess.run(
            ['kos-c++', '-fno-exceptions', '-fno-rtti', '-o', probe_elf,
             dummy_o, hal_sh4, drs_sh4, genie_sh4, menu_sh4, app_data_sh4, bridge_sh4, glob_sh4,
             '-Wl,--whole-archive', probe_a, '-Wl,--no-whole-archive'],
            capture_output=True, text=True,
        )
        if link_res.returncode != 0:
            write_report('sh4_failed', link_res.stderr)
            print(link_res.stderr, file=sys.stderr)
            sys.exit('FAIL: SH-4 link check failed')

        sz = subprocess.run(['sh-elf-size', probe_elf], capture_output=True, text=True)
        print('decomp_manifest: SH-4 link probe ELF size:\n' + sz.stdout.strip(), flush=True)

        # Also verify actual Host C++ -force_load link cleanly!
        dummy_host = os.path.join(tmpdir, 'dummy_host.o')
        subprocess.check_call(['cc', '-std=c11', '-O2', '-c', dummy_c, '-o', dummy_host])
        host_a = os.path.join(tmpdir, 'probe_host.a')
        host_bin = os.path.join(tmpdir, 'probe_host')
        subprocess.check_call(['ar', 'rcs', host_a] + [deduped[r][1] for r in sorted(deduped)])
        hlink = subprocess.run(
            ['c++', '-fno-exceptions', '-fno-rtti', '-o', host_bin,
             dummy_host, hal_host, drs_host, genie_host, menu_host, app_data_host, bridge_host, glob_host,
             '-Wl,-force_load,' + host_a, '-lm'],
            capture_output=True, text=True,
        )
        if hlink.returncode != 0:
            write_report('host_failed', hlink.stderr)
            print(hlink.stderr, file=sys.stderr)
            sys.exit('FAIL: Host link check failed')

        by_sub = {s: 0 for s in SUBDIRS}
        sorted_rels = sorted(deduped.keys())
        for r in sorted_rels:
            by_sub[r.split('/')[0]] += 1
            unit_report[r] = {'status': 'selected_link_closure'}

        write_report('passed')
        print(f'decomp_manifest: per-source evidence -> {report_path}', flush=True)

        mk_lines = ['# Auto-generated by tools/decomp_manifest.py (verified SH-4 + Host C++/C link closure).\n',
                    'DECOMP_SRCS = \\\n']
        for i, r in enumerate(sorted_rels):
            suffix = ' \\' if i + 1 < len(sorted_rels) else ''
            mk_lines.append(f'\t$(DECOMP_DIR)/src/{r}{suffix}\n')
        with open('mk/decomp_units.mk', 'w') as fh:
            fh.writelines(mk_lines)

        hdr = f"""#ifndef AOE2DC_DECOMP_MANIFEST_INFO_H
#define AOE2DC_DECOMP_MANIFEST_INFO_H

#define AOE2DC_DECOMP_UNIT_COUNT     {len(sorted_rels)}u
#define AOE2DC_DECOMP_AI_COUNT       {by_sub['ai']}u
#define AOE2DC_DECOMP_APP_COUNT      {by_sub['app']}u
#define AOE2DC_DECOMP_CORE_COUNT     {by_sub['core']}u
#define AOE2DC_DECOMP_ENGINE_COUNT   {by_sub['engine']}u
#define AOE2DC_DECOMP_KCET_COUNT     {by_sub['kcet']}u
#define AOE2DC_DECOMP_NETWORK_COUNT  {by_sub['network']}u
#define AOE2DC_DECOMP_RENDER_COUNT   {by_sub['render']}u
#define AOE2DC_DECOMP_TRADE_COUNT    {by_sub['trade']}u
#define AOE2DC_DECOMP_UI_COUNT       {by_sub['ui']}u
#define AOE2DC_DECOMP_UNIT_COUNT_SUB {by_sub['unit']}u
#define AOE2DC_DECOMP_ZONE_COUNT     {by_sub['zone']}u

#endif
"""
        with open('src/decomp_manifest_info.h', 'w') as fh:
            fh.write(hdr)

        shutil.copyfile(host_a, 'build/libaoe2decomp_host.a.tmp')
        os.replace('build/libaoe2decomp_host.a.tmp', 'build/libaoe2decomp_host.a')

        print(f'=== GENERATED mk/decomp_units.mk: {len(sorted_rels)} UNITS ===', flush=True)
        for s in SUBDIRS:
            if by_sub[s]:
                print(f'  src/{s:8s}: {by_sub[s]:3d}')
    finally:
        shutil.rmtree(tmpdir, ignore_errors=True)


if __name__ == '__main__':
    main()
