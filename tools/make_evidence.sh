#!/usr/bin/env bash
# make_evidence.sh — 把一次 reverify 的产物打成「复验方解压就能跑」的证据包
#
#   bash tools/reverify.sh quick        # 先拍帧（约 3–5 分钟）
#   bash tools/make_evidence.sh         # 再打包 -> ../galbox-evidence-<MILESTONE>.zip（默认取脚本里的 MILESTONE）
#
# 包内结构（自包含，不需要 clang、不需要 Pillow、不需要游戏包）：
#   frames/         六屏那套 71 帧 JSON
#   modal_frames/   面板多帧 86 帧 JSON（模态判据用）
#   idle_frames/    只点一次「新游戏」的 21 帧（无点击冻结判据用）
#   png/            六屏渲染图
#   frames.tsv / audio_cues.tsv / boot.json / taps.log
#   tools/          check_frames.py + selftest_check_frames.py
#   SHA256SUMS      包内每个文件的 sha256（`sha256sum -c SHA256SUMS` 可验）
set -uo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

SRC="${SRC:-/tmp/galbox-reverify}"
OUT="${OUT:-/tmp/ev-m292}"
MILESTONE="${MILESTONE:-m299}"
ZIP="${ZIP:-$ROOT/../galbox-evidence-$MILESTONE.zip}"

[ -d "$SRC/frames" ] || { echo "缺 $SRC/frames，先跑 bash tools/reverify.sh quick"; exit 2; }

rm -rf "$OUT"; mkdir -p "$OUT"
cp -r "$SRC/frames"        "$OUT/frames"
cp -r "$SRC/modal/frames"  "$OUT/modal_frames"
[ -d "$SRC/idle/frames" ] && cp -r "$SRC/idle/frames" "$OUT/idle_frames"
# M293：章节回览 / 存读档落点两套帧（新增判据的证据）
if [ -d "$SRC/chap/frames" ]; then cp -r "$SRC/chap/frames" "$OUT/chap_frames"; fi
if [ -d "$SRC/slot/frames" ]; then cp -r "$SRC/slot/frames" "$OUT/slot_frames"; fi
# 只带六屏那 6 张图（71 张全带会让包从 13 MB 涨到 70 MB）
mkdir -p "$OUT/png"
for n in 002 030 041 053 059 065; do
  [ -f "$SRC/png/f$n.png" ] && cp "$SRC/png/f$n.png" "$OUT/png/"
done
for f in frames.tsv audio_cues.tsv boot.json taps.log; do
  [ -f "$SRC/$f" ] && cp "$SRC/$f" "$OUT/$f"
done
[ -f "$SRC/modal/taps.log" ] && cp "$SRC/modal/taps.log" "$OUT/modal_taps.log"
# M295：M2h 里程碑套件的结论（88 场景 0 未过；只留判定行，不留几十万行 JSON）
M2H_DIR="${M2H_DIR:-/tmp/m2h-m295}"
if [ -d "$M2H_DIR" ]; then mkdir -p "$OUT/m2h"; cp -r "$M2H_DIR"/. "$OUT/m2h/"; fi
mkdir -p "$OUT/tools"
cp tools/check_frames.py tools/selftest_check_frames.py tools/accept.py "$OUT/tools/"

cat > "$OUT/README.txt" <<'TXT'
GalBox 原生 · 证据包（M298）

判据（纯标准库，python3 即可，不需要 clang / Pillow / 游戏包）：

  unzip galbox-evidence-<MILESTONE>.zip && cd bundle
  python3 tools/accept.py            # 一条命令：包自校验 + 判据 + 反例，全绿才 0
  python3 tools/accept.py --zip ../galbox-evidence-<MILESTONE>.zip   # 也可以直接对着 zip

想分开看，就是下面这两条：

  sha256sum -c SHA256SUMS
  python3 tools/check_frames.py frames --modal modal_frames --idle idle_frames \
      --taps taps.log --chap chap_frames --slot slot_frames

期望：94 PASS / 0 FAIL（M300 起多 4 条立绘合成判据，M302 多 1 条站位判据）。
反向（证明判据不是走过场，会把坏数据判红）：

  python3 tools/selftest_check_frames.py frames --modal modal_frames --idle idle_frames \
      --taps taps.log --chap chap_frames --slot slot_frames

期望：17 PASS / 0 FAIL（1 条正向 + 16 条反例）。

立绘合成（M300）：frames/ 里带立绘的 45 帧会被查四件事 —— 真的分层挂上（≥2 层）、
身体在最底下且显著最大（顺序 = 身体→髪かぶせ→表情）、刘海/表情补片落在身体矩形内、
背景垫在立绘之下。四条都配了反向用例（退回层表行序 / 补片推离 / 背景压上来），
所以「一张没有五官的脸」这种故障不会再全绿通过。

三个帧集的来源见 docs/PROJECT.md 6.1 / 附录 G；taps.log 只记「真的点过」的帧。

m2h/ 是里程碑套件的结论（87 个判定场景 0 未过；LEAK/LEAK2 只出诊断不判定）。summary.txt 写清了 M294 时红的 7 条
各修在哪，每条另有 <场景>.verdict.txt（判定行）。自己复跑：

  bash tools/build_tjs2_test.sh              # 全量（约 10 分钟）
  tools/m2h_case.sh SYSHOOK REALSCN          # 只跑指定场景
TXT

# 目录名统一成 bundle/，解压后 `cd bundle`
python3 - "$OUT" <<'PY'
import os, sys, hashlib
out = sys.argv[1]
lines = []
for root, dirs, files in os.walk(out):
    dirs.sort()
    for fn in sorted(files):
        if fn == "SHA256SUMS":
            continue
        p = os.path.join(root, fn)
        rel = os.path.relpath(p, out)
        h = hashlib.sha256(open(p, "rb").read()).hexdigest()
        lines.append(f"{h}  {rel}")
open(os.path.join(out, "SHA256SUMS"), "w", encoding="utf-8").write("\n".join(lines) + "\n")
print(f"{len(lines)} 个文件写入 SHA256SUMS")
PY

STAGE="$(dirname "$OUT")/stage-$$"
rm -rf "$STAGE"; mkdir -p "$STAGE"; cp -r "$OUT" "$STAGE/bundle"
rm -f "$ZIP"
(cd "$STAGE" && zip -qr "$ZIP" bundle)
rm -rf "$STAGE"
echo "OK: $ZIP"
ls -l "$ZIP"
# 旁车清单只写文件名（用户可能在不同目录下 sha256sum -c）
(cd "$(dirname "$ZIP")" && sha256sum "$(basename "$ZIP")") | tee "$ZIP.sha256"
