#!/usr/bin/env python3
"""Generate *real* XP3 archives and independently verify them.

Byte layout is taken from Kirikiroid2 src/core/base/XP3Archive.cpp / .h:
  header[11] = 58 50 33 0d 0a 20 0a 1a 8b 67 01
  +11        uint64 LE index offset (relative to archive base)
  index      1 byte flag (0x07: 0=raw, 1=zlib; 0x80=continue)
  chunk      4-byte ASCII tag + uint64 LE size + payload
  File chunk payload = info + segm + adlr chunks
  info       flags(4) OrgSize(8) ArcSize(8) nameLen(2) UTF-16LE name
  segm       N * 28 bytes: flags(4) start(8) orgSize(8) arcSize(8)
  adlr       uint32 hash

The reader below is deliberately written from the spec, NOT by reusing the
builder's in-memory tables, so "builder and reader agree" is a real check.
"""
import hashlib
import json
import os
import struct
import sys
import zlib

MARK = bytes([0x58, 0x50, 0x33, 0x0D, 0x0A, 0x20, 0x0A, 0x1A, 0x8B, 0x67, 0x01])
FIXTURES = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                        "dist", "fixtures")


def chunk(tag, payload):
    assert len(tag) == 4
    return tag + struct.pack("<Q", len(payload)) + payload


def xor_crypt(b, h):
    """Kirikiri built-in XP3 XOR (TVP standard). Matches XP3Archive.cpp exactly;
    the same operation encrypts and decrypts."""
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


