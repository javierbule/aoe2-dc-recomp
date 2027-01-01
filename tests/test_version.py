#!/usr/bin/env python3
"""The version is written once, in builder/aoe2dc_builder/__init__.py: the
Builder, the release check, the header of the game, the first entry of the
credits and, when it was built, the program of the Dreamcast agree with it."""
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
sys.path.insert(0, os.path.join(ROOT, "builder"))
sys.dont_write_bytecode = True
import gen_dc_credits_text  # noqa: E402
import gen_version  # noqa: E402
from aoe2dc_builder import __version__  # noqa: E402


def read(*path):
    with open(os.path.join(ROOT, *path), encoding="utf-8") as f:
        return f.read()


def main():
    version = gen_version.version()
    assert version == __version__
    define = '#define AOE2DC_VERSION "%s"\n' % version
    with tempfile.TemporaryDirectory() as folder:
        out = os.path.join(folder, "dc_version.h")
        subprocess.run([sys.executable, os.path.join(ROOT, "tools", "gen_version.py"), out], check=True)
        with open(out, encoding="utf-8") as f:
            assert define in f.read()
    header = os.path.join(ROOT, "build", "generated", "dc_version.h")
    if os.path.exists(header):
        assert define in read("build", "generated", "dc_version.h"), "build/generated/dc_version.h is old"

    history = gen_dc_credits_text.HISTORY
    assert history[0][0] == version, "the history of the credits does not begin with " + version
    numbers = [tuple(map(int, v.split("."))) for v, _, _ in history]
    assert numbers == sorted(numbers, reverse=True) and len(set(numbers)) == len(numbers)
    assert all(day for _, day, _ in history[1:]), "a published version without its date"
    committed = read("src", "dc_credits_text.h")
    assert re.search(r"dc_credits_history\[\] = \{\s*\{\"%s\"," % re.escape(version), committed), \
        "run tools/gen_dc_credits_text.py"

    # Nobody else writes it.
    assert "AOE2DC_VERSION" in read("src", "dc_credits.c")
    assert "from . import __version__" in read("builder", "aoe2dc_builder", "gui.py")
    workflow = os.path.join(ROOT, ".github", "workflows", "build-release.yml")
    if os.path.exists(workflow):
        assert "from aoe2dc_builder import __version__" in read(".github", "workflows", "build-release.yml")

    # The picture of the start (not in the repository) says it in a text of the PNG.
    picture = os.path.join(ROOT, "assets", "boot-credit.png")
    if os.path.exists(picture):
        with open(picture, "rb") as f:
            said = re.search(rb"tEXtVersion\0Versi\xf3n (\d+(?:\.\d+)+)", f.read())
        if said is None:
            print("version: assets/boot-credit.png does not say which one it shows; look at it")
        else:
            assert said.group(1).decode() == version, "assets/boot-credit.png shows another version"

    # An older program than the sources would show another number.
    if "--elf" in sys.argv:
        with open(sys.argv[sys.argv.index("--elf") + 1], "rb") as f:
            assert b"AoE2DC version " + version.encode() + b"\0" in f.read(), \
                "the program is not of the version " + version
    print("version: %s in the Builder, the game and the history of the credits" % version)


if __name__ == "__main__":
    main()
