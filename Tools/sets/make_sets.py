"""Ephemeris' factory concerts (17.10.2026): 512 concerts to begin a night with -> Core/src/FactorySetsData.inc.

A concert is a row of pieces that flow into each other (composeConcert). Ephemeris knows five forms of it, and the first
half of the bank has each of the five styles in every one of them, and the night sets beside:

- **Concert**: pieces of the style, their keys moving from piece to piece (10 a style);
- **Arc**: the pieces following an arc of tension over the whole concert, quiet at the ends, densest at 60 %
  (compose.concert_arc, 10 a style);
- **Album**: interludes between the long pieces, the darkest in the middle, the last one ethereal (compose.album,
  10 a style);
- **Journey**: from the style to another, each piece at the share already played, and every third one through all five
  (compose.morph_to, 12 a style);
- **Long night**: four hours to a night of twelve, along an arc (4 a style);
- **Night sets**: the styles mixed along waves of energy, the pieces overlapping as a DJ mixes them (compose.night_set,
  26, by their length).

Each its length from those its form is played at, a key and a mode to begin in (01.01.2027: until then all 256 began in A
Aeolian), now and then the style's own tempo left for the knob's, its seed; a name of its own (two words of the old
synthesizer records' sky), never twice. The pieces are as long as their style's are, and the composer picks every piece's
sounds as always. The draws are seeded, so the bank is the same every time.

**The second half** (01.01.2027). The first one's concerts differ by their form and their seed; what the styles are is the
same in all of them. These 256 go to the edges: a style of its own on the Style page (custom.*), one of ten characters in
each of the five styles -- short pieces or very long ones, drums throughout or none at all, one solo voice or choir and
strings alone, a pattern that hardly changes or one that never stays, the night side or the day's --, further journeys
through all five styles, and night sets from every one of them. CANDIDATES of each are drawn, composed and described, and
spread.py takes those that lie farthest from the first 256 and from each other (chosen.json keeps which):

    python Tools/sets/make_sets.py --choose bin/msvc/eph_render.exe

Only needed when the characters change or the composer plays something else altogether; then the lengths again, as below.

How long each plays is measured by composing it: the render tool describes every one (spread.py keeps the answers, so after
--choose it is there already), and the table gets the lengths, 20 s for the rooms included, as the render app renders them:

    python Tools/sets/make_sets.py --lengths bin/msvc/eph_render.exe

Without it the lengths are 0, and the app measures them itself, which takes its time. After a change to the composer the
table is measured again the same way.
"""
import json
import math
import pathlib
import random
import re
import sys

import spread

ROOT = pathlib.Path(__file__).resolve().parents[2]
OUT = ROOT / "Core" / "src" / "FactorySetsData.inc"
CHOSEN = pathlib.Path(__file__).resolve().parent / "chosen.json"
DESCRIBED = ROOT / "work" / "sets_described.txt"
TAIL = 20.0   # s the render app goes on after the end, for the rooms (Tools/renderapp/Source.cpp)

STYLES = ["Cosmic", "Doom", "Melodic", "Modern", "Drift"]
NIGHT = "Night sets"
# The forms with how many a style, the lengths they are played at (minutes) and a piece's length until 01.01.2027 (its
# draw stays, so that the others keep their place).
FORMS = {
    "Concert": dict(count=10, lengths=[30, 45, 60, 90, 120], piece=(10.0, 25.0)),
    "Arc": dict(count=10, lengths=[45, 60, 90, 120, 150], piece=(10.0, 22.0)),
    "Album": dict(count=10, lengths=[40, 50, 60, 75, 90], piece=(12.0, 20.0)),
    "Journey": dict(count=12, lengths=[60, 90, 120, 180], piece=(12.0, 25.0)),
    "Long night": dict(count=4, lengths=[240, 360, 480, 720], piece=(16.0, 30.0)),
}
# Modern's and Melodic's pieces are short: their long nights end earlier.
STYLE_CAP = {"Modern": 480, "Melodic": 600}
NIGHT_LENGTHS = {"One hour or two": [60, 90, 120], "An evening": [180, 240], "All night": [360, 480, 600, 720]}
NIGHT_COUNTS = {"One hour or two": 10, "An evening": 8, "All night": 8}
# The keys and the modes a concert begins in: the composer's own weights (drawKeyAndScale in Harmony.cpp).
KEYS = {"C": 1.0, "C#": 0.8, "D": 1.4, "D#": 0.8, "E": 1.5, "F": 1.2, "F#": 0.8, "G": 1.2, "G#": 0.8, "A": 1.5, "A#": 1.0,
        "B": 0.8}
