"""Chooses the presets of a synth by how they sound (Core/src/PresetPicks.inl): the ones unlike all others.

    POOL_FILE=pool.bin POOL_DRAWS=100 POOL_SYNTH=5 <ns>_selftest --only <the pool's test>    (draws of every group; no sound;
                POOL_SYNTH: which bank, in the order the test lists them; Tests/PresetPool.h names the other variables)
    python Tools/preset_select.py choose pool.bin [more pools of the synth]     writes its part of Core/src/PresetPicks.inl
                (a bank of texts, whose pool has a pool.bin.txt: Tools/presets/draws/<bank>.txt, which gen_banks.py reads)
    POOL_FILE=bank.bin POOL_SYNTH=5 <ns>_selftest --only ...      (after a build: the bank as it is)
    python Tools/preset_select.py count bank.bin [other.bin]       how many clearly different sounds a bank holds

What an ear keeps of a sound: the spectrum of one note and of a phrase, early and late, in 36 bands of hearing; how it comes up;
how strongly low, middle and high move at four speeds; how wide each stands. Two sounds are "clearly different" from the
distance on that lies between a saw and a square through the same filter; a struck and a swelling onset, a still pad and one
through a phaser or a tremolo count as much each. The pool's first ten sounds are such plain pairs, the scale is taken from
them, not set by hand.

A draw is out of the question where half its energy lies far over its keys, where it is nearly silent, or where it falls
silent while the key is held (but for the groups that are plucked by name: STRUCK=25,14 before the call). With FILL=1 a group
short of sounds in order takes the darkest of its others instead of asking for more draws. Needs numpy.
"""
import os
import re
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "Core", "src", "PresetPicks.inl")
DRAWS = os.path.join(HERE, "presets", "draws")
# What a clear difference is, from Ephemeris' ten plain pads (Tests/selftest.cpp, writePadPool), for pools without them.
SCALE = (6.1, 9.1, 1.56, 20.4)
FLOOR = -45.0


def read(path):
    """The sounds, how many plain ones come first, the groups, each sound's group and draw, the bank's name, which are held, the
    highest note's frequency."""
    raw = open(path, "rb").read()
    jobs, groups, _, moments, bands, held, highest, _ = np.frombuffer(raw, np.int32, 8, 16)
    what = np.frombuffer(raw, np.int32, 2 * jobs, 48).reshape(-1, 2)
    x = np.frombuffer(raw, np.uint8, offset=48 + 8 * jobs).reshape(jobs, moments, 2, bands).astype(np.float32) / 2.0 - 127.0
    return (x, int((what[:, 0] < 0).sum()), int(groups), what, raw[:16].split(b"\0")[0].decode(), bool(held),
            440.0 * 2.0 ** ((int(highest) - 69) / 12.0))


def edges(bands):
    lo, hi = (21.4 * np.log10(1.0 + 0.00437 * f) for f in (40.0, 14000.0))
    return (10.0 ** (np.linspace(lo, hi, bands + 1) / 21.4) - 1.0) / 0.00437


