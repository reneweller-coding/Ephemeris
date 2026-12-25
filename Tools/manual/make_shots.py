"""Ephemeris -- the manual's screenshots: every page as a whole, from the standalone, muted.

    python Tools/manual/make_shots.py [path\\to\\Ephemeris.exe]   -> docs/screenshots/tab_NN.png

Each tab is its own run of the standalone in the screenshot mode: the seed 4242, the playhead at beat 400, and
EPH_SHOT_FULL, which grows the window until nothing of the page in front scrolls, so every knob is in the picture.
The runs are muted (EPH_SHOT forces it). A page is a tab, or one of the small tabs of a tab of several (EPH_SUBTAB:
Synths, Rooms, Mixer); the pictures are numbered in the order of PAGES, which chapters.txt refers to. Besides, docs/screenshot.png: the rack at the window's usual size, the
picture on the project's front page; docs/screenshots/concert.png, a 60-minute concert, and docs/screenshots/zoom.png,
the arrange view zoomed in on a build (EPH_SHOT_ZOOM), after Parhelion's.
"""
import os
import subprocess
import sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(__file__), "..", ".."))
# (name, tab, small tab or None): the frame's order of the tabs (01.10.2026).
PAGES = [("Set", 0, None), ("Arrange", 1, None), ("Rack", 2, None),
         ("Row Voices", 3, 0), ("Lead", 3, 1), ("Drone", 3, 2), ("Poly", 3, 3), ("Tape Keys", 3, 4), ("Strings", 3, 5),
         ("Atmosphere", 4, None), ("Drums", 5, None), ("Echo + Spring", 6, 0), ("Hall", 6, 1),
         ("Console", 7, 0), ("Master", 7, 1), ("Perform", 8, None), ("Export", 9, None), ("Style", 10, None),
         ("Guitar", 3, 6)]   # (behind the rest, so the other pictures keep their numbers)
RACK = 2


def shot(exe, page, path, full, extra=None):
    name, tab, sub = PAGES[page]
    env = dict(os.environ, EPH_MUTE="1", EPH_SEED="4242", EPH_PLAY="1", EPH_SHOT_AT="400", EPH_TAB=str(tab), EPH_SHOT=path)
    env.pop("EPH_SUBTAB", None)
    if sub is not None:
        env["EPH_SUBTAB"] = str(sub)
    env.update(extra or {})
    if full:
        env["EPH_SHOT_FULL"] = "1"
        env["FAMILY_NO_SECTIONS"] = "1"   # every page whole in its picture, its sections at once (Frame.h, 01.10.2026)
    else:
        env.pop("EPH_SHOT_FULL", None)
        env.pop("FAMILY_NO_SECTIONS", None)
    if os.path.exists(path):
        os.remove(path)
    subprocess.run([exe], env=env, timeout=600, check=False)
    if not os.path.exists(path):
        sys.exit("no picture of page %d (%s)" % (page, name))
    print("%-14s %s" % (name, os.path.relpath(path, ROOT)))


def check_distinct(out):
    """Exits when two small tabs of one tab came out as the same page (02.10.2026).

    A small tab the screenshot mode did not reach leaves the page before it in front, and its picture is that page
    again (01.10.2026: the Mixer's "Buses and Master" and "Decks" showed the Console). The pages of one synth module
    look alike by design, so the check reads the row of small tabs, where the lit one moves: measured in the band
    y 200..270, a missed small tab differs from the page before it in 0 to 109 pixels (by more than 24 levels), two
    different small tabs in 4091 to 6007. Under 1000 is the same small tab.
    """
    from PIL import Image, ImageChops
    same = []
    for i in range(len(PAGES)):
        for j in range(i + 1, len(PAGES)):
            if PAGES[i][2] is None or PAGES[i][1] != PAGES[j][1]:
                continue
            a, b = (Image.open(os.path.join(out, "tab_%02d.png" % k)).convert("L").crop((0, 200, 1280, 270)) for k in (i, j))
            if sum(ImageChops.difference(a, b).histogram()[25:]) < 1000:
                same.append("%s (tab_%02d) and %s (tab_%02d)" % (PAGES[i][0], i, PAGES[j][0], j))
    if same:
        sys.exit("the same small tab twice: " + "; ".join(same))
    print("every small tab its own picture")


def main():
    exe = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "bin", "msvc", "Ephemeris.exe")
    out = os.path.join(ROOT, "docs", "screenshots")
    os.makedirs(out, exist_ok=True)
    for page in range(len(PAGES)):
        shot(exe, page, os.path.join(out, "tab_%02d.png" % page), True)
    shot(exe, RACK, os.path.join(out, "concert.png"), False, {"EPH_SETS": "compose.concert_minutes=60", "EPH_SHOT_AT": "900"})
    shot(exe, RACK, os.path.join(out, "zoom.png"), False, {"EPH_SHOT_ZOOM": "360:520"})
    shot(exe, RACK, os.path.join(ROOT, "docs", "screenshot.png"), False)
    check_distinct(out)


if __name__ == "__main__":
    main()
