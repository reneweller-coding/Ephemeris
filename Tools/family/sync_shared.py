"""The generators' shared files: one home for each, and copies made from it in the others (25.12.2026).

Ephemeris, Totality, Parhelion, Phosphene, Analemma, Skybreak, Sunfade and Nacreous stand in repositories of their own,
and each builds alone; so what they share is checked in with each. Every such file has one home. A change is made there
and this script writes the copies; a copy is never edited. It is there because a correction made in six of seven copies was
missing in the last (Filters.h, 23.12.2026); the ambient instruments have a sync_shared.py like it.

    python Tools/family/sync_shared.py             write the copies from their homes (needs the folders side by side)
    python Tools/family/sync_shared.py --dry        only name the copies that would change
    python Tools/family/sync_shared.py --check      exit 1 and name what differs; the ctest test shared_in_sync

What a copy changes: the namespace, the include folder and the macros' prefix, the instrument's name in the files listed
under NAMED, the folders fx/, synth/ and compose/ in Phosphene, which has none, and a line that says where the file's home
is. A sound can not change by it: --dry says "code" where more than comments would differ. The check needs no sibling:
Tools/family/shared.json, written with the copies, holds the hash of every shared file as this instrument has it.

Where two variants of a file live on -- an older reverb whose sound the released pieces have -- each is a row of its own
with its own home. They are not made one as long as that would change a sound. Standard library only.
"""
import argparse
import hashlib
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
#: instrument -> (its folder beside the others, its include folder, its namespace, its name)
FAMILY = {
    "eph": ("BerlinSchoolGenerator", "eph", "eph", "Ephemeris"), "tot": ("TechnoGenerator", "tot", "tot", "Totality"),
    "parh": ("TranceGenerator", "parh", "parh", "Parhelion"), "phos": ("PsytranceGenerator", "phos", "phos", "Phosphene"),
    "rite": ("RitualGenerator", "rite", "rite", "Analemma"), "brk": ("BreakbeatGenerator", "brk", "skybreak", "Skybreak"),
    "idm": ("IdmGenerator", "idm", "sunfade", "Sunfade"), "cine": ("CinematicGenerator", "cine", "cine", "Nacreous"),
}
#: (the file with @ for the include folder, its home, the instruments with a copy)
SHARED = (
    ("Core/include/@/ScoreNotes.h", "eph", ("parh", "brk", "tot", "rite", "phos", "idm", "cine")),
    ("Core/include/@/NoteSheet.h", "eph", ("parh", "brk", "tot", "rite", "phos", "idm", "cine")),
    ("Core/include/@/Adaa.h", "parh", ("brk", "tot", "rite", "phos", "idm", "cine")),
    ("Core/include/@/fx/Balance.h", "eph", ("parh", "tot", "rite")),
    ("Core/include/@/fx/Balance.h", "brk", ("idm", "cine")),
    ("Core/src/fx/Balance.cpp", "eph", ("parh", "tot", "rite")),
    ("Core/src/fx/Balance.cpp", "brk", ("idm", "cine")),
    ("Core/include/@/fx/Bbd.h", "eph", ("cine",)),
    ("Core/src/fx/Bbd.cpp", "eph", ("cine",)),
    ("Core/include/@/fx/Binaural.h", "rite", ("cine",)),
    ("Core/src/fx/Binaural.cpp", "rite", ("cine",)),
    ("Core/include/@/synth/Brass.h", "parh", ("brk", "cine")),
    ("Core/src/synth/Brass.cpp", "parh", ("brk", "cine")),
    ("Core/include/@/BreakFile.h", "brk", ("idm",)),
    ("Core/src/BreakFile.cpp", "brk", ("idm",)),
    ("Core/include/@/synth/Choir.h", "parh", ("cine",)),
    ("Core/src/synth/Choir.cpp", "parh", ("cine",)),
    ("Core/include/@/Clock.h", "eph", ("parh", "tot", "phos")),
    ("Core/include/@/Clock.h", "brk", ("rite", "idm", "cine")),
    ("Core/src/Clock.cpp", "eph", ("parh", "tot", "phos")),
    ("Core/src/Clock.cpp", "brk", ("rite", "idm", "cine")),
    ("Core/include/@/fx/Cloud.h", "parh", ("tot",)),
    ("Core/include/@/Cue.h", "parh", ("tot",)),
    ("Core/include/@/fx/Disperser.h", "parh", ("phos",)),
    ("Core/include/@/synth/Drummer.h", "brk", ("idm",)),
    ("Core/include/@/Dsp.h", "eph", ("parh", "brk", "tot", "rite", "idm", "cine")),
    ("Core/include/@/mix/Ducker.h", "parh", ("brk", "tot", "idm")),
    ("Core/include/@/fx/Dynamics.h", "eph", ("phos",)),
    ("Core/include/@/fx/Dynamics.h", "parh", ("cine",)),
    ("Core/include/@/fx/Dynamics.h", "brk", ("rite",)),
    ("Core/src/fx/Dynamics.cpp", "parh", ("brk", "rite", "idm", "cine")),
    ("Core/src/fx/Dynamics.cpp", "eph", ("tot", "phos")),
    ("Core/include/@/PresetDraw.h", "parh", ("phos", "cine", "tot", "idm", "brk")),
    ("Core/include/@/PresetWaves.h", "brk", ("tot", "idm")),
    ("Core/include/@/PresetText.h", "brk", ("idm",)),
    ("Tests/BankPool.h", "brk", ("idm",)),
    ("Core/include/@/PresetWiden.h", "parh", ("phos",)),
    ("Core/include/@/synth/KeysFinish.h", "parh", ("brk", "cine")),
    ("Core/src/synth/KeysFinish.cpp", "parh", ("brk", "cine")),
    ("Core/include/@/PresetDrums.h", "parh", ("tot",)),
    ("Core/include/@/Fft.h", "parh", ("brk", "rite", "phos", "idm", "cine", "eph", "tot")),
    ("Core/include/@/synth/Field.h", "brk", ("cine",)),
    ("Core/src/synth/Field.cpp", "brk", ("cine",)),
    ("Core/include/@/synth/Filters.h", "brk", ("tot", "idm", "cine")),
    ("Core/include/@/compose/GestureEngine.h", "parh", ("tot",)),
    ("Core/src/compose/GestureEngine.cpp", "parh", ("tot",)),
    ("Core/include/@/synth/Guitar.h", "brk", ("cine", "eph", "idm")),
    ("Core/src/synth/Guitar.cpp", "brk", ("cine", "eph", "idm")),
    ("Core/include/@/fx/GuitarAmp.h", "brk", ("idm", "cine", "eph")),
    ("Core/src/fx/GuitarAmp.cpp", "brk", ("idm", "cine", "eph")),
    ("Core/include/@/fx/GuitarPedals.h", "brk", ("idm", "cine", "eph")),
    ("Core/src/fx/GuitarPedals.cpp", "brk", ("cine", "eph")),
    ("Core/include/@/fx/GuitarSpace.h", "brk", ("idm", "cine", "eph")),
    ("Core/src/fx/GuitarSpace.cpp", "brk", ("idm", "cine", "eph")),
    ("Core/include/@/synth/EPiano.h", "brk", ("parh",)),
    ("Core/src/synth/EPiano.cpp", "brk", ("parh",)),
    ("Core/include/@/synth/GuitarString.h", "brk", ("idm", "cine", "eph")),
    ("Core/src/synth/GuitarString.cpp", "brk", ("idm", "cine", "eph")),
    ("Core/include/@/Halfband.h", "eph", ("parh", "brk", "tot", "rite", "phos", "idm", "cine")),
    ("Core/src/Halfband.cpp", "eph", ("parh", "brk", "tot", "rite", "phos", "idm", "cine")),
    ("Core/include/@/fx/Image.h", "eph", ("parh", "brk", "tot", "rite", "phos", "idm", "cine")),
    ("Core/src/fx/Image.cpp", "eph", ("parh", "brk", "tot", "rite", "phos", "idm", "cine")),
    ("Core/include/@/InputPitch.h", "rite", ("cine",)),
    ("Core/src/InputPitch.cpp", "rite", ("cine",)),
    ("Core/include/@/synth/InstMod.h", "brk", ("idm",)),
    ("Core/src/synth/InstMod.cpp", "brk", ("idm",)),
    ("Core/include/@/synth/Juno.h", "brk", ("idm",)),
    ("Core/src/synth/Juno.cpp", "brk", ("idm",)),
    ("Core/include/@/synth/Kick.h", "parh", ("tot",)),
    ("Core/include/@/synth/KickLayer.h", "parh", ("tot", "phos")),
    ("Core/src/synth/Kick.cpp", "parh", ("tot",)),
    ("Core/include/@/synth/Kit.h", "parh", ("tot",)),
    ("Core/src/synth/Kit.cpp", "parh", ("tot",)),
    ("Core/include/@/synth/Ladder.h", "eph", ("phos", "cine")),
    ("Core/include/@/Loudness.h", "eph", ("parh", "brk", "tot", "rite", "idm", "cine")),
    ("Core/src/Loudness.cpp", "eph", ("parh", "brk", "tot", "rite", "idm", "cine")),
    ("Core/include/@/synth/Mallets.h", "brk", ("cine",)),
    ("Core/src/synth/Mallets.cpp", "brk", ("cine",)),
    ("Core/include/@/fx/MidDuck.h", "parh", ("brk", "idm", "cine")),
    ("Core/include/@/synth/Modulation.h", "brk", ("idm", "cine")),
    ("Core/include/@/compose/Noise.h", "brk", ("rite", "idm")),
    ("Core/include/@/synth/Oscillator.h", "eph", ("parh", "brk", "tot", "idm", "cine")),
    ("Core/include/@/Oversample.h", "parh", ("brk", "tot", "rite", "idm", "cine", "eph")),
    ("Core/include/@/synth/PadLayer.h", "eph", ("parh", "brk", "tot", "phos", "idm", "cine")),
    ("Core/src/synth/PadLayer.cpp", "eph", ("parh", "brk", "tot", "phos", "idm", "cine")),
    ("Core/include/@/synth/PercKernel.h", "parh", ("tot", "phos")),
    ("Core/include/@/synth/Percussion.h", "rite", ("cine",)),
    ("Core/src/synth/Percussion.cpp", "rite", ("cine",)),
    ("Core/include/@/synth/Piano.h", "brk", ("cine",)),
    ("Core/src/synth/Piano.cpp", "brk", ("cine",)),
    ("Core/include/@/synth/PianoDesign.h", "parh", ("brk", "cine")),
    ("Core/src/synth/PianoDesign.cpp", "parh", ("brk", "cine")),
    ("Core/include/@/fx/Plate.h", "eph", ("parh", "tot", "cine")),
    ("Core/src/fx/Plate.cpp", "eph", ("parh", "tot", "cine")),
    ("Core/include/@/fx/Resonance.h", "parh", ("brk", "tot", "rite", "phos", "idm", "cine")),
    ("Core/src/fx/Resonance.cpp", "parh", ("brk", "tot", "rite", "phos", "idm", "cine")),
    ("Core/include/@/fx/Reverb.h", "parh", ("brk", "rite", "idm", "cine")),
    ("Core/include/@/fx/Reverb.h", "eph", ("tot",)),
    ("Core/src/fx/Reverb.cpp", "parh", ("brk", "rite", "idm", "cine")),
    ("Core/src/fx/Reverb.cpp", "eph", ("tot",)),
    ("Core/include/@/compose/Rhythm.h", "brk", ("rite", "idm")),
    ("Core/src/compose/Rhythm.cpp", "brk", ("rite", "idm")),
    ("Core/include/@/fx/Rooms.h", "eph", ("cine",)),
    ("Core/include/@/synth/Sampler.h", "brk", ("idm",)),
    ("Core/src/synth/Sampler.cpp", "brk", ("idm",)),
    ("Core/src/synth/SfxBankTables.cpp", "parh", ("phos",)),
    ("Core/include/@/fx/Spring.h", "brk", ("tot", "idm", "cine", "eph")),
    ("Core/src/fx/Spring.cpp", "brk", ("tot", "idm", "cine", "eph")),
    ("Core/include/@/synth/SubBass.h", "parh", ("tot",)),
    ("Core/src/synth/SubBass.cpp", "parh", ("tot",)),
    ("Core/include/@/synth/Synth.h", "brk", ("tot", "idm")),
    ("Core/src/synth/Synth.cpp", "brk", ("tot", "idm")),
    ("Core/include/@/fx/TapeEcho.h", "eph", ("parh", "brk", "tot", "idm", "cine")),
    ("Core/src/fx/TapeEcho.cpp", "eph", ("parh", "brk", "tot", "idm", "cine")),
    ("Core/include/@/synth/TapeKeys.h", "eph", ("brk", "cine")),
    ("Core/src/synth/TapeKeys.cpp", "eph", ("brk", "cine")),
    ("Core/include/@/fx/TapeStop.h", "brk", ("idm",)),
    ("Core/src/fx/TapeStop.cpp", "brk", ("idm",)),
    ("Core/include/@/fx/TempoDelay.h", "parh", ("phos",)),
    ("Core/include/@/synth/Timpani.h", "parh", ("cine",)),
    ("Core/src/synth/Timpani.cpp", "parh", ("cine",)),
    ("Core/include/@/fx/ToneEq.h", "eph", ("parh", "brk", "tot", "rite", "phos", "idm", "cine")),
    ("Core/include/@/Util.h", "parh", ("brk", "rite", "phos", "idm", "cine")),
    ("Core/include/@/Vec.h", "parh", ("brk", "rite", "idm", "cine")),
    ("Core/include/@/Vec.h", "eph", ("tot", "phos")),
    ("Core/include/@/fx/Vinyl.h", "brk", ("idm",)),
    ("Core/src/fx/Vinyl.cpp", "brk", ("idm",)),
    ("Core/include/@/synth/VoiceKernel.h", "eph", ("cine",)),
    ("Core/include/@/synth/Vox.h", "brk", ("idm",)),
    ("Core/src/synth/Vox.cpp", "brk", ("idm",)),
    ("Core/include/@/WavReader.h", "brk", ("rite", "idm")),
    ("Core/src/WavReader.cpp", "brk", ("rite", "idm")),
    ("Core/include/@/WavWriter.h", "eph", ("parh", "tot", "phos")),
    ("Core/include/@/WavWriter.h", "brk", ("rite", "idm", "cine")),
    ("Core/src/WavWriter.cpp", "eph", ("parh", "tot", "phos")),
    ("Core/src/WavWriter.cpp", "brk", ("rite", "idm", "cine")),
    ("Core/include/@/synth/WaveTable.h", "parh", ("phos",)),
    ("Core/src/synth/WaveTable.cpp", "parh", ("phos",)),
    ("Core/src/synth/WaveTableDrawn.cpp", "parh", ("phos",)),
    ("Core/include/@/synth/WaveTableFile.h", "parh", ("phos",)),
    ("Core/src/synth/WaveTableFile.cpp", "parh", ("phos",)),
    ("Core/include/@/synth/MonoWaves.h", "parh", ("phos",)),
    ("Core/include/@/synth/Vco.h", "eph", ("cine", "tot", "idm", "brk")),
    ("Core/include/@/synth/Wavetable.h", "eph", ("cine", "tot", "idm", "brk")),
    ("Core/src/synth/Wavetable.cpp", "eph", ("cine", "tot", "idm", "brk")),
    ("Core/src/synth/WavetableData.cpp", "eph", ("cine", "tot", "idm", "brk")),
    ("Core/include/@/synth/WaveSource.h", "brk", ("tot", "idm")),
    ("Plugin/AudioStart.h", "eph", ("parh", "brk", "tot", "rite", "phos", "idm", "cine")),
    ("Plugin/AudioStart.cpp", "eph", ("parh", "brk", "tot", "rite", "phos", "idm", "cine")),
    ("Plugin/Frame.h", "eph", ("parh", "brk", "tot", "rite", "phos", "idm", "cine")),
    ("Plugin/Frame.cpp", "eph", ("parh", "brk", "tot", "rite", "phos", "idm", "cine")),
    ("Plugin/Jam.h", "eph", ("parh", "brk", "tot", "rite", "phos", "idm", "cine")),
    ("Plugin/Jam.cpp", "eph", ("parh", "brk", "tot", "rite", "phos", "idm", "cine")),
    ("Plugin/LinkClock.h", "eph", ("parh", "brk", "tot", "rite", "phos", "idm", "cine")),
    ("Plugin/LinkClock.cpp", "eph", ("parh", "brk", "tot", "rite", "phos", "idm", "cine")),
    ("Plugin/UpdateCheck.h", "eph", ("parh", "brk", "tot", "rite", "idm", "cine")),
    ("Plugin/UpdateCheck.cpp", "eph", ("parh", "brk", "tot", "rite", "idm", "cine")),
    ("Tests/PresetPool.h", "eph", ("parh", "brk", "tot", "phos", "idm", "cine", "rite")),
    ("Tools/preset_select.py", "eph", ("parh", "brk", "tot", "phos", "idm", "cine", "rite")),
    ("Tools/renderapp/Mp3Writer.h", "eph", ("parh", "brk", "tot", "rite", "phos", "idm", "cine")),
    ("Tools/renderapp/Mp3Writer.cpp", "eph", ("parh", "brk", "tot", "rite", "phos", "idm", "cine")),
    ("Tools/renderapp/RenderKit.h", "eph", ("parh", "brk", "tot", "rite", "phos", "idm", "cine")),
    ("Tools/renderapp/RenderKit.cpp", "eph", ("parh", "brk", "tot", "rite", "phos", "idm", "cine")),
    ("Tools/renderapp/RenderWindow.h", "eph", ("parh", "brk", "tot", "rite", "phos", "idm", "cine")),
    ("Tools/renderapp/RenderWindow.cpp", "eph", ("parh", "brk", "tot", "rite", "phos", "idm", "cine")),
    ("Tools/family/sync_shared.py", "eph", ("tot", "parh", "phos", "rite", "brk", "idm", "cine")),
)
#: files that name their instrument in a string
NAMED = ("Plugin/UpdateCheck.h", "Plugin/UpdateCheck.cpp")
#: instruments whose Core has no folders below it
FLAT = ("phos",)
MANIFEST = os.path.join(HERE, "shared.json")
NOTE = " * @note Shared by the generators; its home is in %s: change it there, then run Tools/family/sync_shared.py.\n"
TOKEN = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|\w+|\S', re.S)


