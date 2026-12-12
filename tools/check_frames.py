#!/usr/bin/env python3
"""check_frames.py — 不依赖 clang / Pillow 的离线帧判据。

用途：复验方拿到的是一包已经拍好的 `frames/fNNN.json`（本机没有真跑器、
没有 Linux 也能做），用这个脚本按手册第 6 节逐条判「画面里到底有没有东西」。

用法：
    python3 tools/check_frames.py <frames 目录> [--csv manifest.csv]

判据来源：docs/PROJECT.md 第 6.1（六屏）与 6.4（回归）。
脚本只读 JSON，不需要重跑游戏，也不需要渲染 PNG。
"""
import argparse
import csv
import glob
import json
import os
import sys

MENU_ITEMS = ["存档", "读档", "历史", "快进", "自动", "快速存档", "快速读档", "设置", "章节回览", "返回"]

P = 0
F = 0


def ok(cond, name, detail=""):
    global P, F
    if cond:
        P += 1
        print(f"  PASS  {name}")
    else:
        F += 1
        print(f"  FAIL  {name}" + (f"  ({detail})" if detail else ""))


def load(path):
    with open(path, encoding="utf-8") as fh:
        return json.load(fh)


def texts(frame):
    return [o["text"] for l in frame["layers"] for o in l["ops"] if o.get("kind") == "drawText"]


def images(frame):
    return sum(1 for l in frame["layers"]
               if l.get("image") or any(o.get("kind") == "drawImage" for o in l["ops"]))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("frames")
    ap.add_argument("--csv", default="")
    args = ap.parse_args()

    files = sorted(glob.glob(os.path.join(args.frames, "f*.json")))
    if not files:
        print(f"FAIL: {args.frames} 里没有 fNNN.json")
        return 2

    frames = {os.path.basename(f)[:-5]: load(f) for f in files}
    print(f"帧目录 {args.frames}：{len(frames)} 帧\n")

    print("== 全局")
    ok(len(frames) >= 70, f"帧数 ≥ 70（{len(frames)}）")
    empty = [k for k, v in frames.items() if images(v) == 0]
    ok(not empty, "每帧都有位图图层", f"空白帧 {empty[:5]}")
    total_text = sum(len(texts(v)) for v in frames.values())
    ok(total_text > 200, f"文字 op 总数 > 200（{total_text}）")

    print("\n== 六屏（手册 6.1）")
    for key, need in (("f002", None), ("f030", None), ("f041", None),
                      ("f053", None), ("f059", None), ("f065", None)):
        ok(key in frames, f"{key} 存在")
    if "f041" in frames:
        t = texts(frames["f041"])
        # 逐行精确匹配：不能用 `m in x` —— 「快速存档」含「存档」、「快速读档」含「读档」，
        # 删掉存档行也会被顶替成 PASS（复验方 2026-12-12 抓到的真漏洞）。
        # 动态行（快进/自动）只允许 "标签：值" 这种后缀。
        def hit(m):
            return any(x == m or x.startswith(m + "：") for x in t)
        miss = [m for m in MENU_ITEMS if not hit(m)]
        ok(not miss, "菜单十行齐全（逐行精确）", f"缺 {miss}")
    if "f053" in frames:
        t = " ".join(texts(frames["f053"]))
        ok("存档到哪个槽" in t, "存档槽面板标题")
        ok(t.count("槽") >= 3, "槽 1/2/3 三行")
    if "f059" in frames:
        t = texts(frames["f059"])
        ok(any(x.startswith("历史 ") for x in t), "历史面板（含页码）")
        ok(len(t) >= 13, f"历史至少 12 行（{len(t)}）")
    if "f065" in frames:
        t = " ".join(texts(frames["f065"]))
        ok(all(s in t for s in ("设置", "自动间隔", "字号")), "设置面板三行")

    print("\n== 面板模态（手册 6.4 #2）")
    for a, b, label in (("f041", "f044", "菜单"), ("f053", "f055", "存档槽"), ("f065", "f068", "设置")):
        if a in frames and b in frames:
            ta = texts(frames[a])
            tb = texts(frames[b])
            ok(ta and tb and ta[0] == tb[0], f"{label}打开期间对白不前进", f"{ta[:1]} -> {tb[:1]}")

    if args.csv:
        with open(args.csv, "w", newline="", encoding="utf-8") as fh:
            w = csv.writer(fh)
            w.writerow(["frame", "layers", "layers_with_image", "texts", "first_text"])
            for k in sorted(frames):
                t = texts(frames[k])
                w.writerow([k, len(frames[k]["layers"]), images(frames[k]), len(t), t[0][:24] if t else ""])
        print(f"\n清单已写 {args.csv}")

    print(f"\n合计 {P} PASS / {F} FAIL")
    return 0 if F == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
