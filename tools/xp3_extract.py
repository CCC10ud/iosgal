#!/usr/bin/env python3
"""从**任意真实 data.xp3** 里切一份「能跑的最小包」，不把整包读进内存。

为什么需要它：真包动辄 2 GB（千恋＊万花 2.3 GB / 39045 个条目），
`xp3_fixture.parse_xp3(collect_data=True)` 会把每一条都解压 + 算 sha256，
既吃内存又慢到用不了。这里只解析**索引**（含 TVP_XP3_INDEX_CONTINUE
分段链），把每个条目的段表(偏移/长度)记下来，然后按需 seek 读取。

两个真实世界里必须处理的细节：
  1. 条目名用**反斜杠**分隔（"fgimage\\４レナ\\レナb_471.tlg"），统一折成 '/'；
  2. 大量 .tjs 是 **TJS2100 字节码**，切出来照样能用（引擎自己认）。

用法：
  python3 tools/xp3_extract.py summary <data.xp3>
  python3 tools/xp3_extract.py slice   <data.xp3> <outdir> [预算MB] [--scripts-only]

切完把 shim 层叠进去（真包自带的 system/ 优先，缺的文件用骨架补）：
  cp native/KAG/src/system/GalBox*.tjs <outdir>/system/
然后跑：
  GALBOX_REALPACK=<outdir> GALBOX_BUNDLE=<outdir> ./tjs2test_m2h REALPACK x x $PWD
"""
import os
import struct
import sys
import zlib

MARK = bytes([0x58, 0x50, 0x33, 0x0D, 0x0A, 0x20, 0x0A, 0x1A, 0x8B, 0x67, 0x01])


def read_i64(f, p):
    f.seek(p)
    return struct.unpack("<Q", f.read(8))[0]


def u32(b, p):
    return struct.unpack_from("<I", b, p)[0]


def u16(b, p):
    return struct.unpack_from("<H", b, p)[0]


def u64(b, p):
    return struct.unpack_from("<Q", b, p)[0]


def find_chunk(b, name, cursor, limit):
    p = cursor
    while p + 12 <= limit:
        sz = u64(b, p + 4)
        if sz > limit - p - 12:
            return None
        if b[p:p + 4] == name:
            return p + 12, sz
        p += 12 + sz
    return None


def xor_crypt(b, h):
    """TVP 标准 XOR（加解密同一操作）；真包里 0x80000000 标志的条目要用。"""
    b = bytearray(b)
    h &= 0xFFFFFFFF
    i = 0
    while i + 4 <= len(b):
        v = int.from_bytes(b[i:i + 4], "little") ^ h
        b[i:i + 4] = v.to_bytes(4, "little")
        h = (h * 21311941) & 0xFFFFFFFF
        i += 4
    while i < len(b):
        b[i] ^= (h >> ((i & 3) * 8)) & 0xFF
        i += 1
    return bytes(b)


