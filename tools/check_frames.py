#!/usr/bin/env python3
"""check_frames.py — 不依赖 clang / Pillow 的离线帧判据（M291 版）。

用途：复验方拿到一包已拍好的 `frames/fNNN.json`（本机没有真跑器、没有 Linux
也能做），用这个脚本按手册第 6 节判「画面里到底有没有东西、面板是不是真的
冻结了剧情」。

用法：
    python3 tools/check_frames.py <frames 目录> [--modal <面板多帧目录>] [--csv manifest.csv]

为什么要 `--modal`：六屏那套 71 帧里，存档槽/历史各只有 1 帧是「面板开着」，
单帧证明不了「冻结」。多帧集（每个面板连开 5–6 帧）才判得了模态。

判据来源：docs/PROJECT.md 6.1（六屏）/ 6.4（回归）/ 附录 E（双向验法）。
本版修掉的三类宽松点（复验方 2026-12-12 抓到的）：
  1. 模态判据原来比 `texts[0]`——那是常驻的「菜单」按钮，不是对白；且对比帧
     选到面板已关的那一帧。现在读帧顶层 `dialogLines` / `lastDialog`，只在
     面板确实开着的那几帧之间比。
  2. 槽位「三行」原来是数「槽」字子串，删掉「槽 3」仍凑够 3。现在按槽号精确匹配。
  3. 历史「≥12 行」原来数全部 drawText（含「菜单」「历史 85-96 / 96」）。现在
     只数带「」的对白行。
"""
import argparse
import csv
import glob
import json
import os
import re
import sys

MENU_ITEMS = ["存档", "读档", "历史", "快进", "自动", "快速存档", "快速读档", "设置", "章节回览", "返回"]
SLOT_ROW = re.compile(r"^槽\s*([123])\s*（")
DIALOG_ROW = re.compile(r"「.*」")

P = 0
F = 0
W = 0


def ok(cond, name, detail=""):
    global P, F
    if cond:
        P += 1
        print(f"  PASS  {name}")
    else:
        F += 1
        print(f"  FAIL  {name}" + (f"  ({detail})" if detail else ""))


def warn(msg):
    global W
    W += 1
    print(f"  WARN  {msg}")


def load_dir(path):
    frames = {}
    for f in sorted(glob.glob(os.path.join(path, "f*.json"))):
        with open(f, encoding="utf-8") as fh:
            frames[os.path.basename(f)[:-5]] = json.load(fh)
    return frames


def texts(frame):
    return [o["text"] for l in frame["layers"] for o in l["ops"] if o.get("kind") == "drawText"]


def images(frame):
    return sum(1 for l in frame["layers"]
               if l.get("image") or any(o.get("kind") == "drawImage" for o in l["ops"]))


def menu_hits(t):
    # 逐行精确：x == 标签，或 "标签：值"（快进/自动这类带值的行）
    return sum(1 for m in MENU_ITEMS if any(x == m or x.startswith(m + "：") for x in t))


def panel_kind(t):
    if menu_hits(t) >= 8:
        return "menu"
    if any(x == "存档到哪个槽" for x in t):
        return "slot"
    if any(x.startswith("历史 ") for x in t):
        return "history"
    if any(x == "设置" for x in t):
        return "settings"
    return ""


def modal_check(frames, label):
    """面板开着的那几帧里，对白行号与最后一句都不许动。"""
    # 同一面板可能在一段长跑里被开合多次（40 开、45 关、50 又开）。
    # 只在「连续开着的那一串」里比对白，跨两次打开比会把合法推进当成缺陷。
    groups = {}
    for k in sorted(frames):
        kind = panel_kind(texts(frames[k]))
        if not kind:
            continue
        n = int(k[1:])
        runs = groups.setdefault(kind, [])
        if runs and runs[-1][-1] == n - 1:
            runs[-1].append(n)
        else:
            runs.append([n])
    print(f"\n== 面板模态（{label}）")
    if not groups:
        ok(False, "闸门：至少一种面板被检出（这包帧里根本没有面板）")
        return
    for kind, runs in groups.items():
        for run in runs:
            ks = [f"f{n:03d}" for n in run]
            modal_run(frames, kind, ks)


