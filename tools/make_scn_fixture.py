#!/usr/bin/env python3
"""Generate a minimal, copyright-free PSB v3 SCN fixture for CI tests.

The bytes follow the exact layout tools/psb_scn.py decodes (header fields,
name trie, string table, recursive objects), so the C++ ScnEngine and the
Python reader both accept it.  Content is synthetic (no game resources):
one real scene with two Chinese dialogue lines, one 2-choice select, and a
next jump.  Language slots: 0=JP, 1=EN, 2=zh-CN, 3=zh-TW.

Usage: python tools/make_scn_fixture.py [out.scn]
"""
from __future__ import annotations

import struct
import sys
from pathlib import Path

# ---- PSB primitive encoders (inverse of psb_scn.py) ----

def compact(n: int) -> bytes:
    """Minimal little-endian unsigned int (1..8 bytes)."""
    if n == 0:
        return b"\x00"
    out = bytearray()
    while n:
        out.append(n & 0xFF)
        n >>= 8
    return bytes(out)


def array_n(values: list[int]) -> bytes:
    """ArrayN: marker 0x0D+nbytes, count, entry-marker 0x0C+width, packed ints."""
    if not values:
        width = 1
    else:
        width = max(len(compact(v)) for v in values)
        width = max(width, 1)
    nbytes = max(len(compact(len(values))), 1)
    return (bytes([0x0C + nbytes]) + compact(len(values)) +
            bytes([0x0C + width]) +
            b"".join(v.to_bytes(width, "little") for v in values))


