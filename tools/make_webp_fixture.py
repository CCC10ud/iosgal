#!/usr/bin/env python3
"""Generate a WebP fixture that matches Kirikiri's art container exactly.

The real game stores backgrounds as "bgimage\\<name>.png" and character
sprites as "fgimage\\<name>.tlg", but the bytes are extended WebP:
RIFF / VP8X (flags 0x10 = alpha) / ALPH / VP8. iOS 14+ ships a WebP
ImageIO plugin, yet support for the *extended* form (with an ALPH chunk)
is exactly the kind of thing that must be proven, not assumed.

This script writes a tiny synthetic image with that same chunk layout so
CI can prove ImageIO decodes it. No game content is involved: the pixels
are a generated red/alpha gradient.

Requires ffmpeg with libwebp. Usage:
    python tools/make_webp_fixture.py [out.webp]
"""
import argparse
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "dist" / "fixtures" / "webp-alpha-sample.webp"
W = H = 64


def build_rgba(path: Path) -> None:
    """Write a raw RGBA frame: red with a horizontal alpha ramp."""
    raw = bytearray()
    for y in range(H):
        raw.append(0)  # rawvideo filter byte
        for x in range(W):
            raw += bytes((200, 40, 40, (x * 4) % 256))
    path.write_bytes(bytes(raw))


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("out", nargs="?", default=str(OUT))
    args = ap.parse_args()

    ffmpeg = shutil.which("ffmpeg")
    if not ffmpeg:
        print("ffmpeg not found; cannot regenerate the WebP fixture", file=sys.stderr)
        return 1

    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        raw = Path(tmp) / "src.rgba"
        build_rgba(raw)
        # -pix_fmt bgra forces libwebp to emit an ALPH chunk (extended WebP),
        # which is the layout Kirikiri uses. Lossless would give VP8L instead.
        subprocess.check_call([
            ffmpeg, "-hide_banner", "-loglevel", "error", "-y",
            "-f", "rawvideo", "-pix_fmt", "rgba", "-s", f"{W}x{H}", "-i", str(raw),
            "-c:v", "libwebp", "-pix_fmt", "bgra", str(out),
        ])

    data = out.read_bytes()
    if data[:4] != b"RIFF" or data[8:12] != b"WEBP":
        raise SystemExit("ffmpeg did not produce a WebP file")
    chunks = []
    pos = 12
    while pos + 8 <= len(data):
        cid = data[pos:pos + 4]
        size = struct.unpack_from("<I", data, pos + 4)[0]
        chunks.append((cid.decode("latin1"), size))
        pos += 8 + size + (size & 1)
    names = [c[0] for c in chunks]
    if "VP8X" not in names or "ALPH" not in names:
        raise SystemExit(f"fixture must be extended WebP (VP8X+ALPH), got {names}")
    print(f"wrote {out} ({len(data)} bytes) chunks={names}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
