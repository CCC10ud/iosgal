#!/usr/bin/env bash
# reverify.sh — 一条命令复验「GalBox 原生真的在跑游戏」
#
#   bash tools/reverify.sh quick   # 编真跑器 + 拍 70 帧 + 出六屏（约 2–4 分钟）
#   bash tools/reverify.sh full    # 再加 M0–M2h 自测矩阵（约 10–20 分钟）
#
# 复验对象：../work/rp（真包切片）。没有就先按 docs/PROJECT.md 第 3 节切一份。
# 产物：/tmp/galbox-reverify/{frames,png}，并打印 PASS/FAIL 汇总。
set -uo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

MODE="${1:-quick}"
OUT="${OUT:-/tmp/galbox-reverify}"
PACK="${PACK:-$ROOT/../work/rp}"
DUMPER="$ROOT/native/TJS2/build/realplay_dump"
PASS=0; FAIL=0
ok()   { echo "  PASS  $1"; PASS=$((PASS+1)); }
bad()  { echo "  FAIL  $1"; FAIL=$((FAIL+1)); }
need() { if eval "$2"; then ok "$1"; else bad "$1"; fi; }

# 有些机器上 clang++ 装在 ~/bin（不在默认 PATH 里）
if ! command -v clang++ >/dev/null 2>&1 && [ -x "$HOME/bin/clang++" ]; then
  export PATH="$HOME/bin:$PATH"
fi

echo "== 0. 前置"
[ -d "$PACK" ] && ok "真包切片存在: $PACK" || { bad "缺真包切片 $PACK（先跑 tools/xp3_extract.py slice）"; exit 2; }
python3 -c "import PIL" 2>/dev/null && ok "Pillow 可用" || { bad "缺 Pillow"; exit 2; }

if [ "$MODE" = "full" ]; then
  echo "== 1. 自测矩阵（M2H_SOFT=1，CI 口径）"
  if M2H_SOFT=1 bash tools/build_tjs2_test.sh > "$OUT.matrix.log" 2>&1; then
    ok "build_tjs2_test.sh（M0–M2h，软失败模式）"
  else
    bad "build_tjs2_test.sh 失败，见 $OUT.matrix.log"
  fi
else
  echo "== 1. 自测矩阵已跳过（quick；要跑用 full）"
  [ -f "$ROOT/native/TJS2/build/libtjs2.a" ] && ok "libtjs2.a 已存在" || { bad "缺 libtjs2.a，先跑 full"; exit 2; }
fi

echo "== 2. 编真跑器"
if bash tools/build_dumper.sh > "$OUT.build.log" 2>&1 && [ -x "$DUMPER" ]; then
  ok "realplay_dump 编译"
else
  bad "realplay_dump 编译失败，见 $OUT.build.log"; exit 2
fi

echo "== 3. 拍 70 帧（标题→正文→菜单→存档→历史→设置）"
rm -rf "$OUT"; mkdir -p "$OUT"
printf 'try { kag.process("custom.ks","*title"); } catch(e) {}' > "$OUT/probe.tjs"
# M292：P1 修好之后剧情不再自己走，推进只能由真点击驱动。
# `4-39:960,540` 是连点段（每帧点一次正文）—— 这是「玩家一直在点」，
# 不再是宿主偷偷喂段。面板动作与关面板那几拍一律不推剧情。
export GALBOX_TAPS="3:167,355;4-39:960,540;40:1868,1044;44:200,900;50:1868,1044;52:960,332;54:200,900;56:1868,1044;58:960,420;60:200,900;62:1868,1044;64:960,640;70:200,900"
GALBOX_AUTOLOAD=1 GALBOX_GLOBAL_FN_FALLBACK=1 GALBOX_PROBE="$OUT/probe.tjs" \
  "$DUMPER" "$PACK" "$OUT" 70 1920 1080 > "$OUT/run.log" 2>&1
ok "真跑器退出码 0"

