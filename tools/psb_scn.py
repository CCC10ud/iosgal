#!/usr/bin/env python3
"""Minimal PSB/SCN reader for Kirikiri compiled scenario files.

Reference: UlyssesWu/FreeMote (FreeMote.Psb/Psb.cs, PsbValues.cs,
FreeMote/PsbHeader.cs).  Only the *plain* PSB v2/v3/v4 layout is needed for
The game's scn\\*.scn files: header is not encrypted and the body starts
with a valid ArrayN marker, so no XOR key is required.

Usage:
  python psb_scn.py FILE --keys
  python psb_scn.py FILE --summary
  python psb_scn.py FILE --dump scenes --limit 1
"""
from __future__ import annotations

import argparse
import json
import struct
from pathlib import Path


class PsbError(Exception):
    pass


class ResourceRef:
    def __init__(self, index: int, extra: bool = False):
        self.index = index
        self.extra = extra

    def __repr__(self) -> str:
        return f"<resource {self.index}{' extra' if self.extra else ''}>"


class PSB:
    def __init__(self, data: bytes):
        self.data = data
        self._parse_header()
        self._parse_names()
        self._parse_strings()
        self.root = self._unpack(self.off_entries)

    # ---------- low level ----------
    def _u8(self, pos: int) -> int:
        if pos >= len(self.data):
            raise PsbError(f"read past EOF at {pos}")
        return self.data[pos]

    def _read(self, pos: int, n: int) -> bytes:
        if n < 0 or pos + n > len(self.data):
            raise PsbError(f"read {n} bytes past EOF at {pos}")
        return self.data[pos : pos + n]

    @staticmethod
    def _compact(buf: bytes) -> int:
        return int.from_bytes(buf, "little", signed=False)

    def _parse_header(self) -> None:
        d = self.data
        if len(d) < 44 or d[:3] != b"PSB":
            raise PsbError("not a PSB file")
        self.version = struct.unpack_from("<H", d, 4)[0]
        self.header_encrypt = struct.unpack_from("<H", d, 6)[0]
        fields = struct.unpack_from("<8I", d, 8)
        (
            self.header_length,
            self.off_names,
            self.off_strings,
            self.off_strings_data,
            self.off_chunk_offsets,
            self.off_chunk_lengths,
            self.off_chunk_data,
            self.off_entries,
        ) = fields
        if self.version > 2:
            self.checksum = struct.unpack_from("<I", d, 36)[0]
        self.header_len = 40 if self.version < 3 else (56 if self.version > 3 else 44)
        if self.header_length != self.header_len or self.off_names != self.header_len:
            raise PsbError("encrypted/odd PSB header is not supported by this reader")
        marker = self._u8(self.header_len)
        if not (0x0D <= marker <= 0x14):
            raise PsbError("PSB body appears encrypted (no ArrayN marker)")

    def _psb_array(self, pos: int) -> tuple[list[int], int]:
        t = self._u8(pos)
        if not (0x0D <= t <= 0x14):
            raise PsbError(f"bad array marker 0x{t:02X} at {pos}")
        n = t - 0x0C
        count = self._compact(self._read(pos + 1, n))
        p = pos + 1 + n
        entry_t = self._u8(p)
        if not (0x0C <= entry_t <= 0x14):
            raise PsbError(f"bad array entry marker 0x{entry_t:02X} at {p}")
        width = entry_t - 0x0C
        p += 1
        buf = self._read(p, count * width)
        return [self._compact(buf[i * width : (i + 1) * width]) for i in range(count)], p + count * width

    def _parse_names(self) -> None:
        pos = self.off_names
        charset, pos = self._psb_array(pos)
        names_data, pos = self._psb_array(pos)
        name_indexes, pos = self._psb_array(pos)
        self.names: list[str] = []
        for idx in name_indexes:
            out: list[int] = []
            chr_ = names_data[idx]
            while chr_ != 0:
                code = names_data[chr_]
                out.append(chr_ - charset[code])
                chr_ = code
            self.names.append(bytes(reversed(out)).decode("utf-8"))

    def _parse_strings(self) -> None:
        self.string_offsets, _ = self._psb_array(self.off_strings)
        self._string_cache: dict[int, str] = {}

    def _string(self, idx: int) -> str:
        if idx in self._string_cache:
            return self._string_cache[idx]
        pos = self.off_strings_data + self.string_offsets[idx]
        end = self.data.index(0, pos)
        value = self.data[pos:end].decode("utf-8")
        self._string_cache[idx] = value
        return value

    def _unpack(self, pos: int):
        t = self._u8(pos)
        p = pos + 1
        if t == 0x00 or t == 0x01:
            return None
        if t == 0x02:
            return False
        if t == 0x03:
            return True
        if t == 0x04:
            return 0
        if 0x05 <= t <= 0x0C:
            n = t - 0x04 if t <= 0x08 else t - 0x09
            raw = self._read(p, n)
            if t <= 0x08:
                return int.from_bytes(raw, "little", signed=True)
            return int.from_bytes(raw + b"\x00" * (8 - n), "little", signed=True)
        if 0x0D <= t <= 0x14:
            values, _ = self._psb_array(p - 1)
            return values
        if 0x15 <= t <= 0x18:
            n = t - 0x14
            idx = self._compact(self._read(p, n))
            return self._string(idx)
        if 0x19 <= t <= 0x1C:
            n = t - 0x18
            return ResourceRef(self._compact(self._read(p, n)))
        if 0x1D <= t <= 0x1F or t == 0x04:
            n = 4 if t == 0x1D else (4 if t == 0x1E else 8)
            fmt = "<f" if t != 0x1F else "<d"
            return struct.unpack_from(fmt, self._read(p, n))[0]
        if t == 0x20:  # list
            offsets, start = self._psb_array(p)
            return [self._unpack(start + off) for off in offsets]
        if t == 0x21:  # dictionary
            names, start = self._psb_array(p)
            offsets, start2 = self._psb_array(start)
            result: dict[str, object] = {}
            for name_idx, off in zip(names, offsets):
                result[self.names[name_idx]] = self._unpack(start2 + off)
            return result
        if 0x22 <= t <= 0x25:
            n = t - 0x21
            return ResourceRef(self._compact(self._read(p, n)), extra=True)
        raise PsbError(f"unknown object type 0x{t:02X} at {pos}")


