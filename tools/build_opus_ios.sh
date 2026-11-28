#!/usr/bin/env bash
# build_opus_ios.sh — 为 iOS arm64 编译随引擎自带的音频解码器。
#
# 为什么必须自带解码器：iOS 15（本工程部署目标）对 Ogg 容器一概不支持，
# AudioToolbox 的 Opus 编解码要到 iOS 17 才可用，Vorbis 则从来没有。所以
#   * Opus  → 官方 libopus 1.5.2（BSD），逐 TU 编译，不用 unity build
#   * Vorbis → stb_vorbis（public domain，单文件）
# 产物：
#   native/ThirdParty/opus/build/libopus_ios.a         （iphoneos arm64）
#   native/ThirdParty/opus/build/stb_vorbis_ios.o
#
# 关键编译开关（少一个就编不过或链不上，Windows 侧已验证）：
#   -DOPUS_BUILD -DHAVE_LRINT -DHAVE_LRINTF -DUSE_ALLOCA
# 浮点构建必须排除 silk/fixed/*（encoder-only 且 #ifdef FIXED_POINT），
# 只保留 silk/float/*；源文件清单以 opus_sources.txt 为准（141 条）。
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OPUS="$ROOT/native/ThirdParty/opus"
STB="$ROOT/native/ThirdParty/stb_vorbis.c"
OUT="$OPUS/build"
IOSOUT="$OUT/ios"
MANIFEST="$OPUS/opus_sources.txt"

if [ ! -d "$OPUS" ] || [ ! -f "$MANIFEST" ]; then
  echo "[opus-ios] libopus 未 vendoring，跳过 (exit 0)"
  exit 0
fi
if ! xcrun --sdk iphoneos --show-sdk-path >/dev/null 2>&1; then
  echo "[opus-ios] iPhoneOS SDK 不可用，跳过 (exit 0)"
  exit 0
fi

SDK="$(xcrun --sdk iphoneos --show-sdk-path)"
mkdir -p "$IOSOUT"
echo "[opus-ios] iPhoneOS SDK: $SDK"

# 对象名冲突会让两个 .c 覆写成同一个 .o，链接时报毫不相关的符号缺失。
# 源清单里若出现重名（含 stb_vorbis.c），直接失败而不是带着坏库出包。
DUPES="$(sed -e 's/#.*//' -e '/^$/d' "$MANIFEST" | xargs -n1 basename 2>/dev/null \
         | sed 's/\.c$//' | sort | uniq -d)"
if [ -n "$DUPES" ]; then
  echo "[opus-ios] 源文件 basename 冲突: $DUPES"; exit 1
fi

CFLAGS=(-std=c99 -O2 -w
        -DOPUS_BUILD -DHAVE_LRINT -DHAVE_LRINTF -DUSE_ALLOCA
        -arch arm64 -miphoneos-version-min=15.0 -isysroot "$SDK"
        -I"$OPUS" -I"$OPUS/include" -I"$OPUS/celt" -I"$OPUS/silk" -I"$OPUS/silk/float")

# 造命令行工具的源，各带一个 main()，绝不能进 app 静态库（否则和 AppDelegate
# 的 _main 撞成 dump symbol）。与 tools/audio_build.py 的 DEMO_SOURCES 同源。
DEMO_SOURCES="src/opus_compare.c src/opus_demo.c src/repacketizer_demo.c celt/opus_custom_demo.c"

ERR=0
OBJS=()
COUNT=0
SKIPPED=0
while IFS= read -r line; do
  case "$line" in ''|'#'*) continue ;; esac
  is_demo=0
  for d in $DEMO_SOURCES; do [ "$line" = "$d" ] && is_demo=1; done
  if [ "$is_demo" -eq 1 ]; then
    SKIPPED=$((SKIPPED + 1))
    continue
  fi
  f="$OPUS/${line}"
  if [ ! -f "$f" ]; then
    echo "[opus-ios] 清单里的源文件不存在: $line"; ERR=1; continue
  fi
  b="$(basename "$f" .c)"
  o="$IOSOUT/$b.o"
  if ! xcrun --sdk iphoneos clang "${CFLAGS[@]}" -c "$f" -o "$o" 2>"$o.log"; then
    echo "[opus-ios] 编译失败: $line"; cat "$o.log"; ERR=1
  else
    OBJS+=("$o"); COUNT=$((COUNT + 1))
  fi
