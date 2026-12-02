import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tools import decomp_manifest


class NmSymbolsTest(unittest.TestCase):
    def test_native_weak_symbols_are_not_strong_owners(self):
        source = """
extern int imported(void);
int native_data = 2;
__attribute__((weak)) int shared_data = 1;
int native_function(void) { return imported(); }
__attribute__((weak)) int shared_function(void) { return shared_data; }
"""
        with tempfile.TemporaryDirectory(prefix="aoe2_nm_test_") as folder:
            path = Path(folder)
            (path / "symbols.c").write_text(source, encoding="ascii")
            obj = path / "symbols.o"
            subprocess.run(
                ["cc", "-c", str(path / "symbols.c"), "-o", str(obj)],
                check=True, capture_output=True, text=True,
            )
            strong, weak, undefined = decomp_manifest.parse_nm("nm", str(obj))
        prefix = "_" if sys.platform == "darwin" else ""
        self.assertIn(prefix + "native_function", strong)
        self.assertIn(prefix + "native_data", strong)
        self.assertIn(prefix + "shared_function", weak)
        self.assertIn(prefix + "shared_data", weak)
        self.assertNotIn(prefix + "shared_function", strong)
        self.assertNotIn(prefix + "shared_data", strong)
        self.assertIn(prefix + "imported", undefined)

    def test_nm_failure_is_not_an_empty_symbol_table(self):
        with tempfile.TemporaryDirectory(prefix="aoe2_nm_test_") as folder:
            missing = os.path.join(folder, "missing.o")
            with self.assertRaises(subprocess.CalledProcessError):
                decomp_manifest.parse_nm("nm", missing)


if __name__ == "__main__":
    unittest.main()
