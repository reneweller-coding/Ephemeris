"""Ephemeris -- the harmony check: scores composed over many seeds, and how much of them grates.

    python Tools/harmonycheck.py [--exe path/to/eph_render.exe] [--only STYLE] [--seeds N] [--worst N] [--jobs N]

What the user heard as friction (23.12.2026) was measured on scores before it was cured, and stays measured: for every
style below the render tool composes SEEDS pieces and writes their MIDI, no audio. Of every piece this script takes the
share of its time in which two pitched notes stand a minor second, a major seventh or a minor ninth apart (within a part
or between two; frames of a twelfth of a beat), and the share of the note time outside the best seven-note minor scale of
every sixteen bars. The median over the seeds and the worst seed have to stay under the style's limits; the limits lie
over what was measured when they were set, so they catch a relapse, not a taste.

The ctest "harmonycheck" (labels sound, slow; cmake/Family.cmake, family_harmonycheck) runs it with the build's
eph_render. Without numpy it exits 77, which ctest reports as skipped.
"""
import argparse
import collections
import concurrent.futures
import os
import shutil
import struct
import subprocess
import sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
RENDER = "eph_render"
RUN_DIR = ROOT   # where the render tool runs (its data)
SEEDS = 12
# The styles: a name, the render tool's arguments, and the limits in per cent: the grating time's median and its worst
# seed, the median share of the notes off the scale.
STYLES = [
    ("Cosmic", ["--minutes", "12", "--score-only", "--set", "compose.style=Cosmic"], 1.5, 3.5, 1.5),
    # (Doom's worst seed 4.5, until 28.12.2026 4: its drone stays on the tonic while the bass stands on bII, as the style means
    # it -- Rack.cpp, ledTo -- and seed 8 holds that for 80 bars, 4.1 %. The median is 0.8.)
    ("Doom", ["--minutes", "12", "--score-only", "--set", "compose.style=Doom"], 1.5, 4.5, 2.5),
    ("Melodic", ["--minutes", "12", "--score-only", "--set", "compose.style=Melodic"], 1.5, 4, 2.5),
    ("Modern", ["--minutes", "12", "--score-only", "--set", "compose.style=Modern"], 1.5, 3, 1.5),
    ("Drift", ["--minutes", "12", "--score-only", "--set", "compose.style=Drift"], 1.5, 3, 1.5),
]
# Parts without a pitch that counts.
UNPITCHED = {"kick", "ghost", "perc", "drums", "fx", "sfx", "texture", "vocal", "field", "atmo"} | {
    "perc%d" % i for i in range(1, 17)}
FRAMES = 12                   # a beat
HARSH = (1, 11, 13)           # semitones: minor second, major seventh, minor ninth
MINORS = ((0, 2, 3, 5, 7, 8, 10), (0, 2, 3, 5, 7, 8, 11), (0, 2, 3, 5, 7, 9, 11))   # natural, harmonic, melodic


def varlen(d, i):
    """A variable-length number of a MIDI file at d[i:]: the number and the index after it."""
    v = 0
    while True:
        b = d[i]
        i += 1
        v = (v << 7) | (b & 0x7F)
        if not b & 0x80:
            return v, i


def read_midi(path):
    """The notes of a Standard MIDI File, {track name in lower case: [(on, off, pitch)]}, in beats."""
    with open(path, "rb") as f:
        d = f.read()
    count, division = struct.unpack(">HH", d[10:14])
    i, tracks = 14, {}
    for _ in range(count):
        j = i + 8
        end = j + struct.unpack(">I", d[i + 4:i + 8])[0]
        t, status, name, notes, held = 0, 0, "", [], {}
        while j < end:
            dt, j = varlen(d, j)
            t += dt
            if d[j] in (0xFF, 0xF0, 0xF7):
                meta = d[j + 1] if d[j] == 0xFF else -1
                n, k = varlen(d, j + (2 if meta >= 0 else 1))
                j = k + n
                if meta == 3:
                    name = d[k:j].decode("latin1").lower()
                continue
            if d[j] & 0x80:
                status = d[j]
                j += 1
            kind = status & 0xF0
            if kind in (0xC0, 0xD0):
                j += 1
                continue
            pitch, velocity = d[j], d[j + 1]
            j += 2
            if kind == 0x90 and velocity > 0:
                held.setdefault(pitch, []).append(t)
            elif kind in (0x80, 0x90) and held.get(pitch):
                notes.append((held[pitch].pop(0) / division, t / division, pitch))
        if notes:
            tracks.setdefault(name, []).extend(notes)
        i = end
    return tracks