done < "$MANIFEST"
[ $ERR -ne 0 ] && { echo "[opus-ios] libopus 编译存在错误"; exit 1; }
echo "[opus-ios] 编译 $COUNT 个源，跳过 $SKIPPED 个 demo"
if [ "$SKIPPED" -ne 4 ]; then
  echo "[opus-ios] 应该恰好跳过 4 个 demo 源，实际 $SKIPPED —— 清单被改过了，先核对"
  exit 1
fi

ar rcs "$OUT/libopus_ios.a" "${OBJS[@]}"
echo "[opus-ios] libopus_ios.a: $(wc -c < "$OUT/libopus_ios.a" | tr -d ' ') bytes, $COUNT objs"

# 再防一次：库里绝不允许出现 demo 的对象（_main 会在链接期撞车）。
if ar t "$OUT/libopus_ios.a" | grep -q "demo"; then
  echo "[opus-ios] 静态库里混进了 demo 对象: $(ar t "$OUT/libopus_ios.a" | grep demo | tr '\n' ' ')"
  exit 1
fi

if ! xcrun --sdk iphoneos clang "${CFLAGS[@]}" -c "$STB" -o "$OUT/stb_vorbis_ios.o" \
      2>"$OUT/stb_vorbis_ios.log"; then
  echo "[opus-ios] stb_vorbis.c iOS 编译失败:"; cat "$OUT/stb_vorbis_ios.log"; exit 1
fi
echo "[opus-ios] stb_vorbis_ios.o OK"

# GalBox 自己的音频层（Ogg 解复用 / Opus、Vorbis 轨道 / 重采样 / 混音器）。
# 和 codec 一起打进同一个静态库，app 侧只需 -force_load 一次，不用改
# pbxproj 的源文件清单。
ENGINE="$ROOT/native/Engine"
AUDIO="$ENGINE/Audio"
CXXFLAGS=(-std=c++14 -O2 -w
          -arch arm64 -miphoneos-version-min=15.0 -isysroot "$SDK"
          -I"$OPUS" -I"$OPUS/include" -I"$OPUS/celt" -I"$OPUS/silk" -I"$OPUS/silk/float"
          -I"$ROOT/native/ThirdParty" -I"$AUDIO" -I"$ENGINE")
AOBJS=()
for f in "$AUDIO"/*.cpp; do
  [ -e "$f" ] || continue
  b="$(basename "$f" .cpp)"
  o="$IOSOUT/gb_audio_${b}.o"
  if ! xcrun --sdk iphoneos clang++ "${CXXFLAGS[@]}" -c "$f" -o "$o" 2>"$o.log"; then
    echo "[opus-ios] 音频层编译失败: $b"; cat "$o.log"; exit 1
  fi
  AOBJS+=("$o")
done
echo "[opus-ios] 音频层 objs: ${#AOBJS[@]}"

GALBOX_AUDIO_LIB="$OUT/libgalbox_audio_ios.a"
rm -f "$GALBOX_AUDIO_LIB"
ar rcs "$GALBOX_AUDIO_LIB" "${OBJS[@]}" "$OUT/stb_vorbis_ios.o" "${AOBJS[@]}"
echo "[opus-ios] libgalbox_audio_ios.a: $(wc -c < "$GALBOX_AUDIO_LIB" | tr -d ' ') bytes"

# 架构硬校验：必须是 arm64，杜绝「编出来却是 x86_64」的假通过。
ARCHINFO="$(file "${OBJS[0]}")"
echo "[opus-ios] arch check: $ARCHINFO"
if ! echo "$ARCHINFO" | grep -qi "arm64"; then
  echo "[opus-ios] 目标文件不是 arm64"; exit 1
fi
if command -v lipo >/dev/null 2>&1; then
  lipo -info "$OUT/libopus_ios.a" || true
fi

# Opus 解码器必须是浮点构建：FIXED_POINT 会改变 API 结构体布局，和 app 侧
# 头文件不一致时是最难查的崩溃。
if nm -g "$OUT/libopus_ios.a" 2>/dev/null | grep -q "opus_decode_float"; then
  echo "[opus-ios] opus_decode_float 已导出（浮点构建）"
else
  echo "[opus-ios] 缺少 opus_decode_float，可能是定点构建"; exit 1
fi
if nm -g "$GALBOX_AUDIO_LIB" 2>/dev/null | grep -q "AudioSystem8instanceEv"; then
  echo "[opus-ios] AudioSystem::instance 已导出"
else
  echo "[galbox-audio] 静态库里没有 AudioSystem::instance，混音器没编进去"; exit 1
fi
echo "AUDIO_RESULT=OK"
exit 0
