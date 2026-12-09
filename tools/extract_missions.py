#!/usr/bin/env python3
"""Kerosene - build data/missions.txt (Mission Selector) from YOUR OWN GTA VI game files.

Two ways to use it:

  A. From the game files (needs Python 3 and vicerpf, https://github.com/0x000NULL/vicerpf):

       python tools\\extract_missions.py "C:\\Users\\alexc\\Downloads\\Grand Theft Auto VI" --out data

     It lists every archive in the game folder (vicerpf ls, read only) and reads the mission
     folders out of the paths: <...>/missions/<mission_id>/<sub path>. One row per mission id.
     The mission's name comes from its id (my_mission_02 -> My Mission), its kind from the
     sub path (prep / heist / side / stranger / activity), and its chapter from the folder above
     the mission folder when there is one, else --chapter.

     GTA VI's mission archives aren't public, so the folder pattern is a filter you can change:
     if a listing shows missions under another layout, pass --pattern with a regex that has one
     group for the mission id and one for the sub path, e.g.
       --pattern "/(story|missions)/([a-z0-9_]+)"

     Names and spots ship in the game's own text and map files:
       --names FILE.csv     id,Name per line: the display name to use instead of the id
       --positions FILE     mission spots, either JSON ({"id": [x, y, z], ...}) or lines
                            id|x|y|z: written into the row, so Jump to Start works at once
     Without --positions every row gets 0 0 0 and the noposition flag: stand where the
     mission starts in game and use Mission Selector > Set This Spot From Here.

  B. From locations.txt (no game files, no vicerpf): place-anchored rows, the same idea as
     the list that ships with Kerosene:

       python tools\\extract_missions.py --from-locations data\\locations.txt --out data

     Every picked place is a real, known spot, so the selector works before anything is
     extracted; these are not the game's own missions. --categories picks which places,
     --limit how many (default 60).

Options: --vicerpf PATH (default "vicerpf" on PATH), --listing FILE (parse a saved listing
instead of running vicerpf), --skip-names (don't run "vicerpf names build" first), --out DIR
(default ./data), --chapter NAME, --pattern REGEX, --limit N, --categories A,B,C.
"""
import argparse
import json
import os
import re
import subprocess
import sys
from collections import defaultdict

# A mission id and its sub path in an archive listing. Paths are normalised to forward slashes.
DEFAULT_PATTERN = r"/missions?/([a-z0-9_]+)/([a-z0-9_./\-]+)"

# Words a sub path can carry that say what kind of mission it is (checked in this order).
KINDS = (("prep", "Prep"), ("heist", "Heist"), ("setup", "Setup"), ("side", "Side Mission"),
         ("stranger", "Stranger"), ("random", "Random Event"), ("activity", "Activity"))

# The categories of locations.txt worth anchoring a starter entry on, and the kind each becomes.
LOCATION_CATEGORIES = {
    "Entertainment & Leisure": "Activity",
    "Homes & Apartments": "Meet",
    "Transport": "Travel",
    "Emergency & Government": "Job",
    "Hotels & Motels": "Meet",
}

HEADER = """# Kerosene mission list: Mission Selector reads this file.
# id | chapter | kind | name | x | y | z | time | weather | vehicle | weapons | flags | note
#   x y z: the mission's spot. 0 0 0 (or flags "noposition") means it has none yet: stand where the mission
#          starts in game and use Mission Selector > Set This Spot From Here (saved to missions_fixes.txt).
#   time: HH:MM. weather: a weather type (Time & Weather lists them). vehicle: a model name from vehicles.txt.
#   weapons: Basic, Gunslinger, Heavy or Stealth (the game's own loadouts), or 0-3.
#   flags: starter, approx, noposition (free text, comma separated).
#
# Written by tools/extract_missions.py.
"""


def title_of(mission_id):
    """my_mission_02 -> My Mission 02, so a row reads like a name until --names gives the real one."""
    words = [w for w in re.split(r"[_\-]+", mission_id) if w]
    out = []
    for w in words:
        out.append(w if w.isdigit() else w[:1].upper() + w[1:].lower())
    return " ".join(out) or mission_id


def kind_of(sub):
    low = sub.lower()
    for word, kind in KINDS:
        if word in low:
            return kind
    return "Mission"


def chapter_of(path, default):
    """The folder above missions/ when there is one (chapter01, story000...), else the default."""
    parts = [p for p in path.split("/") if p]
    for i, p in enumerate(parts):
        if p.lower().startswith("mission") and i > 0:
            above = parts[i - 1]
            if above.lower() not in ("data", "levels", "content", "common", "script", "scripts"):
                return title_of(above)
    return default


