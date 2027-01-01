"""Ephemeris -- the harmony check: scores composed over many seeds, and how much of them grates.

    python Tools/harmonycheck.py [--exe path/to/eph_render.exe] [--only STYLE] [--seeds N] [--worst N] [--jobs N]

What the user heard as friction (23.12.2026) was measured on scores before it was cured, and stays measured: for every
style below the render tool composes SEEDS pieces and writes their MIDI, no audio. Of every piece this script takes the
share of its time in which two pitched notes stand a minor second, a major seventh or a minor ninth apart (within a part
or between two; frames of a twelfth of a beat), and the share of the note time outside the best seven-note minor scale of
every sixteen bars. The median over the seeds and the worst seed have to stay under the style's limits; the limits lie
over what was measured when they were set, so they catch a relapse, not a taste.

Since 28.12.2026 also whether the voices belong together, which the shares above never saw: how much of the time the bass's
note is one of the chord held over it (LEAST_FIT, the mean over the seeds), and how much of the time two notes under G#3 stand
one or two semitones apart, the bass's octave partial counted as a note (MOST_LOW). In 1408 trance kits the bass is in the
chord 93 % of the time and 1.2 % is low seconds; in psytrance kits 2.1 %.

Since 29.12.2026 three more, because the user still heard voices that did not belong together while all of the above passed: the
chords had gone down an octave as close as they were, and a third under E3 only beats (MOST_THIRDS; in 191 trance arrangements
14 % of the time, a tenth of them over 33); how many notes sound at once between C3 and B3 (MOST_CROWD; there 0.9, a tenth over
1.8); and the lines against each other: seconds, sevenths and tritones while two sound (MOST_APART; there 17 %, a tenth over
32), and notes outside the chord that are long or on the beat and do not go into it by step (MOST_LOOSE; there 12 %).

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
    # it -- Rack.cpp, fitted -- and seed 8 holds that for 80 bars, 4.1 %. The median is 0.8.)
    ("Doom", ["--minutes", "12", "--score-only", "--set", "compose.style=Doom"], 1.5, 4.5, 2.5),
    ("Melodic", ["--minutes", "12", "--score-only", "--set", "compose.style=Melodic"], 1.5, 4, 2.5),
    ("Modern", ["--minutes", "12", "--score-only", "--set", "compose.style=Modern"], 1.5, 3, 1.5),
    ("Drift", ["--minutes", "12", "--score-only", "--set", "compose.style=Drift"], 1.5, 3, 1.5),
    # Other keys and modes (01.01.2027: until then every check began in A Aeolian, and in D the thirds lay too low).
    ("Modern in D", ["--score-only", "--set", "compose.style=Modern; compose.scale=Phrygian; compose.key=D"], 1.5, 3, 1.5),
    ("Melodic in F", ["--score-only", "--set", "compose.style=Melodic; compose.scale=Harmonic Minor; compose.key=F"], 1.5, 4, 2.5),
]
# The bass: the first group of parts of which the score has one. And the limits of the two shares, in per cent.
BASS = [("drone",), ("row1",)]
# (The first row is a sequence that runs through the scale under a held drone, a sixteenth a note: its passing tones make the
# low seconds. What is held over the drone makes none.)
LEAST_FIT, MOST_LOW = 78, 12
# The lines against each other, the thirds in the depth, the notes at once from C3 to B3, the loose notes (the mean over the seeds).
MOST_APART, MOST_THIRDS, MOST_CROWD, MOST_LOOSE = 25, 25, 2.4, 15
APART = (1, 2, 6, 10, 11, 13, 14)   # semitones between two lines
# Parts without a pitch that counts.
UNPITCHED = {"kick", "ghost", "perc", "drums", "fx", "sfx", "texture", "vocal", "field", "atmo"} | {
    "perc%d" % i for i in range(1, 17)}
FRAMES = 12                   # a beat
HARSH = (1, 11, 13)           # semitones: minor second, major seventh, minor ninth
LOW_TOP = 56                  # G#3: under it a second beats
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


def together(parts, rolls):
    """(share of the time the bass's note is in the chord held over it, or None; share of the time with a low second)."""
    import numpy as np
    group = next((g for g in BASS if any(k in parts for k in g)), ())
    frames = next(iter(rolls.values())).shape[0]
    bass = np.zeros((frames, 128), bool)
    for k in group:
        if k in rolls:
            bass |= rolls[k]
    low = bass[:, :LOW_TOP].copy()
    low[:, 12:] |= bass[:, :LOW_TOP - 12]   # its octave partial
    for k, m in rolls.items():
        if k not in group:
            low |= m[:, :LOW_TOP]
    seconds = (low[:, :-1] & low[:, 1:]).any(1) | (low[:, :-2] & low[:, 2:]).any(1)
    sounding = np.zeros(frames, bool)
    for m in rolls.values():
        sounding |= m.any(1)
    chord = np.zeros((frames, 12), bool)
    for k, v in parts.items():
        if k in group:
            continue
        for on, off, pitch in v:
            if off - on >= 0.9:
                chord[int(round(on * FRAMES)):int(round(off * FRAMES)), pitch % 12] = True
    last, age, there, inside = -1, 0, 0, 0
    lowest = np.where(bass.any(1), bass.argmax(1), -1)
    for f in range(frames):
        if lowest[f] >= 0:
            last, age = int(lowest[f]), 0
        else:
            age += 1
        if last >= 0 and age <= FRAMES and chord[f].sum() >= 2:
            there += 1
            inside += bool(chord[f, last % 12])
    return (inside / there if there >= 4 * FRAMES else None), float(seconds.sum()) / max(1, int(sounding.sum()))


def melodic(parts):
    """The parts that carry a line: neither chords, nor long notes, nor the bass."""
    lines = {}
    for k, v in parts.items():
        onsets = len({round(on * 4) for on, _, _ in v})
        lengths = sorted(off - on for on, off, _ in v)
        pitches = sorted(p for _, _, p in v)
        if len(v) >= 16 and len(v) < 2.2 * onsets and lengths[len(v) // 2] < 3.5 and pitches[len(v) // 2] >= 50:
            lines[k] = sorted(v)
    return lines


def apart(parts, rolls):
    """(share of the time two lines sound at once in which they stand a second, a seventh or a tritone apart, or None; share of
    the lines' time on notes outside the chord held, long or on the beat, and not left by step into it, or None)."""
    import numpy as np
    lines = melodic(parts)
    frames = next(iter(rolls.values())).shape[0]
    names, both, clash = sorted(lines), 0, 0
    for i, a in enumerate(names):
        for b in names[i + 1:]:
            at = rolls[a].any(1) & rolls[b].any(1)
            h = np.zeros(frames, bool)
            for d in APART:
                h |= (rolls[a][:, :-d] & rolls[b][:, d:]).any(1) | (rolls[b][:, :-d] & rolls[a][:, d:]).any(1)
            both += int(at.sum())
            clash += int(h.sum())
    chord = np.zeros((frames, 12), bool)
    for k, v in parts.items():
        if k not in lines:
            for on, off, pitch in v:
                if off - on >= 0.4 and pitch >= 45:
                    chord[int(round(on * FRAMES)):int(round(off * FRAMES)), pitch % 12] = True
    held = chord.sum(1) >= 3
    time = loose = 0.0
    for v in lines.values():
        for i, (on, off, pitch) in enumerate(v):
            f = min(int(round(on * FRAMES)) + 1, frames - 1)
            if not held[f]:
                continue
            later = [n for n in v[i + 1:i + 4] if n[0] > on + 0.02]
            length = min(off - on, 4.0, max(later[0][0] - on, 0.1) if later else 4.0)
            time += length
            if chord[f, pitch % 12] or (length < 0.9 and abs(on - round(on)) > 0.1):
                continue
            step = later and 0 < abs(later[0][2] - pitch) <= 2 and later[0][0] - off < 1
            if not (step and chord[min(int(round(later[0][0] * FRAMES)) + 1, frames - 1), later[0][2] % 12]):
                loose += length
    return clash / both if both >= 16 * FRAMES else None, loose / time if time >= 16 else None


def crowded(rolls):
    """(share of the sounding time with a third whose lower note lies under E3, where it is roughest; the notes that sound at once
    between C3 and B3, the mean over that time)."""
    import numpy as np
    every = np.zeros_like(next(iter(rolls.values())))
    for m in rolls.values():
        every |= m
    sounding = every.any(1)
    thirds = np.zeros(len(every), bool)
    for d in (3, 4):
        thirds |= (every[:, :52] & every[:, d:52 + d]).any(1)
    return float(thirds.sum()) / max(1, int(sounding.sum())), float(every[sounding, 48:60].sum(1).mean()) if sounding.any() else 0.0


def measure(path):
    """(share of the time that grates, share of the notes off the scale, {pair of parts: its share}, the bass's share in the
    chord, the share of low seconds, then what apart() and crowded() tell) of a score."""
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
    return (float(bad.mean()), off / max(total, 1e-9), pairs) + together(parts, rolls) + apart(parts, rolls) + crowded(rolls)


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
            fits = [100 * r[3] for _, r in rs if r[3] is not None]
            lows = [100 * r[4] for _, r in rs]
            fit, low = (np.mean(fits) if fits else 100.0), np.mean(lows)
            apart_ = fit < LEAST_FIT or low > MOST_LOW
            broken += apart_ and ok
            print("%s %-14s the bass in the chord %.0f %% of the time (at least %g), low seconds %.1f %% (at most %g)" % (
                " FAIL " if apart_ else "  ok  ", "", fit, LEAST_FIT, low, MOST_LOW))
            lines = [100 * r[5] for _, r in rs if r[5] is not None]
            loose = [100 * r[6] for _, r in rs if r[6] is not None]
            line, free = np.mean(lines) if lines else 0.0, np.mean(loose) if loose else 0.0
            third, crowd = 100 * np.mean([r[7] for _, r in rs]), np.mean([r[8] for _, r in rs])
            muddy = line > MOST_APART or third > MOST_THIRDS or crowd > MOST_CROWD or free > MOST_LOOSE
            broken += muddy and ok and not apart_
            print("%s %-14s thirds under E3 %.0f %% (at most %g), %.1f notes in C3-B3 (%g); lines apart %.0f %% (%g), loose notes %.1f %% (%g)" % (
                " FAIL " if muddy else "  ok  ", "", third, MOST_THIRDS, crowd, MOST_CROWD, line, MOST_APART, free, MOST_LOOSE))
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
