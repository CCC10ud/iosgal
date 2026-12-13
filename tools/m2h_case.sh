#!/usr/bin/env bash
# m2h_case.sh — 单独跑一个 M2h 场景（M2H_ONLY 的落地形态）
#
# 背景：build_tjs2_test.sh 里 tjs2test_m2h 的调用是 58 个位置参数，一次跑 88 个场景，
# 中途哪个红了就 exit 1，想单独复现只能手工拼 argv —— 之前四次尝试都拼错位置，
# 得到的是「夹具缺失」这种假失败。本脚本按构建脚本里的**同一顺序**拼参数，
# 所以单跑与整跑等价。
#
# 用法：
#   tools/m2h_case.sh SYSHOOK
#   tools/m2h_case.sh BC BCCHAIN BCENTRY
#   OUT=native/TJS2/build tools/m2h_case.sh NOLVOID
set -u

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${OUT:-$ROOT/native/TJS2/build}"
BIN="$OUT/tjs2test_m2h"

if [ ! -x "$BIN" ]; then
  echo "[m2h] 没有 $BIN —— 先跑一次 bash tools/build_tjs2_test.sh 生成夹具与二进制" >&2
  exit 2
fi

# 参数顺序与 build_tjs2_test.sh 的调用行逐字对应（位置敏感，勿调换）。
ARGV=(
  "$OUT/m2h_game"        # 2  game
  "$OUT/m2h_ctrl"        # 3  ctrl
  "$OUT"                 # 4  storage
  "$OUT/m2h_nomenu"      # 5
  "$OUT/m2h_nostyle"     # 6
  "$OUT/m2h_notimer"     # 7
  "$OUT/m2h_nofont"      # 8
  "$OUT/m2h_nokagparser" # 9
  "$OUT/m2h_noasynctrigger" # 10
  "${GALBOX_KAG_XP3:-$OUT/galbox-kag.xp3}" # 11 kagxp3
  "$OUT/m2h_nodebuglevel"   # 12
  "$OUT/m2h_nohittype"      # 13
  "$OUT/m2h_nohitthreshold" # 14
  "$OUT/m2h_noimagesize"    # 15
  "$OUT/m2h_nosizetoimagesize" # 16
  "$OUT/m2h_nodrawface"     # 17
  "$OUT/m2h_nofillrect"     # 18
  "$OUT/m2h_nocursor"       # 19
  "$OUT/m2h_noname"         # 20
  "$OUT/m2h_nofocusable"    # 21
  "$OUT/m2h_nosize"         # 22
  "$OUT/m2h_noimagemodified" # 23
  "$OUT/m2h_nocolorrect"    # 24
  "$OUT/m2h_noshowparenthint" # 25
  "$OUT/m2h_nocursorx"      # 26
  "$OUT/m2h_nomidi"         # 27
  "$OUT/m2h_nowave"         # 28
  "$OUT/m2h_novideo"        # 29
  "$OUT/m2h_nowinleft"      # 30
  "$OUT/m2h_nopaused"       # 31
  "$OUT/m2h_nopan"          # 32
  "$OUT/m2h_nomode"         # 33
  "$OUT/m2h_novisible"      # 34
  "$OUT/m2h_noloop"         # 35
  "$OUT/m2h_noframe"        # 36
  "$OUT/m2h_noaudio"        # 37
  "$OUT/m2h_noseg"          # 38
  "$OUT/m2h_nosegend"       # 39
  "$OUT/m2h_noperiod"       # 40
  "$OUT/m2h_noresint"       # 41
  "$OUT/m2h_nocurstor"      # 42
  "$OUT/m2h_nocurline"      # 43
  "$OUT/m2h_nogetnext"      # 44
  "$OUT/m2h_notag44"        # 45
  "$OUT/m2h_notag45"        # 46
  "$OUT/m2h_nodrawtext"     # 47
  "$OUT/m2h_notag49"        # 48
  "$OUT/m2h_nolvoid"        # 49
  "$OUT/m2h_noholdalpha"    # 50
  "$OUT/m2h_noadjustgamma"  # 51
  "$OUT/m2h_noclearstack"   # 52
  "$OUT/m2h_nobringfront"   # 53
  "$OUT/m2h_noclickskip"    # 54
  "$OUT/m2h_noguard"        # 55
  "$OUT/m2h_scn"            # 56
  "$OUT/m2h_noscnparse"     # 57
  "$OUT/m2h_wire"           # 58
  "$OUT/m2h_noloadscen"     # 59
)

pass=0; fail=0; failed=""
for CASE in "$@"; do
  LOG="$OUT/m2h_case_$CASE.log"
  GALBOX_BUNDLE="$OUT/m2h_game" "$BIN" "$CASE" "${ARGV[@]}" > "$LOG" 2>&1
  rc=$?
  if grep -q "M2H_RESULT=OK" "$LOG"; then
    printf '[m2h] %-12s PASS\n' "$CASE"; pass=$((pass+1))
  else
    printf '[m2h] %-12s FAIL (rc=%s)  %s\n' "$CASE" "$rc" "$(grep -m1 'FAIL:' "$LOG" | cut -c1-120)"
    fail=$((fail+1)); failed="$failed $CASE"
  fi
done
echo "[m2h] 合计 $pass PASS / $fail FAIL${failed:+ —$failed}"
[ "$fail" -eq 0 ]