def build_xp3(entries, index_compressed=False, mz_prefix=False):
    """entries: [{name, data(bytes), parts:[bool compressed per segment]}]."""
    base = 16 * 3 if mz_prefix else 0
    out = bytearray()
    if mz_prefix:
        out += b"MZ" + b"\x00" * (base - 2)

    # Reserve header + index pointer; segment data starts right after it.
    out += MARK + struct.pack("<Q", 0)  # patched later

    file_chunks = []
    for e in entries:
        data = e["data"]
        parts = e.get("parts") or [False]
        encrypt = bool(e.get("encrypt"))
        n = len(parts)
        # split payload evenly across requested segment count
        sizes = [len(data) // n] * n
        sizes[-1] = len(data) - sum(sizes[:-1])
        seg_records = []
        pos = 0
        for i, sz in enumerate(sizes):
            plain = data[pos:pos + sz]
            pos += sz
            comp = parts[i]
            stored = zlib.compress(plain) if comp else plain
            if encrypt:
                stored = xor_crypt(stored, zlib.adler32(data) & 0xFFFFFFFF)
            start_rel = len(out) - base
            out += stored
            seg_records.append(struct.pack("<IQQQ",
                                           1 if comp else 0,
                                           start_rel, len(plain), len(stored)))
        name = e["name"].encode("utf-16-le")
        flags = 0x80000000 if encrypt else 0
        info = struct.pack("<IQQH", flags, len(data), len(data), len(name) // 2) + name
        adlr = struct.pack("<I", zlib.adler32(data) & 0xFFFFFFFF)
        payload = chunk(b"info", info) + chunk(b"segm", b"".join(seg_records)) + \
                  chunk(b"adlr", adlr)
        file_chunks.append(chunk(b"File", payload))

    index = b"".join(file_chunks)
    if index_compressed:
        body = struct.pack("<QQ", len(zlib.compress(index)), len(index)) + zlib.compress(index)
        flag = 1
    else:
        body = struct.pack("<Q", len(index)) + index
        flag = 0
    idx_abs = len(out)
    out += bytes([flag]) + body
    struct.pack_into("<Q", out, base + 11, idx_abs - base)
    return bytes(out)


def read_i64(b, p):
    return struct.unpack_from("<Q", b, p)[0]


def read_i32(b, p):
    return struct.unpack_from("<I", b, p)[0]


def read_i16(b, p):
    return struct.unpack_from("<H", b, p)[0]


def find_chunk(b, name, cursor, limit):
    p = cursor
    while p + 12 <= limit:
        sz = read_i64(b, p + 4)
        if sz > limit - p - 12:
            return None
        if b[p:p + 4] == name:
            return p + 12, sz
        p += 12 + sz
    return None


def parse_xp3(data, collect_data=False):
    """Independent reader; raises ValueError on malformed input.

    collect_data=True 时每个 entry 额外带 "data"(bytes)：只有需要**比对脚本
    正文**的调用方（如 verify_bundled_kag.py）才付这份内存代价，其余场景
    （数量/大小/哈希断言）仍旧只读元信息。
    """
    if len(data) < 19:
        raise ValueError("文件过短")
    base = 0
    if data[0:2] == b"MZ":
        p = 16
        while p + 11 <= len(data):
            if data[p:p + 11] == MARK:
                base = p
                break
            p += 16
        else:
            raise ValueError("MZ 内未找到 XP3 标记")
    elif data[0:11] != MARK:
        raise ValueError("XP3 魔数不匹配")
    # 索引可能是多段链（TVP_XP3_INDEX_CONTINUE）：第一段常是 0 长度占位，
    # 真正的索引在后续段。Kirikiroid2 XP3Archive.cpp 的 loadIndexChain()
    # 就是 while 循环：读完一段后 cursor=p，从当前流位置读下一个 uint64 offset。
    # 旧版只读第一段，导致真实商业包（如千恋＊万花 data.xp3）返回 0 条。
    entries = []
    cursor = base + 11
    first_method = None
    first_continue = False
    chain = 0
    while chain < 64:
        chain += 1
        if cursor + 8 > len(data):
            raise ValueError("索引偏移读取越界")
        idx_abs = base + read_i64(data, cursor)
        if idx_abs + 1 > len(data):
            raise ValueError("索引偏移越界")
        flag = data[idx_abs]
        method = flag & 0x07
        if first_method is None:
            first_method = method
            first_continue = bool(flag & 0x80)
        p = idx_abs + 1
        if method == 0:
            sz = read_i64(data, p)
            p += 8
            if sz > len(data) - p:
                raise ValueError("索引长度越界")
            index = data[p:p + sz]
            p += sz
        elif method == 1:
            csz = read_i64(data, p)
            rsz = read_i64(data, p + 8)
            p += 16
            if csz > len(data) - p:
                raise ValueError("压缩索引长度越界")
            index = zlib.decompress(data[p:p + csz])
            p += csz
            if len(index) != rsz:
                raise ValueError("索引解压长度不符")
        else:
            raise ValueError("未知索引编码 %d" % method)

        fcursor = 0
        while True:
            hit = find_chunk(index, b"File", fcursor, len(index))
            if not hit:
                break
            payload, size = hit
            end = payload + size
            info = find_chunk(index, b"info", payload, end)
            segm = find_chunk(index, b"segm", payload, end)
            adlr = find_chunk(index, b"adlr", payload, end)
            if not (info and segm):
                raise ValueError("File 缺 info/segm 子块")
            ip, isz = info
            flags = read_i32(index, ip)
            org = read_i64(index, ip + 4)
            arc = read_i64(index, ip + 12)
            nlen = read_i16(index, ip + 20)
            name = index[ip + 22:ip + 22 + nlen * 2].decode("utf-16-le")
            sp, ssz = segm
            # adlr hash must be known BEFORE the segment loop: it is the XOR key.
            # (Previously computed only after the loop, which crashed for any
            # encrypted entry via UnboundLocalError.)
            h = read_i32(index, adlr[0]) if adlr else 0
            parts = []
            plain = bytearray()
            for i in range(ssz // 28):
                s = sp + i * 28
                sf = read_i32(index, s)
                start = base + read_i64(index, s + 4)
                osz = read_i64(index, s + 12)
                asz = read_i64(index, s + 20)
                if start + asz > len(data):
                    raise ValueError("段数据越界")
                stored = data[start:start + asz]
                if flags & 0x80000000:
                    stored = xor_crypt(stored, h)
                piece = zlib.decompress(stored) if (sf & 0x07) == 1 else stored
                if len(piece) != osz:
                    raise ValueError("段解压长度不符 %s" % name)
                plain += piece
                parts.append(bool(sf & 0x07))
            if len(plain) != org:
                raise ValueError("文件长度不符 %s" % name)
            entry = {
                "name": name,
                "orgSize": org,
                "arcSize": arc,
                "flags": flags,
                "hash": h,
                "parts": parts,
                "dataLen": len(plain),
                "adler": zlib.adler32(bytes(plain)) & 0xFFFFFFFF,
                "head": bytes(plain[:16]).hex(),
                "sha256": hashlib.sha256(bytes(plain)).hexdigest()[:16],
            }
            if collect_data:
                entry["data"] = bytes(plain)
            entries.append(entry)
            fcursor = payload + size
        if not (flag & 0x80):
            break  # TVP_XP3_INDEX_CONTINUE not set
        cursor = p
    return {"base": base, "indexCompressed": bool(first_method == 1),
            "indexContinue": first_continue, "count": len(entries),
            "indexChains": chain, "entries": entries}


def _demo_png(w, h, painter):
    """生成一张真正能被解码的 PNG。

    以前这里写的是 PNG 签名后面跟一串重复字节 —— 没有 IHDR，任何解码器
    都会在第一个 chunk 上失败。设备上「内置演示」用的就是 demo-game.xp3，
    于是装好 ipa 第一次点进去看到的是黑底白字：五句话都在，一张图都没有。
    图得是真的，这条线不能靠「文件存在」糊过去。
    """
    raw = bytearray()
    for y in range(h):
        raw.append(0)
        for x in range(w):
            raw += bytes(painter(x, y, w, h))

    def ch(tag, payload):
        body = tag + payload
        return (struct.pack(">I", len(payload)) + body +
                struct.pack(">I", zlib.crc32(body) & 0xFFFFFFFF))

    return (b"\x89PNG\r\n\x1a\n" +
            ch(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
            ch(b"IDAT", zlib.compress(bytes(raw), 9)) +
            ch(b"IEND", b""))


def _room_px(x, y, w, h):
    if 80 <= y <= 300 and 380 <= x <= 620:          # 窗
        if x < 92 or x > 608 or y < 92:
            return (58, 42, 32)                     # 窗框
        t = (y - 92) / 208.0
        return (int(120 + 90 * (1 - t)), int(170 + 60 * (1 - t)), 220)
    if y > 470:                                     # 地板
        v = int(70 + 26 * ((y - 470) / float(h - 470)))
        return (v, int(v * 0.72), int(v * 0.55))
    t = y / float(h)
    return (int(58 + 62 * (1 - t)), int(44 + 48 * (1 - t)), int(38 + 40 * (1 - t)))


def _sakura_px(x, y, w, h):
    cx, cy, r = w / 2.0, h / 2.0, min(w, h) * 0.42
    d = ((x - cx) ** 2 + (y - cy) ** 2) ** 0.5
    if d < r:
        k = 1.0 - d / r
        return (246, int(168 + 60 * k), int(196 + 50 * k))
    return (0, 0, 0)


def fixture_defs():
    return [
        {
            "id": "basic", "file": "basic.xp3", "compressedIndex": False, "mz": False,
            "entries": [
                {"name": "startup.tjs", "data": b"// Kirikiri startup\nScripts.execStorage(\"main.ks\");\n"},
                {"name": "main.ks", "data":
                 "*start\n[bg storage=\"bg/room.png\"]\n【小明】你好。[l][s]\n".encode("utf-8")},
                {"name": "bg/room.bin", "data": bytes(range(256)) * 3},
            ],
        },
        {
            "id": "compressed", "file": "compressed.xp3", "compressedIndex": True, "mz": False,
            "entries": [
                {"name": "中文/剧本.ks", "data": ("*start\n【小樱】这是中文文件名与压缩段的测试。[l]\n"
                                                  "[eval exp=\"f.clue+=1\"]\n[s]\n").encode("utf-8")},
                {"name": "bg/aurora.png", "data": (b"\x89PNG\r\n\x1a\n" + b"A" * 5000),
                 "parts": [True, False, True]},
                {"name": "bgm/theme.ogg", "data": b"OggS" + bytes(range(128)) * 40,
                 "parts": [True]},
            ],
        },
        {
            "id": "selfextract", "file": "selfextract.xp3", "compressedIndex": False, "mz": True,
            "entries": [
                {"name": "data.xp3.inner", "data": b"self-extracting archive payload" * 12},
                {"name": "readme.txt", "data": b"XP3 appended to an MZ executable"},
            ],
        },
        {
            "id": "game", "file": "demo-game.xp3", "compressedIndex": True, "mz": False,
            "entries": [
                {"name": "startup.tjs", "data": b"// demo game package\n"},
                {"name": "scenario/first.ks", "data": (
                    "*start\n"
                    "[bg storage=\"bg/room.png\"]\n"
                    "【小樱】你终于来了。[l]\n"
                    "[eval exp=\"f.clue+=1\"]\n"
                    "[link target=*yes]陪她走[endlink][r]\n"
                    "[link target=*no]留下来[endlink][r]\n"
                    "[s]\n"
                    "*yes\n【小樱】那就一起走吧。[l][s]\n"
                    "*no\n【小樱】也好，再坐一会儿。[l][s]\n"
                ).encode("utf-8")},
                {"name": "bg/room.png", "data": _demo_png(640, 360, _room_px),
                 "parts": [True]},
                {"name": "fg/sakura.png", "data": _demo_png(160, 160, _sakura_px),
                 "parts": [True]},
            ],
        },
        {
            "id": "encrypted", "file": "encrypted.xp3", "compressedIndex": False, "mz": False,
            "entries": [
                # XOR + zlib combined: decrypt the compressed stream, then inflate.
                {"name": "secret.ks", "data": (
                    "*start\n"
                    "[bg storage=\"bg/lock.png\"]\n"
                    "【系统】已验证内置 XOR 解密路径。[l][s]\n"
                ).encode("utf-8"), "encrypt": True, "parts": [True]},
                # raw (uncompressed) XOR segment
                {"name": "cfg.dat", "data": bytes(range(200)) * 5, "encrypt": True},
            ],
        },
    ]


def pack_dir(src, out_path):
    """目录树 → 真实 XP3（压缩索引 + 每文件 zlib 单段）。

    M2e-12b：这是「自测夹具 → 设备内置包」的唯一通道。设备端只能读
    demo-game.xp3，而自测跑的是目录虚拟归档；两边内容若各写一份必然漂移，
    所以内置包必须由**同一份**目录现场打包，不做第二次手工列举。
    """
    if not os.path.isdir(src):
        raise SystemExit("打包源不是目录: %s" % src)
    entries = []
    for root, dirs, files in os.walk(src):
        dirs.sort()
        for fn in sorted(files):
            abs_p = os.path.join(root, fn)
            rel = os.path.relpath(abs_p, src).replace(os.sep, "/")
            with open(abs_p, "rb") as f:
                data = f.read()
            # 空文件也要成为一个 entry：官方脚本里没有空文件，但静默丢弃
            # 会让「包里少了个文件」和「本来就没有」分不开。
            entries.append({"name": rel, "data": data, "parts": [True]})
    if not entries:
        raise SystemExit("打包源为空: %s" % src)
    entries.sort(key=lambda e: e["name"])
    blob = build_xp3(entries, index_compressed=True, mz_prefix=False)

    # 写完立刻用独立 reader 读回：builder 和 reader 是两套代码，
    # 这样「打得开」才是真检查，不是自证。
    parsed = parse_xp3(blob)
    if parsed["count"] != len(entries):
        raise SystemExit("读回条目数不符: %d != %d" % (parsed["count"], len(entries)))
    with open(out_path, "wb") as f:
        f.write(blob)
    print("%-24s %7d bytes  files=%d (packed from %s)" %
          (os.path.basename(out_path), len(blob), parsed["count"], src))
    return 0


def list_xp3(path):
    """打印条目清单（name<TAB>orgSize），给 CI 做 grep 断言用。"""
    with open(path, "rb") as f:
        parsed = parse_xp3(f.read())
    for e in parsed["entries"]:
        print("%s\t%d" % (e["name"], e["orgSize"]))
    return 0


def main(argv=None):
    argv = list(sys.argv[1:] if argv is None else argv)
    if argv[:1] == ["--pack"]:
        if len(argv) != 3:
            raise SystemExit("用法: xp3_fixture.py --pack <源目录> <输出.xp3>")
        return pack_dir(argv[1], argv[2])
    if argv[:1] == ["--list"]:
        if len(argv) != 2:
            raise SystemExit("用法: xp3_fixture.py --list <包.xp3>")
        return list_xp3(argv[1])
    if argv:
        raise SystemExit("未知参数: %s（可用 --pack / --list）" % " ".join(argv))

    os.makedirs(FIXTURES, exist_ok=True)
    manifest = {}
    defs = fixture_defs()
    for d in defs:
        blob = build_xp3(d["entries"], d["compressedIndex"], d["mz"])
        path = os.path.join(FIXTURES, d["file"])
        with open(path, "wb") as f:
            f.write(blob)
        parsed = parse_xp3(blob)
        manifest[d["file"]] = parsed
        print("%-20s %6d bytes  base=%-3d compressedIndex=%-5s files=%d" %
              (d["file"], len(blob), parsed["base"], parsed["indexCompressed"],
               parsed["count"]))

    # Deliberately broken archives: the reader must reject each one for the
    # RIGHT reason. A "clean run" with 0 entries proves nothing here.
    broken = {}
    good = bytearray(open(os.path.join(FIXTURES, "basic.xp3"), "rb").read())
    b1 = bytearray(good); b1[3] = 0x00
    b2 = bytearray(good); struct.pack_into("<Q", b2, 11, len(good) + 9999)
    b4 = bytearray(good); idx = read_i64(b4, 11); b4[idx] = 0x07

    zblob = bytearray(build_xp3(
        [{"name": "only.bin", "data": b"Z" * 4000, "parts": [True]}],
        index_compressed=False))
    zpos = zblob.find(b"\x78\x9c", 19)  # first zlib stream in a data segment
    assert zpos > 0, "夹具构造失败：找不到压缩段"
    zblob[zpos + 12] ^= 0xFF
    b3 = zblob

    for name, blob in (("bad_magic.xp3", b1), ("bad_offset.xp3", b2),
                       ("bad_zlib.xp3", b3), ("bad_flag.xp3", b4)):
        with open(os.path.join(FIXTURES, name), "wb") as f:
            f.write(bytes(blob))
        broken[name] = None
        try:
            parse_xp3(bytes(blob))
        except Exception as ex:
            broken[name] = str(ex)
    # Same bytes as the .ks inside demo-game.xp3, extracted for --kag CLI tests.
    demo = next(d["entries"] for d in defs if d["id"] == "game")
    ks = next(e["data"] for e in demo if e["name"] == "scenario/first.ks")
    with open(os.path.join(FIXTURES, "first.ks"), "wb") as f:
        f.write(ks)
    with open(os.path.join(FIXTURES, "manifest.json"), "w", encoding="utf-8") as f:
        json.dump({"fixtures": manifest, "broken": broken,
                   "kagScript": "first.ks"}, f, ensure_ascii=False, indent=2)
    # 设备上看的那份（ios-native/GalBoxNative/demo-game.xp3）由这里统一生成，
    # 不再手工打 —— 两份必须逐字节一致，否则 native.test.py 会红，而更糟的是
    # 「自测的包」和「装到手机上的包」悄悄变成两样东西。
    dev_pack = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                            "ios-native", "GalBoxNative", "demo-game.xp3")
    if os.path.isdir(os.path.dirname(dev_pack)):
        with open(os.path.join(FIXTURES, "demo-game.xp3"), "rb") as f:
            blob = f.read()
        with open(dev_pack, "wb") as f:
            f.write(blob)
        print("demo-game.xp3 ->", dev_pack, len(blob), "bytes")
    print("\nbroken archives:", json.dumps(broken, ensure_ascii=False))
    return 0


if __name__ == "__main__":
    sys.exit(main())
