"""Picks sets that lie far apart (01.01.2027): the second half of the factory's sets, out of many candidates.

Every set, the first 256 and the candidates, is composed and described (the render tool's --describe: which voices play how
much and how busily, the tempi, the tones, the course over the set). The numbers become a point, each scaled by its spread
over all of them, and the sets of a group are taken one after the other, each time the candidate whose nearest neighbour
among the old ones and those taken already is the farthest. What a candidate must not be is the generator's to say
(make_sets.py, good()). Standard library only, and the same answer every time.
"""
import concurrent.futures
import hashlib
import json
import math
import os
import subprocess
import sys
import tempfile
import threading


def describe(tool, texts, jobs, cache):
    """
    The description of each set text (a dict, None for one that cannot be read), by @p jobs runs of the tool at once.

    What is described is kept in @p cache, a line a set, for as long as the tool stays the same: a run that was stopped goes
    on where it was, and another choice from the same candidates costs nothing.
    """
    stat = os.stat(tool)
    stamp = f"{stat.st_size} {int(stat.st_mtime)}"
    keys, known = [hashlib.sha1(t.encode()).hexdigest() for t in texts], {}
    if os.path.exists(cache):
        with open(cache, encoding="utf-8") as f:
            lines = f.read().splitlines()
        if lines and lines[0] == stamp:
            known = {line[:40]: json.loads(line[41:]) for line in lines[1:]}
    else:
        os.makedirs(os.path.dirname(cache), exist_ok=True)
    if not known:
        with open(cache, "w", encoding="utf-8") as f:
            f.write(stamp + "\n")
    left = [i for i, k in enumerate(keys) if k not in known]
    batches = [left[i:i + 8] for i in range(0, len(left), 8)]
    print(f"{len(texts)} sets, {len(texts) - len(left)} of them known", flush=True)
    lock = threading.Lock()
    flags = getattr(subprocess, "IDLE_PRIORITY_CLASS", 0) | getattr(subprocess, "CREATE_NO_WINDOW", 0)

    def run(batch):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "list.txt")
            with open(path, "w", encoding="utf-8", newline="\n") as f:
                f.write("".join(texts[i] for i in batch))
            done = subprocess.run([tool, "--describe", path], stdout=subprocess.PIPE, text=True, creationflags=flags)
        lines = done.stdout.splitlines()
        if done.returncode != 0 or len(lines) != len(batch):
            raise RuntimeError(f"{tool} --describe: exit {done.returncode}, {len(lines)} lines for {len(batch)} sets")
        with lock, open(cache, "a", encoding="utf-8") as f:
            for i, line in zip(batch, lines):
                f.write(keys[i] + " " + line + "\n")
                known[keys[i]] = json.loads(line)

    with concurrent.futures.ThreadPoolExecutor(jobs) as pool:
        list(pool.map(run, batches))
    return [known[k] for k in keys]


def points(features):
    """The features as points: each number less its mean, by its spread, no further than three spreads out."""
    n, dims = len(features), len(features[0])
    out = [[0.0] * dims for _ in features]
    for k in range(dims):
        column = [f[k] for f in features]
        mean = sum(column) / n
        spread = math.sqrt(sum((x - mean) ** 2 for x in column) / n)
        for i, x in enumerate(column):
            out[i][k] = max(-3.0, min(3.0, (x - mean) / spread)) if spread > 1e-9 else 0.0
    return out


def distance(a, b):
    """How far two points lie apart, per dimension."""
    return math.sqrt(sum((x - y) ** 2 for x, y in zip(a, b)) / len(a))


def choose(old, groups):
    """
    Picks from each group its number of sets.

    old: the points of the sets that are there. groups: [(how many, [(candidate, point), ...]), ...]. Returns per group the
    candidates taken, and for each its distance to the nearest neighbour when it was taken. The groups take turns, so that
    none has the first choice of everything.
    """
    near = [[min(distance(p, o) for o in old) for _, p in members] for _, members in groups]
    taken = [[] for _ in groups]
    while any(len(t) < count for t, (count, _) in zip(taken, groups)):
        for g, (count, members) in enumerate(groups):
            if len(taken[g]) >= count:
                continue
            best = max(range(len(members)), key=lambda i: near[g][i])
            if near[g][best] < 0.0:
                sys.exit("too few candidates in a group")
            candidate, point = members[best]
            taken[g].append((candidate, near[g][best]))
            near[g][best] = -1.0
            for h, (_, others) in enumerate(groups):
                for i, (_, p) in enumerate(others):
                    if near[h][i] >= 0.0:
                        near[h][i] = min(near[h][i], distance(p, point))
    return taken


def nearest(points_):
    """Each point's distance to its nearest neighbour."""
    return [min(distance(p, q) for j, q in enumerate(points_) if j != i) for i, p in enumerate(points_)]


def median(values):
    """The middle one."""
    return sorted(values)[len(values) // 2]
