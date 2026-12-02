#!/usr/bin/env python3
"""Inspect the 200-entry master table inside AGE2.ELF / ALL_DATA.BIN and verify 4.1k terrain decoding."""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from drs_list import read_drs  # noqa: E402
from slp42k import decode_row  # noqa: E402

TABLE_FILE_OFFSET = 0x2923B0
ENTRY_COUNT = 200
SECTOR_SIZE = 2048


def read_master_table(elf_path, alldata_size):
    with open(elf_path, 'rb') as f:
        elf = f.read()
    if elf[:4] != b'\x7fELF':
        raise ValueError('not an ELF file: %s' % elf_path)
    total_sectors = alldata_size // SECTOR_SIZE
    entries = []
    for i in range(ENTRY_COUNT):
        sz, start_sec, cnt_sec = struct.unpack_from('<3I', elf, TABLE_FILE_OFFSET + i * 12)
        if cnt_sec == 0 or start_sec + cnt_sec > total_sectors:
            raise ValueError('invalid entry %d: sec=%d cnt=%d total=%d' % (i, start_sec, cnt_sec, total_sectors))
        if i > 0 and start_sec < entries[-1][1]:
            raise ValueError('non-monotonic sector at entry %d' % i)
        entries.append((sz, start_sec, cnt_sec))
    return entries


def read_blob(alldata_f, entry):
    sz, start_sec, _ = entry
    alldata_f.seek(start_sec * SECTOR_SIZE)
    return alldata_f.read(sz)


def parse_pack_names(blob):
    cnt, slot_size = struct.unpack_from('<HH', blob, 0)
    names = []
    for i in range(cnt):
        raw = blob[4 + i * 36:4 + i * 36 + 32]
        names.append(raw.split(b'\x00', 1)[0].decode('latin-1', 'replace'))
    return cnt, slot_size, names


def verify_41k_terrains(alldata_path):
    data, ents = read_drs(alldata_path, 2)
    frames_ok = 0
    rows_ok = 0
    for ext, ident, start, size in ents:
        if ext != 'slp':
            continue
        blob = data[start:start + size]
        if blob[:4] != b'4.1k':
            raise ValueError('entry %d is not 4.1k' % ident)
        frame_count = struct.unpack_from('<I', blob, 4)[0]
        for fi in range(frame_count):
            cmd, outline, w, h, _, _ = struct.unpack_from('<IIHHhh', blob, 8 + fi * 16)
            first_u16 = struct.unpack_from('<H', blob, cmd)[0]
            first_u32 = struct.unpack_from('<I', blob, cmd)[0]
            if first_u16 == 2 * h:
                offsets = struct.unpack_from('<%dH' % h, blob, cmd)
            elif first_u32 == 4 * h:
                offsets = struct.unpack_from('<%dI' % h, blob, cmd)
            else:
                raise ValueError('bad 4.1k row table in id=%d frame=%d' % (ident, fi))
            for r in range(h):
                left = blob[outline + 2 * r]
                start_x = left if left != 0xFF else 0
                decode_row(blob, cmd + offsets[r], size, w, start_x)
                rows_ok += 1
            frames_ok += 1
    return len(ents), frames_ok, rows_ok


def main():
    if len(sys.argv) != 3:
        sys.exit('usage: alldata_catalog.py AGE2.ELF ALL_DATA.BIN')
    elf_path, alldata_path = sys.argv[1], sys.argv[2]
    alldata_size = os.path.getsize(alldata_path)
    entries = read_master_table(elf_path, alldata_size)
    covered = entries[-1][1] + entries[-1][2]
    print('Master table: %d entries, %d / %d sectors covered (%.2f MiB)'
          % (len(entries), covered, alldata_size // SECTOR_SIZE, alldata_size / 1024 / 1024))

    with open(alldata_path, 'rb') as f:
        ai_cnt, ai_slot, ai_names = parse_pack_names(read_blob(f, entries[4]))
        ai_scripts = ai_cnt - (1 if ai_names and ai_names[-1] == 'per_str' else 0)
        rms_cnt, rms_slot, rms_names = parse_pack_names(read_blob(f, entries[5]))
        rms_maps = rms_cnt - (1 if rms_names and rms_names[-1] == 'data_str' else 0)
        print('AI pack [4]: %d scripts (+%s), slot=%d B' % (ai_scripts, ai_names[-1], ai_slot))
        print('RMS pack [5]: %d maps (+%s), slot=%d B -> %s'
              % (rms_maps, rms_names[-1], rms_slot, ', '.join(rms_names[:6])))

        camps = []
        for idx in range(7, 12):
            head = read_blob(f, entries[idx])[:8].split(b'\x00', 1)[0].decode('latin-1', 'replace')
            camps.append('%s (%d KB)' % (head, entries[idx][0] // 1024))
        print('Campaigns [7..11]: %s' % ', '.join(camps))

        shared_bytes = sum(entries[i][0] for i in range(163, 172))
        tech_cnt = struct.unpack_from('<H', read_blob(f, entries[165]), 0)[0]
        terr_blob = read_blob(f, entries[168])
        terrains = []
        for i in range(42):
            base = 140 + i * 416
            if base + 416 > len(terr_blob):
                break
            en = terr_blob[base]
            name = terr_blob[base + 2:base + 15].split(b'\x00', 1)[0].decode('latin-1', 'replace')
            fn = terr_blob[base + 15:base + 28].split(b'\x00', 1)[0].decode('latin-1', 'replace')
            slp_id = struct.unpack_from('<i', terr_blob, base + 28)[0]
            if en or name:
                terrains.append((i, name, fn, slp_id))
        print('Shared Genie tables [163..171]: %d bytes (%.1f KB), %d techs, %d terrains'
              % (shared_bytes, shared_bytes / 1024, tech_cnt, len(terrains)))
        print('  Sample terrains: %s' % ', '.join('%s(%d)' % (t[1], t[3]) for t in terrains[:8]))

        civs = []
        all_civs_bytes = 0
        for idx in range(172, 186):
            blob = read_blob(f, entries[idx])
            all_civs_bytes += len(blob)
            name = blob[1:21].split(b'\x00', 1)[0].decode('latin-1', 'replace')
            nres, tt, tb = struct.unpack_from('<Hhh', blob, 21)
            off = 27 + nres * 4
            icon_set = blob[off]
            ucnt = struct.unpack_from('<H', blob, off + 1)[0]
            ptrs = struct.unpack_from('<%dI' % ucnt, blob, off + 3)
            present = sum(1 for p in ptrs if p != 0)
            civs.append((idx, name, nres, tt, tb, icon_set, present, ucnt, len(blob)))

        print('Civilizations [172..185]: %d tables, %d bytes total (%.2f MiB)'
              % (len(civs), all_civs_bytes, all_civs_bytes / 1024 / 1024))
        for c in civs:
            print('  [%d] %-10s nres=%d tt=%3d tb=%3d icon=%d units=%d/%d size=%6d B' % c)

        match_1v1 = shared_bytes + civs[0][8] + 2 * civs[1][8]
        print('1v1 Genie RAM footprint (shared + Gaia + 2x civ): %d bytes (%.2f MiB)'
              % (match_1v1, match_1v1 / 1024 / 1024))

    t_entries, t_frames, t_rows = verify_41k_terrains(alldata_path)
    print('4.1k terrain DRS [2]: %d entries, %d frames, %d rows decoded with 0 errors'
          % (t_entries, t_frames, t_rows))


if __name__ == '__main__':
    main()