def path_in(who, name):
    """The file in an instrument's repository, relative to it."""
    if who in FLAT:
        name = re.sub(r"^(Core/(?:include/@|src))/(?:fx|synth|compose)/", r"\1/", name)
    return name.replace("@", FAMILY[who][1])


def text(path):
    """A file's text with LF line endings, and the ending it has."""
    with open(path, "rb") as f:
        data = f.read()
    return data.decode("utf-8").replace("\r\n", "\n"), "\r\n" if b"\r\n" in data else "\n"


def written(who, home, name, s):
    """The home's text as an instrument's copy."""
    if name.endswith(".py"):
        return s
    (_, from_dir, from_ns, from_name), (_, to_dir, to_ns, to_name) = FAMILY[home], FAMILY[who]
    # (The history in a head comment -- "copied from ...; namespace eph, prefix EPH_." -- keeps its names.)
    s = re.sub(r"\b%s(?=::)|(?<=namespace )%s(?=\s*(?:\{|$))" % (from_ns, from_ns), to_ns, s, flags=re.M)
    sub = r'(#include ")%s/' % from_dir + (r"(?:(?:fx|synth|compose)/)?" if who in FLAT else "")
    s = re.sub(sub, r"\1%s/" % to_dir, s)
    s = re.sub(r"\b%s_(?=[A-Z])" % from_dir.upper(), to_dir.upper() + "_", s)
    if name in NAMED:
        s = re.sub(r'"[^"\n]*"', lambda m: m.group(0).replace(from_name, to_name), s)
    top = s.index("/**")
    head = s.find(" * @author", top, s.index("\n */", top))
    head = head if head > 0 else s.index("\n */", top) + 1
    return s[:head] + NOTE % FAMILY[home][3] + s[head:]