SCALES = ["Aeolian", "Dorian", "Phrygian", "Harmonic Minor", "Minor Pentatonic", "Mixolydian", "Lydian"]
MODES = {
    "Cosmic": [0.45, 0.25, 0.12, 0.04, 0.06, 0.04, 0.04],
    "Doom": [0.40, 0.08, 0.38, 0.12, 0.02, 0.00, 0.00],
    "Melodic": [0.45, 0.30, 0.05, 0.06, 0.05, 0.06, 0.03],
    "Modern": [0.45, 0.30, 0.12, 0.05, 0.05, 0.03, 0.00],
    "Drift": [0.40, 0.28, 0.08, 0.02, 0.10, 0.06, 0.06],
}

FIRST = ["Vega", "Sirius", "Helium", "Mirage", "Solstice", "Equinox", "Cygnus", "Quasar", "Pulsar", "Nova", "Polar",
         "Stratosphere", "Sequencer", "Analog", "Crystal", "Silver", "Cobalt", "Magnetic", "Orbital", "Spectral",
         "Distant", "Cosmic", "Solar", "Lunar", "Stellar", "Electric", "Hollow", "Midnight", "Infinite", "Frozen",
         "Ancient", "Velvet", "Tidal", "Northern", "Mirror", "Glass", "Tape", "Phase", "Echo", "Drifting",
         "Shimmering", "Endless", "Neon", "Amber", "Twilight", "Radiant", "Celestial", "Deep"]
SECOND = ["Gate", "Voyage", "Horizon", "Orbit", "Signal", "Current", "Drift", "Machine", "Tide", "Spheres",
          "Meridian", "Observatory", "Transmission", "Cathedral", "Ocean", "Sequence", "Station", "Field", "Arc",
          "Nebula", "Ascension", "Mirror", "Moons", "Rings", "Garden", "Satellite", "Shore", "Wave", "Expanse",
          "Apogee", "Perigee", "Cascade", "Aurora", "Beacon", "Corridor", "Frontier", "Lights", "Pulse", "Vessel",
          "Zenith", "Reverie", "Dawn", "Dusk", "Clouds", "Rain", "Weather", "Delta", "Lantern"]


def length_text(minutes):
    """A concert's length as people say it."""
    if minutes < 60 or minutes % 60:
        return f"{minutes} min"
    h = minutes // 60
    return "1 hour" if h == 1 else f"{h} hours"


def names(rng, count, first=None, second=None, seen=()):
    """Two words each, never the same word twice in a name, never a name twice."""
    out, seen = [], set(seen)
    while len(out) < count:
        a, b = rng.choice(first or FIRST), rng.choice(second or SECOND)
        if a == b or a + " " + b in seen:
            continue
        seen.add(a + " " + b)
        out.append(a + " " + b)
    return out