def clean(s):
    """Nothing that would break the row's pipe columns."""
    return re.sub(r"[|\r\n]+", " ", str(s)).strip()


def run_vicerpf(exe, args):
    r = subprocess.run([exe] + args, capture_output=True, text=True, errors="replace")
    if r.returncode != 0:
        sys.stderr.write(r.stderr)
        raise SystemExit("vicerpf %s failed (%d)" % (" ".join(args), r.returncode))
    return r.stdout.splitlines()


def list_archives(game, exe, skip_names):
    if not skip_names:
        print("vicerpf names build (once, about 8 minutes)...")
        run_vicerpf(exe, ["names", "build", game])
    lines = []
    rpfs = []
    for root, _, files in os.walk(game):
        rpfs += [os.path.join(root, f) for f in files if f.lower().endswith(".rpf")]
    for i, rpf in enumerate(sorted(rpfs), 1):
        print("[%d/%d] listing %s" % (i, len(rpfs), os.path.relpath(rpf, game)))
        lines += run_vicerpf(exe, ["ls", rpf, "-r"])
    return lines


def read_names(path):
    names = {}
    if not path:
        return names
    for raw in open(path, encoding="utf-8", errors="replace").read().splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        parts = [p.strip() for p in re.split(r"[,|\t]", line, maxsplit=1)]
        if len(parts) == 2 and parts[0]:
            names[parts[0].lower()] = clean(parts[1])
    return names


def read_positions(path):
    """id -> (x, y, z): JSON (an object, or a list of objects with id/x/y/z) or id|x|y|z lines."""
    out = {}
    if not path:
        return out
    text = open(path, encoding="utf-8", errors="replace").read()
    try:
        data = json.loads(text)
    except ValueError:
        data = None
    if isinstance(data, dict):
        for k, v in data.items():
            if isinstance(v, (list, tuple)) and len(v) >= 3:
                try:
                    out[str(k).lower()] = (float(v[0]), float(v[1]), float(v[2]))
                except (TypeError, ValueError):
                    pass
            elif isinstance(v, dict) and all(c in v for c in ("x", "y", "z")):
                try:
                    out[str(k).lower()] = (float(v["x"]), float(v["y"]), float(v["z"]))
                except (TypeError, ValueError):
                    pass
    elif isinstance(data, list):
        for e in data:
            if isinstance(e, dict) and "id" in e and all(c in e for c in ("x", "y", "z")):
                try:
                    out[str(e["id"]).lower()] = (float(e["x"]), float(e["y"]), float(e["z"]))
                except (TypeError, ValueError):
                    pass
    if out:
        return out
    for raw in text.splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        parts = [p.strip() for p in line.split("|")]
        if len(parts) >= 4:
            try:
                out[parts[0].lower()] = (float(parts[1]), float(parts[2]), float(parts[3]))
            except ValueError:
                pass
    return out


def from_game_files(a):
    if a.listing:
        lines = open(a.listing, encoding="utf-8", errors="replace").read().splitlines()
    else:
        if not a.game or not os.path.isdir(a.game):
            raise SystemExit("give the game folder (or --listing FILE, or --from-locations FILE)")
        lines = list_archives(a.game, a.vicerpf, a.skip_names)
    pattern = re.compile(a.pattern, re.I)
    found = defaultdict(set)  # mission id -> the sub paths it was seen under
    original = {}              # mission id -> its id as the files spell it
    path_of = {}
    for raw in lines:
        p = raw.strip().replace("\\", "/")
        m = pattern.search(p)
        if not m:
            continue
        mid = m.group(1).lower()
        sub = m.group(2)
        found[mid].add(sub)
        original.setdefault(mid, m.group(1))
        path_of.setdefault(mid, p)
    if not found:
        raise SystemExit("no mission folders found: try another --pattern (see the docstring)")

    names = read_names(a.names)
    pos = read_positions(a.positions)
    rows = []
    for mid in sorted(found):
        sub = sorted(found[mid])[0]
        name = names.get(mid, title_of(original[mid]))
        chapter = chapter_of(path_of[mid], a.chapter)
        kind = kind_of(" ".join(sorted(found[mid])))
        where = pos.get(mid) or pos.get(original[mid].lower())
        if where:
            x, y, z = where
            coords, flags = "%.2f|%.2f|%.2f" % (x, y, z), "approx"
        else:
            coords, flags = "0|0|0", "noposition"
        note = "From the game files: %s" % clean(sub)
        # id|chapter|kind|name|x|y|z|time|weather|vehicle|weapons|flags|note
        rows.append("%s|%s|%s|%s|%s|-|-|-|%s|%s" %
                    (clean(original[mid]), clean(chapter), kind, name, coords, flags, note))
    return rows