class Heard:
    """The numbers of every sound of a pool, in blocks: spectrum, onset, movement, width."""

    def __init__(self, x):
        n, moments, _, bands = x.shape
        e = edges(bands)
        middle = np.sqrt(np.maximum(e[:-1], 20.0) * e[1:])
        mid, side = 10.0 ** (x[:, :, 0] / 10.0), 10.0 ** (x[:, :, 1] / 10.0)
        both = mid + side
        weight = middle ** 2 / (middle ** 2 + 90.0 ** 2)             # (the ear hears little of the lowest)
        total = (both * weight).sum(2)
        chord = np.percentile(total[:, 40:100], 80, axis=1)
        self.loud = 10.0 * np.log10(chord + 1e-13)
        level = 10.0 * np.log10(both * weight / chord[:, None, None] + 1e-9)
        spectrum = lambda a, b: np.maximum(10.0 * np.log10((10.0 ** (level[:, a:b] / 10.0)).mean(1)), FLOOR)
        self.spec = np.concatenate([spectrum(14, 28), spectrum(41, 51), spectrum(75, 99)], 1)
        single = 10.0 * np.log10(total / np.maximum(total[:, :29].max(1), 1e-13)[:, None] + 1e-9)
        self.onset = np.maximum(single[:, [0, 1, 2, 4, 7, 11, 17, 26]], -30.0)
        # Movement: a chord's held part, the bands in three regions, each band's level over time.
        held = level[:, 52:100]
        t = np.arange(held.shape[1]) - 0.5 * (held.shape[1] - 1)
        heard = (held.mean(1) > -40.0)
        held = held - held.mean(1, keepdims=True)
        held = held - t[None, :, None] * (held * t[None, :, None]).sum(1, keepdims=True) / (t @ t)
        a = np.abs(np.fft.rfft(held * np.hanning(held.shape[1])[None, :, None], axis=1)) ** 2 / held.shape[1] ** 2
        rate = np.fft.rfftfreq(held.shape[1], 0.1)
        regions = (middle < 300.0, (middle >= 300.0) & (middle < 1500.0), middle >= 1500.0)
        moves, wide = [], []
        for region in regions:
            on = heard & region
            count = np.maximum(on.sum(1), 1)
            for lo, hi in ((0.1, 0.45), (0.45, 1.1), (1.1, 2.4), (2.4, 5.1)):
                rms = np.sqrt(8.0 * a[:, (rate >= lo) & (rate < hi)].sum(1))
                moves.append((rms * on).sum(1) / count)
            m, s = (np.where(on[:, None, :], p[:, 52:100], 0.0).sum((1, 2)) for p in (mid, side))
            wide.append(np.where(on.any(1), np.clip(10.0 * np.log10((s + 1e-13) / (m + 1e-13)), -20.0, 3.0), -20.0))
        self.moves, self.wide = np.stack(moves, 1), np.stack(wide, 1)
        p = 10.0 ** (level[:, 60:99] / 10.0)
        share = np.cumsum(p.sum(1), 1) / p.sum((1, 2))[:, None]
        self.half = middle[(share < 0.5).sum(1).clip(0, bands - 1)]
        self.bright = (np.log2(middle)[None] * p.sum(1)).sum(1) / p.sum((1, 2))
        self.ends = 10.0 * np.log10(total[:, 96:99].mean(1) / np.maximum(total[:, 40:99].max(1), 1e-13) + 1e-9)
        self.up = (single[:, :29] > -6.0).argmax(1) * 0.1

    def scaled(self, scale):
        parts = (self.spec, self.onset, self.moves, self.wide)
        return np.concatenate([p / (s * np.sqrt(p.shape[1])) for p, s in zip(parts, scale)], 1).astype(np.float32)


def rms(a, b):
    return float(np.sqrt(((a - b) ** 2).mean()))


def scale_of(h):
    """What a clear difference is, block by block, from the plain pairs (writePadPool lists them)."""
    spec = rms(h.spec[0], h.spec[1])
    onset = rms(h.onset[0], h.onset[5])
    moves = 0.5 * (rms(h.moves[0], h.moves[7]) + rms(h.moves[0], h.moves[8]))
    wide = rms(h.wide[0], h.wide[9])
    print("a saw and a square %.1f dB, a triangle %.1f, a sine %.1f, an octave of cutoff %.1f, resonance %.1f; onset %.1f dB; "
          "movement %.2f dB; width %.1f dB" % (spec, rms(h.spec[0], h.spec[2]), rms(h.spec[0], h.spec[3]),
                                               rms(h.spec[0], h.spec[4]), rms(h.spec[0], h.spec[6]), onset, moves, wide))
    return spec, onset, moves, 1.5 * wide


def spread(x, usable, want, group=None, each=None):
    """Farthest point first: every next sound the one farthest from all taken; the order and each one's distance."""
    near = np.full(len(x), np.inf, np.float32)
    room = usable.copy()
    left = None if group is None else np.full(group.max() + 1, each)
    at = int(np.argmin(np.where(usable, ((x - x[usable].mean(0)) ** 2).sum(1), np.inf)))
    order, far = [], []
    while len(order) < want and room.any():
        order.append(at)
        far.append(float(np.sqrt(near[at])))
        room[at] = False
        if left is not None:
            left[group[at]] -= 1
            if left[group[at]] == 0:
                room[group == group[at]] = False
        near = np.minimum(near, ((x - x[at]) ** 2).sum(1))
        at = int(np.argmax(np.where(room, near, -1.0)))
    return np.array(order), np.array(far)


def usable_of(h, highest, held):
    # (Under 400 Hz nothing whistles, however low the keys are.)
    return (h.half < max(2.05 * highest, 400.0)) & (h.loud > -75.0) & ((h.ends > -14.0) | np.logical_not(held))


