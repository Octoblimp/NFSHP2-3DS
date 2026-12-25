#!/usr/bin/env python3
"""The particles' drawing against what it replaced (TASKS 46, 2026-12-24).

tools/src/particle_cuts_test.c holds eSinCosBam to eSin for every 16-bit
angle, rounding to nearest and to zero, and the packets of
acid_system_render_effects to the old function's, word for word. The same
goes for the particles acid_system_do_time_step leaves, and for the divide
its reciprocal stands in for, at every pair a step can ask for.

attach_direct_data is cut out of trackview.c and its vertices held to the
old one's (tools/src/particle_attach_old.inc), the mirror's shape and the
small targets' among them.

    python tools/particle_cuts_check.py
    python tools/particle_cuts_check.py --mutate   and each edit afx_check.py
                                                   lists of a particle's
                                                   drawing or step must be
                                                   caught
"""

import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import afx_check
import hostbuild
from trackview_cuts_check import SRC, func, read

S = "3DS Files/source/"
UNITS = [S + f for f in ("acidfx.c", "emath.c", "bmatrix.c", "bmath.c",
                         "bmathtab.c", "bvector.c")]
STANDINS = "tools/src/particle_cuts_stubs.c"

ATTACH = r"""
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "geobake.h"

#define GS_CENTRE 2048.0f
#define SPRITE_MAX 1000
#define SPRITE_SET_MAX 64
#define TRACKVIEW_MAX_DEFERRED 64
typedef struct { float ZMin, ZMax; } eZRange;
typedef struct { int ScissorW, ScissorH; float AspectRatioX, AspectRatioY; }
    eRenderTarget;
typedef struct TextureInfo TextureInfo;
typedef struct { bool valid, sorted; int order; uint32_t firstUse; } TrackTex;
typedef struct { float depth; int order; bool sorted; uint32_t texUse, seq;
                 int strip; int16_t sprites; } TrackDeferred;
typedef struct { int spritesRefused, spritesDropped, numDeferred,
                 deferredSorted; uint32_t deferredSeq;
                 TrackDeferred deferred[TRACKVIEW_MAX_DEFERRED]; } TrackView;
typedef struct { TrackTex* tex; uint16_t first, count; } SpriteSet;
static SpriteSet s_spriteSets[SPRITE_SET_MAX];
static GeoRenderVertex s_spriteCorners[SPRITE_MAX * 4];
static int s_numSprites, s_numSpriteSets;
static int32_t acidz = 4;
static TrackView* s_draw;
static eRenderTarget* s_quadTarget;
static eZRange s_range, *s_zRange = &s_range;
static TrackTex s_tex = { true, true, 1, 2 };
static TrackTex* load_texture(TrackView* v, const TextureInfo* t)
{ (void)v; (void)t; return &s_tex; }
static void note_use(TrackView* v, TrackTex* t) { (void)v; (void)t; }
"""

ATTACH_MAIN = r"""
static uint64_t s_seed = 88172645463325252ull;
static uint32_t rnd(void)
{
    s_seed ^= s_seed << 13; s_seed ^= s_seed >> 7; s_seed ^= s_seed << 17;
    return (uint32_t)(s_seed >> 16);
}

int main(void)
{
    static uint32_t packet[4 + 20 * 200];
    static GeoRenderVertex was[800];
    static const int kSize[5][2] = { { 512, 448 }, { 640, 448 }, { 256, 64 },
                                     { 64, 64 }, { 400, 240 } };
    long quads = 0, differ = 0;
    int  it, i;

    for (it = 0; it < 4000; it++) {
        static TrackView v;
        eRenderTarget    rt;
        int              n = 1 + (int)(rnd() % 200);
        SpriteSet        set;
        TrackDeferred    d;
        float            depth = (float)(rnd() % 100000) / 100.0f;

        i = (int)(rnd() % 5);
        rt.ScissorW     = kSize[i][0];
        rt.ScissorH     = kSize[i][1];
        rt.AspectRatioX = rnd() % 2 ? 1.0f : 1.5f;
        rt.AspectRatioY = rnd() % 2 ? 1.0f : 0.75f;
        s_range.ZMin    = 2.0f + (float)(rnd() % 100) / 100.0f;
        s_range.ZMax    = s_range.ZMin + 0.5f + (float)(rnd() % 100) / 100.0f;
        packet[0] = 0x8000u | (uint32_t)n;
        packet[1] = 0xa42a4000u;
        packet[2] = 0x42424210u;
        packet[3] = 0x42u;
        for (i = 4; i < 4 + 20 * n; i++) {
            packet[i] = rnd() ^ rnd() << 16;
        }
        for (i = 0; i < n; i++) {           // one depth, as RenderEffects'
            uint32_t* w = &packet[4 + 20 * i];

            w[7] = rnd() % 2000000u;
            w[11] = w[15] = w[19] = rnd() % 8 ? w[7] : rnd() % 2000000u;
        }
        memset(&v, 0, sizeof v);
        s_draw       = &v;
        s_quadTarget = &rt;
        s_numSprites = s_numSpriteSets = 0;
        old_attach(&rt, depth, packet, (uint16_t)(n * 5 + 1));
        memcpy(was, s_spriteCorners, sizeof was);
        set = s_spriteSets[0];
        d   = v.deferred[0];
        memset(&v, 0, sizeof v);
        memset(s_spriteCorners, 0xa5, sizeof was);
        s_numSprites = s_numSpriteSets = 0;
        attach_direct_data(&rt, depth, packet, (uint16_t)(n * 5 + 1));
        quads += n;
        if (s_numSprites != n || s_numSpriteSets != 1
            || memcmp(was, s_spriteCorners, (size_t)n * 4 * sizeof *was) != 0
            || memcmp(&set, &s_spriteSets[0], sizeof set) != 0
            || memcmp(&d, &v.deferred[0], sizeof d) != 0) {
            differ++;
        }
    }
    printf("%ld quads attached: %ld differ\n", quads, differ);
    return differ != 0;
}
"""