def from_locations(a):
    path = a.from_locations
    wanted = [c.strip().lower() for c in (a.categories or "").split(",") if c.strip()]
    if not wanted:
        wanted = [c.lower() for c in LOCATION_CATEGORIES]
    picked = []
    for raw in open(path, encoding="utf-8", errors="replace").read().splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        p = [c.strip() for c in line.split("|")]
        if len(p) < 9:
            continue
        cat, name = p[6], p[8].strip('"')
        if cat.lower() not in wanted or not name:
            continue
        flags = p[7]
        if "closed" in flags or "demolished" in flags:  # nothing to go to
            continue
        try:
            x, y = float(p[1]), float(p[2])
        except ValueError:
            continue
        if abs(x) < 0.5 and abs(y) < 0.5:
            continue
        picked.append((cat, name, x, y, p[9] if len(p) > 9 else p[5]))
    picked.sort(key=lambda t: (t[0], t[1].lower()))
    if len(picked) > a.limit:
        # Spread the cut over the categories, so a big one (Entertainment) doesn't take every row.
        by_cat = defaultdict(list)
        for t in picked:
            by_cat[t[0]].append(t)
        out, i = [], 0
        while len(out) < a.limit:
            added = False
            for cat in sorted(by_cat):
                if i < len(by_cat[cat]) and len(out) < a.limit:
                    out.append(by_cat[cat][i])
                    added = True
            if not added:
                break
            i += 1
        picked = out
    rows = []
    for n, (cat, name, x, y, area) in enumerate(picked, 1):
        kind = LOCATION_CATEGORIES.get(cat, "Activity")
        note = "%s%s (place-anchored, not one of the game's own missions)." % (cat, " - " + area if area else "")
        rows.append("P%03d|Place-anchored|%s|%s|%.1f|%.1f|0|-|-|-|-|starter,approx|%s" %
                    (n, kind, clean(name), x, y, clean(note)))
    if not rows:
        raise SystemExit("no places in %s matched %s" % (path, ",".join(wanted)))
    return rows


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("game", nargs="?", help="GTA VI game folder (the one with the .rpf files)")
    ap.add_argument("--vicerpf", default="vicerpf", help="vicerpf executable (default: on PATH)")
    ap.add_argument("--out", default="data", help="where to write missions.txt (default: ./data)")
    ap.add_argument("--listing", help="parse a saved vicerpf listing instead of running vicerpf")
    ap.add_argument("--skip-names", action="store_true", help="don't run 'vicerpf names build' first")
    ap.add_argument("--pattern", default=DEFAULT_PATTERN, help="regex with the mission id and sub path groups")
    ap.add_argument("--chapter", default="Missions", help="chapter for missions with no chapter folder")
    ap.add_argument("--names", help="id,Name per line: display names")
    ap.add_argument("--positions", help="mission spots: JSON {id: [x,y,z]} or id|x|y|z lines")
    ap.add_argument("--from-locations", help="build place-anchored rows from locations.txt instead")
    ap.add_argument("--categories", help="locations.txt categories to use (comma separated)")
    ap.add_argument("--limit", type=int, default=60, help="most place-anchored rows (default 60)")
    a = ap.parse_args()

    rows = from_locations(a) if a.from_locations else from_game_files(a)
    os.makedirs(a.out, exist_ok=True)
    path = os.path.join(a.out, "missions.txt")
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(HEADER)
        for r in rows:
            f.write(r + "\n")
    print("wrote %d missions to %s" % (len(rows), path))
    chapters = defaultdict(int)
    spots = 0
    for r in rows:
        parts = r.split("|")
        chapters[parts[1]] += 1
        if parts[4] not in ("0", "0.0", "0.00"):
            spots += 1
    for c in sorted(chapters):
        print("  %-28s %d" % (c, chapters[c]))
    print("  %d with a spot, %d without (Set This Spot From Here in game)" % (spots, len(rows) - spots))
    if not spots:
        print("  tip: --positions FILE attaches spots, or --from-locations writes starter rows that have them")


if __name__ == "__main__":
    main()
