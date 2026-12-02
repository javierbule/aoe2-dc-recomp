#!/usr/bin/env python3
"""Compile unmodified upstream age-of-empires-2-decomp C/C++ units with a C11 compiler."""
import os
import re
import subprocess
import sys

CPP_HEADER_MAP = {
    '<cstring>': '<string.h>',
    '<cstdlib>': '<stdlib.h>',
    '<cstdio>': '<stdio.h>',
    '<cmath>': '<math.h>',
    '<cstdint>': '<stdint.h>',
    '<cstddef>': '<stddef.h>',
}


def adapt_to_c11(source_text):
    lines = source_text.splitlines(keepends=True)
    out = []
    brace_depth = 0
    extern_depths = []
    ifdef_cpp_depth = 0
    in_block_comment = False
    seen_typedefs = set()

    for line in lines:
        stripped = line.strip()
        if stripped.startswith('#pragma exceptions '):
            out.append(f'/* {stripped} */\n')
            continue

        m_inc = re.match(r'^#\s*include\s+(<[^>]+>)', stripped)
        if m_inc and m_inc.group(1) in CPP_HEADER_MAP:
            out.append(f'#include {CPP_HEADER_MAP[m_inc.group(1)]}\n')
            continue

        if stripped.startswith('#ifdef __cplusplus') or stripped.startswith('#if defined(__cplusplus)'):
            ifdef_cpp_depth += 1
            out.append(line)
            continue
        if ifdef_cpp_depth > 0:
            if stripped.startswith('#if'):
                ifdef_cpp_depth += 1
            elif stripped.startswith('#endif'):
                ifdef_cpp_depth -= 1
            out.append(line)
            continue

        if re.match(r'^\s*extern\s+"C"\s*\{\s*$', line):
            extern_depths.append(brace_depth)
            brace_depth += 1
            out.append('/* extern "C" { */\n')
            continue

        if re.match(r'^\s*extern\s+"C"\s+\S', line):
            line = re.sub(r'^(\s*)extern\s+"C"\s+', r'\1', line)

        if not in_block_comment and re.match(
            r'^\s*(?:extern\s+)?[A-Za-z_][A-Za-z0-9_*\s]*\b[A-Za-z_][A-Za-z0-9_]*\s*\(\s*\)\s*;',
            line,
        ):
            line = re.sub(r'\(\s*\)\s*;', '(void);', line, count=1)

        if not in_block_comment and (brace_depth == 0 or (len(extern_depths) == brace_depth)):
            m_td = re.match(r'^\s*typedef\s+(?:struct|union|enum)\s+([A-Za-z_][A-Za-z0-9_]*)\b', line)
            if m_td:
                seen_typedefs.add(m_td.group(1))
            else:
                m_st = re.match(r'^\s*(struct|union|enum)\s+([A-Za-z_][A-Za-z0-9_]*)\s*[;{]', line)
                if m_st:
                    kind, name = m_st.group(1), m_st.group(2)
                    key = (kind, name)
                    if key not in seen_typedefs and name not in seen_typedefs:
                        seen_typedefs.add(key)
                        out.append(f'typedef {kind} {name} {name};\n')

        # Track braces outside comments and string/char literals.
        i = 0
        n = len(line)
        in_str = False
        in_chr = False
        replaced_close = False
        while i < n:
            c = line[i]
            nxt = line[i + 1] if i + 1 < n else ''
            if in_block_comment:
                if c == '*' and nxt == '/':
                    in_block_comment = False
                    i += 2
                    continue
                i += 1
                continue
            if in_str:
                if c == '\\':
                    i += 2
                    continue
                if c == '"':
                    in_str = False
                i += 1
                continue
            if in_chr:
                if c == '\\':
                    i += 2
                    continue
                if c == "'":
                    in_chr = False
                i += 1
                continue
            if c == '/' and nxt == '/':
                break
            if c == '/' and nxt == '*':
                in_block_comment = True
                i += 2
                continue
            if c == '"':
                in_str = True
                i += 1
                continue
            if c == "'":
                in_chr = True
                i += 1
                continue
            if c == '{':
                brace_depth += 1
            elif c == '}':
                brace_depth -= 1
                if extern_depths and brace_depth == extern_depths[-1]:
                    rest = re.sub(r'/\*.*?\*/|//.*', '', line[i + 1:]).strip()
                    if line[:i].strip() == '' and rest == '':
                        extern_depths.pop()
                        out.append('/* } */\n')
                        replaced_close = True
                        break
            i += 1
        if not replaced_close:
            out.append(line)
    return ''.join(out)


def _atomic_write(path, content):
    os.makedirs(os.path.dirname(path) or '.', exist_ok=True)
    tmp = f'{path}.tmp.{os.getpid()}'
    with open(tmp, 'w', encoding='latin-1') as fh:
        fh.write(content)
    os.replace(tmp, path)


def stage_headers(text, inc_dirs, out_inc_dir, visited):
    for inc in re.findall(r'^\s*#\s*include\s+"([^"]+)"', text, re.M):
        if inc in visited:
            continue
        for d in inc_dirs:
            cand = os.path.join(d, inc)
            if os.path.isfile(cand):
                visited.add(inc)
                with open(cand, 'r', encoding='latin-1') as fh:
                    htxt = fh.read()
                hadapt = adapt_to_c11(htxt)
                dst = os.path.join(out_inc_dir, inc)
                _atomic_write(dst, hadapt)
                stage_headers(htxt, inc_dirs, out_inc_dir, visited)
                break


def main():
    if '--' not in sys.argv:
        sys.exit('usage: decomp_cc.py <src> <obj> -- <compiler> [flags...]')
    sep = sys.argv.index('--')
    if sep != 3 or sep + 1 >= len(sys.argv):
        sys.exit('usage: decomp_cc.py <src> <obj> -- <compiler> [flags...]')
    src_path = sys.argv[1]
    obj_path = sys.argv[2]
    cmd_base = sys.argv[sep + 1:]

    with open(src_path, 'r', encoding='latin-1') as f:
        src = f.read()

    inc_dirs = [os.path.dirname(src_path)]
    for i, tok in enumerate(cmd_base):
        if tok.startswith('-I') and len(tok) > 2:
            inc_dirs.append(tok[2:])
        elif tok == '-I' and i + 1 < len(cmd_base):
            inc_dirs.append(cmd_base[i + 1])

    out_inc_dir = os.path.join('build', 'decomp_inc')
    os.makedirs(out_inc_dir, exist_ok=True)
    stage_headers(src, inc_dirs, out_inc_dir, set())

    rel = os.path.relpath(src_path).replace('..', '_')
    c_path = os.path.join('build', 'decomp_c', rel + '.c')
    _atomic_write(c_path, adapt_to_c11(src))
    os.makedirs(os.path.dirname(obj_path) or '.', exist_ok=True)

    rc = subprocess.call([cmd_base[0], '-I' + out_inc_dir] + cmd_base[1:] + ['-c', c_path, '-o', obj_path])
    sys.exit(rc)


if __name__ == '__main__':
    main()