def packets(tmp):
    return hostbuild.build(tmp, ["tools/src/particle_cuts_test.c", STANDINS]
                           + UNITS, name="particle_cuts_test")


def attach(tmp):
    src = read(SRC)
    gen = Path(tmp) / "particle_attach_gen.c"
    word = src.index("typedef uint32_t __attribute__((may_alias)) u32_word;")
    gen.write_text(
        ATTACH + func(src, "depth_of_gs_z") + func(src, "sprite_depth")
        + read(hostbuild.ROOT / "tools/src/particle_attach_old.inc")
        + src[word:src.index("static void attach_direct_data(", word)]
        + func(src, "attach_direct_data") + ATTACH_MAIN,
        encoding="utf-8", newline="\n")
    return hostbuild.build(tmp, [str(gen)], name="particle_attach_test")


def run(build):
    with tempfile.TemporaryDirectory() as tmp:
        r = subprocess.run([str(build(tmp))], capture_output=True, text=True,
                           timeout=120)
    print(r.stdout.strip() or r.stderr.strip() or "(no output)")
    return r.returncode


def mutant(m):
    """One edit of acidsys.c's drawing, in a copy the test includes."""
    name, _, before, after = m[:4]
    text = read(hostbuild.ROOT / afx_check.ACIDC)
    if text.count(before) < 1:
        return name, "PATTERN NOT FOUND"
    with tempfile.TemporaryDirectory() as tmp:
        (Path(tmp) / "acidsys.c").write_text(text.replace(before, after, 1),
                                             encoding="utf-8", newline="")
        test = Path(tmp) / "particle_mutant.c"
        test.write_text(read(hostbuild.ROOT
                             / "tools/src/particle_cuts_test.c"),
                        encoding="utf-8", newline="")
        exe = hostbuild.build(tmp, [str(test), STANDINS] + UNITS,
                              name="particle_mutant", quiet=True)
        r = subprocess.run([str(exe)], capture_output=True, text=True,
                           timeout=120)
    return name, "caught" if r.returncode else "SURVIVED"


def mutate():
    # The edits of the lanes and the loop's body. What stands round them, as
    # which views see a group, is afx_check.py's to catch, and re-far-eq too:
    # it takes a depth that is the clip's to the bit.
    src = read(hostbuild.ROOT / afx_check.ACIDC)
    parts = (src[src.index("static uint32_t acid_byte("):
                 src.index("void acid_system_render_effects(")]
             + src[src.index("const AcidParticle *pa = "):
                   src.index("p += 20 * sizeof *w;")]
             + src[src.index("int32_t old = (int16_t)p->Life;"):
                   src.index("s->UpdateTime = bGetTickerDifference(")])
    todo = [m for m in afx_check.MUTATIONS
            if m[0].startswith(("re-", "dt-")) and m[0] != "re-far-eq"
            and m[2] in parts]
    with ThreadPoolExecutor(6) as pool:
        done = list(pool.map(mutant, todo))
    for name, what in done:
        if what != "caught":
            print("  %-18s %s" % (name, what))
    print("%d edits, %d caught" % (len(done),
                                   sum(w == "caught" for _, w in done)))
    return all(w == "caught" for _, w in done)


def main():
    if "--mutate" in sys.argv[1:]:
        sys.exit(0 if mutate() else 1)
    with ThreadPoolExecutor() as pool:
        codes = list(pool.map(run, (packets, attach)))
    sys.exit(1 if any(codes) else 0)


if __name__ == "__main__":
    main()
