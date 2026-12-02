#!/usr/bin/env python3
"""pimg（yuzu soft 的 UI-PSD 容器）解析工具。

格式（`uipsd/*.pimg`，魔数 `PSB\\0`）：

    +0   4   "PSB\\0"
    +4   4   version（实测 3，u32 LE）
    +8   4   头部长度（实测 44）
    +12  4*5 五个分区偏移（u32 LE）：名字偏移表 / 名字表 / 表A / 表B / 像素区
    +44 ..   分区内容

    - 名字偏移表：`0d <count:u16> 00 00` + count 个 u16，是**各名字在名字表内的
      字节偏移**（逐项递增，第一项 12 就是 "@after:defo" 的长度）。
    - 名字表：`\\0` 分隔的单字节 ASCII 名字。命名规则见 `uipsd/_func/*.func`：
      `@<控件>:<状态>`，状态取 defo/on/over；`_<组>` 是纯分组标签（无图）。
    - 像素区：**连续的 RIFF/WEBP 块**（每块 `RIFF <size:u32> WEBP ...`），
      一个控件态一张图。

像素区块数 == 有图的控件数：按钮 8 组 × 3 态 = 24，再加 `@trial`、`@logo`、
`@bg` 共 27 张（千恋＊万花 `title_cn.pimg` 实测）。块顺序按 `.func` 里的控件
顺序，不是名字表顺序 —— 名字表里 `@bg` 排在第 4，但它的图是最后一张最大的。

用法：
    python3 tools/pimg_dump.py <x.pimg> --list
    python3 tools/pimg_dump.py <x.pimg> --outdir out/     # 导出每块 .webp
需要 Pillow 才能导出 PNG（`--png`）。
"""
import argparse
import os
import struct
import sys

WEBP_SIG = b"RIFF"
WEBP_TYPE = b"WEBP"


def parse_names(b):
    """返回 (名列表, 说明)。头部偏移不可信时回退到「扫所有 null 分隔的 @/_ 名字」。"""
    if len(b) < 44 or b[:4] != b"PSB\x00":
        raise ValueError("not a pimg (magic %r)" % b[:4])
    hdr = [struct.unpack("<I", b[o:o + 4])[0] for o in range(0, 44, 4)]
    name_off_tbl, names_off = hdr[4], hdr[5]
    if 0 < names_off < len(b):
        end = min(h for h in (hdr[6], hdr[7], hdr[8]) if h > names_off) or len(b)
        seg = b[names_off:end]
        names = [x.decode("ascii", "replace") for x in seg.split(b"\x00") if x]
        if names and names[0].startswith("@"):
            return names, ("header hint", name_off_tbl, names_off)
    # 回退：整文件扫单字节名字（UTF-16 资源里不会出现这种形态，误命中率低）
    cands, i = [], 0
    while i < len(b) - 8:
        if b[i:i + 1] in (b"@", b"_") and 32 <= b[i + 1] < 127:
            j = i
            while j < len(b) and 32 <= b[j] < 127:
                j += 1
            if j < len(b) and b[j] == 0 and j - i >= 4:
                cands.append(b[i:j].decode("ascii", "replace"))
            i = j
        else:
            i += 1
    return cands, ("scan", 0, 0)


def parse_pixels(b, hint=0):
    """扫描连续的 RIFF/WEBP 块。优先从头部给出的像素区起点开始。"""
    blocks = []
    i = hint if hint and b[hint:hint + 4] == WEBP_SIG else 0
    while True:
        i = b.find(WEBP_SIG, i)
        if i < 0:
            break
        if b[i + 8:i + 12] != WEBP_TYPE:
            i += 1
            continue
        size = struct.unpack("<I", b[i + 4:i + 8])[0]
        blocks.append((i, size + 8))
        i += size + 8
    return blocks


def webp_size(data):
    """读 VP8/VP8L/VP8X 头拿宽高，不需要 Pillow。"""
    if data[:4] != WEBP_SIG or data[8:12] != WEBP_TYPE:
        return None
    fourcc = data[12:16]
    if fourcc == b"VP8X":
        w = int.from_bytes(data[24:27], "little") + 1
        h = int.from_bytes(data[27:30], "little") + 1
        return (w, h)
    if fourcc == b"VP8 ":
        # keyframe header: 3 字节 frame tag 后是 0x9d 0x01 0x2a，然后 w/h 各 14 bit
        p = 20
        if data[p:p + 3] != b"\x9d\x01\x2a":
            return None
        w = struct.unpack("<H", data[p + 3:p + 5])[0] & 0x3FFF
        h = struct.unpack("<H", data[p + 5:p + 7])[0] & 0x3FFF
        return (w, h)
    if fourcc == b"VP8L":
        bits = int.from_bytes(data[21:25], "little")
        w = (bits & 0x3FFF) + 1
        h = ((bits >> 14) & 0x3FFF) + 1
        return (w, h)
    return None


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument("path")
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--outdir")
    ap.add_argument("--png", action="store_true", help="导出 PNG（需 Pillow）")
    a = ap.parse_args(argv)

    b = open(a.path, "rb").read()
    names, how = parse_names(b)
    hdr = [struct.unpack("<I", b[o:o + 4])[0] for o in range(0, 44, 4)]
    blocks = parse_pixels(b, hdr[8] if len(hdr) > 8 else 0)

    print("file       %s (%d B)" % (os.path.basename(a.path), len(b)))
    print("magic/ver  %r v%d  header=%d" % (b[:4], hdr[1], hdr[2]))
    print("parts      %s" % (hdr[4:9],))
    print("names      %d (%s)" % (len(names), how[0]))
    print("pixel      %d webp blocks" % len(blocks))
    for k, (o, s) in enumerate(blocks):
        wh = webp_size(b[o:o + s])
        print("  #%02d off=%-8d size=%-8d %s" % (k, o, s, wh))

    if a.outdir:
        os.makedirs(a.outdir, exist_ok=True)
        for k, (o, s) in enumerate(blocks):
            extrap = s
            open(os.path.join(a.outdir, "blk%02d.webp" % k), "wb").write(b[o:o + extrap])
        if a.png:
            from PIL import Image
            import io
            for k, (o, s) in enumerate(blocks):
                im = Image.open(io.BytesIO(b[o:o + s]).convert("RGBA") if False else io.BytesIO(b[o:o + s]))
                im.convert("RGBA").save(os.path.join(a.outdir, "blk%02d.png" % k))
        print("exported ->", a.outdir)
    return 0


if __name__ == "__main__":
    sys.exit(main())