def first_half():
    """The first 256 concerts: (name, section, group, note, text)."""
    rng = random.Random(17102028)
    own = random.Random(1012027)   # the beginning's draws, so that the older ones keep their place
    plan = []
    for style in STYLES:
        for form, f in FORMS.items():
            for k in range(f["count"]):
                plan.append((style, form, min(f["lengths"][k % len(f["lengths"])], STYLE_CAP.get(style, 720))))
    for group, lengths in NIGHT_LENGTHS.items():
        for k in range(NIGHT_COUNTS[group]):
            plan.append((NIGHT, group, lengths[k % len(lengths)]))
    out, journeys = [], 0
    for (section, group, minutes), name in zip(plan, names(rng, len(plan))):
        night = section == NIGHT
        style = rng.choice(STYLES) if night else section
        rng.uniform(*(FORMS[group]["piece"] if not night else (12.0, 25.0)))
        knobs = [("compose.style", style), ("compose.concert_minutes", f"{minutes}"),
                 ("compose.key", own.choices(list(KEYS), list(KEYS.values()))[0]),
                 ("compose.scale", own.choices(SCALES, MODES[style])[0])]
        note = length_text(minutes)
        if night:
            knobs.append(("compose.night_set", "1"))
            note += ", the styles mixed along waves of energy"
        elif group == "Arc":
            knobs.append(("compose.concert_arc", f"{rng.uniform(0.5, 1.0):.2f}"))
            note += f", {style} along an arc of tension"
        elif group == "Album":
            knobs.append(("compose.album", "1"))
            if rng.random() < 0.5:
                knobs.append(("compose.concert_arc", f"{rng.uniform(0.3, 0.8):.2f}"))
            note += f", {style} as an album"
        elif group == "Journey":
            other = rng.choice([s for s in STYLES if s != style])
            journeys += 1
            if journeys % 3 == 0:
                other = "Journey"
            knobs.append(("compose.morph_to", other))
            note += ", through all five styles" if other == "Journey" else f", from {style} to {other}"
        elif group == "Long night":
            knobs.append(("compose.concert_arc", f"{rng.uniform(0.4, 0.9):.2f}"))
            note += f", {style} through the night"
        else:
            note += f", {style}"
        if rng.random() < 0.15 and not night:
            knobs.append(("compose.style_tempo", "0"))
            knobs.append(("compose.bpm", f"{rng.uniform(96.0, 128.0):.0f}"))
        seed = rng.randrange(1, 2 ** 31)
        text = ["# Ephemeris set", f"seed={seed}", f"concert={minutes}"]
        text += [f"param {k}={v}" for k, v in knobs]
        out.append((name, section, group, note, "\n".join(text) + "\n"))
    return out


# ---------------------------------------------------------------- the second half (01.01.2027)

# More words for it: what the night side and the day, the long and the short are called.
FIRST_2 = ["Basalt", "Obsidian", "Halogen", "Ferrite", "Winter", "Summer", "Autumn", "Evening", "Morning", "Zodiacal",
           "Austral", "Boreal", "Glacial", "Volcanic", "Submarine", "Desert", "Forest", "Granite", "Iron", "Copper",
           "Mercury", "Saturn", "Titan", "Triton", "Callisto", "Io", "Ceres", "Andromeda", "Lyra", "Draco", "Orion",
           "Perseus", "Slow", "Quiet", "Restless", "Broken", "Folded", "Inner", "Outer", "Lost", "Hidden", "Last", "First",
           "Seventh", "Blue", "Red", "White", "Black"]
SECOND_2 = ["Passage", "Procession", "Monument", "Archive", "Threshold", "Descent", "Ritual", "Engine", "Circuit", "Relay",
            "Antenna", "Filament", "Turbine", "Harbour", "Valley", "Plateau", "Glacier", "Delta Wing", "Tower", "Bridge",
            "Labyrinth", "Chamber", "Canon", "Litany", "Nocturne", "Elegy", "Chorale", "Toccata", "Study", "Fragments",
            "Letters", "Chronicle", "Almanac", "Atlas", "Compass", "Pendulum", "Clockwork", "Parallax", "Eclipse", "Comet",
            "Solitude", "Gravity", "Silence", "Embers", "Snowfall", "Undertow", "Overtones", "Afterglow"]
ALL_FIVE = "All five styles"
PER_CHARACTER = 4
JOURNEYS_PER_STYLE = 4
NIGHTS = 36
CANDIDATES = 24   # for each one taken by a style's character about six
CUSTOM = ["bpm_low", "bpm_high", "minutes_low", "minutes_high", "phases_low", "phases_high", "intro", "coda", "new_tempo",
          "new_key", "peak_rows", "mutation", "tape", "strings", "lead", "bleeps", "drums", "lead_density", "hand_move",
          "hand_rest", "darkness", "hall", "level"]
DARK = {"Phrygian": 0.5, "Harmonic Minor": 0.3, "Aeolian": 0.2}
LIGHT = {"Lydian": 0.35, "Mixolydian": 0.35, "Dorian": 0.3}


