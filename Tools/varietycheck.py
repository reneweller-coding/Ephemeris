#!/usr/bin/env python3
"""Composes the scores of many seeds and counts how many different rhythms their voices have between them.

What every track shares is the style; what else they share is a fault, and one nobody hears in a single track. Three times
in December 2026 it was found by counting only: all first tracks of a psytrance set rolled the same bass, all trance tracks
beat the same conga, nine leads of fourteen had the same rhythm. So for every voice: the bar (sixteen steps) it plays most
often in a piece, and how many different ones the seeds have. Beside the bound stands what real ones measure (fifty drum
kits and some 1300 bass lines of trance and psytrance packs, 24.12.2026; only the counts are kept).

usage: python Tools/varietycheck.py [--exe RENDER] [--only VOICE] [--seeds N] [--each] [--jobs N]
exit:  0 enough of them, 1 a voice with too few, 2 no render tool, 77 no numpy (the harmony check's)
"""
import argparse
import collections
import concurrent.futures
import os
import shutil
import subprocess
import sys

import harmonycheck

SEEDS = 12
# A voice: its name, the harmony check's style it is composed with, a piece of its track's name, its pitches (None: all),
# the fewest different rhythms of the twelve seeds, and what twelve real ones have (None: not measured).
VOICES = [
    ("row 1", "Cosmic", "row1", None, 6, None),
    ("row 2", "Cosmic", "row2", None, 6, None),
    ("lead", "Cosmic", "lead", None, 5, None),
    ("row 1", "Melodic", "row1", None, 6, None),
    ("row 2", "Melodic", "row2", None, 6, None),
    ("lead", "Melodic", "lead", None, 5, None),
    ("drums", "Modern", "drums", None, 3, None),
    ("drums", "Melodic", "drums", None, 3, None),
]


def bars_of(notes, pitches):
    """The masks of the bars a voice plays in."""
    bars = collections.defaultdict(int)
    for on, _, pitch in notes:
        if pitches is None or pitch in pitches:
            k = round(on * 4)
            bars[k // 16] |= 1 << (k % 16)
    return list(bars.values())


def compose(exe, work, style, args, seed):
    """Composes one score and reads it."""
    midi = os.path.join(work, "%s_%d.mid" % (style.replace(" ", ""), seed))
    p = subprocess.run([exe, "--seed", str(seed)] + args + ["--midi", midi], cwd=harmonycheck.RUN_DIR,
                       stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                       errors="replace")
    if p.returncode != 0 or not os.path.exists(midi):
        raise RuntimeError("%s, seed %d: no score (%d)\n%s" % (style, seed, p.returncode, p.stdout[-1000:]))
    tracks = harmonycheck.read_midi(midi)
    os.remove(midi)
    return tracks


def main():
    ap = argparse.ArgumentParser(description="Ephemeris -- the variety check: how many different rhythms the voices of many "
                                             "seeds have.")
    ap.add_argument("--exe", default=os.path.join(harmonycheck.ROOT, "build/msvc/Tools/render/Release/eph_render.exe"))
    ap.add_argument("--work", default=os.path.join(harmonycheck.ROOT, "build", "varietycheck"))
    ap.add_argument("--only", action="append", help="this voice only (repeatable)")
    ap.add_argument("--seeds", type=int, default=SEEDS)
    ap.add_argument("--each", action="store_true", help="print every seed's rhythm")
    ap.add_argument("--jobs", type=int, default=max(1, min(4, (os.cpu_count() or 2) // 2)))
    a = ap.parse_args()
    a.exe, a.work = os.path.abspath(a.exe), os.path.abspath(a.work)
    if not os.path.exists(a.exe):
        print("varietycheck: no %s" % a.exe)
        return 2
    shutil.rmtree(a.work, ignore_errors=True)
    os.makedirs(a.work)
    voices = [v for v in VOICES if not a.only or v[0] in a.only]
    styles = {s[0]: s[1] for s in harmonycheck.STYLES}
    broken = 0
    with concurrent.futures.ThreadPoolExecutor(a.jobs) as pool:
        for style in dict.fromkeys(v[1] for v in voices):
            scores = list(pool.map(lambda s: compose(a.exe, a.work, style, styles[style], s), range(1, a.seeds + 1)))
            for name, _, part, pitches, least, real in (v for v in voices if v[1] == style):
                mains = []
                for tracks in scores:
                    bars = [m for k, v in tracks.items() if part in k for m in bars_of(v, pitches)]
                    if len(bars) >= 8:
                        mains.append(collections.Counter(bars).most_common(1)[0][0])
                # A voice that is not in every piece needs fewer: its share of them, and at least two.
                need = max(2, round(least * len(mains) / a.seeds)) if len(mains) > 2 else 0
                bad = len(set(mains)) < need
                broken += bad
                print("%s %-12s %-14s %2d different rhythms in %2d pieces (at least %d%s)" %
                      (" FAIL " if bad else "  ok  ", style, name, len(set(mains)), len(mains), need,
                       "" if real is None else ", real %d in 12" % real))
                for m, n in collections.Counter(mains).most_common() if a.each else []:
                    print("       %s %d" % ("".join("x" if m >> i & 1 else "." for i in range(16)), n))
    print("varietycheck: %s" % ("%d voices too much alike" % broken if broken else "every voice has rhythms of its own"))
    return 1 if broken else 0


if __name__ == "__main__":
    sys.exit(main())