class Builder:
    def __init__(self) -> None:
        self.strings: list[str] = []
        self._str_idx: dict[str, int] = {}

    def sidx(self, s: str) -> int:
        if s not in self._str_idx:
            self._str_idx[s] = len(self.strings)
            self.strings.append(s)
        return self._str_idx[s]

    # Object encoding uses type markers from psb_scn.py::_unpack.
    def enc_string(self, s: str) -> bytes:
        idx = self.sidx(s)
        raw = compact(idx)
        return bytes([0x14 + len(raw)]) + raw      # 0x15..0x18

    def enc_int(self, v: int) -> bytes:
        if v == 0:
            return b"\x04"
        raw = v.to_bytes((v.bit_length() + 8) // 8 or 1, "little", signed=False)
        return bytes([0x04 + len(raw)]) + raw       # 0x05..0x0C

    def enc_float(self, v: float) -> bytes:
        # Marker 0x1D: 4 bytes of IEEE754 float32, little-endian. The real
        # game stores `volume` this way, so the fixture exercises the Double
        # branch of the decoder rather than the integer one.
        return b"\x1d" + struct.pack("<f", v)

    def enc_array(self, items: list[bytes]) -> bytes:
        # list: 0x20, offsets ArrayN, then payload; offsets are relative to
        # the start of the concatenated payload block.
        offs: list[int] = []
        payload = bytearray()
        for it in items:
            offs.append(len(payload))
            payload += it
        # list (0x20) has a single offsets array; psb_scn.py unpacks each
        # item at payload_start + off.
        return (b"\x20" + array_n(offs) + bytes(payload))

    def enc_dict(self, pairs: list[tuple[str, bytes]], names: dict[str, int]) -> bytes:
        name_idx = [names[k] for k, _ in pairs]
        offs: list[int] = []
        payload = bytearray()
        for _, val in pairs:
            offs.append(len(payload))
            payload += val
        return b"\x21" + array_n(name_idx) + array_n(offs) + bytes(payload)


def build_names(names: list[str]) -> tuple[bytes, dict[str, int]]:
    """Build the PSB v2+ name trie, mirroring FreeMote's PrefixTree.Build.

    Arrays map to psb_scn.py as: charset=offsets, names_data=tree,
    name_indexes=names. Decoder (FreeMote.PrefixTree.Load):
        idx = names[i]; chr = tree[idx]
        while chr != 0:
            code = tree[chr]; d = offsets[code]; byte = chr - d; chr = code
            list.add(byte)
        string = bytes(reversed(list))
    So tree[childId] = parentId, offsets[parentId] = base, and a node's id
    = base + char. A terminal (char 0) child's id is stored in names[].
    """
    root = {"children": {}, "id": 0}
    for name in names:
        node = root
        for ch in name.encode("utf-8"):
            if ch not in node["children"]:
                node["children"][ch] = {"children": {}, "id": -1}
            node = node["children"][ch]
        node["children"][0] = {"children": {}, "id": -1, "terminal": True}

    offsets: dict[int, int] = {}   # parentId -> base
    tree: dict[int, int] = {}      # childId -> parentId
    name_ids: dict[str, int] = {}
    slot = [300]                   # allocate child-id windows above byte range

    def assign(node: dict, parent_id: int, terminal_name: str | None) -> None:
        if not node["children"]:
            return
        base = slot[0]
        slot[0] += 256
        offsets[parent_id] = base
        for ch, child in node["children"].items():
            cid = base + ch
            child["id"] = cid
            tree[cid] = parent_id
            if ch == 0 and child.get("terminal") and terminal_name is not None:
                name_ids[terminal_name] = cid
            assign(child, cid, None)

    for name in names:
        node = root
        for ch in name.encode("utf-8"):
            node = node["children"][ch]
        # locate terminal child id via root walk (assign root once, then use)
    assign(root, 0, None)
    # name_ids filled during assign for terminal children; but terminal_name
    # wasn't threaded, so map explicitly by re-walking using offsets.
    offsets_arr_len = max([0] + list(offsets.keys()) + list(offsets.values())) + 1
    tree_arr_len = max([0] + list(tree.keys())) + 1
    off_arr = [0] * offsets_arr_len
    tree_arr = [0] * tree_arr_len
    for k, v in offsets.items(): off_arr[k] = v
    for k, v in tree.items(): tree_arr[k] = v

    # name_indexes stores the TERMINAL node id (= base_of_last_char + 0).
    # Decoder: chr = tree[terminal] = last char node, emits last byte, walks up.
    for name in names:
        cur_id = 0
        for ch in name.encode("utf-8"):
            base = off_arr[cur_id] if cur_id < len(off_arr) else 0
            cur_id = base + ch
        base_last = off_arr[cur_id] if cur_id < len(off_arr) else 0
        name_ids[name] = base_last   # terminal child id (char 0)

    indexes_arr = [name_ids[n] for n in names]
    return (array_n(off_arr) + array_n(tree_arr) + array_n(indexes_arr)), name_ids


def build() -> bytes:
    b = Builder()
    # Names used as dictionary keys throughout the object tree.
    key_names = [
        "scenes", "label", "texts", "nexts", "selects", "name",
        "language", "text", "target", "storage", "title", "firstLine",
        "spCount", "lines", "postevals", "render", "selidx", "tag",
        # Audio (mirrors the real game's environment snapshot shape)
        "data", "bgm", "replay", "filename", "loop", "volume", "update",
        "state", "voice",
    ]
    names_blob, _trie_ids = build_names(key_names)
    # Dict keys reference names by their INDEX in the decoded name list,
    # not by trie node id.
    name_index = {k: i for i, k in enumerate(key_names)}

    # Dialogue helpers.
    def lang(jp: str, en: str, zh: str, tw: str) -> bytes:
        # Each language slot in real SCN is [null, "text"].
        slots = []
        for t in (jp, en, zh, tw):
            slots.append(b.enc_array([b"\x01", b.enc_string(t)]))
        return b.enc_array(slots)

    def env_with_bgm(bgm_name: str, loop: bool, volume: float) -> bytes:
        """Environment snapshot carrying one BGM entry, as the real game does.

        Shape: {data:[["bgm","bgm",{replay:{filename,loop,volume},update:{state:1}}]]}
        """
        state = b.enc_dict([
            ("replay", b.enc_dict([
                ("filename", b.enc_string(bgm_name)),
                ("loop", b.enc_int(1 if loop else 0)),
                ("volume", b.enc_float(volume)),
            ], name_index)),
            ("update", b.enc_dict([("state", b.enc_int(1))], name_index)),
        ], name_index)
        entry = b.enc_array([b.enc_string("bgm"), b.enc_string("bgm"), state])
        return b.enc_dict([("data", b.enc_array([entry]))], name_index)

    def voice_field(voice_id: str | None) -> bytes:
        """texts[i][3] is [{voice:"id"}] in the real game, null when silent."""
        if not voice_id:
            return b"\x01"
        return b.enc_array([b.enc_dict([("voice", b.enc_string(voice_id))], name_index)])

    def text_entry(speaker: str | None, jp: str, en: str, zh: str, tw: str,
                   voice_id: str | None = None, env: bytes | None = None) -> bytes:
        who = b.enc_string(speaker) if speaker else b"\x01"
        voice = b"\x01"
        variants = lang(jp, en, zh, tw)
        voices = voice_field(voice_id)
        line_no = b.enc_int(1)
        environment = env if env is not None else b"\x01"
        return b.enc_array([who, voice, variants, voices, line_no, environment])

    bgm_env = env_with_bgm("fixture_bgm", True, 100.0)
    # Both lines snapshot the same track: the translator must emit ONE
    # [playbgm], not one per line, or the music would restart on every click.
    t1 = text_entry("芳乃", "桜が咲いた。", "Cherry blossoms bloomed.",
                    "樱花开了。", "櫻花開了。",
                    voice_id="fixture_voice_001", env=bgm_env)
    t2 = text_entry(None, "今日はいい天気だ。", "What a nice day.",
                    "今天天气真好。", "今天天氣真好。", env=bgm_env)

    # Choice: flat dict with language[] + target, like 507.scn.
    def choice(label: str, target: str) -> bytes:
        return b.enc_dict([
            ("language", lang(label, label, label, label)),
            ("text", b.enc_string(label)),
            ("target", b.enc_string(target)),
            ("storage", b.enc_string("fixture.ks")),
            ("selidx", b.enc_int(0)),
        ], name_index)

    sel_scene = b.enc_dict([
        ("label", b.enc_string("*fixture_select")),
        ("title", b.enc_string("fixture select")),
        ("firstLine", b.enc_int(0)),
        ("spCount", b.enc_int(0)),
        ("lines", b.enc_array([])),
        ("selects", b.enc_array([choice("左の道", "*fixture_a"),
                                  choice("右の道", "*fixture_b")])),
    ], name_index)

    main_scene = b.enc_dict([
        ("label", b.enc_string("*fixture_start")),
        ("title", b.enc_string("fixture")),
        ("firstLine", b.enc_int(0)),
        ("spCount", b.enc_int(0)),
        ("lines", b.enc_array([])),
        ("texts", b.enc_array([t1, t2])),
        ("nexts", b.enc_array([b.enc_dict([
            ("storage", b.enc_string("fixture.ks")),
            ("target", b.enc_string("*fixture_select")),
        ], name_index)])),
    ], name_index)

    branch_a = b.enc_dict([
        ("label", b.enc_string("*fixture_a")),
        ("title", b.enc_string("a")),
        ("firstLine", b.enc_int(0)),
        ("spCount", b.enc_int(0)),
        ("lines", b.enc_array([])),
        ("texts", b.enc_array([text_entry("芳乃", "左へ行く。", "Go left.",
                                          "往左走。", "往左走。")])),
    ], name_index)

    root = b.enc_dict([
        ("name", b.enc_string("fixture.ks")),
        ("scenes", b.enc_array([main_scene, sel_scene, branch_a])),
    ], name_index)

    # Layout: header(44) | names | strings-offsets | void | string-data |
    #         entries(root)
    header_len = 44
    off_names = header_len
    off_names_end = off_names + len(names_blob)

    off_str = off_names_end
    str_offsets = []
    cur = 0
    str_data = bytearray()
    for s in b.strings:
        str_offsets.append(cur)
        raw = s.encode("utf-8") + b"\x00"
        str_data += raw
        cur += len(raw)
    str_offsets_blob = array_n(str_offsets)
    off_strdata = off_str + len(str_offsets_blob)
    off_entries = off_strdata + len(str_data)

    # 8 layout fields + a checksum word (version>2 reads offset 40).
    fields = struct.pack("<9I", header_len, off_names, off_str, off_strdata,
                         off_entries, off_entries, off_entries + len(root),
                         off_entries, 0)
    header = b"PSB\x00" + struct.pack("<HH", 3, 0) + fields
    assert len(header) == 44, len(header)
    return header + names_blob + str_offsets_blob + bytes(str_data) + root


def build_list() -> bytes:
    """Build a synthetic scenario catalogue, mirroring the real scenelist.scn.

    The real file holds a "list" array whose items carry storage / target /
    title / textCount, plus a "map" from storage+target to the list index.
    """
    b = Builder()
    # The real catalogue's "map" is keyed by "storage*target", and those keys
    # live in the PSB name table, so they must be registered as names.
    map_keys = ["fixture.ks*fixture_start", "fixture.ks*fixture_select",
                "fixture.ks*fixture_a", "fixture.ks*fixture_b"]
    key_names = ["list", "map", "selects", "storage", "target", "textCount",
                 "title"] + map_keys
    name_index = {k: i for i, k in enumerate(key_names)}
    names_blob, _trie_ids = build_names(key_names)

    def item(storage: str, target: str, title: str, count: int) -> bytes:
        return b.enc_dict([
            ("selects", b"\x01"),
            ("storage", b.enc_string(storage)),
            ("target", b.enc_string(target)),
            ("textCount", b.enc_int(count)),
            ("title", b.enc_string(title)),
        ], name_index)

    items = [
        item("fixture.ks", "*fixture_start", "fixture chapter 1", 2),
        item("fixture.ks", "*fixture_select", "fixture chapter 1", 0),
        item("fixture.ks", "*fixture_a", "fixture branch A", 1),
        item("fixture.ks", "*fixture_b", "fixture branch B", 1),
    ]
    root = b.enc_dict([
        ("list", b.enc_array(items)),
        ("map", b.enc_dict([
            (map_keys[0], b.enc_int(0)),
            (map_keys[1], b.enc_int(1)),
            (map_keys[2], b.enc_int(2)),
            (map_keys[3], b.enc_int(3)),
        ], name_index)),
    ], name_index)

    header_len = 44
    off_names = header_len
    off_names_end = off_names + len(names_blob)
    off_str = off_names_end
    str_offsets = []
    cur = 0
    str_data = bytearray()
    for s in b.strings:
        str_offsets.append(cur)
        raw = s.encode("utf-8") + b"\x00"
        str_data += raw
        cur += len(raw)
    str_offsets_blob = array_n(str_offsets)
    off_strdata = off_str + len(str_offsets_blob)
    off_entries = off_strdata + len(str_data)
    fields = struct.pack("<9I", header_len, off_names, off_str, off_strdata,
                         off_entries, off_entries, off_entries + len(root),
                         off_entries, 0)
    header = b"PSB\x00" + struct.pack("<HH", 3, 0) + fields
    assert len(header) == 44, len(header)
    return header + names_blob + str_offsets_blob + bytes(str_data) + root


def main() -> None:
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parent.parent / "dist" / "fixtures" / "scn-fixture.scn"
    out.parent.mkdir(parents=True, exist_ok=True)
    blob = build()
    out.write_bytes(blob)
    print(f"wrote {out} ({len(blob)} bytes)")

    list_out = out.with_name("scnlist-fixture.scn")
    list_blob = build_list()
    list_out.write_bytes(list_blob)
    print(f"wrote {list_out} ({len(list_blob)} bytes)")


if __name__ == "__main__":
    main()