def profiles():
    """Each style's numbers as the Style page has them (custom.*), read from Core/src/compose/Style.cpp."""
    text = (ROOT / "Core" / "src" / "compose" / "Style.cpp").read_text(encoding="utf-8")
    fields = {"bpm_low": "m_bpmLow", "bpm_high": "m_bpmHigh", "minutes_low": "m_minutesLow", "minutes_high": "m_minutesHigh",
              "phases_low": "m_phasesLow", "phases_high": "m_phasesHigh", "intro": "m_introShare", "coda": "m_codaShare",
              "new_tempo": "m_newTempoChance", "new_key": "m_newKeyChance", "peak_rows": "m_peakRows",
              "mutation": "m_mutation", "tape": "m_tapeChance", "strings": "m_stringsChance", "lead": "m_leadChance",
              "bleeps": "m_bleepChance", "drums": "m_drumsChance", "lead_density": "m_leadIntensity",
              "darkness": "m_darkness", "hall": "m_hallSeconds", "level": "m_levelDb"}
    out = {}
    for style in STYLES:
        block = text[text.index(f'.m_name = "{style}"'):]
        p = {k: float(re.search(r"\." + f + r" = (-?[0-9.]+)f?", block).group(1)) for k, f in fields.items()}
        hands = re.search(r"\.m_hands = hands\( ([0-9.]+), ([0-9.]+) \)", block)
        p["hand_move"], p["hand_rest"] = float(hands.group(1)), float(hands.group(2))
        out[style] = p
    return out


def character(rng, name, p):
    """A style's numbers moved to one of the ten characters: (its concerts' lengths, knobs beside the style's). Changes p."""
    u = rng.uniform
    knobs = {}
    lengths = [45, 60, 75, 90, 120]
    if name == "Miniatures":   # a record side of short pieces, each in its own key and tempo
        p["minutes_low"] = u(4.0, 5.0)
        p["minutes_high"] = u(5.5, 7.5)
        p.update(phases_low=1, phases_high=1, new_tempo=1.0, new_key=1.0, intro=u(0.0, 0.05), coda=u(0.03, 0.08))
        lengths = [30, 40, 45, 60]
    elif name == "Long forms":   # two or three pieces fill an evening
        p["minutes_low"] = u(20.0, 27.0)
        p["minutes_high"] = u(30.0, 40.0)
        p.update(phases_low=rng.choice([1, 2, 3]), phases_high=4, intro=u(0.06, 0.14), coda=u(0.08, 0.16))
        lengths = [75, 90, 120, 150, 180]
    elif name == "Pulse and drums":   # the rack full, a drummer in every piece
        up = u(2.0, 12.0)
        p["bpm_low"] += up
        p["bpm_high"] += up
        p.update(drums=1.0, peak_rows=rng.choice([5, 6, 7]), lead=u(0.1, 0.6), tape=u(0.0, 0.4), strings=u(0.1, 0.5),
                 darkness=p["darkness"] + u(0.05, 0.2), hall=u(1.8, 3.6), intro=u(0.0, 0.05))
        knobs["compose.groove"] = f"{u(0.75, 1.0):.2f}"
    elif name == "Beatless":   # no drums, one sequence or two, long atmospheres, a hall of ten seconds
        down = u(4.0, 16.0)
        p["bpm_low"] -= down
        p["bpm_high"] -= down
        p.update(drums=0.0, peak_rows=rng.choice([1, 1, 2]), intro=u(0.18, 0.30), coda=u(0.16, 0.28), hall=u(8.5, 14.0),
                 lead=u(0.1, 0.7), tape=u(0.5, 1.0), strings=u(0.4, 1.0), lead_density=u(0.1, 0.35), mutation=u(0.0, 0.25))
        lengths = [45, 60, 90, 120, 180]
    elif name == "Solo voices":   # a solo in every piece, mostly with the guitar
        p.update(lead=1.0, lead_density=u(0.75, 1.0), tape=u(0.0, 0.4), strings=u(0.2, 0.7), bleeps=0.0)
        knobs["compose.guitar"] = rng.choice(["Always", "Always", "Never"])
    elif name == "Choir and strings":   # no lead: the tapes and the string machine carry it
        p.update(lead=u(0.0, 0.1), tape=1.0, strings=1.0, bleeps=0.0, peak_rows=rng.choice([2, 3]), hall=u(6.0, 11.0),
                 drums=p["drums"] * u(0.0, 0.5), lead_density=0.2)
        knobs["compose.guitar"] = "Never"
    elif name == "Hypnosis":   # one pattern, one key, one tempo, slow hands
        p.update(mutation=u(0.0, 0.04), phases_low=1, phases_high=1, new_tempo=0.0, new_key=0.0, lead=u(0.0, 0.25),
                 tape=u(0.0, 0.5), strings=u(0.0, 0.5), bleeps=u(0.0, 0.3), hand_move=u(16.0, 30.0), hand_rest=u(18.0, 40.0))
        p["minutes_low"] = u(10.0, 14.0)
        p["minutes_high"] = u(15.0, 22.0)
    elif name == "Metamorphosis":   # every cycle another step, every phase another key and tempo
        p.update(mutation=u(0.6, 1.0), phases_low=rng.choice([2, 3]), phases_high=4, new_tempo=1.0, new_key=1.0,
                 bleeps=u(0.6, 1.0), hand_move=u(2.0, 4.5), hand_rest=u(4.0, 7.0))
        p["minutes_low"] = u(9.0, 13.0)
        p["minutes_high"] = u(14.0, 20.0)
    elif name == "Night side":   # dark, in the darkest modes
        p.update(darkness=u(-0.38, -0.22), hall=u(6.0, 12.0), lead=p["lead"] * u(0.3, 0.9), tape=u(0.5, 1.0))
        knobs["compose.scale"] = rng.choices(list(DARK), list(DARK.values()))[0]
    elif name == "Daylight":   # open filters, the brighter modes, a near room
        p.update(darkness=u(0.15, 0.34), hall=u(2.0, 4.5), lead=u(0.6, 1.0), lead_density=u(0.4, 0.9))
        knobs["compose.scale"] = rng.choices(list(LIGHT), list(LIGHT.values()))[0]
    return lengths, knobs


