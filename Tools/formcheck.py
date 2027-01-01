#!/usr/bin/env python3
"""Composes the scores of many seeds and measures their form: what comes back, what is new, how long nothing changes.

A generator fails at the form in two ways that no single bar shows: it repeats itself to the letter, or nothing ever comes
back. Ours failed at a third (25.12.2026): the same rows played on for 80 to 160 bars, and the harmony stood still, while
the recordings of the reference change what sounds every 25 to 60 seconds, and in half of 172 transcribed pieces of the
school's neighbours the longest stretch with the same voices is 24 bars or less (medians; only the numbers are kept). The
bounds stand around those numbers, and wide enough for a taste:

- roots: root changes per bar, over the bars whose neighbour plays as well (the neighbours 0.24 to 0.50; the reference's
  chords last 2.3 to 5.2 bars, but Cosmic's recordings change theirs 0.85 times a minute, 0.03 a bar);
- NAME new: the share of the voice's four-bar phrases that are not one heard before (the neighbours: melody 59 to 83 %,
  runs 41 to 73 %, bass 33 to 54 %);
- still: the longest stretch of bars in which no voice comes or goes.

Since 01.01.2027 Doom's and Drift's roots may move as seldom as Cosmic's: recordings of Martin Stuertzer change theirs 0.2
times a minute, and their bass stands on one root for nine tenths of the time. And Drift, whose two rows nothing can relieve at
the peak, may stand still for 56 bars, twice the 26 or so after which the recordings change on average.

usage: python Tools/formcheck.py [--exe RENDER] [--only STYLE] [--seeds N] [--each] [--jobs N]
exit:  0 every median inside its bounds, 1 one outside, 2 no render tool, 77 no numpy (the harmony check's)
"""
import argparse
import collections
import concurrent.futures
import os
import shutil
import sys

import harmonycheck
import varietycheck

SEEDS = 12
# The bounds of the medians: per style its measures (see above), each with the lowest and the highest value. A voice is a
# piece of its track's name.
BOUNDS = {
    "Cosmic": {"roots": (0.02, 0.4), "row2 new": (20, 92), "lead new": (30, 90), "still": (12, 64)},
    "Doom": {"roots": (0.02, 0.4), "row2 new": (20, 92), "lead new": (30, 90), "still": (12, 64)},
    "Melodic": {"roots": (0.12, 0.5), "row2 new": (20, 92), "lead new": (30, 90), "still": (12, 68)},
    "Modern": {"roots": (0.12, 0.5), "row2 new": (20, 92), "lead new": (30, 90), "still": (12, 60)},
    "Drift": {"roots": (0.02, 0.45), "still": (12, 56)},
}
LOW = ("row1", "drone")   # the voices whose lowest is the root
UNIT = 4                # bars of a phrase
BLOCK = 4               # bars in which a voice counts as playing when it plays in two of them
SAME = 0.75             # two phrases are one from this share of common notes on


