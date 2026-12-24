#!/usr/bin/env python3
"""Composes the scores of many seeds and measures whether their melodies are made like the ones people remember.

A melody is remembered by what comes back in it, sung by what stays within reach. Four numbers say so, each the mean over
the phrases of a piece (eight bars, four for a line that loops), then the median over the seeds:

  comes back   the share of the half bars whose figure, transposed or not, was heard before in the phrase
  range        the semitones between the lowest and the highest note of a phrase
  leaps        the share of the intervals of a fourth and more
  steps        the share of the intervals of a semitone or a whole tone

The bounds are around what transcriptions of real pieces measure (24.12.2026: 471 trance melodies, 288 lead and 92 acid
lines of psytrance packs, 85 pieces of Jarre and Vangelis; their medians stand beside the bounds). Only those numbers are
kept, no note of any piece. What a seed's melody is worth is for the ears; this only says when a change breaks the kind.

usage: python Tools/melodycheck.py [--exe RENDER] [--only STYLE] [--seeds N] [--each] [--jobs N]
exit:  0 inside the bounds, 1 a line outside them, 2 no render tool, 77 no numpy
"""
import argparse
import concurrent.futures
import os
import shutil
import subprocess
import sys

import harmonycheck

SEEDS = 12
# A line: its name, the harmony check's style it is composed with, its parts in the order they are looked for, the bars of
# its phrase, and (lowest, highest, the real pieces' median) of: comes back %, range, leaps %, steps %. None: not judged.
LINES = [
    ("Cosmic", "Cosmic", ("lead",), 8, (33, 75, 50), (9, 17, 14), (10, 38, 21), (25, 65, 47)),
    ("Doom", "Doom", ("lead",), 8, (33, 75, 50), (9, 17, 14), (10, 38, 21), (25, 65, 47)),
    ("Melodic", "Melodic", ("lead",), 8, (33, 75, 50), (9, 17, 14), (10, 38, 21), (25, 65, 47)),
    ("Modern", "Modern", ("lead",), 8, (33, 75, 50), (9, 17, 14), (10, 38, 21), (25, 65, 47)),
    ("Drift", "Drift", ("lead",), 8, (33, 75, 50), (9, 17, 14), (10, 38, 21), (25, 65, 47)),
]
NAMES = ("comes back %", "range", "leaps %", "steps %")


def line_of(notes):
    """The highest voice of a part: [(sixteenth, pitch)]."""
    top = {}
    for on, _, pitch in notes:
        k = round(on * 4)
        top[k] = max(top.get(k, 0), pitch)
    return sorted(top.items())


def phrase(w, start, bars):
    """The four numbers of a phrase."""
    halves, seen, back = [[] for _ in range(2 * bars)], set(), 0
    for at, pitch in w:
        halves[(at - start) // 8].append(((at - start) % 8, pitch))
    halves = [h for h in halves if h]
    for h in halves:
        shape = tuple((at, pitch - h[0][1]) for at, pitch in h)
        back += shape in seen
        seen.add(shape)
    pitches = [p for _, p in w]
    moves = [abs(b - a) for a, b in zip(pitches, pitches[1:])]
    return (100.0 * back / len(halves), max(pitches) - min(pitches), 100.0 * sum(m >= 5 for m in moves) / len(moves),
            100.0 * sum(1 <= m <= 2 for m in moves) / len(moves))


def measure(path, parts, bars):
    """The numbers of a score's line, the mean over its phrases; None without a line."""
    tracks = harmonycheck.read_midi(path)
    notes = next((tracks[p] for p in parts if len(tracks.get(p, [])) >= 16), None)
    if notes is None:
        return None
    line = line_of(notes)
    found, start = [], line[0][0] // 16 * 16
    while start <= line[-1][0]:
        w = [n for n in line if start <= n[0] < start + 16 * bars]
        full = len({(at - start) // 16 for at, _ in w}) >= 0.75 * bars
        if full and len(w) >= max(bars, 4) and len({p for _, p in w}) >= 3:
            found.append(phrase(w, start, bars))
        start += 16 * bars
    return tuple(sum(f[k] for f in found) / len(found) for k in range(4)) if found else None


def compose(exe, work, line, args, seed):
    """Composes one score and measures the lines asked of it."""
    midi = os.path.join(work, "%s_%d.mid" % (line[0].replace(" ", ""), seed))
    p = subprocess.run([exe, "--seed", str(seed)] + args + ["--midi", midi], cwd=harmonycheck.RUN_DIR,
                       stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                       errors="replace")
    if p.returncode != 0 or not os.path.exists(midi):
        raise RuntimeError("%s, seed %d: no score (%d)\n%s" % (line[0], seed, p.returncode, p.stdout[-1000:]))
    r = measure(midi, line[2], line[3])
    os.remove(midi)
    return r


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--exe", default=os.path.join(harmonycheck.ROOT, "build", "msvc", "Tools", "render", "Release",
                                                  harmonycheck.RENDER + ".exe"))
    ap.add_argument("--work", default=os.path.join(harmonycheck.ROOT, "work", "melodycheck"))
    ap.add_argument("--only", action="append", help="this line only (repeatable)")
    ap.add_argument("--seeds", type=int, default=SEEDS)
    ap.add_argument("--each", action="store_true", help="print every seed's numbers")
    ap.add_argument("--jobs", type=int, default=max(1, min(4, (os.cpu_count() or 2) // 2)))
    a = ap.parse_args()
    a.exe, a.work = os.path.abspath(a.exe), os.path.abspath(a.work)
    try:
        import numpy as np
    except ImportError:
        print("melodycheck: needs numpy -- skipped")
        return 77
    if not os.path.exists(a.exe):
        print("melodycheck: no %s" % a.exe)
        return 2
    shutil.rmtree(a.work, ignore_errors=True)
    os.makedirs(a.work)
    styles = {s[0]: s[1] for s in harmonycheck.STYLES}
    broken = 0
    with concurrent.futures.ThreadPoolExecutor(a.jobs) as pool:
        for line in LINES:
            if a.only and line[0] not in a.only:
                continue
            rs = list(pool.map(lambda s: compose(a.exe, a.work, line, styles[line[1]], s), range(1, a.seeds + 1)))
            rs = [(s + 1, r) for s, r in enumerate(rs) if r]
            said, bad = [], len(rs) < a.seeds / 4   # (a lead in one piece of three is Doom)
            for k, bounds in enumerate(line[4:]):
                v = float(np.median([r[k] for _, r in rs])) if rs else 0.0
                out = bounds is not None and not bounds[0] <= v <= bounds[1]
                bad |= out
                said.append("%s %.0f%s" % (NAMES[k], v, "" if bounds is None else
                                           "%s (%g..%g, real %g)" % (" !" if out else "", *bounds)))
            broken += bad
            print("%s %-12s %s; %d seeds" % (" FAIL " if bad else "  ok  ", line[0], ", ".join(said), len(rs)))
            for s, r in rs if a.each else []:
                print("       seed %d: %s" % (s, ", ".join("%s %.0f" % (NAMES[k], r[k]) for k in range(4))))
    print("melodycheck: %s" % ("%d lines outside their bounds" % broken if broken else "every line inside its bounds"))
    return 1 if broken else 0


if __name__ == "__main__":
    sys.exit(main())