def brief(value, depth: int = 0) -> str:
    if isinstance(value, dict):
        return "{" + ", ".join(f"{k}: {brief(v, depth + 1)}" for k, v in list(value.items())[:6]) + "}"
    if isinstance(value, list):
        return f"list[{len(value)}] " + brief(value[0], depth + 1) if value else "list[0]"
    if isinstance(value, str):
        s = value.replace("\n", "\\n")
        return repr(s if len(s) <= 40 else s[:40] + "...")
    return repr(value)


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("file")
    ap.add_argument("--keys", action="store_true", help="print top-level keys")
    ap.add_argument("--summary", action="store_true", help="print SCN scene/text/select counts")
    ap.add_argument("--dump", help="dump a top-level key as pretty JSON")
    ap.add_argument("--limit", type=int, default=1)
    args = ap.parse_args()

    psb = PSB(Path(args.file).read_bytes())
    root = psb.root
    print(f"version={psb.version} names={len(psb.names)} strings={len(psb.string_offsets)} "
          f"body={psb.off_entries} size={len(psb.data)}")
    if not isinstance(root, dict):
        print("root is", type(root).__name__)
        return
    if args.keys or not (args.summary or args.dump):
        for key, value in root.items():
            print(f"  {key}: {brief(value)}")
    if args.summary:
        for key in ("scenes", "texts", "selects", "nexts", "preevals", "postevals", "languages", "name"):
            if key in root:
                v = root[key]
                print(f"{key}: {len(v) if isinstance(v, (list, dict)) else brief(v)}")
        scenes = root.get("scenes")
        if isinstance(scenes, list):
            for scene in scenes[: args.limit]:
                print(json.dumps(scene, ensure_ascii=False, indent=2, default=str)[:6000])
    if args.dump:
        value = root.get(args.dump)
        if value is None:
            raise SystemExit(f"no such key: {args.dump}")
        print(json.dumps(value, ensure_ascii=False, indent=2, default=str)[:20000])


if __name__ == "__main__":
    main()