def parse_index(path):
    """返回 (base, entries)；entries 只带元信息与段表，不带数据。"""
    size = os.path.getsize(path)
    with open(path, "rb") as f:
        head = f.read(64)
        base = 0
        if head[0:2] == b"MZ":
            p = 16
            while p + 11 <= size:
                f.seek(p)
                if f.read(11) == MARK:
                    base = p
                    break
                p += 16
            else:
                raise SystemExit("MZ 内未找到 XP3 标记")
        elif head[0:11] != MARK:
            raise SystemExit("XP3 魔数不匹配")

        entries = []
        cursor = base + 11
        chain = 0
        while chain < 64:
            chain += 1
            idx_abs = base + read_i64(f, cursor)
            f.seek(idx_abs)
            flag = f.read(1)[0]
            method = flag & 0x07
            p = idx_abs + 1
            if method == 0:
                sz = read_i64(f, p)
                p += 8
                f.seek(p)
                index = f.read(sz)
                p += sz
            elif method == 1:
                csz = read_i64(f, p)
                rsz = read_i64(f, p + 8)
                p += 16
                f.seek(p)
                index = zlib.decompress(f.read(csz))
                p += csz
                if len(index) != rsz:
                    raise SystemExit("索引解压长度不符")
            else:
                raise SystemExit("未知索引编码 %d" % method)

            fcursor = 0
            while True:
                hit = find_chunk(index, b"File", fcursor, len(index))
                if not hit:
                    break
                payload, fsz = hit
                end = payload + fsz
                info = find_chunk(index, b"info", payload, end)
                segm = find_chunk(index, b"segm", payload, end)
                adlr = find_chunk(index, b"adlr", payload, end)
                if not (info and segm):
                    raise SystemExit("File 缺 info/segm 子块")
                ip = info[0]
                flags = u32(index, ip)
                org = u64(index, ip + 4)
                nlen = u16(index, ip + 20)
                name = index[ip + 22:ip + 22 + nlen * 2].decode("utf-16-le")
                sp, ssz = segm
                h = u32(index, adlr[0]) if adlr else 0
                segs = []
                for i in range(ssz // 28):
                    s = sp + i * 28
                    sf = u32(index, s)
                    start = base + u64(index, s + 4)
                    osz = u64(index, s + 12)
                    asz = u64(index, s + 20)
                    segs.append((sf & 0x07, start, osz, asz))
                entries.append({"name": name, "org": org, "flags": flags,
                                "hash": h, "segs": segs})
                fcursor = payload + fsz
            if not (flag & 0x80):
                break
            cursor = p
    return base, entries


def extract(path, e):
    out = bytearray()
    with open(path, "rb") as f:
        for method, start, osz, asz in e["segs"]:
            f.seek(start)
            stored = f.read(asz)
            if e["flags"] & 0x80000000:
                stored = xor_crypt(stored, e["hash"])
            piece = zlib.decompress(stored) if method == 1 else stored
            if len(piece) != osz:
                raise SystemExit("段解压长度不符 %s" % e["name"])
            out += piece
    if len(out) != e["org"]:
        raise SystemExit("文件长度不符 %s" % e["name"])
    return bytes(out)


def norm(name):
    return name.replace("\\", "/")


def summary(path, entries):
    print("entries=%d  size=%.1f MB" % (len(entries), os.path.getsize(path) / 1e6))
    by = {}
    for e in entries:
        n = norm(e["name"])
        top = n.split("/")[0] if "/" in n else "(root)"
        d = by.setdefault(top, [0, 0])
        d[0] += 1
        d[1] += e["org"]
    for k in sorted(by, key=lambda x: -by[x][1]):
        n, sz = by[k]
        print("  %-14s %5d files  %8.2f MB" % (k, n, sz / 1e6))


# 每个目录取几份：够跑起来看画面，又不至于把切片做成第二个整包。
PER_DIR = {"bgimage": 12, "fgimage": 18, "image": 12, "ui": 12,
           "bg": 6, "fg": 6, "rule": 4, "evimage": 4, "cg": 4,
           "bgimage2": 2, "fgimage2": 2, "scn": 6, "sysscn": 8,
           "main": 12, "others": 4, "(root)": 8}
SCRIPT_TOPS = ("system", "scenario", "(root)", "main", "k2compat")
SCRIPT_EXT = (".tjs", ".ks", ".scn", ".asd", ".txt", ".ini", ".func")


def slice_archive(path, outdir, budget_mb=60, scripts_only=False):
    os.makedirs(outdir, exist_ok=True)
    base, entries = parse_index(path)
    budget = budget_mb * 1024 * 1024
    used = 0
    taken = {}
    want = []
    for e in entries:
        n = norm(e["name"])
        low = n.lower()
        top = n.split("/")[0] if "/" in n else "(root)"
        ok = False
        if scripts_only and low.endswith(SCRIPT_EXT):
            # 全量脚本模式：脚本只有文本/字节码，体积小但决定启动链走不走得通。
            # 切片跑真包时最怕的就是「缺一个定义 menu 项的 .tjs」——
            # 千恋＊万花 的 `helpWebMenuItem` 就是这么消失的。
            ok = True
        elif low.endswith(SCRIPT_EXT) and (top in SCRIPT_TOPS or "/" not in n):
            ok = True
        elif top in PER_DIR and taken.get(top, 0) < PER_DIR[top]:
            taken[top] = taken.get(top, 0) + 1
            ok = True
        if not ok or used + e["org"] > budget:
            continue
        data = extract(path, e)
        dst = os.path.join(outdir, n.replace("/", os.sep))
        if os.path.dirname(dst):
            os.makedirs(os.path.dirname(dst), exist_ok=True)
        with open(dst, "wb") as f:
            f.write(data)
        used += len(data)
        want.append((n, len(data)))
    print("extracted %d files, %.2f MB -> %s" % (len(want), used / 1e6, outdir))
    for n, sz in want[:40]:
        print("  %-56s %8d" % (n, sz))
    return 0


def main(argv=None):
    argv = list(sys.argv[1:] if argv is None else argv)
    if argv[:1] == ["summary"] and len(argv) == 2:
        path = argv[1]
        _, es = parse_index(path)
        summary(path, es)
        return 0
    if argv[:1] == ["slice"] and len(argv) >= 3:
        budget = int(argv[3]) if len(argv) > 3 else 60
        scripts_only = "--scripts-only" in argv
        return slice_archive(argv[1], argv[2], budget, scripts_only)
    raise SystemExit(__doc__)


if __name__ == "__main__":
    sys.exit(main())
