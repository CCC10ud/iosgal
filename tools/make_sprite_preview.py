#!/usr/bin/env python3
"""Composite a real character sprite from the game's own tables.

This is the reference implementation of the sprite rules, used to verify the
C++ engine against the real archive:

  fgimage\\<name>.stand          base artwork + level offsets
  fgimage\\<dir>\\<base>_<n>.txt  layer table (positions and ids)
  fgimage\\<name>a_info.txt      index: which layers a (dress, face) selects

Usage:
    python tools/make_sprite_preview.py <data.xp3> <character> <dress> <face> [...]
"""
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import xp3_cxdec as X  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "dist" / "sprite-preview"


def decode(b):
    if b[:2] == b"\xff\xfe":
        return b[2:].decode("utf-16-le", errors="replace")
    if b[:2] == b"\xfe\xff":
        return b[2:].decode("utf-16-be", errors="replace")
    return b.decode("utf-8", errors="replace")


class Archive:
    def __init__(self, path):
        self.data, entries = X.parse_index(str(path))
        self.index = {e["name"]: e for e in entries}

    def get(self, name):
        return X.read_entry(None, self.data, self.index[name], decrypt=False)

    def find_dir(self, stem):
        """Locate the directory holding <base>_<n>.txt for a character.

        The directory is usually numbered ("fgimage\\１芳乃"), so the stem
        is matched as a suffix rather than an exact path.
        """
        for n in sorted(self.index):
            if not n.startswith("fgimage\\"):
                continue
            base = n.rsplit("\\", 1)[-1]
            if base.endswith("_0.txt") and base[:-len("_0.txt")] == stem:
                return n.rsplit("\\", 1)[0]
        return None


def load_tables(ar, character, stem):
    dir_path = ar.find_dir(stem)
    if not dir_path:
        raise SystemExit("找不到图层目录: " + stem)
    table = decode(ar.get(dir_path + "\\" + stem + "_0.txt"))
    info = decode(ar.get("fgimage\\" + stem + "_info.txt"))

    rows = [l.split("\t") for l in table.splitlines() if l.strip()]
    canvas = (int(rows[1][4]), int(rows[1][5]))
    layers = {}
    for f in rows[2:]:
        if len(f) >= 11 and f[9].strip():
            layers.setdefault(int(f[9]), {
                "name": f[1].strip(), "grp": f[10].strip(),
                "l": int(f[2]), "t": int(f[3]),
                "w": int(f[4]), "h": int(f[5]),
            })

    # A group is named by the standalone layer whose id equals the group id.
    group_name = {}
    for lid, L in layers.items():
        if L["grp"]:
            continue
        if any(x["grp"] == str(lid) for x in layers.values()):
            group_name[L["name"]] = str(lid)

    faces, dresses = {}, {}
    for line in info.splitlines():
        f = line.split("\t")
        if len(f) < 4:
            continue
        if f[0] == "face" and f[2] == "base":
            faces.setdefault(f[1], []).append(f[3])
        elif f[0] == "dress":
            dresses.setdefault(f[1], []).append((f[3], f[4] if len(f) > 4 else ""))
    return dir_path, stem, layers, group_name, faces, dresses, canvas


def select(dress, face, layers, group_name, faces, dresses):
    picks, diff = [], None
    for variant, name in dresses.get(dress, []):
        if diff is None:
            diff = variant
        elif variant != diff:
            continue
        if name in [p[1]["name"] for p in picks]:
            continue
        # Dress layers are standalone (no group); match them by name.
        for lid, L in layers.items():
            if L["name"] == name and not L["grp"]:
                picks.append((lid, L))
                break
    for value in faces.get(face, []):
        group, _, name = value.partition("/")
        gid = group_name.get(group, "")
        for lid, L in layers.items():
            if L["name"] == name and (not gid or L["grp"] == gid):
                picks.append((lid, L))
                break
    return picks


def composite(ar, dir_path, stem, picks, out_png, canvas):
    """Blend the selected layers onto the canvas declared by the layer table.

    Every layer carries its own position (left/top) inside that canvas, so
    the canvas has to be the full size -- using the first layer's size would
    clip the face layers, which sit further right than the body layer.
    """
    OUT.mkdir(parents=True, exist_ok=True)
    cw, ch = canvas
    inputs = ["-f", "lavfi", "-i", "color=c=black@0.0:s=%dx%d" % (cw, ch)]
    chain = "[0:v]format=rgba[c0];"
    last = len(picks) - 1
    for i, (lid, L) in enumerate(picks):
        src = OUT / ("%s_%d.webp" % (stem, lid))
        src.write_bytes(ar.get("%s\\%s_0_%d.tlg" % (dir_path, stem, lid)))
        png = OUT / ("%s_%d.png" % (stem, lid))
        subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-y",
                        "-i", str(src), str(png)], check=True)
        inputs.append("-i")
        inputs.append(str(png))
        # Input 0 is the canvas, so layer i is input i+1.
        label = "vout" if i == last else "c%d" % (i + 1)
        chain += ("[%d:v]format=rgba[t%d];[c%d][t%d]overlay=%d:%d[%s];"
                  % (i + 1, i, i, i, L["l"], L["t"], label))
    subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-y"]
                   + inputs + ["-filter_complex", chain, "-map", "[vout]",
                               "-frames:v", "1", str(out_png)],
                   check=True)


def main():
    if len(sys.argv) < 5:
        print(__doc__)
        return 2
    xp3 = Path(sys.argv[1])
    character = sys.argv[2]
    dress = sys.argv[3]
    faces = sys.argv[4:]
    ar = Archive(xp3)
    # The .stand file lists the base artwork names ("芳乃a", "芳乃b"); the
    # first one is the stem used by the layer table and the index file.
    stand = decode(ar.get("fgimage\\" + character + ".stand"))
    names = stand.split("filename:")[1:]
    stem = names[0].split("'")[1] if names else character + "a"
    dir_path, stem, layers, group_name, faces_map, dresses, canvas = \
        load_tables(ar, character, stem)
    print("角色:", character, "stem:", stem, "图层目录:", dir_path, "画布:", canvas)
    for face in faces:
        picks = select(dress, face, layers, group_name, faces_map, dresses)
        if not picks:
            print("face", face, "没有匹配到层")
            continue
        print("face", face, "->", [(L["name"], lid) for lid, L in picks])
        out = OUT / ("%s_%s_%s.png" % (character, dress, face))
        composite(ar, dir_path, stem, picks, out, canvas)
        print("   ->", out)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