CHARACTERS = {
    "Miniatures": "short pieces, each in a key and a tempo of its own",
    "Long forms": "few pieces, each of half an hour",
    "Pulse and drums": "the rack full, drums in every piece",
    "Beatless": "no drums, one sequence or two in a long hall",
    "Solo voices": "a solo in every piece, little beside it",
    "Choir and strings": "no lead, the tapes and the strings alone",
    "Hypnosis": "one pattern that hardly changes",
    "Metamorphosis": "every cycle another step, every phase another key",
    "Night side": "dark filters in the darkest modes",
    "Daylight": "open filters in the brighter modes",
}


def second_half_candidates():
    """The cells of the second half: [(section, group, how many are taken, [(note, text, knobs), ...]), ...]."""
    rng = random.Random(1012029)
    base = profiles()
    cells = []

    def text_of(minutes, knobs):
        seed = rng.randrange(1, 2 ** 31)
        lines = ["# Ephemeris set", f"seed={seed}", f"concert={minutes}"]
        return "\n".join(lines + [f"param {k}={v}" for k, v in knobs.items()]) + "\n"

    for style in STYLES:
        for name, what in CHARACTERS.items():
            members = []
            for _ in range(CANDIDATES):
                p = dict(base[style])
                lengths, extra = character(rng, name, p)
                minutes = rng.choice(lengths)
                knobs = {"compose.style": style, "compose.concert_minutes": f"{minutes}",
                         "compose.key": rng.choices(list(KEYS), list(KEYS.values()))[0],
                         "compose.scale": rng.choices(SCALES, MODES[style])[0], "compose.groove": f"{rng.uniform(0.2, 1.0):.2f}"}
                knobs.update(extra)
                if rng.random() < 0.6:
                    knobs["compose.concert_arc"] = f"{rng.uniform(0.3, 1.0):.2f}"
                if name in ("Long forms", "Beatless", "Choir and strings") and rng.random() < 0.3:
                    knobs["compose.album"] = "1"
                knobs["custom.use"] = "1"
                knobs.update({f"custom.{k}": f"{p[k]:.2f}" for k in CUSTOM})
                members.append((f"{length_text(minutes)}, {what}", text_of(minutes, knobs), knobs))
            cells.append((style, name, PER_CHARACTER, members))
        members = []
        for _ in range(CANDIDATES):
            minutes = rng.choice([45, 75, 90, 150, 240, 360])
            knobs = {"compose.style": style, "compose.concert_minutes": f"{minutes}",
                     "compose.key": rng.choices(list(KEYS), list(KEYS.values()))[0],
                     "compose.scale": rng.choices(SCALES, MODES[style])[0], "compose.morph_to": "Journey",
                     "compose.concert_arc": f"{rng.uniform(0.0, 1.0):.2f}", "compose.groove": f"{rng.uniform(0.2, 1.0):.2f}",
                     "compose.guitar": rng.choice(["By Style", "Never", "Always"])}
            members.append((f"{length_text(minutes)}, through all five styles and back", text_of(minutes, knobs), knobs))
        cells.append((style, ALL_FIVE, JOURNEYS_PER_STYLE, members))
    share = NIGHTS // len(STYLES)
    for k, style in enumerate(STYLES):
        members = []
        for _ in range(CANDIDATES):
            minutes = rng.choice([45, 75, 90, 120, 150, 210, 300, 420, 540])
            knobs = {"compose.style": style, "compose.concert_minutes": f"{minutes}",
                     "compose.key": rng.choices(list(KEYS), list(KEYS.values()))[0],
                     "compose.scale": rng.choices(SCALES, MODES[style])[0], "compose.night_set": "1",
                     "compose.groove": f"{rng.uniform(0.2, 1.0):.2f}", "compose.guitar": rng.choice(["By Style", "Never", "Always"])}
            members.append((f"{length_text(minutes)}, beginning in {style}, the styles mixed along waves of energy",
                            text_of(minutes, knobs), knobs))
        cells.append((NIGHT, f"From {style}", share + (1 if k < NIGHTS - share * len(STYLES) else 0), members))
    return cells


