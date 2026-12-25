#!/usr/bin/env python3
"""The model's matrices, planes and box test against what they replaced.

bmatrix.c's bMulMatrix, geosolidunif.c's geosolid_model and geocull.c's
geocull_planes and geocull_box_in were rewritten for the ARM11's VFP (TASKS 46, 2026-12-24).
tools/src/matrix_cuts_test.c holds each to the old code, kept there, over
random matrices and boxes, infinities, NaNs and signed zeros among them.

    python tools/matrix_cuts_check.py
"""

import subprocess
import sys
import tempfile

import hostbuild


def main():
    with tempfile.TemporaryDirectory() as tmp:
        exe = hostbuild.build(tmp, ["tools/src/matrix_cuts_test.c",
                                    "3DS Files/source/geosolidunif.c",
                                    "3DS Files/source/bmatrix.c",
                                    "3DS Files/source/geocull.c"],
                              name="matrix_cuts_test")
        r = subprocess.run([str(exe)], capture_output=True, text=True)
    print(r.stdout.strip() or r.stderr.strip() or "(no output)")
    sys.exit(r.returncode)


if __name__ == "__main__":
    main()
