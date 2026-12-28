#!/usr/bin/env python3
"""Check that the effects' textures follow the loaded texture packs.

GLOBALB.BUN's emitter datas stay loaded for the whole game, and their
textures are in FRONTB.BUN and INGAMEB.BUN, which come and go. The harness
(tools/src/afxtextures_test.c) makes the packs in the order menus and races
do, with acidsys.c and texturepack.c as the game builds them, and counts
the effects whose texture is in a pack no longer loaded.

It is built twice: with the unloader's call to afx_forget_textures, which
must leave none, and without, which must leave some, so that the test is
known to see them.

    python tools/afxtextures_check.py [retail folder]
"""
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import hostbuild

ROOT = Path(__file__).resolve().parent.parent
SOURCES = ["tools/src/afxtextures_test.c", "tools/src/afxtextures_stubs.c"] + [
    "3DS Files/source/" + f for f in (
        "acidsys.c", "acidfx.c", "texturepack.c", "emath.c", "bmatrix.c",
        "bmath.c", "bmathtab.c", "bvector.c")]
PACKS = ["GLOBALB.BUN", "FRONTB.BUN", "INGAMEB.BUN", "FRONTB.BUN",
         "INGAMEB.BUN"]
INFO, DATAS = 0x30300003, 0x00035021


def chunks(b, o, end):
    while o + 8 <= end:
        kind, size = struct.unpack_from("<II", b, o)
        if o + 8 + size > end:
            return
        yield kind, o + 8, size
        if kind & 0x80000000:
            yield from chunks(b, o + 8, o + 8 + size)
        o += 8 + size


def names(path):
    """The names of a file's textures, and of its emitter datas' textures."""
    b = path.read_bytes()
    tex, datas = [], []
    for kind, o, size in chunks(b, 0, len(b)):
        if kind == INFO:
            tex += [struct.unpack_from("<I", b, o + 164 * k + 32)[0]
                    for k in range(size // 164)]
        if kind == DATAS:
            h = (o + 15) & ~15
            n = struct.unpack_from("<I", b, h + 12)[0]
            datas += [struct.unpack_from("<I", b, h + 16 + 544 * k + 12)[0]
                      for k in range(n)]
    return tex, datas


def main():
    disc = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "extracted-retail"
    found = {}
    for name in set(PACKS):
        hit = sorted(disc.rglob(name))
        if not hit:
            sys.exit("no %s under %s" % (name, disc))
        found[name] = names(hit[0])
    lists = [found["GLOBALB.BUN"][1]]
    text = "%x %s\n%x\n" % (len(lists[0]),
                            " ".join("%x" % h for h in lists[0]), len(PACKS))
    for name in PACKS:
        tex = found[name][0]
        text += "%x %s\n" % (len(tex), " ".join("%x" % h for h in tex))
    ok = True
    with tempfile.TemporaryDirectory() as tmp:
        for title, extra, want in (("as the game is", [], 0),
                                   ("without the call", ["-DWITHOUT_FIX"], 1)):
            exe = hostbuild.build(tmp, SOURCES, name="afxtextures%d" % want,
                                  flags=hostbuild.FLAGS + extra)
            r = subprocess.run([str(exe)], input=text, capture_output=True,
                               text=True, timeout=60)
            print(title + ":")
            print(r.stdout, end="")
            ok &= r.returncode == want
    print("ok" if ok else "FAILED")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