def measure(path):
    """(share of the time that grates, share of the notes off the scale, {pair of parts: its share}) of a score."""
    import numpy as np
    parts = {k: v for k, v in read_midi(path).items() if k not in UNPITCHED}
    if not parts:
        return None
    end = max(n[1] for v in parts.values() for n in v)
    frames = int(end * FRAMES) + 2
    rolls = {}
    for k, v in parts.items():
        m = np.zeros((frames, 128), bool)
        for on, off, pitch in v:
            a = int(round(on * FRAMES))
            m[a:max(a + 1, int(round(off * FRAMES))), pitch] = True
        rolls[k] = m
    names, bad, pairs = sorted(rolls), np.zeros(frames, bool), {}
    for i, a in enumerate(names):
        for b in names[i:]:
            h = np.zeros(frames, bool)
            for d in HARSH:
                h |= (rolls[a][:, :-d] & rolls[b][:, d:]).any(1) | (rolls[b][:, :-d] & rolls[a][:, d:]).any(1)
            pairs[(a, b)] = float(h.mean())
            bad |= h
    scales = [[(r + x) % 12 for x in s] for r in range(12) for s in MINORS]
    off = total = 0.0
    notes = [n for v in parts.values() for n in v]
    for start in np.arange(0, end, 64):
        held = np.zeros(12)
        for on, of, pitch in notes:
            held[pitch % 12] += min(4.0, max(0.0, min(of, start + 64) - max(on, start)))
        off += held.sum() - max(held[s].sum() for s in scales)
        total += held.sum()
    return float(bad.mean()), off / max(total, 1e-9), pairs


def compose(exe, work, style, args, seed):
    """Composes one score and measures it."""
    midi = os.path.join(work, "%s_%d.mid" % (style.replace(" ", ""), seed))
    p = subprocess.run([exe, "--seed", str(seed)] + args + ["--midi", midi], cwd=RUN_DIR, stdin=subprocess.DEVNULL,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
    if p.returncode != 0 or not os.path.exists(midi):
        raise RuntimeError("%s, seed %d: no score (%d)\n%s" % (style, seed, p.returncode, p.stdout[-1000:]))
    r = measure(midi)
    os.remove(midi)
    return r


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--exe", default=os.path.join(ROOT, "build", "msvc", "Tools", "render", "Release", RENDER + ".exe"))
    ap.add_argument("--work", default=os.path.join(ROOT, "work", "harmonycheck"))
    ap.add_argument("--only", action="append", help="this style only (repeatable)")
    ap.add_argument("--seeds", type=int, default=SEEDS)
    ap.add_argument("--worst", type=int, default=0, help="name the worst seeds of every style")
    ap.add_argument("--jobs", type=int, default=max(1, min(4, (os.cpu_count() or 2) // 2)))
    a = ap.parse_args()
    a.exe = os.path.abspath(a.exe)
    a.work = os.path.abspath(a.work)
    try:
        import numpy as np
    except ImportError:
        print("harmonycheck: needs numpy -- skipped")
        return 77
    if not os.path.exists(a.exe):
        print("harmonycheck: no %s" % a.exe)
        return 2
    shutil.rmtree(a.work, ignore_errors=True)
    os.makedirs(a.work)
    broken = 0
    with concurrent.futures.ThreadPoolExecutor(a.jobs) as pool:
        for style, args, median, worst, off in STYLES:
            if a.only and style not in a.only:
                continue
            rs = list(pool.map(lambda s: compose(a.exe, a.work, style, args, s), range(1, a.seeds + 1)))
            rs = [(s + 1, r) for s, r in enumerate(rs) if r]
            harsh = [100 * r[0] for _, r in rs]
            wide = [100 * r[1] for _, r in rs]
            ok = np.median(harsh) <= median and max(harsh) <= worst and np.median(wide) <= off
            broken += not ok
            print("%s %-14s grating %.1f %% of the time (limit %g), the worst seed %.1f (%g); off the scale %.2f %% (%g)" % (
                "  ok  " if ok else " FAIL ", style, np.median(harsh), median, max(harsh), worst, np.median(wide), off))
            pairs = collections.Counter()
            for _, r in rs:
                pairs.update(r[2])
            top = ["%s/%s %.1f %%" % (p[0], p[1], 100 * v / len(rs)) for p, v in pairs.most_common(4) if v > 0.001 * len(rs)]
            if top:
                print("       most between " + ", ".join(top))
            for s, r in sorted(rs, key=lambda x: -x[1][0])[:a.worst]:
                print("       seed %d: %.1f %%" % (s, 100 * r[0]))
    print("harmonycheck: %s" % ("%d styles over their limits" % broken if broken else "every style inside its limits"))
    return 1 if broken else 0


if __name__ == "__main__":
    sys.exit(main())
