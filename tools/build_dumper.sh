#!/usr/bin/env bash
# build_dumper.sh — 一键编译「无头真跑器」realplay_dump（Linux / macOS 都能出）
#
# 它把 TJS2 核心静态库 + 全部宿主/引擎源码链成一个命令行程序：
#   realplay_dump <解包目录> <输出目录> [帧数] [宽] [高]
# 每次「拍帧」都会把该帧的画布快照写成 JSON（图层/位图/文字/填充），
# 再用 tools/render_visual.py 离线合成 PNG —— 这就是 CI 之外的自验通路。
#
# 前置：
#   1) native/TJS2/build/libtjs2.a 已存在（由 tools/build_tjs2_test.sh 生成）
#   2) 改过 system/GalBox*.tjs 后必须重跑本脚本（内嵌骨架要重新生成）
#
# 用法：
#   bash tools/build_dumper.sh            # 增量编译（有 .o 就跳过）
#   bash tools/build_dumper.sh --clean    # 全量重编
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

OUT="$ROOT/native/TJS2/build"
LIB="$OUT/libtjs2.a"
[ -f "$LIB" ] || { echo "ERROR: 缺 $LIB，先跑 tools/build_tjs2_test.sh" >&2; exit 2; }

if [ "${1:-}" = "--clean" ]; then
  rm -f "$OUT"/*.o
  echo "已清理 .o"
fi

# 走 clang++（Apple clang 与 LLVM clang 均可）；没有就退回 g++
# 有些机器上 clang++ 装在 ~/bin（不在默认 PATH 里）
if ! command -v clang++ >/dev/null 2>&1 && [ -x "$HOME/bin/clang++" ]; then
  export PATH="$HOME/bin:$PATH"
fi

CXX="${CXX:-clang++}"
command -v "$CXX" >/dev/null || CXX=g++
echo "编译器: $($CXX --version | head -1)"

# 1) 内嵌骨架：把 native/KAG/src/system/*.tjs 生成成 C++ 源。
#    改了 .tjs 不跑这一步，程序里跑的还是旧骨架 —— 这是最常见的假红来源。
python3 tools/gen_shim_sources.py

FLAGS=(-std=c++14 -O1 -fexceptions -DTJS2_POSIX
  -I native/TJS2/stub -I native/TJS2/src -include native/TJS2/tjs2_compat.h
  -I native/Host -I native/Engine)

SOURCES=()
for f in native/Host/*.cpp native/Engine/*.cpp; do
  case "$(basename "$f")" in test_*) continue ;; esac
  SOURCES+=("$f")
done

echo "待编译: ${#SOURCES[@]} 个源文件"
for f in "${SOURCES[@]}"; do
  o="$OUT/$(basename "${f%.cpp}").o"
  if [ -f "$o" ] && [ "$o" -nt "$f" ] && [ "$o" -nt native/Host/ShimSources.cpp ]; then
    continue
  fi
  echo "  CXX $(basename "$f")"
  "$CXX" "${FLAGS[@]}" -c "$f" -o "$o"
done

echo "链接 realplay_dump ..."
"$CXX" "${FLAGS[@]}" \
  "$OUT/realplay_dump.o" "$OUT/HostBridge.o" "$OUT/ShimSources.o" \
  "$OUT/TlgDecoder.o" "$OUT/HostStreams.o" "$OUT/ScnEngine.o" \
  "$OUT/KagEngine.o" "$OUT/SpriteLoader.o" "$OUT/CharacterSprite.o" \
  "$OUT/XP3Archive.o" "$OUT/TJS2Runtime.o" \
  "$LIB" -lz -lpthread -o "$OUT/realplay_dump"

echo "OK: $OUT/realplay_dump ($(wc -c < "$OUT/realplay_dump") B)"