# What a character shows itself by: only the half of its candidates that has the most of it is taken from.
SHOWS = {
    "Miniatures": lambda d: d["pieces"] / d["secs"],
    "Long forms": lambda d: -d["pieces"] / d["secs"],
    "Pulse and drums": lambda d: d["cov"][DRUMS] + 0.15 * sum(d["cov"][r] for r in ROWS),
    "Beatless": lambda d: -d["cov"][DRUMS] - 0.1 * sum(d["cov"][r] for r in ROWS),
    "Solo voices": lambda d: d["cov"][LEAD] + d["cov"][GUITAR],
    "Choir and strings": lambda d: d["cov"][TAPE] + d["cov"][STRINGS],
    "Metamorphosis": lambda d: d["bpm"][2] - d["bpm"][1],
}
ROWS, LEAD, TAPE, STRINGS, PAD, DRONE, DRUMS, GUITAR = range(8), 8, 9, 10, 11, 12, 14, 15   # PartE (Score.h)


def features(d, knobs, base):
    """A concert's numbers for spread.py: what is heard of it (Describe.h), and what of the knobs no note shows."""
    p = dict(base[knobs["compose.style"]])
    if knobs.get("custom.use") == "1":
        p.update({k: float(knobs[f"custom.{k}"]) for k in CUSTOM})
    rows = sum(d["cov"][r] for r in ROWS)
    steps = sum(d["cov"][r] * d["rate"][r] for r in ROWS)
    f = [1.5 * math.log(d["secs"]), d["bpm"][0], d["bpm"][0], d["bpm"][2] - d["bpm"][1],
         60.0 * d["pieces"] / (d["secs"] / 60.0), rows, rows, steps, d["cov"][DRUMS], d["cov"][DRUMS], d["rate"][DRUMS],
         d["cov"][LEAD], d["cov"][LEAD], d["rate"][LEAD], d["pit"][LEAD], d["cov"][TAPE], d["cov"][STRINGS], d["cov"][PAD],
         d["cov"][DRONE], d["cov"][GUITAR], p["darkness"], p["darkness"], math.log(p["hall"]), p["mutation"],
         math.log(p["hand_move"]), float(knobs.get("compose.groove", 0.6))]
    return f + d["pcs"][1:] + d["arc"]


def good(d, knobs):
    """Whether a concert may be taken: it is about as long as it says, has a voice beside the sequences, and its lead is not shrill."""
    if not 0.88 < d["secs"] / 60.0 / float(knobs["compose.concert_minutes"]) < 1.25:
        return False
    voices = max(d["cov"][v] for v in (LEAD, TAPE, STRINGS, PAD))
    return voices > 0.12 and sum(d["cov"][r] for r in ROWS) > 0.25 and d["pit"][LEAD] < 73.0


def knobs_of(text):
    """The knobs a set's text names."""
    return dict(line[6:].split("=", 1) for line in text.splitlines() if line.startswith("param "))