def report(name, h, x, usable):
    order, far = spread(x, usable, len(x))
    rng = np.random.default_rng(1)
    i, j = rng.integers(0, len(x), (2, 30000))
    d = np.sqrt(((x[i] - x[j]) ** 2).sum(1))
    print("%s: %d sounds, %d of them in order; clearly different from each other (1.0): %d, twice as far (2.0): %d; two "
          "at random %.1f apart, the closest tenth %.1f" % (name, len(x), usable.sum(), (far >= 1.0).sum(),
                                                            (far >= 2.0).sum(), np.median(d), np.percentile(d, 10)))
    q = lambda v, f: "/".join(f % a for a in np.percentile(v, [10, 50, 90]))
    print("   up after %s s, half the energy under %s Hz, side against middle %s dB" %
          (q(h.up, "%.1f"), q(h.half, "%.0f"), q(h.wide[:, 1], "%.0f")))


def main():
    mode, paths = sys.argv[1], sys.argv[2:]
    scale = None
    pools = []
    for path in paths:
        x, refs, groups, what, bank, held, highest = read(path)
        h = Heard(x)
        if scale is None:
            scale = scale_of(h) if refs else SCALE
        keep = slice(refs, None)
        for name in ("spec", "onset", "moves", "wide", "half", "bright", "ends", "up", "loud"):
            setattr(h, name, getattr(h, name)[keep])
        struck = [int(g) for g in os.environ.get("STRUCK", "").split(",") if g]
        held = held & ~np.isin(what[refs:, 0], struck)
        pools.append((os.path.basename(path), h, h.scaled(scale), usable_of(h, highest, held), what[refs:], groups, bank))
    if mode == "count":
        for name, h, x, usable, *_ in pools:
            report(name, h, x, usable)
        return
    groups, bank = pools[0][5:]
    x = np.concatenate([p[2] for p in pools])
    usable = np.concatenate([p[3] for p in pools])
    bright = np.concatenate([p[1].bright for p in pools])
    moving = np.concatenate([p[1].moves.mean(1) for p in pools])
    group, number = np.concatenate([p[4] for p in pools]).T
    short = [g for g in range(groups) if usable[group == g].sum() < 64]
    if short and os.environ.get("FILL"):
        half = np.concatenate([p[1].half for p in pools])
        heard = np.concatenate([p[1].loud for p in pools]) > -75.0
        for g in short:
            rest = np.nonzero((group == g) & ~usable & heard)[0]
            usable[rest[np.argsort(half[rest])][:64 - usable[group == g].sum()]] = True
        short = [g for g in short if usable[group == g].sum() < 64]
    if short:
        sys.exit("too few sounds in order in groups %s (%s): draw more there (POOL_GROUPS, POOL_FROM) and name both files" %
                 (",".join(map(str, short)), ",".join(str(int(usable[group == g].sum())) for g in short)))
    order, far = spread(x, usable, groups * 64, group, 64)
    print("%d draws, %d in order; chosen %d, each at least %.2f from every other (1.0: clearly different); %d of them %.1f and "
          "more" % (len(x), usable.sum(), len(order), far[1:].min(), (far >= 1.5).sum(), 1.5))
    picks = []
    for g in range(groups):
        mine = order[group[order] == g]
        mine = mine[np.argsort(bright[mine])]                       # eight rows from dark to bright (the adjectives) ...
        for row in range(8):
            r = mine[8 * row:8 * row + 8]
            picks += [int(number[k]) for k in r[np.argsort(moving[r])]]   # ... each from the stillest to the most moving
    if os.path.exists(paths[0] + ".txt"):
        texts = {}
        for path, p in zip(paths, pools):
            for (g, d), line in zip(p[4], open(path + ".txt", encoding="utf-8").read().splitlines()):
                texts[int(g), int(d)] = line
        os.makedirs(DRAWS, exist_ok=True)
        with open(os.path.join(DRAWS, bank + ".txt"), "w", encoding="utf-8", newline="\n") as f:
            f.writelines(texts[i // 64, d] + "\n" for i, d in enumerate(picks))
        return
    text = open(OUT, encoding="utf-8").read()
    body = ("static const short %sPicks[] = {\n" % bank + "\n".join(
        ",".join(str(n) for n in picks[i:i + 32]) + "," for i in range(0, len(picks), 32)) + "\n};")
    text, n = re.subn(r"static const short %sPicks\[\] = \{.*?\};" % bank, body, text, flags=re.S)
    assert n == 1, bank
    with open(OUT, "wb") as f:
        f.write(text.replace("\n", "\r\n").encode("utf-8"))


if __name__ == "__main__":
    main()