def digest(s):
    """The hash of a file's text."""
    return hashlib.sha256(s.encode()).hexdigest()


def code(s):
    """The tokens of a file without its comments."""
    return [t for t in TOKEN.findall(s) if not t.startswith(("//", "/*"))]


def main():
    """Writes the copies, or checks them."""
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--check", action="store_true", help="only compare, exit 1 on a difference")
    ap.add_argument("--dry", action="store_true", help="only name the copies that would be written")
    ap.add_argument("--to", choices=sorted(FAMILY), help="write the copies of one instrument only")
    ap.add_argument("--code", action="store_true", help="write also where more than comments changes")
    ap.add_argument("--force", action="store_true", help="write also over a copy that was changed by hand")
    args = ap.parse_args()
    me = next(k for k, v in FAMILY.items() if os.path.isdir(os.path.join(REPO, "Core", "include", v[1])))
    root = os.path.dirname(REPO)
    there = {k: os.path.join(root, v[0]) for k, v in FAMILY.items()
             if os.path.isdir(os.path.join(root, v[0], "Core", "include", v[1]))}
    there[me] = REPO
    if not args.check:
        if len(there) < len(FAMILY):
            sys.exit("sync_shared: the instruments' folders have to stand side by side to write the copies")
        hashes, held, count, edited = {who: {} for who in FAMILY}, [], 0, []
        last = {}
        for who in FAMILY:
            with open(os.path.join(there[who], "Tools", "family", "shared.json"), encoding="utf-8") as f:
                last[who] = json.load(f)
        for name, home, copies in SHARED:
            s = text(os.path.join(there[home], path_in(home, name)))[0]
            hashes[home][name] = digest(s)
            for who in copies:
                if args.to not in (None, who):
                    continue
                dst = os.path.join(there[who], path_in(who, name))
                old, eol = text(dst) if os.path.isfile(dst) else ("", "\n")
                new = written(who, home, name, s)
                hashes[who][name] = digest(new)
                if new == old:
                    continue
                if old and not args.force and last[who].get(name) not in (None, digest(old)):
                    # Neither the home's text nor the copy last written: somebody's work, in the wrong place.
                    edited.append("%s (its home: %s)" % (os.path.relpath(dst, root), FAMILY[home][3]))
                    hashes[who][name] = last[who][name]
                    continue
                same = name.endswith(".py") or not old or code(new) == code(old)
                if not same and not args.code:
                    held.append(os.path.relpath(dst, root))
                    continue
                count += 1
                if args.dry:
                    print("would write", os.path.relpath(dst, root), "" if same else "(code)")
                    continue
                os.makedirs(os.path.dirname(dst), exist_ok=True)
                with open(dst, "wb") as f:
                    f.write(new.replace("\n", eol).encode("utf-8"))
        if held:
            print("sync_shared: the code would change here, so nothing was written (--code writes it; a sound may change):\n  "
                  + "\n  ".join(held))
            return 1
        for who in FAMILY if not args.dry else ():
            if args.to not in (None, who):
                continue
            with open(os.path.join(there[who], "Tools", "family", "shared.json"), "w", encoding="utf-8", newline="\n") as f:
                json.dump(hashes[who], f, indent=1)
                f.write("\n")
        print("sync_shared: %d files, %d copies %s" % (len(SHARED), count, "to write" if args.dry else "written"))
        if edited:
            print("sync_shared: left alone, changed by hand (move the change to the home, or --force):\n  " + "\n  ".join(edited))
            return 1
        return 0
    with open(MANIFEST, encoding="utf-8") as f:
        hashes = json.load(f)
    bad, count = [], 0
    for name, home, copies in SHARED:
        if me != home and me not in copies:
            continue
        count += 1
        if digest(text(os.path.join(REPO, path_in(me, name)))[0]) != hashes.get(name):
            bad.append("%s differs from Tools/family/shared.json%s" % (
                path_in(me, name), ": run sync_shared.py" if me == home else ": a copy; its home is " + FAMILY[home][3]))
    print("sync_shared: %d files in sync" % count if not bad else "sync_shared:\n  " + "\n  ".join(bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