def by_bar(notes):
    """The notes of a voice by bar: {bar: [(sixteenth, pitch)]}."""
    bars = collections.defaultdict(list)
    for on, _, pitch in notes:
        k = round(on * 4)
        bars[k // 16].append((k % 16, pitch))
    return bars


def figure(bars, start):
    """A phrase as a set: its onsets and the upper note of each, counted from the first (so a moved one is the same)."""
    out, first = set(), None
    for i in range(UNIT):
        top = {}
        for k, pitch in bars.get(start + i, ()):
            top[k] = max(top.get(k, 0), pitch)
        for k in sorted(top):
            first = top[k] if first is None else first
            out.add((16 * i + k, top[k] - first))
    return out


def passages(notes):
    """A voice's notes, cut at its rests of two bars and more."""
    out = []
    for n in sorted(notes):
        if out and n[0] - out[-1][-1][0] < 8.5:
            out[-1].append(n)
        else:
            out.append([n])
    return out


def new_share(notes):
    """The share of a voice's phrases that are not like one before, in per cent; None under six phrases.

    The phrases are counted from the bar in which the voice comes in after a rest (a pickup belongs to the bar after
    it). Until 29.12.2026 they were counted from the piece's first bar; but the sections here begin on any bar, and a
    tune that came back at another place of that grid was cut elsewhere and taken for a new one.
    """
    phrases = []
    for p in passages(notes):
        bars = by_bar(p)
        first = min(bars) + (1 if p[0][0] % 4 > 2.5 and len(bars) > 1 else 0)
        phrases += [f for f in (figure(bars, s) for s in range(first, max(bars) + 1, UNIT)) if len(f) > 1]
    if len(phrases) < 6:
        return None
    new = sum(not any(2 * len(f & g) >= SAME * (len(f) + len(g)) for g in phrases[:i]) for i, f in enumerate(phrases))
    return 100.0 * new / len(phrases)


def roots(tracks, total):
    """The pitch class the lowest voice stands on in every bar (None: it rests)."""
    held = [collections.Counter() for _ in range(total)]
    for name, notes in tracks.items():
        if any(k in name for k in LOW):
            for on, off, pitch in notes:
                held[min(total - 1, int(on // 4))][pitch % 12] += off - on + 0.05
    return [c.most_common(1)[0][0] if c else None for c in held]


def changes(root):
    """The root changes per bar over a list of bars, None where too few are known."""
    pairs = [(a, b) for a, b in zip(root, root[1:]) if a is not None and b is not None]
    return sum(a != b for a, b in pairs) / len(pairs) if len(pairs) >= 4 else None


def measure(tracks, wanted):
    """The measures of one score that @p wanted names."""
    tracks = {k: v for k, v in tracks.items() if v}
    total = max(1, int(max(off for v in tracks.values() for _, off, _ in v) // 4) + 1)
    root, out = roots(tracks, total), {}
    if "opening" in wanted:
        out["opening"] = changes(root[:max(8, total // 8)])
    if "later" in wanted:
        out["later"] = changes(root[total // 2:])
    if "bass" in wanted:
        low = max((v for k, v in tracks.items() if "bass" in k), key=len, default=[])
        rhythms = collections.Counter(frozenset(k for k, _ in v) for v in by_bar(low).values())
        out["bass"] = 100.0 * rhythms.most_common(1)[0][1] / sum(rhythms.values()) if rhythms else None
    if "roots" in wanted:
        out["roots"] = changes(root)
    if "still" in wanted:
        voices = {k: by_bar(v) for k, v in tracks.items()}
        blocks = [frozenset(k for k, b in voices.items() if sum(s + i in b for i in range(BLOCK)) >= 2)
                  for s in range(0, total, BLOCK)]
        run = best = 1
        for a, b in zip(blocks, blocks[1:]):
            run = run + 1 if a == b else 1
            best = max(best, run)
        out["still"] = BLOCK * best
    for name in wanted:
        if name.endswith(" new"):
            voice = max((v for k, v in tracks.items() if name[:-4] in k), key=len, default=[])
            out[name] = new_share(voice) if voice else None
    return out


def main():
    ap = argparse.ArgumentParser(description="The form check: what comes back in the scores of many seeds, and what is new.")
    ap.add_argument("--exe", default=os.path.join(harmonycheck.ROOT, "build/msvc/Tools/render/Release",
                                                  harmonycheck.RENDER + ".exe"))
    ap.add_argument("--work", default=os.path.join(harmonycheck.ROOT, "build", "formcheck"))
    ap.add_argument("--only", action="append", help="this style only (repeatable)")
    ap.add_argument("--seeds", type=int, default=SEEDS)
    ap.add_argument("--each", action="store_true", help="print every seed's measures")
    ap.add_argument("--jobs", type=int, default=max(1, min(4, (os.cpu_count() or 2) // 2)))
    a = ap.parse_args()
    a.exe, a.work = os.path.abspath(a.exe), os.path.abspath(a.work)
    if not os.path.exists(a.exe):
        print("formcheck: no %s" % a.exe)
        return 2
    shutil.rmtree(a.work, ignore_errors=True)
    os.makedirs(a.work)
    arguments = {s[0]: s[1] for s in harmonycheck.STYLES}
    broken = 0
    with concurrent.futures.ThreadPoolExecutor(a.jobs) as pool:
        for style, bounds in BOUNDS.items():
            if a.only and style not in a.only:
                continue
            found = list(pool.map(lambda s: measure(varietycheck.compose(a.exe, a.work, style, arguments[style], s), bounds),
                                  range(1, a.seeds + 1)))
            for name, (low, high) in bounds.items():
                values = sorted(f[name] for f in found if f.get(name) is not None)
                if len(values) < 3:
                    print("  --   %-12s %-10s in %d pieces only" % (style, name, len(values)))
                    continue
                middle = values[len(values) // 2]
                bad = not low <= middle <= high
                broken += bad
                print("%s %-12s %-10s %6.2f (%g .. %g), %d pieces from %.2f to %.2f" %
                      (" FAIL " if bad else "  ok  ", style, name, middle, low, high, len(values), values[0], values[-1]))
                if a.each:
                    print("       " + " ".join("%.2f" % v for v in values))
    print("formcheck: %s" % ("%d measures outside" % broken if broken else "every form inside its bounds"))
    return 1 if broken else 0


if __name__ == "__main__":
    sys.exit(main())
