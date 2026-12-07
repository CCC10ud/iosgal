#!/usr/bin/env python3
"""把 11 个 GalBox 骨架 .tjs **编译进二进制**，生成 native/Host/ShimSources.cpp。

为什么必须内置：骨架是引擎的「系统层」，不是游戏资源。以前它靠
`IsExistentStorage("system/GalBoxWindow.tjs")` 判断，于是**裸目录包
（从 xp3 里切出来的真包、用户拖进来的目录）一个 shim 都不装**，
run 起来第一条 `Window.movieQualitySelectMenuItem = ...` 就死在
`Member "Window" does not exist` —— 千恋＊万花 的切片就是这么死的。
iOS 上更不能要求用户往游戏目录里塞文件。

用法（构建脚本会自动调用）：
  python3 tools/gen_shim_sources.py            # 生成
  python3 tools/gen_shim_sources.py --check    # 只检查是否与源文件一致
"""
import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SHIM_DIR = ROOT / "native" / "KAG" / "src" / "system"
OUT = ROOT / "native" / "Host" / "ShimSources.cpp"

# 顺序有讲究，必须与 HostBridge.cpp 里原来的 kShims 一致：
# 官方常量表用 `const` 声明全局常量，必须最先装载，否则后面骨架里的
# global.xxx = ... 会与同名常量冲突。
ORDER = [
    ("GalBoxConsts.tjs", "M2E4_OFFICIAL_CONSTS"),
    ("GalBoxFont.tjs", "M2E10_FONT_SKELETON"),
    ("GalBoxLayer.tjs", "M2E2_LAYER_SKELETON"),
    ("GalBoxWindow.tjs", "M2E3_WINDOW_SKELETON"),
    ("GalBoxPad.tjs", "M2E6_PAD_SKELETON"),
    ("GalBoxMenu.tjs", "M2E7_MENU_SKELETON"),
    ("GalBoxTimer.tjs", "M2E9_TIMER_SKELETON"),
    ("GalBoxKAGParser.tjs", "M2E11_KAGPARSER_SKELETON"),
    ("GalBoxAsyncTrigger.tjs", "M2E12_ASYNCTRIGGER_SKELETON"),
    ("GalBoxSound.tjs", "M2E25_SOUND_SKELETON"),
    ("GalBoxMovie.tjs", "M2E27_MOVIE_SKELETON"),
]

HEADER = """// 由 tools/gen_shim_sources.py 自动生成 —— 不要手改。
// 改骨架请改 native/KAG/src/system/GalBox*.tjs，然后重新生成。
#include "ShimSources.h"

namespace galbox {
namespace host {

"""


def build() -> str:
    chunks = [HEADER]
    entries = []
    for i, (name, tag) in enumerate(ORDER):
        path = SHIM_DIR / name
        if not path.is_file():
            sys.exit("缺少骨架文件: %s" % path)
        text = path.read_text(encoding="utf-8")
        if ")GALBOXSHIM" in text:
            sys.exit("骨架里出现原始字符串分隔符，无法内嵌: %s" % name)
        var = "kShimSrc%d" % i
        chunks.append("static const char %s[] = R\"GALBOXSHIM(%s)GALBOXSHIM\";\n\n"
                      % (var, text))
        entries.append((i, "system/" + name, tag, var))
    chunks.append("static const GalBoxShimSource kShims[] = {\n")
    for i, path, tag, var in entries:
        chunks.append('    {"%s", "%s", %s, (unsigned int)(sizeof(%s) - 1)},\n'
                      % (path, tag, var, var))
    chunks.append("};\n\n")
    chunks.append("const GalBoxShimSource *GalBoxShims() { return kShims; }\n")
    chunks.append("int GalBoxShimCount() { return (int)(sizeof(kShims) / sizeof(kShims[0])); }\n")
    chunks.append("\n} // namespace host\n} // namespace galbox\n")
    return "".join(chunks)


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args(argv)
    out = build()
    if args.check:
        old = OUT.read_text(encoding="utf-8") if OUT.is_file() else ""
        if old != out:
            sys.exit("ShimSources.cpp 与骨架不一致，请重新运行 gen_shim_sources.py")
        print("shim sources up to date (%d shims)" % len(ORDER))
        return 0
    OUT.write_text(out, encoding="utf-8")
    print("wrote %s (%d shims, %d bytes)" % (OUT, len(ORDER), len(out)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