def choose(tool):
    """Composes and describes every candidate, takes the farthest of each cell, and writes chosen.json."""
    base, old, cells = profiles(), first_half(), second_half_candidates()
    texts = [row[4] for row in old] + [m[1] for cell in cells for m in cell[3]]
    described = spread.describe(tool, texts, 8, str(DESCRIBED))
    points = spread.points([features(d, knobs_of(t), base) for d, t in zip(described, texts)])
    first = points[:len(old)]
    groups, at = [], len(old)
    for _, name, count, members in cells:
        may = [i for i in range(len(members)) if good(described[at + i], members[i][2])]
        if name in SHOWS:
            may.sort(key=lambda i: -SHOWS[name](described[at + i]))
            may = sorted(may[:max(count + 2, len(may) // 2)])
        groups.append((count, [(i, points[at + i]) for i in may]))
        at += len(members)
    taken = spread.choose(first, groups)
    with open(CHOSEN, "w", encoding="utf-8", newline="\n") as f:
        json.dump([sorted(i for i, _ in t) for t in taken], f)
        f.write("\n")
    new, at = [], len(old)
    for t, (_, _, _, members) in zip(taken, cells):
        new += [points[at + i] for i, _ in t]
        at += len(members)
    print(f"nearest neighbour, median: the first 256 among themselves {spread.median(spread.nearest(first)):.2f}, all "
          f"{len(first) + len(new)} {spread.median(spread.nearest(first + new)):.2f}, the new ones in them "
          f"{spread.median(spread.nearest(first + new)[len(first):]):.2f}, the least of these "
          f"{min(spread.nearest(first + new)[len(first):]):.2f}")
    for k, what in ((1, "BPM"), (8, "drums"), (11, "lead"), (5, "rows at once")):
        a = [features(d, knobs_of(t), base)[k] for d, t in zip(described, texts)]
        taken_at, at = [], len(old)
        for t, (_, _, _, members) in zip(taken, cells):
            taken_at += [at + i for i, _ in t]
            at += len(members)
        print(f"  {what}: {min(a[:len(old)]):.2f} to {max(a[:len(old)]):.2f} before, "
              f"{min(a[i] for i in taken_at):.2f} to {max(a[i] for i in taken_at):.2f} in the new ones")


def second_half(seen):
    """The second 256 concerts, as chosen.json has them: (name, section, group, note, text)."""
    rng = random.Random(1012031)
    rows = []
    for (section, group, _, members), picks in zip(second_half_candidates(), json.load(open(CHOSEN, encoding="utf-8"))):
        rows += [(section, group, members[i][0], members[i][1]) for i in picks]
    called = names(rng, len(rows), FIRST_2, SECOND_2, seen)
    return [(name, *row) for name, row in zip(called, rows)]


def sets():
    """The 512 concerts, a section's together: (name, section, group, note, text)."""
    rows = first_half()
    rows += second_half({row[0] for row in rows})
    return sorted(rows, key=lambda row: (STYLES + [NIGHT]).index(row[1]))


def c_string(s):
    """A C string literal, a line of the set to a line of the source."""
    lines = s.split("\n")
    parts = [line.replace("\\", "\\\\").replace('"', '\\"') + "\\n" for line in lines[:-1]]
    return "\n".join(f'      "{p}"' for p in parts)


def main():
    if "--choose" in sys.argv:
        choose(sys.argv[sys.argv.index("--choose") + 1])
        return
    rows = sets()
    lengths = {}
    if "--lengths" in sys.argv:
        described = spread.describe(sys.argv[sys.argv.index("--lengths") + 1], [row[4] for row in rows], 8, str(DESCRIBED))
        lengths = {row[0]: d["secs"] + TAIL for row, d in zip(rows, described)}
    with open(OUT, "w", encoding="utf-8", newline="\n") as f:
        f.write("// The factory's concerts (FactorySets.h), written by Tools/sets/make_sets.py -- not by hand.\n")
        for name, section, group, note, text in rows:
            f.write(f'    {{ "{name}", "{section}", "{group}", "{note}",\n{c_string(text)},\n'
                    f'      {lengths.get(name, 0.0):.1f} }},\n')
    measured = sum(1 for row in rows if row[0] in lengths)
    print(f"{len(rows)} concerts, {measured} with their lengths -> {OUT}")


if __name__ == "__main__":
    main()