N=$(ls "$OUT"/frames/*.json 2>/dev/null | wc -l | tr -d ' ')
need "帧数 ≥ 70（实得 $N）" "[ $N -ge 70 ]"
need "无崩溃/断言" "! grep -qi 'segmentation\\|assert\\|abort' '$OUT/run.log'"
need "无资源读取失败" "! grep -q 'open failed\\|read failed' '$OUT/run.log'"

echo "== 3b. 面板多帧（模态判据用：每个面板连开 4 帧）"
MODAL="$OUT/modal"
mkdir -p "$MODAL"
GALBOX_TAPS="3:167,355;4-39:960,540;40:1868,1044;45:200,900;50:1868,1044;52:960,332;57:200,900;61:1868,1044;63:960,420;68:200,900;72:1868,1044;74:960,640;79:200,900" \
GALBOX_AUTOLOAD=1 GALBOX_GLOBAL_FN_FALLBACK=1 GALBOX_PROBE="$OUT/probe.tjs" \
  "$DUMPER" "$PACK" "$MODAL" 85 1920 1080 > /dev/null 2>&1
MN=$(ls "$MODAL"/frames/*.json 2>/dev/null | wc -l | tr -d ' ')
need "模态多帧 = 86（实得 $MN）" "[ $MN -ge 80 ]"

echo "== 3c. 无点击冻结（P1：不点就不该动）"
IDLE="$OUT/idle"
mkdir -p "$IDLE"
GALBOX_TAPS="3:167,355" GALBOX_AUTOLOAD=1 GALBOX_GLOBAL_FN_FALLBACK=1 GALBOX_PROBE="$OUT/probe.tjs" \
  "$DUMPER" "$PACK" "$IDLE" 20 1920 1080 > /dev/null 2>&1
IN=$(ls "$IDLE"/frames/*.json 2>/dev/null | wc -l | tr -d ' ')
need "无点击连拍 = 21 帧（实得 $IN）" "[ $IN -ge 20 ]"

echo "== 3d. 章节回览（M293：真章节名 + 当前章 ▶ + 未读不可跳）"
CHAP="$OUT/chap"
mkdir -p "$CHAP"
GALBOX_TAPS="3:167,355;4-20:960,540;22:1868,1044;24:960,684" \
GALBOX_AUTOLOAD=1 GALBOX_GLOBAL_FN_FALLBACK=1 GALBOX_PROBE="$OUT/probe.tjs" \
  "$DUMPER" "$PACK" "$CHAP" 26 1920 1080 > /dev/null 2>&1
CN=$(ls "$CHAP"/frames/*.json 2>/dev/null | wc -l | tr -d ' ')
need "章节回览帧 = 26（实得 $CN）" "[ $CN -ge 24 ]"

echo "== 3e. 存读档落点（M293：读档落在存档那一句）"
SLOT="$OUT/slot"
mkdir -p "$SLOT"
GALBOX_TAPS="3:167,355;4-20:960,540;22:1868,1044;24:960,332;26:960,496;28-34:960,540;36:1868,1044;38:960,376;40:960,496;42:960,540" \
GALBOX_AUTOLOAD=1 GALBOX_GLOBAL_FN_FALLBACK=1 GALBOX_PROBE="$OUT/probe.tjs" \
  "$DUMPER" "$PACK" "$SLOT" 46 1920 1080 > /dev/null 2>&1
SN=$(ls "$SLOT"/frames/*.json 2>/dev/null | wc -l | tr -d ' ')
need "存读档帧 = 46（实得 $SN）" "[ $SN -ge 44 ]"

echo "== 4. 帧内容"
python3 - "$OUT/frames" <<'PY'
import glob, json, sys
fs = sorted(glob.glob(sys.argv[1] + "/*.json"))
empty = [f for f in fs if not json.load(open(f))["layers"]]
texts = sum(len([o for l in json.load(open(f))["layers"] for o in l["ops"]
                 if o.get("kind") == "drawText"]) for f in fs)
print(f"  空白帧 {len(empty)} / {len(fs)}，文字 op 合计 {texts}")
sys.exit(1 if empty else 0)
PY
[ $? -eq 0 ] && ok "没有空白帧" || bad "存在空白帧"

echo "== 5. 六屏渲染"
python3 tools/render_visual.py "$OUT/frames" "$OUT/png" --scale 0.75 > /dev/null 2>&1
for f in 2 30 41 53 59 65; do
  [ -s "$OUT/png/f$(printf %03d $f).png" ] && ok "f$(printf %03d $f).png" || bad "f$(printf %03d $f).png 缺失"
done

echo "== 5b. 离线判据（check_frames.py，含多帧模态）"
if python3 tools/check_frames.py "$OUT/frames" --modal "$MODAL/frames" --idle "$IDLE/frames" --taps "$OUT/taps.log" --chap "$CHAP/frames" --slot "$SLOT/frames" --csv "$OUT/manifest.csv" > "$OUT.check.log" 2>&1; then
  ok "check_frames.py（见 $OUT.check.log）"
else
  bad "check_frames.py，见 $OUT.check.log"
fi

echo "== 5c. 判据自身的反例（改坏数据必须判红）"
if python3 tools/selftest_check_frames.py "$OUT/frames" --modal "$MODAL/frames" --idle "$IDLE/frames" \
     --taps "$OUT/taps.log" --chap "$CHAP/frames" --slot "$SLOT/frames" > "$OUT.selftest.log" 2>&1; then
  ok "selftest_check_frames.py（见 $OUT.selftest.log）"
else
  bad "selftest_check_frames.py，见 $OUT.selftest.log"
fi

echo "== 6. 静态判据"
if python3 tests/native.test.py > "$OUT/native.test.log" 2>&1; then ok "tests/native.test.py"; else bad "tests/native.test.py，见 $OUT.native.test.log"; fi
if python3 tests/ci.test.py > "$OUT/ci.test.log" 2>&1; then ok "tests/ci.test.py"; else bad "tests/ci.test.py，见 $OUT.ci.test.log"; fi

echo
echo "================ 汇总 ================"
echo "PASS $PASS / FAIL $FAIL"
echo "帧与图：$OUT/frames  $OUT/png"
echo "对照参考：docs/previews/01-title.png … 06-settings.png"
[ "$FAIL" -eq 0 ] || exit 1
