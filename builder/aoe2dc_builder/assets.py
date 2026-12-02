"""Export the cursor graphics used by the port from the user's ALL_DATA.BIN."""
import os
import sys

try:
    import export_menu
except ImportError:  # running from a source checkout
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
    import export_menu


def export_cursors(all_data_path):
    """Return (CURSOR.BIN, CURSORS.BIN) bytes, identical to tools/export_menu.py."""
    data, entries = export_menu.read_drs(all_data_path, 1)
    by = {(e[0], e[1]): (e[2], e[3]) for e in entries}
    _, palette_id = export_menu.screen(data, by, export_menu.MAIN_MENU_SCREEN)
    start, size = by[('bina', palette_id)]
    palette_rgb = export_menu.jasc(data[start:start + size])
    pointer, _, _ = export_menu.cursor(data, by, palette_rgb)
    cursors, _ = export_menu.cursor_set(data, by)
    return bytes(pointer), bytes(cursors)