def modal_run(frames, kind, ks):
    if len(ks) < 2:
        warn(f"{kind}: 只有 {len(ks)} 帧面板开着（{ks[0]}），单帧证明不了冻结；用 --modal 指多帧集")
        ok(frames[ks[0]].get("dialogLines") is not None, f"{kind} 单帧含 dialogLines 字段")
        return
    lines = [frames[k].get("dialogLines") for k in ks]
    last = [frames[k].get("lastDialog") for k in ks]
    ok(all(v is not None for v in lines), f"{kind} 帧含 dialogLines 字段（否则判据本身失效）",
       f"{dict(zip(ks, lines))}")
    ok(len(set(lines)) == 1, f"{kind} {ks[0]}..{ks[-1]} 对白行号冻结",
       f"变化 {dict(zip(ks, lines))}")
    ok(len(set(last)) == 1, f"{kind} {ks[0]}..{ks[-1]} 最后一句未被改写",
       f"{set(last)}")
    # 光看字段还不够：有人改的是渲染出来的那几行文字（帧里 drawText 的「…」行）。
    # 面板开着的那几帧，屏上的对白必须一模一样。
    rendered = [tuple(sorted(x for x in texts(frames[k]) if DIALOG_ROW.search(x))) for k in ks]
    ok(len(set(rendered)) == 1, f"{kind} {ks[0]}..{ks[-1]} 屏上对白行未被改写",
       f"差异 {len(set(rendered))} 种")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("frames")
    ap.add_argument("--modal", default="")
    ap.add_argument("--csv", default="")
    args = ap.parse_args()

    frames = load_dir(args.frames)
    if not frames:
        print(f"FAIL: {args.frames} 里没有 fNNN.json")
        return 2

    print(f"帧目录 {args.frames}：{len(frames)} 帧")
    print("\n== 全局")
    ok(len(frames) >= 70, f"帧数 ≥ 70（{len(frames)}）")
    empty = [k for k, v in frames.items() if images(v) == 0]
    ok(not empty, "每帧都有位图图层", f"空白帧 {empty[:5]}")
    total_text = sum(len(texts(v)) for v in frames.values())
    ok(total_text > 200, f"文字 op 总数 > 200（{total_text}）")

    print("\n== 六屏（手册 6.1）")
    for key in ("f002", "f030", "f041", "f053", "f059", "f065"):
        ok(key in frames, f"{key} 存在")
    if "f041" in frames:
        ok(menu_hits(texts(frames["f041"])) == 10, "菜单十行齐全（逐行精确）",
           f"命中 {menu_hits(texts(frames['f041']))}/10")
    if "f053" in frames:
        t = texts(frames["f053"])
        ok(any(x == "存档到哪个槽" for x in t), "存档槽面板标题")
        idx = sorted({int(m.group(1)) for x in t for m in [SLOT_ROW.match(x)] if m})
        ok(idx == [1, 2, 3], "槽 1 / 2 / 3 三行齐全（按槽号）", f"实得 {idx}")
    if "f059" in frames:
        rows = [x for x in texts(frames["f059"]) if DIALOG_ROW.search(x)]
        ok(any(x.startswith("历史 ") for x in texts(frames["f059"])), "历史面板（含页码）")
        ok(len(rows) >= 12, f"历史对白行 ≥ 12（{len(rows)}）")
    if "f065" in frames:
        t = texts(frames["f065"])
        ok(sum(1 for x in t if x == "返回") == 1 and any(x == "设置" for x in t)
           and any(x.startswith("自动间隔：") for x in t) and any(x.startswith("字号：") for x in t),
           "设置三行齐全（设置 / 自动间隔 / 字号 / 返回）")

    modal_check(frames, "本目录")
    if args.modal:
        mframes = load_dir(args.modal)
        if not mframes:
            ok(False, f"--modal 目录为空（{args.modal}）")
        else:
            modal_check(mframes, args.modal)

    if args.csv:
        with open(args.csv, "w", newline="", encoding="utf-8") as fh:
            w = csv.writer(fh)
            w.writerow(["frame", "layers", "layers_with_image", "texts", "dialogLines", "lastDialog", "first_text"])
            for k in sorted(frames):
                t = texts(frames[k])
                w.writerow([k, len(frames[k]["layers"]), images(frames[k]), len(t),
                            frames[k].get("dialogLines", ""), (frames[k].get("lastDialog") or "")[:40],
                            t[0][:24] if t else ""])
        print(f"\n清单已写 {args.csv}")

    print(f"\n合计 {P} PASS / {F} FAIL / {W} WARN")
    return 0 if F == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
